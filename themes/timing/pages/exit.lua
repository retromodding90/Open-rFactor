-- Timing Board's EXIT GAME page: the day's timing sheet (every session the board timed this run: the circuit, the
-- session, your laps and your best, the session's fastest lap and who drove it), then the game's own buttons: QUIT
-- again (the game's EXIT, which ends it), BACK, and the game's MORE CREDITS.
local X = { PAGES = { "EXIT GAME" } }

local st, W, chrome, timing, C, F
local scr

function X.init(env)
  st, W, chrome, timing = env.style, env.widgets, env.chrome, env.timing
  C, F = st.color, st.font
end

function X.resize(screen)
  scr = screen
end

local function px(v) return st.px(v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

function X.draw(page, body, under)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g = px(12)
  -- the title
  local title = lang.upper(lang.t("exit.title", "End of the day"))
  local ts = st.fit_size(F.head, st.fs(30), title, w0)
  gfx.text(F.head, ts, x0, y0, title, C.text)
  local y = y0 + st.line_h(F.head, ts) + g
  -- the buttons on the right: QUIT (the layer's EXIT), BACK, the page's own (MORE CREDITS)
  local quit, more = nil, {}
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_BUTTON_EXITGAME" then quit = c
    elseif not c.layer and (c.type == "button" or c.type == "toggle") then more[#more + 1] = c end
  end
  local narrow = scr.class == "stacked"
  local bw = narrow and w0 or math.floor(w0 * 0.3)
  local bx = narrow and x0 or (x0 + w0 - bw)
  local sheet_w = narrow and w0 or (w0 - bw - g)
  local bh = px(64)
  local by = narrow and (y0 + h0 - 3 * (bh + g)) or y
  if quit then
    W.button(quit, bx, by, bw, bh, { primary = true, big = true, size = 26, label = lang.upper(lang.t("exit.quit", "Quit the game")) })
    W.focus_first(quit.id)
    by = by + bh + g
  end
  W.own_button("exit.back", bx, by, bw, bh, lang.upper(lang.t("exit.back", "Back to the menus")), function()
    if page.escape and page.escape ~= "" then ui.enter(true) else ui.back() end
  end, { size = 20, big = true })
  by = by + bh + g
  for _, c in ipairs(more) do
    W.button(c, bx, by, bw, px(44), { size = 15 })
    by = by + px(44) + g
  end
  -- the game's credits (its lines, the series' after MORE CREDITS), scrolled by the theme in the room left
  local cr = nil
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_ANIMATION_CREDITS" then cr = c end
  end
  local room = (narrow and (y0 + h0 - 3 * (bh + g)) or (y0 + h0)) - by - g
  if cr and cr.lines and #cr.lines > 0 and room > px(120) and not narrow then
    st.tile(bx, by + g, bw, room)
    local cy0 = by + g + px(10)
    local ch = room - px(20)
    local fsz = st.fs(14)
    local lh = st.line_h(F.sans, fsz) + px(4)
    local total = 0
    for _, l in ipairs(cr.lines) do total = total + (l.kind == "picture" and math.min(l.h or 64, 120) * scr.s + px(8) or lh) end
    local off = (sys.time() * 30 * scr.s) % (total + ch)
    gfx.clip(bx + 1, cy0, bw - 2, ch)
    local ly = cy0 + ch - off
    for _, l in ipairs(cr.lines) do
      if l.kind == "picture" then
        local pw = math.min(bw - px(20), (l.w or 64) * scr.s)
        local ph = (l.h or 64) * pw / math.max(1, l.w or 64)
        ph = math.min(ph, 120 * scr.s)
        if ly + ph > cy0 and ly < cy0 + ch then gfx.game_image(l.picture, bx + (bw - pw) / 2, ly, pw, ph) end
        ly = ly + ph + px(8)
      else
        if ly + lh > cy0 and ly < cy0 + ch then
          local font = l.kind == "title" and F.head or l.kind == "subtitle" and F.mono_m or F.sans
          local col = l.kind == "title" and C.accent or l.kind == "subtitle" and C.muted or C.text
          gfx.text(font, fsz, bx + px(10), ly, gfx.fit(font, fsz, l.text or "", bw - px(20)), col, "center", bw - px(20))
        end
        ly = ly + lh
      end
    end
    gfx.unclip()
  end
  -- the day's sheet
  local sh = narrow and (y0 + h0 - 3 * (bh + g) - g - y) or (y0 + h0 - y)
  st.tile(x0, y, sheet_w, sh)
  local log = timing.day()
  local cols = {
    { lang.t("exit.track", "Circuit"), 0.28 },
    { lang.t("exit.session", "Session"), 0.18 },
    { lang.t("col.laps", "Laps"), 0.1, "right" },
    { lang.t("exit.yours", "Your best"), 0.16, "right" },
    { lang.t("exit.fastest", "Fastest"), 0.28, "right" },
  }
  local hs = st.fs(12)
  local hh = math.floor(st.line_h(F.mono, hs) + px(18))
  local cx = x0 + px(16)
  local iw = sheet_w - px(32)
  for _, c in ipairs(cols) do
    c.x, c.w = cx, iw * c[2]
    st.text_mid(F.mono, hs, cx, y, c.w - px(10), hh, lang.upper(c[1]), C.muted, c[3])
    cx = cx + c.w
  end
  gfx.rect(x0, y + hh - 1, sheet_w, 1, C.line)
  local ry = y + hh
  local fs = st.fs(15)
  local rh = math.floor(st.line_h(F.mono, fs) + px(16))
  if #log == 0 then
    st.text_mid(F.mono, st.fs(14), x0, ry + px(20), sheet_w, px(30), lang.upper(lang.t("exit.none", "No lap timed this run")), C.dim, "center")
  end
  local total = 0
  for i, e in ipairs(log) do
    if ry + rh > y + sh - rh then break end
    total = total + (e.laps or 0)
    local vals = {
      { lang.upper(e.track or ""), C.text, F.sans_s },
      { lang.upper(e.session or ""), C.muted, F.mono },
      { tostring(e.laps or 0), C.text, F.mono },
      { st.lap(e.best), C.pb, F.mono_s },
      { (e.fastest and (st.lap(e.fastest.t) .. "  " .. timing.short(e.fastest.who))) or "—", C.best, F.mono },
    }
    if i % 2 == 0 then gfx.rect(x0 + 1, ry, sheet_w - 2, rh, "#FFFFFF05") end
    for k, c in ipairs(cols) do
      st.text_mid(vals[k][3], fs, c.x, ry, c.w - px(10), rh, vals[k][1], vals[k][2], c[3])
    end
    gfx.rect(x0 + 1, ry + rh - 1, sheet_w - 2, 1, C.row)
    ry = ry + rh
  end
  -- the total
  local L = chrome.laps()
  local foot = string.format("%s %d   ·   %s %s", lang.upper(lang.t("exit.total", "Laps today")), total,
    lang.upper(lang.t("foot.best", "Best this run")), st.lap(L.best and L.best.t))
  st.text_mid(F.mono_m, st.fs(14), x0 + px(16), y + sh - rh, sheet_w - px(32), rh, foot, C.accent)
end

return X
