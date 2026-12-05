-- Telemetry's data screens. The game's TELEMETRY page ("not in the demo": the game left it empty) becomes the theme's
-- telemetry: the speed along the lap (the last lap against the best, the lap being driven), the time gained or lost
-- along it, the gear and the engine's speed, the throttle and the brake when the interface records them (game.trace);
-- the laps of the session (times, sectors, their gap to the best) and its figures (best, ideal, average, top speed).
-- TRACK MAP: the circuit's map (game.map's outline and cars when the interface has it, else the track's own map picture)
-- beside the order of the cars.
local M = { pages = { "TELEMETRY", "TRACK MAP", "MPCLIENT TRACK MAP" } }
local st, generic, frame, data, kit, C, F
local scr
local cursor = nil -- the charts' cursor (a share of the lap), moved by the pointer

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
end

function M.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end

local function samples_of(t)
  if not t then return nil end
  return t.samples or t
end

-- The samples in the order of the lap, with the time at each one (the recorder's t, else the speed integrated).
local function ordered(t)
  local s = samples_of(t)
  if not s then return {} end
  local list = {}
  for _, v in pairs(s) do list[#list + 1] = v end
  table.sort(list, function(a, b) return a.d < b.d end)
  local acc = 0
  for i, v in ipairs(list) do
    if v.t then
      v.tt = v.t
    else
      if i > 1 then
        local dd = v.d - list[i - 1].d
        local sp = math.max(1, ((v.speed or 0) + (list[i - 1].speed or 0)) / 2)
        acc = acc + dd / sp
      end
      v.tt = acc
    end
  end
  return list
end

-- The time of a lap at a distance (interpolated in its ordered samples).
local function time_at(list, d)
  if #list == 0 then return nil end
  if d <= list[1].d then return list[1].tt end
  for i = 2, #list do
    if list[i].d >= d then
      local a, b = list[i - 1], list[i]
      local f = (d - a.d) / math.max(1e-6, b.d - a.d)
      return a.tt + (b.tt - a.tt) * f
    end
  end
  return nil
end

local function chart_box(x, y, w, h, title, right)
  st.screen(x, y, w, h, px(6))
  local fs = px(14)
  gfx.text(F.cond_b, fs, x + px(12), y + px(6), st.caps(title), C.label)
  if right then gfx.text(F.cond_b, fs, x + w - px(12), y + px(6), right, C.label, "right") end
  local gx, gy, gw, gh = x + px(12), y + px(8) + fs * 1.4, w - px(24), h - px(16) - fs * 1.4
  if gh > px(10) then kit.chart_frame(gx, gy, gw, gh, 10, 4) end
  return gx, gy, gw, gh
end

local function legend(x, y, items)
  local lx = x
  for _, it in ipairs(items) do
    gfx.rect(lx, y + px(6), px(16), len(3), it[2])
    lx = lx + px(20) + gfx.text(F.medium, px(13), lx + px(20), y, it[1], C.muted) + px(16)
  end
end

local function charts(x, y, w, h)
  local tr, recorded = data.trace()
  local best, last, cur = tr.best, tr.last, tr.cur
  local sb, sl, sc = samples_of(best), samples_of(last), samples_of(cur)
  local dmax = kit.trace_len(sb, sl, sc)
  local fs = px(14)
  -- the speed
  local h1 = math.floor(h * 0.42)
  local gx, gy, gw, gh = chart_box(x, y, w, h1, lang.t("tel.speed", "Speed along the lap"), "km/h")
  if dmax < 100 then
    st.label(F.medium, px(15), gx, gy, gw, gh, lang.t("tel.empty", "The telemetry fills once a car is watched on a lap (the monitor shown)."), C.dim, "center")
  else
    local vmax = 10
    for _, t in ipairs({ sb, sl, sc }) do
      for _, sm in pairs(t or {}) do if (sm.speed or 0) > vmax then vmax = sm.speed end end
    end
    vmax = vmax * 1.08
    kit.trace(sb, "speed", gx, gy, gw, gh, dmax, 0, vmax, len(2), C.best)
    kit.trace(sl, "speed", gx, gy, gw, gh, dmax, 0, vmax, len(2), C.soft)
    kit.trace(sc, "speed", gx, gy, gw, gh, dmax, 0, vmax, len(2), C.accent)
    gfx.text(F.mono, 11, gx + px(2), gy + px(2), string.format("%d", math.floor(vmax * 3.6)), C.dim)
    if cursor then
      local cx = gx + gw * cursor
      gfx.rect(cx, gy, 1, gh, C.label)
      local d = cursor * dmax
      local function sp(t)
        local l = ordered(t)
        for i = 2, #l do
          if l[i].d >= d then return l[i].speed end
        end
      end
      local vb, vl = sp(best), sp(last)
      local txt = string.format("%d m", math.floor(d))
      if vl then txt = txt .. string.format("   %s %d", lang.t("tel.last", "last"), math.floor(vl * 3.6 + 0.5)) end
      if vb then txt = txt .. string.format("   %s %d", lang.t("tel.best", "best"), math.floor(vb * 3.6 + 0.5)) end
      local tf = st.mono_font(txt)
      gfx.text(tf, px(13), math.min(cx + px(6), gx + gw - gfx.measure(tf, px(13), txt) - px(4)), gy + px(4), txt, C.text)
    end
    kit.key(gx, gy, gw, gh, function(mx) cursor = math.max(0, math.min(1, ((mx or gx) - gx) / gw)) end, nil,
      { drag = function(mx) cursor = math.max(0, math.min(1, (mx - gx) / gw)) end })
  end
  -- the legend in the chart's heading line, at the right of its title
  local tw = gfx.measure(F.cond_b, px(14), st.caps(lang.t("tel.speed", "Speed along the lap")))
  legend(x + px(30) + tw, y + px(6), { { lang.t("tel.best", "best"), C.best }, { lang.t("tel.last", "last"), C.soft }, { lang.t("tel.current", "this lap"), C.accent } })
  -- the time gained (green, under the line) or lost (red, over it) on the last lap against the best, along the lap
  local y2 = y + h1 + px(10)
  local h2 = math.floor(h * 0.26)
  gx, gy, gw, gh = chart_box(x, y2, w, h2, lang.t("tel.delta", "Last lap against the best"), "s")
  local lb, ll = ordered(best), ordered(last)
  if #lb > 4 and #ll > 4 and dmax >= 100 and best ~= last then
    local mid = gy + gh / 2
    gfx.rect(gx, mid, gw, 1, C.edge2)
    local maxd = 0.5
    local pts = {}
    local step = dmax / 120
    local vals = {}
    for d = 0, dmax, step do
      local a, b = time_at(ll, d), time_at(lb, d)
      if a and b then
        vals[#vals + 1] = { d = d, v = a - b }
        maxd = math.max(maxd, math.abs(a - b))
      end
    end
    for _, v in ipairs(vals) do
      local px_ = gx + gw * v.d / dmax
      local py_ = mid - (gh / 2 - px(4)) * (v.v / maxd)
      gfx.rect(px_, math.min(mid, py_), math.max(1, gw / 120), math.abs(py_ - mid), v.v > 0 and gfx.alpha(C.bad, 0.7) or gfx.alpha(C.good, 0.7))
    end
    gfx.text(F.mono, 11, gx + px(2), gy + px(2), string.format("+%.2f", maxd), C.dim)
    gfx.text(F.mono, 11, gx + px(2), gy + gh - px(14), string.format("−%.2f", maxd), C.dim)
    if vals[#vals] then
      local fin = vals[#vals].v
      gfx.text(F.mono, px(14), gx + gw - px(4), gy + px(2), data.delta(fin), fin > 0 and C.bad or C.good, "right")
    end
  else
    st.label(F.medium, px(14), gx, gy, gw, gh, lang.t("tel.nodelta", "Two laps recorded are needed."), C.dim, "center")
  end
  -- the gear and the engine (and the throttle, the brake when recorded)
  local y3 = y2 + h2 + px(10)
  local h3 = y + h - y3
  if h3 > px(60) then
    local has_in = false
    for _, sm in pairs(sl or sc or {}) do if sm.throttle ~= nil then has_in = true end break end
    gx, gy, gw, gh = chart_box(x, y3, w, h3, has_in and lang.t("tel.inputs", "Throttle, brake, gear") or lang.t("tel.engine", "Gear and engine"), nil)
    if dmax >= 100 then
      local src = sl or sc
      local rmax = 1000
      for _, sm in pairs(src or {}) do if (sm.rpm or 0) > rmax then rmax = sm.rpm end end
      if has_in then
        kit.trace(src, "throttle", gx, gy, gw, gh, dmax, 0, 1, len(2), C.good)
        kit.trace(src, "brake", gx, gy, gw, gh, dmax, 0, 1, len(2), C.accent)
      else
        kit.trace(src, "rpm", gx, gy, gw, gh, dmax, 0, rmax * 1.05, len(2), C.soft)
      end
      kit.trace(src, "gear", gx, gy, gw, gh, dmax, 0, 8, len(2), C.label)
    end
  end
end

local function laps_box(x, y, w, h)
  st.screen(x, y, w, h, px(6))
  local me = data.me()
  local pad = px(12)
  local hy = kit.heading(x + pad, y + px(8), w - 2 * pad, (me and (me.name .. " · ") or "") .. lang.t("tel.laps", "Laps of the session"), px(15))
  if not me or #me.laps == 0 then
    st.label(F.medium, px(14), x + pad, hy, w - 2 * pad, px(60), lang.t("timing.nolaps", "No lap completed while the monitor was shown."), C.dim)
    return hy + px(60)
  end
  local pb = data.pb(me)
  local cols = {
    { label = lang.t("col.lap", "Lap"), w = px(46), font = "mono", align = "right" },
    { label = lang.t("col.time", "Time"), w = 0, font = "mono" },
    { label = "S1", w = px(66), font = "mono", align = "right" },
    { label = "S2", w = px(66), font = "mono", align = "right" },
    { label = "S3", w = px(66), font = "mono", align = "right" },
    { label = "Δ", w = px(70), font = "mono", align = "right" },
  }
  local rows = {}
  local bsec = data.best_sectors()
  for i = #me.laps, 1, -1 do
    local l = me.laps[i]
    local r = { tostring(l.lap), data.time(l.time), l.s1 and string.format("%.3f", l.s1) or "", l.s2 and string.format("%.3f", l.s2) or "",
      l.s3 and string.format("%.3f", l.s3) or "", pb and data.delta(l.time - pb) or "", colors = {} }
    if pb and math.abs(l.time - pb) < 1e-4 then r.colors[2] = C.good r.colors[6] = C.good end
    for k, s in ipairs({ l.s1, l.s2, l.s3 }) do
      if s and bsec[k] and math.abs(s - bsec[k]) < 1e-4 then r.colors[2 + k] = C.best end
    end
    rows[#rows + 1] = r
  end
  kit.table(x + pad, hy + px(4), w - 2 * pad, h - (hy - y) - px(12), cols, rows, { size = px(15), head_size = px(14) })
end

local function figures(x, y, w, h)
  st.screen(x, y, w, h, px(6))
  local me = data.me()
  local best = data.best()
  local bsec = data.best_sectors()
  local ideal = (bsec[1] and bsec[2] and bsec[3]) and (bsec[1] + bsec[2] + bsec[3]) or nil
  local avg
  if me and #me.laps > 0 then
    local sum = 0
    for _, l in ipairs(me.laps) do sum = sum + l.time end
    avg = sum / #me.laps
  end
  local vmax = 0
  local tr = data.trace()
  for _, t in ipairs({ tr.best, tr.last, tr.cur }) do
    for _, sm in pairs(samples_of(t) or {}) do if (sm.speed or 0) > vmax then vmax = sm.speed end end
  end
  local cells = {
    { lang.t("fig.pb", "Your best"), me and data.time(data.pb(me)) or "–", C.good },
    { lang.t("fig.best", "Session best"), best and data.time(best.time) or "–", C.best },
    { lang.t("fig.ideal", "Ideal lap"), ideal and data.time(ideal) or "–", C.text },
    { lang.t("fig.avg", "Your average"), avg and data.time(avg) or "–", C.text },
    { lang.t("fig.vmax", "Top speed"), vmax > 0 and string.format("%d km/h", math.floor(vmax * 3.6 + 0.5)) or "–", C.text },
    { lang.t("fig.laps", "Laps"), me and tostring(#me.laps) or "0", C.text },
  }
  local ncol = w > px(380) and 3 or 2
  local cw = (w - px(24)) / ncol
  local ch = (h - px(16)) / math.ceil(#cells / ncol)
  for i, c in ipairs(cells) do
    local cx = x + px(12) + ((i - 1) % ncol) * cw
    local cy = y + px(8) + math.floor((i - 1) / ncol) * ch
    kit.figure(cx, cy, cw - px(8), c[1], c[2], px(20), c[3])
  end
end

local function telemetry_page(page, ctx)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local cy = p.y + px(16)
  if #ctx.subtabs > 0 then
    local sx = p.x + math.max(px(110), big * 0.95)
    cy = frame.subtabs(ctx.subtabs, sx, p.y + px(16), p.x + p.w - px(20) - sx, p.x + big * 0.9, p.x + p.w - px(20)) + px(12)
  end
  local x0, w0, h0 = p.x + px(28), p.w - px(56), p.y + p.h - cy - px(16) - px(40)
  if cls == "stacked" or cls == "compact" then
    local ch = math.floor(h0 * 0.55)
    charts(x0, cy, w0, ch)
    local fy = cy + ch + px(10)
    local fh = math.floor((h0 - ch - px(10)) * 0.4)
    figures(x0, fy, w0, fh)
    laps_box(x0, fy + fh + px(10), w0, h0 - ch - fh - px(20))
  else
    local rw = math.min(px(560), w0 * 0.4)
    charts(x0, cy, w0 - rw - px(16), h0)
    local fh = px(150)
    figures(x0 + w0 - rw, cy, rw, fh)
    laps_box(x0 + w0 - rw, cy + fh + px(10), rw, h0 - fh - px(10))
  end
  kit.leftovers(page, ctx.used, x0, p.y + p.h - px(46), w0, px(30))
end

-- ---- the track map ----

-- The interface's map (game.map: the path and the pit lane normalised into w x h, the cars where they are) fitted into
-- a rectangle: the track a light line on a dark one, the pit lane thinner, each car a disc (the player red, in the pits
-- yellow, on the track blue) with its place.
function M.draw_map(m, x, y, w, h, labels)
  local mw_, mh_ = m.w or 1, m.h or 1
  local k = math.min(w / mw_, h / mh_)
  local ox = x + (w - mw_ * k) / 2
  local oy = y + (h - mh_ * k) / 2
  local function line(pts, width, color, close)
    local flat = {}
    for _, p in ipairs(pts) do
      flat[#flat + 1] = ox + (p.x or p[1]) * k
      flat[#flat + 1] = oy + (p.y or p[2]) * k
    end
    if close and #pts > 2 then
      flat[#flat + 1] = flat[1]
      flat[#flat + 1] = flat[2]
    end
    kit.polyline(flat, width, color)
  end
  line(m.path, math.max(len(4), w / 90), C.edge, true)
  line(m.path, math.max(len(2), w / 220), C.soft, true)
  if m.pit and #m.pit > 1 then line(m.pit, len(2), C.label, false) end
  -- where each sector starts (the start line first): a short red mark and its number
  for _, sc in ipairs(m.sectors or {}) do
    local sx, sy = ox + sc.x * k, oy + sc.y * k
    st.disc(sx, sy, px(5), C.accent)
    if labels then gfx.text(F.mono, 11, sx + px(7), sy + px(2), (sc.sector or 0) == 0 and "S/F" or ("S" .. tostring(sc.sector)), C.accent_hi) end
  end
  for _, car_ in ipairs(m.cars or {}) do
    local cx_, cy_ = ox + car_.x * k, oy + car_.y * k
    local r = car_.player and px(8) or px(6)
    local col = car_.player and C.accent_glow or car_.in_pits and C.label or C.info
    st.disc(cx_, cy_, r + 1, "#000000")
    st.disc(cx_, cy_, r, col)
    if labels and car_.pos then gfx.text(F.mono, 11, cx_ + r + px(2), cy_ - px(8), tostring(car_.pos), C.text) end
  end
  return true
end

local function map_page(page, ctx)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local cy = p.y + px(16)
  if #ctx.subtabs > 0 then
    local sx = p.x + math.max(px(110), big * 0.95)
    cy = frame.subtabs(ctx.subtabs, sx, p.y + px(16), p.x + p.w - px(20) - sx, p.x + big * 0.9, p.x + p.w - px(20)) + px(12)
  end
  local lw = (cls == "stacked") and 0 or math.min(px(420), p.w * 0.32)
  local mx, my, mw, mh = p.x + px(40), cy, p.w - px(80) - (lw > 0 and lw + px(20) or 0), p.y + p.h - cy - px(60)
  if cls == "stacked" then mh = math.floor(mh * 0.55) end
  st.screen(mx, my, mw, mh, px(8))
  local drawn = false
  if game.map then
    local ok, m = pcall(game.map)
    if ok and type(m) == "table" and m.path and #m.path >= 3 then
      drawn = M.draw_map(m, mx + px(20), my + px(40), mw - px(40), mh - px(60), true)
    end
  end
  if not drawn then
    local tr = game.track()
    if tr and tr.map then
      local m = math.min(mw, mh) - px(40)
      drawn = gfx.game_image(tr.map, mx + (mw - m) / 2, my + (mh - m) / 2, m, m)
    end
  end
  if not drawn then
    st.label(F.medium, px(16), mx, my, mw, mh, lang.t("map.none", "No map of this circuit."), C.dim, "center")
  end
  local tr = game.track()
  gfx.text(F.cond_b, px(20), mx + px(16), my + px(10), st.caps(tr and tr.name or ""), C.label)
  -- the order of the cars at the right
  if lw > 0 then
    local rows = {}
    for _, r in ipairs(game.standings()) do
      rows[#rows + 1] = { tostring(r.pos), r.name, (r.best or 0) > 0 and data.time(r.best) or "",
        color = r.player and C.text or r.in_pits and C.label or C.info, style = r.player and "me" or nil }
    end
    st.screen(p.x + p.w - px(40) - lw, cy, lw, mh, px(8))
    kit.table(p.x + p.w - px(28) - lw, cy + px(10), lw - px(24), mh - px(20),
      { { label = "P", w = px(36), font = "mono" }, { label = lang.t("col.driver", "Driver"), w = 0 }, { label = lang.t("col.best", "Best"), w = px(104), font = "mono" } },
      rows, { size = px(15), head_size = px(14) })
  end
  kit.leftovers(page, ctx.used, mx, p.y + p.h - px(46), p.w - px(80), px(30))
end

function M.draw(page, ctx, passive)
  if page.name == "TELEMETRY" then telemetry_page(page, ctx) else map_page(page, ctx) end
end

function M.input(ev, page)
  return kit.input(ev, page)
end

return M
