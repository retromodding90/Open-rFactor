-- Timing Board (design C), a menu theme of Open-rFactor (docs/MODDING_THEMES.md): the menus, the monitor and the
-- loading screen as a race control's timing wall. Black tiles with hairline borders, an amber accent, every figure in a
-- monospaced face. The pages it lays out itself are in pages/*.lua; every other page of the game is drawn by its
-- generic layout (generic.lua), its dialogs by dialog.lua, all with the board's widgets (widgets.lua).
local st = require("style")
local W = require("widgets")
local generic = require("generic")
local chrome = require("chrome")
local dialog = require("dialog")
local timing = require("timing")

local C, F = st.color, st.font
local scr = sys.screen()
local layouts = {}       -- page name -> its own layout (pages/*.lua): draw(page, body), resize(screen)
local modules = {}       -- the layouts' modules, each once
local board = nil         -- the board layout (pages/board.lua): every other page that is not a dialog

local function px(v) return st.px(v) end

local function resize_all(screen)
  scr = screen
  st.set_screen(screen)
  chrome.resize(screen)
  dialog.resize(screen)
  for _, m in ipairs(modules) do
    if m.resize then m.resize(screen) end
  end
end

W.init(st)
generic.init(st, W)
chrome.init(st, W)
dialog.init(st, W, generic, chrome)
timing.init(st, chrome)
resize_all(scr)

-- A layout module of the theme for its pages (pages/<file>.lua: its PAGES, init, draw, resize).
local function use(file)
  if not sys.read("pages/" .. file .. ".lua") then return end
  local ok, m = pcall(require, "pages." .. file)
  if not ok then
    sys.log("pages." .. file .. ": " .. tostring(m))
    return
  end
  m.init({ style = st, widgets = W, generic = generic, chrome = chrome, timing = timing })
  modules[#modules + 1] = m
  if m.resize then m.resize(scr) end
  for _, name in ipairs(m.PAGES or {}) do layouts[name] = m end
  return m
end

function on_load()
  for _, f in ipairs({ "main_menu", "monitor", "results", "exit", "board" }) do
    local m = use(f)
    if f == "board" then board = m end
  end
end

function on_resize(screen)
  resize_all(screen)
end

function on_screen(kind, page)
  W.reset()
end

function on_language(file)
  -- the texts are read again by the program; the layouts measure every frame
end

-- ---- the décor: the wall behind the interface (and on the sides of a very wide screen, the side screens) ----

local function decor()
  gfx.rect(0, 0, scr.w, scr.h, C.bg)
  local safe = scr.safe
  if safe.x > 0 then
    -- the timing wall goes on over the sides: its columns' hairlines and dim figures
    local step = px(48)
    for _, side in ipairs({ { 0, safe.x }, { safe.x + safe.w, scr.w - safe.x - safe.w } }) do
      local x0, w0 = side[1], side[2]
      if w0 > 0 then
        gfx.rect(x0, 0, w0, scr.h, "#07090A")
        local cols = math.floor(w0 / (step * 3))
        for k = 0, cols do
          gfx.rect(x0 + k * step * 3 + step, 0, 1, scr.h, "#0E1114")
        end
        local rows = math.floor(scr.h / step)
        for r = 0, rows do
          gfx.rect(x0, r * step, w0, 1, "#0B0D10")
        end
      end
    end
    gfx.rect(safe.x - 1, 0, 1, scr.h, C.line)
    gfx.rect(safe.x + safe.w, 0, 1, scr.h, C.line)
  end
end

-- ---- the frame ----

function on_frame(dt)
  local page = ui.page()
  if not page then return end
  W.begin_frame()
  timing.frame(dt)
  decor()
  local under = ui.under()
  local shown = under or page
  local safe = scr.safe
  local function draw(p, is_under)
    local l = layouts[p.name]
    if not l and board and board.wants(p) then l = board end
    if l and l.full and l.full(p) then
      -- a layout that draws the whole screen (the monitor)
      l.draw(p, { x = safe.x, y = 0, w = safe.w, h = scr.h }, is_under)
      if is_under then gfx.rect(0, 0, scr.w, scr.h, "#000000A8") end
      return
    end
    local top = chrome.header(p, safe.x, safe.w, (not l) and chrome.title_of(p) or nil)
    top = top + px(6)
    top = top + chrome.index(p, safe.x, top, safe.w)
    local bottom = chrome.footer(p, safe.x, safe.w)
    local body = { x = safe.x + px(32), y = top + px(8), w = safe.w - px(64), h = scr.h - top - bottom - px(16) }
    if l then
      l.draw(p, body, is_under)
      if is_under then gfx.rect(0, 0, scr.w, scr.h, "#000000A8") end
    else
      generic.draw_page(p, generic.area(body.x, body.y, body.w, body.h), is_under)
    end
  end
  if under then
    draw(under, true)
    dialog.draw(page)
  elseif page.modal then
    -- a dialog shown alone (nothing under it): the frame, then its card
    chrome.header(page, safe.x, safe.w, nil)
    chrome.footer(page, safe.x, safe.w)
    dialog.draw(page)
  else
    draw(page, false)
  end
  dialog.download()
  W.end_frame()
  for _, m in ipairs(modules) do
    if m.tick then m.tick(page) end
  end
end

function on_input(ev)
  return W.input(ev)
end

-- ---- the loading screen: the track's picture, its name, the progress as the board's bar ----

function on_loading(f)
  gfx.rect(0, 0, scr.w, scr.h, C.bg)
  local safe = scr.safe
  local x, w = safe.x + px(32), safe.w - px(64)
  local ph = scr.h - px(200)
  gfx.loading_picture(x, px(24), w, ph, "contain")
  st.frame(x, px(24), w, ph, C.line)
  local y = scr.h - px(160)
  local track = game.track()
  local series = game.series()
  st.label(x, y, lang.t("loading", "Loading"), 13)
  gfx.text(F.head, st.fs(40), x, y + px(18), lang.upper(track and track.name or ""), C.text)
  if series and series.name then
    gfx.text(F.mono, st.fs(14), x + w, y + px(4), lang.upper(series.name), C.accent, "right")
  end
  local by = scr.h - px(64)
  -- the bar as 50 segments of the timing board
  local n = 50
  local gap = math.max(1, px(3))
  local sw = (w - gap * (n - 1)) / n
  local lit = math.floor(f * n + 0.5)
  for i = 0, n - 1 do
    gfx.rect(x + i * (sw + gap), by, sw, px(14), i < lit and C.accent or C.row)
  end
  gfx.text(F.mono_s, st.fs(16), x + w, by - px(28), string.format("%3d %%", math.floor(f * 100 + 0.5)), C.text, "right")
end
