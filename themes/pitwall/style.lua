-- Pit Wall's look (design A): its colours, fonts and the measures of the 1600 x 900 design, all scaled by s.
local style = {}

style.color = {
  bg = "#0E0F11",        -- the page
  panel = "#101215",     -- the side panels
  panel2 = "#131518",    -- the header and the footer
  card = "#17191C",      -- a card (the next session)
  field = "#1C1F23",     -- a button, a field
  line = "#2A2D31",      -- the borders
  line2 = "#3A3F46",
  text = "#ECEDEE",
  text2 = "#C9CDD1",
  muted = "#9BA1A6",
  dim = "#5B6168",
  accent = "#FF6A13",    -- design A's orange
  accent_dark = "#0E0F11",
  hover = "#24282D",
  best = "#B26BFF",      -- the session's best lap (purple)
  pb = "#3DDC84",        -- a personal best (green)
  you = "#FF6A13",
  warn = "#FFB020",
  bad = "#FF5A4F",
}

style.font = {
  body = "fonts/Barlow-Regular.ttf",
  medium = "fonts/Barlow-Medium.ttf",
  semi = "fonts/Barlow-SemiBold.ttf",
  cond = "fonts/BarlowCondensed-SemiBold.ttf",
  cond_m = "fonts/BarlowCondensed-Medium.ttf",
  cond_b = "fonts/BarlowCondensed-Bold.ttf",
  mono = "fonts/JetBrainsMono-Medium.ttf",
  mono_b = "fonts/JetBrainsMono-Bold.ttf",
}

-- A size of the design (pixels at 900 high) on this screen (a text is never drawn under 11 px: the API keeps it).
function style.px(s, v)
  local p = math.floor(v * s + 0.5)
  if p < 1 and v > 0 then p = 1 end
  return p
end

-- A rectangle with its corners cut: tl, tr, br, bl the cuts (pixels), as the design's clip-paths.
function style.cut(x, y, w, h, color, tl, tr, br, bl)
  tl, tr, br, bl = tl or 0, tr or 0, br or 0, bl or 0
  gfx.poly({ x + tl, y, x + w - tr, y, x + w, y + tr, x + w, y + h - br, x + w - br, y + h, x + bl, y + h, x, y + h - bl, x, y + tl }, color)
end

-- An outline of a rectangle, one pixel (or t pixels).
function style.frame(x, y, w, h, color, t)
  t = t or 1
  gfx.rect(x, y, w, t, color)
  gfx.rect(x, y + h - t, w, t, color)
  gfx.rect(x, y, t, h, color)
  gfx.rect(x + w - t, y, t, h, color)
end

-- The arrow of the design's "PISTE ▸" and the menu's chosen line: a right-pointing triangle.
function style.arrow(x, y, size, color)
  gfx.poly({ x, y, x + size, y + size * 0.5, x, y + size }, color)
end

return style
