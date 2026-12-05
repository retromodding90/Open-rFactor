-- Engineer's data: what the station records itself from the interface while the menus and the monitor show (nothing
-- of it reaches the game): the laps of the session (each car's last lap and sectors as the standings give them), the
-- watched car's speed over the lap (game.hud(): its speed and its distance along the lap), and the setup's reference
-- (each garage value as it was when the garage was first opened for that car and track), to show what changed.
local data = {}
local st

local session_key = nil
data.laps = {}        -- the player's laps: {lap, time, s1, s2, s3, best (a personal best then)}
data.car_laps = {}    -- by driver's name: {last, best, count}
data.trace = {}       -- the watched car's lap being recorded: {d (m), v (m/s), gear, rpm}
data.traces = {}      -- the watched car's last whole lap and its best one: {last = {...}, best = {...}, name}
data.ref = {}         -- the setup's reference: [car .. "|" .. track][widget kind] = text
data.ref_key = nil

function data.init(style, kit)
  st = style
end

function data.screen(kind, page)
end

-- The session's identity: a new one forgets its laps.
local function current_session()
  local s = game.session()
  if not s or not s.active then return nil end
  local t = game.track()
  return (t and t.name or "") .. "|" .. (s.key or "")
end

local last_player_lap = nil
local trace_lap = nil
local trace_watch = nil

function data.frame(dt)
  key_cache = nil
  local key = current_session()
  if key ~= session_key then
    session_key = key
    data.laps = {}
    data.car_laps = {}
    data.trace = {}
    data.traces = {}
    last_player_lap = nil
    trace_lap, trace_watch = nil, nil
  end
  if not key then return end
  -- the laps: the player's row of the standings, a new last lap each time its count grows
  local rows = game.standings()
  for _, r in ipairs(rows) do
    local cl = data.car_laps[r.name]
    if not cl then
      cl = { count = 0 }
      data.car_laps[r.name] = cl
    end
    cl.last, cl.best = r.last, r.best
    if r.player then
      if last_player_lap == nil then
        last_player_lap = r.laps
      elseif r.laps > last_player_lap then
        last_player_lap = r.laps
        if r.last and r.last > 0 then
          local pb = true
          for _, l in ipairs(data.laps) do
            if l.time > 0 and l.time <= r.last then pb = false end
          end
          data.laps[#data.laps + 1] = { lap = r.laps, time = r.last, s1 = r.s1, s2 = r.s2, s3 = r.s3, pb = pb }
        end
      end
    end
  end
  -- the watched car's speed along the lap
  local h = game.hud()
  if h and h.lap_dist and h.speed then
    if trace_watch ~= h.watched or trace_lap ~= h.laps then
      if trace_watch == h.watched and #data.trace > 20 and h.last_lap and h.last_lap > 0 then
        local lap = { points = data.trace, time = h.last_lap }
        data.traces.last = lap
        if not data.traces.best or lap.time < data.traces.best.time then data.traces.best = lap end
      elseif trace_watch ~= h.watched then
        data.traces = {}
      end
      data.trace = {}
      trace_watch, trace_lap = h.watched, h.laps
    end
    local n = #data.trace
    if n == 0 or h.lap_dist > data.trace[n].d + 4 then
      if n < 2000 then data.trace[n + 1] = { d = h.lap_dist, v = h.speed, gear = h.gear, rpm = h.rpm } end
    end
  end
end

-- ---- the track seen from above (game.map), kept: its path read once a track, its cars every few frames ----

local map_track, map_cache, map_frame = nil, nil, -100

function data.track_map()
  if not game.map then return nil end
  local t = game.track()
  local name = t and t.path or ""
  local f = sys.frame()
  if name ~= map_track then
    map_track = name
    map_cache = game.map()
    map_frame = f
  end
  return map_cache
end

-- Draw the map fitted into x, y, w, h: the path (a closed line), the pit lane, the cars (the player in the accent).
function data.draw_map(m, x, y, w, h, opts)
  opts = opts or {}
  local px = st.px
  local k = math.min(w / math.max(0.01, m.w or 1), h / math.max(0.01, m.h or 1))
  local ox = x + (w - (m.w or 1) * k) / 2
  local oy = y + (h - (m.h or 1) * k) / 2
  local function line(pts, width, col, closed)
    local n = #pts
    if n < 2 then return end
    local step = math.max(1, math.floor(n / 360))
    local lx, ly
    for i = 1, n, step do
      local p = pts[i]
      local X, Y = ox + p[1] * k, oy + p[2] * k
      if lx then gfx.line(lx, ly, X, Y, width, col) end
      lx, ly = X, Y
    end
    if closed then gfx.line(lx, ly, ox + pts[1][1] * k, oy + pts[1][2] * k, width, col) end
  end
  line(m.path or {}, math.max(4, px(opts.under or 9)), "#0A0B0C", true)
  line(m.path or {}, math.max(2, px(opts.width or 4)), opts.color or st.color.blue2, true)
  if m.pit then line(m.pit, math.max(1, px(2)), st.color.dim, false) end
  -- where each sector starts: a tick and its number
  for _, sc in ipairs(m.sectors or {}) do
    local X, Y = ox + sc.x * k, oy + sc.y * k
    local r = px(3)
    gfx.rect(X - r, Y - r, 2 * r, 2 * r, st.color.warn)
    gfx.text(st.font.mono_b, st.fs(10), X + px(6), Y - px(14), "S" .. tostring(sc.sector or ""), st.color.warn)
  end
  -- the cars: the standings' places on the map (game.standings' x, y), else the map's own
  local cars = m.cars or {}
  local s = game.session()
  if s and s.active then
    local rows = game.standings()
    if rows[1] and rows[1].x then cars = rows end
  else
    cars = {}
  end
  local mine
  for _, c in ipairs(cars) do
    local X, Y = ox + c.x * k, oy + c.y * k
    if c.player then
      mine = { X, Y }
    else
      local r = px(4)
      st.rrect(X - r, Y - r, 2 * r, 2 * r, r, c.in_pits and st.color.dim or st.color.text)
    end
  end
  if mine then
    local r = px(7)
    st.rrect(mine[1] - r - px(2), mine[2] - r - px(2), 2 * r + px(4), 2 * r + px(4), r + px(2), st.color.on_accent)
    st.rrect(mine[1] - r, mine[2] - r, 2 * r, 2 * r, r, st.color.accent)
  end
end

-- ---- the setup: its reference and its changes ----
-- For the car and track now: each garage value seen, its reference (the first seen, or as marked) and its value now,
-- with its caption (the game's, translated) and its order of first sight.

local key_cache = nil
local function setup_key()
  if not key_cache then
    local car = game.car()
    local t = game.track()
    key_cache = (car and car.name or "") .. "|" .. (t and t.name or "")
  end
  return key_cache
end

-- The references marked, kept from one run to the next in the theme's store (sys.save, when the port has it): a key
-- "ref" and a hash of the car and track's names, its text a second hash of the names on its first line (the names
-- themselves may not be UTF-8) then a line "kind<TAB>value" each; the index "refs" the keys from the last marked, 16 at
-- most (the store holds 64 KiB).
local REFS_MAX = 16

local function hash(k, seed, mul)
  local h = seed
  for i = 1, #k do h = (h * mul + k:byte(i)) % 4294967296 end
  return string.format("%08x", h)
end

local function store_key(k)
  return "ref" .. hash(k, 5381, 33)
end

local function stored_ref(k)
  if not sys.load then return nil end
  local text = sys.load(store_key(k))
  if not text then return nil end
  local first, rest = text:match("^([^\n]*)\n?(.*)$")
  if first ~= hash(k, 2166136261, 16777619) then return nil end
  local ref = {}
  for kind, value in rest:gmatch("([^\t\n]+)\t([^\n]*)") do ref[kind] = value end
  return ref
end

local function store_ref(k, ref)
  if not sys.save then return end
  local lines = { hash(k, 2166136261, 16777619) }
  for kind, value in pairs(ref) do lines[#lines + 1] = kind .. "\t" .. tostring(value):gsub("[\t\n]", " ") end
  local key = store_key(k)
  -- the index: this key first, the oldest out beyond REFS_MAX
  local keys = { key }
  for old in (sys.load("refs") or ""):gmatch("[^ ]+") do
    if old ~= key then
      if #keys < REFS_MAX then keys[#keys + 1] = old else sys.save(old, nil) end
    end
  end
  if not sys.save(key, table.concat(lines, "\n")) and #keys > 1 then
    -- the store full: the oldest out, once more
    sys.save(keys[#keys], nil)
    keys[#keys] = nil
    sys.save(key, table.concat(lines, "\n"))
  end
  sys.save("refs", table.concat(keys, " "))
end

local function setup_now()
  local k = setup_key()
  local s = data.ref[k]
  if not s then
    s = { ref = {}, now = {}, caption = {}, order = {}, kept = stored_ref(k) }
    data.ref[k] = s
  end
  return s
end

-- The corner a garage widget belongs to, written before its caption in the changes' list.
local CORNER = { FL = "corner.fl", FR = "corner.fr", RL = "corner.rl", RR = "corner.rr" }
function data.setup_seen(kind, caption, text)
  local s = setup_now()
  if s.ref[kind] == nil then
    -- the reference marked in an earlier run, else the value as the garage first shows it
    local kept = s.kept and s.kept[kind]
    s.ref[kind] = kept ~= nil and kept or text
    s.order[#s.order + 1] = kind
  end
  s.now[kind] = text
  if caption and caption ~= "" then
    local corner = kind:match("^APP_SPINBOX_GARAGE_(%u%u)") 
    if corner and CORNER[corner] then
      caption = lang.t(CORNER[corner] .. ".short", corner) .. " · " .. caption
    elseif kind:find("FRONT") and not caption:upper():find(lang.upper(lang.t("garage.front", "Front"))) then
      caption = lang.t("garage.front", "Front") .. " · " .. caption
    elseif kind:find("REAR") and not caption:upper():find(lang.upper(lang.t("garage.rear", "Rear"))) then
      caption = lang.t("garage.rear", "Rear") .. " · " .. caption
    end
    s.caption[kind] = caption
  end
end

function data.setup_ref_of(kind)
  return setup_now().ref[kind]
end

-- The changes: {caption, ref, now}, in the order the values were first seen.
function data.setup_change_list()
  local s = setup_now()
  local list = {}
  for _, k in ipairs(s.order) do
    if s.now[k] ~= s.ref[k] then list[#list + 1] = { kind = k, caption = s.caption[k] or k, ref = s.ref[k], now = s.now[k] } end
  end
  return list
end

function data.setup_changes()
  return #data.setup_change_list()
end

-- The setup now becomes the reference (kept for the next runs).
function data.setup_mark()
  local s = setup_now()
  for k, v in pairs(s.now) do s.ref[k] = v end
  s.kept = {}
  for k, v in pairs(s.ref) do s.kept[k] = v end
  store_ref(setup_key(), s.ref)
end

-- What the garage compares against ("factory" or "reference"), kept for the next runs.
function data.compare_of()
  if data.compare == nil then
    local v = sys.load and sys.load("compare")
    data.compare = (v == "factory" or v == "reference") and v or "factory"
  end
  return data.compare
end

function data.set_compare(which)
  data.compare = which
  if sys.save then sys.save("compare", which) end
end

return data
