-- The windows' titles: every page of the game under a name of the theme's (lang/*.txt "page.<family>"), its icon and the
-- folder its address shows. A page not in the table takes its layer's.
local txt = require("txt")
local titles = {}

-- family -> {English title, icon, folder}
local F = {
  home = { "Paddock", "flag", "" },
  profile = { "Player profile", "person", "Player" },
  helmet = { "Helmet", "helmet", "Player" },
  nation = { "Nationality", "net", "Player" },
  series = { "Racing series", "folder", "Player" },
  team = { "Team", "person", "Player" },
  newprofile = { "New profile", "person", "Player" },
  vehicle = { "Vehicle", "car", "Vehicle" },
  vinfo = { "Vehicle information", "info", "Vehicle" },
  skins = { "Liveries", "car", "Vehicle" },
  parts = { "Upgrades", "tune", "Vehicle" },
  circuit = { "Circuit", "track", "Race" },
  cinfo = { "Circuit information", "info", "Race" },
  cstats = { "Circuit statistics", "sheet", "Race" },
  opponents = { "Opponents", "person", "Race" },
  weather = { "Weather", "info", "Race" },
  season = { "Championship", "cup", "Championship" },
  settings = { "Settings", "gear", "Settings" },
  display = { "Display", "gear", "Settings" },
  sound = { "Sound", "speaker", "Settings" },
  controls = { "Controls", "pad", "Settings" },
  ffb = { "Force feedback", "wheel", "Settings" },
  difficulty = { "Difficulty", "gear", "Settings" },
  rules = { "Rules", "doc", "Settings" },
  exit = { "Quit", "power", "" },
  replays = { "Replays", "film", "Replays" },
  studio = { "Replay studio", "film", "Replays" },
  monitor = { "Monitor", "sheet", "Session" },
  results = { "Results", "sheet", "Session" },
  telemetry = { "Telemetry", "stopwatch", "Session" },
  trackmap = { "Track map", "track", "Session" },
  chat = { "Chat", "chat", "Session" },
  garage = { "Garage", "car", "Garage" },
  setups = { "Setups", "floppy", "Garage" },
  mplobby = { "Multiplayer", "net", "Multiplayer" },
  mphost = { "Server", "net", "Multiplayer" },
  mpclient = { "Online session", "net", "Multiplayer" },
  mpsettings = { "Network settings", "net", "Multiplayer" },
  confirm = { "Confirm", "question", "" },
  message = { "Message", "info", "" },
  input = { "Name", "doc", "" },
  progress = { "Progress", "info", "" },
  firstrun = { "Welcome", "person", "Player" },
  dev = { "Development", "doc", "" },
}

-- page -> family (the 158 pages of UI.OSC; docs/MODDING_THEMES.md, "The pages")
local P = {
  ["ADVANCED CONTROL 1"] = "controls", ["ADVANCED CONTROL 2"] = "controls", ["ADVANCED CONTROL1_DEADZONE"] = "controls",
  ["ADVANCED CONTROLS MAPPING AND KEYBOARD"] = "controls", ["ADVANCED DIFFICULTY"] = "difficulty", ["ADVANCED KEYBOARD"] = "controls",
  ["ADVANCED SOUND"] = "sound", ["ADVANCEDRULESPAGE"] = "rules", ["ADVDISPLAYWORLDPAGE"] = "display", ["BASIC PAGE"] = "settings",
  ["BASICPROFILEPAGE"] = "profile", ["CAREER NEXT RACE STANDINGS"] = "season", ["CAREER_NEXT_RACE"] = "season",
  ["CAREER_NO_VEHICLE_FOR_SEASON"] = "season", ["CAREER_OPTIONS_SELECT"] = "season", ["CAREER_OVERWRITE_SEASON_WARNING"] = "season",
  ["CAREER_PAGE_ONE"] = "season", ["CAREER_SEASON_SELECT"] = "season", ["CAREER_VEHICLE_IN_ACTIVE_SEASON"] = "season",
  ["CAREER_VEHICLE_SELECT"] = "season", ["CICUIT_WEATHER_RACE"] = "weather", ["CIRCUIT INFORMATION"] = "cinfo",
  ["CIRCUIT INFORMATION STATISTICS"] = "cstats", ["CIRCUIT_WEATHER"] = "weather", ["CIRCUIT_WEATHER_QUAL"] = "weather",
  ["CIRCUIT_WEATHER_WARMUP"] = "weather", ["CLIENT TEAM SELECT"] = "vehicle", ["CLIENT VEHICLE SELECT"] = "vehicle",
  ["CLIENT_TEAM-SELECT_INFO"] = "vinfo", ["CLIENT_TEAM-SELECT_PARTS"] = "parts", ["CLIENT_TEAM-SELECT_SKINS"] = "skins",
  ["CONTROL 2 DEADZONE"] = "controls", ["DELETE PROFILE"] = "profile", ["EXIT GAME"] = "exit", ["FILTER VEHILES"] = "opponents",
  ["FORCEFEEDBACK"] = "ffb", ["MAIN MENU"] = "home", ["MP RULES SETTINGS 2"] = "mphost", ["MPLOBBY"] = "mplobby",
  ["MPLOBBY_ADVANCED_TAB"] = "mplobby", ["MPLOBBY_CHAT"] = "mplobby", ["MPLOBBY_EXPANDED"] = "mplobby", ["MPLOBBY_FR_AND_BK"] = "mplobby",
  ["MPLOBBY_MINI_CHAT"] = "mplobby", ["MPRULESSETTINGS"] = "mphost", ["MPSETTINGS"] = "mpsettings", ["MULTIPLAYER_CREATEGAME"] = "mphost",
  ["OPPONENT INFORMATION"] = "opponents", ["OWNED_VEHICLE_PAGE"] = "vehicle", ["PROFILE_HELMET"] = "helmet",
  ["PROFILE_NATIONALITY"] = "nation", ["PROFILE_RACING_SERIES"] = "series", ["PROFILE_TEAM"] = "team", ["PROFILE_VEHICLE"] = "vehicle",
  ["REPLAY MINIMIZED"] = "replays", ["SELECTCIRCUITPAGE"] = "circuit", ["TRACK INFORMATION"] = "cinfo", ["VEHICLE DEV ONLY"] = "dev",
  ["VEHICLE_PAGE"] = "vehicle", ["VEHICLE_PAGE_INFORMATION"] = "vinfo", ["VEHICLE_PAGE_PARTS"] = "parts", ["VEHICLE_PAGE_SKINS"] = "skins",
  ["ADVANCED PAGE 6 (DAMPERS)"] = "garage", ["ADVANCED PAGE 7 GARAGE"] = "garage", ["ADVANCEDGARAGEPAGE1"] = "garage",
  ["ADVANCEDGARAGEPAGE5"] = "garage", ["BASIC GARAGE SETUPS"] = "setups", ["GARAGE FILE MANAGER"] = "setups",
  ["GARAGE_CONFIRM_LOSS CHANGES"] = "confirm", ["GARAGEPAGE"] = "garage", ["CHAT_EXPANDED"] = "chat", ["MONITOR MAXIMIZED"] = "monitor",
  ["MONITOR MAXIMIZED IRC"] = "monitor", ["MONITORPAGE"] = "monitor", ["MONITORPAGEIRC"] = "monitor", ["POST RACE MONITOR"] = "results",
  ["TELEMETRY"] = "telemetry", ["TRACK MAP"] = "trackmap", ["MP CLIENT DEV"] = "dev", ["MP CLIENT GRID MONITOR"] = "mpclient",
  ["MP CLIENT GRID MONITOR IRC"] = "mpclient", ["MP CLIENT SETTINGS VIEW"] = "mpclient", ["MP CLIENT SETTINGS VIEW IRC"] = "mpclient",
  ["MP_CLIENT_CHAT_EXPANDED"] = "chat", ["MPCLIENT TRACK MAP"] = "trackmap", ["MPCLIENTCHAT"] = "chat", ["MPCLIENTGRID"] = "mpclient",
  ["MPCLIENTGRIDIRC"] = "mpclient", ["HOST CIRCUIT SELECT TRACK INFO"] = "mphost", ["HOST CIRCUIT SELECT WEATHER"] = "mphost",
  ["HOST_CIRCUIT_SELECT"] = "mphost", ["HOST_CIRCUIT_SELECT_IRC"] = "mphost", ["MP HOST GRID MONITOR"] = "mphost",
  ["MP HOST GRID MONITOR IRC"] = "mphost", ["MP_HOST"] = "dev", ["MP_HOST_CHAT_EXPANDED"] = "chat", ["MPHOSTCHAT"] = "chat",
  ["MPHOSTGRID"] = "mphost", ["MPHOSTGRIDIRC"] = "mphost", ["AUTOJOIN FAILURE PAGE"] = "message", ["AUTOJOIN WAIT PAGE"] = "message",
  ["JOIN FAILURE PAGE"] = "message", ["MPCONNECTION"] = "mplobby", ["MPINTERNET"] = "mplobby", ["MULTI CLIENT PASSWORD ENTRY"] = "input",
  ["MULTIPLAYER ADD SERVER"] = "input", ["CHAMPIONSHIP START NEW SEASON WANING"] = "confirm", ["DELETE GARAGE SETUP"] = "confirm",
  ["DELETE REPLAY"] = "confirm", ["DEMO_PAGE"] = "message", ["GARAGE_SAVE_FILE_OVERWRITE_CONFIRMATION"] = "confirm",
  ["GARAGE_SAVE_FILE_TEXT_INPUT"] = "input", ["MP HOST MODIFY QUALIFICATION ORDER"] = "mphost", ["MULTIPLAYER_QUICKCHAT"] = "chat",
  ["NAME CONTROLLER"] = "input", ["NO_OPPONENTS"] = "message", ["NO_PLAYER_CARS_PAGE"] = "message", ["POPUP_ADDPROFILE_FORCED"] = "newprofile",
  ["POPUP_CONTROL_SET"] = "message", ["PROFILE ADD"] = "newprofile", ["PROFILE ADD PAGE 2"] = "newprofile", ["PROFILE ADD PAGE 3"] = "newprofile",
  ["PROFILE ADD PAGE 4"] = "newprofile", ["PROFILE EXISTS PAGE"] = "message", ["R_FACTOR_DELETE_PROFILE"] = "confirm",
  ["RENAME REPLAY"] = "input", ["REPLAY OVERWRITE CONFIRM"] = "confirm", ["REPLAY_SAVE_OVERWRITE_CONFIRMATION"] = "input",
  ["RF PROGRESS BAR"] = "progress", ["UNSUPPORTED_FEATURE"] = "message", ["VOTE_REMOTE_SERVER"] = "mpclient",
  ["REPLAY STUDIO MAXIMIZED"] = "studio", ["REPLAY STUDIO PAGE"] = "studio", ["RPLAY STUDIO 2"] = "studio", ["BASIC_IN_GAME"] = "settings",
  ["CONTROLLER_ONE"] = "controls", ["CONTROLLER_ONE_DEADZONE"] = "controls", ["CONTROLLER_TWO"] = "controls",
  ["CONTROLLER_TWO_DEADZONE"] = "controls", ["CONTROLS_MAPPING"] = "controls", ["DIFFICULTY_IN_GAME"] = "difficulty",
  ["DISPLAY_IN_GAME"] = "display", ["FORCEFEEDBACK_IN_GAME"] = "ffb", ["RATES"] = "controls", ["RULES_IN_GAME"] = "rules",
  ["SOUND_IN_GAME"] = "sound", ["FIRST_PROFILE_HELMET"] = "firstrun", ["FIRST_PROFILE_HELMET_LISTBOX"] = "firstrun",
  ["FIRST_PROFILE_NATIONALITY"] = "firstrun", ["FIRST_PROFILE_NATIONALITY_LISTBOX"] = "firstrun", ["FIRST_PROFILE_PAGE"] = "firstrun",
  ["FIRST_PROFILE_RACING_SERIES"] = "firstrun", ["FIRST_PROFILE_RACING_SERIES_LISTBOX"] = "firstrun",
  ["FIRST_TIME_VEHICLE_PAGE_LISTBOX"] = "firstrun", ["FIRST_VEHICLE-PAGE"] = "firstrun", ["FIRST_VEHICLE_PAGE_INFORMATION_LISTBOX"] = "firstrun",
  ["FIRST_VEHICLE_SKINS_LISTBOX"] = "firstrun", ["REPLAY_FULLSCREEN"] = "studio",
}

-- A layer's family, for a page the table does not name (a mod's page, the port's own).
local LAYER = {
  MAIN = "home", ["ADVANCED GARAGE LAYER"] = "garage", ["BASIC GARAGE LAYER"] = "garage", ["QUICKRACE LAYER"] = "monitor",
  MPCLIENT = "mpclient", MPHOST = "mphost", MULTIPLAYER = "mplobby", POPUPS = "message", ["REPLAY STUDIO"] = "studio",
  CONTROLS_IN_GAME = "settings", FIRST_TIME_PLAYER = "firstrun",
}

-- A page the table names (its title is the theme's); another one takes the caption of the button that opened it.
function titles.known(page)
  return P[page.name] ~= nil
end

function titles.family(page)
  return P[page.name] or LAYER[page.layer] or "message"
end

-- The window's title of a page, its icon and its folder (for its address).
function titles.of(page)
  local fam = titles.family(page)
  local f = F[fam] or F.message
  return txt.t("page." .. fam, f[1]), f[2], f[3] ~= "" and txt.t("folder." .. f[3], f[3]) or ""
end

return titles
