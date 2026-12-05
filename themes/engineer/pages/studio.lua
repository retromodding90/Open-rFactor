-- Engineer's replay studio (REPLAY STUDIO PAGE, its bookmarks, its maximized view): the replay's view large, its
-- transport as the station's buttons (to the start, backwards, slower, pause, slower forwards, play, faster, to the
-- end), the replay's readouts (the car watched, its speed, revs, gear, lap and sector times) as a data column, the
-- editing's buttons, and the timeline across the foot. Every button is the page's own (ui.press).
local M = {}
M.pages = { "REPLAY STUDIO PAGE", "RPLAY STUDIO 2", "REPLAY STUDIO MAXIMIZED" }
local st, kit, generic, C, F, px, fs
local scr

function M.init(env)
  st, kit, generic = env.style, env.kit, env.generic
  C, F, px, fs = st.color, st.font, st.px, st.fs
end

function M.resize(screen)
  scr = screen
end

-- The transport's buttons in the order of the game's row, with the glyph each draws.
local TRANSPORT = { "RF_TOSTART", "RF_RR", "RF_PLAYBACKWARD", "RF_SLOWBACK", "RF_PAUSE", "RF_SLOWFWD", "RF_PLAY", "RF_FF", "RF_TOEND" }

local function glyph(kind, x, y, s, col)
  local function tri(x0, dir, w)
    if dir > 0 then gfx.poly({ x0, y - s / 2, x0 + w, y, x0, y + s / 2 }, col)
    else gfx.poly({ x0 + w, y - s / 2, x0 + w, y + s / 2, x0, y }, col) end
  end
  local w = s * 0.8
  if kind == "RF_PLAY" then tri(x - w / 2, 1, w)
  elseif kind == "RF_PLAYBACKWARD" then tri(x - w / 2, -1, w)
  elseif kind == "RF_SLOWFWD" then tri(x - w / 3, 1, w * 0.6) gfx.rect(x - w / 2, y - s / 2, px(2), s, col)
  elseif kind == "RF_SLOWBACK" then tri(x - w / 3, -1, w * 0.6) gfx.rect(x + w / 2 - px(2), y - s / 2, px(2), s, col)
  elseif kind == "RF_FF" then tri(x - w * 0.6, 1, w * 0.6) tri(x, 1, w * 0.6)
  elseif kind == "RF_RR" then tri(x - w * 0.6, -1, w * 0.6) tri(x, -1, w * 0.6)
  elseif kind == "RF_PAUSE" then gfx.rect(x - s * 0.35, y - s / 2, s * 0.25, s, col) gfx.rect(x + s * 0.1, y - s / 2, s * 0.25, s, col)
  elseif kind == "RF_TOSTART" then gfx.rect(x - w * 0.65, y - s / 2, px(2), s, col) tri(x - w * 0.55, -1, w * 0.55) tri(x, -1, w * 0.55)
  elseif kind == "RF_TOEND" then tri(x - w * 0.55, 1, w * 0.55) tri(x, 1, w * 0.55) gfx.rect(x + w * 0.6, y - s / 2, px(2), s, col) end
end

function M.draw(page, body, under)
  local view, timelines, transport, info, buttons, texts = nil, {}, {}, {}, {}, {}
  local back = nil
  for _, c in ipairs(page.controls) do
    if not c.layer then
      local k = c.kind:gsub("^APP_BUTTON_", "")
      if c.type == "view" then view = c
      elseif c.type == "timeline" then timelines[#timelines + 1] = c
      elseif c.type == "button" and transport[k] == nil and (function() for _, t in ipairs(TRANSPORT) do if t == k then return true end end end)() then
        transport[k] = c
      elseif c.type == "text" and c.kind:find("^APP_TEXTVALUE_REPLAY") then info[#info + 1] = c
      elseif c.type == "button" and c.codes and c.codes[1] and c.y < 30 then back = c
      elseif c.type == "button" or c.type == "toggle" then
        if not generic.invisible(c) then buttons[#buttons + 1] = c end
      elseif c.type == "text" and kit.label_of(c) ~= "" then texts[#texts + 1] = c end
    end
  end
  local x0, y0, w0, h0 = body.x, body.y, body.w, body.h
  local g = px(14)
  local tl_h = #timelines > 0 and px(70) or 0
  local maximized = page.name == "REPLAY STUDIO MAXIMIZED"
  local side_w = (maximized or scr.class == "stacked") and 0 or math.max(px(230), math.min(px(320), w0 * 0.22))
  -- the way back (RETURN), the page's tabs (EDITING, BOOKMARKS)
  local th = px(34)
  local tx = x0
  if back then
    local l = kit.label_of(back)
    local bw = math.min(px(200), gfx.measure(F.semi, fs(13), l) + px(40))
    kit.button(back, tx, y0, bw, th, { label = "‹  " .. l, size = 13, font = F.semi })
    tx = tx + bw + px(16)
  end
  local top = y0 + th + g
  -- the readouts' column
  if side_w > 0 then
    st.panel(x0, top, side_w, h0 - (top - y0) - tl_h - g)
    local cy = top + px(14)
    table.sort(info, function(a, b) return a.y < b.y end)
    for _, c in ipairs(info) do
      local v = kit.label_of(c)
      if cy + px(40) > top + h0 - tl_h then break end
      local name = c.kind:gsub("^APP_TEXTVALUE_REPLAY", "")
      st.caption(x0 + px(14), cy, lang.t("studio." .. name:lower(), name), C.label, 10)
      gfx.text(F.mono_m, fs(14), x0 + px(14), cy + px(14), gfx.fit(F.mono_m, fs(14), v ~= "" and v or "—", side_w - px(28)), C.text)
      cy = cy + px(40)
    end
    for _, c in ipairs(texts) do
      if c.x < 180 and cy + px(24) < top + h0 - tl_h then
        gfx.text(F.body, fs(12), x0 + px(14), cy, gfx.fit(F.body, fs(12), kit.label_of(c), side_w - px(28)), C.muted)
        cy = cy + px(22)
      end
    end
  end
  -- the view, its transport and the time
  local vx = x0 + (side_w > 0 and side_w + g or 0)
  local vw = w0 - (vx - x0)
  local rows_h = px(48) + px(10) + (maximized and 0 or (px(40) + px(10)))
  local vh = math.min(vw * 9 / 16, h0 - (top - y0) - tl_h - g - rows_h)
  local vx2 = vx + (vw - vh * 16 / 9) / 2
  if view then
    st.rbox(vx2 - 1, top - 1, vh * 16 / 9 + 2, vh + 2, px(6), C.panel_line, "#000000")
    gfx.view(vx2, top, vh * 16 / 9, vh)
  end
  local ty = top + vh + px(10)
  local bs = px(44)
  local n = 0
  for _, k in ipairs(TRANSPORT) do if transport[k] then n = n + 1 end end
  local tx2 = vx + (vw - n * (bs + px(6))) / 2
  for _, k in ipairs(TRANSPORT) do
    local c = transport[k]
    if c then
      local key = kit.key_of(c)
      local prim = k == "RF_PLAY" or k == "RF_PAUSE"
      st.button(tx2, ty, bs, bs, "", { hot = kit.hot(key), focus = kit.focused(key), on = prim and kit.hot(key) })
      glyph(k, tx2 + bs / 2, ty + bs / 2, bs * 0.36, prim and C.accent or C.text)
      kit.hit({ key = key, x = tx2, y = ty, w = bs, h = bs, id = c.id, act = function() kit.press(c) end })
      tx2 = tx2 + bs + px(6)
    end
  end
  -- the replay's time (its text), at the transport's left
  for _, c in ipairs(texts) do
    if c.kind == "APP_TEXT_RF_REPLAYTIME" then
      gfx.text(F.mono_m, fs(14), vx, ty + (bs - st.line_h(F.mono_m, fs(14))) / 2, kit.label_of(c), C.text2)
    end
  end
  -- the editing's buttons (and the tabs, the saves): a row under the transport
  local by = ty + bs + px(10)
  local bx = vx
  local bh = px(36)
  for _, c in ipairs(buttons) do
    local l = generic.button_label(c)
    local bw = math.min(px(200), gfx.measure(F.medium, fs(13), l) + px(26))
    if bx + bw > vx + vw then
      bx = vx
      by = by + bh + px(8)
    end
    if by + bh <= y0 + h0 - tl_h - px(4) then
      kit.button(c, bx, by, bw, bh, { size = 13, label = l })
    else
      kit.button(c, vx + vw - px(4), y0 + h0 - tl_h - bh, px(4), bh, { size = 11, label = "" })
    end
    bx = bx + bw + px(8)
  end
  -- the timeline across the foot (the game's two: its strip and its pointer, one place)
  if #timelines > 0 then
    local tly = y0 + h0 - tl_h
    for i, c in ipairs(timelines) do
      if i == 1 then
        kit.timeline(c, x0, tly, w0, tl_h)
      else
        kit.hit({ key = kit.key_of(c), x = x0, y = tly, w = w0, h = tl_h, id = c.id, act = function(ev, fx, fy) ui.press(c.id, fx, fy) end })
      end
    end
  end
end

return M
