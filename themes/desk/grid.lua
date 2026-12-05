-- A property grid: the spinners, sliders and check boxes of a page as the rows of a desktop's property sheet, the
-- mock-up's garage ("Property | Left | Right"). Its rows come from the page's own places: the widgets on one line of the
-- page make one row (its caption the one the game writes, a wide spinner without its caption the right column), the
-- page's titles between them make the sections and the columns' titles ("FRONT LEFT" | "FRONT RIGHT"), the values the
-- page writes on a row its note. Every widget keeps its zone where it is drawn.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local generic = require("generic")
local grid = {}

local VALUE = { spinner = true, slider = true, check = true, toggle = true }

local function shows_caption(c)
  local cap = txt.trim(c.caption or "")
  return cap ~= "" and (c.text or ""):find(cap, 1, true) ~= nil
end

-- The rows of a page: {kind = "row"/"section"/"columns", label, cells = {left, right}, note}.
function grid.rows(page, skip)
  local items, texts = {}, {}
  for _, c in ipairs(page.controls) do
    if not c.layer and not (skip and skip(c)) then
      if VALUE[c.type] then items[#items + 1] = c
      elseif c.type == "text" and not generic.is_art(c) then texts[#texts + 1] = c end
    end
  end
  table.sort(items, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  -- the lines: widgets within 5 units of a line's first one
  local lines = {}
  for _, c in ipairs(items) do
    local l = lines[#lines]
    if l and math.abs(c.y - l.y) <= 5 then l.items[#l.items + 1] = c
    else lines[#lines + 1] = { y = c.y, items = { c } } end
  end
  local rows = {}
  local used = {}
  local function add_texts_before(y)
    -- the titles above this line (not yet used): a pair on one line is the columns' titles, one alone a section
    local group = {}
    for _, t in ipairs(texts) do
      if not used[t] and t.y < y - 2 then
        used[t] = true
        local val = (t.kind or ""):find("^APP_TEXTVALUE") ~= nil
        if not val then group[#group + 1] = t end
      end
    end
    table.sort(group, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
    local i = 1
    while i <= #group do
      local a, b = group[i], group[i + 1]
      if b and math.abs(a.y - b.y) <= 6 then
        rows[#rows + 1] = { kind = "columns", left = txt.label(W.label_of(a)), right = txt.label(W.label_of(b)) }
        i = i + 2
      else
        rows[#rows + 1] = { kind = "section", label = txt.label(W.label_of(a)) }
        i = i + 1
      end
    end
  end
  for _, l in ipairs(lines) do
    add_texts_before(l.y)
    -- the row's own: a captioned widget opens a row; a wide one without its caption is that row's right column
    local cur = nil
    table.sort(l.items, function(a, b)
      local wa = a.type == "spinner" and a.w > 400 and not shows_caption(a)
      local wb = b.type == "spinner" and b.w > 400 and not shows_caption(b)
      if wa ~= wb then return wb end
      return a.x < b.x
    end)
    for _, c in ipairs(l.items) do
      local wide_right = c.type == "spinner" and c.w > 400 and not shows_caption(c)
      if wide_right and cur and not cur.cells[2] then
        cur.cells[2] = c
      elseif wide_right then
        cur = { kind = "row", label = txt.label(c.caption or ""), cells = { nil, c }, y = l.y }
        rows[#rows + 1] = cur
      else
        cur = { kind = "row", label = txt.label(c.caption ~= "" and c.caption or W.label_of(c)), cells = { c }, y = l.y }
        rows[#rows + 1] = cur
      end
    end
    -- the values the page writes on this line (a tyre's temperatures): the row's note
    local notes = {}
    for _, t in ipairs(texts) do
      if not used[t] and math.abs(t.y - l.y) <= 8 and (t.kind or ""):find("^APP_TEXTVALUE") then
        used[t] = true
        notes[#notes + 1] = txt.trim(W.label_of(t))
      end
    end
    if #notes > 0 and cur then cur.note = table.concat(notes, "  |  ") end
  end
  add_texts_before(1e9)
  return rows
end

-- The buttons of a page set on its rows (a small button on a row's line, the game's "advanced" button beside a preset):
-- each one its row's extra; the others given back.
function grid.attach(rows, buttons)
  local left = {}
  for _, b in ipairs(buttons) do
    local best, bd = nil, 7
    for _, r in ipairs(rows) do
      if r.kind == "row" and r.y and not r.extra then
        local d = math.abs((b.y + b.h / 2) - (r.y + 9))
        if d < bd then best, bd = r, d end
      end
    end
    if best then best.extra = b else left[#left + 1] = b end
  end
  return left
end

-- The grid drawn in a rectangle (two panes side by side when it is long and the rectangle wide); false when it does
-- not fit (the caller then lays the page out another way).
function grid.draw(page, x, y, w, h, win, o)
  o = o or {}
  local C = st.c
  local rows = o.rows or grid.rows(page, o.skip)
  if #rows == 0 then return false end
  local fs = st.fs(13)
  local lh = st.lh(st.f.regular, fs)
  local head_h = math.floor(lh + st.px(10))
  local has_right = false
  local has_note = false
  for _, r in ipairs(rows) do
    if r.kind == "row" and r.cells[2] then has_right = true end
    if r.note then has_note = true end
  end
  -- the panes: one, else two
  local function fits(panes, rh)
    local per = math.ceil(#rows / panes)
    return head_h + per * rh <= h
  end
  local panes, rh = 1, math.floor(lh + st.px(10))
  if not fits(1, rh) then
    rh = math.floor(lh + st.px(5))
    if not fits(1, rh) then
      rh = math.floor(lh + 3)
      if not fits(1, rh) then
        panes = 2
        rh = math.floor(lh + st.px(5))
        if not fits(2, rh) then rh = math.floor(lh + 3) end
        if not fits(2, rh) or w < st.px(560) then return false end
      end
    end
  end
  local pw = (w - (panes - 1) * st.px(10)) / panes
  local per = math.ceil(#rows / panes)
  local room = math.floor((h - head_h - 2) / rh)
  -- (the second pane starts at a section when one is near and both panes fit)
  local starts = { 1 }
  if panes == 2 then
    local s = per + 1
    for k = per + 1, math.max(2, per - 5), -1 do
      if rows[k] and rows[k].kind ~= "row" and #rows - k + 1 <= room then s = k break end
    end
    starts[2] = s
    if s - 1 > room or #rows - s + 1 > room then return false end
  elseif #rows > room then
    return false
  end
  for p = 1, panes do
    local px = x + (p - 1) * (pw + st.px(10))
    local r0 = starts[p]
    local r1 = (starts[p + 1] or (#rows + 1)) - 1
    -- the header
    st.sunken(px, y, pw, h)
    gfx.gradient(px + 1, y + 1, pw - 2, head_h, C.face1, C.face2)
    gfx.rect(px + 1, y + head_h, pw - 2, 1, C.frame)
    local has_extra = false
    for _, r in ipairs(rows) do if r.extra then has_extra = true end end
    local ew = has_extra and math.min(st.px(110), pw * 0.16) or 0
    local vw = math.min(st.px(200), (pw - ew) * (has_right and 0.27 or 0.42))
    local nw = has_note and math.min(st.px(150), pw * 0.18) or 0
    local lx = px + st.px(8)
    local c1 = px + pw - (has_right and 2 or 1) * (vw + st.px(8)) - nw - ew - st.px(4)
    local c2 = c1 + vw + st.px(8)
    local cn = (has_right and c2 or c1) + vw + st.px(8)
    local colt_l, colt_r = o.left or txt.t("grid.value", "Value"), o.right or ""
    st.textv(st.f.semi, fs, lx, y + 1, c1 - lx - st.px(6), head_h, o.property or txt.t("grid.property", "Property"), C.ink)
    gfx.rect(c1 - st.px(4), y + 3, 1, head_h - 4, C.sep)
    -- (the columns' titles follow the last "columns" row before this pane)
    for k = 1, r0 - 1 do
      if rows[k].kind == "columns" then colt_l, colt_r = rows[k].left, rows[k].right end
    end
    local hl = st.textv(st.f.semi, fs, c1, y + 1, vw, head_h, colt_l, C.ink)
    if has_right then
      gfx.rect(c2 - st.px(4), y + 3, 1, head_h - 4, C.sep)
      st.textv(st.f.semi, fs, c2, y + 1, vw, head_h, colt_r, C.ink)
    end
    if has_note then
      gfx.rect(cn - st.px(4), y + 3, 1, head_h - 4, C.sep)
      st.textv(st.f.semi, fs, cn, y + 1, nw, head_h, o.note or txt.t("grid.note", "Reading"), C.ink)
    end
    local ry = y + head_h + 1
    st.push_clip(px + 1, ry, pw - 2, y + h - ry - 1)
    for k = r0, r1 do
      local r = rows[k]
      if r.kind == "section" then
        gfx.rect(px + 1, ry, pw - 2, rh, C.bar2)
        st.textv(st.f.bold, fs, lx, ry, pw - st.px(16), rh, r.label, C.ink)
      elseif r.kind == "columns" then
        gfx.rect(px + 1, ry, pw - 2, rh, C.bar2)
        st.textv(st.f.bold, fs, c1, ry, vw, rh, r.left, C.ink)
        if has_right then st.textv(st.f.bold, fs, c2, ry, vw, rh, r.right, C.ink) end
      else
        local hov = false
        for _, c in pairs(r.cells) do
          local k2 = "w:" .. c.id
          if hot.hover == k2 or hot.focus == k2 then hov = true end
        end
        if hov then gfx.rect(px + 1, ry, pw - 2, rh, C.sel_soft) end
        st.textv(st.f.regular, fs, lx + st.px(12), ry, c1 - lx - st.px(18), rh, r.label, C.ink)
        local ch = rh - st.px(4)
        for i = 1, 2 do
          local c = r.cells[i]
          if c then
            local cx = i == 1 and c1 or c2
            if c.type == "spinner" then
              W.spinbox(c, cx, ry + st.px(2), vw, ch, win, { size = fs })
            elseif c.type == "slider" then
              W.slider(c, cx, ry + st.px(2), vw, ch, win, { size = fs, caption = false })
            else
              W.check(c, cx, ry + st.px(2), vw, ch, win, { size = fs, label = "" })
            end
          end
        end
        if r.note then st.textv(st.f.mono, st.fs(12), cn, ry, nw, rh, r.note, C.ink3) end
        if r.extra then
          local b = r.extra
          local label = txt.label(W.label_of(b))
          if label == "" then label = o.extra_label or "…" end
          local bw2 = math.min(W.bw(label, st.fs(12)), st.px(110))
          W.button(b, px + pw - bw2 - st.px(6), ry + st.px(2), bw2, rh - st.px(4), win, { label = label, size = st.fs(12), blank = "…" })
        end
      end
      gfx.rect(px + 1, ry + rh - 1, pw - 2, 1, C.grid)
      ry = ry + rh
    end
    st.pop_clip()
  end
  return true
end

return grid
