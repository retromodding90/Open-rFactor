-- The notes: the mock-up's "records.txt", a notepad of the profile's records by circuit (game.records), the best laps of
-- this run (the player's, as the monitor's order gives them) and the lines the player types while the notes are the
-- active window (kept for the run: a theme writes no file).
local st = require("style")
local txt = require("txt")
local notes = { icon = "note", icon_bg = "#6B7A8C", tint = "gray", bg = "#FFFFFF", desk_icon = true }

local records = {}   -- circuit -> {best, car}
local order = {}     -- circuits in the order met
local persist = require("persist")
local lines = nil    -- the player's lines (read from the theme's store at the first use)
local typing = ""

local function my_lines()
  if not lines then
    lines = {}
    for l in ((persist.get("notes") or "") .. "\n"):gmatch("(.-)\n") do
      if l ~= "" or #lines > 0 then lines[#lines + 1] = l end
    end
    while #lines > 0 and lines[#lines] == "" do lines[#lines] = nil end
  end
  return lines
end

function notes.title() return txt.t("notes.title", "records.txt — Notepad") end
function notes.short() return txt.t("notes.short", "Notes") end
function notes.task() return txt.t("notes.file", "records.txt") end

function notes.watch(ctx)
  if not ctx.session or not ctx.standings then return end
  local tr = game.track()
  local name = tr and tr.name or ""
  if name == "" then return end
  for _, s in ipairs(ctx.standings) do
    if s.player and s.best and s.best > 0 then
      local r = records[name]
      if not r then order[#order + 1] = name end
      if not r or s.best < r.best then
        local c = game.car()
        records[name] = { best = s.best, car = c and c.name or "" }
      end
    end
  end
end

-- A line "name ...... time" padded to a column.
local function padded(name, col)
  local n = utf8.len(name) or #name
  if n > col then return name end
  return name .. string.rep(" ", col - n)
end

function notes.draw(ctx, win, x, y, w, h, active)
  local C = st.c
  gfx.rect(x, y, w, h, C.paper)
  local fs = st.fs(13)
  local lh = math.floor(st.lh(st.f.mono, fs) * 1.25)
  local tx, ty = x + st.px(10), y + st.px(8)
  local function line(s, col)
    if ty + lh > y + h then return end
    st.text(st.f.mono, fs, tx, ty, w - st.px(20), s, col or C.ink)
    ty = ty + lh
  end
  -- the profile's records (game.records: its best lap on each circuit, every class), then this run's
  local recs = {}
  if game.records then
    for _, t in ipairs(game.records() or {}) do
      local best
      for _, r in ipairs(t.records or {}) do
        if r.best and r.best > 0 and (not best or r.best < best) then best = r.best end
      end
      if best then recs[#recs + 1] = { t.track, best } end
    end
  end
  local col = 0
  for _, r in ipairs(recs) do col = math.max(col, utf8.len(r[1]) or #r[1]) end
  for _, name in ipairs(order) do col = math.max(col, utf8.len(name) or #name) end
  col = math.min(col, 24)
  if #recs > 0 then
    line(txt.t("notes.profile", "Your records"), C.blue)
    for _, r in ipairs(recs) do line(padded(r[1], col) .. "  " .. game.laptime(r[2])) end
    ty = ty + lh * 0.4
  end
  line(txt.t("notes.records", "Best laps of this run"), C.blue)
  if #order == 0 then line(txt.t("notes.none", "(none yet: drive a lap)"), C.ink4) end
  for _, name in ipairs(order) do line(padded(name, col) .. "  " .. game.laptime(records[name].best)) end
  ty = ty + lh * 0.4
  line("-- " .. txt.t("notes.mine", "your notes:"), C.ink4)
  for _, l in ipairs(my_lines()) do line(l) end
  local cur = typing
  if active and math.floor(sys.time() * 2) % 2 == 0 then cur = cur .. "_" end
  line(cur)
  if not active and #my_lines() == 0 and typing == "" then
    line(txt.t("notes.hint", "(click here, then type)"), C.ink5)
  end
end

function notes.key(ev)
  if ev.key == "char" and ev.char then
    if #typing < 200 then typing = typing .. ev.char end
    return true
  end
  if ev.key == "backspace" then
    local n = utf8.len(typing)
    if n and n > 0 then typing = typing:sub(1, utf8.offset(typing, n) - 1) end
    return true
  end
  if ev.key == "enter" then
    local l = my_lines()
    l[#l + 1] = typing
    if #l > 40 then table.remove(l, 1) end
    typing = ""
    persist.set("notes", table.concat(l, "\n"))
    return true
  end
  return false
end

return notes
