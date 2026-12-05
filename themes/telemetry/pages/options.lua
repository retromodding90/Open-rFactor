-- Telemetry's settings pages (display, sound, realism, rules, controls, force feedback, in the menus and in a session;
-- the championship's and the multiplayer server's options): the family's tabs, the page's settings as the theme's sheet
-- (yellow labels, values between their keys, rails, lights), the five presets on a data screen at the right, the
-- controllers' test gauges when the interface gives them (game.inputs). A page with lists (the commands' assignments)
-- keeps the game's places in the panel.
local M = { pages = { "BASIC PAGE", "ADVDISPLAYWORLDPAGE", "ADVANCED SOUND", "ADVANCED DIFFICULTY", "ADVANCEDRULESPAGE",
  "ADVANCED CONTROLS MAPPING AND KEYBOARD", "ADVANCED CONTROL 1", "ADVANCED CONTROL 2", "ADVANCED CONTROL1_DEADZONE",
  "CONTROL 2 DEADZONE", "ADVANCED KEYBOARD", "FORCEFEEDBACK", "BASIC_IN_GAME", "DISPLAY_IN_GAME", "SOUND_IN_GAME",
  "DIFFICULTY_IN_GAME", "RULES_IN_GAME", "CONTROLS_MAPPING", "CONTROLLER_ONE", "CONTROLLER_TWO", "CONTROLLER_ONE_DEADZONE",
  "CONTROLLER_TWO_DEADZONE", "RATES", "FORCEFEEDBACK_IN_GAME", "CAREER_OPTIONS_SELECT", "MPRULESSETTINGS" } }
local st, generic, frame, data, kit, C, F
local sheet = require("sheet")
local scr

local PRESET = {
  APP_SPINBOX_GAMEOPT_BASICAUDIO = true, APP_SPINBOX_GAMEOPT_BASICDISPLAY = true, APP_SPINBOX_GAMEOPT_BASICCONTROLS = true,
  APP_SPINBOX_GAMEOPT_BASICRULES = true, APP_SPINBOX_GAMEOPT_DIFFICULTY = true,
}

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
  sheet.init(style, gen, dat, kt)
end

function M.resize(screen)
  scr = screen
  sheet.resize(screen)
end

local function px(v) return st.px(scr.s, v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

-- The page holds what a sheet cannot show (lists, text boxes, keys that are not the presets'): the game's places then.
local function complex(page, used)
  for _, c in ipairs(page.controls) do
    if not used[c.id] and not c.layer and not PRESET[c.kind] then
      if c.type == "list" or c.type == "textbox" or c.type == "timeline" then return true end
      if c.type == "button" and trim(generic.label_of(c)) ~= "" then return true end
    end
  end
  return false
end

-- The controllers' test gauges (game.inputs, when the interface has it): steering, throttle, brake, clutch.
local function gauges(x, y, w, h)
  if not game.inputs then return 0 end
  local ok, inp = pcall(game.inputs)
  if not ok or type(inp) ~= "table" then return 0 end
  local list = {}
  for _, k in ipairs({ "steer", "throttle", "brake", "clutch", "handbrake" }) do
    if inp[k] ~= nil then list[#list + 1] = { k, inp[k] } end
  end
  if #list == 0 then
    for k, v in pairs(inp) do
      if type(v) == "number" then list[#list + 1] = { k, v } end
    end
    table.sort(list, function(a, b) return a[1] < b[1] end)
  end
  if #list == 0 then return 0 end
  local _, hl = gfx.measure(F.cond_b, px(15), "Ag")
  local _, rl = gfx.measure(F.semi, px(14), "Ag")
  local step = math.max(px(30), rl + px(8))
  local gh = px(10) + hl + #list * step + px(8)
  if gh > h then return 0 end
  st.screen(x, y, w, gh, px(6))
  local top = kit.heading(x + px(12), y + px(6), w - px(24), lang.t("opt.test", "Controls test"), px(15)) + px(4)
  for i, it in ipairs(list) do
    local ry = top + (i - 1) * step
    local label = lang.t("opt.in." .. it[1], it[1])
    st.label(F.semi, px(14), x + px(12), ry, w * 0.3, px(22), label, C.label)
    local bx, bw = x + w * 0.32, w * 0.68 - px(14)
    gfx.rect(bx, ry + px(6), bw, px(10), "#2A0A0D")
    st.frame(bx, ry + px(6), bw, px(10), C.line)
    local v = it[2]
    if it[1] == "steer" then
      local m = bx + bw / 2
      gfx.rect(m, ry + px(4), 1, px(14), C.soft)
      if v >= 0 then gfx.rect(m, ry + px(7), bw / 2 * math.min(1, v), px(8), C.accent_glow)
      else gfx.rect(m + bw / 2 * math.max(-1, v), ry + px(7), -bw / 2 * math.max(-1, v), px(8), C.accent_glow) end
    else
      gfx.rect(bx + 1, ry + px(7), (bw - 2) * math.max(0, math.min(1, v)), px(8), it[1] == "throttle" and C.good or C.accent_glow)
    end
  end
  return gh + px(10)
end

function M.draw(page, ctx, passive)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local cy = _G.telemetry_subtabs(ctx, p, big)
  -- the presets at the right (standard and wider) or under (compact, portrait)
  local has_preset = false
  for _, c in ipairs(page.controls) do
    if PRESET[c.kind] and not ctx.used[c.id] then has_preset = true end
  end
  -- a page of presets only (the settings' first page): the presets are its sheet, the test gauges at the right
  local only_presets = has_preset
  for _, c in ipairs(page.controls) do
    if (c.type == "spinner" or c.type == "slider" or c.type == "check") and not PRESET[c.kind] and not ctx.used[c.id] and not c.layer then
      only_presets = false
    end
  end
  if only_presets then
    local gw = (cls ~= "stacked" and cls ~= "compact") and math.min(px(480), p.w * 0.32) or 0
    local x0, w0 = p.x + px(36), p.w - px(56) - (gw > 0 and gw + px(20) or 0)
    local y1 = p.y + p.h - px(16)
    if gw > 0 then gauges(p.x + p.w - px(20) - gw, cy, gw, y1 - cy) end
    local head
    for _, c in ipairs(page.controls) do
      if c.type == "text" and c.x >= 600 and c.y >= 320 and c.y <= 360 and trim(generic.label_of(c)) ~= "" then head = c end
    end
    local hy = cy + px(10)
    if head then
      ctx.used[head.id] = true
      hy = kit.heading(x0, hy, w0, trim(generic.label_of(head)), px(22)) + px(14)
    end
    sheet.draw(page, ctx.used, x0, hy, w0, math.min(y1 - hy - px(40), px(300)), { skip = function(c) return not PRESET[c.kind] end, colw = px(560) })
    kit.leftovers(page, ctx.used, x0, y1 - px(34), w0, px(28))
    return
  end
  local side = (has_preset and cls ~= "stacked" and cls ~= "compact") and math.min(px(480), p.w * 0.32) or 0
  local x0, w0 = p.x + px(36), p.w - px(56) - (side > 0 and side + px(20) or 0)
  local y1 = p.y + p.h - px(16)
  if side > 0 then
    local sx = p.x + p.w - px(20) - side
    local gh = gauges(sx, cy, side, (y1 - cy) * 0.45)
    st.screen(sx, cy + gh, side, y1 - cy - gh, px(8))
    -- the presets' heading: the page's own text ("basic options")
    local head
    for _, c in ipairs(page.controls) do
      if c.type == "text" and c.x >= 600 and c.y >= 320 and c.y <= 360 and trim(generic.label_of(c)) ~= "" then head = c end
    end
    local hy = cy + gh + px(10)
    if head then
      ctx.used[head.id] = true
      hy = kit.heading(sx + px(14), hy, side - px(28), trim(generic.label_of(head)), px(17)) + px(6)
    end
    sheet.draw(page, ctx.used, sx + px(8), hy, side - px(16), y1 - hy - px(10), { skip = function(c) return not PRESET[c.kind] end, colw = px(300) })
  elseif has_preset then
    local bh = math.floor((y1 - cy) * 0.36)
    sheet.draw(page, ctx.used, x0, y1 - bh, p.w - px(72), bh, { skip = function(c) return not PRESET[c.kind] end, colw = px(380) })
    y1 = y1 - bh - px(10)
  end
  local inner = { x = x0, y = cy, w = w0, h = y1 - cy }
  if complex(page, ctx.used) then
    _G.generic_body(page, ctx.used, inner, passive, 2.0 * scr.s, 1.5)
  else
    local drawn = sheet.draw(page, ctx.used, inner.x, inner.y, inner.w, inner.h - px(36), { skip = function(c) return PRESET[c.kind] end })
    kit.leftovers(page, ctx.used, inner.x, inner.y + inner.h - px(30), inner.w, px(28))
    if not drawn then _G.generic_body(page, ctx.used, inner, passive, 2.0 * scr.s, 1.5) end
  end
end

function M.input(ev, page)
  return kit.input(ev, page)
end

return M
