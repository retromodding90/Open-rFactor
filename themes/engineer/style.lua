-- Engineer's look: the race engineer's station of the design F (carbon, brushed aluminium, cyan instruments). Its colours,
-- its fonts, the measures of the 1600 x 900 design scaled by s, and the drawing pieces every page uses.
local style = {}

style.color = {
  bg = "#17191C",          -- the carbon's base
  head = "#2A2E33",        -- the brushed aluminium bar
  head_line = "#59606A",
  head_dark = "#0A0B0C",
  panel_top = "#23272D",   -- a panel's gradient (the design's rgba(36,40,46,0.92) over the carbon)
  panel_bot = "#14161A",
  panel_line = "#3A4048",
  panel_hi = "#FFFFFF12",  -- the panel's inner top light
  well = "#0D0E10",        -- an inset cell (rgba(10,11,12,0.5) over a panel)
  well_line = "#30363E",
  grid = "#262A30",
  row_line = "#22262B",
  btn_line = "#4A5059",
  btn_top = "#3A4048",
  btn_bot = "#1E2226",
  btn_hot_top = "#454C55",
  btn_hot_bot = "#262B30",
  text = "#E9EDF1",
  text2 = "#C8CED5",
  muted = "#A9B1BA",
  label = "#8E97A1",
  dim = "#59606A",
  dim2 = "#6F7882",
  accent = "#00C2FF",      -- the design's cyan
  accent_dark = "#0077A8",
  accent_line = "#7FDCFF",
  on_accent = "#031018",
  accent_a18 = "#00C2FF2E",
  accent_a14 = "#00C2FF24",
  accent_a0 = "#00C2FF00",
  good = "#34D27B",
  good_dark = "#0F5132",
  good_text = "#B8F5D3",
  warn = "#FFC24B",
  bad = "#FF5D5D",
  live = "#B3121B",
  best = "#9B5CFF",        -- the session's best (purple)
  blue = "#2F6BFF",
  blue2 = "#2F9BFF",
  teal = "#1FB6D9",
  footer = "#08090AD9",
  footer_line = "#2E3339",
  shade = "#000000A6",     -- behind a dialog
}

style.font = {
  body = "fonts/InterTight-Regular.ttf",
  medium = "fonts/InterTight-Medium.ttf",
  semi = "fonts/InterTight-SemiBold.ttf",
  bold = "fonts/InterTight-Bold.ttf",
  black = "fonts/InterTight-ExtraBold.ttf",
  mono = "fonts/JetBrainsMono-Regular.ttf",
  mono_m = "fonts/JetBrainsMono-Medium.ttf",
  mono_b = "fonts/JetBrainsMono-Bold.ttf",
}

local C, F = style.color, style.font
local s = 1
local vita = false

function style.set_scale(scale, platform)
  s = scale
  vita = platform == "vita"
end

function style.scale()
  return s
end

-- A length of the design (pixels at 900 high) on this screen; at least 1.
function style.px(v)
  local p = math.floor(v * s + 0.5)
  if p < 1 and v > 0 then p = 1 end
  return p
end

-- A font size of the design on this screen, never under the 11 px the interface keeps.
function style.fs(v)
  local p = math.floor(v * s + 0.5)
  if p < 11 then p = 11 end
  return p
end

-- The largest size (not over size, not under 11) at which the text fits w.
function style.fit_size(font, size, text, w)
  local sz = size
  while sz > 11 and gfx.measure(font, sz, text) > w do sz = sz - 1 end
  return sz
end

-- The height of a line of the font at that size.
local lh_cache = {}
function style.line_h(font, size)
  local k = font .. size
  local h = lh_cache[k]
  if not h then
    local _, mh = gfx.measure(font, size, "Ag")
    h = mh
    lh_cache[k] = h
  end
  return h
end

-- A text centred vertically in y .. y + h.
function style.vtext(font, size, x, y, h, text, color, align, w)
  return gfx.text(font, size, x, y + (h - style.line_h(font, size)) / 2, text, color, align, w)
end

-- ---- letter-spaced labels (the design's mono captions: letter-spacing 0.14em) ----

local cw_cache = {}
local function char_w(font, size, ch)
  local k = font .. size .. ch
  local w = cw_cache[k]
  if not w then
    w = gfx.measure(font, size, ch)
    cw_cache[k] = w
  end
  return w
end

-- The width of a spaced text.
function style.spaced_w(font, size, text, em)
  if vita or not em or em == 0 then return (gfx.measure(font, size, text)) end
  local w, n = 0, 0
  for _, c in utf8.codes(text) do
    w = w + char_w(font, size, utf8.char(c))
    n = n + 1
  end
  return w + (n - 1) * size * em
end

-- A text with letters spaced (em of the size between them); the PS Vita draws it plain (fewer draws). Its width.
function style.spaced(font, size, x, y, text, color, em, align, w)
  local tw = style.spaced_w(font, size, text, em)
  if align == "right" then x = (w and x + w or x) - tw elseif align == "center" then x = (w and x + (w - tw) / 2 or x - tw / 2) end
  if vita or not em or em == 0 then
    gfx.text(font, size, x, y, text, color)
    return tw
  end
  local cx = x
  for _, c in utf8.codes(text) do
    local ch = utf8.char(c)
    if ch ~= " " then gfx.text(font, size, cx, y, ch, color) end
    cx = cx + char_w(font, size, ch) + size * em
  end
  return tw
end

-- A section's caption: mono, small, spaced, in capitals (the design's "COURIR", "PNEUS · INTÉRIEUR / ...").
function style.caption(x, y, text, color, size, align, w)
  local fz = style.fs(size or 11)
  return style.spaced(F.mono_m, fz, x, y, lang.upper(text), color or C.label, 0.12, align, w)
end

-- A pair of captions on one line (the left one cut to leave the right one its room).
function style.caption_pair(x, y, w, left, right, lcol, rcol)
  local fz = style.fs(11)
  local rw = 0
  if right and right ~= "" then
    local rt = lang.upper(right)
    rw = math.min(w * 0.45, style.spaced_w(F.mono_m, fz, rt, 0.12))
    if style.spaced_w(F.mono_m, fz, rt, 0.12) <= rw then
      style.spaced(F.mono_m, fz, x + w - rw, y, rt, rcol or C.label, 0.12)
    else
      gfx.text(F.mono_m, fz, x + w, y, gfx.fit(F.mono_m, fz, rt, rw), rcol or C.label, "right")
    end
    rw = rw + style.px(12)
  end
  if left and left ~= "" then style.caption_fit(x, y, left, w - rw, lcol) end
end

-- A caption cut to fit w (spaced when it fits).
function style.caption_fit(x, y, text, w, color, size)
  local fz = style.fs(size or 11)
  local t = lang.upper(text)
  if style.spaced_w(F.mono_m, fz, t, 0.12) <= w then return style.spaced(F.mono_m, fz, x, y, t, color or C.label, 0.12) end
  return gfx.text(F.mono_m, fz, x, y, gfx.fit(F.mono_m, fz, t, w), color or C.label)
end

-- ---- shapes ----

-- The points of a rounded rectangle (radius r), for gfx.poly.
function style.rpoints(x, y, w, h, r)
  r = math.min(r, w / 2, h / 2)
  if r < 1.5 then return { x, y, x + w, y, x + w, y + h, x, y + h } end
  local pts = {}
  local steps = r < 4 and 1 or 3
  local function arc(cx, cy, a0)
    for i = 0, steps do
      local a = math.rad(a0 + 90 * i / steps)
      pts[#pts + 1] = cx + math.cos(a) * r
      pts[#pts + 1] = cy + math.sin(a) * r
    end
  end
  arc(x + w - r, y + r, -90)
  arc(x + w - r, y + h - r, 0)
  arc(x + r, y + h - r, 90)
  arc(x + r, y + r, 180)
  return pts
end

function style.rrect(x, y, w, h, r, color)
  if w <= 0 or h <= 0 then return end
  gfx.poly(style.rpoints(x, y, w, h, r), color)
end

-- A rounded rectangle filled with a vertical gradient (top to bottom): its caps flat, its middle the gradient.
function style.rgrad(x, y, w, h, r, top, bottom)
  if w <= 0 or h <= 0 then return end
  r = math.min(r, w / 2, h / 2)
  if r < 1.5 then
    gfx.gradient(x, y, w, h, top, bottom, true)
    return
  end
  local p = style.rpoints(x, y, w, h, r)
  -- the top cap: the points above y + r, closed on that line; the bottom cap alike
  local tp, bp = {}, {}
  for i = 1, #p, 2 do
    if p[i + 1] <= y + r + 0.01 then tp[#tp + 1] = p[i] tp[#tp + 1] = p[i + 1] end
    if p[i + 1] >= y + h - r - 0.01 then bp[#bp + 1] = p[i] bp[#bp + 1] = p[i + 1] end
  end
  gfx.poly(tp, top)
  gfx.poly(bp, bottom)
  gfx.gradient(x, y + r, w, h - 2 * r, top, bottom, true)
end

-- An outline of a rectangle (t pixels).
function style.frame(x, y, w, h, color, t)
  t = t or 1
  gfx.rect(x, y, w, t, color)
  gfx.rect(x, y + h - t, w, t, color)
  gfx.rect(x, y + t, t, h - 2 * t, color)
  gfx.rect(x + w - t, y + t, t, h - 2 * t, color)
end

-- A rounded outline: the outer shape in the line's colour, then the inside (fill: a colour or {top, bottom}).
function style.rbox(x, y, w, h, r, line, fill)
  style.rrect(x, y, w, h, r, line)
  if type(fill) == "table" then
    style.rgrad(x + 1, y + 1, w - 2, h - 2, math.max(0, r - 1), fill[1], fill[2])
  elseif fill then
    style.rrect(x + 1, y + 1, w - 2, h - 2, math.max(0, r - 1), fill)
  end
end

-- ---- the design's pieces ----

-- The carbon fibre behind everything (its cells scale with the screen), and the vignette.
function style.backdrop(x, y, w, h)
  local tile = 160 * s
  local file = s < 0.8 and "images/carbon_lo.png" or "images/carbon.png"
  gfx.rect(x, y, w, h, C.bg)
  for ty = y, y + h, tile do
    for tx = x, x + w, tile do
      gfx.image(file, math.floor(tx), math.floor(ty), math.ceil(tile) + 1, math.ceil(tile) + 1)
    end
  end
end

function style.vignette(x, y, w, h)
  gfx.image("images/vignette.png", x, y, w, h)
end

-- The brushed aluminium bar (the header): its lines under it.
function style.brushed(x, y, w, h)
  gfx.rect(x, y, w, h, C.head)
  gfx.image("images/brushed.png", x, y, w, h, "#FFFFFFB0")
  gfx.rect(x, y + h - 1, w, 1, C.head_line)
  gfx.rect(x, y + h, w, 1, C.head_dark)
end

-- A panel of the station: rounded, its border, its gradient, the light along its top.
function style.panel(x, y, w, h, opts)
  local r = style.px(6)
  if opts and opts.shadow then
    style.rrect(x - 1, y + style.px(4), w + 2, h + style.px(6), r + 2, "#00000040")
  end
  style.rbox(x, y, w, h, r, (opts and opts.line) or C.panel_line, { C.panel_top, C.panel_bot })
  gfx.rect(x + r, y + 1, w - 2 * r, 1, C.panel_hi)
end

-- An inset cell (the design's small value boxes).
function style.well(x, y, w, h, line)
  style.rbox(x, y, w, h, style.px(4), line or C.well_line, C.well)
end

-- A chip of the header: a bordered pill with its text.
function style.chip(x, y, h, text, opts)
  opts = opts or {}
  local fz = style.fs(opts.size or 13)
  local font = opts.font or F.medium
  local pad = style.px(12)
  local dot = opts.dot and style.px(15) or 0
  local w = gfx.measure(font, fz, text) + 2 * pad + dot
  if opts.max_w and w > opts.max_w then
    text = gfx.fit(font, fz, text, opts.max_w - 2 * pad - dot)
    w = opts.max_w
  end
  if opts.right then x = x - w end
  style.rbox(x, y, w, h, style.px(4), C.btn_line, "#0E0F11")
  if opts.dot then
    local d = style.px(7)
    gfx.rect(x + pad - 1, y + (h - d) / 2 - 1, d + 2, d + 2, gfx.alpha(opts.dot, 0.35))
    style.rrect(x + pad, y + (h - d) / 2, d, d, d / 2, opts.dot)
  end
  style.vtext(font, fz, x + pad + dot, y, h, text, opts.color or C.text)
  return w
end

-- A key's cap (the design's "ENTRÉE", "1"): mono in a thin box.
function style.keycap(x, y, text, color, line, size, right)
  local fz = style.fs(size or 11)
  local tw = gfx.measure(F.mono_m, fz, text)
  local w = tw + style.px(12)
  local h = style.line_h(F.mono_m, fz) + style.px(4)
  if right then x = x - w end
  style.frame(x, y, w, h, line or C.btn_line)
  gfx.text(F.mono_m, fz, x + style.px(6), y + style.px(2), text, color or C.label)
  return w, h
end

-- An icon of the theme (images/icons), tinted.
function style.icon(name, x, y, size, color)
  gfx.image("images/icons/" .. name .. ".png", math.floor(x + 0.5), math.floor(y + 0.5), size, size, color or C.text)
end

-- A button of the station: the brushed metal one (gradient, border), lit when hot, the accent when focused or on.
function style.button(x, y, w, h, label, st)
  st = st or {}
  local r = style.px(st.r or 4)
  local line = st.on and C.accent or st.focus and C.accent_line or C.btn_line
  if st.disabled then
    style.rbox(x, y, w, h, r, C.well_line, "#16181B")
  elseif st.on then
    style.rbox(x, y, w, h, r, line, C.accent_a18)
    style.rrect(x + 1, y + 1, w - 2, h - 2, r, "#0B2A36")
  else
    style.rbox(x, y, w, h, r, line, st.hot and { C.btn_hot_top, C.btn_hot_bot } or { C.btn_top, C.btn_bot })
  end
  if label and label ~= "" then
    local font = st.on and F.bold or (st.font or F.medium)
    local fz = style.fit_size(font, style.fs(st.size or 14), label, w - 2 * style.px(8))
    local t = gfx.fit(font, fz, label, w - 2 * style.px(6))
    style.vtext(font, fz, x, y, h, t, st.disabled and C.dim or C.text, st.align or "center", w)
  end
end

-- The design's primary button ("Prendre la piste", "Conduire"): the cyan gradient, its light, its label and its key.
function style.primary(x, y, w, h, label, key, st)
  st = st or {}
  local r = style.px(6)
  if not st.disabled then
    style.rrect(x - style.px(2), y + style.px(4), w + style.px(4), h + style.px(4), r + 2, "#00C2FF1A")
  end
  style.rbox(x, y, w, h, r, st.disabled and C.btn_line or C.accent_line,
    st.disabled and { C.btn_top, C.btn_bot } or (st.hot and { "#3DD3FF", "#0A86BA" } or { C.accent, C.accent_dark }))
  gfx.rect(x + r, y + 1, w - 2 * r, 1, "#FFFFFF66")
  local pad = style.px(20)
  local kw = 0
  if key and key ~= "" and w > style.px(200) then
    local fz = style.fs(12)
    kw = gfx.measure(F.mono_m, fz, key) + style.px(16)
    local kh = style.line_h(F.mono_m, fz) + style.px(4)
    local kx, ky = x + w - pad - kw, y + (h - kh) / 2
    style.frame(kx, ky, kw, kh, st.disabled and C.btn_line or "#03101880")
    gfx.text(F.mono_m, fz, kx + style.px(8), ky + style.px(2), key, st.disabled and C.dim or C.on_accent)
    kw = kw + style.px(12)
  end
  local font = F.black
  local avail = w - 2 * pad - kw
  local fz = style.fit_size(font, style.fs(st.size or 22), label, avail)
  style.vtext(font, fz, x + pad, y, h, gfx.fit(font, fz, label, avail), st.disabled and C.dim or C.on_accent)
end

-- A tab of the bar (the design's "Moniteur | Garage | Chronos | Télémétrie"): its light from below and its line when on.
function style.tab(x, y, w, h, label, on, hot)
  if on then
    gfx.gradient(x, y, w, h, C.accent_a0, C.accent_a14, true)
    gfx.rect(x, y + h - style.px(2), w, style.px(2), C.accent)
  elseif hot then
    gfx.rect(x, y, w, h, "#FFFFFF0D")
  end
  local font = on and F.bold or F.semi
  local fz = style.fit_size(font, style.fs(14), label, w - style.px(12))
  style.vtext(font, fz, x, y, h, gfx.fit(font, fz, label, w - style.px(6)), on and C.text or C.muted, "center", w)
end

-- A bar of a value (0..1) in the design's way: its track, its fill in the accent, a white end.
function style.bar(x, y, w, h, f, color, ticks)
  f = math.max(0, math.min(1, f or 0))
  gfx.rect(x, y, w, h, "#1E2226")
  if ticks then
    for i = 1, 9 do gfx.rect(x + w * i / 10, y, 1, h, "#4A505966") end
  end
  if f > 0 then
    gfx.gradient(x, y, w * f, h, "#00C2FF40", color or C.accent, false)
    gfx.rect(x + w * f - style.px(2), y, style.px(2), h, "#FFFFFF")
  end
end

-- The design's tyre temperature scale (60 blue, 85 green, 110 red): the colour of a temperature.
local heat_stops = { { 60, 47, 107, 255 }, { 72, 31, 182, 217 }, { 85, 52, 210, 123 }, { 97, 255, 194, 75 }, { 110, 255, 93, 93 } }
function style.heat(t)
  local a, b = heat_stops[1], heat_stops[#heat_stops]
  if t <= a[1] then return gfx.rgba(a[2], a[3], a[4]) end
  if t >= b[1] then return gfx.rgba(b[2], b[3], b[4]) end
  for i = 1, #heat_stops - 1 do
    local p, q = heat_stops[i], heat_stops[i + 1]
    if t >= p[1] and t <= q[1] then
      local k = (t - p[1]) / (q[1] - p[1])
      return gfx.rgba(p[2] + (q[2] - p[2]) * k, p[3] + (q[3] - p[3]) * k, p[4] + (q[4] - p[4]) * k)
    end
  end
  return gfx.rgba(b[2], b[3], b[4])
end

return style
