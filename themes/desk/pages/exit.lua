-- EXIT GAME as a desktop's "shut down" box in the page's window: the question, the game's EXIT button (on this page it
-- quits), the way back, and the credits' button of the page.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local icons = require("icons")
local exit = {}

function exit.title(ctx)
  return txt.t("exit.title", "Quit Open rFactor")
end

function exit.draw(ctx, win, bx0, by0, bw0, bh0)
  local C = st.c
  local page = ctx.page
  -- the credits the game scrolls (APP_ANIMATION_CREDITS' lines), as a text file read in a viewer under the box
  local credits
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_ANIMATION_CREDITS" and c.lines and #c.lines > 0 then credits = c end
  end
  -- the box, centred in the page's body (above the credits when there are some)
  local w, h = math.min(bw0 - st.px(40), st.px(580)), math.min(bh0 - st.px(40), st.px(280))
  local x, y = math.floor(bx0 + (bw0 - w) / 2), math.floor(by0 + (bh0 - h) / 2)
  if credits and bh0 - h > st.px(200) then
    y = math.floor(by0 + st.px(20))
    local cy = y + h + st.px(16)
    local ch = by0 + bh0 - st.px(16) - cy
    st.sunken(x, cy, w, ch, C.paper)
    st.push_clip(x + 2, cy + 2, w - 4, ch - 4)
    local fs = st.fs(13)
    local lh = math.floor(st.lh(st.f.regular, fs) * 1.25)
    local total = #credits.lines * lh + ch
    local off = (sys.time() * st.px(24)) % total
    local ly = cy + ch - off
    for _, l in ipairs(credits.lines) do
      if ly > cy - lh and ly < cy + ch then
        if l.kind == "picture" and l.picture then
          local pw, ph = l.w or 64, l.h or 32
          local k = math.min(1, (w - st.px(20)) / pw, lh * 3 / ph)
          gfx.game_image(l.picture, x + (w - pw * k) / 2, ly, pw * k, ph * k)
        else
          local f = (l.kind == "title" and st.f.bold) or (l.kind == "subtitle" and st.f.semi) or st.f.regular
          st.text(f, fs, x + st.px(10), ly, w - st.px(20), l.text or "", l.kind == "text" and C.ink2 or C.ink, "center")
        end
      end
      ly = ly + (l.kind == "picture" and lh * 3 or lh)
    end
    st.pop_clip()
  end
  st.sunken(x - 1, y - 1, w + 2, h + 2, C.win)
  gfx.gradient(x, y, w, st.px(6), "#B81E1E", "#F07070", false)
  local pad = st.px(20)
  local isz = st.px(48)
  st.circle(x + pad + isz / 2, y + pad + isz / 2, isz / 2, "#B81E1E", 24)
  icons.draw("power", x + pad + isz * 0.15, y + pad + isz * 0.15, isz * 0.7, "#FFFFFF", math.max(2, st.u * 3))
  local tx = x + pad + isz + st.px(18)
  local tw = x + w - pad - tx
  local fs = st.fs(15)
  local ty = y + pad
  for _, l in ipairs(st.wrap(st.f.semi, fs, txt.t("exit.ask", "Do you want to leave the game?"), tw)) do
    gfx.text(st.f.semi, fs, tx, ty, l, C.ink)
    ty = ty + st.lh(st.f.semi, fs)
  end
  ty = ty + st.px(6)
  for _, l in ipairs(st.wrap(st.f.regular, st.fs(13), txt.t("exit.say", "Your profile and your settings are kept, as the game keeps them."), tw)) do
    gfx.text(st.f.regular, st.fs(13), tx, ty, l, C.ink2)
    ty = ty + st.lh(st.f.regular, st.fs(13))
  end
  -- the page's own buttons (its credits), then the way back and the game's EXIT (the default)
  local bh = st.px(30)
  local by = y + h - bh - st.px(14)
  gfx.rect(x, by - st.px(12), w, 1, C.sep)
  local bfs = st.fs(14)
  local right = x + w - st.px(14)
  local ex = ctx.lw.exit
  if ex then
    local label = txt.t("exit.quit", "Quit")
    local bw = math.max(st.px(110), W.bw(label, bfs, nil, true))
    right = right - bw
    W.button(ex, right, by, bw, bh, win, { default = true, label = label, size = bfs })
    right = right - st.px(8)
  end
  local back = txt.tr("Cancel")
  local bw = math.max(st.px(110), W.bw(back, bfs))
  right = right - bw
  W.tbutton("exit:back", back, right, by, bw, bh, win, function() ui.back() end, { size = bfs })
  local bx = x + st.px(14)
  for _, c in ipairs(page.controls) do
    if c.type == "button" and not c.layer and c.state ~= "disabled" then
      local label = txt.label(W.label_of(c))
      local cw = math.min(W.bw(label, st.fs(12)), right - bx - st.px(8))
      W.button(c, bx, by, cw, bh, win, { label = label, size = st.fs(12) })
      bx = bx + cw + st.px(6)
    end
  end
  return true
end

function exit.register(L)
  L["EXIT GAME"] = exit
end

return exit
