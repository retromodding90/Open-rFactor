-- The explorer: the pages that choose something from lists (the car and its liveries and upgrades, the circuit, the
-- series, the helmet, the nationality...) as a desktop's explorer window: the game's tabs as a tab strip, a preview (the
-- 3D car, turning; else the page's pictures: the circuit's, the series' logo), the page's two lists side by side under
-- their titles, its buttons in a row, its default one (LOAD CIRCUIT) at the right. Read from the page's own widgets.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local generic = require("generic")
local panes = {}

local function is_tab(c)
  return c.type == "button" and not c.layer and generic.art_of(c):find("b_tab") ~= nil
end

-- The page's parts: tabs, the text of the tab shown, lists (by x), the lists' titles, buttons, toggles, texts, pictures.
local function parts(page)
  local p = { tabs = {}, lists = {}, buttons = {}, toggles = {}, texts = {}, pics = {}, heads = {}, frames = {} }
  local tab_y
  for _, c in ipairs(page.controls) do
    if not c.layer then
      if is_tab(c) then p.tabs[#p.tabs + 1] = c tab_y = c.y
      elseif c.type == "list" then p.lists[#p.lists + 1] = c
      elseif c.type == "showroom" then p.showroom = c
      elseif c.type == "button" then
        if generic.is_frame(c) or (generic.art_of(c):find("blankbox") and #(c.targets or {}) == 0) then p.frames[#p.frames + 1] = c
        elseif generic.art_of(c):find("b_return") then p.back = c
        elseif c.kind == "APP_BUTTON_CIRCUITSELECT" or generic.art_of(c):find("b_race") then p.default = c
        else p.buttons[#p.buttons + 1] = c end
      elseif c.type == "toggle" then p.toggles[#p.toggles + 1] = c
      elseif c.type == "picture" and generic.has_file_picture(c) then p.pics[#p.pics + 1] = c
      elseif c.type == "text" and not generic.is_art(c) then p.texts[#p.texts + 1] = c
      elseif generic.interactive(c) then p.other = true
      end
    end
  end
  table.sort(p.lists, function(a, b) return a.x < b.x end)
  table.sort(p.tabs, function(a, b) return a.x < b.x end)
  -- the tab shown (a text on the tabs' row), the lists' titles (a text just above a list)
  local rest = {}
  for _, t in ipairs(p.texts) do
    local used = false
    if tab_y and math.abs(t.y - tab_y) <= 4 then p.current = t used = true end
    for i, l in ipairs(p.lists) do
      if not used and t.y < l.y and t.y >= l.y - 30 and t.x >= l.x - 10 and t.x < l.x + l.w then
        p.heads[i] = txt.label(W.label_of(t))
        used = true
      end
    end
    if not used then rest[#rest + 1] = t end
  end
  p.texts = rest
  p.ok = #p.lists >= 1 and #p.lists <= 3 and not p.other
  return p
end

-- A strip of tabs: the game's (each its zone) and the page shown (raised).
local function tab_strip(p, x, y, w, win)
  local C = st.c
  local items = {}
  for _, c in ipairs(p.tabs) do items[#items + 1] = { c = c, x = c.x } end
  if p.current then items[#items + 1] = { cur = p.current, x = p.current.x } end
  table.sort(items, function(a, b) return a.x < b.x end)
  local fs = st.fs(13)
  local th = st.px(26)
  local tx = x
  gfx.rect(x, y + th, w, 1, C.win_border)
  for _, it in ipairs(items) do
    local label = txt.label(W.label_of(it.c or it.cur))
    local tw = math.max(st.px(90), st.tw(st.f.semi, fs, label) + st.px(24))
    if tx + tw > x + w then tw = math.max(st.px(40), x + w - tx) end
    local key = it.c and ("w:" .. it.c.id) or "tab:cur"
    generic.tab(tx, y + 2, tw, th - 2, label, it.cur ~= nil, hot.hover == key or hot.focus == key, fs)
    if hot.focus == key then st.frame(tx + 3, y + 4, tw - 6, th - 7, C.focus) end
    if it.c then W.zone(it.c, tx, y + 2, tw, th - 2, win, { tip = it.c.tooltip }) end
    tx = tx + tw + st.px(2)
  end
  return th + st.px(8)
end

function panes.draw(ctx, win, x, y, w, h)
  local C = st.c
  local page = ctx.page
  local p = parts(page)
  if not p.ok then return false end
  local pad = st.px(12)
  local fs = st.fs(13)
  x, y, w, h = x + pad, y + st.px(10), w - 2 * pad, h - st.px(10) - pad
  local top = y
  if #p.tabs > 0 then top = top + tab_strip(p, x, y, w, win) end
  -- the foot: back, the buttons and toggles, the default button
  local bh = st.px(30)
  local foot = bh + st.px(12)
  local fy = y + h - bh
  -- the preview and its side: the car, else the page's pictures
  local list_h = math.max(st.px(150), math.floor((h - (top - y) - foot) * 0.45))
  local prev_h = h - (top - y) - foot - list_h - st.px(10)
  local side_w = math.floor(math.min(st.px(300), w * 0.34))
  local px, py, pw, ph = x, top, w - side_w - st.px(10), prev_h
  if p.showroom then
    require("pages.home").viewer(ctx, win, px, py, pw, ph)
  else
    st.sunken(px, py, pw, ph, "#DCE3EA")
    local drawn = false
    -- the largest picture of the page in the preview (the circuit's, the series')
    table.sort(p.pics, function(a, b) return a.w * a.h > b.w * b.h end)
    if p.pics[1] then drawn = W.picture_in(p.pics[1], px + 4, py + 4, pw - 8, ph - 8) end
    if not drawn then
      icons.draw(ctx.icon or "folder", px + pw / 2 - st.px(32), py + ph / 2 - st.px(32), st.px(64), C.ink5, math.max(2, st.u * 3))
    end
  end
  -- the side: the page's texts (the circuit's name, the class), its other pictures
  local sx, sy = x + w - side_w, top
  st.sunken(sx, sy, side_w, ph, C.paper)
  local ty = sy + st.px(8)
  table.sort(p.texts, function(a, b) return a.y < b.y end)
  for i, t in ipairs(p.texts) do
    local big = i == 1 and #p.texts > 0
    local f = big and st.f.semi or st.f.regular
    local s = big and st.fs(15) or fs
    for _, l in ipairs(st.wrap(f, s, txt.label(W.label_of(t)), side_w - st.px(16))) do
      if ty + st.lh(f, s) > sy + ph - st.px(4) then break end
      gfx.text(f, s, sx + st.px(8), ty, gfx.fit(f, s, l, side_w - st.px(16)), big and C.ink or C.ink2)
      ty = ty + st.lh(f, s)
    end
    ty = ty + st.px(4)
  end
  local info = p.showroom and car.info() or nil
  if info then
    local line = info.state == "owned" and txt.t("car.owned", "Owned")
      or info.state == "buy" and (info.price and info.price > 0 and txt.f("car.price", "Price: {1}", info.price_text) or txt.t("car.forsale", "For sale"))
      or txt.t("car.locked", "Locked")
    st.text(st.f.semi, fs, sx + st.px(8), ty, side_w - st.px(16), line, info.state == "owned" and C.good or C.warn)
    ty = ty + st.lh(st.f.semi, fs) + st.px(4)
  end
  -- the car's properties (its sheet, as the vehicle page computes it), as a file's properties
  local sheet = p.showroom and car.sheet and car.sheet() or nil
  if sheet then
    local imperial = sheet.units == "imperial"
    local props = {}
    if sheet.engine and sheet.engine ~= "" then props[#props + 1] = { txt.t("car.engine", "Engine"), sheet.engine } end
    if sheet.power and sheet.power > 0 then
      local hp = sheet.power / 745.7
      local v = imperial and string.format("%.0f hp", hp) or string.format("%.0f kW (%.0f hp)", sheet.power / 1000, hp)
      if sheet.power_rpm and sheet.power_rpm > 0 then v = v .. string.format(" @ %.0f", sheet.power_rpm) end
      props[#props + 1] = { txt.t("car.power", "Power"), v }
    end
    if sheet.torque and sheet.torque > 0 then
      props[#props + 1] = { txt.t("car.torque", "Torque"), imperial and string.format("%.0f lb-ft", sheet.torque * 0.7376) or string.format("%.0f N·m", sheet.torque) }
    end
    if sheet.mass and sheet.mass > 0 then
      props[#props + 1] = { txt.t("car.mass", "Mass"), imperial and string.format("%.0f lb", sheet.mass * 2.2046) or string.format("%.0f kg", sheet.mass) }
    end
    if sheet.fuel_max and sheet.fuel_max > 0 then
      props[#props + 1] = { txt.t("car.tank", "Tank"), imperial and string.format("%.1f gal", sheet.fuel_max * 0.2642) or string.format("%.0f L", sheet.fuel_max) }
    end
    if sheet.gears and sheet.gears > 0 then props[#props + 1] = { txt.t("car.gears", "Gears"), tostring(sheet.gears) } end
    local pfs = st.fs(12)
    local plh = st.lh(st.f.regular, pfs)
    for _, pr in ipairs(props) do
      if ty + plh > sy + ph - st.px(4) then break end
      local lw = side_w * 0.38
      st.text(st.f.regular, pfs, sx + st.px(8), ty, lw - st.px(4), pr[1] .. ":", C.ink3)
      st.text(st.f.mono, pfs, sx + st.px(8) + lw, ty, side_w - lw - st.px(16), pr[2], C.ink)
      ty = ty + plh
    end
  end
  -- the other pictures (logos, the number), in a row at the side's foot
  local rest = {}
  for i = (p.showroom and 1 or 2), #p.pics do rest[#rest + 1] = p.pics[i] end
  -- the engine's chart (car.sheet's curve at full throttle: its torque and its power), when there is room above them
  local curve = sheet and sheet.curve
  local pics_h = #rest > 0 and math.min(st.px(70), (side_w - st.px(16)) / math.max(1, #rest) * 0.8) or 0
  local chart_h = sy + ph - st.px(8) - pics_h - st.px(6) - ty
  if curve and #curve >= 2 and chart_h >= st.px(90) then
    panes.engine_chart(sx + st.px(8), ty + st.px(4), side_w - st.px(16), chart_h - st.px(4), curve, sheet.rev_limit, sheet.units == "imperial")
  end
  if #rest > 0 then
    local iw = (side_w - st.px(16) - (#rest - 1) * st.px(6)) / #rest
    local ih = math.min(sy + ph - st.px(8) - ty, iw * 0.8)
    if ih > st.px(20) then
      for i, pic in ipairs(rest) do
        W.picture_in(pic, sx + st.px(8) + (i - 1) * (iw + st.px(6)), sy + ph - st.px(8) - ih, iw, ih)
      end
    end
  end
  -- the lists, side by side under their titles (the page's frames under them: a press beside a list does what the
  -- game's does there, nothing)
  local ly = top + prev_h + st.px(10)
  for _, c in ipairs(p.frames) do
    if c.state ~= "disabled" then W.zone(c, x, ly, w, list_h, win, { focusable = false }) end
  end
  local n = #p.lists
  local lw = (w - (n - 1) * st.px(10)) / n
  for i, l in ipairs(p.lists) do
    local lx = x + (i - 1) * (lw + st.px(10))
    local head = p.heads[i]
    W.list(l, lx, ly, lw, list_h, win, { header = head and { head } or nil, size = fs, stripes = true })
  end
  -- the foot
  gfx.rect(x - pad, fy - st.px(8), w + 2 * pad, 1, C.sep)
  local bx = x
  if p.back then
    local label = txt.label(W.label_of(p.back))
    if label == "" then label = txt.tr("Back") end
    local bw = W.bw(label, fs, "back")
    W.button(p.back, bx, fy, bw, bh, win, { label = label, icon = "back", size = fs })
    bx = bx + bw + st.px(8)
  end
  local right = x + w
  if p.default then
    local label = txt.label(W.label_of(p.default))
    local bw = math.max(st.px(150), W.bw(label, st.fs(14), "play", true))
    right = right - bw
    W.button(p.default, right, fy, bw, bh, win, { default = true, icon = "play", icon_color = C.good, size = st.fs(14), label = label })
    right = right - st.px(10)
  end
  for _, c in ipairs(p.buttons) do
    local label = txt.label(W.label_of(c))
    if label == "" then
      -- a button the game draws without a caption: its tooltip, else the name of the page it opens
      local tg = (c.targets or {})[1]
      label = (c.tooltip and txt.trim(c.tooltip) ~= "") and txt.trim(c.tooltip) or (tg and txt.label(tg:gsub("[_%-]+", " ")) or "…")
    end
    local bw = math.min(W.bw(label, fs), st.px(200))
    if bx + bw > right then bw = math.max(st.px(30), right - bx) end
    W.button(c, bx, fy, bw, bh, win, { label = label, size = fs })
    bx = bx + bw + st.px(6)
  end
  for _, c in ipairs(p.toggles) do
    local label = txt.label(W.label_of(c))
    local bw = math.min(st.tw(st.f.regular, fs, label) + st.px(30), st.px(240))
    if bx + bw > right then bw = math.max(st.px(30), right - bx) end
    W.check(c, bx, fy, bw, bh, win, { size = fs, label = label })
    bx = bx + bw + st.px(6)
  end
  return true
end

-- The engine's chart: the torque (blue) and the power (orange) over the revolutions, the rev limit in red; each curve
-- on its own scale, its peak written.
function panes.engine_chart(x, y, w, h, curve, rev_limit, imperial)
  local C = st.c
  st.sunken(x, y, w, h, C.paper)
  local fs = st.fs(11)
  local lh = st.lh(st.f.mono, fs)
  local gx, gy, gw, gh = x + st.px(6), y + lh + st.px(6), w - st.px(12), h - lh * 2 - st.px(12)
  if gw < 20 or gh < 20 then return end
  local rmax, tmax, pmax = rev_limit or 0, 0, 0
  local pts = {}
  for _, c in ipairs(curve) do
    local rpm, nm = c.rpm or c[1] or 0, c.nm or c[2] or 0
    local kw = nm * rpm * 2 * math.pi / 60 / 1000
    pts[#pts + 1] = { rpm, nm, kw }
    rmax, tmax, pmax = math.max(rmax, rpm), math.max(tmax, nm), math.max(pmax, kw)
  end
  if rmax <= 0 or tmax <= 0 then return end
  for i = 1, 4 do gfx.rect(gx, gy + gh * i / 4, gw, 1, C.grid) end
  for i = 1, 4 do gfx.rect(gx + gw * i / 5, gy, 1, gh, C.grid) end
  gfx.rect(gx, gy + gh, gw, 1, C.ink4)
  gfx.rect(gx, gy, 1, gh, C.ink4)
  local function X(r) return gx + r / rmax * gw end
  for pass = 1, 2 do
    local col = pass == 1 and C.blue or C.warn
    local px, py
    for _, p in ipairs(pts) do
      -- (the points past the rev limit can be negative, the engine braking: kept on the axis)
      local v = math.max(0, math.min(1, pass == 1 and p[2] / tmax or p[3] / math.max(1e-6, pmax)))
      local qx, qy = X(p[1]), gy + gh - v * gh * 0.92
      if px then gfx.line(px, py, qx, qy, math.max(1.5, st.u * 2), col) end
      px, py = qx, qy
    end
  end
  if rev_limit and rev_limit > 0 then
    local rx = X(rev_limit)
    for yy = gy, gy + gh - 4, 8 do gfx.rect(rx, yy, 1, 4, C.bad) end
  end
  local tq = imperial and string.format("%.0f lb-ft", tmax * 0.7376) or string.format("%.0f N·m", tmax)
  local pw = imperial and string.format("%.0f hp", pmax / 0.7457) or string.format("%.0f kW", pmax)
  gfx.text(st.f.mono, fs, x + st.px(6), y + st.px(3), tq, C.blue)
  gfx.text(st.f.mono, fs, x + w - st.px(6), y + st.px(3), pw, C.warn, "right")
  gfx.text(st.f.mono, fs, x + w - st.px(6), y + h - lh - st.px(3), string.format("%.0f rpm", rmax), C.ink3, "right")
end

function panes.register(L)
  for _, n in ipairs({ "VEHICLE_PAGE", "VEHICLE_PAGE_INFORMATION", "VEHICLE_PAGE_SKINS", "VEHICLE_PAGE_PARTS", "OWNED_VEHICLE_PAGE",
    "CLIENT TEAM SELECT", "CLIENT_TEAM-SELECT_INFO", "CLIENT_TEAM-SELECT_SKINS", "CLIENT_TEAM-SELECT_PARTS", "SELECTCIRCUITPAGE",
    "PROFILE_RACING_SERIES", "PROFILE_HELMET", "PROFILE_NATIONALITY", "PROFILE_TEAM", "CAREER_SEASON_SELECT", "CAREER_VEHICLE_SELECT",
    "CAREER_PAGE_ONE", "CAREER_NEXT_RACE", "CAREER NEXT RACE STANDINGS", "REPLAY MINIMIZED", "FIRST_TIME_VEHICLE_PAGE_LISTBOX",
    "FIRST_VEHICLE_PAGE_INFORMATION_LISTBOX", "FIRST_VEHICLE_SKINS_LISTBOX" }) do
    L[n] = panes
  end
end

return panes
