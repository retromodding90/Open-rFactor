-- The race console: what happens in the session as a terminal's lines (laps, best laps, pit entries, the session's
-- changes, the game's messages, the chat of the page), and a command line: "help" lists its commands, each one a press
-- of the page's own widgets or of the theme's (drive, garage, next, watch 3...). It reads game.* and the page's widgets.
local st = require("style")
local hot = require("hot")
local W = require("widgets")
local txt = require("txt")
local console = { icon = "console", icon_bg = "#0B0D10", tint = "dark", bg = "#0B0D10", desk_icon = true }

local lines = {}        -- {text, colour}
local typing = ""
local history = {}
local seen = { laps = {}, pits = {}, best = nil, session = nil, message = "", green = nil }

function console.title() return txt.t("console.title", "Race console") end
function console.short() return txt.t("console.short", "Console") end

local function stamp()
  local h = game.hud()
  if h and h.tod and h.tod > 0 then
    local t = math.floor(h.tod)
    return string.format("[%02d:%02d:%02d] ", math.floor(t / 3600) % 24, math.floor(t / 60) % 60, t % 60)
  end
  return ""
end

local function add(text, col)
  lines[#lines + 1] = { text, col or "text" }
  if #lines > 300 then table.remove(lines, 1) end
end
console.add = add

-- The session watched: its events become lines.
function console.watch(ctx)
  if not ctx.session then
    seen.session = nil
    return
  end
  local ses = game.session()
  local key = (ses.key or "") .. "|" .. (game.track().name or "")
  if key ~= seen.session then
    seen.session = key
    seen.laps, seen.pits, seen.best = {}, {}, nil
    add(stamp() .. txt.f("console.session", "{1} at {2}, {3} cars", ses.name or "", game.track().name or "", #(ctx.standings or {})), "text")
  end
  if ses.green ~= nil and ses.green ~= seen.green then
    if ses.green and seen.green == false then add(stamp() .. txt.t("console.green", "Green flag"), "green") end
    seen.green = ses.green
  end
  for _, s in ipairs(ctx.standings or {}) do
    local n = s.laps or 0
    local before = seen.laps[s.name]
    if before and n > before and s.last and s.last > 0 then
      local lt = game.laptime(s.last)
      if not seen.best or s.last < seen.best then
        seen.best = s.last
        add(stamp() .. txt.f("console.best", "L{1}  {2}  {3}  session best", n, s.name, lt), "purple")
      elseif s.player then
        local pb = s.best and s.best > 0 and math.abs(s.best - s.last) < 0.0005
        add(stamp() .. txt.f("console.lap", "L{1}  {2}  {3}", n, s.name, lt) .. (pb and ("  " .. txt.t("console.pb", "personal best")) or ""), pb and "green" or "text")
      end
    end
    seen.laps[s.name] = n
    if s.in_pits and not seen.pits[s.name] then add(stamp() .. txt.f("console.pitin", "{1} enters the pits", s.name), "yellow") end
    seen.pits[s.name] = s.in_pits
  end
  local msg = ui.message() or ""
  if msg ~= "" and msg ~= seen.message then add(stamp() .. msg, "yellow") end
  seen.message = msg
end

-- ---- the commands ----

local function find(ctx, kind)
  for _, c in ipairs(ctx.page.controls) do
    if c.kind == kind and c.state ~= "disabled" then return c end
  end
end

local function press_kind(ctx, kind)
  local c = find(ctx, kind)
  if c then ui.press(c.id) return true end
  return false
end

local COMMANDS = {
  { "help", "console.c.help", "the commands" },
  { "drive", "console.c.drive", "the green button: the next step to the track" },
  { "garage", "console.c.garage", "the garage" },
  { "monitor", "console.c.monitor", "the monitor" },
  { "next", "console.c.next", "the next session" },
  { "finish", "console.c.finish", "the end of the session" },
  { "watch", "console.c.watch", "watch N: the camera on the car in position N" },
  { "cam", "console.c.cam", "cam N: the camera group N (1 to 5)" },
  { "clear", "console.c.clear", "the console emptied" },
}

local function run(ctx, line)
  local cmd, arg = line:match("^%s*(%S+)%s*(.-)%s*$")
  if not cmd then return end
  cmd = cmd:lower()
  add("rF> " .. line, "dim")
  local desk = require("desk")
  if cmd == "help" or cmd == "?" then
    for _, c in ipairs(COMMANDS) do add(string.format("  %-8s %s", c[1], txt.t(c[2], c[3])), "text") end
  elseif cmd == "drive" then
    local d = desk.drive(ctx)
    if d.ok then d.act() else add(txt.t("console.cannot", "not now"), "red") end
  elseif cmd == "garage" then
    if ctx.session then ui.open("BASIC GARAGE SETUPS") else add(txt.t("console.nosession", "no session"), "red") end
  elseif cmd == "monitor" then
    if ctx.session then ui.open("MONITORPAGE") else add(txt.t("console.nosession", "no session"), "red") end
  elseif cmd == "next" then
    if not press_kind(ctx, "APP_BUTTON_NEXTSESSION") then add(txt.t("console.cannot", "not now"), "red") end
  elseif cmd == "finish" then
    if not press_kind(ctx, "APP_BUTTON_FINISHSESSION") then add(txt.t("console.cannot", "not now"), "red") end
  elseif cmd == "watch" then
    local n = tonumber(arg)
    if n and ctx.session then game.watch(n) else add(txt.t("console.cannot", "not now"), "red") end
  elseif cmd == "cam" then
    local n = tonumber(arg)
    if n then game.camera(n) else add(txt.t("console.cannot", "not now"), "red") end
  elseif cmd == "clear" or cmd == "cls" then
    lines = {}
  else
    add(txt.f("console.unknown", "unknown command: {1} (help)", cmd), "red")
  end
end

function console.key(ev)
  if ev.key == "char" and ev.char then
    if #typing < 80 then typing = typing .. ev.char end
    return true
  end
  if ev.key == "backspace" then
    local n = utf8.len(typing)
    if n and n > 0 then typing = typing:sub(1, utf8.offset(typing, n) - 1) end
    return true
  end
  if ev.key == "enter" then
    local l = typing
    typing = ""
    if l ~= "" then
      history[#history + 1] = l
      run(console.ctx, l)
    end
    return true
  end
  if ev.key == "up" and #history > 0 then
    typing = history[#history]
    return true
  end
  return false
end

-- ---- the window ----

local COL = { text = "con_text", purple = "con_purple", yellow = "con_yellow", green = "con_green", red = "con_red", dim = "con_dim",
  chat = "#9CC8FF" }

function console.draw(ctx, win, x, y, w, h, active)
  console.ctx = ctx
  local C = st.c
  local page = ctx.page
  local chat, chatbox, scroll, chatbtn
  for _, c in ipairs(page.controls) do
    if c.kind == "APP_SELBOX_MULTIPLAYERCHAT" then chat = c end
    if c.kind == "TEXTINPUT_MULTI_CHATINPUT" then chatbox = c end
    if c.kind == "APP_TOGGLEAUTOSCROLLCHATBOX" then scroll = c end
    if c.type == "button" and not c.layer and c.state ~= "disabled" and (c.targets or {})[1] == page.name then chatbtn = c end
  end
  gfx.rect(x, y, w, h, C.console)
  local fs = st.fs(13)
  local lh = math.floor(st.lh(st.f.mono, fs) * 1.2)
  local pad = st.px(8)
  -- the chat's bar at the foot (the page's chat box, its auto scroll, its button) when the page has a chat
  local chat_h = (chatbox or scroll or chatbtn) and st.px(34) or 0
  local log_h = h - chat_h
  -- the lines: the console's own and the page's chat
  local all = {}
  for _, l in ipairs(lines) do all[#all + 1] = l end
  if chat then
    for _, r in ipairs(ui.rows(chat.id)) do all[#all + 1] = { r.text, "chat" } end
  end
  local n = math.max(1, math.floor((log_h - 2 * pad) / lh) - 1)
  local first = math.max(1, #all - n + 1)
  local ty = y + pad
  for i = first, #all do
    local l = all[i]
    local col = COL[l[2]]
    col = C[col] or col
    st.text(st.f.mono, fs, x + pad, ty, w - 2 * pad, l[1], col)
    ty = ty + lh
  end
  -- the prompt
  local cur = "rF> " .. typing
  if active and math.floor(sys.time() * 2) % 2 == 0 then cur = cur .. "_" end
  st.text(st.f.mono, fs, x + pad, ty, w - 2 * pad, cur, C.con_text)
  if #all == 0 and not active then
    st.text(st.f.mono, fs, x + pad, ty + lh, w - 2 * pad, txt.t("console.hint", "(click here and type help)"), C.con_dim)
  end
  -- the log takes the pointer: the window active (its keyboard), the page's chat list when it has one
  if chat and chat.state ~= "disabled" then
    W.zone(chat, x, y, w, log_h, win, { focusable = false })
  end
  if chat_h > 0 then
    local cy = y + h - chat_h
    gfx.rect(x, cy, w, chat_h, "#1A1E24")
    gfx.rect(x, cy, w, 1, "#3B3F46")
    local bx = x + pad
    local bh = st.px(24)
    local by = cy + (chat_h - bh) / 2
    local lab = txt.t("console.chat", "Chat:")
    local lw = st.tw(st.f.mono, st.fs(12), lab) + st.px(8)
    st.textv(st.f.mono, st.fs(12), bx, by, lw, bh, lab, C.con_dim)
    bx = bx + lw
    local right = x + w - pad
    if chatbtn then
      local label = txt.label(W.label_of(chatbtn))
      local bw = W.bw(label, st.fs(12))
      right = right - bw
      W.button(chatbtn, right, by, bw, bh, win, { size = st.fs(12) })
      right = right - st.px(6)
    end
    if scroll then
      local label = txt.label(W.label_of(scroll))
      local bw = W.bw(label, st.fs(12))
      right = right - bw
      W.toggle(scroll, right, by, bw, bh, win, { as_button = true, size = st.fs(12) })
      right = right - st.px(6)
    end
    if chatbox then
      W.textbox(chatbox, bx, by, right - bx, bh, win, { size = st.fs(12) })
    end
  end
end

return console
