-- The monitor (MONITORPAGE) as four windows, the mock-up's: the timing spreadsheet, the live view and the race console
-- (apps/*.lua draw the page's grid, view and chat there), and the page's own window, "Your car": the session's line,
-- the car's meters (game.hud, game.standings) and the page's buttons, DRIVE the default one (also the taskbar's green
-- button).
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local generic = require("generic")
local monitor = { no_menubar = true, no_toolbar = true }

local function find(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

-- A meter: a fieldset with its value and its bar of blocks (the mock-up's).
local function meter(x, y, w, h, label, value, share, color)
  local C = st.c
  local fs = st.fs(13)
  local lh = st.lh(st.f.semi, fs)
  local ty = y + lh / 2
  st.frame(x, ty, w, h - lh / 2, C.sep2)
  local lw = math.min(st.tw(st.f.semi, fs, label) + st.px(8), w - st.px(16))
  gfx.rect(x + st.px(6), ty - 1, lw, 3, C.win)
  st.text(st.f.semi, fs, x + st.px(10), y, lw, label, C.ink)
  local vfs = st.fs(18)
  st.text(st.f.mono, vfs, x + st.px(10), y + lh + st.px(2), w - st.px(20), value, C.ink)
  local by = y + lh + st.px(2) + st.lh(st.f.mono, vfs) + st.px(4)
  local bh = math.min(st.px(16), y + h - by - st.px(8))
  if bh > 4 and share then
    st.sunken(x + st.px(10), by, w - st.px(20), bh)
    st.blocks(x + st.px(12), by + 2, w - st.px(24), bh - 4, share, color)
  end
end

function monitor.title(ctx)
  local c = game.car()
  return txt.t("mon.yourcar", "Your car") .. (c and c.name ~= "" and (" — " .. c.name) or "")
end

function monitor.place(ctx, layout)
  return layout.get("actions")
end

function monitor.draw(ctx, win, x, y, w, h)
  local C = st.c
  local page = ctx.page
  local pad = st.px(12)
  local fs = st.fs(13)
  -- the session's line: its name, its clock, the circuit, the weather
  local ses = game.session()
  local parts = {}
  local tses = find(page, "APP_TEXTVALUE_CURRENTSESSION")
  local tclk = find(page, "APP_TEXTVALUE_CURRENTSESSIONTIME")
  if tses and W.label_of(tses) ~= "" then parts[#parts + 1] = W.label_of(tses) elseif ses.name then parts[#parts + 1] = ses.name end
  if tclk and W.label_of(tclk) ~= "" then parts[#parts + 1] = W.label_of(tclk) end
  local tr = game.track()
  if tr and tr.name ~= "" then parts[#parts + 1] = tr.name end
  local hud0 = ctx.hud
  for _, s0 in ipairs(ctx.standings or {}) do
    if s0.player then parts[#parts + 1] = string.format("P%d / %d", s0.pos, #ctx.standings) end
  end
  if hud0 and hud0.laps_total and hud0.laps_total > 0 then parts[#parts + 1] = txt.f("mon.lapof", "lap {1} / {2}", hud0.laps or 0, hud0.laps_total) end
  local wx = game.weather()
  if wx and wx.now then parts[#parts + 1] = txt.trim(wx.now) .. (wx.air and (" · " .. txt.trim(wx.air)) or "") end
  local lh = st.lh(st.f.semi, fs)
  st.text(st.f.semi, fs, x + pad, y + st.px(8), w - 2 * pad, table.concat(parts, "  ·  "), C.ink2)
  local top = y + st.px(8) + lh + st.px(8)
  -- the page's buttons (laid out first: the meters take what is left), DRIVE the default one
  local hud = ctx.hud
  local bh = st.px(30)
  local bfs = st.fs(13)
  local list = {}
  local drive = find(page, "APP_BUTTON_TOREALTIME")
  for _, c in ipairs(page.controls) do
    local k = c.kind or ""
    local tg = (c.targets or {})[1]
    if c.type == "button" and c.state ~= "disabled" and not c.layer and W.label_of(c) ~= "" and tg ~= "MONITORPAGE" and tg ~= "CHAT_EXPANDED"
      and k ~= "APP_BUTTON_REPLAYCHANGEVEHICLE" then
      list[#list + 1] = c
    end
  end
  local back = find(page, "APP_BUTTON_BACKTOMAIN")
  if back then table.insert(list, 1, back) end
  local dlabel = drive and txt.label(W.label_of(drive)) or ""
  local dw = drive and math.max(st.px(130), W.bw(dlabel, st.fs(14), "play", true)) or 0
  -- the rows from the bottom one (DRIVE at its right end), each as wide as the window lets it be
  local avail = w - 2 * pad
  local rows = { { room = avail - (drive and dw + st.px(8) or 0) } }
  for _, c in ipairs(list) do
    local label = txt.label(W.label_of(c))
    local bw = math.min(math.max(st.px(96), W.bw(label, bfs)), avail)
    local r = rows[#rows]
    if bw > r.room and #r > 0 then
      r = { room = avail }
      rows[#rows + 1] = r
    end
    r[#r + 1] = { c = c, label = label, w = bw }
    r.room = r.room - bw - st.px(6)
  end
  local buttons_h = #rows * (bh + st.px(6)) + st.px(14)
  local mh = math.min(y + h - buttons_h - top - st.px(6), st.px(92))
  local cols = 4
  local mw = (w - 2 * pad - (cols - 1) * st.px(10)) / cols
  if mh >= st.px(54) then
    -- the mock-up's four meters: the fuel, the tyres, the engine, the damage (game.hud's numbers of the player's car)
    local fuel = hud and hud.fuel or nil
    local fuel_text = "—"
    if hud and hud.fuel_l then fuel_text = string.format("%.0f L", hud.fuel_l)
    elseif fuel then fuel_text = string.format("%d %%", math.floor(fuel * 100 + 0.5)) end
    meter(x + pad, top, mw, mh, txt.t("mon.fuel", "Fuel"), fuel_text, fuel or 0, C.blue)
    local wear, nw = 0, 0
    for _, t in ipairs(hud and hud.tyres or {}) do
      if t.wear then wear, nw = wear + t.wear, nw + 1 end
    end
    local tyre_share = nw > 0 and wear / nw or nil
    meter(x + pad + (mw + st.px(10)), top, mw, mh, txt.t("mon.tyres", "Tyres"),
      tyre_share and string.format("%d %%", math.floor(tyre_share * 100 + 0.5)) or "—", tyre_share or 0, C.good)
    local water = hud and hud.water
    meter(x + pad + 2 * (mw + st.px(10)), top, mw, mh, txt.t("mon.engine", "Engine temp."),
      water and string.format("%.0f °C", water) or "—", water and math.min(1, water / 120) or 0, C.warn)
    local dmg = hud and ((hud.wheels_off and hud.wheels_off > 0) or (hud.suspension_damage and hud.suspension_damage > 0) or hud.body_damaged)
    local dmg_text = hud and hud.tyres and (dmg and txt.t("mon.damaged", "Damaged") or txt.t("mon.nodamage", "None")) or "—"
    meter(x + pad + 3 * (mw + st.px(10)), top, mw, mh, txt.t("mon.damage", "Damage"), dmg_text, dmg and 1 or 0.02, C.bad)
    top = top + mh + st.px(6)
  end
  -- the buttons: the bottom row first, from the right
  local ry = y + h - st.px(10) - bh
  gfx.rect(x, ry - (#rows - 1) * (bh + st.px(6)) - st.px(8), w, 1, C.sep)
  for n, r in ipairs(rows) do
    local rx = x + w - pad
    if n == 1 and drive then
      W.button(drive, rx - dw, ry, dw, bh, win, { default = true, icon = "play", icon_color = C.good, size = st.fs(14), label = dlabel })
      rx = rx - dw - st.px(8)
    end
    for _, b in ipairs(r) do
      rx = rx - b.w
      W.button(b.c, rx, ry, b.w, bh, win, { size = bfs, label = b.label })
      rx = rx - st.px(6)
    end
    ry = ry - bh - st.px(6)
  end
  -- what did not fit (a narrow window): the generic layout's way, the zones kept
  return true
end

function monitor.register(L)
  L["MONITORPAGE"] = monitor
end

return monitor
