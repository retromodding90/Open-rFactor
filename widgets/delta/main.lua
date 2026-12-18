-- Delta to best lap: the player's time now against his best lap recorded (game.trace's best) at the same distance into
-- the lap, as a bar (green ahead, red behind, 2 s at its ends) and in seconds. The best lap is read from game.trace()
-- only when a lap ends (and a second later, the trace's lap being written meanwhile): a sample every 10 m makes
-- game.trace() each frame the widget's whole time. Each frame finds the distance in it by halves. An example of
-- docs/MODDING_WIDGETS.md.
local C = {}
local FONT = "hud:text"
local RANGE = 2.0 -- seconds at the bar's ends
local best_d, best_t, best_n = {}, {}, 0 -- the best lap's samples: distance into the lap (m), time (s)
local laps_known = -1                   -- game.hud's laps when they were read
local again_at = 0                      -- read again then (sys.time), 0 not

function on_load()
    C.back = gfx.rgba(14, 14, 14, 176)
    C.slot = gfx.rgba(255, 255, 255, 30)
    C.ahead = gfx.rgba(64, 200, 92)
    C.behind = gfx.rgba(232, 64, 52)
    C.dim = gfx.rgba(170, 170, 170)
end

-- The best lap's samples read again.
local function read_best()
    best_n = 0
    local tr = game.trace()
    local lap = tr and tr.best
    if not lap or not lap.samples or lap.time <= 0 then return end
    for i, s in ipairs(lap.samples) do
        best_d[i], best_t[i] = s.d, s.t
        best_n = i
    end
end

-- The best lap's time at distance d into the lap, between the two samples about it.
local function best_at(d)
    if best_n < 2 or d <= best_d[1] or d >= best_d[best_n] then return nil end
    local lo, hi = 1, best_n
    while hi - lo > 1 do
        local mid = (lo + hi) // 2
        if best_d[mid] <= d then lo = mid else hi = mid end
    end
    local d0, d1 = best_d[lo], best_d[hi]
    local f = d1 > d0 and (d - d0) / (d1 - d0) or 0
    return best_t[lo] + (best_t[hi] - best_t[lo]) * f
end

function on_draw(w, h)
    local hud = game.hud()
    gfx.rect(0, 0, w, h, C.back)
    gfx.rect(10, 10, w - 20, 16, C.slot)
    gfx.rect(w / 2 - 1, 6, 2, 24, C.dim)
    if not hud or hud.watched >= 0 then
        gfx.text(FONT, 18, w / 2, 34, "-.--", C.dim, "center")
        return
    end
    local now = sys.time()
    if hud.laps ~= laps_known then
        laps_known = hud.laps
        read_best()
        again_at = now + 1
    elseif again_at > 0 and now >= again_at then
        again_at = 0
        read_best()
    end
    local t = best_at(hud.lap_dist)
    if not t or hud.lap_time <= 0 then
        gfx.text(FONT, 18, w / 2, 34, "-.--", C.dim, "center")
        return
    end
    local delta = hud.lap_time - t
    local f = delta / RANGE
    f = f < -1 and -1 or (f > 1 and 1 or f)
    local half = (w - 20) / 2
    if f < 0 then
        gfx.rect(w / 2 + half * f, 10, -half * f, 16, C.ahead)
    else
        gfx.rect(w / 2, 10, half * f, 16, C.behind)
    end
    gfx.text(FONT, 20, w / 2, 32, string.format("%+.2f", delta), delta < 0 and C.ahead or C.behind, "center")
end
