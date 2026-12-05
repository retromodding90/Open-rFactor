-- The places the theme drew this frame that take the pointer and the pad ("zones"), the top one last. A zone of a game
-- widget is also declared to the program (ui.region: the test word themetest presses it there); the area of a window is
-- declared too (a region of the theme's own, "desk:window"), so that what a window covers takes no press, for the theme
-- as for the tests; a zone with a name of the theme's (z.tag, "go") is declared under that name.
--   zone = {key, x, y, w, h, win, id, click(fx, fy, ev), adjust(dir), wheel(dir), drag(ev), hold, focusable}
local hot = {}

local cur, last = {}, {}
local muted = 0        -- zones are not taken while above 0 (hot.mute)
local clip = nil       -- {x, y, w, h}: zones are cut to it (a window's client area)
hot.focus = nil        -- the focused zone's key (moved by the pad and the keyboard)
hot.hover = nil        -- the key of the zone under the pointer
hot.padmode = false    -- the pad moved the focus after the pointer last moved (the Vita's cross then presses the focus)

function hot.begin()
  last, cur = cur, {}
  clip = nil
  muted = 0
end

function hot.clip(x, y, w, h)
  if x then clip = { x = x, y = y, w = w, h = h } else clip = nil end
end

local function cut(x, y, w, h)
  if not clip then return x, y, w, h end
  local x0, y0 = math.max(x, clip.x), math.max(y, clip.y)
  local x1, y1 = math.min(x + w, clip.x + clip.w), math.min(y + h, clip.y + clip.h)
  if x1 <= x0 or y1 <= y0 then return nil end
  return x0, y0, x1 - x0, y1 - y0
end

-- Zones not taken while muted (the page under a dialog is drawn, never pressed).
function hot.mute(on)
  muted = muted + (on and 1 or -1)
  if muted < 0 then muted = 0 end
end

-- A zone; nil when it is out of the clip.
function hot.add(z)
  if muted > 0 then return nil end
  local x, y, w, h = cut(z.x, z.y, z.w, z.h)
  if not x then return nil end
  -- (the fractions a click gives are of the zone's own rectangle, before the cut)
  z.fx0, z.fy0, z.fw, z.fh = z.x, z.y, z.w, z.h
  z.x, z.y, z.w, z.h = x, y, w, h
  if z.focusable == nil then z.focusable = (z.click or z.adjust) and true or false end
  cur[#cur + 1] = z
  if z.id and z.id > 0 then ui.region(z.id, x, y, w, h) end
  if z.tag then ui.region(z.tag, x, y, w, h) end
  return z
end

-- A window's area: it takes the pointer before what is under it.
function hot.block(x, y, w, h, win)
  cur[#cur + 1] = { block = true, x = x, y = y, w = w, h = h, win = win, key = "block", fx0 = x, fy0 = y, fw = w, fh = h }
  ui.region("desk:window", x, y, w, h)
end

local function inside(z, x, y)
  return x >= z.x and y >= z.y and x < z.x + z.w and y < z.y + z.h
end

-- The zone at a point in the last frame drawn (the top one), and the point's fractions of the zone's own rectangle.
function hot.at(x, y)
  for i = #last, 1, -1 do
    local z = last[i]
    if inside(z, x, y) then
      return z, (x - z.fx0) / math.max(1, z.fw), (y - z.fy0) / math.max(1, z.fh)
    end
  end
end

function hot.find(key)
  if not key then return nil end
  for i = #last, 1, -1 do
    if last[i].key == key then return last[i] end
  end
end

-- A zone shows at its middle (no other zone over it there).
local function visible(z)
  local cx, cy = z.x + z.w / 2, z.y + z.h / 2
  local top = hot.at(cx, cy)
  return top == z
end

function hot.zones()
  return last
end

-- The pad's and the arrows' move of the focus to the nearest zone that way (those of the focused zone's window first).
function hot.move(dx, dy)
  local f = hot.find(hot.focus)
  local cx, cy, fw = 0, 0, nil
  if f then
    cx, cy, fw = f.x + f.w / 2, f.y + f.h / 2, f.win
  else
    local s = sys.screen()
    cx, cy = dx < 0 and s.w or dx > 0 and 0 or s.w / 2, dy < 0 and s.h or dy > 0 and 0 or s.h / 2
  end
  local best, bestd = nil, 1e12
  for _, z in ipairs(last) do
    if z.focusable and not z.block and z.key ~= hot.focus and visible(z) then
      local zx, zy = z.x + z.w / 2, z.y + z.h / 2
      local ex, ey = zx - cx, zy - cy
      local along = ex * dx + ey * dy
      -- a zone beside the focused one along the way (its edge past the focused one's)
      local ahead = along > 2
      if f and not ahead then
        if dx > 0 then ahead = z.x >= f.x + f.w - 2 elseif dx < 0 then ahead = z.x + z.w <= f.x + 2
        elseif dy > 0 then ahead = z.y >= f.y + f.h - 2 else ahead = z.y + z.h <= f.y + 2 end
        ahead = ahead and along > 0
      end
      if ahead or not f then
        local across = math.abs(ex * dy + ey * dx)
        local d = math.abs(along) + across * 2.5
        if f and z.win ~= fw then d = d + 4000 end
        if d < bestd then best, bestd = z, d end
      end
    end
  end
  if best then
    hot.focus = best.key
    hot.padmode = true
    if best.id then ui.sound(best.id, false) end
    return true
  end
  return false
end

-- The focus on the first focusable zone of a window (or of all).
function hot.first(win)
  for _, z in ipairs(last) do
    if z.focusable and not z.block and (not win or z.win == win) and visible(z) then
      hot.focus = z.key
      return true
    end
  end
  return false
end

function hot.focused()
  return hot.find(hot.focus)
end

function hot.reset()
  hot.focus, hot.hover = nil, nil
  hot.padmode = false
end

return hot
