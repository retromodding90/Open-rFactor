-- Where Desk's windows open, for every class of screen (docs/MODDING_THEMES.md, "Screen classes and the safe zone"): the
-- desktop's area is the safe zone above the taskbar; its icons take a column (two in the standard class and wider, one
-- in compact, a row on top in stacked); the page's window the room beside them, the theme's notes a column at the right
-- when the screen is wide enough; at the monitor, four windows tile the desktop as in the mock-up.
local st = require("style")
local layout = {}

layout.r = {}

local function rect(x, y, w, h)
  return { math.floor(x), math.floor(y), math.floor(w), math.floor(h) }
end

-- The layout for the screen (st.scr) and the desktop's area a; icons: how many desktop icons.
function layout.compute(a, icons_n)
  local cls = st.scr.class
  local m = st.px(18)
  local iw, ih, gx, gy = st.px(96), st.px(84), st.px(8), st.px(6)
  local r = { class = cls }
  -- the icons
  local cx, cy, cw, ch
  if cls == "stacked" then
    local per = math.max(1, math.floor((a.w - 2 * m + gx) / (iw + gx)))
    local rows = math.min(2, math.ceil(icons_n / per))
    r.icons = { a.x + m, a.y + m, a.w - 2 * m, rows * (ih + gy), per }
    cx, cy = a.x + m, a.y + m + rows * (ih + gy) + st.px(4)
    cw, ch = a.w - 2 * m, a.y + a.h - m - cy
  elseif a.h < st.px(700) then
    -- a short screen (the PS Vita's, 640 x 480): the page takes the desktop, the icons are the Start menu's
    r.icons = nil
    cx, cy = a.x + m, a.y + m
    cw, ch = a.w - 2 * m, a.h - 2 * m
  else
    local cols = cls == "compact" and 1 or 2
    -- (one column when two would not leave the page its room)
    if cols == 2 and a.w < st.px(1400) then cols = 1 end
    -- (two when one column would not hold them all)
    if cols == 1 and icons_n * (ih + gy) > a.h - 2 * m then cols = 2 end
    local w = cols * iw + (cols - 1) * gx
    r.icons = { a.x + m, a.y + m, w, a.h - 2 * m, cols }
    cx, cy = a.x + m + w + st.px(20), a.y + m
    cw, ch = a.x + a.w - m - cx, a.h - 2 * m
  end
  -- the notes' column at the right (standard and wider)
  local side = 0
  if cls ~= "stacked" and cls ~= "compact" then
    side = math.floor(math.min(st.px(400), cw * 0.3))
    -- (only when the page keeps its room: 900 units)
    if side < st.px(240) or cw - side - st.px(20) < st.px(900) then side = 0 end
  end
  r.content = rect(cx, cy, cw, ch)
  if side > 0 then
    r.page = rect(cx, cy, cw - side - st.px(20), ch)
    local sx = cx + cw - side
    local nh = math.floor(math.min(st.px(300), ch * 0.4))
    r.notes = rect(sx, cy + st.px(30), side, nh)
    r.tips = rect(sx, cy + st.px(30) + nh + st.px(30), side, math.min(st.px(250), ch - nh - st.px(90)))
    r.side = true
  else
    r.page = rect(cx, cy, cw, ch)
    r.notes = rect(cx + cw * 0.4, cy + ch * 0.1, cw * 0.55, ch * 0.45)
    r.tips = rect(cx + cw * 0.4, cy + ch * 0.55, cw * 0.55, ch * 0.35)
    r.side = false
  end
  -- the monitor: the spreadsheet, the player, the console, the page's actions (the mock-up's tiling)
  local M = st.px(16)
  local x0, y0, W, H = a.x + M, a.y + M, a.w - 2 * M, a.h - 2 * M
  if cls == "stacked" then
    local h1 = math.floor(H * 0.28)
    local h2 = math.floor(H * 0.44)
    r.player = rect(x0, y0, W, h1)
    r.sheet = rect(x0, y0 + h1 + M, W, h2)
    r.actions = rect(x0, y0 + h1 + h2 + 2 * M, W, H - h1 - h2 - 2 * M)
    r.console = rect(x0 + W * 0.1, y0 + H * 0.4, W * 0.8, H * 0.35)
    r.console_min = true
  else
    local lw = math.floor(W * (cls == "compact" and 0.56 or 0.52))
    local rw = W - lw - M
    local sh = math.floor(H * 0.66)
    local ph = math.floor(H * (cls == "compact" and 0.5 or 0.56))
    r.sheet = rect(x0, y0, lw, sh)
    r.actions = rect(x0, y0 + sh + M, lw, H - sh - M)
    r.player = rect(x0 + lw + M, y0, rw, ph)
    r.console = rect(x0 + lw + M, y0 + ph + M, rw, H - ph - M)
  end
  -- the track map's viewer: over the live view's place, square-ish
  local mw = math.floor(math.min(W * 0.5, H * 1.1))
  r.map = rect(x0 + W - mw, y0, mw, math.floor(math.min(H, mw * 0.85)))
  -- a page of the session (the garage, the settings): the desktop's whole width
  r.session_page = rect(x0, y0, W, H)
  layout.r = r
  return r
end

-- A window's place by name, x, y, w, h.
function layout.get(name)
  local v = layout.r[name]
  if not v then return 100, 100, 600, 400 end
  return v[1], v[2], v[3], v[4]
end

-- A dialog's place: centred on a rectangle, of its own size.
function layout.centre(w, h, over)
  local a = over or { st.scr.safe.x, 0, st.scr.safe.w, st.scr.h }
  return math.floor(a[1] + (a[3] - w) / 2), math.floor(a[2] + (a[4] - h) / 2), math.floor(w), math.floor(h)
end

return layout
