-- Retro 98's exit (EXIT GAME): the game's credits rolling on a frosted glass panel under a sunset tile, the credits'
-- switch, the way back, and the game's EXIT as the blue button (pressed here, the game ends, as in the game).
local M = {}
local kit, st, generic, decor, families
local C, F
local t0 = nil

function M.init(k)
  kit = k
  st, generic, decor, families = k.style, k.generic, k.decor, k.families
  C, F = k.C, k.F
end

local function px(v) return kit.px(v) end

function M.draw(page, under)
  local scr = kit.screen()
  local s = scr.s
  local safe = scr.safe
  local cls = scr.class
  local mx = cls == "stacked" and px(20) or px(44)
  local x0, w0 = safe.x + mx, safe.w - 2 * mx
  local top = px(24)
  local nav = kit.chrome_of(page)
  local fam = families.list.exit
  -- the layer's branches as pills on the right (EXIT is the blue one at the foot)
  local exit_c
  for _, c in ipairs(nav.buttons) do if c.kind == "APP_BUTTON_EXITGAME" then exit_c = c end end
  local branches_w = 0
  do
    local items = {}
    for _, c in ipairs(nav.branches) do items[#items + 1] = c end
    local rx = x0 + w0
    for i = #items, 1, -1 do
      local c = items[i]
      local w = math.max(px(80), (gfx.measure(F.semi, px(16), generic.label_of(c))) + px(44))
      rx = rx - w
      kit.widget_button(c, rx, top + px(4), w, px(40), px(16))
      rx = rx - px(10)
    end
    branches_w = x0 + w0 - rx
  end
  local tw = w0 - branches_w - px(20)
  st.label(s, families.label(fam), x0, top, 15)
  local title = lang.t("exit.title", "See you on the grid")
  local ts = st.fit_size(F.bold_i, px(52), title, tw)
  gfx.text(F.bold_i, ts, x0, top + px(18), st.fit(F.bold_i, ts, title, tw), C.ink)
  local by = top + px(18) + st.lh(F.bold_i, ts) + px(24)
  local foot_h = px(76)
  local foot_y = scr.h - foot_h - px(14)
  local bh = foot_y - by - px(16)
  -- the tile on the left, the credits on the right
  local cx, cw = x0, w0
  if cls ~= "stacked" and cls ~= "compact" then
    local tile_w = px(300)
    decor.tile(x0, by, tile_w, math.min(bh, tile_w * 1.27), fam, families.label(fam), families.line(fam), false, false, s)
    cx, cw = x0 + tile_w + px(32), w0 - tile_w - px(32)
  end
  st.glass(cx, by, cw, bh, px(10), s)
  local credits, toggle
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_ANIMATION_CREDITS" then credits = c end
    if not c.layer and (c.type == "button" or c.type == "toggle") then toggle = c end
  end
  local lines = {}
  local rolled = false
  local items = credits and credits.lines
  if type(items) == "table" and #items > 0 then
    -- the interface's lines: the theme scrolls them (the game's own scroll stops while the theme reads them)
    local pad = px(26)
    local iw = cw - 2 * pad
    local function size_of(l)
      if l.kind == "picture" then
        local pw, ph = l.w or 0, l.h or 0
        if pw <= 0 or ph <= 0 then return 0 end
        local f = math.min(1, iw / (pw * s)) * s
        return ph * f + px(10), pw * f, ph * f
      end
      local font, fs = F.body, px(17)
      if l.kind == "title" then font, fs = F.bold_i, px(26) elseif l.kind == "subtitle" then font, fs = F.semi_i, px(19) end
      return st.lh(font, fs) * 1.2, font, fs
    end
    local total = 0
    for _, l in ipairs(items) do total = total + (size_of(l)) end
    -- the roll: the first lines shown at once, then up and round again (two copies a loop apart: no jump)
    t0 = t0 or sys.time()
    local loop = total + bh * 0.5
    local off = ((sys.time() - t0) * px(40)) % loop
    gfx.clip(cx + px(4), by + px(4), cw - px(8), bh - px(8))
    for copy = 0, 1 do
      local yy = by + px(24) - off + copy * loop
      for _, l in ipairs(items) do
        local hh, a2, a3 = size_of(l)
        if yy + hh > by and yy < by + bh then
          if l.kind == "picture" and hh > 0 then
            gfx.game_image(l.picture, cx + (cw - a2) / 2, yy, a2, a3)
          elseif l.text and l.text ~= "" then
            gfx.text(a2, a3, cx + pad, yy, st.fit(a2, a3, l.text, iw), l.kind == "text" and C.ink2 or C.ink, "center", iw)
          end
        end
        yy = yy + hh
      end
    end
    gfx.unclip()
    credits = nil
    rolled = true
  end
  if credits then
    for _, t in ipairs(credits.texts or {}) do
      for line in (t .. "\n"):gmatch("(.-)\n") do lines[#lines + 1] = line end
    end
    if #lines == 0 then
      for line in ((credits.text or "") .. "\n"):gmatch("(.-)\n") do lines[#lines + 1] = line end
    end
    local any = false
    for _, l in ipairs(lines) do if generic.trim(l) ~= "" then any = true end end
    if not any then lines = {} end
  end
  local pad = px(26)
  local fs = px(17)
  local lh = st.lh(F.body, fs) * 1.15
  gfx.clip(cx + px(4), by + px(4), cw - px(8), bh - px(8))
  if rolled then
    -- the credits are rolling
  elseif #lines > 0 then
    -- the credits roll upward, as the game's do
    t0 = t0 or sys.time()
    local total = #lines * lh + bh
    local off = ((sys.time() - t0) * px(36)) % total
    local y = by + bh - off
    for _, l in ipairs(lines) do
      if y > by - lh and y < by + bh then
        local t = generic.trim(l)
        local bold = t:upper() == t and t:find("%a")
        gfx.text(bold and F.bold_i or F.body, fs, cx + pad, y, st.fit(F.body, fs, t, cw - 2 * pad), bold and C.ink or C.ink2, "center", cw - 2 * pad)
      end
      y = y + lh
    end
  else
    -- no credits' text from the game: a farewell and the profile's summary
    local cy = by + bh * 0.3
    local msg = lang.t("exit.line", "Thanks for racing")
    local ms = st.fit_size(F.bold_i, px(40), msg, cw - 2 * pad)
    gfx.text(F.bold_i, ms, cx + pad, cy, msg, C.ink, "center", cw - 2 * pad)
    cy = cy + st.lh(F.bold_i, ms) + px(18)
    local prof = game.profile() or {}
    local series = game.series() or {}
    local info = car.info() or {}
    for _, l in ipairs({ prof.name or "", series.name or "", info.name or "" }) do
      if l ~= "" then
        gfx.text(F.body, px(18), cx + pad, cy, st.fit(F.body, px(18), l, cw - 2 * pad), C.ink2, "center", cw - 2 * pad)
        cy = cy + st.lh(F.body, px(18)) + px(4)
      end
    end
  end
  gfx.unclip()
  -- the foot: back, the credits' switch, the hints, EXIT
  local fb = px(48)
  local fy = foot_y + (foot_h - fb) / 2
  local fx = x0
  local back = lang.t("back", "Back")
  local bw = kit.pill_w(back, fb)
  kit.pill(fx, fy, bw, fb, back, "chrome", function() kit.back(page) end)
  fx = fx + bw + px(14)
  if toggle then
    local w = math.max(fb * 2, (gfx.measure(F.semi, px(16), generic.label_of(toggle))) + fb * 1.2)
    kit.widget_button(toggle, fx, fy, w, fb, px(16))
    fx = fx + w + px(14)
  end
  local rx = x0 + w0
  if exit_c then
    local label = generic.label_of(exit_c)
    local w = math.max(px(180), (gfx.measure(F.bold_i, px(22), label)) + px(80))
    rx = rx - w
    kit.widget_button(exit_c, rx, foot_y + (foot_h - px(58)) / 2, w, px(58), px(22), { kind = "primary" })
  end
  for _, c in ipairs(nav.buttons) do
    if c ~= exit_c then
      local w = math.max(fb * 2, (gfx.measure(F.semi, px(16), generic.label_of(c))) + fb * 1.2)
      rx = rx - w - px(12)
      kit.widget_button(c, rx, fy, w, fb, px(16))
    end
  end
  for _, c in ipairs(nav.hidden or {}) do
    if c.state ~= "disabled" then ui.region(c.id, fx, foot_y, math.max(1, rx - fx - px(12)), foot_h) end
  end
  if rx - fx > px(200) then kit.hints(fx, foot_y, foot_h, rx - fx - px(16)) end
end

function M.input(ev, page)
  return false
end

return M
