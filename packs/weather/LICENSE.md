# The weather sound pack: licence

`weather/` holds the sounds of the port's weather (a port feature, not the game's: manual `docs/PORTING.md`, "Dynamic
sky, clouds, weathers and storms (the port's own)"; the port's choice `~Weather Sounds`). The port reads them from this
folder by default: beside `rfpc.exe` on the PC (copied there by its build), in the VPK on the Vita (`app0:weather`,
unless `ux0:data/rfvita/weather` exists); `~Weather Sounds Folder` (or `WeatherDir` of `rfpc.ini`) names another folder.

| File | What | Played |
|---|---|---|
| `rain_loop.wav` | the rain, a loop (98.7 s) | while it rains, at the rain's strength, muffled in the cockpit |
| `thunderclap1.wav` to `thunderclap8.wav` | thunderclaps of near lightning strikes | the thunder of a bolt under 1.5 km away |
| `rolling_thunder1.wav` to `rolling_thunder5.wav` | thunder rolling in the distance | the thunder of a farther bolt |

All fourteen are mono, 16 bits, 22,050 Hz PCM WAV files.

## Author and licence

The fourteen files were recorded by the project's author, retromodding90, and are distributed under the
**GNU General Public License, version 3 or (at your option) any later version (GPL-3.0-or-later)**, like the rest of
the repository (`LICENSE` at its root). Nothing in this folder comes from rFactor or from any other game.
