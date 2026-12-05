-- Timing Board's generic layout: any page of the game in the theme's style, every widget with its function
-- (docs/MODDING_THEMES.md, "A generic layout"). The page's 800 x 600 places (its widgets' rectangles in ui.page()) are
-- kept, mapped into the theme's content area without being stretched; the game's art is left out, each widget is drawn
-- as the board's own (widgets.lua): its buttons as tiles, its lists as timing tables, its spinners as boxed values, its
-- sliders as gauges. The navigation bar and its branches' buttons are the header's (chrome.lua).
local generic = {}

local st, W, C, F

function generic.init(style, widgets)
  st, W = style, widgets
  C, F = style.color, style.font
end

-- The area the page's widgets live in, and its scale k (pixels per unit of the page's 800 x 600).
function generic.area(x, y, w, h)
  local k = math.min(w / 800, h / 600)
  return { x = math.floor(x + (w - 800 * k) / 2), y = math.floor(y + (h - 600 * k) / 2), k = k, w = 800 * k, h = 600 * k }
end

local function map(a, c)
  return a.x + c.x * a.k, a.y + c.y * a.k, math.max(c.w, 1) * a.k, math.max(c.h, 1) * a.k
end
generic.map = map

-- The font size for a widget of h units: its line in the page, never under 11 px.
local function fsize(a, h)
  local v = math.min(h * a.k * 0.6, 15 * a.k)
  return math.max(11, math.floor(v + 0.5))
end

-- A text widget of the page: its value or caption; a long text in a tall box wraps.
function generic.draw_text(c, x, y, w, h, size, color, font)
  local t = W.label_of(c)
  if t == "" then return end
  if c.kind:find("GAMEMESSAGE") then return end -- the message line is the footer's
  local align = "left"
  if c.kind:find("ALIGN_CENTER") then align = "center" elseif c.kind:find("ALIGN_RIGHT") then align = "right" end
  font = font or F.sans_m
  color = color or C.text
  local tw = gfx.measure(font, size, t)
  if tw > w and h >= size * 2.4 then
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
      gfx.text(font, size, x, y + (i - 1) * lh, l, color, align, w)
    end
    return
  end
  -- a short box: the text keeps its room (the game's boxes grow around their text)
  local ww = math.max(w, math.min(tw, size * 30))
  st.text_mid(font, size, x, y, ww, h, t, color, align)
end

-- The pictures a widget shows that are the game's data (a track's picture, a flag, a helmet), not its menu art.
local function data_pictures(c, a)
  if not c.images then return end
  for _, im in ipairs(c.images) do
    if im.file == true and im.name and im.name ~= "" then
      gfx.game_image(im.name, a.x + im.x * a.k, a.y + im.y * a.k, im.w * a.k, im.h * a.k)
    end
  end
end
generic.data_pictures = data_pictures

-- One page in the area a, its widgets in the page's order; under: drawn dimmed, nothing pressed.
function generic.draw_page(page, a, under)
  for _, c in ipairs(page.controls) do
    local x, y, w, h = map(a, c)
    local size = fsize(a, c.h)
    local t = c.type
    if t == "picture" then
      data_pictures(c, a)
    elseif t == "showroom" then
      car.view(x, y, w, h, { dist = 5.2, height = 0.45 })
    elseif t == "view" then
      gfx.rect(x, y, w, h, "#000000")
      gfx.view(x, y, w, h)
      st.frame(x, y, w, h, C.line)
    elseif t == "video" or t == "navbar" then
      -- the game's video banners: the board keeps its own background; the navbar is the header's
    elseif t == "button" and c.branch then
      -- a branch of the navbar: the header's
    elseif W.interactive(c) then
      if under then
        -- under a dialog: drawn, never pressed (a copy without its id's declaration)
        gfx.rect(x, y, w, h, C.panel)
        st.frame(x, y, w, h, C.line)
        st.text_mid(F.head_s, size, x + 4, y, w - 8, h, lang.upper(W.label_of(c)), C.dim, "center")
      elseif t == "button" or t == "toggle" then
        W.button(c, x, y, w, h, { px = size })
      elseif t == "list" then
        W.list(c, x, y, w, h, { px = size })
      else
        W.any(c, x, y, w, h, { px = size })
      end
    else
      data_pictures(c, a)
      generic.draw_text(c, x, y, w, h, size)
    end
  end
  if under then gfx.rect(0, 0, 100000, 100000, "#000000A8") end
end

return generic
