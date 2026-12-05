-- Engineer's exit (EXIT GAME): the game's credits rolling in the station's display, "More credits", and the layer's
-- EXIT as the card's button: as in the game, EXIT pressed again here ends it.
local M = {}
M.pages = { "EXIT GAME" }
local st, kit, generic, C, F, px, fs
local scr

function M.init(env)
  st, kit, generic = env.style, env.kit, env.generic
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

function M.draw(page, body, under)
  local credits, more, exit
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_ANIMATION_CREDITS" then credits = c
    elseif c.kind == "APP_BUTTON_EXITGAME" then exit = c
    elseif c.type == "button" and not c.layer and kit.label_of(c) ~= "" then more = c end
  end
  local w = math.min(body.w, px(720))
  local h = math.min(body.h, px(520))
  local x, y = body.x + (body.w - w) / 2, body.y + (body.h - h) / 2
  st.panel(x, y, w, h, { shadow = true, line = C.btn_line })
  gfx.rect(x + px(6), y, w - px(12), px(2), C.bad)
  local pad = px(26)
  st.caption(x + pad, y + pad, generic.title_of(page), C.bad, 11)
  local tz = fs(26)
  local title = lang.t("exit.title", "Leave the station?")
  gfx.text(F.black, st.fit_size(F.black, tz, title, w - 2 * pad), x + pad, y + pad + px(20), title, C.text)
  local sz = fs(14)
  gfx.text(F.body, sz, x + pad, y + pad + px(56), gfx.fit(F.body, sz, lang.t("exit.hint", "Press Exit again to leave the game; Esc goes back."), w - 2 * pad), C.muted)
  -- the credits: the game's own text, line after line, in the display
  local dy = y + pad + px(90)
  local dh = h - (dy - y) - pad - px(64)
  st.well(x + pad, dy, w - 2 * pad, dh)
  if credits then
    -- the game's credits rolling up the display (its lines: titles, names, pictures of the menus' files)
    local lines = credits.lines
    if not lines then
      lines = {}
      for _, t in ipairs(credits.texts or {}) do lines[#lines + 1] = { kind = "text", text = t } end
    end
    local lz = fs(15)
    local lh = st.line_h(F.medium, lz) * 1.35
    local hs = {}
    local total = 0
    for i, l in ipairs(lines) do
      hs[i] = l.kind == "picture" and math.min(px(120), (l.h or 64) * st.scale()) + px(8) or (l.kind == "title" and lh * 1.5 or lh)
      total = total + hs[i]
    end
    local span = total + dh
    local off = total > 0 and (sys.time() * px(28)) % span or 0
    gfx.clip(x + pad + 1, dy + 1, w - 2 * pad - 2, dh - 2)
    local ly = dy + dh - off
    if total <= dh then ly = dy + (dh - total) / 2 end
    for i, l in ipairs(lines) do
      if ly + hs[i] > dy and ly < dy + dh then
        if l.kind == "picture" and l.picture then
          local ph = hs[i] - px(8)
          local pw = ph * (l.w or 1) / math.max(1, l.h or 1)
          gfx.game_image(l.picture, x + (w - pw) / 2, ly, pw, ph)
        elseif l.text then
          local font = l.kind == "title" and F.black or (l.kind == "subtitle" and F.semi or F.medium)
          local size = l.kind == "title" and fs(20) or lz
          gfx.text(font, size, x + pad, ly, gfx.fit(font, size, l.text, w - 2 * pad - px(16)), l.kind == "title" and C.accent or C.text2, "center", w - 2 * pad)
        end
      end
      ly = ly + hs[i]
    end
    gfx.unclip()
  end
  local bh = px(48)
  local by = y + h - pad - bh
  if more then
    local label = kit.label_of(more)
    local bw = math.min(px(260), gfx.measure(F.medium, fs(14), label) + px(40))
    kit.button(more, x + pad, by, bw, bh, { size = 14 })
  end
  if exit then
    local bw = math.min(px(300), w * 0.45)
    kit.button(exit, x + w - pad - bw, by, bw, bh, { primary = true, label = kit.label_of(exit), key = lang.upper(lang.t("key.enter", "Enter")), size = 18 })
  end
end

function M.input(ev, page)
  if ev.type == "key" and ev.key == "enter" then
    for _, c in ipairs(page.controls) do
      if c.kind == "APP_BUTTON_EXITGAME" then kit.press(c) return true end
    end
  end
  return false
end

return M
