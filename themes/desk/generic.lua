-- The generic layout: any page of the game in a Desk window, every widget with its function (docs/MODDING_THEMES.md,
-- "A generic layout"). The page's widgets keep their places of the game's 800 x 600, the box of the page's content (its
-- widgets but the layer's, which the window's frame shows, and but the game's art) mapped into the window without being
-- stretched; each widget is drawn as Desk's control (widgets.lua): the game's tabs as tabs, its buttons as push
-- buttons, its spinners as spin boxes, its lists as list views, its big empty buttons (the game's frames) as group boxes.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local generic = {}

-- The name of a widget's art (its first picture that is not a file of the game), lower case.
local function art_of(c)
  if not c.images then return "" end
  for _, im in ipairs(c.images) do
    if not im.file then return (im.name or ""):lower() end
  end
  return ""
end
generic.art_of = art_of

local function has_file_picture(c)
  if not c.images then return false end
  for _, im in ipairs(c.images) do
    if im.file then return true end
  end
  return false
end
generic.has_file_picture = has_file_picture

local INTERACTIVE = { button = true, toggle = true, check = true, list = true, spinner = true, slider = true, textbox = true,
  timeline = true }

function generic.interactive(c)
  return INTERACTIVE[c.type] and c.state ~= "disabled"
end

-- What the generic layout leaves out: the game's art (its pictures that are no file, its videos, its backgrounds).
function generic.is_art(c)
  local t = c.type
  if t == "video" or t == "navbar" then return true end
  if t == "picture" then return not has_file_picture(c) end
  if t == "text" then
    local s = W.label_of(c)
    return s == "" or (c.kind or ""):find("GAMEMESSAGE") ~= nil
  end
  return false
end

-- A button the game draws as a frame: no caption, no action, large, or (list: the page's widgets) holding other
-- buttons (the box around the profile's Create and Delete).
function generic.is_frame(c, list)
  if not (c.type == "button" and W.label_of(c) == "" and (#(c.targets or {}) == 0) and (#(c.codes or {}) == 0) and not c.back
    and not c.branch) then
    return false
  end
  if c.w >= 60 and c.h >= 60 then return true end
  for _, b in ipairs(list or {}) do
    local mx, my = b.x + b.w / 2, b.y + b.h / 2
    if b ~= c and b.type == "button" and W.label_of(b) ~= "" and mx >= c.x and mx <= c.x + c.w and my >= c.y and my <= c.y + c.h then
      return true
    end
  end
  return false
end

-- A widget the game makes tiny (a few units): it keeps its zone, the theme draws it at a readable size.
local function tiny(c)
  return c.w <= 6 and c.h <= 6
end

-- The page's widgets the layout draws (not the layer's) and the box they fill.
function generic.content(page, filter)
  local list = {}
  local x0, y0, x1, y1 = 1e9, 1e9, -1e9, -1e9
  for _, c in ipairs(page.controls) do
    if not c.layer and not generic.is_art(c) and (not filter or filter(c)) then
      list[#list + 1] = c
      if not tiny(c) then
        x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
        x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
      end
    end
  end
  if x1 < x0 then x0, y0, x1, y1 = 0, 0, 800, 600 end
  return list, { x = x0, y = y0, w = x1 - x0, h = y1 - y0 }
end

-- The mapping of a box of the page into a rectangle: scale k (at most kmax), centred.
function generic.map(box, x, y, w, h, kmax)
  local pad = st.px(10)
  local k = math.min((w - 2 * pad) / math.max(1, box.w), (h - 2 * pad) / math.max(1, box.h))
  if kmax and k > kmax then k = kmax end
  local mw, mh = box.w * k, box.h * k
  return { x = math.floor(x + (w - mw) / 2 - box.x * k), y = math.floor(y + (h - mh) / 2 - box.y * k), k = k }
end

-- A text size for a widget of h units of the page.
function generic.fsize(a, h)
  local v = math.min(h * a.k * 0.62, st.fs(15))
  return math.max(11, math.floor(v + 0.5))
end

-- A tab of the game's tab rows: its folder shape, raised when it is the page shown.
function generic.tab(x, y, w, h, label, sel, hov, fs)
  local C = st.c
  local r = math.max(2, st.px(4))
  if sel then
    gfx.rect(x + r, y - 2, w - 2 * r, 2, C.win_border)
    st.round(x, y - 2, w, h + 4, r, C.win_border)
    st.round(x + 1, y - 1, w - 2, h + 3, r, C.win)
    gfx.rect(x + 1, y + h - 1, w - 2, 3, C.win)
  else
    st.round(x, y, w, h, r, C.face_border2)
    st.round(x + 1, y + 1, w - 2, h - 1, r, hov and "#FFFFFF" or C.bar2)
  end
  st.textv(sel and st.f.semi or st.f.regular, fs, x + 4, y, w - 8, h, label, C.ink, "center")
end

-- One page in a rectangle of a window. o: {box (the page's box to map), kmax, filter, under (drawn without zones)}.
function generic.draw(page, x, y, w, h, win, o)
  o = o or {}
  local list, box = generic.content(page, o.filter)
  box = o.box or box
  local a = generic.map(box, x, y, w, h, o.kmax or st.u * 1.8)
  local C = st.c
  -- the tab rows (buttons with the game's tab art) and the label of the page shown among them
  local tab_rows = {}
  for _, c in ipairs(list) do
    if c.type == "button" and art_of(c):find("b_tab") then tab_rows[#tab_rows + 1] = c.y end
  end
  local function on_tab_row(c)
    for _, ty in ipairs(tab_rows) do
      if math.abs(c.y - ty) <= 4 then return true end
    end
    return false
  end
  -- the frames first (they are under the rest)
  local frames = {}
  for _, c in ipairs(list) do
    if generic.is_frame(c, list) then
      frames[c.id] = true
      local fx, fy, fw, fh = a.x + c.x * a.k, a.y + c.y * a.k, c.w * a.k, c.h * a.k
      st.frame(fx, fy, fw, fh, C.sep2)
      gfx.rect(fx + 1, fy + 1, fw - 2, 1, "#FFFFFF")
      if not o.under and c.state ~= "disabled" then W.zone(c, fx, fy, fw, fh, win, { focusable = false }) end
    end
  end
  for _, c in ipairs(list) do
    if not frames[c.id] then
      local cx, cy, cw, ch = a.x + c.x * a.k, a.y + c.y * a.k, math.max(c.w, 1) * a.k, math.max(c.h, 1) * a.k
      local fs = generic.fsize(a, math.max(c.h, 16))
      local t = c.type
      local art = art_of(c)
      if o.under then hot.mute(true) end
      if t == "picture" then
        W.images(c, a)
      elseif t == "showroom" then
        if not o.under then car.view(cx, cy, cw, ch) end
      elseif t == "view" then
        gfx.rect(cx, cy, cw, ch, C.view)
        gfx.view(cx, cy, cw, ch)
      elseif t == "timeline" then
        st.sunken(cx, cy + ch / 2 - st.px(4), cw, st.px(8))
        W.images(c, a)
        if not o.under and c.state ~= "disabled" then W.zone(c, cx, cy, cw, ch, win) end
      elseif t == "text" then
        if #tab_rows > 0 and on_tab_row(c) and (c.kind or ""):find("ALIGN_CENTER") then
          -- the page shown, among the tabs: a raised tab of the tabs' size
          local tw = 99 * a.k
          generic.tab(cx + cw / 2 - tw / 2, cy - 2 * a.k, tw, 22 * a.k, txt.label(W.label_of(c)), true, false, fs)
        else
          W.text(c, cx, cy, cw, ch, { size = fs })
        end
        W.images(c, a)
      elseif t == "button" then
        if tiny(c) then
          if not o.under and c.state ~= "disabled" then W.zone(c, cx, cy, math.max(cw, 4), math.max(ch, 4), win, { focusable = false }) end
        elseif art:find("b_tab") then
          local k = "w:" .. c.id
          generic.tab(cx, cy, cw, ch, txt.label(W.label_of(c)), false, hot.hover == k or hot.focus == k, fs)
          if hot.focus == k then st.frame(cx + 2, cy + 2, cw - 4, ch - 4, C.focus) end
          if not o.under and c.state ~= "disabled" then W.zone(c, cx, cy, cw, ch, win) end
        elseif art:find("blankbox") then
          -- an invisible press zone of the game (over a picture or a view)
          if not o.under and c.state ~= "disabled" then W.zone(c, cx, cy, cw, ch, win, { focusable = false }) end
        else
          local bo = { size = fs }
          if art:find("b_race") then bo.default = true end
          if art:find("b_return") then bo.icon = "back" bo.label = txt.tr("Back") end
          if art:find("b_adv") then bo.label = "…" end
          W.draw(c, cx, cy, math.max(cw, fs * 2.2), math.max(ch, fs + 6), win, bo)
        end
      elseif t == "toggle" and tiny(c) then
        W.toggle(c, cx, cy, fs * 10, fs + 6, win, { size = fs })
      elseif t == "toggle" and art:find("b_side") then
        W.toggle(c, cx, cy, cw, math.max(ch, fs + 6), win, { as_button = true, size = fs })
      elseif t == "spinner" then
        local so = { size = fs }
        local cap = txt.trim(c.caption or "")
        local shows = cap ~= "" and (c.text or ""):find(cap, 1, true) ~= nil
        if not shows and c.w > 400 then
          -- a spinner the game draws as the right column of a row (its caption is the left one's): its box at its right end
          so.box = 226 * a.k
          so.caption = false
        end
        -- a small button over the caption's place (the game's "advanced" button): the caption after it; buttons over
        -- its right end (the profile's Create and Delete, and their frame, as in the game's art): its box ends before them
        local trail = nil
        for _, b in ipairs(list) do
          if b.type == "button" and b.w < 80 and b.y >= c.y - 4 and b.y < c.y + c.h and b.x >= c.x - 4 and b.x < c.x + 80 then
            so.cap_x = a.x + (b.x + b.w) * a.k + st.px(6)
          end
          if b.type == "button" and not b.branch and b.y < c.y + c.h and b.y + b.h > c.y and b.x >= c.x + c.w / 2 and b.x < c.x + c.w then
            trail = math.min(trail or 1e9, b.x)
          end
        end
        if trail then so.right = a.x + (trail - 6) * a.k end
        W.spinner(c, cx, cy, cw, math.max(ch, fs + 6), win, so)
      else
        W.draw(c, cx, cy, cw, math.max(ch, (t == "textbox" or t == "check" or t == "toggle") and fs + 6 or ch), win,
          { size = fs, room = (t == "check" or t == "toggle") and fs * 12 or nil })
      end
      if o.under then hot.mute(false) end
    end
  end
  return a
end

return generic
