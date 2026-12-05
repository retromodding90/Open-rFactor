-- Telemetry's data: what the theme keeps of the sessions for its data views (the laps of each car, their sectors, the
-- watched car's speed along the lap, the sessions of the run), read only from the interface (game.standings, game.hud,
-- game.session) on the frames the theme draws (the menus and the monitor: while the player drives, the theme does not
-- run). When the interface offers its own records (game.laps, game.trace), they are used instead. Nothing here acts on
-- the game.
local data = {}

local cars = {}       -- key (name) -> {name, team, class, player, laps = {{lap, time, s1, s2, s3}}, cur = {s1, s2}, seen_laps}
local order = {}      -- the keys in the standings' order of the last read
local session_key = nil
local best = nil      -- the session's best lap {time, name, s1, s2, s3}
local best_sec = {}   -- the session's best sectors [1..3] (time)
local trace = { cur = {}, last = nil, best = nil, lap = -1, who = nil } -- the watched car's speed along the lap
local vmax = 0
data.sessions = {}    -- the run's sessions, newest last: {track, name, laps = {times}, best, avg, vmax, player}

local BUCKET = 10     -- metres of the lap per sample of the trace

-- The sessions kept from one run to the next (sys.save, the theme's own store): a line each,
-- "track<TAB>session<TAB>best<TAB>average<TAB>top speed<TAB>lap,lap,...", the newest last.
local function save_sessions()
  if not sys.save then return end
  local lines = {}
  for _, ses in ipairs(data.sessions) do
    local laps = {}
    for _, t in ipairs(ses.laps or {}) do laps[#laps + 1] = string.format("%.3f", t) end
    lines[#lines + 1] = table.concat({ (ses.track or ""):gsub("[\t\n]", " "), (ses.name or ""):gsub("[\t\n]", " "),
      string.format("%.3f", ses.best or 0), string.format("%.3f", ses.avg or 0), string.format("%.2f", ses.vmax or 0),
      table.concat(laps, ",") }, "\t")
  end
  sys.save("sessions", table.concat(lines, "\n"))
end

function data.load_sessions()
  if not sys.load then return end
  local txt = sys.load("sessions")
  if not txt or txt == "" then return end
  for line in (txt .. "\n"):gmatch("(.-)\n") do
    local f = {}
    for part in (line .. "\t"):gmatch("(.-)\t") do f[#f + 1] = part end
    if #f >= 6 then
      local laps = {}
      for t in f[6]:gmatch("[^,]+") do laps[#laps + 1] = tonumber(t) end
      local num = function(v) local n = tonumber(v) return (n and n > 0) and n or nil end
      data.sessions[#data.sessions + 1] = { track = f[1], name = f[2], best = num(f[3]), avg = num(f[4]), vmax = num(f[5]), laps = laps }
    end
  end
  while #data.sessions > 8 do table.remove(data.sessions, 1) end
end

local function finish_session()
  if not session_key then return end
  local me
  for _, k in ipairs(order) do
    if cars[k] and cars[k].player then me = cars[k] end
  end
  local laps = {}
  if me then
    for _, l in ipairs(me.laps) do laps[#laps + 1] = l.time end
  end
  local b, sum = nil, 0
  for _, t in ipairs(laps) do
    sum = sum + t
    if not b or t < b then b = t end
  end
  if me and (#laps > 0 or (me.best or 0) > 0) then
    data.sessions[#data.sessions + 1] = {
      track = session_key.track, name = session_key.name, laps = laps,
      best = b or me.best, avg = #laps > 0 and sum / #laps or nil, vmax = vmax > 0 and vmax or nil,
      trace = trace.best or trace.last,
    }
    while #data.sessions > 8 do table.remove(data.sessions, 1) end
    save_sessions()
  end
end

local function reset()
  cars, order, best, best_sec = {}, {}, nil, {}
  trace = { cur = {}, last = nil, best = nil, lap = -1, who = nil }
  vmax = 0
end

local function add_lap(c, lap)
  -- a sector of 0 is one the game did not time (the first lap from the grid): none
  if lap.s1 and lap.s1 <= 0 then lap.s1 = nil end
  if lap.s2 and lap.s2 <= 0 then lap.s2 = nil end
  if lap.s3 and lap.s3 <= 0 then lap.s3 = nil end
  if not lap.time or lap.time <= 0 then return end
  c.laps[#c.laps + 1] = lap
  if #c.laps > 200 then table.remove(c.laps, 1) end
  if not best or lap.time < best.time then
    best = { time = lap.time, name = c.name, s1 = lap.s1, s2 = lap.s2, s3 = lap.s3 }
  end
  for i, s in ipairs({ lap.s1, lap.s2, lap.s3 }) do
    if s and s > 0 and (not best_sec[i] or s < best_sec[i]) then best_sec[i] = s end
  end
end

-- One frame: the standings read, each car's laps kept as they are completed.
function data.update()
  local s = game.session()
  if not s or not s.active then
    if session_key then finish_session() session_key = nil reset() end
    return
  end
  local tr = game.track()
  local key = (tr and tr.name or "") .. "|" .. (s.key or "")
  if not session_key or session_key.id ~= key then
    finish_session()
    reset()
    session_key = { id = key, track = tr and tr.name or "", name = s.name or "" }
  end
  local st = game.standings()
  order = {}
  for _, r in ipairs(st) do
    local k = r.name .. "#" .. tostring(r.ai)
    order[#order + 1] = k
    local c = cars[k]
    if not c then
      c = { name = r.name, laps = {}, cur = {}, seen_laps = r.laps }
      cars[k] = c
    end
    c.team, c.class, c.player, c.pos, c.row = r.team, r.class, r.player, r.pos, r
    c.best = r.best
    if r.s1 and r.s1 > 0 then c.cur.s1 = r.s1 end
    if r.s2 and r.s2 > 0 then c.cur.s2 = r.s2 end
    if r.laps > (c.seen_laps or 0) then
      local done = r.laps - (c.seen_laps or 0)
      -- one lap completed since the last read: its time and sectors; more (the theme did not run meanwhile): only
      -- the last one is known
      if r.last and r.last > 0 and done >= 1 then
        local s1, s2 = c.cur.s1, c.cur.s2
        local s3 = (s1 and s2) and (r.last - s1 - s2) or nil
        if s3 and s3 <= 0 then s3 = nil end
        add_lap(c, { lap = r.laps, time = r.last, s1 = s1, s2 = s2, s3 = s3, gap = done > 1 })
      end
      c.seen_laps = r.laps
      c.cur = {}
    end
  end
  -- the interface's own laps, when it has them (game.laps: an addition asked of the interface)
  if game.laps and (sys.frame() % 30 == 0 or not data.laps_read) then
    data.laps_read = true
    for i, k in ipairs(order) do
      local ok, laps = pcall(game.laps, i)
      if ok and type(laps) == "table" and #laps > 0 then
        local c = cars[k]
        c.laps = {}
        for _, l in ipairs(laps) do
          add_lap(c, { lap = l.lap, time = l.time, s1 = l.s1, s2 = l.s2, s3 = l.s3, pit = l.pit })
        end
      end
    end
  end
  -- the watched car's speed along the lap (game.hud: speed, lap_dist)
  local h = game.hud()
  if h then
    local who = h.watched
    if who ~= trace.who then trace.cur, trace.lap, trace.who = {}, -1, who end
    if h.laps ~= trace.lap then
      if trace.lap >= 0 and #trace.cur > 0 then
        local n = 0
        for _ in pairs(trace.cur) do n = n + 1 end
        trace.last = { lap = trace.lap, time = h.last_lap, samples = trace.cur, n = n }
        if h.last_lap and h.last_lap > 0 and (not trace.best or h.last_lap < trace.best.time) and n > 10 then
          trace.best = trace.last
        end
      end
      trace.cur, trace.lap = {}, h.laps
    end
    if h.lap_dist and h.lap_dist >= 0 and h.speed then
      local b = math.floor(h.lap_dist / BUCKET)
      trace.cur[b] = { d = b * BUCKET, speed = h.speed, rpm = h.rpm, gear = h.gear, throttle = h.throttle, brake = h.brake }
      if h.speed > vmax and (who == -1 or who == nil) then vmax = h.speed end
    end
  end
end

-- The cars in the standings' order: {name, team, class, player, pos, row (the standings' row), laps, best}.
function data.cars()
  local out = {}
  for _, k in ipairs(order) do out[#out + 1] = cars[k] end
  return out
end

function data.best() return best end
function data.best_sectors() return best_sec end

-- The trace of the watched car: its current lap, its last and its best ({samples = {[bucket] = {d, speed...}}}); the
-- interface's own recorder (game.trace) when it has one.
function data.trace()
  if game.trace then
    local ok, t = pcall(game.trace)
    if ok and type(t) == "table" then
      local n = 0
      for _, k in ipairs({ "current", "last", "best" }) do
        if t[k] and t[k].samples then n = n + #t[k].samples end
      end
      if n > 0 then return { cur = t.current, last = t.last, best = t.best, port = true }, true end
    end
  end
  return trace, false
end

-- The player's laps of this session (times), and the car's record.
function data.me()
  for _, k in ipairs(order) do
    local c = cars[k]
    if c and c.player then return c end
  end
end

-- A car's personal best of the laps kept.
function data.pb(c)
  local b
  for _, l in ipairs(c.laps) do
    if not b or l.time < b then b = l.time end
  end
  return b or ((c.best or 0) > 0 and c.best or nil)
end

-- Seconds as "m:ss.mmm" (or "ss.mmm" under a minute with short), "" for none.
function data.time(t, short)
  if not t or t <= 0 then return "–:––.–––" end
  if short and t < 60 then return string.format("%.3f", t) end
  return game.laptime(t)
end

-- A gap: "+0.184" / "−0.184" (the design's minus sign).
function data.delta(d)
  if not d then return "" end
  local sign = d < 0 and "−" or "+"
  return sign .. string.format("%.3f", math.abs(d))
end

-- ---- the setup: the garage's values as the pages show them, and their change ----

local setup_start = {}  -- kind -> the first value seen in this session (or since a setup was loaded)
local setup_now = {}    -- kind -> {caption, value, page, group}
local setup_order = {}  -- kinds in the order first seen
local setup_session = nil

function data.setup_seen(page, c, group)
  local s = game.session()
  local key = (s and s.active) and ((game.track().name or "") .. "|" .. (s.key or "")) or "menus"
  if key ~= setup_session then
    setup_session, setup_start, setup_now, setup_order = key, {}, {}, {}
  end
  local v = c.value or ""
  if v == "" then return end
  local k = c.kind
  if setup_start[k] == nil then
    setup_start[k] = v
    setup_order[#setup_order + 1] = k
  end
  setup_now[k] = { caption = c.caption or "", value = v, page = page, group = group }
end

-- The value a setting had at the start (nil: not seen before), from the interface's game.setup() when it has one.
function data.setup_start(kind)
  return setup_start[kind]
end

-- A new reference: the values now become the start (after loading a setup, or on the player's demand).
function data.setup_rebase()
  for k, v in pairs(setup_now) do setup_start[k] = v.value end
end

-- The settings changed since the start: {{kind, caption, from, to, page, group}}.
function data.setup_changes()
  local out = {}
  for _, k in ipairs(setup_order) do
    local n = setup_now[k]
    if n and setup_start[k] and n.value ~= setup_start[k] then
      out[#out + 1] = { kind = k, caption = n.caption, from = setup_start[k], to = n.value, page = n.page, group = n.group }
    end
  end
  return out
end

-- The settings that differ from the factory's setup (game.setup, every line of the garage, whatever page shows):
-- {group, label, text, steps (the value's steps from the factory's)}; nil without the interface's reader.
function data.factory_changes()
  if not game.setup then return nil end
  local ok, t = pcall(game.setup)
  if not ok or type(t) ~= "table" then return nil end
  local out = {}
  for _, r in ipairs(t) do
    if r.value and r.factory and r.value ~= r.factory then
      out[#out + 1] = { group = r.group, label = r.label, text = r.text, steps = r.value - r.factory }
    end
  end
  return out, #t
end

-- The first number of a text ("3.45 (10.36)" -> 3.45, "6,750" -> 6750, "57.0:43.0" -> 57).
function data.number(text)
  if not text then return nil end
  local t = text:gsub("(%d),(%d%d%d)", "%1%2")
  local n = t:match("[-+]?%d+%.?%d*")
  return n and tonumber(n) or nil
end

-- A change between two values of a setting, as the theme writes it: "+0.50", "−2", or "" when not numbers.
function data.setup_delta(from, to)
  local a, b = data.number(from), data.number(to)
  if not a or not b then return nil end
  local d = b - a
  if math.abs(d) < 1e-9 then return nil end
  local dec = 0
  local frac = (to or ""):match("%d%.(%d+)")
  if frac then dec = #frac end
  local sign = d < 0 and "−" or "+"
  return sign .. string.format("%." .. dec .. "f", math.abs(d))
end

return data
