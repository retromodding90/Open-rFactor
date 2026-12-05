-- Telemetry's circuit pages: the circuit's card at the right (its name, its picture and its map from the game's files,
-- its description as the game gives it) beside the page's own lists and settings (the circuits' tree, the session's
-- options and weather, the opponents' filter), the round button loading the circuit.
local M = { pages = { "SELECTCIRCUITPAGE", "CIRCUIT INFORMATION", "OPPONENT INFORMATION", "CIRCUIT_WEATHER", "CIRCUIT_WEATHER_QUAL",
  "CIRCUIT_WEATHER_WARMUP", "CICUIT_WEATHER_RACE", "TRACK INFORMATION", "HOST_CIRCUIT_SELECT", "HOST_CIRCUIT_SELECT_IRC" } }
local st, generic, frame, data, kit, C, F
local scr

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
end

function M.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

local function card(page, ctx, x, y, w, h)
  st.screen(x, y, w, h, px(8))
  local pad = px(16)
  local tr = game.track() or {}
  local name = tr.name or ""
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_TEXTVALUE_CURRENTTRACK" and not c.layer then
      local t = trim(generic.label_of(c))
      if t ~= "" then name = t end
      ctx.used[c.id] = true
    end
  end
  gfx.text(F.cond_b, px(14), x + pad, y + px(10), st.caps(lang.t("circuit.card", "Circuit")), C.label)
  local nm = st.caps(name)
  local ns = st.fit_size(F.cond_x, px(32), nm, w - 2 * pad)
  gfx.text(F.cond_x, ns, x + pad, y + px(28), nm, C.text)
  local _, nh = gfx.measure(F.cond_x, ns, "Ag")
  local cy = y + px(34) + nh
  -- the description (the page's list of the track's lines), else its picture and its map
  local desc
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_SELBOX_TRACKDESCRIPTION" then desc = c end
  end
  -- the page's own pictures of the circuit are the card's (drawn once)
  for _, c in ipairs(page.controls) do
    if c.type == "picture" and not c.layer then
      for _, im in ipairs(c.images or {}) do
        if im.file then ctx.used[c.id] = true end
      end
    end
  end
  local pic_h = math.floor((y + h - cy) * (desc and 0.5 or 0.9))
  local drawn = false
  if pic_h > px(60) then
    local pw = w - 2 * pad
    if tr.map then
      local m = math.min(pw, pic_h)
      local mx = x + pad + (pw - m) / 2
      drawn = gfx.game_image(tr.map, mx, cy + (pic_h - m) / 2, m, m) or drawn
    end
    if drawn then cy = cy + pic_h + px(10) end
  end
  if desc then
    ctx.used[desc.id] = true
    -- its heading goes with it
    for _, c in ipairs(page.controls) do
      if c.type == "text" and c.y < desc.y and c.y > desc.y - 30 and c.x < desc.x + desc.w and c.x + c.w > desc.x then ctx.used[c.id] = true end
    end
    local rows = ui.rows(desc.id)
    local fs = px(15)
    -- the lines that fit, from the list's place (the wheel scrolls it: ui.first, no row followed)
    local fit = math.max(1, math.floor((y + h - pad - cy - fs * 1.5) / (fs * 1.55)) + 1)
    local first = ui.first(desc.id, fit, 1)
    for i = first, #rows do
      local r = rows[i]
      if cy + fs * 1.5 > y + h - pad then break end
      local t = r.text or ""
      local k, v = t:match("^([^:]+):%s*(.*)$")
      if k then
        local kw = gfx.text(F.semi, fs, x + pad, cy, k, C.label)
        local f = st.mono_font(v, F.medium)
        gfx.text(f, fs, x + w - pad, cy, gfx.fit(f, fs, v, w - 2 * pad - kw - px(12)), C.text, "right")
      else
        gfx.text(F.medium, fs, x + pad, cy, gfx.fit(F.medium, fs, t, w - 2 * pad), C.text2)
      end
      cy = cy + fs * 1.55
    end
    -- the list keeps its region (a press does what the game's does)
    kit.region(desc.id, x, y, w, h)
  end
end

function M.draw(page, ctx, passive)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local cy = p.y + px(16)
  if #ctx.subtabs > 0 then
    local sx = p.x + math.max(px(110), big * 0.95)
    cy = frame.subtabs(ctx.subtabs, sx, p.y + px(16), p.x + p.w - px(20) - sx, p.x + big * 0.9, p.x + p.w - px(20)) + px(12)
  end
  local side = (cls == "stacked") and 0 or math.min(px(520), p.w * (cls == "compact" and 0.4 or 0.34))
  if side > 0 then
    card(page, ctx, p.x + p.w - px(20) - side, cy, side, p.y + p.h - cy - px(16))
  else
    local chh = math.floor((p.y + p.h - cy) * 0.36)
    card(page, ctx, p.x + px(16), cy, p.w - px(32), chh)
    cy = cy + chh + px(10)
  end
  local inner = { x = p.x + px(30), y = cy, w = p.w - px(50) - (side > 0 and side + px(20) or 0), h = p.y + p.h - cy - px(14) }
  _G.generic_body(page, ctx.used, inner, passive, 1.8 * scr.s, 1.5)
end

function M.input(ev, page)
  return kit.input(ev, page)
end

return M
