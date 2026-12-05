-- Paddock's look (design B): a bright TV studio. Its colours, fonts and the drawing pieces every page shares: rounded
-- cards, chips, buttons, the broadcast's red, and numbers drawn in columns. The design is made for 1600 x 900: every
-- measure is a size of that design times s (sys.screen().s), never under the 11 px the interface keeps for texts.
local style = {}

style.color = {
  bg = "#EEF0F3",        -- the studio's floor (the page)
  surface = "#FFFFFF",   -- a card
  line = "#D8DDE3",      -- the cards' borders
  line_soft = "#E2E8F0", -- a table's rules
  row = "#F1F5F9",       -- a table's row rule, a button's fill
  soft = "#F1F5F9",
  soft2 = "#F8FAFC",
  floor = "#DCE2E9",     -- the car's floor in the big card
  floor_line = "#C5CDD6",
  ink = "#0F172A",       -- the text
  muted = "#475569",
  faint = "#64748B",
  dim = "#94A3B8",       -- a disabled text
  on_dark = "#FFFFFF",
  on_dark2 = "#CBD5E1",
  dark = "#0F172A",      -- the dark card (the championship), the broadcast's panels
  dark2 = "#1E293B",
  dark_track = "#334155",
  accent = "#1D4ED8",    -- design B's blue
  accent_hover = "#1E40AF",
  accent_deep = "#1E3A8A",
  accent_soft = "#EFF4FF",
  accent_line = "#BFD0F8",
  live = "#DC2626",      -- the broadcast's red (LIVE, the flags)
  best = "#6D28D9",      -- the session's best (purple)
  pb = "#16A34A",        -- a personal best (green)
  slow = "#FACC15",      -- slower (yellow)
  none = "#E2E8F0",      -- no time yet
  warn = "#B45309",
  bad = "#B91C1C",
  gold = "#D4A017",
  silver = "#9CA3AF",
  bronze = "#B87333",
  shade = "#0F172A66",   -- behind a dialog
}

style.font = {
  body = "fonts/Inter-Regular.otf",
  medium = "fonts/Inter-Medium.otf",
  semi = "fonts/Inter-SemiBold.otf",
  bold = "fonts/Inter-Bold.otf",
  display = "fonts/SpaceGrotesk-Bold.ttf",
  display_m = "fonts/SpaceGrotesk-Medium.ttf",
}

local s = 1

function style.resize(screen)
  s = screen.s
end

-- A size of the design on this screen (never under 11 px for a text: use it for font sizes too).
function style.px(v)
  local p = math.floor(v * s + 0.5)
  if p < 11 then p = 11 end
  return p
end

-- A measure of the design on this screen, without the texts' floor (gaps, radii, lines).
function style.sz(v)
  local p = math.floor(v * s + 0.5)
  if p < 1 and v > 0 then p = 1 end
  return p
end

function style.scale()
  return s
end

-- ---- shapes ----

-- The corner of a rounded rectangle: the points of a quarter circle about (cx, cy) from angle a0, n steps.
local function arc(pts, cx, cy, r, a0, n)
  for i = 0, n do
    local a = a0 + (math.pi / 2) * i / n
    pts[#pts + 1] = cx + math.cos(a) * r
    pts[#pts + 1] = cy + math.sin(a) * r
  end
end

-- A rounded rectangle (a convex polygon: its corners are arcs of r pixels).
function style.round(x, y, w, h, r, color)
  if w <= 0 or h <= 0 then return end
  r = math.min(r or 0, w / 2, h / 2)
  if r < 1.5 then
    gfx.rect(x, y, w, h, color)
    return
  end
  local n = r < 6 and 2 or r < 14 and 4 or 6
  local pts = {}
  arc(pts, x + w - r, y + r, r, -math.pi / 2, n)
  arc(pts, x + w - r, y + h - r, r, 0, n)
  arc(pts, x + r, y + h - r, r, math.pi / 2, n)
  arc(pts, x + r, y + r, r, math.pi, n)
  gfx.poly(pts, color)
end

-- A card: a rounded rectangle with a border of t pixels (1 without).
function style.card(x, y, w, h, r, fill, border, t)
  x, y, w, h = math.floor(x + 0.5), math.floor(y + 0.5), math.floor(w + 0.5), math.floor(h + 0.5)
  if border then
    t = t or 1
    style.round(x, y, w, h, r, border)
    style.round(x + t, y + t, w - 2 * t, h - 2 * t, math.max(0, r - t), fill)
  else
    style.round(x, y, w, h, r, fill)
  end
end

-- A circle (a polygon of n sides).
function style.circle(cx, cy, r, color, n)
  n = n or math.max(12, math.min(40, math.floor(r * 1.5)))
  local pts = {}
  for i = 0, n - 1 do
    local a = 2 * math.pi * i / n
    pts[#pts + 1] = cx + math.cos(a) * r
    pts[#pts + 1] = cy + math.sin(a) * r
  end
  gfx.poly(pts, color)
end

-- A chevron (an arrow head) pointing dir ("left", "right", "up", "down") in a box of size, centred at cx, cy.
function style.chevron(cx, cy, size, dir, color, t)
  t = t or math.max(2, size * 0.18)
  local h = size * 0.5
  local q = size * 0.25
  if dir == "left" then
    gfx.line(cx + q, cy - h, cx - q, cy, t, color)
    gfx.line(cx - q, cy, cx + q, cy + h, t, color)
  elseif dir == "right" then
    gfx.line(cx - q, cy - h, cx + q, cy, t, color)
    gfx.line(cx + q, cy, cx - q, cy + h, t, color)
  elseif dir == "up" then
    gfx.line(cx - h, cy + q, cx, cy - q, t, color)
    gfx.line(cx, cy - q, cx + h, cy + q, t, color)
  else
    gfx.line(cx - h, cy - q, cx, cy + q, t, color)
    gfx.line(cx, cy + q, cx + h, cy - q, t, color)
  end
end

-- A tick (a check box's mark) in a box of size at x, y.
function style.tick(x, y, size, color)
  local t = math.max(2, size * 0.16)
  gfx.line(x + size * 0.2, y + size * 0.52, x + size * 0.42, y + size * 0.74, t, color)
  gfx.line(x + size * 0.42, y + size * 0.74, x + size * 0.8, y + size * 0.28, t, color)
end

-- An outline of a rectangle, t pixels.
function style.frame(x, y, w, h, color, t)
  t = t or 1
  gfx.rect(x, y, w, t, color)
  gfx.rect(x, y + h - t, w, t, color)
  gfx.rect(x, y, t, h, color)
  gfx.rect(x + w - t, y, t, h, color)
end

-- ---- texts ----

-- A text's line height at a size.
function style.lh(font, size)
  local _, h = gfx.measure(font, size, "Ág")
  return h
end

-- The largest size (at most size, never under the 11 px the interface keeps) at which the text fits w: a button keeps
-- its whole caption, the longest translation included, before anything is cut.
function style.fit_size(font, size, text, w)
  local sz = size
  while sz > 11 and gfx.measure(font, sz, text or "") > w do sz = sz - 1 end
  return sz
end

-- A text centred in a box (cut with "…" to its width).
function style.text_in(font, size, x, y, w, h, text, color, align)
  text = text or ""
  local t = gfx.fit(font, size, text, w)
  local lh = style.lh(font, size)
  return gfx.text(font, size, x, y + (h - lh) / 2, t, color, align or "left", w)
end

-- The digits' column width of a font at a size (the widest of 0..9).
local digit_w = {}
function style.digit_w(font, size)
  local k = font .. "@" .. size
  local w = digit_w[k]
  if not w then
    w = 0
    for d = 0, 9 do
      w = math.max(w, (gfx.measure(font, size, tostring(d))))
    end
    digit_w[k] = w
  end
  return w
end

-- A number drawn in columns (the design's tabular figures): every digit in the same width, so that the times of a
-- table line up. align "left" or "right" of x (right: x is its right end). Its width.
function style.tabular(font, size, x, y, text, color, align)
  text = text or ""
  local dw = style.digit_w(font, size)
  local width = 0
  local parts = {}
  for _, cp in utf8.codes(text) do
    local ch = utf8.char(cp)
    local w
    if cp >= 48 and cp <= 57 then w = dw else w = (gfx.measure(font, size, ch)) end
    parts[#parts + 1] = { ch, w, cp >= 48 and cp <= 57 }
    width = width + w
  end
  local cx = align == "right" and x - width or x
  for _, p in ipairs(parts) do
    if p[3] then
      local gw = gfx.measure(font, size, p[1])
      gfx.text(font, size, cx + (p[2] - gw) / 2, y, p[1], color)
    else
      gfx.text(font, size, cx, y, p[1], color)
    end
    cx = cx + p[2]
  end
  return width
end

-- The width of a tabular number.
function style.tabular_w(font, size, text)
  local dw = style.digit_w(font, size)
  local width = 0
  for _, cp in utf8.codes(text or "") do
    if cp >= 48 and cp <= 57 then width = width + dw else width = width + (gfx.measure(font, size, utf8.char(cp))) end
  end
  return width
end

-- The initials of a name ("Joueur 1" -> "J1"), for the profile's badge.
function style.initials(name)
  local out = ""
  for word in (name or ""):gmatch("%S+") do
    local ok, cp = pcall(utf8.codepoint, word, 1)
    if ok and cp then out = out .. utf8.char(cp) end
    if #out >= 2 then break end
  end
  if out == "" then out = "?" end
  return lang.upper(out)
end

return style
