-- Telemetry (design E), a menu theme of Open-rFactor (docs/MODDING_THEMES.md; its own page: docs/themes/TELEMETRY.md).
-- Machined metal and data screens. Every page of the game is drawn in the theme's frame (frame.lua: the header, the row
-- of tabs, the machined panel, the footer's dashboard and its round red button); the important pages have layouts of
-- their own (pages/*.lua), every other page the theme's generic layout (generic.lua) inside the panel. The theme adds
-- data views (data.lua): the laps and sectors of every car, the comparisons, the setup's changes, the speed trace.
local st = require("style")
local generic = require("generic")
local frame = require("frame")
local data = require("data")
local kit = require("kit")

local C, F = st.color, st.font
local scr = sys.screen()
local layouts = {}     -- page name -> its own layout module (draw(page, ctx), input(ev, page))
local layout_input = nil
local view = nil       -- a view of the theme's own over a page ("timing": the timing sheet over the monitor)
local dialog_keys = {} -- this frame's keys of a dialog
local version_text = ""
local current_ctx = nil -- the frame of the page drawn last (its round button for the pad's triangle)
local pending = nil     -- the main menu's launch: the mode's circuit page, then its LOAD CIRCUIT
local debug = { on = false } -- a test copy's helper (below)

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end

generic.init(st)
frame.init(st)
kit.init(st, generic)

-- ---- the pages' groups ----

local SESSION_LAYERS = {
  ["QUICKRACE LAYER"] = true, ["ADVANCED GARAGE LAYER"] = true, ["BASIC GARAGE LAYER"] = true,
  ["CONTROLS_IN_GAME"] = true, ["MPCLIENT"] = true, ["MPHOST"] = true,
}
local GARAGE_LAYERS = { ["ADVANCED GARAGE LAYER"] = true, ["BASIC GARAGE LAYER"] = true }
local OPTION_PAGES = {
  ["BASIC PAGE"] = 1, ["ADVDISPLAYWORLDPAGE"] = 1, ["ADVANCED SOUND"] = 1, ["ADVANCED DIFFICULTY"] = 1, ["ADVANCEDRULESPAGE"] = 1,
  ["ADVANCED CONTROLS MAPPING AND KEYBOARD"] = 2, ["ADVANCED CONTROL 1"] = 2, ["ADVANCED CONTROL 2"] = 2,
  ["ADVANCED CONTROL1_DEADZONE"] = 2, ["CONTROL 2 DEADZONE"] = 2, ["ADVANCED KEYBOARD"] = 2, ["FORCEFEEDBACK"] = 2,
}
local INGAME_PAGES = {
  ["BASIC_IN_GAME"] = 1, ["DISPLAY_IN_GAME"] = 1, ["SOUND_IN_GAME"] = 1, ["DIFFICULTY_IN_GAME"] = 1, ["RULES_IN_GAME"] = 1,
  ["CONTROLS_MAPPING"] = 2, ["CONTROLLER_ONE"] = 2, ["CONTROLLER_TWO"] = 2, ["CONTROLLER_ONE_DEADZONE"] = 2,
  ["CONTROLLER_TWO_DEADZONE"] = 2, ["RATES"] = 2, ["FORCEFEEDBACK_IN_GAME"] = 2,
}
local VEHICLE_PAGES = { ["VEHICLE_PAGE"] = true, ["VEHICLE_PAGE_INFORMATION"] = true, ["VEHICLE_PAGE_SKINS"] = true,
  ["VEHICLE_PAGE_PARTS"] = true, ["OWNED_VEHICLE_PAGE"] = true, ["VEHICLE DEV ONLY"] = true }
local CIRCUIT_PAGES = { ["SELECTCIRCUITPAGE"] = true, ["CIRCUIT INFORMATION"] = true, ["OPPONENT INFORMATION"] = true,
  ["CIRCUIT_WEATHER"] = true, ["CIRCUIT_WEATHER_QUAL"] = true, ["CIRCUIT_WEATHER_WARMUP"] = true, ["CICUIT_WEATHER_RACE"] = true,
  ["TRACK INFORMATION"] = true, ["CIRCUIT INFORMATION STATISTICS"] = true }

-- Every page's layer and modality (ui.pages), read once.
local page_info = nil
local function info_of(name)
  if not page_info then
    page_info = {}
    for _, p in ipairs(ui.pages()) do page_info[p.name] = p end
  end
  return page_info[name]
end

-- A page's name for a key that has no caption: the navbar's tab that opens it (the game's words), the theme's.
local nav_labels = {}
generic.page_label = function(name)
  return nav_labels[name] or lang.t("page." .. name, generic.pretty(name))
end

-- What a page shows of the session (a page of a session's layer, or a dialog over one).
local function in_session(page)
  return SESSION_LAYERS[page.layer] == true
end

-- ---- widgets the frame takes, widgets the pages leave out ----

local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

local function by_kind(page, kind, used)
  for _, c in ipairs(page.controls) do
    if c.kind == kind and not (used and used[c.id]) then return c end
  end
end

-- A widget of the page that leads to one of these pages (a press opens it); not one already taken.
local function leading_to(page, targets, used)
  for _, c in ipairs(page.controls) do
    if (c.type == "button" or c.type == "toggle") and c.targets and not (used and used[c.id]) and c.state ~= "disabled" then
      for _, t in ipairs(c.targets) do
        for _, want in ipairs(targets) do
          if t == want then return c end
        end
      end
    end
  end
end

-- A button that does nothing the theme can see (no caption, no page, no code): the game's transparent click areas.
local function dead(c)
  return c.type == "button" and trim(generic.label_of(c)) == "" and (not c.targets or #c.targets == 0) and
    (not c.codes or #c.codes == 0) and not c.back and not c.branch and c.kind == "GENERIC_BUTTON_NORMAL"
end

-- Widgets of a page that are décor in the theme: the game's art, its videos, the layer's static labels.
local SKIP_KINDS = {
  APP_PICTURE_TEAMTHEMEMAINBINK = true, APP_TEXTVALUE_GAMEMESSAGE = true, APP_TEXTVALUE_GAMEVERSION = true,
  APP_TEXTVALUE_PROFILENAME = true, APP_TEXTVALUE_CAREERCREDITS = true, APP_PICTURE_GAMEICONDISPLAY = true,
  APP_PICTURE_TEAMTHEMEMAINBACKGROUND = true,
}
local function decor(c, page)
  if SKIP_KINDS[c.kind] then return true end
  if c.type == "video" or c.type == "navbar" then return true end
  if c.type == "picture" then
    for _, im in ipairs(c.images or {}) do
      if im.file then return false end
    end
    return true
  end
  if c.layer and c.type == "text" then
    if c.kind == "APP_TEXTVALUE_CURRENTTRACK" then return true end -- the header's
    if c.kind:find("^GENERIC_TEXT") then return true end            -- the layer's static labels (its tab art's)
  end
  if c.type == "text" and trim(generic.label_of(c)) == "" then return true end
  return false
end

-- ---- the page's own rows of tabs (the game's: buttons that open a page of the same rank, the current one a text) ----

local function tab_rows(page, used)
  local cand = {}
  for _, c in ipairs(page.controls) do
    if not used[c.id] and c.w >= 20 and c.w <= 135 and c.h >= 14 and c.h <= 28 then
      local is_btn = c.type == "button" and c.targets and (#c.targets == 1 or c.kind == "APP_BUTTON_TRACKPAGEBACK") and
        (not c.codes or #c.codes == 0) and trim(generic.label_of(c)) ~= "" and
        (c.kind == "GENERIC_BUTTON_NORMAL" or c.kind == "APP_BUTTON_TRACKPAGEBACK" or c.kind == "APP_BUTTON_ONLYSETUPPHASE")
      if is_btn then
        -- a tab opens a page of the same layer that is not a dialog
        local inf = info_of(c.targets[#c.targets])
        if not inf or inf.modal or inf.layer ~= page.layer then is_btn = false end
      end
      local is_cur = c.type == "text" and not c.layer and c.kind == "GENERIC_TEXT_ALIGN_CENTER" and trim(generic.label_of(c)) ~= ""
      if is_btn or is_cur then cand[#cand + 1] = { c = c, btn = is_btn, y = c.y + c.h / 2 } end
    end
  end
  local rows = {}
  for _, it in ipairs(cand) do
    local row
    for _, r in ipairs(rows) do
      if math.abs(r.y - it.y) <= 7 then row = r break end
    end
    if not row then row = { y = it.y, items = {}, buttons = 0, texts = 0 } rows[#rows + 1] = row end
    row.items[#row.items + 1] = it
    if it.btn then row.buttons = row.buttons + 1 else row.texts = row.texts + 1 end
  end
  local out = {}
  for _, r in ipairs(rows) do
    -- a row of tabs: buttons side by side (their gaps under a tab's width), the current one at most a text
    if r.buttons >= 1 and r.buttons + r.texts >= 2 and r.texts <= 1 then
      table.sort(r.items, function(a, b) return a.c.x < b.c.x end)
      local ok = true
      for i = 2, #r.items do
        if r.items[i].c.x - (r.items[i - 1].c.x + r.items[i - 1].c.w) > 140 then ok = false end
      end
      if ok then out[#out + 1] = r end
    end
  end
  table.sort(out, function(a, b) return a.y < b.y end)
  return out
end

-- ---- the context of a page: its title, tabs, footer ----

local MODE_CODE = {
  testday = "Check, then goto practice",
  weekend = "Check, then goto grandprix",
  quickrace = "Check, then goto grandprix",
  championship = "Check, then goto championship",
}
local function mode_code()
  return MODE_CODE[game.mode()] or MODE_CODE.weekend
end

-- TRACK on the main menu: the mode's circuit page (its code, as the navbar's tab), then LOAD CIRCUIT there.
_G.telemetry_launch = function()
  pending = { stage = 1, frames = 0 }
end

-- TRACK from the garage: back to the monitor (its MONITOR key), then its DRIVE.
_G.telemetry_drive = function(monitor_id)
  pending = { stage = 1, frames = 0, drive = true, monitor = monitor_id }
end

local function run_pending()
  if not pending then return end
  pending.frames = pending.frames + 1
  if pending.drive then
    if pending.stage == 1 then
      if pending.monitor then ui.press(pending.monitor) else ui.open("MONITORPAGE") end
      pending.stage = 2
      return
    end
    local p = ui.page()
    for _, c in ipairs(p and p.controls or {}) do
      if c.kind == "APP_BUTTON_TOREALTIME" and c.state == "shown" then
        pending = nil
        ui.press(c.id)
        return
      end
    end
    if pending.frames > 30 then pending = nil end
    return
  end
  if pending.stage == 1 then
    ui.code(mode_code())
    pending.stage = 2
    return
  end
  local p = ui.page()
  for _, c in ipairs(p and p.controls or {}) do
    if c.kind == "APP_BUTTON_CIRCUITSELECT" and c.state == "shown" then
      pending = nil
      local ok = ui.press(c.id)
      if debug.on then sys.log("launch: LOAD CIRCUIT pressed on " .. p.name .. ": " .. tostring(ok)) end
      return
    end
  end
  if debug.on then sys.log("launch: waiting on " .. (p and p.name or "-")) end
  if pending.frames > 30 then pending = nil end
end

local function navbar_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

local function find_tab(nb, what)
  if not nb then return nil end
  for _, t in ipairs(nb.tabs or {}) do
    if t.page == what or t.code == what then return t end
  end
end

-- An action of the frame that stands for a widget of the page when the page has one (its region, its press), else the
-- navbar's tab, else a Do_Page.
local function reach(page, used, targets, opts)
  opts = opts or {}
  local c = opts.widget ~= false and leading_to(page, targets, used)
  if c then
    used[c.id] = true
    return function() ui.press(c.id) end, c.id, c
  end
  local nb = navbar_of(page)
  for _, t in ipairs(targets) do
    local tab = find_tab(nb, t)
    if tab then return function() ui.tab(tab.branch, tab.index) end end
  end
  if opts.open ~= false then
    return function() ui.open(targets[1]) end
  end
end

local function on_any(page, list)
  for _, n in ipairs(list) do
    if page.name == n then return true end
  end
  return false
end

-- The page's title: what opened it (the caption pressed), the page's current tab, the theme's name for it, its first
-- heading, its name in words.
local function title_for(page, rows)
  local t = generic.opener_title(page.name)
  if t then return t end
  t = lang.t("page." .. page.name, "")
  if t ~= "" then return t end
  for _, r in ipairs(rows or {}) do
    for _, it in ipairs(r.items) do
      if not it.btn then return generic.label_of(it.c) end
    end
  end
  -- the page's first heading (the game's own words): the topmost centred text in capitals
  local best
  for _, c in ipairs(page.controls) do
    if c.type == "text" and not c.layer and c.kind == "GENERIC_TEXT_ALIGN_CENTER" then
      local l = trim(generic.label_of(c))
      if l ~= "" and #l < 40 and l == l:upper() and (not best or c.y < best.y) then best = c end
    end
  end
  if best then return trim(generic.label_of(best)) end
  return generic.pretty(page.name)
end

-- Builds the frame of a page: ctx = {used, title, sub, tabs, info, subtabs, back, keys, go}.
local function context(page)
  local ctx = { used = {}, tabs = {}, keys = {}, subtabs = {} }
  local used = ctx.used
  local session = in_session(page)
  ctx.session = session
  for _, c in ipairs(page.controls) do
    if dead(c) then ctx.dead = ctx.dead or {} ctx.dead[#ctx.dead + 1] = c end
  end
  -- the header's session line and the driver
  local prof = game.profile()
  ctx.driver = prof and prof.name or ""
  local tr = game.track()
  if session then
    local s = game.session()
    ctx.sub = (tr and tr.name or "") .. ((s and s.name and s.name ~= "") and ("  ·  " .. s.name) or "")
  else
    local sr = game.series()
    ctx.sub = (sr and sr.name or "") .. ((tr and tr.name and tr.name ~= "") and ("  ·  " .. tr.name) or "")
  end
  -- the version (the layer's text)
  local ver = by_kind(page, "APP_TEXTVALUE_GAMEVERSION")
  if ver then version_text = "rFactor " .. generic.label_of(ver) end
  if session then
    -- the session's tabs: MONITOR, GARAGE, TIMING (the theme's own sheet), TELEMETRY; the conditions as the info key
    local mon_act, mon_id = nil, nil
    local bc = by_kind(page, "APP_BUTTON_BASICCONTROLNAV")
    if bc then
      used[bc.id] = true
      mon_act, mon_id = function() ui.press(bc.id) end, bc.id
    elseif page.name ~= "MONITORPAGE" then
      mon_act, mon_id = reach(page, used, { "MONITORPAGE" })
    else
      mon_act = function() end
    end
    local on_mon = page.name == "MONITORPAGE" and view ~= "timing"
    ctx.tabs[#ctx.tabs + 1] = { label = lang.t("tab.monitor", "Monitor"), on = on_mon,
      act = function() view = nil if page.name ~= "MONITORPAGE" then mon_act() end end, id = (page.name ~= "MONITORPAGE") and mon_id or nil }
    local in_garage = GARAGE_LAYERS[page.layer] == true
    local g_act, g_id = function() end, nil
    if not in_garage then g_act, g_id = reach(page, used, { "BASIC GARAGE SETUPS" }) end
    ctx.tabs[#ctx.tabs + 1] = { label = lang.t("tab.garage", "Garage"), on = in_garage,
      act = function() view = nil g_act() end, id = g_id }
    ctx.tabs[#ctx.tabs + 1] = { label = lang.t("tab.timing", "Timing"), on = view == "timing" and page.name == "MONITORPAGE",
      act = function()
        if page.name == "MONITORPAGE" then view = "timing" else view = "timing" mon_act() end
      end }
    ctx.tabs[#ctx.tabs + 1] = { label = lang.t("tab.telemetry", "Telemetry"), on = page.name == "TELEMETRY",
      act = function() view = nil ui.open("TELEMETRY") end }
    local i_act, i_id = reach(page, used, { "MONITOR MAXIMIZED" })
    ctx.info = { act = function() view = nil i_act() end, id = i_id }
    -- the way back: leave the track
    local back = by_kind(page, "APP_BUTTON_BACKTOMAIN")
    if back then
      used[back.id] = true
      ctx.back = { label = generic.label_of(back), act = function() ui.press(back.id) end, id = back.id }
    end
    -- the keys: the session's settings pages
    local function key(label, targets, on)
      local act, id = reach(page, used, targets)
      ctx.keys[#ctx.keys + 1] = { label = label, act = act, id = id, on = on }
    end
    if page.layer ~= "MPCLIENT" and page.layer ~= "MPHOST" or true then
      key(lang.t("key.options", "Options"), { "BASIC_IN_GAME" }, INGAME_PAGES[page.name] == 1 and page.name == "BASIC_IN_GAME")
      key(lang.t("key.controls", "Controls"), { "CONTROLS_MAPPING" }, INGAME_PAGES[page.name] == 2)
      key(lang.t("key.realism", "Realism"), { "DIFFICULTY_IN_GAME" }, page.name == "DIFFICULTY_IN_GAME")
      key(lang.t("key.display", "Display"), { "DISPLAY_IN_GAME" }, page.name == "DISPLAY_IN_GAME")
      key(lang.t("key.sound", "Sound"), { "SOUND_IN_GAME" }, page.name == "SOUND_IN_GAME")
    end
    -- the round button: drive (after the race: accept the results)
    local drive = by_kind(page, "APP_BUTTON_TOREALTIME") or by_kind(page, "APP_BUTTON_POSTRACENAVIGATION")
    if drive then
      used[drive.id] = true
      ctx.go = { label = trim(generic.label_of(drive)), act = function() ui.press(drive.id) end, id = drive.id, dis = drive.state == "disabled" }
    elseif in_garage and bc then
      -- the garage has no DRIVE of its own: TRACK goes back to the monitor and drives
      ctx.go = { label = lang.t("go.track", "Track"), act = function() _G.telemetry_drive(bc.id) end }
    end
  else
    -- the menus: the main menu and the navbar's three branches as tabs
    local nb = navbar_of(page)
    if nb then
      ctx.navbar = nb
      for _, t in ipairs(nb.tabs or {}) do
        if t.page and t.page ~= "" then nav_labels[t.page] = t.label end
      end
      ctx.tabs[#ctx.tabs + 1] = { label = lang.t("tab.main", "Main menu"), on = page.name == "MAIN MENU",
        act = function() if page.name ~= "MAIN MENU" then ui.open("MAIN MENU") end end }
      for b = 1, 3 do
        for _, c in ipairs(page.controls) do
          if c.branch == b and c.type == "button" then
            used[c.id] = true
            local own = (c.label and c.label ~= "") and c.label or nil
            ctx.tabs[#ctx.tabs + 1] = { label = lang.t("branch." .. b, own or ({ "Customise", "Race", "Online" })[b]),
              on = nb.open == b, act = function() ui.press(c.id) end, id = c.id, branch = b }
          end
        end
      end
    end
    -- the way out: EXIT on the main menu, back elsewhere (EXIT then in the header)
    local exit = by_kind(page, "APP_BUTTON_EXITGAME")
    if exit then used[exit.id] = true end
    if page.name == "MAIN MENU" and exit then
      ctx.back = { label = generic.label_of(exit), act = function() ui.press(exit.id) end, id = exit.id }
    else
      local b = nil
      for _, c in ipairs(page.controls) do
        if c.back and c.type == "button" and not used[c.id] and c.state ~= "disabled" then b = c break end
      end
      if b then
        used[b.id] = true
        ctx.back = { label = lang.t("key.back", "Back"), act = function() ui.press(b.id) end, id = b.id }
      elseif page.name ~= "MAIN MENU" then
        ctx.back = { label = lang.t("key.back", "Back"), act = function() if not ui.enter(true) then ui.back() end end }
      end
      if exit and page.name == "EXIT GAME" then
        -- the way out's page: EXIT is its round red button
        ctx.go = { label = trim(generic.label_of(exit)), act = function() ui.press(exit.id) end, id = exit.id }
      elseif exit then
        ctx.exit = { label = generic.label_of(exit), act = function() ui.press(exit.id) end, id = exit.id }
      end
    end
    -- the keys: the settings, the controls, the realism, the profile, the replays (the navbar's when the page has it)
    if nb then
      local function key(label, targets, on)
        local act, id = reach(page, used, targets, { widget = false })
        ctx.keys[#ctx.keys + 1] = { label = label, act = act, id = id, on = on }
      end
      key(lang.t("key.options", "Options"), { "BASIC PAGE" }, OPTION_PAGES[page.name] == 1 and page.name ~= "ADVANCED DIFFICULTY")
      key(lang.t("key.controls", "Controls"), { "ADVANCED CONTROLS MAPPING AND KEYBOARD" }, OPTION_PAGES[page.name] == 2)
      key(lang.t("key.realism", "Realism"), { "ADVANCED DIFFICULTY" }, page.name == "ADVANCED DIFFICULTY")
      key(lang.t("key.profile", "Profile"), { "BASICPROFILEPAGE" }, page.name == "BASICPROFILEPAGE")
      local rp = find_tab(nb, "Check, then goto replay")
      ctx.keys[#ctx.keys + 1] = { label = lang.t("key.replays", "Replays"), on = page.name == "REPLAY MINIMIZED",
        act = rp and function() ui.tab(rp.branch, rp.index) end or function() ui.code("Check, then goto replay") end }
    end
    -- the round button: TRACK on the main menu; the circuit's LOAD CIRCUIT; the vehicle's pages lead on to the circuit
    local load = by_kind(page, "APP_BUTTON_CIRCUITSELECT")
    if page.name == "MAIN MENU" then
      -- the theme's own launch, named "go" (themeflow presses it)
      ctx.go = { label = lang.t("go.track", "Track"), act = _G.telemetry_launch, id = "go" }
    elseif load then
      used[load.id] = true
      ctx.go = { label = lang.t("go.track", "Track"), act = function() ui.press(load.id) end, id = load.id, dis = load.state == "disabled" }
    elseif VEHICLE_PAGES[page.name] and nb then
      ctx.go = { label = lang.t("go.continue", "Continue"), wide = true, act = function() ui.code(mode_code()) end }
    end
  end
  -- any page: its button at the page's bottom right is its action (the round button's place)
  if not ctx.go then
    for _, c in ipairs(page.controls) do
      if (c.type == "button") and not used[c.id] and not dead(c) and c.x + c.w >= 770 and c.y >= 560 and c.y < 600 and not c.layer then
        used[c.id] = true
        ctx.go = { label = trim(generic.label_of(c)), wide = true, act = function() ui.press(c.id) end, id = c.id, dis = c.state == "disabled" }
        break
      end
    end
  end
  -- the settings' pages: their family as the panel's tabs (the presets, realism, rules, controls, display, sound),
  -- each the page's own key to it when the page has one (the presets' keys), its label the preset's caption
  local fam = nil
  if OPTION_PAGES[page.name] then
    fam = { { "BASIC PAGE", nil, "presets" }, { "ADVANCED DIFFICULTY", "APP_SPINBOX_GAMEOPT_DIFFICULTY", "realism" },
      { "ADVANCEDRULESPAGE", "APP_SPINBOX_GAMEOPT_BASICRULES", "rules" },
      { "ADVANCED CONTROLS MAPPING AND KEYBOARD", "APP_SPINBOX_GAMEOPT_BASICCONTROLS", "controls" },
      { "ADVDISPLAYWORLDPAGE", "APP_SPINBOX_GAMEOPT_BASICDISPLAY", "display" }, { "ADVANCED SOUND", "APP_SPINBOX_GAMEOPT_BASICAUDIO", "sound" } }
  elseif INGAME_PAGES[page.name] then
    fam = { { "BASIC_IN_GAME", nil, "presets" }, { "DIFFICULTY_IN_GAME", "APP_SPINBOX_GAMEOPT_DIFFICULTY", "realism" },
      { "RULES_IN_GAME", "APP_SPINBOX_GAMEOPT_BASICRULES", "rules" }, { "CONTROLS_MAPPING", "APP_SPINBOX_GAMEOPT_BASICCONTROLS", "controls" },
      { "DISPLAY_IN_GAME", "APP_SPINBOX_GAMEOPT_BASICDISPLAY", "display" }, { "SOUND_IN_GAME", "APP_SPINBOX_GAMEOPT_BASICAUDIO", "sound" } }
  end
  local grp = OPTION_PAGES[page.name] or INGAME_PAGES[page.name]
  if fam then
    for _, f in ipairs(fam) do
      local label
      if f[2] then
        local sp = by_kind(page, f[2])
        if sp and trim(sp.caption or "") ~= "" then label = trim(sp.caption) end
      end
      label = label or lang.t("opt." .. f[3], ({ presets = "Presets", realism = "Realism", rules = "Rules", controls = "Controls",
        display = "Display", sound = "Sound" })[f[3]])
      local on = page.name == f[1] or (f[3] == "controls" and grp == 2)
      local act, id = nil, nil
      if not on then act, id = reach(page, used, { f[1] }) end
      ctx.subtabs[#ctx.subtabs + 1] = { label = label, on = on, act = act or function() end, id = id }
    end
  end
  -- the page's own rows of tabs: the first becomes the panel's tabs (the second row under a family's)
  local rows = tab_rows(page, used)
  ctx.title = title_for(page, rows)
  if fam and not generic.opener_title(page.name) then
    for _, t in ipairs(ctx.subtabs) do
      if t.on then ctx.title = t.label end
    end
  end
  local into = fam and {} or ctx.subtabs
  if fam then ctx.subtabs2 = into end
  if rows[1] then
    for _, it in ipairs(rows[1].items) do
      local c = it.c
      used[c.id] = true
      if it.btn then
        into[#into + 1] = { label = generic.label_of(c), id = c.id, act = function()
          generic.set_title(c.targets[1], generic.label_of(c))
          ui.press(c.id)
        end }
      else
        into[#into + 1] = { label = generic.label_of(c), on = true, act = function() end }
      end
    end
  end
  return ctx
end

-- ---- drawing a page ----

local function content_box(page, used, skipdead)
  local x0, y0, x1, y1 = 1e9, 1e9, -1e9, -1e9
  for _, c in ipairs(page.controls) do
    if not used[c.id] and not decor(c, page) and not (skipdead and dead(c)) and c.w > 0 and c.h > 0 then
      x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
      x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
    end
  end
  if x1 <= x0 then return nil end
  return { x = x0, y = y0, w = x1 - x0, h = y1 - y0 }
end

-- The page's widgets (those the frame did not take) in a rectangle of the screen: the page's places kept, its used part
-- mapped without stretching (centred, not larger than kmax).
function generic_body(page, used, r, under, kmax, aniso)
  local box = content_box(page, used, true)
  if not box then
    -- nothing but click areas: they keep their regions (in the rectangle, as the page's 800 x 600)
    local a = generic.area(r.x, r.y, r.w, r.h)
    for _, c in ipairs(page.controls) do
      if dead(c) and not used[c.id] and not under then
        local x, y, w, h = generic.map(a, c)
        ui.region(c.id, x, y, w, h)
        used[c.id] = true
      end
    end
    return nil
  end
  local pad = 6
  box.x, box.y, box.w, box.h = box.x - pad, box.y - pad, box.w + 2 * pad, box.h + 2 * pad
  local k = math.min(r.w / box.w, r.h / box.h, kmax or (2.1 * scr.s))
  local a = { k = k }
  -- in a layout of the theme's own, the places may spread wider than the page's (the widgets wider, their texts not)
  local kx = k
  if aniso then kx = math.max(k, math.min(r.w / box.w, k * aniso)) a.kx = kx end
  a.x = math.floor(r.x + (r.w - box.w * kx) / 2 - box.x * kx)
  a.y = math.floor(r.y + (r.h - box.h * k) / 2 - box.y * k)
  if box.h * k < r.h * 0.8 then a.y = math.floor(r.y + px(8) - box.y * k) end
  -- the transparent click areas first: any other widget drawn over one takes the press there
  for _, c in ipairs(page.controls) do
    if dead(c) and not used[c.id] and not under then
      local x, y, w, h = generic.map(a, c)
      ui.region(c.id, x, y, w, h)
      used[c.id] = true
    end
  end
  local skip = {}
  for _, c in ipairs(page.controls) do
    if used[c.id] or decor(c, page) then skip[c.id] = true end
  end
  generic.draw_page(page, a, under, skip)
  -- the decor's file pictures (logos, flags, the track's picture) are drawn by draw_page; the rest is the theme's
  return a, box
end
_G.generic_body = generic_body

-- The dialog: a data card over the page under it, its widgets in their places, its title on a red strip.
local function draw_dialog(page, ctx)
  local used = {}
  local box = content_box(page, used, true)
  if not box then return end
  local m = 16
  box.x, box.y, box.w, box.h = box.x - m, box.y - m - 22, box.w + 2 * m, box.h + 2 * m + 22
  local k = math.min(scr.safe.w * 0.9 / box.w, scr.h * 0.8 / box.h, 2.0 * scr.s)
  local w, h = box.w * k, box.h * k
  local x = scr.safe.x + (scr.safe.w - w) / 2
  local y = (scr.h - h) / 2
  gfx.rect(0, 0, scr.w, scr.h, "#000000A0")
  st.panel(x, y, w, h, px(40), px(8), C.edge)
  local th = math.max(px(30), 22 * k)
  gfx.gradient(x + px(40), y + 1, w - px(48), th, C.accent, C.accent_lo, true)
  local title = st.caps(ctx.title or "")
  st.label(F.cond_b, st.fit_size(F.cond_b, px(18), title, w - px(100)), x + px(52), y + 1, w - px(100), th, title, C.text)
  local a = { k = k, x = math.floor(x - box.x * k), y = math.floor(y - box.y * k) }
  for _, c in ipairs(page.controls) do
    if dead(c) then
      local cx, cy, cw, ch = generic.map(a, c)
      ui.region(c.id, cx, cy, cw, ch)
    end
  end
  local skip = {}
  for _, c in ipairs(page.controls) do
    if decor(c, page) or dead(c) then skip[c.id] = true end
  end
  generic.draw_page(page, a, false, skip)
end

-- The open branch's tabs (the game's navbar, which hangs them under their branch's button and pushes what follows
-- down: main.c tab_at): a row of keys under the header's tabs, from under their branch's tab, the panel under them
-- (nothing covered). Returns the row's bottom.
local function branch_tabs(ctx, y, x0, x1)
  local nb = ctx.navbar
  if not nb or (nb.open or 0) == 0 then return y end
  local tab
  for _, t in ipairs(ctx.tabs) do
    if t.branch == nb.open then tab = t end
  end
  if not tab or not tab.rect then return y end
  local cur = ui.page().name
  local items = {}
  for _, t in ipairs(nb.tabs or {}) do
    if t.branch == nb.open then
      items[#items + 1] = { label = t.label, on = t.page == cur, act = function() ui.tab(t.branch, t.index) end }
    end
  end
  if #items == 0 then return y end
  local want = #items * px(190) + (#items - 1) * px(4)
  local x = math.max(x0, math.min(tab.rect.x, x1 - want))
  return frame.subtabs(items, x, y + px(6), x1 - x) + px(4)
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
  st.panel(x, y, w, h, px(40), px(8), C.edge)
  gfx.gradient(x + px(40), y + 1, w - px(48), px(32), C.accent, C.accent_lo, true)
  local fs = px(15)
  local ly = y + px(48)
  local first = true
  for line in (d.text .. "\n"):gmatch("(.-)\n") do
    local f = first and F.semi or F.body
    gfx.text(f, fs, x + px(28), ly, gfx.fit(f, fs, line, w - px(56)), first and C.text or C.text2)
    first = false
    ly = ly + fs * 1.45
    if ly > y + h - px(90) then break end
  end
  local bw, bh = px(200), px(48)
  local by = y + h - bh - px(22)
  local function button(label, bx, yes)
    local mx, my = sys.mouse()
    local hot = mx >= bx and mx < bx + bw and my >= by and my < by + bh
    st.metal(bx, by, bw, bh, hot, yes, px(4))
    st.label(F.cond_b, px(20), bx, by, bw, bh, st.caps(lang.tr(label)), C.text, "center")
    dl_buttons[#dl_buttons + 1] = { x = bx, y = by, w = bw, h = bh, yes = yes }
    ui.region(yes and "dl:yes" or "dl:no", bx, by, bw, bh)
  end
  if d.yes ~= "" then button(d.yes, x + w / 2 - bw - px(12), true) end
  if d.no ~= "" then button(d.no, d.yes ~= "" and x + w / 2 + px(12) or x + (w - bw) / 2, false) end
  return true
end

-- The panel's rectangle and the content's inside it, from the tabs' bottom to the footer's top.
local function panel_rect(top, bottom)
  local safe = scr.safe
  local m = scr.class == "stacked" and px(10) or px(24)
  return { x = safe.x + m, y = top, w = safe.w - 2 * m, h = bottom - top }
end

-- The panel's rows of tabs (the family's, the page's own under them); returns the content's top.
_G.telemetry_subtabs = function(ctx, pr, big)
  local cy = pr.y + px(16)
  local sx = pr.x + math.max(px(110), big * 0.95)
  if #ctx.subtabs > 0 then
    cy = frame.subtabs(ctx.subtabs, sx, cy, pr.x + pr.w - px(20) - sx, pr.x + big * 0.9, pr.x + pr.w - px(20)) + px(10)
  end
  if ctx.subtabs2 and #ctx.subtabs2 > 0 then
    cy = frame.subtabs(ctx.subtabs2, sx, cy, pr.x + pr.w - px(20) - sx) + px(10)
  end
  return cy
end

-- One page with its frame (passive: drawn under a dialog, nothing pressed).
local function draw_page_framed(page, passive)
  local ctx = context(page)
  frame.passive(passive)
  kit.set_passive(passive)
  -- the frame's header and tabs
  local hh = frame.header({ title = ctx.title, sub = ctx.sub, driver = ctx.driver })
  -- the EXIT key at the header's right, beside the driver, when the footer has the way back instead
  if ctx.exit and not passive then
    local ew, eh = px(120), px(28)
    local ex = scr.safe.x + scr.safe.w - px(32) - ew
    local ey = scr.class == "stacked" and px(4) or px(56)
    local i = frame.key(ex, ey, ew, eh, ctx.exit.act, ctx.exit.id)
    st.metal(ex, ey, ew, eh, frame.hot(i), false, px(3))
    st.label(F.cond_b, st.fit_size(F.cond_b, px(16), st.caps(trim(ctx.exit.label)), ew - px(12)), ex, ey, ew, eh, st.caps(trim(ctx.exit.label)), C.text3, "center")
  end
  local tabs_x = scr.safe.x + (ctx.session and px(420) or px(520))
  if scr.class == "compact" then tabs_x = scr.safe.x + px(330) end
  if scr.class == "stacked" then tabs_x = scr.safe.x + px(12) end
  local tabs_y = hh - px(24)
  if scr.class == "stacked" then tabs_y = hh end
  local tabs_w = scr.safe.x + scr.safe.w - px(24) - tabs_x
  local tabs_bottom = frame.tabs(ctx.tabs, tabs_x, tabs_y, tabs_w, ctx.info)
  tabs_bottom = branch_tabs(ctx, tabs_bottom, tabs_x, tabs_x + tabs_w)
  local foot_top = frame.footer({ back = ctx.back, keys = ctx.keys, go = ctx.go, version = version_text })
  local pr = panel_rect(tabs_bottom, foot_top - px(12))
  ctx.panel = pr
  -- the page: its own layout, else the generic one in the machined panel
  local l = layouts[page.name]
  -- in a layout of the theme's own, the page's widgets drawn by the generic functions are the layout's keys too
  generic.on_region = (l or (view == "timing" and page.name == "MONITORPAGE")) and kit.adopt or nil
  if l and not (view == "timing" and page.name == "MONITORPAGE" and layouts.TIMING) then
    l.draw(page, ctx, passive)
    if not passive then layout_input = l.input end
  elseif view == "timing" and page.name == "MONITORPAGE" and layouts.TIMING then
    layouts.TIMING.draw(page, ctx, passive)
    if not passive then layout_input = layouts.TIMING.input end
  else
    local big = scr.class == "stacked" and px(40) or px(120)
    st.panel(pr.x, pr.y, pr.w, pr.h, big, px(10))
    local cy = pr.y + px(16)
    cy = _G.telemetry_subtabs(ctx, pr, big)
    local inner = { x = pr.x + px(28), y = cy, w = pr.w - px(56), h = pr.y + pr.h - cy - px(14) }
    generic_body(page, ctx.used, inner, passive, nil, 1.35)
  end
  -- the game's message line (a refusal, a hint, the theme stopped): a strip under the panel while there is one
  local msg = not passive and ui.message() or ""
  if msg and msg ~= "" then
    local fs = px(16)
    local _, lh = gfx.measure(F.semi, fs, "Ag")
    local mh = lh + px(12)
    -- under the panel, over the dashboard's arc (the footer's free band)
    local mx, my, mw = pr.x + px(40), pr.y + pr.h + px(6), pr.w - px(80) - px(140)
    if scr.class == "stacked" then my, mw = pr.y + pr.h - mh - px(8), pr.w - px(80) end -- the footer's keys are there
    gfx.rect(mx, my, mw, mh, "#0C0D10E8")
    st.frame(mx, my, mw, mh, C.label)
    gfx.rect(mx, my, len(4), mh, C.label)
    st.label(F.semi, fs, mx + px(16), my, mw - px(24), mh, gfx.fit(F.semi, fs, msg, mw - px(24)), C.label)
  end
  frame.passive(false)
  kit.set_passive(false)
  return ctx
end

-- ---- a test copy's helper (debug.txt in the theme's folder; the theme as shipped has none) ----
-- "shots" a picture (sys.shot, tests only) of each page the first time it has been shown for 40 frames; "tour=A,B,..."
-- in a session, those pages opened in turn, one every 150 frames ("+" for a space), the timing sheet as "TIMING", the
-- session left as "LEAVE".
debug = debug or { on = false }
do
  local txt = sys.read("debug.txt")
  if txt then
    debug.on = true
    debug.shots = txt:find("shots") ~= nil
    debug.anytime = txt:find("anytime") ~= nil
    local tour = txt:match("tour=(%S+)")
    debug.tour = {}
    if tour then
      for t in tour:gmatch("[^,]+") do debug.tour[#debug.tour + 1] = (t:gsub("%+", " ")) end
    end
    debug.ti, debug.tf, debug.seen, debug.page, debug.pf = 0, 0, {}, nil, 0
    debug.start = tonumber(txt:match("start=(%d+)") or "600")
  end
end

local function debug_frame(page)
  if not debug.on or not page then return end
  local key = page.name .. (view and ("+" .. view) or "")
  if key ~= debug.page then debug.page, debug.pf = key, 0 end
  debug.pf = debug.pf + 1
  if debug.shots and debug.pf == 40 and not debug.seen[key] then
    debug.seen[key] = true
    sys.shot((key:gsub("[^%w%+]", "_")) .. "_" .. scr.w .. "x" .. scr.h)
  end
  local s = game.session()
  if (debug.anytime or (s and s.active)) and #debug.tour > 0 then
    debug.tf = debug.tf + 1
    if debug.tf > debug.start and (debug.tf - debug.start) % 150 == 0 and debug.ti < #debug.tour then
      debug.ti = debug.ti + 1
      local t = debug.tour[debug.ti]
      if t == "LEAVE" then
        -- the session left as the player leaves it (its LEAVE TRACK key)
        for _, c in ipairs(page.controls) do
          if c.kind == "APP_BUTTON_BACKTOMAIN" then ui.press(c.id) end
        end
      elseif t == "TIMING" then
        if page.name ~= "MONITORPAGE" then ui.open("MONITORPAGE") end
        view = "timing"
      else
        view = nil
        sys.log("debug tour: " .. t .. " " .. tostring(ui.open(t)))
      end
    end
  end
end

-- ---- the theme's life ----

function on_load()
  -- the sessions of the runs before (the main menu's "last session")
  data.load_sessions()
  for _, name in ipairs({ "main_menu", "monitor", "vehicle", "garage", "telemetry", "circuit", "options", "exit" }) do
    local ok, m = pcall(require, "pages." .. name)
    if ok and m then
      if m.init then m.init(st, generic, frame, data, kit) end
      for _, p in ipairs(m.pages or {}) do layouts[p] = m end
      if m.timing then layouts.TIMING = m.timing end
    elseif not ok then
      sys.log("pages." .. name .. ": " .. tostring(m))
    end
  end
  on_resize(sys.screen())
end

function on_resize(screen)
  scr = screen
  generic.resize(screen)
  frame.resize(screen)
  kit.resize(screen)
  for _, l in pairs(layouts) do
    if l.resize then l.resize(screen) end
  end
end

function on_screen(kind, page)
  generic.reset_focus()
  kit.reset_focus()
  if kind ~= "monitor" and kind ~= "menus" then view = nil end
end

function on_language(file)
  -- the theme's texts are read again by the program; what the theme kept of the old language goes
  generic.clear_titles()
  nav_labels = {}
end

function on_frame(dt)
  run_pending()
  local page = ui.page()
  if not page then return end
  data.update()
  generic.begin_frame()
  frame.begin()
  kit.begin()
  layout_input = nil
  st.backdrop(0, 0, scr.w, scr.h)
  local under = ui.under()
  if page.modal and under then
    draw_page_framed(under, true)
    frame.begin()
    local ctx = context(page)
    draw_dialog(page, ctx)
  elseif page.name == "REPLAY_FULLSCREEN" then
    -- the replay's picture alone
    for _, c in ipairs(page.controls) do
      if c.type == "view" then gfx.view(0, 0, scr.w, scr.h) end
    end
  else
    current_ctx = draw_page_framed(page, false)
  end
  download_box()
  debug_frame(page)
end

function on_input(ev)
  -- the download box first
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
  -- the pad's triangle: the round red button (TRACK, DRIVE, LOAD CIRCUIT, CONTINUE)
  if ev.type == "pad" and ev.button == "triangle" and current_ctx and current_ctx.go and not current_ctx.go.dis and not page.modal then
    current_ctx.go.act()
    return true
  end
  -- the pad's L2 and R2: the header's tabs, the one before and the one after
  if ev.type == "pad" and (ev.button == "l2" or ev.button == "r2") and current_ctx and #current_ctx.tabs > 0 and not page.modal then
    local tabs, cur = current_ctx.tabs, 1
    for i, t in ipairs(tabs) do if t.on then cur = i end end
    local n = cur + (ev.button == "l2" and -1 or 1)
    if n >= 1 and n <= #tabs and tabs[n].act then tabs[n].act() end
    return true
  end
  if layout_input and layout_input(ev, page) then return true end
  if frame.input(ev) then return true end
  return generic.input(ev, page)
end

-- The loading screen: the track's picture behind a dark veil, the data screen with the track's name and the bar.
function on_loading(f)
  st.backdrop(0, 0, scr.w, scr.h)
  gfx.loading_picture(0, 0, scr.w, scr.h, "cover")
  gfx.gradient(0, 0, scr.w, scr.h, "#0A0B0D60", "#0A0B0DF0", true)
  local safe = scr.safe
  local x, w = safe.x + px(48), safe.w - px(96)
  local y = scr.h - px(170)
  local track = game.track()
  local name = st.caps(track and track.name or "")
  gfx.text(F.title, px(46), safe.x + px(32), px(18), "OPEN rFACTOR", C.text)
  gfx.rect(safe.x + px(420), px(40), scr.w - safe.x - px(420), len(3), C.accent)
  gfx.text(F.cond_b, px(16), x, y - px(76), st.caps(lang.t("loading", "Loading")), C.label)
  gfx.text(F.cond_x, st.fit_size(F.cond_x, px(48), name, w), x, y - px(58), name, C.text)
  -- the bar: a data screen, its segments filled red
  local bh = px(26)
  st.screen(x, y, w, bh, px(4))
  local n = math.max(10, math.floor(w / px(18)))
  local sw = (w - px(8)) / n
  for i = 0, n - 1 do
    local on = (i + 1) / n <= f + 1e-6
    gfx.rect(x + px(4) + i * sw + 1, y + px(5), sw - 3, bh - px(10), on and C.accent or "#2A0A0D")
  end
  gfx.text(F.mono, px(18), x + w, y + bh + px(10), string.format("%3d %%", math.floor(f * 100 + 0.5)), C.text, "right")
end
