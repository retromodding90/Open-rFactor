# Engineer, a menu theme of Open-rFactor

**Engineer** (design F) draws the menus, the monitor and the loading screen as a race engineer's station: carbon fibre
and brushed aluminium, cyan instruments, the setup and the laps read as data. It is a theme of the port's menu themes
(port choice `~Menu Theme`, [the guide for theme authors](../../docs/MODDING_THEMES.md)); like every theme it never
replaces a function of the game: each button, list, spinner and slider it shows is the page's own widget, acted on
through the interface, and the game's menus stay the default.

## Its pages

- **The main menu**: the station's menu on the left (the navigation bar's tabs grouped as *Race*, *Prepare* and
  *Online*, the current mode lit, keys 1 to 9, Exit, the profile's card), your car in the middle (the 3D car of the
  menus on a blueprint floor, its name, team, its sheet's power, torque, mass, gears and tank in the profile's units,
  class, state, its liveries as numbered cells, and its **engine at full throttle**: the torque and the power it makes
  along the revs, the rev limit's line), the next session on the right (the mode, the circuit seen from above, the
  season, the opponents, the race's laps, time or distance and its start as the profile sets them, the weekend's
  sessions lit when run, the weather), the career and the profile's records on that circuit, and **Take the track** (Enter; the button the
  test word `themeflow` presses, `ui.region("go")`): the mode's circuit page, then its LOAD CIRCUIT, as the game's own
  presses. The header names the controller the player drives with (a green dot, red when lost).
- **The rail**: every other page of the main menus keeps the station's menu on its left (the series' logo, the tabs,
  Exit), in portrait a strip of two rows at the top.
- **The garage** (its main page): each page of the game's garage laid out as an engineer's sheet, with a bar for the
  setup's name, the garage's own pages (Basic, Setups, General, Suspension, Advanced) and **what changed**:
  - *Suspension*: the tyres at each corner (their inside, middle and outside temperatures as heat strips on the
    design's scale, 60 to 110 °C, the pressure set and the pressure read), the springs, dampers, packers, ride
    heights and cambers as a table of the four corners grouped by axle (front | rear), the anti-roll bars, and the
    **balance**: the springs', the bars' and the slow bump's split front : rear, and the rake drawn from the ride
    heights;
  - *General*: the **gearbox chart** (each gear's engine speed against the road speed, from the overall ratios the
    garage writes, the revs falling at each change by the ratios' quotient, the limiter's line) with the ratios as
    bars, the aerodynamics, the weight (its split bar), the brakes (the bias's split bar), the differential, the
    engine and the steering;
  - *Advanced*: the brake discs, casters, fender flares and track bars by corner, the toe, the third springs front
    and rear, the torque split;
  - *Basic*: the four basic sliders between their two words, the estimates (top speed, cornering, acceleration) as
    large readouts;
  - *Setups*: the folders and the setups, their buttons, the tyre compounds, the fuel and the stops, and the
    **stints** as a bar (the laps each fill gives, as the garage writes them);
  - on every page: **what changed**, against the **factory's setup** (the garage object's factory step of each
    setting: every setting of the car listed with its value and its steps from the factory's, whatever page shows) or
    against a **reference** (each value as the garage first showed it for this car and track, or as *Mark as
    reference* left it); each changed value of the page marked in amber with its difference. The comparison chosen and
    the references marked (the last 16 cars and tracks) are kept from one run to the next in the theme's store
    (`sys.save`).
- **The monitor**: the standings (each sector's colour: the session's best purple, the driver's best green, slower
  amber; the last and best laps, the gap), the live view with the game's cameras and the watched car's speed and gear,
  the circuit seen from above (its AIW's path, the pit lane, where each sector starts, every car where it is, yours in
  the accent) and its conditions, the **telemetry**: your lap recorded while you drove against your best one (the speed,
  the throttle, the brake, and the gap gained or lost along the lap), else the watched car's speed over the lap; the
  messages and the chat, the session's buttons and **Drive**; the footer gives the fuel in litres, the tyres' wear and
  the damage. Its variants: the conditions (the circuit's map, the weather now and forecast, the temperatures), the
  results, the view alone, the track map; the multiplayer's grids and their conditions use the same layouts.
- **Telemetry** (the game's TELEMETRY page, which the game leaves empty): the player's laps of the session (each lap,
  its sectors, its gap to the best, the session's best purple, a personal best green) and the speed chart; a tab of
  the session's bar opens it.
- **The replay studio**: the replay's view large, its transport as the station's buttons, its readouts (the car, its
  speed, revs, gear, lap and sector times) as a data column, the editing's buttons, the timeline across the foot.
- **The sheets**: every page of settings (options, controls, force feedback, difficulty, rules, display, sound, the
  weather, a season's options, the profile, the multiplayer's rules and settings, the creation of a game, the forms
  of the dialogs) as rows of a caption and its widget, the links the game puts beside a row (›), the page's headings,
  in as many columns as the screen holds; its tabs at the top, its action at the foot (LOAD CIRCUIT, CREATE SEASON,
  JOIN in cyan); the controls' pages show the input test (steering, throttle, brake, clutch) as the station's gauges.
- **The car's pages** (the vehicles, their information, liveries, upgrades, the season's car, the multiplayer's):
  the 3D car on the blueprint with its name, class and liveries, the page's lists, toggles and buttons beside it.
- **The browsers** (the circuits, the series, the helmet, the nationality, the team, the seasons and standings, the
  opponents, the servers): the page's picture (a circuit's thumbnail and map) in the station's display, its lists.
- **The cards**: every dialog, and every page that is a message or a question, as the station's card (its title, its
  text, its field, its buttons); the exit (EXIT GAME) with the game's credits and Exit pressed again to leave.
- **The loading screen**: the track's picture in the station's display, its name, the load as a data channel filling.
- Every other page: the theme's generic layout (`generic.lua`), the page's places kept and its widgets the station's.

## For every screen and language

- The six classes of screen of the interface: *standard* is the design as it is (menu 300, aside 380 at 1600 x 900);
  *wide* and beyond keep the sides and widen the middle; *ultrawide* and *triple* keep the interface in the safe zone
  (the carbon goes on over the sides); *compact* narrows the menu (280) and puts the session under the car; *stacked*
  (portrait) stacks the car, the menu in two columns, the session and the button, and the sheets scroll.
- The game's eight languages: the game's texts through its dictionary (`lang.tr`, what the widgets give), the theme's
  own in `lang/` (English-UK, English-USA, French, Deutsch, Italian, Spanish, Portuguese-BR, Czech); every caption is
  measured and fitted (11 pixels at least), capitals keep their accents (`lang.upper`).

## Its parts

| File | |
|---|---|
| `main.lua` | the frame (the header, the footer, the dialogs, the port's box of downloads, the loading screen), the layouts' choice |
| `style.lua` | the colours, fonts, measures and drawing pieces of the design (panels, the brushed bar, buttons, the primary button, captions) |
| `kit.lua` | the station's widgets and their input (mouse, wheel, keys, pad: the focus moves with the arrows, Enter or Cross presses) |
| `chrome.lua` | the rail of the main menus, the session's bar and its tabs |
| `generic.lua` | the generic layout of any page |
| `data.lua` | what the theme records itself: the laps, the watched car's speed over the lap, the setup's reference and changes |
| `pages/*.lua` | the main menu, the monitor, the garage, the car's pages, the sheets, the browsers, the exit |

## Its limits

- The factory's setup is given as steps of each setting (`game.setup`): the theme shows a change as its steps from the
  factory's, not as the factory's value in its unit.
- The gearbox's chart is relative (the road speed as a share of the last gear's at the limiter): the interface does
  not give the final drive's and the tyres' figures outside the physics; the car's blueprint has no dimensions for the
  same reason (`car.sheet` gives the engine, the gears' count and the tank: the wheelbase, the tracks, the tyres and the
  gear ratios are not read outside a session).
- The menu's "form of the last races" of the design is the profile's records on the next circuit: the game keeps no
  list of the last races' results.
- The telemetry of the player's laps is the one the port records while he drives (`game.trace`); for another car it
  is the speed the theme records while the monitor watches it.
- A track without an AIW has no map from above: the game's picture of the menus (`mini.tga`) stands for it, drawn
  square (the theme does not know its file's shape).
- The port's keyboard on the screen (PS Vita, pad) and the menu of Escape in the car are not drawn by menu themes.

## Each page

How Engineer draws each page of the game's menus (rFactor 1.255's `UI.OSC`, its widgets as the pages show them outside
a session; a page whose widgets change in a session may change its layout with them): its frame and its layout.

| Page | Layer | Its frame | Its layout |
|---|---|---|---|
| ADVANCED CONTROL 1 | MAIN | the rail | the sheet |
| ADVANCED CONTROL 2 | MAIN | the rail | the sheet |
| ADVANCED CONTROL1_DEADZONE | MAIN | the rail | the sheet |
| ADVANCED CONTROLS MAPPING AND KEYBOARD | MAIN | the rail | the sheet |
| ADVANCED DIFFICULTY | MAIN | the rail | the sheet |
| ADVANCED KEYBOARD | MAIN | the rail | the sheet |
| ADVANCED PAGE 6 (DAMPERS) | ADVANCED GARAGE LAYER | the session's bar | its own: the garage's sheet |
| ADVANCED PAGE 7 GARAGE | ADVANCED GARAGE LAYER | the session's bar | its own: the garage's sheet |
| ADVANCED SOUND | MAIN | the rail | the sheet |
| ADVANCEDGARAGEPAGE1 | ADVANCED GARAGE LAYER | the session's bar | its own: the garage's sheet |
| ADVANCEDGARAGEPAGE5 | ADVANCED GARAGE LAYER | the session's bar | its own: the garage's sheet |
| ADVANCEDRULESPAGE | MAIN | the rail | the sheet |
| ADVDISPLAYWORLDPAGE | MAIN | the rail | the sheet |
| AUTOJOIN FAILURE PAGE | MULTIPLAYER | the header | the card |
| AUTOJOIN WAIT PAGE | MULTIPLAYER | the header | the card |
| BASIC GARAGE SETUPS | ADVANCED GARAGE LAYER | the session's bar | its own: the garage's sheet |
| BASIC PAGE | MAIN | the rail | the sheet |
| BASICPROFILEPAGE | MAIN | the rail | the sheet |
| BASIC_IN_GAME | CONTROLS_IN_GAME | the session's bar | the sheet |
| CAREER NEXT RACE STANDINGS | MAIN | the rail | the browser |
| CAREER_NEXT_RACE | MAIN | the rail | the browser |
| CAREER_NO_VEHICLE_FOR_SEASON | MAIN | the rail | the card |
| CAREER_OPTIONS_SELECT | MAIN | the rail | the sheet |
| CAREER_OVERWRITE_SEASON_WARNING | MAIN | the rail | the card |
| CAREER_PAGE_ONE | MAIN | the rail | the browser |
| CAREER_SEASON_SELECT | MAIN | the rail | the browser |
| CAREER_VEHICLE_IN_ACTIVE_SEASON | MAIN | the rail | the card |
| CAREER_VEHICLE_SELECT | MAIN | the rail | the car's pages (the 3D car) |
| CHAMPIONSHIP START NEW SEASON WANING | POPUPS | the dialog's page | the card (a dialog) |
| CHAT_EXPANDED | QUICKRACE LAYER | the session's bar | its own: the view alone |
| CICUIT_WEATHER_RACE | MAIN | the rail | the sheet |
| CIRCUIT INFORMATION | MAIN | the rail | the sheet |
| CIRCUIT INFORMATION STATISTICS | MAIN | the rail | the generic layout |
| CIRCUIT_WEATHER | MAIN | the rail | the sheet |
| CIRCUIT_WEATHER_QUAL | MAIN | the rail | the sheet |
| CIRCUIT_WEATHER_WARMUP | MAIN | the rail | the sheet |
| CLIENT TEAM SELECT | MAIN | the rail | the car's pages (the 3D car) |
| CLIENT VEHICLE SELECT | MAIN | the rail | the generic layout |
| CLIENT_TEAM-SELECT_INFO | MAIN | the rail | the car's pages (the 3D car) |
| CLIENT_TEAM-SELECT_PARTS | MAIN | the rail | the car's pages (the 3D car) |
| CLIENT_TEAM-SELECT_SKINS | MAIN | the rail | the car's pages (the 3D car) |
| CONTROL 2 DEADZONE | MAIN | the rail | the sheet |
| CONTROLLER_ONE | CONTROLS_IN_GAME | the session's bar | the sheet |
| CONTROLLER_ONE_DEADZONE | CONTROLS_IN_GAME | the session's bar | the sheet |
| CONTROLLER_TWO | CONTROLS_IN_GAME | the session's bar | the sheet |
| CONTROLLER_TWO_DEADZONE | CONTROLS_IN_GAME | the session's bar | the sheet |
| CONTROLS_MAPPING | CONTROLS_IN_GAME | the session's bar | the sheet |
| DELETE GARAGE SETUP | POPUPS | the dialog's page | the card (a dialog) |
| DELETE PROFILE | MAIN | the rail | the card |
| DELETE REPLAY | POPUPS | the dialog's page | the card (a dialog) |
| DEMO_PAGE | POPUPS | the dialog's page | the card (a dialog) |
| DIFFICULTY_IN_GAME | CONTROLS_IN_GAME | the session's bar | the sheet |
| DISPLAY_IN_GAME | CONTROLS_IN_GAME | the session's bar | the sheet |
| EXIT GAME | MAIN | the rail | its own: the exit's card |
| FILTER VEHILES | MAIN | the rail | the generic layout |
| FIRST_PROFILE_HELMET | FIRST_TIME_PLAYER | the header | the sheet |
| FIRST_PROFILE_HELMET_LISTBOX | FIRST_TIME_PLAYER | the header | the browser |
| FIRST_PROFILE_NATIONALITY | FIRST_TIME_PLAYER | the header | the sheet |
| FIRST_PROFILE_NATIONALITY_LISTBOX | FIRST_TIME_PLAYER | the header | the browser |
| FIRST_PROFILE_PAGE | FIRST_TIME_PLAYER | the header | the sheet |
| FIRST_PROFILE_RACING_SERIES | FIRST_TIME_PLAYER | the header | the sheet |
| FIRST_PROFILE_RACING_SERIES_LISTBOX | FIRST_TIME_PLAYER | the header | the browser |
| FIRST_TIME_VEHICLE_PAGE_LISTBOX | FIRST_TIME_PLAYER | the header | the car's pages (the 3D car) |
| FIRST_VEHICLE-PAGE | FIRST_TIME_PLAYER | the header | the sheet |
| FIRST_VEHICLE_PAGE_INFORMATION_LISTBOX | FIRST_TIME_PLAYER | the header | the car's pages (the 3D car) |
| FIRST_VEHICLE_SKINS_LISTBOX | FIRST_TIME_PLAYER | the header | the car's pages (the 3D car) |
| FORCEFEEDBACK | MAIN | the rail | the sheet |
| FORCEFEEDBACK_IN_GAME | CONTROLS_IN_GAME | the session's bar | the sheet |
| GARAGE FILE MANAGER | BASIC GARAGE LAYER | the session's bar | the generic layout |
| GARAGEPAGE | BASIC GARAGE LAYER | the session's bar | the generic layout |
| GARAGE_CONFIRM_LOSS CHANGES | BASIC GARAGE LAYER | the session's bar | the card |
| GARAGE_SAVE_FILE_OVERWRITE_CONFIRMATION | POPUPS | the dialog's page | the card (a dialog) |
| GARAGE_SAVE_FILE_TEXT_INPUT | POPUPS | the dialog's page | the card (a dialog) |
| HOST CIRCUIT SELECT TRACK INFO | MPHOST | the session's bar | the card |
| HOST CIRCUIT SELECT WEATHER | MPHOST | the session's bar | the generic layout |
| HOST_CIRCUIT_SELECT | MPHOST | the session's bar | the browser |
| HOST_CIRCUIT_SELECT_IRC | MPHOST | the session's bar | the browser |
| JOIN FAILURE PAGE | MULTIPLAYER | the header | the card |
| MAIN MENU | MAIN | the rail | its own: the main menu |
| MONITOR MAXIMIZED | QUICKRACE LAYER | the session's bar | its own: the conditions |
| MONITOR MAXIMIZED IRC | QUICKRACE LAYER | the session's bar | its own: the conditions |
| MONITORPAGE | QUICKRACE LAYER | the session's bar | its own: the monitor |
| MONITORPAGEIRC | QUICKRACE LAYER | the session's bar | its own: the monitor |
| MP CLIENT DEV | MPCLIENT | the session's bar | the generic layout |
| MP CLIENT GRID MONITOR | MPCLIENT | the session's bar | its own: the conditions |
| MP CLIENT GRID MONITOR IRC | MPCLIENT | the session's bar | its own: the conditions |
| MP CLIENT SETTINGS VIEW | MPCLIENT | the session's bar | the browser |
| MP CLIENT SETTINGS VIEW IRC | MPCLIENT | the session's bar | the generic layout |
| MP HOST GRID MONITOR | MPHOST | the session's bar | its own: the conditions |
| MP HOST GRID MONITOR IRC | MPHOST | the session's bar | its own: the conditions |
| MP HOST MODIFY QUALIFICATION ORDER | POPUPS | the dialog's page | the generic layout, on a card (a dialog) |
| MP RULES SETTINGS 2 | MAIN | the rail | the generic layout |
| MPCLIENT TRACK MAP | MPCLIENT | the session's bar | the card |
| MPCLIENTCHAT | MPCLIENT | the session's bar | the generic layout |
| MPCLIENTGRID | MPCLIENT | the session's bar | its own: the monitor |
| MPCLIENTGRIDIRC | MPCLIENT | the session's bar | its own: the monitor |
| MPCONNECTION | MULTIPLAYER | the header | the generic layout |
| MPHOSTCHAT | MPHOST | the session's bar | the card |
| MPHOSTGRID | MPHOST | the session's bar | its own: the monitor |
| MPHOSTGRIDIRC | MPHOST | the session's bar | its own: the monitor |
| MPINTERNET | MULTIPLAYER | the header | the card |
| MPLOBBY | MAIN | the rail | the sheet |
| MPLOBBY_ADVANCED_TAB | MAIN | the rail | the browser |
| MPLOBBY_CHAT | MAIN | the rail | the card |
| MPLOBBY_EXPANDED | MAIN | the rail | the browser |
| MPLOBBY_FR_AND_BK | MAIN | the rail | the browser |
| MPLOBBY_MINI_CHAT | MAIN | the rail | the browser |
| MPRULESSETTINGS | MAIN | the rail | the sheet |
| MPSETTINGS | MAIN | the rail | the sheet |
| MP_CLIENT_CHAT_EXPANDED | MPCLIENT | the session's bar | its own: the view alone |
| MP_HOST | MPHOST | the session's bar | the generic layout |
| MP_HOST_CHAT_EXPANDED | MPHOST | the session's bar | its own: the view alone |
| MULTI CLIENT PASSWORD ENTRY | MULTIPLAYER | the header | the card |
| MULTIPLAYER ADD SERVER | MULTIPLAYER | the header | the card |
| MULTIPLAYER_CREATEGAME | MAIN | the rail | the sheet |
| MULTIPLAYER_QUICKCHAT | POPUPS | the dialog's page | the sheet, on a card (a dialog) |
| NAME CONTROLLER | POPUPS | the dialog's page | the card (a dialog) |
| NO_OPPONENTS | POPUPS | the dialog's page | the card (a dialog) |
| NO_PLAYER_CARS_PAGE | POPUPS | the dialog's page | the card (a dialog) |
| OPPONENT INFORMATION | MAIN | the rail | the browser |
| OWNED_VEHICLE_PAGE | MAIN | the rail | the car's pages (the 3D car) |
| POPUP_ADDPROFILE_FORCED | POPUPS | the dialog's page | the card (a dialog) |
| POPUP_CONTROL_SET | POPUPS | the dialog's page | the card (a dialog) |
| POST RACE MONITOR | QUICKRACE LAYER | the session's bar | its own: the results |
| PROFILE ADD | POPUPS | the dialog's page | the sheet, on a card (a dialog) |
| PROFILE ADD PAGE 2 | POPUPS | the dialog's page | the generic layout, on a card (a dialog) |
| PROFILE ADD PAGE 3 | POPUPS | the dialog's page | the generic layout, on a card (a dialog) |
| PROFILE ADD PAGE 4 | POPUPS | the dialog's page | the generic layout, on a card (a dialog) |
| PROFILE EXISTS PAGE | POPUPS | the dialog's page | the card (a dialog) |
| PROFILE_HELMET | MAIN | the rail | the browser |
| PROFILE_NATIONALITY | MAIN | the rail | the browser |
| PROFILE_RACING_SERIES | MAIN | the rail | the browser |
| PROFILE_TEAM | MAIN | the rail | the browser |
| PROFILE_VEHICLE | MAIN | the rail | the card |
| RATES | CONTROLS_IN_GAME | the session's bar | the sheet |
| RENAME REPLAY | POPUPS | the dialog's page | the card (a dialog) |
| REPLAY MINIMIZED | MAIN | the rail | the sheet |
| REPLAY OVERWRITE CONFIRM | POPUPS | the dialog's page | the card (a dialog) |
| REPLAY STUDIO MAXIMIZED | REPLAY STUDIO | the header | its own: the replay studio |
| REPLAY STUDIO PAGE | REPLAY STUDIO | the header | its own: the replay studio |
| REPLAY_FULLSCREEN | BLANK | the header | the generic layout |
| REPLAY_SAVE_OVERWRITE_CONFIRMATION | POPUPS | the dialog's page | the card (a dialog) |
| RF PROGRESS BAR | POPUPS | the dialog's page | the card (a dialog) |
| RPLAY STUDIO 2 | REPLAY STUDIO | the header | its own: the replay studio |
| RULES_IN_GAME | CONTROLS_IN_GAME | the session's bar | the sheet |
| R_FACTOR_DELETE_PROFILE | POPUPS | the dialog's page | the card (a dialog) |
| SELECTCIRCUITPAGE | MAIN | the rail | the browser |
| SOUND_IN_GAME | CONTROLS_IN_GAME | the session's bar | the sheet |
| TELEMETRY | QUICKRACE LAYER | the session's bar | its own: the station's telemetry |
| TRACK INFORMATION | MAIN | the rail | the generic layout |
| TRACK MAP | QUICKRACE LAYER | the session's bar | its own: the track map |
| UNSUPPORTED_FEATURE | POPUPS | the dialog's page | the card (a dialog) |
| VEHICLE DEV ONLY | MAIN | the rail | the car's pages (the 3D car) |
| VEHICLE_PAGE | MAIN | the rail | the car's pages (the 3D car) |
| VEHICLE_PAGE_INFORMATION | MAIN | the rail | the car's pages (the 3D car) |
| VEHICLE_PAGE_PARTS | MAIN | the rail | the car's pages (the 3D car) |
| VEHICLE_PAGE_SKINS | MAIN | the rail | the car's pages (the 3D car) |
| VOTE_REMOTE_SERVER | POPUPS | the dialog's page | the generic layout, on a card (a dialog) |
