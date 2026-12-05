-- The getting-started note: how Desk works, a tip at a time (the user's wish: the way to the track always in sight).
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local tips = { icon = "info", icon_bg = "#B8A020", tint = "gray", bg = "#FFFFE1", can_max = false }

local TIPS = {
  { "tip.1", "The green button in the taskbar always leads to the track: in the menus it loads the circuit, at the monitor it puts you in the car." },
  { "tip.2", "The icons on the desktop open with a single click. The Start menu, at the bottom left, lists everything too." },
  { "tip.3", "Move a window by its title bar; a double click on it fills the desktop. Start, \"Tidy the windows\", puts them back." },
  { "tip.4", "At the monitor, the spreadsheet lists the times (a click on a row watches that car), the player shows it, the console tells the race." },
  { "tip.5", "With a pad: the d-pad moves between the buttons, Cross presses, Triangle opens Start, Square is the green button, L1 and R1 change window." },
  { "tip.6", "The notes keep your best laps of this run; click them and type your own lines." },
}
local n = 1
local about = false

function tips.title() return about and txt.t("tips.about_title", "About Desk") or txt.t("tips.title", "Getting started") end
function tips.short() return txt.t("tips.short", "Getting started") end
function tips.restart() n, about = 1, false end
function tips.about() about = true end

function tips.draw(ctx, win, x, y, w, h, active)
  local C = st.c
  gfx.rect(x, y, w, h, C.tip)
  local fs = st.fs(13)
  local pad = st.px(12)
  local isz = st.px(18)
  st.circle(x + pad + isz / 2, y + pad + isz / 2, isz / 2, "#1E4E8C", 16)
  icons.draw("info", x + pad, y + pad, isz, "#FFFFFF", math.max(1.2, st.u * 1.6))
  local head = about and "Desk" or txt.t("tips.head", "Did you know?")
  st.textv(st.f.bold, st.fs(14), x + pad + isz + st.px(8), y + pad, w - 2 * pad - isz, isz, head, C.ink)
  local body
  if about then
    body = txt.t("tips.about", "Desk, a menu theme of Open-rFactor: the game's pages as the windows of a desktop of its own. Every button acts as the game's.")
  else
    body = txt.t(TIPS[n][1], TIPS[n][2])
  end
  local ty = y + pad + isz + st.px(8)
  local lh = st.lh(st.f.regular, fs)
  local bh = st.px(26)
  for _, l in ipairs(st.wrap(st.f.regular, fs, body, w - 2 * pad)) do
    if ty + lh > y + h - bh - st.px(10) then break end
    gfx.text(st.f.regular, fs, x + pad, ty, l, C.ink)
    ty = ty + lh
  end
  local by = y + h - bh - st.px(8)
  local label = txt.t("tips.next", "Next tip")
  local bw = W.bw(label, fs, "forward")
  if not about then
    st.text(st.f.regular, st.fs(12), x + pad, by + st.px(5), w * 0.4, string.format("%d / %d", n, #TIPS), C.ink4)
  end
  W.tbutton("tips:next", label, x + w - pad - bw, by, bw, bh, win, function()
    if about then about = false else n = n % #TIPS + 1 end
  end, { icon = "forward", size = fs })
end

return tips
