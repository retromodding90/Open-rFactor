-- The desktop: its wallpaper (the mock-up's racing stripes), its icons (one press opens), its taskbar (the Start button,
-- the green "take the track" button that always shows the next step to the track, a button per window, the tray) and
-- the Start menu. Every action goes through the interface: the main menu's navigation bar (ui.tab), the page's own
-- widgets (ui.press), the pages the game's buttons open (ui.open).
local st = require("style")
local hot = require("hot")
local wm = require("wm")
local W = require("widgets")
local icons = require("icons")
local menu = require("menu")
local txt = require("txt")
local desk = {}

desk.pending = nil   -- {page, action, frames}: an action to do once a page shows (the green button from the garage)

-- ---- the wallpaper ----

function desk.wallpaper()
  local C = st.c
  local scr = st.scr
  local w, h = scr.w, scr.h
  gfx.gradient(0, 0, w, h * 0.45, C.wall_top, C.wall_mid)
  gfx.gradient(0, h * 0.45, w, h * 0.55 + 1, C.wall_mid, C.wall_bot)
  -- the stripes: the mock-up's three bands, across the safe zone's right half, at its height
  local safe = scr.safe
  local k = h / 860
  local ox = safe.x + safe.w / 2 - 800 * k
  local function band(x0, x1, x2, x3, col)
    gfx.poly({ ox + x0 * k, h, ox + x1 * k, 0, ox + x2 * k, 0, ox + x3 * k, h }, col)
  end
  band(700, 1180, 1290, 810, C.stripe_orange)
  band(830, 1310, 1340, 860, C.stripe_white)
  band(880, 1360, 1450, 970, C.stripe_dark)
  -- the theme's mark, faint, at the bottom right (the mock-up's "rF")
  local fs = math.floor(220 * k)
  if fs >= 11 then
    gfx.text(st.f.bolditalic, fs, safe.x + safe.w - st.px(40), h - fs * 1.45, "rF", "#FFFFFF10", "right")
  end
end

-- ---- the actions of the menus ----

-- The navigation bar of the page's layer (the main menu's: its branches' tabs), nil without.
function desk.navbar(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

-- A widget of the page by its kind (the current page only).
function desk.find(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind and c.state ~= "disabled" then return c end
  end
end

-- The tab of the navigation bar for a branch and index, if the page has it.
local function tab_of(page, b, i)
  local nb = desk.navbar(page)
  if not nb then return nil end
  for _, t in ipairs(nb.tabs or {}) do
    if t.branch == b and t.index == i then return t end
  end
end

local tab_labels = {}

-- The menus' main actions: {key, label, icon, colour, act(), ok}.
function desk.actions(ctx)
  local page = ctx.page
  local list = {}
  local function tab(key, b, i, icon, bg, default)
    local t = tab_of(page, b, i)
    -- (the navigation bar's label, translated by the game, kept from the last page that had it)
    if t then tab_labels[b * 10 + i] = txt.label(t.label) end
    list[#list + 1] = { key = key, label = tab_labels[b * 10 + i] or txt.t(key, default), icon = icon, bg = bg, ok = t ~= nil and not ctx.modal,
      act = function() ui.tab(b, i) end }
  end
  if ctx.session then
    local function open(key, target, icon, bg, default)
      list[#list + 1] = { key = key, label = txt.t(key, default), icon = icon, bg = bg, ok = not ctx.modal, act = function() ui.open(target) end }
    end
    open("act.monitor", "MONITORPAGE", "sheet", "#1E5E3A", "Monitor")
    open("act.garage", "BASIC GARAGE SETUPS", "car", "#5A6B7D", "Garage")
    open("act.ingame", "BASIC_IN_GAME", "gear", "#55606C", "Settings")
  else
    tab("act.testing", 2, 0, "flag", "#D9531E", "Testing")
    tab("act.weekend", 2, 1, "cal", "#2F5D9A", "Race weekend")
    tab("act.season", 2, 2, "cup", "#B8860B", "Championship")
    tab("act.join", 3, 0, "net", "#1E7F5C", "Multiplayer")
    tab("act.vehicle", 1, 2, "car", "#5A6B7D", "Vehicle")
    tab("act.replays", 2, 3, "film", "#6A3FA0", "Replays")
    tab("act.settings", 1, 1, "gear", "#55606C", "Settings")
    tab("act.player", 1, 0, "person", "#2F6F8F", "Player")
  end
  return list
end

-- The green button: the next step to the track, whatever the page ({label, step, act, id (the page's widget it
-- presses)}). From the menus one press goes to the track: the circuit page of the session's kind (the navigation bar's
-- tab), then its LOAD CIRCUIT (the circuit chosen last); on the circuit's page, LOAD CIRCUIT; at the monitor, DRIVE;
-- elsewhere in a session, the monitor then its DRIVE.
function desk.drive(ctx)
  local page = ctx.page
  local d = { label = txt.t("drive.take", "Take the track"), step = 1, ok = false }
  if ctx.modal or ctx.loading then return d end
  local go = desk.find(page, "APP_BUTTON_TOREALTIME")
  if go then
    d.label, d.step, d.ok, d.id = txt.t("drive.drive", "Drive"), 2, true, go.id
    d.act = function() ui.press(go.id) end
    return d
  end
  if ctx.session then
    if ctx.replay then return d end
    d.label, d.step, d.ok = txt.t("drive.drive", "Drive"), 2, true
    d.act = function()
      desk.pending = { page = "MONITORPAGE", kind = "APP_BUTTON_TOREALTIME", frames = 0 }
      ui.open("MONITORPAGE")
    end
    return d
  end
  local load = desk.find(page, "APP_BUTTON_CIRCUITSELECT")
  if load then
    d.label, d.ok, d.id = txt.t("drive.load", "Load the circuit"), true, load.id
    d.act = function() ui.press(load.id) end
    return d
  end
  local mode = game.mode()
  local b, i = 2, 1
  if mode == "testday" then i = 0 elseif mode == "championship" then i = 2 end
  if tab_of(page, b, i) then
    d.ok = true
    d.act = function()
      desk.pending = { kind = "APP_BUTTON_CIRCUITSELECT", frames = 0 }
      ui.tab(b, i)
    end
  end
  return d
end

-- An action waited for: done once a page shows its widget (a few frames at most).
function desk.run_pending(ctx)
  local p = desk.pending
  if not p then return end
  p.frames = p.frames + 1
  if ctx.modal then
    desk.pending = nil
    return
  end
  if not p.page or ctx.page.name == p.page then
    local c = desk.find(ctx.page, p.kind)
    if c then
      desk.pending = nil
      ui.press(c.id)
      return
    end
  end
  if p.frames > 20 then desk.pending = nil end
end

-- ---- the desktop's icons ----

desk.icon_sel = nil

-- The icons' grid in its box (x, y, w, h): columns of 96 units; returns the box used.
function desk.icons(ctx, x, y, w, h, cols)
  local C = st.c
  local list = ctx.icon_list
  local iw, ih = st.px(96), st.px(84)
  local gx, gy = st.px(8), st.px(6)
  local fs = st.fs(13)
  local isz = st.px(44)
  cols = cols or math.max(1, math.floor((w + gx) / (iw + gx)))
  local rows = math.max(1, math.floor((h + gy) / (ih + gy)))
  for n, it in ipairs(list) do
    local col, row = (n - 1) % cols, math.floor((n - 1) / cols)
    if row >= rows then break end
    local ix, iy = x + col * (iw + gx), y + row * (ih + gy)
    local key = "icon:" .. it.key
    local sel = desk.icon_sel == it.key or hot.focus == key
    local hov = hot.hover == key
    if sel or hov then
      gfx.rect(ix, iy, iw, ih, sel and C.icon_sel or "#FFFFFF18")
      st.frame(ix, iy, iw, ih, sel and C.icon_sel_line or "#FFFFFF40")
    end
    icons.tile(it.icon, ix + (iw - isz) / 2, iy + st.px(6), isz, it.ok and it.bg or "#6B7480")
    local lfs = fs
    for word in it.label:gmatch("%S+") do
      while lfs > 11 and st.tw(st.f.medium, lfs, word) > iw - st.px(4) do lfs = lfs - 1 end
    end
    local lines = st.wrap(st.f.medium, lfs, it.label, iw - st.px(6))
    local ty = iy + st.px(6) + isz + st.px(4)
    for i = 1, math.min(2, #lines) do
      local l = gfx.fit(st.f.medium, lfs, lines[i], iw - st.px(4))
      gfx.text(st.f.medium, lfs, ix + 1, ty + 1, l, C.icon_shadow, "center", iw)
      gfx.text(st.f.medium, lfs, ix, ty, l, it.ok and C.icon_text or "#C8CED6", "center", iw)
      ty = ty + st.lh(st.f.medium, lfs)
    end
    if it.ok then
      hot.add({ key = key, x = ix, y = iy, w = iw, h = ih, win = "desk", tip = it.tip, click = function()
        desk.icon_sel = it.key
        it.act()
      end })
    end
  end
end

-- ---- the taskbar ----

function desk.taskbar_h()
  return st.px(40)
end

-- The tray's clock: the computer's (sys.date), else the session's time of day.
local function clock_text()
  if sys.date then
    local d = sys.date()
    if d and d.hour then return string.format("%02d:%02d", d.hour, d.min) end
  end
  local h = game.hud()
  if h and h.tod and h.tod > 0 then
    local t = math.floor(h.tod)
    return string.format("%02d:%02d", math.floor(t / 3600) % 24, math.floor(t / 60) % 60)
  end
  return nil
end

-- The Start menu's items.
function desk.start_items(ctx)
  local items = {}
  for _, a in ipairs(desk.actions(ctx)) do
    items[#items + 1] = { label = a.label, icon = a.icon, icon_bg = a.bg, disabled = not a.ok, action = a.act }
  end
  items[#items + 1] = { sep = true }
  for _, a in ipairs(ctx.app_items or {}) do items[#items + 1] = a end
  items[#items + 1] = { sep = true }
  items[#items + 1] = { label = txt.t("start.layout", "Tidy the windows"), icon = "sheet", action = function() require("apps").tidy() end }
  if ctx.exit then
    items[#items + 1] = { label = txt.label(W.label_of(ctx.exit)), icon = "power", bold = true, action = function() ui.press(ctx.exit.id) end }
  end
  return items
end

-- The taskbar along the safe zone's foot: Start, the green button and its steps, the windows, the tray.
function desk.taskbar(ctx)
  local C = st.c
  local scr = st.scr
  local safe = scr.safe
  local th = desk.taskbar_h()
  local y = scr.h - th
  gfx.gradient(0, y, scr.w, th, C.task1, C.task2)
  gfx.rect(0, y, scr.w, 1, C.task_line)
  gfx.rect(0, y + 1, scr.w, 1, C.task_light)
  hot.block(safe.x, y, safe.w, th, "bar")
  local x = safe.x + st.px(6)
  local bh = st.px(32)
  local by = y + (th - bh) / 2 + 1
  local fs = st.fs(14)
  -- Start
  local start_label = txt.t("start", "Start")
  local sw = st.tw(st.f.bolditalic, fs, start_label) + st.px(46)
  local skey = "bar:start"
  local shot = hot.hover == skey or hot.focus == skey or menu.owner == skey
  st.round(x, by, sw, bh, st.px(4), C.task_dark)
  st.round(x + 1, by + 1, sw - 2, bh - 2, st.px(3), shot and "#F8AE60" or C.start1)
  gfx.gradient(x + 2, by + bh * 0.5, sw - 4, bh * 0.5 - 2, "#E07A2A00", C.start2)
  icons.mark(x + st.px(9), by + (bh - st.px(18)) / 2, st.px(18), C.start2, "#FFFFFF")
  st.textv(st.f.bolditalic, fs, x + st.px(34), by, sw - st.px(38), bh, start_label, "#FFFFFF")
  if hot.focus == skey then st.frame(x + 2, by + 2, sw - 4, bh - 4, "#FFFFFF") end
  local start_x = x
  hot.add({ key = skey, x = x, y = by, w = sw, h = bh, win = "bar", click = function()
    if menu.owner == skey then menu.close() return end
    menu.open(desk.start_items(ctx), start_x, y, "up", skey, { title = "OPEN rFACTOR", pad = hot.padmode,
      header = function(hx, hy, hw, hh)
        local prof = game.profile()
        local ser = game.series()
        st.round(hx + st.px(8), hy + (hh - st.px(30)) / 2, st.px(30), st.px(30), st.px(4), "#FFFFFF")
        icons.draw("person", hx + st.px(8), hy + (hh - st.px(30)) / 2, st.px(30), C.title_a1)
        local tx = hx + st.px(46)
        st.text(st.f.bold, st.fs(14), tx, hy + st.px(4), hw - st.px(50), prof and prof.name or "", "#FFFFFF")
        st.text(st.f.regular, st.fs(12), tx, hy + st.px(4) + st.lh(st.f.bold, st.fs(14)), hw - st.px(50), ser and ser.name or "", "#DCE6F2")
      end })
  end })
  x = x + sw + st.px(6)
  gfx.rect(x, by + st.px(3), 1, bh - st.px(6), C.task_dark)
  gfx.rect(x + 1, by + st.px(3), 1, bh - st.px(6), C.task_light)
  x = x + st.px(8)
  -- the green button: the next step to the track
  local d = ctx.drive
  local dlabel = d.label
  local dfs = st.fs(15)
  local dw = st.tw(st.f.bold, dfs, dlabel) + st.px(50)
  local dkey = "bar:drive"
  local dhot = hot.hover == dkey or hot.focus == dkey
  st.round(x, by, dw, bh, st.px(4), C.go_dark)
  if d.ok then
    st.round(x + 1, by + 1, dw - 2, bh - 2, st.px(3), dhot and "#6FD07C" or C.go1)
    gfx.gradient(x + 2, by + bh * 0.5, dw - 4, bh * 0.5 - 2, "#1C7A3500", C.go2)
  else
    st.round(x + 1, by + 1, dw - 2, bh - 2, st.px(3), "#5E6B66")
  end
  -- its arrow (a pulse while it waits for the player)
  local pulse = d.ok and (0.75 + 0.25 * math.sin(sys.time() * 4)) or 0.6
  local asz = st.px(16)
  st.circle(x + st.px(8) + asz / 2, by + bh / 2, asz / 2, gfx.alpha("#FFFFFF", pulse), 16)
  st.tri("right", x + st.px(8) + asz * 0.12, by + (bh - asz) / 2, asz, d.ok and C.go2 or "#5E6B66")
  st.textv(st.f.bold, dfs, x + st.px(32), by, dw - st.px(36), bh, dlabel, d.ok and "#FFFFFF" or "#C8CED6")
  if hot.focus == dkey then st.frame(x + 2, by + 2, dw - 4, bh - 4, "#FFFFFF") end
  desk.drive_rect = { x = x, y = by, w = dw, h = bh }
  if d.ok then
    hot.add({ key = dkey, x = x, y = by, w = dw, h = bh, win = "bar", click = function()
      if not desk.balloon_off then require("persist").set("balloon", "off") end
      desk.balloon_off = true
      d.act()
    end, id = d.id, tag = "go",
      tip = txt.t("drive.tip", "The way to the track, from any page") })
  end
  x = x + dw + st.px(8)
  -- its steps: circuit, load, drive (the one to do now in bold), when there is room
  local steps = { txt.t("step.menus", "Menus"), txt.t("step.monitor", "Monitor"), txt.t("step.car", "Car") }
  local sfs = st.fs(12)
  local stw = 0
  for i, s in ipairs(steps) do stw = stw + st.tw(st.f.bold, sfs, i .. " " .. s) + st.px(18) end
  local right_w = st.px(260)
  local tray_w = st.px(200)
  if x + stw + right_w + tray_w < safe.x + safe.w and d.ok then
    local sx = x
    for i, s in ipairs(steps) do
      local cur = i == d.step
      local label = i .. " " .. s
      local f = cur and st.f.bold or st.f.regular
      local tw = st.tw(f, sfs, label)
      if cur then st.round(sx - st.px(4), by + st.px(5), tw + st.px(8), bh - st.px(10), st.px(3), "#FFFFFF22") end
      st.textv(f, sfs, sx, by, tw + 2, bh, label, cur and "#FFFFFF" or (i < d.step and "#8FD49A" or "#9AA9BC"))
      sx = sx + tw + st.px(6)
      if i < 3 then
        st.tri("right", sx, by + bh / 2 - st.px(4), st.px(8), "#9AA9BC")
        sx = sx + st.px(12)
      end
    end
    x = sx + st.px(10)
  end
  -- the tray: the profile (the menus) or the session's time of day, the theme's power button (the page's EXIT)
  local tray_x = safe.x + safe.w - st.px(6)
  local pk = "bar:power"
  if ctx.exit then
    local pw = bh
    tray_x = tray_x - pw
    local phot = hot.hover == pk or hot.focus == pk
    st.round(tray_x, by, pw, bh, st.px(4), C.task_dark)
    st.round(tray_x + 1, by + 1, pw - 2, bh - 2, st.px(3), phot and "#D04040" or "#8A2A2A")
    icons.draw("power", tray_x + st.px(4), by + st.px(4), pw - st.px(8), "#FFFFFF", math.max(1.5, st.u * 2.2))
    if hot.focus == pk then st.frame(tray_x + 2, by + 2, pw - 4, bh - 4, "#FFFFFF") end
    hot.add({ key = pk, x = tray_x, y = by, w = pw, h = bh, win = "bar", id = ctx.exit.id, tip = ctx.exit.tooltip,
      click = function() ui.press(ctx.exit.id) end })
    tray_x = tray_x - st.px(6)
  end
  local clock = clock_text()
  local prof = game.profile()
  local tray_text = (prof and prof.name ~= "" and (prof.name .. "  ") or "") .. (clock or "")
  local tfs = st.fs(13)
  local tw = math.min(st.tw(st.f.mono, tfs, tray_text), st.px(180))
  local trw = tw + st.px(24) + st.px(44)
  local trx = tray_x - trw
  gfx.rect(trx, by + 1, trw, bh - 2, C.tray)
  st.frame(trx, by + 1, trw, bh - 2, C.task_dark)
  icons.draw(ctx.session and "flag" or "wheel", trx + st.px(6), by + (bh - st.px(16)) / 2, st.px(16), C.tray_text, math.max(1, st.u * 1.3))
  icons.draw("speaker", trx + st.px(26), by + (bh - st.px(16)) / 2, st.px(16), C.tray_text, math.max(1, st.u * 1.3))
  st.textv(st.f.mono, tfs, trx + st.px(48), by, tw + st.px(4), bh, tray_text, C.tray_text)
  -- the windows' buttons, between
  local tx0, tx1 = x, trx - st.px(8)
  local shown = {}
  for _, w in ipairs(wm.list) do
    if w.task ~= false then shown[#shown + 1] = w end
  end
  if #shown > 0 and tx1 - tx0 > st.px(60) then
    local bw = math.min(st.px(220), (tx1 - tx0 - (#shown - 1) * st.px(4)) / #shown)
    local act = wm.active()
    local bx = tx0
    if bw >= st.px(40) then
      for _, w in ipairs(shown) do
        local key = "bar:win:" .. w.key
        local on = w == act and not w.min
        local hov = hot.hover == key or hot.focus == key
        gfx.gradient(bx, by + 1, bw, bh - 2, on and C.taskbtn_a1 or (hov and "#4A6688" or C.taskbtn_i1), on and C.taskbtn_a2 or C.taskbtn_i2)
        st.frame(bx, by + 1, bw, bh - 2, C.task_dark)
        gfx.rect(bx + 1, by + 2, bw - 2, 1, "#FFFFFF40")
        local isz = st.px(14)
        if w.icon then icons.draw(w.icon, bx + st.px(6), by + (bh - isz) / 2, isz, on and "#FFFFFF" or C.tray_text, math.max(1, st.u * 1.2)) end
        st.textv(on and st.f.semi or st.f.regular, st.fs(13), bx + st.px(24), by, bw - st.px(28), bh, w.task_label or w.title or "",
          on and "#FFFFFF" or C.tray_text)
        if hot.focus == key then st.frame(bx + 2, by + 3, bw - 4, bh - 6, "#FFFFFF") end
        hot.add({ key = key, x = bx, y = by, w = bw, h = bh, win = "bar", click = function()
          if w.min then wm.front(w)
          elseif w == wm.active() and w.can_min ~= false then w.min = true
          else wm.front(w) end
        end })
        bx = bx + bw + st.px(4)
      end
    end
  end
end

-- The balloon over the green button on the main menu: where to start (until it is closed or the button pressed; then
-- kept closed in the theme's store).
local function balloon_close()
  desk.balloon_off = true
  require("persist").set("balloon", "off")
end

function desk.balloon(ctx)
  if desk.balloon_off == nil then desk.balloon_off = require("persist").get("balloon") == "off" end
  if desk.balloon_off or ctx.session or ctx.modal or ctx.page.name ~= "MAIN MENU" or not desk.drive_rect or not ctx.drive.ok then return end
  local C = st.c
  local r = desk.drive_rect
  local fs = st.fs(13)
  local w = math.min(st.px(330), st.scr.safe.w - st.px(20))
  local title = txt.t("balloon.title", "Start here")
  local body = txt.t("balloon.text", "This green button always leads to the track: in the menus it loads the circuit, at the monitor it puts you in the car.")
  local lines = st.wrap(st.f.regular, fs, body, w - st.px(24))
  local lh = st.lh(st.f.regular, fs)
  local h = st.px(14) + st.lh(st.f.bold, st.fs(14)) + st.px(4) + #lines * lh + st.px(12)
  local x = math.max(st.scr.safe.x + st.px(6), r.x)
  local tail = st.px(12)
  local y = r.y - tail - h - st.px(2)
  gfx.rect(x + st.px(3), y + st.px(4), w, h, "#00000040")
  st.round(x, y, w, h, st.px(6), C.tip_border)
  st.round(x + 1, y + 1, w - 2, h - 2, st.px(5), C.tip)
  local tx = r.x + math.min(r.w / 2, w - st.px(30))
  gfx.poly({ tx - tail, y + h - 1, tx + tail * 0.2, y + h - 1, tx - tail * 0.2, y + h + tail }, C.tip_border)
  gfx.poly({ tx - tail + 2, y + h - 2, tx + tail * 0.2 - 2, y + h - 2, tx - tail * 0.2, y + h + tail - 3 }, C.tip)
  local isz = st.px(16)
  st.circle(x + st.px(12) + isz / 2, y + st.px(10) + isz / 2, isz / 2, C.good, 16)
  st.tri("right", x + st.px(12) + isz * 0.18, y + st.px(10), isz, "#FFFFFF")
  st.text(st.f.bold, st.fs(14), x + st.px(12) + isz + st.px(8), y + st.px(9), w - isz - st.px(60), title, C.ink)
  local ty = y + st.px(14) + st.lh(st.f.bold, st.fs(14)) + st.px(4)
  for _, l in ipairs(lines) do
    gfx.text(st.f.regular, fs, x + st.px(12), ty, l, C.ink)
    ty = ty + lh
  end
  -- its close button
  local cs = st.px(18)
  local cx, cy = x + w - cs - st.px(6), y + st.px(6)
  local key = "balloon:close"
  if hot.hover == key then st.round(cx, cy, cs, cs, st.px(3), "#E8E4C0") end
  gfx.line(cx + cs * 0.3, cy + cs * 0.3, cx + cs * 0.7, cy + cs * 0.7, math.max(1.5, st.u * 1.6), C.ink3)
  gfx.line(cx + cs * 0.7, cy + cs * 0.3, cx + cs * 0.3, cy + cs * 0.7, math.max(1.5, st.u * 1.6), C.ink3)
  hot.add({ key = key, x = cx, y = cy, w = cs, h = cs, win = "bar", focusable = false, click = function() balloon_close() end })
end

return desk
