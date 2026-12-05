-- Timing Board's look (design C): a race control's timing wall. Black panels with a hairline border, an amber accent,
-- every figure in a monospaced face, the titles in Chakra Petch. The measures are those of the 1600 x 900 design, all
-- scaled by s (sys.screen().s); no text is ever drawn under 11 px.
local style = {}

style.color = {
  bg = "#050607",        -- the wall behind everything
  panel = "#0D1013",     -- a tile, a panel
  panel2 = "#0A0C0E",    -- a panel inside a panel (a table's body)
  line = "#1E2329",      -- the hairline borders
  line2 = "#2A3038",     -- a stronger line (a track's outline, a scale)
  row = "#15191D",       -- a table's stripe, a bar's empty part
  me = "#171B20",        -- your row
  hover = "#1A2027",     -- under the pointer
  text = "#E6E8EA",
  muted = "#A3AAB2",
  dim = "#5B636C",
  accent = "#FFB000",    -- design C's amber (its default accent)
  accent_hot = "#FFC94D",
  ink = "#050607",       -- text on the accent
  cyan = "#3FD0E8",      -- the second colour: bars, outlines, the dry track
  best = "#C9A0FF",      -- the session's best (purple)
  pb = "#7CFC9A",        -- a personal best (green)
  bad = "#FF5A5F",       -- a slower sector, a warning
  warn = "#FFB000",
}

style.font = {
  head = "fonts/ChakraPetch-Bold.ttf",       -- titles, the big buttons
  head_s = "fonts/ChakraPetch-SemiBold.ttf", -- tabs, smaller buttons
  sans = "fonts/IBMPlexSans-Regular.ttf",
  sans_m = "fonts/IBMPlexSans-Medium.ttf",
  sans_s = "fonts/IBMPlexSans-SemiBold.ttf", -- the drivers' names
  mono = "fonts/IBMPlexMono-Regular.ttf",    -- every figure, every label
  mono_m = "fonts/IBMPlexMono-Medium.ttf",
  mono_s = "fonts/IBMPlexMono-SemiBold.ttf",
}

local scr = { s = 1, w = 1600, h = 900 }

function style.set_screen(screen)
  scr = screen
end

-- A size of the design (pixels at 900 high) on this screen; never under the 11 px of the interface for a text.
function style.px(v)
  return math.floor(v * scr.s + 0.5)
end

function style.fs(v)
  local p = math.floor(v * scr.s + 0.5)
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
  local v = lh_cache[k]
  if not v then
    local _, h = gfx.measure(font, size, "Ag")
    v = h
    lh_cache[k] = v
  end
  return v
end

-- A text vertically centred in y .. y + h, cut with "…" to w.
function style.text_mid(font, size, x, y, w, h, text, color, align)
  local t = gfx.fit(font, size, text or "", w)
  gfx.text(font, size, x, y + (h - style.line_h(font, size)) / 2, t, color, align or "left", w)
end

-- An outline, one pixel (or t).
function style.frame(x, y, w, h, color, t)
  t = t or 1
  gfx.rect(x, y, w, t, color)
  gfx.rect(x, y + h - t, w, t, color)
  gfx.rect(x, y, t, h, color)
  gfx.rect(x + w - t, y, t, h, color)
end

-- A tile of the board: the panel and its hairline (design C's "background #0D1013; border 1px #1E2329").
function style.tile(x, y, w, h, bg, border)
  gfx.rect(x, y, w, h, bg or style.color.panel)
  style.frame(x, y, w, h, border or style.color.line)
end

-- A label of the board: monospaced, muted, in capitals ("VOITURE", "MEILLEUR").
function style.label(x, y, text, size, color, w)
  local fs = style.fs(size or 13)
  local t = lang.upper(text or "")
  if w then t = gfx.fit(style.font.mono, fs, t, w) end
  return gfx.text(style.font.mono, fs, x, y, t, color or style.color.muted)
end

-- A bar (a gauge, a gap): the empty part, then the share in colour.
function style.bar(x, y, w, h, share, color, empty)
  gfx.rect(x, y, w, h, empty or style.color.row)
  if share and share > 0 then gfx.rect(x, y, math.max(1, w * math.min(1, share)), h, color or style.color.cyan) end
end

-- A small triangle: right (dir 1), left (-1), down (2), up (-2).
function style.arrow(x, y, size, color, dir)
  dir = dir or 1
  if dir == 1 then
    gfx.poly({ x, y, x + size, y + size * 0.5, x, y + size }, color)
  elseif dir == -1 then
    gfx.poly({ x + size, y, x + size, y + size, x, y + size * 0.5 }, color)
  elseif dir == 2 then
    gfx.poly({ x, y, x + size, y, x + size * 0.5, y + size }, color)
  else
    gfx.poly({ x + size * 0.5, y, x + size, y + size, x, y + size }, color)
  end
end

-- "m:ss.mmm" or the board's dash.
function style.lap(t)
  if not t or t <= 0 then return "—" end
  return game.laptime(t)
end

-- A sector or a gap: "ss.mmm" (or "m:ss.mmm" over a minute).
function style.secs(t)
  if not t or t <= 0 then return "—" end
  if t >= 60 then return game.laptime(t) end
  return string.format("%.3f", t)
end

return style
