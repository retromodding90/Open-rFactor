-- Paddock's widgets: each widget of a page (ui.page()'s controls) drawn in the theme's style at any rectangle of the
-- screen, its region declared (ui.region) so that a press there reaches it, and the theme's input acting on it through
-- the interface (ui.press, ui.adjust, ui.select, ui.set...). The pages' layouts (generic.lua's 800 x 600 places, the
-- studio layouts, the main menu, the monitor) all draw their widgets here; the theme's own controls (a tab of the header,
-- the livery's arrows, a camera) are "hot" rectangles with a function. The pad and the keys move a focus between all of
-- them, as the pointer would.
local W = {}
W.shared = {} -- what the frame found for the layouts (the series' logo)

local st, C, F
local regions, last = {}, {} -- the frame being drawn and the last frame drawn whole: {x, y, w, h, key, c...}
local focus = nil            -- the focused region's key (a widget's id, or a hot control's key)
local hover = nil
local held = nil             -- the slider the left button holds {id}
local geo = {}               -- per widget id: what its drawing laid out (a list's rows, a slider's track)
local titles = {}            -- a page's title: the caption of what opened it
local hover_row = nil        -- the list's row under the pointer
local hover_c = nil          -- the widget under the pointer (its tooltip)

function W.init(style)
  st = style
  C, F = style.color, style.font
end

-- ---- the frame's regions ----

function W.begin_frame()
  regions = {}
  geo = {}
end

-- The frame drawn: its regions are what the input finds until the next frame is drawn whole.
function W.end_frame()
  last = regions
end

function W.reset()
  focus, hover, held, hover_c = nil, nil, nil, nil
end

local function region_of_last(key)
  for i = #last, 1, -1 do
    if last[i].key == key then return last[i] end
  end
end

local passive = false -- drawing the page under a dialog: nothing of it takes a press

function W.set_passive(on)
  passive = on
end

local function add(r)
  if passive then return r end
  regions[#regions + 1] = r
  return r
end

-- A widget's region (its id), declared to the interface too. opts.quiet: no focus, no sound (the page's background).
function W.region(c, x, y, w, h, opts)
  if passive then return end
  ui.region(c.id, x, y, w, h)
  add({ x = x, y = y, w = w, h = h, key = c.id, c = c, quiet = opts and opts.quiet })
end

-- A theme's own control: fn(fx, fy) runs when it is pressed (the pointer, the pad's cross, Enter on it). opts: adjust(dir)
-- for the wheel and the pad's left and right; turn: the pointer held there turns the 3D car (car.turn); quiet: no focus.
function W.hot(key, x, y, w, h, fn, opts)
  add({ x = x, y = y, w = w, h = h, key = key, fn = fn, adjust = opts and opts.adjust, turn = opts and opts.turn,
        quiet = opts and opts.quiet })
end

-- The widget under the pointer (or the pad's focus), for its tooltip.
function W.hovered()
  local r = focus and region_of_last(focus)
  if r and r.c then return r.c end
  return hover_c
end

function W.is_focus(key)
  return focus ~= nil and focus == key
end

function W.is_hover(key)
  return hover ~= nil and hover == key
end

function W.focus_ring(x, y, w, h, r)
  local t = st.sz(2)
  st.card(x - t - 1, y - t - 1, w + 2 * t + 2, h + 2 * t + 2, (r or st.sz(8)) + t, "#00000000", C.accent, t)
end

-- The title a page was opened with (the button's caption), else nil.
function W.title(name)
  return titles[name]
end

function W.set_title(name, title)
  if name and title and title ~= "" then titles[name] = title end
end

-- ---- texts of widgets ----

-- The text a widget's drawing writes, else its caption.
function W.label(c)
  if c.text and c.text ~= "" then return c.text end
  return c.caption or ""
end

function W.interactive(c)
  local t = c.type
  return (t == "button" or t == "toggle" or t == "check" or t == "list" or t == "spinner" or t == "slider" or t == "textbox" or t == "timeline")
end

-- ---- drawing ----

local function radius(h)
  return math.min(st.sz(10), h * 0.28)
end

-- A button. opts: primary (the accent), tab (a tab: selected underlined), selected, ghost, label, size, sub (a second
-- line), align, dark (on a dark card), icon(x, y, h, color) a function drawing its icon.
function W.button(c, x, y, w, h, opts)
  opts = opts or {}
  local dis = c.state == "disabled"
  local key = c.id
  local hot = W.is_hover(key) or W.is_focus(key)
  local size = opts.size or st.px(15)
  local label = opts.label or W.label(c)
  local r = opts.radius or radius(h)
  local fg
  if opts.tab then
    if opts.selected then gfx.rect(x + st.sz(6), y + h - st.sz(3), w - st.sz(12), st.sz(3), C.accent) end
    if hot and not opts.selected then gfx.rect(x + st.sz(6), y + h - st.sz(2), w - st.sz(12), st.sz(2), C.line) end
    fg = dis and C.dim or opts.selected and C.ink or C.muted
    local f = opts.selected and F.semi or F.medium
    st.text_in(f, st.fit_size(f, size, label, w - st.sz(12)), x + st.sz(6), y, w - st.sz(12), h, label, fg, "center")
  elseif opts.pill then
    if opts.selected then
      st.card(x, y, w, h, r, C.surface, C.line)
    elseif hot then
      st.round(x, y, w, h, r, "#E2E8F0")
    end
    fg = dis and C.dim or opts.selected and C.ink or C.muted
    local f = opts.selected and F.semi or F.medium
    st.text_in(f, st.fit_size(f, size, label, w - st.sz(16)), x + st.sz(8), y, w - st.sz(16), h, label, fg, "center")
  elseif opts.primary and not dis then
    st.round(x, y, w, h, r, hot and C.accent_hover or C.accent)
    fg = C.on_dark
    st.text_in(F.bold, st.fit_size(F.bold, size, label, w - st.sz(20)), x + st.sz(10), y, w - st.sz(20), h, label, fg, opts.align or "center")
  elseif opts.dark then
    st.round(x, y, w, h, r, hot and "#334155" or C.dark2)
    st.text_in(F.semi, st.fit_size(F.semi, size, label, w - st.sz(20)), x + st.sz(10), y, w - st.sz(20), h, label, dis and C.faint or C.on_dark, opts.align or "center")
  else
    local fill = opts.selected and C.accent_soft or hot and "#E8EDF3" or (opts.ghost and C.surface or C.soft)
    if dis then fill = C.soft2 end
    st.card(x, y, w, h, r, fill, opts.selected and C.accent or C.line, opts.selected and st.sz(2) or 1)
    fg = dis and C.dim or C.ink
    if opts.sub then
      local lh = st.lh(F.bold, size)
      local ss = st.px(13)
      local lh2 = st.lh(F.body, ss)
      local ty = y + (h - lh - lh2) / 2
      local pad = st.sz(16)
      gfx.text(F.bold, size, x + pad, ty, gfx.fit(F.bold, size, label, w - 2 * pad), fg)
      gfx.text(F.body, ss, x + pad, ty + lh, gfx.fit(F.body, ss, opts.sub, w - 2 * pad), C.muted)
    else
      local tx, tw = x + st.sz(10), w - st.sz(20)
      if opts.icon then
        local ih = math.min(h * 0.5, size * 1.2)
        local lw = math.min(tw, (gfx.measure(F.semi, size, label)))
        local total = ih + st.sz(8) + lw
        local ix = opts.align == "left" and tx or x + (w - total) / 2
        opts.icon(ix, y + (h - ih) / 2, ih, fg)
        st.text_in(F.semi, size, ix + ih + st.sz(8), y, lw + 2, h, label, fg, "left")
      else
        st.text_in(F.semi, st.fit_size(F.semi, size, label, tw), tx, y, tw, h, label, fg, opts.align or "center")
      end
    end
  end
  if not dis then W.region(c, x, y, w, h) end
  if W.is_focus(key) then W.focus_ring(x, y, w, h, r) end
end

-- A list: its rows (ui.rows), the selected one marked, a bar when they do not all show. opts: cols (the columns'
-- shares of the width, from the left) or starts (where each column starts, fractions of the width), header (the
-- columns' titles), row (the row's height), size.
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
  local rows = ui.rows(c.id)
  local size = opts.size or st.px(14)
  local lh = st.lh(F.medium, size)
  local rh = math.floor(opts.row or (lh + st.sz(14)))
  local hy = y
  st.card(x, y, w, h, st.sz(10), C.surface, W.is_focus(c.id) and C.accent or C.line)
  local pad = st.sz(14)
  -- the columns' places: from starts (fractions), else from the shares
  local function col_at(k, n)
    if opts.starts then
      local a = opts.starts[k] or 1
      local b = opts.starts[k + 1] or 1
      if k == 1 then a = 0 end
      return a, math.max(0.02, b - a)
    end
    local acc = 0
    for i = 1, k - 1 do acc = acc + (opts.cols and opts.cols[i] or 1 / n) end
    return acc, opts.cols and opts.cols[k] or 1 / n
  end
  if opts.header then
    local hs = st.px(12)
    local hh = math.floor(st.lh(F.semi, hs) + st.sz(14))
    local cx = x + pad
    local cw = w - 2 * pad
    for k, title in ipairs(opts.header) do
      local a, share = col_at(k, #opts.header)
      st.text_in(F.semi, hs, cx + a * cw, y, share * cw - st.sz(6), hh, lang.upper(title), C.muted)
    end
    gfx.rect(x + 1, y + hh, w - 2, 1, C.line_soft)
    hy = y + hh
  end
  local inner = h - (hy - y) - st.sz(8)
  local n = math.max(1, math.floor(inner / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  local top = hy + st.sz(4)
  gfx.clip(x + 1, top, w - 2, h - (top - y) - 1)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = top + (i - first) * rh
    if r.selected then
      gfx.rect(x + 1, ry, w - 2, rh, C.accent_soft)
      gfx.rect(x + 1, ry, st.sz(4), rh, C.accent)
    elseif W.is_hover(c.id) and hover_row == i then
      gfx.rect(x + 1, ry, w - 2, rh, C.soft2)
    end
    if i < first + n - 1 and i < #rows then gfx.rect(x + pad, ry + rh - 1, w - 2 * pad, 1, C.row) end
    local ind = pad + (r.depth or 0) * st.sz(16)
    if r.kind == "folder" then
      st.chevron(x + ind + st.sz(5), ry + rh / 2, st.sz(10), r.open and "down" or "right", r.open and C.accent or C.faint)
      ind = ind + st.sz(18)
    end
    local col = r.kind == "text" and C.faint or (r.owned == false) and C.muted or C.ink
    local font = r.selected and F.semi or F.medium
    local cols = r.cols
    if cols and #cols > 1 then
      local cw = w - ind - pad
      for k, t in ipairs(cols) do
        local a, share = col_at(k, #cols)
        local tx = x + ind + a * cw
        if a < 1 then
          st.text_in(k == 1 and font or F.body, size, tx, ry, math.min(share, 1 - a) * cw - st.sz(6), rh, t, k == 1 and col or C.muted)
        end
      end
    else
      st.text_in(font, size, x + ind, ry, w - ind - pad, rh, r.text or "", col)
    end
  end
  gfx.unclip()
  -- the bar (a press or a drag on its strip scrolls the list there)
  local bar = nil
  if #rows > n then
    local track = h - (top - y) - st.sz(8)
    local bh = math.max(st.sz(18), track * n / #rows)
    local by = top + (track - bh) * (first - 1) / math.max(1, #rows - n)
    st.round(x + w - st.sz(7), by, st.sz(4), bh, st.sz(2), held == c.id and C.accent or C.dim)
    bar = { x = x + w - st.sz(14), y = top, h = track, bh = bh }
  end
  geo[c.id] = { kind = "list", first = first, rh = rh, n = n, y = top, rows = #rows, x = x, w = w, bar = bar }
  if c.state ~= "disabled" then W.region(c, x, y, w, h) end
  return #rows, n
end

-- A spinner's box: the value between its two arrows (the left half steps it down, the right half up).
function W.spinner(c, x, y, w, h, opts)
  opts = opts or {}
  local key = c.id
  local hot = W.is_hover(key) or W.is_focus(key)
  local dis = c.state == "disabled" or c.locked
  local r = radius(h)
  st.card(x, y, w, h, r, hot and "#E8EDF3" or C.soft, W.is_focus(key) and C.accent or C.line, W.is_focus(key) and st.sz(2) or 1)
  local aw = math.min(h, w * 0.22)
  local col = dis and C.dim or C.accent
  local cs = math.min(h * 0.34, st.sz(12))
  st.chevron(x + aw * 0.5, y + h / 2, cs, "left", col)
  st.chevron(x + w - aw * 0.5, y + h / 2, cs, "right", col)
  local value = c.value or ""
  if value == "" and c.text and c.text ~= "" and c.text ~= c.caption then value = c.text end
  if value == "" then value = "–" end
  st.text_in(F.semi, opts.size or st.px(14), x + aw, y, w - 2 * aw, h, value, dis and C.muted or C.ink, "center")
  if c.state ~= "disabled" then W.region(c, x, y, w, h) end
end

-- A slider: its track, the share filled in the accent, its knob and its value.
function W.slider(c, x, y, w, h, opts)
  opts = opts or {}
  local key = c.id
  local size = opts.size or st.px(13)
  local vw = opts.value_w or math.min(w * 0.28, size * 4.5)
  local tw = w - vw - st.sz(10)
  local tx = x + st.sz(4)
  local th = math.max(st.sz(6), 4)
  local ty = y + (h - th) / 2
  local share = math.max(0, math.min(1, c.share or 0))
  st.round(tx, ty, tw, th, th / 2, C.line_soft)
  st.round(tx, ty, math.max(th, tw * share), th, th / 2, c.state == "disabled" and C.dim or C.accent)
  local kr = math.min(h * 0.36, st.sz(10))
  local kx = tx + tw * share
  st.circle(kx, y + h / 2, kr + 1, (W.is_hover(key) or W.is_focus(key)) and C.accent or C.floor_line)
  st.circle(kx, y + h / 2, kr - 1, C.surface)
  local value = c.value or ""
  st.text_in(F.semi, size, x + w - vw, y, vw, h, value, C.ink, "right")
  geo[c.id] = { kind = "slider", tx = tx, tw = tw }
  if c.state ~= "disabled" then W.region(c, x, y, w, h) end
  if W.is_focus(key) then W.focus_ring(x, y, w, h, radius(h)) end
end

-- A check box, as the studio's switch: a pill, its knob on the right when on.
function W.check(c, x, y, w, h, opts)
  local key = c.id
  local sh = math.min(h * 0.7, st.sz(24))
  local sw = sh * 1.8
  local sx = x + w - sw
  if opts and opts.left then sx = x end
  local sy = y + (h - sh) / 2
  local on = c.on
  local dis = c.state == "disabled" or c.locked
  st.round(sx, sy, sw, sh, sh / 2, on and (dis and C.accent_line or C.accent) or (W.is_hover(key) and C.dim or C.floor_line))
  st.circle(on and sx + sw - sh / 2 or sx + sh / 2, sy + sh / 2, sh / 2 - st.sz(3), C.surface)
  if opts and opts.label then
    st.text_in(F.medium, opts.size or st.px(14), opts.left and sx + sw + st.sz(10) or x, y, w - sw - st.sz(10), h, opts.label, C.ink)
  end
  if c.state ~= "disabled" then W.region(c, x, y, w, h) end
  if W.is_focus(key) then W.focus_ring(sx, sy, sw, sh, sh / 2) end
end

-- A text box: its value, a caret while it has the keyboard.
function W.textbox(c, x, y, w, h, opts)
  opts = opts or {}
  local key = c.id
  local active = c.typing or W.is_focus(key)
  st.card(x, y, w, h, radius(h), C.surface, active and C.accent or C.line, active and st.sz(2) or 1)
  local size = opts.size or st.px(14)
  local t = c.value or ""
  local pad = st.sz(12)
  gfx.clip(x + pad / 2, y, w - pad, h)
  local tw = gfx.measure(F.medium, size, t)
  local tx = x + pad
  if tw > w - 2 * pad then tx = x + w - pad - tw end
  local lh = st.lh(F.medium, size)
  if t == "" and opts.placeholder and not c.typing then
    gfx.text(F.body, size, x + pad, y + (h - lh) / 2, gfx.fit(F.body, size, opts.placeholder, w - 2 * pad), C.dim)
  else
    gfx.text(F.medium, size, tx, y + (h - lh) / 2, t, C.ink)
  end
  if c.typing and math.floor(sys.time() * 2) % 2 == 0 then
    gfx.rect(tx + tw + 1, y + (h - lh) / 2, st.sz(2), lh, C.accent)
  end
  gfx.unclip()
  if c.state ~= "disabled" then W.region(c, x, y, w, h) end
end

-- The replay studio's timeline: a track, the press at a fraction of it.
function W.timeline(c, x, y, w, h)
  st.round(x, y + h / 2 - st.sz(3), w, st.sz(6), st.sz(3), C.line_soft)
  for _, im in ipairs(c.images or {}) do
    if im.file then gfx.game_image(im.name, x + (im.x - c.x) / math.max(1, c.w) * w, y, im.w / math.max(1, c.w) * w, h) end
  end
  if c.state ~= "disabled" then W.region(c, x, y, w, h) end
end

-- A text of a page: its words in a box (several lines when it is tall enough).
function W.text(c, x, y, w, h, opts)
  opts = opts or {}
  local t = opts.label or W.label(c)
  if t == "" then return end
  local font = opts.font or F.medium
  local size = opts.size or st.px(14)
  local col = opts.color or C.ink
  local align = opts.align
  if not align then
    if c.kind and c.kind:find("ALIGN_CENTER") then align = "center" elseif c.kind and c.kind:find("ALIGN_RIGHT") then align = "right" else align = "left" end
  end
  local tw, lh = gfx.measure(font, size, t)
  local one = st.lh(font, size)
  if tw > w and h >= one * 1.9 then
    return W.wrap(font, size, x, y, w, h, t, col, align)
  end
  st.text_in(font, size, x, y, w, math.max(h, one), t, col, align)
end

-- A text cut into lines at its spaces to fit w (and its own line feeds), as many as h holds.
function W.wrap(font, size, x, y, w, h, t, col, align)
  local one = st.lh(font, size)
  local ly = y
  for para in (t .. "\n"):gmatch("(.-)\n") do
    local line = ""
    for word in para:gmatch("%S+") do
      local try = line == "" and word or (line .. " " .. word)
      if gfx.measure(font, size, try) > w and line ~= "" then
        if ly + one > y + h + 1 then return ly - y end
        gfx.text(font, size, x, ly, line, col, align or "left", w)
        ly = ly + one
        line = word
      else
        line = try
      end
    end
    if line ~= "" then
      if ly + one > y + h + 1 then return ly - y end
      gfx.text(font, size, x, ly, gfx.fit(font, size, line, w), col, align or "left", w)
      ly = ly + one
    end
  end
  return ly - y
end

-- The pictures a widget shows that are files of the game (a track's picture, a flag, a logo) in its rectangle.
function W.images(c, x, y, w, h)
  if not c.images then return false end
  local drew = false
  local sx = w / math.max(1, c.w)
  local sy = h / math.max(1, c.h)
  for _, im in ipairs(c.images) do
    if im.file then
      gfx.game_image(im.name, x + (im.x - c.x) * sx, y + (im.y - c.y) * sy, im.w * sx, im.h * sy)
      drew = true
    end
  end
  return drew
end

-- Any widget in its rectangle, by its type.
function W.control(c, x, y, w, h, opts)
  local t = c.type
  if t == "button" or t == "toggle" then
    W.button(c, x, y, w, h, opts)
  elseif t == "list" then
    W.list(c, x, y, w, h, opts)
  elseif t == "spinner" then
    W.spinner(c, x, y, w, h, opts)
  elseif t == "slider" then
    W.slider(c, x, y, w, h, opts)
  elseif t == "check" then
    W.check(c, x, y, w, h, opts)
  elseif t == "textbox" then
    W.textbox(c, x, y, w, h, opts)
  elseif t == "timeline" then
    W.timeline(c, x, y, w, h)
  elseif t == "showroom" then
    car.view(x, y, w, h)
  elseif t == "view" then
    st.round(x, y, w, h, st.sz(8), C.dark)
    gfx.view(x, y, w, h)
  elseif t == "picture" then
    W.images(c, x, y, w, h)
  elseif t == "text" then
    W.text(c, x, y, w, h, opts)
  end
end

-- ---- input ----

local function by_id(page, id)
  for _, c in ipairs(page.controls) do
    if c.id == id then return c end
  end
end

local function region_at(x, y)
  for i = #last, 1, -1 do
    local r = last[i]
    if x >= r.x and x < r.x + r.w and y >= r.y and y < r.y + r.h then return r end
  end
end

local function region_of(key)
  for i = #last, 1, -1 do
    if last[i].key == key then return last[i] end
  end
end

-- The press of a widget at a point (fx, fy: its fractions of the region; ev the pointer when there is one).
local function act(c, r, fx, fy, ev)
  local t = c.type
  if t == "button" or t == "toggle" or t == "check" or t == "textbox" then
    ui.press(c.id)
  elseif t == "timeline" then
    ui.press(c.id, fx, fy)
  elseif t == "spinner" then
    ui.adjust(c.id, fx < 0.5 and -1 or 1)
  elseif t == "slider" then
    local g = geo[c.id]
    if g and g.kind == "slider" and ev then ui.set(c.id, (ev.x - g.tx) / math.max(1, g.tw)) else ui.adjust(c.id, fx < 0.5 and -1 or 1) end
  elseif t == "list" then
    local g = geo[c.id]
    if g and g.kind == "list" and ev and g.bar and ev.x >= g.bar.x then
      bar_to(c.id, g, ev.y)
    elseif g and g.kind == "list" and ev then
      local row = g.first + math.floor((ev.y - g.y) / g.rh)
      if ev.y >= g.y and row >= g.first and row < g.first + g.n and row <= g.rows then ui.select(c.id, row) end
    elseif c.count and c.count > 0 then
      local row = (c.selected or 0) + 1
      if row > c.count then row = 1 end
      ui.select(c.id, row)
    end
  end
end

-- The pad's focus moves to the nearest region that way.
local turning = false

local function move_focus(dx, dy)
  local cur = focus and region_of(focus)
  local cx, cy
  if cur then
    cx, cy = cur.x + cur.w / 2, cur.y + cur.h / 2
  else
    local scr = sys.screen()
    cx, cy = dx < 0 and scr.w or dx > 0 and 0 or scr.w / 2, dy < 0 and scr.h or dy > 0 and 0 or scr.h / 2
  end
  local best, bestd = nil, 1e12
  for _, r in ipairs(last) do
    if r.key ~= focus and not r.quiet then
      local x, y = r.x + r.w / 2, r.y + r.h / 2
      local ex, ey = x - cx, y - cy
      local along = ex * dx + ey * dy
      if along > 1 then
        local d = along + math.abs(ex * dy + ey * dx) * 3
        if d < bestd then best, bestd = r.key, d end
      end
    end
  end
  if best then
    focus = best
    if type(best) == "number" then ui.sound(best, false) end
    return true
  end
  return false
end

function W.input(ev, page)
  if ev.type == "move" then
    local r = region_at(ev.x, ev.y)
    local key = r and r.key
    if r and r.quiet then key = nil end
    if key ~= hover and type(key) == "number" then ui.sound(key, false) end
    hover = key
    hover_c = r and r.c or nil
    if turning then car.turn(true, ev.x, ev.y) end
    if r and r.c and r.c.type == "list" then
      local g = geo[r.key]
      if g and g.kind == "list" then hover_row = g.first + math.floor((ev.y - g.y) / g.rh) end
    end
    if held then
      local g = geo[held]
      if g and g.kind == "slider" then ui.set(held, (ev.x - g.tx) / math.max(1, g.tw)) end
      if g and g.kind == "list" and g.bar then bar_to(held, g, ev.y) end
    end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    local r = region_at(ev.x, ev.y)
    if not r then return false end
    focus = nil
    if r.turn then
      turning = true
      car.turn(true, ev.x, ev.y)
      return true
    end
    if r.fn then
      r.fn((ev.x - r.x) / math.max(1, r.w), (ev.y - r.y) / math.max(1, r.h))
      return true
    end
    local c = by_id(page, r.key)
    if not c then return false end
    act(c, r, (ev.x - r.x) / math.max(1, r.w), (ev.y - r.y) / math.max(1, r.h), ev)
    if c.type == "slider" then held = c.id end
    local g = c.type == "list" and geo[c.id]
    if g and g.bar and ev.x >= g.bar.x then held = c.id end
    return true
  end
  if ev.type == "up" then
    held = nil
    if turning then
      turning = false
      car.turn(false, ev.x, ev.y)
      return true
    end
    return false
  end
  if ev.type == "wheel" then
    local r = region_at(ev.x, ev.y)
    local c = r and r.c
    if c and c.type == "list" then
      ui.scroll(c.id, -ev.dir)
      return true
    end
    if c and (c.type == "spinner" or c.type == "slider") then
      ui.adjust(c.id, ev.dir)
      return true
    end
    if r and r.adjust then
      r.adjust(ev.dir)
      return true
    end
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local b = ev.button or ev.key
    local r = focus and region_of(focus)
    local c = r and r.c
    if c and c.type == "list" and (b == "up" or b == "down") then
      local row = (c.selected or 0) + (b == "up" and -1 or 1)
      if row >= 1 and row <= (c.count or 0) then
        ui.select(c.id, row)
        return true
      end
    end
    if b == "up" then return move_focus(0, -1) or true end
    if b == "down" then return move_focus(0, 1) or true end
    if (b == "pageup" or b == "pagedown") and c and c.type == "list" then
      local g = geo[c.id]
      ui.scroll(c.id, (b == "pageup" and -1 or 1) * (g and g.n or 5))
      return true
    end
    if (b == "left" or b == "right") and c and (c.type == "spinner" or c.type == "slider") then
      ui.adjust(c.id, b == "left" and -1 or 1)
      return true
    end
    if (b == "left" or b == "right") and r and r.adjust then
      r.adjust(b == "left" and -1 or 1)
      return true
    end
    if b == "left" then return move_focus(-1, 0) or true end
    if b == "right" then return move_focus(1, 0) or true end
    if (b == "cross" or b == "enter" or b == "space") and r then
      if r.fn then
        r.fn(0.5, 0.5)
      elseif c then
        act(c, r, 0.5, 0.5, nil)
      end
      return true
    end
  end
  return false
end

return W
