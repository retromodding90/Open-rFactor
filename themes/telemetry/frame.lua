-- Telemetry's frame (design E): the header (OPEN rFACTOR and its badge, the red lines, the page's title, the
-- session's line, the driver), the row of tabs, the machined panel the page lives in, and the footer's dashboard (the
-- way back on the left, the slanted keys, the round red button at the thumb). Every class of screen: the measures of
-- the 1600 x 900 design scaled by s; in very wide and three screens the interface keeps to the safe zone and the décor
-- (the lines, the hatch, the dashboard) goes on over the sides.
local frame = {}

local st, C, F
local scr
local buttons = {}   -- this frame's keys: {x, y, w, h, act, id, key}
local hover_i = nil
local pressed_i = nil
local passive = false -- drawing the page under a dialog: its keys neither pressed nor declared

function frame.init(style)
  st, C, F = style, style.color, style.font
end

function frame.resize(screen)
  scr = screen
end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end

function frame.begin()
  buttons = {}
end

-- A key of the frame: its rectangle, its action; with id, the page's widget it stands for (ui.region: a press there
-- reaches it, and themetest finds it).
local function key(x, y, w, h, act, id)
  if passive then return 0 end
  buttons[#buttons + 1] = { x = x, y = y, w = w, h = h, act = act or function() end, id = id }
  if id then ui.region(id, x, y, w, h) end
  return #buttons
end

function frame.passive(on)
  passive = on and true or false
end
frame.key = key

local function hot(i)
  return hover_i == i
end
frame.hot = hot

-- ---- the header ----

-- The header: returns its height. t = {title, sub (the session's line), driver}. In portrait: the brand and the driver
-- on the first line, the red line with the page's title under them.
function frame.header(t)
  local safe = scr.safe
  local x0, w0 = safe.x, safe.w
  local stacked = scr.class == "stacked"
  local ts = stacked and px(34) or px(46)
  local tx, ty = x0 + (stacked and px(20) or px(32)), px(18)
  local brand = "OPEN rFACTOR"
  local bw = gfx.text(F.title, ts, tx, ty - ts * 0.12, brand, C.text)
  -- the badge: rF1 on a red slanted plate
  local bs = px(18)
  local bx = tx + bw + px(12)
  local badge_w = gfx.measure(F.title, bs, "rF1") + px(20)
  local by, bh = ty + ts * 0.18, bs * 1.35
  gfx.poly({ bx + bh * 0.25, by, bx + badge_w + bh * 0.25, by, bx + badge_w - bh * 0.25, by + bh, bx - bh * 0.25, by + bh }, C.accent)
  gfx.text(F.title, bs, bx, by + (bh - bs * 1.3) / 2, "rF1", C.text, "center", badge_w)
  -- the red lines, from after the brand to the screen's right edge (the décor goes on)
  local lx = math.max(x0 + px(420), bx + badge_w + px(24))
  if stacked then lx = x0 end
  local ly = stacked and px(84) or px(40)
  gfx.rect(lx, ly, scr.w - lx, len(3), C.accent)
  gfx.rect(lx, ly + len(7), scr.w - lx, 1, C.accent_line)
  -- the driver, at the right
  local right = x0 + w0 - (stacked and px(16) or px(32))
  local dw = 0
  local name = t.driver or ""
  if name ~= "" then
    local ns = px(18)
    local iw = px(30)
    local maxw = stacked and (right - bx - badge_w - px(40)) or px(260)
    local nm = gfx.fit(F.semi, ns, name, math.max(px(40), maxw - iw - px(34)))
    local nw = gfx.measure(F.semi, ns, nm)
    dw = nw + iw + px(34)
    local dx = right - dw + px(12)
    local dy = px(18)
    gfx.rect(dx, dy, dw, px(32), C.bg)
    st.user_icon(dx + px(12), dy + 1, iw, C.dim)
    gfx.text(F.semi, ns, dx + px(12) + iw + px(10), dy + (px(30) - ns * 1.35) / 2, nm, C.text)
    if stacked then dw = 0 end
  end
  -- the page's title over the line, on the page's black
  local title = st.caps(t.title or "")
  local title_x0, title_x1 = scr.w, scr.w
  if title ~= "" then
    local tsz = px(26)
    local avail = stacked and (x0 + w0 - lx - px(48)) or (right - dw - lx - px(48))
    tsz = st.fit_size(F.cond_b, tsz, title, avail - px(36))
    local tw = gfx.measure(F.cond_b, math.max(11, tsz), title)
    if tw > avail - px(36) then title = gfx.fit(F.cond_b, tsz, title, avail - px(36)) tw = gfx.measure(F.cond_b, tsz, title) end
    local cx
    if stacked then
      cx = x0 + px(20)
    else
      cx = math.max(lx + px(40), math.min(x0 + px(760), right - dw - px(24) - tw - px(36)))
    end
    local cy = ly + len(4) - tsz * 0.68
    gfx.rect(cx, cy - px(2), tw + px(36), tsz * 1.3 + px(4), C.bg)
    gfx.text(F.cond_b, tsz, cx + px(18), cy, title, C.text)
    title_x0, title_x1 = cx, cx + tw + px(36)
  end
  -- the session's line (the track and the session), blue, above the line, left of the title
  if t.sub and t.sub ~= "" and not stacked then
    local ss = px(17)
    local sx = lx + px(50)
    local limit = math.min(right - dw - px(40), title_x0 - px(16))
    local sw = math.min(gfx.measure(F.semi, ss, t.sub), limit - sx - px(24))
    if sw > px(60) then
      gfx.rect(sx, px(4), sw + px(24), ss * 1.4, C.bg)
      gfx.text(F.semi, ss, sx + px(12), px(5), gfx.fit(F.semi, ss, t.sub, sw), C.info)
    end
  end
  return stacked and px(118) or px(96)
end

-- ---- the tabs ----

-- The row of tabs under the header: tabs = {{label, on, act, id, dis}}; an info key first when info is given.
-- Returns the row's bottom.
function frame.tabs(tabs, x, y, maxw, info)
  local h = px(40)
  local gap = px(6)
  local cx = x
  if info then
    local d = h
    local i = key(cx, y, d, d, info.act, info.id)
    st.disc(cx + d / 2, y + d / 2, d / 2, C.edge)
    st.disc(cx + d / 2, y + d / 2, d / 2 - 1, hot(i) and "#3F78DC" or C.info_top)
    gfx.gradient(cx + d * 0.25, y + d * 0.55, d * 0.5, d * 0.3, gfx.alpha(C.info_bot, 0), gfx.alpha(C.info_bot, 0.9), true)
    gfx.text(F.title, px(22), cx, y + (d - px(22) * 1.3) / 2, "i", C.text, "center", d)
    cx = cx + d + gap
  end
  local n = #tabs
  if n == 0 then return y + h end
  local avail = maxw - (cx - x) - px(4)
  local tw = math.min(px(200), (avail - gap * (n - 1)) / n)
  -- the labels' size: one size for the row, the longest fits
  local fs = px(20)
  for _, t in ipairs(tabs) do
    fs = math.min(fs, st.fit_size(F.cond_b, px(20), st.caps(t.label), tw - px(16)))
  end
  local rows = 1
  if tw < px(110) and scr.class == "stacked" then
    -- portrait: two rows of tabs
    rows = 2
    local per = math.ceil(n / 2)
    tw = (avail - gap * (per - 1)) / per
    fs = px(20)
    for _, t in ipairs(tabs) do fs = math.min(fs, st.fit_size(F.cond_b, px(20), st.caps(t.label), tw - px(12))) end
  end
  local per = math.ceil(n / rows)
  for k, t in ipairs(tabs) do
    local r = math.floor((k - 1) / per)
    local c = (k - 1) % per
    local tx = cx + c * (tw + gap)
    local ty = y + r * (h + gap)
    local i = key(tx, ty, tw, h, t.dis and function() end or t.act, (not t.dis) and t.id or nil)
    t.rect = { x = tx, y = ty, w = tw, h = h }
    if t.dis then
      gfx.gradient(tx, ty, tw, h, "#26292E", "#15171A", true)
      st.frame(tx, ty, tw, h, "#3A3F46")
    else
      st.tab(tx, ty, tw, h, t.on, hot(i))
    end
    st.label(F.cond_b, fs, tx + px(6), ty, tw - px(12), h, st.caps(t.label), t.dis and C.dark or t.on and C.text or C.text3, "center")
  end
  return y + rows * h + (rows - 1) * gap
end

-- The sub-tabs inside a panel (flat keys) and the red rule under them; returns the rule's bottom.
function frame.subtabs(tabs, x, y, maxw, rule_x0, rule_x1)
  local h = px(34)
  local gap = px(4)
  local n = #tabs
  if n == 0 then return y end
  local tw = math.min(px(190), (maxw - gap * (n - 1)) / n)
  local fs = px(18)
  for _, t in ipairs(tabs) do fs = math.min(fs, st.fit_size(F.cond_b, px(18), st.caps(t.label), tw - px(12))) end
  for k, t in ipairs(tabs) do
    local tx = x + (k - 1) * (tw + gap)
    local i = key(tx, y, tw, h, t.act, t.id)
    st.subtab(tx, y, tw, h, t.on, hot(i))
    st.label(F.cond_b, fs, tx + px(6), y, tw - px(12), h, st.caps(t.label), t.on and C.text or C.soft, "center")
  end
  if rule_x0 then gfx.rect(rule_x0, y + h + px(0), rule_x1 - rule_x0, len(2), C.accent) end
  return y + h + px(2)
end

-- ---- the footer ----

-- The dashboard's arc: an ellipse rising from below the screen (left -100, right 180 from the right edge, its top 100
-- above the bottom), in bands of its gradient, its bright rim.
local function dashboard()
  local x0 = scr.safe.x - px(100)
  local x1 = scr.safe.x + scr.safe.w - px(180)
  -- the décor goes on over the sides in very wide and three screens
  if scr.safe.x > 0 then x0 = -px(100) x1 = scr.w - px(180) end
  local cx = (x0 + x1) / 2
  local a = (x1 - x0) / 2
  local b = px(132)
  local top = scr.h - px(100)
  local cy = top + b
  local band = math.max(2, len(3))
  local prev = nil
  local pts_l, pts_r = {}, {}
  for yy = top, scr.h, band do
    local d = (cy - yy) / b
    if d < 0 then d = 0 end
    local hw = a * math.sqrt(math.max(0, 1 - d * d))
    local t = (yy - top) / (px(220) * 0.4)
    local col = st.mix(C.dash_top, C.dash_bot, math.min(1, t))
    gfx.rect(cx - hw, yy, hw * 2, band + 1, col)
    pts_l[#pts_l + 1] = { cx - hw, yy }
    pts_r[#pts_r + 1] = { cx + hw, yy }
  end
  -- the rim: 2 px along the arc
  for i = 1, #pts_l - 1 do
    gfx.line(pts_l[i][1], pts_l[i][2], pts_l[i + 1][1], pts_l[i + 1][2], len(2), C.dash_edge)
    gfx.line(pts_r[i][1], pts_r[i][2], pts_r[i + 1][1], pts_r[i + 1][2], len(2), C.dash_edge)
  end
  gfx.line(pts_l[1][1], top, pts_r[1][1], top, len(2), C.dash_edge)
end

-- The footer: f = {back = {label, act, id}, keys = {{label, act, id, dis, on}}, go = {label, act, id, dis, wide}}.
-- Returns the footer's top (the panel ends above it).
function frame.footer(f)
  local safe = scr.safe
  local x0, w0 = safe.x, safe.w
  local stacked = scr.class == "stacked"
  local fh = px(136)
  local top = scr.h - fh
  dashboard()
  -- the round button (or the wide CONTINUE key) at the right
  local go_w = 0
  if f.go then
    local g = f.go
    if g.wide then
      local gw, gh = math.min(px(300), w0 * 0.3), px(70)
      local gx, gy = x0 + w0 - px(30) - gw, scr.h - px(30) - gh
      local i = key(gx, gy, gw, gh, g.dis and function() end or g.act, (not g.dis) and g.id or nil)
      st.metal(gx, gy, gw, gh, hot(i), false, px(8))
      if not g.dis then st.frame(gx, gy, gw, gh, hot(i) and C.accent_hi or C.edge2) end
      local label = st.caps(g.label)
      local ls = st.fit_size(F.cond_x, px(26), label, gw - px(60))
      local lw = gfx.measure(F.cond_x, ls, label)
      local lx = gx + (gw - lw - ls * 0.8) / 2
      st.label(F.cond_x, ls, lx, gy, lw + 2, gh, label, g.dis and C.dark or C.text)
      st.arrow(lx + lw + ls * 0.3, gy + gh / 2 - ls * 0.3, ls * 0.6, g.dis and C.dark or C.text)
      go_w = gw + px(30)
    else
      local r = px(58)
      local cxr = x0 + w0 - px(44) - r
      local cyr = scr.h - px(18) - r
      local i = key(cxr - r, cyr - r, 2 * r, 2 * r, g.dis and function() end or g.act, (not g.dis) and g.id or nil)
      st.round_button(cxr, cyr, r, hot(i), g.dis)
      local label = st.caps(g.label)
      local ls = st.fit_size(F.cond_x, px(20), label, r * 1.6)
      st.label(F.cond_x, ls, cxr - r, cyr - r, 2 * r, 2 * r, label, g.dis and C.dim or C.text, "center")
      go_w = 2 * r + px(44) + px(10)
    end
  end
  -- the program's version, small, at the bottom left
  if f.version and f.version ~= "" then
    gfx.text(F.mono, px(11), x0 + px(12), scr.h - px(16), f.version, C.dark)
  end
  -- the way back at the left
  local back_w = 0
  if f.back then
    local b = f.back
    local label = st.caps(b.label)
    local bs = px(22)
    local maxw = stacked and w0 * 0.3 or px(330)
    bs = st.fit_size(F.cond_b, bs, label, maxw)
    local bw = gfx.measure(F.cond_b, bs, label) + px(16)
    local bx, by = x0 + px(40) - px(8), scr.h - px(26) - bs * 1.5
    local i = key(bx, by, bw, bs * 1.5, b.act, b.id)
    if hot(i) then gfx.rect(bx, by, bw, bs * 1.5, "#FFFFFF10") end
    st.label(F.cond_b, bs, bx + px(8), by, bw - px(16), bs * 1.5, label, hot(i) and C.text or C.text3)
    back_w = bw + px(40)
  end
  -- the slanted keys between them
  local keys = f.keys or {}
  local n = #keys
  if n > 0 then
    local kx0 = x0 + math.max(px(420), back_w + px(16))
    if scr.class == "compact" then kx0 = x0 + back_w + px(8) end
    local kx1 = x0 + w0 - go_w - px(12)
    local kh = px(56)
    local ky = scr.h - px(34) - kh
    local gap = px(4)
    if stacked then
      -- portrait: the keys over the way back and the round button, across the width
      kx0, kx1 = x0 + px(12), x0 + w0 - px(12)
      ky = scr.h - px(150) - kh
    end
    local kw = math.min(px(170), (kx1 - kx0 - gap * (n - 1)) / n)
    local rowsn = 1
    if stacked and kw < px(120) then
      rowsn = 2
      local per = math.ceil(n / 2)
      kw = math.min(px(200), (kx1 - kx0 - gap * (per - 1)) / per)
      ky = scr.h - px(150) - kh * 2 - gap
    end
    local per = math.ceil(n / rowsn)
    local fs = px(20)
    for _, k in ipairs(keys) do fs = math.min(fs, st.fit_size(F.cond_b, px(20), st.caps(k.label), kw * 0.78)) end
    for k, kk in ipairs(keys) do
      local r = math.floor((k - 1) / per)
      local c = (k - 1) % per
      local x = kx0 + c * (kw + gap)
      local y = ky + r * (kh + gap)
      local i = key(x, y, kw, kh, kk.dis and function() end or kk.act, (not kk.dis) and kk.id or nil)
      st.slant(x, y, kw, kh, hot(i), kk.on, kk.dis)
      st.label(F.cond_b, fs, x + kw * 0.06, y, kw * 0.86, kh, st.caps(kk.label), kk.dis and C.dim or C.text, "center")
    end
    if stacked then top = ky - px(12) end
  end
  return top
end

-- ---- input of the frame's keys ----

function frame.at(x, y)
  for i = #buttons, 1, -1 do
    local b = buttons[i]
    if x >= b.x and y >= b.y and x < b.x + b.w and y < b.y + b.h then return i, b end
  end
end

function frame.input(ev)
  if ev.type == "move" then
    hover_i = frame.at(ev.x, ev.y)
    return false
  end
  if ev.type == "down" and ev.button == "left" then
    local i, b = frame.at(ev.x, ev.y)
    if b then
      pressed_i = i
      b.act()
      return true
    end
  end
  return false
end

function frame.buttons()
  return buttons
end

return frame
