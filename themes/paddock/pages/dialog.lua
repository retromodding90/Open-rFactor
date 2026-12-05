-- Paddock's dialogs (the pages of the POPUPS layer: confirmations, the boxes where a name is typed, the messages): a
-- white card in the middle of the dimmed page, its first text as its title, its other texts, text boxes, lists and
-- settings in rows, its buttons at the bottom (the one that goes on in the accent).
local D = {}

local st, C, F, W, B, chrome, studio
local function px(v) return st.px(v) end
local function sz(v) return st.sz(v) end

function D.init(style, widgets, broadcast, chrome_, studio_)
  st, W, B, chrome, studio = style, widgets, broadcast, chrome_, studio_
  C, F = style.color, style.font
end

local function trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

function D.draw(page, consumed)
  local scr = sys.screen()
  local safe = scr.safe
  -- a press anywhere that the game takes as "back" (the trial's message)
  for _, c in ipairs(page.controls) do
    if c.kind == "GENERIC_BOUNCER" then
      W.region(c, 0, 0, scr.w, scr.h, { quiet = true })
      consumed[c.id] = true
    end
  end
  local m = studio.classify(page, consumed, { one_column = true, no_tabs = true })
  -- the title: the page's large text, else its first text
  local title = m.title
  local body_lines = {}
  local sections = {}
  for _, sec in ipairs(m.sections) do
    local rows = {}
    if sec.head then
      if not title then title = sec.head else body_lines[#body_lines + 1] = sec.head end
    end
    for _, row in ipairs(sec.rows) do
      if row.info then
        local t = trim(W.label(row.info))
        if not title then title = t elseif t ~= "" then body_lines[#body_lines + 1] = t end
      else
        rows[#rows + 1] = row
      end
    end
    if #rows > 0 then sections[#sections + 1] = { rows = rows } end
  end
  title = title or W.title(page.name) or ""
  -- the card's size from what it holds
  local narrow = scr.class == "stacked"
  local w = math.min(safe.w - sz(narrow and 24 or 80), (#m.lists > 0 or #m.media > 0) and sz(900) or sz(680))
  local pad = sz(28)
  local iw = w - 2 * pad
  local ts, bs = px(22), px(15)
  local rh = sz(48)
  local h = pad
  local tlh = st.lh(F.display, ts)
  if title ~= "" then h = h + tlh + sz(10) end
  local blh = st.lh(F.body, bs)
  local nlines = 0
  for _, t in ipairs(body_lines) do
    local tw = gfx.measure(F.body, bs, t)
    nlines = nlines + math.max(1, math.ceil(tw / iw))
  end
  h = h + nlines * blh + (nlines > 0 and sz(12) or 0)
  for _, sec in ipairs(sections) do h = h + studio.rows_h(sec, rh) + sz(8) end
  local list_h = 0
  if #m.lists > 0 then
    list_h = math.min(sz(320), (scr.h - sz(120) - h - sz(100)) / #m.lists)
    list_h = math.max(list_h, sz(120))
    h = h + (#m.lists) * (list_h + sz(12))
  end
  local media_h = 0
  if m.car_list then m.views[#m.views + 1] = { car = true } end
  if #m.media + #m.views > 0 then
    media_h = sz(160)
    h = h + media_h + sz(12)
  end
  local ab = sz(48)
  if #m.actions > 0 then h = h + sz(12) + ab end
  h = h + pad
  h = math.min(h, scr.h - sz(24))
  local x = safe.x + (safe.w - w) / 2
  local y = math.max(sz(12), (scr.h - h) / 2)
  -- the page's background buttons: behind the card
  for _, c in ipairs(m.blockers) do W.region(c, x, y, w, h, { quiet = true }) end
  st.card(x, y, w, h, sz(16), C.surface, C.line)
  gfx.rect(x + sz(16), y, w - sz(32), sz(4), C.accent)
  local cy = y + pad
  if title ~= "" then
    gfx.text(F.display, ts, x + pad, cy, gfx.fit(F.display, ts, title, iw), C.ink)
    cy = cy + tlh + sz(10)
  end
  for _, t in ipairs(body_lines) do
    cy = cy + W.wrap(F.body, bs, x + pad, cy, iw, blh * 4, t, C.muted)
  end
  if nlines > 0 then cy = cy + sz(12) end
  for _, sec in ipairs(sections) do
    cy = cy + studio.draw_rows(sec, x + pad, cy, iw, rh, px(14)) + sz(8)
  end
  for _, l in ipairs(m.lists) do
    local top = cy
    if l.title then
      st.text_in(F.bold, px(12), x + pad, cy, iw, st.lh(F.bold, px(12)) + sz(6), lang.upper(l.title), C.muted)
      top = cy + st.lh(F.bold, px(12)) + sz(8)
    end
    local header, starts
    if l.columns then
      header, starts = {}, {}
      for k, col in ipairs(l.columns) do header[k] = col.label; starts[k] = col.at end
    end
    W.list(l.c, x + pad, top, iw, cy + list_h - top, { size = px(14), header = header, starts = starts })
    cy = cy + list_h + sz(12)
  end
  if media_h > 0 then
    local mx = x + pad
    local n = #m.media + #m.views
    local mw = (iw - sz(12) * (n - 1)) / n
    for _, c in ipairs(m.media) do
      studio.picture(c, mx, cy, mw, media_h)
      mx = mx + mw + sz(12)
    end
    for _, v in ipairs(m.views) do
      if v.car then
        st.round(mx, cy, mw, media_h, sz(8), C.floor)
        car.view(mx, cy, mw, media_h, { dist = 4.6, height = 0.45 })
      else
        st.round(mx, cy, mw, media_h, sz(8), C.dark)
        gfx.view(mx, cy, mw, media_h)
      end
      v.drawn = { mx, cy, mw, media_h }
      mx = mx + mw + sz(12)
    end
    cy = cy + media_h + sz(12)
  end
  if #m.actions > 0 then
    -- in a dialog the game's own action (not a page's plain button) goes on
    local function is_primary(c)
      return studio.PRIMARY[c.kind] or c.kind:sub(1, 11) == "APP_BUTTON_"
    end
    studio.actions(m.actions, x + pad, y + h - pad - ab, iw, ab, px(15), is_primary)
  end
  for _, vp in ipairs(m.viewpress) do
    local r = vp.view.drawn
    if r then W.region(vp.c, r[1], r[2], r[3], r[4], { quiet = true }) end
  end
end

return D
