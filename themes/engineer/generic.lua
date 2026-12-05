-- Engineer's generic layout: any page of the game in the station's style, every widget with its function
-- (docs/MODDING_THEMES.md, "A generic layout"). The page's 800 x 600 places are kept, mapped into the content area
-- without being stretched; the game's art is left out: its large background pictures become the station's panels, its
-- widgets the station's (kit.lua), its pictures of content (a track, a helmet, a flag) stay.
local generic = {}
local st, kit, C, F, px, fs
local scr

function generic.init(style, k)
  st, kit = style, k
  C, F, px, fs = style.color, style.font, style.px, style.fs
end

function generic.resize(screen)
  scr = screen
end

-- A page's name as words ("VEHICLE_PAGE_SKINS" -> "Vehicle page skins").
local function pretty(name)
  local s = kit.trim((name or ""):gsub("[_%-]+", " ")):lower()
  return (s:gsub("^%l", string.upper))
end

function generic.title_of(page)
  if kit.titles[page.name] then return kit.titles[page.name] end
  local t = lang.t("page." .. page.name, "")
  if t ~= "" then return t end
  -- the page's own heading (its largest font), as the game translates it
  local best
  for _, c in ipairs(page.controls) do
    if c.type == "text" and not c.layer and c.font and c.font:find("^r_font_header") then
      local l = kit.label_of(c)
      if l ~= "" and (not best or c.y < best.y) then best = { y = c.y, t = l } end
    end
  end
  if best then return best.t end
  return pretty(page.name)
end

-- ---- the content area: the page's 800 x 600 mapped without stretching ----

function generic.area(x, y, w, h)
  local k = math.min(w / 800, h / 600)
  return { x = math.floor(x + (w - 800 * k) / 2), y = math.floor(y + (h - 600 * k) / 2), k = k, w = 800 * k, h = 600 * k }
end

function generic.map(a, c)
  return a.x + c.x * a.k, a.y + c.y * a.k, math.max(c.w, 1) * a.k, math.max(c.h, 1) * a.k
end

-- The font size of a widget h units high: its line in the page, never under 11 px.
function generic.fsize(a, h)
  local v = math.min(h * a.k * 0.62, 15 * a.k)
  return math.max(11, math.floor(v + 0.5))
end

-- ---- the parts kit.lua does not draw ----

-- A text of the page: its lines when long in a tall box, a header in the station's caption when it is one.
function generic.text(c, x, y, w, h, size)
  local t = kit.label_of(c)
  if t == "" or c.kind:find("GAMEMESSAGE") then return end
  local align = "left"
  if c.kind:find("ALIGN_CENTER") then align = "center" elseif c.kind:find("ALIGN_RIGHT") then align = "right" end
  local font = c.kind:find("TEXTVALUE") and F.mono_m or F.medium
  local col = c.kind:find("TEXTVALUE") and C.text or C.text2
  local tw = gfx.measure(font, size, t)
  if tw > w and h >= size * 2.6 then
    local lines, line = {}, ""
    for word in t:gmatch("%S+") do
      local try = line == "" and word or (line .. " " .. word)
      if gfx.measure(font, size, try) > w and line ~= "" then
        lines[#lines + 1] = line
        line = word
      else
        line = try
      end
    end
    lines[#lines + 1] = line
    local lh = st.line_h(font, size)
    for i, l in ipairs(lines) do
      if i * lh > h + lh * 0.5 then break end
      gfx.text(font, size, x, y + (i - 1) * lh, l, col, align, w)
    end
    return
  end
  -- a short box: the text keeps its room (the game's boxes grow around their text)
  local ww = math.max(w, math.min(tw, size * 30))
  if align == "center" and ww > w then x = x - (ww - w) / 2 end
  local tt = gfx.fit(font, size, t, ww)
  gfx.text(font, size, x, y + (h - st.line_h(font, size)) / 2, tt, col, align, ww)
end

-- The pictures of content a widget shows (files of the game's folders: a track, a helmet, a flag, a car's logo).
function generic.images(c, a)
  if not c.images then return false end
  local any = false
  for _, im in ipairs(c.images) do
    if im.file then
      gfx.game_image(im.name, a.x + im.x * a.k, a.y + im.y * a.k, im.w * a.k, im.h * a.k)
      any = true
    end
  end
  return any
end

-- The game's large background pictures (a page's frames) become the station's panels.
local function is_frame(c)
  return c.type == "picture" and c.kind == "GENERIC_STATIC_PICTURE" and c.w >= 120 and c.h >= 60 and not (c.w >= 780 and c.h >= 560)
end
generic.is_frame = is_frame

-- The navbar: the open branch's tabs as a column of the station's buttons.
function generic.navbar(c, a)
  if not c.tabs or (c.open or 0) == 0 then return end
  local x, y = a.x + c.x * a.k, a.y + c.y * a.k
  local size = math.max(11, math.floor(14 * a.k + 0.5))
  local row = st.line_h(F.semi, size) + px(12)
  local w = math.max(c.w * a.k, size * 10)
  local n = 0
  local cur = ui.page() and ui.page().name
  for _, t in ipairs(c.tabs) do
    if t.branch == c.open then
      local ty = y + n * row
      local key = "tab" .. t.branch .. "." .. t.index
      st.button(x, ty, w, row - px(3), lang.upper(t.label), { on = cur == t.page, hot = kit.hot(key), focus = kit.focused(key), size = 14 })
      kit.hit({ key = key, x = x, y = ty, w = w, h = row - px(3), act = function() ui.tab(t.branch, t.index) end })
      n = n + 1
    end
  end
end

-- A button with nothing to show (no caption, no picture): an invisible hot area of the game's page.
function generic.invisible(c)
  return (c.type == "button") and kit.label_of(c) == "" and (not c.images or #c.images == 0)
end

-- The caption of a button the game shows as a picture only (an arrow, a tab's picture): what it opens.
local KIND_LABEL = {
  APP_BUTTON_MULTIPLAYER_REFRESHGAMELIST = { "btn.refresh", "Refresh" },
  APP_BUTTON_MULTIPLAYER_REFRESHGAMELISTSTOP = { "btn.stop", "Stop" },
}

function generic.button_label(c)
  local l = kit.label_of(c)
  if l ~= "" then return l end
  local k = KIND_LABEL[c.kind]
  if k then return lang.t(k[1], k[2]) end
  local t = c.targets and c.targets[1]
  if t then
    if t == "BASIC PAGE" or t == "BASIC_IN_GAME" then return lang.t("btn.basic", "Basic settings") end
    local g = lang.t("go." .. t, "")
    if g ~= "" then return g end
    if kit.titles[t] then return kit.titles[t] end
    if t:find("ADV") or c.w <= 60 then return lang.t("btn.advanced", "Advanced") end
    return lang.t("page." .. t, pretty(t))
  end
  if c.tooltip and kit.trim(c.tooltip) ~= "" then return kit.trim(c.tooltip) end
  if c.back then return lang.t("key.back", "Back") end
  if c.codes and c.codes[1] then return lang.t("code." .. c.codes[1], pretty(c.codes[1])) end
  return ""
end

-- Which widgets a layout draws: the page's own (not its layer's, which the frame draws) unless opts.layer.
local function included(c, opts)
  if c.layer and not opts.layer then return false end
  return true
end

-- The box (in the page's 800 x 600 units) the included widgets take: the frame of the content a layout maps.
function generic.content_box(page, opts)
  opts = opts or {}
  local x0, y0, x1, y1 = 800, 600, 0, 0
  for _, c in ipairs(page.controls) do
    if included(c, opts) and c.type ~= "video" and c.type ~= "navbar" and not (c.type == "picture" and not is_frame(c) and not (c.images and c.images[1] and c.images[1].file))
       and not (c.w >= 780 and c.h >= 560) and not generic.invisible(c) and c.w > 0 and c.h > 0 then
      x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
      x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
    end
  end
  if x1 <= x0 or y1 <= y0 then return { x = 0, y = 0, w = 800, h = 600 } end
  x0, y0 = math.max(0, x0 - 6), math.max(0, y0 - 6)
  x1, y1 = math.min(800, x1 + 6), math.min(600, y1 + 6)
  return { x = x0, y = y0, w = x1 - x0, h = y1 - y0 }
end

-- The area that maps box (page units) into the rectangle x, y, w, h: one scale, centred, never larger than kmax.
function generic.fit_box(box, x, y, w, h, kmax)
  local k = math.min(w / box.w, h / box.h)
  if kmax and k > kmax then k = kmax end
  return { x = math.floor(x + (w - box.w * k) / 2 - box.x * k), y = math.floor(y + (h - box.h * k) / 2 - box.y * k), k = k,
           bx = x + (w - box.w * k) / 2, by = y + (h - box.h * k) / 2, bw = box.w * k, bh = box.h * k }
end

-- One page in the area a: its invisible hot areas first (under everything, as in the game they take what nothing else
-- covers), its frames, then its widgets in the page's order. under: the page under a dialog (drawn, no input).
-- opts.layer: the layer's widgets too; opts.skip: ids a layout drew itself.
function generic.draw_page(page, a, under, opts)
  opts = opts or {}
  local skip = opts.skip or {}
  kit.inert = under and true or false
  local open_branch = -1
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then open_branch = c.open or -1 end
  end
  for _, c in ipairs(page.controls) do
    if included(c, opts) and not skip[c.id] and generic.invisible(c) and c.state ~= "disabled" then
      local x, y, w, h = generic.map(a, c)
      kit.hit({ key = kit.key_of(c), x = x, y = y, w = w, h = h, id = c.id, nav = false, act = function() kit.press(c) end })
    end
  end
  if not opts.no_frames then
    for _, c in ipairs(page.controls) do
      if included(c, opts) and is_frame(c) and not skip[c.id] then
        local x, y, w, h = generic.map(a, c)
        st.panel(x, y, w, h)
      end
    end
  end
  for _, c in ipairs(page.controls) do
    if included(c, opts) and not skip[c.id] and not generic.invisible(c) then
      local x, y, w, h = generic.map(a, c)
      local size = generic.fsize(a, c.h)
      local u = size / st.scale()
      local t = c.type
      if t == "picture" then
        if not is_frame(c) then generic.images(c, a) end
      elseif t == "showroom" then
        car.view(x, y, w, h)
      elseif t == "view" then
        gfx.rect(x, y, w, h, "#000000")
        gfx.view(x, y, w, h)
        st.frame(x, y, w, h, C.panel_line)
      elseif t == "video" then
        -- the game's video banners: nothing (the station's carbon shows)
      elseif t == "navbar" then
        if not under then generic.navbar(c, a) end
      elseif t == "button" or t == "toggle" then
        local label = generic.button_label(c)
        if c.branch then
          kit.button(c, x, y, math.max(w, size * 7), math.max(h, size + px(8)), { on = c.branch == open_branch, size = u, label = label })
        else
          local bw = math.max(w, math.min(gfx.measure(F.medium, size, label) + px(16), w * 2.2))
          -- the page's action that leads on (LOAD CIRCUIT, CREATE SEASON, JOIN, DRIVE...) is the station's cyan one
          local prim = c.kind:find("CIRCUITSELECT") or c.kind:find("NEWSEASON") or c.kind:find("MULTIPLAYER_JOIN")
                       or c.kind:find("SELECTVEHICLE") or c.kind:find("TOREALTIME") or c.kind:find("POSTRACENAVIGATION")
          kit.button(c, x, y, bw, math.max(h, size + px(6)), { size = u, label = label, primary = prim and true or nil })
        end
      elseif t == "list" then
        kit.list(c, x, y, w, h, { size = u })
      elseif t == "spinner" then
        local cap = kit.trim(c.caption)
        local bw = cap ~= "" and math.min(w, math.max(h * 5.5, w * 0.5)) or w
        kit.spinner(c, x, y, w, h, { box_w = bw, size = u, cap_size = u })
      elseif t == "slider" then
        kit.slider(c, x, y, w, h)
      elseif t == "check" then
        kit.check(c, x, y, math.max(w, size * 10), h)
      elseif t == "textbox" then
        kit.textbox(c, x, y, w, h)
      elseif t == "timeline" then
        kit.timeline(c, x, y, w, h)
      else
        generic.images(c, a)
        generic.text(c, x, y, w, h, size)
      end
    end
  end
  kit.inert = false
end

-- The rectangle a dialog's widgets take in the page (in 800 x 600 units), with a margin.
function generic.dialog_box(page)
  local x0, y0, x1, y1 = 800, 600, 0, 0
  for _, c in ipairs(page.controls) do
    if not c.layer and c.type ~= "picture" and c.type ~= "navbar" then
      x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
      x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
    end
  end
  if x1 <= x0 then return nil end
  local m = 18
  return { x = x0 - m, y = y0 - m - 10, w = x1 - x0 + 2 * m, h = y1 - y0 + 2 * m + 10 }
end

return generic
