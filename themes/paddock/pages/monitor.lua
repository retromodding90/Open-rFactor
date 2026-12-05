-- Paddock's monitor (design B's monitor) and its variants: the session's order as the broadcast's table (each car's
-- sectors in the session's colours, best, gap, laps), the live picture with its cameras and the driver's caption, your
-- car's numbers, the session's buttons, the chat, Leave track and Drive. Three views of the order (the theme's own): the
-- table, the starting grid and the "TV" view (the live picture large, the timing tower and the caption over it). The
-- conditions page (MONITOR MAXIMIZED) shows the weather and the track; POST RACE MONITOR the podium and the results.
local M = {}
M.keeps_leave = true -- Leave track and Drive are drawn at the bottom of the right column, not in the session's bar

local st, C, F, W, B, chrome, studio
local scr
local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end
local function T(key, default) return lang.t(key, default) end

local mode = "table" -- "table", "grid" or "tv": the player's choice, kept from a run to the next (sys.save)
local mode_read = false

function M.init(style, widgets, broadcast, chrome_, studio_)
  st, W, B, chrome, studio = style, widgets, broadcast, chrome_, studio_
  C, F = style.color, style.font
end

-- The order's view (the theme's switch): "table", "grid" or "tv", kept in the theme's store when the program has one.
function M.set_mode(m)
  mode = m
  if sys.save then sys.save("monitor_view", m) end
end

local function read_mode()
  if mode_read then return end
  mode_read = true
  if sys.load then
    local v = sys.load("monitor_view")
    if v == "table" or v == "grid" or v == "tv" then mode = v end
  end
end

function M.resize(screen)
  scr = screen
end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

-- The page's widgets by kind (the first of each), and the list of them all.
local function index(page, consumed)
  local k = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] then
      k[c.kind] = k[c.kind] or c
    end
  end
  return k
end

local function take(consumed, c)
  if c then consumed[c.id] = true end
  return c
end

-- ---- the order's data: the session's standings, else the game's grid rows ----

local function standings(grid)
  local sess = game.session() or {}
  if sess.active then
    local s = game.standings() or {}
    if #s > 0 then
      B.track_sectors(s, (sess.key or "") .. "@" .. ((game.track() or {}).name or ""))
      return s
    end
  end
  -- no session: what the grid's list writes
  local out = {}
  if grid then
    for i, r in ipairs(ui.rows(grid.id)) do
      local cols = r.cols or {}
      out[#out + 1] = { pos = tonumber(cols[1]) or i, name = cols[2] or r.text or "", team = cols[3] or "", laps = tonumber(cols[6]) or 0,
                        best = 0, gap = 0, laps_down = 0, player = false, watched = r.selected }
    end
  end
  return out
end

-- ---- the table ----

local function columns(w)
  local cls = scr.class
  local cols = {
    { key = "pos", label = T("pos", "Pos"), w = sz(52) },
    { key = "name", label = T("driver_col", "Driver"), flex = true },
    { key = "team", label = T("team", "Team"), w = sz(170) },
    { key = "sectors", label = T("sectors", "Sectors"), w = sz(150) },
    { key = "last", label = T("last", "Last"), w = sz(110) },
    { key = "best", label = T("best", "Best"), w = sz(110) },
    { key = "gap", label = T("gap", "Gap"), w = sz(96) },
    { key = "laps", label = T("laps", "Laps"), w = sz(60) },
  }
  local drop = {}
  if cls ~= "wide" and cls ~= "ultrawide" and cls ~= "triple" then drop.last = true end
  if cls == "compact" then drop.team = true end
  if cls == "stacked" then drop.team, drop.sectors, drop.last = true, true, true end
  local out, fixed = {}, 0
  for _, c in ipairs(cols) do
    if not drop[c.key] then
      out[#out + 1] = c
      fixed = fixed + (c.w or 0) + sz(12)
    end
  end
  -- too narrow: drop the team, then the sectors
  for _, key in ipairs({ "team", "last", "sectors" }) do
    if w - fixed < sz(150) then
      for i, c in ipairs(out) do
        if c.key == key then
          fixed = fixed - c.w - sz(12)
          table.remove(out, i)
          break
        end
      end
    end
  end
  local x = 0
  for _, c in ipairs(out) do
    c.x = x
    if c.flex then c.w = math.max(sz(80), w - fixed) end
    x = x + c.w + sz(12)
  end
  return out
end

local function draw_table(rows, grid, x, y, w, h)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local pad = sz(20)
  local iw = w - 2 * pad
  local cols = columns(iw)
  local hs = px(13)
  local hh = st.lh(F.semi, hs) + sz(26)
  for _, c in ipairs(cols) do
    st.text_in(F.semi, hs, x + pad + c.x, y, c.w, hh, c.label, C.muted, (c.key == "best" or c.key == "gap" or c.key == "laps" or c.key == "last") and "right" or "left")
  end
  gfx.rect(x + 1, y + hh, w - 2, 1, C.line_soft)
  -- the legend at the bottom
  local ls = px(13)
  local lgh = st.lh(F.body, ls) + sz(22)
  local legend = { { C.best, T("legend_best", "Session best") }, { C.pb, T("legend_pb", "Personal best") }, { C.slow, T("legend_slow", "Slower") } }
  local lx = x + pad
  local ly = y + h - lgh
  gfx.rect(x + 1, ly, w - 2, 1, C.line_soft)
  for _, l in ipairs(legend) do
    local tw = gfx.measure(F.body, ls, l[2])
    if lx + sz(28) + tw > x + w - pad then break end
    st.round(lx, ly + lgh / 2 - sz(4), sz(22), sz(8), sz(4), l[1])
    st.text_in(F.body, ls, lx + sz(28), ly, tw + 2, lgh, l[2], C.muted)
    lx = lx + sz(28) + tw + sz(20)
  end
  -- the rows
  local top = y + hh + 1
  local avail = ly - top
  local rh = math.max(px(11) + sz(14), math.min(sz(44), avail / math.max(1, #rows)))
  local n = math.max(1, math.floor(avail / rh))
  -- the rows shown: the grid's place in them (the wheel scrolls it), the watched car brought into sight when it changes
  local keep = nil
  for i, r in ipairs(rows) do
    if r.watched then keep = i end
  end
  local first = 1
  if grid then
    first = math.max(1, math.min(ui.first(grid.id, n, keep), #rows - n + 1))
  elseif keep and keep > n then
    first = keep - n + 1
  end
  local fs = math.max(px(11), math.min(px(15), math.floor(rh * 0.42)))
  if grid then W.region(grid, x, top, w, avail, { quiet = true }) end
  gfx.clip(x + 1, top, w - 2, avail)
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = top + (i - first) * rh
    if r.player then
      gfx.rect(x + 1, ry, w - 2, rh, C.accent_soft)
      gfx.rect(x + 1, ry, sz(4), rh, C.accent)
    elseif W.is_hover("row" .. i) then
      gfx.rect(x + 1, ry, w - 2, rh, C.soft2)
    end
    gfx.rect(x + pad, ry + rh - 1, iw, 1, C.row)
    for _, c in ipairs(cols) do
      local cx = x + pad + c.x
      if c.key == "pos" then
        st.text_in(F.bold, fs, cx, ry, c.w, rh, tostring(r.pos), C.ink)
      elseif c.key == "name" then
        local name = r.name or ""
        if r.watched then
          -- the camera's car: a small camera mark
          st.round(cx, ry + rh / 2 - sz(5), sz(14), sz(10), sz(2), C.accent)
          gfx.poly({ cx + sz(14), ry + rh / 2, cx + sz(20), ry + rh / 2 - sz(4), cx + sz(20), ry + rh / 2 + sz(4) }, C.accent)
          cx = cx + sz(26)
        end
        st.text_in(F.semi, fs, cx, ry, c.w - (r.watched and sz(26) or 0), rh, name, C.ink)
        if r.in_pits then
          local tag = lang.upper(T("pit", "Pit"))
          local tw = gfx.measure(F.bold, px(11), tag) + sz(10)
          local nx = cx + math.min(c.w - tw - sz(26), gfx.measure(F.semi, fs, name) + sz(8))
          st.round(nx, ry + rh / 2 - sz(9), tw, sz(18), sz(4), C.warn)
          st.text_in(F.bold, px(11), nx, ry + rh / 2 - sz(9), tw, sz(18), tag, C.on_dark, "center")
        end
      elseif c.key == "team" then
        st.text_in(F.body, fs, cx, ry, c.w, rh, r.team or "", C.muted)
      elseif c.key == "sectors" then
        local bw = (c.w - sz(8)) / 3
        for k = 1, 3 do
          st.round(cx + (k - 1) * (bw + sz(4)), ry + rh / 2 - sz(4), bw, sz(8), sz(4), B.sector_color(r, k))
        end
      elseif c.key == "best" then
        st.tabular(F.bold, fs, cx + c.w, ry + (rh - st.lh(F.bold, fs)) / 2, (r.best or 0) > 0 and game.laptime(r.best) or "–", C.ink, "right")
      elseif c.key == "last" then
        st.tabular(F.medium, fs, cx + c.w, ry + (rh - st.lh(F.medium, fs)) / 2, (r.last or 0) > 0 and game.laptime(r.last) or "–", C.muted, "right")
      elseif c.key == "gap" then
        local g = i == 1 and "—" or B.gap_text(r)
        if r.status == 2 then g = lang.upper(T("dnf", "Out")) elseif r.status == 3 then g = lang.upper(T("dq", "DQ")) end
        st.tabular(F.medium, fs, cx + c.w, ry + (rh - st.lh(F.medium, fs)) / 2, g, C.muted, "right")
      elseif c.key == "laps" then
        st.tabular(F.medium, fs, cx + c.w, ry + (rh - st.lh(F.medium, fs)) / 2, tostring(r.laps or 0), C.muted, "right")
      end
    end
    if grid then
      local row = i
      W.hot("row" .. i, x, ry, w, rh, function() ui.select(grid.id, row) end)
    end
  end
  gfx.unclip()
  if #rows == 0 then
    st.text_in(F.medium, px(15), x, top, w, avail, T("no_cars", "The order shows here once the session runs."), C.faint, "center")
  end
end

-- ---- the mode switch (the theme's: the table, the starting grid, the TV view) ----

local function mode_switch(x, y, h)
  local items = { { "table", T("view_table", "Standings") }, { "grid", T("view_grid", "Starting grid") }, { "tv", T("view_tv", "TV") } }
  local fs = px(14)
  local total = sz(4)
  for _, it in ipairs(items) do
    it.w = gfx.measure(F.semi, fs, it[2]) + sz(28)
    total = total + it.w + sz(4)
  end
  st.round(x, y, total, h, sz(10), C.soft)
  local tx = x + sz(4)
  for _, it in ipairs(items) do
    local key = "mode." .. it[1]
    local sel = mode == it[1]
    if sel then st.card(tx, y + sz(4), it.w, h - sz(8), sz(8), C.surface, C.line)
    elseif W.is_hover(key) then st.round(tx, y + sz(4), it.w, h - sz(8), sz(8), "#E2E8F0") end
    st.text_in(sel and F.semi or F.medium, fs, tx, y + sz(4), it.w, h - sz(8), it[2], sel and C.ink or C.muted, "center")
    W.hot(key, tx, y + sz(4), it.w, h - sz(8), function() M.set_mode(it[1]) end)
    if W.is_focus(key) then W.focus_ring(tx, y + sz(4), it.w, h - sz(8), sz(8)) end
    tx = tx + it.w + sz(4)
  end
  return total
end

-- ---- the live picture ----

local function live_view(k, consumed, x, y, w, h, rows, big)
  local view = take(consumed, k.APP_PICTURE_REPLAYDISPLAY or k.APP_PICTURE_RF_REPLAYDISPLAY_LOWQUALITY)
  st.round(x, y, w, h, sz(10), C.dark)
  if view then gfx.view(x, y, w, h) end
  local status = take(consumed, k.APP_TEXTVALUE_INSTANTREPLAYSTATUS)
  if status then B.set_live_word(trim(W.label(status))) end
  -- the LIVE bug in the picture's corner
  local sess = game.session() or {}
  local ls = px(12)
  local word = lang.upper(B.live_text(sess))
  local lw = gfx.measure(F.bold, ls, word) + sz(30)
  local lh = sz(26)
  st.round(x + w - lw - sz(10), y + sz(10), lw, lh, sz(5), gfx.alpha(C.dark, 0.85))
  B.live_dot(x + w - lw - sz(10) + sz(13), y + sz(10) + lh / 2, sz(4))
  st.text_in(F.bold, ls, x + w - lw - sz(10) + sz(22), y + sz(10), lw - sz(26), lh, word, C.on_dark)
  if big then
    B.tower(x + sz(14), y + sz(14), h - sz(28) - sz(90), rows, 20)
    -- the track's map in the picture's lower right corner, the cars on it
    local mw = math.min(w * 0.26, sz(260))
    local mh = mw * 0.75
    if mw > sz(80) then
      st.round(x + w - mw - sz(14), y + h - mh - sz(14), mw, mh, sz(8), gfx.alpha(C.dark, 0.72))
      B.track_map(x + w - mw - sz(4), y + h - mh - sz(4), mw - sz(20), mh - sz(20), true)
    end
  end
  B.driver_caption(x, y, w, h, rows)
  return view
end

local function cameras_row(x, y, w, h)
  local cams = game.cameras() or {}
  local n = #cams
  if n == 0 then return end
  local gap = sz(6)
  local bw = (w - gap * (n - 1)) / n
  local fs = px(14)
  for i, cam in ipairs(cams) do
    local key = "cam" .. i
    local bx = x + (i - 1) * (bw + gap)
    local sel = cams.current == i
    local hot = W.is_hover(key) or W.is_focus(key)
    if sel then
      st.card(bx, y, bw, h, sz(8), C.surface, C.accent, sz(2))
    else
      st.card(bx, y, bw, h, sz(8), hot and "#E8EDF3" or C.soft, C.line)
    end
    st.text_in(F.semi, st.fit_size(F.semi, fs, cam.name or "", bw - sz(8)), bx + sz(4), y, bw - sz(8), h, cam.name or "", cam.ok and C.ink or C.dim, "center")
    if cam.ok then
      local idx = i
      W.hot(key, bx, y, bw, h, function() game.camera(idx) end)
      if W.is_focus(key) then W.focus_ring(bx, y, bw, h, sz(8)) end
    end
  end
end

-- ---- your car ----

local function car_numbers(x, y, w, h)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local pad = sz(18)
  gfx.text(F.bold, px(15), x + pad, y + sz(14), T("your_car", "Your car"), C.ink)
  local hud = game.hud()
  local items = {}
  if hud then
    items[#items + 1] = { T("fuel", "Fuel"), (hud.fuel_l and hud.fuel_l > 0) and string.format("%.1f L", hud.fuel_l)
      or string.format("%d %%", math.floor((hud.fuel or 0) * 100 + 0.5)) }
    items[#items + 1] = { T("last", "Last"), (hud.last_lap or 0) > 0 and game.laptime(hud.last_lap) or "–" }
    local laps = tostring(hud.laps or 0)
    if (hud.laps_total or 0) > 0 then laps = laps .. " / " .. hud.laps_total end
    items[#items + 1] = { T("laps", "Laps"), laps }
  else
    items = { { T("fuel", "Fuel"), "–" }, { T("last", "Last"), "–" }, { T("laps", "Laps"), "–" } }
  end
  local top = y + sz(14) + st.lh(F.bold, px(15)) + sz(10)
  local gap = sz(10)
  local bw = (w - 2 * pad - gap * 2) / 3
  local bh = y + h - pad - top
  if bh < sz(30) then return end
  for i, it in ipairs(items) do
    local bx = x + pad + (i - 1) * (bw + gap)
    st.round(bx, top, bw, bh, sz(8), C.soft2)
    local l1 = st.lh(F.body, px(12))
    local ty = top + (bh - l1 - st.lh(F.bold, px(15))) / 2
    gfx.text(F.body, px(12), bx + sz(10), ty, gfx.fit(F.body, px(12), it[1], bw - sz(20)), C.muted)
    st.tabular(F.bold, px(15), bx + sz(10), ty + l1, it[2], C.ink)
  end
end

-- ---- the chat (the multiplayer's; in a single-player session it stays empty) ----

local function chat_strip(k, consumed, x, y, w, h, title, page)
  local list = take(consumed, k.APP_SELBOX_MULTIPLAYERCHAT)
  local box = take(consumed, k.TEXTINPUT_MULTI_CHATINPUT)
  local auto = take(consumed, k.APP_TOGGLEAUTOSCROLLCHATBOX)
  if not (list or box or auto) then return 0 end
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local pad = sz(14)
  local hs = px(12)
  local th = st.lh(F.bold, hs) + sz(12)
  -- the chat's own tab (a button over its list that opens the chat's page)
  local tab
  if list and page then
    for _, c in ipairs(page.controls) do
      if not consumed[c.id] and c.type == "button" and trim(W.label(c)) ~= "" and c.y < list.y and c.y > list.y - 40 and math.abs(c.x - list.x) < 40 then
        tab = c
        consumed[c.id] = true
      end
    end
  end
  if tab then
    local tl = trim(W.label(tab))
    local tw = gfx.measure(F.semi, px(13), tl) + sz(24)
    W.button(tab, x + pad - sz(6), y + sz(6), tw, th - sz(4), { pill = true, selected = true, label = tl, size = px(13) })
  else
    st.text_in(F.bold, hs, x + pad, y + sz(4), w * 0.5, th, lang.upper(title or T("chat", "Chat")), C.muted)
  end
  if auto then
    local aw = math.max(sz(110), gfx.measure(F.semi, px(13), trim(W.label(auto))) + sz(24))
    W.button(auto, x + w - pad - aw, y + sz(6), aw, th - sz(4), { size = px(13), label = trim(W.label(auto)) })
  end
  local by = y + h - pad - sz(36)
  if box then W.textbox(box, x + pad, by, w - 2 * pad, sz(36), { size = px(14), placeholder = T("chat_hint", "Type a message") }) end
  if list then
    local ly = y + th + sz(8)
    local lh = by - sz(8) - ly
    if lh >= sz(24) then W.list(list, x + pad, ly, w - 2 * pad, lh, { size = px(13), row = st.lh(F.medium, px(13)) + sz(6) }) end
  end
  return h
end

-- ---- what is left of a page: its other buttons and controls, in a row (nothing of a page is ever lost) ----

local function leftovers(page, consumed, x, y, w, h)
  local items = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and W.interactive(c) and c.type ~= "list" then items[#items + 1] = c end
  end
  if #items == 0 then return 0 end
  local fs = px(14)
  local bx = x
  for _, c in ipairs(items) do
    local label = trim(W.label(c))
    if label == "" then label = trim(c.tooltip or "") end
    if label == "" and c.w * c.h < 400 then
      -- a tiny invisible button of the page: its region only
      W.region(c, x, y, sz(4), sz(4), { quiet = true })
    else
      local bw = math.min(w - (bx - x), gfx.measure(F.semi, fs, label) + sz(30))
      if c.type == "spinner" then bw = math.min(w - (bx - x), sz(220)) end
      W.control(c, bx, y, bw, h, { size = fs, label = label })
      bx = bx + bw + sz(8)
    end
    consumed[c.id] = true
  end
  return h
end
M.leftovers = leftovers

-- ---- the pages ----

local function bottom_buttons(k, consumed, x, y, w, h)
  local leave = take(consumed, k.APP_BUTTON_BACKTOMAIN)
  local drive = take(consumed, k.APP_BUTTON_TOREALTIME)
  local accept = take(consumed, k.APP_BUTTON_POSTRACENAVIGATION)
  local go = drive or accept
  local gap = sz(10)
  if leave and go then
    local lw = (w - gap) * 0.42
    W.button(leave, x, y, lw, h, { size = px(16), label = trim(W.label(leave)), ghost = true })
    W.button(go, x + lw + gap, y, w - lw - gap, h, { primary = true, size = px(18), label = trim(W.label(go)) })
  elseif leave then
    W.button(leave, x, y, w, h, { size = px(16), label = trim(W.label(leave)), ghost = true })
  elseif go then
    W.button(go, x, y, w, h, { primary = true, size = px(18), label = trim(W.label(go)) })
  end
end

-- The buttons a monitor's page has besides those its layout places (Restart race, Restart weekend...): with the
-- session's buttons.
local KNOWN = { APP_BUTTON_BACKTOMAIN = true, APP_BUTTON_TOREALTIME = true, APP_BUTTON_POSTRACENAVIGATION = true,
                APP_TOGGLEAUTOSCROLLCHATBOX = true }
local extras = {}

local function find_extras(page, consumed)
  extras = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and (c.type == "button" or c.type == "toggle") and trim(W.label(c)) ~= "" and not KNOWN[c.kind]
      and c.y > 60 and not (c.targets[1] and c.y > 300 and c.y < 360 and c.x < 200) then
      extras[#extras + 1] = c
    end
  end
end

-- How many buttons the session's row holds (the height it needs: one row up to three, else two).
local function session_count(k, consumed)
  local n = 0
  for _, kind in ipairs({ "APP_BUTTON_FINISHSESSION", "APP_BUTTON_NEXTSESSION", "APP_BUTTON_MULTIPLAYER_ADDAI", "APP_BUTTON_REPLAYCHANGEVEHICLE" }) do
    if k[kind] and not consumed[k[kind].id] then n = n + 1 end
  end
  for _, c in ipairs(extras) do if not consumed[c.id] then n = n + 1 end end
  return n
end

local function session_h(k, consumed)
  local n = session_count(k, consumed)
  if n == 0 then return 0 end
  return n > 3 and (sz(40) * 2 + sz(8)) or sz(44)
end

local function session_buttons(k, consumed, x, y, w, h)
  local list = {}
  for _, kind in ipairs({ "APP_BUTTON_FINISHSESSION", "APP_BUTTON_NEXTSESSION", "APP_BUTTON_MULTIPLAYER_ADDAI", "APP_BUTTON_REPLAYCHANGEVEHICLE" }) do
    if k[kind] then list[#list + 1] = take(consumed, k[kind]) end
  end
  for _, c in ipairs(extras) do
    if not consumed[c.id] then list[#list + 1] = take(consumed, c) end
  end
  if #list == 0 then return 0 end
  local gap = sz(8)
  local bw = (w - gap * (#list - 1)) / #list
  if #list > 3 then
    -- two rows of buttons, the second over the first
    local half = math.ceil(#list / 2)
    local first, second = {}, {}
    for i, c in ipairs(list) do if i <= half then first[#first + 1] = c else second[#second + 1] = c end end
    local bh = (h - gap) / 2
    for row, lst in ipairs({ first, second }) do
      local each = (w - gap * (#lst - 1)) / #lst
      for i, c in ipairs(lst) do
        W.button(c, x + (i - 1) * (each + gap), y + (row - 1) * (bh + gap), each, bh, { size = px(13), label = trim(W.label(c)) })
      end
    end
    return h
  end
  for i, c in ipairs(list) do
    local label = trim(W.label(c))
    if c.kind == "APP_BUTTON_REPLAYCHANGEVEHICLE" then
      local who = k.APP_TEXTVALUE_REPLAYCURRENTDRIVER
      if who then
        consumed[who.id] = true
        label = label .. " " .. trim(W.label(who))
      end
    end
    W.button(c, x + (i - 1) * (bw + gap), y, bw, h, { size = px(14), label = label })
  end
  return h
end

-- The texts of the page the frame already shows (the session, its clock, the grid's headings): taken.
local function take_texts(page, consumed)
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type == "text" then consumed[c.id] = true end
    if not consumed[c.id] and c.type == "picture" and not c.images then consumed[c.id] = true end
  end
end

-- The view's press (a button of the game over its live picture): its region is the picture.
local function view_presses(page, consumed, view, rect)
  if not view or not rect then return end
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type == "button" and trim(W.label(c)) == "" and c.w * c.h > 3000
      and math.abs(c.x - view.x) < 20 and math.abs(c.y - view.y) < 40 then
      W.region(c, rect[1], rect[2], rect[3], rect[4], { quiet = true })
      consumed[c.id] = true
    end
  end
end

-- MONITORPAGE and its chat variant.
local function draw_monitor(page, body, consumed, k)
  local cls = scr.class
  local pad = sz(cls == "stacked" and 16 or (cls == "compact" and 24 or 40))
  local x, y, w, h = body.x + pad, body.y + sz(20), body.w - 2 * pad, body.h - sz(36)
  local grid = take(consumed, k.APP_UNIQUE_SELBOX_RACEGRID)
  local rows = standings(grid)
  local gap = sz(24)
  local view_c = k.APP_PICTURE_REPLAYDISPLAY
  local view_rect
  if cls == "stacked" then
    -- the live picture on top, the order, the buttons at the bottom
    local vh = math.floor(w * 9 / 16)
    view_rect = { x, y, w, vh }
    live_view(k, consumed, x, y, w, vh, rows, false)
    local cy = y + vh + sz(10)
    cameras_row(x, cy, w, sz(40))
    cy = cy + sz(52)
    local bh = sz(56)
    local sbh = session_h(k, consumed)
    local sb = session_buttons(k, consumed, x, y + h - bh - sz(10) - sbh, w, sbh)
    bottom_buttons(k, consumed, x, y + h - bh, w, bh)
    local th = y + h - bh - sz(10) - (sb > 0 and (sbh + sz(10)) or 0) - cy - sz(140)
    mode_switch(x, cy, sz(40))
    cy = cy + sz(50)
    draw_table(rows, grid, x, cy, w, th - sz(50))
    chat_strip(k, consumed, x, cy + th - sz(50) + sz(10), w, sz(130), nil, page)
  else
    local rw = cls == "compact" and sz(380) or sz(440)
    local lw = w - rw - gap
    -- the left: the mode's switch, the order (table, grid or TV), the chat
    local sh = sz(44)
    mode_switch(x, y, sh)
    local chat_h = sz(132)
    local main_y = y + sh + sz(12)
    local main_h = h - sh - sz(12) - chat_h - sz(16)
    if mode == "table" then
      draw_table(rows, grid, x, main_y, lw, main_h)
    elseif mode == "grid" then
      st.card(x, main_y, lw, main_h, sz(12), C.surface, C.line)
      st.text_in(F.bold, px(12), x + sz(20), main_y + sz(8), lw, sz(28), lang.upper(T("view_grid", "Starting grid")), C.muted)
      if grid then W.region(grid, x, main_y, lw, main_h, { quiet = true }) end
      B.grid(x + sz(10), main_y + sz(44), lw - sz(20), main_h - sz(54), rows, function(i, gx, gy, gw, gh)
        if grid then W.hot("row" .. i, gx, gy, gw, gh, function() ui.select(grid.id, i) end) end
      end)
    else
      if grid then W.region(grid, x, main_y, lw, main_h, { quiet = true }) end
      local vw, vh = lw, main_h
      if vw > vh * 16 / 9 then vw = vh * 16 / 9 end
      view_rect = { x + (lw - vw) / 2, main_y, vw, vh }
      live_view(k, consumed, view_rect[1], main_y, vw, vh, rows, true)
    end
    chat_strip(k, consumed, x, y + h - chat_h, lw, chat_h, nil, page)
    -- the right: the live picture and its cameras, your car, the session's buttons, Leave track and Drive
    local rx = x + lw + gap
    local cy = y
    local vh = math.floor(rw * 9 / 16)
    if mode ~= "tv" then
      st.card(rx, cy, rw, vh + sz(28) + sz(40) + sz(10), sz(12), C.surface, C.line)
      view_rect = { rx + sz(14), cy + sz(14), rw - sz(28), vh - sz(14) }
      live_view(k, consumed, rx + sz(14), cy + sz(14), rw - sz(28), vh - sz(14), rows, false)
      cameras_row(rx + sz(14), cy + vh + sz(10), rw - sz(28), sz(40))
      cy = cy + vh + sz(28) + sz(40) + sz(10) + sz(16)
    else
      st.card(rx, cy, rw, sz(68), sz(12), C.surface, C.line)
      cameras_row(rx + sz(14), cy + sz(14), rw - sz(28), sz(40))
      cy = cy + sz(68) + sz(16)
    end
    local bh = sz(56)
    local by = y + h - bh
    local sb_h = session_h(k, consumed)
    local sby = by - sz(12) - sb_h
    local has_sb = session_buttons(k, consumed, rx, sby, rw, sb_h) > 0
    local car_bottom = (has_sb and sby or by) - sz(16)
    if car_bottom - cy >= sz(100) then car_numbers(rx, cy, rw, math.min(sz(130), car_bottom - cy)) end
    bottom_buttons(k, consumed, rx, by, rw, bh)
  end
  view_presses(page, consumed, view_c, view_rect)
  take_texts(page, consumed)
  leftovers(page, consumed, x, body.y + body.h - sz(14), w, sz(10))
end

-- MONITOR MAXIMIZED (the conditions): the weather, the track's picture, the setup, the live picture.
local function draw_conditions(page, body, consumed, k)
  local cls = scr.class
  local pad = sz(cls == "stacked" and 16 or (cls == "compact" and 24 or 40))
  local x, y, w, h = body.x + pad, body.y + sz(20), body.w - 2 * pad, body.h - sz(36)
  local rows = standings(nil)
  local gap = sz(24)
  local one = cls == "stacked"
  local lw = one and w or (w - gap) * 0.5
  -- the weather card
  local wc_h = one and math.floor(h * 0.34) or math.floor(h * 0.48)
  st.card(x, y, lw, wc_h, sz(12), C.surface, C.line)
  local wpad = sz(22)
  gfx.text(F.bold, px(12), x + wpad, y + sz(14), lang.upper(T("weather", "Weather")), C.muted)
  local function text_of(kind)
    local c = k[kind]
    if c then consumed[c.id] = true; return trim(W.label(c)) end
    return ""
  end
  local now = text_of("APP_TEXTVALUE_WEATHERCURRENT")
  local fc = text_of("APP_TEXTVALUE_WEATHERPROJECTED")
  local air = text_of("APP_TEXTVALUE_WEATHERAMBIENTTEMP")
  local trk = text_of("APP_TEXTVALUE_WEATHERTRACKTEMP")
  local h_air = text_of("APP_TEXTVALUE_WEATHERAMBIENTHEADER")
  local h_trk = text_of("APP_TEXTVALUE_WEATHERTRACKHEADER")
  local gw = game.weather() or {}
  if now == "" then now = gw.now or "" end
  if fc == "" then fc = gw.forecast or "" end
  if air == "" then air = gw.air or "" end
  if trk == "" then trk = gw.track or "" end
  local isz = math.min(sz(110), wc_h - sz(70))
  local iy = y + sz(40)
  if isz > sz(30) then B.weather_icon(x + wpad, iy, isz, now) end
  local tx = x + wpad + (isz > sz(30) and (isz + sz(20)) or 0)
  local tw = x + lw - wpad - tx
  gfx.text(F.display, px(30), tx, iy, gfx.fit(F.display, px(30), now ~= "" and now or "–", tw), C.ink)
  local ly = iy + st.lh(F.display, px(30)) + sz(4)
  local fs = px(15)
  local lines = {
    { T("forecast", "Forecast"), fc },
    { h_air ~= "" and h_air or T("air", "Air"), air },
    { h_trk ~= "" and h_trk or T("track", "Track"), trk },
  }
  for _, l in ipairs(lines) do
    if ly + st.lh(F.body, fs) > y + wc_h - sz(10) then break end
    gfx.text(F.body, fs, tx, ly, gfx.fit(F.body, fs, l[1], tw * 0.6), C.muted)
    gfx.text(F.bold, fs, tx + tw, ly, gfx.fit(F.bold, fs, l[2], tw * 0.4), C.ink, "right")
    ly = ly + st.lh(F.body, fs) + sz(6)
  end
  -- the track's picture and the setup in use
  local ty = y + wc_h + sz(16)
  local th = one and math.floor(h * 0.24) or (h - wc_h - sz(16))
  st.card(x, ty, lw, th, sz(12), C.surface, C.line)
  local pic = take(consumed, k.APP_PICTURE_TRACKDEPENDENT)
  local setup = take(consumed, k.APP_TEXTVALUE_CURRENTVEHICLESETUP)
  local sh = setup and (st.lh(F.medium, px(14)) + sz(20)) or 0
  if not B.track_map(x + sz(20), ty + sz(20), lw - sz(40), th - sz(40) - sh, false) and pic then
    studio.picture(pic, x + sz(14), ty + sz(14), lw - sz(28), th - sz(28) - sh)
  end
  if setup then
    gfx.rect(x + 1, ty + th - sh, lw - 2, 1, C.line_soft)
    st.text_in(F.medium, px(14), x + sz(18), ty + th - sh, lw - sz(36), sh, trim(W.label(setup)), C.muted)
  end
  -- the right: the live picture, the cameras, the chat, Leave track and Drive
  local rx, ry, rw = one and x or (x + lw + gap), one and (ty + th + sz(16)) or y, one and w or (w - lw - gap)
  local rh = y + h - ry
  local bh = sz(56)
  local vh = math.min(math.floor(rw * 9 / 16), rh - bh - sz(16) - sz(56) - (one and 0 or sz(140)))
  local vw = math.min(rw, vh * 16 / 9)
  local vr = { rx + (rw - vw) / 2, ry, vw, vh }
  live_view(k, consumed, vr[1], ry, vw, vh, rows, false)
  cameras_row(rx, ry + vh + sz(10), rw, sz(40))
  local cy = ry + vh + sz(62)
  local sbh = session_h(k, consumed)
  if session_buttons(k, consumed, rx, cy, rw, sbh) > 0 then cy = cy + sbh + sz(12) end
  local chat_h = y + h - bh - sz(16) - cy
  if chat_h >= sz(90) then chat_strip(k, consumed, rx, cy, rw, chat_h, nil, page) end
  bottom_buttons(k, consumed, rx, y + h - bh, rw, bh)
  view_presses(page, consumed, k.APP_PICTURE_REPLAYDISPLAY, vr)
  take_texts(page, consumed)
  leftovers(page, consumed, x, body.y + body.h - sz(14), w, sz(10))
end

-- POST RACE MONITOR: the podium, the classification, Accept.
local function draw_results(page, body, consumed, k)
  local cls = scr.class
  local pad = sz(cls == "stacked" and 16 or (cls == "compact" and 24 or 40))
  local x, y, w, h = body.x + pad, body.y + sz(20), body.w - 2 * pad, body.h - sz(36)
  local rows = standings(nil)
  local title = k.GENERIC_TEXT_ALIGN_CENTER and nil
  -- the page's title (its large text: "RACE RESULTS")
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type == "text" and c.y < 70 and c.h >= 24 then title = trim(W.label(c)) end
  end
  title = title or T("results", "Results")
  local gap = sz(24)
  local one = cls == "stacked"
  local lw = one and w or (w - gap) * 0.58
  -- the podium card
  local ph = one and math.floor(h * 0.4) or math.floor(h * 0.55)
  st.card(x, y, lw, ph, sz(12), C.surface, C.line)
  gfx.rect(x + sz(14), y, lw - sz(28), sz(4), C.live)
  gfx.text(F.display, px(26), x + sz(22), y + sz(16), gfx.fit(F.display, px(26), title, lw - sz(44)), C.ink)
  if #rows >= 1 then
    B.podium(x + sz(10), y + sz(60), lw - sz(20), ph - sz(76), rows)
  else
    local grid = k.APP_UNIQUE_SELBOX_POSTRACEGRID
    st.text_in(F.medium, px(15), x, y + sz(60), lw, ph - sz(76), T("no_results", "The results show here at the end of the session."), C.faint, "center")
  end
  -- the classification: the session's order (or the texts of the game's results)
  local cy = y + ph + sz(16)
  local ch = one and math.floor(h * 0.3) or (h - ph - sz(16))
  local resc = take(consumed, k.APP_UNIQUE_SELBOX_POSTRACEGRID)
  if #rows > 0 then
    draw_table(rows, nil, x, cy, lw, ch)
  else
    st.card(x, cy, lw, ch, sz(12), C.surface, C.line)
    if resc then
      local lines = resc.texts or {}
      local ly = cy + sz(14)
      for _, t in ipairs(lines) do
        if ly + st.lh(F.body, px(14)) > cy + ch - sz(10) then break end
        gfx.text(F.body, px(14), x + sz(18), ly, gfx.fit(F.body, px(14), t, lw - sz(36)), C.ink)
        ly = ly + st.lh(F.body, px(14)) + sz(4)
      end
    end
  end
  -- the right: the live picture, the chat, Leave track and Accept
  local rx, ry, rw = one and x or (x + lw + gap), one and (cy + ch + sz(16)) or y, one and w or (w - lw - gap)
  local bh = sz(56)
  local vh = math.min(math.floor(rw * 9 / 16), (y + h - ry) - bh - sz(16) - sz(60) - (one and 0 or sz(140)))
  local vw = math.min(rw, vh * 16 / 9)
  local vr = { rx + (rw - vw) / 2, ry, vw, vh }
  live_view(k, consumed, vr[1], ry, vw, vh, rows, false)
  local cy2 = ry + vh + sz(10)
  local sbh = session_h(k, consumed)
  local sb = session_buttons(k, consumed, rx, cy2, rw, sbh)
  if sb > 0 then cy2 = cy2 + sbh + sz(10) end
  local chat_h = y + h - bh - sz(16) - cy2
  if chat_h >= sz(90) then chat_strip(k, consumed, rx, cy2, rw, chat_h, nil, page) end
  bottom_buttons(k, consumed, rx, y + h - bh, rw, bh)
  view_presses(page, consumed, k.APP_PICTURE_REPLAYDISPLAY, vr)
  take_texts(page, consumed)
  leftovers(page, consumed, x, body.y + body.h - sz(14), w, sz(10))
end

-- CHAT_EXPANDED: the live picture large, its buttons.
local function draw_expanded(page, body, consumed, k)
  local pad = sz(scr.class == "stacked" and 16 or 40)
  local x, y, w, h = body.x + pad, body.y + sz(20), body.w - 2 * pad, body.h - sz(36)
  local rows = standings(nil)
  local bh = sz(52)
  local vh = h - bh - sz(16)
  local vw = math.min(w, vh * 16 / 9)
  vh = vw * 9 / 16
  local vr = { x + (w - vw) / 2, y, vw, vh }
  live_view(k, consumed, vr[1], y, vw, vh, rows, true)
  view_presses(page, consumed, k.APP_PICTURE_REPLAYDISPLAY, vr)
  take_texts(page, consumed)
  local acts = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and (c.type == "button" or c.type == "toggle") and trim(W.label(c)) ~= "" then
      acts[#acts + 1] = c
      consumed[c.id] = true
    end
  end
  studio.actions(acts, x, y + vh + sz(16), w, bh, px(15))
  leftovers(page, consumed, x, body.y + body.h - sz(14), w, sz(10))
end

function M.draw(page, body, consumed)
  read_mode()
  local k = index(page, consumed)
  find_extras(page, consumed)
  if page.name == "MONITOR MAXIMIZED" or page.name == "MONITOR MAXIMIZED IRC" then
    draw_conditions(page, body, consumed, k)
  elseif page.name == "POST RACE MONITOR" then
    draw_results(page, body, consumed, k)
  elseif page.name == "CHAT_EXPANDED" then
    draw_expanded(page, body, consumed, k)
  else
    draw_monitor(page, body, consumed, k)
  end
end

return M
