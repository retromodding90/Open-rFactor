-- Pedals: the player's clutch, brake and throttle as bars, the steering as a bar from the middle below them, as the
-- controls read them (game.inputs). An example of docs/MODDING_WIDGETS.md: the colours made once, one call to the
-- game a frame, a few rectangles.
local C = {}
local FONT = "hud:text"

function on_load()
    C.back = gfx.rgba(14, 14, 14, 176)
    C.slot = gfx.rgba(255, 255, 255, 36)
    C.clutch = gfx.rgba(72, 150, 255)
    C.brake = gfx.rgba(232, 58, 48)
    C.throttle = gfx.rgba(64, 196, 92)
    C.steer = gfx.rgba(236, 236, 236)
    C.label = gfx.rgba(200, 200, 200)
end

-- A bar of the value v (0..1) filled from its bottom.
local function bar(x, y, w, h, v, colour)
    gfx.rect(x, y, w, h, C.slot)
    if v > 0 then
        local f = h * (v < 1 and v or 1)
        gfx.rect(x, y + h - f, w, f, colour)
    end
end

function on_draw(w, h)
    local i = game.inputs()
    gfx.rect(0, 0, w, h, C.back)
    bar(18, 12, 30, 112, i.clutch, C.clutch)
    bar(60, 12, 30, 112, i.brake, C.brake)
    bar(102, 12, 30, 112, i.throttle, C.throttle)
    gfx.text(FONT, 15, 33, 128, "C", C.label, "center")
    gfx.text(FONT, 15, 75, 128, "B", C.label, "center")
    gfx.text(FONT, 15, 117, 128, "T", C.label, "center")
    -- the steering: from the middle to the side turned to
    local s = i.steer
    s = s < -1 and -1 or (s > 1 and 1 or s)
    gfx.rect(18, 152, 114, 12, C.slot)
    if s < 0 then
        gfx.rect(75 + 57 * s, 152, -57 * s, 12, C.steer)
    elseif s > 0 then
        gfx.rect(75, 152, 57 * s, 12, C.steer)
    end
    gfx.rect(74, 149, 2, 18, C.label)
end
