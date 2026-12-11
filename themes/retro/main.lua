-- Retro 98, a menu theme of Open-rFactor (docs/MODDING_THEMES.md; this theme's section: "Retro 98").
-- A late-nineties racing game: a clear sky, frosted glass, silver pills, big italic titles. The menus, the monitor and
-- the loading screen: the pages Retro 98 lays out itself (pages/*.lua) and every other page of the game in its generic
-- layout (generic.lua), in a frame of its own (a title, a picture tile, a glass panel), at any size of the screen.
local style = require("style")
local generic = require("generic")
local decor = require("decor")
local families = require("families")

local C, F = style.color, style.font
local scr = sys.screen()
local s = scr.s
local layouts = {}       -- page name -> its own layout: {draw = function(page, frame, under), input = function(ev, page)}
local layout_input = nil -- the input of the layout drawn this frame
local own = {}           -- the theme's own buttons this frame: {x, y, w, h, act}
local own_hot = nil

style.light = scr.platform == "vita"
generic.init(style)
generic.resize(scr)
decor.init(style)

local function px(v)
  return style.px(s, v)
end

local function L(v)
  return style.len(s, v)
end

-- The tools the pages' own layouts share (pages/*.lua get them at their init).
local kit = { style = style, generic = generic, decor = decor, families = families }

-- A button of the theme's own (not a widget of the page): drawn by the caller, pressed through kit.hit.
function kit.button(x, y, w, h, act, id, tag)
  own[#own + 1] = { x = x, y = y, w = w, h = h, act = act, tag = tag }
  if id then ui.region(id, x, y, w, h) end
  return #own
end

-- Under the pointer, or (for the next button made, when the layout moves a focus with the pad) the pad's focus.
function kit.hot(x, y, w, h)
  local m = own_hot
  if kit.pad_focus and kit.pad_focus == #own + 1 then return true end
  return m and m.x >= x and m.y >= y and m.x < x + w and m.y < y + h
end

-- A widget of the page drawn by a layout as a button of its own: its region declared, its press the generic one.
function kit.widget_button(c, x, y, w, h, size, opts)
  local hot = kit.hot(x, y, w, h)
  if hot and c.state ~= "disabled" then opts = opts or {} opts.hot = true end
  generic.widget(c, x, y, w, h, size or px(16), opts)
  if c.state ~= "disabled" then kit.button(x, y, w, h, function() generic.act(c, 0.5, 0.5, nil) end, nil, c.kind) end
end

-- A pill of the theme's own with its label: kind "chrome", "primary", "selected", "disabled".
function kit.pill(x, y, w, h, label, kind, act, size)
  local hot = act and kit.hot(x, y, w, h)
  style.pill(x, y, w, h, kind or "chrome", hot)
  local font = kind == "primary" and F.bold_i or F.semi
  local fs = size or (kind == "primary" and px(20) or px(16))
  fs = style.fit_size(font, fs, label, w - h * 0.7)
  style.vtext(font, fs, x + h * 0.35, y, h, style.fit(font, fs, label, w - h * 0.7), style.pill_text(kind or "chrome"), "center", w - h * 0.7)
  if act and kind ~= "disabled" then kit.button(x, y, w, h, act, nil, label) end
end

-- The width a pill needs for its label.
function kit.pill_w(label, h, kind, size)
  local font = kind == "primary" and F.bold_i or F.semi
  local fs = size or (kind == "primary" and px(20) or px(16))
  return gfx.measure(font, fs, label) + h * 1.1
end

-- The launch in two steps, as a player does it: the mode's code opens its circuit page, then LOAD CIRCUIT is pressed
-- there (the same widget the game's page has). Run from the frame, whatever page is shown.
local pending = nil
kit.MODE_CODE = {
  testday = "Check, then goto practice",
  weekend = "Check, then goto grandprix",
  championship = "Check, then goto championship",
}
function kit.mode_code(mode)
  return kit.MODE_CODE[mode or game.mode()] or kit.MODE_CODE.weekend
end
function kit.launch(mode)
  pending = { stage = 1, frames = 0, code = kit.mode_code(mode) }
end
local function run_pending()
  if not pending then return end
  pending.frames = pending.frames + 1
  if pending.stage == 1 then
    ui.code(pending.code)
    pending.stage = 2
  else
    local b = ui.control("APP_BUTTON_CIRCUITSELECT")
    if b and b.state == "shown" then
      ui.press(b.id)
      pending = nil
    elseif pending.frames > 30 then
      pending = nil
    end
  end
end

-- Where the screen is (the pages' layouts read it).
function kit.screen()
  return scr
end

function kit.px(v) return px(v) end
function kit.len(v) return L(v) end

-- A page's title: the caption of the button that opens it (the game's own words, translated), else the theme's.
local titles = {}

-- The page's heading: its first text in the game's header font near its top (AUDIO DÉTAILLÉ, RÉSULTATS DE LA COURSE),
-- else the text over the picture of its tab. Returns the text and the widget's id (the frame shows it, not the panel).
function kit.heading(page)
  local best
  for _, c in ipairs(page.controls) do
    if c.type == "text" and not c.layer and (c.font or ""):find("header", 1, true) and (c.kind or ""):find("^GENERIC_TEXT") then
      local t = generic.trim(generic.label_of(c))
      if t ~= "" and (not best or c.y < best.y) then best = c end
    end
  end
  if best then return generic.trim(generic.label_of(best)), best.id end
end

function kit.title_of(page)
  if titles[page.name] then return titles[page.name] end
  local h = kit.heading(page)
  if h then return h end
  for _, c in ipairs(page.controls) do
    if c.targets and c.targets[1] == page.name and (c.caption or "") ~= "" and c.type == "button" then
      return generic.trim(c.caption)
    end
  end
  local t = lang.t("page." .. page.name, "")
  if t ~= "" then return t end
  return families.label(families.of(page))
end

function kit.set_title(name, title)
  if name and title and title ~= "" then titles[name] = generic.trim(title) end
end

-- The way back from a page: its EscTarget, else the page before.
function kit.back(page)
  if page.escape and page.escape ~= "" then ui.enter(true) else ui.back() end
end

-- The profile's pill (the design's): the driver, the credits, the series.
function kit.profile_pill(right, y, h)
  local prof = game.profile()
  if not prof or (prof.name or "") == "" then return 0 end
  local series = game.series()
  local parts = { { F.semi, prof.name, C.ink } }
  if prof.money_text and prof.money_text ~= "" then parts[#parts + 1] = { F.bold_i, prof.money_text .. " cr", C.ink } end
  if series and (series.name or "") ~= "" then parts[#parts + 1] = { F.body, series.name, C.label } end
  if sys.date then
    local ok, d = pcall(sys.date)
    if ok and type(d) == "table" and d.day then
      local days, months = {}, {}
      for v in lang.t("date.days", "Sun,Mon,Tue,Wed,Thu,Fri,Sat"):gmatch("[^,]+") do days[#days + 1] = v end
      for v in lang.t("date.months", "Jan,Feb,Mar,Apr,May,Jun,Jul,Aug,Sep,Oct,Nov,Dec"):gmatch("[^,]+") do months[#months + 1] = v end
      local txt = string.format("%s %d %s · %02d:%02d", days[style.int(d.wday)] or "", style.int(d.day), months[style.int(d.month)] or "", style.int(d.hour), style.int(d.min))
      parts[#parts + 1] = { F.body, lang.upper(txt), C.label }
    end
  end
  local fs = px(16)
  local gap = px(18)
  local maxw = px(260)
  local w = gap
  for _, p in ipairs(parts) do
    p.w = math.min(maxw, (gfx.measure(p[1], fs, p[2])))
    w = w + p.w + gap
  end
  local x = right - w
  style.shadow(x, y, w, h, h / 2, 8, 0.15)
  style.rrect(x, y, w, h, h / 2, "#FFFFFF9E")
  style.rline(x, y, w, h, h / 2, C.edge, 1)
  gfx.rect(x + h / 2, y + 1, w - h, 1, C.white)
  local tx = x + gap
  for i, p in ipairs(parts) do
    style.vtext(p[1], fs, tx, y, h, style.fit(p[1], fs, p[2], p.w + 1), p[3])
    tx = tx + p.w + gap
    if i < #parts then gfx.rect(tx - gap / 2, y + h * 0.28, 1, h * 0.44, "#9FB5CA") end
  end
  return w
end

-- The game's message line, or the keys' hints, at the foot.
function kit.hints(x, y, h, w, color)
  local fs = px(14)
  local msg = ui.message()
  if msg and msg ~= "" then
    local mw = math.min(w, gfx.measure(F.semi, fs, msg) + px(36))
    style.rrect(x, y + (h - px(36)) / 2, mw, px(36), px(18), C.night)
    style.vtext(F.semi, fs, x + px(18), y, h, style.fit(F.semi, fs, msg, mw - px(36)), C.night_text)
    return
  end
  local t = lang.t("key.hints", "Enter · OK      Esc · Back")
  style.vtext(F.body, fs, x, y, h, style.fit(F.body, fs, t, w), color or C.ink2)
end

-- The header of a page: the family's spaced label, the big italic title, a line under it; the profile on the right.
-- Returns its height.
function kit.header(page, x, y, w, opts)
  local fam = families.of(page)
  local title = (opts and opts.title) or kit.title_of(page)
  local label = (opts and opts.label) or families.label(fam)
  local ts = (opts and opts.size) or px(52)
  local right = x + w
  local pw = (opts and opts.right) or kit.profile_pill(right, y + px(6), px(40))
  local tw = w - pw - px(24)
  style.label(s, label, x, y, 15)
  ts = style.fit_size(F.bold_i, ts, title, tw)
  gfx.text(F.bold_i, ts, x, y + px(20), style.fit(F.bold_i, ts, title, tw), C.ink)
  local h = px(20) + style.lh(F.bold_i, ts)
  local sub = opts and opts.sub
  if sub and sub ~= "" then
    gfx.text(F.body, px(18), x, y + h, style.fit(F.body, px(18), sub, tw), C.ink2)
    h = h + style.lh(F.body, px(18))
  end
  return h
end

kit.C, kit.F = C, F

-- ---- the theme's own layouts ----

local function own_layout(name, module)
  local ok, m = pcall(require, module)
  if ok and m then
    m.init(kit)
    if type(name) == "table" then
      for _, n in ipairs(name) do layouts[n] = m end
    else
      layouts[name] = m
    end
  else
    sys.log(module .. ": " .. tostring(m))
  end
end

function on_load()
  own_layout("MAIN MENU", "pages.main_menu")
  own_layout({ "VEHICLE_PAGE", "VEHICLE_PAGE_INFORMATION", "VEHICLE_PAGE_SKINS", "VEHICLE_PAGE_PARTS", "OWNED_VEHICLE_PAGE",
               "VEHICLE DEV ONLY" }, "pages.vehicle")
  own_layout({ "MONITORPAGE", "MONITORPAGEIRC", "MONITOR MAXIMIZED", "MONITOR MAXIMIZED IRC", "POST RACE MONITOR" }, "pages.monitor")
  own_layout("EXIT GAME", "pages.exit")
end

function on_resize(screen)
  scr = screen
  s = screen.s
  generic.resize(screen)
  for _, l in pairs(layouts) do
    if l.resize then l.resize(screen) end
  end
end

function on_screen(kind, page)
  generic.reset_focus()
  local l = layouts[page or ""]
  kit.pad_ok = l and l.pad or false
  kit.pad_focus = nil
end

function on_language(file)
  for _, l in pairs(layouts) do
    if l.language then l.language() end
  end
end

-- ---- the generic frame: a title, the family's picture tile, the page in a glass panel ----

-- The layers whose widgets are a session's frame: "leave the track", "monitor", the circuit's name.
local SESSION_LAYERS = {
  ["QUICKRACE LAYER"] = true, ["ADVANCED GARAGE LAYER"] = true, ["BASIC GARAGE LAYER"] = true, ["CONTROLS_IN_GAME"] = true,
  MPCLIENT = true, MPHOST = true,
}
kit.SESSION_LAYERS = SESSION_LAYERS

-- The widgets of a page's layer the frame draws itself (not in the panel): the MAIN layer's navigation (the navbar, its
-- branches, EXIT, the series' logo, the profile's texts), a session layer's buttons and the circuit's name, the message.
local function chrome_of(page)
  local nav = { branches = {}, buttons = {}, hidden = {}, logo = nil, track = nil, navbar = nil }
  local skip = {}
  local main = page.layer == "MAIN" or page.layer == "FIRST_TIME_PLAYER"
  local session = SESSION_LAYERS[page.layer]
  for _, c in ipairs(page.controls) do
    if c.layer then
      local k = c.kind or ""
      if c.type == "navbar" then
        nav.navbar = c
        skip[c.id] = true
      elseif k == "APP_TEXTVALUE_GAMEMESSAGE" or k == "APP_TEXTVALUE_PROFILENAME" or k == "APP_TEXTVALUE_CAREERCREDITS"
          or k == "APP_TEXTVALUE_GAMEVERSION" or (main and c.type == "text") then
        skip[c.id] = true
      elseif k == "APP_PICTURE_GAMEICONDISPLAY" then
        nav.logo = c
        skip[c.id] = true
      elseif k == "APP_TEXTVALUE_CURRENTTRACK" then
        nav.track = c
        skip[c.id] = true
      elseif c.type == "button" and c.branch then
        nav.branches[#nav.branches + 1] = c
        skip[c.id] = true
      elseif (c.type == "button" or c.type == "toggle") and (main or session) then
        if generic.label_of(c) ~= "" then nav.buttons[#nav.buttons + 1] = c else nav.hidden[#nav.hidden + 1] = c end
        skip[c.id] = true
      elseif c.type == "picture" and not (c.images and c.images[1] and c.images[1].file) then
        skip[c.id] = true
      end
    end
  end
  table.sort(nav.branches, function(p, q) return p.branch < q.branch end)
  return nav, skip
end
kit.chrome_of = chrome_of

-- The extent of what the panel shows: the page's widgets but its pictures and videos (and what the frame draws).
local function content_extent(page, skip)
  local x0, y0, x1, y1 = 800, 600, 0, 0
  for _, c in ipairs(page.controls) do
    if not skip[c.id] and c.type ~= "picture" and c.type ~= "video" and c.w > 1 and c.h > 1 then
      x0, y0 = math.min(x0, math.max(0, c.x)), math.min(y0, math.max(0, c.y))
      x1, y1 = math.max(x1, math.min(800, c.x + c.w)), math.max(y1, math.min(600, c.y + c.h))
    end
  end
  if x1 <= x0 or y1 <= y0 then return 0, 0, 800, 600 end
  local m = 12
  x0, y0 = math.max(0, x0 - m), math.max(0, y0 - m)
  x1, y1 = math.min(800, x1 + m), math.min(600, y1 + m)
  -- not too narrow a box: the page's widgets keep their proportions to the page
  if x1 - x0 < 300 then local c = (x0 + x1) / 2 x0, x1 = math.max(0, c - 150), math.min(800, c + 150) end
  if y1 - y0 < 200 then local c = (y0 + y1) / 2 y0, y1 = math.max(0, c - 100), math.min(600, c + 100) end
  return x0, y0, x1 - x0, y1 - y0
end
kit.content_extent = content_extent

-- The page's extent mapped into a box (not stretched, not larger than 1.75 the design's scale), and its glass panel.
local function panel_map(ex, ey, ew, eh, x, y, w, h)
  local pad = px(18)
  local k = math.min((w - 2 * pad) / ew, (h - 2 * pad) / eh, 1.45 * s)
  local pw, ph = ew * k + 2 * pad, eh * k + 2 * pad
  local gx, gy = x + (w - pw) / 2, y
  local a = { x = gx + pad - ex * k, y = gy + pad - ey * k, k = k, w = 800 * k, h = 600 * k }
  return a, gx, gy, pw, ph
end
kit.panel_map = panel_map

-- The MAIN layer's navigation as a column: the series' logo, each branch and its tabs (the page shown marked), EXIT.
local function side_nav(page, nav, x, y, w, h)
  local nb = nav.navbar
  local cy = y
  if nav.logo and nav.logo.images and nav.logo.images[1] and nav.logo.images[1].file and h > px(420) then
    local lh = math.min(px(120), h * 0.2)
    style.glass(x, cy, w, lh, px(10), s)
    gfx.game_image(nav.logo.images[1].name, x + (w - lh + px(16)) / 2, cy + px(8), lh - px(16), lh - px(16))
    cy = cy + lh + px(16)
  end
  local bh = math.max(px(40), 24)
  local th = math.max(px(30), 18)
  local fs = px(15)
  -- the room: the rows shrink when the column is short
  local tabs = 0
  for _ in ipairs(nb and nb.tabs or {}) do tabs = tabs + 1 end
  local need = #nav.branches * (bh + px(12)) + tabs * th + #nav.buttons * (bh + px(8))
  local room = y + h - cy
  if need > room and need > 0 then
    local f = math.max(0.5, room / need)
    bh, th = bh * f, th * f
  end
  for _, b in ipairs(nav.branches) do
    local here = false
    for _, t in ipairs(nb and nb.tabs or {}) do
      if t.branch == b.branch and t.page == page.name then here = true end
    end
    kit.widget_button(b, x, cy, w, bh, fs, { kind = here and "selected" or "chrome" })
    cy = cy + bh + px(4)
    for _, t in ipairs(nb and nb.tabs or {}) do
      if t.branch == b.branch then
        local cur = t.page == page.name
        local hot = kit.hot(x, cy, w, th)
        if cur then
          style.rrect(x + px(14), cy + 1, w - px(14), th - 2, (th - 2) / 2, style.fade(C.blue, 0.16))
          gfx.rect(x + px(16), cy + th * 0.22, math.max(2, px(3)), th * 0.56, C.blue)
        elseif hot then
          style.rrect(x + px(14), cy + 1, w - px(14), th - 2, (th - 2) / 2, "#FFFFFF8C")
        end
        local label = generic.trim(t.label)
        style.vtext(cur and F.semi_i or F.body, fs, x + px(28), cy, th, style.fit(F.body, fs, label, w - px(36)), cur and C.blue or C.ink2)
        kit.button(x, cy, w, th, function() ui.tab(t.branch, t.index) end)
        cy = cy + th
      end
    end
    cy = cy + px(8)
  end
  -- EXIT and the layer's other buttons at the column's foot
  local fy = y + h
  for i = #nav.buttons, 1, -1 do
    local c = nav.buttons[i]
    fy = fy - bh
    if fy < cy then fy = cy end
    kit.widget_button(c, x, fy, w, bh, fs)
    fy = fy - px(8)
  end
end
kit.side_nav = side_nav

-- A session's buttons ("leave the track", "monitor") as pills from the right of the header.
local function session_pills(nav, right, y, h)
  local x = right
  for i = #nav.buttons, 1, -1 do
    local c = nav.buttons[i]
    local w = (gfx.measure(F.semi, px(16), generic.label_of(c))) + h * 1.2
    x = x - w
    kit.widget_button(c, x, y, w, h, px(16))
    x = x - px(10)
  end
  return right - x
end
kit.session_pills = session_pills

-- The foot of the generic frame: the back pill, the hints or the game's message; the layer's invisible buttons there.
local function footer(page, x, y, w, h, hidden)
  local bx = x
  if page.name ~= "MAIN MENU" and not page.modal then
    local label = lang.t("back", "Back")
    local bw = kit.pill_w(label, px(44))
    kit.pill(bx, y + (h - px(44)) / 2, bw, px(44), label, "chrome", function() kit.back(page) end)
    bx = bx + bw + px(18)
  end
  for _, c in ipairs(hidden or {}) do
    if c.state ~= "disabled" then ui.region(c.id, bx, y, math.max(1, x + w - bx), h) end
  end
  kit.hints(bx, y, h, x + w - bx)
end
kit.footer = footer

-- An open branch's tabs as a row of pills h high at y, from x (kept left of right), the tab of the page shown blue: the
-- game's navbar hangs them under their branch's button and pushes what follows aside (main.c tab_at), so the page
-- around makes room for the row and nothing is covered. Returns the row's width and its left (0 without tabs).
function kit.branch_row(nb, b, x, y, h, right)
  local items = {}
  for _, t in ipairs(nb and nb.tabs or {}) do
    if t.branch == b then items[#items + 1] = t end
  end
  if #items == 0 then return 0, x end
  local gap = px(8)
  local widths, tw = {}, 0
  for i, t in ipairs(items) do
    widths[i] = kit.pill_w(generic.trim(t.label), h)
    tw = tw + widths[i] + (i > 1 and gap or 0)
  end
  local rx = math.min(x, right - tw)
  local x0 = rx
  local cur = ui.page().name
  for i, t in ipairs(items) do
    kit.pill(rx, y, widths[i], h, generic.trim(t.label), t.page == cur and "selected" or "chrome", function() ui.tab(t.branch, t.index) end)
    rx = rx + widths[i] + gap
  end
  return tw, x0
end

-- The MAIN layer's navbar as pills (its three branches, the open one's tabs as a row of pills under it: below, else
-- over it) and the layer's other buttons (EXIT), from the right edge; the layer's invisible buttons get the hints'
-- place. Returns the width used, the invisible buttons and, below, the bottom of the open branch's row.
function kit.layer_pills(page, right, y, h, below)
  local nav = kit.chrome_of(page)
  local nb = nav.navbar
  local items = {}
  for _, c in ipairs(nav.branches) do items[#items + 1] = c end
  for _, c in ipairs(nav.buttons) do items[#items + 1] = c end
  local widths, tw = {}, 0
  for i, c in ipairs(items) do
    widths[i] = math.max(h * 2, (gfx.measure(F.semi, px(16), generic.label_of(c))) + h * 1.1)
    tw = tw + widths[i] + px(10)
  end
  local rx = right - tw + px(10)
  local row = nil
  for i, c in ipairs(items) do
    local open = nb and c.branch and nb.open == c.branch
    kit.widget_button(c, rx, y, widths[i], h, px(16), open and { kind = "selected" } or nil)
    if open then row = { c.branch, rx } end
    rx = rx + widths[i] + px(10)
  end
  local bottom = nil
  if row then
    local ry = below and (y + h + px(8)) or (y - h - px(8))
    local rw, rx0 = kit.branch_row(nb, row[1], row[2], ry, h, right)
    if rw > 0 then
      tw = math.max(tw, right - rx0 + px(10))
      if below then bottom = ry + h end
    end
  end
  return tw, nav.hidden, bottom
end

-- A page in the generic frame: the header (the family, the page's title, the circuit in a session; the profile or the
-- session's buttons), the MAIN layer's navigation or the family's picture tile in a column, the page in a glass panel,
-- the foot. Returns the page's area (a dialog over it maps the same way).
local function generic_frame(page, under, side)
  local safe = scr.safe
  local cls = scr.class
  local mx = cls == "stacked" and px(20) or px(44)
  local x, w = safe.x + mx, safe.w - 2 * mx
  local top = px(24)
  local nav, skip = chrome_of(page)
  local _, hid = kit.heading(page)
  if hid then skip[hid] = true end
  local opts = {}
  if nav.track then opts.sub = generic.label_of(nav.track) end
  if #nav.buttons > 0 and SESSION_LAYERS[page.layer] then
    opts.right = session_pills(nav, x + w, top + px(6), px(42)) + px(16)
  end
  local main_nav = #nav.branches > 0
  local row_bottom = nil
  if side and main_nav and not under then
    -- a page with a column of its own: the MAIN layer's navigation as pills in the header
    local lw, hidden, rb = kit.layer_pills(page, x + w, top + px(4), px(40), true)
    opts.right = lw + px(16)
    nav.hidden = hidden
    main_nav = false
    row_bottom = rb
  end
  local hh = kit.header(page, x, top, w, opts)
  local foot_h = px(70)
  local by = top + hh + px(18)
  -- the open branch's row of tabs under the header's pills: the panels under it
  if row_bottom then by = math.max(by, row_bottom + px(14)) end
  local bh = scr.h - by - foot_h - px(8)
  local ex, ey, ew, eh = content_extent(page, skip)
  local a
  if cls == "stacked" then
    -- portrait: the panel on top, the navigation (or the family's tile) under it
    local ga, gx, gy, gw, gh = panel_map(ex, ey, ew, eh, x, by, w, math.min(bh * 0.62, w * eh / ew + px(36)))
    style.glass(gx, gy, gw, gh, px(10), s)
    gfx.clip(gx, gy, gw, gh)
    generic.draw_page(page, ga, under, skip)
    gfx.unclip()
    local ty = gy + gh + px(24)
    local rest = by + bh - ty
    if side and rest > px(120) then
      side(page, x, ty, w, rest)
    elseif main_nav and rest > px(120) then
      side_nav(page, nav, x, ty, w, rest)
    elseif rest > px(120) then
      local tw = math.min(w, rest * 0.8)
      local fam = families.of(page)
      decor.tile(x + (w - tw) / 2, ty, tw, rest, fam, families.label(fam), families.line(fam), false, false, s)
    end
    a = ga
  else
    local cw = 0
    if side then
      cw = cls == "compact" and px(260) or px(340)
      side(page, x, by + px(4), cw, bh - px(8))
      cw = cw + px(28)
    elseif main_nav then
      cw = cls == "compact" and px(230) or px(280)
      side_nav(page, nav, x, by + px(4), cw, bh - px(8))
      cw = cw + px(28)
    elseif cls ~= "compact" then
      cw = px(280)
      local fam = families.of(page)
      local th = math.min(bh - px(16), cw * 1.25)
      decor.tile(x, by + px(8), cw, th, fam, families.label(fam), families.line(fam), false, false, s)
      cw = cw + px(32)
    end
    local ga, gx, gy, gw, gh = panel_map(ex, ey, ew, eh, x + cw, by, w - cw, bh)
    style.glass(gx, gy, gw, gh, px(10), s)
    gfx.clip(gx, gy, gw, gh)
    generic.draw_page(page, ga, under, skip)
    gfx.unclip()
    a = ga
  end
  if not under then footer(page, x, scr.h - foot_h, w, foot_h, nav.hidden) end
  return a
end
kit.generic_frame = generic_frame

-- The circuit's column (the circuit's pages): the circuit's thumbnail and map of the menus (game.track()), its name and
-- event on a frosted card, the family's sunset tile when the game has no picture.
local function circuit_side(page, x, y, w, h)
  local tr = game.track() or {}
  local pad = px(16)
  local name = tr.name or ""
  local ch = math.min(h, px(520))
  style.glass(x, y, w, ch, px(10), s)
  local cy = y + pad
  style.label(s, lang.t("family.circuit", "Circuit"), x + pad, cy, 13)
  cy = cy + px(20)
  local ns = style.fit_size(F.bold_i, px(26), name, w - 2 * pad)
  gfx.text(F.bold_i, ns, x + pad, cy, style.fit(F.bold_i, ns, name, w - 2 * pad), C.ink)
  cy = cy + style.lh(F.bold_i, ns) + px(8)
  local pic_w = w - 2 * pad
  local room = y + ch - pad - cy
  local shown = false
  if tr.thumb and room > px(60) then
    local ph = math.min(room * 0.5, pic_w * 0.6)
    style.rrect(x + pad - 3, cy - 3, pic_w + 6, ph + 6, px(6), C.white)
    gfx.game_image(tr.thumb, x + pad, cy, pic_w, ph)
    cy = cy + ph + px(14)
    shown = true
  end
  room = y + ch - pad - cy
  if tr.map and room > px(60) then
    gfx.game_image(tr.map, x + pad, cy, pic_w, room)
    shown = true
  end
  if not shown then
    local fam = families.list.circuit
    decor.tile(x + pad, cy, pic_w, room, fam, families.label(fam), families.line(fam), false, false, s)
  end
end

local CIRCUIT_PAGES = {
  SELECTCIRCUITPAGE = true, ["CIRCUIT INFORMATION"] = true, ["TRACK INFORMATION"] = true, ["OPPONENT INFORMATION"] = true,
  CIRCUIT_WEATHER = true, CIRCUIT_WEATHER_QUAL = true, CIRCUIT_WEATHER_WARMUP = true, CICUIT_WEATHER_RACE = true,
  ["CAREER_NEXT_RACE"] = true, ["CAREER NEXT RACE STANDINGS"] = true,
}
kit.circuit_pages = CIRCUIT_PAGES
kit.circuit_side = circuit_side

-- ---- the columns of the families (the theme's own cards beside a page in the generic panel) ----

-- A card of the column: its glass, its spaced label, its big italic title; returns the y under them.
local function card_head(x, y, w, h, label, title)
  style.glass(x, y, w, h, px(10), s)
  local pad = px(16)
  style.label(s, label, x + pad, y + pad, 13)
  local cy = y + pad + px(20)
  if title and title ~= "" then
    local ts = style.fit_size(F.bold_i, px(26), title, w - 2 * pad)
    gfx.text(F.bold_i, ts, x + pad, cy, style.fit(F.bold_i, ts, title, w - 2 * pad), C.ink)
    cy = cy + style.lh(F.bold_i, ts) + px(8)
  end
  return cy
end

-- A row of a card: its label on the left, its value in bold italics on the right, a line under it.
local function card_row(x, y, w, label, value)
  local fs = px(15)
  local rh = math.max(px(28), style.lh(F.body, fs) + 4)
  style.vtext(F.body, fs, x, y, rh, style.fit(F.body, fs, label, w * 0.55), C.label)
  style.vtext(F.semi_i, fs, x + w * 0.45, y, rh, style.fit(F.semi_i, fs, value, w * 0.55), C.ink, "right", w * 0.55)
  gfx.rect(x, y + rh - 1, w, 1, C.rule)
  return y + rh
end

-- The driver's card (the player's pages): the profile, its credits and experience, the series and the car, the
-- records of the circuit chosen (game.records).
local function driver_side(page, x, y, w, h)
  local prof = game.profile() or {}
  local ch = math.min(h, px(560))
  local cy = card_head(x, y, w, ch, families.label(families.list.player), prof.name or "")
  local pad = px(16)
  local iw = w - 2 * pad
  local series = game.series() or {}
  local info = car.info() or {}
  if (prof.money_text or "") ~= "" then cy = card_row(x + pad, cy, iw, lang.t("drv.credits", "Credits"), prof.money_text .. " cr") end
  if prof.experience then cy = card_row(x + pad, cy, iw, lang.t("drv.xp", "Experience"), tostring(style.int(prof.experience))) end
  if (series.name or "") ~= "" then cy = card_row(x + pad, cy, iw, lang.t("drv.series", "Series"), series.name) end
  if (info.name or "") ~= "" then cy = card_row(x + pad, cy, iw, lang.t("drv.car", "Car"), info.name) end
  local tr = game.track() or {}
  if game.records and (tr.name or "") ~= "" and cy + px(80) < y + ch then
    local ok, recs = pcall(game.records, tr.name)
    if ok and type(recs) == "table" and recs[1] and recs[1].records and #recs[1].records > 0 then
      cy = cy + px(12)
      style.label(s, lang.t("drv.records", "Records") .. " · " .. tr.name, x + pad, cy, 12)
      cy = cy + px(20)
      for _, r in ipairs(recs[1].records) do
        if cy + px(28) > y + ch - pad then break end
        local cls = r.class == "*" and lang.t("drv.allclasses", "Every class") or (r.class or "")
        local best = style.laptime(r.best)
        cy = card_row(x + pad, cy, iw, cls, best ~= "" and best or "–")
      end
    end
  end
end

-- An input's bar (the controls' test): from the middle for the steering (-1..1), from the left for a pedal (0..1).
local function input_bar(x, y, w, h, v, centred, color)
  style.rrect(x, y, w, h, h / 2, "#C3D2E1")
  style.rrect(x, y + 1, w, h - 1, h / 2, C.well)
  v = v or 0
  if centred then
    local mid = x + w / 2
    local e = mid + (w / 2 - h / 2) * math.max(-1, math.min(1, v))
    gfx.rect(mid - 1, y - 2, 2, h + 4, C.sep)
    if math.abs(e - mid) > 1 then style.rrect(math.min(mid, e), y + 1, math.abs(e - mid), h - 2, (h - 2) / 2, color) end
    style.disc(e, y + h / 2, h * 0.7, C.white)
    style.disc(e, y + h / 2, h * 0.5, color)
  elseif v > 0 then
    style.vfill(x, y, math.max(h, w * math.min(1, v)), h, h / 2, { { 0, C.glow }, { 1, color } })
  end
end

-- The controls' card (the controls pages): the test of the controls live (game.inputs), the controllers plugged in
-- (game.controllers) with their force feedback.
local function controls_side(page, x, y, w, h)
  local ch = math.min(h, px(560))
  local cy = card_head(x, y, w, ch, families.label(families.list.controls), lang.t("ctl.test", "Controls test"))
  local pad = px(16)
  local iw = w - 2 * pad
  local inp = {}
  if game.inputs then
    local ok, d = pcall(game.inputs)
    if ok and type(d) == "table" then inp = d end
  end
  local items = {
    { "ctl.steer", "Steering", inp.steer, true, C.blue },
    { "ctl.throttle", "Throttle", inp.throttle, false, C.green },
    { "ctl.brake", "Brake", inp.brake, false, C.red },
    { "ctl.clutch", "Clutch", inp.clutch, false, C.amber },
    { "ctl.handbrake", "Handbrake", inp.handbrake, false, C.purple },
  }
  local bh = math.max(6, px(10))
  for _, it in ipairs(items) do
    if cy + px(40) > y + ch - pad then break end
    gfx.text(F.body, px(13), x + pad, cy, lang.t(it[1], it[2]), C.label)
    cy = cy + style.lh(F.body, px(13)) + 2
    input_bar(x + pad, cy, iw, bh, it[3], it[4], it[5])
    cy = cy + bh + px(10)
  end
  if game.controllers and cy + px(60) < y + ch - pad then
    local ok, list = pcall(game.controllers)
    if ok and type(list) == "table" and #list > 0 then
      cy = cy + px(6)
      style.label(s, lang.t("ctl.devices", "Controllers"), x + pad, cy, 12)
      cy = cy + px(20)
      for _, d in ipairs(list) do
        if cy + px(26) > y + ch - pad then break end
        local lr = math.max(3, px(5))
        style.led(x + pad + lr, cy + px(13), lr, not d.lost, C.blue)
        local name = (d.name or "") .. (d.ffb and "  ·  FFB" or "")
        style.vtext(F.body, px(14), x + pad + lr * 2 + px(8), cy, px(26), style.fit(F.body, px(14), name, iw - lr * 2 - px(8)),
          d.lost and C.dim or C.ink2)
        cy = cy + px(26)
      end
    end
  end
end

-- The setup's card (the garage's pages in a session): the car, the setup's general lines as the garage writes them
-- (game.setup), the family's tile outside a session.
local function setup_side(page, x, y, w, h)
  local lines = {}
  if game.setup then
    local ok, d = pcall(game.setup)
    if ok and type(d) == "table" then lines = d end
  end
  if #lines == 0 then
    local fam = families.list.garage
    decor.tile(x, y, w, math.min(h, w * 1.25), fam, families.label(fam), families.line(fam), false, false, s)
    return
  end
  local info = car.info() or {}
  local ch = math.min(h, px(600))
  local cy = card_head(x, y, w, ch, lang.t("setup.title", "Setup"), info.name or "")
  local pad = px(16)
  local iw = w - 2 * pad
  for _, l in ipairs(lines) do
    if l.group == "GENERAL" and (l.text or "") ~= "" then
      if cy + px(28) > y + ch - pad then break end
      cy = card_row(x + pad, cy, iw, generic.trim(l.label or ""), generic.trim(l.text))
    end
  end
end

-- The column a page's family gets (nil: the MAIN layer's navigation or the family's tile).
local function side_of(page)
  if CIRCUIT_PAGES[page.name] then return circuit_side end
  local fam = families.of(page)
  if fam == families.list.player then return driver_side end
  if fam == families.list.controls then return controls_side end
  if fam == families.list.garage and (page.layer or ""):find("GARAGE", 1, true) then return setup_side end
  return nil
end
kit.side_of = side_of

-- ---- dialogs: a window over the page, a blue title bar, the dialog's widgets inside ----

local function dialog(page, a)
  local ex, ey, ew, eh = generic.extent(page)
  local m = 14
  local k = a.k
  local x, y, w, h = a.x + (ex - m) * k, a.y + (ey - m) * k, (ew + 2 * m) * k, (eh + 2 * m) * k
  local bar = px(34)
  -- keep the window on the screen
  if y - bar < px(8) then y = px(8) + bar end
  style.shadow(x, y - bar, w, h + bar, px(10), px(24), 0.35)
  style.rrect(x - 1, y - bar - 1, w + 2, h + bar + 2, px(10), C.blue_edge)
  style.vfill(x, y - bar, w, bar + px(10), px(10), style.stops.primary)
  style.rrect(x, y, w, h, px(8), "#F7FAFDF2")
  gfx.rect(x, y, w, px(10), "#F7FAFDF2")
  gfx.rect(x + px(8), y - bar + 2, w - px(16), 1, "#FFFFFF66")
  local title = kit.title_of(page)
  local fam = families.of(page)
  if title == families.label(fam) then title = lang.t("family.dialog", "Message") end
  local fs = px(17)
  style.vtext(F.bold_i, fs, x + px(14), y - bar, bar, style.fit(F.bold_i, fs, title, w - px(60)), C.white)
  if page.escape and page.escape ~= "" then
    local r = bar * 0.32
    local cx, cy = x + w - bar * 0.55, y - bar / 2
    local hot = kit.hot(cx - r, cy - r, 2 * r, 2 * r)
    style.knob(cx, cy, r, "chrome", hot)
    gfx.line(cx - r * 0.4, cy - r * 0.4, cx + r * 0.4, cy + r * 0.4, math.max(1.5, r * 0.22), C.ink)
    gfx.line(cx - r * 0.4, cy + r * 0.4, cx + r * 0.4, cy - r * 0.4, math.max(1.5, r * 0.22), C.ink)
    kit.button(cx - r, cy - r, 2 * r, 2 * r, function() ui.enter(true) end)
  end
  generic.draw_page(page, a, false)
end

-- ---- the port's box of the files a server asks for (ui.download) ----

local dl_first = 1 -- the box's first button among the theme's own (own) while it is open

local function download_box()
  local d = ui.download()
  if not d then return false end
  local safe = scr.safe
  local w, h = math.min(safe.w - px(40), px(760)), px(420)
  local x, y = safe.x + (safe.w - w) / 2, (scr.h - h) / 2
  local bar = px(36)
  gfx.rect(0, 0, scr.w, scr.h, "#0B254566")
  style.shadow(x, y, w, h, px(10), px(24), 0.35)
  style.rrect(x - 1, y - 1, w + 2, h + 2, px(10), C.blue_edge)
  style.vfill(x, y, w, bar + px(10), px(10), style.stops.primary)
  style.rrect(x, y + bar, w, h - bar, px(8), "#F7FAFD")
  gfx.rect(x, y + bar, w, px(10), "#F7FAFD")
  local lines = {}
  for line in (d.text .. "\n"):gmatch("(.-)\n") do lines[#lines + 1] = line end
  style.vtext(F.bold_i, px(18), x + px(16), y, bar, style.fit(F.bold_i, px(18), lines[1] or "", w - px(32)), C.white)
  local fs = px(15)
  local ly = y + bar + px(16)
  for i = 2, #lines do
    gfx.text(F.body, fs, x + px(24), ly, style.fit(F.body, fs, lines[i], w - px(48)), C.ink2)
    ly = ly + style.lh(F.body, fs)
    if ly > y + h - px(90) then break end
  end
  local bh = px(48)
  local by = y + h - bh - px(20)
  local bw = px(200)
  -- an answer's pill, declared by its name ("dl:yes", "dl:no")
  local function answer(bx, label, yes)
    kit.pill(bx, by, bw, bh, lang.tr(label), yes and "primary" or "chrome", function() ui.download_answer(yes) end)
    ui.region(yes and "dl:yes" or "dl:no", bx, by, bw, bh)
  end
  dl_first = #own + 1
  if d.yes ~= "" and d.no ~= "" then
    answer(x + w / 2 - bw - px(12), d.yes, true)
    answer(x + w / 2 + px(12), d.no, false)
  elseif d.yes ~= "" then
    answer(x + (w - bw) / 2, d.yes, true)
  elseif d.no ~= "" then
    answer(x + (w - bw) / 2, d.no, false)
  end
  return true
end

-- ---- the frame ----

local function variant_of(page)
  local fam = families.of(page)
  if fam == families.list.garage then return "garage" end
  if fam == families.list.monitor then return "monitor" end
  return "menu"
end

local dl_open = false

function on_frame(dt)
  run_pending()
  local page = ui.page()
  if not page then return end
  own = {}
  local under = ui.under()
  local shown = under or page
  decor.sky(scr, variant_of(shown))
  decor.lines(scr)
  layout_input = nil
  local function draw(p, is_under)
    local l = layouts[p.name]
    if l then
      l.draw(p, is_under)
      if not is_under then layout_input = l.input end
      return l.area and l.area(p) or nil
    end
    if p.modal and not is_under then
      -- a dialog without a page under it: the frame of its family
      local a = generic_frame({ name = p.name, layer = "MAIN", controls = {}, escape = "", modal = false }, true)
      dialog(p, a)
      return a
    end
    return generic_frame(p, is_under, side_of(p))
  end
  if under then
    local a = draw(under, true)
    gfx.rect(0, 0, scr.w, scr.h, "#EAF2FA99")
    if a then
      dialog(page, a)
    else
      -- the page under was the theme's own layout: the dialog in a frame's place
      local safe = scr.safe
      local fa = generic.area(safe.x + px(60), px(120), safe.w - px(120), scr.h - px(240))
      dialog(page, fa)
    end
  else
    draw(page, false)
  end
  dl_open = download_box()
end

-- The theme's own buttons first (the last drawn on top; the download box's alone while it is open), then the layout's
-- input, then the generic one.
function on_input(ev)
  if ev.type == "move" then own_hot = { x = ev.x, y = ev.y } end
  if ev.type == "down" and ev.button == "left" then
    for i = #own, dl_open and dl_first or 1, -1 do
      local b = own[i]
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then
        b.act()
        return true
      end
    end
  end
  if dl_open then
    if ev.type == "pad" and (ev.button == "circle" or ev.button == "start") then
      ui.download_answer(ev.button == "start")
      return true
    end
    if ev.type == "key" and (ev.key == "enter" or ev.key == "escape") then
      ui.download_answer(ev.key == "enter")
      return true
    end
    return ev.type ~= "move"
  end
  local page = ui.page()
  if not page then return false end
  if layout_input and layout_input(ev, page) then return true end
  if kit.pad_ok and not kit.pad_focus and (ev.type == "pad" or (ev.type == "key" and ev.key ~= "char")) and #own > 0 then
    local b = ev.button or ev.key
    if b == "up" or b == "down" or b == "left" or b == "right" then kit.pad_focus = 1 return true end
  end
  if kit.pad_focus and (ev.type == "pad" or ev.type == "key") and #own > 0 then
    -- a layout of the theme's own: the d-pad walks its buttons in their order, the cross presses
    local b = ev.button or ev.key
    if b == "down" or b == "right" then kit.pad_focus = kit.pad_focus % #own + 1 return true end
    if b == "up" or b == "left" then kit.pad_focus = (kit.pad_focus - 2) % #own + 1 return true end
    if b == "cross" or b == "enter" then
      local o = own[kit.pad_focus]
      if o then o.act() return true end
    end
  end
  return generic.input(ev, page)
end

-- ---- the loading screen: the track's picture, its name on glass, a bar of blue blocks ----

function on_loading(f)
  if type(f) ~= "number" or f ~= f then f = 0 end
  f = math.max(0, math.min(1, f))
  decor.sky(scr, "plain")
  gfx.loading_picture(0, 0, scr.w, scr.h, "cover")
  gfx.gradient(0, scr.h * 0.55, scr.w, scr.h * 0.45, "#EAF2FA00", "#EAF2FAE6", true)
  decor.lines(scr)
  local safe = scr.safe
  local w = math.min(safe.w - px(88), px(900))
  local h = px(150)
  local x, y = safe.x + (safe.w - w) / 2, scr.h - h - px(48)
  style.glass(x, y, w, h, px(10), s)
  local track = game.track()
  style.label(s, lang.t("loading", "Loading"), x + px(26), y + px(18), 14)
  local name = track and track.name or ""
  local ts = style.fit_size(F.bold_i, px(36), name, w - px(52))
  gfx.text(F.bold_i, ts, x + px(26), y + px(40), name, C.ink)
  -- the bar: blocks that fill one by one, the late nineties' way
  local bx, by, bw, bh = x + px(26), y + h - px(44), w - px(52) - px(70), px(22)
  style.rrect(bx - 3, by - 3, bw + 6, bh + 6, px(6), C.chrome_edge)
  style.rrect(bx - 2, by - 2, bw + 4, bh + 4, px(5), C.field)
  local bwid = math.max(6, px(14))
  local gap = math.max(2, L(4))
  local n = math.floor((bw + gap) / (bwid + gap))
  local lit = math.floor(n * math.max(0, math.min(1, f)) + 0.5)
  for i = 0, lit - 1 do
    style.vfill(bx + i * (bwid + gap), by, bwid, bh, 2, { { 0, C.blue_hi }, { 1, C.blue } })
  end
  gfx.text(F.bold_i, px(18), x + w - px(26), by + (bh - style.lh(F.bold_i, px(18))) / 2, string.format("%d %%", style.int(f * 100)), C.ink, "right")
end
