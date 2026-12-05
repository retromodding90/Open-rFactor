-- Timing Board's monitor (design C): the session's bar (the session and the circuit, its clock in amber, the
-- conditions, the monitor's tabs), the standings as the timing board (the session's best lap purple, a personal best
-- green, your line marked in amber, the gap's bar), the live view with the cameras, your car's figures, the messages,
-- and the session's buttons with DRIVE. Its TIMING tab turns the board into the timing wall (timing.lua): every
-- driver's last lap, best lap, sectors and best sectors, his ideal lap, the gaps and intervals, his last laps' trace,
-- and the timing's events as they come. Every button is the page's own widget (ui.press), the live view the game's
-- (gfx.view), the cameras the port's camera groups.
local M = { PAGES = { "MONITORPAGE", "MONITORPAGEIRC", "MPCLIENTGRID", "MPCLIENTGRIDIRC", "MPHOSTGRID", "MPHOSTGRIDIRC" } }

local st, W, chrome, timing, C, F
local scr
local wall = false     -- the timing wall shown instead of the standings
local scroll = 0       -- the board's first line when the field is longer than the board
local scroll_me = nil  -- your line when the board last brought it into view (the wheel scrolls freely meanwhile)

function M.init(env)
  st, W, chrome, timing = env.style, env.widgets, env.chrome, env.timing
  C, F = st.color, st.font
end

function M.resize(screen)
  scr = screen
end

function M.full(page)
  return true
end

local function px(v) return st.px(v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end
local function txt(c) return c and trim(W.label_of(c)) or "" end

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

-- ---- the parts ----

-- A cell of the bar: a tile with its small label and its value.
local function cell(x, y, w, h, small, big, bigcol, font, size)
  st.tile(x, y, w, h)
  local fs = st.fs(12)
  local pad = px(14)
  if small and small ~= "" then
    gfx.text(F.mono, fs, x + pad, y + px(8), gfx.fit(F.mono, fs, lang.upper(small), w - 2 * pad), C.muted)
    local bs = st.fit_size(font or F.head, st.fs(size or 24), big or "", w - 2 * pad)
    gfx.text(font or F.head, bs, x + pad, y + h - px(8) - st.line_h(font or F.head, bs), gfx.fit(font or F.head, bs, big or "", w - 2 * pad), bigcol or C.text)
  else
    local bs = st.fit_size(font or F.mono_s, st.fs(size or 30), big or "", w - 2 * pad)
    st.text_mid(font or F.mono_s, bs, x + pad, y, w - 2 * pad, h, big or "", bigcol or C.accent, "center")
  end
end

-- The monitor's tabs: the page's buttons of the top row (MONITOR is the page itself, a text), and TIMING, the board's.
local function tabs(page, x, y, w, h)
  local items = {}
  for _, c in ipairs(page.controls) do
    if not c.layer and c.y < 58 and ((c.type == "button" and c.targets and #c.targets > 0 and txt(c) ~= "") or
        (c.type == "text" and c.kind == "GENERIC_TEXT_ALIGN_CENTER" and txt(c) ~= "")) then
      items[#items + 1] = c
    end
  end
  table.sort(items, function(a, b) return a.x < b.x end)
  local n = #items + 1
  local gap = px(6)
  -- each tab as wide as its words want, the room shared in proportion
  local fs = st.fs(15)
  local want, total = {}, 0
  for i, c in ipairs(items) do
    want[i] = gfx.measure(F.head, fs, lang.upper(txt(c))) + px(20)
    total = total + want[i]
  end
  local wl = gfx.measure(F.head, fs, lang.upper(lang.t("mon.timing", "Timing"))) + px(20)
  total = total + wl
  local k = (w - gap * (n - 1)) / math.max(1, total)
  local bx = x
  for i, c in ipairs(items) do
    local bw = want[i] * k
    local label = lang.upper(txt(c))
    if c.type == "text" then
      -- the page shown: lit unless the timing wall is
      local key = "mon.self"
      local on = not wall
      gfx.rect(bx, y, bw, h, on and C.accent or (W.is_hot(key) and C.hover or C.panel))
      st.frame(bx, y, bw, h, on and C.accent or C.line)
      st.text_mid(F.head, st.fit_size(F.head, st.fs(15), label, bw - px(10)), bx + px(5), y, bw - px(10), h, label, on and C.ink or C.text, "center")
      W.hit(key, bx, y, bw, h, function() wall = false end, "button")
    else
      W.button(c, bx, y, bw, h, { label = label, size = 15 })
    end
    bx = bx + bw + gap
  end
  local _ = wl
  local label = lang.upper(lang.t("mon.timing", "Timing"))
  W.own_button("mon.wall", bx, y, x + w - bx, h, label, function() wall = not wall end, { active = wall, size = 15 })
end

-- The columns of the board for this screen.
local function columns(cls, w, wall_on)
  local cols = {}
  local function add(key, label, width, mono, align)
    cols[#cols + 1] = { key = key, label = label, w = width, mono = mono, align = align }
  end
  local wide = cls == "wide" or cls == "ultrawide" or cls == "triple"
  add("pos", "P", 48, true)
  if wall_on and cls ~= "stacked" then add("num", "#", 52, true) end
  add("name", lang.t("col.driver", "Driver"), 0, false)
  if wall_on then
    add("laps", lang.t("col.laps", "Laps"), 52, true, "right")
    if cls ~= "stacked" then add("last", lang.t("col.last", "Last"), 100, true, "right") end
    add("best", lang.t("col.best", "Best"), 100, true, "right")
    if cls ~= "stacked" then
      add("s1", "S1", 76, true, "right")
      add("s2", "S2", 76, true, "right")
      add("s3", "S3", 76, true, "right")
    end
    if cls ~= "stacked" and cls ~= "compact" then
      add("bs1", lang.t("col.bs1", "Best S1"), 96, true, "right")
      add("bs2", lang.t("col.bs2", "Best S2"), 96, true, "right")
      add("bs3", lang.t("col.bs3", "Best S3"), 96, true, "right")
      add("ideal", lang.t("col.ideal", "Ideal"), 104, true, "right")
    end
    add("gap", lang.t("col.gap", "Gap"), 100, true, "right")
    if cls ~= "stacked" then add("int", lang.t("col.int", "Int."), 100, true, "right") end
    if wide then add("hist", lang.t("col.history", "Last laps"), 150, false) end
  else
    if cls ~= "stacked" and cls ~= "compact" then add("class", lang.t("col.class", "Class"), 120, false) end
    add("best", lang.t("col.best", "Best"), 120, true, "right")
    if cls ~= "compact" and cls ~= "stacked" then add("last", lang.t("col.last", "Last"), 110, true, "right") end
    if wide then
      add("s1", "S1", 78, true, "right")
      add("s2", "S2", 78, true, "right")
      add("s3", "S3", 78, true, "right")
    end
    add("gap", lang.t("col.gap", "Gap"), 104, true, "right")
    if cls ~= "stacked" then add("bar", lang.t("col.gapbar", "Gap on track"), 180, false) end
    add("laps", "T", 52, true, "right")
  end
  -- the widths in pixels; the driver's column takes the rest; columns are left out from the right when it is too narrow
  local function total()
    local t = 0
    for _, c in ipairs(cols) do t = t + px(c.w) end
    return t
  end
  while total() + px(180) > w and #cols > 4 do
    -- leave out the least needed column (history, bar, ideal, best sectors, class)
    local drop = nil
    for _, k in ipairs({ "hist", "bar", "bs3", "bs2", "bs1", "ideal", "class", "int", "s3", "s2", "s1", "last" }) do
      for i, c in ipairs(cols) do
        if c.key == k then drop = i break end
      end
      if drop then break end
    end
    if not drop then break end
    table.remove(cols, drop)
  end
  local fixed = total()
  for _, c in ipairs(cols) do
    c.pw = c.w == 0 and math.max(px(140), w - fixed - px(32)) or px(c.w)
  end
  return cols
end

-- A small trace of a driver's last laps (the newest on the right), the best of them lowest.
local function history(hist, x, y, w, h)
  if not hist or #hist == 0 then return end
  local n = math.min(#hist, 8)
  local lo, hi = 1e9, 0
  for i = 1, n do
    lo = math.min(lo, hist[i].t)
    hi = math.max(hi, hist[i].t)
  end
  local span = math.max(0.2, hi - lo)
  local bw = (w - (n - 1) * px(3)) / 8
  for i = 1, n do
    local t = hist[n - i + 1].t
    local share = 0.25 + 0.75 * (t - lo) / span
    local bh = math.max(2, h * share)
    local col = (t == lo) and C.pb or C.cyan
    gfx.rect(x + (i - 1) * (bw + px(3)), y + h - bh, bw, bh, col)
  end
end

-- The board: the standings (or the timing wall) of the session.
local function board(page, x, y, w, h)
  st.tile(x, y, w, h)
  local rows = timing.standings()
  local cols = columns(scr.class, w, wall)
  local hs = st.fs(12)
  local hh = math.floor(st.line_h(F.mono, hs) + px(18))
  local cx = x + px(16)
  for _, c in ipairs(cols) do
    c.x = cx
    local label = lang.upper(c.label)
    local pad = (c.key == "bar" or c.key == "hist") and px(14) or 0
    st.text_mid(F.mono, hs, cx + pad, y, c.pw - px(10) - pad, hh, label, C.muted, c.align)
    cx = cx + c.pw
  end
  gfx.rect(x, y + hh - 1, w, 1, C.line)
  local grid = nil
  for _, c in ipairs(page.controls) do
    if c.type == "list" and c.kind:find("RACEGRID") then grid = c end
  end
  local top = y + hh
  local n = #rows
  if n == 0 then
    st.text_mid(F.mono, st.fs(14), x, top + px(20), w, px(30), lang.upper(lang.t("mon.nosession", "No session running")), C.dim, "center")
    if grid then W.declare(grid, x, top, w, y + h - top, function() end, "table") end
    return
  end
  -- the lines: 46 at the design's size, smaller for a long field (never a text under 11 px), then the board scrolls
  local fs = st.fs(16)
  local min_rh = math.floor(st.line_h(F.mono, fs) + px(8))
  local rh = math.floor(math.max(min_rh, math.min(px(46), (y + h - top) / n)))
  local vis = math.max(1, math.floor((y + h - top) / rh))
  -- your line comes onto the board when it changes (a place gained or lost), never against the wheel
  local me = nil
  for i, r in ipairs(rows) do if r.player then me = i end end
  if scroll > n - vis then scroll = math.max(0, n - vis) end
  if me and me ~= scroll_me and (me <= scroll or me > scroll + vis) then
    scroll = math.max(0, math.min(n - vis, me - math.floor(vis / 2)))
  end
  scroll_me = me
  -- the session's best lap; the gap's longest
  local best = timing.best()
  local maxgap = 0
  for _, r in ipairs(rows) do
    if (r.gap or 0) > maxgap and (r.laps_down or 0) == 0 then maxgap = r.gap end
  end
  gfx.clip(x + 1, top, w - 2, y + h - top - 1)
  for i = scroll + 1, math.min(n, scroll + vis) do
    local r = rows[i]
    local ry = top + (i - scroll - 1) * rh
    local kept = timing.car(r.name) or { bs = {}, hist = {}, best = 0 }
    if r.player then
      gfx.rect(x + 1, ry, w - 2, rh, C.me)
      gfx.rect(x + 1, ry, math.max(3, px(4)), rh, C.accent)
    elseif r.watched then
      gfx.rect(x + 1, ry, w - 2, rh, C.hover)
    end
    gfx.rect(x + 1, ry + rh - 1, w - 2, 1, C.row)
    local personal = (r.best and r.best > 0) and r.best or kept.best
    for _, c in ipairs(cols) do
      local v, col, font = "", C.text, c.mono and F.mono or F.sans_s
      local k = c.key
      if k == "pos" then
        v = tostring(r.pos or i)
        font = F.mono_s
      elseif k == "num" then
        v = r.number and tostring(r.number) or ""
        col = C.muted
      elseif k == "name" then
        v = r.name or ""
        if r.in_pits then v = v .. "  ·  " .. lang.upper(lang.t("mon.pit", "Pit")) end
        col = r.player and C.accent or C.text
      elseif k == "class" then
        v = r.class or ""
        col = C.muted
      elseif k == "best" then
        v = st.lap(r.best)
        col = (best.lap and r.best and math.abs(r.best - best.lap.t) < 0.0005) and C.best or (r.player and r.best and r.best > 0 and C.pb) or C.text
        font = F.mono_s
      elseif k == "last" then
        v = st.lap(r.last)
        col = timing.color_lap(r.last, personal) or C.text
      elseif k == "s1" or k == "s2" or k == "s3" then
        local si = tonumber(k:sub(2))
        local t = r[k]
        v = st.secs(t)
        col = timing.color_sector(si, t, kept.bs[si]) or C.text
      elseif k == "bs1" or k == "bs2" or k == "bs3" then
        local si = tonumber(k:sub(3))
        v = st.secs(kept.bs[si])
        col = timing.color_sector(si, kept.bs[si], nil) or C.muted
      elseif k == "ideal" then
        local a, b2, c3 = kept.bs[1], kept.bs[2], kept.bs[3]
        v = (a and b2 and c3) and st.lap(a + b2 + c3) or "—"
        col = C.cyan
      elseif k == "gap" and (r.status or 0) >= 2 then
        v = (r.status == 3) and lang.t("mon.dq", "DQ") or lang.t("mon.dnf", "DNF")
        col = C.bad
      elseif k == "gap" then
        if i == 1 then v = "—"
        elseif (r.laps_down or 0) > 0 then v = string.format("+%d %s", r.laps_down, lang.t("mon.lap", "L"))
        else v = (r.gap and r.gap > 0) and string.format("+%.3f", r.gap) or "—" end
        col = C.muted
      elseif k == "int" then
        local prev = rows[i - 1]
        if not prev then v = "—"
        elseif (r.laps_down or 0) ~= (prev.laps_down or 0) then v = string.format("+%d %s", math.max(1, (r.laps_down or 0) - (prev.laps_down or 0)), lang.t("mon.lap", "L"))
        else
          local d = (r.gap or 0) - (prev.gap or 0)
          v = d > 0 and string.format("+%.3f", d) or "—"
        end
        col = C.muted
      elseif k == "laps" then
        v = tostring(r.laps or 0)
        col = C.muted
      elseif k == "bar" then
        local share = 0
        if maxgap > 0 and (r.laps_down or 0) == 0 then share = (r.gap or 0) / maxgap end
        if (r.laps_down or 0) > 0 then share = 1 end
        local bh = math.max(4, px(10))
        st.bar(c.x + px(14), ry + (rh - bh) / 2, c.pw - px(28), bh, math.max(0.02, share), r.player and C.accent or C.cyan)
      elseif k == "hist" then
        history(kept.hist, c.x + px(14), ry + px(8), c.pw - px(28), rh - px(16))
      end
      if k ~= "bar" and k ~= "hist" then
        st.text_mid(font, fs, c.x, ry, c.pw - px(10), rh, v, col, c.align)
      end
    end
  end
  gfx.unclip()
  -- the line pressed: the monitor's camera on that car (as a press on the game's grid); the wheel scrolls
  local area = { first = scroll, rh = rh, top = top }
  local act = function(ev)
    if ev and ev.y then
      local row = area.first + math.floor((ev.y - area.top) / area.rh) + 1
      if row >= 1 and row <= n then
        if grid and grid.kind ~= "APP_UNIQUE_SELBOX_RACEGRID" then ui.select(grid.id, row) end
        game.watch(row)
      end
    end
  end
  local extra = { wheel = function(dir) scroll = math.max(0, math.min(n - vis, scroll - dir)) end }
  if grid then W.declare(grid, x, top, w, y + h - top, act, "table", extra)
  else W.hit("mon.grid", x, top, w, y + h - top, act, "table", extra) end
end

-- The live view: the game's 3D view, who it shows, LIVE, its cameras.
local function live(page, x, y, w, h)
  local vh = h - px(44)
  gfx.rect(x, y, w, vh, "#000000")
  gfx.view(x, y, w, vh)
  st.frame(x, y, w, vh, C.line)
  -- the invisible button over the game's view (it opens the expanded page)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and txt(c) == "" and c.w > 300 and c.h > 150 then
      W.declare(c, x, y + px(36), w, vh - px(36), function() ui.press(c.id) end, "button")
    end
  end
  -- who the view follows: the game's "Viewing:" button and its driver
  local who = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  local name = txt(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER"))
  local bar = px(30)
  gfx.rect(x, y, w, bar, "#000000B0")
  if who then
    local label = lang.upper(txt(who)) .. " " .. name
    local bw = math.min(w * 0.7, gfx.measure(F.mono_m, st.fs(13), label) + px(20))
    W.button(who, x, y, bw, bar, { label = label, size = 13, align = "left" })
  end
  local status = txt(by_kind(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS"))
  if status ~= "" then
    local sw = gfx.measure(F.mono_s, st.fs(13), status)
    gfx.rect(x + w - sw - px(32), y + bar / 2 - px(4), px(8), px(8), C.bad)
    gfx.text(F.mono_s, st.fs(13), x + w - sw - px(14), y + (bar - st.line_h(F.mono_s, st.fs(13))) / 2, status, C.text)
  end
  -- the cameras
  local cams = game.cameras()
  local n = #cams
  local cy = y + vh + px(8)
  local gap = px(6)
  local cw = (w - gap * (n - 1)) / math.max(1, n)
  for i, cam in ipairs(cams) do
    local cx = x + (i - 1) * (cw + gap)
    W.own_button("mon.cam" .. i, cx, cy, cw, px(36), lang.upper(cam.name), function() game.camera(i) end,
      { active = cams.current == i, disabled = not cam.ok, size = 13 })
  end
end

-- Your car (the design's four cells): the tyres' wear as a gauge, the fuel in litres, the tyres' temperatures (the
-- middle of their three zones, front left first), the damage; your place and laps when the interface has no car data.
local function your_car(page, x, y, w, h)
  st.tile(x, y, w, h)
  local hud = game.hud()
  local rows = timing.standings()
  local me = nil
  for _, r in ipairs(rows) do if r.player then me = r end end
  local cells
  if hud and hud.tyres and #hud.tyres == 4 then
    local wear, temps = 1, {}
    for i, t in ipairs(hud.tyres) do
      wear = math.min(wear, t.wear or 1)
      local z = t.temps or {}
      temps[i] = string.format("%d", math.floor((z[2] or z[1] or 0) + 0.5))
    end
    local dmg = lang.t("mon.dmg_none", "None")
    local dcol = C.pb
    if (hud.wheels_off or 0) > 0 then dmg, dcol = lang.t("mon.dmg_wheel", "Wheel off"), C.bad
    elseif (hud.suspension_damage or 0) > 0 then dmg, dcol = lang.t("mon.dmg_susp", "Suspension"), C.bad
    elseif hud.body_damaged and hud.body_damaged ~= 0 and hud.body_damaged ~= false then dmg, dcol = lang.t("mon.dmg_body", "Bodywork"), C.warn end
    cells = {
      { lang.t("mon.tyres", "Tyres"), string.format("%d %%", math.floor(wear * 100 + 0.5)), C.text, wear },
      { lang.t("mon.fuel", "Fuel"), hud.fuel_l and string.format("%.1f L", hud.fuel_l) or string.format("%d %%", math.floor((hud.fuel or 0) * 100 + 0.5)), C.text },
      { lang.t("mon.temps", "Tyres °C"), temps[1] .. " · " .. temps[2], C.text, nil, temps[3] .. " · " .. temps[4] },
      { lang.t("mon.damage", "Damage"), lang.upper(dmg), dcol },
    }
  else
    cells = {
      { lang.t("mon.pos", "Position"), me and ("P" .. me.pos .. " / " .. #rows) or "—", C.text },
      { lang.t("mon.fuel", "Fuel"), hud and string.format("%d %%", math.floor((hud.fuel or 0) * 100 + 0.5)) or "—", C.text },
      { lang.t("col.last", "Last"), st.lap(hud and hud.last_lap or (me and me.last)), C.text },
      { lang.t("col.best", "Best"), st.lap(me and me.best), C.pb },
    }
  end
  local one = w < px(200)
  local per = one and 1 or 2
  local nrow = math.ceil(#cells / per)
  local cw, chh = (w - px(12) * (per + 1)) / per, (h - px(12) * (nrow + 1)) / nrow
  for i, c in ipairs(cells) do
    local cx = x + px(12) + ((i - 1) % per) * (cw + px(12))
    local cyy = y + px(12) + math.floor((i - 1) / per) * (chh + px(12))
    gfx.text(F.mono, st.fs(12), cx, cyy, gfx.fit(F.mono, st.fs(12), lang.upper(c[1]), cw), C.muted)
    local vs = st.fit_size(F.mono_s, c[5] and st.fs(15) or st.fs(20), c[2], cw)
    local vy = cyy + st.line_h(F.mono, st.fs(12)) + px(2)
    gfx.text(F.mono_s, vs, cx, vy, gfx.fit(F.mono_s, vs, c[2], cw), c[3])
    if c[5] then
      -- the rear tyres under the front ones
      gfx.text(F.mono_s, vs, cx, vy + st.line_h(F.mono_s, vs), gfx.fit(F.mono_s, vs, c[5], cw), c[3])
    end
    if c[4] and vy + st.line_h(F.mono_s, vs) + px(8) < cyy + chh + px(10) then
      st.bar(cx, vy + st.line_h(F.mono_s, vs) + px(4), cw, math.max(3, px(6)), c[4], c[4] > 0.5 and C.pb or c[4] > 0.25 and C.warn or C.bad)
    end
  end
end

-- The track seen from above (game.map: its AIW path, the pit lane, the cars where they are), the cars' places on it,
-- you in amber. The design's "CIRCUIT · 12 CARS" panel.
local function track_map(x, y, w, h)
  st.tile(x, y, w, h)
  local m = game.map and game.map()
  local fs = st.fs(12)
  local n = m and m.cars and #m.cars or #timing.standings()
  gfx.text(F.mono, fs, x + px(12), y + px(8), gfx.fit(F.mono, fs, lang.upper(string.format("%s · %d %s", lang.t("mon.circuit", "Circuit"), n,
    lang.t("mon.cars", "cars"))), w - px(24)), C.muted)
  if not m or not m.path or #m.path < 2 then return end
  local top = y + px(8) + st.line_h(F.mono, fs) + px(4)
  local bx, by, bw, bh = x + px(12), top, w - px(24), y + h - top - px(10)
  local k = math.min(bw / math.max(0.01, m.w or 1), bh / math.max(0.01, m.h or 1))
  local ox = bx + (bw - (m.w or 1) * k) / 2
  local oy = by + (bh - (m.h or 1) * k) / 2
  -- (the path's points are {x, y}; a car has x and y)
  local function pt(p) return ox + (p.x or p[1] or 0) * k, oy + (p.y or p[2] or 0) * k end
  local function poly(points, width, color, closed)
    local step = math.max(1, math.floor(#points / 400))
    local px0, py0 = pt(points[1])
    local fx, fy = px0, py0
    for i = 1 + step, #points, step do
      local x1, y1 = pt(points[i])
      gfx.line(px0, py0, x1, y1, width, color)
      px0, py0 = x1, y1
    end
    if closed then gfx.line(px0, py0, fx, fy, width, color) end
  end
  if m.pit and #m.pit > 1 then poly(m.pit, math.max(1, px(2)), C.line2, false) end
  poly(m.path, math.max(3, px(8)), C.line2, true)
  poly(m.path, math.max(1, px(2)), C.cyan, true)
  -- where each sector starts: the start line in white, the others in amber, named
  for i, s in ipairs(m.sectors or {}) do
    local sx, sy = pt(s)
    local q = math.max(3, px(5))
    gfx.rect(sx - q, sy - q, 2 * q, 2 * q, i == 1 and C.text or C.accent)
    local lab = i == 1 and lang.t("map.sf", "S/F") or ("S" .. (s.sector or i))
    gfx.text(F.mono, st.fs(11), sx + q + 2, sy - q - st.line_h(F.mono, st.fs(11)), lab, i == 1 and C.text or C.accent)
  end
  local r = math.max(3, px(5))
  local mine = nil
  for _, c in ipairs(m.cars or {}) do
    local cx, cy2 = pt(c)
    if c.player then mine = { cx, cy2 }
    else gfx.rect(cx - r, cy2 - r, 2 * r, 2 * r, c.in_pits and C.dim or C.text) end
  end
  if mine then
    local r2 = math.max(4, px(7))
    gfx.rect(mine[1] - r2, mine[2] - r2, 2 * r2, 2 * r2, C.accent)
  end
end

-- The messages: the timing's events, the message line, the chat (its list, its line, its buttons).
local function messages(page, x, y, w, h)
  st.tile(x, y, w, h)
  local chat = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
  local input = by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  local auto = by_kind(page, "APP_TOGGLEAUTOSCROLLCHATBOX")
  local fs = st.fs(13)
  local hb = px(30)
  -- the head: MESSAGES, the chat's buttons (CHAT, LOBBY CHAT...), the auto scroll
  gfx.text(F.mono, st.fs(12), x + px(12), y + (hb - st.line_h(F.mono, st.fs(12))) / 2, lang.upper(lang.t("mon.messages", "Messages")), C.muted)
  local bx = x + w - px(6)
  local small = {}
  for _, c in ipairs(page.controls) do
    if not c.layer and c.type == "button" and txt(c) ~= "" and c.y > 300 and c.y < 360 and c.kind ~= "APP_BUTTON_REPLAYCHANGEVEHICLE" then small[#small + 1] = c end
  end
  if auto then small[#small + 1] = auto end
  for i = #small, 1, -1 do
    local c = small[i]
    local label = lang.upper(txt(c))
    local bw = math.min(w * 0.42, gfx.measure(F.head_s, st.fs(12), label) + px(20))
    bx = bx - bw
    W.button(c, bx, y + px(4), bw, hb - px(8), { label = label, size = 12 })
    bx = bx - px(4)
  end
  local ly = y + hb
  local ih = input and px(30) or 0
  local lh = h - hb - ih - px(8)
  local lines = {}
  local m = ui.message()
  if m and m ~= "" then lines[#lines + 1] = { m, C.accent } end
  for i, e in ipairs(timing.events()) do
    if i > 6 then break end
    lines[#lines + 1] = { e.text, e.color == "best" and C.best or e.color == "pb" and C.pb or C.text }
  end
  -- the chat's list when it has lines, else the events
  local rows = chat and ui.rows(chat.id) or {}
  if chat and #rows > 0 then
    W.list(chat, x + px(6), ly, w - px(12), lh, { size = 13, mono = true })
  else
    local fl = st.line_h(F.mono, fs)
    local yy = ly + px(4)
    gfx.clip(x, ly, w, lh)
    for _, l in ipairs(lines) do
      if yy + fl > ly + lh then break end
      gfx.text(F.mono, fs, x + px(12), yy, gfx.fit(F.mono, fs, l[1], w - px(24)), l[2])
      yy = yy + fl + px(2)
    end
    gfx.unclip()
    if chat then W.declare(chat, x + px(6), ly, w - px(12), lh, function() end, "list", { list = chat }) end
  end
  if input then W.textbox(input, x + px(6), y + h - ih - px(6), w - px(12), ih, { size = 13, placeholder = lang.t("mon.chat", "Chat") }) end
end

-- The session's buttons: the page's own that the other parts do not draw (next session, finish, boot, add AI...).
local function session_buttons(page, x, y, w, h, drawn)
  local list = {}
  for _, c in ipairs(page.controls) do
    local bare = c.type == "button" and txt(c) == ""
    if not drawn[c.id] and W.interactive(c) and c.type ~= "list" and c.type ~= "textbox" and not c.layer
      and not (bare and not (c.targets and #c.targets > 0)) and not (bare and c.w > 300) then
      if not (c.type == "button" and c.targets and #c.targets > 0 and c.y < 58) and c.kind ~= "APP_BUTTON_REPLAYCHANGEVEHICLE"
        and c.kind ~= "APP_TOGGLEAUTOSCROLLCHATBOX" and not (c.type == "button" and not bare and c.y > 300 and c.y < 360) then
        list[#list + 1] = c
      end
    end
  end
  if #list == 0 then return 0 end
  local gap = px(6)
  local bw = (w - gap * (#list - 1)) / #list
  for i, c in ipairs(list) do
    local label = nil
    if c.type == "button" and txt(c) == "" and c.targets and c.targets[1] then
      label = lang.upper(chrome.title_of({ name = c.targets[1], controls = {} }))
    end
    W.any(c, x + (i - 1) * (bw + gap), y, bw, h, { size = 14, label = label })
  end
  return h
end

-- QUIT and DRIVE: the layer's own buttons (LEAVE TRACK, DRIVE).
local function main_buttons(page, x, y, w, h)
  local quit = nil
  local drive = nil
  local others = {}
  for _, c in ipairs(page.controls) do
    if c.layer and (c.type == "button" or c.type == "toggle") and c.state then
      if c.kind == "APP_BUTTON_TOREALTIME" then drive = c
      elseif c.kind == "APP_BUTTON_BACKTOMAIN" then quit = c
      elseif txt(c) ~= "" then others[#others + 1] = c end
    end
  end
  local gap = px(8)
  local bx = x
  local n = (quit and 1 or 0) + #others
  local dw = drive and math.floor(w * 0.5) or 0
  local qw = n > 0 and (w - dw - (drive and gap or 0) - (n - 1) * gap) / n or 0
  if quit then
    W.button(quit, bx, y, qw, h, { size = 18, label = lang.upper(txt(quit)) })
    bx = bx + qw + gap
  end
  for _, c in ipairs(others) do
    W.button(c, bx, y, qw, h, { size = 16 })
    bx = bx + qw + gap
  end
  if drive then
    local label = lang.upper(lang.t("mon.drive", "Drive"))
    W.button(drive, x + w - dw, y, dw, h, { primary = true, big = true, size = 24, label = label })
    W.focus_first(drive.id)
  end
end

-- The game's ghost button of the page (a 4 x 4 at its corner): declared where it is, at the screen's corner.
local function ghosts(page)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and txt(c) == "" and c.w < 10 and not c.layer then
      W.declare(c, 0, 0, math.max(2, px(4)), math.max(2, px(4)), function() ui.press(c.id) end, "button")
    end
  end
end

function M.draw(page, body, under)
  ghosts(page)
  local safe = scr.safe
  local x0, w0 = safe.x + px(28), safe.w - px(56)
  local y0 = px(20)
  local g = px(12)
  local cls = scr.class
  -- the bar: 12 columns
  local hb = px(64)
  local sess = txt(by_kind(page, "APP_TEXTVALUE_CURRENTSESSION"))
  local s = game.session()
  if sess == "" and s and s.name then sess = s.name end
  local track = ""
  for _, c in ipairs(page.controls) do if c.kind == "APP_TEXTVALUE_CURRENTTRACK" then track = txt(c) end end
  local clock = txt(by_kind(page, "APP_TEXTVALUE_CURRENTSESSIONTIME"))
  if (clock == "" or clock:find("%-:")) and s and s.clock and s.clock ~= "" then clock = s.clock end
  local wt = game.weather()
  local stacked = cls == "stacked"
  local u = (w0 - 11 * g) / 12
  local function span(n) return n * u + (n - 1) * g end
  if stacked or cls == "compact" then
    -- portrait and 4:3: two rows of the bar (the session, its clock, in 4:3 the conditions; then the tabs)
    local third = cls == "compact" and (w0 - 2 * g) / 3 or 0
    local hw = cls == "compact" and third or (w0 - g) / 2
    cell(x0, y0, hw, hb, sess, lang.upper(track))
    cell(x0 + hw + g, y0, hw, hb, nil, clock)
    if cls == "compact" then
      local wx = x0 + 2 * (hw + g)
      st.tile(wx, y0, hw, hb)
      local parts = {}
      if wt.air then parts[#parts + 1] = lang.t("mon.air", "Air") .. " " .. wt.air end
      if wt.track then parts[#parts + 1] = lang.t("mon.track", "Track") .. " " .. wt.track end
      local l1 = lang.upper(table.concat(parts, " · "))
      local fs = st.fs(13)
      gfx.text(F.mono_m, fs, wx + px(12), y0 + px(10), gfx.fit(F.mono_m, fs, l1 ~= "" and l1 or "—", hw - px(24)), C.text)
      if wt.now then gfx.text(F.mono_m, fs, wx + px(12), y0 + hb - px(10) - st.line_h(F.mono_m, fs), gfx.fit(F.mono_m, fs, lang.upper(lang.tr(wt.now)), hw - px(24)), C.cyan) end
    end
    tabs(page, x0, y0 + hb + g, w0, px(40))
    y0 = y0 + hb + g + px(40) + g
  else
    local a, b, c, d = 3, 2, 3, 4
    if cls == "compact" then a, b, c, d = 4, 2, 2, 4 end
    cell(x0, y0, span(a), hb, sess, lang.upper(track))
    cell(x0 + span(a) + g, y0, span(b), hb, nil, clock)
    local wx = x0 + span(a + b) + g
    st.tile(wx, y0, span(c), hb)
    local parts = {}
    if wt.air then parts[#parts + 1] = { lang.t("mon.air", "Air") .. " " .. wt.air, C.text } end
    if wt.track then parts[#parts + 1] = { lang.t("mon.track", "Track") .. " " .. wt.track, C.text } end
    if wt.now then parts[#parts + 1] = { lang.tr(wt.now), C.cyan } end
    if #parts == 0 then parts[1] = { "—", C.dim } end
    local pw = (span(c) - px(16)) / #parts
    for i, p in ipairs(parts) do
      local fs = st.fit_size(F.mono_m, st.fs(14), lang.upper(p[1]), pw - px(6))
      st.text_mid(F.mono_m, fs, wx + px(8) + (i - 1) * pw, y0, pw - px(6), hb, lang.upper(p[1]), p[2], "center")
    end
    tabs(page, x0 + span(a + b + c) + g, y0 + px(8), span(d), hb - px(16))
    y0 = y0 + hb + g
  end
  local bottom = scr.h - px(20)
  local h0 = bottom - y0
  local drawn = {}
  local function mark(kind)
    local c = by_kind(page, kind)
    if c then drawn[c.id] = true end
  end
  if stacked then
    -- portrait: the live view on top, the board, the buttons at the bottom
    local vh = math.floor(w0 * 9 / 16) + px(44)
    live(page, x0, y0, w0, vh)
    local bh = px(58)
    local sb = session_buttons(page, x0, bottom - bh - g - px(44), w0, px(44), drawn)
    main_buttons(page, x0, bottom - bh, w0, bh)
    local by = y0 + vh + g
    board(page, x0, by, w0, bottom - bh - g - (sb > 0 and (sb + g) or 0) - by)
    -- the chat stays reachable: its widgets over the board's foot when there is no room (portrait)
    local chat = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
    if chat then
      local mh = px(150)
      messages(page, x0, bottom - bh - g - (sb > 0 and (sb + g) or 0) - mh, w0, mh)
    end
    return
  end
  if wall then
    -- the timing wall: the board across the width, the events and the buttons under it
    local fh = px(150)
    board(page, x0, y0, w0, h0 - fh - g)
    local fy = bottom - fh
    local ew = math.floor(w0 * 0.4)
    messages(page, x0, fy, ew, fh)
    local mw = game.map and math.floor(w0 * 0.2) or 0
    if mw > 0 then track_map(x0 + ew + g, fy, mw, fh) end
    local rx = x0 + ew + g + (mw > 0 and (mw + g) or 0)
    local rw = w0 - (rx - x0)
    local sb = session_buttons(page, rx, fy, rw, px(44), drawn)
    main_buttons(page, rx, bottom - px(58), rw, px(58))
    -- the live view's widgets have their place on the standings' side: here a small view over the events' right
    local who = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
    if who then
      local label = lang.upper(txt(who)) .. " " .. txt(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER"))
      W.button(who, rx, fy + (sb > 0 and px(52) or 0), rw, px(34), { label = label, size = 13, align = "left" })
    end
    for _, c in ipairs(page.controls) do
      if c.type == "button" and txt(c) == "" and c.w > 300 and c.h > 150 then
        W.declare(c, rx, fy + px(92), rw, px(4), function() ui.press(c.id) end, "button")
      end
    end
    return
  end
  -- the standings on the left (8 of 12 columns; 7 in compact), the right column: the live view, your car, the
  -- messages, the buttons
  local lc = cls == "compact" and 7 or 8
  if cls == "wide" or cls == "ultrawide" or cls == "triple" then lc = 8 end
  local lw = span(lc)
  local rx = x0 + lw + g
  local rw = w0 - lw - g
  board(page, x0, y0, lw, h0)
  local vh = math.floor(rw * 9 / 16) + px(44)
  live(page, rx, y0, rw, vh)
  local y = y0 + vh + g
  local bh = px(58)
  local sbh = px(44)
  local yb = bottom - bh
  local sb = session_buttons(page, rx, yb - g - sbh, rw, sbh, drawn)
  local ylim = yb - g - (sb > 0 and (sbh + g) or 0)
  local carh = math.min(px(170), (ylim - y) * 0.55)
  if game.map then
    local mw = math.floor(rw * 0.55)
    track_map(rx, y, mw, carh)
    your_car(page, rx + mw + g, y, rw - mw - g, carh)
  else
    your_car(page, rx, y, rw, carh)
  end
  y = y + carh + g
  messages(page, rx, y, rw, ylim - y)
  main_buttons(page, rx, yb, rw, bh)
end

return M
