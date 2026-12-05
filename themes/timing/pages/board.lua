-- Timing Board's own layout for the game's pages of settings, lists and choices: the page's widgets taken out of the
-- game's 800 x 600 places and set again on the board. The page's title on the left of its tabs (the rows of buttons
-- that open the page's sister pages, the current one lit); its values as the board's tables (one line a setting: its
-- name, its value, the button that opens its detailed page; the cells of one line side by side, as the garage's four
-- corners under their headings); its lists as timing tables; its 3D car, its 3D view or its pictures in a showcase; its
-- other texts in an information panel; its other buttons in the action bar, the one that goes on in amber. Every widget
-- keeps its own function (widgets.lua presses it through the interface).
local B = {}

local st, W, chrome, generic, C, F
local scr

function B.init(env)
  st, W, chrome, generic = env.style, env.widgets, env.chrome, env.generic
  C, F = st.color, st.font
end

function B.resize(screen)
  scr = screen
end

local function px(v) return st.px(v) end

local function cy(c) return c.y + c.h / 2 end

local function txt(c) return W.label_of(c) end

local function trim(s) return ((s or ""):gsub("^%s+", ""):gsub("%s+$", "")) end

-- The widgets that have no words of their own: the theme's names for them (lang/*.txt, "kind.<KIND>").
local function kind_label(c)
  local k = c.kind or ""
  local v = lang.t("kind." .. k, "")
  if v ~= "" and v ~= "kind." .. k then return v end
  return ""
end

-- ---- the page taken apart ----

local PRIMARY = {
  APP_BUTTON_CIRCUITSELECT = true, APP_BUTTON_CH_NEWSEASON = true, APP_BUTTON_CH_SELECTVEHICLE = true,
  APP_BUTTON_CH_SELECTSEASONRESUME = true, APP_BUTTON_LOADGAME = true, APP_BUTTON_MULTIPLAYER_JOINGAME = true,
  APP_BUTTON_MULTIPLAYER_STARTGAME = true, APP_BUTTON_POSTRACENAVIGATION = true, APP_UNIQUE_BUTTON_ADDPROFILE = true,
}

local function split(page)
  local K = { texts = {}, values = {}, lists = {}, actions = {}, navs = {}, ghosts = {}, show = {}, pics = {}, others = {}, gauges = {} }
  for _, c in ipairs(page.controls) do
    local t = c.type
    if c.layer or t == "navbar" or (t == "button" and c.branch) or t == "video" then
      -- the layer's widgets are the frame's (chrome.lua)
    elseif t == "picture" and (c.kind or ""):find("^APP_PICTURE_TEST") and c.share then
      -- the controls' input test: the game's gauges, as the board's bars
      K.gauges[#K.gauges + 1] = c
    elseif t == "picture" then
      local data = false
      for _, im in ipairs(c.images or {}) do
        if im.file == true and im.name and im.name ~= "" then data = true end
      end
      if data then K.pics[#K.pics + 1] = c end
    elseif t == "showroom" or t == "view" then
      K.show[#K.show + 1] = c
    elseif t == "text" then
      local s = trim(txt(c))
      if s ~= "" and not c.kind:find("GAMEMESSAGE") and not c.kind:find("ANIMATION_CREDITS") then K.texts[#K.texts + 1] = c end
      if c.kind:find("ANIMATION_CREDITS") then K.others[#K.others + 1] = c end
    elseif t == "list" then
      K.lists[#K.lists + 1] = c
    elseif t == "spinner" or t == "slider" or t == "check" or t == "textbox" then
      K.values[#K.values + 1] = c
    elseif t == "timeline" then
      K.others[#K.others + 1] = c
    elseif t == "button" or t == "toggle" then
      if trim(txt(c)) == "" then
        if c.targets and #c.targets > 0 then K.navs[#K.navs + 1] = c else K.ghosts[#K.ghosts + 1] = c end
      else
        K.actions[#K.actions + 1] = c
      end
    end
  end
  return K
end

-- The rows of tabs: buttons that open a page (or go back), small, two or more in a row (or one beside a text of the
-- same size: the current tab, which the game writes as a text).
local function find_tabs(K)
  local strips = {}
  local used = {}
  local cand = {}
  for _, c in ipairs(K.actions) do
    local to_page = c.back
    for _, tg in ipairs(c.targets or {}) do
      if not chrome.is_dialog(tg) then to_page = true end
    end
    if to_page and c.h <= 28 and c.w <= 170 then cand[#cand + 1] = c end
  end
  table.sort(cand, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  for _, c in ipairs(cand) do
    if not used[c] then
      local row = { c }
      used[c] = true
      for _, d in ipairs(cand) do
        if not used[d] and math.abs(cy(d) - cy(c)) < 6 then row[#row + 1] = d used[d] = true end
      end
      local x0, x1 = 800, 0
      for _, b in ipairs(row) do x0, x1 = math.min(x0, b.x), math.max(x1, b.x + b.w) end
      local cur = {}
      for _, t in ipairs(K.texts) do
        if t.h <= 22 and math.abs(cy(t) - cy(c)) < 7 and t.x > x0 - 120 and t.x < x1 + 120 then cur[#cur + 1] = t end
      end
      if #row >= 2 or #cur >= 1 then
        local items = {}
        for _, b in ipairs(row) do items[#items + 1] = { c = b, x = b.x } end
        for _, t in ipairs(cur) do items[#items + 1] = { c = t, x = t.x, current = true } end
        table.sort(items, function(a, b) return a.x < b.x end)
        strips[#strips + 1] = { items = items, y = c.y }
      else
        used[c] = nil
      end
    end
  end
  -- what the strips took
  local taken = {}
  for _, s in ipairs(strips) do
    for _, it in ipairs(s.items) do taken[it.c] = true end
  end
  local acts, texts = {}, {}
  for _, c in ipairs(K.actions) do if not taken[c] then acts[#acts + 1] = c end end
  for _, c in ipairs(K.texts) do if not taken[c] then texts[#texts + 1] = c end end
  K.actions, K.texts = acts, texts
  K.strips = strips
end

-- The title: the highest of the page's big texts (26 units and more); the others are headings.
local function find_title(K)
  local best = nil
  for _, c in ipairs(K.texts) do
    if c.h >= 25 and not c.kind:find("TEXTVALUE") and (not best or c.y < best.y) then best = c end
  end
  if not best then
    for _, c in ipairs(K.texts) do
      if c.kind == "APP_TEXTVALUE_CURRENTTRACK" then best = c end
    end
  end
  if not best then
    -- the current tab of the page's first strip names it
    for _, s in ipairs(K.strips or {}) do
      for _, it in ipairs(s.items) do
        if it.current and not K.title_text then K.title_text = trim(txt(it.c)) end
      end
    end
  end
  if best then
    local rest = {}
    for _, c in ipairs(K.texts) do if c ~= best then rest[#rest + 1] = c end end
    K.texts = rest
    K.title = best
  end
end

-- The lines of values: the widgets of one height, their name (their caption, or the text beside them), the buttons
-- that open their detailed page; then the lines in blocks (one column of the page, no gap of more than 60 units).
local function find_rows(K)
  local vals = {}
  for _, c in ipairs(K.values) do vals[#vals + 1] = c end
  table.sort(vals, function(a, b) return cy(a) < cy(b) end)
  local rows = {}
  for _, c in ipairs(vals) do
    local r = rows[#rows]
    local join = false
    if r and math.abs(cy(c) - r.cy) < 7 and math.abs(c.x - r.x) < 360 then
      -- one line: cells over each other (the garage's corners), of one name, or one without a name (a check box)
      local f = r.cells[1]
      local cap1, cap2 = trim(f.caption or ""), trim(c.caption or "")
      local overlap = c.x < f.x + f.w and f.x < c.x + c.w
      join = overlap or cap1 == cap2 or cap1 == "" or cap2 == ""
    end
    if join then
      r.cells[#r.cells + 1] = c
    else
      rows[#rows + 1] = { cells = { c }, cy = cy(c), x = c.x, y = c.y }
    end
  end
  local used = {}
  for _, r in ipairs(rows) do
    table.sort(r.cells, function(a, b) return (a.x + a.w) < (b.x + b.w) end)
    local x0, x1 = 800, 0
    for _, c in ipairs(r.cells) do
      x0, x1 = math.min(x0, c.x), math.max(x1, c.x + c.w)
      r.x = math.min(r.x, c.x)
    end
    -- the text of the line
    local best, bd = nil, 1e9
    local lastx = r.cells[#r.cells].x
    for _, t in ipairs(K.texts) do
      if not used[t] and t.h <= 24 and math.abs(cy(t) - r.cy) < 8 and not t.kind:find("TEXTVALUE") and t.x < lastx then
        local d = math.min(math.abs(t.x + t.w - x0), math.abs(t.x - x0))
        if d < bd then best, bd = t, d end
      end
    end
    if best and bd < 260 then
      r.label = trim(txt(best))
      used[best] = true
    end
    if not r.label or r.label == "" then
      for _, c in ipairs(r.cells) do
        local cap = trim(c.caption or "")
        if cap ~= "" then r.label = cap break end
      end
    end
    if not r.label or r.label == "" then r.label = kind_label(r.cells[1]) end
    -- the buttons of its detailed page
    r.navs = {}
    for _, n in ipairs(K.navs) do
      if not used[n] and math.abs(cy(n) - r.cy) < 9 and n.x > x0 - 80 and n.x < x1 + 80 then
        r.navs[#r.navs + 1] = n
        used[n] = true
      end
    end
  end
  -- two lines of one name (the garage's front and rear anti-roll bars): their end named
  local seen = {}
  for _, r in ipairs(rows) do seen[r.label] = (seen[r.label] or 0) + 1 end
  for _, r in ipairs(rows) do
    if r.label ~= "" and seen[r.label] > 1 then
      local k = r.cells[1].kind or ""
      if k:find("FRONT") then r.label = r.label .. " · " .. lang.t("garage.front", "Front")
      elseif k:find("REAR") then r.label = r.label .. " · " .. lang.t("garage.rear", "Rear") end
    end
  end
  -- the values the game writes per corner (the tyres' temperatures and pressures): lines of their own
  local corners = { FL = 1, FR = 2, RL = 3, RR = 4 }
  local per = {}
  for _, t in ipairs(K.texts) do
    local corner, what = (t.kind or ""):match("^APP_TEXTVALUE_GARAGE(%u%u)(.+)$")
    if corner and corners[corner] and not used[t] then
      per[what] = per[what] or { cells = {}, y = t.y }
      per[what].cells[corners[corner]] = { syn = true, words = trim(txt(t)), x = t.x, w = t.w, y = t.y, h = t.h, kind = t.kind }
      used[t] = true
    end
  end
  K.corner_rows = {}
  for what, v in pairs(per) do
    local cells = {}
    for i = 1, 4 do cells[i] = v.cells[i] or { syn = true, words = "", x = 0, w = 0, y = v.y, h = 18, kind = "" } end
    K.corner_rows[#K.corner_rows + 1] = { cells = cells, label = lang.t("garage." .. what, what), navs = {}, cy = v.y, x = 0, y = v.y }
  end
  table.sort(K.corner_rows, function(a, b) return a.label < b.label end)
  local texts, navs = {}, {}
  for _, t in ipairs(K.texts) do if not used[t] then texts[#texts + 1] = t end end
  for _, n in ipairs(K.navs) do if not used[n] then navs[#navs + 1] = n end end
  K.texts, K.navs = texts, navs
  -- blocks: by the column (the first cell's x) and without a gap of 60 units
  local blocks = {}
  local function is_preset(r)
    local k = r.cells[1].kind or ""
    return k:find("GAMEOPT_BASIC") ~= nil or k:find("GAMEOPT_DIFFICULTY") ~= nil
  end
  for _, r in ipairs(rows) do
    local placed = false
    r.preset = is_preset(r)
    for _, b in ipairs(blocks) do
      if math.abs(b.x - r.x) < 70 and r.y - b.y1 < 60 and (b.rows[1].preset == r.preset) then
        b.rows[#b.rows + 1] = r
        b.y1 = math.max(b.y1, r.y + 24)
        placed = true
        break
      end
    end
    if not placed then blocks[#blocks + 1] = { x = r.x, y0 = r.y, y1 = r.y + 24, rows = { r } } end
  end
  -- the headings of a block: the texts just over it (its columns' names when they are as many as its cells)
  local used2 = {}
  for _, b in ipairs(blocks) do
    local x0, x1, cells = 800, 0, 0
    for _, r in ipairs(b.rows) do
      cells = math.max(cells, #r.cells)
      for _, c in ipairs(r.cells) do x0, x1 = math.min(x0, c.x), math.max(x1, c.x + c.w) end
    end
    b.x0, b.x1, b.ncells = x0, x1, cells
    local heads = {}
    for _, t in ipairs(K.texts) do
      if not used2[t] and t.y + t.h <= b.y0 + 4 and t.y >= b.y0 - 50 and t.x + t.w > x0 - 80 and t.x < x1 + 40 then
        heads[#heads + 1] = t
        used2[t] = true
      end
    end
    table.sort(heads, function(a, c) return a.x < c.x end)
    b.heads = heads
    -- headings within the block (between its lines): the garage's rear corners under the front ones
    for i = 2, #b.rows do
      local r, p = b.rows[i], b.rows[i - 1]
      local mid = {}
      for _, t in ipairs(K.texts) do
        if not used2[t] and t.y >= p.y + 10 and t.y + t.h <= r.y + 6 and t.x + t.w > x0 - 80 and t.x < x1 + 40 then
          mid[#mid + 1] = t
          used2[t] = true
        end
      end
      table.sort(mid, function(a, c) return a.x < c.x end)
      r.heads = mid
    end
    b.presets = true
    for _, r in ipairs(b.rows) do
      local k = r.cells[1].kind or ""
      if not (k:find("GAMEOPT_BASIC") or k:find("GAMEOPT_DIFFICULTY")) then b.presets = false end
    end
  end
  local texts2 = {}
  for _, t in ipairs(K.texts) do if not used2[t] then texts2[#texts2 + 1] = t end end
  K.texts = texts2
  if #K.gauges > 0 then
    local names = { STEERING = { "ctl.steer", "Steering" }, THROTTLE = { "ctl.throttle", "Throttle" }, BRAKE = { "ctl.brake", "Brake" },
                    CLUTCH = { "ctl.clutch", "Clutch" } }
    local rows = {}
    for _, gc in ipairs(K.gauges) do
      local what = (gc.kind or ""):match("^APP_PICTURE_TEST(%u+)$") or ""
      local nm = names[what] or { "ctl." .. what, what }
      rows[#rows + 1] = { cells = { { syn = true, gauge = gc.share or 0, center = what == "STEERING", kind = "" } },
                          label = lang.t(nm[1], nm[2]), navs = {}, cy = gc.y, x = 0, y = gc.y }
    end
    blocks[#blocks + 1] = { x = 0, y0 = 0, y1 = 0, rows = rows, heads = { { kind = "", text = lang.t("ctl.test", "Input test") } },
                            ncells = 1, presets = false }
  end
  if #K.corner_rows > 0 then
    local heads = {}
    local names = { fl = "Front left", fr = "Front right", rl = "Rear left", rr = "Rear right" }
    for _, k in ipairs({ "fl", "fr", "rl", "rr" }) do
      heads[#heads + 1] = { kind = "", text = lang.t("garage." .. k, names[k]) }
    end
    blocks[#blocks + 1] = { x = 0, y0 = 600, y1 = 600, rows = K.corner_rows, heads = heads, ncells = 4, presets = false }
  end
  K.blocks = blocks
end

-- A list's title: the text just over it.
local function find_list_heads(K)
  local used = {}
  for _, l in ipairs(K.lists) do
    for _, t in ipairs(K.texts) do
      if not used[t] and t.y + t.h <= l.y + 6 and t.y >= l.y - 30 and t.x + t.w > l.x - 10 and t.x < l.x + l.w then
        l._head = (l._head and (l._head .. "  ·  ") or "") .. trim(txt(t))
        used[t] = true
      end
    end
  end
  local rest = {}
  for _, t in ipairs(K.texts) do if not used[t] then rest[#rest + 1] = t end end
  K.texts = rest
end

-- The page taken apart, each frame (its widgets' values and captions change while it is shown).
local function analyse(page)
  local K = split(page)
  find_tabs(K)
  find_title(K)
  find_rows(K)
  find_list_heads(K)
  return K
end

-- ---- drawing ----

local function panel(x, y, w, h, title)
  gfx.rect(x, y, w, h, C.panel)
  st.frame(x, y, w, h, C.line)
  if title and title ~= "" then
    local fs = st.fs(12)
    local th = math.floor(st.line_h(F.mono, fs) + px(12))
    gfx.text(F.mono, fs, x + px(14), y + (th - st.line_h(F.mono, fs)) / 2, gfx.fit(F.mono, fs, lang.upper(title), w - px(28)), C.muted)
    gfx.rect(x, y + th - 1, w, 1, C.line)
    return y + th
  end
  return y
end

-- The tab strips: the page's sister pages, the current one in the accent.
local function draw_strip(s, x, y, w, h)
  local n = #s.items
  if n == 0 then return end
  local gap = px(6)
  local labels, total = {}, 0
  local fs = st.fs(14)
  for i, it in ipairs(s.items) do
    labels[i] = lang.upper(trim(txt(it.c)))
    total = total + gfx.measure(F.head_s, fs, labels[i]) + px(28)
  end
  local scale = math.min(1, (w - gap * (n - 1)) / math.max(1, total))
  local bx = x
  for i, it in ipairs(s.items) do
    local bw = (gfx.measure(F.head_s, fs, labels[i]) + px(28)) * scale
    if it.current then
      gfx.rect(bx, y, bw, h, C.accent)
      st.text_mid(F.head_s, st.fit_size(F.head_s, fs, labels[i], bw - px(10)), bx + px(5), y, bw - px(10), h, labels[i], C.ink, "center")
    else
      W.button(it.c, bx, y, bw, h, { size = 14, label = labels[i],
        on_press = function(c) if c.targets and c.targets[1] then chrome.set_title(c.targets[1], txt(c)) end end })
    end
    bx = bx + bw + gap
  end
  return bx - x
end

local function strip_width(s)
  local fs = st.fs(14)
  local total = 0
  for _, it in ipairs(s.items) do total = total + gfx.measure(F.head_s, fs, lang.upper(trim(txt(it.c)))) + px(28) + px(6) end
  return total
end

-- A back link: a button without words that opens a page: "◂ <that page's title>".
local function nav_label(n)
  local t = n.targets and n.targets[1]
  if not t then return "‹" end
  local title = chrome.title_of({ name = t, controls = {} })
  return "‹ " .. lang.upper(title)
end

-- A block of values as the board's table.
local function block_height(b, rh, hh)
  local h = 0
  if #b.heads > 0 then h = h + hh end
  for _, r in ipairs(b.rows) do
    if r.heads and #r.heads > 0 then h = h + hh end
    h = h + rh
  end
  return h
end

local function draw_heads(heads, x, y, lw, cw_list, hh)
  local fs = st.fs(12)
  if #heads == #cw_list and #heads > 1 then
    for i, t in ipairs(heads) do
      local c = cw_list[i]
      st.text_mid(F.mono, fs, c[1], y, c[2], hh, lang.upper(trim(t.text or txt(t))), C.accent, "center")
    end
  else
    local words = {}
    for _, t in ipairs(heads) do words[#words + 1] = lang.upper(trim(t.text or txt(t))) end
    st.text_mid(F.mono, fs, x, y, lw + (cw_list[#cw_list] and (cw_list[#cw_list][1] + cw_list[#cw_list][2] - x - lw) or 0), hh,
      table.concat(words, "  ·  "), C.accent)
  end
  gfx.rect(x, y + hh - 1, (cw_list[#cw_list] and (cw_list[#cw_list][1] + cw_list[#cw_list][2] - x) or lw), 1, C.line)
end

local function draw_block(b, x, y, w, rh, hh)
  local ncells = math.max(1, b.ncells)
  local navw = 0
  for _, r in ipairs(b.rows) do if #r.navs > 0 then navw = math.max(navw, #r.navs * (rh + px(4))) end end
  -- the names' column: the longest name, within 30 .. 55 % of the width
  local fs = st.fs(13)
  local longest = 0
  for _, r in ipairs(b.rows) do longest = math.max(longest, gfx.measure(F.mono, fs, lang.upper(r.label or ""))) end
  local lw = math.max(w * 0.3, math.min(w * (ncells > 1 and 0.36 or 0.5), longest + px(24)))
  local cellw = (w - lw - navw - px(12) - (ncells - 1) * px(6)) / ncells
  local cols = {}
  for i = 1, ncells do cols[i] = { x + lw + (i - 1) * (cellw + px(6)), cellw } end
  local yy = y
  if #b.heads > 0 then
    draw_heads(b.heads, x + px(12), yy, lw - px(12), cols, hh)
    yy = yy + hh
  end
  for i, r in ipairs(b.rows) do
    if r.heads and #r.heads > 0 then
      draw_heads(r.heads, x + px(12), yy, lw - px(12), cols, hh)
      yy = yy + hh
    end
    if i % 2 == 0 then gfx.rect(x + 1, yy, w - 2, rh, "#FFFFFF04") end
    st.text_mid(F.mono, fs, x + px(12), yy, lw - px(18), rh, lang.upper(r.label or ""), C.muted)
    local pad = math.max(2, math.floor(rh * 0.12))
    local off = ncells - #r.cells
    for k, c in ipairs(r.cells) do
      local col = cols[k + off] or cols[k]
      local opts = { size = 13, caption = false }
      if c.syn and c.gauge then
        local bh = math.max(4, math.floor(rh * 0.3))
        local gy = yy + (rh - bh) / 2
        gfx.rect(col[1], gy, col[2], bh, C.row)
        if c.center then
          local mid = col[1] + col[2] / 2
          local v = math.max(-1, math.min(1, c.gauge))
          if v >= 0 then gfx.rect(mid, gy, col[2] / 2 * v, bh, C.accent) else gfx.rect(mid + col[2] / 2 * v, gy, -col[2] / 2 * v, bh, C.accent) end
          gfx.rect(mid, gy - 2, 1, bh + 4, C.text)
        else
          gfx.rect(col[1], gy, col[2] * math.max(0, math.min(1, c.gauge)), bh, C.accent)
        end
      elseif c.syn then
        st.text_mid(F.mono_m, st.fs(13), col[1], yy, col[2], rh, c.words, C.text, "center")
      elseif c.type == "check" then
        W.check(c, col[1], yy + pad, math.min(col[2], rh * 3), rh - 2 * pad, opts)
      elseif c.type == "textbox" then
        W.textbox(c, col[1], yy + pad, col[2], rh - 2 * pad, opts)
      else
        W.any(c, col[1], yy + pad, col[2], rh - 2 * pad, opts)
      end
    end
    local nx = x + w - navw - px(6)
    for _, n in ipairs(r.navs) do
      local key = n.id
      local hot = W.is_hot(key)
      gfx.rect(nx, yy + pad, rh, rh - 2 * pad, hot and C.accent or C.panel2)
      st.frame(nx, yy + pad, rh, rh - 2 * pad, C.line2)
      st.arrow(nx + rh * 0.38, yy + rh * 0.33, rh * 0.3, hot and C.ink or C.accent, 1)
      W.declare(n, nx, yy + pad, rh, rh - 2 * pad, function() ui.press(n.id) end, "button")
      nx = nx + rh + px(4)
    end
    gfx.rect(x + 1, yy + rh - 1, w - 2, 1, C.row)
    yy = yy + rh
  end
  return yy - y
end

-- The texts left: an information panel (a name and its value on one line when they share it).
local function info_lines(K)
  local t = {}
  for _, c in ipairs(K.texts) do t[#t + 1] = c end
  table.sort(t, function(a, b) return a.y < b.y or (a.y == b.y and a.x < b.x) end)
  local lines = {}
  for _, c in ipairs(t) do
    local l = lines[#lines]
    if l and math.abs(cy(c) - l.cy) < 7 then
      l.parts[#l.parts + 1] = c
    else
      lines[#lines + 1] = { cy = cy(c), parts = { c } }
    end
  end
  return lines
end

local function draw_info(lines, x, y, w, h)
  local fs = st.fs(14)
  local lh = st.line_h(F.sans, fs)
  local yy = y + px(10)
  gfx.clip(x, y, w, h)
  for _, l in ipairs(lines) do
    if yy + lh > y + h then break end
    if #l.parts >= 2 then
      local a, b = l.parts[1], l.parts[#l.parts]
      st.text_mid(F.mono, st.fs(13), x + px(14), yy, w * 0.45, lh, lang.upper(trim(txt(a))), C.muted)
      local vals = {}
      for i = 2, #l.parts do vals[#vals + 1] = trim(txt(l.parts[i])) end
      st.text_mid(F.mono_m, fs, x + w * 0.45 + px(14), yy, w * 0.55 - px(28), lh, table.concat(vals, "  "), C.text)
      yy = yy + lh + px(6)
    else
      local c = l.parts[1]
      local s = trim(txt(c))
      local val = c.kind:find("TEXTVALUE") ~= nil
      local font = val and F.mono_m or F.sans
      -- long texts wrap
      local line = ""
      for word in s:gmatch("%S+") do
        local try = line == "" and word or (line .. " " .. word)
        if gfx.measure(font, fs, try) > w - px(28) and line ~= "" then
          gfx.text(font, fs, x + px(14), yy, line, val and C.text or C.text)
          yy = yy + lh
          line = word
        else
          line = try
        end
      end
      gfx.text(font, fs, x + px(14), yy, line, val and C.accent or C.text)
      yy = yy + lh + px(6)
    end
  end
  gfx.unclip()
end

-- The camera's distance for a box: the showroom's 5 m in its 4:3 box, nearer in a wide and low one (the car fills
-- the height either way).
function B.car_dist(w, h)
  local k = (h / math.max(1, w)) / 0.74
  return math.max(2.6, math.min(5.2, 5.2 * math.sqrt(k)))
end

-- The showcase: the 3D car, the session's view, the page's pictures of the game's data.
local function draw_show(K, x, y, w, h)
  gfx.rect(x, y, w, h, C.panel2)
  st.frame(x, y, w, h, C.line)
  local any = false
  for _, c in ipairs(K.show) do
    if c.type == "showroom" then
      car.view(x + 1, y + 1, w - 2, h - 2, { dist = B.car_dist(w, h), height = 0.45 })
      W.hit("board.car", x, y, w, h, nil, "car", { drag = function(ev, down) car.turn(down, ev.x, ev.y) end })
      any = true
      break
    end
  end
  if not any then
    for _, c in ipairs(K.show) do
      if c.type == "view" then
        gfx.rect(x + 1, y + 1, w - 2, h - 2, "#000000")
        gfx.view(x + 1, y + 1, w - 2, h - 2)
        any = true
        break
      end
    end
  end
  if not any and #K.pics > 0 then
    -- the pictures fitted in the showcase side by side, their proportions kept
    local n = #K.pics
    local cw = (w - px(20) * (n + 1)) / n
    for i, c in ipairs(K.pics) do
      for _, im in ipairs(c.images or {}) do
        if im.file == true and im.name and im.name ~= "" then
          local k = math.min(cw / math.max(1, im.w), (h - px(40)) / math.max(1, im.h))
          local iw, ih = im.w * k, im.h * k
          gfx.game_image(im.name, x + px(20) + (i - 1) * (cw + px(20)) + (cw - iw) / 2, y + (h - ih) / 2, iw, ih)
          break
        end
      end
    end
  end
end

local function draw_actions(K, x, y, w, h)
  local acts = {}
  for _, c in ipairs(K.actions) do acts[#acts + 1] = c end
  table.sort(acts, function(a, b)
    local pa, pb = PRIMARY[a.kind] and 1 or 0, PRIMARY[b.kind] and 1 or 0
    if pa ~= pb then return pa < pb end
    return a.y < b.y or (a.y == b.y and a.x < b.x)
  end)
  local bx = x + w
  local fs = st.fs(16)
  for i = #acts, 1, -1 do
    local c = acts[i]
    local label = lang.upper(trim(txt(c)))
    local prim = PRIMARY[c.kind] or false
    local bw = math.min(w * 0.4, math.max(px(120), gfx.measure(prim and F.head or F.head_s, prim and st.fs(18) or fs, label) + px(36)))
    if bx - bw < x then break end
    bx = bx - bw
    W.button(c, bx, y, bw, h, { primary = prim, big = prim, size = prim and 18 or 15, label = label })
    if prim then W.focus_first(c.id) end
    bx = bx - px(8)
  end
end

-- The page laid out in body: the title bar, the content, the action bar.
function B.draw(page, body, under)
  local K = analyse(page)
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  -- the widgets without a look of their own (the game's invisible areas): declared first, under everything
  for _, g in ipairs(K.ghosts) do
    local gx, gy, gw, gh = x0 + g.x / 800 * w0, y0 + g.y / 600 * h0, g.w / 800 * w0, g.h / 600 * h0
    W.declare(g, gx, gy, gw, gh, function() ui.press(g.id) end, "button")
  end
  -- the title bar: back links, the title, the tabs
  local th = px(44)
  local tx = x0
  for _, n in ipairs(K.navs) do
    local label = nav_label(n)
    local bw = math.min(w0 * 0.3, gfx.measure(F.head_s, st.fs(14), label) + px(28))
    W.button(n, tx, y0, bw, th, { label = label, size = 14 })
    tx = tx + bw + px(10)
  end
  local title = K.title and lang.upper(trim(txt(K.title))) or lang.upper(K.title_text or chrome.title_of(page))
  local strips_w = 0
  for _, s in ipairs(K.strips) do strips_w = strips_w + strip_width(s) + px(16) end
  local room = x0 + w0 - tx
  local tsize = st.fs(30)
  local title_w = math.min(gfx.measure(F.head, tsize, title), math.max(room - strips_w - px(24), room * 0.4))
  tsize = st.fit_size(F.head, tsize, title, title_w)
  gfx.text(F.head, tsize, tx, y0 + (th - st.line_h(F.head, tsize)) / 2, gfx.fit(F.head, tsize, title, title_w), C.text)
  local sx = tx + title_w + px(24)
  local sy = y0
  local strip_h = px(36)
  local below = 0
  for _, s in ipairs(K.strips) do
    local need = strip_width(s)
    if sx + need > x0 + w0 then
      -- not enough room beside the title: the strip goes under it
      sx = x0
      sy = sy + math.max(th, strip_h) + px(8)
      below = sy - y0
    end
    local used = draw_strip(s, sx, sy + (th - strip_h) / 2, math.min(need, x0 + w0 - sx), strip_h) or 0
    sx = sx + used + px(16)
  end
  local top = y0 + math.max(th, below + th) + px(14)
  -- the action bar
  local ah = (#K.actions > 0) and px(44) or 0
  local bottom = y0 + h0 - ah - (ah > 0 and px(12) or 0)
  if ah > 0 then draw_actions(K, x0, y0 + h0 - ah, w0, ah) end
  -- the content
  local ch = bottom - top
  local g = px(12)
  local fsr = st.fs(13)
  local hh = math.floor(st.line_h(F.mono, st.fs(12)) + px(10))
  local lines = info_lines(K)
  local nrows = 0
  for _, b in ipairs(K.blocks) do nrows = nrows + #b.rows end
  local has_show = (#K.show + #K.pics) > 0
  local has_lists = #K.lists > 0
  local narrow = scr.class == "stacked"
  -- the panels in their columns
  local function draw_blocks(blocks, x, y, w, h)
    -- one or two columns of blocks (two when wide enough and tall), each its panel
    if #blocks == 0 then return y end
    local total = 0
    local rh = math.floor(math.max(st.line_h(F.mono, fsr) + px(12), px(42)))
    for _, b in ipairs(blocks) do total = total + block_height(b, rh, hh) + g end
    local ncol = (w > px(900) and (total > h or #blocks > 1)) and 2 or 1
    if narrow then ncol = 1 end
    -- the line's height shrinks to fit (never under the text's)
    local min_rh = math.floor(st.line_h(F.mono, fsr) + px(6))
    while rh > min_rh do
      local cols = {}
      for i = 1, ncol do cols[i] = 0 end
      for _, b in ipairs(blocks) do
        local k = 1
        for i = 2, ncol do if cols[i] < cols[k] then k = i end end
        cols[k] = cols[k] + block_height(b, rh, hh) + g
      end
      local m = 0
      for i = 1, ncol do m = math.max(m, cols[i]) end
      if m <= h then break end
      rh = rh - 1
    end
    local cw = (w - (ncol - 1) * g) / ncol
    local colsy = {}
    for i = 1, ncol do colsy[i] = y end
    for _, b in ipairs(blocks) do
      local k = 1
      for i = 2, ncol do if colsy[i] < colsy[k] then k = i end end
      local bh = block_height(b, rh, hh)
      local bx = x + (k - 1) * (cw + g)
      local by = colsy[k]
      local avail = y + h - by
      if bh > avail then bh = avail end
      if bh > 0 then
        gfx.rect(bx, by, cw, bh, C.panel)
        st.frame(bx, by, cw, bh, b.presets and C.line2 or C.line)
        gfx.clip(bx, by, cw, bh)
        draw_block(b, bx, by, cw, rh, hh)
        gfx.unclip()
      end
      colsy[k] = by + bh + g
    end
    local m = y
    for i = 1, ncol do m = math.max(m, colsy[i]) end
    return m
  end
  local function draw_lists(x, y, w, h)
    if #K.lists == 0 then return end
    local tw = 0
    for _, l in ipairs(K.lists) do tw = tw + math.max(l.w, 120) end
    local lx = x
    local vertical = narrow and #K.lists > 1
    local lh_each = vertical and (h - (#K.lists - 1) * g) / #K.lists or h
    for i, l in ipairs(K.lists) do
      local lw = vertical and w or (w - (#K.lists - 1) * g) * math.max(l.w, 120) / tw
      local ly = vertical and (y + (i - 1) * (lh_each + g)) or y
      local inner_y = panel(vertical and x or lx, ly, lw, lh_each, l._head or "")
      W.list(l, (vertical and x or lx) + 1, inner_y, lw - 2, ly + lh_each - inner_y - 1, { size = 14 })
      if not vertical then lx = lx + lw + g end
    end
  end
  local main_blocks, rail = {}, {}
  for _, b in ipairs(K.blocks) do
    if b.presets then rail[#rail + 1] = b else main_blocks[#main_blocks + 1] = b end
  end
  if #main_blocks == 0 and not has_lists and not has_show then
    -- the presets are the page (the basic settings): they take the main column
    main_blocks, rail = rail, {}
  end
  if narrow then
    -- portrait: everything in one column
    local y = top
    if has_show then
      local sh = math.floor(ch * 0.3)
      draw_show(K, x0, y, w0, sh)
      y = y + sh + g
    end
    local share = has_lists and 0.45 or ((#rail > 0 or #lines > 0) and 0.72 or 1)
    local ny = draw_blocks(main_blocks, x0, y, w0, (bottom - y) * share)
    y = ny
    if has_lists then
      local lh = math.max(px(160), (bottom - y) * 0.7)
      draw_lists(x0, y, w0, lh)
      y = y + lh + g
    end
    y = draw_blocks(rail, x0, y, w0, bottom - y)
    if #lines > 0 and bottom - y > px(60) then
      panel(x0, y, w0, bottom - y, nil)
      draw_info(lines, x0, y, w0, bottom - y)
    end
  else
    -- the board: the main column (showcase, values, lists) and the side column (information, the presets)
    local side = (#lines > 0 or #rail > 0) and math.floor(w0 * (scr.class == "compact" and 0.34 or 0.3)) or 0
    local mw = w0 - (side > 0 and side + g or 0)
    local y = top
    if has_show then
      local sh = math.floor(ch * ((has_lists or #main_blocks > 0) and 0.46 or 1))
      draw_show(K, x0, y, mw, sh)
      y = y + sh + g
    end
    if has_lists and #main_blocks > 0 then
      -- the values over the lists when they are few, beside them when they are many
      if nrows <= 8 then
        y = draw_blocks(main_blocks, x0, y, mw, (bottom - y) * 0.42)
        draw_lists(x0, y, mw, bottom - y)
      else
        local lw = math.floor(mw * 0.45)
        draw_lists(x0, y, lw, bottom - y)
        draw_blocks(main_blocks, x0 + lw + g, y, mw - lw - g, bottom - y)
      end
    elseif has_lists then
      draw_lists(x0, y, mw, bottom - y)
    else
      draw_blocks(main_blocks, x0, y, mw, bottom - y)
    end
    if side > 0 then
      local sx = x0 + mw + g
      local sy = top
      if #rail > 0 then
        sy = draw_blocks(rail, sx, sy, side, bottom - sy)
      end
      if #lines > 0 and bottom - sy > px(60) then
        panel(sx, sy, side, bottom - sy, nil)
        draw_info(lines, sx, sy, side, bottom - sy)
      end
    end
  end
  -- the rest of the page (the replay studio's timeline, the credits): at their places, in the content
  for _, c in ipairs(K.others) do
    if c.type == "timeline" then
      local a = generic.area(x0, top, w0, ch)
      local x, y, w, h = generic.map(a, c)
      W.timeline(c, x, y, w, h)
    end
  end
end

-- The pages this layout takes: every page that is not a dialog and that no other layout draws (main.lua asks).
function B.wants(page)
  return not page.modal
end

return B
