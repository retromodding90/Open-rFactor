-- Retro 98's garage (the design's "garage, the car's sheet"): the pages of the car (VEHICLE_PAGE: the team and the car;
-- VEHICLE_PAGE_INFORMATION: the technical sheet; VEHICLE_PAGE_SKINS: the liveries; VEHICLE_PAGE_PARTS: the upgrades;
-- OWNED_VEHICLE_PAGE, VEHICLE DEV ONLY). On the left your car in 3D on a showroom's floor of light (car.view: it turns
-- with the mouse) and its liveries as round buttons; on the right the page's tabs as pills and its glass panel; at the
-- foot the way back and the blue "Take to the track". Every widget of the page is drawn where it takes a press; the
-- technical sheet is the car's own description (the game's vehicle.uit lines: engine, power, torque, mass...), read
-- through the interface, and car.sheet() when the interface has it.
local M = {}
local kit, st, generic, decor, families
local C, F
local turning = false
local car_box = nil
local sheets = {}    -- car path -> its sheet read on the information page {rows = {{key, label, value}}, power, ...}

local TABS = { "VEHICLE_PAGE", "VEHICLE_PAGE_INFORMATION", "VEHICLE_PAGE_SKINS", "VEHICLE_PAGE_PARTS" }

function M.init(k)
  kit = k
  st, generic, decor, families = k.style, k.generic, k.decor, k.families
  C, F = k.C, k.F
end

local function px(v) return kit.px(v) end

-- ---- the technical sheet ----

-- The lines of vehicle.uit the sheet knows (their English keys, as the game's template writes them).
local SHEET_KEYS = {
  ["Vehicle Desc."] = "sheet.desc", Engine = "sheet.engine", Manufacturer = "sheet.maker", Driver = "sheet.driver",
  Odometer = "sheet.odometer", ["Credits Spent"] = "sheet.spent", ["Selling Price"] = "sheet.selling",
  Power = "sheet.power", Torque = "sheet.torque", Mass = "sheet.mass",
}
local SHEET_DEFAULT = {
  ["sheet.desc"] = "Vehicle", ["sheet.engine"] = "Engine", ["sheet.maker"] = "Manufacturer", ["sheet.driver"] = "Driver",
  ["sheet.odometer"] = "Odometer", ["sheet.spent"] = "Credits spent", ["sheet.selling"] = "Selling price",
  ["sheet.power"] = "Max power", ["sheet.torque"] = "Max torque", ["sheet.mass"] = "Mass",
}
local SHEET_ORDER = { "sheet.engine", "sheet.maker", "sheet.power", "sheet.torque", "sheet.mass", "sheet.ratio", "sheet.revs",
  "sheet.gears", "sheet.fuel", "sheet.driver",
  "sheet.odometer", "sheet.spent", "sheet.selling" }

-- The first whole number of a text written with thousands' separators ("9,000" or "9.000" or "9 000"), and the word after.
local function number_in(s)
  local digits, rest = (s or ""):match("^%s*([%d][%d,%.%s\194\160]*%d?)%s*(.*)$")
  if not digits then return nil end
  local n = tonumber((digits:gsub("[^%d]", "")))
  local unit = rest:match("^([%a/%-]+)") or ""
  return n, unit, rest
end

-- A value of the sheet: "160 kW  @ 9,000 RPM" -> 160, "kW", 9000.
local function figure(v)
  local n, unit, rest = number_in(v)
  if not n then return nil end
  local at = rest:match("@%s*(.*)$")
  local rpm = at and number_in(at) or nil
  return n, unit, rpm
end

-- The sheet of the description list's rows (the information page).
local function read_sheet(rows)
  local sh = { rows = {}, by = {} }
  for _, r in ipairs(rows) do
    local k, v = (r.text or ""):match("^%s*(.-)%s*:%s*(.-)%s*$")
    if k and k ~= "" then
      local key = SHEET_KEYS[k] or k
      sh.by[key] = v
      sh.rows[#sh.rows + 1] = { key = key, value = v }
    end
  end
  local p, pu, prpm = figure(sh.by["sheet.power"])
  local t, tu, trpm = figure(sh.by["sheet.torque"])
  local m, mu = figure(sh.by["sheet.mass"])
  sh.power, sh.power_unit, sh.power_rpm = p, pu, prpm
  sh.torque, sh.torque_unit, sh.torque_rpm = t, tu, trpm
  sh.mass, sh.mass_unit = m, mu
  if p and m and p > 0 then
    sh.by["sheet.ratio"] = string.format("%.2f %s/%s", m / p, mu, pu)
  end
  return sh
end

-- The sheet from the interface's car.sheet() (numbers in SI units, the profile's units given).
local function api_sheet()
  if not car.sheet then return nil end
  local ok, d = pcall(car.sheet)
  if not ok or type(d) ~= "table" then return nil end
  local imp = d.units == "imperial"
  local sh = { rows = {}, by = {}, curve = d.curve, rev_limit = d.rev_limit, api = true }
  local function fmt(n)
    local s = tostring(math.floor(n + 0.5))
    return (s:reverse():gsub("(%d%d%d)", "%1 "):reverse():gsub("^ ", ""))
  end
  if d.power then
    sh.power, sh.power_unit, sh.power_rpm = imp and d.power * 0.001 * 1.3405 or d.power * 0.001, imp and "hp" or "kW", d.power_rpm
    sh.by["sheet.power"] = string.format("%s %s @ %s %s", fmt(sh.power), sh.power_unit, fmt(d.power_rpm or 0), lang.t("unit.rpm", "RPM"))
  end
  if d.torque then
    sh.torque, sh.torque_unit, sh.torque_rpm = imp and d.torque * 0.737562149 or d.torque, imp and "ft-lbs" or "Nm", d.torque_rpm
    sh.by["sheet.torque"] = string.format("%s %s @ %s %s", fmt(sh.torque), sh.torque_unit, fmt(d.torque_rpm or 0), lang.t("unit.rpm", "RPM"))
  end
  if d.mass then
    sh.mass, sh.mass_unit = imp and d.mass * 2.205375732 or d.mass, imp and "lbs" or "kg"
    sh.by["sheet.mass"] = fmt(sh.mass) .. " " .. sh.mass_unit
  end
  if sh.power and sh.mass and sh.power > 0 then sh.by["sheet.ratio"] = string.format("%.2f %s/%s", sh.mass / sh.power, sh.mass_unit, sh.power_unit) end
  if d.engine and d.engine ~= "" then sh.by["sheet.engine"] = d.engine end
  if d.manufacturer and d.manufacturer ~= "" then sh.by["sheet.maker"] = d.manufacturer end
  if d.driver then sh.by["sheet.driver"] = d.driver end
  if d.description then sh.by["sheet.desc"] = d.description end
  if d.gears and d.gears > 0 then sh.by["sheet.gears"] = tostring(st.int(d.gears)) end
  if d.fuel_max and d.fuel_max > 0 then
    sh.by["sheet.fuel"] = imp and string.format("%.1f gal", d.fuel_max * 0.264172) or string.format("%d L", st.int(d.fuel_max))
  end
  if d.rev_limit and d.rev_limit > 0 then sh.by["sheet.revs"] = fmt(d.rev_limit) .. " " .. lang.t("unit.rpm", "RPM") end
  local function money(n) return (fmt(n):gsub(" ", ",")) .. " cr" end
  if d.driver and d.driver ~= "" then sh.by["sheet.driver"] = d.driver end
  if d.description and d.description ~= "" then sh.by["sheet.desc"] = d.description end
  if d.owned and d.odometer then
    sh.by["sheet.odometer"] = imp and string.format("%.1f %s", d.odometer * 0.000621371, lang.t("unit.miles", "miles"))
      or string.format("%.1f km", d.odometer * 0.001)
  end
  if d.owned and d.money_spent then sh.by["sheet.spent"] = money(d.money_spent) end
  if d.owned and d.sell_price then sh.by["sheet.selling"] = money(d.sell_price) end
  sh.team = {
    name = d.full_team or d.team, founded = d.founded, hq = d.headquarters,
    record = (d.starts or d.poles or d.wins or d.championships) and string.format("%s · %s · %s · %s", tostring(d.starts or "–"),
      tostring(d.poles or "–"), tostring(d.wins or "–"), tostring(d.championships or "–")) or nil,
  }
  return sh
end

-- The car's sheet: the interface's, else the one read on the information page (kept per car).
local function sheet_of(info)
  local read = info and sheets[info.path] or nil
  local sh = api_sheet()
  if not sh then return read end
  if read then
    for k, v in pairs(read.by) do
      if sh.by[k] == nil then sh.by[k] = v end
    end
    sh.rows = read.rows
  end
  return sh
end

local function shown_value(v)
  if not v or v == "" or v == "ND" or v == "N/A" or v == lang.tr("N/A") then return "–" end
  return v
end

-- The two columns of figures (the design's grid of labels and bold italic values).
local function draw_specs(sh, x, y, w, h, s)
  local keys = {}
  for _, k in ipairs(SHEET_ORDER) do
    if sh.by[k] then keys[#keys + 1] = k end
  end
  for _, r in ipairs(sh.rows) do
    if not SHEET_DEFAULT[r.key] and r.key ~= "sheet.ratio" then keys[#keys + 1] = r.key end
  end
  local cols = w > px(520) and 2 or 1
  local gap = px(30)
  local cw = (w - (cols - 1) * gap) / cols
  local rh = px(34)
  local rows = math.ceil(#keys / cols)
  if rows * rh > h then rh = math.max(px(24), h / math.max(1, rows)) end
  local fs = px(16)
  for i, k in ipairs(keys) do
    local col = (i - 1) % cols
    local row = (i - 1) // cols
    local cx, cy = x + col * (cw + gap), y + row * rh
    if cy + rh > y + h + 1 then break end
    local label = SHEET_DEFAULT[k] and lang.t(k, SHEET_DEFAULT[k]) or (k == "sheet.ratio" and lang.t(k, "Power-to-weight")) or
      (k == "sheet.gears" and lang.t(k, "Gears")) or (k == "sheet.fuel" and lang.t(k, "Fuel tank")) or
      (k == "sheet.revs" and lang.t(k, "Rev limit")) or k
    local value = shown_value(sh.by[k])
    local lw = gfx.measure(F.body, fs, label)
    st.vtext(F.body, fs, cx, cy, rh, st.fit(F.body, fs, label, cw * 0.55), C.label)
    local vw = cw - math.min(lw, cw * 0.55) - px(10)
    st.vtext(F.bold_i, fs, cx + cw - vw, cy, rh, st.fit(F.bold_i, fs, value, vw), C.ink, "right", vw)
    gfx.rect(cx, cy + rh - 1, cw, 1, C.rule)
  end
  return rows * rh
end

-- The power and the torque against the engine's speed: the curves when the interface gives the engine's table, else
-- the two peaks the sheet gives, each at its speed (nothing is invented between them).
local function draw_curves(sh, x, y, w, h, s)
  local fs = px(13)
  st.label(s, lang.t("sheet.curves", "Power and torque"), x, y, 13)
  local legend = lang.t("sheet.power_short", "power") .. "      " .. lang.t("sheet.torque_short", "torque")
  local lgw = gfx.measure(F.body, fs, legend)
  local lx = x + w - lgw - px(24)
  gfx.rect(lx, y + px(8), px(14), math.max(2, px(3)), C.blue)
  gfx.text(F.body, fs, lx + px(18), y, lang.t("sheet.power_short", "power"), C.label)
  local tx = lx + px(18) + gfx.measure(F.body, fs, lang.t("sheet.power_short", "power")) + px(18)
  gfx.rect(tx, y + px(8), px(14), math.max(2, px(3)), C.red)
  gfx.text(F.body, fs, tx + px(18), y, lang.t("sheet.torque_short", "torque"), C.label)
  local gx, gy, gw, gh = x + px(30), y + px(24), w - px(30), h - px(24) - px(22)
  if gh < px(40) then return end
  gfx.rect(gx, gy, gw, gh, C.field)
  st.rline(gx, gy, gw, gh, 0, C.edge, 1)
  -- the speed's axis: to the highest speed known, rounded up to a thousand
  local maxr = 0
  if sh.rev_limit and sh.rev_limit > 0 then
    maxr = sh.rev_limit * 1.06
  elseif sh.curve then
    for _, p in ipairs(sh.curve) do maxr = math.max(maxr, p[1] or 0) end
  end
  maxr = math.max(maxr, (sh.power_rpm or 0) * 1.1, (sh.torque_rpm or 0) * 1.1)
  if maxr <= 0 then
    st.vtext(F.body, fs, gx, gy, gh, lang.t("sheet.nocurve", "The engine's figures are on the information page"), C.label, "center", gw)
    return
  end
  maxr = math.ceil(maxr / 1000) * 1000
  local step = maxr > 12000 and 2000 or 1000
  for r = step, maxr - 1, step do
    local px_ = gx + gw * r / maxr
    gfx.rect(px_, gy + 1, 1, gh - 2, C.well)
  end
  for f = 1, 3 do gfx.rect(gx + 1, gy + gh * f / 4, gw - 2, 1, C.well) end
  local lab = 0
  for r = 0, maxr, step * 2 do
    local px_ = gx + gw * r / maxr
    if (px_ - lab > px(60) or r == 0) and px_ < gx + gw - px(30) then
      gfx.text(F.body, fs, px_, gy + gh + px(4), tostring(r), C.label, r == 0 and "left" or "center")
      lab = px_
    end
  end
  gfx.text(F.body, fs, gx + gw - px(6), gy + px(4), lang.t("unit.rpm", "RPM"), C.label, "right")
  local function X(r) return gx + gw * r / maxr end
  if sh.curve and #sh.curve > 1 then
    -- the curves: the torque as the engine's table gives it, the power from it (P = T x w)
    local tmax, pmax = 0, 0
    for _, p in ipairs(sh.curve) do
      if (p[1] or 0) <= maxr then
        tmax = math.max(tmax, p[2] or 0)
        pmax = math.max(pmax, (p[2] or 0) * (p[1] or 0) * math.pi / 30)
      end
    end
    -- what the engine gives at full throttle, from zero (a negative torque, the engine's braking, at the floor)
    local function Y(f) return gy + gh - math.max(0, math.min(1, f)) * (gh - px(8)) end
    for i = 1, #sh.curve - 1 do
      local a, b = sh.curve[i], sh.curve[i + 1]
      if (b[1] or 0) > maxr then break end
      if tmax > 0 then gfx.line(X(a[1]), Y(a[2] / tmax * 0.9), X(b[1]), Y(b[2] / tmax * 0.9), math.max(2, px(2.5)), C.red) end
      if pmax > 0 then
        gfx.line(X(a[1]), Y(a[2] * a[1] * math.pi / 30 / pmax * 0.95), X(b[1]), Y(b[2] * b[1] * math.pi / 30 / pmax * 0.95), math.max(2, px(3)), C.blue)
      end
    end
    -- the sheet's peaks written at their speeds, on the curves
    local function tag(rpm, frac, value, unit, col, left)
      if not rpm or not value or rpm <= 0 then return end
      local px_, py_ = X(rpm), Y(frac)
      st.disc(px_, py_, px(6), C.white)
      st.disc(px_, py_, px(4), col)
      local t = string.format("%d %s", st.int(value), unit or "")
      local tw = gfx.measure(F.bold_i, px(15), t)
      local ax = left and (px_ - px(10) - tw) or (px_ + px(10))
      if ax + tw > gx + gw - px(4) then ax = px_ - px(10) - tw end
      if ax < gx + px(4) then ax = px_ + px(10) end
      gfx.text(F.bold_i, px(15), ax, py_ - px(18), t, col)
    end
    tag(sh.torque_rpm, 0.9, sh.torque, sh.torque_unit, C.red, true)
    tag(sh.power_rpm, 0.95, sh.power, sh.power_unit, C.blue)
    return
  end
  -- the peaks: a mark at each one's speed, its value beside it
  local function peak(rpm, frac, value, unit, col)
    if not rpm or not value then return end
    local px_, py_ = X(rpm), gy + gh - frac * gh
    gfx.line(px_, py_, px_, gy + gh, math.max(1, px(1.5)), st.fade(col, 0.6))
    st.disc(px_, py_, px(7), C.white)
    st.disc(px_, py_, px(5), col)
    local t = string.format("%d %s", st.int(value), unit or "")
    local tw = gfx.measure(F.bold_i, px(15), t)
    local ax = px_ + px(10)
    if ax + tw > gx + gw - px(4) then ax = px_ - px(10) - tw end
    gfx.text(F.bold_i, px(15), ax, py_ - px(10), t, col)
  end
  peak(sh.torque_rpm, 0.62, sh.torque, sh.torque_unit, C.red)
  peak(sh.power_rpm, 0.85, sh.power, sh.power_unit, C.blue)
end

-- ---- the upgrades (the design's "Preparation": a LED per level), when the interface gives them (car.upgrades) ----

local function upgrades_of(info)
  if car.upgrades then
    local ok, d = pcall(car.upgrades)
    if ok and type(d) == "table" then
      local list = {}
      for _, u in ipairs(d) do list[#list + 1] = { name = u.type or u.name or "", level = u.level or 0, levels = u.levels or 0 } end
      return list
    end
  end
  return nil
end

local function draw_upgrades(list, x, y, w, h, s)
  st.glass(x, y, w, h, px(10), s)
  gfx.text(F.bold_i, px(20), x + px(26), y + px(14), lang.t("sheet.prep", "Preparation"), C.ink)
  local cols = w > px(560) and 3 or 2
  local gap = px(30)
  local cw = (w - px(52) - (cols - 1) * gap) / cols
  local rh = px(36)
  local top = y + px(14) + st.lh(F.bold_i, px(20)) + px(4)
  local n = 0
  for i, u in ipairs(list) do
    local col = (i - 1) % cols
    local row = (i - 1) // cols
    local cx, cy = x + px(26) + col * (cw + gap), top + row * rh
    if cy + rh > y + h then break end
    local dots = math.max(1, math.min(u.levels, 6))
    local dr = px(6)
    local dw = dots * (dr * 2 + px(4))
    st.vtext(F.body, px(15), cx, cy, rh, st.fit(F.body, px(15), u.name, cw - dw - px(8)), C.ink2)
    for d = 1, dots do
      st.led(cx + cw - dw + (d - 1) * (dr * 2 + px(4)) + dr, cy + rh / 2, dr, d <= u.level)
    end
    gfx.rect(cx, cy + rh - 1, cw, 1, C.rule)
    n = n + 1
  end
end

-- ---- the liveries: round buttons, the chosen one blue, its name ----

local function draw_liveries(info, x, y, w, h, s)
  if not info or (info.skins or 0) <= 0 then return end
  local lab = lang.t("sheet.liveries", "Liveries")
  local lw = st.label(s, lab, x, y + (h - st.lh(F.semi, px(14))) / 2, 14)
  local r = math.min(h / 2, px(20))
  local cx = x + lw + px(22) + r
  local n = info.skins
  local cur = info.skin or 1
  local room = math.floor((w - lw - px(22) - px(200)) / (2 * r + px(12)))
  local first = 1
  if n > room and room > 0 then first = math.max(1, math.min(cur - room // 2, n - room + 1)) end
  for i = first, math.min(n, first + math.max(1, room) - 1) do
    local hot = kit.hot(cx - r, y + h / 2 - r, 2 * r, 2 * r)
    st.knob(cx, y + h / 2, r, i == cur and "selected" or "chrome", hot)
    st.vtext(F.semi_i, px(15), cx - r, y + h / 2 - r, 2 * r, tostring(i), i == cur and C.white or C.ink, "center", 2 * r)
    local steps = i - cur
    kit.button(cx - r, y + h / 2 - r, 2 * r, 2 * r, function()
      for _ = 1, math.abs(steps) do car.skin(steps < 0 and -1 or 1) end
    end)
    cx = cx + 2 * r + px(12)
  end
  local name = info.skin_name or ""
  if name ~= "" then
    st.vtext(F.semi_i, px(16), cx + px(6), y, h, st.fit(F.semi_i, px(16), name, x + w - cx - px(6)), C.ink)
  end
end

-- ---- the page ----

-- The current tab's caption: the text the game writes over the picture of the page's tab.
local function current_tab_text(page)
  local tabpic
  for _, c in ipairs(page.controls) do
    local im = c.images and c.images[1]
    if c.type == "picture" and im and (im.name or ""):find("^static_tab%d") then tabpic = c end
  end
  if not tabpic then return nil end
  for _, c in ipairs(page.controls) do
    if c.type == "text" then
      local cx, cy = c.x + c.w / 2, c.y + c.h / 2
      if cx >= tabpic.x and cy >= tabpic.y and cx < tabpic.x + tabpic.w and cy < tabpic.y + tabpic.h then
        return generic.trim(generic.label_of(c)), c.id
      end
    end
  end
end

local tab_caption = {} -- page name -> its tab's caption (the game's words), as the other pages' buttons give it

function M.draw(page, under)
  local scr = kit.screen()
  local s = scr.s
  local safe = scr.safe
  local cls = scr.class
  local info = car.info()
  local drawn = {}
  local function mark(c) if c then drawn[c.id] = true end end
  car_box = nil
  -- the page's widgets by their part
  local tabs, lists, buttons, toggles, texts, back = {}, {}, {}, {}, {}, nil
  local cur_label, cur_text_id = current_tab_text(page)
  for _, c in ipairs(page.controls) do
    if not c.layer then
      if c.type == "button" and c.targets and c.targets[1] then
        local tg = c.targets[1]
        local is_tab = false
        for _, t in ipairs(TABS) do if t == tg then is_tab = true end end
        local im = c.images and c.images[1] and c.images[1].name or ""
        if is_tab and not im:find("^b_return") then
          tabs[tg] = c
          tab_caption[tg] = generic.trim(generic.label_of(c))
        elseif im:find("^b_return") then
          back = c
        else
          buttons[#buttons + 1] = c
        end
      elseif c.type == "list" then
        lists[#lists + 1] = c
      elseif c.type == "button" then
        buttons[#buttons + 1] = c
      elseif c.type == "toggle" or c.type == "check" or c.type == "spinner" or c.type == "slider" or c.type == "textbox" then
        toggles[#toggles + 1] = c
      elseif c.type == "text" then
        texts[#texts + 1] = c
      end
    end
  end
  if cur_label then tab_caption[page.name] = cur_label end
  local mx = cls == "stacked" and px(20) or px(44)
  local x0, w0 = safe.x + mx, safe.w - 2 * mx
  -- the header: GARAGE · the tab, the car's name, the series, its number and team, its state
  local top = px(24)
  local lw_pills, hidden, row_bottom = kit.layer_pills(page, x0 + w0, top + px(4), px(40), true)
  local tab_title = cur_label or tab_caption[page.name] or ""
  local label = families.label(families.list.garage) .. (tab_title ~= "" and ("  ·  " .. tab_title) or "")
  st.label(s, label, x0, top, 15)
  local name = info and info.name or ""
  local tw = w0 - lw_pills - px(20)
  local ts = st.fit_size(F.bold_i, px(62), name, tw)
  gfx.text(F.bold_i, ts, x0, top + px(18), st.fit(F.bold_i, ts, name, tw), C.ink)
  local hy = top + px(18) + st.lh(F.bold_i, ts)
  local parts = {}
  local series = game.series()
  if series and (series.name or "") ~= "" then parts[#parts + 1] = series.name end
  if info and (info.number or "") ~= "" then parts[#parts + 1] = "#" .. info.number end
  if info and (info.team or "") ~= "" then parts[#parts + 1] = info.team end
  for _, c in ipairs(texts) do
    if c.kind == "APP_TEXTVALUE_CARCLASS" then
      local t = generic.trim(generic.label_of(c))
      if t ~= "" then parts[#parts + 1] = t end
      mark(c)
    end
  end
  if info and info.state == "buy" and (info.price or 0) > 0 then parts[#parts + 1] = info.price_text .. " cr" end
  gfx.text(F.body, px(18), x0, hy, st.fit(F.body, px(18), table.concat(parts, "  ·  "), tw), C.ink2)
  hy = hy + st.lh(F.body, px(18)) + px(16)
  -- the columns: the car on the left, the panel on the right (portrait: the car on top)
  local foot_h = px(76)
  local foot_y = scr.h - foot_h - px(14)
  local car_x, car_y, car_w, car_h, px0, py0, pw, ph
  if cls == "stacked" then
    car_x, car_y, car_w, car_h = x0, hy, w0, math.floor((foot_y - hy) * 0.38)
    px0, py0, pw, ph = x0, car_y + car_h + px(60), w0, foot_y - (car_y + car_h + px(60)) - px(10)
  elseif cls == "compact" then
    car_x, car_y, car_w, car_h = x0, hy, w0 * 0.44, foot_y - hy - px(60)
    px0, py0, pw, ph = x0 + w0 * 0.46, hy, w0 * 0.54, foot_y - hy - px(10)
  else
    local right_w = math.min(px(720), w0 * 0.5)
    car_x, car_y, car_w, car_h = x0, hy, w0 - right_w - px(30), foot_y - hy - px(60)
    px0, py0, pw, ph = x0 + w0 - right_w, top + px(70), right_w, foot_y - top - px(80)
    if py0 < hy - px(60) then py0 = hy - px(60) end
    ph = foot_y - py0 - px(10)
  end
  -- the open branch's row of tabs under the header's pills: the panel under it
  if row_bottom and py0 < row_bottom + px(14) then
    py0 = row_bottom + px(14)
    ph = foot_y - py0 - px(10)
  end
  -- the floor and the car
  decor.floor(car_x + car_w / 2, car_y + car_h * 0.8, math.min(car_w * 0.48, car_h * 1.2), car_h * 0.11)
  if not under then
    car.view(car_x, car_y, car_w, car_h, { dist = 4.8, height = 0.45 })
    car_box = { car_x, car_y, car_w, car_h }
  end
  for _, c in ipairs(page.controls) do
    if c.type == "showroom" or c.type == "view" or c.type == "video" or c.type == "picture" then mark(c) end
  end
  draw_liveries(info, car_x, car_y + car_h + px(10), car_w, px(44), s)
  -- the tabs: the page's own as pills, the one shown blue
  local tx = px0
  local tab_h = px(40)
  for _, tg in ipairs(TABS) do
    local c = tabs[tg]
    local cap = (c and generic.trim(generic.label_of(c))) or (tg == page.name and cur_label) or tab_caption[tg]
    if cap and cap ~= "" then
      local w = math.max(tab_h * 2.2, (gfx.measure(F.semi, px(15), cap)) + tab_h * 1.0)
      if tx + w > px0 + pw then w = px0 + pw - tx end
      if w > tab_h then
        if c then
          kit.widget_button(c, tx, py0, w, tab_h, px(15))
          mark(c)
        elseif tg == page.name then
          kit.pill(tx, py0, w, tab_h, cap, "selected", nil, px(15))
        end
        tx = tx + w + px(8)
      end
    end
  end
  if cur_text_id then drawn[cur_text_id] = true end
  local gy = py0 + tab_h + px(14)
  local gh = ph - tab_h - px(14)
  -- the upgrades' panel under the sheet when known (not on the upgrades' own page)
  local up = upgrades_of(info)
  local up_h = 0
  if up and #up > 0 and page.name ~= "VEHICLE_PAGE_PARTS" and gh > math.max(px(420), 330) then
    up_h = math.min(px(170), px(60) + math.ceil(#up / 3) * px(36))
    draw_upgrades(up, px0, gy + gh - up_h, pw, up_h, s)
    up_h = up_h + px(16)
  end
  local panel_h = gh - up_h
  st.glass(px0, gy, pw, panel_h, px(10), s)
  local ix, iy, iw, ih = px0 + px(22), gy + px(18), pw - px(44), panel_h - px(36)
  -- the buttons and toggles of the page: a row at the panel's foot
  local row = {}
  for _, c in ipairs(buttons) do row[#row + 1] = c end
  for _, c in ipairs(toggles) do row[#row + 1] = c end
  local bh = px(36)
  local row_h = 0
  if #row > 0 then
    local bx, by = ix, iy + ih - bh
    local lines = 1
    for _, c in ipairs(row) do
      local w = math.max(bh * 2.2, (gfx.measure(F.semi, px(14), generic.label_of(c))) + bh * 1.2)
      if bx + w > ix + iw then
        bx = ix
        by = by - bh - px(8)
        lines = lines + 1
      end
      kit.widget_button(c, bx, by, w, bh, px(14))
      mark(c)
      bx = bx + w + px(8)
    end
    row_h = lines * (bh + px(8)) + px(6)
  end
  local ch = ih - row_h
  if page.name == "VEHICLE_PAGE_INFORMATION" then
    -- the technical sheet: the description list read (and kept for the car), the team's lines under it
    local desc, team
    for _, c in ipairs(lists) do
      if (c.caption or ""):find("vehicle", 1, true) then desc = c elseif (c.caption or ""):find("team", 1, true) then team = c end
    end
    if desc and info then sheets[info.path] = read_sheet(ui.rows(desc.id)) end
    local sh = sheet_of(info) or { rows = {}, by = {} }
    gfx.text(F.bold_i, px(24), ix, iy, lang.t("sheet.title", "Technical sheet"), C.ink)
    local src = lang.t("sheet.source", "Read from the car's files")
    local sw = st.spaced_w(F.semi, px(12), lang.upper(src), px(12) * 0.18)
    if sw < iw * 0.5 then st.label(s, src, ix + iw - sw, iy + px(8), 12) end
    local ty = iy + st.lh(F.bold_i, px(24)) + px(2)
    gfx.rect(ix, ty, iw, math.max(2, px(2)), C.blue)
    ty = ty + px(10)
    local desc_line = sh.by["sheet.desc"]
    if desc_line and desc_line ~= "" then
      gfx.text(F.semi_i, px(16), ix, ty, st.fit(F.semi_i, px(16), desc_line, iw), C.ink2)
      ty = ty + st.lh(F.semi_i, px(16)) + px(4)
    end
    local curves_h = math.min(px(200), ch * 0.36)
    local team_rows = team and ui.rows(team.id) or {}
    if #team_rows == 0 and sh.team and sh.team.name then
      -- the team's facts from car.sheet() when the page lists none
      local tl = {}
      local function add(k, def, v) if v and tostring(v) ~= "" then tl[#tl + 1] = { text = lang.t(k, def) .. " : " .. tostring(v) } end end
      add("sheet.team", "Team", sh.team.name)
      add("sheet.founded", "Founded", sh.team.founded)
      add("sheet.hq", "Headquarters", sh.team.hq)
      add("sheet.record", "Starts · poles · wins · titles", sh.team.record)
      team_rows = tl
    end
    local team_h = (#team_rows > 0 and ch > px(420)) and math.min(px(110), px(30) + #team_rows * px(22)) or 0
    local spec_h = ch - (ty - iy) - curves_h - team_h - px(16)
    local used = draw_specs(sh, ix, ty, iw, spec_h, s)
    if desc then ui.region(desc.id, ix, ty, iw, math.max(1, used)) mark(desc) end
    draw_curves(sh, ix, ty + spec_h + px(12), iw, curves_h, s)
    if team then
      if team_h > 0 then
        local yy = iy + ch - team_h + px(8)
        st.label(s, lang.t("sheet.team", "Team"), ix, yy, 12)
        yy = yy + px(20)
        for _, r in ipairs(team_rows) do
          local k, v = (r.text or ""):match("^%s*(.-)%s*:%s*(.-)%s*$")
          if k and v ~= "" then
            gfx.text(F.body, px(14), ix, yy, st.fit(F.body, px(14), k, iw * 0.5), C.label)
            gfx.text(F.semi_i, px(14), ix + iw, yy, st.fit(F.semi_i, px(14), v, iw * 0.48), C.ink, "right")
            yy = yy + px(20)
            if yy > iy + ch then break end
          end
        end
        ui.region(team.id, ix, iy + ch - team_h, iw, team_h)
      else
        ui.region(team.id, ix, ty, iw, math.max(1, used))
      end
      mark(team)
    end
  else
    -- the lists side by side (or one over the other when narrow), each under its caption
    local heads = {}
    for _, c in ipairs(texts) do
      if not drawn[c.id] and c.kind:find("ALIGN", 1, true) then heads[#heads + 1] = c end
    end
    local n = #lists
    local two = n >= 2 and iw > px(460)
    local lw = two and (iw - px(16)) / 2 or iw
    local lh_ = two and ch or (ch - (n - 1) * px(12)) / math.max(1, n)
    for i, c in ipairs(lists) do
      local lx = two and (ix + (i - 1) % 2 * (lw + px(16))) or ix
      local ly = two and iy or (iy + (i - 1) * (lh_ + px(12)))
      -- its caption: the page's text closest above it
      local best, bd
      for _, t in ipairs(heads) do
        local d = c.y - (t.y + t.h)
        if d >= -4 and d < 40 and math.abs(t.x - c.x) < 120 and (not bd or d < bd) then best, bd = t, d end
      end
      local cap_h = 0
      if best then
        st.label(s, generic.label_of(best), lx, ly, 12)
        mark(best)
        cap_h = math.max(px(22), st.lh(F.semi, math.max(11, px(12))) + 4)
      end
      generic.widget(c, lx, ly + cap_h, lw, lh_ - cap_h, math.max(11, px(15)))
      mark(c)
    end
  end
  if back then mark(back) end
  -- what is left of the page's widgets that take a press (none should be): a row under the panel
  local ox = px0
  for _, c in ipairs(page.controls) do
    if not c.layer and not drawn[c.id] and generic.interactive(c) and c.state ~= "hidden" then
      local w = math.max(px(80), (gfx.measure(F.semi, px(13), generic.label_of(c))) + px(30))
      if c.w <= 6 or c.h <= 6 then
        -- a dot of a widget the game keeps at its place: its region only
        ui.region(c.id, ox, gy - px(10), px(8), px(8))
      else
        kit.widget_button(c, ox, foot_y - px(46), w, px(32), px(13))
        ox = ox + w + px(8)
      end
      drawn[c.id] = true
    end
  end
  -- the foot: back, the hints, the blue "Take to the track"
  local fb = px(48)
  local fy = foot_y + (foot_h - fb) / 2
  local fx = x0
  if back then
    local w = math.max(fb * 2, (gfx.measure(F.semi, px(16), generic.label_of(back))) + fb * 1.2)
    kit.widget_button(back, fx, fy, w, fb, px(16))
    fx = fx + w + px(18)
  end
  local go = lang.t("garage.go", "Take to the track")
  local gw = kit.pill_w(go, px(58), "primary", px(20))
  kit.pill(x0 + w0 - gw, foot_y + (foot_h - px(58)) / 2, gw, px(58), go, "primary", function() kit.launch() end, px(20))
  ui.region("go", x0 + w0 - gw, foot_y + (foot_h - px(58)) / 2, gw, px(58))
  local hw = x0 + w0 - gw - px(20) - fx
  for _, c in ipairs(hidden or {}) do
    if c.state ~= "disabled" then ui.region(c.id, fx, foot_y, math.max(1, hw), foot_h) end
  end
  if hw > px(140) then kit.hints(fx, foot_y, foot_h, hw) end
end

function M.input(ev, page)
  if ev.type == "move" then
    if turning then car.turn(true, ev.x, ev.y) end
    return false
  end
  if ev.type == "down" and ev.button == "left" and car_box then
    local b = car_box
    if ev.x >= b[1] and ev.y >= b[2] and ev.x < b[1] + b[3] and ev.y < b[2] + b[4] then
      turning = true
      car.turn(true, ev.x, ev.y)
      return true
    end
  end
  if ev.type == "up" and turning then
    car.turn(false, ev.x, ev.y)
    turning = false
    return true
  end
  return false
end

return M
