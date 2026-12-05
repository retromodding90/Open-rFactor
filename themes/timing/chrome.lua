-- Timing Board's frame around a page (design C): the header (OPEN rFACTOR, the series, the profile, the credits, the
-- page's title), the main menus' index under it (the navigation bar's three branches and their tabs, every entry of the
-- game's menu on one dense line), and the footer (the laps the theme saw this run, the message line, the keys).
local chrome = {}

local st, W, C, F
local scr
local titles = {}       -- a page's title: the caption of the press that opened it (the game's words), by page name
local seen_laps = { last = nil, best = nil } -- the laps the theme saw this run (timing.lua fills them)

function chrome.init(style, widgets)
  st, W = style, widgets
  C, F = style.color, style.font
end

function chrome.resize(screen)
  scr = screen
end

function chrome.laps()
  return seen_laps
end

-- The profile's best lap on the chosen circuit (its record for the car's class, else for every class), read once a
-- second (game.records).
local rec_cache, rec_at = nil, -10
function chrome.record()
  if not game.records then return nil end
  local now = sys.time()
  if now - rec_at < 1 then return rec_cache end
  rec_at = now
  rec_cache = nil
  local track = game.track()
  local name = track and track.name or ""
  if name == "" then return nil end
  local list = game.records(name) or {}
  local up = lang.upper(name)
  local info = car.info() or {}
  local cls = lang.upper(info.classes or "")
  for _, t in ipairs(list) do
    if lang.upper(t.track or "") == up or #list == 1 then
      local any = nil
      for _, r in ipairs(t.records or {}) do
        if (r.best or 0) > 0 then
          if r.class ~= "*" and cls:find(lang.upper(r.class or ""), 1, true) then rec_cache = r.best end
          if not any or r.best < any then any = r.best end
        end
      end
      rec_cache = rec_cache or any
    end
  end
  return rec_cache
end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

-- A page's name as words ("VEHICLE_PAGE_SKINS" -> "Vehicle page skins").
local function pretty(name)
  local s = trim((name or ""):gsub("[_%-]+", " ")):lower()
  return (s:gsub("^%l", string.upper))
end

function chrome.set_title(page_name, title)
  if page_name and title and trim(title) ~= "" then titles[page_name] = trim(title) end
end

-- The navbar of the page (its layer's), else nil.
function chrome.navbar(page)
  for _, c in ipairs(page.controls) do
    if c.type == "navbar" then return c end
  end
end

-- The tab of the navbar whose page this is.
local function tab_of(nav, name)
  if not nav or not nav.tabs then return nil end
  for _, t in ipairs(nav.tabs) do
    if t.page == name then return t end
  end
end

local known_nav = nil    -- the last navbar seen (its tabs name the main menus' pages)
local dialogs = nil      -- the pages that are dialogs (ui.pages)

function chrome.is_dialog(name)
  if not dialogs then
    dialogs = {}
    for _, p in ipairs(ui.pages()) do
      if p.modal then dialogs[p.name] = true end
    end
  end
  return dialogs[name] == true
end

function chrome.title_of(page)
  local t = titles[page.name]
  if t then return t end
  local key = "page." .. page.name
  local own = lang.t(key, "")
  if own ~= "" and own ~= key then return own end
  local nav = chrome.navbar(page)
  if nav then known_nav = nav end
  local tab = tab_of(nav or known_nav, page.name)
  if tab and tab.label and trim(tab.label) ~= "" then return trim(tab.label) end
  return pretty(page.name)
end

-- ---- the header ----

local function header_item(x, y, h, label, value, vcol, maxw)
  local fs = st.fs(14)
  local lw = gfx.text(F.mono, fs, x, y + (h - st.line_h(F.mono, fs)) / 2, lang.upper(label) .. " ", C.muted)
  local v = gfx.fit(F.mono, fs, value or "", math.max(st.px(40), (maxw or 1e6) - lw))
  local vw = gfx.text(F.mono, fs, x + lw, y + (h - st.line_h(F.mono, fs)) / 2, v, vcol or C.text)
  return lw + vw
end

-- The layer's widgets of the page (the game's frame around its pages: EXIT, the session's MONITOR and LEAVE TRACK
-- buttons, the track's name...): what the header and the footer show.
function chrome.layer(page)
  local L = { buttons = {}, ghosts = {}, texts = {} }
  for _, c in ipairs(page.controls) do
    if c.layer and c.type ~= "navbar" and not (c.type == "button" and c.branch) then
      if c.type == "button" or c.type == "toggle" then
        if trim(W.label_of(c)) ~= "" or (c.targets and #c.targets > 0) then L.buttons[#L.buttons + 1] = c else L.ghosts[#L.ghosts + 1] = c end
      elseif c.type == "text" then
        L.texts[c.kind] = trim(W.label_of(c))
      elseif W.interactive(c) then
        L.buttons[#L.buttons + 1] = c
      end
    end
  end
  table.sort(L.buttons, function(a, b) return a.x < b.x end)
  return L
end

-- The header: returns its height. x, w: the safe zone's; title: a title on its right (the pages that have none).
function chrome.header(page, x, w, title)
  local h = st.px(44)
  local y = st.px(16)
  local tx = x + st.px(32)
  local right = x + w - st.px(32)
  local brand = st.fs(22)
  local bw = gfx.text(F.head, brand, tx, y + (h - st.line_h(F.head, brand)) / 2, "OPEN rFACTOR", C.text)
  local cx = tx + bw + st.px(24)
  -- the layer's buttons on the right (EXIT, LEAVE TRACK, MONITOR), each the game's own
  local L = chrome.layer(page)
  local bh = st.px(34)
  for i = #L.buttons, 1, -1 do
    local c = L.buttons[i]
    local label = lang.upper(trim(W.label_of(c)))
    if label == "" and c.targets and c.targets[1] then label = "‹ " .. lang.upper(chrome.title_of({ name = c.targets[1], controls = {} })) end
    local lw = math.min(w * 0.25, gfx.measure(F.head_s, st.fs(14), label) + st.px(28))
    right = right - lw
    W.button(c, right, y + (h - bh) / 2, lw, bh, { label = label, size = 14, primary = c.kind == "APP_BUTTON_TOREALTIME" })
    right = right - st.px(10)
  end
  if sys.date then
    local d = sys.date()
    if d and d.hour then
      local clock = string.format("%02d:%02d", d.hour, d.min or 0)
      local cs = st.fs(14)
      local cw = gfx.measure(F.mono_m, cs, clock)
      gfx.text(F.mono_m, cs, right - cw, y + (h - st.line_h(F.mono_m, cs)) / 2, clock, C.text)
      right = right - cw - st.px(20)
    end
  end
  if title and title ~= "" then
    local tt = lang.upper(title)
    local ts = st.fs(16)
    local tw = math.min(gfx.measure(F.head_s, ts, tt), w * 0.3)
    gfx.text(F.head_s, ts, right - tw, y + (h - st.line_h(F.head_s, ts)) / 2, gfx.fit(F.head_s, ts, tt, tw), C.accent)
    right = right - tw - st.px(16)
  end
  local room = right - st.px(16)
  local series = game.series()
  local prof = game.profile()
  local items = {}
  if L.texts.APP_TEXTVALUE_CURRENTTRACK and L.texts.APP_TEXTVALUE_CURRENTTRACK ~= "" then
    items[#items + 1] = { lang.t("hdr.track", "Track"), L.texts.APP_TEXTVALUE_CURRENTTRACK, C.accent }
  end
  if series and series.name and series.name ~= "" then items[#items + 1] = { lang.t("hdr.series", "Series"), series.name, C.accent } end
  if prof and prof.name and prof.name ~= "" then
    items[#items + 1] = { lang.t("hdr.profile", "Profile"), prof.name, C.text }
    items[#items + 1] = { lang.t("hdr.credits", "Credits"), prof.money_text or "", C.text }
  end
  for _, it in ipairs(items) do
    if room - cx < st.px(140) then break end
    local used = header_item(cx, y, h, it[1], it[2], it[3], room - cx)
    cx = cx + used + st.px(24)
  end
  return y + h
end

-- ---- the index: the navigation bar's branches and tabs ----

-- The game's mode that a tab's code starts (the main menu's Control branch).
local MODE_OF_CODE = {
  ["Check, then goto practice"] = "testday",
  ["Check, then goto grandprix"] = "weekend",
  ["Check, then goto championship"] = "championship",
  ["Check, then goto replay"] = "replay",
}

-- The branches' buttons of the page (their own widgets, pressed as the game's).
local function branch_buttons(page)
  local b = {}
  for _, c in ipairs(page.controls) do
    if c.type == "button" and c.branch then b[c.branch] = c end
  end
  return b
end

-- The index under the header: one group a branch ("CUSTOMIZE" its own button), its tabs as the board's links; the
-- current page's tab in the accent. Returns its height (0 without a navbar). Wraps to more lines when narrow.
function chrome.index(page, x, y, w)
  local nav = chrome.navbar(page)
  if not nav or not nav.tabs or #nav.tabs == 0 then return 0 end
  local branches = branch_buttons(page)
  local fs = st.fs(13)
  local lh = st.line_h(F.mono_m, fs)
  local h = math.floor(lh + st.px(14))
  local gap = st.px(18)
  local cx, cy = x + st.px(32), y
  local right = x + w - st.px(32)
  local lines = 1
  gfx.rect(x + st.px(32), y, w - st.px(64), 1, C.line)
  local mode = game.mode()
  local groups = {}
  for _, t in ipairs(nav.tabs) do
    groups[t.branch] = groups[t.branch] or {}
    table.insert(groups[t.branch], t)
  end
  local order = {}
  for b in pairs(groups) do order[#order + 1] = b end
  table.sort(order)
  local function place(wd)
    if cx + wd > right and cx > x + st.px(32) then
      cx = x + st.px(32)
      cy = cy + h
      lines = lines + 1
    end
    local px0 = cx
    cx = cx + wd
    return px0, cy
  end
  for _, b in ipairs(order) do
    -- the branch's name: the theme's in the player's language (the game's dictionaries lack Customize and Control),
    -- else its button's caption
    local bb = branches[b]
    local bname = ""
    if bb then
      bname = lang.upper(lang.t("branch." .. b, trim(W.label_of(bb))))
      if bname == "" then bname = lang.upper(({ "Customize", "Control", "Connect" })[b] or "") end
    end
    if bb and bname ~= "" then
      local bwid = gfx.measure(F.mono_s, fs, bname) + st.px(12)
      local bx, by = place(bwid)
      local open = nav.open == b
      gfx.text(F.mono_s, fs, bx, by + (h - lh) / 2, bname, open and C.text or C.muted)
      W.declare(bb, bx - st.px(4), by + st.px(2), bwid + st.px(4), h - st.px(4), function() ui.press(bb.id) end, "button")
      cx = cx + st.px(4)
    end
    for _, t in ipairs(groups[b]) do
      local label = lang.upper(t.label or "")
      local tw = gfx.measure(F.mono_m, fs, label) + st.px(16)
      local tx, ty = place(tw)
      local cur = (t.page ~= "" and t.page == page.name) or (t.code ~= "" and MODE_OF_CODE[t.code] == mode and page.name == "SELECTCIRCUITPAGE")
      local key = "tab." .. b .. "." .. t.index
      local hot = W.is_hot(key)
      if cur then
        gfx.rect(tx, ty + st.px(3), tw, h - st.px(6), C.accent)
      elseif hot then
        gfx.rect(tx, ty + st.px(3), tw, h - st.px(6), C.hover)
      end
      gfx.text(F.mono_m, fs, tx + st.px(8), ty + (h - lh) / 2, label, cur and C.ink or C.text)
      W.hit(key, tx, ty + st.px(3), tw, h - st.px(6), function()
        chrome.set_title(t.page, t.label)
        ui.tab(t.branch, t.index)
      end, "button")
    end
    cx = cx + gap
  end
  return lines * h + st.px(6)
end

-- ---- the footer ----

-- The footer: the laps seen this run, the message line, the keys (pressable: they do what the keys do). Its height.
function chrome.footer(page, x, w)
  local h = st.px(36)
  local y = scr.h - h - st.px(12)
  gfx.rect(x + st.px(32), y, w - st.px(64), 1, C.line)
  local fs = st.fs(13)
  local ty = y + (h - st.line_h(F.mono, fs)) / 2
  local tx = x + st.px(32)
  local right = x + w - st.px(32)
  -- the keys, on the right
  local keys = {
    { "foot.enter", lang.t("key.enter", "Enter · OK"), function() ui.enter() end },
    { "foot.esc", lang.t("key.escape", "Esc · Back"), function()
      if page.escape and page.escape ~= "" then ui.enter(true) else ui.back() end
    end },
  }
  local kx = right
  for i = #keys, 1, -1 do
    local k = keys[i]
    local label = lang.upper(k[2])
    local kw = gfx.measure(F.mono, fs, label) + st.px(16)
    kx = kx - kw
    if W.is_hot(k[1]) then gfx.rect(kx, y + st.px(4), kw, h - st.px(8), C.hover) end
    gfx.text(F.mono, fs, kx + st.px(8), ty, label, C.muted)
    W.hit(k[1], kx, y + st.px(4), kw, h - st.px(8), k[3], "button")
    kx = kx - st.px(12)
  end
  local room = kx - st.px(24) - tx
  -- the layer's invisible buttons (the game's message bar): over the message
  local L = chrome.layer(page)
  for _, g in ipairs(L.ghosts) do
    W.declare(g, tx, y + st.px(4), math.max(st.px(40), room), h - st.px(8), function() ui.press(g.id) end, "button")
  end
  local msg = ui.message()
  if msg and msg ~= "" then
    gfx.text(F.mono_m, fs, tx, ty, gfx.fit(F.mono_m, fs, msg, room), C.accent)
  else
    local L = seen_laps
    if L.last and room > st.px(200) then
      local used = header_item(tx, y, h, lang.t("foot.last", "Last lap"), (L.last.where or "") .. " " .. st.lap(L.last.t), C.text, room)
      tx = tx + used + st.px(28)
      room = kx - st.px(24) - tx
    end
    -- the profile's record on the chosen circuit (game.records), else the best lap of the run
    local rec = chrome.record()
    if rec and room > st.px(160) then
      header_item(tx, y, h, lang.t("foot.record", "Personal record"), st.lap(rec), C.cyan, room)
    elseif L.best and room > st.px(160) then
      header_item(tx, y, h, lang.t("foot.best", "Best this run"), st.lap(L.best.t), C.cyan, room)
    end
  end
  return h + st.px(12)
end

return chrome
