-- Relative: the cars nearest the player on the track, three ahead (above) and three behind (below), each with its
-- place, its name and the time to it: the distance between them along the lap at the speed of the player's best lap
-- (else the field's best; before any lap, the distance in metres). In a race a car a lap or more ahead is red, one a
-- lap or more behind blue; a car in the pits is grey. The rows are made again ten times a second (game.standings()
-- is the costliest reader); each frame draws them. The lap's length is the map's path (game.map(), read once). An
-- example of docs/MODDING_WIDGETS.md.
local C = {}
local FONT = "hud:text"
local ROW = 24
local lap_m = 0          -- the lap's length, metres (0: no map)
local rows, rows_n = {}, 0 -- {pos, name, gap, colour, me}
local next_rows = 0

function on_load()
    C.back = gfx.rgba(14, 14, 14, 176)
    C.me = gfx.rgba(255, 128, 24, 70)
    C.text = gfx.rgba(236, 236, 236)
    C.ahead = gfx.rgba(255, 92, 72)
    C.behind = gfx.rgba(96, 156, 255)
    C.pits = gfx.rgba(140, 140, 140)
end

-- The lap's length: the map's path, closed, in metres.
local function read_lap()
    lap_m = -1
    local m = game.map()
    if not m or not m.path or #m.path < 3 then return end
    local p, n, len = m.path, #m.path, 0
    for i = 1, n do
        local a, b = p[i], p[i % n + 1]
        len = len + math.sqrt((b[1] - a[1]) ^ 2 + (b[2] - a[2]) ^ 2)
    end
    lap_m = len * m.metres
end

local function add_row(car, gap, colour, me)
    rows_n = rows_n + 1
    local r = rows[rows_n] or {}
    rows[rows_n] = r
    r.pos, r.gap, r.colour, r.me = tostring(car.pos), gap, colour, me
    r.name = gfx.fit(FONT, 17, car.name, 200)
end

local function refresh()
    rows_n = 0
    if lap_m == 0 then read_lap() end
    local cars = game.standings()
    local me
    for _, c in ipairs(cars) do
        if c.player then me = c end
    end
    if not me or lap_m <= 0 then return end
    local ref = me.best > 0 and me.best or 0
    if ref <= 0 then
        for _, c in ipairs(cars) do
            if c.best > 0 and (ref <= 0 or c.best < ref) then ref = c.best end
        end
    end
    local speed = ref > 0 and lap_m / ref or nil
    local race = game.session().race
    local half, mine = lap_m / 2, me.laps * lap_m + me.lap_dist
    local near = {}
    for _, c in ipairs(cars) do
        if not c.player and (c.status == 0 or c.status == 1) then
            local d = c.lap_dist - me.lap_dist
            if d > half then d = d - lap_m elseif d < -half then d = d + lap_m end
            near[#near + 1] = { car = c, d = d, lead = c.laps * lap_m + c.lap_dist - mine }
        end
    end
    table.sort(near, function(a, b) return a.d > b.d end)
    -- the three nearest ahead (the smallest positive distances), the player, the three nearest behind
    local first = 1
    while first <= #near and near[first].d > 0 do first = first + 1 end
    local function show(e)
        local colour = C.text
        if e.car.in_pits then colour = C.pits
        elseif race and e.lead > half then colour = C.ahead
        elseif race and e.lead < -half then colour = C.behind end
        local d = math.abs(e.d)
        add_row(e.car, speed and string.format("%.1f", d / speed) or string.format("%.0f m", d), colour, false)
    end
    for i = math.max(1, first - 3), first - 1 do show(near[i]) end
    add_row(me, "", C.text, true)
    for i = first, math.min(#near, first + 2) do show(near[i]) end
end

function on_draw(w, h)
    local now = sys.time()
    if now >= next_rows then
        next_rows = now + 0.1
        refresh()
    end
    gfx.rect(0, 0, w, h, C.back)
    local y = 8
    for i = 1, rows_n do
        local r = rows[i]
        if r.me then gfx.rect(4, y - 1, w - 8, ROW, C.me) end
        gfx.text(FONT, 17, 38, y + 2, r.pos, r.colour, "right")
        gfx.text(FONT, 17, 50, y + 2, r.name, r.colour)
        gfx.text(FONT, 17, w - 12, y + 2, r.gap, r.colour, "right")
        y = y + ROW
    end
end
