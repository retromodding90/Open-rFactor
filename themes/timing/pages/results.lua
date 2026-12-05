-- Timing Board's results (the POST RACE MONITOR page): the podium's three tiles, the classification as the board's
-- table (each driver's laps, best lap, gap, his ideal lap from the sectors the board kept), the replay's view with who
-- it follows, the chat, and ACCEPT in amber. The buttons are the page's own (ui.press).
local R = { PAGES = { "POST RACE MONITOR" } }

local st, W, chrome, timing, C, F
local scr

function R.init(env)
  st, W, chrome, timing = env.style, env.widgets, env.chrome, env.timing
  C, F = st.color, st.font
end

function R.resize(screen)
  scr = screen
end

function R.full(page)
  return true
end

local function px(v) return st.px(v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end
local function txt(c) return c and trim(W.label_of(c)) or "" end

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

local function title_of(page)
  for _, c in ipairs(page.controls) do
    if c.type == "text" and c.h >= 25 and c.y < 60 and txt(c) ~= "" then return txt(c) end
  end
  return lang.t("res.title", "Race results")
end

-- One of the podium's tiles.
local function podium(r, i, x, y, w, h)
  local cols = { C.accent, C.text, C.muted }
  st.tile(x, y, w, h, i == 1 and C.me or C.panel, i == 1 and C.accent or C.line)
  local pad = px(16)
  gfx.text(F.head, st.fs(44), x + pad, y + (h - st.line_h(F.head, st.fs(44))) / 2, tostring(i), cols[i])
  local nx = x + pad + px(60)
  local nw = w - (nx - x) - pad
  local name = lang.upper(r.name or "")
  local ns = st.fit_size(F.head, st.fs(24), name, nw)
  gfx.text(F.head, ns, nx, y + pad, name, r.player and C.accent or C.text)
  local line = (r.team and r.team ~= "" and (r.team .. "  ·  ") or "") .. lang.t("col.best", "Best") .. " " .. st.lap(r.best)
  gfx.text(F.mono, st.fs(13), nx, y + h - pad - st.line_h(F.mono, st.fs(13)), gfx.fit(F.mono, st.fs(13), line, nw), C.muted)
end

local scroll = 0

local function table_(page, x, y, w, h)
  st.tile(x, y, w, h)
  local rows = timing.standings()
  local cols = {
    { k = "pos", l = "P", w = 50 },
    { k = "name", l = lang.t("col.driver", "Driver"), w = 0 },
    { k = "team", l = lang.t("col.team", "Team"), w = 200, hide = scr.class == "compact" or scr.class == "stacked" },
    { k = "laps", l = lang.t("col.laps", "Laps"), w = 70, a = "right" },
    { k = "best", l = lang.t("col.best", "Best"), w = 120, a = "right" },
    { k = "ideal", l = lang.t("col.ideal", "Ideal"), w = 120, a = "right", hide = scr.class == "stacked" },
    { k = "gap", l = lang.t("col.gap", "Gap"), w = 110, a = "right" },
  }
  local shown, fixed = {}, 0
  for _, c in ipairs(cols) do
    if not c.hide then
      shown[#shown + 1] = c
      fixed = fixed + px(c.w)
    end
  end
  local hs = st.fs(12)
  local hh = math.floor(st.line_h(F.mono, hs) + px(18))
  local cx = x + px(16)
  for _, c in ipairs(shown) do
    c.pw = c.w == 0 and math.max(px(140), w - fixed - px(32)) or px(c.w)
    c.x = cx
    st.text_mid(F.mono, hs, cx, y, c.pw - px(10), hh, lang.upper(c.l), C.muted, c.a)
    cx = cx + c.pw
  end
  gfx.rect(x, y + hh - 1, w, 1, C.line)
  local top = y + hh
  local grid = by_kind(page, "APP_UNIQUE_SELBOX_POSTRACEGRID")
  if #rows == 0 then
    st.text_mid(F.mono, st.fs(14), x, top + px(20), w, px(30), lang.upper(lang.t("mon.nosession", "No session running")), C.dim, "center")
    return
  end
  local fs = st.fs(15)
  local rh = math.floor(math.max(st.line_h(F.mono, fs) + px(8), math.min(px(40), (y + h - top) / #rows)))
  local vis = math.max(1, math.floor((y + h - top) / rh))
  scroll = math.max(0, math.min(scroll, #rows - vis))
  local best = timing.best()
  gfx.clip(x + 1, top, w - 2, y + h - top - 1)
  for i = scroll + 1, math.min(#rows, scroll + vis) do
    local r = rows[i]
    local ry = top + (i - scroll - 1) * rh
    if r.player then
      gfx.rect(x + 1, ry, w - 2, rh, C.me)
      gfx.rect(x + 1, ry, math.max(3, px(4)), rh, C.accent)
    end
    gfx.rect(x + 1, ry + rh - 1, w - 2, 1, C.row)
    local kept = timing.car(r.name) or { bs = {} }
    for _, c in ipairs(shown) do
      local v, col, font = "", C.text, F.mono
      if c.k == "pos" then v = tostring(r.pos or i) font = F.mono_s
      elseif c.k == "name" then v = r.name or "" col = r.player and C.accent or C.text font = F.sans_s
      elseif c.k == "team" then v = r.team or "" col = C.muted font = F.sans
      elseif c.k == "laps" then v = tostring(r.laps or 0) col = C.muted
      elseif c.k == "best" then
        v = st.lap(r.best)
        col = (best.lap and r.best and math.abs(r.best - best.lap.t) < 0.0005) and C.best or C.text
        font = F.mono_s
      elseif c.k == "ideal" then
        local a, b, d = kept.bs[1], kept.bs[2], kept.bs[3]
        v = (a and b and d) and st.lap(a + b + d) or "—"
        col = C.cyan
      elseif c.k == "gap" and (r.status or 0) >= 2 then
        v = (r.status == 3) and lang.t("mon.dq", "DQ") or lang.t("mon.dnf", "DNF")
        col = C.bad
      elseif c.k == "gap" then
        if i == 1 then v = "—"
        elseif (r.laps_down or 0) > 0 then v = string.format("+%d %s", r.laps_down, lang.t("mon.lap", "L"))
        else v = (r.gap and r.gap > 0) and string.format("+%.3f", r.gap) or "—" end
        col = C.muted
      end
      st.text_mid(font, fs, c.x, ry, c.pw - px(10), rh, v, col, c.a)
    end
  end
  gfx.unclip()
  if grid then
    W.declare(grid, x, top, w, y + h - top, function(ev)
      if ev and ev.y then
        local row = scroll + math.floor((ev.y - top) / rh) + 1
        if row >= 1 and row <= #rows then game.watch(row) end
      end
    end, "table", { wheel = function(dir) scroll = math.max(0, math.min(#rows - vis, scroll - dir)) end })
  end
end

function R.draw(page, body, under)
  local safe = scr.safe
  local x0, w0 = safe.x + px(28), safe.w - px(56)
  local y0 = px(20)
  local g = px(12)
  local bottom = scr.h - px(20)
  -- the bar: the title, the session and its clock, the track, the layer's LEAVE TRACK
  local hb = px(64)
  st.tile(x0, y0, w0, hb)
  local title = lang.upper(title_of(page))
  local track = ""
  for _, c in ipairs(page.controls) do if c.kind == "APP_TEXTVALUE_CURRENTTRACK" then track = txt(c) end end
  local sess = txt(by_kind(page, "APP_TEXTVALUE_CURRENTSESSION"))
  local clock = txt(by_kind(page, "APP_TEXTVALUE_CURRENTSESSIONTIME"))
  local quit = nil
  for _, c in ipairs(page.controls) do if c.kind == "APP_BUTTON_BACKTOMAIN" then quit = c end end
  local qw = quit and math.min(w0 * 0.25, gfx.measure(F.head_s, st.fs(15), lang.upper(txt(quit))) + px(40)) or 0
  local tw = w0 - qw - px(40)
  local ts = st.fit_size(F.head, st.fs(28), title, tw * 0.55)
  gfx.text(F.head, ts, x0 + px(16), y0 + (hb - st.line_h(F.head, ts)) / 2, title, C.text)
  local info = lang.upper(table.concat({ track, sess, clock }, "  ·  "))
  local is = st.fs(14)
  gfx.text(F.mono_m, is, x0 + px(16) + tw * 0.55 + px(20), y0 + (hb - st.line_h(F.mono_m, is)) / 2,
    gfx.fit(F.mono_m, is, info, tw * 0.45 - px(20)), C.accent)
  if quit then W.button(quit, x0 + w0 - qw - px(10), y0 + px(12), qw, hb - px(24), { size = 15, label = lang.upper(txt(quit)) }) end
  local y = y0 + hb + g
  -- the podium
  local rows = timing.standings()
  local ph = px(96)
  if #rows >= 1 and scr.class ~= "stacked" then
    local n = math.min(3, #rows)
    local pw = (w0 - (n - 1) * g) / 3
    for i = 1, n do podium(rows[i], i, x0 + (i - 1) * (pw + g), y, pw, ph) end
    y = y + ph + g
  end
  -- the table and the right column (the replay's view, the chat, ACCEPT)
  local accept = by_kind(page, "APP_BUTTON_POSTRACENAVIGATION")
  local stacked = scr.class == "stacked"
  local rw = stacked and w0 or math.floor(w0 * (scr.class == "compact" and 0.4 or 0.34))
  local lw = stacked and w0 or (w0 - rw - g)
  local rx = stacked and x0 or (x0 + lw + g)
  local ah = px(58)
  if stacked then
    local vh = math.floor(w0 * 9 / 16)
    local tabh = bottom - y - vh - ah - 3 * g - px(150)
    table_(page, x0, y, w0, tabh)
    y = y + tabh + g
    rx = x0
    rw = w0
    -- (the view and the chat under the table)
    local view_y = y
    gfx.rect(rx, view_y, rw, vh, "#000000")
    gfx.view(rx, view_y, rw, vh)
    y = view_y + vh + g
  else
    table_(page, x0, y, lw, bottom - y)
    local vh = math.floor(rw * 9 / 16)
    gfx.rect(rx, y, rw, vh, "#000000")
    gfx.view(rx, y, rw, vh)
    st.frame(rx, y, rw, vh, C.line)
    y = y + vh + g
  end
  local who = by_kind(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  if who then
    local label = lang.upper(txt(who)) .. " " .. txt(by_kind(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER"))
    W.button(who, rx, y, rw, px(36), { label = label, size = 13, align = "left" })
    y = y + px(36) + g
  end
  -- the chat: its list, its line, its auto scroll
  local chat = by_kind(page, "APP_SELBOX_MULTIPLAYERCHAT")
  local input = by_kind(page, "TEXTINPUT_MULTI_CHATINPUT")
  local auto = by_kind(page, "APP_TOGGLEAUTOSCROLLCHATBOX")
  local more = {}
  for _, c in ipairs(page.controls) do
    if not c.layer and c.type == "button" and c ~= accept and c ~= who and c.targets and #c.targets > 0 then more[#more + 1] = c end
  end
  local ch = bottom - ah - g - y - (#more > 0 and (px(34) + g) or 0)
  if ch > px(60) then
    st.tile(rx, y, rw, ch)
    local hb2 = px(30)
    st.label(rx + px(12), y + px(8), lang.t("res.chat", "Chat"), 12)
    if auto then W.button(auto, rx + rw - px(130), y + px(4), px(124), hb2 - px(8), { size = 12 }) end
    local ih = input and px(30) or 0
    if chat then W.list(chat, rx + px(6), y + hb2, rw - px(12), ch - hb2 - ih - px(12), { size = 13, mono = true }) end
    if input then W.textbox(input, rx + px(6), y + ch - ih - px(6), rw - px(12), ih, { size = 13 }) end
  else
    if auto then W.button(auto, rx, y, rw, px(30), { size = 12 }) end
  end
  if accept then
    W.button(accept, rx, bottom - ah, rw, ah, { primary = true, big = true, size = 24, label = lang.upper(txt(accept)) })
    W.focus_first(accept.id)
  end
  -- the page's other buttons (the chat's pages): over ACCEPT
  if #more > 0 then
    local bw = (rw - (#more - 1) * px(6)) / #more
    for i, c in ipairs(more) do
      W.button(c, rx + (i - 1) * (bw + px(6)), bottom - ah - g - px(34), bw, px(30), { size = 12 })
    end
  end
end

return R
