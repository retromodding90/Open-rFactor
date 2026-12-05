-- Desk's own programs, beside the game's page: the notes (the run's best laps, the player's own lines), the getting
-- started note, and at the monitor the timing spreadsheet, the live view and the race console. They read only what the
-- interface gives (game.*, the page's widgets) and act only through it.
local st = require("style")
local hot = require("hot")
local wm = require("wm")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local layout = require("layout")
local persist = require("persist")
local apps = {}

-- A window at its place of the layout, else at the place the player gave it (kept by the theme's store).
local function place(w, name)
  w.x, w.y, w.w, w.h = layout.get(name)
  local x, y, ww, hh = persist.window(w, wm.area)
  if x then w.x, w.y, w.w, w.h = x, y, ww, hh end
end

apps.ctx = nil
local sheet = require("apps.sheet")
local console = require("apps.console")
local player = require("apps.player")
local notes = require("apps.notes")
local tips = require("apps.tips")
local map = require("apps.map")

-- The monitor's programs exist in a session and on the monitor's pages.
local MONITOR_PAGES = { MONITORPAGE = true }

local function monitor_scene(ctx)
  return ctx.session or MONITOR_PAGES[ctx.page.name]
end

-- The windows of the theme's programs: {key, module, title, icon, tint, place name, menus or session}
local DEFS = {
  { key = "notes", mod = notes, place = "notes", scene = "any" },
  { key = "tips", mod = tips, place = "tips", scene = "menus" },
  { key = "sheet", mod = sheet, place = "sheet", scene = "monitor" },
  { key = "player", mod = player, place = "player", scene = "monitor" },
  { key = "console", mod = console, place = "console", scene = "monitor" },
  { key = "map", mod = map, place = "map", scene = "monitor", start_min = true },
}

local function wanted(def, ctx)
  if def.scene == "any" then return true end
  if def.scene == "menus" then return not ctx.session end
  return monitor_scene(ctx)
end

local function make(def, ctx)
  local m = def.mod
  local w = wm.ensure(def.key, {
    title = m.title(ctx), icon = m.icon, icon_bg = m.icon_bg or "#6B7A8C", tint = m.tint or "gray", can_min = true,
    can_max = m.can_max ~= false, can_close = true, bg = m.bg, below = true,
    place = function() return layout.get(def.place) end,
    draw = function(win, x, y, ww, hh, active) m.draw(apps.ctx, win, x, y, ww, hh, active) end,
    on_close = function(win) win.min = true win.closed = true end,
  })
  return w
end

-- A new scene (the menus, a session): the programs it has, at their places.
function apps.scene(ctx)
  for _, def in ipairs(DEFS) do
    if wanted(def, ctx) then
      local w = make(def, ctx)
      place(w, def.place)
      w.max = false
      w.closed = false
      w.min = false
      if def.key == "console" and layout.r.console_min then w.min = true end
      if def.start_min then w.min = true end
      if (def.key == "notes" or def.key == "tips") and not layout.r.side then w.min = true end
      if def.key == "notes" and ctx.session then w.min = true end
    else
      wm.remove(def.key)
    end
  end
end

-- The windows at their places again (a screen of another size).
function apps.place(ctx)
end

-- Another page: at the monitor the four windows tile the desktop; on another page of a session they wait in the taskbar.
function apps.page_changed(ctx)
  for _, def in ipairs(DEFS) do
    local w = wm.get(def.key)
    if w then
      if def.scene == "monitor" then
        if MONITOR_PAGES[ctx.page.name] then
          if not w.closed and not def.start_min then
            w.min = false
            if def.key == "console" and layout.r.console_min then w.min = true end
          end
          place(w, def.place)
          w.max = false
          if not w.min then wm.front(w) end
        else
          w.min = true
        end
      elseif def.key == "notes" or def.key == "tips" then
        -- the notes beside the page in the menus' column (when the screen has it), out of the monitor's tiling
        if MONITOR_PAGES[ctx.page.name] then w.min = true
        elseif not ctx.session and layout.r.side and not w.closed then w.min = false end
      end
    end
  end
  for _, def in ipairs(DEFS) do
    if def.mod.page_changed then def.mod.page_changed(ctx) end
  end
end

-- Every frame: each program's window kept, each one's watch of the game (the console's events, the notes' records).
function apps.ensure(ctx)
  for _, def in ipairs(DEFS) do
    if def.mod.watch then def.mod.watch(ctx) end
    local w = wm.get(def.key)
    if wanted(def, ctx) and not w then
      w = make(def, ctx)
      w.min = true
    elseif w and not wanted(def, ctx) then
      wm.remove(def.key)
      w = nil
    end
    if w then
      w.title = def.mod.title(ctx)
      w.task_label = def.mod.task and def.mod.task(ctx) or w.title
    end
  end
end

-- Every window at its place of the layout again, the places the player gave forgotten.
function apps.tidy()
  local keys = {}
  for _, def in ipairs(DEFS) do keys[#keys + 1] = def.key end
  persist.forget_windows(keys)
  wm.relayout()
end

-- Opens (or brings to the front) a program's window.
function apps.show(key)
  local w = wm.get(key)
  if w then
    w.closed = false
    wm.front(w)
  end
end

-- The programs' icons on the desktop.
function apps.icons(ctx)
  local list = {}
  for _, def in ipairs(DEFS) do
    if wanted(def, ctx) and def.mod.desk_icon then
      local m = def.mod
      list[#list + 1] = { key = "app." .. def.key, label = m.short(ctx), icon = m.icon, bg = m.icon_bg or "#6B7A8C", ok = true,
        act = function() apps.show(def.key) end }
    end
  end
  return list
end

-- The programs in the Start menu.
function apps.menu_items(ctx)
  local items = {}
  for _, def in ipairs(DEFS) do
    if wanted(def, ctx) then
      local m = def.mod
      items[#items + 1] = { label = m.short(ctx), icon = m.icon, icon_bg = m.icon_bg or "#6B7A8C", action = function() apps.show(def.key) end }
    end
  end
  return items
end

-- The page window's menu bar: Game, View, Session, Help.
function apps.menubar(ctx)
  local desk = require("desk")
  local bars = {}
  bars[#bars + 1] = { label = txt.t("mb.game", "Game"), items = function()
    local items = {}
    for _, a in ipairs(desk.actions(ctx)) do
      items[#items + 1] = { label = a.label, icon = a.icon, disabled = not a.ok, action = a.act }
    end
    if ctx.exit then
      items[#items + 1] = { sep = true }
      items[#items + 1] = { label = txt.label(W.label_of(ctx.exit)), icon = "power", action = function() ui.press(ctx.exit.id) end }
    end
    return items
  end }
  bars[#bars + 1] = { label = txt.t("mb.view", "View"), items = function()
    local items = {}
    for _, def in ipairs(DEFS) do
      if wanted(def, ctx) then
        local w = wm.get(def.key)
        items[#items + 1] = { label = def.mod.short(ctx), icon = def.mod.icon, check = w and not w.min or false,
          action = function()
            local ww = wm.get(def.key)
            if ww and not ww.min then ww.min = true else apps.show(def.key) end
          end }
      end
    end
    items[#items + 1] = { sep = true }
    items[#items + 1] = { label = txt.t("start.layout", "Tidy the windows"), icon = "sheet", action = function() apps.tidy() end }
    return items
  end }
  bars[#bars + 1] = { label = txt.t("mb.session", "Session"), items = function()
    local d = desk.drive(ctx)
    local items = { { label = d.label, icon = "flag", bold = true, disabled = not d.ok, action = d.act } }
    for _, c in ipairs(ctx.page.controls) do
      local k = c.kind or ""
      if c.type == "button" and c.state ~= "disabled" and (k == "APP_BUTTON_NEXTSESSION" or k == "APP_BUTTON_FINISHSESSION" or
        k == "APP_BUTTON_BACKTOMAIN" or k == "APP_BUTTON_CIRCUITSELECT") then
        items[#items + 1] = { label = txt.label(W.label_of(c)), icon = "flag", action = function() ui.press(c.id) end }
      end
    end
    return items
  end }
  bars[#bars + 1] = { label = "?", items = function()
    return {
      { label = txt.t("mb.help", "Getting started"), icon = "question", action = function()
        tips.restart()
        local w = wm.get("tips")
        if not w then
          w = make(DEFS[2], ctx)
          w.x, w.y, w.w, w.h = layout.get("tips")
        end
        apps.show("tips")
      end },
      { label = txt.t("mb.about", "About Desk"), icon = "info", action = function() tips.about() apps.show("tips") end },
    }
  end }
  return bars
end

-- The keyboard of the active program (the console's command line, the notes).
function apps.key(ev)
  local act = wm.active()
  if not act then return false end
  if act.key == "console" and console.key then return console.key(ev) end
  if act.key == "notes" and notes.key then return notes.key(ev) end
  return false
end

function apps.language()
  for _, def in ipairs(DEFS) do
    if def.mod.language then def.mod.language() end
  end
end

return apps
