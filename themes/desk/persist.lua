-- What Desk keeps from one run to the next, in the theme's own store (sys.save, sys.load: a file of the port's folder,
-- never during the tests): the places of the windows the player moved (by screen class, as shares of the desktop),
-- the lines typed in the notes, the start balloon closed. Without the store (an older program) all of it lasts the run.
local st = require("style")
local persist = {}

function persist.available()
  return sys.save ~= nil and sys.load ~= nil
end

function persist.get(key)
  if not sys.load then return nil end
  local ok, v = pcall(sys.load, key)
  if ok then return v end
  return nil
end

function persist.set(key, text)
  if not sys.save then return false end
  local ok, r = pcall(sys.save, key, text)
  return ok and r
end

-- A window's place the player chose: "class x y w h" as shares of the desktop's area.
function persist.save_window(win, area)
  if not win or not win.key or not area or area.w <= 0 or area.h <= 0 then return end
  local key = "win_" .. win.key:gsub("[^%w_-]", "_")
  persist.set(key, string.format("%s %.4f %.4f %.4f %.4f", st.scr.class, (win.x - area.x) / area.w, (win.y - area.y) / area.h,
    win.w / area.w, win.h / area.h))
end

-- The place kept for a window, for this class of screen: x, y, w, h in pixels, else nil.
function persist.window(win, area)
  if not win or not win.key or not area then return nil end
  local s = persist.get("win_" .. win.key:gsub("[^%w_-]", "_"))
  if not s then return nil end
  local cls, fx, fy, fw, fh = s:match("^(%S+) (%S+) (%S+) (%S+) (%S+)$")
  if cls ~= st.scr.class then return nil end
  fx, fy, fw, fh = tonumber(fx), tonumber(fy), tonumber(fw), tonumber(fh)
  if not (fx and fy and fw and fh) then return nil end
  return math.floor(area.x + fx * area.w), math.floor(area.y + fy * area.h), math.floor(fw * area.w), math.floor(fh * area.h)
end

function persist.forget_windows(keys)
  for _, k in ipairs(keys) do persist.set("win_" .. k, nil) end
end

return persist
