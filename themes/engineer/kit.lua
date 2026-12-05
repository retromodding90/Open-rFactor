-- Engineer's widgets and their input: each widget of a page drawn the station's way (a metal button, a spinner with its
-- minus and plus, a slider, a check, a text box, a list), declared where it was drawn (ui.region: the theme's own input
-- and the test word themetest find it there) and acted on through the interface (ui.press, ui.adjust...). The layouts
-- (generic.lua, sheet.lua, pages/*.lua) draw with these, and main.lua gives them the input.
local kit = {}
local st, C, F, px, fs

local hits = {}        -- this frame's areas that take a press, in the order drawn (the last on top)
local hover_key = nil  -- the area under the pointer
local focus_key = nil  -- the area the pad's cross and Enter press (moved by the arrows)
local held = nil       -- the area the left button holds (a slider, the 3D car)
local page_name = nil
kit.titles = {}        -- a page's title: the caption of the button that opened it (the game's translation)
kit.inert = false      -- drawing the page under a dialog: nothing takes a press

function kit.init(style)
  st = style
  C, F, px, fs = style.color, style.font, style.px, style.fs
end

-- A new frame: the areas start again; another page forgets the focus.
function kit.begin(name)
  if name ~= page_name then
    page_name = name
    focus_key, hover_key, held = nil, nil, nil
  end
  hits = {}
  kit.drawn = {}
end

function kit.reset()
  focus_key, hover_key, held = nil, nil, nil
end

-- An area that takes a press: t = {key, x, y, w, h, id (a widget: its region), act(ev, fx, fy), wheel(dir),
-- adjust(dir) (the pad's left and right), drag(ev, phase) (held), nav = false (the pad's focus skips it)}.
kit.drawn = {}         -- the widgets drawn this frame where they take a press (by id)

kit.clip = nil         -- a rectangle the areas are cut to (a sheet that scrolls)

function kit.hit(t)
  if kit.inert then return t end
  local cl = kit.clip
  if cl then
    local x0, y0 = math.max(t.x, cl.x), math.max(t.y, cl.y)
    local x1, y1 = math.min(t.x + t.w, cl.x + cl.w), math.min(t.y + t.h, cl.y + cl.h)
    if x1 <= x0 or y1 <= y0 then return t end
    t.x, t.y, t.w, t.h = x0, y0, x1 - x0, y1 - y0
  end
  hits[#hits + 1] = t
  if t.id then
    ui.region(t.id, t.x, t.y, t.w, t.h)
    kit.drawn[t.id] = true
  elseif t.name then
    -- a button of the theme's own, named for the interface (themeflow presses "go")
    ui.region(t.name, t.x, t.y, t.w, t.h)
  end
  return t
end

function kit.hot(key)
  return key ~= nil and hover_key == key
end

function kit.focused(key)
  return key ~= nil and focus_key == key
end

function kit.focus(key)
  focus_key = key
end


-- ---- texts of a widget ----

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end
kit.trim = trim

-- What a widget writes (its value or its own texts), else its caption.
function kit.label_of(c)
  if not c then return "" end
  if c.text and trim(c.text) ~= "" then return trim(c.text) end
  return trim(c.caption)
end

function kit.key_of(c)
  return "w" .. c.id
end

local function inside(h, x, y)
  return x >= h.x and y >= h.y and x < h.x + h.w and y < h.y + h.h
end

local function hit_at(x, y)
  for i = #hits, 1, -1 do
    if inside(hits[i], x, y) then return hits[i] end
  end
end

local function by_key(key)
  if not key then return nil end
  for i = #hits, 1, -1 do
    if hits[i].key == key then return hits[i] end
  end
end

-- An area of the frame has the focus (Enter and Cross press it).
function kit.has_focus()
  return by_key(focus_key) ~= nil
end

-- ---- the widgets ----

-- A press of a widget button: what it opens keeps its caption as its title.
local function press(c, fx, fy)
  if c.targets and c.targets[1] then
    local l = kit.label_of(c)
    if l ~= "" then kit.titles[c.targets[1]] = l end
  end
  ui.press(c.id, fx, fy)
end
kit.press = press

-- A button (or a toggle): opts.label, opts.primary (the cyan one), opts.key (its key cap), opts.on, opts.size,
-- opts.align, opts.icon.
function kit.button(c, x, y, w, h, opts)
  opts = opts or {}
  local key = opts.hkey or kit.key_of(c)
  local dis = c.state == "disabled"
  local label = opts.label or kit.label_of(c)
  if opts.upper then label = lang.upper(label) end
  local state = { hot = kit.hot(key), focus = kit.focused(key), on = opts.on or (c.type == "toggle" and c.on), disabled = dis,
                  size = opts.size, align = opts.align, font = opts.font }
  if opts.primary then
    st.primary(x, y, w, h, label, opts.key, state)
    if kit.focused(key) then st.frame(x - 2, y - 2, w + 4, h + 4, C.accent_line) end
  elseif opts.flat then
    if state.hot or state.focus or state.on then
      gfx.gradient(x, y, w, h, state.on and C.accent_a18 or "#FFFFFF10", "#FFFFFF00", false)
    end
    if state.on then gfx.rect(x, y, px(3), h, C.accent) end
    local fz = st.fit_size(state.on and F.bold or F.medium, fs(opts.size or 15), label, w - px(24))
    st.vtext(state.on and F.bold or F.medium, fz, x + px(opts.indent or 18), y, h, gfx.fit(F.medium, fz, label, w - px(30)),
      dis and C.dim or (state.on and "#FFFFFF" or C.text2))
    if state.focus then st.frame(x, y, w, h, C.accent_line) end
  else
    st.button(x, y, w, h, label, state)
  end
  if not dis then
    kit.hit({ key = key, x = x, y = y, w = w, h = h, id = c.id, act = function() press(c) end })
  end
end

-- A spinner: its caption (opts.caption, or none with false), then its box: minus, the value, plus. The box is its region
-- (its left half steps down, its right half up, as the game's arrows).
function kit.spinner(c, x, y, w, h, opts)
  opts = opts or {}
  local key = kit.key_of(c)
  local cap = opts.caption
  if cap == nil then cap = trim(c.caption) end
  local bw = opts.box_w or w
  local bx = x + w - bw
  if cap and cap ~= "" and bw < w then
    local cz = fs(opts.cap_size or 14)
    cz = math.min(cz, math.max(11, math.floor(h * 0.62)))
    st.vtext(F.medium, cz, x, y, h, gfx.fit(F.medium, cz, cap, bx - x - px(8)), C.text2)
  end
  local dis = c.state == "disabled" or c.locked
  local hot, foc = kit.hot(key), kit.focused(key)
  local bh = h
  local r = px(3)
  local vx, vw
  if opts.compact then
    -- the sheet's cell: one box, its minus and plus as zones at its ends
    local az = math.min(bh * 0.9, bw * 0.22)
    st.rbox(bx, y, bw, bh, r, foc and C.accent or (hot and C.text2 or C.btn_line), dis and "#121417" or C.well)
    gfx.rect(bx + 1, y + 1, az - 1, bh - 2, hot and "#3A4048" or "#23272D")
    gfx.rect(bx + bw - az, y + 1, az - 1, bh - 2, hot and "#3A4048" or "#23272D")
    local col = dis and C.dim or C.text2
    local m = math.max(px(4), az * 0.28)
    local t = math.max(1, px(1.4))
    gfx.rect(bx + m, y + bh / 2 - t / 2, az - 2 * m, t, col)
    gfx.rect(bx + bw - az + m, y + bh / 2 - t / 2, az - 2 * m, t, col)
    gfx.rect(bx + bw - az / 2 - t / 2, y + bh / 2 - (az / 2 - m), t, az - 2 * m, col)
    vx, vw = bx + az, bw - 2 * az
  else
    -- the minus and the plus: small metal buttons
    local b = math.min(bh, math.max(px(18), bh))
    local function arrow(ax, plus)
      st.rbox(ax, y, b, bh, r, C.btn_line, dis and { "#1E2226", "#16181B" } or { C.btn_top, C.btn_bot })
      local col = dis and C.dim or C.text
      local m = math.max(px(5), b * 0.3)
      local t = math.max(1, px(1.6))
      gfx.rect(ax + m, y + bh / 2 - t / 2, b - 2 * m, t, col)
      if plus then gfx.rect(ax + b / 2 - t / 2, y + bh / 2 - (b / 2 - m), t, b - 2 * m, col) end
    end
    arrow(bx, false)
    arrow(bx + bw - b, true)
    vx, vw = bx + b + px(4), bw - 2 * b - px(8)
    st.rbox(vx, y, vw, bh, r, foc and C.accent or (hot and C.btn_line or C.well_line), C.well)
  end
  local value = opts.text or trim(c.value or c.text)
  if value == "" then value = "—" end
  local vz = math.min(fs(opts.size or 14), math.max(11, math.floor(bh * 0.6)))
  vz = st.fit_size(F.mono_m, vz, value, vw - px(6))
  st.vtext(F.mono_m, vz, vx, y, bh, gfx.fit(F.mono_m, vz, value, vw - px(4)), dis and C.dim or (opts.color or C.text), "center", vw)
  if c.state ~= "disabled" then
    kit.hit({ key = key, x = bx, y = y, w = bw, h = bh, id = c.id,
      act = function(ev, fx) ui.adjust(c.id, fx < 0.5 and -1 or 1) end,
      wheel = function(dir) ui.adjust(c.id, dir) end,
      adjust = function(dir) ui.adjust(c.id, dir) end })
  end
  return bx, bw
end

-- A slider: its caption, its track (the share in the accent, its knob) and its value; held, it follows the pointer.
function kit.slider(c, x, y, w, h, opts)
  opts = opts or {}
  local key = kit.key_of(c)
  local cap = opts.caption
  if cap == nil then cap = trim(c.caption) end
  local cz = math.min(fs(14), math.max(11, math.floor(h * 0.62)))
  local tx, tw = x, w
  if cap and cap ~= "" then
    local lw = opts.cap_w or math.min(w * 0.4, gfx.measure(F.medium, cz, cap) + px(12))
    st.vtext(F.medium, cz, x, y, h, gfx.fit(F.medium, cz, cap, lw - px(8)), C.text2)
    tx, tw = x + lw, w - lw
  end
  local value = trim(c.value)
  local vz = fs(13)
  local vw = value ~= "" and math.min(tw * 0.35, math.max(px(48), gfx.measure(F.mono_m, vz, value) + px(10))) or 0
  local trk = tw - vw
  local share = math.max(0, math.min(1, c.share or 0))
  local cy = y + h / 2
  local th = math.max(2, px(2))
  gfx.rect(tx, cy - th / 2, trk, th, C.btn_line)
  gfx.rect(tx, cy - th / 2, trk * share, th, C.accent)
  local kw, kh = px(12), math.min(h - 2, px(18))
  local hot, foc = kit.hot(key), kit.focused(key)
  local kx = tx + trk * share - kw / 2
  if foc or hot then gfx.rect(kx - px(3), cy - kh / 2 - px(3), kw + px(6), kh + px(6), "#00C2FF40") end
  st.rrect(kx, cy - kh / 2, kw, kh, px(2), c.state == "disabled" and C.dim or (foc and C.accent or C.text))
  if vw > 0 then
    gfx.text(F.mono_m, vz, tx + tw, y + (h - st.line_h(F.mono_m, vz)) / 2, gfx.fit(F.mono_m, vz, value, vw - px(4)), C.text, "right")
  end
  if c.state ~= "disabled" then
    local function set(ev)
      if ev then ui.set(c.id, math.max(0, math.min(1, (ev.x - tx) / math.max(1, trk)))) end
    end
    kit.hit({ key = key, x = tx, y = y, w = tw, h = h, id = c.id,
      act = function(ev, fx) if ev then set(ev) else ui.adjust(c.id, fx < 0.5 and -1 or 1) end end,
      drag = function(ev, phase) if phase ~= "up" then set(ev) end end,
      wheel = function(dir) ui.adjust(c.id, dir) end,
      adjust = function(dir) ui.adjust(c.id, dir) end })
  end
end

-- A check box: its box (the accent when on), its caption after it.
function kit.check(c, x, y, w, h, opts)
  opts = opts or {}
  local key = kit.key_of(c)
  local cz = math.min(fs(14), math.max(11, math.floor(h * 0.62)))
  local b = math.min(h, cz + px(6))
  local by = y + (h - b) / 2
  local hot, foc = kit.hot(key), kit.focused(key)
  st.rbox(x, by, b, b, px(3), foc and C.accent or (hot and C.text2 or C.btn_line), C.well)
  if c.on then
    st.rrect(x + px(4), by + px(4), b - px(8), b - px(8), px(2), c.locked and C.dim or C.accent)
  end
  local cap = opts.caption
  if cap == nil then cap = trim(c.caption) end
  local tw = w - b - px(8)
  if cap ~= "" and tw > px(20) then
    st.vtext(F.medium, cz, x + b + px(8), y, h, gfx.fit(F.medium, cz, cap, tw), c.state == "disabled" and C.dim or C.text2)
  end
  if c.state ~= "disabled" then
    kit.hit({ key = key, x = x, y = y, w = w, h = h, id = c.id, act = function() ui.press(c.id) end })
  end
end

-- A text box: the field, its text and its cursor while it types; a press gives it the keyboard.
function kit.textbox(c, x, y, w, h, opts)
  local key = kit.key_of(c)
  local hot, foc = kit.hot(key), kit.focused(key)
  st.rbox(x, y, w, h, px(3), (c.typing or foc) and C.accent or (hot and C.text2 or C.btn_line), "#0B0C0E")
  local t = c.value or ""
  if c.typing and math.floor(sys.time() * 2) % 2 == 0 then t = t .. "|" end
  local tz = math.min(fs(14), math.max(11, math.floor(h * 0.6)))
  gfx.clip(x + 2, y, w - 4, h)
  local tw = gfx.measure(F.medium, tz, t)
  local tx = x + px(8)
  if tw > w - px(16) then tx = x + w - px(8) - tw end
  if t == "" and opts and opts.hint then
    st.vtext(F.body, tz, tx, y, h, opts.hint, C.dim)
  else
    st.vtext(F.medium, tz, tx, y, h, t, C.text)
  end
  gfx.unclip()
  if c.state ~= "disabled" then
    kit.hit({ key = key, x = x, y = y, w = w, h = h, id = c.id, act = function() ui.press(c.id) end })
  end
end

-- A list: its rows (the selected one lit with the accent's bar), its scroll bar; a press selects, the wheel scrolls.
-- opts.size, opts.cols (the columns' shares), opts.heading (a caption above), opts.zebra.
-- The list's bar pressed or dragged at the pointer's height: the rows shown from there.
local function bar_to(id, l, py)
  local b = l.bar
  local f = (py - b.y - b.bh / 2) / math.max(1, b.h - b.bh)
  local want = 1 + math.floor(math.max(0, math.min(1, f)) * (l.rows - l.n) + 0.5)
  local cur = ui.first(id, l.n)
  if want ~= cur then ui.scroll(id, want - cur) end
end

function kit.list(c, x, y, w, h, opts)
  opts = opts or {}
  local key = kit.key_of(c)
  local foc, hot = kit.focused(key), kit.hot(key)
  st.rbox(x, y, w, h, px(4), foc and C.accent or C.well_line, C.well)
  local rows = ui.rows(c.id)
  local size = fs(opts.size or 14)
  local rh = math.floor(st.line_h(F.medium, size) + px(10))
  local n = math.max(1, math.floor((h - px(4)) / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = y + px(2) + (i - first) * rh
    if r.selected then
      gfx.gradient(x + 1, ry, w - 2, rh, C.accent_a18, C.accent_a0, false)
      gfx.rect(x + 1, ry, px(3), rh, C.accent)
    elseif opts.zebra and i % 2 == 0 then
      gfx.rect(x + 1, ry, w - 2, rh, "#FFFFFF06")
    end
    local ind = px(10) + (r.depth or 0) * px(14)
    if r.kind == "folder" then
      local a = px(7)
      local ax, ay = x + ind, ry + rh / 2
      if r.open then
        gfx.poly({ ax, ay - a / 3, ax + a, ay - a / 3, ax + a / 2, ay + a / 2 }, C.accent)
      else
        gfx.poly({ ax, ay - a / 2, ax + a * 0.8, ay, ax, ay + a / 2 }, C.label)
      end
      ind = ind + px(14)
    end
    local col = r.kind == "text" and C.label or (r.selected and "#FFFFFF" or C.text2)
    local cols = r.cols or { r.text }
    local font = r.selected and F.semi or F.medium
    if #cols > 1 then
      local cw = (w - ind - px(12)) / #cols
      for k, t in ipairs(cols) do
        local f = k == 1 and font or F.mono
        gfx.text(f, size, x + ind + (k - 1) * cw, ry + (rh - st.line_h(f, size)) / 2, gfx.fit(f, size, t, cw - px(6)), col)
      end
    else
      gfx.text(font, size, x + ind, ry + (rh - st.line_h(font, size)) / 2, gfx.fit(font, size, r.text, w - ind - px(14)), col)
    end
  end
  gfx.unclip()
  -- the scroll bar (a press or a drag on its strip scrolls the list there)
  local bar = nil
  if #rows > n then
    local bh = math.max(px(16), (h - px(4)) * n / #rows)
    local by = y + px(2) + (h - px(4) - bh) * (first - 1) / math.max(1, #rows - n)
    gfx.rect(x + w - px(5), by, px(3), bh, hot and C.text2 or C.btn_line)
    bar = { x = x + w - px(12), y = y + px(2), h = h - px(4), bh = bh }
  end
  local info = { rows = #rows, n = n, bar = bar }
  if c.state ~= "disabled" then
    kit.hit({ key = key, x = x, y = y, w = w, h = h, id = c.id,
      drag = bar and function(ev, phase)
        if phase == "down" then info.on_bar = ev.x >= bar.x end
        if info.on_bar and phase ~= "up" then bar_to(c.id, info, ev.y) end
      end,
      act = function(ev)
        if ev and bar and ev.x >= bar.x then return end
        if ev then
          local row = first + math.floor((ev.y - y - px(2)) / rh)
          if row >= 1 and row <= #rows then ui.select(c.id, row) end
        else
          local row = (c.selected or 0) + 1
          if row > #rows then row = 1 end
          if #rows > 0 then ui.select(c.id, row) end
        end
      end,
      wheel = function(dir) ui.scroll(c.id, -dir) end,
      list = { id = c.id, count = #rows, selected = c.selected or 0, n = n } })
  end
  return #rows
end

-- The replay studio's timeline: its bar, a press at a fraction.
function kit.timeline(c, x, y, w, h)
  local key = kit.key_of(c)
  st.rbox(x, y, w, h, px(3), C.well_line, C.well)
  gfx.rect(x + px(4), y + h / 2 - 1, w - px(8), 2, C.btn_line)
  for i = 1, 19 do gfx.rect(x + w * i / 20, y + h * 0.3, 1, h * 0.4, C.grid) end
  kit.hit({ key = key, x = x, y = y, w = w, h = h, id = c.id, act = function(ev, fx, fy) ui.press(c.id, fx, fy) end })
end

-- Any widget of a page, by its type, in that rectangle.
function kit.widget(c, x, y, w, h, opts)
  local t = c.type
  if t == "button" or t == "toggle" then
    kit.button(c, x, y, w, h, opts)
  elseif t == "spinner" then
    kit.spinner(c, x, y, w, h, opts)
  elseif t == "slider" then
    kit.slider(c, x, y, w, h, opts)
  elseif t == "check" then
    kit.check(c, x, y, w, h, opts)
  elseif t == "textbox" then
    kit.textbox(c, x, y, w, h, opts)
  elseif t == "list" then
    kit.list(c, x, y, w, h, opts)
  elseif t == "timeline" then
    kit.timeline(c, x, y, w, h)
  end
end

function kit.interactive(c)
  local t = c.type
  return t == "button" or t == "toggle" or t == "check" or t == "list" or t == "spinner" or t == "slider" or t == "textbox" or t == "timeline"
end

-- The area at a point (the last frame's), nil when none.
function kit.at(x, y)
  return hit_at(x, y)
end

-- ---- input ----

local function center(h)
  return h.x + h.w / 2, h.y + h.h / 2
end

-- The arrows move the focus to the nearest area that way.
local function move_focus(dx, dy)
  local cur = by_key(focus_key)
  local cx, cy
  if cur then cx, cy = center(cur) else cx, cy = -1e6 * dx, -1e6 * dy end
  local best, bestd = nil, 1e18
  for _, h in ipairs(hits) do
    if h.nav ~= false and h.key ~= focus_key then
      local x, y = center(h)
      local ex, ey = x - cx, y - cy
      local along = ex * dx + ey * dy
      if along > 1 or not cur then
        local d = along + math.abs(ex * dy + ey * dx) * 2.5
        if not cur then d = (dx ~= 0 and x * dx or 0) + (dy ~= 0 and y * dy or 0) + (y + x) * 1e-3 end
        if d < bestd then best, bestd = h, d end
      end
    end
  end
  if best then
    focus_key = best.key
    if best.id then ui.sound(best.id, false) end
  end
  return best ~= nil
end

local function first_focus()
  for _, h in ipairs(hits) do
    if h.nav ~= false then focus_key = h.key return h end
  end
end

-- An event: true when one of the frame's areas took it.
function kit.input(ev)
  if ev.type == "move" then
    if held and held.drag then held.drag(ev, "move") end
    local h = hit_at(ev.x, ev.y)
    local k = h and h.key or nil
    if k ~= hover_key and h and h.id then ui.sound(h.id, false) end
    hover_key = k
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    local h = hit_at(ev.x, ev.y)
    if not h then return false end
    if h.nav ~= false then focus_key = h.key end
    if h.drag then
      held = h
      h.drag(ev, "down")
    end
    if h.act then h.act(ev, (ev.x - h.x) / math.max(1, h.w), (ev.y - h.y) / math.max(1, h.h), h) end
    return true
  end
  if ev.type == "up" then
    if held and held.drag then held.drag(ev, "up") end
    held = nil
    return false
  end
  if ev.type == "wheel" then
    local h = hit_at(ev.x, ev.y)
    if h and h.wheel then h.wheel(ev.dir) return true end
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local b = ev.button or ev.key
    local cur = by_key(focus_key)
    if b == "up" or b == "down" then
      if cur and cur.list then
        local l = cur.list
        local row = l.selected + (b == "down" and 1 or -1)
        if row >= 1 and row <= l.count then ui.select(l.id, row) return true end
      end
      if not cur and first_focus() then return true end
      move_focus(0, b == "down" and 1 or -1)
      return true
    end
    if b == "left" or b == "right" then
      local dir = b == "left" and -1 or 1
      if cur and cur.adjust then cur.adjust(dir) return true end
      if not cur and first_focus() then return true end
      move_focus(dir, 0)
      return true
    end
    if b == "pageup" or b == "pagedown" then
      if cur and cur.list then ui.scroll(cur.list.id, b == "pagedown" and cur.list.n or -cur.list.n) return true end
      return false
    end
    if b == "tab" then
      local idx = 0
      for i, h in ipairs(hits) do if h.key == focus_key then idx = i end end
      for k = 1, #hits do
        local h = hits[(idx + k - 1) % #hits + 1]
        if h.nav ~= false then focus_key = h.key return true end
      end
      return false
    end
    if (b == "cross" or b == "enter") and cur and cur.act then
      cur.act(nil, 0.5, 0.5, cur)
      return true
    end
    if b == "square" and cur and cur.adjust then cur.adjust(-1) return true end
    if b == "triangle" and cur and cur.adjust then cur.adjust(1) return true end
  end
  return false
end

return kit
