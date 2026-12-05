-- Telemetry's way out (EXIT GAME): the credits the game scrolls (its lines: titles, names, pictures of the menu's
-- files) rolling up a data screen, the key to the series' credits, the round red button that quits.
local M = { pages = { "EXIT GAME" } }
local st, generic, frame, data, kit, C, F
local scr
local t0 = nil
local last_mod = nil

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
end

function M.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

local function credits(c, x, y, w, h)
  st.screen(x, y, w, h, px(8))
  local lines = c and c.lines or {}
  if #lines == 0 then return end
  if c.mod ~= last_mod then t0, last_mod = sys.time(), c.mod end
  t0 = t0 or sys.time()
  -- the lines' heights, then the roll: from under the box to over it, again and again
  local hs = {}
  local total = 0
  for i, l in ipairs(lines) do
    local lh
    if l.kind == "picture" then
      lh = math.min(px(160), (w - px(40)) * (l.h or 1) / math.max(1, l.w or 1)) + px(10)
    elseif l.kind == "title" then lh = px(34)
    elseif l.kind == "subtitle" then lh = px(28)
    else lh = px(22) end
    hs[i] = lh
    total = total + lh
  end
  local speed = px(36)
  local off = ((sys.time() - t0) * speed) % (total + h)
  local yy = y + h - off
  gfx.clip(x + 2, y + 2, w - 4, h - 4)
  for i, l in ipairs(lines) do
    local lh = hs[i]
    if yy + lh > y and yy < y + h then
      if l.kind == "picture" and l.picture then
        local ph = lh - px(10)
        local pw = ph * (l.w or 1) / math.max(1, l.h or 1)
        gfx.game_image(l.picture, x + (w - pw) / 2, yy, pw, ph)
      elseif l.text then
        local f = l.kind == "title" and F.cond_x or l.kind == "subtitle" and F.cond_b or F.medium
        local fs = l.kind == "title" and px(24) or l.kind == "subtitle" and px(19) or px(16)
        local col = l.kind == "title" and C.label or l.kind == "subtitle" and C.text or C.text2
        local t = l.kind == "text" and l.text or st.caps(l.text)
        gfx.text(f, st.fit_size(f, fs, t, w - px(30)), x, yy, gfx.fit(f, fs, t, w - px(30)), col, "center", w)
      end
    end
    yy = yy + lh
  end
  gfx.unclip()
  -- the fading edges of the screen
  gfx.gradient(x + 2, y + 2, w - 4, px(40), C.data, "#0C0D1000", true)
  gfx.gradient(x + 2, y + h - px(42), w - 4, px(40), "#0C0D1000", C.data, true)
end

function M.draw(page, ctx, passive)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local cr
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_ANIMATION_CREDITS" then cr = c ctx.used[c.id] = true end
  end
  local cw = cls == "stacked" and p.w - px(40) or math.min(px(760), p.w * 0.55)
  local cx = p.x + p.w - px(24) - cw
  local left = cx - p.x - px(40)
  if cls ~= "stacked" and left > px(200) then
    local tx = p.x + math.max(px(60), big * 0.8)
    local ty = p.y + px(60)
    gfx.text(F.title, st.fit_size(F.title, px(56), "OPEN rFACTOR", left - px(40)), tx, ty, "OPEN rFACTOR", C.text)
    gfx.rect(tx, ty + px(70), left - px(60), len(3), C.accent)
    local d = sys.date and sys.date() or nil
    local tr = game.track()
    local lines = {}
    if #data.sessions > 0 then
      local s = data.sessions[#data.sessions]
      lines[#lines + 1] = { lang.t("last.title", "Last session"), s.track or "" }
      lines[#lines + 1] = { lang.t("last.best", "Best"), data.time(s.best) }
    end
    if d then lines[#lines + 1] = { lang.t("exit.time", "Time"), string.format("%02d:%02d", d.hour, d.min) } end
    for i, l in ipairs(lines) do
      local ly = ty + px(96) + (i - 1) * px(30)
      gfx.text(F.semi, px(17), tx, ly, l[1], C.label)
      local f = st.mono_font(l[2], F.medium)
      gfx.text(f, px(17), tx + left - px(60), ly, gfx.fit(f, px(17), l[2], (left - px(60)) * 0.6), C.text, "right")
    end
    credits(cr, cx, p.y + px(24), cw, p.h - px(48) - px(44))
  else
    cx = p.x + px(20)
    credits(cr, cx, p.y + px(24), cw, p.h - px(48) - px(44))
  end
  -- the key to the series' credits (the game's), under the screen
  kit.leftovers(page, ctx.used, cx, p.y + p.h - px(58), cw, px(32))
end

function M.input(ev, page)
  return kit.input(ev, page)
end

return M
