# rFactor Vita porting manual (rfvita)

Document for carrying the work on. Last update: 22 November 2026 (errors of substance found by the translation corrected, `docs/translation/content_errors.md`; this header was not kept up to date after 14 November 2026: each section carries its own date, the work of 15 to 21 November 2026 is in the sections so dated). Earlier updates: 14 November 2026 (controls: `nopad` also empties the game's devices, the gap of the game's path without input explained, the PC through DirectInput 8; display and 2D interface, step D2: the interface's area, menus, HUD, mouse, cursor, focus, `Max Framerate`, `display.c`; the simulation's mathematical functions, `simmath.c`: the PC and the Vita compute the same bits; the game's random generator, `gamerand.h`; platform layer `plat.h` and table of the port's choices `port.h`, set per platform for the PC version; controls: the game's 133 commands read with their mode, the game's names in the page, Pause, Time Acceleration, test word `cmd=`; feelers generated from the race model; special effects: backfires, skid marks, smoke, sparks, wall marks, rubber, `GLM_EFFECTS`); 13 November 2026 (physics, phase 2: integrator; tracks: scene, materials and objects; loading of the car models; shaders and render states; menu skins and pit box; catalogue without a cap; car paths of the `.cch`; menus before the track: profiles and PLR, career in the game's format, seasons, cars).

This is not a recompilation of rFactor. It is an **original runtime** (vitasdk + vitaGL) that reads an rFactor 1 installation as it is and plays it on the PS Vita.

> **In this repository: the engine.** The common code (`game/`) and the PC version (`platforms/pc/`, its manual
> `docs/PORTING_PC.md`) are here. The PS Vita's version is in progress and comes soon: its platform layer, its vitaGL
> renderer and its build are not published yet, and the sections about them describe it ahead of its sources.
> `Open-rFactor.exe`, the installer and launcher, is a separate program, closed.

<!-- manual-parts: begin -->
**The manual's files** (21 December 2026). This manual is one text in six files, cut where its chapters are: in one file it was over 4 MiB, the largest text the public release takes. A reference to one of its headings (`PORTING`, then the heading's title in quotes; `PORTING §N` for a chapter) leads to it in whichever file it is (`tools/doc_refs.py` reads them all); `tools/manual_parts.py` says how to merge a branch made before the cut.

| File | What it holds |
|---|---|
| `docs/PORTING.md` (this one) | chapters 1 to 10 and 12 to 17: the project, its rules, the build and the tests, the method, the modules, the formats, the cameras and the sessions, the state, how to go on |
| [`docs/porting/11-1_cars_tracks_controls.md`](porting/11-1_cars_tracks_controls.md) | Chapter 11, first part: the garage and the car's files, the car models and the menus' skins, the catalogue, the tracks and their shaders, the optimisations of the loads, the simulation and the drawing, the memory, the commands, the force feedback, the display and the menus' mouse |
| [`docs/porting/11-2_race_ai_damage.md`](porting/11-2_race_ai_damage.md) | Chapter 11, second part: the opponents, the garages and the grid, the replacements, the contact between cars, the detached parts and the deformation, the player's physics, the AI in the sessions, the pits, the formation and behind the safety car, the player's car under the AI against the real game |
| [`docs/porting/11-3_picture_sound_rules.md`](porting/11-3_picture_sound_rules.md) | Chapter 11, third part: the curved ground, the headlights, the shadows, the mods' shaders, the sound, the mirrors, the sky, the materials and textures, the cockpit's instruments, the AI's blocks, the flags, the race's rules, the pits, the language, the HUD, the menus, the championship and the physics' state |
| [`docs/porting/port-1_crew_sky_rain_lights.md`](porting/port-1_crew_sky_rain_lights.md) | The port's own functions, first part: the PC's finishing touches, the animated pit crew, the dynamic sky, its shadows and effects, the rain on the track and on the cars, the wiper tool, the Car Tool, the headlights' beams and the lit instruments |
| [`docs/porting/port-2_mods_online_scenes.md`](porting/port-2_mods_online_scenes.md) | The port's own functions, second part: the mods' archives and folders, the showroom, the menu themes, the HUD widgets, the change of series, the multiplayer, the pad's steering, the rFm and the career, the AI's plugin point, the large scenes and the track animations |
<!-- manual-parts: end -->

---

## 1. What the project is

| | |
|---|---|
| Port folder | `<Open-rFactor>` (a clone of this repository) |
| C sources | `game` (the Vita's platform: `platforms\vita\src`) |
| PC assets (read only) | `<rFactor>`, your rFactor 1 installation (`GameData`, `UIData`, `UserData`, `rFm`) |
| Vita installation | `ux0:data/rfvita` (copy of the PC hierarchy) |
| Package | `dist\rfvita.vpk` — **program only** |
| Title ID | `RFVT00001`, name "rFactor Vita" |
| Screen | 960×544, internal UI 800×600 scaled |
| newlib heap | 128 MiB (`_newlib_heap_size_user` = `PORT_VITA_HEAP_BYTES`, `port.h`; set in `plat_vita.c`; 160 MiB until 13 November 2026, see "Memory: sharing, safeguards and heavy mods") |

rFactor 1 (2005) is a Windows x86 binary, DirectX 9, closed gMotor2 engine. No sources. The `.veh` / `.hdv` / `.scn` files describe parameters; they do not contain the engine.

The player copies their game. Our code reads these files and replaces three PC blocks:

1. DirectX 9 → OpenGL ES 2 shaders (vitaGL)
2. Miles / Bink → Vita audio (no `.bik` videos)
3. Simulation `dynman` / `hdvehicle` → original `physics.c`, fed by the same keys

---

## 2. Non-negotiable rules

### Clean room

1. Study the **behaviour**: text files, binary formats, PC telemetry, the EXE in IDA.
2. Write an **original algorithm** from these notes.
3. **Forbidden**: pasting, transliterating, "cleaning up" or rebuilding a Hex-Rays decompilation, an IDA listing, or a reconstruction of ISI's source.
4. An IDA address (`sub_483920` as a *search landmark*) is acceptable in the specifications, the manuals and `docs/specs/exe_map.md` (each port function or datum and the game's addresses it follows), never in the code: a comment says in words what the game does. Copying the function's body is not acceptable anywhere.
5. Never extract nor embed assets. Local peeks under `build/peek` OK.
6. Never commit licence material, keys, or anything about copy protection (code, logs, documents).

### Faithfulness

User's target: **exactly like rFactor**.

- Every game constant comes from a file (HDV, TBC, SCN, GDB, PLR, RFM, cockpitinfo, SFX…).
- If a value is not in the files, measure it (telemetry) or note it as *adjusted / uncertain* in this manual, do not invent it silently.
- Check against the PC game. IDA only to confirm a behaviour, not to copy.

### Answers and deliverables

- Every deliverable change produces a VPK (section 5).
- Contribution rules, required checks and pull requests: `docs/CONTRIBUTING.md` (in English).

---

## 3. Useful tree

```
<rFactor>\                       rFactor 1 installation (assets)
  GameData\Vehicles\              .veh .hdv .gen .sfx .tbc .pm cockpitinfo skins
  GameData\Vehicles\cmaps.mas     FONTLCD.BMP, MIRROR.BMP, …
  GameData\Locations\             .gdb .scn .aiw .tdf .cam + track MAS
  GameData\Sounds\                Ambient, Secondary, Default, commentary
  UIData\                         UI.OSC + UIbkgd.mas, UIbttn.mas, UIfont.mas, …
  UserData\<player>\              .plr, career .cch, setups
  UserData\LOG\                   telemetry (rfvita_telem_000.csv)
  rFm\                            .rfm series

<Open-rFactor>\
  docs\PORTING.md                 this file
  docs\porting\                   this manual's parts: chapter 11 and the port's own functions (its files' list)
  platforms\vita\build_vpk.ps1    official build
  dist\rfvita.vpk                 package to install
  platforms\vita\CMakeLists.txt
  cmake\build_id.cmake            build_id.h: identity of the port and of vitaGL for the card's caches
  cmake\sources.cmake             lists of the sources: common, Vita platform, vitaGL rendering (also read by the PC)
  platforms\vita\patch_vitagl.py  vitaGL: sceGxmInitialize (not Vsh)
  cmake\ffmpeg.cmake              FFmpeg (Bink videos): official archive, hash, configure, libraries (also read by the PC)
  cmake\ffmpeg_objs.py            the objects FFmpeg's Makefiles would build (no make on these machines)
  game\                           C11 runtime
  platforms\vita\src\             the Vita's platform layer and vitaGL rendering
  tools\simtest\                  PC physics harness (PHYS_HARNESS): sim.c, build.sh, refs.sh, cmprefs.sh, README.md
  build\peek\                     local scripts (MAS/GMT/fonts/garage)
  tools\telemetry\                telemetry plugin for the PC rFactor
```

The menus were first prototyped in Python (removed on 11 December 2026: git's history keeps it); the real program is the C one.

---

## 4. Player installation on the Vita

The VPK embeds no rFactor file. After installing with VitaShell:

```
ux0:data/rfvita/          (uma0:data/rfvita accepted if ux0 has no UI.OSC)
  UIData\
  GameData\
  UserData\
  rFm\
  Config.ini              the game's language (LanguagesDir, LanguagesFile) and folders
  Support\Languages\      .dic dictionaries (without them: English, as the game)
  log.txt                 created at start-up
  shaders.txt             journal of the programs (created at start-up)
  cache\                  created by the port: compiled shaders, catalogue (see "Loading optimisation"), capped car textures ("Car texture cache", 1.5 GB with RallyWorld)
```

The content of `<rFactor>` can be copied as it is. The folder names stay those of the PC. The `cache` folder is always on `ux0:` and can be deleted at any time: the game redoes everything at the next start-up (slower once).

Without `UIData\UI.OSC`: message "Copie UIData vers ux0:data/rfvita/UIData".

---

## 5. Build and tests

### VPK (required)

The VPK's build comes with the PS Vita's sources, not published yet.

### PC physics harness

Sources in `tools/simtest` (`tools/simtest/README.md`: build, references, your own baseline); the cars are read from the installation named by `RFACTOR_ROOT`:

```
tools/simtest/build.sh game build/sim.exe
RFACTOR_ROOT=<rFactor> build/sim.exe wall
```

The harness has no race model: a feeler missing from the HDV stays off there (`spin_body_feeler_shape` empty in `physics.c` under `PHYS_HARNESS`, since 14 November 2026, "Generated feelers"); the generated feelers are checked in Vita3K (`feeltest`, `walldrive`).

`vehrefs.c` is in the command since 13 November 2026 ("Physics files"): the physics looks for the HDV's files through `veh_ref_find` and for the tyres in the register of the TBCs. The harness's `sim.c` provides `veh_ref_find` and the folder listings on the PC, and makes the register of `GameData\Vehicles` at the start (patch `vehrefs_harness.patch`, to apply to the local `sim.c` and `build.sh`).

`simmath.c` is in the command since 14 November 2026 ("Mathematical functions of the simulation"): the physics calls `sim_sinf`…; the local `build.sh` adds it when the sources have it. The `wall` line did not change; 7 of the 32 outputs of `refs.sh` moved, within rounding noise (details in the section).

`weather.c` is in the command since the weather ("Phase 4: weather"): each mode of the harness starts from a fixed weather (`weather_fixed`: air 20 °C, track 21.5 °C, dry), given again explicitly by `wall` and by the tyre tests (`tyre`); the `weather [veh]` mode finds the check values of `spec_annexes_physique` §6.10 again.

Must still print (the reference of `AGENTS.md`):

```
highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)
```

Corrected on 22 November 2026: this line gave `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.4)`, a reference of 16 November 2026. Since the game's lock rule of the drivetrain (20 November 2026, see "Multibody in double precision on the PC (the game's rule)", **Measurements of the third part**); before: `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` (the shift delay in double, 16 November 2026, night, see "Player physics: end of work item 10 (the game's rule)"), and before that `-221.34 (wall -251.4)` (the starter delay, 16 November 2026, evening, "Player physics: what remains of work item 10 (the game's rule)").

Since the contact between cars (16 November 2026, see "Contact between cars (the game's rule)"); before: `0.183 m, 7 impacts, engine dead 0, final x -221.43 (wall -251.4)`. Causes, read again in the exe: the friction of a contact acts on the tangential relative velocity, with no part along the normal (the first hit makes 14,897 N·s instead of 15,728, and the front corner, left against the wall without the small rebound, gives an 8th impact of 1,105 N·s at the next pass); the mass at 40 Hz counts 0.5 kg more and the HDV's inertia without the tank. Identical approach, wall at the same place; engine intact, body flat.

Since the curved ground (16 November 2026, see "Curved ground (the game's rule)", "Harness"); before: `0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`. The harness's `sim.c` provides two more functions (`track_ground_any`, `track_ground_flagged`: the plane, like `track_ground`). Two causes, both at the level of rounding: the material's relief (the harness's road has `BumpAmp` 0.001 m) computed in the game's form and with its wave number, and the cells of the tyre's ground grid cut along the game's diagonal. The 20 s of wheelspin of the approach amplify these roundings: the place of the wall and `final x` only compare to within 1 m (a grid step multiplied by 1.0000002 moves them by 1.2 m on a flat road); the height, the 7 impacts and the intact engine do not change. With `FLAT=1`: `0.184 m, 7 impacts, engine dead 0, final x -222.58 (wall -252.6)` (before: −221.96, wall at −252.1).

Since the frame of the HDV's feelers (14 November 2026, see "Generated feelers", part 2; correction towards the game decided by the user); before: `0.182 m, 7 impacts, engine dead 0, final x -222.28 (wall -252.4)`. One single cause: a `Feeler…` value of the HDV now receives d, the origin of the 3D model seen from the CG (`spec_collisions_joueur` §4.1), instead of "middle of the wheels on the plane − CG".
- **What moves**: for the Hammer (the harness's wheels: middle at z = −0.0715; `GraphicalOffset.y` = 0.01), the 13 feelers move back by 7.15 cm, and those of the roof and the bottom go up by 1 cm. These are the same values as on the Vita with the real model (measured gap: 0; −0.010; −0.072).
- **Approach**: identical, wall placed at −252.4.
- **Hits**: the same pass (20.66 s) records the front corner, at 16,345 N·s instead of 15,738.
  - Next pass: rear corner 6,259 and side 9,461 N·s (before: 6,331 and 8,972).
  - Then 1,865 N·s (2,512), then three hits of 84 to 204 N·s: 7 impacts.
  - No hit beyond 32 kN·s: engine intact.
- **After**: highest point at 0.183 m (0.182); the car leaves the wall turned a little more (heading 0.62 instead of 0.61 at 21.4 s); `final x` −222.42 (−222.28).
- With `WALL_T` at 19.8 / 19.9 / 19.95 / 20.05 / 20.1 / 20.2 s: 0.183 to 0.186 m, 7 impacts, engine intact in the six cases; `final x` less than 0.1 m from the line before.
- Without `-ffp-contract=off`: `final x -221.26 (wall -251.3)` (before: −221.33).

Since phase 3, multibody (13 November, night, see "Phase 3: multibody"; change of reference accepted by the user with the port); before: `0.064 m, 13 impacts, engine dead 0, final x -238.25 (wall -246.5)`.
- **Height**: the model's origin is placed as in the game, at `GraphicalOffset.y` + the ride height above the ground (Hammer: 0.168 m when rolling instead of 0.064). After the hit it rises at most to 0.182 m, that is 1.4 cm: no climbing.
- **Approach**: the multibody Hammer starts a little faster (26.1 instead of 25.1 km/h at 4 s; shifts at 5.27 / 9.36 / 13.53 s instead of 5.37 / 9.56 / 13.84). At 20 s: 149.8 instead of 147.8 km/h, heading −0.482 instead of −0.484; the wall is placed at −251.3, reached at 152.2 km/h (150.2).
- **Hits**: 15,091 N·s at the front corner (16,643; spec §20.2: 14.9 to 17.7 kN·s), then the same pass records the rear corner (6,453) and the side (9,486) instead of a single hit of 11,041, then 2,281, then three of less than 210 N·s: 7 impacts. None beyond 32 kN·s: engine intact. The body takes the impulse at the height of its CG (the placement's feelers) and stays flat (body up 1.00).
- **After**: the car leaves the wall turning (heading +1.0 at 23 s) instead of running along it: `final x` −221.33, 30 m from the wall at the end of the 6 s.
- With `WALL_T` at 19.8 / 19.9 / 19.95 / 20.05 / 20.1 / 20.2 s: 0.181 to 0.183 m, 7 or 8 impacts, engine intact, the car leaves the wall in the six cases.
- This test found two defects during the tuning: the position correction of the collision pass re-expressed through a non-orthonormal rotation (‖RᵀR − I‖ tripled at each pass, explosion after the hit), then the feelers at the height of the Car's old CG, 7 cm above the body's (the car lay down and climbed to 0.55 m).

Since phase 4, extras (13 November, night, see "Phase 4: annexes"; change of reference accepted by the user with the port); before: `0.064 m, 283 impacts, engine dead 0, final x -245.53 (wall -246.5)`. One single cause, checked by putting back only the old rule in a copy of `physics.c` (the line before then comes back byte for byte): a wheel's buckle no longer has a second random sign on the camber (`spec_annexes_physique` §7.5). The first hit (16,643 N·s, identical) buckles the front right wheel; its camber changes direction, and one draw less shifts the next ones. The second hit is 11,041 instead of 11,137 N·s, the third 2,704 instead of 3,117 N·s and no longer bursts the front right tyre: the car leaves along the wall (heading +0.04), as in the collisions phase, hence 13 impacts and `final x` −238.25. No climbing (0.064 m), engine intact: the Hammer's life is practically infinite (rate 8.5·10⁻⁵ at 5,500 rpm) and no hit exceeds `Engine`. With `WALL_T` at 19.8 / 19.9 / 19.95 / 20.05 / 20.1 / 20.2 s: `engine dead` 0 and 0.064 m in the six cases, the car leaves along the wall (5 to 17 impacts). The other laws of the phase (life, slipstream, 4WD, boost, launch control, the AI's pass, jacks) do not change this line.

Since phase 2, integrator (12 November, night, see "Phase 2: integrator"; change of reference accepted by the user with the port); before: `0.064 m, 13 impacts, engine dead 0, final x -242.71 (wall -250.8)`. Each step of 1/360 s is integrated at the midpoint and the wheels' rotation is explicit: the start with wheelspin accelerates a little more (25.1 instead of 23.8 km/h at 4 s) and the car turns less (heading −0.539 instead of −0.556 after the 1→2 shift); shifts at 5.37 / 9.56 / 13.84 s instead of 5.49 / 9.76 / 14.08 s. At 20 s: 147.8 instead of 146.7 km/h, heading −0.484 instead of −0.502: the wall is placed at −246.5, reached at 150.2 km/h. Hits: 16,643 then 11,137 N·s at 30° (spec §20.2: 14.9 to 17.7 then 11.3 to 13.2 kN·s), engine intact. The third hit (3,117 N·s at the front corner) bursts the front right tyre (10 kPa, `WALLTYRES=1`): the car sinks on that corner, stays leaning on the wall and rubs until the end (283 impacts, almost all under 200 N·s). No climbing: 0.064 m, the height before the hit. Step reductions: 170 attempts out of 9,712, all at the start but one.

Since phase 1, collisions (12 November, evening, see "Phase 1: collisions"; change of reference accepted by the user with the port); before: `0.102 m, 2 impacts, engine dead 1, final x -220.70 (wall -250.8)`. The harness's wall is now a one-way face, turned towards the car, tested by the 40 Hz pass (segments from the CG of the previous pass), and the flat ground y = 0 is also a collision surface, like Brianza's road (`NOGROUNDCOLL=1` removes it: same line). The approach does not change (wall placed at −250.8, reached at 149.1 km/h, incidence of 30°). Hits: front corner 16,928 N·s, rear corner 11,618, front corner 2,837, then the nose rubs along the wall (ten records of 39 to 103 N·s, and the side at 1,424): 13 impacts, one per record. The strongest gives J_d = 8,464 N·s, far from the 32,000 N·s of the failure: **the engine no longer breaks** (spec §20.2: 14.9 to 17.7 then 11.3 to 13.2 kN·s at 30°, `engine dead` 0). The car no longer climbs: 0.064 m, the height before the hit (0.063 m). It leaves at 125.9 km/h and slides along the wall instead of bouncing off it (heading 0.04: it moves away from it at 1.5 m/s), hence `final x` −242.71 at the end of the test's 6 s. With `WALL_T` between 19.8 and 20.2 s: `engine dead` 0 and 0.063 to 0.064 m in the six cases; in the last four, the car, at full throttle and with the steering straight, stays leaning against the wall and rubs until the end (286 to 297 impacts of less than 300 N·s).

Since phase 1, transmission (12 November, evening, see "Phase 1: transmission"; change of reference accepted by the user with the port); before: `0.125 m, 2 impacts, engine dead 0, final x -259.34 (wall -289.4)`. The auto clutch closes at the game's speed (`ClutchEngageRate` × rev factor, 0.38 per second at 6,000 rpm instead of 1): at 4 s, 23.8 km/h instead of 33.7, and the car turns less during the wheelspin in 1st (heading −0.556 at the 1→2 shift instead of −0.616; this is the effect of the game's differential). The upshifts happen at U = 6,045 rpm once the grip is back: 1→2 at 5.49 s instead of 4.84, then 9.76 and 14.08 s. Each shift lasts 0.25 s of neutral and 0.30 s of clutch return, instead of a 1 s ramp. Speed: 146.7 km/h at 20 s (146.5 before), 149.1 at the wall (148.7). The heading at 20 s goes from −0.581 to −0.502: the wall is placed at −250.8. The engine's reaction on the body counts for only 1.2 m in this. Hits: 22,375 then 43,817 N·s; the second, side-on, exceeds the threshold of 32,000 N·s: **the engine breaks again (1)**, and this time in the six variants of `WALL_T` between 19.8 and 20.2 s. The test will be redone with the game's collisions.

Since phase 1, aerodynamics (12 November, evening, see "Phase 1: aerodynamics"); before: `0.130 m, 2 impacts, engine dead 1, final x -259.61 (wall -289.6)`. The body drag takes h_F and h_R at body points 0 to 3 (for the Hammer, 0.65 m in front of the front axle) instead of the hubs: +0.3 % drag under acceleration, heading −0.5814 instead of −0.5820 at 20 s, wall placed 0.2 m further. The two hits are 31,714 and 30,354 N·s, under the threshold of 32,000 N·s (`Engine` 16,000 × `Damage Multiplier` 50 %): **the engine no longer breaks**. The outcome was already a coin toss around the threshold: with `WALL_T` between 19.8 and 20.2 s, the engine stays intact twice out of six before as after. With the heights at the hubs put back alone, the old place of the wall and `engine dead 1` come back. Nothing was tuned to keep 1: the collisions are not yet ported like the game (the user: the car sent into the sky comes from there), and this test will be redone with them.

Since phase 1, tyre (12 November, evening, see "Phase 1: tyre"); before: `0.064 m, 1 impacts, … final x -334.58 (wall -345.3)`. The car turns less during the wheelspin of the start (0.14 instead of 0.20 rad: combined slip, anchor under 47 km/h), then the game's camber thrust on the rigid rear axle makes the heading drift the other way. The heading at 20 s goes from −0.76 to −0.58: the wall is placed at −289.6 and the hit is more grazing (35° instead of 49°), in two impacts. The car leaves sideways and lies down on the rear left wheel (0.130 m): the old `camber_effect` took away up to half of its lateral grip at large camber. Speed at the wall 148.8 instead of 146.8 km/h (radii with the tyre's squash). The outcome of this grazing hit is sensitive (`TIREWEAR=0`: 0.144 m, engine intact).

Since phase 1, brakes and engine (12 November, evening, see "Phase 1: brakes and engine"); before: `0.064 m … final x -380.53 (wall -395.9)`. The engine is stopped at placement and starts after `StarterTiming` (1.5 s for the Hammer): the harness keeps the pedal up until it runs (line `engine running at t=1.59 s`), then full throttle. The wall is still placed at 20 s: the car accelerated for 1.59 s less (146.8 instead of 152.8 km/h at the wall).

Since phase 1, suspension corner by corner (12 November, evening: bump stops, anti-roll bars, CG of the body alone, fuel 0.74 kg/L, see "Phase 1: suspension corner by corner"); phase 0: `0.066 m … final x -377.44 (wall -391.4)`.

Since phase 0 of the physics (12 November, evening: files read like the game, see "Phase 0" below); before: `0.072 m … final x -402.64 (wall -406.6)`. The game's default `MinSpeed` (13 instead of 3, the Hammer's TBC writes none) and the toe counted like the game (half per wheel) change the start and the place of the wall.

Since 12 November (evening), the player is integrated at 360 Hz like the game (`spec_perf.md` §2.3, the user's agreement) instead of 600 Hz; before: `0.066 m … final x -432.23 (wall -436.8)`. The wall is placed earlier because at 360 Hz the car accelerates 1 to 3 % less quickly during the wheelspin of the start (11.1 → 10.7 km/h at 1 s, 45.3 → 43.7 km/h at 4 s, 149.1 → 148.0 km/h at 19.5 s). The internal refinement of the game's step (half steps, step reduction) is not yet ported (`spec_integrateur.md`, in progress).

Since 12 November the player's tyres wear (see "Menu settings", wear): 20 s of full throttle with wheelspin wear the Hammer's rear by 0.24 %, which shifts the wall by 0.3 m and the final position. The height after the hit (0.066 m) and the engine failure are unchanged; `TIREWEAR=0 ./sim.exe wall` (wear off) gives back exactly the old line (`final x -429.33 (wall -436.5)`).

The harness loads the Hammer (`<rFactor>/GameData/Vehicles/Hammer`) on a plane, with an optional wall. `PHYS_HARNESS` exposes `phys_force_gear`. Modes added on 12 November (local harness, not versioned): `wear <veh>` (circles, wear / grip / temperatures every 10 s), `head <veh>` (head movement under acceleration, braking, cornering), `fm <veh> [Type=level…]` (check values of `spec_freins_moteur.md` §8; variables `GDB`, `PIT` in km/h, `BRAKE="v0 v1 T0;…"`, `HEAT="rpm speed;…"`, `AID_Steering_Help=3`…), `starter` (start, stall in gear, restart; `SHIFT=3` for the automatic gearbox). Added with the tyre: `tyre <veh> [gdb]` (check values of `spec_pneu_joueur.md` §8), `slow <veh>` (rest, first gear without pedal, freewheel until it stops, slow corner, braking, start; flags a NaN), `burst <veh>` (front left puncture), `HITLOG=1` for `wall` (the hit frame by frame); `TRACE=1` also prints the heading. Added with the aero: `aero <veh> [gdb] [Type=level…]` (check values of `spec_aero_joueur.md` §13; variables `POSE`, `DIRECT`, `YAW`, `MOTION`, `REST`, `DRIVE`, see "Phase 1: aerodynamics"); for all the modes, `FLAT=1` removes the relief of the harness's road and `WB` changes the wheelbase of the wheels the harness lends (car without `AlignWheels`, NSC: 2.794). Added with the transmission: `trans <veh> [gdb]` (check values of `spec_transmission_joueur.md` §8; `DIFF="A Δ a;…"`, `HELD="from to rpm pedal origin [steps];…"` for the shifts with the wheels held, `SHIFT`, `AUTOCLUTCH`), `tdrive <veh>` (full-throttle start with the automatic gearbox, braking without ABS, new start, manual shifts; `HOLD=-2` holds the heading, `THR` doses the throttle of the starts, `TRACEP="phase t0 t1"` prints each pass; counts the NaNs and the toggles of locks), `creep <veh>` (start at a fixed throttle `THR`); `TRACE=1` of `wall` also prints each gear change. The aids are 0 in the harness (`AIDS=1`: defaults of the game's PLR). The placement of the player modes (`place`) lets the engine start in neutral before engaging first gear. Added with the aids: `aids <veh> [abs abscurve tc sc sh bh guard sr push rev repeat override autopit hold levels]` (see "Phase 1: driving aids"; `V0`, `U`, `THR`, `LVL`, `X0`, `YAW`, `SX`, `SZ`, `RIVAL`, `PUSHGEAR`; synthetic line `LINE`, `LR`, `LW`, profile `VB` or `VBP="s v a"`); for all the modes, `KEY_<key>` (spaces as `_`) gives any key of the PLR to the harness (`KEY_Repeat_Shifts=2`, `KEY_Auto_Reverse=1`…). Added with the collisions: `collide <veh> [incidence]` (check values of `spec_collisions_joueur.md` §21: 150 km/h in neutral against a wall, head-on, 90 by default, or to the left; `V` in km/h, `GAP` and `PHASE` place the wall; prints the player's feelers, each record of each pass and the state 0.3 s after; `STEPLOG=1` the steps that follow the hit); the harness's wall is a one-way face and the ground y = 0 a collision surface for the player's pass (the harness's `track_feelers`; `NOGROUNDCOLL=1` removes the ground).

Added with the inventory of the cars (13 November, see "Inventory of the installed cars"): `inv [folder]` reads **every VEH** under the folder (`GameData/Vehicles` by default, sorted without case) as the player's car, then leaves it 3 s at rest (`INV_SECS`); `INV_START`, `INV_COUNT` take a slice of the list, `INV_GREP` a substring of the paths, `INV_REST=0` skips the rest; with `MBCHECK=1 MBVEC=1`, the vector form is checked to the bit at each solve of each car (total at the end of the report). About 3 cars per second with the check: 15 minutes for the 2,584 VEHs. The mode's code is in `build/simtest/inv_mode.patch` (to apply to the harness's `sim.c` once `phys_load_notes` and `phys_harness_mb_shape` are in `physics.c`).

Added with the force feedback (14 November, step D1, "Commands and force feedback of the PC, common part"): `ffb [veh]` writes the steering force step by step on a known case (the Hammer, the keys of `UserData/Controller/LogitechG27.ini` or `FFBFILE=`, start, full throttle until 6 s, then `STEER` to the right until 12 s and to the left until 16 s; `FFBSTEPS=1` adds each step of 1/360 s) and redoes the worked example of `spec_pc_entrees` §5.5. It compiles with `ffb.c`: `./build.sh ../../src sim_ffb.exe -DFFB_MODE ../../src/ffb.c`; the mode's code is in `build/simtest/ffb_mode.patch` (guarded by `FFB_MODE`: the standard command does not change).

### Telemetry of the real game

Plugin: `tools\telemetry\rfvita_telemetry.cpp`, built against `tools\telemetry\rf1_plugin.hpp`, the game's plugin interface written for the project (its exports, the internals plugin's virtual functions in the game's order, the records' layout with the members the recorder reads; no SDK needed since 26 November 2026). Build: MSVC for x86, the line at the top of the file; the DLL goes into the installation's `Plugins` folder.

Known output: `<rFactor>\UserData\LOG\rfvita_telem_000.csv` (rFactor Hammer).

Analysis scripts: `build\simtest\telem_*.py`.

Use it to calibrate physics / consumption / temperatures, not to "read the EXE".

### The trailer's tools (test words) (25 November 2026)

Port tools written to film the port's trailer offline; they read the simulation and write nothing to it (a race filmed
with them gives the same `carlog` lines as the same race run headless: 19,200 lines compared, identical).
- `rec=NAME,T0,T1` (`main_drive_tests.c` `rec_frame`): the 3D view of every frame whose session clock is in [T0, T1], read before the
  HUD (no HUD, no names over the cars), raw RGBA8 rows from the bottom, in pieces `<port dir>/rec/NAME_0001.rgba` of
  `recchunk=N` frames (300), each renamed from `.part` once full so that another program can compress it while the run
  goes on; `recstep=N` keeps one frame in N; `recquit` ends the program at T1. With `steps=1` each frame is a 1/60 s
  step, so the pieces play at 60 frames a second whatever the machine's rate. On the PC the read-back goes through a
  buffer of the system's cached memory (rfpc `vk_frame_copies.c` `vkg_read_pixels`).
- `campath=FILE` (`race_cameras.c` `race_test_campath`): keys `T MODE EX EY EZ TX TY TZ [FOV [EASE]]` on the session's clock,
  in the world (`w`) or in the watched car's space (`c`, the car's forward is -z); a Catmull-Rom curve through a shot's
  keys; `EASE 1` starts a shot (its first segment eased, and the curve never reaches into the shot before or after).
  Since 26 November 2026 the path is read at the frame's drawn clock (the session's clock plus the lead of the drawn
  poses, `follow_lead`: the clock its car's keys are placed on, as `cameras_frame` moves the game's cameras), and a
  segment never takes as a neighbour a key of the other space than its end beside it. **The cameras that "lag a car at
  speed"** in the trailer's first takes (24 November, the roadmap's "Found while filming the trailer") were that: a
  world key (the grid seen from the pit wall) beside the car keys of the next shot weighs -s (1 - s)^2 / 2 in the
  curve, so the camera keyed 7 m ahead of the car ran up to 23 m ahead and 14 m aside of it as the car went away from
  the grid, into the grass of the first chicane, and came back by the segment's end (`EASE 1`, 25 November, had
  removed it from the shots that set it). The game's own cameras never lagged: with the test word `camlog` and a line
  a frame of the eye in the drawn car's axes, the TV cockpit, the nosecam and the four onboard cameras of the F1 2000
  mod's Arrows at Brianza_ItalianGP at up to 85.9 m/s (309 km/h), the player's car under the AI and an AI car watched,
  hold their eye to 0.1 mm and their line of sight to 0.3 mrad of the car's axes, before and after (cameras and car
  drawn at one pose since 18 November, "Cameras and car drawn at the same pose (the game's rule)"). Measured again
  with the trailer's words at Brianza_JR and a path without `EASE` (its car keys 7 m ahead of AI car 3): before, the
  eye 8.4 to 22.7 m ahead of the car and up to 14.1 m aside between 16 and 23 s; after, 6.0 to 7.2 m ahead, on its
  axis. With the F1 2000's car at 264 to 285 km/h (a world key at the grid, then car keys 7 m ahead): before, up to
  41 m ahead of it and 42 m aside; after, 6.1 to 6.8 m ahead, as keyed. Pictures outside the repository,
  `captures/cameras_costs/task1_cameras/`.
- `wsteps=C0,T:C,...` (`race.c`): the sessions' weather a GDB block (mode 5) from conditions C0, a step C at each
  weather time T.
- `watchcar=N`: the cameras follow AI car N; `carlog`: each car's speed and place every quarter of a second and the
  pieces knocked off as they appear; `camfixnow`: `camfix`'s camera from the grid on (an outside camera draws every
  car whole).
- `skytest=C,K,S,A` with A ≠ 0 aims the periodic bolts toward the azimuth A (±12°); `skyfrom=T` holds `skytest`'s
  lightning back until the clock T; `testpriv` with `testday`: the private Test Day (an empty track).
- `expolog=S` (`sky_post.c` `sky_post_test_log`, PC): a line of `~Auto Exposure`'s measure in `log.txt` every S
  seconds of the frames' times ("The exposure's journal").
- `skylayers=M` (`sky.c` `sky_test_layers`, `track_sky.c` `track_test_sky_layers`): the sky's layers left out of the
  pictures, bit 1 SKYBOXI's own meshes (all but the SKY dome: distant scenery, horizon, the track's painted clouds),
  2 the middle layer, 4 the high layer, 8 the low layer (the volume); `skylayer=MC,MK,HC,HS`: the middle layer's
  coverage and kind, the high layer's coverage and streaks forced (−1 the session's regime's). The load's line
  `sky: SKYBOXI's own meshes` names each mesh that follows the camera besides the dome (file, materials, maps,
  blending) and how far and how high its vertices stand (degrees over the ground's horizon), which tells a painted
  cloud layer from the scenery at the horizon.
- `wingshots=T1,T2,...` (`main_autotest.c` `wingshots_frame`; "Soft pieces in the replays and at the monitor (port choice)"): a
  picture of the screen at each moment of the time drawn (the session's clock live, the replay's time in a replay),
  up to 32, in each place the run passes through: in the car (`<port dir>/ws_live_II.tga`), at the monitor (`ws_mon`,
  its picture over the whole screen), in an instant replay in the car (`ws_inst`), in the monitor's (`ws_monrp`), in a
  file played in the studio (`ws_file`); each place takes each moment once, the player's soft pieces as drawn in the
  log (`wingshots: PLACE K soft: ...`); the run records. With `viewat=` (and `camfix=swing camfixnow`) every place is
  seen from the same point of the watched car (at the monitor its swingman camera on the player's car).
  `wingstudio=S`: at the session's clock S the session is left, its
  `.Vcr` played in the studio (its clip on the swingman camera, the studio's picture over the whole screen) from 1 s
  before the first moment; the program ends 30 frames after the studio's last picture. `softrerun`: the replays run the
  soft pieces again instead of drawing their records (the way before 25 November 2026).
- `carsolo` (26 November 2026, the site's car seen from above; `track_draw.c` `track_test_car_solo`, `race_cameras.c`
  `race_test_car_solo`): the main view draws the cars alone (no sky, scene, crew, effects, shadows' and beams' passes,
  no fog, the AI cars left out) over a background black and white in turn from one picture to the next; the near plane
  8 m short of the watched car and its meshes at the detail of a camera 4 m away whatever the camera's distance; the
  view's up the car's rear (+z), so that a camera over the car shows it in its own frame, nose down. With a `campath=`
  key in the car's space (`0 c 0 246 0 0 0 0.3 1.2`: 246 m above it, a 1.2 degree lens, almost an orthographic
  view), `camfix=3 camfixnow` (an outside camera: the cockpit view draws the player's own car apart) and
  `rec=NAME,T0,T1`, a pair of pictures over black and white gives each pixel's colour and coverage:
  `tools/matte_pair.py` makes the cut-out (PNG with alpha), the renderer's own anti-aliasing kept. The site's
  `site/media/car-top.png` was made so: `race drive log track=Brianza_JR rfm=OWChallenge06.rfm veh=form06_07.veh
  opponents=0 nopad steps=1 starttime=720 camfix=3 camfixnow carsolo campath=topcam.txt rec=car,30,30.25 recquit`,
  a window of 760 x 1200, the car on its grid slot at noon. Without the word nothing changes (the smoke's `sim` lines
  are the reference's).
- `menushots=F1,F2,...` and `spinyaw=DEG` (26 November 2026, the showroom's pictures; `main_cmdtest.c` `menushots_frame`,
  `spin_showroom.c` `spin_test_yaw`): with `page=`, the screen written to `<port dir>/menu_NN.tga` at those frames of the menus
  the test holds (the pages open at frame 40; `veh=` picks the series' car at frame 30, so that the showroom shows it);
  the showroom's turntable held at DEG degrees (the same view of the car from run to run). Example: `log nopad
  rfm=Panoz.rfm veh=EspGT_CoupeRed.veh page=MAIN+MENU spinyaw=150 menushots=250`.
- `vehs=A+B+C`, `vehstep=N` and `skin=NAME` (28 November 2026, the showroom's pictures; `main_cmdtest.c` `vehs_frame`, `apps.c`
  `apps_test_skin`): with `page=`, the series' cars A, B, C (VEH file names) picked one after the other from frame 30,
  one every N frames (120 without `vehstep=`), so that the showroom loads each car after the one before as a player
  going through the list does; `skin=NAME` picks at frame 35 the selected car's skin whose file name (without folder and
  extension) is NAME, as a line of the skin list is. Example: `log nopad rfm=Shift_Street.rfm page=MAIN+MENU
  vehs=F12_Berlinetta_04.veh+360_Modena.veh+Qashqai_2.0.veh spinyaw=150 menushots=140,260,380`.
- `matsurvey` and `matsurvey=PART` (28 November 2026, a big mod's materials; `apps_surveys.c` `apps_material_survey`, `spin_survey.c`
  `spin_survey_begin` / `spin_survey_end`, `shaders.c` `shader_survey`): with `rfm=`, every car the series accepts is
  loaded as the showroom loads it (`spin_sync`), one a frame of the menus the test holds (the renderer gives a model's
  memory back at the frame's end), the run ending after the last; `PART` keeps only the VEH whose path holds it (or
  one of several parts joined by `+`, 3 December 2026).
  `<port dir>/matsurvey.txt` gets, for each car, each of its materials once (by name; the showroom scene's left out):
  every level from the highest `ShaderLevel` allows down to the one drawn, why each was passed over (no GFX block of
  the name, a block the game does not create, a mod shader's files not found, its assembler not translated, the
  compiler's refusal, a family's program not made), the drawn shader and its program (the mod's, the port's family,
  none); the drawn level's stages, each with its map not found, found and not read (5 December 2026), no texture named,
  or no sampler of the port reading it in a mod's program, and a stage whose number in the file is not its rank; a material drawn with an earlier GMT's
  definition (the registry by name) with its own base map and the one drawn; a cube stage whose file is not a cube map;
  the texture files not found, and those found and not read with their kind; the showroom shadow's word (`DYNAMIC` or not) and the car's own receiving parts; a line
  of counts. At the end, for each cause, the cars and the materials it touches (also in `log.txt`). Example: `log nopad
  rfm=Shift_Street.rfm matsurvey`, in a window (the programs are made by the renderer: `Headless` has none).
  With `matrain` (3 December 2026; `spin_rain.c` `spin_rain_report`, `shaders.c` `shader_rain_kind`; `matrace` implied), each
  race model's rain on the cars (`~Rain Car Wetness`: its exposure made, or read from the cache, as a session's load
  makes it): a line of counts (its materials by how their draws take the rain: their own program, the rain drawn over
  them, none; the lights that take no water; its parts dry by their exposure, outside and in the cockpit's view, and of
  the outside ones those facing up over the body's middle; the cockpit open or closed, with the sky over the driver
  (the eye, the cockpit camera's or the wheels' centre's, and how many of the 61 directions within 30 degrees of the
  vertical meet a face drawn toward it, and any face); the cabin's glass and how much of it holds the windscreen's
  water) and a line of the materials of each cause (their shader, blending, alpha test and
  mean exposure); at the end the cars and materials of each cause ("Rain on the cars (the port's own, after a clean-room
  spec)"). `matrainonly`: that alone, the showroom's model not loaded (half the time over a big series); `matfrom=N`:
  the accepted cars before the N-th left out (a survey cut short, taken up again).
- `partsurvey` and `partsurvey=PART` (5 December 2026, the showroom's cars with a part missing; `apps.c`
  `apps_part_survey`, `spin_draw.c` `spin_parts_begin` / `spin_parts_end`): with `rfm=`, each distinct GEN of the cars the
  series accepts (the VEH's folder and its `Graphics=` value: a car's liveries share it) loaded as the showroom loads
  it, in the showroom picked (`--Showroom`) or the series' own, one a frame of the menus the test holds, the run ending
  after the last; `Headless` is enough (no picture is needed). `<port dir>/partsurvey.txt` gets for each car the meshes
  its GEN draws, their parts and those the showroom draws at its 5 m, then each cause met with its meshes: a mesh a file
  of the showroom's lines gave though the car's own part of the window (its GEN's folders and archives) holds another
  of that name (other bytes: the same archive opened again by the GEN is the car's own), a mesh not found, not read as
  a GMT, the GEN's `SearchPath` and `MASFile` lines whose folder or archive was not found (until 7 December 2026: the
  lines the window had no room for, 16 folders, 16 archives), a mesh or a part without a triangle; a part not drawn: its instance switched off, a visibility mask the
  run has not, the cockpit's view only, blended without a texture, outside its LOD at 5 m with no other level of its
  instance drawn there, or with another drawn (the game's LOD, not a loss). At the end each cause's cars and count
  (also in `log.txt`). Example: `log nopad rfm=Shift_Street.rfm partsurvey` with `--Headless 1 --Showroom "<pack>"`.
  Since 16 December 2026 three more causes, the game's rules ("A car's instance line without MeshFile: its keys read
  whole"): a line holding `MeshFile=` that loads no mesh by the game's key rule (a token written before the key, no
  value), a mesh read without being drawn by the `Render=` or `Visible=` of its own line, or by its instance's
  `Render=`; and a fourth, the game's LOD: a part whose `LODOut` is not past its `LODIn`, drawn at no distance
  (`lod_never`; "What each cause of partsurvey is against the game"). With the port's choice `~Compound Tyre Meshes`
  a fifth: a compound tyre of another compound than the first, which the census mounts (`cmp_other`; "Compound tyre
  meshes (port choice)"). `carsurvey` runs the same census on each race
  model it loads (a `parts:` line of counts in each car's block, the totals by cause at the end; a model loaded
  already for an earlier car gives its census again), and
  `tools/carsurvey_parts.py` makes the table by series of one run, or of two with the cars whose counts changed.
  `partlist` (with either survey): a line for each MeshFile request of a model, its instance and what became of it
  (its parts drawn at 5 m, or why none is), then a line for each instance with its meshes asked and drawn.

### The port's telemetry (test word `telem`) (18 November 2026)

The counterpart of the real game's plugin, to compare the two cars recording against recording. With the word `telem` in `autotest.txt`, while the AI drives the player's car (Toggle AI Control), the port writes at each AI tick (1/40 s, after the general pass) one line in `<own folder>/UserData/LOG/rfvita_telem_NNN.csv` (the own folder) (first free number): **same columns, same units, same formats** as `rfvita_telemetry.cpp` (`ai_walk.c` `telem_row`, `physics_state.c` `phys_telem`).

What the game puts in `TelemInfoV2` for a car of type 1, read in the exe (copy `p1_susp`, outputs `tl6.txt` to `tl14.txt`):
- **Rate**: `sub_4625A0` calls `sub_460E80` after the step; the player's car in type 0, one step out of 4 (90 Hz, dt 1/90); in type 1, at the step of the general pass (c ≡ 0 mod 9: 40 Hz, dt 0.025). The real game's recordings show it: dt = 0.0111 before the switch, 0.025 after.
- **Filling**: `sub_596F10` → `sub_596BA0` (the body) and, in type 1, `sub_596B60` (the wheels), all from the 40 Hz AI object (vehicle + 4):
  - position: the object's point, **its CG** (world; checked in the garage: 150.056 / 8.244 / −25.748 in the port against 150.055 / 8.243 / −25.747 in the game); velocity, acceleration (forces of the last pass / mass, gravity included) and rotation **in the car's axes**; orientation matrix by rows;
  - throttle, brake, steering: those the AI's physics took (the throttle is the pedal of the last pass: the smoothed accelerator brought through the limiter's range, the governor's during a gear shift, since 18 November 2026, `spec_ai_physics` §27; brake from the pedal, steering command between −1 and 1); gear engaged, 0 during a shift; clutch 0; engine revs and "clutch revs" = the object's engine speed × 9.5493; max revs not written (0); steering effort 0; the object's fuel;
  - each wheel: rotation speed (rad/s, **negative when rolling forwards**), "deflection" = the probe's compression (effective radius − distance to the ground, negative in the air; field +0x7C of the wheel), load (after anti-roll bars, bump stops and `AISpringRate` compensation, before the tyre), "lateral force" = component on the car's x axis of the tyre's force (coupling included), grip g, wear; ride height, brake temperature, pressure and tread temperatures **0**.
- The water and the oil (outside the recording's columns) come from the full model, frozen under the AI.

**Conditions of a test** (PC, `--Headless`, sound at 2 %): a test folder made of the caches of `runsmoke` and of a **copy** of the real game's `UserData` (only read; profile, PLR, `tempGarage.svm`, without the recordings), and the words `drive log nopad telem steps=1 opponents=0 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@4`: practice 1 of a weekend, green at 30 s, the car handed to the AI waits in the garage as in recording 015. `--QuitAfter 40000` gives 10 min of session (8 laps) in 12 s. The comparison tools are local, outside the repository (`telem_cmp`: projection on the AIW's line, alignment by lap distance, corners, braking points, slips, vertical movement, kerbs, PNG graphs).

### Vita3K (testing on the PC)

Use a Vita3K instance of its own (pref-path `pref\` beside its exe). Data: `pref\ux0\data\rfvita`, with links (junctions) to `GameData`, `UIData`, `rFm`, `Music` of `<rFactor>` and a copy of `UserData`.

```
<Vita3K>\Vita3K.exe <Open-rFactor>\dist\rfvita.vpk   (installs + starts)
<Vita3K>\Vita3K.exe -r RFVT00001                (starts again)
```

- **OpenGL renderer required** (`backend-renderer: OpenGL`). In Vulkan, the first `vglSwapBuffers` goes through then the second waits forever: black screen, frozen menu (seen on 9 November 2026). In OpenGL: 60 FPS in the menu.
- `log-level: 2` in this instance; the trace level (0) drowns the log and slows the emulator down.
- `log.txt`: at each start, the journals of the three previous starts remain (`log_1.txt` the last, `log_3.txt` the oldest; `shaders_1.txt` to `shaders_3.txt` likewise). `log_line` opens / appends / closes at each line. Vita3K writes to disk only when the file is closed; a descriptor kept open left the log empty.
- 3D rendering imperfect under Vita3K, correct on a real Vita (seen on 9 November 2026, Vita3K v0.2.1 4170):

  | Setting | Result |
  |---|---|
  | Vulkan + `memory-mapping: double-buffer` | stuck at the 2nd `vglSwapBuffers`, black screen |
  | Vulkan + `memory-mapping: disabled` | 60 FPS, correct UI, white 3D (showroom) |
  | OpenGL | 60 FPS, everything shows, colour noise (pink / green / rainbow) on windows, headlights, cockpit, track scenery |

  A test build that decoded the DXT on the CPU (RGBA upload) kept the same noise on these surfaces: the `glCompressedTexImage2D` path is not the cause. The surfaces affected are mostly those with blending / alpha. Do not "fix" the game for Vita3K without confirming it on the console.
- **Cause found: vitaGL's fixed lighting shader** (`GL_LIGHTING`). Turning the lighting off makes the 3D right (without shading). Turning off only `GL_COLOR_MATERIAL` or `GL_NORMALIZE` changes nothing; limiting ambient + diffuse to 1 neither (it is not an overflow).
- **Compatibility mode**: the vitaGL implementation (`gfx_vitagl.c`, `enable_compat`; before step A2 `glview_enable`) replaces `glEnable` for the lighting, the fog, `GL_COLOR_MATERIAL` and `GL_NORMALIZE`. At start-up it reads `ux0:data/rfvita/vita3k.txt` (words: `nolight`, `nofog`, `nocolormat`, `nonormalize`). Without this file, behaviour identical to `glEnable`: **never copy `vita3k.txt` to the console**. The Vita3K instance contains `nolight`.
- In the menu, START opens EXIT GAME (the credits) and quits from that page (see "Menus: navigation"); in Vita3K, START = Enter key, Circle = C, Cross = X.

---

## 6. IDA method (behaviour only)

### Database

- Your own disassembler database of your own copy of `rFactor.exe` 1.255; work on copies for headless scripts (never write to the master during a batch)
- EXE: 32-bit PE, VC++, `WinMain` `004661E0`, `.text` `00401000`–`00673000`, ~9,227 functions, little RTTI
- What you read stays on your machine: only prose specifications enter the repository (`docs/specs/`), never decompiled code or listings

### Headless

```
idat.exe -A -S"script.py" -L"log" copy.i64
```

Always work on a **copy** `.i64`. Research scripts and outputs stay local, outside the repository.

### What we note

A behaviour note, for example:

> For each pit p from 0..51: occupied → PDOOR%02d off (neither draw nor collide), PTENT%02d and PITBOX%02d(p+1) on; free → the reverse.

Then we implement that in `track.c` with our own structures.

### What we do not do

Open Hex-Rays and rewrite the function in "clean" C. Even if it compiles, it is a reproduction of the engine.

### Original modules (landmarks, not to port)

`game.cpp`, `vehload.cpp`, `hdvehicle.cpp`, `dynman.cpp`, `tire_manager.cpp`, `weather.cpp`, `pitcrew.cpp`, `searchgrid.cpp`, `render.cpp`, `camera.cpp`, `sound.cpp`, `O_OSC.cpp`, `Replay.cpp`, `NetComm.cpp`…

PC libraries: d3d9, dinput8, mss32, binkw32, ws2_32.

Formats announced in the files: `GMOTOR_MAS_2.00`, `GMOTOR_GMT_2.02`, `GMOTOR_GMT_2.20`.

---

## 7. Runtime conventions

- C11, `-Wall -Wno-format-truncation -O3 -mcpu=cortex-a9 -mfpu=neon -fno-math-errno` (`-Wno-format-truncation` since 14 November 2026, like the PC: "Path buffers: `PATH_CAP`")
- One module = one `.c` + `.h`. No C++ in `game` (except linked stubs).
- Paths: `find_ci` / `walk_find` — the Vita's FS is case-sensitive, rFactor is not.
- Text: INI/OSC keys often case-insensitive (`strcasecmp`).
- Unknown keys: **ignore**, do not crash (more recent mods).
- Vita memory: 512 MB shared. Tracks: one LOD, textures reduced on the fly, no mandatory PC tool.
- **Car / model** coordinates: `+x` left, `+y` up, `+z` rear. `phys_pose` rot **column-major**.
- Track world: the game's space (left-handed, +y up); the GL view mirrors it for OpenGL.
- Yaw ≈ 0: facing the pit lane.

UI colours: `RGBA8(r,g,b,a)`. Bright magenta (R≈255, G≈0, B≈255) → transparent in `image.c` (`image_decode`: UI, HUD, dials, blots). The material stages' maps (cars and tracks) do not have this global magenta: they take the game's colour keys of their stage (`image_stage_key`, `image_stage_keys`; see "Texture transparency of every image format (the game's rule)").

---

## 8. Chain of files (plug-and-play contract)

### Car (example `GRY_06.veh`)

```
.veh  →  .hdv  .gen  .sfx  Upgrades.ini  .cam  cockpitinfo.ini  livery .dds
.hdv  →  engine, gearbox, tyres, .pm, damage: paths relative to the HDV's folder
```

A file named by the VEH (`HDVehicle`, `Graphics`, `Spinner`, `Upgrades`, `Cockpit`…) is looked for like the game does (`sub_476440`, `spec_shared.md` §1): default extension added if the name has no dot; the name (which may carry a relative path, `rF3\rF3.gen`) is tried in the VEH's folder, then in each parent **up to `VehiclesDir` included**. Nothing above, no search of the name alone (`veh_ref_find`, `fsutil.c`; `veh_ref` in `spin.c`, the catalogue's `Upgrades` in `content.c`). The HDV's internal references (engine, gearbox, TBC, damage) are in `physics_files.c` and `physics_load.c`.

### Finding the files of a scene (GEN, SCN) and "Shared" files (`spec_shared.md` §2 and §3)

The track (SCN) and each car (its rewritten GEN) are scene files. Each has **its own search window**, made of its `SearchPath=` and `MASFile=` lines in the file's order; the game empties it at the end of the file. A car's MAS files therefore serve neither another car nor the track.

- `SearchPath=`: relative to the game's folder; otherwise relative to the base folder (`TracksDir` for a track, `VehiclesDir` for the showroom, none for a car in a race). `.` is the base folder. A missing folder or one already present is ignored. In a GEN, `<VEHDIR>` stands for `VehiclesDir` (the game's folder, `ConfigOverrides` included).
- `MASFile=`: relative to the game's folder, otherwise to each `SearchPath` already given, in order.
- A file asked for (mesh, texture): the name relative to the game's folder, then each `SearchPath` folder, then each MAS (base name, the ASCII letters without case). **The folders come before the MAS files.** Nothing else.
- Showroom: `vview.scn` is copied at the head of the spinner's GEN; its `SearchPath=.` and `Showroom.MAS` open the window.
- `cmaps.mas` is listed by the GENs; for the dials, the port adds it at the end of the window if the GEN does not list it (the game opens it separately for the instruments, `sub_485650`).
- **No implicit shared folder.** `GameData\Shared\` is the `ShadersDir` (the engine's shaders). The rFms have neither `SearchPath` nor `MASFile`. A mod that adds common files declares them in its GENs or SCNs, for example `SearchPath=<VEHDIR>MonMod\Shared` then `MASFile=MonMod\Shared\Commun.mas`: the port finds them without change. Before 12 November, such a `MASFile` (relative to a `SearchPath` that is not a parent of the VEH) was not found: the port ignored the GENs' `SearchPath` lines and looked for the MAS files by going up from the VEH.
- **Texture register**: the game first looks for a material texture by its name among all those already loaded; the first one loaded serves everybody. The port thus shares the material and livery textures between the loaded car models (player, AI, safety car; reference counter). Remaining gap: the track keeps its textures apart (the game shares it too).
- MAS members: read at the position and with the compression flag of the directory (§10); a member stored without compression is read as it is.

The bytes of a name and their case (a stage's texture, a MAS member, a loose file): "Names with a byte above 126: a stage's texture, a MAS member, a loose file (the game's rule)" below. The window's size and the keys of a GEN's lines: "The scene's window without a bound, and its keys as the game reads them" below.

Code: `MasSearch` (`mas.c`), `open_window` / `pull_named` (`spin.c`), `g_files` (`track.c`). Proof on the PC: `build/peek/shared_check.py` (local, not versioned) lists for each VEH the MAS files, meshes and textures not found with the port's old rule and with the game's; `--tracks` does the same for each SCN, `--tiles` lists the repeated textures.

### The scene's window without a bound, and its keys as the game reads them (7 December 2026, `spec_shared.md` §2.2)

Found with Virtua_LM's GTPC (410 VEH, 233 distinct GENs): 168 of its models showed no part. Its `PTC_GEN.gen`, which
383 of the VEH use, holds the archives and meshes of every model, each line behind the model's tokens
(`<IF_AR2>MASFile=Prototype_C\Alba\AR2\ALBA.mas`, `<IF_LC182><NOTSPIN>MeshFile=<EXTRAVA> ...`); a car's upgrades define
its own tokens (`GEN=<IF_M382>=""`) and leave the others undefined.

**What the game does** (read in the executable):

- **No bound.** A scene's `SearchPath` folders and `MASFile` archives are two linked lists (`sub_5CA540` adds a folder
  at the tail, `sub_5D0470` opens an archive and `sub_5D0410` adds it at the tail); nothing counts them. Only a name's
  length (256 bytes) and a line's (1,024 bytes) are bounded.
- **The key.** `sub_5DDD60` (with `sub_5DD9F0`, `sub_5DDA60` and `sub_5DDB10`) reads a key on a line: on a line of a
  single `=`, the key is the whole text before it and the value the rest of the line (empty: no key); on any other line,
  `KEY=value` pairs in order, a value up to its blank and the next key from there to its `=`. The key is compared whole,
  without case. `sub_5DFD30` asks it for `MeshFile` and an instance's other keys, `sub_5E0AF0` for `MASFile`;
  `SearchPath` is read by `sub_5DDB60`, the line's first key whatever its number of `=`. A token the car does not
  define becomes `unknown_token_<name>` (`sub_58C300`), so that `unknown_token_IF_AR2MASFile=...` is a key of another
  name: the line opens nothing, and a `<IF_LC182>MeshFile=...` line loads no mesh on a car that does not define
  `IF_LC182`. Each GTPC car thus opens only its own archives (the Rondeau M382 "Golden Eagle" #62: the 5 common ones,
  `M382.mas` and its lamps' `HLGLO_2.mas`).
- **The order.** A file asked for (`sub_5DE270`): the name relative to the game's folder, then each folder of the
  window, then each archive, in the order of the lines; the first that holds it gives it, and in an archive its first
  record of that name (`sub_5CF9B0`). While a scene is read (a flag `sub_5C9530` sets from `sub_5E0FF0`), only that
  scene's lists are searched, and they are emptied at its end.
- **A missing folder** is passed over (`sub_5DDB60`'s result is not looked at). **A missing archive** stops the scene:
  "Could not locate MAS file", then "Error opening MAS file"; `sub_5D0470` fails, `sub_5E0AF0` returns at once and
  the scene file's load fails (`sub_5E0FF0`). Until 7 December 2026 `spec_shared` said the line was ignored.

**What the port does.** The window's two lists grow with the lines (`MasSearch` of `mas.h`: `dirs` and `mas` with
their capacities, grown by `LIST_ROOM` of `common.h`, freed by `mas_search_free`; until 7 December 2026 they held 16
folders and 16 archives, `MAS_SEARCH_PATHS` and `MAS_SEARCH_MAS`, and the lines after them were passed over). A
folder already in the window is still not added again (`mas_search_path` says -1). The track's `LOGOMAP.MAS`, which no
line names, is opened by its path (`mas_search_archive`). A car's GEN reads its `MASFile` and `MeshFile` keys as the
game (`spin_gen.c` `gen_key`, used by `gen_dir_line` and `parse_gen`; until 7 December 2026 the key was found anywhere in
the line, and each GTPC car opened the first 16 of its GEN's 212 archives: the 5 common ones and those of the first two
models). The order is the
game's, unchanged. A missing archive does not stop the car's GEN in the port (the car is read without it, as before):
the gap is in the roadmap ("A MAS not found: the game stops reading the scene"). The log names what a car's window did
not find, as the game's log does: one line for the car (`window: <VEH>: N lines of its GEN found nothing:
SearchPath=...; MASFile=...`), the same line again only counted and said at its 2nd, 4th, 8th... time with its count
(`spin_load.c` `window_absent_say`); the test word `partsurvey` counts them (above).

**Measured** (`partsurvey rfm=VLM_PTC.rfm`, headless, the whole series; before: main 7a563ed9): before, 233 GENs, 65
loaded, 206 with lines the window had no room for (40,582 lines), 3,724 meshes not found, 25.8 s (the survey's 17 s),
peak working set 70.7 MiB, peak commit 80.7 MiB; after, 233 GENs, 233 loaded, 0 lines without their folder or archive,
0 meshes not found, 99.4 s (98 s), 72.1 MiB, 82.0 MiB. The time added is that of the 168 models now loaded (their
meshes and textures); the window itself got smaller (7 archives for the #62 instead of 16). An archive in a window costs
its open handle while the window lives, one read of its directory (256 bytes a member) and about 0.6 KiB plus 136 bytes
a member of memory (GTPC's 250 archives: 71 members on average, about 10 KiB each).

### Names with a byte above 126: a stage's texture, a MAS member, a loose file (the game's rule) (27 November 2026, spec_shared.md §2.3, §2.4, §3)

**What the game does** (read in exe 1.255, `spec_shared.md` §2.3, §2.4, §3; `spec_materiaux_textures.md` §1.1):
- A stage's texture name and a MAS member's name are kept whole: the stage's 64 bytes up to the first NUL (`sub_5D92A0`), the directory record's name up to its NUL (`sub_5CFB00`), whatever the bytes.
- Every comparison goes through the C library in its "C" locale (a dictionary's `__OSC_LOCALE_STRING` alone would change it, `sub_51EB00`; no installed one does): a name asked for is put in capitals by `_strupr` (the letters a to z only), the texture registry compares with `strcmp` (`sub_5D8930`, `sub_5D0D80`), a MAS's members with `_stricmp` (`sub_5CF9B0`; the spotter's `sub_547900`): the ASCII letters without case, a byte above 127 as it is. F1 2000's safety car's stages name `LüFTUNGSGITTER.DDS` (0xFC: its exporter put the ASCII letters only in capitals) and find the member `lüftungsgitter.dds`, the same 0xFC.
- A loose file (the game's folder, then the window's `SearchPath` folders) is opened by `fopen` with those bytes: Windows reads them in the system's ANSI code page (1252 on a Western Windows) and its file system compares the names without case for every letter (the upcase tables of NTFS and FAT): "ü" and "Ü" are one letter there.

**The two machines.** The common code keeps the game's bytes (page 1252). At the systems' boundary each segment of a path that is not UTF-8 is read as page 1252 (`path_to_system`): the PC hands it to Windows' UTF-16 calls, the Vita to `sceIo*` in UTF-8; a folder's listing comes back in page 1252 (`name_from_system`). On the memory card the copied installation's names are UTF-8 (`lüftungsgitter.dds` is the bytes `6C C3 BC 66`... there): the port does not ask the card for a name it has not listed; it lists the folder, puts each listed name back in page 1252 and compares it with the wanted one without case as Windows' file systems compare (`name_fs_cmp`, `common.h`: the ASCII letters and page 1252's own, 0xE0 to 0xFE but 0xF7, and š, œ, ž, ÿ), then opens the file under the name the card listed. A name the card holds with a character outside page 1252 keeps its UTF-8 bytes and matches no name of the game, as with the game's ANSI calls. A MAS member's name never reaches a file system: it is compared in the port, by the game's `_stricmp` rule, the same on both machines.

**The port before**: `gmt.c` (`read_cstr`) cut a stage's texture name, and `mas.c` (and the readers of `audio.c` and `spotter.c`) a member's name, at their first byte outside 32..126; the folders' listings were compared with `strcasecmp`, the ASCII letters only.

**What is ported** (`gmt.c`, `mas.c`, `mas.h`, `audio.c`, `spotter.c`, `fsutil.c`, `fsutil.h`, `common.c`, `common.h`):
- `gmt.c`: a stage's texture is read by `read_name`, as a material's name: the 64 bytes up to the NUL.
- `mas.c`: `mas_member_name` (`mas.h`) reads a record's name up to its NUL (the 0xEC bytes before the member's offset), the ASCII letters lowered for the index's keys; `mas_index_open`, `mas_load`, `mas_extract` and the archive readers of `audio.c` and `spotter.c` use it.
- `common.c`: `str_tolower` lowers the ASCII letters only, written out (the C locale's, whatever the machine's C library); `name_fs_cmp` and `name_fs_upper`, the file systems' comparison of two names in page 1252; `fsutil.c` (`find_ci` and the listings' index and hash, hence `resolve_from`, `walk_find`, `veh_ref_find`) and `mas.c` (`dir_file`, the window's folders) compare with it.
- Unchanged: the texture registry's keys (`spin.c`: the ASCII letters lowered, the other bytes as they are, the game's `_strupr` and `strcmp`), the page 1252 boundary of the platform layers.

**Survey** (every name with a byte outside 32..126 in the installation's `GameData`, `UIData`, `rFm`, `UserData`, `Music`, `MovieFiles`, `Plugins`, read by the port's own readers compiled from main and from this change; 814 MAS, 30,049 GMTs before and 30,051 after, 557,574 stages before and 557,626 after; the list is kept outside the repository, `captures/texname`):
- no loose file or folder has such a name;
- 16 MAS members of 7 archives (`spec_shared.md` §2.4), which the port kept as `l`, `fabiacockp`, `tex_r`, `benz_r`, `tire_intermediatecorollawrc`, `udo vo`...;
- 18 stages of 6 GMTs, all F1 2000's safety car's `slk_chassis*.gmt`: `LüFTUNGSGITTER.DDS`; 36 material names, unchanged (read whole since 27 November 2026, "Mirrors: the texture MIRROR.BMP, not a material's name; Toggle Mirror's key (the game's rule)"); no shader name;
- among the text files (GEN, SCN, VEH, HDV, INI, SFX, CAM, GDB, RFM), two lines name a file with such a byte: the `MeshFile=fabiacockpìt.gmt` of RallyWorld's `FABIAR5.gen` and `skoda2.gen`.

**What changes**, name by name:
- RallyWorld's Fabia R5 (`FABIAR5_01.veh`) and Fabia S2000 (`skoda2_01.veh` to `_03`): their `MeshFile=fabiacockpìt.gmt`, the cockpit's shell, was not found (the members read as `fabiacockp`): in cockpit the cars showed the steering wheel and the dash's LEDs over the track; now the cockpit, its mirrors with the rear view (2 GMTs and their 52 stages read).
- F1 2000's safety car's `LüFTUNGSGITTER.DDS`: found before only by the coincidence of the two cuts (the stage's `L` found the member `l`, the same file); now under its whole name, the same texels. No GEN or SCN of the installation loads the `slk_chassis*.gmt` that name it (the F1 2000 rFm's `SafetyCar=AMG_SLK55.veh` is not installed, and `safety.veh` draws `BODY_A` to `BODY_D`): with the installed files neither the game nor the port shows it.
- The other members (`comun.mas`, which no GEN names; the Calibra's, Mercedes' and Corolla's, which no stage names): their names change in the index, no name asked for finds them, before or after.
- `name_fs_cmp`: no installed loose name has a byte above 127: nothing changes with the installed files.

**Checks** (PC Release, window 1,280 × 720, sound at 2 %, `nopad`, `--NoFocusPause 1`; base main 9f802b3; pictures outside the repository, `captures/texname`):
- the safety car in the showroom (`rfm=ANY_DEV_ONLY.rfm veh=safety.veh page=MAIN+MENU spinyaw=0` then 90, 180, 270, `menushots=250`): the same picture, pixel for pixel, before and after;
- `slk_chassis.gmt` drawn by a test vehicle (a copy of `safety.gen` whose `BODY_A` to `BODY_D` are `slk_chassis*.gmt`, in a test root of links to the installation, outside it): the texture shows on the SLK's grille and bonnet vents, the same pixels before and after; a build that hides that one texture changes 5,190 pixels there;
- Fabia R5 and Fabia S2000 at Brianza_JR, in cockpit (`race drive track=Brianza_JR rfm=RALLYWORLD4.rfm veh=FABIAR5_01.veh opponents=1 camfixnow camfix=0 shots=12,14`): before no cockpit, after the cockpit and its two mirrors;
- harness: 32 outputs identical to `refs_base` (float, `wall` −222.82) and to `refs_pc` (PC, −221.30); PC smoke at 0 and 2 workers: `sim` lines identical to each other and to `log_ref_current.txt` (`d3f1e9cee2b5`), the rain smoke identical to main's; `tools/check_build.py`: 94 common files compiled; VPK and PC built without a warning.

**What remains**:
- The system's ANSI code page: the game reads a loose name's bytes in the Windows' own (1252 on a Western Windows); the port reads page 1252 on both machines. On a Windows with another ANSI page a loose name with such a byte would be another name for the game; none is installed. How the PC would follow it (read on 27 November 2026, not ported): only its platform layer changes, through `plat.h`, without an `#ifdef` in the common code. `pc_wide` would read a segment that is not UTF-8 in the system's page (`MultiByteToWideChar(CP_ACP)`, as `CreateFileA` does) instead of `path_to_system`'s page 1252, and a listing would give its names back in it (`WideCharToMultiByte(CP_ACP)`, best fit included, as `FindFirstFileA`); the comparison of a listed name with a wanted one would become the platform's too, a `plat.h` function with its key for the listings' index (the PC's: both names in UTF-16, without case as the file system compares, `CompareStringOrdinal`; the Vita's: `name_fs_cmp` and `name_fs_upper`), since `fsutil.c`'s byte-by-byte capitals and hash do not hold for a page of two-byte characters (932, 936, 949, 950: the game's own C-locale `_strupr` changes their trailing bytes too). The Vita keeps page 1252: its card holds the copied installation's names in UTF-8 and has no ANSI page; the page is the one of the Windows the installation came from, which the port cannot know there. On a Windows in page 1252 nothing installed would change (Windows' table of the page is `str_ansi_to_utf8`'s, its five unassigned bytes included, and no loose name of the installation has a byte above 127): left for a change that can be checked on a Windows in another page.
- A dictionary's `__OSC_LOCALE_STRING` would change `_strupr` and `_stricmp` for the bytes 128 to 255 (the texture registry, the MAS members, a loose name's capitals); the names keep the C locale's rules in the port (`lang_upper`, the menus' capitals, follows the locale); no installed dictionary sets one.
- The mesh's name in a GMT's header (0x194), which `read_cstr` still cut: read in the exe on 27 November 2026, the game names the mesh after its `MeshFile`, "A GMT's mesh name: its MeshFile's, and the lamps' glows (the game's rule)" below.

### A GMT's mesh name: its MeshFile's, and the lamps' glows (the game's rule) (27 November 2026, spec_modeles_voiture.md §4.1, spec_phares.md §1.1)

**What the game does** (read in exe 1.255; `spec_modeles_voiture.md` §4.1, `spec_phares.md` §1.1):
- The loader reads a GMT whole: the mesh's name (header, 0x194, 64 bytes) is the bytes up to the first NUL, whatever they are (`sub_5D4A10`); setting the mesh up puts it in capitals with the C locale's `_strupr`, the letters a to z only (`sub_5DB570`).
- The loader then compares it, by `_stricmp`, with the name it loaded the file under, cut at its last '.' (`sub_5D78E0`): a scene's `MeshFile=` value, which the scene reader has put in capitals (`sub_5DDB10`). When they differ, the mesh takes the file's name, its first 63 bytes (`sub_5D26E0`). A mesh read through a `MeshFile=` line is thus always named after its file, in capitals; the header's own name never survives a difference.
- The name serves the head and brake lamps (and a message, "Could not find shader %s for mesh %s"): the car's construction (`sub_590CB0`) takes, in each of the instances `HLIGHTDS`, `HLIGHTPS`, `BLIGHTDS`, `BLIGHTPS`, the first of its meshes whose name is `HLGLO_DS`, `HLGLO_PS`, `BLGLO_DS`, `BLGLO_PS` exactly (`sub_5D2A10`, `strcmp`, in the order of the instance's `MeshFile` lines), and switches the image of that one mesh (`sub_58D890`).

**The port before**: `gmt.c` (`read_cstr`) cut the header's name at its first byte outside 32..126 and `spin.c` (`mesh_light`) compared that name, without case, with the glow's: a glow was found by the name its exporter wrote in the GMT, not by its file's, and every mesh of the instance with that name was switched.

**What is ported** (`gmt.c`, `gmt.h`, `spin.c`; the common code, both machines):
- `gmt.c`: the header's name read by `read_name` (the 64 bytes up to the NUL) and put in capitals (`ascii.h` `ascii_upper_text`, the C locale's `_strupr` written out); `gmt_mesh_name` names the mesh after its `MeshFile` value as the game does (in capitals, cut at its last '.', the header's name kept only when it is the same but for the ASCII letters' case: `c_icmp`, the C locale's `_stricmp`).
- `spin.c`: every mesh read for a car's model (race and showroom) is named so from its line before anything else; `mesh_light` takes the instance's first mesh, drawn or kept for the feelers only, whose name is the glow's, by `strcmp`, and that one alone (`SpinInstance.lamp_taken`). The port's lamps of a car (`projector_lamps`, the faces that light up) follow the meshes so switched.
- Unchanged: the shader names of a material's levels (still `read_cstr`: no installed one has such a byte), the tracks (`track.c` reads no mesh name).

**Survey** (the port's own readers compiled from main 28b31c5 and from this change: every GMT of `GameData` and `UIData`; every `MeshFile` line of the lamp instances of the 658 GENs that have them, with the values the upgrades give their tokens; lists kept outside the repository, `captures/gmtname`):
- names: of 30,051 GMTs, 820 keep their name, 27,650 change only in their letters' case, 1,536 take their file's name instead of another one (an exporter's object name: `Cone_24` in Nürburg's `cone_a24.gmt`, `bridgestone_lf_a` in F1 2000's `bridgestonefwet_lf_a.gmt`...), 43 hold no primitive (the port draws none, before or after); RallyWorld's two `fabiacockpìt.gmt` are named `FABIACOCKPìT` instead of `fabiacockp` (a cockpit's shell, no lamp). The 30 GMTs of `rF3.mas` whose field looked like unrelated bytes are not decrypted by the port (they fail the version check after decryption, `spec_modeles_voiture.md` §4.9) and no scene of the rF3 names them: that field was read encrypted. The rF3's GENs have no lamp instance: nothing of it changes.
- lamps: 141 lines of 112 of RallyWorld's GENs (race models and showrooms) switch otherwise, 140 of them a glow that now lights and one that no longer does:
  - `BLGLO_PS.GMT` whose header says `blglo_ds` (59 lines; and `blgo_ds`, `blglo_ps1`, `blglo_ps01`, `blglo_ds1`, `blglo_ds01`, `blglo_ps` in a `BLGLO_DS.GMT`), and `hlglo_PS.gmt` whose header says `hlglo_ds` (54 lines, and `hlgl_ds`): the other side's brake lamp or headlight, a copy of the first side's mesh exported under its old name, stayed at image 0 and now lights as in the game (GrA6's `Fabia_A6` and `corsaC`, the Hillclimb series' `MeganeTrophy`, `Radical_SR3`, ROC2's `599XX`...);
  - the spots of the upgrade that fits them (`<SPOTSON>` = `hlglo_ps.gmt`, headers `hlglo_ps2`, `hlglo_2ps`, `hlglo_3ps`, `spotlightson`, `hlglo_ds`: 15 lines of the GT, Hillclimb, ROC3 and WRC series) now light with the headlights; R3's `ClioRS_R3` (`hlglow_ds`), Hillclimb's `405T16HC` (`hlgl_ds`), ROC's `GILLET` and ROC3's `VIPERGTS` (exporters' object names) get their headlights' glows;
  - ROC3's `F355C` with its second spots upgrade (`<SPOTSON>` = `hlglo_ps.gmt` in both lamp instances, its header `hlglo_ds`): the glow that lights is now the one of `HLIGHTPS` and no longer the one of `HLIGHTDS` (the game names the mesh `HLGLO_PS`).
- No installed lamp instance holds two meshes of the glow's name, nor a hidden one before it: the first-mesh rule changes nothing installed. The Fabias (`FABIAR5`, `skoda2`) keep their four lamps.

**Checks** (PC Release, base main 28b31c5; pictures outside the repository, `captures/gmtname`):
- pictures at Brianza_JR at 22:00, on the grid, window 1,280 × 720, sound at 2 %, `nopad`, `--NoFocusPause 1`, the view held in the car's space from the front and from behind (`race drive track=Brianza_JR opponents=0 starttime=1320 camfix=3 camfixnow cmd=Headlights@4,Brake@6+10 wseed=7 viewat=... shots=9,19`): GrA6's Fabia A6 (`BLGLO_PS.GMT`) and Hillclimb's Megane Trophy (`BLGLO_PS.GMT`, `hlglo_PS.gmt`) light their second glow, drawn over the first: brighter lamps and halos (139 to 3,995 pixels around the lamps move by more than 60); the Fabia R5, the Fabia S2000 and the rF3: no pixel moves by more than 60, the rest being the two runs' few milliseconds apart (the clouds, the HUD's tyre temperatures: 49 at most);
- `feeltest` (every VEH an installed series accepts, its race model loaded): the `lamps:` lines of 94 GENs change (the faces switched with the lamps: the other side's glow found instead of mirrored), all of them predicted by the survey, no other;
- harness: 32 outputs identical to `refs_base` (float, `wall` −222.82) and to `refs_pc` (PC, −222.27); PC smoke at 0 and 2 workers: `sim` lines identical to each other and to `log_ref_current.txt` (`e6a11666b168`), the rain smoke identical to main's (`9ea095c3344f`); the `prof` lines within the runs' noise (the change acts at a model's load); `tools/check_build.py`: 94 common files compiled; VPK and PC built without a warning; `tools/make_public_release.py`: 0 blocking.

### Track

```
.gdb  tree: head block (name, laps, durations, RaceLaps, RacePitKPH, ReversePitOrder, …), Weather per session
.scn  SearchPath, MASFile, lights, fog, instances (Moveable, VisGroups, ROTATE, free objects), View=rearview, triggers
.aiw  [GRID] [PITS] GarPos/GarOri [TELEPORT] [AUX], waypoints, lap_length
.tdf  grip / resistance / sink / Sound= per material
```

The AIW's waypoints in `track.c` (`TrackPoint`, like the game, `spec_safetycar.md` §2, §3.1 and §3.5.2):
- **lap**: `lap_length` of the header (`track_lap_length`), the game's track length (`<TrackLength>` of the results: 2,905.7 at Orchard Lake = its `lap_length`), not the sum of the segments;
- **lap distance** of a waypoint (`along`): the distance of `wp_score`, from 0 near the timing line up to the lap; the game adds the car's projection along the waypoints to it and shifts it by ±L with the car's timing sector;
- **branch** (`pit_to`, on the loop): the 3rd value of `WP_PTRS` when it leads to another branch (pit lane, stall, grid slot);
- **lines**: all the line latitudes are counted from E (`wp_pos` + `wp_perp` × `wp_path[0]`); a locked `wp_multipathlat` (`wp_lockedLats` bit 1 inside, bit 2 outside) is counted from E, an unlocked line is computed again from E and the edges; adjustment of the lines according to the PLR's `Auto Line Smooth` (bit 1 dry line, bit 2 locked inside line), at each building of a profile of a session and when the player takes the track ("AI: geometry of the corners and adjustment of the lines").

### Series

`.rfm`: `VehiclesDir`, vehicle/track filters, `PitGroupOrder`, session durations, career.

### UI

`UIData\UI.OSC` + interface MAS files. The menu is not redrawn by hand: we interpret the gizmos.

### Player

`UserData\<player>\*.plr`: options (Track Detail, Rearview, Speed Units, volumes, controls…).

`settings.c` reads the PLR, then the controller file named by `Current Control File` (`Controller.ini`: keyboard rates, `Keyboard Weighted` / `Keyboard Damping`, `Speed Sensitive Steering`, `Steer Ratio Speed`, `Axis [cc, aa] Center / Sensitivity / Dead Zone`, FFB, `Auto Reverse`, `Steering Wheel Range`), then `rfvita_options.ini`. Since 13 November (the user's decision: "like the game"), an option whose key is the PLR's is written **in the profile's PLR**, line by line (`profile.c`, see "Menus before the track"); `rfvita_options.ini` keeps only the port's own keys and those of the controller file, and the values an old build had put there are moved to the PLR at load. A save writes back the port's choices read from `rfvita_options.ini` (the keys `port_key` names: a player's own `~Occlusion Culling="0"`, as this manual advises on the Vita) as they were read, never the menus' own `~lock`, `~max` and `~min` values, and never a test word's value: `settings_test_value` changes the value in use only, each value keeps the one read from its file or set in the menus for the saves (`Value.kept`; 26 November 2026: before, a save dropped every numeric `~` key and removed the file when nothing else was left, so a choice written by hand was gone after the first change of an option; checked on the PC with `ctltest noime texmax=256 occl=7` on a profile whose file held three choices: the file kept them as written, the test words' values not saved; and in Vita3K with `ctltest noime` on a profile whose file held `~Texture Max Size="1024"` and `~Occlusion Culling="0"`: the menus' saves wrote the file again with both). The widgets write the game's keys: options per mode with the prefix `QUICK ` (`QUICK Opponents`, `QUICK Race Laps`…), championship in the 26 season keys (`GAMEOPT_*`, `RACECOND_*`, `MECHFAIL_rate`), which live in the `[CAREERSEASON]` block of the `.cch` (`career.c`) and no longer in `rfvita_options.ini`. `settings_value("X")` returns the **current** value of a per-mode option: the season's in a championship (`settings_champ(1)`, set by `build_weekend`), otherwise `QUICK X`. The readers therefore use the bare name (`Flag Rules`, `Damage Multiplier`…). Defaults and bounds: those the exe registers for each key. Full table, gaps and settings still without effect: `menu_audit.md`.

Career cars (`spec_menus_avant_piste.md` §4.1, 13 November 2026): `[VEHICLE] File=` and `[CAREER] SinglePlayerVehicle=` of the `.cch` are relative to the **game's root**, prefix included (`GAMEDATA\VEHICLES\HAMMER\SRGP\IMAGESPACE_RACING\RFACTOR_20.VEH`), separated by `\`, compared without case (`career_relative_file`, `career_full_path`, `career_set_player_vehicle`). A value read keeps its case when written back; a new entry is written in capitals, like the game. Before, the port wrote and compared paths relative to `GameData\Vehicles`: no owned car of the game's careers was recognised, and its own `.cch` files were no longer readable as they were by the game. The `.cch` files already rewritten by an old version of the port keep entries in the old form (`NationalStockCar\…`), which are no longer recognised: the copy of the Vita3K profile has some (NSCRS06, Lienz2006, AE86CLUB, OWChallenge06, `SinglePlayerVehicle` of SRGrandPrix05). The series' status line in the journal gives `owned recognised/registered` and the car taken.

Owned cars without a bound (4 December 2026): the career's list of owned cars grows as the game's does (its `ISI_BABYFACTORY` buys every car of a mod, 1,564 in Shift Street). Before, the port kept 64: the 65th purchase was refused without a word (Buy Car not greyed, nothing happening), and a `.cch` with more cars, written by the game, lost the others at the port's next save. A new car takes the smallest free `ID` in one pass (spec_carriere 2.10); the menus' lists of the owned cars grow with the career's and find each car in the catalogue by its file's name first. Tried on OW Challenge with the test word `chat=ISI~BABYFACTORY@0` (`~` types an underscore): 226 cars owned, IDs 0 to 225; that career read and written again (`cchsave`) the same byte for byte; the version before kept 64 of them.

The current rFm (`rfm_set_current`) applies its `ConfigOverrides` over `Config.ini` (`rfm_config_value`, `rfm.c`): 26 keys of `[COMPONENTS]` accepted like the game (`VehiclesDir`, `TracksDir`, `HelmetsDir`, `MusicDir`, `SoundDir`…, not `GamesDir`), the first line of a key wins, a `\` is added to the folders; a change of series goes back to `Config.ini` then applies the new one's overrides. Readers connected: HUD (`VehiclesDir`), showroom and `<VEHDIR>` (`spin_set_vehicles_dir`), catalogue (cars under `VehiclesDir`, tracks under `TracksDir`), helmets (`HelmetsDir`: AE86CLUB has its helmets), music and sounds (`MusicDir`, `SoundDir`, read again at the change of series). The `VehiclesDir` key at the root of the rFm, which the port read, does not exist for the game: it is no longer read. What a change of series reads again, in the game and in the port, and what the port's choice `~Series Refresh` reads again where the game keeps what it read at its start (its shaders, its menus' sounds): "Change of series (port choice)".

---

## 9. Source modules

| File | Role |
|---|---|
| `main.c` | Loop, the game's root (`plat_game_root`: `ux0:`/`uma0:`), loop of the menus (drawing of the pages and dialogs, presses, keys, `Run_Code` codes), `race_offscreen` then `race_draw` |
| `nav.c` | Base of the menus: stack of the pages (`Do_Page`, `Do_Last_Page`, dialogs), game mode (the exe's numbers), state of the widgets (hidden, greyed, network gizmos) |
| `textinput.c` | Text boxes: the system's keyboard (`plat_text_*`) or the port's keyboard, text of each box |
| `menu.c` / `osc.c` | UI.OSC / OSC parser |
| `ui.c` | 2D drawing of the surfaces, UI fonts, clip, in the 800 × 600 space that `display.c` places on the screen (one scale per axis) |
| `display.c` | Display and 2D interface (step D2): the interface's area (`WidescreenUI`), space of the menus (the area, or the Vita's 4:3 box, `~Menus 4:3`), mouse brought back into the area, rule of the cursor, display keys of `Config.ini` and of the PLR, `Max Framerate` limiter and sleeps, counted frames (`Sky Update Frames`, `Shadow Updates`), views of `SubViews`, word `uizone`, line `prof disp:` ("Display and 2D interface (step D2), common part") |
| `apps.c` | Dynamic content: vehicle/track lists, RFM, career, settings, LOAD_TRACK / DRIVE requests |
| `content.c` | Catalogue of `.veh` / `.gdb` files (all those installed, string pool), RFM filters, a car's skins |
| `rfm.c` | Series, `ConfigOverrides` (folders of `Config.ini` overridden), PitGroup, seasons |
| `career.c` | Buying/selling, upgrades (classes, `DisplayClassOverride`), `.cch` in the game's format (the championship's seasons and their options, `SinglePlayerFilter`, statistics, unknown sections kept) |
| `profile.c` | Profiles: list of the `*.PLR` files of `UserData`, current PLR edited line by line, creation, deletion, header line of the engine's text files |
| `credits.c` | Scrolling credits of EXIT GAME (`credits.txt`, `<rFm>CREDITS.txt`) |
| `jpeg.c` | Baseline JPEG decoder (flags, pictures of the credits) |
| `png.c` | PNG decoder (the animated pit crew's maps in a set's glTF models: "PNG images in a crew set's models"; a mod's PNG maps, read as D3DX reads them through `image.c`; no file of the stock game is a PNG) |
| `settings.c` | Options of the PLR (written in the PLR by `profile.c`), unknown gizmos → generic entry |
| `garage.c` / `garage_*.c` / `garage_internal.h` | The game's garage object: 105 settings, texts and roundings, rules (also for the physics), `.svm` files and `Settings` folders, `tempGarage.svm`, base cursors, graph of the gear ratios, tyre readings; `garage.c` (the object, the rules, the texts, the `.svm` files, what the harness reads), `garage_setups.c` (the setups' folders and files, the network's, the favourites), `garage_monitor.c` (the monitor's screen); `garage_internal.h` is what they share |
| `controls.c` | The 133 commands of the controller file (number in the file, number in the game's table, reading mode, name shown by the game's page), reading of each command at each frame, waiting for an input (`POPUP_CONTROL_SET`), presets of `UserData/Controller`, the game's axis curve, simulated press of the test word `cmd=`; two readings (port choice `~Vita Pad Bindings`): the Vita pad through `PS Vita.ini` (the other pairs kept as they are), or the game's pairs (PC, step D1): the profile's controller file, DIK keys with their modes and repetition, three pads with interleaved codes, capture, `Basic Controls` ("Commands and force feedback of the PC, common part") |
| `ffb.c` | Common force feedback (step D1): `[ Force Feedback ]` keys, the game's ten effects, choice of the axes, resets, steering force (grip, exponent, prediction, rate limit, dead zone), vibrations, hit, kerb, pause, the G27's LEDs; output through `plat_ffb_*` (nothing on the Vita); line `prof ffb:` |
| `inputtest.c` | Port tool: test words `padcodes`, `capturetest`, `ffblog` |
| `mas.c` | `GMOTOR_MAS_2.00` archives (zlib or raw members), disk index or memory library, a scene's search window (`MasSearch`, §8) |
| `gmt.c` | GMT 2.02 / 2.20 + encrypted GMT (16-byte prefix); full materials (3 levels, all the stages), LOD of the header, 4 UV sets, vertex colours and bump vectors (`gmt_parse_full`); list of triangles of the mesh for the game geometry (`GmtMesh.tris`); the pose a GMT gives its instance, from its first bytes (`gmt_head_pose`), the move of a mesh to its instance's pose, applied when it is drawn (`gmt_layout`) |
| `hat.c` / `hat.h` | The game's ground ("Curved ground (the game's rule)"): building (cutting, smoothing, grouping, second-degree surfaces, `Sink`, flag), queries, reading and writing of the cache; pure C, in double |
| `image.c` | BMP / TGA / PNG / DDS → RGBA, DDS levels (the game's mip skip), DXT1 to DXT5 decoding and uncompressed DDS, colour key per stage |
| `gfx.h` | Rendering interface (step A2, "Rendering interface"): frame, passes and views, targets, textures in the game's formats, buffers, the game's programs and their parameters in blocks, base program, states, draws, 2D, read-back, memory; two implementations (vitaGL in `platforms/vita`, Vulkan in `platforms/pc`) |
| `gfx_vitagl.c` / `gfx_vitagl_prog.c` | The vitaGL implementation: the only files with `gl*`, `vgl*`, `sceGxm*` calls (pools and swap, targets, states, fixed pipeline, matrices in vitaGL's way, textures and DXT chains, cube maps in longitude / latitude, buffers; CG of our programs and of the mods' shaders, cache of the GXPs, uniforms, vertices) |
| `glview.c` | Common drawing layer above `gfx.h`: screen and targets as the game uses them, projection and face direction of the scenes, 2D of the HUD and the menus (grouped, recorded, replayed quads), GPU memory budget, `prof gpu:` and `mem` lines, words of `vita3k.txt` |
| `shaders.c` | Shader level of the materials, the game's render states, descriptions of the programs (families of the game's shaders, `GfxProgDesc`), vertices of the programs, parameters per frame and per material |
| `hlsl.c` | Mod shaders: the player's HLSL 2.0 `.VSH` / `.PSH` read and analysed (constants per register, inputs), registers of each draw; the CG output is in `gfx_vitagl_prog.c` |
| `spin.c` / `spin_*.c` / `spin_internal.h` | Showroom + race model: GEN, upgrades, livery, lights, cockpit bind, visual damage; each instance's pose and its meshes drawn in it (`gen_poses`, `lay_mv`), the kind of each texture name for the cube stages (`tex_kind_mesh`), the wheels' centres for the physics and the drawn wheels (`wheel_centres`); one file per system: `spin.c` (the models' state, the names' corners and lights, what the game sets on the drawing), `spin_gen.c` (the GEN read), `spin_textures.c`, `spin_livery.c`, `spin_meshes.c` (the meshes adopted, the lamps), `spin_load.c` (a car's model loaded, its variants and the opponents' bodies), `spin_showroom.c`, `spin_projectors.c` (the headlights' projectors), `spin_body.c` (the body's measures, the suspension's parts), `spin_dent.c` (the dents drawn), `spin_soft.c` and `spin_soft_replay.c` (the soft panels and their replay), `spin_pieces.c` (the pieces that come off and their support), `spin_rain.c` (the rain on the car), `spin_draw.c` (the parts drawn), `spin_car.c` (the race car drawn), `spin_wipers.c` (the wipers and Car Tool's wiper tool), `spin_survey.c` (`matsurvey`); `spin_internal.h` is what they share |
| `cockpit.c` / `cockpit_*.c` / `cockpit_internal.h` | Needles, LEDs, displays, bitmap font, mirror; `cockpit.c` (the faces, the sets of instruments, the drawing of the lists, the mirror), `cockpit_displays.c` (what the displays draw), `cockpit_raster.c` (the needles composed on the processor, the faces' tests); `cockpit_internal.h` is what they share |
| `track.c` / `track_*.c` / `track_internal.h` | SCN/GDB/AIW/TDF, collision, VisGroups (loading, session, day/night, mirror), PDOOR pits, AIW dry line, draw + LOD, instances with a matrix (free objects, `ROTATE`); one file per system: `track.c` (the scene's state, the frame's steps, the load and the unload, the grid), `track_scn.c` (the scene file), `track_textures.c` (the maps, the animated maps, the steward's lamps), `track_build.c` (the scene's build at the load: batches, lots, the game geometry, casters, chunks), `track_gdb.c` (the GDB and the terrain), `track_water.c` (~Standing Water), `track_ground.c` (the search grid, the ground, the feelers, the triggers), `track_groups.c` (`Group=` and `ReflectionMapper=`), `track_aiw.c` (the AIW, the lines, the nearest waypoint), `track_pits.c` (the pit crew, the grid hostesses, the pits' objects), `track_survey.c`, `track_draw.c` (the drawing, the static shadows, the studio), `track_sun.c` (the dynamic sun shadows, the scene's light), `track_wet.c` (the cars' cover, the wet reflections and mirror view), `track_sky.c`, `track_tod.c` (the time of day, the fog); `track_internal.h` is what they share |
| `objects.c` | The track's free objects (cones, posts, signs): physics at 40 Hz, sleep, hits with the cars, removal, reset per session, replay events |
| `physics.c` / `physics_*.c` / `physics_internal.h` | HDV/TBC/engine/gearbox/aero/damage/heat simulation, one file per system: `physics.c` (the loaded car, the shared maths, the placement on the track, the player's step: its commands, the jacks, the integrator; the effects' view of the car), `physics_files.c` (the physics files read), `physics_load.c` (a vehicle's load: hull, feelers, damage file, upgrades), `physics_assembly.c` (the car built from its definition and setup, `phys_apply_settings`), `physics_tyres.c`, `physics_drivetrain.c` (engine, brakes, tank, transmission, aids), `physics_engine_life.c` (wear, failures, starter), `physics_aero.c` (aero and drafting), `physics_head.c` (the driver's head), `physics_line_aids.c` (the aids that follow the AIW line), `physics_collision.c` (the collision pass), `physics_damage.c`, `physics_mb_setup.c` and `physics_multibody.c` (the player's multibody model built, then in motion), `physics_ffb.c` (force feedback), `physics_service.c` (what the game asks of the car and sets on it), `physics_state.c` (the cars' states and what the game reads of them), `physics_ai.c`, `physics_ai_control.c`, `physics_ai_caps.c` (the AI cars' physics, the AI made from a vehicle and Toggle AI Control, the AI's capacities), `physics_ai_full.c` (the AI cars on the player's physics, `~AI Player Physics`: docs/AI_PLAYER_PHYSICS.md), `physics_prof.c` (`prof phys:` and the solver's trials), `physics_resim.c` (the re-simulation's state), `physics_harness.c` (the harness's own); `physics_internal.h` is what they share |
| `mbody.c` | Multibody core of the player's car: bodies, ball joints, hinges, bars, the rows' order and the LDLᵀ programs, the generic solver, the stages |
| `mbody_unrolled.c` | The multibody solver written out for the three row patterns of the installed cars; written by `tools/gen_mbody_unrolled.py`, never by hand (its `--check` in `tools/check_build.py`) |
| `mbody_vector.c` | The multibody solver's vector form for the Vita's NEON: layout, rows, LDLᵀ, substitutions ("Vector form of the multibody solver") |
| `mbody_internal.h` | What the three multibody files share: the mathematical functions, `mb_dot` and `mb_cross`, the functions they call in each other |
| `simmath.c` / `simmath_trig.c` / `simmath.h` / `simmath_internal.h` | Mathematical functions of the simulation (`sim_sinf`… `sim_pow`, `sim_fminf`…): one C source (musl) for the Vita and the PC, `simmath.c` (the exponentials, the logarithms, the powers) and `simmath_trig.c` (the trigonometry), with musl's `libm.h` parts in `simmath_internal.h`; the C library's names poisoned in the simulation's files ("Mathematical functions of the simulation") |
| `ai.c` / `ai_*.c` / `ai_internal.h` | AI cars: three AIW lines, difficulty, talent, pits, garages; one file per system: `ai.c` (the field's state, the update, the views and tests' lines, what the game reads of an AI car), `ai_lines.c` (the AIW's geometry and lines), `ai_perf.c` (the performance tables), `ai_field.c` (the field, talents, vehicles, garages, the start), `ai_pits.c` (the strategy and the stops), `ai_drive.c` (the advance, the line, the aim), `ai_learn.c`, `ai_walk.c` (the braking walk), `ai_laps.c`, `ai_formation.c` (the safety car and the formation), `ai_yellow.c` (the caution, the queues, the blue flag), `ai_reactions.c` (the mistakes and reactions), `ai_traffic.c`, `ai_steps.c` (the start, the recovery, the retirement, the stall's approach), `ai_tick.c` (the tick and its passes), `ai_player.c` (the player's car under the AI); `ai_internal.h` is what they share |
| `race.c` / `race_*.c` / `race_internal.h` | Sessions, garage spawn, cameras (vehicle, track, five commands, the monitor's buttons), timing, pits and pit menu, standings, `race_offscreen`, `race_hud`; one file per system: `race.c` (the session's state, the weekend's sessions, `race_update` and the steps, the pause, the exit menu, the HUD's views, the frame's commands), `race_cameras.c`, `race_replay.c` (the records, the instant replay, the playback, the Replay Studio's thumbnails), `race_start.c` (the start, the penalties, the formation lap), `race_stewards.c` (the cautions, the safety car, the world pass's judges, the flags), `race_pits.c` (the pit lane, the crew, the pit menu, the service), `race_session.c` (a session started and stopped, the load, the grid, the drive), `race_weather.c`, `race_results.c` (the laps, the timing, the standings, the results), `race_sound.c` (the objects, the incidents, the cars' sounds), `race_control.c` (the aids' line, the AI's control, the commands, the AI's steps), `race_capture.c` (what the drawing takes of the simulation), `race_draw.c` (the frame's views), `race_net.c` (the race under the multiplayer); `race_internal.h` is what they share; the functions of the world pass stay between `simeval.h` and `simeval_end.h` |
| `weather.c` | The session's weather (`spec_annexes_physique` §6): time of day (the single clock of the sky, the light, day and night and the HUD), air, track, clouds and smoothed clouds, rain, wetness on and off the racing line, lateral table, "wet track" and parc fermé flags, condition classes, storms, text of mode 4 and its reading; pure module, driven by `race.c` |
| `weather_fx.c` | Weather outside the physics during the session (`spec_meteo`): rain lights, the AI's headlights, wet sounds, storms (single entry point `wfx_storm`), the monitor's conditions, mode 4 file in `ux0:data/rfvita/weather/` |
| `lights.c` | Headlight beams (`spec_phares` §6): `HEADLIGHT` projector of each car on the track, pass of each view after the transparent ones (`Max Headlights`, car watched first), receivers through `track_project` and `spin_project`, program `f.proj`, line `prof lights:`; the beams as light and in the air (`~Beam Light`, `~Beam In Air`: "Headlight beams as light (port choice)") |
| `shadows.c` | Shadows (`spec_ombres`): one map per caster seen from the sun, fixed and moving shadows of the track, shadows of the cars (blob, merged parts, torn-off parts), `Shadows`, `Shadow Blur`, `Shadow Cache`, `Shadow Updates`, pass of the main view at the start of bucket 7, receivers through `track_shadow_receive` and `spin_shadow_receive`, program `f.shadow`, showroom, line `prof shadows:` |
| `particles.c` | Reactions of the TDF (`spec_effets` §2, `spec_meteo` §4): one pool per reaction (shared between equal lines), the game's tables of chance, smoke, dust, dirt, flames, sparks, drops, sprays, skid marks, wall marks, rubber, wet strip; vertices in blocks of the GPU held by the port (`GLM_EFFECTS`), drawing in the bucket of the transparent ones, line `prof fx:` |
| `vfx.c` | Rules of the effects (`spec_effets` §3, §4, §6–§10): state per car, 40 Hz pass (intensities, emission), skid marks at each frame, picture of the `BACKFIRE`, sounds asked for, compact state and events for the replay |
| `hud.c` | The game's driving HUD (`rFHUD.mas`): stats bar, rev counter, MFD and its seven pages, icons, message centre, Automap; black bars and help banner of the instant replay |
| `replay.c` / `replay_*.c` / `replay_internal.h` | The game's replay: recorder (samples, thinning, buffer of 256 slices), `.Vcr` file (writing, rotation, hotlap, reading), instant replay, playback of a file (speeds, interpolation, events); `replay.c` (the samples, the streams, the recorder), `replay_file.c` (the `.Vcr` written and read), `replay_playback.c` (the playback); `replay_internal.h` is what they share |
| `studio.c` | The game's Replay Studio: timeline, clips, bookmarks, editing, undo (the game's text pictures), block of the `.Vcr`, the studio's speeds |
| `sound.c` / `audio.c` / `sndfmt.c` | SFX, UI, music, Doppler, commentary |
| `fsutil.c` / `common.c` | I/O over `plat.h`, CI paths, kept listings, strings, heap guards |
| `plat.h` | Platform layer (port): everything the program asks of the machine except drawing — files and folders, roots of the paths, clock, threads, mutexes, semaphores, cores, controls, sound output, the system's keyboard, journal, memory, start and exit ("Platform layer and the port's choices per platform") |
| `plat_vita.c` / `plat_vita_fs.c` | Its implementation on the Vita: the only files with `sce*` calls outside the rendering (the large-block space of the old `main.c`, the threads of the old `thread.c`, the pad, the IME, the sound output, the files); a PC version rewrites them |
| `port.h` / `port.c` | Table of the port's choices: key of `rfvita_options.ini`, Vita value, PC value (off); `port_value`, `port_on`, `port_fixed`, line `port choices` of the journal |
| `jobs.c` | Work split over the cores, over `plat.h`: each worker has its queue; cycles of jobs given while the calling thread goes on (`jobs_open`, `jobs_push`: the worker chosen by the job's number, `jobs_drain`), and `jobs_run`; the AI's passes since step E ("Simulation spread over several threads") |
| `simthread.c` | The frame's steps on core 1 while core 0 draws: rendezvous, exclusive requests, calls handed back to the main thread, line `prof thr:` (see "Simulation on several cores"); the steps' worker threads (`sim_workers_set`, `sim_work_open` / `push` / `drain`, line `prof work:`, "Simulation spread over several threads") |
| `texcache.c` | Cache of the capped car textures (port, "Car texture cache and cap at 1024"): index, conversion at start-up on three threads, entries read by `spin.c` |
| `occl.c` | Occlusion culling (port, "Occlusion culling"): boxes and cones of the chunks of 384 indices, exact tests of a view (out of the view, back faces, no pixel centre), line `prof cull:`; reference picture drawn by the processor for the tests (`occlref`): what is hidden, and the proof that a discarded chunk had no pixel |
| `crew.c` / `crew_*.c` / `crew.h` / `crew_internal.h` | The animated pit crew (a port feature, "Animated pit crew"): the crew sets read (`crew.ini`, binary glTF through cgltf), instances per car and per stall, steps timed on the service, the minimum stop (`crew_min_stop`), poses, palettes, drawing (GPU or processor), shadow spots, line `prof pitcrew:`; one file per system: `crew.c` (the state, an instance's call each frame, the men cleared out of the car, the drawing), `crew_load.c` (a set read), `crew_colours.c` (~Pit Crew Team Colours), `crew_trolley.c` (the fuel trolley in the crew), `crew_steps.c` (the clips timed on the service), `crew_frame.c` (an instance's frame, the men on the real car), `crew_early_end.c` (a stop that ends early); `crew_internal.h` is what they share |
| `rainfx.c` / `rainfx_expo.c` / `rainfx_car.c` / `rainfx_maps.c` / `rainfx_glass.c` | The rain on the cars (a port feature, "Rain on the cars (the port's own, after a clean-room spec)"): the weather's quantities, each model's vertices' exposure and heat (cached), each car's wetness map and block, the drops' landings and runs, the glass's unwrap (cached), its fixed maps, the wipers made from the windscreen and the frame's block of the windscreen's water; drawing only |
| `grade.c` / `grade.h` | The colour grading's laws (a port feature, "The colour grading, bloom and glare (port choices)"): the scene's light index and its seven weights, the tone curve's change R after GT7's, the colourfulness by tone, the facing of the sun's terms, the bloom's and the glare's, `~Grade Light Colour`'s degree; on the processor once a frame, drawing only |

`src/third_party/dr_mp3.*`: MP3 decoder (music).

`src/third_party/cgltf.*`: glTF 2.0 reader (cgltf 1.14, MIT, its licence `cgltf-LICENSE.txt` shipped in the VPK and beside `rfpc.exe`), for the animated pit crew's sets.

### Race flow (order of the frames)

Driving frame, steps beside the drawing (the usual case, see "Simulation on several cores"):
1. `race_offscreen_prepare` + `race_draw_prepare`: reading of state N−1 (instruments, cars, cameras), the simulation thread at rest
2. `sim_batch_start`: the frame's steps (`race_run_steps` → `race_update`: physics, triggers, pits, sounds) leave on core 1
3. on core 0: `race_offscreen_execute` (`cockpit_render`, mirror in an FBO), `glview_begin` + `race_draw_execute` (track + cars)
4. `sim_batch_wait`, then the HUD (state N) and the swap

Serial frame (test word `serial`, replay, Restart Race, first driving frame, menus): `race_run_steps`, `race_offscreen`, `glview_begin` + `race_draw`, HUD.

`spin_set_vehicles_dir(rfm->vehicles_dir)` at the change of series: the showroom is `<VehiclesDir>vview.scn`, not a fixed platform.

### Platform layer and the port's choices per platform (14 November 2026)

The x64 PC version in Vulkan (`rfpc`, `platforms/pc`) compiles the common code (`game/`). Step A1: everything that depends on the machine goes through a platform layer, and the port's choices specific to the Vita are gathered in a table set per platform. **Nothing changes on the Vita** (checks below). The rendering (vitaGL) is not part of it: it will go through a rendering interface at step A2.

**1. The platform layer** (`plat.h`; on the Vita, `plat_vita.c` and `plat_vita_fs.c`, the only files with `sce*` calls outside the rendering). The low-level functions return what the system calls they replace returned (a handle ≥ 0, a negative number on failure).
- **Machine**: `plat_id` (`PLAT_VITA`, `PLAT_PC`: the column of the table of choices); `plat_start`, called first by `main` (on the Vita: large-block space, heap trimming off, clocks 444 / 222 / 222 / 166 MHz, analogue stick, front touch screen); `plat_exit`; `plat_emulator_words` (the text of `vita3k.txt`, read once; 0 on the console and on the PC; its existence means "emulator").
- **Roots of the paths**: `plat_game_root(i)` (the folders where to look for the game: `ux0:data/rfvita` then `uma0:data/rfvita`; on the PC, the rFactor installation); `plat_own_root(root)` (the folder where the port keeps its `UserData` and its caches for this game: the root itself on the Vita, `run/` on the PC); `plat_port_dir` (journal, `shaders.txt`, `autotest.txt`, test pictures, `weather/`: `ux0:data/rfvita`) and `plat_port_dir_make`; `plat_cache_dir` (compiled shaders, catalogue: `ux0:data/rfvita/cache`). The `"%s/UserData…"` paths of the common code go through `plat_own_root`, those of `garage.c` too since 14 November 2026 ("Garage, replays and the catalogue's key on the platform layer").
- **Files**: `plat_open` (`PLAT_O_READ`, `_WRITE`, `_CREATE`, `_TRUNC`, `_APPEND`), `plat_read`, `plat_pread`, `plat_write`, `plat_seek`, `plat_close`, `plat_stat` (`PlatStat`: folder, size, modification and creation dates field by field), `plat_mkdir`, `plat_rmdir`, `plat_remove`, `plat_rename`, `plat_dir_open` / `plat_dir_read` / `plat_dir_close` (one entry `PlatDirEntry`: name and `PlatStat`, in the system's order), `plat_space`. `fsutil.c` remains the common logic (case-insensitive search, kept listings, catalogue buffers coded as before, writing through `.tmp`) above it. Since 28 November 2026 the reading functions (`plat_open`, `plat_read`, `plat_pread`, `plat_seek`, `plat_close`, `plat_stat`, `plat_dir_*`) are the common `modfs.c`'s, over each platform's `plat_sys_*`, so that the mod archives of the game's `Mods` folder are files under the game's folder ("Mod archives (port choice)").
- **Clock and dates**: `thread_now_us` (the clock of all the measurements, `sceKernelGetProcessTimeWide`), `thread_sleep_us`, `plat_unix_time`, `plat_local_date` (`results.c`).
- **Threads** (the old `thread.c`): `thread_create`, `thread_create_prio` (`THREAD_PRIO_SOUND_OUT` = 0x40, `THREAD_PRIO_SOUND_FEED` = 0x50 on the Vita), `thread_join`, `thread_pin_self`, `thread_self_is`, `thread_self_id`, `THREAD_CORE_ANY`, `THREAD_CORE_SYSTEM` (mask 0), `thread_core_count` (3 on the Vita); `thread_sema_*`; `thread_mutex_*` (the mixer's mutex); `thread_state_get` / `thread_state_set` (FPSCR and word of the game's generator), `thread_rand_state` (that word, "The game's random generator"). The handles are `intptr_t` (a `HANDLE` fits on the PC).
- **Work split over the cores** (`jobs.h`, `jobs.c`, common code built on the threads): `jobs_create(name, workers, first core, stack)`, `jobs_run(pool, fn, arg, n)` does `fn(arg, i)` for i from 0 to n − 1 on the workers and the calling thread, and returns when everything is done; `jobs_free`. The items are independent (each writes its own results): the result does not depend on the thread that did the item. Tried on the PC (32 cores, 31 workers, 20 passes of 37 and 100,000 items identical to the bit with the serial order). Since step E ("Simulation spread over several threads"), each worker has its own queue: `jobs_open` wakes it up for a cycle, `jobs_push(pool, number, fn, arg, item)` gives a job to the worker number modulo the workers while the calling thread goes on, `jobs_drain` waits for the end of everything and puts the workers back to sleep; `jobs_run` goes through the same queues. The steps use it on the PC (two workers by default) and on the Vita only with `~Simulation Workers` ≥ 1.
- **Controls**: `PlatPad` (the `PLAT_BTN_*` bits, the Vita's, checked at compile time; the sticks 0..255; the touch screen, `touches` and `touch_u`, `touch_v` from 0 to 1) read by `plat_pad_read`, once per frame: the menus, the loop and `controls_read` (batch 0, unchanged) read it. `PLAT_BTN_TOUCH` (bit 24) is the old `CTL_FRONT_TOUCH_BIT`. The game's devices (DIK keyboard, three pad slots, force feedback): `plat_joy_*`, `plat_keys`, `plat_focus`, `plat_ffb_*` since step D1 ("Commands and force feedback of the PC, common part"; they replace `plat_input_*` of step B).
- **The system's keyboard**: `plat_text_start(title, text, length)` and `plat_text_poll` (`PLAT_TEXT_RUNNING`, `_ENTER`, `_CANCEL`, `_GONE`); `textinput.c` keeps the boxes and the port's keyboard.
- **Sound output**: `plat_audio_open(48000, 512)`, `plat_audio_write` (waits until the block before is played), `plat_audio_close`. The mixer's thread and the streams' thread stay in `audio.c`, created by `thread_create_prio`.
- **Journal**: `log_line` (`main.c`) always writes `log.txt` in `plat_port_dir` (kept blocks, journals of the three previous starts); `plat_log_echo` receives each line (nothing on the Vita; the console or the debugger on the PC).
- **Memory**: `plat_heap_size`, `plat_heap_used`, `plat_heap_info` (`PlatHeap`, what `mallinfo` gave), `plat_large_info` and `plat_large_malloc` (the large-block space: the `__wrap_malloc`… of `main.c` are in `plat_vita.c`), `plat_block_size`, `plat_block_range`, `plat_mspace_*` (the batches of `lotarena`). `common.c` reads the heap through the platform; compiled for the harness (`PHYS_HARNESS`), it keeps the "unknown" values of before (no floor), so the harness's command does not change.

**What moved**: `thread.c` and `thread.h` → `plat.h` / `plat_vita.c`; in `main.c`: the large-block space and `_newlib_heap_size_user` → `plat_vita.c`, the pad, the touch screen, the exits, the journal and `autotest.txt` → `plat_*`; `fsutil.c`, `mas.c`, `rfm.c`, `ai.c`, `apps.c`, `profile.c`, `replay.c`, `settings.c`, `sound.c`, `results.c`, `content.c`, `career.c`, `weather_fx.c`, `prof.c`, `audio.c`: files, folders, clock → `plat_*`; `textinput.c`: the IME dialog → `plat_text_*`; `glview.c`: the processor's clocks → `plat_start`, `vita3k.txt` → `plat_emulator_words`, heap figures → `plat_heap_info`; `spin.c`, `track.c`, `shaders.c`, `cockpit.c`, `occl.c`: heap figures, `mspace`, journals and test pictures → `plat_*`.

**`sce*` calls remain outside the platform**, all in the vitaGL rendering, for step A2: `glview.c` (`psp2/gxm.h`: vitaGL's context and `shader patcher` for the `prof patcher` line, `sceGxmFinish`, GXM textures of the cube maps and of the faces, `SCE_GXM_MULTISAMPLE_NONE` of `vglInitExtended`) and `shaders.c` (`psp2/gxm.h`: check of the GXPs of the shader cache, `sceGxmProgram*`, GXM attributes and streams of the programs). A comment of `physics.c` still cites `sceKernelGetProcessTimeWide`. **Since step A2** ("Rendering interface"): these calls are only in `gfx_vitagl.c` and `gfx_vitagl_prog.c`.

**2. The table of the port's choices** (`port.h`, `port.c`). One line per choice: its key in `rfvita_options.ini` (which keeps priority, as before), its value on the Vita (unchanged), in Vita3K where relevant, and on the PC, off: the game's behaviour. The code reads `port_value` (the key, otherwise the machine's value), `port_on` (≥ 0.5) or `port_fixed` (the machine's value alone: what is read before `rfvita_options.ini`, or at each allocation). The journal gives the table as the start reads it (line `port choices (Vita…)`, after the settings).

| Choice | Setting | Vita | PC | Read by |
|---|---|---|---|---|
| Cap of the cars' large textures | `~Texture Max Size` | 1024 | 0 | `main.c` → `texcache.c`, `spin.c` |
| Cache of the capped textures | `~Texture Cache` | 1 | 0 | `main.c` → `texcache.c` |
| Opponents' liveries reduced (half per added level) | `~Opponent Livery Size` (new) | 256 | 0 | `spin_livery.c` `livery_tex` |
| Mirror target limited | `~Rearview Target Limit` | 1024 | 0 | `cockpit.c` `mirror_target` |
| Dials and displays drawn by the processor | `~Cockpit Faces CPU` (new) | 1 | 0 (GPU targets, like the game) | `glview.c` `glview_target_mode` |
| Dial backgrounds capped | `~Cockpit Face Max Size` (new) | 512 | 0 | `cockpit.c` `store_image` |
| Textures per program | `~Program Max Maps` (new) | 3 | 0 (no limit) | `shaders.c` `key_map_cap` |
| Depth of a mod's pixel shader given to the vertices (the `L2LightFlare*` glows; the SGX writes no depth from a pixel program; "Shaders of the mods: the game's registers…") | `~Mod Depth Per Vertex` (replaces `~Mod Shader Mul` on 16 November 2026) | 1 | 0 (written by the pixel shader, like the game) | `hlsl.c` `hlsl_read` |
| Simulation on the second core (one frame of delay) | `~Simulation Threads` | 1 | 0 | `main.c` |
| Worker threads in the steps (step E: the AI's passes beside the controllers; the same result to the bit, not a change of the game) | `~Simulation Workers` (new) | 1 (core 2, since the test on the console of 15 November 2026) | −1: the useful number (two) | `main.c` → `simthread.c`, `ai.c` |
| Threads of the DXT encoder of `Compressed Textures` at loads (chunks of blocks; the same bytes, not a change of the game) | `~Texture Encode Workers` (new) | 0 (its heap) | −1: the cores minus one, 15 at most | `glview.c` → `image.c` |
| Limited catch-up (4 steps per frame after 4 slow frames) | `~Catch-up Limit` (new) | 1 | 0 (the game's rule: 0.5 s) | `main_drive.c` `drive_frame` |
| Skid probe only if a mark can be laid | `~FX Lazy Skid Probe` | 1 | 0 | `vfx.c` |
| Occlusion culling | `~Occlusion Culling` | 1 (0 in Vita3K) | 0 | `track.c` |
| Tests of the culling | `~Occlusion Parts` | 7 | 0 | `track.c` |
| Packed vertices of the programs (normals, tangents and binormals in bytes) | `~Packed Vertices` (new, step A2; read once) | 1 | 0 (floats, like the game) | `shaders.c` `packed` |
| GPU memory budget: added levels, holdbacks, raising of the track's textures | `~GPU Memory Budget` (new) | 1 | 0 (the game's level, nothing held back) | `glview.c` `glview_budget_begin`, `glview_budget_level` |
| Loading pauses (every 6 MiB sent, before each plan) | `~Load Pauses` (new) | 1 | 0 | `glview.c` `glview_budget_settle` |
| Most opponents of a session: the AI DRIVERS spinner offers no more, the field and Add AI stop there ("Number of opponents") | `~Max Opponents` (new; read at each session and when a series opens) | 12 | 0 (the game's rule: `Max Opponents` of the rFm, 103 at most) | `ai_field.c` `ai_opponents_max` → `bots_room`, `apps.c` `open_mod`, `race_results.c` `race_can_add_ai` |
| The Vita's pad through the port's file (`UserData/Controller/PS Vita.ini`, codes 1 to 8 and 32 + n, the port's capture); 0: the game's pairs, the profile's controller file (step D1) | `~Vita Pad Bindings` (new; read when the controls load and at each profile) | 1 | 0 | `controls.c` `controls_load`, `controls_set_player` |
| The PC's XInput pad read through XInput in place of DirectInput (DirectInput's layout, triggers also on S0 and S1, motors as the X and Y actuators of a rumble pad); 0: the pad as DirectInput shows it ("XInput pads of the PC…") | `~XInput Pads` (new; read at each enumeration of the devices: at start-up the machine's value, a profile that changes it makes them enumerate again) | 0 | 1 | `rfpc` `plat_pc_dinput.c`, `controls.c` `game_load` |
| Menus in a centred 4:3 box, the screen's height for 600 (one scale, 725.3 × 544 at 117.3) whatever `WidescreenUI`; 0: stretched over the interface's area, like the game (step D2) | `~Menus 4:3` (new) | 1 | 0 | `display.c` `display_menu_map` |
| Cross drawn at the menus' cursor (no system pointer); 0: the system's cursor, `cursor0..3.cur` | `~Drawn Cursor` (new) | 1 | 0 | `main.c` |
| `Max Framerate` and `Active Sleep Time` not applied (the vertical sync sets the rate); 0: applied like the game | `~No Frame Limiter` (new) | 1 | 0 | `display.c` `display_limit`, `display_loop_sleep` |
| Headlight beams per view at most, under `Max Headlights` ("Headlights (the game's rule)") | `~Max Beams` (new) | 4 | 0 (the game's rule: `Max Headlights` alone) | `lights.c` `lights_view_pass` |
| Headlight beams on the track only, never on the cars nor the moving objects, whatever `Headlights On Cars` ("Headlights (the game's rule)") | `~No Beams On Cars` (new) | 1 | 0 | `lights.c` `lights_car` |
| Different `.sfx` files kept for the other cars, besides the player's; beyond, a car sounds with the player's ("Sound (the game's rule)") | `~Opponent Sound Banks` (new) | 1 | 0 (each car has its sounds, like the game) | `sound.c` `bank_allowed` |
| Inside samples of the other cars read when a camera gets into one for the first time | `~Lazy Inside Sounds` (new) | 1 | 0 (read with the car) | `sound.c` `veh_load`, `veh_view` |
| Ground: lacking memory to build the game's ground, the scene's triangles as planes instead of a refused load ("Curved ground (the game's rule)") | `~Ground Planes` (new; read when a track loads; 1: always the planes, for comparing) | 2 | 0 (the game's ground, otherwise the track does not load) | `track_gdb.c` `ground_load` |
| `Scale=` on an instance's line: its pose scaled along the model's axes; 0: the key ignored, like the game ("Large scenes: regions, shared meshes, scaled instances and height grids (port choices)") | `~Instance Scale` (new; read when a track loads) | 1 | 1 | `track_scn.c` `scn_scale_line`, `mesh_move` |
| A GMT file named by several lines of a scene parsed once at the load, each line a copy; 0: read again for each line, like the game (same section) | `~Shared Mesh Files` (new; read when a track loads) | 1 | 1 | `track.c` `load_mesh`, `track_stream.c` |
| `HeightFile=` lines: a grid of heights made into a mesh at the load; 0: the key ignored, like the game (same section) | `~Height Grids` (new; read when a track loads) | 1 | 1 | `track_hgt.c`, `track_scn.c` `scn_mesh_key` |
| `StreamRegion=` lines: a scene's regions read when they come near the layout's path; 0: the key ignored, like the game (same section) | `~Stream Regions` (new; read when a track loads) | 0 | 1 | `track_stream.c`, `track_scn.c` `scn_scene_line` |
| How near the layout's path a region's box comes to load, in metres, when its line gives no `Within` (same section) | `~Stream Margin` (new; read when a track loads) | 0 | 800 | `track_stream.c` `stream_region_wanted` |
| Side of the shadow maps capped ("Shadows (the game's rule)") | `~Shadow Map Max Size` (new; read at each map) | 128 | 0 (the size written, 32 to 2,048) | `shadows.c` `cell_cap` |
| Cast shadows per frame at most, the nearest to the camera ("Shadows (the game's rule)") | `~Max Shadows` (new) | 12 | 0 (all those within `MaxShadowRange`) | `shadows.c` `collect_picks` |
| The distances at which the track's objects and the cars change to a simpler model or are no longer drawn (their meshes' `LODIn` and `LODOut`) times this in every view, the rear view and the reflections included, as a camera's `LODMultiplier` multiplies them; 1: the game's distances (PC manual, "The graphics presets") | `~Detail Distance` (new, 16 December 2026; read when a track loads; the launcher's presets 0.5 from Very low to Medium) | 1 (0.75 and 0.5 measured on Brianza at 960 × 544: as many triangles and draws) | 1 | `track.c` `track_lod_bias` |
| The GFX files beside a track's SCN read at its load after the series' `ShadersDir`, a shader name already known keeping its block; 0: `ShadersDir` only, like the game ("A track's own shaders: the GFX files beside its scene (port choice)") | `~Track Folder Shaders` (new, 16 December 2026; read when a track loads) | 1 | 1 | `shaders.c` `shaders_track_gfx` |
| With `Shadows` 4, the fixed `DYNAMIC` shadows on the track's moving receivers, never on the cars ("Shadows (the game's rule)") | `~No Shadows On Cars` (new) | 1 | 0 | `shadows.c` `project`, `shadows_cars_receive` |
| Shadow maps drawn at each frame for the cast shadows, in a row of one page, centred on its height ("Shadows (the game's rule)") | `~Shadow Maps Each Frame` (new; read when a track loads) | 1 | 0 (maps kept, redone like the game) | `shadows.c` `pool_draw` |
| Cube maps (reflections) resampled into a longitude / latitude map ("Rendering differences of the Vita") | (no key) `PORT_VITA_CUBE_LATLONG` | 1 | 0 (the six faces) | `gfx_vitagl.c` `gfx_tex_cube` |
| Maps of the other stages (specular, bump, detail) other than DXT1 / DXT5 compressed at load, one level | (no key) `PORT_VITA_STAGE_MAPS_DXT` | 1 | 0 (the file's texels and levels) | `gfx_vitagl.c` `upload_compressed` |
| Base maps sent as RGBA8 (TGA, BMP, uncompressed DDS, DXT2 / DXT3): levels redone by halves, always blended, sides in powers of two | (no key) `PORT_VITA_RGBA_MIPS` | 1 | 0 (the file's levels, the rule of `Texture Filter`) | `gfx_vitagl.c` `gfx_tex_rgba_mips` |
| Anisotropic filters of `Texture Filter` read as "Trilinear" | (no key) `PORT_VITA_NO_ANISOTROPY` | 1 | 0 | `gfx_vitagl.c` `upload_dds_chain` |
| `FSAA` of `Config.ini` not applied (960 × 544 without multisampling) | (no key) `PORT_VITA_NO_FSAA` | 1 | 0 | `gfx_vitagl.c` `gfx_init` |
| Receivers of a beam on the track: the chunks of the batches (384 indices) that the volume and the view touch at each frame, without a kept list; 0: the game's lists of whole meshes, redone every 0.1033 s ("Headlights (the game's rule)", continued on 16 November) | `~Beam Pieces` (new) | 1 | 0 | `track_draw.c` `track_project` |
| `.bik` video textures of the scenes (giant screens): their first picture only, decoded at load; 0: played as long as they are drawn, with `Play Movies` ("Bink videos: textures of the scenes…") | `~Still Track Videos` (new) | 1 | 0 | `movie.c` `movie_texture_open` |
| `SubViews=2` not applied: one view; 0: the game's three views ("Bink videos: textures of the scenes…; SubViews=2") | `~One View` (new) | 1 | 0 | `race_draw.c` `race_draw_execute` |
| An AI car whose stall has no stub in the AIW turns into its box and stops on it (the port's approach before c2303ac); 0: the game's rule, past the stall then set on PitPos ("Player's car under the AI compared with the real game at Brianza_JR: the stall without a stub…") | `~AI Turns Into Its Stall` (new, 23 November 2026; read at each session's start) | 1 | 1 (the user's choice: the port's improvement kept) | `ai_field.c` `stall_wp`, `ai_steps.c` `approach_stall`, `ai_walk.c` `walk_in` |
| In a formation before a standing start, an AI car (the player's under the AI included) whose grid slot has no branch in the AIW (Brianza_JR) parks on its slot as at a slot with its branch, and the lights come once the field is lined up; 0: the game's rule, the field drives on at the file law until Space ("Formation before a standing start on an AIW without the slots' branches: the real game and the port's choice") | `~AI Parks On Its Grid Slot` (new, 23 November 2026; read at each formation's start, and at each session's start for the player's car) | 1 | 1 (the user's choice) | `ai_formation.c` `slot_wp_of`, `ai_drive.c` `advance`, `ai_walk.c` `plan_walk`, `ai_formation.c` `slot_approach` |
| With `~AI Parks On Its Grid Slot` at 1, on a slot without its branch: the deceleration of the speed profile each car follows down to its slot (from Vf to 2 m/s, 6 m at 2 m/s, a stop at 1 m/s² 0.25 m short, the car set on its slot under 0.1 m/s; the other values are named constants of `ai.c`); 0: the first version, the walk's hop at the AI's full braking and the game's approach ("Formation before a standing start on an AIW without the slots' branches: the real game and the port's choice") | `~AI Grid Park Deceleration` (new, 23 November 2026; m/s²; read at each formation's start) | 2 | 2 (the port's choice) | `ai_formation.c` `park_speed`, `slot_approach`, `slot_aligned`, `ai_form_alignment` |
| At the end of a practice, a qualifying or a warm-up, the field's AI cars come in as after a race's flag: none leaves its garage any more, one in the lane on its way out comes in at its first pit entry; 0: the game's rule, a car waiting with relays left goes out once and does a lap ("AI: the end of a session outside a race like a race's end, the port's choice") | `~Session End Like A Race` (new, 23 November 2026; read at each test once the session is over) | 1 | 1 (the user's choice) | `ai_pits.c` `end_like_race`, `garage_exit`, `ai_drive.c` `advance` |
| Two cars of one pit at its stall: an AI car whose decision asks for its stop while another car of its pit (the player's included) has asked for its own, is in the lane for the stall, is served, stands on it or leaves it, decides again a lap later if its fuel reaches that lap; one that comes in all the same holds on the lane short of its stall while the stall is taken, and its crew waits; 0: the game's rule, its queue only for a stop asked and not yet in the lane ("AI: two cars of one stall") | `~Shared Stall Waits A Lap` (new, 23 November 2026; read at each decision and each tick of an approach) | 1 | 1 (the user's idea) | `ai_pits.c` `stall_wait_lap`, `ai_steps.c` `hold_for_stall`, `ai_pits.c` `crew_track`, `ai_traffic.c` `pit_file` |
| An AI car (the player's under the AI included) changes at a stop between its dry compound and the rain compound the game's preparation would take, toward the one that grips more at the wetness when the time it gains over the laps left pays the stop by its driver's margin; 0: the game's rule, the rain compound at the preparation only ("AI: rain tyres at a stop (the port's choice ~AI Weather Tyre Stops)") | `~AI Weather Tyre Stops` (new, 24 November 2026; read at each decision and each stop) | 1 | 1 (the user's request) | `ai_pits.c` `weather_tyres`, `wx_pays`, `weather_service` |
| The SKY dome of each track drawn by the port's sky: atmosphere of the game's hour, sun, moon, stars, volumetric clouds of the weather, lightning; 0: the game's sky pictures ("Dynamic sky, clouds, weathers and storms (the port's own)") | `~Dynamic Sky` (new, 24 November 2026; read at a session's start) | 0 (no room for the march) | 1 (the user's wish) | `track_sky.c` `sky_dome_pass`, `sky.c` |
| The clouds' march samples per pixel (8 to 256) of `~Dynamic Sky` | `~Sky Cloud Steps` (new) | 0 | 64 | `sky.c` `sky_session` |
| The clouds' light resolved at their surface (lit tops and sides, grey bases and hollows) of `~Dynamic Sky`; 0: the first version's light, flat ("Dynamic sky, clouds, weathers and storms (the port's own)") | `~Sky Cloud Volume` (new, 25 November 2026; read at a session's start) | 0 | 1 | `sky_program.c` `sky_program_text` |
| The clouds laid out by a map of the weather (coverage, cells, a warp of the volume), the volume read 1.6 times smaller, flat cumulus bases and sharp edges, for the view, the clouds' shadows and the camera's sun; 0: the volume's own map, scale and profile ("The clouds' weather map (port choice)") | `~Sky Cloud Map` (new, 3 December 2026; read when the sky's programs are made) | 0 | 1 | `sky_clouds.c` `map_make`, `cloud_at`, `map_text` |
| With `~Sky Variety`, its middle and high layers drawn as thin volumes lit as the low clouds (three samples through the middle one, one through the high one), patterns that do not repeat, the weather's map, the same depth in the clouds' shadows and the camera's sun; 0: the first version's flat layers ("The middle and high layers remade (port choice)") | `~Sky Cloud Layers` (new, 3 December 2026; read when the sky's programs are made) | 0 | 1 | `sky_program.c` `layers_text`, `k_layer_funcs`, `k_layer_body`, `mid_tau`, `high_tau` |
| Under the dynamic sky, the track's painted cloud layers (`CLOUDSNY…`, `CLOUDRNY…` under `SKYBOXI`) drawn over it as the game draws them; 0: left out, the rest of `SKYBOXI` drawn ("The track's painted clouds under the dynamic sky (port choice)") | `~Sky Track Clouds` (new, 3 December 2026; read at a track's load) | 1 (the game's) | 0 | `track_sky.c` `sky_hidden`, `sky_dome_loaded` |
| The scene's sun, ambient and fog colours from the dynamic sky's atmosphere and clouds (a cloud over the sun dims it, overcast and rain darker, the lightning's flash); 0: the GDB's colours of the hour | `~Sky Scene Light` (new; read at a session's start) | 0 | 1 | `track_tod.c` `tod_apply`, `sky.c` `sky_scene_light` |
| The weather's spinner's fifth entry `Variable` (the port's changing weather), saved as the game's 4; 0: 4 is the game's mode 4 | `~Variable Weather` (new) | 1 | 1 | `settings.c`, `race_weather.c` `weather_option`, `weather.c` `variable_steps` |
| The rain's loop and the storms' thunders of the pack `packs/weather/` in place of the game's absent `Ambient\thunder_N.wav`; 0: the game's (silence) | `~Weather Sounds` (new) | 1 | 1 | `sound.c` `sound_weather_*`, `weather_fx.c` |
| Lienz's drops on a track whose TDF declares none, their draws the port's own; 0: drops only where the TDF says | `~Rain On Every Track` (new; read at a track's load) | 0 | 1 | `track_gdb.c` `tdf_load`, `particles.c` `particles_declare_own` |
| The whole scene's cast shadows from the sun of the game's hour, five cascades of depth maps read by the main view's lit programs (the game's projected maps then not drawn, their blots kept); 0: the game's shadows ("Dynamic sun shadows, cloud shadows and raindrops (the port's own)") | `~Dynamic Shadows` (new) | 0 | 1 | `track_sun.c` `track_sun_shadows`, `platforms/pc/src/vulkan/vk_frame_shadows.c`, `vk_prog.c` |
| The cascades' map side (texels) | `~Dynamic Shadow Map Size` (new) | 0 | 4096 | `track_sun.c` `track_sun_shadows` |
| The last cascade's reach about the eye (m) | `~Dynamic Shadow Range` (new) | 0 | 800 | `track_sun.c` `track_sun_shadows` |
| The sun's apparent diameter that gives the shadows their penumbra (degrees; 0: every shadow as sharp as the smallest filter) | `~Dynamic Shadow Sun Size` (new, 25 November 2026) | 0 | 0.53 (the real sun) | `track_sun.c` `sun_view_params`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `k_sun_funcs` |
| The smallest filter's radius about a point (texels of its cascade): the sharpest edge a shadow may have | `~Dynamic Shadow Filter` (new, 25 November 2026) | 0 | 0.85 | `track_sun.c` `sun_view_params`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `k_sun_funcs` |
| A track's lightmap (a map multiplied in at another uv pair) fades toward white where the sun is hidden; never a car's map; 0: none, as the game ("A second map multiplied over the first") | `~Dynamic Shadows Fade Lightmaps` (new) | 0 | 0 (1 before 13 December 2026) | `shaders.c` `lightmap_bits`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `fragment_glsl` |
| The dynamic sky's clouds shade the ground (a map of the sun through them, moving with the wind); 0: none | `~Cloud Shadows` (new) | 0 | 1 | `sky_weather.c` `sky_cloud_shadow_render` |
| With `~Cloud Shadows`: the clouds' shadow map marched through the view's extinction (40 samples), read through the sun's disc at the clouds' height (its penumbra), the sky's light given back by the clouds over the ground about the camera rather than over its own sun; 0: the first version's shadows ("Cloud shadows that follow the clouds (port choice)") | `~True Cloud Shadows` (new, 3 December 2026; read when the sky's programs are made) | 0 | 1 | `sky_program.c` `tcs_text`, `area_sun`, `sky_cloud_shadow_penumbra`; `vk_prog_glsl.c` `put_sun_funcs` |
| The port's lit programs in linear light: the sun on each face by the cosine of its angle (no face held at white within some 40 degrees of it), the sky's light by the surface's direction from the dynamic sky's atmosphere (bluer from above, the ground's bounce from below, the overcast's from above), the ambient never more than the sky's share of the light at the sun's height; the night, the lamps and the glows the game's ("Directional light (port choice)"); 0: the game's light | `~Directional Light` (new, 3 December 2026) | 0 | 1 | `sky_atmosphere.c` `sky_dir_light`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `k_dl_funcs` |
| The sky's light in the main view darkened where the scenery and the cars hide the sky from a surface (GTAO's horizons in the depth prepass, an edge-keeping blur; never the sun, the lamps or the glows; the PC only: PC manual, "Ambient occlusion (port choice)"); 0: none | `~Ambient Occlusion` (new, 3 December 2026) | 0 | 1 | `platforms/pc/src/vulkan/vk_frame_prepass.c` `ao_pass`, `vk_prog.c` `k_ao_main` |
| Its radius (m) and its strength (the occlusion to this power) | `~Ambient Occlusion Radius`, `~Ambient Occlusion Strength` (new, 3 December 2026) | 0, 0 | 1.5, 1 | the same |
| The port's rain in the air (thin streaks about the camera) in place of the game's drops; 0: the game's drops | `~Rain Streaks` (new) | 0 | 1 | `sky_weather.c` `sky_rain_draw`, `particles.c` |
| The wet ground darker and glossy, the drops' impacts and rings on it; 0: none | `~Wet Track Look` (new) | 0 | 1 | `platforms/pc/src/vulkan/vk_prog_glsl.c` `sun_wet` |
| Drops on the windscreen or the visor in the cockpit views; 0: none | `~Raindrops On Screen` (new) | 0 | 1 | `sky_weather.c` `sky_drops_draw` |
| A map of the water the track's relief holds and gathers, made at its load from the game's ground over the AIW's corridor (its depressions filled to their spill, its runoff), cached; the rain fills it, it dries with the track, the wheels throw its water out (the value: its cell, m); 0: none ("Standing water, puddles and aquaplaning (port choices)") | `~Standing Water` (new, 24 November 2026; read at a track's load) | 0 | 0.5 | `water.c`, `track_water.c` `water_load`, `race_weather.c` `water_tick` |
| A wheel in that water: wetter in the water filling the road's texture, lifted (partly, then wholly past the critical speed) and dragged by the water above it; 0: the game's tyre | `~Aquaplaning` (new, 24 November 2026) | 0 | 1 | `physics_multibody.c` `aqua_eval`, `mb_tyre`, `physics_ai.c` `ai_tyre` |
| A slick (a compound its files do not mark as treaded) on a paved ground in the wet keeps, of its dry grip, the share a smooth tyre keeps of a treaded one's on wet asphalt at its speed (0.81 at 32 km/h, 0.57 at 64, 0.50 at 97 and above; Gallaway et al. 1974), never more than its `WetLatLong`, blended in by the road's water (none on a dry road, all of it once the water fills the road's texture: the rain's sheet flow on a reference track of the FIA's rules, or the wetness's water when deeper); the player's tyre and the AI's (its tyre, its tables, its weather stops); with `~Aquaplaning` every other compound has a tread; nothing on the dry; 0: the game's tyre ("Slicks in the wet (port choice)") | `~Slicks In The Wet` (new, 25 November 2026; read at a car's load) | 1 | 1 (the user's request) | `physics_files.c` `compound_slick`, `slick_wet`, `phys_slick_film`, `phys_slick_water`, `physics_tyres.c` `tyre_eval`, `physics_ai.c` `ai_tyre`, `physics_state.c` `phys_slick_table_ratio`; `ai.c` `perf_slick`, `ai_pits.c` `wx_grip` |
| The game's rain compound ("Wet Compound") shown by one word of the dictionary's language in the garage and the pit menu (French Pluie, German Regen, Italian Pioggia, Spanish Lluvia, Portuguese Chuva, Czech Dest, English Rain) where the game's dictionaries give a phrase (French "Type pour pluie"); any other compound as the game's; 0: the dictionary's text ("Language of the game (the game's rule)") | `~Rain Tyre Name` (new, 25 November 2026) | 1 | 1 (the user's request) | `common.c` `lang_compound`; `garage.c`, `race.c` (pit menu) |
| The materials `TREAD`, `TREADMED` and `TREADLOW`, whose image follows the compound, stay each car's own (renamed after the car's load as the game's generic materials are): in a mixed field every car shows its own tread images; 0: the game's registry by name, the first car loaded with such a material giving its textures to every later car's ("Rain treads (port choices)") | `~Tread Per Car` (new, 28 November 2026) | 1 | 1 (the user's request) | `matreg.c` `matreg_car_end` |
| Each wheel's `TREAD` materials show the image of the compound mounted on that wheel (a front and a rear compound may differ); 0: the game's, one image for the car, the compound mounted last ("Rain treads (port choices)") | `~Tread Per Wheel` (new, 28 November 2026) | 1 | 1 (the user's request) | `physics_state.c` `phys_tread_wheels`; `ai.c` `ai_wheel_spin`; `race.c`; `spin_car.c` (`g_spin_tread`) |
| A tyre instance whose GEN writes one tyre per compound for a third-party plugin (its `LODIn` raised by 10000, so that the game never draws it: WEC 2024-25's hypercars, Shift Street's F1 2014 to 2016) shows the tyre of the compound mounted on that wheel, in the range its line writes once the 10000 is taken off, and changes it with the compound at a stop; drawing only; 0: the game's, those tyres never drawn ("Compound tyre meshes (port choice)") | `~Compound Tyre Meshes` (new, 16 December 2026) | 1 | 1 (the author's choice) | `spin_load.c` `compound_tyres`; `spin_car.c` `part_lod_range`, `part_lod_ok`; `physics_state.c` `phys_wheel_compounds`; `ai.c` `ai_wheel_compounds` |
| No rain under a roof found in the scene's opaque meshes, those of every Track Detail (garages, bridges, tunnels, grandstands): no water in the map's cells, no streak, splash, ring, puddle or spray, the ground dry to the eye, no new drops on the screen; 0: the rain everywhere | `~Rain Shelter` (new, 24 November 2026) | 0 | 1 | `track_water.c` `water_roof_gather`, `track_scn.c` `scn_water_mesh_line`, `water.c` `water_open`, `sky.c`, `platforms/pc/src/vulkan/vk_prog.c` |
| The weather's fog no nearer than the visibility of the rain falling (by its rate: Atlas's observed visibility since 26 November 2026), never farther than the dry day's, and the dynamic sky no longer halves it under the rain; 0: the game's fog states (the AIW's planes) | `~Rain Visibility` (new, 25 November 2026) | 0 | 1 | `track_tod.c` `fog_weather` |
| The map's water drawn as puddles (needs `~Standing Water`); 0: none | `~Puddles` (new; the map's since 24 November 2026) | 0 | 1 | `sky_weather.c` `sky_puddle_at`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `wt_at` |
| With `~Rain Splashes`, the splashes too small or too far to be drawn by themselves drawn together over the wet ground of the main view: a veil as thick as their layer seen at the eye's angle, and glints about a pixel wide, to the end of the view ("The rain's splashes: the impacts, the distance and the veil (port choices)"); 0: none | `~Rain Splash Veil` (new, 25 November 2026) | 0 | 1 | `splash.c` `veil_draw`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `sky_water` |
| The least width on the screen (pixels) of a splash's crown drawn by itself | `~Rain Splash Pixels` (new, 25 November 2026) | 0 | 3 | `splash.c` `frame_rain` |
| The most splashes drawn by themselves in a frame (past it the least drop drawn grows with the distance) | `~Rain Splash Budget` (new, 25 November 2026; read at the first rain) | 0 | 4000 | `splash.c` `frame_rain` |
| Threads that build the splashes beside the drawing thread, small units taken as they come and drawn in the order of fixed shares (-1: the cores but one, twelve at most, drawn in the order of four; 0: the drawing thread alone) | `~Rain Splash Workers` (new, 25 November 2026; read at the first rain) | 0 | -1 | `splash.c` `splash_field` |
| With `~Rain Splashes`, the cars' spray as drops thrown by each wheel where it is, by the water under it then, carried by the car's wake, drawn as drops near the eye and as a mist farther ("The cars' spray: drops thrown by the wheels (port choice)"; the value: the most parcels of drops in the air); 0: the first version's plume of puffs | `~Spray Drops` (new, 26 November 2026; read at the first spray) | 0 | 12000 | `splash.c` `spr_throw`, `spray_drops` |
| The cars take the rain: each car model's vertices' exposure to the sky and heat (made once, cached), each car's 32 x 32 wetness map seen from above (wetting under the open sky, drying, its wheels' water), its surfaces darker and glossier with a film of water, whatever program draws them; the value its strength ("Rain on the cars (the port's own, after a clean-room spec)"); 0: the game's, no water on the cars | `~Rain Car Wetness` (new, 3 December 2026) | 0 | 1 | `rainfx.c`, `rainfx_expo.c`, `rainfx_car.c`, `platforms/pc/src/vulkan/vk_prog_glsl.c` `car_rain`, `rain_over_vertex_glsl` (over the parts whose programs do not read it: `vk_frame_rain.c` `vk_rain_over`) |
| With `~Rain Car Wetness`, drops landing on the cars, beading and running down their sides in streaks, turned with the car's speed, on the body and the glass seen from outside within 30 m (two maps repeated over every car, moved on at 60 Hz); the value their strength; 0: none, no map made | `~Rain Car Drops` (new, 3 December 2026) | 0 | 1 | `rainfx_maps.c`, `platforms/pc/src/vulkan/vk_rain.c`, `vk_prog_glsl.c` `car_rain` |
| With `~Rain Car Wetness`, the water on the glass of the car the camera follows: the glass unwrapped by the port at a model's load (cached), drops landing with the rain, the speed and the spray, clinging, running with the gravity, the car's accelerations and the air, their trails, film and fog, simulated on the graphics card every frame ("Rain on the cars (the port's own, after a clean-room spec)"); 0: none, the glass as the game draws it | `~Rain Windscreen` (new, 3 December 2026; read at a model's load and each frame) | 0 | 1 | `rainfx_glass.c`, `platforms/pc/src/vulkan/vk_glass.c`, `vk_prog_glsl.c` `glass_vertex_glsl` |
| With `~Rain Windscreen`, from the cockpit, the scene behind the windscreen bent through its drops (the screen copied once before the glass is drawn); 0: the water seen without bending what is behind it | `~Rain Glass Refraction` (new, 3 December 2026) | 0 | 1 | `vk_prog_glsl.c` `glass_vertex_glsl`, `vk_frame_copies.c` `vk_glass_copy` |
| With `~Rain Windscreen`, the driver's breath fogs the glass near his mouth while the car stands or creeps (gone toward 40 km/h); 0: none | `~Rain Breath Fog` (new, 3 December 2026) | 0 | 1 | `rainfx_glass.c`, `vk_glass.c` |
| With `~Rain Windscreen`, the wipers wipe the water: the car's own (`WIPERLEFT`, `WIPERFIGHT`, as the game turns them), else one made by the port from each closed car's windscreen (and from an open car's whose driver looks through it), switched on and off with the rain; the water pushed ahead of the blade, its streaks, the wiped arcs on every car's glass seen from outside; 0: none, the water stays where it lies | `~Rain Wipers` (new, 3 December 2026) | 0 | 1 | `rainfx_glass.c` `glass_wipers_deduce`, `spin_wipers.c` `rain_own_wipers`, `vk_glass.c`, `vk_prog_glsl.c` `car_wipe` |
| The pieces a wiper file moves drawn on both sides, each with its own light (a cockpit's blade is often modelled for the driver's eye alone and shows its missing back once it has turned); 0: the side their material draws, as the game ("A wiper on two arms") | (no key) `PORT_WIPER_BOTH_SIDES` | 1 | 1 | `spin_wiperarm.c` `wf_both_sides` |
| On the pit branch going in and in the lane, an AI car heading along it keeps behind any car in its path (the human player's included) the speed from which it could stop 7 m behind it on half its braking, the car ahead braking at its limit or stopping at its stall (Gipps' law), without the 5 m/s floor; 0: the game's rule, the lane's file at 7 m with the floor of 5 m/s ("AI: the human player in the pit lane") | `~AI Careful In Pit Lane` (new, 23 November 2026; read at each tick of a car there) | 1 | 1 (the user's request) | `ai_traffic.c` `lane_care` |
| Every AI car of the field but the safety car on the human player's physics: the multibody model and the player's tyre, stepped at the player's 360 Hz, a model of its own built from its own vehicle and setup, the player's automatic box with the auto clutch, driven by the stock AI controller (the wheels' grip read in the AI tyre's meaning, its pedals held at the tyres' peak at each step), the human's grip (docs/AI_PLAYER_PHYSICS.md); a car whose PM the model cannot run stays on the AI's model; online the server's choice for its session ("Multiplayer: the AI the server chooses"); 0: the game's | `~AI Player Physics` (new, 13 December 2026; read at each session's start; off by default, the author's decision of 18 December 2026: the launcher's switch turns it on) | 0 (never on the Vita) | 0 | `physics_ai_full.c`, `ai_field.c` `plant` |
| In a formation's two files, the car of a row with the later grid place goes at most 2 m ahead of its row partner (the human player's car too while he keeps his place), and the law on the car its row partner follows keeps the gap's sign; under a caution, a car out of the pits takes its place in its file by its place on the track and keeps its next crossing of the line; 0: the game's rule, the heads each 20 m behind the safety car and a distance without a sign, a car out of the pits at the tail with its next crossing taken back ("The places kept in the formation's queue and behind the safety car") | `~Queue Places Kept` (new, 11 December 2026; read at each tick of the formation, at a pit exit and a line crossing under a caution) | 1 | 1 (the author's request) | `ai_formation.c` `row_hold`, `law_on`; `ai_yellow.c` `file_place`, `line_count` |
| Under a caution, the safety car's place in the queue stays continuous when it passes the AIW's start in the timing sector the caution set (its exit from `[AUX]` 1 before the line): the queue follows it at once, and a car out of the pits under the caution takes its counter; 0: the spec's rule, the head reads it a lap behind and crawls at 5 m/s until it comes round (the same) | `~Safety Car Pickup` (new, 11 December 2026; read at each tick of the safety car) | 1 | 1 (the same) | `ai_formation.c` `sc_lap_seam` |
| An rFm whose `SafetyCar` line has no name (`SafetyCar = ""`) has no safety car: none in any session, a rolling start's field led by its first car, an incident's local yellow only; 0: the game's rule, the first car of the mod's sorted list ("An empty SafetyCar line, a track without [AUX] 1") | `~Empty Safety Car Is None` (new, 13 December 2026; read at the choice of the car) | 1 | 1 (the user's request) | `apps_field.c` `safety_car_vehicle`, `race_stewards.c` `cautions_on` |
| On a track whose AIW does not give the safety car's place, the safety car called out starts from the end of the pit lane; 0: the game's, from the world's origin, where it stands parked (the same) | `~Safety Car Starts In The Lane` (new, 13 December 2026; read when it is called out) | 1 | 1 (the origin may have no way to the track) | `ai_formation.c` `sc_start_place` |
| In the formation and under a caution, a green chevron over the car the player must follow (the "Stay Behind" message's car, the safety car when he heads the queue), above its vehicle label; on an online client the car the server's race control names (protocol 24); 0: the message alone (the same) | `~Formation Guide` (new, 11 December 2026; read at each frame) | 1 | 1 (the same) | `race.c` `race_follow_mark`, `hud.c` `follow_mark_draw`, `race_net.c` `race_net_queue_view` |
| The AI cars' bodies dented as the game dents every car's: an opponent model keeps the CPU mesh of its deformable parts, each dented car a copy of the parts a dent moved and their buffers; 0: the drawing dents the player's car only (the hulls of every car are dented on both machines: the simulation) ("Deformation of the cars: the game's rule, every car") | `~Deform AI Cars` (new, 23 November 2026; read at a model's load and at each dent) | 0 (memory) | 1 (the game) | `spin_dent.c` `dent_prepare`, `race_replay.c` `dents_take` |
| The lamps' meshes (head, brake, reverse, rain, warning lights: units and glows) move with the body dented under them, a small one whole (turned and carried by the body's nearest vertices), a larger one vertex by vertex; 0: the game's, they keep their place ("Deformation of the cars: the lights and the other parts follow the body (port choice)") | `~Lights Follow The Body` (new, 24 November 2026; read at a model's load) | 1 | 1 (the user's choice) | `spin_dent.c` `dent_follow_prepare`, `dent_follow` |
| The same for every other instance the damage file does not name (a bumper, mirrors, handles, interiors, pieces it leaves out), but the wheels, spindles, steering wheel, wipers, driver, cockpit, pulled suspension and instruments; 0: the game's, they keep their place | `~Parts Follow The Body` (new, 24 November 2026; read at a model's load) | 1 | 1 (the user's choice) | `spin_dent.c` `follow_inst_ok`, `dent_follow` |
| With the two choices above, the radius of an instance's sphere under which it moves whole, its shape kept (m) | `~Follow Rigid Radius` (new, 24 November 2026; read at a model's load) | 0.35 | 0.35 | `spin_dent.c` `dent_follow_prepare` |
| A dent's weight across its reach: the bell (1 − s²)², flat at the point and at the rim; 0: the game's cone 1 − s ("Deformation of the cars: a more realistic dent (port choice)"; the drawing only) | `~Dent Falloff` (new, 24 November 2026; read at each dent) | 1 | 1 (the user's choice) | `spin_dent.c` `dent_rule`, `deform.c` `deform_apply` |
| A vertex deeper along the push than the point counts as this many times nearer along it: a nose shortens behind the hit; 1: the game's sphere | `~Dent Crush Along The Hit` (new, 24 November 2026) | 2 | 2 (the user's choice) | the same |
| The folds of crushed sheet metal across the hit: the weight times 1 + this cos(2π a / `~Dent Fold Length`); 0: none, as the game | `~Dent Folds` (new, 24 November 2026) | 0.25 | 0.25 (the user's choice) | the same |
| The folds' wavelength (m) | `~Dent Fold Length` (new, 24 November 2026) | 0.12 | 0.12 | the same |
| A vertex goes along a dent only as deep as that dent asks, less what it already is (metal yields again only past its deepest load); 0: every dent adds its move, as the game | `~Dent Yield Memory` (new, 24 November 2026) | 1 | 1 (the user's choice) | the same |
| A big hit near a wheel that stays on moves its hub for good: shifted on its carrier along the push (wheelbase, track), turned by the hit's moment (toe, camber), rubbing then locked past further sets; the player's car and the AI's (an AI car so hit pits), the drawing and the replay with them, mended by any repair; 0: the game's, a hit only bends the player's wheels ("The deformation's suspension and hub (port choice)") | `~Hub Damage` (new, 24 November 2026; read at a car's load) | 1 | 1 (the user's request) | `physics_damage.c` `hub_hit`, `physics_multibody.c` `mb_bend`, `physics_damage.c` `hub_drag`, `race_replay.c` `hub_draw` |
| The part of a hit's x (the bend's measure, (load − `WheelBend`) / (`WheelDetach` − `WheelBend`)) past which the hub moves | `~Hub Damage From` (new, 24 November 2026) | 0.5 | 0.5 | the same |
| The hub's shift along the push, m per unit of x past the start, and its length at most (m) | `~Hub Shift`, `~Hub Shift Limit` (new, 24 November 2026) | 0.1, 0.1 | 0.1, 0.1 | the same |
| The hub's turn about the hit's moment, degrees per unit of x past the start, and its toe and camber at most (degrees) | `~Hub Turn`, `~Hub Turn Limit` (new, 24 November 2026) | 6, 8 | 6, 8 | the same |
| The hub's set past which the wheel rubs (to its full pedal's brake torque) and past which it is locked | `~Hub Drag From`, `~Hub Lock From` (new, 24 November 2026) | 0.75, 1 | 0.75, 1 | the same |
| A hit that leaves a wing or a DEBRIS on with a load past half its threshold breaks the mounts of its half nearer the hit: it hangs from the other half, its end dragging on the ground pulls at the car and throws sparks; a second such hit or its dragging tears it off; 0: the game's, a piece is on or free ("Pieces half torn off and soft bodies (port choice)") | `~Part Half Torn Off` (new, 24 November 2026; read at a car's load) | 1 | 1 (the user's request) | `physics_damage.c` `semi_hit`, `semi_drag`, `part_go` |
| That share of the piece's threshold; the friction of its dragging end | `~Part Half Torn Off From`, `~Part Drag Friction` (new, 24 November 2026) | 0.5, 0.5 | 0.5, 0.5 | the same |
| A half that hangs takes the air's pressure over its area, rearward, on the car; past the strength of its crease (or of its other half's mounts, when weaker) it tears off as its own free object (or the whole piece goes); a dragging half torn off by its friction goes alone; 0: none, a hanging piece goes whole ("Panels, hinges and pieces torn off by the air (port choice)") | `~Part Torn Off By The Air` (new, 24 November 2026; read at a car's load) | 1 | 1 (the user's request) | `physics_damage.c` `semi_air`, `chunk_go`, `piece_hurt`; `objects.c` `objects_replay_chunk` |
| A crease's and a half's mounts' strength, in the piece's weights (its damage file's mass), less what the hits took of it | `~Part Hinge Strength` (new, 24 November 2026) | 8 | 8 | the same |
| A wing's half that hangs or is gone takes its share of the wing's lift and drag (an AI car's downforce toward its damaged one), what came off takes its weight off the car; 0: the game's, a hanging wing gives its whole downforce, a piece gone weighs on | `~Part Loss Changes The Car` (new, 24 November 2026; read at a car's load) | 1 | 1 (the user's request) | `physics_damage.c` `wing_keep`, `wing_share_lost`, `semi_weight` |
| A wing or a `DEBRIS` that no longer rests on the body, directly or through pieces that do (its pylons or the cover it sits on gone, its half cut away), comes off as its own object (the car's speed and spin at its place, no draw of the game's tables); an instance that never comes off and rested only on pieces or pieces' halves gone goes with them; a soft piece's groups of triangles rest on what they touch, in a panel its mounts hold (25 November 2026); what rests on what read from the model's meshes at its load; 0: the game's, each piece holds on its own ("Nothing hangs on nothing: pieces and panels without a support (port choice)") | `~Part Needs A Support` (new, 24 November 2026; read at a car's load) | 0 (the load's reading: about ten times the PC's 33 ms a model, up to 1 s) | 1 (the user's request) | `spin_pieces.c` `support_prepare`, `support_panels`, `spin_draw.c` `inst_carrier_half`, `spin_soft.c` `soft_settle`; `physics_damage.c` `support_check`, `support_launch` |
| A piece a dent reached, hanging or knocked off is drawn as rigid panels joined by hinges that bend, keep a set and break (no face stretched; the lattice of beams until 24 November 2026 evening); 0: rigid, as the game, a half torn off cut away; the drawing only | `~Soft Pieces` (24 November 2026; read at a model's load and every frame) | 0 (the panels stand: a half torn off cut away, one buffer per change) | 1 (the user's request) | `soft.c`, `spin_soft.c` `soft_prepare`, `soft_clip_part`, `soft_split_part`, `spin_car_soft`, `soft_object_frame` |
| The hinges: a panel's swing about its hinge (Hz), its damping ratio, the fold that stays (degrees), the fold from flat that breaks a hinge (degrees, where every panel stays held) | `~Soft Hinge Frequency`, `~Soft Hinge Damping`, `~Soft Hinge Yield`, `~Soft Hinge Break` (new, 24 November 2026; they replace `~Soft Piece Frequency`, `~Soft Piece Damping`, `~Soft Piece Yield`) | 8, 0.1, 6, 120 | 8, 0.1, 6, 120 | the same |
| The opening (metres) of a seam that stays, past which it tears: a join of two groups of a piece's triangles across a hinge, away from its axis, opened by the hinge's set; a group no join that holds ties any more to what holds the piece comes off and falls; 0: a seam never tears (only a hinge that breaks parts them) ("Nothing hangs on nothing: pieces and panels without a support (port choice)") | `~Soft Seam Tear` (new, 25 November 2026; read every frame) | 0 (the panels stand) | 0.03 | `spin_soft.c` `soft_settle`, `soft_join_gap` |
| While a car's headlights are on in the dark, its instruments lit from behind: the faces of the gauges with their needles, the readouts and the LCD the cockpit info names, the screens, dials and clusters its model names so, its switches softer; the light as strong as the scene is dark by the game's own measure (none by day), a material's own emissive kept when larger ("Lit instruments with the headlights (port choice)"); 0: the game's | `~Lit Instruments` (new, 24 November 2026; the value: the light at night, a share of the face's picture) | 0.6 | 0.6 (the user's wish) | `spin_meshes.c` `lit_class`, `shaders.c` `backlight_of`, `shader_light_block` |
| A picture of the cockpit or of the steering wheel made as the head lamps' glows (a base map of several images, its animation mode 0, not an instrument the cockpit drives) shows image 1 while the car's headlights are on, image 0 otherwise, by the glows' own rule ("Lit cockpit pictures with the headlights (port choice)"); 0: the game's, image 0 always | `~Lit Cockpit Pictures` (new, 14 December 2026) | 1 | 1 (the user's wish) | `spin_meshes.c` `head_image_part`, `spin_car.c` `part_image` |
| Each headlight beam a light added to what it reaches: the receiver's own colour x the lamps' illuminance (a dipped beam's profile, 1 / d^2 from the car's lamps, N.l) x the eye's exposure of the hour, the projector's picture as its stencil, the fog, the water's reflection on a wet ground; 0: the game's projection, a screen of the picture ("Headlight beams as light (port choice)") | `~Beam Light` (new, 24 November 2026; the value: each lamp's peak intensity, cd) | 0 | 20000 (the user's wish; a dipped headlamp's) | `lights.c` `lights_view_pass`, `beam_exposure`, `shaders.c` `shader_proj_light_text` |
| With `~Beam Light`, the beams seen in the air: the weather's mist and the air scatter the lamps' light toward the eye (the rain's glow of the head lamps then left to it); 0: none | `~Beam In Air` (new, 24 November 2026) | 0 (no screen pass of the sky's) | 1 | `lights.c` `lights_air_draw` |
| With `~Beam Light`, each car's lamps the colour its mod gave its projector picture: the mean colour of its lit texels, when it is not a white, tints the warm white as it stands against the stock white picture, at the same luminance; read at the car's load; 0: the warm white for every car ("Headlight beams as light (port choice)") | `~Beam Colour From The Mod` (new, 26 November 2026) | 1 (no cost a frame; `~Beam Light` 0) | 1 | `spin_projectors.c` `beam_colour`, `lights.c` `car_colour` |
| Each car's headlight projector picture the file its own window finds (its archive and member), so cars whose pictures differ keep their own, and their lamps' colour; 0: the game's, one picture per name for the scene, the first car loaded giving it to every other ("Headlight beams as light (port choice)") | `~Projector Per Car` (new, 27 November 2026; the user's wish; hidden in the launcher) | 1 (a few small pictures at a load) | 1 | `spin_projectors.c` `upload_projector` |
| The `.zip` files of the game's `Mods` folder mounted as if they were unpacked under the game's folder: a stored member read in place, a compressed one unpacked once into the port's cache, nothing ever written in an archive; 0: none, the game's folders alone. A `.7z` is never mounted since 8 December 2026 (the PC's value was 2, zip and 7z; "Mod archives (port choice)", "The choice") | `~Mod Archives` (new, 28 November 2026; the player's wish; read at the start: the machine's value or `rfpc.ini`'s line) | 1 | 1 | `modfs.c`, `modarc.c`, `plat.h` `plat_sys_*`; `main.c` `modfs_mount` |
| The menus of the series, read in place of the game's: its archive's files under `UIData` (`UI.OSC`, its MAS files), as the game with the mod unpacked over its folder, or the menus' file its rFm's `ConfigOverrides` names (`OptionsDir` and `OSCFile`: GTPC's `UIData\PTC\UI.osc`); 0: the game's menus whatever the series, the rest of the series' archive's rule unchanged ("Mod archives (port choice)", its conflicts) | `~Mod Menus` (new, 28 November 2026; the player's choice: "the game's own menus, until I decide"; read at the start; the menus read again at each change of series that changes them since 8 December 2026, the rFm's `OptionsDir` read since the same day, "Change of series (port choice)") | 0 | 0 | `modfs.c` `modfs_set_menus`, `resolve`; `main.c` `menus_reload` |
| Under `rFm`, `GameData\Vehicles`, `GameData\Locations` and `GameData\Talent` only rFactor's own content (a clean rFactor 1.255's names) and the archives of the `Mods` folder read: a mod installed loose there (its folder, its rFm, a VEH or a GDB added to a folder of the game, its talents) left out of every file call, one line of the log each, offline, online and on the dedicated server, and never read before an archive's file; the rest of the game's folder read as before; 0: every loose file read, as the game ("Mods folder only (port choice)") | (no key) `PORT_MODS_FOLDER_ONLY` (new, 3 December 2026, the user's wish; `~Mods Folder Only` until 8 December 2026, when the author took its switch away) | 1 | 1 | `modfs.c` `modfs_only_mods`, `stocklist.c`; `main.c` |
| A folder at the top of the `Mods` folder read as a mod, as its zip would be (ordered as `<name>.zip`, an archive of the same name left for it, its files read as they are at each opening, nothing written in it), offline only: the multiplayer and the dedicated server mount the archives alone; 0: the archives alone ("A folder of Mods as a mod") | `~Mod Folders` (new, 4 December 2026; the user's wish; read at the start: the machine's value or `rfpc.ini`'s line) | 1 | 1 | `modfs_folders.c` `modfs_set_folders`, `modarc.c` `ARC_DIR`; `apps_mp.c` `apps_mods_online`; `main.c` |
| While a mod's series is chosen, no file of another series' mod (an archive with an rFm) read, in its own folders as in the game's, and its folders holding nothing read not listed: each series sees the game, its own archive and the archives without an rFm, as with its mod alone in the game's folder; `rFm` every series'; the game's series reading every mod's; 1: only the files another series' mod puts into the game's own folders (`GameData\Shared`'s shaders, `GameData\Talent`'s drivers, `GameData\Vehicles`' common files, `UIData` with `~Mod Menus` 1, a stock sounds' folder) not read; 0: the archives' rule alone ("Each series' mod apart (port choice)") | `~Mod Series Apart` (new, 21 December 2026; the user's wishes: "the zipped mods influence each other", "the other mods must not be detected when I select a series"; hidden in the launcher: it changes the cars, the tracks and the talents, so a race; read at the start) | 2 | 2 | `modfs_rules.c` `holders_find`, `apart_here`, `holder_reader`, `folders_seen`, `resolve`; `modfs.c` `file_at`, `dir_at`; `content.c` `cat_cache_keep_aside`; `main.c` |
| The Spectator Cameras command opens a free camera flown like a drone (keyboard and mouse, or an XInput pad since 5 December 2026, for videos) in place of the track's spectator cameras, from the view shown; pressed again, back behind the watched car; any other camera leaves it; 0: the game's spectator cameras (`docs/PORTING_PC.md`, "The drone camera (the port's own)") | `~Drone Camera` (new, 4 December 2026; the user's wish; read at each press) | 0 | 0 | `drone.c`; `race_cameras.c` `press_drone`, `drone_camera_frame` |
| With `~Drone Camera`, the drone's speed step, 0 to 17 (0.25 m/s at 0, doubled every two steps: 8 m/s at 10, 90 m/s at 17), set with the mouse's wheel and kept in the profile (`docs/PORTING_PC.md`, "The drone camera (the port's own)") | `~Drone Speed` (new, 4 December 2026; read at the drone's start) | 10 | 10 | `drone.c` `keep_level` |
| With `~Drone Camera`, a factor of the drone's time constants (0.35 s its speed, 0.15 s its view, 0.25 s its lens, 1.4 s its return behind the car), 0.05 to 10 (`docs/PORTING_PC.md`, "The drone camera (the port's own)") | `~Drone Smoothing` (new, 4 December 2026; `rfpc.ini`, hidden in the launcher) | 1 | 1 | `drone.c` `drone_start` |
| With `~Drone Camera`, the least height of the drone's eye over the track's drawn ground (m), reached smoothly; no wall stops it (`docs/PORTING_PC.md`, "The drone camera (the port's own)") | `~Drone Min Height` (new, 4 December 2026; `rfpc.ini`, hidden in the launcher) | 0.5 | 0.5 | `drone.c` `floor_hold` |
| With `~Drone Camera`, the mouse's look follows the drone's speed step: the turn per pixel times the square root of the speed over 8 m/s (2 at most), the view's easing longer when slower, so that a slow shot also turns slowly and smoothly; 0: the same look at every speed (`docs/PORTING_PC.md`, "The drone camera (the port's own)") | `~Drone Look Follows Speed` (new, 4 December 2026; the user's wish of the same day; `rfpc.ini`, hidden in the launcher) | 1 | 1 | `drone.c` `look_scale` |
| With `~Drone Camera`, the seconds the drone takes at its slowest speed step to reach 98 % of its speed, and to stop: the keys' velocity eased in and out by a ramp before the inertia, with no jolt at the start of a slow shot; the ramp shorter as the step rises and gone from step 10 (the inertia alone, as before); 0: the inertia alone at every step (`docs/PORTING_PC.md`, "The drone camera (the port's own)") | `~Drone Slow Ramp` (new, 5 December 2026; the user's wish of the same day; `rfpc.ini`, hidden in the launcher) | 5 | 5 | `drone.c` `ramp_tau` |
| A server with `Unique Vehicle Check` says which cars are in use (protocol 19): CLIENT TEAM SELECT draws a car another driver has in red with his name and refuses it with a message before the track loads; a client the server still refuses (two drivers on the same free car) joins again and chooses again; 0: the game's, nothing asked, sent or marked, the server's refusal only ("Multiplayer: the cars in use") | `~MP Used Cars` (new, 4 December 2026; the user's wish of the same day; hidden in the launcher) | 1 | 1 | `net_cars.c` `used_on`, `net_used_car`; `apps_mp.c` `mp_used` |
| A server's archive kept apart in `Mods/Servers` (protocol 21) that no session read for this many days deleted by the game, at its start or back at the menus after an online session, downloaded again at the next session on its server; 0: never by its age ("Multiplayer: same name, other content"; `docs/MULTIPLAYER.md`, "The servers' copies cleaned") | `~MP Server Copies Days` (new, 5 December 2026; the author's request of the same day; hidden in the launcher) | 30 | 30 | `srvcopy.c` `srvcopy_clean`; `main_mp.c` `srvcopy_menus` |
| The GiB the servers' copies of `Mods/Servers` may take: above it, the least recently read deleted first until they are back under it (never a download refused for it); 0: no limit (the same) | `~MP Server Copies Max` (new, 5 December 2026; the same) | 10 | 10 | the same |
| A server's race waits for its drivers (protocol 23): each says Ready (DRIVE at the monitor or the band's READY button; a driver in his car is ready), every ready driver gets into his car at the same moment once all are (never before 3 s ahead of the game's own start: 32 s standing, 35 s formation or rolling), and a driver not ready at the countdown's end stays in his garage, disqualified; a joiner during the countdown gets a car; the server's own choice for every platform; 0: the game's start on the session's clock, a race's joiner refused a car ("Multiplayer: the race's joiner and the start when every driver is ready") | `~MP Ready Start` (new, 11 December 2026; the author's request of 7 December 2026; hidden in the launcher, the host's page and the launcher's Dedicated page) | 1 | 1 | `net_ready.c` `host_session`, `host_decide`; `net_cars.c` `host_ready`; `race_session.c` `race_start_drive` |
| With `~MP Ready Start`, the countdown's seconds, 10 to 600 (the host's page cycles 30, 60, 90, 120, 180, 300) | `~MP Ready Countdown` (new, 11 December 2026; the same) | 90 | 90 | `net_ready.c` `countdown_s` |
| A server's sessions draw the whole animated pit crew on every machine, whatever each player's `~Animated Pit Crew` (protocol 27); the stops the same either way; 0: each player's own choice ("The crew switched off, a server's forcing and the same pack online") | `~MP Force Pit Crews` (new, 17 December 2026; the author's request of the same day; hidden in the launcher, the host's page and the launcher's Dedicated page) | 0 | 0 | `net_crews.c` `crews_host_start`, `crews_session`; `crew_load.c` `crew_drawn_level` |
| Colour of a `Clear=False` view of the SCN filled with the fog's colour (the game leaves it undefined); 0: left as the machine has it ("Keys of the scene, reflections and animated instances") | (no key) `PORT_VIEW_NO_CLEAR` | 1 | 1 | `track_draw.c` `track_draw` |
| A mesh of the scene's texture `MIRROR.BMP` drawn inside the rear view itself shows the game's grey (the game reads the map it draws into, undefined); 0: the map read all the same ("Mirrors: the texture MIRROR.BMP, not a material's name; Toggle Mirror's key (the game's rule)") | (no key) `PORT_MIRROR_IN_MIRROR` | 1 | 1 | `cockpit.c` `cockpit_mirror_shown` |
| The player's multibody model in float (24 bits, NEON); 0: in double, like the game ("Multibody in double precision on the PC") | (no key: a type, chosen by the build: `MB_DOUBLE`, `RFV_DEFINITIONS_PC`) `PORT_MULTIBODY_FLOAT` | 1 | 0 | `mbody.h` `mbreal`; `port.c` `port_report` |
| The rest of the player's car (tyres, legs, aerodynamics, engine torque, drivetrain, aids, bent wheels, the driver's head, the efforts on the bodies, its fields paired with the AI's object) and the free objects' bodies in float; 0: in double where the game keeps double ("Multibody in double precision on the PC") | (no key: a type, chosen by the build: `PHYS_DOUBLE`, `RFV_DEFINITIONS_PC`) `PORT_PLAYER_FLOAT` | 1 | 0 | `simreal.h` `preal`; `physics*.c`, `objects.c`; `port.c` `port_report` |
| The float expressions of the AI's files (`physics*.c`, `ai.c`) evaluated in float; 0: in double, rounded to float where stored, as the game's x87 at 53 bits ("Multibody in double precision on the PC", fourth part) | (no key: chosen by the build: `AI_EVAL_DOUBLE`, `RFV_DEFINITIONS_PC`) `PORT_AI_FLOAT_EVAL` | 1 | 0 | `physics*.c`, `ai.c` (`eval_method` pragma); `simreal.h` `AI_FLOAT_EVAL`; `port.c` `port_report` |
| Level bias of a stage bounded to −3.875..+4 in eighths (GXM field); 0: the bias as it is ("Materials and textures") | (no key) `PORT_VITA_LOD_BIAS_RANGE` | 1 | 0 | `gfx_vitagl.c` |
| vitaGL's vertex pool | no key (read at start-up; `vpool=N` in `vita3k.txt`) | 3 MiB | 0 (not applicable) | `gfx_vitagl.c` `gfx_init` |
| Heap | no key (before `main`) | 128 MiB | 0 (the system's heap) | `plat_vita.c` |
| Large-block space | no key | 92 MiB | 0 (none) | `plat_vita.c` |
| Blocks sent to this space | no key | 64 KiB and more | 0 | `plat_vita.c` |
| Heap floor | no key | 4 MiB | 0 | `common.c` `mem_floor` |
| Emergency reserve | no key | 2 MiB | 0 | `main.c` |
| Largest archive member read | no key | 64 MiB | 0 (no limit) | `mas.c` |
| A car GMT of this size and more (KiB) read from its last primitive to its first, its block cut after each: the file and its meshes' arrays never whole side by side ("Second loading of a track in Vita3K: render targets; large-block space") | `~Mesh File Shrink` (new; read at each file) | 4096 | 0 (read whole, then given back) | `gmt.c` `parse_reversed`, `spin.c` |

The Vita's byte values read before `main` (heap, large-block space) come from `PORT_VITA_HEAP_BYTES`, `PORT_VITA_LARGE_BYTES`, `PORT_VITA_LARGE_MIN` (`port.h`), which the Vita column repeats.

**Choices that are not yet in the table**:
- specific to the vitaGL rendering, not applicable in Vulkan, all in the vitaGL implementation since step A2 ("Rendering interface"; the compact vertices became the choice `~Packed Vertices` there): cube maps resampled into a longitude / latitude map (1024 × 512 at most); RGBA stage maps recompressed into DXT by vitaGL; no anisotropy (`Texture Filter` X2 to X16 as trilinear); compact vertices (normals in bytes); 960 × 544 without multisampling; parameter buffer (32 MiB), ring of the uniforms (2 MiB, `CMakeLists.txt`), memory of the *shader patcher*, threshold of 32 MiB of `vglInitExtended`, floor of 8 MiB left to vitaGL (`GPU_FLOOR`) and fallback "one level smaller" when its heaps are full;
- tied to a choice of the table: the full-size livery of the car watched (the port's addition, has an effect only if the liveries are reduced); the margins of the texture cache (64 MiB, 16 MiB, files of 128 KiB and more);
- to confirm in the game before making it a choice: stereo car sounds folded into mono (`sound.c`, `AUDIO_MONO`); quads of the effects oriented once for the view and the mirror;
- fixed-size tables of the port (`MAX_MESHES`, `MAX_TEX`, `INST_MAX`, `SPIN_TEX`, 64 voices…): to make dynamic on the PC if a mod exceeds them. The **per-car** tables are no longer part of them since 15 November 2026 ("Number of opponents (the game's rule)").

**3. The lists of sources** (`cmake/sources.cmake`): `RFV_SOURCES_COMMON` (the game and the port's logic, 43 files, among them `port.c` and `jobs.c`), `RFV_SOURCES_VITA` (`plat_vita.c`, `plat_vita_fs.c`) and `RFV_SOURCES_VITAGL` (`glview.c`, `shaders.c`, `hlsl.c`, `spin.c`, `track.c`, `cockpit.c`, `particles.c`: what still calls vitaGL). `platforms/vita/CMakeLists.txt` reads them; the PC's CMake (`platforms/pc/CMakeLists.txt`) reads the same file (`RFV_SRC_DIR` can be set before). The catalogue is now also keyed on `plat_vita_fs.c` (`build_id.cmake`); since 14 November 2026, on the platform's file layer given by the caller (`RFV_CATALOG_VITA`, `CATALOG_PLATFORM`).

**Checks** (build 8957ec8 against this work):
- **PC harness**, command unchanged: `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`; the 32 outputs of `refs.sh` identical to the byte (`cmprefs.sh`).
- **Common code compiled for the PC**: the 43 files of `RFV_SOURCES_COMMON` compile for Windows x64 (`python -m ziglang cc -c -std=c11`, with only `zlib.h` and `build_id.h` beside them): no header of the Vita.
- **Vita3K, Brianza_JR**: `race drive log track=Brianza_JR walldrive simlog steps=1 nopad cmd=Pause@14,Pause@16`, in `serial` and in `parallel`, both builds: the 780 `sim` lines up to step 3,600 identical to the byte between the four tests; Pause at 14 s and resume at 16 s through `cmd=` ("PAUSED", clock frozen); `walldrive` up to the wall. Journal: the same kinds of lines (only new one: `port choices`), the same hash of the catalogue, the same `budget:` lines within the emulator's noise (64 KiB of `gpu free` from one start to another of the same build). `navtest noime`: the 32 steps of the menu identical. Captures of the window at the first `perf:` (grid): 135 and 906 pixels different by more than 8/255 between the builds (parallel, serial), 244 between two starts of the same build (1,067 to 1,465 measured before).
- **VPK** built (`platforms/vita/build_vpk.ps1`), without a new warning.
- A test reading the journal during the race that locked `log.txt` (reading without sharing) made Vita3K stop twice out of two, with both builds; read with sharing, no stop any more.

**For step A2 (rendering) and the PC skeleton**:
- The window, the graphics context and the swap stay in `glview.c` (`glview_init`, `glview_swap`); `plat_start` only does the system. The Vita's GPU clocks are set by `plat_start`.
- `glview.h` is in pure C: it is the natural base of the rendering interface; the seven files of `RFV_SOURCES_VITAGL` still mix the game's logic and the drawing. (Done since: "Rendering interface".)
- The PC must provide all of `plat.h`, including `plat_large_malloc` (a `malloc`), `plat_heap_size` = 0 (no floor), `plat_emulator_words` = 0, `plat_own_root` = `run/`, `plat_game_root(0)` = the installation, `thread_core_count` = the logical cores, and `plat_id` = `PLAT_PC` (the whole table off).
- The PC's controls: `plat_pad_read` fills the menus' `PlatPad` from the keyboard and the first pad; the reading of the game's pairs is written since step D1 ("Commands and force feedback of the PC, common part").
- `garage_monitor.c` takes the game's root for its `UserData` (`garage_set_player`): on the PC it will need the own root; it is compiled by the harness, hence its place apart. **Done** on 14 November 2026 (`plat_own_root`, "Garage, replays and the catalogue's key on the platform layer").

### Rendering interface (step A2 of the PC version, 14 November 2026)

Everything the game draws goes through a common interface in C, `gfx.h`. The drawing logic (what to draw, order, LOD, culling, sorting, choice of the programs according to the materials and the game's rules) is common code; the machine's calls are in one implementation per machine: vitaGL on the Vita (`gfx_vitagl.c`, `gfx_vitagl_prog.c`), Vulkan on the PC (`rfpc`, step C). **Nothing changes on the Vita** (checks below).

**1. The interface (`gfx.h`).**
- **Machine and frame**: `gfx_init`, `gfx_screen_size` (960 × 544 on the Vita), `gfx_frame_begin` (screen cleared), `gfx_frame_end` (explicit end of frame: the frame goes to the display, with the system's dialog over it if needed), `gfx_frame_number`, `gfx_finish`.
- **Passes and views**: `gfx_target_bind` (a target or the screen, the viewport covers it), `gfx_target_create` / `gfx_target_free` (colour, optional depth, 2048 at most), `gfx_viewport`, `gfx_scissor`, `gfx_clear`; a 3D view, `gfx_view_3d` (`GfxView3D`: viewport, planes of the frustum, direction of the front faces, light of the base program; depth cleared, test "≤", without culling or blending), `gfx_view_frustum` (the sky, with a far plane further away), a 2D view, `gfx_view_2d`. The game's views stay named steps of `glview.c`, above: `glview_begin_scene` (main view and mirror), `glview_target_bind`, `glview_target_begin2d` (dials drawn by the GPU), `glview_begin` / `glview_swap`.
- **Matrices**: values (columns, OpenGL's order): `gfx_mat_identity`, `gfx_mat_mul`, `gfx_mat_translate`, `gfx_mat_rotate`, `gfx_mat_scale`. There is no matrix stack any more: `track.c` and `spin.c` hold their model-views (view, free objects, sky, car, wheels, steering wheel, debris, showroom platform) and give them to the programs or to the base program. On the Vita these functions redo vitaGL's computation (its transposed matrices, `matmul4_neon`, `sincosf_c` and `normalize3_neon` of libmathneon): the model-views are identical to the bit to those of GL's stack before; a portable C version does the same products (the rotation takes `sinf`, `cosf` and an ordinary normalisation there instead of the NEON estimate: the same result within rounding).
- **States** (`GfxState`): blending and its factors (the game's D3DBLEND numbers), depth test and write, comparison, back faces removed, depth bias (Overlay Z Bias). `gfx_state` sets everything; `gfx_blend`, `gfx_blend_func`, `gfx_depth_test`, `gfx_depth_write`, `gfx_depth_func`, `gfx_cull`, `gfx_depth_bias` change one field of the current state.
- **Textures, in the game's formats**: `gfx_tex_rgba` / `gfx_tex_rgba_mips`; `gfx_tex_file` (a file of the game: DDS DXT1/BC1, DXT3/BC2, DXT5/BC3 or uncompressed, TGA, BMP, JPEG; `mip_mode` 0 one level, 1 the file's levels at the nearest (Texture Filter "Bilinear"), 2 two levels blended ("Trilinear"), 3 to 6 likewise with anisotropy X2 to X16; `skip`: levels of the file skipped, the game's detail rule); `gfx_tex_file_has_chain`; `gfx_tex_stage` / `gfx_tex_stage_rgba` (maps of the other stages: specular, bump, detail); `gfx_tex_cube` (cube map, the one the reflection reads); `gfx_tex_face` and `gfx_tex_write_rect` (dial composed by the processor, written in place); `gfx_tex_repeat`, `gfx_tex_free`; `gfx_tex_estimate` (size for the budget); `gfx_tex_texel` and `gfx_tex_data` (tests and counts). A texture without room is made one level smaller and noted, as before (`glview.c`).
- **Buffers**: `gfx_buf_new`, `gfx_buf_data` (static or dynamic; 0 without room: nothing is kept and the batch or the part is not drawn), `gfx_buf_free`, `gfx_buf_peek` / `gfx_buf_storage` (tests, counts); blocks of GPU memory that the processor writes and that the draw reads in place (`gfx_block_alloc`, counted by the budget; `gfx_block_new`, without), `gfx_buf_block`; `gfx_bind_vertices`, `gfx_bind_indices`.
- **The game's programs**: the description `GfxProgDesc` (family `GfxProgFeat`, UV pair of each sampler, vertex, alpha test, mod shader), `gfx_prog_make`, `gfx_prog_make_mod` (a mod's HLSL shader analysed by `hlsl.c`), `gfx_prog_use`; parameters in blocks: `GfxFrameParams` (once per frame, or when the projection or the fog change), `GfxMatParams` (once per material), the model-view (per draw, when it changes), a mod's registers (`gfx_prog_reg`); maps `gfx_prog_maps` (each sampler read takes the unit of its rank in the order RS_T0..RS_CUBE, `shader_prog_units`; a mod: sN on unit N), default maps `gfx_prog_default_map` (white, flat bump, black); vertex `GfxLayout` and `gfx_prog_arrays`; `gfx_prog_unbind`.
- **Base program** (the old fixed pipeline: the materials without a program of their own, the test word `noshaders`, the 2D; plus the headlights' quad since 15 November 2026: their beams are a program, `f.proj`, "Headlights (the game's rule)"): vertex arrays (`gfx_basic_arrays_on` / `_off`, `gfx_basic_pointers`, `gfx_basic_client`), map (`gfx_basic_texture`, `gfx_basic_bind`), colour, alpha test, sunlight (`gfx_basic_lighting`, `gfx_basic_lit`, `gfx_basic_light` with the given view), fog (`gfx_basic_fog`), model-view (`gfx_basic_modelview`).
- **Draws**: `gfx_draw_indexed` (triangles, 16-bit indices of the bound buffer), `gfx_draw_indexed_client`, `gfx_draw_2d` (vertices x, y, u, v, RGBA8 colour).
- **A device's loss** (25 November 2026, PC manual "The crashes of 25 November"): `gfx_targets_epoch` counts the times every render target lost its picture (the PC's device made again after a loss, its targets cleared as the game's `Reset` clears its target textures; 0 on the console). What the common code draws into a target only when the target's picture changes is drawn again when the count moves: the cockpit's faces drawn by the GPU (`cockpit_render`: the game draws its faces every frame, the port only on a change; a readout whose value stays, the rF3's LCD, stayed black after a loss), a still reflection mapper's faces (`track_mappers_frame`, at its timer's next turn), the fixed shadow maps (`shadows_update`, as at the sun's signal), the studio's thumbnails (`race_studio_thumbs_exec`). The diagnostic labels `gfx_mark` (the object the next draws are of and its car: `spin_car.c` a part's instance with `spin_set_draw_id`'s car, `track.c` the scene's or the sky's lots, the animated crew, the splashes, the veil, the effects, the beams in the air) and `gfx_mark_clock` (the session's clock, `cameras_frame`) change no drawing: the PC's renderer keeps them with each draw under its option `Checkpoints` and writes them at a loss; the console's do nothing.
- **Read-back for the tests**: `gfx_read_pixels`; the check of the 2D targets at start-up, on request (`gfx_target_selftest`, `gfx_target_report`, `gfx_target_check`, `gfx_target_flip`, `gfx_face_level_mode`).
- **Memory and counts**: `gfx_mem_room`, `gfx_mem_free`, `gfx_mem_free_kib`, `gfx_mem_extra`; pieces of the "mem" lines (`gfx_mem_heaps`, `gfx_mem_probes`, `gfx_mem_chains`, `gfx_mem_index_line`); lines specific to the machine written with "prof gpu:" (`gfx_stats_lines`: on the Vita "prof vgl:", "prof vita3k:", "prof patcher:", "prof pace:") and the end of "prof gpu:" (`gfx_stats_tail`: the mip chains); Vita3K's vertex ring (`gfx_note_*`, `gfx_fetch_room`). The GPU memory budget, its counts and its plans stay common (`glview.c`) and serve the implementations (`glview_acct_*`, `glview_room_for`, `glview_tex_room`, `glview_buffer_room`…).

For Vulkan: the state of a draw comes entirely from the interface (`GfxState`, the program and its blocks or the base program, the vertex, the buffers, the pass); nothing is read back from the machine, no state comes from elsewhere. The functions of one field change the current state; the implementation groups at the draw (pipeline = state + program + vertex + pass, taken from a cache, or Vulkan 1.3's dynamic states for the faces, the depth and the blending). `GfxFrameParams` and `GfxMatParams` are uniform blocks, the model-view a push constant. The end of frame is explicit (`gfx_frame_end`), each pass on a target is opened by its name (`gfx_target_bind`, then the views).

**2. What became common, what stays with vitaGL.**
- **Common** (`RFV_SOURCES_COMMON`, 50 files): `glview.c` (the common drawing layer: the screen and its targets as the game uses them, projection of the scenes, 2D of the HUD and the menus — grouped, recorded and replayed quads, clipping, debug font —, GPU memory budget, "prof gpu:" and "mem" lines, words of `vita3k.txt`), `shaders.c` (the material's level, families and descriptions of the programs, downgrades, cap of the maps, vertex, parameters per frame and per material, register of the programs made, program of the effects), `hlsl.c` (reading and analysis of the mods' HLSL shaders, their registers at each draw), `track.c`, `spin.c`, `cockpit.c`, `particles.c`. They compile for Windows x64 (`python -m ziglang cc -target x86_64-windows-gnu -c -std=c11`, with only `zlib.h` and `build_id.h` beside them): no header of the Vita.
- **vitaGL** (`RFV_SOURCES_VITAGL`): `gfx_vitagl.c` (initialisation of vitaGL and of its pools, swap and pace of the display, targets and FBOs, states, fixed pipeline, matrices in vitaGL's way, textures — DXT chains laid and swizzled by the port, recompression of the stage maps, cube maps in longitude / latitude, dials written in place —, check of the 2D targets, `vglAlloc` buffers and blocks, probes of the heaps, prof vgl / vita3k / patcher / pace lines) and `gfx_vitagl_prog.c` (CG of our programs written from their description, CG of the mods' shaders written from the analysis, cache of the GXPs compiled on the card, uniforms, texture units, vertex arrays, single stream for Vita3K). The `gl*`, `vgl*` and `sceGxm*` calls are only there now (264 and 81 lines).
- **What moved**: `glview.c` cut in two (the common layer keeps the budget, the counts, the 2D and the test words; the old vitaGL code moved into `gfx_vitagl.c` as it was); `shaders.c` cut in two (common description and choice; generation of the CG, compilation, cache and uniforms in `gfx_vitagl_prog.c`); `hlsl.c` cut in two (common analysis; rewriting into CG in `gfx_vitagl_prog.c`); in `track.c`, `spin.c`, `cockpit.c`, `particles.c` each GL call became the interface's call that does the same thing, at the same place; the matrix stacks became values; `glGetFloatv` and `glIsEnabled` disappeared from the common code (the model-views are held, `gfx_basic_lit`). The old names `glview_upload_*`, `glview_target_*`, `glview_count_fetch`… remain as small functions of `glview.h` above the interface, for the callers.

**3. The game's programs (for step C: their GLSL equivalents).** The CG sources stay in `gfx_vitagl_prog.c`; here is what each program computes, what step C needs to write the GLSL without reading the CG again.
- **One program per description** (`GfxProgDesc`): the family (`GfxProgFeat`, read from the shader's name by `shaders.c`, see the table below), for each sampler (T0 to T3 diffuse, S specular, B bump, E reflection) the UV pair it reads or −1, the number of UV pairs of the vertex (1 to 4), the tangents, the alpha test. The material's level, the downgrades (ShaderDowngrade, lower levels, `L0BumpT0` / `L0DiffuseT0`), the cap of the maps (`~Program Max Maps`) and the gap of the families are decided before, in common: two machines that receive the same description draw the same thing. The programs are made at load (track, cars), never during a session.
- **Vertex** (`GfxLayout`): position (3 floats), normal (3 signed normalised bytes, or 3 floats if `~Packed Vertices` = 0, the PC), vertex colour (4 bytes in the GMT's b g r a order: the program reads it as rgba), 1 to 4 UV pairs (2 floats; the grounds go up to ~900), tangent and binormal (like the normal) for the bump.
- **Parameters**: per frame `GfxFrameParams` — projection; fog (start, end, density, mode 0 none / 1 linear / 2 EXP / 3 EXP2; mode 0 for the sky); sun in eye space, towards it; colour of the fog; the three rows of the rotation eye → world; per material `GfxMatParams` — Camb = scene ambient × material ambient + emissive (.a: the material's ambient alpha), Cdir = sun × diffuse, Cspec = sun × specular (.a: the power), k = percentage of the stage of the reflection or of T1, alpha reference (0 for a part that fades out), rgba tint; a lamp lit: Camb = 1, Cdir = Cspec = 0; per draw the model-view.
- **Vertex program** (all the families): eye position pe = position × MV, output pe × P; normal n = normalize(normal × MV, w = 0); vertex colour as rgba; lighting per vertex (DX7 family, `light` = 1): colour.rgb × saturate(Cdir × saturate(n · sun) + Camb) (`ambonly`: × saturate(Camb)); fog per vertex on the radial distance d = |pe|: linear saturate((end − d) / max(end − start, 0.001)), EXP exp(−density × d), EXP2 exp(−(density × d)²), without fog 1: f, the share of the own colour; passes on the normal (lighting per pixel, reflection, specular), the eye position (reflection, specular), tangent and binormal × MV (bump), the UV pair of each sampler.
- **Pixel program**:
  1. tk = map k at its UV pair;
  2. base: `valerp` lerp(T1, T0, vertex alpha); `lerpk` lerp(T0, T1, k); `matalpha` T0 × lerp(T1, 1, Camb.a); otherwise T0; then the next maps of the name, "x" multiplies, nothing between two maps adds; c = saturate(…);
  3. normal: bump N = normalize(nm.x × T + nm.y × B + nm.z × n), nm = map B × 2 − 1 (a null vector stays null: rsqrt(max(N·N, 1e-8))); otherwise N = normalize(n);
  4. lighting per pixel (`light` = 2): D = saturate(saturate(N · sun) × Cdir + Camb); otherwise D = 1;
  5. specular (Blinn, local eye): V = normalize(pe), H = normalize(sun − V), sp = pow(max(N · H, 0.0001), power); S map = saturate(sp × Cspec) × S.rgb; S colour = saturate(sp) × Cspec;
  6. rgb = c.rgb × D, a = c.a; the specular is added (rgb += S), except `specv` and the "alpha swap" form;
  7. reflection: R = reflect(V, N), Rw = normalize(rotation eye → world × R), E = cube map(Rw) × D; then according to `cube`: lerp(rgb, E, k) and a = lerp(a, 1, k); rgb += E × k; rgb += E × T0.a; lerp(rgb, E, T0.a); rgb += E × T1.a and a = saturate(T0.a + T1.a) (without T1: E × T0.a); rgb += E × T1.rgb; rgb += E × grey(T1); rgb += E × S.a; rgb += E × grey(S); "alpha swap": rgb += S × T0.a then E × S.rgb (without the map: T0.a instead); grey = (0.30; 0.59; 0.11);
  8. vertex colour: rgb × vcol.rgb, a × vcol.a (except `nov` outside DX7; in DX7 the lighting is already in it); `specv`: rgb += S × vcol.rgb afterwards;
  9. fog: rgb = lerp(fog colour, saturate(rgb), f); output (rgb, a) × tint; alpha test: rejected if output.a < reference ("≥" passes).
- **Gaps specific to the Vita**, not to be taken over in GLSL: the cube map is read as its longitude / latitude map (u = atan2(Rw.x, Rw.z) / 2π + 0.5, v = acos(Rw.y) / π); three maps at most (`~Program Max Maps` = 3 on the Vita, 0 on the PC); each uniform is declared with the exact number of components read (vitaGL copies as many floats as the call gives); Vita3K's word `rgbdbg` (diagnostic colour).
- **The program of the effects** (`shader_effect_ready`) is of the same family: without light, one map T0 × vertex colour, the scene's fog, × tint (the light of a shaded effect, 1 under NoShade; the common alpha), the packed vertex of the effects (28 bytes) on all the machines.
- **The families of the names of `coreshaders.mas`**: the port's decoding, name by name (`features_of`; the level is that of the GFX block; "light": vertex = DX7, pixel = DX8/DX9; "base": the combination of the diffuse maps; "S": specular, map or colour; "reflection": the form of E). The exe's internal ones (`screenT0`, `L0NoLighting`, `L1UseVertexOnly`, `L2UseVertexPixel`, `L0BumpT0`, `L0DiffuseT0`) and an unknown name are read the same way.

| Shader | Level | Light | Base | S | Bump | Reflection | Other |
|---|---|---|---|---|---|---|---|
| `L1BumpT0` | 1 | pixel | T0 | - | yes | - |  |
| `L2BumpT0` | 2 | pixel | T0 | - | yes | - |  |
| `L1BumpT0T1` | 1 | pixel | T0 + T1 | - | yes | - |  |
| `L2BumpT0T1` | 2 | pixel | T0 + T1 | - | yes | - |  |
| `L1BumpT0xT1` | 1 | pixel | T0 x T1 | - | yes | - |  |
| `L2BumpT0xT1` | 2 | pixel | T0 x T1 | - | yes | - |  |
| `L2BumpT0lerpT1VertexAlpha` | 2 | pixel | lerp(T1,T0,va) | - | yes | - |  |
| `L2BumpSpecT0` | 2 | pixel | T0 | - | yes | - |  |
| `L1BumpSpecMapT0` | 1 | pixel | T0 | S map | yes | - |  |
| `L2BumpSpecMapT0` | 2 | pixel | T0 | S map | yes | - |  |
| `L2BumpSpecMapLerpT0` | 2 | pixel | T0 | S map | yes | - |  |
| `L2BumpSpecMapT0LerpT1VertexAlpha` | 2 | pixel | lerp(T1,T0,va) | S map | yes | - |  |
| `L2BumpSpecMapT0MulT1MatAlphaVertexAlpha` | 2 | pixel | T0 x lerp(T1,1,Camb.a) | S map | yes | - |  |
| `L2BumpCMapT0` | 2 | pixel | T0 | - | yes | lerp k |  |
| `L2BumpCMapAddAlphaReflectT0` | 2 | pixel | T0 | - | yes | add T0.a |  |
| `L2BumpCMapAddAlphaReflectT0T1` | 2 | pixel | T0 | - | yes | add T1.a | T1 = reflection mask  |
| `L2BumpCMapAddColorReflectT0T1` | 2 | pixel | T0 | - | yes | add T1.rgb | T1 = reflection mask  |
| `L2BumpCMapAddGrayscaleReflectT0T1` | 2 | pixel | T0 | - | yes | add grey(T1) | T1 = reflection mask  |
| `L2BumpCmapSpecMapT0` | 2 | pixel | T0 | S map | yes | lerp k |  |
| `L2BumpCmapSpecMapAddAlphaReflectT0` | 2 | pixel | T0 | S map | yes | add T0.a |  |
| `L2BumpCmapSpecMapAddSpecularReflectT0` | 2 | pixel | T0 | S map | yes | add S.a |  |
| `L2BumpCmapSpecMapT0MulT1MatAlphaVertexAlpha` | 2 | pixel | T0 x lerp(T1,1,Camb.a) | S map | yes | lerp k |  |
| `L2TwoTonePaintT0` | 2 | pixel | T0 | colour | - | - |  |
| `L0CMapT0` | 0 | vertex | T0 | - | - | lerp k |  |
| `L1CMapT0` | 1 | pixel | T0 | - | - | lerp k |  |
| `L2CmapT0` | 2 | pixel | T0 | - | - | lerp k |  |
| `L0CMapAddT0` | 0 | vertex | T0 | - | - | add k |  |
| `L1CMapAddT0` | 1 | pixel | T0 | - | - | add k |  |
| `L2CmapAddT0` | 2 | pixel | T0 | - | - | add k |  |
| `L1CmapT0T1` | 1 | pixel | T0 + T1 | - | - | lerp k |  |
| `L2CmapT0T1` | 2 | pixel | T0 + T1 | - | - | lerp k |  |
| `L1CmapT0xT1` | 1 | pixel | T0 x T1 | - | - | lerp k |  |
| `L2CmapT0xT1` | 2 | pixel | T0 x T1 | - | - | lerp k |  |
| `L1CmapAddAlphaReflectT0` | 1 | pixel | T0 | - | - | add T0.a |  |
| `L2CmapAddAlphaReflectT0` | 2 | pixel | T0 | - | - | add T0.a |  |
| `L1CmapAddAlphaReflectT0T1` | 1 | pixel | T0 | - | - | add T1.a | T1 = reflection mask  |
| `L2CmapAddAlphaReflectT0T1` | 2 | pixel | T0 | - | - | add T1.a | T1 = reflection mask  |
| `L2CmapAddColorReflectT0T1` | 2 | pixel | T0 | - | - | add T1.rgb | T1 = reflection mask  |
| `L2CmapAddGrayscaleReflectT0T1` | 2 | pixel | T0 | - | - | add grey(T1) | T1 = reflection mask  |
| `L1CmapLerpAlphaReflectT0` | 1 | pixel | T0 | - | - | lerp T0.a |  |
| `L2CmapLerpAlphaReflectT0` | 2 | pixel | T0 | - | - | lerp T0.a |  |
| `L0CmapSpecT0` | 0 | vertex | T0 | colour | - | lerp k |  |
| `L1CmapSpecT0` | 1 | pixel | T0 | colour | - | lerp k |  |
| `L2CmapSpecT0` | 2 | pixel | T0 | colour | - | lerp k |  |
| `L2CmapSpecT0T1` | 2 | pixel | T0 + T1 | colour | - | lerp k |  |
| `L2CmapSpecT0xT1` | 2 | pixel | T0 x T1 | colour | - | lerp k |  |
| `L2CmapSpecMapT0` | 2 | pixel | T0 | S map | - | lerp k |  |
| `L1CmapSpecAddT0` | 1 | pixel | T0 | colour | - | add k | specular x vertex colour  |
| `L2CmapSpecAddT0` | 2 | pixel | T0 | colour | - | add k | specular x vertex colour  |
| `L2CmapSpecMapAddGrayscaleReflectT0` | 2 | pixel | T0 | S map | - | add grey(S) |  |
| `L2CmapSpecMapAlphaSwapSpecMapT0` | 2 | pixel | T0 | S map | - | S x T0.a + E x S |  |
| `L0NonDirectionalT0` | 0 | ambient | T0 | - | - | - |  |
| `L0NoLightingT0` | 0 | none | T0 | - | - | - |  |
| `L1NoLightingT0` | 1 | none | T0 | - | - | - |  |
| `L0DiffuseT0` | 0 | vertex | T0 | - | - | - |  |
| `L1DiffuseT0` | 1 | pixel | T0 | - | - | - |  |
| `L2DiffuseT0` | 2 | pixel | T0 | - | - | - |  |
| `L2DiffuseTexModT0` | 2 | none | T0 | - | - | - | without vertex colour  |
| `L0DiffuseT0T1` | 0 | vertex | T0 + T1 | - | - | - |  |
| `L1DiffuseT0T1` | 1 | pixel | T0 + T1 | - | - | - |  |
| `L2DiffuseT0T1` | 2 | pixel | T0 + T1 | - | - | - |  |
| `L0DiffuseT0xT1` | 0 | vertex | T0 x T1 | - | - | - |  |
| `L1DiffuseT0xT1` | 1 | pixel | T0 x T1 | - | - | - |  |
| `L2DiffuseT0xT1` | 2 | pixel | T0 x T1 | - | - | - |  |
| `L0DiffuseT0lerpT1` | 0 | none | lerp(T0,T1,k) | - | - | - |  |
| `L1DiffuseT0lerpT1` | 1 | none | lerp(T0,T1,k) | - | - | - |  |
| `L2DiffuseT0lerpT1` | 2 | none | lerp(T0,T1,k) | - | - | - |  |
| `L2DiffuseTexModT0lerpT1` | 2 | none | lerp(T0,T1,k) | - | - | - |  |
| `L0DiffuseT0lerpT1VertexAlpha` | 0 | vertex | lerp(T1,T0,va) | - | - | - |  |
| `L1DiffuseT0lerpT1VertexAlpha` | 1 | pixel | lerp(T1,T0,va) | - | - | - |  |
| `L2DiffuseT0lerpT1VertexAlpha` | 2 | pixel | lerp(T1,T0,va) | - | - | - |  |
| `L1DiffuseT0T1T2` | 1 | pixel | T0 + T1 + T2 | - | - | - |  |
| `L2DiffuseT0T1T2` | 2 | pixel | T0 + T1 + T2 | - | - | - |  |
| `L1DiffuseT0T1xT2` | 1 | pixel | T0 + T1 x T2 | - | - | - |  |
| `L2DiffuseT0T1xT2` | 2 | pixel | T0 + T1 x T2 | - | - | - |  |
| `L1DiffuseT0xT1T2` | 1 | pixel | T0 x T1 + T2 | - | - | - |  |
| `L2DiffuseT0xT1T2` | 2 | pixel | T0 x T1 + T2 | - | - | - |  |
| `L1DiffuseT0xT1xT2` | 1 | pixel | T0 x T1 x T2 | - | - | - |  |
| `L2DiffuseT0xT1xT2` | 2 | pixel | T0 x T1 x T2 | - | - | - |  |
| `L1DiffuseT0T1T2T3` | 1 | pixel | T0 + T1 + T2 + T3 | - | - | - |  |
| `L2DiffuseT0T1T2T3` | 2 | pixel | T0 + T1 + T2 + T3 | - | - | - |  |
| `L1DiffuseT0xT1T2T3` | 1 | pixel | T0 x T1 + T2 + T3 | - | - | - |  |
| `L2DiffuseT0xT1T2T3` | 2 | pixel | T0 x T1 + T2 + T3 | - | - | - |  |
| `L1DiffuseT0T1xT2T3` | 1 | pixel | T0 + T1 x T2 + T3 | - | - | - |  |
| `L2DiffuseT0T1xT2T3` | 2 | pixel | T0 + T1 x T2 + T3 | - | - | - |  |
| `L2DiffuseT0LerpT1xT2T3VertexAlpha` | 2 | none | lerp(T0,T1,k) | - | - | - |  |
| `L1DiffuseT0T1T2xT3` | 1 | pixel | T0 + T1 + T2 x T3 | - | - | - |  |
| `L2DiffuseT0T1T2xT3` | 2 | pixel | T0 + T1 + T2 x T3 | - | - | - |  |
| `L1DiffuseT0xT1xT2T3` | 1 | pixel | T0 x T1 x T2 + T3 | - | - | - |  |
| `L2DiffuseT0xT1xT2T3` | 2 | pixel | T0 x T1 x T2 + T3 | - | - | - |  |
| `L1DiffuseT0xT1T2xT3` | 1 | pixel | T0 x T1 + T2 x T3 | - | - | - |  |
| `L2DiffuseT0xT1T2xT3` | 2 | pixel | T0 x T1 + T2 x T3 | - | - | - |  |
| `L1DiffuseT0T1xT2xT3` | 1 | pixel | T0 + T1 x T2 x T3 | - | - | - |  |
| `L2DiffuseT0T1xT2xT3` | 2 | pixel | T0 + T1 x T2 x T3 | - | - | - |  |
| `L1DiffuseT0xT1xT2xT3` | 1 | pixel | T0 x T1 x T2 x T3 | - | - | - |  |
| `L2DiffuseT0xT1xT2xT3` | 2 | pixel | T0 x T1 x T2 x T3 | - | - | - |  |
| `L0ShadowDraw` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowDraw` | 1 | pixel | T0 | - | - | - |  |
| `L1ShadowDrawFP` | 1 | pixel | T0 | - | - | - |  |
| `L0ShadowDrawBump` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowDrawBump` | 1 | pixel | T0 | - | yes | - |  |
| `L1ShadowDrawBumpFP` | 1 | pixel | T0 | - | yes | - |  |
| `L0ShadowDrawTex` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowDrawTex` | 1 | pixel | T0 | - | - | - |  |
| `L1ShadowDrawTexFP` | 1 | pixel | T0 | - | - | - |  |
| `L0ShadowDrawTexBump` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowDrawTexBump` | 1 | pixel | T0 | - | yes | - |  |
| `L1ShadowDrawTexBumpFP` | 1 | pixel | T0 | - | yes | - |  |
| `L0ShadowProject` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowProject` | 1 | pixel | T0 | - | - | - |  |
| `L1ShadowProjectFP` | 1 | pixel | T0 | - | - | - |  |
| `L2ShadowProject` | 2 | pixel | T0 | - | - | - |  |
| `L0ShadowProjectAmbient` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowProjectAmbient` | 1 | pixel | T0 | - | - | - |  |
| `L2ShadowProjectAmbient` | 2 | pixel | T0 | - | - | - |  |
| `L0ShadowProjectBump` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowProjectBump` | 1 | pixel | T0 | - | yes | - |  |
| `L1ShadowProjectBumpFP` | 1 | pixel | T0 | - | yes | - |  |
| `L2ShadowProjectBump` | 2 | pixel | T0 | - | yes | - |  |
| `L0ShadowProjectBumpAmbient` | 0 | vertex | T0 | - | - | - |  |
| `L1ShadowProjectBumpAmbient` | 1 | pixel | T0 | - | yes | - |  |
| `L2ShadowProjectBumpAmbient` | 2 | pixel | T0 | - | yes | - |  |
| `L0ProjectStrip` | 0 | vertex | T0 | - | - | - |  |
| `L1ProjectStrip` | 1 | pixel | T0 | - | - | - |  |
| `L0ProjectBumpStrip` | 0 | vertex | T0 | - | - | - |  |
| `L1ProjectBumpStrip` | 1 | pixel | T0 | - | yes | - |  |
| `L0SpecularT0` | 0 | vertex | T0 | colour | - | - |  |
| `L1SpecularT0` | 1 | pixel | T0 | colour | - | - |  |
| `L2SpecularT0` | 2 | pixel | T0 | colour | - | - |  |
| `L0SpecularT0T1` | 0 | vertex | T0 + T1 | colour | - | - |  |
| `L1SpecularT0T1` | 1 | pixel | T0 + T1 | colour | - | - |  |
| `L2SpecularT0T1` | 2 | pixel | T0 + T1 | colour | - | - |  |
| `L0SpecularT0xT1` | 0 | vertex | T0 x T1 | colour | - | - |  |
| `L1SpecularT0xT1` | 1 | pixel | T0 x T1 | colour | - | - |  |
| `L2SpecularT0xT1` | 2 | pixel | T0 x T1 | colour | - | - |  |
| `L2SpecularT0T1T2` | 2 | pixel | T0 + T1 + T2 | colour | - | - |  |
| `L2SpecularT0xT1T2` | 2 | pixel | T0 x T1 + T2 | colour | - | - |  |
| `L2SpecularT0T1xT2` | 2 | pixel | T0 + T1 x T2 | colour | - | - |  |
| `L2SpecularT0xT1xT2` | 2 | pixel | T0 x T1 x T2 | colour | - | - |  |
| `L0SpecularMapT0` | 0 | vertex | T0 | S map | - | - |  |
| `L1SpecularMapT0` | 1 | pixel | T0 | S map | - | - |  |
| `L2SpecularMapT0` | 2 | pixel | T0 | S map | - | - |  |
| `L2SpecularMapT0T1` | 2 | pixel | T0 + T1 | S map | - | - |  |
| `L2SpecularMapT0xT1` | 2 | pixel | T0 x T1 | S map | - | - |  |
| `L2SpecularMapT0lerpT1VertexAlpha` | 2 | pixel | lerp(T1,T0,va) | S map | - | - |  |
| `L2SpecularMapT0T1T2` | 2 | pixel | T0 + T1 + T2 | S map | - | - |  |
| `L2SpecularMapT0xT1T2` | 2 | pixel | T0 x T1 + T2 | S map | - | - |  |
| `L2SpecularMapT0T1xT2` | 2 | pixel | T0 + T1 x T2 | S map | - | - |  |
| `L2SpecularMapT0xT1xT2` | 2 | pixel | T0 x T1 x T2 | S map | - | - |  |
| `L2SpecularMapT0xT1T2T3` | 2 | pixel | T0 x T1 + T2 + T3 | S map | - | - |  |

**4. The mods' HLSL shaders (`hlsl.c`).**
- **Common (the analysis, `hlsl_read`)**: the `.VSH` / `.PSH` files of the GFX block are read in `ShadersDir` as the game reads them; we note the constants that the game fills per register (the globals "type nom : register(cN)" of each stage: name, register, registers covered, components; the samplers "register(sN)"), the inputs of the vertex entry point and their semantics (POSITION, NORMAL, COLOR0, TEXCOORD0-3, TANGENT, BINORMAL → the port's arrays), the GFX's Defines and entry points. The values of the registers at each draw are common too (`hlsl_modelview`, `hlsl_material`: c0-c3 view × projection, c4-c7 world, c8 −eye (w −1), c9 fog, c11 zero, c12-c15 the material's colours, c16-c19 view; pixel c0 Camb, c1 Cdir, c2 sun, c3 Cspec and power, c4 percentage), passed through `gfx_prog_reg`. The analysers (`hlsl_global`, `hlsl_inputs`) serve both outputs.
- **Specific to CG (`gfx_vitagl_prog.c`, `gfx_prog_make_mod`)**: the rewriting for the console's compiler — Define as `#define`, entry point as `main`, globals with a register as `uniform`, semantics of the inputs removed (bound by their name), DEPTH outputs removed with their assignments (the SGX does not write the depth), FOG changed into TEXCOORD7; both forms of the HLSL's `mul(float4x4, float3)` are declared. Corrected on 22 November 2026: this said "with `~Mod Shader Mul` (port, 0 on the Vita)"; since 16 November 2026 the forms are always declared and a DEPTH output is dropped only when its value is the vertices' (`~Mod Depth Per Vertex`, else the shader is refused), see "Shaders of the mods: the game's registers, Direct3D's alpha test and fog, LightFlare glows". Then compilation (cache of the GXPs), binding, locations. Checked on the PC (the old adaptation and the new one compiled side by side): for the installed `.VSH` and `.PSH` files (RallyWorld, LightFlare), each function taken as an entry point (67 tests), the CG text is identical to the byte, with the same constants and the same inputs.
- **For the GLSL (step C)**: start from the analysis and rewrite the HLSL 2.0 body in GLSL (types float2..4 / float4x4 → vec / mat, `mul` according to the convention of the registers filled in rows (`hlsl_modelview`), `tex2D` → `texture`, `saturate`, `lerp` → `mix`, `frac`, `rsqrt` → `inversesqrt`…, semantics → named inputs and outputs, the HLSL's implicit conversions that CG refuses: `mul(float4x4, float3)` cuts the matrix to 3 × 3, a vec4 stored in a vec3 keeps its xyz); the depth written by a shader can be written (`gl_FragDepth`), Direct3D's fixed fog (FOG) is applied by the program. A shader in assembler (DX7, DX8) is not taken: the game's downgrade applies.

**5. The choices specific to the Vita** stay in the vitaGL implementation or in the `port.h` table; the interface imposes none of them:
- in `gfx_vitagl.c`: 960 × 544 without multisampling; the cube maps resampled into a longitude / latitude map; the RGBA stage maps recompressed into DXT by vitaGL (and DXT3 decoded); no anisotropy (`mip_mode` 3 to 6 read as 2); the DXT mip chains laid by the port; vitaGL's pools and heaps (parameter buffer of 32 MiB, ring of the uniforms, memory of the *shader patcher*, vertex pool, floor of 8 MiB); the black map of an all-zero DXT1; the check of the 2D targets; the single vertex stream for Vita3K (`gfx_vitagl_prog.c`);
- in the table (`port.h`): dials drawn by the processor (`~Cockpit Faces CPU`), limit of 3 maps (`~Program Max Maps`), reduced mirror (`~Rearview Target Limit`), cap and cache of the textures, GPU memory budget, and a new choice: **packed vertices** (`~Packed Vertices`, new: 1 on the Vita, 0 on the PC: the programs there read normals, tangents and binormals as floats, like the game; read once, at the first draw; the effects keep their packed vertex everywhere).

**6. Checks** (build 67c0aed against this work).
- **PC harness**, command unchanged: `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`; the 32 outputs of `refs.sh` identical to the byte to those of 67c0aed (`cmprefs.sh`).
- **Common code compiled for the PC**: the 50 files of `RFV_SOURCES_COMMON` compile for Windows x64 without a header of the Vita; no `gl*`, `vgl*`, `sceGxm*` call any more nor any reading of an internal detail of vitaGL outside `gfx_vitagl.c` (264 lines of calls) and `gfx_vitagl_prog.c` (81).
- **Mods' shaders**: the CG text of the 67 tests identical to the byte (§4).
- **Vita3K, Brianza_JR**, captures of the window brought to 960 × 544, the race frozen by `cmd=Pause` with `steps=1 nopad` (within one start, two captures of the same view are identical to the pixel); "px": pixels with a component differing by more than 8/255, the frames-per-second counter left aside:
  - **rain** (`weather=3 cmd=Pause@14 camdrive=7`, without smoke): 0 px in the three views after the pause (TV cockpit, outside, trackside), between 67c0aed and this work as between two starts of 67c0aed; the first capture, taken 3 s after the pause while the drops finish falling, already varies from one start of 67c0aed to another (189 px);
  - **everything on the base program and dials drawn by the GPU** (`nolight noshaders gpufaces` in `vita3k.txt`, the same rain; 992 draws per frame on the fixed pipeline, dials as targets): 0 px in the three views;
  - **effects** (`fxdrive occl=7 cmd=Pause@15 camdrive=7`: skid marks, smoke, backfires; outside, trackside, cockpit with its mirrors, TV cockpit views): the gaps are only in the smoke cloud (and its reflection in the mirrors), which is not the same from one start of 67c0aed to another (trackside 33,505 px between two starts of 67c0aed, 50,886 against this work; outside 100,417 and 203,424; cockpit 786 and 1,212; TV cockpit 203 and 1,199); car, track, skid marks, HUD: identical;
  - **menu**: the 2D pages identical; the showroom turns by an angle per frame and does not compare to the pixel (it takes the cars' path, checked above).
- **Simulation**: `sim` lines (`simlog`) identical to the byte between 67c0aed and this work, in `serial` (910 lines, up to step 4,200 of `fxdrive`) as in `parallel` (195 lines up to the pause); `serial` and `parallel` identical to each other.
- **Counters and cost**, frozen frame (grid, cockpit and mirror, `cmd=Pause@12`, 7 blocks of 5 s of the same frame): the lines `prof gpu:` (954 draws and 1,089,405 triangles in the view, 54 and 22,535 in the mirror, 8 2D draws, programs 328, textures 808, materials 832, model-views 449), `prof vgl:` (uniforms, vertex pool), `prof cull:` and `prof fx:` have the same text, times aside, in the 7 blocks. Time per frame (Vita3K):

  | | 67c0aed | interface | gap |
  |---|---|---|---|
  | `prof:` draw (of which cars) | 6.19 (4.75) ms | 5.33 (3.86) ms | −0.86 (−0.89) |
  | `prof gpu:` track | 1.07 ms | 1.10 ms | +0.03 |
  | `prof:` offscreen (cockpit, mirror) | 0.64 (0.15; 0.47) ms | 0.65 (0.15; 0.48) ms | +0.01 |
  | `prof gpu:` 2D, `prof fx:` drawing, HUD | 0.03; 0.037; 0.09 ms | 0.03; 0.039; 0.09 ms | 0 |
  | `prof cull:` tests (1 test out of 64 timed) | 0.96 ms | 1.14 ms | +0.18 (noise, see below) |

  In a race (`fxdrive`, `serial`, 60 s, 13 blocks): draw 2.39 → 2.07 ms (cars 1.56 → 1.24), track 0.54 → 0.55, culling 0.34 → 0.33, effects 0.031 → 0.031; the same numbers of draws, triangles, uniforms within the rounding of the blocks.

  **Why**: the cars gain ~0.9 ms because each part read vitaGL's model-view twice (`glGetFloatv`, a transposed copy) and now holds it as a value. Elsewhere the interface adds one function call per draw or per change of state (`gfx_draw_indexed`, `gfx_bind_*`, `gfx_prog_arrays`; the uniforms of a material in one single call, `gfx_prog_material`, the maps in one, `gfx_prog_maps`): a few cycles each, without a copy of state, invisible in `track` (+0.03 ms for ~370 batches). The culling did not change (same code, same inputs, same numbers of tests and rejections): its time is a sample (1 test out of 64, clock to the microsecond) that varies with the layout of the code in the emulator (in a race it goes down). On the console the same direction is to be expected: fewer calls to vitaGL in the cars' loop, the same work of the GPU (same draws, triangles, uniforms and states).
- **VPK** built (`platforms/vita/build_vpk.ps1`), without a new warning (only `-Wformat-truncation` ones, of the same kind as before).
- The tests took the lock `rfvita_test.lock`, read `log.txt` with sharing, then deleted `autotest.txt` and put `vita3k.txt` back to `nolight`. The copy of Vita3K installed this build at each test (the last one started is this work's).

**7. For step C (Vulkan)**
- Implement all of `gfx.h` (the two vitaGL files give a complete example of it, function by function). The `glview_*` names of `glview.h` are common: do not rewrite them.
- Base program: one more program (map × colour, per-vertex light of the sun on the normal, per-vertex fog, alpha test), with its vertex arrays (position 2 or 3 floats, normal, uv, colour); the 2D (`gfx_draw_2d`) takes it without light, with the projection of `gfx_view_2d`.
- Programs: write the GLSL of each description from §3 (a function that writes the GLSL text of a `GfxProgDesc`, as `vertex_source` / `fragment_source` write the CG), compile into SPIR-V at load (shaderc) and keep a cache; the units follow `shader_prog_units`. The mods' shaders: write the GLSL output from §4.
- Textures: keep the file's formats (BC1/BC2/BC3 as they are, stored mips, real cube maps: the reflection then reads `texture(samplerCube, Rw)`), anisotropy of `mip_mode`, no recompression. `gfx_tex_face` / `gfx_tex_write_rect` only serve the dials composed by the processor (on the PC `~Cockpit Faces CPU` = 0: the dials are GPU targets, `gfx_target_begin2d`).
- Buffers: `gfx_buf_block` binds a block that the processor writes at each frame (the effects, the track's index lists): memory visible to the processor, one per frame in flight.
- Memory: `gfx_mem_room` / `gfx_mem_free` can answer "always" (the budget is off on the PC, `~GPU Memory Budget` = 0), `gfx_mem_*` give the pieces of the "mem" lines.
- Nothing that `gfx_tex_data`, `gfx_buf_storage`, `gfx_tex_texel`, `gfx_read_pixels` give is necessary to the game: 0 is an allowed answer (tests and counts only).
- `gfx_basic_lit`: what the last call of `gfx_basic_lighting` (or of the views) left.

**8. What remains**
- **The console**: nothing was started on the real Vita (forbidden to this agent). The first start recompiles the shaders (the port's identity changes at each build); to check: pictures, `prof` and `perf:` lines and memory against a race with the build before.
- **The paths rarely taken** were only seen in Vita3K with the test words: the fixed pipeline for all the materials (`noshaders`), the dials drawn by the GPU (`gpufaces`). The check of the 2D targets (`fbotest`) and the mods' shaders that compile (then behind `~Mod Shader Mul` = 1, an option that no longer exists since 16 November 2026: they compile by default, "Shaders of the mods: the game's registers…") were not run again; their code moved as it was into `gfx_vitagl*.c`.
- **Sending the textures by levels** is hidden in `gfx_tex_file` / `gfx_tex_stage`: the common code gives the game's file, its levels and the skip; each implementation sends the levels as its machine wants (the Vita: one block with the swizzled chain; Vulkan: one copy region per level). A separate level-by-level send function (`gfx_tex_new` / `gfx_tex_level`) has no caller today and is not written.
- **`gfx_basic_lit`** reads vitaGL's state (`glIsEnabled`) in the Vita's implementation (the common code no longer reads anything back); Vulkan will hold it itself.
- **The 2D** is laid on the size of `gfx_screen_size` (960 × 544 on the Vita); the PC will have to choose its resolution and the scale of the interface (step D). **Done** at step D2 ("Display and 2D interface (step D2), common part"): the game's area on the real size of the surface.
- **The GLSL output** of the programs and of the mods' shaders (step C), from §3 and §4.

### Mathematical functions of the simulation (14 November 2026)

**Why.** Step B of the PC version (`rfpc`, `docs/PORTING_PC.md` §10.3) found the first gap between the PC and the Vita: `sinf(0x3ac00001)` (in `rot_vector`, `physics.c`) returns 0x3abffffc on the PC and 0x3abffffd on the Vita, then `sinf(-41.32)` in `terrain_offset`. These are two libraries: newlib 4.1.0 on the Vita, the UCRT and zig's compiler-rt on the PC. Before this call, everything was identical to the bit; after it, the simulation, chaotic, amplified the gap (step 720: the player's position, then the AI).

**What is done** (`simmath.h`, `simmath.c`, `simmath_trig.c`): the simulation has its own functions, compiled from the same C source on both machines.
- `sim_sinf`, `sim_cosf`, `sim_tanf`, `sim_asinf`, `sim_acosf`, `sim_atanf`, `sim_atan2f`, `sim_expf`, `sim_exp2f`, `sim_logf`, `sim_log10f`, `sim_powf` and their double versions (`sim_sin` … `sim_pow`).
- `sim_fminf`, `sim_fmaxf`, `sim_fmin`, `sim_fmax` (inline): with two zeros of opposite signs, newlib returns the second (`x < y ? x : y`), the PC's compiler the first (checked: `fminf(-0, +0)` is +0 on the Vita, −0 on the PC). newlib's rule is kept: the Vita's values do not change, and the newlib call (which classifies its two arguments before comparing) disappears.
- **Source**: the code of musl 1.2, the copy shipped with zig 0.16 (Python package `ziglang` 0.16.0, MIT licence, notices kept at the head of the file): FreeBSD for the trigonometry, its argument reduction (Payne-Hanek for the large arguments), the inverse functions, `logf`, `log10f`, `log`, `log10`; Arm for `expf`, `exp2f`, `powf`, `exp`, `exp2`, `pow` and their tables. The files missing from this copy (`sinf.c`, `cosf.c`, `tanf.c`, `sin.c`, `cos.c`, `tan.c`, `acosf.c`, `atanf.c`, `asin.c`, `acos.c`, `atan.c`, `logf.c`, `log10f.c`, `log.c`, `log10.c`, `expf.c`, `exp2f.c`, `exp.c`, `exp2.c`) are rewritten in C from zig's port (`lib/compiler_rt`, `lib/std/math`) and, for Arm's, from the same inline evaluation in musl's `powf.c` and `pow.c`. Nothing is downloaded.
- **Two corrections of musl** to hold 1 ulp: `atan2` takes the atan of the rounded quotient (up to 1.41 ulp); the rounding error of the quotient is taken back (Dekker's exact product, without FMA) and added into the small part of the atan, and for x < 0 with |y| > |x| the result is taken as π/2 + atan(|x/y|). musl's `atan2f` (up to 1.5 ulp) is replaced by the double function rounded once.
- **What prevents the compilers from replacing them**: they are other names (no computation at compile time with the compiler's library, no `sincosf`, no `pow (x, 2)` changed into a product); `simmath.h`, included last, poisons (`#pragma GCC poison`, GCC and clang) the C library's names in the simulation's files: a system `sinf` no longer compiles there. `fmin` and `fmax` (double) are not poisoned: they are also names of fields and variables of `physics.c`, `race.c` and `objects.c`. `simmath.c` turns off the contraction into FMA (`#pragma STDC FP_CONTRACT OFF` for clang; the VFPv3 has none, and the PC compiles the common code with `-ffp-contract=off`).
- **The only `pow` of the simulation** (`physics.c`, roll stiffness of the harness's information report) was `pow (x, 2)`, which both compilers changed into a product: it is written as a product.

**The border**: the simulation's files are `physics*.c`, `mbody.c` (with `mbody_unrolled.c` and `mbody_vector.c`), `ai.c`, `race.c`, `weather.c`, `objects.c` (everything the steps compute and read back; the cameras of `race.c` too, the file is taken whole). `vfx.c` calls none of these functions; `track.c` only for the drawing (cone of the view, time of day, sun, `ROTATE` objects), not in the collision. The rendering (`glview.c`, `spin.c`, `track.c`, `cockpit.c`, `hud.c`, `particles.c`), the sound (`sound.c`, `audio.c`), `weather_fx.c` and the replay's interpolation (`replay.c`) keep the system's library: nothing they compute comes back into the simulation. The functions exact in IEEE stay the system's: `sqrtf` (an instruction of both machines), `fabsf`, `floorf`, `ceilf`, `truncf`, `roundf`, `rintf`, `lrintf` (round to nearest on both), `fmodf` (exact result, sign of x), `copysignf` and their double versions.

**Accuracy** (measured on the PC, `simmath.c` compiled like the common code):
- float functions, **each of the 2³² floats** against the double function (reference to within 2⁻⁵²): `sinf`, `cosf` 0.5009 ulp; `tanf` 0.80; `asinf` 0.74; `acosf` 0.92; `atanf` 0.85; `expf`, `exp2f` 0.5016; `logf` 0.83; `log10f` 0.83; `atan2f` 0.5000 and `powf` 0.72 over 8·10⁸ pairs;
- double functions, against a decimal reference with 80 digits (Python's `decimal`, 60,000 draws per function): `sin` 0.76; `cos` 0.75; `tan` 0.74; `asin` 0.83; `acos` 0.86; `atan` 0.73; `atan2` 0.73 (0.93 over 3·10⁸ pairs against `atan2l`); `exp` 0.504; `exp2` 0.505; `log` 0.63; `log10` 0.56; `pow` 0.506;
- NaN, infinities, signed zeros, subnormals: no gap of class with the PC's library over all the tests;
- check of the rewriting: `sim_sinf`, `sim_cosf`, `sim_tanf`, `sim_logf`, `sim_log10f` give the same bits as zig's compiler-rt (the same musl) over **the 2³² floats**.

**Cost.** Calls per step of 1/60 s (PC version, counters added outside the repository; Brianza_JR, RallyWorld, 12 AI and the multibody player, 39,960 race steps, with the game's random generator): `sinf` 1,160, `cosf` 1,103, `asinf` 226, `atan2f` 37, `exp2f` 12, `acosf` 3.2, `powf` 2.1, `logf` and the double functions almost never (loading): **about 2,540 calls per step**; and `fminf` 1,372, `fmaxf` 1,304, `fmin` and `fmax` 72 each: **about 2,820**. Estimate on the Cortex-A9 at 444 MHz (VFPv3, latency chains): `sinf` / `cosf` 45 to 80 cycles depending on the argument, `asinf` 40 to 60, `atan2f` 150 to 200 (two double divisions), `exp2f` 35, `powf` 70: about 140,000 cycles, **0.3 ms per step on core 1**, the same order as the newlib code they replace (newlib's `sinf` / `cosf` are Arm's, with the same double polynomial; its `asinf`, `acosf`, `atan2f` also go through the errno wrappers; `atan2f` costs here on the order of 100 cycles more, 6 µs per frame). newlib's `fminf` / `fmaxf` were calls that classify the two arguments (`__fpclassifyf` twice, some thirty cycles): inline, one comparison, that is on the order of 0.15 ms per step given back. In total, no slowdown expected; on the console, the `prof thr:` line (time of the steps on core 1) will confirm it.

**Harness**: `simmath.c` enters the command. The reference line does not change (`highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`): on the PC, the harness already took `sinf`, `cosf` from zig's compiler-rt (the same musl). Only `asinf`, `acosf`, `atan2f`, `powf`, `exp2f` (from the UCRT or from FreeBSD's old `expf`) and the rule of the zeros of `fminf` / `fmaxf` change: 25 of the 32 outputs of `refs.sh` stay identical to the byte; 7 move within rounding noise (`aids_ham`: stop at 72.1 instead of 72.2 m; `mbrest_ae`, `mbrest_nsc`: error of the joints 1.2 to 1.5·10⁻⁷ m; `mbtime_ham`, `mbtime_nsc`: 8,260 attempts instead of 8,262; `burst_ham`, `tdrive_ham`: starts with wheelspin, chaotic, which diverge at the second digit).

**Checked in Vita3K against the PC** (words of step B, `race drive log track=Brianza_JR walldrive simlog steps=1 nopad`, profile `xfg`, RallyWorld 4.0, 12 AI; the PC of `rfpc` built against this repository in a copy outside the repository, `--Headless`, `--root` on the Vita3K data and a `UserData` copied just before each test; `tools/simlog_diff.py`):
- before: first gap at step 720 (step B);
- `sim_*` functions alone (newlib's generator on both sides): **8,658 `sim` lines identical to the byte up to step 39,960** (11 min of race, the wall of `walldrive`, the 12 AI);
- with the game's random generator: Vita3K in parallel (steps on core 1) against the PC in serial and in parallel: 7,293 identical lines up to step 33,660; Vita3K in serial: 4,147 lines up to step 19,140; the PC in serial and in parallel identical over 8,658 lines;
- after the merge of the rendering interface (`7cbb2a8`, rebased): Vita3K in parallel, 8,073 lines up to step 37,260, identical to the PC;
- **the whole race** (same data, `steps=8` on both machines to go far in half an hour; build rebased with the path buffers): **87,334 lines identical to the byte up to step 403,080** (Vita3K in parallel). The race itself ends at step 16,800 (the last car still in the race: finish or retirement; RallyWorld 4.0, 5 laps) and all the AI are stopped at step 20,640; the session then goes on (weather, clock, state of the cars) until the end of the test. Final build (VPK of `79776ad`) in serial (`serial`, steps on core 0), words of step B: 3,874 identical lines up to step 17,880, beyond the end of the race.
- harness: `wall` and the 32 outputs of `refs.sh` identical before and after the generator, before and after the merge.

### The game's random generator (14 November 2026)

**What the game does** (exe, working copy `p1_trans`, behaviour only):
- `rand` (`0x63FDBE` as a landmark) and `srand` (`0x63FDB1`) are those of MSVC 2005's C library in its multithreaded version: one word per thread (in the library's per-thread data); a draw makes the word w × 214,013 + 2,531,011 and returns its bits 16 to 30, from 0 to 32,767 (`RAND_MAX`); `srand` sets the thread's word; a new thread starts from 1. 78 calls of `rand` in the exe.
- **`srand` is called in only two places**:
  1. **when a mod loads** (`sub_4636A0`, which then loads the talents `*.rcd`, the scenes and the cars; at start-up and at each change of rFm): the game's shared random table (`sub_5BD200`) does `srand(GetTickCount())` (milliseconds since Windows started), then draws its 256 values u = rand × (1/32,767) and its 256 values ν = rand × (2/32,767) − 1, its byte counter at 0; just after, a call of `sub_5BD2A0` (a 32-bit integer mixed from clocks, the table and a draw) consumes one more draw and one step of the counter. The game's sequence is therefore different at each start;
  2. in a network message (multiplayer): `srand(n mod 42 330)` then a draw, for a code of 4 characters. Not applicable to the port (no multiplayer).
- The rest of the game draws from this single sequence, on the main thread (the game runs on one core only): AI, session, results, effects…

**What the port does** (`gamerand.h`): `game_rand`, `game_srand`, `GAME_RAND_MAX` (32,767), with the same formula. Each thread's word is given by the platform layer (`thread_rand_state`, `plat.h`; on the Vita, the word of `rand()` of newlib's reentrancy block, specific to each thread and at 1 in a new thread: the port never calls newlib's `rand()` any more) and goes from the main thread to the simulation thread and back with `ThreadState`, as before: serial and parallel draw the same numbers. `game_rand_u` gives a u like the values of the game's table (rand × 1/32,767 as a float).
- **Seed**: when a mod loads (`apps.c` `open_mod`), like the game: `game_srand` of the clock in milliseconds, the two tables drawn (`particles_random_tables`: 256 u then 256 ν, each value rounded once to a float like the game's x87, counter at 0), then one draw and one step of the counter. Before, newlib's sequence started from 1 and was never reseeded (except `career.c`, with the clock, at the draw of a career's starting cars: this `srand` is not in the game, it is removed); the effects' tables had their own generator.
- **Tests**: with `autotest.txt`, the seed is fixed so that two tests draw alike (Vita3K, PC, serial and parallel): 1, or the word `seed=N`. Read before the menus load the profile's mod (`main_autotest_read.c` `autotest_seed`, `apps_test_seed`).
- **What goes through it** (the draws that imitate a `rand()` of the game): `ai_pits.c` (22 calls and `unit_rand`), `race_start.c` (camera shake, number of laps under yellow, `frand`, `sim_rand`, cause of the simulated retirements), `career.c` (starting cars), `results.c` (`NN` of the results' name), `credits.c` ("<your name here>"), `main.c` (random `Starting Pos`), `vfx.c` (sound of the backfire: rand < 10,922, < 21,844, otherwise, `spec_effets` §7.2; before, a u of the table), `particles.c` (the two tables).
- **Scalings checked with `RAND_MAX` = 32,767**: the AI's `rand() % n` (n ≤ 1,000: the specs' formulas, `U{a..b}`, `rand() % (N + 1)`, {−1, 0, +1}) and the session's keep their formula. Two of the port's u assumed newlib's 31 bits: the AI's `unit_rand`, (rand % 10,000)/10,000 (in 15 bits, u < 0.2768 drawn once in three too often), and `sim_rand` of the simulated results, (rand % 100,000)/100,000 (in 15 bits, it would not have gone beyond 0.32767): both become rand / 32,767, the form of the values of the game's table (the game reads its table for these u; the table's order cannot be kept in the simulation: the game's effects read it at each frame). `frand` of `race.c` (rand / `RAND_MAX`) becomes rand / 32,767, the same formula.
- **The port's own draws**, separate and named (they stand in for readings of the game's table, `spec_annexes_physique` §1: "only the laws count"): `physics.c` `rnd01` (damage: tearing off, puncture, buckle) and `g_mech_seed` (starter delay, break thickness of the discs, misfires); `weather.c` `g_rng` (the session's weather, storms) and the seed of `weather_random_text` (mode 4); `weather_fx.c` `g_rs` (rain lights). The draws of the launch of a torn-off part (the game's nine ν of [−1; 1]) are taken from `rnd01`, like those of the damage (`2 u − 1`); `spin.c` no longer has a draw (its debris became free objects: "Detached parts and objects (the game's rule)").

**Checked**: harness unchanged (the physics does not draw from `game_rand`): `wall` and the 32 outputs of `refs.sh` identical to the byte to the previous commit. Vita3K against the PC, the same words as step B: see "Mathematical functions of the simulation" for the complete proof (serial, parallel, PC).

### Garage, replays and the catalogue's key on the platform layer (14 November 2026)

Three workarounds of step B of the PC version (`docs/PORTING_PC.md` §10.4, points 3, 4 and 7) fixed in the common code, and the results folder (`results.c`, `LogDir`, which also wrote under the game's root). **Nothing changes on the Vita**: `plat_own_root` returns the game's root itself there.
- **`garage_monitor.c`**: the player's folder (`garage_set_player`: `Settings`, `tempGarage.svm`, `FavoriteAndFixedSetups.gal`; `rfvita_garage.ini` until 16 November 2026) and the `UserData` of the `SettingsCopy` files are taken under `plat_own_root(root)` (`user_root`, the game's root in the harness, which has no platform layer). The existence test goes through `plat_stat` and the creation of a folder through `plat_mkdir` (the harness keeps `fopen` and `mkdir`). The VEH's path written in the header of a `.svm` stays relative to the game's root.
- **`replay.c`**: `ReplayDir` (`REPLAYFRIDGE\REPLAYS\` by default) is looked for and created under `plat_own_root(root)`: the working stream `_vcr<n>.tmp` and the `.Vcr` files are written there, the list of the replays comes from there. The `stat()` calls (age of the `.tmp` files older than two days, sizes of a file's journal and information) go through `plat_stat`; the age is counted in seconds since 1970 (the file's civil date, `plat_unix_time`). `fopen` and `gzopen` stay the C library's (zlib), on this path written by the user; no new function in `plat.h`.
- **`results.c`**: `LogDir` (`UserData\Log\` by default) is looked for and created under `plat_own_root(root)`, like the other paths of `UserData`.
- **`build_id.cmake`**: the catalogue's key takes its files from `sources.cmake` (`RFV_CATALOG_COMMON`: `content`, `vehrefs`, `fsutil`) and the platform's file layer as a parameter (`-DCATALOG_PLATFORM=file|file…`; on the Vita `RFV_CATALOG_VITA`, `plat_vita_fs.c`, given by `CMakeLists.txt` and taken by default). The same hashed text as before: the Vita's key does not change (`96732684fc6415b1`), the catalogue's cache stays good.
- **Checked**: VPK built; PC control version (a copy of `rfpc` outside the repository without the installation's map for `fopen` / `gzopen`, catalogue key on `plat_pc_fs.c`): `gartest` writes, overwrites and deletes `Setup1` in `run/UserData/xfg/Settings/…`; a race with `Record Replays` writes `run/REPLAYFRIDGE/REPLAYS/_vcr3.tmp`; nothing written in the Vita3K data taken as the installation.

### Path buffers: `PATH_CAP` (14 November 2026)

The path buffers were sized for `ux0:data/rfvita`: `char root[64]` for the game's root (`main.c`, `sound.c`), 96 or 128 for the files of the port's folder (`log.txt`, `shaders.txt`, test pictures, `weather/`), 192 to 480 for the absolute paths. A deep PC installation went over without a message (`docs/PORTING_PC.md` §10.4, point 8): seen with the PC control version started with an own folder of 125 characters, its journal was called `log.t` and `shaders.txt` `shade`.
- **`PATH_CAP`** (`common.h`): 512 bytes, the final 0 included. All the variables that keep a folder (the game's root, the own folder, the port's, the caches, the folders of a car, of a track, of the sounds, of the profiles, of the replays) and all the buffers of an absolute path built from one of them (`snprintf` "%s/…", outputs of `find_ci`, `resolve_from`, `walk_find`, `veh_ref_find`, `replay_dir`, `str_copy` of a root) go to `PATH_CAP`: 32 common files, about 270 declarations; `ai.h` (`veh_file` of an AI car), `career.h` (`path`, `game_root`) and `mas.h` (paths of the archives) too. The names and the relative paths (`vehicles_dir` of an rFm, `<VEHDIR>` / `<TEAMDIR>` folders of a GEN, file names) keep their sizes. `snprintf` always cuts at the buffer: nothing overflows, a path too long fails at opening as before.
- **Stacks**: the enlarged buffers are local variables of a few functions (+192 bytes per buffer in general) or static tables. The Vita's threads that go through them: the main thread (the system's default stack, the port sets none) and the simulation's (1 MiB), the three texture converters (256 KiB), the sound streams' thread (128 KiB: only the path asked for a stream, 512 bytes); the mixer (32 KiB) opens no file. The recursive functions of the listings (`vehrefs.c` `walk_dir`, `fsutil.c`) take on the order of 1.5 KiB per folder level.
- Unchanged: `gfx_vitagl_prog.c` (the Vita's `cache/shaders`, a short fixed path); the formats written on the card (catalogue, index of the texture cache) have no fixed-size path field touched.
- **Warnings**: with `PATH_CAP` everywhere, GCC guessed more possible truncations ("a folder of 511 bytes plus a name"), 151 instead of 97, all of the `-Wformat-truncation` family; `snprintf` cuts by construction, as intended: the Vita now compiles with `-Wno-format-truncation`, like the PC (`rfpc`). No warning left in the VPK.
- **Checked**: VPK built; harness identical (`wall` and 32/32); the 54 common files compile for Windows x64 with zig, without a warning.

---

## 10. Formats (what our code reads)

### MAS 2.00

- 16 bytes of encoded signature, then 3 words; offset 20: `uint32` number of entries
- Directory: `0x1C`, records of `0x100` bytes (`sub_5CFB00`, `sub_5CFDF0`): `+0` flags, `+4` the name, its bytes up to the first NUL (a byte above 126 too: "Names with a byte above 126: a stage's texture, a MAS member, a loose file (the game's rule)"), `+0xF0` position of the member counted from the end of the directory (`0x1C + count*0x100`), `+0xF4` uncompressed size, `+0xF8` stored size
- Flag `0x10`: zlib member; without it, the member is stored as it is (uncompressed size). Only `CommentaryEnglish-USA.MAS` has some among the installed files.
- Entry flag `0x8000`: encrypted GMT (the decryption is in `gmt.c`, not in `mas.c`)

Search in a MAS: **base name** (after the last `\`), the ASCII letters without case and every other byte as it is, like the game (`sub_5CF9B0`, `_stricmp` in the C locale). The order of the MAS files and the folders is in §8.

### GMT

Reference comment in `gmt.c` (read it before touching).

- Offsets stored relative to `file+4`
- `+0x0F8`: 4×4 matrix, row vectors, translation in the last row (all zero = identity)
- `+0x174` / `+0x178`: number of prims / table; record `0x84`
- Tag `0x20000000`: indexed triangle list, otherwise strip (converted into a list at import)
- Positions 32 bytes: xyz, normal, diffuse, specular
- UV: 4 pairs; we take the set the material indicates. **Do not flip V**: the game uses them as they are (including outside 0–1)
- Obfuscated version at `+0x1D4`: `"GMOTOR_GMT_2."` with a bias per byte
- Prim identifiers seen: `0x20004011`, `0x00004011` (both are valid)

**Encrypted GMTs** (ISI, Panoz, rF3, BMW Sauber, some pit objects): 16 bytes of prefix, 2 64-bit words, the second seeds the key. Stream XOR, remix of the key every 64 bytes. Without the prefix, the decrypted file is a normal GMT. If the two words do not match a key registered by the game, the game refuses the mesh; with us the version check fails after decrypting. See `crypt_key` / `crypt_apply` in `gmt.c`.

Materials: name, DX7/8/9 shaders, stages `0xAC`, D3D blend, UV set, animations `<base>NN<ext>`.

### Placement of the car meshes

The GMT matrix places the mesh in model space. The `.pm` is the suspension / physics geometry, **not** the showroom placement.

- Wheel already far from the origin (AE86): do not translate again
- Wheel at the origin (ZR, Howston): translate towards the graphical hub
- Showroom = the VEH's `Spinner=`: only the spinner's `MeshFile` entries; the `BACKFIRE` instance is drawn at its picture 0 (see "Special effects")
- Race = driving GEN (LOW/MED/HIGH) + upgrade tokens

### Images

BMP 24/32, TGA, DDS (DXT1 to DXT5; uncompressed: RGB, RGBA, luminance or alpha masks of 8 to 32 bits). Magenta → alpha 0 for the UI, the HUD, the track and the dials; the stage's key for the car models. A DXT3 (or DXT2) DDS and an uncompressed DDS are sent as RGBA with their mips (`upload_dds`, `glview.c`), for all the game's textures.

### Cockpit fonts (ISI bitmap)

Checked on `FONTLCD.BMP` (201×507, cells 20×23):

- Name without extension → `.BMP`
- Key colours, row `h-2`: pixel `(w-1)` grid, `(w-2)` background, `(w-3)` end-of-glyph marker
- `cellW`: scan row 1 from x=1 up to the grid colour
- `cellH`: likewise column 1
- Glyphs from character 32, row-major, origin `(col*cellW+1, row*cellH+1)`
- Width = x of the first marker pixel on the glyph's top row, otherwise `cellW-1`
- The 3 key colours → transparent
- Drawing: position `(pen+0.5)*Scale`, quad `cellW*Sx` × `cellH*Sy`, UV over `(cellW-1)×(cellH-1)` texels, advance = width
- `AlphaColor` packed ARGB (first component << 24)

Implemented in `cockpit.c` (`load_font`, `draw_text`). Check script: `build/peek/fontpeek.py`.

---

<!-- manual-parts: begin -->
**Chapter 11**, the rFactor behaviours already checked and implemented, is in three files: [`docs/porting/11-1_cars_tracks_controls.md`](porting/11-1_cars_tracks_controls.md), [`docs/porting/11-2_race_ai_damage.md`](porting/11-2_race_ai_damage.md) and [`docs/porting/11-3_picture_sound_rules.md`](porting/11-3_picture_sound_rules.md); after chapter 17, the port's own functions are in [`docs/porting/port-1_crew_sky_rain_lights.md`](porting/port-1_crew_sky_rain_lights.md) and [`docs/porting/port-2_mods_online_scenes.md`](porting/port-2_mods_online_scenes.md).
<!-- manual-parts: end -->

## 12. Cameras and sessions

### Cameras (November 2026, `spec_cameras.md`)

Behaviour note: `docs/specs/spec_cameras.md` (sections 1 to 4 for the cameras, 5 for the watched car). Code: `race.c`, blocks "track cameras", "vehicle cameras" and "the five camera commands".

**Files read.** The VEH's `.cam` (`Cameras=`, else `default.cam`) and the cockpit info (`Eyepoint`, `CameraTarget`, which is `Eyepoint` when missing, `TVOffset`) **of the watched car**: at the monitor, an AI of another vehicle has its own cameras (read again when the car changes, as the game reloads the onboard list). COCKPIT, TVCOCKPIT, NOSECAM, SWINGMAN are the four fixed names (the last block of a name wins; absent: the game's default camera, OrientationRate 360, Fov (60, 45), ClipPlanes (0.5, 500)); **every other `LocalCam` is an onboard**, in the file's order, 32 at most. The track's `.cam` (`<track>.cam` next to the GDB): `TrackingCam` then `StaticCam`, each in the file's order, 128 at most. **`Position`, `ActivationLocation` and `ControlPoint` are stored negated** (the world is −value); checked on the AIW: negated, the cameras of Barcelona and Brianza are 2 to 4 m above the track and their `Orientation` (pitch = asin d_y, heading = π − atan2(−d_x, −d_z)) looks at the waypoints. The NUL bytes of the header of `Barcelona_GP.cam` are read as blanks (before, the file stopped at the first NUL: no track camera at Barcelona).

**The five commands** (controller file; at the monitor, the buttons below):
- **Driving Cameras**: cockpit → TV cockpit → nosecam → cockpit. From the swingman or an onboard, back to the last driving camera; from the track cameras, the rule applies to the vehicle camera kept (it moves on one notch if it was a driving camera). No effect while looking back.
- **Onboard Cameras**: on an onboard, the next one (back to the first); otherwise the last one used. Nothing if the car has none.
- **Swingman Camera**: a single camera, a new press does nothing. "Allow Swingman in Pitlane" = 0: our car in the lane shows the TV cockpit until the exit; on an AI watched in the lane, the press is refused.
- **Spectator Cameras**: spectator mode on the TrackingCams. First press: automatic choice (below) once; next presses: the next TrackingCam in the file's order (from a StaticCam, its rank serves as the rank, bounded). The camera **no longer aims at the car and no longer moves**: it keeps the file's `Orientation`. No free view (mouse and Cam commands of the PC). With the port choice `~Drone Camera` (off by default) the command opens the port's drone camera instead, flown with the keyboard and the mouse or an XInput pad (`docs/PORTING_PC.md`, "The drone camera (the port's own)").
- **Tracking Cameras**: all the TrackingCams and StaticCams of the group (`Groups`, 1 without the key, no installed track uses it), chosen at every frame. From another view: group 1 if `Trackside1First` (DefaultScoring), otherwise CYCLE (the group moves on at every line of the watched car). A new press does nothing, unless the file has groups 2 to 4 (message "Trackside Camera Group n / CYCLE"; since 27 November 2026 "Trackside Camera Group" and "CYCLE" go through the dictionary and the group's older message is taken out, as in `sub_43B8E0`: "Language of the game (the game's rule)").
- `Starting View` (0 TV cockpit, 1 cockpit, 2 nosecam, 3 swingman, 4 track cameras) at the loading of the session and at every getting into the car. Command "Spectator Cameras" added to the list of the controls (not bound by default).

**Track camera.** Choice: the smallest value |p − A|² − R² (p the watched car, A `ActivationLocation`, R `ActivationRadius`, default 100 m TrackingCam, 25 m StaticCam), TrackingCam first, the first one on a tie; no "inside the radius" test, no hysteresis. Aimed point: the car's position (not `CameraTarget`) passed through a critical spring (√10 rad/s, dead zone 0.8 m, reset beyond 25 m, lateral anticipation 1.1 × lateral acceleration bounded to 60, radial gap at the camera's foot), plus `PositionOffset`. `TrackingRate` 0: immediate aim, otherwise spherical interpolation 1 − (1 − k)ⁿ. `MovementPath` path (≥ 4 points, 20 at most): Catmull-Rom from P₁ to P_{n−2} parametrised by the chords from P₀, moved on by `MovementRate` m/s from P₁ at every activation then stopped at the end; with `Flags1` & 2, start from the nearest end and speed × |V| of the car. `Flags1` & 1: zoom clamp(35/d, 0.1, 1) on the vertical field. StaticCam: fixed `Position` and `Orientation`; `Flags1` & 4: shaking when a car passes less than 15.8 m away above 35 m/s (amplitude min(0.5, 0.5·κ·dt)·dt, invisible at 60 frames/s, as in the game). `Fov=(a, b)`: only b (vertical) is used. `ClipPlanes` (near and far) and `LODMultiplier` (the LOD distances of the track and of the cars × m) are applied to the view; `Size`, `Center`, `Clear`, `Color`, `MipmapLODBias`, `Flags2` have no effect in the game.

**Onboard cameras.** Base point: `Eyepoint` (cockpit), `CameraTarget + TVOffset` (TV cockpit), `CameraTarget` (nosecam, onboard, swingman), then `PositionOffset` in the car's frame and `Radius` behind the aim. `OrientationOffset` (pitch, heading, roll) is a **full rotation** in the car's frame (ONBOARD004, heading 3.14, looks backwards; before, only the pitch was read), heading positive towards the car's left (+x). The swingman adds its angles to those of the car (unchanged). `OrientationRate` per axis: exponential approach (step of 1/512 s), reset at every change of camera or car; rate 0 in pitch or heading: frozen angle; roll 0: flat horizon. `Vertical FOV Angle` ≠ 34 replaces the vertical field of all the vehicle's cameras. The `.cam`'s near plane; the far plane is the SCN's `View=mainview` one, which the game copies into every vehicle camera (see "The view distance of the track's SCN"); `LODMultiplier` applied as on the track; both times the game's global factor (`flt_9D5C34`, that of `Auto Detail Framerate`: 1 when the key is 0, spec_reglages C.4). Looks, lookahead, exaggeration of the yaw and head: see §11 "Menu settings".

"Allow Swingman in Pitlane" off → TV Cockpit in the lane (our car).

Sessions: Test, P1–P4, Qualify, Warmup, Race. Durations RFM / GDB / weekend. SCN triggers `xfinish`, `xsector1`, `xsector2`, `xpitin`, `xpitout`.

Menu modes (numbers of the exe, see "Menus: navigation"): 1 Practice, 2 Quick Race, 3 Race Weekend (Grand Prix), 4 Championship (seasons / career connected), 6 Replay. The OPPONENT INFORMATION page filters the classes and lists the cars kept, `AI_ONLY` included. Select All / Select None / Invert are the codes `Multi Filter add all`, `remove all`, `invert all`. The number is the Opponents spinner, or Championship Opponents in a championship, capped by the rFm's `Max Opponents`.

The monitor (`APP_UNIQUE_SELBOX_RACEGRID`, Caption2 with eight columns) lists the player and the AIs: place, name, team, class, laps, best lap, gap to the one ahead. The lap is the same finish trigger as the player's, counted only if it exceeds 5 s. The picture (`APP_PICTURE_REPLAYDISPLAY`, pages MONITORPAGE, CHAT_EXPANDED, MONITOR MAXIMIZED, POST RACE MONITOR) shows the car clicked in this list (ours otherwise) through the current camera, at the start that of `Starting View`.

**Camera buttons of the monitor** (the port's only addition to the page; `UI.OSC` has none): DRIVING, ONBOARD, SWINGMAN, SPECTATOR, TRACKING, in a row at the top of the picture, under its video bar (21 px), spread over the picture's width, drawn over the page with the `AttributeSet` "Buttons_Side" (frames `b_side_buttons`, font `12font_test_black`, sounds `slide3.wav` / `sci-fi_4.wav`), that of the picture's "Viewing:" button. Each button is the command of the same name of the controller file ("Cameras" above): pressing again moves to the group's next camera when the game does (Driving, Onboard, Spectator; Swingman and Tracking do not move, as in the game). The current group takes frame 2, the hover frame 1; a group without a camera (no onboard, track without a `.cam`) is greyed and does not answer. Touch and cursor, tooltip "Driving Cameras"… in the bottom bar. Triangle presses the next group's button. Code: `main.c` (`cam_buttons_place`, `draw_cam_buttons`, `cam_button_at`), `race_camera_press`. **Not over the full screen** (30 November 2026, the user's request: the game has no such buttons, its full screen shows the picture alone): Enter on the monitor's picture opens `REPLAY_FULLSCREEN`, whose picture (caption "MAX") places no camera button (`main_draw.c` `draw_gizmo`); Enter again, back on the monitor's window, shows them again.

The opponents' page lists only the classes written in the `Vehicle Filter` of the current rFm (in a championship, the season's if the rFm gives one). A car of another series does not get in. `NO_AI` and `PACECAR` are excluded. `AI_ONLY` stays selectable.

Multiplayer: message "not available on PS Vita". Replay: see below.

### The view distance of the track's SCN (the game's rule) (28 November 2026, `spec_reglages` §4)

**What the player reported** (27 November 2026): the view distance of a track's SCN file was ignored; it must count as in the original game.

**The game's rule, view by view** (read in the executable, `spec_reglages` §4.1 and §4.4; the addresses are landmarks):
- **Main view, vehicle cameras** (cockpit, TV cockpit, nosecam, swingman, onboards; at the wheel and at the monitor; the free view moves them and keeps their planes): the near plane is the `.cam`'s (`LocalCam` `ClipPlanes`), the far plane **the SCN's `View=mainview` `ClipPlanes`**, times Auto Detail Framerate's f at each frame (`sub_43A4C0`). At the session's loading, after the scene (`VidMan::Init`) and the vehicles (`DynMan::Init`) and before any frame, `CamMan::Init` copies the main view's far plane into the cameras of every vehicle (`sub_475FD0`) and of the camera set (`sub_434370`): the `.cam`'s far plane is never used while the scene has a view named `MAINVIEW`. No minimum and no maximum: the SCN's value, shorter or longer than the `.cam`'s.
- **Main view, track cameras** (`TrackingCam`, `StaticCam` of the track's `.cam`): their own `ClipPlanes`, the far one times f (`sub_43ACC0`). Unchanged.
- **Rear view and mirrors**: the SCN's `View=rearview` `ClipPlanes`, replaced by `Rearview_Front_Clip` / `Rearview_Back_Clip` when above 0, without f (`sub_437F90`). Unchanged.
- **Grid walk of a cinematic script**: its `TrackingCam`'s planes, without f (`sub_55BAF0`; the port applies f, see the roadmap).
- **Showroom**: the first view of its scene keeps that SCN's planes (`Vview.scn`: 0.05 m and 150 m; `sub_500C90`, `spin.c`). Unchanged.

**What the port did.** A vehicle camera's far plane was its `.cam`'s (`race_capture.c`, `g_dp.range[0] = c->clip[1]`), after the reading of 12 November (`spec_reglages` §4, corrected): the SCN's value only served while no camera gave one. The smoke profile's rTrainer (every camera at 500 m) cut the scenery at 500 m at Brianza_JR, where the game draws to the SCN's 1,500 m; the AE86's cockpit cut at 700 m; 90 of RallyWorld 4.0's `.cam` (1,609 cameras at 10,000 m) drew to 10,000 m where the game stops at the SCN's value.

**Fix** (`track_aiw.c` `track_main_view_far`, `race_cameras.c` `vehicle_cam_far`). The SCN's reader keeps the far plane of the view named `MAINVIEW` (0 without such a view: the `.cam`'s far plane then stays, as the game makes no copy); the attached cameras and the swingman take it as their range (`g_dp.range[0]`), their near plane staying the `.cam`'s. f, the LOD multiplier, the track cameras, the rear view and the showroom do not change. Both machines: no port choice. Port tool: the line `view planes: <camera> near N far F (the scene's MAINVIEW far S)` in the log whenever the main view's camera or planes change.

**The survey** (the 37 SCN of the installation, their track `.cam`, the 660 vehicle `.cam`; every view and camera block has its `ClipPlanes`):

| SCN `mainview` far | Tracks |
|---|---|
| 1,500 m | the 30 others (Barcelona, the six Brianza, the three Jiading, Jacksonville, the six Lienz, Mills_Long and its reverse, Montreal, the three Northamptonshire, the two Nürburg, the five Toban) |
| 1,000 m | Essington_Long (near 0.05 m), Orchard_Lake_Oval, Orchard_Lake_RC |
| 800 m | Mills_Short, S_Heights_Long, S_Heights_Short |
| 700 m | Joesville_Speedway (near 0.05 m) |

- Vehicle cameras, before → after: the installed cars' cockpit, TV cockpit and nosecam at 500 or 700 m and swingman at 500 m → the SCN's (1,500 m at 30 tracks: 2 to 3 times as far; 700 m at Joesville); the 1,609 cameras at 10,000 m of 90 RallyWorld 4.0 `.cam` (the RS5's cockpit, for one) → the SCN's (nearer). Rear views (150 m everywhere, `Rearview_Back_Clip` 0) and track cameras (150 m to 15,000 m): unchanged.
- At run time, the 37 tracks (headless, `camdrive=1`; S_Heights_Short, which OWChallenge06's `Track Filter` leaves out, with the AE86 of AE86CLUB): every vehicle camera's line `view planes` gives its track's SCN far plane (1,500 / 1,000 / 800 / 700 m), every track camera its own (Joesville TRACKING001 5,000 m, Lienz_GP TRACKING005 800 m...).

**Pictures** (window 1,280 × 720, `steps=1 weather=0 wseed=7`, the rTrainer; not in the repository): from 60 m above the car on Toban_Long's grid with the swingman's planes (`viewat=`), the forest along the far side and the circuit's far end appear beyond 500 m; at Brianza_JR from 40 m up, the trees and the first chicane; in the cockpit on the grid, the end of the straight. The sky, the mirrors and the near scenery are the same pixels.

**Cost** (PC, Brianza_JR, rTrainer on the grid, mean of the `prof` blocks of 20,000 frames, uncapped): swingman 128,547 → 163,724 triangles in the main view (+35,177, +27 %), 496 → 498 draws, 1,389 → 1,486 track lots; GPU 0.98 → 1.00 ms a frame, `draw` 1.02 → 1.06 ms. Cockpit 120,149 → 156,279 triangles (+36,130), 436 → 445 draws; GPU 1.10 → 1.10 ms, `draw` 1.00 → 1.06 ms. Toban_Long's swingman at ground level: +143 triangles, nothing measurable. **On the Vita** (estimated, same content): about 36,000 more triangles a frame on Brianza_JR's grid, some 1.2 ms of the console's GPU (33 ms per million triangles, "Cockpit view, mirror, GPU and swap overlap"); the draws hardly change (+2 to +9: the lots are merged into the same draws). The AE86 (700 m before) gains less; the RallyWorld cars draw less than before.

**To compare with the real game** (the player, not the port): at Brianza_JR with the rTrainer (OWChallenge06, every camera at 500 m in its `.cam`), swingman, on the grid looking down the main straight: the end of the straight and the trees around it, beyond 500 m, must be drawn (the game cuts at the SCN's 1,500 m). At Orchard_Lake_RC (SCN 1,000 m) with RallyWorld 4.0's RS5 in its cockpit (10,000 m in its `.cam`): nothing farther than 1,000 m may be drawn (the farthest scenery stops at that distance). If either is not so, the observation wins and this rule is to be read again.

### Cameras and car drawn at the same pose (the game's rule) (18 November 2026, `spec_cameras` §8, `spec_perf` §8)

**What the user saw on the PC**: "when I watch a car running in a track camera, if the camera moves and the car too, the car looks shaky". In the real game, the car followed by a track camera is perfectly steady.

**Cause.** Since `8081e3e` ("Cost of the simulation", point 4), each car is drawn at its last step carried forward to the frame's clock, like the game. But the port still moved its cameras **in the steps** of 1/60 s (`cameras_step` called by each step), on the step's pose. Between two steps, the camera stayed still while the drawn car moved on; at the next step, the camera caught up in one go. Above 60 frames/s (the user's PC: 164 Hz, `VSync=0`, about 1,000 frames/s in a window), the car made a sawtooth in the picture. The attached cameras had the same defect in corners (line of sight of the cockpit late by ω × the rest of the frame on the drawn body).

**What the game does** (read in the exe, copy `p2_2`, `spec_cameras` §8):
- `sub_463F90`, at every frame: the steps (`sub_4625A0`), then the pose of each vehicle at the frame's clock (`sub_4420A0` → `sub_5A6500` → `sub_588BB0`, the vehicle's graphics object, vehicle + 0xAB4), then **the camera tick `sub_43C7B0`, only once**, then the effects and the rendering. No camera moves in the steps. In the car as at the monitor.
- The cameras read this graphics object: the track camera for its choice (vehicle + 0xB08, `sub_43B2B0`) and its aimed point (`sub_5882E0` called on vehicle + 0xAB4); the vehicle's cameras for their point and their angles (`sub_588980`, `sub_5889C0`, `sub_58E2B0`). **The camera and the drawn car therefore have the same pose, at the same time, in the same frame.**
- Two time steps, written by `sub_48F620`: `dbl_9D5C70`, the frame's real time (smoothing of `OrientationRate` of the vehicle's cameras `sub_43D170`, looks); `dbl_9D5C78`, the frame's game time (0 in pause, × the scale, 0.5 s at most; the track camera; in a replay, the replay's step, signed for the aimed point when going backwards).
- In a replay, a replayed car is interpolated at the replay's clock **at every frame** (`sub_44CFF0`, `sub_5C0520`); the 40 Hz of `spec_replay` §6.4 is that of the cars' state, not of the drawing.

**Port** (`race.c`, `replay.c`, `main.c`):
- `cameras_frame` (at the start of `race_draw.c` `race_offscreen_prepare`, once a frame, before the mirror, the cockpit's vibration and the views): the followed car posed at the frame's clock (`follow_set`, the drawn pose), then `cameras_step(dt, real)`. dt (track cameras) = the time the steps covered since the previous tick (`cameras_pending`, what each step adds instead of moving the cameras) plus the change of the drawn poses' lead (`race_set_display_lead`): the change of the drawn clock, 0.5 s at most. Real (vehicle cameras, swingman, looks) = the real time measured between two ticks; with the word `steps=N`, N/60 s a frame (`race_test_camera_frame`), like the cameras' commands.
- At the monitor, the lead of the drawn poses is that of the frame (`frame_clock`), as in the car: it stayed frozen at that of the last frame in the car.
- Replays (instant replay in the car, instant replay at the monitor, studio file): the track cameras get the change of the replay's time (`cameras_replay_pending`, backwards included), instead of the real step whatever the speed; `replay.c` remakes the cars' views at every change of the replay's time (they waited for the index at 40 Hz: the car stopped and jumped under a camera that moved).
- The instant replay (in the car: `race_run_steps`; at the monitor: `race_idle`) moves on **once a frame** by the frame's time (`rp_frame_time`: the frame's steps plus the change of the lead, 0.5 s at most), as the game moves its replay's clock on at every frame; it moved on at every step of 1/60 s, and above 60 frames/s the whole picture moved on at 60 Hz only. If it ends within the frame, the session resumes with the frame's steps. The studio file already moved on at every frame.
- The cockpit's vibration and the wipers move on by the tick's game time (|dt|); before, by the time of the frame's steps.
- The shaking of the StaticCams (`Flags1` & 4) now draws its signs once a frame, like the game (`game_rand`, between two batches of steps, on the game's sequence); it plays only if a car passes less than 15.8 m away at more than 35 m/s under a StaticCam that shakes.

**Tool**: test word **`camlog`** (one line per frame of the main view: real time, clock of the session or of the replay, lead, view, place of the watched car in the picture in pixels, distance, field, line of sight and eye of the camera in the car's axes) and `tools/camlog.py`: per view, the car's speed in the picture, the **residual** of each frame (gap to the straight line between the frame before and the one after, in time) and the **tooth** ("saw": gap to the straight line fitted over 50 ms around the frame), the line of sight (mrad) and the eye (mm) in the car's axes.

**Measurements** (PC, Brianza_JR, profile of `runsmoke`, player's car handed over to the AI, `camdrive=10`, `cmd=Toggle_AI_Control@35`, sound at 2 %):

| Test | View | Before (`62e06ae`) | After |
|---|---|---|---|
| Window 1,280 × 720, ~1,000 frames/s | TRACKING001 (180 m): tooth / speed of the car in the picture | 0.95 px RMS (max 2.7; tooth of 3.5 px at 60 Hz) / 198 px/s | 0.02 px (max 0.10) / 5.2 px/s |
| No window, ~145 frames/s | TRACKING014 (near the camera): residual | 22.85 px RMS (95 % under 62, max 83; 81 % of the frames above 1 px) | 0.10 px (max 0.4; 0 %) |
| No window, ~145 frames/s | TRACKING001: residual | 1.80 px (75 % above 1 px) | 0.03 px (0 %) |
| No window, ~145 frames/s | swingman: max residual; line of sight | 26 px; 17.4 mrad | 0.2 px; 0.14 mrad |
| No window, ~145 frames/s | line of sight in the car's axes: cockpit, TV cockpit, bonnet | 2.17; 2.24; 1.46 mrad | 0.10; 0.12; 0.11 mrad |
| Instant replay (`replaytest`), replay time | TRACKING001: tooth; TRACKING010: residual | 2.83 px; 8.46 px | 0.13 px; 0.05 px |
| Instant replay, real time | TRACKING001: tooth; cockpit line of sight; swingman | 2.02 px; 0.32 mrad; 4.2 mrad | 0.15 px; 0.04 mrad; 0.21 mrad |
| Vita3K (60 frames/s, 1 step a frame, step beside the drawing) | TRACKING001, TRACKING013: residual; cockpit | — | 0.08 and 0.12 px; 0.21 mrad |

- Graph of the car's place in the picture over 100 ms (window, ~1,000 frames/s): before, a sawtooth of 3.5 px that comes back every 16.7 ms; after, a flat line.
- At the monitor (`camhold camview=track`, leading car): before, nothing moved between two steps (car and camera together, 60 Hz); after, everything moves at every frame, residual 0.01 px.
- Vita3K (VPK of the branch, the user's profile; `race drive log track=Brianza_JR nopad cmd=Toggle_AI_Control@35 camdrive=10 camlog`, then the final VPK with `cmd=Toggle_AI_Control@20 replaytest camdrive=5 camlog`): 60 frames/s, one step a frame, step beside the drawing; all the views in the car and in instant replay without a tooth (residual of the car in the picture: TRACKING001 0.08 px, TRACKING013 0.12 px at steady speed; in replay TRACKING001 0.16 px, TRACKING010 0.06 px; line of sight of the cockpit 0.03 to 0.21 mrad). In the second test, from 23 to 25 s (standing start just after the AI took over, a car of the profile's series), the car jumps by 2.5 to 5 px every 0.1 s in TRACKING001: its eye in the car's axes shows a yaw of the body of 0.8° (the car itself, not the camera, whose aimed point is a spring); absent on the PC (OWChallenge, step beside the drawing or not). The PLR unchanged, `autotest.txt` removed, the application installed before the tests put back (`eboot.bin` and `sce_sys`).

**Simulation unchanged**: smoke identical to `log_ref_current.txt` (3,320 lines, `workers=0` and 2); harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, 32 outputs identical to `refs_base`; `ai.c`, `physics.c`, `track.c` not touched (`simscan` unchanged: the cameras run on the main thread, between two batches of steps).

### Replay Studio and the game's files (the game's rule) (16 November 2026, `spec_replay.md` §8 to §15)

Read in the exe (copy `p2_1`, behaviour only) and **checked on a real `.Vcr` of rFactor 1.255**: `Dakar SS10 STIVI.Vcr` (2,148,716 bytes in gzip, 36,177 frames, 74,051 elements, 4 cars including the safety car), taken read-only from an archive of `Rallyworld\Downloads` (never copied into a repository). The 301 `.Vcr` of `<F1 Challenge folder>` are replays of F1 Challenge (version 1.01): the game refuses them, and so does the port. Closes work item 8 of the inventory and point 6 of "Menus, interface, championship and career: what remained open".

**What the game does, in short.**
- **The file** (§8): a header line of the engine `//[[gMb1.002f (c)2007    ]] [[` + three words + `]]` (the third: the mode, `$` for gzip 9), then `IRSR` 1.05, rFm, season, **names of the SCN and AIW files with their extension**, the player's slot, session, **start time of the session in minutes** (16 bits), car entries (the second name is the **livery's file**; the safety car has its own, slot 104), the **studio's block**, the frames. The game's reader accepts the file with or without the engine's line, gzip or plain, version exactly 1.05.
- **The studio's entry** (§9.1): `APP_BUTTON_PLAYREPLAY` is the class of index 141 of the factory, whose frame method (`sub_4D8880`) loads the chosen replay and opens `REPLAY STUDIO PAGE`; every reading of a file is done in the studio (state 1). The "single entry box" of the previous note did not exist.
- **The studio** (§9): a timeline (time, `FramesPerSecond`, tracks), a track of clips; a clip has its bounds on the timeline and in the replay, its camera (group, name, watched car), its bookmarks, its video effects, its sub-clips. Without a track, the first frame creates a clip of the whole replay placed at 0 with the active camera. The studio's picture shows at every frame the current clip's camera; REPLAYCHANGEVEHICLE gives the active camera to the clip. Editing: Split, Copy, Delete, Move, bookmarks, each with an undo image (Ctrl+Z, Ctrl+Y) in the text format of the blocks `RFTIMELINE`, `RFTRACK`, `RFREPLAYCLIP`, `RFBOOKMARK`, `RFMODIFIER`. Save and Save As rewrite the `.Vcr` (gzip 9) with only the frames of the clips ± 3 s and the line crossings of the others; **leaving the replay rewrites it with its timeline** (`sub_4513A0`). The strip and its pointer set the time at the release, the right button sets then cuts.
- **The events** (§10): the game records its own events (free objects in 24 bytes at every frame where they move and every 0.25 s, backfires, compact state of the effects, sparks, wall marks, contacts, line crossings, standings…); at the reading, those that do not act on a live session or a network are replayed.
- **Monitor** (§11): back to the monitor the car is reloaded in its garage, every piece back on it and its dents kept (since 28 November 2026: its body repaired by the reset's message, "The car repaired back at the monitor (the game's rule)"), its pieces knocked off left on the track (`spec_deformation` §5; the port's own pieces too since 25 November 2026: "Soft pieces in the replays and at the monitor (port choice)"). `Auto Monitor Replay` asks for an instant replay on the return to the monitor; the text "Tape Delay: n s" is this instant replay seen from the monitor. Getting in (the monitor's DRIVE, `sub_4BC3B0` -> `sub_44AD50`) ends it first: the camera of its start back, no bars (`race_start_drive`). Until 24 November 2026 the port kept it, and the car came out in the monitor's replay. A change of session at the monitor (NEXT SESSION, Restart Race, Restart Weekend) ends it the same way, and drops a request left for it: it plays the recording of the session that ends (`race_session.c` `start_session`). Until 25 November 2026 the port kept playing it into the next session.

**Ported.**
- `replay.c`: the engine's line at the writing, skipped at the reading; SCN and AIW with their extension (looked for without case in the GDB's folder); start time of the session (`race.c`, taken at the start of the weather, with no extra draw); liveries (player: the current livery, `apps_player_livery`; AI: `ai_livery`); safety car at slot 104 (pose, wheels, parts; its driver and its VEH in the entry); index of the current driver in the sample (bits 18 and 19); objects, effects, wall marks in the game's format; line crossings (`results.c` gives each line crossed, `results_on_cross`) and standings at every change; full reading of the studio's block; index of the frames; Save, Save As and the rewriting on leaving, gzip 9; texts of the studio (`replay_lap_info`, `replay_place`, `replay_upgrade_code`).
- `studio.c` (new): the model, the undo in the game's text format, the binary block, the speeds 0 to 9 and the looping, all the operations.
- `apps.c`: texts of the replay (lap, sector, time, upgrade code, recorded place; speed and engine speed **rounded** like `fistp`), buttons of the studio, strip and pointer (`TIMELINE_SLIDER_KNOB.bmp`, `TIMELINE_SLIDER_LINE.bmp`), Save As (`APP_RF_SAVEAS_TEXT` offered with the name of the file read), "Tape Delay".
- `main.c`: keys of the studio on the keyboard (arrows, Space, Ctrl+Z, Ctrl+Y; also the instant replay at the monitor), confirmation of "Check, then goto Main" when the studio was edited, right button of the strip without sound, drag and drop of the setups (T8: `apps_drag_*`, `garage_drop_*`, icon `G_File0000.bmp`).
- `race.c`: camera of the studio (group, name, car) read and applied; instant replay at the monitor; safety car replayed; **recorder passes at every frame** (after the frame's steps; before: at every step of 1/60 s, hence 20 Hz in Full even at 30 frames/s), with the objects (`objects_replay_frame`).
- `objects.c`: the replay state of an object (0 moved, 1 written, 2 thrown) in the header of its events; a removed object read at 4,096 m (the game's bound).
- `port.h`: **`~Replay Save Thread`** (Vita 1, PC 0): the gzip 9 compression of an end of session (and of the rewriting on leaving a replay) is done on a thread of its own, the game goes on; on the PC, the main thread waits like the game.

**Checked.**
- Reading of the real file by the port's code (`replay.c` and `studio.c` compiled on the host with stubs, outside the repository): header, 4 entries, studio's block (1 clip `TRACKING9`, group 9, car 1), 36,177 frames, objects decoded (a torn-off wing, consistent positions and speeds), line crossings ("Sector 1", "Lap 7"), standings. Then **the port's Save As: the decompressed file has the same size (3,778,129 bytes) and differs from the game's file only by the leftovers of memory that the game leaves after the zero of the 32-byte names** (the port sets them to zero): header, studio's block and all the frames identical to the byte.
- File written by the port (PC, Brianza_JR, 10 cars, 2 laps, word `replaytest`), read again by an independent reader (outside the repository): engine line in `$` (gzip 9), `Brianza_JR.SCN` and `Brianza_JR.AIW`, time 840, liveries, safety car at slot 104, empty studio block, 2,823 frames, events (1, 0), (1, 2), (3, 5) and (3, 6) in the game's format, 0 bytes left over. Writing at the end of the session: 252,309 bytes in 19 ms (gzip 9, main thread on the PC); recorder passes 5 to 8 µs on average a frame (at most 83 µs); memory held by the recorder 1,388 KiB (line `replay: rec`).
- Studio (PC, `replaytest`): next car (its camera in the clip), Split, Copy, bookmark, Move, undo (3 clips, undo 5/7), Save As (`replaytest_saved.Vcr` read again: 3 clips, bookmark, camera `COCKPIT` of car 1, frames of the windows only); **leaving the replay rewrites the loaded file** with its timeline (read again: 2 clips, bookmark, current time 183.294). Texts: "Sector 1", "Lap 1", sector 0:08 / 0:16.050, lap 0:08 / 0:55.725, place 5 (recorded standings). The time in the lap of a sector line is taken from the start of the car's lap (on the first lap of a race: the start), like the lap time at the line (`rp_cross`).
- T8 (PC, `gartest` in a copy of `UserData`): the setup dragged onto the "Barcelona" line of the folders is copied there (`Barcelona\Setup1.svm`); dragged onto Delete, it is deleted without a question.
- The rest does not change: harness `wall` (0.186 m, 8 impacts, −221.35) and 32 references identical to `refs_base`; PC smoke identical to `log_ref_current.txt`, `workers=0` = `workers=2`.
- Reading of a file in the studio at the frame's time (`race_idle`, sub_543810): 1.00 s of replay per second in playback, 4 s in fast forward x4 (PC); before, one step of 1/60 s a frame (at the monitor, the speed depended on the number of frames a second).
- **Vita3K**: the freeze with `Record Replays` at 1 (session stopped after "planting the field", also with main 71bdddc) came from the `setvbuf` buffer of the work stream given back by newlib outside the large-block space: fixed, see "Freeze of the Vita with Record Replays: the setvbuf buffer given back by newlib"; the studio is checked there (`studiotest`).

**The player's car of a file (26 November 2026).** The game draws each slot of a file with its entry's VEH: the studio
loads the file's track and cars as a frozen session, the player's slot with the file's player car, and none of its pages
has a showroom (the vehicle pictures `APP_PICTURE_VEHICLEDISPLAY` and `APP_PICTURE_MAINPAGEVEHICLEDISPLAY` are the
menus' only, `UI.OSC`). No page or gizmo of the studio loaded the profile's car: the port's `apps_frame` put the menu's
vehicle, the profile's, into the player's model at every frame of the menus (`spin_sync`), the studio's pages included,
so a file whose player car was not the profile's (a run-only `veh=`) was played with the profile's car (log:
`spin: car kind (pit crew): <the profile's VEH>` after `replay: playing`; its soft pieces' records, of another model,
were left out). Now `apps_frame` leaves the player's model alone while a file plays (`race_replay_mode_on`); back in
the menus the showroom takes the profile's car again. Checked (PC, a window of 1280 × 720, sound at 2 %, the smoke's
profile, its car the rTrainer; `race drive log track=Brianza_JR nopad steps=1 rfm=OWChallenge06.rfm veh=NH07.VEH
opponents=3 wingshots=12,16 wingstudio=20`): main loads `r_Trainer12.veh` after `replay: playing` and its studio
pictures show the rTrainer; this change loads nothing then and the studio shows the BMW Sauber the file recorded.
PC smoke identical to main's.

**The port's rain, splashes and spray on the replay's time (27 November 2026).** While a replay plays (an instant replay,
the monitor's, a file in the studio), the port's own effects that move with the scene (the rain's streaks, the drops on
the screen, the splashes, the wet look's rings, the cars' spray) step on the replayed moment's time (`sky.h`
`sky_scene_time`, set by `race_capture.c` `publish`): they follow the replay's speed, stand still at its pause and start again
after a seek; the sky's clock, which the clouds and the game's animations follow, runs on the frames' real time as
before. "The cars' spray: drops thrown by the wheels (port choice)", its follow-up of 27 November 2026.

**Not ported, with the reason.**
- The **video export** and the video effects ("Fisheye", "Pinch"): Windows DLL plugins (the user's decision, `INVENTAIRE` §17); described in §13 of the spec.
- The rest of this list (thumbnails, sounds of the vehicles, sparks and deformations, repairs, sky and weather, 11th byte of the crossings, Ctrl+Z / Ctrl+Y on the Vita) is done on 18 November 2026: see "Replay, kiosk, chat and learning: what remained"; the unidentified values of the spec (§10.1) are not replayed.

### Replay, kiosk, chat and learning: what remained (18 November 2026, `spec_replay.md` §16, `spec_petits_systemes.md` §2 and §9)

Read in the exe (copies `p2_1` and `p2_4`, behaviour only; the spec gives the degree of each point); closes everything that remained open of the replay, the kiosk and the learning.

**What the game does.**
- **Line crossings** (3, 6), the 11th byte (`sub_46C6F0`): round(fuel × (1 / tank) × 255) of the car that crosses; bits 27 and 28 of the header: 3 at the line, 2 at a sector line. The distributor keeps the smallest of it per lap (`fuel=` of the results).
- **Sounds of the vehicles** (2, 0): a sound of the `.sfx`'s table by its number (upshift 24 to 26, downshift 27 to 29, hits 40 and following), its pitch on 9 bits ((p − 0.25) × 136.27), its volume on 5 (× 31), its priority on 2, the other party of a hit between cars in the 4th byte; at the reading, the same request to the replayed vehicle, which runs neither a gearbox nor hits: its gears and its hits are heard only through them. (2, 1): the thunder (`rand() % 3 + 5`, intensity / 255); (1, 6): the lightning's value, without a reader.
- **Sky and weather** (`sub_5C3C80`): at every update of the weather made by the game (not during a playback), first (1, 5) once a session, the names of the cloud maps `WCCLOUDS` and `WCCLOUDR`, then (1, 4) when the state differs from the last one written or 2.5 s after it: 14 bytes (clouds, rain, wetnesses × 65,535; air and track × 128; parc fermé flag and start time in quarters of an hour; time scale × 4). Reading of a file only (not of an instant replay): the state taken back, the smoothing of the clouds by the replay's time (it goes back with it), the time of day H₀ + scale × replay time; names of maps other than those of the scene retexture the `WCCLOUD*` materials.
- **Deformation** (1, 7): the local player's car only (`sub_5A5250`): the point and the vector of the deformation, the key (the physics' time); the reader `sub_58FB40` (live as at the reading) deforms each element (an operation already present is not done again) and sets the dent of its place (the eight places of the HUD). Its spray of sparks (`sub_4995A0`, 20 sparks) depends on a pointer of the bodywork object (+0x10D0) that **nothing in the exe writes other than to zero** (search of all its bytes: the constructor `sub_590AF0` and the reset `sub_590450` only): it never happens.
- **Repairs** (5, 0 and 5, 1): at the start of the pit service when a repair is asked (1: full), header only; at the reading, wheels, tyres and engine put back (`sub_59B3C0`) then each element repaired by an amount that the message does not carry (the memory of the previous message) and the eight dents brought back to 1 at most (`sub_58FDC0`). (Corrected on 28 November 2026: that float is the time of each element's trim to 7.5 cm, `sub_58CFC0`, not an amount.)
- **Thumbnails of the clips** (`sub_543690`): the clip's camera becomes the active one, the cameras' pass, the scene drawn into the clip's target (the size of its cell), the camera of the current clip given back; remade when the clip is marked modified or when its cell changes size by more than half; white quad, coordinates 0 to 1.
- **Chat, kiosk, `Max Vehicles`**: see "Small systems of the game" (box of the monitor outside a network, prefix, colours, words of the career; return from the kiosk by Escape; field bounded by the GDB).

**Ported.**
- `replay.c` / `replay.h`: writing of the 11th byte and of bits 27 and 28 of the crossings (`replay_lap`), of (2, 0) (`replay_vehicle_sound`), (1, 4) (`replay_weather`), (1, 5) (`replay_sky`), (1, 6) and (2, 1) (`replay_storm`), (5, x) (`replay_repair`), (1, 7) (`replay_deform`); their reading (`REPLAY_EV_WEATHER`, `SKY`, `LIGHTNING`, `THUNDER`, `REPAIR`, the sounds and the deformation).
- `race.c`: the crossings with the fuel of the player (`phys_fuel`) or of the AI; the sounds asked of the cars recorded (`sound_set_vehicle_ask_hook`) and replayed on the replayed car (`sound_vehicle_ask`), the gears and the hits drawn from the replay then keeping quiet (a file that does not have these events, like the older ones, keeps those drawn from the replay); the weather recorded after each update, replayed from a file (`weather_replay_state`, `weather_replay_frame`, `track_cloud_maps_set`), the thunder (`wfx_set_storm_hook`); the player's deformation recorded at each hit that deforms and replayed on the drawn car with the player's model (`spin_car_impact`, radius from `phys_deform_radius`), only once per operation, with the dents; the repair in the pits recorded (`service_done`) and replayed; the slots of a session without a player (`rp_rec_slot`); the race without a player (the kiosk) starts its start procedure from state 7 of `sub_489470` (`race_procedure_begin` at the opening of the session: presentation, then lights), nobody getting into a car: before, it stayed in the garage (0 laps out of 5 after 7 min), and the automatic return could not come; the thumbnails (`race_studio_thumb`, `race_studio_thumbs_exec`: asked by the strip during the drawing of the menus, made at the start of the next frame, before the views, like the mirror; a place that no clip asked for in a frame is given back).
- `weather.c` (`weather_pack`, `weather_replay_state`, `weather_replay_frame`), `weather_fx.c` (the storm's hook), `track_sky.c` (`track_cloud_maps`, `track_cloud_maps_set`), `physics.c` (`phys_deform_radius`), `sound.c` (hook and request of a vehicle sound, `sound_chat_in`), `studio.c` (the place of a clip's thumbnail, its camera), `apps.c` (the strip and its thumbnails, the chat box, `Max Vehicles`), `textinput.c` (Enter of an entry box with a hook), `nav.c` (the chat box is no longer hidden outside a network), `main.c` (Escape of the kiosk, Square and R + Square of the studio on the Vita, the test word `chat=` typed into the box), `season.c` (`season_gdb_key`).
- `port.h`: **`~Kiosk Pad Return`** and **`~Studio Pad Undo`** (Vita 1, PC 0; see the Vita's keys).

**Checked** (PC, copy of `rfpc` 6f9e200 with this repository, sound at 2 %).
- `replaytest walldrive` (Brianza_JR, 10 cars): the file written (300,593 bytes, 3,044 frames, 16,575 elements, 0 bytes left over for the independent reader) carries 104 (1, 4) of 14 bytes (air 26.875 °C, track rising from 25.84 °C, byte 0x38: start at 14:00, scale 20 / 4), one (1, 5) of two empty names (Brianza_JR has no `WCCLOUD*` material), 284 (2, 0) of 3 bytes (numbers 24 to 29: 255 gear changes of the ten cars; 40 and 50: 29 hits, 13 of the player against the boards and 16 of the car of slot 9), 45 (3, 6) of 11 bytes. No (1, 7): the hits of this run (boards) did not deform.
- Studio of the same test: the strip shows the scene of each clip's camera (`COCKPIT` of car 1); Split, Copy, Move remake it at the new sizes (lines `studio: clip picture N drawn WxH`); once the page is left, the targets are given back.
- Vulkan Debug (`studiotest`, `devicelost` by `window.txt` twice, the second with three thumbnails): the remade targets cleared (the cells show the strip's background until the next change of the clip, the game's rule), the session goes on, `vulkan: validation: 0 errors, 0 warnings`.
- Chat (`testday autocal opponents=1 track=Brianza_JR chat=status@80`): the monitor's box shows "xfg: Track learning started.  Stay out of my way, human." (cut into two lines), "xfg: I can do better. Off by 18.28 meters", "xfg: status", "xfg: I am currently hoping for 0.02 meters", in dark green (the colour of slot 0 of the table); the `Autoscroll` button; the box emptied after Enter (`chat: "status" typed in the chat box at 80.30 s, sent; box "" after`).
- Kiosk (test root outside the installation: junctions to `GameData`, `UIData`, `rFm`, `Support`, `Music`, `MovieFiles`, `Plugins`, a `Config.ini` copied with `[AUTOLAUNCH] Mode=QuickRace LaunchTime=3`; junctions removed one by one afterwards, game files checked): a mouse click in the session does not leave it; Escape (`key 1`) leaves it (`kiosk: leaving`, `back to the main menu`), launched again 3 s later; with `No AI Control` 0 (copy of the test profile; `--NoFocusPause 1`), presentation then lights, the 5-lap race run, and as soon as the car of slot 0 (Paul Zimmerman, 5 laps, the others at 4) has finished: `kiosk: leaving`, `back to the main menu`; with `No AI Control` 1, the session stays after the finish (like the game).
- Harness `wall` (0.186 m, 8 impacts, engine intact, −221.35, wall −251.5) and 32 outputs identical to `refs_base`; smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` identical byte for byte to `log_ref_current.txt` with `workers=0` and `workers=2` (3,320 lines, step 19,920); `tools/simscan.py query phys_ai_ahead`: 36 functions, the only writes the counters `g_tq_*` of `track_ground` (like main). Release and Debug without a warning.
- Vita3K (lock taken and given back; `eboot.bin`, `xfg.PLR` put back identical, hashes checked; `autotest.txt` and the test replays removed): `race drive log track=Brianza_JR walldrive replaytest` (the profile's series, GT ONE of RallyWorld, 12 AI): the file carries 116 (1, 4), one (1, 5), 703 (2, 0), 49 (3, 6) of 11 bytes and **4 (1, 7)** (the hits of the wall deformed the GT); the studio shows the scene of the clip's camera in the strip (720 × 73, the right way up), remade at Split, Copy and Move.

**What the player sees or hears that is new with the installed content.**
- Replay Studio: each clip of the strip shows the scene seen by its camera (before: grey rectangles).
- Replays written from now on: the gear changes and the hits of the replayed cars are heard through the recorded sounds (the number drawn by the game among the three of each sound, its pitch and its volume of the moment); the player's replayed car takes its dents and its deformations at the hits that deformed it, and loses them at a repair in the pits; the sky, the rain and the time of day of a file follow the recorded session (before: those of the session opened to read it); the thunder of a storm is heard in the replay.
- Monitor: the chat box is shown outside a network, with the learning's lines (and what the player types in it), its Autoscroll button, its colours; the three words of the career typed into the box give credits, experience or vehicles.
- The AI's learning converges and stops on its own ("Track Learning successful at 0.18 meters" at the 13th lap at Brianza_JR; before: the error went back up).
- Kiosk: the demonstration race is run (before: the cars stayed in the garage); with `No AI Control` 0, the return to the menu when the first car drawn has finished; on the PC only the Escape key brings back to the menu (before: any key, button or touch), on the Vita any button or touch.
- On the Vita, Square undoes and R + Square redoes in the Replay Studio.
- Nothing visible: `Max Vehicles` (no installed GDB has the key), the sound of the chat lines (`chatMessageIn.wav` absent), the 11th byte of the crossings (read only by the results of a replay of the game).

**Cost on the Vita.** A thumbnail is a whole view of the scene into its target, made only when a clip changes (creation, Split, Copy, Move, camera, bookmark): Vita3K 2.1 to 18.9 ms of the CPU each (`studio: clip picture … ms of the CPU`), up to three in the same frame after an edit; nothing the other frames. Memory: a colour and depth target of the size of the cell (720 × 73: 411 KiB), given back when the clip disappears or the page is left. The events added to the recorder are a few bytes (one (1, 4) a second at most); no console limit is needed, no extra `port.h` line for them.

**Not ported, with the reason.**
- The spray of sparks of `sub_58FB40`: it never happens in the game (above).
- The amount of a partial repair (5, 0): the message does not carry it (the game reads undefined memory); the port brings the dents back to 1 and repairs the bodywork only at a full repair. (Corrected on 28 November 2026: the float read is the time of the body's trim to 7.5 cm, whatever the level; the port takes the message's time.)
- The deformation of the AI cars: the game records only that of the local player (`sub_5A5250`); the port's AI cars are drawn from opponent models that are never dented and keep no CPU copy of their meshes ("Car model memory: models kept from one session to the next, balance, loading peak", **Fix**), their live deformation is not the subject of this work item.
- The 14-byte form of the line crossings: written by a network client only.

### A car placed elsewhere in a replay, the samples' own motion and the thinning (the game's rule) (13 December 2026, `spec_replay.md` §3.1, §3.2, §6.5)

**Finding**: in the instant replay the safety car turned a full turn on itself for about 2 s right after it was put in
front of the field (F1 (1951) ORM's Fiat, Brianza_JR, formation lap). Live it stands and drives off.

**What the game does** (read again the same day):
- a sample holds the car's **own** velocity and angular velocity, never worked out from two poses; a car just placed has
  both at 0;
- between two samples of a **car** it does not use the angular velocities at all (that is the free objects' case): the
  place follows the cubic that leaves one sample and reaches the next with their velocities, the axes take the shortest
  turn at a constant rate;
- **a car placed elsewhere jumps**: when the way between two samples asks for more than the larger of their two speeds
  + 25 m/s, the later sample is used at once; more than 5 s apart, the car stays at the earlier one;
- the thinning looks at **each sample once**: so never more than about half a second between two samples in Full.

**Port before**, three faults added up:
- the velocity (safety car) and the spin (AI cars, safety car) came from two successive poses: the sample after a jump
  of 75 m and 34° said 256 m/s and 4 rad/s, the ends of the file's fields;
- the thinning looked again and again at the samples it had already thinned: up to 12 s between two samples of a car,
  1.9 s after the Fiat's jump;
- the playback carried the car's axes by the mean of the two recorded spins: 2 rad/s for 1.9 s, then the return to the
  next sample, a full turn. A car whose next sample was kept (`Panoz_PC` in the same test) did not turn: chance.

**Port now** (nothing changes in the simulation, the replay's and the network's formats are the same):
- `ai_motion` (`ai.c`) gives the recorder and the multiplayer a car's pose at the end of the steps, its own velocity and
  its own spin, AI car or safety car, 0 for a car standing in its garage, on the grid or at its stall; `rp_car` takes
  them, `race_net_car` is `rp_car`; `ReplayCar.no_spin` and the recorder's deduction are gone, the spotter hears every
  car's spin (`spec_son` §10.7);
- `interp_sample` (`replay.c`) is the game's rule: `join_share` (the share of the way, the jump, the 5 s), `join_place`
  (the cubic), `join_axes` (the shortest turn); the thinning checks itself with it, so both samples around a jump stay;
- `thin_slot` looks at each sample once.

**The replays recorded before** (port choice, `decode_at` and `old_pair` of `replay_playback.c`): up to its version
0.8.1 the port left up to 12 s between two samples of a car that drove on, thinned against a straight way. Two samples
more than 2.5 s apart, which the recorder never leaves now, are joined straight and without the 5 s limit, in a
recording of the port only (its own events, class 7, tell it); a velocity at the end of its field is taken as 0. The
game's own files follow the game's rule.

**Left out**: the car raised to the ground when the state found is under it, the recorded acceleration (the port's is the
difference of two velocities), the game's extrapolation after a car's last sample.

**Measured** (PC build, Brianza_JR, the replay against the same car live at the same instant, every frame; the live poses
of every car are the same before and after, 95,723 records):

| | Before | After |
|---|---|---|
| The Fiat after its placement (4.03 to 7 s): yaw travelled, 6.0° live | 355.7° | 5.9° |
| its largest angle error | 178.8° | 0.7° |
| `Panoz_PC` after its placement: largest angle error | 0.5° | 0.3° |
| AI cars put back in their garage (4 cars, 6 m, 98°): wrong for | up to 9.2 s, 93°, 11.5 m | 2 frames at the jump |
| AI cars over 167 s (F1 (1951), 5 cars): angle, mean / largest | 0.146° / 1.70° | 0.133° / 0.71° |
| their place, mean / largest | 3.5 cm / 48 cm | 0.4 cm / 9 cm |
| An AI car spun (456° travelled in 10 s): angle, mean / largest | 0.157° / 3.29° | 0.189° / 3.07° |
| its place, mean | 2.1 cm | 0.4 cm |
| The safety car on a client, against its server: angle, mean / largest | 0.547° / 2.68° | 0.030° / 0.12° |
| Samples kept, the same 167 s (6 cars and the safety car) | 6,081 | 8,692 |
| of which an AI car | 488 to 518 | 878 to 923 |
| The longest time between two samples of a car | 12.4 s | 0.50 s |
| The `.Vcr` file, 119.5 s of the same race (gzip 9) | 170,663 bytes | 241,382 bytes |
| The recorder's memory for the thinning | 262 KiB | 10 KiB |

The file is 41 % larger: the old thinning took out more than the game does, at the price of the errors above.
In a spin the mean angle error is a little higher than before, inside the tolerance of the thinning (0.69° in Full): the
game's turn between two samples is at a constant rate. The jump itself comes one sample early at most (1/24 s), as in the
game. A replay recorded by the port before this change, read now: the Fiat's largest angle error is 2.2° (178.8° before).

### Freeze of the Vita with Record Replays: the setvbuf buffer given back by newlib (16 November 2026)

**The defect.** With `Record Replays` at 1 on the Vita (word `replaytest`, or the profile), the next session stopped after "planting the field": nothing more in the journal, 1 frame/s in Vita3K. Without recording, the race started; on the PC, the recording worked. The `mem` lines showed it: "heap in use 59407 KiB" at the end of the first session, then "heap in use 988757 KiB … free below the peak: 3268617 KiB" at the start of the next one, out of 131072 KiB (main 62504b4, Vita3K; the same with 71bdddc, journals of the replay's agent).

**The cause.** The recorder's work stream (`_vcr<n>.tmp` under `ReplayDir`, `replay.c` `stream_create`) takes a buffer of 64 KiB by `setvbuf(f, 0, _IOFBF, 65536)`. In newlib, `setvbuf` takes this buffer by `malloc`, which the link sends to `__wrap_malloc` (`--wrap=malloc`): at 64 KiB (`LARGE_MIN`), it comes from the **large-block space**. `fclose` gives it back by `_free_r`, newlib's internal function, which `--wrap=free` does not see: newlib's `free` took the space's block for one of its own, read a size in the bytes before it (in the space) and put a free chunk of several gigabytes into its lists. The next session allocated inside it (overlapping blocks) and stayed caught in the heap. The stream is closed at every end of a recorded session (`replay_end`, `drop_recording`) and on leaving a replay of the studio (its work copy).

**The faulty commit: b6b15a2** (14 November 2026, "Tas newlib : espace des gros blocs", newlib heap: large-block space), which created the space and `--wrap=malloc`. Read in the ELFs built from the two commits (`arm-vita-eabi-objdump`): before (f693731), `setvbuf` calls `malloc` (newlib) and `_fclose_r` `_free_r`: the same memory; since b6b15a2, `setvbuf` calls `__wrap_malloc` and `_fclose_r` still `_free_r`. The recorder's `setvbuf` has existed since 613c817 (12 November). The test of the old VPKs in Vita3K (57b98e9, b6b15a2, f693731, with `Record Replays="1"` in a copy of the profile, put back identical) does not settle it: their word `race` stays at the monitor with today's profile (Practice 1 at 1:00:00, nothing in the journal) and never reaches the change of session; the before / after pair is therefore made on today's code (main 62504b4 against the fix, below).

**The fix** (the Vita's platform: `plat_vita.c`, `platforms/vita/CMakeLists.txt`).
- `--wrap=_free_r --wrap=_realloc_r`: a block of the space that newlib gives back or enlarges itself returns to the space (`__wrap__free_r`, `__wrap__realloc_r`, `large_resize`); every other block goes to newlib as before. The disassembly of the fixed VPK shows `setvbuf` → `__wrap_malloc`, `_fclose_r` → `__wrap__free_r`. In the SDK's `libc.a`, other functions take by `malloc` or `realloc` (`getdelim`, `scandir`, `opendir`…), but their blocks come back by `free`; only `setvbuf` takes by `malloc` a block that the library then gives back by `_free_r` (`fclose`, `freopen`, a second `setvbuf`).
- A lock on the space (`SceKernelLwMutex` around each call to its `mspace`): threads of their own take and give back blocks there while the main thread loads (`~Replay Save Thread`: zlib tables and buffers of 64 KiB and more, the stream's buffer given back by `fclose`), and nothing in the SDK says that the system's `mspace` serialises these calls. Nothing else is called under this lock.
- `plat_block_size` gives the size of a block of the space (its header), and not what newlib would read.
- Journal: "N given back by the C library" in the `heap` part of the `mem` and `budget: heap` lines, and the line **`prof replay:`** at each block of measurements (also on the console, without a test word): recorder passes, elements per second, slices written, KiB/s to the stream (in memory, on disk), memory held by the recorder and by the playback, blocks given back by the C library and **"heap figures hold" or "BROKEN"** (newlib in use, free, top of the heap).

**The real console is affected.** The path depends neither on the timings nor on the machine's memory: with `Record Replays` 1 and `Record To Memory` 0 (the game's default), the first end of a recorded session does the same `fclose` → `_free_r` on a block of the space. What newlib reads before the block is what the space left there: on the console another leftover than in Vita3K, hence another possible symptom (stop, crash), but the heap is corrupted the same way. Leaving a replay read in the studio too. At the user's next test on their Vita (fix installed), the lines that settle it: `prof replay: … C library gave back N large blocks, heap figures hold (in use …, free …, top …)` (N ≥ 1 after the end of a recorded session) and the "heap in use" of the `mem` lines under 131072 KiB.

**Checked in Vita3K** (Brianza_JR, RALLYWORLD4 of the profile, GTONE, 13 cars: the Vita's full grid, `~Max Opponents` 12).
- Before (main 62504b4, `replaytest`): stop reproduced, 1 frame/s, "heap in use 988757 KiB" then 1971070 KiB.
- After (`replaytest`, rebased on fd3433d): change of session passed ("heap in use 59480 KiB" at the start of the race), two instant replays, race recorded, "C library gave back 3 large blocks, heap figures hold", `Brianza Junior 1.Vcr` written by the writing thread (348,483 bytes; read again outside the repository: 14 entries, 3,939 frames, 24,868 elements, 0 bytes left over; before the rebase: 411,856 bytes, 3,413 frames, 42,902 elements).
- Studio (`studiotest`, new word: the second half of `replaytest` without the race before, on this file): playback, x4, next car, Split, Copy, bookmark, Move, undo, Save As (`replaytest_saved.Vcr`, 348,554 bytes, read again: 3 clips, bookmark, camera `COCKPIT` of car 1, 0 bytes left over), end, exit that rewrites the current file (the Save As file, current time 122.010); texts of the studio (car, speed, lap, sector, upgrade code); 60 frames/s.
- A finished writing of `~Replay Save Thread` now gives back its stream, its `_vcr*.tmp` and its memory from the list of the replays or the next `prof replay` line on (before: at the next session only).
- The rest does not change: harness `wall` (0.186 m, 8 impacts, −221.34) and 32 references identical to `refs_base`; PC smoke (rfpc 3461ee9 with this submodule) identical to `log_ref_current.txt` (fd3433d), `workers=0` = `workers=2`; on the PC the line is "prof replay: not recording; held 262 KiB".

**Cost and memory** (Vita3K, 60 frames/s, grid of 13 cars, fidelity 4, stream on disk).
- Recorder: 0.032 to 0.038 ms a frame, longest pass 0.08 to 0.27 ms (the first block: 4.9 ms, the first slices allocated), 300 to 1,100 elements/s, 4.5 to 27 KiB/s to the stream (almost nothing while the grid is stopped), slices written 0.02 to 0.21 ms. The console's figure will come from its `prof replay` line.
- Memory held: 1.6 to 2.7 MiB during the race (thinning tables 262 KiB fixed until 13 December 2026, elements waiting, index of the frames: 12 bytes per frame, about 25 frames/s, i.e. about 1 MiB per hour); instant replay 494 KiB; a file of 118 s read in the studio 712 to 1,108 KiB. The console holds them.
- What it does not hold: `Record To Memory` 1 (the stream in memory, "at your own risk" in the game) at 25 KiB/s, i.e. 90 MiB per hour, doubled at each enlargement, when the large-block space already rises to 91.6 MiB out of 92 at the start of a race (even without recording). Hence **`~Replay Memory Limit`** (`port.h`, Vita 8192 KiB, PC 0: the game's rule): a work stream in memory (the recording, a file read in the studio) that exceeds it goes on in its `_vcr*.tmp`, same bytes and same positions. Checked with `Record To Memory` 1 and a limit of 256 KiB for the test: stream moved to disk (354 KiB in `_vcr3.tmp`), `.Vcr` written and read again (1,324 frames, 9,870 elements, 0 bytes left over).

**Found on the way, outside this work item.** In Vita3K, a **second loading of a track** in the same launch (word `seq=GTONE_01.veh,GTONE_01.veh`, or `replaytest`, which reads the file again) stops the emulator at the creation of the shadow page of 1,024 × 128: `sceGxmCreateRenderTarget returned SCE_GXM_ERROR_DRIVER`, then "EXCEPTION_ACCESS_VIOLATION" in Vita3K. The same with main fd3433d, without recording or this fix (at the first loading, the same page is made, destroyed when it moves to 2,048 × 128, then this one too on leaving the track): a defect of the shadows' rendering on vitaGL or of Vita3K, to be settled by the rendering's work item. That is why the studio is checked by `studiotest` (the replay's track at the first loading). **Fixed** on 16 November 2026: see "Second loading of a track in Vita3K: render targets; large-block space" (a refusal of Vita3K, whose error comes from its own renderer).

### Second loading of a track in Vita3K: render targets; large-block space (16 November 2026)

**The defect.** In Vita3K, the second loading of a track in the same launch (word `seq=`, or `replaytest`, which reads the file again) stopped the emulator at the creation of the shadow page: `sceGxmCreateRenderTarget returned SCE_GXM_ERROR_DRIVER`, then an access violation in Vita3K (also on main fd3433d, without recording; found by the agent of the Record Replays freeze, "Found on the way" above).

**The cause** (three links, established by the lines below and the code of Vita3K 0.2.1).
- **Who makes a target.** vitaGL gives a framebuffer its GXM render target at its first scene (`sceGxmCreateRenderTarget`, memory taken by the driver: `driverMemBlock` −1) and a depth (4 bytes per pixel), and destroys both four frames after the framebuffer (its garbage collector). On the game's side, only one target is made in a race: the shadow page of `~Shadow Maps Each Frame` (`shadows.c` `pool_page`), which was made at the first frame of the race (1,024 × 128), remade at the second (2,048 × 128, the first freed), and freed on leaving the track. The mirror is made once at the first loading and kept; the showroom's target too; the Vita's dials have none (`~Cockpit Faces CPU`).
- **Vita3K refuses a target when an OpenGL error of its own is waiting.** Its OpenGL renderer makes the framebuffer of the target's mask and reads `glGetError` just after (`GLObjectArray::init`): an error left by any earlier command makes it return `SCE_GXM_ERROR_DRIVER`. Before returning this refusal, it has written into `*renderTarget` the address of the target it has just freed; vitaGL does not look at the code and starts its scene on it: access violation.
- **Where the error comes from.** New test word `rtprobe` (emulator): after each frame, once its scenes are rendered, a target of 16 × 16 is asked for then given back; a refusal says that an OpenGL error of the emulator was waiting (the refusal reads it and clears it), and the journal gives each run of affected frames. Result: **no error in the menus or during the loadings; an error after each race frame where the shadow page is drawn and read**, from the third on (page remade at the second frame: frames 158 to …; page made at its size in one go: frames 148 to 275 at the first loading, 567 to 699 at the second); with `shadows=0`, none over two loadings. The error therefore comes from the way Vita3K handles this target read as a texture in the same frame; the picture is not changed by it (shadows seen in Vita3K), and nothing the port sends is refused on the console's path. At the first loading, the page is made before the first shadow frame and remade at the second, just before the errors begin: the session's last target gets through. At the second, the new page is the first target made after these errors: refused, stop. `replaytest` does the same again when reading the file's track again.

**The console is not affected by this path.** `sceGxmCreateRenderTarget` reads no OpenGL state there; it fails there only if the driver does not find the target's memory, taken outside vitaGL's heaps (in the 32 MiB that `vglInitExtended` leaves to the user's memory). Reasoned on the code: every target made is given back (the mirror and the showroom kept, one shadow page per session freed on leaving the track, the GXM target and vitaGL's depth given back by its garbage collector); measured in Vita3K over four loadings, the counters come back to the same point at each menu (below). The counters that will settle it at the user's next test, in each `mem` line (also on the console, without a test word):
- `GXM render targets L (most M; made N, destroyed D, refused R, first error 0x…, asked again A), driver memory K KiB`: the live GXM targets (in a menu: 2, the screen and the mirror), made and destroyed since the start, the refusals and the first error code, the driver's memory (`sceGxmGetRenderTargetMemSize`; 64 KiB per target in Vita3K, the emulator's figure). The console is affected if `refused` exceeds 0 (`0x805B0002`: driver memory) or if `L` rises from one menu to the next.
- `render targets L (most M; made N, freed F), K KiB of texels` (common code, also on the PC): the game's targets (`glview_target_create` / `glview_target_free`, through which `shadows.c` now goes), colour and depth asked for; vitaGL adds a depth of 4 bytes per pixel to each target without depth.
- The `mem` line is no longer cut at 760 characters (the `heap:` part of the large blocks was missing at the end of the long lines).

**The fix.**
- `gfx_vitagl.c`, `platforms/vita/CMakeLists.txt`: `--wrap=sceGxmCreateRenderTarget --wrap=sceGxmDestroyRenderTarget`; vitaGL's calls go through the port (counts, driver memory; the destruction comes from the garbage collector's thread: a separate lock). **In the emulator only**, a `SCE_GXM_ERROR_DRIVER` refusal is asked again (four times at most): the first refusal read and cleared the emulator's error, the second call makes the target. A line `GXM render target 2048x128: made (asked 2 times; the emulator's OpenGL renderer had an error of its own waiting)` says so. A refusal now leaves `*renderTarget` at 0 (no longer Vita3K's freed address). The console never takes this path.
- `shadows.c` `pool_page`: the pool's page is made in one go at what a frame can ask for when the side of the maps is capped (`~Max Shadows` maps of `~Shadow Map Max Size`: 2,048 × 128 on the Vita): no more target freed during a race, one GXM target per session instead of two (the maps and their places in the row do not change; only the race's first frame read a page 1,024 wide).
- Test words: `rtprobe` (above); in `seq=`, an item `track=NAME` chooses the track of the following loadings (one track, then another…).

**Checked** (Vita3K, lock taken and given back, profile put back identical, `autotest.txt` removed; the profile's series RALLYWORLD 4.0, GT ONE, 13 cars).
- `seq=GTONE_01.veh,track=Joesville_Speedway,GTONE_01.veh,track=Mills_Short,GTONE_01.veh,track=Brianza_JR,GTONE_01.veh` (branch rebased on 25f555b): four loadings (Brianza_JR, Joesville_Speedway, Mills_Short, Brianza_JR), `seq: done`, the page made at each session with "asked 2 times" at the last three (without asking again, it is the refusal that stopped main fd3433d at the second). Shadows of the race identical to those from before the page made in one go (`prof shadows`: 12.33 then 12.00 maps drawn a frame, 41,552 then 40,013 receiver triangles, a page of 1,024 KiB).
- Lines `mem seq, in the menu` after each loading (KiB), same test:

| | 1: Brianza_JR | 2: Joesville_Speedway | 3: Mills_Short | 4: Brianza_JR |
|---|---|---|---|---|
| newlib heap in use | 21,048 | 25,094 | 24,590 | 24,703 |
| of which the large-block space | 11,028 | 12,652 | 11,822 | 11,736 |
| vitaGL heaps still given out (vram / ram / phycont) | 77,120 / 83,328 / 26,176 | 77,056 / 83,136 / 26,240 | 77,376 / 83,136 / 26,240 | 77,312 / 89,344 / 19,968 |
| the port's count in the GPU heaps | 31,446 | 31,446 | 31,446 | 31,446 |
| live GXM targets (made / destroyed since the start) | 2 (3 / 1) | 2 (4 / 2) | 2 (5 / 3) | 2 (6 / 4) |
| live game targets (made / given back), texels | 1 (2 / 1), 512 | 1 (3 / 2), 512 | 1 (4 / 3), 512 | 1 (5 / 4), 512 |
| GXM targets refused / asked again | 0 / 0 | 0 / 1 | 0 / 2 | 0 / 3 |

  The two GXM targets of a menu are the screen and the mirror, the game's target the mirror (1,024 × 64 with its depth); each session makes and gives back a shadow page. At the fourth menu, vitaGL's RAM and physically contiguous memory share the same total differently (109,312 KiB, against 109,504, 109,376, 109,376). The small blocks keep 2.4 MiB more after the first loading (tables made at their first use), then 0.3 and 0.2 MiB: 10,020, 12,442, 12,768, 12,967 KiB (an earlier test: 8,947, 11,671, 12,277, 12,172, without a slope).
- PC (copy of rfpc 80d0d80, this submodule; Debug, validation layer, window of 1,280 × 720, sound at 2 %): the same sequence of four tracks with the rTrainer of the `runsmoke` profile: `seq: done`; `prof vk: validation so far: 0 errors, 0 warnings` at each block and `vulkan: validation: 0 errors, 0 warnings` at the closing; in each menu `images 90 MiB in 256 MiB (129 textures, 25 MiB)` and `render targets 2 … 768 KiB of texels`, targets made and given back (11 / 9, 19 / 17, 25 / 23, 33 / 31): no Vulkan target remains.

**The large-block space at 91.6 / 92 MiB at the start of a race.**
- **What fills it.** The safety car of RallyWorld 4.0 (`Safetycar_FiaGT.veh`, `Samur.gen`), loaded at the start of the race: its body `SAMUR.GMT` (in `Samur.MAS`) is 25.6 MiB decompressed (39 primitives, 319,611 vertices in non-indexed lists: positions and four uv sets of 32 bytes each). The file was read whole into one block (25,659 KiB), then the arrays of its meshes made while it was there (positions, four uv sets, colours, indices: 22.5 MiB), all of it on top of the 44 MiB that the session holds: peak at 91,585 KiB out of 94,208. Found by a temporary trace of the large blocks (size, return address read in the ELF, in use after each block of 1 MiB and more), removed afterwards.
- **Intended or a leak?** Neither: transient (the space falls back to 44 MiB after the car), no leak (in the menus between two loadings, 11.0 / 11.0 / 11.6 / 11.4 MiB in use). But not foreseen by the size of the space (92 MiB, made for the loadings of tracks: 77 to 84 MiB at Nürburg): this loading comes after, with the session in place. Over the four loadings before the fix, the third and fourth **overflowed** (3 then 27 blocks sent to the small-block heap, top of the newlib heap at 124,588 KiB out of 131,072, small blocks at 30.4 MiB out of 36): a heavier track would have left the car without a body, or stopped the game.
- **The margin given back, without changing anything in the picture: `~Mesh File Shrink`** (`port.h`, new line: Vita 4,096 KiB, PC 0). A car GMT of this size and more, read into a block of the heap (`spin.c`, `gmt_parse_full_heap`), is read from its last primitive to the first (`gmt.c` `parse_reversed`), and its block is cut (`realloc`) after each one to what the earlier primitives still read (header and table, and the triangle list of a game geometry): the file and the arrays of its meshes are never whole side by side any more. The mesh is the same, primitives in the file's order (the tables at the file's size since d2049d2: all the valid primitives are kept in both reading directions; only the order of the refusals, when the heap has no more room, differs). Checked outside the repository (local tool, files read in the archives without writing anything): 272 GMTs (the Samur, the Hammer, the encrypted Panoz, the 47 of Brianza_JR), each one as a car and as a game geometry, read both ways: same meshes, byte for byte (vertices, indices, four uv sets, colours, bump, triangle list, counters). Measured in Vita3K on the same four loadings (final test): peak of the space **73,704 KiB** during the first three, 78,818 at the fourth (a heavier field), against 91,585 then 93,460 before: **17.5 MiB of margin given back** at the first start (2.6 MiB of margin before, 20.0 after; 15.0 at the fourth, against 0.7 before); no block sent to the small-block heap (before: 3 then 27); top of the small blocks 19.3 / 21.7 / 22.1 / 23.0 MiB (before: 19.3 / 22.1 / 23.6 / 30.4); top of the newlib heap 117,248 KiB (before: 124,588); the safety car has the same body (`55 pieces (9594 KiB)`). On the PC, the line is at 0: the usual path, unchanged (smoke identical).
- The rest does not change (rebased on 25f555b): harness `wall` (0.186 m, 8 impacts, engine dead 0, −221.35 (wall −251.5)) and 32 outputs identical to `refs_base`; PC smoke (copy of rfpc 80d0d80, this submodule) identical to `log_ref_current.txt`, `workers=0` = `workers=2`; `simscan` (`phys_ai_ahead`): the same report as main; VPK and PC without a warning.

**To look at on the console** (the user's next test, VPK of this branch; no test word): two or three races in a row in the same launch (a race, back to the main menu, another race, on another track then on the first), with a RallyWorld field (the safety car is loaded there at the start), then `ux0:data/rfvita/log.txt`. In the lines `mem before the track` (one per loading, taken when coming back from the menu): `GXM render targets N (most M; made …, destroyed …, refused 0, first error 0x00000000, asked again 0)` with N = 1 at the first loading (the screen) then 2 at each of the following ones (the screen and the mirror, made at its first frame), as in Vita3K, and `render targets 1 … 512 KiB of texels`; `refused` other than 0 would say that the console is affected (the code in `first error`). In the lines `mem drive` and `mem after the track and its first session`: `heap: large blocks … (peak P; 0 sent to the small heap` with P under about 80,000 KiB (91,585 before at Brianza_JR), and `budget after the load: missing for want of memory: nothing`. The lines `GXM render target …: made (asked 2 times…)` appear only in the emulator.

### Replay (12 November 2026, `spec_replay.md`)

Behaviour notes: `docs/specs/spec_replay.md`, completed by `replay/notes_replay.md` (read in a copy of the database: layout of the 50-byte sample, orientation, car entry, studio's block, black bars, pages). Code: `replay.c` (recorder, file, playback), `race.c` (source of the cars, replayed views, instant replay, frozen session of a file), `main.c` (keys, pages, word `replaytest`), `apps.c` (REPLAY page, texts and buttons of the studio), `hud.c` (bars and banner), `settings.c` (settings).

**Recording** (like the game):
- at every start of a session if `Record Replays` **or** `Record Hotlaps` is 1; one pass per session step when the clock has moved on by more than 0.01 s; per slot, a counter that exceeds the interval of `Replay Fidelity` (1/6, 1/8, 1/10, 1/12, 1/24 s) goes back to 0 and a sample is taken; slot 0 our car, 1 + i the AI i;
- **difference** (12 November 2026; closed on 16 November 2026: the recorder passes at every frame, like the game, see "Replay Studio and the game's files (the game's rule)"): the port made its passes at the session's fixed step (60 Hz), not at every frame; the rate was therefore the game's at 60 frames/s (Full = 20 Hz) whatever the frame rate;
- the game's 50-byte sample (notes A): flags (headlights, brake > 0.025, pit lane), engine speed in rad/s × 7, parts present (wheels, wings and `DEBRIS` still on the car, from the physical state of each car: `phys_parts_gone`, `ai_parts_gone`; at the reading, the mask of the drawn car), world speed, angular velocity (car frame: the physics for us, the AI's own; computed between two of its poses until 13 December 2026, see "A car placed elsewhere in a replay"), accelerations x and z (difference of speeds between two samples), suspension and rotation of the wheels, steering in 1/63, throttle in 1/31, position and three angles; subtype = 8 + gear;
- the car is read through an interface (`ReplayCar`, filled by `rp_car` with the public accessors `phys_*` and `ai_*`), never in the physics' structure;
- thinning: one slot out of 12 per pass, its last 12 samples waiting (9 at least); a middle sample leaves when the playback's interpolation between its kept neighbours finds it again within the tolerance (position with the vertical gap × 2.5: 0.26 to 0.04 m; angle: 0.078 to 0.012 rad), each sample looked at once (since 13 December 2026, "A car placed elsewhere in a replay"); parts changed: kept (fidelity 3 and 4); `Super Player Replay`: our car never thinned;
- buffer of 256 slices, one per interval; the oldest is written as frames (elements within 0.02 s, offset in 1/4000 s) into the work stream: `_vcr<n>.tmp` of `ReplayDir` (under `plat_own_root`: the game's root on the Vita, `run/` on the PC), or the memory with `Record To Memory`;
- identity of the cars every 0.15 s (driver, VEH);
- events: **the port's own**, in class 7 (which the game neither records nor distributes): messages of the message centre (penalties, flags, safety car) and bodywork hits (point, speed); the payloads of the game's events (classes 1, 2, 3, 5) were not followed. Since 13 November, the track's **free objects** in class 0, types 0 to 5, like the game (the port's payload; see "Tracks: scene, materials and objects").

**`.Vcr` file**: `IRSR`, 1.05, rFm (file), season (empty), SCN, AIW (base name of the GDB for both, the tracks' convention), the player's slot, session type, car entries (format of notes B), studio block of a new timeline (time 0, 30 frames/s assumed, no track), numbers of frames and elements, −10, start, end, duration, frames. Gzip level 9 with `Compress Replay`. Name `<ReplayDir><the GDB's TrackName cut at the comma>[ ST|S1..S4|SQ|SW|SR with Save All Replay Sessions].Vcr`, then rotation `<name> <N>.Vcr` (beyond `Number Track Replays`, the smallest number is deleted). Saved at the end of a race (or of any session with `Save All Replay Sessions`) of 5 s at least, if `Record Replays`; hotlap `<name> HOT LAP.Vcr` from 3 s before to 1.5 s after the best lap with `Record Hotlaps`. `_vcr*.tmp` more than two days old deleted at launch. Reading: a file whose version is not exactly 1.05 is refused; the studio's block is read when it has no track, otherwise the numbers of frames are found again by their marker (−10, start, end, end − start).

**Instant replay**: command `Instant Replay` of the controller file, by default **the front touch screen** (all the buttons are already used in a race; bit `CTL_FRONT_TOUCH_BIT` set by `main.c`, bindable like a button in the controls page); message "Instant Replay: Front Touch" at the first getting into the car of the session. The session is **paused**: `race_update` only moves the replay on (no physics, clock or AI), without touching the loop of `main.c`. Window [max(t − `Instant Replay Length`, start of the recording); t], bounded; black bars of 10 % of the height each, closed in 0.75 s (if `Allow Letterboxing`), opened in 1.125 s at the end (time caught up, or the command again, or Start), then return of the camera and of the real pose. The game's keys (`sub_44AEC0`, fixed keys, not commands): on the PC the keyboard's arrows and Ctrl, read in the game's order (up pause; left rewind, ×4 with a Ctrl, ×1/8 with down; down slow motion ×1/8; right fast forward ×4; none plays), a gamepad's d-pad doing nothing there (until 24 November 2026 the PC's instant replay from the car followed the gamepad's d-pad); on the Vita (`~Vita Pad Bindings`) the d-pad, L or R standing for the Ctrl. Banner (`sub_4371A0`): a white frame of one-pixel lines from 5 to 95 % of the screen's width, its top at 0.92 H − 3.5, 7 px, four rows of orange (240, 64, 0) 2 px inside it as long as the progress; the keys and their actions in `RFACTORFTHUD` at the scale W / 1024, each piece through the dictionary (the game's "Left Arrow:", "Rewind"... on the PC, the Vita's button names there), the keys ending at 29 % and 70 % of the zone's width, the actions from 30 % and 71 %, three rows centred on 94, 96 and 98 % of its height (until 24 November 2026 a filled bar, the Vita's names on the PC too, at the zone's scale). Driving HUD hidden during the replay. Cameras: the camera commands work during the replay; the sound follows the replayed state (engine speed, pedals, speed, hits).

**Reading a file**: "Check, then goto replay" (`sub_4BE390`) sets game mode 6 and opens `REPLAY MINIMIZED` (settings, list of the `.Vcr`, description); session already loaded: confirmation of leaving; replay loaded: `REPLAY STUDIO PAGE`. PLAY REPLAY loads the track (GDB of the SCN's name), our car (the player's VEH, otherwise the chosen car) and the other installed cars as the field of opponents (`apps_replay_prepare`), in a frozen session (`race_replay_mode`), then the file decompressed into the work stream, indexed; pause at the start. Buttons `APP_BUTTON_RF_*` (play, backwards ×1, pause, ×4, rewind ×4, ×1/8 in both directions, start and end), older `APP_BUTTON_REPLAY*` (pause, ×4, play), `REPLAYCHANGEVEHICLE` (next car), Delete. Speeds −4, −1, −1/8, 0, 1/8, 1, 4. A car between two samples: the game's rule since 13 December 2026 ("A car placed elsewhere in a replay"; before, the port's scheme: linear positions, orientation carried by the mean of the recorded angular velocities), cars set again when ⌊40 t⌋ changes; events of the last 1.667 seconds crossed (1023 at most). Looping at the ends with `Replay Wraparound`, otherwise stop and pause. Cameras: those of the monitor (the port's buttons and Triangle), on the studio's picture and on `REPLAY STUDIO MAXIMIZED`; texts current time, driver, speed, engine speed, gear.

**Settings**: `RECORD REPLAYS` (`APP_TOGGLEBUTTON_REPLAY` tied to `Record Replays`, Off / On), instant replay in steps of 1 s ("20 Seconds"), fidelity "Minimum, Low, Medium, High, Full", hot laps "Off / On" (follows `Record Replays` if the key is missing).

**Checked in Vita3K** (Brianza_JR, AE86CLUB, 12 AI, words `race drive laps=2 track=Brianza_JR replaytest`, 12 November in the evening): two instant replays (speeds, bars, banner, end at the command), the race recorded and saved at the exit (`Brianza Junior 1.Vcr`, **342 kB** in gzip, 438 kB decompressed, 1:55, 13 cars, 2,314 frames, 7,687 elements; our car 2,312 samples at 0.050 s, the AIs 419 to 460 after thinning, i.e. 3.8 kB/s), read again whole by a PC reader of the format (`vcr_check.py`, outside the repository), then listed, described and replayed in the studio's page (playback, ×4, next car, track camera, end without looping). Cost: recorder pass **30 µs** on average (max 0.5 ms), `update` 1.64 ms against 1.57 ms without recording (**+0.07 ms a frame** in Vita3K). A first version took 0.65 ms a pass: the identity table read the field of opponents of the catalogue again every 0.15 s.

**Doubtful / not done**:
- attribution of three quantities of the sample (steering in 1/63, throttle in 1/31, level in 1/3) and of several flags; frame of the angular velocity (car, deduced from the ranges); the port's "suspension" is the height of the hub relative to its modelled position (the game's reference unknown); sign of the rotation of the wheels (that of the port's physics);
- the rest is closed on 16 November 2026: "Replay Studio and the game's files (the game's rule)" above (the game's files read and written, studio, events, safety car, Tape Delay, `Auto Monitor Replay`, passes at every frame, gzip on a thread).

---

## 13. Vita controls (reminder)

Stick / touch = menu cursor. Cross = activate, Circle = previous page (never leaves a session), Start = EXIT button (EXIT GAME, then quit from that page); system keyboard for the text entry boxes (see "Menus: navigation"). Full binding in `controls.c` / the game's Options page (file `UserData/Controller/PS Vita.ini`, the game's keys "Control - <name>": the 133 commands, all in the list under the game's names, each read with its mode; presets Load / Save, see "Menus: commands, presets, garage, replay" and "Commands: the game's 133 commands, Pause and Time Acceleration").

In a race (defaults since 12 November 2026):

| Button | Command |
|---|---|
| Left stick | Steer Left / Right |
| Cross / Square | Accelerate / Brake |
| R / L | Shift Up / Shift Down |
| Circle | Handbrake |
| Triangle | Driving Cameras |
| Select | Restart Race |
| Start | monitor (during an instant replay: its end) |
| Front touch screen | Instant Replay; during the replay, the d-pad: up pause, left rewind (with L or R ×4, with down ×1/8), right ×4, down ×1/8 |
| D-pad up / down | Pit Menu Up / Pit Menu Down |
| Rear touch pad | the game's Space key: "Press SPACE To Skip Formation Lap" (port choice `~Skip Formation Pad`) |
| D-pad left / right, short press (< 0.5 s, on release) | Pit Menu Dec / Pit Menu Inc |
| D-pad left / right, long press (once, at 0.5 s) | previous / next MFD page (**the port's addition**, not on the PC; same cycle as Display Mode) |
| Right stick, small push | free look (the port's addition, unchanged) |
| Right stick pushed fully left / right | Look Left / Look Right |
| Right stick pushed fully down | Rear Look |
| Right stick pushed fully up | Swingman Camera |

Outside the race: in the Replay Studio, Square stands for Ctrl+Z and R held with Square for Ctrl+Y (line **`~Studio Pad Undo`** of `port.h`: Vita 1, PC 0); in a kiosk session (`[AUTOLAUNCH]`), any button or any new touch stands for the Escape key (**`~Kiosk Pad Return`**).

Beyond half of the right stick's travel, the fixed command replaces the free look; Look Left / Right turn the view by `Glance Angle` at `Glance Rate`. The sticks go through the game's axis curve (`Axis [00, nn]` of the controller file), the driving buttons (throttle, brake, handbrake) through the `Keyboard …` rates. Without a default button: all the other commands (the user's decision of 14 November 2026: no new button, each one is bound in the commands page), among them Look Up, Look Down, Look Roll Left, Look Roll Right, Display Mode, Pit Request (the service is done anyway at the stop at the pit box, as in the game), the HUD's switches, the seven direct pages, Onboard / Tracking / Spectator Cameras, headlights, limiter, starter, Ignition, **Pause**, **Time Acceleration**, the direct gears, Clutch In, the 11 aids, Reset Force Feedback, Driver Hot Swap, Toggle use of hardware plugins and the network's commands. A `PS Vita.ini` written before the HUD (without a `Cycle HUD MFDs` line) is migrated at loading: the bindings that still have the old defaults (d-pad on the looks and the swingman, pit menu not bound) move to the new layout, the others are kept.

---

## 14. State: done / not done / doubt

### Done and playable

- Full OSC menu (lists, settings, garage, career purchase/upgrades)
- 3D showroom, platform according to the RFM's `VehiclesDir`
- Loading of track + car, LOD / textures adapted to the Vita
- GMT 2.02/2.20 + encrypted GMTs
- Solo physics faithful enough to drive, wall, pits, timing, flags, basic penalties
- Sounds UI / engine / transmission / impacts / commentary / spotter (the spotter calls the other cars: "Spotter, hits, friction, tyres and sounds without content (the game's rule)")
- Cockpit: needles, LEDs, FBO mirror, fonts, LCD display and its seven pages
- The game's driving HUD (`rFHUD.mas`): stats bar, rev counter, MFD and its seven pages, the game's pit menu, icons, message centre, Automap
- Spawn in **our** garage, doors / caster / VisGroups
- Whine = shaft speed; stable outside Doppler
- Log `ux0:data/rfvita/log.txt`

### Not done / outside the near plan

| Subject | Notes |
|---|---|
| AI at the wheel | Ported from the exe: see "AI: ported blocks", "Flags", "Dedicated AI physics" and "Resuming: state on 12 November 2026" below. Since 12 November in the afternoon: wear and damage in the strategy and at the service, season plan (read, no installed content has one except Orchard Lake), multi-line AIW, physical and collidable safety car, laps counted at the line, compensation, Θ and wear in the AI physics. Since 13 November: collision pass at 40 Hz, slipstream, random failures ("Phase 4: annexes"). Remaining: AI "damaged" downforce, pits reference X under yellow (hypothesis: pit entry), caution partner, sleep. |
| Replay | Recorder, the game's `.Vcr` (read and written), instant replay, Replay Studio, "Tape Delay" at the monitor: see §12 "Replay" and "Replay Studio and the game's files"; no video export (Windows plugins) |
| Multiplayer | Deliberately absent |
| Bink videos | Ported through FFmpeg (`bink.c`): see "Bink videos" |
| LCD of an AI of another model | One set of instruments per cockpit model since 16 November 2026 (on the Vita, `~Shared Opponent Cockpits` keeps the player's): see "LCD display of the dashboard" and "Dynamic reflections, wheels and suspensions, animations and instruments per car…" |
| Dynamic weather / visual rain | The GDB's `Weather` per session (temperatures); no `Minute` blocks, no rain, lighting of the SCN |
| Original shaders (`CORESHADERS.MAS`) | Our own CG programs per family, the game's states, time of day (see "Shaders and render states"); three maps at most per program; omni lights ("Program families, shaders in assembly, omni registers of the mods (the game's rule)") and shadows ("Shadows (the game's rule)") since 16 November 2026; headlights projected like the game ("Headlights (the game's rule)") |
| "Live" championship | Calendar played like the game (draw, weekends, points, standings, end of season, career winnings); see "Championship and career" |

### Resuming: state on 12 November 2026

Method: each behaviour is taken from the exe (clean-room notes `spec_*.md`) then ported; a difference is corrected towards the real game, never by tuning, and no mod file is touched. The AI tests are done at **Brianza_JR** (Brianza Junior, "rTrainer Challenge", lap of 2.4 km, AIW with pits and garages; `track=Brianza_JR laps=N` in `autotest.txt`, the GDB asks for 53 laps). Barcelona GP only if a problem does not reproduce at Brianza_JR (Barcelona is too long to test).

Validated in Vita3K:
- driving (tick 40 Hz, steering, lateral, speed, pedals): no more zigzag;
- formation + standing start and rolling start behind the mod's safety car;
- dedicated AI physics: harness `aicap` AE86 table/physics 1.02 / 0.99 / 1.00; `sim wall` unchanged (0.066 m, engine dead 1, still true after the gearbox fix of 12 November);
- full-course yellow (Barcelona, 3 tests of 12 November, 12 AE86, 5 laps, yellow forced at 120 s): queue in the order of crossing, safety car, states 1 → 4 → 5 → **6 → 0** (6 s of green before the end of the cycle: the jump 5 → 0 of 10 November has disappeared);
- pit stops on Barcelona's AIW with stubs: entry **765 → 887**, stop at the lane point next to the place (`stop_wp` 978 to 1010), service, exit, return to `ST_TRACK` at the junction (waypoint 132); no AI in pit state on the loop, none stopped before the entry. An AI that decides to come in when it has already passed 765 does one more lap (normal). The user saw the stops being made;
- fuel: starting fill 34.4 L at Barcelona, 3.7 to 3.9 L/lap in the race, no more running dry. At the move to 4, the AIs not yet past the line (R = 6 with the added lap, f = 5 because of the mod's `FuelEstimate` 1.586) come in for a fill that ends the race (`spec_stands` §3.5, rule 4): it is the game's rule with this mod;
- Brianza_JR (2 tests, 5 laps with yellow then 2 laps): full yellow cycle (1 → 4 → 5 → 6 → 0, 3 laps added), no fuel stop needed, finish and parking in the garage of all the AIs; after the fix of the lap counted at the line, the whole field marks lap 1 at the same crossing and the finishes are classified in order (2 laps in 1:57.7, gaps 0.075 to 3.6 s);
- pit lane: queue at 7 m (see "Pack"); test 3: an AI that follows at 7.4 m an AI braking for its place is capped (A = 16 m/s, brake 0.6) and passes it 3.9 m to the side when the other enters its place; in test 1 (before), the follower stayed at 22 m/s without a cap and fell to 15 m/s without braking 4.6 m behind: a hit.

Corrected on 12 November (from the exe, notes in `spec_commissaire.md`):
- steward: m/s, max(0.21·V; V − 60), instantaneous contribution summed over the field, threshold `Safety Car Thresh` × `SafetyCar…Mult` without a factor 10, supplements (overturned, engine < 10 rad/s, wheel), spin = backwards > 5 m/s, no yellow on the last lap;
- monitor: the game's texts and columns (reason for retirement or `DQ` in TIME, `--:--.---` in GAP, gap to the leader, place in the class, `laps/total`);
- pit lane: single file at 7 m (`pit_file`);
- AI gearbox: φ of the downshift threshold taken on the lower gear, 3rd value of `DownshiftAlgorithm` on an oval. In the queue behind the safety car, the AE86 stays in 2nd (~6,900 rpm, throttle 0.26) instead of spending 35 % of the time in 1st (~10,000 rpm, throttle 0.43); consumption at a steady 80 km/h 1.9 L/lap instead of 2.4-2.6;
- lap marked at the line only after sector 1 (or a first line) since the green: an AI that started from a cell before the line no longer gains a lap at the start (Brianza_JR); finishes classified in the order of crossing under the chequered flag;
- `CountCautionLaps` = 0: the added lap is counted when the leader crosses **the line** (before: at waypoint 0, 115 m further on at Barcelona, ~5 s too late; an AI served between the two got one lap of fuel less: 28 L instead of 32).

Still doubtful / not tested:
- monitor: the reason for retirement of an AI was not seen on screen (no AI retirement in the tests); line checked in the log (`grid …`, every 30 s) for the cars in the race, the finishes (total time, gap to the leader, `+1 Lap`), the player retired (`DNF`) and disqualified (`DQ`, false start of the motionless test driver), GAP `--:--.---` for both. Grey icon, narrow display, `laps/limit` in qualifying: not done;
- steward: no natural caution (`cautions`) tried; on the first lap at Barcelona, three slow cars gave a sum of 0.79 (< 1: no yellow, like the game); but just after the green, the motionless test driver on the grid makes the field run at 5 m/s and the sum rises to 2.5 for ~10 s: with `cautions` this start would give a yellow (an artefact of the test, to check with a player who drives; at Brianza_JR the sum stays ≤ 0.26). The local yellow zones remain a port choice (2 s, 30 m / 300 m);
- pits queue: lateral weight of the gap keeping when approaching the place read as 0; floor of 5 m/s kept (the game has it too);
- ~~the caution queue still counts its laps at waypoint 0 of the AIW~~: corrected on 12 November in the afternoon (counting at the line, see "Flags");
- the player's physics: `FWCenter` and `EngineBrakingMap` corrected on 12 November (the user's agreement, checked in the exe);
- formation: an AI behind a motionless player pushes them at 5 m/s, like the real game (no going around);
- first lap: frequent pile-ups towards turn 3 at Barcelona (already the case before this work).

**AI: wear, damage, multi-line AIW, physical safety car (12 November 2026, afternoon).** See §11 "AI: ported blocks" (strategy, pack), "Flags" (cycle, queue, safety car) and "Dedicated AI physics". Notes: `spec_ia_pneus.md`, `spec_degats_ia.md`, `spec_safetycar.md`, `spec_peloton.md`, `spec_erreurs.md`.

Seen in Vita3K:
- Brianza_JR, `race drive log track=Brianza_JR laps=5 yellow aiwear aihit`: tyres of the AIs worn to 0.15 (grip 0.786), AI 0 hit (state 1, surplus 0.18); all come in on the next lap, ~25 s of stop, new tyres, AI 0 repaired (state 0, surplus 0.09). Yellow: 1 → 2 → 4 → 5 → 6 → 0; the safety car leaves `[AUX]` 1, leads on line 12 at Vf (27.6 m/s: the GDB's `FormationSpeedKPH` 100), single file in mode 21 line 9, its line crossings counted from sector 2 (1 then 2), 4 → 5 at N − 1 = 2, it leaves the head at the lane's entry (point 461, x = 1,849 m, expected L − 2v ≈ 1,846), green, end of the cycle 4 s later, parked on `[AUX]` 1;
- **Jacksonville500** (`race drive log track=Jacksonville500 laps=5 yellow form2`): multi-line (see "Pack"); rolling start behind the safety car that left from `[AUX]` 1 (`RollingStartLoc` = 1); yellow: 1 → 2 → 3 → 4, queue at Vf behind it, all the AIs come in at entry point 212 and stop at their place;
- Brianza_JR, `race drive log track=Brianza_JR laps=5 yellow form1 aihit`: formation then standing start (all the AIs on their cell between 101 and 108 s, lights at 135 s: the player's motionless car was pushed out of its cell by the AI arriving behind, as in the game, then 10 s without movement); yellow 1 → 2 → 4 → 5 → 6 → 0; the hit AI 0 comes in, is repaired (surplus 0.18 → 0.09), goes out again under yellow and takes the tail again.

Corrected on the way:
- **the player's car fallen under the track** at the rolling start (Jacksonville500, seen by the user; probably the same cause at Brianza_JR, where the car was brought in after 3 s): when creating the safety car during the race, `veh_for` (`ai.c`) loaded its vehicle's template into the live physical state, the player's, without putting it back: the player's car became this template, at the world's origin, without orientation (log: `pp=0.0/-1.23/0.0 up=0.00`, then −894 m in 14 s). The live state is now kept and put back. After: car on its cell 11 (`pp=-43.9/2.52/-3.3`, ground at 0.08 m, up axis 0.95 on the 18° banking). It was not `track.c` nor commit 2892ad4: the 371 meshes of Jacksonville are found (the non-existent `SearchPath=JACKSONVILLE\JACKSONVILLE_500\` serves no purpose, the MAS are in `JACKSONVILLE\`). Nothing else was falling: the "falling" car was the player's state itself;
- rolling start or lights frozen when the player leaves the car before the green: `start_update` ran only while driving; it also runs at the monitor (`race_idle`), the absent player no longer holds the start back;
- pit entry read in the AIW (`WP_PTRS`, third value): `track.c` gave Jacksonville's point 0 a branch (garage paths whose previous point is 0) and all the AIs, safety car included, took "the entry" at point 0 instead of 212. Checked by script on the 37 installed AIWs: only Jacksonville changes. `track.c` also reads this value since 12 November in the evening (see "Track: AIW read like the game" below);
- safety car: sector 1 kept at its exit under yellow (before: put back to 0, a safety car that went out after sector 2 believed itself a lap behind the queue, which ran at 4-10 m/s); end-of-service test only in a lane taken from the track; its lines come only from its own control;
- pit exit under yellow: gap to the safety car not brought back to ±L/2 (see "Caution queue");
- formation before a standing start: the approach to the cell is armed at the first physical crossing of the line, in the order of the sectors or not (with the counting at the line, an AI that started from a cell before the line was armed only on the next lap and set off for another lap).

Doubtful / not done:
- reference point X of states 2 and 3 of the cycle: the pit entry is a hypothesis;
- in the lane, the safety car runs at ~22 m/s, the lane's limit: the note says that it is not limited to Vp; to compare;
- a rear hit at Jacksonville between two AIs in the slipstream (see "Pack");
- ~~`track.c` reads the locked latitudes from `wp_pos`~~: corrected on 12 November in the evening ("Track: AIW read like the game" below); the smoothing's criterion remains the port's;
- the motionless test driver slowly slides on a banked cell (no brake): an artefact of the test;
- a car that went out of the pits again under yellow (without status 10) loses 1 at its next line crossing ("brought back by 1" of the note): its x moves a lap behind the safety car, the following law leaves it at 2·Vf and only the traffic holds it back (Brianza_JR, AI 0 between 20 and 46 m/s in the queue, without a hit). On 12 November (night), `sub_46A5C0` confirms the first part: at the crossing of a car without status 10, the +1 of the counter is given back. The rest (following law at 2·Vf) remains to compare;
- the player's car can be hit by the field coming back to its cell in formation (Brianza_JR, form1);
- season plan: no installed event has `PitWindow`, only Orchard Lake has `PitStopStrategies` (for drivers who are not installed); effect checked by `pitstrat=` ("Pits: crew, lane agent…").

**Track: AIW read like the game (12 November 2026, evening).** `track.c` read the AIW differently from the AI (`ai.c` reads its own keys since 12 November in the afternoon). Three defects corrected in `track.c` (§8 "Track"; notes `spec_safetycar.md` §2, §3.1, §3.5.2; landmarks `sub_41CFE0`, `sub_41FE10`, `sub_595920`, `sub_595A30`, `sub_4840F0`, `sub_4B8D70`, `sub_4B9E70`):
- **pits branch**: the game follows the link of `WP_PTRS` (3rd value) when the car has chosen this link's branch. `pit_to` is now this link, on a point of the loop, when it leads to another branch. Before, it was deduced from the previous point of the branch points: at Jacksonville500, point 0 received garage path 1249; over the 37 installed AIWs, it was the only difference. User: `ai_pits.c` (`lane_door`, `lane_entry`, `lead_park_wp`), which already filtered this point with its own reading;
- **inside and outside lines**: `wp_multipathlat` is counted from E; it was read from `wp_pos`. At Brianza_JR, the locked inside line of point 0 was offset by 3.99 m. The loading's smoothing no longer moves the locked lines. It follows `Auto Line Smooth` (bit 1: dry line, as before; bit 2: locked inside line only). The last pass, which recomputed the outside line from `wp_pos` with a floor at 0, is removed. The values are now those that `aiw_lines` (`ai.c`) computed, which replaced them with its own; checked equal within 0.1 mm at Brianza_JR and at Jacksonville500 on 12 November (night), `ai.c` now reads those of `track.c` directly (the double computation and the `WP_PTRS` filter of `lane_entry` are removed). The dry line is unchanged with the default value 1;
- **lap**: the game takes the AIW's `lap_length` (default 3 m before reading) as the track's length. It is used for the results' `<TrackLength>` (2,905.7 at Orchard Lake, its `lap_length`), for the Automap, for the white and chequered icons (L − 100 m), for the ±L reset and for the queue position. A car's distance in the lap is the `wp_score` of its waypoint plus its projection, reset by its timing sector. `track_lap_length()` is now `lap_length` (4,046.7 m at Jacksonville500, 2,418.1 at Brianza_JR) instead of the sum of the dry line (4,031.5; 2,423.6). `TrackPoint.along` is the point's `wp_score`: before, it was counted from point 0, which is 2,028 m from the line at Jacksonville500, 154 m before it at Brianza_JR and 115 m after it at Barcelona. Users: `race.c` (standings, gaps, local yellow, the HUD's `lap_dist` through `ai_progress_at`), `ai_laps.c` (`b->progress`, blue flag, the pack's window, `lap_dist` of the incidents, `lap_len` as a fallback) and `hud.c` (Automap, icons).

Also in `hud.c`: the keys of the aids (`Throttle Control`, `Shift Mode`, see "Driving HUD") and the condition of the white icon.

Seen in Vita3K (log, screenshots of the window):
- **Brianza_JR** (`race drive log laps=3 yellow`): lap 2,418.1 m (sum 2,423.7), a single branch from the loop, 381 → 460 (`lane_entry` = 381). Point 0: dry −3.99, inside −3.34, outside 1.16 from `wp_pos`, the note's values. The yellow goes 1 → 2 → 4 → 5 → 6 → 0. The safety car comes in at 381, takes the lane 465 → 556 and parks. Four AIs stop under yellow through 463-464. In the Automap, the leader's dot moves from the right to the left at the moment it crosses the line, and the queue stretches out as on the track;
- **Jacksonville500** (`race drive log laps=3 yellow form2`): lap 4,046.7 (sum 4,031.5); 105 points of the loop open onto a branch (212 towards the lane, 259-360 towards the grid cells, 396-397), point 0 none any more; `lane_entry` = 212. Point 0 not locked: inside 0.62, outside 5.12, i.e. the values that the file rewrites from E. At the rolling start, the safety car leaves the lane (944 → 1237), passes point 0 without entering it and comes in at 212 → 746. Under yellow (1 → 2 → 4 → 5 → 6 → 0), the 12 AIs all come in at 212 → 734-737, and the safety car comes in at 212 → 738.

**Done on 12 November (night): standings, distance in the lap and start** (see §11 "Flags", "Standings", and `spec_classement.md`). The standings, the gaps, the HUD's `lap_dist`, the local yellow, the Automap and the blue flag now take the game's distances (projection and reset by the timing sector) instead of the distance of the nearest waypoint; the sorting of the places is the exe's. Seen in Vita3K (log `ord=`, screenshots of the window; the profile's NSCRS series, the user drove at times):
- **Brianza_JR, standing start** (`race drive log laps=2`): all the cells are before the line (standings distance 0); before the green and up to the line, the grid's order (the player 12th, AI 11 13th); each car passes ahead of those that have not yet crossed it as soon as it crosses it, then the real order; sectors 0 → 1 (506 m) → 2 (1,555 m) → lap 1 at the line; finish classified by race time (1:59.363 to 2:16.284, the backmarkers `+1 Lap`), the retired player stays classified by their laps (`Engine`);
- **Brianza_JR, rolling start and yellow** (`laps=4 form2 yellow`): the grid's order during the formation; at the green, the cars that cross the line (lap opened) pass ahead of those that have not crossed it; queue in the order of crossing. This test showed the defect of the queue's counter (corrected, see "Caution queue");
- **Jacksonville500** (`laps=2`, rolling start of the NSCRS rFm, line 1.6 m from the zero of `wp_score`, 2 km from point 0): same findings; Automap: the pack just after the line, the player (not yet across) at 80 % of the stroke, POS 13/13;
- **Brianza_JR, formation then standing start, yellow** (`laps=4 form1 yellow`, final build): back on their cells before the line, the cars are in sector 2 (distance ≈ L); at the lights they move to sector 0, lap opened, distance 0 (`ai_lights`), and the grid's order holds up to the line; under yellow, the cars held back by the race to the line give back their +1 (`fl=0`), come in at the next crossing, and the queue stays on the same lap, in order, ~0.5 s apart (12 cars, states 1 → 2 → 3 → 4). The end of the cycle was not seen: the game's window was closed from outside during state 4 (the cycle 4 → 5 → 6 → 0 was seen in the previous `form2` test, the cycle's code unchanged).

**Cameras, monitor buttons, watched car (12 November 2026, evening).** From `spec_cameras.md` (§12 "Cameras", "Camera buttons of the monitor", §11 "Watched car").

Seen in Vita3K at Brianza_JR (word `camtest` of `autotest.txt`: 30 s after getting into the car, back to the monitor, then the buttons pressed one by one every 8 s; `camhold`: cockpit of the leading car, steering logged):
- the five buttons under the video bar of MONITORPAGE (side by side over the 415 px) and spread over the enlarged picture of CHAT_EXPANDED; frame of the current group, hover, tooltip; they answer the cursor and the touch;
- Driving: cockpit → TV cockpit → nosecam → cockpit; Onboard: ONBOARD001 … 007 then back to 001, ONBOARD004 looks backwards, ONBOARD006 forwards along the left side (vanishing point offset by ~175 px, which is what heading 0.22 gives); Swingman; Tracking: the 7 TrackingCams of Brianza_JR follow one another in the order of the lap (001 → 013 → 002 → 010 → 011 → 012 → 014) and aim at the car, zoom of the `Flags1=1` cameras; Spectator: first press = current camera frozen, then TRACKING012 → TRACKING014 … in the file's order, the file's orientation;
- steering wheel of the watched AI in the cockpit (`camhold`, screenshots every 0.5 s): straight on a straight, turned by about 25-30° clockwise in the straights of Brianza (command logged ≈ 0.2, i.e. 0.2 × 135°); the AI's needles and LEDs alive;
- full-resolution livery of the watched car (sponsors' text readable in a zoomed track camera); change of car: the new livery is loaded, the old one freed; back on one's own car: "hd paint freed: 6784 KiB";
- `Barcelona_GP.cam` had never been read (NUL in the header): corrected, not seen again in the game (test at Brianza_JR only).

Doubtful / not done:
- global factor of the far plane (`flt_9D5C34`): resolved on 12 November, it is `Auto Detail Framerate` (1 with the key at 0); 700 m for the AE86's cockpit is the real game's value;
- `LODMultiplier` 5 of the track cameras: the objects stay detailed 5 times further away; to watch on the console (frame rate at the monitor);
- spectator mode without a free view (mouse and Cam commands of the PC): a TrackingCam whose file `Orientation` looks at the roadside stays that way;
- direction of the heading of the `OrientationOffset` (positive towards the car's left) deduced from the convention of the track cameras, consistent with ONBOARD006 but not compared with the PC game;
- not ported: animation `CATSTEER` of the arms, the steering wheel's 400 m gate, rear look on the driving cameras at the monitor, settings of the swingman (Up/Down/Left/Right/Zoom/Reset and `PitchLimits`), automatic director, `Forced Driving View` (multiplayer), "Camera Change";
- the command "Spectator Cameras" was added to the list of the controls without a default button.

**Driving HUD, MFD, d-pad (12 November 2026, night).** The game's HUD replaces the texts of `drive_frame` (see §11 "Driving HUD" and `spec_hud.md`); the d-pad drives the MFD and the game's pit menu, the looks and the swingman move to the right stick (§13). Seen in Vita3K at Brianza_JR with the word `hudtest`. To check next: a full stop with the new menu (fuel, tyres, settings, timer), the long press on a real console, the flag icons, the readability on the Vita's screen.

**Menu settings (12 November 2026, end of the night).** See §11 "Menu settings" and `spec_reglages.md`.

Seen in Vita3K at Brianza_JR (words `race drive pittest seasontest track=Brianza_JR laps=3`, four tests):
- `seasontest`: the season "AE86 CLUB" is written into `AE86CLUB.cch` (full block, `GAMEOPT_fuel_mult=3`, `GAMEOPT_tire_mult=2` set on the page), read again at the next launch (`read fuel_mult=3 tire_mult=2`); in championship mode `settings_value("Fuel Consumption Multiplier")` returns 3 when `QUICK` is 1;
- `pittest` (20 s after the green, the player's car, 5 L, tyres worn to 0.9 / 0.75 / 0.6 / 0.45 and a bodywork damage, set on its place as if arrived through the lane): wear bars green / yellow / yellow / red on the vehicle status page; messages "Pitstop Requested", "Pit Speed Limit: 100 kph", "TIRES: 23 sec, Pit Timer: x.x" (or "DAMAGE: 57 sec" with the damage), "Go! Go! Go!" (a message of the port's own, removed on 16 November 2026); fuel 5 → 31 L (menu notch `31/12`), poured from 7 s on at the file's rate (~8 L/s); four new tyres (wear 1.000, green bars); with the damage, DAMAGE line "Repair All", bodywork repaired (no more damage, line back to N/A); duration 27.8 s (tyres) or 61.8 s (repair, 57 s); state "leaving" after "Go! Go! Go!", then "none" at the crossing of the exit when the car was driven out of the lane (the user drove during two of the tests; without a driver the car stays at its place). The entry into the lane itself is not driven by the test (set on the place).
- The fuel defect corrected by 257e00c (the recomputation of the setting put the garage's fuel back) is checked: 31 L after the stop.

Not checked on screen: the steering (φ, L(v)) and the rates on a real pad, the looks and the head while driving (read in the harness only), the criterion 0 / 3 and `Starting Pos` 0 in a race, `ConfigOverrides` (AE86CLUB: helmets, music; no installed series overrides `VehiclesDir`), the championship beyond the creation of the season.

**To settle: seen by the user on the real Vita (12 November 2026, night, build `e4809e6`).** Nothing is analysed yet. The leads below are not checked. Each point must be compared with the real game before being corrected.
1. **AI of another vehicle = the player's sound and characteristics.** The player changed series (OW, taking the rTrainer car), then started a Practice with AIs in different cars. All the AIs had the sound of the player's car and its characteristics: the F1 BMW, for example, did not move forward and sounded like the player's car. To check: each AI must load its own VEH, with its HDV, its engine, its tyres, its AI tables and its `[SOUND]`, instead of copying the player's. The change of series (current rFm, `Vehicle Filter`) between the menu and the session must also be checked.
   **Corrected on 12 November** (see §11 "Dedicated AI physics", "One physics per vehicle"). Seen in Vita3K at Brianza_JR, OW Challenge series, the player in the rTrainer: the BMW Sauber F1 (FBMW07, vehicle 1) and the FormulaIS (vehicle 2) are each loaded with their files (640 kg, top speed 88.8 and 84.2 m/s). The 12 AIs do their 3 laps in 2:05.7 to 2:09.0, without recovery or retirement, the BMWs above the FormulaIS (84 against 81 m/s on the straight). At the monitor, the leading car (BMW) is heard with its sounds (`FBMWEngine`). AE86 non-regression: 2 laps in 1:57.6 (1:57.7 before). Remains to be seen again on the real Vita.
2. **Textures and UVs of the AIs.** On some parts, an AI's texture appears as a checkerboard. To check: UV coordinates or mapping of the GMTs of the other cars, decoding of the reduced mip of the AI liveries (`dds_fit`, `livery_tex`) and fallback texture when a map is missing or does not decode.
   **Analysed and corrected on 12 November** (`spec_shared.md` §5, §8 and §11 "Mirror", mipmaps). No texture and no mesh is missing for the 380 installed VEHs (`shared_check.py`), the port has no checkerboard fallback texture, the UVs are the game's. Cause: the DXT textures have only their base level (vitaGL); the fine patterns that the cars repeat (carbon `CARBFBD.DDS` ×18 of the BMW Sauber, `CFIBER.DDS` ×12 of the Formula IS, grille and powder paint ×20-30 of the rTrainer, tyres) were sampled without mips, hence a checkerboard of dots as soon as the car is a little far away, therefore mostly on the AIs. The game draws everything with the file's mips. Fix: a DDS texture that a car repeats (UV ≥ 2) is sent in RGBA with its mips. Also corrected: the decoder of the livery's 256 mip treated the DXT3/DXT5 colour blocks as DXT1 when c0 ≤ c1 (black texels, 15 % of the blocks of `form_01.dds`) and did not decode DXT3; beyond 4 different opponent GENs, an AI was drawn with the player's mesh and its own livery (UVs of another car), there is now one model per opponent GEN (16 at most, allocated on demand); an opponent loads its GEN at the `Opponent Detail` level with `<DASHLOW>` and skips 3 − level mips, like the game.
   Seen in Vita3K at Brianza_JR, OW series, player in the rTrainer, AIs BMW Sauber (body 1) and Formula IS (body 2), `race drive camtest`: before (build installed with the old `spin.c`), the sides of the rear wing, the diffuser and the tyres of the BMW seen through the track camera show a checkerboard of dots; after, these surfaces are smooth. Player `car: 39 meshes 149 pieces 41 textures` and track `496/496 meshes, 157 tex` unchanged. To see again on the real Vita (memory: about 0.6 to 0.9 MiB more per opponent model, less the skipped mips).
3. **Performance.** The game runs well on the Vita, but it slows down as soon as there are a few AIs. It must be checked that the GPU is well used (vitaGL: sending of the vertices, draw calls per car, LOD and `LODMultiplier`, textures) and measured what the AI physics, the AI at 40 Hz and the sound cost, relative to the number of cars.
   **Measurement added on 12 November**: in a race, `log.txt` gets a `perf:` line every 5 s (on the console too), with the frames per second, the 60 Hz steps per frame, the time of the steps (physics and AI, plus the worst), of the drawing and of the screen swap (waiting for the GPU and the sync), and the number of AIs. Lead: the physics runs at a fixed 60 Hz. A late frame therefore replays several steps, AI included, up to 6 per frame, which can make the console run away. In Vita3K (PC), 12 AIs cost 1.3 ms per step, which says nothing about the Vita.
   **Measurements on the real Vita (12 November, afternoon).**
   - Test 1: OW, 9 AIs. The update time rises from 2.5 to 21 ms per frame as the AIs leave the garage, and the frame rate falls to 26–33 frames/s with 1.8 to 2.3 steps per frame. The drawing takes 10 to 20 ms of CPU, while the wait for the GPU stays around 0.2 ms: the GPU is not the limit.
   - Test 2: NSCRS at Orchard Lake, 9 AIs, with the `prof:` line (`prof.c`). In ms per frame, orders of magnitude:
     - the player's physics: 1.5 to 2.5 ms (about 1.5 ms per step);
     - AI: 3 to 8 ms, of which decisions 0.7 to 2.4 ms (speed planner about half, traffic negligible), AI physics 1.4 to 3.5 ms (about 0.13 ms per pass, 10 to 27 passes per frame) and the rest (saving and loading of state, contacts, laps) 1 to 2 ms;
     - offscreen views: **12 to 20 ms when the mirror is active**, 47 cars drawn per frame instead of 10;
     - main view: 4 to 9 ms (110 to 770 track batches, cars 1 to 3 ms);
     - HUD: 1.6 ms.
   - The drops to 28–38 frames/s coincide with the mirror: it makes the frame go to 1.6–2.2 steps per frame, then the replayed physics makes everything run away.
   - Priorities: the mirror (compare with what the game draws in the mirror and at what frequency), the replayed physics (limit the steps per frame), then the cost per pass of the AI physics, the player's physics and the HUD.
   **Ported on 12 November (evening), from the exe** (`spec_perf.md`). The user's rule: nothing of the port's own, we do like the game.
   - Mirror: redrawn **at every frame**, like the game; the port's "one frame out of three" is removed. `Rearview Cull` is applied: the `VisGroups` of each mesh, combined with those of its parents, are kept (`MeshReq.vis`, `Batch.vis`), and the mirror removes bit 32 from the execution mask. Horizontal field deduced from the target's ratio, ≈ 126° × 14°; `Rearview Width` is not used. LOD × 0.5 fixed, without f.
   - The port's "pace" reduction removed. It is replaced by `Auto Detail Framerate` (`track_detail_frame`, §2.5): f is 1 with the key at 0; otherwise it multiplies the `LODMultiplier` and the far plane of the main view, as well as the number of visible cars.
   - LOD: visible if LODIn·m < d ≤ LODOut·m. For the cars, it is computed **mesh by mesh**, from the centre of the mesh's sphere (`spin.c`). `Garage Detail` applies to an AI parked less than 2 m from its place.
   - Visible cars (§3.1, `select_visible`, `race.c`): `Max Visible Vehicles` (+ `Extra Visible Vehicles` in a track camera) × f, at least 6, with the game's selection beyond. No effect up to 20 cars.
   - Catching up: the game time follows the real time up to **0.5 s per frame** (0.1 s before).
   - Player integrated at **360 Hz** (six steps of 1/360 s per call of 1/60 s) instead of 600 Hz, with the user's agreement. The internal refinement of the game's step remains to be ported (`spec_integrateur.md`).
   - Without changing any result: rejection by bounding box of the ground, wall and line triangles (`TriGrid.box`, a margin that covers the tolerance of the tests), and rejection by sphere of the opponents in the contacts. Harnesses identical to the bit (`wall`, `aicap`, `hit`) before the move to 360 Hz.
   - Measurement: line `prof:` (`prof.c`) next to `perf:` in `log.txt`.
   - Not ported yet: `Max Framerate`, `Special FX`, `Shadow Updates`, `Sky Update Frames`. To measure on the Vita with this version.
4. **Lag when leaving the pits.** Strong stutter at the pit exit. Leads: loading of the AIs at that moment (meshes, textures, sounds) or their waking up (physics and AI that all start together).
5. **"Shared" files of the mods.** Check that the engine recognises the shared files properly, like the game (search paths, `SearchPath` and shared MAS of the rFm, of the VEHs and of the GDBs). Installing a mod can add new shared files, which must be found without changing anything in the port.
   **Ported on 12 November** from the exe (`spec_shared.md`, full rule in §8 "Finding the files of a scene"). The game has no implicit shared folder: each GEN or SCN has its window (`SearchPath` then `MASFile`, in order; folders before MAS; MAS relative to the game's folder then to the `SearchPath`), a VEH looks for its files up to `VehiclesDir`, the rFms declare none. Before, the port ignored the `SearchPath` of the GENs and looked for the MAS by going up from the VEH: a `MASFile` stored in a `Shared` folder declared by `SearchPath` was not found. Checked on the PC (`shared_check.py`): the 380 installed VEHs (AE86, F1 BMW, Formula IS, rF3, rTrainer, NSCRS, Panoz, Hammer, Howston, Rayzor, Rhez, Venom, ZR, safety cars) and the 37 SCNs all find their MAS, meshes and textures with the game's rule, and the same files as before; only `SearchPath=JACKSONVILLE\JACKSONVILLE_500\` (real folder `Jacksonville500`) is absent, ignored by the game too. The game's folder is the one that holds `Config.ini`, otherwise `GameData` (the Vita3K copy has no `Config.ini`). Remaining difference: the track does not share its textures with the cars (the game does).

**Additions of 12 November, afternoon: seen by the user on the real Vita, stock car series (NSCRS 2006).** Nothing is analysed yet.
6. **Textures and content of the stock cars' models.** On the Vita's screenshot (`ux0:picture/SCREENSHOT/gg/2026-11-12-144549.png`, monitor, Orchard Lake Speedway), the bodywork is covered with a mosaic of small copies of the livery, instead of a single livery laid on the car. The windows, the cabin and the wheels are normal. Leads: a GMT material with several texture stages or several UV sets (the livery on another UV set or another stage than a repeated pattern), a texture matrix, or the rule "UV ≥ 2 = repeated texture" of point 2 that would affect the livery. The user also reports more broadly elements "that we do not load correctly from the car's model". **The user's rule: nothing case by case.** We do not fix "the stock cars" nor a specific car or file: we port in full the way the game reads and draws a model (everything a GEN, a SCN and a GMT can describe: texture stages and blends, UV sets, matrices, instances, LOD, hidden parts, numbers, liveries), then we check that all the installed series display as in the game.
   **Analysed and ported on 13 November** (`spec_modeles_voiture.md`, see §11 "Loading the car models"). The reading of the NSC model is not at fault (meshes, material `WCCARBODY`, UVs in a single tile, livery file, rule "UV ≥ 2" not at fault). The NSC liveries (1024², 11 mips) are the only **DXT3** liveries seen on the console, sent compressed (UBC2) while the DXT5 liveries of the AE86 and of the BMW, sent the same way, are right. Fix, for every DXT3 texture and not for "the stock cars": decoded on the processor and sent in RGBA with its mips and the detail's mip skip (+4.3 MiB for the player's livery, +4.3 MiB for the watched car; opponents unchanged). Ported at the same time: `.DDS` first, uncompressed DDS, colour key of the stage, liveries (skin, `Misc\`, `TrackLivery`, `PitCrewLivery`, the profile's helmet, `ExtraN`, `ExtraNTexStage`, `pitbox`), keys of the GEN (`ShadowObject` of any mode, `Render` / `Visible`, `VisGroups`, `BACKFIRE`, LOD of the GMT and chain 1.0001, mesh cited twice: the NSC fenders were missing from 20 to 40 m), mips according to the game's flags, and the grey `TEMP` surface of the NSC bonnets and fenders, which no longer covers the livery (the game's "<" depth test). The GMT is read whole (all the stages, 4 UV sets) for the shaders' agent; the drawing remains that of the first stage. Seen in Vita3K (Brianza_JR, NSCRS): liveries right, nothing regresses, 60 frames/s. **To check on the console**: NSC of the player, of the AIs and at the monitor, Formula IS and Panoz ALMS (other DXT3 liveries); if the mosaic remains, the cause is not the DXT3 and work must resume at §7 of the spec.
7. **Physics to finish entirely.** With the stock cars, the driving is not at all like in the real game. The whole of the player's physics must be finished without forgetting anything, and the settings of a vehicle (HDV, engine, gearbox, TBC, PM, setups) interpreted exactly like the game. It is a complete work item, to be carried out section by section of the HDV against the exe, and to be checked with several series (AE86, rTrainer, F1, NSCRS, Panoz…), not only the AE86. **Progress:** phase 0 done on 12 November (evening): the files are read like the game, upgrades and per-track configuration included (see "Phase 0"). Phase 1, same evening: suspension corner by corner, brakes and engine, tyre, aerodynamics, transmission, aids, collisions. Phase 2, same night: the integrator (see "Phase 2: integrator"). Phase 4 on 13 November: annexes, without the weather. Phase 3 on 13 November (night): the multibody model (see "Phase 3: multibody"). The weather remains.
   **The user's clarification (12 November, evening):** "replicating the physics entirely" means **all the components**, not only the computation step: tyres (full TBC: curves, load, camber, temperature, pressure, wear, slip), suspension (PM geometry, springs, dampers, bump stops, bars, motion ratios), aerodynamics (wings, body, diffuser, ride height), engine (torque, engine braking, heat, turbo, fuel, failure), transmission (clutch, gearbox, differential, axle), brakes (torque, temperature, wear, bias), steering, aids, body, contacts, damage. Method: a complete inventory of the player's physics in the exe, with the keys of each file and what they do, compared with `physics.c`, then a porting component by component. The step of 1/360 s, already in place, is the first piece (`spec_integrateur.md`).
   **What `spec_integrateur.md` shows (12 November, evening).**
   - **The game:**
     - several rigid bodies (body, wheels) tied by suspension joints solved and stabilised (ω₀ = 288 s⁻¹);
     - each step of 1/360 s is integrated at the midpoint (RK2, two evaluations of the forces), with the angular momentum and the gyroscopic effect;
     - the step is done again shorter if the forces vary too much between the two evaluations;
     - the tyre's torque is explicit; only the couplings (brake that locks, clutch stuck, gearbox in gear) are implicit;
     - the inputs are read at every step, and the slow quantities (fuel, temperatures, wear, brakes) are updated at every step.
   - **The port:** a single body, in first-order semi-implicit Euler, with the rotation of the wheels implicit in the tyre's stiffness (an artificial damping proportional to the step, the probable cause of the 1 to 3 % difference at the start). The inputs are read at 60 Hz and the dampers' speed comes from a finite difference.
   - The move to 360 Hz of 12 November therefore settles only the rate. The multibody model and its integrator are to be ported with the rest.
   - Since phase 2 ("Phase 2: integrator"): midpoint, angular momentum, explicit rotation of the wheels, locks in the system, commands at every step, dampers' speed taken from the velocities; still a single body.
   - Since phase 3 ("Phase 3: multibody"): the bodies and the joints of the PM, solved like the game.
   **Full inventory (`spec_physique_inventaire.md`, 12 November, evening):** 22 groups of components, about 95 sub-components, about 570 keys read by the exe. The most serious differences:
   1. **Files misinterpreted before any computation.**
      - The `HDV=` lines of the upgrades are not merged: for the NSC, this removes the front wing, the tyres, the restricted engine, the brakes ×1.37 and the per-track setting.
      - The aero settings are taken at the notch and not at the value: the NSC's rear wing gives lift instead of downforce.
      - A repeated key keeps its first value instead of the last.
      - Four tyre curves at most, while the AE86 has six.
      - `MinSpeed` is 3 by default instead of 13.
   2. **No multibody model**: neither unsprung masses, nor a rigid axle, nor a Panhard, nor real motion ratios.
   3. **Wrong suspension rules**: bump stop without the ride height, `ApplySlowToFastDampers` added instead of copied, `CGRight` mirrored, toe doubled, no rebound stop.
   4. **A tyre different at its core**: combined slip, camber, curves, static anchor, rim, pneumatic trail. Ported on 12 November (evening), see "Phase 1: tyre"; the lens and the wheel body wait for phase 3.
   5. **Transmission**: clutch ramp instead of the `BaulkTorque` synchro, AI differential, fixed efficiency instead of `ClutchFriction`. Ported on 12 November (evening), see "Phase 1: transmission".

   Order of porting:
   - **phase 0**, faithful reading of the files (line reader, operators, merging of the upgrades and per-track configuration, values of the settings, TBC per corner, the game's defaults, rules of the garage);
   - **phase 1**, local laws (tyre, aero, engine, transmission, brakes, aids);
   - **phase 2**, midpoint integrator and locks;
   - **phase 3**, multibody (full PM, struts, axle, rack, tyre on the wheel body);
   - **phase 4**, annexes (engine life, slipstream, 4WD, geometric damage, rain).

### Uncertain (check on the Vita before "improving")

1. **FBO mirror**: the orientation of the mirror is not checked on the Vita. The dials and displays no longer go through an FBO.
2. **Rearview Cull**: resolved by `spec_perf.md` §1.7 (bit 32 removed in the mirror).
3. **AmbientTemp**: resolved by `spec_circuits.md` §2.3 (the session's `Weather` block, with a fallback); only the difference of `TrackTemp` remains that of the first value (see "Phase 1: brakes and engine").
4. UV convention of the FBO documented in `glview.h`: "row 0 at v = 0" — not proven on the console.

---

## 15. How to continue (procedure)

For **each** user request:

1. Read this manual + the `.h` of the module concerned.
2. If the rFactor behaviour is not already in section 11 (its three files of `docs/porting/`): **check** it
   - first in the files (`GameData`, PLR, cockpitinfo)
   - then telemetry if it is physics
   - then IDA (copy + script) for a discrete rule
3. Write the original code in `game`. Parameters = files.
4. If physics: `sim.exe wall` (and a telem script if you change consumption/heat/tyres).
5. `platforms/vita/build_vpk.ps1`. Report the new warnings.
6. Report (in English, like everything in the repository, `AGENTS.md`): cause, what rFactor does, what we did, what remains doubtful. **No** listing of decompilation.

### Next natural priorities (if the user does not specify)

1. Check on the Vita: dials (CPU composite), culling of the bodywork in cockpit view, and the mirror (still an FBO). Invert a direction only if the picture is wrong.
2. Check on the Vita the LCD display (word `lcdtest`, CPU path) and its cost in `prof:`.
2 bis. Check on the Vita the console fixes of the rendering's optimisation (list "To look at on the console" of this section): dials, showroom without noise, mirrors, `mem` lines; then decide on the split of newlib heap / vitaGL with the measured peak.
3. AI: long; do not start without a request. The pits/grid are ready to receive other cars.
4. Any new "such car / such mesh invisible": first an encrypted GMT or an unknown prim tag, not a hack by car name.

### Traps already paid for

- `v3_dist` (`vec3.h`) and `sim_dist3` (`simvec.h`) already return a norm: do not `sqrt` again.
- Data of a GXM texture: 16 bytes of alignment; `vglAlloc` promises only 8 (Vita3K does not check). Always read the return of the `sceGxmTextureInit*` before freeing the old block.
- A target read back just into memory (after `glFinish`) can stay empty on screen on the console: do not choose a rendering path on a read-back.
- Vita3K showed the mirrors right with a clamped target (`GL_CLAMP_TO_EDGE`) and UVs outside 0..1: it seems not to clamp the render targets; an addressing defect may be seen only on the console.
- Wheels: test whether the GMT is at the origin before applying a `.pm` offset.
- Spinner ≠ race GEN (the `BACKFIRE` of a spinner stays at its image 0).
- GMT UVs: do not flip V "because GL".
- Pit doors always collidable = broken garage spawn.
- `ShadowObject` displayed = caster in the garage.
- Whine on the engine's RPM = wrong in interior view.
- Doppler on an unstable `dt` = engine loop outside.
- Signature of `cockpit_bind`: pass `const CockpitIo *`, no longer a bare loader.
- `garage_all.py`: keep the `__name__` guard (otherwise it runs the probe).
- GMT: matrix at `0xF8`, prim record `0x84` (not 0x3C).

### Peek scripts (local, do not ship)

| Script | Use |
|---|---|
| `build/peek/gmtpeek.py` | Extract / list GMTs from a MAS |
| `build/peek/fontpeek.py` | Grid and advances of a BMP font |
| `build/peek/garage_probe.py` / `garage_all.py` | Solid triangles under GarPos |
| `build/peek/mas_extract.py` / `maslist.py` | Archives |
| `cars/gmtcrypt.py` | Research of the encryption (notes, not to copy into the runtime) |

---

## 16. API to know (entry point for new work)

- **Race**: `race_load` / `race_update` / `race_offscreen` / `race_draw` — `race.h`
- **Physics**: `phys_load` / `phys_step` / `phys_probe` — `physics.h` (comments: axes, damage, pits)
- **Track**: `track_load` / `track_occupy_pit` / `track_surface` / `track_set_mirror_lens` — `track.h`
- **Visual car**: `spin_sync` / `spin_set_vehicles_dir` / `spin_draw_car` / `spin_set_view` — `spin.h`; skin: `spin_set_skin` (current skin of the menu, imposed at the next loading), `spin_skin_refresh` (showroom without reloading); pit boxes: `spin_pitbox_tex` / `spin_player_pitbox_tex` → `track_set_pitbox`, `spin_pitbox_release` at unloading; catalogue and skins: `content_scan`, `content_skins` — `content.h`
- **Shaders**: `shader_level_pick` / `shader_resolve` (`RMat`) / `rvert_write` / `shader_frame` / `shader_bind` / `shader_modelview` / `shader_arrays` — `shaders.h`; mod shaders: `hlsl.h`; time of day: `track_set_time` — `track.h`
- **Weather**: `weather_state` (`WeatherState`: clouds, rain h, w_on, w_off, air, track, conditions, lateral table), `weather_clouds` / `weather_rain` / `weather_wet_on` / `weather_wet_off` / `weather_air` / `weather_track`, `weather_wet_at(d)`, `weather_day_hours` / `weather_day_seconds` (the single time of day) — `weather.h`; the physics gets it through `phys_set_weather` (`PhysWeather`) — `physics.h`
- **Models**: `gmt_parse` / `gmt_parse_full` (`GmtMaterial.stages`, `levels`, `GmtPrim.uv4`, `colors`, `bump`) — `gmt.h`; DDS: `image_dds_format` / `image_dds_level` / `image_dds_decode` — `image.h`
- **Cockpit**: `cockpit_parse` / `cockpit_bind` / `cockpit_update` / `cockpit_render` / `cockpit_mirror` — `cockpit.h`
- **Sound**: fill `SoundCarState` (above all `drive_rpm`, `inside`) + `sound_car_camera` — `sound.h`
- **Menus**: `nav_open` / `nav_back` / `nav_page` / `nav_game_mode` / `nav_widget_state` — `nav.h`; page handlers: `apps_button` (0 or −1), `apps_widget_state`, `apps_page_shown` — `apps.h`; text entry boxes: `textinput_text` / `textinput_set` — `textinput.h`

The comments in these `.h` are part of the contract. Keep them up to date if you change the behaviour.

---

## 17. What an assistant must not "improve" on its own

- Rewrite the physics "more stable" without telemetry / harness.
- Add a custom menu in place of the OSC.
- Convert the assets (reduce DDS outside the runtime, extract MAS into the VPK).
- Port the network, Bink, or an EXE wrapper.
- Copy a Hex-Rays snippet "just for this function".
- Commit / push / README.

If a user request contradicts the clean room, explain why and propose the observation + rewriting.
