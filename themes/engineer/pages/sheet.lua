-- Engineer's sheets: the pages of settings (options, controls, force feedback, difficulty, rules, display, sound, the
-- weather, a season's options, the profile, the multiplayer's rules) read as the station's data sheets. Each widget of
-- the page becomes a row (its caption, its control, the links the game puts beside it), the rows keep the page's order
-- and grouping (its columns, its headings), and flow into as many columns as the screen holds; the page's tabs head
-- the sheet, its actions close it. Nothing is the page's logic: every row is the page's own widget.
local M = {}
local st, kit, generic, data, chrome, C, F, px, fs
local scr
local scroll = 0
local content_h = 0
local scroll_page = nil

function M.init(env)
  st, kit, generic, data, chrome = env.style, env.kit, env.generic, env.data, env.chrome
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

-- A page for a sheet: one of widgets that set values (spinners, sliders, checks, text boxes), not a dialog.
function M.match(page)
  local n, boxes, show = 0, 0, false
  for _, c in ipairs(page.controls) do
    if not c.layer then
      if c.type == "spinner" or c.type == "slider" or c.type == "check" or c.type == "textbox" then n = n + 1 end
      if c.type == "textbox" then boxes = boxes + 1 end
      if c.type == "showroom" or c.type == "timeline" then show = true end
    end
  end
  return (n >= 4 or boxes >= 2) and not show
end

local function trim(s)
  return kit.trim(s)
end

local function is_link(c)
  -- a small button beside a row (the game's arrow to the row's own page)
  return c.type == "button" and c.targets and c.targets[1] and c.w <= 60 and c.h <= 24
end

local function center_y(c)
  return c.y + c.h / 2
end

-- The page's tab strip: its buttons and its own label on the row of tabs (the game's strip at the top of the page).
local function tabs_of(page, used)
  local cand = {}
  for _, c in ipairs(page.controls) do
    if not c.layer and c.y >= 50 and c.y <= 100 and c.h <= 26 and c.x >= 190 and c.w >= 60 and c.w <= 130 then
      local l = kit.label_of(c)
      if l ~= "" and (c.type == "button" or c.type == "text") and not (c.font and c.font:find("^r_font_header")) then
        cand[#cand + 1] = { c = c, x = c.x, y = c.y, on = c.type == "text" }
      end
    end
  end
  -- a row of tabs: at least two on one line, one of them a button (a text alone is a heading)
  local t = {}
  for _, a in ipairs(cand) do
    local n, buttons = 0, 0
    for _, b in ipairs(cand) do
      if math.abs(a.y - b.y) <= 8 then
        n = n + 1
        if not b.on then buttons = buttons + 1 end
      end
    end
    if n >= 2 and buttons >= 1 then
      t[#t + 1] = a
      used[a.c.id] = true
    end
  end
  table.sort(t, function(a, b) return a.y < b.y - 8 or (math.abs(a.y - b.y) <= 8 and a.x < b.x) end)
  return t
end

-- The rows of the sheet, in the page's order: {kind = "row" | "list" | "head" | "note" | "pics" | "inputs", ...}.
local function build(page)
  local used = {}
  local tabs = tabs_of(page, used)
  local back, actions, links = nil, {}, {}
  local backs = nil
  local title = generic.title_of(page)
  -- the controls first, with their captions and their links
  local entries = {}
  local texts = {}
  for _, c in ipairs(page.controls) do
    if not c.layer and not used[c.id] then
      if c.type == "text" then
        if kit.label_of(c) ~= "" and not c.kind:find("GAMEMESSAGE") then texts[#texts + 1] = c end
      elseif is_link(c) then
        links[#links + 1] = c
      end
    end
  end
  local function col_of(c)
    if c.w >= 450 then return 3 end
    return (c.x + c.w / 2) < 500 and 1 or 2
  end
  local function take_text(c, prefer_left)
    local best, bd = nil, 1e9
    for _, t in ipairs(texts) do
      if not used[t.id] and math.abs(center_y(t) - center_y(c)) <= 10 then
        local d = (t.x + t.w <= c.x + 4) and (c.x - (t.x + t.w)) or (t.x >= c.x + c.w - 4 and (t.x - (c.x + c.w)) + 50 or 1e6)
        if c.type == "check" and t.x >= c.x then d = t.x - c.x end
        if d < bd and d < 320 then best, bd = t, d end
      end
    end
    if best then used[best.id] = true return kit.label_of(best) end
    return ""
  end
  for _, c in ipairs(page.controls) do
    if not c.layer and not used[c.id] then
      local t = c.type
      if t == "spinner" or t == "slider" or t == "check" or t == "textbox" then
        local cap = trim(c.caption)
        if cap == "" then cap = take_text(c) end
        if cap == "" and c.tooltip then cap = trim(c.tooltip) end
        local e = { kind = "row", c = c, caption = cap, col = col_of(c), y = c.y, links = {} }
        for _, l in ipairs(links) do
          if not used[l.id] and math.abs(center_y(l) - center_y(c)) <= 10 then
            e.links[#e.links + 1] = l
            used[l.id] = true
          end
        end
        entries[#entries + 1] = e
        used[c.id] = true
      elseif t == "list" then
        entries[#entries + 1] = { kind = "list", c = c, col = col_of(c), y = c.y, h = c.h }
        used[c.id] = true
      elseif t == "button" or t == "toggle" then
        if c.kind == "APP_BUTTON_BASICCONTROLNAV" or c.kind == "APP_BUTTON_TRACKPAGEBACK" or (generic.invisible(c) == false and kit.label_of(c) == "" and c.y < 60) then
          if back then
            backs = backs or {}
            backs[#backs + 1] = c
          else
            back = c
          end
          used[c.id] = true
        elseif not generic.invisible(c) and not is_link(c) then
          actions[#actions + 1] = c
          used[c.id] = true
        end
      elseif t == "picture" then
        if c.kind:find("^APP_PICTURE_TEST") then
          -- the input test: the controller's values (the widget's share, game.inputs), as the station's gauges
          if game.inputs or c.share then
            entries.inputs = entries.inputs or { kind = "inputs", col = col_of(c), y = c.y, pics = {} }
            entries.inputs.pics[#entries.inputs.pics + 1] = c
          end
          used[c.id] = true
        elseif c.images and c.images[1] and c.images[1].file and not generic.is_frame(c) then
          entries[#entries + 1] = { kind = "pic", c = c, col = col_of(c), y = c.y }
          used[c.id] = true
        end
      end
    end
  end
  if entries.inputs then
    entries[#entries + 1] = entries.inputs
    entries.inputs = nil
  end
  -- the widgets of one line of the page (a session's check, its weather spinner, its link) make one row
  table.sort(entries, function(a, b) return (a.c and a.c.x or 0) < (b.c and b.c.x or 0) end)
  for _, e in ipairs(entries) do
    if e.kind == "row" and not e.merged then
      for _, o in ipairs(entries) do
        if o ~= e and o.kind == "row" and not o.merged and not o.extra and math.abs(center_y(o.c) - center_y(e.c)) <= 8 then
          local gap = o.c.x - (e.c.x + e.c.w)
          local last = e.extra and e.extra[#e.extra].c or e.c
          gap = o.c.x - (last.x + last.w)
          -- (two widgets each with its own caption are two rows: only a check, or a widget without a caption, joins)
          if gap > -10 and gap < 260 and (e.c.type == "check" or o.caption == "" or kit.trim(o.c.caption) == "") then
            e.extra = e.extra or {}
            e.extra[#e.extra + 1] = o
            o.merged = true
            for _, l in ipairs(o.links) do e.links[#e.links + 1] = l end
            if e.caption == "" then e.caption = o.caption end
          end
        end
      end
      if e.extra and e.c.type ~= "check" then e.col = 1 end
    end
  end
  local kept = {}
  for _, e in ipairs(entries) do if not e.merged then kept[#kept + 1] = e end end
  entries = kept
  -- two columns only when the page has rows side by side; else one flow in the page's order from the top
  local two = false
  for _, a in ipairs(entries) do
    for _, b in ipairs(entries) do
      if a.col == 1 and b.col == 2 and a.kind == "row" and b.kind == "row" and math.abs(a.y - b.y) < 30 then two = true end
    end
  end
  -- the links left: rows of their own (a link without a row beside it)
  for _, l in ipairs(links) do
    if not used[l.id] then
      entries[#entries + 1] = { kind = "link", c = l, col = col_of(l), y = l.y }
      used[l.id] = true
    end
  end
  -- the texts left: headings (the game's large font, or a centred text above rows) and notes
  for _, t in ipairs(texts) do
    if not used[t.id] then
      local l = kit.label_of(t)
      local head = (t.font and t.font:find("^r_font_header")) or t.kind:find("ALIGN_CENTER")
      if not (head and lang.upper(l) == lang.upper(title)) then
        entries[#entries + 1] = { kind = head and "head" or "note", text = l, col = col_of(t), y = t.y, c = t }
      end
      used[t.id] = true
    end
  end
  if not two then
    for _, e in ipairs(entries) do e.col = 1 end
  end
  table.sort(entries, function(a, b)
    if a.col ~= b.col then return a.col < b.col end
    if a.y ~= b.y then return a.y < b.y end
    return (a.c and a.c.x or 0) < (b.c and b.c.x or 0)
  end)
  -- a heading with no row after it in its column is a note
  for i, e in ipairs(entries) do
    if e.kind == "head" then
      local nx = entries[i + 1]
      if not nx or nx.col ~= e.col or nx.kind == "head" then e.kind = "note" end
    end
  end
  return { tabs = tabs, back = back, backs = backs, actions = actions, entries = entries, used = used }
end

-- ---- the entries' heights and drawing ----

local function entry_h(e, w, rh)
  if e.kind == "row" then return rh end
  if e.kind == "link" then return rh end
  if e.kind == "head" then return px(34) end
  if e.kind == "note" then
    local tw = gfx.measure(F.body, fs(13), e.text)
    local lines = math.max(1, math.ceil(tw / math.max(1, w - px(8))))
    return math.min(4, lines) * st.line_h(F.body, fs(13)) + px(10)
  end
  if e.kind == "list" then return math.max(px(140), math.min(px(320), e.h * 1.15 * scr.s)) end
  if e.kind == "pic" then return math.max(px(80), math.min(px(200), e.c.h * 1.1 * scr.s)) end
  if e.kind == "inputs" then return px(96) end
  return rh
end

-- The input test: the game's bars of the controller's axes (their pictures' share), as the station's gauges.
local function inputs(e, x, y, w, h)
  st.well(x, y, w, h - px(8))
  local names = { TESTSTEERING = lang.t("input.steering", "Steering"), TESTTHROTTLE = lang.t("input.throttle", "Throttle"),
                  TESTBRAKE = lang.t("input.brake", "Brake"), TESTCLUTCH = lang.t("input.clutch", "Clutch") }
  local order = { "TESTSTEERING", "TESTTHROTTLE", "TESTBRAKE", "TESTCLUTCH" }
  local gw = (w - px(24)) / 4
  for i, k in ipairs(order) do
    local c = nil
    for _, p in ipairs(e.pics) do if p.kind == "APP_PICTURE_" .. k then c = p end end
    local gx = x + px(12) + (i - 1) * gw
    gfx.text(F.mono_m, fs(10), gx, y + px(10), lang.upper(names[k]), C.label)
    local v = game.inputs and game.inputs() or {}
    local share = c and c.share or nil
    if share == nil then
      if k == "TESTSTEERING" then share = v.steer
      elseif k == "TESTTHROTTLE" then share = v.throttle
      elseif k == "TESTBRAKE" then share = v.brake
      elseif k == "TESTCLUTCH" then share = v.clutch end
    end
    if share and k == "TESTSTEERING" then share = (share + 1) / 2 end
    local by = y + px(34)
    gfx.rect(gx, by, gw - px(14), px(10), "#1E2226")
    if share then
      share = math.max(0, math.min(1, share))
      if k == "TESTSTEERING" then
        gfx.rect(gx + (gw - px(14)) / 2, by - px(3), 1, px(16), C.dim)
        gfx.rect(gx + (gw - px(14)) * share - px(2), by - px(3), px(4), px(16), C.accent)
      else
        local col = k == "TESTBRAKE" and C.bad or (k == "TESTTHROTTLE" and C.good or C.warn)
        gfx.rect(gx, by, (gw - px(14)) * share, px(10), col)
      end
    end
  end
end

local function draw_entry(e, x, y, w, h, cap_w)
  local c = e.c
  if e.kind == "row" then
    local lw = 0
    if #e.links > 0 then lw = #e.links * (px(30) + px(6)) end
    local cw = w - cap_w - lw
    local cz = fs(13)
    st.vtext(F.medium, cz, x, y, h, gfx.fit(F.medium, cz, e.caption, cap_w - px(10)), c.state == "disabled" and C.dim or C.text2)
    local ch = math.min(h - px(10), px(30))
    local cy = y + (h - ch) / 2
    local list = { e }
    for _, o in ipairs(e.extra or {}) do list[#list + 1] = o end
    local cx = x + cap_w
    local checks = 0
    for _, o in ipairs(list) do if o.c.type == "check" then checks = checks + 1 end end
    local rest = cw - checks * (ch + px(10))
    local others = #list - checks
    for _, o in ipairs(list) do
      local oc = o.c
      if oc.type == "check" then
        kit.check(oc, cx, cy, ch, ch, { caption = "" })
        cx = cx + ch + px(10)
      else
        local ww = others > 0 and (rest - px(8) * (others - 1)) / others or rest
        if o ~= e and o.caption ~= "" and o.caption ~= e.caption and ww > px(200) then
          -- a second widget's own caption, small, before it
          local lw = math.min(ww * 0.35, gfx.measure(F.medium, fs(12), o.caption) + px(8))
          st.vtext(F.medium, fs(12), cx, cy, ch, gfx.fit(F.medium, fs(12), o.caption, lw - px(4)), C.label)
          cx, ww = cx + lw, ww - lw
        end
        if oc.type == "spinner" then
          kit.spinner(oc, cx, cy, ww, ch, { caption = false, size = 13 })
        elseif oc.type == "slider" then
          kit.slider(oc, cx, cy, ww, ch, { caption = false })
        elseif oc.type == "textbox" then
          kit.textbox(oc, cx, cy, ww, ch)
        end
        cx = cx + ww + px(8)
      end
    end
    local lx = x + w - lw
    for _, l in ipairs(e.links) do
      local key = kit.key_of(l)
      lx = lx + px(6)
      st.button(lx, cy, px(30), ch, "›", { hot = kit.hot(key), focus = kit.focused(key), size = 16, font = F.bold })
      kit.hit({ key = key, x = lx, y = cy, w = px(30), h = ch, id = l.id, act = function() kit.press(l) end })
      lx = lx + px(30)
    end
    gfx.rect(x, y + h - 1, w, 1, C.row_line)
  elseif e.kind == "link" then
    local label = generic.button_label(c)
    kit.button(c, x, y + px(4), math.min(w, gfx.measure(F.medium, fs(13), label) + px(40)), h - px(8), { label = label .. "  ›", size = 13, align = "left" })
  elseif e.kind == "head" then
    st.caption(x, y + px(14), e.text, C.accent, 11)
    gfx.rect(x, y + px(30), w, 1, C.well_line)
  elseif e.kind == "note" then
    local tz = fs(13)
    local lh = st.line_h(F.body, tz)
    local line, ly, n = "", y + px(4), 0
    local col = c and c.kind:find("TEXTVALUE") and C.text or C.muted
    for word in e.text:gmatch("%S+") do
      local try = line == "" and word or (line .. " " .. word)
      if gfx.measure(F.body, tz, try) > w - px(8) and line ~= "" then
        gfx.text(F.body, tz, x, ly, line, col)
        ly, n, line = ly + lh, n + 1, word
        if n >= 3 then break end
      else
        line = try
      end
    end
    if line ~= "" and n < 4 then gfx.text(F.body, tz, x, ly, gfx.fit(F.body, tz, line, w - px(8)), col) end
  elseif e.kind == "list" then
    kit.list(c, x, y + px(4), w, h - px(12), { size = 13 })
  elseif e.kind == "pic" then
    st.well(x, y + px(4), w, h - px(12))
    local im = c.images[1]
    local ih = h - px(24)
    local iw = math.min(w - px(16), ih * (im.w / math.max(1, im.h)))
    gfx.game_image(im.name, x + (w - iw) / 2, y + px(10), iw, ih)
  elseif e.kind == "inputs" then
    inputs(e, x, y, w, h)
  end
end

-- ---- the page ----

function M.measure(page, w)
  local s = build(page)
  local rh = math.max(px(34), math.min(px(42), st.line_h(F.medium, fs(13)) + px(18)))
  local h = 0
  for _, e in ipairs(s.entries) do h = h + entry_h(e, w, rh) end
  if s.back or #s.tabs > 0 then h = h + px(48) end
  if #s.actions > 0 then h = h + px(66) end
  return h + px(32)
end

function M.draw(page, body, under)
  local s = build(page)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  -- the invisible hot areas of the page, under everything (their places mapped as the generic layout does)
  do
    local a = generic.fit_box({ x = 0, y = 0, w = 800, h = 600 }, x0, y0, w0, h0)
    for _, c in ipairs(page.controls) do
      if not c.layer and not s.used[c.id] and generic.invisible(c) and c.state ~= "disabled" then
        local x, y, w, h = generic.map(a, c)
        kit.hit({ key = kit.key_of(c), x = x, y = y, w = w, h = h, id = c.id, nav = false, act = function() kit.press(c) end })
      end
    end
  end
  -- the tab strip: the way back, the page's tabs
  local th = px(34)
  local tx = x0
  if s.back then
    local label = generic.button_label(s.back)
    local bw = math.min(px(220), gfx.measure(F.semi, fs(13), label) + px(40))
    kit.button(s.back, tx, y0, bw, th, { label = "‹  " .. label, size = 13, font = F.semi })
    -- the page's other buttons that go the same way (the game puts two there): the same place
    for _, b in ipairs(s.backs or {}) do
      kit.hit({ key = kit.key_of(b), x = tx, y = y0, w = bw, h = th, id = b.id, act = function() kit.press(b) end })
    end
    tx = tx + bw + px(16)
  end
  local total = 0
  for _, t in ipairs(s.tabs) do
    t.w = gfx.measure(F.semi, fs(13), kit.label_of(t.c)) + px(28)
    total = total + t.w + px(6)
  end
  local room = x0 + w0 - tx
  local k = total > room and room / total or 1
  for _, t in ipairs(s.tabs) do
    local tw = math.max(px(50), t.w * k)
    local key = kit.key_of(t.c)
    st.button(tx, y0, tw - px(6), th, kit.label_of(t.c), { on = t.on, hot = kit.hot(key), focus = kit.focused(key), size = 13, font = F.semi })
    if not t.on then
      local c = t.c
      kit.hit({ key = key, x = tx, y = y0, w = tw - px(6), h = th, id = c.id, act = function() kit.press(c) end })
    end
    tx = tx + tw
  end
  local top = (s.back or #s.tabs > 0) and y0 + th + px(14) or y0
  -- the actions at the foot: the page's primary one (its last, LOAD CIRCUIT, CREATE SEASON...) cyan
  local ah = #s.actions > 0 and px(52) or 0
  local area_h = y0 + h0 - top - (ah > 0 and ah + px(14) or 0)
  -- the columns: as many as the width holds (520 s each), as few as the rows need
  local rh = math.max(px(34), math.min(px(42), st.line_h(F.medium, fs(13)) + px(18)))
  local maxcols = math.max(1, math.min(3, math.floor(w0 / px(500))))
  local function heights(cw)
    local total_h = 0
    for _, e in ipairs(s.entries) do total_h = total_h + entry_h(e, cw, rh) end
    return total_h
  end
  local ncols = 1
  for n = 1, maxcols do
    ncols = n
    local cw = (w0 - px(16) * (n - 1)) / n
    if heights(cw) / n <= area_h - px(40) then break end
  end
  local gap = px(16)
  local cw = (w0 - gap * (ncols - 1)) / ncols
  local pad = px(16)
  local inner = cw - 2 * pad
  local cap_w = math.min(inner * 0.5, math.max(inner * 0.38, px(200)))
  -- the entries flowed into the columns (a column breaks before a heading when it can)
  local need = heights(cw)
  local per = need / ncols
  local cols = {}
  local ci, acc = 1, 0
  cols[1] = {}
  for i, e in ipairs(s.entries) do
    local eh = entry_h(e, cw, rh)
    if acc > 0 and ci < ncols and (acc + eh > per + rh * 0.5 or (e.kind == "head" and acc + eh > per * 0.7)) then
      ci = ci + 1
      cols[ci] = {}
      acc = 0
    end
    table.insert(cols[ci], e)
    acc = acc + eh
  end
  local stacked = need / ncols > area_h - px(40)
  if scroll_page ~= page.name then scroll, scroll_page = 0, page.name end
  if stacked then
    gfx.clip(x0 - px(4), top, w0 + px(8), area_h)
    kit.clip = { x = x0 - px(4), y = top, w = w0 + px(8), h = area_h }
  else
    scroll = 0
  end
  local maxh = 0
  for i = 1, ncols do
    local x = x0 + (i - 1) * (cw + gap)
    local ch = 0
    for _, e in ipairs(cols[i] or {}) do ch = ch + entry_h(e, cw, rh) end
    local ph = stacked and ch + 2 * pad or area_h
    st.panel(x, top - scroll, cw, ph)
    local y = top + pad - scroll
    for _, e in ipairs(cols[i] or {}) do
      local eh = entry_h(e, cw, rh)
      draw_entry(e, x + pad, y, inner, eh, cap_w)
      y = y + eh
    end
    maxh = math.max(maxh, ch + 2 * pad)
  end
  if stacked then
    kit.clip = nil
    gfx.unclip()
    content_h = maxh
    M.scroll_box = { x = x0, y = top, w = w0, h = area_h }
  else
    M.scroll_box = nil
  end
  -- the actions
  if ah > 0 then
    local ay = y0 + h0 - ah
    local ax = x0
    -- the page's action that leads on (LOAD CIRCUIT, CREATE SEASON, JOIN...: the game's bottom-right button) is cyan
    local last = nil
    for _, c in ipairs(s.actions) do
      if c.kind:find("CIRCUITSELECT") or c.kind:find("NEWSEASON") or c.kind:find("MULTIPLAYER_JOIN") or c.kind:find("SELECTVEHICLE") or c.y >= 560 then last = c end
    end
    local primary_w = 0
    if last then
      primary_w = math.min(px(380), w0 * 0.4)
      kit.button(last, x0 + w0 - primary_w, ay, primary_w, ah, { primary = true, label = kit.label_of(last), key = lang.upper(lang.t("key.enter", "Enter")), size = 20 })
    else
      last = nil
    end
    for _, c in ipairs(s.actions) do
      if c ~= last then
        local label = generic.button_label(c)
        local bw = math.min(px(260), gfx.measure(F.medium, fs(14), label) + px(36))
        if ax + bw > x0 + w0 - primary_w - px(12) then bw = math.max(px(60), x0 + w0 - primary_w - px(12) - ax) end
        kit.button(c, ax, ay, bw, ah, { label = label, size = 14 })
        ax = ax + bw + px(10)
      end
    end
  end
end

function M.input(ev, page)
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
