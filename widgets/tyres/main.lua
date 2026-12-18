-- Tyres: the player's four tyres seen from above (game.hud's tyres, front left first): each tread's three zones
-- coloured by their temperature, the tyre's pressure and what is left of its tread (100 % new) under it. The zones go
-- left to right as the game's HUD draws them (its damage picture): in their order on the left wheels, the other way
-- on the right ones. The texts are made again four times a second only (an example of docs/MODDING_WIDGETS.md: work
-- that need not be done each frame is not).
local C = {}
local FONT = "hud:text"
local cold, good, hot = 50, 85, 115 -- degrees C: blue below cold, green at good, red from hot
local pressure, wear, next_texts = { "", "", "", "" }, { "", "", "", "" }, 0

function on_load()
    C.back = gfx.rgba(14, 14, 14, 176)
    C.text = gfx.rgba(228, 228, 228)
    C.none = gfx.rgba(255, 255, 255, 40)
end

-- A colour from blue (cold) through green (good) to red (hot).
local function heat(t)
    if t <= cold then return gfx.rgba(60, 120, 255) end
    if t >= hot then return gfx.rgba(240, 50, 40) end
    if t < good then
        local f = (t - cold) / (good - cold)
        return gfx.rgba(60 * (1 - f) + 60 * f, 120 + 80 * f, 255 * (1 - f) + 80 * f)
    end
    local f = (t - good) / (hot - good)
    return gfx.rgba(60 + 180 * f, 200 - 150 * f, 80 - 40 * f)
end

local spots = { { 14, 10 }, { 112, 10 }, { 14, 122 }, { 112, 122 } } -- each tyre's top left corner

function on_draw(w, h)
    local hud = game.hud()
    gfx.rect(0, 0, w, h, C.back)
    local tyres = hud and hud.tyres
    local now = sys.time()
    if tyres and now >= next_texts then
        next_texts = now + 0.25
        for k = 1, 4 do
            local t = tyres[k]
            pressure[k] = string.format("%.0f kPa", t.pressure)
            wear[k] = string.format("%.0f %%", t.wear * 100)
        end
    end
    for k = 1, 4 do
        local x, y = spots[k][1], spots[k][2]
        if tyres then
            local temps, left = tyres[k].temps, k % 2 == 1
            for z = 1, 3 do
                local zone = left and z or 4 - z
                gfx.rect(x + (z - 1) * 28, y, 27, 70, heat(temps[zone]))
            end
            gfx.text(FONT, 14, x + 42, y + 74, pressure[k], C.text, "center")
            gfx.text(FONT, 14, x + 42, y + 90, wear[k], C.text, "center")
        else
            gfx.rect(x, y, 83, 70, C.none)
        end
    end
end
