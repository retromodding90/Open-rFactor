-- The race's results (POST RACE MONITOR) as a spreadsheet, "results.tab", where the game draws its grid of the results;
-- the rest of the page (its view, its chat, ACCEPT) in the generic layout around it. The rows are the session's final
-- order (game.standings), else the lines the page's grid writes.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local generic = require("generic")
local results = {}

local function is_grid(c)
  return c.kind == "APP_UNIQUE_SELBOX_POSTRACEGRID"
end

function results.title(ctx)
  return txt.t("results.file", "results.tab") .. " — " .. txt.t("page.results", "Results")
end

local function sheet(ctx, x, y, w, h, gridc)
  local C = st.c
  st.sunken(x, y, w, h, C.paper)
  local fs = st.fs(13)
  local rh = math.floor(st.lh(st.f.regular, fs) + st.px(6))
  local cols = { { txt.t("sheet.pos", "Pos"), 0.07, "r" }, { txt.t("sheet.driver", "Driver"), 0.3 }, { txt.t("results.team", "Team"), 0.25 },
    { txt.t("sheet.laps", "Laps"), 0.08, "r" }, { txt.t("sheet.best", "Best"), 0.15, "r" }, { txt.t("sheet.gap", "Gap"), 0.15, "r" } }
  local rows = {}
  for _, s in ipairs(ctx.standings or {}) do
    local gap = s.pos == 1 and "" or (s.laps_down and s.laps_down > 0 and ("+" .. s.laps_down .. " " .. txt.t("sheet.lapsdown", "L")))
      or (s.gap and s.gap > 0 and string.format("+%.3f", s.gap) or "")
    rows[#rows + 1] = { tostring(s.pos), s.name, s.team or "", tostring(s.laps or ""), s.best and s.best > 0 and game.laptime(s.best) or "—", gap, me = s.player }
  end
  if #rows == 0 and gridc then
    for _, t in ipairs(gridc.texts or {}) do rows[#rows + 1] = { "", t } end
  end
  local rnw = st.px(30)
  local xs = { x + rnw }
  local cw = w - rnw - st.px(6)
  for i, c in ipairs(cols) do xs[i + 1] = xs[i] + cw * c[2] end
  gfx.gradient(x + 1, y + 1, w - 2, rh, C.bar1, C.bar2)
  gfx.rect(x + 1, y + rh, w - 2, 1, C.frame)
  for i, c in ipairs(cols) do
    st.textv(st.f.bold, fs, xs[i] + st.px(4), y + 1, xs[i + 1] - xs[i] - st.px(8), rh, c[1], C.ink, c[3] == "r" and "right" or "left")
    gfx.rect(xs[i + 1] - 1, y + 2, 1, h - 4, C.grid)
  end
  local ry = y + rh + 1
  for n, r in ipairs(rows) do
    if ry + rh > y + h then break end
    gfx.rect(x + 1, ry, rnw - 2, rh, C.sheet_head)
    st.textv(st.f.regular, st.fs(12), x + 1, ry, rnw - 2, rh, tostring(n + 1), C.ink2, "center")
    if r.me then gfx.rect(x + rnw, ry, w - rnw - 1, rh, C.me_bg) end
    if n == 1 and #(ctx.standings or {}) > 0 then gfx.rect(xs[5], ry, xs[6] - xs[5], rh - 1, "#FFF2C8") end
    for i = 1, #cols do
      if r[i] then
        st.textv(i == 2 and (r.me and st.f.semi or st.f.regular) or st.f.mono, fs, xs[i] + st.px(4), ry, xs[i + 1] - xs[i] - st.px(8), rh, r[i], C.ink,
          cols[i][3] == "r" and "right" or "left")
      end
    end
    if r.me then st.frame(x + rnw, ry, w - rnw - 1, rh, C.me_line, 2) end
    gfx.rect(x + 1, ry + rh - 1, w - 2, 1, C.grid)
    ry = ry + rh
  end
end

function results.draw(ctx, win, x, y, w, h)
  local page = ctx.page
  local gridc
  for _, c in ipairs(page.controls) do
    if is_grid(c) then gridc = c end
  end
  local _, box = generic.content(page)
  local a = generic.draw(page, x, y, w, h, win, { box = box, filter = function(c)
    if is_grid(c) then return false end
    -- the grid's own column titles (the sheet writes its own)
    if gridc and c.type == "text" and c.y >= gridc.y - 22 and c.y < gridc.y then return false end
    return true
  end })
  if gridc then
    sheet(ctx, a.x + gridc.x * a.k, a.y + (gridc.y - 22) * a.k, gridc.w * a.k, (gridc.h + 22) * a.k, gridc)
  end
  return true
end

function results.register(L)
  L["POST RACE MONITOR"] = results
end

return results
