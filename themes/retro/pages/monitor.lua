-- Retro 98's monitor (the design's): the session and the circuit in big italics, your position, lap and best lap on
-- the right; the standings on frosted glass (your row a blue pill), the live picture of the game framed in white with
-- its cameras, the circuit and the weather, your car's figures as aqua bars; at the foot the session's buttons and the
-- blue DRIVE. The same for MONITORPAGE and its variants (with the chat, maximized) and the race's results (POST RACE
-- MONITOR). Every widget of the page is drawn where it takes a press; the figures come from game.standings(),
-- game.hud(), game.weather(), game.session().
local M = {}
local kit, st, generic, decor, families
local C, F
local grid = nil     -- the standings' table this frame: {x, y, w, rh, first, n}
local cam_btn = {}   -- the camera pills: {x, y, w, h, i}

function M.init(k)
  kit = k
  st, generic, decor, families = k.style, k.generic, k.decor, k.families
  C, F = k.C, k.F
end

local function px(v) return kit.px(v) end

-- A width that holds a text: the text keeps 11 pixels at the least, so such a width keeps its share of them.
local function tx(v) return math.floor(v * math.max(kit.screen().s, 0.68) + 0.5) end

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

local function text_of(c)
  return c and generic.trim(generic.label_of(c)) or ""
end

-- A figure of the design: its spaced label over a big italic value, right-aligned at x.
local function big_figure(label, value, sub, x, y, s, color, size)
  local vs = px(size or 64)
  local ss = math.floor(vs * 0.47)
  local sw = sub and sub ~= "" and gfx.measure(F.bold_i, ss, sub) or 0
  local vw = gfx.measure(F.bold_i, vs, value)
  local w = vw + sw
  local lw = st.spaced_w(F.semi, px(13), lang.upper(label), px(13) * 0.24)
  local bw = math.max(w, lw)
  st.label(s, label, x - lw, y, 13)
  local vy = y + px(16)
  gfx.text(F.bold_i, vs, x - w, vy, value, color or C.ink)
  if sw > 0 then
    gfx.text(F.bold_i, ss, x - sw, vy + st.lh(F.bold_i, vs) - st.lh(F.bold_i, ss) - px(4), sub, C.label)
  end
  return bw
end

-- The standings: POS, DRIVER, BEST, GAP (and by the screen's class TEAM, LAST, S1 S2 S3), the player's row a blue pill.
local function draw_standings(rows, x, y, w, h, s, cls)
  st.glass(x, y, w, h, px(10), s)
  local cols = {
    { key = "pos", label = lang.t("mon.pos", "Pos"), w = tx(46), font = F.bold_i },
    { key = "name", label = lang.t("mon.driver", "Driver"), w = 0, font = F.body },
  }
  local wide = w > tx(900)
  if wide then cols[#cols + 1] = { key = "team", label = lang.t("mon.team", "Team"), w = tx(170), font = F.body } end
  cols[#cols + 1] = { key = "laps", label = lang.t("mon.laps", "Laps"), w = tx(56), font = F.body, num = true }
  if cls ~= "compact" and cls ~= "stacked" and w > tx(700) then
    cols[#cols + 1] = { key = "last", label = lang.t("mon.last", "Last"), w = tx(118), font = F.body, num = true }
  end
  if wide then
    cols[#cols + 1] = { key = "s1", label = "S1", w = tx(84), font = F.body, num = true }
    cols[#cols + 1] = { key = "s2", label = "S2", w = tx(84), font = F.body, num = true }
    cols[#cols + 1] = { key = "s3", label = "S3", w = tx(84), font = F.body, num = true }
  end
  cols[#cols + 1] = { key = "best", label = lang.t("mon.best", "Best"), w = tx(118), font = F.body, num = true }
  cols[#cols + 1] = { key = "gap", label = lang.t("mon.gap", "Gap"), w = tx(110), font = F.body, num = true }
  local pad = px(18)
  local inner = w - 2 * pad - px(24)
  local fixed = 0
  for _, c in ipairs(cols) do fixed = fixed + c.w end
  -- the room: the driver's column takes the rest; drop columns from the right of the name when too narrow
  while inner - fixed < tx(120) and #cols > 4 do
    local drop = nil
    for i = #cols - 2, 3, -1 do if cols[i].key ~= "best" then drop = i break end end
    if not drop then break end
    fixed = fixed - cols[drop].w
    table.remove(cols, drop)
  end
  cols[2].w = math.max(tx(80), inner - fixed)
  local fs = px(17)
  local hx = x + pad + px(12)
  local hy = y + px(14)
  local lh = st.lh(F.semi, px(13))
  local cx = hx
  for _, c in ipairs(cols) do
    local tw = c.w - px(8)
    if c.num then
      st.spaced(F.semi, px(13), cx, hy, lang.upper(c.label), C.label, px(13) * 0.2, "right", tw)
    else
      st.spaced(F.semi, px(13), cx, hy, lang.upper(c.label), C.label, px(13) * 0.2)
    end
    cx = cx + c.w
  end
  local ty = hy + lh + px(8)
  gfx.rect(x + pad, ty, w - 2 * pad, math.max(2, px(2)), C.blue)
  ty = ty + px(4)
  local rh = math.max(px(40), st.lh(F.body, fs) + px(10))
  local n = math.max(1, math.floor((y + h - pad - ty) / rh))
  if n * rh > y + h - pad - ty then rh = (y + h - pad - ty) / n end
  -- the rows shown: the game's grid's place in them (the wheel scrolls it), the player's row brought into view when it
  -- changes
  local keep = nil
  for i, r in ipairs(rows) do
    if r.player then keep = i end
  end
  local first = M.grid_id and ui.first(M.grid_id, n, keep) or 1
  first = math.max(1, math.min(first, #rows - n + 1))
  grid = { x = x + pad, y = ty, w = w - 2 * pad, rh = rh, first = first, n = n }
  if #rows == 0 then
    st.vtext(F.body, px(16), x + pad, ty, rh * 2, lang.t("mon.empty", "The standings appear when the session runs"), C.label, "center", w - 2 * pad)
  end
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local ry = ty + (i - first) * rh
    local me = r.player
    if me then
      st.pill(x + pad, ry + 2, w - 2 * pad, rh - 4, "selected", false)
    elseif r.watched then
      st.rrect(x + pad, ry + 2, w - 2 * pad, rh - 4, (rh - 4) / 2, st.fade(C.glow, 0.35))
    end
    if not me then gfx.rect(x + pad, ry + rh - 1, w - 2 * pad, 1, C.rule) end
    local col = me and C.white or C.ink
    cx = hx
    for _, c in ipairs(cols) do
      local v
      if c.key == "pos" then v = tostring(r.pos)
      elseif c.key == "name" then v = r.name or ""
      elseif c.key == "team" then v = r.team or ""
      elseif c.key == "laps" then v = tostring(r.laps or 0)
      elseif c.key == "last" then v = st.laptime(r.last)
      elseif c.key == "best" then v = st.laptime(r.best)
      elseif c.key == "gap" then v = r.pos == 1 and lang.t("mon.leader", "Leader") or st.gap(r.gap, r.laps_down)
      else v = st.laptime(r[c.key]) end
      local font = c.font
      if me then font = (c.key == "name" or c.key == "pos") and F.bold_i or F.semi end
      local tw = c.w - px(8)
      local vcol = (c.key == "gap" and not me) and C.label or col
      if r.in_pits and c.key == "name" and not me then vcol = C.amber end
      st.vtext(font, fs, cx, ry, rh, st.fit(font, fs, v, tw), vcol, c.num and "right" or "left", tw)
      cx = cx + c.w
    end
  end
end

-- The live picture: the game's view framed in white, its LIVE tag, the car watched, the cameras as pills.
local function draw_view(page, x, y, w, h, s, drawn)
  cam_btn = {}
  st.shadow(x, y, w, h, px(10), px(14), 0.25)
  st.rrect(x - px(4), y - px(4), w + px(8), h + px(8), px(14), C.white)
  st.rrect(x, y, w, h, px(10), "#2E353D")
  gfx.view(x, y, w, h)
  local view = nil
  for _, c in ipairs(page.controls) do if c.type == "view" then view = c drawn[c.id] = true end end
  -- the big invisible button the game puts over its picture: its region there
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and generic.label_of(c) == "" and not generic.icon_of(c) and c.w > 100 and c.h > 60 then
      ui.region(c.id, x, y, w, h)
      drawn[c.id] = true
    end
  end
  -- LIVE, the car watched
  local status = text_of(by_kind(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS"))
  if status == "" then status = lang.t("mon.live", "Live") end
  status = status:gsub("%*", "")
  local tag = lang.upper(generic.trim(status))
  local tfs = px(13)
  local tgw = st.spaced_w(F.bold, tfs, tag, tfs * 0.16) + px(40)
  st.rrect(x + px(14), y + px(12), tgw, px(26), px(13), "#FFFFFFD9")
  st.disc(x + px(28), y + px(25), px(5), C.red)
  st.spaced(F.bold, tfs, x + px(40), y + px(12) + (px(26) - st.lh(F.bold, tfs)) / 2, tag, C.red, tfs * 0.16)
  drawn[(by_kind(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS") or {}).id or -1] = true
  local chg = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  if chg then
    local who = text_of(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER"))
    local label = text_of(chg) .. "  " .. who
    local bw = math.min(w - tgw - px(40), (gfx.measure(F.semi, px(14), label)) + px(40))
    if bw > px(80) then
      kit.widget_button(chg, x + w - bw - px(14), y + px(10), bw, px(30), px(14))
      local tx = x + w - bw - px(14)
      drawn[chg.id] = true
      drawn[(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER") or {}).id or -1] = true
    end
  end
  -- the cameras along the picture's foot
  local cams = game.cameras and game.cameras() or {}
  if #cams > 0 then
    gfx.gradient(x, y + h - px(56), w, px(56), "#FFFFFF00", "#FFFFFFBF", true)
    local cx = x + px(14)
    local ch = px(34)
    local cy = y + h - ch - px(10)
    for i, cam in ipairs(cams) do
      local label = cam.name or ""
      local cw = (gfx.measure(F.semi, px(14), label)) + ch * 1.0
      if cx + cw > x + w - px(10) then break end
      local cur = cams.current == i
      kit.pill(cx, cy, cw, ch, label, not cam.ok and "disabled" or (cur and "selected" or "chrome"),
        cam.ok and function() game.camera(i) end or nil, px(14))
      cx = cx + cw + px(6)
    end
  end
end

-- The circuit and the weather: the circuit's map when the interface gives it, the air, the track, the sky.
local function draw_conditions(x, y, w, h, s)
  st.glass(x, y, w, h, px(10), s)
  local pad = px(16)
  st.label(s, lang.t("family.circuit", "Circuit"), x + pad, y + px(14), 13)
  local track = game.track() or {}
  local name = track.name or ""
  gfx.text(F.bold_i, px(18), x + pad, y + px(32), st.fit(F.bold_i, px(18), name, w - 2 * pad), C.ink)
  local wt = game.weather and game.weather() or {}
  local tiles = {
    { lang.t("mon.air", "Air"), wt.air or "" },
    { lang.t("mon.track", "Track"), wt.track or "" },
    { lang.t("mon.sky", "Sky"), wt.now or "" },
  }
  local th = px(56)
  local ty = y + h - pad - th
  local my = y + px(32) + st.lh(F.bold_i, px(18)) + px(8)
  local mh = ty - my - px(8)
  local m = game.map and game.map() or nil
  if m and m.path and #m.path > 1 and mh > px(40) then
    -- the circuit from above (its AIW), the cars where they are: a white road, a blue line, the player red
    local bw, bh = w - 2 * pad, mh
    local mw, mhh = m.w or 1, m.h or 1
    local k = math.min(bw / mw, bh / mhh)
    local ox, oy = x + pad + (bw - mw * k) / 2, my + (bh - mhh * k) / 2
    local step = math.max(1, math.ceil(#m.path / 240))
    local function poly(pts, width, col)
      local px0, py0
      for i = 1, #pts, step do
        local p = pts[i]
        local qx, qy = ox + (p.x or p[1]) * k, oy + (p.y or p[2]) * k
        if px0 then gfx.line(px0, py0, qx, qy, width, col) end
        px0, py0 = qx, qy
      end
      local p = pts[1]
      if px0 and p then gfx.line(px0, py0, ox + (p.x or p[1]) * k, oy + (p.y or p[2]) * k, width, col) end
    end
    poly(m.path, math.max(4, px(12)), C.white)
    if m.pit and #m.pit > 1 then
      local px0, py0
      for i = 1, #m.pit, step do
        local p = m.pit[i]
        local qx, qy = ox + (p.x or p[1]) * k, oy + (p.y or p[2]) * k
        if px0 then gfx.line(px0, py0, qx, qy, math.max(1, px(2)), C.sep) end
        px0, py0 = qx, qy
      end
    end
    poly(m.path, math.max(2, px(4)), C.blue)
    local me
    for _, c in ipairs(m.cars or {}) do
      if c.player then me = c else st.disc(ox + c.x * k, oy + c.y * k, math.max(3, px(6)), c.in_pits and C.sep or C.ink) end
    end
    if me then
      st.disc(ox + me.x * k, oy + me.y * k, math.max(5, px(9)), C.white)
      st.disc(ox + me.x * k, oy + me.y * k, math.max(4, px(7)), C.red)
    end
  elseif track.map and mh > px(40) then
    gfx.game_image(track.map, x + pad, my, w - 2 * pad, mh)
  end
  local gap = px(6)
  local tw = (w - 2 * pad - 2 * gap) / 3
  for i, t in ipairs(tiles) do
    local tx = x + pad + (i - 1) * (tw + gap)
    st.rrect(tx, ty, tw, th, px(6), C.field)
    st.rline(tx, ty, tw, th, px(6), C.rule, 1)
    gfx.text(F.body, px(12), tx, ty + px(6), lang.upper(t[1]), C.label, "center", tw)
    local v = generic.trim(t[2])
    gfx.text(F.bold, px(15), tx + px(4), ty + px(24), st.fit(F.bold, px(15), v ~= "" and v or "–", tw - px(8)), C.ink, "center", tw - px(8))
  end
end

-- Your car (the design's bars): the fuel, the tyres' wear and temperature, the damage, then the speed, the gear and
-- the engine's speed, the last lap, as many as the panel holds; each a label, a big italic value and an aqua bar.
local function draw_car(x, y, w, h, s)
  st.glass(x, y, w, h, px(10), s)
  local hud = game.hud() or {}
  local gauges = {}
  local imperial = false
  if car.sheet then
    local ok, d = pcall(car.sheet)
    imperial = ok and type(d) == "table" and d.units == "imperial"
  end
  local fuel = hud.fuel or 0
  local fv = string.format("%d %%", st.int(fuel * 100))
  if hud.fuel_l then fv = imperial and string.format("%.1f gal", hud.fuel_l * 0.264172) or string.format("%.0f L", hud.fuel_l) end
  gauges[#gauges + 1] = { lang.t("mon.fuel", "Fuel"), fv, fuel, C.blue }
  if type(hud.tyres) == "table" and #hud.tyres > 0 then
    local wear, temp, n, nt = 0, 0, 0, 0
    for _, ty in ipairs(hud.tyres) do
      if ty.wear then wear = wear + ty.wear n = n + 1 end
      for _, z in ipairs(ty.temps or {}) do temp = temp + z nt = nt + 1 end
    end
    if n > 0 then
      wear = wear / n
      gauges[#gauges + 1] = { lang.t("mon.tyres", "Tyres"), string.format("%d %%", st.int(wear * 100)), wear, C.blue }
    end
    if nt > 0 then
      temp = temp / nt
      local tv = imperial and string.format("%d °F", st.int(temp * 9 / 5 + 32)) or string.format("%d °C", st.int(temp))
      gauges[#gauges + 1] = { lang.t("mon.tyretemp", "Tyre temp."), tv, math.max(0, math.min(1, (temp - 20) / 100)), C.amber }
    end
  end
  if hud.body_damaged ~= nil or hud.suspension_damage ~= nil or hud.wheels_off ~= nil then
    local sus = hud.suspension_damage or 0
    local hurt = (hud.wheels_off or 0) > 0 or hud.body_damaged or sus > 0
    local dv = hurt and lang.t("mon.damaged", "Damaged") or lang.t("mon.nodamage", "None")
    if (hud.wheels_off or 0) > 0 then dv = string.format(lang.t("mon.wheelsoff", "%d wheel(s) off"), st.int(hud.wheels_off)) end
    gauges[#gauges + 1] = { lang.t("mon.damage", "Damage"), dv, math.max(0, math.min(1, sus)), C.red }
  end
  local sp = (hud.speed or 0) * (imperial and 2.23694 or 3.6)
  gauges[#gauges + 1] = { lang.t("mon.speed", "Speed"), string.format("%d %s", st.int(sp), imperial and "mph" or "km/h"), math.min(1, sp / (imperial and 220 or 350)), C.amber }
  local gear = hud.gear or 0
  local gtext = gear < 0 and "R" or gear == 0 and "N" or tostring(gear)
  gauges[#gauges + 1] = { lang.t("mon.gear", "Gear"), gtext .. "  ·  " .. string.format("%d", st.int(hud.rpm)), 0, nil }
  gauges[#gauges + 1] = { lang.t("mon.lastlap", "Last lap"), st.laptime(hud.last_lap) ~= "" and st.laptime(hud.last_lap) or "–", 0, nil }
  local n = math.min(#gauges, math.max(2, math.floor(w / tx(190))))
  local pad = px(22)
  local gw = (w - 2 * pad - (n - 1) * px(18)) / n
  for i = 1, n do
    local g = gauges[i]
    local gx = x + pad + (i - 1) * (gw + px(18))
    st.label(s, g[1], gx, y + px(16), 13)
    local vs = st.fit_size(F.bold_i, px(28), g[2], gw)
    gfx.text(F.bold_i, vs, gx, y + px(34), g[2], C.ink)
    if g[4] and h > px(110) then st.bar(gx, y + h - px(30), gw, px(10), g[3], g[4]) end
  end
end

-- The chat of a session (the list, the box to type in, its scrolling toggle), in a strip.
local function draw_chat(page, x, y, w, h, s, drawn)
  local list = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
  local box = by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  local auto = by_kind(page, "APP_TOGGLEAUTOSCROLLCHATBOX")
  if not (list or box or auto) then return false end
  st.glass(x, y, w, h, px(10), s)
  local pad = px(14)
  local th = px(32)
  local tw = auto and math.max(px(110), (gfx.measure(F.semi, px(14), text_of(auto))) + px(50)) or 0
  if auto then
    kit.widget_button(auto, x + w - pad - tw, y + pad, tw, th, px(14))
    drawn[auto.id] = true
  end
  st.label(s, lang.t("mon.chat", "Chat"), x + pad, y + pad + (th - st.lh(F.semi, px(13))) / 2, 13)
  local ly = y + pad + th + px(8)
  local bh = box and px(34) or 0
  if list then
    generic.widget(list, x + pad, ly, w - 2 * pad, math.max(px(30), y + h - pad - bh - px(8) - ly), px(14))
    drawn[list.id] = true
  end
  if box then
    generic.widget(box, x + pad, y + h - pad - bh, w - 2 * pad, bh, px(15))
    drawn[box.id] = true
  end
  return true
end

function M.draw(page, under)
  local scr = kit.screen()
  local s = scr.s
  local safe = scr.safe
  local cls = scr.class
  local drawn = {}
  grid = nil
  local mx = cls == "stacked" and px(20) or px(44)
  local x0, w0 = safe.x + mx, safe.w - 2 * mx
  local top = px(24)
  local nav = kit.chrome_of(page)
  -- the header: the session and its laps, the circuit; the position, the lap, the best lap
  local sess = game.session() or {}
  local hud = game.hud() or {}
  local rows = game.standings() or {}
  local gridc0 = by_kind(page, "APP_UNIQUE_SELBOX_RACEGRID") or by_kind(page, "APP_UNIQUE_SELBOX_POSTRACEGRID")
  M.grid_id = gridc0 and gridc0.type == "list" and gridc0.id or nil
  local me
  for _, r in ipairs(rows) do if r.player then me = r end end
  local sname = text_of(by_kind(page, "APP_TEXTVALUE_CURRENTSESSION"))
  if sname == "" then sname = sess.name or "" end
  local clock = text_of(by_kind(page, "APP_TEXTVALUE_CURRENTSESSIONTIME"))
  drawn[(by_kind(page, "APP_TEXTVALUE_CURRENTSESSION") or {}).id or -1] = true
  drawn[(by_kind(page, "APP_TEXTVALUE_CURRENTSESSIONTIME") or {}).id or -1] = true
  local heading, hid = kit.heading(page)
  if hid then drawn[hid] = true end
  -- the session, then its clock as the game writes it (the time or the laps left), else its laps
  local label = sname
  if clock ~= "" then label = label .. "  ·  " .. clock
  elseif (hud.laps_total or 0) > 0 then label = label .. "  ·  " .. string.format(lang.t("mon.nlaps", "%d laps"), st.int(hud.laps_total)) end
  local track = nav.track and text_of(nav.track) or ((game.track() or {}).name or "")
  local title = heading or track
  st.label(s, label, x0, top, 15)
  -- the figures on the right
  local fx = x0 + w0
  local figs_w = 0
  if cls ~= "stacked" then
    local best = me and me.best or 0
    local bw = big_figure(lang.t("mon.bestlap", "Best lap"), st.laptime(best) ~= "" and st.laptime(best) or "–", nil, fx, top, s, C.ink, 36)
    fx = fx - bw - px(40)
    local lap = (hud.laps or 0)
    local lw = big_figure(lang.t("mon.lap", "Lap"), tostring(lap), (hud.laps_total or 0) > 0 and ("/" .. hud.laps_total) or "", fx, top, s, C.ink, 64)
    fx = fx - lw - px(40)
    if me then
      local pw = big_figure(lang.t("mon.position", "Position"), tostring(me.pos), "/" .. #rows, fx, top, s, C.blue, 64)
      fx = fx - pw - px(40)
    end
    figs_w = x0 + w0 - fx
  end
  local tw = w0 - figs_w - px(10)
  local ts = st.fit_size(F.bold_i, px(52), title, tw)
  gfx.text(F.bold_i, ts, x0, top + px(18), st.fit(F.bold_i, ts, title, tw), C.ink)
  if heading and track ~= "" then
    gfx.text(F.body, px(18), x0, top + px(18) + st.lh(F.bold_i, ts), st.fit(F.body, px(18), track, tw), C.ink2)
  end
  local body_y = top + px(126)
  local foot_h = px(70)
  local foot_y = scr.h - foot_h - px(24)
  local body_h = foot_y - body_y - px(16)
  -- the columns
  local chat_needed = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT") or by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  if cls == "stacked" then
    local vh = math.floor(w0 * 0.56)
    draw_view(page, x0, body_y, w0, vh, s, drawn)
    local cy = body_y + vh + px(20)
    local car_h = px(130)
    local chat_h = chat_needed and px(200) or 0
    local sh = foot_y - cy - car_h - chat_h - px(36)
    draw_standings(rows, x0, cy, w0, sh, s, cls)
    draw_car(x0, cy + sh + px(16), w0, car_h, s)
    if chat_needed then draw_chat(page, x0, cy + sh + car_h + px(32), w0, chat_h, s, drawn) end
  else
    local left_w
    if cls == "compact" then left_w = w0 * 0.5 else left_w = math.max(px(640), w0 - px(846) - px(26)) end
    local right_x = x0 + left_w + px(26)
    local right_w = w0 - left_w - px(26)
    local chat_h = chat_needed and math.min(px(200), body_h * 0.3) or 0
    draw_standings(rows, x0, body_y, left_w, body_h - (chat_h > 0 and chat_h + px(16) or 0), s, cls)
    if chat_needed then draw_chat(page, x0, body_y + body_h - chat_h, left_w, chat_h, s, drawn) end
    local cond_w = right_w > px(700) and px(306) or 0
    local view_w = right_w - (cond_w > 0 and cond_w + px(20) or 0)
    local car_h = px(160)
    local view_h = math.min(body_h - car_h - px(20), view_w * 0.66)
    draw_view(page, right_x, body_y, view_w, view_h, s, drawn)
    if cond_w > 0 then draw_conditions(right_x + view_w + px(20), body_y, cond_w, view_h, s) end
    local cy = body_y + view_h + px(20)
    draw_car(right_x, cy, right_w, math.min(car_h, body_y + body_h - cy), s)
  end
  -- the standings' list of the game: its region over the table (a press there watches a car)
  local gridc = by_kind(page, "APP_UNIQUE_SELBOX_RACEGRID") or by_kind(page, "APP_UNIQUE_SELBOX_POSTRACEGRID")
  if gridc and grid then
    if gridc.type == "list" then ui.region(gridc.id, grid.x, grid.y, grid.w, grid.rh * grid.n) end
    drawn[gridc.id] = true
    M.grid_id = gridc.id
  end
  -- the foot: the session's buttons as pills, DRIVE (or ACCEPT) the blue one
  local primary_kinds = { APP_BUTTON_TOREALTIME = true, APP_BUTTON_POSTRACENAVIGATION = true }
  local foot = {}
  local primary = {}
  for _, c in ipairs(nav.buttons) do foot[#foot + 1] = c end
  for _, c in ipairs(page.controls) do
    if not c.layer and not drawn[c.id] and (c.type == "button" or c.type == "toggle") and c.state ~= "hidden" then
      if primary_kinds[c.kind] then primary[#primary + 1] = c
      elseif generic.label_of(c) ~= "" or generic.icon_of(c) then foot[#foot + 1] = c end
    end
  end
  local bh = px(48)
  local by = foot_y + (foot_h - bh) / 2
  local rx = x0 + w0
  for i = #primary, 1, -1 do
    local c = primary[i]
    local w = math.max(px(170), (gfx.measure(F.bold_i, px(22), generic.label_of(c))) + px(80))
    rx = rx - w
    kit.widget_button(c, rx, foot_y + (foot_h - px(58)) / 2, w, px(58), px(22), { kind = "primary" })
    drawn[c.id] = true
    rx = rx - px(14)
  end
  local bx = x0
  local lines_y = by
  for _, c in ipairs(foot) do
    local w = math.max(bh * 2, (gfx.measure(F.semi, px(16), generic.label_of(c))) + bh * 1.1)
    if bx + w > rx then
      -- no room left on the line: the next pills go over it
      bx = x0
      lines_y = lines_y - bh - px(10)
    end
    local cur = c.targets and c.targets[1] == page.name
    kit.widget_button(c, bx, lines_y, w, bh, px(16), cur and { kind = "selected" } or nil)
    drawn[c.id] = true
    bx = bx + w + px(10)
  end
  -- what is left of the page's widgets that take a press: small zones (the game's invisible ones) at the hints
  for _, c in ipairs(page.controls) do
    if not drawn[c.id] and generic.interactive(c) and c.state ~= "hidden" and not (c.layer and c.type ~= "button") then
      if c.type == "button" and generic.label_of(c) == "" then
        ui.region(c.id, bx, foot_y, math.max(1, rx - bx), foot_h)
      else
        generic.widget(c, bx, by, px(140), bh, px(15))
        bx = bx + px(150)
      end
      drawn[c.id] = true
    end
  end
  for _, c in ipairs(nav.hidden or {}) do
    if c.state ~= "disabled" then ui.region(c.id, bx, foot_y, math.max(1, rx - bx), foot_h) end
  end
  local msg = ui.message()
  if msg and msg ~= "" and rx - bx > px(200) then kit.hints(bx + px(8), foot_y, foot_h, rx - bx - px(16)) end
end

function M.input(ev, page)
  if ev.type == "down" and ev.button == "left" and grid then
    local g = grid
    if ev.x >= g.x and ev.x < g.x + g.w and ev.y >= g.y and ev.y < g.y + g.rh * g.n then
      local row = g.first + math.floor((ev.y - g.y) / g.rh)
      if game.watch then game.watch(row) end
      return true
    end
  end
  return false
end

return M
