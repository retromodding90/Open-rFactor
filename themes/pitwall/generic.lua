-- The generic layout: any page of the game in the theme's style, every widget with its function (docs/MODDING_THEMES.md,
-- "A generic layout"). The page's 800 x 600 places (its widgets' rectangles in ui.page()) are kept, mapped into the
-- theme's content area without being stretched; the game's art is left out, each widget is drawn as the theme's own
-- (a panel, a button, a list, a spinner...), and the theme's input acts on it through the interface. A theme may copy
-- this file and change its look: nothing in it is Pit Wall's but the style table it is given.
local generic = {}

local st          -- the style (colours, fonts, px)
local scr         -- the screen (sys.screen())
local focus = nil -- the widget the pad's cross presses (its id), moved by the d-pad
local hover = nil
local held = nil  -- {id, kind} the left button holds (a slider follows it)
local titles = {} -- a page's title: the caption of what opened it (translated by the game), kept by page name
local tab_regions = {}

function generic.init(style)
  st = style
end

function generic.resize(screen)
  scr = screen
end

-- ---- helpers ----

local function trim(s)
  return (s or ""):gsub("^%s+", ""):gsub("%s+$", "")
end

-- A page's name as words ("VEHICLE_PAGE_SKINS" -> "Vehicle page skins").
local function pretty(name)
  local s = trim((name or ""):gsub("[_%-]+", " ")):lower()
  return (s:gsub("^%l", string.upper))
end

function generic.title_of(page)
  return titles[page.name] or lang.t("page." .. page.name, pretty(page.name))
end

function generic.set_title(name, title)
  if name and title and title ~= "" then titles[name] = title end
end

-- The text of a widget as its page writes it: its value or its captured texts, else its caption.
local function label_of(c)
  if c.label and c.label ~= "" then return c.label end
  if c.text and c.text ~= "" then return c.text end
  return c.caption or ""
end

local function interactive(c)
  local t = c.type
  return t == "button" or t == "toggle" or t == "check" or t == "list" or t == "spinner" or t == "slider" or t == "textbox" or t == "timeline"
end

-- ---- the content area: the page's 800 x 600 mapped without stretching ----

-- The area the page's widgets live in (inside the theme's header and footer), and its scale k (pixels per unit).
function generic.area(x, y, w, h)
  local k = math.min(w / 800, h / 600)
  return { x = math.floor(x + (w - 800 * k) / 2), y = math.floor(y + (h - 600 * k) / 2), k = k }
end

local function map(a, c)
  return a.x + c.x * a.k, a.y + c.y * a.k, math.max(c.w, 1) * a.k, math.max(c.h, 1) * a.k
end

-- The font size for a widget of h units: its line in the page, never under 11 px.
local function fsize(a, h)
  local v = math.min(h * a.k * 0.62, 15 * a.k)
  return math.max(11, math.floor(v + 0.5))
end

-- ---- drawing a widget ----

local function draw_text_fit(font, size, x, y, w, text, color, align)
  local t = gfx.fit(font, size, text, w)
  gfx.text(font, size, x, y, t, color, align or "left", w)
end

local function vcenter(size, y, h)
  local _, lh = gfx.measure(st.font.body, size, "Ag")
  return y + (h - lh) / 2
end

local function draw_button(c, x, y, w, h, size, on)
  local C = st.color
  local dis = c.state == "disabled"
  local bg = on and C.accent or (hover == c.id or focus == c.id) and C.hover or C.field
  if dis then bg = C.panel end
  st.cut(x, y, w, h, bg, math.min(8, h * 0.25), 0, 0, 0)
  st.frame(x, y, w, h, focus == c.id and C.accent or C.line)
  local text = label_of(c)
  local col = dis and C.dim or on and C.accent_dark or C.text
  if trim(text) == "" and ((c.targets and c.targets[1]) or (c.codes and c.codes[1])) then
    -- a button the game shows as a picture only (the arrow before a spinner's caption, to its page): a chevron
    local s = math.min(h * 0.5, w * 0.4)
    local cx, cy = x + w / 2, y + h / 2
    gfx.poly({ cx - s * 0.3, cy - s * 0.5, cx + s * 0.4, cy, cx - s * 0.3, cy + s * 0.5 }, dis and C.dim or C.accent)
    return
  end
  draw_text_fit(st.font.semi, size, x + 6, vcenter(size, y, h), w - 12, text, col, "center")
end

local function draw_list(c, x, y, w, h, a)
  local C = st.color
  gfx.rect(x, y, w, h, C.panel)
  st.frame(x, y, w, h, focus == c.id and C.accent or C.line)
  local rows = ui.rows(c.id)
  local size = math.max(11, math.floor(13 * a.k * 1.0 + 0.5))
  local _, lh = gfx.measure(st.font.body, size, "Ag")
  local rh = math.floor(lh + 6)
  local n = math.max(1, math.floor((h - 4) / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  local regions = {}
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = y + 2 + (i - first) * rh
    if r.selected then
      gfx.rect(x + 2, ry, w - 4, rh, C.hover)
      gfx.rect(x + 2, ry, 3, rh, C.accent)
    end
    local ind = 8 + (r.depth or 0) * 14
    if r.kind == "folder" then
      st.arrow(x + ind, ry + rh / 2 - 4, 8, r.open and C.accent or C.muted)
      ind = ind + 14
    end
    local col = r.kind == "text" and C.muted or r.selected and C.text or C.text2
    local cols = r.cols or { r.text }
    if #cols > 1 then
      local cw = (w - ind - 8) / #cols
      for k, t in ipairs(cols) do
        draw_text_fit(k == 1 and st.font.medium or st.font.mono, size, x + ind + (k - 1) * cw, ry + 3, cw - 6, t, col)
      end
    else
      draw_text_fit(st.font.medium, size, x + ind, ry + 3, w - ind - 8, r.text, col)
    end
    regions[#regions + 1] = { i = i, y = ry, h = rh }
  end
  gfx.unclip()
  -- the bar: where the rows shown are among all of them (a press or a drag on its strip scrolls the list there)
  local bar = nil
  if #rows > n then
    local bh = math.max(12, h * n / #rows)
    local by = y + (h - bh) * (first - 1) / math.max(1, #rows - n)
    gfx.rect(x + w - 4, by, 3, bh, (held and held.id == c.id) and C.accent or C.line2)
    bar = { x = x + w - 12, y = y, h = h, bh = bh }
  end
  return { first = first, rh = rh, n = n, y = y + 2, rows = #rows, bar = bar }
end

-- The list's bar pressed or dragged at the pointer's height: the rows shown from there.
local function bar_to(id, l, py)
  local b = l.bar
  local f = (py - b.y - b.bh / 2) / math.max(1, b.h - b.bh)
  local want = 1 + math.floor(math.max(0, math.min(1, f)) * (l.rows - l.n) + 0.5)
  local cur = ui.first(id, l.n)
  if want ~= cur then ui.scroll(id, want - cur) end
end

-- A spinner: its caption, then its box with an arrow at each end. o, the buttons the game puts over its rectangle:
-- o.lead, its caption starts there (after the buttons over its left); o.trail, its box ends there (before the buttons
-- over its right end), moved left as far as its caption lets it.
local function draw_spinner(c, x, y, w, h, size, o)
  local C = st.color
  local cap = c.caption or ""
  local value = c.value or ""
  if value == "" then value = "–" end
  local cx = o and o.lead or x
  local right = o and o.trail or x + w
  local bw = math.min(right - x, math.max(h * 5, w * 0.55))
  local bx = right - bw
  if cap ~= "" and o and o.trail then
    local ce = cx + gfx.measure(st.font.medium, size, cap) + 8
    if bx < ce then bx = math.min(ce, right - h * 4) bw = right - bx end
  end
  if cap ~= "" and bx > cx then
    draw_text_fit(st.font.medium, size, cx, vcenter(size, y, h), bx - cx - 6, cap, C.muted)
  else
    bx, bw = x, right - x
  end
  gfx.rect(bx, y, bw, h, (hover == c.id or focus == c.id) and C.hover or C.field)
  st.frame(bx, y, bw, h, focus == c.id and C.accent or C.line)
  local aw = math.min(h, bw * 0.2)
  local col = (c.state == "disabled" or c.locked) and C.dim or C.accent
  gfx.poly({ bx + aw * 0.62, y + h * 0.3, bx + aw * 0.62, y + h * 0.7, bx + aw * 0.32, y + h * 0.5 }, col)
  gfx.poly({ bx + bw - aw * 0.62, y + h * 0.3, bx + bw - aw * 0.32, y + h * 0.5, bx + bw - aw * 0.62, y + h * 0.7 }, col)
  draw_text_fit(st.font.semi, size, bx + aw, vcenter(size, y, h), bw - aw * 2, value, C.text, "center")
  return { bx = bx, bw = bw, aw = aw, x0 = cx, x1 = right }
end

local function draw_slider(c, x, y, w, h, size)
  local C = st.color
  local cap = c.caption or ""
  local tx, tw = x, w
  local vw = math.min(w * 0.25, size * 4)
  if cap ~= "" then
    local lw = math.min(w * 0.4, gfx.measure(st.font.medium, size, cap) + 8)
    draw_text_fit(st.font.medium, size, x, vcenter(size, y, h), lw - 6, cap, C.muted)
    tx, tw = x + lw, w - lw
  end
  tw = tw - vw
  local ty = y + h / 2 - 2
  gfx.rect(tx, ty, tw, 4, C.line)
  local share = c.share or 0
  gfx.rect(tx, ty, tw * share, 4, C.accent)
  gfx.rect(tx + tw * share - 3, y + h * 0.2, 6, h * 0.6, (hover == c.id or focus == c.id) and C.text or C.text2)
  draw_text_fit(st.font.mono, size, tx + tw + 4, vcenter(size, y, h), vw - 4, c.value or "", C.text, "right")
  return { tx = tx, tw = tw }
end

local function draw_check(c, x, y, w, h, size)
  local C = st.color
  local b = math.min(h, size + 6)
  local by = y + (h - b) / 2
  gfx.rect(x, by, b, b, C.field)
  st.frame(x, by, b, b, focus == c.id and C.accent or C.line)
  if c.on then gfx.rect(x + 4, by + 4, b - 8, b - 8, c.locked and C.dim or C.accent) end
  local cap = c.caption or ""
  if cap ~= "" then
    -- the game puts a check box's caption at its left: the theme writes it after the box when there is room
    draw_text_fit(st.font.medium, size, x + b + 6, vcenter(size, y, h), math.max(w - b - 6, size * 8), cap, C.text2)
  end
end

local function draw_textbox(c, x, y, w, h, size)
  local C = st.color
  gfx.rect(x, y, w, h, C.bg)
  st.frame(x, y, w, h, (c.typing or focus == c.id) and C.accent or C.line2)
  local t = c.value or ""
  if c.typing and math.floor(sys.time() * 2) % 2 == 0 then t = t .. "_" end
  local _, lh = gfx.measure(st.font.body, size, "Ag")
  gfx.clip(x + 2, y, w - 4, h)
  local tw = gfx.measure(st.font.medium, size, t)
  local tx = x + 6
  if tw > w - 12 then tx = x + w - 6 - tw end
  gfx.text(st.font.medium, size, tx, y + (h - lh) / 2, t, C.text)
  gfx.unclip()
end

local function draw_text(c, x, y, w, h, size)
  local C = st.color
  local t = label_of(c)
  if t == "" then return end
  local col = C.text2
  local align = "left"
  if c.kind:find("ALIGN_CENTER") then align = "center" elseif c.kind:find("ALIGN_RIGHT") then align = "right" end
  local font = st.font.medium
  if c.kind:find("GAMEMESSAGE") then return end -- the message is the footer's
  local tw = gfx.measure(font, size, t)
  if tw > w and h >= size * 2.6 then
    -- a long text in a tall box: its lines (cut at spaces)
    local lines, line = {}, ""
    for word in t:gmatch("%S+") do
      local try = line == "" and word or (line .. " " .. word)
      if gfx.measure(font, size, try) > w and line ~= "" then
        lines[#lines + 1] = line
        line = word
      else
        line = try
      end
    end
    lines[#lines + 1] = line
    local _, lh = gfx.measure(font, size, "Ag")
    for i, l in ipairs(lines) do
      if (i - 1) * lh > h then break end
      gfx.text(font, size, x, y + (i - 1) * lh, l, col, align, w)
    end
    return
  end
  -- a short box: the text keeps its room (the game's boxes grow around their text)
  local ww = math.max(w, math.min(tw, size * 30))
  draw_text_fit(font, size, x, vcenter(size, y, h), ww, t, col, align)
end

local function draw_images(c, x, y, w, h, a)
  if not c.images then return end
  for _, im in ipairs(c.images) do
    if im.file then
      gfx.game_image(im.name, a.x + im.x * a.k, a.y + im.y * a.k, im.w * a.k, im.h * a.k)
    end
  end
end

-- A branch's button (the page's widget): drawn at its place, at least readable; its zone is that drawing.
local function branch_rect(b, a)
  local size = fsize(a, b.h)
  return a.x + b.x * a.k, a.y + b.y * a.k, math.max(b.w * a.k, size * 7), math.max(b.h * a.k, size + 8), size
end

-- The navbar: the open branch's tabs as a column (the branches' own buttons are the page's widgets). As the game's
-- navbar hangs them under their branch's button and pushes the next branches down by their room (main.c tab_at,
-- navbar_rest_y), the column starts under the open branch's button and fills the room down to the next one.
local function draw_navbar(c, a, page)
  local C = st.color
  tab_regions = {}
  if not c.tabs or c.open == 0 then return end
  local x, y = a.x + c.x * a.k, a.y + c.y * a.k
  local size = math.max(11, math.floor(14 * a.k + 0.5))
  local _, lh = gfx.measure(st.font.cond, size, "Ag")
  local row = lh + 10
  local count = 0
  for _, t in ipairs(c.tabs) do
    if t.branch == c.open then count = count + 1 end
  end
  local open, next_y = nil, nil
  for _, b in ipairs(page.controls) do
    if b.type == "button" and b.branch == c.open then open = b end
  end
  if open then
    local _, oy, _, oh = branch_rect(open, a)
    y = oy + oh
    for _, b in ipairs(page.controls) do
      if b.type == "button" and b.branch and b.branch ~= c.open and b.y > open.y then
        local by = a.y + b.y * a.k
        if not next_y or by < next_y then next_y = by end
      end
    end
    if next_y and count > 0 and next_y - y >= count * (lh + 4) then row = math.min(row, (next_y - y) / count) end
  end
  local n = 0
  local w = math.max(c.w * a.k, size * 9)
  for _, t in ipairs(c.tabs) do
    if t.branch == c.open then
      local ty = y + n * row
      local cur = ui.page().name == t.page
      gfx.rect(x, ty, w, row - 2, cur and C.hover or C.panel)
      if cur then gfx.rect(x, ty, 3, row - 2, C.accent) end
      draw_text_fit(st.font.cond, size, x + 12, ty + (row - 2 - lh) / 2, w - 16, lang.upper(t.label), cur and C.text or C.text2)
      tab_regions[#tab_regions + 1] = { x = x, y = ty, w = w, h = row - 2, branch = t.branch, index = t.index }
      n = n + 1
    end
  end
end

-- ---- buttons the game puts over or around other widgets ----

-- A button that does nothing and says nothing: a GENERIC one without a caption, targets, codes or a way back.
local function idle(c)
  return c.type == "button" and not c.branch and (c.kind or ""):find("^GENERIC") ~= nil and trim(label_of(c)) == ""
    and #(c.targets or {}) == 0 and #(c.codes or {}) == 0 and not c.back
end

-- The page's frames and the buttons over its spinners (units of the page). A frame is an idle button holding other
-- buttons (the game's picture of a box around a group of them: around the profile's Create and Delete, around the
-- arrows before the profile's spinners): drawn as an outline, it takes no press. A button over a spinner's rectangle
-- belongs to its row, as in the game's art: over its left part (the arrow to the spinner's page) the caption goes after
-- it (lead), over its right end (the profile's Create and Delete, and their frame) the box ends before it (trail).
local frames = {}
local function overlaps(page)
  local inner = {}
  frames = {}
  for _, f in ipairs(page.controls) do
    if idle(f) then
      for _, b in ipairs(page.controls) do
        local mx, my = b.x + b.w / 2, b.y + b.h / 2
        if b ~= f and b.type == "button" and not idle(b) and mx >= f.x and mx <= f.x + f.w and my >= f.y and my <= f.y + f.h then
          frames[f.id] = true
          break
        end
      end
    end
  end
  for _, c in ipairs(page.controls) do
    if c.type == "spinner" then
      local lead, trail = nil, nil
      for _, b in ipairs(page.controls) do
        if b.type == "button" and not b.branch and (frames[b.id] or not idle(b)) and b.y < c.y + c.h and b.y + b.h > c.y then
          if not frames[b.id] and b.x >= c.x - 4 and b.x + b.w <= c.x + c.w / 2 then
            lead = math.max(lead or 0, b.x + b.w)
          elseif b.x >= c.x + c.w / 2 and b.x < c.x + c.w then
            trail = math.min(trail or 1e9, b.x)
          end
        end
      end
      if lead or trail then inner[c.id] = { lead = lead, trail = trail } end
    end
  end
  return inner
end

-- One page in the area a (its widgets, in the page's order), under: drawn dimmed, no input.
local lists = {}
local spinners = {}
local sliders = {}

function generic.draw_page(page, a, under)
  local C = st.color
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then page.open_branch = c.open end
  end
  local inner = overlaps(page)
  for _, c in ipairs(page.controls) do
    local x, y, w, h = map(a, c)
    local size = fsize(a, c.h)
    local t = c.type
    local rx, rw, rh = x, w, h
    if t == "picture" then
      draw_images(c, x, y, w, h, a)
    elseif t == "showroom" then
      car.view(x, y, w, h)
    elseif t == "view" then
      gfx.rect(x, y, w, h, "#000000")
      gfx.view(x, y, w, h)
    elseif t == "video" then
      -- the game's video banners: the theme keeps its own background there
    elseif t == "navbar" then
      if not under then draw_navbar(c, a, page) end
    elseif t == "button" and frames[c.id] then
      st.frame(x, y, w, h, C.line)
    elseif t == "button" or t == "toggle" then
      if c.branch then
        local bx, by, bw, bh, bs = branch_rect(c, a)
        draw_button(c, bx, by, bw, bh, bs, c.branch == (page.open_branch or -1))
        rw, rh = bw, bh
      else
        draw_button(c, x, y, w, h, size, false)
      end
    elseif t == "list" then
      lists[c.id] = draw_list(c, x, y, w, h, a)
    elseif t == "spinner" then
      local o = inner[c.id]
      if o then o = { lead = o.lead and a.x + (o.lead + 6) * a.k, trail = o.trail and a.x + (o.trail - 6) * a.k } end
      local s = draw_spinner(c, x, y, w, h, size, o)
      spinners[c.id] = s
      -- with buttons over it, its zone is its caption and its box: not theirs, nor the gap before them
      if o then rx, rw = s.x0, s.x1 - s.x0 end
    elseif t == "slider" then
      sliders[c.id] = draw_slider(c, x, y, w, h, size)
    elseif t == "check" then
      draw_check(c, x, y, w, h, size)
    elseif t == "textbox" then
      draw_textbox(c, x, y, w, h, size)
    elseif t == "timeline" then
      gfx.rect(x, y + h / 2 - 3, w, 6, C.line)
      draw_images(c, x, y, w, h, a)
    else
      draw_images(c, x, y, w, h, a)
      draw_text(c, x, y, w, h, size)
    end
    if not under and interactive(c) and c.state ~= "disabled" and not frames[c.id] then ui.region(c.id, rx, y, rw, rh) end
  end
  if under then gfx.rect(0, 0, scr.w, scr.h, "#000000A0") end
end

-- ---- input ----

local function act(c, fx, fy, ev)
  local t = c.type
  if t == "button" or t == "toggle" or t == "check" or t == "textbox" then
    if c.targets and c.targets[1] then generic.set_title(c.targets[1], label_of(c)) end
    ui.press(c.id)
  elseif t == "timeline" then
    ui.press(c.id, fx, fy)
  elseif t == "spinner" then
    ui.adjust(c.id, fx < 0.5 and -1 or 1)
  elseif t == "slider" then
    local s = sliders[c.id]
    if s and ev then ui.set(c.id, (ev.x - s.tx) / math.max(1, s.tw)) else ui.adjust(c.id, fx < 0.5 and -1 or 1) end
  elseif t == "list" then
    local l = lists[c.id]
    if l and ev and l.bar and ev.x >= l.bar.x then
      bar_to(c.id, l, ev.y)
    elseif l and ev then
      local row = l.first + math.floor((ev.y - l.y) / l.rh)
      if row >= 1 and row <= l.rows then ui.select(c.id, row) end
    end
  end
end

local function control_by_id(page, id)
  for _, c in ipairs(page.controls) do
    if c.id == id then return c end
  end
end

-- The spinner's halves are its arrows: where its box is.
local function spinner_fx(c, ev, fx)
  local s = spinners[c.id]
  if s and ev then return (ev.x - s.bx) / math.max(1, s.bw) end
  return fx
end

-- The d-pad moves the focus to the nearest widget that way (the regions of the last frame).
local function move_focus(page, dx, dy)
  local cur = focus and control_by_id(page, focus)
  local best, bestd = nil, 1e9
  local cx, cy = scr.w / 2, scr.h / 2
  if cur then cx, cy = cur.x + cur.w / 2, cur.y + cur.h / 2 end
  for _, c in ipairs(page.controls) do
    if interactive(c) and c.state ~= "disabled" and c.id ~= focus and not frames[c.id] then
      local x, y = c.x + c.w / 2, c.y + c.h / 2
      local ex, ey = x - cx, y - cy
      local along = ex * dx + ey * dy
      if along > 1 or not cur then
        local d = along + math.abs(ex * dy + ey * dx) * 2
        if d < bestd then best, bestd = c.id, d end
      end
    end
  end
  if best then focus = best end
end

function generic.input(ev, page)
  if ev.type == "move" then
    local id = ui.at(ev.x, ev.y)
    if type(id) ~= "number" then id = nil end -- a theme's own button (a named region) is its layout's
    if id ~= hover and id then ui.sound(id, false) end
    hover = id
    if held and held.type == "slider" then
      local c = control_by_id(page, held.id)
      local s = c and sliders[c.id]
      if s then ui.set(c.id, (ev.x - s.tx) / math.max(1, s.tw)) end
    elseif held and held.type == "bar" then
      local l = lists[held.id]
      if l and l.bar then bar_to(held.id, l, ev.y) end
    end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    for _, r in ipairs(tab_regions) do
      if ev.x >= r.x and ev.x < r.x + r.w and ev.y >= r.y and ev.y < r.y + r.h then
        ui.tab(r.branch, r.index)
        return true
      end
    end
    local id, fx, fy = ui.at(ev.x, ev.y)
    if type(id) ~= "number" then return false end
    local c = control_by_id(page, id)
    if not c then return false end
    focus = id
    if c.type == "spinner" then fx = spinner_fx(c, ev, fx) end
    act(c, fx, fy, ev)
    if c.type == "slider" then held = { id = id, type = "slider" } end
    local l = c.type == "list" and lists[c.id]
    if l and l.bar and ev.x >= l.bar.x then held = { id = id, type = "bar" } end
    return true
  end
  if ev.type == "up" then
    held = nil
    return false
  end
  if ev.type == "wheel" then
    local id = ui.at(ev.x, ev.y)
    if type(id) ~= "number" then id = nil end
    local c = id and control_by_id(page, id)
    if c and c.type == "list" then ui.scroll(c.id, -ev.dir) return true end
    if c and (c.type == "spinner" or c.type == "slider") then ui.adjust(c.id, ev.dir) return true end
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local b = ev.button or ev.key
    local c = focus and control_by_id(page, focus)
    -- up and down on the focused list: its row before or after (as the game's pad), out of it past its ends
    if (b == "up" or b == "down") and c and c.type == "list" then
      local row = (c.selected or 0) + (b == "up" and -1 or 1)
      if row >= 1 and row <= (c.count or 0) then ui.select(c.id, row) return true end
    end
    if b == "up" then move_focus(page, 0, -1) return true end
    if b == "down" then move_focus(page, 0, 1) return true end
    if (b == "pageup" or b == "pagedown") and c and c.type == "list" then
      local l = lists[c.id]
      ui.scroll(c.id, (b == "pageup" and -1 or 1) * (l and l.n or 5))
      return true
    end
    if (b == "left" or b == "right") and c and (c.type == "spinner" or c.type == "slider") then
      ui.adjust(c.id, b == "left" and -1 or 1)
      return true
    end
    if b == "left" then move_focus(page, -1, 0) return true end
    if b == "right" then move_focus(page, 1, 0) return true end
    if (b == "cross" or (b == "enter" and c)) and c then
      if c.type == "list" then
        local row = (c.selected or 0) + 1
        if row > (c.count or 0) then row = 1 end
        ui.select(c.id, row)
      else
        act(c, 0.5, 0.5, nil)
      end
      return true
    end
  end
  return false
end

function generic.reset_focus()
  focus, hover, held = nil, nil, nil
end

return generic
