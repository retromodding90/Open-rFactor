-- The game's widgets drawn as Desk's controls (a push button, a list view, a spin box, a track bar, a check box, an edit
-- box, a label), each one a zone that acts through the interface as the game's own widget does. Every layout of the
-- theme (its own and the generic one) draws the page's widgets with these.
local st = require("style")
local hot = require("hot")
local txt = require("txt")
local icons = require("icons")
local W = {}

W.titles = {}   -- a page's title: the caption of the button that opened it (the game's words)

local function key_of(c)
  return "w:" .. c.id
end

local function is_hot(k)
  return hot.hover == k or hot.focus == k
end

-- The text a widget shows: its value or what its own drawing writes, else its caption.
function W.label_of(c)
  if c.label and c.label ~= "" then return txt.trim(c.label) end
  if c.text and c.text ~= "" then return txt.trim(c.text) end
  return txt.trim(c.caption or "")
end

-- A list's bar pressed or dragged at the pointer's height (z: its zone): the rows shown from there.
function W.bar_to(id, z, py)
  local b = z.bar
  local f = (py - b.y - b.bh / 2) / math.max(1, b.h - b.bh)
  local want = 1 + math.floor(math.max(0, math.min(1, f)) * (z.count - z.n) + 0.5)
  local cur = ui.first(id, z.n)
  if want ~= cur then ui.scroll(id, want - cur) end
end

-- A press of a widget at a fraction of its rectangle (or the event's point), as the game's mouse does.
function W.act(c, fx, fy, ev, z)
  local t = c.type
  if t == "button" or t == "toggle" or t == "check" or t == "textbox" then
    if c.targets and c.targets[1] then W.titles[c.targets[1]] = W.label_of(c) end
    ui.press(c.id)
  elseif t == "timeline" then
    ui.press(c.id, fx, fy)
  elseif t == "spinner" then
    ui.adjust(c.id, fx < 0.5 and -1 or 1)
  elseif t == "slider" then
    if ev and z and z.track then
      ui.set(c.id, (ev.x - z.track.x) / math.max(1, z.track.w))
    else
      ui.adjust(c.id, fx < 0.5 and -1 or 1)
    end
  elseif t == "list" then
    if z then z.on_bar = ev ~= nil and z.bar ~= nil and ev.x >= z.bar.x end
    if z and z.on_bar then
      W.bar_to(c.id, z, ev.y)
    elseif ev and z and z.rows then
      local row = z.first + math.floor((ev.y - z.rows_y) / z.rh)
      if row >= z.first and row <= z.count then ui.select(c.id, row) end
    end
  end
end

-- The zone of a widget: its press, its arrows, its wheel.
local function zone(c, x, y, w, h, win, extra)
  local z = { key = key_of(c), x = x, y = y, w = w, h = h, win = win, id = c.id, c = c }
  z.click = function(fx, fy, ev) W.act(c, fx, fy, ev, z) end
  if c.type == "spinner" or c.type == "slider" then
    z.adjust = function(dir) ui.adjust(c.id, dir) end
    z.wheel = function(dir) ui.adjust(c.id, dir) end
  elseif c.type == "list" then
    z.wheel = function(dir) ui.scroll(c.id, -dir) end
    z.adjust = function(dir)
      local row = (c.selected or 0) + dir
      if row < 1 then row = 1 end
      if row > (c.count or 0) then row = c.count or 0 end
      if row >= 1 then ui.select(c.id, row) end
    end
    z.vertical = true
  end
  if extra then for k, v in pairs(extra) do z[k] = v end end
  return hot.add(z)
end
W.zone = zone

-- ---- buttons ----

-- A push button's face: "normal", "default" (its thicker border), "hot", "pressed", "disabled"; a label, an icon.
function W.face(x, y, w, h, label, o)
  o = o or {}
  local C = st.c
  local dis = o.disabled
  local top, bot = C.face1, C.face2
  if o.pressed then top, bot = C.press1, C.press2
  elseif o.hot and not dis then top, bot = C.face1, C.hover2
  elseif o.default then bot = C.default2 end
  if o.colors then top, bot = o.colors[1], o.colors[2] end
  local bw = o.default and math.max(2, st.px(2)) or 1
  st.face(x, y, w, h, top, bot, o.border or (o.default and C.win_border or C.face_border2), bw)
  if o.focus then
    -- the focus: a dotted rectangle inside, as a desktop draws it
    local fx, fy, fw, fh = x + 3, y + 3, w - 6, h - 6
    local step = math.max(2, st.px(3))
    for i = 0, fw - 1, step * 2 do gfx.rect(fx + i, fy, math.min(step, fw - i), 1, C.ink) gfx.rect(fx + i, fy + fh - 1, math.min(step, fw - i), 1, C.ink) end
    for i = 0, fh - 1, step * 2 do gfx.rect(fx, fy + i, 1, math.min(step, fh - i), C.ink) gfx.rect(fx + fw - 1, fy + i, 1, math.min(step, fh - i), C.ink) end
  end
  local fs = o.size or st.fs(14)
  local font = (o.default or o.bold) and st.f.bold or st.f.regular
  local col = dis and C.disabled or (o.color or C.ink)
  local ix = 0
  local iw = 0
  if o.icon then
    iw = math.min(h - 6, st.px(18))
  end
  local tw = label and label ~= "" and math.min(st.tw(font, fs, label), w - 10 - (iw > 0 and iw + 6 or 0)) or 0
  local total = tw + (iw > 0 and (iw + (tw > 0 and 6 or 0)) or 0)
  local sx = o.align == "left" and x + st.px(8) or x + (w - total) / 2
  if iw > 0 then
    icons.draw(o.icon, sx, y + (h - iw) / 2, iw, o.icon_color or col)
    ix = iw + (tw > 0 and 6 or 0)
  end
  if tw > 0 then
    st.textv(font, fs, sx + ix, y, w - 10 - ix, h, label, col, "left")
  end
end

-- The width a button needs for its label (and its icon) at a size.
function W.bw(label, fs, icon, bold)
  local tw = (label and label ~= "") and st.tw((bold and st.f.bold) or st.f.regular, fs or st.fs(14), label) or 0
  local iw = icon and (st.px(18) + (tw > 0 and 6 or 0)) or 0
  return math.ceil(tw + iw + st.px(16) + 12)
end

-- A game button (or a toggle drawn as a button).
function W.button(c, x, y, w, h, win, o)
  o = o or {}
  local k = key_of(c)
  local label = o.label or txt.label(W.label_of(c))
  if label == "" and not o.icon then
    -- a button the game draws without a caption (its art says what it is): its tooltip's first words, else "…"
    label = o.blank or "…"
  end
  local dis = c.state == "disabled"
  W.face(x, y, w, h, label, { default = o.default, hot = is_hot(k), focus = hot.focus == k and not dis, disabled = dis,
    icon = o.icon, size = o.size, bold = o.bold, align = o.align, colors = o.colors, color = o.color, border = o.border,
    pressed = o.pressed or (c.type == "toggle" and c.on and o.toggle_pressed) })
  if not dis then zone(c, x, y, w, h, win, { tip = c.tooltip }) end
end

-- A theme's own button (an action of the theme, not a widget of the page).
function W.tbutton(key, label, x, y, w, h, win, fn, o)
  o = o or {}
  local dis = o.disabled
  W.face(x, y, w, h, label, { default = o.default, hot = is_hot(key), focus = hot.focus == key and not dis, disabled = dis,
    icon = o.icon, icon_color = o.icon_color, size = o.size, bold = o.bold, align = o.align, colors = o.colors, color = o.color,
    border = o.border, pressed = o.pressed })
  if not dis then
    hot.add({ key = key, x = x, y = y, w = w, h = h, win = win, click = function() fn() end, tip = o.tip, id = o.id })
    if o.id then ui.region(o.id, x, y, w, h) end
  end
end

-- ---- a check box ----

function W.checkbox(x, y, size, on, o)
  o = o or {}
  local C = st.c
  st.sunken(x, y, size, size, o.disabled and C.field_off or C.field)
  if on then
    local col = o.disabled and C.disabled or C.ink
    local t = math.max(1.5, size * 0.12)
    gfx.line(x + size * 0.22, y + size * 0.52, x + size * 0.42, y + size * 0.72, t, col)
    gfx.line(x + size * 0.42, y + size * 0.72, x + size * 0.8, y + size * 0.28, t, col)
  end
end

function W.check(c, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local k = key_of(c)
  local dis = c.state == "disabled" or c.locked
  local fs = o.size or st.fs(13)
  local b = math.min(h, st.px(16))
  local by = y + (h - b) / 2
  W.checkbox(x, by, b, c.on, { disabled = dis })
  local cap = o.label or txt.label(c.caption ~= "" and c.caption or W.label_of(c))
  local tw = 0
  if cap ~= "" then
    tw = st.tw(st.f.regular, fs, cap)
    local room = math.max(w - b - st.px(6), o.room or 0)
    st.textv(st.f.regular, fs, x + b + st.px(6), y, room, h, cap, dis and C.disabled or C.ink)
    tw = math.min(tw, room)
  end
  if hot.focus == k then st.frame(x + b + st.px(4), y + 1, tw + st.px(4), h - 2, C.focus) end
  if not dis then zone(c, x, y, math.max(w, b + st.px(6) + tw), h, win) end
end

-- A toggle: a check box when it says on and off, else a button that shows its state.
function W.toggle(c, x, y, w, h, win, o)
  o = o or {}
  if o.as_button then
    return W.button(c, x, y, w, h, win, { toggle_pressed = true, pressed = c.on })
  end
  return W.check(c, x, y, w, h, win, { label = txt.label(W.label_of(c)), size = o.size, room = o.room })
end

-- ---- a spin box ----

-- The value box of a spinner: its two arrows at its ends; its left half steps down, its right half up.
function W.spinbox(c, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local k = key_of(c)
  local dis = c.state == "disabled"
  local locked = c.locked
  st.sunken(x, y, w, h, (dis or locked) and C.field_off or C.field)
  local aw = math.min(math.floor(h * 0.9), math.floor(w * 0.25))
  local hk = is_hot(k)
  for side = 0, 1 do
    local ax = side == 0 and x + 1 or x + w - 1 - aw
    gfx.gradient(ax, y + 1, aw, h - 2, C.face1, hk and C.hover2 or C.face2)
    gfx.rect(side == 0 and ax + aw - 1 or ax, y + 1, 1, h - 2, C.frame)
    local s = math.min(aw, h) * 0.55
    st.tri(side == 0 and "left" or "right", ax + (aw - s) / 2, y + (h - s) / 2, s, (dis or locked) and C.disabled or C.ink)
  end
  local fs = o.size or st.fs(13)
  local v = txt.trim(c.value or "")
  if v == "" then v = "—" end
  st.textv(o.font or st.f.mono, fs, x + aw + 3, y, w - 2 * aw - 6, h, v, dis and C.disabled or C.ink, "center")
  if hot.focus == k then st.frame(x - 2, y - 2, w + 4, h + 4, C.focus, 2) end
  if not dis then zone(c, x, y, w, h, win) end
end

-- A spinner with its caption at its left when the game writes one. o.right: its box ends there (before buttons the game
-- puts over its right end), moved left as far as its caption lets it.
function W.spinner(c, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local fs = o.size or st.fs(13)
  local cap = txt.trim(c.caption or "")
  local shows_cap = cap ~= "" and (c.text or ""):find(cap, 1, true) ~= nil
  if o.caption == false then shows_cap = false end
  local right = math.min(x + w, o.right or x + w)
  local bw
  if shows_cap then
    bw = o.box or math.max(math.min(w * 0.55, st.px(280)), math.min(w, st.px(120)))
    local cx = math.max(x, o.cap_x or x)
    if o.right then
      bw = math.min(bw, right - x)
      local ce = cx + st.tw(st.f.regular, fs, txt.label(cap)) + st.px(8)
      if right - bw < ce then bw = math.max(right - ce, math.min(right - x, st.px(120))) end
    end
    st.textv(st.f.regular, fs, cx, y, right - bw - st.px(8) - cx, h, txt.label(cap), c.state == "disabled" and C.disabled or C.ink)
  else
    bw = math.min(o.box or w, right - x)
  end
  W.spinbox(c, right - bw, y, bw, h, win, o)
end

-- ---- a track bar ----

function W.slider(c, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local k = key_of(c)
  local fs = o.size or st.fs(13)
  local dis = c.state == "disabled"
  local cap = txt.label(c.caption or "")
  local tx, tw = x, w
  if cap ~= "" and o.caption ~= false then
    local lw = math.min(w * 0.4, st.tw(st.f.regular, fs, cap) + st.px(10))
    st.textv(st.f.regular, fs, x, y, lw - st.px(6), h, cap, dis and C.disabled or C.ink)
    tx, tw = x + lw, w - lw
  end
  local vw = math.min(tw * 0.3, st.tw(st.f.mono, fs, "00000") + st.px(8))
  tw = tw - vw
  local ty = y + h / 2 - 2
  st.sunken(tx, ty, tw, 4)
  local share = math.max(0, math.min(1, c.share or 0))
  gfx.rect(tx + 1, ty + 1, (tw - 2) * share, 2, C.sel)
  -- ticks
  for i = 0, 10 do
    gfx.rect(tx + (tw - 1) * i / 10, y + h - math.max(3, st.px(4)), 1, math.max(2, st.px(3)), C.ink5)
  end
  local thw, thh = math.max(6, st.px(10)), math.min(h - 2, st.px(18))
  local thx = tx + (tw - thw) * share
  st.face(thx, y + (h - thh) / 2 - 1, thw, thh, C.face1, is_hot(k) and C.hover2 or C.face2, C.face_border2)
  st.textv(st.f.mono, fs, tx + tw + 4, y, vw - 4, h, txt.trim(c.value or ""), dis and C.disabled or C.ink, "right")
  if hot.focus == k then st.frame(tx - 3, y, tw + 6, h, C.focus, 1) end
  if not dis then zone(c, tx, y, tw, h, win, { track = { x = tx, w = tw }, drag_slider = true }) end
end

-- ---- an edit box ----

function W.textbox(c, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local k = key_of(c)
  local fs = o.size or st.fs(13)
  st.sunken(x, y, w, h)
  local t = c.value or ""
  if c.typing and math.floor(sys.time() * 2) % 2 == 0 then t = t .. "|" end
  st.push_clip(x + 2, y, w - 4, h)
  local tw = st.tw(st.f.regular, fs, t)
  local tx = x + st.px(5)
  if tw > w - st.px(10) then tx = x + w - st.px(5) - tw end
  if t == "" and o.placeholder then
    st.textv(st.f.regular, fs, tx, y, w - st.px(10), h, o.placeholder, C.ink5)
  else
    gfx.text(st.f.regular, fs, tx, st.vc(st.f.regular, fs, y, h), t, C.ink)
  end
  st.pop_clip()
  if c.typing or hot.focus == k then st.frame(x - 1, y - 1, w + 2, h + 2, C.focus, c.typing and 2 or 1) end
  if c.state ~= "disabled" then zone(c, x, y, w, h, win) end
end

-- ---- a list view ----

-- A list: its rows (the columns the page writes, each sized to its texts), its selection, its bar; header: its columns'
-- titles. Returns the rows' geometry.
function W.list(c, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local k = key_of(c)
  st.sunken(x, y, w, h)
  local rows = o.rows or ui.rows(c.id)
  local fs = o.size or st.fs(13)
  local rh = math.floor(st.lh(st.f.regular, fs) + st.px(6))
  local top = y + 2
  -- the header
  local ncol = 1
  for i = 1, math.min(#rows, 40) do
    local r = rows[i]
    if r.cols and #r.cols > ncol then ncol = #r.cols end
  end
  local widths
  if ncol > 1 then
    widths = {}
    local total = 0
    for j = 1, ncol do
      local m = o.header and o.header[j] and st.tw(st.f.semi, fs, o.header[j]) or 0
      for i = 1, math.min(#rows, 30) do
        local cell = rows[i].cols and rows[i].cols[j] or ""
        m = math.max(m, st.tw(j == 1 and st.f.regular or st.f.mono, fs, cell))
      end
      widths[j] = m + st.px(14)
      total = total + widths[j]
    end
    local room = w - st.px(14)
    -- the widest columns give way first
    if total > room then
      local over = total - room
      for _ = 1, 40 do
        local wj, wi = 0, 1
        for j = 1, ncol do if widths[j] > wj then wj, wi = widths[j], j end end
        local cut = math.min(over, wj * 0.2 + 1)
        widths[wi] = widths[wi] - cut
        over = over - cut
        if over <= 0 then break end
      end
    else
      widths[1] = widths[1] + (room - total)
    end
  end
  if o.header then
    gfx.gradient(x + 1, top - 1, w - 2, rh, C.bar1, C.bar2)
    gfx.rect(x + 1, top - 1 + rh, w - 2, 1, C.frame)
    local hx = x + st.px(6)
    for j = 1, math.max(1, ncol) do
      local cw = widths and widths[j] or (w - st.px(12))
      if o.header[j] then st.textv(st.f.semi, fs, hx, top - 1, cw - st.px(6), rh, o.header[j], C.ink2) end
      hx = hx + cw
      if widths and j < ncol then gfx.rect(hx - st.px(4), top + 1, 1, rh - 4, C.sep) end
    end
    top = top + rh + 1
  end
  local n = math.max(1, math.floor((y + h - 2 - top) / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  if first > math.max(1, #rows - n + 1) then first = math.max(1, #rows - n + 1) end
  st.push_clip(x + 1, y + 1, w - 2, h - 2)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = top + (i - first) * rh
    local sel = r.selected
    if sel then
      gfx.rect(x + 2, ry, w - 4 - st.px(8), rh, C.sel)
    elseif o.stripes and i % 2 == 0 then
      gfx.rect(x + 2, ry, w - 4, rh, "#F6F5F1")
    end
    local ind = st.px(6) + (r.depth or 0) * st.px(16)
    local col = sel and C.sel_text or (r.kind == "text" and C.ink2 or C.ink)
    if r.color and not sel then col = C.blue end
    if r.kind == "folder" then
      local isz = st.px(14)
      st.tri(r.open and "down" or "right", x + ind - st.px(2), ry + (rh - st.px(8)) / 2, st.px(8), sel and C.sel_text or C.ink3)
      icons.draw("folder", x + ind + st.px(8), ry + (rh - isz) / 2, isz, "#FFFFFF")
      ind = ind + st.px(26)
    elseif o.icon then
      local isz = st.px(14)
      icons.draw(o.icon, x + ind, ry + (rh - isz) / 2, isz, sel and C.sel_text or (o.icon_color or C.blue), math.max(1, st.u * 1.2))
      ind = ind + st.px(20)
    end
    if widths then
      local cx = x + st.px(6)
      for j = 1, ncol do
        local cell = r.cols[j] or ""
        local cw = widths[j]
        local xx, ww = cx, cw - st.px(6)
        if j == 1 then xx, ww = x + ind, cw - st.px(6) - (ind - st.px(6)) end
        st.textv(j == 1 and st.f.regular or st.f.mono, fs, xx, ry, ww, rh, cell, col, j == 1 and "left" or (o.align_right and "right" or "left"))
        cx = cx + cw
      end
    else
      st.textv(r.kind == "folder" and st.f.semi or st.f.regular, fs, x + ind, ry, w - ind - st.px(16), rh, r.text, col)
    end
    if sel and hot.focus == k then st.frame(x + 2, ry, w - 4 - st.px(8), rh, "#FFFFFF") end
  end
  st.pop_clip()
  if #rows == 0 and o.empty then
    st.textv(st.f.regular, fs, x + st.px(8), top, w - st.px(16), rh, o.empty, C.ink5)
  end
  -- the scroll bar (a press or a drag on it scrolls the list there)
  local bar = nil
  if #rows > n then
    local sw = st.px(8)
    local sx = x + w - 2 - sw
    gfx.rect(sx, y + 2, sw, h - 4, "#EEECE5")
    local bh = math.max(st.px(14), (h - 4) * n / #rows)
    local by = y + 2 + (h - 4 - bh) * (first - 1) / math.max(1, #rows - n)
    st.face(sx, by, sw, bh, C.face1, C.face2, C.face_border)
    bar = { x = sx - st.px(2), y = y + 2, h = h - 4, bh = bh }
  end
  if hot.focus == k then st.frame(x - 1, y - 1, w + 2, h + 2, C.focus) end
  if c.state ~= "disabled" then
    zone(c, x, y, w, h, win, { rows = true, first = first, rh = rh, rows_y = top, count = #rows, n = n, bar = bar,
      drag_bar = function(z, ev) W.bar_to(c.id, z, ev.y) end })
  end
  return { first = first, n = n, rh = rh, top = top, rows = rows }
end

-- ---- a label ----

-- A text of the page; wrapped in its box when it is tall enough.
function W.text(c, x, y, w, h, o)
  o = o or {}
  local C = st.c
  local t = o.text or W.label_of(c)
  if t == "" then return end
  if o.case ~= false then t = txt.label(t) end
  local fs = o.size or st.fs(13)
  local font = o.font or st.f.regular
  local align = o.align or "left"
  local kind = c.kind or ""
  if not o.align then
    if kind:find("ALIGN_CENTER") then align = "center" elseif kind:find("ALIGN_RIGHT") then align = "right" end
  end
  local col = o.color or C.ink
  local tw = st.tw(font, fs, t)
  local lh = st.lh(font, fs)
  if tw > w and h >= lh * 1.8 then
    local lines = st.wrap(font, fs, t, w)
    for i, l in ipairs(lines) do
      if (i - 1) * lh > h - lh * 0.5 then break end
      gfx.text(font, fs, x, y + (i - 1) * lh, gfx.fit(font, fs, l, w), col, align, w)
    end
    return
  end
  -- a short box: the text keeps its room (the game's boxes grow around their text), at most twice the box
  local ww = math.max(w, math.min(tw, w * 2, o.room or w * 2))
  local ax = x
  if align == "center" then ax = x - (ww - w) / 2 elseif align == "right" then ax = x - (ww - w) end
  st.textv(font, fs, ax, y, ww, h, t, col, align)
end

-- The pictures of a widget that are files of the game (a track's picture, a logo, a flag): its art is the theme's own.
function W.images(c, a)
  if not c.images then return end
  for _, im in ipairs(c.images) do
    if im.file then
      gfx.game_image(im.name, a.x + im.x * a.k, a.y + im.y * a.k, im.w * a.k, im.h * a.k)
    end
  end
end

-- The first file picture of a widget, drawn in a box keeping its proportions (true when one was drawn).
function W.picture_in(c, x, y, w, h)
  if not c.images then return false end
  for _, im in ipairs(c.images) do
    if im.file then
      local iw, ih = math.max(1, im.w), math.max(1, im.h)
      local k = math.min(w / iw, h / ih)
      gfx.game_image(im.name, x + (w - iw * k) / 2, y + (h - ih * k) / 2, iw * k, ih * k)
      return true
    end
  end
  return false
end

-- Any widget in a rectangle (the generic layout's way).
function W.draw(c, x, y, w, h, win, o)
  local t = c.type
  if t == "button" then W.button(c, x, y, w, h, win, o)
  elseif t == "toggle" then W.toggle(c, x, y, w, h, win, o)
  elseif t == "check" then W.check(c, x, y, w, h, win, o)
  elseif t == "spinner" then W.spinner(c, x, y, w, h, win, o)
  elseif t == "slider" then W.slider(c, x, y, w, h, win, o)
  elseif t == "textbox" then W.textbox(c, x, y, w, h, win, o)
  elseif t == "list" then W.list(c, x, y, w, h, win, o)
  elseif t == "text" then W.text(c, x, y, w, h, o)
  end
end

return W
