-- Retro 98's look: a late-nineties racing game. A clear sky, frosted glass panels, silver pill buttons, a blue glossy
-- button for the one thing to do, big italic titles (Titillium Web). Its colours, fonts and drawing pieces, every measure
-- of the 1600 x 900 design scaled by s (sys.screen().s). Everything is drawn with the interface's shapes (gfx.rect,
-- gfx.gradient, gfx.poly, gfx.line): the theme ships no picture.
local style = {}

style.color = {
  ink = "#0B2545",        -- the text
  ink2 = "#23405F",       -- a second text
  label = "#3E5C7E",      -- the small capitals of a label
  blue = "#1B5FA8",       -- the accent
  blue_hi = "#5AA6F0",
  blue_lo = "#134A86",
  blue_edge = "#0F4C8A",
  glow = "#9CD0FF",
  red = "#D7263D",
  amber = "#E08A1E",
  green = "#2E9E5B",
  purple = "#7B3FC4",     -- the session's best lap
  sky0 = "#EAF2FA",       -- the sky, top to bottom
  sky1 = "#C9DBEC",
  sky2 = "#9DB9D6",
  rule = "#D6E2EE",       -- a row's line
  edge = "#B6C9DC",       -- a panel's inner line
  chrome_edge = "#9FB5CA",-- a silver button's border
  sep = "#7F9DBD",
  well = "#DCE6F0",       -- a bar's empty part
  field = "#F4F8FC",      -- a field, a table's background
  glass = "#FFFFFFBD",    -- a panel: white at 74 %
  white = "#FFFFFF",
  dim = "#8EA3B8",        -- a disabled text
  night = "#0B2545C7",    -- the dark pill (78 %)
  night_text = "#DCE8F4",
}

style.font = {
  light = "fonts/TitilliumWeb-Light.ttf",
  light_i = "fonts/TitilliumWeb-LightItalic.ttf",
  body = "fonts/TitilliumWeb-Regular.ttf",
  semi = "fonts/TitilliumWeb-SemiBold.ttf",
  bold = "fonts/TitilliumWeb-Bold.ttf",
  semi_i = "fonts/TitilliumWeb-SemiBoldItalic.ttf",
  bold_i = "fonts/TitilliumWeb-BoldItalic.ttf",
}

local C, F = style.color, style.font
local floor, sqrt, sin, cos, pi, min, max = math.floor, math.sqrt, math.sin, math.cos, math.pi, math.min, math.max

-- A size of the design (pixels at 900 high) on this screen. A text's size under 11 is drawn at 11 by the interface
-- (gfx.text, gfx.measure and gfx.fit alike): lists scroll rather than shrink.
function style.px(s, v)
  return floor(v * s + 0.5)
end

-- A length of the design (not a text: it may go under 11).
function style.len(s, v)
  return floor(v * s + 0.5)
end

-- ---- colours ----

local parsed = {}
local function parse(c)
  local p = parsed[c]
  if p then return p end
  local h = c:gsub("#", "")
  p = { tonumber(h:sub(1, 2), 16), tonumber(h:sub(3, 4), 16), tonumber(h:sub(5, 6), 16), #h >= 8 and tonumber(h:sub(7, 8), 16) or 255 }
  parsed[c] = p
  return p
end

-- The colour between a and b (t 0..1), as "#RRGGBBAA".
function style.mix(a, b, t)
  local p, q = parse(a), parse(b)
  if t <= 0 then t = 0 elseif t >= 1 then t = 1 end
  return string.format("#%02X%02X%02X%02X", floor(p[1] + (q[1] - p[1]) * t + 0.5), floor(p[2] + (q[2] - p[2]) * t + 0.5),
    floor(p[3] + (q[3] - p[3]) * t + 0.5), floor(p[4] + (q[4] - p[4]) * t + 0.5))
end

-- A colour with its alpha times a.
function style.fade(c, a)
  local p = parse(c)
  return string.format("#%02X%02X%02X%02X", p[1], p[2], p[3], floor(p[4] * max(0, min(1, a)) + 0.5))
end

-- The colour of stops {{t, colour}, ...} at t.
local function at_stops(stops, t)
  if t <= stops[1][1] then return stops[1][2] end
  for i = 2, #stops do
    if t <= stops[i][1] then
      local a, b = stops[i - 1], stops[i]
      return style.mix(a[2], b[2], (t - a[1]) / math.max(1e-6, b[1] - a[1]))
    end
  end
  return stops[#stops][2]
end
style.at_stops = at_stops

-- ---- shapes ----

-- The points of a rounded rectangle (corners of radius r), clockwise from the top right corner: a convex polygon.
local function rr_points(x, y, w, h, r)
  local n = r < 5 and 2 or r < 14 and 4 or 6
  local pts = {}
  local function arc(cx, cy, a0)
    for i = 0, n do
      local a = a0 + (pi / 2) * i / n
      pts[#pts + 1] = cx + cos(a) * r
      pts[#pts + 1] = cy + sin(a) * r
    end
  end
  arc(x + w - r, y + r, -pi / 2)
  arc(x + w - r, y + h - r, 0)
  arc(x + r, y + h - r, pi / 2)
  arc(x + r, y + r, pi)
  return pts
end

-- A rounded rectangle of one colour.
function style.rrect(x, y, w, h, r, color)
  if w <= 0 or h <= 0 then return end
  r = min(r or 0, w / 2, h / 2)
  if r < 1 then gfx.rect(x, y, w, h, color) return end
  gfx.poly(rr_points(x, y, w, h, r), color)
end

-- A circle (a disc) of one colour.
function style.disc(cx, cy, r, color)
  if r <= 0 then return end
  local n = r < 6 and 10 or r < 30 and 18 or 30
  local pts = {}
  for i = 0, n - 1 do
    local a = 2 * pi * i / n
    pts[#pts + 1] = cx + cos(a) * r
    pts[#pts + 1] = cy + sin(a) * r
  end
  gfx.poly(pts, color)
end

-- A ring (the outline of a circle), t pixels wide.
function style.ring(cx, cy, r, color, t)
  local n = r < 30 and 24 or 64
  local px0, py0 = cx + r, cy
  for i = 1, n do
    local a = 2 * pi * i / n
    local x1, y1 = cx + cos(a) * r, cy + sin(a) * r
    gfx.line(px0, py0, x1, y1, t or 1, color)
    px0, py0 = x1, y1
  end
end

-- The outline of a rounded rectangle, t pixels wide.
function style.rline(x, y, w, h, r, color, t)
  t = t or 1
  r = min(r or 0, w / 2, h / 2)
  if r < 1 then
    gfx.rect(x, y, w, t, color)
    gfx.rect(x, y + h - t, w, t, color)
    gfx.rect(x, y + t, t, h - 2 * t, color)
    gfx.rect(x + w - t, y + t, t, h - 2 * t, color)
    return
  end
  local o = t / 2
  local pts = rr_points(x + o, y + o, w - t, h - t, max(0.5, r - o))
  local n = #pts // 2
  for i = 1, n do
    local j = i % n + 1
    gfx.line(pts[2 * i - 1], pts[2 * i], pts[2 * j - 1], pts[2 * j], t, color)
  end
end

-- A fraction on a grid of eighths.
local function q8(v)
  return floor(v * 8 + 0.5) / 8
end

-- A rounded rectangle filled with a vertical gradient: stops {{0, top}, ..., {1, bottom}}. Its middle is the
-- interface's gradient; its rounded ends are cut in slices along the corners' arcs.
function style.vfill(x, y, w, h, r, stops)
  if w <= 0 or h <= 0 then return end
  r = min(r or 0, w / 2, h / 2)
  -- the straight middle, one gradient between each two stops
  local y0, y1 = y + r, y + h - r
  if y1 - y0 > 0.5 then
    local cuts = { y0 }
    for _, s in ipairs(stops) do
      local sy = y + s[1] * h
      if sy > y0 and sy < y1 then cuts[#cuts + 1] = sy end
    end
    cuts[#cuts + 1] = y1
    for i = 1, #cuts - 1 do
      local a, b = cuts[i], cuts[i + 1]
      if b - a > 0.25 then
        -- the ends' colours on a grid of eighths: the interface keeps 48 gradients, one per pair of colours, and a
        -- pair it has not made costs a texture's upload; pills of every height would otherwise each want their own
        gfx.gradient(x, a, w, b - a, at_stops(stops, q8((a - y) / h)), at_stops(stops, q8((b - y) / h)), true)
      end
    end
  end
  if r < 1 then return end
  -- the ends: slices between angles of the corners' arcs (an inset dx at a height)
  local n = r < 6 and 2 or r < 16 and 4 or 6
  local function slice(ya, da, yb, db)
    local t = ((ya + yb) / 2 - y) / h
    gfx.poly({ x + da, ya, x + w - da, ya, x + w - db, yb, x + db, yb }, at_stops(stops, t))
  end
  for i = 0, n - 1 do
    local a0, a1 = (pi / 2) * i / n, (pi / 2) * (i + 1) / n
    -- the top: from the top (angle 0) down to the side (pi / 2)
    local ya, yb = y + r - r * cos(a0), y + r - r * cos(a1)
    local da, db = r - r * sin(a0), r - r * sin(a1)
    slice(ya, da, yb, db)
    -- the bottom, mirrored
    local za, zb = y + h - r + r * cos(a1), y + h - r + r * cos(a0)
    slice(za, db, zb, da)
  end
end

-- A soft shadow under a rounded rectangle (the design's box-shadow): rings of a faint ink, lower and wider.
style.light = false -- the PS Vita: lighter shadows (main.lua sets it from sys.screen().platform)
function style.shadow(x, y, w, h, r, depth, strength)
  depth = depth or 10
  local steps = style.light and 2 or 4
  local a = (strength or 0.2) / steps
  for i = steps, 1, -1 do
    local g = depth * i / steps
    style.rrect(x - g * 0.5, y + g * 0.45, w + g, h + g * 0.3, (r or 0) + g * 0.5, style.fade(C.ink, a * 0.5))
  end
end

-- ---- the design's pieces ----

-- A frosted glass panel: its shadow, white at 74 %, a white edge and a blue-grey line inside its foot.
function style.glass(x, y, w, h, r, s)
  r = r or 10
  style.shadow(x, y, w, h, r, 22 * (s or 1), 0.2)
  style.rrect(x, y, w, h, r, C.glass)
  style.rline(x, y, w, h, r, C.white, 1)
  gfx.rect(x + r, y + h - 2, w - 2 * r, 1, C.edge)
end

-- The stops of the pill buttons.
style.stops = {
  chrome = { { 0, "#FFFFFF" }, { 1, "#D7E0EA" } },
  chrome_hot = { { 0, "#FFFFFF" }, { 1, "#C2D5EA" } },
  chrome_down = { { 0, "#D7E0EA" }, { 1, "#FFFFFF" } },
  primary = { { 0, C.blue_hi }, { 0.55, C.blue }, { 1, C.blue_lo } },
  primary_hot = { { 0, "#7DBBF5" }, { 0.55, "#2A72C0" }, { 1, "#1A5799" } },
  selected = { { 0, C.blue_hi }, { 1, C.blue } },
  disabled = { { 0, "#F1F4F8" }, { 1, "#E2E8EF" } },
  field = { { 0, "#EEF3F8" }, { 1, "#FFFFFF" } },
}

-- A pill (the design's buttons): kind "chrome" (silver), "primary" (the blue one to press), "selected" (a chosen tab
-- or row), "disabled"; hot: under the pointer or the pad's focus.
function style.pill(x, y, w, h, kind, hot, r)
  r = r or h / 2
  local edge = C.chrome_edge
  local stops = style.stops.chrome
  if kind == "primary" then
    edge, stops = C.blue_edge, hot and style.stops.primary_hot or style.stops.primary
  elseif kind == "selected" then
    edge, stops = C.blue_edge, style.stops.selected
  elseif kind == "disabled" then
    edge, stops = "#C9D3DE", style.stops.disabled
  elseif hot then
    edge, stops = C.blue, style.stops.chrome_hot
  end
  if kind ~= "disabled" then style.shadow(x, y, w, h, r, kind == "primary" and 8 or 4, kind == "primary" and 0.35 or 0.18) end
  style.rrect(x, y, w, h, r, edge)
  style.vfill(x + 1, y + 1, w - 2, h - 2, max(0, r - 1), stops)
  -- the gloss: a light band over the upper half (the design's inset white line)
  if kind == "primary" or kind == "selected" then
    style.rrect(x + r * 0.5, y + 2, w - r, max(1, (h - 4) * 0.42), max(0, (h - 4) * 0.21), "#FFFFFF2E")
  else
    gfx.rect(x + r * 0.7, y + 1, w - r * 1.4, 1, "#FFFFFFFF")
  end
  if hot and kind ~= "primary" and kind ~= "disabled" then
    style.rline(x - 2, y - 2, w + 4, h + 4, r + 2, style.fade(C.blue_hi, 0.55), 2)
  end
end

-- The text colour on a pill of that kind.
function style.pill_text(kind)
  if kind == "primary" or kind == "selected" then return C.white end
  if kind == "disabled" then return C.dim end
  return C.ink
end

-- A round chrome button (the spinners' arrows, the liveries' numbers).
function style.knob(cx, cy, r, kind, hot)
  style.pill(cx - r, cy - r, 2 * r, 2 * r, kind or "chrome", hot, r)
end

-- A left (dir -1) or right (+1) arrow head, centred on cx, cy.
function style.arrow(cx, cy, size, dir, color)
  local h = size * 0.5
  if dir < 0 then
    gfx.poly({ cx + h * 0.5, cy - h, cx + h * 0.5, cy + h, cx - h * 0.6, cy }, color)
  else
    gfx.poly({ cx - h * 0.5, cy - h, cx + h * 0.6, cy, cx - h * 0.5, cy + h }, color)
  end
end

-- An up (dir -1) or down (+1) arrow head.
function style.varrow(cx, cy, size, dir, color)
  local h = size * 0.5
  if dir < 0 then
    gfx.poly({ cx - h, cy + h * 0.5, cx, cy - h * 0.6, cx + h, cy + h * 0.5 }, color)
  else
    gfx.poly({ cx - h, cy - h * 0.5, cx + h, cy - h * 0.5, cx, cy + h * 0.6 }, color)
  end
end

-- A LED (the check boxes, the upgrades' dots): lit blue with its glow, or an empty socket.
function style.led(cx, cy, r, on, color)
  if on then
    style.disc(cx, cy, r + 2, style.fade(color or C.blue, 0.25))
    style.disc(cx, cy, r, color or C.blue)
    style.disc(cx - r * 0.25, cy - r * 0.25, r * 0.55, style.fade(C.glow, 0.85))
    style.disc(cx - r * 0.35, cy - r * 0.38, r * 0.22, "#FFFFFFCC")
  else
    style.disc(cx, cy, r, "#B9C9DA")
    style.disc(cx, cy + r * 0.12, r * 0.86, C.well)
  end
end

-- A bar (the design's gauges): its well, its fill to share (0..1) in a gradient from the glow to the colour.
function style.bar(x, y, w, h, share, color)
  style.rrect(x, y, w, h, h / 2, "#C3D2E1")
  style.rrect(x, y + 1, w, h - 1, h / 2, C.well)
  share = max(0, min(1, share or 0))
  if share > 0 then
    local fw = max(h, w * share)
    style.vfill(x, y, fw, h, h / 2, { { 0, C.glow }, { 1, color or C.blue } })
  end
end

-- ---- text ----

-- The line's height of a font at a size.
local lh_cache = {}
function style.lh(font, size)
  local k = font .. size
  local v = lh_cache[k]
  if not v then
    local _, h = gfx.measure(font, size, "Ag")
    v = h
    lh_cache[k] = v
  end
  return v
end

-- A text centred in the height h from y.
function style.vtext(font, size, x, y, h, text, color, align, w)
  return gfx.text(font, size, x, y + (h - style.lh(font, size)) / 2, text, color, align, w)
end

-- The largest size (not over size, not under 11) at which the text fits w.
function style.fit_size(font, size, text, w)
  local sz = floor(size)
  while sz > 11 and gfx.measure(font, sz, text) > w do sz = sz - 1 end
  return sz
end

-- A text cut with "…" to fit w (the interface's fit).
function style.fit(font, size, text, w)
  if w <= 0 then return "" end
  return gfx.fit(font, size, text or "", w)
end

-- Spaced capitals (the design's letter-spacing): each character placed by hand, track pixels apart.
local spaced_cache = {}
local spaced_n = 0
function style.spaced(font, size, x, y, text, color, track, align, w)
  text = text or ""
  local key = font .. "|" .. size .. "|" .. track .. "|" .. text
  local c = spaced_cache[key]
  if not c then
    c = { chars = {}, xs = {}, w = 0 }
    local cx = 0
    for _, code in utf8.codes(text) do
      local ch = utf8.char(code)
      c.chars[#c.chars + 1] = ch
      c.xs[#c.xs + 1] = cx
      cx = cx + gfx.measure(font, size, ch) + track
    end
    c.w = max(0, cx - track)
    spaced_n = spaced_n + 1
    if spaced_n > 400 then spaced_cache = {} spaced_n = 0 end
    spaced_cache[key] = c
  end
  local ox = x
  if align == "center" and w then ox = x + (w - c.w) / 2 elseif align == "right" then ox = (w and x + w or x) - c.w end
  for i, ch in ipairs(c.chars) do
    gfx.text(font, size, ox + c.xs[i], y, ch, color)
  end
  return c.w
end

-- The width of spaced capitals.
function style.spaced_w(font, size, text, track)
  local w, n = 0, 0
  for _, code in utf8.codes(text or "") do
    w = w + gfx.measure(font, size, utf8.char(code))
    n = n + 1
  end
  return w + max(0, n - 1) * track
end

-- A label of the design: light spaced capitals in the label colour.
function style.label(s, text, x, y, size, color, align, w)
  size = size or 13
  local sz = style.px(s, size)
  return style.spaced(F.semi, sz, x, y, lang.upper(text or ""), color or C.label, max(1, sz * 0.2), align, w)
end

-- A whole number for "%d" from any number (rounded; 0 for nil, NaN or an infinity).
function style.int(v)
  v = tonumber(v) or 0
  if v ~= v or v == math.huge or v == -math.huge then return 0 end
  return math.tointeger(math.floor(v + 0.5)) or 0
end

-- A lap time in the late nineties' television way: 1'12"384 ("" for none).
function style.laptime(sec)
  if not sec or sec ~= sec or sec <= 0 or sec == math.huge then return "" end
  local t = game.laptime(sec)
  local m, ss, ms = t:match("^(%d+):(%d+)%.(%d+)$")
  if m then return m .. "'" .. ss .. "\"" .. ms end
  return t
end

-- A gap in seconds: +4"506 (or the laps behind).
function style.gap(sec, laps_down)
  if laps_down and laps_down > 0 then
    return "+" .. laps_down .. " " .. (laps_down == 1 and lang.t("lap", "lap") or lang.t("laps", "laps"))
  end
  if not sec or sec ~= sec or sec <= 0 or sec == math.huge then return "" end
  local m = style.int(floor(sec / 60))
  local r = sec - m * 60
  if m > 0 then return (string.format("+%d'%06.3f", m, r):gsub("%.", "\"")) end
  return (string.format("+%.3f", r):gsub("%.", "\""))
end

return style
