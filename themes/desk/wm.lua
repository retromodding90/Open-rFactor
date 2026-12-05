-- The window manager: Desk's windows (the game's page, the theme's own programs), their order, their title bars with
-- their buttons, dragging, minimising to the taskbar, maximising. Every window opens at its place of the layout (the
-- screen's class, the page shown); the player may move it by its title bar, the layout comes back when the screen
-- changes size.
--   win = {key, title, icon, tint ("blue", "gray", "green", "dark"), x, y, w, h, min, max, can_min, can_max, can_close,
--          on_close(), draw(win, x, y, w, h) (its client area), task (the taskbar's label), modal}
local st = require("style")
local hot = require("hot")
local icons = require("icons")
local wm = {}

wm.list = {}          -- the windows, the bottom one first
wm.area = { x = 0, y = 0, w = 800, h = 600 }   -- the desktop's area (the safe zone above the taskbar)
wm.drag = nil         -- {win, dx, dy}

function wm.get(key)
  for _, w in ipairs(wm.list) do
    if w.key == key then return w end
  end
end

-- A window of that key: created with spec (its place: spec.place(), a function giving x, y, w, h), else updated.
function wm.ensure(key, spec)
  local w = wm.get(key)
  if not w then
    w = { key = key }
    for k, v in pairs(spec) do w[k] = v end
    if w.place then w.x, w.y, w.w, w.h = w.place() end
    if spec.below then
      table.insert(wm.list, 1, w)
    else
      wm.list[#wm.list + 1] = w
    end
    w.born = sys.frame()
  else
    for k, v in pairs(spec) do
      if k ~= "x" and k ~= "y" and k ~= "w" and k ~= "h" and k ~= "min" and k ~= "max" then w[k] = v end
    end
  end
  return w
end

function wm.remove(key)
  for i, w in ipairs(wm.list) do
    if w.key == key then
      table.remove(wm.list, i)
      return
    end
  end
end

-- Every window back at its place of the layout (a new screen size, another scene).
function wm.relayout()
  for _, w in ipairs(wm.list) do
    if w.place then
      w.x, w.y, w.w, w.h = w.place()
      w.max = false
    end
    w.moved = false
  end
end

function wm.front(win)
  for i, w in ipairs(wm.list) do
    if w == win then
      table.remove(wm.list, i)
      wm.list[#wm.list + 1] = w
      break
    end
  end
  win.min = false
end

-- The active window: the top one shown (a modal one first).
function wm.active()
  for i = #wm.list, 1, -1 do
    local w = wm.list[i]
    if not w.min and w.modal then return w end
  end
  for i = #wm.list, 1, -1 do
    local w = wm.list[i]
    if not w.min then return w end
  end
end

-- The rectangle a window is drawn in: its own, or the desktop when maximised; kept on the desktop.
function wm.rect(w)
  if w.max then return wm.area.x, wm.area.y, wm.area.w, wm.area.h end
  local a = wm.area
  local ww, hh = math.min(w.w, a.w), math.min(w.h, a.h)
  local x = math.max(a.x - ww + st.px(80), math.min(w.x, a.x + a.w - st.px(80)))
  local y = math.max(a.y, math.min(w.y, a.y + a.h - st.px(30)))
  return math.floor(x), math.floor(y), math.floor(ww), math.floor(hh)
end

function wm.title_h()
  return st.px(30)
end

local TINTS = {
  blue = { "title_a1", "title_a2" }, gray = { "title_i1", "title_i2" }, green = { "title_g1", "title_g2" },
  dark = { "title_d1", "title_d2" },
}

-- A small button of a title bar: "min", "max", "close".
local function title_button(kind, x, y, w, h, win)
  local C = st.c
  local key = "t:" .. win.key .. ":" .. kind
  local hov = hot.hover == key or hot.focus == key
  if kind == "close" then
    st.face(x, y, w, h, hov and "#FF9090" or C.close1, C.close2, C.close_border)
    local m = math.floor(h * 0.3)
    gfx.line(x + w / 2 - m, y + m, x + w / 2 + m, y + h - m, math.max(1.5, st.u * 2), "#FFFFFF")
    gfx.line(x + w / 2 + m, y + m, x + w / 2 - m, y + h - m, math.max(1.5, st.u * 2), "#FFFFFF")
  else
    st.face(x, y, w, h, hov and "#FFFFFF" or C.tbtn1, C.tbtn2, C.win_border)
    local t = math.max(1, math.floor(st.u * 2))
    if kind == "min" then
      gfx.rect(x + w * 0.3, y + h * 0.68, w * 0.4, t, C.ink)
    else
      st.frame(x + w * 0.3, y + h * 0.25, w * 0.4, h * 0.5, C.ink, t)
    end
  end
  hot.add({ key = key, x = x, y = y, w = w, h = h, win = win, focusable = false, click = function()
    if kind == "close" then
      if win.on_close then win.on_close(win) end
    elseif kind == "min" then
      win.min = true
    else
      win.max = not win.max
    end
  end })
end

-- One window: its shadow, its frame, its title bar, its client area (win.draw).
function wm.draw_window(win, active)
  local C = st.c
  local x, y, w, h = wm.rect(win)
  win.rx, win.ry, win.rw, win.rh = x, y, w, h
  hot.block(x, y, w + st.px(6), h + st.px(8), win)
  if not win.max then st.shadow(x, y, w, h) end
  gfx.rect(x, y, w, h, win.bg or C.win)
  st.frame(x, y, w, h, C.win_border)
  gfx.rect(x + 1, y + 1, w - 2, 1, "#FFFFFF")
  -- the title bar
  local th = wm.title_h()
  local tint = TINTS[active and (win.tint or "blue") or "gray"]
  if active and win.tint == "gray" then tint = TINTS.blue end
  if win.tint == "green" or win.tint == "dark" then tint = TINTS[win.tint] end
  gfx.gradient(x + 1, y + 1, w - 2, th - 1, C[tint[1]], C[tint[2]], false)
  if not active then gfx.rect(x + 1, y + 1, w - 2, th - 1, "#FFFFFF22") end
  local bw, bh = st.px(24), st.px(20)
  local by = y + 1 + math.floor((th - 1 - bh) / 2)
  local bx = x + w - st.px(4) - bw
  local buttons = {}
  if win.can_close ~= false then buttons[#buttons + 1] = "close" end
  if win.can_max then buttons[#buttons + 1] = "max" end
  if win.can_min ~= false then buttons[#buttons + 1] = "min" end
  for _, k in ipairs(buttons) do
    title_button(k, bx, by, bw, bh, win)
    bx = bx - bw - st.px(4)
  end
  local ix = x + st.px(8)
  local isz = st.px(16)
  if win.icon then
    st.round(ix, y + 1 + (th - 1 - isz) / 2, isz, isz, st.px(3), win.icon_bg or "#F07A1A")
    icons.draw(win.icon, ix, y + 1 + (th - 1 - isz) / 2, isz, "#FFFFFF", math.max(1, st.u * 1.3))
    ix = ix + isz + st.px(8)
  end
  local fs = st.fs(14)
  st.textv(st.f.semi, fs, ix, y + 1, bx + bw - ix - st.px(6), th - 1, win.title or "", "#FFFFFF")
  -- the title bar takes the pointer to move the window (a double click maximises it)
  if not win.max then
    hot.add({ key = "t:" .. win.key .. ":bar", x = x, y = y, w = bx + bw - x, h = th, win = win, focusable = false,
      click = function(fx, fy, ev)
        local now = sys.time()
        if win.can_max and win.last_click and now - win.last_click < 0.35 then
          win.max = true
          win.last_click = nil
          return
        end
        win.last_click = now
        if ev then wm.drag = { win = win, dx = ev.x - x, dy = ev.y - y } end
      end })
  else
    hot.add({ key = "t:" .. win.key .. ":bar", x = x, y = y, w = bx + bw - x, h = th, win = win, focusable = false,
      click = function()
        local now = sys.time()
        if win.last_click and now - win.last_click < 0.35 then win.max = false end
        win.last_click = now
      end })
  end
  -- the client area
  local cx, cy, cw, ch = x + 1, y + th, w - 2, h - th - 1
  hot.clip(cx, cy, cw, ch)
  st.push_clip(cx, cy, cw, ch)
  if win.draw then win.draw(win, cx, cy, cw, ch, active) end
  st.pop_clip()
  hot.clip(nil)
end

-- Every window shown, the bottom one first; the active one in the active colours.
function wm.draw_all()
  local act = wm.active()
  for _, w in ipairs(wm.list) do
    if not w.min then wm.draw_window(w, w == act) end
  end
end

-- The pointer moved: a window dragged follows it.
function wm.move(ev)
  local d = wm.drag
  if not d then return false end
  local w = d.win
  w.x, w.y = ev.x - d.dx, ev.y - d.dy
  w.moved = true
  return true
end

function wm.release()
  local d = wm.drag
  wm.drag = nil
  if d and d.win.moved and d.win.key ~= "page" and d.win.key ~= "dialog" then
    require("persist").save_window(d.win, wm.area)
  end
end

return wm
