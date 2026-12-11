-- Timing Board's dialogs: the game's boxes (the POPUPS layer's pages: confirmations, names to type, messages, the
-- progress bar) and the port's "Files to download" box, as the board's cards over the page they were opened from. A
-- short box (a message, a field, its answers) gets the card's own layout: its title bar in the accent, its text, its
-- field, its buttons on the right; a larger one keeps its widgets' places, zoomed onto the card.
local dialog = {}

local st, W, generic, chrome, C, F
local scr

function dialog.init(style, widgets, gen, chr)
  st, W, generic, chrome = style, widgets, gen, chr
  C, F = style.color, style.font
end

function dialog.resize(screen)
  scr = screen
end

-- The card: the dark veil, the panel, its title bar. Returns the inner rectangle.
local function card(x, y, w, h, title)
  gfx.rect(0, 0, scr.w, scr.h, "#000000B8")
  gfx.rect(x, y, w, h, C.panel)
  st.frame(x, y, w, h, C.line2)
  local th = st.px(40)
  gfx.rect(x, y, w, th, C.accent)
  local fs = st.fs(18)
  st.text_mid(F.head, st.fit_size(F.head, fs, title, w - st.px(40)), x + st.px(20), y, w - st.px(40), th, title, C.ink)
  return x + st.px(24), y + th + st.px(20), w - st.px(48), h - th - st.px(40)
end

-- The words of a text widget.
local function text_of(c)
  return W.label_of(c)
end

-- A text wrapped in w; returns the height used (draw false: only measures).
local function wrap(font, size, x, y, w, text, color, draw)
  local lh = st.line_h(font, size)
  local cy = y
  for para in (text .. "\n"):gmatch("(.-)\n") do
    local line = ""
    for word in para:gmatch("%S+") do
      local try = line == "" and word or (line .. " " .. word)
      if gfx.measure(font, size, try) > w and line ~= "" then
        if draw then gfx.text(font, size, x, cy, line, color) end
        cy = cy + lh
        line = word
      else
        line = try
      end
    end
    if draw then gfx.text(font, size, x, cy, line, color) end
    cy = cy + lh
  end
  return cy - y
end

-- What the page holds, by kind.
local function sort(page)
  local s = { texts = {}, buttons = {}, boxes = {}, lists = {}, values = {}, other = {} }
  for _, c in ipairs(page.controls) do
    if not c.layer then
      local t = c.type
      if t == "text" then
        if text_of(c) ~= "" and not c.kind:find("GAMEMESSAGE") then s.texts[#s.texts + 1] = c end
      elseif t == "button" or t == "toggle" then s.buttons[#s.buttons + 1] = c
      elseif t == "textbox" then s.boxes[#s.boxes + 1] = c
      elseif t == "list" then s.lists[#s.lists + 1] = c
      elseif t == "spinner" or t == "slider" or t == "check" then s.values[#s.values + 1] = c
      elseif t ~= "picture" then s.other[#s.other + 1] = c
      end
    end
  end
  return s
end

-- The answer a button gives: the accent for the one that goes on (the page's EnterTarget, or the first of two).
local function primary_of(page, buttons)
  for _, b in ipairs(buttons) do
    if page.enter ~= "" and (b.name == page.enter or b.kind == page.enter) then return b end
  end
  if #buttons >= 1 then return buttons[1] end
end

-- A short box: its own layout.
local function simple(page, s, title)
  local cw = math.min(scr.safe.w - st.px(80), st.px(760))
  local fs = st.fs(16)
  local inner = cw - st.px(48)
  local th = 0
  local msgs = {}
  for i, c in ipairs(s.texts) do
    msgs[#msgs + 1] = text_of(c)
  end
  local msg = table.concat(msgs, "\n")
  th = wrap(F.sans, fs, 0, 0, inner, msg, nil, false)
  local fh = st.px(44)
  local lh = st.px(220)
  local body = th + #s.boxes * (fh + st.px(12)) + #s.lists * (lh + st.px(12)) + #s.values * (st.px(40) + st.px(8))
  local ch = st.px(40) + st.px(20) + body + st.px(24) + st.px(48) + st.px(24)
  ch = math.min(ch, scr.h - st.px(40))
  local cx = scr.safe.x + (scr.safe.w - cw) / 2
  local cy = (scr.h - ch) / 2
  local ix, iy, iw = card(cx, cy, cw, ch, title)
  local y = iy
  y = y + wrap(F.sans, fs, ix, y, iw, msg, C.text, true)
  for _, c in ipairs(s.boxes) do
    y = y + st.px(6)
    W.textbox(c, ix, y, iw, fh, { size = 16 })
    W.focus_first(c.id)
    y = y + fh + st.px(6)
  end
  for _, c in ipairs(s.lists) do
    W.list(c, ix, y + st.px(6), iw, lh, { size = 14 })
    y = y + lh + st.px(12)
  end
  for _, c in ipairs(s.values) do
    local lw = iw * 0.45
    st.text_mid(F.mono, st.fs(13), ix, y, lw, st.px(40), lang.upper(c.caption or ""), C.muted)
    W.any(c, ix + lw, y + st.px(4), iw - lw, st.px(32), { size = 14, caption = false })
    y = y + st.px(48)
  end
  -- the answers, on the right
  local bh = st.px(48)
  local by = cy + ch - st.px(24) - bh
  local prim = primary_of(page, s.buttons)
  local bx = ix + iw
  for i = #s.buttons, 1, -1 do
    local b = s.buttons[i]
    local label = lang.upper(text_of(b))
    if label == "" then label = "OK" end
    local bw = math.max(st.px(140), gfx.measure(F.head, st.fs(18), label) + st.px(40))
    bx = bx - bw
    W.button(b, bx, by, bw, bh, { primary = b == prim, big = true, size = 18, label = label })
    if b == prim then W.focus_first(b.id) end
    bx = bx - st.px(12)
  end
  for _, c in ipairs(s.other) do
    -- (a view or a picture of the box: nothing to press)
    local _ = c
  end
end

-- A larger box: its widgets' places, zoomed onto the card.
local function zoomed(page, title)
  local x0, y0, x1, y1 = 800, 600, 0, 0
  for _, c in ipairs(page.controls) do
    if not c.layer and c.type ~= "picture" and c.w > 0 and c.h > 0 then
      x0, y0 = math.min(x0, c.x), math.min(y0, c.y)
      x1, y1 = math.max(x1, c.x + c.w), math.max(y1, c.y + c.h)
    end
  end
  if x1 <= x0 then x0, y0, x1, y1 = 100, 100, 700, 500 end
  local m = 12
  x0, y0, x1, y1 = math.max(0, x0 - m), math.max(0, y0 - m), math.min(800, x1 + m), math.min(600, y1 + m)
  local maxw, maxh = scr.safe.w - st.px(60), scr.h - st.px(60) - st.px(40)
  -- as large as the page's own scale on this screen, a little more for a small box, never more than the room
  local page_k = math.min(scr.safe.w / 800, scr.h / 600)
  local k = math.min(maxw / (x1 - x0), maxh / (y1 - y0), 1.15 * page_k)
  local cw, ch = (x1 - x0) * k, (y1 - y0) * k + st.px(40)
  local cx = scr.safe.x + (scr.safe.w - cw) / 2
  local cy = (scr.h - ch) / 2
  card(cx, cy, cw, ch, title)
  local a = { x = cx - x0 * k, y = cy + st.px(40) - y0 * k, k = k }
  generic.draw_page(page, a, false)
end

-- A dialog page (page.modal) over the page under it.
function dialog.draw(page)
  local s = sort(page)
  local title = lang.upper(chrome.title_of(page))
  local small = #s.buttons <= 3 and #s.boxes <= 3 and #s.lists <= 2 and #s.values <= 3 and #s.other <= 1 and #s.texts <= 4
  if small then simple(page, s, title) else zoomed(page, title) end
end

-- The port's box of the files a multiplayer server asks for (ui.download): its text and its two answers.
function dialog.download()
  local d = ui.download()
  if not d then return false end
  local cw = math.min(scr.safe.w - st.px(80), st.px(820))
  local fs = st.fs(15)
  local inner = cw - st.px(48)
  local th = math.min(wrap(F.mono, fs, 0, 0, inner, d.text, nil, false), scr.h * 0.6)
  local ch = st.px(40) + st.px(20) + th + st.px(24) + st.px(48) + st.px(24)
  local cx = scr.safe.x + (scr.safe.w - cw) / 2
  local cy = (scr.h - ch) / 2
  local ix, iy, iw = card(cx, cy, cw, ch, lang.upper(lang.t("dl.title", "Files to download")))
  gfx.clip(ix, iy, iw, th)
  wrap(F.mono, fs, ix, iy, iw, d.text, C.text, true)
  gfx.unclip()
  local bh = st.px(48)
  local by = cy + ch - st.px(24) - bh
  local bx = ix + iw
  local answers = {}
  if d.no ~= "" then answers[#answers + 1] = { d.no, false } end
  if d.yes ~= "" then answers[#answers + 1] = { d.yes, true } end
  for _, a in ipairs(answers) do
    local label = lang.upper(lang.tr(a[1]))
    local bw = math.max(st.px(160), gfx.measure(F.head, st.fs(18), label) + st.px(40))
    bx = bx - bw
    W.own_button(a[2] and "dl.yes" or "dl.no", bx, by, bw, bh, label, function() ui.download_answer(a[2]) end, { primary = a[2], big = true, size = 18 })
    ui.region(a[2] and "dl:yes" or "dl:no", bx, by, bw, bh)
    bx = bx - st.px(12)
  end
  W.focus_first("dl.yes")
  return true
end

return dialog
