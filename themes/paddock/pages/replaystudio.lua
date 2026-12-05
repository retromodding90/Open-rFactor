-- Paddock's replay studio (REPLAY STUDIO PAGE, RPLAY STUDIO 2, REPLAY STUDIO MAXIMIZED): the replay's picture large,
-- the watched car's numbers beside it, the transport's buttons as the broadcast's controls (drawn signs), the page's
-- tabs, its clip and bookmark tools, Save, and the timeline across the bottom. Every widget is the game's own.
local R = {}

local st, C, F, W, B, chrome, studio
local scr
local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

function R.init(style, widgets, broadcast, chrome_, studio_)
  st, W, B, chrome, studio = style, widgets, broadcast, chrome_, studio_
  C, F = style.color, style.font
end

function R.resize(screen)
  scr = screen
end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

-- The transport's buttons (no caption: the game draws their signs), in their order.
local TRANSPORT = { "APP_BUTTON_RF_TOSTART", "APP_BUTTON_RF_RR", "APP_BUTTON_RF_PLAYBACKWARD", "APP_BUTTON_RF_SLOWBACK", "APP_BUTTON_RF_PAUSE",
                    "APP_BUTTON_RF_SLOWFWD", "APP_BUTTON_RF_PLAY", "APP_BUTTON_RF_FF", "APP_BUTTON_RF_TOEND" }

-- A transport sign in a box: triangles and bars.
local function sign(kind, cx, cy, s, col)
  local function tri(x, dir)
    if dir > 0 then gfx.poly({ x, cy - s, x + s * 1.2, cy, x, cy + s }, col)
    else gfx.poly({ x + s * 1.2, cy - s, x, cy, x + s * 1.2, cy + s }, col) end
  end
  local function bar(x) gfx.rect(x, cy - s, s * 0.35, 2 * s, col) end
  local function slow(x, dir)
    -- an outlined triangle: slow motion
    tri(x, dir)
    local k = 0.45
    if dir > 0 then gfx.poly({ x + s * 0.25, cy - s * k, x + s * 0.25 + s * 1.2 * k, cy, x + s * 0.25, cy + s * k }, C.surface)
    else gfx.poly({ x + s * 0.95, cy - s * k, x + s * 0.95 - s * 1.2 * k, cy, x + s * 0.95, cy + s * k }, C.surface) end
  end
  if kind == "APP_BUTTON_RF_TOSTART" then bar(cx - s * 1.3); tri(cx - s * 0.9, -1); tri(cx + s * 0.1, -1)
  elseif kind == "APP_BUTTON_RF_RR" then tri(cx - s * 1.2, -1); tri(cx, -1)
  elseif kind == "APP_BUTTON_RF_PLAYBACKWARD" then tri(cx - s * 0.6, -1)
  elseif kind == "APP_BUTTON_RF_SLOWBACK" then slow(cx - s * 0.6, -1)
  elseif kind == "APP_BUTTON_RF_PAUSE" then bar(cx - s * 0.6); bar(cx + s * 0.25)
  elseif kind == "APP_BUTTON_RF_SLOWFWD" then slow(cx - s * 0.6, 1)
  elseif kind == "APP_BUTTON_RF_PLAY" then tri(cx - s * 0.6, 1)
  elseif kind == "APP_BUTTON_RF_FF" then tri(cx - s * 1.2, 1); tri(cx, 1)
  elseif kind == "APP_BUTTON_RF_TOEND" then tri(cx - s * 1.3, 1); tri(cx - s * 0.3, 1); bar(cx + s * 0.95)
  end
end

function R.draw(page, body, consumed)
  local narrow = scr.class == "stacked"
  local pad = sz(narrow and 16 or (scr.class == "compact" and 24 or 40))
  local x, y, w, h = body.x + pad, body.y + sz(20), body.w - 2 * pad, body.h - sz(36)
  local by_kind = {}
  local view, timelines, texts, back = nil, {}, {}, nil
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] then
      by_kind[c.kind] = by_kind[c.kind] or c
      if c.type == "view" then view = c; consumed[c.id] = true end
      if c.type == "timeline" then timelines[#timelines + 1] = c; consumed[c.id] = true end
      if c.type == "picture" or c.type == "video" then consumed[c.id] = true end
      if c.type == "button" and c.codes and c.codes[1] and c.y < 30 then back = c; consumed[c.id] = true end
    end
  end
  -- the bottom: the timeline across the page
  local th = sz(84)
  local ty = y + h - th
  st.card(x, ty, w, th, sz(12), C.surface, C.line)
  for _, c in ipairs(timelines) do W.timeline(c, x + sz(12), ty + sz(8), w - sz(24), th - sz(16)) end
  h = h - th - sz(14)
  -- the heading: the page's tabs (EDIT | BOOKMARKS), Back at the right
  local tabs_m = studio.classify(page, consumed, { no_actions = true })
  local hy = y
  local hh = sz(44)
  local gx = x
  for _, g in ipairs(tabs_m.tabs) do
    gx = gx + studio.tabs(g, gx, hy, w * 0.6, hh, px(14)) + sz(12)
    for _, it in ipairs(g.items) do if it.c then consumed[it.c.id] = true end end
  end
  if back then
    local label = trim(W.label(back))
    local bw = gfx.measure(F.semi, px(14), label) + sz(36)
    W.button(back, x + w - bw, hy, bw, hh, { label = label, size = px(14), ghost = true })
  end
  y = y + hh + sz(14)
  h = h - hh - sz(14)
  -- the left: the watched car's numbers (the page's texts of the replay)
  local tw = (not narrow and view and w > sz(900)) and sz(260) or 0
  if tw > 0 then
    st.card(x, y, tw, h, sz(12), C.surface, C.line)
    local ly = y + sz(16)
    local ls = px(14)
    gfx.text(F.bold, px(12), x + sz(16), ly, lang.upper(lang.t("replay", "Replay")), C.muted)
    ly = ly + st.lh(F.bold, px(12)) + sz(10)
    for _, c in ipairs(page.controls) do
      if not consumed[c.id] and c.type == "text" and c.x < 180 then
        local t = trim(W.label(c))
        if t ~= "" and ly + st.lh(F.medium, ls) < y + h - sz(10) then
          gfx.text(c.kind == "GENERIC_TEXT_ALIGN_LEFT" and F.semi or F.medium, ls, x + sz(16) + (c.x > 20 and sz(10) or 0), ly, gfx.fit(F.medium, ls, t, tw - sz(32)), C.ink)
          ly = ly + st.lh(F.medium, ls) + sz(6)
        end
        consumed[c.id] = true
      end
    end
    x = x + tw + sz(20)
    w = w - tw - sz(20)
  end
  -- the picture
  local bar_h = sz(56)
  local tools_h = sz(44)
  local vh = h - bar_h - tools_h - sz(28)
  local vw = math.min(w, vh * 16 / 9)
  vh = vw * 9 / 16
  local vx = x + (w - vw) / 2
  st.round(vx, y, vw, vh, sz(10), C.dark)
  if view then gfx.view(vx, y, vw, vh) end
  local mini = by_kind.APP_BUTTON_REPLAYMINIMIZE
  if mini and not consumed[mini.id] then
    local label = trim(W.label(mini))
    local bw = gfx.measure(F.semi, px(13), label) + sz(24)
    W.button(mini, vx + sz(10), y + sz(10), bw, sz(32), { label = label, size = px(13), dark = true })
    consumed[mini.id] = true
  end
  -- the REPLAY bug
  local word = lang.upper(lang.t("replay", "Replay"))
  local lw = gfx.measure(F.bold, px(12), word) + sz(30)
  st.round(vx + vw - lw - sz(10), y + sz(10), lw, sz(26), sz(5), gfx.alpha(C.dark, 0.85))
  st.circle(vx + vw - lw - sz(10) + sz(13), y + sz(23), sz(4), C.slow)
  st.text_in(F.bold, px(12), vx + vw - lw - sz(10) + sz(22), y + sz(10), lw - sz(26), sz(26), word, C.on_dark)
  -- the transport's bar: the time at the left, the signs in the middle, Save at the right
  local cy = y + vh + sz(14)
  local n = 0
  for _, k in ipairs(TRANSPORT) do if by_kind[k] and not consumed[by_kind[k].id] then n = n + 1 end end
  local bs = bar_h
  local tx0 = x + (w - n * (bs + sz(6))) / 2
  local tx = tx0
  for _, k in ipairs(TRANSPORT) do
    local c = by_kind[k]
    if c and not consumed[c.id] then
      local play = k == "APP_BUTTON_RF_PLAY" or k == "APP_BUTTON_RF_PAUSE"
      W.button(c, tx, cy, bs, bs, { label = "", primary = play })
      sign(k, tx + bs / 2, cy + bs / 2, bs * 0.17, play and C.on_dark or C.ink)
      consumed[c.id] = true
      tx = tx + bs + sz(6)
    end
  end
  local time = by_kind.APP_TEXT_RF_REPLAYTIME
  if time and not consumed[time.id] then
    st.tabular(F.semi, px(15), x, cy + (bs - st.lh(F.semi, px(15))) / 2, trim(W.label(time)), C.ink)
    consumed[time.id] = true
  end
  -- the tools: every other button of the page in a row under the bar (clip, bookmarks, save)
  local tools = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and (c.type == "button" or c.type == "toggle") then tools[#tools + 1] = c end
  end
  table.sort(tools, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  local ty2 = cy + bs + sz(14)
  local avail = w
  local per = math.max(1, #tools)
  local bw = math.min(sz(170), (avail - sz(8) * (per - 1)) / per)
  local rows = 1
  if bw < sz(96) and #tools > 1 then
    rows = 2
    per = math.ceil(#tools / 2)
    bw = (avail - sz(8) * (per - 1)) / per
  end
  local rowh = rows == 2 and (tools_h - sz(4)) / 2 or tools_h
  for i, c in ipairs(tools) do
    local col = (i - 1) % per
    local row = math.floor((i - 1) / per)
    local label = studio.tool_label(c)
    W.button(c, x + col * (bw + sz(8)), ty2 + row * (rowh + sz(4)), bw, rowh, { label = label, size = px(13), primary = studio.PRIMARY[c.kind] })
    consumed[c.id] = true
  end
  -- what is left (the other widgets of a studio's page: its export settings' spinners...) in the studio's cards below
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type == "text" then consumed[c.id] = true end
  end
  local left = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and W.interactive(c) then left[#left + 1] = c end
  end
  if #left > 0 then
    local lx = x
    for _, c in ipairs(left) do
      W.control(c, lx, body.y + body.h - sz(52), sz(200), sz(32), { size = px(13) })
      lx = lx + sz(208)
    end
  end
end

return R
