-- Engineer's monitor (design F): the pit wall of the station. The standings with each sector's colour (the session's
-- best purple, the driver's best green, slower amber), the live view (the game's 3D view and its cameras), the circuit
-- and its conditions, the watched car's speed over the lap against its best lap (recorded by the theme, data.lua), the
-- session's buttons and "Drive". Its variants: the conditions (MONITOR MAXIMIZED), the results (POST RACE MONITOR),
-- the view alone (CHAT_EXPANDED), the station's telemetry (TELEMETRY, which the game leaves empty) and the track map.
local M = { draws_drive = true }
M.pages = { "MONITORPAGE", "MONITORPAGEIRC", "POST RACE MONITOR", "MONITOR MAXIMIZED", "MONITOR MAXIMIZED IRC", "CHAT_EXPANDED",
            "TELEMETRY", "TRACK MAP", "MPCLIENTGRID", "MPCLIENTGRIDIRC", "MPHOSTGRID", "MPHOSTGRIDIRC", "MP CLIENT GRID MONITOR",
            "MP CLIENT GRID MONITOR IRC", "MP HOST GRID MONITOR", "MP HOST GRID MONITOR IRC", "MP_CLIENT_CHAT_EXPANDED", "MP_HOST_CHAT_EXPANDED" }
local st, kit, generic, data, chrome, C, F, px, fs
local scr

function M.init(env)
  st, kit, generic, data, chrome = env.style, env.kit, env.generic, env.data, env.chrome
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

-- The page's button that opens that page.
local function by_target(page, target)
  for _, c in ipairs(page.controls) do
    if (c.type == "button") and c.targets and c.targets[1] == target then return c end
  end
end

local function panel(x, y, w, h, caption, right)
  st.panel(x, y, w, h)
  if caption or right then st.caption_pair(x + px(14), y + px(12), w - px(28), caption, right) end
  return y + math.max(px(34), px(12) + st.line_h(F.mono_m, fs(11)) + px(8))
end

-- ---- the header: the session's bar, the flag, the station's tabs (and its telemetry) ----

function M.header(page, safe)
  local extra = {}
  if page.name ~= "TELEMETRY" then
    extra[#extra + 1] = { label = lang.upper(lang.t("tab.telemetry", "Telemetry")), key = "tabtele", act = function() ui.open("TELEMETRY") end }
  else
    extra[#extra + 1] = { label = lang.upper(lang.t("tab.telemetry", "Telemetry")), key = "tabtele", on = true }
  end
  return chrome.session_header(page, safe.x, safe.w, extra)
end

function M.keys(page)
  return { { lang.t("key.esc", "Esc"), lang.t("key.back", "Back") }, { "△", lang.t("key.camera", "Camera") } }
end

-- The footer's state: the watched car's fuel, lap, sector, speed and gear.
function M.status(page)
  local h = game.hud()
  if not h then return nil end
  local parts = {}
  if h.fuel_l then
    parts[#parts + 1] = string.format("%s %.1f L", lang.upper(lang.t("hud.fuel", "Fuel")), h.fuel_l)
  else
    parts[#parts + 1] = string.format("%s %d %%", lang.upper(lang.t("hud.fuel", "Fuel")), math.floor((h.fuel or 0) * 100 + 0.5))
  end
  if h.tyres and #h.tyres == 4 then
    local wsum = 0
    for _, t in ipairs(h.tyres) do wsum = wsum + (t.wear or 1) end
    parts[#parts + 1] = string.format("%s %d %%", lang.upper(lang.t("hud.tyres", "Tyres")), math.floor(wsum / 4 * 100 + 0.5))
  end
  if h.body_damaged ~= nil then
    local dmg = (h.body_damaged or (h.wheels_off or 0) > 0 or (h.suspension_damage or 0) > 0)
    parts[#parts + 1] = lang.upper(dmg and lang.t("hud.damage", "Damage") or lang.t("hud.no_damage", "No damage"))
  end
  if h.laps_total and h.laps_total > 0 then
    parts[#parts + 1] = string.format("%s %d / %d", lang.upper(lang.t("hud.lap", "Lap")), h.laps or 0, h.laps_total)
  else
    parts[#parts + 1] = string.format("%s %d", lang.upper(lang.t("hud.lap", "Lap")), h.laps or 0)
  end
  parts[#parts + 1] = string.format("S%d", h.sector or 1)
  parts[#parts + 1] = string.format("%d KM/H", math.floor((h.speed or 0) * 3.6 + 0.5))
  return { table.concat(parts, " · "), C.text2 }
end

-- ---- the standings ----

-- The sectors' colours: the session's best (purple), the driver's best (green), else amber; none grey.
local best_sector = {}     -- [driver][k] his best of sector k this session
local function sector_colour(name, k, v, session_best, own_best)
  if not v or v <= 0 then return "#30363E" end
  local b = best_sector[name] or {}
  best_sector[name] = b
  if not b[k] or v < b[k] then b[k] = v end
  if own_best and own_best > 0 then b[k] = math.min(b[k], own_best) end
  if session_best[k] and v <= session_best[k] + 1e-6 then return C.best end
  if v <= b[k] + 1e-6 then return C.good end
  return C.warn
end

local function standings(page, x, y, w, h, cols_mode)
  local rows = game.standings()
  local grid = nil
  for _, c in ipairs(page.controls) do
    if c.type == "list" and c.kind:find("RACEGRID") then grid = c end
  end
  local top = panel(x, y, w, h, nil)
  local mono = F.mono_m
  -- the columns this width has room for
  local cols = {
    { key = "pos", label = "P", w = 34 },
    { key = "name", label = lang.tr("DRIVER"), w = 0 },
    { key = "sectors", label = "S1 S2 S3", w = 82, hide = cols_mode == "narrow" },
    { key = "last", label = lang.t("col.last", "Last"), w = 92, hide = cols_mode == "narrow" },
    { key = "best", label = lang.t("col.best", "Best"), w = 92 },
    { key = "gap", label = lang.tr("GAP"), w = 82 },
    { key = "laps", label = lang.tr("LAPS"), w = 46, hide = cols_mode ~= "wide" },
  }
  local fixed = 0
  for _, c in ipairs(cols) do if not c.hide and c.w > 0 then fixed = fixed + px(c.w) end end
  local namew = math.max(px(100), w - px(28) - fixed)
  local cx = x + px(14)
  local hz = fs(10)
  for _, c in ipairs(cols) do
    if not c.hide then
      c.x, c.cw = cx, c.w == 0 and namew or px(c.w)
      gfx.text(mono, hz, cx, y + px(12), gfx.fit(mono, hz, lang.upper(c.label), c.cw - px(6)), C.label)
      cx = cx + c.cw
    end
  end
  gfx.rect(x + 1, y + px(30), w - 2, 1, C.well_line)
  local session_best = {}
  local best_lap = nil
  for _, r in ipairs(rows) do
    for k, v in ipairs({ r.s1, r.s2, r.s3, r.best_s1, r.best_s2, r.best_s3 }) do
      local kk = (k - 1) % 3 + 1
      if v and v > 0 and (not session_best[kk] or v < session_best[kk]) then session_best[kk] = v end
    end
    if r.best and r.best > 0 and (not best_lap or r.best < best_lap) then best_lap = r.best end
  end
  local rh = math.max(px(28), math.min(px(44), (h - px(40)) / math.max(1, math.min(#rows, 16))))
  local n = math.max(1, math.floor((h - px(36)) / rh))
  -- the rows shown: the grid's place in them (the wheel scrolls it), the watched car (else yours) brought into view
  -- when it changes
  local keep = nil
  for i, r in ipairs(rows) do
    if r.watched or (r.player and not keep) then keep = i end
  end
  local first = 1
  if grid then
    first = math.max(1, math.min(ui.first(grid.id, n, keep), #rows - n + 1))
  elseif keep and keep > n then
    first = keep - n + 1
  end
  local fz = fs(14)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = y + px(32) + (i - first) * rh
    if r.player then
      gfx.gradient(x + 1, ry, w - 2, rh, "#00C2FF38", "#00C2FF0A", false)
      gfx.rect(x + 1, ry, px(3), rh, C.accent)
    elseif r.watched then
      gfx.rect(x + 1, ry, w - 2, rh, "#FFFFFF0D")
    end
    gfx.rect(x + 1, ry + rh - 1, w - 2, 1, C.row_line)
    local font = r.player and F.bold or F.medium
    for _, c in ipairs(cols) do
      if not c.hide then
        local ty = ry + (rh - st.line_h(mono, fz)) / 2
        if c.key == "pos" then
          gfx.text(F.mono_b, fz, c.x, ty, tostring(r.pos), C.text)
        elseif c.key == "name" then
          local hue = (#(r.team or "") * 37) % 6
          local tc = ({ "#E9EDF1", "#2F6BFF", "#FF5D5D", C.accent, "#FFC24B", "#34D27B" })[hue + 1]
          gfx.rect(c.x, ry + rh * 0.25, px(4), rh * 0.5, tc)
          local name = r.name
          if r.in_pits then name = name .. "  ·  " .. lang.upper(lang.t("tag.pit", "Pit")) end
          gfx.text(font, fz, c.x + px(12), ry + (rh - st.line_h(font, fz)) / 2, gfx.fit(font, fz, name, c.cw - px(18)), r.player and "#FFFFFF" or C.text)
        elseif c.key == "sectors" then
          local cw, ch = px(22), px(12)
          local own = { r.best_s1, r.best_s2, r.best_s3 }
          for k, v in ipairs({ r.s1, r.s2, r.s3 }) do
            st.rrect(c.x + (k - 1) * (cw + px(3)), ry + (rh - ch) / 2, cw, ch, px(2), sector_colour(r.name, k, v, session_best, own[k]))
          end
        elseif c.key == "last" or c.key == "best" then
          local v = r[c.key]
          local t = game.laptime(v or 0)
          local col = C.text2
          if c.key == "best" and best_lap and v == best_lap then col = C.best end
          if c.key == "last" and v and v > 0 and v == r.best then col = C.good end
          gfx.text(mono, fz, c.x, ty, t ~= "" and t or "—", col)
        elseif c.key == "gap" then
          local t
          if i == 1 then t = lang.upper(lang.t("col.leader", "Leader"))
          elseif r.laps_down and r.laps_down > 0 then t = string.format("+%d %s", r.laps_down, lang.t("col.laps_short", "L"))
          elseif r.gap and r.gap > 0 then t = string.format("+%.3f", r.gap)
          else t = "—" end
          gfx.text(mono, fz, c.x, ty, gfx.fit(mono, fz, t, c.cw - px(4)), C.muted)
        elseif c.key == "laps" then
          gfx.text(mono, fz, c.x, ty, tostring(r.laps or 0), C.muted)
        end
      end
    end
  end
  if #rows == 0 then
    gfx.text(F.body, fs(14), x + px(14), y + px(44), lang.t("monitor.no_cars", "No car on the track yet."), C.muted)
  end
  -- the grid is the game's list: a press on a row watches that car (its select), the wheel scrolls it
  if grid then
    local gy = y + px(32)
    kit.hit({ key = kit.key_of(grid), x = x, y = gy, w = w, h = h - px(32), id = grid.id,
      act = function(ev)
        if ev then
          local row = first + math.floor((ev.y - gy) / rh)
          if row >= 1 and row <= #rows then ui.select(grid.id, row) end
        else
          ui.select(grid.id, (grid.selected or 0) % math.max(1, #rows) + 1)
        end
      end,
      wheel = function(dir) ui.scroll(grid.id, -dir) end,
      list = { id = grid.id, count = #rows, selected = grid.selected or 0, n = n } })
  end
end

-- ---- the live view ----

local function live(page, x, y, w, h)
  st.rbox(x - 1, y - 1, w + 2, h + 2, px(6), C.panel_line, "#0B0C0E")
  gfx.view(x, y, w, h)
  -- the view's own press (the game's: the view enlarged)
  local big = nil
  for _, c in ipairs(page.controls) do
    if c.type == "button" and kit.label_of(c) == "" and c.targets and c.targets[1] and c.targets[1]:find("CHAT_EXPANDED") and c.w > 200 then big = c end
  end
  if big then
    kit.hit({ key = kit.key_of(big), x = x, y = y, w = w, h = h, id = big.id, nav = false, act = function() kit.press(big) end })
  end
  -- LIVE, and who is watched (the game's "Viewing:" button cycles the car)
  local status = kit.label_of(by_kind(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS"))
  local bx = x + px(12)
  local by = y + px(10)
  local cz = fs(11)
  if status ~= "" then
    local sw = gfx.measure(F.mono_b, cz, "● " .. status) + px(16)
    st.rrect(bx, by, sw, px(22), px(3), C.live)
    gfx.text(F.mono_b, cz, bx + px(8), by + (px(22) - st.line_h(F.mono_b, cz)) / 2, "● " .. status, "#FFFFFF")
    bx = bx + sw + px(8)
  end
  local view = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  local who = kit.label_of(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER"))
  local hud = game.hud()
  if view then
    local label = kit.label_of(view) .. " " .. who
    if hud then label = label .. string.format(" · %d km/h · %d", math.floor((hud.speed or 0) * 3.6 + 0.5), hud.gear or 0) end
    local lw = math.min(w - (bx - x) - px(12), gfx.measure(F.mono_m, cz, label) + px(16))
    local key = kit.key_of(view)
    st.rrect(bx, by, lw, px(22), px(3), kit.hot(key) and "#2A2E33E6" or "#08090AB3")
    gfx.text(F.mono_m, cz, bx + px(8), by + (px(22) - st.line_h(F.mono_m, cz)) / 2, gfx.fit(F.mono_m, cz, label, lw - px(14)), C.text)
    kit.hit({ key = key, x = bx, y = by, w = lw, h = px(22), id = view.id, act = function() kit.press(view) end })
  end
  -- the cameras (the port's camera groups), and the sector's time against the best
  local cams = game.cameras()
  local ch = px(32)
  local cy = y + h - ch - px(10)
  local cx = x + px(12)
  -- every camera group keeps its button: the row takes two thirds of the view (the sector's time after it), the whole
  -- width when it needs it, its buttons narrower when even that is short
  local total = 0
  for _, cam in ipairs(cams) do total = total + gfx.measure(F.medium, fs(13), cam.name) + px(24) + px(6) end
  local room = w * 0.66
  local show_sector = true
  if total > room then room, show_sector = w - px(24), false end
  local k = total > room and room / total or 1
  for i, cam in ipairs(cams) do
    local label = cam.name
    local cw = (gfx.measure(F.medium, fs(13), label) + px(24)) * k
    local key = "cam" .. i
    local on = cams.current == i
    st.rbox(cx, cy, cw, ch, px(4), on and C.accent or C.btn_line, on and "#0B2A36E6" or (kit.hot(key) and "#2A2E33E6" or "#08090AC0"))
    local lz = st.fit_size(on and F.bold or F.medium, fs(13), label, cw - px(8))
    st.vtext(on and F.bold or F.medium, lz, cx, cy, ch, gfx.fit(F.medium, lz, label, cw - px(6)), cam.ok and C.text or C.dim, "center", cw)
    if cam.ok then kit.hit({ key = key, x = cx, y = cy, w = cw, h = ch, act = function() game.camera(i) end }) end
    cx = cx + cw + px(6)
  end
  if show_sector and hud and hud.s1 and hud.s1 > 0 then
    local t = string.format("S1 · %s", game.laptime(hud.s1))
    local d = (hud.best_s1 and hud.best_s1 > 0) and (hud.s1 - hud.best_s1) or nil
    local tz = fs(12)
    local tw = gfx.measure(F.mono_m, tz, t)
    local dt = d and string.format(" %+.3f", d) or ""
    local dw = gfx.measure(F.mono_m, tz, dt)
    gfx.text(F.mono_m, tz, x + w - px(12) - dw - tw, cy + (ch - st.line_h(F.mono_m, tz)) / 2, t, C.text2)
    if d then gfx.text(F.mono_m, tz, x + w - px(12) - dw, cy + (ch - st.line_h(F.mono_m, tz)) / 2, dt, d <= 0 and C.good or C.bad) end
  end
end

-- ---- the circuit and its conditions ----

local function circuit(page, x, y, w, h)
  local rows = game.standings()
  local top = panel(x, y, w, h, lang.t("monitor.circuit", "Circuit"), string.format(lang.t("monitor.cars", "%d cars"), #rows))
  local t = game.track()
  local cells_h = math.max(px(48), st.line_h(F.mono_m, fs(10)) + st.line_h(F.mono_m, fs(13)) + px(12))
  local mh = h - (top - y) - cells_h - px(18)
  local map = data.track_map()
  if map and map.path and #map.path > 2 and mh > px(40) then
    -- the AIW's path seen from above, the pit lane, the cars where they are (game.map)
    data.draw_map(map, x + px(14), top, w - px(28), mh)
  elseif t and t.map and t.map ~= "" and mh > px(40) then
    -- the map kept square (its file's own shape is not known to the theme: square as the game's maps)
    local side = math.min(w - px(28), mh)
    gfx.game_image(t.map, x + (w - side) / 2, top, side, side)
  elseif mh > px(40) then
    -- no map: the cars by sector (the lap as a line, each car in its third)
    local ly = top + mh / 2
    gfx.rect(x + px(20), ly, w - px(40), px(3), "#0A0B0C")
    for k = 1, 2 do gfx.rect(x + px(20) + (w - px(40)) * k / 3, ly - px(8), 1, px(19), C.dim) end
    for i, r in ipairs(rows) do
      local s = math.max(1, math.min(3, r.sector or 1))
      local px0 = x + px(20) + (w - px(40)) * ((s - 1) + (i % 7) / 8 + 0.06) / 3
      st.rrect(px0 - px(4), ly - px(3), px(8), px(8), px(4), r.player and C.accent or C.text)
    end
  end
  local w3 = (w - px(28) - px(12)) / 3
  local wt = game.weather()
  local cells = { { lang.t("weather.air", "Air"), wt.air }, { lang.t("weather.track", "Track"), wt.track }, { lang.t("weather.now", "Now"), wt.now } }
  local cy = y + h - cells_h - px(12)
  for i, c in ipairs(cells) do
    local cx = x + px(14) + (i - 1) * (w3 + px(6))
    st.well(cx, cy, w3, cells_h)
    gfx.text(F.mono_m, fs(10), cx + px(8), cy + px(6), lang.upper(c[1]), C.label)
    gfx.text(F.mono_m, fs(13), cx + px(8), cy + px(6) + st.line_h(F.mono_m, fs(10)) + px(1), gfx.fit(F.mono_m, fs(13), c[2] or "—", w3 - px(14)), C.text)
  end
end

-- ---- the telemetry of the watched car: its speed over the lap, against its best lap ----

function M.trace_chart(x, y, w, h, opts)
  opts = opts or {}
  local cur = data.trace
  local last = data.traces.last
  local best = data.traces.best
  local lz = fs(10)
  -- the legend
  local lx = x
  local function legend(col, text)
    gfx.rect(lx, y + px(6), px(16), px(2), col)
    lx = lx + px(22) + gfx.text(F.mono_m, lz, lx + px(22), y, text, C.label) + px(14)
  end
  legend("#FFFFFF", lang.t("tele.speed", "speed, this lap"))
  if last then legend(C.accent, lang.t("tele.last", "last lap")) end
  if best then legend(C.label, lang.t("tele.best", "best lap")) end
  local gx, gy, gw, gh = x + px(36), y + px(22), w - px(36), h - px(40)
  for k = 0, 4 do gfx.rect(gx, gy + gh * k / 4, gw, 1, C.grid) end
  for k = 1, 2 do gfx.rect(gx + gw * k / 3, gy, 1, gh, C.dim) end
  gfx.text(F.mono_m, lz, gx + gw / 6, gy + gh + px(4), "S1", C.label, "center")
  gfx.text(F.mono_m, lz, gx + gw / 2, gy + gh + px(4), "S2", C.label, "center")
  gfx.text(F.mono_m, lz, gx + gw * 5 / 6, gy + gh + px(4), "S3", C.label, "center")
  -- the scales: the lap's length and the speeds seen
  local dmax, vmax = 1, 1
  for _, tr in ipairs({ cur, last and last.points, best and best.points }) do
    if tr then
      for _, p in ipairs(tr) do
        if p.d > dmax then dmax = p.d end
        if p.v > vmax then vmax = p.v end
      end
    end
  end
  vmax = math.ceil(vmax * 3.6 / 50) * 50 / 3.6
  gfx.text(F.mono_m, lz, x, gy - px(4), string.format("%d", math.floor(vmax * 3.6 + 0.5)), C.label)
  gfx.text(F.mono_m, lz, x, gy + gh - px(10), "0", C.label)
  local function plot(tr, col, width)
    if not tr or #tr < 2 then return end
    local step = math.max(1, math.floor(#tr / 400))
    local px0, py0
    for i = 1, #tr, step do
      local p = tr[i]
      local X = gx + gw * math.max(0, p.d) / dmax
      local Y = gy + gh * (1 - p.v / vmax)
      if px0 and X >= px0 then gfx.line(px0, py0, X, Y, width, col) end
      px0, py0 = X, Y
    end
  end
  if best then plot(best.points, C.label, 1) end
  if last then plot(last.points, C.accent, math.max(1, px(1.5))) end
  plot(cur, "#FFFFFF", math.max(1, px(1.8)))
  if (not cur or #cur < 2) and not last then
    gfx.text(F.body, fs(13), gx + px(12), gy + gh / 2 - px(8), lang.t("tele.waiting", "The watched car's speed is recorded as it laps."), C.muted)
  end
end

-- The same lap (game.trace gives each of its laps as a table of its own: the last lap may be the best).
local function same_lap(a, b)
  return a and b and a.lap == b.lap and a.time == b.time and #(a.samples or {}) == #(b.samples or {})
end

-- A lap's samples with their distance never going back (a car almost stopped may give a sample a little behind the
-- one before: the search below needs them in order), kept for the lap shown.
local mono_cache = { key = nil, samples = nil }
local function monotonic(lap)
  local key = tostring(lap.lap) .. "|" .. tostring(lap.time) .. "|" .. #lap.samples
  if mono_cache.key ~= key then
    local out, dmax = {}, -math.huge
    for _, p in ipairs(lap.samples) do
      if p.d > dmax then
        dmax = p.d
        out[#out + 1] = p
      end
    end
    mono_cache.key, mono_cache.samples = key, out
  end
  return mono_cache.samples
end

-- The time at a distance of a recorded lap (its samples' t, between the two samples around d).
local function time_at(samples, d)
  local lo, hi = 1, #samples
  if hi < 2 or d <= samples[1].d then return samples[1] and samples[1].t or 0 end
  if d >= samples[hi].d then return samples[hi].t end
  while hi - lo > 1 do
    local mid = math.floor((lo + hi) / 2)
    if samples[mid].d < d then lo = mid else hi = mid end
  end
  local a, b = samples[lo], samples[hi]
  local f = (b.d > a.d) and (d - a.d) / (b.d - a.d) or 0
  return a.t + (b.t - a.t) * f
end

-- The player's laps recorded while driving (game.trace): the lap against the best, the speed, the throttle and the
-- brake under it, the gap gained or lost along the lap (the mockup's chart).
function M.player_chart(tr, x, y, w, h)
  local lap = (tr.current and tr.current.samples and #tr.current.samples > 20) and tr.current or tr.last
  local best = tr.best
  if not lap or not lap.samples or #lap.samples < 2 then return false end
  if same_lap(best, lap) then best = lap end
  local lz = fs(10)
  local lx = x
  local function legend(col, text)
    gfx.rect(lx, y + px(6), px(16), px(2), col)
    lx = lx + px(22) + gfx.text(F.mono_m, lz, lx + px(22), y, text, C.label) + px(14)
  end
  legend("#FFFFFF", lang.t("tele.speed2", "speed"))
  if best and best ~= lap then legend(C.label, lang.t("tele.best", "best lap")) end
  legend(C.good, lang.t("tele.throttle", "throttle"))
  legend(C.bad, lang.t("tele.brake", "brake"))
  if best and best ~= lap then legend(C.accent, lang.t("tele.gap", "gap")) end
  local gx, gw = x + px(40), w - px(40)
  local top = y + px(22)
  local total_h = h - px(40)
  local sh = total_h * 0.55
  local ph = total_h * 0.12
  local gy_t, gy_b, gy_d = top + sh + px(8), top + sh + ph + px(14), top + sh + 2 * ph + px(20)
  local dh = top + total_h - gy_d
  local dmax, vmax = 1, 1
  for _, tr2 in ipairs({ lap, best }) do
    if tr2 and tr2.samples then
      for _, p in ipairs(tr2.samples) do
        if p.d > dmax then dmax = p.d end
        if p.speed > vmax then vmax = p.speed end
      end
    end
  end
  vmax = math.ceil(vmax * 3.6 / 50) * 50 / 3.6
  for k = 0, 4 do gfx.rect(gx, top + sh * k / 4, gw, 1, C.grid) end
  for k = 1, 2 do gfx.rect(gx + gw * k / 3, top, 1, total_h, C.dim) end
  gfx.text(F.mono_m, lz, x, top - px(4), string.format("%d", math.floor(vmax * 3.6 + 0.5)), C.label)
  gfx.text(F.mono_m, lz, x, gy_t, lang.upper(lang.t("tele.thr_short", "Thr")), C.label)
  gfx.text(F.mono_m, lz, x, gy_b, lang.upper(lang.t("tele.brk_short", "Brk")), C.label)
  if dh > px(16) then gfx.text(F.mono_m, lz, x, gy_d, lang.upper(lang.t("tele.gap", "gap")), C.label) end
  local function plot(samples, field, col, width, y0, hh, maxv)
    local step = math.max(1, math.floor(#samples / 420))
    local lx0, ly0
    for i = 1, #samples, step do
      local p = samples[i]
      local X = gx + gw * math.max(0, p.d) / dmax
      local v = p[field] or 0
      local Y = y0 + hh * (1 - math.max(0, math.min(1, v / maxv)))
      if lx0 and X >= lx0 then gfx.line(lx0, ly0, X, Y, width, col) end
      lx0, ly0 = X, Y
    end
  end
  if best and best ~= lap then plot(best.samples, "speed", C.label, 1, top, sh, vmax) end
  plot(lap.samples, "speed", "#FFFFFF", math.max(1, px(1.8)), top, sh, vmax)
  plot(lap.samples, "throttle", C.good, math.max(1, px(1.4)), gy_t, ph, 1)
  plot(lap.samples, "brake", C.bad, math.max(1, px(1.4)), gy_b, ph, 1)
  -- the gap to the best lap along the lap: the time at each distance, this lap's minus the best's
  if best and best ~= lap and best.samples and #best.samples > 2 and dh > px(16) then
    local ds, dmaxv = {}, 0.05
    for i = 1, #lap.samples, math.max(1, math.floor(#lap.samples / 300)) do
      local p = lap.samples[i]
      local g = p.t - time_at(monotonic(best), p.d)
      ds[#ds + 1] = { d = p.d, g = g }
      if math.abs(g) > dmaxv then dmaxv = math.abs(g) end
    end
    local mid = gy_d + dh / 2
    gfx.rect(gx, mid, gw, 1, C.dim)
    local lx0, ly0
    for _, q in ipairs(ds) do
      local X = gx + gw * math.max(0, q.d) / dmax
      local Y = mid + (dh / 2) * (q.g / dmaxv)
      if lx0 and X >= lx0 then gfx.line(lx0, ly0, X, Y, math.max(1, px(1.6)), C.accent) end
      lx0, ly0 = X, Y
    end
    local g = ds[#ds] and ds[#ds].g or 0
    gfx.text(F.mono_m, fs(12), x + w, y, string.format("%+.3f", g), g <= 0 and C.good or C.bad, "right")
  end
  return true
end

local function telemetry_panel(x, y, w, h)
  local tr = game.trace and game.trace() or nil
  local lap = tr and ((tr.current and tr.current.samples and #tr.current.samples > 20) and tr.current or tr.last)
  if lap and lap.samples and #lap.samples > 1 then
    local right = lap == tr.current and lang.t("tele.cur_vs", "This lap against the best")
      or same_lap(lap, tr.best) and lang.t("tele.is_best", "Last lap · your best") or lang.t("tele.last_vs", "Last lap against the best")
    local top = panel(x, y, w, h, lang.t("tele.player", "Telemetry · your laps"), right)
    if M.player_chart(tr, x + px(14), top - px(4), w - px(28), y + h - top - px(6)) then return end
  end
  local name = ""
  for _, r in ipairs(game.standings()) do if r.watched then name = r.name end end
  local top = panel(x, y, w, h, lang.t("tele.title", "Telemetry · the watched car"), name)
  M.trace_chart(x + px(14), top - px(4), w - px(28), y + h - top - px(6))
end

-- ---- the chat (the multiplayer's, when it is there) ----

local function chat(page, x, y, w, h)
  local list = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
  local input = by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  local auto = by_kind(page, "APP_TOGGLEAUTOSCROLLCHATBOX")
  local top = panel(x, y, w, h, lang.t("monitor.messages", "Messages"))
  local bx = x + w - px(14)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and c.y >= 318 and c.y <= 330 and c.x < 260 and kit.label_of(c) ~= "" then
      -- the chat's own tabs (CHAT, LOBBY CHAT)
      local l = kit.label_of(c)
      local bw = gfx.measure(F.medium, fs(12), l) + px(18)
      bx = bx - bw
      kit.button(c, bx, y + px(8), bw, px(22), { size = 12 })
      bx = bx - px(6)
    end
  end
  if auto then
    local l = kit.label_of(auto)
    local aw = gfx.measure(F.medium, fs(12), l) + px(18)
    bx = bx - aw
    kit.button(auto, bx, y + px(8), aw, px(22), { size = 12 })
  end
  local ih = input and px(30) or 0
  if list then kit.list(list, x + px(14), top, w - px(28), y + h - top - ih - px(20), { size = 12 }) end
  if input then kit.textbox(input, x + px(14), y + h - ih - px(12), w - px(28), ih, { hint = lang.t("monitor.type", "Type a message") }) end
  local msg = ui.message()
  if (not list) and msg ~= "" then gfx.text(F.body, fs(13), x + px(14), top, gfx.fit(F.body, fs(13), msg, w - px(28)), C.warn) end
end

-- ---- the session's buttons and Drive ----

local function session_buttons(page, x, y, w, h, drive_w)
  local bx = x
  for _, kind in ipairs({ "APP_BUTTON_FINISHSESSION", "APP_BUTTON_NEXTSESSION", "APP_BUTTON_MULTIPLAYER_ADDAI", "APP_BUTTON_MULTIPLAYER_KICK",
                          "APP_BUTTON_MULTIPLAYER_RESTART_EVENT", "APP_BUTTON_POSTRACENAVIGATION" }) do
    local c = by_kind(page, kind)
    if c and kind ~= "APP_BUTTON_POSTRACENAVIGATION" then
      local label = kit.label_of(c)
      local bw = math.min(px(220), gfx.measure(F.medium, fs(14), label) + px(36))
      if bx + bw < x + w - drive_w - px(12) then
        kit.button(c, bx, y, bw, h, { size = 14 })
        bx = bx + bw + px(10)
      end
    end
  end
  -- the page's other buttons (votes, a link to a page of the session) that no part drew: after them
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and c.state ~= "disabled" and not kit.drawn[c.id] and c.kind ~= "APP_BUTTON_POSTRACENAVIGATION"
       and c.kind ~= "APP_BUTTON_TOREALTIME" and not (c.y >= 28 and c.y <= 40) then
      local label = generic.button_label(c)
      if label ~= "" and not generic.invisible(c) then
        local bw = math.min(px(200), gfx.measure(F.medium, fs(13), label) + px(30))
        if bx + bw < x + w - drive_w - px(12) then
          kit.button(c, bx, y, bw, h, { size = 13, label = label })
          bx = bx + bw + px(10)
        end
      end
    end
  end
  local accept = by_kind(page, "APP_BUTTON_POSTRACENAVIGATION")
  local drive = by_kind(page, "APP_BUTTON_TOREALTIME")
  if accept then
    kit.button(accept, x + w - drive_w, y, drive_w, h, { primary = true, label = kit.label_of(accept), key = lang.upper(lang.t("key.enter", "Enter")) })
    if drive then kit.button(drive, x + w - drive_w * 2 - px(12), y, drive_w, h, { label = lang.t("drive", "Drive"), size = 16, font = F.bold }) end
  elseif drive then
    kit.button(drive, x + w - drive_w, y, drive_w, h, { primary = true, label = lang.t("drive", "Drive"), key = lang.upper(lang.t("key.enter", "Enter")) })
  end
end

-- ---- the pages ----

local function draw_monitor(page, body)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local cls = scr.class
  local bh = px(56)
  local g = px(16)
  if cls == "stacked" then
    local vh = math.floor(w0 * 9 / 16)
    live(page, x0, y0, w0, vh)
    local sy = y0 + vh + g
    local sh = (y0 + h0 - bh - g) - sy
    local stand_h = math.floor(sh * 0.62)
    standings(page, x0, sy, w0, stand_h, "narrow")
    local ty = sy + stand_h + g
    local th = y0 + h0 - bh - g - ty
    if by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT") then
      -- portrait: the chat (its widgets are the page's) where the telemetry would be
      chat(page, x0, ty, w0, math.max(px(120), th))
    elseif th > px(120) then
      telemetry_panel(x0, ty, w0, th)
    end
    session_buttons(page, x0, y0 + h0 - bh, w0, bh, math.min(px(320), w0 * 0.45))
    return
  end
  if cls == "compact" then
    local lw = math.floor(w0 * 0.54)
    local rx, rw = x0 + lw + g, w0 - lw - g
    local ch = px(180)
    standings(page, x0, y0, lw, h0 - ch - g - bh - g, "narrow")
    chat(page, x0, y0 + h0 - ch - bh - g, lw, ch)
    local vh = math.floor(rw * 9 / 16)
    live(page, rx, y0, rw, vh)
    local cy = y0 + vh + g
    circuit(page, rx, cy, rw, y0 + h0 - bh - g - cy)
    session_buttons(page, x0, y0 + h0 - bh, w0, bh, math.min(px(300), rw))
    return
  end
  -- standard and wider: the design (standings 600 | view 600, circuit 320 | telemetry | buttons)
  local lw = px(600)
  local rx, rw = x0 + lw + px(20), w0 - lw - px(20)
  local chat_h = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT") and math.min(px(200), h0 * 0.28) or 0
  standings(page, x0, y0, lw, h0 - (chat_h > 0 and chat_h + g or 0), cls == "standard" and "normal" or "wide")
  if chat_h > 0 then chat(page, x0, y0 + h0 - chat_h, lw, chat_h) end
  local cw = math.max(px(300), rw * 0.34)
  local vw = rw - cw - g
  local vh = math.min(math.floor(vw * 9 / 16), math.floor((h0 - bh - g) * 0.52))
  live(page, rx, y0, vw, vh)
  circuit(page, rx + vw + g, y0, cw, vh)
  local ty = y0 + vh + g
  telemetry_panel(rx, ty, rw, y0 + h0 - bh - g - ty)
  session_buttons(page, rx, y0 + h0 - bh, rw, bh, px(320))
end

-- The conditions (MONITOR MAXIMIZED): the circuit's map large, the weather now and forecast, the temperatures, the setup,
-- the live view and the chat.
local function draw_conditions(page, body)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g, bh = px(16), px(56)
  local stacked = scr.class == "stacked"
  local lw = stacked and w0 or math.floor(w0 * 0.52)
  local lh = stacked and math.floor((h0 - bh - g) * 0.55) or h0 - bh - g
  local top = panel(x0, y0, lw, lh, lang.t("monitor.conditions", "Conditions"))
  -- the map: the page's own picture of the track (a file of the game)
  local map = by_kind(page, "APP_PICTURE_TRACKDEPENDENT")
  local mw = math.floor(lw * 0.5)
  if map and map.images then
    for _, im in ipairs(map.images) do
      if im.file then
        -- the page's own rectangle's shape for its picture (as the game draws it)
        local aw, ah = mw - px(16), lh - (top - y0) - px(16)
        local k = math.min(aw / math.max(1, im.w), ah / math.max(1, im.h))
        gfx.game_image(im.name, x0 + px(16) + (aw - im.w * k) / 2, top, im.w * k, im.h * k)
      end
    end
  end
  -- the weather's lines: the page's headers and values, side by side
  local wx = x0 + mw + px(8)
  local ww = lw - mw - px(24)
  local wy = top
  local values = {}
  for _, c in ipairs(page.controls) do
    if c.type == "text" and not c.layer and c.y >= 100 and c.y <= 200 then values[#values + 1] = c end
  end
  table.sort(values, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  -- pair each header (left of x 540) with the value on its line
  local lines = {}
  for _, c in ipairs(values) do
    local key = math.floor((c.y + 6) / 25)
    lines[key] = lines[key] or {}
    if c.x < 535 then lines[key].head = kit.label_of(c) else lines[key].value = kit.label_of(c) end
  end
  local keys = {}
  for k in pairs(lines) do keys[#keys + 1] = k end
  table.sort(keys)
  for _, k in ipairs(keys) do
    local l = lines[k]
    if wy + px(60) > y0 + lh then break end
    st.well(wx, wy, ww, px(52))
    gfx.text(F.mono_m, fs(10), wx + px(10), wy + px(7), gfx.fit(F.mono_m, fs(10), lang.upper((l.head or ""):gsub("%s*:%s*$", "")), ww - px(20)), C.label)
    gfx.text(F.mono_m, fs(16), wx + px(10), wy + px(23), gfx.fit(F.mono_m, fs(16), l.value or "—", ww - px(20)), C.text)
    wy = wy + px(60)
  end
  local setup = kit.label_of(by_kind(page, "APP_TEXTVALUE_CURRENTVEHICLESETUP"))
  if setup ~= "" and wy + px(24) < y0 + lh then
    gfx.text(F.mono_m, fs(11), wx, wy + px(4), gfx.fit(F.mono_m, fs(11), setup, ww), C.muted)
    wy = wy + px(28)
  end
  local restart = by_kind(page, "APP_BUTTON_MULTIPLAYER_RESTART_EVENT")
  if restart and wy + px(40) < y0 + lh then kit.button(restart, wx, wy + px(6), ww, px(34), { size = 13 }) end
  -- the live view and the chat
  local rx, ry = stacked and x0 or x0 + lw + g, stacked and y0 + lh + g or y0
  local rw = stacked and w0 or w0 - lw - g
  local rh = (stacked and (y0 + h0 - bh - g - ry) or (h0 - bh - g))
  local vh = math.min(math.floor(rw * 9 / 16), math.floor(rh * 0.58))
  live(page, rx, ry, rw, vh)
  if by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT") then chat(page, rx, ry + vh + g, rw, rh - vh - g) end
  session_buttons(page, x0, y0 + h0 - bh, w0, bh, px(320))
end

-- The results (POST RACE MONITOR): the classification, the live view, ACCEPT.
local function draw_results(page, body)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g, bh = px(16), px(56)
  local title = kit.label_of((function()
    for _, c in ipairs(page.controls) do
      if c.type == "text" and not c.layer and c.font and c.font:find("^r_font_header") then return c end
    end
  end)())
  local stacked = scr.class == "stacked"
  local lw = stacked and w0 or math.floor(w0 * 0.6)
  local lh = stacked and math.floor((h0 - bh - g) * 0.6) or h0 - bh - g
  st.caption(x0, y0 - px(2), title ~= "" and title or lang.t("monitor.results", "Results"), C.accent, 12)
  standings(page, x0, y0 + px(18), lw, lh - px(18), "wide")
  local rx, ry = stacked and x0 or x0 + lw + g, stacked and y0 + lh + g or y0
  local rw, rh = stacked and w0 or w0 - lw - g, stacked and (y0 + h0 - bh - g - ry) or (h0 - bh - g)
  local vh = math.min(math.floor(rw * 9 / 16), math.floor(rh * 0.55))
  live(page, rx, ry, rw, vh)
  if by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT") then chat(page, rx, ry + vh + g, rw, rh - vh - g) end
  session_buttons(page, x0, y0 + h0 - bh, w0, bh, px(320))
end

-- The view alone (CHAT_EXPANDED): the game's view over the body; a press anywhere goes back (the game's button).
local function draw_expanded(page, body)
  local bh = px(56)
  local h = body.h - bh - px(16)
  local w = math.min(body.w, h * 16 / 9)
  local x = body.x + (body.w - w) / 2
  st.rbox(x - 1, body.y - 1, w + 2, h + 2, px(6), C.panel_line, "#0B0C0E")
  gfx.view(x, body.y, w, h)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and kit.label_of(c) == "" then
      kit.hit({ key = kit.key_of(c), x = x, y = body.y, w = w, h = h, id = c.id, nav = false, act = function() kit.press(c) end })
    end
  end
  session_buttons(page, body.x, body.y + body.h - bh, body.w, bh, px(320))
end

-- The station's telemetry (TELEMETRY, which the game shows empty): the player's laps (each lap, its sectors, its gap to
-- the best) and the watched car's speed over the lap, with the page's own buttons as the station's links.
local function draw_telemetry(page, body)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g, bh = px(16), px(56)
  local stacked = scr.class == "stacked" or scr.class == "compact"
  local lw = stacked and w0 or math.floor(w0 * 0.42)
  local lh = stacked and math.floor((h0 - bh - g) * 0.45) or h0 - bh - g
  -- the player's laps: those the session's results keep (game.laps), else those the theme saw end
  local laps = data.laps
  if game.laps then
    for _, r in ipairs(game.standings()) do
      if r.player then
        local gl = game.laps(r.pos)
        if gl and #gl > 0 then
          laps = {}
          for _, l in ipairs(gl) do
            if l.time and l.time > 0 then laps[#laps + 1] = { lap = l.lap, time = l.time, s1 = l.s1, s2 = l.s2, s3 = l.s3, pit = l.pit, fuel = l.fuel } end
          end
        end
      end
    end
  end
  local top = panel(x0, y0, lw, lh, lang.t("tele.laps", "Laps"), string.format("%d", #laps))
  local cols = { { "#", 40 }, { lang.t("col.time", "Time"), 110 }, { "S1", 80 }, { "S2", 80 }, { "S3", 80 }, { lang.t("col.delta", "Δ best"), 90 } }
  local cx = x0 + px(14)
  for _, c in ipairs(cols) do
    c.x = cx
    gfx.text(F.mono_m, fs(10), cx, top, lang.upper(c[1]), C.label)
    cx = cx + px(c[2])
  end
  local best = nil
  for _, l in ipairs(laps) do if l.time > 0 and (not best or l.time < best) then best = l.time end end
  local ry = top + px(20)
  local rh = px(30)
  local n = math.floor((y0 + lh - ry - px(8)) / rh)
  local first = math.max(1, #laps - n + 1)
  for i = first, #laps do
    local l = laps[i]
    if l.pb == nil then
      l.pb = true
      for j = 1, i - 1 do if laps[j].time <= l.time then l.pb = false end end
    end
    local fz = fs(13)
    local ty = ry + (rh - st.line_h(F.mono_m, fz)) / 2
    gfx.text(F.mono_m, fz, cols[1].x, ty, tostring(l.lap), C.muted)
    gfx.text(F.mono_m, fz, cols[2].x, ty, game.laptime(l.time), l.time == best and C.best or (l.pb and C.good or C.text))
    for k, v in ipairs({ l.s1, l.s2, l.s3 }) do
      gfx.text(F.mono_m, fz, cols[2 + k].x, ty, v and v > 0 and string.format("%.3f", v) or "—", C.text2)
    end
    local d = best and l.time - best or 0
    gfx.text(F.mono_m, fz, cols[6].x, ty, d > 0 and string.format("+%.3f", d) or "—", d > 0 and C.warn or C.best)
    gfx.rect(x0 + px(14), ry + rh - 1, lw - px(28), 1, C.row_line)
    ry = ry + rh
  end
  if #laps == 0 then
    gfx.text(F.body, fs(13), x0 + px(14), ry, gfx.fit(F.body, fs(13), lang.t("tele.no_laps", "Your laps of this session show here."), lw - px(28)), C.muted)
  end
  local rx, ryy = stacked and x0 or x0 + lw + g, stacked and y0 + lh + g or y0
  local rw, rh2 = stacked and w0 or w0 - lw - g, stacked and (y0 + h0 - bh - g - ryy) or (h0 - bh - g)
  telemetry_panel(rx, ryy, rw, rh2)
  -- the page's buttons (MONITOR, ADVANCED, CONTROLS, TRACK), as links at the foot
  local bx = x0
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and kit.label_of(c) ~= "" then
      local l = kit.label_of(c)
      local bw = math.min(px(200), gfx.measure(F.medium, fs(14), l) + px(36))
      if bx + bw < x0 + w0 - px(340) then
        kit.button(c, bx, y0 + h0 - bh, bw, bh, { size = 14 })
        bx = bx + bw + px(10)
      end
    end
  end
  session_buttons(page, bx, y0 + h0 - bh, x0 + w0 - bx, bh, px(320))
end

-- The track map (TRACK MAP): the circuit's map, the cars by sector, the page's button.
local function draw_trackmap(page, body)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g, bh = px(16), px(56)
  local status = ""
  for _, c in ipairs(page.controls) do
    if c.type == "text" and not c.layer then status = kit.label_of(c) end
  end
  local lw = scr.class == "stacked" and w0 or math.floor(w0 * 0.62)
  circuit(page, x0, y0, lw, h0 - bh - g)
  if scr.class ~= "stacked" then standings(page, x0 + lw + g, y0, w0 - lw - g, h0 - bh - g, "narrow") end
  local bx = x0
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and kit.label_of(c) ~= "" then
      local l = kit.label_of(c)
      local bw = math.min(px(240), gfx.measure(F.medium, fs(14), l) + px(36))
      kit.button(c, bx, y0 + h0 - bh, bw, bh, { size = 14 })
      bx = bx + bw + px(10)
    end
  end
  if status ~= "" then st.caption(bx + px(10), y0 + h0 - bh / 2 - px(6), status, C.label) end
  session_buttons(page, x0, y0 + h0 - bh, w0, bh, px(320))
end

local DRAW = {
  ["MONITORPAGE"] = draw_monitor, ["MONITORPAGEIRC"] = draw_monitor, ["POST RACE MONITOR"] = draw_results,
  ["MONITOR MAXIMIZED"] = draw_conditions, ["MONITOR MAXIMIZED IRC"] = draw_conditions, ["CHAT_EXPANDED"] = draw_expanded,
  ["TELEMETRY"] = draw_telemetry, ["TRACK MAP"] = draw_trackmap,
  ["MPCLIENTGRID"] = draw_monitor, ["MPCLIENTGRIDIRC"] = draw_monitor, ["MPHOSTGRID"] = draw_monitor, ["MPHOSTGRIDIRC"] = draw_monitor,
  ["MP CLIENT GRID MONITOR"] = draw_conditions, ["MP CLIENT GRID MONITOR IRC"] = draw_conditions,
  ["MP HOST GRID MONITOR"] = draw_conditions, ["MP HOST GRID MONITOR IRC"] = draw_conditions,
  ["MP_CLIENT_CHAT_EXPANDED"] = draw_expanded, ["MP_HOST_CHAT_EXPANDED"] = draw_expanded,
}

function M.draw(page, body, under)
  DRAW[page.name](page, body)
end

function M.input(ev, page)
  if ev.type == "pad" and ev.button == "triangle" then
    local cams = game.cameras()
    if #cams > 0 then
      local n = (cams.current or 0) % #cams + 1
      for _ = 1, #cams do
        if cams[n].ok then break end
        n = n % #cams + 1
      end
      game.camera(n)
      return true
    end
  end
  if ev.type == "key" and ev.key == "enter" then
    local c = by_kind(page, "APP_BUTTON_POSTRACENAVIGATION") or by_kind(page, "APP_BUTTON_TOREALTIME")
    if c and c.state ~= "disabled" and not kit.has_focus() then
      -- Enter is the station's primary button unless an area has the focus (kit presses that one)
      kit.press(c)
      return true
    end
  end
  return false
end

return M
