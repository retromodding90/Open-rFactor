-- Texts: the game's captions (often in capitals, sometimes padded) as a desktop writes its labels, and the theme's own
-- texts (lang/<Language>.txt) with their defaults.
local txt = {}

-- Capitals to small letters for the languages of the game (Latin-1 and Latin Extended-A; string.lower knows ASCII only).
local LOWER = {}
do
  -- Latin-1: À..Þ (but ×) -> à..þ
  for cp = 0xC0, 0xDE do
    if cp ~= 0xD7 then LOWER[utf8.char(cp)] = utf8.char(cp + 32) end
  end
  -- Latin Extended-A: pairs (capital even, small odd) from Ā to ž, but for ĸ..Ň (odd capitals) and ſ
  for cp = 0x100, 0x137, 2 do LOWER[utf8.char(cp)] = utf8.char(cp + 1) end
  for cp = 0x139, 0x148, 2 do LOWER[utf8.char(cp)] = utf8.char(cp + 1) end
  for cp = 0x14A, 0x177, 2 do LOWER[utf8.char(cp)] = utf8.char(cp + 1) end
  LOWER[utf8.char(0x178)] = utf8.char(0xFF)
  for cp = 0x179, 0x17E, 2 do LOWER[utf8.char(cp)] = utf8.char(cp + 1) end
end

function txt.lower(s)
  s = s or ""
  return (s:gsub("[%z\1-\127\194-\244][\128-\191]*", function(ch)
    if #ch == 1 then return ch:lower() end
    return LOWER[ch] or ch
  end))
end

-- Trimmed (the game pads some captions with spaces).
function txt.trim(s)
  return ((s or ""):gsub("^%s+", ""):gsub("%s+$", ""))
end

-- A caption in capitals written as a label: its first letter a capital, the rest small ("CHARGER CIRCUIT" ->
-- "Charger circuit"); a caption with small letters already is kept.
function txt.label(s)
  s = txt.trim(s)
  if s == "" then return s end
  local letters = s:gsub("[^%a\128-\255]", "")
  if letters == "" then return s end
  -- small letters already (ASCII or accented): kept as written
  if s:find("%l") then return s end
  local low = txt.lower(s)
  local first = low:match("^[%z\1-\127\194-\244][\128-\191]*") or ""
  return lang.upper(first) .. low:sub(#first + 1)
end

-- The theme's own text (lang/<Language>.txt), else the English given.
function txt.t(key, default)
  return lang.t(key, default)
end

-- A text of the theme with {1}, {2}... replaced.
function txt.f(key, default, ...)
  local s = lang.t(key, default)
  local args = { ... }
  return (s:gsub("{(%d)}", function(n) return tostring(args[tonumber(n)] or "") end))
end

-- The game's dictionary's text for an English word, trimmed (else the English).
function txt.tr(english)
  return txt.trim(lang.tr(english))
end

return txt
