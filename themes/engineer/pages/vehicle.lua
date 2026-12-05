-- Engineer's choice of the car (the pages with the showroom: the vehicles, their information, liveries and upgrades,
-- the season's car, the multiplayer's): the 3D car on the station's blueprint with its name, class and liveries, and
-- the page's own lists (teams, cars, liveries, upgrades and their descriptions), tabs and buttons beside it.
local M = {}
local st, kit, generic, data, chrome, C, F, px, fs
local scr
local turning = false

function M.init(env)
  st, kit, generic, data, chrome = env.style, env.kit, env.generic, env.data, env.chrome
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

function M.match(page)
  if page.modal or page.name == "MAIN MENU" then return false end
  for _, c in ipairs(page.controls) do
    if c.type == "showroom" and not c.layer then return true end
  end
  return false
end

local function trim(s) return kit.trim(s) end

-- The page's parts: its showroom, its tab row, its lists with their headings, its buttons, its pictures of content.
function M.parts(page)
  local p = { tabs = {}, lists = {}, buttons = {}, toggles = {}, pics = {}, texts = {}, fields = {}, used = {} }
  for _, c in ipairs(page.controls) do
    if not c.layer then
      if c.type == "showroom" then p.show = c p.used[c.id] = true end
    end
  end
  for _, c in ipairs(page.controls) do
    if not c.layer and not p.used[c.id] then
      local l = kit.label_of(c)
      if (c.type == "button" or c.type == "text") and c.y >= 340 and c.y <= 360 and c.h <= 26 and l ~= "" and c.w <= 140 then
        p.tabs[#p.tabs + 1] = { c = c, x = c.x, on = c.type == "text" }
        p.used[c.id] = true
      elseif c.type == "button" and l == "" and c.targets and c.targets[1] and c.y >= 320 and c.y <= 340 and c.x < 200 then
        p.back = c
        p.used[c.id] = true
      elseif c.type == "list" then
        p.lists[#p.lists + 1] = c
        p.used[c.id] = true
      elseif c.type == "spinner" or c.type == "slider" or c.type == "check" or c.type == "textbox" then
        p.fields[#p.fields + 1] = c
        p.used[c.id] = true
      elseif c.type == "toggle" then
        p.toggles[#p.toggles + 1] = c
        p.used[c.id] = true
      elseif c.type == "button" and not generic.invisible(c) then
        p.buttons[#p.buttons + 1] = c
        p.used[c.id] = true
      elseif c.type == "picture" and c.images and c.images[1] and c.images[1].file then
        p.pics[#p.pics + 1] = c
        p.used[c.id] = true
      elseif c.type == "text" and l ~= "" then
        p.texts[#p.texts + 1] = c
      end
    end
  end
  table.sort(p.tabs, function(a, b) return a.x < b.x end)
  table.sort(p.lists, function(a, b) return a.x < b.x or (a.x == b.x and a.y < b.y) end)
  -- a list's heading: the text just above it
  for _, li in ipairs(p.lists) do
    for _, t in ipairs(p.texts) do
      if not p.used[t.id] and li.y - (t.y + t.h) >= -4 and li.y - (t.y + t.h) <= 14 and math.abs(t.x - li.x) <= 20 then
        li.heading = kit.label_of(t)
        p.used[t.id] = true
      end
    end
  end
  return p
end

-- The car's panel: the 3D car (the menus' car, car.view), its name, team, class, logo and number, its liveries.
local function car_panel(page, p, x, y, w, h)
  st.panel(x, y, w, h)
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  gfx.image("images/vignette.png", x - w * 0.15, y - h * 0.1, w * 1.3, h * 1.25, "#000000FF")
  gfx.unclip()
  local info = car.info()
  local pad = px(24)
  local cap = lang.t("car.chosen", "Car")
  if info and info.number and info.number ~= "" then cap = cap .. " · #" .. info.number end
  st.caption(x + pad, y + px(20), cap, C.accent)
  local name = info and info.name or ""
  local nz = st.fit_size(F.black, fs(36), name, w - 2 * pad - px(120))
  gfx.text(F.black, nz, x + pad, y + px(36), gfx.fit(F.black, nz, name, w - 2 * pad - px(120)), C.text)
  local ny = y + px(36) + st.line_h(F.black, nz)
  local class = ""
  for _, t in ipairs(p.texts) do
    if t.kind == "APP_TEXTVALUE_CARCLASS" then class = kit.label_of(t) p.used[t.id] = true end
  end
  local sub = {}
  if info and info.team and info.team ~= "" then sub[#sub + 1] = info.team end
  if class ~= "" then sub[#sub + 1] = class end
  gfx.text(F.body, fs(14), x + pad, ny, gfx.fit(F.body, fs(14), table.concat(sub, " · "), w - 2 * pad), C.muted)
  -- the team's pictures (its logo, its number), files of the game, small at the top right
  local px0 = x + w - pad
  for _, c in ipairs(p.pics) do
    local im = c.images[1]
    local ih = px(56)
    local iw = math.min(px(120), ih * im.w / math.max(1, im.h))
    px0 = px0 - iw
    gfx.game_image(im.name, px0, y + px(18), iw, ih)
    px0 = px0 - px(10)
  end
  -- the 3D car
  local top = ny + px(30)
  local bottom = y + h - px(64)
  if bottom - top > px(60) then
    car.view(x + px(10), top, w - px(20), bottom - top, { dist = 4.4, height = 0.35 })
    local my = bottom - px(2)
    gfx.rect(x + w * 0.2, my, w * 0.6, 1, "#7E8792")
    gfx.rect(x + w * 0.2, my - px(6), 1, px(12), "#7E8792")
    gfx.rect(x + w * 0.8, my - px(6), 1, px(12), "#7E8792")
    kit.hit({ key = "car3d", x = x + px(10), y = top, w = w - px(20), h = bottom - top, nav = false,
      drag = function(ev, phase) car.turn(phase ~= "up", ev.x, ev.y) end })
  end
  -- the liveries: the arrows (car.skin, the skin list's own step), the livery's name, "3 / 7"
  if info and info.skins and info.skins > 0 then
    local ly, lh = y + h - px(50), px(34)
    local lx = x + pad
    lx = lx + st.caption(lx, ly + (lh - st.line_h(F.mono_m, fs(11))) / 2, lang.t("car.liveries", "Liveries")) + px(12)
    local function arrow(ax, dir)
      local key = "vskin" .. dir
      st.button(ax, ly, lh, lh, dir < 0 and "‹" or "›", { hot = kit.hot(key), focus = kit.focused(key), size = 18, font = F.bold })
      kit.hit({ key = key, x = ax, y = ly, w = lh, h = lh, act = function() car.skin(dir) end })
    end
    if info.skins > 1 then
      arrow(lx, -1)
      lx = lx + lh + px(8)
    end
    local count = string.format("%d / %d", info.skin or 1, info.skins)
    local cw = gfx.measure(F.mono_m, fs(12), count) + px(12)
    local nw = x + w - pad - cw - (info.skins > 1 and lh + px(8) or 0) - lx
    st.vtext(F.medium, fs(13), lx, ly, lh, gfx.fit(F.medium, fs(13), info.skin_name or "", nw - px(8)), C.text2)
    lx = lx + nw
    if info.skins > 1 then arrow(lx, 1) end
    gfx.text(F.mono_m, fs(12), x + w - pad, ly + (lh - st.line_h(F.mono_m, fs(12))) / 2, count, C.muted, "right")
  end
end

-- The page's side: the way back, its tabs, its lists with their headings, its toggles and its buttons.
function M.side(page, p, x, y, w, h)
  local th = px(34)
  local tx = x
  local cy = y
  if p.back or #p.tabs > 0 then
    local total = 0
    for _, t in ipairs(p.tabs) do
      t.w = gfx.measure(F.semi, fs(13), kit.label_of(t.c)) + px(24)
      total = total + t.w + px(6)
    end
    local bw = 0
    if p.back then
      local label = generic.button_label(p.back)
      bw = math.min(px(170), gfx.measure(F.semi, fs(13), label) + px(36))
      kit.button(p.back, tx, cy, bw, th, { label = "‹  " .. label, size = 13, font = F.semi })
      tx = tx + bw + px(10)
    end
    -- the tabs beside the way back, or on their own row when they need the width
    if p.back and total > x + w - tx then
      cy = cy + th + px(8)
      tx = x
    end
    local room = x + w - tx
    local k = total > room and room / total or 1
    for _, t in ipairs(p.tabs) do
      local tw = math.max(px(48), t.w * k)
      local key = kit.key_of(t.c)
      st.button(tx, cy, tw - px(6), th, kit.label_of(t.c), { on = t.on, hot = kit.hot(key), focus = kit.focused(key), size = 13, font = F.semi })
      if not t.on then
        local c = t.c
        kit.hit({ key = key, x = tx, y = cy, w = tw - px(6), h = th, id = c.id, act = function() kit.press(c) end })
      end
      tx = tx + tw
    end
    cy = cy + th + px(14)
  end
  local bh = px(40)
  local nb = #p.buttons
  local foot = nb > 0 and (bh + px(12)) or 0
  local tg_h = #p.toggles > 0 and px(36) or 0
  local fh = px(38)
  local fields_h = #p.fields * fh + (#p.fields > 0 and px(10) or 0)
  local avail = y + h - cy - foot - tg_h - fields_h
  local n = #p.lists
  if n > 0 then
    local lh = (avail - px(14) * (n - 1)) / n
    for _, li in ipairs(p.lists) do
      local top = cy
      st.panel(x, top, w, lh)
      local ly = top + px(12)
      if li.heading then
        st.caption(x + px(14), ly, li.heading)
        ly = ly + px(22)
      end
      kit.list(li, x + px(12), ly, w - px(24), top + lh - ly - px(12), { size = 14 })
      cy = top + lh + px(14)
    end
  else
    cy = cy + avail
  end
  -- the fields (a spinner, a check, a text box the page has beside its lists): rows of a caption and the widget
  for _, c in ipairs(p.fields) do
    local cap = trim(c.caption)
    if cap == "" then
      for _, t in ipairs(p.texts) do
        if not p.used[t.id] and math.abs((t.y + t.h / 2) - (c.y + c.h / 2)) <= 10 then cap = kit.label_of(t) p.used[t.id] = true break end
      end
    end
    local cw = w * 0.42
    st.vtext(F.medium, fs(13), x, cy, fh, gfx.fit(F.medium, fs(13), cap, cw - px(8)), C.text2)
    local wy, wh = cy + px(4), fh - px(8)
    if c.type == "spinner" then kit.spinner(c, x + cw, wy, w - cw, wh, { caption = false, size = 13 })
    elseif c.type == "slider" then kit.slider(c, x + cw, wy, w - cw, wh, { caption = false })
    elseif c.type == "check" then kit.check(c, x + cw, wy, w - cw, wh, { caption = "" })
    else kit.textbox(c, x + cw, wy, w - cw, wh) end
    cy = cy + fh
  end
  if #p.fields > 0 then cy = cy + px(10) end
  -- the toggles (owned only, all teams...)
  if #p.toggles > 0 then
    local gx = x
    for _, c in ipairs(p.toggles) do
      local l = kit.label_of(c)
      local tw = math.min(w / #p.toggles - px(6), gfx.measure(F.medium, fs(13), l) + px(30))
      kit.button(c, gx, cy, tw, px(30), { size = 12 })
      gx = gx + tw + px(8)
    end
    cy = cy + tg_h
  end
  -- the buttons (buy, sell, install, continue): the page's last one cyan when it leads on
  if nb > 0 then
    local by = y + h - bh
    local last = p.buttons[nb]
    local primary = last.kind:find("CH_SELECTVEHICLE") or last.y >= 560
    local bw = (w - px(8) * (nb - 1)) / nb
    for i, c in ipairs(p.buttons) do
      local label = generic.button_label(c)
      if primary and c == last then
        kit.button(c, x + (i - 1) * (bw + px(8)), by, bw, bh, { primary = true, size = 16, label = label })
      else
        kit.button(c, x + (i - 1) * (bw + px(8)), by, bw, bh, { size = 13, label = label })
      end
    end
  end
end

function M.draw(page, body, under)
  local p = M.parts(page)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g = px(16)
  if scr.class == "stacked" then
    local ch = math.floor(h0 * 0.42)
    car_panel(page, p, x0, y0, w0, ch)
    M.side(page, p, x0, y0 + ch + g, w0, h0 - ch - g)
  elseif scr.class == "compact" and w0 < px(1100) then
    local ch = math.floor(h0 * 0.46)
    car_panel(page, p, x0, y0, w0, ch)
    M.side(page, p, x0, y0 + ch + g, w0, h0 - ch - g)
  else
    local sw = math.max(px(400), math.min(px(560), w0 * 0.4))
    car_panel(page, p, x0, y0, w0 - sw - g, h0)
    M.side(page, p, x0 + w0 - sw, y0, sw, h0)
  end
end

return M
