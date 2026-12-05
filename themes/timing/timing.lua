-- Timing Board's timing: what the board keeps of a session as the laps come (the theme's own function, from
-- game.standings): each driver's sectors and their bests, his laps and their history, the session's best sectors and
-- lap, the timing's events (a session's best, a personal best), and the laps the player drove this run (the footer).
-- Nothing is written anywhere: it lives as long as the theme runs.
local T = {}

local st, chrome
local key = nil          -- the session the data is of
local cars = {}          -- by name: {laps, last, best, bs = {s1, s2, s3}, cur = {s1, s2, s3}, hist = {...}, pos}
local best = { lap = nil, s = {} }   -- the session's best lap and sectors {t, who}
local events = {}        -- the latest first: {text, color, t}
local acc = 0
local standings = {}     -- the last reading
local day = {}           -- the sessions timed this run (the exit page's sheet): {track, session, laps, best, fastest}
local cur = nil          -- this session's line of the sheet
local MAX_HIST = 12
local MAX_EVENTS = 40

function T.init(style, chr)
  st, chrome = style, chr
end

local function reset(k, track, session)
  if cur then day[#day + 1] = cur end
  key = k
  cars = {}
  best = { lap = nil, s = {} }
  events = {}
  cur = { track = track, session = session, laps = 0, best = nil, fastest = nil }
end

local function event(text, color)
  table.insert(events, 1, { text = text, color = color, t = sys.time() })
  if #events > MAX_EVENTS then events[#events] = nil end
end

local function short(name)
  -- "Lorenzo Bianchi" -> "L. BIANCHI": the board's way of naming a driver
  local first, rest = (name or ""):match("^(%S+)%s+(.+)$")
  if first and rest then return lang.upper(first:sub(1, 1) .. ". " .. rest) end
  return lang.upper(name or "")
end
T.short = short

-- One reading of the standings: the new sectors and laps since the last one.
local function read()
  local s = game.session()
  if not s or not s.active then
    standings = {}
    return
  end
  local track = game.track()
  local k = (s.key or "") .. "|" .. (track and track.name or "")
  if k ~= key then reset(k, track and track.name or "", s.name or "") end
  standings = game.standings()
  for _, r in ipairs(standings) do
    local c = cars[r.name]
    if not c then
      c = { laps = r.laps or 0, last = 0, best = 0, bs = {}, cur = {}, hist = {}, pos = r.pos }
      cars[r.name] = c
    end
    c.pos = r.pos
    -- the sectors: a new time is a sector just done
    for i, f in ipairs({ "s1", "s2", "s3" }) do
      local v = r[f] or 0
      if v > 0 and math.abs(v - (c.cur[i] or 0)) > 0.0005 then
        c.cur[i] = v
        if not c.bs[i] or v < c.bs[i] then
          c.bs[i] = v
          if not best.s[i] or v < best.s[i].t then
            local had = best.s[i]
            best.s[i] = { t = v, who = r.name }
            if had then event(string.format("S%d  %s  %s", i, short(r.name), st.secs(v)), "best") end
          end
        end
      end
    end
    -- a lap done: its time into the history
    local laps = r.laps or 0
    if laps > (c.laps or 0) then
      c.laps = laps
      local t = r.last or 0
      if t > 0 then
        c.last = t
        table.insert(c.hist, 1, { t = t, lap = laps })
        if #c.hist > MAX_HIST then c.hist[#c.hist] = nil end
        local pb = c.best == 0 or t < c.best
        if pb then c.best = t end
        if not best.lap or t < best.lap.t then
          best.lap = { t = t, who = r.name }
          event(string.format("%s  %s  %s", lang.t("ev.fastest", "Fastest lap"), short(r.name), st.lap(t)), "best")
        elseif pb then
          event(string.format("%s  %s  %s", lang.t("ev.pb", "Personal best"), short(r.name), st.lap(t)), "pb")
        end
        if r.player and cur then
          cur.laps = cur.laps + 1
          if not cur.best or t < cur.best then cur.best = t end
        end
        if cur then cur.fastest = best.lap end
        if r.player and chrome then
          local L = chrome.laps()
          L.last = { t = t, where = track and track.name or "" }
          if not L.best or t < L.best.t then L.best = { t = t, where = track and track.name or "" } end
        end
      end
    elseif laps < (c.laps or 0) then
      c.laps = laps
    end
    if (r.best or 0) > 0 and (c.best == 0 or r.best < c.best) then c.best = r.best end
    -- the game's own best sectors (they include the laps done before the theme saw them)
    for i, f in ipairs({ "best_s1", "best_s2", "best_s3" }) do
      local v = r[f] or 0
      if v > 0 and (not c.bs[i] or v < c.bs[i]) then c.bs[i] = v end
      if v > 0 and (not best.s[i] or v < best.s[i].t) then best.s[i] = { t = v, who = r.name } end
    end
    if (r.best or 0) > 0 and (not best.lap or r.best < best.lap.t) then best.lap = { t = r.best, who = r.name } end
  end
end

local lacc = 0
-- The laps the game keeps for each car (game.laps): their history, every second.
local function read_laps()
  if not game.laps then return end
  for _, r in ipairs(standings) do
    local c = cars[r.name]
    local laps = game.laps(r.pos)
    if c and (not laps or #laps == 0) and r.last_laps and #r.last_laps > 0 then
      -- (the five last laps the standings give, the latest first)
      local hist = {}
      for _, t in ipairs(r.last_laps) do
        if (t or 0) > 0 then hist[#hist + 1] = { t = t } end
      end
      if #hist > 0 then c.hist = hist end
    end
    if c and laps and #laps > 0 then
      local hist = {}
      for i = #laps, math.max(1, #laps - MAX_HIST + 1), -1 do
        local l = laps[i]
        if (l.time or 0) > 0 then hist[#hist + 1] = { t = l.time, lap = l.lap, pit = l.pit } end
      end
      if #hist > 0 then c.hist = hist end
    end
  end
end

function T.frame(dt)
  acc = acc + (dt or 0)
  lacc = lacc + (dt or 0)
  if acc < 0.2 then return end
  acc = 0
  read()
  if lacc >= 1 then
    lacc = 0
    read_laps()
  end
end

-- The last reading of the standings (the board's order), and what the board keeps of each car.
function T.standings()
  return standings
end

function T.car(name)
  return cars[name]
end

function T.best()
  return best
end

function T.events()
  return events
end

-- The day's sheet: the sessions timed this run, the current one last.
function T.day()
  local d = {}
  for _, e in ipairs(day) do d[#d + 1] = e end
  if cur then d[#d + 1] = cur end
  return d
end

-- The colour of a time against the bests: the session's best purple, the driver's own best green, else nil.
function T.color_lap(t, personal)
  if not t or t <= 0 then return nil end
  if best.lap and math.abs(t - best.lap.t) < 0.0005 then return st.color.best end
  if personal and personal > 0 and math.abs(t - personal) < 0.0005 then return st.color.pb end
  return nil
end

function T.color_sector(i, t, personal)
  if not t or t <= 0 then return nil end
  if best.s[i] and math.abs(t - best.s[i].t) < 0.0005 then return st.color.best end
  if personal and personal > 0 and math.abs(t - personal) < 0.0005 then return st.color.pb end
  return nil
end

return T
