-- Engineer's main menu (design F): the menu of the station on the left (RACE: the game's modes; PREPARE: the car, the
-- circuit, the replays, the settings, the player), your car in the middle (the 3D car on its blueprint floor, its
-- liveries), the next session on the right and "Take the track". Every entry is the game's own: a tab of the main
-- menu's navigation bar (ui.tab, the game's press), a page, a code of the game. Laid out for every class of screen.
local M = { own_rail = true }
local st, kit, generic, data, chrome, C, F, px, fs
local scr
local pending = nil      -- the launch in two steps: the mode's code, then LOAD CIRCUIT on its page
local skin_steps = 0     -- the liveries still to step (one a frame)
local turning = false

function M.init(env)
  st, kit, generic, data, chrome = env.style, env.kit, env.generic, env.data, env.chrome
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

-- The game's entries: the navbar's tabs (branch 1 Customize: player, settings, vehicle; 2 Control: testing, race
-- weekend, race season, replays; 3 Connect: join, create, settings), found by their page or their code.
local function tabs_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c.tabs or {} end
  end
  return {}
end

local function find_tab(tabs, what)
  for _, t in ipairs(tabs) do
    if t.page == what or t.code == what then return t end
  end
end

local MODE_CODE = {
  testday = "Check, then goto practice",
  weekend = "Check, then goto grandprix",
  championship = "Check, then goto championship",
}

local function mode_code()
  return MODE_CODE[game.mode()] or MODE_CODE.weekend
end

-- The menu: the game's navigation bar as the station's list (RACE, PREPARE, ONLINE: the branches' tabs, the current
-- mode lit, its keys 1 to 9), in one column, or two in portrait.
local function current_mode(tab)
  return tab.code ~= nil and tab.code ~= "" and tab.code == mode_code()
end

local function menu(page, x, y, w, cols, row_h)
  return chrome.rail_menu(page, x, y, w, row_h, current_mode, { keys = cols == 1, cols = cols, size = 15 })
end

-- The menu's height (the portrait's panel is drawn before it).
local function menu_height(page, cols, row_h)
  local groups = chrome.rail_entries(page)
  local h = 0
  for gi, g in ipairs(groups) do
    if gi > 1 then h = h + px(10) end
    h = h + px(26) + math.ceil(#g.items / cols) * row_h
  end
  return h
end

-- The profile's card at the foot of the menu (the design's PROFIL, CRÉDITS).
local function profile_card(x, y, w)
  local prof = game.profile()
  local rows = {
    { lang.t("profile.profile", "Profile"), prof and prof.name or "" },
    { lang.t("profile.credits", "Credits"), prof and prof.money_text or "" },
    { lang.t("profile.experience", "Experience"), prof and tostring(prof.experience or 0) or "" },
  }
  local mz = fs(11)
  local lh = math.floor(st.line_h(F.mono_m, mz) * 1.55)
  local h = #rows * lh + px(20)
  st.well(x, y - h, w, h)
  local ry = y - h + px(10)
  for _, r in ipairs(rows) do
    gfx.text(F.mono_m, mz, x + px(12), ry, lang.upper(r[1]), C.muted)
    local vw = w - px(24) - gfx.measure(F.mono_m, mz, lang.upper(r[1])) - px(10)
    gfx.text(F.mono_m, mz, x + w - px(12), ry, gfx.fit(F.mono_m, mz, lang.upper(r[2]), vw), C.text, "right")
    ry = ry + lh
  end
  return h
end

-- The blueprint's floor under the car: the lines running to the horizon, the measuring line.
local function floor(x, y, w, h)
  local fy = y + h * 0.58
  local fh = y + h - fy
  local cx = x + w / 2
  local hz = fy - fh * 0.9
  gfx.clip(x + 1, fy, w - 2, fh - 1)
  local step = px(60)
  local n = math.ceil(w / step) + 8
  for k = -n, n do
    local bx = cx + k * step * 2.2
    local t = fh / (y + h - hz)
    local tx = cx + (bx - cx) * (1 - t)
    gfx.line(tx, fy, bx, y + h, 1, "#FFFFFF0D")
  end
  for k = 1, 6 do
    local ly = fy + fh * (k / 6) ^ 1.6
    gfx.rect(x, ly, w, 1, "#FFFFFF08")
  end
  gfx.gradient(x, fy, w, fh, "#00000000", "#00000099", true)
  gfx.unclip()
end

-- The engine at full throttle (car.sheet's RPMTorque points, as the HDV's engine gives them): the torque in the
-- accent, the power it makes in amber, each to its own peak, the rev limit's line in red: the design's dyno sheet.
local function dyno(sheet, x, y, w, h)
  local pts = {}
  for _, p in ipairs(sheet.curve or {}) do
    local r, t = p[1] or p.rpm, p[2] or p.torque
    if r and t and r > 0 and t > 0 then pts[#pts + 1] = { r, t } end
  end
  if #pts < 3 then return false end
  table.sort(pts, function(a, b) return a[1] < b[1] end)
  local r0, r1 = pts[1][1], pts[#pts][1]
  local lim = (sheet.rev_limit and sheet.rev_limit > 0) and sheet.rev_limit or nil
  if lim and lim * 1.04 < r1 then r1 = lim * 1.04 end
  if r1 <= r0 then return false end
  -- the points up to the chart's end (the last one met on the way)
  local line = {}
  for i, p in ipairs(pts) do
    if p[1] <= r1 then
      line[#line + 1] = p
    elseif i > 1 and pts[i - 1][1] < r1 then
      local a = pts[i - 1]
      line[#line + 1] = { r1, a[2] + (p[2] - a[2]) * (r1 - a[1]) / (p[1] - a[1]) }
    end
  end
  local tmax, pmax = 0, 0
  for _, p in ipairs(line) do
    tmax = math.max(tmax, p[2])
    pmax = math.max(pmax, p[2] * p[1] * math.pi / 30)
  end
  if #line < 3 or tmax <= 0 or pmax <= 0 then return false end
  local imp = sheet.units == "imperial"
  local lz = fs(10)
  local lh = st.line_h(F.mono_m, lz)
  -- the caption, the legend at its right
  local tu, pu = imp and "lb-ft" or "N·m", imp and "hp" or "kW"
  local lgw = gfx.measure(F.mono_m, lz, tu) + gfx.measure(F.mono_m, lz, pu) + px(44)
  st.caption_fit(x, y, lang.t("car.engine", "Engine"), w - lgw - px(8))
  local lx = x + w - lgw + px(4)
  local ly = y + (st.line_h(F.mono_m, fs(11)) - lh) / 2
  gfx.rect(lx, ly + lh / 2, px(12), 2, C.accent)
  lx = lx + px(16) + gfx.text(F.mono_m, lz, lx + px(16), ly, tu, C.text2) + px(8)
  gfx.rect(lx, ly + lh / 2, px(12), 2, C.warn)
  gfx.text(F.mono_m, lz, lx + px(16), ly, pu, C.text2)
  local cy = y + st.line_h(F.mono_m, fs(11)) + px(8)
  local ch = h - (cy - y) - lh - px(4)
  if ch < px(36) then return false end
  -- the grid
  for k = 0, 4 do gfx.rect(x, cy + ch * k / 4, w, 1, k == 4 and "#3A4048" or "#FFFFFF10") end
  local function gx(r) return x + (r - r0) / (r1 - r0) * w end
  local function curve(value, top, color)
    local px0, py0
    for _, p in ipairs(line) do
      local qx, qy = gx(p[1]), cy + ch - value(p) / top * ch * 0.92
      if px0 then gfx.line(px0, py0, qx, qy, 2, color) end
      px0, py0 = qx, qy
    end
  end
  curve(function(p) return p[2] * p[1] * math.pi / 30 end, pmax, C.warn)
  curve(function(p) return p[2] end, tmax, C.accent)
  -- the revs where the curve starts, the rev limit (its line, its figure under the chart) or where the curve ends
  gfx.text(F.mono_m, lz, x, cy + ch + px(3), string.format("%d", math.floor(r0 + 0.5)), C.label)
  if lim and lim > r0 and lim <= r1 then
    gfx.rect(gx(lim), cy, 1, ch, C.bad)
    local lt = lang.upper(lang.t("car.limit", "Limit")) .. string.format(" %d rpm", math.floor(lim + 0.5))
    gfx.text(F.mono_m, lz, x + w, cy + ch + px(3), gfx.fit(F.mono_m, lz, lt, w * 0.7), C.bad, "right")
  else
    gfx.text(F.mono_m, lz, x + w, cy + ch + px(3), string.format("%d rpm", math.floor(r1 + 0.5)), C.label, "right")
  end
  return true
end

-- The car: its caption, its name, series and team, the state, the 3D car on the blueprint, the liveries.
local function car_panel(x, y, w, h, compact)
  st.panel(x, y, w, h)
  -- the design's radial light behind the car
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  gfx.image("images/vignette.png", x - w * 0.15, y - h * 0.1, w * 1.3, h * 1.25, "#000000FF")
  gfx.unclip()
  floor(x, y, w, h)
  local info = car.info()
  local pad = px(28)
  local cap = lang.t("car.yours", "Your car")
  if info and info.number and info.number ~= "" then cap = cap .. " · #" .. info.number end
  st.caption(x + pad, y + px(24), cap, C.accent)
  local name = info and info.name or ""
  local nz = st.fit_size(F.black, fs(compact and 34 or 46), name, w * 0.62 - pad)
  local nty = y + px(24) + st.line_h(F.mono_m, fs(11)) + px(2)
  gfx.text(F.black, nz, x + pad, nty, gfx.fit(F.black, nz, name, w * 0.62 - pad), C.text)
  local ny = nty + st.line_h(F.black, nz)
  local series = game.series()
  local parts = {}
  if series and series.name ~= "" then parts[#parts + 1] = series.name end
  if info and info.team and info.team ~= "" then parts[#parts + 1] = info.team end
  gfx.text(F.body, fs(15), x + pad, ny, gfx.fit(F.body, fs(15), table.concat(parts, " · "), w * 0.62 - pad), C.muted)
  local sheet = car.sheet and car.sheet() or nil
  -- the facts on the right (the design's PUISSANCE / MASSE / RÉPARTITION grid): what the game says of the car
  if info and not compact then
    local facts = {}
    -- the car's sheet as the vehicle page computes it (the design's PUISSANCE / MASSE grid), in the profile's units
    if sheet then
      local imp = sheet.units == "imperial"
      if sheet.power and sheet.power > 0 then
        local v = imp and string.format("%d hp", math.floor(sheet.power / 745.7 + 0.5)) or string.format("%d kW", math.floor(sheet.power / 1000 + 0.5))
        if sheet.power_rpm and sheet.power_rpm > 0 then v = v .. string.format(" @ %d", math.floor(sheet.power_rpm + 0.5)) end
        facts[#facts + 1] = { lang.t("car.power", "Power"), v }
      end
      if sheet.torque and sheet.torque > 0 then
        local v = imp and string.format("%d lb-ft", math.floor(sheet.torque * 0.7376 + 0.5)) or string.format("%d N\u{B7}m", math.floor(sheet.torque + 0.5))
        facts[#facts + 1] = { lang.t("car.torque", "Torque"), v }
      end
      if sheet.mass and sheet.mass > 0 then
        facts[#facts + 1] = { lang.t("car.mass", "Mass"), imp and string.format("%d lb", math.floor(sheet.mass * 2.2046 + 0.5)) or string.format("%d kg", math.floor(sheet.mass + 0.5)) }
      end
      if sheet.gears and sheet.gears > 0 then facts[#facts + 1] = { lang.t("car.gears", "Gears"), tostring(sheet.gears) } end
      if sheet.fuel_max and sheet.fuel_max > 0 then
        facts[#facts + 1] = { lang.t("car.tank", "Tank"), imp and string.format("%.1f gal", sheet.fuel_max * 0.26417) or string.format("%d L", math.floor(sheet.fuel_max + 0.5)) }
      end
    end
    if info.classes and info.classes ~= "" then facts[#facts + 1] = { lang.t("car.class", "Class"), info.classes } end
    if info.skins and info.skins > 0 then facts[#facts + 1] = { lang.t("car.liveries", "Liveries"), tostring(info.skins) } end
    local state = info.state == "owned" and lang.t("car.owned", "Owned")
      or info.state == "buy" and ((info.price or 0) > 0 and (info.price_text .. " cr") or lang.t("car.free", "Available"))
      or lang.t("car.locked", "Locked")
    facts[#facts + 1] = { lang.t("car.state", "State"), state }
    local mz = fs(12)
    local fy = y + px(26)
    for _, f in ipairs(facts) do
      local vw = gfx.measure(F.mono_m, mz, f[2])
      vw = math.min(vw, w * 0.3)
      gfx.text(F.mono_m, mz, x + w - px(24), fy, gfx.fit(F.mono_m, mz, f[2], vw), C.text, "right")
      gfx.text(F.mono_m, mz, x + w - px(24) - vw - px(18), fy, lang.upper(f[1]), C.muted, "right")
      fy = fy + st.line_h(F.mono_m, mz) + px(6)
    end
  end
  -- the engine's curve under the name, at the car's left (not in the compact layouts)
  local top = ny + px(36)
  local bottom = y + h - px(70)
  if sheet and not compact then
    local dw, dh = math.min(px(300), w * 0.3), px(124)
    local dy = ny + st.line_h(F.body, fs(15)) + px(18)
    if dy + dh < bottom - px(90) then dyno(sheet, x + pad, dy, dw, dh) end
  end
  -- the 3D car
  local cx, cw, ch = x + px(10), w - px(20), bottom - top
  if ch > px(60) then
    car.view(cx, top, cw, ch, { dist = compact and 4.6 or 4.2, height = 0.35 })
    M.car_box = { cx, top, cw, ch }
    -- the blueprint's measuring line under the car
    local my = bottom - px(4)
    gfx.rect(cx + cw * 0.18, my, cw * 0.64, 1, "#7E8792")
    gfx.rect(cx + cw * 0.18, my - px(6), 1, px(12), "#7E8792")
    gfx.rect(cx + cw * 0.82, my - px(6), 1, px(12), "#7E8792")
    kit.hit({ key = "car3d", x = cx, y = top, w = cw, h = ch, nav = false,
      drag = function(ev, phase)
        turning = phase ~= "up"
        car.turn(phase ~= "up", ev.x, ev.y)
      end })
  end
  -- the liveries: the arrows, a cell for each (the one shown lit), its name, "3 / 7"
  local ly = y + h - px(56)
  local lh = px(34)
  local lx = x + px(24)
  local lw = st.caption(lx, ly + (lh - fs(11) * 1.3) / 2, lang.t("car.liveries", "Liveries"))
  lx = lx + lw + px(14)
  local skins = info and info.skins or 0
  local cur = info and info.skin or 0
  local function arrow(ax, dir)
    local key = "skin" .. dir
    st.button(ax, ly, lh, lh, dir < 0 and "‹" or "›", { hot = kit.hot(key), focus = kit.focused(key), size = 18, font = F.bold })
    kit.hit({ key = key, x = ax, y = ly, w = lh, h = lh, act = function() car.skin(dir) end })
  end
  if skins > 1 then
    arrow(lx, -1)
    lx = lx + lh + px(8)
    local count = string.format("%d / %d", cur, skins)
    local cz = fs(12)
    local countw = gfx.measure(F.mono_m, cz, count) + px(10)
    local room = x + w - px(24) - countw - lh - px(16) - lx
    local sw = px(56)
    local show = math.max(0, math.min(skins, math.floor((room + px(8)) / (sw + px(8)))))
    if show >= 2 then
      local first = math.max(1, math.min(cur - math.floor(show / 2), skins - show + 1))
      for k = first, first + show - 1 do
        local key = "sk" .. k
        local on = k == cur
        st.rbox(lx, ly, sw, lh, px(3), on and C.accent or (kit.hot(key) and C.text2 or C.btn_line), on and "#0B2A36" or "#1B1E22")
        gfx.text(F.mono_m, cz, lx, ly + (lh - st.line_h(F.mono_m, cz)) / 2, tostring(k), on and C.text or C.muted, "center", sw)
        kit.hit({ key = key, x = lx, y = ly, w = sw, h = lh, act = function() skin_steps = k - cur end })
        lx = lx + sw + px(8)
      end
    else
      local nm = info.skin_name or ""
      local nw = math.max(0, room)
      gfx.text(F.medium, cz, lx, ly + (lh - st.line_h(F.medium, cz)) / 2, gfx.fit(F.medium, cz, nm, nw), C.text2)
      lx = lx + nw
    end
    arrow(lx, 1)
    gfx.text(F.mono_m, cz, x + w - px(24), ly + (lh - st.line_h(F.mono_m, cz)) / 2, count, C.muted, "right")
  elseif info then
    gfx.text(F.medium, fs(13), lx, ly + (lh - st.line_h(F.medium, fs(13))) / 2, gfx.fit(F.medium, fs(13), info.skin_name or "", x + w - lx - px(24)), C.text2)
  end
end

-- The next session: the mode, the circuit, the facts, "Change circuit".
local function mode_label(page)
  for _, g in ipairs(chrome.rail_entries(page)) do
    for _, it in ipairs(g.items) do
      if current_mode(it.tab) then return it.label end
    end
  end
  return ""
end

local function session_panel(page, x, y, w, h)
  st.panel(x, y, w, h)
  local pad = px(16)
  local mode = mode_label(page)
  st.caption_pair(x + pad, y + pad, w - 2 * pad, lang.t("session.next", "Next session"), mode)
  local track = game.track()
  local tname = track and track.name or ""
  local tz = st.fit_size(F.bold, fs(24), tname, w - 2 * pad)
  local ty = y + pad + math.max(px(20), st.line_h(F.mono_m, fs(11)) + px(4))
  gfx.text(F.bold, tz, x + pad, ty, gfx.fit(F.bold, tz, tname, w - 2 * pad), C.text)
  local cy = ty + st.line_h(F.bold, tz) + px(10)
  -- the cells: the series, the mode, the opponents when the interface knows them
  local cells = {}
  local series = game.series()
  if series and series.season and series.season ~= "" then cells[#cells + 1] = { lang.t("session.season", "Season"), series.season } end
  if game.opponents then cells[#cells + 1] = { lang.t("session.opponents", "AI"), tostring(game.opponents()) } end
  -- the race as the profile sets it (game.next: its laps, time or distance, its start)
  local nx = game.next and game.next() or nil
  if nx and nx.race_laps then
    local laps = string.format("%d %s", nx.race_laps, lang.t("session.laps", "laps"))
    local mins = string.format("%d %s", nx.race_minutes or 0, lang.t("session.minutes", "min"))
    local f = nx.finish_index
    local race = f == 0 and string.format("%d %%", math.floor((nx.race_length or 0) * 100 + 0.5)) or f == 2 and mins
      or f == 3 and (laps .. " + " .. mins) or laps
    cells[#cells + 1] = { lang.t("session.race", "Race"), race }
  end
  if nx and nx.start_time and nx.start_time ~= "" then cells[#cells + 1] = { lang.t("session.start", "Start"), nx.start_time } end
  local prof = game.profile()
  local cw = (w - 2 * pad - px(16)) / 3
  local cellh = math.max(px(52), st.line_h(F.mono_m, fs(10)) + st.line_h(F.mono_m, fs(15)) + px(14))
  if cy + cellh < y + h - px(52) then
    for i = 1, math.min(3, #cells) do
      local cx = x + pad + (i - 1) * (cw + px(8))
      st.well(cx, cy, cw, cellh)
      gfx.text(F.mono_m, fs(10), cx + px(8), cy + px(7), lang.upper(cells[i][1]), C.label)
      gfx.text(F.mono_m, fs(15), cx + px(8), cy + px(7) + st.line_h(F.mono_m, fs(10)) + px(2), gfx.fit(F.mono_m, fs(15), cells[i][2], cw - px(16)), C.text)
    end
    if #cells > 0 then cy = cy + cellh + px(12) end
  end
  -- the weekend's sessions (lit when run) and the weather, on a line
  if nx and cy + px(24) < y + h - px(130) then
    local cz = fs(10)
    local chh = st.line_h(F.mono_m, cz) + px(6)
    local runs = { { "practice", nx.practice }, { "qualifying", nx.qualifying }, { "warmup", nx.warmup }, { "race", true } }
    local weather = (nx.weather and nx.weather ~= "") and nx.weather or nil
    local ww = weather and math.min(gfx.measure(F.mono_m, cz, weather), (w - 2 * pad) * 0.4) + px(8) or 0
    local function labels(short)
      local out, total = {}, 0
      for i, r in ipairs(runs) do
        local k = "session." .. r[1]
        out[i] = lang.upper(short and lang.t(k .. ".short", r[1]:sub(1, 1):upper()) or lang.t(k, r[1]))
        total = total + gfx.measure(F.mono_m, cz, out[i]) + px(14) + px(6)
      end
      return out, total
    end
    local names, total = labels(false)
    if total > w - 2 * pad - ww then names, total = labels(true) end
    local sx = x + pad
    for i, r in ipairs(runs) do
      local on = r[2] == true
      local bw = gfx.measure(F.mono_m, cz, names[i]) + px(14)
      st.rbox(sx, cy, bw, chh, px(3), on and C.accent_line or C.well_line, on and "#0B2A36" or "#121417")
      gfx.text(F.mono_m, cz, sx, cy + px(3), names[i], on and C.text or C.dim, "center", bw)
      sx = sx + bw + px(6)
    end
    if weather then
      gfx.text(F.mono_m, cz, x + w - pad, cy + px(3), gfx.fit(F.mono_m, cz, weather, ww - px(8)), C.text2, "right")
    end
    cy = cy + chh + px(10)
  end
  local bh = px(38)
  local by = y + h - pad - bh
  -- the circuit's map (its picture of the menus), between the facts and the button
  local t = game.track()
  local mh = by - px(10) - cy
  local vmap = data.track_map()
  if vmap and vmap.path and #vmap.path > 2 and mh > px(60) then
    -- the circuit seen from above (its AIW's path), the design's track in the accent
    st.well(x + pad, cy, w - 2 * pad, mh)
    data.draw_map(vmap, x + pad + px(10), cy + px(10), w - 2 * pad - px(20), mh - px(20), { color = C.accent, width = 3, under = 7 })
  elseif t and t.map and t.map ~= "" and mh > px(60) then
    local mw = w - 2 * pad
    st.well(x + pad, cy, mw, mh)
    local iw, ih = 0, 0
    local side = math.min(mw - px(16), mh - px(16))
    gfx.game_image(t.map, x + pad + (mw - side) / 2, cy + (mh - side) / 2, side, side)
  end
  local key = "chg"
  st.button(x + pad, by, w - 2 * pad, bh, lang.t("session.change", "Change circuit"), { hot = kit.hot(key), focus = kit.focused(key), size = 14 })
  kit.hit({ key = key, x = x + pad, y = by, w = w - 2 * pad, h = bh, act = function() ui.code(mode_code()) end })
end

-- The station's log: the session's laps when there are, else the career's figures.
local function form_panel(x, y, w, h)
  st.panel(x, y, w, h)
  local pad = px(16)
  local prof = game.profile()
  st.caption(x + pad, y + pad, lang.t("profile.career", "Career"))
  local mz = fs(13)
  local rows = {
    { lang.t("profile.credits", "Credits"), prof and prof.money_text or "" },
    { lang.t("profile.experience", "Experience"), prof and tostring(prof.experience or 0) or "" },
  }
  local info = car.info()
  if info and info.state == "buy" and (info.price or 0) > 0 then rows[#rows + 1] = { lang.t("car.price", "Price"), info.price_text } end
  -- the profile's records on the next circuit (its best lap by class, as its stats page lists them)
  if game.records then
    local t = game.track()
    local recs = t and t.name and game.records(t.name) or nil
    local list = recs and recs[1] and recs[1].records or {}
    for _, r in ipairs(list) do
      if r.best and r.best > 0 and #rows < 6 then
        local cls = (r.class == "*" or not r.class) and lang.t("records.all", "Every class") or r.class
        rows[#rows + 1] = { lang.t("records.best", "Best lap") .. " \u{B7} " .. cls, game.laptime(r.best) }
      end
    end
  end
  local ry = y + pad + px(24)
  for _, r in ipairs(rows) do
    if ry + st.line_h(F.mono_m, mz) > y + h - px(8) then break end
    gfx.text(F.medium, mz, x + pad, ry, r[1], C.muted)
    gfx.text(F.mono_m, mz, x + w - pad, ry, r[2], C.text, "right")
    gfx.rect(x + pad, ry + st.line_h(F.mono_m, mz) + px(5), w - 2 * pad, 1, C.row_line)
    ry = ry + st.line_h(F.mono_m, mz) + px(12)
  end
end

-- "Take the track": the mode's circuit page, then its LOAD CIRCUIT.
local function go()
  pending = { stage = 1, frames = 0 }
end

local function go_button(x, y, w, h)
  local key = "go"
  st.primary(x, y, w, h, lang.t("track.go", "Take the track"), lang.upper(lang.t("key.enter", "Enter")), { hot = kit.hot(key) })
  if kit.focused(key) then st.frame(x - 2, y - 2, w + 4, h + 4, C.accent_line) end
  kit.hit({ key = key, x = x, y = y, w = w, h = h, act = go, name = "go" })
end

local function run_pending()
  if skin_steps ~= 0 then
    local dir = skin_steps > 0 and 1 or -1
    car.skin(dir)
    skin_steps = skin_steps - dir
  end
  if not pending then return end
  pending.frames = pending.frames + 1
  if pending.stage == 1 then
    -- the mode's code opens its circuit page; its widgets are pressed from the next frame (the page's model then)
    ui.code(mode_code())
    pending.stage = 2
  elseif pending.stage == 2 then
    local b = ui.control("APP_BUTTON_CIRCUITSELECT")
    if b and b.state == "shown" and ui.press(b.id) then
      pending = nil
    elseif pending.frames > 30 then
      pending = nil
    end
  end
end

function M.draw(page, body, under)
  M.car_box = nil
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local cls = scr.class
  local eh = px(40)
  if cls == "stacked" then
    -- portrait: the car on top, the menu in a grid of two columns, the session, the button across the width
    local car_h = math.floor(h0 * 0.32)
    car_panel(x0, y0, w0, car_h, true)
    local my = y0 + car_h + px(14)
    local row_h = px(46)
    local mh = px(16) + menu_height(page, 2, row_h) + px(12) + eh + px(8)
    st.panel(x0, my, w0, mh)
    local mb = menu(page, x0 + px(10), my + px(16), w0 - px(20), 2, row_h)
    chrome.exit_entry(page, x0 + px(10), mb + px(8), (w0 - px(30)) / 2, eh)
    local sy = my + mh + px(14)
    local bh = px(70)
    local sh = y0 + h0 - sy - bh - px(14)
    if sh > px(140) then session_panel(page, x0, sy, w0, sh) end
    go_button(x0, y0 + h0 - bh, w0, bh)
  elseif cls == "compact" then
    -- 4:3, 5:4, 3:2: the menu on the left (280 s), the car, the session and the button under it
    local mw = px(280)
    st.panel(x0, y0, mw, h0)
    local row_h = h0 > px(700) and px(42) or px(36)
    local mb = menu(page, x0, y0 + px(14), mw, 1, row_h)
    chrome.exit_entry(page, x0, math.min(mb + px(6), y0 + h0 - eh - px(6)), mw, eh)
    local cx, cw = x0 + mw + px(20), w0 - mw - px(20)
    local sh = math.floor(h0 * 0.34)
    car_panel(cx, y0, cw, h0 - sh - px(14), true)
    local sy = y0 + h0 - sh
    local half = (cw - px(14)) / 2
    session_panel(page, cx, sy, half, sh)
    local bh = px(70)
    form_panel(cx + half + px(14), sy, half, sh - bh - px(14))
    go_button(cx + half + px(14), y0 + h0 - bh, half, bh)
  else
    -- standard and wider: the design as it is (menu 300, aside 380), the middle takes the rest
    local mw, aw = px(300), px(380)
    st.panel(x0, y0, mw, h0, { shadow = true })
    local mb = menu(page, x0, y0 + px(16), mw, 1, px(44))
    local card_room = y0 + h0 - mb - eh - px(24)
    local cy = mb + px(6)
    chrome.exit_entry(page, x0, cy, mw, eh)
    if card_room > px(100) then profile_card(x0 + px(16), y0 + h0 - px(16), mw - px(32)) end
    local cx, cw = x0 + mw + px(20), w0 - mw - aw - px(40)
    car_panel(cx, y0, cw, h0, false)
    local ax = x0 + w0 - aw
    local bh = px(70)
    local sh = math.min(px(330), math.floor((h0 - bh - px(28)) * 0.62))
    session_panel(page, ax, y0, aw, sh)
    local fy = y0 + sh + px(14)
    local fh = y0 + h0 - bh - px(14) - fy
    if fh > px(90) then form_panel(ax, fy, aw, math.min(fh, px(200))) end
    go_button(ax, y0 + h0 - bh, aw, bh)
  end
end

-- Each frame, whatever page shows: the launch goes on on the circuit's page the mode's code opened.
function M.frame()
  run_pending()
end

function M.input(ev, page)
  if ev.type == "key" and ev.key == "char" and ev.char and ev.char:match("^%d$") then
    local n = tonumber(ev.char)
    local k = 0
    for _, g in ipairs(chrome.rail_entries(page)) do
      for _, it in ipairs(g.items) do
        k = k + 1
        if k == n then
          kit.last_tab = it.tab
          ui.tab(it.tab.branch, it.tab.index)
          return true
        end
      end
    end
  end
  if ev.type == "key" and ev.key == "enter" and not kit.has_focus() then
    go()
    return true
  end
  return false
end

return M
