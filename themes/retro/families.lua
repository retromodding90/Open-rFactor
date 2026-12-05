-- The families of the game's pages in Retro 98: each page's place in the menus (settings, garage, circuit...), the
-- label over its title, a line saying what it is for, and the colours of its picture tile (the main menu's tiles: a sky,
-- a ground, a road, a sun). Found from the page's name and its layer (ui.page().layer), never from a mod's file.
local families = {}

local FAM = {
  menu        = { key = "family.menu", def = "Main menu", sky = "#8FC3F2", ground = "#5E7F5A", road = "#6D737B", sun = "#FFF6D0", sx = 0.3 },
  settings    = { key = "family.settings", def = "Settings", sky = "#B8C7D6", ground = "#8E99A3", road = "#7A828B", sun = "#FFFFFF", sx = 0.5 },
  controls    = { key = "family.controls", def = "Controls", sky = "#A9C4E0", ground = "#7D8C99", road = "#6D737B", sun = "#FFFFFF", sx = 0.65 },
  player      = { key = "family.player", def = "Driver", sky = "#9CC8EE", ground = "#6A8A64", road = "#6D737B", sun = "#FFF6D0", sx = 0.2 },
  garage      = { key = "family.garage", def = "Garage", sky = "#B8C7D6", ground = "#8E99A3", road = "#7A828B", sun = "#FFFFFF", sx = 0.5 },
  circuit     = { key = "family.circuit", def = "Circuit", sky = "#F5B37A", ground = "#6F6A55", road = "#5E6168", sun = "#FFE2A8", sx = 0.73 },
  championship = { key = "family.championship", def = "Championship", sky = "#7FA9D6", ground = "#4F6B4C", road = "#61666E", sun = "#FFFFFF", sx = 0.2 },
  multiplayer = { key = "family.multiplayer", def = "Multiplayer", sky = "#2A3E66", ground = "#22301F", road = "#3A3E46", sun = "#E8EEF8", sx = 0.77 },
  monitor     = { key = "family.monitor", def = "Monitor", sky = "#8FB4D8", ground = "#4A5662", road = "#2E353D", sun = "#FFFFFF", sx = 0.8 },
  replay      = { key = "family.replay", def = "Replays", sky = "#C9B6E4", ground = "#5C6B7A", road = "#4A505A", sun = "#FFF0F6", sx = 0.35 },
  welcome     = { key = "family.welcome", def = "Welcome", sky = "#9FD0F5", ground = "#6E9A5E", road = "#6D737B", sun = "#FFF6D0", sx = 0.25 },
  exit        = { key = "family.exit", def = "Exit", sky = "#F2A97A", ground = "#5F5A4A", road = "#55585E", sun = "#FFD9A0", sx = 0.82 },
  dialog      = { key = "family.dialog", def = "Message", sky = "#B8C7D6", ground = "#8E99A3", road = "#7A828B", sun = "#FFFFFF", sx = 0.5 },
}
families.list = FAM

local function has(name, ...)
  for _, p in ipairs({ ... }) do
    if name:find(p, 1, true) then return true end
  end
  return false
end

-- The family of a page.
function families.of(page)
  local n, layer = page.name or "", page.layer or ""
  if n == "MAIN MENU" then return FAM.menu end
  if n == "EXIT GAME" then return FAM.exit end
  if layer:find("GARAGE", 1, true) then return FAM.garage end
  if layer == "QUICKRACE LAYER" then return FAM.monitor end
  if layer == "MPCLIENT" or layer == "MPHOST" or layer == "MULTIPLAYER" then return FAM.multiplayer end
  if layer == "REPLAY STUDIO" or layer == "BLANK" then return FAM.replay end
  if layer == "FIRST_TIME_PLAYER" then return FAM.welcome end
  if layer == "CONTROLS_IN_GAME" then
    if has(n, "CONTROL", "RATES", "FORCEFEEDBACK") then return FAM.controls end
    return FAM.settings
  end
  if has(n, "REPLAY") then return FAM.replay end
  if has(n, "CAREER", "CHAMPIONSHIP") then return FAM.championship end
  if has(n, "MP", "MULTIPLAYER", "CLIENT", "AUTOJOIN", "JOIN") then return FAM.multiplayer end
  if has(n, "CIRCUIT", "CICUIT", "TRACK", "OPPONENT", "FILTER") then return FAM.circuit end
  if has(n, "VEHICLE", "VEHILES", "GARAGE") then return FAM.garage end
  if has(n, "PROFILE", "NATIONALITY", "HELMET") then return FAM.player end
  if has(n, "CONTROL", "KEYBOARD", "FORCEFEEDBACK", "DEADZONE") then return FAM.controls end
  if has(n, "ADVANCED", "BASIC PAGE", "ADVDISPLAY", "SOUND", "DIFFICULTY", "RULES") then return FAM.settings end
  if layer == "POPUPS" then return FAM.dialog end
  return FAM.menu
end

-- The family's label in the theme's language.
function families.label(f)
  return lang.t(f.key, f.def)
end

-- The family's line: what its pages are for.
function families.line(f)
  return lang.t(f.key .. ".line", "")
end

return families
