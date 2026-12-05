-- The page's window: the game's page shown in a Desk window, with its frame: a menu bar, a tool bar (back, home, the
-- layer's own buttons, the address of the page), the tree of the main menu's navigation (its branches and their tabs)
-- for the pages of the main layer, the page's body (its own layout, pages/*.lua, else the generic one), and a status
-- bar (the game's message line, the profile, the version). The layer's widgets (the ones every page of a layer shares)
-- are drawn in that frame, each where it acts.
local st = require("style")
local hot = require("hot")
local wm = require("wm")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local menu = require("menu")
local generic = require("generic")
local titles = require("titles")
local pagewin = {}

pagewin.layouts = {}   -- page name -> {draw(ctx, win, x, y, w, h), title(ctx), tree (false: none), place(ctx, r)}

-- The layer's widgets of a page, by where the frame shows them.
function pagewin.classify(page)
  local lw = { branches = {}, tools = {}, hidden = {} }
  for _, c in ipairs(page.controls) do
    local k = c.kind or ""
    if c.type == "navbar" then lw.navbar = c
    elseif c.layer then
      if c.branch then lw.branches[#lw.branches + 1] = c
      elseif k == "APP_BUTTON_EXITGAME" then lw.exit = c
      elseif k == "APP_BUTTON_BACKTOMAIN" then lw.backtomain = c
      elseif k == "APP_BUTTON_TOREALTIME" then lw.torealtime = c
      elseif k == "APP_TEXTVALUE_GAMEMESSAGE" then lw.message = c
      elseif k == "APP_TEXTVALUE_PROFILENAME" then lw.profile = c
      elseif k == "APP_TEXTVALUE_CAREERCREDITS" then lw.credits = c
      elseif k == "APP_TEXTVALUE_GAMEVERSION" then lw.version = c
      elseif k == "APP_TEXTVALUE_CURRENTTRACK" then lw.track = c
      elseif k == "APP_PICTURE_GAMEICONDISPLAY" then lw.logo = c
      elseif c.type == "button" and W.label_of(c) == "" and #(c.targets or {}) == 0 and #(c.codes or {}) == 0 then
        lw.statusbtn = c   -- the main layer's bottom bar (a button without action): the status bar's message
      elseif generic.interactive(c) then
        lw.tools[#lw.tools + 1] = c
      end
    end
  end
  table.sort(lw.branches, function(a, b) return a.branch < b.branch end)
  return lw
end

-- ---- the page's title ----

function pagewin.title(ctx, page)
  page = page or ctx.page
  local l = pagewin.layouts[page.name]
  if l and l.title then
    local t = l.title(ctx, page)
    if t then return t end
  end
  local t, icon, folder = titles.of(page)
  local opened = W.titles[page.name]
  if opened and opened ~= "" and not titles.known(page) then t = txt.label(opened) end
  return t, icon, folder
end

-- ---- the menu bar ----

local function menubar(ctx, win, x, y, w)
  local C = st.c
  local h = st.px(26)
  gfx.rect(x, y, w, h, C.win)
  gfx.rect(x, y + h - 1, w, 1, C.sep)
  local fs = st.fs(13)
  local mx = x + st.px(10)
  for _, m in ipairs(ctx.menubar or {}) do
    local tw = st.tw(st.f.regular, fs, m.label)
    local key = "mb:" .. m.label
    local open = menu.owner == key
    local hov = hot.hover == key or hot.focus == key
    if open or hov then
      gfx.rect(mx - st.px(6), y + 2, tw + st.px(12), h - 4, open and C.sel or "#E2E8F0")
    end
    st.textv(st.f.regular, fs, mx, y, tw + 2, h, m.label, open and C.sel_text or C.ink)
    -- the accelerator's mark under the first letter, as the mock-up writes it
    local first = m.label:match("^[%z\1-\127\194-\244][\128-\191]*") or ""
    local fw = st.tw(st.f.regular, fs, first)
    gfx.rect(mx, st.vc(st.f.regular, fs, y, h) + st.lh(st.f.regular, fs) - st.px(3), fw, 1, open and C.sel_text or C.ink)
    local bx = mx - st.px(6)
    hot.add({ key = key, x = bx, y = y, w = tw + st.px(12), h = h, win = win, click = function()
      if menu.owner == key then menu.close() return end
      menu.open(m.items(), bx, y + h, "down", key, { pad = hot.padmode })
    end })
    mx = mx + tw + st.px(18)
  end
  return h
end

-- A branch's label: the game's (the navigation bar's, translated by its dictionary), else the theme's when the game's
-- dictionary has no word for it (it gives the English back).
function pagewin.branch_label(b, info)
  local g = b.label and txt.trim(b.label) or ""
  local own = txt.t(info[1], info[2])
  if g == "" then return own end
  local f = lang.file and lang.file() or ""
  if g:lower() == info[2]:lower() or g:lower() == ({ "customize", "control", "connect" })[b.branch] then
    if not tostring(f):find("^English") then return own end
  end
  return txt.label(g)
end

local BRANCH = { [1] = { "branch.1", "Customize", "car" }, [2] = { "branch.2", "Race", "flag" }, [3] = { "branch.3", "Connect", "net" } }
local TAB_ICON = { [1] = { "person", "gear", "car" }, [2] = { "flag", "cal", "cup", "film" }, [3] = { "net", "net", "gear" } }

-- ---- the tool bar ----

local function sep_v(x, y, h)
  gfx.rect(x, y, 1, h, st.c.sep)
  gfx.rect(x + 1, y, 1, h, "#FFFFFF")
end

local function toolbar(ctx, win, x, y, w)
  local C = st.c
  local h = st.px(38)
  gfx.gradient(x, y, w, h, C.bar1, C.bar2)
  gfx.rect(x, y + h - 1, w, 1, C.sep)
  local bh = st.px(28)
  local by = y + (h - bh) / 2
  local fs = st.fs(13)
  local bx = x + st.px(8)
  local page = ctx.page
  -- back: the page's Escape (its EscTarget, else the page before)
  local back_label = txt.tr("Back")
  local bw = W.bw(back_label, fs, "back")
  local can_back = page.name ~= "MAIN MENU" and not ctx.modal
  W.tbutton("tb:back", back_label, bx, by, bw, bh, win, function()
    if page.escape ~= "" then ui.enter(true) else ui.back() end
  end, { icon = "back", size = fs, disabled = not can_back })
  bx = bx + bw + st.px(6)
  -- home: the main menu (the pages of the main layer)
  if ctx.lw.navbar and page.name ~= "MAIN MENU" then
    local hl = txt.t("tb.home", "Home")
    local hw = W.bw(hl, fs, "home")
    W.tbutton("tb:home", hl, bx, by, hw, bh, win, function() ui.open("MAIN MENU") end, { icon = "home", size = fs })
    bx = bx + hw + st.px(6)
  end
  -- the main menu's branches as drop-down buttons when the window is too narrow for the tree
  if ctx.narrow and #ctx.lw.branches > 0 then
    sep_v(bx, by + 2, bh - 4)
    bx = bx + st.px(8)
    -- (their labels when they all fit, else their icons alone: every branch keeps its button)
    local need = 0
    for _, b in ipairs(ctx.lw.branches) do
      local info = BRANCH[b.branch] or { "branch." .. b.branch, "Menu", "folder" }
      need = need + W.bw(pagewin.branch_label(b, info), fs, info[3]) + st.px(18)
    end
    local short = bx + need > x + w - st.px(10)
    for _, b in ipairs(ctx.lw.branches) do
      local info = BRANCH[b.branch] or { "branch." .. b.branch, "Menu", "folder" }
      local label = pagewin.branch_label(b, info)
      local tip = label
      if short then label = "" end
      local bw = W.bw(label, fs, info[3]) + st.px(14)
      local key = "w:" .. b.id
      local open = menu.owner == key
      W.face(bx, by, bw, bh, label, { icon = info[3], size = fs, hot = hot.hover == key or hot.focus == key, pressed = open,
        focus = hot.focus == key })
      st.tri("down", bx + bw - st.px(14), by + bh / 2 - st.px(4), st.px(8), C.ink3)
      local mx = bx
      W.zone(b, bx, by, bw, bh, win, { tip = short and tip or b.tooltip, click = function()
        if menu.owner == key then menu.close() return end
        local items = {}
        for _, t in ipairs(ctx.lw.navbar and ctx.lw.navbar.tabs or {}) do
          if t.branch == b.branch then
            local ic = TAB_ICON[t.branch] and TAB_ICON[t.branch][t.index + 1] or "doc"
            items[#items + 1] = { label = txt.label(t.label), icon = ic, action = function() ui.tab(t.branch, t.index) end }
          end
        end
        menu.open(items, mx, by + bh, "down", key, { pad = hot.padmode })
      end })
      bx = bx + bw + st.px(4)
    end
  end
  -- the layer's own buttons (the garage's way back to the monitor...)
  local tools = ctx.lw.tools
  if #tools > 0 then
    sep_v(bx, by + 2, bh - 4)
    bx = bx + st.px(8)
    for _, c in ipairs(tools) do
      local label = txt.label(W.label_of(c))
      if label == "" then label = c.tooltip or "…" end
      local tw = math.min(W.bw(label, fs), st.px(200))
      -- (every one drawn, narrower when the bar is short: each is a widget of the page)
      if bx + tw > x + w - st.px(8) then tw = math.max(st.px(30), x + w - st.px(8) - bx) end
      W.draw(c, bx, by, tw, bh, win, { size = fs })
      bx = bx + tw + st.px(6)
    end
  end
  -- the address: rF:\<series>\<folder>\<title>
  sep_v(bx, by + 2, bh - 4)
  bx = bx + st.px(10)
  local al = txt.t("tb.address", "Address:")
  local aw = st.tw(st.f.regular, fs, al)
  if x + w - bx > aw + st.px(140) then
    st.textv(st.f.regular, fs, bx, y, aw + 2, h, al, C.ink3)
    bx = bx + aw + st.px(8)
    local fw = x + w - st.px(8) - bx
    local fh = st.px(24)
    local fy = y + (h - fh) / 2
    gfx.rect(bx, fy, fw, fh, C.field)
    st.frame(bx, fy, fw, fh, C.frame)
    local ser = game.series()
    local parts = { "rF:" }
    if ser and ser.name ~= "" then parts[#parts + 1] = ser.name end
    if ctx.folder and ctx.folder ~= "" then parts[#parts + 1] = ctx.folder end
    parts[#parts + 1] = ctx.title
    local addr = table.concat(parts, "\\")
    icons.draw(ctx.icon or "folder", bx + st.px(4), fy + (fh - st.px(16)) / 2, st.px(16), C.blue, math.max(1, st.u * 1.2))
    st.textv(st.f.mono, st.fs(12), bx + st.px(24), fy, fw - st.px(30), fh, addr, C.ink)
  end
  return h
end

-- ---- the navigation tree (the main menu's bar: its branches and their tabs) ----

local MODE_TAB = { testday = 0, weekend = 1, championship = 2 }

local function tree(ctx, win, x, y, w, h)
  local C = st.c
  gfx.rect(x, y, w, h, C.field)
  gfx.rect(x + w - 1, y, 1, h, C.sep)
  local fs = st.fs(13)
  local lw = ctx.lw
  local page = ctx.page
  -- the rows: the series, each branch and its tabs, at a height that holds them all
  local n = 1 + #lw.branches
  for _, t in ipairs(lw.navbar and lw.navbar.tabs or {}) do n = n + 1 end
  local lh0 = st.lh(st.f.regular, fs)
  local rh = math.floor(math.max(lh0 + 2, math.min(lh0 * 1.45, (h - st.px(12)) / n)))
  local ry = y + st.px(6)
  -- the series: its logo (a file of the game, when there is room) and its name
  local ser = game.series()
  local logo_h = math.min(st.px(90), w * 0.5)
  if lw.logo and h - st.px(12) - n * rh > logo_h + st.px(6) then
    if W.picture_in(lw.logo, x + st.px(8), ry, w - st.px(16), logo_h) then ry = ry + logo_h + st.px(6) end
  end
  if ser and ser.name ~= "" then
    icons.draw("folder", x + st.px(6), ry + (rh - st.px(16)) / 2, st.px(16), "#FFFFFF")
    st.textv(st.f.semi, fs, x + st.px(28), ry, w - st.px(34), rh, ser.name, C.ink)
    ry = ry + rh
  end
  local mode_i = MODE_TAB[game.mode()]
  local on_circuit = ctx.family == "circuit" or ctx.family == "cinfo" or ctx.family == "opponents" or ctx.family == "weather"
  for _, b in ipairs(lw.branches) do
    local info = BRANCH[b.branch] or { "branch." .. b.branch, "Menu", "folder" }
    local label = pagewin.branch_label(b, info)
    local key = "w:" .. b.id
    local hov = hot.hover == key or hot.focus == key
    local open = lw.navbar and lw.navbar.open == b.branch
    if hov then gfx.rect(x + 2, ry, w - 4, rh, "#E8EEF6") end
    st.tri(open and "down" or "right", x + st.px(8), ry + (rh - st.px(9)) / 2, st.px(9), C.ink3)
    icons.draw("folder", x + st.px(20), ry + (rh - st.px(16)) / 2, st.px(16), "#FFFFFF")
    st.textv(st.f.semi, fs, x + st.px(42), ry, w - st.px(48), rh, label, C.ink)
    if hot.focus == key then st.frame(x + 2, ry, w - 4, rh, C.focus) end
    W.zone(b, x, ry, w, rh, win, { tip = b.tooltip })
    ry = ry + rh
    for _, t in ipairs(lw.navbar and lw.navbar.tabs or {}) do
      if t.branch == b.branch then
        local tkey = "tab:" .. t.branch .. ":" .. t.index
        local sel = (t.page ~= "" and t.page == page.name) or (on_circuit and t.branch == 2 and t.index == mode_i)
        local thov = hot.hover == tkey or hot.focus == tkey
        if sel then
          gfx.rect(x + st.px(30), ry, w - st.px(34), rh, C.sel)
        elseif thov then
          gfx.rect(x + st.px(30), ry, w - st.px(34), rh, "#E8EEF6")
        end
        local ic = TAB_ICON[t.branch] and TAB_ICON[t.branch][t.index + 1] or "doc"
        icons.draw(ic, x + st.px(34), ry + (rh - st.px(16)) / 2, st.px(16), sel and "#FFFFFF" or C.blue, math.max(1, st.u * 1.3))
        st.textv(st.f.regular, fs, x + st.px(56), ry, w - st.px(62), rh, txt.label(t.label), sel and C.sel_text or C.ink)
        if hot.focus == tkey then st.frame(x + st.px(30), ry, w - st.px(34), rh, sel and "#FFFFFF" or C.focus) end
        hot.add({ key = tkey, x = x + st.px(30), y = ry, w = w - st.px(34), h = rh, win = win,
          click = function() ui.tab(t.branch, t.index) end })
        ry = ry + rh
      end
    end
  end
end

-- ---- the status bar ----

local function statusbar(ctx, win, x, y, w)
  local C = st.c
  local h = st.px(24)
  gfx.rect(x, y, w, h, C.win)
  gfx.rect(x, y, w, 1, C.sep)
  local fs = st.fs(12)
  local lw = ctx.lw
  local cells = {}
  local prof = game.profile()
  if lw.version then cells[#cells + 1] = "v" .. txt.trim(W.label_of(lw.version)) end
  if prof and prof.name ~= "" then cells[#cells + 1] = prof.name .. (lw.credits and ("  ·  " .. prof.money_text) or "") end
  local carinfo = game.car()
  if carinfo and carinfo.name ~= "" then cells[#cells + 1] = carinfo.name end
  local rx = x + w
  for _, cell in ipairs(cells) do
    local tw = math.min(st.tw(st.f.regular, fs, cell) + st.px(20), w * 0.3)
    rx = rx - tw
    gfx.rect(rx, y + 3, 1, h - 6, C.sep)
    st.textv(st.f.regular, fs, rx + st.px(10), y, tw - st.px(14), h, cell, C.ink2)
  end
  local msg = ui.message()
  if not msg or msg == "" then msg = txt.t("status.ready", "Ready") end
  local mx, mw = x + st.px(8), rx - x - st.px(12)
  st.textv(st.f.regular, fs, mx, y, mw, h, msg, msg == txt.t("status.ready", "Ready") and C.ink2 or C.warn)
  if lw.statusbtn then W.zone(lw.statusbtn, x, y, rx - x, h, win, { focusable = false }) end
  return h
end

-- ---- the window ----

-- The page's body: its own layout, else the generic one.
function pagewin.body(ctx, win, x, y, w, h)
  local l = pagewin.layouts[ctx.page.name]
  if l and l.draw then
    local ok = l.draw(ctx, win, x, y, w, h)
    if ok ~= false then return end
  end
  -- a page of settings: the settings sheet (pages/settings.lua), when it suits the page
  if not l and pagewin.auto and pagewin.auto.draw(ctx, win, x, y, w, h) then return end
  generic.draw(ctx.page, x, y, w, h, win)
end

-- The window's client: its menu bar, tool bar, tree, body, status bar.
function pagewin.draw(win, x, y, w, h)
  local ctx = pagewin.ctx
  local C = st.c
  local l = pagewin.layouts[ctx.page.name]
  -- a narrow window: no tree, the branches in the tool bar
  ctx.narrow = w < st.px(900)
  local top = y
  if not (l and l.no_menubar) then top = top + menubar(ctx, win, x, top, w) end
  if not (l and l.no_toolbar) then top = top + toolbar(ctx, win, x, top, w) end
  local sh = st.px(24)
  local bottom = y + h - sh
  statusbar(ctx, win, x, bottom, w)
  local bx = x
  local show_tree = #ctx.lw.branches > 0 and not (l and l.tree == false) and not ctx.narrow
  if show_tree then
    local tw = math.floor(math.min(st.px(230), w * 0.26))
    tree(ctx, win, x, top, tw, bottom - top)
    bx = x + tw
  end
  pagewin.body(ctx, win, bx, top, x + w - bx, bottom - top)
end

-- The page's window, created or updated, at its place (a page changed: the layout's place again).
function pagewin.ensure(ctx, place)
  local win = wm.ensure("page", {
    title = ctx.title, icon = ctx.icon, icon_bg = "#2F5D9A", tint = "blue", can_max = true, can_min = true,
    can_close = true, place = place, draw = pagewin.draw, task_label = ctx.title,
    on_close = function()
      local page = ctx.page
      if page.name == "MAIN MENU" then
        if ctx.lw.exit then ui.press(ctx.lw.exit.id) end
      elseif page.escape ~= "" then ui.enter(true) else ui.back() end
    end,
  })
  win.title, win.icon, win.task_label, win.place = ctx.title, ctx.icon, ctx.title, place
  return win
end

return pagewin
