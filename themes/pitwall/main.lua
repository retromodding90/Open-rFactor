-- Pit Wall (design A), the example theme of Open-rFactor's menu themes (docs/MODDING_THEMES.md).
-- The menus, the monitor and the loading screen: the pages Pit Wall lays out itself (pages/*.lua) and every other page
-- of the game in its generic layout (generic.lua), all in its style (style.lua), at any size of the screen.
local style = require("style")
local generic = require("generic")

local C, F = style.color, style.font
local scr = sys.screen()
local s = scr.s
local layouts = {}      -- page name -> its own layout (pages/*.lua)
local layout_input = nil -- the input of the layout drawn this frame

generic.init(style)
generic.resize(scr)

-- A layout of Pit Wall's own for a page: draw(page, area) and input(ev, page) (pages/*.lua).
local function own(name, module)
  layouts[name] = module
end

function on_load()
  local ok, main_menu = pcall(require, "pages.main_menu")
  if ok and main_menu then
    main_menu.init(style, generic)
    own("MAIN MENU", main_menu)
  elseif not ok then
    sys.log("pages.main_menu: " .. tostring(main_menu))
  end
  local okm, monitor = pcall(require, "pages.monitor")
  if okm and monitor then
    monitor.init(style, generic)
    monitor.full = true -- its own bars at the top and the bottom
    own("MONITORPAGE", monitor)
  elseif not okm then
    sys.log("pages.monitor: " .. tostring(monitor))
  end
end

function on_resize(screen)
  scr = screen
  s = screen.s
  sys.log(string.format("resize: %d x %d, %s, s %.3f", screen.w, screen.h, screen.class, screen.s))
  generic.resize(screen)
  for _, l in pairs(layouts) do
    if l.resize then l.resize(screen) end
  end
end

function on_language(file)
  sys.log("language: the theme's texts are " .. file)
end

function on_screen(kind, page)
  generic.reset_focus()
end

-- ---- the frame: header, the page, footer ----

local function px(v)
  return style.px(s, v)
end

-- The header's own buttons (back, series, settings, quit): {x, y, w, h, act}.
local head_buttons = {}
local head_hover = nil

local function head_button(x, y, w, h, act, draw)
  head_buttons[#head_buttons + 1] = { x = x, y = y, w = w, h = h, act = act }
  local hot = head_hover == #head_buttons
  gfx.rect(x, y, w, h, hot and C.hover or C.field)
  style.frame(x, y, w, h, C.line)
  draw(x, y, w, h)
end

-- The header (design A's): OPEN rFACTOR, the series (the main menu) or the way back, the page's title, the profile and
-- its credits, the settings and the quit buttons.
local function header(page, x, w)
  local h = px(64)
  head_buttons = {}
  gfx.rect(0, 0, scr.w, h, C.panel2)
  gfx.rect(0, h - 1, scr.w, 1, C.line)
  local fs = px(26)
  local tx = x + px(32)
  local w1 = gfx.text(F.cond_b, fs, tx, (h - fs * 1.2) / 2, "OPEN ", C.text)
  local w2 = gfx.text(F.cond_b, fs, tx + w1, (h - fs * 1.2) / 2, "rFACTOR", C.accent)
  local title = lang.upper(generic.title_of(page))
  local ts = px(20)
  local tl = tx + w1 + w2 + px(28)
  local bs = px(40)
  local by = (h - bs) / 2
  if page.name == "MAIN MENU" then
    -- the series: its page (the profile's racing series)
    local series = game.series()
    local label = lang.upper(lang.t("series", "Series"))
    local name = series and series.name or ""
    local lw = gfx.measure(F.body, px(12), label)
    local nw = math.min(gfx.measure(F.semi, px(15), name), px(320))
    local bw = lw + nw + px(58)
    head_button(tl, by, bw, bs, function() ui.open("PROFILE_RACING_SERIES") end, function(bx, byy, bww, bhh)
      style.cut(bx, byy, bww, bhh, C.field, px(10), 0, 0, 0)
      gfx.text(F.body, px(12), bx + px(16), byy + px(12), label, C.muted)
      gfx.text(F.semi, px(15), bx + px(26) + lw, byy + px(10), gfx.fit(F.semi, px(15), name, nw), C.text)
      gfx.poly({ bx + bww - px(22), byy + px(16), bx + bww - px(12), byy + px(16), bx + bww - px(17), byy + px(23) }, C.muted)
    end)
    tl = tl + bw + px(20)
  elseif not page.modal then
    head_button(tl, by, bs, bs, function() ui.back() end, function(bx, byy, bww, bhh)
      gfx.poly({ bx + px(24), byy + px(12), bx + px(24), byy + px(28), bx + px(14), byy + px(20) }, C.text)
    end)
    tl = tl + bs + px(20)
  end
  local prof = game.profile()
  local right = x + w - px(32)
  -- settings and quit, at the right
  -- the page's EXIT button (the main menu's) is this one: its press is the game's (EXIT GAME, and there the end)
  local exit_c = nil
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_BUTTON_EXITGAME" then exit_c = c end
  end
  if exit_c then ui.region(exit_c.id, right - bs, by, bs, bs) end
  head_button(right - bs, by, bs, bs, function() if exit_c then ui.press(exit_c.id) else ui.exit() end end, function(bx, byy)
    gfx.line(bx + px(13), byy + px(13), bx + px(27), byy + px(27), px(2), C.text)
    gfx.line(bx + px(27), byy + px(13), bx + px(13), byy + px(27), px(2), C.text)
  end)
  head_button(right - 2 * bs - px(12), by, bs, bs, function() ui.open("BASIC PAGE") end, function(bx, byy)
    -- a gear: a ring and its teeth
    for k = 0, 7 do
      local a = k * math.pi / 4
      gfx.line(bx + px(20) + math.cos(a) * px(7), byy + px(20) + math.sin(a) * px(7), bx + px(20) + math.cos(a) * px(11),
        byy + px(20) + math.sin(a) * px(11), px(2), C.text)
    end
    style.frame(bx + px(15), byy + px(15), px(10), px(10), C.text, px(2))
  end)
  right = right - 2 * bs - px(32)
  local pw = 0
  if prof and prof.name ~= "" then
    local ns = px(15)
    pw = math.max(gfx.measure(F.semi, ns, prof.name), gfx.measure(F.mono, px(13), prof.money_text .. " cr"))
    gfx.text(F.semi, ns, right - pw, px(12), prof.name, C.text, "right", pw)
    gfx.text(F.mono, px(13), right - pw, px(34), prof.money_text .. " cr", C.muted, "right", pw)
  end
  if page.name ~= "MAIN MENU" then
    gfx.text(F.cond, ts, tl, (h - ts * 1.2) / 2, gfx.fit(F.cond, ts, title, right - pw - px(24) - tl), C.muted)
  end
  return h
end

-- The footer: the keys, the game's message line, the version.
local function footer(x, w)
  local h = px(40)
  local y = scr.h - h
  gfx.rect(0, y, scr.w, h, C.panel2)
  gfx.rect(0, y, scr.w, 1, C.line)
  local fs = px(13)
  local msg = ui.message()
  local ty = y + (h - fs * 1.25) / 2
  -- the game's band of messages (a button of the main menu's layer without an action) is this footer
  local page = ui.page()
  for _, c in ipairs(page and page.controls or {}) do
    if c.kind == "GENERIC_BUTTON_NORMAL" and c.layer and #c.targets == 0 and #c.codes == 0 and (c.caption or "") == "" then
      ui.region(c.id, x, y, w * 0.7, h)
    end
  end
  if msg and msg ~= "" then
    gfx.text(F.medium, fs, x + px(32), ty, gfx.fit(F.medium, fs, msg, w * 0.7), C.warn)
  else
    local tx = x + px(32)
    tx = tx + gfx.text(F.body, fs, tx, ty, lang.t("key.enter", "Enter · OK"), C.muted) + px(28)
    tx = tx + gfx.text(F.body, fs, tx, ty, lang.t("key.escape", "Esc · Back"), C.muted) + px(28)
  end
  gfx.text(F.mono, fs, x + w - px(32), ty, "rFactor 1.255 · Open-rFactor", C.muted, "right")
  return h
end

-- The port's box of the files a server asks for (ui.download): its text and its two answers.
local dl_buttons = {}
local function download_box()
  local d = ui.download()
  dl_buttons = {}
  if not d then return false end
  local safe = scr.safe
  local w, h = math.min(safe.w - px(40), px(760)), px(420)
  local x, y = safe.x + (safe.w - w) / 2, (scr.h - h) / 2
  gfx.rect(0, 0, scr.w, scr.h, "#000000B0")
  style.cut(x, y, w, h, C.card, 0, px(18), 0, 0)
  style.frame(x, y, w, h, C.accent)
  local fs = px(15)
  local ly = y + px(20)
  for line in (d.text .. "\n"):gmatch("(.-)\n") do
    gfx.text(F.medium, fs, x + px(24), ly, gfx.fit(F.medium, fs, line, w - px(48)), ly == y + px(20) and C.text or C.text2)
    ly = ly + fs * 1.4
    if ly > y + h - px(80) then break end
  end
  local bw, bh = px(180), px(44)
  local by = y + h - bh - px(20)
  local function button(label, bx, yes)
    gfx.rect(bx, by, bw, bh, yes and C.accent or C.field)
    gfx.text(F.cond_b, px(20), bx, by + (bh - px(20) * 1.2) / 2, lang.upper(lang.tr(label)), yes and C.accent_dark or C.text, "center", bw)
    dl_buttons[#dl_buttons + 1] = { x = bx, y = by, w = bw, h = bh, yes = yes }
    ui.region(yes and "dl:yes" or "dl:no", bx, by, bw, bh)
  end
  if d.yes ~= "" then button(d.yes, x + w / 2 - bw - px(12), true) end
  if d.no ~= "" then button(d.no, d.yes ~= "" and x + w / 2 + px(12) or x + (w - bw) / 2, false) end
  return true
end

-- A page whose layout draws the whole screen (its own bars): the monitor.
local function full_layout(page)
  local l = layouts[page.name]
  return l and l.full and not ui.under() and l or nil
end

function on_frame(dt)
  local page = ui.page()
  if not page then return end
  -- a layout's work that goes on over other pages (the main menu's launch: its circuit page, then LOAD CIRCUIT)
  for _, l in pairs(layouts) do
    if l.tick then l.tick(page) end
  end
  local fl = full_layout(page)
  if fl then
    head_buttons = {}
    layout_input = fl.input
    fl.draw(page, nil, false)
    download_box()
    return
  end
  local safe = scr.safe
  -- the décor continues over the whole screen; the interface keeps to the safe zone
  gfx.rect(0, 0, scr.w, scr.h, C.bg)
  if safe.x > 0 then
    gfx.gradient(0, 0, safe.x, scr.h, C.bg, "#15171A", false)
    gfx.gradient(safe.x + safe.w, 0, scr.w - safe.x - safe.w, scr.h, "#15171A", C.bg, false)
  end
  local under = ui.under()
  local shown = under or page
  local top = header(shown, safe.x, safe.w)
  local bottom = footer(safe.x, safe.w)
  local body = { x = safe.x, y = top, w = safe.w, h = scr.h - top - bottom }
  layout_input = nil
  local function draw(p, is_under)
    local l = layouts[p.name]
    if l then
      l.draw(p, body, is_under)
      if not is_under then layout_input = l.input end
    else
      local a = generic.area(body.x + px(12), body.y + px(8), body.w - px(24), body.h - px(16))
      if p.modal and not is_under then
        -- a dialog: a card behind its widgets
        local x0, y0, x1, y1 = 800, 600, 0, 0
        for _, c in ipairs(p.controls) do
          if not c.layer and c.type ~= "picture" then
            x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
            x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
          end
        end
        if x1 > x0 then
          local m = 16
          style.cut(a.x + (x0 - m) * a.k, a.y + (y0 - m) * a.k, (x1 - x0 + 2 * m) * a.k, (y1 - y0 + 2 * m) * a.k, C.card, 0, px(18), 0, 0)
          style.frame(a.x + (x0 - m) * a.k, a.y + (y0 - m) * a.k, (x1 - x0 + 2 * m) * a.k, (y1 - y0 + 2 * m) * a.k, C.accent)
        end
      end
      generic.draw_page(p, a, is_under)
    end
  end
  if under then draw(under, true) end
  draw(page, false)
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
  if ev.type == "move" then
    head_hover = nil
    for i, b in ipairs(head_buttons) do
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then head_hover = i end
    end
  elseif ev.type == "down" and ev.button == "left" then
    for _, b in ipairs(head_buttons) do
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then
        b.act()
        return true
      end
    end
  end
  if layout_input and layout_input(ev, page) then return true end
  return generic.input(ev, page)
end

-- The loading screen: the track's picture behind, its name, the bar in the accent.
function on_loading(f)
  gfx.rect(0, 0, scr.w, scr.h, C.bg)
  gfx.loading_picture(0, 0, scr.w, scr.h, "cover")
  gfx.gradient(0, scr.h * 0.45, scr.w, scr.h * 0.55, "#0E0F1100", "#0E0F11F0", true)
  local safe = scr.safe
  local x, w = safe.x + px(48), safe.w - px(96)
  local y = scr.h - px(120)
  local track = game.track()
  gfx.text(F.body, px(13), x, y - px(64), lang.upper(lang.t("loading", "Loading")), C.muted)
  gfx.text(F.cond_b, px(40), x, y - px(46), lang.upper(track and track.name or ""), C.text)
  gfx.rect(x, y, w, px(6), C.line)
  gfx.rect(x, y, w * f, px(6), C.accent)
  gfx.text(F.mono, px(13), x + w, y + px(14), string.format("%d %%", math.floor(f * 100 + 0.5)), C.muted, "right")
end
