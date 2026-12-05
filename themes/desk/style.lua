-- Desk's look: a generic computer desktop of its own (no real system's logo or look): its colours, its fonts and the
-- primitives every window, button and field of the theme is drawn with. The measures are the mock-up's pixels (a desktop
-- of 1600 x 900), times the theme's unit u: the screen's scale s (sys.screen()), never so small that a text would fall
-- under the 11 pixels the interface keeps.
local st = {}

st.c = {
  -- the desktop
  wall_top = "#0E3B4F", wall_mid = "#145A6E", wall_bot = "#0B2A3A",
  stripe_orange = "#F07A1AD9", stripe_white = "#FFFFFFCC", stripe_dark = "#0B2A3A99",
  icon_text = "#FFFFFF", icon_shadow = "#000000B0", icon_sel = "#3C78C873", icon_sel_line = "#A0C8FFE6",
  -- ink
  ink = "#11161D", ink2 = "#3A4452", ink3 = "#4A5563", ink4 = "#55606C", ink5 = "#8D9AA8",
  -- a window
  win = "#F2F1EC", win_border = "#0E1A2B", light = "#FFFFFF",
  sep = "#C8C5BB", sep2 = "#B5B1A6", frame = "#8D9AA8",
  shadow = "#00000040", shadow2 = "#00000018",
  title_a1 = "#1F3A60", title_a2 = "#3D74B2",   -- the active window's title bar
  title_i1 = "#6B7A8C", title_i2 = "#9AA7B6",   -- the others'
  title_g1 = "#1E5E3A", title_g2 = "#3E9A63",   -- the spreadsheet's
  title_d1 = "#3B3F46", title_d2 = "#5A606A",   -- the player's and the console's
  tbtn1 = "#E9EEF4", tbtn2 = "#B9C4D0",         -- a title bar's buttons
  close1 = "#F07070", close2 = "#B81E1E", close_border = "#4A0A0A",
  -- buttons, fields, bars
  face1 = "#FFFFFF", face2 = "#E2DFD6", face_border = "#A9A59A", face_border2 = "#6B6759",
  default2 = "#D6E2F0", hover2 = "#E6EEF8", press1 = "#D9D5CB", press2 = "#F4F2EC",
  bar1 = "#FAF9F5", bar2 = "#E6E3DA",
  field = "#FFFFFF", field_off = "#ECEAE3",
  sel = "#2F5D9A", sel_text = "#FFFFFF", sel_soft = "#DDE8F6",
  focus = "#3D74B2",
  disabled = "#9A968B",
  link = "#1E4E8C",
  -- the taskbar
  task1 = "#2A3F5C", task2 = "#16263B", task_line = "#5C7799", task_light = "#4B6890", task_dark = "#0B1520",
  start1 = "#F59A44", start2 = "#C85A0A",
  go1 = "#57B864", go2 = "#1C7A35", go_dark = "#0B3A16",   -- the "take the track" button
  taskbtn_a1 = "#5B80B2", taskbtn_a2 = "#2F5D9A", taskbtn_i1 = "#3C5576", taskbtn_i2 = "#2A3F5C",
  tray = "#1B2D45", tray_text = "#DCE6F2",
  menu = "#F7F6F2", menu_line = "#0E1A2B",
  -- notes and tips
  tip = "#FFFFE1", tip_border = "#8B8B5A", paper = "#FFFFFF",
  -- the console
  console = "#0B0D10", con_text = "#B9F5C8", con_purple = "#D4B5FF", con_yellow = "#FFE08A", con_green = "#7CFFA2",
  con_red = "#FF9A8A", con_dim = "#6E8C78",
  -- the player
  video = "#2B2F35", view = "#0B0D10", vbtn1 = "#6B727C", vbtn2 = "#3B3F46", vbtn_on1 = "#5B9BE0", vbtn_on2 = "#2F5D9A",
  -- the spreadsheet
  sheet_head = "#EEECE5", grid = "#E6E3DA", grid2 = "#D6D3C9",
  best_bg = "#E9D8FF", best_fg = "#5A2A9A", pb_bg = "#D6F5DF", pb_fg = "#11683A", me_bg = "#DDE8F6", me_line = "#1E4E8C",
  -- states
  good = "#1E7F5C", warn = "#C85A0A", bad = "#B81E1E", blue = "#1E4E8C",
}

st.f = {
  regular = "fonts/IBMPlexSans-Regular.ttf",
  medium = "fonts/IBMPlexSans-Medium.ttf",
  semi = "fonts/IBMPlexSans-SemiBold.ttf",
  bold = "fonts/IBMPlexSans-Bold.ttf",
  bolditalic = "fonts/IBMPlexSans-BoldItalic.ttf",
  mono = "fonts/IBMPlexMono-Regular.ttf",
  mono_m = "fonts/IBMPlexMono-Medium.ttf",
}

st.scr = sys.screen()
st.u = 1

-- The unit: the screen's scale, at least 0.8 (so that the mock-up's 13 and 14 px texts stay at 11 px or more).
function st.setup(screen)
  st.scr = screen
  st.u = math.max(screen.s, 0.8)
end

-- A measure of the mock-up on this screen (pixels, whole).
function st.px(v)
  return math.floor(v * st.u + 0.5)
end

-- A text size of the mock-up on this screen, never under 11 pixels.
function st.fs(v)
  local p = math.floor(v * st.u + 0.5)
  if p < 11 then p = 11 end
  return p
end

-- The height of a line of a font at a size (measured once).
local lh_cache = {}
function st.lh(font, size)
  local key = font .. size
  local v = lh_cache[key]
  if not v then
    local _, h = gfx.measure(font, size, "ÁgÇ")
    v = h
    lh_cache[key] = v
  end
  return v
end

-- The top of a line of text centred in a box of height h at y.
function st.vc(font, size, y, h)
  return math.floor(y + (h - st.lh(font, size)) / 2 + 0.5)
end

-- A text cut to its width with "…", drawn; align "left", "center", "right" in x .. x + w.
function st.text(font, size, x, y, w, text, color, align)
  if not text or text == "" or w <= 0 then return 0 end
  local t = gfx.fit(font, size, text, w)
  return gfx.text(font, size, x, y, t, color, align or "left", w)
end

-- A text centred vertically in a box.
function st.textv(font, size, x, y, w, h, text, color, align)
  return st.text(font, size, x, st.vc(font, size, y, h), w, text, color, align)
end

-- The width of a text.
function st.tw(font, size, text)
  return (gfx.measure(font, size, text or ""))
end

-- Lines of a text wrapped at spaces to a width (and its own line feeds).
function st.wrap(font, size, text, w)
  local out = {}
  for para in ((text or "") .. "\n"):gmatch("(.-)\n") do
    local line = ""
    for word in para:gmatch("%S+") do
      local try = line == "" and word or (line .. " " .. word)
      if line ~= "" and gfx.measure(font, size, try) > w then
        out[#out + 1] = line
        line = word
      else
        line = try
      end
    end
    out[#out + 1] = line
  end
  return out
end

-- ---- clips: a stack (the interface keeps one rectangle; a list inside a window cuts to both) ----

local clips = {}

local function apply_clip()
  local c = clips[#clips]
  if c then gfx.clip(c[1], c[2], math.max(0, c[3]), math.max(0, c[4])) else gfx.unclip() end
end

function st.push_clip(x, y, w, h)
  local p = clips[#clips]
  if p then
    local x0, y0 = math.max(x, p[1]), math.max(y, p[2])
    local x1, y1 = math.min(x + w, p[1] + p[3]), math.min(y + h, p[2] + p[4])
    x, y, w, h = x0, y0, math.max(0, x1 - x0), math.max(0, y1 - y0)
  end
  clips[#clips + 1] = { x, y, w, h }
  apply_clip()
end

function st.pop_clip()
  clips[#clips] = nil
  apply_clip()
end

-- After a drawing of the interface that cuts on its own (the loading picture): the stack's rectangle again.
function st.reclip()
  apply_clip()
end

function st.clear_clips()
  clips = {}
  gfx.unclip()
end

-- ---- shapes ----

function st.frame(x, y, w, h, color, t)
  t = t or 1
  gfx.rect(x, y, w, t, color)
  gfx.rect(x, y + h - t, w, t, color)
  gfx.rect(x, y + t, t, h - 2 * t, color)
  gfx.rect(x + w - t, y + t, t, h - 2 * t, color)
end

-- A raised face (a button's): its gradient, its border, its light inner edge.
function st.face(x, y, w, h, top, bottom, border, bw)
  gfx.gradient(x, y, w, h, top, bottom)
  st.frame(x, y, w, h, border, bw or 1)
  local b = bw or 1
  gfx.rect(x + b, y + b, w - 2 * b, 1, "#FFFFFFB0")
  gfx.rect(x + b, y + b, 1, h - 2 * b, "#FFFFFF80")
end

-- A sunken field (a text box's, a list's).
function st.sunken(x, y, w, h, bg)
  gfx.rect(x, y, w, h, bg or st.c.field)
  st.frame(x, y, w, h, st.c.frame)
  gfx.rect(x + 1, y + 1, w - 2, 1, "#C8C5BB")
  gfx.rect(x + 1, y + 1, 1, h - 2, "#C8C5BB")
end

-- A regular polygon approximating a circle (gfx.poly takes 32 points at most).
function st.circle(cx, cy, r, color, n)
  n = n or 20
  local p = {}
  for i = 0, n - 1 do
    local a = i / n * math.pi * 2
    p[#p + 1] = cx + math.cos(a) * r
    p[#p + 1] = cy + math.sin(a) * r
  end
  gfx.poly(p, color)
end

-- A ring (a circle's outline) as segments.
function st.ring(cx, cy, r, width, color, n, a0, a1)
  n = n or 24
  a0, a1 = a0 or 0, a1 or math.pi * 2
  local px, py
  for i = 0, n do
    local a = a0 + (a1 - a0) * i / n
    local x, y = cx + math.cos(a) * r, cy + math.sin(a) * r
    if px then gfx.line(px, py, x, y, width, color) end
    px, py = x, y
  end
end

-- A rounded rectangle (r the corners' radius).
function st.round(x, y, w, h, r, color)
  r = math.min(r, w / 2, h / 2)
  if r < 1 then gfx.rect(x, y, w, h, color) return end
  local p = {}
  local function arc(cx, cy, a0)
    for i = 0, 3 do
      local a = a0 + i / 3 * math.pi / 2
      p[#p + 1] = cx + math.cos(a) * r
      p[#p + 1] = cy + math.sin(a) * r
    end
  end
  arc(x + w - r, y + h - r, 0)
  arc(x + r, y + h - r, math.pi / 2)
  arc(x + r, y + r, math.pi)
  arc(x + w - r, y + r, math.pi * 1.5)
  gfx.poly(p, color)
end

-- A small triangle pointing "up", "down", "left" or "right" in the box x, y, s, s.
function st.tri(dir, x, y, s, color)
  local m = s / 2
  if dir == "up" then gfx.poly({ x, y + s * 0.75, x + m, y + s * 0.25, x + s, y + s * 0.75 }, color)
  elseif dir == "down" then gfx.poly({ x, y + s * 0.25, x + s, y + s * 0.25, x + m, y + s * 0.75 }, color)
  elseif dir == "left" then gfx.poly({ x + s * 0.75, y, x + s * 0.75, y + s, x + s * 0.25, y + m }, color)
  else gfx.poly({ x + s * 0.25, y, x + s * 0.75, y + m, x + s * 0.25, y + s }, color) end
end

-- A drop shadow under a window (the mock-up's hard shadow and its soft one).
function st.shadow(x, y, w, h)
  local o1, o2 = st.px(6), st.px(8)
  gfx.rect(x + w, y + o2, o1, h, st.c.shadow)
  gfx.rect(x + o1, y + h, w, o2, st.c.shadow)
  for i = 1, 3 do
    local d = st.px(4) * i
    gfx.rect(x - d + o1, y + h + o2, w + 2 * d - o1, d * 0.6, st.c.shadow2)
    gfx.rect(x + w + o1, y + o2 + d, d * 0.8, h, st.c.shadow2)
  end
end

-- The checker of a segmented progress bar (the mock-up's meters).
function st.blocks(x, y, w, h, share, color)
  share = math.max(0, math.min(1, share or 0))
  local bw, gap = math.max(4, st.px(8)), math.max(1, st.px(2))
  local fill = w * share
  local bx = x
  while bx < x + fill - 0.5 do
    local ww = math.min(bw, x + fill - bx)
    gfx.rect(bx, y, ww, h, color)
    bx = bx + bw + gap
  end
end

return st
