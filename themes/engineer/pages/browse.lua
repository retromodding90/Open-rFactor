-- Engineer's browsers: the pages built around lists (the circuits, the series, the helmet and the nationality, the
-- team, the replays, the seasons and their standings, the opponents, the multiplayer's servers): the page's picture of
-- content (a circuit's thumbnail, its event) in the station's display with its title and texts, and beside it the page's
-- tabs, lists, toggles and buttons (the side of the car's pages, vehicle.lua), its action in cyan.
local M = {}
local st, kit, generic, data, chrome, vehicle, C, F, px, fs
local scr

function M.init(env)
  st, kit, generic, data, chrome, vehicle = env.style, env.kit, env.generic, env.data, env.chrome, env.vehicle
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

function M.match(page)
  if page.modal or not vehicle then return false end
  local lists = 0
  for _, c in ipairs(page.controls) do
    if not c.layer and c.type == "list" then lists = lists + 1 end
  end
  return lists >= 1
end

-- The display: the largest picture of content, the page's title text (the circuit, the series), its other texts.
local function display(page, p, x, y, w, h)
  st.panel(x, y, w, h)
  local pad = px(20)
  local hero, area = nil, 0
  for _, c in ipairs(p.pics) do
    if c.w * c.h > area then hero, area = c, c.w * c.h end
  end
  local title = ""
  for _, t in ipairs(p.texts) do
    if not p.used[t.id] and (t.kind == "APP_TEXTVALUE_CURRENTTRACK" or (t.font and t.font:find("^r_font_header"))) and title == "" then
      title = kit.label_of(t)
      p.used[t.id] = true
    end
  end
  local cy = y + pad
  if title ~= "" then
    local tz = st.fit_size(F.black, fs(30), title, w - 2 * pad)
    gfx.text(F.black, tz, x + pad, cy, gfx.fit(F.black, tz, title, w - 2 * pad), C.text)
    cy = cy + st.line_h(F.black, tz) + px(10)
  end
  -- the other texts: notes in the station's mono
  local notes = {}
  for _, t in ipairs(p.texts) do
    if not p.used[t.id] then
      local l = kit.label_of(t)
      if l ~= "" and not t.kind:find("GAMEMESSAGE") then notes[#notes + 1] = { y = t.y, x = t.x, t = l } end
      p.used[t.id] = true
    end
  end
  table.sort(notes, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  local notes_h = math.min(#notes, 6) * px(20)
  if hero then
    local im = hero.images[1]
    local ah = y + h - pad - notes_h - (notes_h > 0 and px(12) or 0) - cy
    local aw = w - 2 * pad
    local k = math.min(aw / math.max(1, im.w), ah / math.max(1, im.h))
    local iw, ih = im.w * k, im.h * k
    st.well(x + pad, cy, aw, ah)
    gfx.game_image(im.name, x + pad + (aw - iw) / 2, cy + (ah - ih) / 2, iw, ih)
    -- the other pictures (an event's logo), small in the display's corner
    local ox = x + w - pad - px(8)
    for _, c in ipairs(p.pics) do
      if c ~= hero then
        local i2 = c.images[1]
        local sh = math.min(px(90), ah * 0.35)
        local sw = sh * i2.w / math.max(1, i2.h)
        ox = ox - sw
        gfx.game_image(i2.name, ox, cy + px(8), sw, sh)
        ox = ox - px(8)
      end
    end
    cy = cy + ah + px(12)
  end
  for i = 1, math.min(#notes, 6) do
    gfx.text(F.mono_m, fs(12), x + pad, cy, gfx.fit(F.mono_m, fs(12), notes[i].t, w - 2 * pad), C.muted)
    cy = cy + px(20)
  end
end

function M.draw(page, body, under)
  local p = vehicle.parts(page)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g = px(16)
  local has_hero = #p.pics > 0
  if not has_hero then
    -- lists only: the side over the whole width
    vehicle.side(page, p, x0, y0, w0, h0)
    return
  end
  if scr.class == "stacked" or (scr.class == "compact" and w0 < px(1100)) then
    local dh = math.floor(h0 * 0.4)
    display(page, p, x0, y0, w0, dh)
    vehicle.side(page, p, x0, y0 + dh + g, w0, h0 - dh - g)
  else
    local sw = math.max(px(420), math.min(px(600), w0 * 0.42))
    display(page, p, x0, y0, w0 - sw - g, h0)
    vehicle.side(page, p, x0 + w0 - sw, y0, sw, h0)
  end
end

return M
