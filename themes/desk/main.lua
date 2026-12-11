-- Desk (theme I): Open-rFactor's menus as a computer desktop of its own: the game's page in a window with its menu
-- bar, tool bar, navigation tree and status bar; desktop icons and a taskbar with a Start menu and a green button that
-- always leads to the track; the theme's own programs beside (notes, tips, the timing spreadsheet, the live view, the
-- race console). Every action goes through the interface (docs/MODDING_THEMES.md); the game's menus stay as they are.
local st = require("style")
local hot = require("hot")
local wm = require("wm")
local W = require("widgets")
local txt = require("txt")
local menu = require("menu")
local desk = require("desk")
local layout = require("layout")
local pagewin = require("pagewin")
local dialog = require("dialog")
local titles = require("titles")
local apps = require("apps")

local scr = sys.screen()
st.setup(scr)

-- A file "dev.txt" in the theme's folder (never shipped): the zones drawn written to log.txt every second, for the
-- theme's own tests (a script presses them where they are, as a player).
local DEV = sys.read("dev.txt") ~= nil

local state = { page = nil, scene = nil, modal = nil, class = nil, frame = 0 }
local ctx = nil          -- the frame's context (the page, its layer's widgets, the scene)
local tip = { key = nil, t = 0 }

-- The desktop's area: the safe zone above the taskbar.
local function desk_area()
  local safe = scr.safe
  return { x = safe.x, y = safe.y, w = safe.w, h = safe.y + safe.h - desk.taskbar_h() - safe.y }
end

local function relayout_all()
  wm.area = desk_area()
  layout.compute(wm.area, 9)
  wm.relayout()
  apps.place(ctx)
end

function on_load()
  -- the pages Desk lays out itself (pages/*.lua): each registers its layouts in pagewin.layouts
  for _, name in ipairs({ "pages.home", "pages.panes", "pages.monitor", "pages.garage", "pages.exit", "pages.results" }) do
    local ok, mod = pcall(require, name)
    if ok and type(mod) == "table" and mod.register then
      mod.register(pagewin.layouts)
    elseif not ok then
      sys.log(name .. ": " .. tostring(mod))
    end
  end
  local ok, sheet = pcall(require, "pages.settings")
  if ok then pagewin.auto = sheet else sys.log("pages.settings: " .. tostring(sheet)) end
  wm.area = desk_area()
  layout.compute(wm.area, 9)
end

function on_resize(screen)
  scr = screen
  st.setup(screen)
  menu.close()
  wm.area = desk_area()
  layout.compute(wm.area, 9)
  wm.relayout()
end

function on_screen(kind, page)
  hot.reset()
  menu.close()
end

function on_language(file)
  apps.language()
end

-- ---- the frame's context ----

local function build_ctx()
  local page = ui.page()
  if not page then return nil end
  local under = ui.under()
  local c = { top = page }
  if under then
    c.page, c.dialog, c.modal = under, page, true
  else
    c.page, c.modal = page, false
  end
  c.lw = pagewin.classify(c.page)
  local ses = game.session()
  c.session = ses and ses.active or false
  if c.session then
    c.standings = game.standings()
    c.hud = game.hud()
  end
  c.replay = (ses and ses.replay) or c.page.layer == "REPLAY STUDIO"
  c.family = titles.family(c.page)
  c.title, c.icon, c.folder = pagewin.title(c)
  c.exit = c.lw.exit or c.lw.backtomain
  c.drive = desk.drive(c)
  c.icon_list = {}
  for _, a in ipairs(desk.actions(c)) do
    c.icon_list[#c.icon_list + 1] = { key = a.key, label = a.label, icon = a.icon, bg = a.bg, ok = a.ok, act = a.act }
  end
  for _, a in ipairs(apps.icons(c)) do c.icon_list[#c.icon_list + 1] = a end
  c.app_items = apps.menu_items(c)
  c.menubar = apps.menubar(c)
  return c
end

-- ---- the frame ----

local function draw_tooltip()
  local z = hot.find(hot.hover)
  if not z or not z.tip or z.tip == "" or hot.padmode then
    tip.key = nil
    return
  end
  if tip.key ~= z.key then
    tip.key, tip.t = z.key, sys.time()
    return
  end
  if sys.time() - tip.t < 0.6 then return end
  local C = st.c
  local fs = st.fs(12)
  local mx, my = sys.mouse()
  local t = txt.trim(z.tip)
  local tw = math.min(st.tw(st.f.regular, fs, t) + st.px(14), st.px(420))
  local lines = st.wrap(st.f.regular, fs, t, tw - st.px(12))
  local th = #lines * st.lh(st.f.regular, fs) + st.px(8)
  local x = math.min(mx + st.px(12), scr.w - tw - 2)
  local y = my + st.px(22)
  if y + th > scr.h then y = my - th - st.px(6) end
  gfx.rect(x, y, tw, th, C.tip)
  st.frame(x, y, tw, th, C.tip_border)
  for i, l in ipairs(lines) do
    gfx.text(st.f.regular, fs, x + st.px(6), y + st.px(4) + (i - 1) * st.lh(st.f.regular, fs), l, C.ink)
  end
end

-- The port's box of the files a multiplayer server asks for (ui.download): a dialog over everything.
local function download_box()
  local d = ui.download()
  if not d then return end
  local C = st.c
  local w, h = math.min(scr.safe.w - st.px(40), st.px(640)), st.px(330)
  local x, y = scr.safe.x + (scr.safe.w - w) / 2, (scr.h - h) / 2
  gfx.rect(0, 0, scr.w, scr.h, "#00000060")
  hot.block(0, 0, scr.w, scr.h, "dl")
  st.shadow(x, y, w, h)
  gfx.rect(x, y, w, h, C.win)
  st.frame(x, y, w, h, C.win_border)
  local th = st.px(30)
  gfx.gradient(x + 1, y + 1, w - 2, th - 1, C.title_a1, C.title_a2, false)
  st.textv(st.f.semi, st.fs(14), x + st.px(10), y + 1, w - st.px(20), th - 1, txt.t("dl.title", "Files to download"), "#FFFFFF")
  local fs = st.fs(13)
  local ly = y + th + st.px(12)
  for line in (d.text .. "\n"):gmatch("(.-)\n") do
    for _, l in ipairs(st.wrap(st.f.regular, fs, line, w - st.px(32))) do
      if ly > y + h - st.px(70) then break end
      gfx.text(st.f.regular, fs, x + st.px(16), ly, l, C.ink)
      ly = ly + st.lh(st.f.regular, fs)
    end
  end
  local bw, bh = st.px(140), st.px(30)
  local by = y + h - bh - st.px(14)
  local bx = x + w - st.px(14)
  if d.no ~= "" then
    bx = bx - bw
    W.tbutton("dl:no", d.no, bx, by, bw, bh, "dl", function() ui.download_answer(false) end, {})
    ui.region("dl:no", bx, by, bw, bh)
    bx = bx - st.px(8)
  end
  if d.yes ~= "" then
    bx = bx - bw
    W.tbutton("dl:yes", d.yes, bx, by, bw, bh, "dl", function() ui.download_answer(true) end, { default = true })
    ui.region("dl:yes", bx, by, bw, bh)
  end
end

function on_frame(dt)
  st.clear_clips()
  hot.begin()
  local c = build_ctx()
  if not c then return end
  ctx = c
  pagewin.ctx = c
  apps.ctx = c
  state.frame = state.frame + 1
  -- a page, a scene, a dialog, a screen changed: the windows at their places of the layout
  local scene = c.session and "session" or "menus"
  local changed_page = state.page ~= c.page.name
  if scene ~= state.scene or state.class ~= scr.class then
    state.scene, state.class = scene, scr.class
    wm.area = desk_area()
    layout.compute(wm.area, #c.icon_list)
    apps.scene(c)
  end
  if changed_page then
    state.page = c.page.name
    hot.reset()
    menu.close()
  end
  desk.run_pending(c)
  -- the windows: the page's (its place: its layout's, else the layout of the scene), the dialog's, the programs'
  local l = pagewin.layouts[c.page.name]
  local place = function()
    if l and l.place then return l.place(c, layout) end
    if c.session then return layout.get("session_page") end
    return layout.get("page")
  end
  local pw = pagewin.ensure(c, place)
  apps.ensure(c)
  if changed_page then
    pw.x, pw.y, pw.w, pw.h = place()
    pw.max = false
    wm.front(pw)
    apps.page_changed(c)
  end
  if DEV and (changed_page or state.devscene ~= scene) then
    state.devscene = scene
    local ws = {}
    for _, w in ipairs(wm.list) do ws[#ws + 1] = w.key .. (w.min and "(min)" or "") end
    sys.log("DESKSCENE " .. state.frame .. " " .. scene .. " " .. c.page.name .. ": " .. table.concat(ws, " "))
  end
  if c.modal then
    local dw, dh = dialog.size(c.dialog)
    local dl = wm.ensure("dialog", { modal = true, can_min = false, can_max = false, tint = "blue", task = false,
      draw = function(win, x, y, w, h) dialog.draw({ page = c.dialog }, win, x, y, w, h) end,
      on_close = function()
        if c.dialog.escape ~= "" then ui.enter(true) else ui.back() end
      end })
    local dtitle, dicon = titles.of(c.dialog)
    dl.title, dl.icon = dtitle, dicon
    if state.modal ~= c.dialog.name then
      state.modal = c.dialog.name
      local px, py, pww, phh = wm.rect(pw)
      dl.x, dl.y, dl.w, dl.h = layout.centre(dw, dh, { px, py, pww, phh })
      dl.place = function() return layout.centre(dw, dh, { wm.rect(pw) }) end
      wm.front(dl)
      hot.reset()
    end
  elseif state.modal then
    state.modal = nil
    wm.remove("dialog")
  end
  -- the drawing: the wallpaper, the icons, the windows (the page's muted under a dialog), the taskbar, the menu
  desk.wallpaper()
  local ib = layout.r.icons
  if ib then desk.icons(c, ib[1], ib[2], ib[3], ib[4], ib[5]) end
  if c.modal then
    -- the page under the dialog: drawn, never pressed
    local d = wm.get("dialog")
    for _, w in ipairs(wm.list) do
      if not w.min and w ~= d then
        hot.mute(true)
        wm.draw_window(w, false)
        hot.mute(false)
      end
    end
    gfx.rect(0, 0, scr.w, scr.h - desk.taskbar_h(), "#0B152040")
    if d then wm.draw_window(d, true) end
  else
    wm.draw_all()
  end
  desk.taskbar(c)
  desk.balloon(c)
  menu.draw()
  download_box()
  draw_tooltip()
  if DEV and state.frame % 20 == 0 then
    -- (one line a zone: a line of log.txt has a length limit)
    local out = {}
    for _, z in ipairs(hot.zones()) do
      if not z.block and z.key then
        local f = math.floor
        local kind = z.c and z.c.kind or ""
        if z.c and z.c.targets and z.c.targets[1] then kind = kind .. ">" .. z.c.targets[1] end
        local s = string.format("%s/%s=%d,%d,%d,%d", z.key, kind, f(z.x), f(z.y), f(z.w), f(z.h))
        if z.rows then
          local names = {}
          for _, r in ipairs(ui.rows(z.id)) do names[#names + 1] = (r.text or ""):gsub("[;|~]", " "):sub(1, 40) end
          s = (s .. string.format(",%d,%d,%d,", f(z.first), f(z.rh), f(z.rows_y)) .. table.concat(names, "~")):sub(1, 900)
        end
        out[#out + 1] = s
      end
    end
    local sig = c.top.name .. table.concat(out, ";")
    if sig ~= state.devsig or state.frame % 300 == 0 then
      state.devsig = sig
      for _, s in ipairs(out) do sys.log("DESKZ " .. state.frame .. " " .. s) end
      sys.log("DESKZEND " .. state.frame .. " " .. c.top.name)
    end
  end
end

-- ---- input ----

local function act_zone(z, fx, fy, ev)
  if z.win and type(z.win) == "table" then wm.front(z.win) end
  if z.id then ui.sound(z.id, true) end
  if z.click then z.click(fx, fy, ev) end
end

local function key_of_event(ev)
  if ev.type == "key" then return ev.key end
  if ev.type == "pad" then return ev.button end
end

function on_input(ev)
  if not ctx then return false end
  local t = ev.type
  if t == "move" then
    if hot.padmode and (math.abs(ev.x - (state.mx or ev.x)) + math.abs(ev.y - (state.my or ev.y)) > 2) then hot.padmode = false end
    state.mx, state.my = ev.x, ev.y
    if wm.move(ev) then return true end
    local z = hot.at(ev.x, ev.y)
    local k = z and not z.block and z.key or nil
    if k ~= hot.hover and z and z.id then ui.sound(z.id, false) end
    hot.hover = k
    if state.held and state.held.drag_slider and state.held.c then
      local h = state.held
      ui.set(h.c.id, (ev.x - h.track.x) / math.max(1, h.track.w))
    end
    -- a list's bar held: the rows follow the pointer
    if state.held and state.held.on_bar and state.held.drag_bar then state.held.drag_bar(state.held, ev) end
    if state.turning then car.turn(true, ev.x, ev.y) end
    return true
  end
  if t == "down" then
    if ev.button ~= "left" then return true end
    -- the Vita's cross after the pad moved the focus: the focused zone, not the pointer's
    if hot.padmode and scr.platform == "vita" then
      local z = hot.focused()
      if z then act_zone(z, 0.5, 0.5, nil) return true end
    end
    local z, fx, fy = hot.at(ev.x, ev.y)
    if menu.is_open() and (not z or z.win ~= "menu") then
      -- a press beside the open menu closes it (its button closes it too)
      local owner = menu.owner
      menu.close()
      if z and z.key == owner then return true end
    end
    if not z or z.block then
      if z and type(z.win) == "table" then wm.front(z.win) end
      return true
    end
    hot.focus = z.key
    hot.padmode = false
    state.held = z
    if z.turn then
      state.turning = true
      car.turn(true, ev.x, ev.y)
    end
    act_zone(z, fx, fy, ev)
    return true
  end
  if t == "up" then
    wm.release()
    if state.turning then car.turn(false, ev.x, ev.y) state.turning = false end
    state.held = nil
    return true
  end
  if t == "wheel" then
    local z = hot.at(ev.x, ev.y)
    if z and z.wheel then z.wheel(ev.dir) return true end
    return false
  end
  if DEV and t == "key" and ev.key == "f11" then
    sys.shot(string.format("dev_%05d_%s", state.frame, (ctx.top.name:gsub("[^%w]", "_"))))
    return true
  end
  -- the programs' keyboard (the console, the notes) when their window is the active one
  if t == "key" and apps.key(ev) then return true end
  local b = key_of_event(ev)
  if not b then return false end
  if b == "triangle" or b == "f1" then
    -- the Start menu
    local s = hot.find("bar:start")
    if s then s.click() end
    hot.padmode = true
    return true
  end
  if b == "square" then
    -- the green button: the next step to the track
    if ctx.drive.ok and ctx.drive.act then ctx.drive.act() end
    return true
  end
  if b == "l1" or b == "r1" then
    -- the next window: the focus on its first control
    local list = {}
    for _, w in ipairs(wm.list) do if not w.min then list[#list + 1] = w end end
    if #list > 1 then
      local act = wm.active()
      local i = 1
      for n, w in ipairs(list) do if w == act then i = n end end
      local nxt = list[((i - 1 + (b == "r1" and 1 or -1)) % #list) + 1]
      wm.front(nxt)
      hot.first(nxt)
      hot.padmode = true
    end
    return true
  end
  local f = hot.focused()
  -- Page Up and Page Down on the focused list: a page of its rows
  if (b == "pageup" or b == "pagedown") and f and f.c and f.c.type == "list" then
    ui.scroll(f.c.id, (b == "pageup" and -1 or 1) * (f.n or 5))
    return true
  end
  if b == "up" or b == "down" or b == "left" or b == "right" or b == "tab" then
    if menu.is_open() and not (f and f.win == "menu") then hot.first("menu") hot.padmode = true return true end
    if f and (b == "left" or b == "right") and f.adjust and not f.vertical then
      f.adjust(b == "left" and -1 or 1)
      return true
    end
    if f and (b == "up" or b == "down") and f.vertical and f.adjust then
      local c = f.c
      local sel = c and c.selected or 0
      if not (b == "up" and sel <= 1) and not (b == "down" and sel >= (c and c.count or 0)) then
        f.adjust(b == "up" and -1 or 1)
        return true
      end
    end
    local dx, dy = 0, 0
    if b == "up" then dy = -1 elseif b == "down" or b == "tab" then dy = 1 elseif b == "left" then dx = -1 else dx = 1 end
    if not hot.move(dx, dy) then hot.first(wm.active()) end
    hot.padmode = true
    return true
  end
  -- (Enter and Space press the focus the keyboard moved; after a mouse's press they keep the game's meaning)
  if b == "cross" or ((b == "enter" or b == "space") and f and hot.padmode) then
    if f then
      act_zone(f, 0.5, 0.5, nil)
      return true
    end
    if b == "cross" then hot.first(wm.active()) hot.padmode = true return true end
  end
  if (b == "escape" or b == "circle") and menu.is_open() then
    menu.close()
    return true
  end
  -- what the theme leaves has the game's meaning (Enter, Escape, the pad's Circle and Start)
  return false
end

-- ---- the loading screen: a copy dialog over the track's picture ----

function on_loading(f)
  st.clear_clips()
  local C = st.c
  desk.wallpaper()
  local safe = scr.safe
  gfx.loading_picture(0, 0, scr.w, scr.h, "cover")
  st.reclip()
  gfx.rect(0, 0, scr.w, scr.h, "#0B2A3A70")
  local track = game.track()
  local name = track and track.name or ""
  local w = math.min(safe.w - st.px(40), st.px(620))
  local h = st.px(250)
  local x, y = safe.x + (safe.w - w) / 2, (scr.h - h) / 2
  st.shadow(x, y, w, h)
  gfx.rect(x, y, w, h, C.win)
  st.frame(x, y, w, h, C.win_border)
  local th = st.px(30)
  gfx.gradient(x + 1, y + 1, w - 2, th - 1, C.title_a1, C.title_a2, false)
  st.textv(st.f.semi, st.fs(14), x + st.px(10), y + 1, w - st.px(20), th - 1, txt.f("load.title", "Loading — {1}", name), "#FFFFFF")
  -- the picture as a thumbnail, the "files" flying to the circuit's folder
  local pw, ph = st.px(150), st.px(96)
  local px, py = x + st.px(18), y + th + st.px(18)
  gfx.rect(px - 1, py - 1, pw + 2, ph + 2, C.frame)
  gfx.rect(px, py, pw, ph, C.view)
  gfx.loading_picture(px, py, pw, ph, "contain")
  st.reclip()
  local tx = px + pw + st.px(20)
  local tw = x + w - st.px(18) - tx
  local fs = st.fs(14)
  st.text(st.f.semi, fs, tx, py, tw, txt.t("load.copy", "Copying the circuit to the track…"), C.ink)
  st.text(st.f.regular, st.fs(13), tx, py + st.px(26), tw, txt.f("load.to", "To: rF:\\Locations\\{1}", name), C.ink2)
  local pct = math.floor(f * 100 + 0.5)
  st.text(st.f.regular, st.fs(13), tx, py + st.px(50), tw, txt.f("load.done", "{1} % done", pct), C.ink2)
  -- the bar: blue blocks in a sunken field
  local bx, by, bw, bh = x + st.px(18), y + h - st.px(62), w - st.px(36), st.px(22)
  st.sunken(bx, by, bw, bh)
  st.blocks(bx + 3, by + 3, bw - 6, bh - 6, f, C.sel)
  st.text(st.f.regular, st.fs(12), bx, by + bh + st.px(6), bw, game.series() and game.series().name or "", C.ink3)
end
