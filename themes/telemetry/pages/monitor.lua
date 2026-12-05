-- Telemetry's monitor (the design's): the classification at the left (its colours: on the track blue, in the pits
-- yellow, you white on red; the session's best purple, a personal best green), the live view in its bolted bezel with
-- the watched car's line and the camera keys with their lights, the speed along the last lap under it, the session's
-- screen at the right (its time, the conditions, the fuel, the session's keys). And the theme's timing sheet (its TIMING
-- tab): every car's best and last laps and sectors, the theoretical best, the chosen car's laps as a chart.
local M = { pages = { "MONITORPAGE", "POST RACE MONITOR", "MONITORPAGEIRC" } }
local st, generic, frame, data, kit, C, F
local scr
local table_state = nil  -- the classification's rows drawn: {rects, list id}
local sel_car = nil      -- the timing sheet's chosen car (its name)

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
end

function M.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

local function text_of(page, kind)
  local c = by_kind(page, kind)
  if not c then return nil end
  local t = generic.label_of(c):gsub("^%s+", ""):gsub("%s+$", "")
  if t == "" then return nil end
  return t
end

-- ---- the classification ----

local function status_color(r)
  if r.player then return C.text end
  if (r.status or 0) ~= 0 then return C.dim end
  if r.in_pits then return C.label end
  return C.info
end

-- The rows of the classification: from game.standings() in a session, else the grid list's own rows.
local function standings_rows(page, cols_keys)
  local st_ = game.standings()
  local rows = {}
  local sbest = data.best()
  local bsec = data.best_sectors()
  if #st_ > 0 then
    local leader_best = nil
    for _, r in ipairs(st_) do
      if (r.best or 0) > 0 and (not leader_best or r.best < leader_best) then leader_best = r.best end
    end
    local s = game.session()
    for _, r in ipairs(st_) do
      local row = { color = status_color(r), colors = {} }
      if r.player then row.style = "me" end
      for k, key in ipairs(cols_keys) do
        local v = ""
        if key == "pos" then v = tostring(r.pos)
        elseif key == "name" then v = r.name
        elseif key == "class" then v = r.class or ""
        elseif key == "team" then v = r.team or ""
        elseif key == "laps" then v = tostring(r.laps or 0)
        elseif key == "best" then
          v = (r.best or 0) > 0 and data.time(r.best) or ""
          if (r.best or 0) > 0 and leader_best and math.abs(r.best - leader_best) < 1e-4 then row.colors[k] = C.best end
        elseif key == "last" then
          v = (r.last or 0) > 0 and data.time(r.last) or ""
          if (r.last or 0) > 0 and (r.best or 0) > 0 and math.abs(r.last - r.best) < 1e-4 then row.colors[k] = C.good end
          if (r.last or 0) > 0 and sbest and math.abs(r.last - sbest.time) < 1e-4 then row.colors[k] = C.best end
        elseif key == "gap" then
          if s and s.race then
            if (r.laps_down or 0) > 0 then v = string.format(lang.t("gap.laps", "+%d L"), r.laps_down)
            elseif r.pos > 1 and (r.gap or 0) > 0 then v = "+" .. string.format("%.3f", r.gap) end
          elseif (r.best or 0) > 0 and leader_best and r.best > leader_best then
            v = "+" .. string.format("%.3f", r.best - leader_best)
          end
        elseif key == "s1" or key == "s2" or key == "s3" then
          local i = tonumber(key:sub(2))
          local t = r[key]
          if t and t > 0 then
            v = string.format("%.3f", t)
            if bsec[i] and math.abs(t - bsec[i]) < 1e-4 then row.colors[k] = C.best end
          end
        end
        row[k] = v
      end
      rows[#rows + 1] = row
    end
  else
    local grid = by_kind(page, "APP_UNIQUE_SELBOX_RACEGRID") or by_kind(page, "APP_SELBOX_RACERESULTS")
    if grid then
      for _, r in ipairs(ui.rows(grid.id)) do
        local row = {}
        local cols = r.cols or { r.text }
        for k, key in ipairs(cols_keys) do
          if key == "pos" then row[k] = cols[1] or ""
          elseif key == "name" then row[k] = cols[2] or r.text
          elseif key == "class" then row[k] = cols[5] or ""
          elseif key == "best" then row[k] = cols[7] or ""
          elseif key == "gap" then row[k] = cols[8] or ""
          else row[k] = "" end
        end
        if r.selected then row.style = "sel" end
        rows[#rows + 1] = row
      end
    end
  end
  return rows
end

local function classification(page, x, y, w, h, cls, big)
  st.panel(x, y, w, h, big, px(8), C.line2)
  local pad_l = math.max(px(18), big * 0.45)
  local tw = w - pad_l - px(16)
  -- the columns, the optional ones by their rank: they leave when the driver's name would have under 130
  local all = {
    { key = "pos", label = "P", w = px(40), font = "mono", rank = 0 },
    { key = "name", label = lang.tr("DRIVER") ~= "DRIVER" and lang.tr("DRIVER") or lang.t("col.driver", "Driver"), w = 0, rank = 0 },
    { key = "class", label = lang.t("col.class", "Class"), w = px(70), rank = 3 },
    { key = "laps", label = lang.t("col.laps", "Laps"), w = px(56), font = "mono", align = "right", rank = 5 },
    { key = "best", label = lang.t("col.best", "Best"), w = px(112), font = "mono", rank = 1 },
    { key = "last", label = lang.t("col.last", "Last"), w = px(112), font = "mono", rank = 4 },
    { key = "s1", label = "S1", w = px(72), font = "mono", align = "right", rank = 6 },
    { key = "s2", label = "S2", w = px(72), font = "mono", align = "right", rank = 6 },
    { key = "s3", label = "S3", w = px(72), font = "mono", align = "right", rank = 6 },
    { key = "gap", label = lang.t("col.gap", "Gap"), w = px(84), font = "mono", align = "right", rank = 2 },
  }
  local maxrank = 6
  if cls == "standard" then maxrank = 3 elseif cls == "compact" or cls == "stacked" then maxrank = 2 end
  local cols
  repeat
    cols = {}
    local fixed = 0
    for _, c in ipairs(all) do
      if c.rank <= maxrank then cols[#cols + 1] = c fixed = fixed + c.w + px(8) end
    end
    local namew = tw - fixed
    if namew >= px(110) or maxrank == 0 then break end
    maxrank = maxrank - 1
  until false
  local keys = {}
  for i, c in ipairs(cols) do keys[i] = c.key end
  local rows = standings_rows(page, keys)
  local tx, ty = x + pad_l, y + px(24)
  local legend_h = px(34)
  local grid = by_kind(page, "APP_UNIQUE_SELBOX_RACEGRID") or by_kind(page, "APP_SELBOX_RACERESULTS")
  local watched = 0
  for i, r in ipairs(game.standings()) do if r.watched then watched = i end end
  local t = kit.table(tx, ty, tw, h - px(24) - legend_h - px(10), cols, rows, { size = px(17), keep = watched, first = table_state and table_state.first, kept = table_state and table_state.kept })
  table_state = { rects = t.rects, grid = grid, first = t.first, kept = t.kept }
  if grid then
    kit.region(grid.id, tx, t.y, tw, t.n * t.rh)
  end
  -- the legend: in the pits, on the track, out
  local ly = y + h - legend_h
  gfx.rect(x + pad_l, ly, w - pad_l - px(12), 1, C.grid)
  local items = { { lang.t("legend.pits", "in the pits"), C.label }, { lang.t("legend.track", "on the track"), C.info },
    { lang.t("legend.out", "out"), C.dim }, { lang.t("legend.best", "session best"), C.best } }
  local lx = x + pad_l
  local fs = px(14)
  local avail = (w - pad_l - px(12)) / #items
  for _, it in ipairs(items) do
    st.label(F.medium, fs, lx, ly + px(4), avail - px(6), legend_h - px(6), gfx.fit(F.medium, fs, it[1], avail - px(6)), it[2])
    lx = lx + avail
  end
end

-- ---- the live view in its bezel ----

local function screw(cx, cy, r)
  st.disc(cx, cy, r, C.edge2)
  gfx.line(cx - r * 0.6, cy, cx + r * 0.6, cy, math.max(1, r * 0.3), C.metal_bot)
end

local function bezel(page, x, y, w, h, show_cams)
  st.round_vgrad(x, y, w, h, px(14), px(14), px(14), px(14), "#2B2F35", "#15171A")
  st.outline(st.round_points(x, y, w, h, px(14), px(14), px(14), px(14)), C.edge, len(2))
  gfx.rect(x + px(14), y + 1, w - px(28), 1, C.edge2)
  local sr = px(4)
  screw(x + px(14), y + px(14), sr)
  screw(x + w - px(14), y + px(14), sr)
  screw(x + px(14), y + h - px(14), sr)
  screw(x + w - px(14), y + h - px(14), sr)
  local cam_h = show_cams and px(66) or 0
  local m = px(30)
  local vx, vy = x + m, y + px(26)
  local vw = w - 2 * m
  local vh = h - px(26) - px(22) - (show_cams and (cam_h + px(22)) or px(4))
  -- the view keeps the screen's proportions inside, centred
  gfx.rect(vx - len(3), vy - len(3), vw + 2 * len(3), vh + 2 * len(3), "#050607")
  gfx.rect(vx, vy, vw, vh, "#1F2328")
  gfx.view(vx, vy, vw, vh)
  for yy = vy, vy + vh, 3 do gfx.rect(vx, yy, vw, 1, "#FFFFFF05") end
  -- the watched car's line: its place and its name; its sector, its lap's time, its last lap against its best
  local h_ = game.hud()
  local wr
  for _, r in ipairs(game.standings()) do if r.watched then wr = r end end
  local fs = px(18)
  local ch = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  local line = wr and ("P" .. wr.pos .. " " .. st.caps(wr.name)) or (text_of(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER") or "")
  if line ~= "" or ch then
    local f = st.mono_font(line)
    local lw = gfx.measure(f, fs, line)
    local kx, ky, kh = vx + px(8), vy + px(6), fs * 1.6
    local kw = lw + px(16) + (ch and px(22) or 0)
    local i = ch and kit.key(kx, ky, kw, kh, function() ui.press(ch.id) end, ch.id) or nil
    gfx.rect(kx, ky, kw, kh, (i and kit.hot(i)) and "#00000090" or "#00000060")
    gfx.text(f, fs, kx + px(8), ky + (kh - fs * 1.25) / 2, line, C.text)
    if ch then st.arrow(kx + kw - px(16), ky + kh / 2 - px(5), px(10), C.label) end
  end
  -- the instant replay's state (*LIVE*) at the top right, a red light
  local live = text_of(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS")
  if live then
    local lw = gfx.measure(F.mono, px(15), live)
    local _, lh2 = gfx.measure(F.mono, px(15), "Ag")
    local r = math.max(3, lh2 * 0.3)
    gfx.rect(vx + vw - px(22) - lw - 3 * r, vy + px(8), lw + px(14) + 3 * r, lh2 + px(8), "#00000060")
    gfx.text(F.mono, px(15), vx + vw - px(14) - lw, vy + px(12), live, C.text)
    st.disc(vx + vw - px(14) - lw - 2 * r, vy + px(12) + lh2 / 2, r, C.accent_glow)
  end
  if h_ and wr then
    local by = vy + vh - px(30)
    local sec = string.format("%s %d", st.caps(lang.t("hud.sector", "Sector")), h_.sector or 1)
    gfx.rect(vx, by - px(6), vw, px(34), "#00000070")
    gfx.text(F.mono, px(17), vx + px(14), by, sec, C.text)
    gfx.text(F.mono, px(17), vx + vw / 2, by, data.time(h_.lap_time), C.text, "center")
    if (h_.last_lap or 0) > 0 and (wr.best or 0) > 0 then
      local d = h_.last_lap - wr.best
      gfx.text(F.mono, px(17), vx + vw - px(14), by, data.delta(d), d <= 0.0005 and C.good or C.bad, "right")
    end
  end
  -- the camera keys and their lights
  if show_cams then
    local cams = game.cameras()
    local n = #cams
    if n > 0 then
      local gap = px(10)
      local bw = (vw - gap * (n - 1)) / n
      local cy = y + h - px(22) - cam_h
      for i, c in ipairs(cams) do
        local bx = vx + (i - 1) * (bw + gap)
        local k = kit.key(bx, cy, bw, cam_h, c.ok and function() game.camera(i) end or function() end)
        st.round_vgrad(bx, cy, bw, cam_h, px(6), px(6), px(6), px(6), kit.hot(k) and "#4A4F57" or "#3A3E44", "#1B1E22")
        st.outline(st.round_points(bx, cy, bw, cam_h, px(6), px(6), px(6), px(6)), C.edge, 1)
        local l = st.caps(c.name)
        local fs2 = st.fit_size(F.cond_b, px(15), l, bw - px(10))
        gfx.text(F.cond_b, fs2, bx, cy + cam_h * 0.22, l, c.ok and C.text or C.dark, "center", bw)
        local on = cams.current == i
        local lw, lh = px(26), px(6)
        local lx, ly = bx + (bw - lw) / 2, cy + cam_h * 0.68
        if on then gfx.rect(lx - 3, ly - 3, lw + 6, lh + 6, gfx.alpha(C.accent, 0.35)) end
        gfx.rect(lx, ly, lw, lh, on and C.accent_glow or "#3A0A0D")
      end
    end
  end
  return vx, vy, vw, vh
end

-- ---- the speed along the lap ----

local function speed_strip(x, y, w, h)
  st.screen(x, y, w, h, px(8))
  local fs = px(15)
  local tr = data.trace()
  local lbl_l = st.caps(lang.t("strip.speed", "Speed · last lap"))
  local has_inputs = false
  local cur, last = tr.cur and (tr.cur.samples or tr.cur) or nil, tr.last and (tr.last.samples or tr.last) or nil
  for _, sm in pairs(last or cur or {}) do
    if sm.throttle ~= nil then has_inputs = true end
    break
  end
  gfx.text(F.cond_b, fs, x + px(14), y + px(8), lbl_l, C.label)
  if has_inputs then gfx.text(F.cond_b, fs, x + w - px(14), y + px(8), st.caps(lang.t("strip.inputs", "Throttle / brake")), C.label, "right") end
  local gx, gy, gw, gh = x + px(14), y + px(8) + fs * 1.5, w - px(28), h - px(16) - fs * 1.5
  if gh < px(20) then return end
  kit.chart_frame(gx, gy, gw, gh, 8, 4)
  local dmax = kit.trace_len(cur, last)
  if dmax < 100 then
    st.label(F.medium, px(14), gx, gy, gw, gh, lang.t("strip.empty", "The speed shows here once a car is watched on its lap."), C.dim, "center")
    return
  end
  local vmax = 0
  for _, t in ipairs({ cur, last }) do
    for _, sm in pairs(t or {}) do if (sm.speed or 0) > vmax then vmax = sm.speed end end
  end
  vmax = math.max(20, vmax * 1.08)
  if has_inputs then
    kit.trace(last or cur, "throttle", gx, gy + gh * 0.72, gw, gh * 0.28, dmax, 0, 1, len(2), C.good)
    kit.trace(last or cur, "brake", gx, gy + gh * 0.72, gw, gh * 0.28, dmax, 0, 1, len(2), C.accent)
  end
  kit.trace(last, "speed", gx, gy, gw, gh * (has_inputs and 0.7 or 1), dmax, 0, vmax, len(2), C.dim)
  kit.trace(cur, "speed", gx, gy, gw, gh * (has_inputs and 0.7 or 1), dmax, 0, vmax, len(2), C.text)
end

-- ---- the session's screen ----

local function cell(x, y, w, h, label, value, color)
  st.screen(x, y, w, h, px(6))
  -- the label and the value placed by their faces' heights (the sizes never go under 11 px; the gaps follow them)
  local ls = px(12)
  local _, lh = gfx.measure(F.mono, ls, "Ag")
  local f = st.mono_font(value)
  local vs = st.fit_size(f, px(20), value, w - px(20))
  local _, vh = gfx.measure(f, vs, "Ag")
  local pad = math.max(2, (h - lh - vh) / 3)
  local lt = st.caps(label)
  local lf = st.mono_font(lt)
  gfx.text(lf, ls, x + px(10), y + pad, gfx.fit(lf, ls, lt, w - px(20)), C.label)
  gfx.text(f, vs, x + px(10), y + pad * 2 + lh - 2, value, color or C.text)
end

-- the session's facts: its name, its time (or its laps), the conditions, the watched car's fuel and laps
local function session_facts(page)
  local s = game.session()
  local f = {}
  f.name = text_of(page, "APP_TEXTVALUE_CURRENTSESSION") or (s and s.name) or ""
  f.clock = text_of(page, "APP_TEXTVALUE_CURRENTSESSIONTIME") or (s and s.clock) or ""
  if s and s.race and (s.laps or 0) > 0 then f.pill = string.format(lang.t("session.laps", "%d laps"), s.laps) else f.pill = f.clock end
  local wx = game.weather()
  f.cells = {}
  if wx.track then f.cells[#f.cells + 1] = { lang.t("wx.track", "Track"), wx.track } end
  if wx.air then f.cells[#f.cells + 1] = { lang.t("wx.air", "Air"), wx.air } end
  if wx.now then f.cells[#f.cells + 1] = { lang.t("wx.sky", "Sky"), wx.now } end
  if wx.forecast then f.cells[#f.cells + 1] = { lang.t("wx.forecast", "Forecast"), wx.forecast } end
  local hd = game.hud()
  if hd then
    local fuel = hd.fuel_l and string.format("%.1f L", hd.fuel_l) or string.format("%d %%", math.floor((hd.fuel or 0) * 100 + 0.5))
    f.fuel = fuel
    f.laps = tostring(hd.laps or 0) .. ((hd.laps_total or 0) > 0 and (" / " .. hd.laps_total) or "")
  end
  return f
end

-- The session's keys (next session, finish session, the multiplayer's), not taken by the frame.
local function session_keys(page, ctx)
  local list = {}
  for _, k in ipairs({ "APP_BUTTON_NEXTSESSION", "APP_BUTTON_FINISHSESSION", "APP_BUTTON_MULTIPLAYER_ADDAI", "APP_BUTTON_MULTIPLAYER_KICK" }) do
    local c = by_kind(page, k)
    if c and not ctx.used[c.id] then list[#list + 1] = c end
  end
  return list
end

-- The chat: its list (when there is room), its line to type in, its autoscroll and the page's other keys in a row.
local function chat_block(page, ctx, x, y, w, h)
  local chat = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
  local input = by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  local auto = by_kind(page, "APP_TOGGLEAUTOSCROLLCHATBOX")
  local rowh = px(28)
  local cy = y
  local hh = kit.heading(x, cy + px(4), w * 0.4, lang.t("chat", "Messages"), px(15))
  local kx = x + w * 0.42
  if auto then
    local aw = math.min(w * 0.3, px(130))
    kit.widget_button(auto, kx, cy, aw, rowh - px(4), { size = px(13) })
    kx = kx + aw + px(6)
  end
  local bottom = kit.leftovers(page, ctx.used, kx, cy, x + w - kx, rowh - px(4), { skip = { [chat and chat.id or -1] = true, [input and input.id or -1] = true } })
  cy = math.max(hh, bottom) + px(6)
  local ih = input and px(28) or 0
  local lh = y + h - cy - ih - px(6)
  if chat then
    if lh >= px(40) then
      generic.lists[chat.id] = generic.draw_list(chat, x, cy, w, lh, { k = scr.s }, px(14))
      kit.region(chat.id, x, cy, w, lh)
      kit.adopt(chat, x, cy, w, lh)
      cy = cy + lh + px(6)
    else
      -- no room for its lines: the list keeps a press as its own (opens nothing of its own)
      kit.region(chat.id, x + w - 2, y, 2, 2)
    end
  end
  if input then
    generic.draw_textbox(input, x, cy, w, ih, px(14))
    kit.region(input.id, x, cy, w, ih)
    kit.adopt(input, x, cy, w, ih)
  end
end

local function session_panel(page, ctx, x, y, w, h, no_chat)
  st.panel(x, y, w, h, px(8), px(8), C.line2)
  local pad = px(16)
  local cx, cw = x + pad, w - 2 * pad
  local f = session_facts(page)
  local keys = session_keys(page, ctx)
  local tall = h >= px(560)
  local cy = y + pad
  if tall then
    gfx.text(F.cond_b, st.fit_size(F.cond_b, px(20), st.caps(f.name), cw), cx, cy, st.caps(f.name), C.text, "center", cw)
    cy = cy + px(32)
    local ph = px(48)
    st.round_vgrad(cx, cy, cw, ph, ph / 2, ph / 2, ph / 2, ph / 2, "#17191C", "#17191C")
    st.outline(st.round_points(cx, cy, cw, ph, ph / 2, ph / 2, ph / 2, ph / 2), C.edge, 1)
    st.label(st.mono_font(f.pill), st.fit_size(F.mono, px(24), f.pill, cw - px(30)), cx, cy, cw, ph, f.pill, C.text, "center")
    cy = cy + ph + px(8)
    if f.pill ~= f.clock and f.clock ~= "" then
      gfx.text(F.mono, px(15), cx, cy, f.clock, C.muted, "center", cw)
      cy = cy + px(24)
    end
    if #f.cells > 0 then
      local rh = px(30)
      local bh = rh * #f.cells + px(16)
      st.screen(cx, cy, cw, bh, px(6))
      for i, r in ipairs(f.cells) do
        local ry = cy + px(8) + (i - 1) * rh
        st.label(F.semi, px(16), cx + px(12), ry, cw * 0.45, rh, r[1], C.label)
        local ff = st.mono_font(r[2])
        st.label(ff, st.fit_size(ff, px(16), r[2], cw * 0.5), cx + cw * 0.45, ry, cw * 0.55 - px(12), rh, r[2], C.text, "right")
      end
      cy = cy + bh + px(10)
    end
    if f.fuel then
      local half = (cw - px(8)) / 2
      cell(cx, cy, half, px(58), lang.t("hud.fuel", "Fuel"), f.fuel)
      cell(cx + half + px(8), cy, half, px(58), lang.t("hud.laps", "Laps"), f.laps)
      cy = cy + px(66)
    end
    local bottom = y + h - pad
    local bh = px(46)
    -- the keys one over the other (the design's), lower when the chat would not keep its two lines of keys and its
    -- line to type in between them and the figures, side by side when even that leaves too little
    local _, lh = gfx.measure(F.cond_b, 11, "Ag")
    local chat_need = no_chat and 0 or (2 * math.max(px(24), lh + 6) + math.max(px(28), lh + 8) + px(12))
    local gap = px(8)
    if bottom - #keys * (bh + gap) - (cy + px(12)) < chat_need then bh, gap = math.max(px(28), lh + 6), px(4) end
    -- side by side only when each key's words still fit at 11 px
    local kw = (cw - px(8) * (#keys - 1)) / math.max(1, #keys)
    local fit = #keys > 1
    for _, c in ipairs(keys) do
      if gfx.measure(F.cond_b, 11, st.caps(generic.label_of(c))) > kw - px(12) then fit = false end
    end
    if fit and bottom - #keys * (bh + gap) - (cy + px(12)) < chat_need then
      bottom = bottom - px(40)
      for i, c in ipairs(keys) do
        kit.widget_button(c, cx + (i - 1) * (kw + px(8)), bottom, kw, px(40), { size = px(16) })
      end
      bottom = bottom - px(8)
    else
      for i = #keys, 1, -1 do
        bottom = bottom - bh
        kit.widget_button(keys[i], cx, bottom, cw, bh, { size = math.min(px(18), bh * 0.6) })
        bottom = bottom - gap
      end
    end
    if not no_chat then chat_block(page, ctx, cx, cy + px(4), cw, bottom - cy - px(8)) end
  else
    -- short: the name and the time on one line, the facts as cells in rows, the keys side by side, the chat's line
    local rowh = px(34)
    local nw = math.min(cw * 0.5, gfx.measure(F.cond_b, px(19), st.caps(f.name)) + px(10))
    st.label(F.cond_b, st.fit_size(F.cond_b, px(19), st.caps(f.name), nw), cx, cy, nw, rowh, st.caps(f.name), C.text)
    local pw = cw - nw - px(10)
    st.round_vgrad(cx + nw + px(10), cy, pw, rowh, rowh / 2, rowh / 2, rowh / 2, rowh / 2, "#17191C", "#17191C")
    st.outline(st.round_points(cx + nw + px(10), cy, pw, rowh, rowh / 2, rowh / 2, rowh / 2, rowh / 2), C.edge, 1)
    local pl = f.pill ~= f.clock and (f.pill .. "  ·  " .. f.clock) or f.pill
    st.label(st.mono_font(pl), st.fit_size(F.mono, px(18), pl, pw - px(20)), cx + nw + px(10), cy, pw, rowh, pl, C.text, "center")
    cy = cy + rowh + px(8)
    local cells = {}
    for _, c in ipairs(f.cells) do cells[#cells + 1] = c end
    if f.fuel then
      cells[#cells + 1] = { lang.t("hud.fuel", "Fuel"), f.fuel }
      cells[#cells + 1] = { lang.t("hud.laps", "Laps"), f.laps }
    end
    local ncol = cw > px(520) and 3 or 2
    if #cells > 0 then
      local cwid = (cw - px(8) * (ncol - 1)) / ncol
      local _, l1 = gfx.measure(F.mono, px(12), "Ag")
      local _, l2 = gfx.measure(F.mono, px(20), "Ag")
      local chh = math.max(px(50), l1 + l2 + 8)
      for i, c in ipairs(cells) do
        local col = (i - 1) % ncol
        local row = math.floor((i - 1) / ncol)
        cell(cx + col * (cwid + px(8)), cy + row * (chh + px(6)), cwid, chh, c[1], c[2])
      end
      cy = cy + math.ceil(#cells / ncol) * (chh + px(6)) + px(2)
    end
    if #keys > 0 then
      local bw = (cw - px(8) * (#keys - 1)) / #keys
      for i, c in ipairs(keys) do
        kit.widget_button(c, cx + (i - 1) * (bw + px(8)), cy, bw, px(40), { size = px(16) })
      end
      cy = cy + px(48)
    end
    if not no_chat then
      chat_block(page, ctx, cx, cy, cw, y + h - pad - cy)
    end
  end
end

-- ---- the page ----

function M.draw(page, ctx, passive)
  kit.begin()
  local p = ctx.panel
  local cls = scr.class
  local gap = px(20)
  if cls == "stacked" then
    -- portrait: the live view at the top, the classification, the session's keys at the foot
    local vh = math.floor(p.w * 9 / 16) + px(140)
    bezel(page, p.x, p.y, p.w, math.min(vh, p.h * 0.45), true)
    local sy = p.y + math.min(vh, p.h * 0.45) + px(12)
    local sh = (p.y + p.h - sy) * 0.62
    classification(page, p.x, sy, p.w, sh, cls, px(40))
    session_panel(page, ctx, p.x, sy + sh + px(12), p.w, p.y + p.h - sy - sh - px(12))
  elseif cls == "compact" then
    local lw = math.floor(p.w * 0.44)
    local chat_h = p.h > px(520) and px(170) or 0
    classification(page, p.x, p.y, lw, p.h - (chat_h > 0 and chat_h + px(10) or 0), cls, px(100))
    local rx = p.x + lw + gap
    local rw = p.w - lw - gap
    local bh = math.min(p.h * 0.5, rw * 9 / 16 + px(130))
    bezel(page, rx, p.y, rw, bh, true)
    session_panel(page, ctx, rx, p.y + bh + px(12), rw, p.h - bh - px(12), chat_h > 0)
    -- the chat under the classification, after the session's keys are placed (its row takes what is left)
    if chat_h > 0 then
      st.panel(p.x, p.y + p.h - chat_h, lw, chat_h, px(8), px(8), C.line2)
      chat_block(page, ctx, p.x + px(14), p.y + p.h - chat_h + px(10), lw - px(28), chat_h - px(20))
    end
  else
    -- standard and wider: the design as it is, the classification and the view grow with the width
    local rw = px(330)
    local lw = px(520)
    if cls ~= "standard" then lw = math.min(px(900), math.floor((p.w - rw) * 0.5)) end
    local cw = p.w - lw - rw - 2 * gap
    classification(page, p.x, p.y, lw, p.h - px(20), cls, px(120))
    local cx = p.x + lw + gap
    local bh = math.floor((p.h - px(20)) * 470 / 620)
    bezel(page, cx, p.y, cw, bh, true)
    speed_strip(cx, p.y + bh + px(16), cw, p.h - px(20) - bh - px(16))
    session_panel(page, ctx, p.x + p.w - rw, p.y, rw, p.h - px(20))
  end
end

function M.input(ev, page)
  -- a row of the classification: that car watched (the grid list's own row)
  if ev.type == "down" and ev.button == "left" and table_state then
    for _, r in ipairs(table_state.rects) do
      if ev.x >= r.x and ev.x < r.x + r.w and ev.y >= r.y and ev.y < r.y + r.h then
        if table_state.grid then ui.select(table_state.grid.id, r.i) else game.watch(r.i) end
        return true
      end
    end
  end
  if ev.type == "wheel" and table_state and table_state.rects[1] then
    local r1 = table_state.rects[1]
    local last = table_state.rects[#table_state.rects]
    if ev.x >= r1.x and ev.x < r1.x + r1.w and ev.y >= r1.y and ev.y < last.y + last.h then
      table_state.first = math.max(1, (table_state.first or 1) - ev.dir * 3)
      return true
    end
  end
  return kit.input(ev, page)
end

-- ---- the timing sheet (the theme's TIMING tab over the monitor) ----

local timing = {}
M.timing = timing
local tim_rows = nil

local function car_laps_chart(c, x, y, w, h)
  st.screen(x, y, w, h, px(8))
  local pad = px(14)
  local hy = kit.heading(x + pad, y + px(10), w - 2 * pad, (c and c.name or "") .. " · " .. lang.t("timing.laps", "Laps"), px(16))
  if not c or #c.laps == 0 then
    st.label(F.medium, px(14), x + pad, hy, w - 2 * pad, y + h - hy, lang.t("timing.nolaps", "No lap completed while the monitor was shown."), C.dim, "center")
    return
  end
  local pb = data.pb(c)
  local laps = c.laps
  local n = math.min(#laps, math.max(4, math.floor((w - 2 * pad) / px(26))))
  local list = {}
  for i = #laps - n + 1, #laps do list[#list + 1] = laps[i] end
  local lo, hi = 1e9, 0
  for _, l in ipairs(list) do lo, hi = math.min(lo, l.time), math.max(hi, l.time) end
  local gx, gy, gw, gh = x + pad, hy + px(8), w - 2 * pad, y + h - hy - px(8) - pad - px(18)
  if gh < px(30) then return end
  kit.chart_frame(gx, gy, gw, gh, 1, 4)
  local bw = gw / #list
  local span = math.max(0.5, hi - lo)
  for i, l in ipairs(list) do
    local frac = 0.25 + 0.75 * (l.time - lo) / span
    local bh = gh * frac
    local col = math.abs(l.time - (pb or 0)) < 1e-4 and C.good or C.edge2
    local best = data.best()
    if best and math.abs(l.time - best.time) < 1e-4 then col = C.best end
    gfx.gradient(gx + (i - 1) * bw + bw * 0.15, gy + gh - bh, bw * 0.7, bh, col, st.mix(col, "#000000", 0.5), true)
    if bw > px(40) then
      gfx.text(F.mono, px(11), gx + (i - 1) * bw, gy + gh - bh - px(14), string.format("%.1f", l.time - (pb or l.time)), C.muted, "center", bw)
    end
  end
  local lr = string.format(lang.t("timing.lapsrange", "Laps %d → %d"), list[1].lap, list[#list].lap)
  gfx.text(st.mono_font(lr), px(12), gx, gy + gh + px(4), lr, C.dim)
  gfx.text(F.mono, px(12), gx + gw, gy + gh + px(4), lang.t("timing.pb", "PB") .. " " .. data.time(pb), C.good, "right")
end

local function sectors_box(c, x, y, w, h)
  st.screen(x, y, w, h, px(8))
  local pad = px(14)
  local hy = kit.heading(x + pad, y + px(10), w - 2 * pad, lang.t("timing.sectors", "Sectors against the session's best"), px(16))
  local bsec = data.best_sectors()
  local mine = { nil, nil, nil }
  if c then
    for _, l in ipairs(c.laps) do
      for i, s in ipairs({ l.s1, l.s2, l.s3 }) do
        if s and s > 0 and (not mine[i] or s < mine[i]) then mine[i] = s end
      end
    end
  end
  local rh = math.min(px(40), (y + h - hy - pad) / 4)
  local ideal, ideal_s = 0, 0
  for i = 1, 3 do
    local ry = hy + px(6) + (i - 1) * rh
    gfx.text(F.mono, px(16), x + pad, ry + rh * 0.2, "S" .. i, C.label)
    local mv = mine[i] and string.format("%.3f", mine[i]) or "–"
    local bv = bsec[i] and string.format("%.3f", bsec[i]) or "–"
    gfx.text(F.mono, px(16), x + pad + px(40), ry + rh * 0.2, mv, C.text)
    gfx.text(F.mono, px(16), x + w * 0.55, ry + rh * 0.2, bv, C.best)
    if mine[i] and bsec[i] then
      local d = mine[i] - bsec[i]
      gfx.text(F.mono, px(16), x + w - pad, ry + rh * 0.2, data.delta(d), d <= 0.0005 and C.good or C.bad, "right")
    end
    ideal = mine[i] and ideal and (ideal + mine[i]) or nil
    ideal_s = bsec[i] and ideal_s and (ideal_s + bsec[i]) or nil
  end
  local ry = hy + px(6) + 3 * rh
  gfx.rect(x + pad, ry, w - 2 * pad, 1, C.grid)
  gfx.text(F.cond_b, px(15), x + pad, ry + px(6), st.caps(lang.t("timing.ideal", "Ideal lap")), C.label)
  gfx.text(F.mono, px(16), x + pad + px(140) > x + w * 0.55 - px(90) and x + w * 0.55 - px(90) or x + pad + px(140), ry + px(6), ideal and data.time(ideal) or "–", C.text)
  gfx.text(F.mono, px(16), x + w * 0.55, ry + px(6), ideal_s and data.time(ideal_s) or "–", C.best)
end

function timing.draw(page, ctx, passive)
  kit.begin()
  local p = ctx.panel
  local cls = scr.class
  st.panel(p.x, p.y, p.w, p.h, cls == "stacked" and px(40) or px(120), px(10))
  local cars = data.cars()
  if not sel_car then
    local me = data.me()
    sel_car = me and me.name
  end
  local selc
  for _, c in ipairs(cars) do if c.name == sel_car then selc = c end end
  local cols = {
    { label = "P", w = px(40), font = "mono" },
    { label = lang.t("col.driver", "Driver"), w = 0 },
    { label = lang.t("col.laps", "Laps"), w = px(56), font = "mono", align = "right" },
    { label = lang.t("col.best", "Best"), w = px(110), font = "mono" },
    { label = lang.t("col.last", "Last"), w = px(110), font = "mono" },
    { label = "S1", w = px(76), font = "mono", align = "right" },
    { label = "S2", w = px(76), font = "mono", align = "right" },
    { label = "S3", w = px(76), font = "mono", align = "right" },
    { label = lang.t("col.ideal", "Ideal"), w = px(110), font = "mono" },
  }
  if cls == "compact" or cls == "stacked" then
    table.remove(cols, 9) table.remove(cols, 5) table.remove(cols, 3)
  end
  local bsec = data.best_sectors()
  local best = data.best()
  local rows = {}
  for _, c in ipairs(cars) do
    local r = c.row or {}
    local mine = {}
    for _, l in ipairs(c.laps) do
      for i, s in ipairs({ l.s1, l.s2, l.s3 }) do
        if s and s > 0 and (not mine[i] or s < mine[i]) then mine[i] = s end
      end
    end
    local ideal = (mine[1] and mine[2] and mine[3]) and (mine[1] + mine[2] + mine[3]) or nil
    local pb = data.pb(c)
    local row = { color = status_color(r), colors = {} }
    local vals = {
      tostring(c.pos or ""), c.name, tostring(r.laps or #c.laps), pb and data.time(pb) or "",
      (r.last or 0) > 0 and data.time(r.last) or "",
      mine[1] and string.format("%.3f", mine[1]) or "", mine[2] and string.format("%.3f", mine[2]) or "",
      mine[3] and string.format("%.3f", mine[3]) or "", ideal and data.time(ideal) or "",
    }
    if cls == "compact" or cls == "stacked" then table.remove(vals, 9) table.remove(vals, 5) table.remove(vals, 3) end
    for k, v in ipairs(vals) do row[k] = v end
    -- colours: the session's best purple, the sectors' bests purple
    local bi = (cls == "compact" or cls == "stacked") and 3 or 4
    if pb and best and math.abs(pb - best.time) < 1e-4 then row.colors[bi] = C.best end
    for i = 1, 3 do
      if mine[i] and bsec[i] and math.abs(mine[i] - bsec[i]) < 1e-4 then row.colors[bi + (cls == "compact" or cls == "stacked" and 0 or 1) + i] = C.best end
    end
    if c.player then row.style = "me" elseif c.name == sel_car then row.style = "sel" end
    rows[#rows + 1] = row
  end
  local pad_l = cls == "stacked" and px(20) or px(60)
  local right_w = (cls == "compact" or cls == "stacked") and 0 or math.min(px(520), p.w * 0.36)
  local tx, ty = p.x + pad_l, p.y + px(26)
  local tw = p.w - pad_l - px(24) - (right_w > 0 and right_w + px(20) or 0)
  local th = p.h - px(40) - px(44)
  if right_w == 0 then th = p.h * 0.55 end
  if #rows == 0 then
    st.label(F.medium, px(18), tx, ty, tw, th, lang.t("timing.empty", "The timing sheet fills while a session runs."), C.dim, "center")
    tim_rows = nil
  else
    local t = kit.table(tx, ty, tw, th, cols, rows, { size = px(16), first = tim_rows and tim_rows.first })
    tim_rows = { rects = t.rects, cars = cars, first = t.first }
  end
  local bx, by, bw, bh
  if right_w > 0 then
    bx, by, bw = p.x + p.w - px(20) - right_w, p.y + px(20), right_w
    bh = (p.h - px(52) - px(44)) / 2
    car_laps_chart(selc, bx, by, bw, bh)
    sectors_box(selc, bx, by + bh + px(12), bw, bh)
  else
    bx, by, bw = p.x + px(20), ty + th + px(12), p.w - px(40)
    bh = (p.y + p.h - by - px(32) - px(44)) / 2
    car_laps_chart(selc, bx, by, bw, bh)
    sectors_box(selc, bx, by + bh + px(12), bw, bh)
  end
  -- the monitor's widgets stay reachable from the timing sheet: its own keys at the panel's foot
  -- (the monitor's lists and chat stay on its MONITOR tab: only its keys here)
  kit.leftovers(page, ctx.used, p.x + pad_l, p.y + p.h - px(44), tw, px(30), { only = function(c)
    return c.type == "button" and generic.label_of(c):gsub("%s", "") ~= ""
  end })
end

function timing.input(ev, page)
  if ev.type == "down" and ev.button == "left" and tim_rows then
    for _, r in ipairs(tim_rows.rects) do
      if ev.x >= r.x and ev.x < r.x + r.w and ev.y >= r.y and ev.y < r.y + r.h then
        local c = tim_rows.cars[r.i]
        if c then sel_car = c.name end
        return true
      end
    end
  end
  -- the wheel over the sheet scrolls it (three rows a notch, as the classification's)
  if ev.type == "wheel" and tim_rows and tim_rows.rects[1] then
    local r1 = tim_rows.rects[1]
    local last = tim_rows.rects[#tim_rows.rects]
    if ev.x >= r1.x and ev.x < r1.x + r1.w and ev.y >= r1.y and ev.y < last.y + last.h then
      tim_rows.first = math.max(1, (tim_rows.first or 1) - ev.dir * 3)
      return true
    end
  end
  return kit.input(ev, page)
end

return M
