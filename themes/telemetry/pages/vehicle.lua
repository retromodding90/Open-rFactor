-- Telemetry's choice of the car (the design's): the car's band at the top (the 3D car of the showroom, large, between
-- its livery's arrows; its name, team, class and state at the left; the team's own pictures at the right), the page's
-- tabs (team and car, information, liveries, upgrades), and the page's lists and keys below in the theme's data tables,
-- in their places. Every page of the game with the showroom's car is drawn so (the career's, the multiplayer client's,
-- the first start's).
local M = { pages = { "VEHICLE_PAGE", "VEHICLE_PAGE_INFORMATION", "VEHICLE_PAGE_SKINS", "VEHICLE_PAGE_PARTS", "OWNED_VEHICLE_PAGE",
  "VEHICLE DEV ONLY", "CLIENT TEAM SELECT", "CLIENT_TEAM-SELECT_INFO", "CLIENT_TEAM-SELECT_PARTS", "CLIENT_TEAM-SELECT_SKINS",
  "CAREER_VEHICLE_SELECT", "FIRST_TIME_VEHICLE_PAGE_LISTBOX", "FIRST_VEHICLE_PAGE_INFORMATION_LISTBOX", "FIRST_VEHICLE_SKINS_LISTBOX" } }
local st, generic, frame, data, kit, C, F
local scr
local car_box = nil
local turning = false

function M.init(style, gen, fr, dat, kt)
  st, generic, frame, data, kit = style, gen, fr, dat, kt
  C, F = style.color, style.font
end

function M.resize(screen) scr = screen end

local function px(v) return st.px(scr.s, v) end
local function len(v) return st.len(scr.s, v) end
local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

local function band(page, ctx, x, y, w, h, big, compact)
  st.round_vgrad(x, y, w, h, big, px(10), 0, 0, "#14161A", "#121418")
  for lx = x + big, x + w - px(10), px(40) do gfx.rect(lx, y + 1, 1, h - 1, "#FFFFFF08") end
  gfx.rect(x, y + h - len(2), w, len(2), C.accent)
  local info = car.info() or {}
  local tx = x + (compact and px(24) or math.max(px(60), big * 0.7))
  local tw = compact and w * 0.4 or math.min(px(380), w * 0.28)
  local ty = y + px(22)
  gfx.text(F.medium, px(14), tx, ty, st.caps(lang.t("car.chosen", "The car")), C.label)
  local name = st.caps(info.name or "")
  local ns = st.fit_size(F.cond_x, px(38), name, tw)
  gfx.text(F.cond_x, ns, tx, ty + px(18), name, C.text)
  local _, nh = gfx.measure(F.cond_x, ns, "Ag")
  local ly = ty + px(24) + nh
  local fs = px(15)
  local function line(label, value)
    if not value or value == "" then return end
    local lt = st.caps(label)
    gfx.text(st.mono_font(lt, F.medium), px(13), tx, ly, lt, C.muted)
    local f = st.mono_font(value, F.medium)
    gfx.text(f, fs, tx + px(96), ly - px(1), gfx.fit(f, fs, value, tw - px(96)), C.text)
    ly = ly + fs * 1.6
  end
  line(lang.t("car.team", "Team"), info.team)
  line(lang.t("car.class", "Class"), info.classes and (info.classes:match("^([^,%s]+)") or info.classes))
  line(lang.t("car.livery", "Livery"), (info.skins or 0) > 0 and string.format("%d / %d  %s", math.max(1, info.skin or 1), info.skins, info.skin_name or "") or nil)
  local state = info.state == "owned" and lang.t("car.owned", "Owned") or info.state == "buy" and (lang.t("car.price", "Price") .. " " .. (info.price_text or "") .. " cr")
    or info.state == "locked" and lang.t("car.locked", "Locked") or nil
  -- the page's own line of the car's state (for sale, owned...)
  local cls_t
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_TEXTVALUE_CARCLASS" and not ctx.used[c.id] then cls_t = trim(generic.label_of(c)) ctx.used[c.id] = true end
  end
  line(lang.t("car.state", "State"), cls_t ~= nil and cls_t ~= "" and cls_t or state)
  -- the team's pictures (its logo, its name, its number: the car's own files) at the right
  local pics = {}
  for _, c in ipairs(page.controls) do
    if c.type == "picture" and (c.kind == "APP_PICTURE_TEAMPARENTDIRECTORYDEPENDENT" or c.kind == "APP_PICTURE_TEAMTHEMEDDISPLAY") then
      ctx.used[c.id] = true
      for _, im in ipairs(c.images or {}) do
        if im.file then pics[#pics + 1] = im break end
      end
    end
  end
  local pr_w = (not compact and #pics > 0) and math.min(px(220), w * 0.16) or 0
  local py = y + px(16)
  for _, im in ipairs(pics) do
    local ph = math.min((h - px(32)) / #pics - px(6), pr_w * im.h / math.max(1, im.w))
    local pw = ph * im.w / math.max(1, im.h)
    if pw > pr_w then pw, ph = pr_w, pr_w * im.h / math.max(1, im.w) end
    if ph > px(16) then
      gfx.game_image(im.name, x + w - px(24) - pr_w + (pr_w - pw) / 2, py, pw, ph)
      py = py + ph + px(6)
    end
  end
  -- the 3D car between the livery's arrows
  local cx0 = compact and x + w * 0.42 or tx + tw + px(20)
  local cx1 = x + w - px(24) - pr_w - px(10)
  local cy0, cy1 = y + px(8), y + h - px(8)
  local cw, ch = cx1 - cx0, cy1 - cy0
  car_box = nil
  local has_room = false
  for _, c in ipairs(page.controls) do
    if c.type == "showroom" then has_room = true ctx.used[c.id] = true end
  end
  if has_room and cw > px(100) and ch > px(60) then
    car.view(cx0, cy0, cw, ch, { dist = 3.0 * math.max(1, 2.3 / math.max(0.5, cw / ch)), height = 0.3 })
    car_box = { cx0, cy0, cw, ch }
    if (info.skins or 0) > 1 then
      local aw = px(30)
      for _, dir in ipairs({ -1, 1 }) do
        local ax = dir < 0 and cx0 or cx1 - aw
        local i = kit.key(ax, cy0 + ch / 2 - aw, aw, aw * 2, function() car.skin(dir) end)
        gfx.rect(ax, cy0 + ch / 2 - aw, aw, aw * 2, kit.hot(i) and "#FFFFFF20" or "#FFFFFF0A")
        local m = cy0 + ch / 2
        if dir < 0 then
          gfx.poly({ ax + aw * 0.7, m - aw * 0.4, ax + aw * 0.7, m + aw * 0.4, ax + aw * 0.3, m }, C.label)
        else
          gfx.poly({ ax + aw * 0.3, m - aw * 0.4, ax + aw * 0.7, m, ax + aw * 0.3, m + aw * 0.4 }, C.label)
        end
      end
    end
  end
end

function M.draw(page, ctx, passive)
  local p = ctx.panel
  local cls = scr.class
  local big = cls == "stacked" and px(40) or px(120)
  st.panel(p.x, p.y, p.w, p.h, big, px(10))
  local compact = cls == "compact" or cls == "stacked"
  local bh = math.floor(p.h * (cls == "stacked" and 0.34 or 0.42))
  band(page, ctx, p.x + 1, p.y + 1, p.w - 2, bh, big, compact)
  local cy = p.y + bh + px(10)
  if #ctx.subtabs > 0 then
    cy = frame.subtabs(ctx.subtabs, p.x + px(40), cy, p.w - px(80)) + px(10)
  end
  -- the page's other widgets (its lists, its keys) in their places below
  local inner = { x = p.x + px(30), y = cy, w = p.w - px(60), h = p.y + p.h - cy - px(12) }
  _G.generic_body(page, ctx.used, inner, passive, 2.0 * scr.s, 1.6)
end

function M.input(ev, page)
  if ev.type == "down" and ev.button == "left" then
    local i = kit.at(ev.x, ev.y)
    if not i and not ui.at(ev.x, ev.y) then
      local cb = car_box
      if cb and ev.x >= cb[1] and ev.y >= cb[2] and ev.x < cb[1] + cb[3] and ev.y < cb[2] + cb[4] then
        turning = true
        car.turn(true, ev.x, ev.y)
        return true
      end
    end
  elseif ev.type == "move" and turning then
    car.turn(true, ev.x, ev.y)
  elseif ev.type == "up" and turning then
    car.turn(false, ev.x, ev.y)
    turning = false
  elseif (ev.type == "pad") and (ev.button == "l1" or ev.button == "r1") then
    car.skin(ev.button == "l1" and -1 or 1)
    return true
  end
  return kit.input(ev, page)
end

return M
