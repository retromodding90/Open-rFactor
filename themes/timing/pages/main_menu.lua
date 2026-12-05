-- Timing Board's main menu (design C): a grid of the board's tiles. The amber TRACK tile starts the chosen mode's
-- circuit; the car's tile shows the 3D car (car.view, turned with the pointer, its livery's arrows); the modes' tiles
-- (test day, race weekend, championship, multiplayer); the circuit, the replays, the settings; the header's index has
-- every other entry of the game's menu. Every tile is one of the game's own entries: a tab of the main menu's
-- navigation bar (ui.tab, the same press as the game's), a code of the game, a page.
local M = { PAGES = { "MAIN MENU" } }

local st, W, chrome, C, F
local scr
local pending = nil  -- the TRACK tile's launch in two steps: the mode's code, then LOAD CIRCUIT on its page

function M.init(env)
  st, W, chrome = env.style, env.widgets, env.chrome
  C, F = st.color, st.font
end

function M.resize(screen)
  scr = screen
end

local function px(v) return st.px(v) end

local function tabs_of(page)
  local nav = chrome.navbar(page)
  return nav and nav.tabs or {}
end

local function find_tab(tabs, what)
  for _, t in ipairs(tabs) do
    if t.page == what or t.code == what then return t end
  end
end

local CODE = {
  testday = "Check, then goto practice",
  weekend = "Check, then goto grandprix",
  championship = "Check, then goto championship",
}

-- The mode the TRACK tile starts: the one chosen last, else the race weekend.
local function mode()
  local m = game.mode()
  if CODE[m] then return m end
  return "weekend"
end

local function go_tab(t)
  if t then
    chrome.set_title(t.page, t.label)
    ui.tab(t.branch, t.index)
  end
end

-- The launch: the mode's code opens its circuit page, LOAD CIRCUIT loads the track there.
local function run_pending()
  if not pending then return end
  pending.frames = pending.frames + 1
  if pending.stage == 1 then
    ui.code(CODE[pending.mode])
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

-- A tile: the panel, its small line (top), its title (bottom), pressed as a whole.
local function tile(key, x, y, w, h, small, title, act, opts)
  opts = opts or {}
  local hot = W.is_hot(key)
  local prim = opts.primary
  local bg = prim and (hot and C.accent_hot or C.accent) or (hot and C.hover or C.panel)
  gfx.rect(x, y, w, h, bg)
  st.frame(x, y, w, h, prim and bg or (W.is_focus(key) and C.accent or C.line))
  local pad = opts.pad or px(18)
  local ink = prim and C.ink or C.text
  local sub = prim and C.ink or C.muted
  if small and small ~= "" then
    gfx.text(F.mono_s, st.fs(14), x + pad, y + pad * 0.9, gfx.fit(F.mono_s, st.fs(14), lang.upper(small), w - 2 * pad), sub)
  end
  if title and title ~= "" then
    local t = lang.upper(title)
    local size = st.fit_size(F.head, st.fs(opts.size or 28), t, w - 2 * pad)
    local lh = st.line_h(F.head, size)
    local ty = opts.middle and (y + (h - lh) / 2) or (y + h - pad * 0.8 - lh)
    if h < lh + 2 * pad * 0.5 then ty = y + (h - lh) / 2 end
    gfx.text(F.head, size, x + pad, ty, t, ink)
  end
  if opts.disabled then
    gfx.rect(x, y, w, h, "#05060799")
  else
    W.hit(key, x, y, w, h, act, "button")
  end
end

-- The circuit's outline drawn as the design's (a closed polyline in the accent's second colour): a stand-in for the
-- track's map (the interface gives the track's name, not its shape).
local function outline(x, y, w, h)
  local pts = { 0.08, 0.81, 0.2, 0.25, 0.58, 0.17, 0.7, 0.44, 0.9, 0.36, 0.93, 0.78, 0.5, 0.86 }
  local n = #pts / 2
  for i = 0, n - 1 do
    local j = (i + 1) % n
    gfx.line(x + pts[i * 2 + 1] * w, y + pts[i * 2 + 2] * h, x + pts[j * 2 + 1] * w, y + pts[j * 2 + 2] * h, math.max(2, px(4)), C.cyan)
  end
end

-- The TRACK tile: the next session (the circuit, the mode), the big word, the series.
local function track_tile(page, x, y, w, h, tabs)
  local m = mode()
  local mt = find_tab(tabs, CODE[m])
  local track = game.track()
  local top = lang.t("mm.next", "Next session")
  local parts = { top }
  if track and track.name and track.name ~= "" then parts[#parts + 1] = track.name end
  if mt and mt.label then parts[#parts + 1] = (mt.label:gsub("^%s+", ""):gsub("%s+$", "")) end
  local series = game.series()
  local low = {}
  -- the next session as the profile keeps it (game.next): its field, its weather, its start time
  local nx = game.next and game.next() or nil
  local n = nx and nx.opponents or (game.opponents and game.opponents())
  local f = lang.t("mm.opponents", "%d opponents")
  if type(n) == "number" and f:find("%d", 1, true) then low[#low + 1] = string.format(f, n) end
  if nx and nx.weather and nx.weather ~= "" then low[#low + 1] = nx.weather end
  if nx and nx.start_time and nx.start_time ~= "" then low[#low + 1] = nx.start_time end
  if series and series.name and #low < 3 then low[#low + 1] = series.name end
  local bottom = table.concat(low, " · ")
  local key = "mm.track"
  local hot = W.is_hot(key)
  local bg = hot and C.accent_hot or C.accent
  gfx.rect(x, y, w, h, bg)
  local pad = px(28)
  local fs = st.fs(14)
  gfx.text(F.mono_s, fs, x + pad, y + pad, gfx.fit(F.mono_s, fs, lang.upper(table.concat(parts, " · ")), w - 2 * pad), C.ink)
  local word = lang.upper(lang.t("mm.go", "Track"))
  local size = st.fit_size(F.head, st.fs(84), word, w - 2 * pad)
  local lh = st.line_h(F.head, size)
  while size > 11 and lh > h - 2 * pad - 2 * st.line_h(F.mono_s, fs) do
    size = size - 2
    lh = st.line_h(F.head, size)
  end
  gfx.text(F.head, size, x + pad - px(4), y + (h - lh) / 2, word, C.ink)
  -- the arrow of "go"
  local ww = gfx.measure(F.head, size, word)
  if x + pad + ww + lh * 0.7 < x + w - pad then st.arrow(x + pad + ww + lh * 0.2, y + (h - lh * 0.5) / 2, lh * 0.5, C.ink, 1) end
  gfx.text(F.mono_s, fs, x + pad, y + h - pad - st.line_h(F.mono_s, fs), gfx.fit(F.mono_s, fs, lang.upper(bottom), w - 2 * pad), C.ink)
  W.hit(key, x, y, w, h, function() pending = { stage = 1, frames = 0, mode = m } end, "button")
  ui.region("go", x, y, w, h)
  W.focus_first(key)
end

-- The car's tile: its name and number, the 3D car (dragged with the pointer, it turns), the livery's arrows, the
-- vehicle page (a press on the tile).
local function car_tile(page, x, y, w, h, tabs)
  local key = "mm.car"
  local vt = find_tab(tabs, "VEHICLE_PAGE")
  W.hit(key, x, y, w, h, function() go_tab(vt) end, "button")
  local hot = W.is_hot(key)
  gfx.rect(x, y, w, h, hot and C.hover or C.panel)
  st.frame(x, y, w, h, W.is_focus(key) and C.accent or C.line)
  local pad = px(22)
  local info = car.info() or {}
  local bs = px(40)
  local buttons = w > px(360)
  local tw = w - 2 * pad - (buttons and (2 * bs + px(24)) or 0)
  st.label(x + pad, y + pad, lang.t("mm.car", "Car"), 13)
  local name = lang.upper(info.name or "")
  if info.number and tostring(info.number) ~= "" and not name:find("#" .. tostring(info.number), 1, true) then name = name .. " · #" .. info.number end
  local ny = y + pad + px(20)
  local ns = st.fit_size(F.head, st.fs(40), name, tw)
  gfx.text(F.head, ns, x + pad, ny, name, C.text)
  local nh = st.line_h(F.head, ns)
  local line = {}
  if info.team and info.team ~= "" then line[#line + 1] = info.team end
  if info.skins and info.skins > 0 then
    line[#line + 1] = string.format("%s %d/%d", lang.t("mm.livery", "Livery"), math.max(1, info.skin or 1), info.skins)
  end
  local buy = info.state == "buy" and (info.price or 0) > 0
  if buy then line[#line + 1] = lang.t("mm.buy", "Purchase") .. " " .. (info.price_text or "") end
  if info.state == "locked" then line[#line + 1] = lang.t("mm.locked", "Locked") end
  local ly = ny + nh
  local ms = st.fs(14)
  gfx.text(F.mono, ms, x + pad, ly, gfx.fit(F.mono, ms, lang.upper(table.concat(line, "  ·  ")), w - 2 * pad), buy and C.accent or C.muted)
  -- the design's line under the car, in the second colour
  gfx.rect(x + pad, y + h - px(18), w - 2 * pad, math.max(1, px(2)), C.cyan)
  local cy = ly + st.line_h(F.mono, ms) + px(4)
  local ch = y + h - px(20) - cy
  if ch > px(60) then
    local k = (ch / math.max(1, w - px(20))) / 0.74
    car.view(x + px(10), cy, w - px(20), ch, { dist = math.max(2.6, math.min(5.2, 5.2 * math.sqrt(k))), height = 0.45 })
    W.hit("mm.carview", x + px(10), cy, w - px(20), ch, nil, "car", { drag = function(ev, down) car.turn(down, ev.x, ev.y) end })
  end
  if buttons then
    local bx = x + w - pad - 2 * bs - px(8)
    W.own_button("mm.skin-", bx, y + pad, bs, bs, "‹", function() car.skin(-1) end, { size = 22 })
    W.own_button("mm.skin+", bx + bs + px(8), y + pad, bs, bs, "›", function() car.skin(1) end, { size = 22 })
  end
end

-- The grid's tiles (their order: the design's).
local function mode_tiles(tabs)
  local t = {}
  local function add(k, num, tab, fallback)
    local label = tab and tab.label and (tab.label:gsub("^%s+", ""):gsub("%s+$", "")) or fallback
    t[#t + 1] = { key = k, num = num, tab = tab, title = label }
  end
  add("mm.test", "02", find_tab(tabs, CODE.testday), lang.t("mm.testday", "Test day"))
  add("mm.weekend", "03", find_tab(tabs, CODE.weekend), lang.t("mm.weekend", "Race weekend"))
  add("mm.champ", "04", find_tab(tabs, CODE.championship), lang.t("mm.champ", "Championship"))
  add("mm.multi", "05", find_tab(tabs, "Check, then goto multiplayer join") or find_tab(tabs, "MPLOBBY"), lang.t("mm.multi", "Multiplayer"))
  return t
end

local function small_tiles(tabs)
  return {
    { key = "mm.circuit", title = lang.t("mm.circuit", "Circuit"), act = function() ui.code(CODE[mode()]) end, outline = true,
      small = (game.track() or {}).name },
    { key = "mm.replays", tab = find_tab(tabs, "Check, then goto replay") },
    { key = "mm.settings", tab = find_tab(tabs, "BASIC PAGE") },
    { key = "mm.profile", tab = find_tab(tabs, "BASICPROFILEPAGE") },
  }
end

local function draw_small(s, x, y, w, h)
  local title = s.title or (s.tab and s.tab.label and (s.tab.label:gsub("^%s+", ""):gsub("%s+$", ""))) or ""
  local act = s.act or function() go_tab(s.tab) end
  tile(s.key, x, y, w, h, nil, title, act, { size = 22, middle = not s.small, disabled = not s.act and not s.tab })
  if s.small and s.small ~= "" then
    gfx.text(F.mono, st.fs(12), x + px(18), y + px(10), gfx.fit(F.mono, st.fs(12), lang.upper(s.small), w - px(36) - px(110)), C.muted)
  end
  if s.outline and w > px(220) then outline(x + w - px(110), y + (h - px(44)) / 2, px(90), px(44)) end
end

local function draw_mode(t, x, y, w, h)
  local cur = t.tab and t.tab.code == CODE[mode()]
  local small = t.num
  if cur then small = small .. " · " .. lang.t("mm.current", "current") end
  tile(t.key, x, y, w, h, small, t.title, function() go_tab(t.tab) end, { disabled = not t.tab })
  if cur then gfx.rect(x, y, math.max(2, px(4)), h, C.accent) end
end

function M.draw(page, body, under)
  local tabs = tabs_of(page)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g = px(12)
  local cls = scr.class
  local modes = mode_tiles(tabs)
  local smalls = small_tiles(tabs)
  if cls == "stacked" then
    -- portrait: TRACK across the width, the car under it, the modes two by two, the small tiles two by two
    local rh = (h0 - 6 * g) / 6.7
    track_tile(page, x0, y0, w0, rh * 1.6, tabs)
    local y = y0 + rh * 1.6 + g
    car_tile(page, x0, y, w0, rh * 1.9, tabs)
    y = y + rh * 1.9 + g
    local hw = (w0 - g) / 2
    for i, t in ipairs(modes) do
      local cx = x0 + ((i - 1) % 2) * (hw + g)
      local cy = y + math.floor((i - 1) / 2) * (rh + g)
      draw_mode(t, cx, cy, hw, rh)
    end
    y = y + 2 * (rh + g)
    for i, s in ipairs(smalls) do
      local cx = x0 + ((i - 1) % 2) * (hw + g)
      local cy = y + math.floor((i - 1) / 2) * (rh * 0.6 + g)
      draw_small(s, cx, cy, hw, rh * 0.6)
    end
  else
    -- the design's grid: 12 columns and 6 rows; TRACK 5 x 3, the car 7 x 3, the modes 3 x 2, the small tiles 3 x 1.
    -- On a wide screen the columns keep the design's width and the car's tile takes the rest: the board widens in its
    -- middle; in compact (4:3) the grid is the same, narrower.
    local std_w = math.min(w0, h0 * 1.78 * 1.12)
    local extra = w0 - std_w
    local u = (std_w - 11 * g) / 12
    local rh = (h0 - 5 * g) / 6
    local tw = 5 * u + 4 * g
    track_tile(page, x0, y0, tw, 3 * rh + 2 * g, tabs)
    car_tile(page, x0 + tw + g, y0, w0 - tw - g, 3 * rh + 2 * g, tabs)
    local y = y0 + 3 * (rh + g)
    local mw = (w0 - 3 * g) / 4
    for i, t in ipairs(modes) do
      draw_mode(t, x0 + (i - 1) * (mw + g), y, mw, 2 * rh + g)
    end
    y = y + 2 * (rh + g)
    local sw = (w0 - 3 * g) / 4
    for i, s in ipairs(smalls) do
      draw_small(s, x0 + (i - 1) * (sw + g), y, sw, rh)
    end
    local _ = extra
  end
end

-- Every frame, whatever the page: the TRACK tile's launch goes on on the circuit page it opened.
function M.tick(page)
  run_pending()
end

return M
