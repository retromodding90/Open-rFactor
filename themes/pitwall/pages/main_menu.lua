-- Pit Wall's main menu (design A): the numbered menu on the left, the car in the middle, the next session on the right,
-- the PISTE button; laid out for every class of screen (Ratios.html). Every entry is one of the game's own: a tab of the
-- main menu's navigation bar (ui.tab: the same press as the game's tab), a page, a code of the game.
local M = {}
local st, generic, C, F
local scr
local buttons = {}   -- this frame's buttons: {x, y, w, h, act = function, id = widget id or nil}
local hover_i = nil
local focus_i = 1
local pending = nil  -- a launch in two steps: the mode's code, then LOAD CIRCUIT on its page
local turning = false

function M.init(style, gen)
  st, generic = style, gen
  C, F = style.color, style.font
end

function M.resize(screen)
  scr = screen
end

local function px(v)
  return st.px(scr.s, v)
end

-- The largest size (not over size, not under 11) at which the text fits w.
local function fit_size(font, size, text, w)
  local sz = size
  while sz > 11 and gfx.measure(font, sz, text) > w do sz = sz - 1 end
  return sz
end

local function button(x, y, w, h, act, id)
  buttons[#buttons + 1] = { x = x, y = y, w = w, h = h, act = act, id = id }
  if id then ui.region(id, x, y, w, h) end
  return #buttons
end

local function hot(i)
  return hover_i == i or focus_i == i
end

-- The game's entries: the navbar's tabs (branch 1 Customize: player, settings, vehicle; 2 Control: testing, race
-- weekend, race season, replays; 3 Connect: join, create, settings), found by their page or their code.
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

local MODE_CODE = {
  testday = "Check, then goto practice",
  weekend = "Check, then goto grandprix",
  championship = "Check, then goto championship",
}

local function mode_code()
  return MODE_CODE[game.mode()] or MODE_CODE.weekend
end

-- The entries of the menu, in the design's order.
local function entries(page)
  local tabs = tabs_of(page)
  local e = {}
  local function add(group, tab, label, act)
    if tab or act then
      e[#e + 1] = { group = group, label = label or (tab and tab.label) or "", tab = tab,
                    act = act or function()
                      if tab.page ~= "" then generic.set_title(tab.page, tab.label) end
                      ui.tab(tab.branch, tab.index)
                    end }
    end
  end
  add("run", find_tab(tabs, "Check, then goto practice"))
  add("run", find_tab(tabs, "Check, then goto grandprix"))
  add("run", find_tab(tabs, "Check, then goto championship"))
  add("run", find_tab(tabs, "Check, then goto multiplayer join"), lang.t("menu.multiplayer", "Multiplayer"))
  add("prep", find_tab(tabs, "VEHICLE_PAGE"))
  add("prep", nil, lang.t("menu.circuit", "Circuit"), function() ui.code(mode_code()) end)
  add("prep", find_tab(tabs, "Check, then goto replay"))
  add("prep", find_tab(tabs, "BASIC PAGE"))
  add("prep", find_tab(tabs, "BASICPROFILEPAGE"))
  return e
end

local function current_entry(list)
  local code = mode_code()
  for i, en in ipairs(list) do
    if en.tab and en.tab.code == code then return i end
  end
end

-- One line of the menu: its number, its label (the design's 01 COURSE RAPIDE).
local function draw_entry(i, n, en, x, y, w, h, chosen)
  local on = chosen
  if on then
    gfx.poly({ x, y, x + w - px(16), y, x + w, y + h / 2, x + w - px(16), y + h, x, y + h }, C.accent)
  elseif hot(i) then
    gfx.rect(x, y, w - px(16), h, C.hover)
  end
  local num = string.format("%02d", n)
  local ns = px(13)
  gfx.text(F.mono_b, ns, x + px(20), y + (h - ns * 1.3) / 2, num, on and C.accent_dark or C.muted)
  -- (the game's captions may start with a blank: trimmed, every label at the same place)
  local label = lang.upper(en.label):gsub("^%s+", ""):gsub("%s+$", "")
  local lx = x + px(20) + px(36)
  local lw = w - (lx - x) - px(24)
  local ls = fit_size(on and F.cond_b or F.cond, on and px(26) or px(24), label, lw)
  local _, lh = gfx.measure(F.cond, ls, "Ag")
  gfx.text(on and F.cond_b or F.cond, ls, lx, y + (h - lh) / 2, label, on and C.accent_dark or C.text)
  button(x, y, w, h, en.act)
end

local function section_label(text, x, y)
  gfx.text(F.medium, px(12), x, y, lang.upper(text), C.muted)
end

-- The navbar's three branch buttons of the game (Customize, Control, Connect): Pit Wall shows their tabs directly; each
-- branch's button is the label of the group that holds its tabs (a press opens its branch, as the game's).
local function branch_regions(page, x, y, w, h, branch)
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_BUTTON_SMART" and c.branch == branch then ui.region(c.id, x, y, w, h) end
  end
end

-- The menu, as a column (rows of h) or as a grid of two columns (portrait).
local function draw_menu(list, x, y, w, cols)
  local cur = current_entry(list)
  local n = 0
  local row_h = px(52)
  local group = nil
  local cy = y
  local col = 0
  local cw = cols == 2 and (w - px(8)) / 2 or w
  for i, en in ipairs(list) do
    if en.group ~= group then
      if col ~= 0 then cy = cy + row_h + px(6) col = 0 end
      group = en.group
      cy = cy + (n > 0 and px(16) or 0)
      section_label(en.group == "run" and lang.t("menu.run", "Race") or lang.t("menu.prepare", "Prepare"), x + px(4), cy)
      branch_regions(M.page, x, cy, w, px(20), en.group == "run" and 2 or 1)
      cy = cy + px(26)
    end
    n = n + 1
    local cx = x + col * (cw + px(8))
    draw_entry(#buttons + 1, n, en, cx, cy, cw, i == cur and px(60) or row_h, i == cur)
    if en.tab and en.tab.branch == 3 then branch_regions(M.page, cx, cy, cw, row_h, 3) end
    if cols == 2 then
      col = col + 1
      if col == 2 then col = 0 cy = cy + row_h + px(6) end
    else
      cy = cy + (i == cur and px(60) or row_h) + px(6)
    end
  end
  if col ~= 0 then cy = cy + row_h + px(6) end
  return cy
end

-- The car: its name, its number, team and livery, the 3D car, the livery's arrows and the car's pages.
local function draw_car(x, y, w, h, compact)
  local info = car.info()
  local pad = px(40)
  section_label(lang.t("car.yours", "Your car"), x + pad, y + px(36))
  local name = info and info.name or ""
  local ns = fit_size(F.cond_b, compact and px(40) or px(52), lang.upper(name), w - 2 * pad)
  gfx.text(F.cond_b, ns, x + pad, y + px(56), lang.upper(name), C.text)
  local _, nh = gfx.measure(F.cond_b, ns, "Ag")
  if info then
    local parts = {}
    if info.number and info.number ~= "" then parts[#parts + 1] = "#" .. info.number end
    if info.team and info.team ~= "" then parts[#parts + 1] = info.team end
    if info.skins and info.skins > 0 then
      parts[#parts + 1] = string.format(lang.t("car.livery", "Livery %d of %d"), math.max(1, info.skin), info.skins)
    end
    local line = table.concat(parts, "  ·  ")
    gfx.text(F.body, px(16), x + pad, y + px(60) + nh, gfx.fit(F.body, px(16), line, w - 2 * pad), C.text2)
    if info.state ~= "owned" and info.state and not info.allowed then
      local tag = info.state == "locked" and lang.upper(lang.t("car.locked", "Locked")) or (lang.upper(lang.t("car.buy", "To buy")) .. "  " .. info.price_text .. " cr")
      local ts = px(14)
      local tw = gfx.measure(F.semi, ts, tag) + px(20)
      st.cut(x + pad, y + px(92) + nh, tw, px(28), info.state == "locked" and C.line2 or C.accent, px(8), 0, 0, 0)
      gfx.text(F.semi, ts, x + pad + px(10), y + px(97) + nh, tag, info.state == "locked" and C.text or C.accent_dark)
    end
  end
  -- the floor's lines of the design under the car
  local fy = y + h * 0.62
  gfx.gradient(x, fy, w, y + h - fy, "#12141700", "#121417", true)
  local cx, cy, cw, ch = x + px(20), y + px(120) + nh, w - px(40), h - px(200) - nh
  if ch > px(80) then
    car.view(cx, cy, cw, ch, { dist = 4.3, height = 0.35 })
    button(cx, cy, cw, ch, function() end) -- the car: dragged with the left button, it turns
    M.car_box = { cx, cy, cw, ch }
  end
  -- the bottom row: the livery's arrows, the car's pages
  local by = y + h - px(76)
  local bh = px(44)
  local bx = x + pad
  local function small(label, act, w2)
    local bw = w2 or (gfx.measure(F.semi, px(15), label) + px(36))
    local i = button(bx, by, bw, bh, act)
    gfx.rect(bx, by, bw, bh, hot(i) and C.hover or C.field)
    st.frame(bx, by, bw, bh, focus_i == i and C.accent or C.line)
    gfx.text(F.semi, px(15), bx, by + (bh - px(15) * 1.25) / 2, label, C.text, "center", bw)
    bx = bx + bw + px(10)
  end
  small("‹", function() car.skin(-1) end, bh)
  small("›", function() car.skin(1) end, bh)
  if bx + px(200) < x + w then small(lang.upper(lang.t("menu.vehicle", "Vehicle")), function() ui.open("VEHICLE_PAGE") end) end
  if bx + px(200) < x + w then small(lang.tr("UPGRADES"), function() ui.open("VEHICLE_PAGE_PARTS") end) end
end

-- The next session: its circuit, its map, a few facts, "change circuit", PISTE.
local function draw_session(x, y, w, h, piste_h)
  local pad = px(32)
  section_label(lang.t("session.next", "Next session"), x + pad, y + pad)
  local cy = y + pad + px(26)
  local cw = w - 2 * pad
  local track = game.track()
  local card_h = math.min(px(330), h - px(26) - piste_h - px(120))
  if card_h > px(140) then
    st.cut(x + pad, cy, cw, card_h, C.card, 0, px(18), 0, 0)
    st.frame(x + pad, cy, cw, card_h, C.line)
    local name = lang.upper(track.name or "")
    local ts = fit_size(F.cond_b, px(32), name, cw - px(40))
    gfx.text(F.cond_b, ts, x + pad + px(20), cy + px(18), name, C.text)
    local my = cy + px(24) + ts * 1.1
    local mh = card_h - (my - cy) - px(96)
    if track.map and mh > px(40) then
      gfx.game_image(track.map, x + pad + px(20), my + px(6), math.min(cw - px(40), mh * 2), mh)
    end
    -- the facts: the mode, the opponents, the series, the race and its start (game.next: as the session's pages set them)
    local label = (current_entry(M.list or {}) and M.list[current_entry(M.list)].label) or ""
    local facts = {
      { lang.t("session.mode", "Mode"), label:match("^%s*(.-)%s*$") },
      { lang.t("session.opponents", "Opponents"), tostring(game.opponents()) },
    }
    local series = game.series()
    if series then facts[#facts + 1] = { lang.t("session.series", "Series"), series.name } end
    local nx = game.next()
    if nx and nx.race_laps then
      local laps = string.format("%d %s", nx.race_laps, lang.t("session.laps", "laps"))
      local mins = string.format("%d %s", nx.race_minutes or 0, lang.t("session.minutes", "min"))
      local f = nx.finish_index
      local race = f == 0 and string.format("%d %%", math.floor((nx.race_length or 0) * 100 + 0.5)) or f == 2 and mins or
        f == 3 and (laps .. " / " .. mins) or laps
      if nx.start_time and nx.start_time ~= "" then race = race .. "  \u{B7}  " .. nx.start_time end
      facts[#facts + 1] = { lang.t("session.race", "Race"), race }
    end
    local fy = cy + card_h - px(84)
    local colw = (cw - px(40)) / 2
    for i, f in ipairs(facts) do
      local fx = x + pad + px(20) + ((i - 1) % 2) * colw
      local fyy = fy + math.floor((i - 1) / 2) * px(40)
      gfx.text(F.body, px(12), fx, fyy, lang.upper(f[1]), C.muted)
      gfx.text(F.semi, px(14), fx, fyy + px(15), gfx.fit(F.semi, px(14), f[2], colw - px(10)), C.text)
    end
    cy = cy + card_h + px(16)
  end
  local bh = px(48)
  local i = button(x + pad, cy, cw, bh, function() ui.code(mode_code()) end)
  gfx.rect(x + pad, cy, cw, bh, hot(i) and C.hover or C.field)
  st.frame(x + pad, cy, cw, bh, focus_i == i and C.accent or C.line)
  local cl = lang.t("session.change", "Change circuit")
  gfx.text(F.semi, fit_size(F.semi, px(16), cl, cw - px(20)), x + pad, cy + (bh - px(16) * 1.25) / 2, cl, C.text, "center", cw)
  -- PISTE: the mode's circuit page, then its LOAD CIRCUIT
  local py = y + h - piste_h - pad
  local j = button(x + pad, py, cw, piste_h, function()
    pending = { stage = 1, frames = 0 }
  end)
  ui.region("go", x + pad, py, cw, piste_h) -- the launch, named for the tests (themeflow)
  st.cut(x + pad, py, cw, piste_h, hot(j) and "#FF7E33" or C.accent, px(18), 0, px(18), 0)
  local label = lang.upper(lang.t("track.go", "Track"))
  local ps = fit_size(F.cond_b, px(34), label, cw - px(70))
  local lw, plh = gfx.measure(F.cond_b, ps, label)
  local lx = x + pad + (cw - lw - ps * 0.7) / 2
  gfx.text(F.cond_b, ps, lx, py + (piste_h - plh) / 2, label, C.accent_dark)
  st.arrow(lx + lw + ps * 0.25, py + piste_h / 2 - ps * 0.25, ps * 0.45, C.accent_dark)
end

-- The launch in two steps: the mode's code opens its circuit page, LOAD CIRCUIT loads the track there (main.lua calls
-- it every frame, whatever the page: the second step is on the circuit page).
function M.tick(page)
  if not pending then return end
  pending.frames = pending.frames + 1
  if pending.stage == 1 then
    ui.code(mode_code())
    pending.stage = 2
  elseif pending.stage == 2 then
    local b = ui.control("APP_BUTTON_CIRCUITSELECT")
    if b and b.state == "shown" then
      ui.press(b.id)
      pending = nil
    elseif pending.frames > 30 then
      pending = nil
    end
  end
end

function M.draw(page, body, under)
  buttons = {}
  M.car_box = nil
  M.page = page
  local list = entries(page)
  M.list = list
  local safe = scr.safe
  local cls = scr.class
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  if cls == "stacked" then
    -- portrait: the car on top, the menu in two columns, the session, PISTE across the width
    local car_h = math.floor(h0 * 0.36)
    gfx.rect(x0, y0, w0, car_h, "#15171A")
    draw_car(x0, y0, w0, car_h, true)
    local my = draw_menu(list, x0 + px(24), y0 + car_h + px(16), w0 - px(48), 2)
    local rest = y0 + h0 - my
    gfx.rect(x0, my, w0, rest, C.panel)
    draw_session(x0, my, w0, rest, px(76))
  elseif cls == "compact" then
    -- 4:3, 5:4, 3:2: the menu on the left (280 s), the car in the middle, the session under the car
    local mw = px(280)
    gfx.rect(x0, y0, mw, h0, C.panel)
    gfx.rect(x0 + mw - 1, y0, 1, h0, C.line)
    draw_menu(list, x0 + px(20), y0 + px(28), mw - px(20), 1)
    local cx = x0 + mw
    local cw = w0 - mw
    local sh = math.floor(h0 * 0.42)
    gfx.rect(cx, y0, cw, h0 - sh, "#15171A")
    draw_car(cx, y0, cw, h0 - sh, true)
    gfx.rect(cx, y0 + h0 - sh, cw, sh, C.panel)
    gfx.rect(cx, y0 + h0 - sh, cw, 1, C.line)
    -- the session's card under the car, PISTE at its foot
    draw_session(cx, y0 + h0 - sh, cw, sh, px(64))
  else
    -- standard, wide, very wide, three screens: the design as it is, the borders fixed, the middle wider
    local mw, sw = px(360), px(380)
    gfx.rect(x0, y0, mw, h0, C.panel)
    gfx.rect(x0 + mw - 1, y0, 1, h0, C.line)
    draw_menu(list, x0 + px(32), y0 + px(32), mw - px(32), 1)
    local cx, cw = x0 + mw, w0 - mw - sw
    gfx.rect(cx, y0, cw, h0, "#15171A")
    -- the design's floor lines
    for k = 0, math.floor(cw / px(80)) do
      gfx.rect(cx + k * px(80), y0 + h0 * 0.67, 1, h0 * 0.33, "#23262B")
    end
    draw_car(cx, y0, cw, h0, false)
    gfx.rect(x0 + w0 - sw, y0, sw, h0, C.panel)
    gfx.rect(x0 + w0 - sw, y0, 1, h0, C.line)
    draw_session(x0 + w0 - sw, y0, sw, h0, px(76))
  end
end

function M.input(ev, page)
  if ev.type == "move" then
    hover_i = nil
    for i = #buttons, 1, -1 do
      local b = buttons[i]
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then hover_i = i break end
    end
    if turning then car.turn(true, ev.x, ev.y) end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    local cb = M.car_box
    if cb and ev.x >= cb[1] and ev.y >= cb[2] and ev.x < cb[1] + cb[3] and ev.y < cb[2] + cb[4] then
      turning = true
      car.turn(true, ev.x, ev.y)
      return true
    end
    for i = #buttons, 1, -1 do
      local b = buttons[i]
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then
        focus_i = i
        b.act()
        return true
      end
    end
    return false
  end
  if ev.type == "up" then
    if turning then car.turn(false, ev.x, ev.y) end
    turning = false
    return false
  end
  if ev.type == "pad" or ev.type == "key" then
    local k = ev.button or ev.key
    if k == "down" or k == "right" then focus_i = math.min(#buttons, focus_i + 1) return true end
    if k == "up" or k == "left" then focus_i = math.max(1, focus_i - 1) return true end
    if (k == "cross" or k == "enter") and buttons[focus_i] then buttons[focus_i].act() return true end
  end
  return false
end

return M
