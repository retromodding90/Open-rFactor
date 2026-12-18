# HUD widgets: a guide for players and widget authors

While driving, every part of the game's HUD is a **widget** the mouse moves, resizes and turns off, as Assetto Corsa's
apps: the stats bar, the tachometer, the MFD, the icons, the message centre, the Automap, Show Seating and the virtual
mirrors. Beside them, **widgets written in [Lua 5.4](https://www.lua.org/manual/5.4/)** draw what the game does not:
a track map, a relative, the pedals, the tyres, a delta to the best lap. A Lua widget is a folder (or a zip) with a
`widget.ini`, its scripts and its pictures; it reads what the player sees and draws in its own box over the HUD. It
never acts on the game.

The port's choice is `~HUD Widgets` (`game/port.h`, on by default on both machines; manual "HUD widgets (port
choice)"). The code: `game/hudwidgets.c` (the game's parts, the layout), `game/hudwidgets_panel.c` (the panel),
`game/hudwidgets_lua.c` (the Lua widgets' life and limits), `game/hudwidgets_text.c` (the readers of `widget.ini` and of
the layout), `game/luabox.c` (the sandbox shared with the menu themes, [MODDING_THEMES.md](MODDING_THEMES.md)),
`game/theme_gfx.c` and `game/theme_api.c` (the drawing and the game's readers).

The five widgets shipped with the program are examples to read beside this guide: `map`, `relative`, `pedals`, `tyres`
and `delta` (below, "The examples"). On the PC they are in `Mods/Widgets` of the Open-rFactor copy, beside the
player's own (below, "Where"); their sources are the repository's `widgets/`.

## Using the widgets

- **The mouse (PC).** Move the mouse while driving: the pointer shows for 3 seconds and a panel slides in at the
  screen's right edge. It lists the game's parts, then the Lua widgets, each with its icon and a switch: a click turns
  one on or off. **Game layout** at its foot puts every part of the game back where the game draws it and turns the
  Lua widgets off. Over a widget its frame shows: drag it to move it; the grip at its bottom right corner resizes it
  (its proportions kept, from half to three times its size). A widget never leaves the screen. Nothing pauses.
- **The free view and the drone camera**: the mouse is the camera's; no pointer, no panel.
- **Greyed rows** are widgets the game does not draw now (Show Seating outside a multiplayer race, a part the
  camera's view has not, the Lua widgets while the HUD is hidden): name, mark and switch grey, the switch still showing
  on or off and still taking a click; the widget shows when the game draws it again. The virtual mirror's switch is
  the game's own (Rearview, the Toggle Mirror key).
- **A Lua widget in red** has stopped (an error, too slow: `log.txt` says why); a click starts it again.
- **The layout** is kept per player profile in the port's own folder: `widgets_data/layout/<profile>.txt` (under `run/`
  beside `rfpc.exe`, or the Open-rFactor copy's; `ux0:data/rfvita` on the PS Vita): each widget's place and height as
  fractions of the screen and its switch. A part never moved has no line there and is drawn as the game draws it, to
  the pixel. The same layout fits another screen size: its fractions do.
- **`~HUD Widgets=0`** (the launcher's display page, "Movable HUD widgets"; on the PS Vita a line `~HUD Widgets="0"`
  in your profile's `rfvita_options.ini`): the game's HUD exactly, no panel, no pointer, no Lua widget.
- **PS Vita.** It keeps the saved layout and runs the Lua widgets turned on in it (a layout file copied from a PC
  works). It has no panel: the front touch is one of the player's controls (it can be bound to a command), so a finger
  on it cannot also move widgets. The program's widgets are its own folder's: `ux0:data/rfvita/widgets` when it is
  there, else the VPK's (`app0:widgets`), since no installer writes the console's game folder; the player's are in
  `Mods/Widgets` of its game folder, as on the PC.

## A widget's folder

A widget is a folder holding a `widget.ini` at its top, its first script (`main.lua` unless `widget.ini` says
otherwise), the other scripts it `require`s, its pictures (PNG, TGA, BMP, JPEG) and its TrueType fonts:

```
Mods/Widgets/
  boost/                 a folder: read in place
    widget.ini
    main.lua
    icon.png             64 x 64, white on transparent (the panel tints it)
    fonts/Barlow-Medium.ttf
  laptimer.zip           a zip: mounted as Mods/Widgets/laptimer/, its widget.ini where it is shallowest
```

- **Where.** Every widget is in **`Mods/Widgets`** of the game's folder: a folder or a `.zip` per widget (a `.7z` is
  not read: pack it again as a zip). On the PC, Open-rFactor's installer puts the program's five there, in the copy it
  makes, and each update puts their new version there; nothing of them is beside `rfpc.exe`. An update writes over
  only the files it put there that are still as it wrote them (`rfpc/install.mods` keeps each one's size and CRC-32): a
  file of theirs you changed is kept, and a widget of yours with the name of one of theirs (a folder of files the
  installer never wrote into, or a zip of that name) is left alone and theirs not put there (`install.log` says so). A
  copy whose earlier build had them in `rfpc/widgets`: the update removes that folder, a file you changed there moved
  to its place in `Mods/Widgets`, the layout unchanged (a widget's line is its name's).
  A zip's base is the folder of its shallowest `widget.ini`, so a zip that holds `laptimer/widget.ini` works as one
  that holds `widget.ini`. A pack of `Mods/Widgets` is a widget and nothing else: it never adds files to the game.
- **The order.** Those of `Mods/Widgets`: its folders, then its archives, each by name (on the PS Vita the VPK's
  first); a folder wins an archive of the same name. A widget whose name (its folder's, its zip's without `.zip`) is
  already listed is not (its line in `log.txt`): give yours its own name. 16 Lua widgets are listed at most.
- **When.** At each entry into a session (the track's load): `Mods/Widgets` is read again when it changed (a pack added,
  changed or taken out; its line in `log.txt` gives the time), so a widget is tried by leaving the track and loading it
  again. Online, `Mods/Widgets` changed is read at the program's next start (nothing is mounted during a session).

## widget.ini

```ini
[Widget]
Name=Boost
Name.fr=Pression de suralimentation
Author=Your name
Version=1.0
Description=The turbo's boost as a bar.
Icon=icon.png
Api=1
Main=main.lua
Size=200,60
Place=0.4,0.8
```

| Key | |
|---|---|
| `Name`, `Name.<code>` | the name the panel shows; `<code>` the game's language: `en`, `fr`, `de`, `it`, `es`, `pt-BR`, `cs` (`Name.pt` serves Portuguese too); without any, the folder's name |
| `Author`, `Version`, `Description`, `Description.<code>` | for the people who read the folder (the panel shows the name and the icon) |
| `Icon` | a picture of the widget's folder, drawn square in the panel and tinted with the row's colour: white on transparent; without one, a letter of its name |
| `Api` | the interface the widget is written for: **required**, 1 today. A number this program does not have: the widget is not listed (its line in `log.txt`) |
| `Main` | its first script, `main.lua` by default |
| `Size` | its size in units at x 1 (below), `300,200` by default; each from 16 to 3840, the height 1080 at most |
| `Place` | where its top left corner is before the player moves it, as fractions of the screen across and down, `0.02,0.3` by default |

A value that is not right (`Size=big`) takes the default and writes a line in `log.txt`; `widget.ini` is read when it
is 64 KiB at most. Its reader is fuzzed (`tools/filefuzz`, target `widget`).

## The widget's life

- Every Lua widget is **off** until the player turns it on in the panel; the switch is kept in the layout.
- A widget on is **loaded with the track** (during its loading screen), and stays through its sessions: a Lua state of its own, its `Main`
  run, then `on_load()`. A widget turned on during the session is loaded then.
- **`on_draw(w, h)`** draws it, once per frame drawn while the HUD shows (not while the player hides the HUD nor during
  an instant replay); `w` and `h` are its size in units (`Size`).
- **`on_click(x, y)`** (optional): the left button pressed and let go over the widget without moving it (4 pixels at
  most), `x`, `y` in its units. A drag moves the widget and is not a click.
- At the next track's load its state is closed and it is loaded anew (its folder read again); nothing is kept from
  one load to the next but its store (`sys.save`).
- An error, a call stopped, its memory exhausted or too slow: the widget **stops alone**: `log.txt` says
  `widget: <name>: stopped: <file>:<line>: <what>; the game and the other widgets go on` with its traceback, and its
  row is red in the panel. A click on its row starts it again.

`log.txt` gives each widget's start (`"Boost" runs (...), its Lua state 21 KiB of 16384 KiB, its start 0.3 ms`) and,
every 30 seconds, the widgets' time per frame drawn (`widgets: their time a frame drawn over the last 2 s (120
frames): boost 0.021 ms, ...`).

## Units and the box

A widget draws in **units**: one unit is one pixel of a screen of 1080 lines at x 1. The program scales the units to
the widget's box: on a screen of 1440 lines a widget of `Size=200,60` at x 1 is 267 x 80 pixels; resized to x 2 by the
player, it is twice that. Draw in `0 .. w`, `0 .. h`: what goes outside the box is cut. Texts follow the scale, never
under 11 pixels on the screen.

## The interface

As the menu themes' ([MODDING_THEMES.md](MODDING_THEMES.md), "The interface"), less everything that acts on the game
or reads beyond what the player sees: a widget has no `ui`, `car`, `game.watch`, `game.setup`, `game.next`,
`sys.mouse`, `sys.cursor`, `sys.screen`, `sys.shot` nor `gfx.view`, `gfx.game_image`, `gfx.loading_picture`.
Positions and sizes are units; colours are strings `"#RRGGBB"` or `"#RRGGBBAA"`, or what `gfx.rgba` gives; texts UTF-8.
A wrong argument is an error of the script (the widget stops).

### gfx

| Function | |
|---|---|
| `gfx.rect(x, y, w, h, colour)` | a rectangle |
| `gfx.gradient(x, y, w, h, top, bottom [, vertical])` | a gradient (`vertical` false: left to right) |
| `gfx.poly({x1, y1, x2, y2, ...}, colour)` | a convex polygon |
| `gfx.line(x0, y0, x1, y1, width, colour)` | a line |
| `gfx.image(file, x, y [, w, h [, colour [, u0, v0, u1, v1]]])` | a picture of the widget's folder; `true` when drawn |
| `gfx.image_size(file)` | its width and height (pixels of the file) |
| `gfx.clip(x, y, w, h)`, `gfx.unclip()` | what is drawn outside is cut (inside the widget's box still) |
| `gfx.text(font, size, x, y, text [, colour [, align [, w]]])` | a text, `y` its line's top; its width |
| `gfx.measure(font, size, text)`, `gfx.fit(font, size, text, w)`, `gfx.has(font, text)` | its size; cut with "…" to fit; the font has every character |
| `gfx.rgba(r, g, b [, a])`, `gfx.alpha(colour, a)` | a colour; with its alpha times `a` |

**Fonts.** `"hud:text"` is the HUD's own font, the one the tachometer and the MFD are written in (`size` its line's
height in units); `"hud:icons"` the HUD's icons font, whose characters are the icons' codes as the game's font has
them. Both are the game's bitmap fonts: their texts are converted to the code page 850 (the accents of Western Europe;
a character outside it is drawn as `?`). `"game:<name>"` is a menu font of the game by its OptionsFont name;
`"fonts/<file>.ttf"` a TrueType font of the widget's folder (at `size` units per em), which draws every character it
has. Pictures and fonts are read once and kept while the widget runs.

### game

| Function | |
|---|---|
| `game.hud()` | the watched car, as the menu themes' `game.hud()` (its fields: MODDING_THEMES.md, "game: what the game knows"); `watched` is -1 for the player's own car |
| `game.inputs()` | the player's controls: `{steer (-1 left .. 1 right), throttle, brake, clutch, handbrake (0..1)}` |
| `game.standings()` | the monitor's order, as the themes' (`{pos, name, laps, best, gap, last, in_pits, player, lap_dist, x, y, ...}`): every field computed for every car, so read it a few times a second, not every frame |
| `game.cars()` | where each car is, in the standings' order, at a fraction of `game.standings()`' cost: `{pos, player, in_pits, laps, lap_dist}` and, once `game.map()` was read, `x`, `y` on the map |
| `game.map()` | the track seen from above from its AIW, normalised (the longer side 1, y down; `metres` one unit's): `path`, `pit`, `sectors`, `cars`; read it once (on the first `on_draw`) and keep it |
| `game.trace()` | the player's laps recorded while driving: `{current, last, best}`, each `{lap, time, samples = {{d, t, speed, throttle, brake, steer, gear, rpm}, ...}}` (a sample every 10 m or 50 ms); emptied at each session. Recorded only while a Lua widget runs. Read it when a lap ends, not every frame |
| `game.session()` | `{active, driving, replay, name, key, clock, race, laps, green}` |
| `game.weather()` | `{air, track, now, forecast}` as the monitor writes them |
| `game.laps(pos)` | the laps the session's results keep for that car |
| `game.track()`, `game.mode()` | the circuit `{name, path, ...}`; `"testday"`, `"quickrace"`, `"weekend"`, `"championship"`, `"multiplayer"`, `"replay"` |
| `game.laptime(seconds)` | "m:ss.mmm" ("" for none) |

### lang

| Function | |
|---|---|
| `lang.tr(english)` | the game's dictionary's text in the player's language, else the English |
| `lang.upper(text)` | capitals that keep their accents |
| `lang.file()` | the dictionary's name (`"French"`) |

### sys

| Function | |
|---|---|
| `sys.time()` | seconds (a monotonic clock) |
| `sys.frame()` | the frame drawn's number |
| `sys.log(text)`, `print(...)` | a line of `log.txt` (`widget: <name>: ...`) |
| `sys.read(file)` | a file of the widget's folder as a string (nil when it is not there) |
| `sys.memory()` | its Lua state's memory and its limit, bytes |
| `sys.date()` | the local date and time |
| `sys.save(key, text)`, `sys.load(key)` | the widget's own store (below) |
| `sys.api`, `sys.widget` | the interface's version (1), the widget's name (its folder's) |

```lua
local C = {}
function on_load()
    C.back = gfx.rgba(14, 14, 14, 176)
end

function on_draw(w, h)
    local hud = game.hud()
    gfx.rect(0, 0, w, h, C.back)
    if hud then gfx.text("hud:text", 24, w / 2, 8, string.format("%d", hud.gear), "#FFFFFF", "center") end
end
```

## The sandbox and the limits

- Lua 5.4.8 with `base`, `string`, `table`, `math` and `utf8` only: no `io`, `os`, `package`, `debug` or `coroutine`;
  `load` takes text only, `dofile`, `loadfile` and `string.dump` are gone; `require(name)` reads `name.lua` of the
  widget's folder. A widget reads its own files only (relative paths, no `..`).
- **Memory**: 16 MiB on the PC, 4 MiB on the PS Vita, for each widget's Lua state.
- **Time**: its first run and `on_load` 1 second at most; one `on_draw` or `on_click` is stopped after 50 ms (a loop).
  On average over 2 seconds, a widget takes **1 ms per frame drawn at most on the PC, 2 ms on the PS Vita**; all the
  Lua widgets together 3 ms on the PC, 5 ms on the PS Vita: past it the slowest one stops. The time counted is the
  widget's whole call: its Lua, the game's readers it calls, its drawing and its `sys.save`.
- **The store**: `sys.save(key, text)` keeps a text under a key from one run to the next (`nil` or `""` takes the key
  out) and gives `true`, or `false` and why; `sys.load(key)` gives it back. One file per widget, in the port's own
  folder (`widgets_data/store/<the widget's name>.txt`), never in the game's folder nor in the widget's; a key is 1 to
  32 of `A-Z a-z 0-9 _ -`, a text valid UTF-8; 64 KiB of texts and 256 keys at most (beyond, `sys.save` refuses). Each
  `sys.save` writes the file whole: save on a change, not every frame. The widget writes nothing else.
- **Online**: a widget is the player's own. A server never sends a widget nor asks for one; a widget changes nothing
  of the session and reads only what the player's own screen can show (its car, the monitor's standings, the map).

## Testing a widget

- Put its folder in `Mods/Widgets`, start a session, move the mouse, turn it on in the panel. Change its scripts,
  leave the track and load it again: the session's entry reads `Mods/Widgets` again and loads the widget anew.
- `log.txt` says when it runs, its memory, its errors with their line, and its time every 30 seconds: keep it well
  under 1 ms (the examples take 0.003 to 0.15 ms, below).
- `sys.log` and `print` write lines of `log.txt`.
- A test run of the port (`autotest.txt`, manual "Platform layer and the port's choices per platform") takes a layout
  file put as the profile's (`widgets_data/layout/<profile>.txt`) with the widgets to try turned on (`w-<name> 7` then
  `- - - 1`, as the panel writes it).

## The examples

| Widget | What it shows | How it keeps its time low | Its time |
|---|---|---|---|
| `map` | the track from above, the cars on it (the player orange, the pits greyed), the start line | the path read once and thinned; `game.cars()` each frame | 0.15 ms |
| `relative` | the three cars ahead and behind on the track, their gap in seconds (in metres before a lap is timed), a lap ahead or behind in colour | `game.standings()` ten times a second, the rows kept between | 0.014 ms |
| `pedals` | clutch, brake and throttle as bars, the steering below | `game.inputs()`: a few fields | 0.003 ms |
| `tyres` | each tyre's three tread temperatures in colour, its pressure and wear | the texts four times a second | 0.018 ms |
| `delta` | the time against the player's best lap at the same distance, as a bar and in seconds | `game.trace()` read when a lap ends; a search by halves each frame | 0.020 ms |

Their time is the average per frame drawn that `log.txt` gives, in a race of 20 cars at Brianza_JR at 1600 x 900 on
the author's PC (an RTX 4090, about 220 frames a second); each one started in 0.1 to 0.2 ms during the track's
loading screen. The manual's "HUD widgets (port choice)" gives the whole frame's cost.

## The interface's stability

`sys.api` is 1. Stable: the callbacks and every function of this guide. A later interface may add functions and
fields; one that changes a meaning gets another `Api` number, and a widget asking for a number the program does not
have is not listed.
