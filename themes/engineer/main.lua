-- Engineer (design F), a menu theme of Open-rFactor (docs/MODDING_THEMES.md): the race engineer's station. Carbon and
-- brushed aluminium, cyan instruments, the setup and the laps as data. The pages it lays out itself (pages/*.lua: the
-- main menu, the monitor, the garage, the car, the settings' sheets, the lists) and every other page of the game in its
-- generic layout (generic.lua), all with its widgets (kit.lua) in its style (style.lua), at any size of the screen.
local style = require("style")
local kit = require("kit")
local generic = require("generic")
local data = require("data")
local chrome = require("chrome")

local C, F = style.color, style.font
local px, fs = style.px, style.fs
local scr = sys.screen()
local layouts = {}       -- page name -> its layout (a module with draw(page, body, under))
local families = {}      -- {match(page) -> bool, layout}: the layouts of a family of pages
local dl_buttons = {}

style.set_scale(scr.s, scr.platform)
kit.init(style)
generic.init(style, kit)
generic.resize(scr)
data.init(style, kit)

-- The theme's modules, each with init(env) and draw(page, body, under); one that fails to load leaves its pages to the
-- generic layout (its error in log.txt).
local env = { style = style, kit = kit, generic = generic, data = data, chrome = chrome }
chrome.init(env)
chrome.resize(scr)
local function use(name)
  local ok, m = pcall(require, name)
  if not ok then
    sys.log(name .. ": " .. tostring(m))
    return nil
  end
  if m.init then m.init(env) end
  if m.resize then m.resize(scr) end
  return m
end

local modules = {}
function on_load()
  local mm = use("pages.main_menu")
  if mm then layouts["MAIN MENU"] = mm modules[#modules + 1] = mm end
  local mon = use("pages.monitor")
  if mon then
    for _, n in ipairs(mon.pages) do layouts[n] = mon end
    modules[#modules + 1] = mon
  end
  local gar = use("pages.garage")
  if gar then
    for _, n in ipairs(gar.pages) do layouts[n] = gar end
    modules[#modules + 1] = gar
  end
  local veh = use("pages.vehicle")
  if veh then
    families[#families + 1] = { match = veh.match, layout = veh }
    modules[#modules + 1] = veh
    env.vehicle = veh
  end
  local stu = use("pages.studio")
  if stu then
    for _, n in ipairs(stu.pages) do layouts[n] = stu end
    modules[#modules + 1] = stu
  end
  local ex = use("pages.exit")
  if ex then
    for _, n in ipairs(ex.pages) do layouts[n] = ex end
    modules[#modules + 1] = ex
  end
  local sheet = use("pages.sheet")
  env.sheet = sheet
  if sheet then
    families[#families + 1] = { match = sheet.match, layout = sheet }
    modules[#modules + 1] = sheet
  end
  local browse = use("pages.browse")
  if browse then
    families[#families + 1] = { match = browse.match, layout = browse }
    modules[#modules + 1] = browse
  end
  env.layouts = layouts
end

function on_resize(screen)
  scr = screen
  style.set_scale(screen.s, screen.platform)
  generic.resize(screen)
  chrome.resize(screen)
  for _, m in ipairs(modules) do
    if m.resize then m.resize(screen) end
  end
end

function on_screen(kind, page)
  kit.reset()
  data.screen(kind, page)
end

function on_language(file)
  for _, m in ipairs(modules) do
    if m.language then m.language() end
  end
end

local function layout_of(page)
  local l = layouts[page.name]
  if l then return l end
  if page.modal then return nil end
  for _, f in ipairs(families) do
    if f.match(page) then return f.layout end
  end
  return nil
end
env.layout_of = layout_of

-- ---- the station's frame: the header, the footer ----

-- The header: OPEN·rFACTOR, the page's place, the series, the profile (a layout may add its own tabs: right_w).
local function header(page, x, w, extra)
  local h = px(56)
  style.brushed(0, 0, scr.w, h)
  local tx = x + px(24)
  local tz = fs(22)
  local ty = (h - style.line_h(F.black, tz)) / 2
  local w1 = gfx.text(F.black, tz, tx, ty, "OPEN", C.text)
  local w2 = gfx.text(F.black, tz, tx + w1, ty, "·", C.accent)
  local w3 = gfx.text(F.black, tz, tx + w1 + w2, ty, "rFACTOR", C.text)
  tx = tx + w1 + w2 + w3 + px(10)
  if scr.class ~= "stacked" and scr.class ~= "compact" then
    local mz = fs(11)
    tx = tx + style.spaced(F.mono_m, mz, tx, ty + style.line_h(F.black, tz) - style.line_h(F.mono_m, mz) - px(3),
      lang.upper(lang.t("header.engine", "rF1 1.255 engine")), C.muted, 0.08) + px(8)
  end
  gfx.rect(tx + px(10), (h - px(26)) / 2, 1, px(26), C.head_line)
  tx = tx + px(28)
  local right = x + w - px(24)
  -- the right side: the profile, then the chips that fit
  local prof = game.profile()
  local pz = fs(14)
  if prof and prof.name ~= "" then
    local pw = gfx.measure(F.semi, pz, prof.name)
    if pw < w * 0.25 then
      style.vtext(F.semi, pz, right - pw, 0, h, prof.name, C.text)
      right = right - pw - px(18)
    end
  end
  if extra then right = extra(right, h) end
  local chips = {}
  if game.controllers and (scr.class == "standard" or scr.class == "wide" or scr.class == "ultrawide" or scr.class == "triple") then
    local dev = nil
    for _, c in ipairs(game.controllers() or {}) do
      if not dev or (c.ffb and not dev.ffb) then dev = c end
    end
    if dev then chips[#chips + 1] = { nil, dev.name or "", false, dev.lost and C.bad or C.good } end
  end
  local series = game.series()
  if series and series.name ~= "" then chips[#chips + 1] = { lang.t("header.series", "Series"), series.name } end
  if scr.class == "wide" or scr.class == "ultrawide" or scr.class == "triple" or scr.class == "standard" then
    chips[#chips + 1] = { nil, string.format("%d×%d", scr.w, scr.h), true }
  end
  local title = generic.title_of(page)
  local title_w = math.min(gfx.measure(F.medium, fs(14), title), w * 0.3)
  local ch = px(30)
  for i = #chips, 1, -1 do
    local cdef = chips[i]
    local text = cdef[1] and (cdef[1] .. "  " .. cdef[2]) or cdef[2]
    local cw = gfx.measure(cdef[3] and F.mono or F.medium, fs(13), text) + px(24)
    if right - cw > tx + title_w + px(20) then
      if cdef[1] then
        -- "Series  Open Wheel": its word muted
        local fz = fs(13)
        local lw = gfx.measure(F.medium, fz, cdef[1] .. "  ")
        local vw = math.min(gfx.measure(F.medium, fz, cdef[2]), right - tx - title_w - px(60) - lw)
        local bw = lw + vw + px(24)
        style.rbox(right - bw, (h - ch) / 2, bw, ch, px(4), C.btn_line, "#0E0F11")
        style.vtext(F.medium, fz, right - bw + px(12), (h - ch) / 2, ch, cdef[1], C.muted)
        style.vtext(F.medium, fz, right - bw + px(12) + lw, (h - ch) / 2, ch, gfx.fit(F.medium, fz, cdef[2], vw), C.text)
        right = right - bw - px(10)
      elseif cdef[4] then
        local cw2 = style.chip(right, (h - ch) / 2, ch, text, { right = true, size = 13, color = C.text, dot = cdef[4], max_w = px(240) })
        right = right - cw2 - px(10)
      else
        local cw2 = style.chip(right, (h - ch) / 2, ch, text, { right = true, font = F.mono, size = 12, color = C.text2 })
        right = right - cw2 - px(10)
      end
    end
  end
  style.vtext(F.medium, fs(14), tx, 0, h, gfx.fit(F.medium, fs(14), title, math.max(px(40), right - tx - px(10))), C.text2)
  return h + 1
end
env.header = header

-- The footer: the keys, the game's message line or the state, on the station's dark band.
local function footer(x, w, keys, status)
  local h = px(52)
  local y = scr.h - h
  gfx.rect(0, y, scr.w, h, C.footer)
  gfx.rect(0, y, scr.w, 1, C.footer_line)
  local fz = fs(12)
  local ty = y + (h - style.line_h(F.mono_m, fz)) / 2
  local msg = ui.message()
  local tx = x + px(24)
  local right = x + w - px(24)
  if msg and msg ~= "" then
    local mw = gfx.measure(F.mono_m, fz, msg)
    local avail = w * 0.6
    gfx.text(F.mono_m, fz, right, ty, gfx.fit(F.mono_m, fz, msg, avail), C.warn, "right")
    right = right - math.min(mw, avail) - px(24)
  else
    local st = status or { lang.upper(lang.t("status.ready", "Ready")), C.good }
    local sw = gfx.text(F.mono_m, fz, right, ty, "● " .. st[1], st[2], "right")
    right = right - sw - px(24)
  end
  keys = keys or { { lang.t("key.esc", "Esc"), lang.t("key.back", "Back") }, { lang.t("key.tab", "Tab"), lang.t("key.next", "Next field") } }
  for _, k in ipairs(keys) do
    local t = lang.upper(k[1] .. " " .. k[2])
    local kw = gfx.measure(F.mono_m, fz, t)
    if tx + kw > right then break end
    gfx.text(F.mono_m, fz, tx, ty, t, C.label)
    tx = tx + kw + px(24)
  end
  return h
end
env.footer = footer

-- ---- dialogs ----

-- A simple dialog (a message, a name to type, a confirmation): the station's card, its title, its texts, its field,
-- its buttons in a row. Any other dialog keeps its places inside the card.
local function simple_dialog(page)
  local nb, nt, texts = 0, 0, 0
  for _, c in ipairs(page.controls) do
    if not c.layer then
      if c.type == "button" or c.type == "toggle" then
        if not generic.invisible(c) then nb = nb + 1 end
      elseif c.type == "textbox" then nt = nt + 1
      elseif c.type == "text" then
        if kit.label_of(c) ~= "" then texts = texts + 1 end
      elseif c.type == "list" or c.type == "spinner" or c.type == "slider" or c.type == "check" or c.type == "timeline"
          or c.type == "showroom" or c.type == "view" then return false end
    end
  end
  return nb <= 3 and nt <= 1, texts
end

-- A page that is a message or a question (a few texts, at most three buttons and a text box) is the station's card.
local function card_page(page)
  local ok, texts = simple_dialog(page)
  return ok and texts > 0
end

local function draw_dialog(page, body, plain)
  local safe = scr.safe
  if simple_dialog(page) then
    local texts, boxes, buttons = {}, {}, {}
    for _, c in ipairs(page.controls) do
      if not c.layer then
        if c.type == "button" or c.type == "toggle" then buttons[#buttons + 1] = c
        elseif c.type == "textbox" then boxes[#boxes + 1] = c
        elseif c.type == "text" then
          local t = kit.label_of(c)
          if t ~= "" and not c.kind:find("GAMEMESSAGE") then texts[#texts + 1] = t end
        end
      end
    end
    local w = math.min(body.w, px(640))
    local pad = px(24)
    local tz = fs(16)
    local lh = style.line_h(F.medium, tz) * 1.25
    -- the texts' lines, cut at spaces
    local lines = {}
    for _, t in ipairs(texts) do
      local line = ""
      for word in t:gmatch("%S+") do
        local try = line == "" and word or (line .. " " .. word)
        if gfx.measure(F.medium, tz, try) > w - 2 * pad and line ~= "" then
          lines[#lines + 1] = line
          line = word
        else
          line = try
        end
      end
      if line ~= "" then lines[#lines + 1] = line end
    end
    local bh = px(44)
    local h = pad + px(22) + px(14) + #lines * lh + (#boxes > 0 and (px(14) + px(40)) or 0) + px(24) + bh + pad
    local x, y = body.x + (body.w - w) / 2, math.max(body.y, body.y + (body.h - h) / 2)
    if not plain then gfx.rect(0, 0, scr.w, scr.h, C.shade) end
    style.panel(x, y, w, h, { shadow = true, line = C.btn_line })
    -- the page's invisible hot areas: under the card
    for _, c in ipairs(page.controls) do
      if not c.layer and generic.invisible(c) and c.state ~= "disabled" then
        kit.hit({ key = kit.key_of(c), x = x, y = y, w = 2, h = 2, id = c.id, nav = false, act = function() kit.press(c) end })
      end
    end
    gfx.rect(x + px(6), y, w - px(12), px(2), C.accent)
    -- its caption: the page's title, unless it is the text the card shows
    local title = generic.title_of(page)
    for _, t in ipairs(texts) do if lang.upper(t) == lang.upper(title) then title = "" end end
    if title ~= "" then style.caption_fit(x + pad, y + pad, title, w - 2 * pad, C.accent) end
    local cy = y + pad + px(22) + px(14)
    for _, l in ipairs(lines) do
      gfx.text(F.medium, tz, x + pad, cy, l, C.text)
      cy = cy + lh
    end
    for _, c in ipairs(boxes) do
      cy = cy + px(14)
      kit.textbox(c, x + pad, cy, w - 2 * pad, px(40))
      cy = cy + px(40)
    end
    -- the buttons, right-aligned: the last is the page's Enter (primary) when it is one
    local by = y + h - pad - bh
    local bx = x + w - pad
    for i = #buttons, 1, -1 do
      local c = buttons[i]
      local label = lang.upper(kit.label_of(c))
      local bw = math.max(px(130), gfx.measure(F.bold, fs(15), label) + px(40))
      bw = math.min(bw, (w - 2 * pad - px(10) * (#buttons - 1)) / #buttons)
      bx = bx - bw
      kit.button(c, bx, by, bw, bh, { label = label, size = 15, font = F.semi })
      bx = bx - px(10)
    end
    return
  end
  -- a dialog that is a form (text boxes, spinners): the station's sheet on a card
  if env.sheet and env.sheet.match(page) then
    if not plain then gfx.rect(0, 0, scr.w, scr.h, C.shade) end
    local w = math.min(body.w, px(900))
    local h = math.min(body.h, env.sheet.measure(page, w - px(40)) + px(56))
    local x, y = body.x + (body.w - w) / 2, body.y + (body.h - h) / 2
    style.panel(x, y, w, h, { shadow = true, line = C.btn_line })
    gfx.rect(x + px(6), y, w - px(12), px(2), C.accent)
    style.caption(x + px(20), y + px(14), generic.title_of(page), C.accent, 11)
    env.sheet.draw(page, { x = x + px(20), y = y + px(38), w = w - px(40), h = h - px(56) }, false)
    return
  end
  -- any other dialog: its widgets at their places, on a card
  local a = generic.area(body.x + px(20), body.y + px(10), body.w - px(40), body.h - px(20))
  gfx.rect(0, 0, scr.w, scr.h, C.shade)
  local box = generic.dialog_box(page)
  if box then
    local x, y, w, h = a.x + box.x * a.k, a.y + box.y * a.k, box.w * a.k, box.h * a.k
    style.panel(x, y, w, h, { shadow = true, line = C.btn_line })
    gfx.rect(x + px(6), y, w - px(12), px(2), C.accent)
    style.caption(x + px(14), y + px(8), generic.title_of(page), C.accent, 11)
  end
  generic.draw_page(page, a, false, { no_frames = true })
end

-- The port's box of the files a server asks for (ui.download): its text and its two answers.
local function download_box()
  local d = ui.download()
  dl_buttons = {}
  if not d then return false end
  local safe = scr.safe
  local w, h = math.min(safe.w - px(40), px(760)), px(420)
  local x, y = safe.x + (safe.w - w) / 2, (scr.h - h) / 2
  gfx.rect(0, 0, scr.w, scr.h, C.shade)
  style.panel(x, y, w, h, { shadow = true, line = C.btn_line })
  gfx.rect(x + px(6), y, w - px(12), px(2), C.accent)
  local tz = fs(15)
  local ly = y + px(24)
  local first = true
  for line in (d.text .. "\n"):gmatch("(.-)\n") do
    gfx.text(first and F.semi or F.medium, tz, x + px(24), ly, gfx.fit(F.medium, tz, line, w - px(48)), first and C.text or C.text2)
    first = false
    ly = ly + tz * 1.45
    if ly > y + h - px(90) then break end
  end
  local bw, bh = px(200), px(48)
  local by = y + h - bh - px(22)
  local function button(label, bx, yes)
    local hot = false
    local mx, my = sys.mouse()
    hot = mx >= bx and my >= by and mx < bx + bw and my < by + bh
    if yes then
      style.primary(bx, by, bw, bh, lang.upper(label), nil, { hot = hot, size = 18 })
    else
      style.button(bx, by, bw, bh, lang.upper(label), { hot = hot, size = 15 })
    end
    dl_buttons[#dl_buttons + 1] = { x = bx, y = by, w = bw, h = bh, yes = yes }
    ui.region(yes and "dl:yes" or "dl:no", bx, by, bw, bh)
  end
  if d.yes ~= "" then button(d.yes, x + w / 2 - bw - px(12), true) end
  if d.no ~= "" then button(d.no, d.yes ~= "" and x + w / 2 + px(12) or x + (w - bw) / 2, false) end
  return true
end

-- ---- the frame ----

-- The widgets that take a press and that no part of the frame drew (a layer's rare button): a row in the footer, so
-- that none is lost; the game's invisible hot areas only get their place (they show nothing in the game either).
local function leftovers(page, safe, footer_h)
  local y = scr.h - footer_h + px(10)
  local h = footer_h - px(20)
  local x = safe.x + safe.w * 0.32
  local right = safe.x + safe.w * 0.7
  local n = 0
  for _, c in ipairs(page.controls) do
    if kit.interactive(c) and c.state ~= "disabled" and not kit.drawn[c.id] then
      if generic.invisible(c) then
        kit.hit({ key = kit.key_of(c), x = safe.x + n * 2, y = scr.h - 3, w = 2, h = 2, id = c.id, nav = false, act = function() kit.press(c) end })
        n = n + 1
      else
        local label = c.type == "button" and generic.button_label(c) or kit.label_of(c)
        if label == "" then label = lang.t("btn.more", "More") end
        local bw = math.min(px(180), gfx.measure(F.medium, fs(12), label) + px(20))
        if x + bw > right then x = safe.x + safe.w * 0.32 y = y - h - px(6) end
        if c.type == "button" or c.type == "toggle" then
          kit.button(c, x, y, bw, h, { label = label, size = 12 })
        else
          kit.widget(c, x, y, bw * 1.6, h, {})
          bw = bw * 1.6
        end
        x = x + bw + px(8)
      end
    end
  end
end

function on_frame(dt)
  local page = ui.page()
  if not page then return end
  data.frame(dt)
  for _, m in ipairs(modules) do
    if m.frame then m.frame() end
  end
  page = ui.page() or page
  kit.begin(page.name)
  local safe = scr.safe
  -- the carbon over the whole screen (the décor goes on over the sides); the interface keeps to the safe zone
  style.backdrop(0, 0, scr.w, scr.h)
  style.vignette(0, 0, scr.w, scr.h)
  if safe.x > 0 then
    gfx.rect(safe.x - 1, 0, 1, scr.h, "#FFFFFF0A")
    gfx.rect(safe.x + safe.w, 0, 1, scr.h, "#FFFFFF0A")
  end
  local under = ui.under()
  local base = under or page
  local kind = chrome.kind(base)
  local l = layout_of(base)
  kit.inert = under ~= nil
  local top
  if l and l.header then
    top = l.header(base, safe)
  elseif kind == "session" then
    top = chrome.session_header(base, safe.x, safe.w)
  else
    top = header(base, safe.x, safe.w)
  end
  local bottom = footer(safe.x, safe.w, l and l.keys and l.keys(base), l and l.status and l.status(base))
  local body = { x = safe.x + px(20), y = top + px(18), w = safe.w - px(40), h = scr.h - top - bottom - px(36) }
  if kind == "rail" and not (l and l.own_rail) then
    if scr.class == "stacked" then
      local hh = chrome.rail_strip(base, body)
      body.y, body.h = body.y + hh, body.h - hh
    else
      local rw = chrome.rail(base, body)
      body.x, body.w = body.x + rw, body.w - rw
    end
  end
  -- a session's page whose layout has no "Drive": the layer's DRIVE (APP_BUTTON_TOREALTIME) at the foot, the station's
  -- primary button
  local drive = nil
  if kind == "session" and not (l and l.draws_drive) then
    drive = chrome.by_kind(base, "APP_BUTTON_TOREALTIME")
    if drive then body.h = body.h - px(66) end
  end
  env.body = body
  kit.inert = false
  local function draw(p, is_under)
    kit.inert = is_under
    local lay = layout_of(p)
    if lay then
      lay.draw(p, body, is_under)
    elseif card_page(p) then
      draw_dialog(p, body, true)
    else
      local opts = { layer = chrome.kind(p) == "plain" }
      local box = generic.content_box(p, opts)
      local a = generic.fit_box(box, body.x, body.y, body.w, body.h, 1.5 * scr.s)
      generic.draw_page(p, a, is_under, opts)
    end
    kit.inert = false
  end
  if drive then
    kit.inert = under ~= nil
    local dw = math.min(px(380), body.w * 0.45)
    kit.button(drive, body.x + body.w - dw, body.y + body.h + px(14), dw, px(52),
      { primary = true, label = lang.t("drive", "Drive"), key = lang.upper(lang.t("key.enter", "Enter")) })
    kit.inert = false
  end
  if under then
    draw(under, true)
    draw_dialog(page, body)
  else
    draw(page, false)
  end
  leftovers(page, safe, bottom)
  download_box()
end

function on_input(ev)
  if #dl_buttons > 0 then
    if ev.type == "down" then
      for _, b in ipairs(dl_buttons) do
        if ev.x >= b.x and ev.x < b.x + b.w and ev.y >= b.y and ev.y < b.y + b.h then
          ui.download_answer(b.yes)
          return true
        end
      end
    end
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
  local l = not ui.under() and layout_of(page)
  if l and l.input and l.input(ev, page) then return true end
  return kit.input(ev)
end

-- ---- the loading screen: the track's picture in the station's monitor, its name, the bar ----

function on_loading(f)
  local safe = scr.safe
  style.backdrop(0, 0, scr.w, scr.h)
  style.vignette(0, 0, scr.w, scr.h)
  local h = px(56)
  style.brushed(0, 0, scr.w, h)
  local tz = fs(22)
  local tx = safe.x + px(24)
  local ty = (h - style.line_h(F.black, tz)) / 2
  local w1 = gfx.text(F.black, tz, tx, ty, "OPEN", C.text)
  local w2 = gfx.text(F.black, tz, tx + w1, ty, "·", C.accent)
  gfx.text(F.black, tz, tx + w1 + w2, ty, "rFACTOR", C.text)
  local track = game.track()
  local name = track and track.name or ""
  local pw = math.min(safe.w - px(80), (scr.h - h - px(260)) * 16 / 9)
  local ph = pw * 9 / 16
  local x, y = safe.x + (safe.w - pw) / 2, h + px(40)
  style.panel(x - px(10), y - px(10), pw + px(20), ph + px(20), { shadow = true })
  gfx.rect(x, y, pw, ph, "#000000")
  gfx.loading_picture(x, y, pw, ph, "cover")
  gfx.gradient(x, y + ph * 0.6, pw, ph * 0.4, "#00000000", "#000000C0", true)
  style.caption(x + px(20), y + ph - px(70), lang.t("loading", "Loading"), C.accent, 12)
  local nz = style.fit_size(F.black, fs(40), name, pw - px(40))
  gfx.text(F.black, nz, x + px(20), y + ph - px(52), name, C.text)
  -- the bar: a data channel filling, its ticks, its per cent
  local by = y + ph + px(36)
  style.well(x, by, pw, px(18))
  for i = 1, 19 do gfx.rect(x + pw * i / 20, by + px(4), 1, px(10), C.grid) end
  if f > 0 then
    gfx.gradient(x + 2, by + 2, (pw - 4) * f, px(18) - 4, "#00C2FF40", C.accent, false)
    gfx.rect(x + 2 + (pw - 4) * f - px(2), by + 2, px(2), px(18) - 4, "#FFFFFF")
  end
  local mz = fs(13)
  gfx.text(F.mono_m, mz, x + pw, by + px(26), string.format("%d %%", math.floor(f * 100 + 0.5)), C.text, "right")
  local series = game.series()
  if series and series.name ~= "" then gfx.text(F.mono_m, mz, x, by + px(26), lang.upper(series.name), C.label) end
end
