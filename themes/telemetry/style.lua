-- Telemetry's look (design E): machined metal and data screens. Its colours, fonts and shapes, measured on the
-- 1600 x 900 design and scaled by s (sys.screen().s).
local style = {}

style.color = {
  bg = "#0A0B0D",          -- the page, under its hatch
  panel_top = "#16181C",   -- the machined panel's gradient
  panel_bot = "#0E1013",
  panel_hi = "#2D3138",    -- its inner top highlight
  data = "#0C0D10",        -- a data screen (charts, figures)
  grid = "#2A2E34",        -- a chart's lines
  grid2 = "#1E2126",
  line = "#3A3F46",        -- a panel's border
  line2 = "#4A5058",
  edge = "#5B6068",        -- a metal button's border
  edge2 = "#6B717A",
  metal_top = "#3D4148",   -- a metal button's gradient
  metal_bot = "#1B1E22",
  metal2_top = "#41464D",  -- the footer's buttons
  metal3_top = "#2E3238",  -- the panel's sub-tabs
  metal3_bot = "#17191C",
  key_top = "#5A6068",     -- the small - and + keys
  key_bot = "#2A2E34",
  text = "#F1F2F3",
  text2 = "#E3E6E9",
  text3 = "#D5D9DD",
  soft = "#C9CDD1",
  muted = "#B9BEC4",
  dim = "#8C939B",
  dark = "#5B6068",
  label = "#F2C230",       -- the design's yellow labels
  label_hi = "#FFE08A",
  accent = "#D7262E",      -- the design's red (its default accent)
  accent_hi = "#FF6A70",   -- the active tab's border
  accent_lo = "#7A0E14",   -- the active tab's gradient foot
  accent_glow = "#FF5A61",
  accent_deep = "#5A0A0E",
  accent_line = "#5A1A1E", -- the header's thin line under the red one
  accent_bg = "#1A0709",   -- a red data screen (the engine's chart)
  info = "#6FA8FF",        -- blue: on track, the session's line
  info_top = "#2F64C8",
  info_bot = "#183D86",
  good = "#18D16F",        -- green: a gain, the throttle, a personal best
  best = "#B26BFF",        -- purple: the session's best
  warn = "#F2C230",
  bad = "#FF5A4F",
  dash_top = "#3A3E44",    -- the dashboard's arc in the footer
  dash_bot = "#17191C",
  dash_edge = "#5C6169",
  shadow = "#00000080",
}

style.font = {
  title = "fonts/SairaCondensed-ExtraBoldItalic.ttf", -- OPEN rFACTOR, the badge
  cond = "fonts/SairaCondensed-SemiBold.ttf",
  cond_b = "fonts/SairaCondensed-Bold.ttf",            -- tabs, buttons, headings
  cond_x = "fonts/SairaCondensed-ExtraBold.ttf",       -- big headings, the round button
  body = "fonts/SairaSemiCondensed-Regular.ttf",
  medium = "fonts/SairaSemiCondensed-Medium.ttf",
  semi = "fonts/SairaSemiCondensed-SemiBold.ttf",
  bold = "fonts/SairaSemiCondensed-Bold.ttf",
  mono = "fonts/ShareTechMono-Regular.ttf",           -- the figures
}

-- A size of the design (pixels at 900 high) on this screen; never under the 11 px the interface keeps.
function style.px(s, v)
  local p = math.floor(v * s + 0.5)
  if p < 11 then p = 11 end
  return p
end

-- A length of the design (not a text size: may go under 11).
function style.len(s, v)
  return math.max(1, math.floor(v * s + 0.5))
end

-- Share Tech Mono has no Latin Extended-A (Czech): a text it cannot draw is drawn in the body face instead.
local mono_ok = {}
function style.mono_font(text, fallback)
  local f = style.font.mono
  if text == nil or text == "" then return f end
  local ok = mono_ok[text]
  if ok == nil then
    ok = gfx.has(f, text)
    if #text < 64 then mono_ok[text] = ok end
  end
  return ok and f or (fallback or style.font.medium)
end

-- ---- colours ----

local function hex(c)
  local r, g, b, a = c:match("^#(%x%x)(%x%x)(%x%x)(%x?%x?)$")
  return tonumber(r, 16), tonumber(g, 16), tonumber(b, 16), (a ~= "" and tonumber(a, 16) or 255)
end

-- The colour t of the way from a to b (0..1).
function style.mix(a, b, t)
  local r1, g1, b1, a1 = hex(a)
  local r2, g2, b2, a2 = hex(b)
  local function m(u, v) return math.floor(u + (v - u) * t + 0.5) end
  return string.format("#%02X%02X%02X%02X", m(r1, r2), m(g1, g2), m(b1, b2), m(a1, a2))
end

-- ---- shapes ----

-- The points of a rectangle with rounded corners (radii tl, tr, br, bl): a convex polygon for gfx.poly.
function style.round_points(x, y, w, h, tl, tr, br, bl)
  local pts = {}
  local function arc(cx, cy, r, a0)
    if r <= 0.5 then
      pts[#pts + 1] = cx
      pts[#pts + 1] = cy
      return
    end
    -- (gfx.poly takes at most 32 points: 4 corners of at most 8)
    local n = math.max(2, math.min(7, math.floor(r / 4)))
    for i = 0, n do
      local a = a0 + (math.pi / 2) * i / n
      pts[#pts + 1] = cx + math.cos(a) * r
      pts[#pts + 1] = cy + math.sin(a) * r
    end
  end
  local m = math.min(w, h) / 2
  tl, tr, br, bl = math.min(tl or 0, m), math.min(tr or 0, m), math.min(br or 0, m), math.min(bl or 0, m)
  arc(x + tl, y + tl, tl, math.pi)
  arc(x + w - tr, y + tr, tr, -math.pi / 2)
  arc(x + w - br, y + h - br, br, 0)
  arc(x + bl, y + h - bl, bl, math.pi / 2)
  return pts
end

-- A polygon's outline (closed), t pixels.
function style.outline(pts, color, t)
  local n = #pts / 2
  for i = 1, n do
    local j = i % n + 1
    gfx.line(pts[2 * i - 1], pts[2 * i], pts[2 * j - 1], pts[2 * j], t or 1, color)
  end
end

-- An outline of a rectangle, one pixel (or t pixels).
function style.frame(x, y, w, h, color, t)
  t = t or 1
  gfx.rect(x, y, w, t, color)
  gfx.rect(x, y + h - t, w, t, color)
  gfx.rect(x, y, t, h, color)
  gfx.rect(x + w - t, y, t, h, color)
end

-- A vertical gradient in a convex shape given by its left and right edges at the top and the bottom (a trapezoid),
-- in bands: the design's slanted footer buttons.
function style.trap(xl0, xr0, xl1, xr1, y0, y1, top, bottom, bands)
  bands = bands or 6
  for i = 0, bands - 1 do
    local a, b = i / bands, (i + 1) / bands
    local ya, yb = y0 + (y1 - y0) * a, y0 + (y1 - y0) * b
    local la, ra = xl0 + (xl1 - xl0) * a, xr0 + (xr1 - xr0) * a
    local lb, rb = xl0 + (xl1 - xl0) * b, xr0 + (xr1 - xr0) * b
    gfx.poly({ la, ya, ra, ya, rb, yb, lb, yb }, style.mix(top, bottom, (a + b) / 2))
  end
end

-- A rounded rectangle filled with a vertical gradient: the rounded corners solid, the rest a gradient.
function style.round_grad(x, y, w, h, r, top, bottom)
  if r <= 1 then
    gfx.gradient(x, y, w, h, top, bottom, true)
    return
  end
  style.round_vgrad(x, y, w, h, r, r, r, r, top, bottom)
end

-- A rounded rectangle filled with a vertical gradient: the rows within the corners' radii in bands that follow the
-- arcs, the middle in one gradient.
function style.round_vgrad(x, y, w, h, tl, tr, br, bl, top, bottom)
  local m = math.min(w, h) / 2
  tl, tr, br, bl = math.min(tl, m), math.min(tr, m), math.min(br, m), math.min(bl, m)
  local function at(yy) return style.mix(top, bottom, math.max(0, math.min(1, (yy - y) / math.max(h, 1)))) end
  local function inset(r, d) -- the arc's inset at the distance d (0..r) from the corner's straight edge
    if r <= 0 then return 0 end
    local dy = r - d
    return r - math.sqrt(math.max(0, r * r - dy * dy))
  end
  local rt, rb = math.max(tl, tr), math.max(bl, br)
  local band = math.max(2, math.floor(math.max(rt, rb) / 20))
  for yy = y, y + rt - 1, band do
    local d = yy - y + band * 0.5
    local l, r = inset(tl, math.min(d, tl)), inset(tr, math.min(d, tr))
    if d >= tl then l = 0 end
    if d >= tr then r = 0 end
    gfx.rect(x + l, yy, w - l - r, math.min(band, y + rt - yy), at(yy))
  end
  gfx.gradient(x, y + rt, w, h - rt - rb, at(y + rt), at(y + h - rb), true)
  for yy = y + h - rb, y + h - 1, band do
    local d = (y + h) - yy - band * 0.5
    local l, r = inset(bl, math.min(d, bl)), inset(br, math.min(d, br))
    if d >= bl then l = 0 end
    if d >= br then r = 0 end
    gfx.rect(x + l, yy, w - l - r, math.min(band, y + h - yy), at(yy))
  end
end

-- The machined panel of the design: a big rounded top-left corner (big), small ones elsewhere, a gradient, its border
-- and its inner top highlight.
function style.panel(x, y, w, h, big, small, border)
  small = small or 10
  big = math.min(big or small, h * 0.45, w * 0.45)
  local pts = style.round_points(x, y, w, h, big, small, small, small)
  local c = style.color
  style.round_vgrad(x, y, w, h, big, small, small, small, c.panel_top, c.panel_bot)
  -- the inner shadow at its foot
  gfx.gradient(x + small, y + h - math.min(h * 0.12, 30), w - 2 * small, math.min(h * 0.12, 30), "#00000000", "#00000060", true)
  -- the highlight along its top edge
  gfx.rect(x + big, y + 1, w - big - small, 2, c.panel_hi)
  style.outline(pts, border or c.line, 1)
  return pts
end

-- A data screen: the dark inset of the design's charts and figures.
function style.screen(x, y, w, h, r)
  r = r or 6
  local pts = style.round_points(x, y, w, h, r, r, r, r)
  gfx.poly(pts, style.color.data)
  style.outline(pts, style.color.line, 1)
end

-- A metal button: the design's grey gradient, its border; hot (hover, focus) lighter, on (the chosen one) red.
function style.metal(x, y, w, h, hot, on, r)
  local c = style.color
  r = r or 0
  local top, bot, edge = c.metal_top, c.metal_bot, c.edge
  if on then
    top, bot, edge = c.accent, c.accent_lo, c.accent_hi
  elseif hot then
    top, bot, edge = "#4D525A", "#25282D", c.edge2
  end
  style.round_grad(x, y, w, h, r, top, bot)
  if r > 1 then
    style.outline(style.round_points(x, y, w, h, r, r, r, r), edge, 1)
  else
    style.frame(x, y, w, h, edge)
  end
  if not on then gfx.rect(x + 1, y + 1, w - 2, 1, hot and "#6B717A" or "#4A4F57") end
end

-- A tab of the design's rows (rounded top corners): the chosen one red.
function style.tab(x, y, w, h, on, hot)
  local c = style.color
  local r = math.max(2, math.floor(h * 0.1))
  local top, bot, edge = c.metal_top, c.metal_bot, c.edge
  if on then
    top, bot, edge = c.accent, c.accent_lo, c.accent_hi
  elseif hot then
    top, bot, edge = "#4D525A", "#25282D", c.edge2
  end
  local pts = style.round_points(x, y, w, h, r, r, 0, 0)
  style.round_vgrad(x, y, w, h, r, r, 0, 0, top, bot)
  style.outline(pts, edge, 1)
end

-- A sub-tab of a panel (flat): the chosen one dark with a red border.
function style.subtab(x, y, w, h, on, hot)
  local c = style.color
  if on then
    gfx.rect(x, y, w, h, "#14161A")
    style.frame(x, y, w, h, c.accent)
  else
    gfx.gradient(x, y, w, h, hot and "#3A3F46" or c.metal3_top, c.metal3_bot, true)
    style.frame(x, y, w, h, hot and c.edge2 or "#4A4F57")
  end
end

-- The footer's slanted button (clip-path polygon(10% 0, 100% 0, 92% 100%, 0 100%)).
function style.slant(x, y, w, h, hot, on, dis)
  local c = style.color
  local top = on and c.accent or hot and "#555B63" or c.metal2_top
  local bot = on and c.accent_lo or hot and "#25282D" or c.metal_bot
  if dis then top, bot = "#2A2D32", "#17191C" end
  style.trap(x + w * 0.1, x + w, x, x + w * 0.92, y, y + h, top, bot, 8)
  local pts = { x + w * 0.1, y, x + w, y, x + w * 0.92, y + h, x, y + h }
  style.outline(pts, on and c.accent_hi or c.edge, 1)
end

-- A disc (a filled circle) of radius r.
function style.disc(cx, cy, r, color, n)
  n = n or math.max(12, math.min(32, math.floor(r)))
  local pts = {}
  for i = 0, n - 1 do
    local a = 2 * math.pi * i / n
    pts[#pts + 1] = cx + math.cos(a) * r
    pts[#pts + 1] = cy + math.sin(a) * r
  end
  gfx.poly(pts, color)
end

-- The design's round red button (PISTE, COURSE): its ring, its radial gradient, its glow.
function style.round_button(cx, cy, r, hot, dis)
  local c = style.color
  if not dis then
    for i = 4, 1, -1 do style.disc(cx, cy, r + i * r * 0.07, gfx.alpha(c.accent, hot and 0.16 or 0.09)) end
  end
  style.disc(cx, cy, r + r * 0.05, c.metal_bot)           -- the dark ring
  style.disc(cx, cy, r, dis and "#3A3E44" or c.edge2)      -- the metal ring
  local ri = r * 0.9
  local top, mid, deep = c.accent_glow, c.accent, c.accent_deep
  if dis then top, mid, deep = "#5A5F66", "#3A3E44", "#1B1E22" end
  if hot then top = "#FF8A8F" end
  -- radial gradient: circle at 50% 38%, glow -> accent at 45% -> deep red at the rim
  local steps = 10
  for i = 0, steps - 1 do
    local t = i / steps
    local col = t < 0.55 and style.mix(deep, mid, t / 0.55) or style.mix(mid, top, (t - 0.55) / 0.45)
    local rr = ri * (1 - t)
    style.disc(cx, cy - (ri * 0.12) * t, rr, col)
  end
end

-- The arrow of "CONTINUE ▸": a right-pointing triangle.
function style.arrow(x, y, size, color)
  gfx.poly({ x, y, x + size * 0.8, y + size * 0.5, x, y + size }, color)
end

-- The background: the page's black and its fine hatch (images/hatch.png, repeated).
function style.backdrop(x, y, w, h)
  gfx.rect(x, y, w, h, style.color.bg)
  local tw, th = gfx.image_size("images/hatch.png")
  if not tw or tw <= 0 then return end
  gfx.clip(x, y, w, h)
  for ty = y - (y % th), y + h, th do
    for tx = x - (x % tw), x + w, tw do
      gfx.image("images/hatch.png", tx, ty, tw, th)
    end
  end
  gfx.unclip()
end

-- The user's icon of the header (a head and shoulders).
function style.user_icon(x, y, size, color)
  style.disc(x + size / 2, y + size * 0.33, size * 0.2, color)
  local pts = {}
  local n = 12
  for i = 0, n do
    local a = math.pi + math.pi * i / n
    pts[#pts + 1] = x + size / 2 + math.cos(a) * size * 0.4
    pts[#pts + 1] = y + size * 0.97 + math.sin(a) * size * 0.36
  end
  gfx.poly(pts, color)
end

-- The largest size (not over size, not under 11) at which the text fits w.
function style.fit_size(font, size, text, w)
  local sz = size
  while sz > 11 and gfx.measure(font, sz, text) > w do sz = sz - 1 end
  return sz
end

-- A text in a box, vertically centred, cut with "…" if it does not fit.
function style.label(font, size, x, y, w, h, text, color, align)
  if not text or text == "" then return 0 end
  local _, lh = gfx.measure(font, size, "Ag")
  local t = gfx.fit(font, size, text, w)
  return gfx.text(font, size, x, y + (h - lh) / 2, t, color, align or "left", w)
end

-- Spaced capitals as the design's headings ("letter-spacing"): the text in capitals (accents kept).
function style.caps(text)
  return lang.upper(text or "")
end

return style
