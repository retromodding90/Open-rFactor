-- Paddock's generic layout: a page kept at its own places (its widgets' rectangles in the page's 800 x 600, mapped
-- without stretching into a white card of the studio), each widget drawn as the theme's own (widgets.lua) and acting as
-- the game's. The pages the theme does not lay out itself (studio.lua and pages/) use it: none falls back to the game's
-- look (docs/MODDING_THEMES.md, "A generic layout: every page").
local generic = {}

local st, C, F, W
local scr

function generic.init(style, widgets)
  st, W = style, widgets
  C, F = style.color, style.font
end

function generic.resize(screen)
  scr = screen
end

local function sz(v) return st.sz(v) end

-- The area the page's widgets live in, and its scale k (pixels per unit of the page).
function generic.area(x, y, w, h)
  local k = math.min(w / 800, h / 600)
  return { x = math.floor(x + (w - 800 * k) / 2), y = math.floor(y + (h - 600 * k) / 2), k = k }
end

local function map(a, c)
  return a.x + c.x * a.k, a.y + c.y * a.k, math.max(c.w, 1) * a.k, math.max(c.h, 1) * a.k
end

-- The font size for a widget of h units: its line in the page, never under 11 px.
local function fsize(a, h)
  local v = math.min(h * a.k * 0.6, 15 * a.k)
  return math.max(11, math.floor(v + 0.5))
end

-- One page in the body (its widgets in the page's order); consumed: the widgets the frame drew already.
function generic.draw(page, body, consumed, opts)
  opts = opts or {}
  local pad = sz(scr.class == "stacked" and 12 or 32)
  local cx, cy, cw, ch = body.x + pad, body.y + sz(16), body.w - 2 * pad, body.h - sz(32)
  -- the extent of the page's own widgets: the card is cut to it
  local x0, y0, x1, y1 = 800, 600, 0, 0
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type ~= "navbar" and c.type ~= "video" and (c.type ~= "picture" or W.images ~= nil) then
      if c.type ~= "picture" and c.w > 0 and c.h > 0 then
        x0, y0 = math.min(x0, math.max(0, c.x)), math.min(y0, math.max(0, c.y))
        x1, y1 = math.max(x1, math.min(800, c.x + c.w)), math.max(y1, math.min(600, c.y + c.h))
      end
    end
  end
  if x1 <= x0 then x0, y0, x1, y1 = 0, 0, 800, 600 end
  local m = 12
  x0, y0, x1, y1 = math.max(0, x0 - m), math.max(0, y0 - m), math.min(800, x1 + m), math.min(600, y1 + m)
  local k = math.min(cw / (x1 - x0), ch / (y1 - y0))
  local a = { x = cx + (cw - (x1 - x0) * k) / 2 - x0 * k, y = cy + (ch - (y1 - y0) * k) / 2 - y0 * k, k = k }
  if not opts.no_card then
    st.card(a.x + x0 * k - sz(8), a.y + y0 * k - sz(8), (x1 - x0) * k + sz(16), (y1 - y0) * k + sz(16), sz(12), C.surface, C.line)
  end
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type ~= "navbar" and c.type ~= "video" then
      local x, y, w, h = map(a, c)
      local size = fsize(a, c.h)
      local t = c.type
      if t == "button" or t == "toggle" then
        if W.label(c) == "" and not c.targets[1] and c.w * c.h > 3000 then
          W.region(c, x, y, w, h, { quiet = true }) -- an invisible zone of the page
        else
          W.button(c, x, y, w, h, { size = size, label = W.label(c) ~= "" and W.label(c) or (c.tooltip or "") })
        end
      elseif t == "list" then
        W.list(c, x, y, w, h, { size = size })
      elseif t == "spinner" then
        W.spinner(c, x, y, w, h, { size = size })
      elseif t == "slider" then
        W.slider(c, x, y, w, h, { size = size })
      elseif t == "check" then
        W.check(c, x, y, math.max(w, h * 2), h, {})
      elseif t == "textbox" then
        W.textbox(c, x, y, w, h, { size = size })
      elseif t == "timeline" then
        W.timeline(c, x, y, w, h)
      elseif t == "showroom" then
        car.view(x, y, w, h)
      elseif t == "view" then
        st.round(x, y, w, h, sz(6), C.dark)
        gfx.view(x, y, w, h)
      elseif t == "picture" then
        W.images(c, x, y, w, h)
      elseif t == "text" then
        W.text(c, x, y, math.max(w, math.min(gfx.measure(F.medium, size, W.label(c)), size * 30)), h, { size = size, color = C.ink })
      end
    end
  end
end

return generic
