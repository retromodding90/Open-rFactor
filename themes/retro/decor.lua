-- Retro 98's scenery: the sky behind every page (its gradient, the sun's flare and rings, a white road drawn across it,
-- two slanted light bands, the screen's fine lines), the picture tiles (a sky, a ground, a road and a sun, in the
-- colours of a family), the showroom's floor rings. All of it drawn with the interface's shapes, over the whole screen:
-- the scenery goes on beyond the safe zone (very wide and three screens), only the interface keeps inside it.
local decor = {}

local st, C, F
local sin, cos, pi, floor, max, min = math.sin, math.cos, math.pi, math.floor, math.max, math.min

function decor.init(style)
  st = style
  C, F = style.color, style.font
end

-- A point of a cubic Bézier curve.
local function bez(p0, p1, p2, p3, t)
  local u = 1 - t
  return u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3
end

-- The design's road across the sky: "M-60 760 C 300 600, 620 820, 980 640 S 1500 520, 1700 600" in 1600 x 900,
-- given by its points (sx, sy: the screen's scale of the design's x and y; dy: moved down).
local function road_points(sx, sy, dy)
  local segs = {
    { -60, 760, 300, 600, 620, 820, 980, 640 },
    { 980, 640, 1340, 460, 1500, 520, 1700, 600 },
  }
  local pts = {}
  for si, s in ipairs(segs) do
    for i = (si == 1 and 0 or 1), 16 do
      local t = i / 16
      pts[#pts + 1] = { bez(s[1], s[3], s[5], s[7], t) * sx, (bez(s[2], s[4], s[6], s[8], t) + (dy or 0)) * sy }
    end
  end
  return pts
end

-- A thick polyline as a strip of quads (no overlap at its joints: a colour with alpha stays even).
local function strip(pts, width, color)
  local n = #pts
  local nx, ny = {}, {}
  for i = 1, n do
    local a = pts[math.max(1, i - 1)]
    local b = pts[math.min(n, i + 1)]
    local dx, dy = b[1] - a[1], b[2] - a[2]
    local l = math.sqrt(dx * dx + dy * dy)
    if l < 1e-6 then l = 1 end
    nx[i], ny[i] = -dy / l * width / 2, dx / l * width / 2
  end
  for i = 1, n - 1 do
    local p, q = pts[i], pts[i + 1]
    gfx.poly({ p[1] + nx[i], p[2] + ny[i], q[1] + nx[i + 1], q[2] + ny[i + 1], q[1] - nx[i + 1], q[2] - ny[i + 1], p[1] - nx[i], p[2] - ny[i] }, color)
  end
end

-- The dashes of the road's middle (dash, gap: pixels along the curve).
local function dashes(pts, dash, gap, width, color)
  local on, left = true, dash
  for i = 1, #pts - 1 do
    local p, q = pts[i], pts[i + 1]
    local dx, dy = q[1] - p[1], q[2] - p[2]
    local l = math.sqrt(dx * dx + dy * dy)
    local pos = 0
    while pos < l do
      local step = math.min(left, l - pos)
      if on then
        local t0, t1 = pos / l, (pos + step) / l
        gfx.line(p[1] + dx * t0, p[2] + dy * t0, p[1] + dx * t1, p[2] + dy * t1, width, color)
      end
      pos = pos + step
      left = left - step
      if left <= 0 then
        on = not on
        left = on and dash or gap
      end
    end
  end
end

-- The sun's flare: discs of white, fainter outwards (the design's radial gradient), and its two rings.
function decor.flare(cx, cy, r, rings)
  local steps = { { 1.0, 0.05 }, { 0.82, 0.05 }, { 0.66, 0.06 }, { 0.5, 0.09 }, { 0.38, 0.13 }, { 0.26, 0.2 }, { 0.15, 0.3 } }
  for _, s in ipairs(steps) do
    st.disc(cx, cy, r * s[1], st.fade(C.white, s[2]))
  end
  if rings then
    st.ring(cx, cy, r * 0.46, st.fade(C.white, 0.5), max(1, r / 170))
    st.ring(cx, cy, r * 0.73, st.fade(C.white, 0.3), 1)
  end
end

-- A slanted band of light (the design's skewed white gradient): slices fainter to its edges.
local function band(x, w, h, skew, alpha)
  local n = 6
  for i = 0, n - 1 do
    local t = (i + 0.5) / n
    local a = alpha * (1 - math.abs(t - 0.5) * 2)
    local x0, x1 = x + w * i / n, x + w * (i + 1) / n
    gfx.poly({ x0, 0, x1, 0, x1 - skew * h, h, x0 - skew * h, h }, st.fade(C.white, a))
  end
end

-- The sky of every page. variant: "menu" (flare on the right, the road below), "garage" (flare on the left, the floor's
-- rings), "monitor" (flare far right, the road low), "plain". safe: the zone the interface keeps (its x, w).
function decor.sky(scr, variant)
  local W, H = scr.w, scr.h
  local s = scr.s
  gfx.gradient(0, 0, W, H * 0.46, C.sky0, C.sky1, true)
  gfx.gradient(0, H * 0.46, W, H * 0.54 + 1, C.sky1, C.sky2, true)
  local safe = scr.safe
  local sx = safe.w / 1600
  local fx, fy, fr = 1330, 120, 260
  if variant == "garage" then fx, fy, fr = 300, 110, 240 elseif variant == "monitor" then fx, fy, fr = 1450, 90, 230 end
  decor.flare(safe.x + fx * sx, fy * s, fr * s, variant ~= "monitor")
  if variant == "menu" or variant == "plain" then
    st.disc(safe.x + 1040 * sx, 330 * s, 22 * s, st.fade(C.white, 0.25))
    st.disc(safe.x + 930 * sx, 420 * s, 10 * s, st.fade(C.white, 0.35))
  end
  -- the road across the sky (the whole screen's width)
  local rsx, rsy = W / 1600, H / 900
  local dy = variant == "monitor" and 80 or 0
  if variant ~= "garage" then
    local pts = road_points(rsx, rsy, dy)
    strip(pts, (variant == "monitor" and 40 or 46) * s, st.fade(C.white, variant == "monitor" and 0.4 or 0.45))
    if variant ~= "monitor" then dashes(pts, 22 * s, 18 * s, max(1, 2 * s), st.fade(C.white, 0.8)) end
  end
  -- the light bands
  if variant == "menu" or variant == "plain" then
    local skew = math.tan(24 * pi / 180)
    band(-200 * rsx, 420 * rsx, H, skew, 0.45 * 0.7)
    band(900 * rsx, 200 * rsx, H, skew, 0.45 * 0.5)
  end
end

-- The screen's fine lines (the design's repeating white lines, every 3 pixels at 900 high). On the PS Vita (a small
-- screen, its processor's time counted) they are left out.
function decor.lines(scr, y0, y1)
  if scr.platform == "vita" then return end
  local s = scr.s
  local period = max(3, floor(3 * s + 0.5))
  local t = max(1, floor(s + 0.5))
  local col = st.fade(C.white, 0.1)
  for y = y0 or 0, (y1 or scr.h) - 1, period do
    gfx.rect(0, y, scr.w, t, col)
  end
end

-- The showroom's floor: a pool of light and two rings under the car (the garage's design).
function decor.floor(cx, cy, rx, ry)
  for i = 1, 5 do
    local f = 1 - (i - 1) / 5
    local pts = {}
    for k = 0, 29 do
      local a = 2 * pi * k / 30
      pts[#pts + 1] = cx + cos(a) * rx * f
      pts[#pts + 1] = cy + sin(a) * ry * f
    end
    gfx.poly(pts, st.fade(C.white, 0.16))
  end
  local function ellipse(ex, ey, col, t)
    local n = 64
    local x0, y0 = cx + ex, cy
    for k = 1, n do
      local a = 2 * pi * k / n
      local x1, y1 = cx + cos(a) * ex, cy + sin(a) * ey
      gfx.line(x0, y0, x1, y1, t, col)
      x0, y0 = x1, y1
    end
  end
  ellipse(rx * 0.79, ry * 0.63, st.fade(C.white, 0.8), 2)
  ellipse(rx * 0.63, ry * 0.46, st.fade(C.chrome_edge, 0.7), 1)
end

-- A picture tile (the main menu's modes, a family's picture): its sky, ground, road and sun in the family's colours,
-- the band at its foot with a label and a line. sel: the chosen one (white and blue rings, a blue glow); hot: under
-- the pointer. inner(x, y, w, h): draws in the picture's part instead of the road (the garage's car). Returns the
-- band's height.
function decor.tile(x, y, w, h, fam, label, sub, sel, hot, s, inner)
  local r = 12 * s
  if sel then
    for i = 4, 1, -1 do
      st.rrect(x - 7 * s - i * 6 * s, y - 7 * s - i * 6 * s, w + 14 * s + i * 12 * s, h + 14 * s + i * 12 * s, r + 7 * s + i * 6 * s,
        st.fade(C.blue, 0.09))
    end
    st.shadow(x, y, w, h, r, 30 * s, 0.35)
    st.rrect(x - 7 * s, y - 7 * s, w + 14 * s, h + 14 * s, r + 7 * s, C.blue)
    st.rrect(x - 4 * s, y - 4 * s, w + 8 * s, h + 8 * s, r + 4 * s, C.white)
  else
    st.shadow(x, y, w, h, r, 18 * s, 0.25)
    st.rrect(x - 3 * s, y - 3 * s, w + 6 * s, h + 6 * s, r + 3 * s, hot and C.blue_hi or st.fade(C.white, 0.8))
  end
  -- the band's height: its label and its line
  local ls = st.px(s, sel and 22 or 19)
  local ss = st.px(s, 14)
  local pad = 12 * s
  local lfont = F.bold_i
  local bh = pad * 2 + st.lh(lfont, ls) + (sub ~= "" and st.lh(F.body, ss) or 0)
  local horizon = y + h * 0.5
  local band_y = y + h - bh
  st.rrect(x, y, w, h, r, fam.sky)
  if inner then
    gfx.rect(x, horizon, w, band_y - horizon, fam.ground)
    -- a showroom's floor in the picture, the car over it
    decor.floor(x + w / 2, band_y - (band_y - horizon) * 0.3, w * 0.46, (band_y - horizon) * 0.22)
    inner(x, y + r, w, band_y - y - r)
  else
    gfx.rect(x, horizon, w, band_y - horizon, fam.ground)
    -- the road: 120..180 of 300 wide at the horizon, the whole width at the tile's foot
    local function road_x(t) return 0.4 * (1 - t), 0.6 + 0.4 * t end
    local tb = (band_y - horizon) / (y + h - horizon)
    local l1, r1 = road_x(tb)
    gfx.poly({ x + w * 0.4, horizon, x + w * 0.6, horizon, x + w * r1, band_y, x + w * l1, band_y }, fam.road)
    -- its middle line's dashes
    local marks = { { 196, 214 }, { 232, 262 }, { 284, 330 }, { 352, 380 } }
    for _, m in ipairs(marks) do
      local a, b = y + h * m[1] / 380, math.min(band_y, y + h * m[2] / 380)
      if b > a then gfx.rect(x + w / 2 - max(1, 2 * s), a, max(2, 4 * s), b - a, st.fade(C.white, 0.85)) end
    end
    gfx.rect(x, horizon, w, max(1, s), st.fade(C.white, 0.6))
    st.disc(x + w * fam.sx, y + h * 120 / 380, 34 * s * (w / (300 * s)), st.fade(fam.sun, 0.85))
  end
  -- the band at the foot
  gfx.rect(x, band_y, w, bh - r, "#F4F8FC")
  st.rrect(x, band_y, w, bh, r, "#F4F8FC")
  gfx.gradient(x, band_y, w, bh * 0.5, "#FFFFFFFF", "#F4F8FC00", true)
  gfx.rect(x, band_y, w, 1, C.white)
  local tx = x + 16 * s
  local tw = w - 32 * s
  local lsz = st.fit_size(lfont, ls, label, tw)
  gfx.text(lfont, lsz, tx, band_y + pad, label, C.ink)
  if sub ~= "" then
    gfx.text(F.body, ss, tx, band_y + pad + st.lh(lfont, ls), st.fit(F.body, ss, sub, tw), C.label)
  end
  if not sel then
    st.rrect(x, y, w, h, r, st.fade(C.sky0, hot and 0.0 or 0.16))
  end
  return bh
end

return decor
