<!-- manual-parts: begin -->
# rFactor Vita porting manual (rfvita), chapter 11, third part: the picture, the sound, the cockpit, the rules and the menus

A part of the manual `docs/PORTING.md`, whose first lines list its files. It holds the curved ground, the headlights, the shadows, the mods' shaders, the sound, the mirrors, the sky, the materials and textures, the cockpit's instruments, the AI's blocks, the flags, the race's rules, the pits, the language, the HUD, the menus, the championship and the physics' state. A reference to a heading of the manual leads to it in whichever file it is.

---

<!-- manual-parts: end -->

### Curved ground (the game's rule) (16 November 2026, `spec_sol_hat.md`)

**Finding** (left open by "Ground of the AI's wheels"): the port set the player and the AI on the flat triangles of the meshes. The game, for its part, builds its ground at loading (`htree.cpp`, the "HAT"): it cuts each triangle into four, smooths the heights, merges the pieces that agree and puts on each triangle a second-degree surface, lowered by the material's `Sink`. It keeps the result in `UserData\LOG\HAT\<track>.hat`.

**The game's rule** (`spec_sol_hat.md`, read in the copy `p2_1`; summary):
- **Triangles**: those of the `HATTarget` meshes, in the order of the **GMT's triangle list** (+0x17C, +0x180: the same triangles as the index lists, in another order), whose material has a `[FEEDBACK]` block with a non-zero `Dry` and whose normalised normal (P0 − P1) × (P2 − P1) has n_y ≥ 0.001. A material without a block has no ground. An edge longer than 150 m is cut in two.
- **Shared nodes**: vertices and edge midpoints, common to the triangles that have exactly the same x, z and height.
- **Smoothing** (twice: the scene's list, then the list cut into four): each node receives half the sum, for each neighbour along the edges, of the height at which the segment "neighbour before – neighbour after" passes above the line node–neighbour, weighted down to zero when the fold between the two sides reaches 0.15 rad; triangles of slope n_y ≥ 0.7 and of the same block only; sum bounded to **±2.5 cm**; no smoothing of a node of 1 or of more than 11 triangles. A midpoint ends halfway between the average of its two smoothed vertices and its own smoothed height.
- **Merging**: the four pieces of a triangle become the whole triangle again when their surfaces agree with its own within **0.5 mm** at the quarters of the edges and inside; two halves when only one edge is curved; otherwise they stay four. The heights at the quarters of the edges are then those of the surface of the whole triangle (the last triangle that writes has the last word).
- **Surface**: h = a·x² + b·z² + c·xz + d·x + e·z + f through the three vertices and the three midpoints (Gauss–Jordan without pivot choice); the plane of the three vertices if it misses one of the six points by more than 1 mm; **f − `Sink`**.
- **Flag**: the triangle overlaps another triangle of the ground (a vertex strictly inside the other shrunk by 1 mm, or two edges of the same rank that cross).
- **Query**: under (x, z), the surface nearest to y, none more than `reach` above; the previous triangle is kept without searching (unless it has the flag, for the form `sub_554130`).
- **The player's tyre** (`sub_56DD80`), from the wheel's centre + 0.1 m, zero reach: the 4 corners of the 3p mesh cell (the first tries the tyre's triangle, the 2nd and the 3rd that of the first, the 4th that of the 3rd), the 16 points of the lattice (each tries the triangle of the corner on its side), then the contact point (tries the triangle of point (1, 1)): its triangle becomes the tyre's and gives the material. Each cell of the lattice is cut by the diagonal that goes from its corner (column + 1, row) to its corner (column, row + 1), and twelve of the eighteen halves are tried only if the low point of the lens is close enough to them (six tests in x + z and x − z, thresholds 1.414·p and 2.414·p).

**What the port does now**:
- `hat.c` / `hat.h` (new, pure C, nothing of the machine): `hat_build` builds the ground with these rules, in double, in the order of the game's operations; `hat_query` answers (previous triangle, flag, the port's switched-off pit pieces); `hat_normal`; `hat_write` / `hat_read` for the cache. **The arc tangent of the smoothing** is that of the game's processor (x87: 64 bits, the first row in double, the difference rounded to 53 bits); an arc tangent in double departs from it by one bit from time to time and the surfaces amplify it, so `hat.c` computes it on about 80 bits (double + remainder, table of `tools/hat_atan_table.py`) and redoes these roundings: the same code on the Vita and the PC.
- `gmt.c`: the GMT's triangle list (`GmtMesh.tris`) for the game geometry.
- `track_gdb.c`: `ground_load`, **before** the scene's meshes (the heap is then at its emptiest): the ground comes from the port's cache (`<cache>/ground/<scene>.hat`, valid as long as the blocks of the TDF and the name, place, size and header of each `HATTarget` mesh have not changed: `ground_key`), otherwise the `HATTarget` meshes are read a first time for their triangles alone, the ground is built and kept. `track_surface` (the highest below y) and `track_ground` (`sub_554130`) answer on this ground; `track_ground_any` (`sub_5541F0`) and `track_ground_flagged` for the player's tyre; the grid `g_ground` keeps only the `CollTarget` triangles (the player's collision pass). The heights returned **contain `Sink`**; the normal is that of the surface.
- `physics_multibody.c`: `mb_probe` does the game's probes (corners, points, contact) with their previous triangles; each probe is kept with the triangle tried and the triangle found (the answer stays the game's: it is redone only if it could change); the cells of the lattice cut by the game's diagonal (the port took the other one) and the twelve conditional halves left aside like the game (the port tried all eighteen: these tests are not always conservative, `spec_sol_hat` §4.3); the second sphere of the lens kept also for a tyre wider than it is high (radius 2·h_w + 1; no installed tyre is in this case); the relief in the game's two forms; the wave number k = float of (1/L × 2π) computed in double, as the game keeps it, without a second floor (a block with `BumpAmp` without `BumpWavelen` does keep 0.1 m); `Sink` is no longer "read without use".
- The player's body points and front wing (`aero_heights`, `spec_aero_joueur` §2.3, §2.5): the game's query (from the point + 0.15 m, reach 0.35 m, the nearest surface, the previous triangle of each point tried first) instead of the highest under the point + 0.5 m; h = y − (relief + ground), in the game's order. No output of the harness changes.
- AI: the same query as before (`track_ground`), now on the curved surface, with its normal and the game's flag (the port only refused the switched-off pit pieces). Correction of "Ground of the AI's wheels": the AI's wheel does not add `Sink`, but the surface it reads contains it (the game subtracted it at the build); on a kerb of Brianza (`Sink` −0.014) its wheel is therefore indeed 1.4 cm higher than the mesh.
- Free objects (`objects.c`, unchanged): their "triangle + `Sink` + 2 cm" (`spec_circuits` §4.4) now comes back to the surface of the mesh + 2 cm, as in the game (the height returned already contains −`Sink`).
- Port choice `~Ground Planes` (`port.h`): 0 the game's ground, and a track whose ground does not find its memory does not load (PC); 2 the game's ground, and without memory to build it the scene's triangles as planes, said in the journal (Vita); 1 the planes (the port's ground from before, to compare).
- Test words (`autotest.txt`): `hatdump` writes `hatdump.bin` (triangles of the scene and built ground, without reading the cache) for `tools/hatcheck.py`; `groundplanes=N` gives `~Ground Planes` for the test (1: the planes, to compare).
- `rfpc`: no change (its CMake reads `cmake/sources.cmake`, where `hat.c` is added).

**Proof: identity to the byte with the game's files.** `python -I tools/hatcheck.py <hatdump.bin> <rFactor>\UserData\LOG\HAT\<track>.hat` (files written by the real game, only read), for the seven tracks whose file the game has written on this machine:

| Track | triangles of the scene | kept | ground | vertex heights equal to the bit | midpoint heights equal to the bit | equal flags |
|---|---|---|---|---|---|---|
| Brianza_JR | 23,583 | 23,511 | 32,531 | 97,593 / 97,593 | 97,593 / 97,593 | 32,531 (1,987 set) |
| Brianza_HistA | 28,550 | 28,478 | 40,755 | 122,265 / 122,265 | 122,265 / 122,265 | 40,755 (2,638) |
| Orchard_Lake_Oval | 25,986 | 19,273 | 28,889 | 86,667 / 86,667 | 86,667 / 86,667 | 28,889 (1,984) |
| Orchard_Lake_RC | 40,164 | 31,821 | 44,122 | 132,366 / 132,366 | 132,366 / 132,366 | 44,122 (5,785) |
| Lienz_24H | 42,679 | 42,122 | 107,208 | 321,624 / 321,624 | 321,624 / 321,624 | 107,208 (550) |
| Lienz_RHC | 68,783 | 67,422 | 160,157 | 480,471 / 480,471 | 480,471 / 480,471 | 160,157 (3,537) |
| Nuer_EuropeanGP | 26,273 | 25,902 | 46,684 | 140,052 / 140,052 | 140,052 / 140,052 | 46,684 (2,664) |

All the port's triangles are in the game's file and the other way round, with the same block number. Steps of the debugging, kept as a measure of what each rule weighs (Brianza_JR): with an arc tangent in double and the order of the primitives, 81 vertex heights and 352 midpoint heights differed (at most 1.9·10⁻⁹ m); the order of evaluation of the game's surface at the quarters of the edges: 114 midpoints (7·10⁻¹² m); the order of the GMT's triangle list: 65 + 76; the arc tangent of the x87: 0.

**What it changes on the track**:
- Vertices moved by the smoothing (Brianza_JR, gap to the mesh): up to ±2.5 cm; bulging edge midpoints (median 1 mm, 99 % below 11 mm, at most 31 mm, `spec_ia_pneus` §3.8). The normal varies inside a triangle instead of jumping at each edge.
- `Sink`: grass +0.014, gravel +0.017 (the ground is lower than the mesh), kerbs −0.014 (higher) at Brianza; the same orders in the nine installed TDFs.
- **Triangles without ground**: what the game does not keep is no longer a ground in the port (material without a block, `Dry` 0, face downwards): 72 triangles at Brianza_JR, 6,713 at Orchard_Lake_Oval, 34,940 out of 48,707 at Jacksonville500 (walls, fences and `HATTarget` scenery).
- Stacked surfaces: the player's tyre stays on the one it was on; the corner looks for the highest when the triangle has the flag.

**Harness.** The harness has no `track.c`: its `sim.c` supplies `track_surface` and `track_ground` (a plane). **`sim.c` has to gain two functions** (copy of the version tried: `ground2\simtest\sim.c`): `track_ground_any(x, y, z, up, tri, y_out, terrain)` (the plane, triangle 1, like `track_ground` without the normal) and `track_ground_flagged(tri)` (0). With them, against `refs_base` (57b98e9): 15 outputs identical (`aicap`, `aicap_nsc`, `aicap_rt`, `aistatic`, `drive`, `hit`, `hit3nsc`, `collide`, `collide_rt`, `tyre_ham`, `tyre_rt`, `trans_ham`, `aero_fb`, `weather`, `mbinfo_ham`), 17 changed up to noise (`wall`, `aibrake`, `aids_ham`, `aispin`, `aispin_ae`, `burst_ham`, the five `mbrest_*`, the three `mbtime_*`, `slow_rt`, `starter`, `tdrive_ham`). Three causes, separated by builds:
- **the probes alone** (previous triangles, probe of the contact point): with the old relief and the old diagonal, the 32 outputs are those of `refs_base` to the byte, except the count of the probes of `mbtime_*` (1.68 → 5.90 per evaluation: the probe of the contact point, which the game does at each evaluation and the port avoided);
- **the relief** (the harness's road has `BumpAmp` 0.001 m) in the game's form (two weighted terms then added) and with its wave number (one float bit of difference): 14 outputs of the player, then `aibrake`, `aispin`, `aispin_ae`; with `FLAT=1` (road without relief) `wall` stayed at this stage identical to the base (`0.184 m, 7 impacts, engine dead 0, final x -221.96 (wall -252.1)`);
- **the lattice's diagonal and the conditional halves**: on a plane the two cuttings describe the same surface, but the nearest point is computed on other triangles and rounds differently; `wall` with `FLAT=1` goes to `final x -222.58 (wall -252.6)`.
- **Sensitivity of the line**: the 20 s approach of `wall` (start with wheelspin) amplifies the slightest rounding: with the lattice's step multiplied by 1.0000002 (6·10⁻⁸ m), on a flat road, the wall goes from −252.1 to −253.3 and `final x` from −221.96 to −223.19. The positions of this line can therefore only be compared within 1 m; what can be compared: the height (0.183 to 0.184 m), the 7 impacts, the engine intact.
- **New reference line**: `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -221.43 (wall -251.4)` (before: 0.183 m, 7 impacts, engine dead 0, −222.42, wall at −252.4). The other changed outputs move at the fourth digit (`tdrive_ham`: 97.26 → 97.25 km/h at the end of the test; `aids_ham`: 72.1 → 72.2 m of stopping on one line; `slow_rt`: 85.285 → 85.286 km/h; `aispin`: 1 cm over 300 m).

**Tests** (windowless PC, copy of `rfpc` 9a02791 with this repository as a submodule, `race drive log … steps=1 nopad`, sound at 2 %; before = 57b98e9):

| Test | Before | After |
|---|---|---|
| Jacksonville500, NSCRS06, 40 AIs, `laps=8` | median lap 58 s, average of the best 57.20 s | 58 s, 57.15 s |
| Orchard_Lake_Oval, NSCRS06, 20 AIs, `laps=8` | 51 s, 50.10 s; 2 replacements (safety car, retirement garage) | 51 s, 50.15 s; the same |
| Brianza_JR, OWChallenge06, 20 AIs, `laps=5` | 55 s, 54.65 s | 55 s, 54.55 s |
| Brianza_JR, the profile's series (RallyWorld 4.0), 20 AIs, `laps=5` | 21 laps counted, median 56 s (15 retirements: known topic of this series) | 23 laps, 54 s (14 retirements) |
| Jacksonville500, four seeds (`seed=1` to 4): cars upside down (`crash-flip`) | 1, 4, 4, 5 | 9, 0, 1, 0 (a pile-up of seven cars on the last lap of seed 1) |

The lap times do not move; the races, chaotic, diverge from the first seconds (first difference at step 540 at Brianza_JR). The player driven by script (`fxdrive`) drives, brakes and slides on the curved ground without a jump or a fall.

**Step E**: `simlog` identical to the byte between `workers=0` and `workers=2` (Jacksonville500, 40 AIs, 8,159 lines up to step 11,940; Brianza_JR, OWChallenge06, 20 AIs and the player of `fxdrive`, 4,179 lines). `tools/simscan.py`: `track_ground_mt` and `track_surface_mt` write nothing (writes through a pointer only into their results), read `g_hat`, `g_ter_count`, `g_pit_on`. A session whose ground comes from the cache gives the same `simlog` as the one that built it.

**Cost.**
- Build (once per track, then the cache): PC 60 to 190 ms (Sardian_Heights to Nuer_EuropeanGP), Lienz_RHC 0.58 s; Vita3K, Brianza_JR: **505 ms**, then **17 ms** from the cache. **The console's program builds the same ground, to the bit**: the `hatdump.bin` written in Vita3K by the ARM build is identical byte for byte to the PC's (coefficients of the surfaces included), hence to the game's file. Memory during the build: Brianza_JR 13.4 MiB, Nuer_EuropeanGP 14.1 MiB, Lienz_24H 24.4 MiB, Lienz_RHC 38.2 MiB, taken before the scene's meshes (in Vita3K the heap then holds 37.9 MiB out of 128).
- Memory kept: 88 bytes per triangle of the ground and 20 per occupied cell: Brianza_JR 4.3 MiB (Vita3K, heap after the track's loading: 47.0 → 50.6 MiB), Nuer_EuropeanGP 6.1 MiB, Lienz_24H 14.0 MiB, Lienz_RHC 20.3 MiB. Cache file: the same size (Brianza_JR 4.4 MB).
- During the race (Vita3K, Brianza_JR, OWChallenge06, 12 AIs, `fxdrive`, medians of the `prof` blocks; base = the VPK of main from before this work): `prof phys` 0.53 → 0.49 and 0.54 ms per frame over two tests (tyres 0.12 → 0.13, ground 0.06 → 0.04); `prof track` 164 → 210 queries per frame but 1,831 → 170 to 200 triangles walked (the body points keep their previous triangle instead of searching), 0.070 → 0.070 to 0.075 ms. **No measurable extra cost during the race.** (Before the game's query at the body points: `prof phys` 0.57 ms, `prof track` 0.12 ms.)

**Open**:
- ~~Memory kept for the largest tracks~~: reduced by a quarter without changing an answer on 16 November 2026 (Lienz_RHC 20,512 → 14,846 KiB: shared vertices, boxes on 16 bits): "Cost of the simulation (work item 9)", point 2. It remains to be seen on the console (`track ground: … KiB kept`); the fallback `~Ground Planes` only comes into play if the build runs out of memory.
- The game's cache (`UserData/LOG/HAT`) is neither read nor written; the port has its own, with its own key (`ground_key`) instead of the game's dates and checksum: `Always Rebuild HAT` and the proof that the player sees the same ground, "Small systems of the game".
- Cases of the game not exercised by the seven files (edges longer than 150 m: Barcelona_GP 12 cuts, Montreal 45; triangles with merged vertices; a fit that fails): ported from the reading alone (`spec_sol_hat` §7).
- The positions are given to the queries as floats (the game: in double), like the rest of the port's physics.
- What remains of the AI's model around its ground search (undertray, compression in the air, radius, jacks): see "Ground of the AI's wheels".

### Headlights (the game's rule) (15 November 2026, `spec_phares.md`)

The user's request: "they come on, but not properly". The port put a textured quad flat under the car (`draw_projector` of `spin.c`), only for the player, and lit the glows separately. Everything is redone from the exe (copy `p1_pneu`); what follows is the game's rule as the port follows it, then its choices.

**What the game does** (detail and certainties: `docs/specs/spec_phares.md`):

- **State.** One "headlights" byte per car. Player: the `Headlights` command (edge, car in full physics) inverts it and removes from the HUD "Headlights Are Now Required" and the messages "Turn On Headlights: …". AI: at each update, on if the sun's brightness b < L = 0.94 − 0.9 r on a `HeadlightsRequired` track, or if the track is wet (w̄ > r); off if b > L + 0.03 and w̄ = 0; then off if the engine is stopped (revs 0) and the car is within 2 m of its place (garage, or grid cell). The threshold r is never written in the exe: 0. The safety car is an AI car: same rule.
- **Steward** (40 Hz, player in full physics): brightness < 0.5, headlights off, `HeadlightsRequired` track, car away from its place: if the game drives the car (throttle and brake that do not come from the player), it switches the headlights on itself; otherwise a 15 s counter (2 s given back at each new warning, kept for the whole session) with the two messages (only if Headlights has a key: its name is in the text), then **disqualification** "Driving In Dark Without Headlights".
- **Lights on the model.** Only the picture of the animated textures changes (the material keeps its light: emissive 1 on the installed glows): the first mesh named `HLGLO_DS` / `HLGLO_PS` (its `MeshFile`'s name, not the one in the GMT: "A GMT's mesh name: its MeshFile's, and the lamps' glows (the game's rule)") of the instances `HLIGHTDS` / `HLIGHTPS`, picture 1 with the headlights; `BLGLO_DS` / `BLGLO_PS` of `BLIGHTDS` / `BLIGHTPS`, picture 2 under braking (pedal > 0.025), otherwise 1 with the headlights (rear lights), otherwise 0; each pair is driven only if both its instances exist (as the GEN makes them, whatever their meshes: one whose only mesh is `Render=False` counts, SSTR's Porsche 997s' `HlightDS`; until 28 November 2026 the port counted the instances with a part drawn); a picture that the texture does not have changes nothing. `REVERSELIGHT` (the whole instance) in reverse, `RAINLIGHT` (blinks if the track is wet **or if the pit limiter is available and engaged**), `WARNINGLIGHT` never on in solo.
- **The beam.** The `HEADLIGHT` projector of the GEN (`Pos`, `Dir`, `Radius`, `Offset` 5,000, `LODOut` 10,000, `Blend`, `Texmap`, `Dyn`) is a camera whose apex is at `Offset` behind `Pos`: an almost parallel projection, square of half-width 1.3 R at the height of `Pos`, from 2.5 R behind `Pos` to 150 R in front. On when the headlights are shown and the car is on the track, by day as by night, for a car with both instances `HLIGHTDS` and `HLIGHTPS` (whatever their meshes); a car without one of them keeps its projector as its `Active=` left it: off for good with every installed GEN's `Active=False` (28 November 2026, spec_phares 6.1: `lights.c` `lights_car`, `LightsProjector.fixed`; RallyWorld 4.0's rallycross and hill climb cars, 3 SSTR cars). Its texture (`HEADLIGHT1.DDS` of `cmaps.mas`: narrow and bright at the bottom, wide at the top) is projected onto **the real geometry**: the track, and with `Headlights On Cars` and `Dyn=True` the cars and the moving objects, never the car that carries it. Pass after all the transparent objects of the view, without fog, depth tested without writing with the view's planes pushed back by +0.0008 / +0.01, as a screen (`InvDstColor, One`) of: projected texture × √max(0; N·l) (l towards the lamp) × the receiver's base map at its UV 0. Per view, `Max Headlights` beams at most (PLR, 256): that of the car being watched, then the nearest to the camera. Mirror: only with the driving cameras (nose, cockpit, TV cockpit) and the onboard ones. No dynamic light (omni, spot) is attached to the cars.
- **Settings.** `Max Headlights` (0 to 256, 256), `Headlights On Cars` (1); the DISPLAY preset sets them to 1 / 5 / 12 / 256 and 0 / 0 / 1 / 1.

**In the port**:

- `lights.c` / `lights.h` (new, common): the beams of a frame (`lights_frame_begin`, `lights_car`, filled by `race.c` while preparing the views: all the cars on the track, drawn or not), the pass of a view (`lights_view_pass`, called by `track_draw` after the transparent buckets): camera of the projector, visibility (`LODOut` × the view's multiplier, volume against the sides of the view), sorting and cap, planes of the volume, texture matrix in the eye's frame, receivers. `prof lights:` in `log.txt` (beams, receivers, triangles, time).
- Receivers: `track_project` (`track.c`) redraws the track's batches that the view draws and that the volume touches, **in pieces of 384 indices** (those that are in the volume and in the view), and the moving objects for a `Dyn` beam; `spin_project` (`spin_car.c`) redraws the car parts that the view has drawn (kept with their model-view during the view, `spin_receivers_begin` / `_end`), except those of the beam's car.
- Program: family `f.proj` of `GfxProgDesc` (`gfx.h`), parameters `GfxProjParams` / `gfx_prog_projector` (texture matrix, direction of the lamp, ambient alpha, alpha reference); one program per vertex layout of the receiver, made at loading by `shader_resolve` (`shader_proj_ready`), bound by `shader_proj_bind`; CG in `gfx_vitagl_prog.c`, GLSL in the Vulkan of `rfpc`. Blended receiver: the projection is blended by alpha (SRCALPHA, INVSRCALPHA); tested receiver: alpha test on its base map.
- `spin.c`: block `Projector=Headlight` (the first one only, the game's keys and defaults, size of the picture for the half texel), lights by mesh name in their instance, pairs, picture out of range, no more "lighting off" of the lights' own (`bright`), reversing light of the AIs (`spin_set_ghost_reverse`), `spin_body_projector`. The quad on the ground is removed.
- `race_stewards.c`: `headlights_command`, steward `dark_tick` (`lights:` lines in `log.txt`), rain light forced by the limiter, headlights of the AI in playback (those of the recording), switching off with the engine stopped at the place (`wfx_ai_force_off`), safety car; `weather_fx.c`: rule of the AI and of the safety car, `wfx_rain_light` with the forced light; `settings.c`: DISPLAY preset.
- Test words: `starttime=M` (start of the sessions at M minutes, night: `starttime=1320`), `shots=t1,t2,…` (picture of the screen as `shot_NN.tga` in the port's folder; Vita3K reads zeros, the PC the picture), `cmd=Headlights@t`.

**Port choices** (`port.h`):

- `~Max Beams` (Vita 4, PC 0): beams per view at most, below `Max Headlights`.
- `~No Beams On Cars` (Vita 1, PC 0): on the console, the beams light only the track. Reason measured in Vita3K (Brianza_JR, night, 12 RallyWorld 4.0 AIs on the grid): with the cars, 4.4 beams per frame redraw 2,089 parts, **3.3 million triangles** (each beam contains all the cars in front of it, within 100 m); without them, see the measurements below.
- `~Lit Instruments` (Vita 0.6, PC 0.6; 24 November 2026): while the headlights are on in the dark, the car's instruments are lit from behind ("Lit instruments with the headlights (port choice)"); the game lights them only by their materials.
- `~Lit Cockpit Pictures` (Vita 1, PC 1; 14 December 2026): a cockpit or steering wheel picture of several images and the animation mode 0, made as the head lamps' glows, shows its image 1 while the headlights are on ("Lit cockpit pictures with the headlights (port choice)"); the game switches the glows' images only, and shows no lamp from the cockpit.
- `~Beam Light` (Vita 0, PC 20000) and `~Beam In Air` (Vita 0, PC 1; 24 November 2026): each beam a light added to what it reaches, with a realistic fall from the car's own lamps, the projector's picture as its stencil, and the beams seen in the weather's mist ("Headlight beams as light (port choice)"); at 0 the game's projection above. Since 26 November 2026 each lamp at its own place, the stencil smoothed, and `~Beam Colour From The Mod` (Vita 1, PC 1): the mod's colour of its picture.

**Remaining differences** (known, noted):

- ~~The game makes the list of receivers of a beam again every 0.1033 s, mesh by mesh; the port tests its pieces of 384 indices at each frame against the volume of the moment~~: ported on 16 November 2026 (below); the Vita keeps the pieces, which became the choice `~Beam Pieces`.
- ~~Steward: "the game drives the car" taken as Autopit; condition "along its trajectory point"~~: fixed on 16 November 2026 (lateral test on the point's route, reach of the feelers + 0.1 m; automatic switching on for a car without the instances `HLIGHTDS` / `HLIGHTPS`, `spec_phares.md` §4).
- ~~Forced rain light of the AI in the lane; driver absent from the car~~: ported on 16 November 2026 ("Race rules, the player's steward and sessions", "Miscellaneous").
- ~~Addressing of the projected texture: clamped (its edges are black)~~: it is the game's, read again in the exe on 16 November 2026 (below).
- ~~The projected picture read as the file stores it, per car, the name as written first~~: the game's search, registry and creation since 27 November 2026 (below).
- Shaders `L2LightFlare*` of the mods' glows: drawn since 16 November 2026 ("Shaders of the mods: the game's registers…").

**Checked**:

- Harness: `wall` unchanged (`highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`), 32 outputs identical to `refs_base` (e54af45). The physics and the AI's passes are not touched.
- PC (copy of `rfpc` 22f2f7c + patch, Debug, validation): Brianza_JR at 22:00 (`starttime=1320`), 6 AIs, `cmd=Headlights@4`; pictures in cockpit view, TV cockpit, nose, swingman, track camera and mirror: the road and the grass lit in front of the car as a trapezium, the cars in front lit, their red rear lights, the headlights of the cars coming up in the mirror and the cockpit lit by them; by day (`starttime=840`) the beam can barely be seen (screen on a bright road). Validation 0 errors. On the grid: 12 beams per frame (view and mirror), 100,000 triangles of track and 1.8 million of cars redrawn (4 ms in Debug); during the race 2 to 8 beams, 0.3 to 1.7 ms. A first test showed the beam **behind** the car (transposed rotation), fixed.
- Steward (windowless PC, night, without pressing Headlights): nothing on the grid before the green (the car is at its place), warnings from the green (`lights: night without headlights: warnings (t 9.33 s…)`), disqualification 15.02 s later (`lights: Disqualified: Driving In Dark Without Headlights (t 24.35 s…)`).
- Vita3K (Brianza_JR, night, 12 RallyWorld 4.0 AIs, the profile's series; `nolight` in `vita3k.txt`: the lights are not judged there): nothing breaks, 8 projection programs made at loading (60 to 116 ms each the first time, then read from the cache). On the grid, beams on the cars (choice switched off): 9.5 fps, 3.3 million triangles of cars redrawn; with `~No Beams On Cars` 1 (the console's default): 33 fps on the grid, 4.4 to 5 beams per frame, 50,000 to 67,000 triangles of track, pass 1.0 to 1.4 ms (the emulator's CPU), 50 to 59 fps once the grid has left. GPU cost of the console not measured: to see on a real Vita with `prof lights:` (estimate from the 33 ms per million triangles measured on 14 November: about 2 ms for 60,000 triangles).

**Continuation of 27 November 2026: the projected picture's texture** (`spec_phares.md` §14, read to its end in the
`pits` decompilation: `sub_5E7FD0`, `sub_5D0B10`, `sub_5D0C90`, `sub_5D1B20`, `sub_5D77C0`, `sub_5D0FD0`, `sub_5D0A40`).

- **What the game does** (H). The projector's picture is a stage of its own: one level wanted, type 1, its key word 0,
  and the flag 0x80 (`sub_5D0C90`'s third argument): keyed. Its file is looked for as any stage's (`<name>.DDS`, then
  the name with its own extension, `.BMP` without one), through the textures' registry by base name: the first car of
  the scene that names a picture makes the texture every later one takes, nothing read again. One level: the detail's
  reduction never runs on it (it halves only while two levels or more remain), whatever `Texture Detail` or the car's
  detail. `Compressed Textures` makes a picture that is not DXT already DXT5 (32 bits) or DXT1 (24 bits) at its whole
  size; a DDS keeps its format and gives its first level. The keys of the flag 0x80 (a picture only): its opaque magenta
  and black texels made transparent black, which a blended receiver's pass (`SRCALPHA`, `INVSRCALPHA`) then leaves
  untouched instead of darkening.
- **What the installation holds**: every one of the 647 GENs with a projector finds a DDS. The ten that name
  `headlight1.tga` with a `HEADLIGHT1.TGA` in their own MAS (RallyWorld's Civic Mk4, Escort RS1600, Corolla, E190,
  Sierra RS500 and the Group A cars of `GrA8\tcl.MAS`) also have `STEX.MAS` in their window, whose `HEADLIGHT1.DDS` the
  game finds first: their TGA is never read. The installed copies of `HEADLIGHT1.DDS` differ (`cmaps.mas`'s DXT5,
  `stex.MAS`'s DXT3, `COCKPITWRC3.MAS`'s blue one of 6 levels): in a field, the first car loaded sets the picture of
  every car that names it (the game's rule; the port gives each car its own with `~Projector Per Car`, on both machines:
  "Headlight beams as light (port choice)"). No GMT material of the installation names a projector's picture (every GMT read): the
  registry shares them between projectors only.
- **The port before**: `upload_projector` tried the name as written first, then `.dds`, `.tga`, `.bmp`, read the file
  as stored (magenta keyed only) and made one texture per car: the ten GENs showed their TGA (the Civic Mk4's a 1,024 x
  1,024 warm yellow, the others a 512 x 512 white), and a car's picture was its own file even where the game gives the
  first car's.
- **Ported** (`spin_projectors.c` `upload_projector`, `projector_texture`, `ProjPic`): the search (`texture_files`, as the
  materials'), the registry (the scene's car models share the texture of a name, key `m:<name>#p`, with its size; with
  `~Beam Light` its stencil's copy and its lit texels' mean too, `m:<name>#ps`), and the creation: one level, the
  stage's keys (`image_stage_key` 0x80), `Compressed Textures`' DXT through the port's copy of D3DX's encoder
  (`glview_auto_dxt`, one level), no reduction. The log says it once per picture made (`lamps: the projector's picture
  HEADLIGHT1.DDS (512 x 512), as the game makes it: one level, keyed, in its file's DXT format`). The same on the Vita.
- **Checked** (27 November 2026; pictures outside the repository, `captures/lamps/`): RallyWorld's Civic Mk4 at
  Brianza_JR at 22:00, `~Beam Light` 0 (the game's projection), cockpit view: before, its warm yellow TGA of 1,024 x
  1,024 on the road; after, `HEADLIGHT1.DDS` of `cmaps.mas`, white, the shape the stock cars show; with `Compressed
  Textures` 0 the projector's picture is the same DDS (only the scene's other pictures change). The survey of every
  installed car (`feeltest`, 930 loads, 621 GENs by name): `HEADLIGHT1.DDS` 443, `LONGHEADLIGHT1.DDS` 159,
  `HEADLIGHT2.DDS` 9, `HEADLIGHT3.DDS` 9, `TRANSITSV3_HEADLIGHT1.DDS` 1, no TGA; the tinted beams of `~Beam Colour From
  The Mod` 20 GENs (the Civic Mk4 no longer).

### Shadows (the game's rule) (16 November 2026, `spec_ombres.md`)

The user's note (14 November): all the game's shadows were missing, on PC as on the Vita. The system was read again in the exe (copy `p1_pneu`, clean-room spec `docs/specs/spec_ombres.md`, certainties per point), then ported into the common code; what follows is the game's rule as the port follows it, then its choices.

**What the game does**:

- **Technique.** Each `ShadowCaster` or `ShadowObject` mesh (never drawn) has a map of its own: its silhouette (alpha 1, or the alpha of its base texture for the `TEXTURE` kind) seen from the sun by a camera placed at 5,000 m (square of half-side 1.3 R around the mesh's centre, planes from 5,000 − 2.5 R to 5,000 + 150 R), in a small texture of the size written on the line (32 to 2,048). The receivers (`ShadowReceiver=True`) are redrawn in black, alpha = coverage × strength, blending `SRCALPHA / INVSRCALPHA`, at the start of bucket 7 of the main view (never in the mirror), the scene's fog included. Neither shadow volume nor depth map.
- **Category.** It follows the instance: not moveable, **fixed** shadow; `Moveable=True`, **moving** shadow (read again on 16 November in `sub_5DFD30`). The word `DYNAMIC` only says that a fixed shadow also falls on the moving receivers with `Shadows` 4. `Shadows`: 0 nothing, 1 fixed, 2 moving, 3 both, 4 both and the moving receivers; the projectors and the moving receivers are made at loading, and the scene's bits are written again at each frame from the PLR (`sub_5C3C80`). A moving shadow never falls on a car.
- **Strength** = I × luminance(sun − ambient) (0.65 in broad daylight at Brianza); below the angle `ShadowMinSunAngle` of the GDB, I = |s| / sin(angle) and the direction stays at that angle; at night, vertical direction, and the shadows that have a blob only have the blob left. Ambient colour equal to the sun's: no shadow.
- **Update.** A moving map is redone at each frame where the shadow is seen; the fixed maps all at the first frame, then at the sun's signal (one frame out of `Sky Update Frames`), at most `Shadow Updates` per frame.
- **Visibility and receivers.** Range: `LODOut` of the mesh and `MaxShadowRange` of the SCN (350 m), each × the view's LOD multiplier; volume in the view. Fixed receivers triangle by triangle: turned towards the light within 5°, centre of the carrier on the side of its front face, sphere in the volume; moving receivers whole.
- **Cars.** The body's shadow mesh, with the parts merged into its map (one map per car); the fixed blob (5th value) projected along the car's vertical axis; in cockpit view, the shadow of one's own car only with `Shadows` ≥ 3; a torn-off part with `Shadows` ≥ 3 receives a shadow of its own (read again on 16 November: `sub_5D47C0` passes each shadow of the part to `sub_5D6450`, which removes it from the body's map and gives it a projector).
- **`Shadow Blur`**: 5 reads in a cross (± 1 texel) for a map at most of a threshold size (1,024; 128, 256 or 512 with the cache according to `Texture Detail`), chosen from the size of the map obtained. **`Shadow Cache`**: the moving maps come from a pool of 4 levels by distance to the camera; a level larger than the file's size is skipped (read again in `sub_5D63B0`): with `Texture Detail` 2 or 3, the 32 cones and panels `ShadowCaster=(Static, Solid, 32, 32)` of Brianza_JR have no shadow.
- **Showroom**: a scene of its own, all the shadows and the blur whatever the PLR, the car on the ground `shwfloor.gmt`.
- **The receivers' lists** (26 November 2026, `spec_ombres.md` §1.3, §2.4, §6.2, read again in `sub_5D66C0`,
  `sub_5D6610`, `sub_5E7A60` / `sub_5E7BD0`; `spin_meshes.c` `receivers_by_top`): the scene lists only its top instances (a
  SCN's own, a GEN's `SLOT<ID>`), each with its own receiving meshes and those of its children; a child instance's
  receiving mesh is reached only when its parent is a top instance with a receiving mesh of its own, a mesh deeper down
  never. So a car whose body does not receive receives on none of its parts. The user's report of 26 November 2026
  (the Panoz Esperante GT's bumpers, skirts and mirrors darker in the showroom than on a track) and his captures of the
  real game's showroom (the Esperante's bumpers and the RallyWorld Touareg's bonnet the body's own colour): the port
  projected the car's map on every part its spinner GEN writes `ShadowReceiver=True` (at the showroom's strength 0.76:
  such a part kept 24 % of its light), as the earlier reading said (the Hammer's roll cage). 129 of the 133 installed
  spinner GENs that mark parts so have a body that does not receive: none of those parts takes the car's shadow now; the
  four whose body receives (RallyWorld's F3000, CLIOV6HC, Samur, Scirocco) keep it on the body and its children's
  receiving parts. The floor keeps the car's shadow (a top instance of the room's scene with a receiving mesh of its own).
  In a race, the same rule for the cars as receivers of the `DYNAMIC` fixed shadows at `Shadows` 4 (28 race GENs have
  receiving meshes so left out: under a body that does not receive, or a caliper inside a tyre's instance); the installed
  SCNs have no receiving mesh below a top instance (the track's reader keeps every one). Pictures kept outside the
  repository, `captures/cockpit_rain_showroom/fix/`.

- **A shadow mesh not drawn** (27 November 2026, `spec_ombres.md` §1.1; the user's picture of the real game's showroom: RallyWorld's Touareg RAID with its shadow under it, where the port gave it none): the reader makes the projector of a `ShadowCaster` or a `ShadowObject` without looking at the mesh's `Render=` / `Visible=` flag or its instance's `Render=`, and the map is drawn from the projector's mesh whatever them (`sub_5DFD30`, `sub_5D5400`, `sub_6021B0`). The port read a model's `Render=False` caster for its feelers only: a GEN that writes its car's shadow as a `Render=False ShadowCaster` (617 RallyWorld spinner GENs and the NSC's: the showroom; 30 RallyWorld race GENs: the track) gave the car no body shadow; a `Render=False ShadowObject` of the race's top instance (620 race GENs, the rF3's) already had it, through the feelers' path. Now `spin_gen.c` `parse_gen` keeps any such mesh whose shadow is made (the showroom has them all, a race follows `Shadows`) apart for its map alone (`shadow_mesh_add`, never drawn), a `ShadowCaster` as a `ShadowObject`; the showroom's `COCKPIT` and `MIRROR` instances, switched off there, neither draw nor cast. Checks (PC, window 1,280 × 720, before = main fe466f8): the showroom (`log nopad rfm=RALLYWORLD4.rfm veh=Touareg_01.veh page=MAIN+MENU spinyaw=160 menushots=250,400`): the Touareg's shadow under it, 21,612 pixels darker around the car, none before; a race with the game's shadows only (`~Dynamic Shadows=0`, `race drive log track=Brianza_JR rfm=RALLYWORLD4.rfm veh=135i_01.veh opponents=0 camfixnow camfix=3`): the 135i's moving map drawn (`prof shadows: ... 1.00 moving/frame`, 0.00 before) and its shadow beside it; the Touareg and the Mazda 2 in a race: one moving map before and after (their `ShadowObject`). Pictures kept outside the repository (`captures/realgame_1127_port`).

**In the port**:

- `shadows.c` / `shadows.h` (new, common): the scene's shadows (fixed and moving of the track), those of the frame's cars (`shadows_car`), the maps (cells of render targets of `gfx.h`), the sun's camera, the cache and the blur's threshold, the budget and the signal (`display.c`), the frame's strength and direction, the choice of the cast shadows (`collect_picks`) and the pass of the main view (`shadows_view_pass`, called by `track_draw` before bucket 7); the showroom (`shadows_room_*`).
- `track_build.c`: keys of the SCN's `MeshFile` lines (category by `Moveable`, mode, kind, size, blob, removal of a `ShadowObject` without a shadow), shadow meshes kept apart (`caster_add`), fixed and moving receiver batches, receivers of a shadow in pieces of 384 indices in the volume and in the view (`track_shadow_receive`), `MaxShadowRange`, environment of the sun.
- `spin_car.c`: keys of the GEN, `ShadowObject` meshes kept apart, parts merged into the body's map (only the shown level of detail casts), blob, receivers of the cars (`spin_shadow_receive`), showroom (map and pass), torn-off parts of all the cars with their shadow (`spin_piece_shadow`, `spin_shadow_draw_piece`, at the pose of their object).
- `race.c`: the cars of the frame and the cockpit rule, the maps before the frame (after the mirror) or just before the view (monitor), the torn-off parts.
- `gfx.h`: program of the family `GfxProgFeat.shadow` (1 the map, 2 the map and the blob) and `blur`, block `GfxShadowParams` / `gfx_prog_shadow`, `gfx_target_basic_flipped`; CG in `gfx_vitagl_prog.c`, GLSL in `rfpc` (`vk_prog.c`). `shaders.c`: four programs at most (blob or not, blur or not), made at loading.
- Tests of the fixed receivers: per pixel on the triangle's plane (normal drawn from the derivatives of the position). Tests 2 and 3 of the game are constant over a triangle: same result. Test 1 (the triangle's sphere against the near and far planes) is done per pixel (between −2.5 R and 150 R along the light): it only cuts points outside the silhouette (a point upstream of the centre by more than 2.5 R has coverage only on the sun's side of the carrier, which test 3 already removes).
- `prof shadows:` in `log.txt`: fixed maps redone (the game's rule) and moving ones per frame, maps drawn, time of the update, cast shadows, receivers of the track and of the cars (batches, triangles), time of the pass, memory of the pages, settings and port choices.
- Tool `~Shadow Debug` (`rfvita_options.ini`, or the word `shadowdebug=N`), values to add up: 1 tests of the fixed receivers cut, 2 whole volume covered (without a map), 4 full strength, 8 pages of maps on the screen, 16 journal of the projection, 32 reads not held to the cell, 64 map read upside down.
- Test words (without writing the profile or the options): `shadows=N`, `shadowblur=N`, `shadowcache=N`, `shadowdebug=N`, `maxshadows=N`, `shadowmapmax=N`, `noshadowcars=N`, `shadowpool=N`.

**Port choices** (`port.h`, Vita / PC):

- `~Shadow Map Max Size` (128 / 0): side of the maps capped at 128 texels (a map is an RGBA target: 64 KiB at 128, 1 MiB at 512).
- `~Max Shadows` (12 / 0): cast shadows per frame at most, the nearest to the camera, in the game's order. Brianza_JR, 6 AIs, `Shadows` 3, in Vita3K: 24 shadows (the test cap) redrew 117,000 triangles of track per frame, 12 redraw 54,000 to 67,000, the budget of the beams (`~Max Beams`, about 2 ms of the console's GPU from the 33 ms per million triangles measured on 14 November).
- `~No Shadows On Cars` (1 / 0): with `Shadows` 4, the fixed `DYNAMIC` shadows fall on the moving receivers of the track but not on the cars: in Vita3K, 1.68 million triangles of cars redrawn per frame on the grid, 130,000 to 590,000 during the race.
- `~Shadow Maps Each Frame` (1 / 0): no map kept from one frame to the next; each cast shadow has its map drawn in the frame (a fixed one with the sun of its last update: the game's picture), in a row of one page (2,048 × 128: 16 maps of 128), each map centred on the height of the page, the page bound once. Measured in Vita3K: vitaGL's fixed pipeline (the maps' program) flips the rows of a target and not its scissor: a page of 8 rows showed nothing, a page of 5 rows only its middle row; a centred cell is drawn whole, and read upside down (`gfx_target_basic_flipped`). Memory: 1 MiB, against 4.3 MiB of maps kept for all the shadows of Brianza_JR.

**Remaining differences** (known, noted):

- The receivers of a shadow are redone at each frame (the game: every 0.04 s, and for a fixed shadow when its map is redone): same picture, a fast car may lose an edge of shadow for 0.04 s in the game, not in the port.
- Near and far test per pixel (see above).
- Torn-off parts: since 16 November 2026 ("Detached parts and objects (the game's rule)"), those of all the cars, at the pose of their free object; the shadow of its own is decided when the part goes (`Shadows` ≥ 3), like the projector that the game gives it then.
- Medium points of the spec (§11) followed as they are: clearing of the map to (0, 0, 0, 0), back faces culled during the pass, fog on, signs of the blob's axes.

**Checked**:

- Harness: `wall` unchanged (`highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -221.43 (wall -251.4)`), 32 outputs identical to `refs_base` (f9404b3).
- PC (copy of `rfpc` 5cbd845 + patch): hours 09:00 to 22:00, `Shadows` 0 to 4, night (blob only), cockpit, showroom; `Shadow Blur` 0/1 and `Shadow Cache` 0/1 in close-up at 17:00 (the blur softens the edge; near the camera the cache gives the same map of 512, identical picture; without the cache 17.2 moving maps per frame instead of 7: the cones have their own); `~Shadow Maps Each Frame` 1 on PC: the same picture as the kept maps (up to the pixels of the frame counter). Debug build, validation layer: 0 errors, 0 warnings (race at `Shadows` 4 with the showroom at the start, and race with the Vita's choices). Cost in Release: pass 0.1 to 0.2 ms per frame (`Shadows` 3); in Debug at `Shadows` 4, 3.5 to 4.2 ms (165,000 to 206,000 triangles of cars).
- Vita3K (Brianza_JR at 17:00, 6 RallyWorld 4.0 AIs, the profile's series): CG programs compiled (with blob, with blur), the shadows of the track and of the cars in their place in TV cockpit view, swingman and track camera; showroom and monitor (target changed in the middle of the frame) intact; 57 to 60 fps when the host had no other test running. With the Vita's choices: 12 shadows per frame, 54,000 to 67,000 triangles of track, update 0.4 to 1.2 ms and pass 0.7 to 1.4 ms (the emulator's processor), one page of 1 MiB. Without the upside-down read, the maps were drawn properly (pages on the screen with `~Shadow Debug` 8) but no shadow appeared on the ground. GPU cost of the console not measured: to see on a real Vita with `prof shadows:`; if the shadows appeared there on the other side of the objects, `shadowdebug=64` would tell.

**Continuation of 16 November 2026: the game's receiver lists, the addressing of the projected texture** (`spec_phares.md` §6.4, §6.5, read again in the copy `p2_4`).

- **What the game does** (H). Each projector keeps its list of receivers: the instances whose sphere touches its volume (the fixed ones, and the moving ones with `Headlights On Cars` and `Dyn`), and of each the meshes whose sphere touches it, with all their material groups. A stopwatch on the machine's clock, per projector, is reset at each remake; the list is remade, in the pass of a view that draws the projector, only if it has gone past 0.1033 s. In between, the list stays and only the texture follows the car. The list is drawn whole in each view (the GPU clips). The projected texture is read **clamped** in both directions and **without filtering between levels**; the receiver's base map keeps its addressing, its mip mode and its bias.
- **Ported** (`lights.c`, `track.c`, `spin.c`):
  - `lights_view_pass` keeps the stopwatch of each beam (`thread_now_us`, 103,300 µs): `LightsBeam.refresh` when its lists are to be remade, `epoch` (the count of its remakes) and `rplane` (its volume at the last remake).
  - Track: each mesh of the fixed scene keeps its sphere (`RecvMesh`, around the centre of its box: the game's is not read) and each primitive the run of indices it gave to a batch (`RecvRange`, followed through the merging of the small batches, stored per batch at loading). `beam_lists_make` tests all the spheres (and those of the moving objects) against the volume at the remake; `track_project` draws, from the batches that the view draws, the whole runs of the meshes of the list, grouped when they follow each other.
  - Cars (`spin_project`, `receiver_listed`): a mesh's answer is taken at the beam's remake (or, for a mesh drawn for the first time later in the interval, against the volume of the remake, `lights_sphere_out_then`) and kept until the next one (table per beam, car and mesh, 8,192 places, emptied when it fills up).
  - The projected texture was already made at one level and clamped (`upload_projector`, `glview_upload_encoded` without repetition): conforming, nothing to change.
- **Port choice `~Beam Pieces`** (Vita 1, PC 0): on the console, the receivers of the track stay the pieces of 384 indices that the volume and the view touch at each frame (the earlier code, `project_pieces`), without spheres or kept lists. Test of the game's lists reduced to the pieces, in Vita3K (Nürburgring GP, night, 2 to 3 beams): the same triangles (35,000 against 33,000 to 36,000) but twice as many draws (274 against 143, 301 against 168: the runs of the meshes cut those of the pieces) and a pass of 1.09 to 1.19 ms against 0.66 to 0.73 ms; set aside. With the choice, the console does not change: 143 draws, 32,645 triangles, 0.63 ms; 168 draws, 36,399 triangles, 0.74 ms (the same numbers as before this work). What the console therefore does not do like the game: the list can be up to 0.1 s late in the game on what enters the volume, not on the console; a mesh of the game that crosses the near or far end of the volume is lit beyond it, within the beam's square, not on the console.
- **Checked.** PC (copy of `rfpc`, sound at 2 %, window of 1,280 × 720): Nürburgring GP at night, session paused, track camera: 0 pixels of difference with the build from before (frame counter apart); `prof lights: 2.61 beams/frame, their lists made again 0.11 times/frame` at 165 frames per second (two projectors, each remade 9.7 times per second: the game's rate), receivers of the track 207 draws, 63,782 triangles (whole meshes; 23,000 to 24,000 in pieces before), pass 0.14 ms; Brianza_JR at night while driving (`fxdrive`): beam on the road and on the cars in front. Harness: `wall` line and 32 outputs identical to `refs_base`.
- ~~**Remaining**: the sphere of a mesh as the game computes it (M); the meshes of an instance with the flag 0x20000, which the game sets aside from the lists, are not recognised by the port (meaning of the flag not read).~~ Closed on 16 November 2026 (work item 7, copy `p2_2`): a mesh's sphere is that of its file (radius at byte 8, centre at 0xCC: the vertex farthest from this centre), put in the world by the instance's pose, that of the omni lights (`spec_eclairage` §2.1); the port takes it for the receivers of the track (`RecvMesh`, the box only for a file without a sphere) and of the cars (`spin.c`, + 0.5 m for a wheel or a steering wheel, which turn in place). The flag 0x20000 of an instance is its "off" state (neither it nor its children walked, `spec_modeles_voiture` §3.8.2; `sub_5D3620` does not set it down again, `sub_5E7930` does not put it in the lists): an instance that is off is not drawn by the port, so its meshes are never receivers, as in the game. Measurement (PC, Jacksonville and Brianza at night): see "Animated objects…".

### Rendering differences of the Vita (16 November 2026)

Everything in which the console's picture differs from the game's is a line of the table `port.h` (Vita column; the PC has 0 everywhere and draws like the game). The choices with a key are changed in `rfvita_options.ini`; those **without a key** are the only path of the vitaGL implementation: they are named and written in the `port choices` line of `log.txt`, not adjustable. Five are new (they were sentences of this manual and of the code of `gfx_vitagl.c`).

| What the console draws differently | Line | Why | What it changes in the picture |
|---|---|---|---|
| Reflections: the cube map read as its longitude / latitude map (2w × w, DXT1), by the reflected direction | `PORT_VITA_CUBE_LATLONG` (without a key, new) | vitaGL's cube textures corrupted its tables (Vita3K, 13 November) | the seams of the faces disappear; finer texels at the poles, larger at the equator; DXT1 recompression of the DXT5 cubes |
| Specular, bump and detail maps that are not DXT1 / DXT5 in their file: compressed at loading (DXT1 opaque, DXT5 otherwise), one level | `PORT_VITA_STAGE_MAPS_DXT` (without a key, new) | GPU memory (one byte per texel instead of four) | DXT blocks on maps that the game keeps uncompressed; no levels for them |
| Base maps in RGBA8 (TGA, BMP, uncompressed DDS, decoded DXT2 / DXT3): levels remade by halves, always blended, only in powers of two | `PORT_VITA_RGBA_MIPS` (without a key, new) | DXT3 sent compressed gave a mosaic on the console; vitaGL makes the levels of an RGBA texture itself | levels of a 2 × 2 box instead of those of the file; "Bilinear" still blends two levels there |
| Anisotropic `Texture Filter` (×2 to ×16) read as "Trilinear" | `PORT_VITA_NO_ANISOTROPY` (without a key, new) | the SGX has no anisotropic filter: **impossible** on this machine | grazing ground blurrier in the distance |
| `FSAA` not applied | `PORT_VITA_NO_FSAA` (without a key, new) | fill rate of the console at 960 × 544 | jagged edges |
| Three maps at most per program (the bump, then the specular map, then the detail are dropped) | `~Program Max Maps` 3 | vitaGL: a fourth map corrupts its tables and slows every draw | bodies without bump |
| Large textures of the cars capped, opponents' liveries reduced, levels added when GPU memory runs short | `~Texture Max Size` 1024, `~Opponent Livery Size` 256, `~GPU Memory Budget` 1 | GPU memory | less fine textures |
| Mirror target divided down to 1,024 wide | `~Rearview Target Limit` 1024 | GPU | less fine mirror on a cockpit with a `MIRROR` map of 2,048 |
| Dials and displays composed by the CPU, backgrounds capped | `~Cockpit Faces CPU` 1, `~Cockpit Face Max Size` 512 | the GPU's 2D targets did not come out right on the console | less fine dial backgrounds |
| Normals, tangents and binormals in bytes | `~Packed Vertices` 1 | vertex memory | direction rounded to 1/127 |
| Headlights: 4 beams per view, the track only, by pieces | `~Max Beams` 4, `~No Beams On Cars` 1, `~Beam Pieces` 1 | triangles redrawn per beam | "Headlights (the game's rule)" |
| Depth of a mod's pixel shader given at the vertices | `~Mod Depth Per Vertex` 1 | the SGX writes no depth from a pixel program: **impossible** otherwise | "Shaders of the mods: the game's registers…" |

Do not change the picture (they only say what is not sent because not seen): `~Occlusion Culling`, `~Occlusion Parts`, the pieces of the batches out of view, `~Load Pauses`. The rest of the table (`port.h`) concerns the controls, the menus, the simulation and the program's memory.

What is **like the game** on the console and so has no line: the stored levels of DXT1 / DXT5 and their filter ("Bilinear" the nearest level, "Trilinear" two levels), the detail skip (`Texture Detail`, `Player Detail`, `Opponent Detail`), the repeat addressing of the material maps, the render states, the order buckets, the linear per-vertex fog, the light block of the materials.

### Shaders of the mods: the game's registers, Direct3D's alpha test and fog, LightFlare glows (16 November 2026, `spec_shaders.md` §13)

The HLSL shaders of a mod (`GameData\Shared\LIGHTFLARE.GFX`, and RallyWorld's seven in `Shared\RW`) were compiled on PC but **drawn with the wrong registers**, and refused by the console's compiler. 1,512 installed glow meshes (`HLGLO_*`, `BLGLO_*` of almost all of RallyWorld's cars, AE86) carry `L2LightFlare` or `L2LightFlareHeadlights`: their halos appeared on no machine. What the game puts in each register, the composition of a material's light colours and its fog were read in the exe (copy `p2_4`) and written in `spec_shaders.md` §13 before being ported.

**What the game does** (spec §13, certainties there):

- **Vertex registers.** c0-c3: world × view × projection of the object (the shaders give the screen position by c0 alone); c4-c7: the world; c8: minus the eye position (w 0); c9: (1 / (FogOut − FogIn), FogOut / (FogOut − FogIn), 0, 0); c11: 0 outside the shadows; c12-c15: the material's light block (ambient, diffuse, **direction towards the sun in world space**, specular with the power in `.a`); c16-c19 the view and c20-c23 the transpose of the camera's transformation (its fourth row: the eye); integer register i0: (number of omni lights, 0, 1, 0).
- **Pixel registers.** c0-c3: the same light block; c4: `.w` the percentage of the blend stage.
- **Light block of a material** (also that of our programs): ambient = min(1; material ambient × scene ambient + emissive), alpha = ambient alpha; diffuse = material diffuse × sun colour, alpha 0; specular = material specular × sun colour. The light's intensity (`Intensity` of the SCN) multiplies each term, and four bits of the material once more: no installed directional light gives it (1 everywhere).
- **Fog.** All the game's vertex shaders write the linear factor of c9 on the distance to the eye, which Direct3D blends after the pixel shader (colour = f × colour + (1 − f) × fog colour, f clamped): **with the shaders the fog is always linear**, whatever `FogMode` (all the installed scenes are `LINEAR`). The alpha test ("≥" the reference) is also a fixed stage after the pixel shader.

**What was wrong in the port**: c0 = view × projection without the world (a car's glow was drawn at the world's origin, so never seen); c14 = the specular colour instead of the sun's direction; c9 = (start, end, density, active); c8.w = −1; c20-c23 never filled; alpha of the diffuse = that of the material; ambient not clamped; neither fog nor alpha test after a mod's pixel shader; our programs switched to EXP / EXP2 with a scene that asks for it.

**Ported**:

- `hlsl.c` (common), `hlsl_modelview` and `hlsl_material`: the registers above (c0 = projection × model-view of the draw, c4 = inverse of the view × model-view: the port's world, origin of the batch included); `shader_light_block` (`shaders.c`, new): the game's light block, for the mods **and for our programs** (`GfxMatParams`: ambient clamped to 1, alpha of the diffuse 0).
- **Fog of our programs** (`shaders.c` `frame_params`): linear mode as soon as the view has fog; the base program (the old fixed pipeline) keeps EXP / EXP2, like Direct3D's fixed pipeline.
- **Text of the shader** (`hlsl_read`): the conditionals (`#if`, `#ifdef`…) are resolved with the GFX's `Define`s (`pp_run`, the lines of the discarded branches blanked, the `#define`s left to the compiler): the text read afterwards is the one the game compiles. The integer and boolean registers (`register(i0)`) become constants of the game's value without omni, (0, 0, 1, 0). If a conditional is not understood, the text is compiled as it is read, without what follows (line of `shaders.txt`).
- **What Direct3D does after the pixel shader**, which no machine of the port has as a fixed stage: an entry written by the port in the same language around the mod's (`rfv_ps`, which both implementations compile: `HlslShader.ps_entry`): alpha test, then fog when the vertex shader writes `FOG`. Two registers for the port, beyond the 32 of a `ps_2_0`: `HLSL_PS_FOG` (c32: fog colour, `.a` 1 when the view has some; 0 for the sky) and `HLSL_PS_TEST` (c33: alpha reference, 0 without a test).
- **Depth written by a pixel shader** (`DEPTH`: the glows write the z / w of a point moved forward towards the camera, computed at the vertex and passed in `TEXCOORD1`). PC: written by the pixel shader, like the game. Vita: the SGX writes no depth from a pixel program; **port choice `~Mod Depth Per Vertex`** (Vita 1, PC 0): when the depth is only the copy of a value computed at the vertex, an entry of the port around the vertex shader (`rfv_vs`) gives it to the position (z = that depth × w): each vertex has the game's depth; between the vertices the GPU interpolates it in the screen's plane, where the game interpolates it with perspective (a panel of a few decimetres: gap below the buffer's step), and a depth outside 0..1 is clipped where the game clamps it. At 0, or for a depth computed in the pixel shader, the shader is refused on the Vita and the material takes its `ShaderDowngrade`.
- **CG output** (`gfx_vitagl_prog.c`): in addition to `mul(float4x4, float3)` (declared by default now: it is the meaning of HLSL, no longer a choice), the `dot`s of two vectors of different sizes (HLSL cuts the longer one: `dot(float4, float3)` of RallyWorld's five shaders); `samplerCUBE` read as the longitude / latitude map of this machine (`texCUBE` → the by-direction read of our programs); the semantics of the mod's entry blanked when the port's surrounds it; the components really kept by the compiler asked of vitaGL (`glGetActiveUniform`) before writing a register.
- **PC output** (`rfpc`, `vk_hlsl.c`): vertex registers filled up to c23, the port's two registers placed with the others, entries `vs_entry` / `ps_entry`.

**Checked**:

- Harness: `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`; the 32 outputs of `refs.sh` identical to `refs_base` (57b98e9).
- PC (copy of `rfpc` 9a02791 + patch, window of 1,280 × 720, sound at 2 %): RallyWorld's seven shaders compiled (`Direct3D's alpha test and fixed fog after its pixel shader`). Nürburgring GP, RallyWorld, the player's GT ONE with headlights on, track camera in front of the grid, session paused: **before**, no glow; **after**, halos at the headlights (day and night, the star-shaped flash of `HIGHFLASH` from the front) and at the rear lights; outside these halos and the frame counter, 0 pixels of difference on the four views of Brianza_JR (cockpit, TV cockpit, swingman, trackside). Debug, validation layer: 0 errors, 0 warnings.
- Fixed fog: with a test copy of the glow's shader that writes `FOG = 0.25` (test game folder made of junctions, outside the repository and outside the installation), the panel takes 75 % of the fog colour, as Direct3D would do (this is why the mod forces 100,000).
- Vita3K (lock taken and given back, `vita3k.txt` not touched, `autotest.txt` removed; RallyWorld profile): **the seven shaders compile** with the console's compiler (`mod L2LightFlare compiled … fixed fog applied, depth at the vertices`); Nürburgring GP at night: halos at the headlights of the GT ONE and of the 205, rear lights. First test: three shaders refused (`incompatible argument list for call to 'dot'`), fixed by the forms of `dot`.
- Cost (Vita3K): a bound glow material = two products of 4 × 4 matrices and one inversion of the view per draw, 14 registers written; `prof:` draw 2.8 to 3.0 ms, cars 1.0 to 1.2 ms for 5 cars and 250 pieces, within the noise of the earlier tests. The glows are a few quads per car.

**What remains**:

- The three `…Custom` shaders and the two `L2FresnelCubeMap…` of RallyWorld compile on both machines but **no drawn material** takes them in the cars tried (`SHADOW.GMT` of the Supra, `rx8_cpitbody.gmt`): their picture has not been seen.
- Omni lights (i0, c72…): not ported (Joesville only); c11 after a shadow projection, `.y` and `.z` of the pixel's c4: not read (spec §13.2, M).
- `Intensity` of a directional light: not read by the port (no installed scene).
- Console: `shaders.txt` of the first launch (the seven `compiled` lines), picture of the glows from the front and three-quarters, `prof:`.

### Sound (the game's rule, 16 November 2026, `spec_son.md`)

**What the game does** (read in the exe, `docs/specs/spec_son.md`):
- **One sound object per vehicle**: 61 numbered sounds (0–9 coast and power engine layers, 10–13 gearbox, 14 wind, 15–16 brakes, 17–23 rolling, 24–29 shifts, 30–32 backfires, 33 friction, 34–38 skid, 39 body scraping, 40–51 hits, 52 `ENGINE_STARTING` in a loop, 53 `ENGINE_STARTER`, 54 limiter, 55 launch control, 56 fire, 57 horn, 58 traction control, 59 mirror, 60 seat), in two sets of samples (inside, outside). `default.sfx` (`<VehiclesDir>default.sfx`, read once) then the car's `.sfx` and the `SFX=` lines of its upgrade levels ("A car's sounds from its upgrades, default.sfx's folder, an empty value (the game's rule)"); a sound that none of them names **does not exist** (no fallback file in the exe).
- **Each step**, the game asks for sounds (number, priority, volume, pitch, point); the manager computes the engine of **each car** and gives the requests to the voices. All the cars sound: engine, gearbox, shifts, backfires, fire, hits. **Tyres, wind and brakes: only the car that the camera follows.**
- **Skid**: per wheel, (threshold − g) × Fmax × `Vehicle Skidding VolMult`, g the tyre's grip fraction (1 as long as it holds), Fmax its available force, as the 40 Hz tick leaves them; threshold 0.83 for the car on the player's physics, 0.5 for the others; volume = the strongest wheel, pitch and point = averages weighted by the volumes. Friction (33): bell on g, only the player's car on the dry skid. Rolling: min(speed, `VolSpeed`) × Fmax × `VolMult`.
- **Voices**: `Maximum Effects` places (16); a request takes a free place, otherwise that of the lowest score gain × 2^priority / distance² if it is below its own. Attenuation x = 1 + (d − Ambient)/Range, (1 − Shape)/x + Shape/x³. Panning 0.5 + 0.3·(direction·right of the camera). Doppler only on a loop already playing. Below 1/512, the voice stops. A sound without a loop restarts from the beginning at each request.
- **Volumes**: engine = clamp((Min + throttle × ThrottleFraction + revs × RevFraction) × ratio × `Engine Volume`), revs counted from 0.94 × idle to 1.02 × limiter; everything else × `SoundFX Volume`; ratio = `Player Volume Ratio` or `Other Volume Ratio`, fixed when the car is loaded; traction control × `Traction Control` × engine volume.
- **Ambience**: objects of the scene marked `Special2=(N)` in the `.SCN` (1 crowd, 2 air horns, 6 announcer, 7 pit horn). Only Lienz has some (25 crowd regions), and `Ambient\fans_normal_1.wav` there is, in the installation, **the same file as `wheelguns_3.wav`** (the real crowd recording is the `.mp3`, which the exe does not name). Start lights: one sound per light, at the lights' point, priority 3.
- **Music**: `.wav` then `.mp3` of `MusicDir`, in order from a drawn track; fade-in of 3 s at the first menu, fade-out of 1 s at the loading of a track, restart at the next track on return; the PLR's `Music` key has no reader.

**In the port** (`sound.c`, `audio.c`):
- `Veh`: the sound object of a vehicle (0 the player's car, 1 + i AI i), its requests (`veh_ask`) and its 61 voices; `Bank`: a `.sfx` and its samples, shared by the cars that name it; `Voice3` / `Handle`: the game's voice and the pool (`pool_take`, `voice_ask`, `voice_apply`, `voices_frame`).
- `race_sound.c`: `car_sound` fills `SoundCarState` for the followed car (including g, Fmax, slip speed and sound numbers per wheel, taken at the 40 Hz tick: `snd_tyre_take`, `ai_tyre_sound`), `field_sound` gives the other cars (`ai_sound`, `SoundOther`), the sounds of the lights and the crowd's phase, then `sound_field_frame` does the sound's step (vehicles, ambience, voices). `prepare_view` gives the listener (`sound_listener`).
- `physics.c`: `phys_sound` (output shaft, torque, share of the top speed, wheel rotations, starter) and the slip speed of the contact in `phys_fx`; read only. `ai.c`: `ai_sound`, recorded at the AI's tick. `track_gdb.c`: `Special2` of the instances, `track_sound_object` (crowd regions, lights), `track_road_sound`.
- The sound never draws from the game's random generator (`gamerand.h`): its draws are its own (`scalar.h` `lcg_unit` on its own word), so as to change nothing in the simulation.
- Corrected on 4 December 2026 ("Multiplayer: the sound, the damaged AI cars and their hubs"): the listener's right (`sound_listener`, the D of `spec_son` §2.3) is the image's, up × forward, (fz, 0, −fx) for the heading (fx, fz); it was (−fz, 0, fx) before, the image's left in the game's axes, and every car was heard on the other side. A remote car has its tyres' sounds, watched or not, and its gearbox's inputs, as the game's remote cars (§3.5, §4.4).

**What the port does differently** (everything is named):
- `~Opponent Sound Banks` (Vita 1, PC 0): number of different `.sfx` (with their upgrade lines, since 30 November 2026) kept for the other cars, in addition to the player's; beyond that, a car sounds with the player's. Reason: memory. Measured in Vita3K with RallyWorld: 11.2 MiB for the player's `.sfx` (two views), 8.2 and 7.9 MiB for two opponents' `.sfx` (outside view only); the console's heavy case had only 15 MiB of margin in the heap ("GPU memory budget…"), hence 1. In a series with a single `.sfx`, the choice changes nothing.
- `~Lazy Inside Sounds` (Vita 1, PC 0): the inside samples of the other cars are read when a camera gets in for the first time.
- Search for a sample: like the game (the name as it is from the game's folder, `VehicleSound`, `SoundDir`, `.wav` added if missing), then, in addition, the folder of the `.sfx` and those of the vehicle (files that the game would not find).
- ~~Point of the tyre sounds: the centre of the model's wheels; body scraping (39) estimated; echo zone, pit horn, helicopter, music in `.wav` not ported~~: taken up again from the exe on 16 November 2026 ("Spotter, hits, friction, tyres and sounds without content" below). The horn and the traction control have had their commands since (`spec_commandes`).

**Tools**: test word `soundlog[=N]` (one line per car that sounds: distance, engine volume, each sound with volume and pitch; the voices taken), `soundrec=S` (S seconds of the output in `soundrec.wav`); `prof` line: `sound` (the sound's step, ms per frame), `prof sound:` line (the mixer: ms per block of 512 samples, voices, streams).

**Measurements** (16 November 2026):
- The skid before / after (PC, `fxdrive`, Brianza_JR, FBMW): the old estimate sounded in 71 % of the samples (including at 0.2 m/s, g = 1); the game's rule in 30 % (the script's slides).
- Cost: PC, 20 AIs: sound step 0.004 ms per frame, mixer 0.027 ms per block (15.8 voices). Vita3K (RallyWorld, 12 AIs, Brianza_JR): sound step 0.04 to 0.06 ms per frame, mixer 0.093 ms per block of 10.7 ms (15.8 voices), on its own thread. To be measured on the console with the same lines.
- Simulation unchanged: `simlog` identical to the byte (3,320 lines), harness `wall` and 32 outputs identical.

### A car's sounds from its upgrades, default.sfx's folder, an empty value (the game's rule) (30 November 2026, `spec_son` §19)

**The fault** (seen by the user): "a car sound not found or not played on some cars", the Shift Street 180SX (`Shift_Street\SP Mod\Nissan 180SX 91`) the first, in its series and in "All Tracks and Vehicles". Its `.sfx` leaves its engine layers and its starting sound empty (`VS_INSIDE_COAST_ENGINE_1=`...); its engines (one set per level of its type `Engine`: SR20, VQ37, 2JZ, RB26...), their rpm tables and its horns are `SFX=` lines of its upgrade file. The port read only the `HDV=` and `CPIT=` lines of an upgrade level: the 180SX had no engine sound at all, in every series.

**What the game does** (copy `p2_carsound`, `spec_son` §19) [H]:
- **The upgrade file** (`sub_586E20`): every line normalised by the game's line reader (`sub_60AE60`: leading blanks off, upper case outside quotes, `//` ends it, no blank between parentheses), so that an indented `SFX=` or an `sfx=` is one. **No brace is counted**: `UpgradeType=` starts a type wherever it is, `UpgradeLevel=` a level of the current type, and the lines after it belong to that level up to the next `UpgradeLevel` line. Four lists per level: `GEN=<TOKEN>=value`, `SFX=`, `HDV=`, `CPIT=`.
- **A vehicle's sounds** (`sub_5B2460`, at each vehicle's load for a session; the showroom loads none): default.sfx's tables copied, then one file read over them (`sub_586000` then the reader `sub_5B0380`): the car's `.sfx`, then for each `UpgradeType` in the upgrade file's order the `SFX=` lines of the vehicle's level of that type (its list, the HDV's: the player's installed levels, an AI's `AIUpgradeClass`, then the track's `VehicleConfig` / `TrackConfig`; a type the list does not name is level 0). The reader takes the lines in order: an upgrade's line replaces the `.sfx`'s sample, rpm table or setting of the same key; between two types, the later one.
- **default.sfx** is `<VehiclesDir>default.sfx`, the series' `VehiclesDir`, tried at each vehicle's load until a reading succeeds, then kept for the run whatever the series (`byte_B216D0`, never cleared). `Shift_Street` and `RALLYWORLD4` have none in their `VehiclesDir`; "All Tracks and Vehicles" (`ANY_DEV_ONLY.rfm`, `Config.ini`'s folders) reads `GameData\Vehicles\default.sfx`. That is the only difference between a car's sounds in its series and in "All Tracks and Vehicles": its `.sfx`, its upgrade lines and the samples' folders are the same.
- **A sample's value** (`sub_5AF040`): `"%f, %s"` sets the gain and the name, `"%s"` the name alone (the gain stays); a value without a word (`VS_INSIDE_HORN=`) sets nothing: the sound keeps default.sfx's sample, or the one a line before named.
- The samples are searched as before (`sub_548C70`: the game's folder, then `VehicleSound`); one that cannot be opened is a slot without a sound, nothing replaces it.

**In the port**:
- `physics.c`: `up_load_game` reads the upgrade file the game's way for the sounds (`up_game_line`, `up_game_pair`: no brace counted; its types, levels, classes and their `AILIST`, each level's `SFX=` lines); `veh_up_levels` (the upgrade file and the levels, shared with `phys_cockpit_text`, which keeps the port's own reading); `phys_sfx_text`: the `.sfx` and the `SFX=` lines of the vehicle's levels, the file the game reads. The same day the reading became `upfile.c` `upfile_load`, the one reading of the file ("The upgrade file read once, the upgrades bought as in the game, a replayed car's levels (the game's rule)").
- `sound.c`: `bank_read` reads `phys_sfx_text`'s text over default.sfx's tables (`dflt_read`: `<VehiclesDir>default.sfx`, kept once read); a bank is shared by the cars of the same `.sfx` **and** the same lines (`bank_get`: an AI car with another `AIUpgradeClass` has its own); the player's car takes the player's levels, an AI car its `AIUpgradeClass`; a car the Vita's `~Opponent Sound Banks` gives the player's bank takes the player's levels (`bank_allowed` compares the lines too). A new bank with upgrade lines writes `sound: <.sfx>: N SFX= lines of its upgrade levels (Engine 0, Horns 0)`; with `soundlog`, each sample a view names and whether it was read (`sound: <.sfx> in engine power 1: S13_RST\SR20\SR20_IN_ON_IDLE_TURBO.WAV x1.00 read`).
- `sndfmt.c`: `set_sample` the game's reading (an empty value keeps the sound, a value without a gain keeps the gain; every entry starts with the gain 1).
- Port tool `soundsurvey` (`apps_surveys.c` `apps_sound_survey`; `soundsurvey=PART`; with `soundall`, every car of the current series under it): every accepted car's sounds as its load reads them, without a sample read, through the bank's own reading (`sound_survey`, `bank_read`, `car_find`), for the player's levels and an AI's, in `<port folder>/soundsurvey.txt`; `tools/soundsurvey_diff.py` compares two runs and counts the changes by cause.

**The survey** (the user's installation; before: the tool on `6620670`, the port's former reading; after: this work; each count is of slots, a slot being a sound of a view of a car for the player's levels and for an AI's, and of cars):

| Cause | Each car under its series (3,966 cars) | "All Tracks and Vehicles" (3,920 cars) |
|---|---|---|
| An upgrade level's `SFX=` line | 6,860 slots, 1,034 cars: 2,084 slots of 329 cars sound now (silent before), 4,460 of 775 cars play the upgrade's sample instead of the `.sfx`'s, 260 of 9 cars another gain, 36 of 5 cars fall silent (the upgrade names a file nobody has: the p-C33 Laurel's horns, the 997 Turbo's `NULL.WAV` whistle) | 6,716 slots, 998 cars: 2,052 slots of 321 cars sound now |
| default.sfx's folder | 1,858 slots of 314 cars fall silent: the series' `VehiclesDir` has no default.sfx (Shift_Street, RallyWorld); the port read `GameData\Vehicles\default.sfx` (seats 260, mirrors 259, hits on walls 178 and cars 172, rolling 34, scrub 14, skids 8, a coast layer 4: the player's slots) | none (the same file) |
| An empty value keeps default.sfx's sample | none (no default.sfx in those series) | 4 slots of 1 car (`fus78`'s seat and mirror) |
| A value without a gain keeps the gain | 316 slots, 78 cars (308 of them silent anyway: `NULL.WAV`) | 312 slots, 77 cars |
| Other | 14 slots, 3 cars (a value `1.10,`: the game's name `1.10,.wav`, no file) | the same |

**Observed in the real game** (30 November 2026, the maintainer, rFactor 1.255 started directly in the Shift Street series): the Honda Civic IV 1991 (`Shift_Street\C4G\Stock`, its `C4G.sfx` naming the wall hits 1 and 2 only, levels 3 to 5 being default.sfx's `default\crash.wav` in `GameData\Vehicles`) plays its own light hits and no crash on a hard hit into a wall: the series' `VehiclesDir` has no default.sfx, as read.

What the port does not play after, by what it is: 53,410 slots of 2,959 cars (series) and 54,988 of 2,961 (all) name a file that is nowhere, neither the game's way nor the port's (the game plays nothing either: `null.wav` alone 6,429 times, then RallyWorld's `VLN\common\...`, `TMTires\rumble_ext.wav`...); 16 slots of 8 cars are files the port does not read (the four zlib streams known since 28 November 2026: `DodgeRT`, `SaleenRaptor`, `BIRDCAGE`, `MGTC`). None is found only by the port's own folders, every `.sfx` is found, and each one is the file the game's rule finds (from the VEH's folder up to `VehiclesDir`, checked outside the port). The AI's sounds differ from the player's in 73 cars (their `AIUpgradeClass`).

**Checked** (PC, `--Headless`, sound at 2 %; the logs and surveys outside the repository, `captures/sound/cars`):
- The 180SX at Brianza_JR, its series, the AI driving it from 3 s (`race drive log track=Brianza_JR rfm=Shift_Street.rfm veh=180SX_91_gloss.veh opponents=0 nopad steps=1 soundlog=180 cmd=Toggle_AI_Control@3`): before, no engine voice in 46 lines of `soundlog` from 4,000 to 7,300 rpm; after, `44 SFX= lines of its upgrade levels (Horns 0, Engine 0)`, its SR20 samples read in both views, its starting sound and its horn (`SHIFT_STREET\GENERIC\HORN.WAV`), and an engine voice in each of the 49 lines, the layers crossing as the rpm rises: 824 rpm `s0 0.793@0.680` (824 / its `NaturalRPM` 1,212), 4,822 rpm `s7 0.982@0.994`, 6,022 rpm `s8 0.478@1.242 s9 0.522@1.242` (6,022 / 4,850).
- A race with seven AI cars of Shift Street (`opponents=7`): the 180SX's engine 0 of 13 lines before, 14 of 14 after; the others sound before and after, some with their upgrade lines now (the Barracuda's `Engine Audio 0`, 24 lines; the One-77's, the Pontiac's, the 307's horns).
- "All Tracks and Vehicles" (`rfm=ANY_DEV_ONLY.rfm opponents=5`): the 180SX the same, the stock AI cars with their `AIUpgradeClass` lines (the Howston's `Engine Tuning 2`, the Panoz GTLM's `Engine 1`).
- From an archive: a test folder of the game read through junctions, without the 180SX's folder and its engine and horn sounds, which `Mods\carsound_180sx.zip` holds (281 files): the same lines, its samples unpacked into the cache from the zip, the engine heard at every line.
- Replays (`replaytest`, two AI cars, `Record Replays` 1 in the run's copy of the profile): in the instant replay the 180SX's engine at its recorded rpm (4,921 rpm `s2 0.482@1.015 s3 0.518@1.015`); the replay file played in the studio loads the three cars with their lines again (`44 SFX= lines` for the 180SX, the Barracuda's `Engine Audio 0`), the 180SX heard at 7,474 rpm `s3 0.990@1.541`.
- The simulation unchanged (the sound reads nothing more of it; the physics' reading of the upgrade file untouched): the harness's 32 outputs identical in float and in the PC's precision (walls -222.82 and -222.27), the smoke's 3,320 `sim` lines `f7f077e0a266` at 0 and 2 workers as the reference, the rain's `701f7709247f` as `main`'s; the VPK and the PC built without a warning, `check_build` (114 sources), `doc_refs`, `site_stats --check`, `make_public_release` (0 blocking). Cost: the mixer 0.010 to 0.013 ms a block of 512 frames (4.4 to 6.5 voices, the engine's now playing); the 180SX's bank 79 samples (63,340 KiB, both views) against 59 (12,507 KiB).
- Heard: the same drive in real time (`Max Framerate` 200 in the run's copy of the profile, `soundrec=20`, the AI driving from 3 s), the level of the port's output (RMS of 16-bit samples, per second): before 869 at the standstill then 1,039 to 3,107 under way (a shift's 11,954); after 2,014 to 4,565 at the start, then 8,306 to 15,051 at each second of the drive; mean 2,085 against 9,117.

**What remains**: the multiplayer path (the port's own reading of the upgrade file for the physics and the cockpit, which counted the braces, and a replayed car's levels were done the same day: "The upgrade file read once, the upgrades bought as in the game, a replayed car's levels (the game's rule)"); default.sfx's other settings written into the first vehicle's object alone (`spec_son` §12); on the PS Vita, the memory the samples of a car's upgrade lines add (the 180SX's bank, 12.5 MiB before, 63 MiB now on the PC), to be measured on the console.

### The upgrade file read once, the upgrades bought as in the game, a replayed car's levels (the game's rule) (30 November 2026, `spec_physique_inventaire` §3.3 to §3.5, `spec_son` §19)

**The faults.**
- The user (30 November 2026): "the upgrades are not bought correctly: one has to buy level 1 to be able to buy the next
  level, and so on, which is not how the real game does it". The port refused any level whose level below was not
  owned (`career.c` `career_buy_upgrade`, "Must purchase each level of this upgrade type incrementally" for every type),
  greyed the button the same way, sold an upgrade for 80 % of its price times the car's depreciation, refused to sell a
  level under an owned higher one (a message of its own), and did not install the level bought.
- Found with the car sounds ("A car's sounds from its upgrades, default.sfx's folder, an empty value (the game's rule)"):
  the game's reader of the upgrade file counts no brace; the port read the file three more times, for the physics and
  the cockpit (`up_load`), the menus (`career.c` `upgrades_load`) and the race models' GEN tokens (`spin_gen.c`
  `parse_upgrade_defs`), the first two counting the braces (an `UpgradeType` line read at depth 0 only, an
  `UpgradeLevel` line at depth 1). In the installation, 1,078 of the 1,530 upgrade files have a brace too many or too
  few before a type: those types did not exist for the physics nor in the garage's tree.
- A replayed car took the levels of a live one (the player's installed levels, an AI's `AIUpgradeClass`), not those its
  replay records; the port recorded a code of zeros, and wrote one in the results file.

**The game's rule** (copy `p2_upgrades`; `spec_physique_inventaire` §3.4, §3.5) [H]:
- **Buying** (`sub_46FA70`, `sub_46FBB0`): the tree shows every level of every type; any level not owned can be bought
  directly, for its whole `Price` (no difference with the installed level), when the credits less the price are not
  below 0; only a type with `Incremental=1` asks for its levels from 1 to the one below first. The stock files say it
  ("You can buy any exhaust system at any time", `Incremental=0`; "You must reduce weight incrementally",
  `Incremental=1`), and so does the manual (p. 39: the weight reduction upgrades are the only ones to be bought and
  installed in sequence). The level bought is owned **and installed**; `MoneySpent` += price, `Money` −= price. A
  refused action is a greyed button (`sub_4CF2A0`), never a message.
- **Selling** (`sub_46E880`, `sub_46FC20`): an owned level other than 0, of a type whose `ResaleValue` (0.5 by default)
  is above 0; the credits get price × `ResaleValue`, `MoneySpent` loses the price, and the installed level becomes the
  highest level still owned. **Installing** (`sub_46E910`, `sub_46E9D0`): any owned level that is not the installed one,
  free.
- **Saved** in the series' career file (`<rFm>.cch`): `Money=`, the car's `MoneySpent=` and its `UpgradeList:` lines
  `Type=installed,bits 0-31,bits 32-63` (`sub_585740`, signed numbers); nothing in the VEH nor the PLR.
- **The reading** (`sub_586E20`, `spec_son` §19.1): one object for the physics, the GEN, the cockpit info, the sounds and
  the menus; the lines normalised (upper case outside quotes, no blank between parentheses), no brace counted, the
  `HDV=`, `GEN=`, `SFX=`, `CPIT=` lines kept as normalised, a type without a level dropped.
- **The upgrade code** (`sub_585CE0` packs, `sub_5866F0` unpacks): each type's level in 1 to 6 bits (`sub_585640`: 1
  bit under 3 levels, 2 under 5, 3 under 9, 4 under 17, 5 under 33, else 6), in the file's order, in 8 bytes. A
  replay's entry, the results' `<UpgradeCode>` and the setup's `UpgradeSetting=` hold it; a replay's load gives each
  vehicle the levels of its entry's code (`sub_44E5B0` → `sub_480A90`), then the track's configuration.

**In the port**:
- `upfile.c` (new): `upfile_load`, the game's reading, the one reading of the file: each type (its `Incremental`,
  `ResaleValue`), each level (name, `Description` lines appended, `MinimumClass`, `Price`, `ClassScore`, its `HDV=`,
  `GEN=`, `SFX=`, `CPIT=` lists), each class (`MaxScoreForClass`, `AILIST`), `BaseVehiclePrice`, `UnlockExperience`,
  `DisplayClassOverride`; `upfile_code_bits`, `upfile_code_pack`, `upfile_code_unpack`, the code.
- `physics_load.c`: `veh_hdv_merged` and `veh_up_levels` read with `upfile_load` (the port's `up_load` and `up_load_game`
  removed); `up_levels` takes a replayed vehicle's code as its base list (`phys_set_upgrade_code`, by VEH and driver);
  each vehicle definition keeps its levels as the code (`phys_def_upgrade_code`); `phys_veh_levels` gives a vehicle's
  list; the log's line `physics, player's upgrades: <type>=<level>, ... (N types, N HDV= lines, code ...); engine <file>:
  <power> at <rpm>, <torque> at <rpm>; mass <kg>`.
- `career.c`: `upgrades_load` from `upfile_load` (64 levels a type, 32 classes); `career_upgrade_test`,
  `career_buy_upgrade`, `career_sell_upgrade`, `career_install_upgrade`: the game's tests and actions; the `UpgradeList`
  lines written with signed numbers. `apps.c` greys the buttons with the same tests.
- `spin_gen.c`: `parse_upgrade_defs` reads the GEN tokens from `upfile_load`; `spin_race_model` takes the session's levels
  (`race.c`: `phys_veh_levels`, the installed levels or a replay's code, then the track's configuration, the list the HDV
  is merged with).
- Replays: `race_replay.c` `rp_entry` records each car's code (the player's definition's, `ai_upgrade_code` for an AI);
  `apps_replay.c` `apps_replay_upgrade_codes` gives the file's codes to its vehicles at its load (a line `replay: slot N <VEH>
  (the player's), upgrade code ...` each), forgotten when the replay ends. The results file's `<UpgradeCode>` is the car's
  code (`results_car_code`), the setup's `UpgradeSetting` packed with the game's bits (`garage.c` `up_code`; one bit for
  a type of one level, which the port counted 0).
- Port tools: `upsurvey` (`apps_surveys.c` `apps_upgrade_survey`, `upsurvey=PART`): every accepted car's HDV merged as a session
  merges it (the player's levels, none installed; an AI's `AIUpgradeClass`; no track) in `<port folder>/upsurvey.txt`,
  `tools/upsurvey_diff.py` comparing two runs by mod; `upbuytest` (`main.c`, with `upbuyveh=`, `upbuy=TYPE:LEVEL`,
  `upbuy2=`): the upgrades page of an owned car, a level picked, Buy pressed, the credits, the tests, the career file
  read again and a picture before and after.

**The survey** (the user's installation, 3,966 cars each under its series; before: the tool on the port's former
readings, commit d426da1; after: this work; the merged HDV compared without case nor blanks):

| Mod | Cars | Changed (player's levels / an AI's) | What changed |
|---|---|---|---|
| Shift_Street | 1,377 | 559 (546 / 559) | types read (545 / 550 cars), HDV= lines (546 / 559), engine (109 / 110), mass (67 / 67), power (81 / 82), torque (80 / 81), tyres (56 / 58) |
| RALLYWORLD4.0 | 2,185 | 952 (952 / 952) | types read and HDV= lines (the GrA5 cars' `ESTILO DE CAMBIO` level 0: `SemiAutomatic=1` and the shift's delays and clutch times); mass, power, torque, tyres and engine as before |
| F1_2000_RVR | 24 | 16 (16 / 16) | the `Tires` type read: 2 HDV= lines, `TireBrand` the same file (`2000_Bridgestone`) |
| Rayzor (stock) | 10 | 7 (0 / 7) | the AI's class: 12 types instead of 10, 244 HDV= lines instead of 184, mass 1,470 → 1,242 kg, 223 → 399 kW at 5,900 rpm, 450 → 772 N m |
| the 13 other mods | 370 | 0 | — |

Examples (player's levels, none installed): Shift Street's Porsche 911 GT2 RS "Guards Red3" (`Por_GT2RS_Upgrades3.ini`,
braces missing after its `Horns` levels): 1 type → 7, 1,445 → 1,000 kg, 462 → 753 kW, engine `Por_GT2RS_Engine` →
`POR_GT2RS_ENGINE3`; the Audi R8 V10: 1,765 → 1,250 kg, 424 → 447 kW; the 550 of `PRODUCTION_GT`: 82 → 149 kW. The
Nissan 180SX 91 (`Nissan_180SX_91_upgrades.ini`): 14 types → 24, but its level 0's physics the same: its `Engine` type
was read before too (the SR20DET, `Mass+=138`), and the ten types the old reading skipped (`Rims`, the wheel tracks,
`Hood`, `Front Bumper`, `Ingition Timing`, `Gearbox`, `Forced Induction`, `Tyres`, `Handling Packages`) add at level 0
only the `Tyres`' `TireBrand`, the HDV's own; their other levels now exist, in the garage's tree and in the physics.

**Checked** (PC; sound at 2 %; copies of the smoke's `UserData`; pictures and logs outside the repository,
`captures/upgrades`):
- The purchase (a window of 1,280 × 720, `upbuytest upbuyveh=RFACTOR_20.veh upbuy=Exhaust:3 upbuy2=Weight_Reduction:3
  rfm=SRGrandPrix05.rfm`, the owned Hammer of `SRGrandPrix05.cch`): "Racing Exhaust", level 3 of a type with
  `Incremental=0`, levels 1 and 2 not owned: Buy enabled, pressed: credits 211,258 → 208,858 (its `Price` 2,400),
  `MoneySpent` 20,950 → 23,350, the level owned and installed, the file read again from the disk: `Money=208858`,
  `MoneySpent=23350`, `Exhaust=3,9,0`; the tree shows "Racing Exhaust (installed)" and "Stock Exhaust (owned)".
  "Optimized Weight Reduction", level 3 of a type with `Incremental=1`: Buy greyed ("Must purchase each level of this
  upgrade type incrementally"), pressed: nothing.
- The 180SX at Brianza_JR (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=Shift_Street.rfm
  veh=180SX_91_kend.veh`, a career with the 180SX owned): with no level installed, `24 types, 8 HDV= lines, code 00000000
  00000000; engine SR20DET_251_SP: 175.6 kW at 6200 rpm, 317.0 N m at 3800 rpm; mass 1224.0 kg`, the `sim` lines the
  same as `main`'s (`e09f0456582c`); with `Ingition Timing=1` ("Advanced", `TorqueCurveShift*=1.08`) and `Gearbox=1`
  installed, two types the old reading skipped: `22 HDV= lines, code 00000000 00004001; engine SR20DET_251_SP: 189.7 kW
  at 6700 rpm, 317.0 N m at 4100 rpm`, the car's run another (`20d7606a9d9e`), where `main` ignores both levels (its
  lines those of level 0).
- A replay (`replaytest`, a headless run, with the 180SX of `Ingition Timing=1` and `Gearbox=1`): its entry records
  `00000000 00004001` (the `.Vcr` read outside the port: bytes 6 and 7, `0x40` and `0x01`); played in the studio
  (`studiotest`) with a profile whose 180SX has no level installed: `replay: slot 0 180SX_91_kend.veh (the player's),
  upgrade code 00000000 00004001`, then `physics, player's upgrades: ... Ingition Timing=1, Gearbox=1 (24 types, 22 HDV=
  lines, ...); engine SR20DET_251_SP: 189.7 kW at 6700 rpm`: the replayed car has the replay's levels, not the
  profile's. The installation's five replays of `ReplayFridge` record codes of zeros (Shift Street's cars at level 0).
- The simulation (`verify_branch.sh`): the harness's 32 outputs identical in float and in the PC's precision (walls
  -222.82 and -222.27), the smoke's 3,320 `sim` lines `f7f077e0a266` at 0 and 2 workers as the reference (its field,
  `OWChallenge06`, has no upgrade file with a lost brace), the rain's `701f7709247f` as `main`'s; the AI's passes reach
  no write (`simscan`); the VPK and the PC built without a warning, `check_build` (115 sources), `doc_refs`,
  `site_stats --check`, `make_public_release` (0 blocking). A field of the F1 2000 cars ("All Tracks and Vehicles",
  the stock Rayzor driven, nothing installed) is another run than `main`'s (`430ca265698f` against `213c679d4e4a`):
  their `Tires` type is now read in every team's file, the levels' list of all of them the same, and the cars share
  one vehicle definition where two of `main`'s had their own (`veh=1` for all, `main` `veh=2` for two of them). With
  `Competition Kits=3` and `Differential=1` installed (the kit's levels 1 to 3 and the differential lost a brace in
  `RC_alum_Upgrades.ini`), the Rayzor's `66 HDV= lines; engine RC_engine: 369.0 kW at 5100 rpm, 740.4 N m at 4500
  rpm; mass 1250.6 kg` (level 0: 202.0 kW, 1,480 kg), where `main` ignores both levels.

**The class packages and the tree's marks** (the same day, the user wanting what remained too; `spec_physique_inventaire`
§3.4, read in `sub_46FC90`, `sub_46FE10`, `sub_46FEF0`, `sub_4E1420`, `sub_4E7650`, `sub_4E86D0`):
- **The game's rule**: with more than two types and more than one class, the tree begins with "CLASS PACKAGES", a class
  a leaf. Picking a class shows the car with every type at the class's level, prices the levels the car would buy (each
  type's class level, an `Incremental` type's levels from 0 to it, those not owned) and gives the game's description.
  Buy: some type not owned at its class level, the credits covering each type's cost in turn (an `Incremental` type's
  levels 0 to the class level, owned or not); each of those levels then bought alone and installed. Sell: each type's
  class level that can be sold. Install: every type owning its class level and one not installed at it; each then
  installed. Nothing more is saved than the single levels. The " *" of a line is the showroom's list (`unk_B1DB5C`):
  the installed levels when the vehicle page is set up, a picked level's type or a picked class's types then. The
  prerequisite shown for an `Incremental` type's level above 1 is the level below it.
- **In the port**: `career.c` `upgrades_class_level`, `career_package_price`, `career_package_test`,
  `career_package_action` (the single levels' own tests and actions inside, the career written once); `apps.c`
  `build_upgrades` (the "CLASS PACKAGES" folder first, its leaves' "(installed)", "(owned)" and " *"), `g_up_prev` (the
  showroom's list: set from the installed levels when the page comes back or the car changes, by a picked level or
  class, shown by the showroom while the page is up), the class's description, the prerequisite; `upbuytest` takes
  `CLASS_PACKAGES:N` (class N) and a third level with Install pressed (`upbuy3=`).
- **Checked** (a window of 1,280 × 720, `upbuytest upbuyveh=RFACTOR_20.veh upbuy=CLASS_PACKAGES:1
  upbuy2=CLASS_PACKAGES:0 upbuy3=CLASS_PACKAGES:0 rfm=SRGrandPrix05.rfm`; `captures/upgrades/class_packages`): the
  Hammer's tree shows "Hammer6 (installed)", "HammerGT *" (picked: the showroom's car with its GT spoiler), "HammerCompR";
  "HammerGT" priced 13,515, Buy pressed: credits 211,258 → 197,743, `MoneySpent` 20,950 → 34,465, its 17 types bought and
  installed (`Weight Reduction` levels 1 and 2), the file read again `Spoiler=1,3,0` ... `Weight Reduction=2,7,0`, the
  class as configured "HammerGT"; "Hammer6": Buy greyed (every level owned), Install pressed: every type at 0 again
  (`Computer Chip=0,1,0` and `Horn=0,1,0` made), "Hammer6 (installed) *", "HammerGT (owned)".

**Each replayed AI car its own code** (the same day; `spec_physique_inventaire` §3.5): the game gives each slot of a
replay its entry's code (`sub_44E5B0` → `sub_480A90`), so two AI cars of one VEH may have other levels; the port gave
them the first entry's (the codes kept by VEH and driver). Now `apps.c` keeps each replay field entry's code
(`apps_ai_upgrade_code`), `ai.c` gives a car's own to the readings of its load (`phys_ai_code_begin` around its body and
its physics; `ai_replay_upgrade_code`) and `race_replay.c` to its sounds' (`other_sound_load`); the codes by VEH remain for the
player's car. The replay's load writes `replay: AI <n> <VEH>: its physics' levels <code>, its entry's <code>`.
**Checked** (`captures/upgrades/replay_codes`): a race of the SR Grand Prix recorded by the port with eight AI cars of
the three Hammer classes (`replaytest`, the career's filter `|HammerGT|HammerCompR|Hammer6` in a copy of the profile),
its slot 6 entry (`west_texas_78.veh`, the CompR's code `aabaeef5 01000000`) rewritten as `west_texas_77.veh` with a
code of zeros: played (`studiotest`), slot 5 and slot 6 are both `west_texas_77.veh`, `AI 4 ... its physics' levels
aabaeef5 01000000` and `AI 5 ... its physics' levels 00000000 00000000`, each with its entry's; the first's sounds `65
SFX= lines of its upgrade levels (Engine Tuning 3, Transmission 3)`.

**The AI cars' bodies at their own levels** (the same day; the roadmap's "The AI cars' upgrade levels on screen",
found on 28 November 2026 with the rain treads; `spec_modeles_voiture` §3.1): the game writes each car's GEN with its
own list (an AI's `AIUpgradeClass`, a replayed car's code, then the track's configuration); the port loaded one model
per GEN for the opponents, every type at level 0. It is the same reading: `spin_load.c` `load_body` now takes the car's
levels (`phys_veh_levels(veh, 1)`, inside its load's code for a replayed car) and loads its GEN with them; a model is
shared by two opponents of one GEN when their levels define the same GEN tokens (`up_tokens_key`, a hash of the tokens
and values `parse_upgrade_defs` gives), so a field of one class keeps one model. A new model writes `body <n>: <VEH>,
its upgrade levels <type>=<level>, ... (GEN tokens <key>)`. **Checked** (SR Grand Prix at Brianza_JR, eight AI cars, the
career's filter `|HammerGT|HammerCompR|Hammer6` in a copy of the profile): two opponent models where `main` has one, the
CompR's `west_texas_77.veh` with its class's 18 levels (100 textures, 5,337 KiB, 701 KiB of them not shared with the
first model by name); the `sim` lines identical to `main`'s (`a5df7b3a17c3`): those levels move no wheel of the
physics. **The cost**: one model more for each set of tokens a field holds (a mod's classes): there, 1,551 KiB of CPU
meshes and 154 KiB of tables for the CompR's model; on the PS Vita, not measured on the console. The rain treads of the AI cars with tyre upgrades ("Rain treads (port choices)") come with it.

**The multiplayer's codes** (read the same day, `spec_physique_inventaire` §3.6): the game sends the 8-byte code in its
vehicle records and messages (`sub_521B40` +101, the ready message `sub_52C6E0` with the "Fixed Upgrades" option's class
package, a vehicle's message `sub_530560` bytes 13 to 20, an AI the server adds `sub_52FF90`, a returning driver's
comparison `sub_52A480` / `sub_530820`). The port has no multiplayer: nothing is built, the rule is written for it
(`docs/ROADMAP.md`, "The upgrade codes of the multiplayer").

**What remains**: the multiplayer's codes (with the multiplayer); the moments the game writes the career file (M; the
port writes it at each action).

### Spotter, hits, friction, tyres and sounds without content (the game's rule) (16 November 2026, `spec_son.md` §10 and §13)

Work item 13 of the inventory. Everything was read again in the exe (copy `p2_4`) before being ported.

**What the game does**:
- **The spotter's script** (`CommMain.cpp`): file searched for in `CommentarySeries` (otherwise `CommentaryDir`) with `CommentaryFile` then `Commentary.ini`, in `CommentaryDir` with the same two, then `CommentaryEnglish-USA.ini` (in `GameData\Commentary` then `CommentaryDir`), nothing else. Events sorted by name, searched for without case. Defaults of an event: `Detail` 1, `Spacing` 1, `Priority` 1, `Probability` 1, `TTL` 10, `Break` 0.25. Labels, `Value` ranges (`> x` is the next double, `(<0.5)` alone never holds), `Input` variables with `IntFunc` (truncation), `RoundFunc` (halves to even), `FloatFunc`, `Random`, `Session`, and the game's error messages (`Unknown label`, `Could not find file`…): `spec_son` §10.1 to §10.3. A file is searched for at loading (MAS, then loose file from the root); absent, it is forgotten with a message. At playback, **all** the ranges that contain the value play; `PlayEvent` plays another event without any check.
- **The queue**: 16 places by decreasing priority (after the equal ones); a request passes `Detail` ≤ `Spotter Detail` and the `Probability` draw; an expired entry (`TTL` after its request) is removed; at playback, an entry whose event played `Spacing` s ago or less is thrown away; after the end of the stream, one waits for the `Break` of the event played. Session clock. At the start of the session, each event "played" at −1 s and the queue is not emptied.
- **The cars around** (`CommTrigger.cpp`, every 0.25 s): **only on an oval** (`TrackType` exactly `superspeedway`, `superspeedway oval`, `speedway`, `speedway oval`, `short track` or `short track oval`), player at the green flag, out of the lane, at 15 m/s at least, nose in its velocity (cos ≥ 0.9). Poses of each car predicted at +0.3 s and +1.8 s by the network's extrapolation (velocity, horizontal acceleration, gravity, following of the AI's path at `Path Prediction` of the `Multiplayer.ini`), in a frame drawn from the velocity and the path; boxes of the 13 feelers (+0.05 m in front and behind, × 0.75 on the sides). A car counts if it is between −0.4·`Spotter Behind` (in front) and `Spotter Behind` (behind) and within 10 m to the side; it is "alongside" when the boxes overlap lengthwise; side +x = "Inside". Phrases: `Cars Both Sides`, `Car Inside` / `Cars Inside`, `Car Outside` / `Cars Outside`, `Clear Inside` / `Clear Outside` after `Cars Both Sides`, otherwise `Clear`; repeat after 3.5·(1 + 0.2ν) s, Input1 = 1 for the same phrase read less than 7 s ago. The game's choice of `Clear Inside` / `Clear Outside` after `Car Inside` can never pass (it requires two names at once): the port does the same.
- **Lap times**: `PlayerLaptime` at the end of a lap of the player, depending on `Spotter Laptimes` (1: not in a race, 2: always).
- **Hits**: the hit sound of a triangle is that of its TDF block (+60: 40, 45 or 51), and `InsideColl` / `OutsideColl` set it to 51, `InsideRoad` / `OutsideRoad` the rolling to 23, after `Sound=` and whatever their place on the line. A free object (cone, post…): sound 50 at the volume (J·√(1/m) − 4) × 0.025, m its mass; car and track: (J − 1000)/4000. Only the strongest per sound and per frame is requested.
- **Body scraping** (39): in the collision pass, against a car or a block with `Scraping`, s = |v_t|/128 + J/2048 − 0.1 (capped at 1), pitch |v_t|/256 + 0.875, at the contact's point; the strongest of the pass, requested at each frame with priority 1.
- **Point of the tyre sounds**: the centre of the physics' wheel, at its height of the moment (not the contact point).
- **Stereo**: the game plays its samples in 2D through Miles; a stereo sample keeps its two channels.
- **Without installed content**: `ListenerPos` / `ListenerVol` of the CAM files (read and rewritten by the two classes of cameras, returned by their methods 8 and 9; caller found and ported on 16 November 2026, evening, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)"); the echo zone `Special2=(5)` (a setting of the sound library set per frame, reset at each frame); the pit horn (its emitter has an infinite period, nothing restarts it: it never sounds); the helicopter (instance `HELICOPTER`, `Ambient\helicopter.wav` in a loop); music in `.wav`.

**In the port**:
- `spotter.c` / `spotter.h` (new): the script, the queue, the spotter's stream (the files of an event follow one another), the cars around and the extrapolation; `race_sound.c`: `spot_frame` (the player and the AIs as the replay sees them: `rp_car`, boxes `phys_box` / `ai_rival_box`), `spotter_player_lap`; `sound.c` keeps `sound_commentary` (flags) and calls `spotter_restart` at the start of the session; `sndfmt.c` keeps only the reading of the file's tree.
- `track.c`: the oval by the six exact values of `TrackType` (before: any `TrackType` containing "oval" or "speedway", so that Orchard_Lake_RC, `Speedway/Infield Road Course`, was an oval for the race rules); order of the keys of the TDF block; hit class of the block (`hit_sound`); the `HELICOPTER` instance sounds (type 200).
- `physics_collision.c`: the hit kept for the sound is the strongest according to the game's laws (that of a free object counted as an equivalent impulse), and the body scraping of the pass (`phys_scrape_sound`); nothing changes for the simulation. `objects.c`: `objects_mass`.
- `race_weather.c`: point of the player's hit, the game's friction (the old estimate is removed), point of the player's tyres taken at the 40 Hz tick with g and Fmax (`snd_tyre_take`); for a watched AI, the centre of the model's wheels moved by its suspension (`ai_wheels`).
- `audio.c`: the stream also reads a PCM `.wav` (8 or 16 bits, mono or stereo): music in `.wav`, loose files of the spotter.
- Port choice: `~Mono Sounds` (Vita 1, PC 0): the console folds the stereo samples of the cars and the scenery down to mono (half the memory; the PC keeps both channels, like the game).
- Tool: test word `spotlog` (one line per phrase requested and per event played); the script's errors always go to the journal.

**Not ported, and why** (no installed content uses it):
- **Echo zone**: the effect is computed by `mss32.dll` (a setting of the sound driver, set by a method of the sound object), not by `rFactor.exe`: reproducing it would mean writing an effect that the exe does not contain. The port does not port the zone.
- **Pit horn**: ported as it is, it never sounds (like the game).
- ~~**`ListenerPos` / `ListenerVol`**~~: ported on 16 November 2026, evening (the caller is the cameras' frame `sub_43C7B0`), see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".
- ~~**Body scraping of an AI**~~ (relayed since 16 November 2026, evening, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)"): the relay of the AIs' hit is in `ai.c` (`b->hit_*`, `ai_sound`), outside the scope of this work item; the physics already sets the value in each AI's state (`scr_vol`, `scr_pitch`, `scr_pt`, read by `phys_scrape_sound` just after its passes). It remains to copy it into `ai_sound` and give it to `SoundOther` (the hit of a free object, for its part, already reaches the AIs through the equivalent impulse).

**Checked**:
- Local tool (outside the repository) that runs `spotter.c` on the installation's real script with cars placed by hand: car at +x → `Car Inside`, then another at −x → `Cars Both Sides`, repeat at 3.5 s with Input1 = 1 (`CAR_3_WIDE_MID.MP3`), the car at +x that moves back → `Clear Inside` then `Car Outside`, nobody alongside → `Clear`; the first phrase of the session (t = 0) is thrown away by its `Spacing` (last playback at −1 s), as in the game.
- PC (copy of `rfpc`, test root outside the installation, junctions to the game): a test script (`Foo=1`, an absent file, `PlayEvent`, `Random`) gives `Unknown label "Foo"` and `Could not find file`, then at the green the test `.wav` plays through the stream (440 Hz found again in `soundrec.wav`, volume 0.8); a `HELICOPTER` instance added to a copy of Brianza_JR's scene makes the test `Ambient\helicopter.wav` sound (300 Hz found again, at 71.9 m).
- Joesville (PC, 25 cars, the player handed to the AI): `GreenFlag`, `PlayerLaptime` and `Clear` said; few cars alongside in a race where all go at the same pace.
- Vita3K (Joesville, NSCRS by `rfm=`, 12 AIs, the player handed to the AI, 4 min): `GreenFlag`, 3 `PlayerLaptime`, `Car Outside` and `Clear` played; **cost**: `prof` line `sound` (the sound's step and the spotter) 0.02 to 0.045 ms per frame in the race (0.1 to 0.3 ms in the first frames, at loading), mixer 0.047 to 0.054 ms per block of 512 samples (6.6 to 7.5 voices, 12 at most). Nothing is to be removed for the console.
- Simulation unchanged: harness `wall` identical, 32 outputs identical to `refs_base` except `weather.txt` (modes 4 and 5 without a block, below); `simlog` of the PC smoke identical to `log_ref_current` (da678c8) with 0 and 2 threads; `tools/simscan.py`: `phys_ai_ahead` reaches the same 35 functions as before.

### Sound: return to the monitor and car handed to the AI (the game's rule) (18 November 2026, `spec_son` §16)

**The faults** (seen by the user): a skid that went on at the monitor, and extra sounds when the AI drives the player's car. Reproduced (PC, window, `Max Framerate` 60 in the copy of the profile, `race drive log fxdrive soundlog=30 steps=1 nopad`, Brianza_JR): at the monitor (test word `tomonitor=15.5`, new), the player's car, parked in the garage (revs 0), still requested at each frame the friction (33) at 0.040, the skid (34) at 0.118 and the starter's loop (52) at 1.0 (61 lines of `soundlog` up to the end): its wheels kept the values of the last 40 Hz tick before the monitor, and its starter, started when the car was placed, only turns while driving. Under the AI (`cmd=Toggle_AI_Control@15.5`), the car stayed "of type 0" for the sound: skid as soon as g < 0.83 and friction, which the AI's tyre (g below 0.83 when spinning) made sound.

**What the game does** (copy `p2_2`) [H]:
- Return to the monitor (`sub_4BC7C0`): the car reloaded (`sub_595500`, `sub_480D90`), the full model reset (`sub_581D10`), then `sub_54A620`: method +16 of the sound system (`sub_548820`, vtable `off_6E0478`) stops **all the voices and all the streams**; `sub_54A340` cuts the echo zone. The following frames only sound what the cars still request.
- The starter sound of a car of type 0 reads the timers of the player's full model (`sub_5A0430`, `dbl_B1D864` against `dbl_B1D84C`), reset at the monitor; an AI (type 1) has its own rule.
- The vehicle's type decides the skid (threshold 0.83 for type 0, 0.5 otherwise), the friction (type 0 only) and the priority (+1 for type 0); the AI that takes the car switches it to its type (`sub_47F710`).

**In the port**:
- `sound.c`: `sound_stop_all` (voices of the pool, streams of the spotter and of the pits); `race_session.c`: `race_stop_drive` calls it after the reload; `to_start` resets the copy of the wheels for the sound (`g_snd_tyre`) and the pending hit, like a car at rest; a car parked at the monitor or driven by the AI does not request the starter (the port's AI cars have none); `full_physics` (the sound's type 0) false under the AI; the player's car, when the monitor watches an AI, is given as absent from the track (parked: silent; before, nothing updated it and its engine kept its last revs).
- `main.c`: test words `tomonitor=T` (leave the car at time T of the session); at the monitor, the lines of `soundlog` also go to the journal.

**Checked** (same tests, build before and after): at the monitor, voices of car 0 after the car's departure: 61 lines (33, 34, 52) before, **none** after; under the AI: no more friction (33), skid at the AI's threshold (0.076 to 0.197 instead of 0.273 to 0.434 in the same frames), engine, rolling (17) and wind (14) unchanged.

### Sound: engine beyond the last layer, wind, friction, sounds at the monitor; Orchard's "frozen picture" (the game's rule) (18 November 2026, `spec_son` §4.2, §5, §17)

**The faults** (seen by the user on PC, NSCRS stock car at Orchard Lake, "rFactor 400"): "the climb in revs went wrong", "the wind sound is badly handled and does not stop when going back to the monitor", "the game froze".

**The freeze: the picture, not the session.** The user's journal (`user_run_1118/log_freeze_orchard.txt`) is not that of a race: the session never prepared a presentation script (`prof cinema: … script state -1` throughout the session, no `cinema:` line, no formation message); it is the **first free practice** of a weekend (the profile is at `Settings Type` 3). The AI took the car stopped in the garage at 8.5 s; the only car computed at each tick (`1.0 cars/tick`) is its own, which is the rule of a free practice before the AIs leave their garages (one chance in 40 every 4 s, session open at 30 s). That car was moving: the view's eye (`prof track: … view eye`) moves forward 300 to 400 m per block of 5 s up to the closing of the window, on the course that the AI follows (same course, same positions at the same times in the port's tests: garage exit, pit lane, 250 km/h). What stopped was the rendering: the last three blocks give `GPU 0.00 ms a frame (max 0.00)` and 3,900 frames per second instead of 1,300, and the Windows system log has, at 01:26:33, 93 `nvlddmkm` 153 events: the card's driver reset it and the Vulkan device of `rfpc` was lost; the picture stayed the last one. The game, for its part, remakes its Direct3D device (`sub_5FF150`: `TestCooperativeLevel`, `Reset`, resources given back). `rfpc` now says so in its journal (`vulkan: VK_ERROR_DEVICE_LOST at …`, `prof vk: the device is lost since frame N`; patch `frz_rfpc.patch`, `docs/PORTING_PC.md` §29); remaking the device remains a work item of the Vulkan rendering (all the images, buffers and programs to recreate from copies). The cause of the reset is not established: the same test (same profile, same route, 285 s, window, Khronos validation layer with synchronisation) gives no error. **Follow-up the same day** (`rfpc`, manual §30, `spec_finitions_pc` §6): `rfpc` now remakes its device like the game's `Reset` (instance, surface, device, swap chain; textures and buffers from kept copies, targets remade and cleared, programs from their SPIR-V) and the session goes on; nothing in the common code (its handles stay valid). In a window, the game presents in `IMMEDIATE` (`sub_5F0830`): the PC's free frame rate is its own. The system log (153 without `Display` 4101 or `LiveKernelEvent` 141) points to a reset of the context by the driver rather than a timeout; no fault of the port found (validation on the GPU included).

**The start on an oval, checked** (PC, Orchard_Lake_Oval, NSCRS, `race drive log steps=1 nopad clocktest`): presentation (phase 2, 4 s, without a `.cin` script), formation behind the safety car from the pit lane (`RollingStartLoc` 1, `[ALTGRID]`), warnings "Driving Too Slow" then stop-go of the motionless player, green flag at 116 s; with `cmd=Toggle_AI_Control@8`, the AI takes the car in the queue (mode 17), follows the formation and races after the green. In real time (without `steps=`, without a window, 3,000 to 4,000 frames per second): session clock at ×1.000, eleven cars per tick after the AI takes over.

**What the game does** (copy `p2_4`, `spec_son` §4.2, §5, §17) [H]:
- **Engine**: the table of a set of layers is finished by `sub_5AF2C0` once the samples are loaded: layers = those whose sample the `.sfx` names, from the first (a named sample that cannot be read is a silent layer, the next ones still sound: 28 November 2026, SSTR's `SaleenRaptor`, "A mod's cars surveyed one by one (port tool `carsurvey`, 28 November 2026)"); k_i = 1/(max_{i−1} − min_i), 0 if the gap is not positive; **the max of the last layer becomes FLT_MAX**. Past its `MaximumRPM`, the last layer always plays, higher. The NSCRS (last layer up to 8,000 rpm, limiter at 9,600) needs it at each climb in revs.
- **Wind**: a = |air − velocity|, the air being the mean of the vehicle's two wake samples (`sub_45FA80` → `sub_595F60`, each vehicle), for the single car followed by the camera (`dword_756A60`), at each frame, at the monitor too.
- **Body scraping (39)**: reset to 0 (pitch 1) at the start of the processing of each car's records (`sub_5A7BD0`), which the general pass does for all the cars at each tick, at the monitor included.
- **Horn and traction control**: for type 0, the horn's flag is true only outside the monitor, the cut comes from the full model; for type 1, the cut is 0 and the flag is not written.
- **Gear shifts**: from the events of each car's gearbox, never from a reload.

**In the port**:
- `sound.c`: `veh_layers` gives the last layer a range without a top, the game's k and pitch (0 for a zero natural); `car_wind`: a = |air − velocity| (`SoundCarState.air`, which replaces `air_speed`).
- `ai_steps.c`: `draft_update` resets to 0 the mean of the player's wake when its car is not among the cars of the computation (at the monitor, or driven by the AI); `ai_wake_mean(-1)` gives the bot's when the AI drives.
- `physics_collision.c`: `coll_pass` resets `scr_vol` to 0 and `scr_pitch` to 1 at the start of each pass, `place_core` at each placement. Before, the friction was **never** reset: the strongest ever reached sounded until the end of the session, at the monitor included (a continuous friction noise after the first contact, which the ear takes for wind). The branch `worktree-agent-ac5af85e3116381d8`, not merged, did the same reset in `coll_pass`, with the relay of the AIs' friction: to be reconciled when it is merged.
- `race_sound.c`: `car_sound` gives the air of the followed car (`ai_wake_mean`), the horn only in the car, the traction control's cut only for type 0 in the car, the gearbox of the car handed to the AI by the AI's rule (`phys_sound`: engine torque, 0 in neutral; before, the shaft's torque); `sound_gear_owner`: the comparison of the gears for the shift sounds starts again without a sound when the car heard changes or is reloaded (before: a downshift at each return to the monitor and at each change of the watched car); under the AI, the horn key no longer writes the flag.
- **The AI's starter** (`physics_service.c` `phys_ai_starter_arm`, `physics_ai.c` `ai_driveline`; `ai_player.c` `ai_player_starter`; `race_session.c` `race_start_drive`): when the starting driver is handed to the AI (`AI Controls Driver`), getting into the car arms the timer of the AI object (`sub_4BC3B0` → `sub_595480` with 0: `StarterTiming[0]` + `StarterTiming[1]` ν + `StarterTiming[2]`), which its passes count down with the engine stopped below 5 m/s (`sub_597890`); at 0, idle. The sound reads this timer (52 then 53, `sub_5A0430` type 1). The object's timer is prepared at 0 at the first takeover (`sub_5A1630`). Before, the AI received the car with the engine stopped and nothing started it: the car stayed in the garage for good (another "freeze": `aitoggle: bot … rpm=0 thr=1.00 v=0.0` every second).
- Journal: a line `session: <session> begins (type N, M AI)` at each session (and, for a race, the start, its location, the presentation, the reconnaissance); the AI's `aitoggle: bot …` line starts again at each session (it waited for the time of the previous session: no line in the user's journal); the session notes made at the monitor are written at once (they waited for the next frame in the car, sometimes that of the next session); the `perf:` / `cmd timeacc:` block leaves aside the time spent out of the car (it gave "real 50.05 s, game 0.37 s (x0.01)" and a "longest frame" of 49.7 s for a pass through the monitor and the menus).

**Checked** (PC, copy of `rfpc` dc03874 and of the user's profile, sound at 2 %):
- NSCRS in the garage, `cmd=Throttle@3+12`: at the limiter (9,608 rpm), `voices 0 of 16` before, **`s9 0.993@1.373`** after; under the AI, from 8,157 to 8,843 rpm, layer 5 sounds (0.940 to 0.965) instead of silence.
- `walldrive` at Brianza_JR then `tomonitor=24`: at the monitor, before, `s39 1.000@0.882` (friction at full) and `s29` (downshift) endlessly; after, **no voice**; while driving, the friction follows each pass (0.044, 0.004, 0.024).
- Wind in the queue of Orchard's formation: the relative air is 1 to 2 m/s below the car's speed (slipstream).
- `AI Controls Driver` = 1 (the starting driver to the AI), Orchard, free practice: before, revs 0 and car motionless for the whole session; after, starter (52) 1.5 s (`StarterTiming` of the NSCRS), idle at 1,727 rpm, the car leaves the garage and drives.
- Harness: `wall` identical (0.186 m, 8 impacts, engine intact, −221.35, wall −251.5), 32 outputs identical to `refs_base`; `simlog` of the smoke identical to `log_ref_current.txt` with 0 and 2 threads; `tools/simscan.py`: `phys_ai_ahead` unchanged (no new write).
- Vita3K (lock taken and given back, `rfm=NSCRS06.rfm`, Orchard, free practice, `cmd=Throttle@4+5 cmd=Toggle_AI_Control@12 tomonitor=50 soundlog=60`): at the limiter `s9 0.993@1.373` as on PC, the AI takes the car out of the garage and drives at 212 km/h (59 frames per second), at the monitor car 0 no longer sounds (only an AI's engine at 390 m); `xfg.PLR` restored as it was, `autotest.txt` removed, main's VPK reinstalled afterwards.

**What remains**: the brake that the game holds at full on an AI with the engine stopped below 5 m/s during its start (`sub_597890`, +0x293C at 1: the port's car stays motionless anyway, without torque); the relay of the AIs' friction (unmerged branch above); remaking the lost Vulkan device (`rfpc`).

### The spotter at a standing start's green and a trackside camera's ListenerPos (the game's rule) (14 December 2026, public issue 11, `spec_son` §20)

A player compared the two games with F1 1951 by ORM and F1 2025 in TV view: in the port the spotter said "Green, green" at the start, which rFactor 1 never did, and on a track converted from rFactor 2 (`Melbourne_25`, whose cameras carry `SoundParams=(1.000,1,15)`) the cars were almost silent in the trackside cameras a few metres from the camera, where rFactor 1 kept them loud.

**What the game does** (copy `p2_issue11`, `spec_son` §20) [H]:
- **The spotter** is never quieted by a view: the sound's frame runs it at every frame, in the car, at the monitor, in any camera (`sub_54AFC0` → `sub_54F1E0`). `GreenFlag` is asked in three places only, each with "Green Flag!": the rolling or fast rolling start's green (`sub_488900` phase 3) and the yellow cycle's state 0 when the phase is not already the green's, and its state 6, the restart (`sub_488180`). A standing start's green, the lights going out (`sub_4843A0`), asks nothing: with a standing start the game's spotter says nothing at the green.
- **The listener of a track camera**: the camera manager (`sub_43C7B0`) takes the camera's `ListenerPos` when the file sets one, else its stored position, and negates it: a set `ListenerPos` is in the frame of `Position`. The level is its `ListenerVol`; the distance law is the car's `.sfx`'s (`spec_son` §2.3), the same in every view.
- **`SoundName`, `SoundParams`, `RainVol`**, rFactor 2's camera lines that a converted `.cam` keeps, are not in `rFactor.exe` (no such name in it, in any case, ASCII or UTF-16): the game reads none of them.

**What the port did**: `race_start.c` `go_green` asked `GreenFlag` at every race's green, a standing start's included; `race_cameras.c` `load_track_cams` negated `Position`, `ActivationLocation` and the control points but not a set `ListenerPos`: the listener stood at the camera's point mirrored through the track's origin. The port never read `SoundParams` either.

**Ported**: `go_green` asks `GreenFlag` with "Green Flag!" at the rolling and fast rolling green only (a multiplayer client's green goes through it too; the restart's, `race_stewards.c`, unchanged); `load_track_cams` negates a set `ListenerPos` as `Position`. No port choice touches either.

**Measured** (PC, headless, sound at 2 %, `rfpc.exe` of main fbfc6e6f before and of this work after; F1 1951 by ORM, `Fangio_51.veh`, 5 AI, the player's car handed to the AI at 3 s; the track `C1` of the installed `C1_outer.zip`, whose 67 `TrackingCam`s and 2 `StaticCam`s all carry `SoundParams=(1.000,1,15)`, rFactor 2's `SoundName`, `RainVol` and an unset `ListenerPos`; `race drive log track=C1 rfm=F151.rfm veh=Fangio_51.veh opponents=5 nopad steps=1 cmd=Toggle_AI_Control@3 camseq=8:4 soundlog=10 camlog spotlog`, 12,000 frames, the trackside cameras from 8 s to the end, 200 s; three copies of the track: as installed, without its 69 `SoundParams` lines, and with each camera's `ListenerPos` set to its own `Position` line):
- **`SoundParams`** changes nothing: with and without it, before and after, the cars' audible voices (a level of 0.001 or more) are the same to the byte over the 8,352 sound lines the five runs share (installed and without, before and after; set, after) (the voices of the pool at 0.000, cars more than a kilometre away, vary with the mixer thread's timing from one run to the next). The watched car's engine layers follow the game's law with its `.sfx`'s `EngineRange=120`, `EngineAmbient=3`, `EngineShape=1` (level over the asked level, divided by the law at the line's distance: 3.157 to 3.234 over 901 lines from 2.7 to 222 m of the trackside part, the three decimals of the log), its `Other` sounds the same with 55, 1 and 0.9. The engine at 50 to 75 m is 0.30 of its level at the camera, at 100 to 150 m 0.13, at 200 to 300 m 0.05: the law of the car's own file, the same in the game.
- **`ListenerPos` set**: before, in the whole trackside part of the run the nearest car 5,455 m from the listener (the camera's point mirrored through the track's origin) and the loudest voice at 0.001: the cars silent; after, the run is the installed track's to the byte (the listener at the camera).
- **The spotter** (`spotlog`): before, `GreenFlag` asked and played at the standing start's lights out, in the trackside camera (C1, 9.58 s) and in the cockpit (Brianza_JR, `OWChallenge06`, 11.40 s); after, nothing asked at a standing start's green, in the trackside camera or the cockpit (F1 1951 at C1 in the cockpit too), and the spotter still speaks in the cockpit (`PlayerLaptime` asked and played at 80.55 s at Brianza_JR); at a rolling start (`form2`, Brianza_JR, the trackside camera from 5 s) `GreenFlag` asked and played at the green, 89.62 s, before and after. Whether a later phrase finds the spotter's stream free varies from run to run: the stream plays in real time and a headless run goes about twelve times faster.

**What remains**: `Melbourne_25`'s own `.cam` was not read for this work; that a set `ListenerPos` is what silenced its cameras is to be confirmed with that file (no installed `.cam` sets one). The game's two lists of 128 cameras: roadmap, "More than 128 track cameras: the game's two lists of 128".

**Checks** (`tools/check_all.py`, main fbfc6e6f then this work against it): VPK and PC built without a warning; harness, float and PC, 32 outputs of 32 identical to main's (`wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `-222.27 (wall -252.4)`); smoke `544179a9f69b` as main's, 0 and 2 workers identical, the rain's smoke `06d76c420a26` as main's; `check_build.py` 381 sources, `code_quality.py --check` no figure above its reference, `doc_refs.py` 0 broken, `site_stats.py`, `gen_ui_data --check` (no text changed). Cost: the smoke's steps 0.297 and 0.285 ms per frame on main, 0.291 and 0.278 here (the machine's noise), `prof` sound 0.003 ms in both; the mixer's streams 0.7 on average in the smoke's first `prof sound` line on main, 0.4 here: the standing start's `GreenFlag` no longer plays. No simulation file is touched (`tools/simscan.py` not run: neither function is reached by the AI's passes).

### Weather outside rendering: what remains (the game's rule) (16 November 2026, `spec_meteo.md` §12, work item 11)

- **`Weather` block** (`sub_5C26A0`): names tried for a session: its own, then Qualify / Practice1 depending on the session, and **Race last** (the test day: its own then Race); among the blocks of the same name, the first, or a later one whose value ("Race = 50", without a value 100) is at least round(100/s) and smaller than the one kept, s the session's time factor (`RaceTimeScale` of the race or of the test day, whatever `TimeScaledWeather`). Keys of the block: the first of each name; `TrackWetness` then `OnPathWetness` / `OffPathWetness`; without `Conditions`: 0.30. Steps: from the first `Minute` (otherwise from the first `Lap`), each with the values of the previous one and those of its braces; another key of the block between two steps stops the chain; `Lap = n` is worth n reference laps (+0xD8 of the line, `ai_ref_lap`, between 16 and 1,024 s, otherwise 92 s).
- **Modes 4 and 5 without a block**: the game falls back into the choice of the modes, whose default case is 0.30, but keeps the law of the steps: a single step (air 20 °C, 0.30): **constant air at 20 °C**, clear sky, dry (the port took the law of mode 0, 26.9 °C at 14:00).
- **`weather.txt`**: `"%sweather.txt"` with the folder of the game's journal (`LogDir`, that of `trace.txt` and of `results.xml`): a single file `UserData\Log\weather.txt`, rewritten at each track loading in mode 4. The port writes it in its own copy of `UserData` (`plat_own_root`), never in the game's.
- **Start of the drops**: the camera keeps its position negated and its velocity as it is; the starting point is therefore the position + 0.25 s of the velocity (in front of a camera that moves forward), which the port already did.
- **Wet band**: the option `dword_754E6C` is `Groove` of the PLR (the options object starts at 0x7525EC: `Spotter Detail` is at +0x32A8 there, `Groove` at +0x2880); the port already draws the band with this option.
- **Storms**: the draws are those of the game's two common tables (256 values, an index shared by the AI, the effects and the sound): making the same sequence again would require reproducing each draw of the game in the same order; the port keeps the law (threshold 0.375 + 0.125ν, step of 2 + 2u s, probability 0.12 − 0.06X) and its own sequence. The simulation of 2 h of rain (720 updates of 10 s) was already ported.
- **Random starts** (`sub_483AC0`): −3 "Random" = (`rand()` % 96) × 900 s, −2 "Random Daytime" = (32 + `rand()` % 32) × 900 s (8:00 to 15:45), already ported with `game_rand`.
- **The AI's headlights**: the threshold r (+0x1754) has no writer (the neighbouring block +0x1740 to +0x1750 is reset to 0 every 10 s by `sub_5A7520`, +0x1754 never); the vehicles' array is a global reset to zero: r = 0, L = 0.94 (high certainty). The rule "forced off" (engine stopped at its place, or driver absent) is ported.
- **Keys read without effect** (`IntermediateFogColor`, `RainyFogColor`, `RainyDarkness`, second triplet of the `…RGB`): stored then never read by 1.255 (`spec_meteo` §3.1); nothing is to be ported up to the rendering.

### Mirrors and rendering of the cockpit (the game's rule) (16 November 2026, spec_retros_cockpit.md)

**What the game does** (`docs/specs/spec_retros_cockpit.md`, read in exe 1.255; references to `spec_perf.md` §1, `spec_cameras.md` §1.10, §4, §5, `spec_modeles_voiture.md` §3.8):
- **The mirror** is rendered into `MIRROR.BMP` at each frame in nosecam, cockpit and TV cockpit if `Rearview` ≠ 0, in swingman with `Allow Rearview In Swingman`, never in onboard nor on the track cameras. At its creation and when it goes off, the texture is filled once with a **grey (104, 107, 117)**: the game passes the address `0x00686B75` where Direct3D's clear expects a colour.
- **Pose**: `MirrorPos` of the watched car (default `Eyepoint` + (0; −0.09; −0.95)), looking backwards, vertical field `Rearview Height`, horizontal drawn from the target's ratio.
- **`Moving Rearview`** (cockpit only): at loading, the mirror's plane is the perpendicular bisector plane of the default eye and of `MirrorPos`, its centre at the x and y of `MirrorPos`, its edges searched step by step so that the eye sees it under `Rearview Width` × `Rearview Height`. At each frame, the current eye (`Eyepoint` + head + `Mirror Adjustment Horizontal` / `Vertical` + `Seat Adjustment Up` / `Aft` + vibration) is reflected in this plane: bit 1, the camera is placed there; bit 2, it aims at the mirror's centre and its vertical field is the angle under which it sees the top and the bottom of the mirror; bit 4 removes a hardware head tracking (the port has none). Without head, seat or adjustment, the reflection is exactly `MirrorPos`: the picture does not change.
- **Virtual mirrors**: just after the scene and before the HUD, without the HUD's permissions, in nosecam, TV cockpit, swingman with `Allow Rearview In Swingman`, cockpit with `Virtual Rearview In Cockpit`, if `Rearview` ≠ 0 and one is not looking behind. Centre: rectangle of 0.30 × 0.10 of the interface's area at (0.35; 0.01), u from 0.35 to 0.65; sides: 0.20 × 0.10 centred at (0.12; 0.08) and (0.88; 0.08), tilted by −0.08 and +0.08 rad, u from 0 to 0.25 and from 0.75 to 1; v from 0 at the top to 1; a black frame 2 px larger drawn first. `Rearview` 1: the three, 2: the centre, 3: the sides. The texture is already flipped in x: u = 0 shows the left of the car.
- **Display modes of the watched car**: nosecam 3 (nothing of the car), cockpit 1, TV cockpit 2, any other camera 0. Each mode switches instances on or off by name under `SLOT<ID>`, then the pre-render of each view (main, mirror) changes a few of them (table: `spec_retros_cockpit.md` §3.2, §3.3). In TV cockpit, the main view shows the body, the driver, his helmet and his arms, the steering wheel, the front (wheels, spindles, suspensions, wing) and the visible debris; not the lights, nor `BACKFIRE`, nor the rear except `Self In TV Rearview` & 1. In cockpit, `FWING` is on, and the front wheels, their spindles, `SUSPENSION` and the per-wheel suspensions of the damage file (`FLSuspIns`, `FRSuspIns`) only with `Wheels Visible In Cockpit` **and** `FrontWheelsInCockpit`. **Looking behind**: the pre-render of the main view does not apply; it keeps the mirror's state (in cockpit, without `Self In Cockpit Rearview` & 4, the cockpit interior disappears).
- **`Self In … Rearview`**: bit 1 (rear wing and wheels, also in the main view), 2 (body and per-wheel suspensions), 4 (cockpit). **Bit 8 ("steering wheel") has no effect**: the exe tests only 1, 2 and 4.
- **`In Car Dash`**: only a value of the menu; no effect on the game.
- **Wipers**: instances `WIPERLEFT`, `WIPERFIGHT` (the exe's typo) and `WIPERREAR`, keys `WiperRates` and `WiperAngles` of the cockpit info (one pair per wiper). At each frame, for every car, the angle goes from the first to the second value of `WiperAngles` and back, at the second value of `WiperRates` (the state that would choose the first is never written), without a rain condition; the instance turns by this angle about its y axis. They are ordinary instances: visible in outside view only. No installed car has any. (The port draws a wiper file's blades from the cockpit too, an addition under `~Wiper Files`: "The race wipes as the tool does, the glass chosen, the blades from the cockpit".)
- **Cockpit vibrations**: six phases advanced once per frame by `Cockpit Vibration Freq1` × (1; 1.215; 1.41) × Δt and `Freq2` × (1.215; 1; 1.41) × Δt (without 2π), brought back modulo 2π beyond 64; g = `CockpitVibrationMag` × 10⁻⁴ (default 6·10⁻⁷) × |v − 2·w̄|² (velocity and mean of the wake of the watched car); the cockpit's eye shifts by `Mult1` · g · sin(phases 0 to 2) along the world's axes and turns by the vector `Mult2` · g · sin(phases 3 to 5); the mirror's eye takes the shift in the car's axes.
- **`OrientationOffset`** of the cockpit: composed after the car, the head and the vibration; heading positive towards the left of the car (a single angle convention for all the views, the one that the AIW confirms for the track cameras).
- **Target on the Vita**: vitaGL's `glViewport` (VitaSDK package) flips the viewport of the targets other than the screen; a target stores its rows like desktop OpenGL, and the port, which projects into it with the y axis flipped, puts the top of the picture at v = 0 like Direct3D. The port's flip in x is the game's. Orientation and UV of the mirror are therefore the game's on the console, by the code.

**What is ported** (`rearview.c` new, `race.c`, `spin.c`, `cockpit.c`, `glview.c`, `ai.c`, `main.c`):
- `rearview.c`: the mirror's plane (`rv_mirror_shape`), the reflection of `Moving Rearview` (`rv_moving`), the quads of the virtual mirrors (`rv_virtual_quads`), the phases and the amplitude of the vibrations (`rv_vibration_step`, `rv_vibration`), the step of a wiper (`rv_wiper_step`).
- `race.c`: the cockpit info of the watched car also gives `MirrorPos` and `CockpitVibrationMag`; the mirror is prepared for any camera that has it (`rear_view_on`), with the base pose or that of `Moving Rearview`; it draws all the cars chosen for the frame, the watched car with the mirror state of its mode; the grey fill when it goes off (`cockpit_mirror_off`); the cockpit's eye takes `Seat Adjustment Up` / `Aft` and the vibration; the virtual mirrors (`race_virtual_mirrors`, called by `main.c` just after the view and before the HUD, opaque: `MIRROR.BMP` has no alpha). The test word `camdrive=S` also goes through the nosecam.
- `spin_draw.c`: the instances of the modes found by name under `SLOT` (`dv_roles`, with the `xxSuspIns` of the damage file), the state of each instance for the mode and the view (`dv_compute`, `spin_set_display`), the wipers (keys of the cockpit info, pivot at the origin of the first mesh, `spin_wipers_step` once per frame).
- `cockpit.c` (corrected on 23 November 2026: the rear view is the scene's texture `MIRROR.BMP`, not a material's name, see "Mirrors: the texture MIRROR.BMP, not a material's name; Toggle Mirror's key (the game's rule)"): the mirror's target exists as soon as the cockpit has its `MIRROR` material, whatever `Rearview`; `cockpit_mirror_fill` fills it with the game's grey. `glview.c`: `glview_draw_quad_flat` (the frame). `ai_tick.c`: `ai_wake_mean` (the mean of the wake, player included).

**Port choices**: no new one. The mirror of the nosecam and TV cockpit costs on the Vita what it already costs in cockpit (the game renders it too); `~Rearview Target Limit` remains the only choice of the mirror.

**Checks** (PC Release, Brianza_JR, `SRGrandPrix05`, Hammer, 5 AIs, `camdrive=5`, sound at 2 %):
- before / after: TV cockpit `shots/r1_base/shot_00.png` (no virtual mirror) and `shots/r1_new/shot_00.png` (centre and tilted sides, black frame, red wall of the right side in the right mirror); nosecam `shots/r1_new/shot_01.png` (no more car); cockpit identical before and after (`r1_base/shot_01.png`, `r1_new/shot_02.png`: the reflection of the default eye is `MirrorPos`); looking behind in cockpit: `r1l_base/shot_01.png` (the seat full screen) and `r1l_new/shot_03.png` (the track behind, without the cockpit interior, like the game);
- `Virtual Rearview In Cockpit` 1, `Rearview` 2, `Seat Adjustment Up` 0.08, `Mirror Adjustment Horizontal` 0.15: `shots/r2_new` (centre only, cockpit mirror moved); `Rearview` 3, `Self In TV Rearview` 1, `Self In Cockpit Rearview` 6: `shots/r3_new` (TV cockpit: sides only; cockpit: the cockpit interior, its "HAMMER" band and the roof, in the cockpit's mirror); the screenshots are in the agent's `gfx_g7\shots`;
- harness: exact `wall` line and 32 outputs identical to `refs_base`; VPK built without a warning.
- Seen since (16 November 2026, after the merge into `gfx3`): `Rearview` 0 gives the game's grey fill in the cockpit's mirrors (test copy of the profile, screenshot `shots/rv0`); PC Debug, validation layer, cockpit / TV cockpit / nose / swingman views at night at Jacksonville: 0 errors; Vita3K: the virtual mirrors in TV cockpit and in nose. Not seen: a wiper (no installed content), the rear of one's own car with `Self In TV Rearview` 1, an AI watched at the monitor in each mode.
- **Wiper seen** (16 November 2026, test game folder outside the installation, see "Groups of the scene"): copy of RallyWorld's Mini Cooper S whose cockpit wiper instances are renamed `WIPERLEFT` / `WIPERFIGHT` and whose cockpit info (renamed, so that no other file of the same name is taken) receives `WiperRates` / `WiperAngles`. The test found an error of the port: `WiperRates` and `WiperAngles` were read by `parse_floats`, which returns 1 only if its 6 values are there, and the port then kept only the first (never the second rate, the one that makes it sweep): a wiper never moved. Fixed (`wiper_floats`: the values in order, up to 6, each pair to its wiper). Swingman looking forward (`cmd=Look_Behind`), screenshots 0.2 s apart: before the fix, no pixel changes on the windscreen; after, the two blades turn about their y axis (200 pixels of the windscreen change between two screenshots, the car stopped).
- **AI watched at the monitor in each mode**: seen (cockpit, TV cockpit, swingman, `TRACKING001` of an AI, `camhold camrow=2 camcycle=4`).
- **Merge with the controls** (`stepin.c`, `Adjust Seat` / `Adjust Mirror`, `Toggle Mirror` of `main` 4c8bb84): the mirror adjustment and the seat (`g_mir_adj`, `g_seat`, the live values of the controls) only move the eye that `Moving Rearview` reflects (read again in `sub_58E350`: the mirror's camera starts from `MirrorPos`; only the branch of `Moving Rearview` reads these keys); the clearing of the mirror switched off by `Toggle Mirror` is the game's grey fill (`cockpit_mirror_clear` → `cockpit_mirror_off`).

**Cost on the Vita** (estimated): in nosecam and TV cockpit, that of the cockpit's mirror (lines `prof gpu:` `mirror … draws … tris`, `PROF_MIRROR`): of the order of 40 to 65 track draws and 20,000 to 110,000 triangles measured in cockpit on the console; the virtual mirrors: 6 2D quads; the states of the instances: one walk of the watched car's instances per view (less than 0.05 ms); vibrations and wipers: negligible.

**What remains**: nothing of the exe. Screenshots of the real game that would confirm by eye without the proofs of the code: the shape of the virtual mirrors on the screen and the axis of a wiper (no installed content). The shadows of the watched car according to its mode (the game does not make it cast a shadow in nosecam) belong to the shadows agent; the commands `Adjust Seat …` and `Adjust Mirror …`, which change the keys read here, to the controls agent.
### Mirrors: the texture MIRROR.BMP, not a material's name; Toggle Mirror's key (the game's rule) (23 November 2026, spec_retros_cockpit.md §1.8, §2.3)

**What the game does** (`docs/specs/spec_retros_cockpit.md` §1.8 and §2.3, read in exe 1.255):
- **No material, instance or key makes a mirror.** The rear view is the scene's texture registered as `MIRROR.BMP` (`sub_43A380` looks for it by that name, `sub_5D8930`). Every primitive of every GMT of the scene whose drawn stage takes that texture shows the rear view's picture: a cockpit's mirrors, but also the outside mirrors of every car's body (the opponents' too, whatever `Load Opponent Cockpits`), the safety car's, a track's.
- **The texture is made once per scene**, by the first drawn stage, in the load's order (the track, then the cars, the player's first; inside a GMT, primitive by primitive in the file's order, each one's material once, only the stages of its drawn level), that names a texture of base name `MIRROR` (the registry's key: the name cut at its last dot, without case). It is registered as `<base>.DDS` when such a file loads, else as the stage's own name with its extension in capitals (`mirror.bmp` → `MIRROR.BMP`); it is a render target only if that creating stage has the flag 0x2 (and a type other than 4, 10, 11).
- **The rear view exists** when that texture is named `MIRROR.BMP`, is a target, and the SCN has its `REARVIEW` view, whatever the cockpit of the car watched. `MIRROR.BMP` without the target (or without the view): filled once with the game's grey (104, 107, 117), no rear view, no virtual mirror, `Toggle Mirror` does nothing. Another name (`MIRROR.DDS`, `MIRROR.TGA`): nothing at all, the file's picture.
- **`Toggle Mirror`** (`sub_4390B0`): only on the vehicle's cameras (nosecam, cockpit, TV cockpit, swingman) and with the rear view; in cockpit without `Virtual Rearview In Cockpit`, `Rearview` 0 ↔ 1, otherwise 0 → 1 → 2 → 3 → 0. Its key: `"(0, 4)"`, the key **3** (DirectInput 0x04), in the installed profile's `Controller.ini`, the G25 and G27 files and the Basic Controls' keyboard preset; `"(0, 5)"`, the key **4**, in the two DFP files. So the virtual mirrors are seen in cockpit only with `Virtual Rearview In Cockpit` = 1; in TV cockpit and in nosecam the key steps through centre and sides, centre, sides, none. The menu's `MIRRORS` box (`APP_SpinBox_GraphOpt_Rearveiw`) writes `Rearview`.
- **Installed content** (survey of every MAS of the vehicles and the tracks with the port's GMT reader): the materials that take `MIRROR.BMP` are `MIRROR` for most cars, but `MIRRORCAR` for F1 2000 (its eleven cockpits and their bodies), `MIRRORS` / `MIRROR` for its safety car and 38 other names in RallyWorld (`288_MIRROR`, `95_MIRROR`, `06_MIRROREXT`, `BMW_320_MIRROR`…); no track. rF3's mirror is its cockpit's material `MATéRIAU #2` (corrected on 27 November 2026: the paragraph on the rF3's mirrors below). One car makes `MIRROR.BMP` without the flag 0x2 first: RallyWorld's Civic HC (`CIVICHC_cockpit.gmt`, its material `MIRROR`).

**The port before**: a mirror was the material named `MIRROR` of the player's car (`cockpit.c` `bind_local`); the rear view, the virtual mirrors and `Toggle Mirror` existed only with it, and an opponent's mirror was bound only with `Load Opponent Cockpits`. F1 2000 and 38 RallyWorld cars had no mirror at all (their cockpit's mirrors showed the file's picture, no virtual mirror, the key 3 did nothing); the opponents' outside mirrors showed the file's picture; the Civic HC had a rear view the game does not make.

**What is ported** (`cockpit.c`, `cockpit.h`, `spin.c`, `track.c`, `port.h`, `port.c`):
- `cockpit.c`: the scene's texture `MIRROR` (`g_mtex`): `cockpit_mirror_scene` (a scene's load starts: nothing made), `cockpit_mirror_view` (the SCN's `REARVIEW`), `cockpit_mirror_note` (a primitive's material: its drawn level's first stage of base `MIRROR` makes the texture, `<base>.DDS` tried first through the model's files, then the stage's name; a DXT DDS refused as a target, a file not found tries again later; the file's picture gives the target's size), `cockpit_mirror_stage` (a stage that takes it: not an animated one, not one flagged 0x100, not a stage without a file), `cockpit_bind_mirror` (the part's handle, set 0's), `cockpit_mirror_shown` (what such a part shows: the rear view's map when the texture is `MIRROR.BMP`, the file's picture otherwise). `cockpit_mirror`, `cockpit_has_mirror` and `cockpit_mirror_tex` answer for the scene, whatever the cockpit watched; the material name `MIRROR` no longer counts. Log line at load: `rear view: texture MIRROR made from FILE of material NAME (MIRROR.BMP, a render target, WxH)`.
- `spin_meshes.c` (`adopt_mesh`): each race model's GMT noted primitive by primitive; every race part whose drawn base stage takes the texture is bound to it, opponents included, before and apart from the instruments (which keep `Load Opponent Cockpits`).
- `track.c`: `cockpit_mirror_scene` at `track_load`, `cockpit_mirror_view` for `View=rearview`, the track's GMTs noted first, a track material whose base stage takes the texture shows the same picture (`TMat.mirror`; no installed track has one), `cockpit_mirror_drawing` at each view.
- Unchanged: the rear view's pose and lens, its cars, `Toggle Mirror` and the virtual mirrors (`race.c`, `rearview.c`): they now see the scene's texture.

**Port choice** `PORT_MIRROR_IN_MIRROR` (no key, Vita 1, PC 1): a mesh of the texture drawn inside the rear view itself (an opponent's outside mirror behind the car, a cockpit's own mirror with `Self In Cockpit Rearview` & 4) shows the game's grey: the game samples the map it is drawing into, an undefined picture with Direct3D, which neither Vulkan (the image's layout) nor the console's GPU can do. 0: the map is read all the same (comparisons only).

**Checks** (PC Release, window 1,280 × 720, Brianza_JR, a race of 10 cars, the player last on the grid, `camtest camdrive=6`, sound at 2 %; each picture taken in the window of the run's `rfpc.exe` by its handle; base 2b168fd against this change):

| Series (the profile's car) | Material of `MIRROR.BMP` | Before | After |
|---|---|---|---|
| `F1_2000_RVR` (Arrows) | `MIRRORCAR` | cockpit's mirrors black (the file's picture), no virtual mirror, key 3 without effect | rear view in the cockpit's mirrors and on the body's outside mirrors (TV cockpit), virtual mirrors in TV cockpit and nosecam, key 3 steps them |
| `AE86CLUB` (AE86, 2,048 × 128) | `MIRROR` | rear view, virtual mirrors | the same |
| `ANY_DEV_ONLY` (Venom), `Lienz2006` (Rayzor), `NSCRS06`, `OWChallenge06` (rTrainer), `Panoz`, `RALLYWORLD4` (GT ONE), `SRGrandPrix05` (Hammer) | `MIRROR` | rear view, virtual mirrors | the same, picture for picture |
| `OWChallenge06`, rF3 (`veh=rF305.veh`) | `MATéRIAU #2` of its cockpit (read as `MAT` until 27 November 2026) | no mirror | no mirror (wrong: since 27 November 2026 the rear view, below) |
| `RALLYWORLD4`, Civic HC (`veh=CIVICHC_01.veh`) | `MIRROR` without the flag 0x2 | rear view, virtual mirrors | grey mirrors, no virtual mirror (the game's rule, test below) |

- Log at load: `rear view: texture MIRROR made from MIRROR.BMP of material MIRRORCAR (MIRROR.BMP, a render target, 1024x64)` (F1 2000), `… of material MIRROR (MIRROR.BMP, not a render target, 2048x128): no rear view, the game's grey` (Civic HC); none for rF3.
- **Key 3** (F1 2000, the test command `key 4` of `window.txt`: the keyboard's DirectInput code 0x04 read through the profile's `Control - Toggle Mirror="(0, 4)"`): in TV cockpit, centre and sides → centre → sides → none → centre and sides; in cockpit (`Virtual Rearview In Cockpit` 0), the mirrors go to the game's grey; `Rearview` written to the profile. With `Virtual Rearview In Cockpit` 1, the three virtual mirrors over the cockpit.
- Harness: 32 outputs identical to `refs_base` (float, `wall` −222.82) and to `refs_pc` (PC, −222.40). PC smoke at 0 and 2 workers: `sim` lines identical byte for byte to each other and to the base's. `tools/check_build.py`: 88 common files compiled. VPK and PC built without a warning.

**Cost** (PC, F1 2000, the same session with `Rearview` 1 and 0, `prof` and `prof gpu` lines): the rear view costs 0.17 to 0.23 ms of the main thread a frame (`offscreen` 0.22 to 0.27 ms against 0.05 ms) and 49 to 72 draws, 22,600 to 32,800 triangles a frame (up to 258 draws and 61,700 triangles with a car close behind); the virtual mirrors 6 quads; binding a part to the texture, nothing. **Vita**: F1 2000 and the 38 RallyWorld cars now pay the rear view every other series already paid on the console (1 to 8 ms a frame measured, "Cockpit view, mirror, GPU and swap overlap"); F1 2000's `MIRROR.BMP` is 1,024 × 64, so `~Rearview Target Limit` changes nothing for it; the Civic HC no longer draws one. `PORT_MIRROR_IN_MIRROR`: one 1 × 1 texture.

**What remains**: the real game's word on the Civic HC (test below); a track or a car with a `MIRROR.DDS` file or a creating stage `MIRROR.TGA` (none installed: read and ported, not seen).

- **Test to ask in the real game**: RallyWorld's Civic HC (`ROC/CIVICHC`) driven by the player at Brianza_JR: by the reading, its cockpit's mirrors are grey (104, 107, 117), there is no virtual mirror in TV cockpit or nosecam and the key 3 does nothing. A picture in cockpit and one in TV cockpit settle it. Seen on 27 November 2026: grey in the real game too.

**The rF3's mirrors (27 November 2026, `spec_materiaux_textures.md` §1.1, `spec_retros_cockpit.md` §1.8).** The user's pictures of the real game (the rF3 in its garage at Brianza_JR): the cockpit's two mirrors show the rear, and TV cockpit draws the virtual mirrors; the port gave it none. Read again: the game reads a material's name as the file's 64 bytes up to the first NUL (`sub_5D92A0`) and its registry compares names with `strcmp` (`sub_5D88D0`); the rF3's cockpit materials are 3ds Max's French `MATéRIAU #6` (the windscreen), `#5` (`BLACK.DDS`) and `#2` (`MIRROR.BMP`, flag 0x2), three names. The port's reader (`gmt.c`) cut a name at its first byte outside 32..126: three `MAT`, which the registry merged into the windscreen's, so no stage made `MIRROR.BMP` (and the steering wheel's `MATéRIAU #71`, its `DASH.DDS` face, was drawn with the windscreen too). Now `read_name` keeps the bytes up to the NUL, for every material of every GMT. Survey (every GMT of `GameData`, 22,421 of the vehicles and 7,449 of the tracks): 36 material names hold such a byte, in rF3 (14), RallyWorld (16: the WSL hill-climb car, rF3's cockpit) and F1 2000's safety car (6: German names, `LÜFTUNGSGITTER`…); 9 GMTs had two of their materials merged so; no track has any.
- Checks (PC, window 1,280 × 720, Brianza_JR, `race drive log rfm=OWChallenge06.rfm veh=rF305.veh camfixnow camfix=0` then `=1`, `shots=15`; before = main fe466f8): the log's `rear view: texture MIRROR made from MIRROR.BMP of material MATéRIAU #2 (MIRROR.BMP, a render target, 1024x64)` (none before); in cockpit the two mirrors show the grid behind (before: the windscreen's material), in TV cockpit the three virtual mirrors. The rows of the table above, headless runs of the same build: F1 2000 (`MIRRORCAR`), AE86, Hammer, NSC, Panoz, the Civic HC (grey) give the same line as before; RallyWorld's WSL makes it from its `MATéRIAU #2` now (its `MIRROR` before, a render target both times). Pictures kept outside the repository (`captures/realgame_1127_port`).
- Seen but not changed: the frame of the rF3's cockpit mirrors is the car's livery (`WCCARBODY`, the registry's first, the body's) where the real game's capture shows it black: the real game's car had another livery (orange), not compared. A texture name with such a byte (F1 2000's safety car's `LüFTUNGSGITTER.DDS`, its only one) was still cut by the port's readers of a stage's and of a MAS member's name (`gmt.c`, `mas.c`): read whole since 27 November 2026, "Names with a byte above 126: a stage's texture, a MAS member, a loose file (the game's rule)".

### Sky, clouds and fog (the game's rule) (16 November 2026, spec_ciel.md)

Sub-work item `g2` of the rendering. The sky, the clouds and the fog of the scene were read again in the exe (copy `p2_g2`) and written in `docs/specs/spec_ciel.md` before being ported. What follows is the game's rule as the port follows it, then its differences.

**What the game does** (details and certainties: `spec_ciel.md`):

- **The sky follows the camera once per frame** (§2.2): `SKYBOXI` (the first instance of this name in the order in which the blocks close) is placed at (x₀ + P·eye_x; y₀; z₀ + P·eye_z), P = `Skybox Positioning` of the PLR (1 by default, 0 to 1); its children `CLOUDS`, `CLOUDSNY` and `CLOUDRNY` also rise with the eye (local y = y₀ + eye_y), with their own children. It is the main camera that counts, for the mirror too. The placement is that of the instance: a mesh of `SKYBOXI` whose material is not a sky material (Pikes Peak `PASTURES`, Africanraid `SKY_KENYA_…`, Targa Florio `GRDR`) is drawn in its bucket but follows the camera.
- **Sky buckets** (§2.3): without a depth buffer, with a projection **near 1 m, far 10,000 m**, whatever the view's planes; the view's projection comes back at bucket 2.
- **The sky is in the fog** (§2.4): the fog is enabled per bucket by a table of eight bytes of the engine, all at 1 from its construction and never changed; all the game's vertex shaders (including `vs11_noShade` / `vs20_noShade` of the `SKY` material) write the radial linear factor of c9. At Brianza the sky (between 1 and 1.9 km from the eye) takes a veil of the fog colour; in the rain (end at 483 m, 261 m), it takes its colour.
- **Day factor J** (§3.1): 0 before 4:00, 1 from 6:00 to 18:00, ramps of two hours, 0 after 20:00; g = round(255·J). When g changes, all the vertex colours of the **first mesh** of `SKYBOXI`, of `CLOUDS` and of each cloud instance (16 at most) become (g; g; g) with the vertex's alpha 0: Brianza's distant scenery (`skyboxi.gmt`, `BKA`/`BKB`) and RallyWorld's horizon (`horizon.gmt`) go black at night. `Sky` and the other children do not change.
- **Clouds** (§4): lists `CLOUDSNY` / `CLOUDRNY` (the instance under `SKYBOXI`, then the top-level instances of this name); when n̄ changes: fine weather, alpha ⌊0.5 + 254·min(1; 2(1 − n̄))⌋ on the vertices of the first mesh, instance and children hidden at 0; rain, 254·n̄ rounded, or with `Cloud Blend` a front (2n̄ − 1) + (x − x_min)/(x_max − x_min) over the box of the `CLOUDSNY` of `SKYBOXI` (without it, the rain clouds are never touched), hidden when n̄ = 0; scrolling of the first pair of coordinates of the groups of the materials `CLOUDSNY` / `CLOUDRNY` at (½u + ½)·`Cloud Scroll` per second (four draws from the effects' u table at loading, even without clouds). Textures `WCCLOUDS` / `WCCLOUDR`: `LOGOMAP.MAS` of the track's folder, one `CLOUDS…` name and one `CLOUDR…` drawn by `rand()` at the change of track, set on the materials `WCCLOUDSA`…`D` / `WCCLOUDRA`…`D`.
- **Domes** (§3.3), only without a `SKY` instance or without a `SKY` material: `SUNRISE`, `DAY`, `SUNSET`, `NIGHT` under `SKYBOXI`, raised with the weight of their state (ambient alpha of their material), their meshes hidden at 0, `DAY` turns by 0.005 rad per second. `CLOUDY` under `SKYBOXI` is hidden in a session. The `SKY` pictures (§2.4 of `spec_meteo`) touch only the material named `SKY`.
- **Fog of the scene** (§5): `FogMode` (without a mode, no fog), `FogIn`, `FogOut`, `FogDensity` of the SCN; colour of the hour from the GDB at each frame, **in integers** (rounded to the nearest); planes depending on the rain (`spec_meteo` §3.4); without `Latitude` the game takes 0 and computes anyway; `SkyBlendRange` then `SkyBlendSunAngles`, each taken only if ordered. Outside the fog: the headlights' pass, the 2D, the mods' `LightFlare` glows (100,000), the two shaders of the shadow; **nothing else**: neither the sky, nor the blended, nor the particles (sprays included, bucket 5: for the effects work item, §5.6).
- **Clearing of the view** (§2.5): `Clear=True` clears the colour to the view's `Color` (mirrors of Pikes Peak and of Africanraid); otherwise the depth only.
- **No sun, moon or stars** (§2.6): no object or texture; the sun is only the directional light. RallyWorld's moon and night clouds are pictures of the track's `Sky.gmt`.

**In the port** (`track.c`; `shaders.c`/`shaders.h`: `rvert_color_at`, `rvert_uv0_at`; `track.h` / `race.c`: `track_sky_camera`):

- Reading of the SCN: the blocks that the sky can reach are noted (`SkyRec`: `SKYBOXI` and what it contains, the top-level instances `CLOUDSNY…` / `CLOUDRNY…`), with the order in which they close; `sky_resolve` finds the game's instances in them (`SkyEntry`: list of J, clouds, domes, `CLOUDY`) and gives each mesh its role (`sky_follow`: x/z, height, rotation of `DAY`; `sky_own`, `sky_under`, `sky_first`). An instance's `Pos` key placed **after** its `MeshFile` line also moves the meshes already read (`rondecevenole`: `skyboxi.gmt` was 290 m too high). `View`: `Clear`, `Color`.
- Batches: the meshes of `SKYBOXI` are outside `g_order`, in a list of their own (`g_sky_list`, by class then program), drawn in their class with the matrix of their instance (`sky_matrix`, `sky_draw_class`: sky buckets at the start of the view, opaque and blended next to the `Dyn`). The meshes of the entries have batches of their own; those that the sky rewrites keep their vertices (`SkyLive`, a few KiB) and are sent again (dynamic `gfx_buf_data`) only when what they carry changes (`sky_frame_vertices`, once per published frame: clouds, scrolling, then J, the game's order).
- Sky pass: `glview_projection_planes(1, 10 000)`, fog of the view (the sky's own fog switch is removed; the `HLSL_PS_FOG` register of the mods' shaders follows), without depth writing.
- Hour: fog colour rounded to the integer (`rintf`), absent `Latitude` = 0, order of `SkyBlend…` checked; `TodOut` carries the sun's height and the hour (domes); the sky pictures touch only the `SKY` material.
- `WCCLOUD…`: `sky_cloud_maps` opens `LOGOMAP.MAS` in the scene's window and draws the names; `sky_cloud_material` changes the base map of the materials `WCCLOUDS?` / `WCCLOUDR?` in `mat_for`.
- Journal: `sky:` line at loading (instances, batches that follow the camera, box of the clouds, vertices kept, keys of the PLR, speeds, pictures or domes, `Clear` of the views); lines `sky: clouds at n …` (the first eight changes of alpha); `prof track: … sky: N batches sent again a frame (K KiB), T ms, M follow the camera`.

**Remaining differences** (no choice of the Vita: the console draws like the PC):

- Background of the view with `Clear=False`: the game leaves what the buffer contained where the sky does not cover (not a value of the game); the port puts the fog colour there, as before.
- `LOGOMAP.MAS` stays in the scene's window during the whole loading (the game opens it for the swap only); the draw takes place at loading (the game: at the preparation of the track's first session).
- The clouds' alpha takes the published n̄ of the frame (the game: that of the frame before); the base program (test `noshaders`) keeps the view's near plane for the sky and does not read the vertex colours.
- Direction of rotation of `DAY` and level filter of the clouds' box: **M** in the spec, without installed content.

**Checked**:

- Harness: `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -221.43 (wall -251.4)`, 32 outputs identical to `refs_base`. VPK built without a warning; PC Release without a warning.
- PC (copy of `rfpc` 5cbd845 + patch of `gfx3`, window 1,280 × 720, sound at 2 %), screenshots before (exe of `gfx3`) / after in `gfx_g2\shots\`: Brianza_JR at 14:00, sky veiled by 18 % of the fog colour on the blue (pixel (78; 100; 140) → (101; 120; 156)); `weather=2`: sky of the fog colour (before: clear sky intact); 19:30: distant scenery darkened by J; 21:30: night sky veiled by the black fog. RallyWorld (test root of junctions `rwroot`): CrimsonRoad, before sky absent (the camera 217 m below the dome, `CLOUDS` not raised), after sky and clouds, at night the moon and the black horizon (J); rondecevenole, clouds `CLOUDSNY` / `CLOUDRNY` veiled by the grey fog (128) of the GDB, `skyboxi.gmt` at −290 m like the game.
- Front and scrolling (local test, copy of the PLR at `Cloud Scroll` 0.01 and `Cloud Blend` 1, n̄ forced to 0.5 by a test hook removed afterwards): `sky: clouds at n 0.500 (Cloud Blend 1): CLOUDSNY alpha 254..254, CLOUDRNY alpha 0..254`, speeds 0.0095 / 0.0062 and 0.0059 / 0.0080, 0.73 batch sent again per frame (4.5 KiB), 0.005 ms.
- Loading journal: Brianza `3 batches follow the camera (farthest corner 1888 m)`, `2 batches written again (2 KiB kept)`; rondecevenole `16 … 3747 m`, box of the clouds −2,632.5 … 2,648.7, 9 batches kept (15 KiB); `LOGOMAP.MAS absent` everywhere.

**Cost on the Vita** (estimated): without scrolling (the PLR's default), nothing per frame outside a change of J (once per grey value: 255 steps between 4:00 and 6:00 and between 18:00 and 20:00, that is at most a few times per minute at time scale 5) or of n̄: 1 to 9 batches of a few hundred vertices rewritten and sent again (2 to 15 KiB, less than 0.1 ms on the Cortex-A9); the sky's fog is already computed by the programs (no cost); the sky's list (3 to 16 batches) is walked in 5 passes, a few µs. With `Cloud Scroll` > 0: one sending of 4.5 KiB per frame (rondecevenole). Memory: the vertices kept (2 to 15 KiB).

**What remains**: the domes and the `WCCLOUD…` textures have no installed content (no `SUNRISE` / `DAY` / `SUNSET` / `NIGHT`, no `LOGOMAP.MAS`, no `WCCLOUD?` material): code ported and read again; the domes seen since on the test root `domeroot` (Brianza_DJ, `Sky` renamed `DAY`, junctions to the installation) by day (sky and clouds of the `DAY` dome) and at 22:00 (black sky), screenshot `shots/dome_sheet.png` of the test folder; Debug validation of the PC: 0 errors (Jacksonville at night, Targa Florio); Vita3K: night sky of Jacksonville (`sky: SKYBOXI skyboxi, 4 batches follow the camera`).

### Bink videos: textures of the scenes, archives, FullScreenBink, RAD's colours; SubViews=2 (16 November 2026, `spec_pc_video.md` §9.10, §9.15)

Continuation of "Bink videos" (point 11) and of "Display: what step D2 left open" (points 7 and 13). Read again in the exe (copy `p2_4`, behaviour only) and written in the spec (§9.10, §9.15: textures of the materials, search, `FullScreenBink`, measured conversion) before being ported.

**1. `.BIK` textures of the scenes** (`sub_5E7FD0`, `sub_5D1B20`, `sub_5D1350`, `sub_5E6030`). What the game does: a stage whose texture is named `*.BIK` is a video, opened without sound by the shared opening (so also found in the MAS), its texture at the video's size in the display mode's format (without alpha); at each draw that takes the map, and only with `Play Movies`, the next frame is decoded when the video's clock says it is due (`BinkWait`), the video loops; a texture that nothing draws stays on its frame. Installed: Jacksonville's giant screen (`JACKSON_JUMBO.BIK`, 256 × 256, 15 fps, 210 frames, in a MAS of the track) and RallyWorld's `chrono.bik`.
- Ported: `track_textures.c` (`mat_for`: a base stage in `.bik` is read like the scene's textures, folders then archives, whole, and given to `movie_texture_open`; `material_states` and `lot_base_map` take `movie_texture`, which makes it advance), `movie.c` (`MatVideo`: one decoder per name, three textures written in place, at most one frame per frame of the game, at its rate in real time), `bink.c` (`bink_open_memory`: the video read from its bytes). Line `movie: texture NAME WxH at F fps, N frames, looped while drawn…` at loading, `prof movie: N video textures, F frames decoded…` every 5 s.
- **`~Still Track Videos`** (`PORT_STILL_TRACK_VIDEOS`, Vita 1, PC 0): on the console, the first frame only, decoded at loading, then the decoder, its file and two of the three textures freed (a frame decoded during the race is time that the console does not have).

**2. Video searched for in the archives** (`sub_5E5980` → `sub_5DE270`). When the path gives no file, the game searches for the base name in the engine's open MAS and plays the video from memory; in the menus these are the `Source_MAS` of the OSC. Ported for the full-screen playback and the animated backgrounds (`movie_set_library`, `open_video`; `main.c` gives the menus' library). Line `movie: PATH: no such file; NAME of the menus' archives played`.

**3. `APP_Button_FullScreenBink`** (index 135 of the factory, constructor `sub_4EDB50`, click `sub_4C1990`): `MovieDir` + its **`Caption1`** played full screen, **without looking at `Play Movies`**, nothing without a file (`apps.c`). The spec said "second caption": fixed (the field +184 is the `Caption1`, the same as that of `Generic_BinkAnimation`). No installed page has one.

**4. RAD's colours** (black box, spec §9.15 "Conversion des couleurs de RAD"). The installation's `binkw32.dll` (1.8f) was loaded by a 32-bit tool of the port (outside the repository, nothing shipped) and its pictures (`BinkCopyToBuffer`, surfaces 5, 3 and 15) compared with the planes that FFmpeg decodes: the Y, Cb, Cr planes are the same to the byte, each pixel takes the Cb and the Cr of its 2 × 2 block, and the rule is, in sixteenths of a level: l = floor(Y × 19,081 / 1,024), cr = 13 (Cr − 128) minus 1 below 128, cb = 6.5 (Cb − 128) rounded away from 0, R = (l + 2 cr − 302) >> 4, G = (l − cb − cr − 282) >> 4, B = (l + 5 cb − 307) >> 4, clamped to 0..255. It replaces the port's BT.601 (which was off by −3 to +3 levels). `bink.c`: the same steps in C and in NEON (luminance by `vmull` in 32 bits, sums in 16 bits, `vqshrun` by 4).
- Checked: **0 pixels different** over 7.9 million pixels of seven installed videos, then over 27 control frames that the fitting had not seen (ISILogo, PreGame, `main.bik`, `ffo.bik` of odd height, the `chrono.bik` of Targa Florio); `binkcheck` in Vita3K: `0 rows of 64 differ of 8192` (the NEON gives the C's bytes).
- Alpha: the DLL writes 0 into surface 5 of a video without alpha, but the game draws the full screen and the menus' backgrounds as polygons of type 16, without the alpha (the full screen even has a vertex colour of alpha 0), and a material's texture is without alpha: the port's 255 gives the same pictures.

**5. `SubViews=2`** (spec §9.10, read again: `loc_437F20`, `sub_4379A0`, `sub_436320`). With `SubViews` = 2 and an interface area narrower than the screen (three screens in one surface, or a wide screen with `WidescreenUI=0`), the main view takes the central third and two side views the left and right thirds: the same camera turned by ± the centre's horizontal field about its vertical axis, each a full rendering of the scene with the same projection: three screens in an arc. Ported in `race_draw.c` (`race_draw_execute`: `view_axes`, `view_draw`; the central view last, the one that the frame keeps for the HUD and the sounds; the monitor's window keeps one view), `track_aiw.c` (`track_lens_fov`).
- **`~One View`** (`PORT_ONE_VIEW`, Vita 1, PC 0): the console keeps one view (two more full renderings of the scene per frame).

**Checks** (16 November 2026; harness: exact `wall` line, 32 outputs identical to `refs_base`):
- PC Release (copy of `rfpc` 5cbd845 + patch, sound at 2 %, `--NoFocusPause 1`): Jacksonville's giant screen animated with RAD's colours (`race drive log track=Jacksonville500 rfm=NSCRS06.rfm camhold camwait=8 camview=track`: 74 frames decoded every 5 s, decoding 0.07 ms, conversion 0.13 ms, sending 0.01 ms per frame); background of the main menu read from a test archive (root of junctions outside the installation, `NSCRS06.BIK` in one more MAS): `NSCRS06.bik of the menus' archives played`; `--SubViews 2 --WidescreenUI 0`: three views in the 4:3 area of a 16:9 screen (door and window of the left in the left third).
- PC Debug, validation layer: Jacksonville with the video and the three views, background read from the archive: `vulkan: validation: 0 errors, 0 warnings`.
- Vita3K (lock taken and given back, `autotest.txt` removed, `vita3k.txt` not touched): `binkcheck` 0 rows different; `movie: texture jackson_jumbo.bik 256x256 … (~Still Track Videos: its first frame only, then closed)`, the giant screen shows its first frame to the track camera; one view (`~One View`).

**Cost on the Vita**: with the console's choices, nothing during the race (the screen's picture is decoded once at loading: 256 KiB of texture, the decoder freed). If the user sets `~Still Track Videos` to 0: a 256 × 256 frame decoded 15 times per second as long as the screen is drawn (from the menus' backgrounds measured in Vita3K, of the order of 0.5 ms per decoded frame, that is about 0.1 ms per game frame on average with peaks); `~One View` at 0 would triple the drawing of the scene.

**What remains**: nothing of the exe in these points. The championship's end-of-race videos wait for the porting of the season's results (point 6 of "Bink videos", menus work item); the cost on the real console is read in the `movie:` and `prof movie:` lines.

### Keys of the scene, reflections and animated instances (the game's rule) (16 November 2026, `spec_scene_reflets.md`)

**What the game does** (`docs/specs/spec_scene_reflets.md`, read in exe 1.255, copy `p2_g3`; certainties there):
- **A single reader** for the SCN and the GEN (a car's GEN is read in the track's scene); the full inventory of the exe's keys against the port and the installed files is in §1.
- **Pose of an instance** (§2): `MeshFile` places the instance at the pivot and orientation of the GMT's header; a `Pos` / `Orient` placed after **replaces** that pose (the port added it); `Orient` in radians, Direct3D's yaw-pitch-roll; a child is placed in the frame of its parent.
- **`Billboard` / `Stamp`** (§3): the instance is turned again at each view (Billboard: (0, π − yaw of the view, 0); Stamp: full facing). Targa Florio (RallyWorld) has 10,203 of them (spectators, sheep…).
- **`ROTATE`** (§4): incremental law per frame (as long as the timer is below the sweep's duration, + speed × duration of the frame, then a pause, then the sweep starts again in the same direction); the name is read by tokens `_`, `P`, `D` (offset counted from the start of the name, `_` compulsory, signed speed). The port was wrong on `RotateY-3_23` (backwards) and `SignRotateX3893` (3,893 rpm instead of 0.2 rad/s).
- **`IncludeFile`** (§7): the file read whole at this place; not found, the loading stops.
- **Views** (§8): `Clear=True` clears to the view's `Color`; `Clear=False` clears only the depth.
- **Planar reflections** (§5.1, §5.2): a `ReflectPlane` in a scene or a GEN gives a plane; the primitives `Reflect=True` are then drawn twice in their bucket, the symmetric copy first (culling reversed). It is the reflection of the car under the showroom's floor (1,302 `Spinner` GEN) and of eleven race GEN of RallyWorld. Static cube maps are the only other form of installed reflection (no stage of type 4 or 10 in the 1,646 MAS).
- Read but absent from the installed files: `ReflectionMapper` (§5.4; drawn since 16 November 2026, evening, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)"), `Group` / `GroupMethod` (§6: without `Group=`, no effect). `Planes`: without visible effect (§9.1).

**Ported** (`track_scn.c`: reader `parse_scn_text`, `scn_include`, `frame_dyn`, `rotate_spec`, `scn_poses`, `req_move` / `mesh_move`, `dyn_laws`; `objects.c`, `gmt.c` / `gmt.h` `basis`): the game's poses, Billboard / Stamp (with their LOD), ROTATE law per frame, `IncludeFile`, `Clear` / `Color` of the views, and the port's tables that grow with the scene instead of caps (mesh requests, instances, Dyn, batches and their hashing, textures, materials, free objects: 52 of the 139 installed scenes exceeded 3,072 meshes). Line `scene keys:` at loading.

**Planar reflections** (ported afterwards, `spin.c`, `gfx_front_flip` in `gfx.h` and its three implementations): the `ReflectPlane` of a GEN gives the scene's plane (the showroom of the `Spinner`, or the track during a race when a car's GEN has one: the last read); each `Reflect=True` mesh (GEN, `Vview.scn`) is drawn in its bucket first through the plane, culling reversed, then itself; out of the view, it is still tested by its reflected sphere. Seen: the showroom's car reflected under the turntable of the main menu, through the blended floor (`shots/refl1/cap_1.png` of the test folder); the race case (RallyWorld's `VWPolo2`, the only installed car with `Reflect` pieces) has not been seen on the screen.

**Port choice**: `PORT_VIEW_NO_CLEAR` (without a key, Vita 1, PC 1): the colour of a `Clear=False` view is filled with the fog colour (the game leaves it as the frame before left it, undefined with Direct3D's buffers; neither of the port's two machines keeps the frame before).

**Checks** (PC Release, sound at 2 %): Brianza_JR unchanged (531 instances, 34 moving, 32 objects); **Targa Florio** (test root of junctions, outside the installation): before `track: 3072/3072 meshes …` and the track almost absent, after `25103/25103 meshes, 56241 batches, 1923 materials, 1652 tex … objects 2969` and `scene keys: … Billboard 3401 … (3401 drawn turned to the view), ROTATE 33`, road, grandstands, trees and a spectator standing facing the camera; harness: exact `wall` line, 32 outputs identical.

- Vita3K (Jacksonville500, night): `scene keys: 371 MeshFile lines … ROTATE 3`; PC Debug on Targa Florio: `vulkan: validation: 0 errors, 0 warnings`.

**Cost on the Vita**: a Billboard or a rotation is a batch with its matrix per instance in the field of view (like the free objects); RallyWorld's large tracks now load whole and require much more memory (to be measured on the console: a loading can fail for lack of memory instead of loading a truncated track).

### Materials and textures (the game's rule) (16 November 2026, `spec_materiaux_textures.md`)

**What the game does** (`docs/specs/spec_materiaux_textures.md`, copy `p2_g4`; certainties there):
- **Reduction** (§4): n = 3 − `Texture Detail` levels removed; with `Texture Detail` = 4 (n < 0), the texture is reduced down to 16 px; the stage flag 0x1 (`Pixel=NoReduceDetail` of the effects) exempts.
- **Level bias** (§5): `D3DSAMP_MIPMAPLODBIAS` = global bias + bias of the GMT's stage (+132); the global bias is always 0 (its only writer is never called).
- **`Compressed Textures`** (§6): a non-DXT texture of at least 16 × 16 after reduction, without flag 0x1 or 0x8000, becomes DXT5 if it is A8R8G8B8, X8R8G8B8 or A4R4G4B4, otherwise DXT1, with its levels.
- **Depth** (§7): test "<" everywhere; written by buckets 2 to 4 (bucket 4 of the blended 0x40000 writes it), not by buckets 5 to 7; the sky has neither test nor writing.
- **Liveries** (§3): if there are fewer than three candidates, the remaining places are `<generic>_<vehicle's slot %03d>.dds`, searched for in the game's folder then the `TEAM.MAS` of the VEH's folder.
- **Materials shared by name** (§1) and **textures shared between the track and the cars** (§2): one global registry by name; the first loaded serves all the following GMT (see "What remains").

**Ported**:
- Bias per stage: `gfx_prog_maps(unit, tex, bias, n)` and `gfx_basic_bias` (`gfx.h`); vitaGL: the bias field of the control words of the GXM texture; Vulkan (`rfpc`): samplers with `mipLodBias`, made on demand (`vk_tex.c`, binding 2 written). `shaders.c` `shader_map_bias`, `track.c`, `spin.c`, `particles.c`.
- Depth of the buckets (`track.c`, `spin.c`), `Texture Detail` = 4 and `NoReduceDetail` (`settings.c` `settings_texture_skip`), candidates `<mat>_nnn` (`spin.c`).
- `Compressed Textures`: `image.c` (`image_auto_dxt_format`, `image_dxt_dds`), `glview.c` (`glview_auto_dxt`, `glview_auto_dxt_rgba`), applied to the maps of the track, of the effects and of the cars, texture cache included; D3DX's encoder and levels to the bit since "DXT encoder and D3DX's filter".

**Registry of the materials by name and textures shared between the track and the cars** (16 November 2026, §1, §2, `sub_5D92A0`, `sub_5DB570`, `sub_589120`, `sub_5D1B20`).
- **What the game does**: a single registry of materials for the scene (track, cars, showroom); the first material read with a name serves all the GMT that name it afterwards, the definition read later is thrown away; it lives as long as a mesh holds it; after the loading of a car, its 23 generic materials (`WCCARBODY`…) are renamed `<name>_%03d`: shared within the car, never with the next one; a stage with the flag 0x100 makes its material private at loading. A single registry of textures by base name (without extension or case): the track, loaded first, makes the textures that a car names afterwards (`CAR_CUBE_DX9`, `CAR_CUBE` of the ISI tracks: the cars reflect the track's map there; RallyWorld: `SKY`, `WINDOWS`, `GRAVEL`…), at the track's size.
- **Ported**: `matreg.c` / `matreg.h` (new): `matreg_mesh` puts in each GMT read the definition registered under the name of each of its materials (or registers its own), before its materials are resolved (`track.c` at the loading of the scene, `spin.c` for each model); references by the track (`track_unload`) and by each model (`clear_model`); `matreg_car_end` renames the generics after the loading of a car (the port's suffix: the count of its loadings, it only serves to no longer be found). Textures: `track_borrow_tex` / `track_return_tex` give a car the texture that the track made under the same base name (key "base#kind", without extension) and keep it as long as a car holds it, even after the end of the track; the track's keys are now without extension (`STK_BODY.TGA` and `STK_BODY.DDS` are a single texture, as in the game).
- **Checked** (PC Release, Jacksonville, the profile's series): `materials: 264 registered by name, 26 drawn with an earlier GMT's definition`, `car models so far: 18 GMT with a material read before, 1 maps the track made first` (the cube map of the track's reflections); picture right; Vita3K (Brianza_JR, RallyWorld cars): 315 materials registered, 20 GMT drawn with a definition read before, no refusal; harness: exact `wall` line, 32 outputs identical.
- **Cost**: a registry of a few hundred entries (400 KiB at most for a track and its cars); one search per material at loading; nothing during the race.

**Port choice**: `PORT_VITA_LOD_BIAS_RANGE` (without a key, Vita 1, PC 0): the bias fits in a 6-bit field in eighths (−3.875 to +4); the game's biases beyond (−4, −5, −6, −10: about 1 % of the installed stages) sample as −3.875.

**Checks** (PC Release): Brianza_JR, cockpit: with the bias, markings of the grid and wall sharper in the distance; `Compressed Textures`: 37 maps compressed (`ROAD_S.TGA`, `ROAD_B.TGA`… in DXT5, 1.21 Mtexels, 25.4 ms), the picture almost unchanged (365 pixels of more than 8 levels); harness: exact `wall` line, 32 outputs identical.

- Vita3K: `texture ROAD_S.TGA: Compressed Textures, DXT5 256x256 with its levels, 13.2 ms` (and the others); PC Debug: `vulkan: validation: 0 errors, 0 warnings`.

**Cost on the Vita**: the bias costs only a texture setting when it changes; the compression at loading about 0.25 to 0.4 s more at Brianza, for about 3.6 MiB of GPU memory saved.

### Loading screen and what remains of the display (the game's rule) (16 November 2026, `spec_affichage_restes.md`)

**What the game does** (`docs/specs/spec_affichage_restes.md`, copy `p2_g8`; values read again in the disassembly):
- **Loading screen** (`sub_48FC10`, §1): the picture `<scene without extension>_LOADING.JPG`, then `.BMP`, then `.TGA`, stretched over the interface's area; a white frame of one pixel; a bar cleared to the colour `Loading Bar Color` of the rFm (0xFF9900 by default) at x0 = Xz + trunc(0.05 Wz), y0 = Yz + trunc(0.92 Hz), length 0.9 Wz, height 0.02 Hz; **no text**; without a picture, nothing is drawn. Fractions: 0.8 × c / N during the scene (N = all the `MeshFile` of the instances, one frame at most per second, the first at once), then 0.8, then 0.8 + 0.2 k / n per car, then 1.
- **`Gametitle.jpg`** (§2): 0 s if the installation check (once per launch) succeeds, 4.5 s otherwise.
- **DISPLAY preset** (§3): 17 keys (Ultra sets `Special FX` to 4); Auto = max(min(ObjDetail + 1; TexDetail + 1); 3), then five keys drawn from `Config.ini`; a computed level of 5 or more applies nothing; the preset is rewritten at each frame where its spinner is drawn; at the creation of a profile, DISPLAY goes to Ultra if it is not Custom.
- **`Logo Seconds`** (§6): `RFACTOR_LOGO.TGA` of `rFHUD.mas`, square of 0.1625 × the screen's height in the corner, rise and fall as a sine over 1.5 s, session clock, only without replay bands.

**Ported**: `loadbar.c` / `loadbar.h` (new), `track.c` (count of the `MeshFile`), `race.c`, `ai.c` (`loadbar_vehicle` after each car), `main.c`, `intro.c` (`intro_picture`, `Gametitle.jpg` 0 s: the checked case, the port does not have the check), `rfm.c` (`Loading Bar Color`), `settings.c` (preset), `apps.c`, `display.c`, `hud.c` (logo). Test words `loadshots`, `presettest`. `~Load Pauses` also governs the six frames at the start of the loading (black before the game's first picture).

**Checks** (PC Release): `loadbar: Brianza_JR_loading.jpg, colour 0xFF9900, 531 MeshFile lines, … 10 cars, 13 pictures`; measured to the pixel at 1,280 × 720: frame 61..1218 × 659..678, bar from 64 to 1076 over 14 rows at f = 0.88, which is what the rule gives; `Basic Display=5`: the page writes High then the five keys; logo visible; harness: exact `wall` line, 32 outputs identical.

- Vita3K: `loadbar: Jacksonville500_Loading.jpg, colour 0xFF9900, 379 MeshFile lines, 1 scene files, 377 meshes, 6 cars, 13 pictures, 57 frames of the port`.

**Frame counter and memory gauge (Ctrl+F)** (16 November 2026, §5, `sub_48D840`, `sub_48DA40`, `sub_48F620`, `sub_602890`, `sub_5E2160`).
- **What the game does**: at the end of each frame, Ctrl+F (F key pressed, Ctrl held) cycles through four states: counter only, gauge only, both, none. The counter (hidden at the start and made hidden again at each scene) shows the number of frames of the last second in white bold Arial 12, at x = trunc(Xz + Wz / 1024 × 992), y = Yz + 2; "- -" before the first second; its font is made by GDI in a picture of 256 × 64 (characters 32 to 57, measured then drawn one by one, the cell widened by the negative part of its C width, the pen advancing by the width plus twice ceil(0.3 × the height)), each black texel → transparent, white → opaque, a smoothed edge → the alpha 0.59 G + 0.30 R + 0.11 B. The gauge: four clears at the top left of the screen (black frame, white background, green bar of the remaining texture memory over that of the start, red line when a texture has been made since the previous frame).
- **Ported**: `vidstats.c` / `vidstats.h` (new, common code); `plat_ttf_atlas` (`plat.h`): the system font made like the engine (PC: GDI, `rfpc` `plat_pc.c`; the Vita has none and no keyboard: nothing); `glview_made_count` (the red line); called in the menus, the race and the exit menu. The port's yellow "N FPS" becomes the line `~FPS Text` of `port.h` (Vita 1, PC 0: on PC, only the game's counter).
- **Checked** (PC Release, Brianza_JR, `key 29 20` then `key 33 3` in `window.txt`, four times): `vidstats: Ctrl+F 1 times, counter shown ("- - " at 1240,2)`, then gauge only ("43"), both, none; white bold counter at the top right (x 1,240 for Wz = 1,280), green gauge at the top left; the yellow "N FPS" is no longer drawn on PC.
- **Cost**: nothing as long as it is hidden; shown, two quads per digit and four rectangles.

**Cost on the Vita**: nothing during the race; at loading, a texture of the picture (≈ 1.9 MiB for 800 × 600) and one frame presented per second at most (5 before).

### Lighting of the scene and at night (the game's rule) (16 November 2026, `spec_eclairage.md`)

**What the game does** (`docs/specs/spec_eclairage.md`, read in the exe and the player's shaders, copy `p2_g1`; certainties there):
- **Lights of the SCN** (§1): the four types are read; `Range`: only the second value is used (reach, 100 m without); `Attenuate` is read but never used; `Intensity` 1 without. Installed: 997 omni (Lienz, Toban, Mills, Orchard Lake, Sardian Heights, Jacksonville, Joesville and many of RallyWorld); one directional `Intensity=1.1` in four SCN of RallyWorld. **The spots light nothing** in 1.255 (no list of spots is filled, their code is commented out in the shaders).
- **Who receives the omni** (§2): the meshes with the GMT flag 0x4000000 (set by the exporter: 4,132 of 6,016 track meshes). Each instance has a list of 6 lights at most: the lights switched on whose sphere touches the mesh's (the 6 nearest beyond that); the list is remade at each view and it is the instance's last visible mesh that gives it to all its meshes.
- **Shaders** (§3, §4): c72+i = (position, reach²), c136+i (DX9) or c84+i (DX8, DX7) = (colour × I², 1 / reach), i0 = (n, 0, 1, 0); DX9: O = Σ √(N·l) · C · I² · (1 − d / R), divided by 2 in the families with specular, clamped to 0..1, added to the diffuse; DX7: N·l without the root, added to the vertex colour. As soon as an omni is on, the DX7 / DX8 materials draw their second pass.
- **`NIGHTLIGHT…` lamps** (§5): switched on when the sun's brightness goes below `NightLightThreshold` (0.825), with delays per rank and three blinking patterns; the halo `NIGHTLIGHT<suffix>GLOW` is shown or hidden with its lamp. **`NIGHT_` materials** (§6): a name that contains `NIGHT_` has a white emissive at night, black by day (Jacksonville only, 8 materials). The day factor J touches only the sky and the clouds ("Sky, clouds and fog").

**Ported**: `omni.c` / `omni.h` (new: lights of the scene, `Intensity` of the sun, the game's lists, night lamps and halos, lights in eye space for the view), `track.c` (reading of all the `Light=`, sets of candidate lights per mesh and batches separated per set, groups of the instances with several meshes, lists of the Dyn, halos, emissive of the `NIGHT_`), `spin.c` (list per car instance, also in the queue of the blended pieces), `gmt.c` / `gmt.h` (`sphere`), `shaders.c` (an "omni" program per material when the scene has omni, light block with `Intensity`), `gfx.h` (`GfxProgFeat.omni…`, `GfxMatParams.op` / `oc` / `on`), `gfx_vitagl_prog.c` (CG: six unrolled rounds at the vertex, DX9 / DX8 / DX7 forms) and `rfpc` (`vk_prog.c` GLSL, `vk_frame_draw.c`, `vk_int.h`: material block raised to 288 bytes). Line `lights:` at loading, `omni:` in `prof track:`.

**Checks** (16 November 2026, after the merge into `gfx3`):
- PC Release, Jacksonville500 at 22:00 (`race drive log track=Jacksonville500 rfm=NSCRS06.rfm starttime=1320 opponents=5 camdrive=4`): `lights: 48 in the scene, 47 omni (47 on), 47 night lamps (47 on…)`; the track, the grass and the cars lit by the floodlights, where the reference exe 9a02791 leaves them in the dark (before / after: `shots/jack_night_ab.png` of the test folder).
- PC Debug, validation layer, the same night with the car's views: `vulkan: validation: 0 errors, 0 warnings`.
- Vita3K (lock taken and given back): the omni programs compiled by the console's compiler (`programs 47 (failed 0)`), the track lit; `omni: 47 on of 47, 106 to 173 lit draws a frame (4 lights each)`; `prof: draw 3.35 ms (cars 2.0)` in the emulator.
- Harness: exact `wall` line, 32 outputs identical to `refs_base`.

**Cost on the Vita**: the omni cost only on the tracks that have some, at night (lamps) or always (omni without a lamp name): six light rounds at the vertex for the lit materials (100 to 170 draws per frame at Jacksonville); to be measured on the console with the `omni:` part of `prof track:`.

**Many lights** (16 December 2026, port; `omni.c` `omni_index`, `track_build.c` `oset_for`): the port's table of the
scene's lights held 512 (installed scenes have at most 70) and each search looked at every light; a large scene's
street lamps are thousands (a large test scene: 11,038). The table now grows with the scene; once its lights are all
read (`prepare_groups`, before the meshes), an index is made: the plan cut into cells of 64 m, each omni light in the
cells its sphere's square reaches (one reaching over more than 16 cells, or with a `Range` below 0, in a list looked
at always), and the night lamps by name. A search goes through the cells of the mesh's square, and through every light
when those cells outnumber the lights; the lights found are put in the scene's order, so the answers are those of
the search over every light, in the same order: a mesh's candidates (all of them, no longer cut at 512), the game's
six nearest, a glow's lamp (the first of its name). The sets of six candidates or fewer that meshes share are found
by their candidates' hash instead of a look at every set. The index is read only once made: the regions' builders
read it beside the main thread (see "Regions seen while driving").

- **Checked**: main's module and this one built apart with a test of 40 random scenes (1 to 500 lights, 50 m to
  20 km wide, ranges below 0, of 0, up to 9 km, every type, lamps and other names, on and off, Moveable or not):
  12,000 spheres (radius 0 to 30 km; 2,290 of them with more than six candidates) and 8,000 glow names give the same
  candidates, lists and lamps, byte for byte; Jacksonville500 and Brianza_JR at 22:00 (`steps=1`, a fixed camera
  behind the car, clear sky, the clouds' layers left out, `rec=`): the branch's frames differ from main's as much as
  two runs of main differ from each other (Jacksonville: 163,223 pixels by at most 3 levels against 189,411 by at
  most 61 between two runs of main; the run's noise), the `lights:` line the same.

**What remains**: the omni registers in the mods' HLSL shaders (`hlsl.c` still gives i0 = (0, 0, 1, 0) and does not fill c72 / c136): RallyWorld's shaders that read them (`VS20_BLINN…`) are taken by no drawn material ("Shaders of the mods…", what remains); detached parts of the cars without omni; rare DX8 forms (`CmapLerpAlphaReflect`, alpha of `CmapSpecMap`); reading of registers left by the previous draw (impossible to reproduce, spec §3.5).

### Program families, shaders in assembly, omni registers of the mods (the game's rule) (16 November 2026, `spec_shaders_restes.md`, `spec_eclairage.md` §3)

**What the game does.**
- **Creation of the shaders** (`sub_5FB460`, `sub_5F97C0`): first the loose `*.GFX` of `ShadersDir`, then those of `coreshaders.mas`; the first block with a name wins (a mod can take up the name of a core shader). A vertex or pixel shader is made **once per entry point name**: a later block that names an entry already made takes that one (file and `Define` of the first), even if its own file, with its own `Define`s, does not have that entry (`L1CmapAddAlphaReflectT0` names `vs11_blinnCmapT0` with `NUMTEX 2`). A block beyond the cap of `ShaderLevel` (1: level 0; 2: levels 0 and 1; 3: all) or without `ShaderLevel` is not created: its materials go down one level. `ShaderDowngrade` and `ShaderUpgrade` are **never read again**. A shader that does not compile stops the game at startup (no fallback). `File=asm` / `File=hlsl`: the language is set but no text is read or compiled (null pointer): the block exists without this shader, Direct3D draws with its fixed pipeline.
- **Assembly is accepted** (`D3DXAssembleShader`, `vs.1.1`, `ps.1.1` to `ps.1.4`, after the GFX's `Define`s and conditionals): the core's `PS11_*` are in it (48 files), no installed mod shader.
- **Formulas**: chosen by the block's file and `Define`s, not by its name (`spec_shaders_restes` §4). DX9: `D = sat(sat(N·L) × Cdir + Camb + O)` on **four components** (`D.a = sat(Camb.a + O.a)`), output `D × sat(c) × V` for the diffuse (alpha `D.a × c.a × V.a`); reflection `E.a = 1` (alpha `2 × B.a × D.a × V.a` of the 282 blended materials of `CmapAddAlphaReflectT0`); `CmapSpecAddT0` = `c D + E D + S V`; `AddGrayscale…T0T1` with the alpha of T1; `BumpCMapAddAlphaReflectT0T1` without `D` on the reflection; bump in tangent frame (light normalised, `BumpSpecMap`: light as interpolated, `(D + S − D S O.a) × V`), bump in world frame (`BumpCmap…`: normal not normalised, reflection by it); Direct3D 9's `pow` on the absolute value (`pow(|N·H|, p)`: the half vector behind the surface also lights). DX8 (`PS11_*`, branch `ps.1.2` of a DX9 card): normal as interpolated, light of the tangent frame passed by a coordinate or a colour (clamped to 0..1), **reflection computed per vertex** (`VS11_BLINNCMAP`), tables of the engine: `SpecularPowerMap` = texture 1024 × 1 `SPECPOWER<p>` (texel i = `(byte)(256 × (i / 1024)^p)`), `Normalizer` = cube 16 × 16 `CUBENORMALIZER` (0.5 n + 0.5) (`sub_5D1B20`). DX7: light per vertex on four components, specular per vertex added only with the bit 0x400, reflection per vertex, fixed stages (each clamped).
- **Omni registers** of a shader whose vertex constants have `OmniLight`, only when the scene has an omni switched on: c(72 + i) = (P, R²), c(B + i) = (C I², 1/R) with B = 136 in DX9, 84 in DX8 / DX7; DX9: `i0 = (n, 0, 1, 0)`; DX8 / DX7: registers beyond n set to zero; a mesh without the flag 0x4000000: "no light". Without an omni switched on, `i0 = (0, 0, 1, 0)` at the start of each view.
- **Vertex colour**: `D3DCOLOR`, the most significant byte being the alpha: the shader reads (r, g, b, a).

**What the port does** (`shaders.c`, `asm.c` new, `hlsl.c`, `gfx_vitagl_prog.c`, rfpc `vk_prog.c`).
- `feat_from_block` describes each file of the core from its `Define`s (DX9: `ps20_blinnDiffuse`, `…Spec`, `…SpecMap`, `…Cmap`, `…CmapSpec`, `…CmapSpecMap`, `…Bump`, `…BumpSpec`, `…BumpSpecMap`, `…BumpCmap`, `…BumpCmapSpecMap`, `ps20_noShade`; DX8: table of the 34 `PS11_*`; DX7: `vs11_gouraud*` / `noShade` / `nonDirectional` and the `Fixed*` stages); a name without a known block (internal) is still read by its name. `GfxProgFeat` carries the form (`SH_*`, 33 forms), the combination of the maps, the specular term, the bump's frame, DX8, DX7. The roles of the samplers are those of the block's `StageState`s and the UV pair of a stage is its rank.
- **The program's text is written only once**, in the common code (`shader_vertex_body`, `shader_pixel_body`, CG syntax); the Vita compiles it in CG, the PC turns it into GLSL through `#define`s (`float4` → `vec4`, `saturate`, `lerp`, the parameters towards its blocks). The two backends now only do the declarations, the reading of the maps (the cube in longitude / latitude on the Vita) and what Direct3D does after the pixel shader.
- Reading order of the GFX, creation according to `ShaderLevel`, sharing by entry point, `ShaderDowngrade` ignored: like the game. A valid shader that a machine cannot compile goes down to the material's lower level: line `~Refused Shader Level Down` of `port.h` (1 on both machines; the game would stop). `File=asm` / `File=hlsl`: base program (fixed pipeline).
- **Assembly** (`asm.c`): the text (conditionals already resolved) becomes an HLSL with the same registers, which the mods' path then takes. All the instructions of `ps.1.1` to `ps.1.4` and `vs.1.1` except `texbem`, `texbeml`, `bem` (the stage's bump matrix is not a register that the game fills) and `texm3x2depth`: refusal, lower level. The stages `SpecularPowerMap` / `Normalizer` of a mod shader read the engine's maps, made like it.
- Mods' path: `pow`, `log`, `sqrt`, `rsqrt` on the absolute value like Direct3D 9's instructions; the vertex's `COLOR` inputs put back in the order of `D3DCOLOR` (they were read b g r a on PC as on the Vita); the vertex's `i0` turned into a register of the port (c400) and the omni registers filled like the game (`hlsl_omni`); c4.z = float of the bump stage, c4.y = 0.
- Effects: two programs, the shaded system (`L0NONDIRECTIONALT0`: `V × sat(min(1, ambient × I) + sun × I²)`, radial linear fog) and `NoShade` (`L0NOLIGHTING`: Direct3D's fixed fog on the depth, the scene's mode).

**Checked** (PC, Brianza_JR, `race drive log track=Brianza_JR steps=1 nopad`, screenshots 1280 × 720 at frames 400, 700, 1000). The test word **`coreasmod`** (or `coreasmod=WORD`, only the blocks whose name contains WORD) makes the core's blocks be drawn by their own files of the game through the mods' path (HLSL compiled by glslang, `PS11_*` translated by `asm.c`): the same picture by the port's families and by the game's shaders.
| Level | Port's families against the game's shaders | ≤ 2 levels | > 8 levels |
|---|---|---|---|
| DX9 (`ShaderLevel` 3), before this work (families read by the name) | picture 1 | 98.81 % | 0.79 % |
| DX9, this work | pictures 1, 2, 3 | 99.91 to 99.95 % | 0.02 to 0.06 % |
| DX8 (`--ShaderLevel 2`), this work | pictures 1, 2, 3 | 99.85 to 99.89 % | 0.07 to 0.08 % |

  Half of the pixels beyond 8 levels are the port's frame counter ("N FPS", different from one run to the other), the rest isolated points on the distant cars. The comparison, family by family (`coreasmod=bumpcmap`, `coreasmod=l1cmapadd`…), found and had fixed: the `pow` on the absolute value (bodies, band of the grandstands' roof: up to 37 levels), the per-vertex reflection and the clamped light of DX8, the order of the `LERPALPHA` blend of DX8 (grass), the engine's tables and the sharing of the entry points (tyres and specular materials of DX8, 42 % of the picture differed), and two faults of the mods' path (above: `pow`, colour `D3DCOLOR`, the grandstands' fences went from blue to orange).
- All the programs that `shaders.c` can describe compile in GLSL (`TestAllPrograms=1`: 246 descriptions, 0 failures); in Vita3K (Brianza_JR, the profile's series: RallyWorld), 34 CG programs made, no refusal, picture right; `prof:` cost of the drawing 1.85 to 2.4 ms per frame, mirror 0.74 to 0.91 ms (Vita3K, whose times are not those of the console; the added formulas are a few operations per pixel, without an extra map or varying).

**Remaining differences**:
- `L2TwoTonePaintT0`: its nine "Special1" registers are never written by the engine, its picture depends on the previous draw: impossible to reproduce outside the engine; no installed material takes it; the port keeps the specular form.
- DX8: the power table is computed directly (`pow`) in our programs (gap of at most 1/255 and of the table's filtering); a mod shader reads the real table.
- UV pair of a rank higher than 3 (a stage 4 or 5): the fourth pair of the file (the game declares at most four).

### A big mod's shaders: files below ShadersDir, every block, every define, entries named by a macro (the game's rule) (28 November 2026, `spec_shaders_restes.md` §2, points 11 and 12)

rFactor Shift Street Ultimate Renewed (one zip of 48.9 GB in the game's `Mods` folder: 1,330 cars in its series, a
`ShadersDir` of its own, `GAMEDATA\SHARED\SSTR\`, with 18 GFX and 468 blocks) runs in the real game; in the port
almost every car was drawn without its specular, bump or reflection (most cars without any reflection, the Nissan
Qashqai 2010 all black, the Mitsubishi Eclipse's interior a flat grey). The test word `matsurvey` (section 5) gave the
causes car by car.

**What the game does** (read again in the exe, copy `p2_sstrsh`; spec §2, points 8, 11 and 12):

- Every file of the shader load (a GFX the `ShadersDir` lists, a member of `coreshaders.mas`, a block's `File=`) is
  opened by the game's general file opener (`sub_5DE270`): the name as written, from the game's folder, then below the
  search path the load adds (`ShadersDir`, `sub_5FB460`, `sub_5CA540`), then in the MAS open then. The folder and the
  name are joined and handed to `fopen`: a name may hold sub-folders, with `/` or `\` (`File=SRPL_ShaderPack/L25/
  SRPL_L25_TERRAIN01.VSH`).
- The blocks are a list without a bound; a stage's `Define` lines are handed whole to the compiler; the compiler's
  preprocessor replaces the macros before the entry is looked for (an entry written `MAINFUNCTION(...)` with
  `Define=(MAINFUNCTION, <entry>)`).
- A file not found or a shader refused stops the game at its start (point 8): a mod the game runs has every file and
  every shader the port reported missing or refused.

**What was wrong in the port** (the user's `shaders.txt`, then `matsurvey` on `main`):

- the block table held 256 blocks: "256 shaders (256 from mod GFX)", so the core's 120 blocks and the mod's own
  `SSTR_ShaderPack` were unknown; 41,224 of the cars' 41,662 materials (1,329 cars of 1,330) fell to level 0
  (`L0DiffuseT0`);
- a `File=` with a sub-folder was looked for as one name of `ShadersDir`: "not found" (the SRPL, SSTR and `SRW/`
  blocks; 908 materials of 136 cars among the blocks the table held);
- a stage's defines were cut at 255 bytes (the SRPL and ANT blocks have 12 or 13, up to 353 bytes): glslang read
  "#defin" or a define that swallowed the next line ('rfv_sm' unknown); the entry named by a macro was not found by
  the analysis (`hlsl.c`): no alpha test, no fixed fog, no `D3DCOLOR` order for the vertex colour (132 materials of
  52 cars refused by the compiler).

**Ported** (`shaders.c`, `hlsl.c`, `hlsl.h`):

- `shaders_read_file`: the name resolved segment by segment (`resolve_from`) below the game's folder, then below
  `ShadersDir`, then in the core MAS; the GFX the folder lists and the core's members are read through it (a loose
  file of a core member's name comes first, as in the game). The shaders are read once, from the game's folder: a
  first load that does not know it (a car whose GEN is not found) no longer leaves the run without shaders.
- The block table grows while the GFX are read (`g_defs`; a mod program's state one entry a block, `ModProg`), and a
  stage's defines are a string of their own length (`ShDef.vs_defs`, `ps_defs`).
- `pp_run` also replaces the object-like macros in the lines of code it keeps (the GFX's defines and the text's own,
  as defined at each line; the replacement read again without the names being replaced; numbers, strings and comments
  as they are; a function-like macro, or a value cut or continued, left to the compiler): the text the analysis reads
  is the one the game compiles, and the one glslang and the console's CG compiler then read.
- `spin_showroom.c` `find_root`: a car below the port's game folder (`plat_game_root`) takes that folder as its game folder; a
  game folder without `Config.ini` inside another installation took the outer one's `ShadersDir` and `VehiclesDir`.
- **A sampler's addressing** (`spec_shaders.md` §1.3, point 5): a block's `SamplerState=(n, U, V, W)` is the addressing
  of sampler n (stage n of the level); the port sampled every map with its texture's own (stage maps repeated). The
  SRPL and SSTR paints read a lookup table (`Shading<N>_<material>.Tga`, sampler 4, U clamped) at
  u = dot(reflection, light) clamped to 0..1: repeated, its two ends were blended at u = 0 and half of the specular
  peak lit every surface facing away from the light (the Ferrari 458 GT3 white; 1,017 materials of 454 cars are drawn by
  such blocks). `ShDef.saddr`, `RMat.addr` (the Clamp and Mirror ones), `shader_bind_lit` gives a mod program's sampler
  sN that of stage N; `gfx_prog_maps` takes an addressing per map (`GFX_ADDR_SET`); PC: a sampler of the table per base,
  bias and addressing (`vk_tex_sampler_addr`); Vita: set on the texture like its bias (`gfx_vita_tex_wrap`), its own
  given back for a draw without one. The port's families keep their maps' own (the core's only Clamp samplers of
  materials are the DX8 specular power map, which they compute).

**Checked** (PC, a window of 1,280 × 720, sound at 2 %, a test folder of junctions to a clean 1.255 and to the mod's
`Mods` folder; `matsurvey` on the series' 1,330 cars, before = `main` 82f1649 with the test word, after = this work;
the surveys, the pictures and the user's logs kept outside the repository, `captures/sstr_shaders`):

| Cause (cars / materials) | before | after |
|---|---|---|
| a shader name no block of the `ShadersDir` holds | 1,329 / 41,224 | 67 / 291 |
| a mod shader's files not found | 136 / 908 | 0 / 0 |
| a mod shader refused by the compiler | 52 / 132 | 0 / 0 |
| drawn without a program | 0 / 0 | 0 / 0 |
| materials asking for a reflection, drawn with one (of 20,052) | 197 | 19,949 |
| cars that lose at least one reflection | 1,329 | 15 |
| texture files not found (cars / maps) | 104 / 171 | 105 / 232 |
| stages of a mod program no sampler of the port reads | 0 | 3 / 9 stages |
| materials drawn with an earlier GMT's definition (cars / materials) | 687 / 2,385 | 687 / 2,385 |

- `shaders.txt`: 618 blocks (468 of the mod), the 468 compiled on the PC, none refused, no entry or file not found.
- The 291 materials left name blocks no GFX of the series' `ShadersDir` defines (`L2BUMPSPECMAPT0SHADOW`,
  `L2CMAPSPECMAPFRESNELT0`, `L2NOLIGHTINGVIEWERALPHAT0`...: they are in other folders of `Shared`): the game falls to
  their lower level as well. More maps are "not found" after because the materials are drawn at their level again and
  read its stages; 71 of the 125 names are in no file of the archive or of the game, the others are members of
  other cars' MAS files (`BLACK.TGA`, 52 cars) or PNG pictures (below).
- The Ferrari 458 GT3 (`GT3\Teams\Ferrari_458_Italia_GT3`): its body white with the files found and the table repeated,
  its livery and reflection with the table clamped. The stock installation, pixel for pixel against `main`: Brianza_JR at
  6 and 9 s (`wseed=7`), the same through the mods' path (`coreasmod`), the showroom (OWChallenge06); 0 pixels differ
  (a run of the showroom's menu video may show another frame: 10 % of the backdrop within 6 levels, also between two
  runs of one program).
- The showroom's pictures, before and after: the Qashqai 2010 (its first skin, `Skins\Qashqai_Black.dds`, a black map:
  the game's first entry, its `DefaultLivery` being in `Teams\`, spec_modeles_voiture 6.4.2), black and flat before,
  its body, grille, lamps and wheels shaded after; the SRW Eclipse: its interior drawn at level 0 with
  `MC12_INTERIOR.DDS`, a map of another car that is in no file (grey), now `L2FresnelBump` with its own maps; the
  Fast and Furious Eclipse, its paint's reflection back.

**What remains** (`docs/ROADMAP.md`, "A big mod's shaders and materials: what remains"):

- a mod program's sampler `sN` reads stage N of the level whatever its type (spec §3, point 4); the port binds a
  mod's maps by its roles (the base and three detail maps, one specular, one bump, one cube): a seventh stage, or a
  second bump or specular map, is not bound (3 cars, 9 stages: the SSTR `GENERIC...T1N1` block's second normal map;
  on the tracks the SRPL skid and terrain blocks, which have up to five specular or seven diffuse stages);
- PNG maps: the game reads a stage's picture with D3DX (`sub_5F3BF0`: `D3DXGetImageInfoFromFileInMemory`,
  `D3DXLoadSurfaceFromFileInMemory`), which reads PNG; the port reads no PNG of the game's files (5 cars, 32 maps:
  Camaro Z28, BMW M4 F82, Focus RS 16, MX-5 ND, Charger Hellcat): D3DX's format for each kind of PNG to measure first;
- the Ferrari 360 Modena's headlight showed a red ring (done the same day, next section: its glass is the
  `GENERIC_GLASS` that `wccarbody.gmt`, a mesh the game loads without drawing it, defines first; the red discs of
  `360M_LIGHTS_SPINNER.DDS` were the base map of the 360's own later definition);
- the Vita: the mod's 468 blocks are made when the shaders are read, as on the PC; not tried on the console.

### The SSTR showroom: the materials of the meshes kept undrawn, and the shadow's word `DYNAMIC` (the game's rule) (28 November 2026, `spec_materiaux_textures.md` §1.1, `spec_ombres.md` §1.2, §2.4, §6.2)

Three SSTR cars the user reported, all three right in the real game (his check of 28 November 2026): the Nissan
Qashqai 2010 and the Mercedes C63 AMG Black Series (`C63AMGBlack`, `C63AMGBlack2`) dark in the showroom, the Ferrari
360 Modena 1999 with a wrong picture on its headlights (red discs) and its speedometer.

**What the game does** (copy `p2_sstrsh`):

- **The registry of materials counts the meshes it does not draw.** The instance's reader (`sub_5DFD30`) loads each
  `MeshFile`'s GMT (`sub_5D4E20`, which registers its materials by name, first definition kept) before it reads the
  line's other keys; `Render=` / `Visible=` other than `TRUE` only set the mesh's flag 0x1000000 (not drawn). So a
  mesh written `Render=False`, one of an instance written `Render=False`, a `ShadowObject` kept and the showroom's
  `COCKPIT` / `MIRROR` instances (switched off after the loading, `sub_4CD6F0`) define their names for the meshes read
  after them. Many SSTR GENs start with `MeshFile=wccarbody.gmt Render=False`, the series' `shared.mas` one, which
  defines `WCCARBODY` (the SSTR car paint), `GENERIC_GLASS`, `GENERIC_GLASS_BLACK` and `GENERIC_WINDOWS`.
- **A shadow reaches the moving receivers only when written `DYNAMIC`.** The pass (`sub_601420`) hands a shadow the
  scene's list of moving receivers only when the shadow has the flag 0x10000000 and the scene the bit of its category
  (0x40000 for a fixed shadow, 0x80000 for a moving one); `sub_5D5640` tests the flag again. The GEN reader sets that
  flag from the word `DYNAMIC` alone (`sub_5DFD30` → `sub_5D48D0` → `sub_5D6EA0`). The showroom's scene has both bits
  (0x4F0000, `sub_505820`); its floor and the car's top instance are `Moveable=True` (every installed showroom scene
  and spinner GEN), so a car written `ShadowCaster` / `ShadowObject=(TRUE or STATIC, ...)` casts nothing in the
  showroom: no shadow and no blob on the floor, none on itself. A shadow projector has no owner (+0x12C written only by
  the `Projector=` reader `sub_5DF080`), so a car written `DYNAMIC` whose body receives takes its own map and blob.

**What the port did**: it did not load a mesh written `Render=False` (nor a switched-off instance's), so the car's own
later GMT kept its definition of those names; and it drew every showroom car's shadow on the floor and on the car's
receiving parts, whatever the word. The Qashqai (`ShadowObject=(Static, ...)` with `AmbientShadA.dds`) and the C63
(`ShadowObject=(true, ...)`) have receiving bodies: their own map and blob darkened them (the Qashqai's bonnet with
the `Qashqai_Cafe_Latte` skin: RGB 20, 18, 17 before, 97, 101, 103 after). The 360's `360M_WINDOWS.gmt` and
`360M_CPIT_INTERIOR.gmt` define `GENERIC_GLASS` with `360M_LIGHTS_SPINNER.DDS` (red discs) as its base map, and
`GENERIC_WINDOWS` with `BLACK.TGA`: the glass of its headlights and of its dials drew those discs; the first
definition, `wccarbody.gmt`'s, is clear glass (`COMMON_GLASS01_DIFFUSE.DDS`, the SSTR glass program).

**Done** (`spin_gen.c`):

- `parse_gen` / `load_vehicle_run`: such a mesh is requested (`MeshReq.reg`, `reg_only` when only for that) and its GMT
  loaded for the registry alone (`matreg_mesh`), in the GEN's order; a `ShadowObject` thrown away (no shadow made, not
  `CollTarget`) still is not (`spec_modeles_voiture` §3.4).
- `room_shadow_pass`: the scene's moving receivers (`SpinPart.recv_mobile`: a scene mesh in a `Moveable=True` instance,
  a car part whose top instance is `Moveable`) take the car's shadow only when its line says `DYNAMIC`. A fixed
  receiver of a showroom scene (none installed) is drawn whole as before, without the per-triangle tests.
- Test words for these pictures: `vehs=A+B+C` (`vehstep=N`) the showroom's cars in turn, as a player goes through the
  list; `skin=NAME` a skin of the showroom's car picked as the list does. `matsurvey` gives two more causes: a cube
  stage whose file is not a cube map, and each car's showroom shadow (its word, its own receiving parts).

**Measured** (SSTR series, its archive read first as in the user's game, the game's menus (`~Mod Menus`
0); pictures kept outside the repository, before = `main` 10b0954 with the two test words, after = this work):

- The showroom: the Qashqai (first skin `Qashqai_Black`, and `Qashqai_Cafe_Latte`) and both C63 dark before, their
  paint, glass and reflections after, without a shadow on the floor; the 360 its glass headlights (housings and lamps
  seen through) and its paint from `WCCARBODY` (darker, blue-grey), its shadow on the floor as before (`Dynamic`).
- The session (Brianza_JR, `wseed=7`): the 360's cockpit without the red discs on its dials' glass (its dials still black discs: the face's rule, next section); the Qashqai's
  body drawn with the `WCCARBODY` of `wccarbody.gmt` (its black skin, glossy) in place of its bodywork's own definition
  (brown); the C63 the same.
- `matsurvey`, the series' 1,330 cars: materials drawn with an earlier GMT's definition 2,385 (687 cars) before,
  3,846 (1,044 cars) after; showroom shadows written `DYNAMIC` 592 cars (26 with own receiving parts, which take it),
  written `TRUE` / `STATIC` 70 cars (56 with own receiving parts); cube stages whose file is not a cube
  map 702 in 206 cars (`REFLECT.TGA`, `BLACK.TGA`, `SPECULAR.TGA`, `CLIO13_CUBEMAP_TIRE.DDS`... on a cube stage: the
  port draws them without a reflection; the game's rule for such a file is not read yet). The 1,466 drawn
  materials (673 cars) that take an earlier definition since the change are `WCCARBODY` 580, `GENERIC_WINDOWS` 237,
  `GENERIC_GLASS_BLACK` 226, `WCWINDOW` 141, `WCEXTRA1` 64, `GENERIC_GLASS` 57, `GENERIC_LIGHT_GLASS` 46,
  `GENERIC_CARBON` 42 and a few others, 840 of them (539 cars) with another base map; none lost one. The maps not
  found went from 232 (105 cars) to 167 (44 cars): definitions whose maps no file holds are no longer drawn.
- The installed series (OWChallenge06, NSCRS06, RALLYWORLD4, F1_2000_RVR, Panoz, SRGrandPrix05, AE86CLUB,
  Lienz2006): `matsurvey` the same before and after (no drawn material takes another definition; every showroom
  shadow written `DYNAMIC`); Brianza_JR at 6 and 9 s (`wseed=7`), the same through the mods' path (`coreasmod`) and
  the OWChallenge06 showroom: 0 pixels differ.
- The SSTR `GameData/Shared/coreshaders.mas` (read since the series' archive is read first) holds the game's 102
  members byte for byte, plus 12 (`FRESNEL.GFX`, `CBUMPSPEC.GFX`, `LIGHTFLARE.GFX` and their programs: families
  `L2FresnelCubeMapSpecMapT0`, `L2FresnelCubeMapSpecAddT0`, `L2BumpSpecMapT0Custom`, `L2BumpSpecT0Custom`,
  `L2SpecularMapT0Custom`, `L2LightFlare`, `L2LightFlareHeadlights`); none of the three cars' GMTs names them.

**To look at in the real game** (`docs/ROADMAP.md`): in the Shift Street showroom, is there a shadow under the Qashqai
or the C63 (none by this rule) and one under the 360 (yes)? In a session with the Qashqai's black skin, is its body
black and glossy?

### The showroom's sky, drawn as every view's (the game's rule) (28 November 2026, `spec_ciel.md` §2.3, §2.5, `spec_interface_restante.md` §5.2)

The user's picture of the port (28 November 2026): in the Shift Street showroom (the series' archive, the yellow
Alpine A110 no. 22), the menu's orange picture showed through the sky behind the trees, an orange and brown band
streaked vertically where the sky should be. The series' showroom shows its sky in the real game.

**What the game does** (copy `p2_showroombg`):

- **The showroom is drawn by the engine's own drawing of a scene**, as the race's view is. Its widget (`sub_500C90`)
  sets the view's rectangle and calls `sub_5E91B0` (the race's display widget, `sub_4C8510`, calls it too), which
  draws each scene (`sub_5EAF70`) and each of its views (`sub_5EAB50`) through the renderer's buckets (`sub_6017A0`):
  the view's clear (`sub_5FF900`), the sky's buckets 0 and 1 (the materials with 0x100) without the depth test between
  planes of 1 m and 10,000 m whatever the view's `ClipPlanes`, then the view's planes and its depth test for buckets 2
  to 7.
- **With `Clear=False` the view keeps what the page drew under it.** Every showroom scene a series uses (the game's,
  RallyWorld's, rF3's, F1_2000_RVR's, SSTR's) says `Clear=False`: the menu's picture stays where the scene draws
  nothing. The user's picture of the real game's Panoz showroom (26 November 2026,
  `captures/cockpit_rain_showroom/real_game/`) shows the series' picture around the turntable, as the port draws it.

**What the port did**: `spin_draw` drew every part of the showroom's scene with the view's planes and its depth test,
the sky with the rest. SSTR's showroom (`GameData\Vehicles\Shift_Street\Vview.scn`, the series' `VehiclesDir`:
`ClipPlanes=(0.05, 850.00)`, `NKP_SHOWROOM_V.MAS`'s `crema2.gmt`) has a `SKY` material (flags 0x68900903,
`L2DiffuseT0lerpT1`) on a dome whose vertices lie 309 to 1,336 m from the scene's origin: the view's far plane cut the
dome's lower part, and the series' orange picture showed there, on every side the turntable shows.

**Done** (`spin_showroom.c`): `room_sky_buckets`, before the opaque parts: the parts whose material has 0x100 (the rule is the
material's, the car's parts as the scene's), the opaque ones then the blended ones, without the depth test and
writing no depth, between planes of 1 m and 10,000 m (the programs' projection and the fixed pipeline's far plane, as
the track's sky in `track.c`); then the view's planes and its depth test again. `draw_pass` leaves them out of the
other passes (its argument `sky`). Nothing changes for a showroom without a sky material.

**The showroom's dark band (24 November 2026)**: not the same cause. The black bar and the grey strip between the left
panel and the showroom (from 0.186 to 0.207 of the width) are the game's own art, the overlay `static_overlay` of the
main layer (`UI.OSC`, layer `MAIN`), drawn over the showroom: the user's picture of the real game's Panoz showroom has
them at the same place as the port's at the same window's proportions.

**Measured** (a test root of the stock game with the `Mods` folder, `~Mod Menus` 1, windows of 1,280 x 720; pictures
kept outside the repository, `captures/showroom_background/`):

- Every showroom scene read (the game's, RallyWorld's, rF3's, F1_2000_RVR's, SSTR's 30): materials with 0x100 only in
  SSTR's `Vview.scn` (the one its series uses) and in two of its sub-folders' (`F1LRCLUB2013`, `F1RFT2011`: `SKY.gmt`
  out to 316 m, far plane 150 m), which the game does not read (`<VehiclesDir>vview.scn` alone).
- SSTR's showroom: the A110 at 0, 90, 180 and 270 degrees of the turntable, the S13 at 30 and 300, the Viper GTS at
  200, the BMW M4 at 330: the menu's picture through the horizon before, the sky and its clouds after; the pixels that
  differ are the sky's, and the bottom bar's help line, which differs between two runs of one build too.
- The game's showroom (OWChallenge06 at 150 degrees; Panoz, the Esperante at 210, 1,600 x 658), RallyWorld's: the same
  to the pixel (OWChallenge06: the menu video's frame, up to 6 levels apart, also between two runs of one build);
  Brianza_JR at 6 and 9 s (`wseed=7`), the same through the mods' path (`coreasmod`): 0 pixels differ.

**To look at in the real game** (`docs/ROADMAP.md`, "The showroom's sky against the real game"): in the Shift Street
showroom, the yellow Alpine A110 no. 22 (`110022.veh`) turned until the test track's trees are behind it: the sky
there (its clouds, its colours, how bright) against the port's.

### A track's own shaders: the GFX files beside its scene (port choice) (16 December 2026)

**What the game does**: its shaders are read once, at the start of its rendering, from the series' `ShadersDir` (the
GFX the folder lists, then `coreshaders.mas`; "A big mod's shaders: files below ShadersDir, every block, every define,
entries named by a macro (the game's rule)"). A track that brings a shader of its own needs its GFX copied into the
`ShadersDir` of every series it is driven with: a series has its own (`GAMEDATA\SHARED\SSTR\`, `RW\`...), and a
track whose GFX is missing there has its materials drawn at their lower level, without the shader.

**The port's choice** `~Track Folder Shaders` (1 on both machines; 0 as the game; read when a track loads): the GFX
files beside the track's SCN are read at its load (`shaders.c` `shaders_track_gfx`, from `track_scn.c` `parse_scn`
after `shaders_init`), after the series' `ShadersDir` and the core's: a shader name already known keeps its block (the
first block of a name wins, the game's rule between two GFX), the others are added, and their mod shaders compiled
then, at the load, as those of `ShadersDir` are at the start ("shaders: X beside the track's scene: N shaders added",
then the usual "shaders: mod ..." lines in `shaders.txt`). A block's `File=` is found as every shader file is (the
game's folder, then `ShadersDir`, then the core MAS). The blocks added stay until the series' shaders are let go of
(`shaders_series_reset`, `~Series Refresh`): another track that loads later finds them known, and the first track's
block of a name keeps it. So a track carries its shaders in one copy, beside its scene, for every series.

The table of blocks keeps a pointer for each block, allocated on its own (`def_add`; a block's place in `ShDef.index`):
the table grows at a track's load while the mod shaders read before keep the address of their block (`HlslShader.def`).
Without a GFX beside the scene nothing changes: the blocks, their order and the programs are those of `ShadersDir`.

### The SSTR 360's paint and dials, and a cube stage's 2D file (the game's rules) (28 November 2026, `spec_shaders.md` §13.2, `spec_aiguilles.md` §1.1, `spec_materiaux_textures.md` §9.2)

The user's pictures of the real game: the Ferrari 360 Modena "Argento Nuerburgring" in the Shift Street showroom, a
bright blue silver with sharp reflections, where the port showed a dark matte slate; its cockpit, its dials' art
(black faces, white figures, the red "RACE" button) under the needles, where the port showed black discs; the Nissan
Qashqai 2010 in a session, black and glossy.

**What the game does** (copy `p2_sstrsh`):

- **The light's direction is a unit vector.** The light's setter (`sub_5EE5C0`, called by the SCN's `Light` reader
  `sub_5DEA20`) normalizes the direction it is given, and the materials' block of light (vertex c14, pixel c2) holds
  it. SSTR's showroom writes `Dir=(-0.326, -0.326, 0.186)`, of length 0.50.
- **A dial's face keeps its picture's alpha.** The face is an A8R8G8B8 render target (`sub_5F0830`) that receives the
  file's picture with its stage's keys; the cockpit material reads it through its own alpha test (its keyed stage) or
  blending, so the meshes behind a transparent face show. SSTR's shared `TACHO_COCKPIT.TGA`, `SPEEDO_COCKPIT.TGA` and
  their kin are wholly transparent: the 360's dials are its interior map's art, drawn by the panel behind the faces.
- **A cube stage's file that is not a cube map.** A `CubeMap` stage makes a cube texture whatever its file
  (`sub_5D1B20`, `sub_5F1BB0`), in the file's format, never made DXT (`sub_5D0FD0`). `LoadDDSImage` (`sub_5F2CF0`)
  copies a file's faces only when it is a cube map; a 2D DDS has the cube filled with the constant 0x00FF00FF, read as
  (1, 0, 1, 0) by the engine's callback `sub_5EFCE0` (`D3DXFillCubeTexture`): magenta of alpha 0 in a format with
  alpha (DXT3, DXT5...), of alpha 1 without, transparent black in a DXT1. A picture (TGA, BMP) is read into face +X
  only (**M** on the other faces).

**What the port did**: it gave the showroom's direction as written to the mod shaders (its own families normalize
theirs), so the SSTR paints took half their diffuse light and never reached the high end of their shading table; it
made every face texel of alpha under 255 an opaque black (a choice of its first version), hiding what lies behind a
transparent face; it refused a 2D file on a cube stage and bound its black cube.

**Done**:

- `spin_showroom.c` (`spin_draw`, a small change): the showroom's frame normalizes the light's direction, as the track's
  already did.
- `cockpit.c` (`settle_background`): the face keeps its picture, its opaque black and magenta texels made transparent
  black (a keyed stage's rule; a stage without the key draws them black all the same, its material having no test).
- `glview.c` (`glview_upload_cube_stage`), `spin_textures.c` (`upload_cube`), `track_textures.c` (`load_cube`): a 2D DDS on a cube
  stage becomes the game's filled cube (1 x 1: one colour samples the same at any size); a picture keeps the black
  cube. `matsurvey` tells the two cases apart.

**Measured** (pictures kept outside the repository, before = `main` c1db875, after = this work):

- The 360 in the showroom at the real picture's angle (turntable at 230 degrees): its door RGB 56, 60, 64 before,
  84, 90, 96 after (the real game's picture 99, 112, 125), its bonnet 69, 80, 88, then 86, 98, 107 (95, 109, 121); a
  blue silver with its highlights; the Qashqai's and the C63's paint glossier. In a session nothing changes (the
  track's frame already normalized the sun's direction): the Qashqai's black body the same before and after.
- The 360's cockpit: its dials' art under the needles, black faces and white figures (pixels above 60 in its
  tachometer 0.9 % before, 3.7 % after, 4.0 % in the real game's picture); the Qashqai's dials too. 69 of SSTR's 984
  cockpit infos with dials name the shared transparent faces. The rest of the cabin stays darker than the real game's
  picture: the port's own sun shadows (`~Dynamic Shadows`, 1 on the PC; with `opt=Dynamic_Shadows=0` the 360's roof
  console 50, 53, 59 instead of 18, 22, 33); the game has no such shadow.
- The cube stages (`matsurvey`): SSTR's 702 stages of 206 cars whose file is not a cube map are 353 2D DDS (129
  cars), now the game's filled cube, and 349 pictures (96 cars), still without one; RallyWorld's 144 of 81 cars, 139
  DDS (76 cars) and 5 pictures. Most of those DDS are DXT1 (transparent black: what the port drew); a DXT3 or DXT5
  turns magenta: RallyWorld's Megane Trophy, its headlights' glass (`MEGANETROPHY_HEADLIGHTSGLASS.DDS`), and the Audi
  quattro of Group B (`AudiA2`), its rims' edge and its antenna (`chmetal.dds`).
- The stock installation against `main`: Brianza_JR at 6 and 9 s (`wseed=7`), the same through `coreasmod`: 0 pixels
  differ; the OWChallenge06 showroom 3 pixels by 1 level (its direction normalized before the view's own
  normalization: rounding); the cockpits of OWChallenge06, SRGrandPrix05, Panoz, F1 2000 and RallyWorld identical;
  NSCRS06's and AE86CLUB's small gauges lose the black squares around them (their faces' transparent corners, the
  dashboard behind them now, by the face's rule).

**To look at in the real game** (`docs/ROADMAP.md`): the NSC's (NSCRS06) and the AE86's small gauges round, without a black
square around them; RallyWorld's Megane Trophy, a magenta tint in its headlights' glass, and the Audi quattro of
Group B, the edge of its rims and its antenna pink (the filled cube of a DXT3 file); the 360's cabin, whether the
port's own sun shadows should stay (`~Dynamic Shadows`, a port choice).

### The SSTR cars of 28 November 2026 (evening): pink trims, the M4's tail lights, the Viper's rear, the Panoz's caliper (the game's rules) (28 November 2026, `spec_materiaux_textures.md` §2.1, §9.3, `spec_modeles_voiture.md` §3.6, §3.9, §5.2, `spec_placement.md` §3.1)

Seen by the user in the port, the mod right in the real game: SSTR's Nissan Silvia S13 InitialD and Laurel C33 with
bright pink trims (windows, pillars, headlamps, sills, wheel arches); the BMW M4 F82's tail lights dark, without their
pattern (red with it in the real game's picture); the Dodge Viper GTS ACR 1999 on a track with its rear wheels bare
behind its body and a red piece floating beside it; the stock Panoz Esperante's rear caliper turning with the
steering.

**What the game does** (copy `p2_sstrpink`, and `d3dx9_30.dll` measured as a black box with
`D3DXGetImageInfoFromFileInMemory` on probe files, no code of the DLL read):

- **A PNG is a picture** (`spec_modeles_voiture` §5.2): D3DX reads it as it reads a TGA (RGB as X8R8G8B8, RGBA as
  A8R8G8B8, grey L8, grey with alpha A8L8, a palette P8, 16-bit grey L16). The M4's lamps, badges and rims are PNG
  files of its MAS.
- **One registry of textures by name, whatever the stage's type** (`spec_materiaux_textures` §2.1): `sub_5D1B20` finds
  a stage's name (`sub_5D8930`) and takes the texture as it is; only the first creation, in the order the meshes load
  (`sub_5DB570` -> `sub_5D86F0`: each primitive's material once, its drawn level's stages in order), looks at the
  stage's type (11, `CubeMap`, makes a cube). A cube stage whose name a 2D stage created first samples that 2D
  texture, which Direct3D samples at the direction's x and y: SSTR writes the same file in a material's stage 0 and
  its cube stage (`RUBBER_TRIM`: `BLACK.BMP` twice, served by `CMAPSD1.MAS`'s `BLACK.DDS`, a 2D DXT5; the Laurel's
  `1.DDS`, `UNDERBODY.DDS`, `PLASTIK.DDS`), a cheap way to have no reflection.
- **An instance's meshes are drawn in one pose** (`spec_modeles_voiture` §3.9): each `MeshFile` poses its instance with
  its GMT's header (place at 0x13C, angles at 0x148; `sub_5D4A10` -> `sub_5D2F00`), the block's last one wins, a GMT's
  vertices being in its own frame. The root's pose is the car's at each frame (`sub_58D890`, the showroom's
  `sub_4CD250`). The tyres and spindles, found by their exact names (`sub_5D3370`, §3.6), are centred by the tyre's box
  (`sub_58B2B0`, the spindle by the same amount) and placed at the wheel at each frame (`sub_588E20`, `sub_588D50`): a
  spindle is drawn in its tyre's frame.

**What the port did**: it read no PNG of the game's files (the M4's tail lights drew without their map, the
`L2CMAPSPECADDT0` program adding its reflection on a black base); it kept the cube maps under their own key and made a
cube stage of a 2D DDS the game's filled cube (magenta of alpha 0 for a DXT3 / DXT5 file: the pink); it drew each mesh
where its own matrix put it, so a mesh whose pivot was not its instance's was drawn elsewhere: the Viper's rear wheels
(`DOD_SRT10_WHEEL_LR_LODA.GMT`, pivot 1 m behind, in a block whose last mesh, the red caliper, is at 0) 1 m behind the
car with their calipers turning about them (the red piece), the Panoz Esperante's `RFSPINDLE`, which holds the left
rear caliper (`EspCoupe_Upgrades.gen` and its five kin: `MeshFile=<LRSPINDLE>`), drawn at the rear and turned about
the front right wheel, SSTR's Red Bull F1 of 2014 to 2016 without tyres in the showroom; and any instance whose name
began with `LF`..`RR` and `TIRE` or `SPINDLE`, or any mesh written as a `<LFTIRE..>` token, turned with a wheel.

**Done** (one commit each):

- `image.c` (`decode_any`, `png_kind`, `png_alpha`, `image_file_alpha`, `image_auto_dxt_format`, `image_level_size`,
  `image_cap_levels`): a PNG read with `png.c` as D3DX reads it.
- `spin_textures.c` (`tex_kind_mesh`, `tex_kind_of`, `upload_cube_2d`), `track_textures.c` (`track_tex_known`): the kind of each name's
  texture is its first creation's (the scene's registry before the load); a cube stage whose name's texture is 2D gets a
  cube made from that picture, each texel the picture at the direction's (x, y), in the stage's addressing; one colour
  gives that colour (a cube file that a 2D stage created: the game's filled colour).
- `gmt.c` (`gmt_head_pose`, `gmt_layout`, `gmt_pose_rows`), `spin.c` (`GenBlock`, `parse_gen`, `gen_poses`, `lay_mv`):
  each block's pose (its last GMT's header, read from the file's first bytes, decrypted on a copy; or its `Pos=` /
  `Orient=`), and each part's move to it, applied to its model-view when it is drawn (the race, the showroom, the
  shadows, the reflections); the root's meshes without their pivot; a race model's tyre and spindle in the tyre block's
  place, the wheel turned about the tyre's centre where it is drawn (`wheel_draw`). What the load reads from the meshes
  (feelers, hull, pieces, the wheels' centres, the placement's front, the lamps) keeps their own layout: the
  simulation does not change.
- `spin_load.c` (`game_corner`): a race model's wheels are the first instances of the exact names `LFTIRE`..`RRSPINDLE`
  under the root (the AUX..TIRE ones as before); the showroom tilts `LFTIRE`.. and `LFTIRE_n` as before.
- `matsurvey` gives each cube stage's kind ("its name's texture is 2D..."), and with the new word `matrace` loads each
  car's race model too: the meshes laid out in their instance's pose, by mesh, instance and move.

**Not followed** (measured, left for a decision; `docs/ROADMAP.md`):

- **The physics' wheel centre** (`spec_placement` §3.1): the game's is the tyre instance's origin after its centring
  (its pose, the box of its meshes in their own frame, x moved by `WheelOffsets`); the port's, the box of the
  instance's largest mesh where its own pivot puts it, without `WheelOffsets`. The same for most cars; 114 stock VEHs
  differ by 5 cm at most (Panoz 56, NationalStockCar 34 by its `WheelOffsets`, Hammer 23, PaceCar 1), the Viper GTS
  ACR by 1 m at its rear: in a session its rear wheels, drawn at the physics' hubs, still stand 1 m behind the car
  (the red piece and the showroom are right). Written and tried (local branch `fix/sstr-cars4-wheelcentre`): the
  smoke changes (`4d13d4e6925a` instead of `8dbc545ff42e`: the pace car `Hammer_PC`'s wheels move by 3 to 4 cm).
  Followed since 29 November 2026 (next section), the user having seen the Viper's rear wheels under their arches.
- **A parent's pose**: the game composes it (`sub_5D3620`); the port draws each block in its own pose, as `track.c`
  does. The SSTR 360 Modena's race GEN closes its steering wheel's block with a `}` followed by a tab, which closes in
  a car's GEN (read on 2 December 2026, section "A car's GEN as the game's copy holds it"): its body parts and wheels
  are the root's, and stay in place when it steers, as the user saw in the real game (28 November 2026). Until
  2 December 2026 the port kept them under `WHEEL` (pivot 0.75 m from the origin) and drew them in place only because
  it does not compose.

**Measured** (pictures in the evidence folder, kept outside the repository; before = `main` b2a2593):

- `matsurvey` on SSTR's 1,330 cars, before and after: maps not found 14 cars and 43 maps → 9 and 11 (the 32 PNG
  maps of 5 cars: BMW M4 F82, Camaro Z28, Focus RS 16, MX-5 ND, Charger Hellcat); cube stages whose file is a DDS that
  is not a cube map (the filled cube) 129 cars and 353 stages → 51 and 105, a picture 96 and 349 → 57 and 235: the
  others take their name's 2D texture, 164 cars and 385 stages; 2D stages whose name's texture is a cube, 59 cars and
  88 stages (counted, drawn with their own map). Meshes laid out in their instance's pose: in the showroom models 697
  cars and 959 meshes, most of them one mesh never drawn (the shared `WCCARBODY.GMT` / `WCCARBODYSH.GMT`,
  `Render=False`, pivot 0.45 m), the largest the C4G's wheels (2.5 m); in the race models 814 cars and 2,419 meshes
  (the McLaren 675LT's and the Caterham R300's brakes, modelled about their wheel with a pivot at 0, drawn at the
  car's middle until then, now at their wheels; the Civic Si's front brakes in its rear spindles, 2.9 m; the Red Bull
  F1 of 2014 to 2016's tyres, 1.7 m).
- RallyWorld's 2,177 cars: the filled cubes 76 cars and 139 stages → 39 and 80, pictures 5 → 0; 50 cars and 64 stages
  take their name's 2D texture, 32 cars and 32 2D stages have a cube's name; poses: 9 showroom models (21 meshes,
  7 cm at most), 143 race models (356 meshes; the Audi A4 DTM's and the Civic HC's calipers 1.5 to 1.8 m, now in
  their wheels).
- The stock game's 308 VEHs: no texture changes; poses in 90 showroom models (510 meshes, 5 cm at most: the Panoz's
  `LFTIRESPIN`.. blocks, whose disc, caliper and tyre have pivots a few cm apart) and 283 race models (2,161 meshes:
  the steering wheels, cockpits, helmets and rF3's shadow body 2 to 7 mm, the tyres and spindles 5.4 cm at most, the
  Esperante's left rear caliper 3.1 m, to the front right wheel).
- The stock game's pictures against `main` (16 pairs, `coreasmod` included: Brianza_JR's grid, the cockpits of the
  rTrainer, Panoz, NSC, SRGP and RallyWorld, the TV views of the Panoz ALMS, the NSC and the pace car, six showrooms):
  the same to the pixel but where the rule moves a part: the rTrainer's helmet and wheels on the grid (64 pixels, 6
  levels at most), the Panoz ALMS's front wheel in the showroom (the disc and caliper of its `LFTIRESPIN` block, a
  few cm, 854 pixels), RallyWorld's Audi A2 and Megane Trophy in the showroom (their rims' magenta ring and their
  headlights' pink tint gone: their cube stages take their name's 2D texture); the menus' film behind a showroom, 4
  levels at most (its frame).
- The cars of the report, before / after (`sheet_*.png`): the Silvia S13's trims and headlamps without pink; the M4's
  tail lights red with their pattern and its rims black, as in the real game's picture; the Viper whole in the showroom
  and its calipers in its wheels on the track (its rear wheels still behind, the physics' centre); the Panoz
  Esperante's front right wheel with a caliper, its rear left with one, still; the Red Bull F1 2016 with its tyres.
- The smoke (`8dbc545ff42e`, 0 and 2 workers), the bench and the walls unchanged; loading: none measured (the car models' load at Brianza_JR 10.9 s against 11.4 and 15.4 s for two runs of `main`, the disk's cache;
  a GMT's header read from its first 768 bytes).

**To look at in the real game** (`docs/ROADMAP.md`): the stock Panoz Esperante (GT, GTLM or JRD, coupé or cabriolet)
seen from outside in a session: a caliper in its front right wheel turning with the steering, one in its rear left
that does not turn (the game draws the left rear caliper's file at the front right); SSTR's Laurel C33: its sills,
arches and window trims plain, perhaps with a faint picture of their own texture as a reflection; the 360 Modena 1999
from outside in a session: its bumpers, bonnet, windows, lights and wheels in place and still when it steers (if they
move with the steering wheel, the game composes the parent's pose); the Viper GTS ACR from outside in a session: its
rear wheels under their arches (the port keeps them 1 m behind until the physics' wheel centre is decided). Seen by the
user (28 November 2026): all four as written.

### The wheel's centre: the tyre instance's origin, for the physics and the drawn wheel (the game's rule) (29 November 2026, `spec_placement.md` §3.1)

Seen by the user in the real game (28 November 2026, the questions of the section above, all four as written): SSTR's
Dodge Viper GTS ACR 1999 has its rear wheels under their arches in a session, where the port drew them 1 m behind
the car.

**What the game does** (`spec_placement` §3.1): at the load each tyre instance is centred (`sub_58B2B0`): its origin,
its pose (the block's last `MeshFile`'s), moves by the centre of the box of its meshes of the best mark in their own
frame, x moved by the cockpit info's `WheelOffsets`, and its vertices by the opposite. That origin is the physics'
wheel centre `W_i` (`sub_590CB0`), and at each frame the game places the instance there, turned by the wheel
(`sub_588E20`, the spindle `sub_588D50`): the physics and the drawn wheel share one point. At rest the drawn tyre stays
where its meshes are; `WheelOffsets` moves the physics' wheel and the axis the drawn wheel turns about (the stock
cockpit infos: it "makes the physical center of each wheel different than the graphical center").

**What the port did**: the physics read the centre of the box of the tyre instance's largest mesh where its own file's
pivot put it, without `WheelOffsets` (`wheel_geom`), and the drawn wheel was placed there, turned about the tyre's
centre where the instance's pose draws it (`wheel_draw`). The same for most cars; the Viper's rear tyre file is
pivoted 1 m behind its instance, so its physics' rear axle, and the wheels drawn at it, sat 1 m behind the car.

**Done** (`spin_pieces.c` `wheel_centres`, `spin_car.c` `wheel_centre_of`, `wheel_transform`): a race model's wheel's centre
(`wheel_centre`) is its tyre instance's origin after `piece_finish`'s centring (the one the pieces already had), read
by the physics (`spin_wheel_geom`, `spin_body_wheel_geom`) and by the drawing, which places the tyre and its spindle
there and turns them about it. `wheel_draw` is gone (the showroom's tilt point is `wheel_centre`, the measure moved as
its mesh's layout). The load's other readers of the tyre meshes (the discs' wheel, the suspension's parts, the car's
kind, the soft pieces' ground) keep the measure in the meshes' own layout. Each race model's moves are in the log
("the wheels' centres ... from the tyres' measure", each corner's length and x y z).

**Measured** (before = `main` a6f53b7; pictures and lists in the evidence folder, kept outside the repository):

- `matsurvey matrace` (each car's race model loaded): of the 308 stock VEHs, 114 move by 1 mm to 4.9 cm, all of it
  across the car (Panoz 56: the ALMS's rear wheels 4.5 and 4.9 cm inwards; NationalStockCar 34: 2 cm at the front and
  0.9 cm at the rear, its `WheelOffsets` (0.02, −0.02, 0.01, −0.01); Hammer 23, 2 cm at most; the pace car `Hammer_PC`
  3.3 to 4 cm), the rTrainer's 24 by 0.2 to 0.5 mm, the 170 others by less than 0.05 mm.
- SSTR's 1,330 cars (`matsurvey matrace` on `Shift_Street.rfm`; 346 race models logged a move of more than 0.05 mm):
  216 move by 1 mm to 1 cm, 61 by up to 5 cm, 6 by up to 10 cm (the Laurel C35's wheels into the middle of their
  arches), the Ferrari F1 of 2011's front wheels 13 cm along the car, the Renault 5 Turbo's 15 to 18 cm up (meshes of
  its tyre instances above the tyre: the picture the same), the Ferrari 458 GT3's 16 to 26 cm (its tyres now in the
  middle of their arches), the Viper's rear wheels 1 m, and the Red Bull F1 of 2014 to 2016's 1.5 to 2.3 m: their
  tyre files are pivoted at the car's middle, so that the port's physics had their four wheels there and could not
  start a session with them ("zero or negative inertia", the car's inertia not a number); they now drive.
- Pictures (a window, the frozen profile, an unmarked test root of junctions): the Viper's rear wheels under their
  arches, the red calipers in them, from the side and from behind; its showroom the same. The showrooms of the Panoz
  ALMS and the NSC the same to the pixel, and a session with a car whose centres do not move (`Duisburg_69`) the same
  to the pixel. A session with a car whose centres move (the rTrainer at Brianza_JR, with `coreasmod` too; the
  cockpits of the rTrainer, Panoz, NSC and SRGP's Hammer; the TV views of the ALMS, the NSC and the pace car): the car
  sits by a fraction of a millimetre to a few millimetres otherwise and the camera with it: the whole picture moves by
  far less than a pixel, a few levels where its textures are fine (the stands at Brianza: 0.08 % of their pixels by
  more than 2 levels).
- The simulation changes, as it must. The smoke at Brianza_JR: `f7f077e0a266` at 0 and 2 workers (`8dbc545ff42e`
  before). The AI cars' lines are the same; the player's rTrainer (its wheels by 0.2 to 0.5 mm) is the same until its
  first contact with a wall (step 1,440: its strongest impulse 1,289 → 1,290 N s), then its drive along the walls
  differs (303 of 3,320 lines: its place, its contacts, the order's distance). The smoke in the rain: `701f7709247f` (`efac0b44e23c` with `main`'s `rfpc.exe`): the player's car from the same step
  1,440, the AI cars from step 10,200, when the player's other path changes the wake they drive in (`wk`). The
  bench (`refs_f`, `refs_pc`: 32 and 32 the same) and the walls (−222.82, −222.27) do not change: the harness has its
  own wheels (`tools/simtest/sim.c` `spin_wheel_geom`). `simscan`: `phys_ai_ahead` reaches the same as on `main`.
- The first version of this change (the local branch `fix/sstr-cars4-wheelcentre`, smoke `4d13d4e6925a`) moved the
  meshes at the load: its smoke held that move's effects on the feelers and the hull as well.

### A car's GEN as the game's copy holds it: the 370Z's steering wheel (the game's rule) (2 December 2026, `spec_petits_systemes.md` §7.2, `spec_modeles_voiture.md` §3.1)

The user's report (2 December 2026): in Shift Street the Nissan 370Z Nismo's steering wheel does not load; it must be
there and turn as in the real game.

**What the game does** (`spec_petits_systemes` §7.2, `spec_modeles_voiture` §3.1): a car's GEN is not read as its
file holds it. `sub_58C300` (`vehgfx.cpp`) first writes a copy, `VehGen<n>.scn` for the race model (`sub_47FF90`) and
`tmpvehicle.scn` for the showroom (`sub_4E8190`, after `vview.scn`): each line read by `sub_60FD90` and normalized by
`sub_60AE60` (leading and trailing blanks off, tabs included; the comment from a `//` outside quotes off; capitals
outside quotes; a line that was only a comment not written), its tokens replaced. In a race model the two upgrade
marks write `//` and `<UPNUMBER>` nothing; an upgrade token, inside the upgrades block or outside it, writes the value
of every definition the installed levels hold, one after the other. An upgrade file's value is the text between the
quotes after the token's `=`, else the rest of the line (`sub_586E20`, `strtok` on `word_6A2354`, a quote): `"//"` is
`//`, an empty value writes nothing. The scenes' reader then reads the copy (`sub_5E0AF0`, `sub_5DE5A0`,
`sub_5DD7A0`): the first `//` cuts the line, in quotes or not, the trailing spaces go, and a line whose last character
is `}` closes its block. In a car's GEN a `}` followed by a tab therefore closes; the tracks' scenes are read as their
files hold them, and there the tab stays. The steering wheel is the instance named `WHEEL` (`sub_590CB0` at 0x5917BD,
`sub_5D3370`: the first instance of that name, depth first); `sub_58D890` turns it by the wheel's angle about the
car's `SteeringWheelAxis` (`sub_5D2E50`), and the views' switches decide where it is drawn (`sub_58D060`).

**What the port did**: `parse_gen` read a car's GEN with the scenes' rule (`}` closes after the spaces, not the tabs).
SSTR's 370Z (`370z_z34_upgrades*.gen`) ends its `Projector` with `}` and a tab and its head lamp `HlightDS` with `}`
and two tabs: its rear wing (`DEBRIS2`), exhaust tip, seat and `WHEEL` stayed under `HlightDS`. The cockpit's view walks the
root and the instances it switches on (`dv_compute`: `WHEEL`, `COCKPIT`, the arms, the front wing and tyres), and an
instance is drawn only if every instance above it is walked: the steering wheel was not drawn there (outside, it
was). The upgrade marks wrote nothing, so the rest of their line was read, and a token defined twice kept its first
value.

**Done** (`spin_gen.c` `gen_closing`, `expand_gen_line`, `parse_upgrade_defs`): in a car's GEN a `}` followed by blanks of
any kind closes its block (`normalize_line` takes them off as `sub_60AE60` does, a token's value may add spaces);
`track.c` keeps the scenes' rule.
`expand_gen_line` cuts the expanded line at its first `//`; in a race model the upgrade marks write `//` (the
showroom still reads the chosen level once) and `<UPNUMBER>` nothing; a token defined more than once writes its
values one after the other. `matsurvey matrace` names each race model whose steering wheel the cockpit's view does not
draw, with the instances above it, and counts them (`spin_wheel_report`).

**Measured** (before = `main` 057837d2; pictures and lists in the evidence folder `captures/sstr_wheel`, kept outside
the repository; an unmarked test root of junctions, the frozen profile, the mod's archive read in place):

- The 370Z Nismo (`Teams/MNPIII/370z_sp_MNP.veh`) at Brianza_JR in the cockpit's view: no steering wheel before; after,
  the wheel drawn and turned with the steering. The three `Normal Z34` VEHs (`370z_sp`, `_MATTE`, `_METALLIC`) the
  same. The upgrade levels of its steering wheel: OMP (level 1) and MOMO (level 2, `STRWHEELRACEB`) each draw their
  own wheel. From outside (the window view, at rest) the picture is the same to the pixel; in the showroom (its turn
  fixed) the car is the same to the pixel.
- Both rules over every VEH, every upgrade type at level 0 (a script that builds the GEN trees as `parse_gen` does):
  the stock game, 308 VEHs, none changes. SSTR, 1,394 VEHs (1,330 accepted): 28 race models change their tree; the
  steering wheel not drawn in the cockpit's view, 14 before (the four 370Z, under `HlightDS`; the three Mazda RX-8
  2011, the three Subaru WRX GDC and the four Toyota Supra MK4, under `DEBRIS2`), 0 after; 65 have no `WHEEL`. The
  others: the 360 Modena's instances after its steering wheel, the Dacia's, the Moskvich's, the Skoda 110R's and
  F3's, the two Trabants' and the Lada 2101's after their helmet, the five Nissan 180SX's lamps after `TLIGHT`, the
  GTM's debris after `RWING`, all of them the root's. 12 showroom GENs change, none of the `COCKPIT` and mirror
  switches. One car defines tokens twice in a level 0 (the BMW M1 Turbo: `<A_MED>`, `<B_MED>`, `<C_MED>`, its LOD
  distances at the medium detail only); no GEN line holds a `//` in quotes, no upgrade mark has text after it.
  RallyWorld, 2,240 VEHs: 23 change (the 21 `SMC_AC_Upgrades` kart cross cars, the two Focus ST, whose steering wheel
  was under `DEBRIS9`: 2 not drawn before, 0 after).
- `matsurvey matrace` over SSTR with the change (the 1,330 cars the series loads, each race model with the cockpit's
  view's switches, 1,219 s): the steering wheel drawn in the cockpit's view, 1,265 cars; not drawn there, 0; no
  `WHEEL` instance, 65.
- The simulation does not change (the stock game's trees are the same, no stock car defines a token twice): the
  smoke at Brianza_JR `f7f077e0a266` at 0 and 2 workers, in the rain `701f7709247f`, the bench 32 and 32 the same, the
  walls −222.82 and −222.27.

### DXT encoder and D3DX's filter (measured on d3dx9_30) (16 November 2026)

**What the game does** (copy `p2_g5`, and the system's `d3dx9_30.dll` measured as a black box: 32-bit probes outside the repository that give pictures to `D3DXLoadSurfaceFromMemory` and read the surface back; no code of the DLL is read):
- **Environment**: the game creates its device without `D3DCREATE_FPU_PRESERVE` (`sub_5F0830`: 0x20, 0x40 or 0x50); Direct3D 9 then sets the x87 to 24 bits, rounding to nearest, and D3DX computes in x87 (the SSE mode changes nothing in its outputs). The game itself never touches the control word (only the CRT's `__setdefaultprecision`, at startup).
- **The levels** (`sub_5F3BF0`, `sub_5F2B70`): a picture (TGA, BMP, JPEG) is read as it is into a source texture of one level (`D3DXLoadSurfaceFromFileInMemory`, `D3DX_FILTER_NONE`); each level k of the game's texture is then taken from level min(k, levels of the source − 1) by `D3DXLoadSurfaceFromSurface` with **`D3DX_FILTER_TRIANGLE`**: a picture gives all its levels **from the picture itself**, an uncompressed DDS its stored levels (copied as they are), the last stored one filtered for the following ones. The conversion to DXT is done there, on the filtered floats (no rounding to 8 bits between the two).
- **Reading of the texels**: a channel of n bits is worth v × (1 / (2ⁿ − 1)) (8 bits: v × 1/255; also measured in R5G6B5, A1R5G5B5, A4R4G4B4).
- **Triangle filter** (sizes divided by powers of two): each source texel spreads as a tent of one texel on each side of its centre; its weight in a destination texel is the area of the tent over the extent of the latter, divided by the ratio (2:1: 7/16, 7/16 and 1/16 to the neighbours; 4:1: 7/32, 8/32, 8/32, 7/32 and 1/32 to the neighbours; unchanged side: 3/4 and 1/8 on each side), the edges **repeat** (wrap); the sources are added in reading order, weight x × weight y, then texel × weight, rounded to nearest. A copy of the same size does not filter.
- **Encoder**: the one that Microsoft publishes in DirectXTex (`BC.cpp`, MIT licence: end points by Newton's method on the block's line, colours in 5:6:5 weighted by the luminance, alpha on 6 or 8 steps), with what d3dx9_30 does differently: the alpha's fitting moves its ends in the wrong direction (point − step) and weighs its last step 8/7; the first of the four axis trials sums r + (g + b); the indices step reads the texels as read (alpha not requantised); a level of less than 4 texels on a side repeats within its block; DXT1 keeps its three colours and transparent black below an alpha of 0.5.
- **Roundings**: the loops that convert floats into integers run **rounding towards zero** (D3DX's compiler sets the control word around them: 5:6:5 quantisation and luminance, Newton loop of the colours, `Encode565`, colour indices, quantisation of the alpha, fitting of the alpha, its ends, alpha indices); the rest (box and axis of the colours, return to luminance, colour steps, alpha steps and its scale) to nearest. Measured by recording, through the unmasked "inexact" exception, the control word at each operation of the DLL on a block.
- **A4R4G4B4** (fonts of `Low Detail UI`): each channel to nearest, (v × 15 + 127) / 255: 0 gaps over the 256 values of each channel.

**Ported**: `d3dxdxt.c` / `d3dxdxt.h` (new, common code): the block encoder, the triangle filter ("by destination" form, texel by texel, with the sums in D3DX's order: no large float buffer), the table for reading the channels; `d3dxdxt_core.h` carries the encoder, compiled twice: rounding towards zero **in software** (operations in double truncated to float, exact on any IEEE machine) or **with the machine's rounding mode** (`fesetround` around the same loops, each operation surrounded by an empty `asm volatile` so that GCC does not move it to the other side of a rounding change, `-frounding-math` for this file in `sources.cmake`), four times faster, taken only after a check at first use: 1,200 blocks made to fall on the encoder's ties (two values, ramps, almost flat, alphas 0 and 255) must come out identical from both copies, otherwise the software one serves; the check's line also gives the fingerprint of the blocks of the software copy, to compare with the PC's (`8a48862f`). `image.c`: `image_dxt_roundtrip` (`Low Detail UI`) and `image_dxt_dds` (`Compressed Textures`: levels from the picture by the filter, or from the stored levels of a DDS, `image_dds_decode_level`), `image_dxt_source_bits` (depth of the channels of an uncompressed DDS, which the reader widens by copying the bits: found again exactly); `glview.c` (line `Compressed Textures: D3DX's encoder, rounding with the machine's mode…` at first use). The old approximate encoder (principal axis, nearest palette, alpha between min and max, levels in 2 × 2 boxes) is removed.

**Checked**, probes against the port's code (harness outside the repository that compiles `d3dxdxt.c`):
- blocks 1:1: 0 blocks different over 32,768 × 4 (DXT1 opaque, DXT1 with holes, DXT5 with alpha, DXT5 opaque), and 0 over 126,976 + 3 × 49,152 during the tuning, with software rounding as with the machine's rounding;
- filter in floats (output `A32B32G32R32F` of D3DX) and DXT1 / DXT5 levels made by D3DX (`D3DX_FILTER_TRIANGLE` in the level of a texture): 0 gaps over 64 × 64 → 32², 16², 8², 4², 2², 1², 32 × 16, 64 × 32, 16 × 64;
- A4R4G4B4: 0 gaps over the 256 values.
Before: the approximate encoder differed from D3DX on almost all the blocks with variable alpha and on part of the colour blocks; the levels were made in boxes from the level above.
- PC Release, Brianza_JR: `D3DX's encoder check: 1200 blocks, software copy 8a48862f (the PC's: 8a48862f), 0 differ with the machine's rounding` (machine's rounding), 37 maps, 2.08 Mtexels, 159.6 to 168.8 ms (the check included); `07TREAD_B.DDS … with its levels (the file's own)`; picture right.
- Vita3K (Brianza_JR, RallyWorld cars, lock taken and given back): `software copy 8a48862f (the PC's: 8a48862f)`: the console's software copy gives the same blocks as the PC; the emulator does round towards zero when asked to (division, product, sum) but 54 of the 1,200 blocks differ with its rounding: the software one serves; 61 maps, 2.11 Mtexels, 1.25 s.

**Cost**: PC, a full DXT5 chain of a 1,024² picture: 170 ms with the machine's rounding (681 ms in software); Brianza 160 to 170 ms for 37 maps (25.4 ms with the approximate encoder).

**Cost on the Vita**: at loading only; in Vita3K (software rounding), 1.25 s for the 61 maps of Brianza with RallyWorld's cars (the approximate encoder cost about 0.25 to 0.4 s). On the console, the check's line will say whether the machine's rounding serves (about four times less); to be recorded with the line `textures: Compressed Textures on: … ms`.

**What remains**: a texture reduced by `Texture Detail` (n > 0) starts, in the port, from the picture already reduced in boxes (`image_skip`) instead of the whole picture that the game filters as a triangle; the profile has `Texture Detail=3` (no reduction). The levels of the uncompressed textures are made by the same triangle filter in the game (`sub_5F2B70`), in boxes in the port: outside this work item (encoder), noted for later.

### Texture transparency of every image format (the game's rule) (21 November 2026)

**Seen by the user**: on the BMW Sauber 2007 (FBMW07) the paddles behind the steering wheel had a pink background in
the port, transparent in the real game.

**The object**: `BMW_WHEEL.GMT` (`BMW2007.MAS`), material `PADDLE` (flags 0x68900003, blend ONE / ZERO), base stage
`PADDLE.BMP` (a 24-bit BMP of 128 × 128, 7,168 texels of pure magenta 0xFF00FF, no `PADDLE.DDS`), stage flags 0x98
(mips, the key flag 0x80), key word 0x00E100FF, alpha reference 191. The port took the stage's colour 0xE100FF as the
key and matched only texels of that colour with alpha 0: nothing matched.

**What the game does** (`spec_materiaux_textures.md` §9; copy `p2_5`; `d3dx9_30.dll` measured as a black box by a
32-bit probe outside the repository, no code of the DLL read):
- A DDS is loaded as it is stored (`sub_5CD150`, `sub_5F2CF0`): never keyed; its own alpha (DXT1's fourth colour, DXT3 /
  DXT5, an uncompressed alpha channel).
- A picture (TGA, BMP, JPEG) is read into a source texture of its own format, keyed only when the stage is keyed (flag
  0x80 on a stage type other than 4, 10, 11, 14), with **0xFFFF00FF** (`sub_5F3BF0`; the stage key word's colour never
  counts, only its alpha byte, 0 in every installed file); then each level is copied into the texture with the key
  **0xFF000000** for a keyed texture, **0xFFFF00FF** for any other (`sub_5F2B70`). D3DX turns a texel of exactly the
  key into transparent black, comparing the alpha only when the source has an alpha channel (a 32-bit TGA).
- So a picture loses its opaque magenta texels in every stage, and in a keyed stage its magenta and opaque black
  texels. They stay transparent when the texture keeps an alpha channel (a 32-bit TGA, or the DXT1 / DXT5 that
  `Compressed Textures` makes); in a texture of the file's own format without alpha (24-bit TGA, BMP, JPEG without
  `Compressed Textures`, under 16 pixels a side, a stage 0x1 or 0x8000) they are opaque black. The material's alpha test
  (the chroma stage) and blending do the rest, unchanged.

**Installed files** (survey of every GMT under `GameData`, §9.6 of the spec): 79 keyed pictures in 8 folders, no track;
10 hold opaque magenta (the paddles of FBMW07 and rF3, the RPM LEDs of rF3 and Panoz, RallyWorld's MoTeC
`M3_FUELLVL` and `OVERHEAT2` frames, 62 material uses), 19 hold opaque black (rF3's turning wheels `F3_TR_WALL01/02`,
AE86's lens flares, Hammer's `HAM_RTEC_BAR00`, RallyWorld's `MOTECDISP` and a few badges and glows, the showroom's
`HOOK.TGA`); 590 keyed DDS files (never keyed); no picture of a stage without 0x80 with opaque magenta.

**Ported** (one rule for the cars, the showroom and the tracks, nothing tied to a car or a file):
- `image.c`: `image_stage_key` (the key word of a stage: 0, or `IMAGE_KEY_STAGE` with the key word's alpha byte),
  `image_file_alpha` (a 32-bit TGA), `image_stage_keys` (the two keys texel by texel, as D3DX compares them; with
  `IMAGE_KEY_OPAQUE` a file without alpha ends opaque), `image_opaque`. `image_decode_level` with `plain` 1 is now "a
  material stage's map with its keys" (by bands too); `image_apply_key` (the stage's colour against alpha 0) is gone.
- `gmt.c` keeps the whole key word (its alpha byte).
- Cars (`spin.c`): the base map and the other stages' maps take `image_stage_key` of their stage; a keyed DDS is no
  longer decoded and keyed, and gets its stored mips as any DDS (`STK_COCKPIT_1/2`, `STK_WINNET`, `BDISCS`, `CAL`,
  `BONNETPIN`...: before, without mips); a picture the game keeps without alpha is made opaque
  (`glview_stage_keeps_alpha`, the cache's texels included).
- Tracks (`track.c`): the base maps (`glview_upload_map`, `gfx_tex_file` with `plain` 1 and the key) and the other
  stages' maps (`gfx_tex_stage` with the key) take the stage's keys instead of the HUD's magenta (near colours, the
  RGB kept under alpha 0); the stage's key word follows the deferred loads (`TexReq.skey`) and the clouds' maps.
- `glview_auto_dxt` (`Compressed Textures`) no longer keys an uncompressed DDS; `glview_file_key` gives the keys of a
  file made a texture from the file itself.
- Not ported in this work: a render target's source map (the dials, stage flag 0x2) is left without keys
  (`IMAGE_KEY_NONE`): the game copies it into a target of its own format (`sub_6036E0`, not read yet), which belongs to
  the gauges' rules (`spec_aiguilles`, `cockpit.c`; the bound dials are drawn from `cockpit.c`'s own decoding). Before, the port zeroed the colour of its alpha-0 key texels; now they keep
  their colour (`BMW_CLEARLED.TGA`, `CLEARLED.TGA`: only their filtering at the edges).
- Vita texture cache: `TEXCACHE_VERSION` 2 (the texels of the keyed pictures changed; every entry is made again once);
  an entry's key holds the stage's key word.
- `gfx.h`: `gfx_tex_file` takes `plain` and `key`, `gfx_tex_stage` takes `key` (both backends; `platforms/pc/src/vulkan/vk_tex.c`).

**Checked** (PC Release):
- Textures handed to Vulkan, by name and CRC of their levels (a local instrumentation of `vk_tex.c`, not committed),
  main against this work, six loads: Brianza_JR with the FBMW07 (`NH07`) and the rF3, Mills_Short with the Formula IS,
  Toban_Long with the NSC, Lienz_24H with RallyWorld's 135i GT, Jacksonville500 with the AE86: every track map
  identical; changed only `PADDLE.BMP`, `RPMLED00/01.TGA`, `F3_TR_WALL00/01/02.TGA`, `M3_FUELLVL00/01.BMP`,
  `OVERHEAT200/201.BMP`, `HOOK.TGA` (the rule), the keyed DDS now with their mips, and the two dials' `CLEARLED`.
- Screenshots, session paused (`weather=0 steps=1 camdrive=600 cmd=Pause@12 shots=13`; two runs of main identical
  byte for byte): FBMW07 in the pit garage and on the grid, the paddles' pink frames gone, 2,623 pixels changed, all
  around the paddles; RallyWorld 135i GT, the MoTeC dash's pink triangle and square gone; rF3, the RPM LEDs round
  instead of in blue squares; Formula IS 36 pixels (the dials' LEDs); AE86 identical; NSC: the cockpit with the mips of
  its keyed DDS (thin edges only). The showroom (`page=VEHICLE_PAGE`, the FBMW07) drawn as before.
- Harness: 32 outputs identical to `refs_base` (float) and to `refs_pc` (`-DMB_DOUBLE -DPHYS_DOUBLE`); smoke
  `workers=0` and `workers=2` identical byte for byte and identical to `log_ref_current.txt`; `tools/check_build.py`;
  VPK and PC built without a warning.

**Cost**: at loading only (a test per texel of the pictures, which the port already walked for its key).

**What remains**: the opaque black of a keyed picture is read and measured, not seen in the real game (roadmap, "The
opaque black of a keyed picture against the real game"); the dials' render targets (flag 0x2) are left to the
gauges' work. A 32-bit BMP was read here as X8R8G8B8 always; D3DX reads it with its alpha when its texels have one
(next section, 30 November 2026).

### A 32-bit BMP's alpha channel (the game's rule) (30 November 2026, `spec_materiaux_textures.md` §9.3, §9.4, §9.8)

**Seen by the user** (30 November 2026, the showroom of the Shift Street series): the grey Dodge Viper GTS ACR 1999 with
two blue stripes (`Shift_Street\Viper_ACRGTS\Teams\Dodge_ViperGTS_01.veh`) had its rear badges, "DODGE" on the left and
"VIPER GTS" on the right, drawn in an opaque grey rectangle instead of transparent around the letters, and a flat white
square in the middle of its rear panel.

**The object**: material `BADGE_VIP_E` of `DOD_SRT10_BODYWORK_LODA.GMT` (`Dodge_ViperGTS.mas`; flags 0x68900823:
blended 0x20, double-sided 0x800; blend SRCALPHA / INVSRCALPHA; `L2DIFFUSET0`), base stage `NODAMAGE.BMP`: a BMP of
1,024 × 1,024 at 32 bits per texel (`BITMAPINFOHEADER`, `BI_RGB`) whose fourth bytes are an alpha (747,190 texels at 0,
white, around the badges and the decals; 287,147 at 255). The square of the rear panel is a part of the same map,
opaque only inside a black circle. No DDS of that name: the game reads the BMP.

**What the game does** (`spec_materiaux_textures` §9.3, §9.8; copy `p2_alpha`): the texture's format is the one
`D3DXGetImageInfoFromFileInMemory` gives (`sub_5EF800`, mapped by `sub_603030`), the source texture and the texture
are made in it (`sub_5CD150`). `d3dx9_30.dll`, measured as a black box with probe files (no code of the DLL read),
reads a 32-bit `BI_RGB` BMP as **A8R8G8B8, its fourth bytes the alpha as stored, as soon as one of them is not 0**
(one texel at 1 among 255 at 0 is enough; all at 255 or all at 128 too), and as X8R8G8B8, opaque, only when they are
all 0; a `BI_BITFIELDS` BMP with a V3 / V4 / V5 header is A8R8G8B8 when its alpha mask is not 0 (its alpha as stored,
all at 0 included), X8R8G8B8 without one; a `BI_BITFIELDS` file with a 40-byte header is refused. `Compressed
Textures` makes either DXT5 (§6), which keeps the alpha. So `BADGE_VIP_E` blends the letters alone.

**What the port did**: `image_file_alpha` said "no alpha" for every BMP, and the decoders kept the fourth byte of a
32-bit BMP only where nothing made the texel opaque afterwards: a material map of a BMP was made opaque
(`image_stage_keys` / `image_opaque`: the rule of a 24-bit BMP), so the badges' white texels of alpha 0 were drawn,
blended at full opacity: the grey rectangle (white lit by the showroom). The other way round, the interface's
pictures and the dials' sources (`image_decode`, the stage flag 0x2) kept the fourth byte as it was, so a 32-bit BMP
whose fourth bytes are all 0 (X8R8G8B8 for D3DX) was wholly transparent there.

**Ported** (one rule for every picture: the cars, the showroom, the tracks, the cockpit, the interface; nothing tied
to a car or a file):
- `image.c`: `bmp32_alpha` (D3DX's reading, above); `image_file_alpha` answers it for a BMP (from the file's texels:
  with only its first bytes, 0); `decode_bmp` and the band decoder (`rows_open` / `rows_next`, `RowSrc.alpha`, set by
  `image_decode_level`, which has the whole file) keep the fourth byte of an A8R8G8B8 BMP and read an X8R8G8B8 one
  opaque. `image_auto_dxt_format` unchanged (DXT5 either way).
- The Vita's texture cache (`texcache.c`, `texcache.h`): `TEXCACHE_VERSION` 3 (the texels of those BMPs keep their
  alpha: every entry is made again once); an entry's flag 2 keeps `image_file_alpha` of its file, which `texcache_get`
  gives back, since a 32-bit BMP's needs its texels and a load from the cache reads only the file's first bytes
  (`spin_textures.c` `pull_tex`, `pull_tex_path`; `head_dxt_path` no longer guesses it).
- Nothing in the renderers: the PC's Vulkan and the Vita's vitaGL take the RGBA or the DXT5 the common code makes, as
  for a 32-bit TGA.

**Survey** (`spec_materiaux_textures` §9.8; a script outside the repository read every 32-bit BMP of the installation's
`GameData` and `UIData`, loose and in MAS files, and of the archives of the user's `Mods` folder, read only, and every
GMT material whose drawn level's stage names one, a DDS of the same name in its folder excepted; the lists, each
material with its GMT files, flags, blend, program and maps, are in the evidence folder):

| What | Count |
|---|---|
| 32-bit BMPs (a folder and a name; the game's folder and the archives together) | 1,923: 1,918 with a 40-byte header, 5 with a V4 header (108 bytes), all `BI_RGB`; none refused by D3DX |
| read A8R8G8B8 / X8R8G8B8 | 1,420 / 503 |
| whose texels change as a material's map (A8R8G8B8 with an alpha other than 255) | 911: Shift Street 849, RallyWorld 52, F1 2000 10 (and 10 menu pictures, which the menus already read with their alpha) |
| GMT materials whose drawing changes (a car's folder and a material, its LODs once; the BMP in the car's own folder) | 632 in 126 cars (Shift Street 550 in 112, RallyWorld 82 in 14), 330 maps |
| of which blended through the source's alpha (badges, emblems, decals, lamp glass, RallyWorld's Clio R3 switch labels and head-up bars) | 496 in 109 cars |
| of which alpha-tested (a chroma stage: grilles, lamps, badges) | 71 in 20 cars |
| of which opaque, the family reading the base map's alpha (`…ADDALPHAREFLECT…`: the reflection's mask of chrome emblems and trims) | 34 in 22 cars |
| of which a dial's source map (stage flag 0x2) of an X8R8G8B8 BMP, alpha 0 before, opaque now (seen only where the dial's material blends or tests it) | 39 in 16 cars |
| materials naming a changed BMP found only in another folder's MAS (the survey does not follow a GEN's search path: a DDS of that name may come first) | 51 in 16 cars (Shift Street 12, F1 2000 4; the F1 2000 Arrows' wheel LEDs, pictured, do not change) |
| materials whose map's alpha changes but which use it nowhere (opaque, a program that does not read it; SSTR's `SRPLDX9GENERIC01T0S0CUBE` has its `ALPHATEST` define commented out) | 2,079 in 111 cars: drawn the same |
| the stock cars and every track (the stock ones, Bryce Canyon, Metropolitan Express, SSTR's) | no 32-bit BMP drawn as a map: nothing changes (FBMW07's `FONTLCD_T.BMP` and the Panoz's two digit fonts are fonts, of which the cockpit keeps the colours only) |
| menus: RallyWorld's and F1 2000's own `UIData` (9 backgrounds and pictures, X8R8G8B8) | transparent before, opaque now; read only when `Config.ini` names those folders |

The user's archive `rFactor SSTR.zip` gives the same 550 materials in 112 cars as the installed loose Shift Street.

**Checked** (PC Release, a window of 1,280 × 720, sound at 2 %, the frozen profile; before = `main` 1a77514, after =
this work; pictures in the evidence folder, kept outside the repository, `captures/texture_alpha`):
- The Viper GTS ACR 1999, the user's view: the showroom from behind (`page=MAIN+MENU veh=Dodge_ViperGTS_01.veh
  spinyaw=355`) and Brianza_JR in the session (`camfix=3`, a camera behind the car): "DODGE" and "VIPER GTS" drawn
  alone, chrome on the silver paint, the white square a round black lock; 6,165 pixels changed in the showroom, all
  in the car's rear (472..875 × 427..517), 22,069 in the session's view, all on its rear.
- Shift Street's BMW 3.0 CSL from behind: the white square of its boot lid is the BMW roundel, the white rectangle the
  "3.0 CSL" letters, the lock's square round (2,665 pixels); the 1969 Shelby GT500: the front grille's mesh
  (`GRILLE1_69SHELBYGT`, alpha-tested) and the rear panel's grille, flat black before (7,643 and 8,233 pixels, all on the car);
  RallyWorld's Clio R3 2013 in its cockpit (the HUD off in the run's copy of the profile): the switch panel's labels
  ("START", "FUEL PUMP", "FIRE EXT"..., `CLIO13_LABELS`) instead of grey rectangles (3,420 pixels); Shift Street's
  Caterham R300 in its cockpit: the gear digit's dial a shade darker around the digit (73 pixels); RallyWorld's VW
  Touareg Baja and F1 2000's Arrows (wheel LEDs lit by the throttle) in their cockpits: their dials and LEDs drawn the
  same.
- Nothing else moves: the stock cars and tracks, pixel for pixel: Brianza_JR with the OW Challenge (at 6 and 9 s),
  the NSC, the Panoz, the AE86, RallyWorld and F1 2000 fields (5 opponents each, a camera behind the player), Mills_Short
  with the Panoz field: 0 pixels; the showroom of the NSC series: 0 pixels; that of the OW Challenge differs only by
  its menu video's frame behind the car (at most 6 levels; two runs of `main` differ there by 15,849 pixels). In the
  Shift Street showroom a run differs from another by the menu bar's orange line (1,378 pixels in two runs of `main`);
  the GT500's picture after this work, against a run of `main` with the same line, differs only on the car
  (440..1,060 × 329..571).
- Harness: 32 outputs identical to `refs_base` (float) and to `refs_pc`; walls −222.82 and −222.27; smoke `workers=0` and
  `workers=2` identical byte for byte and to `log_ref_current.txt` (`f7f077e0a266`), rain smoke `701f7709247f` as `main`;
  VPK and PC built without a warning; `tools/check_build.py` passes.

**The cockpit's needles, and a 24-bit picture's texture** (the user, the same evening, on these pictures: the Shift
Street Caterham R300's rev counter drawn with a dark band across it). Its needle, `CAT_R300_NEEDLE.TGA`
(`TachometerNeedlemap` of `Cat_R300_cockpitinfo.ini`, `CAT_R300S.MAS`), is a 24-bit TGA of 128 × 512, the needle
white on black (57,721 of its 65,536 texels exactly black). Not the Viper's cause: no alpha in the file at all.
- **What the game does** (`spec_aiguilles` §2.2, `spec_materiaux_textures` §6, §9.4, copy `p2_alpha`): a needle's and a
  peak's pictures are made by `sub_5D2550` with the texture flags 0x204 (0x200: keyed), the stage flags 0x1 (no
  reduction, never DXT) and a key word 0: the keys of a keyed stage, the exact magenta and the opaque black becoming
  transparent black. And the texture keeps them: `sub_5CCB60` makes a texture of R8G8B8 (a 24-bit TGA or BMP)
  A8R8G8B8 (32 bits), its source X8R8G8B8. The needle quad is blended and alpha-tested (`spec_aiguilles` §2.6): the
  black goes, the needle stays. The same promotion holds for a material's 24-bit map that is not made DXT (a stage
  0x1 or 0x8000, a side under 16, `Compressed Textures` off): its keys' transparent black stays transparent; the spec
  said "no alpha" until now.
- **What the port did**: `cockpit.c` read a needle with `image_decode` (the interface's near-magenta key only), its
  black opaque; and `glview_stage_keeps_alpha` made any 24-bit map that is not DXT opaque.
- **Ported**: `image.c` `image_format_alpha` (the texture of the file's own format has an alpha channel: the file's
  own, or R8G8B8 made A8R8G8B8); `glview_stage_keeps_alpha` and `glview_file_key` take it, and `spin.c` (`TexSrc.talpha`,
  from the file or, for the Vita's cache, its first bytes and the entry's flag); `cockpit.c` `decode_named` with
  `keyed` for the needles and the peaks (`image_decode_plain`, then the keys of a keyed stage with the key word 0).
- **Survey** (every `…NeedleMap` of every cockpit file of the installed game folder, its mods included):
  the needles that change are the 24-bit ones on black (16 of Shift Street, 4 of RallyWorld: the Caterham, the Ford
  Transit SV3, the BMW 1M, the Bugatti Veyron Super Sport, the Mercedes G65, the Skoda, the Dacia, the Fiat 126, the
  Lamborghini Diablos, the Nissan 370Z, the Lykan's oil pressure arrow...) and the 32-bit ones with opaque black or
  magenta texels (113 of Shift Street, 27 of RallyWorld, and the stock Panoz's two: `ESP_SNEEDLE.TGA` and
  `GTR1_SNEEDLE.TGA`, whose black centre of the hub, 681 and 1,151 texels, goes: the hub is a ring); no other stock
  car's needle has such texels. The materials' maps that change by the promotion: 2 (Shift Street's Supra Mk IV
  `SUPRA_INTERIOR0_B.TGA`, 26 magenta texels, and the MR2's `MR2_PAINT_NOISE_CDIAMOND.TGA`), none of the stock game.
- **Checked** (the cockpits without the HUD, before = `main` 1a77514): the Caterham's rev counter, the band gone, its
  "8", "9", "0" and "x1000 RPM" seen (3,619 pixels, all on the dial and the gear digit); the stock Panoz Esperante's five needles
  with a ring for a hub (194 pixels) and the GT-R1's (29 pixels); the Ford Transit SV3's rev counter, behind the
  wheel (36 pixels); the cockpits of the NSC, the AE86 and the OW Challenge identical to the pixel.

**Cost**: at loading only, one pass over a 32-bit BMP's fourth bytes (it stops at the first one that is not 0); none
in a session. The Vita's cache is made again once (version 3).

**What remains**: the real game's picture of one of these cars, and of the Panoz's needles (black discs or rings at
the hubs?), to confirm (the rules are read and measured on D3DX, not seen in the game). The HUD's rev counter takes
the same needle objects (`spec_aiguilles` §2.7): its `NEEDLE.TGA` has no black or magenta texel, `hud.c` reads it as
before.

### Every texture file the game reads (the game's rule) (5 December 2026, `spec_materiaux_textures.md` §12)

**Seen by a tester** (5 December 2026, Shift Street): white parts on several cars; the Supra MA70 (`MARCJZ`) drew its
tyres' treads white. Its `TOYO_PROXES*.TGA` maps are TGA files of type 3 (8-bit grey), which the port refused: the
stage was drawn without its map, and `matsurvey` counted them "not found".

**What the game does** (`spec_materiaux_textures` §12; copy `p2_texfmt`; `d3dx9_30.dll` measured as a black box with
probe files, no code of the DLL read): a stage's texture is whatever `D3DXGetImageInfoFromFileInMemory` reads, in the
format it gives (`sub_5EF800`, `sub_603030`, `sub_5CD150`):
- TGA of types 2 / 10 at 15, 16, 24 and 32 bits (X1R5G5B5, A1R5G5B5 with its top bit as the alpha, R8G8B8, A8R8G8B8),
  of types 3 / 11 at 8 bits (L8), of types 1 / 9 with 8-bit indices into a map of 15 to 32-bit entries (P8); its ID
  field, a colour map before true-colour texels, the right-to-left and top-origin bits honoured; a top-origin RLE file
  whose packet crosses a row, or a file cut short, refused;
- BMP of 1, 4, 8 bits (a palette, RLE4, RLE8, the 12-byte core header), 16 bits (X1R5G5B5), 24 and 32 bits, and bit
  fields after a header of 56 bytes or more (565, 555, 1555, 4444, BGRA, RGBA order); 2 and 64 bits refused;
- JPEG (grey: L8; CMYK refused), PNG of every kind, PPM, PFM, Radiance HDR;
- a DDS of any format D3DX names (a palette and an unknown FourCC refused), **never compressed by `Compressed
  Textures`**, its uncompressed levels **copied row by row as stored** into a texture of its format (`LoadDDSImage`,
  `sub_5F2CF0`): a file of a format the texture keeps (A8R8G8B8, X8R8G8B8, R5G6B5, X1R5G5B5 / A1R5G5B5, A4R4G4B4,
  A2R10G10B10) exact, any other one drawn as its bytes fall (a 24-bit DDS shifted, its rows' last quarter black; L8,
  A8, A8L8 several texels in a texel; A8B8G8R8 red and blue swapped).
The texture without `Compressed Textures`: the file's format, R8G8B8, P8 and the formats the engine has no number for
(L8, A8L8...) made A8R8G8B8; with it, DXT5 for A8R8G8B8, X8R8G8B8 and A4R4G4B4, DXT1 for every other picture (a grey
one, a palette, a 16-bit one). A texture not found or refused loses its whole GMT (`sub_5DB570` → `sub_5D4A10`).

**What the port did** (`main` a25bbdc5): read TGA of 24 / 32 bits, BMP of 24 / 32 bits, JPEG, PNG and the DDS, refused
the rest (the stage without its map, white where it is lit); read an uncompressed DDS by its masks (exact colours where
the game's are garbled) and made it DXT with `Compressed Textures`; `matsurvey` said "not found" for a file found and
refused, `log.txt` said nothing.

**Ported** (one reader for the cars, the tracks, the showroom, the cockpit and the interface; the PC and the Vita):
- `image.c`: one TGA / BMP reader (`Pic`, `pic_head`, `pic_begin`, `pic_row`) for every kind above, by whole file
  (`image_decode`) and by bands at a level (`image_decode_level`, the Vita's cap and texture cache) with the §9.3 keys;
  `pic_format` gives the format D3DX gives, from which `image_file_alpha`, `image_format_alpha` (the texture's alpha
  channel: every format but X8R8G8B8 and R5G6B5), `image_auto_dxt_format` (`Compressed Textures`: DXT5 for the engine's
  3, 8 and 14, DXT1 otherwise, never a DDS) and `image_dxt_source_bits` (5 / 5 / 5 / 1, 5 / 6 / 5, 4 / 4 / 4 / 4: the
  encoder reads the channels at the file's depth). An uncompressed DDS is decoded as the game's texture holds it
  (`dds_raw_texture`, `decode_raw`); `glview_auto_dxt` no longer compresses a DDS.
- `image_describe`: a file's kind in plain words and whether the port reads it, from its first 128 bytes.
- `log.txt`, once a file for the whole run: "texture: NAME not found: car|track OWNER" or "texture: FILE found, not read
  (KIND): car|track OWNER" (`glview_tex_not_loaded`, called by `spin.c` and `track.c`); no line per frame or picture.
- `matsurvey` counts "maps not found" and "maps found and not read" apart (a line "texture files found, not read: FILE
  (KIND)" per car); `tracksurvey` marks a map "(FOUND, NOT READ: KIND)" and counts `maps-unread`.
- The Vita's texture cache at version 4 (`TEXCACHE_VERSION`): a top-origin RLE TGA whose packet crosses a row is no
  longer read; every entry is made again once.
- Not followed: the lost GMT (the port draws it without the map; `ROADMAP.md`, "A texture not found or refused: the
  game loses the whole GMT"), and PPM, PFM and HDR files, which no installed file is.

**Survey** (every file of the user's `Mods` archives, read only, and of a clean rFactor, classified by its header;
the inventory and the D3DX measurements in the evidence folder, kept outside the repository, `captures/texture_formats`):
| What | Count |
|---|---|
| kinds the port refused, all read by D3DX | TGA grey 92 files (SSTR 33, RallyWorld 56, OrF_Historic 3), TGA 16-bit 61, TGA colour map 3, BMP 8-bit 49, BMP 16-bit 17, BMP bit fields 2 |
| uncompressed DDS | about 6,100 of a format the texture keeps (exact; no longer DXT); 125 drawn as their bytes fall (24-bit 83 of which 44 cubes, A8B8G8R8 17, L8 14, A8 5, A8L8 4, G16R16 2), none of them a map `matsurvey` saw drawn differently in the cars pictured |
| refused by D3DX and the port | 58 empty files, 3 unknown headers, RallyWorld's "U8" DDS, PSD 463 and GIF 13 (source files left in the archives) |
| `matsurvey` SSTR (1,330 cars) | before: 11 maps not found in 9 cars; after: 0 not found, 0 found and not read. The 11 were 7 grey TGA (the Supra MA70's 3 `TOYO_PROXES` maps, the two AE86 / S13 `STARSHARKS.TGA`, the Mustang's `GT350_RING.TGA`, the Calibra's `TIRE.TGA`), the S2000's 16-bit `S2000_BLACK.TGA`, and three 8-bit `MIRROR.BMP` (Ariel Atom, Mazdaspeed3, Venom). 273 materials below their level (a shader name without a GFX block: the game falls to the level below too) unchanged; 10 stages no sampler of the port reads in 4 cars unchanged (stage 5 of SSTR's `...T0S0N0CUBET1N1` blocks, a second normal map: the Ferrari 458's `AluminumDetails_N.tga`, the three Gallardo LP560's `PlasticDetails_N.tga`; the port binds a mod's maps by its seven roles; `ROADMAP.md`, "A big mod's shaders and materials: what remains") |
| `matsurvey` RallyWorld (1,977 cars) | before: 173 maps not found in 38 cars; after: 1 not found (the Aygo's `EVO9WRC10_BODY.DDS`, in no archive), 0 found and not read; the 172 others grey TGA (`*_SPE.TGA` of the Clio RS A7, `WHEEL_MOUSSE_SPE.TGA` of 37 cars, the Punto's `TREAD BUMP.TGA`) |
| `matsurvey` OrF_Historic (926 cars), F1 2000 (23), the stock cars (308) | unchanged: 0, 0, and the stock Panoz `EspGTR1`'s `ledred` (15 cars, not found before and after) |
| `log.txt` of those runs | one line a file: SSTR none, RallyWorld "texture: EVO9WRC10_BODY.DDS not found: car Aygo_1.veh", the stock cars "texture: ledred not found: car GTP_10.veh" |
| `tracksurvey` (RallyWorld's Appennino Aquilano, Santo Stefano's Hc001, Targa Florio's Cerda, the six stock Lienz layouts) | 0 maps missing, 0 found and not read, before and after (their uncompressed DDS were read before too; now as the game's texture holds them) |

**Checked** (PC Release, a window of 1,280 × 720, sound at 2 %; before = `main` a25bbdc5, after = this work):
- The Supra MA70 (`rfm=Shift_Street.rfm opt=Mod_Menus=1 page=VEHICLE+DEV+ONLY veh=MARCJZ.veh spinyaw=320
  menushots=250`): the treads white before, dark and patterned after; 1,601 pixels changed, all on the tyres.
- RallyWorld's Clio RS A7 in its showroom: 211 pixels changed, the wheels' specular maps; Shift Street's 1958 MG MGA
  and Mitsubishi Lancer Turbo (a 24-bit DDS whose map the livery replaces): the same to the pixel.
- RallyWorld's Appennino Aquilano, the Clio behind (`race drive track=AppenninoAquilano rfm=RALLYWORLD4.rfm
  veh=ClioRSA7_01.veh opponents=0 camfixnow camfix=3 shots=12`): 534,092 pixels changed, none by more than 8 levels of
  255: its uncompressed DDS (the `Blank_*` colours, the sky's) drawn as stored instead of their DXT.
- `tools/filefuzz` 900 s (the DDS, TGA and BMP targets through every new reader, `image_describe`, the band decoder at
  levels 0 to 3): no fault. `check_build`: 167 compiled, 0 failed.

### A second map multiplied over the first, kept in the shade (the game's rule) (13 December 2026, `spec_shaders_restes.md` §4.1, §4.2)

**Seen by a player**: in some cars of a WEC 2024-2025 mod, the Corvette Z06 GT3.R among them, parts of the cockpit
without their textures: dashboard, steering wheel, headrest, roll cage and panels a plain pale blue-grey, their real
look only in the patches the sun reaches.

**What the game does**: the shaders named `T0xT1` (`L2DiffuseT0xT1`, `L2SpecularMapT0xT1`, `L2CMapT0xT1`,
`L2BumpT0xT1`...) multiply the second map over the first at every pixel, lit or not: `D × (T0 × T1) × V`. A material's
file says nothing of what each map is.

**What the port did**: on the PC, `~Dynamic Shadows Fade Lightmaps` took every map so multiplied, read at another uv
pair than the first, for a track's lightmap, and made it white where the sun is hidden. On these cars the first map is
a baked occlusion, pale, and the second is the **colour** (the alcantara, the carbon, the switches); a cockpit is
nearly all in the shade, so only the occlusion was left. No file was missing, and `log.txt` had nothing to say.

**Ported**:
- Never on what moves: the description of a program says which of its maps fade (`GfxProgFeat.lightmaps`), and only a
  track's material sets it (`shaders.c` `shader_resolve` with `SHADER_TRACK`, `lightmap_bits`); a car's, the crew's
  and the showroom's car's programs (`SHADER_MODEL`) have none. What is painted on a car turns with it: it holds no
  shadow of the sun.
- On a track, `~Dynamic Shadows Fade Lightmaps` is 0 on the PC as it was on the Vita: the survey below found no
  lightmap to fade, only maps the game keeps in the shade.

**Survey** (every GMT of the user's `Mods` archives and of a clean rFactor, read only; the materials whose drawn shader
multiplies a second map):
| What | Materials (those of every mesh file) | What the second map is |
|---|---|---|
| the WEC mod | 536 in 18 car folders of 22 | colours: alcantara, carbon, grilles, dashboards, lamps, mechanicals; none in the Ferrari 499P, the Porsche 963 and two safety cars |
| Shift Street (SSTR) | 501 in 78 folders | trims, carbon, alcantara, underbodies, wheels |
| RallyWorld's cars | 69 in 19 folders | mirrors' dirt, wheels, underbodies |
| GTPC, Sports Car Challenge | 234 in 11 folders | dashboards, carbon |
| the stock cars, F1 1951, F1 2000, EnduRacers, OrF_Historic | 0 | |
| the stock tracks | 1,281 | a repeated detail of the grass or the road (`GRASS_MULT*`, `ROAD_MULTA`), two ground maps at Essington |
| Le Mans (GTPC) | 705 | the grass' detail; the pit boxes' **team colours** (`LMPBCOL*`) |
| Bryce Canyon | 191 | the ground's **colour map** (`TERRAIN_COLORMAP`), the rocks' and the road's details, occlusion maps (`*_AO`) |
| RallyWorld's tracks | about 11,000 | the ground's repeated detail; Pocketeers' occlusion maps |

58 names of maps on the tracks, read one by one: none is a lightmap with the sun's shadows. The occlusion maps are the
sky's light kept out of a corner: they count in the shade most of all.

**Checked** (Brianza_JR, the same sky and sun before and after, eight views of every cockpit and four of the outside,
22 car models of the WEC mod): the cars with no second map (Ferrari 499P, Porsche 963) are the same to the pixel; the
others change where they were pale: the whole cockpit of the Corvette, the Ferrari 296, the Mustang, the Lexus, the
Porsche 992 and the hypercars, the steering wheel and the dashboard of the Huracan, the McLaren and the Aston Vantage,
the grilles and the undertrays outside. Shift Street's Carrera has its carpet and its loudspeakers' grilles back, and
no longer solid bars where its seams are. Bryce Canyon's road, pale blue under a cloud, is asphalt again; the grass of
Le Mans and Toban keeps its detail in the shade. No file was missing: `matsurvey` finds every map of the mod's 72 cars.

**Cost** (`tools/perf_bench.py`, 2,560 x 1,440, 8 samples, the mod's Corvette among nine others, the smallest time of
three or four runs each, before / after): the card's time a frame at Brianza_JR 2.39 / 2.42 ms in the cockpit, 1.96 /
1.97 TV cockpit, 2.27 / 2.31 trackside; at Bryce Canyon 2.21 / 2.24, 2.53 / 2.54, 2.11 / 2.08: the spread of two runs of
the same program. The loads are the same.

### Remaining effects: sparks, compact state, shape, flow, rubber (the game's rule) (16 November 2026, `spec_effets_restants.md`)

**What the game does** (`docs/specs/spec_effets_restants.md`, certainties there):
- **Sparks**: 29 places per car, fixed in its frame (0 to 12 the ends of the feelers, 13 to 24 the points of the floor, 25 to 28 the wheels), put into the world by the car's pose at the effects' pass. Contacts: 8 sparks, spread 8, relative tangential speed beyond 3.5 m/s, start ½ u (+ u of the other car) + ½ n + (0; 2; 0), against the track on a `Sparks` block, between cars if **both** have `BodySparks` in their `…cockpitinfo.ini`. The AI's floor: 15 sparks, spread 10, front (front wheel on `Sparks`) or rear (without a material test), the side drawn by `rand() % 2` **in the AI's physics pass**. The player's rim: 15, spread 10, beyond `Rim[3]`.
- **Compact state** of 16 bytes per car (wheels, disc glows, engine, number, spread, mask of the 29 places, coded speed), recorded as a **vehicle event, class 1, subtype 2** (6 bytes when the engine and the sparks are zero), at most every 0.125 s + ν/32 and only if it has changed, or every 4 s; read back, it emits the sparks again at each 40 Hz pass.
- **Thrown pieces** (`particle`, 12): dead in 1.255 (nothing to port).
- **Shape**: `Stamps` = the quad turned by the inverse of the camera's rotation (roll included), `Billboards` upright, `Plane` alone in the XY plane; `Box` or `Cross` without `Plane`: no pool. Colour `Color` × 255/256 on the non-deformable ones, white on the marks (`Deformable`).
- **Flow** ("Flow"): sphere under the point `FlowCenter` (of the `…cockpitinfo.ini`) of each car for the smokes and sprays, box of the car for the sparks and drops; all the keys are 0 by default and in the profile (without a setting, nothing acts).
- **Order**: the systems without `AlphaChannel` at the start of bucket 4, the blended ones **at the end of bucket 7**, after all the objects of the view.
- **Rubber and wet band**: alpha = truncation of 254 × `wp_galpha`, each segment done; centre probed (ground at most 1 m above), sides trimmed by 0.25 m (centre shifted by 0.125 m) as long as they have no ground, height max(ground of the centre; mean of the sides) + offsets, edges following the slope across; without ground at the centre, nothing is adjusted.

**Ported** (taken from the work `gfx3-g6-wip`, which did not compile, and finished): `physics.c` / `physics.h` (places of the feelers and of the floor, `phys_fx_places`; requests of the player's floor at the places 13 + j; the AI's floor: front and rear heights by the AI's factors `ai_uf` / `ai_ur`, without their floor, the passes only noting the requests in order and the side `game_rand() % 2` drawn on the steps' thread just after the car's passes (`phys_ai_bottom_sides` in the loop of the passes of the general pass, in its turn; at the end of a whole call otherwise); rims; the requests of the contacts and `BodySparks` of the two cars are those of "Detached parts and objects", unchanged), `spin.c` (`FlowCenter` read next to `BodySparks`, `spin_body_flow_center`), `vfx.c` / `vfx.h` (each place drawn at its fixed point in the car, the request bringing only number, spread and speed; state of 16 bytes, rate, re-emission in the replay), `particles.c` / `particles.h` (emission and preparation of the places in the order of the game's reads, shape, flow, two drawing passes, rubber), `race.c` (axes of the camera, roll included, for the `Stamps`; cars of the flow only when a key asks for it; compact state of the replay in class 1 / 2; radii of the wheels in the replay), `replay.c` (vehicle event 1 / 2 written and read back), `track.c` (passes at the start of bucket 4 and at the end of bucket 7).

**Checked**:
- harness (on da678c8, then on a25aadd): exact `wall` line (`0.186 m / 8 impacts / -221.35`), 32 outputs identical to `refs_base`;
- PC Release, `walldrive` without a window: 134 bursts of sparks in the race (37 before, with the old rules), one wall skid mark (`WallSkidThresh` absent from the file: no more marks, 4 before);
- the smoke (`walldrive simlog`) is no longer identical to `log_ref_current.txt` from step 60: only the grid's order (`ord=`) changes, because the preparation of the places now reads the shared table and `rand()` like the game (spec §7.1), before the draws of the simulated qualifying; at the same source without this work (c9b8732, on da678c8), the smoke is identical byte for byte to `log_ref_current.txt`; the groups and the wipers change nothing more (smoke identical byte for byte to that of the effects).
- **Step E**: the first state of this work drew the side of the AI's floor in `fx_ai_bottom`, that is in the passes, which run on the worker threads: the draw took the worker thread's word, and `simlog` differed between `workers=0` and `workers=2` from step 4020 (the coordinator's recording). The passes now only note the requests; the sides are drawn on the steps' thread, at the exact place where the sequential sequence drew them: in the general pass, just after the passes of each car, in its turn in the loop of the passes, before the collision passes and before the effects' draws (`vfx.c`) that follow each collision pass. Drawing them instead at the end of the call (in `phys_ai_pass`) changed the sequence: `simlog` differed from the old `workers=0` at step 4320. Nothing else in `physics.c` draws from the game's random generator, so noting then drawing just after the passes gives the same draws, in the same order, as drawing them inside. **Proofs**: `simlog` of `workers=0` after the fix **identical byte for byte** to that of `workers=0` before (d978130, the sequential sequence, that of the game's passes); `workers=0` and `workers=2` identical byte for byte; `tools/simscan.py query phys_ai_ahead` (without `track_ground`): 33 functions, no write, no output outside the copied vehicle, the usual reads (constants, `g_ai_tire_model`, `g_ambient_air`, `g_loaded`, `g_pace_skill`); harness `wall` at the reference and 32 outputs identical to `refs_base`.
- **Factors of the floor when the axles are at the same height** (read again in the exe, `sub_5A1630`): at 0x5A3E66 the game computes z_f − z_r and compares it with 0; equal, it stores 1 in the field +0x3298 (front) then 0 in the field +0x329C (rear), at the addresses 0x5A3EB9 and 0x5A3EC1. The "1 and 1" of `spec_effets_restants` §1.2 is therefore wrong: they are 1 and 0, like main's `ai_uf` / `ai_ur`, which the sparks now read.

**Cost on the Vita**: the places are put into the world at each pass (29 transformations at most); the flow costs nothing without its keys; two drawing calls of the effects instead of one.

### Groups of the scene: `Group=` and `GroupMethod` (the game's rule) (16 November 2026)

**What the game does** (read in the exe: `sub_5DF780`, `sub_5E8C70`, `sub_5CF470`, `sub_5CF3F0`, `sub_5CF650`, `sub_5CF5F0`, `sub_5CF7A0`, `sub_5CF8F0`, `sub_5CE060`, `sub_5C8470`, `sub_5CEDC0`, `sub_5CDE10`, `sub_5CDEF0`, `sub_5EAB50`, `sub_5EAF70`, `sub_5D3370`, `sub_5D49D0`, `sub_5EE7C0`, `sub_43A4C0`, `sub_43B2B0`):
- **Reading**: `Group=name { … }` at the scene's level; name kept on 31 letters in upper case; `Type=STORAGE` (0x40) or `INSTANCE` (0x80), the last line wins; `Instance=`, `Light=`, `Link=`, `Adjacent=`: four lists of names (63 letters, a name already there is not taken again). The groups enter the scene's list in the order of the blocks.
- **After the reading of the scene**, group by group: each instance name is searched for in the scene's two lists of top-level instances, **the moving ones first** (`sub_5D49D0`: flag 0x100000), then the fixed ones, each in the file's order, **the children of an instance before itself**; found, the instance enters the group (once) and, if it is a top-level instance, **leaves the ordinary list**; the group draws it with its children. Each light name is searched for among the directional ones then among the omni (`sub_5EE7C0`): an omni found is **removed from the scene's list of omni** and no longer lights anything (no code reads a group's lights). `Link=` and `Adjacent=` find the groups by their name (in the scene's order).
- **Bounds** (`sub_5CE060`): all the vertices of the own meshes of the group's instances (not those of their children; those of a moving instance passed through its matrix); mean and covariance; **Jacobi rotations** (`sub_5C8470`: 50 sweeps at most, threshold sum / 45 during the first four, negligible element set to zero from the sixth, rotations made from the identity, without sorting: direct frame); box along these axes, its 8 corners, its centre, the sphere that contains all the vertices around this centre, its 6 faces turned inwards (triangles of corners 0-1-5, 1-2-6, 2-3-7, 3-0-4, 7-4-5, 2-1-0).
- **Method**: bits 0x1000 (`LinkSingle`) and 0x2000 (`Dynamic`) of the scene; the SCN gives it, then **the camera sets it at each frame**: the car's cameras (cockpit, bonnet, TV cockpit, onboard, swingman: `sub_43A4C0`) `LinkSingle`, the trackside cameras (`sub_43B2B0`) `Dynamic`.
- **Drawing of a view** (`sub_5EAB50`): the list of the moving instances, then the groups, then the list of the fixed ones. Without a method, no group. `LinkSingle`: the **current group** (`sub_5CEDC0`, kept from one view to the next: it stays as long as the camera is in its sphere; otherwise, if it has adjacent groups, the nearest of them whose 6 faces contain the camera, without a sphere test, and **nothing else**; otherwise the nearest of the non-`STORAGE` groups whose sphere and faces contain it), then each of its linked groups (a linked `STORAGE` is drawn); without a current group, like `Dynamic`: all the non-`STORAGE` groups. The test of a group against the view (`sub_5CDE10`, sphere against the 6 planes of the view, then `sub_5CDEF0`, the corners) removes nothing from the picture: its bit 1 is set in every case, except when all the corners are outside the same plane, and each instance is tested in its turn anyway.

**Ported** (`track.c`, `omni.c`, `race.c`): the reading, the search of the instances in the game's order, the removal from the ordinary list, the removal of the omni (`omni_take`), the links and adjacents, the bounds (Jacobi in double), the current group per view, the method set by the camera (`track_group_method`). Each mesh is written into one batch per way of being drawn (the ordinary list if its top-level instance stayed there, each group that has its instance or an instance above): the batches keep their group in their key (`Batch.scg`) and a view draws only those of its groups, as many times as the game draws them (the current one linked to itself: twice). The meshes that an instance of a group has without the port reading them (hidden, without collision) are read for their vertices only.

**Remaining differences**: the order of the batches of the same bucket (moving, groups, fixed) stays the port's (program, material), as for the whole scene; the objects with a matrix (`Dyn`) of a group drawn twice are drawn once; the bounds are computed in double and not in x87 extended precision (only the cases at the limit of a face change); the view test of a group is left to the test of each batch (no effect on the picture, see above).

**Checked** on a test game folder outside the installation (the agent's `gfx4\root`: junctions to `<rFactor>`, the `Brianza` folder copied, `Group=` blocks added to the copy of `Brianza_JR.SCN`), PC, `--root`:
- groups read and bounded: `GSTART` (grandstands `GStandMainA`/`B`, `pitwall_01` to `07`) centre (360.89; 1.44; −245.63), radius 269.27; `GHIDE` (`STORAGE`: gantry of the start lights, `MainOverhead`) linked to `GSTART`; 14 top-level instances removed from the ordinary list;
- stopped on the grid (`camdrive=4 shots=…`): current `GSTART`; cockpit, TV cockpit, bonnet, swingman show the lights' gantry (`LinkSingle`, the linked `STORAGE` is drawn); the trackside camera (`TRACKING001`, `Dynamic`) no longer shows it, whereas it showed it at the same place when the gantry was not in the `STORAGE` group;
- watching an AI's cockpit (`camhold camwait=12 camrow=2 camview=cockpit`): `none` when leaving the sphere at x ≈ 92 (west edge 91.6), `GSTART` when entering it again at x ≈ 630 (east edge 630.2); with two adjacent groups `GA` / `GB`, leaving `GA` tries `GB` by its faces only then goes to `none`, and `GB` becomes current by the general search;
- without a group (all the installed tracks): the smoke is identical byte for byte to that before this work; harness unchanged;
- after the merge with the animated maps of `texanim.c` (a25aadd: batches per instance and per material, also written once per way of being drawn): same groups, same current group, lights' gantry in cockpit and absent trackside (`shots` of the same race).

**Cost**: none without `Group=` (one test per batch and per view on `Batch.scg`); with it, one test of a sphere and 6 planes per adjacent or non-`STORAGE` group and per view, and the bounds at loading (two passes over the group's vertices).

**`ReflectionMapper=`: what is now read in the exe** (`sub_5DF950`, `sub_5EDCB0`, `sub_5ED800`, `sub_5ED0D0`, `sub_5ED490`, `sub_5ED430`, `sub_5ECD90`, `sub_58D060`, `sub_5EAF70`); the rendering has been ported since 16 November 2026, evening (see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)", which corrects the point of `WORLDREF` below: the last car switched to mode 0 or 2, not always the player's):
- the map is a **render target named `RMAP%03dTEX`** (the mapper's rank in the scene): a material takes it by this texture name; 2D for `PLANAR` and `SPHERICAL`, cube for `CUBIC`;
- a mapper named **`WORLDREF`** follows the body of the player's car: the change of display mode of the car (`sub_58D060`, modes 0 and 2) gives it this instance;
- `StaticSwitch` is the **radius** (the map is remade only if the camera is within this radius of the centre): 1 m without the key when the block is read (100 m in the constructor only); `UpdateRate`: seconds of real time between two updates; a mapper that does not follow a moving instance and is not planar is rendered only once;
- `Reflector=`: an instance is kept only if one of its meshes has `Reflect=True` (0x8000000), and only these meshes, in the mapper's sphere (radius of the mesh + reach of its views), are drawn in the map;
- views: plane (`REFVIEW`, 1 to 1,000 m, black background, the reflected copies of the main view), sphere (`REFVIEW`, 170° × 170°, 1 to 1,000 m, grey background 0x808080, at the centre), cube (`REFVIEW00` to `05`, 90°, 0.3 to 2,000 m, grey background, six orientations), all before the drawing of the main view (`sub_5EAF70`).
- None of the 139 installed SCN has a `ReflectionMapper=` block: no `RMAP…TEX` texture exists in the game as it is installed.

### Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule) (16 November 2026, evening, `spec_scene_reflets.md` §14, `spec_circuits.md` §13, `spec_son.md` §15, `spec_hud.md` §15, `spec_lcd_tableau.md` §12)

Work item "rendering, HUD, animated objects, sound" of the inventory (§5, §7, §13, §16). Read again in the exe (copy `p2_5`): the mappers (`sub_5DF950`, `sub_5EDCB0`, `sub_5ED800`, `sub_5ED0D0`, `sub_5ECD60`, `sub_5ED430`, `sub_5EDC70`, `sub_5ED490`, `sub_5EAF70`, `sub_5ECD90`, `sub_58D060`, `sub_5ECFF0`), the wheels and suspensions (`sub_588E20`, `sub_588D50`, `sub_56BBE0`, `sub_58BF10`), the animation of the textures (`sub_5D12F0`, `sub_5D1350`, `sub_5D1640`, `sub_5D1770`, `sub_5D1510`, `sub_5D0950`), the cameras' listener (`sub_43C7B0`, `sub_43DBE0`, `sub_43DC00`, `sub_43FFD0`, `sub_43FFF0`, `sub_547DB0`), the Automap (`sub_4B9E70`, `sub_41ACB0`), the render targets (`sub_5D0FD0`, `sub_5D2400`, `sub_5CCB60`, `sub_5F1DD0`, `sub_5F0830`, `sub_5FEC20`), the small box (`sub_4BCFA0`, `sub_4BC010`, `sub_4BB770`, `sub_4BBF70`, `sub_4BD440`). The rule is in prose in the specs; what follows is what the port does with it.

**What the game does, in short.**
- **`ReflectionMapper=`**: the block creates a target texture `RMAP%03dTEX` (2D for `PLANAR` and `SPHERICAL`, cube for `CUBIC`, side `TextureSize`, a power of 2) entered in the scene's texture registry: any material that names this texture reads it as a stage of its kind. Before each view, a mapper that is due (`UpdateRate` in real time) and remade (followed instance moving, `PLANAR`, or never drawn) draws into its map only the `Reflect=True` meshes of its `Reflector`s, within its sphere, without LOD or VisGroups, if the camera is within `StaticSwitch` of its centre. `WORLDREF` follows the body of the last car switched to display mode 0 or 2 (`sub_58D060`). No installed SCN has one.
- **Wheels**: on the full physics, each wheel is drawn in the orientation of its body (camber, toe, steering) and the hub carrier in its own; on the AI's model, the steering only. **Suspensions**: turned by the camber of the hub carrier; no limit of cars, in the replay either; outside the conditions (or for a wheel that the display mode does not draw, or without a tyre), the mesh keeps its last shape.
- **Animations of textures**: the clock is the material's; the counter is in each primitive of the drawn instance: each car has its own.
- **Instruments**: each car loaded with `Load Opponent Cockpits` = 1 has its instruments, those of its cockpitinfo.
- **Sound**: the cameras' frame (`sub_43C7B0`) gives the sound the point of the track camera (`ListenerPos` if it is set, otherwise its position), the speed of the watched car for the vehicle's cameras, and the level `ListenerVol`, which multiplies each voice. The body scraping of each car is reset to 0 at each pass and requested at each frame, AIs included.
- **HUD**: offset in the lane of the Automap for all the cars by the side byte of the pit points (`sub_41ACB0`); blue and penalties never for an AI; picture of the damage in a target in the back buffer's format (A8R8G8B8); frame of the LCD's pit menu written (0, 0, 0, 0) without blending in an A8R8G8B8 face; without `HUDTEXTURE.TGA`, the small Escape box shows nothing and the mouse, its only input, chooses nothing in it (the box's scale stays at 0): once open, it no longer closes.

**Ported.**
- `track.c` / `track.h`: reading of the block in two parts (`rmap_new`, `rmap_line`), reflectors resolved after the scene (`rmap_resolve`: instances already read, own `Reflect=True` meshes), maps per rank kept from one track to the next, entries `RMAPnnnTEX` of the texture registry (track and cars, `track_borrow_tex`), rendering before the view (`track_mappers_frame`: real-time timer, rules for remaking, centre at the place of the followed instance (the origin of its first placed mesh, which follows a free object), `StaticSwitch`, sphere of each reflector mesh tested alone (batches of one mesh, `Batch.rs`, Dyn included), views `PLANAR` / `SPHERICAL` / `CUBIC` and their backgrounds, `PLANAR` without a plane by the main camera with flipped culling (`glview_scene_flip`)), `TextureSize` that is not a power of 2: loading of the scene in error ("Error initializing scene file …"), like the game; the beams' pass now takes only the view's batches (a batch of a group or of a mapper is no longer lit a second time there), `track_mapper_follow`, `track_planar_mapper`, lines `reflection mapper …` in `log.txt`.
- `gfx.h`: `gfx_cube_from_targets` (vitaGL: the six faces read back and resampled into longitude / latitude on the CPU, like any cube map of the console, `PORT_VITA_CUBE_LATLONG`; Vulkan: copy of the faces into the cube's layers).
- `race_draw.c`: `worldref_frame` (the car of modes 0 / 2), `track_mappers_frame` before the main view (time in `prof mirror`); the player's wheels in the axes of the full physics (`phys_wheel_axes`); `sound_listener_cam` at each prepared view; `race_map_lane` for each car of the Automap; instruments per set (`cockpit_set_use`).
- `spin_car.c`: `wheel_transform` in the axes of the wheel and of the hub carrier, suspension turned by the hub carrier's camber, dynamic ring of blocks (no more limit in the replay), last drawing of each wheel kept per car outside the conditions (`SuspCar`: the mesh's last shape, like the game), `CarAnim` (state of the animated pieces per drawn car, made at its first drawing), set of instruments per model (`ck_set`), copies of the plane removed from the main view with a `PLANAR` mapper.
- `cockpit.c` / `cockpit.h`: `CockpitSet` (cockpitinfo, faces, fonts, pictures, handles) per cockpit model; handles coded with their set; frame of the LCD in colour 0, alpha written as it is.
- `physics.c`: friction reset to 0 at the start of each pass; `phys_wheel_axes`. `ai.c` / `ai.h`: relay of each AI's friction (`ai_sound`). `sound.c` / `sound.h`: listener of the cameras (`sound_listener_cam`, `ListenerVol` in `voice_apply`), friction of the other cars in `SoundOther`. `hud.c`: Automap of all the cars, small box without the atlas (nothing drawn, pointer without a line; the Vita keeps its keys through `~Exit Box Keys`).
- PC (`rfpc`): `vkg_cube_from_targets` (copies of the faces, barriers), targets with the copy usage, `vk_tex_cube_blank`, `n_cube_from_targets` of the null engine.
- Test words: `rmaptest` (a `WORLDREF` `CUBIC` 128 mapper on the grandstands and low walls of the pits of a scene that has none, without writing any game file), `rmapshow` (the maps above the HUD, six faces per cube); `log` writes "wheels drawn: axle tilt …".

**Port choices.**
- `~Shared Opponent Cockpits` (Vita 1, PC 0): on the console, an AI model with another cockpit shows the instruments of the player's set. Each set holds the faces and the pictures of its model: in a mixed field (`ANY_DEV_ONLY`, 12 AIs, PC), 7 opponents' sets, from 4 faces of 128² to one face of 512² and an LCD of 256² each, that is of the order of 1 to 4 MiB per set on the console (three textures and one picture per face, CPU path): too much for the Vita's heap.
- `~Reflection Map Seconds` (0 on both machines): a key for a console that could not keep up (at most one map every N s). Measurement in Vita3K (Brianza_JR, `rmaptest`, OWChallenge06, 6 AIs): 8 to 10 ms per `CUBIC` 128 map (waiting for the GPU, read-back and longitude / latitude resampling, `PORT_VITA_CUBE_LATLONG`), worst 23 ms; 60 fps held at the game's rate (0.2 s), longest frame 39 ms. Line `reflection mappers:` of the journal every 50 drawings.
- The maps of a mapper are kept from one track to the next by rank (a car may still hold one).
- `WORLDREF` waits for its first car: the game gives it one when placing the cars, before its first frame; the port plants its field a few frames later (without this the first map was made at the origin).

**Remaining differences**: none. No installed content has a mapper or `ListenerPos` / `ListenerVol`: checked on a test scene and by `rmaptest`.

**Checked** (18 November 2026, rebased on main fa70259):
- Harness: `wall` line at the reference (0.186 m, 8 impacts, engine intact, x −221.35, wall −251.5), 32 outputs identical to `refs_base`.
- PC (copy of `rfpc` 5ce2115 + the PC's patch, sound at 2 %): smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` identical byte for byte to `log_ref_current.txt`, `workers=0` and `workers=2` identical (3,320 lines); `tools/simscan.py query phys_ai_ahead`: 36 functions, the only writes the counters `g_tq_*` of `track_ground` (like main); Release and Debug without a warning; Debug with `rmaptest rmapshow` and `devicelost` (`window.txt`): the device remade in 1.1 s, the faces and the cube remade cleared, then the map redrawn in its turn, `vulkan: validation: 0 errors, 0 warnings`. Test game folder outside the installation (`--root`, read-only junctions, removed since, game files checked): copy of `Brianza_JR.SCN` with `Reflect=True` on the grandstands and the low walls and three blocks `WORLDREF` `CUBIC` 128, `TESTSPHERE` `SPHERICAL` 128 following `GStandMainA`, `TESTPLANAR` `PLANAR` 128 without a plane: `reflection mapper WORLDREF: CUBIC 128x128 (RMAP000TEX), UpdateRate 0.200 s, StaticSwitch 3000.00 m, TrackingIns none, 9 reflector(s) of 9 named`, the six faces (`rmapshow`) show the grandstands and the low walls on the grey background, the map follows the car; `TESTSPHERE` centred at the place of `GStandMainA`, (0; 0; 0): the pivot of its GMT; `TESTPLANAR` drawn by the main camera (black background); Debug `vulkan: validation: 0 errors, 0 warnings` with the three; `TextureSize=100`: `Texture RMAP002TEX is not power of 2 size (100): Error creating reflection mapper TESTPLANAR`, then `Error initializing scene file …` and the session does not start; `rmaptest` on the installation: 34 reflectors, `first drawn at (236.2 -5.0 -269.6), following WORLDREF's car`. `lcdtest` (rTrainer of `OWChallenge06`): the player's seven pages, the replay, then a watched AI and its pages. Mixed field `ANY_DEV_ONLY` (12 AIs): one set of instruments per model (`body N instruments (set N)`, 8 sets).
- Vita3K (lock taken and given back, `xfg.PLR` restored as it was, `autotest.txt` removed): Brianza_JR, `OWChallenge06`, 6 AIs, `walldrive rmaptest rmapshow`: 60 fps, `WORLDREF` follows the car from its first map, cost above; **effects**: bursts of sparks at the wall (`spark sprays 8` then `29` per block), wall marks, 136 to 272 marks placed (`Stamps`), 40 to 80 live particles; cost `prof fx` 0.14 + 0.03 + 0.04 ms per frame (emission, frame, drawing), `particles` 0.02 to 0.07 ms: nothing for `port.h`; the flow (`FlowCenter`) has no installed key. `lcdtest facecheck`: `facecheck LCD: 300 compared, 0 differ` (the fast path and the reference, frame of page 2 included); the picture of page 2 has 1,086 pixels (0, 0, 0, 0): the frame. Wheels: `wheels drawn: axle tilt 1.50 -1.50 1.63 -1.62 deg`.

**What changes on the screen or in the sound with the installed content** (to compare with the real game):
- **Wheels of the player's car** (full physics): drawn in the orientation of their body: camber and toe visible (rTrainer: about 1.5° when stopped). Screenshot before / after of the rear view (`camdrive`, Brianza_JR): the rear wheels are tilted, top inwards, after the change.
- **Drawn suspensions** (cars with `SuspIns`, rTrainer, AE86, FBMW…): turned by this same camber; in the replay, all the cars within 50 m (no more limit of 4); outside the conditions, the last shape stays.
- **LCD of an AI of another model** (PC, `Load Opponent Cockpits` = 1): watched from its cockpit, it shows its own pages instead of the file's picture.
- **Frame of the LCD's pit menu** (page 2): pixels (0, 0, 0, 0) instead of opaque black; visible only if the LCD's material takes the alpha of its face.
- **Automap**: an AI (and the safety car) in the pit lane, on a point of a branch, is shifted by 0.005 × the height above or below the line, as the player's car already was. The screenshot that settles it: practice session of Brianza_JR with 12 AIs, at the moment when the AIs leave the pits.
- **Sound**: the body scraping of an AI (sound 39) is heard, at its point, at each pass where it scrapes a wall or a car.
- Nothing else: no mapper, no `ListenerPos` / `ListenerVol`, no `Group=` in the installed SCN; `HUDTEXTURE.TGA` is present. The animation counters per car change the picture only if two cars of the same model have a texture that plays by itself (modes 1 to 4) and are drawn a different number of times; their number in the installed cars has not been recorded.

### Objects according to the state: blurred wheels, tread, lights, discs of the AIs, showroom (the game's rule) (18 November 2026, `spec_objets_etat.md`)

The user's observation: the port did not change the wheels with the speed ("the wheels of the car that change model to a blurred model with the speed"), on all the cars. Read again in the exe (copy `p2_2`, behaviour only), with everything that the engine shows or changes according to a car's state; spec `spec_objets_etat.md`.

**What the game does, in short** (H unless stated).
- **Blurred wheels** (`sub_588A70`): they are not other meshes but **texture images**. On each mesh of the instances `LFTIRE`, `RFTIRE`, `LRTIRE`, `RRTIRE`, any primitive whose base stage has several images receives image 0 below 16 rad/s of rotation of its wheel, 1 from 16 to 64 rad/s, 2 beyond (thresholds, without a fade), set when the band changes ("set image k" of `spec_circuits` §11.0: the counter becomes k if it is below the number of entries of the reading order; the file shown is entry k). Player on the full physics: at each frame, without a gate; AI, safety car and player handed to the AI: only within 400 m of the camera on the ground; replay: with the recorded speeds, without a gate; showroom: image 0. Installed: sidewalls `TR_WALL_STK00..02` of the NSC, rims `SPK*_HYB` and webs `SPK*_SPIN` of the Howston, Rhez, Rayzor, Venom and Panoz, `BMWRIM`, `BMWSPOKES` and `07TYREWALL` of the FBMW, `F_TR_WALL` of the Formula IS (order 2-1-0), rims and tyres of the Hammer, `RD_WSPIN_` of the rTrainer, 37 materials of RallyWorld; 163 GEN of `GameData` and 149 of RallyWorld have some. The NSC's `STK_xxWHEEL_SPIN.GMT` are those of the showroom (`NSC06_Spinner.gen` cites them).
- **Tread** (`sub_588B50`, `sub_588A30`, `sub_55DC40`): the materials named `TREAD`, `TREADMED`, `TREADLOW` of a wheel then receive the image of the car's compound (0; 1 "Intermediate Compound", 2 "Wet Compound", 3 "Monsoon Compound"). Installed: RallyWorld's F2, Mustang GT500 and Shiden, none of whose compounds carries these names: image 0.
- **`AUX…TIRE` wheels**: the image of their wheel, then that of the compound (none installed).
- **Lights**: the same "set image k", so the image shown is the entry of the reading order; an image outside the order keeps the previous one. Installed: `RAINLIGHT` of RallyWorld's F2 and VW Polo has the order 1-0 (file `rain01` dark off, `rain00` red on).
- **Hot discs of the AIs** (`sub_59B790`, 8 times per second for a car on the AI's physics, `sub_4625A0`): one temperature per axle, dT/dt = ½ H (P_l + P_r) + (C₀ + C₁ |v|)(T_amb − T), P = max(0, brake torque − rolling resistance) × |ω|, H, C₀, C₁ = 0.53 × the sum of the two `BrakeHeating`, `BrakeCooling[0]`, `BrakeCooling[1]` + `BrakeDuctCooling` × duct, T_amb the mean of the air and of the track; the `DISCGLOW` glow over the `BrakeGlow` range (M) as for the player. The glow of each car enters its compact state of the effects (bytes 4 and 5) and a replay shows the recorded one (`sub_59B9E0`, cases 2 and 3).
- **Showroom** (`sub_4E8190`, `sub_4CD6F0`): wheels at image 0 and turned about the car's axis (+0.041 rad the front left, −0.041 the front right, ±0.016 the rear ones: negative camber, direction M); `COCKPIT` and `MIRROR` off.
- **Wipers**: the frame's loop moves only two of them (`WIPERLEFT`, `WIPERFIGHT`); `WIPERREAR` keeps its orientation (corrects `spec_retros_cockpit` §5).
- **Arms**: animation `CATSTEER` of the meshes of `ARMS` at the time steering + 0.975: **no installed content** (no `ARMS` instance, no animation, no animation file, reader without a caller): not ported, nothing to check.
- Read again without a difference: rotation and steering of the wheels, drawn suspensions, steering wheel, headlights, brake lights, reversing, rain (blinking), warning, projector, backfire, driver, helmet, cockpit and display modes, debris, mirrors, windows (meshes of `COCKPIT` or of the body, followed by the modes).

**Ported.**
- `spin.c`: `spin_tyre_instance` (the four exact names and the `AUX…TIRE`, in the race), `spin_frames` (only the images that the rule can show are loaded: entries 1 and 2 of the order, 1 to 3 for `TREAD*`, entry 0 being the piece's texture); these pieces have the per-car counter of §11.0 (`CarAnim`), and `spin_draw_car` computes the band of each wheel (`g_spin_band`, gate of the 400 m for an AI, nothing for a detached part); lights on this same counter (`light_image` then the reading order; `light_frame` stays for a piece without a clock); glow of the AIs' discs (`spin_set_ghost_discs`); showroom: `showroom_tilt` (drawing, shadow map, shadows received), `COCKPIT` and `MIRROR` with their children not loaded; two wipers moved.
- `spin.h`: `SpinWheels.spin`, `spin_set`, `spin_gate`, `tread`.
- `physics_state.c`: `phys_wheel_spin`, `phys_tread_image`, `phys_ai_discs`, `phys_ai_disc_temps` (fields `Wheel.ai_heat`, `ai_cool0`, `ai_cool1`, `Car.ai_disc`, set at placement to the mean of the air and of the track). Corrected on 27 November 2026: in kelvins as the game's, from the air + the float 273.16 at placement, the cooling C1 |v| + C0 of the axle's sums apart; `phys_ai_disc_temps` gives deg C ("Multibody in double precision on the PC", thirteenth part).
- `ai.c`: `Bot.wspin`, `tread_img`, `disc_t` recorded by `pull_car`; discs 8 times per second in `ai_tick` (`g_disc_next`), with the other changes of the loaded car; the glow given to the compact state before each pass; `ai_wheel_spin`, `ai_disc_temps`.
- `race_replay.c`: `car_ai_spin` (AI: its speed, gate of the 400 m; replay: the recorded speed), safety car, player (`phys_wheel_spin`, gate when the AI drives it; replay: recorded), temperatures of the discs of the AIs and of the safety car; in the replay, the recorded glow of each car; the recorder takes for an AI and the safety car the rotation speed of their model (the game: +0x2974), and no longer the forward speed divided by the radius.
- `vfx.c`: the glow of the discs in the compact state (bytes 4 and 5, × 15 on 4 bits, wheel 0 in the high bits; the port put 0 there), `vfx_set_glow`, `vfx_state_glow`.

**Objects of the archives that nothing cites** (local tool `objscan\objscan.py`, outside the repository): `GameData` 29,309 GMT, 1,511 not cited; RallyWorld 390,396 GMT, 1,431 not cited. Patterns: `_SPIN` 13 and 9 (showrooms not mounted, leftovers), `BLUR` 0, `DMG` 7 and 8, `WIPER` 4 and 5, `LOD` 238 and 165, `SHADOW` 114 and 25 (including `BrianzaShadows.mas`, which no scene cites), work versions (`WIP_*`, `*_OLD`) and variants never mounted. The exe builds no GMT name: none of these objects is loaded by the game, nothing to port.

**Checked** (18 November 2026, on main adc9e9a):
- Harness: `wall` line at the reference (0.186 m, 8 impacts, engine intact, x −221.35, wall −251.5), 32 outputs identical to `refs_base`.
- PC (copy of `rfpc` fd494d6, submodule on this branch, sound at 2 %): smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` identical byte for byte to `log_ref_current.txt`, `workers=0` and `workers=2` identical (3,320 lines, at each step); `statecheck`: 0 states changed after their last save; `simscan` of `phys_ai_ahead` unchanged (nothing new in the parallel passes). Discs of an NSC AI (Brianza_JR, without a window): from 280 to 761 °C at the front when braking from 74 m/s, fallen back to 330 °C in 30 s (the default `BrakeGlow` range starts at 750 °C: a faint glow).
- Vita3K (lock taken and given back, `xfg.PLR` restored as it was, `autotest.txt` removed; screenshots of the game's window alone by its handle; before = VPK built on adc9e9a; words `race drive log track=Brianza_JR steps=1 nopad cmd=Swingman_Camera@2,Swingman_Left@3+0.7,Toggle_AI_Control@6`, the player's car driven by the AI, side view):
  - NSC (`rfm=NSCRS06.rfm`): when stopped the yellow lettering of the sidewall; at 32 km/h (26 rad/s) image 1 (lettering smeared), at 110 km/h image 2; before: the lettering sharp at any speed.
  - Formula IS (`OWChallenge06`, `veh=form06_01.veh`, order 2-1-0): when stopped the file 02 (as before), at 58 km/h the 01, at 158 km/h the 00.
  - FBMW (`veh=NH07.veh`): "BRIDGESTONE POTENZA" sharp when stopped; blurred at 56 km/h, white band and disc rim at 156 km/h; before: sharp at 81 and 123 km/h.
  - Hammer (`SRGrandPrix05`): spokes of the rim and "TRACKMASTER" sharp when stopped, disc rim at 51 then 89 km/h; before: spokes sharp.
  - RallyWorld's F2 (`rfm=RALLYWORLD4.rfm veh=form_02.veh`): rain light off dark (file `rain01`); before: red (file `rain00`, that of the light on).
  - Showroom (`page=MAIN+MENU`): Formula IS, front and rear wheels leaning inwards seen from the front and from the back, straight before; NSC: nothing visible (wheels under the fenders).

**Cost on the Vita** (Vita3K, same words, before / after, mean of the `prof:` blocks of the race): **no extra draw or triangle** (Formula IS 419 / 419 draws, 120,231 / 120,217 triangles; FBMW 405 / 405; Hammer 630 / 631; the cars 1.84 / 1.79 ms, 2.45 / 2.32, 2.67 / 2.67: the emulator's noise); textures of the cars in the GPU heaps (line `mem drive`): player +1,366 KiB (F2, FBMW), +2,731 KiB (Formula IS, TGA sidewalls), +85 KiB (Hammer), opponents +2,738 KiB (field of rF3 and of FBMW), +0 (RallyWorld's field); heap +16 to +35 KiB; discs of the AIs: a few operations per car 8 times per second. Nothing that the console cannot hold: no line of `port.h` (the textures stay below the port's budget: `textures made smaller 0, not loaded 0`, `no room for 0 textures` in all the tests).

**The other stages' images** (28 November 2026, read for the rain treads' relief: `spec_objets_etat` §3.2, `sub_602C40`,
`sub_5D1350`). Every stage of the level a primitive is drawn with shows, at each draw, its own file at the primitive's
one counter: a stage of one file that file, a stage of several the entry `order[|counter|]` of its own reading order
(its file 00 when the animation is stopped). The port did it for the base stage only, and loaded another stage of
several files by its name without a number (`f_tr_wall_s.tga` for the Formula IS's sidewall, whose files are
`F_TR_WALL_S00` to `02`): the file of that name when the MAS had one (the Formula IS and the rF3 carry small or other
unnumbered files beside the numbered ones), else no map (the rTrainer's `TRAINER_TIRE`, `ft_trackmaster_s_` and
`_b_`: "not found" in the survey). Now (`spin_survey.c` `spin_mat_for`, `spin_textures.c` `want_stage`, `upload_stage`; `SpinMat.img`;
`texanim_entry`; `draw_part_tex` with `g_part_entry`): such a stage loads its files `<name>NN` of the entries 0 to 3 of
its order (the blur's bands, the compound's images: `STAGE_IMAGES`), entry 0's in the material as before, and a part
whose counter is set draws each of those stages with its own entry's file (a longer playing animation of a stage that is
not the base keeps its entry 0's beyond entry 3: not surveyed in the installed cars). **Measured** (main `aed8e2d`
against the branch, a stock rFactor 1.255 installation read only, a window of 1,280 × 720): Brianza_JR (`wseed=7`, the OWC06 field from an
outside camera, 6 moments) and `coreasmod` differ only on the wheels of the player's rTrainer (its `TRAINER_TIRE`'s
specular and bump maps now drawn; 45,781 to 46,825 pixels, 6,332 with `coreasmod`) and on the time of a message box; the
OWC06 showroom on the Formula IS's wheels (`F_TR_WALL_S02` and `F_TR_WALL_B02`, the game's, in place of the unnumbered
files) and on its video; everything else the same pixels. Cost: no draw added; the player's car's textures in the GPU
heaps (the port's count, line `mem after planting the field`, the share a Vita's budget counts) +5,980 KiB with the
Formula IS (its sidewall's specular and bump maps: the three files of each, 256 × 256 and 512 × 512 TGA, in place of
one unnumbered 128 × 128), +3,432 KiB with the rF3, +400 KiB with the rTrainer: the files the game itself loads for
those stages; the frame the same (564.6 and 579.5 frames a second on `main`, 571.9 and 575.1 on the branch, two runs
each of the Brianza_JR scene).

**What changes on the screen with the installed content** (to compare with the real game):
- **Wheels of all the cars** (player, AI, safety car, replay): sidewalls, rims and discs of the animated materials go to image 1 from 16 to 64 rad/s of rotation of the wheel (about 20 to 78 km/h for a wheel of 0.34 m) and to image 2 beyond: NSC, Formula IS, FBMW, Hammer, Howston, Rhez, Rayzor, Venom, Panoz, rTrainer, rF3, 149 GEN of RallyWorld.
- **Rain light of RallyWorld's F2 and VW Polo**: dark off, red on (the reverse of before). The Polo does not have the files `RAIN00`/`RAIN01`: nothing changes there.
- **Discs of the AIs and of the safety car**: they go red after heavy braking (beyond 750 °C with the default range), like the player's; in the replay each car shows the recorded glow (before: the temperature at the start of the replay).
- **Showroom**: wheels tilted inwards (2.35° at the front, 0.92° at the rear). The direction of rotation is deduced (M): to be confirmed in the real game.
- Nothing else with the installed content: no `AUX…TIRE`, `MIRROR` or `WIPERREAR` instance; the `TREAD*` stay at image 0 (no compound "Intermediate / Wet / Monsoon Compound" in the TBC of their cars); no `CATSTEER` arm.

**Remaining differences**: none in the ported rule. Outside the porting, without content to check it: the `CATSTEER` animation of the arms (no installed content, animation format not read). Direction of the showroom's camber and exact formula of the rolling resistance of the AI's discs: **M** (spec §5, §7).

### Rendering outside shadows: what remains open (16 November 2026)

Inventory of the rendering's sub-work items stopped before the end (the user's agent limit), with their exact state; the specs are written in full.

- **Program families**: done on 16 November 2026, see "Program families, shaders in assembly, omni registers of the mods (the game's rule)" (formulas per file and `Define`, text common to both machines, assembly translator, omni registers of the mods; checked against the game's shaders themselves).
- **Remaining effects**: done on 16 November 2026, see "Remaining effects: sparks, compact state, shape, flow, rubber (the game's rule)".
- **Registry of the materials by name and textures shared between the track and the cars**: done on 16 November 2026, see "Materials and textures (the game's rule)" (`matreg.c`, `track_borrow_tex`).
- **Ctrl+F counter and memory gauge**: done on 16 November 2026, see "Loading screen and what remains of the display (the game's rule)" (`vidstats.c`, `plat_ttf_atlas`); **DXT encoder and A4R4G4B4 of D3DX**: done on 16 November 2026, see "DXT encoder and D3DX's filter (measured on d3dx9_30)".
- **Registers of the omni in the mods' shaders** (`i0`, c72, c136 / c84): done on 16 November 2026, see "Program families, shaders in assembly, omni registers of the mods (the game's rule)" (`hlsl_omni`).
- **`Group=`**: done on 16 November 2026, see "Groups of the scene: `Group=` and `GroupMethod` (the game's rule)".
- **`ReflectionMapper=`**: done on 16 November 2026, evening, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".

### Analogue cockpit

**How the game draws** (`docs/specs/spec_aiguilles.md`):
- **Dials and displays.** The game marks their textures as render targets: bit 0x2 of the GMT's stage flags, a single level, without depth. At each frame, it copies the file's picture into them, then the GPU draws on top the peak needle, the needle, or the glyphs of the displays. These are quads in pixels of the face, with vertices rounded to the pixel, blended in SRC_ALPHA / INV_SRC_ALPHA with alpha test.
- **What the port does (13 November 2026, see "Rendering and HUD optimisation" and "Console fixes of the rendering optimisation").** Each dial and display has a face (`Face` in `cockpit.c`). By default, on the console as in Vita3K, the CPU recomposes only the rectangle that the old and the new needle cover (or the rectangles of the texts that change), then writes it in place into the next of the face's three textures of one level, like the game's targets with one level (since "Single-level cockpit faces, memory sharing, mirror"; before: a new texture with its mips at each change, about 15 ms per face on the console, kept behind `facemips` in `vita3k.txt`). The targets drawn by the GPU as in the game (copy of the background, peak needle, needle or glyphs) serve only on request (`gpufaces` in `vita3k.txt`): on the console, the startup test said they were good (their memory contained the picture) and the cockpit showed them empty. In all cases, a face is remade only if the corners rounded to the pixel of its quads change: the needle moves to the pixel as in the game (before: by steps of 2°). The LCD and any display of the cockpit take up the same face.
- **GPU attempts that failed (12 November 2026).**
  - `GlTarget` targets drawn in 2D, like the game (e30037b). They work in Vita3K, but stay empty on the real Vita (opaque dial, without picture or needle), even with depth, clearing and scissor set like the mirror. The mirror, for its part, goes through the path of the 3D scene and is displayed.
  - Second needle pass on the dial's mesh, with a texture matrix. Invisible even in Vita3K, even with an identity matrix, without lighting and opaque.
  - Cause not found by reading vitaGL. The startup test of 511074a (simple target, target opened like the mirror, reading of the target, single minified level) read on the console a right picture in each target, and yet the faces stayed empty on the screen: reading the memory back does not say what the cockpit shows. The test now runs only on request.
- **Taken from the game, kept with the CPU drawing:**
  - the analogue speedometer is always in km/h (`Speed Units` changes only the digital display);
  - for a watched AI, the dials show the temperatures and pressures of the player's engine and a fuel gauge at 0.5;
  - the blinking of `LEDLF` is put back in the game's phase.
- **Taken with the LCD display (see "LCD display of the dashboard")**: power from the player's ignition; rev LEDs all on with the ignition on and the engine stopped; status LEDs only for the player or an AI on page 0, 1 or 6; update of the instruments whatever the camera (a face remade only if its mesh is seen).
- **Taken since (work item 5):** `LEDFR` on disqualification or penalty due, bit 0x2 (render target) for the dials too, see "HUD and cockpit: work item 5".

Keys `<Prefix>Range=(min,max,begin,end)`, `Needle`, `Center`, `Clockwise`, `Background`, `NeedleMap`, `NeedlePeakMap`.

Fraction `f = (v-min)/(max-min)` (not clamped).

- Clockwise: `span = end≥begin ? 360-(end-begin) : begin-end`; `angle = begin - f*span`
- Anticlockwise: `angle = begin + f*span`

Units shown like the game:

- Temperatures **°F** (`C*1.8+32`)
- Pressures **psi** (`kPa * 0.14503774`)
- Speed according to "Speed Units" (km/h or mph)

Peak needle = current maximum. The needle and the peak needle are quads on the dial's background (same placement: 0° puts the edge v=0 towards the right, y downwards, size = bitmap × `Needle`, pivot = `Center`, corners rounded to the pixel). On the GPU: the face is a target, the background is copied into it then the two quads are drawn (SRC_ALPHA / INV_SRC_ALPHA, alpha test > 0). On the CPU: the same quad is rasterised as the GPU would do it (two triangles, interpolated coordinates, bordered bilinear sampling, alpha test, blending), only in the changed rectangle; the face stays opaque. A quad drawn on top of the view (depth test off) fell like a HUD, not on the speedometer. The digital displays and the LCD are remade only when the list of what they draw changes (bilinear glyphs, CPU as GPU); the LCD's timer is to the millisecond (see "LCD display of the dashboard").

The analogue background is recognised by **texture name** (`Tach.tga`, etc.), the digital display by **material name**. Cap 512 px. Observations of the console (before 13 November, cause not proven): an empty vitaGL FBO replaced the speedometer by black; a single mipmap level was read in pure blue `(0, 0, 255)` by the 3D rendering; a `glTexSubImage2D` or a `glTexImage2D` on the same id gave a flat blue `(0, 0, 126)`. The startup test measures the first two on the machine: a CPU face is a single level if a single minified level reads right (as it is, or with a mip count of one level, `GL_LINEAR_MIPMAP_NEAREST`), otherwise it keeps the old path (new texture with its mips at each change). On the console, the test of 511074a read a single minified level right on the screen (`single level minified upside down (FFFF0000)`: rows read back in the other order, right picture); without the test (the rule), a CPU face is a single level. The CPU writes the changed rectangle directly into the memory of a texture that the GPU no longer reads (three textures in turn, `glview_write_rect`), without `glTexSubImage2D`.

The blue rim of the dials is in the speedometer's picture, not in a second mesh. `ZR_TACH.TGA`, `ZR_SPEEDO.TGA` and `ZR_FUELLVL.TGA` keep the outside of the circle in blue `(0, 0, 255)` with alpha 0: it is the stage's chroma colour (flag `0x80`). The material replaces the framebuffer (`ONE` / `ZERO`, not the material flag `0x800`), so this blue is drawn and the lighting brings it towards `(0, 0, 126)`. Before the upload, these texels are composed on black; the opaque drawing of the dial does not change. The same flag discards the transparent texels of the other materials (LED `CLEARLED`, magenta). The card `BLACK.DDS` behind the dials is a DXT1 entirely zero, which the GPU reads in blue; it is replaced by an opaque black at the file's size, with the same mipmap chain as a dial.

`RelativeTachometer=1` (ZR) ignores the max of `TachometerRange` and sweeps up to the limit revs. On the ZR the file says 0..7000, the limiter is at 7500.

Defaults of the constructor, before the file: speedometer and rev counter `Needle=(1,1)` and angles 302→85; the others `Needle=(0.5,0.5)` and 210→330. `Clockwise` is 1. The AE86 replaces the rev counter (`0..11000`, 265→24, `Needle=(1,1)`, `Tach.tga` / `tach_needle.tga`) and gives no centre.

### The cockpit info's upgrade lines, `CPIT=` (the game's rule) (26 November 2026, `spec_physique_inventaire` §3.3)

**The game's rule** (read in `sub_590CB0`, `sub_5662B0`, `sub_586E20`, `sub_5641F0`; the spec): at each vehicle's
graphics load the game merges its cockpit info before reading it: the file of the VEH's `Cockpit=` (the VEH file itself
when it names none that is found), then, for each upgrade type in the upgrade file's order whose vehicle level exists,
an empty line and that level's `CPIT=` lines without the prefix. The levels are the HDV's (the player's installed ones
or an AI car's `AIUpgradeClass`, then the track's configuration; a type not named is level 0). The reader takes the lines
in order: an upgrade's key replaces the file's.

**The port before**: the cockpit info file alone, for the dials, the displays, `WheelOffsets` (the tyres' centring,
"Detached parts: thin pieces jumping, and the wheels' objects (the game's rule)"), the wipers, the wheel's axis and the
cameras' keys.

**Ported**: `physics_load.c` `phys_cockpit_text` (the upgrade file's reading `up_load` keeps each level's `CPIT=` lines beside
its `HDV=` lines, a line beginning with `CPIT=` exactly; the levels of `up_levels`, the HDV's), read by `spin_load.c`
`load_cockpit_info` for the race models (the player's car with the player's levels, an opponent body with an AI car's;
the showroom reads none, as before) and `race_cameras.c` `load_vehicle_cams` (the eye, the target, the mirror, the vibration).
A log line `spin: cockpit info FILE with N CPIT line(s) of its upgrades` when some are merged; the cockpit's report
(`cockpit displays: ...`, every run) now gives each dial's range and direction.

**Installed**: only the Hammer's upgrade file has such lines ("Racing Cockpit": six dial lines; the "Sport" and
"Racing" tyres: `WheelOffsets`).

**Read again on 30 November 2026** ("A car's sounds from its upgrades, default.sfx's folder, an empty value (the game's
rule)", `spec_son` §19.1): the game's reader of the upgrade file counts no brace; `up_load`, which the cockpit and the
physics read, reads an `UpgradeType` line at depth 0 only and skips the types after a brace too many (1,078 of the
installation's 1,530 upgrade files; the Hammer's is not one). The sounds read the file the game's way (`up_load_game`);
the cockpit and the physics read it so since the same day (`upfile_load`: "The upgrade file read once, the upgrades
bought as in the game, a replayed car's levels (the game's rule)").

**Checked** (PC, a window of 1280 × 720, sound at 2 %, a copy of the smoke's `UserData` whose `SRGrandPrix05.cch` gives
its owned Hammer, `rfactor_20.veh`, the installed levels `Cockpit=2` and `Tires=2`; `race drive log track=Brianza_JR
rfm=SRGrandPrix05.rfm steps=1 nopad opponents=3 shots=7,9`): main reads the file's dials, this change logs
`Hammer_cockpitinfo.ini with 7 CPIT line(s) of its upgrades (the player's levels)` and its dials are the racing
cockpit's: water and oil temperature 120 to 280 (the file 100 to 250 and 140 to 280), oil pressure 0 to 60 (0 to 100),
fuel pressure 0 to 8.5 (0 to 100), the fuel level 172° to 15° clockwise (30° to 160° anticlockwise); the pictures show
the fuel level's and the fuel pressure's needles moved. PC smoke (no Hammer): identical to main's.

### LED

- RPM: slots 00..31. `LED182/175/170/165` → slots 31..28
- `n = round(rpm / (revlimit - max(0.01, 0.5*RevLimitLogic)) * 32)`; LED i on if `i < n`
- `LEDLF` blinks if the tank's fraction is below 0.05 × `Fuel Consumption Multiplier`; `LEDSL` blinks on overheating; running lights during the launch control (work item 5)
- `LEDPSY` on in pit states 1..3
- `LEDFR` disqualification (blinks) or penalty due, `LEDFY` like the yellow icon, `LEDFB` blue flag; `LEDPSR` never
- Without power (`powered=0`): all frame 0
- With power, n = 0 (ignition on, engine stopped) or n outside 1..32: the 32 rev LEDs on (x86 shift of `sub_4B80B0`, `spec_aiguilles` §5.2)
- Status LEDs: only for the player, or an AI watched on page 0, 1 or 6 of the MFD; in the replay, revs only
- Textures `clearglow00` / `clearglow01`

### Mirror

- **Since 23 November 2026** the mirror is the scene's texture `MIRROR.BMP`, whatever the material's name ("Mirrors: the texture MIRROR.BMP, not a material's name; Toggle Mirror's key (the game's rule)"); what follows names the material `MIRROR` of the installed ISI cars.
- Material `MIRROR` (`MIRROR.BMP` 1024×64 in `cmaps.mas`); the mirror's target takes the size of this texture, read at the loading of the cockpit (`spec_perf` §1.2, §1.5), 1024×64 without it. The target is made before the circuit and the cars (at 1024×64, remade if the cockpit's `MIRROR` texture has another size) and sampled with repeat, like any map: the UVs of the mirrors go outside 0..1 (rTrainer: u from −0.47 to 0.50, v from −1 to 0); clamped, the console showed a stretched row and a single texel (see "Console fixes of the rendering optimisation"). Line `rear view target WxH, wrapped` of the journal.
- Camera: transform car × `MirrorPos` (default Eyepoint + `(0, -0.09, -0.95)`), looking backwards; in cockpit, `Moving Rearview` and `Mirror Adjustment` (16 November, "Mirrors and rendering of the cockpit")
- Field: `Rearview Height` (14°) vertically, the horizontal deduced from the target's ratio (≈ 126°); `Rearview Width` does not serve the view (`spec_perf` §1.5)
- Clip: `Rearview_Front_Clip` 0.5 and `Back` 0 replace the SCN ClipPlanes `View=rearview` if > 0
- LOD × 0.5 fixed (`track_set_mirror_lens`), without the factor of `Auto Detail Framerate`
- Picture flipped horizontally (`glview_target_bind(..., 1)`)
- **Port choice (14 November 2026)**: a target wider than 1024 is divided by two in both directions until it fits (RallyWorld's GT ONE: `MIRROR` map of 2048 × 128, target of 1024 × 64), its shape and thus the field kept. `~Rearview Target Limit="0"` in `rfvita_options.ini` gives back the game's size. Reasons in "Cockpit view, mirror, GPU and swap overlap".
- The mirror's scene is redrawn at each frame, like the game (`spec_perf` §1.4). `Rearview Cull` removes the instances with bit 32 of the `VisGroups`.
- Our car: according to the mode of its camera and `Self In … Rearview` (16 November, "Mirrors and rendering of the cockpit"); at 0 in cockpit, neither body nor cockpit interior. The other visible cars (same selection `Max Visible Vehicles` as the main view) are drawn in it. A car whose sphere is outside the frustum of this camera does not submit its meshes, and since 13 November each mesh is also tested on its sphere (`spec_perf` §3.2). It is not occlusion: a wall in front of a car still in the field does not remove it. Each car mesh goes only within its `LODIn` / `LODOut` range of the GEN (high body up to 8 m in MAX detail, then MID, then LOW), distance × 2 in the mirror.
- Mipmaps: yes for an uncompressed RGBA texture, power of two, repeated (`glGenerateMipmap`, trilinear filter). The 2D UI and the textures without repeat stay on a single level. Since 13 November ("Rendering and HUD optimisation"), a DXT1 / DXT5 DDS of a power of two keeps the mip chain of its file when the stage wants one (flags 0x4 / 0x8, option `MIP Mapping`), track as cars: the port sets the chain itself under vitaGL (vitaGL reallocated the compressed storage at each level and corrupted the heap). A DXT3 (and DXT2) or uncompressed DDS is decoded and sent in RGBA with its mips, everywhere (see "Loading the car models").
- **Exception, cars (12 November 2026)**: a DDS texture of a car that its pieces **repeat** (UV extent ≥ 2 in u or in v on at least one piece of the GEN) is decoded into RGBA and receives its mipmaps (`upload_tex`, `bind_pending` in `spin.c`). Without mips, these fine repeated patterns (carbon `CFIBER.DDS` ×12 on the Formula IS, `CARBFBD.DDS` ×18 on the F1 BMW, grille `GRILLE.DDS` ×20 and `SILVERPOWDERCOAT.DDS` ×20-30 on the rTrainer, `BLACK.DDS`…) gave a checkerboard or a moiré as soon as the car was a little far away. The game, for its part, draws all the textures with the file's mips. Cost: about 0.6 MiB more for an opponent rTrainer, 0.9 MiB for an opponent F1 BMW (with the opponents' mip skip). Since 13 November, the rule holds only for the DXT1 / DXT5 whose stage wants mips (flags 0x4 / 0x8, option `MIP Mapping`); the other textures follow the game's flags (see "Loading the car models").
- **Mip skip at the loading of a car** (`spec_cameras.md` §5.2.4): n = 3 − level (`Player Texture Override` or `Player Detail` for the player's car, `Opponent Texture Override` or `Opponent Detail` for an opponent, `Texture Detail` in the showroom); a DDS starts n levels lower as long as width > 16, height > 16 and a mip remains (`image_dds_level`); a TGA / BMP is divided by 2 as many times (`image_skip`); a stage with the flag 0x1 is never reduced. An opponent also loads its GEN at the `Opponent Detail` level with `<DASHLOW>`. Since 13 November, an AI with the same GEN as the player too, like the game: a second model of this GEN at the opponents' detail, whose textures are the player's, shared by their name (registry of `spin.c`). This AI's physics still reads the player's model (wheels, front, ride height: `physics_body`), as before.

glview FBO convention: ortho `(0,w,0,h)`, frustum Y flipped so that row 0 falls at v=0. The startup test (`fbo test:`, only with `fbotest` or `gpufaces` in `vita3k.txt`) checks the direction on the machine and flips the 2D ortho if the console stores the rows in the other direction.

### Digital displays

Defaults: Gears/Speed/Place/Laps → font `FONTREAD`, background `READOUT.BMP`; LCD → `FTIM24HUD`, `LCD00.BMP` (material names compared whole; the material must be a render target, see "LCD display of the dashboard").

Texts:

- Gears: `R` / `N` / digit
- Speed: `"%.3d"`
- Place: `" %d/%d"`: the player's place and the field (`race_place`, `ai_count` + 1), 1/1 without AIs; a watched AI's place in the standings (`race.c`)
- Laps: `" %d/%d"` or `" %d/--"`
- Gear, speed, place and laps only with power; place and laps not in the replay
- LCD: the seven pages of the MFD, see "LCD display of the dashboard"

`CockpitIo`: `load` (decoded texture) + `read` (raw bytes for the fonts). `spin_livery.c` builds `{cockpit_load, cockpit_read, &ca}`.

### LCD display of the dashboard (13 November 2026, `spec_lcd_tableau.md`; `spec_hud.md` §6–§8; `spec_aiguilles.md` §4)

**What the game does.** The LCD display of a car (Motec style) has no page of its own: it shows the page of the HUD's MFD (`dword_AB8854`), whatever the command that changes it (`Display Mode`, direct keys, `Automatic Pit Menu`), whether the HUD's MFD is shown, hidden, or the HUD masked. The texts are those of the HUD (same functions, same formats), placed at fixed positions in pixels of the LCD texture, in the font `LCDFont`, at the scale `LCDScale` and in the colour `LCDAlphaColor` of the cockpitinfo. The game redraws the page at each frame, for the watched car only and whatever the camera.

**Hook-up** (`cockpit.c`: `cockpit_bind`, `texture_target`, `bind_digital`) — **game**.
- `LCDBackground` (like `GearsBackground`, `SpeedBackground`, `PlaceBackground`, `LapsBackground`) is a **material name**, compared whole, without removing an extension (`sub_5D98B0`). Defaults `LCD00.BMP` and `READOUT.BMP`: no installed material carries these names, a car without the key has no display. Before: the extension was removed on both sides.
- The material must have its first stage marked as a render target (bit 0x2 of the stage flags, kept by `gmt.c` in `GmtStage.flags`, `GMT_STAGE_TARGET`), and it is the first material that loads a texture that decides (textures shared by name). Without the bit, the display stays the file's picture (RallyWorld: materials with stages 0x8, 0x18, 0x20018). The dials keep their recognition of before (texture name, without this test).
- Font `LCDFont` (`.BMP` added without a dot), searched for in `cmaps.mas` then the car's MAS; `LCDScale` (sx, sy); `LCDAlphaColor` (a, r, g, b) in ARGB, white by default (no installed cockpitinfo gives it).
- Installed cars whose LCD works: rTrainer (`ft_LCD`, (1.0; 2.0)), Formula IS 2006, Hammer, Howston, Rayzor, Rhez 2005 / 2006, Venom, ZR (§7.1 of the spec); the AE86 declares `LCDBK` without this material, the NSC has nothing.

**Power and watched car** (`race_draw.c`: `instruments`, `race_offscreen`) — **game**, `sub_5687C0`.

| Watched car | Powered (digits, LEDs) | Page of the LCD |
|---|---|---|
| player (type 0) | the **ignition** (`phys_ignition`): off at loading, on when the starter is started (when getting into the car), toggled by the `Ignition` command, **kept with the engine stalled** | the page if the ignition is on, otherwise the background alone |
| AI (types 1, 2) | its engine runs (revs > 0) | pages 0, 1 and 6 with **its** data; "Pit Menu N/A", "Vehicle Status N/A", "Driving Aids N/A", "Extra Info N/A" for pages 2 to 5; the background alone with the engine stopped |
| replay, instant replay included (type 3) | recorded revs > 0: gear and speed only | the background alone |

- Unpowered, the digital displays stay on their background (before: the text stayed shown). Place and laps are not written in the replay.
- LEDs: without power all at image 0; with power, n = 0 (ignition on, engine stopped) or n outside 1..32 switches on the 32 rev LEDs (x86 shift of `sub_4B80B0`); the status LEDs only for the player, or an AI on page 0, 1 or 6.
- `Load Opponent Cockpits` = 0: the instruments of a watched AI are not updated (not hooked up in the game). The port hooks up only one set of instruments, that of the player's cockpitinfo, which an AI of the same car shares through its texture names, as the game shares the texture by its name (since 16 November 2026, evening: one set per cockpit model, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)").
- Command `Ignition` (control of the controller file, without a default key): added to the port's actions (`CTL_IGNITION`, `phys_ignition_toggle`).

**All the cameras** — **game** (no camera test), with a port choice without a picture difference: `race_offscreen` updates the instruments in any camera; in the cockpit camera all the faces are remade if needed, elsewhere only those whose mesh was drawn in the previous frame (`cockpit_texture` notes the frame where each material is sampled). The mirror stays in the cockpit camera.

**Shared texts** (`hud.c`: `hud_page_text`, `hud_damage_quads`) — **game**. The pages are built apart from the drawing, for the watched car (`race_hud_car`: the player's, or the laps, sectors, times and splits of an AI, `ai_lap_splits`). The HUD and the LCD therefore show the same strings. Fixed in passing on the HUD:
- revs of page 5 with the thousands comma then `%6s` (` 8,500`, `sub_5BD6C0`);
- cut of the names of the standings: the first cut removes two characters, the following ones one;
- standings outside a race: nothing (instead of ` --:--.---`) for a disqualified car or one without a time.

The state stays single: the page (`hud_page`), the window of the standings (`Standings Func`, offset, automatic scrolling one line per second as long as the page is shown, once per frame whatever the display) and the chosen line of the pit menu are those of the HUD. The **start of the scrolling** of the pit menu is the LCD's own.

**Layout in the texture** (`cockpit_lcd`, `put_text`) — **game**, positions in pixels of the face (origin at the top left).
- Pen mode (pages 0, 2, 3, 5, 6, N/A): each constant is brought to the pen by rounding to nearest, even on a tie (`lrintf`): xl = round(140/sx), xv = round(150/sx), y0 = round(5/sy), step = round(45/sy). A glyph is its whole cell × (sx, sy), corner at ((pen + 0.5)·sx; (pen + 0.5)·sy), and the pen advances by the **unscaled** width. Right-aligned, the pen starts from x − trunc(sx × width): exact at sx = 1, the text moves back to the left otherwise, as in the game.
- Page 0: `CURRENT:`, `SECTOR n:` / `SELF SPLIT:` / `BEST SPLIT:` outside a race, driver ahead / behind and `BEST LAP:` in a race; the name of line 5 right-aligned on round(240/sx). Timer **to the millisecond** (before: to the tenth).
- Page 1, raw mode: lines at Yz + int((0.03 + 0.172k)·H), place right-aligned on Xz + int(0.136·W), `name:` on the right at int(0.572·W), cut as long as its scaled width exceeds int(0.42·W), value at int(0.592·W); (Xz, Yz) is the origin of the HUD area (0 with `WidescreenUI=1`); no green.
- Page 2: pen origin (2, 2), c = round(trunc(sx × width("WIJS")) / sx) / 4, step lh = round(trunc(sy·(cell − 2)) / sy), label on the right at 2 + 11c − c/2, value at 2 + 11c + c/2, int(H/sy − 2) / lh lines; **black** frame of six segments around the chosen line, from x trunc(2·sx) to x0 + 250 (W − 15 if W ≥ 300).
- Page 3: the damage picture (the layers `DAMAGE_00..12` tinted and the HUD's tyre bars) placed in white on (0.065·W; 0.035·H; 0.52·W; 0.90·H), these values taken once per process on the first LCD (a peculiarity of the game); `FUEL:` (empty if the watched car is not the player's) and `PIT:` on the right of round(178/sx), values at round(186/sx), y round(91/sy) and round(137/sy); the player's tyres on the right of round(55/sx) and at round(110/sx), y round(15/sy) and round(210/sy).
- Page 4: the 12 icons of the `HUDTEXTURE` atlas without a label, columns at 0.346·W and 0.500·W, rows at 0.055·H + k·0.15·H, 0.11·W × 0.145·H, UV u 0.902–0.945 / 0.951–0.994, v 0.707 + 0.049k; tints of the HUD's aids.
- Page 5: step round(45 × 0.84 / sy); `RPM:`, `WATER:`, `OIL:`, `BRAKES:`, then the brakes FL | FR and RL | RR.
- Page 6: `CLOCK:`, `LEADER:`, `LDR LAPS:` (`LDR LAP:`), `TEST TIME:` / `TIME LEFT:` / `RACE TIME:`; an empty value is not written.
- "… N/A" left-aligned at (round(20/sx); round(5/sy)).

**Drawing** (`FaceItem`, `digital_render`, `raster_item`, `digital_gpu`) — on the `Face` API of the dials, on the CPU path (the rule on the console and in Vita3K) as on the GPU path.
- Each display (gear, speed, place, laps, LCD) builds at each frame the list of what it draws on its background: glyph quads, icons of the atlas, damage layers, rectangles, segments of the frame, in pixels of the face placed like Direct3D 9 (a pixel sampled at its integer coordinates).
- **Exact change test** (**port**): the list is compared byte by byte with the one that the face shows; identical, nothing is remade (the game would redraw the same picture). The text of a value, the page, the mode, the scale, the colour, the state of the aids, the tints and bars of the damage, the chosen line and the scrolling are in the list.
- CPU: only the rectangle of the elements that changed (old and new) is recomposed: the background is put back there, then each element that touches it is rasterised as the GPU draws it (texture coordinates at the pixel's sample point, bordered bilinear, × the colour, alpha test > 0, SRC_ALPHA / INV_SRC_ALPHA on the colour and the alpha; the frame written as it is), then `face_changed`. The pixels of the atlas and of the damage layers are decoded at the first request (`hud_art`) and kept until the HUD is unloaded.
- GPU: `face_open`, the list shifted by half a pixel (GL centre against Direct3D 9 corner), `face_close`.
- The digital displays follow the same path: bilinear glyphs on the CPU as on the GPU (before: nearest on the CPU).

**Seen in Vita3K** (13 November 2026, Brianza_JR, rTrainer of `OWChallenge06`, CPU path, word `lcdtest`, pictures of the LCD read back from its TGA):
- in the car, the seven pages changed by `Display Mode`, the HUD's MFD shown then hidden (the LCD follows the page in both cases); positions recorded in the journal identical to §7.2 of the spec: page 0, `CURRENT:` from 69.5 to 140.5, value from 150.5 (` 00:30.183` up to 236.5), lines at 5, 49, 93, 137; page 1, lines at 7, 51, 95, 139, 183, place on the right at 34, `name:` at 146 ("#1 Bruce Jo:"), values from 151; page 2, lines at 5 + 42k, labels on the right at 97.5, values from 105.5, black frame from 2 to 252; page 3, `FUEL:` on the right of 178.5, value from 186.5 at y 93, `PIT:` at 137, tyres at 17 and 211 on either side of 55.5 / 110.5, damage picture; page 4, the 12 tinted icons; page 5, lines at 5, 43, 81, 119, 157, 195, `RPM:` ` 5,754` (and ` 5,557` on the HUD's MFD); page 6, lines at 5, 49, 93, 137;
- at the monitor, an AI watched in its cockpit: "Pit Menu N/A", "Vehicle Status N/A", "Driving Aids N/A", "Extra Info N/A" at (20.5; 5), pages 0, 1 and 6 with its data (gaps and standings centred on it). In this series the AI is a Formula IS: its own LCD is not animated (a single set of instruments), the content is checked in the player's texture;
- in free practice (test day): page 0 outside a race (`SECTOR 1:`, `SELF SPLIT:`, `BEST SPLIT:`, the reference name on the right at 240.5 at y 181), page 1 without a value for the cars without a time, page 6 `TEST TIME:`, `LEADER:` empty as long as nobody has a time; Vita3K's profile has `Standings Func` = 2: the window of the standings scrolls by one line per second on the LCD as on the HUD;
- in the track camera, the LCD is no longer remade as long as no mesh shows it;
- not seen: the instant replay (the profile has `Record Replays` = 0, the command is refused); a Hammer car (Vita3K closes while compiling the shaders of its showroom, before any part of the cockpit, twice); the GPU path.

**Cost** (`prof:` and `prof gpu:`, Vita3K, CPU path with a new texture with mips at each change, the most expensive case): `cockpit` 0.15 to 0.25 ms per frame on a fixed page (no face remade); 0.3 to 0.4 ms page 0 while driving (one face per frame: the timer to the millisecond changes at each frame; `faces` 0.1 to 0.23 ms); 0.7 ms page 3 (the temperature bands of the tyres change). On the console, the CPU path writes only the changed rectangle into a texture with one level: only the timer's glyphs are recomposed (the rule since "Single-level cockpit faces, memory sharing, mirror", measurements in that section).

**Remaining differences and choices**:
- the damage picture is drawn layer by layer in the LCD (the game first composes `HUDDAMAGEBKGD` then places it); blending of the polygons and rounding of the fractions (page 1, frame, icons): **M** in the spec;
- colour of the frame: opaque black (the game passes the colour 0 to lines that ignore the alpha, **M**); ends of the segments included;
- font not found: the port does not hook up the display (the game would keep the last picture, and page 3 without text);
- ~~no animated LCD for an AI of another model than the player~~: done on 16 November 2026, evening (one set of instruments per cockpit model; on the Vita, `~Shared Opponent Cockpits` keeps the player's), see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)";
- the labels go through the language's dictionary, as in the game ("Language of the game (the game's rule)").

**Test word `lcdtest`** (`autotest.txt`, with `drive` and a car with an LCD, for example `race drive lcdtest laps=3 track=Brianza_JR rfm=OWChallenge06.rfm` for the rTrainer): in the car, each page of the MFD 8 s, changed by `Display Mode` as in the game (the HUD's MFD hidden from the 5th on); 6 s after each change, a line `lcdtest shot <name>` with the page, the view, the watched car and the ignition, then the line `lcd page … mode …` (each text with its pixels: start, end, top of the glyph), and the picture of the LCD in `ux0:data/rfvita/lcd_<name>.tga` (CPU faces). Then an instant replay (empty LCD), then the monitor: an AI watched in its cockpit, its seven pages in the same way ("N/A" for 2 to 5), and `lcdtest done`. The line `cockpit displays:` says what is hooked up (material, size, font, cell, scale, colour, path).

### Engine heat (notes of `sub_572E80`, Kelvin + 273.16)

```
k = OWHT.base + (To > Topt-10 ? OWHT.perSpeed * ω : 0)
Q = k * (To - Tw)
dTo = burn*CombustionHeat + EngineSpeedHeat*ω + OilMinCooling*(Ta-To) - Q
dTw = Q + (speed*(RadCool.base + RadCool.perSetting*radiator) + WaterMinCooling)*(Ta-Tw)
```

- `speed` = local speed +z, reverse counted at 0.2
- Start: `To = (Ta+Topt)/2`, `Tw = Ta`
- Oil pressure: target `0.5358549*ω`, × `max(0, sin(π*Topt/(2*To)))` if `To>Topt` (player: new `To`, after the step), lag 4/s
- Fuel pressure: 58.5 kPa if ≥ 4.4 L, 0 if empty, 4 Hz noise between the two
- Ambient: `AmbientTemp` of the session's `Weather` block in the GDB, with fallback, default 20 °C (`track_weather`, `phys_set_ambient`, since 13 November; see "Tracks: scene, materials and objects")

### Fuel consumption

`FuelConsumption * throttle * ω` (rad/s), × `Fuel Consumption Multiplier` × `PlayerFuelMult` of the GDB (see "Menu settings"). Old bug: too low by a factor 2π. Player: after each step, at the final γ of the throttle's chain (idle, limiters, misfires), see "Phase 1: brakes and engine".

Hammer telemetry: ~4.86e-5 measured vs 4.90e-5 file.

### Talent of the drivers (`sub_428B90`, `sub_42D820`, `sub_470650` as landmarks)

Reading of the talent block (`.rcd` whose header carries the driver's name):

| Key | Value kept | Without the key |
|---|---|---|
| `Speed` | % + small random term, clamped 0..1 | 1 |
| `Aggression` | % + random term, clamped 0..1, × 0.95, then × (`AI Realism` + 1) / 2 (the game has no `AI Aggression` key, below), floor 0.01 | 1 |
| `MinRacingSkill` | % (without random term), then × `AI Limiter` + (1 − `AI Limiter`) | 0.88 |
| `Composure` | raw (window of mistakes) and × 0.0001 (form step) | step 0.005 |
| `Reputation`, `Courtesy` | % + random term, clamped | 1 |
| `Crash`, `CompletedLaps` | raw | —, 90 |

`Recovery` is read nowhere. No direct access to `Reputation` / `Courtesy` (nor to their mean with `Speed`) outside the loading: without effect in a race.

Pace: target = 1 − (1 − Speed) × `AIRange`, cap 1. The **current pace** starts from the target and it is the one that multiplies the line's speed.

**Form in a race** (race session only, every 5 s per car, place 1 = leader, N = cars on the track):

- N < 4: current pace = target.
- Drop in progress: the current pace loses the form step at each pass, down to the floor target × (place/N + (1 − place/N) × blended MinRacingSkill). At the floor, the drop stops.
- Otherwise, if `AI Limiter` > 0.1: the leader loses 0.01, without going below target − 0.05; the others gain the form step, up to min(target + 0.02, 1).
- Then (outside a drop) a drop starts with the probability 0.05 × ((N − drops in progress)/N)² × ((N − place)/N)²: mostly at the front, never for the last. `AI Limiter` = 0 makes the drop zero (the floor equals the target).

`Crash` and `CompletedLaps` serve only the **simulated sessions** (times drawn at random according to `Speed`, retirement on an accident or a mechanical failure of a cause drawn by lot): without effect on a race played. The port reads them for the end of a simulated session (Finish Session, Next Session in qualifying, LEAVE TRACK in a championship: see "Menus: session, results and leaving the car").

Default of `AI Limiter` if the PLR does not have the key: 1.0 (the game's default).

### AI: ported blocks (November 2026)

Detailed behaviour notes (reading of the exe, clean-room): `spec_*.md`, outside the repository. What follows summarises what the port does; the `sub_` addresses are landmarks.

**Tick and driving** (`spec_tick.md`, `spec_steer.md`, `spec_speed.md`)
- Controller at **fixed 1/40 s**: `ai_update` accumulates the frame time and runs 0, 1 or several ticks; all the "per tick" constants (0.025 / 0.07 m, 0.02 m, smoothings (3, 2, 1)/6 and (2; 1.5; 1)/4.5, fades) hold for this step. Between two ticks, the pose is extended by the step of the last tick (display and the player's contacts).
- Pass in phases: all the controllers read the same physics snapshot, then all the cars advance (N = `AIMinPassesPerTick` passes of 1/(40·N), N + 1 in rotation). Order of the tick: waypoint, aim and line, mistakes, planner and smoothed margin, bounds, pack, lateral, steering, gearbox, recovery, pedals, smoothing.
- Waypoint: passing tested on the central axis; at the passing, memory of the point Q (projection on the perpendicular of the passed waypoint) and of the length of this segment. Slot `AIAimSpeedsPerWP` + ‖P − Q‖/ℓ, capped at 2: the aim advances continuously.
- Aimed latitude = line **at the aimed waypoint** (weave, start lane, monotonic line fade) + an **offset** that alone is limited (0.025 m/tick, 0.07 towards an overtaking, return into the road band by (slot + 1)·0.03). Start bounds = reachable range ±(1.2·k rad) around the nose, ±2 m, then "far" bands and road of the window's waypoints (`wp_width` 3rd and 4th values).
- Steering: on the main loop and on the track (AIW edge + 1 m), **angle between the nose's line and the aimed point** measured on the perpendicular of the aimed waypoint, ÷ 0.98·steering lock; elsewhere angle nose → point ÷ steering lock. The heading is in the law: no more oscillation.
- Speed: performance tables of the real game (braking, corner = 0.2·Σ + 0.8·weakest axle, traction, over 15 loads; speed by curvature; deceleration of the brakes by speed; fractions `AIPerfUsage`). Dry profile in 4 passes and **V_min** (slowest corner). At each tick, braking walk from the passed waypoint (factor 0.025 × margin, 0.1..1 × `AIBrakingStiffness`), margin H smoothed then sign damper.
- Pedals: planner pass (band 2·dt/f₁), cut at the steering, passes B (including `Vp` in the lane) and A, grip reaction (skipped 1 s after a placement), full brake = pedal where the tyres saturate, brake × (f₁ + 0.1·delay) above 15-20 m/s, throttle capped in the last gear. Gearbox `UpshiftAlgorithm` / `DownshiftAlgorithm` ([CONTROLS], defaults 0.975 and (0.91; 0.80; 0.6)): upshift above up = 0.975 × limiter (both rear wheels below their peak); downshift from gear g below D_g = up × (r_g / r_g−1) × f, f = low + (high − low)·φ, **φ = (r_g−1 − r_1)/(r_n−1 − r_1)** (0 for 2nd, 1 for the last), on an oval f averaged with the 3rd value, never below 1.03 × idle (landmark `sub_5A1630`, check `sub_421E40`). Before 12 November, φ was taken on the gear itself from 1st to the last: at 80 km/h (safety car) the AE86 fell back into 1st at ~8,800 rpm instead of staying in 2nd (~6,000).
- `CrashRecovery` (PLR, 3) every 0.125 s: turned over > 4 s → put back on its wheels; ≥ 2 wheels without a ground triangle under them > 3 s → return to the last sound pose ("Car replacements (the game's rule)").
- **Not done**: curvature correction by the lateral offsets, "braking point" mark, formation and caution states.

**Start and end of the race** (`race.c` → `ai_set_race`)
- Lights: AI on the brake, neutral, throttle blips during 2.5 + (2/7)·(grid mod 8) s after the first light (rise and fall by steps of sin(0.05·k)), then holding of the revs halfway between idle and the limiter.
- Green: start lanes per row (the first keeps its latitude, each row aims ±2 m from the lane nearest to the row in front, window ±3 m, heads or tails for the side), held 100 m then brought back by 0.02 m per step; no change of line from 0 to 9.98 s.
- Chequered flag: at the first passing after the distance covered by any car; pit 2 s later, then the car is put away in the garage. The player takes the chequered flag behind a finished AI.
- Blue, local yellow, penalties: the AI has none in the game, nothing to do. Formation lap, rolling start, safety car and full-course yellow: see "Flags" below.

**Mistakes and recovery**
- `AI Realism` (PLR, default 0.5) replaces the nonexistent key `AI Aggression`: aggression × (R + 1)/2. The options' slider writes this key (0..1).
- First mistake of the session after U{0..29} + 30/`AI Mistakes` s; braking mistake = segment factor × 0.65 on the track only; gap of 1.5 m towards the outside of the coming corner (**side not checked**).
- Spin: counter +5 per step beyond 0.5 rad of slide (above 0.5 m/s), −1 otherwise; beyond 50, braking, reverse towards the edge if the nose is more than 1.5 rad from the track (3 s at most), stop, then resumption on edge line 6 or 10. Stuck: less than 1 m in 4 s → reverse. **AIW with one line: only the unsticking reverse exists, the car stays on line 8.**
- Obstacle marks: a slow car, in recovery or retiring marks the next waypoint (lateral band, its speed, 0.25 s); the others' planner caps the speed at this waypoint, released outside the band.
- Retirement: fuel at 0, engine dead (port choice), wheel torn off → exit 5 m from the edge, brake in the last quarter of a metre; outside a race, garage as soon as it stops; **in a race** (since 16 November 2026), the car stays there, still in the race for the monitor, until the deadline of `Vehicle Removal` (30 s) which records the retirement and puts it away ("AI: RallyWorld retirements…"). Gearbox stuck: pit requested, race ended at the stall.
- Weave: A·sin(t/P) on the latitude (A 0.1..0.99 m, P 2..9), outside qualifying.

**Pit strategy**
- Fuel planned per lap q = max(1; `FuelUse` (AIW) × consumption × `FuelEstimate`; 1.2 × session multiplier). Starting fuel (first stop + 2) × q, capped; full if `Rules=1`.
- Decision 2 s after the line: comes in if laps of fuel (player's estimate) ≤ 2 + pit teammates less loaded, and < laps remaining; a teammate who asked goes first.
- Practice 1-2 / warm-up: 3 or 4 outings of 3 to 7 laps; practice 3-4: outings up to laps 11, 23, 35, 47; qualifying: one outing of 3 laps. After each outing: garage ≥ 180 s, then outing drawn 1/40 every 4 s, or one car every 18 s in the last quarter.
- Service: fuel + 4 tyres, parallel and serial parts (`FuelTime`, `TireTime`); waiting at the pit box if a car arrives behind in the lane (55 m, > 2 m/s).
- **Wear, damage, season plan (12 November 2026, afternoon)**, notes `spec_ia_pneus.md` and `spec_degats_ia.md` (outside the repository):
  - wear per car, once per second (landmark `sub_59E800`): ΔW = dt · f · Fz · `AIWear` (TBC) · `AITireWear` (GDB) · wear multiplier · `Wear` of the TDF, f = 1 − 0.2325·Σg, only above 1 m/s, without a puncture; the wear grip follows the TBC's curve;
  - at the line + 2 s, the car comes in if a wheel goes below its `AIPitThreshold` (TBC, 0.85 by default) or if its mechanical state is 1; under yellow, pits open, state 1 also makes it come in, and a mean wear below 0.815; no request in state 2 of the cycle;
  - mechanical state (0 sound, 1 must come in, 2 out of use): an aerodynamic hit adds 0.225·a to the AI's drag (cap 0.45), state 1 beyond 0.15; wing lost: 1; wheel lost: 2; the repair at the pit puts state 1 back to 0 and repairs only half of the excess drag;
  - service: tyres according to `[PITMENU]` (`AllTires`, `FrontRearTires`, `LeftRightTires`, `IndividualTires`, `DamagedTiresOnly`, `Smart Pitcrew`), new and cold; tyre duration `TireTime[0]` (≤ 2 tyres) or `[1]`, plus `TireTime[2]`·w⁴, concurrent part 1 + `TireTime[3]`·B; repair `DamageTime`; `FuelTime` 12 by default; performance tables rebuilt after the service;
  - season plan: `PitWindow` and `PitStopStrategies` are keys of the event's GDB (the game stores them under `SeasonRaces`). Window W = P + draw −1..1, kept only with fuel and wear at 1; strategy "N - lap,lap…" per driver name, laps ÷ fuel multiplier. Only Orchard Lake contains some; no installed GDB has `PitWindow`. Ported (reading and rules); its effect is seen with the test words `pitstrat=` and `pitwindow=` ("Pits: crew, lane agent…", 16 November 2026).
  - Seen in Vita3K at Brianza_JR (words `aiwear aihit`): tyres worn to 0.15 → grip 0.786, all the AIs come in on the next lap, new tyres (wear 1.000) after ~25 s of stop; AI 0 hit (state 1, excess 0.18) comes in, goes back out in state 0 with 0.09, then 0.04 after a second stop.

**HDV / PLR keys**
- `AISlipReaction` (default 500, 60): understeer predictor on the use of the front tyres, throttle cap that rises by (1 − U)·Rt/V (0.02..1), control of the oversteer towards the holding throttle. Replaces the old squared factor applied to the rear.
- `AI Power Calibration`: gears × S^−0.27 only with bit 2, full-throttle torque × S^0.45 with bit 1 (`phys_power_skill`), consumption × S^0.25 with bit 4.
- `AICornerReductionBase`, `AISens`: dead keys in the exe. Performance tables: `AITableParams` otherwise `AI Max Load` / `AI Min Radius` (40,000 N, 20 m). **Not done**: `AITorqueStab`, `AIDownforceZArm/Bias` (aero transfer of the tables).

**Contact between cars** (`physics.c`)
- Since 16 November 2026, the game's rule: `CollTarget` hull, general pass, shares of the two cars ("Contact between cars (the game's rule)").
- Done since (16 November 2026): `CollTarget` hull of the GEN as the target, general pass at 40 Hz, rate `AI to AI Collision Rate`, position correction shared according to the masses, wheel against wheel (μ 0.35).

**Pack** (AIW with one line, `drivinglines=1`)
- Up to 5 neighbours within 109.5 m, 2 behind at most; window of interest D according to the gap, the speeds and the aggression a; classification behind / alongside (nose behind, nose ahead) / ahead. Since 23 November 2026 the game's slots (the running order's ring, the cars at their garage taking a slot, each slot keeping its last measure): section "AI: the neighbour slots, the overtaking candidate and the opportunity's cancellation".
- Two caps with a floor of 5 m/s: B on the target speed, A on the second pedal pass (band max(dt; 0.5 − 0.02 × rank in the queue)).
- Following: gap keeping (margin (4 − a)·φ, φ according to the speed), memory of advantage and window of opportunity (decay every 5 s).
- Overtaking: free distance per side and per lateral step (table at loading), scores (side timers, crossing, grip, side of the corner), passing accepted below 3.5 s, held 5·a s; overtaking cap, lateral bound around the other, lateral step 0.07 on the overtaking side.
- Side by side: side timers (chain +1 s), bounds held, no-drift cap, falling back behind for lack of room.
- **Pit lane** (state 9: in the lane below its limit, branch 1; `spec_peloton.md` 4.7 and 4.10, `pit_file` in `ai.c`): nobody overtakes (an overtaking in the lane is scored × 0.25 − 400 or − 1000 and is never kept), the car in front is followed. Same perception as on the track (five neighbours, window of 20 waypoints, window of interest, headings at 0.8 rad, the other on its route + 1.5 m; a car stopped at its pit box is not seen). In front and within 1.5 m to the side: **single file at 7 m**, cap A = v_o + d′ − 7 (floor 5 m/s), d′ = max(straight-line gap; gap along the lane up to its waypoint). Approaching its own place: gap keeping at 2 m towards B then towards A. Alongside, nose behind: no more than 10 m/s more than it. Before 12 November the lane had no traffic law: an AI that braked for its place was hit by the next one at the lane's speed. The human player is followed there as any car since 23 November 2026, and with the port's choice `~AI Careful In Pit Lane` a car keeps the speed from which it could stop 7 m behind the car in its path, without the floor ("AI: the human player in the pit lane").
- **Multi-line AIW (12 November 2026, afternoon, `spec_peloton.md` 4.5, 4.10, 4.12, `spec_erreurs.md` 3.5-3.6)**: the AI reads the AIW itself (`aiw_lines`: `wp_path`, `wp_multipathlat`, `wp_lockedLats`, `wp_width`, `wp_dwidth`, `wp_score`, `WP_PTRS`, and the keys `ultracarefulyellow`, `SafetyCarReleaseDist`, `AIDraftStickiness`, `lap_length`). Lines from E: inner I = `wp_multipathlat[0]` if bit 1 is locked, otherwise max(−wl′; S ≥ wr′ ? wr′ − S : 0), outer min(I + S; wr′) (S = `LaneSpacing`), line 12 = I + 1.75. Line request like the game (`line_ask`, landmark `sub_423890`): refused during the hold, side occupied, car between the two; preferred line drawn every 360 s among 8, 7, 9, 10 and taken at 0.0005 per tick; side by side with two lines: 7 or 9 forced 5 s; slipstream (`draft_try`, `multi_follow`): target within 20 m, change of target beyond `AIDraftStickiness`, margin −0.15 m in "bumper" mode (1 in 100); recovery: return onto the nearest edge line 6 or 10, hold 2 s.
  - Seen in Vita3K at **Jacksonville500** (`drivinglines=2`, oval of 4,047 m, the only installed AIW with several lines; AE86CLUB's track filter is `*`): lines 7, 8 and 9 used, preferred ones drawn, three AIs in the slipstream 87 to 93 % of the time behind another (target `dr`). A collision at 65 m/s between two AIs in the slipstream at ~6 m (the second cannot brake more than 2 × the coasting deceleration, the game's rule): not settled.
- **Not done**: caution partner. Lateral weight of the gap keeping when approaching the place read as 0 (value of the binary ambiguous at decompilation).

### Flags (November 2026)

Notes: `spec_drapeaux.md` (whole), `spec_formation.md` §3.4 and §3.5, `spec_tick.md` §3.3 and §4.3, `spec_stands.md` §3.5. The steward is in `race.c` (block "Steward"), the queue and the safety car in `ai.c` (blocks "Formation lap" and "Full-course yellow"), the display in `main.c` (`drive_frame`).

**Rules read** (`scoring()`: GDB, then `DefaultScoring` of the rFm, then the game's default; `rfm.c` now keeps all the numeric keys of `DefaultScoring`, including `RacePitKPH`, `FormationSpeedKPH`, `RollingStartLoc`, `FormationAndStart`, which were never read because of the depth test): `ClosePits` (0), `PitsClosedLaps` (1), `LeadYellowLaps` (2), `MinimumYellowLaps` (2), `RandomYellowLaps` (1), `FreezeOrder` (0), `DoubleFileRestarts` (0), `LuckyDog` (0), `LuckyDogLapsLeft` (10), `SafetyCarRoadMult` / `OvalMult` (1), `SpinRoadSeverity` / `OvalSeverity` (0), `LocalYellowsRoad` / `Oval` (1), `PassingBeforeLineRoad` / `Oval` (0), `ClosedPitPenalty` (2), `AdditivePenalties` (0), `LapsToServePenalty` (3), `CountCautionLaps` (0), `FinishUnderCaution` (0), `BlueFlags` (3), `FormationSpeedKPH` (80). PLR: `QUICK Flag Rules` (2 = penalties and full-course yellows), `QUICK Safety Car Thresh` (1), `QUICK BlueFlags` (7 = value of the rFm), `Double File Override` and `Lucky Dog Override` (−1 = rFm). Oval or road: `TrackType` of the GDB is one of six values, compared whole without case: "superspeedway", "superspeedway oval", "speedway", "speedway oval", "short track", "short track oval" (`track_gdb.c`, `track_is_oval`; `spec_son` §10.7); anything else, "Speedway/Infield Road Course" included, is a road course. (Corrected on 22 November 2026: this said "contains Oval or Speedway".)

**Steward** (`spec_commissaire.md` §1, landmark `sub_48A870`, threshold set by `sub_489470`): every 0.07 s, each car that has not retired (player included) weighs **anew**; nothing is accumulated from one evaluation to the next. Everything is in **m/s**. Threshold on the speed along the waypoint: **max(0.21·V; V − 60)** on the track (V = profile of the line at the waypoint, weight w = 1; in a race, during the 20 s that follow the green, at most 4·(t − t_green) − 10); 0.5·Vp in the lane (w = 0.3); −1 at the pit box (w = 0.05). Below the threshold, with r = v / max(1; threshold) clamped to [0; 1] and b = 1 − r²: **0.3·w·b** on the road, 0.1·w·b more than 2 m off the road; extra 0.1·b + 0.05·w (off the road 0.05·w) if the car is turned over or on its side (up axis < 0.5), engine below 10 rad/s or wheel torn off; and a **local yellow** at its place (held 2 s, seen from 30 m after to 300 m before: port choice, the game recomputes fixed zones at each evaluation). A car that moves backwards at more than 5 m/s (speed towards its own rear: spin) adds `Spin…Severity`·w (× 0.67 off the road). In a race, with `Flag Rules` = 2, the **sum over the field** compared with **`Safety Car Thresh` × `SafetyCar…Mult`** (without a factor 10) triggers the full-course yellow if it exceeds it, except in the leader's last lap and in the last 2 seconds of a timed race. A stopped car therefore weighs 0.3 (0.45 engine stalled, turned over or wheel torn off): with the default values several cars stopped at once are needed; in NSCRS (road 0.6, oval 0.2) a single one is enough on an oval. **Before 12 November**: km/h, min instead of max, severity accumulated per car × 2 in recovery, spin at 90° from the track, threshold × 10: a single stop triggered the yellow in ~10 s. The log gives `sev=player/heaviest/sum`.

**Cycle of the yellow** (`caution_cycle` in `race.c`, on the laps of the safety car, `spec_safetycar.md` §3.5, 12 November 2026, afternoon):
- **Counting at the line**: each car has a timing sector 0/1/2 taken from the track's triggers (in order), 0 for everybody at the start of the session; its distance s = `wp_score` of the waypoint + projection, shifted by ±L with this sector (the cut falls on the line); queue position x = n·L + s. When the safety car crosses the line from sector 2: one more lap of yellow for it, n − 1 for all the others. **Before 12 November afternoon**, the queue and the cycle counted at waypoint 0 of the AIW (115 m after the line at Barcelona).
- 0 → 1: message, commentary `Pending…`, queue counters at 0, safety car in sector 1. It leaves when the leader is within `SafetyCarReleaseDist` of its lap (AIW, 0.85..0.95 by default), from its place `[AUX]` 1 or from where it is, and waits for the head of the queue (−50..30 m) without changing line.
- 1 → 2: the leader has taken the yellow (status 10, at the line). N = `MinimumYellowLaps` + random [0, `RandomYellowLaps`]. State 2 **always** comes: the pits are closed to the player only with `ClosePits`, the AI requests no stop in state 2 anyway. Before 12 November afternoon: 1 → 4 without `ClosePits`.
- 2 → 3 or 4: the safety car passes the reference X − 100 m (X = pit entry, **hypothesis**: the exe's reference point has not been identified) with at least `PitsClosedLaps` − 1 laps of yellow (one more if it had started the state within the 200 m before the reference); 4 directly if N ≤ `LeadYellowLaps`, if the end approaches or if the next reference would already be enough; 3 → 4 at the next reference. Commentaries `PitsOpenLead`, `PitsOpen`.
- 4 → 5: the safety car has crossed the line N − 1 times. Double file if `DoubleFileRestarts` (or the override) ≤ laps remaining. Commentary `CautionEnd` / `CautionEndDouble`. Lucky dog chosen here.
- 5 → 6: the safety car has gone in (inactive) and the head of the queue is at the restart point (same test as the rolling green: last quarter of the lap, `[TELEPORT]` 0 + D, 1.5 s from the line, files stable 2 s). Message "Green flag!", commentary `GreenFlag`.
- 6 → 0: the car that led the queue has crossed the line. The chequered flag under yellow puts the state back to 0.
- `CountCautionLaps` = 0: each lap of the leader under yellow is added to the race (`laps_total`). `FinishUnderCaution` 1-4: laps added once (1, 2) or at each yellow (3, 4) to finish 1 or 2 laps after the green ("Adding n lap(s) …").

**Caution queue** (`ai.c`, same files A/B and following law as the formation): a car enters the queue (status 10) at its first crossing of the line after the incident, in the order of crossing ("race to the line"); t* = t + 2 s at each entry (for 2 s, each AI marks its waypoint at full width at its speed, mark reversed in `post_full` / `mark_cut`). It leaves the queue in the pit lane and comes back at the tail at the exit (mode 21 direct). The first one to enter shifts the safety car's lap count to within half a lap of it (`lead_rebase`). Recomputation of the followed car every second (`form_follow`). **Queue counter** (`line_event`, landmark `sub_46A5C0`, read on 12 November, night): in states 1 to 5, a car that does not have status 10 when crossing the line gives back its +1, whether it enters the queue at this crossing or not; the counter keeps only the crossings made in the queue. Before, a car held back by the race to the line (a car with more laps not yet in the queue) kept its +1: it entered one crossing later with a lap of advance in x over the head, the following law held it at 5 m/s and the first two took a lap from it (Brianza_JR, `form2 yellow`, stock cars).
- File 1 (the single file, or the leading one): mode 21, line 9; in double file, the others in file 0: mode 22, line 7 (fixed on 12 November afternoon: the two were swapped). Line requested with a fade of 0.005; Vf as long as t < t*; ≥ 0.75·Vf with several lines; beyond 1.5·Vf, full-width mark 0.5 s. An AIW with one line accepts 7 and 9 in these modes.
- Pit exit under yellow (states 2 to 5): at the tail of the queue without status 10; one lap less on the counter if it comes back out 200 m or more **ahead of** the safety car in lap distance, without bringing the gap back to ±L/2 (a car "1,100 m ahead" on the other side of the line is 1,300 m behind in the same lap: fixed on 12 November afternoon, it was counted one lap late).
- No overtaking of a car going more than 10 m/s in front: yellow pending with `FreezeOrder`, and in the queue (port choice for the queue: the following law is enough in principle). A stopped car may be passed.
- Pits closed (1 with `ClosePits`, 2): an AI that is not yet in the lane drops its request (mode 14 → 21). Pits open (4): at the change to 3/4 for all, then 2 s after each line: car finished, fuel that would cross a multiple of a full tank on the next lap or < 2 laps, or a full tank that finishes the race (mode 14, the following law holds it up to the lane). Since 12 November afternoon also: mechanical state 1, or mean wear below 0.815 (state 1 of the cycle).
- Restart (6): the race leader goes off free, the others keep their file up to the line (mode 7, line lock 4–13.98 s). At the line, with a single driving line, line 8 set and latitude of the file carried over into the offset of the start lane, which comes back by 0.02 m per tick (no more jump of the target; also holds for the rolling start).
- Lucky dog (`LuckyDog` bit 1 oval, 2 road; ≥ `LuckyDogLapsLeft` laps): at the last lap of yellow, the first car one lap down leaves the queue, drives free, the safety car spends 2 s on line 9 when it arrives within 40 m above 1.25·Vf, and it rejoins the tail at its next line. The player receives a message and the commentary `PlayerLuckyDog`.

**Safety car** (`ai.c`, block "Safety car", `spec_safetycar.md` §3.3, 12 November 2026, afternoon): a **real car**, the bot `SC_I` (after the field: `g_cap` + 1, "Number of opponents"), with the vehicle of the rFm's `SafetyCar` key, else its mod's first in the game's order (`apps_safety_car`, `spec_safetycar.md` §3.3.1, 10 December 2026), its own physics (`veh_for`, `VehDef`) and the AI's controller and physics; no classification, strategy or recovery. It is in the session from the first tick of a race, parked on `[AUX]` 1, drawn by `race.c` `draw_ai`. Collision according to `Safety Car Collidable` (1 by default): a motionless box (`PhysRival.fixed`, infinite mass, id −2) for the player and for the AIs. Line 12 (I + 1.75, or the dry line with `ultracarefulyellow`), 9 for 2 s for the lucky dog; its line changes come only from its control (its traffic step keeps only the bounds). Cap B = max(min(B; Vf); 0.9·Vp when it wants the pits, otherwise 5), without a cap in the lane when entering. It enters the pits at the AIW's entry point (`lane_entry`), stops leading in a lane **that it took from the track** when the lane point has no neighbour on the loop or within 2·v of the line, and settles on `[AUX]` 1. Parked or placed in the lane (`[AUX]` 1, or `RollingStartLoc` = 1), it leaves it leading: at each exit its points are searched for again as in the game (the nearest point of the lane, branch 1; in formation, that of the loop if it is not in the pits), and it keeps Vf in the lane as long as it has not driven on the track (15 November 2026, "AI on ovals"; before, on a stall's stub, it no longer moved). At the rolling start: `[AUX]` 0 on the loop if `RollingStartLoc` = 0, otherwise `[AUX]` 1; parity line then 12; it requests the pits from the start. **Before 12 November afternoon**: a virtual leader without physics or contact. Seen in Vita3K at Brianza_JR (yellow, rolling start) and at Jacksonville500 (rolling start from the lane: it leads 1,650 m of lane, does the lap, enters at 212, leaves the head at point 792 without a neighbour, parks; yellow: out of its place, queue at Vf behind it).

**Player**:
- Display: icons of the HUD (local yellow, blinking full-course yellow, blue, pits closed…, see "Driving HUD") and messages of the message centre; LEDs `LEDFY` / `LEDFB` of the cockpit. Messages "Stay behind <name> / the safety car (In Left/Right/Inside/Outside Line)" when the car to follow changes, also during the formation. The banners drawn by hand in `drive_frame` have disappeared.
- Blue flag (race and qualifying, at the green, outside the pits, not under yellow): a car less than 100 m behind (105 if shown), gap taken on the raw lap distances (`wp_score` and projection, in [0; L[), and below τ; in a race it must be **better placed** than the player and not "as many laps or fewer, in the same timing sector" (`spec_classement.md` §5, landmark `sub_46B7D0`, 12 November, night; before: "more laps" on the distance of the nearest waypoint); in qualifying: faster. τ = 0.5 s (n = 1) or 0.1 + 0.2·(n − 1), ×2 in qualifying, +0.18 s if shown. n > 1 and rules active: warning at 18 s, drive-through "Ignored blue flags" at 30 s.
- Penalties: list of the penalties due; with `AdditivePenalties` one stop clears them all (the strongest to serve), otherwise one by one. `LapsToServePenalty` replaces the constant 3. Lane closed (entry during the closing, or state 3 with one lap down) and served at the pit: `ClosedPitPenalty` 0 stop/go, 1 drive-through, 2 "longest line" (tail of the queue). Passing before the line at the rolling start and at the restart: `PassingBeforeLine…` (0 never, 1 on the right, 2 on the left, 3 everywhere), drive-through; the waypoint's lateral axis is assumed to point to the right (**not checked**).
- Test: word `yellow` in `autotest.txt` (a single yellow, forced 120 s after the green, when the leader has completed a lap) or `cautions` (the steward triggers them, from the sum above). Without these words, the test has no full-course yellow. `laps=N` replaces the PLR's race length (to see the AI's fuel stops). The line `Y=… | sc …` of the log gives the state of the yellow and of the safety car; the `ai` lines end with `ys` (status 10 / 9), `yel` (mode), `yq` (in the queue), `fl` (line crossings since the incident).

**Fixed in passing**:
- The AI's pit entry (`lane_door`): only the point of the loop whose pit branch joins the loop opens onto the lane. At Barcelona, the points 1128 to 1151 (branches 2 to 25, `WP_PTRS` whose next is itself) are the **grid cells** hooked to the waypoints 852 to 885, 0 and 2 (the "stub" of 865 is one of them); the real entry is **765 → 887** (branch 1), the lane joins the loop at 132. The pit places are the stubs 1152 to 1163 (branches 106 to 117) hooked to the points of the lane. An AI that asked for the pits near one of these stubs went round in circles there. The safety car uses the same rule. An AI that decides to come in when it has already passed 765 does one more lap before entering (observed on 12 November, normal).
- The AI's first race lap timed from the green, like the player: with a grid after the line (Barcelona), the first crossing only opened the lap, and the AI had one lap less than the player in the standings.
- **Lap counted at the line** (12 November, `spec_commissaire.md` §3, landmark `sub_46A5C0`): in a race, the line marks a lap (AI and player) only if the car has crossed the line of sector 1 since the green, or already the line; otherwise the crossing opens lap 1. At Brianza_JR the grid is partly before the line: the cells more than 5 s from the line marked a lap from the start (half of the field had a lap of advance, 1:04.8 for "2 laps" of 2.4 km). Same rule after a rolling start. The cars finished on the same lap are classified by their race time, like the game (see "Standings" below).
- The AI's fuel strategy, aligned with `spec_stands.md`: `FuelConsumption` and `FuelEstimate` are read from the engine file (`phys_engine`) when the HDV does not carry them. Before, the consumption was 0: q fell to the floor of 1.2 L/lap (the AE86 burns ~3.9 L/lap at Barcelona), the starting fuel (L + 2)·q was three times too short and the estimate k "unknown"; the whole AI ran dry (retirement) before the pit entry. §3.1: the HDV's `AIFuelMult` only if it is > 0, otherwise the PLR's `AI Fuel Mult` (0.99); f = trunc(F·k − 0.2), 0 if k = 0, 100 if `Fuel Consumption Multiplier` = 0. §3.4: comes in if f ≤ m + 2 and f < R (R counts the laps added by the yellows), plan, teammate requesting; the plan rule was no longer skipped when the fuel rule fails. §3.5: under yellow (state 4, and for all at the change to 3/4) multiple of a full tank crossed or f < 2 (race), a full tank that is enough to finish; mode 14. §3.8: fuel set to the nearest notch of `FuelRange` (min, step, count), at most the tank. §1.8: "Adding n lap(s)" shifts the remaining planned stops (`ai_add_laps`). The retirements are not blocked: a car that runs dry retires.

**Monitor** (`spec_commissaire.md` §2, landmarks `sub_4E3400`, `sub_45F810`, `sub_4D7830`): `RaceStanding.status` (0 racing, 1 flag, 2 retired, 3 disqualified). Line like the game: place, driver, team, **place in the class**, class, laps (race: `done/total`, total with the laps added by the yellows, `n/--` for a timed race), **TIME**, **GAP**. TIME: in a race the total time at the finish `h:mm:ss.sss`, `--:--.---` before; outside a race the best lap `m:ss.sss`. A **disqualified** car shows `DQ` in TIME; a **retired** car shows its **reason for retirement**: `Engine`, `Gearbox`, `Clutch`, `Suspension`, `Brakes`, `Accident`, `Electronics`, `Fuel`, otherwise `DNF` (texts of the exe; the port knows `Accident` = wheel torn off, `Engine` = engine destroyed, `Fuel` = out of fuel; voluntary retirement of the player = `DNF`). GAP: gap **to the leader** (no longer to the previous one) `+mm:ss.sss` or `+n Lap` / `+n Laps`, ` 00:00.000` for the finished leader, `--:--.---` for the leader on the track, before the green and **for a retired or disqualified car**. Outside a race: best-lap gap to the leader. The order of the lines is the game's (see "Standings" below): only a disqualified car goes to the tail; a retired car stays classified by its laps and the distance it had (before 12 November, night, the port put the retirements after the cars still racing). Grey icon of the DNF / DQ lines and list of a driver's laps: see "Menus: session, results and leaving the car". **Not done**: narrow display (columns 0, 1, 6), `laps/limit` in qualifying.

**Standings** (`race_results.c` `race_standings`, `ai.c` `ai_score` / `ai_player_score` / `ai_lights`, notes `spec_classement.md`, landmarks `sub_486E90`, `sub_482BC0`, `sub_482B80`, `sub_482A10`, `sub_4840F0`, `sub_595A30`, `sub_484560`, 12 November 2026, night):
- **Three lap distances**, all from the nearest waypoint (`wp_score` + projection): raw in [0; L[ (blue flag); **shifted** ± L with the timing sector, continuous across the line (`ai_timing` `progress`, `AiScore.dist`: queue, white and chequered icons, local yellow, Automap, gaps); **for the standings**, held at L (sector 2 on a waypoint of AIW sector 0) or at 0 (sector 0 on a waypoint of AIW sector 2) instead of being shifted (`AiScore.hold`).
- **Sort every 0.25 s** (at each frame during state 1 of the yellow); between two sorts the places hold, the previous place breaks ties. Race before the green: order of the **grid**. Race from the green: disqualified at the tail; more laps ahead; at equal laps a finished car goes behind a car that has not finished, two finished ones by their race time; at 0 laps, a car whose lap is not open (neither sector 1 nor line) behind; largest timing sector; largest standings distance; previous place. Other sessions: best lap (a car without a time behind), previous place.
- **Standing start** (with or without formation): when the lights are programmed, all the cars go to sector 0 with the lap open (`ai_lights`, like `sub_484560`). A car on a cell before the line therefore has a shifted distance s − L and a standings distance 0: the cars still before the line keep the grid's order, a car goes ahead of them as soon as it crosses the line, and its crossing from the cell is not a line event. Rolling start: nothing is reset, the lap opens at the first crossing of the line after the green.
- Gaps of the monitor and of the HUD: the port's model unchanged (distance between two cars over the speed of the one behind), on the position laps × L + shifted distance, a car at 0 laps whose lap is not open counting as −1 lap (`sub_4B8A60`). The game interpolates a reference time per waypoint (`sub_595B50`): not ported.
- The player's timing sector now also follows the pit lane (`ai_player_timing`): before, it stopped at the entry and started again from 0 at the exit. The queue still counts only its crossings on the track.
- A retired car keeps the sector and the standings distance it had at the retirement (moment assumed: the game keeps a value, its writing has not been found).
- Test line: `ord=` in the line `Y=…` of the log, one entry per place: car (`P` the player) `:` laps `/` sector `/` lap open `/` standings distance.
- **Before 12 November (night)**: the standings took the laps then the distance of the nearest waypoint, without projection or sector: a car still on a cell before the line had ~L and went ahead of those that had crossed it (a motionless test driver P1 during lap 0 at Brianza_JR and at Jacksonville500). After a formation, a car back on a cell before the line stayed in sector 2 (s ≈ L).

**Not done / uncertain**: ~~track cutting, "too slow", driving without headlights, "laps made up under yellow", `Adjust Frozen Order`, frozen order, season settings of the rFm~~ (ported on 15 and 16 November 2026, "Headlights (the game's rule)" and "Race rules, the player's steward and sessions"); red flag: dead code in the game (`spec_drapeaux_joueur.md` §3.12), nothing to port; ~~lateral gap of 3 m before contact in the queue~~ (ported on 16 November 2026 with all of the game's anti-contact rule: "Race rules, the player's steward and sessions", Queue and formation); ~~physical and collidable safety car~~ (ported on 12 November 2026: "AI: wear, damage, multi-line AIW, physical safety car", `Safety Car Collidable`).

### Race rules, the player's steward and sessions (the game's rule) (16 November 2026, `spec_penalites.md`, `spec_drapeaux_joueur.md`, `spec_seances.md`, complements of `spec_replacements.md` §8, `spec_phares.md` §3.4 and §4, `spec_safetycar.md` §3.8)

**Penalties** (`race.c`, landmarks `sub_4673F0`, `sub_467600`, `sub_467980`, `sub_467D60`, `sub_467030`): the game's list, six entries at most (type 0 stop-and-go, 1 drive-through, 2 longest line; laps remaining, `LapsToServePenalty` when set, 3 without the key; seconds). With `AdditivePenalties` or six entries, the new one merges into the first (table of `spec_penalites` §2.2). Texts "Stop/Go Penalty: <reason>", "Drive-Thru Penalty:", "Longest Line Penalty:", "Warning: <reason>", "Disqualified: <reason> (-N credits)" (2 % of the career's money, 5,000 at least), "Fined N Credits: <reason>". Nothing is given to a finished car. At each counted crossing of a race, outside the queue: one lap less, "Warning: One Lap To Serve … Penalty", disqualification "Ignored Stop/Go Penalty"; at the finish + (seconds + 25) per penalty and one lap less if a backmarker passes in the interval; "Enter Pits This Lap To Serve Penalty" in sector 1. Pit lane: stop allowed according to the pits open to the player, entry under green; drive-through cleared by crossing without stopping; stop-and-go served at the stop for its seconds; "Pitted On Closed Pitlane" of type `ClosedPitPenalty` (1 without the key), 0 s; longest line served by entering the queue, cleared at the green. `Penalty` stream of the results (`results_stream`).

**The player's steward at 40 Hz** (`stew_tick`, landmark `sub_46B7D0`): speeding in the pit zone, (|v| − limit)^1.5·dt judged at the exit of the zone and at the chequered flag ("Speeding In Pitlane": drive-through, stop-and-go 10 s, fine of 100 + 50 k credits outside a race); **track cutting** beyond the road plus the margin `cut` of `wp_dwidth` (read by `track.c`), from 2.5 m to 1 m, score of slide, of places and of time gained over the reference time of the player's profile (`ai_track_here`, forward passes and profile time of `ai_brake_help_build`), "Warning: Cut Track", stop-and-go 10 s at the third cut or beyond 2.75, "Lap Will Not Count" outside a race (the lap counts without a time); **wrong way** ("Wrong Way" at 10 m, disqualification at 96 m); **blue flag** in any session at the green with the game's per-car hysteresis (`ai_blue_flag`), "Blue Flag Warning: Move over soon or be penalized", "Ignored Blue Flags"; **headlights**: lateral test on the point's route (reach of the feelers + 0.1 m), automatic switching on for a car without the instances `HLIGHTDS` / `HLIGHTPS`; then the **queue rules**.

**Queue rules** (`queue_judge`, landmark `sub_468690`, view of the queue `ai_queue_view`): watching at 40 Hz (rolling formation, first rolling lap before the line, full-course yellow states 2 to 7) and judgements at the rolling green, at the restart, at the chequered flag and at the pit entry, always with respect to the car to follow F: "Accelerating Too Early" (drive-through), "Driving Too Slow Under Yellow" and "Driving Too Slow" (back to the tail "Driving Too Slow: Moved To End Of Line", stop-and-go in formation), "You Are Ahead Of The Car You Should Be Following", "Illegally Passed Before Green / Finish / Pit Entrance / Start/Finish" (rule of the 100 s, `PassingBeforeLineRoad/Oval` on F with the window and the exemption of the slow car), "Lapped Field Under Yellow" (laps removed), disqualification "Lapped Field Multiple Times"; player out of place excluded from the chain of the files; the game's "Stay Behind" (announcement every second, reminder every 15 s, level 2). The port empties its files at the restart: F is kept from the green for the before-the-line rule (a choice of structure, not a port choice: identical result as long as F has not crossed the line). The game's messages of the yellow (states 1 to 6). `FinishUnderCaution` when the leader passes in the queue, `CountCautionLaps` present and zero only (key absent: no lap added). **Frozen order** (`FreezeOrder`) built at state 1, single file remade in this order with the ±1 correction of the counter, **Adjust Frozen Order** (PLR, 1.0) in the evaluation of the incidents.

**Sessions**: rules searched for in the GDB, the `Season` block of the current season, `DefaultScoring` then the root of the rFm (`rfm_rule`); durations and laps `<Session>Duration` / `<Session>Laps` (60, 60, 45, 45, 60, 30 min, 12 laps in qualifying); timing points in their order; outside a race each crossing counts a lap (the out lap too, without a time); the end of one car no longer closes the session (end at the time, or first chequered flag in a race); test day green from the opening, `Private Test Day` (1): player alone; no "Green flag" / "Checkered flag" messages outside the rolling start; qualifying with `No AI Control` (1 without the key): "Enter Pits To Avoid Exceeding Lap Allowance", disqualification "N Laps"; without it, return to the monitor 5 s later, behind the black bands of Toggle AI Control (`race_letterbox`, `race_auto_monitor`), as for a finished or disqualified player; `Vehicle Removal` (interface state 2) and the stop at the stall of a closed lane without `No AI Control`: return to the monitor at the next frame; timed race: chequered flag to the leader, otherwise at the `TimedRaceNonLeaderLaps`-th crossing (2), AIs included, "Checkered for …" in the `Score` stream; "One Lap To Go"; "Time Remaining: h:mm:ss" (`Race Timer`); start times of the PLR (−2, −3 drawn to the quarter hour) and time scale of the test day; the game's pit exit light (race: 2.5 + 0.4 N s after the green with a rolling car); AI that left at red disqualified; "Finished Normally" outside a race in the results.

**Miscellaneous**: the safety car goes neither through `CrashRecovery` nor through `Vehicle Removal`; an AI finished or disqualified and motionless for 15 s switches off its smoke and, in a race, its driver gets out (`HELMET`, `BODY`/`DRIVER`, `ARMS` not drawn, headlights off engine stopped); forced rain light of an AI with a limiter (`SpeedLimiter`) in the lane.

**Queue and formation: the game's anti-contact rule** (`ai_traffic.c` `traffic_step`, `ai_drive.c` `aim_prepare`, `aim_bounds`, `ai_yellow.c` `yel_drive`; `spec_peloton.md` §4.2 and §4.13 with its complement of 16 November; landmarks `sub_42D9D0`, `sub_428A00`, `sub_427F30`, `sub_425CC0`). In rolling formation (17), pit request under caution (14) and in the queue (21, 22), only the anti-contact rule applies to the neighbours. Before, the full pack ran in 14, 21 and 22 (overtakings, side by side, with a "no overtaking" above 10 m/s), and in 17 the gap was held towards A, without a lateral weight, over the width of the single car. For a car in front, in the axis (|y| < 1.1 × the mean of the two widths):
- gap behind it towards B, margin 2 m, lateral weight 1;
- in the queue, change to 22 when it is in the second file and behind me in the order of the queue, or, without `ultracarefulyellow`, when its A is below 0.6 × mine and I drive above B; the mode of each tick acts first (A, requested line), then the queue chooses that of the next tick (`yel_drive`), and the state's A is set before the pack (`a_mode`), where the rule reads it;
- closing by more than 1.5 m/s with the contact in less than 2 s: 3 m kept on its side.
Before the switching, a neighbour that goes into the pits makes line 9 preferred for 90 s, even in 24 and 25, and the rejection of a car more than 7 m behind and slower holds for all the states. Bounds: in 17, 21, 22 and 25, the reachable range ± 2 m alone, the road band [R⁻ − 12; R⁺ + 10] and the far band of the window (`wfar_lo`, `wfar_hi`, or that of the last complete pass); edges of the window counted on the branch of Wn alone (±100 m otherwise), brought in by 3.5 m in the computation when a side is timed (before: at the use, on all the branches).

**Tests**: word `ruletest` (penalties, merging, countdown, cut penalised by two teleportations, finish with penalties); `msg:` lines of `log.txt` (messages of the session). Checked on PC (Headless, Brianza_JR): `simlog` identical between `workers=0` and `workers=2` (race of 2 laps, rolling start with yellow, 8 laps with yellow); harness `wall` unchanged and 32 outputs identical to `refs_base`. Anti-contact rule: `form2 yellow laps=6` at Brianza_JR, `simlog` identical between `workers=0` and `workers=2` (4,990 lines) and the same course of events as without it (green at 83.4 s, yellow 1 → 6 → 0 and green at 403.8 s instead of 404.6 s, same retirements, 508 contact records instead of 512); Jacksonville500 `laps=5 yellow form2`: same green (151.9 s), same finishes.

**Second pass (16 November 2026, evening; `spec_peloton.md` §4.13, complements)**:
- **Obstacle mark** (`sub_429D50`, `sub_427F30`, `sub_421FF0`): the braking walk keeps the live mark of another car at the point of its smallest margin, when it is zero or negative (band, waypoint, 2 s renewed at each view; ended at the mark's waypoint or 2 s later); the safety car reads no mark. Without a mark, the road band is taken only within 2 m of the edge on its side (latitude strictly on that side; the delay `0x5AB4` is −1 since the car's reset). With a mark: passing on the side nearest to the car's line, side closed (100 m) when the mark touches the far edge or, without a car alongside, when 3 m beyond touch it, occupied side counted 3 m further (flags of the end of the tick, `sub_42D260`); lateral at the step of 0.09 on the far band alone. Smoke `walldrive`: different from the reference a361098 from step 4,080 (marks set by the player's car stopped off the track).
- **Mode 7 and change to 22** (`sub_42C020`, `sub_428A00`): after the processing of 21 or 22, without caution (state 0, the rest value read again in `sub_487ED0` and `sub_489470`) or with status 10 under state 6: mode 7 (file kept up to the line, high timer held if it runs, low always); at the end of the yellow a car in 14 keeps it up to the lane. The anti-contact rule also switches to 22 a car in rolling formation (it leaves the formation: 22 then 7, then the race to the line; test `form2 yellow`: two AIs leave the formation behind the motionless player) and a car in 14 (the mode is lost, the lane's path stays).
- **Direction of the point** (+0xF0, `sub_4327A0`): `wp_pos` of the next one minus its own, unit (before: between the points of the dry line); track cutting and view of the queue.
- **Fines and disqualifications** (`sub_467030`, `sub_467D60`, `sub_46EE70`): the career is debited in the function itself, Money += round(−`FineMoneyMult` × X), and the message shows D, what was taken; a fine without a debit says nothing. Order of the message read again in the pushes: "Fined D Credits: reason".
- **Season of the searches** (`dword_75288C`, `sub_5BE730`): the one that the menus set (current season of the championship, none outside a championship), like the calls of `sub_4654D0` that set or clear it.
- **Lucky dog** (`sub_486C10`): "Lucky dog "<driver>" has free pass to lap the field" for any car, on the screen and as a `Score` line of the results; the commentary `PlayerLuckyDog` for the player only.
- **Read in the exe without a change**: `Race Timer` is 3600 by default (registration of the PLR's key, bounds 0 to 2,147,483,647); the length of the blue (+0xB28 − +0xB1C of the vehicle) is the front-rear extent of the box of the feelers of the physics object housed at +4 (the same box gives the length and the width of the AI, `sub_4304B0`): `phys_body_span`.

**Third pass (16 November 2026, evening; complements of `spec_formation.md` §8, `spec_penalites.md` §12, `spec_seances.md` §15, `spec_controle_ia.md` §12, `spec_placement.md` §7, `spec_circuits.md` §9, `spec_nombre_adversaires.md` §8)**:
- **Reconnaissance laps** (`sub_489470`, `sub_488900` phases 0 and 1, `sub_486A50`, `sub_4BC7C0`): with the mode's `Reconnaissance` (only "non-zero" counts; the number of laps is read nowhere), the race starts in the garage, pit exit red; at 30 s the exit opens (phase 1), `Recon Pit Open` (300 s, 30 to 900) later it closes, `Recon Pit Closed` (150 s) after that the start procedure begins (`race_procedure_begin`: the field on its cells, the player's car too if it is moving, then the lights or the formation). With `Recon Timer` (1): "Time until pit closes: mm:ss" then "mm:ss"; the start lights count the remaining minutes. The AI stays in the garage (its mode 0; the rule "phase 1 → mode 17 or 25" holds only for a car reset during the phase, the player's given to the AI). Going back to the monitor does not restart the race. `race_start.c` `recon_step`, `race_session.c` `pit_exit_open`, `race.c` `race_start_lights`, `race_stewards.c` `game_phase`. Differences: (since work item 16, the end goes through phase 2 with `Grid Walkthrough`, see "Pre-race presentation…"); a player's car under the AI at the end was given back to the player to be placed: since 18 November 2026 it stays with the AI, placed on its cell, waiting for the green ("Toggle AI Control in the garage: the car waits for the green").
- **Skipping the formation** (`sub_48B200`, `sub_488900` phase 3, `sub_4863B0`): Space (once seen, kept until the restart), or the quick rolling start 1.5 s after the beginning; formation before a standing start: the lights at once (`form_lights`); rolling start: "Skipping Formation Lap ..." 3 s, then each car on the `[TELEPORT]` of its grid number − 1 (clamped to the field), without snapping to the ground, at 0.75 Vf, sector 2, queue counters at 0, AI reset (2 Vf, 1 s of bonus), safety car in; the player's car to the AI for a fixed 3 s ("Player Control: n seconds"). "Press SPACE To Skip Formation Lap" set again at each frame as long as nothing is programmed, removed at the rolling green. "Begin Formation Lap" only with `Recon Timer`. `race_start.c` `skip_step`, `skip_rolling`; `ai_formation.c` `ai_form_skip`; `physics_ai_caps.c` `phys_set_forward_speed`. Key: Space (DIK 57) on PC; on the Vita, the rear touch pad (`PLAT_BTN_REAR_TOUCH`, line **`~Skip Formation Pad`** of `port.h`: Vita 1, PC 0), all the buttons being already used in the race.
- **`Incident` stream** (`sub_5A7BD0`, `sub_491C60`): a record of the player's pass whose hit sound sounds (volume (J − 1000)/4000, 0.025 (0.004 J − 4) for an object, above 0.01, capped at 1, louder than what this sound has already requested in the frame): "xfg(0) reported contact (0.55) with Immovable" (31 steps); the other car (driver and slot), the object (Cone, Post, Sign, Wheel, Wing, Part), `Track` (TDF block with `Dry` > 0) or `Immovable`. `physics.c` (`PhysImpact.rec_kind`, `rec_id`), `objects.c` `objects_type`, `race_sound.c` `incident`; `incident:` line of the test journal.
- **Simulated sessions** (`sub_470760`, `sub_471630`, `sub_46CA10`, `sub_470650`, `sub_428730`, `sub_46CC50`): `Qualify Laptime` and `Race Laptime` of the GDB are read by nothing. Step of 45 s of the clock; base = 1.05 × the lap of the vehicle's profile; lap drawn by `Speed` and two of the game's `rand`; 3 laps per simulated lap outside a race; retirements in a race only (`Crash`, `CompletedLaps` on the lap limit, the shared table); end: the drawn lap is finished, any car with status 0 (player included) is finished. `race_results.c` `race_finish_session`; `ai.c` `AiSim.skill`, `base`, `plan_lap`. Results: "Finished Normally" outside a race for the cars finished by the simulation.
- **Grid without qualifying**: the sort by `QualifyingAbility` + noise was already done by the merged draw (`opponents.c`); added `Starting Pos` = 105 "Selected Season" (`sub_470B20`, `apps_career.c` `apps_season_grid`: rank of the name in the `Qualifying` list of the GDB block, 104 without, sort by exchange).
- **What remains of Toggle AI**: laps column of the monitor "laps/limit" in qualifying and in the race, capped only without `No AI Control` (`sub_4E3400`); after-race classification (module 18 of the HUD, 60 s, pages of 6, pauses of 2 s) and, once finished, with `No AI Control` = 0, the leader and the player finished, the player's car to the AI and the track cameras on the leader (`sub_51BF50`, `race_start.c` `classif_step`). The drawing of the "CLASSIFICATION" modules and of the winner's banner stays with the HUD (INVENTAIRE §5).
- **Placement**: the front of the cars (`spin_front_z`) is the game's: the box from the root to the meshes with the best score (`sub_589310`: LODIn 0, then not a shadow object created, then not `CollTarget`), the tyres, the spindles, `FWING` and `RWING`; on Brianza_JR the safety car's Hammer moves back by 17 cm, the rTrainers do not move. Arrival at the player's stall (`sub_562FD0`): 1.5 m before the mark to 5 m after (the port had it backwards), 0.2 m/s before, 2 m/s after, then the service at the stop (`g_pit_arrived`). The particular branch of `sub_5A1630` targets the car of the full model (the player): nothing to change.
- **Parts from one session to the next**: the reset of a car puts back wheels and wings (at the restart and at the return to the monitor), and only at the restart removes its free parts from the world (`sub_590210`, `sub_58FAF0`): the port puts the parts back in both cases (conforming); the removal of the free parts at the restart is ported (`objects_reset` at the start of each session; at the return to the monitor they stay: "Detached parts and objects (the game's rule)").
- **Group names**: the game compares the whole name of the `PitGroupOrder` with the 63-character copy of the VEH's `PitGroup`: `rfm.h` keeps 64 characters (instead of 31).
- **Weather**: only the first `Weather` block of the GDB (and of `weather.txt`), and in it the first block of each session (`sub_60D3A0`): `track.c`, `weather.c`.

**Tests of the third pass** (PC, Headless, sound at 2 %, copy of `rfpc` c972ae9 with the submodule on the branch): `race drive log track=Brianza_JR walldrive simlog steps=1 nopad`: `simlog` identical between `workers=0` and `workers=2` (3,320 lines); against `log_ref_current` (7bb570f), the grid changes from step 60: it comes from the simulated qualifying (the game's rule, `spec_seances` §15.2); with `Run Qualify` at 0, identical to the exe of 7bb570f to the byte except the column of the safety car (its front, 17 cm). `form2 skipform` (skip at 5 s, teleportation of the whole field, return to the player at 8 s, green at 8.98 s; identical between `workers=0` and 2), `form4` (automatic skip at 4.5 s), `form1 skipform` (lights at 2 s), `recon` (garage up to 30 s, exit open, procedure at 90 s, lights then race), `Starting Pos` 105 (player on pole, Brianza_JR without a `Qualifying` list), `incident:` (8 contacts with the walls). Harness `wall` unchanged, 32 outputs identical to `refs_base`. Step E: `phys_ai_ahead` without a new write. After the rebase on main 4784b09: `simlog` identical between `workers=0` and 2 and to that of before the rebase (with and without qualifying), skip and reconnaissance unchanged (messages passed through `lang_tr`), harness `wall` and 32 outputs identical, PC and VPK without a warning.

**Cost**: per frame, the additions are only constant-time tests (`recon_step`, `skip_step`, `classif_step` return at once outside their moment; `incident` works only at a hit that sounds). PC (`Run Qualify` at 0, the same race on both sides, four alternating launches): the steps cost 0.241 ms per frame with main 4784b09, 0.246 with this work (+5 µs, 2 %; player 0.08 and AI 0.13 ms on both sides). Vita3K (the instance's profile, `race drive log track=Brianza_JR walldrive nopad`, some thirty `prof work:` lines): 9.8 ms per frame with the build installed before, 10.8 with this work, but the race is no longer the same (grid of the simulated qualifying) and two launches of neighbouring builds gave 6.1 and 10.8 ms there: Vita3K does not measure a gap of this order. No line of `port.h` is needed.

**Not ported, with the reason**: nothing of this work item. The drawing of the "CLASSIFICATION" modules and of the winner's banner is with the HUD (INVENTAIRE §5), the removal of the cars' free parts at the restart has been ported since ("Detached parts and objects (the game's rule)"). The black bands of 0.5 s before the return to the monitor are those of Toggle AI Control (`race_letterbox`), which these returns also take.

### Pre-race presentation, cinematic scripts, grid girls, logos of the stalls (the game's rule) (16 November 2026, `spec_mods_seuls.md`)

Work item 16 of the inventory, read again in the exe (copy `p2_6`). The details and the certainties are in `spec_mods_seuls.md`.

**Phase 2 of the start** (`sub_489470` state 7, `sub_488900`, `sub_48B200`, `sub_484870`). It is not reserved for mods: any race with `Grid Walkthrough` (per game mode; `QUICK` is 1 in the installed profile) goes through it, script or not.
- At the start of the race: the script stopped, `<GDB without extension>.cin` read, the event `PreRacePresentation` chosen; with the reconnaissance or `Grid Walkthrough`, the grid girls placed.
- The procedure (at the first time at the wheel, or at the end of the reconnaissance) goes first into phase 2: at its first frame the view goes to the track cameras (`enter_trackside`, like `sub_439840(10, 1)`); a ready script starts and plays.
- End: the script no longer plays and 4 s (formation, rolling) or 1.5 s (standing) have passed; or Space, once the script has played 1 s; or 300 s. Then formation or lights (`procedure_go`), the grid girls removed.
- At 3 s (1.5 s), script not playing: the script stopped and, with the player in the car on the track cameras, the starting view put back. ~~In a standing start the end comes first: the race starts on the track camera, until the player changes view~~: wrong, fixed on 18 November 2026 (below, "Start sequence and starting view").

**Start sequence and starting view (the game's rule)** (18 November 2026, `spec_mods_seuls` §5.2 bis, `spec_formation` §3.2; the user: "the track camera goes away even before the start is triggered").
- The game: the steward's "view done" byte (+229) is lowered by **each change of phase** (`sub_464AE0` writes it through its global address `byte_9D4B55`, which the reading of 16 November had not seen); `sub_488900` calls `sub_484870` at each frame of phases 3 (formation) and 4 (lights): at their first frame, the player in their car on the track cameras gets the starting view back, once per phase. Standing start: track cameras 1.5 s, starting view at the entry of phase 4, first light 3 s later. Formation and rolling: view given back at 3 s, formation at 4 s.
- The port (`race_session.c`): `procedure_go` and `start_lights` (the two changes of phase towards 3 and 4) lower `g_walk_cam`; `start_update` calls `phase2_view` at each frame of formation or lights. Before, a race with a standing start stayed on the track camera until the player changed view.
- Checked (PC, window 1280 × 720, Brianza_JR, the user's profile, sound at 2 %, words `race drive nopad clocktest shotevery=0.5`, dated screenshots): standing start: `TRACKING001` at 0.37 s, end of phase 2 and lights programmed at 1.52 s, **cockpit at 1.53 s**, first light at 3.53 s, green at 10.23 s (before: `TRACKING001` until the green and beyond); rolling start (`form2`): `TRACKING001` at 0.28 s, cockpit at 3.02 s, "Lancement du tour de formation" at 4.02 s (unchanged). Word `clocktest`: a `start:` line at each change of view or of lights.
- The sound follows phase 2 (`sound_race_phase(2)`: crowd at 0.44, announcer not restarted).
- Before: the port skipped this phase; the lights and the formation now come 1.5 s (standing) or 4 s later, as in the game.

**The `.cin` file** (`cinema.c`, new): the game's text tree (elements cut at the ends of lines and at the braces outside `//`, trimmed; `key=value`; `{` opens the children of the last node). The actions are the `CinematicEvent` children of the event: the first by its name, the following ones are the next siblings.
- Keys: `Type`, `Probability` (1), `Time` (0; the `+` is noted, nothing reads it), `Iterations` (at least 1), `Wait` (true except `no`), `Camera`, `Position`, `Driver=<PLAYER>`, `Commentary`.
- Actions: `CAMERA_ACQUIRE_CONTROL` / `RELEASE_CONTROL` (the automatic choice of the track cameras stops, `g_cam_held`), `CAMERA_SELECT`, `CAMERA_SET_LAST`, `CAMERA_TARGET_SELECT` (the watched car), `WAIT`, `SCRIPT_END`, `GRIDWALK`. `COMMENTARY_START` and `FLY_OVER` do nothing; `COMMENTARY_STOP` is never processed: the script stays there (it "plays" until the end of the phase).
- Targets: `<player>` (the camera of `Starting View`), `<original>`, `<last>`, `<any trackside>` and `<none>` (none: the action is skipped), otherwise a name (cameras of the car, then of the track). A chosen track camera is seen only if the view is already on the track cameras.
- Draw per iteration: `rand()/32767 ≥ Probability` skips the action (`game_rand`).
- Stop: the `<last>` camera taken again, the watched car given back, the hold given back.

**`GRIDWALK`** (`sub_55B070` to `sub_55BAF0`): a TrackingCam `GRIDWALK_CAM` (vertical FOV 62.5°, `TrackingRate` 2, LOD × 1.25) on a path of n + 5 points: the midpoints of grid cells i and i + 1, 0.65 m higher, three points extended before (raised by 0.25, 0.75, 2.25 m) and after.
- Steps: TV module 2 (without delay), 3 s; module 0 (without delay); then one cell per frame; 3 s; end: channel emptied, module 1 posted, previous camera taken again.
- Speed on the path: towards (ℓ_k − t)/(ℓ_k − ℓ_{k−1}) × 3.25 m/s, +1 m/s² at most, −1.5 m/s²; aim on the next node.
- The main view is that of the walking camera (`cinema_walk_view`, `race_draw_prepare`).

**TV modules 0, 1, 2** (channel of the HUD's work item, `ov_post_ex`, `ov_clear`, `ov_next`): existence per mode (0: 2 to 5; 1: 1 to 5; 2: 3 to 5), priorities 100, 50, 49, "without delay" for the scripts. Module 0 never ends by itself; 1 lasts 4 s, 2 10 s. Their texts fall outside the screen, but **background 2 of module 0 is seen**: a black band at 50 % over the whole width, from a third of the height down to the bottom (`hud.c`, `race_tv_band`).

**Grid girls** (`sub_485650`, `girls_load` in `track.c`, `girls_place` in `race.c`).
- `CDB.MAS` and `CMAPS.MAS` of `VehiclesDir` must open ("Could not load CDB.MAS" otherwise: nothing). The installation has no `CDB.MAS`.
- The four models (`GRIDGIRLA/B/C.GMT`, `GGIRLSIGN.GMT`) are read with the track. The game reads them again at each race: same files.
- Each car: model `rand() % 3`; threshold 0 for places 1, 4, 7… and the player's car, 1 otherwise (`Pitcrew Detail` ≥ threshold); drawn from `Pitcrew Detail` 2.
- Pose: the car's cell, + R·(0.25 ν₂; 0; 0.25 ν₁ − 1.25) (the effects' centred table), yaw + 0.1 ν₃, `rand() & 1` for the animation (`GIRLA` / `GIRLB` + `.ANM`).
- Height: ground − lowest point of the model, girl 1.02 m lower, sign 0.2 m higher (values of the code; no real model shows their intent).
- **No animation**: the game opens no `.ANM` (as for the pit crew), so there is no format to read.
- Sign: global materials `WCNUMBER` ← `<Number>.BMP` otherwise `WCNUMBER.BMP`, `WCFLAG` ← `<NATIONALITY>.BMP` otherwise `WCFLAG.BMP`. The materials are shared by name: **all the signs carry the number and the flag of the last car**. The nationality goes through the game's table of 165 names (with case): `British` (installed files) gives `ALBANIAN.BMP`.
- Removed at the change to formation or to the lights, and 15 s before the end of the reconnaissance without `Grid Walkthrough`.

**Logos of the stalls** (`sub_483640`, `logo_material` in `track.c`): with the track's `LOGOMAP.MAS` open, the material `PBOXnn` (nn < number of groups of the `PitGroupOrder`, in reverse with `ReversePitOrder`) takes `Logo<T><M>.bmp`, otherwise `Logo<T>.bmp`, otherwise `PBOXnn.bmp` (T: 4 letters of the group; M: 4 digits of `Mod Name`, otherwise `Game Name`, otherwise their first 4 letters). `rfm.c` now keeps `Game Name` and the presence of the two keys.

**Points of §16 dealt with elsewhere** (read again): helicopter, pit horn, `.wav` music (ported, "Spotter, hits, friction…"); echo zone (not portable, reason above); `IncludeFile`, `Group=` (rendering work item). `ListenerPos` / `ListenerVol`: done on 16 November 2026, evening (caller `sub_43C7B0`), see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".

**Checked** (PC, copy of `rfpc`, test root outside the installation made of junctions, test files of my own or copied from the installation):
- Smoke (`walldrive simlog`): first difference with `log_ref_current.txt` (71bdddc) at step 60, the lights 1.5 s later (phase 2 without a script, `Brianza_JR.cin` absent); with `QUICK Grid Walkthrough="0"` in the copy of the profile, identical to the byte to the reference (on main 0b96f76 too): phase 2 is the only difference; `workers=0` and 2 identical to the byte.
- Test script (hold, `TRACKING011`, `WAIT` 2 s, commentary, walk, target `Position=1`, `<player>`, end): the chosen camera, the walk from the back of the grid to the front with the band at 50 %, the view taken again and the watched car at the front ("POS 1/10"), then the cockpit.
- Test grid girls (lane agents installed as models, sign = the multiplayer ghost car renamed `WCNUMBER`): "5 + 1 + 4 hostesses, 10 signs", signs `17.BMP` / `GERMAN.BMP`. Logos: "PBOX00 takes LogoGrou2006.bmp" (NSCRS06).
- Harness `wall`: reference unchanged; 32 outputs identical to `refs_base`. Step E: `tools/simscan.py query phys_ai_ahead` shows the same two writes as the base (counters of `track_ground`), nothing of this work item.
- Formation without a script (PC, `form1`): track camera at 1 and 2.9 s, cockpit at 3.6 s (view given back at 3 s), "Lancement du tour de formation" at 4.02 s.
- Vita3K (same test files, copied for the time of the test then removed; NSCRS06 by `rfm=`, 12 AIs): 13 grid girls and 13 signs, `TRACKING011`, the walk and the band; **cost** (line `prof cinema:`, new): 0.03 to 0.04 ms per frame of phase 2 (script and walk), placing of the grid girls 7.3 ms once; their drawing (line `prof pitcrew:`, they are actors): 20 instances, 13,000 triangles, 0.08 ms per frame. Nothing to remove for the console: no line of `port.h`.

### Pits: crew, lane agent, ground outline, menu, service and drivers (the game's rule) (16 November 2026, `spec_stands.md` §8)

Work item 4 of the inventory. Everything was read again in the exe (copy `p2_3`, modules `pitcrew.cpp` and `onscreen.cpp`); the details and the certainties are in `spec_stands.md` §8, completed by `spec_perf` §3.8 bis, `spec_annexes_physique` §7.1 bis, §8.1 bis, §8.2 bis, `spec_aides` §7.4 bis, `spec_hud` §13 and `spec_menus_seance_options` §13.

**Pit crew** (`sub_5626D0`, `sub_55D280`, `sub_562B80`, `sub_55C170`). The game creates a crew only for the local player's car. The "all the cars" branch requires `Pitcrew Detail` ≥ 3, which the key's bound (0..2) forbids. The crew is an instance of `STARTBOX.GMT`, read in `PITS.MAS` of `PitsDir`: the track's archive (`commonmaps.mas`, which has its own `STARTBOX.GMT`) is already closed again at that moment. The installed mesh shows two groups of mechanics and an "IN" sign.
- It is drawn from `Pitcrew Detail` 2.
- It is placed on the stall, at R·(0; 0.4; 2.1).
- It is shown from the request (state 1) or from the entry into the lane (state 2) until the return to state 0.
- The content of the `pitcrew.scr` is not read.
- No actor and no animation are created: no `.ANM` or `PITANIMS.MAS` is installed, and `sub_55BE70` opens no file. The crew is therefore motionless.
- The "normal" and "10 s" (stop/go) crews have the same model.

Port: `track_pits.c` (`actors_load`, `track_actor_pose`, `Dyn` instances with a pose) and `race_capture.c` (`capture_crew`). A `pitcrew:` line of the journal says what is loaded.

**Lane agent** (`sub_55D050`, `sub_55C870`, `sub_55E270`, `sub_4BC3B0`).
- Models: `TRACKWORKERLEFT.GMT` or `RIGHT.GMT`, drawn from `Pitcrew Detail` 1.
- Place: in the lane, in front of the player's garage. He stands at the nearest point of the lane, at a quarter of the garage's lateral gap (2.25 m at least), turned towards the garage. The garage in the lane's axis: no agent. Three draws of the game (`game_rand_u`).
- When the player takes the wheel in the lane, he holds the car back (state 1).
- At each second of state 4, he waves (state 2) if no car of the lane arrives within 5.5 s, and holds back again if a car arrives.
- He is hidden at the exit of the lane.

**Ground outline** (`Box Outline`, `sub_4BAE20`, `sub_4BA220`). The key is read in the PLR (16711680, red; −1 switches it off). The outline rests on the box of the car's feelers: half-width + 0.25 m on each side, length + 0.25 m behind the mark, 2.5 cm above the ground. It is seen:
- around the stall in states 1 and 2;
- around a race's grid cell during the reconnaissance, and 30 s after the start of a formation before a standing start, as long as the car is not lined up (`sub_469F00`).

The rendering interface has no lines: each segment is a quad one pixel wide at its distance, turned towards the eye, in the main view only (`outline_draw`).

**A stop that does not start** (22 November 2026, the user's play-test with a closed car, the Howston `ble_01.veh` of SRGrandPrix05: the car stopped in its box, the stop asked, no service). The service's start is the game's (`sub_562FD0`, `spec_placement` §7): the car's point R, the front of its model (`spin_front_z`: for `ble_01` its front bumper, `FWING`, at −2.07 m; the headlight instances' glow quads reach −3.20 m but are not part of that box), at most 1.5 m short of the stall's mark and 5 m past it, 1.5 m across, the heading within acos 0.85, stopped; the outline's front line is the mark. Measured with the test word `pitdrive=B,S,G` (port tool, `main.c`: 3 s after the green the stop is asked and the car is put in the lane B m before its stall's mark and S m to its right, `race_test_pit_place`, then driven in like a driver, steered onto the stall's axis, at most 7 m/s, and stopped with R G m along the stall's axis from the mark, G < 0 short of it; every quarter of a second within 40 m, what `pit_update` reads, `race_test_pit_probe`), Brianza_JR, no AI: `ble_01` served with R stopped 0.08, 1.26 m short and 2.93 m past, not served at 1.52, 1.66 and 2.56 m short; the Panoz (`Esp_CabrioRed`) served at 1.42, not at 1.62; the NSC06 served at 1.49, not at 1.69. The same figures on `main` (ecee18c with only this test word, no animated crew): the rule is not the animated crew's. Standing 1.7 m short (pictures outside the repositories), the outline is out of sight from `ble_01`'s cockpit (under its bonnet) and behind its body from the swingman camera; only the crew, standing ahead of the car's wheels, shows that the car is short. The game's crew waits as well: the driver rolls on and stops again inside the window. Since then the stop's journal says it (port tool, `pit_short_note`): the car standing (0.2 m/s) within 12 m of its stall, the stop asked, outside the window, once per standstill: `pitobj: t=... the car stands at its stall outside the service's window: its point R (the car's front) 1.66 m short of the mark, ...: no service until it stops inside`.

**Autopit** (`spec_aides` §7.4, `spec_annexes_physique` §8.1 and §8.2):
- In state 4, the car within 1 m of its garage place stays held until 0.1 s after the agent's wave. As the animation's length is 0, the car leaves at the first wave.
- At the red exit light, the law δ / a applies on the instance `XPITOUT` and on the light `PitLightOut` (their origins, within 100 m), and the traffic loses its +9 m/s.
- `physics.c` receives these two holds through `PhysAidCtx` (`crew_hold`, `exit_red`, `exit_obj`, `line_dir`).
- Without Autopit, neither the agent nor the light holds the car: it is the Autopit block of `sub_57BE30`.

**Pit menu** (`sub_55EF40`, `sub_55F620`, `sub_55E030`):
- Values in the game's units:
  - fender flare in cm or in inches (in notches with bit 0x80 of `GarageDisplayFlags`);
  - front wing in notches, rear wing in notches (bit 1) or in value;
  - wedge in "turns";
  - radiator in 100 − value % (in notches with bit 2);
  - track bar in cm or in inches;
  - pressures in kPa or in psi;
  - rubbers in value × 0.001 (× 5.71 in imperial);
  - differences "(−n)" and "(+n)".
- Locks of the free settings (`garage_adjust_mask`): the fuel without bit 8, the front wing without bit 0x40, the other setting lines as soon as a fixed setup or a parc fermé holds.
- Tyre options:
  - restricted with bit 1 of `CompoundRestrictions` or without bit 0x10 of the mask;
  - a dry compound is offered only if it is the one the wheel keeps;
  - at the first menu of the qualifying, the warm-up and the race, each wheel keeps the dry compound of the setup for the weekend (the front compound for all the wheels with bit 2);
  - otherwise, all the compounds without a filter.
- The chosen driver is written in 11 characters.

**Service** (`sub_560670`):
- **Smart Pitcrew**: it sets by itself the line of a damaged tyre (wear grip < 0.05, or wheel torn off) to the wheel's compound. The menu stays changed.
- **Tyres**:
  - each line fits its compound **wheel by wheel** (`phys_pit_tyre`);
  - a new tyre takes the pressure of the pressure line of its wheel;
  - with `DamagedTiresOnly`, only the damaged tyres are changed;
  - the concurrent part of the tyres comes 1 s later.
- **Settings**: they are set **on the car** at the start of the service (`phys_pit_value`, `phys_pit_apply`). The garage setup is no longer rewritten; these values drop when the car is prepared again (session menu, reload).
- **Driver**:
  - duration `DriverTime` (the term `sub_5949E0` is taken as zero, meaning not established, without effect on the installation);
  - event `DriverChange` in the results' stream and `<NumDriverChanges>`;
  - AI / player switch according to the new driver's bit in `AI Controls Driver`.
- **End of the service**: **no message**. The game's only sign is the crew's sound, which never plays for lack of an actor. "Go! Go! Go!" was the port's own; the exe's only "GO!" string serves the driver change in network play.
- **A stop that does not start** (22 November 2026, the user's play-test with a closed car, Howston `ble_01`): the service's start is the game's window (`sub_562FD0`, `spec_placement` §7): the car's point R, the front of its model, at most 1.5 m short of the stall's mark and 5 m past it, 1.5 m across, within 5 m, heading 0.85, stopped. Test word `pitdrive=B,S,G` (the stop asked, the car put in the lane B m before its stall and S m across, then driven in like a driver and stopped with R G m from the mark; a `pitdrive:` journal line each step): `ble_01` served at 0.08 and 1.26 m short and 2.93 m past, not at 1.52, 1.66 or 2.56 m short; the Panoz at 1.42, not 1.62; the NSC06 at 1.49, not 1.69. On a closed car the outline's front line is hidden under the bonnet at 1.7 m short, from the cockpit and the swingman camera. The stop's journal now says when the car stands near its stall outside that window (`pit_short_note`: "pitobj: ... the car stands at its stall outside the service's window: its point R (the car's front) 1.66 m short of the mark ..."), once per standstill; a port tool, log only.
- **Jacks**: the own offset of each jack (car +0x2114 + 8j) is written nowhere, so it is 0. The anchor is at the ground + the lift + m g / 4k. The schedule of `spec_ia_suspension` §6 follows the tyre lines applied and ends with the tyres and the preparation (`sub_563220`, +0x2204).
  - Consequence: a car whose body points are higher than 12 cm (AE86, NSC, Hammer) is pulled downwards during the lifts, instead of being lifted. Harness `jacks`: the AE86 goes from 0.071 to 0.044 m.

**Multiple drivers** (`sub_47D9D0`, `sub_47F770`, `sub_4DBF60`):
- The first name is the player's, then `Driver2` to `Driver4` of the VEH. No installed VEH has a `Driver2`.
- `Starting Driver` chooses the starting driver.
- The `DRIVER` line lists the drivers.
- The spinners `APP_SPINBOX_AICONTROLSDRIVER` ("None", "Driver 1", "Drivers 1, 2"…) and `APP_SPINBOX_STARTINGDRIVER` ("Driver %d: <name>") exist in the exe and in the port; no installed page uses them.

**The AI's rain light** (`spec_phares` §3.4): it is forced only after the entry into the lane through the line `XPITIN` (`sub_482890` → `sub_560290`), not at the exit from the garage (`Bot.lane_entry`).

**Season plan**: the rule was ported. The test words `pitstrat=Name=N_-_lap,lap` and `pitwindow=N` show its effect. At Brianza_JR, over 20 laps, with "2 - 4,8", the driver comes in at laps 4 and 8; without a strategy, no stop. No installed event names an installed driver.

**Proofs**:
- Harness: `wall` at the reference; 32 outputs identical to `refs_base`.
- PC smoke (`walldrive simlog`):
  - identical between `workers=0` and `workers=2`;
  - compared with `log_ref_current` (9b06187), it differs from step 240: these are the three draws of the agent's placement when the player takes the wheel;
  - without these three draws, it is identical byte for byte.
- `pittest`: new tyres from the start of the service, front jacks then all four, fuel, duration.
- PC screenshots: the agent in front of the garage, the crew and the "IN" sign at the stall, the red outline.

**Cost**: only the player's crew and agent are drawn: at most 3 instances, 6 draws and 3,977 triangles per frame (line `prof pitcrew:`), the outline in 8 triangles. On PC, 0.003 ms per frame. Under Vita3K (NSCRS profile, Brianza_JR, 14 cars, pittest with the swingman camera), 0.03 to 0.05 ms of CPU per frame, at 56–60 fps. The console's GPU is estimated at 0.13 ms, from the 33 ms per million triangles measured on 14 November. The tests and the holds are constant-time: one walk over the lane's points when the player takes the wheel, one test of the cars once per second. No line of `port.h` is needed: the console keeps the game's rule, `Pitcrew Detail` included.

**Recorded in passing, sent to the cameras' work item** (INVENTAIRE §12, `spec_stands` §8.13 point 5). At the start of the service, for the player without `No AI Control`, the game switches the camera to mode 0x13 (stall on the left, `LeftHandedPits`) or to mode 0x12, then gives back the previous camera 2 s before the end (`sub_562CA0`, `sub_563220`, `sub_439D70`). These two views are not read here. Uncertainties without effect on the installation: the term `sub_5949E0` of the driver change time, and the "stop/go" meaning of the "10 s" crew, which has the same model.

### Language of the game (the game's rule) (16 November 2026, `spec_langue.md`)

The game passes its texts through **a dictionary**: `LanguagesDir` + `LanguagesFile` of `Config.ini` (on this installation `SUPPORT\LANGUAGES\` and `FRENCH.DIC`), replaced by the rFm's `ConfigOverrides` block. The port does the same (`lang.c`, `lang.h`); nothing is copied from the `.dic`, read on the installation.

**Reading** (`lang_load`, landmarks `sub_51EB00`, `sub_51E830`, `sub_51E640`, `sub_51EA10`):
- at startup before the reading of the OSC (`main.c`), then at each mod loaded (`apps.c` `open_mod`, after `rfm_set_current`): the current rFm first, then `Config.ini`; a folder given by a file receives its final `\`; defaults `Support\Languages` **without** a slash (the game does not put one) and `GAME.DIC`;
- file not found: `GAME.DIC` of the same folder, then `<OptionsDir>GAME.DIC`; nothing: empty table, everything in English (an empty file opens and gives an empty table);
- lines of 255 bytes at most in the game's buffer of 512 bytes, set to zero once per reading (a value without a quote goes looking in the leftovers of the previous lines, like the game); cut at the first `//`, then `\n`, then `\r`; first `=`; key from the first `"` before it to the next `"` or to the `=`; text from the first `"` in the 256 bytes after the `=` to the next `"`; spaces, case and bytes kept; empty key, empty text or text equal to the key refused; duplicates kept;
- sort by the `qsort` of the game's C library (Visual C++ 2005: stack of 30, median of three, selection of the maximum below 9 elements), written from its description: **6,000 draws full of duplicates give the exact order of `qsort` of `ucrtbase.dll`** (test outside the repository, `cmp_qsort.py`); it is this order that chooses the text of a duplicated key (46 in `French.dic`);
- the game's binary search, unsigned bytes; absent: the key itself;
- `__OSC_LOCALE_STRING` (no installed `.dic` gives it): `lang_upper` follows the code page of the named locale (1252 or 1250; a name that the port does not know keeps the C rules and says so in the journal); `APP_Button_SeasonPreview` hidden and inactive outside `American` (`nav.c`).

**Where**: `lang_tr(key)` at the very point where the game translates (appendix A of the spec, about 660 calls, including 141 of the absent multiplayer):
- OSC: `Caption1` and `ToolTip` at reading (`menu.c`), never `Caption2` / `Caption3`;
- HUD, MFD and LCD (labels, units, "LAP" / "LAPS", N/A of the LCD, gear "R" / "N"), label of the safety car; the MFD's aids page draws its twelve labels through the dictionary ("Invulnerable" … "Reverse", `sub_51C600`; "Invulnérable:", "Stabilité"… with `FRENCH.DIC`; the port drew them in English until 27 November 2026);
- messages: each piece translated before the composition, like the game ("Speed Limiter:" then "On" / "Off", "Turn On Headlights:" then the key's name, "second(s)", prefixes and reasons of the penalties, "Disqualified: … (-N credits)", "Fined N Credits:", yellow flags, queue instruction, "Time Remaining:"); the removals by substring take the translated text; the disqualification gives its status without reading its text again;
- the 11 aids' switches in the car (F1 to F11 in the stock controller file; `sub_4610D0`, since 27 November 2026): the label ("Traction Control:"…), one space, then the state ("Off", "On", "Low", "Medium", "High", "Upshifts", "Downshifts") or "Disallowed", the label and the state each through the dictionary: "Antipatinage: Faible", "Boite auto.: Monter rapports", "Ligne des puits auto.: Non en fonction" with `FRENCH.DIC` (before, the port wrote both in English);
- the trackside cameras' group (`sub_43B8E0`, since 27 November 2026): "Trackside Camera Group" through the dictionary (70 bytes at most), the messages holding it taken out, then " 1" to " 4" (not looked up) or a space and "CYCLE" through the dictionary; no installed dictionary has these keys, so the text stays English with them;
- the queue's instruction (`sub_467F50`, since 27 November 2026): the messages holding "Stay Behind" and those holding "Stay Behind The Safety Car" (each through the dictionary) taken out once the leader has laps to go, before the flag's and the followed car's checks; the composed text looked up whole once more before it is posted (`004681E5`); with `FRENCH.DIC` the texts shown do not change;
- the qualifying's disqualification past the lap allowance (`spec_seances.md`, `sub_46A5C0` at `0046B3EF`): "N" then "Laps" through the dictionary, the reason looked up whole again by the disqualification ("Disqualification: 13 Tours …" with `FRENCH.DIC`; the port wrote "Laps" in English until 27 November 2026);
- pits: labels of the menu, "Yes" / "No", "Lap(s)", compound, repairs, "sec" of the estimate, "Pit Timer:";
- garage and **written `.svm`**: units composed piece by piece ("N" / "mm", "lbs" / "in", "deg", "kPa"…), "turns", "Detached", "bevel", compound, "(N/A)", "lap(s)", titles of the aero pages, estimates, "Current:", "Default:", "<Factory Defaults>"; folder of the track's setups in the **game's title case** (`Brianza_JR` → `Brianza_Jr`, like the folders of the real `UserData\xfg\Settings`) then translated, and its `.svm` copied under their translated name;
- monitor and pages: session, state and time of the session, `TrackName` in capitals (`lang_upper`), "*LIVE*", "SECTORS", replay time, records, seasons, a car's card, controls page (names of the commands and of the keys, "Reserved Key"), messages of the pages, state of the season (`season.c`), reasons for retirement and "DQ";
- replay: `TrackName` translated then cut at the comma for the file's name, "HOT LAP", "Saving Replay", "Saving Hotlap"; "Screen Saved"; values of the replay at the monitor: "kph" / "mph", "RPM", "Gear:" each on its own;
- monitor: temperatures "%d %s" with "C." / "F." translated (value + 0.5 truncated, `sub_4E03B0`, `sub_4E0450`), wet track "(text of Wet, otherwise of Wet Compound, otherwise Wet)"; odometer of a car's card in km with `Speed Units` KPH, otherwise in rounded miles, unit translated (`sub_4EAA70`); "AM" / "PM" of the start time (`sub_4DAFD0`);
- steward: "Pits Open" and "Pits Open To Lead Lap Vehicles" (same call as "Red Flag Detected", reached by jumps, `00488833`), lucky dog "Lucky dog "name" has free pass to lap the field" in two translated pieces (`sub_486C10`).

**The messages in the car, checked one by one** (27 November 2026, after the user's report on the aids' texts; `spec_langue.md` §6, outside the repository): every message the port shows in a session (the message centre, the MFD, the LCD, the steward's notices) compared with the game's calls of the lookup. Corrected: the 11 aids (`sub_4610D0`), the MFD's aids page (`sub_51C600`), the trackside cameras' group (`sub_43B8E0`), "Laps" of the qualifying's disqualification (`0046B3EF`), the queue's instruction (`sub_467F50`), the learning AI's chat lines left in English (`sub_4316E0`, `sub_423430`). Already as the game: the car's commands of `sub_461870` (limiter, "Force Feedback Reset", seat, mirror, AI control and its countdown, hot swap, pause), bias and boost (`sub_56C040`, `sub_56C1F0`), the limiter's hint, the starter and the launch control (`sub_577170`, `sub_57BE30`), the penalties, fines, warnings and disqualifications (`sub_4673F0`, `sub_467320`, `sub_467030`, `sub_467D60`, `sub_468430`, `sub_468690`), the steward's laps, cuts, blue flag, wrong way and headlights (`sub_46A5C0`, `sub_46B7D0`, `sub_5A6500`), the caution, the formation and the lucky dog (`sub_488180`, `sub_488900`, `sub_48B200`, `sub_464AE0`, `sub_486C10`), the pit messages (`sub_560290`, `sub_562EE0`, `sub_563750`, `sub_560670`), the instant replay's key, the saves of a replay and of a screenshot, the learning's centre messages, the HUD's switches (`sub_4B9B00`), the labels of the cars, the MFD's and the LCD's labels and "… Unavailable" / "… N/A". Left: the box of Escape (observed in English, above); the "Retired" the port posts when the player's car retires in a race (`race_start.c` `take_flag`) has no text in the exe at all (a message of the port, not a matter of language: reported); "Cannot Wave Green Yet", "Red Flag Detected", "Learning mode requires only 1 AI be present and testing" and "Prepping Replay" are never posted by the port. Screenshots before / after in French (the aids' eleven messages and their states, the aids page): outside the repository.

**Translated again at drawing**, recorded in the exe class by class (switch of the constructors `004F01B3`, 827 classes; spec §2.2):
- **text values** (`apps_draw.c`, `draw_value`): the whole text of all the `APP_TextValue_*` and of `APP_Text_RF_ClipInfo` / `ReplayTime` is looked up at each drawing (mark of `sub_508B10`), except the garage's telemetry, the statistics lists and `RF_Status`; the page's message too. `Sunny` of the conditions becomes "Ensoleillé";
- **spinners** (`apps_widgets.c`, `draw_spinner`): the whole value is translated before being measured and drawn (byte +0x34D of the base `sub_509270`), except the 57 garage spinners of `sub_4C0270` (all except the corners FL/FR/RL/RR and SYMMETRIC, whose values are already composed of translated pieces) and those of the seat (`sub_4C4970`): "Complet", "Oui", "Au hasard", "Perso", "Ultra"…;
- **navigation bar** (`main.c`, `menu.c`): each tab under its name written in the OSC, leading spaces included (`"  PLAYER"` → "JOUEUR"), at each drawing (`sub_504850`).

**The port's choice `~Rain Tyre Name`** (25 November 2026, the user's request): the game's dictionaries translate its rain compound's name "Wet Compound" by a phrase (French "Type pour pluie", German "Regenreifen", Italian "Mescola Da Bagnato", Spanish "Compuesto Mojado", Portuguese "Composto de Chuva", Czech "Mokre obuti"; the English files have no entry). With the choice on, the garage and the pit menu show one word of the dictionary's language instead (`common.c` `lang_compound`): the language is the dictionary file's (its name starts with it; `lang.c` gives the name, `lang_set_file`), the word that dictionary's own text for "Raining" where it is a noun (Pluie, Regen, Pioggia, Chuva, Dest, without accents as the Czech file writes it), else the noun (Spanish Lluvia, its "Raining" being Lloviendo; English Rain). Another dictionary keeps its own text; one without an entry for "Wet Compound" is English (Rain). The compound's name in the files does not change (the AI and the weather stops read it). Every other compound, the monitor's wet track text and the `.svm` stay the game's.

**Not translated, like the game**: the rev counter's unit "KPH" / "MPH" (`sub_51C120` copies it from the exe without a dictionary), `Caption2` / `Caption3`, the file names, the learning AI's four chat lines (`sub_4316E0`, `sub_423430`: the exe's English formats, posted through the chat without a lookup; the port looked them up until 27 November 2026). **Observed in English**: the box of Escape ("Exit To Monitor", "Restart Race", "Instant Replay", "Cancel"): the exe looks its lines up (`sub_4BB6D0` gives the key, `004BC261` the lookup into the shared buffer, which `sub_5BDC80` draws), but the user's picture of the real game in French shows them in English; the observation wins ("Commands: where each acts in the car, in the pause, at the monitor and in an instant replay, checked key by key (the game's rule)", point 8). **Texts of an absent module**: the TV overlays (`Broadcast Overlay`: "STARTING" / "GRID", "CLASSIFICATION", "LAPS", "JUMP START PENALTY", time and average speed at the crossing; `sub_51A370`, `sub_51B3F0`, `sub_51BAE0`, `sub_51BD30`, `sub_51E0E0`) go through the dictionary in the game; the module is not ported ("Driving HUD") and its keys are in appendix A of the spec. The multiplayer (141 calls) is absent from the port.

**Fonts** (`ui.c`, `hud.c`): byte *c* is cell *c* − 32 of the sheet, nothing below the space nor beyond the sheet (neither glyph nor width), like `sub_5E2980`. The port's Latin-1 → code page 850 table is removed: the `.dic` are in code page 850 and their accents fall on the game's glyphs.

**Input** (`textinput.c`, `uikeys.c`, `plat_vita.c`): bytes 32 to 252 according to the game's mode (rules of "Interface: what remained open"); a character of a table of the game is given in code page 850 (the standard layout converted), the system's conversion keeps the ANSI byte; the Vita's system box exchanges its text in code page 850. **File names**: the paths of the common code are the game's ANSI bytes (code page 1252); the platform layer converts them to UTF-8 segment by segment when they are not, and gives back the listed names in code page 1252 (`path_to_system`, `name_from_system`, `common.h`; Vita in `plat_vita_fs.c`, PC in `pc_wide` and the listing): a profile "René" gives the folder that the game would make, and an accented name of the installation (`bad-tölz.dds` of RallyWorld) is read under the bytes that its files write. A listed name is compared with the wanted one as Windows' file systems compare names, page 1252's letters without case too (`name_fs_cmp`, "Names with a byte above 126: a stage's texture, a MAS member, a loose file (the game's rule)"). The replay's `fopen` / `gzopen` go through `path_to_system`.

**Harness**: without `lang.c` in its command, `lang_tr` (in `common.c`) returns the key: the outputs stay in English, **32 files identical to `refs_base`** and `wall` at the reference. Check of the French without touching `sim.c` or `build.sh`: the extra arguments of `build.sh` add `lang.c` and a small file outside the repository that loads `LANG_DIC` before `main`; `garagepage` of `GTONE_01.VEH` with `SVM=1` then writes a body **identical byte for byte** to the `tempGarage.svm` written by the real game in French (`UserData\xfg`, 15 November: "0.00 tours  ", "Moyen", "1.00 degrés" in 0x82…), except the fuel's number of laps, "(ND)" for lack of a track.

**Tests**: word `langdic=<file of the game's folder>` (`autotest.txt`) to read a dictionary without `Config.ini` (Vita3K); `lang:` line in the journal (file, entries, bytes, reading time, cost of a lookup); `lang %.1f lookups/frame` at the end of the `prof:` line.

**Cost** (`French.dic`, 1,574 entries; `lang:` line and end of the `prof:` line):
- PC (rfpc, release version): 57,627 bytes of texts and 25,184 of table (entries of 16 bytes), reading 0.7 to 1.0 ms, 0.06 to 0.08 µs per lookup; about 12 lookups per frame in the race, 7 in the menus;
- Vita3K (same file by `langdic=`, Brianza_JR, 28 cars): 57,627 + 12,592 bytes (entries of 8 bytes), **70 KB kept**; peak during the reading: the whole file (178 KB) and the work area, given back at once; reading 20 ms at startup and at each mod loaded (without a dictionary, the attempts to open cost 30 to 35 ms under the emulator); 0.19 µs per lookup; 5 lookups per frame in the race (14.7 on the start's window), that is about 1 µs per frame, less than 0.01 % of a frame of 16.7 ms;
- nothing that the console cannot hold: **no line of `port.h`**. Measured under Vita3K, not on the console; even ten times slower, the lookup would stay below 0.1 % of a frame.

**Proofs**: harness `wall` at the reference and 32 files identical to `refs_base` (without `lang.c`, `sim.c` unchanged); PC smoke (`walldrive simlog`, 20,000 steps, same reference `UserData`) identical byte for byte to that of rfvita main; screenshots in French on PC (menus, conditions, settings, garage, HUD, LCD) and under Vita3K (HUD).

**Installation on the Vita**: also copy `Config.ini` and `Support\Languages\` (§4); without them, the game like the port stays in English.

**On the PC** (27 November 2026): the launcher's row "Language of the game" lists the dictionaries of an Open-rFactor copy's `LanguagesDir` and writes `LanguagesFile` in the copy's `Config.ini` (PC manual, "Installer and launcher"); a game never started has no `Config.ini`, and the one it writes at its first start names `GAME.DIC`, which no installation holds: English (`spec_pc_video` §1.9); an Open-rFactor copy gets that file.

### Driving HUD (November 2026, `spec_hud.md`)

Behaviour note: `docs/specs/spec_hud.md` (landmarks `sub_519AE0`, `sub_517930`, `sub_51AFC0`, `sub_51C120`, `sub_51C600`, `sub_51B690`, `sub_519290`, `sub_4B5960`, `sub_4B9E70`). Code: `hud.c` (drawing, MFD commands, messages), `race.c` (pit menu, `race_hud`, messages), `main.c` (`drive_frame`: commands, long press, camera).

**Resources, as the game finds them.** The HUD is read again at each entry into a session (`race_load` then `hud_load`). `RFHUD.MAS`: the game's root, then the track's folder, then `VehiclesDir` (`Config.ini [COMPONENTS]`, default `GameData\Vehicles\`); the first that opens wins. A texture is first searched for **loose** in these folders, then in the MAS: a loose `HUDTEXTURE.TGA` replaces the MAS's. The font `RFACTORFTHUD` comes from `<VehiclesDir>rfhud.mas`; the icons are glyphs of `FTINGAME01` (`UIfont.mas`). An `rFHUD.mas` in a car's folder is never read (by the game either). A mod changes the HUD by replacing `GameData\Vehicles\rFHUD.mas` or by putting an `RFHUD.MAS` at the root; the game also allows a HUD per series with `ConfigOverrides VehiclesDir=` in the rFm, read by the port since 12 November. ISI fonts read like the game (marker colours of the second-to-last row, cells, widths, glyphs from the space, code page 850).

**Area and scale.** Positions in fractions of the HUD area. Screen 960×544 (16:9): full screen if `Config.ini WidescreenUI=1` (default, and the case without Config.ini), otherwise a centred 4:3 area of 725 px (x 117). Text to scale (Wz/1024, Hz/768). **The PLR key `Widescreen Overlays` is read nowhere in the exe**: the port ignores it too.

**Visibility.** `HUD` is a mask (1 bar, 2 rev counter, 4 MFD; the menu's option writes 0 or 7 and sets `HUD Race Stats`, `HUD Tachometer`, `HUD MFD`). Camera: nosecam, TV cockpit, swingman always; cockpit if `Allow HUD in cockpit`; onboard and track if `Any Camera HUD`. Icons, messages and Automap do not depend on the camera. No HUD at the monitor.

**Elements** (backgrounds of the atlas `HUDTEXTURE.TGA` tinted `0xC0202020`, dark yellow labels, yellow values):
- stats bar: `POS:` p/n, `LAPS:` n/total (`LAP:` and +1 with `Show Extra Lap`);
- rev counter: dial of the atlas, needle `NEEDLE.TGA` from 225° to 15° (full scale taken at the **limit revs**, doubtful), gear in red, speed (`Speed Units`), fuel "litres/laps" in green;
- MFD, seven pages: 0 Standard (`CURRENT`, `SECTOR n`, `SELF SPLIT`, `BEST SPLIT` and the name of the reference; in a race the driver ahead / behind with gaps, `BEST LAP`), 1 Standings (5 lines, `Standings Func`), 2 Pits, 3 Vehicle status (`FUEL`, `PIT:` next planned stop, tyre temperatures, damage picture `DAMAGE_00..12` tinted per zone, tyre temperature bands), 4 Aids (12 icons of the atlas tinted per level, read in the PLR's keys: the traction control is `Throttle Control` (0..3) and the automatic gearbox `Shift Mode` (0..3); before 12 November in the evening, the port read `Traction Control`, which is a sound volume (1.75: icon on), and `Auto Shifting`, a key that does not exist; the effective levels, capped and coupled, are hooked up since "Phase 1: driving aids", `phys_aid_level`), 5 Info (`RPM`, `WATER`, `OIL`, `BRAKES`), 6 Race (`CLOCK` from `<Session>Start` of the GDB, `LEADER`, `LDR LAPS`, `TIME LEFT` / `RACE TIME` / `TEST TIME`);
- FTINGAME01 icons at the top left (`Display Icons`): blue, black, stop/go due, drive-through due, white (`One Lap To Go Warning` bit 2; like `sub_4B8D70`: last lap started less than 100 m ago, or line within 100 m in the second-to-last lap; before 12 November in the evening, the port also switched it on in the last 100 metres of the last lap), chequered, pits closed, yellow; with 2: low fuel (< 5 % of the tank, assumed threshold), stop request;
- message centre: 4 lines of 5 s in the blue box of the atlas, filtered by `Message Center Detail` (all the messages of `race.c` go through it, level 3); "One Lap To Go" (bit 1 of `One Lap To Go Warning`);
- Automap: progress line of the lap with a numbered circle per car (rFactor 1 has no 2D map); position = shifted distance / `lap_length` of the AIW, **clamped** to [0; 1] (`sub_4B9E70` reads the standings distance, which comes to the same; see "Standings"): a car on a cell before the line is at the start of the line until it crosses it. The safety car (glyph 91, grey `0x909090`, yellow when watched) is shown while it is out (`hud.c`, since "HUD and cockpit: work item 5, from the exe"); the game leaves a retired car there only 5 s (the port shows only the cars still racing).

**Commands** (controller file, added to the menu's list of controls): `Display Mode` (next page, filter `LCD Display Modes`), `Toggle HUD Stats Bar`, `Toggle HUD Tachometer`, `Cycle HUD MFDs` (show / hide the MFD), the seven direct pages (same key twice: the MFD closes; "Vehicle Status" opens the aids page and "Driving Aids" the status page, like the game), `Pit Menu Up/Down/Inc/Dec` (page 2: menu; pages 0 and 1: Dec toggles `Realtime Splits`; page 1: Up/Down scroll, Inc cycles `Standings Func`). The keys changed while driving are kept in `rfvita_options.ini`.

**Pit menu (page 2).** The game's 28 lines in its order, each visible according to `[PITMENU]` of the HDV: STOP/GO (`Yes/No (N Laps)` or `N/A`), FUEL (notches of `FuelRange`, offered at the notch of `Pitstop1`, then `Pitstop2`, `Pitstop3` after each stop; "+" and quantity to add with `Relative Fuel Strategy`; `/laps` from the setup's estimate), tyre lines (compound or `No Change`, choices kept from one stop to the next), fender flares, wings, driver, wedge, radiator, track bar, pressures, springs, DAMAGE (`N/A`, then `Repair Body` / `Repair All` according to the damage). Up/Down wrap around skipping the lines with a single option, Inc/Dec wrap or stop like the game; pale yellow frame around the chosen line, scrolling. Stop request: "Pitstop Requested" / "Pitstop Unrequested" (ignored in the lane), "Crew Is Ready For Pitstop", silent cancellation. Entry into the lane: service even without a request, "Entered Closed Pitlane (Cannot Make Pitstop)" or "Pit Speed Limit: N kph". The crew waits 3 s after the last key of the menu when page 2 is shown. During the stop: "<items>, Pit Timer: x.x" (`Pitstop Description`). Fuel: no removal in qualifying / race ("Fuel cannot be removed during qualifying or race"), a target below the tank set at once in the other sessions; a target above it flows in at `FuelTime[0]` L/s in every session (since 22 November 2026; before, the port set it at once outside a qualifying and a race). `Smart Pitcrew`: rule of the stop/go with the service. `Automatic Pit Menu` (default 4): page 2, and MFD opened at the request or at the entry, closed again at the exit if it had been forced. `Race Stint Offset`: shifts the planned laps of the `PIT:` line. The AI is not touched (only its sector times are noted for `BEST SPLIT`).

Seen in Vita3K at Brianza_JR (word `hudtest` of `autotest.txt`, 12 November, screenshots of the window): the seven pages, the stats bar, the rev counter (needle, gear in the dial's box), the Automap, the message box ("Pitstop Requested", "Crew Is Ready For Pitstop"), the pit page (selection, `FL PRESS: 166 (+1)`, `DAMAGE: Repair All` after a hit), the damage picture (front zones red, front wing blinking, tyre bands magenta at 65-71 °C), the standings and the Standard page in a race (gap ahead, car behind). Not seen on the screen: real long press on the d-pad (tested by the word `hudtest`, which sends the same page change), full stop at the pit with the new menu, flag icons.

**Doubtful / not done**: closed by "HUD and cockpit: work item 5" below (full scale, colour of the gear, damage per zone, side of the bars, TV overlays, overheating icon, "Unavailable" pages, gaps); the stop timer is replaced in place like the game (key per level of the message centre, `sub_4B5960`); labels of the cars: done (6986661).
- colour of the gear: red according to a test of the game that is always true in practice; damage zones: the game has its own level per zone, the port classifies the deformations of the impacts (touched, then red beyond 5 cm, the port's threshold); wear bars: 29 px × the remaining band (green > 0.8, yellow > 0.5, red), the side on which the bar shortens is not known (the port keeps the bottom);

### HUD and cockpit: work item 5, from the exe (16 November 2026, `spec_hud.md` §14, `spec_aiguilles.md` §10, `spec_lcd_tableau.md` §11, `spec_classement.md` §8)

**What the game does, and what the port does since** (`hud.c`, `cockpit.c`, `race.c`, accessors in `physics.c` and `ai.c`):
- **Watched car.** The HUD and the instruments read the car that the cameras follow (`race_follow_ai`), at the monitor as while driving; before, while driving, always the player's. Stats bar, rev counter (revs, gear, speed), pages 0, 1, 6 of this car; "litres/laps" only for the player's.
- **"Unavailable" pages.** Pages 2 to 5: "Pit Menu / Vehicle Status / Driving Aids / Extra Info Unavailable" (dictionary) for the player's car with the ignition off, or for an AI (the player's car under Toggle AI Control included) outside pages 0 and 6; the game's position (0.882; 0.796, page 5 0.866). The LCD follows the same rule ("N/A").
- **Rev counter.** Full scale = limit revs at the factory notch (`ENGINE.RevLimit`, factory value); gear red above the upshift point `UpshiftAlgorithm` (`phys_upshift_rpm`), yellow otherwise; speed and fuel rounded to nearest, even on a tie.
- **Icons.** Overheating 130 (the player's oil above H₀ + 3·H₁ with `Failure Rate` ≠ 0), low fuel 98 (< 0.05 × `Fuel Consumption Multiplier` of the tank: 5 % only at multiplier 1), yellow 92 according to `sub_4B60D0` (in the queue: on while pending or with the safety car present), request 140 (never 141).
- **LEDs.** `LEDSL` on the overheating, `LEDLF` on the low fuel (multiplier), `LEDFR` blinking when disqualified / on with a stop/go or a drive-through due, `LEDFY` like the icon, `LEDPSR` never; rev LEDs of the watched car (its limit revs and `RevLimitLogic`) with even rounding; **running lights** (one LED out of four, one notch per third of a second) as long as the player's launch control is not cut (`phys_launch_state`).
- **Needles and faces.** Peak with one frame of delay, start at the beginning of the scale, updated only if the top of the scale is above 0; quad of the peak at the needle's size. Faces: name with extension compared whole, without extension against the names loaded without theirs; defaults with `.TGA`; fallbacks `TACH_01.TGA`, `TACH_COCKPIT.TGA`, `FUEL_COCKPIT.TGA` after the given `Background` too, the best name winning whatever the order of the materials (handles by rank); only a **render target** texture (bit 0x2); hooked up even with `max` at 0.
- **Automap.** The game's colours by priority (player, watched `0x6040FF`, car to follow `0xE0E060` in the queue or in rolling formation, leader, safety car `0x909090` glyph 91, others); placement of the glyph in scale units 0.7 like the game. The "5 s" rule targets the remote cars (offline: none).
- **Damage picture.** Composed like `HUDDAMAGEBKGD`: `DAMAGE_13` with the tyres, then the 13 tinted layers, colour and alpha blended; placed once with `0xC0FFFFFF` on the HUD, in white in the LCD (a single element). Dent severity of 8 places (`sub_58FB40`: eighth of a turn, 0.35 m), brought back to 1 by a repair; engine: overheating 1, broken 2 (blinking without smoke). Tyres: three zones (`PhysProbe.tread_zone`), bands of 5 × 19, wear bar that keeps its **top**. Composed on the CPU only where the state changes (tyre bands), written into one of three textures.
- **Gaps.** `race_hud_gap` (`sub_4B8A60`): same lap, reference time of the AIW (`ai_track_here`); `Realtime Splits` = 0, crossings at the last point passed (start and intermediates of the last two laps of each car); laps of gap otherwise. The GAP column of the monitor keeps the port's estimate.
- **TV overlays.** The game's channel of modules (priorities, 0.5 s, `Broadcast Overlay`, game mode) for 12 (every 5 laps of the watched car), 18 (standings: every 5 laps of the leader, and at the winner's flag) and 16 (banner). **The game does not show them**: positions 1024 × 768 taken as fractions of the target (`sub_517590` → `sub_5E4330`), background of zero height. The port draws nothing and keeps the effect of the standings (takeover by the AI, cameras on the leader), now only if the module is posted.
- **Limiter.** With Autopit in the lane, the limiter switches on; outside the lane, it switches off only on a car without a limiter (corrected on 23 November 2026: with Autopit it switches off out of the lane on any car, "Commands: the pit speed limiter, available or not (the game's rule)"). Once in the launch, if no Speed Limiter key has been pressed: "Turn off speed limiter: <key>" or "Your speed limiter is on but you haven't assigned a control to turn it off".
- **Garage.** Recorded temperatures: the three zones; unit "C." / "F." written as it is (`sub_5B6C80`); with `Horizontal Tire Temps` = 0, one line per zone (2 to 0), the unit "C." at the head of the FR wheel.
- **LCD.** Hooked up even without a font (no text, pictures drawn).

**Not ported, with the reason:**
- **Water pressure**: computed by the game, read by nothing (no HUD, dial or plug-in): nothing to show.
- ~~**Animated LCD of an AI of another model**~~: done on 16 November 2026, evening, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".
- ~~Uncertainties left to a screenshot of the real game~~: settled in the exe on 16 November 2026, evening (`spec_hud` §15, `spec_lcd_tableau` §12): target of the damage in the back buffer's format (A8R8G8B8: the port conforms), frame of the LCD (0, 0, 0, 0) written without blending (ported), direction of the offset in the lane (byte of `sub_41ACB0`, ported for all the cars), see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".

**Checks** (16 November 2026, on main 5db9ae4): harness `wall` at the reference (0.186 m, 8 impacts, engine dead 0, −221.35, wall −251.4), 32 outputs identical to `refs_base`; step E: `phys_ai_ahead` without a write; PC (copy of rfpc 751b56d, Headless, sound at 2 %) `race drive log track=Brianza_JR walldrive simlog steps=1 nopad`: `simlog` identical between `workers=0` and `workers=2` and to `log_ref_current` (5db9ae4), 3,320 lines; PC screenshots (`hudtest lcdtest opponents=12`, rTrainer): page 3 with the composed picture on the HUD and in the LCD, tyres with bars held by the top, Automap with the safety car, LCD off with the ignition off; Vita3K (rTrainer, 12 opponents, `hudtest lcdtest`): `hud` 0.195 ms per frame on average, 0.58 at most (the picture composed whole), no line of `port.h` needed. PC and VPK without a warning.
### Menus: navigation (13 November 2026, `spec_menus_avant_piste.md` §1, §2 and §8.2–8.3; `spec_menus_seance_options.md` §1 and §11 C1–C2, C12)

The base common to all the pages: reading of the OSC (`menu.c`), stack of the pages, game mode and state of the widgets (`nav.c`), text input (`textinput.c`), loop of the menus (`main.c`). The pages themselves (lists, career buttons, profiles, monitor, controls) hook into it without touching `main.c`.

**What the OSC gives** (`menu.c`, `menu.h`):
- `Gizmo.actions[]`: the `Actions` block **in its order**: `Do_Page`, `Run_Code`, `Do_Last_Page` (one entry per return: two entries go back up two pages), `SimulateClick` (name of the gizmo pressed on the page that has just opened). The codes `SOUND - …` and the `Select Menu One/Two/Three` of the navigation bar (`Gizmo.branch`) are not in it. Two actions at most in `UI.OSC`. `gizmo_action(g, type)` gives the first of a type.
- `Page.enter_target` (`EnterTarget`, name of the button pressed by Enter), `Page.modal` and `Layer.modal` (`Layer="Modal"`: the POPUPS layer), `menu_named_gizmo(page, name)`.
- **Origin of the pages**: `menu_load` adds the page's `Pos-w-h` (x, y) to the positions of its gizmos. `Gizmo.x`, `Gizmo.y` are therefore positions on the screen (800×600 space) for all the readers (drawing, click, hover, lists, `apps.c`, `garage.c`). The dialogs at (188, 277) place their veil `static_popup_overlay` at (−188, −277), so at (0, 0), and their text at the centre. The full-page pages (0, 0) do not change. Confidence **M** (the exe's loader has not been read; all the pages of the layer confirm it).

**Stack of the pages** (`nav.h`): the current page and the history of the pages one comes from (32 at most, the oldest drops).
- `nav_open(name)` = `Do_Page`: a page already in the history **unwinds** it down to itself (Back buttons, tabs towards a page seen, `MAIN MENU`), another page is **pushed**; the current page changes nothing; an absent page does nothing (line `nav: no page "…"` in `log.txt`, no more text in the status line: `PROFILE_RACING_SERIES_FILTERS`, `SELECT SEASON`).
- `nav_back(n)` = `Do_Last_Page`; `nav_root()` empties the history. The loop calls `nav_root` **at each entry into or exit from a session** (loading of a circuit or of a replay, LEAVE TRACK, "Check, then goto Main", delayed action): Circle never goes back to the other side of a session.
- `nav_page()`, `nav_layer()`, `nav_is(name)`, `nav_depth()`, `nav_under(&layer)` (the last non-modal page of the history, drawn under a dialog).

**Dialogs**: a page of a modal layer is drawn **on top of** `nav_under`: the page of origin, its layer and its navigation bar, without hover; then the dialog's surface at its origin (`BlankButton0000.bmp` 424×46) and its gizmos. Only the dialog takes the presses; under it, the monitor's camera buttons are drawn but inert and Triangle does not change the camera. `CHAMPIONSHIP START NEW SEASON WANING` (origin (0, 0), surface `bk_main.bmp` at 424×46, like its `Pos-w-h`) follows the same rule.

**A press** (Cross or touch, `main.c`):
1. The gizmo under the cursor (the last drawn first, the page before its layer), among those whose class takes a press: a `GENERIC_STATIC_PICTURE` never, even with `Actions` (the "SETTINGS" tab art copied with a `Do_Page=SELECTCIRCUITPAGE` on 19 pages; session spec §5.4, **M**); a `GENERIC_BOUNCER` over the whole page whatever its position ("click anywhere"; its zones of 796×595 are placed haphazardly in the OSC, **M**).
2. Its state (`nav_widget_state`): hidden, it does not exist; greyed, it takes the press and does nothing.
3. Gizmo of a page (`apps_owns`): `apps_click` returns 0 (not on an active part: the gizmo underneath tries), 1 (the OSC's actions follow) or −1 (they are skipped). Button of the bar: unfolds the branch.
4. Otherwise the class's action (`class_click`): EXIT (`APP_BUTTON_EXITGAME`, `sub_4DDB30`) quits the game when the current page is its own `Do_Page` target (EXIT GAME, the credits); MONITOR (`BasicControlNav`) opens the monitor with a session and returns −1; LEAVE TRACK leaves the session; an entry box opens the keyboard; any other button goes through `apps_button(kind)`, which returns **0** (the OSC's actions follow) or **−1** (skipped: the handler refused, or opened another page itself through `nav_open`).
5. The OSC's actions in order (`run_actions`). `SimulateClick` presses the named gizmo of the new page (after `apps_page_shown` has seen the page: proposed name of the garage…).

**Keys of the Vita** (equivalents of the PC's keyboard and mouse, irrelevant on the console):

| Key | Menus |
|---|---|
| Cross, touch | click |
| Circle | Escape of the interface: `Do_Last_Page` (previous page, the dialog closes as by its Cancel / Back / No); **never unloads the session**; on the first page of the history, folds the navigation bar |
| Start | the EXIT button: "Check, then exit game" opens EXIT GAME (with a session: the confirmation, then the session is left); on EXIT GAME, Start quits the game like EXIT. In the car, Start is the game's Escape: the exit menu according to Exit Confirmation (see "Menus: session, results and leaving the car") |
| Triangle | next camera at the monitor (addition of the port), not under a dialog |

**States of the widgets**: `nav_widget_state(g)` returns `WIDGET_SHOWN`, `WIDGET_DISABLED` or `WIDGET_HIDDEN`, each frame, for each gizmo drawn or pressed (the update method of the game's classes, session spec §1.1). It combines:
- the port's rule: `Gizmo.port_hidden` (set by `nav_init`) hides the classes of the chat and of the video export (`APP_SELBOX_MULTIPLAYERCHAT`, `TEXTINPUT_MULTI_CHATINPUT`, `APP_TOGGLEAUTOSCROLLCHATBOX`, the classes of the IRC lobby and of the Quick Chat, `APP_BUTTON_RF_EXPORT`, `APP_RF_FPS/RESOULTION/QUALITY_SPINBOX`), the buttons whose `Do_Page` leads to a network page (a page that carries a class of the IRC lobby or of the Quick Chat: LOBBY CHAT, Quick Chat) and the other tabs of their group (generic buttons of the same row and the same attribute: CHAT next to LOBBY CHAT); Boot, Add AI, Restart Race and Restart Weekend stay (active in single player in the game, ported: see "Menus: session, results and leaving the car");
- `garage_visible(kind)` (0 hides: Accept of the garage save as long as the name is empty, `sub_4C2E20`);
- **`apps_widget_state(g)`** (`apps.c`): **the entry point of the page handlers**. Add one line per button, for example `if (str_eq(k, "APP_BUTTON_CAREER_BUYVEHICLE")) return purchase_possible ? WIDGET_SHOWN : WIDGET_DISABLED;`. Already: PLAY REPLAY, Delete and Rename hidden without a replay file (`sub_4D8880`, `sub_4C1A80`), Accept of RENAME REPLAY hidden without a file or without a name (`sub_4C3270`).
- Drawing of a greyed button: the **fifth frame** of its attribute (the pictures `…0400` of `UIbttn.mas` are the dark version of `b_accept` and `b_side_buttons`, empty for `b_tab`), its text in the attribute's fourth font. A hidden widget is neither drawn nor pressed (session spec §12.15: the rendering of a masked button is assumed empty). The lists, spinners and sliders are not greyed by the base.
- Captions: a text or button gizmo always draws its `Caption1` (except a picture or scene name). The port hid them when the letters of the caption appeared in the name of the button's picture ("Accept" on `b_accept0000.tga`, "EXIT" on `b_exit`, "RACE" on `b_race`); none of these pictures carries text: the dialogs' Accept and EXIT have got their caption back.

**Text input** (`textinput.h`): each `TEXTINPUT_*` entry box keeps its text under its class name. A press on the entry box (or the `SimulateClick` of the button that opens its page) opens the **Vita's system keyboard** (`sceImeDialog`, basic Latin, updated by `vglSwapBuffers(GL_TRUE)`: `glview_common_dialog`); the menu stays drawn underneath and the pad is left to it. Validated by Enter, the text replaces the entry box's and the page presses its `EnterTarget` (the PC's Enter key in an entry box); closed otherwise, nothing changes. Fallback: if the dialog does not open, or with the word `noime` in `vita3k.txt` or `autotest.txt`, the port draws its own keyboard (13 columns A–Z, a–z, 0–9 `- _ .`, SPACE, DEL, CANCEL, ENTER; d-pad and Cross or touch, Square deletes, Triangle space, Start = Enter, Circle cancels). The filter and the modes of the game (bytes 32 to 252, code page 850; "Interface: what remained open", "Language of the game (the game's rule)"); the system box gives back its text in code page 850. For a handler: `textinput_text(kind)` reads, `textinput_set(kind, text)` proposes (in `apps_page_shown`), the entry box draws itself (frame of the attribute, text in the rectangle of the first two `Offset_Pair`, cursor `_` during the input).

Hooked up: garage save (the proposed name stays that of the current setup, otherwise "Setup1", ←/→ still change its number; an existing name opens `GARAGE_SAVE_FILE_OVERWRITE_CONFIRMATION` and returns −1, its Accept writes, session spec §4.3) and renaming of a replay (session spec §5.3: Rename resets the overwrite flag, Accept renames the chosen file to `<name>.Vcr` in `ReplayDir`, a name taken opens `REPLAY OVERWRITE CONFIRM` and returns −1, Yes deletes the other file then renames and goes back up two pages, No one; the entry box starts empty). `NAME CONTROLLER` (Ok, Cancel through `Do_Last_Page`) and `PROFILE ADD` (Back, Accept and `EnterTarget`) take input and navigate; `AddController`: see "Menus: commands, presets, garage, replay"; the creation of the profile (Accept of PROFILE ADD, its `EnterTarget`): see "Menus before the track".

**Game modes** (`nav_game_mode`, `nav_set_game_mode`, `GAME_MODE_*`): numbers of the exe, 1 Practice, 2 Quick Race, 3 Grand Prix, 4 Championship, 5 Multiplayer, 6 Replay. Readers: `build_weekend` (test day in mode 1; Quick Race, which no button of the OSC opens, runs like a weekend), `apps.c` (filter and number of opponents of the championship, boxes Run Practice1 / Qualify / Warmup active in Grand Prix only), the codes of §1.3. Leaving a replay session puts back mode 1 (session spec §5.4).

**`Run_Code` codes** (`run_code`, `main.c`): "Check, then goto practice / quickrace / grandprix" (modes 1 / 2 / 3, SELECTCIRCUITPAGE; same mode with a session: the monitor; other mode: confirmation and delayed action), "… championship" (mode 4, `CAREER_PAGE_ONE` if the career has a current season (`apps_season_current`), otherwise `CAREER_SEASON_SELECT`; **nothing** with a session), "… replay", "… exit game" (EXIT GAME, confirmation with a session), "… goto Main", "Run delayed Action" (6, 7, 8, 13, 14, 15), "Reset Main Nav Menu", "Toggle Credits" (`nav_credits_toggles`, for the credits page), Multi Filter add / remove / invert all, multiplayer (message). Another code is noted once in `log.txt` (`nav: code not run "…"`) instead of being shown in the status line.

**For the pages' agents**:
- grey or hide a button: `apps_widget_state`;
- refuse an action or open another page instead of the OSC's: `nav_open("…")` in `apps_button` (or `apps_click`) then `return -1`;
- read or propose the text of an entry box: `textinput_text` / `textinput_set`;
- know the mode: `nav_game_mode()` (or `g_game_mode` in `apps.c`, updated at each frame);
- never test a page name when a key of the OSC says the same thing (`EnterTarget`, `Do_Page` of the button, `Layer="Modal"`).

**Test words** (`autotest.txt`, they stay in the menu): `page=A,B` opens these pages one after the other (`+` for a space: `page=REPLAY+MINIMIZED,DELETE+REPLAY` shows the dialog on its page); `navtest` walks through the base, one step every 1.5 s, with a line `navtest N (…): page … depth … modal … under … mode … box … keyboard …` per step (Start, Circle, NO_OPPONENTS and its bouncer, the confirmation and its Cancel, DELETE REPLAY, RENAME REPLAY and its keyboard, PROFILE ADD: "AB" typed then the keyboard cancelled, then the profile's name in capitals and Enter → `EnterTarget` → "Profile already exists", PROFILE EXISTS PAGE, RACE SEASON); with `noime` (the system dialog cannot be driven). Nothing is written: Rename and Delete are cancelled, the name taken creates nothing (since the creation of the profiles, "Menus before the track").

**Differences and uncertainties**:
- origin `Pos-w-h` (**M**), full-page `GENERIC_BOUNCER` (**M**), fixed pictures not clickable (**M**); the meaning of the bouncer's "Caption1" (2, 99999: a delay?) is not read;
- the stack: the game goes back "to the previous page"; unwinding the history towards a page already seen and emptying it at the changes of session are port choices (Circle is an addition of the port);
- Start quits on EXIT GAME (the EXIT button does it; Start does not exist on PC);
- group of network tabs (CHAT hidden with LOBBY CHAT): the port's rule;
- font of the greyed button (fourth): deduced from the order of the frames, not seen in the game;
- Enter of the system keyboard = `EnterTarget`: the equivalent of the Enter key in an entry box;
- the proposed name of the garage comes back when one returns to the dialog by Circle from the overwrite question;
- `CHAMPIONSHIP START NEW SEASON WANING`: its surface `bk_main.bmp` is placed in its rectangle `Pos-w-h` (0, 0, 424, 46), a band of the background at the top left under the veil; drawn at its size, it would hide the page of origin. Literal reading kept, to compare with the game on PC;
- two dialogs in a row (input then overwrite question): the second is drawn on the last non-modal page, not on the first dialog;
- the buttons' captions stay left-aligned (the port's default alignment, outside this work).

**Checked in Vita3K** (13 November, screenshots of the window): `navtest noime` (29 steps, all conforming: EXIT GAME by Start and back by Circle, NO_OPPONENTS on SELECTCIRCUITPAGE and its bouncer, the confirmation and Cancel, mode 1 / 6 / 4, PLAY REPLAY, Delete and Rename hidden without a replay file, PROFILE ADD on BASICPROFILEPAGE, the port's keyboard, "AB" then Enter → PROFILE ADD PAGE 2, returns by Circle, RACE SEASON → CAREER_SEASON_SELECT); Vita3K's system keyboard (its input window and "Submit") on PROFILE ADD: text typed, Enter → `EnterTarget` → PROFILE ADD PAGE 2; in a session (Orchard Lake Oval, NSCRS by `rfm=`): chat and tabs CHAT / LOBBY CHAT hidden at the monitor, Circle without effect on the monitor, Save of the garage → dialog on the settings page and keyboard with the proposed name, Accept on an existing file → "Overwrite File?" (no file written), Cancel, Start → confirmation on the garage, Circle closes it, LEAVE TRACK → MAIN MENU; EXIT → credits, EXIT on the credits quits; NAME CONTROLLER, RENAME REPLAY (Accept hidden without a file or a name) and R_FACTOR_DELETE_PROFILE ("Delete Player?" at (390, 301)) centred on their page.

### Menus: commands, presets, garage, replay (13 November 2026, `spec_menus_seance_options.md` §4 to §7, §10.4, §10.5, §11 C5 to C8, C13)

On the navigation base above. Code: `controls.c` (commands, waiting for an input, presets), `settings.c` (presets of BASIC PAGE), `apps.c` (lists, buttons, states), `garage.c`, `replay.c`, `main.c` (Select, writing notice, test words).

**Commands** (`controls.c`):
- **List**: the 133 commands of the game's controller file, in its order (that of the player's `Controller.ini`), **the 11 aids included** since 14 November 2026 (the user's decision: "just like the real game, only without a default binding") and **under the names the game shows** ("Throttle", "Clutch", "LCD Mode"…, see "Commands: the game's 133 commands, Pause and Time Acceleration"). 133 rows "name, binding" (columns `Caption2` "10 200"), in the menu's page (`APP_UNIQUE_SELBOX_CONTROLCONFIGLIST`) as in the session's (`APP_UNIGUE_SELBOX_CONTROLCONFIGLISTRT`). The commands the port does not serve yet (gears 1 to 7, free cameras, seat, bias…) stay in the list, without a default key; a key given to them is kept in the file and read with the game's mode, its effect comes with their batch. Before 14 November: 122 rows, without the aids.
- **File** `UserData/Controller/PS Vita.ini`: the game's `[ Input ]` section, one line `Control - <name>="(d, c)"` per command, `(1, c)` for the pad (1 to 8: half-axes of the sticks, 32 + n: button n); an unbound command is written `(0, 89)` as in the game (the old `(0, 0)` are still read). Any other pair read (a PC key, another device) is kept and written back as it is. The 133 commands are read at each frame (`controls_read`), an unbound command reads nothing.
- **Waiting for an input** (`POPUP_CONTROL_SET`, `sub_4D7150`): a press (Cross or touch) on a row opens the dialog "Press key or controller (START to skip) - <command>"; the d-pad only moves the selection. Then:
  - Start, the PC's Escape: the wait stops, the binding does not change;
  - a bit the system keeps (PS, volume, power, headphone jack): second line "Reserved Key", the wait goes on;
  - a button or a half-axis (pushed beyond 0.7 **after** the start of the wait) already bound to another command: "<input> is currently used for <command>. Press Cross to confirm."; Cross, the PC's Enter, confirms (both commands keep the input), any other input restarts the wait;
  - otherwise the input becomes the binding.
  The dialog then closes (`Do_Last_Page`); a changed binding writes the file and sets CONTROLS (`Basic Controls`) back to Custom.
- **Presets**: PRESETS (`APP_DROPDOWNSPINBOX_CONTROLLERFILE`) lists, ignoring case, the `*.ini` of `UserData/Controller` written in the port's format, that is bindings **without a `[ Joystick ]` section** (the game always writes its own): the PC's files (keyboards, wheels, DirectInput codes) are not offered, "PS Vita" is. Read again at each opening of a page that carries the spinner.
  - **Load** (`APP_BUTTON_LOADCONTROLLER`, `sub_4C31D0`): the file shown becomes the current bindings (written to `PS Vita.ini`), CONTROLS goes back to Custom. The button has no OSC action: `apps_click` takes it (a button with neither action nor handler takes no press).
  - **Save** → `NAME CONTROLLER`: Ok (`APP_BUTTON_ADDCONTROLLER`, `sub_4CEEB0`) is hidden as long as the name is empty (`sub_4C15A0`); it writes `<name>.ini` if it does not exist (returns 0: `Do_Last_Page`, PRESETS shows the new file); otherwise "Controller file already exists" in the message line and the dialog stays (returns −1: the game's `CONTROLLER EXISTS PAGE` is not in `UI.OSC`).
- **CONTROLS** (`Basic Controls`): "Custom" and "PS Vita" (the game: Custom, Keyboard, then each DirectInput device); "PS Vita" puts back the port's default keys (`controls_reset_defaults`).
- Not applicable on the Vita, shown and inert as the spec says: pad 2 (`ADVANCED CONTROL 2`, `CONTROL 2 DEADZONE`), force feedback (`FORCEFEEDBACK`), Quick Chat (hidden by the base).

**Presets of BASIC PAGE** (`settings.c`, §6.1), also on all the option pages and `BASIC_IN_GAME`:
- The arrows of a preset never go through Custom: DIFFICULTY stays within 1..5, RULES within 1..2, DISPLAY within 1..5, AUDIO within 1..3, CONTROLS on "PS Vita"; the preset is applied at each step, the end stop included.
- **DIFFICULTY** (Beginner … Veteran) rewrites Steering Help, Opposite Lock, Brake Help, Stability Control, Spin Recovery, Invulnerability, Shift Mode, Auto Clutch, Throttle Control, Antilock Brakes, Autopit, `QUICK` and `MULTI Damage Multiplier` (25 / 25 / 50 / 75 / 100), `QUICK` and `MULTI AI Driver Strength` (75 / 85 / 95 / 100 / 110), `AI Realism` (0.25 ×4 then 0.5), values of the spec's table. Of the game's seven modes, the PLR keeps only `QUICK` and `MULTI`: they are the only keys written.
- **RULES**: Casual / Strict = `QUICK Fuel Consumption Multiplier` 0 / 1, `QUICK Tire Wear Multiplier` 0 / 1, `QUICK Failure Rate` 0 / 2, `QUICK Flag Rules` 1 / 2, `QUICK Race Length` 0.05 / 0.5, `QUICK Opponents` 9, `Starting Pos` 0, `Private Test Day` 1. Strict is exactly the player's PLR (`Basic Rules="2"`, spec §10.4).
- **Back to Custom**: a covered option changed by hand (spinner, slider) sets its preset back to 0: the options of DIFFICULTY above, those of RULES (AI DRIVERS included, `sub_4E4420`), VISIBLE VEHICLES for DISPLAY, a binding for CONTROLS.
- **DISPLAY** and **AUDIO**: the keys their levels rewrite are not attributed (spec §12.5). Ported: the bounded step, and VISIBLE VEHICLES → DISPLAY Custom (read). Not ported: what the levels of DISPLAY rewrite ("a dozen graphics options", not applicable on the Vita: the rendering is the port's) and of AUDIO (sound options not read), the options that set DISPLAY (except VISIBLE VEHICLES) and AUDIO back to Custom, the greying of the DISPLAY levels beyond the machine.
- **AI DRIVERS**: bounded by the rFm's `Max Opponents`, **19** when the key is missing (C13; before: 103). All the installed rFm have the key.

**Garage** (`garage.c`, §4): Delete (`APP_BUTTON_GARAGE_TODELETESETUP`) is hidden as long as no setup is chosen in the list (M); Accept of `DELETE GARAGE SETUP` deletes the chosen `.svm`, reads the list again, nothing is chosen any more. Save: empty name → Accept hidden; existing name → "Overwrite File?" (base), its Accept writes. The `.svm`, `tempGarage.svm`, `rfvita_garage.ini` and the copies of `SettingsCopy` go through `write_file` (`.tmp` put in place; the PC harness keeps `fopen`). List of the files, tabs and navigation buttons: already conforming (spec §4.1, §4.2).

**Replay** (§5):
- Delete: Accept of `DELETE REPLAY` (`sub_4CF660`) checks that the chosen file exists and deletes it, reads the list again; if it cannot, the dialog stays (−1). Rename with overwriting: base.
- "Saving Hotlap" / "Saving Replay" (spec_replay §4.1): `replay_on_notice`; `main.c` draws a black frame with the message just before each write (the gzip compression takes time on the console), and writes it to `log.txt`.
- **Select = the PC's Enter** on the session pictures (§2.4, §5.4, §5.5; port choice of §1.7): on an `APP_PICTURE_REPLAYDISPLAY` picture with the caption "MIN" (`CHAT_EXPANDED`), opens `REPLAY_FULLSCREEN`; on "MAX" (that page), goes back; on `REPLAY STUDIO MAXIMIZED` ("Press Enter For Fullscreen"), hides the studio's interface (only the replay's picture stays, no more presses) and shows it again. Leaving the page puts the interface back. With a session only, never under a dialog.

**Options in the race** (§7): the pages `*_IN_GAME`, `CONTROLLER_*`, `RATES` and `CONTROLS_MAPPING` are those of the OSC; their differences are in the OSC (layer, background, ordinary tab buttons, "Advanced rules" without action) except one: the `APP_BUTTON_ONLYSETUPPHASE` tabs of the menu's pages are **hidden with a session** (`sub_4C2A10`). The RT list, PRESETS, Load and Save do the same thing there as in the menu; Quick Chat is hidden by the base.

**Test words** (with `noime`, they stay in the menu; one step every 1.5 s, a line `navtest N (…)` followed by the state proper to the word):
- `ctltest`: list and dialog (Cross already taken, Triangle restarts, Cross confirms, Volume + → "Reserved Key", Start), Save "A" then refusal of the same name, CONTROLS = PS Vita, Load, DIFFICULTY (Beginner, end stop, Novice), back to Custom by STEERING HELP, RULES Casual then Strict, AI DRIVERS → Custom, DISPLAY, VISIBLE VEHICLES → Custom. **Writes** the bindings, `A.ini` and the options.
- `gartest track=Brianza_JR`: session loaded from the menu, Select on `CHAT_EXPANDED` (full screen and back), Save of the garage (new file, then "Overwrite File?" and Accept), Assign of the first setup ("Default: ", `FavoriteAndFixedSetups.gal`, since 16 November 2026), Delete (hidden without a choice, shown, Accept), tabs of the menu with a session, `CONTROLS_MAPPING`. **Writes and deletes** a setup, writes the `.gal`.
- `rptest` (files `A.Vcr`, `B.Vcr` and a third one in `ReplayDir`): Rename of A to B (overwriting, Yes), Delete, PLAY REPLAY, enlarged studio hidden and shown again by Select. **Renames and deletes** replays.
Back up `UserData` (and `ReplayDir`) before, put them back after.

**Checked in Vita3K** (13 November, `UserData` backed up then put back identical, the profile's OW Challenge series):
- `ctltest`: 122 rows; dialog centred on the page; "Cross is currently used for Accelerate. Press Cross to confirm."; Triangle restarts the wait; Cross confirms (Shift Up = Cross, `PS Vita.ini` written, 133 lines); "Reserved Key"; Start closes without changing; `A.ini` written then "Controller file already exists"; CONTROLS = PS Vita puts R back on Shift Up; Load of A puts back Cross and CONTROLS = Custom; DIFFICULTY: Beginner (Steering Help 3, damage 25, realism 0.25), end stop on the left, Novice (Steering Help 2); STEERING HELP by hand → Custom; RULES Casual (fuel 0, length 0.05, opponents 9) then Strict (1, 0.5); AI DRIVERS → RULES Custom; DISPLAY Ultra → Auto; VISIBLE VEHICLES → DISPLAY Custom.
- `gartest` (Brianza_JR): `REPLAY_FULLSCREEN` by Select and back; "Setup1" written, "Overwrite File?", Accept; Delete hidden, shown after a choice, Accept deletes (0 setups); tabs of `ADVANCED CONTROL 1` hidden with the session; `CONTROLS_MAPPING`: 122 rows.
- recorded race (`race drive laps=2 track=Brianza_JR replaytest`, `Record Replays` set to 1 for the test): "Saving Replay" drawn then the file written (`Brianza Junior 1.Vcr`, 485 KB, 13 cars); the frame stayed too short a time for the screenshot of the window (fast writing under Vita3K), it is in `log.txt` before the file's line.
- `rptest`: A renamed to B over the other B ("OVERWRITE EXISTING FILE?", Yes, back two pages), Delete of B, PLAY REPLAY of the last one, enlarged studio hidden by Select (the replay alone on the screen) then shown again.

**Chosen differences**:
- texts adapted to the Vita's keys: "(START to skip)" for "(ESC to skip)", "Press Cross to confirm." (the spec reads only the opening "Press" and the name of the Enter key, §12.14); reserved keys = the system's bits;
- a confirmed duplicate leaves the input to both commands (literal reading of "the new binding applies", M); another input during the question restarts the wait without being taken;
- a commands preset of the port contains only the bindings (the game also puts the axes, rates and force feedback in it): the axes and rates stay those of the profile's controller file and of the options; Load sets CONTROLS back to Custom (the game's files carry `Basic Controls="0"`);
- `PS Vita.ini` is both the port's current file and a preset (Load of "PS Vita" changes nothing);
- DIFFICULTY does not write the championship values (`GAMEOPT_*` of the season): only `QUICK` and `MULTI` are in the PLR; RULES: single-player modes, `QUICK`;
- the "Saving Replay" notice is a black frame with the text (the game shows it; its layout is not read).

**What remains**:
- DISPLAY and AUDIO: rewritten keys and covered options (spec §12.5);
- Replay Studio: clips, bookmarks, Save / Save As (`REPLAY_SAVE_OVERWRITE_CONFIRMATION`), laps and sectors of the studio (C11; format of the studio block incomplete, spec_replay §4.5); the game's key that shows or hides the cursor and the interface in full screen (`byte_AB1E97`);
- the effect of the commands the port does not serve yet (direct gears, clutch, bias, boost, seat, free cameras, labels, capture, aids…), batch by batch (`spec_commandes` §20.3; Pause and Time Acceleration are done, batch 0);
- ~~Assign of the garage: `FavoriteAndFixedSetups.gal` (format not read, the port keeps `rfvita_garage.ini`)~~: ported on 16 November 2026.

### Menus: session, results and leaving the car (13 November 2026, `spec_menus_seance_options.md` §2.6–§2.9, §3 and §11 C3, C4, C9; `spec_placement.md` §3.9; `spec_erreurs.md` §3.11)

The monitor, its session buttons, the simulated end of a session, the results files and the Escape menu in the car. Code: `race.c` (block "Results, the simulated end of a session, restarts, leaving the car"), `results.c` (files), `ai.c` (the weekend's field, pits, simulation), `apps.c` (`apps_widget_state`, `session_button`, standings list), `hud.c` (`hud_exit_menu`), `main.c` (Start in the car, `exit_menu_frame`). Nothing more at each frame: the simulation and the writing of the files happen only at the button or the key.

**Buttons of the monitor** (hidden as the game hides them; a hidden button is neither drawn nor pressed):

| Button | Visible | Action |
|---|---|---|
| RACE (`APP_BUTTON_TOREALTIME`) | session loaded, outside a replay, not after a simulated end; never if the player is disqualified; in the race as long as the player has not finished (arrived, retired); in qualifying under `limit − 1` laps; outside the race as long as the clock has not passed the end (`race_can_drive`) | into the car |
| FINISH SESSION | modes 2, 3, 4 (never in Practice); outside the race: time remains; in the race: the player has finished, an AI is still driving, the time has not run out (`race_can_finish`) | simulation of the end of the session, the session does not change |
| NEXT SESSION | modes 3 and 4, and on a multiplayer's server (mode 5; "Multiplayer: the pages' options as the game's (issue 5)"), sessions 1 to 6 (neither test day nor race, `race_can_next`) | a qualifying is first simulated to its end and gives the grid; the session is closed (results), the next ticked one starts |
| Boot (`MULTIPLAYER_KICK`) | modes 1 to 3, and on a multiplayer's server, a row of the standings chosen | the AI car of that row leaves the session (nothing on the player's row) |
| Add AI | modes 1 to 3, and on a multiplayer's server under its `Maximum AI` (`net_ai_room`), outside the race, fewer cars present than the game's bound (`Max Opponents` of the rFm + 1 cars with the player, 20 without the key, 104 at most) and than the session's capacity (`~Max Opponents`) (a "booted" car no longer counts) | the next opponent of the draw joins the session in the garage of its pit (in place of a booted car when the table is full); otherwise "Could not generate AI opponent with filter …" |
| Restart Race | in the race (`MONITOR MAXIMIZED`) | session closed (results, replay), the race starts again (field in the garage, grid at the next start) |
| Restart Weekend | outside a test day | session closed, back to the first session of the weekend, starting grid of the setting |

**The weekend's field** (`ai.c`): the opponents are drawn at the first session; the following sessions take the same entries again, plus those of Add AI, minus those of Boot (before, each session drew the field of the settings again). An entry keeps its car number (`slot` = 1 + entry, the player 0): it is the number of the results ("Roger Brady(4)"). A "booted" car stays parked, out of the standings, the drawing, the contacts and the formation; it does not come back.

**The race's grid**: the end of a qualifying (Next Session) puts the player and each entry at their place in the qualifying's standings (best lap, a car without a time behind); `ai_start` then puts each AI on its cell and the player on theirs. Before, a qualifying with a time put the player on pole and the AIs stayed in the order of the draw.

**Simulated end of a session** (`race_finish_session`, landmarks `sub_4C1AE0`, `sub_4C0F30`):
- each AI present and not finished laps in its **expected lap time** (`race_results.c` `sim_lap_time` on its base lap, `ai_sim_get`); its best lap, its last lap and its laps are updated, each lap goes into the results;
- outside the race, each simulated timed lap counts **three laps** (out lap, flying lap, in lap) and is run only if the time and the lap limit allow it; the clock goes to end + 1 s, the session is finished (without a message: the monitor shows "0:00:00");
- in the race, the cars lap until the flag (lap limit reached, or time run out, by anyone) and each finishes at its next crossing, with its race time;
- each lap can make a car retire (`sim_retire`, `spec_erreurs.md` §3.11): accident with P = `Crash` × 0.01 / N if damage is on (reason 6, Accident), failure with P = (1 − 0.01 × `CompletedLaps`) / N × k if failures are (k = 1, or the failures' time scale with `Failure Rate` 2; reason drawn among the eight other codes); N = laps of the whole session (the race's lap limit, otherwise the session's duration in the car's laps, each simulated timed lap counting once): a whole session gives about `Crash` % of accidents. The cars move forward in time together: the results stream is in the session's order. A car with a wheel already torn off is an accident, a mechanical state 2 a failure;
- the AIs are then put back in their garage and stay there; the player's car is not simulated (the player is at the monitor).

**Texts of the monitor** (`race_session_clock`, `race_session_private`): "-:--:--" on a test day; "Paused" when the session is held (Escape menu or Pause command); remaining time `h:mm:ss` (end − clock + 1, "0:00:00" at the end); race: "m/N laps" ("N laps" before the first lap), "a/b mins" ("a.a/b.b hours" beyond one hour), "p% complete" with both limits; "*" if the game's time scale is not 1, that is with Time Acceleration (`dbl_9D5C54`; until 14 November 2026 the port wrongly took it from the weather's `RaceTimeScale` and showed "5 laps*" in the race of `xfg`, see "Commands: the game's 133 commands, Pause and Time Acceleration"); "QUALIFYING (PRIVATE)" in a private qualifying (`PrivateQualifying`, 2 = that of the GDB or the rFm).

**Standings list**: grey icon (`FTIM14GreyOutlined.bmp`) before a car disqualified or retired in the race, drawn if the picture is installed (it is in no MAS of the player's copy: nothing is shown, like the game without the file). The game's "right click" (`sub_4CA710`) is on the Vita **a second press on the row already chosen**: the list shows that driver's laps (lap, sectors, place at the start of the lap, time, `PIT`), the header TEAM becomes "SECTORS"; a press in that list goes back to the standings.

**Results** (`results.c`, `spec_menus_seance_options.md` §3, format of the player's files §10.1–10.2):
- `<LogDir>Results/` under the port's data (`Config.ini LogDir`, default `UserData\LOG\`; under `plat_own_root` since 14 November 2026: `run/` on PC, like all the paths of `UserData`): `ux0:data/rfvita/UserData/LOG/Results/YYYY_MM_DD_hh_mm_ss-NN<S>.xml`, local date and time of the writing, `NN` = `rand() % 100`, `S` = `ST`, `S1`–`S4`, `SQ`, `SW`, `SR`; written by `write_file` (`.tmp` then put in place);
- when: at the end of a session (Next Session, Restart Race, Restart Weekend, back to the monitor before the green of a race) and on leaving the track (LEAVE TRACK, "Check, then …", loading of a replay); nothing if the session clock is ≤ 5 s; Finish Session does not write (the session stays);
- `Multi-session Results` 0: one file per session; 1: a single file without a suffix, written on leaving the track, with all the closed sessions;
- rotation: beyond `Number Race Results` files `*.xml` in the folder, the oldest of the same suffix (with a conforming name) are deleted until `Number Race Results` − 1 are kept;
- `BatchTemplate<S>.ini` at each closed session: the game's three comment lines then `/editgrid <place> <name>` per car (cars that left included), in CRLF;
- header: `Setting` ("Practice" on a test day, "Race Weekend" in a weekend, "Championship" in a championship, M), `PlayerFile`, `DateTime` (Unix seconds UTC) and `TimeString` (local time) of the loading, `Mod`, `Season` (empty), `TrackVenue` / `TrackCourse` / `TrackEvent` (`VenueName`, `TrackName`, `EventName` of the GDB), `TrackLength` (`lap_length` of the AIW), `GameVersion` 1.255, `Dedicated` 0, `ConnectionType` of `Multiplayer.ini`, `RaceLaps` and `RaceTime` of the weekend's race, `MechFailRate`, `DamageMult`, `FuelMult`, `TireMult` of the mode, `VehiclesAllowed` (opponent filter of the mode), `ParcFerme`, `FixedSetups`, `FreeSettings` (−1: that of the GDB or the rFm, otherwise 11 like the player's files), `FixedUpgrades`;
- per session: date, `Laps` (2147483647 without a limit), `Minutes`, the `<Stream>` (one `<Score>` per timing point of each car: `name(slot) lap=n point=p t=… et=…`), `MostLapsCompleted`, then one `<Driver>` per car in the order of the standings: name, `Connected` (0 for a car that left, listed with `Disconnected Results` 1), `VehFile` (name of the VEH in capitals), `UpgradeCode` (zeros), `VehName` (`Description`), `CarType` (last level of `Category`), `CarClass` (`DisplayClassOverride` of the upgrades file, otherwise `CarType`), `CarNumber`, `TeamName`, `isPlayer`, `GridPos` / `ClassGridPos` in the race, `Position`, `ClassPosition`, `Points` 0, `LapRankIncludingDiscos`, one `<Lap num p et [s1 s2 s3] fuel [pit]>time</Lap>` per finished lap (`et` "--.---" on lap 1 or on the lap out of the garage, time "--.----" without timing), `BestLapTime`, `FinishTime` (race, arrived), `Laps`, `Pitstops` (stops in the pits and returns to the garage), `FinishStatus` ("None", "Finished Normally", "DNF", "DQ"), `DNFReason`, `ControlAndAids` ("PlayerControl" and the aids in service: `,TC=n`, `,ABS=n`, `,Stability=n`, `,AutoShift=n`, `,Steering=n`, `,Braking=n`, `,Clutch`, `,Invulnerable`, `,Opposite`, `,SpinRecovery`, `,AutoPit`, `,AutoLift`, `,AutoBlip`; "AIControl").

**Leaving the car** (`race_exit_request`, `race_exit_key`, `hud_exit_menu`): Start in the car (the PC's Escape) opens a small centred menu according to `Exit Confirmation` (0 never, 1 in the race as long as the player has not finished, 2 always), otherwise the player goes back to the monitor. During the menu, the session is held (no physics, no clock, no field; the monitor would write "Paused"); on resuming, the physics starts again without catching up. In a multiplayer session it is not held (`sub_4BD440` pauses off the network only): the session goes on under the menu, which closes as Cancel when the car moves with `Must Be Stopped` (manual, "Multiplayer: the host who leaves and his own server"). Lines: "Exit To Monitor"; "Restart Race" in the race once on the grid (not during a formation lap: phases 3 and 5 to 8 of the game, M); "Instant Replay" when the session records; "Cancel". D-pad up / down, Cross chooses, Start or Circle = Cancel. **Back to the monitor**: in the race after the green, the player retires; in the race **before the green the session is closed (results) and the race starts again** (the game's extra condition, `dword_7531F4`, is not identified and is not tested). The "Restart Race" command of the controller file restarts the race in the race (same path as the menu's choice, M); outside the race it always sends back to the garage.

**Pits of the AIs** (`spec_placement.md` §3.9, `spec_modeles_voiture.md` §6.4.4): each car (AI as player) takes the pit of the place of its `PitGroup` (VEH, otherwise `Team`) in the rFm's `PitGroupOrder`, reversed by `ReversePitOrder`; a group absent from the list takes `slot mod 15`; in the race, the grid place when the rFm orders the pits by the qualifying. The places of the garage are tried 0, 2, 1 without taking an occupied place; failing a place, the port's old rule (first free place of another pit). Before, the AI took the first free pit.

**Differences and uncertainties**:
- expected lap time: that of the speed profile of the car's line divided by its current pace, without a draw; the game draws its times "according to Speed" (`sub_46CA10` not read);
- retirement probabilities: the factor x of `spec_erreurs.md` §3.11 is not identified (1); N ("comes from the simulation") taken as the laps of the whole session; reason of a failure drawn among the eight non-accident codes (M);
- the "+3" laps outside the race: three increments read, their meaning is deduced; the "not finished" car marked finished after the simulation (M) is not ported;
- no progress page during the simulation (`RF PROGRESS BAR` is the video export's page, not applicable; the simulation lasts a few milliseconds);
- the `<Stream>` stream has only the `<Score>` (crossings): no `<Incident>` (contacts), penalties or messages; `t=` of a line crossing = the lap's time (−1.000 without timing), meaning deduced;
- the laps of the results: one lap per line crossing (the lap out of the garage included), whereas `<Laps>` stays the monitor's count (timed laps); the game also counts the out lap in its laps;
- `UpgradeCode` always zero; `Points` / `ClassPoints`: the game's points ("Championship and career"); `Season` empty;
- "Championship" as the championship's `Setting`: not seen in the player's files;
- a car added by Add AI is not in the replay of the current session (its slots are fixed at the start of the session);
- Boot on the player's row does nothing; after Boot the camera goes back to the player's car;
- Square at the monitor does not open the list of laps (proposed by the note): only the second press does;
- an AI driver's name in the results is the `Driver` of its VEH ("Roger Brady"); the monitor keeps the port's label ("#24 Roger Brady");
- a car added in place of a booted car takes back its slot in the replay of the current session;
- the messages of the message centre of a session stay shown in the next one (the port's behaviour, outside this work);
- at the monitor of a race, before the first start, the AIs are in the garage without a grid place: the list puts them after the player (the port's grid order, unchanged); they take their qualifying cells at the start;
- a full pit (two cars of the same `PitGroup` when the AIW has only one garage place per pit, Jacksonville500): the AI takes the first free garage of another pit (the port's rule; parked in place of the full pit, it would hinder its stops).

**Test words**: `sessiontest` (with `track=…`, in Grand Prix) runs through the monitor's buttons, one step every 150 frames, with a line `sessiontest N (…)` (page, session, time, state of the seven buttons, Escape menu, rows of the list, last results file, cause of the last restart): Boot on the 2nd row, Add AI, list of the player's laps (second press) and back, Finish Session, Next Session ×3 (simulated qualifying, grid), RACE, Start → menu → Exit To Monitor before the green (the race starts again), RACE, wait for the green + 10 s (`leadlap=N`: the leader has N laps), Start → menu → Exit To Monitor (retirement), Finish Session, LEAVE TRACK. The journal also gives `pits:` at loading (each AI and its `PITBOXnn`). **Writes** the weekend's results files and `tempGarage.svm` (like the game); neither options nor career.

**Checked in Vita3K** (13 November 2026, Brianza_JR, NSCRS by `rfm=`, screenshots of the window and files written in `UserData/LOG/Results` of the copy):
- practice 1: Boot removes "#01 Corbin Evans" (12 AIs present → Add AI appears); Add AI adds "#40 Wesley Lee" (NSC06_40, entry 13); list of the player's laps: header SECTORS, "No laps"; Finish Session → "0:00:00", RACE and Finish hidden, Next Session visible, AIs at 51.2–51.6 s, 210 laps (70 simulated timed laps × 3);
- Next Session: `…S1.xml` and `BatchTemplateS1.ini`; simulated qualifying (4 timed laps, 12 laps, limit `QualifyLaps` 12) → `…SQ.xml`, the race's grid in the order of the qualifying, the player without a time 13th ("POS 13/13"); warm-up `…SW.xml`; race "5 laps*" (`RaceTimeScale` 5);
- race: Start in the car → menu "Exit To Monitor / Restart Race / Cancel" (no Instant Replay: `Record Replays` 0), "Paused*" at the monitor during the menu; Exit To Monitor before the green → `…SR.xml` written, the race starts again (`monitor before the green at 7.7 s`); second start, green, Exit To Monitor → retirement ("DNF"), RACE hidden, Finish Session visible; Finish Session → all the AIs at the finish or retired ("Brakes", "Fuel" drawn), "5/5 laps*"; LEAVE TRACK → second `…SR.xml`;
- files: header identical to the game (Setting "Race Weekend", `DateTime` UTC / `TimeString` local, Mod, track, 2418.1, ISDN 64/64, RaceLaps 5, MechFailRate 2, DamageMult 50, FreeSettings 11…), `<Lap>` with sectors for the driven laps (`s1="16.3285" s2="22.8299" s3="15.2783"`), `FinishTime`, `DNFReason`, `Pitstops` 1 for the player back in the garage, `BatchTemplate` in CRLF;
- **expected time against driven laps**: the NSC AIs lap in 53.8 to 55.3 s in the race (2nd lap, in traffic); the port's estimate gives 51.2 to 51.6 s, that is 5 % less: the simulated end is a little faster than the driving (difference noted, not tuned);
- pits: at Brianza_JR `pits: NSC06_01.veh->PITBOX01 … NSC06_11.veh->PITBOX07 …` (the `PitGroup` rule, as `spec_modeles_voiture.md` §6.4.5); at Jacksonville500 (test day) `NSC06_11.veh->PITBOX07`, `NSC06_14` → 08 … `NSC06_36` → 17, `pitbox: 13 occupied boxes, 3 with a car's map` (player NSC06_01 in PITBOX01, the AI NSC06_01 of the same group in PITBOX02 for want of a free place in pit 1 of the AIW, NSC06_11 in PITBOX07); `NSC06_8` is not in the first 12 entries of the draw: its PITBOX06 was not seen;
- the field after Add AI: the added entry ("#4 Robert Crypto") is still there in qualifying, warm-up and race; the booted car is in `…S1.xml` with `<Connected>0</Connected>` and `/editgrid 14 Corbin Evans`, no longer in the following sessions;
- no option or career changed (fingerprints of `UserData` identical except `LOG` and `tempGarage.svm`); the results files of the tests were removed from the copy afterwards;
- **not seen**: the rotation at `Number Race Results` (at most 7 files of one suffix during the tests: nothing to delete according to the rule), `Multi-session Results` 1, "(PRIVATE)" (no private qualifying with these settings), LEAVE TRACK of a championship race, Restart Race and Restart Weekend of `MONITOR MAXIMIZED` (same path as the Escape menu), the Restart Race command.

### Menus before the track: profiles, career, cars, tracks (13 November 2026, `spec_menus_avant_piste.md` §2 to §6, §8.4 to §8.12)

On the navigation base. Code: `profile.c` (profiles, PLR), `career.c` (`.cch`), `apps.c` (pages), `rfm.c`, `spin.c` (showroom), `credits.c` (credits), `jpeg.c` (flags and pictures of the credits), `settings.c` (options to the PLR), `main.c` (first launch, test words).

**Profiles** (`profile.c`, §3; the user's decision: the profiles write their PLR like the game):
- A profile = `UserData\<name>\<name>.PLR` (copies of the Vita, never the PC's files). List: all the `*.PLR` under `UserData`, at any depth, without `DedicatedServer\DedicatedServer.plr`, by name ignoring case (`profile_scan`). Starting profile: the first of the list (`sub_45F290`; without `+profile` on the Vita); no PLR → `FIRST_PROFILE_PAGE`, the keyboard open on the name (`sub_4EA230`, `sub_4EF050`).
- **Line-by-line editor**: the current PLR is kept as lines; a key (compared ignoring case) has its value replaced between its quotes, its comment, the other lines, their order and the CRLF line ends staying as they are. A number takes the form of the line it replaces (as many decimals, an integer for an integer line); a missing key is added at the end of its section (`[ DRIVER ]`, `[ SCENE ]`), or at the end of the file when the section is not known. The file is written again only if a line changes, by `write_file` (`.tmp` put in place). Same text written again = same file, to the byte (PC harness).
- **What goes into the PLR**: every menu option whose key is the PLR's (`settings_save`), `Helmet`, `Nationality`, `Birth Date`, `Location` (entry boxes of BASICPROFILEPAGE), `Game Description` (series), `Vehicle File` / `Team` / `Original Driver` (car, path as in the `.cch`, in capitals), `[ SCENE ]` `Scene File` / `Scene Description` / `AI Database File` at LOAD CIRCUIT (`TracksDir` of `Config.ini` + folders and files with the case of the map: `GAMEDATA\LOCATIONS\Brianza\Brianza_JR\Brianza_JR.SCN`), and the `CURNT/PRACT/QUICK/GPRIX Allowed Vehicles` = `SinglePlayerFilter` of the career (**M**: read in the player's files, where they are equal). **Stay in `rfvita_options.ini`**: the port's keys (`~…`, gizmo names) and those of the controller file (the port does not rewrite `Controller.ini`); the file is deleted when it is empty. **Migration** at loading: the values of an old `rfvita_options.ini` whose key is in the PLR are written there (those that differ only by the old builds' rounding to 6 digits keep the PLR's), then removed from the file; `Game Description` of the old `rfvita.ini` goes into the PLR and the file is deleted. The values in use do not change.
- **Creation** (`APP_UNIQUE_BUTTON_ADDPROFILE` of PROFILE ADD, `APP_BUTTON_ADDPROFILE` of FIRST_PROFILE_PAGE, `sub_4EB2B0`): greyed as long as the name is empty (`sub_4C1810`); name already taken (ignoring case) → "Profile already exists", `PROFILE EXISTS PAGE`, nothing written; otherwise folder, PLR, new career of the rFm, the profile becomes the current one, then the OSC's page. The new PLR is that of the profile in use (its options stay, **M**: the game writes its player object under the new name) with the birth date and the place typed, `Season=""`, a new `Unique ID` (the port's draw); without a profile (first launch): a PLR with two sections `[ SCENE ]` and `[ DRIVER ]`, the other keys at their default; the helmet and the nationality chosen on FIRST_PROFILE_PAGE are written in it.
- **Drop-down list** `APP_DROPDOWNSPINBOX_PLAYERPROFILE`: the current profile's name as stored, its case kept (`sub_4C5530`; "xfg" in the real game; only the entries of the list it drops are in capitals, `sub_4E5700`); the arrows go to the next or previous PLR, in a loop (`sub_4DE7C0`), loaded at once: options, garage folder, series, career, starting track, right to drive.
- **Deletion** (`APP_BUTTON_DELETEPROFILE`, handler not found: **M**): the profile's folder and everything in it when it carries its name (`UserData\<name>\`), otherwise the PLR alone; then the first remaining profile, or `FIRST_PROFILE_PAGE`.
- **FIRST_* chain**: FIRST_PROFILE_PAGE (name, date, place, spinners) → FIRST_PROFILE_RACING_SERIES_LISTBOX (series, logo) → FIRST_TIME_VEHICLE_PAGE_LISTBOX → FIRST_PROFILE_HELMET_LISTBOX → FIRST_PROFILE_NATIONALITY_LISTBOX → MAIN MENU, by the OSC's `Do_Page`.
- **Helmets, nationalities**: `APP_SELBOX_HELMETLIST` (the `*.dds` of `HelmetsDir`) and `APP_SELBOX_NATIONALITYLIST` (the flags of `OptionsFlags`, without `_mini` / `_min`), the profile's row marked, a choice writes the PLR; `APP_PICTURE_FLAGICONDISPLAY` shows `OptionsFlags\<Nationality>.jpg` (the port's baseline JPEG decoder, `jpeg.c`). `APP_SELBOX_HELMETDESCRIPTION` (`vehtemp.ini`): content not established, the box alone.
- **Statistics** (`APP_UNIQUE_DISPLAY_TRACKSTATS`, `sub_4CDBF0`): for each `[PLAYERTRACKSTAT]` of the career, the tracks sorted by name and each track's records by class (see "The player page against the real game"), "Circuit: <name>" (the `SettingsFolder` of the mod's GDB of that name, else its `TrackName`, else the name as written), the header `-Class- -Laps- -Best- -Qualifying- -Race-` (first column empty), one line per `ClassRecord` ("* OVERALL *" for `*`, laps with a separator, times `m:ss.sss` or `-:--.---`), an empty line between tracks; columns of `Caption2`.

**Career** (`career.c`):
- **The game's format**: CRLF; the header line read (for a new career, the first line of `Config.ini`, the one the engine's writer puts there, otherwise the PLR's); `[CAREER]` and its lines **in the order read** (the keys the port keeps as fields written from them: `Experience`, `Money`, `CurSeasIndex`, `SinglePlayerVehicle`, `SinglePlayerFilter`, `MultiPlayerFilter`, `AbortedSeasons`; `AIRealism` as `%.4f`, `SinglePlayerAIStrength` and `MultiPlayerAIStrength` taken again from the PLR at each save like the game, spec_reglages E.3), **no empty line** before the first `[VEHICLE]`; each `[VEHICLE]` ended by an empty line; the `[CAREERSEASON]`; the `[PLAYERTRACKSTAT]` as read; **a final empty line**. A new career receives the game's 22 keys in its order, `CurSeasIndex=0`. The `.cch` rewritten by the old builds (LF, empty line after `[CAREER]`) come back to this form at the first save.
- **Check to the byte** (PC harness, local, outside the repository, `career.c` + `profile.c` with I/O stubs): the PC's five `.cch` (`AE86CLUB`, `NSCRS06`, `OWChallenge06`, `RALLYWORLD4`, `SRGrandPrix05`) read then written again are **identical to the byte**; the PC's PLR read, its values written back identical, too.
- `SinglePlayerFilter` read, written and used (see opponents); a new career takes all the classes of the rFm (the form of Select All, **M**) and the PLR's `MULTI Allowed Vehicles` as `MultiPlayerFilter`.

**Right to drive, LOAD CIRCUIT, opponents** (§4.2, §6.3, §6.4):
- `DriveAnyUnlocked` (`rfm.c`): "no", "false", "0" → 0; "2", "all" → 2 (corrected on 16 November: `spec_carriere` §1.1); any other value or a missing key → 1. Car allowed: 0 owned, 1 owned or unlocked (`UnlockExperience`), 2 always. Installed: NSCRS06, OWChallenge06, Panoz, RALLYWORLD4, SRGrandPrix05 = 0 (the check value of spec §9, "OWChallenge06, SRGrandPrix05 without a key", is wrong: both files have `DriveAnyUnlocked = 0` at the root), Lienz2006 = 2, ANY_DEV_ONLY = 1, AE86CLUB without a key = 1.
- **LOAD CIRCUIT** (`sub_4E3B50`): car not allowed → "You are not allowed to drive the current vehicle", nothing else; championship → the season's current race (its `SceneOrder`, otherwise the rFm's, entry `CurrentRace`); otherwise list of the possible opponents, empty → `NO_OPPONENTS` (−1); then the PLR's `[ SCENE ]` and the loading.
- **Back to the menus** (at start-up and on leaving a session, `apps_menus_entered`): a car not allowed gives way to the first allowed car of the list, message "Reverted to owned vehicle" (0) or "Reverted to unlocked vehicle" (1). **M**: the exact moment; "Reverted to previous vehicle" is not used.
- **Opponents**: boxes of OPPONENT INFORMATION = the classes of the cars the rFm admits (under `VehiclesDir`, `AI_ONLY` cars included), in the order the catalogue meets them, without `AI_ONLY` or `NO_AI` (**M**: content of the game's table); ticked when `SinglePlayerFilter` names them (frames 6 / 7 of `scroll_small_filters`: green tick; 12 / 13: cross; **M**, read on the pictures); a click or Select All / None / Invert rewrites the filter (`|class|class`, order of the table) with the career and the PLR. Pool = cars admitted by the rFm whose `Classes` pass `SinglePlayerFilter !NO_AI`, without an unlock test; in a championship, the season's `Vehicle Filter` `!NO_AI`. Done once per change (series, career, filter, mode), never at each frame. With OWChallenge06 (`SinglePlayerFilter="rF3"`), the pool has only rF3 cars.

**Seasons** (§5):
- `APP_SELBOX_SEASONLIST`: three columns (`Caption2` "0 200 350"): `FullSeasonName` otherwise the name; the state "In Progress" (a season of that name with status 2), otherwise "Locked" (experience < `MinExperience`), otherwise "Insufficient Funds" (credits < `EntryFee`), otherwise "Available" (an owned car passes the season's `Vehicle Filter`, **M** on the composition), otherwise "Need A Vehicle: <Vehicle Filter>"; "Entry Fee: <amount>" for Available and Insufficient Funds when there is a fee. Only In Progress and Available can be chosen (the other rows are grey and skipped by the d-pad); none is chosen on entering the series.
- **Resume** greyed without an In Progress season of the chosen name; **Create** greyed without a chosen season, opens `CAREER_NO_VEHICLE_FOR_SEASON` without an owned car that fits, `CAREER_OVERWRITE_SEASON_WARNING` if a season of that name is in progress (its OK leads to CAREER_VEHICLE_SELECT, Cancel to the choice), otherwise `CAREER_VEHICLE_SELECT`.
- `APP_SELBOX_SEASONVEHICLELIST`: the owned cars the season takes (the menu's car shown if it is one of them, otherwise the first); CONTINUE (greyed without a car, **M**) keeps the car; CREATE SEASON creates the season with it and debits the entry fee.
- `APP_TEXTVALUE_SEASONSTATUS` (`sub_4C8EB0`): "N/A" without a season, "Not Started" (race 0 and session 1), "<done> / <total> Races Completed", "Finished" at status 3 ("Championship and career").
- NEXT RACE (hidden except with a season in progress): the current race is prepared (track, car and opponents of the season); standings and draw: "Championship and career".

**Cars** (§4):
- `APP_TEXTVALUE_CARCLASS`: owned car → "Class as configured: " + `DisplayClassOverride` of the upgrades file, otherwise the first `UpgradeClass` (order of the file) whose `AIList` admits each installed level (**M**; stock Hammer → Hammer6, rTrainer → rtSchool, NSC → NSCRS06); not owned → "Vehicle not owned".
- **Sell Car** of a car raced in a season not abandoned → `CAREER_VEHICLE_IN_ACTIVE_SEASON` (−1); its OK (`APP_BUTTON_CAREER_SELLVEHICLEFORCE`) removes these seasons from the career (without a counter: `AbortedSeasons` is never increased by the game; corrected on 16 November) then sells.
- **Greyed** (fifth frame of the attribute): Buy Car (owned, funds, lock), Sell Car (not owned), Buy / Sell / Install Upgrade (same tests as their actions).
- Upgrades: suffixes "(owned)" / "(installed)" for an owned car only (the game's "*", meaning not established, is not put); description `sub_4CC710`: "Price:", empty line, "Description:", empty line, "Prerequisite:", "Minimum Class:", each heading only when it exists.
- "Additional experience points needed: N": in the message line at the change of car (no longer at the end of the description).
- **Showroom** (`spin.c`, `sub_4D6980`): the three instances `purchased`, `locked`, `not_purchased` of `Vview.scn` are loaded (ignoring case); only that of the car's state is drawn (owned, not owned unlocked, locked).

**Pictures and finishing touches**:
- `APP_PICTURE_GAMEICONDISPLAY`: `GamesDir\<rFm>.tga` (165×165); `APP_PICTURE_GAMEEXAMPLEDISPLAY`: `GamesDir\<rFm>_logo.tga`; without a file, `DFCarIcon.bmp` (absent from this installation: nothing, RALLYWORLD4 has no icon).
- `APP_PICTURE_TEAMPARENTDIRECTORYDEPENDENT` (`logo.tga`): `<folder above the VEH's>\<name of that folder>logo.tga`; `APP_PICTURE_TEAMTHEMEDDISPLAY` (`team.tga`, `number.tga`, `drvr.tga`, `helmet.tga`): `<folder of the VEH>\<name of the VEH><caption>` (**M**, drawn from the installed files). Drawn at their size, cropped to the box. Cache of file pictures raised to 12 (`ui.c`).
- **Credits** (`credits.c`, EXIT GAME): `OptionsDir\credits.txt` scrolls upwards in the box, `<GRAPHIK>` (picture of `uilogo.mas`), `<TITEL>` and `<UNTERTITEL>` (second and third fonts of the attribute, **M**), text; "<your name here>" = a profile drawn at random; "More Credits" switches to `<rFm>CREDITS.txt` (odd counter, **M**). Speed: 0.5 px per frame (port choice, the game's speed is not established); starts again from the bottom when everything has gone by and at each opening.
- `APP_TEXTVALUE_GAMEVERSION`: "1.255" (form **M**).
- **KnownRFMs.ini** (`sub_45BD50`): the `*.rfm` of `GamesDir` compared with `UserData\KnownRFMs.ini`; a new one → the file is rewritten (the game's header, CRLF, all the rFm) and, except at the very first installation (no file), the first new one becomes the series.
- **Series** (`rfm_scan`): `GamesDir` of `Config.ini`, at any depth, by file name ignoring case (order of the game's finder on NTFS).
- **Starting track**: the PLR's `Scene File` (folder and name, ignoring case, **M**).

**Cost**: nothing is redone at each frame: states of the seasons, cars of the season, owned cars found in the catalogue, statistics and pool are redone when `g_career_gen` changes (purchase, sale, season, filter, series, profile). Loading of the menu (menu init: … in log.txt, Vita3K): apps_init 1,922 to 1,934 ms against 1,921 ms for main without this work (the catalogue alone varies by ±50 ms from one launch to another); the profile part (PLR, options, career) is worth 32 to 33 ms, KnownRFMs.ini 0 ms without a new series. The table of the opponents' classes (2,583 VEH passed through the rFm's filter) is made only at the first need (opponents page, new career), not at loading. The first launch migrates the options (one write of the PLR and of `rfvita_options.ini`): 53 ms once.

**Test words** (with `noime`): `navtest` no longer creates a profile: after "AB" typed then cancelled, the entry box receives the profile's name in capitals and Enter → `EnterTarget` → "Profile already exists", `PROFILE EXISTS PAGE` (comparison ignoring case, nothing written); `proftest=NAME` creates the profile NAME by the Accept of PROFILE ADD, goes to the next profile and comes back, then deletes it by the Accept of R_FACTOR_DELETE_PROFILE (**writes and deletes** `UserData\NAME`); `careertest`: LOAD CIRCUIT refused with a car not owned, classes all unticked → NO_OPPONENTS, all ticked, first season chosen, Create, CONTINUE (**writes** `SinglePlayerFilter` and the PLR). Journal line: profile, message, filter, pool, states of the seasons, car and right. The journal also gives `menu init: …` (durations of `apps_init`).

**Differences and uncertainties**: see the **M** above; nationalities = installed flags (the game: a table of about 120 adjectives, menu_audit §4); progressive JPEGs read since 16 November 2026 ("Small systems of the game") and 4:2:0 chrominance by nearest; scrolling of the career credits (`APP_TEXTVALUE_CAREERCREDITS`) not ported. The season's calendar and the standings: "Championship and career".

**Checked in Vita3K** (13 November, screenshots and journal; the player's data backed up before, put back after):
- first launch of the build on the player's copy: PLR changed line by line (CRLF kept, 391 lines), values of `rfvita_options.ini` moved to the PLR (Antilock Brakes 2, QUICK Weather 1, QUICK Opponents 29…), the file keeps only Axis [00, 00] Sensitivity, `rfvita.ini` deleted and its series (OW Challenge) in Game Description; OWChallenge06.cch (LF from an old build) rewritten in the game's format at its first save; KnownRFMs.ini of the copy without RALLYWORLD4.rfm → file rewritten (8 rFm) and series switched to RALLYWORLD 4.0, like the game;
- MAIN MENU: icon of the rFm (OWC06, NSCR, SR), VERSION: 1.255, showroom purchased (yellow ring) for the owned car; PROFILE_RACING_SERIES: logo _logo.tga, series by name; PROFILE_NATIONALITY: list and French flag (JPEG); BASICPROFILEPAGE (NSCRS06): XFG, statistics of Orchard Lake and Brianza_JR ("* OVERALL *", NSCRS06, 2 laps, -:--.---);
- VEHICLE_PAGE (SRGrandPrix05): logo SRGPlogo.tga, `ImageSpace_Racing\rfactor_20team.tga`, `ImageSpace_Racing\rfactor_20number.tga`, "Class as configured: Hammer6", Buy Car greyed, Sell Car active; VEHICLE_PAGE_PARTS: Buy / Sell / Install greyed without a level chosen;
- CAREER_SEASON_SELECT: OWC (experience 1,000,000) "Available", "Available" + "Entry Fee: 2,500", "Need A Vehicle: |rF3", "Need A Vehicle: |FormulaIS"; SRGrandPrix05: "Hammer Mixed Class Series" Available, the seven others "Need A Vehicle: GT3 / GT2 GT1 / ZR / ZType / ZR Howston / GP3 / GP2 GP1"; Resume and Create greyed as long as no season is chosen;
- OPPONENT INFORMATION: 10 classes of the OWC rFm (OWC, 2007, FormulaIS, BMWF1, 2006, rF3, 2005, AcademyRacer, rTAdvanced, rTSchool), only rF3 ticked (SinglePlayerFilter="rF3"), possible opponents rF3 only;
- careertest: NH07 not owned → "You are not allowed to drive the current vehicle"; Select None → empty filter → NO_OPPONENTS; Select All → filter of the 10 classes, pool of 63 cars; RACE SEASON → first season chosen → Create → CAREER_VEHICLE_SELECT (r_Trainer12, class rtSchool) → CONTINUE → CAREER_OPTIONS_SELECT;
- `navtest noime`: 32 conforming steps, "XFG" → "Profile already exists", PROFILE EXISTS PAGE, a single profile; proftest=zztest: profile created (1,250 credits and an r_trainer drawn among the StartingVehicle of OWC, helmet and nationality taken over), list to xfg and back, deletion of the folder UserData\zztest; without any PLR: FIRST_PROFILE_PAGE (Accept greyed), KnownRFMs.ini written without a switch, creation then deletion of the only profile → FIRST_PROFILE_PAGE;
- LOAD CIRCUIT succeeded (Brianza_JR, practice): [ SCENE ] of the PLR written (…\Brianza\Brianza_JR\Brianza_JR.SCN, .AIW, Scene Description);
- EXIT GAME: ISI credits scrolling (logo isilogo, titles, names).

At the end of the tests, the player's state was put back to the byte from the backup, except UserData\KnownRFMs.ini, put back to the PC's (with RALLYWORLD4.rfm) so that the first launch does not change the series chosen by the user (OW Challenge). At the next launch, the migration of the options and of `rfvita.ini` to the PLR happens by itself (values in use unchanged); at the next save of the OW Challenge career, SinglePlayerAIStrength takes the PLR's value (90), like the game.

### Championship and career (the game's rule) (16 November 2026, `spec_championnat.md` §0–§13, `spec_carriere.md` §0–§10)

Until now the port played a "championship" without a calendar: season created without opponents, AIs taken at each weekend from the pool, nothing carried over to the season, `CurrentRace` never advanced, LEAVE TRACK to MAIN MENU, no career gain. The game's whole cycle is now ported, read in the exe (private copies `menus3_idaA` to `menus3_idaE`, behaviour only).

**1. What the game does** (summary; everything is in the two notes):
- **Draw of the opponents** (`sub_471B20`) at each weekend of test day, quick race and Grand Prix (nothing on a private test day, `Private Test Day`), at each Add AI (one car, the whole session "taken") and only once at CREATE SEASON: candidates of the filter + "!NO_AI" sorted by `Description` (ties reversed), weights (+2 per car already taken, +1 for the PLR's `Vehicle File`), caps `Max Vehicles Per Class` of the event's GDB block, the game's `rand()` over the candidates of minimal weight, then sort by `QualifyingAbility` + noise of the shared table (1.0 without talent), ties reversed. The driver is `Driver1`, otherwise `Driver` of the VEH.
- **Season**: 103 opponent entries and the player's, read and written field by field (`[PLAYER]`, `[OPPONENTnn]`, reading ignoring case with integer keys, `FinishPosition%02d`, numbers "`%.1f` without .0"); CREATE SEASON removes the first season in progress of the same name, debits `EntryFee` and writes nothing; the forced sale **removes** the car's seasons (no status 3, `AbortedSeasons` is never increased, `CurSeasIndex` never corrected).
- **Weekend**: NEXT RACE (hidden outside status 2) and LOAD CIRCUIT prepare the race (`SceneOrder` looked for GDB → `Season` block → root, line `CurrentRace`, fallback and message "Could not find …"), the season's car, the entries and their grid (`CurrentGridPosition` + 1); the weekend starts from `RaceSession` (P1 always, P2–P4 according to their boxes, qualifying and warm-up always); Next Session advances `RaceSession` by one notch per session (skipped ones included), simulates the end of the qualifying only with `Run Qualify`; the passage qualifying → warm-up carries the qualifying over (pole, grid) if the session is "halfway through" (`byte_9D4B82`).
- **Exit** (LEAVE TRACK, change of mode): in the race, simulation if a car is driving (even before the green; the player, never simulated, is marked arrived), gains, race carried over (`FinishPosition`, `FinishPoints`, `SeasonPoints`, `PointsPosition`), next race (status 3 after the last), statistics, title (`TotalChampionships`, `windrivers.bik`), `winRace.bik`, `winconstructors.bik`, video of the next track; then PLR and `.cch` written; page CAREER_PAGE_ONE and "Reset Main Nav Menu".
- **Points** (`sub_46EAA0`): rank line of `SeasonScoringInfo` (names ignored) if the car has completed 60 % (`Min Lap Percentage`) of the leader's laps; disqualified 0; bonus `OtherScoringInfo`; `PolePosition` in qualifying; the same in `<Points>` / `<ClassPoints>` of the results.
- **Drivers' standings** (CAREER_PAGE_ONE, CAREER NEXT RACE STANDINGS): "Name ⇥ Team ⇥ Points" (thousands with ","), duplicates removed, sort by `atol` of the 3rd column ("1,480" is worth 1: oddity kept), made at each opening of the page. SEASONSTATUS: "N/A", "Not Started", "k / n Races Completed", "Finished".
- **Career**: `[CAREER]` = 22 keys in the game's order and formats (unknown keys are lost); multipliers (`BaseCreditMult` × each key) read **at the loading of the career** with the PLR's `Season`; gains of the race (W = r S × 128 or 32, P = pts S r 192 / C), of the qualifying, of the end of the season (√races × S × 512 / 256 / 128), of timed laps (0.15 × the reference time); debit of a disqualification (2 % of max(credits; 5,000)); x87 rounding to nearest even, saturated sums; totals at the start of a race (`TotalRaces`, averages, `TotalPoles`) and at the finish (`AvgFinishPosition`, `TotalWins`, `TotalPointsScored`); `[PLAYERTRACKSTAT]` and `TotalLaps` at each end of session; `MetersDriven` at the exit of the weekend; `ID` = smallest free integer; `MoneySpent` lowered at the sale of an upgrade; starting cars drawn among the words that name a VEH; `DriveAnyUnlocked` "all" → 2.

**2. The code**:
- `season.c` / `season.h` (new, `RFV_SOURCES_COMMON`): the game's files as a tree (rFm, the track's GDB) and the lookup of `sub_5BE880`; points; carrying over of a session (`season_carry`); advance (`season_advance`); drivers' standings; SEASONSTATUS; position of the constructors.
- `opponents.c` / `opponents.h` (new): the draw (`opponents_draw`, the game's merge sort).
- `career.c` / `career.h`: `SeasonEntry` (104 per season, allocated), seasons without a cap, creation, removal; `[CAREER]` as fields; `CareerTrack`; `career_pay`, `career_round`, `career_add_exp` / `_money`, `career_set_mults`, `career_track_session`, `career_number`.
- `apps.c`: the weekend's field (`apps_weekend_field`: draw, entries of the season, Add AI), `season_prepare`, CREATE SEASON, NEXT RACE, LOAD CIRCUIT, Resume without a write, the list `LIST_STANDINGS`, the session hooks (`champ_next_session`, `career_race_start`, `career_session_close`, `career_restart`), `apps_champ_leave` (championship and exit of a weekend outside a championship), save of the career on leaving the menus for the track and at the closing of the game.
- `race.c` / `race.h`: `RaceWeekend.first_kind` and the season's grid; the list of the championship's sessions; Next Session (qualifying simulated with `Run Qualify`, hook); `race_season_cars` (cars in the order of the game's slots: in a championship the player after the entries), `race_mid_session`, `race_leave_simulate`, `race_drive_share`, `race_take_timed_laps`, `race_take_dq`, `race_weekend_distance`; a race whose end was simulated before the green is classified as a race.
- `results.c`: `<Points>`, `<ClassPoints>`. `content.c`: key `Driver1`. `rfm.c`: full path of the rFm. `main.c`: LEAVE TRACK in a championship (CAREER_PAGE_ONE, only once per exit); the closing of the game leaves the session like the game; test words **`champtest season=NAME`** (creation, six weekends, the first left in qualifying then resumed), **`gaintest`** (the worked examples of `spec_carriere` §2.12), **`cchsave`** (the career written again at start-up).

**3. Port choices**: the player keeps the port's slot 0 (the game puts the player after the entries in a championship); the order of the game's slots is used where it counts (ties of the points and of the bonuses). The Vita's limit `~Max Opponents` applies after the game's draw. No other line of `port.h`.

**4. Checks** (PC, `rfpc` f8f594d + this branch, sound at 2 %, test `UserData` copied):
- **`champtest`** (SRGrandPrix05, "Hammer Mixed", 9 opponents drawn): creation (`[OPPONENT00]`…`[OPPONENT08]`, credits unchanged: no entry fee), qualifying left then resumed in qualifying (`RaceSession=5`), five races (standings 10-8-6-5-4-3-2-1, `PolesTaken`, `PointsPosition`), "1 / 5 Races Completed" … "Finished", NEXT RACE hidden, totals (`TotalRaces=5`, `AvgStartPosition=10`, `AvgRaceDistance=10`, `AvgOpponentStrength=95`), `[PLAYERTRACKSTAT]` blocks in capitals; screenshot `menus3\preuves\pc_career_page_one_finie.png`.
- **`gaintest`**: 3rd at 95 %: W 207, P 1,050, qualifying 36; 1st: 1,065, 1,755, pole 266; season of 6 races: 11,287; lap of 90 s: 14; roundings 12.5 → 12, 13.5 → 14 (the note's values).
- **Grand Prix** Brianza_JR, `fxdrive`, exit by `seq`: "race gain, place 10 of 10, r 1.000, W 0.32" (0 credits, like the game); monitor with the drawn drivers (`pc_moniteur_pilotes_tires.png`).
- **Round trip of the player's `.cch`** (five careers): identical to the byte, except `AIRealism` taken again from the PLR at the write as before.
- Harness: `0.183 m, 7 impacts, engine dead 0, -221.43 (wall -251.4)`, 32 outputs identical to `refs_base`; VPK and PC without a warning.

**5. What remains**: closed on 16 November 2026 ("Menus, interface, championship and career: what remained open, closed"); the fines and "(-D credits)" are done by the race rules (`race_start.c` `fine`). Original list (evidence in the agent's report): the maximum power per car (+14332) is not exposed by the physics: the ratio of the powers is 1 (exact for a field of a single model; it changes the minimum of laps and the strength of the cars of a mixed field); the reference lap time for the gain of the laps is the estimate of the first AI (that of the AIW is not exposed); the fines do not exist yet in the port (race rules) and the disqualification message does not add "(-D credits)"; Restart Weekend starts again from practice 1 only if it is in the list (P1 always is in a championship).

### Menu settings (12 November 2026, `spec_reglages.md`)

Behaviour note: `docs/specs/spec_reglages.md` (A physics, B inputs, C camera, D wear and fuel, E weekend, championship, `ConfigOverrides`). What the menu audit (`menu_audit.md` §6) left without effect is hooked up like the exe.

**The player's physics** (A):
- `FWCenter` is counted from the middle of the **front** axle (`BodyCenter`, `RWCenter` and the diffuser from the rear), as the HDV says and as the exe does for the player and the AI. Before, the port counted it from the rear: the downforce of the formulas' front wing fell near the rear axle.
- `EngineBrakingMap`: the setting's value is a **percentage** of throttle per rpm; with q = value × rpm / 100, the pedal is spread again: throttle = (pedal + q)/(1 + q), on the pedal before the aids. Before: floor max(pedal, value × rpm) taken as a fraction, full throttle from ~8,000 rpm on the formulas set ≠ 0. No effect on the AE86 and the Hammer (setting 0).

**Steering** (B.5, `player_steer`): lock L(v) = L_set + (L_max − L_set)(1 + cos(π·v/V_r))/2 under `Steer Ratio Speed` V_r (20 m/s; L_max = top of `SteerLockRange`), factor φ = 1 − S(1 − cos(π·v/64))/2 on the command (S = 0.95 × `Speed Sensitive Steering`, 1 − S beyond 64 m/s), v the speed of the body; aid `Opposite Lock`: a command in the direction of the slide can reach the slip angle. The rack takes the command without a filter (the port's 10/s smoothing is gone; the old key `Speed Sensitivity` did not exist). The steering aid (`Steering Help`) was not ported; it is since "Phase 1: driving aids".

**Commands** (B.2 to B.4, `controls.c`, `main.c`):
- Axes: the game's curve on the Vita's sticks, taken as DirectInput axes X, Y (left) and RX, RY (right) of controller 0 (port choice): centre `Axis [00, a] Center`, dead zone `Dead Zone` at the centre only (the remaining travel is spread again up to ±1), then g(y) = s·y + (1 − s)·y², s = 2 × `Sensitivity` (0.5 = linear). The old fixed 8 % dead zone is gone: with the player's `Controller.ini` (dead zone 0) a drifting stick steers a little, as in the game; set the dead zone in the options. The free look (an addition of the port) keeps its threshold of 0.15.
- Digital command (button): 10·K per second (`Keyboard Steering / Throttle / Brake`, the handbrake takes `Keyboard Brake`), return of the steering to the centre at the same rate and 4 times faster on the side opposite to the key, throttle released 1.5 times faster during braking; with `Keyboard Weighted` = 1, weighted method (stiffness 40·K, damping `Keyboard Damping`, 2 = critical). Integrated per step of 1/360 s. The steering is analogue only if its two commands are on half-axes; a stick has no ramp. Default values: steering 2 /s, throttle and brake 5 /s (before: fixed 4-6 and 6-10 /s). `Keyboard Clutch` stays without effect (no clutch command).

**Fuel and wear** (D):
- The player's consumption × `Fuel Consumption Multiplier` (0 = none, n = n times) × `PlayerFuelMult` of the GDB, read at the preparation of the car; the engine heat stays that of the combustion. The AI's copies also take the multiplier (before, the AI burned without it while its strategy counted it).
- The player's wear, at each substep after the forces: ΔW = h·R·(T/T_opt)²·(4 + |c| + |p|)/6·σ·Fz·μ²·`Wear` of the TDF, R = M_t × `PlayerTireWear` × 3.2·`WearRate` × K set at fitting (K = 1 / initial slope of the normalised lateral curve, M_t = `Tire Wear Multiplier` read at fitting), σ = 1 − √min(K·F(x)/x, 1) (≈ 0 as long as the tyre grips), c the camber on `HeatDistrib[0]`, p the pressure difference on `HeatDistrib[1]`. At W = 0 the tyre bursts (the `flat` state of the port's damage); likewise in overheating beyond T_opt(1 + 1/`GripTempPress[1]`). The grip × the curve `WearGrip1` / `WearGrip2` (17 points, default 1 → 0.6875). Fitting: loading, return to the garage, tyres changed in the pits, other compound. Temperature: that of the port's thermal model (a single tread zone, not the game's three).
- Order of magnitude (harness `wear`, AE86 in a circle at 82 km/h, outer front tyre at 110 °C): 2.9 % of tread per minute on the tyre that slides, 0.5 % on the others.
- MFD, vehicle state page: bar of 29 px × W (green > 0.8, yellow > 0.5, red), wheel torn off without a bar.
- Reusable for the AI: the W / grip state is in the wheel of each copy, `phys_tyre_ai_wear` (TBC `AIWear`), `phys_tyre_wear_grip`, `phys_set_tyre_wear`. The AI formula (1 Hz, (1 − 0.2325 Σg)·Fz·`AIWear`·`AITireWear`·M_t) is in spec_reglages D.8, to hook up with `AIPitThreshold`.

**Weekend** (E.1, E.2):
- `Starting Pos` without a qualifying (test, Grand Prix without `Run Qualify`): place n, or **at random** within 1..N with 0 (N = player + AIs). With a qualifying or in a championship, the grid comes from the qualifying (the player starts last in a championship without a time). 105 ("Selected Season") not ported.
- `Race Finish Criteria`: 0 = R(`RaceLaps` × `Race Length`) laps (at least 2) and R(`Race Length` × `RaceTime` + 0.25) minutes, `RaceLaps` / `RaceTime` (or `RaceTimeScaled`) looked for in the GDB, then `DefaultScoring`, then the root of the rFm (5 laps and 120 min otherwise); 1 laps; 2 time; 3 laps **and** time. With two limits the first reached gives the chequered flag (player and AIs). The test word `laps=N` forces criterion 1.

**Championship** (E.3): the 26 season options are read and written in the `[CAREERSEASON]` block of the `.cch` (the game's format, order and comment, floats as `%f`), no longer in `rfvita_options.ini`. Opening a career: the current season (`CurSeasIndex`) gives the values; without a season or without a key, those of a new season (QUICK recording default, time scale 1), not the player's QUICK value. A change on the options page rewrites the career; changing series first saves the old one. CREATE SEASON (championship options page) creates the season of the chosen series (status 2, race 0, the player's vehicle, `[PLAYER]`, `EntryFee` debited); Resume takes up the season in progress of the same name. The `.cch` is rewritten with the sections the port does not model (keys of `[CAREER]`, `[PLAYERTRACKSTAT]`, header line, `[PLAYER]` / `[OPPONENTnn]` of the seasons); before, they were lost at each save. The championship's buttons now follow their page (before: message "next step"). The season's calendar is played since 16 November ("Championship and career").

**Driving camera** (C):
- Glances (`glance_step`, `attached_view`): on the nosecam, the cockpit and the TV cockpit, targets pitch = `Look Up/Down Angle` × (up − down), heading = `Exaggerate Yaw` × Y + `Glance Angle` × (right − left) + `Lookahead Angle` × s, roll = `Leanahead Angle` × s + `Look Roll Angle` × (roll right − left); each angle goes towards its target at `Glance Rate` rad/s at most (ramp, 7 rad/s), back to 0 on the other cameras; applied after the `OrientationRate` smoothing, as local rotations heading → pitch → roll around the eye. s = steering of the car looked at; Y = slide as a tent (10°, back to 0 at 180°), off under 10 m/s. Look Left / Right are now worth `Glance Angle` (0.75 rad) instead of a fixed 1.4 rad. Commands Look Up / Look Down / Look Roll Left / Look Roll Right added to the list (without a default key).
- Head (`phys_head_setup`, `head_step`, `head_offset`): the VEH's `HeadPhysics` file (looked for from the car's folder upwards: the AE86 takes `GameData\Vehicles\HeadPhysics.ini`), rigid head on springs Sliding / Normal / FreeDamping integrated at each substep of the player's physics, settled under 1 g at loading (the body's attachments take the sag). The player's cockpit only: eye = `Eyepoint` + displacement × `Head Physics`, orientation and `PositionOffset` turned by the rotation × `Head Physics` × `Head Rotation`, bounded by `MinPos` / `MaxPos` / `MinOri` / `MaxOri`. AE86 (harness `head`): 4 cm forwards and 1.3° downwards when braking at ~1 g, 8 mm backwards when accelerating. Rest point of the head: the cockpit's eye (`Eyepoint` + `PositionOffset` of COCKPIT), **port choice** (the exe was not read on this point).
- Far plane: read in the exe, it is indeed the `.cam`'s `ClipPlanes` × f_AD (factor of `Auto Detail Framerate`, 1 with 0); the `.scn` gives only its creation value. The AE86's cockpit cuts at **700 m** in the real game: the port (commit f9e6a83) was right, nothing changed. `Auto Detail Framerate` stays without effect (f_AD = 1). **Corrected on 28 November 2026**: the game copies the SCN's `View=mainview` far plane into every vehicle camera at `CamMan::Init`; the `.cam` gives only the near plane (see "The view distance of the track's SCN").

**Checked**: `sim.exe wall` (0.066 m, engine dead 1; full line in §5), `aicap` AE86 unchanged (15.22 / 15.64 / 15.59 m/s² for 15.54 / 15.55 / 15.62, ratios 1.02 / 0.99 / 1.00). Vita3K at Brianza_JR, word `pittest` (see "Resuming") and `seasontest`.

### Physics (state)

Player: the game's multibody model (see "Phase 3: multibody"), steps of 1/360 s integrated at the midpoint (see "Phase 2: integrator"). AI: its model, in passes per tick of 1/40 s, then the game's collision pass at 40 Hz (see "Phase 4: annexes"). Mass / inertia / CG / aero / suspensions / TBC / differential / brakes / tyres (curves, camber, temp, pressure) / body collisions / damage (wings, wheels, GEN debris) / pits (limiter, refuelling, tyres, body).

Constants **not in the files**, fitted on telemetry: none since 16 November 2026. `CLUTCH_RATE_SCALE` (2.5, clutch of the AI's start) is replaced by the game's rule, `ClutchTorque` / the maximum full torque ("Player physics: what remains of work item 10").

`TYRE_ROLL_HEAT` / `SLIDE_HEAT` / `COOL` and `CAMBER_THRUST` disappeared with the game's tyre ("Phase 1: tyre"), `BODY_COLL_SPRING` / `DAMPING` (wall spring of the AIs) with their pass at 40 Hz ("Phase 4: annexes"). `FLAT_GRIP` / `FLAT_RATE` / `FLAT_ROLLING` and `camber_effect` now serve only the AI.

`sim.exe wall` is the non-regression test of collisions / engine failure.

#### Phase 0: reading the files like the game (12 November 2026, `spec_physique_inventaire.md` §3, §4.2–4.7, §4.13.1–4.13.10, §4.14.1–4.14.4)

No change of model (one body, massless wheels, Euler): only what the port reads and how.

**Ported** (`physics_files.c`, unless stated):
- **Line reader** (§3.1, `parse_kv`, `kv_find`, `kv_value`): comment `//` outside quotes; keys and sections ignoring case (also the keys of the PM, `pm_field`); the **last** occurrence of a key wins; in the HDV and the TBC an empty line closes the section (a lone comment line does not); `+=`, `-=`, `*=`, `/=` apply component by component to the current value of the same section, or to the default if the key has no value yet (resolved in `hdv_f`, `phys_engine`, `dmg_f`); a range `…Range` written twice makes only one setting, the last (`collect_settings`).
- **Upgrades and merged HDV** (§3.3, `up_load` (`upfile_load` since 30 November 2026), `up_levels`, `up_track_entry`, `up_merge`, `veh_hdv_merged`): file `Upgrades=` of the VEH (levels of each `UpgradeType` numbered in the file's order, lines `HDV=`, `UpgradeClass` and `AIList`) and `TrackConfig*.ini` of the same folder (read by name order). Levels: base list (player: installed levels, `apps_upgrade_levels` at the end of `apps.c`; AI: `AIUpgradeClass`; missing type: 0), then the first entry whose name equals the GDB's `TrackName` (ignoring case), otherwise the first `*`; a class replaces the whole list, a list `Type=level` sets only its types. Merge: base HDV, then for each type an empty line and the `HDV=` lines of the level. `TireBrand`, `[ENGINE] Normal`, `PhysicalModelFile`, `GearFile`, `DamageFile` and all the keys come from the merged text. `race.c` calls `phys_set_track(gdb)` and `phys_set_upgrades()` before `phys_load`. The AI: `phys_def_load` merges with its `AIUpgradeClass`; one definition per HDV **and** levels; `phys_same_vehicle` also compares the levels. The GDB's `RestrictorPlate` (true, yes, 1) takes the engine `RestrictorPlate=` of the HDV (§4.15.1; only Jacksonville has it).
- **Values of the settings** (§4.14.1–4.14.4): wings, radiator and brake ducts enter by their value (min + step × notch), no longer by the notch. A wing acts only if its `DragParams` are read. The game's defaults: `BodyDragBase` 0, `BodyMaxHeight` 0, aero centres 0 (instead of 0.4, 0.2 and y = 0.3). The port has no fenders (`[LEFTFENDER]`): nothing to change.
- **TBC** (§4.13.1–4.13.10, `load_tyres`): counted first, without a cap on curves or compounds (`CURVE_MAX` = 4 removed); one block per wheel (`FRONTLEFT:` … `REARRIGHT:`, `FRONT:`, `REAR:`, `LEFT:` = FL + RL, `RIGHT:` = FR + RR, `ALL:`, `NONE:`), copied whole into its wheels at the next label then reset to the defaults; keys before any label lost. Wheel i takes block i of its compound (`Car.tyre[4]`). Defaults of the constructor: `MinSpeed` 13, `DryLatLong` 1.3, `Radius` 0.325, `LoadSens*` (−2e-5; 0.1; 45,000), `Lat/LongPeak` (0.1; 0.2; 30,000), `CamberLatLong` (2.5; 0.1; 0), `RollingResistance` 1,000, `SpringBase` 50,000, `Damper` 500, heating, `Temperatures` (90; 86.7), `OptimumPressure` 139, `GripTempPress` (0.9; 0.9; 0.6), `HeatDistrib` (0.18 rad; 36 kPa), `AIPeakSlip` 0.0625. Among the installed TBC, only `MinSpeed` is missing (48 out of 49): it is the only default that changes anything.
- **Garage and suspension** (§4.2, §4.4–4.7): `CGRight` is the share on the **right**; `ToeIn` is the total toe, half per wheel (the AI already took half); `ApplySlowToFastDampers` copies the slow notch onto the fast notch when both ranges have as many notches (`garage_rules`, at the end of reading and at each `phys_apply_settings`), instead of adding the values; compression bump stop after `BumpTravel` + ride height − `Packer` of travel; rebound stop beyond `ReboundTravel` + ride height (same coefficients, kept only if it pulls); defaults `BumpTravel`, `ReboundTravel`, `BumpStopSpring` at 0.

**Measurements** (harness `upg <veh> [gdb] [Type=level…]`, added to the local `sim.c`):

| NSC (Centennial), Orchard Lake, level 0 | Before | After |
|---|---|---|
| `[FRONTWING]` | absent | present: C_D 0.025, C_L −0.625 |
| Rear wing C_L / C_D | +0.320 / 0.016 | **−0.120** / 0.069 |
| Radiator in the aero | notch 5 | **75** (body C_D 0.236 → 0.288) |
| Fast FL (wheel) compression / rebound | 6,767 / 20,301 | 2,538 / 6,767 N·s/m |
| Static load FL / FR | 3,514 / 4,262 N | 4,262 / 3,514 N (55 % on the left) |
| Toe per front wheel | −0.256° | −0.128° |
| Bump stop FL / RL | 0.010 / 0.026 m | 0.119 / 0.230 m; rebound −0.181 / −0.102 m |
| Radii left / right | 0.3535 / 0.3535 | 0.3535 / 0.3583 |
| `MinSpeed` | 3 | 13 |

Joesville (level 2): tyres `NSC06_shorttires`, `BrakeTorque` 3,000 → 4,110 (× 1.37), `BrakeOptimumTemp` 475, brake ducts 2. Jacksonville (level 1, plate): mass 1,598.01, `NSC06_platetires`, engine `NSC06_restricted_engine`, rear wing C_L −0.09, radiator 40. Brianza_JR (absent from `TrackConfigsBase.ini`): level 0. A Hammer AI `HammerGT` takes its levels from `AIList` (tyres `lvl2`, wings, `BrakeTorque*=1.20`).

AE86 (no `HDV=` line at level 0): 6 curves instead of 4 (the rear at last takes `LongRearDecel` / `LongRearAccel`), fast 6,224 / 11,265 → 1,614 / 3,890 (same number of notches, notch 3 copied), front toe 0.106° → 0.053° per wheel, bump stops 0.089 / 0.096 → 0.076 / 0.075 m and rebound −0.082 / −0.104 m; aero unchanged (setting terms zero), `MinSpeed` of the file (3). `aicap` AE86 identical: 15.18 / 15.63 / 15.62 m/s² for a table 15.54 / 15.55 / 15.62.

`sim.exe wall` (Hammer): `highest origin after the hit 0.066 m, 1 impacts, engine dead 1, final x -377.44 (wall -391.4)` instead of `0.072 m … -402.64 (wall -406.6)`. Causes, checked by undoing one rule at a time: `MinSpeed` 13 (the Hammer TBC has none) makes the start less wheelspinning (27.3 instead of 23.6 km/h at 2 s, 49.7 instead of 43.7 at 4 s; telemetry of the real game, Hammer at Orchard Lake, throttle dosed: 30 to 35 km/h at 2 s, 57 to 63 at 4 s); the toe divided by two changes the drift of the heading during the straight (−0.75 instead of −0.81 at 20 s), hence the place of the wall. With `MinSpeed` 3 and the whole toe, the wall is found again at −406.6 and 151.4 km/h; the height then goes from 0.072 to 0.068 m (bump stop with the ride height). The reference line of §5 and of `AGENTS.md` has been updated.

**Not ported or uncertain**:
- `VehicleConfig*.ini` of the tracks: none installed, and the key they compare (`VehicleClassSetting` of the `.SVM`) is not described: not ported.
- `[ENGINE]` keys of the HDV in the engine reader (order of the lines, `GeneralTorqueMult*=`…), `LimitFastDampers`, positions of the wheels (§4.3), `Undertray%02d` and defaults `UndertrayParams` (ported since, see "Phase 1: aerodynamics"), `TireBrandOverride` of the GDB (absent everywhere), rules for refusing a curve: remain from phase 0 of the plan.
- Uncertain, chosen behaviour: an operator without a previous value applied to the default only where the port reads with a default (`hdv_f`), ignored by the direct readings (`PushrodSpindle`, feelers); operand shorter than the value: remaining components unchanged; the keys read without an operator by the exe (`…PeakYaw`, `WedgePushrod`) accept it here (not read by the port); line of spaces = empty line; a key after an empty line, before any header, is kept outside a section; several `TrackConfig*.ini`: order of the names, first entry found; unknown `TrackConfig` class: list kept; level beyond the last: no line; `RestrictorPlate=` absent from the HDV: `Normal=`; `Name=` anywhere in a compound; default `Temperatures` (90; 86.7) read in the table.
- The rebound stop acts only as long as the tyre carries load: without a wheel mass, it does not hold a hanging wheel (phase 3).
- The 3D models (`spin.c`, lines `GEN=`) still follow the installed levels, not the track configuration.

#### Phase 1: suspension corner by corner (12 November 2026, `spec_suspension_coins.md`, inventory §4.2, §4.5–4.11)

The player only: the AI keeps its own fields (`w->bump_stage`, `c->arb`…), except the height of the CG and the density of the fuel, which are rules of the vehicle's loading.

**Ported** (`physics.c`, `Leg`, `leg_damper`, `leg_stops`, end of `phys_apply_settings`, `step`):
- **Leg** from `PushrodSpindle` to `PushrodBody` (defaults (0; −0.1; 0) and (0; 0.2; 0)). c = vertical component of its direction, s = 1/c² with `AdjustSuspRates` (default **1**). Everything is computed on the leg: compression x from the free length, speed v; the force reaches the wheel × c.
- **Reference pose**: x = 0 is the static pose **without fuel**, like the game. Rest load `rest_load` = `Mass` × g split by `CGRear` / `CGRight`; the fuel then pushes the car down. The free length is set like the game: the sprung load of the corner (without unsprung masses or fuel) over k_c = `Spring` × `SpringMult` + ½ third spring.
- **Dampers**: coefficients × `DamperMult` × s; slow/fast switch at the leg speed s × `BumpStage2` (signed, `ReboundStage2` negative), defaults 0, continuous law.
- **Bump stops**: thresholds (`BumpTravel` + RH + δ − `Packer`)/√s and (`ReboundTravel` + RH + δ)/√s, δ = static deflection; force (k_b + k_bm·e)·e + v·(c_b + c_bm·e), coefficients × s, kept only if it pushes (compression) or pulls (rebound), damping included.
- **Anti-roll bars**: K = ½ × value × a, a = ½(1/c²_L + 1/c²_R); value = v + `Base` (by spring) or `Rate`₀·v^`Rate`₁ + `Base`; the front alone is removed at v = 0 with `AllowNoAntiSway` (default 1). Force on the leg lengths, if both wheels are attached. `Base` is a stiffness (the comment "diameter" of the NSC HDV is wrong for the exe).
- **Third elements** (FBMW07, Formula IS): same law on the mean compression of the two legs, × a, without `SpringMult` or `DamperMult`, thresholds with the mean ride height and deflection, half of the force on each leg.
- **`Wedge`**: the RL free length grows by value × (−c × `WedgePushrod`) after the pose (preload). **`SpringRubber`**: k += s × `SpringMult` × R if the notch is not 0, without changing the free length (no effect on the installed files).
- **Masses**: `Mass` includes wheels, uprights, axle (masses of the PM, now read) and 0.5 kg of tank; fuel **0.74 kg/L** (instead of 0.742); `CGHeight` (default **0.2**) is the height of the sprung body alone above the reference plane; the unsprung masses are at the wheel centres, the tank at `FuelTankPos` minus the sag of its spring (g / `FuelTankMotion`₀).

**Check** (harness `upg`, lines `leg` / `axle`): FBMW07 front left c 0.504323, k 369,582 N/m, static compression 4.202 mm, bump stop at +19.0 mm and rebound at −19.0 mm of wheel, dampers 17,693 / 9,829 / 35,385 / 17,693 N·s/m, thresholds ±0.2359 m/s, bar and third element 275,220 N/m: identical to the table of `spec_suspension_coins.md` §8. NSC: bump stops at 118 / 209 mm at the front, 230 / 255 mm at the rear; front bar 116,232 N/m on the legs, rear 270 N/m.

**Approximated while waiting for phase 3** (done since: "Phase 3: multibody"): the leg stays vertical at the hub, with the spring's share in the travel (in series with the tyre, without the third element); the leg speed is a finite difference; a wheel in the air hangs at its rebound stop (or at the free length).

#### Phase 1: brakes and engine (12 November 2026, `spec_freins_moteur.md` §2, §3, §4.5, §4.6, §5, §7)

The player only. The AI keeps `torque_at`, `engine_output`, `engine_heat`, `ai_brake` and its mass `Mass` + 0.74 × litres. The reading is common: its defaults matter only for a missing key, and no installed file lacks one. `aicap` AE86: 15.39 / 15.68 / 15.70 m/s², identical.

**Ported** (`physics_files.c`: `load_engine`, `engine_curve`, `engine_table`, `throttle_chain`, `starter_step`, `starter_launch`, `engine_torque`, `brake_fade`, `brake_disc`, `tank_apply`, `aid_penalty`, `engine_heat_after`, `after_pass`, plus `step`, `integrate`, `place_core`, `phys_apply_settings`):
- **Reading of the engine** (§2.1).
  - The `[ENGINE]` sections of the merged HDV are read line by line. `Normal=` (or `RestrictorPlate=` with the plate) reads the engine file at that place: a key written before is overwritten by the file, a key written after wins.
  - The operators act on the current value, in the file's units. The `[ENGINE]` lines of the upgrades are read again without reloading the file: the Hammer "GT Engine" gives `GeneralTorqueMult` 1.5, `RevLimitRange` 6,600 rpm.
  - The `RPMTorque` table is that of the last file that has points.
  - Defaults of the constructor: `IdleRPMLogic` (100; 200) rad/s, `IdleThrottle` 1 bounded to [0; 1], `FuelConsumption` 4.4·10⁻⁵, `RevLimitRange` absent = 0, `SpeedLimiter` 1, `OnboardStarter` 1, `StarterTiming` (1.4; 0.4; 1.5), multipliers 1, boost and ram 0.
  - The ranges of the HDV's `[ENGINE]` go through the engine's list, without a duplicated setting.
  - No more fallback curve: without `RPMTorque`, the torque is zero.
- **Torque table** (§2.2, §2.3).
  - One entry every 8 rad/s, 2 + ⌊ω_d/4⌋ entries, stored in the `VehDef` by `phys_apply_settings`.
  - Interpolation in the file's points, extended in a straight line on both sides. Speed divided by `TorqueCurveShift`.
  - `GeneralEngineBrakeMult` on the negative values (full throttle under 200 rad/s). Average when the closed-throttle torque exceeds the full-throttle one.
  - Bell of `GeneralTorqueMult` / `GeneralPowerMult` around the maximum power.
- **Torque at the step** (§2.4): engine speed at the start of the step, capped at 2·ω_d. Under 2 rad/s, the closed-throttle part is brought linearly back to 0. In reverse, the engine only resists.
- **Throttle chain** (§2.5), after the engine braking map and the traction control:
  - rev limiter as a **min**;
  - speed limiter on the speed that the engine speed gives (base radius of the driven wheels, 0.5 m/s wide), only if the car has `SpeedLimiter` (`phys_speed_limiter`);
  - idle **without hysteresis** (`idle_on` now serves only the AI);
  - starter;
  - final factor: nothing without ignition, without fuel or with a dead engine; misfires under 0.9 L.
  - The automatic clutch reads the pedal; the engine takes the final γ, which the consumption reads too.
- **Starter and stall** (§2.6).
  - At placement: engine stopped, ignition off, then the driver gets in: starter with the `StarterTiming` delay.
  - At the end of the delay, in neutral or with the clutch open, the engine speed rises by 9·idle₀ per second up to idle₀.
  - Automatic restart under idle₀/128: `OnboardStarter`, or car stopped in the pit lane, and no Starter key (`phys_set_starter_bound`).
    - The automatic gearbox (`Shift Mode` 2 or 3) asks for neutral.
    - In gear, clutch closed: wait, then message "Select neutral or disengage clutch to start engine" at 3 s (`phys_take_message`).
  - Starter key (`phys_starter`): delay, under condition C.
  - `phys_engine_start(1)` (its parameter `immediate`) for the grid: `race_start.c` `player_to_slot`.
  - The instant restart of `driveline` and the jump of `phys_starter` are removed.
- **After each step of 1/360 s** (§2.7, §2.8, M7).
  - Fuel at the final γ, if the tank was not empty at the start of the step.
  - Mass of the tank.
  - Oil and water: the oil pressure follows the **new** temperature. The temperatures are doubles: as floats, at 360 Hz, they settled 0.3 K under the equilibrium.
  - Then the four discs. Consumption and heat are taken from the torque.
- **Brakes** (§3).
  - Reading: `BrakeOptimumTemp` and `BrakeResponseCurve` in the order of the lines; sentinel → ± `BrakeFadeRange`.
  - The game's defaults: 1,000 N·m, 500 °C, 1,250, `SpinInertia` 1, `FrictionTorque` 1, heating, cooling, wear, failure.
  - Missing setting = 0: `Fuel`, `BrakePressure`, `RearBrake`, `HandbrakePress`.
  - Preparation: coefficients × e₀ (last notch of `BrakeDiscRange`), failure thickness drawn at placement, disc at the air temperature, useful torque = `BrakeTorque`.
  - Command at each step:
    - pedal held as long as no gear has been engaged;
    - pressure × share of the axle;
    - handbrake on each rear wheel, with its `BrakeTorque` and its fade;
    - nothing on an axle that has lost a wheel;
    - capacity = command × useful torque (`FrictionTorque` stays in `resist`).
  - After the step:
    - P = |ω| × applied torque (after the port's ABS);
    - ambient = ½(air + track), with the GDB's `TrackTemp` read by `phys_set_track`, otherwise air + 1.5;
    - brake ducts with the forward speed of the wheel point;
    - flux divided by the thickness;
    - fade as a half-cosine, floor 0.5, with the temperature before the step;
    - wear as P·T³, no wear if `Failure Rate` = 0;
    - a failed disc no longer brakes;
    - wheel inertia = `SpinInertia` + `BrakeDiscInertia` × thickness, at each step.
- **Mass** (§4.6, §5).
  - Tank = penalties + 0.74 × litres beyond `Mass`, recomputed at each step as long as fuel remains.
  - The CG is between the CG without fuel and the anchor (middle of the rear axle at the reference plane + `FuelTankPos`, minus the sag of the spring).
  - Inertia + μ·d² per axis.
  - Penalties: `[AIDPENALTIES]` × `Mass`, bounded to 10 %; level 2 of TC = average; `Steering` level 3 = 0.02 by default. They apply to the effective levels (ABS forced to 2 by Stability or Brake Help, automatic clutch with the automatic gearbox, Lift and Blip).
  - Between two calls, the car keeps `Mass` + 0.74 × litres at the setting's CG and the HDV's inertia: this is what the copies and the tables of the AI read.

**Check** (harness `fm`, values of §8 of the spec):

| | AE86 | NSC level 0 (Brianza_JR) | Hammer |
|---|---|---|---|
| Torque full / γ 0.5 / closed | 7,000: 178.12 / 68.63 / −40.86; 12,500: 66.60 / −8.10 / −82.80 | 10,000: 208.93 / −65.48 / −339.89; 12,500: −290.00 / −628.48 / −966.96 | 3,500: 329.65 / 125.48 / −78.70; 10,500: −25 / −185 / −345 |
| Near 0 | 1 rad/s: −3.81 / −4.99; 0: 0 / 0 | 0 rad/s full throttle: +16.28 | — |
| Limiter γ = 1 / γ = 0 (rpm) | 10,987.5 / 11,012.5 | 9,575 / 9,625 | 6,125 / 6,275 |
| Idle floor at mid-range | 0.25 | 0.20 | 0.375 |
| Starter | 2.5 s + 0.4 n | 1.5 s | 1.5 s |
| Full-throttle flow | 0.0423 L/s (9,000) | 0.0531 L/s (9,000) | 0.0282 L/s (5,500) |
| Front brake hot / cold, rear hot / cold (N·m) | 939.6 / 469.8, 281.5 / 140.7 | 2,190 / 1,885, 810 / 697 | 1,330 / 1,145, 570 / 491; handbrake 950 × f |
| Wheel inertia front / rear | 0.3809 / 0.6201 | 1.6512 / 1.7402 | 1.4166 / 1.5914 |
| Front cooling (0 / 100 / 200 km/h) | 61.7 / 37.5 / 26.9 s | 27.3 / 20.2 / 16.0 s | 27.3 / 20.2 / 16.0 s |
| Mass; penalties | 857.18 kg; Steering 3 + Stability 2: +32.60 | 1,635.49 kg; TC 2: +5.51, ABS 2: +6.30 | 1,629.6 kg; Steering 3: +32.0 |
| Braking (spec: same law, no locking) | 120 → 50 from 20 °C: 2.57 s, 190 / 58 °C, 64 K/s; from 160 °C: 1.79 s, 313 / 206 °C, 124 K/s | 160 → 60: 2.82 s, 308 / 125 °C, 142 K/s; from 250 °C: 2.86 s, 497 / 346 °C, 152 K/s | 140 → 50: 3.84 s, 330 / 154 °C, 117 K/s; from 250 °C: 3.94 s, 508 / 371 °C, 123 K/s |
| Oil / water at equilibrium | 143.7 / 115.2 °C | 117.4 / 112.6 °C | 76.9 / 73.9 °C |

- All the torques and all the f(T) of §8 are found to the hundredth.
- Hammer "GT Engine": 319.79 / 483.79 / 396.54 / 229.03 N·m at 1,000 / 3,500 / 5,500 / 7,000 rpm, −152.08 with the throttle closed at 5,500.
- NSC level 2 (Joesville): 4,110 N·m, 475 ± 650 °C, 3,000 / 1,809 / 1,110 / 669 N·m, cooling 27.3 / 17.9 / 13.3 s, braking from 475 °C in 2.08 s at 706 / 560 °C.
- Speed limiter of the Hammer at 100 km/h: γ = 1 up to v_m = 27.28 m/s, 0 from 27.78.
- Inertia of the fuel: AE86 μ 40.1 kg, +160.4 in yaw, +161.1 in pitch; Hammer +39.5 / +40.2.
- Remaining differences:
  - NSC brakings: 1 to 2 °C and 0.02 s more than the spec;
  - oil of the Hammer: 76.9 instead of 76.7 °C, but the same law recomputed outside the port gives 76.92;
  - yaw of the NSC: +225 instead of +213, because the harness places the wheels of all the vehicles like those of the Hammer, and the spec gives only approximate values.
- `starter` (Hammer): engine running at 1.6 s. Stalled in gear, clutch closed: message after 3 s; in neutral, it starts again 1.5 s later. With `Shift Mode` 3, the gearbox asks for neutral itself.

**`sim.exe wall`**: `highest origin after the hit 0.064 m, 1 impacts, engine dead 1, final x -334.58 (wall -345.3)` instead of `… -380.53 (wall -395.9)`.
- The engine runs at 1.59 s: delay of 1.5 s, then launch.
- The wall is placed at 20 s: the car drove 1.59 s less, hence the wall at −345.3 and 146.8 km/h instead of 152.8.
- Wall placed at 21.59 s (same driving time): −395.0 and 152.8 km/h. The rest of the difference (0.9 m) comes mostly from the inertia of the fuel (+2 % in yaw on the Hammer): without it, −395.7.
- The height after the hit and the engine failure do not change.

**Approximated or postponed**:
- Reaction of the engine on the body (M4): with the transmission. `ClutchInertia` stays on the engine side in gear (the game puts it on the input shaft, gearbox side). Done since: see "Phase 1: transmission".
- ABS, traction control, Stability Control, Spin Recovery, Steering Help and Brake Help (§4.1–4.4): unchanged, they wait for the tyre's outputs. The ABS and the traction control keep `grip_used` and the PLR's keys read as they are. Lift and blip stay before the engine braking map (transmission). Ported since: "Phase 1: driving aids".
- Torque applied at the brake: the whole capacity on a turning wheel. Speed of the carrier: that of the body's wheel point. Tank: point mass fixed at the anchor. These are the approximations of §7.2.
- **Hook-ups to do in `race.c`** (this work did not touch it):
  - call `phys_speed_limiter(g_limiter, race_pit_limit_kph() / 3.6f)` at each frame and remove the cut on the body speed (`race.c`, cut at "limit − 1 km/h", which still acts on all the cars);
  - `phys_engine_start(1)` after the replacement on the grid in formation and in the race (`player_to_slot`);
  - show `phys_take_message()`;
  - `phys_set_starter_bound` if a Starter key is bound (none by default on the Vita).
- Not ported:
  - the message "Your speed limiter is on but…" and the forcing by Autopit (k = 1 m/s);
  - the starter's sound;
  - the water pressure;
  - the retirement reason 5 (failed brake), the factor `flt_9D4B34` of `Failure Rate` 2 and 3 (the s of the annexes spec), boost and ram, engine life, failures and launch control: ported since, see "Phase 4: annexes".

**Uncertain**:
- Misfires at the end of the tank: the port's noise at 4 Hz, the game's table being unknown and assumed uniform. Delay of the starter: normal draw, on a separate sequence so as not to move the draws of the damage.
- "Clutch fully in": the port has no clutch pedal. The automatic clutch open, or neutral, is taken.
- Starter command not bound by default. `byte_AB8ADC` is assumed not to block; phase 2 (pre-race presentation) is ported, see "Pre-race presentation…".
- Defaults kept from the port, for want of a default in the game:
  - `EngineInertia` 0.2 (the game sets none);
  - no launch logic without `LaunchRPMLogic` (the game's default (300; 400) rad/s, not applied: only the AI reads it).
- `TrackTemp`: the first value of the GDB (read by `phys_set_track`). Since 13 November, `race.c` gives the session's air (`track_weather`); the track − air difference stays that of the file's first value: `track_weather` also gives the session's track, `physics.c` lacks a way to receive it (Orchard Lake in the race: 28 °C of air, track 28 + 6 = 34 instead of 32).
- The `RPMTorque` lines of the HDV itself are ignored (none installed).
- Levels of the aids read once per call of 1/60 s: the switches arrive between two calls.

#### Phase 1: tyre (12 November 2026, `spec_pneu_joueur.md` §2–§4, §7.2, §7.3; inventory §4.13.3–4.13.19)

The player only. The AI keeps its tyre (`ai_tyre`, `ai_load_curve`) and, for its tables, `curve_at`, `curve_peak_slip`, `peak_slip`, `load_sensitivity`, `camber_effect` and `FLAT_*`: the AI's natural spline (`data`, `d2`) stays next to the player's cubics. `aicap` AE86 identical byte for byte: 15.39 / 15.68 / 15.70 m/s².

**Ported** (`physics_files.c`: `curve_hermite`, `slip_curve`, `load_cubic_set`, `peak_set`, `camber_shape`, `tyre_consts`, `tyre_mount`, `tyre_fresh`, `tyre_series`, `tyre_deflection`, `tyre_eval`, `tyre_idle`, `tyre_after`, `ground_relief`, tyre block of `step`, `after_pass`):
- **Reading**: `WetLatLong`, `Width`, `PneumaticTrail`, `Rim` (defaults 0 → `Radius`/2; 750,000; 7,500; 3), `OptimumPressureBase` / `OptimumPressureMult`, `TempAndPressGrip`. GDB: `FrontTireHeatMult` / `RearTireHeatMult`, otherwise `TireHeatMult` (`phys_set_track`).
- **Curves** (§3.6): Hermite with centred tangents (m₀ extrapolated, last tangent zero, last segment constant), built in double from the raw points, stored per segment in local coordinate. Normalisation by the true maximum, at the fractional abscissa X_p. Beyond the peak, linear advance in `DropoffFunction`, c₈ = (1 − D)/(`Step`·X_p).
- **K** = 1/((C + C + C + C)·2500), C = lateral curve at (10⁻⁴; peak 1), set by `tyre_consts` (field `wear_k`).
- **Peak** as a half-cosine on Fz + S₁·V. **Sensitivity** cubic per axis in min(Fz, c), a ← −|a|, b bounded to [0; 1].
- **Slips** (§3.4): V = planar speed of the hub, divisor max(V; `MinSpeed`); slip point r − d/2 under the centre, rotation at the radius (r − d/2)·cos γ; lateral s = sine of the slip angle.
- **Blend** (§3.7): s_p and μ blended by λ = |s_x|/(|s_x| + |s_y|); braking curve if the hub's forward speed and s_x have the same sign, traction curve otherwise, continuous blend under 1 m/s; F̂ = F_T + λ(F_L − F_T).
- **Fmax** = μ·μ_s·Φ·Fz, × S₀/(S₀ + V) if S₀ > 0 (and not S₀ > 1). μ_s = `DRY` − w(`DRY` − `WET`) of the material.
- **Force** opposed to the raw slip vector. **g** = min(1; K·F̂·s_p/|s|), **u** = K·F̂·(s_p(1 − h₁) + h₀h₁)/|s|; both 0 without contact (the port set `grip_used` to 1 in the air).
- **Camber** (§3.10): the game's γ (> 0 when the top leans to the right) drawn from the port's geometry; thrust `CamberLatLong[1]`·Fmax·g·shape(γ) towards the side where the top leans; longitudinal loss × (1 − |γ|·C₂·2/π); no more grip gain. `CAMBER_THRUST` and `camber_effect` removed for the player.
- **Radius** r = `Radius` + `RadiusRPM`·|Ω|; the contact grows by `RadiusRPM`·|Ω| (static pose kept at the model's radius); torque arm r − d.
- **Vertical**: d = Fz/k, the rim (`Rim[1]`) in parallel beyond r − R_rim; k = `SpringBase` + `SpringkPa`·P recomputed after each step. The tyre–spring series starts from the absolute deflection (d_ref = rest load / stiffness of the setting): a hot tyre lifts the car, a punctured tyre lowers it towards the rim.
- **Rolling resistance** (`RollingResistance` + `RESISTANCE` of the material)·d, linear under 1 rad/s; `FLAT_ROLLING` now serves only the AI.
- **Pneumatic trail** √g·`PneumaticTrail`·Fz: the lateral force applies that far behind the contact (still at the roll centre).
- **Static grip anchor** (§3.12, inventory §4.13.15): one evaluation per pass. Forgotten from `MinSpeed`, at 3 cm or at 5 m/s of slip, then set again under the hub. It advances by (r − d/2)·h·Ω along the tyre. Spring 75·f·Fmax (decreasing from 1.5 to 3 cm), damper 2√(k·Fz), 0.4 across and 0.1 along, f = (1 − 0.2|v_c|)(1 − V/`MinSpeed`). Cap (1 + 0.1f)·Fmax, beyond which the anchor slides. Its derivatives along the tyre, (r − d/2)(k·h + 0.1c·cos γ), enter the implicit term `dfx` of the rotation: explicit, it diverges at 360 Hz.
- **After each step** (`tyre_after`, called by `after_pass`, dt = 1/360 s):
  - three zones and carcass, in double; weights of the zones according to the camber and the pressure;
  - rolling heating |Ω|·H₀·m·d and sliding heating σ·Fz·μ_s²·H₁·m·K, σ = 1 − √min(u; 1);
  - conduction to the track weighted per zone, convection to the air (3D speed of the hub), exchange with the carcass taken at the start, carcass bounded to [273.16; 546.32] K;
  - air and track from the GDB's weather (`AmbientTemp`, `TrackTemp`, defaults 20 and 21.5 °C);
  - relative pressure P = (P₀/T_start)·T_c, ratio fixed at fitting;
  - wear (accumulated in double) with u, T̄, P and γ of the new model; burst at wear 0 or in overheating; Φ = (1 − ½g²)·WG instead of `tyre_condition`.
- **Puncture** (§4.6, wear, overheating or hit, as long as `dmg.flat` is set): `SpringBase` × 0.18, Dry × 0.7 (dry–wet difference unchanged), P/T = min(P₀/4; 10 kPa)/T_start. `FLAT_GRIP` / `FLAT_RATE` now serve only the AI.
- **Fitting** (`tyre_mount`): at loading, at a change of compound (at the end of `phys_apply_settings`, with the setting's pressures) and by `phys_new_tyres`. The pose (`place_core`) also resets zones, carcass and pressure to T_start and P₀. Φ is 1 only at construction.
- **TDF relief**: (`BumpAmp`/4)(sin kx + sin kz), k = 2π/max(`BumpWavelen`; 0.4), without `Sink` (read, never used by the game). The AI takes the same relief since 15 November 2026 ("Ground of the AI's wheels (the game's rule)").
- **Outputs**: `grip_used` = g, read by the ABS, the traction control and the automatic gearbox without changing their law (the ABS still acts when the wheel turns slower than the ground); `tyre_use` = |s|/s_p; `phys_tyre_out(g, Fmax, u)` in `physics.h` for the port of the aids.
- Removed: `TYRE_ROLL_HEAT`, `TYRE_SLIDE_HEAT`, `TYRE_COOL`, `CAMBER_THRUST`, `AMBIENT` for the tyres, the offset of 101.3 kPa, the 0.3 floor of `tyre_condition`.

**Check** (harness `tyre <veh> [gdb]`, added to the local `sim.c`; values of §8 of the spec):

| | Spec | Port |
|---|---|---|
| Curves (N, `Step`, D, y_max, X_p, m₀/y_max) | §8.1: AE86 X_p 7.2989 / 7.2511 / 7.3008 / 7.2552; `Default` 11.1989 | identical |
| `LatFront` at X = 0.5 / 3.5 / 7 / 8 / 100 / 340 | 0.199248 / 0.877025 / 0.999669 / 0.999477 / 0.973178 / 0.929692 | identical |
| C_LatFront(s; 0.16715); drop D = 0 and −0.09 | §8.1 | identical to 10⁻⁶ |
| K AE86 front / rear; NSC, Hammer | 0.323507 / 0.345734; 0.50207 | 0.323507 / 0.345733; 0.50207 |
| μ/Dry and s_p AE86 at 1,500 / 2,500 / 3,500 N | §8.2 | identical |
| NSC at 2,000 / 5,000 / 7,000 / 10,000 N (V = 40) | μ/Dry 0.9773 / 0.8925 / 0.8123 / 0.6739; s_p 0.0709 / 0.1115 / 0.1498 / 0.2112 | identical |
| Hammer at 3,000 / 5,000 / 7,000 N | 0.9645 / 0.9182 / 0.8580; 0.1361 / 0.2032 / 0.2609 | identical |
| Forces AE86 front (10 cases of §8.3) and rear | e.g. s_y 0.10: −2,957.5 N; (±0.10; 0.10): ∓2,208.8 / −2,208.8 N; rear −3,180.4 / +2,755.2 N | identical to the tenth |
| Blend under 1 m/s (u = 0 / +0.5 / −0.5 / ≥ 1 / ≤ −1) | 0.9521 / 0.9525 / 0.9518 / 0.9529 / 0.9514 | identical |
| Thrust at static camber: AE86 front; NSC FR / FL; Hammer front / rear | 25 N; 661 / 657 N; 510 / 510 N | 25.1; 660.6 / 657.2; 510.0 / 510.0 N |
| Longitudinal loss AE86 front at 1.5° | × 0.9928 | × 0.9928 |
| Pressure AE86 front at 20 / 60 / 80 / 95 °C | 164.8 / 187.3 / 198.5 / 207.0 kPa | identical (rear 175.8 / 186.4 / 194.3) |
| Φ AE86 front at 20 / 60 / 95 / 120 °C | 0.9821 / 0.9957 / 0.9998 / 0.9962 | identical |
| Thermal equilibria (6 cases of §8.6, 1,500 s at 1/360 s) | e.g. zones 48.9 / 49.4 / 48.9, carcass 49.0, 181.1 kPa, 165,203 N/m, Φ 0.9933 | identical to the tenth on the 6 cases |

Robustness (harness `slow <veh>` and `burst <veh>`, added): no NaN on the Hammer, the AE86 and the NSC.
- Hammer at rest 30 s: 0.2 mm of drift, anchors held, g ≈ 1, hence no sliding heating at a standstill (20.0 → 20.3 °C, conduction from the track at 21.5 °C).
- Coasting from 54 km/h to a stop: steady deceleration through `MinSpeed`, anchors at 1 cm at the stop, without oscillation.
- Steady slow corner (8 m/s, steering 0.5): speed held between 7.98 and 8.01 m/s, anchors active at 2–3 cm.
- Braking 100 → 0 km/h: 4.2 s, without locking or oscillation, switch to the anchor at 42 km/h without a jump. Standing start: wheelspin at the limiter, then recovery.
- Front left puncture: the corner sinks by 4 cm, the wheel drags and the car pulls.
- `lat` (Hammer): lateral curves close to the old model (slope −12.8 instead of −13.6 per unit of sine), camber thrust of the same order, as the spec announces. `wear`: the four tyres now wear in a steady corner (σ > 0 as soon as the tyre leaves the linear zone), the old model wore only the outer front.
- NSC at rest, pedal held: still (the old model slid at 0.27 km/h, for want of an anchor).

**`sim.exe wall`**: `highest origin after the hit 0.130 m, 2 impacts, engine dead 1, final x -259.61 (wall -289.6)` instead of `0.064 m, 1 impacts, … -334.58 (wall -345.3)`. Checked by undoing one law at a time (local copies of `physics.c`):
- **Start**: the car turns by 0.14 rad during the wheelspin instead of 0.20. The spinning rear wheels lose their lateral force in the combined slip, and the anchor holds the car under 47 km/h (without an anchor: 0.17 rad). 2nd gear goes in between 4.5 and 5 s instead of 5 and 5.5 s (higher engine speed, below).
- **Straight**: the heading drifts by +0.034 rad between 5 and 20 s instead of −0.074. It is the game's camber thrust on the rigid rear axle, loaded on the left under the torque: without it, the heading is held (−0.639).
- **Speed**: 146.6 km/h at 20 s and 148.8 at the wall, instead of 145.1 and 146.8. With the deflection (slip radius r − d/2, arm r − d), the engine turns 3 % faster at equal speed (5,781 instead of 5,598 rpm); without the deflection: 145.2 km/h.
- **Wall and height**: heading −0.58 instead of −0.76 at 20 s, hence the wall at −289.6 and a more glancing hit (35° instead of 49°): a front corner, then the flank (2 impacts). The car leaves sideways at 18 m/s and lies over on the rear left wheel (9.5 kN, the three others unloaded for 0.1 s): 0.130 m. At the same heading, the old model stayed at 0.067 m because `camber_effect` cut up to half of the lateral grip at the large camber that the roll gives; the game does not have this loss.
- The engine still fails (1). The outcome of this glancing hit is sensitive: `TIREWEAR=0` gives 0.144 m and an intact engine.

**Approximated or postponed** (spec §7.3):
- Done since ("Phase 3: multibody"): the next three points and the artefact of the load along the body's axis.
- Lens and ground mesh (phase 3): a vertical ray under the hub and the triangle's normal; `Width` read, not used; relief at the point under the hub.
- Fz on a wheel body (phase 3): the tyre stays in series with the spring. `Damper` (and its × 4 at a puncture) and the rim damper are not used; the rim stiffness enters the series in parallel.
- Forces on the wheel body at P + L·t (phase 3): longitudinal force at the contact, lateral force at the roll centre moved back by the trail. The self-aligning moment feeds nothing (no force feedback).
- Explicit rotation of the wheel and two evaluations per step (phase 2): one evaluation per pass; implicit term `dfx` = secant of the slip force × (r − d/2)·cos γ / max(V; `MinSpeed`), plus the anchor's derivatives. The anchor advances by h·Ω per pass, without a stage clock or a save. The slow quantities (Φ, k, P) take the pass's single evaluation. Done since: "Phase 2: integrator".
- Rolling resistance: ω_b reduced to the own rotation Ω; the carrier's part (torque on the body) is neglected.
- No rain: w = 0 and φ = 1, the wet laws are written (`WETNESS`, `RAIN`). Not ported: the "wet / dry ratio" set at fitting for Brake Help, the rim sparks (`Rim[3]`).
- The aids (ABS, traction control, automatic gearbox) read g with their current law: their port follows the transmission. Done since: "Phase 1: driving aids".
- TDF without `BumpWavelen`: the port's default stays 10 m (`track.c`, not touched; the game takes 0.1 m). No installed TDF has `BumpAmp` without `BumpWavelen`.

**Uncertain**:
- Wear: c and p (computed with the previous step's pressure for the weights of the zones) are taken again for the term (|c| + |p| + 4)/6; the spec does not say whether they are recomputed with the new pressure.
- Direction of the wheels' axis (spec §9-1): only the side of the hot zone (1 or 3) and that of the trail depend on it; the port assumes the axis to the left. Settled (16 November 2026, night, `spec_pneu_joueur` §12): the axis is the carrier's first axis, to the left, for the four wheels.
- The setting's pressure acts only at the next fitting, as in the game; the port also counts the pose (`place_core`) as a preparation.
- Known artefact: the suspension load is applied along the body's axis. With the rolling resistance linear under 1 rad/s, a tilted body (punctured tyre; NSC of the harness, set on the Hammer's wheel geometry) rolls slowly, 0.05 to 0.18 m/s, if neither brake nor gear holds it. To review with phase 3. Gone with the multibody (harness `burst` Hammer: 0.000 km/h after 2.5 s).

#### Phase 1: aerodynamics (12 November 2026, `spec_aero_joueur.md` §1–§9, §12; inventory §4.14, §4.19, §4.20)

The player only. The AI keeps its model: `aero[]` (C_D and C_L at the setting, the AI's centres), `ai_zarm`, `ai_hdrag`, `step_ai`, `undertray_contact` and the fields `undertray` / `undertray_params`. The outputs `aicap`, `aibrake`, `aistatic`, `aispin` and `hit` of the AE86 are identical byte for byte; `aicap`: 15.39 / 15.68 / 15.70 m/s².

**Ported** (`physics.c`: `PlayerAero`, `player_aero_setup`, `ref_point`, `yaw_read`, `fender_flare`, `aero_heights`, `aero_place`, `body_ground`, `aero_wake`, `yaw_factor`, `table_force`, `aero_forces`, `player_aero`, end of `phys_apply_settings`, `place_core`, `step`):
- **Reference plane and centres** (§1.2, §12.2).
  - Middle of an axle: mean x and z of its two hubs. Height: the ground under the hubs at the static pose (x = 0: hub − radius), plus the mean ride height of the axle. The check of §13.1 therefore holds by construction.
  - Between the axles, the plane's height follows z: it can lean in the model's frame.
  - `FWCenter` and `FenderCenter` start from the front axle. `RWCenter`, `BodyCenter`, `DiffuserCenter` and `RamCenter` (default (0; 0.25; 1.5), engine reader) start from the rear axle.
- **Body points** (§2.1, §2.2).
  - 12 points, default (0; 0.1; 0). `FL/FR/RL/RRUndertray` and `Undertray00` to `03` write points 0 to 3: the line read last wins.
  - Without any `UndertrayNN` line, points 0–1 start from the front axle, 2–3 from the rear, 4–11 from the middle of the wheelbase. With a single line, the 12 start from the middle.
  - `UndertrayParams`: default (385,000; 17,500; 2), taken in absolute value.
  - Coincident points are measured only once, and the first pushes for all. The Hammer has 8 coincident points, the NSC 5.
- **Heights**, at each pass and from the pose (§2.3–§2.5).
  - Ground looked for less than 0.5 m above the point (`track_surface`), with the material's relief, as for the tyres. Without ground, the previous height is kept.
  - h_F and h_R: means of points 0–1 and 2–3, bounded to [0; `BodyMaxHeight`]. h̄₄: raw mean of the four.
  - Front wing: height of its centre, without relief. Without ground, it is `FWMaxHeight`; it is bounded to [0; `FWMaxHeight`]. It is not measured if the wing is torn off.
  - At placement, the heights are the corner's ride height, then they are measured.
- **Body–ground contact** (§2.6, inventory §4.19). It replaces `undertray_contact` for the player.
  - Under the ground: F_n = |k|·(−h) − |c|·(v·n), along the ground's normal.
  - As long as F_n > 0: friction |μ|·`CollFrict` of the material, against the slip speed, proportional to it under 1 m/s.
- **Table element** (§1.4): each component of the relative speed chooses its triplet by its sign (zero: `Right`, `Down`, `Fore`). The lift of the front or rear triplet takes the lift speed s. Torque −`Rot`·ω·|ω| per axis, `Rot` in absolute value.
- **Yaw factor** (§1.5): [1 − S·(1 − cos⁸ψ)]·P(ψ), peak as a half-cosine up to 2ψ_p. Keys `FWLiftSideways` / `FWLiftPeakYaw`, `RWLift…`, `Diffuser…`, `Fender…`. `FWPeakYaw` (`HDV=` lines of the NSC) is not a key of the exe.
- **Body** (§5): speed of the CG, without yaw. `Fore.y` prepared (radiator, brake ducts) plus the damage. `Fore.z` = T₀ + damage + `BodyDragHeightAvg`·½(h_F + h_R) + `BodyDragHeightDiff`·|h_F − h_R|.
- **Wings** (§3, §4).
  - Active as soon as `…DragParams` is read, even with zero coefficients.
  - Whole table, speed at the point (v + ω × r). `Fore.y` = f(ψ)·(C_L + damage [+ `FWLiftHeight`·h_FW]), `Fore.z` = C_D + damage, plus the `Rot` torque.
  - Torn off (`wing_off`): no force, no torque, no height.
- **Diffuser** (§6).
  - Full reading with the game's defaults (limits +∞) and preparation of the stall (a₀, a₁, a₂).
  - Law in h_F, h_R, bounded rake, stall on h_s, yaw on the body's speed.
  - Applied only going forwards and if f·C < 0. The damage `diffuser_add` is added to B₀.
- **Fenders** (§7).
  - [LEFTFENDER] / [RIGHTFENDER], active as soon as `FenderCenter` is read.
  - φ comes from the section's setting or from `Left/RightFenderFlareRange` of [SUSPENSION]: the range read last wins.
  - Force (0; f·C_L(φ)·s²; C_D(φ)·u_z²) at the centre. f is computed only going forwards.
- **Intake** (§8): the forward speed at the point `RamCenter` goes into `ram_speed`, which the engine already reads through `RamEffects`. FBMW07: +0.17 % of torque at 300 km/h. Without `RamEffects`, no effect.
- **Wake** (§10): kept in the formulas, but without samples, hence W = 0. W(z) = A′ + (B′ − A′)·½·[1 + k·(z − z₀)], with z₀ at the port's CG. The body and the diffuser have the sign opposite to that of the wings, the fenders and the intake.
- **Cost**: per pass of 1/360 s, up to 12 ground lookups (minus the coincident points) and one for the front wing, on top of the wheels' 8. Nothing is read from the files during the race. On PC, the harness's step costs as much as before.

**Check** (harness `aero <veh> [gdb]`, added to the local `sim.c`). Variables: `POSE="RH_F RH_R;…"` (car set down, 30, 50 and 70 m/s), `DIRECT="h_F h_R h̄₄ h_FW;…"`, `YAW`, `MOTION`, `REST`, `DRIVE`. `FLAT=1` removes the relief of the harness's road; `WB=2.794` gives the NSC its wheelbase (it does not have `AlignWheels`). Values of §13 of the spec:

| | Spec | Port |
|---|---|---|
| NSC level 0 (Brianza_JR and Orchard Lake Speedway), (0.10; 0.15): h_F / h_R / h̄₄; h_FW → C_L,FW; body drag; diffuser C | 0.06345 / 0.10080 / 0.08213; 0.3732 → −0.2518; 0.29971; −0.08775 | identical |
| NSC at 50 m/s: front downforce / drag; rear; body; diffuser; fender | −629.5 / 62.5; −300.0 / 172.5; −498.7 / 749.3; −219.4; −45.7 / 14.1 | −629.5 / 62.5; −300.0 / 172.6; −498.8 / 749.3; −219.4; −45.7 / 14.1 (roundings) |
| NSC, balance at 50 m/s | −1,739 N, 57 % at the front | −1,738.9 N, 57.3 % |
| NSC (0.06; 0.12) at 50 m/s: front; body drag; diffuser | −732.9; 753.0; −185.1 | identical |
| NSC, diffuser alone (0.10; 0.10), (0.05; 0.16), (0.20; 0.10) | −125; −362.5 N; no force | identical |
| NSC, f at 1.5 / 3 / 5 / 10°: rear; fenders | 1.25 / 1.5 / 1.125 / 1; 0.9997 / 0.9989 / 0.9970 / 0.9885 | identical |
| FBMW07 at the three attitudes: h_F / h_R / h̄₄, h_FW, C_L,FW, body drag, diffuser C | §13.2 | identical to the last digit |
| FBMW07 at 30 / 50 / 70 m/s, balance | §13.2; −4,737 N, 41 % | identical; −4,737.4 N, 41.4 % |
| FBMW07, diffuser on the 6 direct inputs (stall included) | −0.88037; −0.46503; −0.54516; −0.99039; −0.51553; no force | identical |
| FBMW07, f at 1.5 / 3 / 5 / 10 / 20° (front, rear, diffuser) | §13.2 | identical |
| AE86 (0.162; 0.1665) and (0.14; 0.15) | 0.16082 / 0.16788, 0.08494 → −0.20452, 0.39783; 0.13737 / 0.15307, 0.06164 → −0.21151, 0.39731 | identical |
| AE86 at 30 / 50 / 70 m/s; f at 3 / 10 / 20° | §13.3 | identical |
| Signs (§13.4): `BodyLeft` NSC at 3 m/s; `BodyRot` FBMW07 in yaw at 1 rad/s; `FWDown` FBMW07 at 0.2 m/s | −6.3 N; −2.7 N·m; +0.0067 N | identical (body alone) |
| Reference plane at a standstill, without fuel: height at the middle of the axles | ride height of the setting | FBMW07, AE86, Hammer: exact. NSC: −0.5 and −2.7 mm (twisted pose, see below) |

- The example of §13.1 ("−449.4 N" for the rear wing at 3°) applies cos ψ instead of cos² ψ. The spec's table f·cos²ψ gives −448.8 N, like the port.
- Driving (`DRIVE`): FBMW07 up to 298 km/h (299.6 before; diffuser near the stall, points 0–1 at 14 mm) and AE86 up to 225 km/h, without NaN. `slow` and `burst` (Hammer, AE86, NSC): no NaN.

**`sim.exe wall`**: `highest origin after the hit 0.125 m, 2 impacts, engine dead 0, final x -259.34 (wall -289.4)` instead of `0.130 m, 2 impacts, engine dead 1, final x -259.61 (wall -289.6)`. Checked by undoing one law at a time (local copies of `physics.c`):
- **Cause**: the body drag now takes h_F and h_R at points 0 to 3. For the Hammer, `FLUndertray` and `FRUndertray` are 0.65 m ahead of the front axle. Under acceleration, the car squats and these points are 4 to 6 mm higher than the hubs: the drag coefficient rises by 0.001 to 0.002 (+0.3 %). At 20 s, the speed is 146.5 instead of 146.6 km/h and the heading −0.5814 instead of −0.5820: the wall is placed 0.2 m further.
- **Engine**: the threshold is `Engine` = 16,000 N·s × `Damage Multiplier` 50 %, that is 32,000 N·s. The two hits are worth 31,714 and 30,354 N·s, instead of 29,559 and 35,718: the engine no longer fails.
- With the heights at the hubs put back alone, the wall is found again at −289.6 and `engine dead 1` (0.128 m, −259.63). The new body–ground contact changes nothing by itself: without it, or with the old one, the line stays the port's.
- The outcome of this glancing hit is a toss-up around the threshold, before as after. With `WALL_T` at 19.8 / 19.9 / 19.95 / 20.05 / 20.1 / 20.2 s, the engine fails: before 1 / 0 / 0 / 1 / 1 / 1, after 1 / 1 / 0 / 1 / 1 / 0.
- **"engine dead" is therefore no longer 1** on this line. Nothing was tuned to put it back. The choice is the user's: keep this line as the reference, or make the wall test less sensitive.

**Approximated or postponed** (spec §12.2):
- One evaluation per pass, at the start of the pass (phase 2; done since: two evaluations per step, "Phase 2: integrator"). Forces on the whole car, with the same point and the same moment; speed of the port's CG for the body and the diffuser (phase 3).
- Ground lookup: the highest surface less than 0.5 m above the point, on flat triangles. The game takes the one closest to P_y + 0.15, on its quadratic tiles, with a triangle cache per point (§14.4). The difference appears only under a bridge or on a very high kerb.
- **Wake** (§10, phase 4): not ported. It needs a table 137 × 16 per parameter set, the curvature of each leader's trajectory and samples at 8 Hz: it is not simple. `aero_wake` waits for its two samples (`wake`, `wake_on`). The keys `BaseDropoff` … `SideFollowingExponent` and `Drafting{}` are not read.
- Not ported:
  - the lost radiator cover (`RadiatorCoverInstance`, §9.2);
  - the partial repair (§9.2, uncertainty 3): `phys_repair` resets everything to the origin;
  - the link of the garage (`garage.c`, outside this work): `LEFTFENDERFLARE` still targets `BODYAERO.LeftFenderFlare`. The fenders' setting therefore stays that of the HDV and the `.SVM` ([LEFTFENDER] `FenderFlareSetting`).
- Since 16 November 2026, a wing comes off only if the car's race model has its instance (`FWING`, `RWING`): without it, the game never tears it off (§9.1; "Detached parts and objects (the game's rule)").
- **NSC**: at a standstill, the plane is right at the middle of the axles (to within 0.5 and 2.7 mm), but the body is twisted.
  - The placement of the hubs (`hub = visual − (RH − min of the range)`, `phys_apply_settings`) starts from the minimum of each corner's range. That of the FR (0.0635, "derived") is not that of the FL (0.127).
  - The port therefore probably tilts the NSC by 6.35 cm more than the game on the front track, if the game sets each corner at its ride height (spec §14.8, garage rules `Rules=1` not understood).
  - In the harness, the front left corner of the body (point 0) is 59 mm off the ground, instead of about 85 mm according to the setting's ride heights. It therefore touches earlier.
  - To decide with the placement (`sub_578840`, phase 3), not in the aero. Decided since ("Phase 3: multibody"): each corner at its ride height, the garage's stock car rule deriving the FR; no more twist.

**Uncertain**:
- Height of the points before the first ground found (§14.1): the corner's ride height (j & 3).
- Fenders in reverse: the spec gives f only going forwards; the port takes f = 1 in reverse.
- Keys read without an operator by the exe (`…PeakYaw`, triplets): the port applies the operators as elsewhere. `…PeakYaw` is converted to radians only if the key is read.
- μ_mat = `CollFrict` of the material (§14.5).
- Reference plane leaning between the axles: the forces stay in the model's axes, the angle is of the order of a tenth of a degree.

#### Phase 1: transmission (12 November 2026, `spec_transmission_joueur.md` §2–§5, §7.1–§7.4; inventory §4.16)

The player only. The AI keeps its transmission: `ai_driveline`, `gear_input`, `request_gear`, `diff_lock_cap`, `CLUTCH_RATE_SCALE` in `phys_ai_launch`, the fields `shift_timer`, `ease_timer`, `clutch`, and its readings (`clutch_rate` 0.4, delays 0.2 s…). `aicap` AE86: 15.39 / 15.68 / 15.70 m/s². `aibrake`, `aistatic`, `aispin`, `hit` and `drive` of the AE86 are identical byte for byte, as are the outputs `fm`, `tyre` and `aero` of the previous phases.

**Ported** (`physics.c`: `Trans`, `trans_setup`, `trans_reset`, `trans_call_aids`, `trans_request`, `trans_engage`, `trans_controls`, `trans_friction`, `diff_half`, `trans_pass`, plus `step`, `integrate`, `starter_step`, `place_core`, `phys_set_track`, `phys_gear`, `phys_force_gear`):
- **Reading** (§2.1, §2.3).
  - Defaults of the constructor: `ClutchEngageRate` 0.5; delays 0.1 s; clutch time 0.2 s; `UpshiftLiftThrottle` 0 and `DownshiftBlipThrottle` 1, bounded to [0; 1]; `SemiAutomatic` and `AllowManualOverride` 1; `DiffPumpTorque` 200 (× value of the `DiffPump` setting); grip thresholds 0.63; `UpshiftAlgorithm` (0.975; 0); `DownshiftAlgorithm` (0.91; 0.8; 0.6).
  - The seven keys without a default in the game (`ClutchTorque`, `ClutchInertia`, `ClutchFriction`, `BaulkTorque`, `WheelDrive`, `ForwardGears`, `EngineInertia`) keep a fallback of the port. The physics status line names those that are missing ("repli hors jeu : …"). No installed file lacks one.
  - U and D_g are computed with the setting. "Oval": the GDB's `TrackType` equal (ignoring case) to "superspeedway oval", "speedway", "speedway oval", "short track" or "short track oval" (`phys_set_track`).
- **Three rotations** (§0, §5).
  - The engine (`EngineInertia` alone), the gearbox input shaft (`ClutchInertia`), the wheels.
  - Clutch of capacity `ClutchTorque`·(1 − c)·(1 − c_s). Gearbox rigid once synchronised, synchro ±`BaulkTorque` before, nothing in neutral. Brake of each wheel.
  - Stuck / slipping locks solved together by the reduced form of §5.6 (at most two coupled unknowns, T_g and T_c), switches, pass cut at the instants when two speeds meet (8 segments at most, the last without an event). A and the useful brake torque are remembered.
- **Losses**: `ClutchFriction` on the input shaft, linear under 2 rad/s, × 0.35 in neutral, under drive as under overrun. `DRIVELINE_EFFICIENCY` is removed.
- **Gear request** (§4.1), proper to the player.
  - Immediate neutral and timer `Up/DownshiftDelay`. Sequential from the aimed gear: quick presses chain.
  - Reverse counts as an upshift. A direct selection from neutral counts as a downshift if r* > ω_e.
  - Type, target and date of the last shift kept for the automatic gearbox.
- **Automatic gearbox** (§4.3, aid `Shift Mode`).
  - Upshift above U (strict), clutch stuck to within 1 rad/s, g > threshold on each driven wheel.
  - Downshift under D_g, with the downshift grip threshold.
  - 1 → N with throttle < 0.2 and engine speed < idle₁; N → 1 with throttle ≥ 0.2 and engine speed > idle₁.
  - Nothing during `Manual Shift Override Time` after a manual shift.
  - `AllowManualOverride` = 0: a sequential upshift is refused when the upshifts are automatic, a downshift when the downshifts are.
- **Automatic clutch** (§4.4).
  - c = 1 in neutral and under idle₀; max(ramp; 1 − throttle) between idle₀ and idle₁; 0 above.
  - Progressive engagement at `ClutchEngageRate`·(ω_e − idle₀)/(ω_lim + L/2 − idle₀) per second, only in 1st engaged from N (copy of the direction) or in reverse, and as long as the shaft is slower than the engine.
  - `CLUTCH_RATE_SCALE` no longer serves the player. Without an automatic clutch, for want of a pedal on the Vita, the clutch stays closed.
- **Shift in progress** (§4.5), at each pass of 1/360 s.
  - Timer, then engagement. The gear is meshed at once only if the shaft already turns with the wheels (to within 10⁻⁴ rad/s); otherwise the synchro brings it there.
  - Lift and blip according to r*: always in semi-automatic; with a classic gearbox, only with the automatic clutch and Auto Lift / Auto Blip effective (§1.2 of `spec_aides`).
  - After the engagement: c_s = 1 − t/`ClutchTime` (semi-automatic) or c ← max(c; 1 − t/`ClutchTime`) (classic).
  - End of the shift, as flags (§7.2): gearbox and clutch stuck, or engine and wheels stopped; in semi-automatic, gearbox stuck once `ClutchTime` has elapsed; in classic, at the end of `ClutchTime`.
  - Order in the pass: traction control → gearbox, requests, clutch, lift / blip → limiter → idle → starter → engine torque.
- **The player's differential** (§5.3).
  - L = P·Δ + sign(Δ)·(c_A·|A| + `DiffPreload`), split ±L/2. Δ: left–right difference predicted at mid-pass with the tyre torques alone. c_A = `DiffPower` if A > 0, otherwise `DiffCoast`. A = ρ·T_g of the last segment of the previous pass.
  - L is brought back so as not to reverse Δ. `diff_lock_cap` stays with the AI. The 4WD keeps a quarter of the torque per wheel (phase 4).
- **Reaction of the rotating parts on the body** (§5.2; M4 of `spec_freins_moteur`): z·(T_e + F − T_g), mean T_g of the pass. The propeller shaft's term is not added: the load transfer of the live axle (± shaft torque / rear track) already represents it. This transfer now takes ρ_gearbox·T_g of the previous pass, instead of the clutch torque × ratio.
- **Order in `step`** (§7.1 point 7). The tyre loop no longer touches ω_i: it gives τ_i = −Fx·(r − d) and the implicit stiffness D_i (apparent inertia I + h·D_i). The transmission then integrates ω_i, ω_s and ω_e together. A wheel in the air has τ = 0 and D = 0.
- **Brakes**: the capacity is the command + `FrictionTorque` + the rolling resistance. The heat of the discs takes the useful brake torque max(0; |B_i| − friction − rolling) (§5.8).
- **Starter**: it cranks the engine in neutral or with the clutch open (c = 1); stalled in gear with c < 1, it waits (message at 3 s). With the automatic downshift, the gearbox goes to neutral.
- **Gear shown**: `phys_gear` returns the player's aimed gear, since the engaged gear is 0 during the delay of a shift. The sound and the HUD change at the request, like the game's shift sound. The AI keeps the engaged gear.

**Check** (harness `trans <veh> [gdb]`, variables `DIFF="A Δ a;…"`, `HELD="from to rpm throttle origin [steps];…"`, `SHIFT`, `AUTOCLUTCH`, `AID_Auto_Blip`; wheels held as in §8.4; added to the local `sim.c`):

| | Spec (§8) | Port |
|---|---|---|
| AE86: U; D_g road; D_g oval (rad/s) | 1,123.1; 615.0 / 718.6 / 840.2 / 905.9; 538.2 / 609.9 / 702.0 / 751.6 | identical |
| AE86: friction brought to the ground, 1st to 5th; inertia at the axle in 1st / 5th | 568 / 389 / 289 / 242 / 214 N; 16.66 / 3.44 kg·m² | 567.6 / 388.5 / 288.9 / 241.7 / 214.3; 16.65 / 3.44 |
| AE86: engagement at 3,000 / 5,000 / 7,000 / 9,000 rpm | −0.126 / −0.294 / −0.463 / −0.631 per second | identical |
| AE86, upshift 1→2 at U, throttle 1, automatic clutch | 23 steps in neutral; ω_e / ω_s 1,066.8 / 1,115.3; clutch stuck 0.0667 s; gearbox 0.1139 s; end at step 43 | 23; 1,066.86 / 1,115.29; 0.0667; 0.1139; 43 |
| same, without automatic clutch | 1,082.4; gearbox 0.1138 s; end at step 42 | 1,082.47; 0.1138; 42 |
| AE86, downshift 3→2 at 6,000 rpm, throttle 0 | 28 steps; 731.1 / 618.8; c_s ≈ 0.994; gearbox 0.0917 s, clutch 0.0847 s; end at step 43 | 28; 731.10 / 618.78; 0.9938; 0.0918 / 0.0847; 43 |
| same, without automatic clutch | 693.1; gearbox 0.0872 s, clutch 0.122 s; end at step 45 | 693.07; 0.0873 / 0.1220; 45 |
| AE86, differential in 1st at full throttle (A = 1,997 N·m) | ±704.9; Δ = 2: ±446.5 (a = h), ±704.9 (h/2); Δ = 0.5: ±111.6 / ±223.2; overrun (A = −642.6) ±263.4; A = 0: preload alone | identical (±53.9) |
| Hammer: U; D_g road; D_g oval; differential (A = 4,417.5) | 633.0; 285.0 / 426.1 / 440.2 / 446.7; 249.4 / 359.6 / 367.8 / 370.6; ±577.2, Δ = 1: ±572.9 | identical |
| Hammer, upshift 1→2 at U without Auto Lift | 90 steps (±1); engine at the limiter 650.2; shaft synchronised at the first step in gear; clutch slipping more than 1 s | 89; 650.20; yes; yes |
| Hammer, same upshift with Auto Lift | ω_e 479.9 at the engagement; clutch stuck 0.392 s; end at step 143 | 479.88; 0.3922; 143 |
| Hammer, downshift 3→2 at 3,500 rpm, Auto Blip | blip 366.5 → 474.4; gearbox 0.2529 s, clutch 0.2558 s; end at step 121 | 474.38; 0.2501 / 0.2509; 121 |
| FBMW07: U; D_g road; differential | 18,150 rpm; 9,943 / 12,259 / 13,550 / 14,238 / 14,832 / 15,041; ±462.5, Δ = 1: ±312.5, overrun L = 485 | identical |
| FBMW07, upshift 1→2 at U | no step in neutral; c_s 0.944 then 0.389 then 0; clutch 0.0095 s, gearbox 0.0393 s; end at step 16 | identical |
| FBMW07, downshift 3→2 at 12,000 rpm, throttle 0 | 12 steps; gearbox 0.0371 s; end at step 16 | identical |

- Hammer: the port's timer, in single precision, falls to zero at the 90th step (89 in neutral); the whole shift therefore comes one step earlier. It is the step of uncertainty that the spec points out (uncertainty 4).
- NSC (Centennial, level 0): `ClutchTorque` 1,610, `ClutchInertia` 0.0137, `ClutchFriction` 17.255, `BaulkTorque` 1,300, `EngineInertia` 0.256, classic gearbox, `AllowManualOverride` 0, delays 0.126 s, clutch time 0.225 s, blip 0.70, U 9,360 rpm, D_g 3,744 / 5,507 / 6,388 rpm, `DiffPower` 1, `DiffCoast` 0, preload 10 N·m.

**Robustness** (harness `tdrive <veh>`: standing start at full throttle with the automatic gearbox, braking without ABS to a stop, new start, manual upshifts and downshifts with blip; `HOLD=-2` holds the heading, `THR` doses the throttle of the starts, `TRACEP` prints each pass; `creep <veh>`: start at fixed throttle):
- No NaN on the AE86, the Hammer, the NSC and the FBMW07. The locks do not chatter: over 22,000 to 23,600 passes, 10 to 17 wheel releases and 11 to 42 clutch releases.
- AE86: upshifts at 10,700 rpm (U), 209 km/h in 25 s. Under braking, the front wheels lock and stay locked; automatic downshifts at the D_g, then 1 → N at 13.7 km/h.
- Hammer: upshifts at 6,000 rpm, 166 km/h in 25 s. On releasing the brake at a standstill, the car rocks on its anchors: the wheels go through zero at ±0.02 rad/s for less than a second.
- NSC with the traction control at level 3: 261 km/h. Under braking, `DiffCoast` 0 leaves only the preload: the rear right wheel, less loaded, locks alone. The gearbox therefore does not downshift (g < 0.63), as the game's rule wants, and the automatic clutch opens under idle₀: the engine stays at idle, without stalling. At full throttle in 1st without an aid, the NSC spins its wheels and turns, as before this work.
- The brought-back (cut) differential cancels the difference predicted at mid-pass: the difference therefore reverses from one pass to the next, with an amplitude of about h·Δτ/Ĩ. It is 0.05 rad/s on the AE86 at 158 rad/s. On an almost stopped NSC, it is 0.4 rad/s: a rear wheel then goes through zero every other pass, about 100 times per second, without drift. The game has the same law (stage 2 on a = h).

**What changes when driving**:
- Start with the automatic clutch: the engine revs freely, then the clutch closes at the game's speed (Hammer: 0.38 per second at 6,000 rpm, instead of 1 per second). At full throttle without traction control, the wheels spin at the limiter; the automatic gearbox waits for the grip to upshift.
- With little throttle, the engine stays on its idle floor and the clutch in its ramp: the AE86 at 35 % creeps forward, because the shaft's friction (568 N at the ground in 1st) eats the torque. At least 70 % is needed to pull away cleanly.
- The shifts last what the files give: about 0.12 s for the AE86, instead of a clutch release of about 0.5 s.

**`sim.exe wall`**: `highest origin after the hit 0.102 m, 2 impacts, engine dead 1, final x -220.70 (wall -250.8)` instead of `0.125 m, 2 impacts, engine dead 0, final x -259.34 (wall -289.4)`. Checked with the old `physics.c` and local copies:
- **Start**: the clutch closes at `ClutchEngageRate` × engine speed factor. At 2.5 s, 1.9 km/h instead of 11.2; at 4 s, 23.8 instead of 33.7. The car turns less during the wheelspin in 1st: the heading goes from −0.479 to −0.556 at the 1→2 shift, instead of −0.616. This rotation comes from the differential (±577 N·m instead of ±263): with an open differential, the car would turn the other way (−0.455).
- **Shifts**: 1→2 at 5.49 s and 49.1 km/h, instead of 4.84 s and 44.3 km/h. The upshift happens at U = 6,045 rpm, once the grip is back, instead of 6,209 rpm. Then 2→3 at 9.76 s (9.37 s before) and 3→4 at 14.08 s (13.90 s before). Each shift lasts 0.25 s of neutral and 0.30 s of clutch return, instead of 0.25 s then 1 s of ramp.
- **Speed**: 146.7 km/h at 20 s (146.5 before) and 149.1 km/h at the wall (148.7 before). The delay of the start is made up by shorter shifts.
- **Wall**: heading −0.502 at 20 s instead of −0.581, hence the wall at −250.8 instead of −289.4. The engine's reaction on the body counts for only 0.003 rad there (wall at −252.0 without it).
- **Hit**: 22,375 then 43,817 N·s. The second, on the flank, exceeds the threshold of 32,000 N·s: the engine fails. With `WALL_T` at 19.8 / 19.9 / 19.95 / 20.05 / 20.1 / 20.2 s, it fails 6 times out of 6; height from 0.082 to 0.101 m.

**Approximated or postponed**:
- Phase 2: Euler, one call per pass with a = h and the torques of the start of the pass; implicit stiffness of the tyre kept as apparent inertia; locks held by flags and exact equalities in single precision (§7.2). The midpoint and the exact system will come with the integrator. Done since: "Phase 2: integrator".
- Phase 3: reactions on the uprights and the axle, weights s/R of the segments; the reaction on the body is the mean of the pass. Done since ("Phase 3: multibody").
- Phase 4: 4WD (§5.4: three differentials, `RearSplit`, `Handbrake4WDRelease`, 4WD effects); launch control.
- Aids, for the next agent: `Repeat Shifts`, `Auto Shift Override Time`, `Hold Clutch On Start`, `Auto Reverse` (in reverse, the automatic gearbox does nothing), Autopit. The traction control and the ABS keep their law. Done since: "Phase 1: driving aids".
- `ClutchWear` is not read (the game does not use it).

**Uncertain**:
- `AllowManualOverride` is applied only to the sequential requests: the direct selection (neutral button, reverse) always goes through. The spec does not say whether the game filters it too. Settled: the game reads it only for the sequential requests (`spec_transmission_joueur` §12).
- Gear shown = aimed gear (HUD, sound, replay). The game perhaps shows the engaged gear, hence N during the delay. Settled: it shows the engaged gear (`sub_593310`); ported (`phys_gear_shown`).
- `TrackType` "Superspeedway" (Jacksonville) is not in the spec's list: for the player's downshifts, it is a road track, whereas the port's `track_is_oval()`, which serves the AI, counts it as an oval. Settled: an oval for the player too ("what remains of work item 10").
- Type of a direct selection in the history of the shifts (2 / 3 like a manual request); "driver's throttle" = the pedal received by the physics (the ramps are done before). Settled: type 1, the origin; throttle after the swap of Auto Reverse or Autopit, before the aids.
- Hammer: 89 or 90 steps in neutral (uncertainty 4 of the spec). Settled: 90 (countdown in 53-bit double); the delay is now counted down in double.

#### Phase 1: driving aids (12 November 2026, `spec_freins_moteur.md` §4; `spec_aides.md` §1–§10, §12; what remains of `spec_transmission_joueur.md` §4.2–§4.4)

The player only. The AI has no aids in the game and receives none: its model (`integrate_ai`) goes through none of these functions. A "direct" call of the player's solver (car not marked by `phys_ai_launch`, unused in the race) now has only the gearbox's aids; before, it read those of the player's PLR. `aicap` AE86: 15.39 / 15.68 / 15.70 m/s², identical byte for byte. With the aids off, `aibrake`, `aistatic`, `aispin` and the outputs `tdrive`, `trans`, `fm`, `slow`, `tyre`, `aero` of the AE86 and the NSC are identical too.

The levels are set in the menu's options (aids page, `settings.c`, keys of the PLR and `Auto Reverse` of the controller file), as in the game. At the user's request, no driving command changes them: the game's in-car switches (§1.3, messages "… Disallowed", "Traction Control: Low"…) are not ported.

**Ported** (`physics_drivetrain.c`: `aids_read`, `aids_pass`, `aid_penalty`, `trans_controls`, `throttle_chain`, `aid_point`, `line_wp`, `line_near`, `line_nb`, `steer_line_h`, `steer_help`, `brake_help`, `spin_recovery`, `autopit_drive`, `stability_k`, `player_steer`, start of `step`, `integrate`, `place_core`; API `phys_aid_level`, `phys_set_line`, `phys_set_aid_ctx`, `phys_take_stall_missed`):
- **Measuring point** (read again in the exe, `spec_freins_moteur` appendix A.3): Steering Help, Brake Help and Spin Recovery start from the position of the game's body, that is from the CG (`aid_point`: `pos` + R·`cg`), and no longer from the model's origin. The two caches of the nearest waypoint keep this point.
- **Effective levels** (§1.1, §1.2).
  - Read once per call of 1/60 s: one key lookup per call, none per step of 1/360 s. Before, the ABS and the traction control read their key again at each pass.
  - Each key of the PLR, with the game's default when it is missing (1, 1, 1, 3, 1, 1, 1, 1, 1, 1, 1, 0, 1), is bounded to its range. In single player, it is also the session's cap (`Allowed …` of `Multiplayer.ini`).
  - Stability Control or Brake Help force the ABS to 2. The automatic gearbox forces the automatic clutch. With the automatic clutch, the automatic upshifts give Auto Lift and the downshifts Auto Blip; without it, both are 0.
  - These levels serve the physics, the penalties and the aids page of the HUD (`phys_aid_level`). Opposite Lock also reads its effective level.
  - Default of a missing `Shift Mode`: 3, the game's (the port took 0).
- **Penalties** (§2.3): sum over the 13 effective levels (`aid_penalty`). The levels that Autopit forces in the lane do not enter it.
  - Check (`fm`): AE86 Steering 3 + Stability 2: +32.60 kg (forced ABS included, the example of §2.3).
  - NSC: TC 2 + ABS 2: +11.80 kg; TC 2 + Stability 1: +18.10 kg (5.51 + 6.30 + ABS forced to 2: 6.30).
- **Traction control** (§4.2): ḡ of the driven wheels at the tyre's last evaluation, f = bound(ḡ·`TractionControlGrip[0]` + `[1]`; 0; 1), γ ← γ·(1 + (f − 1)·Λ_n). Λ₁ = `TractionControlLevel[0]`, Λ₃ = `[1]`, Λ₂ = their average, even without the key. All bounded to [0; 1].
  - Before: levels 2 and 3 equal to Λ₃, no lower bound of f.
- **ABS** (§4.3), at each pass, under braking as under traction, on the brake command, with the g of the previous pass:
  - `ABS4Wheel` = 1 (NSC): one factor per wheel, f = bound(g·`ABSGrip[0]` + `[1]`; 0; 1), u·(1 + (f − 1)·Λ_n);
  - `ABS4Wheel` = 0 (AE86): a single factor 1 + Λ_n·(m·`ABSGrip[0]` + `[1]` − 1), m = min(1; g₀…g₃), not bounded, which multiplies the four commands, handbrake included;
  - Λ_n = `ABSLevel[n − 1]` bounded. Before: wheel by wheel whatever the key, only under braking slip, on the torque of the current pass.
- **Stability Control** (§5).
  - Only going forwards above 3 m/s. e = β + 0.5·L_max·u₁ − 0.1·r. β = atan2(−V_x; −V_z) is the body's slip angle, u₁ the rack's command, r the yaw rate, L_max the top of `SteerLockRange`.
  - Beyond the dead zone: k = gain·(e ∓ zone), bounded at the cap. Level 1: 0.08 rad, 0.45, 0.15; level 2: 0.04 rad, 0.9, 0.3.
  - Brakes: −k on the left, +k on the right, on the pressure command, each bounded to [0; 1], before the handbrake and the ABS.
  - Throttle floor max(γ; min(1.75|k|; 0.175)) after the traction control.
  - **Signs checked in the exe** (`spec_freins_moteur` appendix A.1): they are the game's, and `stability_k` has not changed.
    - The game subtracts from atan2(−V_x; −V_z) its field +0x248, which is −0.5·L_max, multiplied by u₁, then 0.1·r.
    - u₁ > 0 to the right (direction of Steering Help). r > 0 when turning right (direction of the Spin Recovery torque).
    - Wheel 0 (FL): front − k; wheel 1 (FR): front + k; wheel 2: rear − k; wheel 3: rear + k.
    - k > 0 brakes the right: the nose turns towards the velocity, the yaw is damped, the tolerated slip follows the steering.
- **Steering Help** (§3), at each pass, on the u, the L(v) and the φ′ of the call.
  - Aimed point at D = 3 + 0.29·max(0; V·dir) along the line. The walk keeps the game's defect: the stop test adds the length of the segment left, then the point is extended in a straight line.
  - Read again in the exe (appendix A.4): the first length added is |dir| = 1, and not the length of the previous segment. A walk stopped on a waypoint without a next one, or after a segment of zero length, aims at the E of that waypoint, without extension.
  - The point is offset by half of the car's gap, interpolated between the nearest waypoint and its neighbour.
  - h = angle from the nose to the point / L, bounded to [−1; 1]. It fades under 1 m/s and reverses in reverse.
  - Levels 1 and 2: θ = 9.5° or 6.5°. Level 3: u₁ = h + u·ρ.
  - Level 3 in the lane: the player's command is ignored, h × bound(d_garage − `GarageDepth` + 0.5; 0; 1).
  - Without the aid, the rack receives the same u·φ′·L as before, to the bit.
- **Brake Help** (§4).
  - Discs capped at 875 °C (1,148.16 K) at each pass.
  - V_ref: braking speed of the profile, interpolated at the CG between the nearest waypoint and its neighbour, without a point ahead of the car. Level 1: B ← (b + B)/2. Level 2: B ← max(B; b) and T ≤ 1 − b.
  - The profile (appendix A.5) is the field +0xD0: the backward pass of the speed profile, on the dry line, for the player's vehicle, with the tables in reference mode. The game rebuilds it this way when the player takes the track, and it is the last build. It comes from `ai_field.c` (`ai_brake_help_speed`), through `race.c`.
  - Off-road guard of level 2 above 14 m/s, read again in the exe (appendix A.2), with the port's choice confirmed: it is the edge of the road.
    - For the next 25 waypoints: edge point on the side the nose points to (n·perp ≥ 0: on the right).
    - The ray of the nose starts from the CG and crosses, in the plane (x, z), the line of the edge (direction ŷ × perp).
    - The crossing is kept less than 20 m from the edge point, the CG's height counting as 0.
    - λ: same height 0.
    - V_r = 14 + 3.1666667(3 − |λ|) + 269.99994(|c| − 0.95) + 0.8·t_min, then throttle cut or braking in (v − V_r)·0.07692308.
    - Before: in 3D with the point's height, `> 0` for the side, 3.1667 and 270.
- **Spin Recovery** (§6).
  - Under 2 m/s, car on its wheels, not arrived, CG more than 3 m from its garage place. A waypoint cache of its own.
  - Aimed heading: the direction of the line, or the next wp_pos when the car is off the road.
  - Beyond 18° of difference: yaw torque ±19,000 − 1,100·r N·m around the up axis, applied with the forces of the pass. In the lane with Autopit, the car is held as well (T 0, B 1).
- **Autopit** (§7.2–§7.6), when the "in the lane" flag is raised (`phys_set_pit_lane`).
  - Levels forced for the pass only: TC 2, ABS 2, Stability 2, gearbox 3 and automatic clutch, Steering Help 3, Brake Help 2, Spin Recovery 2, lift and blip.
  - Throttle = 1 − the player's brake. Sequential requests and Auto Reverse ignored; an engaged reverse goes back to neutral.
  - Limiter forced, 1 m/s wide on a car without `SpeedLimiter`.
  - Stop at the stall (states 2 and 3), measured from the car's AIW point: e = (d + 0.5)/2 − v_s. Stall missed → `phys_take_stall_missed`, and `race.c` cancels the stop.
  - After the service (state 4): offset cut beyond the lane's limit.
  - Offset towards the stall: factor × b, with Λ = 2|b| + 11.5 and b computed once per stall.
  - Traffic: ρ = speed of the other car along my nose − mine + 9 m/s.
- **Pitcrew Push** (§10): without fuel, in the lane, outside the service, key at 1. Force (8 − v)·93.75 N × the player's throttle along the axis, backwards in reverse, at the CG.
- **Gearbox** (§8, §9.1, §9.2, §9.4; transmission §4.2–§4.4).
  - The filters come before the automatic gearbox (order of §12): `Repeat Shifts` n, then `Auto Shift Override Time`, then `AllowManualOverride`.
  - `Repeat Shifts` n: a sequential request that follows a manual shift in the same direction within (n + 1)·0.05 s is ignored, and the date of the shift is carried forward.
  - `Auto Shift Override Time`: a manual upshift (or downshift) is ignored during this time after an automatic shift in the same direction.
  - A refused request no longer counts as a "sequential request" for the automatic gearbox.
  - `Hold Clutch On Start`: c = 1 during a race's lights and 0.33 s after the green of a standing start (window given by `race.c`). It needs the automatic clutch and the automatic gearbox.
  - `Auto Reverse` (key of the controller file, gearbox at 3):
    - in neutral, brake > 0.1 under 1 m/s, integrated: reverse beyond 1;
    - in reverse, pedals swapped;
    - throttle (which brakes) integrated: neutral beyond 1, then 1st by the automatic gearbox.
- **Cost**: for Steering Help and Brake Help 2, about sixty waypoint readings (`track_line`) per pass, without allocation. The nearest waypoint is looked for only after 0.1 m of movement.

**Outside `physics.c`**:
- `physics.h`: `PHYS_AID_*`, `phys_aid_level`, `PhysWaypoint` / `PhysLine` / `phys_set_line`, `PhysAidCtx` / `phys_set_aid_ctx`, `phys_take_stall_missed`, `phys_harness_aids` (harness).
- `ai.c` / `ai.h`: the Brake Help profile (appendix A.5).
  - `perf_build_mode` makes the tables in race mode (unchanged, `perf_build`) or in reference mode: A × 0.95, B and C × 0.93, D × 0.96, decelerations × 0.94, grip at strength 1 (`phys_pace_skill(1)` for the time of the build, the game's division by S).
  - `brake_back` is the backward pass, taken as it is out of `bake_speeds`: the AI has the same bits.
  - `ai_brake_help_build` builds, from the live car (the player's), the cornering speed of each waypoint (dry line), then the backward pass. It is called by `ai_start` (vehicle 0) and at each taking of the track.
  - `ai_brake_help_speed(wp)` returns the speed at waypoint `wp`, or −1. The array is freed with the vehicles (`ai_reset`).
  - The AI's profiles (race mode, per vehicle) do not change.
- `race_control.c`: the AIW's line (`aid_line_get`, `aid_line_nearest`: E, wp_pos = E − perp × dry latitude, widths, prev / next; the nearest is looked for by descending from the last one through prev, next, link and pit_to, with a full search at the start, beyond 20 m and every 360 requests).
  - `v_brake` = `ai_brake_help_speed(index)`, same index as `track_line`.
  - `race_start_drive` rebuilds the profile (`ai_brake_help_build`) when the player takes the track, like the game, with the car of the moment (setting, fuel, tyres). `aid_context` at each frame: state of the stop (`PIT_APPROACH` 2, `PIT_SERVICE` 3, `PIT_LEAVING` 4), stall and its heading, the car's AIW point, garage place, the GDB's `GarageDepth` read at loading, flag taken, Hold Clutch window. Stall missed → `PIT_LEAVING`. `phys_set_line(0)` at unloading.
- `hud.c`: the aids page shows the effective levels (`phys_aid_level`). Example: Stability 1 and ABS 0 in the PLR, the ABS icon is at the maximum. The Reverse icon reads `Auto Reverse`.
- `settings.c`, `main.c`, `controls.c`: unchanged. The menu's settings already existed; no command added.

**Check** (harness `aids <veh> [abs abscurve tc sc sh bh guard sr push rev repeat override autopit hold levels]`, added to the local `sim.c`; `KEY_<key>` gives any key to the harness, `LINE`, `LR`, `LW`, `VB`, `VBP="s v a"` a synthetic line and braking profile). No NaN in any test.

| Test | AE86 (`ABS4Wheel` 0, Λ 0.15 / 0.30) | NSC Centennial (`ABS4Wheel` 1, Λ 0.30 / 0.90) |
|---|---|---|
| ABS, straight braking (120 / 160 km/h), levels 0 / 1 / 2 | 4.02 / 3.99 / 4.19 s; wheels locked 39 / 0 / 0 % of the time; mean factor 1 / 0.94 / 0.89 | 5.36 / 5.02 / 4.97 s; locked 94 / 91 / 0 % (Λ₁ = 0.3 does not unlock); factor 1 / 0.72 / 0.35 |
| ABS in a corner | 100 km/h, steering 0.25: locked 10 / 0 / 0 %, the car turns by 71 / 87 / 99° during the stop | 120 km/h, to the left (−0.08): 4.27 / 4.30 / 3.94 s, locked 99 / 97 / 0 %, heading −11 / −12 / −23° |
| Variation of the ABS factor | ≤ 0.15 per second: no chatter | ≤ 0.4 per second |
| Traction control, full throttle in 1st without steering, levels 0 to 3 | heading lost 40 / 34 / 21 / 3.5°; wheelspin at 2 s 2.46 / 1.82 / 1.20 / 0.39 | spin at levels 0, 1 and 2 (heading 179°); level 3: 10.9°, wheelspin 0.05, 42 km/h at 3 s |
| Stability Control | 100 km/h, steering 0.5, full throttle: max slip 166 / 60 / 24°, yaw 2.69 / 1.08 / 0.60 rad/s | right turn (oval car): spin at all levels, slip 128 / 116 / 91° (0.08, throttle 0.4); to the left, 60 km/h, −0.4: 90 / 90 / 77° |
| Steering Help 3, straight line, start at 3 m | gap 0.81 m at 4 s (0.79 before), 0.04 m at 7 s, 0 at 9 s, without overshoot | — |
| Steering Help 3, circle (gap of the model's origin) | R 60 m, 50 km/h: 0.36 m on the outside, stable (0.33 before) | R 80 m, 60 km/h: 0.28 m (0.18 before) |
| Steering Help 1 / 2, player at 0.3 | u₁ = 0.086 / 0.059 (θ 9.5° / 6.5°) | — |
| Brake Help, profile 15 m/s at 400 m (6 m/s²), full throttle, levels 0 / 1 / 2 | 168.5 / 140.8 / 51.1 km/h at the corner (profile 54; 140.9 / 51.2 before the switch to the CG); level 1 brakes at 0.5 | 189.0 / 148.3 / 51.2 km/h |
| Guard of level 2, circle R 80 m, held straight at 90 km/h | V_r 215 → 98 → 59 km/h when approaching the edge, braking 0.69 to 0.75, off the road at 85.6 km/h (85.5 before) | — |
| Spin Recovery, stopped at 90° to the line | 79 / 48 / 5 / −3° at 0.33 / 0.67 / 1 / 1.33 s | stays at 89°: the tyres' anchors hold more than 19 kN·m |
| Pitcrew Push, in neutral | 0.44 / 1.17 / 2.06 / 2.94 m/s at 1 / 3 / 6 / 10 s; in 1st, `ClutchFriction` (568 N at the ground) eats it: 0.12 m/s | 0.22 → 0.78 m/s at 10 s |
| Auto Reverse | reverse requested at 1.0 s (brake held), engaged at 1.5 s; −12 m/s with the brake pedal; throttle held: neutral after 1 s, then 1st | — |
| Repeat Shifts, two upshifts | 0: 2 shifts; 2 at 0.1 s: 1; 2 at 0.2 s: 2; 4 at 0.2 s: 1 | identical |
| Auto Shift Override Time | manual upshift 0.3 s after an automatic upshift: ignored; at 0.7 s: done | 0.7 s: refused (`AllowManualOverride` 0) |
| Autopit, stall 3 m to the right at 150 m, limit 60 km/h | drives alone at 57.9 km/h (without `SpeedLimiter`: 1 m/s wide), slides over by 3 m, stops 0.83 m after PitPos, 0.09 m to the side (0.84 and 0.07 before the switch to the CG); a car stopped at 80 m: stop 6.5 m behind | stop at 0.05 m, 0.05 m to the side (0.04 before) |
| Hold Clutch On Start | 0 km/h at the limiter as long as the window lasts, then start | same |
| Effective levels | Stability 1 → ABS 2; Brake Help 1 → ABS 2; gearbox 3 → clutch 1, lift 1, blip 1 | — |
| `tdrive` with the PLR's default aids (`AIDS=1 HOLD=-2`) | 204 km/h, ABS braking to a stop | traction control 1 does not hold the start (spin); TC 3 + ABS 2 + SC 2: 261 km/h, ABS braking to a stop |

**`sim.exe wall`**: unchanged, `highest origin after the hit 0.102 m, 2 impacts, engine dead 1, final x -220.70 (wall -250.8)`, output identical byte for byte. The test is done without aids: the harness sets the aids to 0 (`AIDS=1` for the PLR's defaults), and the automatic gearbox 1 of `wall` touches neither Repeat Shifts nor Auto Reverse. With the aids off, the path gives the same bits as before. For information, with `AIDS=1` (PLR's defaults, without a line): `0.064 m, 2 impacts, engine dead 1, final x -194.02 (wall -224.1)`.

**Signs, guard and V_ref** (12 November 2026, evening; `spec_freins_moteur` appendix A):
- `sim.exe wall` is identical byte for byte: `0.064 m, 13 impacts, engine dead 0, final x -242.71 (wall -250.8)`.
- `aicap` AE86 stays at 15.39 / 15.68 / 15.70 m/s².
- `aids`: Stability Control and Spin Recovery are identical byte for byte. Brake Help, guard and Steering Help move by a few centimetres or tenths of km/h (table): effect of the CG and of the walk of Steering Help. No NaN.
- **Brake Help in the game**: the path is the same as in the harness.
  - The line arrives through the same `PhysLine`: same index as `track_line`, speeds in m/s, −1 if unknown, perp and widths of the AIW as the game reads them.
  - It goes through the same `brake_help`.
  - Only the source changes: `ai.c` instead of `VBP`.
- **Numerical check**: with a constant deceleration of 6 m/s² on waypoints every 4 m, the backward pass of `ai.c` (Heun steps) departs from the synthetic profile √(v² + 2ad) by 0.009 m/s at most (0.03 km/h). The harness therefore gives the same results.
- In the game, only the data change: cornering speeds and decelerations of the car's tables in reference mode, instead of 15 m/s and 6 m/s². No test in Vita3K (not asked).

**Approximated or postponed**:
- **Brake Help profile.** The backward pass of `ai.c` (`spec_speed` §3.2) keeps the port's approximations: curvature by a three-point circle instead of the AIW's field +0xB8, the port's tables.
- Not ported:
  - the exit held at red (§7.4: reference objects unknown);
  - the stop near the garage during the crew's animation (no animation in the port);
  - the push of 2,000 N of Spin Recovery 2 (a level reached only by Autopit, in the lane, where it is excluded);
  - the "TC override" and the throttle drop kept for the sound (+0x32C);
  - the second brake + clutch hold of the start (`dword_756800`);
  - the wet factor of V_ref (no rain);
  - the in-car switches (§1.3, the user's choice);
  - No AI Control (outside the physics).
- Steering: L(v) and φ′ stay computed once per call, at the speed of the start of the call. The game computes them at each step. Only u₁ (Steering Help) is redone at each pass.
- The nearest waypoint of `race.c` is a local descent plus a periodic full search, not the game's search (`sub_41AEE0`).
- State 2 / 3 of the stop: `race.c` does not distinguish "on the way" and "at the stall" before the service. Both follow the same law (§7.3).

**Uncertain**:
- **Signs** (spec_aides, uncertainty 1): **decided**, read in the exe (appendix A.1). They are the ones that were ported.
- **Off-road guard**: **decided** (appendix A.2). It is the edge of the road, crossed in 2D. The game's defect, kept: the CG's height counts as 0 in the 20 m test, so an edge more than 20 m up is never kept and the guard does not brake.
- **Last build of the profile**: in reference mode for the player's car when taking the track (`sub_4BC3B0` → `sub_59D750`). `sub_470760` calls the build in race mode again (`sub_428730`), under a static flag. If it were reset to 0 in the meantime, the profile would be that of the last vehicle type. This path is not followed.
- Auto Reverse brings back to neutral whatever the speed: when reversing at 6 m/s, 1st is engaged at once, as the rule says. Repeat Shifts carries forward the date of the last shift, which also serves `Manual Shift Override Time`.
- Pitcrew Push is not bounded beyond 8 m/s: the force becomes negative, as in the formula.
- Autopit's traffic: +9 m/s makes a car approach a car stopped at 4 to 9 m/s up to contact. It is the game's law, made for a moving lane.

#### Phase 1: collisions (12 November 2026, `spec_collisions_joueur.md` §2–§10, §13, §14, §20, §21; `spec_contact.md` §3–§9, §11)

The player only. The AI keeps `body_contacts`: wall spring of 1.5·10⁷ N/m with a budget at the effective mass, rule "feeler under the ground", two-sided walls of `track_collide`, the HDV's feelers taken as they are (and the box that `phys_box` and the opponents draw from them). The spec puts the AI's pass off until later (§19.12) and does not describe the filter that triggers it in the game (`sub_594070`, "near an edge of the track"): the pass at 40 Hz is **not** applied to the AIs, neither against the walls nor between AIs. `aicap` AE86: 15.39 / 15.68 / 15.70 m/s²; `aibrake`, `aistatic`, `aispin`, `drive` and `hit` of the AE86 identical byte for byte. Without contact, `tdrive` and `slow` of the Hammer and the NSC are too.

Diagnosis (§18.1, confirmed): the port took the HDV values of the feelers in the model's frame. For the NSC, the bottom feeler was 6 cm above the reference plane, hence near the ground, instead of 12 cm above the plane (11 cm under the CG): on a kerb, the rule "feeler under the ground" and its spring, without a cap when the separation speed is positive, launched the car.

**Ported** (`physics_load.c`: `load_feelers`, `box_hit`, `coll_vel40`, `coll_point_speed`, `coll_car`, `coll_pass`, `coll_place`, `impact_damage`, `apply_impact`, `phys_apply_impulse`, `phys_wheel_surface`, `phys_recover`, `phys_coll_stats`, `phys_body`, `step`, `integrate`, `place_core`):
- **Feelers** (§4.1, `Car.pf`).
  - HDV value + (origin of the reference frame − CG). The origin is the middle of the wheels on the reference plane (middle of the wheelbase, like the numbered body points). The CG is the setting's; the feelers stay fixed relative to it.
  - `FeelersAtCGHeight`: default 1; feelers 0 to 7 are at the CG's height. `FeelerOffset` is not read. R_max = max |f|.
  - NSC: corners and sides 0.232 m above the plane, roof 1.540 and 1.000, bottom 0.120 (0.112 under the CG), R_max 2.735 m. Hammer: 0.281 and 0.250, R_max 2.352 m.
- **Triangles** (§3, `track.c`). All the triangles of the `CollTarget=True` meshes, whatever their slope: the grid of the walls and the ground triangles of the meshes that are also `CollTarget` (marked, `TriGrid.coll`), without a copy. The ground grid of the tyres and the body points does not change. Triggers apart, as before.
- **Face normal**: (c − a) × (b − a), in the order of the file's vertices, never flipped. Checked on the files of Brianza (`trackMAIN`, `trackEDGE`, `trackBORDER`, `BumpSet_03`, `Armcos_02`, `Collision_01` to `09`, `ovalFence`): 100 % of the triangles oriented this way go in the direction of their vertex normals, and the road faces upwards. The journal's `track:` line gives the count (`collision N (ground M, X % facing up)`).
- **Rate** (§2): one pass after every 9th step of 1/360 s, counted over the session (`Car.coll_steps`), not per call.
- **Segments** (§4.2, §5, `track_feelers`): 13 segments from the CG of the previous pass (S) to the current ends. S is remembered before the responses and reset to the CG at each placement. A cut if S is in front of the face and the end behind. One cut per feeler. The cars first (S + 0.025 v_B, box of the other car), then the track, which keeps the feeler cut by both.
- **Record** (§6, §7): δ = (H − F)·n, C = (H + F)/2. u = v + ω × r, plus the surface speed of a present wheel if C is within its radius, without its part along n. K = m⁻¹ + n·((I⁻¹(r × n)) × r) (mass and inertia of the fuel included). j_n = −v_n/K if v_n < 0. Friction μ = 0.25 on the whole velocity, brought to min(1; min(s; 8)/|v_n|). P = j_n n − μ j_n w.
- **Car** (`spec_contact` §5.2, §6): normal = face + 6 × direction from the other's CG to mine, δ recomputed. K = K_A + K_B (safety car: K_A). Relative v_n. The other car receives −J e at the point (`owe_reaction`), except the safety car.
- **Sharing** (§8): from two records on, J_i × max/sum and δ_i × max/sum, all impulses computed on the state before the pass.
- **Application** (§9): a force 40 J e at the point C and its moment around the CG, added at each step until the next pass, which empties them. The friction of these forces and the slip speed feed the scraping sound (`phys_scrape`).
- **Hit received from an AI** (`phys_apply_impulse`, `spec_contact` §8.4): the same force 40 J during 9 steps (what a previous push still owes is added to it), and the damage of that impulse.
- **Velocity seen by the others** (`coll_vel40`): in the game, the following cars of the same pass meet the player's 40 Hz state, which has already received Δv. Here, `phys_body` (read by the AI for the player) and the player's next pass take the body's velocity plus what the forces still to come owe it. Without this, each hit between the player and an AI would have been counted twice.
- **Correction** (§10): the car is translated by Σ δ_i n_i (track: whole δ; car: half, the other car being taken as just as heavy; safety car: whole δ), without velocity. The previous compression of the wheels and the grip anchors of the tyres follow the translation, so that the next step sees no own movement in it.
- **Damage** (§13, `impact_damage`): one call per record and per pass, with the shared J, the point C and the direction e in car axes. No more accumulation for the player (`end_of_call` now serves only the AI). Engine failed if (M/100)·J > `Engine` and `Failure Rate` allows it; a driven wheel torn off breaks the transmission only under the same condition (player; the AI keeps the port's rule). One impact per record for `race.c` (queue of 32, `phys_take_impact`).
- **The player's CrashRecovery** (§14.1, `race.c`: `player_crash_recovery`). The AI's rule (`ai_traffic.c`, `crash_recovery`), every 0.125 s, with the key `CrashRecovery` (default 3).
  - Bit 2: upside down (u_y < 0.5) and under 5 m/s for more than 4 s: set back upright on the spot, heading kept.
  - Bit 1: S = present wheels without a ground triangle under them. Sound pose every metre if S = 0, at least 3 wheels, u_y > 0.7071, more than 1 m/s and a zero counter; back to it if S = all the wheels two checks in a row, or more than 24 checks with two wheels or more without ground. Counter reset to 0 if S ≤ 1. The first check after a placement (garage, grid, cell) records the pose, as for the AI.
  - **Corrected on 15 November 2026** ("Car replacements (the game's rule)"): `phys_wheel_surface` counted a tyre that does not touch (and the AI a wheel more than 0.25 m off the ground); it is now a wheel without a triangle under it, like the game. `phys_recover` gives back the position and the three angles of the pose, without a ground fit, the complete model stopped and the gearbox in neutral; engine, tyres, brakes, fuel and damage stay.
- **Removed for the player**: the rule "feeler under the ground" and its spring of 1.5·10⁷ N/m, the explicit damper 2√(k·m), the cap "−v_n·m/h" at the whole mass (removed from the code), the two-sided walls and the flanks of kerbs taken as two-sided walls (the player no longer calls `body_contacts` or `track_collide`), the accumulation of the contacts into a single impact, `FeelerOffset`.
- **Cost**: per pass (40 per second), 13 segments against the triangles of the 8 m cells under the box of the segments, prefiltered by their box; one cross product and one dot product per triangle kept, then one per segment. The journal's `Y=` line gives `co=passes/records/J max/µs`.

**Outside `physics.c`**:
- `physics.h`: `PhysFeelerHit` and `track_feelers` (the track side of the pass, defined in `track.c`), `phys_wheel_surface`, `phys_recover`, `phys_coll_stats`, `phys_harness_coll_print` (harness); comments of `phys_apply_impulse` and `phys_body`.
- `track.c`: `TriGrid.coll`, `tri_append` (marks the triangles of the `CollTarget` meshes), `feeler_grid` and `track_feelers` (one-way test on the existing grid), count in `track_status` (`g_status` of 192 characters).
- `race.c`: `player_crash_recovery` and `crash_reset` (garage, grid cell, grid at the start), `co=` in the `Y=` line, `g_status` of 320 characters.
- `ai.c`: unchanged.

**Check** (harness `collide <veh> [incidence]`, 150 km/h in neutral, flat wall; NSC with `WB=2.794`). The spec's values come from a computation without tyres or gravity, with instantaneous impulses (±10 to 20 % beyond the first record):

| Test | Spec §21 | Port |
|---|---|---|
| NSC head-on, nose alone (seen within 0.22 m) | J = 71,190 N·s, J_d 35,600: engine failed | 71,164 N·s (m_eff 1,632 kg), J_d 35,582: engine failed |
| NSC head-on, three feelers | raw 71,190 / 54,550 / 49,310 (m_eff 1,630 / 1,249 / 1,129); shared 28,000 to 29,000 / 22,200 to 22,500 / 20,100 to 20,700; engine intact | raw 71,174 / 55,757 / 52,091 (m_eff 1,633 / 1,279 / 1,195); shared 28,297 / 22,167 / 20,710; J_d max 14,148: engine intact |
| NSC head-on, rebound | ≈ 1.9 m/s | 1.7 m/s at the end of the 25 ms; the wheels, which still turn at 150 km/h, then bring the car back against the wall |
| Hammer head-on | raw 70,940 / 45,570 / 45,570 (m_eff 1,625 / 1,043 / 1,043); shared 29,400 to 31,000 / 19,900 to 20,800; engine intact | raw 70,933 / 46,842 / 46,842 (m_eff 1,625 / 1,073 / 1,073); shared 30,565 / 20,184 / 20,184; J_d max 15,282: engine intact |
| NSC at 15°, wall on the left | pass 1: FL, m_eff 554, J 6,350 to 7,450, e (−0.91; 0; +0.42); pass 2: j_n ≈ 0; passes 4–5: side 9,300 to 10,600, RL 3,700 to 4,000; J_d max ≈ 5,300, engine intact; 135.6 km/h | pass 1: FL, m_eff 578, 6,706, e (−0.90; −0.08; +0.42); pass 2: 374; pass 5: RL 5,950, side 9,559, roof RR 4,431 raw, shared 2,852 / 4,582 / 2,124; then side 1,435; J_d max 3,353, engine intact; 125.4 km/h at 0.3 s |
| Hammer at 15° | pass 1: FL 5,500 to 6,400 (m_eff 474); pass 4: side 6,900 to 7,900, RL ≈ 3,900; J_d max ≈ 4,000; 137.4 km/h | pass 1: FL 5,426 (m_eff 480); pass 2: 470; pass 5: side 10,834 and RL 5,960 raw, shared 6,989 / 3,845; J_d max 3,495, engine intact; 128.7 km/h at 0.3 s |

- The first record follows the spec's formula to within one per cent (Hammer at 15°: the formula gives 5,424 N·s for m_eff 480 kg). The following ones depend on the rotation taken and on the tyres.
- No ground record in these tests, nor in `wall`: when driving, no feeler cuts the road (§15).
- Speed after: 8 to 10 km/h less than the spec, lost in the tyres, which slide while the car turns (the spec ignores them).

**`sim.exe wall`**: `highest origin after the hit 0.064 m, 13 impacts, engine dead 0, final x -242.71 (wall -250.8)` instead of `0.102 m, 2 impacts, engine dead 1, final x -220.70 (wall -250.8)` (detail in §5). Conforming to §20.2: 16,928 then 11,618 N·s at 30° (spec: 14.9 to 17.7 then 11.3 to 13.2), J_d max 8,464 N·s, `engine dead` 0 in the six variants of `WALL_T`, no climbing. The harness has been adapted (§20.1): one-way wall, turned towards the side of arrival, tested by the pass; flat ground y = 0 as a collision surface.

**Vita3K** (Brianza_JR, the profile's NSC, `race drive log laps=2`, two tests of 110 s; the word `drive` only puts the player in the car, it was driven during both tests):
- `track:` line: `collision 28567 (ground 23212, 100 % facing up)`. All of Brianza's HAT ground is also `CollTarget`, and all its faces, oriented this way, face upwards.
- Test 1: one lap from the grid (318.1 / −5.05 / −275.6). The origin stays 0.20 to 0.23 m above the ground found (`gy`), body up ≥ 0.99, no jump. Contacts near (66.5 / −3.08 / −3.5) and (100.7 / −3.16 / 1.2), 9.6 kN·s at most, without effect on the height. At (1,000.1 / −6.10 / −88.0), the car went back to the garage (381.5 / −5.33 / −241.8, `drv=0`, DNF "Retired") without any contact record in the 55 passes before: it is the exit from the car (START), not a wall. Back on the track 8 s later, it scrapes the wall of the pit exit (75 records, 4.0 kN·s at most) without a jump.
- Test 2: one lap and a half. Hit of 7.4 kN·s at (47.2 / −3.04 / −15.9): the car stops against the wall then leaves again. Hit of 12.4 kN·s at (674.3 / −6.29 / −277.0), then 52 scrapes: same thing. The origin stays 0.20 to 0.25 m above the ground, no return to the garage, no `CrashRecovery` reset.
- Before the port: y from −4.3 to +26 m then −700 at the first corner, and return to the garage (373.5 / −5.3 / −242.1).
- **Cost** (column `co=` of the `Y=` line): 27 µs per pass on average in Vita3K, that is 1.07 ms per second (0.018 ms per frame); 3.6 ms per second at most, during a hit. `prof:` line: `player` 0.145 ms per frame on average (0.21 at most) in both tests; a test of the previous VPK (same day, 21:12) gave 0.21 to 0.22: the pass does not show in the player's time. The times of Vita3K are not those of the console.

**Approximated or postponed**:
- **Several triangles cut by a segment**: the cut nearest to S (the game keeps the last one tested, in a grid order that the port does not reproduce; §19 point 3).
- **Generated feelers** (`spec_contact` §3.1, zero or missing feeler, `FeelerFlags`): ported on 14 November 2026, see "Generated feelers" (`spec_contact` §13.4). Before, such a feeler stayed inactive: 581 installed HDV have no feeler key (almost all of RallyWorld 4.0), and their cars went through the walls.
- **Other car**: done on 16 November 2026 ("Contact between cars (the game's rule)"): its `CollTarget` hull, its mass, its inertia and its rotation, its share of the correction, wheel against wheel. The friction applies to the tangential velocity (read again in the exe): the "rebound" of 1.7 to 1.9 m/s of the tests above does not exist.
- **Annexes** (§11): sounds of the material (indices 40, 45, 51), sparks `SPARKS`, shake `SCRAPING`, marks `WALLSKIDS` and `WallSkidThresh`, "last impact" at 0.25 s, flags +0x3429 and +0x3C74: not ported. `race.c` keeps its wall / tyre wall sound.
- **Free objects** (cones, posts, signs, §12): ported on 13 November ("Tracks: scene, materials and objects"), by a hook in `coll_pass`. Wheels and detached parts: not yet (they wait for the car models).
- `Alternate Collision` (body–scenery contact in 13 points): does not exist in this version of the game (§1), not ported. `Pitcrew Push` was already ported ("aids").
- The body–ground contact of the body points (`body_ground`, aero) is unchanged and consistent with the pass: it carries the car, the pass sees only the walls and the flanks; no feeler cuts the road when driving.
- The return to the garage under −1,000 m (the port's safety net) is removed since 15 November 2026: the game has none (with `CrashRecovery` at 0, the car falls; "Car replacements (the game's rule)").
- `GROUND_REACH` (0.3 m above the hub for the tyres, §17.4, §18.1 point 8): outside collisions; replaced on 15 November 2026 by the game's query (1.2 m, "Ground of the AI's wheels (the game's rule)"), the AI's undertray keeping 0.3 m (`UNDERTRAY_REACH`).

**Uncertain**:
- The game fixes the feelers at the CG of the preparation; the port too, with the setting's CG (the burnt fuel does not move them).
- The force of a hit received from an AI lasts 9 steps from its reception: the AI and the player do not go through the same general pass here.
- The state of the engine and the gearbox after a `CrashRecovery` reset: settled on 15 November 2026 (the complete model stopped, the gearbox in neutral, the engine runs; "Car replacements (the game's rule)").
- The grip anchors of the tyres follow the correction translation: the game translates "all the bodies together", the anchor is perhaps not one of them.
- A mirrored GMT matrix would reverse the order of the vertices; none at Brianza.

#### Phase 2: integrator (12 November 2026, `spec_integrateur.md` §2–§7; inventory §6.2 "Phase 2" and §8; `spec_pneu_joueur.md` §3.12; `spec_transmission_joueur.md` §3, §4.5, §5, §7.2)

The player only. The AI keeps its model (`integrate_ai`, `step_ai`, `spec_ai_physics.md`): `aicap` AE86 15.39 / 15.68 / 15.70 m/s², identical byte for byte. The model stays with a single body: the multibody is phase 3.

**Ported** (`physics.c`: `player_step`, `player_trial`, `player_controls`, `player_eval`, `player_drive`, `player_bodies`, `body_stage`, `rot_turn`, `body_ratio`, `scalars_save`, `scalars_load`, `trans_meshed`, `trans_pass`, `trans_controls`, `steer_keys`, `player_steer`, `ground_slope`, `integrate`):
- **One step of 1/360 s** (§2.1):
  - the commands once (`player_controls`);
  - then trials until the step is covered. Each trial: forces at the start (`player_eval`, clock t), stage 1 over h/2, forces at the middle (clock t + h/2), stage 2 over h from the state of the start with the forces of the middle;
  - without reduction: two evaluations per step, instead of one.
- **Bodies** (§3.3, §3.4):
  - the CG moves with the velocity of the start (stage 1) or of the middle (stage 2); the velocity takes F/m·dt;
  - the orientation turns exactly by ω·dt (rotation about the axis ω, Rodrigues' formula), instead of R += h·[ω]×R;
  - the angular momentum (world) takes τ·dt, and ω is drawn from it with the new orientation: the gyroscopic effect comes without a term of its own;
  - the model's origin follows from the CG and the orientation; orthonormalisation after each stage (floats).
- **Scalars saved and restored** (§3.1): speed and angle of each wheel, grip anchor (point, set, date), engine speed, gearbox input shaft. Saved after the evaluation of the start, restored before stage 2 and before a reduced trial. A (axle torque), T_g and the shaft torque are not (spec_transmission §3): stage 2 reads those of stage 1.
- **Reduction** (§2.2, §2.3):
  - for each body, e_F = |F_m − F₀| / (|F₀| + 128·m) and e_τ = |τ_m − τ₀| / (|τ₀| + 128·I_min), forces of stage 1 and of stage 2, reaction of the transmission included; ratio min(1; 0.5/e);
  - × 2.5 when the body exceeds 2.5 m/s at the end of the trial;
  - under 1: back to the state of the start, new trial of h/2 (moderate excess) or 0.999·r·h (r ≤ 0.5), never under 2⁻¹⁸ s, with the forces of the start kept, without a new check; the rest of the step in a new trial, without reading the commands again;
  - no bound on the number of trials, like the game (the port's guard of 64 trials is removed on 16 November 2026, night: never reached).
- **Wheel bodies in the criterion** (see the paragraph **Uncertain**): the port has no wheel bodies, but the own rotation gives the part of their torque that counts here: the torque that each wheel body takes on its axis, (τ_i + B_i + q·T_g) of each segment × s/R (spec_transmission §5.8), that is I·α of the wheel. It enters the criterion with the smallest moment of inertia of the PM's wheel body (`fl_wheel` …, new reading of `inertia=`; NSC and Hammer 1.0, AE86 0.22). Their forces and their other torques will come with the multibody.
- **Explicit wheel rotation** (§3.5): torque of the wheel = −F_x·(r − d) + rolling resistance, as evaluated at the stage. The implicit term `dfx` (apparent inertia I + h·D), the anchor's derivatives and the tyre's secant `kx` are removed.
- **Rolling resistance in the tyre's torque** (spec_pneu §3.13, spec_transmission §5.1): −(`RollingResistance` + `RESISTANCE`)·d·Ω/max(|Ω|; 1), explicit. T_b = command × useful torque + `FrictionTorque` only; useful torque of the disc = |B| − `FrictionTorque` (§5.8).
- **Locks as a system** (spec_transmission §5.5–§5.7): the starting state of each stage comes from the speeds, as in the game:
  - wheel stuck if Ω = 0 exactly, clutch stuck if ω_e = ω_s exactly;
  - gearbox in gear if |ω_s − ρ·mean| < 10⁻⁹ (`trans_meshed`): the flag `box_lock` and the tolerance of 10⁻⁴ rad/s at the engagement are removed;
  - the equalities hold in single precision because the locks assign ω_s = q·Σω, ω_e = ω_s and Ω = 0 in the same order as the tests. The product q·Σω is computed apart: a fused multiply-add (FMA, harness on a PC that has it) otherwise left a residue of 10⁻⁵ and unmeshed the gearbox; the Cortex-A9 (VFPv3) has none;
  - end of shift of §4.5 to the letter: r* = ω_e, and in semi-automatic, after `ClutchTime`, r* = ω_s; r* is computed as the locks compute ω_s;
  - solving, switches and cutting at the events unchanged; 16 segments at most per stage (8 before), guard against a sequence of events that are too short.
- **Differential**: Δ predicted at mid-stage (a/2) with the true inertias; A of the last segment of the previous stage.
- **Reaction of the rotating parts** z·(T_e + F − T_g) at each stage, with the forces of that stage. Engine torque and shaft friction read at the start of each stage, hence at the engine speed of the start of the step (restored before stage 2).
- **Commands once per step** (§4): steering (L(v) and φ(v) at the step's speed, `player_steer`; keys of the controller read once per call, `steer_keys`), aids, gearbox, clutch, shift, throttle chain, brake capacities. The forces of the aids (Spin Recovery, push of the mechanics) are set by the commands and added at each evaluation. On the Vita, one input value per frame (no input thread: like `Fixed Rate Inputs` 0).
- **Slow quantities after the step** (§5): `after_pass` as before, with the last evaluation (the middle of the last trial), Ω and the hub speed of the end of the step, the brake torque of the last stage. The impulse of another car is counted down per step, the wall friction counted per step.
- **Static grip anchor under the midpoint** (spec_pneu §3.12): at each evaluation, it advances by (r − d/2)·(t − t_anchor)·Ω with the stage's clock (`Car.clock`, in double), then its date becomes t; forgetting, stiffness 75·f·Fmax, damping 2√(k·Fz) × 0.4 across and 0.1 along, cap (1 + 0.1·f)·Fmax as in phase 1; saved and restored with the scalars.
- **Dampers** (§7.5): the leg speed comes from the hub's velocity on the slope of the ground under it (the triangle's normal and the slope of the TDF relief), body roll included, × share of the spring. The wheel, without a body until phase 3, follows the ground. The finite difference (x − x_prev)/h is removed for the player (the AI keeps it). The ground under each wheel is now looked for only once per evaluation (the tyre takes the compression's result again).
- Wheel angles brought back into [0; 2π[ once per step.
- **Arranged for the multibody**: `BodyRef` and `player_bodies` (one body: the body shell), `Eval` with the forces of each body, generic `body_stage` and `body_ratio`; phase 3 adds its bodies to the list and its joints between the evaluation and the stages. Replaced since by the multibody core (`mbody.c`, "Phase 3: multibody").

**Removed** (approximated "while waiting for phase 2"): one evaluation per pass; semi-implicit Euler of the body without a gyroscopic term; implicit term `dfx` and apparent inertia; anchor advanced by h·Ω without a clock or a save; locks held by a flag (`box_lock`, 10⁻⁴); end of shift "gearbox and clutch stuck"; rolling resistance in the brake capacity; steering computed once per call of 1/60 s; damper speed by finite difference.

**Check** (harness; `INTEGSTATS=1` prints the trials and the reduced trials, `INTEGLOG=1` each reduction; mode `coastw <veh>`: coasting in neutral, wheel speeds at each step, `T0`, `DT`, `V0`; added to the local `sim.c`):
- **Unchanged byte for byte**: `aicap` AE86 (15.39 / 15.68 / 15.70 m/s²); check values of `tyre`, `fm` and `aero` (laws, not integration); shifts with the wheels held of `trans` (AE86 with and without automatic clutch, Hammer, FBMW07: same steps in neutral, same speeds, same instants of sticking as in phase 1 and as in §8 of `spec_transmission_joueur`), the harness now doing both stages.
- **No NaN** in `slow`, `burst`, `aids`, `collide`, `drop`, `tdrive` (Hammer, AE86, NSC). Locks: at most 12 switches of one lock per second in `tdrive` (4 before).
- **Rest** (NSC, `slow`): 0.001 km/h instead of 0.000; 1st without pedal: 0.021 km/h instead of 0.020. Brake held 10 s: 3,982 trials for 3,600 steps (NSC, settling), none reduced for the Hammer and the AE86.
- **Start and full load**: the wheelspin in 1st accelerates a little more (Hammer, `wall`: 25.1 instead of 23.8 km/h at 4 s, 42.3 instead of 40.1 at 5 s): the implicit term removed a damping proportional to the step, the cause given for the 360 / 600 Hz difference (spec §0.6).
- **Hits** (`collide`, NSC head-on): 71,158 / 55,623 / 52,182 N·s raw instead of 71,174 / 55,757 / 52,091; 0.8 instead of 0.9 km/h 0.3 s after. `drop` NSC at 8 m/s: origin from −0.111 to 0.160 m (−0.105 to 0.152), same final height.
- **Braking** 100 → 0 (NSC): 3.6 s, as before.
- **Reductions**: `wall` 9,712 trials for 9,360 steps (170 reduced, all in the first 3 seconds except one, at the hit). `tdrive` (spin in 1st at low speed, then braking): 1.04 trials per step for the Hammer, 2.9 for the NSC, 6.0 for the AE86 (`MinSpeed` 3, front wheel of 0.38 kg·m²).
- **Coasting under `MinSpeed`** (see the paragraph **Uncertain**): above 13 m/s, the NSC decelerates as before to within 4 % (0.45 instead of 0.43 m/s²); below, the most loaded wheels oscillate by ±1 rad/s at about 100 Hz and the deceleration doubles (0.83 instead of 0.42 m/s² around 11.5 m/s). Without the anchor (local test), no more oscillation. Wheel releases in `tdrive`: 4,949 (NSC) instead of 43, 22,924 (AE86) instead of 62, for the same reason (front wheels around zero during the spins).

**`sim.exe wall`**: `highest origin after the hit 0.064 m, 283 impacts, engine dead 0, final x -245.53 (wall -246.5)` instead of `0.064 m, 13 impacts, engine dead 0, final x -242.71 (wall -250.8)`. Checked with the `physics.c` of the previous commit compiled into the same harness:
- **Start**: the wheelspin in 1st accelerates a little more (above) and the car turns less (heading −0.539 instead of −0.556 after the 1→2 shift). Shifts 1→2, 2→3, 3→4 at 5.37 / 9.56 / 13.84 s instead of 5.49 / 9.76 / 14.08 s.
- **At 20 s**: 147.8 instead of 146.7 km/h, heading −0.484 instead of −0.502: the wall is placed at −246.5 instead of −250.8; 150.2 km/h at the wall (149.1).
- **Hits**: 16,643 then 11,137 N·s at 30° (16,928 and 11,618 before; spec §20.2: 14.9 to 17.7 then 11.3 to 13.2 kN·s), J_d max ≈ 8,300 N·s: the engine stays intact.
- **After**: the third hit (3,117 N·s at the front corner, 2,837 before) punctures the front right tyre (10 kPa; `WALLTYRES=1` prints the pressures). The car sinks on this corner (origin 0.013 to 0.027 m), stays leaning on the wall and scrapes until the end of the 6 s: 283 impacts, almost all under 200 N·s. No climbing: the highest origin after the hit stays 0.064 m, the height before.
- With `WALL_T` at 19.8 / 19.9 / 19.95 / 20.05 / 20.1 / 20.2 s: `engine dead` 0 and 0.064 m in the six cases; the car leaves again along the wall (5 to 14 impacts) four times, stays leaning on the wall (271 and 286 impacts) twice.

**Vita3K** (Brianza_JR, the profile's NSC, `race drive log track=Brianza_JR laps=2`, about 2 min; the VPK of this work, then, to compare, that of the previous commit in the same evening):
- Lap: from the grid (318.1 / −5.05 / −275.6), the car follows the circuit up to (995.1 / −5.83 / −45.0); the origin stays 0.20 to 0.23 m above the ground found (`gy`), body up ≥ 0.99, no jump, no contact (`co=40/0/0`). It then goes back to the garage (381.5 / −5.33 / −241.8, `drv=0`) at the same place as in the collision tests: the exit from the car, not an incident.
- **Cost** (`prof:` line): `player` 0.18 to 0.26 ms per frame when driving (0.205 on average), 0.19 to 0.22 when stopped on the grid. VPK of the previous commit, same session: 0.13 to 0.16 when driving (0.143 on average), 0.15 when stopped. That is about ×1.4, under the doubling: commands, slow quantities, collision pass and head are done only once per step, and the ground under each wheel is looked for only once per evaluation. The high values (0.26) fall at the start and in the hairpin taken at 30 km/h, under `MinSpeed`, where the step is reduced (as in the harness). The times of Vita3K are not those of the console.
- The Vita3K instance keeps the VPK of the previous commit installed (the last one launched).

**Approximated or postponed** (phase 3; done since, see "Phase 3: multibody"):
- The criterion sees only the port's bodies: the body shell, and of the wheel bodies their axle torque alone. The forces of the wheel bodies and of the uprights, the reactions of the joints, the tank and the head (still integrated after the step, `head_step`) will come with the multibody; the game perhaps reduces more often (kerb hit on an upright of 18 kg, spec §2.5).
- Reactions of the transmission on the body: mean of the stage (the game weights the segments by s/R, which counts only in multibody).
- The mass, the CG and the inertia of the tank change after the step and stay fixed during its stages (the game has a tank body).
- Leg speed: the massless wheel follows the ground; the sharing of speed between tyre and spring takes the static share k/(k + k_s) again.

**Uncertain**:
- **Wheel bodies in the criterion.** The spec (§2.5) assumes that the refinement is rare. Yet, explicit and without wheel bodies, the own rotation diverges at the midpoint as soon as the tyre is stiffer than the stage can follow: NSC at a standstill after a braking (wheels at ±5 rad/s and ±2,800 N·m from one stage to the next, car creeping at 0.2 km/h), AE86 at low speed (`MinSpeed` 3, front wheel of 0.38 kg·m²). The axle torque of a wheel body is part of its forces in the game's criterion; taking it alone is enough to hold the standstill. It is a reading of the specs (axle torque given back to the wheel body, spec_transmission §5.8; criterion per body, spec_integrateur §2.2), not a recording of the game.
- **Oscillation under `MinSpeed` when driving.** Above 2.5 m/s the threshold goes to 1.25 and lets live the oscillation of the own rotation that the anchor's longitudinal damping creates (0.1·c_a, spec_pneu §3.12 already notes h·850 ≈ 2.4, beyond an explicit scheme): the NSC coasting under 47 km/h braked twice as much as above, wear of the most loaded tyre ×3 in this phase. To compare with the real game (telemetry: coasting in neutral under 47 km/h, deceleration and wheel speeds) before touching anything; if the game does not do this, its criterion sees more than the axle torque (complete wheel bodies, phase 3) or a law of the tyre is misread.
- Commands: one value per frame; the game interpolates the axes between the samples of its input thread (`Fixed Rate Inputs` 1, default). Keys `Steer Ratio Speed` and `Speed Sensitive Steering` read once per call.
- Guard proper to the port: 16 segments at most per stage, never reached in the harness's tests. The bound of 64 trials per step is removed (16 November 2026, night): the game has none.
- The anchor's date is a clock in double; an anchor set again in the middle of a stage 1 then restored keeps the date of the start, like the game.

#### Phase 3: multibody (13 November 2026, `spec_multicorps.md` §2–§10, §14, §15; `spec_placement.md` §3.4, §3.5)

The player only. The AI keeps its model: `aicap` AE86 **15.39 / 15.68 / 15.70 m/s²**, and `aibrake`, `aistatic`, `aispin`, `hit` of the AE86 identical byte for byte (except the harness's header line, which now describes the model).

**Ported**:
- **Core** (`mbody.c`, `mbody.h`, new, without allocation):
  - bodies (position of the CG, axes, velocity, angular momentum, inverse world inertia);
  - ball joints (3 rows), hinges (2), bars (1), solved exactly at the level of the accelerations by Lagrange multipliers, Baumgarte restoring with critical damping, ω₀ = 288 s⁻¹ (§4, §5.1);
  - order of the rows by the game's local search (§5.3): 34 rows for the NSC (order of the spec: rear ball joints and hinges, front left then right ball joint and hinge, axle arms and Panhard, front left then right bars), 40 for the FBMW07, without fill-in;
  - LDLᵀ factorisation in this order, without pivoting, one 1/D per row; **three unrolled solvers**, like the game: 40 rows (FBMW07, Formula IS, Panoz except GTS, rF3, Rhez 2006, rTrainer, ZR, Venom, Rayzor, Howston), 34 rows with a live axle (NSC, Hammer, AE86, Panoz GTS, safety cars), 34 rows of the Rhez 2005. Same operations in the same order as the index programs (results identical to the bit); another PM takes the programs. The code of the three (`mbody_unrolled.c`) is written by `tools/gen_mbody_unrolled.py` from each pattern's links (until 7 December 2026 by the harness, `mb_emit`); the harness prints a car's pattern in the script's form (`sim.exe mbgen <veh>…`, with `-DMB_GEN`);
  - midpoint stages of each body (§6.2, §6.3), reduction criterion on all the integrated bodies, reactions on the bodies (§5.5);
  - real type `mbreal`: `float` on the Vita (the user's choice, spec §12.5), `double` with `-DMB_DOUBLE` to compare in the harness.
- **Reading of the PM** (`pm_record`): `[JOINT]`, `[HINGE]`, `[JOINT&HINGE]` on top of `[BODY]` and `[BAR]`, `axis=`, `pos=<body>`, the game's defaults (mass 1, inertia (1; 1; 1)).
- **Static placement** (`mb_setup`, §7, at each setting): positions of the wheels with all the rules (`AlignWheels` at 1 by default, recentring, tracks and wheelbases imposed whatever `AlignWheels`); reference plane at −`GraphicalOffset.y`; body mass, aimed CG, body CG B and vector d; the game's corner loads; deflection of the tyres at the setting's pressure; wheel centres at R − δp − RH − `CGHeight` of B, **each corner at its own ride height**; base roll; toe and camber as a local rotation vector; axle oriented by its wheels; inner points (`FixInnerSuspHeight`, `CorrectedInnerSuspHeight`); Panhard above the ground (`RightTrackBar` at the body point, `LeftTrackBar` at the axle point); caster on the ball joints; rack gains; lengths of the bars; legs (c, L, L₀, thresholds of the bump stops with these loads, wedge); wheel inertia `SpinInertia` on the axis; **residual body inertia in m·d**; tank at its anchor minus the sag.
- **Pose on the track** (`mb_place_track`, `spec_placement` §3.4, §3.5): the body at the orientation of the slot, lowered until the lowest static support touches its ground; each wheel that has found a ground enters it by 1 cm, its carrier moved along its bars (kinematics in double), without passing the rebound limit. The model's origin ends, as in the game, at `GraphicalOffset.y` + the ride height above the ground (Hammer: about 0.17 m instead of 0.064 m).
- **Forces** (`mb_eval`, §8):
  - legs, anti-roll bars and third elements between carrier and body on the true geometry: length, extension speed drawn from the velocities of the two bodies at the attachment points, +F·n on the carrier at P_s, −F·n on the body at P_b;
  - tyre on the wheel body: centre, velocity and complete angular velocity of the wheel body, Fz = k·d − `Damper`·(v_C·n) (× 4 punctured) + rim, normal at the centre, frame L = a × n, T = n × L, γ = arcsin(a·n), slip forces at P + L·t (the self-aligning moment emerges), rolling resistance torque on the wheel body; the anchor as in phase 2, measured from (C.x; P.y; C.z);
  - **lens and 4×4 ground mesh** (§8.3, `mb_contact`): sphere cut by the second sphere on the side where the axis goes down, world mesh of step max(√2·0.45·`Width`; 0.22 m), columns and rows that keep the low point in the middle cell, 18 triangles, the deepest gives d, P and n; material of the cell (probed under P when its corners differ). The heights of the mesh are kept per wheel (64 points): a point is probed again only if the start of the probe (centre + 0.1 m) can see another surface;
  - aero, body–ground contacts, jacks, hits of the 40 Hz pass, aids: on the body, as before, referred to the body's CG;
  - gravity on each body; tank on a 3D spring (k = `FuelTankMotion`₀·m, c = 2·`FuelTankMotion`₁·√(k·m)), reaction on the body at the anchor; its mass 0.5 + 0.74·litres + penalties, updated at each step.
- **Stage** (`mb_drive`, `mb_trial`, §6.1, §6.4, §8.4): own rotation torque taken from each wheel body (a·τ) and given to the transmission; reactions weighted by s/R: I·α on the axis of the wheel body, −B on the carrier (anti-dive through the arms), −q·T_g on the axle (or the body), propeller shaft taken from the axle and given to the body; then joints, integration, **wheels set back** on their carrier (axes of the carrier × own orientation of the wheel × own rotation, ω of the carrier + Ω).
- **Rack** (§9, `mb_rack`): once per step, the body end of each tie rod moves in x by G_i·f, f = u₁·L(v)/L_max; the angles of the wheels come out of the joints (Ackermann, bump steer, caster). Rack force and mean of the front lateral forces over 4 steps computed (display only: no force feedback on the Vita).
- **The Car** keeps the pose of the body (model's origin, axes, velocity at the point `Car.cg`, ω), written after each stage; during a call, its CG is that of the body and its feelers those of the placement (relative to B, at its height with `FeelersAtCGHeight`), the aero reference plane that of the placement; after the call, it gives back what the AI copies and the tables read (the setting's CG, feelers of the old placement). An outside displacement of the Car (correction of the collision pass, placement, harness) moves all the bodies.
- `phys_wheels` gives the centre of the wheel body and its angle around the body's vertical axis; `phys_probe` the leg compression from the static pose.
- `phys_load` refuses a PM that the model cannot run (no body, wheel or carrier missing, joint to an unknown body), as the game stops on a PM error; the status gives the cause (see "Inventory of the installed cars": no installed PM is refused for its content).

**Removed** (single-body approximations, phases 1 and 2): the leg brought back vertical at the hub (`x_ref`, `preload`, `rest_load`, share of the spring `xs`), the tyre in series with the spring (`tyre_series`, `d_ref`, `tyre_deflection`), the vertical ray under the hub and the slope of the ground (`ground_slope`), the old evaluation and the single-body stages (`player_eval`, `player_drive`, `player_trial`, `BodyRef`, `body_stage`, `body_ratio`), the criterion of the wheel bodies reduced to their axle torque (`body_imin`), `pm_wishbone` (camber gain, kingpin inclination, roll centres), the caster and the kingpin added to the camber when steering, the lateral force at the roll centre, the load transfer ± shaft torque / track of the axle, the steering and the toe added to the tyre's frame.

**Check** (harness; modes added to the local `sim.c`: `mbinfo <veh>` placement, solver and kinematics, `mbrest <veh>` rest with error of the joints and ‖RᵀR − I‖, `mbsteer <veh>` rack, `mbtime <veh>` cost, `mbgen <veh>…` the cars' row patterns for `tools/gen_mbody_unrolled.py`; variables `MBRES=threshold` right-hand side after solving, `MBCUT=1` reductions per body, `MBLOG=1` in `wall`):

| §15 | NSC06 | AE86_N2 | FBMW07 |
|---|---|---|---|
| Body; residual inertia (m·d) | 1,347.36 kg; 2,165.7 / 2,636.9 / 339.7 (spec 2,165.5 / 2,636.9 / 339.4) | 697.70; 911.2 / 989.7 / 147.7 (identical) | 503.70; 508.4 / 590.4 / 56.5 (identical) |
| W_i (N) | 3,926.0 / 3,104.8 / 3,457.5 / 2,734.2 | 2,110.3 / 1,314.3 | 1,074.7 / 1,398.4 |
| δp (mm); wheel centres / B | 15.28 / 8.22 / 14.57 / 7.98; −0.0548 / −0.0683 / −0.1303 / −0.1443 | 15.18 / 10.14; −0.1806 / −0.1771 | 5.63 / 7.02; +0.1114 / +0.0860 |
| c; L; L₀ | 0.98287 / 0.99228; 0.40697 / 0.40311; 0.45191 – 0.44251 / 0.49057 – 0.47227 | 0.98163 / 0.97815; 0.45800 / 0.42600; 0.50694 / 0.47325 | 0.50432 / 0.59701; 0.62460 / 0.53600; 0.62880 / 0.54253 |
| Camber, toe per wheel | +6.0 / −2.0 / +2.0 / −2.0° (base roll 0.0165 rad); −0.128° | −1.5 / 0°; +0.053° | −3.4 / −1.8°; −0.050 / +0.025° |
| Caster; Panhard (body; axle) | ±10.7 / ±14.9 mm; x +0.410 y −0.1942; x −0.590 y −0.2489 | — | — |
| Kinematic MR front; MR/c | 0.9242 / 0.9210; 0.940 / 0.937 | 0.8681; 0.884 | 0.4126; 0.818 |
| Axle: heave; dL/dφ ÷ (track/2) | 0.9995 / 0.9850; 0.668 | 1.0159; 0.782 | rear 0.5594; 0.937 |
| Negative camber gain (°/cm) | FL +0.265, FR +0.244 | +0.417 | −0.070 / +0.233 |
| Wheel rate (N/m) | 75,909, 75,381 / 39,805, 38,656 | 33,108 / 29,349 | 62,914 / 77,267 |
| Roll front; rear (N·m/rad); front share | 322,928; 21,204; 0.938 | 61,440; 20,035; 0.754 | 166,876; 129,061; 0.564 |

- AE86 and FBMW07: all the values of §15 found. NSC: all, except what depends on the front right corner. The spec took the HDV's FR ride height (`RideHeightSetting` 24: 0.2159 m); the garage's stock car rule (`Rules=1`, `spec_garage_moniteur` §3.6, `garage.c`) derives it from the three others, FL − RL + RR = 0.1524 m, and it is the one the game applies. Hence the FR wheel centre (−0.0683 instead of −0.1318), the base roll (0.0165 instead of 0.0372 rad), the motion ratio and the camber gain of the FR, and 0.5 % on the front roll.
- **The NSC is no longer twisted.** With this rule, the four corners are in one plane. At rest without fuel (`REST=1 aero`), the reference plane is 0.1364 m above the ground at the front and 0.2162 m at the rear, for 0.1397 and 0.2159 at the setting (−3.3 mm at the front: the game's equilibrium difference, §15.4, "the NSC sinks by about 3 mm at the front"). Body point 0 (front left) is at 78 mm (53 mm before this work), point 1 at 109 mm (146 mm). With the fuel: 82 and 112 mm. The old port's placement of the hubs started from the minimum of each corner's height range (0.0635 at the FR).
- **Solver**: joint errors of 10⁻⁷ m at rest, right-hand side recomputed after solving under 2·10⁻³ m/s²; ‖RᵀR − I‖ from 1 to 6·10⁻⁶ after a few seconds, 2.6·10⁻⁵ after 20 s of driving (no reorthonormalisation, like the game). Float and double: same static pose to within 10⁻⁴ m, loads to within 1 N.
- **Rack** (`mbsteer`, at a standstill, command ±1): NSC 37.3 / 30.7° for 35° of lock (anti-Ackermann: tie rods ahead of the axis), AE86 31.3 / 34.9° for 33°, FBMW07 28.4 / 33.0° for 30°; static toe found at the centre.
- **Robustness**: no NaN in `slow`, `burst`, `tyre`, `fm`, `aero`, `collide`, `tdrive`, `aids`, `drop`, `garagepage` (NSC, AE86, FBMW07, Hammer). The check values of `tyre`, `fm`, `aero` (laws) do not move. Switches of one lock per second in `tdrive`: NSC 8 (25 with the single-body model), Hammer 12 (12), AE86 13 (3), FBMW07 **47** (5). Those of the FBMW07 come from the car stopped, engine stalled, without brake: its front left wheel turns by ±0.03 rad/s around zero and its friction sticks and unsticks (1 cm/s at the ground, invisible); the wheel body now has its own mass on the tyre and the leg.
- **Reductions of the step**: at rest, none (1,080 trials for 1,080 steps, Hammer); `wall` 9,266 trials for 9,360 steps, 369 reduced, almost all during the settling of the first seconds.

**Cost**:
- PC harness (`-O2`, `mbtime`, NSC, 60 s of driving at 60 % throttle, 258 km/h): **0.144 ms per call of 1/60 s**, against 0.096 ms for the single-body model. Per call: joints 19 µs (13.3 solves), tyres and contact 14 µs, stages and setting back 28 µs, the rest (commands, slow quantities, collision pass) unchanged. The unrolled solvers do the factorisation and the substitutions in 5.5 µs per call instead of 10.2. 6.1 ground probes per evaluation at 258 km/h (4 before): at this speed a wheel advances 0.1 m per evaluation, one column of the mesh every two.
- What was done for the Cortex-A9 (in-order issue VFP): unrolled code (no index or short loops: the compiler orders the independent chains), linear and angular terms of the assembly summed apart, no linear term for the hinge rows, wheels without an integrated own rotation (the setting back overwrites it), no sine and cosine of the own angle when the wheel's inertia is the same on its two other axes (all the installed PM), no allocation. NEON is not used: GCC does not vectorise float without `-ffast-math`, and the assembly, the largest vectorisable item, would need scattered loads for the same number of loads.
- **Vita3K** (Brianza_JR, the profile's NSC, 12 AIs, `race drive log track=Brianza_JR laps=2`, 110 s): `prof: player` **0.35 to 0.39 ms per frame** in the race (0.87 on the first line, loading included), against 0.18 to 0.26 ms for the single-body model in the same instance (phases 2 and 4): about × 1.9. 60 frames/s, `update` 1.2 to 1.4 ms. The times of Vita3K are not those of the console (the spec estimates 0.8 to 1.2 ms per frame in float on the Vita): the `prof:` line of the console's journal will tell.
- Leads if needed on the console: NEON for the assembly (four pairs at a time, identical results if the order of each sum is kept), normals of the mesh's triangles kept as long as the window does not move, fewer ground probes at high speed.

**Vita3K** (same test): the NSC set on the grid 0.17 m above the ground found (`pp` 318.1 / −5.10 / −275.6, `gy` −5.27; 0.20 to 0.23 m with the old placement), body up 1.00, no contact (`co=41/0/0`). When driving (the car did the lap): origin 0.16 to 0.18 m above the ground, body up 1.00 on the 100 `Y=` lines, no error. The AIs do not change.

**`sim.exe wall`**: `highest origin after the hit 0.182 m, 7 impacts, engine dead 0, final x -221.33 (wall -251.3)` instead of `0.064 m, 13 impacts, engine dead 0, final x -238.25 (wall -246.5)` (detail in §5).

**Chosen differences, approximated or postponed**:
- **Error angle of the hinges** as atan2(|h_N × h_P|; h_N·h_P) instead of arccos(h_P·h_N) (§4.2). In float, arccos advances by steps of 3.5·10⁻⁴ rad near 1 (§12.3): K_p times that gave ±30 to ±80 rad/s² of noise on the front wheels at rest (one step reduction out of two). In the game, after the setting back, a wheel's axis is that of its upright to the bit and its arccos sees 1; in the port, the wheel and its upright also share their axes to the bit (relative orientation identity), and the atan2 stays right for the axle.
- **Direction of the error**: the spec writes e "which brings the axis of P onto that of N" in the term +K_p·p·e; the restoring is stable only with the rotation that brings the axis of N onto that of P. The port takes that one.
- **Position and velocity errors** of the joints computed as differences between the two bodies before the gain (not S_N − S_P of two world positions): a float at 1 km has steps of 6·10⁻⁵ m, which K_p turns into 5 m/s² of noise (§12.3).
- **Setting back of an axle wheel**: axes of the axle × orientation of the wheel in the axle (camber, toe of the placement) × own rotation. The spec writes R_carrier · Rx(φ); taken to the letter, the NSC's rear camber would disappear at the first stage.
- **Buckle of a wheel**: applied to the orientation of the wheel in its carrier and to the axis of the hinge on the carrier's side, so that the hinge holds the buckled wheel.
- **Torn-off wheel**: the wheel body and its upright (not the axle) are parked, their joints deactivated (identity rows), the corner's leg cut; a wheel given back (repair) returns to the static pose.
- **Material under P**: that of the cell when its four corners have the same, otherwise a probe under P. **Diagonals** of the cells: (u; v)–(u + 1; v + 1) (uncertainty 3 of the spec); the 18 triangles are tested, from the middle outwards, with a rejection by the plane.
- **Placement**: `CenterWheelsOnBodyX` recentres on the middle of the box of the root instance (ported on 16 November 2026, night; no installed car turns it on). The pose assumes, like the game, that the leg carries W_i through c: the car is not quite in equilibrium at the first step.
- **Head**: still integrated after the step (`head_step`), outside the criterion. **Arms of the criterion**: total forces, reactions included.
- **Force feedback**: computed, not shown.

**Uncertain**:
- ~~Does the game really compute in 24 bits (§12.4)?~~ No: the simulation goes back to 53 bits (`spec_multicorps` §19). The multibody's float stays the port's choice (rounding difference, "Player physics: end of work item 10").
- Orientation of the axle wheel at the setting back, and sharing of the buckle: readings of the port, to check on the game (telemetry: the NSC's rear camber when driving).

#### Phase 4: annexes (13 November 2026, `spec_annexes_physique.md` §2–§5, §7, §9; without the weather)

The weather (temperatures according to the time of day, rain, §6, §8.5) is ported apart: see "Phase 4: weather". The pit exit held at red (§8.1) is not ported. The game's three dead paths (end-of-race failures §2.11, second hold at the start §8.3, `sub_470760` §8.4) are not either, as the spec asks.

**Ported** (`physics_files.c`, unless stated):
- **Engine life** (§2.1–§2.8, `load_engine`, `failure_prep`, `engine_life_after`, `engine_fail`, `engine_hit`, `life_effects`, `fail_table`):
  - reading of `LifetimeEngineRPM` (rpm → rad/s), `LifetimeOilTemp` (°C → K), `LifetimeAvg`, `LifetimeVar`, the game's defaults (1,750; 50 rad/s), (120 °C; 4), 10,000 s, 3,600 s;
  - at the preparation (`place_core`): L = `LifetimeAvg` + `LifetimeVar`·n (`LifetimeAvg` if L ≤ 0); `Failure Rate` 0: infinite life; 2 and 3: L / s;
  - after each step, after the oil: L −= h·(1 + b·`BoostEffects[2]`)·(1 + v_r·`RamEffects[3]`)·(½(2^((|ω| − R₀)/R₁) + 2^((T_oil − H₀)/H₁)) + s_p);
  - at 0 (retirement reason 1): partial failure possible (effect 0.4·n − 0.1, new life of 1 to 26 s according to u, shifted by 0.04 towards the oil when it dominates, severity 0.1·n + 0.15), otherwise a clean break: no more full-throttle part in the torque table (`eng_full_off`, read by `engine_parts`), the engine only brakes; the port retires on it (`engine_dead`, port choice);
  - misfires of a partial failure in `throttle_chain`, before the final factor: uniform table read at 11.5·t·ω/ω_lim, γ × (1 − s_p·m²);
  - after the break: no more starter (condition C on L > 0), consumption and heat go on (φ is no longer forced to 0), visual effects off under 5 m/s (−26.4 and −36.4 s);
  - hit beyond `Engine` or driven wheel torn off, with `Failure Rate` 1, 2 or 3 (3 did not break before): life at the smallest positive (`DBL_MIN`, instead of the smallest denormal double); the next step draws π = (n > 0.3);
  - draws on a separate sequence (`fail_rnd`), which moves neither the damage nor the starter.
- **Factor s** (§2.3, `race_session.c`: `failure_scale`, `phys_set_failure_scale` at the start of each session): in the race, mean of (`RaceLaps`·120/`RaceTime` + 1)/(laps + 1) (keys of the GDB, `RaceTime` 120 by default) and of 7,350/(60·minutes + 150); 1 elsewhere. Column `fs=` of the `Y=` line.
- **Brakes** (§2.9): wear × s with `Failure Rate` 2 or 3, 0 with 0; failed disc: reason 5. Reasons read by `phys_dnf_reason` (`race_start.c`: `g_dnf_why`; `ai.c`: `dnf_why`).
- **Slipstream** (§4, aero §10, `draft_setup`, `phys_wake`, `wake_sample`, `phys_set_wake`, `phys_set_ai_wake`, `phys_accel`):
  - parameters of the HDV's `[BODYAERO]`, otherwise of the rFm's `Drafting{}` block (`rfm.c`, `phys_set_drafting` from `race.c`), otherwise the game's defaults; a table 137 × 16 per vehicle definition;
  - at 8 Hz (one AI tick out of five, `ai_steps.c`: `draft_update`): each car on the track (player, safety car, AI out of the garage) leaves a wake along its arc (mean acceleration of its last call); each car samples those of the others, never its own, 1 m ahead of and 1 m behind its CG;
  - player: the two samples (its aero already turned them, `aero_wake`); AI: their mean, taken from its velocity for its drag and its downforce (`step_ai`), as the spec says (§4.4); its drag shape stays the port's;
  - column `wk=` of the `aiN` lines (norm of the mean wake).
- **The AIs' collision pass at 40 Hz** (§9, common `coll_pass`, `ai_track_due`, `phys_set_ai_track`, `phys_ai_coll_stats`):
  - at the end of each tick of 1/40 s of an AI, the player's pass: the game's 13 feelers (`load_feelers`), segments from the CG of the previous pass, plastic impulse, friction 0.25, sharing;
  - the impulse enters the AI's velocity and rotation at once (I⁻¹ on the diagonal, without `AITorqueStab`); correction: track whole δ, car δ·m_B/(m_A + m_B) (mass of the other in `PhysRival.mass`); the tyres' anchor and the previous compression follow;
  - track tested only if the game's filter allows it (§9.2): 3 cm travelled since the last test, then 3 wheels on a surface of grip < 0.985, or a feeler (or S) within 10 cm of the collision widths `wp_dwidth` (the smallest of the car's waypoint and its neighbours, `ai_traffic.c`: `ai_track_ctx`), or the car beyond the next or previous waypoint; without a waypoint, always;
  - AI against AI only at the ticks multiple of round(40/R), R = `AI to AI Collision Rate` (20 by default, 20 Hz), AI against player at each tick (`ai_traffic.c`: `set_traffic`);
  - an impulse owed by a car already gone through in the tick is applied before the AI's step (`ai.c`), so as not to count a contact twice;
  - damage per record (`impact_damage`), none during the formation lap (`g_form`, the game's phases 1 and 3); an impulse received from another car too (`phys_apply_impulse`);
  - preselection of the cars in the pass (player included): those whose origin is within R_max + the radius of their box + 0.1 m; it rules out only cars that `box_hit` would have rejected;
  - column `aic=passes/track tests/records/µs` of the `Y=` line.
  - Removed: `body_contacts` (wall spring of 1.5·10⁷ N/m, damper, budget at the effective mass, rule of the feeler under the ground, two-sided walls of `track_collide`), `rival_hit`, the accumulation of the AI's contacts (`apply_impact`) and the constants `BODY_COLL_SPRING` / `DAMPING`.
- **Four-wheel drive** (§5, `trans_setup`, `diff_4wd`): `RearSplit` (setting, 0 without a range), `Pump4WDEffect` (1; 1; 1), `Power4WDEffect`, `Coast4WDEffect`, `Preload4WDEffect` (0; 0; 0), `Handbrake4WDRelease` (2, floor 0.001); at each stage, the correction (s_R − ½)·A/2 from the front to the rear, then the centre, front, rear locks in that order, the centre released by the raw handbrake under R. The AI keeps its model (25 % per wheel).
- **Boost and ram** (§3.4, §3.5): `BoostPower` and `RamEffects[1]` × 30/π (the ram was 9.55 times too weak); notch b = that of the `EngineBoost` setting (0 without a range, `engine_table`).
- **Launch control** (§3.1–§3.3, `launch_step`, `trans_controls`): the player's `LaunchEfficiency` (0), `LaunchVariables` (7), `LaunchRPMLogic` (300; 400 rad/s); armed by the command held in neutral under 2 m/s (brake held, sequential requests cancelled), launched at the release, finished when the pedal goes under 0.8; aids forced (traction control `LaunchVariables` & 3, automatic upshifts and Auto Lift); clutch open when armed, then set in 1st to pass `LaunchEfficiency` × Σ (r − d)·Fmax of the driven wheels; throttle window in `LaunchRPMLogic`. Command `phys_launch_control`, bound to no key (the aids are set only in the menu on the Vita): no effect today.
- **Failures of the AIs** (§2.12, `phys_ai_failures`, called by `ai.c` after `phys_ai_second`, in a green session, outside the yellow queue: status 10, `sub_59E800`): four timers k·`LifetimeAvg` + n·k·`LifetimeVar` (k = 1; 1.5; 1.65; 1.8), with `Failure Rate` 1 or 2, ÷ s with 2; engine (reason 1): partial failure (full-throttle part × 0.9, new timer) or break (state 2, `engine_dead`); brakes (5): one axle ÷ 32; gearbox (2): gear stuck, state 1; suspension (4): spring of one corner lengthened by 5 cm, state 2; the game's postponements, the failure examined again every second (timer 0): engine and gearbox under half the limiter, brakes off the brake pedal (`ai_pedal_brake`, that of the last call) or under 10 m/s, suspension under 10 m/s; reason noted as soon as it falls due (15 November 2026, "AI on ovals"; before: timers running under yellow, brakes and suspension postponed for good, engine and gearbox never postponed).
- **Damage** (§7.4, §7.5, §7.7): wheel torn off only beyond `WheelBend` **and** `WheelDetach`; buckle without a second random sign, accumulated, reason 4 beyond 0.015 rad; neither buckle nor puncture for the AI; AI wheel torn off: reason 6; repair in the pits (`phys_repair_body`): wings at the origin, body lift and drag brought back to 0.15 and 0.12 above, diffuser to 0.25.
- **Pit jacks** (§7.1, `phys_set_jacks`, `jack_forces`; `race.c` during the service): 3D springs of 160,000 N/m and 6,500 N·s/m at the body points 0 to 3, anchored at the lift + m·g/(4·160,000) above the point; one side from 0 to 0.096 m in 0.6 s, then the other; released at the end of the service.

**Outside `physics.c`** (short changes):
- `physics.h`: life, reasons, wake, the AIs' pass (`PhysAiTrack`, `PhysRival.mass`), failures of the AIs, jacks, launch control.
- `race.c`: factor s at the start of each session, retirement reason read from the physics, `Drafting{}` block given to the physics at loading, jacks during the service, columns `aic=` and `fs=` of the `Y=` line.
- `ai_steps.c`: update of the wake at 8 Hz (`draft_update`, acceleration and mean wake of each car), waypoint and collision widths of each AI (`ai_track_ctx`), AI against AI rate, mass of the cars, owed impulse applied before the step, list of rivals emptied at the start of each tick and before setting down a car (otherwise an AI met the player's list, where it is itself), failures at the slow update, retirement reason of the physics, columns `wk=`, `ct=` and `cr=` of the `aiN` lines.
- `rfm.c` / `rfm.h`: reading of `Drafting{}`, `rfm_current`.

**Check** (harness; modes added to the local `sim.c`: `life`, `draft`, `awd`, `launch`, `jacks`, `aifail`, `aigrid`):
- **Life** (`life <veh> rpm oil`, §2.15): AE86 at 9,000 rpm and 143.7 °C: f_r 0.1146, f_h 12.02, rate 6.068, mean life 3,560 s (712 s ÷ 5); at 8,500 and 120 °C: 0.001506 / 1.542 / 0.7719 / 27,984 s. NSC at 9,000 and 117.4 °C: 2 / 7.718 / 4.859 / 4,531 s (906 s); at 9,400 and 115 °C: 8 / 3.978 / 5.989 / 3,676 s; at 8,500 and 110 °C: 0.3536 / 1 / 0.6768 / 32,529 s. Hammer at 5,500 and 76.7 °C: rate 8.5·10⁻⁵ (1.8·10⁸ s). FBMW07 at 18,000 and 120 °C: 1.752 / 0.2383 / 0.9951 / 8,145 s; at 19,000 and 126 °C: 13.45 / 1 / 7.227 / 1,121 s. All the values of the spec's table. With s = 5, 300 NSC lives at 9,000 rpm: first failure at 895 s on average, 159 partial failures, 300 breaks; 2,000 breaking hits: 17.9 % of partial failures (spec: about 19 %), misfires up to 25 % of throttle cut.
- **Slipstream** (`draft <veh>`, rFm of the NSC in `DRAFT`, §4.7): NSC at 50 m/s, 2 / 5 / 10 / 20 / 40 / 60 m: 8.43 / 7.62 / **6.35** / 4.12 / 1.00 / 0 m/s (spec 8.44 / 7.62 / 6.35 / 4.12 / 1.01 / 0); at 30 and 80 m/s, defaults, AE86 and FBMW07: to the hundredth. Offset at 10 m by 0 / 0.5 / 1 / 1.5 / 2 / 3 m: 6.35 / 4.42 / 2.49 / 0.56 / −0.07 / −0.15. Leader pushed at 3 / 5 / 8 m: 5.34 / 3.38 / 1.30 (spec 5.32 / 3.39 / 1.29); FBMW07 (e_L = 80): 0.
- **4WD** (`awd <veh>`, §5.6): Rayzor RC, Δ_centre = 2 rad/s: L = 100 N·m, 25 per wheel. Impreza WRC07: correction 50 N·m per wheel; Δ = 0.5: 370 (92.5), 190 (95), 250 (125); Δ = 2: 460 / 280 / 340; non-reversal at Δ_centre = 0.05: **72.0 N·m**. Release by the handbrake (`Cruiser`, R = 0.5): factor 1 / 0.8 / 0.5 / 0.2 / 0 at 0.2 / 0.3 / 0.375 / 0.45 / 0.5 (the non-reversal then caps L). `tdrive` of the Impreza: no NaN.
- **Boost and ram** (`launch <veh>`, §3.8): FBMW07, `BoostPower` 1.4324·10⁻³ N·m per rad/s; notch 1: × 0.9957, +2.70 N·m at 18,000 rpm, limiter +15 rpm, fuel × 1.005, life × 1.052; notch 9: × 0.9613, +24.30, +135, × 1.045, × 1.468. Ram at 300 km/h: × 1.00167, **+3.75 N·m** (0.39 before), fuel × 1.0021, life × 1.0029.
- **Launch control** (`launch`): FBMW07, ρ₁ 15.943, window 1 / 0.500 / 0.156 / 0 at 7,800 / 9,400 / 10,500 / 11,000 rpm. At a standstill after 2 s: Fz 1,713 N per rear wheel (spec 1,717), r − d 0.320 m, Fmax 3,265 N (spec 4,093 N with Φ = 1: the port's tyres are cold, Φ ≈ 0.8), hence c = 0.814 (spec 0.766; with the spec's Fmax the same formula gives 0.767). `LAUNCHRUN=1`: engine speed held at 8,770 rpm, 1st engaged at the release, start without wheelspin, 117 km/h at 4.8 s.
- **Jacks** (`jacks <veh>`, NSC): origin from 0.128 to 0.204 m, front wheels unloaded; at the release, back to 0.12–0.13 m.
- **Failures of the AIs** (`aifail <veh>`, NSC): `Failure Rate` 2: engine failure at 15,000 s (s = 1), 3,060 s (s = 5); `Failure Rate` 3: none.
- **The AIs' pass**: `hit` (AE86 AI at 25 m/s against a wall): `y 0.065  vy 0.03  … pos -9.65` instead of `y 0.069  vy 0.25 … -9.91` (new reference: plastic impulse, rebound of 2 m/s instead of the spring). `aigrid`: an AI that revs its engine at a standstill does not cut the ground (2 tests then none, no record).
- **Unchanged**: `aicap` AE86 **15.39 / 15.68 / 15.70 m/s²** (without contact, without wake, without failure), `aibrake`, `aistatic`, `aispin` byte for byte.
- **Cost of the AIs' pass, harness** (12 NSC AIs in a pack at 40 m/s, 3 files at 3 m, ticks of 1/40 s with 3 passes, `-O2`, difference with and without the contacts): old contact 23 µs per tick for the 12 cars (16.5 → 39.6 µs), pass at 40 Hz 2.7 µs (16.4 → 19.1) with the track tested at each pass (no waypoint), 2.4 µs with the filter.

**`sim.exe wall`**: `highest origin after the hit 0.064 m, 13 impacts, engine dead 0, final x -238.25 (wall -246.5)` instead of `0.064 m, 283 impacts, … -245.53 (wall -246.5)` (detail in §5): the only cause, the buckle without a second random sign.

**Vita3K** (Brianza_JR, the profile's NSC, 12 AIs, `race drive log track=Brianza_JR laps=2`, 110 s; the VPK of commit `df22740` launched just before to compare; the player stays on the cell: only the AIs' lines and the profile count):
- **Cost** (`prof:` line, in the race): `ai` **0.74 ms per frame** (0.72 to 0.81) instead of **1.20** (1.15 to 1.31); physics of the AIs 0.15 instead of 0.60 ms per frame for 27.6 passes. Column `aic=`: 480 passes per second, the track tested in 0.4 % of them, 4.8 µs per pass on average (2.3 ms per second, 0.04 ms per frame), of which about 2.4 µs for the query of the track's free objects (before the merging of the objects: 2.4 µs per pass). `player` 0.19 instead of 0.22.
- **AIs**: the 12 do their out lap and start lap 1 (11 out of 12 in lap 1 at the end of the 110 s, as with the old VPK); no retirement, no return to the track, no error. Mean wake (`wk=`) up to 10 m/s in the pack, above 1 m/s in 43 % of the lines. 609 contact records in 110 s (contacts between AIs and free objects).
- `fs=18.00`: race of 2 laps at Brianza_JR, s = (53 + 1)/(2 + 1), without a time limit.
- Defect found and fixed during these tests: an AI that revs its engine on its cell (`grid_rev`) received the list of rivals left for the player, where it was itself: the leading car slid by 4 m during the lights (9 records per pass). Rivals and waypoint are now consumed by each call and emptied at the start of each tick.

**Approximated or postponed**:
- Weather (temperatures according to the time of day, rain, humidity, wet factor of Brake Help): done since, see "Phase 4: weather".
- Pit exit held at red (§8.1), radiator cover (`RadiatorCoverInstance`: no `DEBRIS` part carries it in the installed GEN, only the Panoz has a `RADCOVER` instance, without a link to the damage file in the port), `TireCutSharp` (ported on 16 November 2026: a record against a wing or a free part punctures through it), visual effects of the failures (smoke), overheating warning light, damage message of reason 4, sounds of the launch control.
- The AIs' pass: since 16 November 2026, the game's general pass (all the cars advance, then the passes in order), with the other car's share, its mass and its inertia ("Contact between cars (the game's rule)").
- Slipstream: X = the port's CG (z₀ = 0, aero §10.7); mean acceleration of the last call (player) or of the last tick (AI) instead of the instantaneous acceleration; 16 cars at most.
- Jacks: own offset of each jack and mass not identified (uncertainty 9); the port takes the height of the point at the moment they go up (a lift of 0 holds the body where it is); schedule of the inventory, left side first.
- Launch control: command not bound (like the aids, set in the menu on the Vita); hold mode of the port (0 or 1).

**Uncertain**:
- Failures of the AIs: the postponement of the engine and the gearbox (engine speed under half the limiter) and the re-examination of a postponed failure are ported since 15 November 2026 ("AI on ovals"); the axle whose brake is divided by 32 (front if n ≤ 0.6); the suspension takes +5 cm on the corner's spring; gearbox stuck = the AI no longer changes gear.
- Intensities of the effects (clean break): a new draw for each "u" of the spec.
- Smallest positive: `DBL_MIN` instead of the smallest denormal (the Vita may flush them to 0); only the equality test counts.
- Phases 1 and 3 (damage spared for the AIs): the port's formation lap (`g_form`).
- The mean of the samples A and B is not turned into local axes for the AI: it is taken from the world velocity, then the drag and the downforce of the port's AI model apply to this relative velocity.

#### Phase 4: weather (13 November 2026, `spec_annexes_physique.md` §1 point 1, §6, §8.5)

The point that changes the game most in the dry: with the option `Weather` = 0 ("Sunny", that of the PLR `xfg`), the game does not open the GDB's `Weather` block; the air follows the time of day and the track follows the air, the sun and the number of cars. At Brianza_JR, race at 14:00: air 26.9 °C, track 25.8 °C at the start then towards 33.8 °C. The port took 20 °C and 21.5 °C (or the first `AmbientTemp` / `TrackTemp` of the GDB, that of practice 1 at Orchard Lake).

**Ported** (`weather.c` / `weather.h` new; `physics.c`, `race.c`, `track.c`):
- **Weather module** (§6.1–§6.4, `weather.c`, pure: neither files nor options; `race.c` gives it a `WeatherSetup` at each restart of a session and one frame per frame):
  - state: clouds, rain h, wetness on the racing line w_on and off the line w_off, air, track, conditions, lateral table (16 values);
  - **restart** (`weather_restart`, at the start of each session, before setting down the car): modes 0 to 3, one stage at time 0, conditions c₀ = 0.30 / 0.65 / 0.82 / 0.94, clouds and rain by c₀, w_on = w_off = h, air = track = 20 °C; mode 5, the session's `Weather` block (with the fallbacks of `spec_circuits` 2.3); then, for all, 30 updates of 10 s from the start time − 300 s to − 10 s, one car;
  - **update at 1 Hz** (`weather_frame`): countdown of one second by the duration of the frames, dt_m = scale × the elapsed time, t = session time × scale, H = (start + t) modulo 24 h; air = a + b·(−cos(Ω(H − 4,500))) (modes 0 to 3: (20.5; 6.5), (17.5; 5.5), (15; 5), (13.5; 4.5)) or interpolated between the stages (mode 5); clouds and rain by c; w_on rises to h, otherwise dries by dt_m·(1 + N + 0.1·max(T_track; 0))/86,400 (off the line without N), never under h; lateral table; track towards air + 1.5 − 3·½(w_on + w_off) + 6·(1 − c)·σ(H) + 0.1·N, σ = ½[1 − cos(Ω(H − 8,100))], at 0.002·dt_m per second (equal to the target beyond 500 s);
  - **start time** (`race_weather.c`: `session_start_time`): `Practice1StartingTime`, `QualifyingStartingTime`, `WarmupStartingTime` or `RaceStartingTime` of the PLR (that of the mode, the season's in a championship) when it is 0 to 1,439 min, otherwise `<Session>Start` of the GDB (h:m[:s]), otherwise 9:00;
  - **scale** (`weather_session_restart`): `TimeScaledWeather` = 1 and race: `RaceTimeScale` (s of §2.3 with −1); otherwise 1; bounded to [0; 60], truncated to the quarter (⌊4σ⌋/4, `spec_meteo` §2.1). `xfg`: ×5 in the race;
  - N = the vehicles of the session: the player and the AIs (`1 + ai_count()`).
- **A single clock of the time of day** (`spec_meteo` §2.1, §2.6). The sky, the light and the fog, and the day and night of the VisGroups (`track.c`: `tod_update` → `track_set_time`, **at each frame** like the game, the GDB's values read once per track), and the clock of page 6 of the HUD read `weather_day_hours` / `weather_day_seconds`: same start, same scale as the temperature. **A single date** (`track_day_of_year`: `RaceDate`, 21 March without): the second sun computation of `race.c` (`daylight_update`, which took 21 June by default) is removed. Before, each took `<Session>Start` of the GDB + the session clock, without the PLR or the scale, once per second. A replay (instant or file) shows the time of its instant (`weather_view_time(replay_time())`); the weather itself does not advance during a replay (the session is stopped).
- **The GDB's `Weather` block** (§6.7, `track_gdb.c`: `weather_key`, `track_weather_block`, which replaces `track_weather`): `Conditions` (`Best` 0.03 … `Monsoon` 0.97, or a percentage), `TrackWetness`, `OnPathWetness`, `OffPathWetness` (`Dry` 0 … `Monsoon` 1, or a percentage; w_off raised to w_on), `AmbientTemp` (20 without), `TrackTemp` (air + 1.5 without), stages `Minute = m` (60·m s) and `Lap = n` (n × 92 s), each with its `Conditions` and `AmbientTemp`, within its braces or up to the next stage. Read only in mode 5 (and 4).
- **Physics** (§6.5, §6.6, §6.9; `physics.c`):
  - `phys_set_weather` (`PhysWeather`: air, track, h, w_on, w_off, table) at each frame (`race_weather.c`: `weather_step`, just after the session clock, before the AIs' step and the player's next step; also before each placement). `g_ambient_air` = air and `g_track_temp_off` = track − air: the player's engines, brakes and tyres, the AIs' engines. `phys_set_ambient` and the reading of `AmbientTemp` / `TrackTemp` in `phys_set_track` are removed;
  - **wetness of each wheel** (`wheel_wetness`, at the start of each evaluation `mb_eval`): w_on for the four if w_on = w_off; otherwise, at the waypoint nearest to the CG (third cache of `line_near`, redone beyond 0.25 m), d_i = |perp·(P_i − wp_pos) − λ_m| from the centre of the wheel body to the AIW's **wet line** (λ_m = `wp_path[1]`, waypoint + 0x3C: correction of `spec_meteo` §13 to the annexes, which said the dry line; 0 in all the installed AIW, hence wp_pos; `TrackPoint.wet`, `PhysWaypoint.wet` of the aids' `PhysLine`), then the table (16 values every 0.25 m, interpolated, constant after 3.75 m);
  - the tyre (`tyre_eval`): μ = p·(Dry − w·(Dry − Wet)) per axis; the ground (`ground_grip`): `DRY` − w·(`DRY` − `WET`) of the material; the constants `WETNESS` and `RAIN` have disappeared;
  - **tyre thermals** (`tyre_after`): conduction and convection × (1 + h + w);
  - **Brake Help** (§6.6, §8.5, `brake_help`): w̄ = ½(w_on + w_off); if w̄ > 0, k = 1 + w̄·(ρ − 1), and if k > 0, V_ref × ½(k + √k). ρ set at fitting (`wet_ratio_set`, called by `tyre_fresh`).
- **AI** (§6.6): `wet` = w_on in the grip factor `ai_gf` (`phys_ai_second`): `AIDryGrip` → `AIWetGrip` of the GDB. Nothing else of the AI has changed (rain tyres, wet line, speeds: spec to come).
- **API for the rendering of the rain** (`weather.h`): `weather_state`, `weather_clouds`, `weather_rain`, `weather_wet_on`, `weather_wet_off`, `weather_air`, `weather_track`, `weather_wet_at(d)`, `weather_day_hours`.
- **Journal**: column `wx=HH:MM/xscale/air/track/rain/w_on/w_off/clouds` of the `Y=` line; section `weather` of the `prof:` line (update and copy to the physics); autotest word `weather=N` (option `Weather` of the test).

**Chosen differences** (documented, no tuning by eye):
- Start time: the replacement by the PLR's `…StartingTime` is not followed in the exe (§6.4, uncertainty 8); the port takes it (0 to 1,439 min). The random starts (−2, −3) take the GDB's key: their law is not read.
- ~~Modes 4 and 5 without a block: "Sunny"; sub-blocks of the same name not ported; lap of a `Lap` stage: 92 s; without `Conditions`: 0~~: taken up again from the exe on 16 November 2026 ("Weather outside rendering: what remains": constant air at 20 °C without a block, choice by the block's share, reference lap, 0.30).
- Countdown of the update: 1 s at the restart.
- Point of the nearest waypoint for the wetness: the CG, like the aids (the spec says "of the vehicle"); without an AIW line: w_off for the four wheels.
- ρ of Brake Help (the game's formula not understood, uncertainty 13): the port's reading, the largest of the four wheel records of the fitted compounds of `WetLatLong` / `DryLatLong`, lateral and longitudinal averaged.
- The sky without a `<Session>Start` key: 9:00 (the game's default) instead of the colours of the SCN.
- Not ported, without a physical effect: the simulation of 2 hours of rain (visual events), the "wet track" flag, the condition "session loaded, not a network client" (always true in the port).

**Check** (harness, mode `weather [veh]`, all the values of §6.10 found):
- Mode 0, 14:00 (`RaceStart = 14:00` → 50,400 s; PLR 840 min → 50,400 s): air **26.88 °C**, track at the start **25.76 °C**, target 32.57 + 0.1·N (**33.77 °C** with 12 cars).
- Scale 1, 12 cars: track 27.47 / 28.81 / 30.69 / 31.34 °C at 2 / 4 / 8 / 10 min, air 26.81 °C at 10 min. Scale 5: 31.35 / 33.46 / 33.40 °C at 2 / 8 / 10 min, air 26.45 °C at 14:50. Air at 9:00 and 11:00: 23.37 and 25.90 °C.
- Modes 1 to 3: c 0.65 (clouds 1, rain 0), 0.82 (rain **0.40**), 0.94 (rain **0.80**), w_on = w_off = h permanently.
- Drying: 12 cars, track at 30 °C: −0.666 / h on the racing line, −0.166 / h off the line; 1 car, 20 °C: −0.167 and −0.125.
- Lateral table (w_on 0.2, w_off 0.6): 0.220 on the line, 0.200 at 0.75 m, 0.300 at 1.75 m, 0.400 at 2.25 m, 0.600 beyond 3.75 m, in `weather.c` as in the physics; Hammer set at 0 / 0.5 / 1 / 2 m from the line: left wheels 0.200 / 0.223 / 0.298 / 0.497, right 0.200 / 0.212 / 0.212 / 0.226; with a wet line 1 m to the right of wp_pos, the car set on it sees 0.200 on its four wheels, and set on wp_pos what it saw 1 m to the side (the reference is indeed the wet line).
- Wet grip (road `DRY` 1.00 `WET` 0.80, tyre 1.37 / 1.05): × 0.895 / 0.834 / 0.795 / 0.683 at w = 0.25 / 0.40 / 0.50 / 0.80 (μ_s 0.950 … 0.840, tyre 1.290 … 1.114).
- Brake Help: ρ = 0.7664; V_ref 30 m/s → 27.88 m/s at w̄ = 0.4 (× 0.9294), 24.63 at 1.
- Thermals: front tyre at 2,500 N and 30 m/s for 1,500 s, dry 33.8 °C, rain 0.4 and wetness 0.4: 28.0 °C.
- Mode 5 with Orchard Lake's `Race` block (`Nice`, `Dry`, 28, 32): air 28, track 32 → 32.82 °C at the start.
- **Non-regression**: `sim.exe wall` identical, `highest origin after the hit 0.182 m, 7 impacts, engine dead 0, final x -221.33 (wall -251.3)` (complete output identical byte for byte); `aicap` AE86 15.39 / 15.68 / 15.70 m/s², `aibrake`, `aistatic`, `aispin`, `hit`, `tyre` (Hammer) and `aids bh` identical.

**Cost** (harness, PC, `-O1`): `weather_frame` 0.002 µs per frame (one update per second); the wetness of the wheels 0.008 µs per evaluation when w_on ≠ w_off (0.002 otherwise), 12 evaluations per call of 1/60 s, that is about 0.1 µs per frame; a complete step of the player (134 to 140 µs) does not change beyond the noise of the measurement (± 3 µs).

**Vita3K** (Brianza_JR, the profile's NSC, 12 AIs, `race drive log track=Brianza_JR laps=2`, VPK of commit `c638d86`, race at 14:00, scale ×5, 13 vehicles):
- The player's `Weather` option (`QUICK Weather="1"`, "Overcast", in `rfvita_options.ini`): air 22.90 °C, track 23.00 °C at the start (the harness's values to the hundredth), clouds 1, dry; track 26.6 °C at 14:11 (2 min 12 s of session).
- `weather=0` ("Sunny"): air **26.88 °C**, track **25.76 °C** at the start, the values of §6.10.
- `weather=2` ("Raining"): air 19.90 °C, track 20.63 °C then 22.02 °C at 14:10, rain 0.40, w_on = w_off = 0.40; the 12 AIs do their lap 1 and begin lap 2, no retirement, no NaN.
- **Cost** (`prof:` line): `weather` 0.001 to 0.002 ms per frame (0.005 on the first line, with the loading); `player` 0.35 to 0.48 ms and `ai` 0.68 to 0.90 ms, as before; 60 frames/s outside the first seconds.
- After the corrections of `spec_meteo` (wet line, sky and day / night at each frame, a single date; commit `ac2889d`), `weather=0`: 26.88 / 25.76 °C at the start, air 26.80 °C and track 31.82 °C at 14:11; the 12 AIs in lap 2, no retirement, no NaN; `update` 1.42 ms per frame on average (1.32 to 1.35 before these corrections: within the noise), `weather` 0.001 ms.
- During the second test, the window received menu commands (exit from the race, then series changed to SR Grand Prix): the profile was put back on the NSCRS series (`rfvita.ini`, `Game Description="NSCRS06.rfm"`) before the third test.

**What remains**:
- Done since, in "Weather outside the physics" below: the AI's dry → wet tyre grip, its rain tyres, its wet line, the rendering of the rain, the file `weather.txt` (mode 4), the game's sun and sky.
- ~~Random starts (−2, −3), sub-blocks of the same name of the `Weather` block, estimate of the lap of the `Lap` stages~~ (closed: "Weather outside rendering: what remains"), formula of ρ (uncertainty 13).
- Shadows tied to the sun (`ShadowMinSunAngle`): no shadows in the port.
- Console: check the cost (expected negligible) and the conditions screen against the game (uncertainty 7: at 14:00, about 27 °C of air and a track of 26 to 34 °C).

#### Weather outside the physics (13 November 2026, `spec_meteo.md` §2 to §8, §9, §12; `spec_ia_pneus.md` §3.4; `spec_stands.md` §3.3)

Everything the weather changes outside the car's physics. **In 1.255 the rain darkens neither the sky nor the light** (§0, §3.1): the port does not invent it. At Brianza_JR, which no TDF declares rainy, the rain changes only the fog on the screen.

**Ported** (`weather.c`, `track.c`, `particles.c` and `weather_fx.c` new, `ai.c`, `physics.c`, `race.c`, `garage.c`, `apps.c`, `sound.c`, `spin.c`, `rfm.c`):
- **Fog according to the weather** (§3.4, `track_tod.c`: `fog_weather`, at each session frame with the time of day). Three states of planes (start, end, density): dry = `FogIn`, `FogOut`, `FogDensity` of the SCN; intermediate = `IntermediateFogPlanes` and `FogDensity[0]` of the AIW (defaults 175; 675; dry + (0.01 − dry)·L); deluge = `RainyFogPlanes` and `FogDensity[1]` (defaults 0; 150; 0.01); L = `IntermediateFogLevel` bounded to [0.01; 0.99] (0.125). Index x = bound[0; 1](0.45·w̄ + 0.475·h + 0.075·n̄): dry → intermediate with τ = x/L under L, intermediate → deluge with τ = (x − L)/(1 − L) above. The mode (linear, EXP, EXP2) and the colour stay those of the scene and the time of day; the programs and the fixed pipeline read the same planes.
- **The rain's visibility** (`~Rain Visibility`, the port's choice, 25 November 2026; `track_tod.c` `fog_weather`, `tod_apply`). The game's deluge planes (Brianza's AIW: `RainyFogPlanes=(0.0,150.0)`), with the dynamic sky's halving under the rain on top, gave about 10 m / 110 m in a hard rain (h 0.9, 39 mm/h): far shorter than a driver sees in such a rain, as the user observed. With the choice on, the far plane is no nearer than the visibility of the rain falling, from its rate R (`water_rain_mmh`): V = 11.6 R^-0.63 km (1.15 km at 39 mm/h, 5.8 km at 3 mm/h); no farther than the dry day's `FogOut`; the near plane and the density follow in the same ratio; the sky no longer halves the planes. Without rain the fog goes back to the dry day's. Only the drawing reads it: the simulation reads no fog (no reader in `physics.c`, `ai.c`, `weather.c` or `race.c`'s steps), and a rainy run's `sim` lines are the same with the choice at 0 and 1 (below). **The law's source** (checked 26 November 2026): Atlas (1953, "Optical extinction by rainfall", J. Meteor. 10, 486-488) gives the observed visibility in a (Bergeron-type) rain as V = 11.6 R^-0.63 km, his visibility read at the contrast of 0.055 an observer loses a dark object at (the US's threshold; the WMO's meteorological optical range takes 0.05): its extinction is -ln 0.055 / V = 2.90 / V = 0.25 R^0.63 per km, the port's first σ. The first law took that extinction to Koschmieder's 2 % (3.912 / σ = 15.6 R^-0.63 km): the same rain's visibility a third farther than its observers report. The drawn fog is linear (an object keeps 5.5 % of its contrast at 94.5 % of the way from the near plane to the far one): with the far plane at Atlas's V, what the drawing shows ends where an observer's sight does. The beams' mist (`track_fog_mist`, ~Beam In Air) reads a linear fog's end as Koschmieder's 2 % (3.912 / end): while the rain's plane is the far one it takes the rain's own extinction (2.90 / V) instead, as before the check. Brianza_JR's hard rain (h 0.9, 39 mm/h): 1.15 km against 1.56 km before; the dry day's `FogOut` caps it below about 2.6 mm/h.
- **Smoothed clouds** n̄ (§3.2, `weather_frame`): at each frame, as long as the countdown of the update runs, n̄ ← r·n + (1 − r)·n̄ with r = |dt|/(|dt| + countdown) (it reaches n linearly from one update to the next); n̄ = n at the restart.
- **Cloud layers** (§3.3): the batches of the instances `CLOUDSNY…` (fine weather: alpha 254·min(1; 2(1 − n̄))/255, hidden at 0) and `CLOUDRNY…` (rain: alpha n̄) are apart and tinted by this alpha; the instance `CLOUDY` is hidden in a session. No installed scene has any.
- **The game's sun** (§2.2, `track_set_time`, at each frame): fraction of the year f = (day + month offset)/365.25 of `RaceDate` (21 March without, 0.22 unreadable), δ = 0.41015238·cos(2π(f − 0.47)), axes U, E, N by `Latitude` and `NorthDirection`, P = sin δ·U + cos δ·(E sin ωH + N cos ωH); the directional light comes from (P_x; −|s|; P_z) instead of the SCN's fixed direction. Brightness = ‖directional colour‖ (√3 in full white) for the AIs' headlights.
- **Sky pictures** (§2.4): cell k of the animated sequence of the material `SKY` (night 6; morning 6 → 0 → 0 fade; day 3; evening 3 fade → 5 → 5 fade) and fade f of the second stage. Brianza: `SKY04`, `SKY00`, `SKY01`, then `SKY03` at dusk; `SKY02` is never shown, as in the game.
- **Particles** (§4, `particles.c`). The `Reaction=` lines of the TDF's `[LOOSE]` and `[FEEDBACK]` blocks are read with their keys (`Tex`, `Max` or `NumWaypoints`, `Scale`, `Growth`, `GrowthVel`, `Power`, `RampSpeed`, `OffsetVel`, `Duration`, `ASDEnvelope`, `Particle`, `Shader`, `SrcBlend`, `DestBlend`, `Color`) into a structure `PartReaction`; everything comes from there (no track name in the code), and `particles_add` / `particles_spray` accept a reaction coming from elsewhere. Pool = `Max` × factor `Special FX` (0; 0.216; 0.36; 0.6; 1), allocated at loading; a single pass at the end of the scene: one vertex buffer for all the particles (24 bytes per vertex, colour in bytes), one draw call per reaction, no allocation per frame, without depth writing, the TDF's blending; in the mirror with `Rearview Particles`.
  - **Drops** (`Reaction=rain`, Lienz only): tables drawn at loading (subtype and alpha 214 + 40ν per place, 128 offsets in a disc of 20 m, axis and fall −24 − 3u m/s per subtype); at each frame round(dt·`Max`·F·√h·2.5263) drops born 8 m above the camera advanced by 0.25 s of its velocity and offset by (2ν; 0; 2ν), life 0.39583 s, alpha round(A·0.8·√h); quad per subtype: trail T = (velocity of the drop − velocity of the camera)/32, width (T × a) brought to ½·`Scale`[y].
  - **Sprays** (`Reaction=spray` of a block, no installed track): at each frame and for each car (after the cars' step), if W > 0, a wheel on the ground and the surface under the centre has a spray: one particle, alpha (190 + 64u)·W (× ‖v‖/`RampSpeed` under `RampSpeed`), start at the ground + (0.25ν; 0; 0.25ν) + `OffsetVel` in the direction of the velocity, own velocity 0.1·v, ASD envelope (× (1 + 0.2ν) each) read at the time g·age, size `Scale` + (`Growth` + `GrowthVel`·‖v‖)·(age/duration)^`Power`. W = w_on, or the lateral table at the distance from the centre to the wet line of the nearest waypoint. Nothing is computed when no block has a spray; the cost per car is a test.
  - **Wet band** (`Reaction=wetgroove`, Lienz): one quad per waypoint towards the next, centred on the wet line (wp_pos + `wp_path[1]`·wp_perp), `GrooveWidthWet` wide (4 m), each edge trimmed by 0.25 m as long as it has no ground; fixed vertex buffer built at loading; alpha 254·bound(4·(w_off − w_on)), recomputed when it moves by more than 0.003; drawn after the opaque track, before the cars.
- **Rain light** (§4.5, `weather_fx.c`): threshold 0.01 + 0.14u and period 0.67·(1 + ν/32) per car at the start of the session; picture 1 of `RAINLIGHT` if w̄ > threshold and (t mod period) < 0.335 s, for the player and the AIs (`spin_set_ghost_lights`). The blinking at the process's clock and the single period of `spin.c` are removed.
- **The AIs' headlights** (§6.4): on if brightness < L and `HeadlightsRequired`, or w̄ > r; off if brightness > L + 0.03 and w̄ = 0, L = 0.94 − 0.9r (the glow meshes and picture 1 of the AIs' rear lights).
- **Wet sounds** (§5.1): when w_on moves by more than 0.01, beyond 0.03 the dry rolling and skid sounds (17, 34) become wet (18, 35): the road, and the skid of the kerb (`sound_set_wet`); the friction (scrub) does not change.
- **Storms** (§5.2, `weather.c`: `storms_prepare`): at the restart, 720 updates of 10 s on a copy of the weather, threshold 0.375 + 0.125ν, cursor by steps of 2 + 2u s, storms with the probability 0.12 − 0.06X, intensity min(1; 0.8 + 50ρ − 0.3X − 0.35u), lightning and thunder according to `Lightning Probability` and `Thunder Probability` of the PLR. The events all go through **a single entry point**, `wfx_storm(kind, intensity, file)`: the lightning has no effect (as in 1.255); the thunder plays `Ambient\thunder_1…3.wav` if it exists, otherwise nothing, without a message.
- **AI** (§6):
  - tyre grip of the AI from D to H by w_on (`spec_ia_pneus` §3.4: D and H = `AIGripMult` × mean of `DryLatLong` and `WetLatLong`), in the 1 Hz factor `ai_gf` next to `AIDryGrip` → `AIWetGrip`;
  - compound at the preparation of the session (`plan_session` → `phys_ai_session_tyres`): category wanted "Wet Compound" if w_on ≥ 0.25, otherwise "Dry"; the last compound of that exact name (ignoring case), otherwise compound 0, on both axles, four new tyres; nothing at the pit stop (the port's choice `~AI Weather Tyre Stops` changes them at a stop: "AI: rain tyres at a stop (the port's choice ~AI Weather Tyre Stops)");
  - wet line (`wet_line_start`, `wet_line_step`): λ = dry + w̄·(wet − dry) for the whole layout at the start of the session (before the geometry and the speed profiles), then, if k = 1 − w̄ moves by more than 0.05, four passes of 20 waypoints per frame (latitudes, geometry, free routes, then one speed profile per vehicle and per frame). Every reading of the line by the AI goes through `wp_line` → `track_line_at`: line point at λ, inner and outer lines not locked redone from λ, locked ones kept; the margins are counted from λ.
- **Player** (§7):
  - pit menu: a compound `WetWeather=1` of the TBC is offered only on a test day, in the warm-up and the race, or when the track has been wet in the session (`weather_track_wetted`: w_off > 0 at the start or at an update);
  - `ParcFerme` 2 lifted for the event as soon as an update sees w_off > 0 in qualifying or later (`weather_parc_lifted`, cleared at the first session of the event);
  - monitor: `APP_TEXTVALUE_WEATHERAMBIENTTEMP` and `…TRACKTEMP` ("%d C." rounded, "F." in imperial, "(Wet)" if w̄ > 0.05), `…CURRENT` and `…PROJECTED` (`Sunny`, `Overcast`, `Raining`, `Monsoon` by class of conditions: < 0.6165, < 0.70, < 0.88; projected: (min + max)/2 of the conditions of the 90 min of weather to come in the race, 50 otherwise, + 0.05ν drawn per session).
- **Mode 4** (§8, `weather_random_text`, `wfx_mode4_prepare`): at the loading of the track, if `Weather` = 4: chronology of 6 days (damped random walks of the conditions and the temperature, `Average Day Temp` and `Average Rain` of the GDB), state of each session by a simulation from 10 s to 10 s up to its start (day `<Session>Day` and time `<Session>Start` of the GDB, then of the rFm's `DefaultScoring`; test day and race: `RaceStartingTime` of the PLR if it is ≥ 0), then the following stages as `Minute` sub-blocks (1,500 min on a test day and in the race, 180 otherwise). **The file is `<LogDir>weather.txt`** (the game: `UserData\Log\weather.txt`, the folder of `trace.txt`; corrected on 16 November 2026), in the port's copy of `UserData`, never in the game's, then read again as a `Weather` block at each session.
- **The port's dry line and the sun's drying** (26 November 2026, port choices, not the game's): with `~Dry Line` the track's wetness is kept per cell of `~Standing Water`'s map (the game's two wetnesses laid on the cells at a restart, the rain and the drying off the path the game's, the tyres drying the cells they roll over), read by the wheels in place of the lateral table, by the AI and by the wet look; with `~Sun Drying` a temperature per cell and the sun's light drying where it shines. The game's w_on, w_off and lateral table still run for everything else. "A dry line drawn by the cars, and the sun drying the track (port choices)".
- **Keys read without effect in 1.255**: `IntermediateFogColor`, `RainyFogColor`, `RainyDarkness` of the AIW; the lightning of the storms; the second "cloudy" triplet of the GDB's `…RGB` (read as it is: the first). Stored then never read by the exe (`spec_meteo` §3.1): nothing to port up to the rendering (checked with the work item of the sky, "Sky, clouds and fog").

**Chosen differences** (documented, no tuning by eye):
- Emission of the drops: `Max` × F (the pool) × F × √h, as the spec's check values give it (191·√h live drops at Lienz in `Special FX` 1); at `Special FX` 4 the two readings are equal.
- ~~Table of the 32 factors g of the sprays reduced to six values; sprays at each frame; AIs taken with wheels on the ground; normal ν~~: corrected on 14 November ("Special effects": table of 32, 40 Hz, contact of the AI's wheels, uniform ν). Shape of a spray: a quad facing the camera (the game's shape is not read).
- Wet band: the factor `Special FX` does not reduce the number of quads (one per waypoint, like the game); since 14 November at `Overlay Height` + `GrooveHeightOffset` with the bias `Overlay Z Bias`, in the bucket of the transparents, and only with the option `Groove`; texture coordinates u across, v from 0 to 1 per segment; trimming of 0.125 m per side on the HAT ground.
- Shading of the effects (uncertainty 11): without `NoShade` in `Shader`, the colour is multiplied by ambient + sun × sun height (a face turned upwards); with `NoShade`, without light. The scene's fog applies.
- Threshold r of the AIs' headlights: 0 (no writer of +0x1754 in the exe, the vehicles' array reset to zero; high certainty since 16 November 2026), hence L = 0.94: on as soon as w̄ > 0 or at night on a `HeadlightsRequired` track. The rule "forced off" (+0x3178, +0x1796) is ported: engine stopped at its place, or driver absent.
- Threshold and period of the rain light: drawn at each start of a session (the game draws the threshold at each repair and the period at the loading of the car).
- The AI's compound in the dry: the complete rule of `spec_stands` §3.3 (the last "Dry", otherwise compound 0) replaces the HDV's default compound; for the NSC it is the same (`Dry`, index 0).
- Line: the game's third pass (`sub_432BC0`) is not described; the port redoes its free routes then, one vehicle per frame, its speed profile from its tables. The player's Brake Help profile keeps the line of its last build.
- Wet sounds: applied at the level of the sounds (`sound_set_wet`) rather than by changing the TDF's blocks; the materials without a block (the port's road) switch too.
- Storms: the threshold θ and the draws are those of the port's sequence (the game's common tables cannot be reproduced without redoing each of the game's draws in its order, "Weather outside rendering: what remains"); the missing thunder files leave only a counter in the journal.
- Mode 4: independent draws ν₀ for each starting value (the spec writes ν₀ everywhere); previous c of the first stage = its own; seed = the process's clock; 320 stages at most per session (`WEATHER_STEPS`), the following ones are read then ignored.
- ~~Cloud layers: `Cloud Scroll` (scrolling), `Cloud Blend` = 1 (front per vertex), the textures `WCCLOUDS` / `WCCLOUDR` and the following of the camera in height are not ported (no content).~~: ported on 16 November 2026 ("Sky, clouds and fog (the game's rule)").
- The autotest word `weather=9` (test only) freezes a drying track (no rain, w_on 0.05, w_off 0.40): no installed GDB gives one.

**Check** (PC, local `wxtest`, the laws of `weather.c` and `track.c` copied):
- Brianza_JR at 14:00, scale 5: fog Sunny 100 / 4,000 / 0.200; Overcast 145 / 2,005 / 0.1858; Raining 111.0 / 483.0 / 0.1155; Monsoon 37.0 / 261.0 / 0.0452 (spec: 260.9 / 0.0451): **the values of §3.7**.
- Sun of Brianza (f = 0.6920, δ = 4.11°): 31.9 / 44.6 / 39.4 / 22.9 / 13.1 / 3.0 / −6.9 / −20.9° at 9:00, 11:00, 14:00, 16:00, 17:00, 18:00, 19:00, 20:30; at scale 5 from 14:00, passages of d, c, 0, b, a at 20.7 / 38.0 / 51.6 / 52.8 / 77.5 min: **the values of §11**. Light at 14:00: (0.267; −0.635; 0.725), on the same side as the SCN's fixed direction (0.5; −0.9; 0.5).
- Drops at steady state (Lienz, `Max` 4,096): `Special FX` 4: 2,589 / 3,657 / 4,085 at h = 0.4 / 0.8 / 1 (spec 2,590 / 3,664 / 4,096), mean alpha 108 / 153 / 171; `Special FX` 1: 119 and 171 live at h = 0.4 and 0.8 (spec 121, 171).
- Storms: Monsoon, one storm every 25 s on average (293 lightnings and 293 thunders over 2 hours); Raining according to the draw of θ.
- Mode 4: file of 32 KB (PC) to 83 KB (Lienz), 8 sessions, read back identical (local `m4test`: start of the race 21.66 °C, dry, 320 stages). A reading error beyond 320 stages, which overwrote the session's start with the values of the following stages (air 29.3 °C instead of 21.7 in the first Vita3K test), has been fixed.
- `sim.exe wall`: `highest origin after the hit 0.182 m, 7 impacts, engine dead 0, final x -221.33 (wall -251.3)`, unchanged; `sim.exe weather` unchanged.

**Vita3K** (NSC by the word `rfm=NSCRS06.rfm`, 12 AIs, race of 2 laps at 14:00, scale 5; the profile is not touched):
- Brianza_JR `weather=2`: fog 111.0 / 483.0 / 0.1154; particles 0, pools 0 (34 reactions read, no rain, spray or band); monitor air "20 C.", track "21 C. (Wet)", current and projected `Raining`; wet sounds; 586 storm events, thunder absent (counted, nothing played); AI: k 0.600, waypoint 0 dry −3.9895 → line −2.3937 m (the port smooths the dry line by 5 mm; −3.9945 → −2.397 in the spec), compounds 0 (`Dry`) for the 12.
- Lienz_GP `weather=3`: fog 37.0 / 261.0 / 0.0082 (densities of Lienz's AIW: 0.00125; 0.01); **3,696 live drops**; wet band 1,564 quads built (invisible: w_on = w_off); drops visible as streaks in the view and the mirrors; AI k 0.200.
- Lienz_GP `weather=9` (drying track): full wet band on the wet line (wp_pos), in the view and the mirror; fog 160.8 / 1,306.8; wet sounds; headlights of the 12 AIs on; AI k 0.775.
- Lienz_GP `weather=4`: `ux0:data/rfvita/weather/Lienz_GPweather.txt` written (83 KB) and read back; a dry draw that day.

**Cost** (Vita3K, `prof:` line; the times of Vita3K are not those of the console):
- Brianza_JR in the rain: `weather` 0.002, `wfx` 0.001 to 0.002, `particles` 0.003 to 0.005 ms per frame (no pool), `ai line` 0 (no recomputation); 58 to 60 frames/s, `update` 1.0 to 1.5 ms.
- Lienz_GP in a monsoon (`Special FX` 4, 3,700 drops, 12 AIs): **`particles` 0.061 to 0.065 ms** (emission, fall, 14,800 vertices written), **drawing 0.07 to 0.15 ms** of processor for the two views (0.31 on the first line); 60 frames/s, `update` 1.2 to 1.6 ms, `swap` 10.5 to 11.1 ms. The cost of the particles does not depend on the number of AIs: their pool is fixed and the sprays cost only a test per car without a `spray` reaction.
- Wet band (1,564 quads, fixed buffer): 0.02 ms of processor per frame.

**What remains**:
- Console: GPU cost of the drops (≈ 1.3 screens of blended pixels at `Special FX` 4 according to the spec; propose FX 3 on the Vita if needed, telling the player), look of the wet band and the drops against the game (direction of the textures, shading), the rain light (no installed car of the NSC series has a `RAINLIGHT`: seen only through the journal).
- Sprays: shape of the particles. Done on 14 November ("Special effects"): table of the 32 factors g, marks in the wet, smoke and dust with the cut in the wet.
- Clouds: scrolling, `Cloud Blend`, textures `WCCLOUD…`, day factor J; shadows; materials `NIGHT_` and lamps `NIGHTLIGHT…`.
- ~~Threshold r of the AIs' headlights and rule "forced off"~~ (closed on 16 November 2026, "Weather outside rendering: what remains"). Wipers ported on 16 November (no installed content). The dry rubber (`groove`) is ported on 14 November.

#### Inventory of the installed cars (13 November 2026, `spec_multicorps.md` §3, `spec_shared.md` §1)

The player drives the game's multibody model; a car that the reading cannot assemble is refused (`physics: PM not supported by the multibody model`). Starting point: the GTONE of RALLYWORLD4.0 (`ROC2/GTONE/Teams/GTONE_01.veh`) was refused whereas the game drives it.

**Tool**: mode `inv [folder]` of the harness (see §5, "PC physics harness"). Each installed VEH is read like the player's car on arriving at a track: HDV and upgrade lines, engine, gearbox, TBC, PM, multibody, settings and garage object (`garage_arrive`), then set on the harness's flat ground and left 3 s at rest, brakes on. One line per VEH: `OK`, `FALLBACK` (read, with a note), `REFUSED`, `NAN`, `UNSTABLE` (speed > 0.05 m/s, more than 2 mm of height over the last second, or body tilted), shape of the multibody (bodies, joints, rows, non-zeros, fill-in, unrolled solver, vector form), rest and notes; then the counts by cause, by mod and by cause and mod. The notes come from `phys_load_notes()` (physics.c), written at reading only: file named by the HDV not found (engine, gearbox, TBC, PM, damage), the port's default compound, key without a default in the game (`the port's fallback`), wheel absent from the 3D model (on the Vita only: the harness lends its wheels), and the game's messages on the PM ("only support independent 5-link front suspensions", "Vehicle has zero or negative inertia in at least one direction"), steering bar absent. A refusal of the multibody now gives its cause in the status (body absent, joint to an unknown body, body mass, more than 16 bodies or 48 joints, wheel without a ball joint and hinge, system too large). On the Vita, the line `physics, reading notes: …` follows the race's status line in `log.txt` when there is a note.

**Before** (1ada449): 2,584 VEH, of which 2,204 from RALLYWORLD4.0 (115 PM in all): **2,561 OK, 4 fallbacks, 19 refused**, no NaN, no unstable car.

| Cause | VEH | Cars | Outcome |
|---|---|---|---|
| `PhysicalModelFile` without an extension (`PhysicalModelFile=GTONE`) | 6 refused | ROC2: GTONE (1), AUDIR18 (4), SPEED8 (1) | **fixed**: the PM receives `.pm` when the HDV gives none, the rule of the HDV's other files ("Physics files") |
| Engine, gearbox, TBC and PM named `radsr3_*`, which are in the folder of another car (`Hillclimb/RadSR3`) | 9 refused | ROC/LADAREVO (its own `LADAREVO_*` are named nowhere) | **ruled out at the scan by the game** (`spec_shared` §1.1.8; port: "Catalogue") |
| TBC `R5GTT_TIRE.tbc` in the neighbouring folder `GrA7/R5GTT` | 4 as fallbacks (the port's default compound) | GrA7/MeganeRS | **ruled out at the scan by the game** (the TBC must be findable going up) |
| VEH without `HDVehicle`: empty file (0 bytes) or reduced to its header of comments (853 bytes) | 3 refused | S2000/MINIS2000_01; GrB/Lancia037 L037_01, L037_02 | **refused by the game too**: `spec_shared.md` §1, "if an important reference is missing (HDV…), the vehicle is not used" |
| `HDVehicle=FISICALeonGRN.hdv`, stored in the neighbouring folder `R4/LeonGRN` | 1 refused | R4/leona7/LeonGR_07 | **refused by the game too**: `spec_shared.md` §1, the name is looked for in the VEH's folder then going up to `VehiclesDir`, "nothing else" |

**Reading of the PM**: the 115 installed PM are read without a difference (check script outside the repository): sections `[BODY]`, `[BAR]`, `[JOINT&HINGE]`, one `[JOINT]` (Rhez 2005), `name=` optional on the joints, comments after a header (`[BAR] // straight link`), no tab, no space around `=`, at most 48 elements. The bodies are always those of §3.3 of the spec (`rear_axle` in 9 PM). The GTONE had nothing else than its PM name without an extension.

**Patterns of the solver** (cars read): 40 rows in the unrolled pattern of the FBMW07 (2,151 VEH), 40 rows of another order (223 VEH: BAJA, RAID, GrA6, Hillclimb/F3000…), 34 axle rows in the pattern of the NSC (146) or of another order (17), 34 rows of the Rhez 2005 (28, without a vector form). The orders without an unrolled solver go through the programs of the general solver; the vector form takes them all except the Rhez 2005.

**After**: **2,567 OK, 4 fallbacks, 13 refused**, no NaN, no unstable car. With `MBCHECK=1 MBVEC=1` on the whole inventory (vector form against the compact form, at each solve of the rest of each car, new patterns included): **5,785,032 solves compared, 0 differences** (before the fix, `MBCHECK=1` alone: 5,772,048, 0 differences). The GTONE, AUDIR18 and SPEED8 have 40 rows in the unrolled pattern; at rest, origin at 0.0786 / 0.0387 / 0.0586 m from the ground, less than 5 mm/s over the last second, body flat.

**Non-regression**: `refs.sh` / `cmprefs.sh`: 32 outputs identical to the byte with 1ada449; also with `MBCHECK=1 MBVEC=1` (386,556 solves compared, 0 differences). `wall`: `0.182 m, 7 impacts, engine dead 0, final x -222.28 (wall -252.4)`. Nothing more at each frame: the notes are written only at reading and at changes of setting.

**Questions closed on 13 November 2026** (`spec_shared.md` §1.1, ported: "Physics files" and "Catalogue of the cars and tracks"):
1. **Lookup of the files named by the HDV**: going up from the HDV's folder up to `VehiclesDir` included, nothing else; the TBC in a session through the TBC registry (the first of that name under `VehiclesDir`). A file not found at the scan rules the VEH out: the game lists neither the LADAREVO (`radsr3_*` in `Hillclimb\RadSR3`) nor the MeganeRS (`R5GTT_TIRE.tbc` in `GrA7\R5GTT`). In a session, a line not found is ignored (the last one found wins); a tyre brand not found leaves the car without tyres from the registry (the port then keeps its default compound, note `tyres not found`; what follows in the game is not followed, `spec_shared` §1.1.3, M).
2. **Default extension**: when the name has no dot (`vref_with_ext`), as for the VEH's references.
3. **List of the cars**: the VEH that the game's scan rules out no longer enter any list (`content_filter`).

**After the port of `spec_shared` §1.1** (harness, mode `inv`, which now applies the game's scan before the reading: line `LEFT_OUT` with the cause, then the count `== scan`): **2,584 VEH listed, 2,565 accepted, 19 ruled out; the 2,565 OK** (no fallback, no refusal, no NaN, no unstable car). Ruled out: 9 LADAREVO and 4 MeganeRS (file of the HDV not found: `radsr3_ruedas.tbc`, `R5GTT_TIRE.tbc`), 3 without `HDVehicle` (MINIS2000_01, L037_01, L037_02), LeonGR_07 (HDV `FISICALeonGRN.hdv` not found), MINIWRC2_05 (camera `MINIWRC_cam.cam` in the neighbouring folder), `ROC\LEGACY\Teams\LEGACY_01` (same name as `GrA8\Legacy\teams\Legacy_01.veh`, accepted before). 649 HDV and 669 GEN tested once each; 249 TBC in the registry. With `INV_CLASS=RW`: 2,193 VEH of the class, **2,177 accepted** (the 16 ruled out that have the class); same result with `inv …\RALLYWORLD4.0` (the `VehiclesDir` of the RALLYWORLD 4.0 rFm, 200 TBC). These are the check values of `spec_shared` §1.1.7; an independent PC script (outside the repository) that applies the same rules finds them too.

Read directly (mode `upg`, outside the scan): the MeganeRS now takes its TBC `R5GTT_TIRE` from the registry (compound "Asfalt Soft") instead of the port's default compound.

**Wheels of the RallyWorld models** (GTONE and AUDIR18 of `RALLYWORLD4.0\ROC2`, note `wheel N missing from the 3D model`). The game's rule (`spec_modeles_voiture` §3.3, §3.6): the car looks for its instances `LFTIRE`, `RFTIRE`, `LRTIRE`, `RRTIRE` (and the spindles) **by name in the whole tree of its race model**. `GTONE.gen` and `AUDIR18.gen` have them, under `SLOT<ID>` (balanced braces), each with its wheel mesh (`GTONE_WHEEL_LF.gmt`: radius 0.317 m at the front, 0.342 m at the rear, centres at z −1.354 / +1.361; `AUDIR18_WHEEL_*.gmt`: 0.350 m); `spin.c` recognises them the same way (`corner_of`, `mark_corner`). The cause was the loading order: `race_load` read the physics (`phys_load` → `geometry()`, which takes the wheels of the player's model) **before** the race model replaced the showroom's (`to_start` → `spin_car_repair`). The showroom GEN of these two cars (`GTONE_spinner.gen`, `AUDIR18_spinner.gen`) are only a body mesh, without a wheel instance; that of the NSC (`NSC06_Spinner.gen`) has its `LFTIRE`…: the other cars found their wheels by chance, in the showroom. Fixed: `spin_race_model(veh_path)` loads the race model (GEN `Graphics`) before `phys_load`; later `spin_car_repair` finds it in place and only resets the damage to zero.

**Vita3K**: test word `veh=FILE.veh` (with `rfm=`): the player's car for the test, among those of the series, without writing the profile or the career.

### Dedicated AI physics

Notes: `docs/specs/spec_ai_physics.md`, `spec_hdvkeys.md` (AITorqueStab, AIDownforceZArm/Bias). A car marked by `phys_ai_launch` is no longer integrated by the player's solver: `phys_step_ai` goes through `integrate_ai` / `step_ai` (`physics.c`, block "AI physics"), the game's simplified model, read from the same HDV, TBC and settings, without changing anything on the cars. The player has not changed (`sim.exe wall` and the harness's complete output identical to the previous commit).

- Steering: angle = command × maximum of `SteerLockRange`, without a filter, plus half the toe per wheel; neither caster, nor kingpin, nor camber thrust.
- **Since 16 November 2026, the AI's suspension, bars, bump stops, wheel inertia and brakes follow the game's pass and preparation** ("AI: RallyWorld retirements, suspension of the game's model, jacks, retirement status"): what follows describes the earlier state where it differs (wheel point, motion ratio, static load, undertray).
- Suspension: one contact point under each hub (since 15 November 2026, the ground of the game's query at each pass: the triangle nearest to the hub, 1.2 m above at most, that of the previous pass first, the game's relief, the distance along the normal, the contact at the foot of the normal: "Ground of the AI's wheels (the game's rule)"), where all the forces apply. Spring of the setting brought closer to the mean (`AIEvenSuspension`), in series with the tyre's vertical stiffness (cold pressure), × `AISpringRate`; the static load holds at the model's ride height. Damper with two slopes × (`AIDamperSlow` + `AIDamperFast`) on the mean of the contact's normal velocity and of the compression's variation. Bars × `AISpringRate` × 0.5, averaged, transfer capped at zero load.
- AI tyre (already written) completed: anchoring of a stopped wheel (40,000 N/m, 3,000 N·s/m, 7.5 cm), brake and rolling × (0.25 + 0.75·g) in saturation, effective radius (a quarter per tick towards r₀ + `RadiusRPM` − ½·Fz/k_t). The force that passes to the body is that of the end of the pass, that of the implicit computation of the rotation: otherwise each braked or driven wheel seemed 7 times heavier.
- Brakes: mean of the axle (`BrakeTorqueAI`, otherwise `BrakeTorque`) × share of `RearBrake`, without the setting's pressure; `SpinInertiaAI` if present.
- Transmission: engine linked to the driven wheels in gear (signed engine speed = ratio × rotation, held at idle), engine + clutch inertia × ratio² on the driven wheels, differential "equalise in one pass" capped per ratio; launch and engine speed regulator of the shifts kept; no engine braking map or aids.
- Body: drag at its height, downforce at the centre of pressure (setting ↔ `AIDownforceZArm` by `AIDownforceBias`, `FWCenter` counted from the front axle as the HDV says), torques × `AITorqueStab`. Velocity then position (semi-implicit Euler, not "position then velocity": with the port's wall spring, the explicit order throws the car back).
- Walls, cars, damage, fuel, temperatures: the player's functions factored out (`body_contacts`, `undertray_contact`, `engine_output`, `gear_input`, `end_of_call`). Since phase 4 ("Phase 4: annexes"): walls and cars by the game's collision pass at 40 Hz (`coll_pass`), `body_contacts` removed. For the AI, a wall spring no longer throws the car back at more than 1 m/s: in passes of 1/120 s, it enters the wall by ~0.2 m before the contact and came out of it at 12–21 m/s. The cap of each feeler also uses the effective mass at its point: with the whole mass, a car that fell on its roof left again at 56 rad/s and flew off (already the case with the old AI path; the player keeps its code).
- Tables (`phys_ai_caps`, `ai_roll_front`, `phys_ai_brake_power`, `phys_ai_engine_accel`, `phys_ai_hold`, `phys_ai_rolling`, `phys_ai_brake_max`): same stiffnesses, bars, height of the CG above the contacts, radius, brakes and inertias as the integrator, transfer k_aero of the spec; the braking is done in the gear that the AI's gearbox keeps when decelerating.

Modes of the harness for the AI: `aicap`, `aibrake`, `aitrace`, `aistatic`, `aispin`, `drive` and `hit <passes> <veh>` (all with the car marked AI and the HDV's AI rates). `aicap` (AE86, quasi-static ramp, ay = path acceleration): 15.22 / 15.64 / 15.59 m/s² at 15 / 28 / 40 m/s for a table at 15.54 / 15.55 / 15.62 (ratios 1.02 / 0.99 / 1.00; before 1.07 / 1.09 / 1.12, understeering). Braking and acceleration in gear within ±3 % of the tables. The other installed cars all go from 1.10–1.27 (or uncontrollable) to 1.01–1.29; the most understeering (formulas, rF3) stay above 1.1 because of the 0.2/0.8 blend of the tables and the yaw torque of the differential.

**One physics per vehicle (12 November 2026, daytime).** Before, `physics.c` kept only one vehicle, the player's. Each AI was a copy of the player's car, with its HDV, its engine, its tyres, its setting and its AI tables, and the sound of the monitor was the player's. An F1 in an OW field therefore drove with the player's rTrainer. What was done:
- `physics.c`: the data read from a vehicle (HDV, engine, gearbox, TBC, PM, damage file, setting) form a `VehDef`. The player's is `g_def0`. Each `Car` carries the index of its definition, and `phys_state_load` selects it with the state: all the existing code follows without changing a call. `phys_def_load(veh, body, out)` reads another vehicle, only once per HDV (the liveries of a car share its physics), with the wheels of its own model (`spin_body_wheel_geom`) and the HDV's default setting. `phys_same_vehicle` says whether a `.veh` has the player's HDV.
- `ai.c`: everything the AI reads or builds from a vehicle (`AIPerfUsage`, `AIAimSpeedsPerWP`, steering, passes, performance tables, speed profile per point of the AIW, `vmin`, braking walk, fuel plan, service time, size, collision box) is in an `AiVeh` per definition. Vehicle 0 is the player's. `AV` is the vehicle of the current car, chosen at the start of each car's pass (`veh_sel`). The AIW's geometry stays common and is built only once. An AI with the same HDV as the player stayed a copy of the player's car, with its setting; an AI of another vehicle started from its HDV's default setting. Since 16 November 2026 (evening), each AI has the setting the game gives it (file of its folder, of the GDB, fixed setup or the HDV's) and its own definition, even for the player's vehicle: "AI: setups of the cars, keys of the AIW, speed compensation, what remains of the model (the game's rule)".
- Contacts between cars: each opponent passes its own feeler box and its CG (`PhysRival.box`, `phys_box`, `ai_rival_box`). Before, the other car was assumed to have the shape of the one driving. Since 16 November 2026: its `CollTarget` hull ("Contact between cars (the game's rule)").
- Sound: the car watched at the monitor has its own bank (`sound_car_watch`, audio group `AUDIO_GROUP_CAR2`) when its `.sfx` is not the player's, loaded at the change of car. The idle, the rev limiter, `DownshiftDelay` and the mass come from its vehicle (`AiDash`). The other cars are still not heard while driving (the game makes them heard: not ported).
- Non-regression: `sim.exe wall` identical (0.066 m, engine dead 1, final x -432.23), `aicap` AE86 identical (15.22 / 15.64 / 15.59 m/s²). The autotest journal gives one line per vehicle of the field (`ai vehicle …`).

**Tyres, compensation, settings per car (12 November 2026, afternoon, `spec_ia_pneus.md`, `spec_ai_physics.md` §3.5)**:
- AI settings per vehicle (`phys_ai_rates` sets the loaded car); defaults of the HDV constructor when a key is missing: `AIMinPassesPerTick` 2, `AIRotationThreshold` 0.03, `AIEvenSuspension` 0.5, `AISpringRate` 0.4, `AIDamperSlow` 1.2, `AIDamperFast` 0.5 (all the installed HDV write them);
- **compensation** q = 1 − `AISpringRate`: a share q of the body's forces (gravity, aero, tyres of the previous pass) goes directly to the wheels, F_c = a·F_y + b·M_x + c·M_z with a = −½q|z_other/(z_F − z_R)|, b = ¼q/z_i, c = −¼q/x_i, off over the last 5 cm of rebound; the rest position accounts for the share carried by the spring ((1 − q) × static load / k);
- **warm-up** Θ (1 Hz): Θ += (1.01 − Θ)·6.6e-6·Fz·u·dt, at most 1; start Θ₀ = 1 − ½[`GripTempPress`₀·(T_opt − T_start)/(T_opt + 273.16)]²; grip factor G = [Θ₀ + (1 − Θ₀)·Θ]·wear grip·`AIDryGrip` (GDB), applied to the AI tyre and to the performance tables (rebuilt every 5.5 + 2r s); AI ground grip 0.65·dry + 0.35;
- **wear**: see "AI: ported blocks", **Pit strategy**. Damage: the AI's mechanical state is added to the player's damage model, which stays that of the physical effect (the AI's "damaged" downforce is not identified).
- Harness (12 November afternoon, after this work): `sim.exe wall` identical (0.066 m, engine dead 1, final x −432.23); `aicap` AE86 15.18 / 15.63 / 15.62 m/s² for a table 15.54 / 15.55 / 15.62 (ratios 1.024 / 0.995 / 1.000; before 15.22 / 15.64 / 15.59): the difference comes from the compensation (q = 0.6 for the AE86); Hammer unchanged (9.21 / 9.22 / 9.19).

**Not done / approximate**: ~~sleep, longitudinal coupling term (Uncertainty 5 of the spec)~~ (done on 16 November 2026, evening: "AI: setups of the cars, keys of the AIW…"), dry / wet AI tyre grip (`spec_annexes_physique` §6.6; `AIDryGrip` → `AIWetGrip` by w_on is done, "Phase 4: weather"), 4WD: since 16 November 2026 (evening), (1 − `RearSplit`) / 2 per front wheel and `RearSplit` / 2 per rear wheel, like the game ("AI: setups of the cars, keys of the AIW…"). Done since ("Phase 4: annexes"): walls and cars by the game's collision pass at 40 Hz (the wall spring and the accumulation of the contacts have disappeared), random failures (`Failure Rate`), slipstream. **Corrected on the player's side on 12 November** (spec_reglages A): `FWCenter` counted from the front axle; engine braking map in per cent (see "Menu settings").

### Console run of 18 November 2026: the regressions (20 November 2026)

The user's run on the console (build fa70259, eboot 406a9514: a test day at Nürburgring GP with the BMW Sauber F1 of OW Challenge 2006, no AI) against a good run of 16 November (4c8bb84, same car and track, 12 AI): median 14 images/s instead of 36; `prof:` draw 27 to 67 ms instead of 3 to 5, of which the cars 18 ms in the cockpit (40 parts), 126 ms in TV cockpit (62 parts) for the player's car alone; the GPU 32 to 57 ms a picture instead of 21 to 32 (`prof pace:`); the engine sound swinging; after the session, damaged textures and slow menus; the showroom's shadow turning against the car.

#### Cost of the cars' drawing on the console

- **Cause** (found in Vita3K with the new `prof car:` line, same car, track and views). Since 8e569a2 (16 November, animated objects), `spin_draw_car` put a part's buffer and its "to upload" flag back after every draw, for the parts drawn from their pulled suspension block (spec_circuits 11.4). The flag was also put back on the parts drawn from their own buffer, just after their draw had cleared it. The repair at the session's start (`spin_car_repair`) flags every dentable part, so each of them was rebuilt (`part_vertices`) and uploaded again (`gfx_buf_data`) at every draw of every frame: 22 parts and 538 KiB a frame in the swingman view, 29 and 506 KiB in TV cockpit (two draws: the view and the rear view), 4 to 6 in the cockpit. In Vita3K that is 1 ms of the processor; on the console each upload is a new vitaGL buffer, the 2 ms a part of the run.
- **Fix**: the buffer and the flag are put back only when the part was drawn from the suspension block. A part drawn from its own buffer keeps what its draw did. The picture is the same (the buffer holds the part's dents); Vita3K after the fix: 0.0 to 0.3 uploads a frame (the dents of the moment), the cars 0.5 ms a frame of the emulator's processor in TV cockpit and swingman, against 1.5 ms before.
- **Tool** (both machines, in every run): the line `prof car:` of each 5 s block: draws of a car, parts, materials bound, draw calls, dented uploads (and KiB) a frame; ms a frame before the parts (prep), in the parts' state (images, liveries, cockpit faces), the pulled suspension, the occlusion and view tests, the uploads, the binds (program, uniforms, maps, model-view, arrays) and the draw calls; the slowest part drawn (its instance, vertices, indices). `prof vgl:` also counts the level biases set again a frame (a texture shared by materials of other biases).
- **To look at in the next console run**: `prof car:` uploads at 0 or nearly; `prof:` cars and draw back to the 16 November figures. Then the GPU (`prof pace:`): if a picture still takes more than the 21 to 32 ms of 16 November, run the same lap with the game's option `Shadows` at 0 (the shadows came after 4c8bb84: in this run their pass redrew 200 to 1 000 receiver lots a frame, `prof shadows:`), the GPU's difference is their cost.

#### AI braking walks taken from ahead

Since f1ef6e9 (18 November) the walk reads the car's offsets from its line (`lateral_offsets`: `lam_line_e`, the line's latitude at the aimed waypoint, which the controller's `aim_prepare` sets in the tick), and the walks given out at the start of the tick were walked again in 5.3 cases out of 5.6 a frame (the console's run of 18 November: 0.3 taken). Now `walk_ahead_begin` runs `aim_prepare` on a copy of the car (it writes only its car and the current vehicle and tables, put back) and takes the walk's inputs from that copy; the comparison of the whole `WalkIn` at the walk is unchanged, so the result stays the serial one to the bit. PC (Brianza_JR, 12 AI, `walks=1 walkcheck`, 2 workers): 0.9 taken out of 5.6 before, 4.4 to 4.8 out of 5.6 to 6.0 after; on the 15-lap race (60 000 frames) 244 937 walks compared, 0 different, `simlog` identical to the byte to `walks=0 workers=0`. The rest (1.2 a frame) is a controller step before `aim_prepare` (side timers, a line fade, the caution) or a mark set meanwhile.

#### Showroom shadow on the console

The showroom's shadow turned the other way round from the car: a mirror image of it. The shadow maps are drawn with the basic program into a render target and read back as a texture; `gfx_target_basic_flipped` said the backend turns such a map upside down, as Vita3K shows it ("Shadows (the game's rule)", `~Shadow Maps Each Frame`). vitaGL itself turns a target's viewport over so that clip y = -1 lands on row 0, which v = 0 reads (the OpenGL convention, and the PC's Vulkan one): nothing to turn back on the console. `gfx_target_basic_flipped` is now 1 in the emulator only. **To confirm on the console**: the showroom's shadow turns with the car; on the track, the shadows lie on the side of the objects away from the sun (`~Shadow Debug` 64 in `rfvita_options.ini` turns the reading over again, for the check).

#### Engine sound on the console

Not seen in Vita3K (same car, `soundlog`: one engine layer at full volume, its pitch steady at the limiter and at idle). The line `prof engine:` (both machines, every 5 s block) gives what the sound took of the player's engine at each of its updates: their number, the engine speed (lowest, highest, mean, the mean and largest change from one update to the next), the throttle's crossings of 0.5, the engine's volume (lowest, highest). **To look at**: a large change from one update to the next with the engine speed steady says the sound is updated too seldom (the frame rate's: one update a frame, 7 to 17 a second in that run); an engine speed swinging between its lowest and highest at a steady throttle says the simulation's engine swings. With the cars' fix the frame rate should come back first.

#### Return to the menu after a session on the console

- The console's log of 18 November: the showroom's pool was 145 396 KiB at the first showroom and 99 359 KiB after the session; nothing was logged between leaving and the showroom. New lines (both machines): `mem after leaving the session` (just after `race_unload`), `mem 180 menu frames after leaving the session` (vitaGL gives a texture's memory back a few frames after its last use), and `perf menu:` every 5 s in the menus (images/s, the frame's mean and longest time, the menus' own frame, `apps_frame`).
- Vita3K (`seq=NH07.veh,...`, OW Challenge 2006, Nürburgring GP, no AI): just after leaving the session the port still counts the player's race model in the GPU heaps (2 684 + 32 352 KiB); the showroom takes it out when it swaps its own model in (`switch_variant`). The emulator then stops at once, the menu's music stream and the showroom's car being opened; **main does the same** (67ff3c8, same words): not caused by this work, not found yet. On the console the same moment gave the damaged textures: the next run's `mem` lines say what the GPU heaps hold then.
- **Cause found and fixed** (26 November 2026, the roadmap's "Corrupted textures and slow menu after a race"). Vita3K
  stopped at the first return to the menus of every run (`seq=NH07.veh,...`, OW Challenge 2006 at Brianza_JR, main
  40514af): the log's last line was `mem after leaving the session`. Lines of the log put around the menu's first frame
  (a test build) found the stop inside `spin_sync`, the showroom taking its car back from the player's race model, in
  `susp_free`: the blocks of the pulled suspension (`spin_body.c` `susp_vbo`, the parts a race model draws stretched to its
  wheels, spec_circuits 11.4, since 16 November) were freed twice. Each block is the storage of a vitaGL buffer
  (`gfx_buf_block`: `vglBufferData` only puts its address in the buffer object), and vitaGL's `glDeleteBuffers` frees a
  buffer's data pointer itself (at once, or with its purge of the frames when the GPU drew from it in the last four:
  read in the library's `glDeleteBuffers`); `susp_free` deleted the buffer, then freed the block again
  (`gfx_block_free`). vitaGL's heap then gave the same memory to two owners: the menu's pictures and the showroom car's
  textures made just after were written over by other uploads on the console (the damaged textures), and Vita3K stopped
  at the second free. Every model with pulled suspension did it when it went: the opponents' at the session's end, the
  player's race model when the showroom took its car back (48 buffers for the rTrainer). The PC's Vulkan buffers never
  free a block they read: the PC was not touched.
- **Fix** (`platforms/vita/src/gfx_vitagl.c`, the Vita's backend only, the interface unchanged): the buffers given a
  block of the port are listed (the backend's own bindings say which buffer a call with 0 means), and such a buffer gives
  its block back before vitaGL deletes it (its data pointer set to nothing; the same knowledge of vitaGL's buffer object
  `gfx_buf_storage` already had), and before a `gfx_buf_data` copies into it; a freed block waits four frames for the GPU
  (vitaGL's own rule for the buffers it frees), or the GPU's end when an allocation finds no room. The `mem` lines end
  with `blocks waiting for the GPU N, buffers that gave their block back M`.
- **Seen in Vita3K** (same words, `seqmenu=600 seqquit`, three sessions; pictures and journals kept outside the
  repository, `captures/vita_batch/`): before, the emulator stopped at the first return (`t1_before`, `t1_dbg1` to
  `t1_dbg3`: the stop narrowed down to `susp_free`); after, the three returns go through, the menu and the showroom
  whole each time (`t1_after/seqmenu_00.png` before the first session to `seqmenu_03.png` after the third), 48, 96 then
  128 buffers given their block back, the GPU heaps' room 180 menu frames after each session 163,648, 162,432 and 163,136
  KiB against 177,536 before the first (the menu's pictures, the movie and the HUD kept: 10.5 MiB more counted by the port;
  nothing piles up from one session to the next); the menu at 59 to 60 images a second after the session as before it.
- **Test words** (port tools): `seqmenu=F` holds the menus F frames before the first load and after each session (180
  without) and writes their screen to `seqmenu_NN.tga` (00 the menu before the first session; in Vita3K only with
  `disable-surface-sync: false`, else black); `seqquit` ends the program after the last item's menu.
- **The slow menu**: on the console (run of 20 November 2026) the menus ran at 35 to 41 images a second after the session
  as before it, but the frame that loaded the showroom's car back took 9.6 s (`texture cache: 1 car models loaded in
  9506 ms`; 21.8 s for the first showroom of that run, at the start). The showroom loads its car in one frame as the game
  does; the corrupted heap may have made it slower. **To look at in the next console run**: after a session, the menu
  and the showroom's car whole; `buffers that gave their block back` above 0 and `blocks waiting for the GPU` back to 0 in
  the `mem 180 menu frames after leaving the session` line; that line's `gpu free` close to the one before the session
  (the 20 November run lost about 43 MB: 154,970 KiB at the start, 112,137 after); the `texture cache: 1 car models
  loaded in N ms` line after the session and the `perf menu:` line of that block (its longest frame).

#### Body yaw jerks under Vita3K

The note of 18 November 2026 ("Cameras and car drawn at the same pose (the game's rule)"): in Vita3K, from 23 to 25 s
of a run whose player's car the AI took at 20 s (the NSCRS of the test profile, a standing start), the car jumped by
2.5 to 5 px every 0.1 s in TRACKING001, a yaw of the body of 0.8 degree; not on the PC (another car, OW Challenge 2006).
Looked at again on 26 November 2026 (main 40514af with this work), changing nothing:
- **Tool**: the `camlog` line (one a frame of the main view) also gives the watched car's heading as drawn (`yaw`), as
  its last tick left it (`tick`: an AI's state, or the player's car while the AI drives it, every 0.025 s), its yaw rate
  carried to the drawing (`w`) and the time since that tick (`since`); a tool kept outside the repository
  (`captures/vita_batch/yawjerk.py`) compares the drawn heading with a steady turn from the frames before and after it,
  the ticks' headings with each other, and the drawn heading with the ticks interpolated at the frame's drawn clock.
- **Vita3K at 60 images a second** (`race drive log track=Brianza_JR rfm=NSCRS06.rfm nopad cmd=Toggle_AI_Control@20
  camfix=4 camlog`, the trackside cameras, 20 to 45 s, 1,457 frames, one step a frame in 1,453 of them): no jerk; the
  drawn heading off a steady turn by 0.08 degree at most, off the ticks interpolated at its clock by 0.06 at most; the
  ticks' heading changes from one tick to the next by 0.005 degree (median, 0.198 at most).
- **Vita3K slowed by the host** (the same words while the PC ran other programs: 16 to 18 images a second, 1 to 11
  steps a frame, frames up to 168 ms apart): the drawn heading off a steady turn by up to 1.1 degree in 12 frames of 435,
  where the car weaves under the AI (its yaw rate going from -0.7 to +0.5 rad/s within half a second) and two frames lie
  50 to 150 ms apart; against the ticks interpolated at each frame's clock, 0.19 degree at most: the simulation and the
  carry of the drawn pose to the frame's clock (the game's, `ai.c` `pose_shown`) are smooth, the picture steps with the
  emulator's frames.
- **Conclusion**: the jerks seen in Vita3K come from the emulator's cadence (frames late and uneven, several steps in
  one), not from the port's simulation nor its drawing; nothing changed. **To look at on the console** (roadmap, "Body
  yaw jerks under Vita3K"): the same scene (Brianza_JR, a car of the NSCRS, Toggle AI Control just before the start, a
  trackside camera): the car turning smoothly; if it jerks, the `perf:` lines of those seconds (images a second, steps a
  frame and the longest frame): jerks with an even frame rate would be the port's.

---
