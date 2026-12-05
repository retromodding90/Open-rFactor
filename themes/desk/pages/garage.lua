-- The garage as the mock-up's "Settings" window: the garage's pages in a tree on the left (the game's tabs), the setup
-- as a property grid (grid.lua: "Property | Left | Right", its sections, the values the page writes on each row), the
-- setups' files as an explorer (the folders, the files, load, save, default, factory), and the way to the track at the
-- bottom right. Every widget acts as the game's own.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local generic = require("generic")
local grid = require("grid")
local desk = require("desk")
local garage = {}

local function is_tab(c)
  return c.type == "button" and not c.layer and generic.art_of(c):find("b_tab") ~= nil
end

-- The tab row's y (the game's tabs) and the label of the page shown among them.
local function tabs_of(page)
  local tabs, ty = {}, nil
  for _, c in ipairs(page.controls) do
    if is_tab(c) then
      tabs[#tabs + 1] = c
      ty = c.y
    end
  end
  local current = nil
  if ty then
    for _, c in ipairs(page.controls) do
      if c.type == "text" and not c.layer and math.abs(c.y - ty) <= 4 and W.label_of(c) ~= "" then current = c end
    end
  end
  return tabs, current, ty
end

-- The tree: the car, then the garage's pages (the tabs, the page shown selected), in the game's order of the tabs.
local function tree(ctx, win, x, y, w, h, tabs, current)
  local C = st.c
  gfx.rect(x, y, w, h, C.field)
  gfx.rect(x + w - 1, y, 1, h, C.sep)
  local fs = st.fs(13)
  local rh = math.floor(st.lh(st.f.regular, fs) * 1.6)
  local ry = y + st.px(6)
  local info = game.car()
  st.tri("down", x + st.px(8), ry + (rh - st.px(9)) / 2, st.px(9), C.ink3)
  icons.draw("car", x + st.px(20), ry + (rh - st.px(16)) / 2, st.px(16), C.blue, math.max(1, st.u * 1.3))
  st.textv(st.f.semi, fs, x + st.px(40), ry, w - st.px(46), rh, info and info.name or txt.t("page.garage", "Garage"), C.ink)
  ry = ry + rh
  local items = {}
  for _, c in ipairs(tabs) do items[#items + 1] = { c = c, x = c.x } end
  if current then items[#items + 1] = { cur = current, x = current.x } end
  table.sort(items, function(a, b) return a.x < b.x end)
  for _, it in ipairs(items) do
    local label = txt.label(W.label_of(it.c or it.cur))
    local sel = it.cur ~= nil
    local key = it.c and ("w:" .. it.c.id) or "garage:cur"
    if sel then gfx.rect(x + st.px(22), ry, w - st.px(26), rh, C.sel)
    elseif hot.hover == key or hot.focus == key then gfx.rect(x + st.px(22), ry, w - st.px(26), rh, "#E8EEF6") end
    icons.draw(sel and "tune" or "doc", x + st.px(26), ry + (rh - st.px(16)) / 2, st.px(16), sel and "#FFFFFF" or C.blue, math.max(1, st.u * 1.3))
    st.textv(st.f.regular, fs, x + st.px(48), ry, w - st.px(54), rh, label, sel and C.sel_text or C.ink)
    if hot.focus == key then st.frame(x + st.px(22), ry, w - st.px(26), rh, sel and "#FFFFFF" or C.focus) end
    if it.c then W.zone(it.c, x + st.px(22), ry, w - st.px(26), rh, win, { tip = it.c.tooltip }) end
    ry = ry + rh
  end
end

-- The setups' explorer (BASIC GARAGE SETUPS): the strategy's grid on top, the folders and the files, their buttons.
local function explorer(ctx, win, x, y, w, h)
  local C = st.c
  local page = ctx.page
  local fs = st.fs(13)
  local folders, files, toggle
  local texts = {}
  local buttons = {}
  for _, c in ipairs(page.controls) do
    if not c.layer then
      if c.kind == "APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERLIST" then folders = c
      elseif c.kind == "APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERCONTENTDISPLAY" then files = c
      elseif c.type == "toggle" then toggle = c
      elseif c.type == "button" and not is_tab(c) then buttons[#buttons + 1] = c
      elseif c.type == "text" and (c.kind or ""):find("^APP_TEXTVALUE") then texts[#texts + 1] = c end
    end
  end
  -- the strategy: the spinners as a grid (the tyres' rows, the fuel, the stops)
  local _, current = tabs_of(page)
  local rows = grid.rows(page, function(c)
    return c.type == "toggle" or c == current or (c.type == "text" and folders and c.y >= folders.y - 30)
  end)
  local fsh = st.lh(st.f.regular, fs)
  local gh = math.min(h * 0.42, (#rows + 1) * (fsh + st.px(10)) + st.px(4))
  local ok = grid.draw(page, x, y, w, gh, win, { rows = rows })
  if not ok then return false end
  local ty = y + gh + st.px(10)
  -- the tool bar of the files
  local bh = st.px(28)
  local bx = x
  table.sort(buttons, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  for _, c in ipairs(buttons) do
    local label = txt.label(W.label_of(c))
    local bw = W.bw(label, fs, nil)
    if bx + bw > x + w then break end
    W.button(c, bx, ty, bw, bh, win, { size = fs, label = label, icon = nil })
    bx = bx + bw + st.px(6)
  end
  if toggle then
    local label = txt.label(W.label_of(toggle))
    local bw = W.bw(label, fs)
    W.toggle(toggle, x + w - bw, ty, bw, bh, win, { as_button = true, size = fs })
  end
  ty = ty + bh + st.px(8)
  -- the current setup and the favourite one
  local th = 0
  for _, t in ipairs(texts) do th = th + st.lh(st.f.regular, st.fs(12)) end
  local lh = h - (ty - y) - th - st.px(6)
  local lw = (w - st.px(10)) / 2
  if folders then W.list(folders, x, ty, lw, lh, win, { header = { txt.t("garage.folders", "Folders") }, size = fs }) end
  if files then W.list(files, x + lw + st.px(10), ty, lw, lh, win, { header = { txt.t("garage.files", "Setups") }, icon = "doc", size = fs,
    empty = txt.t("garage.nofile", "(no setup in this folder)") }) end
  local yy = ty + lh + st.px(4)
  for _, t in ipairs(texts) do
    st.text(st.f.regular, st.fs(12), x, yy, w, W.label_of(t), C.ink2)
    yy = yy + st.lh(st.f.regular, st.fs(12))
  end
  return true
end

function garage.title(ctx)
  local c = game.car()
  local tabs, current = tabs_of(ctx.page)
  local t = current and txt.label(W.label_of(current)) or txt.t("page.garage", "Garage")
  return txt.t("page.garage", "Garage") .. " — " .. t .. (c and c.name ~= "" and (" · " .. c.name) or "")
end

function garage.draw(ctx, win, x, y, w, h)
  local C = st.c
  local page = ctx.page
  local tabs, current = tabs_of(page)
  local tw = math.floor(math.min(st.px(220), w * 0.24))
  local foot = st.px(48)
  tree(ctx, win, x, y, tw, h, tabs, current)
  local cx, cy, cw, ch = x + tw + st.px(12), y + st.px(10), w - tw - st.px(24), h - foot - st.px(14)
  local ok
  if page.name == "BASIC GARAGE SETUPS" then
    ok = explorer(ctx, win, cx, cy, cw, ch)
  elseif page.name ~= "ADVANCED PAGE 7 GARAGE" then
    ok = grid.draw(page, cx, cy, cw, ch, win, { skip = function(c) return c == current end })
  end
  if not ok then
    -- the generic layout for the rest (the estimates of the basic page), the tabs being the tree's
    generic.draw(page, cx, cy, cw, ch, win, { filter = function(c)
      if is_tab(c) then return false end
      if current and c == current then return false end
      return true
    end })
  end
  -- the foot: the way to the track
  local fy = y + h - foot
  gfx.rect(x + tw, fy, w - tw, 1, C.sep)
  local d = ctx.drive
  local label = txt.t("garage.go", "Take the track")
  local bw = math.max(st.px(160), W.bw(label, st.fs(14), "play", true))
  local bh = st.px(32)
  W.tbutton("garage:go", label, x + w - st.px(12) - bw, fy + (foot - bh) / 2, bw, bh, win, function() d.act() end,
    { default = true, icon = "play", icon_color = C.good, size = st.fs(14), disabled = not d.ok })
  st.textv(st.f.regular, st.fs(12), x + tw + st.px(12), fy, w - tw - bw - st.px(36), foot,
    txt.t("garage.hint", "The arrows of a value change it; the wheel of the mouse too."), C.ink3)
  return true
end

function garage.register(L)
  for _, n in ipairs({ "BASIC GARAGE SETUPS", "ADVANCED PAGE 7 GARAGE", "ADVANCEDGARAGEPAGE5", "ADVANCED PAGE 6 (DAMPERS)", "ADVANCEDGARAGEPAGE1" }) do
    L[n] = garage
  end
  garage.tree = false
end

return garage
