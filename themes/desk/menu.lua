-- A pop-up menu (the Start menu, a menu bar's menus): its items with their icons, separators, one open at a time, drawn
-- over everything; the pointer or the pad picks an item, a press elsewhere closes it.
--   item = {label, icon, icon_bg, action(), disabled, sep, header, hint}
local st = require("style")
local hot = require("hot")
local icons = require("icons")
local menu = {}

menu.open_items = nil   -- the open menu's items
menu.x, menu.y = 0, 0   -- its anchor: x its left, y its bottom ("up") or top ("down")
menu.dir = "up"
menu.width = nil
menu.owner = nil        -- the key of what opened it (its button)
menu.title = nil        -- a band down its left side (the Start menu's)

function menu.open(items, x, y, dir, owner, o)
  o = o or {}
  menu.open_items = items
  menu.x, menu.y, menu.dir = x, y, dir or "down"
  menu.owner = owner
  menu.width = o.width
  menu.title = o.title
  menu.header = o.header
  hot.focus = nil
  menu.pad = o.pad
end

function menu.close()
  menu.open_items = nil
  menu.owner = nil
end

function menu.is_open()
  return menu.open_items ~= nil
end

-- Drawn last: the menu's box and its items as zones (the window "menu").
function menu.draw()
  local items = menu.open_items
  if not items then return end
  local C = st.c
  local fs = st.fs(14)
  local ih = math.floor(st.lh(st.f.regular, fs) + st.px(12))
  local sh = st.px(9)
  local isz = st.px(20)
  local band = menu.title and st.px(30) or 0
  local w = menu.width or 0
  local hh = 0
  for _, it in ipairs(items) do
    if it.sep then
      hh = hh + sh
    elseif it.header then
      hh = hh + ih
      w = math.max(w, st.tw(st.f.bold, fs, it.header) + st.px(24) + band)
    else
      hh = hh + ih
      w = math.max(w, st.tw(st.f.regular, fs, it.label or "") + isz + st.px(44) + band + (it.hint and st.tw(st.f.regular, st.fs(12), it.hint) + st.px(16) or 0))
    end
  end
  local head = menu.header and st.px(44) or 0
  local h = hh + st.px(6) + head
  local scr = st.scr
  local x = math.floor(math.max(0, math.min(menu.x, scr.w - w - 2)))
  local y = menu.dir == "up" and menu.y - h or menu.y
  y = math.floor(math.max(0, math.min(y, scr.h - h)))
  hot.block(x, y, w, h, "menu")
  gfx.rect(x + st.px(4), y + st.px(5), w, h, "#00000040")
  gfx.rect(x, y, w, h, C.menu)
  st.frame(x, y, w, h, C.menu_line)
  gfx.rect(x + 1, y + 1, w - 2, 1, "#FFFFFF")
  if band > 0 then
    gfx.gradient(x + 1, y + 1, band, h - 2, C.title_a1, C.title_a2, true)
    -- the band's title, written upwards letter by letter is not possible: its words stacked at its foot instead
    local tfs = st.fs(13)
    local ty = y + h - st.px(10)
    for word in menu.title:gmatch("%S+") do
      ty = ty - st.lh(st.f.bolditalic, tfs)
    end
    for word in menu.title:gmatch("%S+") do
      st.text(st.f.bolditalic, tfs, x + 2, ty, band - 4, word, "#FFFFFFD0", "center")
      ty = ty + st.lh(st.f.bolditalic, tfs)
    end
  end
  local cy = y + st.px(3)
  if menu.header then
    gfx.gradient(x + band + 1, y + 1, w - band - 2, head, C.title_a1, C.title_a2, false)
    menu.header(x + band + 1, y + 1, w - band - 2, head)
    cy = cy + head
  end
  for i, it in ipairs(items) do
    if it.sep then
      gfx.rect(x + band + st.px(8), cy + sh / 2, w - band - st.px(16), 1, C.sep)
      gfx.rect(x + band + st.px(8), cy + sh / 2 + 1, w - band - st.px(16), 1, "#FFFFFF")
      cy = cy + sh
    elseif it.header then
      st.textv(st.f.bold, fs, x + band + st.px(12), cy, w - band - st.px(20), ih, it.header, C.ink2)
      cy = cy + ih
    else
      local key = "menu:" .. i .. ":" .. (it.label or "")
      local hov = hot.hover == key or hot.focus == key
      local dis = it.disabled
      if hov and not dis then gfx.rect(x + band + 2, cy, w - band - 4, ih, C.sel) end
      local col = dis and C.disabled or (hov and C.sel_text or C.ink)
      local ix = x + band + st.px(10)
      if it.icon then
        if it.icon_bg then
          icons.tile(it.icon, ix, cy + (ih - isz) / 2, isz, dis and "#9A9A9A" or it.icon_bg)
        else
          icons.draw(it.icon, ix, cy + (ih - isz) / 2, isz, col, math.max(1, st.u * 1.4))
        end
      end
      if it.check ~= nil then
        if it.check then
          local t = math.max(1.5, st.u * 2)
          gfx.line(ix + isz * 0.15, cy + ih * 0.5, ix + isz * 0.4, cy + ih * 0.72, t, col)
          gfx.line(ix + isz * 0.4, cy + ih * 0.72, ix + isz * 0.85, cy + ih * 0.28, t, col)
        end
      end
      local tx = ix + isz + st.px(10)
      st.textv(it.bold and st.f.bold or st.f.regular, fs, tx, cy, w - (tx - x) - st.px(10), ih, it.label or "", col)
      if it.hint then
        st.textv(st.f.regular, st.fs(12), x + band, cy, w - band - st.px(12), ih, it.hint, hov and C.sel_text or C.ink4, "right")
      end
      if not dis then
        hot.add({ key = key, x = x + band, y = cy, w = w - band, h = ih, win = "menu", click = function()
          menu.close()
          if it.action then it.action() end
        end, id = it.id })
      end
      cy = cy + ih
    end
  end
  menu.rect = { x = x, y = y, w = w, h = h }
  if menu.pad and not hot.find(hot.focus) then
    -- opened by the pad: the focus on its first item next frame
    menu.pad = nil
    menu.want_first = true
  end
end

return menu
