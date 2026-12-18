-- Track map: the track seen from above (game.map(): its AIW's path, normalised, the longer side 1) with every car on
-- it (game.cars(): where each car is, a fraction of game.standings()' cost), the player's car in orange and on top,
-- the cars in the pits greyed, the start line marked. The path is read once (the widget is loaded again at each
-- session) and thinned to a point every 1.5 % of the map's side; the cars are read each frame. An example of
-- docs/MODDING_WIDGETS.md.
local C = {}
local path, path_n = {}, 0 -- the thinned path: x1, y1, x2, y2... in the map's units
local start_x, start_y     -- the start line, nil without
local map_w, map_h = 0, 0
local tried = false

function on_load()
    C.back = gfx.rgba(14, 14, 14, 160)
    C.track = gfx.rgba(220, 220, 220, 210)
    C.start = gfx.rgba(255, 255, 255)
    C.car = gfx.rgba(240, 240, 240)
    C.pits = gfx.rgba(130, 130, 130)
    C.player = gfx.rgba(255, 128, 24)
    C.edge = gfx.rgba(0, 0, 0, 200)
end

-- The map read and thinned (once).
local function read_map()
    tried = true
    local m = game.map()
    if not m or not m.path or #m.path < 3 then return end
    map_w, map_h = m.w, m.h
    local step2 = 0.015 * 0.015
    local lx, ly
    for _, p in ipairs(m.path) do
        local x, y = p[1], p[2]
        if not lx or (x - lx) * (x - lx) + (y - ly) * (y - ly) >= step2 then
            path[path_n + 1], path[path_n + 2] = x, y
            path_n = path_n + 2
            lx, ly = x, y
        end
    end
    -- closed: back to the first point
    path[path_n + 1], path[path_n + 2] = path[1], path[2]
    path_n = path_n + 2
    local s = m.sectors and m.sectors[1]
    if s then start_x, start_y = s.x, s.y end
end

local function dot(x, y, r, colour)
    gfx.rect(x - r - 1, y - r - 1, 2 * r + 2, 2 * r + 2, C.edge)
    gfx.rect(x - r, y - r, 2 * r, 2 * r, colour)
end

function on_draw(w, h)
    if not tried then read_map() end
    gfx.rect(0, 0, w, h, C.back)
    if path_n < 6 then return end
    local s = (math.min(w, h) - 24) / math.max(map_w, map_h)
    local ox, oy = (w - map_w * s) / 2, (h - map_h * s) / 2
    for i = 1, path_n - 2, 2 do
        gfx.line(ox + path[i] * s, oy + path[i + 1] * s, ox + path[i + 2] * s, oy + path[i + 3] * s, 3, C.track)
    end
    if start_x then gfx.rect(ox + start_x * s - 1, oy + start_y * s - 6, 3, 12, C.start) end
    local me
    for _, car in ipairs(game.cars()) do
        if car.x then
            if car.player then
                me = car
            else
                dot(ox + car.x * s, oy + car.y * s, 4, car.in_pits and C.pits or C.car)
            end
        end
    end
    if me then dot(ox + me.x * s, oy + me.y * s, 5, C.player) end
end
