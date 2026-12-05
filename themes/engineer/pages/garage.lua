-- Engineer's garage (design F, the theme's main page): the setup as an engineer reads it. Each page of the game's
-- garage keeps its own widgets (the game's spinners, sliders, lists and buttons, acted on through the interface), laid
-- out as the station's sheets: grouped by axle (front | rear) and by corner, each value with what changed since the
-- reference (the setup as the garage first showed it for this car and track, or as marked), the tyres' temperatures as
-- heat strips, the gearbox as a chart of the engine speed against the speed, the fuel strategy as stints, the balance
-- of the springs, the bars and the ride heights, and the list of every change of the setup.
local M = { draws_drive = true }
M.pages = { "BASIC GARAGE SETUPS", "ADVANCED PAGE 7 GARAGE", "ADVANCEDGARAGEPAGE5", "ADVANCED PAGE 6 (DAMPERS)", "ADVANCEDGARAGEPAGE1" }
local st, kit, generic, data, chrome, C, F, px, fs
local scr
local scroll = 0          -- the sheet's scroll in portrait (pixels)
local content_h = 0

function M.init(env)
  st, kit, generic, data, chrome = env.style, env.kit, env.generic, env.data, env.chrome
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

-- ---- the page's widgets ----

local function by_kind(page, kind)
  for _, c in ipairs(page.controls) do
    if c.kind == kind then return c end
  end
end

local function gk(page, suffix)
  return by_kind(page, "APP_SPINBOX_GARAGE_" .. suffix)
end

local function value_of(c)
  if not c then return "" end
  local v = kit.trim(c.value or "")
  if v == "" then v = kit.trim(c.text or "") end
  return v
end

-- The first number of a value as the garage writes it ("6,750" -> 6750, "-1.5 degrés" -> -1.5, "57.0:43.0" -> 57).
local function num(text)
  if not text then return nil end
  local t = text:gsub("(%d),(%d%d%d)", "%1%2")
  local n = t:match("[-+]?%d+%.?%d*")
  return n and tonumber(n) or nil
end
M.num = num

-- The unit after the number ("N/mm", "cm", "kPa"...).
local function unit(text)
  local t = (text or ""):gsub("(%d),(%d%d%d)", "%1%2")
  local u = t:match("[-+]?%d+%.?%d*%s*([^%d%(%s][^%(]*)")
  return u and kit.trim(u) or ""
end

-- Two numbers of a split ("57.0:43.0", "43.5:56.5").
local function split(text)
  local a, b = (text or ""):match("([-%d%.]+)%s*:%s*([-%d%.]+)")
  return tonumber(a), tonumber(b)
end

-- What changed since the reference, as a short text ("+5", "−0.5", or the reference's text), nil when unchanged.
local function delta(c, ref)
  local now = value_of(c)
  if not ref or ref == now or now == "" then return nil end
  local a, b = num(ref), num(now)
  if a and b and unit(ref) == unit(now) and not ref:find(":") then
    local d = b - a
    if math.abs(d) < 1e-9 then return nil end
    local s
    if math.abs(d) >= 100 or math.floor(d) == d then s = string.format("%+d", math.floor(d + (d > 0 and 0.5 or -0.5)))
    elseif math.abs(d) >= 1 then s = string.format("%+.1f", d)
    else s = string.format("%+.2f", d) end
    return (s:gsub("^%-", "−"))
  end
  return ref
end

-- The setup's values seen: each garage spinner and slider remembered (its reference and now), for the changes' list.
local function remember(page)
  for _, c in ipairs(page.controls) do
    if (c.type == "spinner" or c.type == "slider") and (c.kind:find("^APP_SPINBOX_GARAGE_") or c.kind:find("^APP_SLIDER_GARAGE_")) then
      local v = value_of(c)
      if v ~= "" and v ~= "—" then data.setup_seen(c.kind, kit.trim(c.caption), v) end
    end
  end
end

-- ---- the garage's object (game.setup): the factory's steps of each setting ----

local WHEEL = { CAMBER = "Camber", PRESSURE = "Pressure", RIDEHEIGHT = "RideHeight", PACKERS = "Packer", SPRING = "Spring",
                SLOWBUMP = "SlowBump", FASTBUMP = "FastBump", SLOWREBOUND = "SlowRebound", FASTREBOUND = "FastRebound", BRAKEDISC = "BrakeDisc" }
-- The garage's spinners and the game's names of their settings (the port's table of the garage, game/garage.c).
local GEN = {
  FUELLEVEL = "Fuel", FRONTTIRECOMPOUND = "FrontTireCompound", REARTIRECOMPOUND = "RearTireCompound", WEIGHTLATERAL = "CGRight",
  WEIGHTDISTRIB = "CGRear", WEIGHTWEDGE = "Wedge", FRONTANTISWAY = "FrontAntiSway", REARANTISWAY = "RearAntiSway",
  FRONTTOEIN = "FrontToeIn", REARTOEIN = "RearToeIn", LEFTCASTER = "LeftCaster", RIGHTCASTER = "RightCaster",
  LEFTTRACKBAR = "LeftTrackBar", RIGHTTRACKBAR = "RightTrackBar", FRONT3RDPACKERS = "Front3rdPacker", FRONT3RDSPRING = "Front3rdSpring",
  FRONT3RDSLOWBUMP = "Front3rdSlowBump", FRONT3RDFASTBUMP = "Front3rdFastBump", FRONT3RDSLOWREBOUND = "Front3rdSlowRebound",
  FRONT3RDFASTREBOUND = "Front3rdFastRebound", REAR3RDPACKERS = "Rear3rdPacker", REAR3RDSPRING = "Rear3rdSpring",
  REAR3RDSLOWBUMP = "Rear3rdSlowBump", REAR3RDFASTBUMP = "Rear3rdFastBump", REAR3RDSLOWREBOUND = "Rear3rdSlowRebound",
  REAR3RDFASTREBOUND = "Rear3rdFastRebound", FRONTWING = "FW", REARWING = "RW", RADIATOR = "Radiator", BRAKEDUCTS = "BrakeDuct",
  BRAKEBALANCE = "RearBrake", BRAKEPRESSURE = "BrakePressure", HANDBRAKEPRESSURE = "HandbrakePress", STEERLOCK = "SteerLock",
  DIFFPUMP = "DiffPump", DIFFPOWER = "DiffPower", DIFFCOAST = "DiffCoast", DIFFPRELOAD = "DiffPreload", TORQUESPLIT = "RearSplit",
  REVLIMITER = "RevLimit", ENGINEMAP = "EngineBoost", ENGINEBRAKEMAP = "EngineBrakingMap", GEARFINAL = "FinalDrive",
  GEARREVERSE = "Reverse", GEARONE = "Gear1", GEARTWO = "Gear2", GEARTHREE = "Gear3", GEARFOUR = "Gear4", GEARFIVE = "Gear5",
  GEARSIX = "Gear6", GEARSEVEN = "Gear7", NUMPITSTOPS = "NumPitstops", PITSTOPONE = "Pitstop1", PITSTOPTWO = "Pitstop2",
  PITSTOPTHREE = "Pitstop3",
}
local setup_frame, setup_lines, setup_index = -1, nil, {}

local function setup_read()
  if not game.setup then return nil end
  if setup_frame ~= sys.frame() then
    setup_frame = sys.frame()
    setup_lines = game.setup() or {}
    setup_index = {}
    for _, l in ipairs(setup_lines) do
      local k = tostring(l.group) .. "|" .. tostring(l.key)
      setup_index[k] = setup_index[k] or {}
      table.insert(setup_index[k], l)
    end
  end
  return setup_lines
end

-- The garage object's line of a spinner (its kind), nil without one.
local function line_of(kind)
  if not setup_read() then return nil end
  local s = kind:match("^APP_SPINBOX_GARAGE_(.+)$")
  if not s then return nil end
  local corner = s:sub(1, 2)
  if (corner == "FL" or corner == "FR" or corner == "RL" or corner == "RR") and WHEEL[s:sub(3)] then
    local t = setup_index[corner .. "|" .. WHEEL[s:sub(3)]]
    return t and t[1]
  end
  if s == "LEFTFENDERFLARE" or s == "RIGHTFENDERFLARE" then
    local t = setup_index["GENERAL|FenderFlare"]
    return t and t[s == "LEFTFENDERFLARE" and 1 or 2]
  end
  local key = GEN[s]
  local t = key and setup_index["GENERAL|" .. key]
  return t and t[1]
end

-- What the comparison is against: the factory's setup (the garage object's) or the reference (the theme's).
local function compare_mode()
  if not game.setup then return "reference" end
  return data.compare_of()
end

-- The steps from the factory's setting ("+2"), nil when it is the factory's.
local function factory_delta(c)
  local l = line_of(c.kind)
  if not l or l.factory == nil or l.value == nil or l.value == l.factory then return nil end
  return (string.format("%+d", l.value - l.factory):gsub("^%-", "\u{2212}"))
end

-- The lines that are not the factory's: {caption, now, steps}.
local function factory_changes()
  local out = {}
  for _, l in ipairs(setup_read() or {}) do
    if l.factory ~= nil and l.value ~= nil and l.value ~= l.factory then
      local cap = l.label or l.key or ""
      if l.group and l.group ~= "GENERAL" then cap = lang.t("corner." .. l.group:lower() .. ".short", l.group) .. " \u{B7} " .. cap end
      out[#out + 1] = { caption = cap, now = l.text or "", steps = l.value - l.factory }
    end
  end
  return out
end

local function changes_count()
  if compare_mode() == "factory" then return #factory_changes() end
  return data.setup_changes()
end

-- ---- the sheet's pieces ----

local CORNERS = { FL = "corner.fl", FR = "corner.fr", RL = "corner.rl", RR = "corner.rr" }
local CORNER_EN = { FL = "Front left", FR = "Front right", RL = "Rear left", RR = "Rear right" }

-- The first of the texts that fits the width (the last one cut to it): a long word first, its shorter forms after.
local function first_fit(font, size, texts, w)
  for _, t in ipairs(texts) do
    if gfx.measure(font, size, t) <= w then return t end
  end
  return gfx.fit(font, size, texts[#texts], w)
end

-- A corner's head: its name, else its axle and side, else its two letters.
local function corner_names(corner)
  local axle = (corner == "FL" or corner == "FR") and lang.t("garage.front", "Front") or lang.t("garage.rear", "Rear")
  local side = (corner == "FL" or corner == "RL") and lang.t("garage.l", "L") or lang.t("garage.r", "R")
  return { lang.upper(lang.t(CORNERS[corner], CORNER_EN[corner])), lang.upper(axle) .. " · " .. side,
           lang.upper(lang.t(CORNERS[corner] .. ".short", corner)) }
end

-- The corners' heads of one form for the four (the first form, of the given ones, each corner's fits the width).
local function corner_heads(font, size, w, forms)
  for _, f in ipairs(forms) do
    local heads, ok = {}, true
    for _, corner in ipairs({ "FL", "FR", "RL", "RR" }) do
      heads[corner] = corner_names(corner)[f]
      if gfx.measure(font, size, heads[corner]) > w then ok = false end
    end
    if ok then return heads end
  end
  local heads = {}
  for _, corner in ipairs({ "FL", "FR", "RL", "RR" }) do
    heads[corner] = gfx.fit(font, size, corner_names(corner)[forms[#forms]], w)
  end
  return heads
end

-- A compact spinner of the sheet (its minus, its value, its plus) and, under it, what changed.
local function cell(c, x, y, w, h, opts)
  opts = opts or {}
  if not c then
    st.rbox(x, y, w, h, px(3), C.well_line, "#121417")
    gfx.text(F.mono_m, fs(12), x, y + (h - st.line_h(F.mono_m, fs(12))) / 2, "—", C.dim, "center", w)
    return
  end
  local d
  if compare_mode() == "factory" then d = factory_delta(c) else d = delta(c, data.setup_ref_of(c.kind)) end
  local text = nil
  if opts.unit and opts.unit ~= "" then
    local v = value_of(c)
    if unit(v) == opts.unit then text = kit.trim((v:gsub("%s*" .. opts.unit:gsub("%p", "%%%0") .. "%s*$", ""))) end
  end
  kit.spinner(c, x, y, w, h, { caption = false, size = opts.size or 13, color = d and C.warn or nil, compact = true, text = text })
  if d and opts.delta ~= false then
    local dz = fs(10)
    local dw = gfx.measure(F.mono_m, dz, d)
    gfx.rect(x + w - dw - px(10), y - px(2), dw + px(8), st.line_h(F.mono_m, dz), "#2A2310")
    gfx.text(F.mono_m, dz, x + w - dw - px(6), y - px(2), d, C.warn)
  end
end

-- A row of the sheet: its caption, then its cells (each a widget or nil), in the columns cols (x offsets and widths).
local function row(caption, x, y, w, h, cap_w, cols, widgets, opts)
  opts = opts or {}
  -- the unit in the caption when every cell has the same one and the cells are narrow (the numbers only in them)
  local u = nil
  if cols[1] and cols[1][2] < px(150) then
    for _, c in ipairs(widgets) do
      if c then
        local uu = unit(value_of(c))
        if u == nil then u = uu elseif u ~= uu then u = "" end
      end
    end
  end
  local cz = fs(13)
  local tw = st.vtext(F.medium, cz, x, y, h, gfx.fit(F.medium, cz, caption, cap_w - px(8)), C.text2)
  if u and u ~= "" and #u <= 8 then
    local uz = fs(11)
    local uw = gfx.measure(F.mono_m, uz, u)
    if tw + uw + px(14) < cap_w then
      gfx.text(F.mono_m, uz, x + tw + px(6), y + (h - st.line_h(F.mono_m, uz)) / 2, u, C.label)
    end
    opts = { unit = u, size = opts.size, delta = opts.delta }
  end
  for i, col in ipairs(cols) do
    if widgets[i] ~= false then cell(widgets[i], x + col[1], y + px(6), col[2], h - px(12), opts) end
  end
  gfx.rect(x, y + h - 1, w, 1, C.row_line)
end

-- A panel with its caption (and a second caption at its right).
local function panel(x, y, w, h, caption, right)
  st.panel(x, y, w, h)
  if caption or right then st.caption_pair(x + px(16), y + px(14), w - px(32), caption, right) end
  return y + math.max(px(38), px(14) + st.line_h(F.mono_m, fs(11)) + px(10))
end

-- A split bar (front : rear), blue to red as the design's balance bar, its front share marked.
local function split_bar(x, y, w, label, a, b, left_t, right_t)
  local lz = fs(11)
  gfx.text(F.mono_m, lz, x, y, lang.upper(label), C.label)
  local total = (a or 0) + (b or 0)
  local f = total > 0 and a / total or 0.5
  gfx.text(F.mono_m, fs(13), x + w, y - px(2), string.format("%.1f : %.1f", (a or 0) / (total > 0 and total or 1) * 100, (b or 0) / (total > 0 and total or 1) * 100), C.text, "right")
  local by = y + math.max(px(18), st.line_h(F.mono_m, lz) + px(4))
  gfx.gradient(x, by, w * 0.4, px(8), C.blue, "#1E2226", false)
  gfx.rect(x + w * 0.4, by, w * 0.2, px(8), "#1E2226")
  gfx.gradient(x + w * 0.6, by, w * 0.4, px(8), "#1E2226", C.bad, false)
  gfx.rect(x + w / 2, by - px(3), 1, px(14), C.label)
  gfx.rect(x + w * f - px(1), by - px(4), px(2), px(16), "#FFFFFF")
  if left_t then
    gfx.text(F.mono_m, fs(10), x, by + px(12), lang.upper(left_t), C.label)
    gfx.text(F.mono_m, fs(10), x + w, by + px(12), lang.upper(right_t), C.label, "right")
    return by + px(28)
  end
  return by + px(16)
end

-- ---- the header: the session's bar with the garage lit; the setup's bar ----

function M.header(page, safe)
  return chrome.session_header(page, safe.x, safe.w, { { label = lang.tr("GARAGE"), on = true, key = "tabgarage" } })
end

function M.keys(page)
  return { { lang.t("key.esc", "Esc"), lang.t("key.back", "Back") }, { "← →", lang.t("key.adjust", "Adjust") },
           { lang.t("key.tab", "Tab"), lang.t("key.next", "Next field") } }
end

function M.status(page)
  local n = changes_count()
  if n > 0 then return { string.format(lang.t("garage.changes", "%d changes"), n), C.warn } end
  return { lang.upper(lang.t("garage.in_pits", "In the pits")), C.good }
end

-- The sub-pages of the garage (the game's BASIC, SETUPS, GENERAL, SUSPENSION, ADVANCED: its buttons and the label of
-- the page shown), in the game's order.
local function sub_tabs(page)
  local t = {}
  for _, c in ipairs(page.controls) do
    if not c.layer and c.y >= 60 and c.y <= 70 and c.h <= 24 and (c.type == "button" or c.type == "text") then
      local l = kit.label_of(c)
      if l ~= "" then t[#t + 1] = { c = c, x = c.x, on = c.type == "text" } end
    end
  end
  table.sort(t, function(a, b) return a.x < b.x end)
  return t
end

-- The setup's bar: SETUP, the setup's name, the sub-pages, the changes and "Mark as reference".
local function setup_bar(page, x, y, w)
  local h = px(34)
  local cx = x
  cx = cx + st.caption(cx, y + (h - st.line_h(F.mono_m, fs(11))) / 2, lang.t("garage.setup", "Setup")) + px(12)
  local name = data.setup_name or ""
  if name ~= "" and w > px(900) then
    local nz = fs(13)
    local nw = math.min(gfx.measure(F.semi, nz, name) + px(24), px(260))
    st.rbox(cx, y + px(2), nw, h - px(4), px(4), C.accent, "#0B2A36")
    st.vtext(F.semi, nz, cx + px(12), y + px(2), h - px(4), gfx.fit(F.semi, nz, name, nw - px(24)), C.text)
    cx = cx + nw + px(12)
  end
  -- the sub-pages
  local tabs = sub_tabs(page)
  local right = x + w
  local n = changes_count()
  local mode = compare_mode()
  local mark_label = lang.t("garage.mark", "Mark as reference")
  local mw = mode == "reference" and gfx.measure(F.medium, fs(13), mark_label) + px(24) or 0
  -- the comparison's choice (the factory's setup or the reference), when the interface gives the factory's
  local seg = {}
  if game.setup then
    seg = { { "factory", lang.t("garage.factory", "Factory") }, { "reference", lang.t("garage.reference", "Reference") } }
    for _, sg in ipairs(seg) do
      sg.w = gfx.measure(F.semi, fs(12), sg[2]) + px(20)
      mw = mw + sg.w
    end
    mw = mw + px(10)
  end
  local cz = fs(12)
  local ct = n > 0 and ("● " .. string.format(lang.t("garage.changes", "%d changes"), n)) or ("● " .. lang.t("garage.no_change", "No change"))
  local ctw = gfx.measure(F.mono_m, cz, lang.upper(ct))
  local room = right - cx - mw - ctw - px(36)
  local total = 0
  for _, t in ipairs(tabs) do
    t.w = gfx.measure(F.semi, fs(13), kit.label_of(t.c)) + px(26)
    total = total + t.w + px(6)
  end
  local k = total > room and room / total or 1
  for _, t in ipairs(tabs) do
    local tw = math.max(px(54), t.w * k)
    local key = kit.key_of(t.c)
    st.button(cx, y + px(2), tw, h - px(4), kit.label_of(t.c), { on = t.on, hot = kit.hot(key), focus = kit.focused(key), size = 13, font = F.semi })
    if not t.on then
      local c = t.c
      kit.hit({ key = key, x = cx, y = y + px(2), w = tw, h = h - px(4), id = c.id, act = function() kit.press(c) end })
    end
    cx = cx + tw + px(6)
  end
  -- the comparison's choice, "Mark as reference", the changes
  local bx = right - mw
  for _, sg in ipairs(seg) do
    local key = "cmp" .. sg[1]
    st.button(bx, y + px(2), sg.w, h - px(4), sg[2], { on = mode == sg[1], hot = kit.hot(key), focus = kit.focused(key), size = 12, font = F.semi })
    local which = sg[1]
    kit.hit({ key = key, x = bx, y = y + px(2), w = sg.w, h = h - px(4), act = function() data.set_compare(which) end })
    bx = bx + sg.w
  end
  if #seg > 0 then bx = bx + px(10) end
  if mode == "reference" then
    local key = "markref"
    local w2 = right - bx
    st.button(bx, y + px(2), w2, h - px(4), mark_label, { hot = kit.hot(key), focus = kit.focused(key), size = 13 })
    kit.hit({ key = key, x = bx, y = y + px(2), w = w2, h = h - px(4), act = function() data.setup_mark() end })
  end
  if right - mw - ctw - px(16) > cx then
    gfx.text(F.mono_m, cz, right - mw - px(16), y + (h - st.line_h(F.mono_m, cz)) / 2, lang.upper(ct), n > 0 and C.warn or C.good, "right")
  end
  return y + h + px(12)
end

-- The changes since the reference, as a list (the setup's sheet of differences).
local function changes_panel(x, y, w, h)
  local factory = compare_mode() == "factory"
  local top = panel(x, y, w, h, factory and lang.t("garage.factory_title", "Changes from the factory setup")
    or lang.t("garage.changes_title", "Changes since the reference"))
  local list
  if factory then
    list = {}
    for _, ch in ipairs(factory_changes()) do
      local steps = string.format(lang.t("garage.steps", "%+d steps"), ch.steps):gsub("^%-", "\u{2212}")
      list[#list + 1] = { caption = ch.caption, ref = steps, now = ch.now, factory = true }
    end
  else
    list = data.setup_change_list()
  end
  local rz = fs(12)
  local rh = st.line_h(F.mono_m, rz) + px(8)
  local ry = top
  if #list == 0 then
    local t = factory and lang.t("garage.no_change_factory", "The setup is the factory's.") or lang.t("garage.no_change_long", "The setup is the reference's.")
    gfx.text(F.body, fs(13), x + px(16), ry, gfx.fit(F.body, fs(13), t, w - px(32)), C.muted)
    return
  end
  for i, ch in ipairs(list) do
    if ry + rh > y + h - px(8) then
      gfx.text(F.mono_m, rz, x + px(16), ry, string.format("+%d", #list - i + 1), C.label)
      break
    end
    local vt = ch.factory and (ch.now .. "  " .. ch.ref) or (ch.ref .. " \u{2192} " .. ch.now)
    local vw = math.min(w * 0.5, gfx.measure(F.mono_m, rz, vt))
    gfx.text(F.medium, rz, x + px(16), ry, gfx.fit(F.medium, rz, ch.caption, w - px(40) - vw), C.text2)
    gfx.text(F.mono_m, rz, x + w - px(16), ry, gfx.fit(F.mono_m, rz, vt, vw), C.warn, "right")
    ry = ry + rh
  end
end

-- "Drive" (the layer's APP_BUTTON_TOREALTIME): the station's primary button.
local function drive_button(page, x, y, w, h)
  local c = by_kind(page, "APP_BUTTON_TOREALTIME")
  if not c then return end
  kit.button(c, x, y, w, h, { primary = true, label = lang.t("drive", "Drive"), key = lang.upper(lang.t("key.enter", "Enter")) })
end

-- ---- the pages ----

-- The columns of a page: n panels side by side, or stacked in portrait. Returns their rectangles.
local function columns(x, y, w, h, shares)
  local cols = {}
  if scr.class == "stacked" then
    local cy = y
    for i, sh in ipairs(shares) do
      cols[i] = { x = x, y = cy, w = w, h = nil }
    end
    return cols, true
  end
  local gap = px(16)
  local total = 0
  for _, sh in ipairs(shares) do total = total + sh end
  local cx = x
  for i, sh in ipairs(shares) do
    local cw = (w - gap * (#shares - 1)) * sh / total
    cols[i] = { x = cx, y = y, w = cw, h = h }
    cx = cx + cw + gap
  end
  return cols, false
end

-- SUSPENSION (ADVANCED PAGE 6): the tyres at each corner; the springs, dampers, packers, heights and cambers by
-- corner, front and rear; the anti-roll bars; the balance and the rake.
local function tyre_card(page, corner, x, y, w, h)
  st.well(x, y, w, h)
  local pad = px(10)
  local temps = kit.label_of(by_kind(page, "APP_TEXTVALUE_GARAGE" .. corner .. "TIRETEMPS"))
  local live = kit.label_of(by_kind(page, "APP_TEXTVALUE_GARAGE" .. corner .. "TIREPRESSURE"))
  local lw = live ~= "" and gfx.measure(F.mono_m, fs(11), live) + px(8) or 0
  gfx.text(F.mono_m, fs(11), x + pad, y + pad, corner_heads(F.mono_m, fs(11), w - 2 * pad - lw - px(4), { 1, 2, 3 })[corner], C.label)
  if live ~= "" then gfx.text(F.mono_m, fs(11), x + w - pad, y + pad, live, C.muted, "right") end
  -- the heat strip: inside, middle, outside (the outside on the car's outer side)
  local t = {}
  for v in temps:gmatch("[-%d%.]+") do t[#t + 1] = tonumber(v) end
  local ph = math.min(px(28), (h - 2 * pad - px(22)) * 0.3)
  local sw, sh = math.min(px(54), w * 0.26), h - 2 * pad - px(22) - ph - px(8)
  local sx, sy = x + pad, y + pad + px(20)
  st.rrect(sx - 2, sy - 2, sw + 4, sh + 4, px(8), "#0A0B0C")
  local zones = #t >= 3 and t or { nil, nil, nil }
  local left_outer = corner == "FL" or corner == "RL"
  for i = 1, 3 do
    local v = zones[left_outer and (4 - i) or i]
    local col = v and st.heat(v) or "#30363E"
    local zx = sx + (i - 1) * sw / 3
    gfx.rect(zx, sy, sw / 3 - 1, sh, col)
    gfx.gradient(zx, sy, sw / 3 - 1, sh, "#FFFFFF2E", "#00000040", true)
    for gy = sy + px(4), sy + sh - px(4), px(9) do gfx.rect(zx, gy, sw / 3 - 1, px(2), "#00000040") end
  end
  local tx = sx + sw + px(12)
  local tw = x + w - pad - tx
  local vz = st.fit_size(F.mono_m, fs(18), "000 / 000 / 000", tw)
  local tt = #t >= 3 and string.format("%d / %d / %d", t[1], t[2], t[3]) or "— / — / —"
  gfx.text(F.mono_m, vz, tx, sy, tt, C.text)
  gfx.text(F.mono_m, fs(10), tx, sy + st.line_h(F.mono_m, vz), first_fit(F.mono_m, fs(10), { lang.t("garage.temps_unit", "°C · I / M / O"), "°C" }, tw), C.label)
  local pc = gk(page, corner .. "PRESSURE")
  cell(pc, x + pad, y + h - pad - ph, w - 2 * pad, ph, { size = 14 })
  -- the tyre's wear (game.hud's tyres, front left first), its bar under the temperatures
  local hud = game.hud()
  local idx = ({ FL = 1, FR = 2, RL = 3, RR = 4 })[corner]
  local ty = hud and hud.tyres and hud.tyres[idx]
  if ty and ty.wear then
    local lz = fs(10)
    local wy = sy + st.line_h(F.mono_m, vz) + st.line_h(F.mono_m, lz) + px(8)
    local by = wy + st.line_h(F.mono_m, lz) + px(3)
    if by + px(4) < y + h - pad - ph - px(4) then
      -- the value always whole at the right, the word cut to what is left
      local wv = string.format("%d %%", math.floor(ty.wear * 100 + 0.5))
      local vw = gfx.measure(F.mono_m, lz, wv)
      gfx.text(F.mono_m, lz, tx + tw, wy, wv, C.text2, "right")
      if tw - vw - px(6) > px(12) then
        gfx.text(F.mono_m, lz, tx, wy, gfx.fit(F.mono_m, lz, lang.upper(lang.t("garage.wear", "Wear")), tw - vw - px(6)), C.label)
      end
      gfx.rect(tx, by, tw, px(4), "#262A30")
      gfx.rect(tx, by, tw * math.max(0, math.min(1, ty.wear)), px(4), ty.wear > 0.6 and C.good or (ty.wear > 0.3 and C.warn or C.bad))
    end
  end
end

local function tyres_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.tyres", "Tyres · inside / middle / outside"))
  local gap = px(12)
  local cw = (w - 2 * px(16) - gap) / 2
  local scale_h = px(40)
  local ch = math.min(px(200), (y + h - top - scale_h - gap - px(16)) / 2)
  local i = 0
  for _, corner in ipairs({ "FL", "FR", "RL", "RR" }) do
    local cx = x + px(16) + (i % 2) * (cw + gap)
    local cy = top + math.floor(i / 2) * (ch + gap)
    tyre_card(page, corner, cx, cy, cw, ch)
    i = i + 1
  end
  -- the temperature scale
  local sy = top + 2 * ch + gap + px(12)
  if sy + scale_h <= y + h then
    local sx, sw = x + px(16), w - px(32)
    for k = 0, 4 do
      gfx.rect(sx + sw * k / 5, sy, sw / 5 - 2, px(8), st.heat(60 + k * 12.5))
    end
    gfx.text(F.mono_m, fs(10), sx, sy + px(12), "60 °C", C.label)
    gfx.text(F.mono_m, fs(10), sx + sw / 2, sy + px(12), lang.upper(lang.t("garage.optimum", "Optimum")) .. " 85 °C", C.label, "center")
    gfx.text(F.mono_m, fs(10), sx + sw, sy + px(12), "110 °C", C.label, "right")
  end
  return top + 2 * ch + gap + scale_h + px(16) - y
end

local SUSP_ROWS = { "SPRING", "SLOWBUMP", "SLOWREBOUND", "FASTBUMP", "FASTREBOUND", "PACKERS", "RIDEHEIGHT", "CAMBER" }

local function suspension_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.suspension", "Suspension"))
  -- SYMMETRICAL, at the panel's right
  local sym = gk(page, "SYMMETRIC")
  if sym then
    local sw = math.min(px(170), w * 0.36)
    local cap = kit.trim(sym.caption)
    local cw = gfx.measure(F.mono_m, fs(11), lang.upper(cap)) + px(10)
    gfx.text(F.mono_m, fs(11), x + w - px(16) - sw - cw, y + px(14), lang.upper(cap), C.label)
    kit.spinner(sym, x + w - px(16) - sw, y + px(8), sw, px(24), { caption = false, size = 12 })
  end
  local cap_w = math.max(px(110), w * 0.24)
  local cw = (w - px(32) - cap_w - px(24)) / 4
  local cols = {}
  for k = 0, 3 do cols[#cols + 1] = { cap_w + k * cw + (k >= 2 and px(16) or 0), cw - px(6) } end
  -- the columns' heads: FRONT (left, right) | REAR (left, right)
  local hx = x + px(16)
  local hz = fs(10)
  -- each head fitted to its column (the axle and the side, else the corner's two letters)
  local heads = corner_heads(F.mono_m, hz, cols[1][2] - px(8), { 2, 3 })
  for i, corner in ipairs({ "FL", "FR", "RL", "RR" }) do
    gfx.text(F.mono_m, hz, hx + cols[i][1], top, heads[corner], C.label)
  end
  gfx.rect(hx + cols[3][1] - px(9), top, 1, h - (top - y) - px(16), C.row_line)
  local ry = top + px(18)
  local rh = math.max(px(30), math.min(px(46), (y + h - ry - px(70)) / (#SUSP_ROWS + 1)))
  for _, r in ipairs(SUSP_ROWS) do
    local fl = gk(page, "FL" .. r)
    local caption = fl and kit.trim(fl.caption) or ""
    if caption == "" then local rl = gk(page, "RL" .. r) caption = rl and kit.trim(rl.caption) or r end
    if fl or gk(page, "RL" .. r) then
      row(caption, hx, ry, w - px(32), rh, cap_w, cols, { fl, gk(page, "FR" .. r), gk(page, "RL" .. r), gk(page, "RR" .. r) })
      ry = ry + rh
    end
  end
  -- the anti-roll bars: one per axle
  local far, rar = gk(page, "FRONTANTISWAY"), gk(page, "REARANTISWAY")
  if far or rar then
    local cap = kit.trim((far or rar).caption)
    row(cap, hx, ry, w - px(32), rh, cap_w, { { cols[1][1], cols[2][1] + cols[2][2] - cols[1][1] }, { cols[3][1], cols[4][1] + cols[4][2] - cols[3][1] } }, { far, rar })
    ry = ry + rh
  end
  return ry - y + px(10)
end

-- The balance of the springs, the bars, the dampers and the ride heights (rake), from the values shown.
local function balance_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.balance", "Balance · front : rear"))
  local function axle(suffix)
    local f1, f2 = num(value_of(gk(page, "FL" .. suffix))), num(value_of(gk(page, "FR" .. suffix)))
    local r1, r2 = num(value_of(gk(page, "RL" .. suffix))), num(value_of(gk(page, "RR" .. suffix)))
    if not (f1 and r1) then return nil end
    return (f1 + (f2 or f1)) / 2, (r1 + (r2 or r1)) / 2
  end
  local cy = top
  local bw = w - px(32)
  local kf, kr = axle("SPRING")
  if kf and kf + kr > 0 then cy = split_bar(x + px(16), cy, bw, lang.t("garage.springs", "Springs"), kf, kr) + px(10) end
  local af, ar = num(value_of(gk(page, "FRONTANTISWAY"))), num(value_of(gk(page, "REARANTISWAY")))
  if af and ar and af + ar > 0 then cy = split_bar(x + px(16), cy, bw, lang.t("garage.bars", "Anti-roll bars"), af, ar) + px(10) end
  local df, dr = axle("SLOWBUMP")
  if df and df + dr > 0 then cy = split_bar(x + px(16), cy, bw, lang.t("garage.dampers", "Slow bump"), df, dr) + px(10) end
  -- the rake: the floor from the front ride height to the rear one (the angle drawn larger than it is)
  local hf, hr = axle("RIDEHEIGHT")
  if hf and hr and cy + px(110) < y + h then
    gfx.text(F.mono_m, fs(11), x + px(16), cy, lang.upper(lang.t("garage.rake", "Rake")), C.label)
    local u = unit(value_of(gk(page, "FLRIDEHEIGHT")))
    gfx.text(F.mono_m, fs(13), x + w - px(16), cy - px(2), string.format("%+.1f %s", hr - hf, u), C.text, "right")
    local gy = cy + px(90)
    local gx0, gx1 = x + px(30), x + w - px(30)
    gfx.rect(gx0 - px(10), gy, gx1 - gx0 + px(20), 1, C.dim)
    local k = px(6) / math.max(0.5, math.max(hf, hr))
    local yf, yr = gy - px(18) - hf * k * 3, gy - px(18) - hr * k * 3
    gfx.line(gx0, yf, gx1, yr, math.max(2, px(2)), C.accent)
    for _, p in ipairs({ { gx0 + px(30), yf }, { gx1 - px(30), yr } }) do
      local r = px(16)
      local wy = gy - r
      gfx.poly(st.rpoints(p[1] - r, wy - r, 2 * r, 2 * r, r), "#0A0B0C")
      st.frame(p[1] - r, wy - r, 2 * r, 2 * r, C.btn_line)
    end
    gfx.text(F.mono_m, fs(11), gx0, yf - px(16), value_of(gk(page, "FLRIDEHEIGHT")), C.text2)
    gfx.text(F.mono_m, fs(11), gx1, yr - px(16), value_of(gk(page, "RLRIDEHEIGHT")), C.text2, "right")
    cy = gy + px(16)
  end
  return cy - y
end

local function draw_dampers(page, body, cols, stacked)
  local a, b, c = cols[1], cols[2], cols[3]
  if stacked then
    local y = a.y
    y = y + tyres_panel(page, a.x, y, a.w, px(420)) + px(14)
    y = y + suspension_panel(page, a.x, y, a.w, px(560)) + px(14)
    y = y + balance_panel(page, a.x, y, a.w, px(360)) + px(14)
    changes_panel(a.x, y, a.w, px(260))
    return y + px(260)
  end
  tyres_panel(page, a.x, a.y, a.w, a.h)
  suspension_panel(page, b.x, b.y, b.w, b.h)
  if c then
    local bh = math.min(px(420), c.h * 0.55)
    balance_panel(page, c.x, c.y, c.w, bh)
    changes_panel(c.x, c.y + bh + px(14), c.w, c.h - bh - px(14) - px(76))
  end
end

-- GENERAL (ADVANCEDGARAGEPAGE5): the gearbox and its chart, aerodynamics, weight, brakes, differential, engine.
local GEARS = { "GEARONE", "GEARTWO", "GEARTHREE", "GEARFOUR", "GEARFIVE", "GEARSIX", "GEARSEVEN" }

-- The chart of the engine speed against the road speed: each gear from the speed where the gear before reached the
-- limit, its revs falling by the ratios' quotient (the overall ratios the garage writes in brackets).
local function gear_chart(page, x, y, w, h)
  local ratios = {}
  for _, g in ipairs(GEARS) do
    local v = value_of(gk(page, g))
    local overall = tonumber(v:match("%(([%d%.]+)%)")) or num(v)
    if overall and overall > 0 then ratios[#ratios + 1] = overall end
  end
  st.well(x, y, w, h)
  local lim = num(value_of(gk(page, "REVLIMITER")))
  local lz = fs(10)
  local gx, gy, gw, gh = x + px(44), y + px(10), w - px(54), h - px(34)
  for k = 1, 4 do gfx.rect(gx, gy + gh * k / 5, gw, 1, C.grid) end
  for k = 1, 7 do gfx.rect(gx + gw * k / 8, gy, 1, gh, C.grid) end
  gfx.rect(gx, gy, gw, gh * 0.08, "#FF5D5D1F")
  gfx.text(F.mono_m, lz, x + px(4), gy, lim and string.format("%d", math.floor(lim + 0.5)) or "100%", C.label)
  gfx.text(F.mono_m, lz, x + px(4), gy + gh - st.line_h(F.mono_m, lz), "0", C.label)
  gfx.text(F.mono_m, lz, gx + gw, gy + gh + px(6), lang.t("garage.speed_axis", "speed →"), C.label, "right")
  gfx.text(F.mono_m, lz, gx, gy + gh + px(6), lang.t("garage.rpm_axis", "rpm ↑"), C.label)
  if #ratios < 2 then return end
  local top = ratios[#ratios]
  local vmax = 1.0   -- the last gear at the limit
  local prev_v = nil
  local yl = gy + gh * 0.08
  for i, r in ipairs(ratios) do
    local v1 = top / r * vmax
    local v0, rpm0
    if i == 1 then v0, rpm0 = v1 * 0.3, 0.3 else v0, rpm0 = prev_v, prev_v / v1 end
    local X = function(v) return gx + gw * v / vmax * 0.96 end
    local Y = function(f) return yl + (gy + gh - yl) * (1 - f) end
    gfx.line(X(v0), Y(rpm0), X(v1), Y(1), math.max(2, px(2)), C.accent)
    if i > 1 then gfx.line(X(v0), Y(1), X(v0), Y(rpm0), 1, C.dim) end
    gfx.text(F.mono_m, lz, X(v1) - px(4), Y(1) - st.line_h(F.mono_m, lz) - px(1), tostring(i), C.text2, "right")
    prev_v = v1
  end
end

local function gearbox_panel(page, x, y, w, h)
  local lim = value_of(gk(page, "REVLIMITER"))
  local top = panel(x, y, w, h, lang.t("garage.gearbox", "Gearbox · revs / speed"), lim ~= "" and (lang.t("garage.limit", "Limit") .. " " .. lim) or nil)
  local ch = math.min(px(250), (h - (top - y)) * 0.42)
  gear_chart(page, x + px(16), top, w - px(32), ch)
  local ry = top + ch + px(12)
  local rows = {}
  for _, g in ipairs(GEARS) do
    local c = gk(page, g)
    if c and value_of(c) ~= "" and num(value_of(c)) then rows[#rows + 1] = c end
  end
  for _, extra in ipairs({ "GEARFINAL", "GEARREVERSE" }) do
    local c = gk(page, extra)
    if c then rows[#rows + 1] = c end
  end
  -- the gears without a ratio (ND): still the game's spinners, after the others
  for _, g in ipairs(GEARS) do
    local c = gk(page, g)
    if c and not (value_of(c) ~= "" and num(value_of(c))) then rows[#rows + 1] = c end
  end
  local rh = math.max(px(26), math.min(px(34), (y + h - ry - px(8)) / math.max(1, #rows)))
  local cap_w = math.max(px(90), w * 0.24)
  local maxr = 0
  for _, c in ipairs(rows) do local r = num(value_of(c)) if r and r > maxr then maxr = r end end
  for _, c in ipairs(rows) do
    if ry + rh > y + h - px(4) then break end
    local cap = kit.trim(c.caption)
    gfx.text(F.mono_m, fs(12), x + px(16), ry + (rh - st.line_h(F.mono_m, fs(12))) / 2, gfx.fit(F.mono_m, fs(12), cap, cap_w - px(8)), C.label)
    local r = num(value_of(c))
    local bx, bw = x + px(16) + cap_w, (w - px(32) - cap_w) * 0.42
    gfx.rect(bx, ry + rh / 2 - px(3), bw, px(6), "#1E2226")
    if r and maxr > 0 and c.kind ~= "APP_SPINBOX_GARAGE_GEARFINAL" and c.kind ~= "APP_SPINBOX_GARAGE_GEARREVERSE" then gfx.rect(bx, ry + rh / 2 - px(3), bw * r / maxr, px(6), C.accent) end
    cell(c, bx + bw + px(10), ry + px(3), x + w - px(16) - (bx + bw + px(10)), rh - px(6), { size = 12 })
    ry = ry + rh
  end
  return ry - y + px(8)
end

-- A group of rows (caption, one widget each), with its title.
local function group(page, title, kinds, x, y, w, rh, extra)
  local cap_w = w * 0.5
  local any = false
  for _, k in ipairs(kinds) do if gk(page, k) then any = true end end
  if not any then return y end
  st.caption(x, y, title, C.label, 10)
  y = y + math.max(px(18), st.line_h(F.mono_m, fs(10)) + px(4))
  for _, k in ipairs(kinds) do
    local c = gk(page, k)
    if c then
      row(kit.trim(c.caption), x, y, w, rh, cap_w, { { cap_w, w - cap_w } }, { c })
      y = y + rh
    end
  end
  if extra then y = extra(y) end
  return y + px(10)
end

local function general_panels(page, x, y, w, h, which)
  local rh = math.max(px(30), math.min(px(40), h / 16))
  local cy = panel(x, y, w, h, which == 1 and lang.t("garage.chassis", "Chassis · aero · brakes") or lang.t("garage.engine", "Engine · differential · steering"))
  local ix, iw = x + px(16), w - px(32)
  if which == 1 then
    cy = group(page, lang.tr("AERODYNAMICS"), { "FRONTWING", "REARWING", "RADIATOR", "BRAKEDUCTS" }, ix, cy, iw, rh)
    cy = group(page, lang.tr("WEIGHT"), { "WEIGHTDISTRIB", "WEIGHTLATERAL", "WEIGHTWEDGE" }, ix, cy, iw, rh, function(yy)
      local a, b = split(value_of(gk(page, "WEIGHTDISTRIB")))
      if a and b and yy + px(40) < y + h then return split_bar(ix, yy + px(4), iw, lang.t("garage.weight", "Weight front : rear"), a, b) + px(4) end
      return yy
    end)
    cy = group(page, lang.tr("BRAKES"), { "BRAKEBALANCE", "BRAKEPRESSURE", "HANDBRAKEPRESSURE" }, ix, cy, iw, rh, function(yy)
      local a, b = split(value_of(gk(page, "BRAKEBALANCE")))
      if a and b and yy + px(40) < y + h then return split_bar(ix, yy + px(4), iw, lang.t("garage.brake_bias", "Brake bias front : rear"), a, b) + px(4) end
      return yy
    end)
  else
    cy = group(page, lang.tr("ENGINE"), { "REVLIMITER", "ENGINEMAP", "ENGINEBRAKEMAP" }, ix, cy, iw, rh)
    cy = group(page, lang.tr("DIFFERENTIAL LOCK"), { "DIFFPUMP", "DIFFPOWER", "DIFFCOAST", "DIFFPRELOAD" }, ix, cy, iw, rh)
    cy = group(page, lang.tr("STEERING"), { "STEERLOCK" }, ix, cy, iw, rh)
  end
  return cy - y
end

local function draw_general(page, body, cols, stacked)
  local a, b, c = cols[1], cols[2], cols[3]
  if stacked then
    local y = a.y
    y = y + gearbox_panel(page, a.x, y, a.w, px(640)) + px(14)
    y = y + general_panels(page, a.x, y, a.w, px(640), 1) + px(14)
    y = y + general_panels(page, a.x, y, a.w, px(560), 2) + px(14)
    changes_panel(a.x, y, a.w, px(240))
    return y + px(240)
  end
  gearbox_panel(page, a.x, a.y, a.w, a.h)
  general_panels(page, b.x, b.y, b.w, b.h, 1)
  if c then
    local eh = math.min(c.h * 0.58, px(470))
    general_panels(page, c.x, c.y, c.w, eh, 2)
    changes_panel(c.x, c.y + eh + px(14), c.w, c.h - eh - px(14) - px(76))
  end
end

-- ADVANCED (ADVANCEDGARAGEPAGE1): the brake discs, casters, track bars and fender flares by corner; the toe; the third
-- springs, front and rear; the torque split.
local function advanced_corner_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.corners", "Corners"))
  local cap_w = math.max(px(110), w * 0.26)
  local cw = (w - px(32) - cap_w - px(16)) / 4
  local cols = {}
  for k = 0, 3 do cols[#cols + 1] = { cap_w + k * cw + (k >= 2 and px(16) or 0), cw - px(6) } end
  local hx = x + px(16)
  local hz = fs(10)
  local heads = { "FL", "FR", "RL", "RR" }
  for i, hd in ipairs(heads) do
    gfx.text(F.mono_m, hz, hx + cols[i][1], top, lang.upper(lang.t(CORNERS[hd] .. ".short", hd)), C.label)
  end
  local ry = top + px(18)
  local rh = math.max(px(30), math.min(px(44), (h - (ry - y)) / 7))
  local disc = gk(page, "FLBRAKEDISC") or gk(page, "RLBRAKEDISC")
  if disc then
    row(kit.trim(disc.caption), hx, ry, w - px(32), rh, cap_w, cols, { gk(page, "FLBRAKEDISC"), gk(page, "FRBRAKEDISC"), gk(page, "RLBRAKEDISC"), gk(page, "RRBRAKEDISC") })
    ry = ry + rh
  end
  for _, pair in ipairs({ { "LEFTCASTER", "RIGHTCASTER" }, { "LEFTFENDERFLARE", "RIGHTFENDERFLARE" }, { "LEFTTRACKBAR", "RIGHTTRACKBAR" } }) do
    local l, r = gk(page, pair[1]), gk(page, pair[2])
    if l or r then
      -- a left / right pair: the front's columns (the caster and the flares are the front's; a track bar the rear's)
      local rear = pair[1] == "LEFTTRACKBAR"
      local ws = rear and { false, false, l, r } or { l, r, false, false }
      row(kit.trim((l or r).caption), hx, ry, w - px(32), rh, cap_w, cols, ws)
      ry = ry + rh
    end
  end
  local tf, tr = gk(page, "FRONTTOEIN"), gk(page, "REARTOEIN")
  if tf or tr then
    st.caption(hx, ry + px(8), lang.t("garage.toe", "Toe"), C.label, 10)
    ry = ry + px(26)
    for _, c in ipairs({ tf, tr }) do
      if c then
        row(kit.trim(c.caption), hx, ry, w - px(32), rh, cap_w, { { cols[1][1], cols[4][1] + cols[4][2] - cols[1][1] } }, { c })
        ry = ry + rh
      end
    end
  end
  local ts = gk(page, "TORQUESPLIT")
  if ts then
    row(kit.trim(ts.caption), hx, ry, w - px(32), rh, cap_w, { { cols[1][1], cols[4][1] + cols[4][2] - cols[1][1] } }, { ts })
    ry = ry + rh
    local a, b = split(value_of(ts))
    if a and b and ry + px(40) < y + h then ry = split_bar(hx, ry + px(6), w - px(32), lang.t("garage.torque", "Torque front : rear"), a, b) + px(6) end
  end
  return ry - y + px(8)
end

local THIRD = { "SPRING", "PACKERS", "SLOWBUMP", "SLOWREBOUND", "FASTBUMP", "FASTREBOUND" }

local function third_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.third", "Third springs"))
  local cap_w = math.max(px(110), w * 0.36)
  local cw = (w - px(32) - cap_w - px(12)) / 2
  local cols = { { cap_w, cw - px(6) }, { cap_w + cw + px(12), cw - px(6) } }
  local hx = x + px(16)
  gfx.text(F.mono_m, fs(10), hx + cols[1][1], top, lang.upper(lang.t("garage.front", "Front")), C.label)
  gfx.text(F.mono_m, fs(10), hx + cols[2][1], top, lang.upper(lang.t("garage.rear", "Rear")), C.label)
  local ry = top + px(18)
  local rh = math.max(px(30), math.min(px(44), (h - (ry - y)) / #THIRD))
  for _, k in ipairs(THIRD) do
    local f, r = gk(page, "FRONT3RD" .. k), gk(page, "REAR3RD" .. k)
    if f or r then
      row(kit.trim((f or r).caption), hx, ry, w - px(32), rh, cap_w, cols, { f, r })
      ry = ry + rh
    end
  end
  return ry - y + px(8)
end

local function draw_advanced(page, body, cols, stacked)
  local a, b, c = cols[1], cols[2], cols[3]
  if stacked then
    local y = a.y
    y = y + advanced_corner_panel(page, a.x, y, a.w, px(560)) + px(14)
    y = y + third_panel(page, a.x, y, a.w, px(380)) + px(14)
    changes_panel(a.x, y, a.w, px(240))
    return y + px(240)
  end
  advanced_corner_panel(page, a.x, a.y, a.w, a.h)
  third_panel(page, b.x, b.y, b.w, b.h)
  if c then changes_panel(c.x, c.y, c.w, c.h - px(76)) end
end

-- BASIC (ADVANCED PAGE 7): the four sliders between their two words, and the estimates.
local SLIDERS = { "BASICDOWNFORCE", "BASICGEARING", "BASICBALANCE", "BASICRIDE" }

-- The words at each end of a slider: the page's texts on its line (left of its middle, right of it).
local function ends(page, s)
  local left, right, title
  for _, c in ipairs(page.controls) do
    if c.type == "text" and not c.layer and math.abs(c.y - s.y) <= 6 then
      local l = kit.label_of(c)
      if c.x < 440 then title = l elseif c.x < 600 then left = l else right = l end
    end
  end
  return title, left, right
end

local function basic_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.basic", "Basic setup"))
  local ry = top + px(6)
  local rh = math.max(px(64), math.min(px(96), (h - (ry - y)) / 4))
  for _, k in ipairs(SLIDERS) do
    local s = by_kind(page, "APP_SLIDER_GARAGE_" .. k)
    if s then
      local title, left, right = ends(page, s)
      st.caption(x + px(16), ry, title or "", C.text2, 12)
      local sx, sw = x + px(16), w - px(32)
      kit.slider(s, sx, ry + px(20), sw, px(30), { caption = false })
      gfx.text(F.mono_m, fs(11), sx, ry + px(52), lang.upper(left or ""), C.label)
      gfx.text(F.mono_m, fs(11), sx + sw - px(56), ry + px(52), lang.upper(right or ""), C.label, "right")
      ry = ry + rh
    end
  end
  return ry - y
end

local function estimates_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.estimates", "Estimates"))
  local items = {
    { "APP_TEXTVALUE_GARAGETOPSPEEDHEADER", "APP_TEXTVALUE_GARAGETOPSPEED" },
    { "APP_TEXTVALUE_GARAGECORNERINGHEADER", "APP_TEXTVALUE_GARAGECORNERING" },
    { "APP_TEXTVALUE_GARAGEACCELHEADER", "APP_TEXTVALUE_GARAGEACCELERATION" },
  }
  local cy = top
  local ih = math.min(px(96), (h - (top - y) - px(10)) / 3)
  for _, it in ipairs(items) do
    local hc, vc = by_kind(page, it[1]), by_kind(page, it[2])
    if hc or vc then
      st.well(x + px(16), cy, w - px(32), ih - px(10))
      local head = kit.label_of(hc):gsub("%s*:%s*$", "")
      gfx.text(F.mono_m, fs(11), x + px(28), cy + px(10), gfx.fit(F.mono_m, fs(11), lang.upper(head), w - px(56)), C.label)
      local v = kit.label_of(vc)
      local vz = st.fit_size(F.mono_m, fs(30), v, w - px(56))
      gfx.text(F.mono_m, vz, x + px(28), cy + px(26), v, C.text)
      if vc then data.setup_seen(it[2], head, v) end
      cy = cy + ih
    end
  end
  return cy - y
end

local function draw_basic(page, body, cols, stacked)
  local a, b, c = cols[1], cols[2], cols[3]
  if stacked then
    local y = a.y
    y = y + basic_panel(page, a.x, y, a.w, px(420)) + px(14)
    y = y + estimates_panel(page, a.x, y, a.w, px(320)) + px(14)
    changes_panel(a.x, y, a.w, px(240))
    return y + px(240)
  end
  basic_panel(page, a.x, a.y, a.w, a.h)
  estimates_panel(page, b.x, b.y, b.w, math.min(b.h, px(360)))
  if c then changes_panel(c.x, c.y, c.w, c.h - px(76)) end
end

-- SETUPS (BASIC GARAGE SETUPS): the setups' files and their buttons, the tyres, the fuel and the stops as stints.
local function files_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.files", "Setup files"))
  local fl = by_kind(page, "APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERLIST")
  local fc = by_kind(page, "APP_UNIQUE_SELBOX_GARAGESETTINGSFOLDERCONTENTDISPLAY")
  local toggle = by_kind(page, "APP_TOGGLERELEVANTSETUPS")
  local bh = px(34)
  local texts_h = px(46)
  local lh = h - (top - y) - bh * 2 - px(10) - texts_h - px(24)
  local half = (w - px(32) - px(12)) / 2
  local lx = x + px(16)
  local function head(c, kind, hx)
    for _, t in ipairs(page.controls) do
      if t.type == "text" and not t.layer and c and math.abs(t.y + t.h - c.y) < 22 and math.abs(t.x - c.x) < 8 then
        st.caption(hx, top - px(2), kit.label_of(t), C.label, 10)
        return
      end
    end
  end
  if fl then head(fl, nil, lx) kit.list(fl, lx, top + px(16), half, lh, { size = 13 }) end
  if fc then head(fc, nil, lx + half + px(12)) kit.list(fc, lx + half + px(12), top + px(16), half, lh, { size = 13 }) end
  if toggle then
    local tw = math.min(px(110), half * 0.4)
    kit.button(toggle, lx + 2 * half + px(12) - tw, top - px(6), tw, px(22), { size = 11 })
  end
  -- the buttons: load, save, set as default, delete, factory
  local by = top + px(16) + lh + px(10)
  local buttons = {}
  for _, k in ipairs({ "APP_BUTTON_GARAGE_LOADSETUP", "APP_BUTTON_GARAGE_SETSETUPASDEFAULT", "APP_BUTTON_GARAGE_TODELETESETUP", "APP_BUTTON_GARAGE_LOADFACTORYDEFAULTS" }) do
    local c = by_kind(page, k)
    if c then buttons[#buttons + 1] = c end
  end
  for _, c in ipairs(page.controls) do
    if c.type == "button" and c.targets and c.targets[1] == "GARAGE_SAVE_FILE_TEXT_INPUT" then table.insert(buttons, 2, c) end
  end
  local per = math.max(1, math.min(#buttons, w >= px(420) and 3 or 2))
  local bw = (w - px(32) - px(8) * (per - 1)) / per
  for i, c in ipairs(buttons) do
    local col, rw = (i - 1) % per, math.floor((i - 1) / per)
    kit.button(c, lx + col * (bw + px(8)), by + rw * (bh + px(8)), bw, bh, { size = 13 })
  end
  local ty = by + math.ceil(#buttons / per) * (bh + px(8)) + px(4)
  for _, k in ipairs({ "APP_TEXTVALUE_CURRENTVEHICLESETUP", "APP_TEXTVALUE_FAVORITEGARAGESETUP" }) do
    local c = by_kind(page, k)
    if c and ty + px(18) < y + h then
      local t = kit.label_of(c)
      gfx.text(F.mono_m, fs(11), lx, ty, gfx.fit(F.mono_m, fs(11), t, w - px(32)), C.muted)
      ty = ty + px(20)
    end
  end
end

local function strategy_panel(page, x, y, w, h)
  local top = panel(x, y, w, h, lang.t("garage.strategy", "Tyres · fuel · strategy"))
  local lx, lw = x + px(16), w - px(32)
  local rh = math.max(px(32), math.min(px(42), (h - (top - y)) / 12))
  local cap_w = lw * 0.46
  local cy = top
  for _, k in ipairs({ "FRONTTIRECOMPOUND", "REARTIRECOMPOUND" }) do
    local c = gk(page, k)
    if c then
      row(kit.trim(c.caption), lx, cy, lw, rh, cap_w, { { cap_w, lw - cap_w } }, { c })
      cy = cy + rh
    end
  end
  cy = cy + px(10)
  local stops = {}
  for _, k in ipairs({ "FUELLEVEL", "NUMPITSTOPS", "PITSTOPONE", "PITSTOPTWO", "PITSTOPTHREE" }) do
    local c = gk(page, k)
    if c then
      row(kit.trim(c.caption), lx, cy, lw, rh, cap_w, { { cap_w, lw - cap_w } }, { c })
      cy = cy + rh
    end
  end
  -- the stints: the laps each fill gives (the garage writes them: "36L (34 laps)"), the stops between them
  local n = num(value_of(gk(page, "NUMPITSTOPS"))) or 0
  local fills = { gk(page, "FUELLEVEL"), gk(page, "PITSTOPONE"), gk(page, "PITSTOPTWO"), gk(page, "PITSTOPTHREE") }
  local stints = {}
  for i = 1, math.min(4, n + 1) do
    local v = value_of(fills[i])
    local litres = num(v)
    local laps = tonumber(v:match("%((%d+)")) or nil
    if laps then stints[#stints + 1] = { laps = laps, litres = litres, text = v } end
  end
  if #stints > 0 and cy + px(80) < y + h then
    cy = cy + px(14)
    st.caption(lx, cy, lang.t("garage.stints", "Stints"), C.label, 10)
    cy = cy + px(18)
    local total = 0
    for _, s in ipairs(stints) do total = total + s.laps end
    local bx = lx
    local bh = px(30)
    for i, s in ipairs(stints) do
      local sw = (lw - (#stints - 1) * px(6)) * s.laps / math.max(1, total)
      gfx.rect(bx, cy, sw, bh, i == 1 and "#00C2FF8C" or "#00C2FF4D")
      if s.laps <= 40 then
        for k = 1, s.laps - 1 do gfx.rect(bx + sw * k / s.laps, cy, 1, bh, "#0A0B0C80") end
      end
      local lab = string.format("%d", s.laps)
      if sw > gfx.measure(F.mono_b, fs(12), lab) + px(8) then
        gfx.text(F.mono_b, fs(12), bx + px(4), cy + (bh - st.line_h(F.mono_b, fs(12))) / 2, lab, "#FFFFFF")
      end
      if s.litres then
        gfx.text(F.mono_m, fs(11), bx + px(2), cy + bh + px(4), gfx.fit(F.mono_m, fs(11), string.format("%g L", s.litres), math.max(px(24), sw - px(2))), C.text2)
      end
      bx = bx + sw
      if i < #stints then
        gfx.rect(bx, cy, px(6), bh, C.warn)
        bx = bx + px(6)
      end
    end
    cy = cy + bh + px(24)
  end
  return cy - y
end

local function draw_setups(page, body, cols, stacked)
  local a, b, c = cols[1], cols[2], cols[3]
  if stacked then
    local y = a.y
    files_panel(page, a.x, y, a.w, px(560))
    y = y + px(574)
    y = y + strategy_panel(page, a.x, y, a.w, px(560)) + px(14)
    changes_panel(a.x, y, a.w, px(240))
    return y + px(240)
  end
  files_panel(page, a.x, a.y, a.w, a.h)
  strategy_panel(page, b.x, b.y, b.w, b.h)
  if c then changes_panel(c.x, c.y, c.w, c.h - px(76)) end
end

local DRAW = {
  ["ADVANCED PAGE 6 (DAMPERS)"] = { draw_dampers, { 0.85, 1.35, 0.9 } },
  ["ADVANCEDGARAGEPAGE5"] = { draw_general, { 1, 1, 1 } },
  ["ADVANCEDGARAGEPAGE1"] = { draw_advanced, { 1.35, 1, 0.8 } },
  ["ADVANCED PAGE 7 GARAGE"] = { draw_basic, { 1.4, 0.8, 0.8 } },
  ["BASIC GARAGE SETUPS"] = { draw_setups, { 1.2, 1, 0.8 } },
}

function M.draw(page, body, under)
  remember(page)
  if page.name == "BASIC GARAGE SETUPS" then
    local cur = kit.label_of(by_kind(page, "APP_TEXTVALUE_CURRENTVEHICLESETUP"))
    local name = cur:match(":%s*(.+)$")
    if name then data.setup_name = kit.trim(name) end
  end
  local y = setup_bar(page, body.x, body.y, body.w)
  local def = DRAW[page.name]
  local h = body.y + body.h - y
  local shares = def[2]
  local three = scr.class ~= "compact" and scr.class ~= "stacked"
  if not three and scr.class == "compact" then shares = { shares[1], shares[2] } end
  local cols, stacked = columns(body.x, y, body.w, h, shares)
  if stacked then
    gfx.clip(body.x - px(4), y, body.w + px(8), h - px(84))
    kit.clip = { x = body.x - px(4), y = y, w = body.w + px(8), h = h - px(84) }
    for _, c in ipairs(cols) do c.y = y - scroll end
    local bottom = def[1](page, body, cols, true)
    kit.clip = nil
    gfx.unclip()
    content_h = (bottom or y) + scroll - y
    M.scroll_box = { x = body.x, y = y, w = body.w, h = h - px(84) }
  else
    M.scroll_box = nil
    scroll = 0
    def[1](page, body, cols, false)
  end
  -- Drive: at the foot of the last column
  local last = cols[#cols]
  local bw = stacked and body.w or last.w
  drive_button(page, stacked and body.x or last.x, body.y + body.h - px(62), bw, px(62))
end

function M.input(ev, page)
  if ev.type == "key" and ev.key == "enter" and not kit.has_focus() then
    local c = by_kind(page, "APP_BUTTON_TOREALTIME")
    if c and c.state ~= "disabled" then kit.press(c) return true end
  end
  if ev.type == "wheel" and M.scroll_box then
    local h = kit.at(ev.x, ev.y)
    if h and h.wheel then return false end
    local b = M.scroll_box
    if ev.x >= b.x and ev.x < b.x + b.w and ev.y >= b.y and ev.y < b.y + b.h then
      scroll = math.max(0, math.min(math.max(0, content_h - b.h), scroll - ev.dir * px(60)))
      return true
    end
  end
  return false
end

return M
