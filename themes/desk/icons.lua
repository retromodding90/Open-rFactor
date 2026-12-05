-- Desk's icons: line drawings of its own (the mock-up's), as polylines in a box of 44 x 44 units, scaled to any size.
-- icons.tile(name, x, y, size, colour): a desktop icon (a rounded tile of that colour, the drawing in white);
-- icons.draw(name, x, y, size, colour [, width]): the drawing alone.
local st = require("style")
local icons = {}

-- A quarter-to-full arc as points (cx, cy, r, from a0 to a1 radians).
local function arc(pts, cx, cy, rx, ry, a0, a1, n)
  n = n or 10
  for i = 0, n do
    local a = a0 + (a1 - a0) * i / n
    pts[#pts + 1] = cx + math.cos(a) * rx
    pts[#pts + 1] = cy + math.sin(a) * ry
  end
  return pts
end

-- A cubic Bezier from (x0, y0) as points.
local function bez(pts, x0, y0, x1, y1, x2, y2, x3, y3, n)
  n = n or 8
  for i = 1, n do
    local t = i / n
    local a, b, c, d = (1 - t) ^ 3, 3 * (1 - t) ^ 2 * t, 3 * (1 - t) * t * t, t ^ 3
    pts[#pts + 1] = a * x0 + b * x1 + c * x2 + d * x3
    pts[#pts + 1] = a * y0 + b * y1 + c * y2 + d * y3
  end
  return pts
end

local PI = math.pi

-- name -> a list of polylines {x1, y1, x2, y2, ...} (44 x 44)
local P = {
  flag = { { 12, 34, 12, 10 }, { 12, 10, 28, 10, 24, 16, 28, 22, 12, 22 } },
  cal = { { 10, 14, 34, 14, 34, 34, 10, 34, 10, 14 }, { 10, 20, 34, 20 }, { 16, 9, 16, 16 }, { 28, 9, 28, 16 } },
  cup = { arc({ 14, 10, 30, 10, 30, 18 }, 22, 18, 8, 8, 0, PI), { 14, 18, 14, 10 }, { 22, 26, 22, 30 }, { 16, 34, 28, 34 } },
  net = { arc({}, 22, 22, 14, 14, 0, 2 * PI, 24), { 8, 22, 36, 22 }, bez({ 22, 8 }, 22, 8, 27, 13, 27, 31, 22, 36),
    bez({ 22, 8 }, 22, 8, 17, 13, 17, 31, 22, 36) },
  car = { { 8, 26, 12, 18, 32, 18, 36, 26, 36, 31, 8, 31, 8, 26 }, { 13, 31, 13, 34 }, { 31, 31, 31, 34 } },
  track = { bez(bez({ 10, 30 }, 10, 30, 7, 25, 10, 20, 15, 20), 27, 20, 32, 20, 32, 12, 27, 11) },
  film = { { 9, 10, 35, 10, 35, 34, 9, 34, 9, 10 }, { 15, 10, 15, 34 }, { 29, 10, 29, 34 } },
  gear = { arc({}, 22, 22, 6, 6, 0, 2 * PI, 16), { 22, 8, 22, 13 }, { 22, 31, 22, 36 }, { 8, 22, 13, 22 }, { 31, 22, 36, 22 },
    { 12, 12, 15.5, 15.5 }, { 28.5, 28.5, 32, 32 }, { 32, 12, 28.5, 15.5 }, { 15.5, 28.5, 12, 32 } },
  doc = { { 13, 8, 26, 8, 32, 14, 32, 36, 13, 36, 13, 8 }, { 26, 8, 26, 14, 32, 14 }, { 17, 20, 28, 20 }, { 17, 25, 28, 25 },
    { 17, 30, 25, 30 } },
  person = { arc({}, 22, 15, 6, 6, 0, 2 * PI, 16), arc({}, 22, 36, 12, 10, PI, 2 * PI, 10) },
  power = { arc({}, 22, 23, 12, 12, -PI * 0.3, PI * 1.3, 16), { 22, 8, 22, 21 } },
  sheet = { { 8, 10, 36, 10, 36, 34, 8, 34, 8, 10 }, { 8, 18, 36, 18 }, { 8, 26, 36, 26 }, { 18, 10, 18, 34 } },
  console = { { 7, 10, 37, 10, 37, 34, 7, 34, 7, 10 }, { 12, 17, 18, 22, 12, 27 }, { 21, 27, 30, 27 } },
  note = { { 12, 7, 32, 7, 32, 37, 12, 37, 12, 7 }, { 16, 14, 28, 14 }, { 16, 20, 28, 20 }, { 16, 26, 28, 26 }, { 16, 32, 23, 32 } },
  camera = { { 6, 14, 30, 14, 30, 32, 6, 32, 6, 14 }, { 30, 20, 38, 15, 38, 31, 30, 26 } },
  folder = { { 5, 13, 17, 13, 20, 16, 39, 16, 39, 35, 5, 35, 5, 13 } },
  floppy = { { 6, 6, 33, 6, 38, 11, 38, 38, 6, 38, 6, 6 }, { 14, 6, 14, 16, 30, 16, 30, 6 }, { 12, 24, 32, 24, 32, 38, 12, 38, 12, 24 } },
  pad = { { 6, 16, 38, 16, 38, 28, 33, 33, 11, 33, 6, 28, 6, 16 }, { 14, 20, 14, 28 }, { 10, 24, 18, 24 }, { 29, 22, 31, 22 },
    { 33, 26, 35, 26 } },
  speaker = { { 6, 17, 13, 17, 23, 9, 23, 35, 13, 27, 6, 27, 6, 17 }, arc({}, 26, 22, 8, 9, -PI / 2.6, PI / 2.6, 6) },
  info = { arc({}, 22, 22, 15, 15, 0, 2 * PI, 24), { 22, 19, 22, 31 }, { 22, 13, 22, 15 } },
  warn = { { 22, 7, 39, 36, 5, 36, 22, 7 }, { 22, 17, 22, 27 }, { 22, 30, 22, 32 } },
  question = { arc({}, 22, 22, 15, 15, 0, 2 * PI, 24), bez({ 17, 17 }, 17, 17, 17, 11, 27, 11, 27, 17), { 27, 17, 22, 22, 22, 26 },
    { 22, 30, 22, 32 } },
  back = { { 26, 12, 16, 22, 26, 32 } },
  forward = { { 18, 12, 28, 22, 18, 32 } },
  up = { { 12, 26, 22, 16, 32, 26 } },
  home = { { 8, 22, 22, 9, 36, 22 }, { 12, 19, 12, 35, 32, 35, 32, 19 }, { 19, 35, 19, 26, 25, 26, 25, 35 } },
  wheel = { arc({}, 22, 22, 15, 15, 0, 2 * PI, 24), arc({}, 22, 22, 4, 4, 0, 2 * PI, 10), { 7, 22, 18, 22 }, { 26, 22, 37, 22 },
    { 22, 26, 22, 37 } },
  helmet = { arc({ 8, 30 }, 23, 24, 15, 15, PI, 2 * PI, 12), { 38, 24, 38, 30, 8, 30 }, { 24, 22, 38, 22 } },
  trophy = { arc({ 14, 10, 30, 10, 30, 18 }, 22, 18, 8, 8, 0, PI), { 14, 18, 14, 10 }, { 22, 26, 22, 30 }, { 16, 34, 28, 34 } },
  chat = { { 7, 9, 37, 9, 37, 28, 20, 28, 12, 35, 12, 28, 7, 28, 7, 9 } },
  tune = { { 10, 10, 10, 34 }, { 22, 10, 22, 34 }, { 34, 10, 34, 34 }, { 7, 16, 13, 16 }, { 19, 28, 25, 28 }, { 31, 20, 37, 20 } },
  stopwatch = { arc({}, 22, 24, 13, 13, 0, 2 * PI, 24), { 22, 24, 22, 16 }, { 19, 7, 25, 7 }, { 22, 7, 22, 11 } },
  play = {},
}

-- Filled shapes drawn under the lines (name -> {colour key, polygon}).
local FILL = {
  folder = { "#F2C44E", { 5, 13, 17, 13, 20, 16, 39, 16, 39, 35, 5, 35 } },
  play = { "#FFFFFF", { 14, 10, 34, 22, 14, 34 } },
}

local function scaled(pts, x, y, k)
  local out = {}
  for i = 1, #pts, 2 do
    out[i] = x + pts[i] * k
    out[i + 1] = y + pts[i + 1] * k
  end
  return out
end

-- The drawing alone: its lines of the given width (pixels; the mock-up's 2.6 units at 44).
function icons.draw(name, x, y, size, color, width)
  local k = size / 44
  local f = FILL[name]
  if f then
    local fc = f[1]
    if name == "folder" then fc = color == "#FFFFFF" and "#F2C44E" or f[1] end
    if name == "play" then fc = color end
    gfx.poly(scaled(f[2], x, y, k), fc)
  end
  local list = P[name]
  if not list then return end
  width = width or math.max(1, 2.6 * k)
  local lc = color
  if name == "folder" then lc = "#8A6A14" end
  for _, pl in ipairs(list) do
    local px, py
    for i = 1, #pl, 2 do
      local qx, qy = x + pl[i] * k, y + pl[i + 1] * k
      if px then gfx.line(px, py, qx, qy, width, lc) end
      -- a square joint, so that thick lines meet
      if width > 1.5 then gfx.rect(qx - width / 2, qy - width / 2, width, width, lc) end
      px, py = qx, qy
    end
  end
end

-- A desktop icon: its rounded tile (the mock-up's 40 of 44, its dark border) and the drawing in white.
function icons.tile(name, x, y, size, bg)
  local k = size / 44
  st.round(x + 1 * k, y + 1 * k, 42 * k, 42 * k, 8 * k, "#0B1520")
  st.round(x + 2.5 * k, y + 2.5 * k, 39 * k, 39 * k, 6.5 * k, bg)
  gfx.gradient(x + 4 * k, y + 3 * k, 36 * k, 14 * k, "#FFFFFF30", "#FFFFFF00")
  icons.draw(name, x, y, size, "#FFFFFF")
end

-- The theme's own mark: a round badge with an "R" drawn in lines (the mock-up's start button; no real logo).
function icons.mark(x, y, size, fg, bg)
  local r = size / 2
  st.circle(x + r, y + r, r, bg or "#FFFFFF", 20)
  local k = size / 18
  local w = math.max(1.2, 2 * k)
  local c = fg or "#C85A0A"
  local function L(a, b, c2, d) gfx.line(x + a * k, y + b * k, x + c2 * k, y + d * k, w, c) end
  L(5.5, 13, 5.5, 5)
  L(5.5, 5, 10, 5)
  L(10, 9, 5.5, 9)
  local pts = arc({}, 10, 7, 2.2, 2, -PI / 2, PI / 2, 6)
  for i = 1, #pts - 2, 2 do L(pts[i], pts[i + 1], pts[i + 2], pts[i + 3]) end
  L(9, 9, 12.5, 13)
end

return icons
