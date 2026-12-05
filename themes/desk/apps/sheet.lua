-- The timing spreadsheet: the monitor's order as a sheet (its cells, its formula bar, its tabs): the race (positions,
-- laps, gaps), the laps of each car the theme saw this session, the sectors. A press on a row watches that car (the
-- monitor's grid, ui.select, as the game's own click). It reads game.standings() and the page's grid.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local sheet = { icon = "sheet", icon_bg = "#1E5E3A", tint = "green", bg = "#FFFFFF", desk_icon = true }

local tab = 1            -- 1 the race, 2 the laps, 3 the sectors
local sel = { r = 0, c = 0 }
local own = { first = 1 } -- the rows shown when the page has no grid of the game's (the wheel moves first)
local laps = {}          -- car name -> {lap times}
local seen = {}          -- car name -> laps counted
local session_key = nil

function sheet.title(ctx)
  local tr = game.track()
  local h = ctx.hud
  local s = txt.t("sheet.file", "standings.tab") .. " — " .. txt.t("sheet.app", "Spreadsheet")
  if tr and tr.name ~= "" and ctx.session then
    s = s .. " · " .. tr.name
    if h and h.laps_total and h.laps_total > 0 then s = s .. ", " .. txt.f("sheet.lap", "lap {1} / {2}", h.laps or 0, h.laps_total) end
  end
  return s
end
function sheet.short() return txt.t("sheet.short", "Timing sheet") end
function sheet.task() return txt.t("sheet.file", "standings.tab") end

-- Each car's laps as they pass (a new session starts the sheet again).
function sheet.watch(ctx)
  if not ctx.session or not ctx.standings then return end
  local ses = game.session()
  local key = (ses.key or "") .. (game.track().name or "")
  if key ~= session_key then
    session_key = key
    laps, seen = {}, {}
  end
  for _, s in ipairs(ctx.standings) do
    local n = s.laps or 0
    local before = seen[s.name]
    if before and n > before and s.last and s.last > 0 then
      local t = laps[s.name] or {}
      t[#t + 1] = s.last
      if #t > 99 then table.remove(t, 1) end
      laps[s.name] = t
    end
    seen[s.name] = n
  end
end

-- The laps the sheet saw of a car (the console and the notes read them too).
function sheet.laps_of(name)
  return laps[name] or {}
end

local function col_name(i)
  return string.char(64 + i)
end

-- The rows of the sheet: from the standings in a session, else from the page's grid (its columns as it writes them).
local function rows_of(ctx, grid)
  local out = {}
  if ctx.standings and #ctx.standings > 0 then
    local best = nil
    for _, s in ipairs(ctx.standings) do
      if s.best and s.best > 0 and (not best or s.best < best) then best = s.best end
    end
    for _, s in ipairs(ctx.standings) do
      local gap
      if s.pos == 1 then gap = txt.t("sheet.leader", "leader")
      elseif s.laps_down and s.laps_down > 0 then gap = "+" .. s.laps_down .. " " .. txt.t("sheet.lapsdown", "L")
      elseif s.gap and s.gap > 0 then gap = string.format("+%.3f", s.gap)
      else gap = "" end
      out[#out + 1] = { pos = s.pos, name = s.name, team = s.team, last = s.last, best = s.best, gap = gap, laps = s.laps,
        s1 = s.s1, s2 = s.s2, s3 = s.s3, player = s.player, in_pits = s.in_pits, stops = s.pits, session_best = best and s.best == best,
        watched = s.watched }
    end
  elseif grid then
    for i, r in ipairs(ui.rows(grid.id)) do
      local c = r.cols or {}
      out[#out + 1] = { pos = tonumber(c[1]) or i, name = c[2] or r.text, team = c[3], laps = tonumber(c[6]), best_text = c[7],
        gap = c[8] or "", player = r.selected }
    end
  end
  return out
end

function sheet.draw(ctx, win, x, y, w, h, active)
  local C = st.c
  local page = ctx.page
  local grid, corner
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_UNIQUE_SELBOX_RACEGRID" then grid = c end
    if c.type == "button" and c.w <= 6 and c.h <= 6 and not c.layer then corner = c end
  end
  local fs = st.fs(13)
  local rh = math.floor(st.lh(st.f.regular, fs) + st.px(8))
  -- the formula bar
  local fbh = st.px(30)
  gfx.rect(x, y, w, fbh, C.win)
  gfx.rect(x, y + fbh - 1, w, 1, C.sep)
  local cellref = sel.r > 0 and (col_name(math.max(1, sel.c)) .. (sel.r + 1)) or "A1"
  local bx = x + st.px(8)
  local by = y + (fbh - st.px(22)) / 2
  st.sunken(bx, by, st.px(60), st.px(22))
  st.textv(st.f.mono, st.fs(12), bx + st.px(6), by, st.px(50), st.px(22), cellref, C.ink)
  st.textv(st.f.regular, fs, bx + st.px(68), by, st.px(20), st.px(22), "fx", C.ink4)
  local rows = rows_of(ctx, grid)
  -- the columns of the tab shown
  local cols
  local wide = st.scr.class == "wide" or st.scr.class == "ultrawide" or st.scr.class == "triple"
  if tab == 1 then
    cols = { { "pos", txt.t("sheet.pos", "Pos"), 0.06, "r" }, { "name", txt.t("sheet.driver", "Driver"), 0.3 },
      { "last", txt.t("sheet.last", "Last"), 0.14, "t" }, { "best", txt.t("sheet.best", "Best"), 0.14, "t" },
      { "gap", txt.t("sheet.gap", "Gap"), 0.13, "r" }, { "laps", txt.t("sheet.laps", "Laps"), 0.08, "r" },
      { "pits", txt.t("sheet.stops", "Stops"), 0.08, "r" } }
    if st.scr.class == "compact" or st.scr.class == "stacked" or w < st.px(560) then
      table.remove(cols, 3) -- the last lap hides first (the formats' rules)
    end
    if wide and w > st.px(820) then
      table.insert(cols, 6, { "s1", "S1", 0.08, "s" })
      table.insert(cols, 7, { "s2", "S2", 0.08, "s" })
      table.insert(cols, 8, { "s3", "S3", 0.08, "s" })
    end
  elseif tab == 2 then
    cols = { { "pos", txt.t("sheet.pos", "Pos"), 0.06, "r" }, { "name", txt.t("sheet.driver", "Driver"), 0.24 } }
    -- each car's laps: the session's results (game.laps), else the laps the sheet saw pass
    if game.laps and ctx.session then
      for _, r in ipairs(rows) do
        local list = {}
        for _, l in ipairs(game.laps(r.pos) or {}) do list[#list + 1] = l.time or 0 end
        if #list > 0 then r.laps_list = list end
      end
    end
    local maxl = 0
    for _, r in ipairs(rows) do maxl = math.max(maxl, r.laps_list and #r.laps_list or (laps[r.name] and #laps[r.name] or 0)) end
    local shown = math.max(1, math.min(8, maxl))
    for i = math.max(1, maxl - shown + 1), math.max(shown, maxl) do
      cols[#cols + 1] = { "lap" .. i, txt.t("sheet.lapcol", "L") .. i, 0.7 / shown, "lap", i }
    end
  else
    cols = { { "pos", txt.t("sheet.pos", "Pos"), 0.06, "r" }, { "name", txt.t("sheet.driver", "Driver"), 0.3 },
      { "s1", "S1", 0.14, "s" }, { "s2", "S2", 0.14, "s" }, { "s3", "S3", 0.14, "s" }, { "best", txt.t("sheet.best", "Best"), 0.16, "t" } }
  end
  -- the contents of a cell
  local function cell_text(r, cdef)
    local k = cdef[1]
    local v = r[k]
    if cdef[4] == "t" then
      if k == "best" and r.best_text then return r.best_text end
      return v and v > 0 and game.laptime(v) or "—"
    elseif cdef[4] == "s" then
      return v and v > 0 and string.format("%.3f", v) or ""
    elseif cdef[4] == "lap" then
      local t = r.laps_list or laps[r.name]
      local lv = t and t[cdef[5]]
      return lv and lv > 0 and game.laptime(lv) or ""
    elseif k == "pits" then
      if r.in_pits then return txt.t("sheet.inpit", "in") end
      return r.stops and tostring(r.stops) or ""
    end
    if v == nil then return "" end
    return tostring(v)
  end
  local content = ""
  if sel.r > 0 and rows[sel.r] and cols[sel.c] then
    local cdef = cols[sel.c]
    content = cell_text(rows[sel.r], cdef)
    if cdef[1] == "best" and tab == 1 then content = "=MIN(" .. txt.t("sheet.lapsref", "LAPS") .. "!" .. sel.r + 1 .. ":" .. sel.r + 1 .. ")" end
    if cdef[1] == "gap" and sel.r > 1 then content = content .. "   (" .. txt.t("sheet.toleader", "to the leader") .. ")" end
  end
  local fx0 = bx + st.px(92)
  st.sunken(fx0, by, x + w - st.px(8) - fx0, st.px(22))
  st.textv(st.f.mono, st.fs(12), fx0 + st.px(6), by, x + w - st.px(20) - fx0, st.px(22), content, C.ink)
  -- the grid
  local gy = y + fbh
  local tabs_h = st.px(26)
  local gh = h - fbh - tabs_h
  local rnw = st.px(36)
  local cw = w - rnw - st.px(10)
  local total = 0
  for _, cdef in ipairs(cols) do total = total + cdef[3] end
  local xs = {}
  local cx = x + rnw
  for i, cdef in ipairs(cols) do
    xs[i] = cx
    cx = cx + cw * cdef[3] / total
  end
  xs[#cols + 1] = cx
  -- the letters' row
  local hh = math.floor(rh * 0.85)
  gfx.gradient(x, gy, w, hh, C.bar1, C.bar2)
  gfx.rect(x, gy + hh - 1, w, 1, C.frame)
  if corner then
    -- the page's hidden button: the sheet's corner (its "select all"), a press that does what the game's does: nothing
    W.zone(corner, x, gy, rnw, hh, win, { focusable = false })
  end
  st.tri("down", x + rnw - st.px(12), gy + hh - st.px(12), st.px(10), C.ink5)
  for i = 1, #cols do
    st.textv(st.f.regular, st.fs(12), xs[i], gy, xs[i + 1] - xs[i], hh, col_name(i), C.ink2, "center")
    gfx.rect(xs[i + 1] - 1, gy + 2, 1, hh - 4, C.sep)
  end
  gfx.rect(x + rnw - 1, gy, 1, gh, C.sep)
  local ry = gy + hh
  local function rownum(n, yy, hl)
    gfx.rect(x, yy, rnw - 1, rh, hl and "#D6DDE6" or C.sheet_head)
    st.textv(st.f.regular, st.fs(12), x, yy, rnw - 2, rh, tostring(n), C.ink2, "center")
  end
  -- row 1: the columns' titles
  rownum(1, ry)
  for i, cdef in ipairs(cols) do
    st.textv(st.f.bold, fs, xs[i] + st.px(6), ry, xs[i + 1] - xs[i] - st.px(10), rh, cdef[2], C.ink,
      (cdef[4] == "r" or cdef[4] == "t" or cdef[4] == "s" or cdef[4] == "lap") and "right" or "left")
  end
  gfx.rect(x + rnw, ry + rh - 1, w - rnw, 1, C.grid2)
  ry = ry + rh
  local n = math.max(0, math.floor((gy + gh - ry) / rh))
  -- the rows shown: the grid's place in them (the wheel scrolls it), the watched car (else yours) brought into view
  -- when it changes
  local keep = nil
  for i, r in ipairs(rows) do
    if r.watched or (r.player and not keep) then keep = i end
  end
  local first
  if grid then
    first = ui.first(grid.id, math.max(1, n), keep)
  else
    if keep and keep ~= own.kept then
      if keep < own.first then own.first = keep elseif keep >= own.first + n then own.first = keep - n + 1 end
    end
    own.kept = keep
    first = own.first
  end
  first = math.max(1, math.min(first, #rows - n + 1))
  own.first = first
  local top = ry
  for i = first, math.min(#rows, first + n - 1) do
    local r = rows[i]
    local yy = ry + (i - first) * rh
    rownum(i + 1, yy, sel.r == i)
    if r.player then gfx.rect(x + rnw, yy, w - rnw, rh, C.me_bg) end
    for j, cdef in ipairs(cols) do
      local t = cell_text(r, cdef)
      local fg = C.ink
      local cx0, cw0 = xs[j], xs[j + 1] - xs[j]
      if cdef[1] == "best" and r.session_best then
        gfx.rect(cx0, yy, cw0, rh - 1, C.best_bg)
        fg = C.best_fg
      elseif cdef[1] == "best" and r.player and r.best and r.best > 0 then
        gfx.rect(cx0, yy, cw0, rh - 1, C.pb_bg)
        fg = C.pb_fg
      elseif cdef[1] == "pits" and r.in_pits then
        gfx.rect(cx0, yy, cw0, rh - 1, "#FFF2C8")
        fg = C.warn
      end
      if sel.r == i and sel.c == j then st.frame(cx0, yy, cw0, rh, C.link, 2) end
      local right = cdef[4] == "r" or cdef[4] == "t" or cdef[4] == "s" or cdef[4] == "lap"
      st.textv((cdef[1] == "name") and (r.player and st.f.semi or st.f.regular) or st.f.mono, fs, cx0 + st.px(6), yy,
        cw0 - st.px(12), rh, t, fg, right and "right" or (cdef[4] == "c" and "center" or "left"))
    end
    if r.player then st.frame(x + rnw, yy, w - rnw, rh, C.me_line, 2) end
    gfx.rect(x + rnw, yy + rh - 1, w - rnw, 1, C.grid)
    if r.watched then
      icons.draw("camera", x + st.px(2), yy + (rh - st.px(14)) / 2, st.px(14), C.blue, math.max(1, st.u * 1.2))
    end
  end
  for j = 1, #cols do gfx.rect(xs[j + 1] - 1, top - rh, 1, gy + gh - top + rh, C.grid) end
  if #rows == 0 then
    st.textv(st.f.regular, fs, x + rnw + st.px(8), ry, w - rnw - st.px(16), rh, txt.t("sheet.empty", "(the session's cars come here)"), C.ink5)
  end
  -- the rows take the pointer: a cell selected, its car watched (the game's grid when the page has it)
  local extra = { x = x + rnw, y = top, w = w - rnw, h = gy + gh - top, vertical = true,
    click = function(fx, fy, ev)
      local yy = ev and ev.y or (top + rh / 2)
      local xx = ev and ev.x or (x + rnw + 1)
      local i = first + math.floor((yy - top) / rh)
      if i < first or i > #rows then return end
      sel.r = i
      for j = 1, #cols do if xx >= xs[j] and xx < xs[j + 1] then sel.c = j end end
      if grid then ui.select(grid.id, i) else game.watch(rows[i].pos) end
    end,
    wheel = function(dir) if grid then ui.scroll(grid.id, -dir) else own.first = math.max(1, own.first - dir) end end,
    adjust = function(dir)
      if #rows == 0 then return end
      sel.r = math.max(1, math.min(#rows, sel.r + dir))
      if sel.c == 0 then sel.c = 2 end
      if grid then ui.select(grid.id, sel.r) else game.watch(rows[sel.r].pos) end
    end }
  if grid and grid.state ~= "disabled" then
    W.zone(grid, extra.x, extra.y, extra.w, extra.h, win, extra)
  else
    extra.key, extra.win = "sheet:grid", win
    hot.add(extra)
  end
  -- the tabs
  local ty = y + h - tabs_h
  gfx.rect(x, ty, w, tabs_h, C.win)
  gfx.rect(x, ty, w, 1, C.sep)
  local names = { txt.t("sheet.tab1", "Race"), txt.t("sheet.tab2", "Laps"), txt.t("sheet.tab3", "Sectors") }
  local tx = x + st.px(8)
  for i, nm in ipairs(names) do
    local tw = st.tw(st.f.regular, st.fs(12), nm) + st.px(24)
    local on = tab == i
    local key = "sheet:tab" .. i
    gfx.rect(tx, ty, tw, tabs_h - st.px(3), on and C.paper or C.bar2)
    st.frame(tx, ty - 1, tw, tabs_h - st.px(2), on and C.frame or C.sep)
    if on then gfx.rect(tx + 1, ty - 1, tw - 2, 2, C.paper) end
    st.textv(on and st.f.semi or st.f.regular, st.fs(12), tx, ty, tw, tabs_h - st.px(3), nm, C.ink, "center")
    if hot.focus == key then st.frame(tx + 2, ty + 2, tw - 4, tabs_h - st.px(7), C.focus) end
    hot.add({ key = key, x = tx, y = ty, w = tw, h = tabs_h, win = win, click = function() tab = i end })
    tx = tx + tw + st.px(2)
  end
end

return sheet
