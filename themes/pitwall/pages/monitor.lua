-- Pit Wall's monitor (design A): the session in its bar, the standings with the laps' colours, the live view with its
-- cameras, your car, the messages, and the session's buttons (CONDUIRE). Every button is the page's own widget
-- (ui.press), the live view the game's (gfx.view), the cameras the port's camera groups.
local M = {}
local st, generic, C, F
local scr
local buttons = {}
local rows_box = nil
local hover_i = nil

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

local function fit_size(font, size, text, w)
  local sz = size
  while sz > 11 and gfx.measure(font, sz, text) > w do sz = sz - 1 end
  return sz
end

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

-- The page's button that opens that page (its Do_Page), else nil.
local function by_target(page, target)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and c.targets then
      for _, t in ipairs(c.targets) do
        if t == target then return c end
      end
    end
  end
end

local function text_of(c)
  if not c then return "" end
  if c.text and c.text ~= "" then return c.text end
  return c.caption or ""
end

local function add_button(x, y, w, h, act, id)
  buttons[#buttons + 1] = { x = x, y = y, w = w, h = h, act = act }
  if id then ui.region(id, x, y, w, h) end
  return #buttons
end

-- A button of the page (its caption, translated by the game), pressed through ui.press.
local function page_button(c, x, y, w, h, primary, label)
  if not c then return x end
  label = label or lang.upper(text_of(c))
  local dis = c.state == "disabled"
  local i = add_button(x, y, w, h, function() if not dis then ui.press(c.id) end end, c.id)
  local hot = hover_i == i
  if primary then
    st.cut(x, y, w, h, hot and "#FF7E33" or C.accent, px(14), 0, px(14), 0)
  else
    gfx.rect(x, y, w, h, hot and C.hover or C.field)
    st.frame(x, y, w, h, C.line)
  end
  local fs = fit_size(primary and F.cond_b or F.semi, primary and px(26) or px(15), label, w - px(16))
  local _, lh = gfx.measure(F.semi, fs, "Ag")
  gfx.text(primary and F.cond_b or F.semi, fs, x, y + (h - lh) / 2, label, dis and C.dim or primary and C.accent_dark or C.text, "center", w)
  return x + w + px(10)
end

-- The bar of the session: its name, the circuit, the clock, the conditions, the monitor's pages.
local function top_bar(page, x, w)
  local h = px(64)
  gfx.rect(0, 0, scr.w, h, C.panel2)
  gfx.rect(0, h - 1, scr.w, 1, C.line)
  local tx = x + px(28)
  local sess = text_of(by_kind(page, "APP_TEXTVALUE_CURRENTSESSION"))
  local track = text_of(by_kind(page, "APP_TEXTVALUE_CURRENTTRACK"))
  local ss = fit_size(F.cond_b, px(22), lang.upper(sess), px(260))
  gfx.text(F.cond_b, ss, tx, px(8), lang.upper(sess), C.accent)
  gfx.text(F.medium, px(14), tx, px(36), gfx.fit(F.medium, px(14), lang.upper(track), px(300)), C.text2)
  local clock = text_of(by_kind(page, "APP_TEXTVALUE_CURRENTSESSIONTIME"))
  local cx = tx + px(320)
  gfx.text(F.mono_b, px(28), cx, px(14), clock, C.text)
  local wx = cx + gfx.measure(F.mono_b, px(28), clock) + px(28)
  local wt = game.weather()
  local parts = {}
  for _, k in ipairs({ "air", "track", "now" }) do
    if wt[k] and wt[k] ~= "" then parts[#parts + 1] = wt[k] end
  end
  local cond = table.concat(parts, "  ·  ")
  -- the monitor's pages: GARAGE, SETTINGS, RACE SETTINGS (the page's own buttons)
  -- the monitor's other pages: every button of the page the layout does not show elsewhere (garage, settings, race
  -- settings, the chat's pages)
  local tabs = {}
  local own = { APP_BUTTON_TOREALTIME = 1, APP_BUTTON_BACKTOMAIN = 1, APP_BUTTON_NEXTSESSION = 1, APP_BUTTON_FINISHSESSION = 1,
                APP_BUTTON_REPLAYCHANGEVEHICLE = 1 }
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not own[c.kind] and c.state == "shown" then
      if text_of(c) ~= "" then
        tabs[#tabs + 1] = c
      else
        -- a button of the page without a caption (the chat's corner): over the session's title
        ui.region(c.id, x + px(28), px(6), px(260), px(52))
      end
    end
  end
  local tw = 0
  local fs = px(15)
  for _, c in ipairs(tabs) do tw = tw + gfx.measure(F.cond, fs, lang.upper(text_of(c))) + px(30) end
  local right = x + w - px(24)
  local avail = right - tw - wx - px(20)
  if avail > px(80) then gfx.text(F.body, px(13), wx, px(24), gfx.fit(F.body, px(13), cond, avail), C.muted) end
  local bx = right - tw
  for _, c in ipairs(tabs) do
    local label = lang.upper(text_of(c))
    local bw = gfx.measure(F.cond, fs, label) + px(30)
    local i = add_button(bx, px(14), bw, px(36), function() ui.press(c.id) end, c.id)
    if hover_i == i then gfx.rect(bx, px(14), bw, px(36), C.hover) end
    gfx.text(F.cond, fs, bx, px(14) + (px(36) - fs * 1.2) / 2, label, C.text2, "center", bw)
    bx = bx + bw
  end
  return h
end

-- The standings: the columns this class has room for, the laps' colours (the session's best purple, a personal best
-- green, you orange).
local function standings(x, y, w, h)
  local rows = game.standings()
  local cls = scr.class
  local cols = {
    { key = "pos", label = "P", w = 46, mono = true },
    { key = "name", label = lang.tr("DRIVER"), w = 0 },
    { key = "class", label = lang.t("col.class", "Class"), w = 150, hide = cls == "compact" or cls == "stacked" },
    { key = "best", label = lang.t("col.best", "Best"), w = 110, mono = true },
    { key = "last", label = lang.t("col.last", "Last"), w = 110, mono = true, hide = cls == "compact" },
    { key = "s1", label = "S1", w = 80, mono = true, hide = not (cls == "wide" or cls == "ultrawide" or cls == "triple") },
    { key = "s2", label = "S2", w = 80, mono = true, hide = not (cls == "wide" or cls == "ultrawide" or cls == "triple") },
    { key = "s3", label = "S3", w = 80, mono = true, hide = not (cls == "wide" or cls == "ultrawide" or cls == "triple") },
    { key = "gap", label = lang.t("col.gap", "Gap"), w = 96, mono = true },
    { key = "laps", label = lang.tr("LAPS"), w = 60, mono = true },
  }
  local shown, fixed = {}, 0
  for _, c in ipairs(cols) do
    if not c.hide then
      shown[#shown + 1] = c
      fixed = fixed + px(c.w)
    end
  end
  local namew = math.max(px(120), w - fixed - px(16))
  gfx.rect(x, y, w, h, C.panel)
  local hs = px(12)
  local cx = x + px(12)
  for _, c in ipairs(shown) do
    local cw = c.w == 0 and namew or px(c.w)
    gfx.text(F.medium, hs, cx, y + px(12), gfx.fit(F.medium, hs, lang.upper(c.label), cw - px(6)), C.muted)
    c.x, c.cw = cx, cw
    cx = cx + cw
  end
  gfx.rect(x, y + px(36), w, 1, C.line)
  local best = nil
  for _, r in ipairs(rows) do
    if r.best and r.best > 0 and (not best or r.best < best) then best = r.best end
  end
  local rh = px(34)
  local fs = px(15)
  local n = math.max(1, math.floor((h - px(44) - px(40)) / rh))
  -- the rows shown: the grid's place in them (the wheel scrolls it), the watched car brought into view when it changes
  local keep = nil
  for i, r in ipairs(rows) do
    if r.watched then keep = i end
  end
  local first = M.grid and ui.first(M.grid.id, n, keep) or 1
  if first > math.max(1, #rows - n + 1) then first = math.max(1, #rows - n + 1) end
  rows_box = { x = x, y = y + px(40), w = w, rh = rh, n = math.min(n, #rows), first = first }
  -- the page's grid (its rows pressed: the camera on that car, the game's own press on the grid's row)
  if M.grid then ui.region(M.grid.id, x, y + px(40), w, rh * math.max(1, math.min(n, #rows))) end
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = y + px(40) + (i - first) * rh
    if r.player then
      gfx.rect(x, ry, w, rh, "#FF6A1322")
      gfx.rect(x, ry, px(3), rh, C.accent)
    elseif r.watched then
      gfx.rect(x, ry, w, rh, C.hover)
    elseif i % 2 == 0 then
      gfx.rect(x, ry, w, rh, "#FFFFFF06")
    end
    for _, c in ipairs(shown) do
      local v = r[c.key]
      local col = C.text2
      if c.key == "best" or c.key == "last" or c.key == "s1" or c.key == "s2" or c.key == "s3" then
        if c.key == "best" and best and v == best then col = C.best
        elseif c.key == "last" and v and v > 0 and v == r.best then col = C.pb end
        v = (c.key == "best" or c.key == "last") and game.laptime(v or 0) or (v and v > 0 and string.format("%.3f", v) or "")
        if v == "" then v = "—" end
      elseif c.key == "gap" then
        if i == 1 then v = "—"
        elseif r.laps_down and r.laps_down > 0 then v = string.format(lang.t("gap.laps", "+%d L"), r.laps_down)
        else v = (v and v > 0) and string.format("+%.3f", v) or "—" end
      elseif c.key == "name" then
        col = r.player and C.accent or C.text
        v = r.name
        if r.in_pits then v = v .. "  ·  " .. lang.upper(lang.t("tag.pit", "Pit")) end
      else
        v = tostring(v or "")
      end
      gfx.text(c.mono and F.mono or F.medium, fs, c.x, ry + (rh - fs * 1.3) / 2, gfx.fit(c.mono and F.mono or F.medium, fs, v, c.cw - px(8)), col)
    end
  end
  -- the legend
  local ly = y + h - px(30)
  local lx = x + px(12)
  for _, l in ipairs({ { C.best, lang.t("legend.best", "Session's best lap") }, { C.pb, lang.t("legend.pb", "Personal best") },
                       { C.accent, lang.t("legend.you", "You") } }) do
    gfx.rect(lx, ly + px(5), px(10), px(10), l[1])
    lx = lx + px(16) + gfx.text(F.body, px(12), lx + px(16), ly, l[2], C.muted) + px(16)
  end
end

-- The live view, its status, the cameras.
local function live(page, x, y, w, h)
  gfx.rect(x, y, w, h, "#000000")
  gfx.view(x, y, w, h)
  st.frame(x, y, w, h, C.line)
  -- "Viewing:" (the next car under the camera), its press the game's
  local view_c = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  if view_c then
    local label = text_of(view_c) .. "  " .. text_of(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER"))
    local vw = math.min(w - px(20), gfx.measure(F.semi, px(13), label) + px(24))
    local j = add_button(x + w - vw - px(10), y + h - px(36), vw, px(26), function() ui.press(view_c.id) end, view_c.id)
    gfx.rect(x + w - vw - px(10), y + h - px(36), vw, px(26), hover_i == j and "#24282DE0" or "#000000A0")
    gfx.text(F.semi, px(13), x + w - vw - px(10), y + h - px(32), gfx.fit(F.semi, px(13), label, vw - px(8)), C.text, "center", vw)
  end
  local status = text_of(by_kind(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS"))
  if status ~= "" then
    local sw = gfx.measure(F.semi, px(13), status) + px(30)
    gfx.rect(x + px(10), y + px(10), sw, px(26), "#000000A0")
    gfx.rect(x + px(18), y + px(19), px(8), px(8), C.bad)
    gfx.text(F.semi, px(13), x + px(32), y + px(14), status, C.text)
  end
  local cams = game.cameras()
  local n = #cams
  local cy = y + h + px(8)
  local cw = (w - px(8) * (n - 1)) / n
  for i, cam in ipairs(cams) do
    local cx = x + (i - 1) * (cw + px(8))
    local on = cams.current == i
    local j = add_button(cx, cy, cw, px(36), function() if cam.ok then game.camera(i) end end)
    gfx.rect(cx, cy, cw, px(36), on and C.accent or (hover_i == j and C.hover or C.field))
    gfx.text(F.semi, fit_size(F.semi, px(14), cam.name, cw - px(8)), cx, cy + px(9), cam.name, on and C.accent_dark or cam.ok and C.text or C.dim, "center", cw)
  end
  return cy + px(36)
end

-- Your car: your place, the sector, the fuel; then the messages.
local function your_car(page, x, y, w, h)
  local hud = game.hud()
  local rows = game.standings()
  local pos = nil
  for _, r in ipairs(rows) do
    if r.player then pos = r.pos end
  end
  gfx.rect(x, y, w, h, C.card)
  st.frame(x, y, w, h, C.line)
  local ty = y + px(14)
  local line1 = lang.t("legend.you", "You") .. (pos and ("  ·  P" .. pos) or "") .. (hud and ("  ·  S" .. hud.sector) or "")
  gfx.text(F.semi, px(16), x + px(16), ty, line1, C.accent)
  ty = ty + px(28)
  if hud then
    local fuel = string.format("%s %d %%", lang.t("hud.fuel", "Fuel"), math.floor((hud.fuel or 0) * 100 + 0.5))
    gfx.text(F.body, px(14), x + px(16), ty, fuel, C.text2)
    ty = ty + px(22)
    if hud.last_lap and hud.last_lap > 0 then
      gfx.text(F.mono, px(14), x + px(16), ty, lang.t("col.last", "Last") .. "  " .. game.laptime(hud.last_lap), C.text2)
      ty = ty + px(22)
    end
  end
  -- the messages: the message line, then the chat's last lines
  gfx.text(F.medium, px(12), x + px(16), ty + px(6), lang.upper(lang.t("messages", "Messages")), C.muted)
  ty = ty + px(26)
  local msgs = {}
  local m = ui.message()
  if m ~= "" then msgs[#msgs + 1] = m end
  local chat = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
  if chat then
    -- five of its lines: the newest, unless the wheel scrolled back (ui.first follows the last line when one comes)
    local rows2 = ui.rows(chat.id)
    local f = ui.first(chat.id, 5, #rows2)
    for i = f, math.min(#rows2, f + 4) do msgs[#msgs + 1] = rows2[i].text end
  end
  local box_y = ty
  for _, t in ipairs(msgs) do
    if ty + px(20) > y + h - px(56) then break end
    gfx.text(F.body, px(13), x + px(16), ty, gfx.fit(F.body, px(13), t, w - px(32)), C.text2)
    ty = ty + px(20)
  end
  if chat then ui.region(chat.id, x + px(16), box_y, w - px(32), math.max(px(20), y + h - px(56) - box_y)) end
  -- the chat's box and its autoscroll (the page's own widgets)
  local input = by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  local auto = by_kind(page, "APP_TOGGLEAUTOSCROLLCHATBOX")
  local fy = y + h - px(46)
  local aw = auto and (gfx.measure(F.semi, px(12), text_of(auto)) + px(20)) or 0
  if input then
    local fw = w - px(32) - (auto and aw + px(8) or 0)
    local j = add_button(x + px(16), fy, fw, px(32), function() ui.press(input.id) end, input.id)
    gfx.rect(x + px(16), fy, fw, px(32), C.bg)
    st.frame(x + px(16), fy, fw, px(32), (input.typing or hover_i == j) and C.accent or C.line2)
    local v = (input.value or "") .. ((input.typing and math.floor(sys.time() * 2) % 2 == 0) and "_" or "")
    gfx.text(F.medium, px(13), x + px(24), fy + px(8), gfx.fit(F.medium, px(13), v, fw - px(16)), C.text)
  end
  if auto then
    local ax = x + w - px(16) - aw
    local j = add_button(ax, fy, aw, px(32), function() ui.press(auto.id) end, auto.id)
    gfx.rect(ax, fy, aw, px(32), auto.on and C.accent or (hover_i == j and C.hover or C.field))
    gfx.text(F.semi, px(12), ax, fy + px(9), text_of(auto), auto.on and C.accent_dark or C.text, "center", aw)
  end
end

-- The session's buttons: leave the track, next session, finish, CONDUIRE.
local function bottom_bar(page, x, w)
  local h = px(64)
  local y = scr.h - h
  gfx.rect(0, y, scr.w, h, C.panel2)
  gfx.rect(0, y, scr.w, 1, C.line)
  local bh = px(40)
  local by = y + (h - bh) / 2
  local bx = x + px(24)
  for _, kind in ipairs({ "APP_BUTTON_BACKTOMAIN", "APP_BUTTON_NEXTSESSION", "APP_BUTTON_FINISHSESSION" }) do
    local c = by_kind(page, kind)
    if c then
      local label = lang.upper(text_of(c))
      local bw = math.min(px(240), gfx.measure(F.semi, px(15), label) + px(40))
      bx = page_button(c, bx, by, bw, bh, false, label)
    end
  end
  local drive = by_kind(page, "APP_BUTTON_TOREALTIME")
  if drive then
    local label = lang.upper(lang.t("drive", "Drive"))
    local bw = math.max(px(220), gfx.measure(F.cond_b, px(26), label) + px(50))
    page_button(drive, x + w - px(24) - bw, y + (h - px(48)) / 2, bw, px(48), true, label)
  end
  return h
end

function M.draw(page, body, under)
  buttons = {}
  M.grid = by_kind(page, "APP_UNIQUE_SELBOX_RACEGRID")
  local safe = scr.safe
  local x0, w0 = safe.x, safe.w
  -- the monitor has its own bars: the session's at the top, its buttons at the bottom
  gfx.rect(0, 0, scr.w, scr.h, C.bg)
  local top = top_bar(page, x0, w0)
  local bottom = bottom_bar(page, x0, w0)
  local y0, h0 = top, scr.h - top - bottom
  local pad = px(16)
  if scr.class == "stacked" then
    -- portrait: the live view on top, the standings, the buttons at the bottom
    local lh = math.floor(w0 * 9 / 16)
    local ly = live(page, x0 + pad, y0 + pad, w0 - 2 * pad, lh - px(60))
    standings(x0 + pad, ly + pad, w0 - 2 * pad, y0 + h0 - ly - 2 * pad)
  else
    local rw = scr.class == "compact" and math.floor(w0 * 0.38) or px(520)
    local sx, sw = x0 + pad, w0 - rw - 3 * pad
    standings(sx, y0 + pad, sw, h0 - 2 * pad)
    local rx = x0 + w0 - rw - pad
    local vh = math.floor(rw * 9 / 16)
    local ly = live(page, rx, y0 + pad, rw, vh)
    your_car(page, rx, ly + pad, rw, y0 + h0 - ly - 2 * pad)
  end
end

function M.input(ev, page)
  if ev.type == "move" then
    hover_i = nil
    for i = #buttons, 1, -1 do
      local b = buttons[i]
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then hover_i = i break end
    end
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    for i = #buttons, 1, -1 do
      local b = buttons[i]
      if ev.x >= b.x and ev.y >= b.y and ev.x < b.x + b.w and ev.y < b.y + b.h then
        b.act()
        return true
      end
    end
    local r = rows_box
    if r and ev.x >= r.x and ev.x < r.x + r.w and ev.y >= r.y and ev.y < r.y + r.n * r.rh then
      game.watch(math.floor((ev.y - r.y) / r.rh) + (r.first or 1))
      return true
    end
  end
  if ev.type == "pad" and ev.button == "triangle" then
    local cams = game.cameras()
    local n = (cams.current or 0) % #cams + 1
    game.camera(n)
    return true
  end
  return false
end

return M
