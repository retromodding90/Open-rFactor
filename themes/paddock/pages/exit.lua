-- Paddock's exit (the game's EXIT GAME page): the broadcast's sign-off card. The game's credits (its own animation, a
-- text of the page) roll in the card; its More credits button and the frame's Exit (pressed again, the game ends) stay.
local X = {}

local st, C, F, W, B, chrome, studio
local scr
local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

function X.init(style, widgets, broadcast, chrome_, studio_)
  st, W, B, chrome, studio = style, widgets, broadcast, chrome_, studio_
  C, F = style.color, style.font
end

function X.resize(screen)
  scr = screen
end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

function X.draw(page, body, consumed)
  local pad = sz(scr.class == "stacked" and 16 or 40)
  local w = math.min(body.w - 2 * pad, sz(900))
  local h = body.h - sz(56)
  local x = body.x + (body.w - w) / 2
  local y = body.y + sz(28)
  st.round(x, y, w, h, sz(16), C.dark)
  gfx.rect(x + sz(16), y, w - sz(32), sz(4), C.live)
  local cy = y + sz(36)
  local tag = lang.upper(lang.t("signoff_tag", "That's all from the paddock"))
  st.text_in(F.bold, px(13), x, cy, w, st.lh(F.bold, px(13)), tag, "#93C5FD", "center")
  cy = cy + st.lh(F.bold, px(13)) + sz(10)
  local ts = px(40)
  gfx.text(F.display, ts, x + sz(24), cy, gfx.fit(F.display, ts, lang.t("signoff", "Thanks for watching"), w - sz(48)), C.on_dark, "center", w - sz(48))
  cy = cy + st.lh(F.display, ts) + sz(8)
  local prof = game.profile() or {}
  if prof.name and prof.name ~= "" then
    st.text_in(F.medium, px(16), x, cy, w, st.lh(F.medium, px(16)), prof.name .. " · " .. (prof.money_text or "") .. " " .. lang.t("credits", "credits"), C.on_dark2, "center")
    cy = cy + st.lh(F.medium, px(16)) + sz(20)
  end
  -- the game's credits: the texts its animation writes, rolling in the card
  local credits, more = nil, nil
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] then
      if c.kind == "APP_ANIMATION_CREDITS" then credits = c end
      if c.type == "button" and not c.layer then more = c end
      if c.type == "picture" or c.type == "video" then consumed[c.id] = true end
    end
  end
  local bh = sz(48)
  local by = y + h - sz(28) - bh
  local area_y, area_h = cy, by - sz(20) - cy
  if credits then
    consumed[credits.id] = true
    -- the game's credits: its lines (titles, texts, pictures), rolling up the card (the theme scrolls them)
    local lines = credits.lines
    if not lines then
      lines = {}
      for _, t in ipairs(credits.texts or {}) do lines[#lines + 1] = { kind = "text", text = t } end
    end
    if #lines > 0 and area_h > sz(40) then
      local function lh_of(l)
        if l.kind == "picture" then return math.min(sz(120), (l.h or 60) * st.scale()) + sz(8) end
        if l.kind == "title" then return st.lh(F.display, px(22)) + sz(10) end
        if l.kind == "subtitle" then return st.lh(F.semi, px(16)) + sz(6) end
        return st.lh(F.medium, px(15)) + sz(6)
      end
      local total = 0
      for _, l in ipairs(lines) do total = total + lh_of(l) end
      local off = (sys.time() * 30 * st.scale()) % (total + area_h)
      gfx.clip(x, area_y, w, area_h)
      local ly = area_y + area_h - off
      local iw = w - sz(48)
      for _, l in ipairs(lines) do
        local lh = lh_of(l)
        if ly > area_y - lh and ly < area_y + area_h then
          if l.kind == "picture" then
            local ph = lh - sz(8)
            local pw = (l.w or ph) * ph / math.max(1, l.h or ph)
            gfx.game_image(l.picture, x + (w - pw) / 2, ly, pw, ph)
          elseif l.kind == "title" then
            gfx.text(F.display, px(22), x + sz(24), ly, gfx.fit(F.display, px(22), l.text or "", iw), C.on_dark, "center", iw)
          elseif l.kind == "subtitle" then
            gfx.text(F.semi, px(16), x + sz(24), ly, gfx.fit(F.semi, px(16), l.text or "", iw), "#93C5FD", "center", iw)
          else
            gfx.text(F.medium, px(15), x + sz(24), ly, gfx.fit(F.medium, px(15), l.text or "", iw), C.on_dark2, "center", iw)
          end
        end
        ly = ly + lh
      end
      gfx.unclip()
    else
      local hint = lang.t("exit_hint", "Press Exit again to leave the game.")
      st.text_in(F.medium, px(16), x, area_y, w, area_h, hint, C.on_dark2, "center")
    end
  end
  if more then
    consumed[more.id] = true
    local label = trim(W.label(more))
    local bw = math.max(sz(200), gfx.measure(F.semi, px(15), label) + sz(40))
    W.button(more, x + (w - bw) / 2, by, bw, bh, { dark = true, size = px(15), label = label })
  end
end

return X
