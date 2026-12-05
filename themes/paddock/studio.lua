-- Paddock's studio layout: a page of the game laid out again as the studio's cards, from its model (ui.page()).
-- Each widget keeps its function; what changes is where it goes:
--   * the page's title (its large text at the top) and the track or the car it is about, as the card's heading;
--   * its tabs (a row of buttons that open the page's sister pages, the current one a text among them) as a segmented
--     control;
--   * its settings (spinners, sliders, check boxes, text boxes) as rows "label ... control", grouped in cards by the
--     page's own headings, in the page's own columns;
--   * its lists as cards (their heading the text above them, their columns' headings when the page writes several);
--   * its pictures of the game's files (a track's picture, a flag) and its 3D views as media cards;
--   * its other buttons as the action bar at the bottom, the one that goes on (Load circuit, Accept...) in the accent;
--   * the showroom's car, when the page has one, as the hero card (car.view).
-- The rows, cards and columns are measured on the screen (any size, any class), never under 11 px for a text.
local studio = {}

local st, C, F, W, B
local scr

function studio.init(style, widgets, broadcast)
  st, W, B = style, widgets, broadcast
  C, F = style.color, style.font
end

function studio.resize(screen)
  scr = screen
end

local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

-- The buttons that go on: drawn in the accent.
local PRIMARY = {
  APP_BUTTON_CIRCUITSELECT = true, APP_BUTTON_TOREALTIME = true, APP_BUTTON_POSTRACENAVIGATION = true,
  APP_BUTTON_MULTIPLAYER_JOIN = true, APP_BUTTON_CH_SELECTSEASONRESUME = true, APP_BUTTON_CH_SELECTVEHICLE = true,
  APP_BUTTON_CH_NEWSEASON = true, APP_BUTTON_MULTIPLAYER_SETTINGSOKBUTTON = true, APP_BUTTON_GARAGE_SAVESETUPCONFIRMATION = true,
  APP_BUTTON_DELETEREPLAY = true, APP_BUTTON_DELETEPROFILE = true, APP_BUTTON_ADDPROFILE = true, APP_BUTTON_CAREER_BUYVEHICLE = true,
  APP_BUTTON_GARAGE_LOADSETUP = true, APP_BUTTON_LOADCONTROLLER = true, APP_BUTTON_MULTIPLAYERENACTQUALPOSITIONS = true,
  APP_BUTTON_RF_PLAY = true, APP_BUTTON_CAREER_BUYUPGRADE = true, APP_BUTTON_GARAGE_SAVESETUP = true,
}
studio.PRIMARY = PRIMARY

local SETTING = { spinner = true, slider = true, check = true, textbox = true, timeline = true }

-- The presets of the options' pages (the game shows them under every options page).
local function is_preset(c)
  return c.kind == "APP_SPINBOX_GAMEOPT_BASICAUDIO" or c.kind == "APP_SPINBOX_GAMEOPT_BASICDISPLAY" or c.kind == "APP_SPINBOX_GAMEOPT_BASICCONTROLS"
    or c.kind == "APP_SPINBOX_GAMEOPT_BASICRULES" or c.kind == "APP_SPINBOX_GAMEOPT_DIFFICULTY"
end

local function overlap_y(a, b)
  local o = math.min(a.y + a.h, b.y + b.h) - math.max(a.y, b.y)
  return o >= 0.5 * math.min(a.h, b.h)
end

local function overlap_x(a, b)
  return math.min(a.x + a.w, b.x + b.w) - math.max(a.x, b.x) > 0
end

-- The label of a button with no caption that opens a page: its tooltip, else the navbar's tab of that page, else the
-- title it was opened with.
local function link_label(c, page)
  if c.tooltip and trim(c.tooltip) ~= "" then return trim(c.tooltip) end
  local t = c.targets and c.targets[1]
  if t then
    for _, n in ipairs(page.controls) do
      if n.type == "navbar" then
        for _, tab in ipairs(n.tabs) do
          if tab.page == t then return trim(tab.label) end
        end
      end
    end
    return W.title(t) or ""
  end
  return ""
end
studio.link_label = link_label

-- The words of a button the game draws as a picture only (no caption): its tooltip, else the theme's for its kind.
function studio.tool_label(c)
  if trim(W.label(c)) ~= "" then return trim(W.label(c)) end
  if c.tooltip and trim(c.tooltip) ~= "" then return trim(c.tooltip) end
  return lang.t("kind." .. c.kind, "")
end

-- ---- the page's model sorted into the layout's parts ----

function studio.classify(page, consumed, opts)
  opts = opts or {}
  local m = { tabs = {}, lists = {}, media = {}, views = {}, actions = {}, blockers = {}, viewpress = {}, presets = {}, preset_links = {},
              elems = {}, title = nil, subtitle = nil, hero = nil, infos = {} }
  local ctrls = {}
  for _, c in ipairs(page.controls) do
    if not consumed[c.id] and c.type ~= "navbar" and c.type ~= "video" then ctrls[#ctrls + 1] = c end
  end
  local used = {}
  -- the hero, the views, the pictures, the lists
  for _, c in ipairs(ctrls) do
    if c.type == "showroom" then
      if opts.hero ~= false and not m.hero then m.hero = c else m.views[#m.views + 1] = c end
      used[c.id] = true
    elseif c.type == "view" then
      m.views[#m.views + 1] = c
      used[c.id] = true
    elseif c.type == "picture" and c.kind:sub(1, 16) == "APP_PICTURE_TEST" then
      -- the controller's test bars (the game's own pictures of the inputs)
      m.meters = m.meters or {}
      m.meters[#m.meters + 1] = c
      used[c.id] = true
    elseif c.type == "picture" then
      local file = false
      for _, im in ipairs(c.images or {}) do if im.file then file = true end end
      if file and c.w > 8 and c.h > 8 then m.media[#m.media + 1] = c end
      used[c.id] = true
    elseif c.type == "list" then
      m.lists[#m.lists + 1] = { c = c, heads = {} }
      used[c.id] = true
    end
  end
  -- a page that chooses the car (its lists of the vehicles) shows the 3D car even without the showroom
  for _, l in ipairs(m.lists) do
    local k = l.c.kind
    if k:find("VEHICLETREELIST") or k:find("VEHICLEFILELIST") or k == "APP_SELBOX_VEHICLELIST" then m.car_list = true end
  end
  if m.car_list and not m.hero and opts.hero ~= false then m.hero = { virtual = true } end
  -- the presets and their links (options' pages)
  for _, c in ipairs(ctrls) do
    if not used[c.id] and is_preset(c) then
      m.presets[#m.presets + 1] = c
      used[c.id] = true
    end
  end
  if #m.presets > 0 then
    for _, c in ipairs(ctrls) do
      if not used[c.id] and c.type == "button" and trim(W.label(c)) == "" and c.targets[1] then
        for _, p in ipairs(m.presets) do
          if overlap_y(c, p) and c.x < p.x + 80 then
            m.preset_links[p.id] = c
            used[c.id] = true
          end
        end
      end
    end
    -- the presets' heading ("BASIC OPTIONS")
    for _, c in ipairs(ctrls) do
      if not used[c.id] and c.type == "text" and c.y > 300 and c.y < 370 and c.x > 500 and c.h >= 24 then
        m.presets_title = trim(W.label(c))
        used[c.id] = true
      end
    end
  end
  -- the title: the large text at the top
  local best
  for _, c in ipairs(ctrls) do
    if not used[c.id] and c.type == "text" and c.y < 80 and c.h >= 24 and trim(W.label(c)) ~= "" then
      if not best or c.h > best.h or (c.h == best.h and c.y < best.y) then best = c end
    end
  end
  if best then
    m.title = trim(W.label(best))
    used[best.id] = true
    -- a second large text under it (a subtitle: the weather's session)
    for _, c in ipairs(ctrls) do
      if not used[c.id] and c.type == "text" and c.y < 80 and c.h >= 24 and math.abs(c.x - best.x) < 30 and trim(W.label(c)) ~= "" then
        m.subtitle = trim(W.label(c))
        used[c.id] = true
      end
    end
  end
  for _, c in ipairs(ctrls) do
    if not used[c.id] and c.kind == "APP_TEXTVALUE_CURRENTTRACK" then
      m.track = trim(W.label(c))
      used[c.id] = true
    end
  end
  -- the tabs: rows of two or more buttons that open pages (and the current one, a text among them)
  local cands = {}
  for _, c in ipairs(ctrls) do
    if not opts.no_tabs and not used[c.id] and c.type == "button" and trim(W.label(c)) ~= "" and c.targets[1] and c.h <= 30 and c.w <= 140
      and c.y < 400 and (c.kind == "GENERIC_BUTTON_NORMAL" or c.kind == "APP_BUTTON_ONLYSETUPPHASE" or c.kind == "APP_BUTTON_TRACKPAGEBACK") then
      cands[#cands + 1] = c
    end
  end
  table.sort(cands, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  local rows = {}
  for _, c in ipairs(cands) do
    local row
    for _, r in ipairs(rows) do
      if math.abs(r.y - c.y) <= 6 then row = r break end
    end
    if not row then row = { y = c.y, items = {} }; rows[#rows + 1] = row end
    row.items[#row.items + 1] = c
  end
  for _, r in ipairs(rows) do
    local single = false
    if #r.items == 1 then
      -- one button and the current page's text beside it (Sensitivity | Dead zone)
      local b = r.items[1]
      for _, c in ipairs(ctrls) do
        if not used[c.id] and c.type == "text" and math.abs(c.y - b.y) <= 6 and c.h <= 26 and c.w < 200 and math.abs(c.x - b.x) < 230
          and trim(W.label(c)) ~= "" then single = true end
      end
    end
    if #r.items >= 2 or single then
      local group = { y = r.y, items = {} }
      for _, c in ipairs(r.items) do
        group.items[#group.items + 1] = { c = c, x = c.x, label = trim(W.label(c)) }
        used[c.id] = true
      end
      for _, c in ipairs(ctrls) do
        if not used[c.id] and c.type == "text" and math.abs(c.y - r.y) <= 6 and c.h <= 26 and c.w < 200 and trim(W.label(c)) ~= "" then
          -- the current tab: a text in the row of the tabs
          local near = false
          for _, it in ipairs(group.items) do
            if math.abs(it.x - c.x) < 230 then near = true end
          end
          if near then
            group.items[#group.items + 1] = { x = c.x, label = trim(W.label(c)), current = true }
            used[c.id] = true
          end
        end
      end
      table.sort(group.items, function(a, b) return a.x < b.x end)
      m.tabs[#m.tabs + 1] = group
    end
  end
  -- the lists' headings: the texts just above them
  for _, l in ipairs(m.lists) do
    local lc = l.c
    for _, c in ipairs(ctrls) do
      if not used[c.id] and c.type == "text" and trim(W.label(c)) ~= "" and c.y + c.h <= lc.y + 4 and c.y + c.h >= lc.y - 26
        and c.x >= lc.x - 12 and c.x < lc.x + lc.w then
        l.heads[#l.heads + 1] = c
        used[c.id] = true
      end
    end
    table.sort(l.heads, function(a, b) return a.x < b.x end)
    if #l.heads == 1 then
      l.title = trim(W.label(l.heads[1]))
    elseif #l.heads >= 2 then
      l.columns = {}
      for _, h in ipairs(l.heads) do
        l.columns[#l.columns + 1] = { label = trim(W.label(h)), at = math.max(0, (h.x - lc.x) / math.max(1, lc.w)) }
      end
    end
  end
  -- a row of buttons just above a list: its columns' headings that sort it, its tools (refresh, add)
  for _, l in ipairs(m.lists) do
    local lc = l.c
    local row = {}
    for _, c in ipairs(ctrls) do
      if not used[c.id] and c.type == "button" and c.y + c.h <= lc.y + 2 and c.y + c.h >= lc.y - 12 and c.x >= lc.x - 4 and c.x < lc.x + lc.w then
        row[#row + 1] = c
      end
    end
    if #row >= 2 then
      table.sort(row, function(a, b) return a.x < b.x end)
      l.hbuttons = row
      for _, c in ipairs(row) do used[c.id] = true end
    end
  end
  -- the buttons with no caption: a link (it opens a page), a press on a view, or the page's background
  for _, c in ipairs(ctrls) do
    if not used[c.id] and c.type == "button" and trim(W.label(c)) == "" then
      local over_view
      for _, v in ipairs(m.views) do
        if overlap_x(c, v) and overlap_y(c, v) then over_view = v end
      end
      if over_view then
        m.viewpress[#m.viewpress + 1] = { c = c, view = over_view }
        used[c.id] = true
      elseif not c.targets[1] and not (c.codes and c.codes[1]) and c.kind:sub(1, 8) == "GENERIC_" then
        m.blockers[#m.blockers + 1] = c
        used[c.id] = true
      end
    end
  end
  -- what is left: the rows' elements (settings, buttons, links, texts)
  for _, c in ipairs(ctrls) do
    if not used[c.id] then
      local kind
      if SETTING[c.type] then
        kind = "ctrl"
      elseif c.type == "toggle" then
        kind = "button"
      elseif c.type == "button" then
        kind = trim(W.label(c)) == "" and "link" or "button"
        if kind == "link" and not c.targets[1] and studio.tool_label(c) ~= "" then kind = "button" end
      elseif c.type == "text" then
        if trim(W.label(c)) ~= "" then kind = "text" end
      end
      if kind == "link" then c.link_label = link_label(c, page) end
      if kind then m.elems[#m.elems + 1] = { c = c, kind = kind } end
    end
  end
  -- rows: the elements whose heights overlap, across the page (a check box, its label, its link and its spinner make
  -- one row; the page's two columns side by side make rows of two cells)
  local list = {}
  for _, e in ipairs(m.elems) do list[#list + 1] = e end
  m.sections = {}
  table.sort(list, function(a, b) return a.c.y + a.c.h / 2 < b.c.y + b.c.h / 2 end)
  local rws = {}
  for _, e in ipairs(list) do
    local row = rws[#rws]
    local joined = false
    if row then
      for _, o in ipairs(row.items) do
        if overlap_y(o.c, e.c) then joined = true break end
      end
    end
    if joined then
      row.items[#row.items + 1] = e
      row.y0 = math.min(row.y0, e.c.y)
    else
      rws[#rws + 1] = { items = { e }, y0 = e.c.y }
    end
  end
  -- each row: buttons only (actions), a heading (a text alone), column headings (texts only), or settings
  local sec = nil
  local function extend(s2, r)
    for _, e in ipairs(r.items) do
      s2.x0 = math.min(s2.x0 or 1e9, e.c.x)
      s2.x1 = math.max(s2.x1 or -1e9, e.c.x + e.c.w)
    end
  end
  local function new_sec(head, y0)
    sec = { head = head, rows = {}, y = y0 }
    m.sections[#m.sections + 1] = sec
    return sec
  end
  for _, r in ipairs(rws) do
    table.sort(r.items, function(a, b) return a.c.x + a.c.w / 2 < b.c.x + b.c.w / 2 end)
    local nctrl, ntext, nbtn, nlink = 0, 0, 0, 0
    for _, e in ipairs(r.items) do
      if e.kind == "ctrl" then nctrl = nctrl + 1 elseif e.kind == "text" then ntext = ntext + 1
      elseif e.kind == "button" then nbtn = nbtn + 1 else nlink = nlink + 1 end
    end
    if nctrl == 0 and ntext == 0 and nbtn + nlink > 0 and not opts.inline_buttons then
      for _, e in ipairs(r.items) do m.actions[#m.actions + 1] = e.c end
    elseif nctrl == 0 and nbtn == 0 and nlink == 0 then
      local t = r.items[1].c
      local label = trim(W.label(t))
      local upper = label == lang.upper(label)
      if ntext == 1 and upper and not t.kind:find("TEXTVALUE") then
        new_sec(label, r.y0)
      elseif ntext >= 2 and upper then
        if not sec then new_sec(nil, r.y0) end
        local heads = {}
        for _, e in ipairs(r.items) do heads[#heads + 1] = trim(W.label(e.c)) end
        sec.rows[#sec.rows + 1] = { heads = heads }
        extend(sec, r)
      else
        if not sec then new_sec(nil, r.y0) end
        for _, e in ipairs(r.items) do sec.rows[#sec.rows + 1] = { info = e.c } end
        extend(sec, r)
      end
    else
      if not sec then new_sec(nil, r.y0) end
      sec.rows[#sec.rows + 1] = studio.cells(r.items)
      extend(sec, r)
    end
  end
  -- each section's place: the page's left or right half, or both (a wide card)
  local split = opts.split or 480
  local kept = {}
  for _, s2 in ipairs(m.sections) do
    if #s2.rows > 0 then
      s2.x0, s2.x1 = s2.x0 or 0, s2.x1 or 0
      s2.col = s2.x0 < split and 1 or 2
      s2.wide = (s2.x1 - s2.x0) > 430 and not opts.one_column
      kept[#kept + 1] = s2
    elseif s2.head then
      -- a heading with nothing under it: an info line
      kept[#kept + 1] = s2
      s2.rows = {}
      s2.col = 1
    end
  end
  m.sections = kept
  return m
end

-- A row's cells: a label and its controls (a check box's text after it, a caption before its control).
function studio.cells(items)
  local cells, links = {}, {}
  local cur = nil
  for _, e in ipairs(items) do
    local c = e.c
    if e.kind == "link" then
      links[#links + 1] = c
    elseif e.kind == "text" then
      if cur and not cur.label and #cur.ctrls > 0 and cur.ctrls[#cur.ctrls].type == "check" then
        cur.label = trim(W.label(c))
      elseif cur and #cur.ctrls == 0 and cur.label then
        cur.label = cur.label .. " " .. trim(W.label(c))
      else
        cur = { label = trim(W.label(c)), ctrls = {} }
        cells[#cells + 1] = cur
      end
    else
      local cap = trim(c.caption or "")
      if c.type == "button" or c.type == "toggle" then cap = "" end
      if cap == "" and c.type == "check" then cap = lang.t("kind." .. c.kind, "") end
      if cur and #cur.ctrls == 0 and cur.label then
        cur.ctrls[#cur.ctrls + 1] = c
      elseif cap ~= "" and cur and cur.ctrls[1] and trim(cur.ctrls[1].caption or "") == cap and cur.ctrls[1].type == c.type then
        cur.ctrls[#cur.ctrls + 1] = c -- the same setting on the other side (left and right)
      elseif cap ~= "" or not cur then
        cur = { label = cap ~= "" and cap or nil, ctrls = { c } }
        cells[#cells + 1] = cur
      else
        cur.ctrls[#cur.ctrls + 1] = c
      end
    end
  end
  return { cells = cells, links = links }
end

-- ---- drawing ----

-- A card: white, rounded, its heading (in capitals, small) at the top; returns the inside's top.
function studio.card(x, y, w, h, head, opts)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  local top = y + sz(14)
  if head and head ~= "" then
    local hs = px(12)
    st.text_in(F.bold, hs, x + sz(18), y + sz(8), w - sz(36), st.lh(F.bold, hs) + sz(8), lang.upper(head), opts and opts.head_color or C.muted)
    top = y + sz(14) + st.lh(F.bold, hs) + sz(8)
  end
  return top
end

local function head_h()
  return st.lh(F.bold, px(12)) + sz(30)
end

-- A row of cells in x..x+w at y, h high.
local function draw_cells(row, x, y, w, h, size)
  local cells = row.cells
  local links = row.links
  local lw = #links > 0 and (#links * (h + sz(6))) or 0
  local n = math.max(1, #cells)
  local gap = sz(20)
  local cw = (w - lw - gap * (n - 1)) / n
  local cx = x
  for _, cell in ipairs(cells) do
    local ctrls = cell.ctrls
    local has_label = cell.label and cell.label ~= ""
    local area = cw
    local only_check = #ctrls == 1 and ctrls[1].type == "check"
    if only_check then
      -- a check box: its switch first, its label after it
      local c = ctrls[1]
      W.check(c, cx, y + sz(2), cw, h - sz(4), { left = true, label = has_label and cell.label or trim(c.caption or ""), size = size })
    else
      local label_w = 0
      if has_label then
        local want = gfx.measure(F.medium, size, cell.label) + sz(14)
        label_w = math.min(want, area * (#ctrls > 1 and 0.36 or 0.46))
        if #ctrls == 0 then label_w = area end
        st.text_in(F.medium, size, cx, y, label_w - sz(10), h, cell.label, C.ink)
      end
      local ax = cx + label_w
      local aw = area - label_w
      local k = math.max(1, #ctrls)
      local each = (aw - sz(8) * (k - 1)) / k
      for i, c in ipairs(ctrls) do
        local bx = ax + (i - 1) * (each + sz(8))
        local bw, bh, by = each, h - sz(6), y + sz(3)
        if c.type == "spinner" then
          bw = math.min(each, math.max(sz(200), each))
          W.spinner(c, bx + each - bw, by, bw, bh, { size = size })
        elseif c.type == "slider" then
          W.slider(c, bx, by, bw, bh, { size = size })
        elseif c.type == "check" then
          W.check(c, bx, by, bw, bh, {})
        elseif c.type == "textbox" then
          W.textbox(c, bx, by, bw, bh, { size = size })
        elseif c.type == "button" or c.type == "toggle" then
          local label = studio.tool_label(c)
          local want = gfx.measure(F.semi, size, label) + sz(28)
          bw = math.min(each, math.max(want, sz(90)))
          W.button(c, bx + each - bw, by, bw, bh, { size = size, label = label })
        elseif c.type == "timeline" then
          W.timeline(c, bx, by, bw, bh)
        end
      end
    end
    cx = cx + cw + gap
  end
  -- the links: small buttons with a chevron at the row's end (labelled when the row has room: a text and its links)
  local roomy = #cells <= 1 and (not cells[1] or #cells[1].ctrls == 0)
  if roomy and #links > 0 then
    local bx = x + w
    for i = #links, 1, -1 do
      local c = links[i]
      local label = c.link_label or ""
      if label ~= "" then
        local bw = math.min(w * 0.45, gfx.measure(F.semi, size, label) + sz(44))
        bx = bx - bw
        W.button(c, bx, y + sz(3), bw, h - sz(6), { label = label, size = size, ghost = true, align = "left" })
        st.chevron(bx + bw - sz(14), y + h / 2, sz(9), "right", C.accent)
        bx = bx - sz(6)
        links[i] = nil
      end
    end
  end
  local lx = x + w - lw + sz(6)
  for _, c in pairs(links) do
    local bs = h - sz(6)
    W.button(c, lx, y + sz(3), bs, bs, { label = "", ghost = true })
    st.chevron(lx + bs / 2, y + sz(3) + bs / 2, bs * 0.32, "right", C.accent)
    lx = lx + bs + sz(6)
  end
end

-- The rows of a section in a card's inside.
local function draw_rows(sec, x, y, w, rh, size)
  local ry = y
  for i, row in ipairs(sec.rows) do
    if row.heads then
      local hs = px(11)
      local hh = math.floor(rh * 0.75)
      local n = #row.heads
      local aw = w * 0.6
      for k, t in ipairs(row.heads) do
        st.text_in(F.bold, hs, x + w - aw + (k - 1) * aw / n, ry, aw / n, hh, lang.upper(t), C.faint, "center")
      end
      ry = ry + hh
    elseif row.info then
      local c = row.info
      W.text(c, x, ry, w, rh, { size = size, color = C.muted, align = "left" })
      ry = ry + rh
    else
      draw_cells(row, x, ry, w, rh, size)
      if i < #sec.rows then gfx.rect(x, ry + rh - 1, w, 1, C.row) end
      ry = ry + rh
    end
  end
  return ry - y
end

local function rows_h(sec, rh)
  local h = 0
  for _, row in ipairs(sec.rows) do
    if row.heads then h = h + math.floor(rh * 0.75) else h = h + rh end
  end
  return h
end

-- The tabs: a segmented group (the current one white over the group's grey).
function studio.tabs(group, x, y, maxw, h, size)
  local items = group.items
  local total = sz(4)
  for _, it in ipairs(items) do
    it.w = gfx.measure(F.semi, size, it.label) + sz(30)
    total = total + it.w + sz(4)
  end
  if total > maxw then
    -- too long: every tab gets its share, the texts cut
    local each = (maxw - sz(4) * (#items + 1)) / #items
    for _, it in ipairs(items) do it.w = each end
    total = maxw
  end
  st.round(x, y, total, h, sz(12), C.soft)
  local tx = x + sz(4)
  for _, it in ipairs(items) do
    if it.c then
      W.button(it.c, tx, y + sz(4), it.w, h - sz(8), { pill = true, selected = false, label = it.label, size = size })
    else
      st.card(tx, y + sz(4), it.w, h - sz(8), sz(9), C.surface, C.line)
      st.text_in(F.semi, size, tx + sz(6), y + sz(4), it.w - sz(12), h - sz(8), it.label, C.ink, "center")
    end
    tx = tx + it.w + sz(4)
  end
  return total
end

function studio.tabs_width(group, size)
  local total = sz(4)
  for _, it in ipairs(group.items) do total = total + gfx.measure(F.semi, size, it.label) + sz(34) end
  return total
end

-- The media: a game picture fitted (its proportions kept) in a rectangle.
function studio.picture(c, x, y, w, h)
  local cw, ch = math.max(1, c.w), math.max(1, c.h)
  local k = math.min(w / cw, h / ch)
  local dw, dh = cw * k, ch * k
  W.images(c, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh)
end

-- The action bar's buttons, right-aligned (the primary last, in the accent); returns its height. is_primary(c): which
-- button goes on (else the kinds of PRIMARY).
function studio.actions(actions, x, y, w, h, size, is_primary)
  if #actions == 0 then return 0 end
  is_primary = is_primary or function(c) return PRIMARY[c.kind] end
  table.sort(actions, function(a, b)
    local pa, pb = is_primary(a) and 1 or 0, is_primary(b) and 1 or 0
    if pa ~= pb then return pa < pb end
    return a.x < b.x
  end)
  local widths, total = {}, 0
  for i, c in ipairs(actions) do
    local label = studio.tool_label(c)
    local bw = math.max(sz(120), gfx.measure(F.bold, size, label) + sz(36))
    widths[i] = { bw, label }
    total = total + bw + sz(10)
  end
  local k = total > w and (w / total) or 1
  local bx = x + w
  for i = #actions, 1, -1 do
    local c = actions[i]
    local bw = widths[i][1] * k
    bx = bx - bw
    W.button(c, bx, y, bw, h, { primary = is_primary(c), label = widths[i][2], size = size })
    bx = bx - sz(10) * k
  end
  return h
end

-- ---- the page ----

-- Draw the page in the body rectangle {x, y, w, h}. opts: hero_draw(x, y, w, h, m) to draw the hero card's inside,
-- title (a text over the page's own), head (false: no heading strip), split (the column's boundary in the page).
function studio.draw(page, body, consumed, opts)
  opts = opts or {}
  local m = studio.classify(page, consumed, opts)
  local narrow = scr.class == "stacked"
  local pad = sz(scr.class == "stacked" and 16 or (scr.class == "compact" and 24 or 40))
  local x, y, w, h = body.x + pad, body.y + sz(20), body.w - 2 * pad, body.h - sz(20) - sz(16)
  -- the page's background buttons first (a press on nothing is theirs, quietly)
  for _, c in ipairs(m.blockers) do W.region(c, x, y, w, h, { quiet = true }) end
  local size = px(14)
  -- the heading: the title (and the track), the tabs
  local title = opts.title or m.title or W.title(page.name) or lang.t("page." .. page.name, "")
  local sub = m.subtitle or m.track
  if opts.subtitle then sub = opts.subtitle end
  local ts = px(28)
  local tab_size = px(15)
  local tab_h = sz(48)
  if opts.head ~= false then
    local tw_needed = 0
    for _, g in ipairs(m.tabs) do tw_needed = tw_needed + studio.tabs_width(g, tab_size) + sz(12) end
    local title_w = title ~= "" and math.min(gfx.measure(F.display, ts, title), w * 0.6) or 0
    local sub_w = sub and sub ~= "" and gfx.measure(F.medium, px(14), sub) or 0
    local left_w = math.max(title_w, sub_w)
    local same_line = #m.tabs > 0 and (left_w + sz(24) + tw_needed <= w) and not narrow
    local hh = 0
    if title ~= "" then
      local lh = st.lh(F.display, ts)
      gfx.text(F.display, ts, x, y, gfx.fit(F.display, ts, title, same_line and (w - tw_needed - sz(24)) or w), C.ink)
      hh = lh
      if sub and sub ~= "" then
        gfx.text(F.medium, px(14), x, y + lh, gfx.fit(F.medium, px(14), sub, w), C.muted)
        hh = hh + st.lh(F.medium, px(14))
      end
    elseif sub and sub ~= "" then
      gfx.text(F.semi, px(16), x, y, gfx.fit(F.semi, px(16), sub, w), C.muted)
      hh = st.lh(F.semi, px(16))
    end
    if #m.tabs > 0 then
      if same_line then
        local gx = x + w - tw_needed + sz(12)
        local gy = y + math.max(0, (hh - tab_h) / 2)
        for _, g in ipairs(m.tabs) do
          gx = gx + studio.tabs(g, gx, gy, w, tab_h, tab_size) + sz(12)
        end
        hh = math.max(hh, tab_h)
      else
        local gy = y + hh + (hh > 0 and sz(12) or 0)
        local gx = x
        for _, g in ipairs(m.tabs) do
          local gw = studio.tabs_width(g, tab_size)
          if gx > x and gx + gw > x + w then
            gx = x
            gy = gy + tab_h + sz(8)
          end
          gx = gx + studio.tabs(g, gx, gy, x + w - gx, tab_h, tab_size) + sz(12)
        end
        hh = gy + tab_h - y
      end
    end
    if hh > 0 then
      y = y + hh + sz(18)
      h = body.y + body.h - sz(16) - y
    end
  end
  -- the action bar at the bottom
  local abh = sz(52)
  if #m.actions > 0 then
    studio.actions(m.actions, x, y + h - abh, w, abh, px(15))
    h = h - abh - sz(16)
  end
  -- the presets: the page's whole content (BASIC PAGE), else a strip under the page's settings
  if #m.presets > 0 and #m.sections == 0 and #m.lists == 0 and #m.media == 0 and not m.meters then
    studio.presets_big(m, page, x, y, w, h)
  elseif #m.presets > 0 then
    local ph = studio.presets(m, page, x, y + h, w, size, true)
    studio.presets(m, page, x, y + h - ph, w, size)
    h = h - ph - sz(16)
  end
  -- the cards
  local cards = {}
  for _, sec in ipairs(m.sections) do
    cards[#cards + 1] = { kind = "section", sec = sec, col = sec.col, y = sec.y, wide = sec.wide }
  end
  for _, l in ipairs(m.lists) do
    cards[#cards + 1] = { kind = "list", l = l, col = (l.c.x < (opts.split or 480) or l.c.w > 400) and 1 or 2, y = l.c.y, flex = true }
  end
  for _, c in ipairs(m.media) do
    cards[#cards + 1] = { kind = "media", c = c, col = (c.x + c.w / 2 < 400) and 1 or 2, y = c.y, flex = true, media = true }
  end
  for _, v in ipairs(m.views) do
    cards[#cards + 1] = { kind = "view", c = v, col = (v.x + v.w / 2 < 400) and 1 or 2, y = v.y, flex = true, media = true }
  end
  if m.meters then
    cards[#cards + 1] = { kind = "meters", list = m.meters, col = 2, y = m.meters[1].y, flex = true, media = true }
  end
  table.sort(cards, function(a, b) return a.y < b.y end)
  if #cards == 0 and not m.hero and #m.presets == 0 then
    -- the monitor's track map pages: the track from above with the cars (game.map()) in a card
    if page.name:find("TRACK MAP") then
      st.card(x, y, w, h, sz(12), C.surface, C.line)
      if B.track_map(x + sz(24), y + sz(24), w - sz(48), h - sz(48), false) then return m end
    end
    -- a page with nothing of its own to show (a step of the game's navigation): the channel's ident, the series' logo
    studio.ident(x, y, w, h)
    return m
  end
  -- the hero (the showroom's car): a card of its own, on the left (on top when the screen is tall)
  if m.hero then
    local hx, hy, hw, hh2
    if narrow or w < h * 1.1 then
      hx, hy, hw, hh2 = x, y, w, math.floor(h * 0.42)
      y = y + hh2 + sz(16)
      h = h - hh2 - sz(16)
    else
      local share = #cards > 0 and 0.56 or 1
      hx, hy, hw, hh2 = x, y, math.floor(w * share), h
      x = x + hw + sz(20)
      w = w - hw - sz(20)
    end
    studio.hero(m, page, hx, hy, hw, hh2, opts)
    if #cards == 0 then return m end
    for _, cd in ipairs(cards) do cd.col = 1 end
  end
  studio.flow(cards, m, page, x, y, w, h, size, opts)
  for _, vp in ipairs(m.viewpress) do
    local r = vp.view.drawn
    if r then W.region(vp.c, r[1], r[2], r[3], r[4], { quiet = true }) end
  end
  return m
end

-- The cards in columns: their natural heights, the lists and pictures sharing what is left.
function studio.flow(cards, m, page, x, y, w, h, size, opts)
  if #cards == 0 then return end
  -- the wide sections (rows that hold both halves of the page) first, across the whole width
  local wides, rest = {}, {}
  for _, cd in ipairs(cards) do
    if cd.wide then wides[#wides + 1] = cd else rest[#rest + 1] = cd end
  end
  if #wides > 0 then
    local nat = 0
    for _, cd in ipairs(wides) do
      nat = nat + rows_h(cd.sec, sz(44)) + sz(14) + (cd.sec.head and head_h() or sz(14)) + sz(16)
    end
    local wh = #rest > 0 and math.min(nat, h * 0.62) or h
    studio.column(wides, m, page, x, y, w, wh, size)
    if #rest == 0 then return end
    local used = math.min(nat, wh)
    y = y + used
    h = h - used
    cards = rest
  end
  local ncol = 1
  local has2 = false
  for _, cd in ipairs(cards) do if cd.col == 2 then has2 = true end end
  if scr.class ~= "stacked" and w >= sz(640) then
    ncol = has2 and 2 or 1
    -- one column of many settings and nothing else: two columns of its sections
    if not has2 and #cards >= 2 and w >= sz(900) then ncol = 2 end
  end
  local columns = {}
  for i = 1, ncol do columns[i] = {} end
  if ncol == 2 and not has2 then
    -- split the cards in two halves of the same height
    local total, acc = 0, 0
    for _, cd in ipairs(cards) do total = total + (cd.kind == "section" and (#cd.sec.rows + 1) or 6) end
    for _, cd in ipairs(cards) do
      local col = acc < total / 2 and 1 or 2
      acc = acc + (cd.kind == "section" and (#cd.sec.rows + 1) or 6)
      columns[col][#columns[col] + 1] = cd
    end
    if #columns[2] == 0 then columns[2][1] = table.remove(columns[1]) end
  else
    for _, cd in ipairs(cards) do
      local col = math.min(ncol, cd.col)
      columns[col][#columns[col] + 1] = cd
    end
  end
  local gap = sz(20)
  local cw = (w - gap * (ncol - 1)) / ncol
  if ncol == 2 then
    -- a column of lists and pictures only is a bit narrower than one of settings
    local function weight(col)
      local s = 0
      for _, cd in ipairs(col) do if cd.kind == "section" then s = s + 1 end end
      return s
    end
    if weight(columns[1]) > 0 and weight(columns[2]) == 0 then cw = nil end
  end
  local cx = x
  for i, col in ipairs(columns) do
    local colw = cw or (i == 1 and (w - gap) * 0.55 or (w - gap) * 0.45)
    studio.column(col, m, page, cx, y, colw, h, size)
    cx = cx + colw + gap
  end
end

-- One column: the sections at their rows' height (smaller rows when they do not fit), the flexible cards share the rest.
function studio.column(col, m, page, x, y, w, h, size)
  local gap = sz(16)
  local rh = math.max(px(11) + sz(16), sz(44))
  local min_rh = px(11) + 10
  local function fixed_h(r)
    local t = 0
    for _, cd in ipairs(col) do
      if cd.kind == "section" then
        t = t + rows_h(cd.sec, r) + sz(14) + (cd.sec.head and head_h() or sz(14))
      end
    end
    return t
  end
  local nflex = 0
  for _, cd in ipairs(col) do if cd.flex then nflex = nflex + 1 end end
  local flex_min = nflex * sz(150)
  local avail = h - gap * (#col - 1) - flex_min
  while rh > min_rh and fixed_h(rh) > avail do rh = rh - 1 end
  local sizes = math.min(size, math.max(px(11), math.floor(rh * 0.5)))
  local fh = fixed_h(rh)
  local flex_each = nflex > 0 and math.max(sz(90), (h - gap * (#col - 1) - fh) / nflex) or 0
  local cy = y
  for _, cd in ipairs(col) do
    if cd.kind == "section" then
      local sec = cd.sec
      local ch = rows_h(sec, rh) + sz(14) + (sec.head and head_h() or sz(14))
      local top = studio.card(x, cy, w, ch, sec.head)
      draw_rows(sec, x + sz(18), top, w - sz(36), rh, sizes)
      cy = cy + ch + gap
    elseif cd.kind == "list" then
      local l = cd.l
      local ch = flex_each
      local top = cy
      if l.title then
        local hs = px(12)
        st.text_in(F.bold, hs, x + sz(4), cy, w, st.lh(F.bold, hs) + sz(8), lang.upper(l.title), C.muted)
        top = cy + st.lh(F.bold, hs) + sz(10)
      end
      local header, starts
      if l.columns then
        header, starts = {}, {}
        for k, col2 in ipairs(l.columns) do header[k] = col2.label; starts[k] = col2.at end
      end
      if l.hbuttons then
        top, starts = studio.list_buttons(l, x, top, w, sizes)
      end
      W.list(l.c, x, top, w, cy + ch - top, { size = sizes, header = header, starts = starts })
      cy = cy + ch + gap
    elseif cd.kind == "media" then
      local ch = flex_each
      st.card(x, cy, w, ch, sz(12), C.surface, C.line)
      studio.picture(cd.c, x + sz(10), cy + sz(10), w - sz(20), ch - sz(20))
      cy = cy + ch + gap
    elseif cd.kind == "meters" then
      local ch = flex_each
      local top = studio.card(x, cy, w, ch, lang.t("input_test", "Input test"))
      studio.meters(cd.list, x + sz(18), top, w - sz(36), cy + ch - sz(14) - top)
      cy = cy + ch + gap
    elseif cd.kind == "view" then
      local ch = flex_each
      local vw, vh = w, ch
      if vw > vh * 16 / 9 then vw = vh * 16 / 9 end
      local vx = x + (w - vw) / 2
      st.round(vx, cy, vw, vh, sz(10), C.dark)
      if cd.c.type == "showroom" then car.view(vx, cy, vw, vh) else gfx.view(vx, cy, vw, vh) end
      cd.c.drawn = { vx, cy, vw, vh }
      cy = cy + ch + gap
    end
  end
end

-- The buttons over a list: its tools (no caption: refresh, add) at the left, its columns' headings (they sort it) at
-- their places; returns the list's top and its columns' starts.
function studio.list_buttons(l, x, y, w, size)
  local lc = l.c
  local bh = sz(36)
  local tools, heads = {}, {}
  for _, c in ipairs(l.hbuttons) do
    if trim(W.label(c)) == "" then tools[#tools + 1] = c else heads[#heads + 1] = c end
  end
  local tx = x
  for _, c in ipairs(tools) do
    local label = studio.tool_label(c)
    local bw = label ~= "" and (gfx.measure(F.semi, px(13), label) + sz(24)) or bh
    W.button(c, tx, y, bw, bh, { label = label ~= "" and label or "+", size = px(13), ghost = true })
    tx = tx + bw + sz(6)
  end
  local starts
  if #heads > 0 then
    starts = {}
    local hx0 = tx + sz(6)
    -- the headings keep their places along the list (fractions of its width)
    for i, c in ipairs(heads) do starts[i] = math.max(0, (c.x - lc.x) / math.max(1, lc.w)) end
    local pad = sz(14)
    local inner = w - 2 * pad
    for i, c in ipairs(heads) do
      local a = starts[i]
      local b = starts[i + 1] or 1
      local bx = math.max(hx0, x + pad + a * inner)
      local bw = x + pad + b * inner - bx - sz(4)
      if bw > sz(24) then
        W.button(c, bx, y, bw, bh, { label = trim(W.label(c)), size = px(12), pill = true, selected = false })
      else
        W.button(c, x + w - sz(30), y, sz(28), bh, { label = trim(W.label(c)), size = px(11), pill = true })
      end
    end
  end
  return y + bh + sz(6), starts
end

-- The channel's ident: the series' logo (its picture of the game's files) and name in a card, in the middle.
function studio.ident(x, y, w, h)
  local cw, ch = math.min(w, sz(520)), math.min(h, sz(300))
  if ch < sz(120) then return end
  local cx, cy = x + (w - cw) / 2, y + (h - ch) / 2
  st.card(cx, cy, cw, ch, sz(16), C.surface, C.line)
  gfx.rect(cx + sz(16), cy, cw - sz(32), sz(4), C.accent)
  local series = game.series() or {}
  local nh = st.lh(F.display, px(22))
  local logo = W.shared.logo
  if logo then studio.picture(logo, cx + sz(20), cy + sz(24), cw - sz(40), ch - sz(48) - nh - sz(10)) end
  st.text_in(F.display, px(22), cx + sz(20), cy + ch - sz(24) - nh, cw - sz(40), nh, series.name or "", C.ink, "center")
end

-- The controller's input test: each gauge of the page (its share: the steering -1..1, the pedals 0..1, as the game
-- fills its own) as the studio's bars, the steering from the middle.
local GAUGES = { { "APP_PICTURE_TESTSTEERING", "steering", "Steering" }, { "APP_PICTURE_TESTTHROTTLE", "throttle", "Throttle" },
                 { "APP_PICTURE_TESTBRAKE", "brake", "Brake" }, { "APP_PICTURE_TESTCLUTCH", "clutch", "Clutch" } }
function studio.meters(list, x, y, w, h)
  local by = {}
  for _, c in ipairs(list) do by[c.kind] = c end
  local n = 0
  for _, g in ipairs(GAUGES) do if by[g[1]] then n = n + 1 end end
  if n == 0 then return end
  local rh = math.min(sz(46), h / n)
  local fs = px(13)
  local lw = 0
  for _, g in ipairs(GAUGES) do lw = math.max(lw, gfx.measure(F.medium, fs, lang.t(g[2], g[3])) + sz(16)) end
  lw = math.min(lw, w * 0.4)
  local ry = y
  for _, g in ipairs(GAUGES) do
    local c = by[g[1]]
    if c then
      st.text_in(F.medium, fs, x, ry, lw, rh, lang.t(g[2], g[3]), C.ink)
      local bx, bw, bh = x + lw, w - lw - sz(50), math.max(sz(8), rh * 0.28)
      local bcy = ry + (rh - bh) / 2
      st.round(bx, bcy, bw, bh, bh / 2, C.line_soft)
      local v = c.share or 0
      if g[1] == "APP_PICTURE_TESTSTEERING" then
        local mid = bx + bw / 2
        v = math.max(-1, math.min(1, v))
        local a, b2 = mid, mid + v * bw / 2
        if b2 < a then a, b2 = b2, a end
        gfx.rect(a, bcy, math.max(1, b2 - a), bh, C.accent)
        gfx.rect(mid - 1, bcy - sz(3), 2, bh + sz(6), C.ink)
      else
        v = math.max(0, math.min(1, v))
        if v > 0 then st.round(bx, bcy, math.max(bh, bw * v), bh, bh / 2, g[1] == "APP_PICTURE_TESTBRAKE" and C.live or C.accent) end
      end
      st.text_in(F.semi, fs, bx + bw + sz(6), ry, sz(44), rh, string.format("%d", math.floor(v * 100 + (v >= 0 and 0.5 or -0.5))), C.muted, "right")
      ry = ry + rh
    end
  end
end

-- The presets as the page's content: a row each (its name, its spinner, its page of details).
function studio.presets_big(m, page, x, y, w, h)
  local ps = m.presets
  table.sort(ps, function(a, b) return a.y < b.y end)
  local rh = math.min(sz(64), (h - head_h() - sz(20)) / math.max(1, #ps))
  local ch = head_h() + rh * #ps + sz(14)
  local top = studio.card(x, y, w, ch, m.presets_title or lang.t("presets", "Presets"))
  local size = px(16)
  local iw = w - sz(36)
  for i, c in ipairs(ps) do
    local ry = top + (i - 1) * rh
    local link = m.preset_links[c.id]
    local lab = trim(c.caption or "")
    local lw = math.min(iw * 0.3, gfx.measure(F.bold, size, lab) + sz(20))
    st.text_in(F.bold, size, x + sz(18), ry, lw, rh, lab, C.ink)
    local linkw = 0
    if link then
      local ll = link_label(link, page)
      linkw = math.min(iw * 0.34, gfx.measure(F.semi, px(14), ll) + sz(48))
      W.button(link, x + sz(18) + iw - linkw, ry + sz(8), linkw, rh - sz(16), { label = ll, size = px(14), ghost = true, align = "left" })
      st.chevron(x + sz(18) + iw - sz(18), ry + rh / 2, sz(10), "right", C.accent)
    end
    local sw = iw - lw - linkw - sz(24)
    W.spinner(c, x + sz(18) + lw + sz(8), ry + sz(8), sw, rh - sz(16), { size = size })
    if i < #ps then gfx.rect(x + sz(18), ry + rh - 1, iw, 1, C.row) end
  end
end

-- The presets of the options' pages as a strip of cells (each its spinner and the link to its page). measure: only
-- the height.
function studio.presets(m, page, x, y, w, size, measure)
  local ps = m.presets
  table.sort(ps, function(a, b) return a.y < b.y end)
  local n = #ps
  local per_line = n
  local min_w = sz(210)
  while per_line > 1 and (w - sz(36)) / per_line < min_w do per_line = per_line - 1 end
  local lines = math.ceil(n / per_line)
  local hs = px(12)
  local cell_h = st.lh(F.semi, px(12)) + sz(44)
  local h = head_h() + lines * (cell_h + sz(6)) + sz(8)
  if measure then return h end
  local top = studio.card(x, y, w, h, m.presets_title or lang.t("presets", "Presets"))
  local cw = (w - sz(36) - sz(12) * (per_line - 1)) / per_line
  for i, c in ipairs(ps) do
    local col = (i - 1) % per_line
    local line = math.floor((i - 1) / per_line)
    local cx = x + sz(18) + col * (cw + sz(12))
    local cy = top + line * (cell_h + sz(6))
    local link = m.preset_links[c.id]
    local lab = trim(c.caption or "")
    local lw = link and sz(36) or 0
    st.text_in(F.semi, hs, cx, cy, cw - lw, st.lh(F.semi, hs) + sz(4), lab, C.muted)
    local sy = cy + st.lh(F.semi, hs) + sz(6)
    W.spinner(c, cx, sy, cw - lw - (link and sz(6) or 0), sz(36), { size = size })
    if link then
      W.button(link, cx + cw - lw, sy, lw, sz(36), { label = "", ghost = true })
      st.chevron(cx + cw - lw / 2, sy + sz(18), sz(10), "right", C.accent)
    end
  end
  return h
end

-- The hero card: the showroom's car (car.view) on the studio's floor, the car's name over it, its livery's arrows.
function studio.hero(m, page, x, y, w, h, opts)
  st.card(x, y, w, h, sz(12), C.surface, C.line)
  gfx.clip(x + 1, y + 1, w - 2, h - 2)
  local fy = y + h * 0.58
  gfx.rect(x + 1, fy, w - 2, y + h - 1 - fy, C.floor)
  gfx.rect(x + 1, fy, w - 2, 1, C.floor_line)
  gfx.unclip()
  local info = car.info() or {}
  local pad = sz(24)
  -- the car: the card's middle (under the texts); the pointer turns it as the game's showroom
  local top = y + sz(84)
  local ch = h - (top - y) - sz(56)
  car.view(x + sz(8), top, w - sz(16), math.max(sz(60), ch), { dist = 5.2, height = 0.45 })
  W.hot("carturn", x + sz(8), top, w - sz(16), math.max(sz(60), ch), nil, { turn = true, quiet = true })
  -- the texts
  local ns = px(36)
  local small = px(13)
  gfx.text(F.semi, small, x + pad, y + pad - sz(4), lang.t("your_car", "Your car"), C.muted)
  local nh = st.lh(F.display, ns)
  gfx.text(F.display, ns, x + pad, y + pad + sz(12), gfx.fit(F.display, ns, info.name or "", w - 2 * pad - sz(120)), C.ink)
  local line = {}
  if info.team and info.team ~= "" then line[#line + 1] = info.team end
  if info.number and info.number ~= "" then line[#line + 1] = "#" .. info.number end
  if (info.skins or 0) > 0 then
    line[#line + 1] = string.format(lang.t("livery_of", "livery %d of %d"), info.skin or 1, info.skins)
  end
  gfx.text(F.body, px(14), x + pad, y + pad + sz(12) + nh, gfx.fit(F.body, px(14), table.concat(line, " · "), w - 2 * pad), C.muted)
  -- the team's record (the car's sheet: its starts, wins, poles, titles), the broadcast's caption under the name
  local sheet = car.sheet and car.sheet() or nil
  if sheet and (sheet.starts or sheet.wins) then
    local facts = {}
    if sheet.starts then facts[#facts + 1] = string.format("%s %s", tostring(sheet.starts), lang.t("starts", "starts")) end
    if sheet.wins then facts[#facts + 1] = string.format("%s %s", tostring(sheet.wins), lang.t("wins", "wins")) end
    if sheet.poles then facts[#facts + 1] = string.format("%s %s", tostring(sheet.poles), lang.t("poles", "poles")) end
    if sheet.championships then facts[#facts + 1] = string.format("%s %s", tostring(sheet.championships), lang.t("titles", "titles")) end
    if #facts > 0 then
      local fy = y + pad + sz(12) + nh + st.lh(F.body, px(14)) + sz(2)
      gfx.text(F.semi, px(13), x + pad, fy, gfx.fit(F.semi, px(13), table.concat(facts, " · "), w - 2 * pad), C.accent)
    end
  end
  -- the car's state (owned, to buy, locked) and the page's own status text
  local chip
  if info.state == "owned" then chip = { lang.t("owned", "Owned"), C.pb }
  elseif info.state == "buy" then
    chip = { (info.price or 0) > 0 and ((info.price_text or "") .. " " .. lang.t("credits", "credits")) or lang.t("for_sale", "For sale"), C.accent }
  elseif info.state == "locked" then chip = { lang.t("locked", "Locked"), C.bad } end
  local cy = y + pad
  if chip then
    local cs = px(13)
    local cw = gfx.measure(F.bold, cs, chip[1]) + sz(24)
    st.round(x + w - pad - cw, cy, cw, sz(30), sz(15), gfx.alpha(chip[2], 0.12))
    st.text_in(F.bold, cs, x + w - pad - cw, cy, cw, sz(30), chip[1], chip[2], "center")
  end
  -- the livery's arrows (car.skin), at the car's sides
  if (info.skins or 0) > 1 then
    local bs = sz(44)
    local ay = top + math.max(sz(60), ch) / 2 - bs / 2
    for k, dir in ipairs({ -1, 1 }) do
      local key = "skin" .. dir
      local ax = k == 1 and (x + sz(14)) or (x + w - sz(14) - bs)
      st.circle(ax + bs / 2, ay + bs / 2, bs / 2, W.is_hover(key) and C.accent_soft or gfx.alpha(C.surface, 0.9))
      st.chevron(ax + bs / 2, ay + bs / 2, bs * 0.3, k == 1 and "left" or "right", C.ink)
      W.hot(key, ax, ay, bs, bs, function() car.skin(dir) end)
      if W.is_focus(key) then W.focus_ring(ax, ay, bs, bs, bs / 2) end
    end
  end
  if opts.hero_extra then opts.hero_extra(x, y, w, h) end
  m.hero_rect = { x, y, w, h }
end

studio.draw_rows = draw_rows
studio.rows_h = rows_h
studio.head_h = head_h

return studio
