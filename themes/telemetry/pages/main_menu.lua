-- Telemetry's main menu (the design's): the car's band at the top (the 3D car, its name, its series, its figures), the
-- single player's and the multiplayer's entries below, the last session's data screen at the right (its lap times as a
-- chart, its best and average laps, its top speed), the round TRACK button at the thumb. Every entry is the game's own: a
-- tab of the main menu's navigation bar (ui.tab), a page (ui.open), the main menu's showroom (car.view, car.skin).
local M = { pages = { "MAIN MENU" } }
local st, generic, frame, data, kit, C, F
local scr
local keys = {}      -- this frame's keys: {x, y, w, h, act}
local hover_i
local focus_i = nil
local car_box = nil
local turning = false

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
end

function M.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end

local function key(x, y, w, h, act)
  keys[#keys + 1] = { x = x, y = y, w = w, h = h, act = act }
  return #keys
end
local function hot(i) return hover_i == i or focus_i == i end

local function navbar_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

local function find_tab(nb, what)
  for _, t in ipairs(nb and nb.tabs or {}) do
    if t.page == what or t.code == what then return t end
  end
end

local MODE_OF = {
  ["Check, then goto practice"] = "testday",
  ["Check, then goto grandprix"] = "weekend",
  ["Check, then goto championship"] = "championship",
}

-- The entries: the single player's and the multiplayer's, each a tab of the navbar.
local function entries(page)
  local nb = navbar_of(page)
  local solo, multi = {}, {}
  local function add(list, code, key_, default)
    local t = find_tab(nb, code)
    if t then
      list[#list + 1] = { label = lang.t(key_, t.label ~= "" and t.label or default), tab = t, mode = MODE_OF[code],
        act = function() ui.tab(t.branch, t.index) end }
    end
  end
  add(solo, "Check, then goto practice", "menu.testday", "Test day")
  add(solo, "Check, then goto grandprix", "menu.weekend", "Race weekend")
  add(solo, "Check, then goto championship", "menu.championship", "Championship")
  add(solo, "Check, then goto replay", "menu.replays", "Replays")
  add(multi, "Check, then goto multiplayer join", "menu.join", "Join")
  add(multi, "Check, then goto multiplayer create", "menu.host", "Host")
  add(multi, "Check, then goto multiplayer settings", "menu.mpsettings", "Settings")
  return solo, multi, nb
end

-- A column of entries under its heading: the design's 48 px lines, the chosen one red fading out with its left bar.
local function column(title, list, x, y, w, row_h, cur_mode)
  local hs = st.fit_size(F.cond_x, px(40), st.caps(title), w)
  gfx.text(F.cond_x, hs, x, y, st.caps(title), C.text)
  local _, lh = gfx.measure(F.cond_x, hs, "Ag")
  local ly = y + lh + px(2)
  gfx.rect(x, ly, w, len(2), C.line)
  local cy = ly + px(12)
  local fs = px(26)
  for _, e in ipairs(list) do fs = math.min(fs, st.fit_size(F.cond_b, px(26), st.caps(e.label), w - px(36))) end
  for _, e in ipairs(list) do
    local i = key(x, cy, w, row_h, e.act)
    local on = cur_mode and e.mode == cur_mode
    if on then
      gfx.gradient(x, cy, w, row_h, gfx.alpha(C.accent, 0.55), gfx.alpha(C.accent, 0), false)
      gfx.rect(x, cy, len(4), row_h, C.accent)
    elseif hot(i) then
      gfx.gradient(x, cy, w, row_h, "#FFFFFF14", "#FFFFFF00", false)
      gfx.rect(x, cy, len(4), row_h, C.edge2)
    end
    st.label(F.cond_b, fs, x + (on and px(14) or px(18)), cy, w - px(24), row_h, st.caps(e.label), on and C.text or C.text2)
    cy = cy + row_h
  end
  return cy
end

-- The car's band: hatch, its texts, the 3D car between the livery's arrows, its figures at the right.
local function car_band(x, y, w, h, page, compact, big)
  st.round_vgrad(x, y, w, h, big, px(10), 0, 0, "#14161A", "#121418")
  for lx = x + big, x + w - px(10), px(40) do gfx.rect(lx, y + 1, 1, h - 1, "#FFFFFF08") end
  gfx.rect(x, y + h - len(2), w, len(2), C.accent)
  local info = car.info() or {}
  local tx = x + (compact and px(40) or px(150))
  local ty = y + px(30)
  local tw = compact and w * 0.34 or math.min(px(420), w * 0.3)
  gfx.text(F.medium, px(14), tx, ty, st.caps(lang.t("car.yours", "Your car")), C.label)
  local name = st.caps(info.name or "")
  local ns = st.fit_size(F.cond_x, px(44), name, tw)
  gfx.text(F.cond_x, ns, tx, ty + px(20), name, C.text)
  local _, nh = gfx.measure(F.cond_x, ns, "Ag")
  local series = game.series()
  local line = (series and series.name or "")
  if info.number and info.number ~= "" then line = line .. "  ·  #" .. info.number end
  gfx.text(F.body, px(16), tx, ty + px(22) + nh, gfx.fit(F.body, px(16), line, tw), C.muted)
  -- the car's keys: VEHICLE (its page), the series (the profile's series page)
  local nb = navbar_of(page)
  local vt = find_tab(nb, "VEHICLE_PAGE")
  local ky = ty + px(56) + nh
  local kh = px(34)
  local kx = tx
  local function small(label, act)
    local lw = gfx.measure(F.cond_b, px(17), st.caps(label)) + px(40)
    if kx + lw > tx + tw + px(60) then return end
    local i = key(kx, ky, lw, kh, act)
    st.subtab(kx, ky, lw, kh, false, hot(i))
    st.label(F.cond_b, px(17), kx + px(10), ky, lw - px(28), kh, st.caps(label), C.soft)
    st.arrow(kx + lw - px(18), ky + kh / 2 - px(5), px(10), C.label)
    kx = kx + lw + px(6)
  end
  if vt then small(lang.t("menu.vehicle", "Vehicle"), function() ui.tab(vt.branch, vt.index) end) end
  small(lang.t("menu.series", "Series"), function() ui.open("PROFILE_RACING_SERIES") end)
  -- the figures at the right: the class, the team, the livery, the state
  local fx = x + w - px(40)
  local fy = y + px(32)
  local rows = {}
  if info.classes and info.classes ~= "" then rows[#rows + 1] = { lang.t("car.class", "Class"), info.classes:match("^([^,%s]+)") or info.classes } end
  if info.team and info.team ~= "" then rows[#rows + 1] = { lang.t("car.team", "Team"), info.team } end
  if (info.skins or 0) > 0 then rows[#rows + 1] = { lang.t("car.livery", "Livery"), string.format("%d / %d", math.max(1, info.skin or 1), info.skins) } end
  -- the car's sheet (car.sheet: its power and mass as the vehicle page computes them, in the profile's units)
  local sh = car.sheet and car.sheet() or nil
  if sh then
    local imp = sh.units == "imperial"
    if (sh.power or 0) > 0 then
      rows[#rows + 1] = { lang.t("car.power", "Power"), imp and string.format("%d hp", math.floor(sh.power / 745.7 + 0.5))
        or string.format("%d kW", math.floor(sh.power / 1000 + 0.5)) }
    end
    if (sh.mass or 0) > 0 then
      rows[#rows + 1] = { lang.t("car.mass", "Mass"), imp and string.format("%d lb", math.floor(sh.mass * 2.20462 + 0.5))
        or string.format("%d kg", math.floor(sh.mass + 0.5)) }
    end
  end
  if info.state == "buy" then rows[#rows + 1] = { lang.t("car.price", "Price"), (info.price_text or "") .. " cr" }
  elseif info.state == "locked" then rows[#rows + 1] = { lang.t("car.state", "State"), lang.t("car.locked", "Locked") } end
  local fs = px(15)
  local fw = compact and w * 0.3 or math.min(px(330), w * 0.22)
  local used_w = 0
  for i, r in ipairs(rows) do
    local val = r[2]
    local vf = st.mono_font(val, F.medium)
    local vw = math.min(gfx.measure(vf, fs, val), fw * 0.62)
    gfx.text(vf, fs, fx - vw, fy + (i - 1) * fs * 1.7, gfx.fit(vf, fs, val, vw + 1), C.text)
    local lab = st.caps(r[1])
    local lw = gfx.text(st.mono_font(lab), fs, fx - vw - px(10), fy + (i - 1) * fs * 1.7, lab, C.muted, "right")
    used_w = math.max(used_w, vw + px(10) + lw)
  end
  -- the engine's curve under the figures: the torque (white) and the power (red) against the revs, the limiter
  if sh and sh.curve and #sh.curve >= 3 then
    local gy = fy + #rows * fs * 1.7 + px(8)
    local gw, gh = math.max(used_w, px(200)), y + h - px(14) - gy
    local gx = fx - gw
    if gh >= px(46) then
      st.screen(gx, gy, gw, gh, px(4))
      local tmax, pmax, rmax = 1, 1, 1
      for _, pt in ipairs(sh.curve) do
        local rpm, tq = pt[1] or 0, pt[2] or 0
        tmax, rmax = math.max(tmax, tq), math.max(rmax, rpm)
        pmax = math.max(pmax, tq * rpm * 2 * math.pi / 60)
      end
      if sh.rev_limit and sh.rev_limit > 0 then rmax = math.max(rmax, sh.rev_limit) end
      local cx, cy, cw, ch = gx + px(6), gy + px(6), gw - px(12), gh - px(12) - px(12)
      local tp, pp = {}, {}
      for _, pt in ipairs(sh.curve) do
        local rpm, tq = pt[1] or 0, pt[2] or 0
        local xx = cx + cw * rpm / rmax
        tp[#tp + 1], tp[#tp + 2] = xx, cy + ch - ch * math.max(0, tq) / tmax
        pp[#pp + 1], pp[#pp + 2] = xx, cy + ch - ch * math.max(0, tq * rpm * 2 * math.pi / 60) / pmax
      end
      kit.polyline(tp, len(2), C.text)
      kit.polyline(pp, len(2), C.accent_glow)
      if sh.rev_limit and sh.rev_limit > 0 then
        gfx.rect(cx + cw * sh.rev_limit / rmax, cy, 1, ch, C.label)
      end
      local cap = string.format("%d rpm", math.floor((sh.rev_limit and sh.rev_limit > 0 and sh.rev_limit or rmax) + 0.5))
      gfx.text(F.mono, 11, gx + gw - px(6), gy + gh - px(4) - 13, cap, C.dim, "right")
      local cl = st.caps(lang.t("car.curve", "Torque · power"))
      gfx.text(st.mono_font(cl), 11, gx + px(6), gy + gh - px(4) - 13, cl, C.dim)
    end
  end
  -- the 3D car in the middle, between the livery's arrows: after the texts, before the figures
  local cx0 = compact and tx + tw + px(10) or x + math.max(px(150) + tw + px(10), w * 0.3)
  local cx1 = x + w - px(40) - used_w - px(20)
  local cy0, cy1 = y + px(14), y + h - px(8)
  local cw, ch = cx1 - cx0, cy1 - cy0
  car_box = nil
  if cw > px(120) and ch > px(60) then
    car.view(cx0, cy0, cw, ch, { dist = 3.0 * math.max(1, 2.3 / math.max(0.5, cw / ch)), height = 0.3 })
    car_box = { cx0, cy0, cw, ch }
    if (info.skins or 0) > 1 then
      local aw = px(30)
      local function arrow(ax, dir)
        local i = key(ax, cy0 + ch / 2 - aw, aw, aw * 2, function() car.skin(dir) end)
        gfx.rect(ax, cy0 + ch / 2 - aw, aw, aw * 2, hot(i) and "#FFFFFF20" or "#FFFFFF0A")
        local m = cy0 + ch / 2
        if dir < 0 then
          gfx.poly({ ax + aw * 0.7, m - aw * 0.4, ax + aw * 0.7, m + aw * 0.4, ax + aw * 0.3, m }, C.label)
        else
          gfx.poly({ ax + aw * 0.3, m - aw * 0.4, ax + aw * 0.7, m, ax + aw * 0.3, m + aw * 0.4 }, C.label)
        end
      end
      arrow(cx0, -1)
      arrow(cx1 - aw, 1)
    end
  end
end

-- The last session's data screen: its lap times as a chart, the best, the average, the top speed; before any session,
-- the next one's facts.
local function last_session(x, y, w, h)
  st.screen(x, y, w, h, px(6))
  local pad = px(18)
  local ses = data.sessions[#data.sessions]
  local hs = px(20)
  local title = st.caps(ses and lang.t("last.title", "Last session") or lang.t("next.title", "Next session"))
  local track = game.track()
  local right = st.caps(ses and ses.track or (track and track.name or ""))
  local tw = gfx.text(F.cond_b, hs, x + pad, y + px(14), title, C.text)
  gfx.text(F.cond_b, hs, x + w - pad, y + px(14), gfx.fit(F.cond_b, hs, right, w - 3 * pad - tw), C.label, "right")
  local gy, gh = y + px(48), h - px(48) - px(80)
  local gx, gw = x + pad, w - 2 * pad
  if ses and #ses.laps > 0 and gh > px(40) then
    -- the chart: the laps' times, the best at the bottom
    for i = 1, 3 do gfx.rect(gx, gy + gh * i / 4, gw, 1, C.grid) end
    for i = 1, 5 do gfx.rect(gx + gw * i / 6, gy, 1, gh, C.grid2) end
    local lo, hi = 1e9, 0
    for _, t in ipairs(ses.laps) do lo, hi = math.min(lo, t), math.max(hi, t) end
    if hi - lo < 0.5 then hi = lo + 0.5 end
    local n = #ses.laps
    local prevx, prevy
    for i, t in ipairs(ses.laps) do
      local px_ = gx + (n == 1 and gw / 2 or (i - 1) / (n - 1) * (gw - px(20)) + px(10))
      local py_ = gy + px(10) + (t - lo) / (hi - lo) * (gh - px(20))
      if prevx then gfx.line(prevx, prevy, px_, py_, len(3), C.accent) end
      prevx, prevy = px_, py_
    end
    st.disc(prevx, prevy, px(5), C.label)
    local lt = st.caps(string.format(lang.t("last.laps", "Laps 1 → %d"), n))
    gfx.text(st.mono_font(lt), px(12), gx + px(4), gy + gh - px(16), lt, C.dim)
  else
    local lines = {}
    if ses then
      lines[#lines + 1] = { lang.t("last.none", "No lap timed"), "" }
    else
      local series = game.series()
      local sess_mode = game.mode()
      local nx = nil
      if game.next then
        local ok, t = pcall(game.next)
        if ok and type(t) == "table" then nx = t end
      end
      lines[#lines + 1] = { lang.t("session.series", "Series"), series and series.name or "" }
      lines[#lines + 1] = { lang.t("session.track", "Track"), track and track.name or "" }
      if nx and nx.opponents then
        lines[#lines + 1] = { lang.t("session.opponents", "Opponents"), tostring(nx.opponents) }
      elseif game.opponents then
        local ok, n = pcall(game.opponents)
        if ok and n then lines[#lines + 1] = { lang.t("session.opponents", "Opponents"), tostring(n) } end
      end
      lines[#lines + 1] = { lang.t("session.mode", "Mode"), lang.t("mode." .. sess_mode, sess_mode) }
      if nx then
        -- the sessions run before the race, the race's end and its start, the weather (the game's own words)
        local s = {}
        if nx.practice then s[#s + 1] = lang.t("next.p", "P") end
        if nx.qualifying then s[#s + 1] = lang.t("next.q", "Q") end
        if nx.warmup then s[#s + 1] = lang.t("next.w", "W") end
        s[#s + 1] = lang.t("next.r", "R")
        lines[#lines + 1] = { lang.t("next.sessions", "Sessions"), table.concat(s, " · ") }
        -- the race's length from the settings' numbers (the spinner's own text is the game's, English where the
        -- game's dictionary has no entry for it)
        local f, fin = nx.finish_index, nx.finish
        local laps = nx.race_laps and string.format(lang.t("session.laps", "%d laps"), nx.race_laps)
        local mins = nx.race_minutes and string.format("%d min", nx.race_minutes)
        if f == 0 and nx.race_length then fin = string.format("%d %%", math.floor(nx.race_length * 100 + 0.5))
        elseif f == 1 and laps then fin = laps
        elseif f == 2 and mins then fin = mins
        elseif f == 3 and laps and mins then fin = laps .. " / " .. mins end
        if fin and fin ~= "" then lines[#lines + 1] = { lang.t("next.finish", "Race"), fin } end
        if nx.start_time and nx.start_time ~= "" then lines[#lines + 1] = { lang.t("next.start", "Start"), nx.start_time } end
        if nx.weather and nx.weather ~= "" then lines[#lines + 1] = { lang.t("next.weather", "Weather"), nx.weather } end
      end
    end
    local fs = px(16)
    local _, flh = gfx.measure(F.semi, fs, "Ag")
    for i, l in ipairs(lines) do
      local ly = gy + (i - 1) * math.max(fs * 1.6, flh + 2)
      if ly + fs > gy + gh then break end
      gfx.text(F.semi, fs, gx, ly, l[1], C.label)
      gfx.text(F.medium, fs, gx + gw, ly, gfx.fit(F.medium, fs, l[2], gw * 0.6), C.text, "right")
    end
  end
  -- the figures: best, average, top speed
  local fy = y + h - px(72)
  local cols = {
    { lang.t("last.best", "Best"), ses and data.time(ses.best) or "–" },
    { lang.t("last.avg", "Average"), ses and ses.avg and data.time(ses.avg) or "–" },
    { lang.t("last.vmax", "Top speed"), ses and ses.vmax and string.format("%d km/h", math.floor(ses.vmax * 3.6 + 0.5)) or "–" },
  }
  local cw = (w - 2 * pad) / 3
  for i, c in ipairs(cols) do
    local cx = x + pad + (i - 1) * cw
    local cl = st.caps(c[1])
    local cf = st.mono_font(cl)
    gfx.text(cf, px(12), cx, fy, gfx.fit(cf, px(12), cl, cw - px(8)), C.label)
    gfx.text(F.mono, st.fit_size(F.mono, px(22), c[2], cw - px(8)), cx, fy + px(18), c[2], C.text)
  end
end

-- The launch: the mode's circuit page (its tab), then its LOAD CIRCUIT (main.lua runs it on the next frames).
local function launch()
  if _G.telemetry_launch then _G.telemetry_launch() end
end

function M.draw(page, ctx, passive)
  keys = {}
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local solo, multi = entries(page)
  local mode = game.mode()
  if cls == "stacked" then
    local band_h = math.floor(p.h * 0.34)
    car_band(p.x + 1, p.y + 1, p.w - 2, band_h, page, true, big)
    local y = p.y + band_h + px(16)
    local cw = (p.w - px(60)) / 2
    local e1 = column(lang.t("menu.solo", "Single player"), solo, p.x + px(20), y, cw, px(44), mode)
    local e2 = column(lang.t("menu.multi", "Multiplayer"), multi, p.x + px(40) + cw, y, cw, px(44), nil)
    local ly = math.max(e1, e2) + px(16)
    if p.y + p.h - ly > px(150) then last_session(p.x + px(20), ly, p.w - px(40), math.min(px(380), p.y + p.h - ly - px(16))) end
  else
    local compact = cls == "compact"
    local band_h = math.floor(p.h * (250 / 640))
    car_band(p.x + 1, p.y + 1, p.w - 2, band_h, page, compact, big)
    local y = p.y + band_h + px(38)
    local right_w = compact and math.min(px(400), p.w * 0.36) or px(470)
    local rx = p.x + p.w - px(28) - right_w
    local lx = p.x + (compact and px(40) or px(126))
    local avail = rx - px(30) - lx
    local w1 = math.min(px(420), avail * 0.56)
    local w2 = math.min(px(340), avail - w1 - px(40))
    column(lang.t("menu.solo", "Single player"), solo, lx, y, w1, px(48), mode)
    column(lang.t("menu.multi", "Multiplayer"), multi, lx + w1 + px(40) + math.max(0, avail - w1 - w2 - px(40)) * 0.3, y, w2, px(48), nil)
    local ry = p.y + band_h + px(28)
    last_session(rx, ry, right_w, math.min(px(320), p.y + p.h - ry - px(20)))
  end
  -- the page's other widgets that take a press (none in the game's main menu but its click areas): kept reachable
  kit.leftovers(page, ctx.used, p.x + px(140), p.y + p.h - px(40), p.w - px(180), px(28))
end

function M.input(ev, page)
  if ev.type == "move" then
    hover_i = nil
    for i = #keys, 1, -1 do
      local k = keys[i]
      if ev.x >= k.x and ev.y >= k.y and ev.x < k.x + k.w and ev.y < k.y + k.h then hover_i = i break end
    end
    if turning then car.turn(true, ev.x, ev.y) end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    for i = #keys, 1, -1 do
      local k = keys[i]
      if ev.x >= k.x and ev.y >= k.y and ev.x < k.x + k.w and ev.y < k.y + k.h then
        focus_i = i
        k.act()
        return true
      end
    end
    local cb = car_box
    if cb and ev.x >= cb[1] and ev.y >= cb[2] and ev.x < cb[1] + cb[3] and ev.y < cb[2] + cb[4] then
      turning = true
      car.turn(true, ev.x, ev.y)
      return true
    end
    return false
  end
  if ev.type == "up" then
    if turning then car.turn(false, ev.x, ev.y) end
    turning = false
    return false
  end
  if ev.type == "wheel" and car_box then
    car.skin(ev.dir > 0 and 1 or -1)
    return true
  end
  if ev.type == "pad" or ev.type == "key" then
    local k = ev.button or ev.key
    if k == "down" or k == "right" then focus_i = math.min(#keys, (focus_i or 0) + 1) return true end
    if k == "up" or k == "left" then focus_i = math.max(1, (focus_i or 2) - 1) return true end
    if (k == "cross" or k == "enter") and focus_i and keys[focus_i] then keys[focus_i].act() return true end
    if k == "l1" then car.skin(-1) return true end
    if k == "r1" then car.skin(1) return true end
  end
  return false
end

return M
