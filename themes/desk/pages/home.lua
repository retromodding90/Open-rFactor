-- The main menu as the "Paddock" window: the way to the track in three numbered steps (the series, the car, the
-- session) beside the car in 3D (the menus' car, car.view, its livery stepped as the game's list does), and the big
-- default button "Take the track". Every step acts through the main menu's navigation bar (ui.tab) or opens the page the
-- game's own button opens (ui.open).
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local desk = require("desk")
local home = {}

local function fieldset(x, y, w, h, legend)
  local C = st.c
  local fs = st.fs(14)
  local lh = st.lh(st.f.semi, fs)
  local ty = y + lh / 2
  st.frame(x, ty, w, h - lh / 2, C.sep2)
  gfx.rect(x + 1, ty + 1, w - 2, 1, "#FFFFFF")
  local lw = st.tw(st.f.semi, fs, legend) + st.px(12)
  gfx.rect(x + st.px(10), ty - 1, lw, 3, C.win)
  gfx.text(st.f.semi, fs, x + st.px(16), y, legend, C.ink)
  return y + lh + st.px(4)
end

-- A radio button.
local function radio(key, label, x, y, w, h, on, win, fn, dis)
  local C = st.c
  local fs = st.fs(14)
  local r = math.min(h, st.px(16)) / 2
  local cx, cy = x + r, y + h / 2
  st.circle(cx, cy, r, C.frame, 16)
  st.circle(cx, cy, r - 1, dis and C.field_off or C.field, 16)
  if on then st.circle(cx, cy, r * 0.45, dis and C.disabled or C.ink, 12) end
  local tw = st.tw(st.f.regular, fs, label)
  st.textv(st.f.regular, fs, x + 2 * r + st.px(8), y, w - 2 * r - st.px(8), h, label, dis and C.disabled or C.ink)
  if hot.focus == key then st.frame(x + 2 * r + st.px(5), y + 1, math.min(tw, w - 2 * r - st.px(8)) + st.px(6), h - 2, C.focus) end
  if not dis then hot.add({ key = key, x = x, y = y, w = math.min(w, 2 * r + st.px(12) + tw), h = h, win = win, click = fn }) end
end

-- The car's viewer: a sunken frame, the car turning in it (the pointer turns it), its livery's arrows under it.
function home.viewer(ctx, win, x, y, w, h, o)
  o = o or {}
  local C = st.c
  local fs = st.fs(13)
  local bar = st.px(34)
  local vx, vy, vw, vh = x, y, w, h - bar
  st.sunken(vx, vy, vw, vh, "#DCE3EA")
  gfx.gradient(vx + 2, vy + 2, vw - 4, vh * 0.65, "#F4F7FA", "#C9D3DE")
  gfx.gradient(vx + 2, vy + 2 + vh * 0.65, vw - 4, vh * 0.35 - 4, "#B9C4D0", "#E4E9EF")
  -- (a box narrower than the showroom's: the camera farther, so that the whole car shows)
  local ar = (vw - 4) / math.max(1, vh - 4)
  local dist = o.dist or (ar < 1.6 and 5 * 1.6 / math.max(0.4, ar) or nil)
  car.view(vx + 2, vy + 2, vw - 4, vh - 4, { dist = dist, height = o.height })
  hot.add({ key = "car:turn", x = vx, y = vy, w = vw, h = vh, win = win, turn = true, focusable = false,
    tip = txt.t("car.turn", "Drag to turn the car") })
  local info = car.info()
  local by = y + h - bar + st.px(4)
  local bh = bar - st.px(6)
  local aw = st.px(34)
  if info and info.skins and info.skins > 1 then
    W.tbutton("car:prev", "", x, by, aw, bh, win, function() car.skin(-1) end, { icon = "back", tip = txt.t("car.prev", "Previous livery") })
    W.tbutton("car:next", "", x + w - aw, by, aw, bh, win, function() car.skin(1) end, { icon = "forward", tip = txt.t("car.next", "Next livery") })
  end
  if info then
    local s = info.skin_name ~= "" and info.skin_name or info.name
    if info.skins and info.skins > 1 then s = s .. string.format("  (%d / %d)", info.skin, info.skins) end
    st.textv(st.f.regular, fs, x + aw + st.px(6), by, w - 2 * aw - st.px(12), bh, s, C.ink2, "center")
  end
end

-- The steps: the series, the car, the session (its circuit), the default button.
local function steps(ctx, win, x, y, w, h)
  local C = st.c
  local page = ctx.page
  local fs = st.fs(14)
  local lh = st.lh(st.f.regular, fs)
  local gap = st.px(12)
  local bh = st.px(30)
  local ser = game.series()
  local info = car.info()
  local nb = desk.navbar(page)
  local function has_tab(b, i)
    for _, t in ipairs(nb and nb.tabs or {}) do if t.branch == b and t.index == i then return t end end
  end
  local change = txt.t("home.change", "Change…")
  local cw = W.bw(change, fs)
  -- 1 the series
  local fh = st.px(26) + lh * 2 + st.px(14)
  local yy = fieldset(x, y, w, fh, "1 · " .. txt.t("home.series", "Racing series"))
  st.text(st.f.semi, fs, x + st.px(14), yy, w - cw - st.px(34), ser and ser.name or "", C.ink)
  if ser and ser.season and ser.season ~= "" then
    st.text(st.f.regular, st.fs(13), x + st.px(14), yy + lh, w - cw - st.px(34), ser.season, C.ink3)
  end
  W.tbutton("home:series", change, x + w - cw - st.px(12), yy, cw, bh, win, function()
    W.titles["PROFILE_RACING_SERIES"] = txt.t("home.series", "Racing series")
    ui.open("PROFILE_RACING_SERIES")
  end, { size = fs, disabled = ctx.modal })
  y = y + fh + gap
  -- 2 the car
  fh = st.px(26) + lh * 2 + st.px(14)
  yy = fieldset(x, y, w, fh, "2 · " .. txt.t("home.car", "Car"))
  if info then
    st.text(st.f.semi, fs, x + st.px(14), yy, w - cw - st.px(34), info.name, C.ink)
    local sub = info.team
    if info.state == "buy" then sub = sub .. " · " .. txt.f("home.forsale", "for sale: {1}", info.price_text)
    elseif info.state == "locked" then sub = sub .. " · " .. txt.t("home.locked", "locked") end
    st.text(st.f.regular, st.fs(13), x + st.px(14), yy + lh, w - cw - st.px(34), sub, info.state == "owned" and C.ink3 or C.warn)
  end
  W.tbutton("home:car", change, x + w - cw - st.px(12), yy, cw, bh, win, function() ui.tab(1, 2) end,
    { size = fs, disabled = ctx.modal or not has_tab(1, 2) })
  y = y + fh + gap
  -- 3 the session: its kind (the navigation bar's race tabs), its circuit
  local modes = { { 0, "testday" }, { 1, "weekend" }, { 2, "championship" } }
  local rows = 0
  for _, m in ipairs(modes) do if has_tab(2, m[1]) then rows = rows + 1 end end
  local rh = math.max(st.px(24), lh + st.px(6))
  fh = st.px(26) + rows * rh + lh * 2 + st.px(22)
  yy = fieldset(x, y, w, fh, "3 · " .. txt.t("home.session", "Session and circuit"))
  local mode = game.mode()
  for _, m in ipairs(modes) do
    local t = has_tab(2, m[1])
    if t then
      radio("home:mode" .. m[1], txt.label(t.label), x + st.px(14), yy, w - st.px(28), rh, mode == m[2], win,
        function() ui.tab(2, m[1]) end, ctx.modal)
      yy = yy + rh
    end
  end
  local tr = game.track()
  local choose = txt.t("home.choose", "Choose…")
  local chw = W.bw(choose, st.fs(13))
  st.textv(st.f.regular, st.fs(13), x + st.px(14), yy, w - chw - st.px(40), lh + st.px(8),
    txt.f("home.circuit", "Circuit: {1}", tr and tr.name or "—"), C.ink2)
  local mi = mode == "testday" and 0 or mode == "championship" and 2 or 1
  W.tbutton("home:circuit", choose, x + w - chw - st.px(12), yy, chw, lh + st.px(8), win, function() ui.tab(2, mi) end,
    { size = st.fs(13), disabled = ctx.modal or not has_tab(2, mi) })
  -- the next session as the profile keeps it (game.next): its opponents, its race, its start, its weather
  local nx = game.next and game.next() or nil
  if nx then
    local parts = {}
    if nx.opponents then parts[#parts + 1] = txt.f("home.opponents", "{1} opponents", nx.opponents) end
    if nx.finish and nx.finish ~= "" then parts[#parts + 1] = txt.trim(nx.finish)
    elseif nx.race_laps and nx.race_laps > 0 then parts[#parts + 1] = txt.f("home.laps", "{1} laps", nx.race_laps) end
    if nx.start_time and nx.start_time ~= "" then parts[#parts + 1] = txt.trim(nx.start_time) end
    if nx.weather and nx.weather ~= "" then parts[#parts + 1] = txt.trim(nx.weather) end
    if #parts > 0 then
      st.text(st.f.regular, st.fs(12), x + st.px(14), yy + lh + st.px(10), w - st.px(28), table.concat(parts, "  ·  "), C.ink3)
    end
  end
  y = y + fh + gap
  return y
end

-- The height the steps take at a width (their fieldsets, as steps() draws them).
local function steps_height(ctx)
  local fs = st.fs(14)
  local lh = st.lh(st.f.regular, fs)
  local rh = math.max(st.px(24), lh + st.px(6))
  local gap = st.px(12)
  local nb = desk.navbar(ctx.page)
  local rows = 0
  for _, t in ipairs(nb and nb.tabs or {}) do if t.branch == 2 and t.index <= 2 then rows = rows + 1 end end
  local f12 = st.px(26) + lh * 2 + st.px(14)
  return 2 * (f12 + gap) + st.px(26) + rows * rh + lh * 2 + st.px(22)
end

function home.draw(ctx, win, x, y, w, h)
  local C = st.c
  local pad = st.px(16)
  local prof = game.profile()
  local bottom_h = st.px(52)
  local bottom = y + h - bottom_h
  local need = steps_height(ctx)
  local top = y + st.px(12)
  -- the welcome line, when there is room for it
  local fs = st.fs(18)
  if bottom - top - need > st.px(140) then
    st.text(st.f.semi, fs, x + pad, top, w - 2 * pad, txt.f("home.hello", "Hello, {1}", prof and prof.name or ""), C.ink)
    top = top + st.lh(st.f.semi, fs) + st.px(10)
  end
  local side = w >= st.px(760) or (bottom - top - need < st.px(120) and w >= st.px(520))
  if side then
    -- the steps at the left, the car at the right
    local sw = math.floor(math.min(w * (w < st.px(760) and 0.56 or 0.46), st.px(470)))
    steps(ctx, win, x + pad, top, sw, bottom - top)
    home.viewer(ctx, win, x + pad + sw + st.px(16), top, w - 2 * pad - sw - st.px(16), bottom - top - st.px(8))
  else
    -- the car on top, the steps under it
    local vh = math.max(st.px(90), bottom - top - need - st.px(12))
    home.viewer(ctx, win, x + pad, top, w - 2 * pad, vh)
    steps(ctx, win, x + pad, top + vh + st.px(12), w - 2 * pad, bottom - top - vh - st.px(12))
  end
  -- the foot: the default button, the way to the track
  gfx.rect(x, bottom, w, 1, C.sep)
  local d = ctx.drive
  local bfs = st.fs(15)
  local label = d.label
  local bw = math.max(st.px(200), W.bw(label, bfs, "play", true) + st.px(20))
  local bh = st.px(34)
  W.tbutton("home:go", label, x + w - pad - bw, bottom + (bottom_h - bh) / 2, bw, bh, win, function() d.act() end,
    { default = true, icon = "play", icon_color = C.good, size = bfs, disabled = not d.ok, tip = txt.t("drive.tip", "The way to the track, from any page") })
  st.textv(st.f.regular, st.fs(13), x + pad, bottom, w - bw - 3 * pad, bottom_h,
    txt.t("home.hint", "One press loads the circuit; at the monitor, Drive puts you in the car."), C.ink3)
  return true
end

function home.title(ctx)
  local ser = game.series()
  return txt.t("page.home", "Paddock") .. (ser and ser.name ~= "" and (" — " .. ser.name) or "")
end

function home.register(L)
  L["MAIN MENU"] = home
end

return home
