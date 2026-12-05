-- The track map: an image viewer showing the circuit seen from above (game.map: its path from the AIW, its pit lane)
-- and the cars where they are now, their positions written beside them, the player's in the selection's blue. A press on
-- a car watches it (game.watch).
local st = require("style")
local hot = require("hot")
local txt = require("txt")
local map = { icon = "track", icon_bg = "#3F7F3F", tint = "gray", bg = "#FFFFFF", desk_icon = true }

function map.title(ctx)
  local tr = game.track()
  return (tr and tr.name ~= "" and tr.name or txt.t("map.file", "circuit")) .. ".map — " .. txt.t("map.app", "Image viewer")
end
function map.short() return txt.t("page.trackmap", "Track map") end
function map.task() return txt.t("page.trackmap", "Track map") end

function map.draw(ctx, win, x, y, w, h, active)
  local C = st.c
  gfx.rect(x, y, w, h, C.win)
  local pad = st.px(8)
  local bx, by, bw, bh = x + pad, y + pad, w - 2 * pad, h - 2 * pad
  st.sunken(bx, by, bw, bh, C.paper)
  local m = game.map and ctx.session and game.map() or nil
  if not m or not m.path or #m.path < 2 then
    st.textv(st.f.regular, st.fs(13), bx, by, bw, bh, txt.t("map.none", "(the circuit's map shows during a session)"), C.ink5, "center")
    return
  end
  -- the map's box kept in proportion, a margin around
  local mw, mh = m.w or 1, m.h or 1
  local k = math.min((bw - st.px(40)) / mw, (bh - st.px(40)) / mh)
  local ox, oy = bx + (bw - mw * k) / 2, by + (bh - mh * k) / 2
  -- (the path's and the pit lane's points are pairs {x, y}; the cars' and the sectors' have named fields)
  local function P(p) return ox + (p.x or p[1] or 0) * k, oy + (p.y or p[2] or 0) * k end
  -- the grid of the paper
  local step = st.px(40)
  for gx = bx + step, bx + bw - 1, step do gfx.rect(gx, by + 1, 1, bh - 2, "#EEF2F6") end
  for gy = by + step, by + bh - 1, step do gfx.rect(bx + 1, gy, bw - 2, 1, "#EEF2F6") end
  -- the pit lane, then the track (its kerb in grey under its tarmac)
  local tw = math.max(3, st.px(7))
  if m.pit and #m.pit > 1 then
    for i = 2, #m.pit do
      local x0, y0 = P(m.pit[i - 1])
      local x1, y1 = P(m.pit[i])
      if i % 2 == 0 then gfx.line(x0, y0, x1, y1, math.max(2, tw * 0.4), "#9AA7B6") end
    end
  end
  local n = #m.path
  for pass = 1, 2 do
    local width = pass == 1 and tw + st.px(4) or tw
    local col = pass == 1 and "#8D9AA8" or C.title_a1
    for i = 1, n do
      local a, b = m.path[i], m.path[i % n + 1]
      local x0, y0 = P(a)
      local x1, y1 = P(b)
      gfx.line(x0, y0, x1, y1, width, col)
    end
  end
  -- the start line
  local sx, sy = P(m.path[1])
  gfx.rect(sx - tw, sy - tw, tw * 2, tw * 2, "#FFFFFF")
  st.frame(sx - tw, sy - tw, tw * 2, tw * 2, C.ink)
  -- the sectors' starts: a mark and their names
  for _, sec in ipairs(m.sectors or {}) do
    if (sec.sector or 0) > 1 then
      local qx, qy = P(sec)
      gfx.rect(qx - tw * 0.6, qy - tw * 0.6, tw * 1.2, tw * 1.2, C.best_fg)
      gfx.text(st.f.bold, st.fs(11), qx + tw, qy - tw * 2, "S" .. sec.sector, C.best_fg)
    end
  end
  -- the cars: a dot each, its position; the player's in blue, a car in the pits faded
  local r = math.max(4, st.px(8))
  local fs = st.fs(11)
  for _, c in ipairs(m.cars or {}) do
    local cx, cy = P(c)
    local col = c.player and C.sel or (c.in_pits and "#B0B8C0" or C.warn)
    st.circle(cx, cy, r + 1, "#FFFFFF", 14)
    st.circle(cx, cy, r, col, 14)
    gfx.text(st.f.bold, fs, cx - r * 2, cy - st.lh(st.f.bold, fs) / 2, tostring(c.pos), "#FFFFFF", "center", r * 4)
    hot.add({ key = "map:car" .. c.pos, x = cx - r - 2, y = cy - r - 2, w = 2 * r + 4, h = 2 * r + 4, win = win,
      click = function() game.watch(c.pos) end, tip = tostring(c.pos) })
  end
  -- the scale: the metres of a bar
  if m.metres and m.metres > 0 then
    local metres = 100
    local len = metres / m.metres * k
    while len < st.px(40) do metres = metres * 2 len = len * 2 end
    local lx, ly = bx + st.px(12), by + bh - st.px(16)
    gfx.rect(lx, ly, len, math.max(2, st.px(3)), C.ink)
    st.text(st.f.mono, st.fs(11), lx + len + st.px(6), ly - st.px(8), st.px(80), metres .. " m", C.ink2)
  end
end

return map
