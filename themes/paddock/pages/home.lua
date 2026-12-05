-- Paddock's home page (the game's MAIN MENU, design B's main menu): your car in the big card (the menus' 3D car,
-- car.view, its liveries' arrows), the championship to resume, a quick race, the driver, and the series' strip. Every
-- button acts through the game's own navigation (ui.tab: the navbar's tabs; ui.open: a page of the menus).
local H = {}

local st, C, F, W, B, chrome, studio
local scr
local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

function H.init(style, widgets, broadcast, chrome_, studio_)
  st, W, B, chrome, studio = style, widgets, broadcast, chrome_, studio_
  C, F = style.color, style.font
end

function H.resize(screen)
  scr = screen
end

local function T(key, default) return lang.t(key, default) end

local pending = nil -- the launch in progress: {stage, frames}

-- The launch in two steps (called every frame, whatever the page): the race's code opens its circuit page, then LOAD
-- CIRCUIT is pressed there; given up after a second without it.
function H.tick(page)
  if not pending then return end
  pending.frames = pending.frames + 1
  if pending.stage == 1 then
    -- the game's own code of the race's tab (the navbar's "Race": "Check, then goto grandprix")
    ui.code("Check, then goto grandprix")
    pending.stage = 2
  else
    local b = ui.control("APP_BUTTON_CIRCUITSELECT")
    if b and b.state == "shown" then
      ui.press(b.id)
      pending = nil
    elseif pending.frames > 40 then
      pending = nil
    end
  end
end

-- A button of the theme's own (an action through the interface): plain, primary or on the dark card.
local function button(key, x, y, w, h, label, fn, kind, size)
  local hot = W.is_hover(key) or W.is_focus(key)
  local r = sz(10)
  size = size or px(16)
  if kind == "primary" then
    st.round(x, y, w, h, r, hot and C.accent_hover or C.accent)
    st.text_in(F.bold, st.fit_size(F.bold, size, label, w - sz(16)), x + sz(8), y, w - sz(16), h, label, C.on_dark, "center")
  else
    st.card(x, y, w, h, r, hot and "#E8EDF3" or C.soft, C.line)
    st.text_in(F.semi, st.fit_size(F.semi, size, label, w - sz(16)), x + sz(8), y, w - sz(16), h, label, C.ink, "center")
  end
  W.hot(key, x, y, w, h, fn)
  if W.is_focus(key) then W.focus_ring(x, y, w, h, r) end
end

-- ---- the car's card ----

local function car_card(x, y, w, h, compact)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local info = car.info() or {}
  local series = game.series() or {}
  local pad = sz(compact and 20 or 32)
  -- the floor under the car (the design's lower 46 %)
  local fy = y + h * 0.54
  gfx.rect(x + 1, fy, w - 2, y + h - 1 - fy, C.floor)
  gfx.rect(x + 1, fy, w - 2, 1, C.floor_line)
  st.round(x + 1, y + h - sz(13), w - 2, sz(12), sz(11), C.floor)
  -- the texts
  local ls, ns, ms = px(13), px(compact and 32 or 44), px(15)
  local ty = y + sz(compact and 18 or 28)
  -- the buttons on the right (the vehicle's pages)
  local bh = sz(44)
  local buttons = {
    { "home.car", T("change_car", "Change car"), function() W.set_title("VEHICLE_PAGE", T("change_car", "Change car")); ui.tab(1, 2) end },
    { "home.skins", T("liveries", "Liveries"), function() W.set_title("VEHICLE_PAGE_SKINS", T("liveries", "Liveries")); ui.open("VEHICLE_PAGE_SKINS") end },
    { "home.parts", T("upgrades", "Upgrades"), function() W.set_title("VEHICLE_PAGE_PARTS", T("upgrades", "Upgrades")); ui.open("VEHICLE_PAGE_PARTS") end },
  }
  local bfs = px(15)
  local bw_total = 0
  for _, b in ipairs(buttons) do
    b.w = gfx.measure(F.semi, bfs, b[2]) + sz(32)
    bw_total = bw_total + b.w + sz(8)
  end
  local text_w = w - 2 * pad
  local buttons_below = bw_total > w * 0.5
  local bx = x + w - sz(24) - bw_total + sz(8)
  local by = y + sz(24)
  if buttons_below then
    bx = x + pad
    by = y + h - sz(16) - bh
  else
    text_w = w - 2 * pad - bw_total - sz(16)
  end
  gfx.text(F.semi, ls, x + pad, ty, T("your_car", "Your car"), C.muted)
  local nlh = st.lh(F.display, ns)
  gfx.text(F.display, ns, x + pad, ty + st.lh(F.semi, ls), gfx.fit(F.display, ns, info.name or "", text_w), C.ink)
  local parts = {}
  if series.name and series.name ~= "" then parts[#parts + 1] = series.name end
  if info.number and info.number ~= "" then parts[#parts + 1] = "#" .. info.number end
  if (info.skins or 0) > 0 then parts[#parts + 1] = string.format(T("livery_of", "livery %d of %d"), info.skin or 1, info.skins) end
  local line_y = ty + st.lh(F.semi, ls) + nlh
  gfx.text(F.body, ms, x + pad, line_y, gfx.fit(F.body, ms, table.concat(parts, " · "), text_w), C.muted)
  -- the stats at the bottom (what the game knows of the car)
  local stats = {
    { T("team", "Team"), info.team or "" },
    { T("class", "Class"), info.classes or "" },
    { T("livery", "Livery"), info.skin_name or "" },
    { T("status", "Status"), info.state == "owned" and T("owned", "Owned")
      or info.state == "buy" and ((info.price or 0) > 0 and ((info.price_text or "") .. " " .. T("credits", "credits")) or T("for_sale", "For sale"))
      or info.state == "locked" and T("locked", "Locked") or "" },
  }
  local sheet = car.sheet and car.sheet() or nil
  if sheet and (sheet.power or 0) > 0 then
    -- design B's stats: power, mass, engine (the car's sheet as the vehicle page computes it), and the status
    local imperial = sheet.units == "imperial"
    local power = imperial and string.format("%d hp", math.floor(sheet.power / 745.7 + 0.5)) or string.format("%d kW", math.floor(sheet.power / 1000 + 0.5))
    local mass = imperial and string.format("%d lb", math.floor((sheet.mass or 0) * 2.20462 + 0.5)) or string.format("%d kg", math.floor((sheet.mass or 0) + 0.5))
    stats = {
      { T("power", "Power"), power },
      { T("mass", "Mass"), (sheet.mass or 0) > 0 and mass or "" },
      { T("engine", "Engine"), sheet.engine or "" },
      stats[4],
    }
  end
  local per = (w >= sz(900) or not compact) and 4 or 2
  if w < sz(560) then per = 2 end
  local srows = math.ceil(#stats / per)
  local sh = st.lh(F.body, px(12)) + st.lh(F.bold, px(17)) + sz(22)
  local sgap = sz(12)
  local sy = y + h - pad * 0.75 - srows * sh - (srows - 1) * sgap
  if buttons_below then sy = sy - bh - sz(12) end
  local sw = (w - 2 * pad - sgap * (per - 1)) / per
  for i, s in ipairs(stats) do
    local col = (i - 1) % per
    local row = math.floor((i - 1) / per)
    local sx = x + pad + col * (sw + sgap)
    local syy = sy + row * (sh + sgap)
    st.card(sx, syy, sw, sh, sz(10), C.surface, C.line)
    gfx.text(F.body, px(12), sx + sz(14), syy + sz(10), gfx.fit(F.body, px(12), s[1], sw - sz(28)), C.muted)
    gfx.text(F.bold, px(17), sx + sz(14), syy + sz(10) + st.lh(F.body, px(12)), gfx.fit(F.bold, px(17), s[2] ~= "" and s[2] or "–", sw - sz(28)), C.ink)
  end
  -- the car between the texts and the stats; the pointer turns it as the game's showroom
  local cy0 = line_y + st.lh(F.body, ms) + sz(8)
  local cy1 = sy - sz(8)
  local vx, vw = x + sz(8), w - sz(16)
  if cy1 - cy0 > sz(60) then
    car.view(vx, cy0, vw, cy1 - cy0, { dist = 4.4, height = 0.45 })
    W.hot("carturn", vx, cy0, vw, cy1 - cy0, nil, { turn = true, quiet = true })
  end
  -- the liveries' arrows
  if (info.skins or 0) > 1 and cy1 - cy0 > sz(80) then
    local as = sz(48)
    local ay = cy0 + (cy1 - cy0) / 2 - as / 2
    for k, dir in ipairs({ -1, 1 }) do
      local key = "home.skin" .. dir
      local ax = k == 1 and (x + sz(18)) or (x + w - sz(18) - as)
      st.circle(ax + as / 2, ay + as / 2, as / 2, (W.is_hover(key) or W.is_focus(key)) and C.accent_soft or C.surface)
      st.chevron(ax + as / 2, ay + as / 2, as * 0.28, k == 1 and "left" or "right", C.ink)
      W.hot(key, ax, ay, as, as, function() car.skin(dir) end)
      if W.is_focus(key) then W.focus_ring(ax, ay, as, as, as / 2) end
    end
  end
  -- the buttons
  for _, b in ipairs(buttons) do
    button(b[1], bx, by, b.w, bh, b[2], b[3], nil, bfs)
    bx = bx + b.w + sz(8)
  end
end

-- ---- the right column's cards ----

local function champ_card(x, y, w, h)
  st.round(x, y, w, h, sz(12), C.dark)
  local series = game.series() or {}
  local pad = sz(22)
  local cy = y + pad
  gfx.text(F.semi, px(13), x + pad, cy, gfx.fit(F.semi, px(13), T("resume_champ", "Resume the championship"), w - 2 * pad), C.on_dark2)
  cy = cy + st.lh(F.semi, px(13)) + sz(4)
  local ts = px(26)
  local name = series.name or ""
  gfx.text(F.display, ts, x + pad, cy, gfx.fit(F.display, ts, name, w - 2 * pad), C.on_dark)
  cy = cy + st.lh(F.display, ts) + sz(10)
  if series.season and series.season ~= "" and cy + st.lh(F.body, px(14)) < y + h - sz(70) then
    gfx.text(F.body, px(14), x + pad, cy, gfx.fit(F.body, px(14), series.season, w - 2 * pad), C.on_dark2)
  end
  local bh = sz(52)
  button("home.champ", x + pad, y + h - pad - bh, w - 2 * pad, bh, T("continue", "Continue"), function()
    W.set_title("CAREER_SEASON_SELECT", T("championship", "Championship"))
    ui.tab(2, 2)
  end, "primary", px(17))
end

local function race_card(x, y, w, h)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local pad = sz(20)
  local cy = y + pad
  gfx.text(F.bold, px(17), x + pad, cy, gfx.fit(F.bold, px(17), T("quick_race", "Quick race"), w - 2 * pad), C.ink)
  cy = cy + st.lh(F.bold, px(17)) + sz(10)
  local track = game.track() or {}
  local bh = sz(48)
  local room = y + h - pad - bh - sz(10) - cy
  if room > st.lh(F.semi, px(15)) then
    -- the track: its outline is not known to the interface; its name and the session's kind
    local ic = math.min(sz(72), room)
    st.round(x + pad, cy, ic, ic, sz(10), C.soft)
    -- the track's map (its picture of the menus, game.track().map), else the chequered flag
    local drawn = false
    -- the track's outline from its AIW (game.map), else its map picture (the game shows it at 171 x 204: kept in
    -- those proportions)
    drawn = B.track_map(x + pad + sz(6), cy + sz(6), ic - sz(12), ic - sz(12), false)
    if not drawn and track.map and track.map ~= "" then
      local mh = ic - sz(8)
      local mw = mh * 171 / 204
      drawn = gfx.game_image(track.map, x + pad + (ic - mw) / 2, cy + sz(4), mw, mh)
    end
    if not drawn then B.flag_icon(x + pad + ic * 0.2, cy + ic * 0.2, ic * 0.6) end
    gfx.text(F.semi, px(15), x + pad + ic + sz(14), cy + sz(2), gfx.fit(F.semi, px(15), track.name or "", w - 2 * pad - ic - sz(14)), C.ink)
    if room > st.lh(F.semi, px(15)) + st.lh(F.body, px(14)) then
      -- the profile's record here (game.records), else what a race weekend holds
      local line = T("race_weekend", "Practice, qualifying and race")
      local record = nil
      if game.records and track.name and track.name ~= "" then
        local recs = game.records(track.name)
        local best = nil
        for _, t in ipairs(recs or {}) do
          for _, r in ipairs(t.records or {}) do
            if (r.best or 0) > 0 and (not best or r.best < best) then best = r.best end
          end
        end
        if best then record = T("your_record", "Your record") .. " " .. game.laptime(best) end
      end
      -- the next session as the profile keeps it (game.next): its opponents and length, design B's "11 opponents
      -- · 10 laps", then its weather and start
      local nx = game.next and game.next() or nil
      if nx and (nx.opponents or nx.race_laps or nx.race_minutes) then
        local parts = {}
        if nx.opponents then parts[#parts + 1] = string.format("%d %s", nx.opponents, T("opponents", "opponents")) end
        if nx.finish_index == 1 and nx.race_laps then parts[#parts + 1] = string.format("%d %s", nx.race_laps, lang.t("laps_lc", "laps"))
        elseif nx.finish_index == 2 and nx.race_minutes then parts[#parts + 1] = string.format("%d min", nx.race_minutes)
        elseif nx.finish and nx.finish ~= "" then parts[#parts + 1] = nx.finish end
        line = table.concat(parts, " · ")
      elseif record then
        line, record = record, nil
      end
      local lx = x + pad + ic + sz(14)
      local lw = w - 2 * pad - ic - sz(14)
      local ly = cy + sz(2) + st.lh(F.semi, px(15))
      gfx.text(F.body, px(14), lx, ly, gfx.fit(F.body, px(14), line, lw), C.muted)
      ly = ly + st.lh(F.body, px(14))
      local third = {}
      if record then
        third[1] = record
      else
        if nx and nx.weather and nx.weather ~= "" then third[#third + 1] = nx.weather end
        if nx and nx.start_time and nx.start_time ~= "" then third[#third + 1] = nx.start_time end
      end
      if #third > 0 and ly + st.lh(F.body, px(14)) <= cy + room then
        gfx.text(F.body, px(14), lx, ly, gfx.fit(F.body, px(14), table.concat(third, " · "), lw), C.muted)
      end
    end
  end
  local half = (w - 2 * pad - sz(10)) / 2
  local l1, l2 = T("choose_circuit", "Choose the circuit"), T("start_race", "Start a race")
  local need = math.max((gfx.measure(F.semi, 11, l1)), (gfx.measure(F.bold, 11, l2))) + sz(16)
  if need > half and h - pad - (cy - y) > 2 * bh + sz(8) then
    -- too narrow for the two side by side (the longest translation): one over the other
    button("home.circuit", x + pad, y + h - pad - 2 * bh - sz(8), w - 2 * pad, bh, l1, function()
      W.set_title("SELECTCIRCUITPAGE", T("quick_race", "Quick race"))
      ui.tab(2, 1)
    end, nil, px(15))
    button("home.race", x + pad, y + h - pad - bh, w - 2 * pad, bh, l2, function()
      pending = { stage = 1, frames = 0 }
    end, "primary", px(15))
    ui.region("go", x + pad, y + h - pad - bh, w - 2 * pad, bh)
    return
  end
  button("home.circuit", x + pad, y + h - pad - bh, half, bh, T("choose_circuit", "Choose the circuit"), function()
    W.set_title("SELECTCIRCUITPAGE", T("quick_race", "Quick race"))
    ui.tab(2, 1)
  end, nil, px(15))
  -- the launch: the race's circuit page, then its LOAD CIRCUIT (H.tick), the track loaded; named "go" for the tests
  local gx = x + pad + half + sz(10)
  button("home.race", gx, y + h - pad - bh, half, bh, T("start_race", "Start a race"), function()
    pending = { stage = 1, frames = 0 }
  end, "primary", px(15))
  ui.region("go", gx, y + h - pad - bh, half, bh)
end

local function driver_card(x, y, w, h)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local pad = sz(20)
  local prof = game.profile() or {}
  local cy = y + pad
  gfx.text(F.bold, px(17), x + pad, cy, gfx.fit(F.bold, px(17), T("driver", "Driver"), w - 2 * pad), C.ink)
  cy = cy + st.lh(F.bold, px(17)) + sz(8)
  local rows = {
    { prof.name or "", "" },
    { T("credits_title", "Credits"), prof.money_text or "" },
    { T("experience", "Experience"), tostring(prof.experience or 0) },
  }
  local fs = px(15)
  local lh = st.lh(F.body, fs) + sz(6)
  for i, r in ipairs(rows) do
    if cy + lh > y + h - pad then break end
    if i == 1 then
      gfx.text(F.semi, fs, x + pad, cy, gfx.fit(F.semi, fs, r[1], w - 2 * pad), C.ink)
    else
      gfx.text(F.body, fs, x + pad, cy, r[1], C.muted)
      st.tabular(F.bold, fs, x + w - pad, cy, r[2], C.ink, "right")
    end
    cy = cy + lh
  end
  local key = "home.profile"
  local lw = gfx.measure(F.semi, px(14), T("profile", "Profile")) + sz(20)
  if y + h - pad - st.lh(F.semi, px(14)) > cy - sz(4) then
    local ly = y + sz(18)
    st.text_in(F.semi, px(14), x + w - pad - lw, ly, lw, st.lh(F.semi, px(14)) + sz(8), T("profile", "Profile") .. " ›",
      (W.is_hover(key) or W.is_focus(key)) and C.accent_hover or C.accent, "right")
    W.hot(key, x + w - pad - lw, ly, lw, st.lh(F.semi, px(14)) + sz(8), function()
      W.set_title("BASICPROFILEPAGE", T("profile", "Profile"))
      ui.tab(1, 0)
    end)
  end
end

-- ---- the series' strip (design B's footer) ----

local function series_strip(x, y, w, h)
  gfx.rect(0, y, scr.w, h, C.surface)
  gfx.rect(0, y, scr.w, 1, C.line)
  local series = game.series() or {}
  local pad = sz(scr.class == "stacked" and 16 or 40)
  local lx = x + pad
  local ls = px(13)
  local lw = math.min(sz(110), gfx.measure(F.semi, ls, T("series", "Series")) + sz(16))
  local cards = {
    { key = "home.series", title = series.name or "", sub = T("selected", "Selected"), sel = true,
      fn = function() W.set_title("PROFILE_RACING_SERIES", T("series", "Series")); ui.open("PROFILE_RACING_SERIES") end },
    { key = "home.change", title = T("change_series", "Change series"), sub = T("all_series", "Every series installed"),
      fn = function() W.set_title("PROFILE_RACING_SERIES", T("series", "Series")); ui.open("PROFILE_RACING_SERIES") end },
    { key = "home.replays", title = T("replays", "Replays"), sub = T("replays_sub", "Watch and edit"),
      fn = function() W.set_title("REPLAY MINIMIZED", T("replays", "Replays")); ui.tab(2, 3) end },
    { key = "home.online", title = T("online", "Online"), sub = T("online_sub", "Join or host a race"),
      fn = function() ui.tab(3, 0) end },
    { key = "home.settings", title = T("settings", "Settings"), sub = T("settings_sub", "Display, sound, controls"),
      fn = function() W.set_title("BASIC PAGE", T("settings", "Settings")); ui.tab(1, 1) end },
  }
  local avail = w - 2 * pad - lw - sz(14)
  local cw = sz(280)
  local n = math.max(1, math.min(#cards, math.floor((avail + sz(14)) / (math.min(cw, avail) + sz(14)))))
  if n < #cards then cw = (avail - sz(14) * (n - 1)) / n else cw = math.min(cw, (avail - sz(14) * (n - 1)) / n) end
  local ch = h - sz(36)
  local cy = y + (h - ch) / 2
  st.text_in(F.semi, ls, lx, y, lw, h, T("series", "Series"), C.muted)
  local cx = lx + lw + sz(14)
  for i = 1, n do
    local c = cards[i]
    local hot = W.is_hover(c.key) or W.is_focus(c.key)
    if c.sel then
      st.card(cx, cy, cw, ch, sz(10), C.surface, C.accent, sz(2))
    else
      st.card(cx, cy, cw, ch, sz(10), hot and C.soft or C.soft2, C.line)
    end
    local ts, ss = px(15), px(13)
    local l1, l2 = st.lh(F.bold, ts), st.lh(F.body, ss)
    local ty = cy + (ch - l1 - l2) / 2
    gfx.text(F.bold, ts, cx + sz(16), ty, gfx.fit(F.bold, ts, c.title, cw - sz(32)), C.ink)
    gfx.text(F.body, ss, cx + sz(16), ty + l1, gfx.fit(F.body, ss, c.sub, cw - sz(32)), C.muted)
    W.hot(c.key, cx, cy, cw, ch, c.fn)
    if W.is_focus(c.key) then W.focus_ring(cx, cy, cw, ch, sz(10)) end
    cx = cx + cw + sz(14)
  end
end

-- ---- the page ----

function H.draw(page, body, consumed)
  -- the page's own widgets: its showroom (the car card's car), its pictures (the game's art: left out)
  for _, c in ipairs(page.controls) do
    if not c.layer then consumed[c.id] = true end
  end
  local cls = scr.class
  local strip_h = cls == "stacked" and sz(96) or sz(104)
  if scr.h < 560 then strip_h = sz(88) end
  series_strip(body.x, body.y + body.h - strip_h, body.w, strip_h)
  local pad = sz(cls == "stacked" and 16 or (cls == "compact" and 24 or 40))
  local x, y = body.x + pad, body.y + sz(28)
  local w, h = body.w - 2 * pad, body.h - strip_h - sz(28) - sz(28)
  local gap = sz(24)
  if cls == "stacked" then
    local car_h = math.floor(h * 0.48)
    car_card(x, y, w, car_h, true)
    local cy = y + car_h + sz(16)
    local rest = h - car_h - sz(16)
    local each = (rest - sz(16) * 2) / 3
    champ_card(x, cy, w, each)
    race_card(x, cy + each + sz(16), w, each)
    driver_card(x, cy + 2 * (each + sz(16)), w, each)
  elseif cls == "compact" then
    local car_h = math.floor(h * 0.56)
    car_card(x, y, w, car_h, true)
    local cy = y + car_h + sz(16)
    local ch = h - car_h - sz(16)
    local cw = (w - 2 * sz(16)) / 3
    champ_card(x, cy, cw, ch)
    race_card(x + cw + sz(16), cy, cw, ch)
    driver_card(x + 2 * (cw + sz(16)), cy, cw, ch)
  else
    local rw = sz(420)
    car_card(x, y, w - rw - gap, h, false)
    local rx = x + w - rw
    local c1 = math.max(sz(190), h * 0.33)
    local c2 = math.max(sz(170), h * 0.33)
    local c3 = h - c1 - c2 - 2 * sz(16)
    champ_card(rx, y, rw, c1)
    race_card(rx, y + c1 + sz(16), rw, c2)
    if c3 > sz(90) then driver_card(rx, y + c1 + c2 + 2 * sz(16), rw, c3) end
  end
end

return H
