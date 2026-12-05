-- Paddock's REPLAY_FULLSCREEN: the replay's picture alone, the whole screen, with the broadcast's REPLAY bug.
local R = {}

local st, C, F, W, B
local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

function R.init(style, widgets, broadcast)
  st, W, B = style, widgets, broadcast
  C, F = style.color, style.font
end

function R.draw(page, body, consumed)
  local scr = sys.screen()
  gfx.rect(0, 0, scr.w, scr.h, "#000000")
  for _, c in ipairs(page.controls) do
    if c.type == "view" then
      gfx.view(0, 0, scr.w, scr.h)
      consumed[c.id] = true
    end
  end
  local word = lang.upper(lang.t("replay", "Replay"))
  local ls = px(13)
  local lw = gfx.measure(F.bold, ls, word) + sz(30)
  local safe = scr.safe
  st.round(safe.x + safe.w - lw - sz(24), sz(24), lw, sz(28), sz(6), gfx.alpha(C.dark, 0.85))
  st.circle(safe.x + safe.w - lw - sz(24) + sz(13), sz(24) + sz(14), sz(4), C.slow)
  st.text_in(F.bold, ls, safe.x + safe.w - lw - sz(24) + sz(22), sz(24), lw - sz(26), sz(28), word, C.on_dark)
end

return R
