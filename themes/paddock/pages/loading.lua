-- Paddock's loading screen: the broadcast's "up next" slate over the track's loading picture, its progress in the
-- accent.
local L = {}

function L.draw(st, B, scr, f)
  local C, F = st.color, st.font
  local function px(v) return st.px(v) end
  local function sz(v) return st.sz(v) end
  gfx.rect(0, 0, scr.w, scr.h, C.dark)
  gfx.loading_picture(0, 0, scr.w, scr.h, "cover")
  gfx.gradient(0, scr.h * 0.35, scr.w, scr.h * 0.65, "#0F172A00", "#0F172AF2", true)
  local safe = scr.safe
  local pad = sz(scr.class == "stacked" and 20 or 56)
  local x, w = safe.x + pad, safe.w - 2 * pad
  -- the slate: a white card at the bottom left, the accent's bar
  local track = game.track() or {}
  local series = game.series() or {}
  local ts = px(40)
  local cw = math.min(w, math.max(sz(520), gfx.measure(F.display, ts, track.name or "") + sz(64)))
  local ch = sz(150)
  local cy = scr.h - pad - ch - sz(40)
  st.round(x, cy, cw, ch, sz(14), C.surface)
  gfx.rect(x, cy, sz(8), ch, C.accent)
  local tag = lang.upper(lang.t("up_next", "Up next"))
  local tgs = px(13)
  local tw = gfx.measure(F.bold, tgs, tag) + sz(24)
  st.round(x + sz(28), cy + sz(20), tw, sz(26), sz(5), C.live)
  st.text_in(F.bold, tgs, x + sz(28), cy + sz(20), tw, sz(26), tag, C.on_dark, "center")
  gfx.text(F.display, ts, x + sz(28), cy + sz(52), gfx.fit(F.display, ts, track.name or "", cw - sz(56)), C.ink)
  gfx.text(F.medium, px(15), x + sz(28), cy + sz(52) + st.lh(F.display, ts), gfx.fit(F.medium, px(15), series.name or "", cw - sz(56)), C.muted)
  -- the progress
  local by = scr.h - pad - sz(14)
  st.round(x, by, w, sz(8), sz(4), "#FFFFFF33")
  st.round(x, by, math.max(sz(8), w * f), sz(8), sz(4), C.accent)
  local pct = string.format("%d %%", math.floor(f * 100 + 0.5))
  st.text_in(F.bold, px(14), x + w - sz(80), by - sz(30), sz(80), sz(24), pct, C.on_dark, "right")
  st.text_in(F.semi, px(14), x, by - sz(30), w - sz(90), sz(24), lang.t("loading", "Loading"), C.on_dark2)
end

return L
