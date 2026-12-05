-- The game's dialogs (its pages of the POPUPS layer: confirmations, names to type, messages) as Desk's message boxes:
-- an icon, the message, the edit box, the buttons in a row at the bottom right. A dialog with more (lists, spinners,
-- several boxes) keeps its widgets' places in the box, the generic layout's way.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local generic = require("generic")
local titles = require("titles")
local dialog = {}

-- A dialog's widgets by kind; simple: a message box can show it.
local function parts(page)
  local p = { texts = {}, buttons = {}, boxes = {}, others = {}, all = {} }
  local list = generic.content(page)
  for _, c in ipairs(list) do
    p.all[#p.all + 1] = c
    if c.type == "text" then p.texts[#p.texts + 1] = c
    elseif c.type == "button" or c.type == "toggle" then p.buttons[#p.buttons + 1] = c
    elseif c.type == "textbox" then p.boxes[#p.boxes + 1] = c
    elseif c.type ~= "picture" then p.others[#p.others + 1] = c end
  end
  table.sort(p.texts, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  table.sort(p.buttons, function(a, b) return a.x < b.x end)
  p.simple = #p.others == 0 and #p.boxes <= 1 and #p.buttons <= 4
  return p
end

-- Its size for a screen: {w, h} of the window (its title bar included).
function dialog.size(page)
  local p = parts(page)
  local th = st.px(30)
  if p.simple then
    local fs = st.fs(14)
    local w = st.px(460)
    for _, c in ipairs(p.texts) do
      w = math.max(w, math.min(st.tw(st.f.regular, fs, W.label_of(c)) + st.px(110), st.px(620)))
    end
    w = math.min(w, st.scr.safe.w - st.px(40))
    local tw = w - st.px(100)
    local lines = 0
    for _, c in ipairs(p.texts) do lines = lines + #st.wrap(st.f.regular, fs, txt.label(W.label_of(c)), tw) end
    local h = th + st.px(28) + math.max(lines, 2) * st.lh(st.f.regular, fs) + st.px(16)
    if #p.boxes > 0 then h = h + st.px(40) end
    h = h + st.px(56)
    return math.floor(w), math.floor(math.min(h, st.scr.h - st.px(60)))
  end
  local _, box = generic.content(page)
  local k = st.u
  local w = math.min(box.w * k + st.px(40), st.scr.safe.w - st.px(30))
  local h = math.min(box.h * k + st.px(40) + th, st.scr.h - st.px(60))
  return math.floor(math.max(w, st.px(360))), math.floor(math.max(h, st.px(200)))
end

-- The dialog's client area.
function dialog.draw(ctx, win, x, y, w, h)
  local page = ctx.page
  local C = st.c
  local p = parts(page)
  if not p.simple then
    generic.draw(page, x, y, w, h, win, { kmax = st.u * 1.4 })
    return
  end
  local fs = st.fs(14)
  local fam = titles.family(page)
  local ic = fam == "confirm" and "question" or (fam == "input" or fam == "newprofile") and "doc" or "info"
  local isz = st.px(36)
  local ix, iy = x + st.px(20), y + st.px(20)
  st.circle(ix + isz / 2, iy + isz / 2, isz / 2, fam == "confirm" and "#2F5D9A" or "#1E7F5C", 24)
  icons.draw(ic == "question" and "question" or ic == "info" and "info" or "doc", ix, iy, isz, "#FFFFFF", math.max(1.5, st.u * 2.4))
  local tx = ix + isz + st.px(20)
  local tw = x + w - st.px(20) - tx
  local ty = y + st.px(22)
  local lh = st.lh(st.f.regular, fs)
  for _, c in ipairs(p.texts) do
    for _, l in ipairs(st.wrap(st.f.regular, fs, txt.label(W.label_of(c)), tw)) do
      if ty + lh > y + h - st.px(90) then break end
      gfx.text(st.f.regular, fs, tx, ty, gfx.fit(st.f.regular, fs, l, tw), C.ink)
      ty = ty + lh
    end
  end
  for _, c in ipairs(p.boxes) do
    ty = math.max(ty + st.px(8), y + st.px(64))
    W.textbox(c, tx, ty, tw, st.px(28), win, { size = st.fs(14) })
    ty = ty + st.px(36)
  end
  -- the buttons: in a row, at the bottom right; the default one the page's Enter (else the last: the game puts its yes last)
  local bh = st.px(30)
  local by = y + h - bh - st.px(14)
  gfx.rect(x, by - st.px(12), w, 1, C.sep)
  local bws = {}
  local total = 0
  for i, c in ipairs(p.buttons) do
    local label = txt.label(W.label_of(c))
    if label == "" then label = txt.tr("OK") end
    bws[i] = math.max(st.px(110), st.tw(st.f.bold, fs, label) + st.px(28))
    total = total + bws[i] + st.px(8)
  end
  local bx = x + w - st.px(14) - total + st.px(8)
  for i, c in ipairs(p.buttons) do
    if c.type == "toggle" then
      W.toggle(c, bx, by, bws[i], bh, win, { as_button = true, size = fs })
    else
      local label = txt.label(W.label_of(c))
      local default = (page.enter ~= "" and c.name == page.enter) or (page.enter == "" and i == #p.buttons)
      W.button(c, bx, by, bws[i], bh, win, { default = default, size = fs, label = label ~= "" and label or txt.tr("OK") })
    end
    bx = bx + bws[i] + st.px(8)
  end
end

return dialog
