-- Retro 98's generic layout: any page of the game in the theme's style, every widget with its function
-- (docs/MODDING_THEMES.md, "A generic layout"). Started from Pit Wall's: the page's 800 x 600 places (its widgets'
-- rectangles in ui.page()) are kept, mapped into the theme's glass panel without being stretched; the game's art is left
-- out and each widget is drawn as the theme's own (a silver pill, a list on white, a spinner with two round arrows, an
-- aqua slider, a LED check box...). The pages Retro 98 lays out itself (pages/*.lua) draw the page's widgets with the
-- same pieces, wherever they put them (generic.widget), and share this input.
local generic = {}

local st, C, F     -- the style, its colours and fonts
local scr          -- the screen (sys.screen())
local focus = nil  -- the widget the pad's cross presses (its id), moved by the d-pad
local hover = nil
local held = nil   -- {id, type} the left button holds (a slider follows it)
local tab_regions = {}
local lists, spinners, sliders = {}, {}, {}
local pressed_at = {} -- id -> sys.time() of its last press (a pill pressed in)

function generic.init(style)
  st = style
  C, F = style.color, style.font
end

function generic.resize(screen)
  scr = screen
end

-- ---- helpers ----

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end
generic.trim = trim

-- The text of a widget as its page writes it: its tab's label, its value or its captured texts, else its caption.
local function label_of(c)
  -- the navbar's branches: the game draws them as pictures of English words, its dictionary has none: the theme's own
  if c.type == "button" and c.branch then
    local own = lang.t("branch." .. c.branch, "")
    if own ~= "" then return own end
  end
  local t = c.label
  if not t or t == "" then t = c.text end
  if not t or t == "" then t = c.caption end
  t = trim(t)
  if t == "" and c.type == "button" then
    -- a button the game draws as a picture: the navbar's branches, the return arrow
    if c.branch then return lang.t("branch." .. c.branch, ({ "Customise", "Race", "Connect" })[c.branch] or "") end
    local im = c.images and c.images[1] and c.images[1].name or ""
    if im:find("^b_return") then return lang.t("back", "Back") end
    if im:find("^b_adv") then return lang.t("more", "More") end
    if im:find("^b_vote") then return lang.t("vote", "Vote") end
    if im:find("^b_exit") then return lang.t("exit", "Exit") end
  end
  return t
end

-- The pictures of the game's buttons that are symbols (the replay's transport, refresh, stop, add): drawn as such.
local ICONS = {
  b_begining = "start", b_bback = "rewind", b_back = "backward", b_slowback = "slowback", b_pause = "pause",
  b_forward = "slowfwd", b_fforward = "ffwd", b_play = "play", b_end = "end", b_stop = "stop", b_add = "add", b_ref = "refresh",
}
local function icon_of(c)
  if c.type ~= "button" then return nil end
  local t = trim(c.label or c.text or c.caption or "")
  if t ~= "" then return nil end
  local im = c.images and c.images[1] and c.images[1].name or ""
  local stem = im:match("^(b_%a+)%d") or ""
  return ICONS[stem]
end
generic.icon_of = icon_of

-- A symbol drawn in a box of size h, centred on cx, cy.
local function draw_icon(icon, cx, cy, h, col)
  local a = h * 0.32
  local function tri(x, dir)
    if dir > 0 then gfx.poly({ x - a * 0.5, cy - a * 0.6, x + a * 0.5, cy, x - a * 0.5, cy + a * 0.6 }, col)
    else gfx.poly({ x + a * 0.5, cy - a * 0.6, x + a * 0.5, cy + a * 0.6, x - a * 0.5, cy }, col) end
  end
  local function bar(x) gfx.rect(x - a * 0.12, cy - a * 0.6, a * 0.24, a * 1.2, col) end
  if icon == "play" then tri(cx, 1)
  elseif icon == "backward" then tri(cx, -1)
  elseif icon == "ffwd" then tri(cx - a * 0.45, 1) tri(cx + a * 0.45, 1)
  elseif icon == "rewind" then tri(cx - a * 0.45, -1) tri(cx + a * 0.45, -1)
  elseif icon == "start" then bar(cx - a * 0.9) tri(cx - a * 0.25, -1) tri(cx + a * 0.6, -1)
  elseif icon == "end" then tri(cx - a * 0.6, 1) tri(cx + a * 0.25, 1) bar(cx + a * 0.9)
  elseif icon == "slowfwd" then bar(cx - a * 0.45) tri(cx + a * 0.25, 1)
  elseif icon == "slowback" then tri(cx - a * 0.25, -1) bar(cx + a * 0.45)
  elseif icon == "pause" then bar(cx - a * 0.3) bar(cx + a * 0.3)
  elseif icon == "stop" then gfx.rect(cx - a * 0.55, cy - a * 0.55, a * 1.1, a * 1.1, col)
  elseif icon == "add" then
    gfx.rect(cx - a * 0.6, cy - a * 0.12, a * 1.2, a * 0.24, col)
    gfx.rect(cx - a * 0.12, cy - a * 0.6, a * 0.24, a * 1.2, col)
  elseif icon == "refresh" then
    st.ring(cx, cy, a * 0.6, col, math.max(1.5, a * 0.18))
    gfx.poly({ cx + a * 0.35, cy - a * 0.95, cx + a * 0.95, cy - a * 0.55, cx + a * 0.3, cy - a * 0.25 }, col)
  end
end
generic.label_of = label_of

local function interactive(c)
  local t = c.type
  return t == "button" or t == "toggle" or t == "check" or t == "list" or t == "spinner" or t == "slider" or t == "textbox" or t == "timeline"
end
generic.interactive = interactive

function generic.control_by_id(page, id)
  for _, c in ipairs(page.controls) do
    if c.id == id then return c end
  end
end

-- The buttons that start the driving (the one blue button of a page): load the circuit, drive, join, start, resume.
local PRIMARY = {
  APP_BUTTON_CIRCUITSELECT = true, APP_BUTTON_DRIVE = true, APP_BUTTON_MP_JOIN = true, APP_BUTTON_LOADGAME = true,
  APP_BUTTON_CREATESEASON = true, APP_BUTTON_RESUMESEASON = true, APP_BUTTON_STARTRACE = true,
}
function generic.is_primary(c)
  if PRIMARY[c.kind] then return true end
  local k = c.kind or ""
  return k:find("CIRCUITSELECT", 1, true) ~= nil or k:find("_DRIVE", 1, true) ~= nil
end

-- ---- the content area: the page's 800 x 600 mapped without stretching ----

-- The area the page's widgets live in (inside the theme's panel), and its scale k (pixels per unit).
function generic.area(x, y, w, h)
  local k = math.min(w / 800, h / 600)
  return { x = math.floor(x + (w - 800 * k) / 2), y = math.floor(y + (h - 600 * k) / 2), k = k, w = 800 * k, h = 600 * k }
end

local function map(a, c)
  return a.x + c.x * a.k, a.y + c.y * a.k, math.max(c.w, 1) * a.k, math.max(c.h, 1) * a.k
end
generic.map = map

-- The extent of a page's own widgets (not its layer's, not its pictures): its dialog's box.
function generic.extent(page)
  local x0, y0, x1, y1 = 800, 600, 0, 0
  for _, c in ipairs(page.controls) do
    if not c.layer and c.type ~= "picture" and c.type ~= "video" and c.state ~= "hidden" then
      x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
      x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
    end
  end
  if x1 <= x0 then return 200, 200, 400, 200 end
  return x0, y0, x1 - x0, y1 - y0
end

-- The font size for a widget of h units: its line in the page, never under 11 px.
local function fsize(a, h)
  local v = math.min(h * a.k * 0.6, 15 * a.k)
  return math.max(11, math.floor(v + 0.5))
end
generic.fsize = fsize

-- ---- drawing a widget ----

local function hot_of(c)
  return hover == c.id or focus == c.id
end

local function text_fit(font, size, x, y, w, text, color, align)
  gfx.text(font, size, x, y, st.fit(font, size, text, w), color, align or "left", w)
end

-- A button as a pill: silver, blue when it is the page's way to the track or the tab of the page shown.
local function draw_button(c, x, y, w, h, size, opts)
  local dis = c.state == "disabled"
  -- a pill keeps a pill's height: a tall zone of the game's picture gets one in its middle
  local ph = math.max(size * 2.3, 20)
  if h > ph * 1.15 and not (opts and opts.keep) then
    y = y + (h - ph) / 2
    h = ph
  end
  local kind = dis and "disabled" or (opts and opts.kind) or (generic.is_primary(c) and "primary") or "chrome"
  local pressed = pressed_at[c.id] and sys.time() - pressed_at[c.id] < 0.15
  local r = math.min(h / 2, math.max(6, h * 0.5))
  local text = label_of(c)
  local icon = icon_of(c)
  if icon then
    st.pill(x, y, w, h, kind, not dis and ((opts and opts.hot) or hot_of(c)), math.min(h / 2, w / 2))
    draw_icon(icon, x + w / 2, y + h / 2, math.min(h, w) * 1.4, dis and C.dim or C.blue)
    return
  end
  if text == "" and c.type == "button" then
    -- a button the game leaves invisible (a zone of its picture): only its outline under the pointer
    if (opts and opts.hot) or hot_of(c) then st.rline(x, y, w, h, math.min(8, h / 3), st.fade(C.blue_hi, 0.7), 2) end
    return
  end
  st.pill(x, y + (pressed and 1 or 0), w, h, kind, not dis and ((opts and opts.hot) or hot_of(c)), r)
  local font = kind == "primary" and F.bold_i or F.semi
  local fs = size
  if kind == "primary" then fs = math.max(size, math.floor(h * 0.42)) end
  fs = st.fit_size(font, fs, text, w - h * 0.6)
  local tx = x + h * 0.3
  local tw = w - h * 0.6
  if c.type == "toggle" then
    -- a toggle: its LED on the left
    local lr = math.max(3, h * 0.16)
    st.led(x + h * 0.45, y + h / 2, lr, c.on)
    tx = x + h * 0.45 + lr + 6
    tw = x + w - h * 0.3 - tx
  end
  st.vtext(font, fs, tx, y + (pressed and 1 or 0), h, st.fit(font, fs, text, tw), st.pill_text(kind), "center", tw)
end

-- A list: white rows on the frosted field, the chosen row a blue pill; a slim silver bar when it scrolls.
local function draw_list(c, x, y, w, h, size, opts)
  st.rrect(x, y, w, h, math.min(8, h / 4), "#FFFFFFE6")
  st.rline(x, y, w, h, math.min(8, h / 4), (focus == c.id) and C.blue or C.edge, 1)
  local rows = ui.rows(c.id)
  local font = F.body
  local lh = st.lh(font, size)
  local rh = math.floor(lh + math.max(4, size * 0.45))
  local n = math.max(1, math.floor((h - 6) / rh))
  -- its place in these rows: the wheel and the bar move it, a new selection comes into view (ui.first)
  local first = ui.first(c.id, n)
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  local sb = #rows > n and 10 or 0
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = y + 3 + (i - first) * rh
    local sel = r.selected
    if sel then
      st.pill(x + 3, ry, w - 6 - sb, rh, "selected", false, math.min(rh / 2, 10))
    elseif i % 2 == 0 then
      gfx.rect(x + 2, ry, w - 4 - sb, rh, "#EEF4FA")
    end
    local ind = 10 + (r.depth or 0) * 14
    if r.kind == "folder" then
      local ac = sel and C.white or C.blue
      if r.open then st.varrow(x + ind + 4, ry + rh / 2, 9, 1, ac) else st.arrow(x + ind + 4, ry + rh / 2, 9, 1, ac) end
      ind = ind + 16
    end
    local col = sel and C.white or (r.kind == "text" and C.label) or C.ink
    if r.color and r.color ~= "" and not sel then col = r.color end
    local fnt = sel and F.semi_i or (r.kind == "folder" and F.semi) or font
    local cols = r.cols or { r.text }
    local ty = ry + (rh - lh) / 2
    if #cols > 1 then
      local cw = (w - ind - 10 - sb) / #cols
      for k, t in ipairs(cols) do
        text_fit(k == 1 and fnt or F.body, size, x + ind + (k - 1) * cw, ty, cw - 6, t, col)
      end
    else
      text_fit(fnt, size, x + ind, ty, w - ind - 10 - sb, r.text, col)
    end
    if r.owned and not sel then st.led(x + w - sb - 10, ry + rh / 2, math.max(2, rh * 0.14), true) end
  end
  gfx.unclip()
  -- the scroll bar: where the rows shown are among all of them (a press or a drag on it scrolls the list there)
  local bar = nil
  if #rows > n then
    local bh = math.max(16, (h - 8) * n / #rows)
    local by = y + 4 + (h - 8 - bh) * (first - 1) / math.max(1, #rows - n)
    st.rrect(x + w - 8, y + 4, 4, h - 8, 2, C.well)
    st.rrect(x + w - 9, by, 6, bh, 3, (held and held.id == c.id) and C.blue or C.sep)
    bar = { x = x + w - 12, y = y + 4, h = h - 8, bh = bh }
  end
  lists[c.id] = { first = first, rh = rh, n = n, y = y + 3, rows = #rows, bar = bar }
end

-- The list's bar pressed or dragged at the pointer's height: the rows shown from there.
local function bar_to(id, l, py)
  local b = l.bar
  local f = (py - b.y - b.bh / 2) / math.max(1, b.h - b.bh)
  local want = 1 + math.floor(math.max(0, math.min(1, f)) * (l.rows - l.n) + 0.5)
  local cur = ui.first(id, l.n)
  if want ~= cur then ui.scroll(id, want - cur) end
end

-- A spinner: its caption, then its value between two round silver arrows. lead: the caption starts after it (a button
-- the game puts over the caption's left, its "More"). trail: the box ends there (before the buttons the game puts over
-- its right end, the profile's Create and Delete), moved left as far as the caption lets it.
local function draw_spinner(c, x, y, w, h, size, lead, trail)
  local cap = c.caption or ""
  local value = c.value or ""
  if value == "" then value = "–" end
  local cx = x + (lead or 0)
  local right = trail or x + w
  local bw = math.min(right - x, math.max(h * 5, w * 0.55))
  local bx = right - bw
  if cap ~= "" and trail then
    local ce = cx + gfx.measure(F.body, size, cap) + 10
    if bx < ce then bx = math.min(ce, right - h * 4) bw = right - bx end
  end
  if cap ~= "" and bx > cx then
    text_fit(F.body, size, cx, y + (h - st.lh(F.body, size)) / 2, bx - cx - 6, cap, C.ink2)
  else
    bx, bw = x, right - x
  end
  local hot = hot_of(c)
  st.rrect(bx, y, bw, h, h / 2, hot and C.blue or C.edge)
  st.vfill(bx + 1, y + 1, bw - 2, h - 2, h / 2 - 1, st.stops.field)
  local dis = c.state == "disabled" or c.locked
  local kr = math.max(4, h / 2 - 2)
  local ac = dis and C.dim or C.blue
  st.knob(bx + h / 2, y + h / 2, kr, dis and "disabled" or "chrome", false)
  st.arrow(bx + h / 2, y + h / 2, kr * 0.9, -1, ac)
  st.knob(bx + bw - h / 2, y + h / 2, kr, dis and "disabled" or "chrome", false)
  st.arrow(bx + bw - h / 2, y + h / 2, kr * 0.9, 1, ac)
  local font = F.semi_i
  local fs = st.fit_size(font, size, value, bw - h * 2 - 4)
  st.vtext(font, fs, bx + h, y, h, st.fit(font, fs, value, bw - h * 2), dis and C.dim or C.ink, "center", bw - h * 2)
  spinners[c.id] = { bx = bx, bw = bw }
end

-- A slider: its caption, the aqua bar to its value, a round silver knob, the value's text.
local function draw_slider(c, x, y, w, h, size)
  local cap = c.caption or ""
  local tx, tw = x, w
  local vw = math.min(w * 0.22, size * 4)
  if cap ~= "" then
    local lw = math.min(w * 0.46, gfx.measure(F.body, size, cap) + 10)
    text_fit(F.body, size, x, y + (h - st.lh(F.body, size)) / 2, lw - 8, cap, C.ink2)
    tx, tw = x + lw, w - lw
  end
  tw = tw - vw
  local bh = math.max(6, math.min(10, h * 0.35))
  local share = c.share or 0
  local kr = math.max(5, math.min(h / 2 - 1, 11))
  st.bar(tx + kr, y + (h - bh) / 2, tw - 2 * kr, bh, share, C.blue)
  st.knob(tx + kr + (tw - 2 * kr) * share, y + h / 2, kr, "chrome", hot_of(c))
  text_fit(F.semi_i, size, tx + tw + 4, y + (h - st.lh(F.semi_i, size)) / 2, vw - 4, c.value or "", C.ink, "right")
  sliders[c.id] = { tx = tx + kr, tw = tw - 2 * kr }
end

-- A check box: a LED in its socket, its caption after it.
local function draw_check(c, x, y, w, h, size)
  local r = math.max(5, math.min(h, size + 6) / 2 - 1)
  local cx, cy = x + r + 1, y + h / 2
  if hot_of(c) then st.disc(cx, cy, r + 3, st.fade(C.blue_hi, 0.4)) end
  st.disc(cx, cy, r + 1, C.chrome_edge)
  st.led(cx, cy, r, c.on, c.locked and C.dim or C.blue)
  local cap = c.caption or ""
  if cap ~= "" then
    text_fit(F.body, size, x + 2 * r + 8, y + (h - st.lh(F.body, size)) / 2, math.max(w - 2 * r - 8, size * 8), cap, C.ink2)
  end
end

-- A text box: a white field, a blue ring while it types.
local function draw_textbox(c, x, y, w, h, size)
  local typing = c.typing
  st.rrect(x, y, w, h, math.min(6, h / 3), (typing or hot_of(c)) and C.blue or C.chrome_edge)
  st.vfill(x + 1, y + 1, w - 2, h - 2, math.min(5, h / 3), st.stops.field)
  if typing then st.rline(x - 2, y - 2, w + 4, h + 4, math.min(8, h / 3 + 2), st.fade(C.blue_hi, 0.6), 2) end
  local t = c.value or ""
  if typing and math.floor(sys.time() * 2) % 2 == 0 then t = t .. "|" end
  gfx.clip(x + 3, y, w - 6, h)
  local tw = gfx.measure(F.body, size, t)
  local tx = x + 8
  if tw > w - 16 then tx = x + w - 8 - tw end
  st.vtext(F.body, size, tx, y, h, t, C.ink)
  gfx.unclip()
end

-- A text of the page: its lines cut at spaces when its box is tall, else one line that keeps its room.
local function draw_text(c, x, y, w, h, size, opts)
  local t = label_of(c)
  if t == "" then return end
  if (c.kind or ""):find("GAMEMESSAGE", 1, true) then return end -- the message is the footer's
  local col = (opts and opts.color) or C.ink2
  local align = "left"
  if c.kind:find("ALIGN_CENTER", 1, true) then align = "center" elseif c.kind:find("ALIGN_RIGHT", 1, true) then align = "right" end
  local font = (opts and opts.font) or F.body
  local tw = gfx.measure(font, size, t)
  local lh = st.lh(font, size)
  if (tw > w and h >= lh * 1.9) or t:find("\n", 1, true) then
    local lines = {}
    for para in (t .. "\n"):gmatch("(.-)\n") do
      local line = ""
      for word in para:gmatch("%S+") do
        local try = line == "" and word or (line .. " " .. word)
        if gfx.measure(font, size, try) > w and line ~= "" then
          lines[#lines + 1] = line
          line = word
        else
          line = try
        end
      end
      lines[#lines + 1] = line
    end
    for i, l in ipairs(lines) do
      if i * lh > h + lh * 0.5 then break end
      gfx.text(font, size, x, y + (i - 1) * lh, st.fit(font, size, l, w), col, align, w)
    end
    return
  end
  -- a short box: the text keeps its room (the game's boxes grow around their text)
  local ww = math.max(w, math.min(tw, size * 30))
  text_fit(font, size, x, y + (h - lh) / 2, ww, t, col, align)
end

local function draw_images(c, a)
  if not c.images then return end
  for _, im in ipairs(c.images) do
    if im.file then
      gfx.game_image(im.name, a.x + im.x * a.k, a.y + im.y * a.k, im.w * a.k, im.h * a.k)
    end
  end
end

-- A 3D view of the session: framed in white, as the design's live picture.
function generic.view(x, y, w, h)
  st.shadow(x, y, w, h, 8, 10, 0.25)
  st.rrect(x - 3, y - 3, w + 6, h + 6, 10, C.white)
  gfx.rect(x, y, w, h, "#2E353D")
  gfx.view(x, y, w, h)
end

-- The navbar: the open branch's tabs as a column of pills (the branches' own buttons are the page's widgets).
local function draw_navbar(c, a, page)
  tab_regions = {}
  if not c.tabs or c.open == 0 then return end
  local x, y = a.x + c.x * a.k, a.y + c.y * a.k
  local size = math.max(11, math.floor(14 * a.k + 0.5))
  local row = math.floor(st.lh(F.semi, size) + 12)
  local n = 0
  local w = math.max(c.w * a.k, size * 10)
  for _, t in ipairs(c.tabs) do
    if t.branch == c.open then
      local ty = y + n * (row + 4)
      local cur = page.name == t.page
      st.pill(x, ty, w, row, cur and "selected" or "chrome", false)
      st.vtext(F.semi, size, x + row * 0.4, ty, row, st.fit(F.semi, size, t.label, w - row * 0.8), cur and C.white or C.ink)
      tab_regions[#tab_regions + 1] = { x = x, y = ty, w = w, h = row, branch = t.branch, index = t.index }
      n = n + 1
    end
  end
end

-- One widget of the page at a rectangle of the screen, in the theme's style, its region declared (so that a press
-- there reaches it). size: the text's size; opts: {kind = a pill's kind, font, color}.
function generic.widget(c, x, y, w, h, size, opts, a)
  local t = c.type
  if t == "picture" then
    if a then draw_images(c, a) end
  elseif t == "showroom" then
    car.view(x, y, w, h)
  elseif t == "view" then
    generic.view(x, y, w, h)
  elseif t == "video" then
    -- the game's video banners: the theme's sky stays there
  elseif t == "button" or t == "toggle" then
    draw_button(c, x, y, w, h, size, opts)
  elseif t == "list" then
    draw_list(c, x, y, w, h, (a and math.max(11, math.floor(math.min(size, 13 * a.k) + 0.5))) or size, opts)
  elseif t == "spinner" then
    draw_spinner(c, x, y, w, h, size, opts and opts.lead, opts and opts.trail)
    -- with buttons over its right end, its zone stops before them
    if opts and opts.trail then w = opts.trail - x end
  elseif t == "slider" then
    draw_slider(c, x, y, w, h, size)
  elseif t == "check" then
    draw_check(c, x, y, w, h, size)
  elseif t == "textbox" then
    draw_textbox(c, x, y, w, h, size)
  elseif t == "timeline" then
    st.bar(x, y + h / 2 - 4, w, 8, 0, C.blue)
    if a then draw_images(c, a) end
  else
    if a then draw_images(c, a) end
    draw_text(c, x, y, w, h, size, opts)
  end
  if interactive(c) and c.state ~= "disabled" then ui.region(c.id, x, y, w, h) end
end

-- One page in the area a (its widgets, in the page's order); under: drawn veiled, no input. skip: ids a layout drew
-- itself.
-- The tab of the page shown: the game draws it as a picture ("static_tab") with a text over it.
local function static_tab(c)
  local im = c.images and c.images[1]
  return c.type == "picture" and im and not im.file and (im.name or ""):find("^static_tab%d") ~= nil
end

local function inside(px_, py_, r)
  return px_ >= r.x and py_ >= r.y and px_ < r.x + r.w and py_ < r.y + r.h
end

function generic.draw_page(page, a, under, skip)
  local open = -1
  local cur_tabs, labelled = {}, {}
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then open = c.open end
    if static_tab(c) and not (skip and skip[c.id]) then cur_tabs[#cur_tabs + 1] = c end
    if (c.type == "button" or c.type == "toggle") and c.state ~= "hidden" and label_of(c) ~= "" and not (skip and skip[c.id]) then
      labelled[#labelled + 1] = c
    end
  end
  for _, c in ipairs(page.controls) do
    if not (skip and skip[c.id]) then
      local x, y, w, h = map(a, c)
      local size = fsize(a, c.h)
      local cx, cy = c.x + c.w / 2, c.y + c.h / 2
      if c.type == "text" then
        local covered, on_tab = false, false
        for _, b in ipairs(labelled) do
          if b.id ~= c.id and inside(cx, cy, b) then covered = true break end
        end
        for _, tb in ipairs(cur_tabs) do
          if inside(cx, cy, tb) then on_tab = true break end
        end
        if covered then
          -- a text the game writes over a button: the pill already says it
        elseif on_tab then
          draw_text(c, x, y, w, h, size, { color = C.white, font = F.semi_i })
        else
          generic.widget(c, x, y, w, h, size, nil, a)
        end
      elseif static_tab(c) then
        st.pill(x, y, w, h, "selected", false)
      elseif c.type == "spinner" then
        -- a labelled button over the left of its caption (the presets' "More"): the caption goes after it; buttons over
        -- its right end (the profile's Create and Delete, and the idle frame around them, as in the game's art): its box
        -- ends before them
        local lead, trail = 0, nil
        for _, b in ipairs(labelled) do
          if b.y < c.y + c.h and b.y + b.h > c.y and b.x >= c.x - 6 and b.x < c.x + c.w * 0.3 and b.x + b.w < c.x + c.w * 0.45 then
            lead = math.max(lead, (b.x + b.w - c.x + 6) * a.k)
          end
        end
        for _, b in ipairs(page.controls) do
          if b.type == "button" and not b.branch and not (skip and skip[b.id]) and b.y < c.y + c.h and b.y + b.h > c.y
            and b.x >= c.x + c.w / 2 and b.x < c.x + c.w then
            trail = math.min(trail or 1e9, b.x)
          end
        end
        local o = nil
        if lead > 0 or trail then o = { lead = lead > 0 and lead or nil, trail = trail and a.x + (trail - 6) * a.k } end
        generic.widget(c, x, y, w, h, size, o, a)
      elseif c.type == "navbar" then
        if not under then draw_navbar(c, a, page) end
      elseif c.type == "button" and c.branch then
        local bw, bh = math.max(w, size * 7), math.max(h, size + 10)
        generic.widget(c, x, y, bw, bh, size, { kind = c.branch == open and "selected" or "chrome" }, a)
      elseif c.type == "button" and c.targets and c.targets[1] == page.name and c.state ~= "disabled" then
        -- the tab of the page shown
        generic.widget(c, x, y, w, h, size, { kind = "selected" }, a)
      else
        generic.widget(c, x, y, w, h, size, nil, a)
      end
    end
  end
end

-- ---- input ----

local function act(c, fx, fy, ev)
  local t = c.type
  if t == "button" or t == "toggle" or t == "check" or t == "textbox" then
    pressed_at[c.id] = sys.time()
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
generic.act = act

-- The spinner's halves are its arrows: where its box is.
local function spinner_fx(c, ev, fx)
  local s = spinners[c.id]
  if s and ev then return (ev.x - s.bx) / math.max(1, s.bw) end
  return fx
end

-- The d-pad moves the focus to the nearest widget that way.
local function move_focus(page, dx, dy)
  local cur = focus and generic.control_by_id(page, focus)
  local best, bestd = nil, 1e9
  local cx, cy = 400, 300
  if cur then cx, cy = cur.x + cur.w / 2, cur.y + cur.h / 2 end
  for _, c in ipairs(page.controls) do
    if interactive(c) and c.state ~= "disabled" and c.id ~= focus then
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

function generic.focus()
  return focus
end

function generic.input(ev, page)
  if ev.type == "move" then
    local id = ui.at(ev.x, ev.y)
    if type(id) ~= "number" then id = nil end -- a region of the theme's own ("go")
    if id ~= hover and id then ui.sound(id, false) end
    hover = id
    if held and held.type == "slider" then
      local c = generic.control_by_id(page, held.id)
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
    local c = generic.control_by_id(page, id)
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
    local c = type(id) == "number" and generic.control_by_id(page, id) or nil
    if c and c.type == "list" then ui.scroll(c.id, -ev.dir) return true end
    if c and (c.type == "spinner" or c.type == "slider") then ui.adjust(c.id, ev.dir) return true end
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local b = ev.button or ev.key
    local c = focus and generic.control_by_id(page, focus)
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
  tab_regions = {}
end

return generic
