-- Telemetry's garage (the design's setup sheet): the page's settings in groups under their headings, each a yellow
-- label, its value between its - and + keys, and its change from the setup the session started with (the theme keeps
-- each value the first time a garage page shows it, or the interface's game.setup() when it has one); the four corners'
-- pages side by side (left and right); a data screen at the right with every setting changed, the gearbox's chart (the
-- engine's speed against the car's at each gear, from the ratios and the rev limit) and the current setup's file. The
-- setup files' page and the basic page keep the game's places inside the panel.
local M = { pages = { "ADVANCEDGARAGEPAGE1", "ADVANCEDGARAGEPAGE5", "ADVANCED PAGE 6 (DAMPERS)", "ADVANCED PAGE 7 GARAGE",
  "BASIC GARAGE SETUPS", "GARAGEPAGE", "GARAGE FILE MANAGER" } }
local st, generic, frame, data, kit, C, F
local sheet = require("sheet")
local scr

local SHEET = { ["ADVANCEDGARAGEPAGE1"] = true, ["ADVANCEDGARAGEPAGE5"] = true, ["ADVANCED PAGE 6 (DAMPERS)"] = true }

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
  sheet.init(style, gen, dat, kt)
end

function M.resize(screen)
  scr = screen
  sheet.resize(screen)
end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

-- ---- the data screen at the right ----

-- The gearbox: each gear's line, the engine's speed against the car's (the overall ratios in the values' brackets).
local function gear_chart(page, x, y, w, h)
  local gears = {}
  local limit
  for _, c in ipairs(page.controls) do
    local k = c.kind
    if k:find("^APP_SPINBOX_GARAGE_GEAR") and k ~= "APP_SPINBOX_GARAGE_GEARFINAL" and k ~= "APP_SPINBOX_GARAGE_GEARREVERSE" then
      local overall = (c.value or ""):match("%(([%d%.]+)%)")
      if overall then gears[#gears + 1] = { r = tonumber(overall), name = trim(c.caption or "") } end
    elseif k == "APP_SPINBOX_GARAGE_REVLIMITER" then
      limit = data.number(c.value)
    end
  end
  if #gears < 2 then return false end
  table.sort(gears, function(a, b) return a.r > b.r end)
  limit = limit or 1
  st.screen(x, y, w, h, px(6))
  gfx.rect(x + 1, y + 1, w - 2, h - 2, C.accent_bg)
  local hy = kit.heading(x + px(12), y + px(8), w - px(24), lang.t("garage.gears", "Gearbox: engine against speed"), px(15))
  local gx, gy, gw, gh = x + px(52), hy + px(8), w - px(64), y + h - hy - px(8) - px(28)
  if gh < px(40) then return true end
  for i = 1, 3 do gfx.rect(gx, gy + gh * i / 4, gw, 1, C.accent_line) end
  for i = 1, 5 do gfx.rect(gx + gw * i / 6, gy, 1, gh, C.accent_line) end
  gfx.rect(gx, gy, gw, gh * 0.1, gfx.alpha(C.accent, 0.35))
  st.frame(gx, gy, gw, gh, C.accent)
  -- the speed at the limiter in each gear is limit / overall ratio: the top gear's is the chart's right edge
  local vmax = 1 / gears[#gears].r
  local lo = 0.35
  local pts = { gx, gy + gh }
  for i, g in ipairs(gears) do
    local v = (1 / g.r) / vmax
    pts[#pts + 1] = gx + gw * v
    pts[#pts + 1] = gy + gh * 0.1
    if gears[i + 1] then
      local drop = gears[i + 1].r / g.r -- the engine's speed after the change, as a share of the limiter's
      pts[#pts + 1] = gx + gw * v
      pts[#pts + 1] = gy + gh * 0.1 + (gh * 0.9) * (1 - drop)
    end
    gfx.text(F.mono, px(12), gx + gw * v - px(4), gy + gh + px(4), tostring(i), C.muted, "right")
  end
  kit.polyline(pts, len(2), C.text)
  local ls = limit >= 1000 and string.format("%d", limit) or ""
  gfx.text(F.mono, px(12), gx - px(6), gy + gh * 0.1 - px(6), ls, C.muted, "right")
  local sl = lang.t("garage.speed", "speed →")
  gfx.text(st.mono_font(sl), px(12), gx + gw, gy + gh + px(4) + px(12), sl, C.dim, "right")
  return true
end

local function change_line(x, ry, w, rh, fs, left, mid, delta)
  st.label(F.semi, fs, x, ry, w * 0.44, rh, gfx.fit(F.semi, fs, left, w * 0.44), C.label)
  local f = st.mono_font(mid)
  local mw = w * 0.56 - px(64)
  st.label(f, fs, x + w * 0.46, ry, mw, rh, gfx.fit(f, fs, mid, mw), C.text)
  if delta then st.label(F.mono, fs, x + w - px(62), ry, px(62), rh, delta, delta:sub(1, 1) == "+" and C.good or C.bad, "right") end
end

-- The setup's changes: from the factory's (game.setup, every line of the garage) and since the start of the session
-- (the values the pages showed), each its label, its value, its change.
local function changes_box(page, x, y, w, h)
  st.screen(x, y, w, h, px(6))
  local pad = px(12)
  local fs = px(14)
  local rh = math.floor(fs * 1.7)
  local ry = y + px(8)
  local fac, total = data.factory_changes()
  if h < px(150) then
    -- little room: the two counts and the reference key (the changed values are lit in the sheet)
    local ry2 = ry
    if fac then
      ry2 = kit.heading(x + pad, ry, w - 2 * pad, string.format(lang.t("garage.factory", "From the factory setup: %d of %d"), #fac, total), px(15)) + px(8)
    end
    local bw = math.min(px(150), w * 0.38)
    kit.heading(x + pad, ry2, w - 2 * pad - bw - px(8), lang.t("garage.changes", "Changes from the start") .. " · " .. #data.setup_changes(), px(15))
    kit.button(x + w - pad - bw, ry2 - px(2), bw, px(26), lang.t("garage.reference", "Set as start"), function() data.setup_rebase() end, nil, { size = px(13) })
    return
  end
  if fac then
    ry = kit.heading(x + pad, ry, w - 2 * pad, string.format(lang.t("garage.factory", "From the factory setup: %d of %d"), #fac, total), px(15)) + px(6)
    local room = math.floor((y + h * 0.55 - ry) / rh)
    for i, c in ipairs(fac) do
      if i > room then
        gfx.text(F.mono, px(12), x + w - pad, ry, string.format("+%d", #fac - room + 1), C.dim, "right")
        ry = ry + rh
        break
      end
      local grp = (c.group and c.group ~= "GENERAL") and (c.group .. " · ") or ""
      local d = (c.steps > 0 and "+" or "−") .. tostring(math.abs(c.steps))
      change_line(x + pad, ry, w - 2 * pad, rh, fs, grp .. (c.label or ""), c.text or "", d)
      ry = ry + rh
    end
    if #fac == 0 then
      st.label(F.medium, fs, x + pad, ry, w - 2 * pad, rh, lang.t("garage.asfactory", "The factory setup."), C.dim)
      ry = ry + rh
    end
    ry = ry + px(8)
    gfx.rect(x + pad, ry - px(4), w - 2 * pad, 1, C.grid)
  end
  local hy = kit.heading(x + pad, ry, w * 0.58, lang.t("garage.changes", "Changes from the start"), px(15))
  -- the reference key: the values now become the start
  local bw = math.min(px(150), w * 0.38)
  kit.button(x + w - pad - bw, ry - px(2), bw, px(26), lang.t("garage.reference", "Set as start"), function() data.setup_rebase() end, nil, { size = px(13) })
  local ch = data.setup_changes()
  ry = hy + px(10)
  if #ch == 0 then
    st.label(F.medium, fs, x + pad, ry, w - 2 * pad, rh, lang.t("garage.nochange", "No change yet."), C.dim)
    return
  end
  for _, c in ipairs(ch) do
    if ry + rh > y + h - pad then
      gfx.text(F.mono, px(12), x + w - pad, ry, string.format("+%d", #ch), C.dim, "right")
      break
    end
    local grp = c.group and c.group ~= "" and (st.caps(c.group) .. " · ") or ""
    change_line(x + pad, ry, w - 2 * pad, rh, fs, grp .. trim(c.caption), trim(c.from) .. " → " .. trim(c.to), data.setup_delta(c.from, c.to))
    ry = ry + rh
  end
end

-- The car seen from above with its tyres (game.hud's tyres: the three tread zones' temperatures, the pressure, the
-- wear, the brake's temperature) and the engine's oil and water: the design's garage view. 0 without the data.
local function tyre_view(x, y, w, h)
  local hd = game.hud()
  if not hd or not hd.tyres or #hd.tyres < 4 then return 0 end
  h = math.min(h, w * 0.78)
  if h < px(150) then return 0 end
  -- the figures of each tyre at the sides (its zones' temperatures; its pressure and wear): the widest leaves the room
  -- of the car and its tyres between them
  local fs = math.max(11, px(13))
  local lines, labw = {}, 0
  for i, ty in ipairs(hd.tyres) do
    if i > 4 then break end
    local zones = ty.temps or {}
    local tt = {}
    for z = 1, 3 do tt[#tt + 1] = zones[z] and string.format("%d", math.floor(zones[z] + 0.5)) or "–" end
    local l1 = table.concat(tt, "/") .. " °C"
    local l2 = (ty.pressure and string.format("%d kPa", math.floor(ty.pressure + 0.5)) or "") ..
      (ty.wear and string.format("  %d %%", math.floor(ty.wear * 100 + 0.5)) or "")
    lines[i] = { l1, l2 }
    labw = math.max(labw, (gfx.measure(st.mono_font(l1), fs, l1)), (gfx.measure(F.mono, fs, l2)))
  end
  -- the car and its tyres span 0.493 of the width at full size
  local f = math.min(1, (w - 2 * (labw + px(18))) / (w * 0.493))
  if f < 0.5 then return 0 end
  st.screen(x, y, w, h, px(6))
  local top = kit.heading(x + px(12), y + px(6), w - px(24), lang.t("garage.tyres", "Tyres, brakes, engine"), px(15)) + px(4)
  local cx, cy = x + w / 2, y + h * 0.56
  local bw, bh = w * 0.16 * f, h * 0.66
  -- the body: a long rounded shape, the cockpit darker
  st.round_vgrad(cx - bw / 2, cy - bh / 2, bw, bh, bw * 0.4, bw * 0.4, bw * 0.3, bw * 0.3, C.accent_lo, "#4A0B10")
  gfx.rect(cx - bw * 0.3, cy - bh * 0.08, bw * 0.6, bh * 0.22, "#2A0A0D")
  local function temp_color(t)
    if not t or t <= 0 then return C.dark end
    if t < 60 then return "#4F8BD6" elseif t < 80 then return C.label elseif t < 100 then return "#FF8A3D" end
    return "#E8394A"
  end
  local tw, th = w * 0.045 * f, h * 0.2
  local pos = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } } -- FL, FR, RL, RR
  for i, ty in ipairs(hd.tyres) do
    if i > 4 then break end
    local sx, sy = pos[i][1], pos[i][2]
    local tx = cx + sx * (bw / 2 + tw * 2.2) - tw * 1.5
    local tyy = cy + sy * bh * 0.3 - th / 2
    -- three zones, outside to inside on each side of the car
    local zones = ty.temps or {}
    for z = 1, 3 do
      local zi = sx < 0 and z or (4 - z)
      gfx.rect(tx + (z - 1) * tw, tyy, tw - 1, th, temp_color(zones[zi]))
    end
    st.frame(tx, tyy, tw * 3, th, C.metal_bot)
    local line1, line2 = lines[i][1], lines[i][2]
    local lx = sx < 0 and x + px(10) or x + w - px(10)
    local al = sx < 0 and "left" or "right"
    local _, flh = gfx.measure(F.mono, fs, "Ag")
    local ly = sy < 0 and top or y + h - px(8) - flh * 2.3
    gfx.text(st.mono_font(line1), fs, lx, ly, line1, C.text, al)
    gfx.text(F.mono, fs, lx, ly + fs * 1.3, line2, C.muted, al)
    if ty.brake_temp then
      local bt = string.format("%d°", math.floor(ty.brake_temp + 0.5))
      gfx.text(st.mono_font(bt), 11, tx + tw * 1.5, tyy + th + px(2), bt, C.dim, "center")
    end
  end
  local eng = {}
  if hd.oil then eng[#eng + 1] = lang.t("garage.oil", "Oil") .. string.format(" %d °C", math.floor(hd.oil + 0.5)) end
  if hd.water then eng[#eng + 1] = lang.t("garage.water", "Water") .. string.format(" %d °C", math.floor(hd.water + 0.5)) end
  for i, t in ipairs(eng) do
    gfx.text(st.mono_font(t), px(13), cx, cy - px(18) + (i - 1) * px(18), t, C.text, "center")
  end
  return h + px(10)
end

-- ---- the page ----

function M.draw(page, ctx, passive)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local cy = p.y + px(16)
  if #ctx.subtabs > 0 then
    local sx = p.x + math.max(px(110), big * 0.95)
    cy = frame.subtabs(ctx.subtabs, sx, p.y + px(16), p.x + p.w - px(20) - sx, p.x + big * 0.9, p.x + p.w - px(20)) + px(12)
  end
  -- the data screen at the right (standard and wider), under the sheet (compact, portrait)
  local side = (cls ~= "compact" and cls ~= "stacked") and math.min(px(470), p.w * 0.32) or 0
  local inner = { x = p.x + px(40), y = cy, w = p.w - px(60) - (side > 0 and side + px(20) or 0), h = p.y + p.h - cy - px(16) }
  local below = 0
  local use_sheet = SHEET[page.name]
  -- the line of the page's other keys under the sheet, when it has some
  local foot = 0
  for _, c in ipairs(page.controls) do
    if generic.interactive(c) and not ctx.used[c.id] and c.type ~= "spinner" and c.type ~= "slider" and c.type ~= "check" then
      foot = px(34)
    end
  end
  if side == 0 then
    below = math.floor(inner.h * 0.3)
    if use_sheet then
      -- the sheet first: the data screens under it in the room it leaves; a sheet the whole panel cannot hold gives way
      -- to the game's own places (the generic layout)
      local need = sheet.need(page, ctx.used, inner.w) + foot
      if need > inner.h - below - px(10) then
        local room = inner.h - need - px(10)
        below = room >= px(90) and math.floor(room) or 0
        if need > inner.h then use_sheet = false end
      end
    end
    inner.h = inner.h - below - (below > 0 and px(10) or 0)
  end
  if use_sheet then
    sheet.draw(page, ctx.used, inner.x, inner.y, inner.w, inner.h - foot, { track = true })
    -- what the sheet does not hold (the page's other widgets) in the generic places, under it
    if foot > 0 then kit.leftovers(page, ctx.used, inner.x, inner.y + inner.h - px(30), inner.w, px(28)) end
  else
    -- the setup files and the basic page: the game's places in the panel
    _G.generic_body(page, ctx.used, inner, passive)
    for _, c in ipairs(page.controls) do
      if c.type == "spinner" and c.value and c.value ~= "" then data.setup_seen(page.name, c, "") end
    end
  end
  local sx, sy, sw, sh
  if side > 0 then
    sx, sy, sw, sh = p.x + p.w - px(20) - side, cy, side, p.y + p.h - cy - px(16)
  else
    sx, sy, sw, sh = p.x + px(20), p.y + p.h - px(16) - below, p.w - px(40), below
  end
  if sh > px(80) then
    local gh = 0
    if page.name == "ADVANCEDGARAGEPAGE5" then
      gh = math.floor(sh * 0.45)
      if not gear_chart(page, sx, sy, sw, gh - px(10)) then gh = 0 end
    else
      gh = tyre_view(sx, sy, sw, math.floor(sh * 0.5))
    end
    changes_box(page, sx, sy + gh, sw, sh - gh)
  end
end

function M.input(ev, page)
  return kit.input(ev, page)
end

return M
