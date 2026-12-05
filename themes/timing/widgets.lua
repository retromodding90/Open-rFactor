-- Timing Board's widgets: every widget of a page drawn in the theme's style at a place a layout chooses, and the one
-- input of the theme. Each frame, what is drawn that takes a press is a "hit" (its rectangle, its action); the widgets of
-- the page are also declared to the program (ui.region), so that a press there reaches them and the test word
-- themetest finds them. The pointer presses the topmost hit; the pad's d-pad moves a focus between the hits, the cross
-- presses it, left and right step a spinner or a slider.
local W = {}

local st, C, F
local hits, last = {}, {}   -- this frame's hits, the last frame's (the input reads these)
local focus = nil           -- the focused hit's key
local hover = nil
local held = nil            -- {key, kind, ...}: the left button down on a slider or on the 3D car
local mouse_used = false

function W.init(style)
  st = style
  C, F = style.color, style.font
end

function W.begin_frame()
  hits = {}
end

function W.end_frame()
  last = hits
end

function W.reset()
  focus, hover, held = nil, nil, nil
end

-- A widget's text size: opts.px (pixels, the generic layout's) or opts.size (the design's, scaled), never under 11.
local function size_of(opts, def)
  if opts.px then return math.max(11, math.floor(opts.px + 0.5)) end
  return st.fs(opts.size or def)
end

local function inside(h, x, y)
  return x >= h.x and y >= h.y and x < h.x + h.w and y < h.y + h.h
end

-- A hit of this frame: key (the widget's id, or the layout's name for its own buttons), its rectangle, its action
-- act(ev, fx, fy) (fx, fy: the point's fractions of the rectangle), kind ("button", "spinner", "slider", "list"...).
function W.hit(key, x, y, w, h, act, kind, extra)
  if w <= 0 or h <= 0 then return end
  local e = extra or {}
  e.key, e.x, e.y, e.w, e.h, e.act, e.kind = key, x, y, w, h, act, kind or "button"
  hits[#hits + 1] = e
  return e
end

function W.is_hot(key)
  return key ~= nil and (hover == key or focus == key)
end

function W.is_focus(key)
  return key ~= nil and focus == key
end

local function label_of(c)
  if c.label and c.label ~= "" then return c.label end
  if c.text and c.text ~= "" then return c.text end
  return c.caption or ""
end
W.label_of = label_of

function W.interactive(c)
  local t = c.type
  return t == "button" or t == "toggle" or t == "check" or t == "list" or t == "spinner" or t == "slider" or t == "textbox" or t == "timeline"
end

-- The widget declared where it is drawn (the program's region, and a hit for the theme's input).
local function declare(c, x, y, w, h, act, kind, extra)
  if c.state == "disabled" then return end
  ui.region(c.id, x, y, w, h)
  return W.hit(c.id, x, y, w, h, act, kind, extra)
end
W.declare = declare

-- ---- buttons ----

-- A button of the board. opts: primary (the accent), active (the current tab), big (a title face), label (another
-- text), align, size (the design's font size), sub (a small line over the label, as the design's tiles: "02").
function W.button(c, x, y, w, h, opts)
  opts = opts or {}
  local dis = c.state == "disabled"
  local key = c.id
  local hot = W.is_hot(key)
  local bg, fg, border
  if opts.primary then
    bg = dis and C.row or (hot and C.accent_hot or C.accent)
    fg = dis and C.dim or C.ink
    border = bg
  elseif opts.active then
    bg = C.accent
    fg = C.ink
    border = C.accent
  else
    bg = hot and C.hover or C.panel
    fg = dis and C.dim or C.text
    border = W.is_focus(key) and C.accent or C.line
  end
  gfx.rect(x, y, w, h, bg)
  st.frame(x, y, w, h, border)
  local text = opts.label or lang.upper(label_of(c))
  local font = opts.big and F.head or F.head_s
  local pad = math.max(st.px(10), 4)
  local size = st.fit_size(font, size_of(opts, 16), text, w - 2 * pad)
  -- the size also fits the height
  while size > 11 and st.line_h(font, size) > h - 2 do size = size - 1 end
  st.text_mid(font, size, x + pad, y, w - 2 * pad, h, text, fg, opts.align or "center")
  declare(c, x, y, w, h, function()
    if c.state ~= "disabled" then
      if opts.on_press then opts.on_press(c) end
      ui.press(c.id)
    end
  end, "button")
end

-- A button of the theme's own (not a widget of the page): key, its label, its action.
function W.own_button(key, x, y, w, h, label, act, opts)
  opts = opts or {}
  local hot = W.is_hot(key)
  local bg = opts.primary and (hot and C.accent_hot or C.accent) or opts.active and C.accent or hot and C.hover or C.panel
  local fg = (opts.primary or opts.active) and C.ink or opts.disabled and C.dim or C.text
  gfx.rect(x, y, w, h, bg)
  st.frame(x, y, w, h, (opts.primary or opts.active) and bg or W.is_focus(key) and C.accent or C.line)
  local font = opts.big and F.head or F.head_s
  local pad = math.max(st.px(10), 4)
  local size = st.fit_size(font, size_of(opts, 16), label, w - 2 * pad)
  while size > 11 and st.line_h(font, size) > h - 2 do size = size - 1 end
  st.text_mid(font, size, x + pad, y, w - 2 * pad, h, label, fg, opts.align or "center")
  if not opts.disabled then W.hit(key, x, y, w, h, act, "button") end
end

-- ---- lists: a table of the board ----

-- A list: its rows as the board's table (a header when cols give one), the selected row in the accent's stripe; a
-- press selects a row, the wheel scrolls. opts: header (column names), widths (shares of the columns), size, row_h,
-- mono (figures' columns), on_select(row).
-- The list's bar pressed or dragged at the pointer's height: the rows shown from there.
local function bar_to(id, l, py)
  local b = l.bar
  local f = (py - b.y - b.bh / 2) / math.max(1, b.h - b.bh)
  local want = 1 + math.floor(math.max(0, math.min(1, f)) * (l.rows - l.n) + 0.5)
  local cur = ui.first(id, l.n)
  if want ~= cur then ui.scroll(id, want - cur) end
end

function W.list(c, x, y, w, h, opts)
  opts = opts or {}
  gfx.rect(x, y, w, h, C.panel2)
  st.frame(x, y, w, h, W.is_focus(c.id) and C.accent or C.line)
  local rows = ui.rows(c.id)
  local size = size_of(opts, 14)
  local lh = st.line_h(F.sans_m, size)
  local rh = math.floor(math.max(lh + st.px(10), opts.row_h and st.px(opts.row_h) or 0))
  local top = y + 1
  local cols_n = 1
  for i = 1, math.min(#rows, 8) do
    local r = rows[i]
    if r.cols and #r.cols > cols_n then cols_n = #r.cols end
  end
  if opts.header and #opts.header > 0 then
    local hh = math.floor(st.line_h(F.mono, st.fs(12)) + st.px(10))
    gfx.rect(x + 1, top, w - 2, hh, C.panel)
    gfx.rect(x + 1, top + hh - 1, w - 2, 1, C.line)
    local cx = x + st.px(12)
    local cw_total = w - st.px(24)
    for k, name in ipairs(opts.header) do
      local cw = cw_total * ((opts.widths and opts.widths[k]) or (1 / #opts.header))
      st.text_mid(F.mono, st.fs(12), cx, top, cw - 6, hh, lang.upper(name), C.muted)
      cx = cx + cw
    end
    top = top + hh
  end
  local n = math.max(1, math.floor((y + h - 1 - top) / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  gfx.clip(x + 1, top, w - 2, y + h - 1 - top)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = top + (i - first) * rh
    if r.selected then
      gfx.rect(x + 1, ry, w - 2, rh, C.me)
      gfx.rect(x + 1, ry, st.px(4) > 2 and st.px(4) or 2, rh, C.accent)
    elseif (i % 2) == 0 then
      gfx.rect(x + 1, ry, w - 2, rh, "#FFFFFF05")
    end
    gfx.rect(x + 1, ry + rh - 1, w - 2, 1, C.row)
    local ind = st.px(12) + (r.depth or 0) * st.px(16)
    if r.kind == "folder" then
      st.arrow(x + ind, ry + rh / 2 - st.px(5), st.px(10), r.open and C.accent or C.muted, r.open and 2 or 1)
      ind = ind + st.px(18)
    end
    local col = r.kind == "text" and C.muted or r.selected and C.text or (r.owned == false and C.dim) or C.text
    if r.color and r.color ~= 0 and not r.selected then
      -- the game's own colour of the row (an RGBA8 integer: gfx takes it as it is)
      col = r.color
    end
    local cols = r.cols or { r.text }
    if #cols > 1 then
      local cw_total = w - ind - st.px(12)
      local cx = x + ind
      for k, t in ipairs(cols) do
        local share = (opts.widths and opts.widths[k]) or (1 / #cols)
        local cw = cw_total * share
        local font = (k == 1) and F.sans_s or F.mono
        st.text_mid(font, size, cx, ry, cw - st.px(8), rh, t, k == 1 and col or (r.selected and C.text or C.muted))
        cx = cx + cw
      end
    else
      st.text_mid(opts.mono and F.mono or F.sans_m, size, x + ind, ry, w - ind - st.px(14), rh, r.text, col)
    end
  end
  gfx.unclip()
  -- where the rows shown are among all of them (a press or a drag on the bar's strip scrolls the list there)
  local bar = nil
  if #rows > n then
    local bh = math.max(st.px(14), (y + h - top) * n / #rows)
    local by = top + (y + h - 2 - top - bh) * (first - 1) / math.max(1, #rows - n)
    gfx.rect(x + w - st.px(4) - 1, by, st.px(3) > 1 and st.px(3) or 2, bh, C.line2)
    bar = { x = x + w - st.px(12), y = top, h = y + h - 2 - top, bh = bh }
  end
  local info = { first = first, rh = rh, n = n, top = top, rows = #rows, bar = bar }
  local function pick(ev)
    if not ev or not ev.y then return end
    local row = info.first + math.floor((ev.y - info.top) / info.rh)
    if ev.y >= info.top and row >= 1 and row <= info.rows then
      ui.select(c.id, row)
      if opts.on_select then opts.on_select(row) end
    end
  end
  -- the press: on the bar's strip it scrolls there and follows the pointer while held, elsewhere it picks the row
  local function drag(ev, down)
    if ev.type == "down" then
      info.on_bar = bar ~= nil and ev.x >= bar.x
      if not info.on_bar then pick(ev) end
    end
    if info.on_bar and down then bar_to(c.id, info, ev.y) end
  end
  declare(c, x, y, w, h, pick, "list", { list = c, info = info, drag = drag })
  return info
end

-- ---- values: spinners, sliders, checks, text boxes ----

-- A spinner as the board writes a value: "◂ VALUE ▸" in its box; the left half steps down, the right half up.
function W.spinner(c, x, y, w, h, opts)
  opts = opts or {}
  local hot = W.is_hot(c.id)
  local dis = c.state == "disabled" or c.locked
  gfx.rect(x, y, w, h, hot and C.hover or C.panel2)
  st.frame(x, y, w, h, W.is_focus(c.id) and C.accent or C.line)
  local aw = math.min(h, math.max(st.px(18), w * 0.14))
  local a = math.max(6, math.floor(h * 0.42))
  local col = dis and C.dim or C.accent
  st.arrow(x + (aw - a * 0.6) / 2, y + (h - a) / 2, a * 0.6, col, -1)
  st.arrow(x + w - aw + (aw - a * 0.6) / 2, y + (h - a) / 2, a * 0.6, col, 1)
  local v = c.value or ""
  if v == "" then v = "—" end
  local size = st.fit_size(F.mono_m, size_of(opts, 14), v, w - 2 * aw)
  st.text_mid(F.mono_m, size, x + aw, y, w - 2 * aw, h, v, dis and C.muted or C.text, "center")
  declare(c, x, y, w, h, function(ev, fx)
    ui.adjust(c.id, (fx or 0.5) < 0.5 and -1 or 1)
  end, "spinner", { widget = c })
end

-- A slider as a gauge: the bar, its share in the accent, the value written at its right.
function W.slider(c, x, y, w, h, opts)
  opts = opts or {}
  local hot = W.is_hot(c.id)
  local vw = math.min(w * 0.3, st.px(86))
  local bx, bw = x, w - vw - st.px(8)
  local bh = math.max(4, math.floor(h * 0.28))
  local by = y + (h - bh) / 2
  st.bar(bx, by, bw, bh, c.share or 0, hot and C.accent_hot or C.accent)
  -- the scale's ticks, as a timing board's
  for k = 1, 9 do
    gfx.rect(bx + bw * k / 10, by + bh, 1, math.max(2, st.px(4)), C.line2)
  end
  if W.is_focus(c.id) then st.frame(x - 2, y, bw + 4, h, C.accent) end
  local v = c.value or ""
  st.text_mid(F.mono_m, st.fit_size(F.mono_m, size_of(opts, 14), v, vw), x + w - vw, y, vw, h, v, C.text, "right")
  declare(c, x, y, w, h, function(ev, fx)
    if ev and ev.x then
      ui.set(c.id, math.max(0, math.min(1, (ev.x - bx) / math.max(1, bw))))
    else
      ui.adjust(c.id, (fx or 0.5) < 0.5 and -1 or 1)
    end
  end, "slider", { bx = bx, bw = bw, widget = c })
end

-- A check box: a square, filled in the accent when on; its caption beside it (opts.caption false: none).
function W.check(c, x, y, w, h, opts)
  opts = opts or {}
  local b = math.min(h - 2, st.px(20))
  if b < 10 then b = math.min(h, 10) end
  local by = y + (h - b) / 2
  local hot = W.is_hot(c.id)
  gfx.rect(x, by, b, b, hot and C.hover or C.panel2)
  st.frame(x, by, b, b, W.is_focus(c.id) and C.accent or C.line2)
  if c.on then gfx.rect(x + 3, by + 3, b - 6, b - 6, c.locked and C.dim or C.accent) end
  local cap = opts.caption
  if cap == nil then cap = c.caption or "" end
  if cap ~= false and cap ~= "" then
    st.text_mid(F.sans_m, size_of(opts, 14), x + b + st.px(10), y, w - b - st.px(10), h, cap, C.text)
  end
  declare(c, x, y, w, h, function() ui.press(c.id) end, "check")
end

-- A text box: a dark field, the cursor while it has the keyboard.
function W.textbox(c, x, y, w, h, opts)
  opts = opts or {}
  local typing = c.typing
  gfx.rect(x, y, w, h, C.bg)
  st.frame(x, y, w, h, (typing or W.is_focus(c.id)) and C.accent or C.line2)
  local t = c.value or ""
  if typing and math.floor(sys.time() * 2) % 2 == 0 then t = t .. "_" end
  local size = size_of(opts, 14)
  local tw = gfx.measure(F.mono, size, t)
  gfx.clip(x + 2, y, w - 4, h)
  local tx = x + st.px(10)
  if tw > w - st.px(20) then tx = x + w - st.px(10) - tw end
  if t == "" and not typing and opts.placeholder then
    st.text_mid(F.mono, size, x + st.px(10), y, w - st.px(20), h, opts.placeholder, C.dim)
  else
    gfx.text(F.mono, size, tx, y + (h - st.line_h(F.mono, size)) / 2, t, C.text)
  end
  gfx.unclip()
  declare(c, x, y, w, h, function() ui.press(c.id) end, "textbox")
end

-- A toggle: a button whose caption is its value; drawn as a check when it has a caption to show beside.
function W.toggle(c, x, y, w, h, opts)
  W.button(c, x, y, w, h, opts)
end

-- The replay studio's timeline: its bar, a press at a fraction.
function W.timeline(c, x, y, w, h)
  gfx.rect(x, y, w, h, C.panel2)
  st.frame(x, y, w, h, C.line)
  gfx.rect(x + 2, y + h / 2 - 2, w - 4, 4, C.line2)
  for k = 0, 20 do
    gfx.rect(x + 2 + (w - 4) * k / 20, y + h / 2 - (k % 5 == 0 and st.px(8) or st.px(4)), 1, (k % 5 == 0 and st.px(16) or st.px(8)), C.dim)
  end
  declare(c, x, y, w, h, function(ev, fx, fy) ui.press(c.id, fx or 0.5, fy or 0.5) end, "timeline")
end

-- A widget of any type at a rectangle (the generic layout's and the layouts' fallback).
function W.any(c, x, y, w, h, opts)
  local t = c.type
  if t == "button" or t == "toggle" then W.button(c, x, y, w, h, opts)
  elseif t == "list" then return W.list(c, x, y, w, h, opts)
  elseif t == "spinner" then W.spinner(c, x, y, w, h, opts)
  elseif t == "slider" then W.slider(c, x, y, w, h, opts)
  elseif t == "check" then W.check(c, x, y, w, h, opts)
  elseif t == "textbox" then W.textbox(c, x, y, w, h, opts)
  elseif t == "timeline" then W.timeline(c, x, y, w, h)
  end
end

-- ---- input ----

local function top_hit(x, y)
  for i = #last, 1, -1 do
    local h = last[i]
    if inside(h, x, y) then return h end
  end
end

local function find(key)
  for i = #last, 1, -1 do
    if last[i].key == key then return last[i] end
  end
end

-- The d-pad: the nearest hit that way from the focused one (or the first).
local function move_focus(dx, dy)
  local cur = focus and find(focus)
  if not cur then
    if #last > 0 then focus = last[1].key end
    return
  end
  local cx, cy = cur.x + cur.w / 2, cur.y + cur.h / 2
  local best, bestd = nil, 1e12
  for _, h in ipairs(last) do
    if h.key ~= cur.key then
      local hx, hy = h.x + h.w / 2, h.y + h.h / 2
      local ex, ey = hx - cx, hy - cy
      local along = ex * dx + ey * dy
      if along > 1 then
        local across = math.abs(ex * dy + ey * dx)
        local d = along + across * 2.5
        if d < bestd then best, bestd = h, d end
      end
    end
  end
  if best then
    focus = best.key
    if type(best.key) == "number" then ui.sound(best.key, false) end
  end
end

-- The rectangle a hit had in the last frame drawn (its key), nil when it was not drawn.
function W.rect_of(key)
  local h = find(key)
  if h then return { x = h.x, y = h.y, w = h.w, h = h.h } end
end

function W.focus_first(key)
  if not mouse_used and focus == nil then focus = key end
end

function W.set_focus(key)
  focus = key
end

-- The input: true when the theme took the event.
function W.input(ev)
  if ev.type == "move" then
    mouse_used = true
    local h = top_hit(ev.x, ev.y)
    local key = h and h.key
    if key ~= hover and key and type(key) == "number" then ui.sound(key, false) end
    hover = key
    if held then
      if held.kind == "slider" then
        local w = held.widget
        ui.set(w.id, math.max(0, math.min(1, (ev.x - held.bx) / math.max(1, held.bw))))
      elseif held.drag then
        held.drag(ev, true)
      end
    end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    local h = top_hit(ev.x, ev.y)
    if not h then return false end
    focus = h.key
    local fx, fy = (ev.x - h.x) / math.max(1, h.w), (ev.y - h.y) / math.max(1, h.h)
    if h.kind == "slider" then held = h end
    if h.drag then
      held = h
      h.drag(ev, true)
      return true
    end
    if h.act then h.act(ev, fx, fy) end
    return true
  end
  if ev.type == "up" then
    if held and held.drag then held.drag(ev, false) end
    held = nil
    return false
  end
  if ev.type == "wheel" then
    local h = top_hit(ev.x, ev.y)
    if h and h.kind == "list" then ui.scroll(h.list.id, -ev.dir) return true end
    if h and (h.kind == "spinner" or h.kind == "slider") then ui.adjust(h.widget.id, ev.dir) return true end
    if h and h.wheel then h.wheel(ev.dir) return true end
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local b = ev.button or ev.key
    local cur = focus and find(focus)
    if b == "up" then
      if cur and cur.kind == "list" then
        local l = cur.list
        if (l.selected or 1) > 1 then ui.select(l.id, (l.selected or 1) - 1) return true end
      end
      move_focus(0, -1)
      return true
    end
    if b == "down" then
      if cur and cur.kind == "list" then
        local l = cur.list
        if (l.selected or 0) < (l.count or 0) then ui.select(l.id, (l.selected or 0) + 1) return true end
      end
      move_focus(0, 1)
      return true
    end
    if (b == "pageup" or b == "pagedown") and cur and cur.kind == "list" then
      ui.scroll(cur.list.id, (b == "pageup" and -1 or 1) * ((cur.info and cur.info.n) or 5))
      return true
    end
    if (b == "left" or b == "right") and cur and (cur.kind == "spinner" or cur.kind == "slider") then
      ui.adjust(cur.widget.id, b == "left" and -1 or 1)
      return true
    end
    if b == "left" then move_focus(-1, 0) return true end
    if b == "right" then move_focus(1, 0) return true end
    if (b == "cross" or b == "enter") and cur then
      if cur.kind == "list" then
        -- the cross on a list: its next row (the enter key keeps the page's EnterTarget)
        if b == "enter" then return false end
        local l = cur.list
        local row = (l.selected or 0) + 1
        if row > (l.count or 0) then row = 1 end
        ui.select(l.id, row)
      elseif cur.kind == "spinner" or cur.kind == "slider" then
        ui.adjust(cur.widget.id, 1)
      elseif cur.act then
        cur.act(nil, 0.5, 0.5)
      end
      return true
    end
  end
  return false
end

return W
