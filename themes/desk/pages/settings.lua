-- The settings sheet: a page of settings (the options' pages: display, sound, controls, force feedback, difficulty,
-- rules; the weather's; the session's; the championship's and the server's options) as a desktop's property sheet: the
-- game's tabs as a tab strip, its spinners, sliders and check boxes as a property grid (grid.lua; a preset's "advanced"
-- button as its row's "Details…"), its other buttons in a row at the foot, its default one (LOAD CIRCUIT) at the right.
-- A page with lists, edit boxes, a view or pictures of the game keeps the generic layout.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local generic = require("generic")
local grid = require("grid")
local settings = {}

local VALUE = { spinner = true, slider = true, check = true, toggle = true }

local function parts(page)
  local p = { tabs = {}, buttons = {}, small = {}, frames = {}, values = 0 }
  local tab_y
  for _, c in ipairs(page.controls) do
    if not c.layer then
      local t = c.type
      local art = generic.art_of(c)
      if t == "list" or t == "textbox" or t == "view" or t == "showroom" or t == "timeline" then p.bad = true
      elseif t == "picture" and generic.has_file_picture(c) then p.bad = true
      elseif VALUE[t] then p.values = p.values + 1
      elseif t == "button" then
        if art:find("b_tab") then p.tabs[#p.tabs + 1] = c tab_y = c.y
        elseif generic.is_frame(c) or (c.w <= 6 and c.h <= 6) or art:find("blankbox") then p.frames[#p.frames + 1] = c
        elseif art:find("b_return") or c.kind == "APP_BUTTON_BASICCONTROLNAV" then
          -- (a page may have two: the same place, one button drawn, the zones of both)
          if p.back then p.backs = p.backs or {} p.backs[#p.backs + 1] = p.back end
          p.back = c
        elseif c.kind == "APP_BUTTON_CIRCUITSELECT" or art:find("b_race") then p.default = c
        elseif c.w < 80 and W.label_of(c) == "" then p.small[#p.small + 1] = c
        else p.buttons[#p.buttons + 1] = c end
      end
    end
  end
  if tab_y then
    for _, c in ipairs(page.controls) do
      if not c.layer and c.type == "text" and math.abs(c.y - tab_y) <= 4 and W.label_of(c) ~= "" then p.current = c end
    end
  end
  table.sort(p.tabs, function(a, b) return a.x < b.x end)
  return p
end

local function tab_strip(p, x, y, w, win)
  local C = st.c
  local items = {}
  for _, c in ipairs(p.tabs) do items[#items + 1] = { c = c, x = c.x } end
  if p.current then items[#items + 1] = { cur = p.current, x = p.current.x } end
  table.sort(items, function(a, b) return a.x < b.x end)
  local fs = st.fs(13)
  local th = st.px(26)
  local n = #items
  local tw0 = math.min(st.px(150), (w - (n - 1) * st.px(2)) / math.max(1, n))
  local tx = x
  gfx.rect(x, y + th, w, 1, C.win_border)
  for _, it in ipairs(items) do
    local label = txt.label(W.label_of(it.c or it.cur))
    local tw = math.max(tw0, math.min(st.tw(st.f.semi, fs, label) + st.px(24), st.px(220)))
    if tx + tw > x + w then tw = math.max(st.px(30), x + w - tx) end
    local key = it.c and ("w:" .. it.c.id) or "tab:cur"
    generic.tab(tx, y + 2, tw, th - 2, label, it.cur ~= nil, hot.hover == key or hot.focus == key, fs)
    if hot.focus == key then st.frame(tx + 3, y + 4, tw - 6, th - 7, C.focus) end
    if it.c then W.zone(it.c, tx, y + 2, tw, th - 2, win, { tip = it.c.tooltip }) end
    tx = tx + tw + st.px(2)
  end
  return th + st.px(8)
end

function settings.draw(ctx, win, x, y, w, h)
  local page = ctx.page
  local p = parts(page)
  if p.bad or p.values < 3 then return false end
  local C = st.c
  local pad = st.px(12)
  x, y, w, h = x + pad, y + st.px(10), w - 2 * pad, h - st.px(10) - pad
  local top = y + ((#p.tabs > 0) and (st.px(26) + st.px(8)) or 0)
  local bh = st.px(30)
  local has_foot = p.back or p.default or #p.buttons > 0
  local foot = has_foot and (bh + st.px(14)) or 0
  local rows = grid.rows(page, function(c) return c == p.current end)
  local small = grid.attach(rows, p.small)
  for _, c in ipairs(small) do p.buttons[#p.buttons + 1] = c end
  -- (the foot's buttons must hold on one row, at their size)
  local need = 0
  local fs0 = st.fs(13)
  for _, c in ipairs(p.buttons) do need = need + math.min(W.bw(txt.label(W.label_of(c)), fs0), st.px(200)) + st.px(6) end
  if p.back then need = need + W.bw(txt.tr("Back"), fs0, "back") + st.px(8) end
  if p.default then need = need + math.max(st.px(150), W.bw(txt.label(W.label_of(p.default)), st.fs(14), "play", true)) + st.px(10) end
  if need > w then return false end
  -- the page's frames: zones under the grid (a press there does what the game's does: nothing)
  for _, c in ipairs(p.frames) do
    if c.state ~= "disabled" then W.zone(c, x, top, w, h - (top - y) - foot, win, { focusable = false }) end
  end
  if not grid.draw(page, x, top, w, h - (top - y) - foot, win, { rows = rows, extra_label = txt.t("grid.more", "Details…") }) then
    return false
  end
  if #p.tabs > 0 then tab_strip(p, x, y, w, win) end
  if has_foot then
    local fy = y + h - bh
    gfx.rect(x - pad, fy - st.px(8), w + 2 * pad, 1, C.sep)
    local fs = st.fs(13)
    local bx = x
    if p.back then
      local label = txt.label(W.label_of(p.back))
      if label == "" then label = txt.tr("Back") end
      local bw = W.bw(label, fs, "back")
      for _, other in ipairs(p.backs or {}) do W.zone(other, bx, fy, bw, bh, win, { focusable = false }) end
      W.button(p.back, bx, fy, bw, bh, win, { label = label, icon = "back", size = fs })
      bx = bx + bw + st.px(8)
    end
    local right = x + w
    if p.default then
      local label = txt.label(W.label_of(p.default))
      local bw = math.max(st.px(150), W.bw(label, st.fs(14), "play", true))
      right = right - bw
      W.button(p.default, right, fy, bw, bh, win, { default = true, icon = "play", icon_color = C.good, size = st.fs(14), label = label })
      right = right - st.px(10)
    end
    for _, c in ipairs(p.buttons) do
      local label = txt.label(W.label_of(c))
      if label == "" then label = (c.tooltip and txt.trim(c.tooltip) ~= "") and txt.trim(c.tooltip) or "…" end
      local bw = math.min(W.bw(label, fs), st.px(200))
      if bx + bw > right then bw = math.max(st.px(30), right - bx) end
      W.button(c, bx, fy, bw, bh, win, { label = label, size = fs })
      bx = bx + bw + st.px(6)
    end
  end
  return true
end

return settings
