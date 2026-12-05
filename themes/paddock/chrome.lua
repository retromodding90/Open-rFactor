-- Paddock's frame around the pages: the studio's header in the menus (the brand, the game's three branches and their
-- tabs, the profile, Exit), the session's bar on the track (the session, its clock with the broadcast's LIVE, the
-- weather, the session's tabs, Leave track and Drive) and the footer (the game's message line as a news flash, else the
-- ticker). The widgets of the pages' layers it draws (the branches, Exit, the profile's texts, the message...) are
-- "consumed": the page's layout leaves them out.
local chrome = {}

local st, C, F, W, B
local scr

function chrome.init(style, widgets, broadcast)
  st, W, B = style, widgets, broadcast
  C, F = style.color, style.font
end

function chrome.resize(screen)
  scr = screen
end

local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end
chrome.trim = trim

-- ---- which part of the menus a page belongs to (the branch and tab the sub-navigation marks) ----

local function starts(name, prefix)
  return name:sub(1, #prefix) == prefix
end

-- The navbar's branch and tab of a page of the menus (nil: the home page, the exit).
function chrome.section(name)
  if name == "MAIN MENU" or name == "EXIT GAME" then return nil end
  if starts(name, "REPLAY") or name == "DELETE REPLAY" or name == "RENAME REPLAY" then return 2, 3 end
  if starts(name, "CAREER") or starts(name, "CHAMPIONSHIP") then return 2, 2 end
  if name == "SELECTCIRCUITPAGE" or name == "TRACK INFORMATION" or starts(name, "CIRCUIT") or starts(name, "CICUIT")
    or name == "OPPONENT INFORMATION" or name == "FILTER VEHILES" or name == "NO_OPPONENTS" then
    local m = game.mode()
    if m == "testday" then return 2, 0 end
    if m == "championship" then return 2, 2 end
    if m == "multiplayer" then return 3, 1 end
    return 2, 1
  end
  if name == "MULTIPLAYER_CREATEGAME" or starts(name, "MPRULES") or name == "MP RULES SETTINGS 2" then return 3, 1 end
  if name == "MPSETTINGS" then return 3, 2 end
  if starts(name, "MPLOBBY") or name == "MPINTERNET" or name == "MULTIPLAYER ADD SERVER" or starts(name, "CLIENT")
    or name:find("JOIN") or name == "MPCONNECTION" or name == "MULTI CLIENT PASSWORD ENTRY" then return 3, 0 end
  if name == "BASICPROFILEPAGE" or starts(name, "PROFILE") or name == "DELETE PROFILE" or name == "R_FACTOR_DELETE_PROFILE" then return 1, 0 end
  if name == "BASIC PAGE" or starts(name, "ADVANCED") or name == "ADVDISPLAYWORLDPAGE" or name == "FORCEFEEDBACK"
    or name == "CONTROL 2 DEADZONE" or name == "NAME CONTROLLER" then return 1, 1 end
  if starts(name, "VEHICLE") or name == "OWNED_VEHICLE_PAGE" then return 1, 2 end
  return nil
end

-- The three branches of the game's navbar, in the theme's words.
local branch_key = { "nav.customize", "nav.race", "nav.online" }
local branch_default = { "Customise", "Racing", "Online" }

function chrome.branch_name(b)
  return lang.t(branch_key[b], branch_default[b])
end

-- The widgets of a page's layer (and the page) the frame takes, by kind.
local function find(page, kind, layer_only)
  for _, c in ipairs(page.controls) do
    if c.kind == kind and (not layer_only or c.layer) then return c end
  end
end

local function navbar_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

-- ---- the profile's badge ----

local function profile_chip(xr, y, h, dark)
  local prof = game.profile()
  if not prof or (prof.name or "") == "" then return xr end
  local ns, ms = px(15), px(13)
  local credits = (prof.money_text or "") .. " " .. lang.t("credits", "credits")
  local tw = math.max((gfx.measure(F.semi, ns, prof.name)), (gfx.measure(F.body, ms, credits)))
  local r = sz(20)
  local x = xr - tw
  local lh1, lh2 = st.lh(F.semi, ns), st.lh(F.body, ms)
  local ty = y + (h - lh1 - lh2) / 2
  gfx.text(F.semi, ns, x, ty, prof.name, dark and C.on_dark or C.ink)
  gfx.text(F.body, ms, x, ty + lh1, credits, dark and C.on_dark2 or C.muted)
  local cx = x - sz(12) - r
  st.circle(cx, y + h / 2, r, dark and C.surface or C.dark)
  st.text_in(F.bold, px(15), cx - r, y + h / 2 - r, 2 * r, 2 * r, st.initials(prof.name), dark and C.ink or C.on_dark, "center")
  return cx - r
end

-- ---- the menus' header ----

-- A row of the sub-navigation: the tabs of a branch (the navbar's), the current one underlined.
local function subnav(nb, branch, x, y, w, h, current_tab)
  local fs = px(14)
  local tx = x
  for _, t in ipairs(nb.tabs) do
    if t.branch == branch then
      local label = lang.upper(trim(t.label))
      local tw = gfx.measure(F.semi, fs, label) + sz(28)
      if tx + tw > x + w then break end
      local key = "tab" .. t.branch .. "." .. t.index
      local sel = current_tab == t.index
      if sel then gfx.rect(tx + sz(10), y + h - sz(3), tw - sz(20), sz(3), C.accent) end
      if W.is_hover(key) and not sel then gfx.rect(tx + sz(10), y + h - sz(2), tw - sz(20), sz(2), C.line) end
      st.text_in(sel and F.bold or F.semi, fs, tx, y, tw, h, label, sel and C.ink or C.muted, "center")
      W.hot(key, tx, y, tw, h, function()
        W.set_title(t.page ~= "" and t.page or key, trim(t.label))
        ui.tab(t.branch, t.index)
      end)
      if W.is_focus(key) then W.focus_ring(tx, y, tw, h, sz(6)) end
      tx = tx + tw
    end
  end
end

-- The header of the menus' pages: returns its height. consumed[id] marks the layer's widgets it drew.
function chrome.menus_header(page, consumed)
  local safe = scr.safe
  local nb = navbar_of(page)
  local branches = {}
  W.shared.logo = nil
  for _, c in ipairs(page.controls) do
    if c.layer and c.kind == "APP_PICTURE_GAMEICONDISPLAY" then W.shared.logo = c end
    if c.type == "button" and c.branch and c.layer then branches[c.branch] = c end
    if c.layer and (c.kind == "APP_TEXTVALUE_PROFILENAME" or c.kind == "APP_TEXTVALUE_CAREERCREDITS" or c.kind == "APP_PICTURE_GAMEICONDISPLAY"
      or c.kind == "GENERIC_STATIC_PICTURE" or c.type == "navbar") then
      consumed[c.id] = true
    end
  end
  local h1 = sz(72)
  local narrow = scr.class == "stacked" or scr.class == "compact"
  local pad = sz(narrow and 20 or 40)
  local x0, x1 = safe.x + pad, safe.x + safe.w - pad
  -- the brand
  local bs = px(22)
  local bw = gfx.measure(F.display, bs, "Open rFactor")
  -- the nav items: Home and the three branches
  local items = { { key = "home", label = lang.upper(lang.t("nav.home", "Home")) } }
  for b = 1, 3 do
    local c = branches[b]
    if c then
      -- the theme's word for the branch (the game writes its branches' names on its pictures only: its dictionary
      -- has no translation of them)
      items[#items + 1] = { c = c, b = b, label = lang.upper(chrome.branch_name(b)) }
    end
  end
  local fs = px(15)
  local nav_w = 0
  for _, it in ipairs(items) do
    it.w = gfx.measure(F.semi, fs, it.label) + sz(32)
    nav_w = nav_w + it.w + sz(6)
  end
  -- the right: Exit and the profile
  local exit = find(page, "APP_BUTTON_EXITGAME", true)
  local exit_label = exit and trim(W.label(exit)) or ""
  local ew = exit and (gfx.measure(F.semi, px(14), exit_label) + sz(28) + px(14)) or 0
  local prof_w = sz(240)
  local one_row = x0 + bw + sz(36) + nav_w + sz(24) + prof_w + ew <= x1
  local total = h1
  local nav_y, nav_h = 0, h1
  if not one_row then
    total = h1 + sz(52)
    nav_y, nav_h = h1, sz(52)
  end
  local open = nb and nb.open or 0
  local sb, stab = chrome.section(page.name)
  local sub_branch = (open and open > 0) and open or sb
  local sub_h = (nb and sub_branch) and sz(46) or 0
  total = total + sub_h
  gfx.rect(0, 0, scr.w, total, C.surface)
  gfx.rect(0, total - 1, scr.w, 1, C.line)
  if not one_row then gfx.rect(safe.x, h1 - 1, safe.w, 1, C.row) end
  if sub_h > 0 then gfx.rect(safe.x, total - sub_h, safe.w, 1, C.row) end
  st.text_in(F.display, bs, x0, 0, bw + 4, h1, "Open rFactor", C.ink)
  -- the nav
  local nx = one_row and (x0 + bw + sz(36)) or x0
  local ny = one_row and 0 or nav_y
  for _, it in ipairs(items) do
    local sel
    if it.key == "home" then
      sel = page.name == "MAIN MENU" and open == 0
      local key = "home"
      if sel then gfx.rect(nx + sz(8), ny + nav_h - sz(3), it.w - sz(16), sz(3), C.accent) end
      if W.is_hover(key) and not sel then gfx.rect(nx + sz(8), ny + nav_h - sz(2), it.w - sz(16), sz(2), C.line) end
      st.text_in(sel and F.semi or F.medium, fs, nx, ny, it.w, nav_h, it.label, sel and C.ink or C.muted, "center")
      W.hot(key, nx, ny, it.w, nav_h, function() ui.open("MAIN MENU") end)
      if W.is_focus(key) then W.focus_ring(nx, ny + sz(10), it.w, nav_h - sz(20), sz(6)) end
    else
      sel = (open and open > 0) and open == it.b or (not (open and open > 0) and sb == it.b)
      W.button(it.c, nx, ny, it.w, nav_h, { tab = true, selected = sel, label = it.label, size = fs })
      consumed[it.c.id] = true
    end
    nx = nx + it.w + sz(6)
  end
  -- Exit and the profile
  local rx = x1
  if exit then
    local eh = sz(40)
    local exl = rx - ew
    W.button(exit, exl, (h1 - eh) / 2, ew, eh, { label = exit_label, size = px(14), ghost = true,
      icon = function(ix, iy, ih, col) B.power_icon(ix, iy, ih, col) end })
    consumed[exit.id] = true
    rx = exl - sz(20)
  end
  if one_row or not narrow or rx - x0 > sz(200) then
    local minx = one_row and (nx + sz(12)) or (x0 + bw + sz(24))
    if rx - minx > sz(120) then profile_chip(rx, 0, h1) end
  end
  if sub_h > 0 then
    local cur = (sub_branch == sb) and stab or nil
    subnav(nb, sub_branch, x0 - sz(10), total - sub_h, x1 - x0 + sz(10), sub_h, cur)
  end
  return total
end

-- ---- the session's bar (the pages of a session: the monitor, the garage, the options in the session) ----

-- The tabs of a session's page: its buttons at the top (MONITOR, CONDITIONS, GARAGE, SETTINGS) and the page's own
-- label among them (the current one).
function chrome.session_tabs(page, consumed)
  local tabs = {}
  for _, c in ipairs(page.controls) do
    if c.y < 58 and c.h <= 26 and c.x > 250 then
      if (c.type == "button" and (c.targets[1] or c.kind == "APP_BUTTON_BASICCONTROLNAV") and trim(W.label(c)) ~= ""
        and c.kind ~= "APP_BUTTON_BACKTOMAIN" and c.kind ~= "APP_BUTTON_EXITGAME") then
        tabs[#tabs + 1] = { c = c, x = c.x }
        consumed[c.id] = true
      elseif c.type == "text" and not c.layer and trim(W.label(c)) ~= "" then
        tabs[#tabs + 1] = { label = trim(W.label(c)), x = c.x, current = true }
        consumed[c.id] = true
      elseif c.type == "text" and c.layer then
        consumed[c.id] = true
        -- the garage's and the settings' own tab in the session (a text of their layer)
        local want = page.layer == "ADVANCED GARAGE LAYER" and 605 or page.layer == "CONTROLS_IN_GAME" and 705 or nil
        if want and math.abs(c.x - want) < 30 and trim(W.label(c)) ~= "" then
          tabs[#tabs + 1] = { label = trim(W.label(c)), x = c.x, current = true }
        end
      end
    end
  end
  table.sort(tabs, function(a, b) return a.x < b.x end)
  return tabs
end

-- The session's bar: returns its height. opts.drive: draw Leave track and Drive in it (the pages without them below).
function chrome.session_header(page, consumed, opts)
  opts = opts or {}
  local safe = scr.safe
  local narrow = scr.class == "stacked" or scr.class == "compact"
  local pad = sz(narrow and 20 or 40)
  local x0, x1 = safe.x + pad, safe.x + safe.w - pad
  local h = sz(76)
  local sess = game.session() or {}
  local track
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_TEXTVALUE_CURRENTTRACK" and c.layer then
      track = trim(W.label(c))
      consumed[c.id] = true
    elseif c.layer and (c.type == "picture" or c.type == "video") then
      consumed[c.id] = true
    end
  end
  if not track or track == "" then track = (game.track() or {}).name or "" end
  local tabs = chrome.session_tabs(page, consumed)
  -- the right: the tabs (a segmented group), Leave track
  local leave = find(page, "APP_BUTTON_BACKTOMAIN", true)
  local fs = px(15)
  local tw_total = 0
  for _, t in ipairs(tabs) do
    t.label = t.label or trim(W.label(t.c))
    t.w = gfx.measure(F.semi, fs, t.label) + sz(36)
    tw_total = tw_total + t.w + sz(4)
  end
  local drawn_leave = leave and not opts.keep_leave
  local leave_w = drawn_leave and (gfx.measure(F.semi, px(14), trim(W.label(leave))) + sz(32)) or 0
  local right_w = tw_total + (leave_w > 0 and (leave_w + sz(16)) or 0)
  local track_w = gfx.measure(F.display, px(26), track)
  local clock_w = sess.active and sz(190) or 0
  local rows2 = narrow or (x0 + math.min(track_w, sz(260)) + clock_w + sz(40) + right_w > x1)
  local total = rows2 and (h + sz(56)) or h
  gfx.rect(0, 0, scr.w, total, C.surface)
  gfx.rect(0, total - 1, scr.w, 1, C.line)
  -- the session and the track
  local ss = px(13)
  local name = sess.name or lang.t("session", "Session")
  local lh1, lh2 = st.lh(F.semi, ss), st.lh(F.display, px(26))
  local ty = (h - lh1 - lh2) / 2
  local tmax = (rows2 and (x1 - x0) or (x1 - x0 - right_w - sz(24))) - clock_w - sz(28)
  local tw = math.max(sz(80), math.min(track_w, tmax))
  gfx.text(F.semi, ss, x0, ty, gfx.fit(F.semi, ss, name, math.max(tw, sz(160))), C.muted)
  gfx.text(F.display, px(26), x0, ty + lh1, gfx.fit(F.display, px(26), track, tw), C.ink)
  local cx = x0 + tw + sz(28)
  -- the clock with LIVE (the broadcast's), the weather
  local chips_end = rows2 and x1 or (x1 - right_w - sz(24))
  if sess.active and cx + sz(150) <= chips_end then
    cx = B.clock_chip(cx, (h - sz(44)) / 2, sz(44), sess) + sz(12)
    B.weather_chips(cx, (h - sz(36)) / 2, sz(36), chips_end)
  end
  -- the tabs
  local gy = rows2 and (h + sz(8)) or (h - sz(48)) / 2
  local gx = rows2 and x0 or (x1 - leave_w - sz(16) - tw_total - sz(8))
  if #tabs > 0 then
    st.round(gx, gy, tw_total + sz(4), sz(48), sz(12), C.soft)
    local tx = gx + sz(4)
    for _, t in ipairs(tabs) do
      if t.c then
        W.button(t.c, tx, gy + sz(4), t.w, sz(40), { pill = true, selected = false, label = t.label, size = fs })
      else
        st.card(tx, gy + sz(4), t.w, sz(40), sz(9), C.surface, C.line)
        st.text_in(F.semi, fs, tx, gy + sz(4), t.w, sz(40), t.label, C.ink, "center")
      end
      tx = tx + t.w + sz(4)
    end
  end
  if drawn_leave then
    local lx = x1 - leave_w
    local ly = rows2 and (h + sz(8)) or (h - sz(44)) / 2
    W.button(leave, lx, ly, leave_w, sz(44), { label = trim(W.label(leave)), size = px(14), ghost = true })
    consumed[leave.id] = true
  end
  return total
end

-- ---- the replay studio's bar ----

function chrome.replay_header(page, consumed)
  local safe = scr.safe
  local pad = sz(scr.class == "stacked" and 16 or 40)
  local x0, x1 = safe.x + pad, safe.x + safe.w - pad
  local h = sz(60)
  for _, c in ipairs(page.controls) do
    if c.layer then consumed[c.id] = true end
  end
  gfx.rect(0, 0, scr.w, h, C.dark)
  local bs = px(20)
  local bw = gfx.measure(F.display, bs, "Open rFactor")
  st.text_in(F.display, bs, x0, 0, bw + 4, h, "Open rFactor", C.on_dark)
  local title = lang.t("replay_studio", "Replay studio")
  st.text_in(F.semi, px(15), x0 + bw + sz(24), 0, x1 - x0 - bw - sz(160), h, title, C.on_dark2)
  local word = lang.upper(lang.t("replay", "Replay"))
  local ls = px(12)
  local lw = gfx.measure(F.bold, ls, word) + sz(30)
  st.round(x1 - lw, (h - sz(28)) / 2, lw, sz(28), sz(6), C.dark2)
  st.circle(x1 - lw + sz(13), h / 2, sz(4), C.slow)
  st.text_in(F.bold, ls, x1 - lw + sz(22), (h - sz(28)) / 2, lw - sz(26), sz(28), word, C.on_dark)
  return h
end

-- ---- the footer: the message line, the ticker ----

function chrome.footer(page, consumed, ticker_items)
  local safe = scr.safe
  local h = sz(34)
  local y = scr.h - h
  local msg = trim(ui.message())
  local bar
  for _, c in ipairs(page.controls) do
    if c.layer and (c.kind == "APP_TEXTVALUE_GAMEMESSAGE" or c.kind == "APP_TEXTVALUE_GAMEVERSION" or (c.kind == "GENERIC_TEXT_ALIGN_RIGHT" and c.y > 560)) then
      consumed[c.id] = true
    end
    if c.layer and c.type == "button" and c.kind == "GENERIC_BUTTON_NORMAL" and c.y > 560 and trim(W.label(c)) == "" and not c.targets[1] then
      bar = c
      consumed[c.id] = true
    end
  end
  gfx.rect(0, y, scr.w, h, C.dark)
  local pad = sz(scr.class == "stacked" and 16 or 40)
  local x0, x1 = safe.x + pad, safe.x + safe.w - pad
  local vs = px(12)
  local version = "rFactor 1.255 · Open-rFactor"
  local vw = gfx.measure(F.medium, vs, version)
  local show_version = (x1 - x0) > vw * 3
  if show_version then st.text_in(F.medium, vs, x1 - vw, y, vw, h, version, C.on_dark2, "right") end
  local tx1 = show_version and (x1 - vw - sz(24)) or x1
  if bar then
    -- the game's bar under the message (a press there is the game's)
    W.region(bar, x0, y, tx1 - x0, h)
  end
  if msg ~= "" then
    B.flash(x0, y, tx1 - x0, h, msg)
  else
    B.ticker(x0, y, tx1 - x0, h, ticker_items)
  end
  return h
end

return chrome
