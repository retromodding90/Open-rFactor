-- Engineer's frame around the pages: the brushed header, the station's rail (the menus' navigation bar: the game's
-- tabs grouped by branch, the series' logo, EXIT) on the pages of the main menus, the session's bar (the circuit, the
-- session and its clock, the station's tabs, "Leave track") on the pages of a session, and the footer. Every widget of
-- the page's layer it draws is the layer's own (ui.press, ui.tab); what it does not draw, main.lua puts in a row.
local chrome = {}
local st, kit, generic, C, F, px, fs
local scr

function chrome.init(env)
  st, kit, generic = env.style, env.kit, env.generic
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function chrome.resize(screen)
  scr = screen
end

-- ---- the page's layer ----

local SESSION_LAYERS = {
  ["QUICKRACE LAYER"] = true, ["ADVANCED GARAGE LAYER"] = true, ["BASIC GARAGE LAYER"] = true, ["CONTROLS_IN_GAME"] = true,
  ["MPCLIENT"] = true, ["MPHOST"] = true,
}

function chrome.kind(page)
  if page.layer == "MAIN" then return "rail" end
  if SESSION_LAYERS[page.layer] then return "session" end
  return "plain"
end

local function by_kind(page, kind, layer_only)
  for _, c in ipairs(page.controls) do
    if c.kind == kind and (not layer_only or c.layer) then return c end
  end
end
chrome.by_kind = by_kind

local function navbar_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

-- The entries of the rail: the navbar's tabs by branch, with their icons; the branch's button (LVL1..3) heads each.
local ICONS = {
  ["BASICPROFILEPAGE"] = "user", ["BASIC PAGE"] = "gear", ["VEHICLE_PAGE"] = "car",
  ["Check, then goto practice"] = "flag", ["Check, then goto grandprix"] = "calendar",
  ["Check, then goto championship"] = "cup", ["Check, then goto replay"] = "film",
  ["Check, then goto multiplayer join"] = "net", ["Check, then goto multiplayer create"] = "monitor",
  ["Check, then goto multiplayer settings"] = "wrench",
}
-- The pages a tab's code leads to (what the rail lights when one of them shows).
local CODE_PAGES = {
  ["Check, then goto practice"] = true, ["Check, then goto grandprix"] = true, ["Check, then goto championship"] = true,
}
local BRANCH_KEY = { "branch.prepare", "branch.race", "branch.online" }
local BRANCH_EN = { "Prepare", "Race", "Online" }
-- The navbar's branches in the station's order: Race first (the design's COURIR), then Prepare, then Online.
local ORDER = { 2, 1, 3 }

function chrome.rail_entries(page)
  local nb = navbar_of(page)
  local groups = {}
  if not nb then return groups, nb end
  local branch_btn = {}
  for _, c in ipairs(page.controls) do
    if c.branch then branch_btn[c.branch] = c end
  end
  for _, b in ipairs(ORDER) do
    local g = { branch = b, title = lang.t(BRANCH_KEY[b], BRANCH_EN[b]), button = branch_btn[b], items = {} }
    for _, t in ipairs(nb.tabs or {}) do
      if t.branch == b then
        g.items[#g.items + 1] = { tab = t, label = t.label, icon = ICONS[t.page ~= "" and t.page or t.code] or ICONS[t.code] or "gear" }
      end
    end
    if #g.items > 0 then groups[#groups + 1] = g end
  end
  return groups, nb
end

-- The rail: x, y, w, h; big (the main menu's own entries, 44 high) or not; current(item) lights an entry.
-- Returns the y under its entries.
function chrome.rail_menu(page, x, y, w, row_h, current, opts)
  opts = opts or {}
  local groups = chrome.rail_entries(page)
  local cy = y
  local n = 0
  local cols = opts.cols or 1
  local cw = cols > 1 and (w - px(10) * (cols - 1)) / cols or w
  for gi, g in ipairs(groups) do
    if gi > 1 then cy = cy + px(opts.gap or 10) end
    -- the group's caption: the branch's own button (it opens the branch in the game's bar)
    local key = "br" .. g.branch
    local ch = px(24)
    if g.button then
      kit.hit({ key = key, x = x, y = cy, w = w, h = ch, id = g.button.id, nav = false, act = function() ui.press(g.button.id) end })
    end
    st.caption(x + px(18), cy + px(4), g.title, kit.hot(key) and C.text2 or C.label)
    cy = cy + ch + px(2)
    local col = 0
    for _, it in ipairs(g.items) do
      n = n + 1
      local ix = x + col * (cw + px(10))
      local on = current and current(it.tab) or false
      local ikey = "rail" .. it.tab.branch .. "." .. it.tab.index
      local hot, foc = kit.hot(ikey), kit.focused(ikey)
      if on then
        gfx.gradient(ix, cy, cw, row_h, C.accent_a18, C.accent_a0, false)
        gfx.rect(ix, cy, px(3), row_h, C.accent)
      elseif hot or foc then
        gfx.gradient(ix, cy, cw, row_h, "#FFFFFF12", "#FFFFFF00", false)
      end
      if foc then st.frame(ix, cy, cw, row_h, C.accent_line) end
      local isz = math.min(px(18), row_h - px(8))
      st.icon(it.icon, ix + px(18), cy + (row_h - isz) / 2, isz, on and "#FFFFFF" or "#D2D8DE")
      local kw = 0
      if opts.keys and n <= 9 and cw > px(190) then
        kw = st.keycap(ix + cw - px(16), cy + (row_h - st.line_h(F.mono_m, fs(11)) - px(4)) / 2, tostring(n), C.label, C.btn_line, 11, true) + px(10)
      end
      local font = on and F.bold or F.medium
      local lx = ix + px(18) + isz + px(12)
      local lw = ix + cw - px(14) - kw - lx
      local label = it.label
      local fz = st.fit_size(font, fs(opts.size or 15), label, lw)
      st.vtext(font, fz, lx, cy, row_h, gfx.fit(font, fz, label, lw), on and "#FFFFFF" or "#D2D8DE")
      local tab = it.tab
      kit.hit({ key = ikey, x = ix, y = cy, w = cw, h = row_h, act = function()
        if tab.page and tab.page ~= "" then kit.titles[tab.page] = tab.label end
        kit.last_tab = tab
        ui.tab(tab.branch, tab.index)
      end })
      it.n = n
      if cols > 1 then
        col = col + 1
        if col == cols then col = 0 cy = cy + row_h end
      else
        cy = cy + row_h
      end
    end
    if col ~= 0 then cy = cy + row_h end
  end
  return cy, groups
end

-- The entry a page belongs to: the tab that opens it, or the last tab pressed when a code led here.
function chrome.current_tab(page)
  return function(tab)
    if tab.page and tab.page ~= "" then return tab.page == page.name end
    return kit.last_tab ~= nil and kit.last_tab.code == tab.code and CODE_PAGES[tab.code] and page.name ~= "MAIN MENU"
  end
end

-- The layer's EXIT (QUIT) as the rail's last entry.
function chrome.exit_entry(page, x, y, w, h)
  local c = by_kind(page, "APP_BUTTON_EXITGAME")
  if not c then return end
  local key = kit.key_of(c)
  local hot, foc = kit.hot(key), kit.focused(key)
  if hot or foc then gfx.gradient(x, y, w, h, "#FF5D5D24", "#FF5D5D00", false) end
  if foc then st.frame(x, y, w, h, C.accent_line) end
  local isz = math.min(px(18), h - px(8))
  st.icon("exit", x + px(18), y + (h - isz) / 2, isz, hot and C.bad or C.muted)
  local label = kit.label_of(c)
  local fz = st.fit_size(F.medium, fs(14), label, w - px(60))
  st.vtext(F.medium, fz, x + px(18) + isz + px(12), y, h, label, hot and C.text or C.muted)
  kit.hit({ key = key, x = x, y = y, w = w, h = h, id = c.id, act = function() kit.press(c) end })
end

-- The series' logo (the layer's picture of the game's series: a file of the game).
function chrome.series_logo(page, x, y, size)
  local c = by_kind(page, "APP_PICTURE_GAMEICONDISPLAY")
  if not c or not c.images then return false end
  for _, im in ipairs(c.images) do
    if im.file then
      st.well(x, y, size, size)
      gfx.game_image(im.name, x + px(6), y + px(6), size - px(12), size - px(12))
      return true
    end
  end
  return false
end

-- The rail of the main menus' pages (every MAIN page but the main menu, which lays out its own): returns its width.
function chrome.rail(page, body)
  local cls = scr.class
  local w = cls == "compact" and px(220) or px(260)
  if cls == "stacked" then return 0 end
  st.panel(body.x, body.y, w, body.h, { shadow = true })
  local y = body.y + px(14)
  local logo = math.min(px(110), w - px(32))
  if body.h > px(640) and chrome.series_logo(page, body.x + (w - logo) / 2, y, logo) then y = y + logo + px(14) end
  local row_h = body.h > px(700) and px(40) or px(34)
  local bottom = chrome.rail_menu(page, body.x, y, w, row_h, chrome.current_tab(page), { size = 14, gap = 6 })
  local eh = px(40)
  if bottom + eh < body.y + body.h - px(6) then
    gfx.rect(body.x + px(16), body.y + body.h - eh - px(12), w - px(32), 1, C.row_line)
    chrome.exit_entry(page, body.x, body.y + body.h - eh - px(8), w, eh)
  end
  return w + px(20)
end

-- The rail in portrait: the entries as a strip of two rows at the top. Returns its height.
function chrome.rail_strip(page, body)
  local groups = chrome.rail_entries(page)
  local items = {}
  for _, g in ipairs(groups) do
    for _, it in ipairs(g.items) do items[#items + 1] = it end
  end
  local exit = by_kind(page, "APP_BUTTON_EXITGAME")
  local n = #items + (exit and 1 or 0)
  if n == 0 then return 0 end
  local cols = math.ceil(n / 2)
  local bw = (body.w - px(8) * (cols - 1)) / cols
  local bh = px(56)
  local cur = chrome.current_tab(page)
  for i, it in ipairs(items) do
    local col, row = (i - 1) % cols, math.floor((i - 1) / cols)
    local x, y = body.x + col * (bw + px(8)), body.y + row * (bh + px(8))
    local key = "rail" .. it.tab.branch .. "." .. it.tab.index
    local on = cur(it.tab)
    st.rbox(x, y, bw, bh, px(4), on and C.accent or (kit.focused(key) and C.accent_line or C.panel_line),
      on and { "#0B2A36", "#0B2A36" } or (kit.hot(key) and { C.btn_hot_top, C.btn_hot_bot } or { C.panel_top, C.panel_bot }))
    local isz = px(18)
    st.icon(it.icon, x + (bw - isz) / 2, y + px(8), isz, on and "#FFFFFF" or "#D2D8DE")
    local fz = st.fit_size(F.medium, fs(12), it.label, bw - px(8))
    gfx.text(F.medium, fz, x, y + px(30), gfx.fit(F.medium, fz, it.label, bw - px(6)), on and "#FFFFFF" or C.text2, "center", bw)
    local tab = it.tab
    kit.hit({ key = key, x = x, y = y, w = bw, h = bh, act = function()
      if tab.page and tab.page ~= "" then kit.titles[tab.page] = tab.label end
      kit.last_tab = tab
      ui.tab(tab.branch, tab.index)
    end })
  end
  if exit then
    local i = #items + 1
    local col, row = (i - 1) % cols, math.floor((i - 1) / cols)
    local x, y = body.x + col * (bw + px(8)), body.y + row * (bh + px(8))
    local key = kit.key_of(exit)
    st.rbox(x, y, bw, bh, px(4), kit.focused(key) and C.accent_line or C.panel_line, kit.hot(key) and { "#3A1E22", "#1E1416" } or { C.panel_top, C.panel_bot })
    st.icon("exit", x + (bw - px(18)) / 2, y + px(8), px(18), C.muted)
    local label = kit.label_of(exit)
    local fz = st.fit_size(F.medium, fs(12), label, bw - px(8))
    gfx.text(F.medium, fz, x, y + px(30), gfx.fit(F.medium, fz, label, bw - px(6)), C.text2, "center", bw)
    kit.hit({ key = key, x = x, y = y, w = bw, h = bh, id = exit.id, act = function() kit.press(exit) end })
  end
  -- the branches' own buttons: their regions on the strip's captions (they open the branch in the game's bar)
  for _, g in ipairs(groups) do
    if g.button then kit.hit({ key = "br" .. g.branch, x = body.x, y = body.y, w = 1, h = 1, id = g.button.id, nav = false, act = function() ui.press(g.button.id) end }) end
  end
  return 2 * bh + px(8) + px(14)
end

-- ---- the session's bar ----

-- The station's tabs of a session's page, as the game's strip has them (its row at the top of the page): the buttons
-- (the page's and the layer's: MONITOR, CONDITIONS, GARAGE, SETTINGS...) take a press, the page's own label is the tab
-- lit (the game writes the page shown as a label there). Ordered as the game's strip.
function chrome.session_tabs(page)
  local tabs = {}
  for _, c in ipairs(page.controls) do
    if c.y >= 28 and c.y <= 40 and c.h <= 26 and c.x >= 270 and c.state ~= "disabled" then
      local label = kit.label_of(c)
      if label ~= "" and (c.type == "button" or (c.type == "text" and not c.layer)) then
        tabs[#tabs + 1] = { c = c, x = c.x, on = c.type == "text" }
      end
    end
  end
  table.sort(tabs, function(a, b) return a.x < b.x end)
  return tabs
end

-- The session's header: OPEN·rFACTOR, the circuit · the session · the clock, the station's tabs, "Leave track".
function chrome.session_header(page, x, w, extra_tabs)
  local h = px(56)
  st.brushed(0, 0, scr.w, h)
  local tx = x + px(24)
  local tz = fs(22)
  local ty = (h - st.line_h(F.black, tz)) / 2
  local w1 = gfx.text(F.black, tz, tx, ty, "OPEN", C.text)
  local w2 = gfx.text(F.black, tz, tx + w1, ty, "·", C.accent)
  local w3 = gfx.text(F.black, tz, tx + w1 + w2, ty, "rFACTOR", C.text)
  tx = tx + w1 + w2 + w3 + px(18)
  gfx.rect(tx, (h - px(26)) / 2, 1, px(26), C.head_line)
  tx = tx + px(18)
  local right = x + w - px(20)
  -- "Leave track" (the layer's BACKTOMAIN), at the right
  local back = by_kind(page, "APP_BUTTON_BACKTOMAIN")
  if back then
    local label = kit.label_of(back)
    local bw = math.min(px(200), gfx.measure(F.semi, fs(13), label) + px(28))
    kit.button(back, right - bw, (h - px(32)) / 2, bw, px(32), { label = label, size = 13, font = F.semi })
    right = right - bw - px(14)
  end
  -- the station's tabs
  local tabs = chrome.session_tabs(page)
  if extra_tabs then
    for _, t in ipairs(extra_tabs) do tabs[#tabs + 1] = t end
  end
  local tz2 = fs(14)
  local total = 0
  for _, t in ipairs(tabs) do
    t.w = gfx.measure(F.bold, tz2, t.label or kit.label_of(t.c)) + px(36)
    total = total + t.w
  end
  local room = right - tx - px(200)
  if total > room and #tabs > 0 then
    local k = room / total
    for _, t in ipairs(tabs) do t.w = math.max(px(60), t.w * k) end
    total = room
  end
  local bx = right - total
  for _, t in ipairs(tabs) do
    local key = t.c and kit.key_of(t.c) or t.key
    st.tab(bx, 0, t.w, h - 1, t.label or kit.label_of(t.c), t.on, kit.hot(key) or kit.focused(key))
    local c = t.c
    if t.act then
      kit.hit({ key = key, x = bx, y = 0, w = t.w, h = h - 1, act = t.act })
    elseif not t.on then
      kit.hit({ key = key, x = bx, y = 0, w = t.w, h = h - 1, id = c.id, act = function() kit.press(c) end })
    end
    bx = bx + t.w
  end
  right = right - total - px(12)
  -- the circuit, the session, the clock
  local track = kit.label_of(by_kind(page, "APP_TEXTVALUE_CURRENTTRACK"))
  if track == "" then
    local t = game.track()
    track = t and t.name or ""
  end
  local s = game.session()
  local parts = { track }
  if s and s.active and s.name and s.name ~= "" then parts[#parts + 1] = s.name end
  local info = table.concat(parts, " · ")
  local clock = s and s.active and s.clock or ""
  local cz = fs(14)
  local cw = clock ~= "" and gfx.measure(F.mono_m, cz, clock) + px(10) or 0
  -- the design's flag chip (the race's green flag)
  local flag = (s and s.active and s.green) and lang.upper(lang.t("flag.green", "Green flag")) or nil
  local fw = flag and gfx.measure(F.mono_m, fs(12), flag) + px(32) or 0
  local avail = right - tx - cw - fw
  if avail > px(60) then
    local iw = gfx.text(F.medium, cz, tx, (h - st.line_h(F.medium, cz)) / 2, gfx.fit(F.medium, cz, info, avail), C.text2)
    if clock ~= "" then gfx.text(F.mono_m, cz, tx + iw + px(10), (h - st.line_h(F.mono_m, cz)) / 2, clock, C.accent) end
    if flag then
      local fx = tx + math.min(iw, avail) + cw + px(14)
      local ch = px(26)
      st.rbox(fx, (h - ch) / 2, fw - px(10), ch, px(3), C.good, C.good_dark)
      gfx.text(F.mono_m, fs(12), fx + px(11), (h - st.line_h(F.mono_m, fs(12))) / 2, flag, C.good_text)
    end
  end
  return h + 1
end

return chrome
