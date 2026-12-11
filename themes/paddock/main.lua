-- Paddock (design B), a menu theme of Open-rFactor (docs/MODDING_THEMES.md): a bright TV studio. Every page of the game
-- in its style: the pages it lays out itself (pages/*.lua: the home page, the monitor and the results, the car, the exit),
-- the studio's layout for the others (studio.lua: the page's own widgets as cards, rows and tabs), the 800 x 600 places
-- of generic.lua where a page needs them, and the broadcast's graphics (broadcast.lua). The frame (chrome.lua) is the
-- studio's header in the menus and the session's bar on the track.
local style = require("style")
local W = require("widgets")
local B = require("broadcast")
local chrome = require("chrome")
local studio = require("studio")
local generic = require("generic")

local C, F = style.color, style.font
local scr = sys.screen()

W.init(style)
B.init(style)
chrome.init(style, W, B)
studio.init(style, W, B)
generic.init(style, W)

local layouts = {}       -- page name -> a module of pages/ (draw(page, body, consumed, ctx))
local generic_pages = {} -- page name -> true: kept at its own places (generic.lua)
local last_page = nil

local function px(v) return style.px(v) end
local function sz(v) return style.sz(v) end

local function resize(screen)
  scr = screen
  style.resize(screen)
  for _, m in ipairs({ B, chrome, studio, generic }) do m.resize(screen) end
  for _, l in pairs(layouts) do
    if l.resize then l.resize(screen) end
  end
end
resize(scr)

-- The layer families: the menus (the studio's header), a session (the session's bar), the replay studio, none.
local SESSION_LAYERS = { ["QUICKRACE LAYER"] = true, ["ADVANCED GARAGE LAYER"] = true, ["BASIC GARAGE LAYER"] = true,
                         ["CONTROLS_IN_GAME"] = true, ["MPCLIENT"] = true, ["MPHOST"] = true }

local function own(module, names)
  module.init(style, W, B, chrome, studio, generic)
  if module.resize then module.resize(scr) end
  for _, n in ipairs(names) do layouts[n] = module end
end

function on_load()
  own(require("pages.home"), { "MAIN MENU" })
  own(require("pages.monitor"), { "MONITORPAGE", "MONITORPAGEIRC", "MONITOR MAXIMIZED", "MONITOR MAXIMIZED IRC", "POST RACE MONITOR",
    "CHAT_EXPANDED" })
  own(require("pages.exit"), { "EXIT GAME" })
  own(require("pages.replay"), { "REPLAY_FULLSCREEN" })
  own(require("pages.replaystudio"), { "REPLAY STUDIO PAGE", "RPLAY STUDIO 2", "REPLAY STUDIO MAXIMIZED" })
  -- the fonts must write the eight languages' letters (Czech: Latin Extended-A)
  for _, f in ipairs({ F.body, F.semi, F.bold, F.display }) do
    if not gfx.has(f, "ČčŘřŮůĚěŠšŽžÄÖÜßÉÈÊÀÇÑÃÕ") then sys.log("a font lacks letters of the game's languages: " .. f) end
  end
end

function on_resize(screen)
  resize(screen)
end

function on_screen(kind, page)
  W.reset()
end

-- ---- the frame ----

-- The studio's backdrop: the floor's grey, and beyond the safe zone (very wide screens, three screens) the studio goes on.
local function backdrop()
  gfx.rect(0, 0, scr.w, scr.h, C.bg)
  local safe = scr.safe
  if safe.x > 0 then
    gfx.gradient(0, 0, safe.x, scr.h, "#DDE2E8", C.bg, false)
    gfx.gradient(safe.x + safe.w, 0, scr.w - safe.x - safe.w, scr.h, C.bg, "#DDE2E8", false)
    -- the studio's light: soft columns on the sides
    local step = sz(160)
    local i = 0
    local x = safe.x - step
    while x > -step do
      gfx.rect(x, 0, sz(2), scr.h, "#FFFFFF80")
      x = x - step
      i = i + 1
    end
    x = safe.x + safe.w + step
    while x < scr.w do
      gfx.rect(x, 0, sz(2), scr.h, "#FFFFFF80")
      x = x + step
    end
  end
end

-- The page's frame and body: returns the body's rectangle.
local function frame(page, consumed, ticker)
  local layer = page.layer
  local top, bottom = 0, 0
  if layer == "BLANK" then
    return { x = 0, y = 0, w = scr.w, h = scr.h }, 0
  end
  if SESSION_LAYERS[layer] then
    top = chrome.session_header(page, consumed, { keep_leave = layouts[page.name] ~= nil and layouts[page.name].keeps_leave })
  elseif layer == "REPLAY STUDIO" then
    top = chrome.replay_header and chrome.replay_header(page, consumed) or 0
  else
    top = chrome.menus_header(page, consumed)
  end
  if layer ~= "REPLAY STUDIO" then
    bottom = chrome.footer(page, consumed, ticker)
  end
  local safe = scr.safe
  return { x = safe.x, y = top, w = safe.w, h = scr.h - top - bottom }, top
end

-- A page in the body: its own layout, the generic places or the studio's layout.
local function draw_page(page, body, consumed)
  local l = layouts[page.name]
  if l then
    l.draw(page, body, consumed)
  elseif generic_pages[page.name] then
    generic.draw(page, body, consumed)
  else
    studio.draw(page, body, consumed)
  end
end

-- A dialog (a page of the POPUPS layer): a card in the middle over the page under it, dimmed.
local dialog = require("pages.dialog")
dialog.init(style, W, B, chrome, studio, generic)

-- The port's box of the files a multiplayer server asks for (ui.download).
local function download_box()
  local d = ui.download()
  if not d then return false end
  local safe = scr.safe
  local w, h = math.min(safe.w - sz(40), sz(760)), math.min(scr.h - sz(40), sz(440))
  local x, y = safe.x + (safe.w - w) / 2, (scr.h - h) / 2
  gfx.rect(0, 0, scr.w, scr.h, C.shade)
  style.card(x, y, w, h, sz(14), C.surface, C.line)
  gfx.rect(x + sz(14), y, w - sz(28), sz(4), C.accent)
  local fs = px(15)
  local lines = {}
  for line in (d.text .. "\n"):gmatch("(.-)\n") do lines[#lines + 1] = line end
  local ly = y + sz(24)
  for i, line in ipairs(lines) do
    local font = i == 1 and F.bold or F.body
    gfx.text(font, fs, x + sz(28), ly, gfx.fit(font, fs, line, w - sz(56)), i == 1 and C.ink or C.muted)
    ly = ly + style.lh(font, fs) + sz(2)
    if ly > y + h - sz(90) then break end
  end
  local bw, bh = sz(200), sz(48)
  local by = y + h - bh - sz(24)
  local function button(label, bx, yes)
    local key = yes and "dl.yes" or "dl.no"
    if yes then
      style.round(bx, by, bw, bh, sz(10), W.is_hover(key) and C.accent_hover or C.accent)
    else
      style.card(bx, by, bw, bh, sz(10), W.is_hover(key) and "#E8EDF3" or C.soft, C.line)
    end
    style.text_in(F.bold, px(16), bx, by, bw, bh, label, yes and C.on_dark or C.ink, "center")
    W.hot(key, bx, by, bw, bh, function() ui.download_answer(yes) end)
    ui.region(yes and "dl:yes" or "dl:no", bx, by, bw, bh)
    if W.is_focus(key) then W.focus_ring(bx, by, bw, bh, sz(10)) end
  end
  if d.yes ~= "" then button(d.yes, x + w - sz(28) - bw, true) end
  if d.no ~= "" then button(d.no, d.yes ~= "" and (x + w - sz(28) - 2 * bw - sz(12)) or (x + w - sz(28) - bw), false) end
  return true
end

local download_open = false

function on_frame(dt)
  local page = ui.page()
  if not page then return end
  W.begin_frame()
  if page.name ~= last_page then
    last_page = page.name
    W.reset()
  end
  backdrop()
  local under = ui.under()
  local shown = under or page
  local consumed = {}
  local ticker
  local sess = game.session()
  if sess and sess.active and SESSION_LAYERS[shown.layer] then
    ticker = B.session_items(game.standings())
  else
    ticker = B.menu_items()
  end
  if under then
    -- the page under the dialog: drawn as it is, nothing of it pressed
    W.set_passive(true)
    local ucons = {}
    local body = frame(under, ucons, ticker)
    draw_page(under, body, ucons)
    W.set_passive(false)
    gfx.rect(0, 0, scr.w, scr.h, C.shade)
    dialog.draw(page, consumed)
  elseif page.modal then
    local body = frame(page, consumed, ticker)
    gfx.rect(0, 0, scr.w, scr.h, C.shade)
    dialog.draw(page, consumed)
  else
    local body = frame(page, consumed, ticker)
    draw_page(page, body, consumed)
  end
  download_open = download_box()
  W.end_frame()
  -- the layouts' steps that go on over frames (the home page's launch)
  for _, l in pairs(layouts) do
    if l.tick then l.tick(page) end
  end
end

function on_input(ev)
  local page = ui.page()
  if not page then return false end
  if download_open then
    if ev.type == "pad" and (ev.button == "circle" or ev.button == "start") then
      ui.download_answer(ev.button == "start")
      return true
    end
    if ev.type == "key" and (ev.key == "enter" or ev.key == "escape") then
      ui.download_answer(ev.key == "enter")
      return true
    end
    W.input(ev, page)
    return ev.type ~= "move"
  end
  return W.input(ev, page)
end

-- The loading screen: the broadcast's "up next" slate over the track's picture.
function on_loading(f)
  require("pages.loading").draw(style, B, scr, f)
end
