-- Paddock's broadcast graphics (the theme's new functions, drawn from what the game knows through the interface): the
-- session clock with its LIVE bug, the weather chips, the ticker (a crawl at the bottom of the menus and the monitor),
-- the news flash (the game's message line), the driver's caption over the live picture (a lower third that slides in
-- when the camera changes car), the timing tower, the starting grid and the podium. Nothing here acts on the game
-- but the camera's car (game.watch, as a press on the monitor's grid).
local B = {}

local st, C, F
local scr

function B.init(style)
  st = style
  C, F = style.color, style.font
end

function B.resize(screen)
  scr = screen
end

local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

-- ---- small pieces ----

-- The power icon (Exit): a ring open at the top and its bar.
function B.power_icon(x, y, h, color)
  local cx, cy, r = x + h / 2, y + h / 2 + h * 0.04, h * 0.38
  local t = math.max(1.5, h * 0.11)
  local n = 14
  local a0, a1 = -math.pi / 2 + 0.75, 3 * math.pi / 2 - 0.75
  local px0, py0
  for i = 0, n do
    local a = a0 + (a1 - a0) * i / n
    local qx, qy = cx + math.cos(a) * r, cy + math.sin(a) * r
    if px0 then gfx.line(px0, py0, qx, qy, t, color) end
    px0, py0 = qx, qy
  end
  gfx.line(cx, y + h * 0.04, cx, cy, t, color)
end

-- The LIVE bug: a red dot (it beats) and the word.
function B.live_dot(cx, cy, r)
  local beat = 0.65 + 0.35 * math.abs(math.sin(sys.time() * 3))
  st.circle(cx, cy, r, gfx.alpha(C.live, beat))
end

-- The status the game writes over its live picture ("*LIVE*" or the replay's), without its stars.
local live_word = nil
function B.set_live_word(text)
  if text and text ~= "" then live_word = (text:gsub("%*", ""):gsub("^%s+", ""):gsub("%s+$", "")) end
end

function B.live_text(sess)
  if sess and sess.replay then return lang.t("replay", "Replay") end
  if live_word and live_word ~= "" then return live_word end
  return lang.t("live", "Live")
end

-- The session's clock in a dark pill with the LIVE bug; returns its right end.
function B.clock_chip(x, y, h, sess)
  local clock = sess.clock or ""
  local cs = px(20)
  local ls = px(12)
  local live = lang.upper(B.live_text(sess))
  local cw = st.tabular_w(F.bold, cs, clock)
  local lw = gfx.measure(F.bold, ls, live)
  local dot = sz(5)
  local w = sz(16) + cw + sz(14) + dot * 2 + sz(6) + lw + sz(16)
  st.round(x, y, w, h, h / 2, C.dark)
  local lh = st.lh(F.bold, cs)
  st.tabular(F.bold, cs, x + sz(16), y + (h - lh) / 2, clock, C.on_dark)
  local lx = x + sz(16) + cw + sz(14)
  B.live_dot(lx + dot, y + h / 2, dot)
  st.text_in(F.bold, ls, lx + dot * 2 + sz(6), y, lw + 2, h, live, sess.replay and C.slow or "#FCA5A5")
  return x + w
end

-- The weather chips (air, track, the sky now): returns their right end; nothing past xmax.
function B.weather_chips(x, y, h, xmax)
  local w = game.weather() or {}
  local items = {}
  if w.air and w.air ~= "" then items[#items + 1] = lang.t("air", "Air") .. " " .. w.air end
  if w.track and w.track ~= "" then items[#items + 1] = lang.t("track", "Track") .. " " .. w.track end
  if w.now and w.now ~= "" then items[#items + 1] = w.now end
  local fs = px(14)
  for _, t in ipairs(items) do
    local tw = gfx.measure(F.medium, fs, t) + sz(24)
    if x + tw > xmax then break end
    st.round(x, y, tw, h, sz(8), C.soft)
    st.text_in(F.medium, fs, x, y, tw, h, t, C.ink, "center")
    x = x + tw + sz(8)
  end
  return x
end

-- ---- the news flash and the ticker ----

-- The game's message line as a flash: a red tag and the message.
function B.flash(x, y, w, h, msg)
  local ts = px(12)
  local tag = lang.upper(lang.t("flash", "Info"))
  local tw = gfx.measure(F.bold, ts, tag) + sz(20)
  local th = h - sz(10)
  st.round(x, y + sz(5), tw, th, sz(4), C.live)
  st.text_in(F.bold, ts, x, y + sz(5), tw, th, tag, C.on_dark, "center")
  st.text_in(F.medium, px(13), x + tw + sz(12), y, w - tw - sz(12), h, msg, C.on_dark)
end

-- The crawl: items {label, value} that scroll right to left, separated by the accent's squares.
local crawl_x = 0
local crawl_t = nil
function B.ticker(x, y, w, h, items)
  if not items or #items == 0 then return end
  local now = sys.time()
  local dt = crawl_t and math.min(0.1, now - crawl_t) or 0
  crawl_t = now
  local ls, vs = px(12), px(13)
  local gap = sz(36)
  -- the width of one run of the items
  local run = 0
  for _, it in ipairs(items) do
    it.lw = it.label and it.label ~= "" and (gfx.measure(F.bold, ls, it.label) + sz(8)) or 0
    it.vw = gfx.measure(F.medium, vs, it.value or "")
    run = run + it.lw + it.vw + gap
  end
  if run <= 0 then return end
  crawl_x = (crawl_x + dt * 55 * st.scale()) % run
  gfx.clip(x, y, w, h)
  local tx = x - crawl_x
  while tx < x + w do
    for _, it in ipairs(items) do
      if tx + it.lw + it.vw > x and tx < x + w then
        if it.lw > 0 then st.text_in(F.bold, ls, tx, y, it.lw, h, it.label, "#93C5FD") end
        st.text_in(F.medium, vs, tx + it.lw, y, it.vw + 2, h, it.value or "", C.on_dark)
      end
      tx = tx + it.lw + it.vw
      gfx.rect(tx + gap / 2 - sz(3), y + h / 2 - sz(3), sz(6), sz(6), C.accent)
      tx = tx + gap
    end
  end
  gfx.unclip()
end

-- The ticker's items in the menus: the series, the car, the track, the player.
function B.menu_items()
  local items = {}
  local s = game.series()
  if s and s.name and s.name ~= "" then items[#items + 1] = { label = lang.upper(lang.t("series", "Series")), value = s.name } end
  local c = game.car()
  if c and c.name and c.name ~= "" then
    items[#items + 1] = { label = lang.upper(lang.t("car", "Car")), value = c.name .. ((c.team or "") ~= "" and (" · " .. c.team) or "") }
  end
  local t = game.track()
  if t and t.name and t.name ~= "" then items[#items + 1] = { label = lang.upper(lang.t("track", "Track")), value = t.name } end
  local p = game.profile()
  if p and p.name and p.name ~= "" then
    items[#items + 1] = { label = lang.upper(lang.t("driver", "Driver")), value = p.name .. " · " .. (p.money_text or "") .. " " .. lang.t("credits", "credits") }
  end
  return items
end

-- The ticker's items in a session: the order, each car's position, name and gap.
function B.session_items(standings)
  local items = {}
  for i, r in ipairs(standings or {}) do
    if i > 20 then break end
    local gap = ""
    if i > 1 then gap = B.gap_text(r) end
    items[#items + 1] = { label = "P" .. r.pos, value = r.name .. (gap ~= "" and ("  " .. gap) or "") }
  end
  return items
end

-- A car's gap to the leader as the monitor writes it: "+1.234", "+2 L".
function B.gap_text(r)
  if not r then return "" end
  if (r.laps_down or 0) > 0 then return "+" .. r.laps_down .. " " .. lang.t("laps_short", "L") end
  if (r.gap or 0) > 0 then return string.format("+%.3f", r.gap) end
  return ""
end

-- A driver's short code for the tower: the first three letters of the family name ("Gus Grant" -> "GRA").
function B.code(name)
  local last = (name or ""):match("(%S+)%s*$") or name or ""
  local out, n = "", 0
  for _, cp in utf8.codes(last) do
    out = out .. utf8.char(cp)
    n = n + 1
    if n == 3 then break end
  end
  return lang.upper(out)
end

-- ---- the sectors' colours (kept by the theme from the splits the interface gives) ----

local best = {}       -- best[name] = {s1, s2, s3}
local session_best = {}
local session_key = nil

-- Called each frame of a session with the standings: each car's best sectors, the session's.
function B.track_sectors(standings, key)
  if key ~= session_key then
    best, session_best, session_key = {}, {}, key
  end
  for _, r in ipairs(standings or {}) do
    local b = best[r.name]
    if not b then b = {}; best[r.name] = b end
    for k = 1, 3 do
      local v = r["s" .. k]
      if v and v > 0 then
        if not b[k] or v < b[k] then b[k] = v end
        if not session_best[k] or v < session_best[k] then session_best[k] = v end
      end
    end
  end
end

-- A car's sector k colour: the session's best (purple), its own best (green), slower (yellow), none (grey).
function B.sector_color(r, k)
  local v = r["s" .. k]
  if not v or v <= 0 then return C.none end
  if session_best[k] and v <= session_best[k] + 1e-6 then return C.best end
  -- its own best: the game's (standings' best_sK) when the interface gives it, else the theme's
  local own = r["best_s" .. k]
  if not own or own <= 0 then
    local b = best[r.name]
    own = b and b[k]
  end
  if own and v <= own + 1e-6 then return C.pb end
  return C.slow
end

-- The track seen from above (game.map(): its path, the pit lane, the cars) in a rectangle; nothing without it.
function B.track_map(x, y, w, h, dark)
  if not game.map then return false end
  local m = game.map()
  if not m or not m.path or #m.path < 3 then return false end
  local mw, mh = m.w or 1, m.h or 1
  local k = math.min(w / mw, h / mh)
  local ox, oy = x + (w - mw * k) / 2, y + (h - mh * k) / 2
  local t = math.max(2, math.min(sz(4), math.min(w, h) / 40))
  local col = dark and "#FFFFFFCC" or C.ink
  local function poly(pts, c, th)
    local px0, py0
    for _, p in ipairs(pts) do
      local qx, qy = ox + (p.x or p[1]) * k, oy + (p.y or p[2]) * k
      if px0 then gfx.line(px0, py0, qx, qy, th, c) end
      px0, py0 = qx, qy
    end
  end
  poly(m.path, col, t)
  local p1, pn = m.path[1], m.path[#m.path]
  gfx.line(ox + (p1.x or p1[1]) * k, oy + (p1.y or p1[2]) * k, ox + (pn.x or pn[1]) * k, oy + (pn.y or pn[2]) * k, t, col)
  if m.pit and #m.pit > 1 then poly(m.pit, dark and "#FFFFFF55" or C.dim, math.max(1, t / 2)) end
  local r = math.max(3, sz(6))
  for _, c in ipairs(m.cars or {}) do
    local cx, cy = ox + c.x * k, oy + c.y * k
    local fill = c.player and C.accent or (c.pos == 1 and C.live or (dark and C.surface or C.dark2))
    st.circle(cx, cy, r + 1, dark and C.dark or C.surface)
    st.circle(cx, cy, r, fill)
  end
  return true
end

-- ---- the driver's caption over the live picture ----

local cap_name, cap_t = nil, 0

-- The watched car's caption in the live picture's rectangle: it slides in when the car changes, then keeps small.
function B.driver_caption(vx, vy, vw, vh, standings)
  local r
  for _, s in ipairs(standings or {}) do
    if s.watched then r = s break end
  end
  if not r then return end
  local now = sys.time()
  if r.name ~= cap_name then cap_name, cap_t = r.name, now end
  local age = now - cap_t
  local full = age < 6
  local k = math.min(1, age / 0.35)
  k = 1 - (1 - k) * (1 - k)
  local h = math.max(sz(52), math.min(vh * 0.2, sz(64)))
  if vh < sz(140) then h = math.max(px(11) * 2.4, vh * 0.3) end
  local pad = sz(12)
  local y = vy + vh - h - pad
  local ps = px(22)
  local pw = math.max(h, gfx.measure(F.display, ps, tostring(r.pos)) + sz(20))
  local ns = px(17)
  local sub = r.team or ""
  if r.best and r.best > 0 then sub = sub .. (sub ~= "" and "  ·  " or "") .. lang.t("best", "Best") .. " " .. game.laptime(r.best) end
  local nw = gfx.measure(F.bold, ns, r.name)
  local sw = full and gfx.measure(F.medium, px(13), sub) or 0
  local w = pw + sz(16) + math.max(nw, sw) + sz(20)
  w = math.min(w, vw - 2 * pad)
  local x = vx + pad - (1 - k) * (w + pad)
  gfx.clip(vx, vy, vw, vh)
  st.round(x, y, pw, h, sz(6), C.accent)
  st.text_in(F.display, ps, x, y, pw, h, tostring(r.pos), C.on_dark, "center")
  st.round(x + pw + sz(4), y, w - pw - sz(4), h, sz(6), gfx.alpha(C.surface, 0.95))
  gfx.rect(x + pw + sz(4), y + h - sz(3), w - pw - sz(4), sz(3), C.live)
  local tx = x + pw + sz(16)
  local tw = w - pw - sz(24)
  if full and sub ~= "" and h >= sz(44) then
    local l1, l2 = st.lh(F.bold, ns), st.lh(F.medium, px(13))
    local ty = y + (h - l1 - l2) / 2
    gfx.text(F.bold, ns, tx, ty, gfx.fit(F.bold, ns, r.name, tw), C.ink)
    gfx.text(F.medium, px(13), tx, ty + l1, gfx.fit(F.medium, px(13), sub, tw), C.muted)
  else
    st.text_in(F.bold, ns, tx, y, tw, h, r.name, C.ink)
  end
  gfx.unclip()
end

-- ---- the timing tower ----

-- A column of the order over the live picture: position, code, gap (the watched car marked). Its width.
function B.tower(x, y, h, standings, max_rows)
  local n = math.min(#standings, max_rows or 20)
  if n == 0 then return 0 end
  local rh = math.min(sz(30), (h - sz(36)) / n)
  if rh < px(11) + 6 then n = math.floor((h - sz(36)) / (px(11) + 6)); rh = px(11) + 6 end
  local fs = math.max(px(11), math.floor(rh * 0.5))
  local w = sz(176)
  local hh = sz(32)
  st.round(x, y, w, hh, sz(6), C.accent)
  st.text_in(F.bold, px(13), x + sz(10), y, w - sz(20), hh, lang.upper(lang.t("tower", "Running order")), C.on_dark)
  local ry = y + hh + sz(4)
  for i = 1, n do
    local r = standings[i]
    local fill = r.watched and C.accent_soft or (r.player and "#FFF7D6" or gfx.alpha(C.surface, 0.94))
    gfx.rect(x, ry, w, rh - 1, fill)
    gfx.rect(x, ry, sz(30), rh - 1, i <= 3 and C.dark or C.dark2)
    st.text_in(F.bold, fs, x, ry, sz(30), rh - 1, tostring(r.pos), C.on_dark, "center")
    st.text_in(F.bold, fs, x + sz(38), ry, sz(60), rh - 1, B.code(r.name), C.ink)
    local gap = i == 1 and lang.upper(lang.t("leader", "Leader")) or B.gap_text(r)
    if r.in_pits then gap = lang.upper(lang.t("pit", "Pit")) end
    st.text_in(F.semi, math.max(px(11), fs - 1), x + sz(96), ry, w - sz(104), rh - 1, gap, r.in_pits and C.warn or C.muted, "right")
    ry = ry + rh
  end
  return w
end

-- ---- the starting grid and the podium ----

-- The order as a starting grid: two staggered columns of cards (pole on the left, ahead).
function B.grid(x, y, w, h, standings, on_row)
  local n = #standings
  if n == 0 then return end
  local rows = math.ceil(n / 2)
  local ch = math.max(px(11) * 2 + sz(16), math.min(sz(64), (h - sz(10)) / (rows + 0.5)))
  local cw = math.min(sz(420), (w - sz(40)) / 2)
  local gx = x + (w - (cw * 2 + sz(40))) / 2
  local stagger = ch * 0.5
  local fs = math.max(px(11), math.floor(ch * 0.28))
  local shown = math.min(n, math.floor((h - stagger) / ch) * 2)
  for i = 1, shown do
    local r = standings[i]
    local col = (i - 1) % 2
    local row = math.floor((i - 1) / 2)
    local cx = gx + col * (cw + sz(40))
    local cy = y + row * ch + col * stagger
    local key = "grid" .. i
    st.card(cx, cy + sz(3), cw, ch - sz(6), sz(8), r.player and C.accent_soft or C.surface, r.watched and C.accent or C.line, r.watched and sz(2) or 1)
    gfx.rect(cx + sz(8), cy + sz(3), cw - sz(16), sz(3), i == 1 and C.live or C.floor_line)
    st.text_in(F.display, math.floor(fs * 1.5), cx + sz(12), cy, sz(44), ch, tostring(r.pos), C.accent)
    if r.number and tostring(r.number) ~= "" then
      st.text_in(F.bold, math.max(px(11), fs - 2), cx + cw - sz(64), cy, sz(52), ch, "#" .. tostring(r.number), C.faint, "right")
    end
    local tx = cx + sz(60)
    local l1 = st.lh(F.bold, fs)
    local ty = cy + (ch - l1 * 2) / 2
    gfx.text(F.bold, fs, tx, ty, gfx.fit(F.bold, fs, r.name, cw - sz(72)), C.ink)
    gfx.text(F.body, math.max(px(11), fs - 2), tx, ty + l1, gfx.fit(F.body, math.max(px(11), fs - 2), r.team or "", cw - sz(72)), C.muted)
    if on_row then on_row(i, cx, cy, cw, ch) end
  end
end

-- The podium: the first three on their steps, their names and times.
function B.podium(x, y, w, h, standings)
  local order = { 2, 1, 3 }
  local heights = { 0.62, 0.82, 0.48 }
  local colors = { C.silver, C.gold, C.bronze }
  local sw = math.min(sz(220), w / 3.3)
  local gap = sz(16)
  local px0 = x + (w - (sw * 3 + gap * 2)) / 2
  local base = y + h
  for k, pos in ipairs(order) do
    local r = standings[pos]
    if r then
      local sh = (h * 0.55) * heights[k]
      local sx = px0 + (k - 1) * (sw + gap)
      local sy = base - sh
      st.round(sx, sy, sw, sh, sz(8), C.dark)
      gfx.rect(sx, sy, sw, sz(5), colors[k])
      st.text_in(F.display, px(44), sx, sy + sz(8), sw, sh * 0.6, tostring(pos), C.on_dark, "center")
      local ns, ts = px(16), px(13)
      local l1, l2 = st.lh(F.bold, ns), st.lh(F.medium, ts)
      local ny = sy - sz(12) - l1 - l2
      st.circle(sx + sw / 2, ny - sz(26), sz(20), colors[k])
      st.text_in(F.bold, px(14), sx + sw / 2 - sz(20), ny - sz(46), sz(40), sz(40), B.code(r.name), C.ink, "center")
      gfx.text(F.bold, ns, sx, ny, gfx.fit(F.bold, ns, r.name, sw), C.ink, "center", sw)
      local t = r.best and r.best > 0 and game.laptime(r.best) or (r.team or "")
      if pos > 1 then
        local g = B.gap_text(r)
        if g ~= "" then t = g end
      end
      gfx.text(F.medium, ts, sx, ny + l1, gfx.fit(F.medium, ts, t, sw), C.muted, "center", sw)
    end
  end
end

-- A chequered flag (drawn): its pole and its squares, in a box of size.
function B.flag_icon(x, y, size)
  local pw = math.max(2, size * 0.08)
  gfx.rect(x, y, pw, size, C.ink)
  local fw, fh = size * 0.82, size * 0.56
  local n, m = 4, 3
  for i = 0, n - 1 do
    for j = 0, m - 1 do
      gfx.rect(x + pw + i * fw / n, y + j * fh / m, fw / n, fh / m, (i + j) % 2 == 0 and C.ink or C.surface)
    end
  end
  st.frame(x + pw, y, fw, fh, C.ink, 1)
end

-- ---- weather pictures (drawn, no file) ----

-- A sun, a cloud or rain in a box of size at x, y, chosen by the words the game writes for the sky.
function B.weather_icon(x, y, size, text)
  local t = (text or ""):lower()
  local rain = t:find("rain") or t:find("pluie") or t:find("regen") or t:find("pioggia") or t:find("lluvia") or t:find("chuva") or t:find("déšť") or t:find("storm") or t:find("orage")
  local cloud = rain or t:find("cloud") or t:find("nuag") or t:find("bewölk") or t:find("wolk") or t:find("nuvol") or t:find("nubl") or t:find("nubla") or t:find("oblač") or t:find("overcast") or t:find("couvert")
  local cx, cy = x + size / 2, y + size / 2
  if not cloud or t:find("partly") or t:find("partiel") or t:find("teilw") or t:find("parzial") or t:find("parcial") then
    local r = size * (cloud and 0.2 or 0.24)
    local sx, sy = cloud and (cx - size * 0.12) or cx, cloud and (cy - size * 0.12) or cy
    for i = 0, 7 do
      local a = i * math.pi / 4
      gfx.line(sx + math.cos(a) * r * 1.4, sy + math.sin(a) * r * 1.4, sx + math.cos(a) * r * 1.9, sy + math.sin(a) * r * 1.9, math.max(1.5, size * 0.05), C.gold)
    end
    st.circle(sx, sy, r, C.gold)
  end
  if cloud then
    local col = rain and C.faint or C.dim
    st.circle(cx - size * 0.14, cy + size * 0.06, size * 0.16, col)
    st.circle(cx + size * 0.06, cy - size * 0.02, size * 0.22, col)
    st.circle(cx + size * 0.24, cy + size * 0.08, size * 0.14, col)
    st.round(cx - size * 0.3, cy + size * 0.06, size * 0.68, size * 0.16, size * 0.08, col)
  end
  if rain then
    for i = 0, 2 do
      local rx = cx - size * 0.18 + i * size * 0.18
      gfx.line(rx, cy + size * 0.3, rx - size * 0.06, cy + size * 0.44, math.max(1.5, size * 0.05), C.accent)
    end
  end
end

return B
