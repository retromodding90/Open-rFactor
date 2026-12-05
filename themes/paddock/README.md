# Paddock: a menu theme of Open-rFactor

Paddock (design B) draws the menus, the monitor and the loading screen as a bright TV studio: white cards on a light
grey floor, a blue accent (`#1D4ED8`), Inter and Space Grotesk, your car in the middle, and the broadcast's graphics. It
is written against the themes' interface 1 (`docs/MODDING_THEMES.md`); every widget it shows acts through the same
functions as the game's own page, and the game's menus stay the default.

## How it lays the pages out

| Pages | Layout | Script |
|---|---|---|
| MAIN MENU | its own (design B's main menu): the car's card (the 3D car, `car.view`, its liveries' arrows, the pointer turns it; team, class, livery, status), the championship to resume, a quick race (the track's map), the driver, the series' strip | `pages/home.lua` |
| MONITORPAGE, MONITORPAGEIRC | its own (design B's monitor): the order as the broadcast's table, the live picture with its cameras and the driver's caption, your car's numbers, the session's buttons, the chat, Leave track and Drive | `pages/monitor.lua` |
| MONITOR MAXIMIZED (IRC) | its own: the weather (drawn sun, clouds, rain), the track's picture, the setup in use, the live picture | `pages/monitor.lua` |
| POST RACE MONITOR | its own: the podium, the classification, Accept | `pages/monitor.lua` |
| CHAT_EXPANDED | its own: the live picture large with the timing tower | `pages/monitor.lua` |
| EXIT GAME | its own: the broadcast's sign-off card, the game's credits rolling | `pages/exit.lua` |
| REPLAY_FULLSCREEN | the replay's picture alone with the REPLAY bug | `pages/replay.lua` |
| The POPUPS layer (every confirmation, name box, message) | a dialog card in the middle of the dimmed page under it | `pages/dialog.lua` |
| The loading screen | the "up next" slate over the track's picture | `pages/loading.lua` |
| REPLAY STUDIO PAGE, RPLAY STUDIO 2, REPLAY STUDIO MAXIMIZED | its own: the replay's picture large with the REPLAY bug, the watched car's numbers beside it, the transport's buttons as drawn signs, the page's tabs, its clip and bookmark tools, the timeline across the bottom | `pages/replaystudio.lua` |
| Every other page | the studio's layout | `studio.lua` |
| (none by default) | a page kept at its own 800 x 600 places, in the theme's widgets: the fallback a layout can use | `generic.lua` |

**The studio's layout** (`studio.lua`) lays any page of the game out again from its model: its large text at the top
becomes the heading (with the track or the car it is about); a row of buttons that open the page's sister pages, the
current one a text among them, becomes a segmented tab control; the settings (spinners, sliders, check boxes as
switches, text boxes) become rows "label ... control", grouped in white cards by the page's own headings, a check box
with its label and its weather spinner staying in one row; the lists become cards, with their headings and, where the
page has them, their sorting buttons as clickable column headings; the pictures of the game's files (a track's picture,
a flag) and the 3D views become media cards; the other buttons become the action bar at the bottom, the one that goes on
(Load circuit, Accept, Join...) in the accent; the options' five presets become a strip under every options page; a page
with the showroom or a list of the vehicles gets the hero card with the 3D car. Nothing is placed by a page's name: the
same rules lay out the options, the garage, the circuit and weather pages, the profiles, the career, the multiplayer's
lobby and settings and the session's pages.

**The frame** (`chrome.lua`): in the menus, the studio's header (the brand, Home and the navbar's three branches, the
open branch's tabs underneath, the profile's badge, Exit); in a session, the session's bar (the session and the track,
the clock with LIVE, the weather, the session's tabs, Leave track); at the bottom of both, the ticker.

## Its own functions (the broadcast's graphics)

- **LIVE bug and the session's clock**: a dark pill in the session's bar with the game's clock and a beating red dot
  ("REPLAY" in a replay); the game's own status word (`*LIVE*`) is used when the page writes it.
- **Ticker**: a crawl at the bottom: in the menus the series, the car, the track and the driver; in a session the
  running order with the gaps. The game's message line takes its place as a news flash (a red INFO tag).
- **The broadcast's table**: each car's three sectors in the session's colours (purple the session's best, green its own
  best, yellow slower), kept by the theme from the splits `game.standings()` gives; the player's row marked, the
  camera's car with a camera sign; a press on a row puts the camera on that car (the game's own press on its grid).
- **Three views of the order** on the monitor: the table, the **starting grid** (two staggered columns of cards, pole on
  the left) and the **TV view** (the live picture large, the **timing tower** over it, the driver's caption); the
  player's choice is kept from one run to the next (`sys.save`).
- **The driver's caption** (a lower third): over the live picture, the watched car's position, name, team and best lap,
  sliding in when the camera changes car, then kept small.
- **The track from above** (`game.map()`): its outline on the home page's quick race card, the cars on it in the TV
  view's corner, on the conditions page and on the monitor's track map pages.
- **The launch**: the home page's "Start a race" goes on air in one press (the race's circuit page, then its LOAD
  CIRCUIT: the game's own two steps); it is the button `themeflow` presses (`ui.region("go", ...)`).
- **The car's facts**: power, mass and engine on the home page's car card, the team's starts, wins, poles and titles on
  the car's pages (`car.sheet()`); the profile's record on the track (`game.records`); the next race as design B's quick
  race card tells it: its opponents, its length, its weather and start (`game.next()`).
- **Podium** on the race's results, **"Up next" slate** on the loading screen, **sign-off card** on the exit page with
  the game's credits rolling (their titles, texts and pictures), the **channel's ident** (the series' logo) on the pages
  that have nothing of their own to show.
- **Weather pictures** drawn from the words the game writes for the sky (sun, clouds, rain).
- **The input test** of the controls' pages: the steering, throttle, brake and clutch as the studio's gauges (each
  gauge's `share`).

## Screens and languages

The six classes of the interface (`sys.screen().class`): stacked (portrait: the car on top, the cards in one column, the
monitor's live picture on top of the order), compact (4:3: the car's card across, three cards under it; the table drops
the team), standard (design B as drawn), wide (the table adds the last lap), very wide and three screens (the interface
in the safe zone, the studio's backdrop with its light columns on the sides). Every size is the design's (1600 x 900)
times `s`, no text under 11 px; rows of the studio's cards get smaller (never under 11 px of text) before anything is
cut. The theme's own texts are in `lang/` in the game's eight languages; the game's texts (every caption, value and row)
come from the game's dictionary through the interface. The fonts cover the eight languages (Czech included).

## Limits

- The port's on-screen keyboard (PS Vita, pad) and the car's Escape menu are not menu pages: they keep the port's look.
- A track without its AIW has no outline: the quick race card shows the track's map picture of the menus, else a
  chequered flag.
- Design B's mileage is not on the home page's card (the interface gives it for an owned car only: `car.sheet().odometer`).
- The home page's "Start a race" loads the race on the current circuit: in a career, the game's own rule applies (a car
  must be owned to race).

## Files

`theme.ini` (its description, `CarView`), `main.lua` (the frame's choice and the dispatch), `style.lua` (colours, fonts,
rounded cards), `widgets.lua` (every widget's drawing and the input: pointer, wheel, pad and keys move a focus over the
widgets and the theme's controls), `chrome.lua`, `studio.lua`, `generic.lua`, `broadcast.lua`, `pages/`, `lang/`,
`FONTS.txt`, `LICENSE.md` (the licences: the fonts are SIL OFL 1.1), `preview.png`.
