-- Telemetry's kit for its own layouts: the keys a layout draws (hover, focus, the pad), a widget of the page drawn as one
-- of the theme's keys (its region declared, so that a press there reaches it), data tables, charts, and the widgets a
-- layout left out drawn in a strip (no page loses a function).
local kit = {}
local st, generic, C, F
local scr
local keys = {}
local hover_i, focus_i
local placed = {}   -- ids of the page's widgets the layout drew this frame
local drag = nil    -- a key held (a chart's cursor follows it)
local passive = false -- drawing the page under a dialog: no key, no region

function kit.init(style, gen)
  st, generic = style, gen
  C, F = style.color, style.font
end

function kit.resize(screen) scr = screen end
function kit.px(v) return st.px(scr.s, v) end
function kit.len(v) return st.len(scr.s, v) end
local px, len = kit.px, kit.len

function kit.begin()
  if passive then return end
  keys = {}
  placed = {}
end

function kit.set_passive(on)
  passive = on and true or false
end

-- A region of the page's widget (none while passive).
function kit.region(id, x, y, w, h)
  if passive then return end
  ui.region(id, x, y, w, h)
  placed[id] = true
end

-- A key: its rectangle and its action; id: the page's widget it stands for (its region).
function kit.key(x, y, w, h, act, id, opts)
  if passive then return 0 end
  keys[#keys + 1] = { x = x, y = y, w = w, h = h, act = act or function() end, id = id, drag = opts and opts.drag,
                      adjust = opts and opts.adjust }
  if id then kit.region(id, x, y, w, h) end
  return #keys
end

function kit.hot(i) return hover_i == i or focus_i == i end
function kit.place(id) placed[id] = true end
function kit.placed(id) return placed[id] end

-- A widget of the page drawn by the generic functions in a layout of the theme's own: one of the layout's keys (its
-- press as the generic input's, the pad's left and right adjust it). Its region is already declared.
function kit.adopt(c, x, y, w, h)
  if passive then return end
  placed[c.id] = true
  local t = c.type
  local function act(mx, my)
    mx, my = mx or (x + w / 2), my or (y + h / 2)
    generic.set_focus(c.id)
    generic.act(c, (mx - x) / math.max(1, w), (my - y) / math.max(1, h), { x = mx, y = my })
  end
  local adjust = nil
  if t == "spinner" or t == "slider" then
    adjust = function(dir) ui.adjust(c.id, dir) end
  elseif t == "list" then
    adjust = function(dir)
      local row = math.max(1, math.min(c.count or 1, (c.selected or 0) + dir))
      ui.select(c.id, row)
    end
  end
  keys[#keys + 1] = { x = x, y = y, w = w, h = h, act = act, id = c.id, adjust = adjust,
                      drag = t == "slider" and function(mx, my) ui.set(c.id, (mx - x) / math.max(1, w)) end or nil }
end

-- A metal key with its label (the page's widget c pressed when given, its caption the label).
function kit.button(x, y, w, h, label, act, c, opts)
  opts = opts or {}
  local dis = c and c.state == "disabled"
  local i = kit.key(x, y, w, h, dis and function() end or act, (not dis) and c and c.id or nil)
  if c and dis then placed[c.id] = true end
  if dis then
    gfx.gradient(x, y, w, h, "#24272C", "#141619", true)
    st.frame(x, y, w, h, "#33373D")
  else
    st.metal(x, y, w, h, kit.hot(i), opts.on, opts.r or px(4))
  end
  local l = st.caps(label or "")
  local fs = st.fit_size(F.cond_b, opts.size or px(18), l, w - px(12))
  st.label(F.cond_b, fs, x + px(6), y, w - px(12), h, l, dis and C.dark or opts.on and C.text or C.text3, "center")
  return i
end

-- The page's widget c as a key: its own caption, its press.
function kit.widget_button(c, x, y, w, h, opts)
  if not c then return end
  return kit.button(x, y, w, h, generic.label_of(c):gsub("^%s+", ""), function() ui.press(c.id) end, c, opts)
end

-- A heading of the design: condensed capitals, yellow, its rule under it.
function kit.heading(x, y, w, text, size, color)
  local fs = st.fit_size(F.cond_b, size or px(17), st.caps(text), w)
  gfx.text(F.cond_b, fs, x, y, st.caps(text), color or C.label)
  local _, lh = gfx.measure(F.cond_b, fs, "Ag")
  return y + lh
end

-- A figure: its small yellow label, its value in the monospaced face.
function kit.figure(x, y, w, label, value, size, color)
  local lt = st.caps(label)
  local lf = st.mono_font(lt)
  gfx.text(lf, px(12), x, y, gfx.fit(lf, px(12), lt, w), C.label)
  local _, lh = gfx.measure(F.mono, px(12), "Ag")
  local f = st.mono_font(value)
  local fs = st.fit_size(f, size or px(20), value, w)
  gfx.text(f, fs, x, y + math.max(px(16), lh), value, color or C.text)
end

-- ---- charts ----

-- A chart's frame on a data screen: its grid (nx x ny cells); returns the plot rectangle.
function kit.chart_frame(x, y, w, h, nx, ny)
  for i = 1, (ny or 4) - 1 do gfx.rect(x, y + h * i / (ny or 4), w, 1, C.grid) end
  for i = 1, (nx or 6) - 1 do gfx.rect(x + w * i / (nx or 6), y, 1, h, C.grid2) end
end

-- A polyline of points {x0, y0, x1, y1, ...} (screen pixels).
function kit.polyline(pts, width, color)
  for i = 1, #pts - 3, 2 do
    gfx.line(pts[i], pts[i + 1], pts[i + 2], pts[i + 3], width, color)
  end
end

-- A trace (samples keyed by bucket: {d, value}) plotted along the lap: value from lo to hi over the rectangle.
function kit.trace(samples, field, x, y, w, h, dmax, lo, hi, width, color)
  if not samples then return end
  local list = {}
  for _, s in pairs(samples) do
    if s[field] ~= nil then list[#list + 1] = s end
  end
  table.sort(list, function(a, b) return a.d < b.d end)
  local pts = {}
  local lastd = nil
  for _, s in ipairs(list) do
    local v = s[field]
    if type(v) == "boolean" then v = v and 1 or 0 end
    local tx = x + w * math.max(0, math.min(1, s.d / dmax))
    local ty = y + h - h * math.max(0, math.min(1, (v - lo) / math.max(1e-6, hi - lo)))
    if lastd and s.d - lastd > 60 then
      kit.polyline(pts, width, color)
      pts = {}
    end
    pts[#pts + 1] = tx
    pts[#pts + 1] = ty
    lastd = s.d
  end
  kit.polyline(pts, width, color)
end

-- The longest distance of traces' samples (the lap's length as seen).
function kit.trace_len(...)
  local m = 0
  for _, t in ipairs({ ... }) do
    if t then
      for _, s in pairs(t) do
        if s.d and s.d > m then m = s.d end
      end
    end
  end
  return m
end

-- ---- tables ----

-- A data table: columns {label, w (0: the rest), align, font = "mono"}, rows of cells (texts) with an optional
-- colour per cell (row.colors[k]) and row.style ("me", "dim", "sel"); first, the first row shown (the caller's, which
-- the wheel moves); keep, a row brought into view when it differs from kept (the keep returned last time: the car
-- watched followed when it changes, never against the wheel); returns the rows' rects, first and kept.
function kit.table(x, y, w, h, cols, rows, opts)
  opts = opts or {}
  local fs = opts.size or px(17)
  local rh = opts.row_h or math.floor(fs * 2.05)
  local head = opts.head_size or px(16)
  -- the columns' widths: the fixed ones, the rest to the flexible one
  local fixed, flex = 0, 0
  for _, c in ipairs(cols) do
    if (c.w or 0) > 0 then fixed = fixed + c.w else flex = flex + 1 end
  end
  local gap = px(8)
  local restw = math.max(px(40), w - fixed - gap * (#cols - 1) - (opts.pad or 0) * 2)
  local cx = x + (opts.pad or 0)
  local xs = {}
  for k, c in ipairs(cols) do
    local cw = (c.w or 0) > 0 and c.w or restw / math.max(1, flex)
    xs[k] = { x = cx, w = cw }
    cx = cx + cw + gap
  end
  -- the header: yellow condensed capitals on the accent's rule
  local hy = y
  for k, c in ipairs(cols) do
    local l = st.caps(c.label or "")
    local f = st.fit_size(F.cond_b, head, l, xs[k].w)
    st.label(F.cond_b, f, xs[k].x, hy, xs[k].w, head * 1.4, l, C.label, c.align)
  end
  local ry = hy + head * 1.4 + px(4)
  gfx.rect(x, ry, w, len(2), C.accent)
  ry = ry + len(2) + px(4)
  local n = math.max(0, math.floor((y + h - ry) / rh))
  local first = opts.first or 1
  if #rows > n then
    if opts.keep and opts.keep > 0 and opts.keep ~= opts.kept then
      if opts.keep < first then first = opts.keep end
      if opts.keep >= first + n then first = opts.keep - n + 1 end
    end
    first = math.max(1, math.min(first, #rows - n + 1))
  else
    first = 1
  end
  local rects = {}
  gfx.clip(x, ry, w, n * rh)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local yy = ry + (i - first) * rh
    if r.style == "me" then
      gfx.gradient(x, yy, w * 0.85, rh, gfx.alpha(C.accent, 0.9), gfx.alpha(C.accent, 0), false)
    elseif r.style == "sel" then
      gfx.gradient(x, yy, w * 0.85, rh, gfx.alpha(C.accent, 0.4), gfx.alpha(C.accent, 0), false)
      gfx.rect(x, yy, len(3), rh, C.accent)
    elseif r.hot then
      gfx.rect(x, yy, w, rh, "#FFFFFF10")
    end
    for k, c in ipairs(cols) do
      local t = r[k] or ""
      if t ~= "" then
        local f = (c.font == "mono") and st.mono_font(t) or ((r.style == "me") and F.bold or F.medium)
        local col = (r.colors and r.colors[k]) or r.color or C.text2
        st.label(f, fs, xs[k].x, yy, xs[k].w, rh, gfx.fit(f, fs, t, xs[k].w), col, c.align)
      end
    end
    rects[#rects + 1] = { i = i, x = x, y = yy, w = w, h = rh }
  end
  gfx.unclip()
  -- the scroll rail
  if #rows > n and n > 0 then
    local bx = x + w - px(6)
    for yy = ry, ry + n * rh - px(8), px(12) do gfx.rect(bx + 1, yy, len(3), px(6), C.dark) end
    local bh = math.max(px(16), n * rh * n / #rows)
    local by = ry + (n * rh - bh) * (first - 1) / math.max(1, #rows - n)
    gfx.gradient(bx - px(3), by, px(10), bh, C.soft, C.edge2, true)
  end
  return { rects = rects, first = first, n = n, y = ry, rh = rh, count = #rows, kept = opts.keep }
end

-- ---- the widgets a layout left out ----

-- Every widget of the page that takes a press and that the layout did not place (nor the frame: used), as small keys
-- in a strip (x, y, w; rows of h): no function of the page is lost. Returns the strip's bottom.
function kit.leftovers(page, used, x, y, w, h, opts)
  local list = {}
  local skip = opts and opts.skip or {}
  local only = opts and opts.only
  for _, c in ipairs(page.controls) do
    if generic.interactive(c) and not placed[c.id] and not (used and used[c.id]) and not skip[c.id] and (not only or only(c)) then
      list[#list + 1] = c
    end
  end
  if #list == 0 then return y end
  local cx, cy = x, y
  for _, c in ipairs(list) do
    local label = generic.label_of(c):gsub("^%s+", ""):gsub("%s+$", "")
    local empty = label == ""
    if empty and c.targets and c.targets[1] then
      label = generic.page_label and generic.page_label(c.targets[1]) or generic.pretty(c.targets[1])
    end
    if c.type == "list" then
      -- a list left out: its own small table
      local lw = math.min(w, px(360))
      if cx + lw > x + w then cx, cy = x, cy + h + px(6) end
      generic.lists[c.id] = generic.draw_list(c, cx, cy, lw, h * 3, { k = scr.s }, px(13))
      kit.region(c.id, cx, cy, lw, h * 3)
      kit.adopt(c, cx, cy, lw, h * 3)
      cx = cx + lw + px(6)
    elseif empty and not (c.targets and c.targets[1]) then
      -- a click area that does nothing the theme can see: its region only, out of the way
      kit.region(c.id, x + w - 2, y, 2, 2)
    else
      local fs = math.min(px(15), math.max(11, math.floor(h * 0.55)))
      local bw = math.min(w, gfx.measure(F.cond_b, fs, st.caps(label)) + px(28))
      if c.type == "spinner" or c.type == "slider" then bw = math.min(w, px(320)) end
      if c.type == "textbox" then bw = math.min(w, px(260)) end
      if cx + bw > x + w then cx, cy = x, cy + h + px(6) end
      if c.type == "spinner" then
        generic.spinners[c.id] = generic.draw_spinner(c, cx, cy, bw, h, fs)
        local s = generic.spinners[c.id]
        kit.region(c.id, s.bx, cy, s.bw, h)
        kit.adopt(c, s.bx, cy, s.bw, h)
      elseif c.type == "slider" then
        generic.sliders[c.id] = generic.draw_slider(c, cx, cy, bw, h, fs)
        kit.region(c.id, cx, cy, bw, h)
        kit.adopt(c, cx, cy, bw, h)
      elseif c.type == "check" then
        generic.draw_check(c, cx, cy, bw, h, fs)
        kit.region(c.id, cx, cy, bw, h)
        kit.adopt(c, cx, cy, bw, h)
      elseif c.type == "textbox" then
        generic.draw_textbox(c, cx, cy, bw, h, fs)
        kit.region(c.id, cx, cy, bw, h)
        kit.adopt(c, cx, cy, bw, h)
      else
        kit.button(cx, cy, bw, h, label, function() ui.press(c.id) end, c, { size = fs })
      end
      cx = cx + bw + px(6)
    end
  end
  return cy + h
end

-- ---- input ----

function kit.at(x, y)
  for i = #keys, 1, -1 do
    local k = keys[i]
    if x >= k.x and y >= k.y and x < k.x + k.w and y < k.y + k.h then return i, k end
  end
end

-- The layout's input: its keys (the generic input takes what is left: the page's widgets drawn by the generic
-- functions, spinners, sliders, text boxes).
function kit.input(ev, page)
  if ev.type == "move" then
    hover_i = kit.at(ev.x, ev.y)
    if drag and drag.drag then drag.drag(ev.x, ev.y) end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    local i, k = kit.at(ev.x, ev.y)
    if k then
      focus_i = i
      k.act(ev.x, ev.y)
      if k.drag then drag = k end
      return true
    end
    return false
  end
  if ev.type == "up" then
    drag = nil
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local b = ev.button or ev.key
    local dirs = { up = { 0, -1 }, down = { 0, 1 }, left = { -1, 0 }, right = { 1, 0 } }
    local d = dirs[b]
    -- left and right adjust the key in focus when it is a value (a spinner, a slider, a list's row)
    local fk = focus_i and keys[focus_i]
    if fk and fk.adjust and (b == "left" or b == "right") then
      fk.adjust(b == "left" and -1 or 1)
      return true
    end
    if fk and fk.adjust and fk.id and (b == "up" or b == "down") then
      local c = generic.control_by_id(page, fk.id)
      if c and c.type == "list" then
        fk.adjust(b == "up" and -1 or 1)
        return true
      end
    end
    if d and #keys > 0 then
      -- the nearest key that way
      local cur = focus_i and keys[focus_i]
      if not cur then focus_i = 1 return true end
      local cx, cy = cur.x + cur.w / 2, cur.y + cur.h / 2
      local best, bd = nil, 1e12
      for j, k in ipairs(keys) do
        if j ~= focus_i then
          local ex, ey = k.x + k.w / 2 - cx, k.y + k.h / 2 - cy
          local along = ex * d[1] + ey * d[2]
          if along > 2 then
            local dist = along + math.abs(ex * d[2] + ey * d[1]) * 2
            if dist < bd then best, bd = j, dist end
          end
        end
      end
      if best then focus_i = best end
      return true
    end
    if (b == "cross" or (b == "enter" and focus_i)) and focus_i and keys[focus_i] then
      local k = keys[focus_i]
      k.act(k.x + k.w / 2, k.y + k.h / 2)
      return true
    end
  end
  return false
end

function kit.reset_focus()
  focus_i, hover_i, drag = nil, nil, nil
end

return kit
