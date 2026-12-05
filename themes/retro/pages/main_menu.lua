-- Retro 98's main menu (the design's "Choose a mode"): the logo, the modes as picture tiles (test day, race weekend,
-- championship, multiplayer, and the garage with your car turning in 3D), the chosen mode's panel (its circuit, a few
-- facts, "change circuit", the blue START), the pills of the settings, the replays and the profile at the foot. Every
-- entry is one of the game's own: a tab of the main menu's navigation bar (ui.tab), a code of the game (ui.code), the
-- page's own buttons (EXIT...) drawn as pills where they take a press. Laid out for every class of screen.
local M = {}
local kit, st, generic, decor, families
local C, F
local chosen = nil   -- the mode the panel shows: "testday", "weekend", "championship"
local turning = false
local car_box = nil
M.pad = true

function M.init(k)
  kit = k
  st, generic, decor, families = k.style, k.generic, k.decor, k.families
  C, F = k.C, k.F
end

local function px(v) return kit.px(v) end

-- The navbar's tabs: {branch, index, label, page, code}.
local function tabs_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c.tabs or {} end
  end
  return {}
end

local function find_tab(tabs, what)
  for _, t in ipairs(tabs) do
    if t.page == what or t.code == what then return t end
  end
end

local function press_tab(t)
  if t then ui.tab(t.branch, t.index) end
end

-- The modes, in the design's order: {key, label, sub, family, act (pressed when chosen), mode (a race mode)}.
local function modes(page)
  local tabs = tabs_of(page)
  local list = {}
  local function add(key, tab, fam, label_key, label_def, sub_def, mode)
    if not tab then return end
    list[#list + 1] = {
      key = key, tab = tab, fam = fam, mode = mode,
      label = label_key and lang.t(label_key, label_def) or generic.trim(tab.label),
      sub = lang.t("mode." .. key .. ".sub", sub_def),
    }
  end
  local L = families.list
  add("testday", find_tab(tabs, kit.MODE_CODE.testday), { sky = "#8FC3F2", ground = "#5E7F5A", road = "#6D737B", sun = "#FFF6D0", sx = 0.3 },
    nil, nil, "Free laps, at your pace", "testday")
  add("weekend", find_tab(tabs, kit.MODE_CODE.weekend), { sky = "#F5B37A", ground = "#6F6A55", road = "#5E6168", sun = "#FFE2A8", sx = 0.73 },
    nil, nil, "Practice, qualifying, race", "weekend")
  add("championship", find_tab(tabs, kit.MODE_CODE.championship), L.championship, nil, nil, "A whole season", "championship")
  add("multiplayer", find_tab(tabs, "Check, then goto multiplayer join"), L.multiplayer, "family.multiplayer", "Multiplayer",
    "Online and on a network")
  add("garage", find_tab(tabs, "VEHICLE_PAGE"), L.garage, "family.garage", "Garage", "Your cars, your setups")
  return list
end

local function mode_index(list, key)
  for i, m in ipairs(list) do
    if m.key == key then return i end
  end
end

-- The press of a tile: a race mode is chosen first (the panel shows it), pressed again it starts; the others open.
local function tile_act(m)
  if m.mode then
    if chosen == m.mode then
      kit.launch(m.mode)
    else
      chosen = m.mode
      -- the theme remembers the player's choice for the next start (sys.save, when the interface has it)
      if sys.save then pcall(sys.save, "mode", chosen) end
    end
  else
    press_tab(m.tab)
  end
end

-- The 3D car inside the garage tile.
local function car_inner(x, y, w, h)
  local cx, cy, cw, ch = x + px(6), y + h * 0.08, w - px(12), h * 0.92
  if cw > 16 and ch > 16 then
    car.view(cx, cy, cw, ch, { dist = 5.2, height = 0.45 })
    car_box = { cx, cy, cw, ch }
  end
end

-- The row of tiles (or a grid in portrait), each a button. Returns the bottom.
local function draw_tiles(list, x, y, w, h, s, cols)
  local n = #list
  if n == 0 then return y end
  local sel = mode_index(list, chosen)
  local base_w, base_h, sel_w, sel_h, gap = 236 * s, 300 * s, 300 * s, 380 * s, 22 * s
  if cols then
    -- portrait: the chosen tile across the width, the others in a grid of two
    local bw = w
    local bh = math.min(h * 0.5, bw * 0.62)
    local order = {}
    if sel then order[1] = sel end
    for i = 1, n do if i ~= sel then order[#order + 1] = i end end
    local yy = y
    for k, i in ipairs(order) do
      local m = list[i]
      local tx, ty, tw, th
      if k == 1 and sel then
        tx, ty, tw, th = x, yy, bw, bh
        yy = yy + bh + gap * 1.6
      else
        local j = k - (sel and 2 or 1)
        local cw = (w - gap) / 2
        local ch = math.min(cw * 0.75, (y + h - yy) / math.ceil((n - (sel and 1 or 0)) / 2) - gap)
        tx = x + (j % 2) * (cw + gap)
        ty = yy + math.floor(j / 2) * (ch + gap)
        tw, th = cw, ch
      end
      local hot = kit.hot(tx, ty, tw, th)
      decor.tile(tx, ty, tw, th, m.fam, m.label, m.sub, i == sel, hot, s * math.min(1, tw / (300 * s)), m.key == "garage" and car_inner or nil)
      kit.button(tx, ty, tw, th, function() tile_act(m) end)
    end
    return y + h
  end
  local total = base_w * (n - (sel and 1 or 0)) + (sel and sel_w or 0) + gap * (n - 1)
  local f = math.min(1, w / total, h / sel_h)
  base_w, base_h, sel_w, sel_h, gap = base_w * f, base_h * f, sel_w * f, sel_h * f, gap * f
  total = total * f
  local tx = x + (w - total) / 2
  local mid = y + h / 2
  for i, m in ipairs(list) do
    local tw, th = (i == sel) and sel_w or base_w, (i == sel) and sel_h or base_h
    local ty = mid - th / 2
    local hot = kit.hot(tx, ty, tw, th)
    decor.tile(tx, ty, tw, th, m.fam, m.label, m.sub, i == sel, hot, s * f, m.key == "garage" and car_inner or nil)
    kit.button(tx, ty, tw, th, function() tile_act(m) end)
    tx = tx + tw + gap
  end
  return mid + sel_h / 2
end

-- A flag of chequers (the panel's picture when the interface gives no map of the circuit).
local function chequers(x, y, w, h)
  local n = 6
  local cw = w / n
  local rows = math.max(1, math.floor(h / cw))
  local ch = h / rows
  st.rrect(x - 3, y - 3, w + 6, h + 6, 6, C.white)
  for r = 0, rows - 1 do
    for c = 0, n - 1 do
      gfx.rect(x + c * cw, y + r * ch, cw + 0.5, ch + 0.5, ((r + c) % 2 == 0) and C.ink or "#F4F8FC")
    end
  end
end

-- The chosen mode's panel: its picture, the mode's label, the circuit, the facts; CHANGE CIRCUIT and START.
local function draw_panel(list, x, y, w, h, s, narrow)
  local i = mode_index(list, chosen)
  local m = list[i]
  st.glass(x, y, w, h, 10 * s, s)
  local pad = px(26)
  local track = game.track() or {}
  local pic_w = math.min(px(150), w * 0.2)
  local pic_h = math.min(h - 2 * px(18), pic_w * 0.66)
  local cx = x + pad
  if not narrow then
    if track.map then
      gfx.game_image(track.map, cx, y + (h - pic_h) / 2, pic_w, pic_h)
    else
      chequers(cx + pic_w * 0.15, y + (h - pic_h * 0.7) / 2, pic_w * 0.7, pic_h * 0.7)
    end
    cx = cx + pic_w + px(30)
  end
  -- the buttons on the right (or under, narrow)
  local start = lang.t("menu.start", "Start")
  local change = lang.t("menu.change", "Change circuit")
  local sh, ch = px(56), px(48)
  local sw = kit.pill_w(start, sh, "primary", px(20))
  local cw = kit.pill_w(change, ch, "chrome", px(16))
  local bx_end = x + w - pad
  local text_w
  local by
  if narrow then
    text_w = x + w - pad - cx
    by = y + h - pad - sh
  else
    text_w = bx_end - sw - cw - px(30) * 2 - cx
  end
  local label = m and m.label or ""
  st.label(s, label, cx, y + px(18), 14)
  local tn = track.name or ""
  local ts = st.fit_size(F.bold_i, px(32), tn, text_w)
  gfx.text(F.bold_i, ts, cx, y + px(38), st.fit(F.bold_i, ts, tn, text_w), C.ink)
  -- the facts: the series, the car, the opponents when the interface gives them
  local facts = {}
  if (track.event or "") ~= "" and track.event ~= track.name then facts[#facts + 1] = track.event end
  local series = game.series()
  if series and (series.name or "") ~= "" then facts[#facts + 1] = series.name end
  local info = car.info()
  if info and (info.name or "") ~= "" then facts[#facts + 1] = info.name end
  -- the next weekend as the profile keeps it (game.next): its sessions, the race's length, the opponents, the start
  -- and the weather, the game's own words for the last two
  local plan = {}
  local nx = nil
  if game.next then
    local ok, d = pcall(game.next)
    if ok and type(d) == "table" then nx = d end
  end
  if nx and m and m.mode ~= "testday" then
    if nx.practice then plan[#plan + 1] = lang.t("next.practice", "Practice") end
    if nx.qualifying then plan[#plan + 1] = lang.t("next.qualifying", "Qualifying") end
    if nx.warmup then plan[#plan + 1] = lang.t("next.warmup", "Warm-up") end
    local fi = nx.finish_index
    local race = lang.t("next.race", "Race")
    if (fi == 1 or fi == 3) and (nx.race_laps or 0) > 0 then race = race .. " " .. string.format(lang.t("next.laps", "%d laps"), st.int(nx.race_laps)) end
    if (fi == 2 or fi == 3) and (nx.race_minutes or 0) > 0 then race = race .. " " .. string.format(lang.t("next.minutes", "%d min"), st.int(nx.race_minutes)) end
    if fi == 0 and (nx.race_length or 0) > 0 then race = race .. " " .. string.format("%d %%", st.int(nx.race_length * (nx.race_length <= 1 and 100 or 1))) end
    plan[#plan + 1] = race
  end
  local opp = nx and nx.opponents
  if not opp and game.opponents then
    local ok, n = pcall(game.opponents)
    if ok then opp = n end
  end
  if opp then plan[#plan + 1] = string.format(lang.t("menu.opponents", "%d opponents"), st.int(opp)) end
  if nx and (nx.start_time or "") ~= "" then plan[#plan + 1] = generic.trim(nx.start_time) end
  if nx and (nx.weather or "") ~= "" then plan[#plan + 1] = generic.trim(nx.weather) end
  local fs = px(15)
  local fy = y + px(40) + st.lh(F.bold_i, ts)
  local function line(items, yy, col)
    local fx = cx
    for _, f in ipairs(items) do
      local fw = gfx.measure(F.body, fs, f)
      if fx + fw > cx + text_w then break end
      gfx.text(F.body, fs, fx, yy, f, col)
      fx = fx + fw + px(22)
    end
  end
  line(facts, fy, C.ink2)
  if #plan > 0 and fy + st.lh(F.body, fs) * 2 < y + h - px(6) then line(plan, fy + st.lh(F.body, fs) + px(2), C.label) end
  if m and m.mode then
    if narrow then
      local half = (w - 2 * pad - px(16)) / 2
      kit.pill(x + pad, by, half, sh, change, "chrome", function() ui.code(kit.mode_code(chosen)) end)
      kit.pill(x + pad + half + px(16), by, half, sh, start, "primary", function() kit.launch(chosen) end, px(20))
      ui.region("go", x + pad + half + px(16), by, half, sh)
    else
      kit.pill(bx_end - sw - px(16) - cw, y + (h - ch) / 2, cw, ch, change, "chrome", function() ui.code(kit.mode_code(chosen)) end)
      kit.pill(bx_end - sw, y + (h - sh) / 2, sw, sh, start, "primary", function() kit.launch(chosen) end, px(20))
      ui.region("go", bx_end - sw, y + (h - sh) / 2, sw, sh)
    end
  end
end

-- The navbar's state: which branch is open.
local function navbar_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

-- An open branch with tabs: the row of its tabs over the foot's pills (kit.branch_row), the panel and the tiles above
-- it.
local function branch_row_open(page)
  local nb = navbar_of(page)
  if not nb or (nb.open or 0) == 0 then return false end
  for _, t in ipairs(nb.tabs or {}) do
    if t.branch == nb.open then return true end
  end
  return false
end

-- The foot: the settings, the replays, the profile (tabs of the navbar), the game's message; on the right the page's
-- own buttons: the navbar's three branches (the open one's tabs as a row of pills over them) and EXIT.
local function draw_foot(page, x, y, w, h, s)
  local tabs = tabs_of(page)
  local nb = navbar_of(page)
  local bh = px(44)
  local by = y + (h - bh) / 2
  local right = x + w
  -- the page's buttons: branches, EXIT; the invisible ones keep their region over the message
  local branches, exits, hidden = {}, {}, {}
  for _, c in ipairs(page.controls) do
    if c.type == "button" or c.type == "toggle" then
      if c.branch then branches[#branches + 1] = c
      elseif generic.label_of(c) ~= "" then exits[#exits + 1] = c
      else hidden[#hidden + 1] = c end
    end
  end
  table.sort(branches, function(p, q) return p.branch < q.branch end)
  local items = {}
  for _, c in ipairs(branches) do items[#items + 1] = c end
  for _, c in ipairs(exits) do items[#items + 1] = c end
  local widths, tw = {}, 0
  for i, c in ipairs(items) do
    widths[i] = math.max(bh * 2, (gfx.measure(F.semi, px(16), generic.label_of(c))) + bh * 1.1)
    tw = tw + widths[i] + px(10)
  end
  local rx = right - tw + px(10)
  for i, c in ipairs(items) do
    local open = nb and c.branch and nb.open == c.branch
    kit.widget_button(c, rx, by, widths[i], bh, px(16), open and { kind = "selected" } or nil)
    if open then kit.branch_row(nb, c.branch, rx, by - px(50), px(40), right) end
    rx = rx + widths[i] + px(10)
  end
  local limit = right - tw - px(10)
  -- the game's tabs of the design: settings, replays, profile
  local entries = {}
  local function add(tab)
    if tab then entries[#entries + 1] = { label = generic.trim(tab.label), act = function() press_tab(tab) end } end
  end
  add(find_tab(tabs, "BASIC PAGE"))
  add(find_tab(tabs, "Check, then goto replay"))
  add(find_tab(tabs, "BASICPROFILEPAGE"))
  local bx = x
  for _, e in ipairs(entries) do
    local ew = kit.pill_w(e.label, bh)
    if bx + ew > limit then break end
    kit.pill(bx, by, ew, bh, e.label, "chrome", e.act)
    bx = bx + ew + px(12)
  end
  local hx = bx + px(8)
  local hw = limit - hx - px(8)
  for _, c in ipairs(hidden) do
    if c.state ~= "disabled" then ui.region(c.id, hx, y, math.max(1, hw), h) end
  end
  if hw > px(140) then kit.hints(hx, y, h, hw) end
end

-- The logo of the design: "Open" bold italic, "rFactor" light italic in blue, a bar, the spaced tag.
local function draw_logo(x, y, h, s, maxw)
  local fs = px(40)
  local w1 = gfx.measure(F.bold_i, fs, "Open")
  local ty = y + (h - st.lh(F.bold_i, fs)) / 2
  gfx.text(F.bold_i, fs, x, ty, "Open", C.ink)
  local w2 = gfx.text(F.light_i, fs, x + w1 + px(10), ty, "rFactor", C.blue)
  local bx = x + w1 + w2 + px(32)
  local tag = lang.t("brand.tag", "RACING SIMULATION")
  local tw = st.spaced_w(F.semi, px(13), lang.upper(tag), math.max(1, px(13) * 0.32))
  if bx + px(24) + tw < x + maxw then
    gfx.rect(bx, y + (h - px(22)) / 2, math.max(1, px(2)), px(22), C.sep)
    st.label(s, tag, bx + px(22), y + (h - st.lh(F.semi, px(13))) / 2, 13)
  end
end

function M.draw(page, under)
  local scr = kit.screen()
  local s = scr.s
  local safe = scr.safe
  local cls = scr.class
  local list = modes(page)
  if not chosen and sys.load then
    local ok, v = pcall(sys.load, "mode")
    if ok and (v == "testday" or v == "weekend" or v == "championship") then chosen = v end
  end
  if not chosen then
    chosen = game.mode()
    if chosen ~= "testday" and chosen ~= "weekend" and chosen ~= "championship" then chosen = "weekend" end
  end
  car_box = nil
  local mx = cls == "stacked" and px(20) or px(44)
  local x, w = safe.x + mx, safe.w - 2 * mx
  -- the header: the logo, the profile's pill
  local hh = px(84)
  local pw = kit.profile_pill(x + w, (hh - px(42)) / 2, px(42))
  draw_logo(x, 0, hh, s, w - pw - px(20))
  st.spaced(F.light, px(20), x, hh + px(20), lang.upper(lang.t("menu.choose", "Choose a mode")), C.label, px(20) * 0.3)
  local foot_h = px(64)
  local foot_y = scr.h - foot_h - px(26)
  -- an open branch's row of tabs over the foot's pills (from foot_y - 40): the panel's bottom 12 over it
  local row = branch_row_open(page)
  if cls == "stacked" then
    local panel_h = px(260)
    local ty = hh + px(70)
    local pb = foot_y - (row and px(52) or px(20))
    local th = pb - panel_h - ty - px(20)
    draw_tiles(list, x, ty, w, th, s, 2)
    draw_panel(list, x, pb - panel_h, w, panel_h, s, true)
    draw_foot(page, x, foot_y, w, foot_h, s)
  else
    local ty = hh + px(66)
    local panel_h = px(150)
    local panel_y = foot_y - panel_h - (row and px(52) or px(30))
    local th = panel_y - ty - px(34)
    draw_tiles(list, x, ty, w, th, s)
    local pw2 = math.min(w, math.max(px(1140), w * 0.7))
    if cls == "compact" then pw2 = w end
    draw_panel(list, x + (w - pw2) / 2, panel_y, pw2, panel_h, s, false)
    draw_foot(page, x, foot_y, w, foot_h, s)
  end
end

function M.input(ev, page)
  if ev.type == "move" then
    if turning then car.turn(true, ev.x, ev.y) end
    return false
  end
  if ev.type == "down" and ev.button == "right" and car_box then
    -- the car turns with the right button held over the garage tile (the left one opens the garage)
    local b = car_box
    if ev.x >= b[1] and ev.y >= b[2] and ev.x < b[1] + b[3] and ev.y < b[2] + b[4] then
      turning = true
      car.turn(true, ev.x, ev.y)
      return true
    end
  end
  if ev.type == "up" and turning then
    car.turn(false, ev.x, ev.y)
    turning = false
    return true
  end
  return false
end

return M
