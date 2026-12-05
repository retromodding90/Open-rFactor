-- Telemetry's settings sheet (the design's garage): a page's settings under their headings, in columns, each line a
-- yellow label and its value: a spinner's value between its - and + keys (a press on the left half less, on the right
-- half more), a slider's rail, a check box's light. A line of two values for the four corners' pages (left and right).
-- With track, each value's change from the start of the session is kept (data.lua) and shown.
local sheet = {}
local st, generic, data, kit, C, F
local scr

function sheet.init(style, gen, dat, kt)
  st, generic, data, kit = style, gen, dat, kt
  C, F = style.color, style.font
end

function sheet.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

local function is_heading(c)
  if c.type ~= "text" or c.layer then return false end
  if c.kind ~= "GENERIC_TEXT_ALIGN_CENTER" and c.kind ~= "GENERIC_TEXT_ALIGN_LEFT" then return false end
  local t = trim(generic.label_of(c))
  return t ~= "" and #t < 48
end

-- The lines of a page: its settings (not taken, not skipped) and headings, by column; the check boxes' captions are
-- the texts at their right on their line.
function sheet.groups(page, used, skip)
  local items, heads, checks, texts = {}, {}, {}, {}
  for _, c in ipairs(page.controls) do
    if not used[c.id] and not (skip and skip(c)) and not c.layer then
      if c.type == "spinner" or c.type == "slider" then
        items[#items + 1] = c
      elseif c.type == "check" then
        checks[#checks + 1] = c
      elseif c.type == "text" then
        texts[#texts + 1] = c
      end
    end
  end
  local taken = {}
  for _, c in ipairs(checks) do
    local cap = trim(c.caption or "")
    if cap == "" then
      local best, bd
      for _, t in ipairs(texts) do
        local dy = math.abs((t.y + t.h / 2) - (c.y + c.h / 2))
        if dy <= 8 and t.x >= c.x and (not bd or t.x - c.x < bd) then best, bd = t, t.x - c.x end
      end
      if best then
        taken[best.id] = true
        c.label = trim(generic.label_of(best))
      end
    end
    items[#items + 1] = c
  end
  for _, t in ipairs(texts) do
    if not taken[t.id] and is_heading(t) then heads[#heads + 1] = t end
    if taken[t.id] then used[t.id] = true end
  end
  -- a wide spinner (the right corner's) joins the left one of its line
  local rights, rows = {}, {}
  for _, c in ipairs(items) do
    if c.type == "spinner" and c.w > 400 then rights[#rights + 1] = c
    else rows[#rows + 1] = { c = c, col = (c.x + c.w / 2) < 500 and 1 or 2, y = c.y } end
  end
  for _, r in ipairs(rights) do
    local best
    for _, row in ipairs(rows) do
      if row.col == 1 and math.abs(row.y - r.y) <= 3 and row.c.type == "spinner" then best = row end
    end
    if best then best.right = r else rows[#rows + 1] = { c = r, col = 2, y = r.y } end
  end
  local list = {}
  for _, row in ipairs(rows) do list[#list + 1] = { kind = "row", row = row, col = row.col, y = row.y } end
  for _, h in ipairs(heads) do
    list[#list + 1] = { kind = "head", c = h, col = (h.x + h.w / 2) < 500 and 1 or 2, y = h.y }
  end
  table.sort(list, function(a, b)
    if a.col ~= b.col then return a.col < b.col end
    if math.abs(a.y - b.y) > 1 then return a.y < b.y end
    return a.kind == "head" and b.kind ~= "head"
  end)
  -- the corners' headings at one height (FRONT LEFT, FRONT RIGHT): one heading of two names over the two values
  local groups, g = {}, nil
  local head_used = {}
  for _, it in ipairs(list) do
    if it.kind == "head" then
      local same
      for _, gg in ipairs(groups) do
        if gg.col ~= it.col and math.abs(gg.y - it.y) <= 3 and #gg.rows == 0 then same = gg end
      end
      if same and it.col == 2 then
        same.title2 = trim(generic.label_of(it.c))
      else
        g = { title = trim(generic.label_of(it.c)), rows = {}, col = it.col, y = it.y }
        groups[#groups + 1] = g
      end
      head_used[it.c.id] = true
    else
      if not g or g.col ~= it.col then
        g = { title = "", rows = {}, col = it.col, y = it.y }
        groups[#groups + 1] = g
      end
      g.rows[#g.rows + 1] = it.row
    end
  end
  local out = {}
  for _, gg in ipairs(groups) do
    if #gg.rows > 0 then out[#out + 1] = gg end
  end
  for id in pairs(head_used) do used[id] = true end
  for _, gg in ipairs(out) do
    for _, r in ipairs(gg.rows) do
      used[r.c.id] = true
      if r.right then used[r.right.id] = true end
    end
  end
  return out
end

-- The interface's own record of the setup (game.setup: the value at the start and the factory's), when it has one.
local function setup_table()
  if not game.setup then return nil end
  local ok, t = pcall(game.setup)
  if not ok or type(t) ~= "table" then return nil end
  local by = {}
  for _, r in ipairs(t) do
    if r.kind then by[r.kind] = r end
  end
  return by
end

-- A spinner's value: [-] value [+]; its change from the start: the value in light yellow, its delta returned.
local function value_box(c, x, y, w, h, track, start_tab, fs)
  local dis = c.state == "disabled" or c.locked
  local hov = generic.hover() == c.id or generic.focus() == c.id
  gfx.rect(x, y, w, h, C.data)
  st.frame(x, y, w, h, generic.focus() == c.id and C.accent or hov and C.edge2 or C.line)
  local kw = math.min(h, w * 0.2)
  generic.key(x + 1, y + 1, kw - 1, h - 2, true, hov, dis)
  generic.key(x + w - kw, y + 1, kw - 1, h - 2, false, hov, dis)
  local v = trim(c.value or "")
  if v == "" then v = "–" end
  local f = st.mono_font(v)
  local size = st.fit_size(f, fs, v, w - 2 * kw - px(8))
  local start, changed
  if track then
    start = start_tab and start_tab[c.kind] and start_tab[c.kind].start or data.setup_start(c.kind)
    changed = start and trim(start) ~= v
  end
  st.label(f, size, x + kw + px(2), y, w - 2 * kw - px(4), h, v, dis and C.dim or changed and C.label_hi or C.text, "center")
  generic.spinners[c.id] = { bx = x, bw = w, aw = kw }
  if c.state ~= "disabled" then kit.region(c.id, x, y, w, h) kit.adopt(c, x, y, w, h) else kit.place(c.id) end
  return changed and data.setup_delta(start, v) or nil
end

-- The columns of the groups: the fewest that hold every group at full height (rows of rh, headings of head_h), each at
-- least colw_min wide; their count and the tallest column's height.
local function layout(groups, w, h, colw_min, rh, head_h)
  local function place(ncol)
    local total = 0
    for _, g in ipairs(groups) do total = total + (g.title ~= "" and head_h or 0) + #g.rows * rh + px(8) end
    local per = total / ncol
    local ci, acc = 1, 0
    local maxh = 0
    for _, g in ipairs(groups) do
      local gh = (g.title ~= "" and head_h or 0) + #g.rows * rh + px(8)
      if acc > 0 and acc + gh > per * 1.08 and ci < ncol then ci, acc = ci + 1, 0 end
      g.ci, g.gy = ci, acc
      acc = acc + gh
      maxh = math.max(maxh, acc)
    end
    return maxh
  end
  local ncol, maxh = 1, place(1)
  for n = 2, 3 do
    if w / n < colw_min or maxh <= h then break end
    ncol, maxh = n, place(n)
  end
  return ncol, maxh
end

local function any_pair_of(groups)
  for _, g in ipairs(groups) do
    for _, r in ipairs(g.rows) do if r.right then return true end end
  end
  return false
end

-- The least height the sheet needs at the width w, its lines at their closest (nothing drawn, nothing taken).
function sheet.need(page, used, w, opts)
  opts = opts or {}
  local groups = sheet.groups(page, setmetatable({}, { __index = used }), opts.skip)
  if #groups == 0 then return 0 end
  local rh, head_h = px(32), px(34)
  local colw_min = opts.colw or (any_pair_of(groups) and px(380) or px(300))
  local _, maxh = layout(groups, w, 0, colw_min, rh, head_h)
  local _, tl = gfx.measure(F.semi, 11, "Ag")
  return math.ceil(maxh * math.min(1, (tl + 3) / rh))
end

-- Draws the groups in columns over the rectangle (rows shrink to fit, never their text under 11 px). opts.track keeps
-- and shows the setup's changes; opts.colw the least width of a column.
function sheet.draw(page, used, x, y, w, h, opts)
  opts = opts or {}
  local groups = sheet.groups(page, used, opts.skip)
  if #groups == 0 then return false end
  local start_tab = opts.track and setup_table() or nil
  if opts.track then
    for _, g in ipairs(groups) do
      for _, r in ipairs(g.rows) do
        if r.c.type == "spinner" then data.setup_seen(page.name, r.c, g.title) end
        if r.right then data.setup_seen(page.name, r.right, g.title2 or g.title) end
      end
    end
  end
  local any_pair = any_pair_of(groups)
  local rh, head_h = px(32), px(34)
  -- the columns: the fewest that hold every group at full height, each at least its width (two values a line: 380)
  local colw_min = opts.colw or (any_pair and px(380) or px(300))
  local ncol, maxh = layout(groups, w, h, colw_min, rh, head_h)
  -- what still does not fit: the lines closer (a line never under its text's height)
  local _, tl = gfx.measure(F.semi, 11, "Ag")
  local k = 1
  if maxh > h then k = math.max((tl + 3) / rh, h / maxh) end
  rh, head_h = math.floor(rh * k), math.floor(head_h * k)
  local cw = w / ncol - px(16)
  local labw = math.floor(cw * (any_pair and 0.34 or 0.38))
  local lfs = math.max(11, math.floor(px(16) * math.min(1, k * 1.1)))
  for _, g in ipairs(groups) do
    local gx = x + (g.ci - 1) * (w / ncol)
    local gy = y + g.gy * k
    local vw = any_pair and (cw - labw - px(24)) / 2 or math.min(px(300), cw - labw - px(70))
    if g.title ~= "" then
      local fs = math.max(11, math.floor(px(20) * k))
      if g.title2 then
        st.label(F.cond_b, st.fit_size(F.cond_b, fs, st.caps(g.title), vw), gx + labw + px(10), gy, vw, head_h, st.caps(g.title), C.text, "center")
        st.label(F.cond_b, st.fit_size(F.cond_b, fs, st.caps(g.title2), vw), gx + labw + px(20) + vw, gy, vw, head_h, st.caps(g.title2), C.text, "center")
      else
        st.label(F.cond_b, st.fit_size(F.cond_b, fs, st.caps(g.title), cw), gx, gy, cw, head_h, st.caps(g.title), C.text, "center")
      end
      gy = gy + head_h
    end
    for _, r in ipairs(g.rows) do
      local c = r.c
      local bh = rh - math.max(2, px(5))
      local cap = trim(c.label or c.caption or "")
      if c.type == "check" then
        -- the check box: its light key at the values' place, its caption as the line's label
        st.label(F.semi, st.fit_size(F.semi, lfs, cap, labw), gx, gy, labw, bh, cap, C.label, "right")
        local cc = { id = c.id, kind = c.kind, on = c.on, locked = c.locked, state = c.state, caption = "" }
        generic.draw_check(cc, gx + labw + px(10), gy, bh, bh, lfs)
        if c.state ~= "disabled" then
          kit.region(c.id, gx + labw + px(10), gy, math.max(bh, vw * 0.5), bh)
          kit.adopt(c, gx + labw + px(10), gy, math.max(bh, vw * 0.5), bh)
        else kit.place(c.id) end
      elseif c.type == "slider" then
        st.label(F.semi, st.fit_size(F.semi, lfs, cap, labw), gx, gy, labw, bh, cap, C.label, "right")
        local sc = { id = c.id, kind = c.kind, share = c.share, value = c.value, state = c.state, caption = "" }
        local sw = any_pair and 2 * vw + px(10) or math.max(vw, cw - labw - px(20))
        generic.sliders[c.id] = generic.draw_slider(sc, gx + labw + px(10), gy, sw, bh, lfs)
        if c.state ~= "disabled" then
          kit.region(c.id, gx + labw + px(6), gy, sw + px(4), bh)
          kit.adopt(c, gx + labw + px(6), gy, sw + px(4), bh)
        else kit.place(c.id) end
      else
        st.label(F.semi, st.fit_size(F.semi, lfs, cap, labw), gx, gy, labw, bh, cap, C.label, "right")
        -- a value alone on its line in a sheet of pairs takes the two values' width when one would cut it
        local bw1 = vw
        if any_pair and not r.right then
          local v = trim(c.value or "")
          local tw = gfx.measure(st.mono_font(v), 11, v)
          if tw > vw - 2 * math.min(bh, vw * 0.2) - px(8) then bw1 = 2 * vw + px(10) end
        end
        local d1 = value_box(c, gx + labw + px(10), gy, bw1, bh, opts.track, start_tab, lfs)
        if r.right then
          local d2 = value_box(r.right, gx + labw + px(20) + vw, gy, vw, bh, opts.track, start_tab, lfs)
          if d1 then gfx.text(F.mono, 11, gx + labw + px(10) + vw - px(2), gy - 2, d1, C.label, "right") end
          if d2 then gfx.text(F.mono, 11, gx + labw + px(20) + 2 * vw - px(2), gy - 2, d2, C.label, "right") end
        elseif d1 and bw1 > vw then
          gfx.text(F.mono, 11, gx + labw + px(10) + bw1 - px(2), gy - 2, d1, C.label, "right")
        elseif d1 then
          st.label(F.mono, math.max(11, math.floor(px(14) * k)), gx + labw + px(16) + vw, gy, px(70), bh, d1, C.label)
        end
      end
      gy = gy + rh
    end
  end
  return true
end

return sheet
