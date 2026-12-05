-- Telemetry's generic layout: any page of the game in the theme's style, every widget with its function
-- (docs/MODDING_THEMES.md, "A generic layout"; started from Pit Wall's generic.lua). The page's 800 x 600 places (its
-- widgets' rectangles in ui.page()) are kept, mapped into the theme's content area without being stretched; the game's
-- art is left out and each widget is drawn as the theme's own: a metal button, a data table, a spinner with its - and +
-- keys, a slider, a check box with its light, a text box on a data screen, a label. The theme's input acts on each one
-- through the interface (ui.at, ui.press...), and the pad moves a focus between them.
local generic = {}

local st          -- the style (colours, fonts, px)
local scr         -- the screen (sys.screen())
local focus = nil -- the widget the pad's cross presses (its id), moved by the d-pad
local hover = nil
local held = nil  -- {id, type} the left button holds (a slider follows it)
local titles = {} -- a page's title: the caption of what opened it (translated by the game), kept by page name
local tab_regions = {}
local extra = {}  -- regions the theme's own layouts add to the generic input: {x, y, w, h, act}

function generic.init(style)
  st = style
end

function generic.resize(screen)
  scr = screen
end

function generic.focus() return focus end
function generic.hover() return hover end
function generic.set_focus(id) focus = id end

-- ---- helpers ----

local function trim(s)
  return (s or ""):gsub("^%s+", ""):gsub("%s+$", "")
end

-- A page's name as words ("VEHICLE_PAGE_SKINS" -> "Vehicle page skins").
local function pretty(name)
  local s = trim((name or ""):gsub("[_%-]+", " ")):lower()
  return (s:gsub("^%l", string.upper))
end
generic.pretty = pretty

function generic.title_of(page)
  return titles[page.name] or lang.t("page." .. page.name, pretty(page.name))
end

-- The dictionary changed: the titles kept from the captions pressed are the old language's.
function generic.clear_titles()
  titles = {}
end

function generic.opener_title(name)
  return titles[name]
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
generic.label_of = label_of

local function interactive(c)
  local t = c.type
  return t == "button" or t == "toggle" or t == "check" or t == "list" or t == "spinner" or t == "slider" or t == "textbox" or t == "timeline"
end
generic.interactive = interactive

-- ---- the content area: the page's 800 x 600 mapped without stretching ----

-- The area the page's widgets live in (inside the theme's frame), and its scale k (pixels per unit).
function generic.area(x, y, w, h)
  local k = math.min(w / 800, h / 600)
  return { x = math.floor(x + (w - 800 * k) / 2), y = math.floor(y + (h - 600 * k) / 2), k = k }
end

local function map(a, c)
  local kx = a.kx or a.k
  return a.x + c.x * kx, a.y + c.y * a.k, math.max(c.w, 1) * kx, math.max(c.h, 1) * a.k
end
generic.map = map

-- The font size for a widget of h units: its line in the page, never under 11 px.
local function fsize(a, h)
  local v = math.min(h * a.k * 0.62, 15 * a.k)
  return math.max(11, math.floor(v + 0.5))
end
generic.fsize = fsize

-- ---- drawing a widget ----

local function draw_text_fit(font, size, x, y, w, text, color, align)
  local t = gfx.fit(font, size, text, w)
  gfx.text(font, size, x, y, t, color, align or "left", w)
end

local function vcenter(font, size, y, h)
  local _, lh = gfx.measure(font, size, "Ag")
  return y + (h - lh) / 2
end

function generic.draw_button(c, x, y, w, h, size, on)
  local C = st.color
  local dis = c.state == "disabled"
  local hot = hover == c.id or focus == c.id
  if dis then
    gfx.gradient(x, y, w, h, "#24272C", "#141619", true)
    st.frame(x, y, w, h, "#33373D")
  else
    st.metal(x, y, w, h, hot, on, math.min(4, h * 0.12))
  end
  if focus == c.id and not on then st.frame(x - 1, y - 1, w + 2, h + 2, C.accent) end
  local l = label_of(c)
  if trim(l) == "" and c.targets and c.targets[1] and generic.page_label then l = generic.page_label(c.targets[1]) end
  local text = lang.upper(l)
  local col = dis and C.dark or on and C.text or C.text3
  draw_text_fit(st.font.cond_b, size, x + 6, vcenter(st.font.cond_b, size, y, h), w - 12, text, col, "center")
end

-- A data table: rows on a data screen, the chosen one red fading out, the figures in the monospaced face.
function generic.draw_list(c, x, y, w, h, a, size)
  local C = st.color
  st.screen(x, y, w, h, 4)
  if focus == c.id then st.frame(x - 1, y - 1, w + 2, h + 2, C.accent) end
  local rows = ui.rows(c.id)
  size = size or math.max(11, math.min(st.px(scr.s, 17), math.floor(13 * a.k + 0.5)))
  local _, lh = gfx.measure(st.font.body, size, "Ag")
  local rh = math.floor(lh + 6)
  local n = math.max(1, math.floor((h - 4) / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = y + 2 + (i - first) * rh
    if r.selected then
      gfx.gradient(x + 2, ry, (w - 4) * 0.7, rh, gfx.alpha(C.accent, 0.55), gfx.alpha(C.accent, 0), false)
      gfx.rect(x + 2, ry, 3, rh, C.accent)
    elseif i % 2 == 0 then
      gfx.rect(x + 2, ry, w - 4, rh, "#FFFFFF06")
    end
    local ind = 8 + (r.depth or 0) * 14
    if r.kind == "folder" then
      local s = math.max(6, size * 0.5)
      if r.open then
        gfx.poly({ x + ind, ry + rh / 2 - s * 0.3, x + ind + s, ry + rh / 2 - s * 0.3, x + ind + s / 2, ry + rh / 2 + s * 0.4 }, C.label)
      else
        st.arrow(x + ind + 1, ry + rh / 2 - s / 2, s, C.dim)
      end
      ind = ind + s + 6
    end
    local col = r.kind == "text" and C.dim or r.selected and C.label or C.text2
    local cols = r.cols or { r.text }
    if #cols > 1 then
      local cw = (w - ind - 8) / #cols
      for k, t in ipairs(cols) do
        local f = k == 1 and (r.selected and st.font.semi or st.font.medium) or st.mono_font(t)
        draw_text_fit(f, size, x + ind + (k - 1) * cw, ry + 3, cw - 6, t, col)
      end
    else
      draw_text_fit(r.selected and st.font.semi or st.font.medium, size, x + ind, ry + 3, w - ind - 12, r.text, col)
    end
  end
  gfx.unclip()
  -- the scroll bar: the design's dashed rail and its metal thumb (a press or a drag on it scrolls the list there)
  local bar = nil
  if #rows > n then
    local bx = x + w - 7
    for yy = y + 4, y + h - 8, 8 do gfx.rect(bx + 1, yy, 3, 4, C.dark) end
    local bh = math.max(12, h * n / #rows)
    local by = y + (h - bh) * (first - 1) / math.max(1, #rows - n)
    gfx.gradient(bx - 2, by, 9, bh, (held and held.id == c.id) and C.accent or C.soft, C.edge2, true)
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

-- The design's - and + keys.
function generic.key(x, y, w, h, minus, hot, dis)
  local C = st.color
  gfx.gradient(x, y, w, h, dis and "#33373D" or hot and "#6B717A" or C.key_top, dis and "#1B1E22" or C.key_bot, true)
  st.frame(x, y, w, h, dis and "#3A3F46" or C.edge2)
  local col = dis and C.dark or C.text
  local t = math.max(2, math.floor(h * 0.1))
  local s = math.min(w, h) * 0.42
  gfx.rect(x + (w - s) / 2, y + (h - t) / 2, s, t, col)
  if not minus then gfx.rect(x + (w - t) / 2, y + (h - s) / 2, t, s, col) end
end

-- A spinner: its caption in yellow, then a data box: - on its left, the value, + on its right (a press on the left
-- half steps it down, on the right half up, as themetest and the pad expect). o, the buttons the game puts over its
-- rectangle (generic.draw_page): o.lead, its caption starts there (after the buttons over its left); o.trail, its box
-- ends there (before the buttons over its right end), moved left as far as its caption lets it.
function generic.draw_spinner(c, x, y, w, h, size, o)
  local C = st.color
  local cap = c.caption or ""
  local value = c.value or ""
  if value == "" then value = "–" end
  local cx = o and o.lead or x
  local right = o and o.trail or x + w
  local bw = math.min(right - x, math.max(h * 5, w * 0.55))
  local bx = right - bw
  if cap ~= "" and o and o.trail then
    local ce = cx + gfx.measure(st.font.semi, size, cap) + 10
    if bx < ce then bx = math.min(ce, right - h * 4) bw = right - bx end
  end
  if cap ~= "" and bx > cx then
    draw_text_fit(st.font.semi, size, cx, vcenter(st.font.semi, size, y, h), bx - cx - 8, cap, C.label, "right")
  else
    bx, bw = x, right - x
  end
  local dis = c.state == "disabled" or c.locked
  local hot = hover == c.id or focus == c.id
  gfx.rect(bx, y, bw, h, C.data)
  st.frame(bx, y, bw, h, focus == c.id and C.accent or hot and C.edge2 or C.line)
  local kw = math.min(h, bw * 0.22)
  generic.key(bx + 1, y + 1, kw - 1, h - 2, true, hot, dis)
  generic.key(bx + bw - kw, y + 1, kw - 1, h - 2, false, hot, dis)
  local f = st.mono_font(value)
  draw_text_fit(f, size, bx + kw + 4, vcenter(f, size, y, h), bw - 2 * kw - 8, value, dis and C.dim or C.text, "center")
  return { bx = bx, bw = bw, aw = kw }
end

-- A slider: its caption, the rail with its red fill, the metal knob, the value.
function generic.draw_slider(c, x, y, w, h, size)
  local C = st.color
  local cap = c.caption or ""
  local tx, tw = x, w
  local vw = math.min(w * 0.25, size * 4)
  if cap ~= "" then
    local lw = math.min(w * 0.4, gfx.measure(st.font.semi, size, cap) + 10)
    draw_text_fit(st.font.semi, size, x, vcenter(st.font.semi, size, y, h), lw - 8, cap, C.label)
    tx, tw = x + lw, w - lw
  end
  tw = tw - vw
  local rh = math.max(4, math.floor(h * 0.18))
  local ty = y + h / 2 - rh / 2
  gfx.rect(tx, ty, tw, rh, C.data)
  st.frame(tx, ty, tw, rh, C.line)
  local share = math.max(0, math.min(1, c.share or 0))
  gfx.gradient(tx + 1, ty + 1, (tw - 2) * share, rh - 2, C.accent_lo, C.accent, false)
  local kw = math.max(6, math.floor(h * 0.3))
  local hot = hover == c.id or focus == c.id
  gfx.gradient(tx + tw * share - kw / 2, y + h * 0.15, kw, h * 0.7, hot and "#E3E6E9" or C.soft, C.edge2, true)
  st.frame(tx + tw * share - kw / 2, y + h * 0.15, kw, h * 0.7, focus == c.id and C.accent or C.metal_bot)
  local v = c.value or ""
  draw_text_fit(st.mono_font(v), size, tx + tw + 6, vcenter(st.font.mono, size, y, h), vw - 6, v, C.text, "right")
  return { tx = tx, tw = tw }
end

-- A check box: a metal key with the design's light (red when on), its caption after it.
function generic.draw_check(c, x, y, w, h, size)
  local C = st.color
  local b = math.min(h, size + 8)
  local by = y + (h - b) / 2
  local hot = hover == c.id or focus == c.id
  gfx.gradient(x, by, b, b, hot and "#4D525A" or C.metal_top, C.metal_bot, true)
  st.frame(x, by, b, b, focus == c.id and C.accent or C.edge)
  local lw, lh = b * 0.62, math.max(3, b * 0.2)
  local lx, ly = x + (b - lw) / 2, by + (b - lh) / 2
  if c.on then
    gfx.rect(lx - 2, ly - 2, lw + 4, lh + 4, gfx.alpha(c.locked and C.dim or C.accent, 0.35))
    gfx.rect(lx, ly, lw, lh, c.locked and C.dim or C.accent_glow)
  else
    gfx.rect(lx, ly, lw, lh, "#3A0A0D")
  end
  local cap = c.caption or ""
  if cap ~= "" then
    draw_text_fit(st.font.medium, size, x + b + 8, vcenter(st.font.medium, size, y, h), math.max(w - b - 8, size * 8), cap, C.text2)
  end
end

-- A text box: a data screen, its text in the monospaced face, the caret while it types.
function generic.draw_textbox(c, x, y, w, h, size)
  local C = st.color
  gfx.rect(x, y, w, h, C.data)
  st.frame(x, y, w, h, (c.typing or focus == c.id) and C.accent or hover == c.id and C.edge2 or C.line2)
  local t = c.value or ""
  if c.typing and math.floor(sys.time() * 2) % 2 == 0 then t = t .. "_" end
  local f = st.mono_font(t)
  local _, lh = gfx.measure(f, size, "Ag")
  gfx.clip(x + 2, y, w - 4, h)
  local tw = gfx.measure(f, size, t)
  local tx = x + 6
  if tw > w - 12 then tx = x + w - 6 - tw end
  gfx.text(f, size, tx, y + (h - lh) / 2, t, C.text)
  gfx.unclip()
end

-- Is a text a heading (short, in capitals, a caption of the page rather than a value)?
local function heading(c, t)
  if c.kind:find("^APP_") then return false end
  if #t > 40 then return false end
  return t == t:upper() and t:find("%a") ~= nil
end

function generic.draw_text(c, x, y, w, h, size)
  local C = st.color
  local t = label_of(c)
  if t == "" then return end
  if c.kind:find("GAMEMESSAGE") then return end -- the message is the footer's
  local align = "left"
  if c.kind:find("ALIGN_CENTER") then align = "center" elseif c.kind:find("ALIGN_RIGHT") then align = "right" end
  local font, col = st.font.medium, C.text2
  if heading(c, t) then
    font, col = st.font.cond_b, C.label
  elseif c.kind:find("^APP_TEXTVALUE") then
    font, col = st.mono_font(t), C.text
  end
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
      if i * lh > h + lh * 0.3 then break end
      gfx.text(font, size, x, y + (i - 1) * lh, l, col, align, w)
    end
    return
  end
  -- a short box: the text keeps its room (the game's boxes grow around their text)
  local ww = math.max(w, math.min(tw, size * 30))
  local ax = x
  if align == "center" and ww > w then ax = x - (ww - w) / 2 elseif align == "right" and ww > w then ax = x - (ww - w) end
  draw_text_fit(font, size, ax, vcenter(font, size, y, h), ww, t, col, align)
end

function generic.draw_images(c, a)
  if not c.images then return end
  for _, im in ipairs(c.images) do
    if im.file then
      -- the picture keeps its proportions (the layout may be wider than the page's)
      local kx = a.kx or a.k
      local w, h = im.w * a.k, im.h * a.k
      local cx = a.x + (im.x + im.w / 2) * kx
      gfx.game_image(im.name, cx - w / 2, a.y + im.y * a.k, w, h)
    end
  end
end

-- The navbar: the open branch's tabs as a column of metal keys (the branches' own buttons are the page's widgets).
local function draw_navbar(c, a)
  local C = st.color
  tab_regions = {}
  if not c.tabs or c.open == 0 then return end
  local x, y = a.x + c.x * (a.kx or a.k), a.y + c.y * a.k
  local size = math.max(11, math.floor(14 * a.k + 0.5))
  local _, lh = gfx.measure(st.font.cond_b, size, "Ag")
  local row = lh + 10
  local n = 0
  local w = math.max(c.w * a.k, size * 9)
  local pname = ui.page().name
  for _, t in ipairs(c.tabs) do
    if t.branch == c.open then
      local ty = y + n * row
      local cur = pname == t.page
      st.metal(x, ty, w, row - 2, false, cur, 2)
      draw_text_fit(st.font.cond_b, size, x + 12, ty + 5, w - 16, lang.upper(t.label), cur and C.text or C.text3)
      tab_regions[#tab_regions + 1] = { x = x, y = ty, w = w, h = row - 2, branch = t.branch, index = t.index }
      n = n + 1
    end
  end
end

-- The rows of the lists, the spinners' and sliders' boxes drawn this frame (for the input).
local lists = {}
local spinners = {}
local sliders = {}
generic.lists, generic.spinners, generic.sliders = lists, spinners, sliders

-- ---- buttons the game puts over or around other widgets ----

-- A button that does nothing and says nothing: a GENERIC one without a caption, targets, codes or a way back.
local function idle(c)
  return c.type == "button" and not c.branch and (c.kind or ""):find("^GENERIC") ~= nil and trim(label_of(c)) == ""
    and #(c.targets or {}) == 0 and #(c.codes or {}) == 0 and not c.back
end

-- The buttons over the page's spinners (units of the page), as in the game's art: over a spinner's left part (the
-- arrow to its page) its caption goes after them (lead), over its right end (the profile's Create and Delete, and the
-- idle frame around them) its box ends before them (trail).
local function overlaps(page)
  local inner = {}
  for _, c in ipairs(page.controls) do
    if c.type == "spinner" then
      local lead, trail = nil, nil
      for _, b in ipairs(page.controls) do
        if b.type == "button" and not b.branch and b.y < c.y + c.h and b.y + b.h > c.y then
          if not idle(b) and b.x >= c.x - 4 and b.x + b.w <= c.x + c.w / 2 then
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
local cur_inner = nil -- the page's, while draw_page draws it

-- Draws one widget at a rectangle of the screen (the theme's own layouts call it too).
function generic.draw_widget(c, x, y, w, h, size, a, page, under)
  local t = c.type
  if t == "picture" then
    generic.draw_images(c, a)
  elseif t == "showroom" then
    car.view(x, y, w, h)
  elseif t == "view" then
    gfx.rect(x, y, w, h, "#000000")
    gfx.view(x, y, w, h)
  elseif t == "video" then
    -- the game's video banners: the theme keeps its own background there
  elseif t == "navbar" then
    if not under then draw_navbar(c, a) end
  elseif (t == "button" or t == "toggle") and (c.w < 10 or c.h < 10) then
    -- a widget the game keeps a few pixels wide (an invisible key): its region only
  elseif (t == "button") and trim(label_of(c)) == "" and (c.w > 140 or c.h > 40) then
    -- a large click area without a caption (the monitor's view opens the chat): drawn by what lies under it
  elseif (t == "button") and trim(label_of(c)) == "" and c.targets and #c.targets > 0 and w < 80 * a.k then
    -- a small key without a caption that opens a page (the settings' presets lead to their pages): a chevron key
    local C = st.color
    local hot = hover == c.id or focus == c.id
    gfx.gradient(x, y, w, h, hot and "#4D525A" or C.metal3_top, C.metal3_bot, true)
    st.frame(x, y, w, h, focus == c.id and C.accent or hot and C.edge2 or C.edge)
    local s = math.min(h * 0.5, w * 0.4)
    gfx.poly({ x + w / 2 - s * 0.35, y + h / 2 - s / 2, x + w / 2 + s * 0.4, y + h / 2, x + w / 2 - s * 0.35, y + h / 2 + s / 2 }, C.label)
  elseif t == "button" or t == "toggle" then
    if c.branch then
      generic.draw_button(c, x, y, math.max(w, size * 7), math.max(h, size + 8), size, c.branch == (page.open_branch or -1))
    else
      generic.draw_button(c, x, y, w, h, size, false)
    end
  elseif t == "list" then
    lists[c.id] = generic.draw_list(c, x, y, w, h, a, size)
  elseif t == "spinner" then
    local o = cur_inner and cur_inner[c.id]
    if o then
      local kx = a.kx or a.k
      o = { lead = o.lead and a.x + (o.lead + 6) * kx, trail = o.trail and a.x + (o.trail - 6) * kx }
    end
    spinners[c.id] = generic.draw_spinner(c, x, y, w, h, size, o)
  elseif t == "slider" then
    sliders[c.id] = generic.draw_slider(c, x, y, w, h, size)
  elseif t == "check" then
    generic.draw_check(c, x, y, w, h, size)
  elseif t == "textbox" then
    generic.draw_textbox(c, x, y, w, h, size)
  elseif t == "timeline" then
    local C = st.color
    gfx.rect(x, y + h / 2 - 3, w, 6, C.data)
    st.frame(x, y + h / 2 - 3, w, 6, C.line)
    generic.draw_images(c, a)
  else
    generic.draw_images(c, a)
    generic.draw_text(c, x, y, w, h, size)
  end
  if not under and interactive(c) and c.state ~= "disabled" then
    -- a spinner takes the press on its box (its keys at its ends), a slider on its rail: not on their captions,
    -- where the game often puts a key of its own (the settings' presets lead to their pages from there)
    local rx, ry, rw, rh = x, y, w, h
    if t == "spinner" and spinners[c.id] then
      local s = spinners[c.id]
      rx, rw = s.bx, s.bw
    elseif t == "slider" and sliders[c.id] then
      local s = sliders[c.id]
      rx, rw = s.tx - 4, x + w - s.tx + 4
    end
    ui.region(c.id, rx, ry, rw, rh)
    -- a layout of the theme's own takes the widget into its keys (the pad's focus goes through all of them)
    if generic.on_region then generic.on_region(c, rx, ry, rw, rh) end
  end
end

-- One page in the area a (its widgets, in the page's order); under: drawn dimmed, no input.
function generic.draw_page(page, a, under, skip)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then page.open_branch = c.open end
  end
  cur_inner = overlaps(page)
  for _, c in ipairs(page.controls) do
    if not (skip and skip[c.id]) then
      local x, y, w, h = map(a, c)
      generic.draw_widget(c, x, y, w, h, fsize(a, c.h), a, page, under)
    end
  end
  cur_inner = nil
  if under then gfx.rect(0, 0, scr.w, scr.h, "#000000A8") end
end

-- ---- input ----

function generic.act(c, fx, fy, ev)
  local t = c.type
  if t == "button" or t == "toggle" or t == "check" or t == "textbox" then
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
generic.control_by_id = control_by_id

-- The spinner's halves are its keys: where its box is.
local function spinner_fx(c, ev, fx)
  local s = spinners[c.id]
  if s and ev then return (ev.x - s.bx) / math.max(1, s.bw) end
  return fx
end

-- A region of the theme's own (a tab, a footer key...) the generic input presses: act() when pressed.
function generic.extra(x, y, w, h, act, key)
  extra[#extra + 1] = { x = x, y = y, w = w, h = h, act = act, key = key }
  return #extra
end

function generic.begin_frame()
  extra = {}
  tab_regions = {}
end

function generic.extra_at(x, y)
  for i = #extra, 1, -1 do
    local r = extra[i]
    if x >= r.x and x < r.x + r.w and y >= r.y and y < r.y + r.h then return r, i end
  end
end

-- The d-pad moves the focus to the nearest widget that way (in the page's places).
local function move_focus(page, dx, dy)
  local cur = focus and control_by_id(page, focus)
  local best, bestd = nil, 1e9
  local cx, cy = 400, 300
  if cur then cx, cy = cur.x + cur.w / 2, cur.y + cur.h / 2 end
  for _, c in ipairs(page.controls) do
    if interactive(c) and c.state ~= "disabled" and c.id ~= focus and not c.hidden then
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
    if type(id) ~= "number" then id = nil end -- a button of the theme's own ("go") is the theme's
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
    if type(id) ~= "number" then id = nil end
    if not id then
      local r = generic.extra_at(ev.x, ev.y)
      if r then r.act() return true end
      return false
    end
    local c = control_by_id(page, id)
    if not c then return false end
    focus = id
    if c.type == "spinner" then fx = spinner_fx(c, ev, fx) end
    generic.act(c, fx, fy, ev)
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
    local c = type(id) == "number" and control_by_id(page, id) or nil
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
        generic.act(c, 0.5, 0.5, nil)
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
