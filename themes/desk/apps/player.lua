-- The live view: the monitor's 3D view (gfx.view, the camera the monitor shows) in a video player's window, with the
-- session's clock and progress, the monitor's camera groups as the player's buttons (game.cameras) and the car watched
-- (the page's "view of" button). A press on the picture enlarges it as the game's own press on its view does.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local generic = require("generic")
local player = { icon = "camera", icon_bg = "#3B3F46", tint = "dark", bg = "#2B2F35", desk_icon = true }

function player.title(ctx)
  local cams = game.cameras()
  local cur = cams and cams.current and cams[cams.current]
  local s = txt.t("player.title", "Live view") .. " — " .. txt.t("player.app", "Video player")
  if cur then s = cur.name .. " — " .. txt.t("player.app", "Video player") end
  return s
end
function player.short() return txt.t("player.short", "Live view") end

local function find(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

local function vbutton(key, label, x, y, w, h, win, on, fn, o)
  o = o or {}
  local C = st.c
  local hov = hot.hover == key or hot.focus == key
  gfx.gradient(x, y, w, h, on and C.vbtn_on1 or (hov and "#7D858F" or C.vbtn1), on and C.vbtn_on2 or C.vbtn2)
  st.frame(x, y, w, h, C.ink)
  gfx.rect(x + 1, y + 1, w - 2, 1, "#FFFFFF30")
  if o.icon then
    local s = math.min(w, h) * 0.55
    icons.draw(o.icon, x + (w - s) / 2, y + (h - s) / 2, s, "#FFFFFF", math.max(1.2, st.u * 1.6))
  else
    st.textv(on and st.f.semi or st.f.regular, st.fs(13), x + 3, y, w - 6, h, label, o.dis and "#9AA0A8" or "#FFFFFF", "center")
  end
  if hot.focus == key then st.frame(x + 2, y + 2, w - 4, h - 4, "#FFFFFF") end
  if fn and not o.dis then
    hot.add({ key = key, x = x, y = y, w = w, h = h, win = win, click = fn, id = o.id, tip = o.tip })
  end
end

function player.draw(ctx, win, x, y, w, h, active)
  local C = st.c
  local page = ctx.page
  local pad = st.px(6)
  local bar_h = st.px(22)
  local btn_h = st.px(44)
  local vx, vy, vw, vh = x + pad, y + pad, w - 2 * pad, h - 2 * pad - bar_h - btn_h
  gfx.rect(vx, vy, vw, vh, C.view)
  local drawn = false
  if ctx.session and vw > 16 and vh > 16 then
    -- the 3D view keeps the game's own proportions: 4:3 to 16:9 in the box, centred
    drawn = gfx.view(vx, vy, vw, vh)
  end
  if not drawn then
    st.textv(st.f.regular, st.fs(13), vx, vy, vw, vh, txt.t("player.none", "Live view (drawn by the game during a session)"), C.ink5, "center")
  end
  -- a press on the picture: the game's press on its view (the expanded view)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and c.state ~= "disabled" and generic.art_of(c):find("blankbox") and (c.targets or {})[1] == "CHAT_EXPANDED" then
      W.zone(c, vx, vy, vw, vh, win, { focusable = false, tip = txt.t("player.enlarge", "Enlarge the picture") })
    end
  end
  -- the clock and the progress of the session
  local by = vy + vh + st.px(2)
  local ses = game.session()
  local hud = ctx.hud
  local clock = ses and ses.clock or ""
  local tclk = find(page, "APP_TEXTVALUE_CURRENTSESSIONTIME")
  if tclk and W.label_of(tclk) ~= "" then clock = W.label_of(tclk) end
  local status = find(page, "APP_TEXTVALUE_INSTANTREPLAYSTATUS")
  local stext = status and W.label_of(status) or ""
  if stext == "" then stext = txt.t("player.live", "LIVE") end
  local fs = st.fs(12)
  local cw = st.tw(st.f.mono, fs, clock ~= "" and clock or "0:00:00") + st.px(10)
  local sw = st.tw(st.f.mono, fs, stext) + st.px(10)
  st.textv(st.f.mono, fs, x + st.px(10), by, cw, bar_h, clock, "#DCE6F2")
  local px0, px1 = x + st.px(10) + cw, x + w - st.px(10) - sw
  local share = 0
  if hud and hud.laps_total and hud.laps_total > 0 then share = math.min(1, (hud.laps or 0) / hud.laps_total) end
  if px1 > px0 + st.px(20) then
    gfx.rect(px0, by + bar_h / 2 - st.px(3), px1 - px0, st.px(6), "#11161D")
    st.frame(px0, by + bar_h / 2 - st.px(3), px1 - px0, st.px(6), "#5A606A")
    gfx.gradient(px0 + 1, by + bar_h / 2 - st.px(3) + 1, (px1 - px0 - 2) * share, st.px(6) - 2, "#5B9BE0", "#2F5D9A")
  end
  st.textv(st.f.mono, fs, px1 + st.px(6), by, sw, bar_h, stext, "#DCE6F2")
  -- the buttons: the car watched, the camera groups
  local bh = st.px(30)
  local yb = y + h - pad - btn_h + (btn_h - bh) / 2
  local bx = x + st.px(10)
  local ch = find(page, "APP_BUTTON_REPLAYCHANGEVEHICLE")
  local drv = find(page, "APP_TEXTVALUE_REPLAYCURRENTDRIVER")
  if ch then
    local label = txt.label(W.label_of(ch))
    local bw = st.tw(st.f.regular, st.fs(13), label) + st.px(20)
    vbutton("w:" .. ch.id, label, bx, yb, bw, bh, win, false, function() ui.press(ch.id) end,
      { id = ch.state ~= "disabled" and ch.id or nil, dis = ch.state == "disabled", tip = ch.tooltip })
    bx = bx + bw + st.px(6)
    if drv then
      local dn = W.label_of(drv)
      local dw = math.min(st.tw(st.f.semi, st.fs(13), dn) + st.px(10), st.px(200))
      st.textv(st.f.semi, st.fs(13), bx, yb, dw, bh, dn, "#FFFFFF")
      bx = bx + dw + st.px(6)
    end
    gfx.rect(bx, yb + st.px(4), 1, bh - st.px(8), "#11161D")
    bx = bx + st.px(8)
  end
  local cams = game.cameras()
  local n = #cams
  if n > 0 then
    local room = x + w - st.px(10) - bx
    local cwid = math.min(st.px(120), (room - (n - 1) * st.px(4)) / n)
    if cwid >= st.px(40) then
      for i, cam in ipairs(cams) do
        vbutton("cam:" .. i, cam.name, bx, yb, cwid, bh, win, cams.current == i, function() game.camera(i) end, { dis = not cam.ok })
        bx = bx + cwid + st.px(4)
      end
    end
  end
end

return player
