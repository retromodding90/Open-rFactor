<!-- manual-parts: begin -->
# rFactor Vita porting manual (rfvita), chapter 11, second part: the race, the AI and the damage

A part of the manual `docs/PORTING.md`, whose first lines list its files. It holds the opponents, the garages and the grid, the replacements, the contact between cars, the detached parts and the deformation, the player's physics, the AI in the sessions, the pits, the formation and behind the safety car, the player's car under the AI against the real game. A reference to a heading of the manual leads to it in whichever file it is.

---

<!-- manual-parts: end -->

### Number of opponents (the game's rule) (15 November 2026, `spec_nombre_adversaires.md`)

**The game's rule** (spec §0 to §3, read in the exe):
- **105 vehicle slots**: 0 to 103 for the field (the player and **103 opponents at most**), 104 for the safety car. Nothing else bounds a solo session: neither the track, nor the number of installed vehicles.
- The number of opponents is the mode's `Opponents` option (PLR, 0 to 103, 9 by default); the AI DRIVERS spinner goes from 0 to `Max Opponents` of the rFm (19 without the key) and writes the three solo modes; in a championship, from `Min Championship Opponents` (2 without the key) to `Max Opponents`; Add AI acts as long as the field, player included, is under min(`Max Opponents` + 1, 104).
- The draw of the opponents has no cap: vehicles come back when the field asks for more than there are (NSCRS06: 34 VEH for 63 opponents).
- **The track never runs out of places.** The grid is a table of `startinggrid` cells (raised to 104), stored by `GridIndex`; a cell that the AIW does not give extends its column by the gap of its last two given cells (cell 0 with fewer than two cells in the column). Garages: that of its pit (as many places as the group's number in the `PitGroupOrder`, order 0, 2, 1), then all the pits in three rounds; **nothing free any more: no pit (−1), set on garage 0 of pit 0, on top**, and its stall is that of pit 0. The installed ovals have only one valid garage per pit (places 1 and 2 are null): Jacksonville500 and Orchard_Lake_Oval have 43 garages for 102 cells; Brianza_JR 54 garages for 56 cells; Barcelona_GP 45 for 24 cells.

**What the port does.**
- `common.h`: `GAME_FIELD_MAX` 104, `GAME_OPPONENTS_MAX` 103, `GAME_SLOTS` 105. Rule for any new code (`AGENTS.md`): no per-car table of fixed size under these numbers; a bigger table is allocated for the session.
- Port choice **`~Max Opponents`** (table above): **Vita 12** (the field of before: the console's processor and memory), **PC 0 = the game's rule** (103 at most). `ai_opponents_max()` reads it: the AI DRIVERS spinner offers no more (`apps.c` `open_mod`: min(`Max Opponents` of the rFm, this choice); the profile keeps its value, the display and the field bring it back to the bound), the field stops there (`ai_start`), Add AI too (`race_can_add_ai`: the game's bound and that of the session). On the Vita, `~Max Opponents="20"` in `rfvita_options.ini` lifts the limit (the tables follow; to be measured on the console before making it the Vita's value).
- **The tables** (none is bounded to 12, 13, 16, 17, 32, 48 or 64 any more):
  - `ai.c`: the bots (`g_bot`), their memory of the others (`Opp`, one entry per AI and one for the player) and the passes ahead (`g_ahead`) are allocated by `bots_room` for the capacity of the session (`g_cap` = `ai_opponents_max()`, remade only when it changes). The player's identifier in these tables is `PL_ID` = `g_cap` (12 on the Vita, like the `AI_MAX` of before: the fields `fo=` and `dr=` of the journal do not change), the safety car `SC_I` = `g_cap` + 1. The AI's vehicles (`AiVeh`) are made on demand, one per physics definition (`PHYS_DEF_MAX` = 106: the player and one per slot). The entries of the weekend (booted, qualifying place), the `PitStopStrategies` lines of the GDB and the plan of the models grow without a bound; the queues of the formation and of the yellows are at `GAME_FIELD_MAX`; the local arrays (neighbours, wake, rivals, reactions, lanes of the standing start) at the size of the field.
  - `physics.c`: rivals and owed impulses in blocks that grow to the longest list (`RIVAL_MAX` 13 and `REACT_MAX` 16 removed); **the neighbours of a collision pass are a list in the order of the rivals** (with the 32-bit mask of before, a car did not meet the rivals beyond the 32nd); the wake takes all the cars (`PHYS_WAKE_MAX` 16 removed); `DEF_MAX` 16 → `PHYS_DEF_MAX`.
  - `race_results.c`: standings (`Field`, `g_rank`; a rank not given yet comes after `GAME_FIELD_MAX`), rivals and impulses of the player, order pushed to the AI, local yellow (`SEV_CARS` = `GAME_FIELD_MAX`), simulated end of session and results (`AI_SLOTS_RES` 32 removed), qualifying grid (all the entries), replays (`RP_CARS` = 103), drawn cars (`VIS_MAX` 64 removed: the `DrawCar` list grows with the field), Add AI, `simlog` line at the size of the field; `race_field_n()` (the player and each AI) sizes the standings arrays of the callers.
  - `hud.c`: the lines of the standings taken once per frame in a block at the size of the field, read without a copy; `main.c`, `apps.c`: standings arrays at `race_field_n()`, cars of the played replay (`RP_FIELD` = `REPLAY_SLOTS` 105), complete test lines; `results.c`: the cars of the results grow (`RES_CARS` 48 removed); `vfx.c`: the events of the effects grow beyond 256 and the recorder takes them all (before: 64 per step, the rest lost); `spin.c`: one model per opponent GEN and the safety car (`BODY_MODELS` = 104, pointers), the ring of the liveries enlarged to the field (`spin_field_room`, 48 before: a ring too small redid the sets of liveries at each frame); `jobs.c`: the queue of a thread holds 128 jobs (a tick of 105 cars on a single thread, without a wait in the middle).
  - The local arrays take the size of the field at run time (C99 variable-length arrays), never more than the session: on the Vita, the size of before or less (13 lines of standings instead of 16).
- **Grid and garages** (`track_aiw.c` `aiw_grid`, `track.c` `track_grid`, `track_grid_count`; `ai_field.c` `bot_make`): the game's rule above. The installed AIW have their cells in the order of `GridIndex` and no null cell: nothing changes as long as the field fits in the AIW's cells.
- **Remaining differences** (spec §4.3): the search for the garage, the lower bound of the championship (`Min Championship Opponents`), the comparison of Add AI and `[ALTGRID]`, ported on 15 November in the evening ("Garages, championship, Add AI and alternative grid (the game's rule)" below).
- `rfpc`: nothing to change (no per-car table in `platforms/pc/src/vulkan` nor `platforms/pc/src/platform`).

**Memory on the Vita** (the field of 12): program (`arm-vita-eabi-size`): `.bss` 8,607,308 bytes against 8,771,788 at f17b490 (**−160.6 KiB**: the 64 `DrawCar`, the 14 bots with their memory of the others, the 16 vehicles of the AI, the 48 cars of the results…), `.data` +9.5 KiB (the two bots of an empty field); the heap takes the tables of the session: in Vita3K, `heap in use` after the field is set 47,203 KiB against 47,130 (+73 KiB), peak of the loading 106,832 against 106,692 (+140 KiB). The total does not grow.

**Checks.**
- **Harness** (`build.sh` and `refs.sh` unchanged, no new file; on fb536de): `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`; the 32 outputs identical to `refs_base` (`cmp`).
- **Step E** (`tools/simscan.py`): `phys_ai_ahead` reaches 32 functions, no write, the same reads as before; `ahead_item` also reads `g_bot`, `g_ahead`, `g_cap`, `g_bytes` and `g_ahead_dt`, set by `ai_start` before the steps.
- **Identity with 12 AI or fewer, PC** (copies of `rfpc`, submodule on the base and on the branch; Headless; `race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): on fb536de (`rfpc` 2041d29), the profile (RallyWorld 4.0, 9 AI) with `workers=0` and 2: **3,320 `sim` lines identical to the byte to the base**; `opponents=12` with `workers=0`, 2 and `workers=2 parallel`: **4,316 identical lines**; NSCRS06 at Brianza_JR (`rfm=NSCRS06.rfm veh=NSC06_01.veh … laps=10 yellow opponents=12`, cars of the same pit group) with `workers=0` and 2: **6,487 lines identical up to step 29,940**. The same tests on 8c7274f and on f17b490 (`workers=0`, 1, 2) had given it likewise.
- **Identity, Vita3K** (lock taken then given back; the profile's series, RallyWorld 4.0, its `QUICK Opponents` at 29 brought back to 12; `opponents=12`, 180 s per test): VPK of f17b490 in serial and in parallel (`workers=0`), then the branch in serial and in parallel with `workers=0` and 1, in serial with 2: **1,677 `sim` lines identical to the byte up to step 7,740** (1,586 up to step 7,320 for the base's parallel); the final VPK (rebased on fb536de, left installed) with `opponents=63`: 12 AI (`perf: … ai 12`) and the same 1,677 lines. Times (Vita3K, not the console; `prof work:` line, steps per frame): serial 3.398 ms against 3.406 for the base (AI 0.599 against 0.625), parallel 3.911 against 3.950 (AI 0.668 against 0.778), one worker thread 3.588 ms (passes 0.062 ms instead of 0.131): no slowdown.
- **The menu**: the AI DRIVERS spinner shows the bound (PC screenshot, test profile at 29, NSCRS06): 29 with the game's rule, **12 with `~Max Opponents="12"`**, the Vita's value.
- **Large grids, PC** (NSCRS06, `rfm=NSCRS06.rfm veh=NSC06_01.veh`, `race drive log walldrive simlog steps=1 nopad yellow`):
  - **Brianza_JR, 63 opponents** (64 cars for 56 cells and 54 garages: 8 extrapolated cells, 10 cars without a garage, set on garage 0 of pit 0, `PITBOX00` in the `pits:` line): 10 laps, the neutralisation, stops at the stall, the leader's flag at step 46,560, 58 cars finished at step 69,960; `simlog` **identical to the byte** between `workers=0` and 2 and between two launches (74,624 lines);
  - **Jacksonville500** (oval of the series, 43 garages) with 20, 40 and 63: `simlog` identical between `workers=0` and 2 (24,486, 47,806, 74,624 lines) and between two launches at 63; 21 cars without a garage at 63; race of 4 laps, stops, the flag at steps 58,980 (20) and 56,880 (40);
  - **in a window** (Vulkan, 1280 × 720, `replaytest hudtest`, 63 opponents): complete HUD (`POS 64/64`, 64 dots on the automap, the standings page at places 60 to 64), two instant replays, the session left: results written (`…SR.xml`, 64 drivers; `BatchTemplateSR.ini`, 64 `/editgrid` lines), replay recorded (`Brianza Junior 1.Vcr`, 4.2 MiB) then played back in the REPLAY page;
  - **`sessiontest`** (63 opponents): the monitor lists the 64 lines at each stage; Add AI hidden when full (63 = `Max Opponents`), shown after a Boot, hidden again after the addition; simulated end of session, qualifying, grid, simulated race, results (64 drivers);
  - Orchard_Lake_Oval: the NSCRS06 AI stop on the track during the formation lap (rolling start, zero speed towards waypoint 54), **already with the base** (12 AI): a separate difference of the port, unrelated to the field.
- **VPK**: built without a warning (zero, like the base); `rfpc` without a warning.

**Measurements (PC, 32 logical cores; Headless, NSCRS06 at Brianza_JR, race, averages of the blocks of 5 s)**: time of the steps per frame (one step per frame, `prof work:`), and its parts (`prof:`, `prof ai:`), 30,000 frames per test:

| Opponents | Steps, without a thread | Steps, 2 threads | AI (controllers; traffic; passes; after the pass) | Passes on 2 threads (work of the threads) | State copies per frame |
|---|---|---|---|---|---|
| 12 (base fb536de) | 0.302 ms | 0.298 ms | 0.160 (0.085; 0.010; 0.020; 0.045) | 0.010 (0.025) | 35 |
| 12 | 0.300 ms | 0.299 ms | 0.155 (0.080; 0.010; 0.020; 0.045) | 0.010 (0.025) | 35 |
| 20 | 0.392 ms | 0.377 ms (−4 %) | 0.250 (0.133; 0.020; 0.030; 0.070) | 0.010 (0.040) | 56 |
| 40 | 0.606 ms | 0.586 ms (−3 %) | 0.443 (0.210; 0.050; 0.060; 0.157) | 0.020 (0.071) | 110 |
| 63 | 0.971 ms | 0.897 ms (−8 %) | 0.820 (0.462; 0.088; 0.112; 0.218) | 0.030 (0.125) | 171 |

The player stays around 0.1 ms; the AI grows roughly like the number of cars, a little faster (the traffic and the collision pass look at all the others). With more cars, **the worker threads count more**: at 63, the passes leave the steps' thread (0.112 → 0.030 ms, 0.125 ms on the threads, waiting at the end of the cycle 0.005 ms) and the step gains 8 %; the controllers, in serial, are half of the step. **Rendering** (in a window, Vulkan, 1280 × 720, `prof vk:`; `Max Visible Vehicles` 20 of the test profile): on the grid, 12 opponents: recording 0.20 ms, GPU 0.14 ms, 290 draws per frame; 63: 0.28 to 0.41 ms, 0.25 to 0.33 ms, 380 to 700 draws; once the field is stretched out, both come back to around 0.13 ms and 100 to 150 draws. **Memory** of the process (Headless, private bytes at most): 65 MiB with 12 opponents, 72 MiB with 63.

**Collisions between cars**: the AI's collision passes (20 Hz by default, `AI to AI Collision Rate`) give each car the list of all the others, then each car looks at the distance of each before its feelers: n² pairs, 1,600 at 40 cars, 4,032 at 63 per 20 Hz tick. Measured (`prof ai:`: `setup`, which makes the list, and `coll`, the pass): **0.02 ms per frame at 40 cars and 0.03 ms at 63** (3 % of the step). The traffic, the other n² part (the five nearest neighbours of each car, at each 40 Hz tick), costs 0.050 ms at 40 and 0.088 ms at 63. Nothing to change at these sizes: a spatial sort would only gain a few hundredths of a millisecond.

**What remains open.** A field of more than 12 on the console (`~Max Opponents` lifted), to be measured (`prof:`, `prof ai:`, `prof work:`, memory) before changing the Vita's value; the AI's controllers, the largest part of the step with many cars, stay in serial (step E, "What remains open"); Orchard_Lake_Oval.

### Garages, championship, Add AI and alternative grid (the game's rule) (15 November 2026, evening; `spec_nombre_adversaires.md` §6)

The four differences left by "Number of opponents (the game's rule)", read in the exe and ported entirely.

**The game's rule** (spec §6):
- **Garage** (`sub_480190`): its pit first, if its stall and its garage 0 are defined: places 0, 2, 1, as many as the number of its group in the `PitGroupOrder` (an undefined place with a number under 3 opens all three); then pits 0 to 51 whose stall is defined, in three rounds (the places of the number of each pit, the next one of the order, the rest); nothing more: no pit (−1), set on garage 0 of pit 0, stall of pit 0. A place is taken when another car of the session has this pit and this place (the safety car is not in the list). A car's pit: the first group of the table that carries the name of its `PitGroup`, otherwise its slot modulo 15; in a race with `PitOrderByQualifying`, its grid place.
- **Once per weekend**: pit and place only go back to −1 at the loading and the unloading of the vehicle (`sub_480B90`, `sub_481980`: Boot); the search is made at the first placing (`sub_482E30`, `sub_482E80`), then the car keeps garage and stall from session to session; a car without a pit searches again at each placing. `PitOrderByQualifying` therefore only acts on a search made in a race (a weekend that starts with the race); the multiplayer redoes everything at the switch to the race (outside the port).
- **`PitGroupOrder`** (`sub_483220`): a line is only kept with a number from 1 to 3, a comma and a name; 52 at most; a line set aside takes no rank. `AE86CLUB.rfm`: 9 lines at 4, 6 or 8, 33 groups kept out of 42. A pit beyond the groups takes the number of rank 0 of the table, 2 without a group. `ReversePitOrder`: the table reversed as soon as the key is there and is not "False" ("0" included).
- **Championship** (`sub_4D9BA0`): the season's spinner bounds its value at each display, first to `Min Championship Opponents` (2 without the key), otherwise to `Max Opponents` (19), and writes it; the created season (`sub_4727F0`) copies this value. The two keys are looked for in the season's block first, then in the rFm (`sub_5BE880`, **M**).
- **Add AI** (`sub_4C2150`): outside a race, the vehicles of the session, player included (a Boot removes one), under min(`Max Opponents` + 1, 104) (**H**, the note's uncertainty lifted).
- **`[ALTGRID]`** (`sub_41CFE0`, `sub_41B4E0`, `sub_41E420`, `sub_489470`, `sub_4304B0`): a second grid, read like `[GRID]` (`GridIndex` 0 to 103 for both). At each session, the race's "start location" (the key of the start type: `StandingStartLoc`, `FormationStandingStartloc` or `RollingStartLoc`, GDB then rFm, 0 without); not zero, a cell that `[GRID]` gives is taken as it is in `[ALTGRID]` (a cell that `[GRID]` does not give stays extrapolated from `[GRID]`), and the AI of a race starts on this branch of the AIW: 1, the pit lane. Installed: Jacksonville500 and Orchard_Lake_Oval (`FormationAndStart=2`, `RollingStartLoc=1`), Joesville_Speedway (`RollingStartLoc = 1`) have two queues of 102 cells in the lane: their default start is **rolling, from the pit lane**. The 34 other installed AIW have only the header. The pit exit is red until the green, but "Exiting Pits Under Red" only targets a car marked as in the pits (`sub_560490`): not a car that left its cell; no AI is held at the exit light in the game.

**What the port does.**
- `ai_field.c`: `garage_search` (the search above, for the player and the AI), `group_pit`, `pit_share` (the game's table, reversed or not), `garage_held` (the places of the other cars of the session). The garage of each entry of the weekend is kept (`g_wk_pit`, `g_wk_spot`, −1 without); the player's too (`ai_player_garage`, called by `race_session.c` `to_start`). An entry without a pit searches again at each `ai_start` (each session); Add AI searches seeing the whole session; Boot frees the place. Before: each session redid the garages, with the three places of the pit whatever the group's number, then a pit without a car (the port's rule), and the race took the pit of the grid place.
- `race_start.c`: the player is set on its garage (garage 0 of pit 0 without a pit), its stall is that of its pit (`stall_pit`, pit 0 without a pit; before: the pit of its group even when its garage was in another); `race_can_add_ai` makes the game's comparison; the start location (`start_loc`) given to `track.c` at each session; the checks of the pit exit (`pit_lane_out`: exit closed, speed) only for a car that was in the pits.
- `rfm.c`: `PitGroupOrder` read like the game; `Max Opponents` and `Min Championship Opponents` of the `Season` blocks; `rfm_max_opponents`, `rfm_min_champ_opponents` (the season, then the rFm, then 19 and 2).
- `track.c`: `[ALTGRID]` (`g_alt`), `track_set_start_loc`, `track_start_loc`, the choice of `track_grid`; `ReversePitOrder` according to "False".
- `settings.c`: `settings_floor`, a lower bound tried before the upper one (`settings_get`); `apps.c` `champ_opponents_bounds` (at the opening of a series and at the choice of a season); `career.c`: the created season takes the bounded value; `apps_ai_count`: in a championship, the season's bound, not that of the rFm alone.
- `ai_field.c`, start: an AI leaves its cell (formation, green) on the branch of the start location (`start_branch`, `leave_slot`): from the lane, like a car that leaves its stall; no AI is held at the exit light (the hold, an adaptation of the port, is removed since 15 November 2026: "Car replacements (the game's rule)").
- Test journal: line `garages: player P/S slot:VEH=P/S …` (after `pits:`, and at each stage of `sessiontest`).
- No per-car table of fixed size, no draw, no new line of `port.h`; nothing in `rfpc`.

**What changes** (expected): the cars of the same group beyond the number of their pit (NSCRS06, Panoz, SRGrandPrix05, Lienz2006, ANY_DEV_ONLY: 1 per pit) go into the first free pit; `AE86CLUB` (9 groups set aside); the fields bigger than the garages (NSCRS06 at Brianza_JR, 63 opponents: 30 cars change); with `PitOrderByQualifying` (NSCRS06, Lienz2006), the race keeps the stalls of the practice; on the three ovals, the grid in the lane.

**Checks.**
- **Harness** (`build.sh`, `refs.sh` unchanged): `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`; 32 outputs identical to `refs_base` (`cmp`).
- **Step E** (`tools/simscan.py`): `phys_ai_ahead` reaches 32 functions, no write, the same reads; `ahead_item` as before (`exit_held` is only read by the controller).
- **PC** (copies of `rfpc` b4968ae, submodule at 7faf9c2 and on the branch, then, after the rebase, `rfpc` d548b90 with 217014e and the branch: same results; Headless; `race drive log walldrive simlog steps=1 nopad`; each test starts from the same copy of the profile, a test writing settings and options in its `UserData`):
  - **car by car**: an independent checker (`check_garages.py`, outside the repository: the spec's rule rewritten in Python, which reads the rFm, the AIW, the GDB and the `PitGroup` of each VEH, and replays the searches in the order of the slots) redoes the pit and the place of the player and of each AI of the `garages:` line: **0 differences over 17 tests** (OWChallenge06 9 and 20, RALLYWORLD4 9, AE86CLUB, Panoz, SRGrandPrix05, Lienz2006, ANY_DEV_ONLY and NSCRS06 12 at Brianza_JR; NSCRS06 63 at Brianza_JR: 54 garages, 10 cars without a pit; NSCRS06 40 and 63 at Jacksonville500: 43 garages; two `sessiontest`); its model of the old rule gives back the base's pits (`pits:` line) for all the series without `PitOrderByQualifying`;
  - **identical to the byte to the base**: OWChallenge06 9 and 20 and RALLYWORLD4 9 (garages unchanged), including 80,000 steps with `laps=10 yellow` and stops (27,972 and 13,320 lines); NSCRS06 12, AE86CLUB, Panoz, SRGrandPrix05, ANY_DEV_ONLY over 20,000 steps (garages changed, no stop nor retirement in this time); with `[ALTGRID]`, all these tests identical to those from before `[ALTGRID]`, and Essington_Long (`RollingStartLoc = 0`) identical to the base;
  - **differences explained** (first difference, car by car): Lienz2006 12 (step 1,200), NSCRS06 12 over 80,000 steps (step 33,780), NSCRS06 40 and 63 at Jacksonville500 without `[ALTGRID]` (steps 13,920 and 15,120; with it, from step 60: the grid in the lane): an AI retires and goes to its garage, that of its first placing (base: that of the pit of its grid place); NSCRS06 63 at Brianza_JR (step 18,660): an AI asks for the pits earlier (`pit` 0 → 1), its shared pit is no longer the same. Before that, the same lines;
  - **`sessiontest`** (NSCRS06, 12 and 63 opponents): Boot frees the place of the car (pit 1, place 0); the Add AI car takes it; the garages stay the same from the practice to the race; at 63, Add AI hidden when full, shown after the Boot, hidden after the addition;
  - **Jacksonville500** (NSCRS06 12, rolling start from the track, `laps=5`): the field starts from its cells in the lane (ai0 at (213.96; 68.19)), follows the lane at 80 km/h behind the safety car, joins the track, the green falls, and the race goes to the flag (step 26,280, 9 cars at the finish and 3 retirements; base, from the track: step 26,460, 10 and 2); with 40 opponents, flag at step 19,320 (base 20,340); `simlog` identical to the byte between `workers=0` and 2 and between two launches; the player is not disqualified;
  - Orchard_Lake_Oval: the formation stops, with the base on the track, with the branch in the lane (the known difference of this oval, apart); Joesville_Speedway and Essington_Long: the AIW is not read by the word `track=` (`aiw: keys not read, 0 points`), with the base too: not tried. Both settled since ("AI on ovals": the safety car trapped on the heel of a stall, and the AIW with null bytes).
- **Vita**: VPK built without a warning; `.bss` 8,615,564 bytes against 8,607,500 at 217014e (+7.9 KiB: the alternative grid 2 KiB, the keys of the 24 seasons of each of the 32 rFm 6 KiB). **Vita3K** (lock taken then given back; the profile's series, RALLYWORLD4, its `QUICK Opponents` at 29 brought back to 12; `race drive log track=Brianza_JR walldrive simlog steps=1 nopad opponents=12`, 4 min per test): VPK of 217014e and of the rebased branch: **2,236 `sim` lines identical to the byte up to step 10,320**; `prof work:` 3.881 against 3.900 ms per frame (34 and 38 blocks), AI (`prof:`) 0.577 against 0.548 ms: no slowdown; the `garages:` line passed to the checker: 0 differences (the player's pit 2, place 0; the next car of the same group, at 2, takes place 1 there, place 2 not being defined at Brianza_JR). The VPK of the rebased branch is left installed, `autotest.txt` removed. Two launches of the VPK from before the rebase had frozen at the loading (at two different places, without a message), not the following ones.

**What remains open.** The uncertainties of the spec (§6, **M**: the order of the first placings, the "current" season of the search for the keys, the file of `ReversePitOrder`); the formation of Orchard_Lake_Oval, which now starts from the lane (settled since: "AI on ovals"); a standing start from the lane (`StandingStartLoc` or `FormationStandingStartloc` not zero: no installed track; the return to the cell after the formation targets branch 0); the group names of more than 31 characters: settled since ("Race rules", third pass: 64 characters kept); the multiplayer.

### AI on ovals: safety car, AI failures, AIW with null bytes (15 November 2026, `spec_safetycar.md` §3.3.8, `spec_formation.md` §7, `spec_annexes_physique.md` §2.12 and its complement, `spec_circuits.md` §5.1)

Three defects of the port seen with the large fields of NSCRS06, all already there with 12 AIs.

**1. Orchard_Lake_Oval: the field stopped on the formation lap, the green never came.** The start there is rolling (`FormationAndStart=2`, `RollingStartLoc=1`): the safety car leaves from `[AUX]` 1, 12 m behind the first stall. `sc_place` took the point of the nearest branch, stubs included: the stub of the stall (point 1031, whose next point is itself). The safety car stayed there, in the lead and still; the leaders of the queue joined it on lap 0 and stopped behind it (following law, floor 5 m/s then hard cap), the whole field behind them; since the alternative grid (c6249e1), the field leaves from `[ALTGRID]` in the lane and stopped there, behind it. The game, at each exit (rolling formation or yellow), **clears the points** of the car and looks for them again: the pit exit takes the nearest point of **branch 1** (the lane), or the next one if the car has passed it in the point's direction (`sub_427C50`, `sub_41B170`); in formation, the reset of the following AI keeps the lane if the car is in the pits, otherwise the loop (`sub_42D560`: nearest point of branches 0 and 1, and 2 with `pitlanes` ≥ 2, on `wp_pos` with the height × 4; in the pits = point of branch 1 without a link to the loop; the game also looks at the vehicle's "in the lane" byte and breaks ties between close points by the route that contains the position: not ported, they give the same answer for the 77 installed `[AUX]`). That is what `sc_activate` does now (`near_on`, `pits_at`; `[Features] pitlanes` read by `aiw_lines`). The safety car goes down the lane at Vf, leaves it at point 295 (s ≈ 1,685 m), takes the lane again at the entry (s ≈ 1,947 m) and stops leading around s ≈ 2,860 m; the green follows. The same trap blocked the safety car **under yellow** on eight tracks (`[AUX]` 1 on a stub: Lienz_Foothills, Lienz_GP, Lienz_RHC, Mills_Long, Mills_Short, Orchard_Lake_Oval, Toban_Long_24, Toban_Short): the yellow did not end. Its line speed drops to 500 in the lane only after it has driven on the track since its pit request (`sub_42C020`, state 8): leaving its place through the lane, it keeps Vf (the port lifted the cap as soon as it was in the lane).

**2. Jacksonville500: almost the whole field retired.** The tests (`laps=4 yellow`) run a 4-lap race of a 500 event: with `Failure Rate` 2 (the default), the AI's failure timers are divided by s = (500·120/240 + 1)/(4 + 1) = 50.2, that is 438 s on average for an NSC engine. **That is the game's rule** (`spec_annexes_physique.md` §2.3 and §2.12): a short race wears as much as a two-hour race. What came from the port: the timers also ran **in the yellow queue**, whereas the game advances them only under green **and outside status 10** (`sub_59E800`); a few laps of yellow were enough to break everything. On top of that, the game's postponements, not ported: engine and gearbox give way only above half the limiter, the brakes only when braking (pedal of the call, `ai_pedal_brake`), brakes and suspension above 10 m/s, and a postponed failure is examined again every second (the port postponed it for good). The retirement reason is noted as soon as the deadline comes (`phys_ai_failures`, called with "green and status ≠ 10"). The number of AIs had nothing to do with it: 12 out of 12 retired too.

**3. Twelve tracks without any AI.** The AIWs of Essington_Long, Joesville_Speedway, Mills_Long, Mills_Long_Rev, Mills_Short, S_Heights_Long, S_Heights_Short, Toban_Long, Toban_Long_24, Toban_Long_Rev, Toban_Short and Toban_Short_Rev have 12 null bytes in the comment of their first line. `parse_aiw` (`track.c`), `aiw_lines` (`ai.c`) and the reading of `FuelUse` (`garage.c`) stopped at the first one: no grid, no pits, no AI path. They are read as blanks, as `race.c` already reads the `.cam` files.

**Checked** (windowless PC, `rfpc` d548b90, `race drive log walldrive simlog steps=1 nopad`, NSCRS06 and NSC06_01 unless stated; base = c6249e1, alternative grid included, built alongside; before the rebase, the same tests against 7faf9c2 gave the same conclusions):

| Test | Base c6249e1 | Now |
|---|---|---|
| Orchard_Lake_Oval, 12 and 20 AIs, `laps=10 yellow` | field left from `[ALTGRID]` in the lane, stopped behind the safety car standing still at stub 1031; no green, 0 laps | the safety car leaves its place at point 690, leads the field in the lane then on the track, stops leading at step 6,240, green at step 6,566; full yellow 1 → 6 → 0; 11 laps; 1 and 0 retirements |
| Jacksonville500, 12 AIs, `laps=4 yellow` | 12 retirements out of 12 (mechanical state 2, no damage) | 5, all drawn failures (s = 50.2; the laps of yellow make the race longer, 10 laps) |
| Jacksonville500, 20 AIs, `laps=10 yellow` | 7 | 1 (damage from a contact) |
| Jacksonville500, 12 and 20 AIs, `laps=4` | 2 and 1 | 3 and 1: drawn failures; a car with broken brakes or suspension now retires, like the game |
| Joesville_Speedway, 12 AIs (start from the track) | no AI (AIW with null bytes) | full race, no retirement |
| Mills_Short, Toban_Long_24, `yellow` | no AI (AIW with null bytes) | AIs present; full yellow, the safety car leaves its stub |
| Lienz_GP (Lienz2006), `yellow` | yellow stuck in state 2, safety car never back in | full yellow 1 → 6 → 0 |
| Joesville_Speedway (`form2`), Orchard_Lake_RC, Brianza_JR, Brianza_Oval, Essington_Long, S_Heights_Short (`form2`); Jacksonville500, Toban_Short_Rev (`form1`); Mills_Long, Mills_Long_Rev, S_Heights_Long, Toban_Long, Toban_Long_Rev (before the rebase) | — | full formations and starts, no AI stopped |
| OWChallenge06 at Brianza_JR, `form1`; `form2 yellow laps=8` | complete | complete, no retirement |

Identity of step E: `workers=0`, 2, 3 and 5 give `simlog` files identical to the byte (`tools/simlog_diff.py`); `tools/simscan.py query phys_ai_ahead`: no write. Harness: `wall` unchanged, 32 outputs identical to `refs_base`. Cost: the search for the points when the safety car comes out (once per exit), nothing per frame.

Test remarks: the retirements that remain are drawn failures (the game's sequence is fixed in a test: `ai11` breaks early in almost all of them, s allowing it) or hits against the still test car (`walldrive` drives only under green; at a rolling start, it waits on its cell while the field does its lap). At Lienz_GP with Lienz2006 (RallyWorld cars through the series filter), 9 AIs out of 12 go off in the first corners right from the start, base included: unrelated to these fixes, not studied here.

**Retirements at the 5 s checks, and the safety car broken down.** The game's 5 s checks (`sub_42B5B0`, `spec_stands.md` §3.6) stop at the side a car whose mechanical state is 2, which has no fuel left or which is missing a wheel; the port tested the fuel and the engine at each step and never the mechanical state (a car with broken brakes or suspension still drove): `retire_check` follows the game since 15 November 2026. The game excludes the safety car neither from the failures (preparation of the timers, slow update) nor from these checks, and it has neither status 10 nor a retirement status (`spec_safetycar.md` §4, point 4 and its complements). Broken, it parks at the side and stays there, in the lead: state 5 of the yellow passes to 6 only if it is inactive, the restart does not come and the race ends under yellow. Seen at Jacksonville500 over 4 laps (`laps=4 yellow`, s = 50.2, engine of the Hammer_PC 498 s on average): it breaks on the last lap of the yellow; before, it stopped on its line instead of the side (base included). With a race of normal length (s close to 1), the case does not arise. The rest of the steward (end of the race, flag under yellow) has not been read again for this case.

### Car replacements (the game's rule) (15 November 2026, `spec_replacements.md`)

**Finding** (user): cars "respawn" without the game doing it, mostly after a hit against a wall or another car. **Cause**: the port's `CrashRecovery` counted as a "wheel without ground" a wheel **off the ground** (the player: a tyre that does not touch; the AI: a wheel without a surface or more than 0.25 m from its surface). A car lifted for a quarter of a second by a hit, or resting on another, went back to its last sound pose, and at each check as long as it stayed resting there. The game counts a wheel **without a ground triangle under it**, searched without a limit downwards: a wheel in the air keeps its triangle.

**The game's rule** (`spec_replacements.md`, read in the exe; `sub_5A6E50` then `sub_5A0DA0`, every 0.125 s for the player and each AI):
- **A hit never replaces a car**: impulse and translation by the depth, nothing else ("Phase 1: collisions"); no position or speed safeguard after a hit.
- **`CrashRecovery`** (PLR, 3 by default):
  - bit 2: upside down (up axis below 0.5) and below 5 m/s for more than 4 s: stopped and put back on its wheels on the spot, heading kept, pitch and roll at 0, turned about the placement point R (`spec_placement` §3.3), **without being set on the ground**;
  - bit 1: S = wheels present **without a ground triangle** (player: the tyre's first probe, at the corner of the 3p mesh cell that contains the low point of the lens, from 0.1 m above the wheel's centre, when the tyre does not touch; AI: a triangle under the hub, at most 1.2 m above). Sound pose (position and **three angles**) every metre if S = 0, at least 3 wheels, up axis above 0.7071, more than 1 m/s and counter at zero; back to it, stopped, **exactly there** (without snapping to the ground), if S = all the wheels on two checks in a row or more than 24 checks with two wheels or more;
  - the reset stops everything (player: the whole full model, wheels and shafts; AI: body and wheels) and asks for neutral; engine, tyres, brakes, fuel, damage and failure timers stay as they are.
  - Only these trigger it: a car thrown beyond the edge of the ground mesh, fallen into a hole of the mesh, gone under the track, or upside down for 4 s.
- **`Vehicle Removal`** (PLR, 30 s; absent from the port until now): a racing car (status 0) that stayed below 2 m/s within 1 + 0.08 × 30 = 3.4 m of a same point, after the green, outside its service and more than 2 m from its garage, for more than 30 s, is put out of use (mechanical state 2, failure smoke off) if it is less than 7 m beyond the edge of the road or against a walled edge (`wp_dwidth` no wider than the road); **in a race**, it is set in its garage. The player is concerned only with `No AI Control` at 0 and the engine stopped (or a wheel missing); the supplied PLR has `No AI Control="1"`.
- The other replacements are session rules already ported: grid and formation (`spec_formation`), realignment every 6 s (`spec_drapeaux` §3.5), stall below 0.5 m/s (`spec_garage` §3.6), garage after a stop outside a race, after the finish or a retirement (`spec_stands` §3.10, `spec_erreurs` §3.7), safety car on `[AUX]` 1, Escape and monitor (garage, car repaired), Boot. The jacks of the pits are springs, not a move.

**Inventory of the port** (everything that moves a car at once; `reloc:` journal below):

| Replacement | Where | Game | Decision |
|---|---|---|---|
| `CrashRecovery` bit 1, player and AI | `race.c` `player_crash_recovery`, `ai_traffic.c` `crash_recovery`; `physics_ai_caps.c` `phys_wheel_surface` | yes | **fixed**: wheel without a triangle (before: wheel off the ground, and 0.25 m for the AI); pose and three angles given back without snapping (`phys_recover`) |
| `CrashRecovery` bit 2 | same | yes | **fixed**: turned about R, without snapping (`phys_recover_upright`); the AI is no longer prepared again (tyres, brakes, timers) |
| Net at −1,000 m (player brought back to the garage, car repaired) | `race.c` `race_update` | no | **removed** |
| AI held at the closed pit exit (state from before the step put back, dead stop) | `ai.c` `exit_held` | no (no AI held, `spec_nombre_adversaires` §6.5) | **removed** |
| Retired AI parked in the garage | `ai.c` (`garage-retired`) | yes, below 1 m/s | **fixed**: the port's condition "in the last quarter of a metre of the road" removed (a retired AI stopped on the road stayed there) |
| `Vehicle Removal` | `ai_traffic.c` `bot_removal`, `race_start.c` `player_removal` | yes | **ported** |
| Stall (`stall`), garage outside a race (`garage-stop`), at the finish (`garage-finished`), Boot (`boot`), cell (`grid-slot`), safety car (`sc-park`), Restart outside a race (`reset-command`) | `ai_pits.c` `begin_stop`, `park_home`, `ai_formation.c` `put_on_slot`, `sc_arrive`; `race_start.c` `player_to_slot`, `race_session.c` `to_start` | yes | kept |
| Placements at the start of a session (grid, garage, `[ALTGRID]`, Add AI) | `race_session.c` `to_start`, `race_start_drive`; `ai_field.c` `plant` | yes | kept (outside the journal) |
| Recovery modes of the AI (`rec=`: brake, reverse, set off again) | `ai_steps.c` `recover_step` | yes (`spec_erreurs` §3.5) | kept: they are manoeuvres, no move |
| Stop on the cell at the end of the formation approach (speed ≤ 0.4 m/s set to 0) | `ai_formation.c` `slot_approach` | stop at 0.5 m | kept |
| Pit jacks of the player | `physics.c` `phys_set_jacks` | springs | kept |
| Penetration correction of the 40 Hz pass | `physics_collision.c` `coll_pass` | translation by δ, without a cap | kept (no cap or safeguard in the port either) |

**Journal** (the port's tool): `ai_reloc_note` writes a line `reloc: N t=… who why=… from (x y z) to (x y z) moved … m` and what decided it (`wheels 4 without ground 4 checks 2 up 0.64 v 43.8`) for each car moved at once during a session (`player`, `aiN`, `sc`); kept by the steps' thread, written to `log.txt` with the test lines (`race_simlog_take`), without a test word. N counts all the notes of the session.

**Measurements** (windowless PC, rfpc 2c252e9, submodule on the branch, `steps=1 nopad`, sound at 2 %; same words before and after):

| Test | Before | After |
|---|---|---|
| Brianza_JR, RALLYWORLD4, 20 AIs, `walldrive` (5 min 30) | 277: the player (`crash-track`), of which 274 in a loop, one per second, after the hit | 3: the player, off the ground mesh ("wheels 4 without ground 4") |
| Jacksonville500, NSCRS06, 40 AIs, `laps=8` (11 min) | 19,681, of which 19,663 `crash-track` of 33 AIs (cars piled up after a pile-up, reset at each check) | 21: 3 `crash-track` (off the mesh), 2 `crash-flip`, 1 `removal`, 8 retirement garages, 6 stalls, 1 safety car |
| Jacksonville500, RALLYWORLD4, 20 AIs, `walldrive` | 1 `crash-track` (AI resting, wheels more than 0.25 m away) | 0 |
| Brianza_JR, NSCRS06, 20 AIs, `walldrive` | 1 `crash-track` | 1 `removal` (an AI stuck 30 s against the player, set in the garage) |
| Brianza_JR, 9 AIs, 12 AIs (NSCRS06), 20 AIs (AE86CLUB), 40 AIs | 0, 1, 0, 40 (a retirement, the finishes) | the same |

**Harness**: `sim.exe wall` unchanged (`highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`), 32 outputs identical to `refs_base`: the harness calls neither `CrashRecovery` nor `Vehicle Removal`; `phys_wheel_contact` (wheels off the ground) stays, for the harness's `aispin` mode only. **Step E**: `phys_ai_ahead` reaches the same 32 functions, no write (`tools/simscan.py`); the two rules run on the steps' thread, after the car's pass.

**Cost**: 8 times per second and per car, 4 ground probes at most (`track_height`, only for the player's wheels that do not touch), and for `Vehicle Removal` a distance; the nearest waypoint is searched for only beyond the 30 s without moving.

**Files**: `physics_ai_caps.c` (`phys_wheel_surface`, `mb_surface_under`, `phys_pose_angles`, `phys_recover`, `phys_recover_upright`, `phys_ref_point`, `phys_origin_for`, `phys_cg_world`, `phys_vehicle_removed`); `race.c` (`player_crash_recovery`, `player_removal`, the net removed); `ai_traffic.c` (`crash_recovery`, `bot_removal`, `ai_removal_near_track`, `exit_held` and the `held` state removed — the `aiN` line keeps `held=0` —, the garage of a retired AI, the journal).

**Open**:
- `Vehicle Removal` and the safety car: the port leaves it at the side (as `spec_safetycar`); the game might set it on `[AUX]` 1 after 30 s in a race (not read again).
- `Vehicle Removal` of the player: the game's interface state ("car removed", `dword_AB8AE0` = 2) has no equivalent in the port; the branch of the AIs that finished and stood still for 15 s is **ported since 16 November 2026** (failure smoke off; the byte is the driver, who leaves the car: `ai_driver_out`).
- The ground probe of the AI's suspension (`GROUND_REACH` 0.3 m above the hub; the game: the nearest surface at most 1.2 m above): **ported on 15 November 2026** ("Ground of the AI's wheels (the game's rule)"); the AI's `CrashRecovery` reads the triangle of each wheel's last pass, like the game.

### Contact between cars (the game's rule) (16 November 2026, `spec_contact.md` §16)

Read again in the exe (copy `p1_susp`): the general pass, the hull, the recording, the application, the correction, the AI's reaction, the sounds and the sparks. The spec keeps the rule in prose with its degree of certainty (§16); what follows is what the port does with it.

**What the game does, in short.**
- **General pass** (§16.1): at the 9th tick of 1/360 s, each car advances up to that instant, then each car does its collision pass in order: the safety car, then the field's list (the player first). A car that is hit takes its share at once in its 40 Hz state; the following passes already see it pushed.
- **Hull** (§16.2): the segments of A's feelers cut the triangles of the `CollTarget=True` meshes of B's **root instance** (neither its wheels, nor its wings, nor its debris), all LODs, `Render=False` included, placed by B's pose (origin of the model = CG + R·d, the d of the feelers). One-way test, point in the triangle through the dominant axis of its normal; the **last cut tested** stays (meshes in order, triangles in the order of the file's list). A car without a `CollTarget` mesh at its root cannot be hit.
- **Recording** (§16.4, §16.5): normal = face + 6 × direction of the CGs; wheel against wheel for the corner feelers against a car of the field (μ 0.35, point between the hubs); speeds of the two points (rotation and surface speed of a present wheel, about the car's x axis, without the steering); K = K_A + K_B (safety car: the other's effective mass alone); **the friction acts on the tangential relative speed**: no share along n, so no friction "bounce".
- **Mass and inertia at 40 Hz** (§16.6): Mass + 0.5 + penalty + 0.74 × litres; inertia of the HDV, without the tank.
- **Application** (§16.7): A takes +J e, B takes −J e (the sign of J changed in the recording: B's "last impact" keeps a negative magnitude), each its damage with |J| in its axes; the player receives the force 40·J for 9 steps; the safety car takes nothing.
- **Correction** (§16.8): A moves back by δ·m_B/(m_A+m_B), B by δ·m_A/(m_A+m_B), at once; the safety car does not move but its mass counts in the split.
- **AI's reaction** (§16.9): a damaged AI (mechanical state not zero) that is hit makes its stop decision again 5 s later, without waiting for the line; two draws of the game's `rand()` for a chat message (multiplayer only).
- **Sounds and sparks** (§16.10): sounds 45 to 49 at the volume (|J| − 1000)/4000; sparks at |t|² > 12.25 with half the sum of the speeds of the two points.
- **Player spared** (§16.11): `Invulnerability`, or pit lane **and** `Autopit`.
- **Flags +0x3429 and +0x3C74**: written by the pass, **read nowhere** in the exe (all the references of these offsets listed); **jolt** (+0xAC to +0xBC): its only reader found (`sub_548110` through `sub_548410`) throws the values away. Without effect: not ported.

**Ported** (`physics.c` unless stated):
- `spin.c`: while a race model loads, each `CollTarget` mesh of the root is read as game geometry (its file's triangle list, `gmt_need_geometry`), its vertices and its triangles kept in the model (`spin_body_hull`).
- `def_hull_take`: the hull of each definition (`VehDef`), vertices and triangles in the game's order, and a grid of the port over its box (cells of 0.1 m at least, 48 at most per side), each cell listing the triangles whose box touches it, in their order. `hull_cut` follows each segment from cell to cell and keeps the cut of highest rank: **the same triangle** as the test of all the triangles in order (checked on PC: 318 segments, 59 cuts, no difference; `simlog` identical to the byte with and without the grid).
- `phys_state_rival`: what the pass reads of the other car from its kept state (pose, speeds at 40 Hz, mass, inertia of the HDV, hull, wheels); `PhysRival.state`: the state where it takes its share at once (`kick_state`: impulse, last impact, damage, reaction; `coll_move`: its share of δ).
- `coll_pass`: the hull instead of the feelers' box; the game's selection (|S − p| + 3.2 m, at least R_max, plus R_max(B) + 0.1 m); wheel against wheel; speeds, effective masses and friction of §16.5; shares of §16.8; safety car; last impact (`phys_last_impact`); AI's reaction before the damage (`phys_set_contact_hook`).
- General pass: `phys_set_general_pass` (the player's 9th step calls `ai_general_pass`, which does the AI's tick: controllers, advance of all the cars, then the passes in the game's order, the player's at its place, `phys_player_pass`); `phys_step_ai_move` and `phys_ai_pass` split the call of an AI into advance and pass (`ai.c`).
- `ai_traffic.c`: `set_traffic` gives the other cars from their current state (`Bot.cur`); the safety car does its pass with `Safety Car Collidable`; `ai_contact` (stop decision at 5 s, draws); the AI's tick follows the player's steps when the player drives (`ai_update` no longer counts its time), otherwise its clock as before.
- Sounds: `TERRAIN_SOUND_CAR` (`track.h`) for the car recordings (the player's sounds 45 to 49, `race_sound.c` `hit_kind_of`); the AIs make their hits heard (`phys_take_hit`, `AiSound.hit_*`, `SoundOther.impact_*`, `sound.c` `veh_hit`).
- Sparks between cars (`fx_contacts`), speed of the sparks = half the speeds of the bodies' points.
- Fixed on the way (read again in the exe): friction on the tangential speed (walls too); axis of the wheel without the steering; mass + 0.5 kg; inertia of the HDV in K and Δω; `Invulnerability` touches only the player; the pit lane spares the player only with `Autopit` (and never an AI); `Pitcrew Push` without force beyond 8 m/s.

**Removed**: the feelers' box as the target (`box_hit`), the mass and inertia of the other car taken equal to those of the car doing the pass, half of δ for the player, the postponement of the impulses between AIs to the next step (`pend`, which now serves only for the impulses due outside the general pass).

**Harness** (`sim_coll.exe`, `-ffp-contract=off`):
- `wall`: `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.31 (wall -251.4)` instead of `0.183 m, 7 impacts, engine dead 0, -221.43 (wall -251.4)`. First hit 14,897 N·s instead of 15,728 (the friction no longer adds a normal share), one pass later the same corner, still against the wall, gives 1,105 N·s (8th impact), then the rear corner and the flank 5,903 and 9,681 N·s; engine intact, body flat.
- `refs.sh` against `refs_base` (4c8bb84): 27 outputs identical to the byte; 5 change, all hits: `wall`, `collide` (Hammer head-on: 44,035 / 43,991 / 67,667 N·s raw instead of 46,429 / 46,384 / 70,899, J = j_n, then the car stays at the wall instead of setting off again at 0.19 m/s), `collide_rt`, `hit`, `hit3nsc` (AI against a wall: same cause, and 0.5 kg).
- Contact between two cars (`carhit` mode of a local copy of `sim.c`, its hull the feelers' box): Hammer at 30 km/h into the back of another: nose and corners of A on the rear face of B, 4,201 / 4,201 / 6,506 N·s raw split into 1,833 / 1,833 / 2,839 (m_eff 525 and 813 kg: the two cars), then the two drive together at 4.0 and 3.8 m/s (plastic hit); at 60 km/h offset by 1.6 m: corner against corner, 12,564 N·s, the two cars take a lateral speed and turn.

**PC** (`rfpc` main 2119662 built against this branch in a copy outside the repository; `--Headless`, sound at 2 %):
- `race drive log simlog steps=1 nopad walldrive laps=1 track=Brianza_JR` (the profile's RallyWorld 4.0, AIs around the player who goes straight on): `simlog` identical to the byte between `workers=0` and `workers=2`; 94 recordings of the player and 38 of the AIs in 66 s, against the hulls (6,159 to 20,021 triangles).
- Cost of the pass (columns `co=` and `aic=`): 1.7 µs per pass of the player and 0.63 µs per AI pass on average, against 6.7 and 3.6 µs when testing all the triangles.
- `feeltest`: 2,565 VEH; 2,524 have a hull (12 to 48,005 triangles, median 2,332, 90 % below 5,784; AE86 2,332, its `AE86_shadow.gmt`); 41 have none (the 8 without a race model, and 33 GEN of RallyWorld without a `CollTarget` mesh at the root: in the game either, they cannot be hit).

**Vita3K**: Brianza_JR, the profile's GT ONE and 6 AI vehicles (hulls of 629 to 8,146 triangles, 183 to 337 KiB each, 1.8 MiB in all), `race drive log simlog steps=1 nopad walldrive laps=1 track=Brianza_JR`, 4 min, then the same words with the VPK of 4c8bb84:
- the player's car follows the same route as the base up to the first hit (the 2.5 s spin, full throttle in 1st, is in the base too), then hits the AIs and the walls: 630 recordings of the player, 185 of the AIs, no NaN, `up` at 1.00 all along;
- cost (columns `co=` and `aic=`): 35 µs per pass of the player (base 33) and 9.6 µs per AI pass (base 9.6); `prof:` line: `player` 1.64 to 1.67 ms per frame (base 1.67 to 1.70: the AI's tick driven by the player's steps is counted to the AI, `prof_sub`), `ai` 0.06 ms per car and per frame like the base. The console holds the hull at the price of the box: no line of `port.h`. The times of Vita3K are not those of the console.

**Approximated**: nothing any more since 16 November 2026 ("Detached parts and objects (the game's rule)", `spec_contact` §17):
- two cars cut by the same segment: the last one of the game's grid (§16.3), the search grid being ported;
- wheel centres for wheel against wheel and surface speed: the wheel point of the 40 Hz state (height of the multibody's suspension at each step for the player, fixed for the AI) and the tyre's effective radius (+0x29E4);
- AI's tick driven by the player's steps: the player's pose and speed at the 9th step, the clock of that step, the state of the race as the frame's logic left it;
- sparks byte (+0x17C4): the `BodySparks` of the cockpit info of each car (default 0), both are needed;
- an AI driving the player's car (`Toggle AI Control`) is spared by `Invulnerability` like the player (`pl_car`, "Toggle AI Control").

### Detached parts and objects (the game's rule) (16 November 2026, `spec_circuits.md` §10, `spec_contact.md` §17, `spec_collisions_joueur.md` §25)

Read again in the exe (copy `p1_susp`): the search grid (`searchgrid.cpp`), the free objects (`CollObjects.cpp`, `sub_444640`, `sub_443510`, `sub_4441B0`, `sub_441ED0`, `sub_558370`, `sub_558680`, `sub_558BF0`, `sub_559C50`, `sub_557A60`), the torn-off parts (`sub_5A5250`, `sub_445A50`, `sub_444220`, `sub_59B670`, `sub_590CB0`, `sub_5A8C90`, `sub_5A8B60`, `sub_5A1630`, `sub_593310`), the replay of the objects (`sub_441C90`, `sub_443D40`, `sub_445660`, `sub_5908E0`) and the scene reader for `Render=` (`sub_5DFD30`). The rule is in prose in the specs; what follows is what the port does with it. Four commits (titles translated): "Contact: sparks by BodySparks…", "Track collision in the order of the game's grid", "Free objects like the game…", "Detached parts like the game…".

**What the game does, in short.**
- **Search grid** (`spec_collisions_joueur` §25): 8 × 8 cells over the XZ extent of the fixed instances with the CollTarget bit; per cell, the awake ones (cars and woken objects, redone at each pass in the order of the list of awake ones), the sleeping ones, the fixed ones. A query goes through the cells of its square, x then z, each entry once. The cars enter the list of awake ones when their vehicle loads (`sub_480B90`) and leave it when it goes (`sub_481980`); a removal takes the place of the last one. The general pass at 40 Hz: controllers, advance of the cars, advance of the objects (`sub_4441B0`), pass of each car (cars and objects in the order of the grid), pass of the objects (`sub_441ED0`).
- **Track in the game's order** (§25): for a feeler, the cut kept is the **last** one met (first common cell, rank of the fixed instance in the scene, mesh, triangle in the file's list), after the instance's "minimax" sphere (descent on a lattice of 2 % of the file's radius, 25 steps at most) and its six slices beyond 75 points; all the `CollTarget` meshes of the instance count, those of a far LOD too.
- **Free objects** (`spec_circuits` §10): contact points taken from the largest mesh (the farthest from the origin, then the farthest from those already taken, 8 at most, pushed by (m/k)√2 + 0.015 m; the origin as point 0); a wheel has 9 points on its cylinder, which follow the bottom of the world. Ground at each evaluation: on the road (collision widths of the AIW point and its neighbours, minus the radius + 0.5 m), the HAT + `Sink` + 2 cm at the ends of the segments; beyond, the track's query. Sleep on |v|², |ω|², |F|²/m and |I⁻¹T|²; removal 30 s (`Debris Removal`) after stopping; objects against each other by segments against the other's `CollTarget` triangles (μ 0.25).
- **Torn-off parts** (`spec_contact` §17): in the damage of a recording (`sub_5A5250`), the front wing, the rear wing, the 12 `DEBRIS`, then the wheels, **each only if the race model has its instance** (`FWING`, `RWING`, `DEBRISn`, `LFTIRE`…, looked up by their whole name, `sub_590CB0`) and it is still on the car. Distance to the part's point (wing: in the y-z profile; a position (0, 0, 0) in the damage file = the pose of the instance, ~~the pivot of its last `MeshFile`~~ its origin once centred at the car's load: corrected on 23 November 2026, "Detached parts: what can come off, and the pieces' centring (the game's rule)"), load (1 − d²/R²) J_d against the threshold, draw under `Random`. A wheel is measured from its point of the 40 Hz state (`sub_593310`: the suspension's height). The part goes (`sub_445A50`, `sub_444220`): origin = car's pose × point + 0.2·ν; the car's axes; speed (2ν, 5 + 2ν, 2ν) (wing, wheel), 0.3 × the car's speed in addition for a `DEBRIS`; rotation = that of the car (+ the wheel's own rotation about x) + 2ν. The `DEBRIS` named by the wheel's `SuspIns` go with it, at half its speed + ν. The object takes the instance (values of the type and keys of the GDB, its contact points), **then the seven values of the damage file** (`xxxMassInertia`, `xxxCollParams`, defaults 10 / 1 / 1 / 1 / 2,500 / 60 / 0.7), an end of life at `Parts Duration` (PLR, 1,000 s), and enters the list of awake ones at once: the passes that follow meet it. Nothing is written to the replay at the launch; the replay has the part at its first stop, and the car loses it at the moment of the word of present parts (`sub_5908E0`). When a session restarts, the free parts of a car are removed from the world; on the return to the monitor, they stay.
- **`Render=` / `Visible=`**: options of a `MeshFile` line, for that mesh alone; ~~on the line of an instance, ignored~~: wrong reading, fixed on 18 November 2026 ("Invisible walls: `Render=False` on the line of an instance (the game's rule)"): `Render=` on the line of an instance hides the instance's meshes.

**Ported.**
- `physics_damage.c`: `impact_damage` follows the game's order and conditions (instance present, distance of the wheel from `wheel40`, the cut tried for every wheel within the radius, the one that has just gone included, only the player's one bursting); `part_launch` computes the launch state and gives it to the objects through `PhysObjects.launch` with the grid key of the damaged car (its own in its pass, the other's in `kick_state`, its own for a due impulse); `load_damage` reads the values of the parts; `phys_set_part_model` (race model: present instances, pivots, `DEBRIS` of the `SuspIns`) for the player at loading and for each AI vehicle (`phys_def_load`); `phys_parts_gone`, `phys_state_parts_gone`.
- `objects.c`: `obj_part_make` builds the object of a part like `sub_443510` then `sub_4418D0` (same object for the same part, at its place in the lists); `cb_launch`; the cell of its entry is that of the instance before the launch, like the game (its pivot on the car the first time); replay numbers per vehicle slot (car × 4 + wheel, × 2 + wing, × 12 + `DEBRIS`); at playback, a missing part is built from its car's instance; `objects_drawn_piece` for the drawing.
- `spin.c`: when a race model is read, the pose of each instance (pivot and axes of its last mesh) and, for each part, the vertices of its first mesh and the choice of the 8 contact points on the largest one (geometry only; `objects.c` makes the same choice again on these 8), their box and the farthest vertex (line `pieces that can come off:` in `log.txt`); a car is drawn without its gone parts (`spin_set_parts_gone`: the instance and its children; a wheel with its spindle; `ActivateInstance` / `DeactivateInstance` as soon as a part has gone); a part is drawn at the pose of its object (`spin_draw_piece`: the GMT's vertices turned by its axes, its LODs seen from the object), with its car's livery; its own shadow (`spin_piece_shadow`, `spin_shadow_draw_piece`). The visual simulation of the debris (`SpinDebris`, box with 8 corners, the port's collision values) is removed.
- `race_sound.c`: the source of the parts for the objects (`piece_source`: the model of the car of a grid key, its slot, its own shadow with `Shadows` ≥ 3 at the start); the mask of the gone parts of each drawn car (its physics, or the replay's word during a playback), of the shadows too; the parts of the frame (`capture_pieces`) and their drawing after the cars, in the view and the mirror; the replay's word of present parts for all the cars; the objects hooked up on all the tracks (before: only if there were objects in the scene).
- `ai.c`: `ai_parts_gone`, `ai_sc_parts_gone`, `ai_sc_body`.
- `track.c`, `spin.c`: ~~`Render=` on the line of an instance no longer has an effect~~ (regression: the collision walls of the scenes became visible; fixed on 18 November 2026, section below).

### Invisible walls: `Render=False` on the line of an instance (the game's rule) (18 November 2026, `spec_circuits` §10.8 corrected)

**The defect.** Since commit 5cb5d21 (16 November 2026, "Detached parts like the game…"), the port read `Render=` only on a `MeshFile` line. Yet almost all the installed scenes hide their collision walls and their triggers through a line of the instance: `Render=False VisGroups=(32)` alone on its line, before the `MeshFile` (Brianza_JR: `Collision_01` to `Collision_11`; Nürburg: 17 `Collision_NN`; RallyWorld: the `objc_N`, 95 scenes). Census of the 150 installed SCN (base game and RallyWorld): 122,935 instances in 134 scenes have `Render=False` on an instance line, all the scenes of the base game included; 103 `MeshFile … Render=False` lines; no `Visible=False`; no `Render=False` on the `Instance=` line itself; two after a `MeshFile` (triggers of `R-DESERT`); four hidden instances have a child (`skyboxi` → `Sky` at Peyregrosse and Targa Florio). The walls could be seen in the port's tests (the grey and blue walls that blocked the view from the grid of Brianza_JR). No installed car GEN (2,642) puts `Render=` on an instance line (on 18 November 2026; since 13 December 2026 a GT mod does: "A car's instance line without MeshFile: its keys read whole").

**What the game does** (read again in the exe, copy `p2_2`):
- `sub_5DFD30`, the reader of an instance block (SCN and GEN), reads each line: a line that has `MESHFILE` sets that mesh (`VISIBLE`, then `RENDER`: other than `TRUE` sets the mesh's flag 0x1000000, `TRUE` clears it); **any other line** sets the instance (`Pos`, `Orient`, `Moveable`, `Stamp`, `Billboard`, **`RENDER`**: other than `TRUE` sets the instance's flag 0x40000, `TRUE` clears it; `ReflectPlane`, `Planes`, `Special1/2`, `Actor`, `Response`). `VISIBLE` is read only on a `MeshFile` line. The reading of 16 November had seen only the first of the function's two references to `RENDER`. **H**
- A mesh keeps its instance (+0x15C, set when the GMT loads by `sub_5D4A10`); the test of a mesh against the view (`sub_5E6F00`) fails if its instance has the flag 0x40000: the mesh is not drawn, at every frame, whatever the order of the lines. The same flag is used to hide "the instance alone" when the sky hides it (`sub_5D2FC0(0, 0, 0)`, `spec_ciel` §3.2): the children, separate instances, stay drawn. The collision (`CollTarget`) does not depend on it. **H** (children: **M**, deduced from `sub_5D2FC0` and the per-mesh test)

**In the port**:
- `track.c`: an instance line with `Render=` sets or clears `unrendered` of the block; a `MeshFile` read afterwards is not drawn (collision, ground, shadow and object kept); when the block closes, the instance's meshes read before the line are hidden too, not those of the children. The `scene keys:` line of the journal counts these instances (`Render=False on an instance line N (not drawn)`).
- `spin.c` (`spin_gen.c` since then): the same rule for the GENs. Its `Render=` was found anywhere in the line's text until 16 December 2026, when one car's line that only holds the word inside another key hid its body: it is now read as the game reads every key ("A car's instance line without MeshFile: its keys read whole").
- Before 5cb5d21, the port also hid the children: the `Sky` of four RallyWorld scenes would not have been drawn.

**Checked** (PC, copy of `rfpc`, 1280 × 720 window, user's profile copied, sound at 2 %, words `race drive nopad camdrive=6 shotevery=3`, the same test with the build without and with the fix):
- Brianza_JR: `Render=False on an instance line 15 (not drawn)`, the 15 of the census; from the grid, the grey and blue walls that hid the grandstands and the pits have gone (15 to 28 % of the pixels change in the car's views, cockpit, TV cockpit, bonnet, chase); 196 → 195, 625 → 621, 608 → 602 draws per frame.
- BalcondeBizkaia (RallyWorld, test root with junctions to the game): 84 hidden instances, collision kept; nothing visible from the grid (0.01 to 0.2 % of the pixels).
- Simulation unchanged (the collision does not depend on the flag): see the checks at the end of the work item.
- Test words: `partlog` (with `walldrive`: every quarter of a second, the torn-off parts, their car, their pose); `aipart` (20 s after the green, AI 0 takes the damage of a hit of 20,000 N·s on the nose, without the push).

**Harness** (`sim_parts.exe`, `-ffp-contract=off`): `wall` gives `final x -221.35` instead of `-221.31` (same height, 8 impacts, engine intact): the wheel is measured from its point at 40 Hz (`v146` of `sub_5A5250`, the multibody's suspension height), the load of a near wheel changes, and so its buckle. `refs.sh` against the base of main 9b06187: 29 outputs identical; `wall` and `collide` change for this reason alone (checked: with the static hub instead, the 32 outputs are those from before to the byte), `collide_rt` for the 40 Hz wheel of the first commit. The harness has no model: its car has its four tyres (it lends the wheels), neither wing nor `DEBRIS`; no part goes off there.

**PC** (`rfpc` 9a7412e, copy outside the repository, `--Headless`, sound at 2 %):
- `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` (copy of the `runsmoke` folder): `workers=0` and `workers=2` identical to the byte. Against the reference of main 9b06187 (`log_ref_current.txt`): first difference at step 1,320, the player's car touches a cone through the objects' contact rule (a recording of 8 N·s; same difference at step 1,320 before the rebase, against main d281c23). Against the commit of the objects alone: first difference at step 2,040, one more awake object (the front wing of the player's car, an rTrainer, gone at the wall), then at step 2,160 the player's passes (6 recordings instead of 7): the wing lying there is an object the car meets, and the nine draws of the launch shift the damage's sequence.
- `partlog` (rTrainer, `rfm=OWChallenge06.rfm`): into the wall at 170 km/h, the two wings go (thresholds 1,900, draws 1.0); the front one bounces, turns over and ends upside down 4 m from where it left; removed 30 s after it stops; `workers=0` and `workers=2` identical to the byte. (Before the rebase on main, the same test hit the wall at 41 km/h: the front wing rose 0.3 m and landed flat 1.2 m further on in 1.4 s.)
- `aipart` (rTrainer, AI in rF3 `rF311.veh`): AI 0 loses its front wing, its two front wheels and `DEBRIS5` and `DEBRIS7` (their `FLSuspIns` and `FRSuspIns`), which rise, fall back and roll; a wheel stays awake 50 s (its hold), then is removed 30 s later; the AI, wheel torn off, retires (reason 6).
- Models: `pieces that can come off:` rTrainer 12 parts, 100 KiB of vertices kept; rF3 12 parts, 61 KiB; safety car (Hammer) 5 parts, 75 KiB.

**Vita3K** (lock taken, Brianza_JR, `race drive log track=Brianza_JR walldrive partlog aipart rfm=OWChallenge06.rfm simlog steps=1 nopad`, then the same thing with `cmd=#97@1`, the swingman camera; build rebased on main 9b06187):
- Models: `pieces that can come off:` as on PC (rTrainer 100 KiB, rF3 61 KiB, Hammer 75 KiB of vertices kept); `body 1 account: load heap +150 KiB`, `body 2 … +89 KiB`: the console holds them.
- AI 0 loses its front wing, a front wheel and the `DEBRIS` of its `SuspIns` (`aipart`); the player's car, at the wall, loses its front wing, its front left wheel and `DEBRIS1`: from the cockpit view, the front left wheel is missing from the car; from behind (swingman), the car stopped against the fence, the black wing lying in front of it can barely be made out (screenshot of the window). No crash, no GL error.
- Cost, once the emulator was back at 60 fps (during part of the test, the host held Vita3K's GPU at 11-12 fps, `swap` 82 ms; the VPK of main at the same time did the same): `perf:` 60.0 fps, `update` 1.6 ms, `draw` 2.7 ms; `prof:` `player` 0.49 to 0.50, `ai` 0.81 to 0.84, `draw` 1.90 ms (cars 0.37 ms, 14 draws of cars and parts) per frame; pass of the objects (`ob=`) 164 to 171 µs per second with 5 awake objects (0.003 ms per frame); passes of the player (`co=`) 29 µs, against the fence, 18 recordings per second; AI passes (`aic=`) 2 µs. Nothing to put in `port.h`. The times of Vita3K are not those of the console.

**Not ported, with the reason**:
- The draws of the launch (the game's table ν) and of the damage draw (table u) are the port's (`rnd01`): the table is shared with the effects, read at each frame; same law, other sequence ("The port's own draws"). Ported since: the game's shared tables ("Player physics: what remains of work item 10").
- The sound value of the instance's material (`sub_558980`, +320 of the material, 0.04 × (1 + 0.1 ν)): field not identified, no reading found that uses it.
- The axes of a part: those of the car through the game's angles (`sub_593310` then `sub_633D80`) come back to the car's matrix up to rounding; the port gives the matrix.

### A car's instance line without MeshFile: its keys read whole (the game's rule) (16 December 2026, `spec_shared` §2.2, `spec_modeles_voiture` §3.3)

**What the player saw** (the author, 16 December 2026): in Shift Street ("SSTR"), the Bugatti Veyron Grand Sport (`Bugatti_VeyronGS`) on track misses many parts. Seen in the port (Brianza_JR, chase, side, front and cockpit views): the body's shell over the cabin and the engine, the windows, the glass of the head and tail lamps, the outside mirrors gone; the paint skins, bumpers, wings, wheels and cockpit there.

**The cause.** The GEN's root block `SLOT<ID>` holds, after `MeshFile=WCCARBODY.gmt Render=False ...`, a line that names a mesh and its keys without the `MeshFile=` key: `bugatti_veyron_gs_collision.gmt Render=False CollTarget=true  HATTarget=False LODIn=(0.0) LODOut=(0.0)`. The port looked for `RENDER=` anywhere in an instance's line (`spin_gen.c` `gen_instance_line`, a text search) and found it inside the line's first key: it set the instance's `Render=False` (the game's instance flag, "Invisible walls: `Render=False` on the line of an instance (the game's rule)") and hid every mesh of `SLOT`, those before the line included: the 9 meshes the car draws there (`bugatti_veyron_gs_body_loda` and `_lodb`, `_lightglass`, `_lights_loda` twice, `_cpit_belt`, `_cpit_seats`, `_body_win_on_loda`, `_mirror_ext`), kept for the feelers only. The children of `SLOT` stayed drawn. The upgrades were not the cause: the tokens of the `<STARTUPGRADES>` ... `<STOPUPGRADES>` block (`<BODYSKIN>`, `<FWING>`, `<RBUMP>`, `<ROOFSPIN>`, `<COCKPIT>`, `<LFTIRE>`...) take the installed level of `Bugatti_VeyronGS_Upgrades.ini` (level 0 of each type, none being installed: "Single Color", "Grand Sport" wheels, "Closed" hardtop), every mesh they name is found, and the GEN uses no `GenString` token (its VEH's `GenString=` is empty); the `SearchPath` `<VEHDIR>rFactory\rFactory\Bugatti_VeyronGS\` names a folder that does not exist, which the game ignores (`spec_shared` §2.1).

**The game's rule** (`spec_shared` §2.2, read on 7 December 2026: the scene reader, `sub_5E0AF0` → `sub_5DDD60`; an instance's keys are asked of the same reader, `sub_5DFD30`): on a line of several `=`, the keys are read in order, the first from the line's start up to its `=`, a value up to the next blank, the next key from there up to its `=`; a key is taken only whole. That line's first key is `BUGATTI_VEYRON_GS_COLLISION.GMT RENDER`, no key of the game's: the line has no `MeshFile` key (it loads no mesh) and sets nothing on the instance. `SLOT`'s meshes are drawn.

**In the port** (`spin_gen.c`): an instance line's `Render=` and a `MeshFile` line's `Render=` and `Visible=` are read by the game's key rule (`gen_value` over `gen_key`, which `MeshFile=` and `MASFile=` follow since 7 December 2026: "The scene's window without a bound, and its keys as the game reads them"). The other keys of an instance's line (`Moveable=`, `VisGroups=`, `Pos=`, `Orient=`, `Instance=`) and of a `MeshFile` line (`LODIn`, `LODOut`, `CollTarget`, the shadows', `Reflect`) are still found in the line's text, unchanged. A text survey of the installation's 4,517 GENs (each line normalized as the game does; the game's key rule against a search of the text, at a word's start) finds no other line where `Render=` or `Visible=` is in the text but not a whole key; for the other keys, a few lines outside those a token starts (whose text is the token's value): `LODIn` / `LODOut` after a value cut by a blank (`HATTarget=FALSE (0.0) LODOut=(10.0)`, RallyWorld's `GTO.gen` and `corsa.gen`, 5 lines), `CollTarget` after a tab or on a line without the `MeshFile` key (17 lines), `Reflect` and `ShadowReceiver` (one line each), `} Instance=DEBRIS1` (7 lines of OrF_Historic's Escort and 911 GENs). Reading those whole would change a LOD, a feeler or a block, not a part hidden: left for a decision of their own (whether a tab ends a value is not in `spec_shared` §2.2). The tracks' scenes (`track_scn.c` `scn_find`: a key is a word without a blank before its `=`) were surveyed the same way: none of the installation's 311 SCN files holds a key with a blank in it (one `_output.scn` left in an SSTR car's folder does, read by nothing).

**The survey of every car** (`carsurvey`, with the census of each race model's meshes since the same day: "The trailer's tools (test words)", `partsurvey`; `tools/carsurvey_parts.py`; the test copy's root with every series of the author's installation, headless, sound at 2 %). The cars by series, those with a mesh read without being drawn by its instance's `Render=` (`off_inst`), before and after:

| Series (the survey's) | Cars | Meshes hidden by their instance's `Render=` (cars) | By their own line's `Render=` / `Visible=` | Lines without a `MeshFile` key | Meshes not found | Not read as a GMT | Window lines that found nothing |
|---|---|---|---|---|---|---|---|
| All Tracks and Vehicles | 1,287 | 337 → 337 | 1,241 | 0 | 1 | 0 | 4 |
| 1951 Formula One World Championship by ORM | 62 | 0 | 62 | 0 | 0 | 0 | 0 |
| F1 2000 RVR v1.1 | 23 | 0 | 23 | 0 | 0 | 0 | 0 |
| Flat6 Series by EnduRacers | 343 | 0 | 343 | 0 | 0 | 0 | 0 |
| OrF Historic GT & T.C | 927 | 0 | 0 | 0 | 0 | 0 | 19 |
| RALLYWORLD 4.0 | 1,977 | 0 | 1,974 | 20 | 0 | 15 | 31 |
| RALLYWORLD 4.0 Raid | 235 | 0 | 235 | 0 | 16 | 10 | 0 |
| SCC 2001, 2002, 2003 v1.3 | 148 | 0 | 148 | 0 | 0 | 0 | 0 |
| Shift Street Mod | 1,330 | **1 → 0** | 1,260 | 37 | 0 | 2 | 474 |
| Virtua_LM GTPC | 410 | 0 | 410 | 391 | 0 | 0 | 0 |
| WEC Series'24 - Rafael Beloto | 72 | 0 | 72 | 0 | 0 | 0 | 72 |
| All | 6,814 | 338 → 337 | 5,768 | 448 | 17 | 27 | 600 |

Only the Grand Sport changed (`tools/carsurvey_parts.py`, "cars whose counts changed": 1): its model's meshes drawn 48 → 57, its parts at 5 m 98 → 125, its meshes hidden by an instance 9 → 0. The 337 cars left with meshes hidden by their instance are a GT mod's (13 December 2026), whose GENs write `Moveable=True Render=False` on the line of an instance (`DETAILEDENGINE`, a second engine the game does not draw): a whole key, hidden as the game hides it. The other columns are the game's rules too, the same before and after: the lines a GEN token the car does not define opens (`<IF_LC182>MeshFile=...` of GTPC, `<ISRAIN>`, `<GEARSDISPLAY>`, `<MIN>` of Shift Street and RallyWorld: "The scene's window without a bound, and its keys as the game reads them") or whose `MeshFile=` has no value; the meshes a mod does not hold (a token left undefined, `<SPOTSON>` of RallyWorld's Raid cars, 51 files of one car) or holds in a form not read as a GMT; the `SearchPath` and `MASFile` lines whose folder or archive is not there, which the game passes over.

**Checked** (PC, the test copy, 1280 × 720 window, the author's profile copied, sound at 2 %; `race drive log track=Brianza_JR nopad rfm=Shift_Street.rfm veh=<VEH> opponents=0 steps=1 weather=0 wseed=7 starttime=780 raceshots=1,1,2` with `camfix=3 camfixnow` and `viewat=` for the chase, side and front views, `camfix=0 camfixnow` for the cockpit): the Grand Sport before (main efb94ade) and after: its body's shell, windows, head and tail lamps' glass and outside mirrors are drawn; nothing doubled or floating; the cockpit view the same. The three other Veyrons of Shift Street (`Bugatti_Veyron_01`, `Bugatti_VeyronSS`, `Bug_Veyron_83`), front and cockpit: the same pictures before and after (the first two to the pixel; `Bug_Veyron_83`'s differ by the HUD's page and the driver's head, the car the same: the author's profile, copied at each run, changed between the runs, as the Grand Sport's formation lap message shows), as their surveys say. The simulation's lines of the smoke runs are those of main (the change is in the model's load and the surveys only).

### What each cause of partsurvey is against the game (16 December 2026, `spec_modeles_voiture` §3.1, §3.4, §3.5, §4.3, `spec_shared` §2.2)

**What the player saw** (the author, 16 December 2026, after "A car's instance line without MeshFile: its keys read whole"): parts still missing on track, as the tyres of the Aston Martin Valkyrie of WEC Series'24 - Rafael Beloto (`Aston_Martin_Valkyrie_LMH`, `AMRVLMH.gen`). Seen in the port (Brianza_JR, chase, side, front and cockpit views): the four rims, discs and callipers drawn, no tyre around them.

**The Aston: the game's own LOD.** Each of the GEN's four wheel instances (`LFTIRE` ... `RRTIRE`) holds three tyres, one for each compound of its TBC (`amrvlmh_tyre_s24_lf.GMT`, `_m24_`, `_h24_`: Soft, Medium, Hard), each written `LODIn=(10000.00) LODOut=(600.0)`, then the rim and its blurred copy (`LODIn=(0.0) LODOut=(300.0)`) and the disc. The game keeps both values as the line writes them and draws a mesh only between them (`spec_modeles_voiture` §3.5): a range that ends before it starts is drawn at no distance. The game draws the rims and no tyre; so does the port, which keeps the values as the game does. Nothing in the game moves a mesh's LOD afterwards: the compound in use changes only the tread's image. The car's showroom GEN (`AMRVLMH_Spinner.gen`) writes its soft tyre `LODIn=(0.0) LODOut=(600.0)`: the showroom shows tyres, the race does not. Such GENs were written for a third-party plugin of the real game: Shift Street's F1 2014 writes its tyres the same way (its `<OPTION>` tyres at `LODIn` 0 and 125 m drawn, its `<PRIME>`, intermediate and wet tyres at 10000 and 10125 m never), its GEN marked "for RFE Plugin Series purpose only" and its TBCs "ready for RFE weather Plugin"; RFE's tyre plugin (by others, no longer kept) shows the tyre of the compound in use. What that plugin does is in no specification of this project, and the port does not invent it: drawing the compound's own tyre would be a port choice of its own, for the author to decide, its rule read from the plugin first. WEC's archive holds no plugin and names none.

**The census tells these parts apart** (since the same day: `partsurvey` and `carsurvey`, the cause `lod_never`, "LOD, drawn at no distance (LODOut not past LODIn)"; `spin_draw.c` `ps_part_cause`). Until then they were counted among the parts outside their LOD with "another level drawn (the game's LOD, not a loss)", their instance's rim being drawn: that is why the census of "A car's instance line without MeshFile: its keys read whole" did not show the Aston. The cars that hold such parts, by series (`carsurvey` before and after, every installed series; the other causes the same in both runs, this change being in the census only; since the port's choice `~Compound Tyre Meshes` of the same day, the compound tyres of WEC's hypercars and of Shift Street's F1 2014 to 2016 are drawn once mounted and the others counted apart, `cmp_other`: "Compound tyre meshes (port choice)"):

| Series (the survey's) | Cars | Cars with parts drawn at no distance (`lod_never`) | What those parts are |
|---|---|---|---|
| All Tracks and Vehicles | 1,287 | 24 | a GT mod's Porsche 997 RSR: a collision hull drawn by its line, `LODIn=(0.0) LODOut=(0.0)` |
| OrF Historic GT & T.C | 927 | 927 | each car's collision hull, written the same |
| RALLYWORLD 4.0 | 1,977 | 8 | the Peugeot 106's and the Fiesta hill climb's spot lamps and glows at `LODOut=(0.0)`; the Mini Cooper S's other levels of its mirrors |
| Shift Street Mod | 1,330 | 78 | the compound tyres of the F1 2013 to 2016 (`<PRIME>`, intermediate, wet); the collision hulls of its historic GTs and of a few others; the Evo VIII's exterior steering wheel; the Tron Light Cycle's tyres; the Tesla Model S's right rear calliper; low levels of skirts written `LODIn=(110.0) LODOut=(110.0)` |
| WEC Series'24 - Rafael Beloto | 72 | 36 | the hypercars' compound tyres, `LODIn=(10000.00) LODOut=(600.0)`, 12 parts a car: Alpine A424 4, Aston Martin Valkyrie 2, BMW M Hybrid V8 4, Cadillac V-LMDh 3, Ferrari 499P 6, Lamborghini SC63 1, Peugeot 9X8 4, Porsche 963 8, Toyota GR010 4 |
| The 7 other series (F1 1951, F1 2000, Flat6, RallyWorld Raid, SCC 2001 to 2003, Virtua_LM GTPC) | 1,221 | 0 | |
| All | 6,814 | 1,073 | |

The other causes of the census are the same in both runs (all the cars: lines without a `MeshFile` key 448, meshes hidden by their own line 5,768, by their instance 337, not found 17, not read as a GMT 27, window lines that found nothing 600, no race model 45); the parts outside their LOD at 5 m with no level drawn went from 3,985 cars to 3,975, with another level drawn from 207,353 parts to 205,478: those are the parts `lod_never` now names.

**Every other cause, against the game.** Each was read again in the executable on 16 December 2026 (not against the port: the rule cited for each), the census of every installed car giving the cars it touches:

- **A line holding `MeshFile=` that loads no mesh** (`no_mesh`, 448 cars): an unknown GEN token written before the key (`<IF_...>` of Virtua_LM's GTPC; `<ISRAIN>`, `<MIN>`, `<DEBRIS3>`, `<GEARSDISPLAY>`, `<...EXISTS>` of Shift Street and RallyWorld), which the car's upgrade file does not define at its installed level (a script over the installed upgrade files: the token is in none of the file's levels, or only in a level above the one installed). The game's rewriting has no token of the weather, the rain or the tyre compound (`spec_modeles_voiture` §3.1): the line becomes another key and sets nothing (`spec_shared` §2.2). Likewise a key with a tab and a slash before it (`/<TAB>MESHFILE=`, 8 cars) and a `MeshFile=` left without a value by a token whose value is `//` (5 cars: "No value, no key"). The game's rule; the port does the same.
- **A mesh not found** (`missing`, 17 cars): RallyWorld 4.0 Raid's 16 Samurai cars name in their VEH an upgrade file that does not exist (`Upgrades=samuerai_Upgrades.ini`), so their `<SPOTSON>` and `<WRCSPOTS>` are undefined and name meshes that do not exist (`unknown_token_SPOTSON...`); the pace car of the historic GT (`1968_Chevrolet_Camaro/Pacecar`, "All Tracks and Vehicles") names two archives that are not there. In the game a mesh it cannot load fails its instance, every instance above it and the GEN's reading, and the car is then drawn as the multiplayer's stand-in (`spec_modeles_voiture` §3.4, "A mesh that cannot be loaded"); a `MASFile` not found stops the GEN at its line (`spec_shared` §2.2). The port passes over the one mesh or archive: it shows more of these cars than the game, not less. Not changed (it would take these cars' models away in the port too): `docs/ROADMAP.md`, "A MAS or a mesh the game cannot load: the game stops reading the scene".
- **A mesh not read as a GMT** (`refused`, 27 cars): `207_FLAP1.GMT` (RallyWorld's Peugeot 207 S2000, 14 cars) and `wrc_spotlights_NO.gmt` (13 cars: RallyWorld's Raid and Group A6, Shift Street's UAZ), files of 744 bytes, a valid header, no primitive and no material library. The game reads their count of materials past the file's end (`spec_modeles_voiture` §4.3, **M**). Neither has a triangle to draw: no visible part either way.
- **A `SearchPath` or `MASFile` line that found nothing** (`absent`, 600 cars): `SearchPath` lines naming folders that do not exist (Shift Street 474 cars, WEC 72, RallyWorld 31, OrF Historic 19, "All Tracks and Vehicles" 1), which the game passes over (`spec_shared` §2.1); a `MASFile` not found (3 cars of "All Tracks and Vehicles", the pace car above among them), the roadmap's item above.
- **The parts outside their LOD at 5 m, the cockpit's own parts, the instances switched off, the meshes a `Render=` or `Visible=` hides**: the game's rules (`spec_modeles_voiture` §3.3 to §3.8), the port's the same.
- **The player's cockpit: a port's gap, corrected.** There the port measures no distance: its near LOD (`spin_car.c`, the driver's own cockpit and its mirrors, a detached piece's shadow) draws the meshes whose `LODIn` is 0, where the game tests each mesh's LOD from the eye (`spec_modeles_voiture` §3.8.6, difference 3). It drew a mesh of `LODIn` 0 whatever its `LODOut`, a `LODOut=(0.0)` included, which the game draws at no distance: Shift Street's Evo VIII drew its exterior steering wheel (`evo8_steeringwheel_loda.gmt`, `LODIn=(0.0) LODOut=(0.0)`) in the cockpit's own (`_cpit`, 0 to 2 m). The near LOD now leaves out a mesh whose range is empty, as the game's test does from any eye (`spin_internal.h` `part_near`). In the race GENs, 205 lines hold a mesh of `LODIn` 0 and `LODOut` 0 drawn by their line: 189 the collision hulls of the root `SLOT`, which the cockpit's view does not draw (`spec_modeles_voiture` §3.8.3, mode 1), the lamps' glows, helmets and debris, also off there, and 7 lines of 4 GENs, 13 cars of Shift Street, in instances the cockpit's view may draw: the Evo VIII's steering wheel (5 cars), the Tesla Model S's right rear calliper (3), the Tron Light Cycle's four tyres (4) and the Alfa Romeo Tipo 33's dummy front wing (1). The rest of difference 3 is left: 37 instances of the race GENs hold meshes whose `LODIn` is above 0 and at most 3 m and none of `LODIn` 0, which the port's cockpit never draws: 33 exterior steering wheels (`WHEELEXT` and two of other names), whose `LODIn` of 0.5 to 1 m is there so that they vanish near the driver's eye, as they do in the port; Shift Street's Hotrod's `ENGINE` (0.7 m; its cockpit holds its own engine), the Chevelle 454's passenger-side head and brake lamp glows (1 m) and the M23's steering column (3 m). Whether the game draws these four from the driver's eye depends on that eye's distance to each mesh's sphere: not measured in the real game, not changed.

The port loses no visible part the game draws, by any cause of the census; of the parts it shows that the game would not, the cockpit's are corrected, those of a mesh or an archive the game cannot load are the roadmap's.

**Checked** (PC, the test copy with every series of the author's installation, 1280 × 720 window, the author's profile copied, sound at 2 %; `race drive log track=Brianza_JR nopad rfm=WECSeries'24-RafaelBeloto.rfm veh=WEC25007_THOR.veh opponents=0 steps=1 weather=0 wseed=7 starttime=780 raceshots=1,1,2`, chase, side, front and cockpit views as in "A car's instance line without MeshFile: its keys read whole"): the Aston before (main 32e394fa) and after: the same pictures, rims and no tyres, as the game's LOD says (the chase, side and front views the same to the pixel; the cockpit's the same but for the formation lap's message, on screen in one run and not the other). The Evo VIII (`rfm=Shift_Street.rfm veh=EVOVIII_02.veh`): the chase, side and front views the same but for that message; in the cockpit's view, 330 pixels below the steering wheel's rim changed: the exterior wheel, no longer drawn with the cockpit's, hid the column's shroud there. The census of every car (`carsurvey`, headless) before and after: the table above. The simulation's lines of the smoke runs are those of main (the changes are in the census and in the cockpit's drawing); their `prof` lines, measured alone, the same within the noise (the steps 1.01 and 1.05 ms a frame, the drawing 0.28 and 0.29 ms, the code of the steps unchanged).

### Compound tyre meshes (port choice) (16 December 2026, `spec_modeles_voiture` §3.10)

**What the player saw** (the author, 16 December 2026): WEC 2024-25's Aston Martin Valkyrie without its tyres. The game draws none either ("What each cause of partsurvey is against the game"): each wheel instance holds one tyre per compound written `LODIn=(10000.00) LODOut=(600.0)`, for a third-party plugin of the real game. The author chose that the port shows them, as that plugin did, as a choice of its own.

**The rule read** (`spec_modeles_voiture` §3.10, with its sources: the installed GENs, the RFE Plugin Series' public manual and its tyre plugin's developer guide; the plugin's code not read, its package not downloaded). In a tyre instance (`LFTIRE` ... `RRTIRE`) such a mod writes one run of lines of one mesh per compound, in the order of the car's TBC; a raised run is an ordinary range with 10000 added to its `LODIn`; the first compound's run is the one the game draws just before them when there is one (Shift Street's F1 2014 to 2016: `<OPTION>`, then `<PRIME>`, intermediate, wet), else the first raised run (WEC's hypercars: soft, medium, hard). The sources say that the plugin keeps each tyre's compound and changes it at a stop, not how it picks the mesh: that the mounted compound's run is drawn with the 10000 taken off and the others are not is the GENs' reading alone.

**The choice** `~Compound Tyre Meshes` (`port.h`, PC 1, Vita 1; hidden from the launcher, the author's rule). At a car's load (`spin_load.c` `compound_tyres`, before `lod_chains`) each part of such a run gets its compound, the count of its instance's runs and its range once mounted, the run's levels chained as the game chains an instance's (`spec_modeles_voiture` §3.5); nothing else of the load changes, the game's ranges stay as written. At each draw (`spin_car.c` `part_lod_range`, `part_lod_ok`: the car's parts, their omni lights' lists, the tyres in the crew's hands, the shadow casters) a compound tyre takes that range while its compound is the one mounted on its wheel (`SpinWheels.compound`: the player's from `phys_wheel_compounds`, as `~Tread Per Wheel` reads it, each AI car's and the safety car's from its last tick, `ai_wheel_compounds`), and is not drawn while another is. A compound beyond the instance's runs, or the choice at 0, leaves the GEN's ranges: the game's. At a stop the tyre changes when the compound does, when the service starts (`phys_pit_tyre`), the moment the tread's image changes too, not when the port's crew puts each wheel on. A car drawn without its wheels' state (the showroom, the car tool) and the census mount the first compound. The simulation reads none of it.

**What changes, and only there** (`carsurvey` before and after on every installed series, `tools/carsurvey_parts.py`): 41 cars of 6,814, the others' counts the same in every column. WEC 2024-25's 36 hypercars draw their four tyres (12 parts a car drawn at no distance before; now 4 drawn, the first compound's in the census, and 8 other compounds' tyres, `cmp_other`); Shift Street's five F1 2014 to 2016 (its three 2014 Red Bulls, the 2015 and 2016 ones) draw as before the first compound's tyre, `<OPTION>`, and the 60 parts of their `<PRIME>`, intermediate and wet tyres once mounted. Shift Street's F1 2013 (`F1LRCLUB2013`) hides its other compounds otherwise (`LODIn=(400.00)` over a smaller `LODOut`, `<COMPOUNDn>` tokens): not this convention, left as the game draws it. Seen in the port (`carparts_work/captures`): the Aston Martin and the Porsche 963 on their medium tyres from the side, the front and behind; at a stop where the pit menu asks the hard compound on the front axle, the Aston's front tyres change from M to H when the service starts, the rear ones stay M; Shift Street's 2014 Red Bull goes from its red super softs to its yellow softs the same way. The tyre a crew man carries is the car's at that moment: the compound mounted, not the one taken off. Its cost is in the noise (the smoke's race run with the WEC series, the Aston and nine AI cars, twice each way, measured alone: the drawing 0.22 to 0.24 ms a frame before and after, the cars' 0.12 to 0.13 ms, 273 to 285 parts drawn; the simulation's lines the same).

### Free objects: the game's integration (the game's rule) (16 November 2026, night, `spec_circuits.md` §12)

The defect: with `walldrive`, `partlog` and `aipart` at Brianza_JR, parts flew off hundreds of metres and an object ended in the "not a number" state. Read again in the exe (copy `p1_susp`): the object's generic rigid body (`sub_623410`, `sub_623640`, `sub_6248A0`, `sub_624710`, `sub_634B20`, `sub_557810`…). The rule is in prose in `spec_circuits` §12.

**What the game does, in short.** The object carries its place, its axes, its speed and its **angular momentum L**; its rotation is always ω = R diag(1/I) Rᵀ L, never integrated for itself (no gyroscopic term). A step of 12.5 ms in two evaluations: half step from the kept state, then full step from that state with the forces of the middle; axes turned by the exact rotation of a vector, without making them orthonormal again; an impulse goes into the speed (J/m) and into L (r × J); an imposed rotation (launch, replay) gives L = I_w ω. No check of the step (the factor returned by `sub_623640` is thrown away). The corrected displacement segment (`sub_557810`) also writes the corrected place as the start of the next segment.

**Cause.**
- **"Not a number" state: a defect of the port.** The port integrated the rotation through Euler's equations (I⁻¹(T − ω × Iω)) and made the axes orthonormal again. With the very unequal inertias of the RallyWorld parts (1 / 0.5 / 1.5), the quadratic term made ω diverge after bounces up to infinity, then "not a number" (632 lines over 11 objects in one test). In the game, in flight, |ω| ≤ |L| / I_min.
- **Remaining fast flights: ~~the game's rule and files~~ the port's missing centring (23 November 2026).** The explicit midpoint at 12.5 ms is unstable for a contact point of small effective mass m_eff = 1/(1/m + |r × n|²/I) (c·h/m_eff > 2); the contact does take the point's speed v + ω × r (read in `sub_558BF0`). The reach r depends on the pivot of the part's GMT (the object's origin). Part whose pivot is on it (front wing of the rTrainer: reach 0.59 m, c·h/m_eff ≈ 0.28): stable. Part whose pivot is at the centre of the car: RallyWorld bodies (c·h/m_eff ≈ 3.4) and the **rear wing of the NSC** (`STK_E_Spoiler_01.gmt`, vertices 1.85 to 2.53 m behind the pivot; `RearWingMassInertia` 10 / 1 / 0.5 / 1.5, `RearWingCollParams` 3,600 / 65; m_eff ≈ 0.15 kg, c·h/m_eff ≈ 5.3): each bounce multiplies the normal speed~~, as in the game with these files. No setting of the port touches it~~. **Corrected on 23 November 2026**: the game centres these pieces at the car's load, their origin is never the car's centre; these flights were the port's ("Detached parts: thin pieces jumping, and the wheels' objects (the game's rule)").

**Ported** (`objects.c`): `ObjState.mom` (L); `obj_step` in two evaluations like the game (L advanced by the torques, ω drawn from L with the axes of the moment, `inv_inertia`); `turn` without making orthonormal again; `obj_hit` (speed += J/m, L += r × J); `set_spin` (L = I_w ω) at the launch of a part and at a replay event; L set back to 0 wherever the rotation is (sleep, stop, fall, removal); start of the displacement segment at the corrected place; sleep tests with the inertia of the axes after the step. **Safety of the port** (`obj_finite`): a state that would not be a number (only impossible file values: zero mass, inertia or stiffness) removes the object like a removal, counts it and writes it to the journal (`objects: N free object(s) whose state was not a number, taken away`); never seen in the tests. The per-object replay state (`rp_state`) of main is kept.

**Test words**: `partlog` also writes each awake object every quarter of a second (place, vertical axis, speed); `aipart` counts 1,200 frames after the green instead of a real time (it triggers without a window too).

**Measurements** (windowless PC, copy of `rfpc` with this repository as a submodule, sound at 2 %, Brianza_JR, `walldrive partlog aipart`, 20,000 frames):

| Series | Before | After |
|---|---|---|
| RallyWorld | 632 "not a number" lines (11 objects), up to 238 m/s | none; 27.5 m/s in one test, 332 m/s in another (bodies with a distant pivot) |
| rTrainer (OWChallenge06) | up to 45.5 m/s | 25.1 m/s; a wing lying outside the meshes falls and stops at −100 m/s (the game's rule) |
| NSC | — | 20.5 to 23.3 m/s; in one test, the rear wing set off again at 152 m/s after two bounces |
| SR Grand Prix, Lienz, Panoz | — | 18 to 25 m/s, 25.8 m/s, 31.6 to 34.3 m/s |

- Journals `workers=0` and `workers=2` identical to the byte (smoke, RallyWorld). Smoke against the reference of the time (71bdddc): first difference at step 2,340, the number of recordings at the wall (the panel and the cone that were hit keep their angular momentum: differences below the rounding).
- Harness: unchanged (no free object goes off there).
- Cost of the objects' pass (field `ob=` of the journal, per awake object): 17.8 µs per second before (rTrainer), 24.5 before and 19.6 after (RallyWorld), 18.4 after (NSC). Nothing to put in `port.h`.

### Detached parts: what can come off, and the pieces' centring (the game's rule) (23 November 2026, `spec_contact.md` §18, `spec_circuits.md` §10.6)

**What the user saw.** In the real game, pieces come off that never came off in the port, on every kind of car ("the series or the car should have no impact: every car has detachable pieces").

**What the game does** (read again in the exe, copy `p2_pit`: `sub_590CB0`, `sub_5D3370`, `sub_587D00`, `sub_442B20`, `sub_5893A0`, `sub_589310`, `sub_442A20`, `sub_5D2D20`, `sub_5D2DB0`, `sub_5A1630`, `sub_443510`; `spec_contact` §18):
- **What can come off** is the same for every car: the instances of the race model named exactly `FWING`, `RWING`, `DEBRIS0` to `DEBRIS11`, and the four tyres (with their spindles). No other name, no key of the VEH, the HDV or the damage file, no flag of a mesh makes a piece. The damage file only sets each one (threshold, draw, mass and inertia, contact values); a `DEBRIS` whose draw (`PartNRandom`) is 0 goes only with the wheel whose `xxSuspIns` names it. The port had this part right.
- **What the port missed: the centring.** At the car's load, each wing's and each `DEBRIS`'s instance is centred (`sub_587D00` → `sub_442B20`): its origin moves to c = 0.3 × the mean of the vertices of its first mesh + 0.7 × the centre of the box of its meshes of the best mark (LODIn 0, drawn, not `CollTarget`), and its vertices by −c. The damage measures the piece from that origin (a position of (0, 0, 0) in the damage file is the instance's position), and the free object the piece becomes is built about it (`sub_443510` recentres only the track's objects because the cars' pieces already were).
- The port took the GMT's pivot instead, which most mods put at the model's origin. Such a piece was measured from the **car's centre**: a hit at the nose or the tail, more than `RadiusMax` (1.6 m) from the centre, could never take it off, while a hit on a side near the middle could take off both wings at once.

**Ported** (`spin_pieces.c`):
- `piece_list` reads each mesh of a piece's instance list with its mark (`mesh_mark`, now shared with the feelers' generation), `piece_finish` centres the wings and the `DEBRIS` when the model is loaded, then takes the piece's own vertices about its new origin (its first mesh, the contact points' choice on its largest mesh, its box and farthest vertex). `phys_set_part_model` takes the centred origin as it took the pivot: the AI's cars as the player's.
- Port tools: the test word `parttest` (`feeltest` with a line for each piece of each car: its pivot, its centred origin, their distance to the body's sides, the point the damage reads with its threshold and draw); `aipart=X,Y,Z,J` (AI 0 hit at a car-space point with that impulse) and `plpart=X,Y,Z,J,T` (the player's car hit T seconds after the green, its bent wheels logged); `ai_test_part` takes the point.
- **Not ported**: a GMT with a turn R would make the game draw the centred piece c − R c away; no installed piece has one (census below).

**Census of the installed cars** (`parttest`, PC, 2,589 VEH accepted by the nine series; a car is counted under each series that takes it). Wings and `DEBRIS` that can go alone (draw > 0); "reached": a hit on the body's box can take it off, for a wing at its end of the car (the nose for `FWING`, the tail for `RWING`; the distance is measured across the side profile), for a `DEBRIS` on the nearest side; "J_d needed": the median impulse after the `Damage Multiplier` for such a hit (§17.4: within min(`RadiusMax`, `RadiusAdd` + `RadiusMult` J_d), load (1 − d²/R²) J_d over the threshold).

| Series | VEH (models) | wings, `DEBRIS` | going alone | point at the model's origin before | reached: before → after | J_d needed: before → after |
|---|---|---|---|---|---|---|
| AE86 CLUB | 72 (2) | 4, 12 | 16 | 16 | 12 → 16 | 20,018 → 15,609 |
| All Tracks and Vehicles (`ANY_DEV_ONLY`) | 2,589 (680) | 1,188, 1,111 | 2,176 | 2,069 | 1,049 → 2,174 | 5,752 → 2,680 |
| F1 2000 RVR | 23 (11) | 22, 44 | 22 | 22 | **0 → 22** | — → 2,126 |
| Lienz Festival 2006 | 169 (30) | 60, 74 | 134 | 134 | 76 → 133 | 5,418 → 2,814 |
| National Stock Car Racing 2006 | 34 (1) | 2, 4 | 6 | 6 | 4 → 6 | 13,534 → 9,090 |
| OW Challenge 2006 | 63 (9) | 18, 62 | 46 | 30 | 42 → 46 | 9,967 → 8,828 |
| Panoz | 72 (14) | 12, 44 | 56 | 12 | 51 → 56 | 2,573 → 2,587 |
| RALLYWORLD 4.0 | 2,177 (633) | 1,119, 920 | 1,994 | 1,949 | 915 → 1,992 | 5,710 → 2,680 |
| SR Grand Prix Season | 119 (5) | 6, 19 | 25 | 25 | 19 → 25 | 12,804 → 8,888 |

- The pieces each series' models have (number of models): AE86 `FWING` (bumper, spoiler and tow hook: its centre is at z −0.6 because the hook is at the rear), `RWING`, `DEBRIS1` (rear bumper), `DEBRIS2` (bonnet), `DEBRIS5` to `DEBRIS8` (suspensions, also with their wheels); F1 2000 `FWING`, `RWING` 11, `DEBRIS5` to `DEBRIS8` 11 (suspensions, draw 0: only with their wheel); NSC `FWING`, `RWING`, `DEBRIS1` to `DEBRIS4`; OW Challenge `FWING`, `RWING` 9, `DEBRIS0` to `DEBRIS11` 1 to 9; Panoz `RWING` 12, `DEBRIS6` to `DEBRIS11` 4 to 14; Lienz `FWING`, `RWING` 30, `DEBRIS1` 29, `DEBRIS2` 24, `DEBRIS3` 20, `DEBRIS4` 1; RallyWorld `FWING` 610, `RWING` 509, `DEBRIS0` to `DEBRIS11` 3 to 563; SR Grand Prix `FWING` 4, `RWING` 2, `DEBRIS1` to `DEBRIS9` 1 to 5. Every model has its four wheels; six models have no wing and no `DEBRIS` (the F1 2000's safety car, five of RallyWorld).
- No installed piece has a GMT with a turn.

**Crash tests** (PC without a window, Brianza_JR, `race drive log track=Brianza_JR walldrive partlog aipart simlog steps=1 nopad rfm=<series>.rfm`: the player's car goes straight on at full throttle into what lies ahead, AI 0 takes a hit of 20,000 N·s at its nose 20 s after the green; before = the same build without the centring):

| Series (player's car) | Before | After |
|---|---|---|
| F1_2000_RVR (Arrows A21) | nothing | AI 0: front wing |
| AE86CLUB (Levin) | nothing | AI 0: bonnet (`DEBRIS2`) |
| NSCRS06 | nothing | AI 0: front wing (air dam) |
| RALLYWORLD4 (GT ONE) | AI 0: right front wheel | AI 0: front wing and both front wheels |
| OWChallenge06 (rTrainer: pivots on the pieces) | AI 0: front wing; player: front wing at the wall | the same |
| SRGrandPrix05, Panoz | nothing (thresholds 2,400 to 23,000 N·s out of reach of these hits) | nothing |
| Lienz2006 | player: rear wing at the wall | AI 0: front wing; player: front wing and `DEBRIS2` at the wall |

- F1 2000, AI 0 hit by 30,000 N·s at its right front hub (`aipart=-0.71,0.30,-1.11,30000`): before, both wings (measured from the car's centre, 1.15 m away in profile); after, the front wing, the right front wheel and its suspension `DEBRIS7`. At its left front hub: before both wings, after the front wing alone.
- The player's car (F1 2000, `plpart=X,Y,Z,30000,3`, 3 s after the green): at its left front hub, the front wing, the left front wheel and its suspension `DEBRIS5`; 0.1 m behind its right front hub, the front wing, the right front wheel and `DEBRIS7`; before, both wings for these two hits, nothing for hits at the rear hubs.

**Checks.** Harness (float and PC, against `refs_base` and `refs_pc`): 32 outputs identical in each (the harness's car has no race model: no piece). PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other and to the reference (the rTrainer's pieces have their pivot on them: its front wing moves by 1 cm). `parttest` costs nothing at run time: the centring is done once per model load.

**To check in the real game** (the reading leaves no doubt, but these hits show the rule at once): the F1 2000 nose-first into a wall at about 80 km/h must lose its front wing (the port before: never); a hit on the side at the cockpit must leave both wings on (the port before: both could go); an AE86 hit at the tail must be able to lose its rear bumper (`DEBRIS1`).

### Bent wheels: the turn of the bend (the game's rule) (23 November 2026, `spec_annexes_physique.md` §7.5, `spec_multicorps.md` §6.5)

**What the user saw.** In the real game, after a hit, the steering can be bent: the car pulls to one side and the steering wheel has to be held turned to go straight.

**What the game does** (read again in the exe, copy `p2_pit`: `sub_5A5250`, `sub_5728A0`, `sub_56BA40`, `sub_569640`, `sub_6349D0`, `sub_633E90`; `spec_annexes_physique` §7.5):
- The only thing that bends the steering is the bent wheel of the damage (`sub_5728A0`), already ported (`physics_damage.c` `impact_damage`, `physics_multibody.c` `mb_bend`): within the damage's radius, a wheel whose load passes `WheelBend` without coming off takes θ = 5° × min(1, (load − `WheelBend`) / (`WheelDetach` − `WheelBend`)), at a phase φ = u π: its toe σ sin φ θ (σ = + for the wheels 0 and 3, − for 1 and 2) and its camber cos φ θ, each held within 10°; past 0.015 rad in all, the retirement reason 4. No rack, no steering wheel's centre, no key of the HDV or of the suspension file: the thresholds are the damage file's. Only a car of the player's physics (control type 0) bends; an AI car never does, nor the player's car handed to the AI.
- **The turn**: the wheel's three angles are a rotation vector (x, toe, camber), turned in the carrier's own axes, the same for the four wheels, and the carriers' axes are not mirrored. As sin φ ≥ 0, a bent front wheel always toes in and a bent rear wheel always toes out; the camber's sign is the draw's.

**The port's defect.** `mb_bend` turned the left wheels by (0, toe, −camber) and the right ones by (0, −toe, camber): a bent right front wheel toed out and a bent right rear wheel toed in, the opposite of the game; the cambers had the other sign on the left. A car with a bent right front wheel pulled to the right in the port, to the left in the game.

**Ported** (`physics_multibody.c` `mb_bend`): the rotation vector (0, toe, camber) as the game's, on both sides. The AI keeps no bent wheel (the game's rule, unchanged).

**Tests** (PC without a window, Brianza_JR, `race drive log track=Brianza_JR walldrive plpart=X,0.23,-1.46,8000,4 simlog steps=1 nopad rfm=OWChallenge06.rfm`: the rTrainer driven straight on at full throttle and without steering takes 8,000 N·s at a front hub 4 s after the green, a bend of 2.8° in toe, its front wing gone; the place and heading 2 s later):

| Hit | Before | After |
|---|---|---|
| none | z −272.1, heading (−1.00, −0.04), 94.7 km/h | the same |
| left front hub (toe +0.048 rad) | 9.1 m to the right, heading turned 23° right | the same (the left wheel's toe was right) |
| right front hub (toe −0.048 rad) | 6.0 m to the **right**, 13° right | 9.0 m to the **left**, 27° left |

**Checks.**
- Harness (float and PC): 31 outputs of 32 identical to `refs_base` and `refs_pc`; `collide` changes from its second pass on (the Hammer's head-on hit at 150 km/h bends both front wheels; the right one now toes in: the contact impulses after it differ by 1 or 2 N·s, the end is the same: 15 impacts, y 0.102). `wall` unchanged (−222.82 (−252.9), PC −222.40 (−252.6)).
- PC smoke (`OWChallenge06`): 0 and 2 workers identical to the byte; against the reference, first difference at step 4,980 (the player's car, an rTrainer, has its wheels bent by 1° at the fence at 30 s, `sev=0.10`: the right ones now turn the other way, and its path moves until the collision pass of the player counts five tests fewer, `co` 922 → 917).

**To record in the real game** (telemetry plugin): an F1 2000 or rTrainer on a straight at a steady 100 km/h, hands still, then the same after a hit on the right front wheel and after one on the left front wheel (enough to bend it, not to tear it off: a wall at 40 to 60 km/h on the wheel), each time 5 s of straight line: the steering angle needed to go straight (`mUnfilteredSteering`), the yaw rate and the front wheels' lateral forces. The game's rule says: both hits make the car pull away from the hit wheel's side.

### Detached parts: thin pieces jumping, and the wheels' objects (the game's rule) (23 November 2026, `spec_circuits.md` §10.6, §12.4, `spec_contact.md` §18.3)

**What the user saw.** In the port, a suspension torn off an F1 2000 started jumping in every direction.

**Reproduced** (PC without a window, Brianza_JR, `race drive log track=Brianza_JR walldrive partlog aipart=-0.70,0.30,1.95,30000 simlog steps=1 nopad rfm=F1_2000_RVR.rfm`: AI 0, an F1 2000, hit by 30,000 N·s at its right rear hub 20 s after the green; before = without the centring of "Detached parts: what can come off, and the pieces' centring (the game's rule)"): the right rear wheel and its suspension `DEBRIS8` come off; the suspension lies still 2 s, then sets off at 20, 43 m/s, flies 27 m high, lands, goes on and ends under the track (−379 m). With the player's car hit at the same place 4 s after the green, its suspension went through the track at once. The front wing of the same car, torn off by a hit at a front hub, flew to 392 m at 153 m/s.

**What the game does with a free object** (`spec_circuits` §10, §12; read again for this item: `sub_443510`, `sub_442B20`, `sub_58B2B0`): its contact points are 8 vertices of its largest mesh, the farthest from its origin then from each other, pushed out by (m/k)√2 + 0.015 m; mass, inertia, spring, damper and friction from the damage file; the ground and the sleep as ported on 16 November 2026. The port does all this as the game. What it did otherwise was **the origin**: the game's object is its instance, centred at the car's load (wings and `DEBRIS` on 0.3 × their first mesh's mean + 0.7 × their box's centre, tyres on their box's centre plus `WheelOffsets` in x); the port's was the GMT's pivot, the car's centre for most mods.

**Why a thin, long piece jumped.** The explicit midpoint of the objects (h = 12.5 ms) is unstable at a contact point whose effective mass m_eff = 1 / (1/m + |r × n|²/I) makes c h / m_eff > 2: each contact multiplies the normal speed (`spec_circuits` §12.4). With its origin at the car's centre, the F1 2000's rear suspension (`DEBRIS8`, a thin arm, `Part8MassInertia` 9 / 1 / 1 / 1, `Part8CollParams` 3,600 / 65) had its points up to 2.16 m away: m_eff ≈ 0.21 kg, c h / m_eff ≈ 3.9. Centred, its points are 0.37 to 0.70 m away: m_eff 1.7 to 4.0 kg, c h / m_eff 0.2 to 0.5, stable. The same for the wings (F1 2000 front wing: 2.21 m and 8.1 → 0.81 m and 1.2). A piece whose origin is at the car's centre also lies on points far from it and slides through the track where the ground changes (`spec_circuits` §12.4, "object resting on its origin").

**The wheels.** The tyre's own vertices were taken about the GMT's pivot (the model's origin for the F1 2000, the AE86 and most of RallyWorld) while its object, launched at the hub, takes its nine points on a cylinder about its origin: a wheel torn off such a car was drawn 1.3 to 2 m beside the object that rolled, and the cars met the wheel's first mesh there. 2,576 of the 2,720 tyres of the 680 installed models move by more than 5 cm with the centring (census, `parttest`).

**Ported** (`spin.c`): the centring of the wings and `DEBRIS` (previous item) makes the objects' origin; `piece_finish` centres the tyres too, on their best meshes' box and the cockpit info's `WheelOffsets` (read with its four values, `load_cockpit_info`). Nothing changes in `objects.c`: the object takes its piece's vertices about the new origin. The tool `parttest` gives each piece's farthest vertex from its pivot and from its centred origin.

**Tests** (same words, `aipart=` at the given hub, 100 s; max: the largest speed and height above its start, then where it rests):

| Hit (F1 2000) | Before | After |
|---|---|---|
| AI 0, right rear hub | wheel 10.8 m/s; suspension 83.5 m/s, 27 m high, ends under the track | rear wing 15.3 m/s; wheel 13.7 m/s, 2.2 m; suspension 30.5 m/s (kicked by the next car), 4.6 m, rests on the track |
| AI 0, right front hub | both wings: the front one 153 m/s, 392 m high, the rear one under the track | front wing 24.7 m/s, 11.3 m; wheel 15.6 m/s; suspension `DEBRIS7` 16.1 m/s, 2.7 m; all rest on the track |
| player, right rear hub, 4 s after the green | wheel; suspension under the track at once | rear wing (the draws fall otherwise) |
| player, left front hub, 3 s after the green | both wings | front wing, wheel and suspension `DEBRIS5`, resting until an AI car kicks the suspension at 44 s |

- Every series (`walldrive partlog aipart`, the nine series): no state that is not a number; every piece ends at rest on the track, except a `DEBRIS2` of the Lienz car torn off at 205 km/h against the wall at the end of the straight, which flies over the barrier and falls (its pivot was on it already: not this change; outside the scene's collision meshes nothing holds an object, `spec_circuits` §12.4).
- Pictures of the before and after (the port's window, the swingman camera) were taken for the user.

**Checks.** Harness (float and PC): the 32 outputs identical to the previous item's (the harness has no model). PC smoke (`OWChallenge06`): 0 and 2 workers identical to the byte, identical to the previous item's (the rTrainer's tyres have their pivot at their centre).

**Not ported**: the spindle the game centres with its tyre (the port draws the spindle with its wheel, from the model's measures; nothing reads its instance's origin).

### Deformation of the cars: the game's rule, every car (the game's rule) (23 November 2026, `spec_deformation.md`, `spec_contact.md` §11)

**What the user saw.** A Hammer (SR Grand Prix) crashed at Montreal: its nose crushed, the headlights' meshes left floating in front of the car, and some pieces not taking part in the hit. This item ports the game's deformation; the lights and the other pieces that do not follow are the port's choices of the next items ("Deformation of the cars: the lights and the other parts follow the body (port choice)", "Deformation of the cars: a more realistic dent (port choice)").

**What the game does** (read again in the exe, copy `p2_pit`; the rule in prose in `spec_deformation.md`, which corrects `spec_replay` §16.4 and `spec_circuits` §8 no. 10):
- **Every car** is dented, at each damage of a contact record past `AeroMin` (`sub_5A5250` → `sub_58FB40`), the player's and the AI's: v = the impulse's direction × √min(1, `VertMult` a), at the record's point.
- **What deforms**: the meshes of the instances the damage file names by `DeformableInstance` (`SLOT` the root, the wings and `DEBRIS` mounted and visible, any other name exactly under the root), every LOD, the root's `CollTarget` hull included; their children and every other instance (lamps, mirrors, a front clip, an interior…) stay as they are. Read on every line of the file, whatever its section.
- **The dent** (`sub_58A830`): each vertex closer than ρ = |v| + 0.12 m to the point (its current place) moves by (1 − d/ρ) v, then is brought back within its limit around its rest place (the **smallest** of `DefaultLimit` and the `RestrictionLimit` of the spheres that hold its rest place, both 1 m when absent), then each force field sphere puts a moved vertex that entered it back on its way from its rest place, at the sphere (at its rest place when it started inside). Every vertex then takes its normal again: its rest normal at its rest place, else the sum of the normals of the faces it took at the load (its mesh's faces within 5 mm of it, facing away from its instance's origin, 7 at most), made unit.
- **The list** (`sub_58CD40`): 20 operations per deformable instance, by time; an identical one (its nine values) is not added; a full list loses a redundant repair, else its **smallest** dent. A time that goes back (a replay) makes the body again from rest with the operations kept.
- **Repairs**: a pit stop's repair (messages 5, 0 and 5, 1) undoes the whole deformation (type 1), whatever its level; the restart of a session empties the lists (`sub_590210(1)` → `sub_58FAF0`); the return to the monitor keeps the dents, and its message (1, 8), read back by a replay, trims them to 7.5 cm (type 2). (Corrected on 28 November 2026, "The car repaired back at the monitor (the game's rule)": type 1 is the trim to 7.5 cm, the stop's; type 2 the full repair, the reset's, whose message (1, 8) is handled live: back at the monitor the body is whole.)
- **The contact reads the dented hull** (`sub_5DD440`, `sub_5DC880`): the other cars' segments meet the moved vertices of the `CollTarget` mesh; each triangle's plane keeps the normal of the load, its plane goes through its first vertex as it is now.
- **The replay's message** (1, 7) is written for every car (no test of the player: corrects `spec_replay` §16.4).

**What the port did** (until this item): only the player's car, within the damage's radius (up to 1.6 m) with a falloff (1 − d²/R²)², the force fields pushing radially, no normals made again, no list, the limit the smallest sphere's even above `DefaultLimit`, `DeformableInstance` names matched as prefixes in `[VERTEX]` only, the hull never dented.

**Ported**:
- `deform.c` / `deform.h` (new, common, built with the harness too): the damage file's vertex keys (squared as the game keeps them), a vertex's limit, the list (insertion, removal, the plan of a time: what to do again and from where), one operation on a set of vertices (dent, full and partial repair), the force fields' vertex lists. Each vertex moves by its own place, its rest place and the operation only: two meshes or two copies of one place (a seam) always move together.
- `physics_damage.c`: each car with a grid key (the player 0, the safety car 1, the AI car i 2 + i) keeps its hull's list and, once dented, its own copy of the hull's vertices and of the port's grid over them (`DentHull`, made again after each operation, given back at rest); `hull_cut` and `hull_tri` read a rival's dented vertices (its grid key) with the plane's normal of the load. `impact_damage` dents every car (point in the hull's frame: less the CG plus `pf_d`); `phys_repair_body` (the player's and the AI's pit repair) does the full repair (since 28 November 2026 the trim to 7.5 cm, type 1; the full repair is `phys_body_reset`'s). Every operation also goes to a queue the caller takes (`phys_take_dent`); `phys_dent_clock`, `phys_dent_clear`, `phys_dent_time`, `phys_dent_stats`. Only the steps' thread runs the damage: the AI's parallel passes never reach it (`tools/simscan.py`).
- `spin.c`: the model keeps the rest of its deformable parts (their CPU mesh), each vertex's limit, its force fields' vertices and the faces of its normal (`DentPart`, `dent_prepare`); each car drawn with the model (by its draw id) keeps its list and a copy of each part a dent moved, written into a buffer of its own (`DentCar`, `dent_run`, `dent_normals`, `dent_upload`): the car is drawn, its shadow cast, the beams and shadows it receives projected from that buffer, and the suspension it pulls starts from it. The model's own buffers never change. A model loaded again does each car's list again (`dent_reload`). `spin_car_dent`, `spin_car_dent_time`, `spin_car_dent_clear`, `spin_dent_report` replace `spin_car_impact` and the vertex reset of `spin_car_repair`.
- `race_replay.c`: the steps take the field's operations at the end of each step (`dents_take`): the replay's message (1, 7) for every car (its slot), the player's HUD places, the drawing's queue; the main thread hands the queue to each car's body before its views and brings every body (and hull) to the time drawn (`dents_frame`: a replay going back rebuilds them); a new session clears them (`dents_clear`); the return to the monitor writes (1, 8) (`replay_body_trim`; since 28 November 2026 `body_reset`, which also applies it live); the playback applies (1, 7), (1, 8) and the repairs (5, x) to the car of their slot.
- `port.h`: `~Deform AI Cars` (PC 1, the game; Vita 0: the AI cars' meshes are not dented, their hulls are).

**Not ported, with the reason**:
- The game's prefilters of the hull test (each mesh's and each triangle's sphere of the load against the sphere of the set of segments, `sub_5DC660`) can leave out a dented triangle whose cut lies beyond its sphere of the load: the port walks its grid over the dented vertices (the cut kept is the game's last one otherwise). The sphere of the set of segments is not read.
- The time of a repair read back (5, x) or of (1, 8): the message's memory, undefined in the game; the port takes the message's time. (Corrected on 28 November 2026: the time of (1, 8) is its 4 bytes, the reset's clock; only (5, x)'s is undefined.)
- The fourth value of a vertex the game restores with its normal (+24): no effect found.

**Checks** (PC, 23 November 2026):
- Harness (float and PC, against `refs_base` and `refs_pc`): the 32 outputs identical in each (`wall` −222.82 (−252.9), PC −222.40 (−252.6)): the harness's cars have no grid key, nothing is dented there.
- PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other and to the reference: the player's rTrainer is dented 19 times at the walls, and no car meets a dented hull in that run.
- `tools/simscan.py`: `phys_ai_ahead` reaches what it reached before (the counters `g_tq_*` of `track_ground`, already listed); no function of the dents.
- Builds: the VPK and the PC without a warning; `tools/check_build.py` passes (deform.c joins the harness's sources, `tools/simtest/build.sh` too).
- A frontal hit on the Hammer at Montreal (`plpart=0,0.5,-2.1,30000,2`: 0.43 m of dent), seen from the swingman camera: before, the whole front within 1.6 m pushed in smoothly; after, the game's dent within 0.55 m of the point, the hood's edge pushed in, and the headlight's unit (instance `HlightDS`, which no damage file names) standing out in front of it, as in the user's picture of the real game.
- Cost (PC): a car's dented hull, its copy and its grid, 63 KiB (rTrainer) to 105 KiB (Hammer); a dented car's drawn copies, 100 to 250 KiB of CPU and 120 to 580 KiB of GPU buffers; an operation on every part of a car about 0.07 ms (1.26 ms for 19 operations of the smoke, normals and buffers included); the models' tables (their deformable meshes kept on the CPU, the limits, the normals' faces) 0.9 to 1.2 MiB per model (the Hammer's own tables 202 KiB). The `prof` lines are unchanged.
- The Vita (estimate, not measured on the console): with `~Deform AI Cars` 0 only the player's model keeps its tables (the CPU mesh it already kept, and 200 KiB more for the Hammer), and only the player's car its copies (about 0.25 MiB of heap and 0.2 to 0.6 MiB of GPU memory); an operation about ten times the PC's time, under a millisecond, at the frame of a hit only. With 1, each opponent model would keep about 1 MiB more (12 opponents of 3 to 6 models: 3 to 6 MiB) and each dented car its copies: the heap cannot spare it, hence 0.

### Deformation of the cars: the lights and the other parts follow the body (port choice) (24 November 2026)

**What the user saw.** A Hammer crashed at Montreal: its nose crushed, the meshes of its headlights left where they were, floating in front of the car; and pieces that take no part in some hits.

**The game's rule** (`spec_deformation` §7): the dents move only the meshes of the instances the damage file names by `DeformableInstance`. No installed damage file names a lamp (`HLIGHTDS`, `HLIGHTPS`, `BLIGHTDS`, `BLIGHTPS`, `REVERSELIGHT`, `RAINLIGHT`, `WARNINGLIGHT`: the lamp units and their glows); the Hammer's `FRONTCLIP` (its bumper and grille), `MIRRORS`, `DOORHANDLES`, `UNDERSIDE`, `CAR_INTERIOR`, `ROLLCAGE`, `SEATS`, `BACKFIRE` are not named either. They keep their place while the body around them goes in: a hood crushed behind an intact bumper, a lamp standing out of a crushed wing.

**Census of the installed cars** (test word `denttest`: `parttest` with a line per model on what the deformation does with each instance; PC, the 676 models of the nine series):
- dented by the game: `SLOT` 676, `FWING` 634, `RWING` 547, `DEBRIS1` 508, `DEBRIS0` 91, `HELMET` 48 (their damage file names it), the other `DEBRIS`, `EXHAUST` 19, `FRONT` 14, `RBUMP` 10, `SSKIRTS` 7, fenders;
- lamps the game leaves: in 663 models (`BLIGHTPS` and `BLIGHTDS` 646, `HLIGHTDS` 609, `HLIGHTPS` 602, `RAINLIGHT` 75, `REVERSELIGHT` 71, `WARNINGLIGHT` 3);
- other parts the game leaves, in 675 models: `BACKFIRE` 632 (the exhaust's flame), `HAWKSLIGHT` 433, `EXTDRIVERBODY` 183 (RallyWorld's driver seen from outside: no name of the game's driver, it follows), `DEBRIS2` 99, `DEBRIS1` 68 and `DEBRIS3` 52 (pieces their damage file does not name), windows 29, seats, interiors, engines, roll cages, mirrors, dashboards (74 names in all);
- not followed (the port's rule below): the tyres and their spindles (676), the steering wheel 675, `COCKPIT` 672, `DRIVER` 422, `HELMET` 154, `BODY` 68, the suspensions the wheels pull.

**The port's choice** (`spin_dent.c` `dent_follow_prepare`, `dent_follow`; `port.h`):
- `~Lights Follow The Body` (PC 1, Vita 1): the lamps' instances follow the body; `~Parts Follow The Body` (PC 1, Vita 1): every other instance the damage file leaves, but the wheels and spindles, the spare wheels, the steering wheel, the wipers, the driver (`HELMET`, `BODY`, `ARMS`, `DRIVER`), the cockpit's own instance, the suspension the wheels pull (`SUSPENSION`, the `xxSuspIns`), the instruments; `~Follow Rigid Radius` (0.35 m): the size under which an instance moves whole.
- **Vertex by vertex**: each vertex of a follower takes the move of the four body vertices nearest its rest place (the meshes of LODIn 0 the game dents), weighted by 1 / (d² + 1 cm²): it stays on the body under it, with the body's limits and force fields.
- **Whole** (an instance whose sphere's radius is under `~Follow Rigid Radius`: a lamp unit and its glow, a mirror, a handle): the 32 body vertices nearest its centre carry it; its move is the rigid one that fits theirs best (Horn's unit quaternion, by power iterations from no turn): turned and carried, its shape kept, its normals turned.
- A follower's normals are made again as the game's (the faces of its mesh); the drawing only: the simulation, the hulls, the replays are the game's. The idea of parts carried by the body's points around them comes from Rigs of Rods (its "props", placed on three nodes, and "flexbodies", whose vertices follow the nodes near them: docs.rigsofrods.org, the truck file's format); no code was taken.

**Tests** (PC, Montreal, the Hammer, `plpart` hits of 30,000 N·s (0.43 m of dent) on the grid, the swingman camera; the same build, the two choices at 0 and at 1; pictures of the window only, kept outside the repository):
- At the middle of the nose: at 0, the hood is crushed behind an intact orange bumper and grille; at 1, the bumper and the grille go in with it.
- At the left headlight (x 0.62, y 0.62, z −2.05): at 0, the lamp unit stands out of the crushed wing, glossy and whole; at 1, it goes in and turns with the wing, as the user expected.

**Cost** (PC): the followers' tables, 4 body vertices and weights per vertex (32 bytes) and the faces of their normals: the Hammer 48 parts of 5,787 vertices, 193 KiB more (395 KiB in all); the rTrainer 9 parts, 1,117 vertices. A dent's work on a car with its followers, 0.10 ms instead of 0.07 (the smoke: 19 dents, 1.91 ms instead of 1.26). The Vita: the player's car only (`~Deform AI Cars` 0), about 200 KiB of tables and the copies of the parts that moved: kept at 1. The simulation does not change (smoke identical to the byte to the reference, 0 and 2 workers).

### Deformation of the cars: a more realistic dent (port choice) (24 November 2026)

**The game's dent** ("Deformation of the cars: the game's rule, every car"): a cone, each vertex within ρ = |v| + 0.12 m of the point moved by (1 − d/ρ) v; its tip makes a point at the hit and a fold at its rim; every dent adds its move (a car rubbing a wall sinks by the sum of its touches, up to `DefaultLimit`, 1 m); a hit on a nose makes a round dimple around the point, the rest of the nose untouched.

**The port's choices** (`deform.c` `deform_apply` with a `DeformRule`, `spin_dent.c` `dent_rule`; the drawing only: the collision hulls, the replays and the simulation keep the game's dent):
- `~Dent Falloff` (PC 1, Vita 1): the weight (1 − s²)² of s = d/ρ, a bell: flat at the point and at the rim, the panel pushed in round and meeting the rest of the body without a crease. Over a flat panel it moves the same volume as the game's cone (both average a third of the move over the disc of radius ρ). 0: the cone.
- `~Dent Crush Along The Hit` (PC 2, Vita 2): a vertex further along the push than the point (deeper in the car) counts as twice nearer along the push: a nose hit head-on shortens behind the point, as a crushed front does (its structure folds along the hit), instead of a dimple; across the push the reach stays ρ. 1: the game's sphere.
- `~Dent Folds` (PC 0.25, Vita 0.25) and `~Dent Fold Length` (0.12 m): the weight times 1 + 0.25 cos(2π a / 0.12 m), a the vertex's place along the push: the ridges of crushed sheet metal across the hit (a panel that buckles folds in waves a hand wide), at most a quarter of the move. 0: none.
- `~Dent Yield Memory` (PC 1, Vita 1): a vertex goes along a dent's push only as deep as that dent asks, less what it already is: bent metal yields again only past its deepest load, so a car rubbing a wall keeps a dent as deep as its hardest touch instead of the sum of every touch (the game's limit still applies). 0: every dent adds its move.
- Every rule is a function of the vertex's own place, its rest place and the operation only, as the game's: two copies of one place (a seam, two LODs, a lamp's vertex on the body's) always move together; the list, the limits, the force fields and the normals stay the game's.
- Ideas read, no code taken: the plastic beams of Rigs of Rods (a beam pushed past its deformation threshold changes its rest length for good; docs.rigsofrods.org) and the notes of SLRR REV (`docs/deformable-physics.md`: a beam's rest length changed only past its yield strain, the plastic strain kept as the part's damage; `docs/car-crash-demo.md`): the yield memory is that rule for a vertex alone, without beams.

**Tests** (PC, Montreal, the Hammer, `plpart` at the middle of the nose, 30,000 N·s, 0.43 m of dent; the same build, the four choices at the game's values and at the port's; pictures of the window only, kept outside the repository): the game's dent is a V notched into the hood's middle, a sharp crease at the point and at its rim; with the port's rules the nose goes in wider and round, shortened behind the point, the hood rippled across the hit, the bumper and the grille (followers) with it.

**Cost**: one cosine more per vertex reached and a few multiplications, and more parts reached by a crush along the hit: the PC's smoke, 19 dents, 2.19 ms instead of 1.91 (124 buffers written instead of 71), about 0.12 ms a dent; no memory more. The simulation does not change (smoke identical to the byte to the reference, 0 and 2 workers).

### The deformation's suspension and hub (port choice) (24 November 2026, `spec_deformation.md` §10)

**What the user asked.** That the suspension and the hub move on a big hit, up to a wheel that locks when it did not come off (step 2 of the deformation's work; step 1: "Deformation of the cars: the game's rule, every car").

**What the game does** (read again in the exe, copy `p2_pit`: `sub_5A5250` and its calls, `sub_5728A0` and its four callers, `sub_57B3F0`, `sub_57B5F0`, `sub_59B670`, `sub_59B3C0`, `sub_569640`, `sub_569260`, every access to the wheel's fields they write; the rule in prose in `spec_deformation` §10):
- A hit moves no hub. For the wheels, the damage calls only the puncture, the bent wheel and the tearing off; nothing touches a mounting point, an arm's or a link's length, the rack, a spring, a damper, a bar or a brake.
- The bent wheel ("Bent wheels: the turn of the bend (the game's rule)") turns the player's wheel on its carrier, toe and camber; the wheel's place on the carrier stays the carrier's point along its axis. The AI never bends a wheel; its one suspension failure is the `Failure Rate` timer's (`spec_annexes_physique` §2.12), never a hit.
- A wheel torn off has its links disabled, no tyre and no brake on its axle; a repair with the suspension puts it back and gives back its toe and camber. Nothing else of the suspension is to mend.

**The port's choice** (`port.h`; 0 the game exactly, the bent wheel and the tearing off kept as they are and added to):
- `~Hub Damage` (PC 1, Vita 1: the user's request; a few values per wheel, no cost found on either machine): a hit near a wheel that stays on, on the player's car and the AI's, measured as the game measures its bend: x = (load − `WheelBend`) / (`WheelDetach` − `WheelBend`), here not held to 1 (x = 1 is the hit that can tear the wheel off). No new draw of the game's tables: the game's sequence of draws is unchanged.
- `~Hub Damage From` (0.5): only the part a = x − 0.5 of a hit moves the hub: a big hit, past half the one that can tear the wheel off (the one that bends it by 2.5°); under it the game's bend is the hit's whole damage.
- `~Hub Shift` (0.1 m per unit of a; 5 cm at the hit that can tear the wheel off) and `~Hub Shift Limit` (0.1 m): the hub shifted on its carrier along the push across the car's floor, for good: a wheel pushed back shortens that side's wheelbase, pushed in narrows the track.
- `~Hub Turn` (6° per unit of a) and `~Hub Turn Limit` (8° each): the hub turned about the hit's moment about it, (r × n) / max(|r|, the tyre's radius), r from the hub to the hit, n the push: a hit beside the hub's axis turns it in toe (a push back outboard of the hub toes the wheel out, inboard toes it in), one above or below it in camber (a hit from the side above the hub tips its top in). Added to the game's bend, in the same rotation vector.
- `~Hub Drag From` (0.75) and `~Hub Lock From` (1): the hub's set (0.5 plus the sum of its hits' a) past 0.75 rubs: a torque against the wheel's spin growing from 0 to the full pedal's brake torque of that wheel at 1; past 1 the wheel is locked (one hit that could have torn it off and left it on, or several big ones). The rub is not the disc's: it does not heat it.
- The player's car (`physics_damage.c` `hub_hit`, `physics_multibody.c` `mb_bend`, `mb_hub_place`, `physics_damage.c` `hub_drag`): the shift moves the carrier's point of the wheel's ball joint (and the wheel to it at once, so that the joint's return does not jerk it); the turn goes into the bend's rotation; the rub into the wheel's brake capacity (the transmission's lock holds a locked wheel whatever the drive). The legs, the arms and the rack keep their points: the wheel moved on its upright.
- The AI cars (their own model): the wheel's point of each pass moved by the shift (wheelbase, track), the wheel turned by the hub's toe (its steering angle), the rub or lock against its spin; its tyre has no camber, so the camber is drawn only. An AI car whose hub moved has to pit (mechanical state 1, as with a lost wing, reason `hub` in `mechlog`); its stop mends it.
- Any repair at the pits mends the hubs with the body (`phys_repair_body`, whatever the level, as the game's dents); the pit menu's damage line offers the repair once a hub moved (`phys_body_damaged`); the repair's time stays the game's.
- The drawing (`race_replay.c` `hub_draw`, `spin.c`): the full physics' wheels already stand where the moved hubs hold them, their spindles with them; a car drawn with the AI's model or a replay takes the shift, the toe and the camber from its car's history. The pulled suspension (`susp_vbo`) follows the moved hub along the car and its turn too, where the game's pull follows the wheel across and up only. `follow_inst_ok` keeps the spindles out of the body's followers: they go with their wheel's transform, hence with the moved hub (the spindles are the hubs' meshes: 1,256 of the 1,263 installed tyres have one).
- The replay: each change of a car's hubs (a hit, a repair) is the port's event (class 7, `REPLAY_EV_HUB`, 100 bytes, which the game ignores); every car keeps its history by time (`race.c`), so a replay going back shows the hubs as they were; a file's events are read at once when it opens.
- Test words: `hublog` (every quarter of a second, the player's car and AI car 0 as drawn: wheelbases, tracks, the front left wheel's centre, the wheels' spins, each moved hub, rubbing or locked; in a replay too); `plpart=X,Y,Z,J,T[,DX,DY,DZ[,N]]` (the push and N hits at once) and `aipart=X,Y,Z,J[,DX,DY,DZ]`.

**Tests** (PC without a window, Brianza_JR, `race drive log track=Brianza_JR walldrive simlog steps=1 nopad hublog mechlog rfm=<series>.rfm`, `plpart` 4 s after the green, the car at 68 km/h in second, the hit pushing back at the front left tyre's front outer corner; the place 2 s later; before: the same build with `~Hub Damage="0"`):

| rTrainer (OWChallenge06) | The game (0) | The port (1) |
|---|---|---|
| no hit | heading (−1.00, −0.04), 94.7 km/h | the same |
| 10,000 N·s (x 0.71) | heading (−0.87, 0.49), 92.8 km/h (the game's bend: toe in 3.5°) | (−0.89, 0.45), 93.1 km/h; hub back 2.1 cm, toe out 0.38° |
| 12,000 N·s (x 0.94) | (−0.85, 0.53), 92.2 km/h | (−0.99, −0.15), 85.8 km/h; back 4.4 cm, toe out 0.79°, rubbing 531 N·m: the dragging front left pulls left against the bend's pull right |
| 2 × 11,000 N·s | (−0.84, 0.54), 91.7 km/h | (−0.99, −0.16), 85.9 km/h; back 6.5 cm, locked: its spin 0 while the others turn at 95 to 101 rad/s; wheelbase left 2.220 m, right 2.286 m |
| 11,000 N·s from the side above the hub (0.86, 0.37, −1.46), pushing in | (−0.85, 0.52), 92.4 km/h | (−0.99, 0.15), 84.6 km/h; front track 1.280 m instead of 1.315, camber 1.07° top in, rubbing 276 N·m |
| 14,000 N·s | the wheel torn off (the game's draw) | the same |

- F1 2000 (F1_2000_RVR), 8,700 N·s at its front left: the hub back 2.8 cm, toe out 0.60°, rubbing 250 N·m; two hits: back 5.7 cm, locked (spin 0, the right one 44 rad/s). Its run at full throttle spins on the grid in first gear (no traction control), so the heading is not a measure there.
- Hammer (SRGrandPrix05), 41,400 N·s: back 3.0 cm, rubbing; two hits: back 6.0 cm, locked. A hit that moves a Hammer's hub (its load past 15,250 N·s of `WheelBend` 7,500 and `WheelDetach` 23,000) seizes its engine too (`Engine` 16,000, the game's rule): the car stops either way.
- NSC (NSCRS06), 33,100 N·s: back 3.0 cm, toe out 0.46°, rubbing 439 N·m; two hits: locked.
- The AI: AI car 0 (rTrainer's series) hit by 11,000 N·s at its front left: back 3.4 cm, toe out 0.59°, rubbing (its front left turning slower than the right); it pits (its front wing went too), at 143 s instead of 126 s, and leaves its stall mended (wheelbase back to 2.727 m). NSC, AI car 0 hit from the side at its rear left (34,000 N·s): `mech: ai0 0->1 why=hub`, its rear track 3.8 cm narrower, then its engine breaks (the game's `Engine`): out.
- The player's repair (`pitdrive=20,0,0`, two hits at 1 s that lock the front left): the car crawls to its stall on its locked wheel, the service with the damage repair runs 38 s, the hub is mended at the release (wheelbase back to 2.286 m).
- The replay (a window, `replaytest`, the rTrainer hit twice at its front left 12 s after the green, at 11.2 s of the session): the instant replay draws the hub at rest up to 11.2 s and moved after, its rewinds and fast forwards going both ways; the `.Vcr` played in the studio the same (its hub events read when it opens): at rest at 0.4 to 11 s, moved at 14.4 s, at rest again after a seek back.
- Pictures (the port's window alone, by its handle; rTrainer and F1 2000 on the grid hit at their front left, two hits pushing in and back: TV cockpit and side view before and after; kept outside the repository): the front left wheel back and in, toed and cambered, the pushrod arm pulled with it.

**Checks.**
- Harness (float and PC, against `refs_base` and `refs_pc`): the 32 outputs identical, with the choice on (the harness runs the PC's column, `HUB=0` the game's) and off: no hit of the harness passes x 0.5 (its 150 km/h head-on hit loads the Hammer's front wheels with about 7,300 N·s against the 15,250 the hub needs). `wall` −222.82 (−252.9), PC −222.40 (−252.6). At 250 km/h (`V=250 HUBLOG=1 sim collide`) the front left hub moves back 1 cm.
- PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other. Against the reference: identical with `~Hub Damage` 0; with 1, first difference at step 6,120: the player's rTrainer meets the fence at about 150 km/h 16 s after the green, its front right hub takes x 0.90 (back 4 cm, rubbing; its front left x 0.56) and its path after the crash moves.
- `tools/simscan.py`: the AI's passes read the hub's fields of the car they run (`dmg.hub_*`) and the rule `g_hub`, fixed after the load; they write nothing new. The damage runs on the steps' thread only.
- Cost: `prof` lines unchanged (player 0.10 ms, AI 0.14 ms a frame, the smoke); a car's state 176 bytes longer (the PC's doubles); a hub history of 104 bytes per change and car.

### Pieces half torn off and soft bodies (port choice) (24 November 2026, `spec_deformation.md` §11)

**What the user asked** (step 3 of the deformation's work): pieces that can be half torn off, hanging with sparks where they rub the ground; a soft body for the pieces half torn off or torn off; a damaged wing that bends and moves ("I want to damage the wing and see it move and deform, the other pieces likewise").

**What the game does** (`spec_deformation` §11, `spec_contact` §17, §18): a wing or a `DEBRIS` is on its car (its dents alone) or a rigid free object; the damage has, per piece, only its threshold and its draw. No piece hangs, drags or bends once off.

**The port's choices** (`port.h`; 0 the game exactly):
- `~Part Half Torn Off` (PC 1, Vita 1: the simulation, the same on both machines, a few multiplications per hanging piece at each 40 Hz pass) with `~Part Half Torn Off From` (0.5) and `~Part Drag Friction` (0.5): a hit that leaves a piece on (under its threshold, or past it with the draw against it) with a load past half its threshold breaks the mounts of the half of it nearer the hit (its halves across its longest side, the car's x or z: the box of its meshes, which the race model gives the physics). It hangs from the other half: its free end at half its length from its middle, along gravity and the air's drag (0.015 v² per unit mass, rearward), in the car's axes. Under the ground at rest under the car (its wheels' contact points) that end drags: at each 40 Hz pass a friction of 0.5 times its load (half its weight, more by 4,000 N/m of depth up to 5 cm) against the end's speed along the ground, on the car at that point (the player's car as its collision pass's impulses, an AI car at once), and sparks at the nearest feeler when it slides faster than 3.5 m/s (the game's sparks of a pass: live at the end's point, in a replay at the feeler's place, as every spark of the compact state). The friction impulse it took past what its threshold left (half of it), or a second hit past half its threshold, tears it off as the game's (`part_go`: the same launch, the same draws). A repair puts it back with the body. Its state goes to the car's history and the replay with the hubs' (`PhysHub.semi`, the port's event of 26 floats).
- `~Soft Pieces` (PC 1; Vita 0) until the evening of 24 November 2026: a lattice of 16 nodes and beams per wing, `DEBRIS` or large follower of the body, the mesh following its cells (trilinear), elastic to 6 % of strain and plastic past it. The user saw a damaged wing stretch at speed (the hanging half of the rTrainer's wing 38 % longer, 57 mm, its tip dragged back under the car): since then the drawing is rigid panels joined by hinges, the half the air tears off a free object of its own, and `~Soft Piece Frequency`, `~Soft Piece Damping`, `~Soft Piece Yield` gave way to the hinges' choices ("Panels, hinges and pieces torn off by the air (port choice)").
- Ideas read, no code taken: Rigs of Rods (docs.rigsofrods.org: its node-and-beam bodies, beams with a spring, a damper, a deformation threshold that changes their rest length; its "flexbodies", meshes whose vertices follow the nodes near them; its "props" carried by three nodes) and SLRR REV's notes (`docs/deformable-physics.md`: plastic beams, panels held by mounts that break). Rigs of Rods is GPL-3.0 only, SLRR REV has no licence: nothing of either is in the repository, which stays GPL-3.0-or-later.
- Test words: `camfix=N` (the player's camera N held from the green: 0 cockpit, 1 TV cockpit, 2 nose, 3 swingman, 4 trackside); `hublog` gives the pieces hanging (`pieces hanging`, 2 bits a piece); the log's `soft pieces:` line every second a lattice is on (groups, lattices on and moving, the largest node's move, steps, buffers written, time).

**Tests** (PC, Brianza_JR):
- rTrainer, 3,000 N·s at the left of its front wing 3 s after the green, driven straight at full throttle (`walldrive`): the wing hangs from its right half (`pieces hanging 0x2`, its left half's lattice 0.5 m from its rest); its end drags: 128.6 km/h at 10.5 s instead of 132.5 with `~Part Half Torn Off` 0 (3.7 m behind at 10 s), heading unchanged (its end near the middle), sparks at the nose; torn off by its dragging 7.75 s after the hit (an object at 10.75 s). With the choice at 0 the wing stays on (the load under its threshold).
- The same hit on the grid, the car standing: the wing's left half lies on the ground in front of the left front wheel (pictures).
- rTrainer, 1,800 N·s at its front wing (a dent, not enough to tear it): two lattices on (the wing and a `DEBRIS` beside it), the wing's tips sagging and fluttering with the speed (largest move 3 cm at 50 km/h, 12 cm at 150 km/h).
- rTrainer and F1 2000, 5,000 N·s at the front wing on the grid: the wing torn off (the game's), drawn soft: it flies up, turns and lands bending by 2 to 3 cm, then sleeps.
- F1 2000, 3,000 N·s: its front wing (5 cm above the ground) hangs onto the ground by its free half (8 cm).
- Hammer, 12,000 N·s on its bonnet (`DEBRIS2`, threshold 8,600): the bonnet's left half hangs over the fender (`pieces hanging 0x200`), the lattice up to 0.9 m from its rest at speed.
- `~Soft Pieces` changes nothing of the simulation: the smoke with the soft pieces at 0 and at 1 identical to the byte (with `~Part Half Torn Off` 1 both).
- Pictures (the port's window alone, by its handle; sequences at 0.15 to 0.4 s; kept outside the repository).

**Checks.**
- Harness (float and PC): the 32 outputs identical to `refs_base` and `refs_pc` (no race model in the harness: no piece). `wall` −222.82 (−252.9), PC −222.40 (−252.6).
- PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other. Against the previous item's smoke (`~Hub Damage`): first difference at step 2,400: the rTrainer's front wing, touched by the fence at about 38 s of the session with a load past half its threshold and under it, is half torn off (0x2) and drags, its path moves by 10 cm at step 2,400.
- `tools/simscan.py`: unchanged (the hanging pieces are the collision pass's, on the steps' thread; the AI's passes read nothing of them).
- Cost (PC): a hanging piece, one end and one friction per 40 Hz pass: nothing measurable in the `prof` lines. A soft piece moving: 0.3 to 0.4 ms of the CPU per second for the rTrainer's wing (2 parts), 6 to 7 ms per second for the F1 2000's (16 parts with their LODs: about 0.1 ms a frame), a buffer per part each step; a sleeping one, nothing. Memory: 16 bytes of weights per vertex of the pieces and followers of the player's model (and each opponent's with `~Deform AI Cars`), 2.6 KiB per lattice made, the drawn copies of the moving parts.

### Panels, hinges and pieces torn off by the air (port choice) (24 November 2026, `spec_deformation.md` §11)

**What the user asked** (after step 3): "the system is not bad, but I would like the faces and triangles not to be resized; they can be broken apart and even move, which would give an articulated fold. Now, with the speed, the wing deforms and stretches, which is not realistic. Bonus: once damaged, they could be torn off by the speed, the whole piece or a part of it." The game's pieces are on their car or rigid free objects (`spec_deformation` §11): all of this is the port's.

**The drawing: panels and hinges** (`soft.c`, `spin.c`; `~Soft Pieces`, PC 1, Vita 0):
- **Panels.** Each soft group (a wing, a `DEBRIS`, a large follower of the body) is a grid of cells over its box: 4 columns along the box's longer horizontal side (x or z: the simulation's halves are columns 0-1 and 2-3), 1 or 2 rows across its plate (2 when the plate is at least three times wider than thick), the plate's normal the axis its faces look along most. At the model's load each triangle across a cell's side is cut along it (`soft_clip_part`: the pieces keep the triangle's winding, a new vertex is its edge's blend, one for both triangles of the edge), then each vertex shared by two panels becomes one per panel (`soft_split_part`): the parts keep their order and attributes, the deformation's tables are made again on them. The rTrainer: 12 parts, 425 vertices to 967; the F1 2000: 37 parts, 1,676 to 3,438; the Hammer: 20 parts, 3,347 to 4,990.
- **Rigid panels, hinges of two points.** Each panel is a rigid body (a thin plate's inertia); its neighbours share a hinge, two points held together (its side's ends), so that two panels only turn about their side. The bodies are stepped by extended position based dynamics (positional and angular constraints with a compliance, one pass a sub-step of at most 1/480 s: Mueller, Macklin et al., 2020): the hinges' points (stiff), the hinge's fold held to its set (`~Soft Hinge Frequency`, 8 Hz: a panel swinging about its side; `~Soft Hinge Damping` 0.1), the mounts (three points of each mounted panel held to its rest: a wing's middle columns, every panel of another piece; the kept half of a hanging piece, its crease 50 times softer; every panel, weakly, of a piece knocked off or a half torn off), the ground at rest under the car (each panel's corners, with friction). Loads: gravity less the frame's acceleration, the air past each panel by its turn in the flow (a flat plate's force across the flow, `1.2 q`, and a loose panel's drag along it, over 10 kg/m² of panel), a wing's downforce on the panels its mounts hold, a damaged loose panel's flutter. A dent kicks the panels it reaches and softens the piece (as before).
- **Plastic set and breaks.** A fold past `~Soft Hinge Yield` (6°) from its set moves the set (a fold that stays). A fold past `~Soft Hinge Break` (120°) from flat breaks the hinge, only where every panel stays held by another hinge: the drawing never cuts a piece apart, the simulation alone does (below). A panel no hinge joins any more to what holds the piece comes off and falls; since 25 November 2026 the hinges run on the material that joins the panels, and a group of a panel's triangles that nothing joins any more to what holds the piece comes off alone ("Nothing hangs on nothing: pieces and panels without a support (port choice)").
- **The mesh.** Each vertex is its dented place carried by the panel its place lies in; once a hinge on the way to the panel of its own triangles broke, by that panel (the panels come apart: their sides show). A vertex on a side stays welded to both panels (no hole) while its distance to the hinge's axis times the fold is under 3 mm (the outer skin of a thick fold); past it, over 3 mm more, it goes to its triangles' panel: the seam opens there. A panel gone (a half torn off) is drawn nowhere on the car (its vertices at its middle), and its object draws only it. Each part's buffer is made again at its next draw when its panels moved: only the level of detail seen is written.
- **Without `~Soft Pieces`** (the Vita): the panels stand; a half the air tore off is cut away from the car and drawn alone on its object, one buffer for each change.

**The simulation: pieces torn off by the air** (`physics.c`; `~Part Torn Off By The Air` and `~Part Loss Changes The Car`, PC 1, Vita 1; `~Part Hinge Strength` 8):
- A piece's two halves are those of `~Part Half Torn Off`. Its low half's mounts, its high half's and its crease between them each hold `~Part Hinge Strength` times the piece's weight (its damage file's mass: the rTrainer's wing 10 kg, the F1 2000's 6.8), less the shares the hits took: each hit's load at the half's middle or the crease ((1 − d²/R²) J_d, as the game measures a piece's load) over the piece's `PartNDetach` (`piece_hurt`; no draw of the game's tables).
- A half that hangs takes the air's dynamic pressure over its area (half the piece's two longest sides: it flaps across the flow), rearward, at its middle where it hangs, on the car (the player's as the collision pass's forces, an AI car at once: `semi_air`). That and its weight pull at its crease; with the other half's weight, at that half's mounts. Past the weaker one's strength: the crease, and the half tears off as its own free object (`chunk_go`: from where it hangs, turned as it hangs, above the ground, with the car's velocity and spin at that point, half the piece's values, no draw of the game's tables); the mounts, and the whole piece goes as the game's (`part_go`, the game's launch). A dragging half that its friction tears off goes alone too.
- A half torn off is a car's part of its piece's type (wing or `DEBRIS`) whose index is the piece's plus `PHYS_CHUNK` (16) times the half; its contact points come from its half of the piece's first mesh, about its middle (`spin_chunk_shape`). Its events are the port's (class 7, `REPLAY_EV_CHUNK`: the object's 24 bytes; number (slot × 14 + piece) × 2 + half − 1), which the game neither records nor reads; the car's history keeps the halves torn off (`PhysHub.cut`, a 27th float of the hubs' event; an older event: none). A replay going back before a tear draws the half on its car, not its object. A repair puts a wing's half back (as the game puts the wings back), a `DEBRIS`'s half stays off (as a `DEBRIS`).
- `~Part Loss Changes The Car`: a wing's half that hangs or is gone takes its half of the wing's lift and drag (the player's table force; an AI car's downforce toward its damaged one by the larger share lost: `wing_share_lost`); the weight of what came off (a piece knocked off, the game's or the port's half) is taken off the car: a force up at its place at each collision pass (`semi_weight`). Before: a hanging wing gave its whole downforce, a piece gone weighed on.

**Ideas read, no code taken**: the panels on breaking mounts and the beams' set of Rigs of Rods and SLRR REV's notes (as in step 3); the solver is the published method of extended position based dynamics.

**Test words**: `piecelog` (each piece's state every half second: hanging, half torn off, off, the shares its mounts and crease lost, a hanging half's area, its crease's and mounts' strength and its pull now; in the replays the halves' objects); `plpart2=X,Y,Z,J,T` (a second hit); `wallthrottle=F` (walldrive's throttle); `viewat=EX,EY,EZ,TX,TY,TZ` (a camera held in the watched car's space); `raceshots=T0,DT,N` (pictures at the session's clock after the green); `softreplay=A,B,N` (an instant replay at A s after the green, from the session's time B, N pictures; `softreplay=A,B,N,S,K`, the spray's tests: the replay's command S held, then paused for K pictures); the log's `soft pieces:` line gives every second the pieces on, the hinges broken and every drawn edge against its dented rest: the most stretched within a panel, across a hinge, the most shortened.

**Tests** (PC, Brianza_JR, `walldrive steps=1 nopad`, the front wing or the bonnet hit 3 s after the green; every edge measured at each buffer written (`piecelog`); the same views before, with the lattice's build, and after; pictures of the port's window, by its own read back of the frame, kept outside the repository):

| Edges of the drawn piece against its dented rest | The lattice (before) | The panels |
|---|---|---|
| rTrainer, 3,000 N·s at the left of its front wing, its half hanging, 110 to 120 km/h | +37.9 % (57.4 mm), −64.0 % | within a panel 0.0005 mm at most (the floats); across a hinge 3.0 mm at most (the weld); −2.2 % (a fold's chords) |
| F1 2000, 3,000 N·s at x 0.30 (throttle 0.55), 80 to 100 km/h | +7.5 % (14.6 mm), −21.0 % | 0.0004 mm; 3.0 mm; −7.9 % |
| Hammer, 12,000 N·s at its bonnet's left (its rear half hangs), 64 to 78 km/h | +125.6 % (104.8 mm), −11.1 % | 0.0005 mm; 5.5 mm (a corner of four panels: twice the weld); −22.5 % |

- Before, the rTrainer's hanging half was dragged back under the car (its nodes 0.8 m from their rest) and the Hammer's bonnet stretched open over the engine; after, the half folds down at its crease and rests on the ground, the bonnet's half lifts as a flap at speed.
- rTrainer, 3,600 N·s at x 0.30: the crease keeps 15 % (119 N); the half's pull grows with the speed (52 N standing, 114 N at 118 km/h) and the half tears off at 121 km/h, 10 s after the green; its object slides under the nose, then tumbles on the road behind (its height on the road, −4.4 to −4.6 m, all along).
- F1 2000, 3,600 N·s at x 0.30: the crease keeps 91 N; torn off at 68 km/h, the half separates at its crease (the panels' sides show), its object pushed along by the car's nose, then left on the road.
- Hammer, 12,000 N·s: the bonnet's rear half hangs (crease 291 N, the front half's mounts 326 N) and flaps up at speed; its pull reaches 269 N at 78 km/h and the half tears off at 8.4 s (its body's own bonnet stays underneath, as when the game's `DEBRIS2` comes off).
- The whole piece: rTrainer, two hits of 1,800 N·s at x −0.5 (each under half the threshold: no hanging; the low half's mounts lose 84 %), then 2,400 N·s at x 0.6 (its high half hangs; crease 213 N, the low half's mounts 129 N): at 105 km/h the mounts give first, the whole wing goes (the game's object and launch) and lands behind.
- Replay: an instant replay from 19.4 s of the session (the rTrainer at 3,600 N·s): the half hangs until 20.0 s, then its object tumbles as recorded; before the tear no object is drawn.
- Vulkan's validation layer (`--Validation 1`, synchronisation checks) on these three runs: no error.

**Checks.**
- Harness (float and PC): the 32 outputs identical to `refs_base` and `refs_pc` (no race model in the harness: no piece). `wall` −222.82 (−252.9), PC −222.40 (−252.6).
- PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other. Against the reference: identical with `~Part Torn Off By The Air` and `~Part Loss Changes The Car` at 0 (the panels change nothing of the simulation); with either at 1, first difference at step 2,280: the rTrainer's front wing, half torn off by the fence at about 38 s, now takes the air on its hanging half (and gives no lift from it).
- `tools/simscan.py`: unchanged (the halves, their air and their objects are the collision pass's, on the steps' thread; the AI's passes read nothing of them).
- Cost (PC): the `prof` lines unchanged. A moving soft piece (its steps, its buffers written at their draw), the runs above: the rTrainer's wing 3.9 ms of the CPU per second (the lattice 2.1), the F1 2000's 3.6 ms (the lattice 7.0: its 16 parts written every frame, the panels' only those drawn), the Hammer's bonnet 6.7 ms (the lattice 5.1): 0.06 to 0.11 ms a frame at 60 Hz. Memory: one word per vertex of the soft parts (instead of 4 floats), the vertices the cut adds (above), 1.3 KiB per piece's panels.
- The Vita (`~Soft Pieces` 0; not measured on the console): the player's model is cut by panel at its load (the halves' cut needs it), no panel moves; a half torn off costs one buffer write of its parts at the tear. The simulation's choices (a few multiplications per hanging piece at each 40 Hz pass) are on.

### Nothing hangs on nothing: pieces and panels without a support (port choice) (24 November 2026, `spec_deformation.md` §11)

**What the user saw.** The rF3 number 21 stopped at its pit box, in the rain: its rear wing's endplate and plates standing in the air over the engine cover, joined to nothing. The rule asked: a piece drawn is always joined, by hinges or mounts that hold, to the body or to a piece itself joined to it; else it comes off and falls (or goes with the piece it rests on). The breaks, the tears by the air and the losses of pieces stay as they are.

**What made it** (found on the PC, Brianza_JR, the soft pieces of "Panels, hinges and pieces torn off by the air (port choice)"):
- **The car put in its pit box.** A car put on its box (the test word `pittest`; in a session, the car sent back to its box) moves its drawn pose by hundreds of metres in one frame. The soft pieces took that jump as a motion: its speed (the jump over a frame's time, thousands of m/s) gave the air's push on the panels, its acceleration (held to 30 g) shook them; a wing's hanging half (its crease 50 times softer) was flung up over the car and the folds kept their set there. Reproduced: rF3, 2,600 N·s at x 0.3 of its rear wing on the grid (its left half hangs), then `pittest`: on the box the left endplate lies across the engine cover and plates stand in the air, as in the user's picture; the panels stay hinged (the hinges' widest gap 6 mm, log `soft pieces:`), their folds set.
- **Panels no hinge joins to what holds the piece.** A hinge breaks where its panels are held by their own mounts (a `DEBRIS` on its car, a wing's middle columns, a piece knocked off whose every panel is held weakly to its object); a later change of the mounts (a half that hangs, the piece knocked off or put back) left such panels held by nothing on the car, or by a weak spring to an empty place beside the object. Forced with `~Soft Hinge Frequency` 0.5 and `~Soft Hinge Break` 30 (a test's values): the rF3's front wing knocked off on the grid, its object's panels 1 to 3 m from their places, held there.
- **The piece and its object were one state.** After a repair (the game puts the wings back while their old objects lie on the track until `Parts Duration`) or a replay gone back before the knock, the object's panels (its breaks, its places in the object's axes) were drawn on the car.
- **The game's rule itself**: what rests on a piece stays where it was when that piece goes (below). The Metro 6R4's rear spoiler (`RWING`) rests on its rear clamshell (`DEBRIS1`) only: the clamshell knocked off, the spoiler stays in the air over the open engine bay.

**The game's rule** (`spec_contact` §17.4, §18.1; `spec_deformation` §11): each wing and `DEBRIS` is tested alone at each hit, against its own point, threshold and draw; a piece goes only with its child instances (no installed car has any); nothing ties a piece to another. Nothing was read again in the executable for this: the readings of 16 and 23 November cover it.

**The port's fixes of its soft pieces** (`soft.c`, `spin.c`; `~Soft Pieces`; not choices: the port's own drawing):
- **A jump is not a motion.** A frame (a car or a piece's object) whose drawn pose moved faster than 200 m/s between two times drawn (720 km/h, past any car's top speed and any piece's launch) starts its history again: no speed, no acceleration from it (`soft_jump`).
- **A panel that holds on nothing comes off.** After each step and each change of the mounts, the panels no hinge that holds joins to the anchors (on its car: the panels its mounts hold in its mode; a piece's object or a half's: its panel nearest the object's origin) come off (`soft_detach`): their pose and velocity become the world's (the frame's velocity added, its turn not counted), no mount holds them, and they fall under gravity and the still air onto the track's ground under them (`track_height_draw`), slide and rest (`soft_loose_step`, one step a frame, asleep once still). They are brought into the frame at each draw (their part's buffer written again while the frame moves), drawn even when their car or object is out of the view, left out of the part's occlusion boxes. They are gone at a repair (and at the car's reload at the monitor); a replay draws them as they were at its time (since 25 November 2026 from the live drawing's records: "Soft pieces in the replays and at the monitor (port choice)"; a file without the records runs them again, and they are gone when its time goes back); a half the air tears off leaves them where they fell. The breaks are the same: a hinge that only a panel the mounts no longer reach would need is not kept for it (`soft_needed`). The log's `soft pieces:` line gives the hinges' widest gap, the objects' broken hinges and the panels off (and come off since the last line).
- **A piece's object has its own state**, made from the piece as it was on its car when it was knocked off (`SOFT_OBJECT`, with the car's `SOFT_CAR` and the half's `SOFT_HALF`): a repair makes the car's again at rest and leaves the object's.

**The port's choice** `~Part Needs A Support` (PC 1, Vita 0; `spin_pieces.c` `support_prepare`, `physics_damage.c` `support_check`; 0 the game's):
- **What rests on what**, read at each race model's load from its meshes: two instances touch where a vertex of one lies within 5 mm of a face of the other (the game's own tolerance for one point: the faces a normal is made from, `sub_58A010`) or an edge of one crosses a face of the other, at each one's closest level of detail (the wheels, their spindles, what turns with them, the steering wheel, the driver and the exhaust's flame left out); an instance that touches nothing joined to the body rests on the nearest one (its vertices within 0.3 m of its box, else 1 m: a piece set a little apart by its maker). A piece's two halves (those of `~Part Half Torn Off`) touch on their own sides of its middle and join at its crease; the instances that never come off and touch each other are one: the body's (with the root, `SLOT`) or a bracket between pieces.
- **The simulation** (`PhysPartModel.support`, the car's `Damage.part_sup`): after the passes that take pieces off (a hit's, once the game's own tests and draws of the hit are all made; a collision pass, for the halves the air or the dragging cut away; a `DEBRIS` gone with its wheel), every wing and `DEBRIS` still on whose halves no longer reach the body comes off as its own object (`support_launch`): from its damage point, with the car's velocity and spin there, its damage file's values (half of them for a half), no draw of the game's tables; the game's bookkeeping of a piece gone (a lost wing's downforce and an AI car's stop, the radiator cover's check, the weight with `~Part Loss Changes The Car`). Its object is the game's object of that piece (the replay records it as the others).
- **The drawing**: an instance that never comes off and rests only on pieces (a lamp on a bumper) is hidden on its car once all of them are knocked off and drawn with the object of the first (`inst_carrier`).
- **Census** (test word `denttest`, the 676 models of the nine series): 29 models have a piece resting only on other pieces: the rear wing on a `DEBRIS` (the Peugeot 205 T16, the Metro 6R4 and its variants, the McLaren F1 GTR, the Spyker C8, the Porsche 911 GT1, the rallycross cars, ...), the front wing on `DEBRIS` (the F3000's on `DEBRIS5`, the stock car's on `DEBRIS2` to `DEBRIS4`), `DEBRIS` on the front wing (the 206, the Focus WRC); 51 have instances resting only on pieces (`HLIGHTPS` 24, `BLIGHTPS` 21, `HAWKSLIGHT` 19, `BLIGHTDS` 17, `HLIGHTDS` 5, `RAINLIGHT` 4, `RWINGEXT`, `EXHAUST`, `REVERSELIGHT`). No piece of the `OWChallenge06` cars rests on another.
- Cost: the load's reading, 33 ms a model on average on the PC (967 of 1,061 loads under 50 ms), up to 1.05 s for the heaviest (the Peugeot 208 R5: 346,538 triangles); about ten times that on the console: hence 0 on the Vita. The simulation's check: a few masks of 32 bits per piece gone.
- Ideas read, no code taken: the props of Rigs of Rods, carried by the nodes they sit on (docs.rigsofrods.org); SLRR REV's notes (panels on mounts that break).

**Tests** (PC, Brianza_JR; pictures of the port's window, kept outside the repository):
- The user's case: rF3, its rear wing half hanging, then put in its pit box (`pittest`): before, the endplate across the engine cover and plates in the air; after, the half hangs as on the grid.
- Metro 6R4, three hits of 9,000 N·s at (0, 0.2, 1.7) on the grid (its clamshell off: `parts gone 0x80` before, `0xa0` after): before, the spoiler stays in the air over the engine bay; after, it leaves with the clamshell and lies by it; an instant replay from before the hit shows the clamshell and the spoiler leave together.
- Ferrari F355 Challenge, 5,000 N·s at its rear bumper: `DEBRIS1's object carries BLIGHTDS BLIGHTPS` (its rear lamps go with the bumper).
- Forced breaks (`~Soft Hinge Frequency` 0.5, `~Soft Hinge Break` 30, the rF3's front wing knocked off on the grid): before, the object's panels 1 to 3 m from their places, held there; after, `1 hinges broken (objects), 2 panels off (2 came off)`: the two panels fall on the track.

**Checks.**
- Harness (float and PC): the 32 outputs identical to `refs_base` and `refs_pc`; `wall` −222.82 (−252.9), PC −222.40 (−252.6).
- PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other and to the reference with the choice at 1 (no piece of these cars rests on another) and at 0.
- `tools/simscan.py`: `phys_ai_ahead` reaches no new write (the check runs in the damage and collision passes, on the steps' thread).
- Cost (PC): the `prof` lines unchanged; a panel come off costs one buffer write of its part a frame while its frame moves.

**25 November 2026: the panels on their material** (`soft.c`, `spin.c`; `~Soft Pieces`, `~Part Needs A Support`, `~Soft Seam Tear`):
- **What the user saw.** The storm race (Brianza_JR, `OWChallenge06`): the AI's rF3 number 10 (`rF309.veh`) hit near 160 s and again at 163.4 s by car 14 at the last corner; from 166 to 172 s a plate of its rear wing stood in the air behind the gearbox, the elements that held it gone, and other faces and triangles alone around it.
- **What made it** (read with the trailer's test words `watchcar=3 campath= rec=` and a state line per quarter second, since removed): the wing hangs from its high half (`pieces hanging 0x4`), its low half's panels folded 95 to 130° at the crease.
  - The rF3's rear wing is two elements 0.4 m apart in height (y 0.38 to 0.41 and 0.75 to 0.85), joined only by the endplates at its ends and by the pylons under the lower one; the box's middle along the plate's normal (0.54) is air. Every hinge ran there: the half folded about nothing, both elements left the kept half (their seams open all along the crease), and it hung on nothing that showed.
  - A panel is a cell of the box, not a piece of material: the middle panels each hold a piece of the lower element with its pylon and, not touching it, a piece of the upper element, joined only through the end panels' endplates. Once the end panel had swung down (−75°), the upper element's piece of the middle panel stayed in the air, on its rigid panel, joined to nothing: the plate of the user's pictures.
  - What held a panel was its mounts' column (a wing's middle columns, every panel of a `DEBRIS`), whatever its triangles touch.
  - The panels come off rested on one ground height, the one under their middle, and on their cell's whole box (the plate's thickness below their triangles).
  - An instance that rests only on a piece's half stayed on the car when the air tore that half off (`inst_carrier` read the pieces knocked off only).
- **The panels on their material** (read at the model's load; `soft_group_geometry`, the panels moving only):
  - Each panel's triangles of the group's closest level that share a corner's place (0.2 mm) or touch (`support_prepare`'s test: a corner within 5 mm of the other, an edge through it) make one group of triangles; at most 32 a piece and 64 joins (else the panels alone, as before: 3 pieces of the 1,061 models' loads of the census, all of mods).
  - Two groups of neighbouring panels are joined where their triangles touch at the side between them; the heights of the points of touch, in spans (2 cm apart: another element).
  - Each hinge runs on its material: the middle of the span of the join with the most points, those whose groups rest on something first (`soft_group_axes`: a wing folds about the element its pylons carry). The rF3's rear wing: 6 groups, 6 joins, its axes at 0.393, 0.414 and 0.393 instead of 0.54. A hinge no join crosses is apart (its panels are not joined); a panel without a triangle is empty (never drawn nor stepped); a panel's box is its triangles' (its corners on the ground).
  - Each vertex's group (`SpinPart.scl`): its triangles'; at the other levels the nearest vertex's of the closest level in its panel.
- **What rests on what, by group** (`support_panels`, with `~Part Needs A Support`): each group's triangles against the other instances' (the body, a piece's half, what an instance resting on pieces rests on); a group that touches nothing and that no join ties to one that does rests on itself (as the model has it: it rides with its panel).
- **What no longer holds on comes off** (`soft_settle`, after each step of a piece and each change of what holds it, on its car, as a piece's object or a half's): the groups are reached from those that rest on what holds the piece in a panel its mounts hold (on its car: the body, the pieces' halves still on; else the panels the mounts hold, or the object's middle) through the joins that hold: their hinge whole, their seam opened by less than `~Soft Seam Tear` (the join's nearest point to the hinge's axis times the hinge's set, the fold that stays: a panel that only shakes opens it for a moment). A panel none of whose groups is reached comes off whole (its hinges broken); a group not reached in a panel that stays comes off alone as a body of its own (`soft_spare`: the panel's pose, its own box; at most 16 bodies a piece) and falls. A hinge breaks only where every panel stays joined to a panel that rests on something (`SoftBody.anchor`, `soft_needed`).
- **A piece knocked off** keeps the groups come off alone where they fell (its object starts from the piece as it is); **a half's object** draws none of them (`CLU_AWAY`).
- **The ground under each body**: each panel or group come off rests on the track's ground under it (`soft_loose_ground`, `SoftEnv.ground_p`), on its own triangles' box.
- **The instances on a half**: an instance that never comes off and rested only on pieces' halves, all gone (knocked off or torn off by the air), goes with the first piece knocked off, else with the first half torn off (`inst_carrier_half`; drawn with that half's object).
- Without `~Soft Pieces` (the Vita) the panels stand: nothing of this is read or done; with `~Part Needs A Support` at 0 the groups' anchors are the mounts' panels' (the groups the joins do not tie to them rest on themselves).
- Port tool: the load's line `soft pieces: N groups of triangles, N joins (N pieces the panels alone); hinges on their material: ...`; the census (`denttest`) adds `spin: islands census:` per model, the groups of the instances that never come off (the body's too) that touch no group joined to the body's but touch a piece.
- **Census** (`denttest`, the 676 models of the nine series): no group of the body or of another instance that never comes off rests only on pieces in the vanilla cars (rF3, rTrainer, Formula ISI, F1 2000, Hammer, ZR, Panoz, Venom, the stock cars, the AE86); 345 models of the mods have some (a shell's inner panels on its `DEBRIS`, a lamp's lens on a bumper, the body's front on its bumper, up to 19,114 triangles for the 208 R5): not moved with the pieces (they are the body's, and many touch the body through a gap the model leaves).
- **Tests** (PC, pictures outside the repository, 960 x 540):
  - The user's case, the whole race again (it is the same race every run): before, the low half hung from the air between the elements, the upper element's middle piece stood in the air behind the gearbox (seen from above and from both sides, 166 to 172 s); after, the upper element's two middle pieces come off at 160.3 and 160.5 s (`2 panels off`: bodies of their own) and lie on the track, the low half hangs on its lower element, the endplate of the kept half sags on it; car 3 goes to its pit, its wings put back at 200.8 s.
  - rF3 as the player's car, 2,600 N·s at x −0.3 and at 0.3 of its rear wing on the grid: the half hangs on its lower element; then `pittest`: on its box the half hangs as on the grid, the repair puts the wing back.
  - Metro 6R4 and Peugeot 205 T16 (three hits of 9,000 N·s at (0, 0.2, 1.7)), McLaren F1 GTR (at (0, 0.3, 2.0)): their rear shell and wing knocked off together (`parts gone 0xa0`), nothing left in the air; Ferrari F355 Challenge, 5,000 N·s at its rear bumper: `DEBRIS1's object carries BLIGHTDS BLIGHTPS` as before; F3000, two hits of 3,000 N·s at its nose: its front wing leaves with `DEBRIS5` (`parts gone 0x810`).
  - Vanilla side and rear hits: rTrainer (3,000 N·s at its side, 1,500 at its rear), Hammer (6,000 N·s at its side; 14 hinges apart and 8 empty panels in its model): no panel nor group off, nothing in the air.
- **Checks**: the harness is not run (no simulation file changed: `physics.c`, `mbody.c`, `weather.c`, `race.c` untouched); PC smoke (`OWChallenge06`, 0 and 2 workers) identical to the byte to each other and to the reference; `tools/simscan.py`: `phys_ai_ahead` as before (its files unchanged); `check_build` 92 sources, 0 failed; `doc_refs` 0 broken; the PC and the VPK build without warnings. Cost (PC): the groups' reading 0.5, 2.7 and 7.5 ms for the smoke's three models (40 ms for the Peugeot 208 R5's 34,000 soft triangles), the supports' 8.6, 7.2, 8.7 ms to 10.3, 8.5, 12.8 ms (the 208 R5's 886 to 898 ms); the soft pieces' steps unchanged (2.0 ms of the CPU per second in the smoke); a byte per vertex of the soft parts (its group). The census (`denttest`): every one of the 1,061 loads read without a fault.

### Soft pieces in the replays and at the monitor (port choice) (25 November 2026, `spec_deformation.md` §5, §11, `spec_circuits.md` §10.6, `spec_replay.md` §10.2)

**What the user saw.** "If I break my rear wing and go back to the monitor, it is not put back right": a rear wing half torn off, hanging or with pieces gone, the car back in its garage at the monitor was not drawn as the simulation had it. And: "make the broken wings more faithful in the replays": the instant replay in the car, the monitor's (`Auto Monitor Replay`, the tape delay) and a `.Vcr` played in the studio must show a broken wing as it was live at the same moment (the moment it breaks, the half that hangs, the pieces gone, the shape of the folded panels, the pieces on the ground), also going back or jumping in time.

**The game's rule at the monitor** (read again in the exe for this item, copy `p2_pit`: `sub_4BC7C0`, `sub_480D90`, `sub_590210`, `sub_5900A0`, `sub_5A71A0`; `spec_deformation` §5, `spec_circuits` §8 no. 10 and §10.6, `spec_menus_seance_options` §2.9):
- Back to the monitor the player's car is reloaded in its garage (`sub_480D90`), refuelled, on new tyres; its physics is read again from its files (`sub_5A71A0`); the drawing's reset (`sub_590210`) puts the record of each of its pieces back on the car (`sub_5900A0`, `sub_58FF30`: the two wings, each wheel's tyre and spindle, the twelve `DEBRIS`) and applies the display mode again.
- The body's dents stay (only a session's restart brings the body back to rest); the replay's message (1, 8), read back, trims them to 7.5 cm. (Corrected on 28 November 2026, "The car repaired back at the monitor (the game's rule)": the message (1, 8) is handled live and repairs the whole body; the car is whole at the monitor.)
- The pieces knocked off stay where they lie on the track (their objects live until `Parts Duration`, 1,000 s by default); only a session's restart removes them.
- So the car at the monitor is drawn with all its pieces new and its dents, its old pieces on the ground. The port's pieces follow the same rule: a hanging half and the soft panels are pieces of the car (back at rest on it), a half torn off by the air is an object on the track (it stays).

**What the port did** (each layer compared; PC, Brianza_JR, the rF3 `rF309.veh` as the player's car, its rear wing hit twice on the grid: 2,600 N·s at x 0.3 at 13.6 s of the session, its high half hanging from the low one (`pieces hanging 0x8`), then 1,500 N·s at 16.6 s, that half torn off (`halves torn off 0x8`, its object on the track behind the car); the car given to the AI at 20 s, back to the monitor at 44 s):
- the simulation (`physics_damage.c` `phys_repair`): right: the pieces hanging, the halves cut, the hubs, the hurts, the pieces and wings off cleared, as the reload;
- the history the drawing and the replay read (`race.c`, `PhysHub`): wrong: `phys_repair` reported nothing (a pit repair's `hub_mend` does), so the car drawn at the monitor kept its pieces hanging and its halves cut;
- the soft pieces (`spin.c`): wrong: a pit repair gives the panels back at rest (the dents' repair operation), the reload at the monitor did not: the folds' set, the broken hinges and the panels come off stayed on the car in its garage (logged every second at the monitor: `soft pieces: ... 3 pieces on, ... 2 panels off`), the wing drawn hanging under the gearbox;
- the dents (`deform.c`): right, kept (wrong: corrected on 28 November 2026, the reset's message repairs them);
- the objects: the pieces knocked off stay (right); a half torn off by the air was drawn only while the car's history had it gone, so a repair (at the pits, or the reload at the monitor) made it vanish from the track while its object still lay there, and a repair gave its panels' state back;
- the monitor's picture drew all of the above.

**Fixed** (the game's rule; not a choice):
- `physics_damage.c` `phys_repair` reports the mended hubs and pieces (`hub_report`) as `hub_mend` does; `race_session.c` `to_start` puts the report into the history at once (`hubs_now`): the frame after the return draws the car mended, the recording has it from that moment (the port's event `REPLAY_EV_HUB`), and a replay of the minutes before still shows the wing as it was.
- `spin_soft_replay.c` `spin_car_soft_reload` (from `to_start`): the car's soft pieces back at rest on it, as at a pit repair; the states of the objects of its pieces knocked off and of its halves torn off stay.
- A half torn off by the air stays on the track after a repair and is drawn from its tear on (`race_capture.c` `capture_pieces`, `race_replay.c` `hub_hist_cut_by`: the halves torn off at or before the time drawn); a repair no longer gives its panels' state back (`soft_group_off`), a new tear of the same half starts a new one (`spin_car_soft`); a replay gone back before the tear draws the half on its car.

**The replays: what is recorded, what was computed again.**
- Recorded and read back by time: the cars' samples (their pose, wheels, and the word of the pieces present: the moment a wing or a `DEBRIS` goes), the game's free objects (the pieces knocked off: class 0, every 0.25 s and whenever they move, `spec_replay` §10.2), the dents (1, 7), the reset's full repair (1, 8; its trim until 28 November 2026), the repairs (5, x); the port's: the hubs with the pieces hanging and the halves torn off (`REPLAY_EV_HUB`, 27 floats: a replay going back reads the car's history at its time), the halves' objects (`REPLAY_EV_CHUNK`, 24 bytes).
- Computed again at the drawing: the soft pieces (the panels, their folds, the broken hinges, the panels come off, the groups of triangles come off alone; the panels of a half's object and of a piece's object): stepped at each frame of the replay on the replayed pose. A replay's car is the interpolation of the samples the recorder thinned, drawn at the replay's own frames: the panels did not fold, break and come off as they did live (a fold's yield, a hinge's break, a seam's tear and a panel's support are thresholds: a small difference becomes another shape). A replay that went back kept the end's folds and breaks (only the panels come off were given back): a wing that hung at the end of the session was drawn bent before its hit. After an instant replay the live panels went on from the replay's state.

**The choice: record what was drawn** (the drawing only: nothing of the simulation reads it). A computation again from what the file holds cannot give the same panels, for the reasons above; the game itself records its free objects' states rather than running them again. So:
- `spin_soft_replay.c` `spin_car_soft_capture`, after each frame of the live drawing (`race_replay.c` `soft_frame`, while the session records): each group's state of each kind (on the car, a half's object, a piece's object) makes a record when its panels changed (a hinge broken, a panel come off, a group come off alone, a half cut, the state made or given back) or moved more than 2 mm or about half a degree since its last record: at most 30 records a second, 4 while its frame stands still (a car stopped, a piece lying on the track: its panels that still swing are carried between two records). After a still spell the last record is written again at the last moment the state was seen so, then the new one: a replay holds the still state until then instead of carrying it toward the move over the whole spell. A record: its version, group, kind, time, the masks of its bodies, the groups come off alone, and each body's pose: on the piece its offset from its rest in the frame's axes (1/4000 m) and its turn as a rotation vector (1/10,430 rad), come off its place in the world (floats): 22 bytes (with the group's piece and a sum of its box: a record of another model's group is left out) and 12 or 18 a body.
- `race.c` keeps the session's records by car, group and kind (`soft_hist_put`); the recorder writes them (`replay_soft`: the port's event, class 7, sub-type `REPLAY_EV_SOFT` = 11, in elements of at most 112 bytes, each led by the record's number and the piece's place and count; the game skips every class 7 element by its size, as the hubs' and the halves'); the session's first recorded frame writes a marker (a record of group 255, slot 255).
- A replay that has them (`soft_play_on`: an instant replay in the car or at the monitor; a file with the marker) steps nothing: each state is the last record at or before the time drawn (`spin_car_soft_play`, `snap_apply`), its panels carried toward the next record's by the share of the way when both have the same bodies, panels gone, come off and broken (a change of them is the moment of the next record); the dents kick nothing (`soft_dent`). Going back or jumping gives the state of that moment.
- An instant replay keeps the live states and gives them back at its end (`spin_soft_save`, `spin_soft_restore`), as it does the objects.
- A file opened reads its records at once with its hubs (`race_replay_map`; the log: `replay: the soft pieces drawn from the file's records (N records, K KiB)`). A file without the marker (written before 25 November 2026) runs the panels again as before (`replay: the soft pieces run again (no records)`); a record that does not fit the model drawn (another car, or another version of the car: its group's panels, hinges, piece or box differ) is left out (`snap_fits`).
- Not in the files: the safety car's (its hubs are not either); its records serve the instant replays.
- With `~Soft Pieces` and `~Part Torn Off By The Air` both 0 (the game's), nothing is recorded, as nothing is drawn.

**Test tools** (main.c; "The trailer's tools (test words)"): `wingshots=T1,T2,...` (a picture at each moment of the time drawn in each place the run passes through: in the car, at the monitor over the whole screen, in an instant replay in the car, in the monitor's, in the studio; the player's soft pieces as drawn in the log: `wingshots: PLACE K soft: ...`), `wingstudio=S` (the session left at S, its `.Vcr` played in the studio over the whole screen), `softrerun` (the replays run the panels again, as before: the comparison's "before"); the soft line of the log adds the records made, kept and their time.

**Tests** (PC, Brianza_JR, `OWChallenge06`, a window of 960 × 540; pictures of the port's window at the same moments in each place, the camera held behind the car's right rear wheel by `viewat`, kept outside the repository; the words `race drive log track=Brianza_JR nopad steps=1 rfm=OWChallenge06.rfm opponents=3 plpart=0.3,Y,Z,2600,3 plpart2=0.3,Y,Z,1500,6 cmd=Toggle_AI_Control@20 camfix=swing camfixnow viewat=... softreplay=22,13,0 tomonitor=44 wingshots=... wingstudio=56`, Y and Z the rear wing's centred place):
- **The rTrainer** (the profile's car): its rear wing hit on the grid at 13.6 s of the session (its high half hangs) and at 16.6 s (its crease down to 72 N); the AI drives the car from 20 s; at 25.8 s the air tears the hanging half off at speed (its object tumbles behind the car); an instant replay in the car at 32 s from 13 s; back to the monitor at 44 s (its replay from 24 s); the session's `.Vcr` in the studio from 13 s. The hanging piece on the car as drawn (`wingshots: PLACE K soft:`: its panels' mean offset and turn from their rest):

| moment | live | instant replay | monitor's replay | studio | before (run again: instant / monitor's) |
|---|---|---|---|---|---|
| 14.0 s (just hit) | 228.4 mm, 64.6° | 219.4 mm, 60.6° | — | 227.6 mm, 65.2° | 238.4 mm, 66.4° / — |
| 16.8 s | 242.5 mm, 73.7° | 241.7 mm, 73.0° | — | 242.3 mm, 73.5° | 247.2 mm, 76.3° / — |
| 22.0 s (driving) | 220.1 mm, 60.9° | 221.1 mm, 61.4° | — | 221.0 mm, 61.3° | 224.8 mm, 62.6° / — |
| 24.0 s | 208.9 mm, 56.7° | 208.1 mm, 56.4° | 209.4 mm, 56.8° | 208.5 mm, 56.5° | 215.9 mm, 59.2° / at rest (no hanging half) |
| 25.5 s | 209.6 mm, 56.5° | 210.5 mm, 57.0° | 209.7 mm, 56.5° | 209.5 mm, 56.5° | 216.4 mm, 60.1° / 141.2 mm, 35.5° |
| 25.8 s (torn off) | 9.9 mm, 3.9° | 9.5 mm, 3.6° | 9.6 mm, 3.7° | 9.6 mm, 3.6° | 16.1 mm, 5.9° / 11.2 mm, 4.3° |
| 30.0 s | 13.2 mm, 4.9° | 14.2 mm, 5.3° | 13.0 mm, 4.8° | 14.0 mm, 5.2° | 63.6 mm, 25.5°, a panel off (none live) / 9.5 mm, 3.4° |
| 32.0 s | 12.6 mm, 4.8° | 11.9 mm, 4.5° | 12.6 mm, 4.8° | 12.6 mm, 4.8° | 91.5 mm, 38.5°, a panel off / 8.1 mm, 3.0° |
| 42.0 s | 14.5 mm, 5.4° | — | 14.6 mm, 5.4° | 14.6 mm, 5.4° | — / 10.8 mm, 4.0° |

  - The moment of the tear, the half hanging before it, its object on the track after it, the folds: the same in the three replays as live, within about 1 mm and half a degree (9 mm just after the hit, when the half swings fastest between two records); going back (the instant replay from 13 s, the monitor's from 24 s, the studio's seek) gives the state of that moment. Before, run again: other folds, a panel come off in the instant replay that never came off live, the monitor's replay starting with the wing whole and its half's object already on the track at 24 s (the end's state: its tear is at 25.8 s).
  - The half's object (on the track from 25.8 s): its panels still tremble live (a free piece's panels meet no ground: roadmap); the replays show its trembling within its amplitude (5 to 15 mm).
  - At the monitor (48 and 52 s): before, the wing drawn on the car in its garage with its torn half still missing (the history still had it cut); after, the wing whole, its half lying on the track where it fell.
- **The rF3** (`veh=rF309.veh`), the same hits at its rear wing (its high half hangs at 13.6 s, torn off by the second hit at 16.6 s, standing on the grid behind the car; a panel of the remaining half comes off at speed): live, the instant replay and the monitor's within 1 mm and 0.2° (the panel off at the same place, (41.18, −4.71, −287.01) at 30 s); before, run again, that panel came off 72 m from where it did live and, in the monitor's replay, not at all. At the monitor, before: the remaining half's panels still hanging under the car in its garage (`soft pieces: ... 3 pieces on, ... 2 panels off` every second); after, the wing whole.
- The studio drew the player's car with the profile's car when the file's is another (here the rF3 of `veh=`, a run-only choice): not of this change; fixed on 26 November 2026 ("Replay Studio and the game's files (the game's rule)", the player's car of a file); the rTrainer's run is the studio's test.

**Checks** (25 November 2026):
- Harness (float and PC, against `refs_base` and `refs_pc`): the 32 outputs identical in each (`wall` −222.82 (−252.9), PC −222.40 (−252.6)): the harness's cars have no pieces and no monitor.
- PC smoke (`OWChallenge06`, 0 and 2 workers): identical to the byte to each other and to the reference (`log_ref_current.txt`): `phys_repair`'s report is the drawing's and the replay's only (the smoke does not record: no record is made there).
- `tools/simscan.py`: `phys_ai_ahead` reaches what it reached on `main` (0 writes, 0 escapes, the same 20 reads): the records are made on the main thread, in the drawing's frame.
- `tools/check_build.py --zlib`: 92 sources compiled, 0 failed; `tools/doc_refs.py`: 0 broken.
- The PC (Release) and the VPK build without a warning.
- Vulkan's validation layer (`--Validation 1`) on the rTrainer's whole run (the car, the two replays, the studio): `vulkan: validation: 0 errors, 0 warnings`.
- The files: an independent reading of the `.Vcr` written (outside the repository: the frames after the header's −10 marker, element by element to the file's end) finds 0 bytes left over, every class 7 element at most 112 bytes (the records' at most 72); the port before this change plays a file with the records (it skips the sub-type it does not know, as the game does); this change plays a file written before it (`replay: the soft pieces run again (no records)`, the studio's buttons, its time to the end).

**Cost** (PC):
- Making the records: 0.02 to 0.04 ms of the CPU per second of play (about half a microsecond a frame); drawing a replay from them: 0.07 to 0.10 ms per second, each state made again only when its records or their share changed (and its buffers written as live: only the parts drawn).
- The records: a car driving with a hanging rear wing or half a wing makes about 20 a second (72 bytes each in the recording: 1.4 KiB a second before the file's gzip, about 5 MiB an hour); a piece lying on the track about 1.6 a second (its panels that still tremble); a car whose pieces do not move none. The rTrainer's run (330 s of session headless, its rear wing half torn off at 26 s): the recording's stream 1,208 KiB, of them 474 KiB of records (6,203 of the car's piece, 524 of the half on the track); the history kept for the instant replays 621 KiB. The rTrainer's run with the studio (56 s): 965 records kept (83 KiB); its `.Vcr` 107 KiB (gzip 9), 208 KiB decompressed, of them 966 elements of records (57 KiB).
- The `prof` lines: unchanged in the smoke (it does not record) and in the recorded runs (`prof replay`: 0.002 ms a frame of the recorder's passes before and after; `prof phys` 0.02 ms).
- The Vita (`~Soft Pieces` 0: the panels stand): records only when a half is cut or a state made or given back (a few a race); the history and the save of the live states at an instant replay a few KiB.

### The car repaired back at the monitor (the game's rule) (28 November 2026, `spec_deformation.md` §3 to §5, §12, `spec_replay.md` §10.1)

**What the user saw.** In the port, the SSTR's Ferrari 360 Challenge Stradale hit a wall at Brianza_JR in a test day and came back to the monitor with its rear left crushed. In the real game, the same test with a 360 Modena: back at the monitor the car is whole. The port followed `spec_deformation` §5 as read on 23 and 25 November 2026 (the dents kept at the monitor, a replay alone trimming them to 7.5 cm); an observation of the real game beats a reading, so the executable was read again.

**The game's rule** (read again in the exe, another working copy; `spec_deformation` §12 says what the earlier reading got wrong and why):
- The return to the monitor (`sub_4BC7C0`) resets the player's car with its first argument 0 (`sub_480D90` → `sub_590210(0)`); so does the getting in (`sub_4BC3B0`). For a local car `sub_590210` posts a message class 1, sub-type 8 of 4 bytes, the clock (`dbl_9D5C80`). The messages go into the frame's queue, which the session's loop drains at **every frame**, live as in a playback (`sub_463F90` → `sub_492E30` → `sub_491C60`): the message calls `sub_58FEB0`, the **full repair** of every deformable instance whose list holds an operation (type 2: every vertex at its rest place; `sub_58D010`) and the HUD's eight places at 0. Back at the monitor the body is whole, its hull too (the `CollTarget` mesh is one of its meshes).
- The two repairs: type 1 brings every vertex within 7.5 cm of its rest place (`sub_58CFC0`: the repair at a stop, class 5, whose HUD places go down to 1 at most), type 2 is the full repair (`sub_58D010`: the reset's). The reading of 23 November had them the other way round.
- A repair joins only a list that holds an operation (`sub_58CFC0`, `sub_58D010`).
- What else the reset gives back: every piece's record on the car (`sub_5900A0`: the wings, the tyres and spindles, the twelve `DEBRIS`), the physics read again from the files (`sub_5A71A0`; the player's full model built again, `sub_581220`), its physics time set to the clock (+0x286C, so that its next dents come after the repair). The pieces knocked off stay on the track until `Parts Duration` (`spec_circuits` §10.6).

**The port, item by item at the monitor** (before → now):

| What | The game | The port before | The port now |
|---|---|---|---|
| The body's dents, every LOD | full repair (1, 8) | kept | repaired (`body_reset`) |
| The hull the other cars meet | the same mesh, repaired | kept | repaired (`phys_body_reset`) |
| The HUD's eight dent places | 0 (`sub_58FEB0`) | 0 (`to_start`) | 0 |
| Wings and `DEBRIS` torn off | back on the car (`sub_5900A0`) | back (`phys_repair`, `spin_car_repair`) | unchanged |
| Pieces knocked off, on the track | stay | stay | unchanged |
| A wheel torn off, a bent wheel (its toe and camber: the steering pulls), a puncture | the physics read again (deduced, **M**) | mended (`phys_repair`: `wheel_off`, `bend`, `bend_camber`, `flat`) | unchanged |
| The aerodynamic damage (body, wings, diffuser) | the physics read again | cleared (`phys_repair`) | unchanged |
| The engine (failed, its life) | prepared again (`sub_581220` → `sub_57F6F0`, `spec_annexes_physique` §2.2) | its life drawn again at the placement (`failure_prep`), `engine_dead` cleared | unchanged |
| The brakes (discs, temperatures) | prepared again (`sub_57F6F0`, `spec_freins_moteur` §3.2) | new discs at the placement (`place_core`) | unchanged |
| The tyres | new (the physics prepared again) | new (`phys_new_tyres`) | unchanged |

**The port's choices at the monitor** (each already undone by the reload, unchanged): `~Hub Damage` (the hubs mended, `phys_repair` → `hubs_now`), `~Part Half Torn Off` and `~Part Torn Off By The Air` (the halves back on the car; a half's object on the track stays), `~Soft Pieces` (the panels back at rest, `spin_car_soft_reload`; any repair, the stop's trim or the reset's, also puts them at rest: `soft_dent`), the port's dent rules (`~Dent Falloff`, `~Dent Crush Along The Hit`, `~Dent Folds`, `~Dent Yield Memory`: they shape a dent only; a repair puts the vertices back whatever they did), the followers (`~Lights Follow The Body`, `~Parts Follow The Body`: they follow the repaired body). `~Deform AI Cars` only says whether the AI's models are dented; an AI car never goes to the monitor.

**The replays.** The message (1, 8) is recorded with its 4 bytes, the reset's clock, as the game's file has them (`spec_replay` §10.1; the port wrote the header alone until now); its reading gives the full repair at that time (a port file of before has no payload: the element's time). An instant replay in the car or at the monitor (`Auto Monitor Replay`, the tape delay) and a `.Vcr` in the studio show the car dented until the moment it went back to the monitor and whole from that moment; a replay going back before it shows the dents again (the lists are done again from rest up to the time drawn, `sub_58C270`).

**Fixed:**
- `deform.h`: the types by the game's numbers, `DEFORM_TRIM` 1 and `DEFORM_REPAIR` 2 (the two names were the other way round); `deform.c`: a repair is not put in an empty list; the scores of a full list by number, as before.
- `physics_service.c`: `phys_repair_body` (the stop's repair, the player's and the AI's) puts the trim (type 1); `phys_body_reset` puts the full repair (type 2) in the loaded car's hull and the caller's queue; `phys_dent_off` (port tool).
- `race_session.c`: `body_reset` (the return to the monitor after `to_start`, and the getting in): the message (1, 8) recorded, the hull and the drawn body repaired from the next frame, the HUD's places at 0; the playback's (1, 8) is the full repair at its payload's time, the stop's (5, x) the trim; a line in the log for each repair (`dents: car N full repair (type 2) ...: V vertices of its drawn body off their rest places before, 0 after`; `body reset (...): V vertices of the hull off their rest places before, 0 after`).
- `replay.c`: `replay_body_reset` (was `replay_body_trim`) writes the 4 bytes.
- `spin_soft.c` (small, isolated): `soft_dent` takes either repair; `spin_car_dent_off` (port tool).

**Tests** (PC, a window of 1,280 × 720, sound at 2 %, `nopad`, `--NoFocusPause 1`; the pictures kept outside the repository). Existing test words, a wall then the garage: `race drive log track=Brianza_JR walldrive steps=1 nopad rfm=... veh=... camfix=3 camfixnow viewat=-1.7,1.1,-3.9,0,0.35,-1.0 tomonitor=45 wingshots=26,36,40,44,48,52,60 wingstudio=66` (the car driven from its grid slot into the first chicane's barrier at about 170 km/h, back to the monitor at 45 s, a picture from the same place in front of the car at each moment in each place: in the car, in the monitor's instant replay, at the monitor, in the session's `.Vcr` played in the studio):
- **The Hammer** (`SRGrandPrix05.rfm`, `Dapony_Auto_18.veh`, the game's own series): its nose crushed against the barrier (1,103 vertices of its drawn body moved, 10 of its hull). Back at the monitor: `body reset (back to the monitor; class 1, 8) at 45.00 s: 10 vertices of the hull off their rest places before, 0 after` and `dents: car 0 full repair (type 2) at 45.00 s: 1103 vertices of its drawn body off their rest places before, 0 after`. The monitor's picture of its garage: before the fix the grille and the bumper pushed in, now the car whole. The monitor's instant replay (36 to 44 s) and the `.Vcr` in the studio: the nose crushed until 45 s, the car whole in its garage from 48 s (before the fix the studio's file showed it dented in its garage).
- **The SSTR's 360 Challenge Stradale** (`rfm=Shift_Street.rfm veh=Ferrari_360CS_01.veh`, the user's car; a test root that is no installer's copy, its folders joined to a clean rFactor 1 and its `Mods` to the mod's archive): its front crushed (36,089 vertices of its drawn body and 887 of its hull away from rest), 0 after the reset; at the monitor, before the fix crushed in its garage as in the user's picture, now whole; the monitor's instant replay shows it crushed until the return. Its `.Vcr` did not reach the moments in the studio within the run (that series' studio phase was not looked into here).
- **The rTrainer** (`OWChallenge06.rfm`), a private test day as the user's (`drive log track=Brianza_JR testday testpriv walldrive steps=1 nopad rfm=OWChallenge06.rfm tomonitor=30`): its nose against the pit lane's wall at 31 km/h, 54 vertices of its drawn body and 12 of its hull moved, 0 back at the monitor.
- Every getting in logs its reset (`body reset (getting in; ...)`); on a session's first one the lists are empty and take no operation.

**Checks** (main c1db875, then the branch): the harness's 32 outputs identical in float and PC (`wall` −222.82 and −222.27: the harness's cars have no grid key, nothing is dented or repaired there); the PC smoke (`OWChallenge06`) 8dbc545ff42e at 0 and 2 workers, as main and the reference, and the smoke in the rain efac0b44e23c, as main: the smoke has no repair, and its one getting in finds empty lists; `tools/simscan.py`: `phys_ai_ahead` reaches no write, the same 21 reads (the AI's passes never reach the dents); the VPK and the PC built without a warning from the compilers (a CMake `unused-cli` note at the PC's reconfiguration); `check_build` 110 sources, 0 failed; `doc_refs` 0 broken; `make_public_release` 0 blocking. Cost: a reset does the repair once on the car's dented parts (the Hammer's: 0.4 ms of the CPU); nothing every frame (the smoke's `prof` lines as main's).

**Not ported, with the reason**: the AI cars the game resets with 0 (a car put in its garage for good at the end of a stop, `sub_4292C0` event 6; the session's simulation, `sub_4C0F30`): the port parks them as they are, their damage and dents kept (it never read their physics again there); the roadmap's "The repairs against the real game, the cars reset in their garage by the AI's stops". The time of a stop's repair (5, x): undefined in the game, the message's time here.

### Animated objects of the tracks and the cars, cameras: what remains (the game's rule) (16 November 2026, `spec_circuits.md` §11, `spec_cameras.md` §7)

Work items 7 and 12 of the inventory. Read again in the exe (copy `p2_2`): the engine's texture animation (`sub_5D12F0`, `sub_5D1400`, `sub_5D1350`, `sub_5D1640`, `sub_5D1770`, `sub_5D1510`, `sub_5D0950`), the number pylon (`sub_4BAF80`, `sub_4B7670`), the steward's lights (`sub_48BD00`, `sub_487BF0`, `sub_487B50`, `sub_487D30`, `sub_489470`), the safety car (`sub_5B2BA0`) and the animation of the cars (`sub_58D890`, `sub_58F0A0`, `sub_58B9E0`, `sub_58BF10`), the service view (`sub_562CA0`, `sub_563220`, `sub_563750`, `sub_439D70`, `sub_439840`, `sub_437CE0`), the director (`sub_43C210`, `sub_435FA0`, `[AUTOLAUNCH]` of `config.cpp`), the look back (`sub_4390B0`). The rule is in prose in the specs; what follows is what the port does with it.

**What the game does, in short.**
- **Texture animation**: a stage with pictures `<base>NN` has an order, a mode (1 loop, 2 once, 3 back and forth, 4 once then instance off; 0x100 skips entry 0; the others, among them the 6 of the sky and the lights, do not move by themselves) and a rate; one clock per material, "due" one frame in each period of game time; one counter per primitive, which advances at each drawing of its mesh in a view when the clock is due; stopped, file 00. A stage of mode 1 to 4 plays from the loading (flags of Essington, glows, lights).
- **Pylon**: every second of real time, the track's texture named by `ScoreboardBackground` takes back its picture and receives, in the font `ScoreboardFont`, the numbers (VEH `Number`, 7 characters) of the first `ScoreboardMaxEntries` places, from (StartX, StartY) by (IncX, IncY), at the scale (ScaleX, ScaleY).
- **Caution lights** (`CautionLight<NN>` and `CAUTIONGLOW<NN>`): stopped at loading; the steward gives them 1 under yellow (states 1 to 5), 0 otherwise (2 in a stopped session): 1 = play then picture 1, 0 = hold then picture 0. **Pit entry lights** (`PITLIGHTIN`, `PITGLOWIN`): stopped at loading, state 1 at the start of each session.
- **Roof lights of the safety car**: its "active" byte (+0x17AF) is the warning byte of its car; `WARNINGLIGHT` takes picture 1 and plays while it leads, picture 0 and stops otherwise. `Warning Light Anim Speed` is never read. The Hammer (mode 6) thus stays on its file 00, transparent; the Samur of RallyWorld turns 1, 2, 3 at one picture per second.
- **Suspensions**: the meshes of the `xxSuspIns` (otherwise of `SUSPENSION`, shared between the wheels by proximity) are pulled towards the wheel according to their |x| (`xxSuspConn`: inner and outer points), for the car being watched (`Player Detail` ≥ 1) or all of them in replay, within 50 m, according to the display mode; steering wheel, arms and suspensions stop beyond 400 m.
- **Cameras**: the "imposed" view at the service calls an **empty** method in 1.255 (nothing changes; the internal cameras `LEFT_OF_PITS` / `RIGHT_OF_PITS` of modes 0x12 / 0x13 are never seen). The director is armed only by the kiosk mode `[AUTOLAUNCH]` `QuickRace` of `Config.ini` (1 to 15 s). The look back also works at the monitor. `CATSTEER` has no installed content. `Forced Driving View`: multiplayer only.

**Ported.**
- `texanim.c` / `texanim.h` (new, common): clocks per material name, `texanim_tick` once per frame in `track_publish` (game time of the frame), the engine's four calls, the step at each drawing.
- `track.c`: one batch per instance and material for the animated materials (mode 1 to 4) and for the steward's lamps (`BAnim`: animation and textures of its files; the step when the batch is drawn in a view, `banim_drawn`); the lamps (`lamps_prepare` by the names, `lamps_apply` at each `track_publish`, `track_caution_lights`, `track_pitin_lights`); the pylon's batches (`track_set_scoreboard`); a `track anim:` line in `log.txt`. `STARTLIGHT` and `PITLIGHTOUT` keep the earlier model (`apply_signals`), which shows the same pictures once the session has begun.
- `pylon.c` / `pylon.h` (new, common): keys of the GDB and the game's defaults, ISI sheet, background picture (read while the track loads), composition on the processor (bilinear glyphs on the picture, like the game's drawing), two "face" textures written in turn (the GPU reads the other); `pylon:` line in `log.txt`.
- `race_stewards.c`: the state of the caution lights at each pass of the steward, the pit entry at `steward_reset`; the numbers of the cars (read once per session) and the order (`race_standings`) for the pylon; the warning byte of the safety car (`AiYellowInfo.sc_on`); the context of the suspensions (`spin_set_susp_frame`); the director (`director_frame`, the camera commands ignored while it is armed); the look back at the monitor (`race_monitor_look`, called by `main.c`).
- `spin.c`: `WARNINGLIGHT` and the animated materials of the cars through `texanim` (one step per view, the cars of a model together; every image of the material, `SpinModel.frame_tex`, 8 at most until 20 November 2026); the old blinking at `Warning Light Anim Speed` is removed; the pulled suspensions (`susp_prepare` when a race model loads, `susp_begin`, `susp_vbo`: the pulled vertices of a car written into a block of the graphics card per car and per frame, kept for its other views; ring of 12 per part, 4 cars per frame at most in replay; dynamic ring without a limit since the evening, see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)"); the 400 m gate keeps the last angle of the steering wheel; the sphere of the headlights' receivers is that of the file (§ "Headlights", continued).
- `camera.c` / `camera.h` (new, common): the director (the game's `rand()` through `gamerand.h`); `director:` line in `log.txt`.
- Test words: `director` (the director armed from 1 to 15 s from the start of the session, like `QuickRace`).

**Checked** (16 November 2026, after the rebase on main da678c8):
- Harness (`-ffp-contract=off`): exact `wall` line (0.186 m, 8 impacts, engine intact, x −221.35, wall −251.4), 32 outputs identical to `refs_base`. Step E (`tools/simscan.py`): `phys_ai_ahead` reaches the same functions and the same writes as before (the counters `g_tq_*` of `track_ground`, already there on c85eff5); nothing new is reached.
- PC (copy of `rfpc` 3f0334e, sound at 2 %): smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` identical byte for byte to `log_ref_current.txt` (da678c8), `workers=0` and `workers=2` identical (the simulation is not touched). Jacksonville500, NSCRS, `yellow skipform`: `pylon: JACKSON_SCORETOWERBG.TGA 128x512, font JACKSON_SCOREFONT01.TGA cells 20x24, 9 places, start (27.0, 7.5) inc (0.0, 55.0) scale (2.20, 1.70)`, one picture per second in 0.4 ms, the orange numbers of the first nine places in the cells of the tower (screenshot in swingman from the grid); `track anim: 18 animated batches … lamps 9 (9 lit; caution 1, pit entry 1)` during the yellow, 5 steps per second and per batch seen (period 0.2 s), off (`0 lit`) before and after. Brianza_JR: 4 batches of the pit entry, state 1 from the start of the session.
- Vita3K (lock taken and given back, `autotest.txt` removed): Jacksonville500, the profile's series, `yellow skipform`: 60 fps, pylon composed in 1.8 to 2.8 ms once per second (the emulator's processor), the 9 lights on during the yellow; Brianza_JR, `rfm=OWChallenge06.rfm director`: `spin: suspension pulled with the wheels: 8 parts, 2064 vertices (FL Debris1, FR Debris3, RL Debris2, RR Debris4)` for the rTrainer and 4 parts, 1,047 vertices for the rF3 AI, 6 to 8 pulled parts per frame at 60 fps (`update` 1.6 ms, `draw` 6.7 ms), arms of the rTrainer intact in swingman; the director changes the camera every 1 to 15 s (`director: armed, 1 to 15 s … 4 changes`). Nothing to put in `port.h`: the pylon costs a few milliseconds once per second, the suspensions and the animations a copy of vertices or a counter per frame.

**Remaining differences, with the reason.**
- The step of an animation is per batch (an instance and a material) and not per primitive: a batch of the port groups the primitives of a material in an instance; two primitives of the same instance and the same material cannot have two different pictures in the game either, unless only one of them is drawn (cut by the view), which the port does not tell apart.
- ~~The cars of the same model share the animation of their parts~~: each car has its counters since 16 November 2026, evening (the counter is in each primitive of the drawn instance, `sub_5D1350`), see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".
- Suspensions: ~~the wheel's camber is not pulled~~ and ~~4 cars per frame in replay~~: taken up again in the evening (wheels of the full physics in the orientation of their body, suspension turned by the camber of the hub carrier, no limit) and ~~outside the conditions, the rest shape~~ (each wheel keeps the last pull, as the game's mesh keeps its last shape), see "Dynamic reflections, wheels and suspensions, animations and instruments per car, sound of the cameras, what remains of the HUD (the game's rule)".
- The kiosk mode `[AUTOLAUNCH]` (launching a quick race or the demonstration page on its own after `LaunchTime` seconds of inactivity at the main menu) is ported since 16 November 2026 (evening), with the session without a local player's car that it asks for: "Small systems of the game (the game's rule)". The director can also be tried on its own with the word `director`.

### Player physics: what remains of work item 10 (the game's rule) (16 November 2026, evening, `spec_annexes_physique` §13, `spec_aero_joueur` §15, `spec_ai_physics` §19, `spec_physique_inventaire` §9, dated complements of the other specs)

Read again in the exe (copies `p1_frmot` and `p1_pneu`). The rule is in prose in the specs; what follows is what the port does with it.

**Ported** (`physics.c`, unless stated):
- **The game's draws** (`spec_annexes_physique` §13.2). The two shared tables (u = rand/32,767, ν = rand × 2/32,767 − 1, **uniform**) and their one-byte counter are those of the effects (`particles_shared_tables`, given to the physics by `race.c`, `phys_set_shared_tables`); without them (harness), the physics makes its own the same way from seed 1. The physics draws from them where the game draws from them: damage (u of each tearing off, body/diffuser share, buckle, cut; ν × 9 at the launch of a part, instead of the port's `rnd01` draws), failure at zero life and its effects, timers and failures of the AI, starter delay (ν, instead of a Gaussian), engine life and break thickness of the discs (the game's centred draw, `sub_5BD340`: bits of a word of 32 − 16 + ν/2, over √8; the word comes from a sequence of the port, the game's mixing in the clock). Misfires at the end of the tank and of a partial failure read in table u by index (`tank_noise`, `misfire_table`). The sequences `rnd01`, `fail_rnd`, `mech_rnd` and their Gaussians are removed. Only the steps' thread draws: `tools/simscan.py` on `phys_ai_ahead` shows the same reads and writes as before.
- **Jacks** (§13.1): anchor = ground + lift + **ride height of wheel j** (the own offset that the preparation writes through a moving pointer, read as 0 until now) + m·g/(4 × 160,000), m the mass of the multibody's body. Harness `jacks`: Hammer 0.168 → 0.262 m, AE86 0.085 → 0.186 m, NSC 0.173 → 0.287 m (before: the car went down on its jacks, AE86 0.085 → 0.044 m).
- **Radiator cover** (§13.3): the `DEBRIS` part named by `RadiatorCoverInstance`; lost on the player's car, radiator at the last notch of `RadiatorRange` (lift, body drag, water cooling). All the installed files say `RadCover`, which is not a `DEBRIS`: without effect on the installation.
- **Defaults of the damage file**: those of the constructor (`spec_physique_inventaire` §9.1) instead of those of the supplied `damage.ini`.
- **Repair in the pits** (§13.4): the lost `DEBRIS` stay lost (`phys_repair_body` now puts back only the wings, and the wheels with the suspension).
- **Wake** (`spec_aero_joueur` §15): depth of the elements measured from the overall CG aimed at by the placement (z₀ = o_z, `MbCar.o`); point of the player's car at that CG (`phys_draft_point`, read by `draft_update` of `ai.c`); acceleration of the last evaluation: the multibody's body (forces with the reactions × 1/m), the last pass of an AI (`ai_acc_l`), instead of the average of the call or of the tick (`car_accel_end`).
- **AI** (`spec_ai_physics` §19): neutral during `UpshiftDelay` + `UpshiftClutchTime`/2 (down: `DownshiftDelay` + `DownshiftClutchTime`/2) instead of the delay alone; second half of an upshift: the torque passed to the wheels of `sub_597890` (flag `shift_up`, written by the request like the +0x3236 of `sub_5952D0`); start: clutch rate `ClutchEngageRate` × `ClutchTorque` / maximum full torque × (1 + ν/3), u and ν drawn from the shared table by `ai_field.c` (`plant`), **`CLUTCH_RATE_SCALE` (2.5, set by eye) removed**; `LaunchRPMLogic` absent: (300; 400) rad/s (Hammer, NSC, Panoz, Howston had no start).
- **Malformed files** (`spec_physique_inventaire` §9.2): the game's messages to the journal (`load_note`); a player's vehicle whose fitted compound depends on a curve that is absent, empty or without a positive value is refused (`compound_unusable`), like a PM; no installed TBC is concerned (700 curves read again).
- **Oval**: "superspeedway" (Jacksonville500) counts as an oval for the player's gearbox, as in the exe (`sub_48BD00`).

**Read again, nothing to port**:
- **Spin Recovery 2**: the push of 2,000 N is dead code (`spec_aides` §6 bis).
- **Water pressure**: written by `sub_572E80`, read by nothing (`spec_freins_moteur` appendix B); not computed.
- **Message of reason 4**: it is the DAMAGE line of the pit menu (`sub_55DF00(2)`), already ported by `damage_line` (`race.c`); no text.
- **Failure smoke and overheating light**: P₁ to P₃ through `vfx.c` (effects), icon 130 and `LEDSL` through the HUD (work item 5); **limiter** (message and forcing by Autopit): work item 5.
- **`TireCutSharp`**: ported by the detached parts (cut of a recording of a wing or a part); **`apply_impact`** no longer exists: a wing goes only if the model has its instance.
- **Steering**: L(v) and φ′ at the speed of each step since phase 2 (`player_controls`).
- **States 2 and 3 of the stop**: told apart since the pits (`PIT_APPROACH`, `PIT_SERVICE`).
- **`BumpWavelen`** absent: 0.1 m in the TDF reader (`ter_commit`), like the game. Material without `Dry`: 0 (64 installed wall blocks).
- **Freewheeling below `MinSpeed`**: the oscillation of the one-body model went away with the multibody (harness `coastw`, `spec_integrateur` §9).
- **Keys without a default** (`EngineInertia` and the six of the gearbox): the game's value is that of the stack (`spec_physique_inventaire` §9.3); the port keeps its fallback, named in the status line.
- **Precision**: the game computes at 24 bits (Direct3D 9 without `D3DCREATE_FPU_PRESERVE`, `spec_multicorps` §18); the port's multibody is in float. **Fixed during the night**: the simulation goes back to 53 bits ("Player physics: end of work item 10").

**Measurements**:
- Harness (`-ffp-contract=off`): `wall` `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.34 (wall -251.4)` (−221.35 before: the starter delay follows ν, and the draws of the damage). `refs.sh` against `refs_base` (eb177d0): 25 outputs identical; `wall`, `collide`, `mbrest_ae` change (draws: starter, damage) and `aibrake`, `aicap_nsc`, `aistatic`, `drive` (shifts, start and `LaunchRPMLogic` of the AI).
- PC (rfpc 03086be, copy of `runsmoke`, `--Headless --QuitAfter 20000`, sound at 2 %): `simlog` identical to the byte between `workers=0` and `workers=2` (3,320 lines); against `log_ref_current` (eb177d0) the first difference is the order of the grid at step 60: the preparation of the cars now draws from the shared table (starter, discs, life, timers, start of the AIs), which the effects also read.
- Vita3K (Brianza_JR, `walldrive partlog laps=2`, the profile's car): `prof: player` 1.55 to 1.88 ms per frame with and without this work (same car, same session): no measurable cost, nothing to put in `port.h`.

**Remaining** (reason; everything has been done since, "Player physics: end of work item 10"):
- **Timer 0.22 + 0.03·ν of the AI's green light** (`sub_5952D0`): the game draws ν at the moment of the request, which the port makes in the AI's passes, on the worker threads, which draw nothing; to be ported by a ν drawn at the green light on the steps' thread.
- **Waypoint of the aids** (`spec_aides` §7.8): the game's search (box of the waypoint, full walk weighted in height) is described; `race.c` keeps its local descent.
- **`CenterWheelsOnBodyX`** (no installed car) and **`VehicleConfig*.ini`** (no installed file): described (`spec_physique_inventaire` §9.4, §9.5), not ported.
- **24-bit precision**: the quantities that the port keeps in double (temperatures of the oil, the water and the tyres, wear, engine life) stall in the game as in float; to be taken back to float if the measurement on the running game confirms it. (Wrong: the game computes the simulation in 53 bits; the doubles are right.)

### Player physics: end of work item 10 (the game's rule) (16 November 2026, night, `spec_ai_physics` §20, `spec_aides` §7.10, `spec_physique_inventaire` §9.6, `spec_transmission_joueur` §12, `spec_integrateur` §10, `spec_multicorps` §19, `spec_pneu_joueur` §12)

The five remaining items of the previous section, read again in the exe (copies `p1_frmot` and `p1_susp`). The rule is in prose in the cited specs.

**Ported.**
- **Timer of 1st gear at the AI's green light** (`sub_5952D0`): in a race, at the green and in the second that follows, a request for 1st from neutral arms the shift at 0.22 + 0.03·ν. The AI's controller (`ai.c`, steps' thread, order of the cars) draws ν from the shared table (`particles_nu`) when the copy is in neutral without a shift (`phys_ai_first_gear_ready`) and passes the timer in `PhysInput.ai_first_timer`; `request_gear` takes it and launches only from neutral (not from reverse). The AI's passes on the worker threads draw nothing (`tools/simscan.py`: same reads and writes as before).
- **Nearest waypoint** (`sub_41AEE0`, `sub_4322E0`): `track_aiw.c` `track_nearest_wp` (walk by the next then the previous, box of the waypoint at the collision widths, full walk weighted in height over the game's paths, key `pitlanes` of the AIW) for the aids, the pit worker and the free objects; the local descent and the periodic search of `race.c` are removed.
- **`VehicleConfig*.ini`** (`sub_47BA20`, `sub_47FD30`, key `sub_4786C0`): read in the GDB's folder at each track; the first entry with the name of the vehicle's key comes before `TrackConfig`; the game's messages to the journal. **`TrackConfig`**: the **last** `*` entry (`sub_585B80`), plus the first. **`CenterWheelsOnBodyX`**: middle in x of the box of the root instance (that of the feelers). Checked on test files outside the installation (test GDB, copy of the rTrainer): entry with a list with the name of the NSC key (level 2 instead of that of `TrackConfig`), class `HammerGT` applied, class absent (the base list stays, `TrackConfig` not consulted: Joesville 0 instead of 2), malformed lines noted; `CenterWheelsOnBodyX: x of the middle -0.0032 m (box -0.6109 to 0.6046, mean of the wheels -0.0004)`. No installed file is concerned.
- **Gear shown**: the gear **engaged** (`sub_593310`), so N during the delay of a shift, for the HUD, the cockpit's screen, the reversing lights and the car recorded in the replay (`phys_gear_shown`; the AI is in neutral during its shift). The sound keeps `phys_gear`.
- **The player's shift delay in double**: read in double (`hdv_d`) and counted down from the step in double, like `sub_577170` under the 53-bit precision: 0.25 s (Hammer) ends at the 91st step, 90 steps in neutral; 0.1 s at the 36th.
- **Integrator**: no more bound of 64 trials per step (the game has none; the floor of 2⁻¹⁸ s bounds a step to 729 trials). Never reached: harness and smoke identical without it.

**Read again, nothing to port.**
- **`AllowManualOverride`** is read only by the sequential requests (0x57C0FC): the direct selection and Neutral always go through, like the port.
- **Type of a direct selection** in the history: 1, the origin (the port does it); **driver's throttle**: after the swap of Auto Reverse or Autopit, before the aids (the port does it).
- **Integrator §8.3**: settled by the transmission's spec (`BaulkTorque`, c_s, `ClutchFriction`).
- **The game's specialised solvers** (0x625BE9 to 0x62B2D6): the general solver unrolled, same order of operations; the port unrolls in the same way.
- **Axis of the wheels**: the carrier's first axis for the four wheels (towards the left), plus the buckle; that is what the port assumed.
- **Tilted body that rolls**: gone with the multibody (harness `burst` Hammer: 0.000 km/h after 2.5 s, still afterwards).

**The game's precision (established in the exe).** Direct3D 9 puts the thread in 24 bits, but `sub_60CB00(0x200)` puts the x87 FPU back in **53 bits** at the entry of the general pass `sub_4625A0`, of the step `sub_581500`, of the preparation `sub_581220`, of the 40 Hz state `sub_5A6500` and of 11 other functions of the simulation, and `sub_60CB40` gives it back at their exit. The whole simulation therefore computes in double precision (`spec_multicorps` §19, which corrects §12.4 and §18). Consequences:
- the quantities that the port keeps in double (temperatures of the oil, the water and the tyres, wear, engine life) are right; nothing is taken back to float;
- the player's shift delay is moved to double (above): its countdown ends differently in 24 bits;
- the multibody and the free objects stay in float, port choice (spec_multicorps §12.5, cost on the Vita): rounding difference only (harness `wall` −221.35 in float, −222.12 with `MB_DOUBLE`; `mbtime` +4 % in double on PC); since 20 November 2026 the PC's multibody is in double, like the game ("Multibody in double precision on the PC");
- the measurement that would confirm it on the running game: a breakpoint just after the call of `sub_60CB00` in `sub_4625A0` (0x4625CB), precision field of the control word = 0x200; it is no longer needed.

**Measurements.**
- Harness (`-ffp-contract=off`): `wall` `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` (−221.34 / −251.4 before: the shift delay in double). `refs.sh` against `refs_base`: 26 outputs identical; `wall`, `aids_ham`, `tdrive_ham`, `slow_rt`, `mbtime_nsc`, `mbtime_rt` change, all through the delay in double (with the delay in float, the 32 outputs are those of `refs_base` to the byte: objects, timer, waypoint, `VehicleConfig` and `CenterWheelsOnBodyX` do not touch the harness).
- PC (`rfpc` 3461ee9 with this repository, `--Headless --QuitAfter 20000`, sound at 2 %): smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` identical to the byte between `workers=0` and `workers=2` (3,320 lines); against `log_ref_current` (fd3433d) the first difference is at step 660 (`aic`): the AIs' timer of 1st gear at the green. No "not a number" state in any test.
- Cost: the timer, the waypoint and the configurations cost nothing measurable (one draw per AI at the start; the search for the waypoint stays local as long as the point is in the box).

### Multibody in double precision on the PC (the game's rule) (20 November 2026, `spec_multicorps` §19, §20)

Roadmap item "Multibody model in double precision on the PC". The user's decision (17 November 2026): the PC computes as the game, the Vita keeps the lighter (float, NEON). The difference is one named line of the table of the port's choices.

**The game's rule** (read in the exe, copy `p2_4`; `spec_multicorps` §19 and §20).
- **Precision of the computation.** Direct3D 9 leaves the main thread's x87 FPU at 24 bits, but `sub_60CB00(0x200)` puts it at 53 bits at the entry of 15 functions and `sub_60CB40` gives the old field back at their exit. Eight of them are in the call tree of the world pass `sub_4625A0` (which is one of them: every step of 1/360 s, the player's physics, the AI's controllers and passes, the objects, the contacts), among them the player's step `sub_581500` and its preparation `sub_581220`; the seven others run outside it (the track's objects at the load, the frame limiter, the 40 Hz state…). So every computation of the simulation is done with 53 bits of mantissa (and the x87's extended exponent); the rendering, D3DX's conversions, the interface and the pose of the vehicles at the frame's clock (made by `sub_463F90` after `sub_4625A0`) stay at 24 bits.
- **What is stored in float and in double** (the x87 memory operands of the call trees counted by width; no SSE instruction in them):
  - the multibody (stages `sub_623410` and `sub_623640`, assembly, general solver, reactions, rest of the wheels, legs): entirely in double, 212 field reads and 60 writes, not one float;
  - the rest of the player's car: in double too (4,651 of the 5,186 field reads of the step's tree); its floats come from shared objects (the driver's commands, the track's triangles, the collision object, a few file values);
  - the free objects (cones, signs, parts): bodies in double, integrated by the multibody's own stage functions (`sub_558BF0`); their definitions and contacts in float;
  - the AI (its physical object `sub_5A1290` and its controller `sub_4318C0`): **stored in float** (788 of the 817 field reads of the pass), but computed at 53 bits: an expression is evaluated in the registers in double precision and rounded to 24 bits only where it is stored.

**What "like the game" means, and where the port stands.**

| Part | The game | Vita | PC |
|---|---|---|---|
| The player's multibody (`mbody.c`: bodies, links, the system, its factorisation and solve) | double, 53 bits | float, NEON (`PORT_MULTIBODY_FLOAT` 1) | **double** (`PORT_MULTIBODY_FLOAT` 0, this work) |
| The rest of the player's physics (`physics.c`: tyres, drivetrain, aerodynamics, the efforts given to the bodies) | double, 53 bits | float (`PORT_PLAYER_FLOAT` 1); the slow quantities in double (temperatures, wear, engine life, shift delay) | **double** for the tyres, legs, aerodynamics, engine torque, brakes' discs, controls, aids and the multibody's efforts (`PORT_PLAYER_FLOAT` 0, second part below), the fields it shares with the AI's object, the drivetrain, the bent wheels and the driver's head (third part below), the setup's constants it shares with the AI's object: masses, CG, inertias, springs and dampers, the tyres' and the engine's file values, the starter's timer (fifth part below), the brakes, the aerodynamics, the controls, the CG and the tank of the car without the multibody model and the session's time its step counts (eighth part below), its own constants as the game's doubles (twelfth part below), the aids' float constants with their operands, their line point and headings and the jacks' anchor as the game's (sixteenth part below); the contacts and the damage float, as the game's collision object |
| Free objects (`objects.c`) | bodies in double | float | **double** for the bodies (second part below); definitions, meshes, contacts with the cars and replay events float, as the game's, evaluated at 53 bits (seventh part below) |
| AI (`physics.c` AI passes, `ai.c`) | stored in float, computed at 53 bits | float, intermediates in float (`PORT_AI_FLOAT_EVAL` 1) | **stored in float, evaluated at 53 bits** (`PORT_AI_FLOAT_EVAL` 0, fourth part below); `simmath.c`'s functions in double on the value as evaluated (sixth part below) |

**Ported.**
- The multibody's real type is a build choice (a type cannot change during a run): `mbody.h` takes `double` when `MB_DOUBLE` is defined and `float` otherwise (`MB_FLOAT` says which). `cmake/sources.cmake` names the PC's definitions (`RFV_DEFINITIONS_PC`: `MB_DOUBLE`), which `platforms/pc/CMakeLists.txt` gives to the common sources; the Vita's build defines nothing, so its code and its cost do not change.
- The table of the port's choices has the line `PORT_MULTIBODY_FLOAT` (no key; Vita 1, PC 0). The `port choices` line of `log.txt` shows it (`multibody in float=0` on the PC) and adds `(build differs: …)` when the build does not follow the table. That line had passed 1,024 characters and lost its last choices; it now holds them all (`main.c`).
- In double the multibody does the same operations in the same order (unrolled solvers, programs, the C form of the 4-lane helpers, since NEON is float only): only the rounding changes. `tools/check_build.py` also compiles the files whose types change with the PC's definitions, and the harness with `-DMB_DOUBLE`.

**Measurements.**
- Harness in float (the Vita): 32 outputs identical to the reference; `wall`: `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`.
- Harness with `-DMB_DOUBLE` (the PC): 15 of the 32 outputs change, all by rounding, the new reference of the PC. `mbrest_*` (rest on the track): the worst link error of the start 10⁻¹⁶ m instead of 6·10⁻⁸ to 1.2·10⁻⁷ m, ‖RᵀR − I‖ 10⁻¹⁷ to 2·10⁻¹⁶ instead of 10⁻⁹ to 5·10⁻⁷ (the axes no longer drift), heights and loads the same to the digits printed. `mbtime_*`: trials ±2 out of 7,770 to 9,466. `wall`: final x −222.12 (wall −252.2), `highest origin after the hit 0.186 m, 8 impacts, engine dead 0`. `collide`, `collide_rt`, `burst_ham`, `aids_ham`, `slow_rt`: last digits to a few centimetres. `tdrive_ham`: the same speeds (97.21 km/h at the end instead of 97.24), and fewer flips of the drivetrain's locks (477 wheel releases in 23.8 s instead of 631; at most 9 changes of one lock in a second instead of 18). The 17 others (the AI's modes, tyres, transmission, weather, starter, aerodynamics) do not use the multibody: identical.
- Cost on the PC (x86-64, `-O3`): harness `mbtime` the same within 2 % (NSC 0.069 to 0.072 ms per 1/60 s, Hammer 0.058 to 0.060, both types); smoke `prof phys:` 0.23 ms per frame before and after, the solve per trial 10.5 to 10.9 µs in float, 11.1 to 11.3 µs in double (unrolled form kept by the A/B).
- PC smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`, `--Headless --QuitAfter 20000`, sound at 2 %): `workers=0` and `workers=2` identical to the byte; against the reference of main, only the player's line (`Y=`) changes, from step 900 (2.5 s, position −271.0 → −271.1 m): the car thrown at the walls touches them differently from step 1,380 (contacts, objects woken, severity) and stops 2.8 m further along the wall (−893.4 / −254.3 instead of −893.6 / −251.5). The nine AI cars' lines stay identical to the byte for the 3,320 lines of the run: the AI does not use the multibody.
- The Vita: VPK without warning; its code is that of main for the simulation (the macro not defined).

**What the player can feel on the PC.** Nothing systematic: the car's behaviour is that of float to the rounding. A trajectory that reaches a limit (a contact, a lock of the drivetrain, a shortened step) can part after a few seconds as between two runs of the game on two machines; the drivetrain's locks flip less often at their limit. The AI is unchanged (it computes no multibody).

**Second part: the rest of the player's car and the free objects (20 November 2026).** The same rule (`spec_multicorps` §20), the sister line `PORT_PLAYER_FLOAT` (no key; Vita 1, PC 0), made by `PHYS_DOUBLE` in `RFV_DEFINITIONS_PC` (the PC's build defines it with `MB_DOUBLE`).
- **The type.** `simreal.h` gives `preal` (`double` with `PHYS_DOUBLE`, else `float`), its constants `PR(x)` written as double literals and its functions (`PR_SQRT`, `PR_SIN`… on `simmath.h`). In float a `PR(x)` is the literal with an `f` to the bit: `tools/simreal_check.py` computes both exactly for every constant (467, none differs). In `physics.c` the vector helpers the AI shares (`simvec.h`'s `sim_dot3`, `sim_cross3`, `sim_norm3`, `sim_to_world`) have generic forms for the player (`PDOT3`, `PCROSS3`, `PNORM3`, `PTO_WORLD`: the same operations in `preal`, whatever the type of each vector), `PCOPY` copies between the two types element by element, and `PMEMCPY` refuses to compile a `memcpy` between arrays of two types (it found 18 such copies during the work).
- **In double on the PC** (`physics_tyres.c`, the functions of the player's step): the tyres (`tyre_eval`, `tyre_after`, `mb_tyre`, the contact patch and its ground grid, the wetness), the legs, bump stops and their efforts, the aerodynamics (forces, heights, wake), the engine's torque and the throttle chain, the brakes' discs, the controls, steering and aids (Brake Help, Steering Help, Spin Recovery, Autopit), the tank, and the multibody's glue (evaluation, trial, step, the efforts given to the bodies); stored in double: the tyre's constants and state (load cubics, peak slips, camber shape, heating, Φ, F̂, the evaluation's load, deflection and camber, the static anchor), the legs, the discs (temperature, thickness, torque), tread and air temperatures, pressure, the aerodynamic heights and normals, the steering of the step, the tank's mass, the life's severity, the jacks, the mean acceleration.
- **Still in float on the PC**, and why: the fields the port's `Car` shares with the AI's object, which the game keeps in float for the AI (the pose and speeds the multibody copies out, the wheels' spin, the engine's speed, the clutch, the fuel, the AI's compression of the legs): one type for both. The drivetrain (`trans_*`): its stick and slip locks hold by exact equalities between the engine's, the input shaft's and the wheels' speeds, and with the shaft in double and the others in float they no longer hold (harness `tdrive_ham`: 1,157 clutch releases instead of 59, 36,953 lock events instead of 465), so it stays float as a whole. The contacts and the damage (`coll_pass`, `impact_damage`: float interfaces with the track's triangles, the rivals and the objects), the driver's head (the camera only), the effects and the setup's constants of the files.
- **Free objects** (`objects.c`): the bodies' state (place, axes, velocity, spin, angular momentum, the travel segment's start) and their whole step in `preal`; the definitions, the meshes, the track's queries, the records of the contacts with the cars (`PhysObjCar`, `PhysObjContact`) and the replay's events stay float, converted at the interface.

**Measurements of the second part.**
- Harness in float (the Vita): 32 outputs identical to `refs_base`; with `-DMB_DOUBLE` alone: 32 identical to the PC's reference of the first part.
- Harness with the PC's definitions (`-DMB_DOUBLE -DPHYS_DOUBLE`): 13 of the 32 outputs differ from the first part's PC reference, all by rounding: `mbrest_*` (‖RᵀR − I‖ in the last digits, heights and loads unchanged), `mbtime_*` (ground probes ±40 out of 10⁵), `aids_ham` (72.1 → 72.2 m), `burst_ham`, `slow_rt`, `tdrive_ham` (614 wheel releases instead of 477, 59 clutch releases as before, at most 16 changes of one lock in a second instead of 9; 97.21 km/h at the end as before), `wall` (`highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -222.46 (wall -252.6)`). `collide` and the other modes are identical (the contacts stay float). The new reference of the PC.
- PC built without the definitions: the smoke's simulation lines identical to the byte to the float reference of main before the first part (`b5d6975`): the Vita's paths of `physics.c` and `objects.c` are unchanged.
- PC smoke with the definitions: `workers=0` and `workers=2` identical to the byte; against the first part's reference only the player's line changes, from step 900 (last digit), and parts by more than 0.5 m at step 1,320, at the first hits of the walls (the first part parted at step 1,260): the car thrown at the walls ends against another one (−843.1 / −298.7 instead of −893.3 / −254.1). The nine AI cars' lines are identical to the byte.
- Cost on the PC: `prof phys:` 0.21 to 0.22 ms per frame, the tyres 0.02 ms (0.22 to 0.23 ms and 0.02 ms with the first part's reference): no change measurable.

**Third part: the fields shared with the AI's object, the drivetrain and the bent wheels (21 November 2026).** The same rule and line (`PORT_PLAYER_FLOAT`, `PHYS_DOUBLE`); the reading of the exe: `spec_multicorps` §21.
- **The pairs** (`PR_PAIR`, `simreal.h`). A field the port's `Car` holds for the player's car and for the AI's object alike is a pair: the float one, which the AI computes with and the rest of the game reads, and the player's `pl_` one: the pose and speeds the multibody gives (`pos`, `rot`, `vel`, `avel`), the engine's speed, each wheel's spin and angle, the fuel, the steering. In float the two names are one field (an anonymous union: the Vita's code and cost do not change); in double, two. The player's step computes with the `pl_` ones. `pl_publish` gives each float its double's rounding after every step of the player (the multibody's pose after every stage, `mb_sync_out`), before the collision pass and the other cars read it; `pl_take`, at the entry of the player's call and of each of its steps, and in the functions called from outside the steps (the starter, a forced gear, the pose in motion, the head's offsets, the wheels as drawn), takes a float that someone else wrote: one that is no longer its double's rounding (a placement, a recovery, the switch back from the AI, the harness). The AI's code is unchanged; its reads of the drivetrain's constants (`ClutchFriction`, `RearSplit`) and of the bends are cast to float.
- **The drivetrain** (`trans_*`, `diff_*`, `TransIn`, `TransOut`, the stages' saved scalars) in `preal`, with all of its speeds (engine, input shaft, wheels) changing type together, so that its locks hold by the same equalities as in the game (with the shaft in double and the engine in float they did not: 1,157 clutch releases instead of 59 in `tdrive_ham`). Its constants as the game reads them (with `%lf`): `kv_pr`, `hdv_pr`, `set_val_pr` read the file's text again in double when it reads to the port's float (else the float): the clutch's and the shaft's, the differential's and the four-wheel drive's, the automatic box's, `EngineInertia`. Its ratios as the game computes them (`trans_ratios`, `spec_transmission_joueur` §2.2): bevel driven × gear driven × final driven over bevel driving × final driving × gear driving, multiplied as integers, then one division; in float the Car's ratios (the AI's), to the bit.
- **The game's lock rule** (`sub_573720`, `sub_568BB0`; `spec_multicorps` §21). At each stage's start, a wheel is stuck when its speed is exactly 0, the clutch when the engine's and the shaft's speeds are exactly equal, the gear meshed when the shaft is within 10⁻⁹ rad/s of ρ times the driven wheels' mean (the port did this already). In each segment, after the solve and its releases: the time to each wheel's stop is (−1/α_i)·ω_i, the meshing's (ρ mean − ω_s)/(α_s − q Σα), the clutch's catch (ω_e − ω_s)/(α_s − α_e), α_s from the shaft's equation, each only when its denominator is not 0 (and with q, `BaulkTorque` and the clutch's capacity not 0) and when it is positive, whatever the lock's state; the segment is the shortest of them and of the time left, and **every** event whose time equals it happens at its end. What the port did otherwise, in float too: it took only the first event (two wheels stopping together, the two rear wheels of an equalised differential, left the second with the rounding of its last segment and a further segment or a reversal; an event exactly at the stage's end did not happen); it took α_s of a meshed box as q Σα, which rounds the clutch's catch time otherwise; it wrote a wheel's stop time −ω/α. Also as the game, without any change in the harness: the clutch's capacity as (1 − c)(1 − c_s) `ClutchTorque`, the meshing's time computed whatever the box's state, the four-wheel drive's sums in the game's order of the wheels. The port's guard of 16 segments (`TRANS_SEGMENTS`; the game has none) was not reached in `tdrive_ham` (counted while measuring).
- **The bent wheels** (`sub_5728A0`): the toe, the camber and their sum in double, the game's constants of 5° and 10° (the port's float literals were rounded, 0.0872665 and 0.174533; in float too) and the phase u·π in double.
- **The driver's head** (`Head`, `head_*`; the camera only) in `preal`, its file's values read in double (`kv_entry_pr`).
- **What the game keeps in float stays float on the PC**: the contact pass and the damage work on each vehicle's collision object, float in the game for the player's car too (`sub_5A7BD0`, `sub_5A7780`, `sub_5A5250`); their doubles are the multibody's bodies and the player's bent wheels. `coll_pass` and `impact_damage` read the published floats.
- **Not in double yet** (roadmap): the setup's constants the port's `Car` and `Wheel` share with the AI (masses, CG, springs, the tyres' and the engine's file values), the starter's timer, the rpm shown, the effects. Done on 27 November 2026 but the effects (fifth part below).

**Measurements of the third part.**
- Harness in float (the Vita), against `refs_base`: 22 identical, 10 differ, each by the lock rule or the bend's constants, every part measured alone: the simultaneous events (`mbrest_ae`, `tdrive_ham`, `wall`), α_s from the shaft's equation (`aids_ham`, `burst_ham`, `mbtime_ham`, `mbtime_nsc`, `mbtime_rt`, `slow_rt`, `tdrive_ham`, `wall`), the stop time's form (`aids_ham`, `burst_ham`, `mbtime_ham`, `mbtime_nsc`, `slow_rt`, `tdrive_ham`, `wall`), the bend's constants (`collide`: one impulse 91 → 92 N s at pass 76). `tdrive_ham`: 658 wheel releases, 59 clutch releases, 571 events in 47,100 passes (631, 59, 560 in 47,048), at most 18 changes of one lock in a second as before; one tie, the two rear wheels stopping together at 33.04 s. `wall`: `highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`. The AI's modes, the tyres, `trans_ham`, the weather: identical.
- Harness with the PC's definitions, against the second part's PC reference: 20 identical, 12 differ, by rounding: `mbrest_*` (the drivetrain's constants in double: the wheels' spin at rest), `aids_ham`, `burst_ham`, `mbtime_ham`, `mbtime_nsc`, `slow_rt`, `tdrive_ham` (410 wheel releases, 72 clutch releases, 472 events in 46,984 passes; at most 16 changes of one lock in a second as before: the locks hold), `wall` (`highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.87 (wall -253.0)`). The AI's modes identical. The new reference of the PC.
- PC smoke: `workers=0` and `workers=2` identical to the byte; against the reference of main, the nine AI cars' lines identical to the byte (3,320 lines, up to step 19,920); the player's line changes from step 1,440 (4.0 s, the first hit of the walls: strongest impulse 1,731 instead of 1,733 N s), parts by 0.1 m at step 1,620 and ends at −891.1 / −247.1 instead of −882.3 / −249.9.
- Cost on the PC: `prof phys:` 0.22 to 0.23 ms per frame (0.22 before), `drive` 0.00: no change measurable. The Vita: VPK without warning; the pairs are unions, the lock rule a few tests more per segment.

**Fourth part: the AI's coupling in rad/s, and the AI evaluated at 53 bits (21 November 2026).** The game stores the AI in float and evaluates each expression at 53 bits (`spec_multicorps` §19, §20). A first measurement with clang's `-ffp-eval-method=double` on `physics.c` and `ai.c` (C's `FLT_EVAL_METHOD` 1) made the harness's `drive` 4 % slower (55.1 instead of 57.5 m/s at 60 s): the port's engine speed reached the coupled speed through rpm and was checked against it in rpm, and at 53 bits the two kept the last bit in which they differ, cutting the drive on about half the passes. The game's way, read in the exe (`spec_ai_physics` §33):
- **The coupling is in rad/s, to the bit.** The engine's speed (+0x3178) and the coupled speed (+0x30F0) are floats in rad/s; at the end of a pass the coupled speed is the pass's ratio times the driven wheels' mean spin stored as a float (+0x30EC: the pair's sum × 0.5, four-wheel drive wheels 3, 2, 1, 0 in that order × 0.25), and in gear the engine's speed is stored from that same value, then held at the idle (+0x3188) or at the top (+0x3184 + step × +0x31BC). The next pass compares the two floats exactly, no tolerance; the torque tables take the speed itself (index × 0.125: an entry every 8 rad/s). The product of two floats is exact in 53 bits, so the two fields are one value whatever the evaluation.
- **What the port did otherwise** (in float too): the engine's speed was the coupled speed × 9.5492966 ÷ 9.5492966 (a float that moves by its last bit for 14 % of the floats from 50 to 1,200 rad/s), the check compared the two in rpm (in float they always agree: every float of that range checked), the torque took the speed's rpm round trip, the idle and the top were rpm values, and four-wheel drive's mean was summed from wheel 0. Now (`physics_ai.c`): `ai_engine_follow` sets the speed to `ai_x` itself and holds it with the object's rad/s values (`ai_mark`: the idle, the mean of `IdleRPMLogic`; the top, the limit plus the larger of half `RevLimitLogic` and 0.01; `BoostEffects[0]`; each worked out in double from the file's values × π/30 and stored as a float, as `sub_5A1630`), `ai_driveline` compares `eng_omega` with `ai_x`, the torque (`engine_output`, the upshift's limit, the run-down) takes `eng_omega`, the starter catches at the rad/s idle, `ai_driven_mean` forms the mean in the game's order. Not changed: the launch (the port's in `ai_driveline`, in rpm; the game's at the end of the pass, in rad/s) and the AI's pedal cut at the limiter (the game's in rad/s against +0x3180 and +0x3184, `sub_5A1290`), roadmap.
- **The AI evaluated at 53 bits on the PC** (the user's decision on these measurements): the line `PORT_AI_FLOAT_EVAL` (no key; Vita 1, PC 0), made by `AI_EVAL_DOUBLE` in `RFV_DEFINITIONS_PC`: `physics.c` and `ai.c` open with clang's `#pragma clang fp eval_method(double)` (every float expression evaluated in double and rounded to float where it is stored: an assignment, a cast, an argument, a return), and their exact operations work on the evaluated value as the x87's (`fabsf`, `sqrtf`, `floorf`, `ceilf`, `sim_fminf`, `sim_fmaxf` mapped to their double forms there: no rounding of the argument). In `physics.c` this also covers the player's few float parts (the contacts, the damage), which the game evaluates at 53 bits too. `simmath.c`'s functions stay in float on both machines (the game's x87 has its own transcendental instructions); `objects.c`, `race.c` and `weather.c` keep the float evaluation (roadmap). The Vita's code is unchanged (the macro not defined). The `port choices` line says `AI evaluated in float=0` on the PC, `(build differs: …)` when the build does not follow the table (`simreal.h` `AI_FLOAT_EVAL`).

**Measurements of the fourth part.**
- Harness in float (the Vita), against `refs_base`: 30 identical, `aicap` and `aicap_nsc` differ (the steering where the grip breaks, 0.198 → 0.200 and 0.356 → 0.358 at the same peak accelerations: the torque at the engine's own speed; with the old torque argument both are identical to main); `wall` unchanged (`highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`); `drive` identical (57.5 m/s at 60 s).
- Harness with the PC's definitions (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`), against `refs_pc`: 16 identical, 16 differ, all by rounding: `drive` 57.5 m/s at 60 s as in float (the first measurement's 55.1 is gone; the launch's wheels 3.2 / 2.4 → 2.2 / 3.0 rad/s at 1 s), `aicap_nsc` (as in float), `aibrake` (one load 1 N, a sign of 0), `aispin`, `aispin_ae` (positions within 0.01 m, the same final speed), `aistatic` (CG 1 mm), the player's modes through their float parts (`mbrest_*`: ‖RᵀR − I‖ in the last digits; `mbtime_nsc` trials 9,468 instead of 9,466; `burst_ham`, `slow_rt` last digits; `tdrive_ham`: 625 wheel releases, 72 clutch releases, 569 events in 47,132 passes, at most 18 changes of one lock in a second, 97.21 km/h at the end as before; `wall`: `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -222.40 (wall -252.6)`). The new reference of the PC.
- PC smoke: `workers=0` and `workers=2` identical to the byte. Against `log_ref_current.txt`: with the coupling alone (the PC in float) the AI lines part at step 1,200 (ai5 29.8 → 29.9 m/s); at 53 bits at step 360 (1 s: an idle engine's speed on the grid, ai3 1,884 → 1,566 rpm in the run-down to idle, the same idle from step 420). Every car finishes the five laps in both.
- Montréal (`drive log nopad telem steps=1 opponents=0 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@4`, 120,000 frames), `summary.py` against the real game's `rfvita_telem_024.csv`, laps 2 to 12: laps 76.94 s in the game (76.50–77.32), main 76.84 (76.58–77.42), the coupling in float 77.16 (76.62–79.08: one lap lost at the chicane), at 53 bits 76.87 (76.58–77.35); hairpin 52.8 / 51.8 / 52.2 / 52.6 km/h; chicane 114.5 / 113.7 / 113.3 / 114.1 km/h; turns 8-9 146.6 / 148.5 / 148.6 / 149.2 km/h; braking in 2nd with a rear wheel saturated 49 / 58 / 57 / 61 %; slides over 25° at the chicane 2 / 0 / 2 / 0 of 11.
- Brianza_JR, 9 AIs (main, float, 53 bits): race of 15 laps (`race drive log simlog lanelog laps=15 track=Brianza_JR steps=1 nopad`): every car home, median lap 54 s in all three, leader in 819 / 818 / 819 s, 9 lane entries; formation and standing start (`form1`, 5 laps) and 12 AIs over 5 laps: every car home, the same medians. Test days of 60 min (`testday`, 5 to 15 AIs, ten fields per build): the longest wait in the lane 5 to 17 s in each build, but once at 53 bits (9 AIs) a car leaving its garage met one coming down the lane, was pushed back 6 m, then turned into the next garages and stayed against a parked car for the last 30 min; none in the twenty runs of main and of the float. A rare case of the lane's recovery (roadmap).
- Cost on the PC (smoke): `prof phys:` 0.19 ms per frame on main, 0.21 with the coupling, 0.22 at 53 bits; frames 2,221 / 2,124 / 2,053 per second (headless): a few per cent, within the runs' spread.

**Correction (21 November 2026):** from this change until f42cfa1 the PC's AI took N + 1 passes at every tick (the count of a call, ceil(dt x 40 x N), evaluated in double: "Player's car under the AI compared with the real game: N passes a tick on the PC, the AI tyre's vertical rate at the hot pressure"); the Montreal figures of the 53-bit build above were measured so.

**Fifth part: the setup's constants in double for the player (27 November 2026).** The same rule (`spec_multicorps` §20: the game reads its vehicle's files with `%lf` and keeps the player's car in double) and line (`PORT_PLAYER_FLOAT`, `PHYS_DOUBLE`). The port's `Car`, `Wheel`, `Tyre`, its PM's items and its slip curves held these values as floats for the player's car and the AI's object alike; the player's now has its own, read again in double from the files' text (the float the AI and the rest of the game read is unchanged, to the bit):
- **How.** A value both read is a pair (`PR_PAIR`, `simreal.h`): the float, and the player's `pl_` one, set beside it where the files are read (`PR_PL`, nothing in float, where the pair is one field: the Vita's code, sizes and cost do not change). The readers take the text in double as the game's `%lf` when it reads to the port's float (`parse_tuple_pr`, `kv_pr`, `kv_entry_pr`, `setting_value_pr`: else the float, as for an operator's result); the constructor's defaults are the double constants. A value only the player's car reads became a `preal` (the aids' weight penalties, the anti-roll bars, the launch control's values, `EngineBrakingMap`'s value, the wet / dry ratio of Brake Help). Where the game's reader converts (rpm x pi / 30, deg C + 273.16, the limit and the boost's step each converted), the player's code converts so in double (`PR_RPM_W`, `pl_idle0`, `pl_limit_w`, `PL_KELVIN`, `PR_RAD_RPM`); in float the port's own forms stay, to the bit (`PL_FD`).
- **Masses, CG, inertias** (`mb_setup`, the multibody's placement): `Mass`, `CGHeight`, `CGRight`, `CGRear`, `FuelTankPos`, `FuelTankMotion`, `Inertia`, `GraphicalOffset`, the wheels' track and base keys, the PM's bodies' masses, inertias and points (`PmItem.pl_pos`, `pl_mass`...), `SpinInertia` and `BrakeDiscInertia` (the wheels' spin inertia, `spin_inertia`, now a `preal`), the body's and the legs' static values the placement keeps (`MbCar`, `MbLeg`: free and static lengths, corner loads, deflections, the rack's gains, the tank's rate, now `preal` instead of a float of the double); the Car's CG during the player's steps (`pl_cg`, the body's, published to the float with the pose; until now the double body's CG was rounded to the float and back at every stage); the tank's `Mass` and the aids' weight penalties.
- **Springs and dampers**: the corners' legs (`Spring`, `SpringMult`, `SpringRubber`, the four damper rates and `DamperMult`, the stages, the bump stops, the pushrods), the third elements, the anti-roll bars (`bar_k`, now `preal`), the legs' stops and free lengths with the corner loads (`mb_setup`), `RideHeight` and `Pressure` (`pl_ride_height`, `pl_cold_press`), the tyre's rate (`pl_tyre_rate`, then at its pressure) and damper.
- **The tyres' file values** (`tyre_key`, `wear_grip_key`): every TBC value the player's tyre reads (`DryLatLong`, `WetLatLong`, `LoadSens*`, `LatPeak`, `LongPeak`, `CamberLatLong`, `SpeedEffects`, `MinSpeed`, `Radius`, `RadiusRPM`, `Rim`, `Width`, `PneumaticTrail`, `RollingResistance`, `SpringBase`, `SpringkPa`, `Damper`, `Heating`, `Transfer`, `AirTreadRate`, the temperatures and pressures, `TempAndPressGrip` / `GripTempPress`, `HeatDistrib`, `HeatBasePeak`, `WearRate` and the wear grip curve), and the slip curves: their points, `Step` and `DropoffFunction` read in double and the player's cubics built from them (`hermite_fit`, `pl_seg`; the float cubics the AI's tyre shape reads unchanged), read by `slip_curve_pl` with the slip and the peak in double (the player's tyre passed them to the float curve until now). `FrictionTorque` too (`pl_friction`).
- **The engine's file values** (`load_engine`): `IdleRPMLogic`, `IdleThrottle`, `RevLimitRange` / `RevLimit`, `RevLimitLogic`, `FuelConsumption`, the oil and water constants, `RadiatorRange`, `StarterTiming`, `BoostEffects`, `BoostTorque`, `BoostPower`, `RamEffects`, `LaunchEfficiency`, `LaunchRPMLogic`, the engine life's keys, `EngineBrakingMap`; and the player's torque table (`engine_table`): `RPMTorque`'s points read in double, their speeds x pi / 30, the general multipliers and the bell in double (`engine_curve_pl`; the table, `eng_t0`, `eng_d`, `eng_cap`, now `preal`); the engine life's doubling factors with `sim_exp2` (`PR_EXP2`) instead of the float function.
- **The gear ratios**: the pit limiter's ratio is the drivetrain's (`trans_ratio`, the game's from the teeth; in float the Car's to the bit) instead of the Car's float (the AI's tables keep the Car's).
- **The starter's timer** (`pl_starter_t`, a pair taken and published with the step's others) and **the rpm shown** (the engine's double speed x the game's 30 / pi, `PR_RAD_RPM`, the same float in float).

**Measurements of the fifth part.**
- Harness in float (the Vita), against `refs_base`: 32 identical (`tools/simreal_check.py`: 776 constants, none differs).
- Harness with the PC's definitions, against `refs_pc`: 20 identical, 12 differ, all in the player's modes: `mbrest_*` (rest: the worst link error at the start 2.5e-16 instead of 1.1e-16 m, the heights and loads the same to the digits printed), `mbtime_nsc` (trials 9,482 instead of 9,468), `aero_fb` (the rear axle's middle 0.1 mm further), `tyre_ham` (the rim's radius 0.17145 m, printed 0.1714 instead of 0.1715: its float), `burst_ham`, `slow_rt` (last digits), `tdrive_ham` (423 wheel releases, 72 clutch releases, 454 events in 47,004 passes instead of 625, 72, 569 in 47,132; at most 12 changes of one lock in a second instead of 18; 97.21 km/h at the end as before), `wall` (`highest origin after the hit 0.185 m, 8 impacts, engine dead 0, final x -221.30 (wall -251.4)`). The AI's modes (`aicap*`, `aibrake`, `aistatic`, `aispin*`, `drive`) identical. The new reference of the PC.
- PC smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`): `workers=0` and `workers=2` identical to the byte. Against `log_ref_current.txt`, the player's line from step 1,920 (5.3 s, on the way to the wall: -419.7 -> -419.8 m); its car stops 215 m from where it stopped on main (-893.4 / -251.8 instead of -686.8 / -301.8: on main the AI cars pushed it there). The AI cars' lines are identical to the byte up to step 7,380 (20.5 s): there the last car's traffic ceiling (`B`, the controller's from the cars about it, the player's among them) is 65 instead of 66, its every printed field otherwise the same; the field parts from step 16,740. The AI's code is unchanged and reads only the floats (the harness's AI modes identical); the player's car it sees is elsewhere.
- Cost on the PC (`prof`, `perf`): measured with the other parts of 27 November 2026, below.
- **Not in double yet** (roadmap): the brakes' values (`BrakeTorque`, the fade curve, heating, cooling, wear: `brake_*`), the aerodynamics' (`PlayerAero`, the wings' and the body's coefficients), the controls' (the steering lock, Traction control's and ABS' levels), the CG and tank of the car without the multibody, the session's time the player's step counts in float (`sim_time`), the effects. Done on 27 November 2026 but the effects (eighth part below).

**Sixth part: the transcendental functions at the x87's precision (27 November 2026).** The game's simulation computes sine, cosine, tangent and arctangent with the x87's own instructions on the register's value, their result to 64 bits whatever the precision control and kept in the register; arcsine, arccosine and power with the run-time library's SSE2 functions, a double result; it has no exponential or logarithm of its own (`spec_multicorps` §23). The PC evaluated the AI's expressions at 53 bits but called `simmath.c`'s float functions: their argument rounded to float, their result too. Now `simeval.h` (the fourth part's block, shared by `physics.c` and `ai.c`) maps `sim_sinf`... `sim_powf` to their double forms with `AI_EVAL_DOUBLE`, and `rintf`, `lrintf`, `fmodf` to theirs (exact operations on the value as evaluated, as `fabsf` and `sqrtf` were): a function of the value as evaluated, its double kept in the expression, rounded to float where stored. The port's exponential, logarithm and `exp2` (the AI's torque table's bell, the player's float parts) the same way. The Vita's code is unchanged (the macro not defined).

**Measurements of the sixth part.**
- Harness in float (the Vita), against `refs_base`: 32 identical.
- Harness with the PC's definitions, against the fifth part's: 23 identical, 9 differ, by rounding: the AI's `aibrake` (one tyre's use 0.51 -> 0.52 at 2.5 s), `aispin`, `aispin_ae` (positions within 0.01 m), `aistatic` (the CG 2 mm), the player's through its float parts (`mbrest_nsc`, `mbtime_nsc`: trials 9,478 instead of 9,482, `burst_ham`, `tdrive_ham`: 405 wheel releases, 72 clutch releases, 479 events in 46,992 passes instead of 423, 72, 454 in 47,004, at most 12 changes of one lock in a second as before, 97.21 km/h at the end as before; `wall`: one impact 5,920 instead of 5,919 N s, the same `highest origin after the hit 0.185 m, 8 impacts, engine dead 0, final x -221.30 (wall -251.4)`). `drive` and `aicap*` identical.
- PC smoke: `workers=0` and `workers=2` identical to the byte; against the fifth part's run the AI lines part at step 720 (2 s, the grid's revs: ai3 7,005 -> 6,954 rpm, its engine's table with the bell in double), every car finishes the five laps; the player's car ends at -894.0 / -251.6 (-893.4 / -251.8).

**Seventh part: the free objects and race control as the game's x87 (27 November 2026).** Where the game runs at 53 bits (`spec_multicorps` §23): the 15 functions that set the precision and what they call, the world pass among them; everything else the frame runs is at Direct3D's 24 bits. Read so, the free objects' step, pass and contacts are at 53 bits (the world pass); the weather's update is not (the frame calls it, `sub_5C3C80` -> `sub_5C3730`); of race control, the steward's tick of 40 Hz (`sub_46B7D0`), the pit object's service, the pit workers, the player's car's removal, the car's commands and the aids' context are, the session's phases, the start's lights, the incidents and the cameras are not. Ported (PC, `AI_EVAL_DOUBLE`): `objects.c` evaluated at 53 bits as a whole (`simeval.h`); in `race_start.c` the six groups of functions of the world pass (`player_removal`; `player_at_place` to `closed_pit_served`, the steward's tick; `worker_second` to `crew_step`; `pit_tyre_item` to `pit_update`, the service; `aid_context` to `ctl_second`; `car_commands`) between `simeval.h` and `simeval_end.h`, which gives the rest of the file its own evaluation back; `weather.c` and the rest of `race.c` unchanged: their float expressions are evaluated in float, as the game's at 24 bits. Not ported: at 24 bits the game rounds a double's arithmetic to 24 bits too (the weather's update computes the hour, the sun's term and the track's temperature in doubles); the port keeps its doubles there (roadmap). The Vita's code is unchanged.

**Measurements of the seventh part.**
- Harness: unchanged (it has neither `objects.c` nor `race.c`, and `weather.c` did not change): 32 identical in float, the sixth part's in double.
- PC smoke: `workers=0` and `workers=2` identical to the byte; against the sixth part's run the AI lines identical to the byte; the player's line in 9 lines from step 4,260 (the car against the wall, its position printed -251.8 instead of -251.9), its end the same (-894.0 / -251.6). Every car finishes.

**The AI's launch in rad/s** (27 November 2026, both machines): "AI: the launch holds the engine's speed (the game's rule)", its follow-up.

**The cost on the PC of the fifth to seventh parts and the launch** (27 November 2026; the smoke's run, `workers=0`, headless, three rounds over the four builds in turn, each run's two `perf:` lines; another build ran on the machine during the first round): main 1,743 and 1,746 frames per second (median of two sets), `perf` "a step" 0.225 and 0.260 ms, `prof phys:` 0.215 and 0.210 ms, the AI's tick on the main thread 0.035 ms; with the fifth and sixth parts 1,713 / 1,726 fps, 0.280 / 0.275 ms, 0.240 / 0.230 ms, 0.040 / 0.035 ms; with the seventh too 1,727 / 1,732, 0.285 / 0.290, 0.240 / 0.240, 0.040 / 0.040; with the launch 1,786 / 1,804, 0.285 / 0.250, 0.220 / 0.220, 0.035 / 0.035: within the runs' spread (1,570 to 1,930 fps over all the runs), the player's physics at most 0.03 ms more a frame. The harness's player's step (`mbtime`, 1,200 calls of 1/60 s, five runs each): Hammer 0.0600 ms a call on main, 0.0592 to 0.0608 now; NSC 0.0708, 0.0708 to 0.0717: the same within 1 %. The AI's state copies take 25 KiB a frame instead of 20 (the pairs make the PC's `Car` larger; the Vita's does not change).

**Eighth part: the brakes, the aerodynamics, the controls, the CG and the tank, the session's time in double for the player (27 November 2026).** The same rule and line (`PORT_PLAYER_FLOAT`, `PHYS_DOUBLE`), read again for these values (`spec_multicorps` §24): the game reads them in its HDV's doubles with `%lf` (`sub_5A9470`, `sub_5AB930`, `sub_5A9960`) and its player's preparation keeps them in double (`sub_57F6F0`, `sub_571F60`). What the fifth part had left as the floats the port read for every car:
- **The brakes**: `BrakeTorque` and the command per unit of pedal (pressure x the axle's share) are pairs whose floats make `brake`, the full pedal of the AI's tables, as before; the handbrake's command, the fade curve (`BrakeOptimumTemp`, `BrakeResponseCurve`, `BrakeFadeRange`; a curve's end left at the constructor's sentinel tested against -1e18 as a float, as the game; the slopes pi / (cold - T_min) and pi / (hot - T_max) with the game's double pi), the heating and cooling rates times e0 (the disc range's last notch, as the game's ranges in double), the wear rate over T_mid^3 (T_mid the mean of the two bounds each in K, as the game: the port's float form kept in float), `BrakeFailure`: the player's alone, in double. The onboard bias (`sub_56C040`) gives the player's command from the range in double. The disc's temperature stays in deg C (the game's in K: a rounding of the double; in kelvins since the thirteenth part, below).
- **The aerodynamics**: the body's and the wings' tables, their |Rot| and draft multipliers, the lift's yaw factors (`...PeakYaw` x 0.017453292519943295, as the reader converts it), `FWLiftHeight`, `FWMaxHeight`, the diffuser (base, front height, rake, limits, stall, draft multiplier, centre), the fenders' lift and drag at the flare (the setting in double), `RamCenter`, `RamDraftMult`, `DraftBalanceMult`, the twelve body points and `UndertrayParams`, every centre from the reference plane's points in double (the multibody placement's, `g_ref_mid_pl`), the wings' C_L and C_D and the body's prepared lift and drag (`aero[]`, with the radiator's and the ducts' values in double): the player's in double (`PlayerAero`, `AeroTable`, `AeroYaw`, `Wing`); pairs where the AI's preparation (`ai_aero_read`), its step (`RamDraftMult`), the feelers (the plane's points) or the effects (the body points) read them, their floats as they were. A body point at the place of an earlier one is found among the doubles.
- **The controls**: the steering lock and the top of its range as the game works them out (the range reader turns the range's ends into radians, min x 0.017453292519943295 and 0.017453292519943295 x step, `sub_5B5140`; `sub_571F60` takes notch x step + min), the lock a pair whose float the AI's object steers with; the steering's laws of the speed with the game's pi (they took 3.14159265 in double); Traction control's and ABS' grips and levels as the preparation copies and holds them (`sub_57F6F0`).
- **The CG and the tank of the car without the multibody model** (the Car's CG between the calls, the tank's mix of `tank_apply`): the CG without fuel, the tank's anchor and the setup's CG worked out in double (`pl_tank_setup`) from `Mass`, `CGHeight`, `CGRear`, `CGRight`, `FuelTankPos`, `FuelTankMotion`, the PM's masses, the ride heights and the fuel's setting, all in double; the tank's mass with the game's double 0.74 kg/l (`sub_572E80`; `PL_FUEL_DENSITY`) instead of the float.
- **The session's time** the player's step counts (`sim_time`: the shifts' repeat and override filters, the misfires' phase, the tank's noise): a pair counted in double, taken and published with the step's others (`pl_take`, `pl_publish`).
In float the pairs are one field and the readers give the floats: the Vita's code and values do not change.

**Measurements of the eighth part.**
- Harness in float (the Vita), against `refs_base`: 32 identical (`tools/simreal_check.py`: 848 constants, none differs).
- Harness with the PC's definitions, against `refs_pc`: 21 identical, 11 differ, all in the player's modes, by rounding: `aero_fb` (the rear axle's middle on the reference plane 1.4811 instead of 1.4812 m: the plane's point in double; the diffuser stall's square term -3313.6095 instead of -3313.6094: `DiffuserLimits` in double), `mbrest_*` (|R^T R - I| in its last digits; heights and loads the same to the digits printed), `mbtime_nsc` (trials 9,480 instead of 9,478), `burst_ham` (at rest 0.001 instead of 0.000 km/h, a wheel's spin +0.01 instead of -0.01 rad/s: the brakes' hold with the command in double), `slow_rt` (last digits from 15 s), `tdrive_ham` (388 wheel releases, 72 clutch releases, 486 events in 46,984 passes instead of 405, 72 and 479 in 46,992; at most 12 changes of one lock in a second as before; the launch's input shaft 274.28 instead of 274.27 rad/s at 2.04 s), `wall` (`highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -222.36 (wall -252.5)`: the drive to the wall 1.1 m longer at 20 s). The AI's modes (`aicap*`, `aibrake`, `aistatic`, `aispin*`, `drive`), the tyres', the transmission's, the weather's, `starter`, `collide*` and `hit*`: identical. The new reference of the PC.
- PC smoke: `workers=0` and `workers=2` identical to the byte; against `log_ref_current.txt` the nine AI cars' lines identical to the byte for the whole run (3,320 lines, to step 19,920); the player's line from step 2,100 (5.8 s, on the way to the wall: its contacts counted 4,733 instead of 4,731), parts at step 2,280 and ends at -892.1 / -259.0 instead of -893.3 / -251.8.
- Thread safety (`tools/simscan.py`, physics.c and ai.c with the PC's definitions): `phys_ai_ahead` and `ai_call_passes` write nothing and read the same globals as on main.
- Cost: below, with the ninth to eleventh parts'.

**Ninth part: the weather's update at Direct3D's 24 bits (27 November 2026, both machines).** Read instruction by instruction (`spec_multicorps` §25): the weather's update (`sub_5C3730`) and its frame (`sub_5C3C80`) run from the game's frame, outside its 53-bit closures, so every addition, subtraction, multiplication and division of theirs is rounded to 24 bits of mantissa; their arguments (the weather time, the hour, the update's duration), fields and constants are floats, but Omega (a double) and the cosines (`fcos`, 64 bits). The port computed them in double, in its own order (dt_m (1 + N + 0.1 T) / 86 400 for the drying, the hour of the double weather time, the elapsed time counted apart). Ported (`weather.c`, on both machines: the game's own arithmetic, the same on the console's):
- the frame: the weather time t = S x the scale and the hour H = fmod(t + the start, 86 400) as floats (`weather_t24`, `hour24`; `weather_day_seconds` gives that hour, which the game keeps at every frame); the update's duration (1 - countdown) x the scale, the elapsed time no longer counted apart;
- the update in the game's order and floats: -cos((H - 4,500) Omega) and sigma = (1 - cos(Omega (H - 8,100))) x 0.5 worked out first, the daily air (-cos) x b + a; the steps' f = (t - t_a) / (t_b - t_a), (air_b - air_a) f + air_a; the drying w_on - ((N K1 + T K2) + K1) dt_m and w_off - (T K2 + K1) dt_m with the game's floats K1 = 1.1574074e-5 and K2 = 1.1574074e-6, T held to 0 or more (the port's test was T > 0); the track's target ((w_on + w_off) x 0.5 x -3 + 1.5) + (1 - c) sigma x 6 + N x 0.1 + air, and dt_m (target - track) x 0.002 + track under the float 499.99997 s;
- the 30 updates before the start at the hour start + t, not modulo the day (`sub_5C6860`: for a start before 0:05 the game's hour is negative there; the port wrapped it).
A product by Omega is the float of the double product (`om24`) and a cosine the double function of the 24-bit argument: the game's numbers but where a 53-bit result lands on a 24-bit midpoint (about one operation in 2^29) and where the x87's 64-bit cosine and the port's double round differently.

**Measurements of the ninth part.**
- Harness, in float and with the PC's definitions (`weather` mode, the others not running the update): 32 identical in each to the digits it prints (temperatures to 0.01 deg C, wetness to 1e-4).
- All the digits (a local program over `weather.c`, main's and this one, the same double clock, frames of 1/60 s): the track at 10 min of mode 0 31.3380928 instead of 31.3380909 deg C (scale 1), 30.1337185 instead of 30.1337223 at 40 min (scale 5), the air 26.5581665 instead of 26.5581646, w_on 0.394821882 instead of 0.394821852 at 20 min of the steps' block: one or two floats' last bits; the hour 51,000 s exactly instead of 51,000.000031 (the double's).
- PC smoke: `workers=0` and `workers=2` identical to the byte; against the eighth part's run every line identical but the player's in 3 lines, only the hour of its `wx` field (14:01 instead of 14:00 at step 720: 50,459.99999 s in double, 50,460 s as the game's float).

**Tenth part: the session clock in double, its operations in the frame at 24 bits (27 November 2026, both machines).** The game's session clock (`dbl_9D5C80`) is a double that its end of frame adds the frame's game time to (`sub_48F620`, the object at 0x9D5BF8: +0x78 the frame's real time, +0x80 its game time, +0x88 the clock), between a `sub_60CB00(0x200)` and its `sub_60CB40`: at 53 bits (`spec_multicorps` §26). The frame's code reads it at 24 bits (`sub_488900`, the session's phases: comparisons of the double with floats, float sums, differences rounded). The port kept the clock as a float, `g_clock += dt` at every step of 1/60 s: such a sum loses or gains seconds over a session (the step's 0.0166667 rounded to a multiple of the clock's last bit at each addition: 2.4 s ahead at 30 min, 2.8 s behind at an hour, 16.9 s behind at two hours; corrected on 27 November 2026, the commit said 2.9 s at an hour, a figure of 3,630 s). Ported (`race.c`, both machines):
- `g_clock` a double, the steps' game time summed in double, as the game's at 53 bits; `race_clock()` gives it (the HUD's blinking: fmod(S, 1) of the double);
- in the frame's code (outside the groups of the world pass, `simeval.h`), an operation on the clock rounded to a float at once (`CLK24`) where its result is compared or worked on further (the formation's 15 and 20 s, the race's time left, the pit preparation, the reconnaissance's...; stored in a float it is so already); a comparison of the clock itself exact, as the x87's; the groups of the world pass at 53 bits;
- unchanged: the AI's copy of the clock (`ai.c`, the float of the clock at each step, `ai_update`) and the floats the replay, the results and the other modules are given (since the fourteenth part the AI's readers of the double, the results' stream and the replay's timing event take the double).

**Measurements of the tenth part.**
- Harness, in float and with the PC's definitions: 31 identical, `weather` differs in each, on both machines alike, by its clock (the harness's weather mode runs on race.c's clock, now the double sum): in the steps' block the updates fall 0.10 s later in the conditions' ramp (the float clock was 0.10 s behind at 10 min: 599.898 s), w_on 0.4995 instead of 0.4992 at 10 min, the clouds 0.00 instead of 0.01 at 20 min, w_off 0.4674 instead of 0.4671 at 25 min.
- PC smoke: `workers=0` and `workers=2` identical to the byte; against the ninth part's run the AI lines part from step 120 (2 s on the grid: its revs, `grid_throttle`, are a law of the clock the AI is given, now the float of the double sum: ai3 5,623 instead of 5,639 rpm), the player's from step 720 (its position 0.2 m off at 12 s); the field's end differs (the race's events at other times by a few hundredths of a second).

**Eleventh part: the weather's steps before the first one (27 November 2026, both machines).** Found while reading the update (`spec_multicorps` §25): in modes 4 and 5 the game interpolates between its current step and the next, and its pointer starts at the first step and moves on only when the time reaches the next; a time before the first step (the 30 updates before the start, from -300 s) therefore carries the line of the first two steps back. The port held the first step's values there. Ported (`weather.c` `steps_at`): before the first step, the same interpolation of the first two (with a single step, its values, as before).

**Measurements of the eleventh part.**
- Harness, in float and with the PC's definitions: 31 identical, `weather` differs in each alike, in the block with steps only (Nice 20 deg C, then Rain 15 deg C at 10 min: 300 s before the start the conditions 0.025 and the air 22.5 deg C, carried back, instead of 0.30 and 20): the track 24.46 instead of 23.97 deg C at 5 min, 22.43 instead of 22.17 at 10 min, 21.20 instead of 21.15 at 25 min. A block without steps (Orchard Lake's) and the modes 0 to 3 are unchanged.
- PC smoke: unchanged (mode 0).

**The cost of the eighth to eleventh parts** (27 November 2026; the smoke's run, `workers=0`, headless, three rounds over main and the builds of the eighth, ninth and tenth parts in turn, each run's two `perf:` lines): frames per second, median of six, main 1,735, eighth part 1,817, ninth 1,807, tenth 1,585; `perf` "a step" 0.275 / 0.285 / 0.295 / 0.280 ms; `prof phys:` 0.220 / 0.240 / 0.240 / 0.250 ms; the AI's tick on the main thread 0.035 / 0.035 / 0.040 / 0.040 ms: the simulation's figures within the runs' spread (a step 0.23 to 0.32 ms from one run to the next), the player's physics 0.02 to 0.03 ms more a frame. The tenth part's lower frame rate is its drawing's (`draw` 0.3 instead of 0.2 ms in its second block): from 2 s its race is another one, the field elsewhere in the cameras' view, not the clock's cost (an addition and a few comparisons in double a step). The harness's player's step (`mbtime`, 1,200 calls of 1/60 s, five runs each, with the PC's definitions): Hammer 0.0600 ms a call on main (median), 0.0617 now; NSC 0.0717 and 0.0717. The pairs make the PC's `Car` larger (the aerodynamics' and the brakes' doubles): the AI's state copies 27 to 28 KiB a frame instead of 25; the Vita's does not change.

**Checks of the whole (27 November 2026, `verify_branch.sh`):** the harness in float 31 identical to `refs_base`, `weather` by the tenth and eleventh parts (the clock, the steps' line before the first; the ninth part changes none of its printed digits), with the PC's definitions 20 identical to `refs_pc` and 12 different (the eighth part's 11, `weather`); `wall` -222.82 in float, -222.36 with the PC's definitions; the VPK and the PC built without any warning; the smoke at `workers=0` and `workers=2` identical to the byte (against `log_ref_current.txt` the AI lines from 2 s, by the tenth part, every car home with its five laps); the smoke in the rain (`wsteps=0.88 wseed=7`) against main's program the same: the AI lines from 2 s on the grid, the player's from 12 s, every car home; `tools/check_build.py` 94 sources compiled; `tools/doc_refs.py` clean; `tools/simscan.py`: `phys_ai_ahead` and `ai_call_passes` write nothing; `statecheck` (84,233 and 177,124 uses checked, none changed after its last save) and `walkcheck` (with `~AI Walk Ahead` -1 in `rfpc.ini`, the PC's 0 running no walk ahead: 575 walks checked, none differing).

**Twelfth part: the player's double code with the game's own constants (27 November 2026).** The same rule and line (`PORT_PLAYER_FLOAT`, `PHYS_DOUBLE`). The player's double code still took the port's float spellings of a few constants: pi as 3.14159265, pi / 2 as 1.5707963, 2 / pi as 0.63661977, 2 pi as 6.2831853, sqrt(2) as 1.41421356, a degree as 0.0174532925 or pi / 180, the oil's 0.5358549 and `GRAVITY`, the float 9.8100004. Read where the game uses each (`spec_multicorps` §27: the width and value of each operand, and the order of the expression it enters), they are the game's doubles there, in its orders:
- **The tyre**: the TBC's degrees (the camber's peak, `HeatDistrib`'s angle) times 0.017453292519943295 (`sub_584160`); the fitting's pi / 2, 2 / pi and pi (`sub_57AC20`), pi / (pi / 2 - peak) worked out whatever the peak (the port held it to 0 within 1e-6 of 90 degrees); the peaks' 1 / c and the cosine's ((1 / c) F) pi (`sub_5830F0`, `sub_56DD80`; the port's pi / c and (pi / c) F); the camber shape's test against the double pi / 2; the ground lattice's sqrt(2) and the patch's 1 + sqrt(2).
- **The head**: `MinOri`, `MaxOri` x 0.017453292519943295 (`sub_56D3D0`).
- **The aids** (`sub_57BE30`): Steering Help's angle (1 / L) x theta x 0.017453292519943295; Spin Recovery's 18 degrees, the double 0.3141592653589793; Autopit's quarter cosines with the double pi and its stall's offset b a double (the port kept a float); the steering lock's law cos((v / V_r) pi) (the port's pi v / V_r; the sensitivity's v x pi / 64 is already the port's pi v / 64 to the bit).
- **The oil** (`sub_572E80`): the pressure's 0.5358549222797928 and the heating's double pi.
- **The wheels** (`sub_581500`): each wheel's own angle (+0xC4) is fmod(phi, 2 pi) with the double 2 pi, a backward angle staying negative (the port moved it into [0, 2 pi)); the drawn roll, the port's own, keeps [0, 2 pi) with the same constant.
- **Gravity**: the double 9.81 for the multibody's bodies' weight (`sub_57B8C0`), the head's, the tank's sag (`sub_578840`; also the car without the multibody model's), the static placement's weights in the game's order (W = (m + 0.5) g, the sprung CG's moments times 1 / W, each corner's two shares multiplied before W), the jacks' m x 1.5328125e-05 as one double (`sub_56B0D0`).
Ported (`physics.c`): `PL_PI`, `PL_HALF_PI`, `PL_TWO_OVER_PI`, `PL_TWO_PI`, `PL_DEG`, `PL_GRAVITY`, and `PL_FD` (moved to the top of the file) where the float's form differs; in float every value and order is the port's to the bit (`tools/simreal_check.py`: 849 constants, none differs). Read on the way and not ported then: the aids' float constants (Brake Help's, Autopit's pedals), the two headings' form (the game's difference of two arctangents, wrapped with the float pi and 2 pi), the jacks' anchor's order of its sum (ported since: sixteenth part below), and the AI's double 9.81 (the fifteenth part).

**Measurements of the twelfth part** (harness with the PC's definitions, each commit against the one before; in float 32 identical to `refs_base` at each):
- the tyre: 21 identical, 11 differ by rounding: `aids_ham` (ABS 2 stops in 72.2 m instead of 72.1), `burst_ham` and `slow_rt` (last digits), `mbrest_*` (|R^T R - I| in its last digits, heights and loads the same), `mbtime_nsc` (trials 9,494 instead of 9,480), `tdrive_ham` (414 wheel releases, 438 events in 46,984 passes instead of 388 and 486), `wall` (final x -222.94, wall -253.1);
- the head, the oil and the wheels: 32 identical (the head is the camera's and the harness does not run it; the oil's pressure is printed nowhere; the wheel's angle turns its axes only when the wheel is not axisymmetric);
- the aids: 30 identical, `mbtime_nsc` (trials 9,490) and `slow_rt` (last digits), by the steering lock under Steer Ratio Speed;
- gravity: 21 identical, 11 differ by rounding: `aids_ham` (72.1 m again), `burst_ham`, `mbrest_*` (the worst link error at the start 5.6e-17 m instead of 0: the placement in the game's order; heights and loads the same), `mbtime_nsc` (trials 9,480), `slow_rt`, `tdrive_ham` (449 wheel releases, 455 events in 46,992 passes, at most 14 changes of one lock in a second instead of 12), `wall` (`highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -222.27 (wall -252.4)`);
- in all, against `refs_pc`: 22 identical, 10 differ (the same but `aids_ham`). The AI's modes, the tyres', the transmission's, the weather's, `starter`, `collide*` and `hit*`: identical.
- PC smoke: `workers=0` and `workers=2` identical to the byte; against `log_ref_current.txt` the nine AI cars' lines identical to the byte for the whole run (3,320 lines, to step 19,920); the player's line from step 2,040 (5.7 s, on the way to the wall: its contacts counted 7,861 instead of 7,856), parts by 0.1 m at step 2,280 and ends at -892.7 / -259.9 instead of -885.2 / -247.6. In the rain (`wsteps=0.88 wseed=7`) against main's program: the AI's lines identical, the player's from step 1,920.

**Thirteenth part: the brake discs in kelvins (27 November 2026, both machines).** The game keeps the player's disc temperature in kelvins, a double of each wheel (+0x5B0), and the AI's object its discs in kelvins too, floats (`spec_multicorps` §27; the real game's telemetry gives `mBrakeTemp` 299.1 to 300.0 at the start of each Montreal recording, the air in kelvins). The port held both in deg C (the eighth part left it so). Ported (`physics.c`, on both machines, the Vita in float):
- the player's: the disc starts at the air + 273.16 (`sub_57F6F0`); its bounds are each value + 273.16, a curve's cold and hot left unwritten T_min - `BrakeFadeRange` and `BrakeFadeRange` + T_max of those, the slopes pi / (cold - T_min) and pi / (hot - T_max) and the wear's T_mid of the kelvins; at each step (`brake_disc`, `sub_569330`) the ambient ((track + 273.16) + (273.16 + air)) / 2 of the weather's floats (the port's air + half the track's offset), the wear (P (T T T w)) h with T itself (the port's (T + 273.16)^3) and w the wear rate times the `Failure Rate`'s factor, T + h (flux / e) (the port's T + h flux / e); Brake Help's cap 1148.16 K; the probe gives deg C (T - 273.16, as the oil's), which the HUD, the glow, the replay and the harness read;
- the AI's (`phys_ai_discs`, `sub_59B790`): from the air + the float 273.16 (`sub_5A1630`; the port started at the mean of the air and the track), the ambient (track + air) / 2 + the float 273.16, T + ((P H) / 2 + (C1 |v| + C0)(T_amb - T)) dt with C0 and C1 the axle's sums x 0.53 apart; `phys_ai_disc_temps` gives deg C. The AI's physics does not read them: only the glow.
In float the Vita's disc in kelvins keeps a 300 K float's last bit (3e-5 K): a disc that cools towards the ambient stops about half a kelvin from it with the default `BrakeCooling` of 0.011 (the step's cooling of 1/360 s under half that bit), its share of `BrakeTorque` then within the fade's slope over that half kelvin of the double's (5e-4 for the BMW's, whose fade starts at -400 deg C).

**Measurements of the thirteenth part.**
- Harness in float, against the twelfth part's (`refs_base` for the rest): 29 identical, 3 differ, by the fade's rounding in float kelvins: `collide` (one impulse 67,667 instead of 67,666 N s), `slow_rt` (the braking from 20 deg C: wheel speeds and loads in their last digits), `tdrive_ham` (606 wheel releases, 59 clutch releases, 604 events in 47,112 passes instead of 658, 59 and 571 in 47,100; at most 10 changes of one lock in a second instead of 18); `wall` unchanged (-222.82).
- Harness with the PC's definitions: 31 identical, `tdrive_ham` (426 wheel releases, 478 events in 46,992 passes instead of 449 and 455; at most 12 changes of one lock in a second). The engine and brakes mode's brake runs (the BMW from 300 to 80 km/h at 20 and at 600 deg C, from 200 to 60 km/h; `BRAKE=`): the same times and temperatures to their printed digits, in float and in double.
- PC smoke, dry and in the rain: the twelfth part's lines identical to the byte (the player's discs' kelvins change none of its printed digits; the AI's discs only their glow).

**The cost of the twelfth and thirteenth parts** (27 November 2026; the smoke's run, `workers=0`, headless, four rounds over main and the branch in turn, each run's two `perf:` lines): frames per second, median of eight, main 1,584, the branch 1,727; `perf` "a step" 0.295 / 0.275 ms; `prof phys:` 0.250 / 0.240 ms; the AI's tick on the main thread 0.040 / 0.040 ms: within the runs' spread (1,532 to 1,814 fps), from 5.7 s the player's run is another one. The harness's player's step (`mbtime`, five runs each, with the PC's definitions): Hammer 0.0592 ms a call on main (median), 0.0600 now; NSC 0.0661 and 0.0664: the same within 1.5 %.

**Checks of the twelfth and thirteenth parts (27 November 2026, `verify_branch.sh`):** the harness in float 29 identical to `refs_base`, the 3 of the thirteenth part; with the PC's definitions 22 identical to `refs_pc`, 10 different (the twelfth part's, `tdrive_ham` with the thirteenth's); `wall` -222.82 in float, -222.27 with the PC's definitions; the VPK and the PC built without any warning; the smoke at `workers=0` and `workers=2` identical to the byte; against `log_ref_current.txt` and in the rain against main's program, the AI's lines identical to the byte, the player's from 5.7 s (5.3 s in the rain), every car home; `tools/check_build.py` 94 sources compiled; `tools/doc_refs.py` clean; `tools/simscan.py` (physics_ai.c with the PC's definitions): `phys_ai_ahead` and `ai_call_passes` write nothing and read the same globals as on main, `phys_ai_discs` writes nothing (its globals the weather's floats and `KELVIN`); `statecheck` (87,235 and 183,432 uses checked, none changed after its last save) and `walkcheck` (with `walks=1`: 31,584 and 68,892 walks checked, none differing; the smoke's lines the same).

**Fourteenth part: the session clock's double where the game reads it, its float copy where it keeps one (27 November 2026, both machines).** Read in the exe, every read of `dbl_9D5C80` (308 in 184 functions) and of the AI controller's own copy (`spec_multicorps` §28): the controller stores the float of the clock at +0x5838 at each car's tick (`sub_425CC0`) and its timers read that float, as the port's `g_clock` did; but four of its functions read the double itself, at the world pass's 53 bits: the marks' poster (`sub_4325A0`: a mark live while the double is at or below its deadline, the new deadline the double + the hold), the first mistake's schedule at a placement (`sub_4304B0`: the double + the wait, the wait stored as a float first), the lights' phase (`sub_430FC0`: the window against the double less the first light's float, the blips' end compared with the double and the time into a part the double less its start), and the scoring's crossing (`sub_46C6F0`: the time into the lap, and so the lap's time, the crossing's double less the lap's float start; the crossing's float the lap's new start). The stall's jacks and fuel read the double (`sub_563220`, `sub_560670`); the results' stream writes each line's et with the double itself (`sub_486760`), the score line's t and et with the scoring's floats; every replay record's time is the float of the double. The port gave all of them the float of `race.c`'s double. Ported:
- `ai.c`: `ai_update` takes the double; the tick's clock is worked out in double (`g_clock_s`, the clock less the time left in the frame's steps) and its float is the controller's copy (`g_clock`, as before); `post_mark`, `post_full` and the human car's marks, the first mistake's schedule (`arm_mistake`), `grid_throttle` (the window kept unrounded on the PC, as the game's register), the crossing's split and lap times (`cross`), the stall's jacks and fuel read the double; where the game keeps the clock across a rand() call in a float (the line locks, a blips part's end), the float of the double;
- `results.c`: `results_cross` and `results_stream` take the double, the stream's et written with it, a crossing's laps and splits and its score line's et with its float, as the game's;
- `race_results.c`: the replay's timing event at a sector line the crossing's double less the lap's start, rounded once; the port's camera paths (`campath=`, the trailer's) at the frame's drawn clock in double;
- both machines: an operation on the double is a double's on the Vita too, as `race.c`'s world pass groups (`PORT_AI_FLOAT_EVAL` keeps the AI's float expressions in float: the lights' window, a float sum, stays one on the Vita).
Read and left (roadmap): the crossing's own time is interpolated in the tick by the game (`sub_595580`: the vehicle's step instant less the part of the tick before the line, at most 0.025 s), the port's crossing is its tick's clock (every lap time of the port a whole number of 1/40 s); the frame's readers of the double that `ai.c` ports (the formation's, the yellows') keep the float copy; the placement's last good instant +0x57E4 = the double + 5 (`sub_42D560`), which the port's stuck test does not set.

**Measurements of the fourteenth part.**
- Harness: unchanged (none of these files is in it): 32 identical in float and with the PC's definitions.
- PC smoke: `workers=0` and `workers=2` identical to the byte (fcb2a1b1a712); against `log_ref_current.txt` the AI lines part from step 120 (2 s on the grid: ai0's revs 1,862 instead of 1,880 rpm, the blips by the double), the player's from step 780 (13 s, the field elsewhere around it); every car home with its five laps. In the rain (`wsteps=0.88 wseed=7`, 2dadbb389534) the AI lines from step 120, the player's from 900, the same end as main's (one car on its fourth lap at the run's end).
- A race's timing (`laps=72 escmenu=3700,0.5,2`: 72 laps of Brianza_JR, an hour of session, the results' file written at the restart; main, the fourteenth part alone and both parts): every lap of every car a whole number of 1/40 s, before and after (the crossing at its tick: roadmap); on main a lap's time is the difference of its two float crossings (each lap against its start's and the next's difference within the file's 0.1 ms, their sum over a car's race within 0.4 ms of its crossings' span), with the fourteenth part the crossing's double less the float start, as the game's a2 (within 0.2 ms of the floats' difference, the sum within 0.4 ms, with both parts 1.2 ms): each lap within half a float step of the double's difference (0.06 ms below 2,048 s, 0.12 ms above) where main's was within a step. No drift over the hour: the session clock's lines (`clocktest`) give 150.500 s for 9,030 steps of 1/60 s at the end; the stream's score lines' t is the difference of their et to their 1 ms in every run; the times shown and recorded (the HUD's, the results' %.3f and %.4f) are those of main but where a float step at an hour (0.24 ms) straddles their last digit. The race itself parts from 2 s (the grid's revs): mean lap 50.663 s on main, 50.625 s with the fourteenth part alone, 50.752 s with both parts, 50.753 s for main with `seed=2` (the spread of one race to the next), the leader home at 3,649.5, 3,647.3 and 3,655.5 s.
- Montreal (024): the section's protocol (024's second drive, `tomonitor=1 redrive=2`, T = 3 to 18 s, 120,000 frames, sixteen runs a build, the frozen copy of the real game's `UserData` of 17:09), both parts against main 28b31c5: PC 157 laps (10 over 80 s), mean 76.862 s, turns 1-2 98.9, 3-4 114.7, 6-7 94.7, 8-9 147.2 km/h, against main's 163 (5), 76.863 s, 99.1, 114.9, 94.7, 147.1; float 154 (10), 76.868 s, 99.1, 115.0, 94.8, 147.2 against 155 (13), 76.859 s, 99.1, 114.8, 94.7, 147.1; the game 76.939 s, 99.1, 114.1, 92.4, 146.6; the hairpin and the chicane the same to 0.1 km/h, the exits' body slip within 0.2 degree on the PC and 0.8 in float (turns 3-4's exit at 728 and 732 m, where the float build's spread is the larger: main 7.98 and 9.64, the branch 7.33 and 8.86, the game 7.70 and 8.36): within the runs' spread, nothing worse.

**Fifteenth part: the AI's dry weight as its preparation makes it (27 November 2026, the PC).** The double 9.81 (`dbl_6EFDD0`) has, besides the player's placement (§27), three users: the AI's preparation `sub_5A1630` and the garage's estimates `sub_5B45D0`, `sub_5B4910` (the port's estimates are its own model, spec_garage_moniteur §12: nothing to port); the float 9.8100004 is the AI's tables' (`sub_598D90`, the port's `GRAVITY`) and the HUD's. In `sub_5A1630`, at 53 bits (`spec_multicorps` §28): W = the HDV's Mass (a double of the file object) x 9.81; the CG settings CGRight and CGRear as doubles (notch x step + min); each wheel's share ((1 - rear) or rear) x ((1 - right) or right) kept in the register, its float stored as the wheel's share; each dry load the share x W stored as a float, the rear left's share read back from its float before its product (it is stored first). The port took the float `GRAVITY` and the float shares of the float settings. Ported (`physics.c`, `AI_PREP_GRAVITY`; `simreal.h` `AI_D(x)`, a double constant of the game in the AI's expressions, its float in float): on the PC the dry weight as above (the `preal` Mass and settings); in float the port's expression to the bit (`tools/simreal_check.py` checks `AI_D`'s literals with `PR`'s: 854 constants, none differs).

**Measurements of the fifteenth part.**
- Harness in float: 32 identical to `refs_base` (the float build's expression is the port's). With the PC's definitions 31 identical to `refs_pc`, `aispin_ae` differs in 38 of its 560 lines from 6.1 s, in the last digits (a speed 54.69 -> 54.70 m/s, a position 0.01 m; the same top speed 63.59 m/s after the flick): the AE86's dry loads, whose CG settings' floats are not their doubles; `wall` -222.82 and -222.27, unchanged.
- PC smoke: `workers=0` and `workers=2` identical to the byte (8dbc545ff42e); against the fourteenth part's the AI lines part from step 1,020 (17 s, ai3's wheel field 0.03 -> 0.04), the player's from 1,440; every car home with its five laps. In the rain (efac0b44e23c) from step 780.

**The cost of the fourteenth and fifteenth parts** (27 November 2026; the smoke's run, `workers=0`, headless, four rounds over main and the branch in turn, each run's two `perf:` lines): frames per second, median of eight, main 1,612, the branch 1,731; `perf` "a step" 0.290 / 0.260 ms; `prof phys:` 0.240 / 0.220 ms; the AI's tick on the main thread 0.040 / 0.040 ms: within the runs' spread (1,514 to 1,859 fps), the AI's few operations on the double (a sum and a comparison or two a car a tick) and the dry weight's at the preparation unmeasurable. The Vita's code takes the same operations on the double (not measured on the console).

**Checks of the fourteenth and fifteenth parts (27 November 2026, `verify_branch.sh`):** the harness in float 32 identical to `refs_base`; with the PC's definitions 31 identical to `refs_pc`, `aispin_ae` by the fifteenth part; `wall` -222.82 in float, -222.27 with the PC's definitions; the VPK and the PC built without any warning (the one line counted is CMake's unused-cli note at a reconfiguration); the smoke at `workers=0` and `workers=2` identical to the byte (8dbc545ff42e); against `log_ref_current.txt` the AI lines from 2 s, the player's from 13 s, every car home with its five laps; in the rain against main's program (9ea095c3344f) efac0b44e23c, the AI lines from 2 s, the same end; `tools/check_build.py` 94 sources compiled; `tools/doc_refs.py` clean; `tools/simreal_check.py` 854 constants, none differs; `tools/simscan.py` (the PC's definitions): `phys_ai_ahead`, `walk_item` and `ai_call_passes` read and write the same globals as on main (the walk reads the controller's float copy `g_clock`, never the double); `statecheck` (123,828 and 272,788 uses checked at `workers=0`, 79,274 and 177,124 at 2, none changed after its last save) and `walkcheck` (`walks=1` at `workers=2`: 27,904 and 66,357 walks checked, none differing; the smoke's lines the same); `tools/make_public_release.py` 0 blocking.

**Still to do (roadmap):** the crossing's interpolation in the tick (`sub_595580`); the frame's readers of the double in `ai.c`; the placement's +0x57E4 (`spec_multicorps` §28). The aids' float constants and their headings' form, the jacks' anchor's order: the sixteenth part, below.

**Sixteenth part: the aids' floats with their operands, their line point and headings, the jacks' anchor (27 November 2026, the PC).** The same rule and line (`PORT_PLAYER_FLOAT`, `PHYS_DOUBLE`). Read instruction by instruction in `sub_57BE30`, `sub_568BE0` and `sub_56B0D0` (`spec_multicorps` §29: each float constant of the aids, the width and value of each operand where it enters, the orders of the operations), the player's double code took the port's double spellings of the aids' float constants and its own forms of their operands. Ported (`physics.c`; `simreal.h` `PR_F32`, a float of the game in the player's double code, in float the float itself; `tools/simreal_check.py` counts its literals with `PR`'s):
- **Brake Help**: 1 / 3, 3.1666667, 0.95, 269.99994, 0.8 and 1 / 13 as the game's floats (0.95 is 0.949999988079071 in double); the speed |V|^2 = V_x^2 + (V_y^2 + V_z^2) with V_z read back from the float the game stores, the guard's pedals on the speed's float; the guard from the CG's floats (its height 0), the nose's doubles for the first waypoint's side and its floats for the others, each edge point a float, the crossing as `sub_568BE0` works it out (along the edge's direction (perp_z, 0, -perp_x), by the ratio of its two components), t_min a float, lambda and the nose's cosine in the game's orders.
- **Autopit**: its pedals' 0.2 and -0.2 the floats (at the stall, at the exit at red, in the traffic), the exit's target (delta + 10) x the double 0.2 (the port divided by 5); at the stall the car's AIW point and its offset to the stall floats, the speed along the stall from the velocity's floats, the stall's share from the distance's float.
- **Repeat Shifts and Auto Shift Override Time**: a press is dropped while the window's end, (n + 1) x the float 0.05 (or the setting's float) + the last shift's date, is past the clock; the port compared the time since the date with the window, 0.05 a double. The float 0.05 lengthens the window by 1.5e-9 s a notch: a press exactly at its end is dropped, as in the game.
- **The line point** of Brake Help and Steering Help (`line_pt`, once per step, the game's first look `g_line_cg_f`): the nearest waypoint's cache keeps the CG's double (the port kept a float: `AidState.near_at` is `preal`) and is tested with the squared distance in the game's order against the double 0.1 x 0.1 (0.010000000000000002), Spin Recovery's cache in its own order (`g_near_new` says whether a call looked again); the CG read in double when the cache held, its float after a search; p = (E - x).dir in the game's order and stored as a float; the neighbour's share -(p x (1 / L)) towards the next waypoint; half the car's offset at the two waypoints, x from o0's double and z from its float, stored as floats; the braking speed interpolated with that share.
- **Steering Help**: the nose's heading less the aim's, two arctangents (the aim a float, plus the offset's floats, less the CG's floats whatever the cache), brought into the half turns with the floats pi and 2 pi (3.1415927, 6.2831855), times the inverse of the step's lock; D from the velocity's floats; |dir| and the fade's speed along the rear axis in the game's orders.
- **Spin Recovery**: the heading wanted less the nose's (atan2(-t_z, t_x), atan2(-n_z, n_x)), the nose's moved by the float 2 pi when the two are more than the double pi apart, against the double pi / 10; the CG's floats for the garage (d^2 < 9: the port's d^2 <= 9), the side and the target; the speed's square, the side and the yaw rate in the game's orders.
- **The jacks**: each anchor's height one double summed in the game's order, (((y - h) + lift) + ride height) + m x 1.5328125e-05, the lift added at each evaluation 0 (the port added (y - h) and (lift + ride height) + m g / 4k at each evaluation).
In float every value and order is the port's to the bit: the Vita keeps its forms (`line_nb`, `nose_angle`, its guard, its sums); `tools/simreal_check.py`: 882 constants, none differs. The two headings' forms are the game's rule on the Vita too (the same angle to the rounding: the two forms agree to an ulp on random poses); kept behind `PORT_PLAYER_FLOAT` with the rest, the float build unchanged. The roadmap's "Autopit's pedals 0.2, 0.1, 0.05" held for the 0.2 only: the float 0.05 is Repeat Shifts', the float 0.1 the lane worker's wave. Read on the way and not ported, rules rather than widths, for both machines (roadmap, "The aids' rules read with their floats"): Autopit's traffic (the car's speed |V| and the car's 3D axes from its CG), its exit at red from the CG, its pull along the nearest waypoint's perpendicular alone, the lane worker's wave (`race.c`), Brake Help's V_ref without the port's test of an unknown speed.

**Measurements of the sixteenth part** (each commit against the one before; the harness's 32 outputs, then its aids' and jacks' tests `aids <veh> sh bh guard sr autopit repeat override` and `jacks <veh>` on the AE86, the NSC, the Hammer and the rTrainer, run again with more digits; in float everything identical at each commit):
- the harness's 32 outputs: identical in float and with the PC's definitions at each commit (`refs.sh` runs the aids off but `aids_ham`'s ABS, whose path none of these touch): `aids_ham` and `slow_rt` unchanged, `wall` -222.82 and -222.27;
- Brake Help's floats: Brake Help 2 on the NSC from 6 s by rounding (117.5 -> 117.4 km/h at 6 s, the same 50.7 km/h at the corner), level 1 in the sixth digit of its brake; the guard's V_r 214.58803 -> 214.58801 km/h at the start, the same 85.6 km/h off the road;
- Autopit's floats: its steering at 11 s +0.042453 -> +0.042525, the stop 0.3581 -> 0.3572 m from the stall (0.2359 -> 0.2335 m behind a car parked at 80 m);
- Repeat Shifts' and the override's sums: unchanged, and a press exactly 0.1 or 0.2 s after (n 1, 3) too: the harness's step of the float 1/90 s puts it 2.4e-9 s past the window;
- the line point: Steering Help 3 from 3 m aside h +0.6856385 -> +0.6856344 at 1 s, the offset within 0.6 mm to 6 s, then the throttle's on-off of the test parts the runs; Steering Help 1 and 2 and the circles the same way; Brake Help 2 on the NSC and Autopit (its stop 0.357 -> 0.365 m) by rounding;
- the headings: Steering Help 3 from 3 m aside h +0.0965779 -> +0.0965771 at 2 s, on the circle of 60 m +0.1631012 -> +0.1630047; Autopit's stop 0.365 -> 0.359 m (its steering is Steering Help 3); Spin Recovery identical (its torque reads the angle's sign and its test only, which the rounding did not move);
- the jacks: identical to the last digit of the pose's and the loads' floats the harness reads (the order moves the anchor by an ulp of its double);
- PC smoke: `workers=0` and `workers=2` identical to the byte, and to `log_ref_current.txt` (8dbc545ff42e): its profile has no aid on; in the rain identical to main's program (efac0b44e23c). With the aids on (a copy of the profile with Steering Help 3, Brake Help 2 and Spin Recovery 1): `workers=0` and `workers=2` identical to the byte (caeee579b08a); against main's program the player's line from step 2,820 (7.8 s: its place 383.3 -> 383.4 m along x), the nine AI cars' lines identical to the byte to step 15,000 (41.7 s), where the player's car, elsewhere, meets them; in the rain (`wsteps=0.88 wseed=7`) the player's line from step 2,760 and the AI's from 7,920 (22 s), eight cars home in both.

**The cost of the sixteenth part** (27 November 2026; the smoke's run, `workers=0`, headless, main's program and the branch's in turn, each run's two `perf:` lines): without aids (the smoke's profile), four rounds, frames per second median of eight 1,857 on main and 1,827 on the branch (all runs 1,659 to 1,985), `perf` "a step" 0.250 and 0.250 ms, `prof phys:` 0.210 and 0.210 ms, `prof:` player 0.080 and 0.080 ms, the AI 0.145 and 0.145 ms; with Steering Help 3, Brake Help 2 and Spin Recovery 1, two rounds, 1,544 and 1,550 fps (1,389 to 1,657), "a step" 0.280 and 0.250 ms, `prof phys:` 0.230 and 0.225 ms, the player 0.100 and 0.100 ms: within the runs' spread, the line point's second look and its few float stores unmeasurable. The Vita's code is unchanged.

**Checks of the sixteenth part (27 November 2026, `verify_branch.sh`):** the harness in float 32 identical to `refs_base`; with the PC's definitions 32 identical to `refs_pc`; `wall` -222.82 in float, -222.27 with the PC's definitions; the VPK and the PC built without any warning; the smoke at `workers=0` and `workers=2` identical to the byte and to `log_ref_current.txt` (8dbc545ff42e); in the rain against main's program identical (efac0b44e23c); `tools/check_build.py` 94 sources compiled; `tools/doc_refs.py` clean; `tools/simreal_check.py` 882 constants, none differs; `tools/simscan.py` (the PC's definitions, `physics.c`, `water.c`, `track.c`, `ai_walk.c`): `phys_ai_ahead`, `ai_call_passes`, `walk_item` and `phys_ai_discs` read and write the same globals as on main (the line numbers apart: the new `g_near_new` and `g_line_cg_f` are the player's step's only); `statecheck` (132,984 and 291,324 uses checked at `workers=0`, 87,615 and 194,528 at 2, none changed after its last save) and `walkcheck` (`walks=1` at `workers=2`: 36,374 and 82,167 walks checked, none differing; the smoke's lines the same); `tools/make_public_release.py` 0 blocking.

**Still to do (roadmap):** the aids' rules read with their floats, for both machines (Autopit's traffic and exit at red from the CG, its pull, the lane worker's wave, Brake Help's V_ref; `spec_multicorps` §29).
**Seventeenth part: a line's crossing within its tick, the formation's and the caution's readers of the clock, the AI's reset's grace (27 November 2026, both machines).** Read in the exe (`spec_multicorps` §30, `spec_collisions_joueur` §26): the scoring takes a line's crossing at the vehicle's step instant (+0x286C) less the part of the tick before the line (`sub_595580`): from the line's first cut in the game's order (the trigger instance's triangles in theirs, each against the 13 segments in theirs, a response sent at each cut: `sub_5DC880`, `sub_5E1410`; the record the segment, the triangle's normal and the cut point), for the end of the cut segment and for the car's point R (`sub_595200`), the distance beyond the line's plane over the speed towards it at the pass (the velocity and the spin of the 40 Hz object), the larger, held to [0, 0.025 s]: the time since the nose crossed, at its velocity of the pass, where the port took the tick's clock and every lap time of its AI was a whole number of 1/40 s. The steward's functions of the formation and of the caution (`sub_486690`, `sub_48B200`, `sub_4863B0`, `sub_48A3B0`, `sub_488180`) and the lights' launch (`sub_4844A0`) run in the frame at 24 bits on the double: the files' upkeep each second is the float of the last one less the double, rounded, at least 1 s away (the new one the double's float); the green is ((the double + 3) + 2r) + 5, each operation rounded; the port's ran in the AI's tick on the controller's float copy, and added the 5 before the 2r. The slow-car tests' last good instant +0x57E4 (an AI car's mark past 1 s, the human car's past 3 s, a recovery's end under 0.5 s, `sub_425CC0`, `sub_42D260`) is 0 at every placement (`sub_4304B0`) and the double + 5 at the AI's reset (`sub_42D560`: Toggle AI Control, a waiting car's green, the rolling start's skip; at the formation's start the placing after it sets 0 again); the port kept the car's last fast tick, the human's from the session before. Ported:
- `track_ground.c` `track_trigger_cuts`: a line's first cut in the game's order (the segment, the triangle's plane).
- `physics_collision.c`: `coll_pass` takes the part of each line it meets (`trig_part_of`: the cut segment's end and the port's R, `ref_q`, at the front given by `phys_set_pass_front`; the pass's velocity and spin, world; the segment's time stored as a float, R's kept, the larger held to the float 0.025); `phys_trigger_part` for the AI's tick, `phys_trigger_take` with the pass's time into the player's call (`g_pass_tin`).
- `ai.c`: each line an AI car meets timed at its tick's clock less the part (`Bot.cross_t`), the AI's passes of the player's car the same (`ai_player_trig_take`); `cross` takes the lap's time, the splits, the lap's start, the timed race's end and the finish time from the crossing, the pit request at the double + 2 (`flt_73400C`); `form_track`, `form_follow`, `roll_ready`, `yel_join`, `line_event`, `yel_change`, `yellow_tick`, `ai_form_begin`, `ai_rolling_ready` on the tick's double, each operation on it rounded (`CLK24`); `plant` puts `ok_t` at 0, the session's reset `g_pl_tok`, `pl_reset` and `ai_form_skip` (the human car's too) at the double + 5.
- `race.c`: the human's crossings at his call's start plus the pass's time less the part (`timing`, `finish_lap`); the lights' green in the game's order (`start_lights`).
- `results.c`: `results_cross` takes the clock (the stream's line) and the crossing (its et, the laps, the splits, the replay's timing event).
Read and left (roadmap): the game's step instant is the physics' own time (its count of steps of 1/360 s), which the port takes as its tick's session clock; the formation's late joiners of `sub_486690` (past the phase's time + 4 s, a car in no file joins one).

**Measurements of the seventeenth part.**
- Harness: unchanged, 32 identical in float to `refs_base` and with the PC's definitions to `refs_pc` (no trigger line in it); `wall` -222.82 and -222.27.
- PC smoke: `workers=0` and `workers=2` identical to the byte, 8dbc545ff42e (main's, after each of the three rules); in the rain efac0b44e23c (main's): the crossings change the results only, which the smoke's lines do not carry, and its starts make no reset.
- A race's timing (72 laps of Brianza_JR, an hour of session, `laps=72 clocktest escmenu=3700,0.5,2`): the simulation identical to the byte to main's (37,000 `sim` lines, the crossings do not feed it back); the 1,944 score lines' crossings modulo 1/40 s in five bins of 5 ms 381, 391, 412, 387, 373 (4 % within 0.5 ms of a tick, a uniform spread's), main's 1,944 all on a tick; the 648 laps 123, 126, 125, 127, 147, main's on a tick to the float's rounding; each car's laps summed within 0.1 ms of its crossings' span; the stream's line (%.1f at the clock) against its et up to 0.074 s (the part and the rounding). The real game's 024 (Montreal, its results file): 44 crossings 12, 7, 11, 7, 7, 11 laps 2, 3, 3, 0, 3. With the three rules (the branch's head) the same to the byte: the simulation and the results.
- Montreal (024): the section's protocol (024's second drive, `tomonitor=1 redrive=2`, T = 3 to 18 s, 120,000 frames, sixteen runs a build, the frozen copy of the real game's `UserData` of 17:09), main 6fe7439 against the three rules, the PC and the float builds: the 32 runs' telemetry identical to the byte, PC 157 laps (10 over 80 s), mean 76.862 s, turns 1-2 98.9, 3-4 114.7, 6-7 94.7, 8-9 147.2 km/h; float 154 (10), 76.868 s, 99.1, 115.0, 94.8, 147.2; the game 76.939 s, 99.1, 114.1, 92.4, 146.6. The crossings move the scoring only, which these runs do not write (the practice is not closed before the program's end); the real game's 024 results' crossings spread over the tick as the port's now do (above).
- The starts and the caution at Brianza_JR (`form1`; `form2 skipform`; `yellow`; `cmd=Toggle_AI_Control@20`): the grace's rule parts the rolling start skipped 2 s in from step 660 (11 s, 2 s after the skip at 9.00 s: the field at 0.75 Vf posts no slow-car mark in the grace), the three others identical to the byte; the frame's readers' rule leaves all four identical to the byte (the `sim` lines; the `ai` lines but the AIW's load time): none of their comparisons falls on the other side of the clock's rounding.
- Threads: `tools/simscan.py` on `phys_ai_ahead`, the walk and the passes: the same summaries as main's (nothing new written in the AI's parallel passes); `walkcheck statecheck` at 0 and 2 workers: no state changed after its last save, no corner speed differing.

**The cost of the seventeenth part** (27 November 2026; the smoke's run, `workers=0`, headless, four rounds over main and the branch in turn, each run's two `perf:` lines): frames per second, median of eight, main 1,827, the branch 1,823; `perf` "a step" 0.290 / 0.250 ms; `prof phys:` 0.215 / 0.215 ms; the AI's tick on the main thread 0.040 / 0.040 ms: within the runs' spread (1,679 to 1,997 fps). The parts are worked out only at a pass that meets a line (a few a lap a car: one query of the trigger triangles in the game's order and two divisions), the readers' and the grace's few roundings and stores are nothing.

**Checks of the seventeenth part (27 November 2026, `verify_branch.sh`):** the harness in float 32 identical to `refs_base`, with the PC's definitions 32 identical to `refs_pc`; `wall` -222.82 in float, -222.27 with the PC's definitions; the VPK and the PC built without any warning; the smoke at `workers=0` and `workers=2` identical to the byte and to `log_ref_current.txt` (8dbc545ff42e), in the rain to main's (efac0b44e23c); `check_build` 94 sources compiled; `doc_refs` 0 broken; `site_stats` up to date; `make_public_release` 0 blocking.

**Still to do (roadmap):** the game's step instant's own clock, the formation's late joiners (`spec_multicorps` §30); the aids' rules read with their floats (sixteenth part's "Still to do").

### Small systems of the game (the game's rule) (16 November 2026, `spec_petits_systemes.md`)

Work item 14 of the inventory. Read again in the exe (copies `p2_3`, `p2_3b`); the rule is in prose in the spec, with its certainty. What follows is what the port does with it.

**Ported.**
- **`ArcadeSupport`** (PLR, 0 by default; `spec_petits_systemes` §1): read at the start of each session (`race.c` `g_arcade`). Not 0: in a race with a standing start (types 0 and 1), the player's brake and clutch are held fully down in phases 0, 2 and 4 and the 0.33 s that follow the green (`PhysAidCtx.arcade_hold`, `physics.c`: the game's mode 3, which replaces the pedal held at loading); at a rolling start, no upkeep of the queues during the formation (`ai_formation.c` `ai_set_arcade`, `form_track`; the announcement of `race.c`). Equal to 1: at the player's finish, the hardware plug-ins cut off with the command's messages. PC test (copy of `runsmoke`, `ArcadeSupport="1"`): `walldrive` sets off at the green + 0.33 s instead of the green (first difference at step 540, the car stays at x 295.4 instead of 295.3).
- **`Always Rebuild HAT`** (§3): at 1, the ground is built at each loading without reading the port's cache, then the cache is written again (`track_gdb.c` `ground_load`, "(Always Rebuild HAT)" on the `track ground:` line; Brianza_JR 153 ms on PC). The port's cache keeps its key (`ground_key`: blocks of the TDF, name, place, size and header of each `HATTarget` mesh) instead of the dates of the scene and the TDF and the game's checksum: both keys give the ground that the game would build; they differ only if a file changes without the date or the game's checksum moving, where the game would keep an outdated ground (which is exactly what the key is for rebuilding); the player sees the same ground.
- **Additional seasons `*.aos`** (§4; `rfm.c` `add_seasons`): the `.aos` files of `GamesDir`, after the scan of the rFms; a file whose `RFM` is the `Mod Name` of a mod (or its file name without a `Mod Name`) and which has only `RFM` and one `SEASON` becomes one more season of that mod, read like its other seasons. The game's traces to the journal (`rFm: …`), once each: "There can be only one season per AOS file …", "Trying to add season %s but it already exists". `SeasonSum` is used only for the network.
- **Catalogue of the scenes** (§5.1; `content.c` `tracks_pair`, `content_filter`): a track is a `*.scn` scene and the GDB of the same path; a scene whose name (with `.scn`) exceeds 23 characters is left out, so is a scene with the same name as a scene taken before (without a word, the first one wins), a scene without a GDB is taken with the trace "WARNING: Unable to find track-specific gdb file for: %s.scn"; a GDB without a scene is no longer a track. `rFm scan:` line: `N SCN under TracksDir, left out: …`. The traces of the 19 characters (`RFM filename … too long for multiplayer transfer`, `Season name …`) go to the journal: outside the network they change nothing.
- **JPEG** (§7.1; `jpeg.c`): the game reads its pictures through D3DX9, whose decoder is libjpeg 6b: progressive JPEGs can be read (the port now decodes all the passes, refinements and runs of empty blocks included), lossless and arithmetic ones are refused as by D3DX. Check: a progressive one and the sequential one of the same coefficients give the same pixels to the bit (4:4:4, 4:2:2, 4:2:0, grey, 203 × 117, with restarts); `European_mini.jpg` (the only progressive one installed) within 3 levels at most of D3DX (method of the DCT and of the chrominance upsampling, a difference from before).
- **GEN and SCN** (§7.2; `spin_gen.c` `parse_gen`, `track_scn.c` `parse_scn_text`, `scn_meshfile_lines`): the game's reading rule instead of counting the braces: a block opens at its `Instance=` line (or `Light=`, `Projector=`, `View=`, `Group=`, `ReflectionMapper=`), a line whose last character is `}` (after the spaces, not the tabs) closes it. `R4\leona7` gets its four wheels back (`feeltest`: "4 roues" instead of "0 roues", log line still in French, R_max 2.277 m). A car's GEN is read from the game's copy, whose lines have no trailing tab: there a `}` followed by a tab closes as well (since 2 December 2026, section "A car's GEN as the game's copy holds it"; until then `SMC_AC_Upgrades.gen` and `FOCUS_ST.gen` kept the instances that follow it under the helmet and under `DEBRIS9`). `feeltest` of the 2,565 VEH: only the three cars of `leona7` change. Scenes: no installed scene reads differently (script over the 2,792 GEN and SCN), smoke identical.
- **Results** (§7.4, §7.5; `results.c`): the game's escaping (`&`, `<`, `>`, `"`, `'` and Latin-1 in UTF-8, 504 bytes) for only the fields that the game escapes (names, mod, season, track, texts of the stream: the quotes of a `DriverChange` become `&quot;`); `Setting`, `VehFile`, `CarNumber`, `VehiclesAllowed`, `FinishStatus`, `DNFReason` and the words of `ControlAndAids` as they are. `<Name>` is the driver at the wheel; `<Swap startLap= endLap=>name</Swap>` per run of laps of a driver when someone other than the first drove (`results_drivers`, the driver of each lap kept at its end). `<PenaltyMass>`: set only by the network, never written offline.
- **Keys without a reader** (§6): `Track Markers`, `Display Track Stats` (PLR), `DelayPitCrewLoad` (AIW), `Softness` (TBC): no reading in the exe; `AICornerReductionBase`, `AISens`: absent from the exe; `Sink` is read (HAT ground, already ported). Nothing to port.
- **VEH without a model** (§7.3): the eight RallyWorld VEH accepted by "All Tracks and Vehicles" have no model in the game either (MAS not found at loading, "Could not locate MAS file", the car drives invisible and without feelers): the port does the same.
- **Tools and tests** (§8): `tools/wxcheck.c` (the weather's mode 4 on a file, with the port's `weather.c`; replaces `m4test`); word `nopieces` of `autotest.txt` (the track's batches whole): screenshots while driving on PC (Brianza_JR, `walldrive`, `cmd=Pause@20`) with and without chunks: 0 pixels different, 23,205 triangles out of 81,020 left in the view. `objtest` is replaced by the PC smoke (the cone hit by `walldrive`); `wxtest` copied the laws of the sky and of the lighting, checked by their own lines of the journal. `introshots` was done on PC (step D2, `PORTING_PC`).

- **The AI's learning mode** (`Autocalibrate AI Mode`, PLR, 0 by default; §2, read again on 16 November 2026, evening; `ai.c` "Autocalibrate AI Mode", `race.c` `chat_line`, `learn_event`). The key ≠ 0:
  - each AI keeps, when it starts up, the values of an AI without a talent block: the reading of the RCD **and** the scales of the PLR (`AI Realism`, `AI Limiter`) are skipped (`sub_428B90` goes to its end);
  - test day: no planned stop, the first one at lap 999,999, without the draws of the ordinary plan (`sub_42B940`);
  - at the first step of a test day with exactly two cars (the player and one AI, `Private Test Day` 0), the AI of slot 1: tolerance 0, chat "Track learning started.  Stay out of my way, human.", message centre "Learning mode Activated", learning flag of the AIW set, leaves the garage at once (`sub_430FC0`).
  - During the learning: the dry line (mode 8, main path) takes at the aimed point the point's learned lateral offset and the braking walk the learned speed offset (before the removal of U²); neither weaving nor errors; at each new point reached by the AI, the learning step (`sub_424860`, spec §2, written from the prose: extended latitude, arming, error of the lap, speed at the previous point, bounded lateral correction, recursion beyond 6 m, smoothing of the three points, speed bounded to 15 m/s). The two inputs settled in the exe: the average of **u** (F asked / Fmax) of the two front wheels (`phys_wheel_use`, the one already read by the reaction to sliding) and the **curvature accumulated up to the aimed point** by the braking walk (+0x3EE8: set back to 0 before each walk, −κ of the point while |sum| < 0.25, kept when passing the aimed point; `plan_speed_in`, `b->lr_bend`). The learned values are those of the AIW's points: zero when the AIW is read, kept as long as it stays loaded (`lrn_room`).
  - 2 s after each line of the AI (before its pit decision): error ≥ tolerance: "I can do better. Off by %0.2f meters", tolerance + 0.02; otherwise "Learning mode Deactivated", the file written, the flag drops, "Track Learning successful at %0.2f meters".
  - **The file** `<scene>.ini` (`size=`, `lat=(i,lateral,speed)`, like the game): the game writes it in the folder of the AI's VEH, **the port in its `UserData`**: `UserData/LearnedAI/<folder of the VEH under VehiclesDir>/<scene>.ini`. Each AI reads it when it starts up, in any session: at each folder, from its own up to `VehiclesDir`, the port's copy first then the game's folder (rule of a VEH's files); outside the learning, the line and the walk add its values (index < `size`, mode 8, main path).
  - **The chat outside the network** (`sub_530350` → `sub_52F560`, `sub_4BD200`, `sub_4B4930`): a line "<player's name>: <text>" (the name cut at 63 characters, the line at 127) to the message centre (level 0), to the replay, to the stream of the results (`<Chat>`), to the AIs (`ai_chat`) and to **the monitor's chat box**, shown outside the network as in the game (`APP_SELBOX_MULTIPLAYERCHAT`, `apps_mp.c` `apps_chat_add`): each line cut to the box's width word by word (`sub_508DE0`), the last one shown as long as `Autoscroll` is set (the button `APP_TOGGLEAUTOSCROLLCHATBOX`, Caption2 / Caption3), its colour that of the vehicle whose driver's name starts the line with `Colorcode Chat` (`Multiplayer.ini` of the profile, 1 by default: the game's table of 132 dark colours), black with no driver recognised; the sound `options\chatMessageIn.wav` (absent from the installation: nothing is heard). During the learning "status" ("I am currently hoping for %0.2f meters") and "finish" ("next lap will be my last", tolerance 10⁷), then the `game_rand` draws of an answer that the game sends nowhere. The typing is done in the monitor's box (`TEXTINPUT_MULTI_CHATINPUT`, Enter: `textinput_set_enter_hook`): `ISI_SKIDMORE`, `ISI_SKENDERBEU` and `ISI_BABYFACTORY` act on the career (credits, experience, bought vehicles), then the line is sent outside the network only during the learning (`race_chat_typed`, `sub_4C3BB0`). The first line ("Track learning started.  Stay out of my way, human.") and the messages of the centre go through `lang_tr`; the AI's four other lines ("I can do better…", "Track Learning successful…", "I am currently hoping for…", "next lap will be my last") are printed with the exe's English format and posted through the chat, which looks nothing up (`sub_4316E0`, `sub_423430`): English in every language, as in the port since 27 November 2026 (before, it looked them up).
- **Kiosk mode `[AUTOLAUNCH]`** (§9; `kiosk.c` / `kiosk.h`, `main_session.c` `kiosk_launch`, `kiosk_session_first`, `kiosk_leave`):
  - `Config.ini` of the game's folder, section `[AUTOLAUNCH]` (`Mode` among `QuickRace`, `Replay`, `MultiServer`, `MultiClient`, `Movie`, `LaunchTime`, `VCRCycle`, `VCRFile`, `IPAddress`); `kiosk:` line in the journal;
  - at the main menu (page `MAIN MENU` or none), the inactivity counter advances by the frame's real time (0.5 s at most) as long as nothing moves (mouse: place, buttons, wheel; keyboard; on the Vita: buttons, sticks through the cursor, screens); at `LaunchTime`, the launch;
  - `QuickRace`: game mode Quick Race (the race alone, `sub_48BD00`: the port launched its ticked sessions), session **without a local player's car**, director armed from 1 to 15 s, race at 5 % of the track's length (`CURNT Race Length` 0.05: only the "%" criterion reads it), the chosen track, the monitor; at the first frame: director armed again, TV module 1, black bars closed in 3 s over the monitor's picture, menu music raised in 3 s (volume > 0); `Movie`: `DEMO_PAGE`; `Replay`, `MultiServer`, `MultiClient`: nothing visible (like the game);
  - back to the main menu through the **Escape key** alone (the queue of keyboard keys of the frame, code 1: neither another key, nor the mouse, nor a pad; read again on 17 November 2026, H); on the Vita, which has no keyboard, any button or any new touch (line **`~Kiosk Pad Return`** of `port.h`: Vita 1, PC 0); and, with `No AI Control` 0, when the car of the "player's vehicle" pointer has finished and the TV channel is empty (`sub_4BCF20`): without a player, this pointer is slot 0, the first car drawn (`race_kiosk_field_done`, AI of index 0): session left (results written), game mode and session with a player restored, director disarmed, music cut until the next exit from a session; the counter starts again.
  - **The session without a player's car** (`race_set_no_player`, `ai_set_no_player`, `apps_set_no_player`): the field is `QUICK Opponents` AIs (without the player's +1, the player's vehicle is not excluded from the draw), no cell, no garage, no place in the formation queues or in the search grid for the player; neither the order, nor the monitor, nor the results, nor the pictures (car and shadow), nor the sounds have the player's car; RACE hidden, `race_start_drive` refused; the career does not count the session; the camera watches the first car of the field, then the one the director chooses. The player's car stays loaded (vehicle 0 of the AI), invisible and still in garage 0 of pit 0.
  - **The replay of a session without a player**: the cars at the slots of the draw from 0, without an entry for the player, the player's slot of the header left at 0 (the game keeps there that of the last session that had a player, 0 at the first; `race_replay.c` `rp_rec_slot`).
- **`Max Vehicles`** (`sub_45C070`, read again on 17 November 2026, H; `apps_field.c` `mode_opponents`): the field (opponents of the mode + the local player) bounded, if it is at least 1, by the key `Max Vehicles` of the event block of the GDB (`season_gdb_key`), 104 without the key; a key of 0 or less gives an empty field. No installed GDB has the key: nothing changes with the installed content.
- **Results, `<Setting>`** (`sub_4871F0`, read at the same time): according to the game mode, "Practice", "Quick Race", "Race Weekend", "Season", "Multiplayer", otherwise "Unknown" (before: "Championship" in a championship, M).

**Checked** (rebased on main 71bdddc):
- Harness (`-ffp-contract=off`): `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.34 (wall -251.4)`; 32 outputs identical to `refs_base`. Step E (`tools/simscan.py`): `phys_ai_ahead` reaches the same functions and the same globals as before, line numbers apart.
- PC (copy of `rfpc` with this repository as a submodule, sound at 2 %): smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad` identical byte for byte to `log_ref_current.txt`; loading of the scene identical (`track …` lines).
- PC, test root outside the installation (junctions to the installation, test `rFm` and `Locations` folders): `TestSeason.aos` becomes a season of SR Grand Prix; `TwoSeasons.aos` and `Existing.aos` refused with the game's traces; `OtherMod.aos` ignored; scenes: 40 listed, one of 25 characters left out, a duplicate left out (the installation's wins), one without a GDB taken with the warning.

**Cost**: at loading only (scan of the scenes and of the `.aos` files, one more list; JPEG decoding by coefficients: the memory of the coefficients of a picture, 2 bytes per sample, freed at the end); nothing per frame. Nothing to put in `port.h`.

**Checked, second pass** (rebased on main 8c0f575, `rfpc` 1b49681):
- Harness (`-ffp-contract=off`): `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`; 32 outputs identical to `refs_base` (8c0f575). Step E: `simscan` of `phys_ai_ahead` and of `ai_call_passes` (ai.c, physics.c, track.c): none of the functions of the learning or of the kiosk is reached; the learning step and the chat (`game_rand` draws) are in the controllers, on the steps' thread.
- PC, smoke `race drive log track=Brianza_JR walldrive simlog steps=1 nopad`: identical to `log_ref_current.txt` (8c0f575, 3,320 lines up to step 19,920), `workers=0` identical to `workers=2`. `champtest noime rfm=SRGrandPrix05.rfm season=Hammer_Mixed`: the 53 lines identical to those of 8c0f575 (same copy of `rfpc`); only the `<Setting>` of the result files goes from "Championship" to "Season".
- PC, learning (`testday autocal opponents=1 track=Brianza_JR`, OW Challenge): "Track learning started…" and "Learning mode Activated" at 0.03 s, one lap every 50 s; error of the lap 18.6, 17.5, 16.8, 16.4, 15.0, 14.9 m over the first six laps, then it went up again (29 m at the 39th): fixed on 17 November 2026, see "Learning: the convergence" below; `chat=status@400`: "I am currently hoping for 0.14 meters"; `chat=finish@250`: "next lap will be my last", on the next lap "Learning mode Deactivated", the file `UserData/LearnedAI/rF3/TEAM rfactor/Brianza_JR.ini` (622 points, 240 lateral offsets from −0.51 to +0.39 m, 397 speed offsets from −0.70 to +0.97 m/s), "Track Learning successful at 15.03 meters"; next session without the key: `learn: 1 car(s) read …/Brianza_JR.ini`.
- PC, kiosk (test root outside the installation: junctions to `GameData`, `UIData`, `rFm`… and a `Config.ini` copied with `[AUTOLAUNCH] Mode=QuickRace LaunchTime=3`): launch 3 s after the opening, race, without a player, 9 AIs (`QUICK Opponents` 9), director armed, the camera on the first car then on others; test key (`kioskkey=8`): session left, main menu, new launch 3 s later with a new draw; results file without an `isPlayer` 1 driver.
- Vita3K (lock taken and given back, `xfg.PLR`, `eboot.bin` restored as it was, `autotest.txt`, `Config.ini` and the test files removed): learning (`testday autocal opponents=1 track=Brianza_JR chat=finish@150`): same messages, file written under `ux0:data/rfvita/UserData/LearnedAI/…`, **2.7 to 7.4 µs per step** (460 steps per lap, about 1.3 ms per lap); kiosk (test `Config.ini` `Mode=QuickRace LaunchTime=5`): 12 AIs (`~Max Opponents`), monitor without the player, "Viewing" that changes, views of the director (screenshots of Vita3K's window), black bars, return and relaunch.

**Cost, second pass**: the learning costs only the AI that learns, at each new point (measured above); outside the learning, one test per aimed point and per point of the walk (the offset read only if it exists); the reading of the `.ini` when each AI loads (one file search); the kiosk, one counter per frame at the main menu. Nothing to put in `port.h`.

**Learning: the convergence** (17 November 2026, `spec_petits_systemes` §2, "line" and "Convergence"; IDA copy `p2_4`).
- **What the game does.** The latitude of the line at the aimed point (λ_L, +0x573C) is redone at each step by the aiming slot and bounded to the road's band (road − 1.5 m); the bounds of the step, the pack and the braking walk read it without the learned offset. The lateral law (`sub_421FF0`) does the whole step of its offset o₁ with this λ_L, then only adds the learned offset of the aimed point (or that of the `.ini`), in place and **without a bound**, and aims at λ_L + o₁. The learned offset therefore goes beyond the road's band.
- **The cause.** The port added the learned offset in `line_target`, **before** the road's bound: where the dry line leaves the band (Brianza_JR: exit of the corner of points 140 to 152, line at −3.81 m from the centre and edge of the band at −2.63 m; long corner of points 335 to 380, line at −3.1 to −3.7 m, edge at −3.48 m), the lateral correction had no effect: the car still passed there 1 to 2 m inside the line, the learned offsets there went down to −1.6 and −2.5 m without moving it, and the speed gain of the neighbouring points (good grip, car on the inside) made the error go up. The value of u had nothing to do with it: the port's is the game's (|slip| / (max(|v|; 13) · peak) of `sub_592B30`, measured point by point during the test).
- **Fixed** (`ai_drive.c`): `line_target` no longer adds it; `aim_steer` adds it to λ_L after the step of o₁ and before λ_A = λ_L + o₁, and `lam_line` keeps it until the next step, like the game. Also applies to the offsets read from a `.ini` outside the learning.
- **Checked** (PC, `testday autocal opponents=1 track=Brianza_JR`, OW Challenge): error of the lap 18.50, 15.66, 13.55, 10.93, 8.32, 6.64, 5.18, 3.92, 2.87, 1.96, 1.16, 0.61, 0.13 m: at the 13th lap, below the tolerance of 0.24 m, "Learning mode Deactivated", `UserData/LearnedAI/rF3/TEAM rfactor/Brianza_JR.ini` written, "Track Learning successful at 0.13 meters"; next session without the key: `learn: 1 car(s) read …`. PC smoke identical to `log_ref_current.txt` (no `.ini`: nothing changes outside the learning); harness `wall` and 32 references unchanged. Cost: the same learning step (0.2 µs on PC), one more test per step of the lateral law.
- **Checked again on 18 November 2026** on main 2ac44f2 (the session's time follows the real clock): 18.28, 16.25, 13.68, 11.38, 8.55, 6.74, 5.29, 3.91, 2.96, 1.84, 1.05, 0.50, 0.18 m: "Track Learning successful at 0.18 meters" at the 13th lap, the file written.

**What remains, with the reason**: nothing. The points held as **M** were read again in the exe on 17 November 2026 and ported: the prefix of a chat line (`sub_4B4930`), the kiosk left by Escape only, the automatic return with `No AI Control` 0 (slot 0), the monitor's chat box shown outside the network; see "Replay, kiosk, chat and learning: what remained".

### Cockpit camera under the AI: the frozen head (the game's rule) (18 November 2026, `spec_reglages` C §3.1, `spec_controle_ia` §4.8)

**The defect** (seen by the user): under Toggle AI Control, the cockpit view went askew. Reproduced (PC, window, `race drive nopad cmd=Toggle_AI_Control@12 shotevery=2`, Brianza_JR): as soon as the AI drives, the eye goes down and turns (the steering wheel fills the bottom of the picture, mirrors out of the field). Cause: the driver's head is simulated only in the full model, frozen under the AI; the port measured this head, left in the world where the switch had found it, against the car that drives: the offsets ran up to their bounds (`HeadPhysics`), the cockpit's eye and the reflection of the moving mirror with them.

**What the game does** [H]: the fields Δp and ϑ of the graphics object, which the cockpit camera reads (`sub_58E2B0`), are written only for a vehicle of type 0 (`sub_5A6500`, case 0: `sub_57EB20`, `sub_5927C0`); under the AI (type 1) they keep their last values. The steering wheel follows the AI's command, the vibrations the car's speed (unchanged in the port).

**In the port** (`physics_ai_control.c`): `phys_player_to_ai` keeps the head offsets of the last frame of type 0; `phys_head_offset` gives them back as long as the car is the AI copy (cockpit camera and `Moving Rearview`); on the way back, the head of the full model, too far from the car, is set back onto it (`head_step`, as before).

**Checked** (same tests, before and after): under the AI, the cockpit view keeps its eye (steering wheel, dials and mirrors in their place, as when driving oneself); before, the eye dived towards the steering wheel.

### Toggle AI Control: the player's car handed to the AI (the game's rule) (16 November 2026, `spec_controle_ia.md`)

**The command** (`Control - Toggle AI Control`, the game's I key on PC, no key by default on the Vita, the user's choice; `race_control.c` `toggle_ai`, at its place in `car_commands`):
- a press with nothing pending sets the deadline: **at once** towards the AI (at the next step), **after `Driver Hotswap Delay`** (PLR `[ DRIVER ]`, 3.0 s by default, 0 to 10,000) towards the player; a press during the wait does nothing (no cancelling);
- during the wait, at each step: the messages that **contain** "AI Control:" or "Player Control:" are removed, then the countdown is put up again (`"%s %d %s"`: "Player Control: 3 seconds", "… 1 second", "… 0 second", n = integer part of deadline + 0.5 − clock), level 3; beyond the deadline, the switch, then "Vehicle is now controlled by AI" when the AI has the car (nothing on the way back);
- allowed in all the sessions, in the garage, in the lane, in formation, under caution, after the chequered flag; never read in instant replay nor while playing a replay; `No AI Control` does not touch it.

**Two models of the car** (`physics_ai_control.c`, `phys_player_to_ai` / `phys_player_from_ai`): the full model (the multibody at 1/360 s) and the vehicle's 40 Hz object, which the full step keeps up to date (pose, speeds, rotation of the wheels, gear, revs, fuel: `sub_593310`, spec §10.1). While the AI drives:
- the live car is the object: an AI copy of the player's car (definition 0, `ai_body`), prepared at the first switch of the session as the game prepares the object (the vehicle's AI suspension, tyres fitted for the AI tyre, AI brakes at air temperature, launch revs of the full model without a draw, no AI failure timer, **without** the force `AI Driver Strength` or `AI Power Calibration`), then **kept** from one switch to the next (its wear, Θ, its mechanical state);
- the full model waits, **frozen** (`g_mb` is not advanced: its car is not live).

**Towards the AI** (`sub_59F670` then `sub_47F710`): the object receives what the full step gives it (pose, speeds, rotation of the wheels, gear engaged, revs bounded to the AI torque table, fuel); its pose and its clock go back to the last AI pass (Δ = time since the last AI tick); wear W and drawn angle of each wheel copied; then the lap bit "AI", the reset of the force feedback (`ffb_reset`), the reinitialisation of the AI according to the phase of the session then where the car is (since 18 November 2026, "Toggle AI Control in the garage: the car waits for the green"; garage: exit at the green, waiting before; lane: to the stall if a service is under way, otherwise it drives through; track: racing, or on its cell before the start; line 8 set, offsets at 0, line lock t + 5 + 0.1·U{0..29}), and at the first tick the human → AI transition (offset = latitude of the car − line).

**Towards the player** (`sub_5780E0`): the full model comes back, set **moving** at the object's pose advanced by Δ: all the bodies of the multibody moved as one block then at the body's speed, **without rotation**; each wheel at the rolling speed; the gear by the rule f = min(0.85; 0.45 + 0.01·|v|) (the lowest gear whose revs stay below f × the limiter's revs, the highest if none, neutral at idle below idle), engaged without a duration; immediate starter; brake hold at 0; fuel, wear and angle of the wheels from the object; the AI's limiter kept without a message (in the lane towards the stall, at the stall or when leaving it, unless stopped less than 2 m from its place); during a service at the stall, the crew's work is done and the brakes held for the rest of its time, the fuel's flow going on (since 22 November 2026: "The player's car under the AI at its stop: the crew, the stop's information and the fuel's flow (the game's rule)"); the lap bit "player".

**The player's AI** (`ai.c`, bot `PL_ID`: the game's slot 0, handled after the safety car and before the field, by the same controller and the same AI physics):
- talent from the sheet of the player's name if there is one, otherwise the defaults (pace 1.0); neither errors, nor weaving, nor race form, nor a drawn preferred line, nor pit decisions other than the session being over, a team-mate waiting and the fuel rule (2 s after the line, its laps being the player's);
- its stops serve the **player's pit menu** (fuel, tyres, repair), with the AI's service time and jacks; they count in the results; after the stop, the menu advances as after the player's;
- consumption of the AI (`AI Fuel Mult`, `AIFuelMult` of the GDB) without the strength factor;
- formation and caution: the player's queue and rank (`g_fpl`) become its own (modes 17 / 24 / 25, 21 / 22);
- retirement (damage putting it out of use, empty tank): the car leaves the road, stops, is set in the garage, and the player is "Retired";
- `CrashRecovery` and `Vehicle Removal` of the AI (removed like an AI, whatever `No AI Control`).

**For the other cars**, the player's car under the AI is an AI: traffic (`gather_near`: its `Bot`, not the pack's "human" handling), slipstream on its line, its AI obstacle marks and not those of a slow human car, contact at the rate `AI to AI Collision Rate`, its wake in its own passes.

**While the AI drives**, `race.c` does not do the full step, the aids, the player's `CrashRecovery` and removal, the limiter, the player's ignition and starter (they would act on the frozen model, which the return overwrites), nor the player's procedures and penalties in the lane, the player's flags (blue, night, overtaking under caution) and the countdown of penalty laps. The rest of the session goes on (timing, laps, standings, cars, effects, sound).

**What the player sees**: the camera does not change; the car is drawn between two ticks like an AI; the drawn steering wheel follows the AI's command (the `Steering Wheel` option does not apply); the engine sound follows the AI's revs and throttle (the game reads it on the object); page 5 "Extra Info" (HUD and LCD) reads the full model, **frozen** (revs, water, oil, brakes), like the game; the force feedback has no steering force any more, only Mimic towards the AI's command.

**Results**: one control and aids word per lap (bit 0 the AI drove, bit 1 the player, then the highest level of each aid), updated once per second and at the switches, kept with the lap at the line; the file writes one `ControlAndAids startLap/endLap` per run of laps with the same word: `PlayerControl`, `AIControl`, `MixedControl` or `UnknownControl`, then `,TC=n`, `,ABS=n`, `,Stability=n`, `,AutoShift=n`, `,Steering=n`, `,Braking=n`, `,Clutch`, `,Invulnerable`, `,Opposite`, `,SpinRecovery`, `,AutoPit`, `,AutoLift`, `,AutoBlip` (before: a single `PlayerControl` element for the session, with the aids of the end).

**`No AI Control` = 0** (PLR, 1 in the supplied PLR): when the player's car finishes, the AI takes it at once and the track cameras show it (`sub_4BD950`); finished or disqualified, the black bars close in 0.5 s and the game goes back to the monitor 5 s later (`sub_4BCF20` → `sub_4BCE50`; `race_letterbox`, `race_auto_monitor`, read by `hud.c` and `main.c`). There the game changes only the car's type (no reinitialisation of its AI); the port's bot takes its state from where the car is, as with the command (deduced: the AI state of a car never driven by the AI is not established).

**`AI Controls Driver`** (PLR `[ DRIVER ]`, one bit per driver of the car, 2 by default) and `Starting Driver`: if the bit of the starting driver is set, the AI drives the car as soon as it is prepared, on getting into the car (`sub_480D90`; only the type changes: neither message nor force feedback); on its cell before the start of a race, it waits for the green (state 0), the throttle blips at the lights included.

**Replay**: the car is recorded as always (pose, wheels, revs, gear, throttle and brake of the AI, steering wheel of the AI); the instant replay does not read the command and gives the car back in the state it was in.

**End**: a new session, the return to the monitor, Restart: the car goes back to the full model without a transfer before being set down again (`sub_4BD440`, `sub_480D90`); the object is made again at the next first switch.

**Test word**: `cmd=Toggle_AI_Control@T` (the word `cmd=` of batch 0); the journal has an `aitoggle:` line at each switch (speed, gear, revs, limiter, remaining service, move of the pose) and one per second while the AI drives (state of the bot, line, latitude, offset, gear, revs, pedals, pits).

**Tests** (PC, `--Headless`, Brianza_JR, sound at 2 %, race folder of its own):
- reference race without the switch (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`, and the same without `walldrive` with `laps=3`): **identical to the byte** to `rfpc` main (`tools/simlog_diff.py`, 1,190 and 1,490 lines); harness `sim.exe wall` and the 32 outputs of `refs.sh` identical to `refs_base`; AI passes of the threads (step E, `tools/simscan.py query phys_ai_ahead`) unchanged;
- `cmd=Toggle_AI_Control@20,Toggle_AI_Control@200`: "Vehicle is now controlled by AI" at 20.03 s; the car leaves its cell, goes through its gears (1 → 5), holds line 8, does its laps (laps 1 and 2 counted at 91.6 and 154.1 s); at the second press "Player Control: 3 seconds" (200.03), "2 seconds" (200.53), "1 second" (201.53), "0 second" (202.53), the hand-over at 203.01 s at 41.7 m/s in 5th at 6,454 rpm, pose moved by 1 mm, then the full model drives, straight and steady;
- 12 laps: the AI comes in through the fuel rule on lap 3 (2.7 L), stops at its stall, is served according to the player's menu (34.9 L), sets off again; given back during its service: 4.1 s of service remaining, brakes held, a single stop in the results;
- rolling formation (`form2`) and standing start after a formation (`form1`) under the AI: queue and parity line (17), cell found again and stop on it (25 → 0), start at the green; caution (`yellow`): queue (21, line 9), pits under caution through the fuel rule (14), back to racing at the green;
- `No AI Control` = 0: at the chequered flag the AI takes the car back, track camera (`TRACKING001`), return to the monitor 5 s later; `AI Controls Driver` = 1: the AI waits on the cell, engine started, throttle blips at the lights, sets off at the green;
- results (`results.c`, unit test): laps 1 `PlayerControl`, 2–3 `PlayerControl,TC=1`, 4 `MixedControl,TC=1`, 5–6 `AIControl`, 7 `UnknownControl`; the field's AI keeps a single `AIControl`.

**What stays outside this command** (`spec_controle_ia.md` §2.6, readers of `No AI Control` that are not takeovers): the lap quota messages in qualifying ("Enter Pits To Avoid Exceeding Lap Allowance", `sub_46A5C0`), the laps capped at the quota in the standings line (`sub_4E3400`), the monitor's gizmo (`sub_4D8370`), the interface action at the start of a service (`pfnAPC` 0x12 / 0x13, meaning not established), the after-race sequence that shows the leader (`sub_51BF50`); the jump of the rolling formation (`[TELEPORT]`, fixed 3.0 s, `spec_formation.md` §3.8), which the port does not have, will call the same switch. The press at the monitor (uncertainty 13): the port reads the car's commands only in the car, like all the others.

### Toggle AI Control in the garage: the car waits for the green (the game's rule) (18 November 2026, `spec_controle_ia` §13, `spec_stands` §9, `spec_seances` §16, `spec_penalites` §13)

**The defect** (seen by the user): in the real game, the car handed to the AI in the garage does not leave it until the lights turn green; in the port it left at once. Reproduced (PC, `--Headless`, Brianza_JR, sound at 2 %, `drive log nopad steps=1 cmd=Toggle_AI_Control@5`, practice 1 of a weekend, green of the session at 30 s): the AI takes the car at 5.03 s, leaves the garage (lane state `st=2`), crosses the exit line at 15.3 s under the red light, and drives alone before the session opens. The same thing during the reconnaissance (`race recon`, exit red until 30 s): exit at 5 s, exit line at 17 s at red, reconnaissance laps, then, at the start procedure, the car badly taken back (the AI lost when the field is placed, the AI's copy kept as the player's car).

**What the game does** (copy `p2_3`) [H]:
- the reset of the command (`sub_47F710` → `sub_42D560(-1)`) first takes the state from the **phase of the session** (`sub_427E40`): 0 before the start, at the presentation and at the lights (phases 0, 2, 4); formation 17 / 25 in phases 1 and 3 (nothing with a standing start: the state stays); 6 at the green and at the chequered flag (5, 7, 8); 21 under caution (6). In its garage, the car goes to garage exit (11) **only if this state is 6**, in the lane to 9 only if it is 6;
- state 0 is held by `sub_430FC0` (brake 1, throttle 0, steering 0, the AI's physics runs); neither the exit light nor the exit permission is read; at the **change of phase to the green**, outside a race, the player's car does its reset again (6, so 11: it leaves), an AI of the field goes to 13 (permission every 4 s); in a race it goes to 6 where it waits; in formation, a waiting car takes the formation's mode (20 then 17 / 24);
- outside a race the exit light turns green at the same change of phase: the car leaves with the light;
- each change to phase 0, 2, 3, 4 places **all** the cars and redoes their AI (`sub_464AE0` → `sub_47FA60` → `sub_4304B0`: state 0) without changing their type: the player's car under the AI stays with the AI, set on its cell at the procedure;
- the takeovers without a reset (`sub_59F670` alone: `AI Controls Driver` on getting in, the finish and the end of the standings with `No AI Control` = 0, `sub_51BF50`) turn state 0 of the placement into the race's 6 where the car is (`sub_427C00`): with `AI Controls Driver` outside a race, the car leaves its garage at once, without the lane limit, even at red;
- the exit at red (`sub_560490`): the "in the pits" mark is set in the garage (`sub_55E180`); type 0 or 1; in a race status 3 (message and debit for type 0 only), outside a race the fine of 100 credits for type 0 only: the car under the AI is never fined.

**In the port**:
- `ai_player.c`: `phase_state` (`AiRace.phase`, `AiRace.form_type`, pushed by `race_session.c` `push_race_control`); `pl_reset` takes the state from the phase; state 0 of the player's car is `ST_GRID` wherever it is (garage, lane, track), on its physics, brake on; at the green outside a race, a new reset (`g_pl_phase`, line `reloc: … player why=green-reset`); in formation, the formation's mode; `pl_type_ai` for the takeovers without a reset; `ai_player_to_slot`, `ai_form_teleport` (the player's car under the AI set down with the AIs at the lights, the blocking watch of each car started afresh); `ai_player_session` puts back state 0 at each placement; `pit_out_line` no longer judges the player's car.
- `race.c`: the start procedure keeps the AI on the car (given back, set down, taken back without a message, waiting on its cell); `AI Controls Driver` taken on getting in, before the procedure; the exit at red under the AI in a race disqualifies without a message (`timing`); the `aitoggle: bot` line carries `phase=`, `exit=` (exit light) and `status=`.

**Checked** (PC, `--Headless`, Brianza_JR, sound at 2 %, copy of `runsmoke`, rfpc d3869e8 with the submodule on the branch; before: the exe of d09167f):
- practice before the green (`cmd=Toggle_AI_Control@5`): before, exit at 5 s, exit line at 15.3 s at red; after, `st=0`, brake 1, in the garage from 5.03 to 30.02 s (`phase=0 exit=red`), `green-reset (out of its garage)` at 30.02 s, leaves the garage at the green (`phase=5 exit=green`), exit line at 44 s; no fine or disqualification;
- practice after the green (`@40`), test day (`testday @5`): leaves at once, green light, identical to before;
- reconnaissance (`race recon @5` and `@40`): the car waits in the garage during the whole reconnaissance (exit red, open from 30 to 60 s, closed again), then "placed for the start, still the AI's" at 90 s, on its cell, engine running, throttle blips at the lights, start at the green at 100 s, race;
- start (`race @3`, on its cell): waiting, throttle blips, start at the green (as before); formation (`form2 @3`, `form1 @3`, `form2 @20`): before, the car stayed on its cell during the whole formation; after, it does the formation, stops on its cell (standing start), sets off at the green;
- `AI Controls Driver` = 1: in a race, set on its cell, waiting, start at the green; outside a race, it leaves its garage on getting in (state 6, the game's rule above);
- `No AI Control` = 0: at the chequered flag the AI takes the car back, return to the monitor 5 s later (as before);
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`) identical to the byte to `log_ref_current.txt`, `workers=0` and `workers=2` identical; `race @20,@200` and `yellow laps=6 @20` identical to before; harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, 32 outputs identical to `refs_base`; `simscan`: `walk_item` reaches the same 28 reads, no write; VPK without a warning.

**What the player sees change**: the car handed to the AI in its garage before the start of a session stays there (engine idling, brake on) and leaves at the green, with the exit light; during the reconnaissance it no longer leaves, then the AI keeps it at the start, on its cell; the AI does the formation instead of staying on its cell; with `AI Controls Driver` outside a race, the car leaves its garage at once without a speed limit in the lane.

**Settled since** (21 November 2026): the states 17 / 25 of phase 1, "The formation's states in the reconnaissance and the grid slot's branch". **Replaced on 22 November 2026** ("AI: the end of a session outside a race holds no car in its garage (the game's rule)": the field's cars wait for their first tick of the green, the exit light is read in a race only, the session of a car ends by its scoring status). Before that, **still approximated** [M]: after the end of a session outside a race, the port held its AIs in the garage through the exit light and ended an AI's session at its first stop; read in the exe, nothing holds an AI in 13 that still has stints (`sub_488900` only does phase 8 and the red light; `sub_55D530` gives it permission every 18 s, without looking at the light; `spec_stands` §9): AIs would still go out after the end of practice. **Seen in the real game by the user (18 November 2026): they stay in the garage.** The port's hold gives what the user saw, through the exit light, which is the port's means, not the game's rule (no AI function reads that light); the game's guard is still not found (read again on 21 November 2026: `spec_stands` §12; the test asked of the real game: §12.3). Nothing changed in the port.

### The formation's states in the reconnaissance and the grid slot's branch (states 17 and 25, the game's rule) (21 November 2026, `spec_formation` §9, `spec_formation_stop` §9, `spec_controle_ia` §13)

The item left by "Toggle AI Control in the garage: the car waits for the green": the states 17 and 25 of phase 1 (the
reconnaissance of a race with a rolling start or a formation), which the port did not have. The same reading settles
three points of the formation (phase 3).

**What the game does** (copy `p2_3`) [H]:
- **Who.** In phase 1 the field stays in its garages (state 0); the only car whose AI is reset then is the player's car
  handed to the AI (Toggle AI Control). Its reset takes the state from the phase (`sub_427E40`): **17** for a rolling
  start, **25 with its grid slot aimed at** for a formation then standing start, nothing for a standing start. The same
  in phase 3: a car handed over during the formation goes to 17 or 25 at once (24 comes only from the waiting state).
  The reset by the command leaves the file law's output as the last placement set it (99,999.9, no boost).
- **The files** are those of the race's loading (`sub_486800`, called only by `sub_489470`): every car by its grid
  place, the cars in their garages included, each following the one before it. Nothing keeps them up before the
  formation (`sub_48B200` calls the upkeep `sub_486690` in phase 3 only). The safety car is inactive.
- **The file law** (`sub_423C40`): the head of a file aims at 2·Vf (its cap at Vf before a standing start holds only in
  phase 3), slowed down where its row partner's place is behind it; a follower reads the car before it in its file,
  parked in its garage (speed 0, the cumulative gap on the main loop, the 3D distance off it): at the 5 m/s floor
  wherever that car's place is behind it along the lap.
- **In 17 and 25**: the parity line set directly, no lateral offset, A = the file law; out of the garage on the pit
  branch, without the straight exit and without the lane's limit (line speed 500).
- **The grid slot** (`0x57BC`, `sub_41B270`): the last waypoint of the AIW's branch grid number + `pitlanes`, a branch
  of one point on the slot (Barcelona_GP: branches 2 to 25 for its 24 slots, each point on its `[GRID]` position), hung
  from a point of the main loop. The car's wanted branch (`0x5904`) becomes that branch: the car's waypoint step and its
  braking walk take it from the main point before the slot (`sub_4215B0`); the walk has no low-speed threshold and a 0
  limit there; the approach that sets the car on its slot needs, besides, the record's byte "first intermediate
  crossed in phase 3" (`0x3DD9`) and phase 3. The slot stays aimed until the approach ends or the car is placed. An AIW
  without the slots' branches (Brianza_JR: branches 0 and 1) gives no slot at all.
- **The pit exit's line** (event 5, `sub_4292C0`): 17 and 20 stay; any other state of a car that drives, 24 and 25
  included, becomes the free race's 6 with a forced request of the line 9 or 7, its slot still aimed.

**In the port** (`ai.c`, `race.c`, `track.c`):
- `race_session.c` `start_session`: `ai_files_load` for a race with a formation or a rolling start (`formation_vf`, shared with
  `procedure_go`); `ai_formation.c` `files_make` (the files, shared with `ai_form_begin`), `Bot.gnum` (the grid place of a car in
  its garage), the parked cars' places along the files taken once, `g_files_load`, `law_ok` (no upkeep before the
  formation), `pl_sync` (the player's file data from the loading on; no more putting a car of the formation's phase back
  into 24 or 17);
- `pl_reset`: 17, or 25 with the slot aimed, in phases 1 and 3; `pl_bot_make`, `ai_player_session`,
  `ai_player_to_slot`: the player's car's slot waypoint, the placement's 99,999.9 and no slot;
- `slot_wp_of`, `slot_into`, `track_pitlanes`: the slot's one-point branch, taken by `advance`, `follow_next` and the
  walk (`walk_follow_next`, `WalkIn.slot_on` and `slot_stub`: the aimed slot, not the state 25); `slot_approach` (the
  aimed slot, `sec1`, phase 3); `sec1` set only in a race's phase 3, the player's from its own timing (`player_line`,
  `g_fpl.sec1`); `pit_out_line` (24 and 25 to 6, for the track's states too);
- the test word `recon=S` (the pit exit open S s and closed S s; `recon` alone 30 and 30); the `aitoggle: bot` line gives
  `fl=` (the files of the loading), `fol=`, `fx=`, `pe=` and `pp=` (the row partner and its lap distance), `slot=`
  (aimed / waypoint), `sec1=`, `fo=` (the file law's output).

**Kept** [M]: on an AIW without the slots' branches (Brianza_JR) the port keeps its stand-in, the main loop's point
nearest the slot, aimed as before (the game aims at none there; the test below decides). *Replaced on 23 November 2026*
by the port's choice `~AI Parks On Its Grid Slot` after the real game's recording 042 ("Formation before a standing
start on an AIW without the slots' branches: the real game and the port's choice"). A car handed over on its slot
during the formation there stays near the slot until a car behind it moves it (90 s on the grid of Brianza_JR, the
lights 74 s later than before). The row partner's AI lap distance (`0x5974`) is read as the port's lap distance at the
car's place, as in the formation.

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke`, 9 AIs; base: rfpc edeef9a with rfvita 80b32ca, built
alongside; the base knows only `recon`, 30 and 30 s):
- **Brianza_JR, rolling, reconnaissance** (`recon=120 form2 cmd=Toggle_AI_Control@40`, the player following ai3):
  before, state 6 from the garage, 34.7 m/s down the lane, racing laps on the line 8 under the reconnaissance; after,
  state 17 on its parity line 9: out of the garage at the floor (4.8 m/s, the car before it parked near), up to 37 m/s
  down the lane as the distance to that car grows, then 4.6 to 4.8 m/s on the track to the end of the reconnaissance;
  placed on its slot at 270 s, formation, race.
- **Brianza_JR, formation, reconnaissance** (`recon=120 form1`): state 25 out of the garage at the floor, 6 from the
  pit exit's line (66 s), a lap at race pace, stopped at its stand-in slot point at 131 s (7 m off the slot, on its line)
  and there until placed at 270 s.
- **Jacksonville500, rolling from the lane, reconnaissance** (`recon=60`): state 17, a lap at 2·Vf (55.5 m/s: the place
  of the car before it ahead along the lap), then the floor past the line; formation and race, the car at the flag.
- **Barcelona_GP** (slots' branches): `form1`, the field takes its slots' points; the lights at the same frame as
  before, every car at the flag; handed over on its slot at 3 s (`form1 cmd=Toggle_AI_Control@3`): before 24, after 25
  at once, its lap at the file law, into its slot's point, the approach, on its slot at 190 s, race, at the flag.
- **Formation before a standing start on ovals and Montreal_GP** (`form1`, Jacksonville500, Orchard_Lake_Oval,
  Montreal_GP): the lights at the same frame as before (Jacksonville500 11 lines later), every car at the flag
  (Jacksonville500 before: one retirement).
- **Unchanged** (the AI journal identical to the byte): Brianza_JR standing, `form1`, `form2`, `form2 yellow`;
  Jacksonville500 and Orchard_Lake_Oval rolling (3 laps), Jacksonville500 `yellow` (8 laps); a car handed over in
  practice and at a standing start; races with a reconnaissance and no handover: only the parked cars' file fields of
  the journal (`fo`, `fx`, `sp`) during the reconnaissance.
- **Smoke** (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): `simlog` identical to
  `log_ref_current.txt`, `workers=0` and `workers=2` identical to the byte.
- **Harness**: float `highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`,
  32 outputs identical to `refs_base`; PC `… final x -222.87 (wall -253.0)`, 32 identical to `refs_pc`.
- **`simscan`**: `walk_item` the same 31 reads, no write (one more function, `slot_into`); `phys_ai_ahead` and
  `ai_call_passes` unchanged. **Cost**: steps 0.233 → 0.234 ms a frame. **Builds**: VPK and PC without a warning,
  `tools/check_build.py` passes.

**What the player sees change**:
- the car handed to the AI during the reconnaissance of a rolling or formation race drives the formation's state from
  its garage: on its grid side's line, at the file law (a follower crawls at about 17 km/h, the pole and the second at
  twice the formation speed); before a standing start it races from the pit exit's line and stops on its slot;
- handed over during a formation before a standing start, the car drives its lap and stops on its slot;
- on the tracks whose AIW gives each grid slot its point (the supplied tracks but Brianza_JR), the cars of a formation
  go onto their slot through that point.

**The test to ask of the real game** (telemetry plugin, the car handed over with I): a quick race with
`Reconnaissance`, once the pit exit is open, hand the car over in its garage, with `Formation Lap` 2 (rolling) from a
grid place other than the first two, then from the pole, and with `Formation Lap` 1; at Brianza_JR with `Formation
Lap` 1, whether the AIs stop on their slots at the end of the formation lap and the lights come (`spec_formation`
§9.6; seen on 23 November 2026: they do not, next section).

### Formation before a standing start on an AIW without the slots' branches: the real game and the port's choice (23 November 2026, `spec_formation` §9.7)

**Seen in the real game** (recording 042: SRGrandPrix05 at Brianza_JR, `Formation Lap` 1, 9 AIs, the player's car
handed to the AI from the grid walk; the telemetry plugin's scoring stream): the formation starts at 4.0 s; the ten
cars drive lap after lap at Vf (the GDB's `FormationSpeedKPH` 100: 27.4 to 28.9 m/s), none slows down for its slot;
at 199.64 s, in their third lap, all ten are set on their slots at rest (the player's car jumps 236 m), and the green
comes 9.8 s later. The user: "the AIs never stop on their slots to start the race and all stay stuck in the formation
lap".

**Read in the exe** (copy `p2_crew`): in a formation before a standing start the steward schedules the lights
(`sub_4844A0`) only when the field is lined up (`sub_484270`: all, or at most a quarter still for 10 s) or at Space
(the steward's byte +228, set at the key 0x39 in `sub_48B200` only); nothing counts the formation's length. The cars
of 042 drove at 27.7 m/s: the formation was ended by Space, 195.6 s after it began (to be confirmed by the user). On an
AIW without the slots' branches no car aims at its slot (`sub_41B270`, `0x57BC` = 0): no zero limit, no approach.

**The port's choice `~AI Parks On Its Grid Slot`** (`port.h`, 1 on the PC and the Vita: the user's decision, "the
formation lap, then everyone parks on his slot; once everyone is ready, the start begins"): a slot without its branch
is aimed at as if the AIW had it: the slot's point is the slot (`track_grid`, as the starting grid), hung from the main
loop's point before it (`ai_formation.c` `slot_wp_of`: the point whose segment to its next holds the slot, `Bot.slot_pos`). A car
passing that point with its slot aimed at goes into the branch (`advance`, `Bot.slot_in`): its braking walk ends with
a step to the slot, the straight distance at the factor 0.25 of a step off the line, limit 0 (`plan_walk`,
`WalkIn.slot_in`, `slot_pos`), and the game's approach sets it there (`slot_approach`: the slot's latitude in the last
40 m, 0.8 x the distance in the last 10 m, the stop under 0.5 m). A car that gets its slot past that point (at the
line, or handed to the AI on its slot) sees it at its next pass. The lights follow the game's rule; the human player
parks himself. At 0, the game's rule: `slot_wp_of` gives no slot, the line's event and `pl_reset` aim at none, the
field drives on until Space. A slot with its branch is the game's whatever the value. Replaced: the port's stand-in
(the main loop's point nearest the slot, its zero limit there), which held the player's car handed to the AI on its
slot still once past that point. The journal has a line `slot:` for each car set on its slot (how far short, aside,
the heading's gap) and `formation:` when the lights come (how many AI cars not lined up, Space); the test word
`skipform=S` presses Space S s into the formation.

**Checked** (PC, `--Headless`, sound at 2 %, copies of the smoke's `UserData` with `QUICK Formation Lap="1"`, the
words `race drive log rfm=SRGrandPrix05.rfm veh=Diponio_25.veh opponents=9 steps=1 nopad`, Brianza_JR; before: rfpc
76fd456 with rfvita 90c8954 built alongside):
- **the player's car handed to the AI at 5 s** (`cmd=Toggle_AI_Control@5`, in the formation): before, the field parked
  on the stand-in at 110 to 112 s, 0.37 to 0.49 m short of the slots, but the player's car stood still from 6 s, 4 m past
  its slot (its stand-in point behind it), until 108 s, drove a lap and parked at 190 s: lights at 191 s, green 199 s;
  at 1, the ten cars park between 103.4 and 105.1 s, 0.37 to 0.48 m short, within 0.02 m aside, heading within 0.7
  degrees: lights at 105.16 s (101.1 s into the formation, every AI lined up), green 114 s; handed over at 2 s (the
  grid walk), the same within 0.1 s (before: lights at 191 s);
- **at 0** (`~AI Parks On Its Grid Slot="0"` in `rfvita_options.ini`): no car slows down for its slot, the ten drive at
  27.6 to 28.3 m/s lap after lap (the pole crosses the line at 102.8 and 196.3 s against the real game's 101.0 and
  194.0), no lights in 250 s; with `skipform=195.6` (Space when the user pressed it in 042): the lights at 199.63 s, all
  ten set on their slots from 89 to 128 m away, green 209.3 s (042: 199.64 and 209.4 s);
- **the human player** (`nopad`: the car left on its slot, 10th): before and at 1 the same, the AIs of its column push
  it 29 m forward on their way to their slots (the game's rule: no avoidance in the states 24 and 25,
  `spec_formation_stop` §2), ai8 stops 3.9 m behind its slot, the lights at 125.5 s by the quarter's rule, both set on
  their slots; at 0 no lights;
- **Barcelona_GP** (every slot has its branch), `cmd=Toggle_AI_Control@5`: the AI journal (`ai`, `aitoggle`, `reloc`,
  lights lines) identical to the byte to before at 1 and at 0;
- the reconnaissance (`recon=120 cmd=Toggle_AI_Control@40`): before, the player's car stopped 7 m off its slot at 127 s
  and stood there to the end; at 1 it slows down to its slot (9 to 12 m/s) and drives on; at 0 it races its laps; set
  on its slot at 270 s in every case;
- **smoke** (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`: a standing start
  without formation): `workers=0` and `workers=2` identical to the byte, and identical to the byte to
  `smoke_pc_e05bcde_w0.txt` (the base's);
- **harness**: float `highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`,
  PC `… 0.186 m … final x -222.40 (wall -252.6)`, the 32 + 32 outputs identical to the base's (`ai.c` is not in it);
- **`simscan`**: `walk_item`, `phys_ai_ahead` and `ai_call_passes` reach the same reads (28, 14 and 13), no write;
- **cost**: the smoke's `prof: … ai 0.13 (ctrl 0.08: plan 0.02 …)` before (the base and `smoke_pc_e05bcde_w0.txt`)
  and after; Barcelona_GP 0.11 both;
- **builds**: PC and VPK without a warning; `tools/check_build.py` passes.

**What the player sees change**: at Brianza_JR (and any track whose AIW lacks the slots' branches), with a formation
before a standing start, the AI cars, and the player's car handed to the AI, drive the formation lap, come back onto
their slots and stop on them, straight; the lights come as soon as everyone is lined up (the player too, who parks
himself). With the key at 0, the real game's formation: the field drives on until Space.

**The way down to the slot: the port's speed profile** (23 November 2026, evening; `~AI Grid Park Deceleration`). The
user, on the first version: "make the cars slow down progressively and park gently, it must be more realistic, it is far
too brutal". Measured on it (below): each car held Vf until 49 to 61 m short of its slot, then the walk's hop braked it
at the AI's full rate (8.0 to 9.3 m/s² for 3 s), and the game's approach (0.8 × the distance in the last 10 m) could
not bring it down from 8 to 11 m/s: the car was set on its slot, 0.4 m short, at 5.3 to 7.5 m/s, stopped in one tick.
No rule of the game parks a car on a slot without its branch, so the way down is the port's own, with the port's values:
- each car follows one speed profile of its distance to a stop point 0.25 m short of its slot (along the lap; within
  10 m of the slot along the slot's heading), a ceiling A with the file law (`ai_formation.c` `park_speed`, `slot_approach`, which
  returns 2 for it): from Vf down to 2 m/s at `~AI Grid Park Deceleration` (2 m/s²), 6 m at 2 m/s, then a stop at
  1 m/s² (2 m); within the approach's 0.5 m the ceiling is 0 and the car is set on its slot (the game's state 1) once
  under 0.1 m/s; the game's approach keeps its latitude (the slot's within 40 m), not its speed law;
- the profile is read 0.5 s ahead of the car (its distance less 0.5 × its speed): ceiling A's pass brakes in proportion
  to the excess over half a second of the car's braking (`pedal_pass`, its band `a4`), so a car following a falling
  ceiling runs about a × 0.5 s above it; read that far ahead, it is on the profile and stops where the profile does;
- such a car counts as lined up for the lights once set on its slot (`slot_aligned`; the player's car under the AI in
  `ai_form_alignment`), not as soon as it is under 1 m/s within 2 m: the lights' placing would stop it at once, still
  rolling, or move it the last metre;
- the files keep their gaps: a car closer to the car before it in its file than the grid's spacing (the formation runs
  at about 7.3 m, the grid's spacing in a file is 14.7 m at Brianza_JR) is nearer its own slot than that car is to its
  own, so its ceiling is lower: the gap only opens, to the grid's spacing; a car farther back than the spacing closes
  in to it, never under.

Why these values: 2 m/s² (about 0.2 g) is what a single-seater loses lifting off at the formation's 100 km/h (drag and
engine braking, 2 to 3 m/s²) and a light touch of the brake for a heavier car, under a road car's comfortable braking
(about 3 m/s²) and a quarter of the AI's braking before; from 27.7 m/s it takes 190 m and 13 s. 2 m/s (7.2 km/h) is the
walking pace a driver finds his marks at, for 6 m (a car's length and a half); 1 m/s² is a gentle stop (2 m in 2 s);
0.25 m is the middle of the game's 0.5 m. Only the deceleration is a key (its feel); the others are named constants of
`ai.c`. At `~AI Grid Park Deceleration` 0 the first version above, exactly (the AI journal identical to the byte); at
`~AI Parks On Its Grid Slot` 0, or on a slot with its branch, the profile never applies.

Measured (PC, `--Headless`, sound at 2 %, a copy of the smoke's `UserData` with `QUICK Formation Lap="1"`, the words
`race drive log track=Brianza_JR rfm=SRGrandPrix05.rfm veh=Diponio_25.veh opponents=9 steps=1 nopad
cmd=Toggle_AI_Control@5`, the ten cars by a local trace of each AI tick; before: the same rfvita without the profile):

| | Before | After |
|---|---|---|
| Where the slowdown starts (under 97 % of Vf) | 49 to 61 m short of the slot, from Vf (27.7 m/s) | 199 m short of the slot for every car (the pole 202 m before the line, the 10th 267 m) |
| Deceleration | 8.0 to 9.3 m/s² over 0.2 s (8.9 over 1 s): the AI's full braking | 1.8 to 1.9 m/s² steady; 3.2 to 3.4 over 0.2 s at the shift down into first (2.5 over 1 s) |
| Speed at 200 / 100 / 50 / 20 / 10 / 5 / 1 m from the slot (m/s) | 27.7 / 27.7 / 23.7 to 27.3 / 13.6 to 16.1 / 8.4 to 11.2 / 7.9 to 9.9 / 5.7 to 7.8 | 26.9 / 18.3 / 12.3 to 12.4 / 6.2 / 2.7 to 3.0 / 2.0 / 1.1 to 1.2 |
| Speed when set on the slot | 5.3 to 7.5 m/s, stopped in one tick | 0.09 to 0.10 m/s |
| Slowdown to stop | 3.1 to 4.2 s | 19.1 s |
| Line (the formation's start) to stop | 91.8 to 97.8 s | 102.3 to 107.9 s |
| On the slot | 0.32 to 0.47 m short, within 0.02 m aside, heading within 0.7 degrees | 0.34 to 0.35 m short, within 0.03 m aside, heading within 0.6 degrees |
| Gaps in a file | at least 6.4 m (the formation's), open as each car stops | at least the formation's (6.5 to 7.5 m), open to the grid's 14.4 to 14.7 m; the pole's 29.5 m to the third closes to 14.8 m |
| Contacts between cars | none | none |
| Lights, green | 105.16 s (all lined up), 115.04 s | 115.06 s (all set on their slots), 124.11 s |

Pictures of both (the player's car handed to the AI, its swingman camera) are kept out of the repository.

**Checked** (PC, as above; base rfpc 9488991 with rfvita 2b168fd, built alongside):
- `~AI Grid Park Deceleration="0"`: the AI journal (`ai`, `aitoggle`, `slot:`, `formation:` lines) and the trace
  identical to the byte to the base's; `~AI Parks On Its Grid Slot="0"`: identical to the base's at 0 (no lights in
  250 s); Barcelona_GP (every slot has its branch), `cmd=Toggle_AI_Control@5`: identical to the base's (lights at
  231.30 s);
- handed over at 2 s (the grid walk): the same within 0.01 s, the player's car on its slot 0.35 m short at 113.91 s;
- the human player left on his slot (`nopad`, no handover; slot 10, in the way of the inside file): as before, the cars
  of that file meet his car and push it forward (no avoidance in the states 24 and 25, the game's rule,
  `spec_formation_stop` §2). Before, ai8 hit it at 4.5 m/s, pushed it 29 m and stopped 4.3 m short of its slot, the
  lights at 125.16 s by the quarter's rule; after, ai8 hit it at 9.7 m/s (its file law rising behind the car it
  follows), pushed it 18 m, went round it and was set 4.1 m aside its slot (put back on it by the 6 s rule), ai6 1.75 m
  aside and 30 degrees off, the lights at 142.46 s by the quarter's rule (roadmap, "A car standing in a file's way at
  the formation's end");
- the formation's run at `workers=0` and `workers=2`: each car's speed and place at every AI tick identical to the byte;
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`): `workers=0` and
  `workers=2` identical to the byte, and to the base's (`smoke_pc_ffb3e71_w0.txt`);
- harness: float `highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC
  `… 0.186 m … final x -222.40 (wall -252.6)`, the 32 + 32 outputs identical to the base's;
- `simscan`: `phys_ai_ahead`, `ai_call_passes` and `walk_item` reach the same functions and globals as before (18, 17
  and 31 reads; `walk_item` no write): the profile is the controller's, not the walk's (`WalkIn` unchanged);
- cost: the formation's run `prof: … ai 0.12 (ctrl 0.07 …)` before and after, the smoke's 0.13 both;
- builds: PC and VPK without a warning; `tools/check_build.py` passes; `tools/doc_refs.py` 0 broken.

**What the player sees change with the profile**: each car slows down from about 200 m short of its slot (the back of
the field first, 1.1 s before the front), no car closing on the one before it; each rolls its last metres at walking
pace and stops on its slot without a jolt; the lights come about 10 s later (at Brianza_JR, 115 s instead of 105 s).
While the AI drives the player's car down its last 20 m at walking pace, the game's "Not Lined Up Properly" stays on
for those seconds (the player's message, `spec_formation` §3.6.5: within 20 m of the slot and not lined up).

**Left**: the real game's test of `spec_formation` §9.7 (042 again without a key for 6 minutes: the formation should go
on for ever); the port's first formation lap from the grid is about 1.8 s longer than the real game's at 0.

### AI: end of a session outside a race and last stint (the game's rule) (18 November 2026, `spec_stands` §10, `spec_seances` §17, `spec_controle_ia` §14)

**Seen in the real game by the user**: at the end of a session outside a race, the AIs still on the track finish their lap, take the pit lane and go back to their garage; those in the garage stay there.

**The defect** (reproduced on PC, `--Headless`, Brianza_JR, practice 1 of 60 min, 12 AIs, `drive log track=Brianza_JR nopad opponents=12 steps=1`): no AI was ever on the track at the end. Each AI did its 3 or 4 planned outings, then a last outing with 4 L (3 laps of fuel), came in after a flying lap and stayed in the garage: all in the garage from 3,120 s, the last one in at 3,370 s, the end at 3,630 s.

**What the game does** (copy `p2_3`) [H]:
- **Fuel on arrival** (`sub_4278F0`): a stint j is not final when j + 1 ≤ N; the fuel then goes up to record j + 1 plus 1.5 laps. Record N keeps the session's lap limit (`sub_42B940`; 0x7FFFFFFF without a limit). The last planned stop of practice therefore fills the tank, and the last outing lasts until the fuel rule or the end. The first qualifying stop puts in the laps of the second outing. The port counted j + 1 < N.
- **Decision 2 s after each crossing of the line** (`sub_482790` → `sub_4292C0` event 1, `sub_4316E0`, `sub_4314E0`): out lap included. In phase 8, it is a pit request (`sub_4277C0`). Otherwise the fuel rule, then the record of the current stint, even the last one (the second qualifying outing comes in on lap L − 1), then status 1 or 3 (lap limit reached).
- **Stop outside a race** (`sub_560670`, `sub_422C60`, `sub_563220`, `sub_427AC0`, `sub_42C020` case 12, `sub_4292C0` event 6): each arrival has its service (tyres and repair of the menu, drawn delays; in practice the fuel is brought back to the target, in qualifying nothing is taken out). It lasts 0 s if the stint's record has flag 8 (planned outings). Otherwise (last outing, second qualifying outing, test day in learning, player's car under the AI), the service is done at the stall. Then the car is set in its garage (state 12, or 0 for a finished car, `sub_480D90`) and no longer comes out if its stints are done.
- **A finished car** (status 1 or 3) no longer scores a lap, except in qualifying (`sub_469EA0`).
- **Garage exit** (`sub_55D530`): first refused when a car of the lane's register comes within 55 m behind, faster than 2 m/s, without itself going to its garage. No draw is made then.
- **Race**: the car that takes the chequered flag asks for the pits 2 s later, does the rest of its lap at its pace (no rule slows down a finished car), stops 0 s at its stall and goes back to its garage. A car that crossed just before the leader's chequered flag asks too: served normally, it sets off again and comes in at the next crossing.

**In the port** (`ai_pits.c`):
- `relay_fuel` (j + 1 ≤ N);
- `cross`: decision armed at each crossing, no more lap, split time or results line for a finished car;
- `decide_pit`: phase 8 (instead of only the end outside a race), record of the current stint even the last one, status;
- `begin_stop` outside a race: service at each stop (`service_plan`, `service_time` and its draws), 0 s with flag 8, otherwise at the stall with the jacks;
- `serve_home`: service over, the car is set in the garage; line `reloc: … why=garage-service`;
- `garage_exit`: test of the lane (`lane_busy_behind`);
- `ai_player_give`: a service due in the garage is applied when giving the car back.

Test word `session=N` (`main.c`, without `race`): the race starts N sessions further on, like the Next Session button (1: qualifying with practices 2 to 4 cut).

**Checked** (PC, `--Headless`, Brianza_JR, sound at 2 %, copies of `runsmoke`, rfpc 0d04b1b with the submodule on the branch):
- practice 1 with 12 AIs: 12 AIs on the track at 3,600 s, final outings with 70 L;
- after the end (3,630 s), each AI crosses the line (lap + 1), asks for the pits 2 s later and does the rest of the lap at 66 to 68 m/s. It enters the lane at 22 m/s (the practice limit) and stops at its stall between 3,694 and 3,744 s. It is served there for 6 to 10 s (`garage-service`), then stays in the garage until the end of the test (3,999 s): no more laps, no message or fine;
- in the lane: two brushes without damage (contact recording +1, `mc=0`, `dx=0`), at 7 m/s, when a car turns in towards its stall next to a car served at the neighbouring stall (stalls 7.7 m apart): that is the game's approach (`spec_garage` §3.6; the game also ignores a car parked within √3 m of its stall, `spec_peloton` §4.1);
- over the whole session, 296 contact recordings near the stalls for 70 stops, against 199 for 58 before (about 4 per stop, already there before);
- qualifying (`session=1`, 12 laps): before, second outing with 4 L, back on lap 4; after, 14 L, back on lap 11 (L − 1), service at the stall (9 s), garage. An intermediate test without the reading of record N had left the AIs lapping until they ran dry (22 laps);
- player's car under the AI (`cmd=Toggle_AI_Control@3560`): out at the green, line after the end, lane, service of the player's menu at the stall (3,706 → 3,714 s), garage; before, set in the garage right at the finish;
- race of 3 laps with 12 AIs: journal of the AIs (lines `aiN`, `reloc`, `msg`) identical to the byte to the base; each finished car goes back to its garage through its stall (`garage-finished`), as before;
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`) identical to the byte to `log_ref_current.txt` (38dd85a), `workers=0` and `workers=2` identical;
- harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` and 32 outputs identical to `refs_base`;
- `simscan`: `walk_item`, `phys_ai_ahead` and `ai_call_passes` reach the same reads and writes (line numbers apart);
- VPK without a warning.

**What the player sees change**:
- at the end of practice and warm-up, AIs are on the track: they finish their lap, take the lane, stop a few seconds at their stall, then disappear into their garage;
- during practice, the last outing of each AI is long (a full tank), and each outing sets off with new tyres;
- in qualifying, the second outing goes up to lap L − 1;
- the player's car handed to the AI is served at its stall before going back to the garage;
- an AI no longer leaves its garage in front of a car coming down the lane.

**Remaining**: none here. Settled on 22 November 2026: nothing in the game holds a car in its garage after the end; the port no longer holds them by the exit light ("AI: the end of a session outside a race holds no car in its garage (the game's rule)", `spec_stands` §12.5). The lane entry before `XPITIN` is ported ("AI: lane entry, from the pit request to the XPITIN line (the game's rule)").

### AI: the end of a session outside a race holds no car in its garage (the game's rule) (22 November 2026, `spec_stands` §12.5, `spec_seances` §17)

**Corrected on 27 November 2026 by the real game** (`spec_stands` §12.8; the section "AI: the end of a session outside a
race like a race's end, the port's choice", its last part): a car that has not left its garage when the session ends
stays there; the port now holds it at both values of `~Session End Like A Race` (`ai_pits.c` `end_holds_garage`). What
follows is the reading of 22 November.

**Seen in the real game by the user** (22 November 2026): at the end of a practice, qualifying or warm-up the AI cars
finish their current lap, then come into the pits and drive into their garages, as after a race; once there, they stay.
No recording covers a session's end (the game's results files of `UserData\LOG\Results` all stop before it).

**What the port did**: it held the field's cars in their garages by the pit exit's light (red before the green and
after the end), which no AI function of the game reads, and it ended an AI's session at any stop after the end; the
exit permission of the last quarter had no draw between its 18 s exits.

**What the game does** (copy `p2_send`) [H]:
- the end time only sets the phase 8 and the exit light red (`sub_488900`, `sub_464AE0(8)` places nothing); no AI
  function reads the light, the chequered flag or the end time;
- a counted crossing at or after the end time (the lap out of the garage included) or at the lap limit finishes the car
  (status 1, `sub_46A5C0` → `sub_46A350`); 2 s after each crossing, the phase 8 asks for the pits (`sub_4316E0` →
  `sub_4277C0`, refused while the car is in the lane);
- at the end of the stop (0 s with the flag 8 of its relay, otherwise its service at the stall), a status not 0 puts the
  car in its garage in state 0 (`sub_4292C0` event 6 → `sub_480D90`); state 0 is left only at a change of the phase to
  the green (`sub_430FC0`, against the last phase seen, set to 0 when its AI is made), never in phase 8;
- a status 0 gives state 12, then 13: j > N → state 0; otherwise the exit permission (`sub_55D530`), which reads no
  phase, no end time and no light: past 75 % of the session (after the end too) an exit 18 s after the last one, and a
  1 in 40 draw at the tests between them;
- so a car on the track at the end finishes its lap, comes in, parks and stays; a car whose relays are used stays; a car
  in its 180 s wait with relays left at the end goes out once, finishes at its out lap's crossing and is back for good
  after one more lap; in qualifying a finished car is still scored and its stop ends in state 4 once L ≤ n + 2.

**In the port** (`ai.c`):
- `Bot.green_go`: a field's car outside a race leaves its garage's wait at its first tick of the phase 5 (reset with
  the session's plan, `plan_session`); the exit light is read only in a race (`ai_update`'s `pit_open`);
- `begin_stop` outside a race: the car's session ends with its scoring status not 0 (`bot_status`, the player's for
  its car) instead of "the session is over" (`AiRace.over`, removed);
- `garage_exit`: the 1 in 40 draw between the 18 s exits of the last quarter;
- test word `sesmins=N` (`main.c`, `race.c` `race_test_session_minutes`): the practices, the qualifying and the
  warm-up last N minutes (a session's end within a short run).

**Checked** (PC, `--Headless`, Brianza_JR, sound at 2 %, copies of `runsmoke`, `drive log nopad opponents=12 steps=1`;
before: the exe of `main` 7ce2b70 with the test word only):
- practice of 10 minutes (`sesmins=10`, end at 630 s): before, no exit after the end (the light), the cars that came in
  after it parked; after, the same before the green and to 487 s; from 487 s (the last quarter's draws) the field
  differs; the cars on the track at the end finish their lap, come in (0 s stops, `garage-stop`) and stay; eight cars
  with relays left go out between 673 and 865 s, do their out lap and one lap, come in and stay; nothing moves from
  988 s to the end of the test (1,580 s);
- practice 1 of 60 minutes: the AI journal (`ai`, `reloc` lines) identical to the byte to before (every AI done before
  the end, nothing out after it: the outings of one lap of the defect found that day, "AI: the launch holds the engine's
  speed (the game's rule)"; after it, the 12 cars are on the track at the end);
- qualifying of 10 minutes (`session=1 sesmins=10`): before, the cars on the track finish, are served at their stall and
  park; after, the same, and three cars in their wait at the end (ai4, ai1, ai8) go out at 634, 737 and 845 s, do two
  laps (the out lap and one lap, a finished car still scored), are served and park for good;
- the player's car under the AI (`cmd=Toggle_AI_Control@500` and `@700`): before the end, out, its lap finished after
  the end, its stop, its garage, the player's again at 710.7 s (status 1); handed in its garage after the end, it leaves
  (phase 8), finishes at its first crossing, comes in after one lap and is the player's again at 848.9 s; the same as
  before (710.0 and 849.3 s, the field's traffic apart);
- race of 3 laps with 12 AIs: the AI journal identical to the byte to before (finish, cool-down lap, garage).

**What the player sees change**: after the end of a short practice, qualifying or warm-up, the AI cars that were waiting
in their garages with outings left come out one by one, do one lap and go back to their garages for good; the cars on
the track at the end still finish their lap and park. In a practice of normal length nothing changes when every AI is
on its last outing at the end. In the last quarter of every session outside a race the AIs leave their garages a little
more often (the 1 in 40 draw between the 18 s exits).

**Left**: the real-game test of `spec_stands` §12.3 point 1 (a short practice, 12 AIs or more, the telemetry plugin's
scoring stream `rfvita_scor_<n>.csv` recording, 3 minutes past the end): does a car waiting in its garage at the end go
out for one lap? If it does not, a guard outside the functions read exists and the port's rule here must follow the
recording. Since 23 November 2026 this rule is the port's choice `~Session End Like A Race` at 0; at 1, the default,
no car goes out after the end (next section).

### AI: the end of a session outside a race like a race's end, the port's choice (23 November 2026, `spec_stands` §12.7)

**The user's decision** (23 November 2026): "at the end of a session we do as at the end of a race: the AIs finish
their last lap, then come into the pits and their garage". The game's rule (previous section, `spec_stands` §12.5) lets
a car waiting in its garage with relays left at the end go out once and do a lap, and a car that left its garage just
before the end does its out lap and one more lap.

**The port's choice `~Session End Like A Race`** (`port.h`, 1 on the PC and the Vita): outside a race, once the session
is over (phase 8), a field's car no longer leaves its garage (`ai_pits.c` `end_like_race`, `garage_exit`), and one in the
lane on its way out asks for the pits as soon as it joins the track (`advance`): it comes in at the end of the lap it
began, its out lap (nothing read brings a car on its way out back to its stall through the lane, and the game refuses a
pit request on the pit branch). A car on the track finishes its lap and comes in, as in the game. The player's car
handed to the AI keeps the game's rule (it goes out when handed over in its garage after the end: the player's
command). Races do not change. At 0, the game's rule exactly.

**Checked** (PC, `--Headless`, sound at 2 %, copies of the smoke's `UserData`, `drive log nopad opponents=12 steps=1
sesmins=10 rfm=OWChallenge06.rfm track=Brianza_JR`; before: rfpc 76fd456 with rfvita 90c8954 built alongside):
- **practice of 10 minutes** (the end at 630 s): the AI journal identical to before up to the first exit after the
  end; before, five cars leave their garages after the end (679, 722, 752, 804 and 824 s), do a lap and park, the last
  car moving until 943 s; after, none leaves, the eight cars on the track at the end finish their lap and park between
  636 and 720 s, the last car moving until 719 s;
- **qualifying** (`session=1`): before, four exits after the end (636 to 840 s), the last car moving until 959 s; after,
  none, the last until 726 s;
- **a car in the lane at the end** (`sesmins=8`, the end at 510 s; ai11 out of its garage at 496 s): before, out of the
  lane after the end, a full lap, its request at the next crossing, a second lap, parked at 615 s; after, its request
  as it leaves the lane, in at the end of its out lap, parked at 565 s;
- **at 0** (`~Session End Like A Race="0"` in `rfvita_options.ini`, `sesmins=8`): the AI journal (`ai`, `reloc`)
  identical to the byte to before;
- **the player's car under the AI** (`cmd=Toggle_AI_Control@700`, in its garage after the end): out, a lap, the
  player's again at 851.0 s (before 851.2 s, the field's traffic apart);
- smoke, harness, `simscan`, cost and builds: as in "Formation before a standing start on an AIW without the slots'
  branches: the real game and the port's choice" (the smoke is a race: unchanged; `end_like_race` runs on the steps'
  thread only, `simscan`'s parallel passes unchanged).

**What the player sees change**: after the end of a practice, a qualifying or a warm-up, no AI car comes out of its
garage any more: the cars on the track finish their lap, come in and park, and the pit lane is quiet within about a lap
and a half of the end (at Brianza_JR with 12 AIs: 1.5 minutes after the end, against 5 minutes before).

**Left**: the real-game test above (`spec_stands` §12.3 point 1), for the value 0. Done on 27 November 2026 (below).

**The real game's answer (27 November 2026, `spec_stands` §12.8)**: a car that has not left its garage when the
session ends cancels its outing and does not move (the user's check, a practice as short as the rules allow, 12 AIs and
more, 3 minutes past the end). The reading of the value 0 let such a car go out once; read again, the functions of the
exit (`sub_55D530`, `sub_42C020` cases 12 and 13, `sub_427C50`, `sub_4316E0`, `sub_42B5B0`, `sub_4277C0`) still read no
phase nor end time; the AI's tick (`sub_4318C0`, read in its disassembly) runs a garage's states only while the car has
a current waypoint (+0x5684), a test the earlier reading missed, but nothing found clears it at the end. The guard is
not located; the observation beats the reading. **In the port** (`ai_pits.c` `end_holds_garage`): outside a race, once the
session is over, a field's car that has not left its garage no longer goes out (`garage_exit`, `exit_push`), at either
value of the choice; `~Session End Like A Race` keeps only the car already out in the lane on its way out at the end
(at 1 it comes in at its first pit entry; at 0, the game's reading, its out lap and one more lap, which the check does
not cover). The player's car under the AI keeps the game's rule. **Checked** (PC, `--Headless`, sound at 2 %, the
smoke's frozen profile, `drive log nopad opponents=12 steps=1 sesmins=10 rfm=OWChallenge06.rfm track=Brianza_JR`, the
end at 630 s; before: `main` d108a57): at 0, before, five cars left their garages after the end (645, 692, 713, 741 and
836 s), the last car moving at 954 s; after, none, the last car at rest from 727 s, the AI journal (12,384 `ai` lines and
the relocations) identical to the value 1's; at 1, the journal identical to `main`'s. A race does not reach this code
(the smoke unchanged).

### AI: two cars of one stall (the game's queue, and the port's choice `~Shared Stall Waits A Lap`) (23 November 2026, `spec_stands` §17)

**Seen by the user** (23 November 2026): "my team-mate drove into me while I was in my pit stop". Two cars of one
`PitGroup` share their pit's stall (one `PitPos` / `PitOri` per pit, `sub_482E30`): the user's idea was a lap's delay
for a car whose stall-mate is in the pit lane.

**The game's rule** (`spec_stands` §17, read in `sub_4314E0`, `sub_42BFC0`, `sub_430E40`, `sub_429D50`,
`sub_430A90`, `sub_562FD0`, `sub_55D530`): at the decision 2 s past the line, a car walks the whole list of the
session's cars, the player's car included whoever drives it; each other car of its pit whose laps of fuel (by its own
estimate) are at most its own raises its fuel threshold by one lap, and one whose stop is asked and not yet in the
lane (the pit object's state 1, until the `XPITIN` line) makes it decide nothing at this crossing. That is all: a car
of the pit in the lane, served or standing at the stall delays nothing; the decision under a caution has no queue; the
approach and the arrival look at no other car, and the pack ignores a car within √3 m of its own stall, which for two
cars of a pit is the common stall. The game lets the second car drive into the first.

**The port before** (2b168fd): the queue over the AI's field alone (the player's car, human or handed to the AI, was
never looked at by its team-mates: the user's collision), held for a car in the lane too (states 1 and 2), `m` without
the cars in their garage, and every team-mate's laps of fuel counted with the deciding car's laps per litre.

**Ported** (`ai_pits.c` `decide_pit`, `stall_mate`, `bot_stop_state`; `race_session.c` `push_race_control` gives the human
player's stop state and fuel in `AiRace`): the game's queue exactly, whatever the choice below.

**The port's choice `~Shared Stall Waits A Lap`** (`port.h`, 1 on the PC and the Vita; 0 the game's rule alone):
- **a lap later** (`stall_wait_lap`): an AI car (the player's handed to the AI included) whose decision at the line or
  under a caution has just asked for its stop while another car of its pit (the player's included) has asked for its
  own, is in the lane for the stall, is served or waits there, stands on the stall (its place within its length of the
  mark) or is leaving it, asks nothing and decides again at the next crossing;
- **only if its fuel reaches that lap** by the game's own estimate: f ≥ 2 (f the laps of fuel 2 s past the line: a
  lap later it drives about two laps to its stall; f ≥ 2 is F k ≥ 2.2); otherwise it comes in;
- **not the stop that ends its session** (a race's flag taken, a session's lap limit): it parks; the game's AI serves
  no penalty (the port gives penalties to the player only); a stop for damage waits a lap like the others;
- **the wait in the lane** (`hold_for_stall`, `stall_taken_by`): a car going to its stall while another car of its
  pit is served or waits there, stands on it, is leaving it, or goes to it nearer to it (the nearer goes, the lower
  index at a tie: two cars entering the lane at the same step) holds on the lane's line where its approach would start
  moving toward the stall (1.34 K before the mark), at the lane file's law to a standstill (ceiling A the distance left,
  the brake 1 within 0.5 m), until the stall is free; its animated crew is called only then (`crew_track`), and the
  cars behind it in the lane's file stop behind it by the same law, without the 5 m/s floor (`pit_file`). It catches
  what the lap's delay cannot: a car too short of fuel for another lap, the human player's own stop asked after his
  team-mate's or a human sitting in his stall, the session's end (every car asks at once, phase 8), a retirement on a
  mechanical problem;
- **the same step**: two decisions at one step pass one after the other, the second seeing the first's request (the
  game's queue);
- journal: `stall: t=... aiN decides nothing: ... has asked for its stop (the game's queue)`, `... waits a lap: ... has
  its stop (state S, at the stall, leaving it), F laps of fuel`, `... holds short of its stall, ... m from the point 1.34
  K = ... m before its mark: ... there (state S)`, `... goes on to its stall: free after ... s`. Test word
  `aifuelat=T,L` (every AI car's tank set to L litres at the session's clock T; `aifuelat=T,L,mates`: the AI cars of the
  player's pit only).

**Checked** (PC, `--Headless`, sound at 2 %, copies of the smoke's `UserData`, `race drive log nopad steps=1
track=Brianza_JR rfm=OWChallenge06.rfm opponents=21 lanelog`: two cars per pit, the player's pit 11 shared with ai10,
six pits of two AI cars; "before": 2b168fd with the test word `aifuelat` alone; stall-mates' contacts counted from the
`lane:` lines of `lanelog`, the player's from the `incident:` lines):
- **the user's case**, the player's car stopped at its stall and staying there (`laps=10 pitdrive=120,0,0
  aifuelat=30,3.4,mates`): before, ai10 decides at 70.35 s, comes in a lap later and is set on its stall onto the
  player's car at 122.19 s (`incident: xfg(0) reported contact ... with ... (11)` at 121.44 s); after, at 70.35 s
  "waits a lap: the player's car ... (state 4, at the stall), 2 laps of fuel", then at its next crossing, short of
  fuel for one more lap, comes in and holds 20.9 m before its mark from 160.45 s: no contact (it stays there, as the
  test's car never leaves);
- **every AI car asked in at once** (`laps=4 aipit`, the test word: requests without the decision): before 33 contacts
  between stall-mates (the second car driven into the first at the stall); after 9 holds (0.6 to 53 s, the lane full)
  and one contact between stall-mates, in the lane's jam far from the stall (161 contacts of any car in the lane
  before, 153 after);
- **60 laps** (≈ 55 min, fuel ×3 in the profile: two stops per car): before, after and at 0, 42 stops by 21 cars,
  every car finished, no contact between stall-mates; after, 6 decisions wait a lap (the mate served at the stall, 2
  to 3 laps of fuel; each car stops a lap later), 22 skipped by the game's queue (17 at 0), 6 holds when the field
  parks after the flag (0.9 to 10.2 s);
- **30 laps with a caution** (`laps=30 yellow`, fuel ×3): before and at 0, 21 stops and one contact between
  stall-mates as the field parks after the flag (1795 s); after, none; 18 stops: three cars waited a lap at lap 27
  with 2 laps of fuel, and a lap later their fuel by the game's estimate reached the flag (f ≥ R): they finished
  without their late stop (2.3 to 2.7 L left);
- **the end of a race** (every run above): before, contacts between stall-mates as two cars of a pit come in to park
  together (588 s, 590 s, 1795 s in three of the runs); after, the second holds 1 to 10 s.
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`): workers 0 and 2
  identical byte for byte, and to the base's smoke; its AI journal identical but for the timings, the "port choices"
  line gains `Shared Stall Waits A Lap=1`; the physics harness 32 of 32 identical in float and on the PC (`sim wall`
  −222.82 and −222.40; the harness has no AI decision); `simscan`: the parallel passes (`phys_ai_ahead`, `ahead_item`,
  `walk_item`) read and write what they did before (the new rules run in the controller's serial step);
  `check_build.py` 88 sources, none failed; `simreal_check.py` 655 constants, 0 differ; the VPK and the PC build
  without a warning.
- **cost**: the smoke's `prof:` AI 0.130 ms a frame before and after; with every AI car pitting (`aipit`) 0.198 → 0.153
  ms (noise: the new tests run at a decision, and for a car in its approach a walk of the cars once a tick).

**What the player sees change**: an AI team-mate no longer drives into his car at their stall. It skips its stop for
a lap while his car is in the lane, at the stall or leaving it (and he sees it waiting at the stall's approach if it
had to come in anyway); two AI cars of a team are served one after the other, the second sometimes a lap later than
before, and at the end of a race the second car of a pit waits a few seconds in the lane while the first parks.

**Left**: the real game seen with two cars at one stall (`spec_stands` §17.8: a team-mate set on a car that stays in
its stall); a human player sitting in his stall holds his AI team-mate, and the cars behind it in the lane, for as
long as he stays.

### AI: rain tyres at a stop (the port's choice `~AI Weather Tyre Stops`) (24 November 2026, `spec_meteo` §16)

**The game's rain, read again end to end** (copy `p2_mech`, `spec_meteo` §16.1). The weather's update (`sub_5C3730`, 1 Hz):
the wetness on the path jumps to the rain h, otherwise dries by dt (1 + N + 0.1 max(T_track, 0)) / 86,400, never
under h; off the path the same without N: the cars dry the racing line first. The readers of h, w_on and w_off, listed
again by their absolute references, are those of `spec_meteo` §12 point 5: the AI's wet line (w̄), its compound at the
preparation (`sub_4225A0`, w_on ≥ 0.25, its only caller the session's plan), its 1 Hz grip (`sub_59E800`, w_on alone:
`AIDryGrip` to `AIWetGrip`, `DryLatLong` to `WetLatLong`), the player's wheels' wetness and tyre (μ = p (Dry − w (Dry −
Wet)), the ground's `DRY` − w (`DRY` − `WET`)), the player's tyre's exchanges (φ = 1 + h + w), Brake Help, the monitor,
the plug-ins, the recording, the rain light, the AI's headlights, the sprays, the drops. The AI's speeds follow the
grip through its tables (rebuilt every 5.5 + 2r s) and the wet line's geometry; its wear follows the grip fraction of its
tyres (more sliding, more wear); its warm-up reads no weather, and the player's wear none beyond μ_s. No rule of
visibility (the fog alone, which the AI does not read), no flag, no safety car, no puddle and no aquaplaning: the
executable's strings name none. The port had every one of these rules; nothing was corrected (the track's 500 s test is
the game's 499.99997, the float under 500: no update has such a step).

**Measured** (PC, `race drive log fine simlog nopad steps=1 track=Brianza_JR rfm=OWChallenge06.rfm weather=6 timescale=3
cmd=Toggle_AI_Control@5`, the player's car handed to the AI 5 s in). Seed 301, 9 rF3 AIs, 30 laps, base 8e87737 (the
game's rule): laps of 51.0 s in the damp, 52.4 s at w_on 0.15 to 0.30, 53.4 s at 0.30 to 0.45, 54.6 s above (+7 %);
the least speeds of the four slowest corners 22.1 / 29.9 / 26.1 / 36.8 m/s in the damp, 19.0 / 25.6 / 22.0 / 31.8 above
0.45 (−14 %: the rF3 keeps 0.70 of its grip in full wet, and the wet line moves toward the middle); the tread worn
0.00289 a lap in the damp, 0.00338 above 0.45 (+17 %, more sliding). The drying, seed 893 with 22 cars at 26 to 33 °C:
on the path 0.446 → 0.013 in 500 s (scale 3: 26 / 86,400 a second of weather time, 1 + 22 + 3), off it 0.571 → 0.495
in 560 s (3.9 / 86,400, 1 + 2.9): the laws of the game.

**The port's choice `~AI Weather Tyre Stops`** (`port.h`, 1 on the PC and the Vita; 0 the game's rule: the rain
compound at the preparation only, `spec_meteo` §6.1). An AI car, the player's handed to the AI too, changes at a stop
between its dry compound and the rain compound the preparation would take (the game's names: `Intermediate Compound`,
`Wet Compound`, `Monsoon Compound`), by three rules read from the files (`ai_pits.c` `wx_want`, `wx_pays`, `weather_tyres`,
`weather_service`):
- **the tyre that grips more**: the other compound only while its AI grip at the wetness on the path is the larger
  (`AIGripMult` × (D + (H − D) w), D and H the means of `DryLatLong` and `WetLatLong`, `spec_ia_pneus` §3.4; the
  track's `AIDryGrip` to `AIWetGrip` factor is common). The one installed rain tyre, RallyWorld's `SafetyCar_FiaGT.tbc`,
  crosses its `Soft Compound` at w = 0.27 (the game's preparation takes it from 0.25). A TBC without the game's rain
  names never changes: every installed series;
- **the stop pays**: with R laps left at the decision, (R − 1) × T (1 − √(G_now / G_new)) > the stop's cost, T the car's
  last lap, G_now the fitted set's grip at its wear and warm-up (the game's AI tyre: WG × (Θ₀ + (1 − Θ₀) Θ)), G_new the
  new set's, new but cold (Θ₀ of its TBC, as the fitting leaves it); the cost the pit branch at the lane's limit against
  the same length at the lap's mean speed, plus `TireTime[1]`. Near the crossing, in the last laps, or for a rain tyre
  that gains a few per cent, nobody comes in; a stop made for another reason fits the better tyre;
- **the driver**: its talent file's `Aggression` (a, its share) asks the gain to cover the cost (1 + a) times before rain
  tyres and (2 − a) times before dry ones: the bold stay out longer on slicks as the rain comes and go back to them
  sooner as it dries;
- the decision is the game's, 2 s past the line, after its own rules and inside its pit's queue; the port's `~Shared
  Stall Waits A Lap` applies to it. The crew changes the four tyres (the vehicle's `[PITMENU]` lines for every wheel, not
  `DamagedTiresOnly`); the player's car under the AI through its crew's compound of each wheel (`phys_pit_tyre`, kept
  when the player takes it back), back on the dry compound it had;
- journal: `wxtyre: t=... aiN lap L asks for its stop: Wet Compound for Dry (w_on ...), R laps left, G s a lap at most
  against the stop's C s`, `... stays out on ...`, `... at its stall: ... fitted for ...`.

**With `~Slicks In The Wet`** (since 25 November 2026, "Slicks in the wet (port choice)"): a slick's AI grip in the
first rule is its grip in the wet at the car's lap's mean speed (the track's length over its last lap), its dry grip
times the share a smooth tyre keeps (0.50 above 97 km/h), never more than its `WetLatLong`, blended in by the road's
water (since 14 December 2026: the whole share once a rain fills the road's texture, "Slicks in the wet (port choice)").
The stock cars' slicks whose `WetLatLong` is close to their dry grip (SRGP Race, Rhez 2005 Race, rTrainer Slicks) no
longer win in the rain: the rain tyre the port's installer adds to the stock cars (a `Wet Compound` at 0.843 of the
slick's dry grip, its wet grip the same) wins from w = 0.31 on at Brianza's speeds (measured with the wetness's blend of
25 November; in a rain of 3.7 mm/h or more the slick's share is now whole from the first wet lap), and the AI keeps it;
with the choice at 0 the rule wants the slicks back even at w_on 0.80 (measured there).

**Test word `raintyre`** (port tool, never in play): every TBC without the game's `Wet Compound` gets one, its compound
0 made a rain tyre by the ratios of the installed one (FiaGT's `Wet Compound` against its `Soft Compound`, front:
`DryLatLong` × 0.857, `WetLatLong` 0.966 × compound 0's `DryLatLong`), so that an installed series shows the rule.

**Measured with `raintyre`** (21 AIs, `weather=6 timescale=3`):
- seed 893 (rain from lap 3, w_on up to 0.57, the racing line dry again from lap 26), 40 laps or the session's time,
  the player's car handed to the AI at 5 s:
  - **NSCRS06** (stock cars, one a pit; their `Dry` keeps 0.63 of its AI grip in full rain): the 21 cars ask at lap 3
    (w_on 0.34 to 0.36: 1.0 to 1.3 s a lap at most against 24 to 36 s with their margins) and are served at lap 3; back
    on `Dry` at laps 16 and 17 (w_on 0.30 to 0.25: 2.6 to 3.8 s a lap against 29 to 39 s). Laps of the
    four followed cars above w_on 0.45: 59.2 s on rain tyres against 61.9 s on `Dry` without the choice (−4.3 %), 58.6
    against 60.2 s at 0.30 to 0.45, 58.2 against 57.6 s at 0.15 to 0.30 (the changes back); the least speeds of the four
    slowest corners +3 to +9 % above 0.45. Over 38 laps the four cars end 22 s ahead to 69 s behind their race on
    slicks: two stops of about 30 s against about 30 s won in the rain. The rule changes tyres where the TBC's numbers
    say; it does not promise a faster race;
  - **OWChallenge06** (rF3, two cars a pit; its `Dry` keeps 0.70 of its grip in full rain, the fixture's tyre gains 2 to
    4 % at w_on 0.4 to 0.6 and starts cold): nobody comes in for it (303 `stays out` lines: 0.1 to 0.9 s a lap against
    20 to 32 s); two cars take it at stops made for another reason. The player's car, a Formula IS (`form06_01.veh`, its
    slick keeps 0.40 of its grip in full rain), asks at lap 4 (w_on 0.345: 2.3 s a lap against 38.6 s), runs its laps at
    w_on 0.43 to 0.57 3.4 s faster (42.1 against 45.5 s on its slick) and is back on its `Medium` at its stop of lap 31:
    39 laps in 1672.9 s against 1691.0 s without the choice. A first form of the rule (the game's 0.25 with a band of
    0.05, the sets weighed new and warm) sent the whole rF3 field in at lap 4 and back at laps 19 to 22 and cost it a
    lap at the flag (34 → 33): the rule now weighs the sets as the game's AI tyre does;
- seed 1736 (OWChallenge06, the rain at laps 9 to 15 then a downpour at the flag): the Formula IS in at lap 9, back at
  lap 22 after `waits a lap`: its stall-mate ai14 was in the lane for its own change (`stall: ... player waits a lap:
  ai14 of its pit (0) has its stop (state 2)`), then ai14 `decides nothing` while the player's car has asked: the
  pit's queue and `~Shared Stall Waits A Lap` hold the weather's stops as the others;
- 0 and 2 workers: the `sim` lines identical byte for byte (153,956 lines in each case), and the `wxtyre` and `stall`
  lines.

**The replay** (`replaytest replayscan`, the file played back at ×4; seed 1366, 12 laps, five cars on rain tyres from lap
4): at each second of the session and of the file, the weather and the cars in the pits: the weather within 0.006 of
the session's (the update's second against the file's 1/65,535 steps), the in-pit intervals of the six cars that
stopped the same within a second (the file's 40 Hz samples). Test word `replayscan` (with `replaytest`): lines `scan:`
and `replayscan:`.

**The player's pit menu**: as the game (`sub_55E030`, `spec_meteo` §7.1): a `WetWeather=1` compound is listed in a test
day, a warm-up and a race, or once the track has been wet in the session; the service mounts each line's compound
(`race_pits.c` `pl_compound_of`, `phys_pit_tyre`). Unchanged.

**Aquaplaning and puddles** (`spec_meteo` §16.4): not the game's (its wetness is a grip blend of 0 to 1, without a
depth of water); the port's choices `~Standing Water`, `~Aquaplaning`, `~Rain Shelter` and `~Puddles` since 24
November 2026: "Standing water, puddles and aquaplaning (port choices)".

**Checks**: the smoke (dry) at 0 and 2 workers identical byte for byte, and to `log_ref_current.txt`; the harness 32 of
32 identical (float and PC, `sim wall` −222.82 and −222.40); `simscan`: the parallel passes (`phys_ai_ahead`,
`ahead_item`, `walk_item`) reach none of the new code (it runs in the controller's serial step); `check_build.py` 91
sources, none failed; `simreal_check.py` 656 constants, 0 differ; the VPK and the PC build without a warning. Cost: the
decision once a lap a car (a few multiplications), nothing in the steps; the smoke's `prof:` AI 0.13 ms a frame before
and after.

**To ask in the real game**: `spec_meteo` §16.6.

### AI: the human player in the pit lane (the game's rule, and the port's choice `~AI Careful In Pit Lane`) (23 November 2026, `spec_peloton2` §9)

**Seen by the user** (23 November 2026): "the cars in the pit lane should pay much more attention to the car ahead of
them; I am often hit when I slow down to turn into my stall, they do not brake soon and hard enough".

**The game's rule** (`spec_peloton2` §9.1 and §9.2, read in `sub_441F80`, `sub_4625A0`, `sub_425CC0`, `sub_422720`,
`sub_430A90`, `sub_4245B0`, `sub_424630`, `sub_42D9D0`, `sub_42C020`, `sub_422610`, `sub_55D530`): the human player's
car is a car of the pack like any other wherever he drives. The waypoint step runs for it, the neighbours' selection
takes it (every local car is active), and the pack leaves it out only within √3 m of its garage spot or its stall. In
the lane an AI car behind him follows him in the lane's file at 7 m (ceiling A at v_o + d′ − 7) and, approaching its own
stall, keeps its gap with the 2 m margin, both with the floor of 5 m/s of the state 9 (0.9 Vp in the state 8 before the
`XPITIN` line). The lane's register (the permission to leave a stall or a garage: a car within 55 m behind above 2 m/s)
holds him while his waypoint is on the pit branch. Nothing else: the AI car brakes with him but does not go under 5 m/s
behind him, and touches a car that stops on the lane's line or turns toward its stall in front of it.

**The port before** (04f7191): `race_session.c` `step_field` gave the AI the human player's car only out of the pits. In the lane
no AI car saw him and the one behind him kept the lane's speed up to him (the user's case); the register looked at him
on the track instead of in the lane, and never at the player's car under the AI.

**Ported** (`race_session.c` `step_field`, `push_race_control`: `AiRace.player_in_pits`; `ai_tick.c` `ai_tick` (`drive_pos`),
`gather_near`, `pl_parked_now`, `pl_register`, `lane_busy_behind`): the game's rule, whatever the choice below. The AI's
other rules that read the human player (the caution's queue and its line crossings, the formation, the wake, the slow
player's marks) still read him on the track only, as before.

**The port's choice `~AI Careful In Pit Lane`** (`port.h`, 1 on the PC and the Vita; 0 the game's rule alone; `ai_traffic.c`
`lane_care`), the user's request:
- **where**: an AI car (the player's under the AI included) on the pit branch going in before the `XPITIN` line or in
  the lane under its limit, behind any car in its path ahead (the human player's included): ahead of its place along its
  heading within 80 m and ahead along the lane (its waypoint's heading; since 26 November 2026, "AI: a car pushed off
  its garage's exit (the game's rule)"), and less than the half widths of the two cars plus 0.5 m apart across the
  lane; a car at its garage spot or its stall (√3 m) only while its side is in the path, without the 0.5 m; the car
  itself heading along the lane, at most 0.8 rad from its waypoint's heading (since 21 December 2026: a car leaving
  its garage across the lane measured both in the same direction, and the safety car parked along the lane beside its
  way held it there; manual, "The joiner's own car at its garage");
- **the speed** (ceiling A, without the floors): Gipps' safe speed behind a car braking at its limit,
  √((b′τ)² + b′(2(s + T) − vτ)) − b′τ, s = d − 7 m (the game's file distance), b′ = b/2 (half of the car's walk
  deceleration b, at least 6 m/s²), T the other's stopping distance v_o²/2b or, when it heads for its stall, the lane
  distance to its stall's lane point if shorter, τ = 0.1 s (a tick to read it, three for the pedals' smoothing); at
  7 m the ceiling is 0 and the brake 1 holds the car under 0.5 m/s; it goes on when the car ahead goes on or leaves
  its path;
- **the values**: 7 m is the game's file; b/2 leaves the other half of the braking (which the pedals' pass A gives in
  full as soon as the ceiling is under the speed) to a car ahead braking harder, to the reaction and the smoothing; the
  gap kept at equal speeds is about 1.2 s at 80 km/h and 1.4 s at 100 km/h.

**Test word** `lanefollow=B,G[,E]` (`main.c`, `race_pits.c` `race_test_lane_put`, `ai.c` `ai_test_lane_trigger`,
`ai_test_lane_probe`, `lf_journal`): the user's case. 3 s after the green the player's car is parked at its garage's
spot; when an AI car going to a stall past his comes G metres behind the point of the pit branch B metres before his
stall's lane point (along the branch, or along the lap while it is on the track), his car is put there standing, its
stop asked (E = 1: before the `XPITIN` line, out of the pits until it crosses it), and driven as the user drives: the
lane at its limit less 0.5 m/s, a hard braking (about 9.5 m/s²) down to 3 m/s three times the stall's offset before its
lane point, then into the stall. Journal: `lanefollow: t=...` every tick for each AI car on the pit branch within 60 m
behind him (its gap, both speeds, its pedals and ceilings), `lanefollow: human ...` (the script), `lanefollow: contact
...` (every record of the player's pass with a car).

**Checked** (PC, `--Headless`, sound at 2 %, copies of the smoke's `UserData`, `race drive log nopad steps=1
rfm=OWChallenge06.rfm opponents=21 laps=20 lanelog aifuelat=120,3 lanefollow=B,G,1`: Brianza_JR 280,300 (no stall
stubs, the stall 5.6 m off the lane's line), Montreal_GP 170,250 (stubs, the stall 36 m past `XPITIN`), Toban_Long
300,230 (stubs); "before" the base with the test word alone, "game's rule" the choice at 0; the gap between the boxes
along the follower's heading, the contacts the records of the player's pass with that car):

| | Brianza_JR | Montreal_GP | Toban_Long |
|---|---|---|---|
| before: gap when he brakes; the follower brakes | 7.6 m; never for him | 3.3 m; already (lane entry) | 3.9 m; 2.25 s later |
| before: first contact | 27.5 on 15.7 m/s; 120 contacts, J 1515 N s | 19.8 on 12.7; 219, J 2049 | 22.0 on 13.6; 436, J 2632 |
| game's rule: the follower brakes | 0.32 s later, 10.2 m/s² | at once, 8.6 m/s² | 0.12 s later, 9.6 m/s² |
| game's rule: first contact | 4.8 on 2.8 (the floor); 56, J 415 | 19.8 on 12.7 (before `XPITIN`); 84, J 2049 | 4.8 on 2.8; 43, J 431 |
| choice: gap when he brakes; the follower brakes | 33.9 m; 0.57 s later, 12.8 m/s² at most | 22.2 m; 0.03 s, 13.2 | 24.4 m; 0.68 s, 12.4 |
| choice: smallest gap; contacts | 3.55 m; 0 | 3.23 m; 0 | 3.33 m; 0 |

Before, the AI car pushed the braking player 99 to 212 m past his stall, and his stop was never served; with the game's
rule and with the choice he is served at his stall. Whole races (Brianza_JR, 21 AI, the player at
the monitor, before / choice): 30 laps with `aifuelat=300,4` (a stop each): 21 / 22 stops (one car fuels again later,
the race having diverged), every car finished and put away, from `XPITIN` to the stall 8.3 / 8.5 s on average, 9 / 6
contacts between cars in the lane; 8 laps with `aipit` (all 21 at once): 21 stops and 21 cars put away in both, from
the line to the stall 19.6 / 18.7 s on average (44.5 / 41.6 at most), the last cars crossing the line up to 8 s later
(they space out on the branch before it; two finished a lap down), 48 / 22 contacts between cars in the lane; no car
blocked in the lane. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`):
workers 0 and 2 identical byte for byte, and to the base's (the smoke's player never enters the lane); the "port
choices" line gains `AI Careful In Pit Lane=1`. The physics harness 32 of 32 identical in float and on the PC (`sim
wall` −222.82 and −222.40). `simscan`: the parallel passes (`phys_ai_ahead`, `ahead_item`, `walk_item`) reach the same
reads and writes as before (the new rules run in the controller's serial step). `check_build.py` 88 sources, none
failed; `simreal_check.py` 655 constants, 0 differ. Cost: `prof` AI before / game's rule / choice 0.285 / 0.205 / 0.262 ms
a frame in the Brianza_JR scenario, 0.284 / 0.270 / 0.266 at Montreal_GP, 0.276 / 0.272 / 0.266 at Toban_Long (the
traffic's part 0.013 to 0.020: noise).

**What the player sees change**: an AI car behind him in the lane now slows down when he slows down and stops behind
him when he stops; with the choice it keeps a longer gap in the lane (about a second and a quarter), slows before he
turns into his stall and passes once he has left its path. The field's cars come into the lane more spread out; when
the whole field pits in one lap, the last cars lose a few seconds. With the choice at 0: the game's 7 m file, which can
still touch him at 5 m/s when he stops on the lane's line.

**Left**: the real game seen with the human player braking hard in the lane in front of an AI car (the floor's touch at
5 m/s); the human player's own waypoint step (the very slow player's bonus, 0x57D0, still has no source); a car
stopped on the lane's line holds every AI car behind it until it goes on (the game's AI never passes in the lane).

### AI: a car pushed off its garage's exit (the game's rule) (26 November 2026, `spec_garage` §11)

**Seen** (21 November 2026, a test day of 60 min at Brianza_JR, 9 AIs, the PC at 53 bits; "Multibody in double precision
on the PC", its fourth part): a car leaving its garage met one coming down the lane, was pushed back 6 m, then turned
into the next garages and stayed against a parked car for the last 30 min.

**The game's rule** (`spec_garage` §11, read in `sub_42C020`, `sub_4318C0`, `sub_4316E0`, `sub_42B5B0`, `sub_429800`,
`sub_5A0DA0`): the push ends the straight out of the garage at once (3D distance to the spot past `GarageDepth`) and
the car takes the lane's rules: it steers for its waypoint's line ahead whatever its heading (a car turned round turns
back at full lock, into the garages' row if its turn takes it there), the lane's traffic never holds it under 5 m/s,
the stuck sample reverses it (a reverse that ends at once when the car faces its waypoint). If it stays anyway 30 s
within 3.4 m and under 2 m/s, `Vehicle Removal` puts it out of use (mechanical state 2) and **the 5 s checks, which
the game runs for every driving state above 4, the lane's included**, retire it at the next one: outside a race, under
1 m/s, it is put in its garage for the rest of the session (in a race `Vehicle Removal` sets it there itself). Only a
reverse above 2 m/s at each turn of the stuck loop keeps a car there, the game's count starting again each time.

**What the port did** (until this change):
- `ai_steps.c` `retire_check` ran for a car on the track only: a car put out of use in the lane stayed there, mechanical
  state 2 and never retired, for the rest of the session. That is the 21 November case: the car pressed against the
  parked car under 2 m/s, `Vehicle Removal` put it out of use after 30 s, and it stood there 30 min where the game
  would have sent it to its garage.
- With the port's choice `~AI Careful In Pit Lane` (since 23 November 2026, a ceiling without the lane's 5 m/s floor),
  the same contact did worse: a car turned round by the hit and the car that came behind it each saw the other ahead
  along its nose, both ceilings went to 0, the stuck sample's reverse ended at once (each faced its waypoint), and
  every car coming down the lane stopped behind them: the whole field stood in the lane for the last 40 min.

**Ported** (`ai_steps.c`): the 5 s checks for the cars of the lane too (`retire_state`: `ST_TRACK` and `ST_PIT`, the game's
states 6, 8, 9, 10, 11 and 19; a car parked at its stall or in its garage runs no physics in the port and cannot be put
out of use there; a stuck gearbox's pit request stays the track's: the game ignores it in the lane), then, outside a
race, the garage under 1 m/s as on the track; and `lane_care` holds only for a car also ahead along the lane (its
waypoint's heading): a car behind it in the lane is none it holds for. Left as it was: the game's checks skip the local player's
car (`sub_47FC20`), the port's run for the player's car under the AI too (roadmap).

**Test word** `exitpush=D` (`main.c`, `ai_pits.c` `exit_push`; port tool): outside a race, a car waiting in its garage,
its exit otherwise allowed, leaves it at once, without the traffic test of `sub_55D530`, when an AI car coming down the
lane above 2 m/s is D to D + 2 m behind its stall ("lane: exitpush" in the journal with `lanelog`): the contact at a
garage's exit, which the game's traffic test makes rare.

**Checked** (PC at 53 bits, headless, sound at 2 %, copies of the smoke's `UserData`; `testday log lanelog track=Brianza_JR
steps=1 nopad rfm=OWChallenge06.rfm opponents=9 seed=N`, 220,000 frames, 60 min; a car "stopped" stands in the lane
or on the track under 1 m/s for 20 s or more, not retired):

| Build, words | Test days | Stopped cars |
|---|---|---|
| main acf1068 | 15 (seeds 1 to 15) | none (the 21 November case did not come back) |
| main + `exitpush=12` | 5 | seeds 1 and 5: two cars turned out of their garages hold for each other 6 min (until a car pushes them); seed 3: the whole field 30 to 40 min |
| main + `exitpush=20` | 5 | seed 5: a car turned round at 1,192 s and the one behind it, then the field, 31 to 41 min; `Vehicle Removal` puts the first out of use at 1,222 s (`mc=2`), never retired |
| main + `exitpush=12` and `20`, `~AI Careful In Pit Lane` 0 | 10 | none |
| the 5 s checks in the lane alone, `exitpush=12` (seeds 1, 3, 5) and `20` (seed 5) | 4 | the frozen cars put out of use 30 s after they stop, retired at their next check and put in their garages (`reloc: garage-retired`, 26 to 33 s stopped) |
| this change, `exitpush=12`, `20`, `30` | 15 | none |
| this change, without `exitpush` | 5 (seeds 1 to 5) | none; the `ai` lines identical to main's over the 60 min |

Harness (in float and with the PC's definitions): 32 outputs identical to `refs_base` and `refs_pc`, `wall` −222.82 and
−222.40 (the harness runs no AI controller). PC smoke with 0 and 2 workers: 3,320 `sim` lines identical to each other
and to `log_ref_current.txt` (its cars never stop in the lane). `tools/simscan.py`: the parallel passes reach the same
reads and writes as on main (the checks and `lane_care` are the controller's serial step).

### AI: the launch holds the engine's speed (the game's rule) (22 November 2026, `spec_garage` §3.7, `spec_ai_physics` §19, `spec_degats_ia` §1)

**The defect** (roadmap item of 22 November 2026, "AI outings of one lap: the mechanical state 1 seconds after the garage
exit"): PC, Brianza_JR, practice 1 of 60 min, 12 AIs (`drive log nopad opponents=12 steps=1 track=Brianza_JR mechlog`,
copy of `runsmoke`, 250,000 frames): an AI car lost its front wing against the pit wall 1 to 3 s after leaving its
garage at nearly every outing (57 wings for 70 outings): mechanical state 1 (`spec_degats_ia` §1, part 4 of
`sub_59B670`), a pit request at its next decision, so every outing ended after the out lap and one lap; from about
3,200 s every AI was in its garage for good, none on the track at the end (3,630 s).

**The cause**, read in the new journal (`mechlog`, below): `why=front-wing`, a record of the lane's pit wall (no other
car) of 4,400 to 4,900 N s on the nose's right corner (car axes (0.85, 0.21, -2.0)), at the end of the turn from the
garage into the lane (the lane is 2.8 m wide on the wall's side of its line); the rF3's `FrontWingDetach` 1,900 at the
Damage Multiplier of 50 %, `FrontWingRandom` 1 (the AI's impact `sub_5A5250`, read again: the same thresholds as the
player's car). The cars reached the end of the `GarageDepth` straight (4 m) at 8.2 m/s; the real game's car under the AI
reaches it at 5.5 m/s (recording 029).

**Since when** (bisected on `main`, PC, the same practice for 30,000 frames, the changes of the mechanical state
counted): none at the check of 18 November (f612706 with rfpc f1e2f3a), at ba99746, 983f332 and f6a280a; 11 to 12 from
57e7e0f (20 November 2026, merged with mtl8 as 0d6960f on 21 November): its side force of a steered tyre on the floor's
axes (`spec_ai_physics` §31, manual "Player's car under the AI compared with the real game: the side force on the floor's
axes...") pushes the car forward at full lock; with that rule alone undone (test only) no wing is lost. That rule is the
game's (`sub_592B30` read again on 22 November 2026: on a floor within 0.995 of the car's up the slip across the wheel is
measured along (cos a, -sin a) and the side force sent back along (cos a, sin a)); it is kept. It only revealed a fault
the 18 November behaviour already had: the cars left their garages twice as fast as the game's.

**What the game does** [H]:
- `sub_5952D0`: first gear asked from neutral sets the launch flag (+0x3237) and the clutch fraction (+0x323C) to 0, in
  any session; only the shift time differs at a race's green (0.22 + 0.03 nu within the second after it);
- `sub_597890` (the pass): the engine's torque at its own speed (+0x3178) and the pass's pedal (+0x2934), times the
  fraction;
- `sub_598880` (the end of the pass), in 1st with the flag: the fraction climbs by the launch rate (+0x3240) times the
  pass, to 1; the aimed speed is the idle (+0x3188) + (the launch speed +0x3174 - the idle) x the pedal; an engine above
  it comes down by its closed-throttle torque at its speed (`sub_5974F0`, pedal 0, the intake's speed +0x31D0) times the
  larger of 1 - the pedal and the fraction, over the engine and clutch inertia (+0x3170), no lower than the aimed speed;
  an engine at or under it **keeps its speed**; the upshift speed (+0x3244) is its ceiling; at or under the coupled speed
  (+0x30F0) the launch ends: flag 0, fraction 1, the engine at the coupled speed;
- so the launch never raises the engine. Before a race's start the grid's revs and the change's regulator (`sub_597780`,
  towards the launch speed) have raised it; out of a garage the engine is at its idle and the shift time is too short
  for the regulator, so the car pulls away at its idle's torque until the wheels catch the engine: the real game's
  recording 029 holds 1,259.5 rpm from 0 to 3.1 m/s (2.9 m/s² at a pedal of 0.8), then the coupled speed.

**What the port did**: in the launch it raised the engine by its torque less the share the clutch passed, up to the aimed
speed. Out of its garage an AI car revved to its launch speed in 0.25 s (ai6: 1,365 -> 3,302 rpm; the rF3 has no
`LaunchRPMLogic`: 300 to 400 rad/s) and pulled away at the full torque of that speed, about 8 m/s², twice the game's.

**In the port** (`physics_ai.c`): `ai_driveline` passes in the launch the engine's torque at its speed times the fraction the
last pass ended with; `ai_engine_follow` does the launch's end of pass as above; `Car.ai_up_w` holds the AI's upshift
speed (`ai_mark`). Test word `mechlog` (`ai_tick.c` `mech_notes`; `physics_tyres.c` `mech_why`, `physics_service.c` `phys_ai_mech_why`): a line
`mech:` at each change of an AI car's mechanical state, with the rule that made it (drag, front-wing, rear-wing, wheel,
engine, brakes, gearbox, suspension, removed, repair), for an impact the record's impulse, surface (`TERRAIN_SOUND_*`, 11
another car) and point in the car's axes, and the car's state, speed and place.

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke`; before: `main` eecf716 with the journal added, its
smoke `sim` lines identical to `log_ref_current.txt`):
- Brianza_JR, practice 1 of 60 min, 12 AIs: before, 57 front wings lost (45 repairs), outings of 2 laps (one of 7), no
  car on the track after 3,500 s; after, no change of any mechanical state, outings of 3 to 7 laps, a last outing of 13
  to 34 laps with the full tank, the 12 cars on the track at the end, each finishing its lap and back in its garage
  between 3,698 and 3,745 s. Contact records on the way out of the garages: 10,969 -> 321 (the user saw the real game's
  AIs touch the wall there too). The same practice with 9 AIs: before 43 wings lost; after none, 8 cars on the track at
  the end, the ninth out once more after the end for one lap ("AI: the end of a session outside a race holds no car in
  its garage (the game's rule)"; the check of that section's 60 min practice was made with this defect).
- the way out, ai6 (garage x 343.3): after, 1,365 rpm held to 3.5 m/s, 6.6 m/s at the end of the straight (full throttle:
  on the track by its AIW widths, 9.50 m < 8.64 + 1 m), the turn made; the player's garage (x 289.8) is off the road
  (9.74 m > 8.0 + 1 m), the 0.8 cap there.
- races of 3 and 40 laps with 12 AIs: every car at the flag, no retirement, before and after; the standing start almost
  unchanged (mean speed 1 s after the first car moves 2.34 -> 2.24 m/s); one or two front wings lost by car contacts in
  the first seconds (`surf=11`), before as after.
- the player's car under the AI, Brianza_JR (`opponents=0 rfm=OWChallenge06.rfm veh=rF321.VEH
  cmd=Toggle_AI_Control@1.7`) and Montreal (`... track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@4`, 120,000
  frames): the car's lines and the telemetry identical to the byte; `summary.py` against 024: laps 77.13 s (game 76.94),
  as before.
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical to the
  byte; against `log_ref_current.txt` from step 660 (the start's launch: rpm 4,103 -> 3,965, speeds 0.1 m/s lower, then
  the AI cars' places and contact counts).
- harness: float `highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, 31 of
  32 identical to `refs_base`, `drive` differs (the launch: speeds within 0.1 m/s, the rpm in 1st at 4 s 3,614 -> 4,030,
  the same 57.8 m/s at 60 s); PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`) `final x -222.40 (wall -252.6)`, 31 of 32
  identical to `refs_pc`, `drive` likewise; new references `refs_aimech` and `refs_aimech_pc`.
- `simscan`: `phys_ai_ahead`, `ai_call_passes` and `walk_item` reach the same reads and writes as on `main` (line numbers
  apart).

**What the player sees change**: in practice, qualifying and warm-up the AI cars pull away from their garages gently,
make the turn into the lane and do long outings instead of coming back after one flying lap with a broken front wing;
at the end of a practice the field is on the track. At a race's start nothing visible changes.

**Left**: a real-game recording of a field AI car leaving its garage (the telemetry plugin's scoring stream) would check
the speed at the end of the straight (6.6 m/s here, from the AIW widths' on-track flag at full throttle).

**The real game's look (27 November 2026, the user)**: it depends on the car, but the AI cars leave their garages gently
and speed up once on the lane's line. **Read again** [H]: the way out (`sub_427C50`: the state 10 or 11 by the stall's
and the garage's distances, the side of the turn, `sub_595480(1)`, which raises an AI engine's speed to its idle) and the
straight's state (`sub_42C020` cases 7 and 11: the lateral range of ±2 m, the lane's state 9 at `GarageDepth`) set no
speed and no pedal; the launch (above) is the one rule found that makes the start car-dependent and gentle at first
(the idle's torque until the wheels catch the engine). No rule that holds the speed down on the straight was found: a
value set by eye is not the game's, so the port is unchanged. **Measured** (PC, `--Headless`, the smoke's frozen profile,
practice at Brianza_JR with 12 AIs, `drive log nopad opponents=12 steps=1 lanelog`: the journal's line
`lane: ... garage-out` at the end of the `GarageDepth` straight, 4 m, with the car's speed and file): OWChallenge06 5.4
to 6.9 m/s (median 6.7, 22 exits), SRGrandPrix05 4.6 to 6.0 (5.7), NSCRS06 4.0 to 4.9 (4.8), RALLYWORLD4 2.8 to 9.1 (6.4:
an Osella PA20 2.8, a Ferrari or an Audi R8 9.1). What remains, the speed the game's cars keep on the straight and in the
turn into the lane, needs a recording (roadmap).

**The launch in rad/s (27 November 2026, `spec_ai_physics` §38; both machines).** The launch speed was drawn in rpm and divided by the port's float 30 / pi at each use; the game draws it in rad/s across `LaunchRPMLogic` as its reader keeps it (rpm x pi / 30, in double; 300 and 400 rad/s without the key) and stores the float, held to the idle when the idle is above it, else to the stored limit (+0x317C) when the limit is below it; its ceiling is the stored limit times `UpshiftAlgorithm`'s first value (+0x3244); the run-down above the aimed speed takes the object's inverse inertia (+0x3170, a float) times the pass. Ported so (`physics_ai_control.c` `launch_prepare`, `ai_mark`, `physics_ai.c` `ai_engine_follow`, the change's regulator, `phys_ai_rev_speeds`: `launch_w`, `ai_lim_w`, `ai_up_w`, `ai_inv_i`). In rpm the launch speed parted from the game's by the float's last bit in 29 % of the draws (the rF3's range). Harness in float and in double: identical (no mode launches from neutral). PC smoke: `workers=0` and `workers=2` identical; against the run before it the AI lines identical to the step 900 (2.5 s: one car's wake 1.31 -> 1.30), the field's positions the same to the centimetre 3 s after the green, every car home; the Vita's code takes the same rule (VPK built without warning).

### The player's car handed to the AI at the end of its stop: its garage, or back to the player (the game's rule) (21 November 2026, `spec_controle_ia` §17, `spec_stands` §13)

**What the user saw** (PC, practice 1 of Brianza_JR, BMW F1 2007, 21 November 2026): the player's car handed to the AI
(Toggle AI Control) runs low on fuel, comes in, is served at its stall, then is put in its garage and stays there for the
rest of the session instead of rejoining the track. Reproduced (PC, `--Headless`, sound at 2 %, copy of `runsmoke`,
`drive log nopad steps=1 track=Brianza_JR opponents=0 cmd=Toggle_AI_Control@5`, the profile's Academy Racer with
36 L): stop at the stall at 2,439 s with 1.9 L, 7 s of service, in its garage at 2,446 s, still there at 4,326 s.

**What the real game does** (recording 032 of 21 November 2026, Jacksonville500, `#01 rFactor` alone, handed to the AI
after the green, a stop for fuel): stopped at its stall at 166.7 s with 2.36 L; the tank climbs by 0.3 L every 1/40 s
(12 L/s, `FuelTime[0]`) from 168.3 s to 51.1 L; the jacks are down at 178.17 s and at the next row (178.20 s) the car is
in its garage, at the place it started the session from (x −179.35, z 128.23), brake 1, gear 1, until the end of the
recording 9 s later. **The real game also puts the car in its garage after its fuel stop**: the port's decision there
is the game's.

**The rule** (copy `p2_pit`) [H]:
- **The end of a stop** (`sub_563220`), for a car of the AI's type, the player's car under the AI included: `sub_427AC0`,
  then event 6 of `sub_4292C0`. `sub_427AC0`: n₀ = n, the relay index j + 1 (not at a race's last relay), then by the
  session: practice, warm-up, test day: state 12; qualifying: state 13 while the lap limit is more than n + 2 away,
  otherwise 4, the car in its garage; race: no state.
- **Event 6**: a car whose scoring status (the vehicle's +0x3D24) is not 0 (finished, retired, disqualified) goes
  through `sub_480D90(car, 0, 1)`: its AI made again, the car placed in its garage, state 0; for the player's car the
  type is first set back to the player's (`sub_59F670(0, 0)`), and to the AI's again only with the starting driver's
  bit of `AI Controls Driver` or while the interface is shown (`byte_AB8ADC`). Status 0: state 12 (unless 4).
- **State 12** (`sub_42C020`): outside a race, state 13 and the car placed in its garage at once (6 to 7 m at
  Brianza_JR); in a race, straight to the test of state 13, where the exit permission (`sub_55D530`: in a race yes,
  unless a car comes down the lane 0 to 55 m behind above 2 m/s) starts the way out of the stall (`sub_427C50`): the car
  rejoins the track.
- **State 13** outside a race, once its wait is over: j > N (its relays used) → state 0 in its garage for the rest of
  the session; status 2 → state 0; otherwise the exit permission every 4 s (`spec_stands` §12.2), then the way out.
- **A race's stop with the status not 0**: `sub_422C60` is true, the service lasts 0 s (`sub_560670`), and event 6
  puts the car in its garage.
- **The player's car**: the arrival's `sub_4278F0` does nothing for the local player's car (`sub_47FC20`): no fuel of
  a relay (the player's menu serves it), no 180 s wait, no state 4. Its plan is never made: `sub_42B940` plans only a
  car of the AI's type, and `sub_480D90` sets the player's car to the player's type before it calls the plan
  (`sub_430000`). Nothing else writes its N (+0x59A8), its j (+0x5A00) or its records, and the vehicle is allocated by
  `operator new(0x5F48)` and built (`sub_481AA0`, `sub_425AC0`, `sub_481720`) without clearing them: they hold what
  the memory held. With fresh memory (0), after its first stop j = 1 > N = 0 and the car waits in its garage, state 0,
  until the session ends: what recording 032 shows, and what the port does. Memory left by an earlier vehicle could
  give another outcome (the car leaving its garage again later, or a stop of 0 s if a leftover record has the flag 8):
  not seen, not ported; the real-game test below settles it.

What decides is therefore the session type (`sub_427AC0`), the car's scoring status (`sub_422C60`, event 6) and,
outside a race, whether relays are left (j > N in state 13); never the fuel or the laps left (apart from a
qualifying's lap limit), nor which car it is: the player's car only lacks a plan, so it has no relay left after its
first stop.

**The field's AIs in the port**: `begin_stop`, `serve_home` and `garage_exit` already follow the same rules (a planned
outing's stop of 0 s, the garage, 180 s, the exit permission while relays are left; the last relay served at the stall,
then the garage for good; a qualifying's limit; a race's stop and the way out). Practice 1 of 60 min with 12 AIs: 46
stops of 0 s to the garage, 12 last relays served then put in the garage, the cars out again between them; race of 40
laps with 12 AIs: 2 stops at the stall and back on the track, the 12 finished cars to their garages. The same, line for
line, before and after this work.

**What the port did wrong** (found while reproducing, in a race, `race … laps=60 cmd=Toggle_AI_Control@3`): the player's
car under the AI that had taken the chequered flag asked for the pits (phase 8), had a full service of 7 s at its stall
(32.9 → 51.0 L) and went back on the track, lap after lap: the port read only the field's own flag there. And at the
end of a stop with the status not 0 (a race's flag, a practice over), the port kept the car with the AI in its garage,
where the game gives it back to the player.

**In the port**:
- `ai_pits.c`: `begin_stop` (a race's stop of the player's car with its status not 0: no service, in its garage at once,
  `garage-finished`), `serve_home` (the end of a service outside a race with the status not 0), `ai_player_home` (the
  hand-back asked once); `AiRace.player_status`, the player's status pushed by `race_session.c` (`push_race_control`);
- `race_control.c` `toggle_ai`: the car given back to the player in its garage, at rest, without a message or a countdown (a
  switch waiting is dropped), journal line `aitoggle: to the player in its garage`; with the starting driver's bit of
  `AI Controls Driver` the game gives it to the AI again at once (`sub_59F670(1, 0)`, its state 0 taken as the race's 6
  where it stands): not ported, the AI keeps it parked.

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke`; before: `main` d71a2a5 built from the same tree):
- practice fuel stop (`cmd=Toggle_AI_Control@5`): before and after the same: served 7 s, its garage at 2,446 s,
  waiting there (state 0, the AI's) to the end;
- race (`race … opponents=0 laps=60 cmd=Toggle_AI_Control@3`): the stop for fuel on lap 39 (1.8 → 51.0 L) and the way
  back on the track the same; after the flag (3,706 s), before: served 7 s (32.9 → 51.0 L) and back on the track at
  3,796 s; after: at its stall at 3,769.7 s, in its garage at once (7.0 m), the player's car again at 3,769.73 s, at
  rest in the garage to the end (`pp=373.6/-5.46/-242.0`);
- end of practice (`cmd=Toggle_AI_Control@3560`): served at its stall then in its garage at 3,705.7 s, as before; after,
  the player's car again there (status 1);
- practice 1 of 60 min with 12 AIs and race of 40 laps with 12 AIs: the 47,988 and 39,984 AI journal lines and the
  relocations identical to before;
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): identical to the byte to
  `log_ref_current.txt`, `workers=0` and `workers=2` identical to the byte; harness float and double: 32 outputs
  identical to `refs_base` and `refs_pc`; `simscan`: `phys_ai_ahead`, `ai_call_passes` and `walk_item` reach the same
  reads and writes as before; `simreal_check`, `check_build`, `doc_refs` pass; VPK and PC built without a warning.

**What the player sees change**: nothing at a stop for fuel during a session outside a race (the car goes to its
garage and waits, as in the real game). After the chequered flag of a race with the car under the AI (`No AI Control` =
1), the car stops at its stall, is put in its garage at once and is the player's again, instead of a full service and
more laps; at the end of a practice, once served and put in its garage, it is the player's again.

**Left**:
- **Real-game test asked** (the leftover memory of the player's car): rFactor started afresh, a race weekend's practice 1
  at Brianza_JR (or Jacksonville500), any car, the setup's fuel at 2 or 3 laps, the telemetry plugin recording, AIs or
  not; hand the car to the AI after the green, let it make its stop, then stay 10 minutes of session after it is put in
  its garage and watch whether it leaves again. Then the same once more after a first session with 12 AIs and a return
  to the menu (memory left by other vehicles). If it leaves again, the port's N of 0 is not the game's there.
- Done since (22 November 2026): the fuel's flow during the service, the crew and the stop's information of the
  player's car under the AI, "The player's car under the AI at its stop: the crew, the stop's information and the
  fuel's flow (the game's rule)".

### The player's car under the AI at its stop: the crew, the stop's information and the fuel's flow (the game's rule) (22 November 2026, `spec_stands` §14, `spec_controle_ia` §18)

**What the user saw in the real game** (21 November 2026, a practice): the player's car handed to the AI (Toggle AI
Control) makes its stop exactly as if the player made it: the pit crew at work, the stop's information on the screen
with its duration counting, the fuel filling in real time; then the car goes to its garage (outside a race: "The
player's car handed to the AI at the end of its stop: its garage, or back to the player (the game's rule)"). The lane
worker who shows the garage's exit appears only when the player gets into the car, never during a stop. Recording 032
(Jacksonville500, the same case): the tank from 2.36 to 51.1 L at 12 L/s (`FuelTime[0]`).

**What the port did** (PC, `--Headless`, sound at 2 %, copy of `runsmoke`, `drive log nopad steps=1 track=Brianza_JR
opponents=0 cmd=Toggle_AI_Control@5`, `main` 3ab8d8e): at the stop of 2,439 s no crew, no stop information, the tank
at 2.6 L during the whole service and in the garage afterwards (the whole fuel owed to the car's next step, which a
parked car never makes); the lane worker of the getting in still standing in the lane, holding, for the whole session.
In a race the same, the worker in the lane from the start to the first exit from the lane. The human player's own
stop outside a qualifying and a race: the tank set at once, without the fuel's time.

**The game's rule** (copy `p2_show`) [H]:
- **One pit object per car, run whatever drives it.** `sub_563750` runs every vehicle's pit object at each of its
  steps; only "Crew Is Ready For Pitstop", the automatic pit menu, the lane's messages and the closed lane's test are
  the type 0's (the player driving). The AI's request (`sub_4277C0` → `sub_562F90`) puts the state 1 from 0 or 4
  without a message, its withdrawal (`sub_427840`) the 0; the lane's lines (`sub_482890`) give `sub_560290` (state 2)
  and `sub_560490` (state 0) to every car. The crew is shown and put on the stall at 1 and 2, put on the car at the
  service's start (`sub_562CA0`), hidden at 0.
- **The stop's information**: during the service, "<description>, Pit Timer: x.x" (`Pitstop Description`) is posted at
  each step for the pit object whose stall is the local player's vehicle's, not by type (`sub_563750`); the description
  is the service's (`sub_560670`, built for every car), without the preparation's term for a car driven by the AI.
- **The fuel** (`sub_560670`, `sub_563220`), for every car and in every session: a target above the tank flows in at
  `FuelTime[0]` L/s from T + `FuelTime[2]` + u·`FuelTime[1]` (u the draw of the fuel's time; + the preparation for the
  type 0), up to the target, set exactly at the end; a target below it is set at once outside a qualifying and a race,
  and nothing is taken out in them ("Fuel cannot be removed during qualifying or race").
- **The lane worker**: shown only by the getting in (state 1 in the lane), hidden at every exit from the lane and every
  placement (`sub_560490`, `sub_47FA60` → `sub_55E180` / `sub_55E1A0`), whatever the type; in a race the placement on the
  grid before the start hides him.
- **Given back during the service** (`sub_47F710`): the pit object's service goes on, its flow, its information and its
  end included.
- **In a race** (the coordinator's question, read again): `sub_427AC0` gives no state in a race; the event 6 with the
  status 0 gives the state 12, which in a race goes straight to the test of the state 13: the exit permission
  (`sub_55D530`: yes unless a car comes down the lane 0 to 55 m behind above 2 m/s), then the way out of the stall
  (`sub_427C50`). The car rejoins the track, the crew, the information and the flow being the same as in a practice.

**In the port**:
- `race.c`: the player's car has one pit object whoever drives it. `pit_object_in` and `pit_object_out` (the pit
  object's part of `sub_560290` and `sub_560490`) run at the lane's lines under the AI too; `pit_ai_object` (each step
  under the AI) follows the AI's stop (`ai_player_stop_view`): request, withdrawal, give-up after `Preparation[0]`, the
  service's start and end, its description (`pit_desc_ai`, from the AI's times, the same `pit_item` sums as the
  player's `service_time`), "Pit Timer" (`pit_timer_say`) at each step; `crew_step` runs under the AI too, holds the
  crew's state (`crew_show` at the states 1 and 2, put on the car at the service's start, `car_ref_frame`) and the
  worker's once-a-second test; the worker hidden at the race's placement on the grid; given back during the AI's
  service, the timer keeps its start and the rest of the flow runs on the player's side (`pit_update`), the tank set to
  the target at the end (`service_done`). The human player's service: a target above the tank flows in every session.
  Journal: a `pitobj:` line at each change of the stop's state, the crew or the worker (with the tank and the stop's
  information), and once a second of an AI's service given back.
- `ai_pits.c`: the fuel's flow of every AI car's service: `service_time` keeps the draw's delay of the flow's start and the
  fuel's, tyres' and repair's times; `begin_stop` notes the tank and the flow (a target below the tank, outside a
  qualifying and a race, set at once); the step at the stall (its physics on the jacks) fills the tank at `FuelTime[0]`;
  `serve_home` sets the target at the end; `ai_player_give` leaves the tank as the flow has it at its stall.

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke`; before: `main` 3ab8d8e built from the same tree):
- practice, `cmd=Toggle_AI_Control@5` (`opponents=0`): the worker of the getting in waves at 1 s, hidden at 40.1 s
  when the AI leaves the lane (before: there to the end); the AI's request at 2,374.7 s (state 1, the crew on the
  stall), the lane at 2,430.2 s (state 2), the service from 2,439.03 to 2,446.15 s (state 3, the crew on the car, "PNEUS:
  6 sec, Chrono. arrêt: 0.0" to "7.1", the profile's French dictionary), the tank 2.6, 7.5, 19.8, 31.7, 44.0, 51.0 L
  second by second (12 L/s; before: 2.6 L throughout, and in the garage after), the state 4 and the garage at
  2,446.15 s;
- race, `race … laps=60 cmd=Toggle_AI_Control@3`: no worker from the start (before: in the lane until 2,480.9 s); the
  stop of lap 39: request 2,403.4 s, lane 2,458.0 s, service 2,465.31 to 2,472.47 s ("CARBURANT: 7 sec", 1.9 → 51.0 L
  at 12 L/s), the exit from the lane at 2,480.9 s (state 0, the crew hidden), back on the track (lap 40); after the
  flag the stop of 0 s and the garage at 3,769.87 s (before 3,769.85 s: the 21 laps after the stop differ by the fuel's
  mass on the jacks), the player's car again;
- given back during the service (`cmd=Toggle_AI_Control@5,Toggle_AI_Control@2437.5`): to the player at 2,442.27 s with
  24.5 L, then 33.5, 45.5, 51.0 L (12 L/s on the player's side), the end at 2,446.15 s, the timer at 7.1 s from the
  AI's start (before: 51.0 L at once);
- the human player's stop (`pittest`): practice, before 51.0 L at the service's start, after 5.0 L then 51.0 L at its
  end (13.9 s both: the fuel is a concurrent job shorter than the repair), the crew shown (state 1 and 2 in the same
  step as the service's start); race, the same as before (13.3 s);
- practice of 60 min with 12 AIs (`drive log nopad steps=1 track=Brianza_JR opponents=12`): the 70 relocations
  identical to the byte (12 services at the stall, 46 stops of 0 s, 12 garages after a service); of the 44,988 AI
  journal lines, 17,659 differ, by the `fuel` field alone: the tank during the 12 services and in the garage after them
  (before: the arrival's fuel until the next outing);
- race of 40 laps with 12 AIs (`race … opponents=12 laps=40`): identical up to ai11's stop at its stall on lap 1
  (130.5 s): 48.9 → 49.0 L during the service instead of at its departure; the mass on the jacks differs, so the race
  after it (31,213 of 33,984 lines; ai2's two late stops of before not made; the 12 finished cars to their garages);
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): identical to the byte to
  `log_ref_current.txt`, `workers=0` and `workers=2` identical to the byte; harness float and `-DMB_DOUBLE
  -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`: 32 outputs identical to `refs_base` and `refs_pc`, `wall` at the reference;
  `simscan`: `phys_ai_ahead`, `ai_call_passes` and `walk_item` reach the same reads and writes as before (no write in
  the AI's passes); `check_build`, `doc_refs` pass; VPK and PC built without a warning;
- cost: the `prof` steps 0.044 / 0.040 ms a frame before / after (practice under the AI), 0.138 / 0.139 (12 AIs): no
  measurable change (a copy of the AI's stop and a few tests a step; the timer's text during a service, as the
  player's).

**What the player sees change**: the car handed to the AI makes its stop as the player's: the crew at the stall from
the AI's request, on the car during the service, the stop's information counting, the fuel climbing on the HUD; after
a practice's stop the car in its garage with its new fuel; in a race, back on the track. The lane worker of the getting
in goes when the car leaves the lane, and in a race he is no longer in the lane during the race. The player's own stop
outside a qualifying and a race fills the tank in real time instead of at once.

**Left**:
- Settled since (22 November 2026): after the stop of the player's car under the AI outside a race (and after a race's
  flag) the crew stays shown where the service left it, through the monitor and the Drive, until the car leaves the
  lane: "The crew once the player's car is placed again in its garage (the game's rule)".
- The AI's tyres and repair are still fitted at the car's next step after its stop (the game: at the service's start,
  `sub_560670`; the player's own service already does it so).
- **Real-game test asked** (the user; the exe settles the race [H], this only confirms it): (1) a race weekend's race at
  Brianza_JR with the setup's fuel at 2 or 3 laps, the telemetry plugin recording; hand the car to the AI after the
  start, watch its stop from the TV cockpit or the swingman camera: the crew, "Pit Timer", the fuel climbing, then the
  car leaving its stall and rejoining the track; (2) in a practice, the same stop, then watch the stall from the
  garage for 30 s: whether the crew (`STARTBOX.GMT`, the two groups and the "IN" sign) stays at the stall once the car
  is in its garage.

### The player's car handed to the AI during its stop: the service goes on (the game's rule) (26 November 2026, `spec_controle_ia` §19)

**What the user saw** (26 November 2026): the player's car handed to the AI (Toggle AI Control) during its service at
its stall drove off the stall instead of being served there; the animated crew left its work ("A stop that ends early").
His expectation: the service goes on (tyres, fuel, repair, its time), the crew does its work to the end, then the AI
leaves and races on.

**The cause** (`ai_player.c` `pl_reset`, the reset of `sub_42D560(-1)`): the test "at its stall during a service" measured the
car's origin against the stall's mark, where the game measures its point R (`sub_595520`); the BMW F1 2007 served at
Brianza_JR has R 0.12 m from the mark and its origin 2.3 m from it, beyond the 1.75 m of the test: the AI took the lane's
state 9 and drove on, the pit object's state went back to 2, the service was abandoned. Within 1.75 m the port's AI would
not have been served either: it approached its stall again and began a new stop of its own (new times, new draws).

**The game's rule** (copy `p2_pit`, `spec_controle_ia` §19) [H]:
- the reset (`sub_42D560(-1)`) compares, in 3D, the car's point R with its stall's mark (`sub_482E30`): within 1.75 m,
  with the pit object's state neither 0 nor 4, the AI's state 2 and nothing more of the reset (no line lock drawn);
  otherwise R against its garage's spot (`sub_482E80`): within `GarageDepth`, 11 if racing; elsewhere in the lane, 9;
- the state 2 (`sub_430FC0`) holds the car, brake 1, throttle 0, until the pit object's state is 0 or 4;
- the pit object's service goes on as it began (`sub_563220`: its end, jacks and fuel's flow are its own; the tyres, the
  setup lines and the repair were set at its start, `sub_560670`), its information posted for the local player's stall;
- at its end, by the vehicle's type then: the AI's (`sub_427AC0`, event 6): **in a race** the exit permission
  (`sub_55D530`), then the way out of the stall (`sub_427C50`): the car races on; **outside a race** the state 12, 13,
  the car put in its garage, where its relay index (1 > N = 0, the player's car has no plan) keeps it for the rest of the
  session ("The player's car handed to the AI at the end of its stop: its garage, or back to the player (the game's
  rule)", recording 032 of the real game). So in a practice, a qualifying or a warm-up the AI does not go back on the
  track after this stop: the game's rule, not the user's expectation;
- **the approach** (in the lane before its stall, the stop asked): the lane's entry line set the car's approach flag
  (+0x57A0, event 4 of `sub_4292C0`, sent to every vehicle whatever its type) and the reset keeps it: the AI's state 9
  goes to its stall, stops there and is served by the pit object [M: the chain deduced, each piece read];
- **the request** on the track: the AI races; it comes in by its own rule, not for the player's request, which the pit
  object gives up after `Preparation[0]`;
- **the departure** (after the service, still in the lane): the same flag would stop the car at its stall again and set
  it back on it before it leaves (`sub_430FC0`: the state 2 with the pit object's state 4 gives 6) [M: deduced, not seen;
  not ported, a real-game test asked below];
- **the other way** (the player takes the car back during the AI's stop): the pit object's service goes on, the brakes
  held for its rest (§3.2 point 8): as the port did.

**In the port**:
- `ai_player.c` `pl_reset`: R (`b->ref`), in 3D, against the stall and the garage's spot; at the stall with the stop under way
  (the pit object's state 1 to 3), the state 2 and the reset's end (no line lock drawn); with the service under way,
  `pl_serve_on`: the AI's stop (`ST_STOP`) takes the player's service as it is (`AiPlayerService`: its start, its release
  with the crew's minimum stop, its tyre lines and jacks' time for the jacks' law, `svc_lines`, the minimum stop's holds,
  its fuel's flow), puts its tyres and repair on the AI's car (`service_start`), counts its relay as `sub_427AC0`, and
  ends as every AI's stop (the way out in a race, the garage outside a race); `ai_player_serving`; in the lane with the
  approach flag and the stop asked or coming in, the state 9 towards its stall (its own stop there);
  `ai_player_take(pit_state, approach, svc, ...)`.
- `race_control.c` `ai_switch`: the service under way given to the AI (`pit_service_view`), its repair put on the full model now
  (`service_repair`: the game sets it at the service's start), the full model off its jacks; held at its stall
  (`g_pit_kept`), the pit object keeps its state 3 and its times: `pit_ai_object` posts "Pit Timer" and ends the service
  at its release (`service_done`, the full model untouched: the AI's car has the jacks and the tank); the crew's view is
  the player's service's, unchanged: no early end. Given back during it, the service goes on on the player's side as it
  began. `g_pl_approach`: the car's approach flag (set by the lane's entry line outside the formation, cleared by its exit
  line, the placements and the AI's own stop).
- The journal's `aitoggle: to the AI ... held at its stall: its service goes on`.

**Checked** (PC, `--Headless`, sound at 2 %, fresh copies of `runsmoke`'s profile, Brianza_JR, `drive log nopad steps=1
opponents=0 rfm=OWChallenge06.rfm`, practice unless "race"; before: `main` 858e02e; journals and pictures kept outside
the repository, `captures/pitcrew_follow/`):

| Case (words) | Before | After |
|---|---|---|
| Practice, during the service (`pitdrive=60,0,0 cmd=Toggle_AI_Control@50`) | the AI drives off at 50.03 s (R 0.12 m from the mark, its origin 2.3 m), the men go back from the car, the tank 35.9 L | held at its stall, served to the release at 59.31 s (the crew's work to the end, "Pit Timer" to 11.7 s, the tank 51.0 L), then its garage |
| Race, during the service (`race ... cmd=Toggle_AI_Control@31`) | drives off at 31.0 s, the tank 35.9 L, no service | served to 39.49 s (51.0 L), out of its stall at 41.67 s, back on the track, its laps |
| GT race (`rfm=Panoz.rfm`, `@40`), stock car practice (`rfm=NSCRS06.rfm`, `@55`) | drives off | served to its release (57.68, 65.84 s), then the way out, its garage |
| On the approach in the lane (`@40`) | drives on through the lane, the crew sent home at its exit | stops at its stall, the AI's own service (8.07 s, 51.0 L), then its garage |
| At the departure (`@60`), the request on the track (`cmd=Request_Pit@10,Toggle_AI_Control@15`) | | identical |
| Given to the AI, then back during the same service (`@50,@52`) | the AI gone with the car; given back at 21.7 m/s in the lane | given back at its stall with 4.3 s of service left, the service ends at 59.32 s on the player's side (51.0 L) |
| The AI's own stop given back during its service (`cmd=Toggle_AI_Control@5,Toggle_AI_Control@2457.5`) | the service goes on on the player's side (4.1 s left, 37.4 → 51.0 L), the crew at its work | identical |

The simulation's lines of a race and a practice with the service handed to the AI (`simlog`, 16,000 and 12,000 frames)
are identical byte for byte at 0 and 2 workers. Pictures (a window, `camfix=3 camfixnow`, the race): before, the car
leaves the stall 1 s after the switch, the tank at 36 L; after, the crew at work around the car under the AI, the tank
climbing to 51 L, the lollipop up at the release, the car leaving the lane.

**Cost**: the switch copies the service once; the AI's tick of the car held at its stall is that of a car at rest
(`prof ai:` 0.0 cars a tick in the passes instead of 1.0 while it drove off); the crew works through the service instead of
walking back (`prof pitcrew:` poses 0.034 ms, draws 0.058 ms a frame with 30 men drawn on average, against 0.027 / 0.042
with 25 before: the same per man).

**What the player sees change**: handed to the AI during its service at its stall, the car stays there, its service and
its crew's work go on to their end, then the AI drives out and races on (in a race), or the car goes to its garage and
waits there (outside a race, as after any of its stops under the AI). Handed to it in the lane before its stall, the AI
stops at the stall and is served.

**The real game's check (27 November 2026, the user, a race)**: handed to the AI before its stop, the car makes the
stop; during it, the stop goes on and the car leaves once it is over; just after it, still in the lane, the car goes on
with its way out and its race (`spec_controle_ia` §19.7: the reading's departure, the car set back on its stall, is not
what the game does; the port, which never ported it, does as the game). The port checked in a race (PC, `--Headless`,
sound at 2 %, the smoke's frozen profile, `race drive log nopad steps=1 track=Brianza_JR rfm=OWChallenge06.rfm
opponents=0 pitdrive=60,0,0 cmd=Toggle_AI_Control@T`, the branch of 27 November 2026; the journal's `aitoggle: to the AI`
line now gives the stop's state and the approach flag):
- before the stop (`@22`: R 20 m short of the mark, 6.1 m/s, the stop's state 2, the approach flag 1): the AI stops at
  its stall, its own service from 25.52 to 33.58 s (8.07 s), out of the lane at 42.8 s;
- during the service (`@31`): held at its stall, served to its release at 39.49 s (36.0 to 51.0 L), out of the lane at
  48.7 s;
- just after it (`@40`: the release at 39.49 s, the car still on its stall): the AI drives off at once through the lane
  and onto the track (48.3 s), no second stop.

**Left**: one case the user's check does not cover. Handed over with its point R more than 1.75 m short of its stall's
mark but within `GarageDepth` of its garage's spot, the reset takes the garage's branch first (the game's order of
`sub_42D560`, `spec_controle_ia` §19.1): in a race the car drives straight out and on without its stop. At Brianza_JR the
player's stall is about 6 m from its garage's spot: handed over 3.0 m short of the mark (`@26`, 3.9 m from the spot) the
port's car drives on. The real game that close to the stall is not seen.

### The crew once the player's car is placed again in its garage (the game's rule) (22 November 2026, `spec_stands` §14.7, `spec_controle_ia` §18)

**What the user saw** (PC, 21 November 2026, practice at Brianza_JR, the setup's fuel at 4 L, with the port's animated
pit crew of the local branch, a port feature): the player's car handed to the AI (Toggle AI Control) makes its stop and
is put in its garage; then Escape (the monitor) and Drive: the pit crew walks out of the garage while the player is still
in it, which a first Drive never shows.

**Reproduced** (PC, `--Headless`, sound at 2 %, copy of `runsmoke`, `drive log nopad steps=1 track=Brianza_JR
opponents=0 cmd=Toggle_AI_Control@5 tomonitor=2470 redrive=2480`; `redrive=T` is a new test word, below): the AI's
request at 2,374.67 s (state 1, the crew shown), the lane at 2,430.15 s, the service from 2,439.03 to 2,446.15 s (the
crew on the car), the state 4 and the garage at 2,446.15 s; the monitor at 2,470.01 s (the car placed again, the
player's); the Drive at 2,480.00 s: `pitobj: t=2480.02 stop=4 crew=1 on_car=1 worker=1/1`. The port's game crew is
still shown: `main` draws the still crew at its place of the service again from the Drive (`capture_crew` draws it only
at the wheel), and the animated crew, which then sees a crew appear, calls it out of the garage.

**The game's rule** (copy `p2_crew`) [H]:
- Only a change of the stop's state through `sub_562E30` moves the crew (`sub_562B80`: shown and placed on the stall at
  1 and 2, hidden at 0, nothing at 3 and 4; on the car at the service's start, `sub_562CA0`). The crew's visibility is
  the instance's flag (`sub_55CF40`, `sub_55CFF0`), not a reading of the state.
- The placements write the state directly, without `sub_562E30`: `sub_47FA60` → `sub_55E180` in the garage (state 4,
  marked in the lane, the worker hidden) or `sub_55E1A0` on the grid (state 0, the mark cleared, the worker hidden). The
  crew stays as it was. The AI's garage after its stop (`sub_42C020` state 12: `sub_482E80`, `sub_59C540`) does not
  touch the pit object.
- Escape and Drive: `sub_4BD440` gives the car back to the player's type, the return to the monitor (`sub_4BC7C0`) and
  the Drive (`sub_4BC3B0`) each place it (`sub_480D90` → `sub_47FA60`), the Drive shows the worker in the lane. The
  crew is made once with the vehicle (`sub_480B90` → `sub_47FF90` → `sub_5626D0`; the monitor's deferred load
  `sub_481640` does nothing in single player). Nothing there moves the crew.
- The lane's test (end of `sub_563750`; every step in the states 1 to 3, at each whole second in 0 and 4): a pit object
  marked in the lane whose vehicle's waypoint (`sub_593F50`: the search `sub_41AEE0` from the waypoint kept, again once
  the 40 Hz object's position moved 0.25 m; a placement, `sub_59C540`, forgets it) is not a lane point (`wp_branchID`
  1) searches again without a starting point; still not one, `sub_560490` with 0: the state 0 (the crew hidden), the
  mark cleared, the exit's red light judged, the worker hidden (not the true exit's part: the pit menu, the
  drive-through, the queue).
- Measured with the port's copy of the search (`track_nearest_wp`): the player's garage at Brianza_JR (373.58, −5.25,
  −242.17) holds waypoint 540, branch 1, with and without a starting point; the player's garages of Barcelona_GP,
  Brianza_Full, Jacksonville500, Chinese_GP, Joesville_Speedway, Lienz_GP, MILLS_LONG, Montreal_GP, NAS_BritishGP,
  Nuer_EuropeanGP, Orchard_Lake_RC, S_Heights_Long, TOBAN_LONG and ESSINGTON_LONG too (the lane's test silent at
  their session's start). So the game keeps its still crew at the stall after the AI's stop, through the monitor and
  the Drive, until the car leaves the lane (`XPITOUT`), a new request, its withdrawal or its give-up: what `main` does.
  The port's crew of `main` was right there; the animated crew's new call at the Drive is the feature's own (below).

**In the port**:
- `race_pits.c`: `pit_lane_test` (the lane's test of `sub_563750`, from `crew_step`, whoever drives the car; the pit object's
  mark `g_pit_mark`, apart from the vehicle's `g_in_pits`; the vehicle's waypoint kept, `g_pit_wp`, forgotten at the
  port's placements), `exit_under_red` (the exit's red light, shared by the true exit of both types and the test),
  `crew_step` (the crew moved only at a change of the state: to 1 or 2 shown on the stall, to 0 hidden),
  `crew_placed` (the placements' direct writes: `to_start`, the grid's placement before a race's start, the hand-back
  in the garage). Until 22 November 2026 the port read the crew from the state at each step, which hid it at the grid's
  placement (its state 0), and had no lane's test. Journal: `pitobj: ... the car's waypoint N (branch B) is not a lane
  point: the lane left`.
- Test word `redrive=T` (`main.c`, with `tomonitor=T`): at the monitor, the monitor's DRIVE pressed at the session's
  clock T through the button's path (`apps_test_drive`: the car prepared from the garage's setup, then the drive).
  `redrivereal=S` (24 November 2026): the same DRIVE S seconds of real time after `tomonitor` left the car (the session's
  clock waits while the monitor's instant replay plays); its line says whether that replay was playing, and
  `race_start_drive` logs "replay: the monitor's instant replay ended by getting in".
- The animated crew (local branch `equipe-animee-crewst`, not in `main`): its call follows the game's crew, not its
  drawing; at the monitor or in a replay the men are not drawn but their stop goes on, so a crew still shown at the
  Drive is not called out of the garage again. (Since 23 November 2026 the men are drawn at the monitor and, still, in an
  instant replay, as the game's crew: "The pit crew and the lane worker at the monitor and in a replay, and the car's
  livery on them (the game's rule)".)

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke`; before: `main` 26438d0 with the test word only, built
from the same tree):
- the practice above, before and after: the `pitobj:` lines identical (the Drive at 2,480.02 s `stop=4 crew=1
  on_car=1`), the rest of the journal identical apart from the times of the loading lines;
- race, `race … opponents=0 laps=60 cmd=Toggle_AI_Control@3`: identical before and after (the stop of lap 39, the exit
  from the lane at 2,480.92 s hiding the crew, the stop of 0 s and the garage after the flag); the same race at
  Montreal_GP, NAS_BritishGP, Barcelona_GP and Lienz_GP after: the crew from the request to the exit from the lane, the
  lane's test silent;
- the human player's own stop (`pittest`), practice and race: the same states and fuel before and after;
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): identical to the byte to
  `log_ref_current.txt`, `workers=0` and `workers=2` identical to the byte; harness float and `-DMB_DOUBLE
  -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`: 32 outputs identical to `refs_base` and `refs_pc`, `wall` at the reference;
  `check_build`, `doc_refs` pass; VPK and PC built without a warning.

**What the player sees change**: nothing on the installed tracks (their garages hold lane points). A track whose garage
is off the lane's points loses its crew and lane worker a second after the car is put in its garage (the game's test);
a crew shown before a race's placement on the grid stays shown.

**Left**:
- Real-game check (confirmation, the reading being [H] and the waypoint the port's copy of the search): in a practice
  at Brianza_JR with `Pitcrew Detail` 2, the setup's fuel at 2 or 3 laps, hand the car to the AI, let it stop, then
  watch the stall from the garage: the still crew (`STARTBOX.GMT`: two groups of mechanics, the "IN" sign) should stay
  at the stall; then Escape and Drive: it should still be there, and go when the car leaves the lane.
- The game draws its crew and worker as scene instances, the port only at the wheel and outside a replay: done on 23
  November 2026, "The pit crew and the lane worker at the monitor and in a replay, and the car's livery on them (the
  game's rule)".
- Not ported, as at the true exit: `lane_passes` + 1 and the status back to 5 in phase 5 (no reader in the port).
- A new track's load (22 November 2026, seen by the user: back to the menus for another series, then the track: the crew
  out at the first Drive): the game makes the player's crew with its vehicle (`sub_480B90` -> `sub_47FF90` ->
  `sub_5626D0`), a new instance, hidden; the port kept the last track's crew state. `race_load` now starts it hidden,
  off the car.

### The pit crew and the lane worker at the monitor and in a replay, and the car's livery on them (the game's rule) (23 November 2026, `spec_stands` §15, `spec_modeles_voiture` §6.7)

**Where they are drawn: the game's rule** (copy `p2_crew`) [H]:
- The crew (`STARTBOX.GMT`, the normal and the "10 s" instances) and the lane worker (`TRACKWORKERLEFT.GMT`,
  `TRACKWORKERRIGHT.GMT`) are instances of the main scene, born hidden. Their visibility is the instance's own flag
  (`sub_5D2FC0`), set only by the pit object (`sub_55CF40` and `sub_55CFF0` from `sub_562B80`, `sub_55DE60`,
  `sub_55EF40`; `sub_55C6E0` and `sub_55C6B0` for the worker). None of these reads the screen, the camera or a replay.
- The monitor: the loop (`sub_463F90`) updates the scene (`sub_497010`) in the car and at the interface alike; the
  monitor's 3D picture (`sub_4C8510`, a page element) takes the main scene's `MAINVIEW` and draws the engine's scenes
  (`sub_5E91B0` → `sub_5EAF70`) in its window. The crew shown is drawn there as in the car. The return to the monitor
  places the car without a change of the stop's state (the crew keeps its state, "The crew once the player's car is
  placed again in its garage (the game's rule)") and hides the worker (`sub_55E180`): the worker is never shown there.
- A replay: every car has the type 3, for which the vehicle's step does nothing (`sub_5A7520`: the pit object
  `sub_563750` runs for the types 0 and 1 only); the crew's change of state is an event (`sub_562E30`, class 5,
  subtype 2), recorded, but the distributor applies it to a remote car (type 2) only (`sub_491C60`). Nothing moves the
  crew or the worker during a replay: an instant replay (in the car or at the monitor) draws them as they stood when it
  began, whatever the time replayed; in a file played back the crew is born hidden and nothing shows it.
- The ground outline stays the car's own (`sub_4BAE20`, only in the car's loop).

**Their maps: the game's rule** (copy `p2_crew`) [H]: the crew and the worker are made inside the player's car's load
(`sub_47FF90`: the GEN's rewrite, then `sub_5626D0`, then the car's model `sub_590CB0`, whose `sub_589120` renames the
generic materials for the car and `sub_58B0A0` gives them its livery files). The material list being global (by name,
the first loaded wins), a generic material of `STARTBOX.GMT` or a `TRACKWORKER*.GMT` (`wcpitbody`, `wcpithelmet`,
`wclollipop`, `wcrefueler`, or any other of the game's 23 names) wears the player's car's map of its slot, by the car's
own candidates (the skin, `Misc\`, `TrackLivery`, `PitcrewLivery` for the pit crew's slots, `DefaultLivery`, then
`<material>_nnn.dds`); else its own map. It is the only reader of the VEH's `pitbody`, `pithelmet`, `lollipop` and
`refueler` (the tables' readers: `sub_589120`, `sub_5898C0`). The installed crew's materials are `PIT_GUY`, `IN`,
`BLACK`, `CABLE_SUIT`, `SHADOW`, the workers' `PIT_GUY` (journal `pitcrew: STARTBOX.GMT's materials: ...`), and no
installed car has such a file: no effect on the installation; a mod's crew with generic materials wears the player's
car's colours.

**In the port** (before: drawn only at the wheel and outside a replay, `g_driving` and `rp_on`; the actors' materials
with their own maps):
- `race_capture.c` `capture_crew`: the game's crew and the worker drawn whenever they are shown, at the wheel, at the monitor and
  in an instant replay (their state does not move while the session is paused); never in a file played back.
- The animated crew (a port feature, "Animated pit crew (a port feature)") follows the same rule: drawn at the monitor;
  in an instant replay `crew.c` `crew_hold` gives the instance its last view again (the session's clock is still), so
  its men stand as they were, posed when a view of the frame sees them; the replayed car's place is never read (it
  would have moved the men's stop); the car drawn keeps its own wheels (`carry_hide` off in an instant replay). The AI
  cars' crews (`~AI Pit Crews`) the same (`capture_ai_crews`, `ai_crew_wheels`).
- `track.c`: a generic material of the actors marked (`Batch.livery`, journal of each actor's materials);
  `race_session.c` `crew_liveries`, once the player's car is loaded (`spin_race_model`), puts the car's map of its slot
  (`spin.c` `spin_player_slot_tex`: the car's own candidates, `livery_files`) on those batches
  (`track_set_actor_livery`); the maps are kept with the pit boxes' (`spin_pitbox_release` at the next load). Journal:
  `pitcrew: the game's crew's material wcpitbody: the car's map <file> (n batches)`, or `no file of the car: its own
  map`.
- Test words (port tools, `main.c`): `actorlivery=NAME,SLOT` (an actor's material taken as the generic one of SLOT:
  no installed crew has one, so that the rule can be seen); `moncam=G` (at the monitor, 3 s after `tomonitor` or
  `crewescape` left the car, the monitor's camera group G pressed: 0 driving to 4 tracking); `crewescape=S` now also
  takes S < 0 (Escape during the service).

**Checked** (PC, windowed, sound at 2 %, fresh copies of `runsmoke`'s profile with `Record Replays` 1 and `Auto Monitor
Replay` 0; words `race drive log track=Brianza_JR pittest pitcall nopad cmd=Tracking_Cameras@32,Instant_Replay@41
tomonitor=42.5 moncam=4`, the same run before (the branch's base, `c2303ac`, built from the same tree) and after;
pictures of the window by its handle, outside the repositories):
- the game's crew (`~Animated Pit Crew` 0): during the service (the TV camera), the still crew at the stall, before and
  after. In the instant replay started at 41 s (the replay from 21 s; the replayed car on its stall from 30 s), before:
  no crew around the replayed car; after: the crew where it stood. At the monitor (Escape during the service), before:
  an empty stall; after: the crew at the stall. The stop's journal (`pitobj:`, `pittest`) is the same before and after.
- the animated crew (the pack's sets): the same before and after the replay and the monitor; after, its men still in
  the instant replay (the same pose in two pictures 5 s apart), and at the monitor at work, then back to the garage
  (`back in the garage ... gone`).
- the livery: a test root under `build` (the installation's folders joined, the profile's car, rTrainer, copied
  with two maps made for the test, `r_Trainer12pitbody.dds` and `r_Trainer12pithelmet.dds`, orange and blue stripes)
  and `actorlivery=PIT_GUY,pitbody`: `pitcrew: the game's crew's material wcpitbody: the car's map
  r_Trainer12pitbody.DDS (3 batches)` (the crew's and both workers' `PIT_GUY`), the two mechanics striped; on the
  installation, `no file of the car: its own map`. A local copy of the pack's F1 set with `Livery=pitbody,mh_coveralls`
  and `Livery=pithelmet,mh_helmet`: the men in the car's colours in the test root, the set's own white on the
  installation (`none (the set's own map)`).
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical to the
  byte to each other and to `log_ref_current.txt` (3,320 `sim` lines); harness: 32 outputs identical to `refs_base`;
  `check_build` (88 common sources) and `doc_refs` pass; the PC and the VPK built without a warning.
- cost (`prof pitcrew:`, PC): unchanged where the crew was drawn already; at the monitor the crew is now posed and
  drawn as in the car (the pack's F1 set: 6 men, 36 draws, 93,175 triangles, about 0.04 ms of CPU per pose); in an
  instant replay the men are posed once and then only drawn (0.000 ms of poses, 0.010 ms of draws per frame, before
  0); the game's still crew: 2 instances, 5 draws, 2,848 triangles. The smoke has no stop: `0 crews called`, as
  before.

**What the player sees change**:
- at the monitor, the crew at its stall after a stop, or during a stop left with Escape (the still crew; with the
  animated crew, its men going on with their work, then back to the garage);
- in an instant replay, the crew stays where it stood when the replay began (the animated men still);
- a mod's crew whose materials are generic wears the player's car's livery (none on the installation).

**Left**:
- A real-game look, as a confirmation (the reading being [H]): a practice at Brianza_JR with `Pitcrew Detail` 2 and
  `Record Replays` 1. Ask for a stop, stop, then Escape: at the monitor, with a television camera on the stall, the
  still crew (two groups of mechanics and the "IN" sign) should be there. In the car with the crew shown, an instant
  replay: the crew should stay at the stall the whole replay, even when the replayed car is on the track. A file of the
  session played back from the replays' menu: no crew at the stall, even during the replayed stop.
- The actors' materials are not registered in the port's list of materials (`matreg.c`): in the game, loaded during
  the player's car's load, they would share a name taken before (the track's `BLACK` or `SHADOW`, for example). Not
  checked against the installed tracks.

### AI: lane entry, from the pit request to the XPITIN line (the game's rule) (18 November 2026, `spec_garage` §3.10)

**The defect**: from the pit request on, the port capped at Vp all the points of the pit branch in the braking walk, then held Vp along the whole branch. At Brianza_JR, the AIs therefore braked before the junction and went down the slip road (x = 790 m to 516 m) at 24-29 m/s instead of their pace. On the branch, before the line, they already followed the lane's law (queue at 7 m of state 9) instead of the track's pack. In the lane, the 2 m gap keeping only applied within 1.34 K of one's own stall: at the end of a race, the cars arriving in a queue hit each other from behind when the one in front braked for its stall (4 rear hits at 13.8-16.7 m/s in a 3-lap race with 12 AIs). A first test (speed alone, without the pack of state 8, section "still approximated" of 18 November) had been withdrawn for this reason.

**What the game does** (copy `p2_3`, outputs `x01.txt` to `x14.txt`) [H]:
- **States**: the pit request puts the car in **state 8**, on the track then on the branch, up to the `XPITIN` line; event 4 of that line (`sub_482890` → `sub_4292C0`, outside the formation phase) puts it in **state 9**: line speed Vp, register of the lane, request of the `pitlanepaths` line (refused with a single line).
- **Speed**: the line speed is 500 in state 8 and Vp in state 9; it only lowers cap B (`sub_422610`). The braking walk (`sub_429D50`) never reads it. Its only lane speed is the point `wp_wpse` 1 or 7 (`sub_41CFE0`): its limit **becomes** Vp, for every car except the safety car. No mark is ever set there (`sub_4325A0` leaves a point with an infinite deadline; the previous reading said the opposite).
- **Floor** of the traffic caps: 0.9 Vp during the whole of state 8, 5 m/s otherwise (state 9 included).
- **Pack of state 8** (`sub_430A90`, `sub_42D9D0`): the track's, with the speed of the neighbours taken one second ahead (speed + acceleration × 1 s), V_c − 3, and, from the first waypoint of the branch (the **approach** of the stall `+0x57A0` and the current branch 1): a 2 m gap keeping towards B before the decision (and towards A alongside, nose ahead), with a lateral weight of 2 when the neighbour has an imposed latitude (it dives towards its stall); the overtaking decision × 0.25 and −1000 on the side of the stall (−400 on both without a stall). The queue at 7 m and the cancelling "not clearly slower" belong to state 9 alone. A car in state 8 treats those already in state 9 ahead of it like the others.
- **State 9** (`pit_file`): the 2 m gap keeping (towards B before the decision, towards A alongside and in the queue) applies during the whole approach, with the same lateral weight.
- **Lane mark** (end of `sub_425CC0`): a car on branch 1 that brakes at more than 5 m/s² (0.2 (‖v + a·1 s‖ − ‖v‖) < −1) faster than Vf (`FormationSpeedKPH`) marks its waypoint over the whole width, at its speed, for 0.25 s: those following it see it in their walk.
- **`+0x5880`** (release of the side by side, margin of the following): 4 − a at the session, **4** as soon as state 8 has run on the track, until the next session.
- The Δλ "at the previous tick" of the slot (`spec_peloton` §4.1) serves only the slipstream samples: without effect here.

**In the port** (`ai.c`, `track.c`):
- `track.c` reads `wp_wpse` (`TrackPoint.wpse`);
- `lane_entry` is set at the `XPITIN` line (no longer at the junction) and cleared at `XPITOUT` and on the return to the track; `lane_state8` (the branch before the line), `bot_state8`;
- `pit_limited` (the controller alone): state 9; the walk no longer has a lane speed, except the point `wp_wpse` (and, for the safety car, the old cap: its driving in the lane has not been read); `mark_open` refuses any mark on that point;
- `traffic_step`: the track's pack for a car in state 8 on the branch, floor, speed of the neighbours + acceleration, V_c − 3, approach (gap keeping, penalty), `relax_of` (`+0x5880`); `pit_file`: the approach in the whole lane, the lateral weight (`imposed_weight`) and, before the decision, the speed difference on my heading (the one the slot still has at that moment, `sub_4251F0`);
- `lane_brake_mark`; test word `lanelog` (`lane:` lines).

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke` without its `LOG` folder, word `lanelog`; base: f153850, the tool alone on 2b89b74, smoke identical to the byte):

- **Race of 3 laps, Brianza_JR, 12 AIs** (`race drive log track=Brianza_JR nopad opponents=12 steps=1 laps=3 lanelog`; 13 entries: one stop during the race, then the 12 finished cars): at the junction 27.3-30.5 m/s (average 29.1) before, **51.3-56.2 (54.3)** after; the highest on the branch before the line 29.1 → **56.3**; at the point `wp_wpse` 27.5 → **28.0-31.6 (29.6)**; at the `XPITIN` line 27.5 → **27.9-32.1 (30.7)** (Vp 27.8); junction → line 10.3 s → **6.4 s**; arrivals at the garage 1.8 to 9.2 s earlier (ai0 239.1 → 233.2 s; ai5 249.0 → 239.8 s). Contacts between cars in the lane: before, 126 recordings, **4 rear hits** (ai1/ai2, ai7/ai8, ai6/ai7, ai5/ai6: 13.8 to 16.7 m/s, closing 2.4 to 4.5 m/s, in a queue towards the stalls) and one side by side; after, **none**. The cars brake hard on the branch above Vf: 1,211 lane marks set (line `lane: … mark`).
- **Practice 1, Brianza_JR, 60 min, 12 AIs** (`drive log track=Brianza_JR nopad opponents=12 steps=1 lanelog`; 58 entries): junction 24.5 → **55.9** m/s; highest 24.5 → **56.7**; point 22.0 → **23.1-23.3**; line 22.0 → **27.2-27.8 (27.7)** (Vp 22.2); junction → line 12.9 s → **6.9 s**; junction → stop at the stall (12 services at the stall) 22.7 s → **16.8 s**. Contacts in the lane over the session: before, 2 side by side at the junction with a car of the track (22 and 25 m/s); after, none at the junction, **none from behind**, 3 brushes of a car diving towards its stall with the car served at the neighbouring stall (7.8 to 9.3 m/s, 2.4 to 2.8 m to the side), all at the end of the session, and 4 at the exit, after `XPITOUT`, with a car of the track (16 to 19 m/s). End of the session (after 3,600 s, 12 entries): before no contact, after the 3 brushes at the stall.
- **Practice 1 with 10 and 11 AIs** (same session, other race histories, to settle chance): before, 10 AIs: 1 rear hit at the end of the session (11.9 m/s), 1 brush at the stall, 2 side by side at the junction, 1 at the exit; 11 AIs: 2 brushes at the stall, 1 side by side at the junction. After, 10 AIs: 1 brush at the stall, 1 side by side at 5.8 m/s near the stalls, 1 at the exit; 11 AIs: 1 brush at the stall, 2 at the exit (among them a car of the track catching up with the AI that came out, 3.5 m/s). The brushes at the neighbouring stall and the contacts at the exit therefore already existed (they depend on the instant the neighbouring stall is occupied and on the car of the track at the exit); after, no rear hit at the entry or in the lane.
- **Race of 3 laps, Montréal, 12 AIs** (`race … track=Montreal_GP …`, Vp by default 22.2, two `wp_wpse` points): junction 27.8-32.8 (31.7) → **63.3-66.4 (65.6)**; first point 22.0 → **22.8-24.7 (23.5)**, second 22.0 → **21.1-21.6 (21.4)**, line 22.0 → **21.3-21.6**; junction → line 8.0 s → **4.4 s**; arrivals at the garage 2.2 to 4.4 s earlier; no contact before or after.
- **Smoke** (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): identical to the byte to `log_ref_current.txt` up to step 16,320 (272 s), the first line where a finished AI is in state 8 (ai0, pit request after the chequered flag) behind a car braking for the corner (ai1, 7 m ahead): the latter's speed taken one second ahead brings B down to the floor of 0.9 Vp (25 m/s instead of 59). `workers=0` and `workers=2` identical to the byte.
- **Harness**: `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, 32 outputs identical to `refs_base` (no file of the harness touched).
- **`simscan`**: `phys_ai_ahead`, `ai_call_passes` and `walk_item` reach the same reads and writes as before (no write for the walk; `pit_limit_of` replaced by `walk_sc_lane`, one function fewer reached by the walk).
- **VPK** without a warning.

**What the player sees change**:

- an AI that comes into the pits no longer slows down as soon as it asks: it takes the slip road at its pace (Brianza_JR: 52 to 56 m/s at the junction instead of 24 to 30; Montréal: 63 to 66 instead of 28 to 33), brakes hard before the marked point of the AIW and drives at the lane speed only from the entry line on. At Brianza_JR, between the point (x = 546 m) and the line (x = 516 m), it speeds up a little then brakes again at the line (27 to 32 m/s at the line in a race for a limit of 27.8; 26 to 28 in practice for 22.2): that is what the game's rules as read give (the point is the only speed of the walk before the line);
- it gains 3.6 to 6 s between the junction and the line, and reaches its stall (or its garage at the end of a race) 2 to 9 s earlier;
- at the end of a race, no more queue hitting each other in the lane: the following car keeps its 2 m during the whole approach, and lets go of the car in front when that one dives towards its stall;
- the rain light forced in the lane (`ai_rain_forced`) and the limiter of the player's car given back by the AI come on at the entry line, no longer at the junction;
- after a first stop, an AI leaves a little more room when following and stays "side by side" a little longer (`+0x5880` at 4);
- still visible, as before: at the end of practice, an AI diving towards its stall sometimes brushes the car served at the neighbouring stall (the game does not see a car stopped at its stall); at the exit, an AI joining the track can touch a car of the track (no pack after `XPITOUT`, remaining item below).

**Remaining**: none of the three items left here (the `pitlanepaths` line, the safety car in the lane, the state 6 past `XPITOUT`): ported on 21 November 2026, next section.

### AI: the pit lane's driving lines, the safety car in the lane and the state 6 past XPITOUT (the game's rule) (21 November 2026, `spec_garage` §9, `spec_safetycar` §3.3.9, `spec_peloton` §4.7)

The three items left by "AI: lane entry, from the pit request to the XPITIN line (the game's rule)".

**What the game does** (copy `p2_3`) [H]:
- **`pitlanepaths`** (AIW header, two integers, defaults 7 and 9): the AI reads only the first value; nothing reads the second. It is the driving line asked for at the `XPITIN` line (event 4 of `sub_4292C0`: rate 0.02, forced, default hold) and the line set on the way out of a stall (state 19, `sub_42C020` → `sub_427DF0`: no fade; the inside line 7 when that line + 4.5 m reaches the right road edge; the line 6 on the main loop; 8 with one driving line). With one driving line every request other than 8 is refused, except under the safety car and in the caution's states 21 and 22: the value matters only at Jacksonville500 (`drivinglines=2`, `pitlanepaths=(7,8)`), and everywhere under the safety car. A track's "several pit lines" are its driving lines in the lane: no rule chooses between lanes.
- **The line in the lane** (`sub_42D260`, its line part): with several lines the state 8 keeps asking for the inside line 7 (0.005, forced, 5 s) on the track **and on the pit branch** up to `XPITIN`; the state 6 on branch 1 prefers 7; the states 9 to 13 leave the line as it is (the placement, `sub_4304B0`, sets 8). An accepted request always starts a fade, from the line latitude when the current and the aimed waypoints are on the same branch, else from the old line (`sub_423890`).
- **The safety car in the lane**: the lane polygons never reach it (`sub_482890` returns for the slots from 104 on), so its branch of the `XPITIN` event (`sub_5B2910`, line 12) is never reached and it stays in state 8 in the lane: no state 9, no Vp, no lane register. Its walk skips the `wp_wpse` point and the marks (`sub_429D50`): **no lane speed at all**, only its line speed (Vf, or 500 once it has driven on the track since its pit request) and the stop at its place.
- **The state 6 past `XPITOUT`**: the car keeps the track's peloton (`sub_42D9D0`) down the rest of the branch, with its overtaking speed V_c × 0.75 on branch 1 (`spec_peloton` §4.7 point 3), and the step's reachable range: the state machine gives the lane's ± 100 m only to the state 9 (`spec_garage` §8), not to the states 8 and 6 on the branch.

**In the port** (`track.c`, `ai.c`):
- `track.c`: `pitlanepaths` read (`TrackAi.pit_path`, 7 without the key);
- `choose_line`: off the main loop, the line is no longer set to 8 at every tick: the state 8 on the branch asks for 7, the state 6 on branch 1 prefers 7, the other states keep their line; `plant` sets the placement's 8;
- the `XPITIN` request (`g_pit_path`); `exit_line` (state 19); `line_request`: the fade on any branch, its offset only on the same branch;
- `plan_walk`: `walk_sc_lane` removed (the safety car's lane points were capped at Vp, a port rule), and the three fields of `WalkIn` that only it read;
- `traffic_step`: the track's peloton for a car past `XPITOUT` on the branch (`lane_out`), V_c × 0.75 on branch 1; `aim_prepare`: the ± 100 m range only in the state 9;
- `ai_tick`: `choose_line` (the line block of `sub_42D260`) after the traffic, the steering and the pedals, as `sub_4318C0` calls it: the traffic's own line requests of the tick come first.

**Checked** (PC, `--Headless`, sound at 2 %, copies of `runsmoke`, word `lanelog`; base: rfpc 44f9f91 with rfvita 9ad3c56, built alongside):
- **Jacksonville500, practice 1, 12 AIs** (`drive log track=Jacksonville500 rfm=NSCRS06.rfm nopad opponents=12 steps=1 lanelog`): the cars' line in the lane, sampled in the journal: before 4,895 on line 8 out of 4,901; after 4,518 on line 7, 347 on 8 (the garage exits before their first stop), 40 on 9 (side by side with a car of the track, the pack's line request with two lines). 54 entries at `XPITIN` in both, no retirement, every AI in its garage at the end. Contacts between cars in the lane (incidents as below), three practices each (12 AIs, 11 AIs, 12 AIs with `seed=2`): before 1, 8 and 10 (10 of them a car in state 8 on the branch at 67 to 79 m/s beside a car of the track, where Jacksonville500's lane runs along the main straight; none damaging); after 4, 5 and 0 (7 in state 8). A first build that asked the line before the traffic gave 4 and 11 in the first two: its state 8's line 7 took the line hold before the traffic's side-by-side request.
- **Brianza_JR, practice 1, 60 min, 12 AIs**: 58 entries in both; contacts between cars in the lane, counted as incidents (same pair, 2 s apart at least): before 4 in the lane and 14 out of a garage, after 2 and 10, all at the stalls under 7 m/s (the known brushes, "AI: end of a session outside a race and last stint"); none past `XPITOUT` in either.
- **Safety car** (`race … laps=10 yellow` at Jacksonville500, `laps=6 yellow` at Brianza_JR, 12 AIs): its speed in the lane (once a second) at Jacksonville500 mean 21.0 / highest 28.2 m/s before, 28.6 / 47.7 after (the formation from the lane at Vf, 27.8 m/s, instead of Vp; after the caution its line speed 500 and its walk); the green of the rolling start at 130.0 s instead of 150.8 s, the safety car at its place 35 s and 56 s earlier; Brianza_JR highest 27.9 → 41.9 m/s, at its place 3.7 s earlier; full cautions, 12 cars at the finish in all four runs, no retirement.
- **Brianza_JR races** (12 AIs): 3 laps, journal identical up to the end of the race, where the state 8 on the branch now has the step's range; 12 at the finish, all back in their garages, no contact. Formation (`form2`, 3 laps): the safety car at its place 3.7 s earlier; the field's journal moves by 0.1 m/s on one car at the start, and 12 at the finish, no contact (a first build had one AI stopping at the end of lap 1 by the fuel rule, 3.4 L for 3.5: the plan's fuel for a 3-lap race is that tight).
- **Smoke** (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): the `sim` lines differ from `log_ref_current.txt` only by the parked safety car's line in the journal (`ln=8` instead of 12 from step 60 on: the placement's line, `sub_4304B0`; it takes 12 when it is called out, `sc_activate`); `workers=0` and `workers=2` identical to the byte; new reference log.
- **Harness**: float `highest origin after the hit 0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, 32 outputs identical to `refs_base`; PC (`-DMB_DOUBLE -DPHYS_DOUBLE`) `… final x -222.46 (wall -252.6)`, 32 identical to `refs_pc`.
- **`simscan`**: `walk_item`, `phys_ai_ahead` and `ai_call_passes` reach the same reads and writes as before (the walk's reads identical).
- **Builds**: VPK and PC without a warning; `tools/check_build.py` passes.

**What the player sees change**:
- at Jacksonville500 the AIs go down the pit lane on its inside line, and come out of a stall on the `pitlanepaths` line;
- the safety car no longer crawls down the lane at the pit limit: at a rolling start from the lane (Jacksonville500, Orchard_Lake_Oval) it leads the field there at the formation speed, the green comes sooner, and after a caution it goes back to its place at the lane's corner speeds;
- a car coming out of the lane sees the cars of the track on the rest of the branch (it was blind to them up to the main loop).

**Against the real game** (recordings 031 and 032, 21 November 2026, Jacksonville500, `spec_garage` §9.6):
- 032 (`#01 rFactor` alone, handed to the AI after the green, a stop for fuel): down the lane the car holds z = 70.57 m (± 0.01) from x = −146 to 184 m at 22.0 m/s; the AIW's line 7 is at z = 70.54 to 70.57, the dry line 8 at 69.05 to 69.88. The game follows the line 7; the port before followed the line 8 (68.9 to 69.8), now z = 70.48 constant (its reference point 0.09 m off the plugin's). Its braking from the junction to the `XPITIN` line matches within 0.5 m/s (an AI of the field, the same car: 58.2 against 58.7 m/s at x −447, 41.3 / 41.6 at −307, 30.6 / 30.7 at −237, 24.9 / 25.8 at −210). Its way out of the garage follows the dry line, in the real game and in the port (same path within 1.2 m; at the turn into the lane the real car brakes at x −110 instead of −120 and takes 0.7 s longer).
- 031 (`Team rFactor #21`, handed to the AI before the green): its way out of the garage follows the line 7 (z 70.55). The game's reset at the green ends with the grid's parity line (`sub_42D560` → `sub_4286F0`), which Toggle AI Control alone replaces by 8; with Jacksonville500's pole byte 1 that line 7 means an odd grid number for the player's car outside a race, which the port does not have (0): not ported, the port keeps 8 there (would give 9).
- No contact was seen in 031 (313 s, cars around, no stop of the car itself); the port's contacts in the lane come later in a practice (the first after 1,200 s), so 031 does not settle them.

**Not verified against the real game**: the safety car's speed in the lane.

### Ground of the AI's wheels (the game's rule) (15 November 2026, `spec_ia_pneus.md` §3.8)

**Finding** (noticed by "Car replacements (the game's rule)"): the port looked for the ground under an AI's hub up to 0.3 m above (`GROUND_REACH`), the game up to 1.2 m. The AI's model touches the ground only through the underside of its wheels: a hub sunk more than 0.3 m below the road (hit, car resting on another, pile-up in a banked corner) no longer found the road again and the car went under it.

**The game's rule** (`sub_592930`, at each pass of the AI, for the four wheels; `spec_ia_pneus.md` §3.8):
- origin: the hub; the HAT triangle under (x, z) whose surface is **the nearest** to the hub, above or below, **none more than 1.2 m above**, no limit downwards; on a tie, the first one met;
- **the triangle of the previous pass first**: kept without looking at the others as long as the hub is above its footprint and not more than 1.2 m above it (except for an unidentified flag of the HAT);
- relief of the material: (`BumpAmp`/4)·(sin k·x + sin k·z), k = 2π/max(`BumpWavelen`; 0.4): the same fields as the player's tyre, **without `Sink`**;
- distance d = (y_hub − surface)·n_y: the distance from the hub to the plane **along its normal**; compression = radius − d; contact at the **foot of the normal**;
- without a triangle: wheel in the air, null pointer; this pointer is what `CrashRecovery` reads (wheel without a ground triangle).
- The placement on the ground (`spec_placement` §3.5) makes the same query (reach 1.2 m).

**What the port does now**:
- `track_ground.c`: `track_ground(x, y, z, up, &tri, …)`, the game's query (the previous triangle `tri`, 1 + the index, 0 none; the footprint test and the heights of `track_surface`, the switched-off pit pieces refused like the game's flag), counted with `track_surface` in `prof track:`; `track_ground_mt` for the worker threads (nothing written, same answers).
- `physics_ai.c` `step_ai`: this query from each hub (`GROUND_UP` 1.2 m), the triangle kept in the wheel (`Wheel.ground_tri`, 0 when the car is created, kept by a placement like the game's pointer); the game's relief (`ground_relief`, the player's) instead of the port's relief (`terrain_offset`, removed: a mix of phase-shifted sines and cosines of amplitude `BumpAmp`, minus `Sink`); d = vertical gap × n_y instead of the gap divided by the body's up axis (bounded at 0.3); the contact at the foot of the normal instead of the hub's vertical.
- `phys_wheel_surface` (the AI's `CrashRecovery`) reads the triangle of each wheel's last pass instead of doing its search again.
- `phys_place_aiw` and `mb_place_track`: the same query (the nearest, at most 1.2 m above) instead of the highest under the point + 1.2 m.
- `phys_ai_ahead` receives the wheels' query (`PhysWheelGround`, `track_ground_mt`) next to that of the undertray (`PhysGround`, `track_surface_mt`).
- The AI's undertray (`undertray_contact`, an element of the port: the game's ground clearance is read on the wheels, without probing the ground) kept its 0.3 m probe (`UNDERTRAY_REACH`); it is **removed since 16 November 2026** (the game has none: a bump stop per axle and feelers at 40 Hz).

**Why it is more right**: a hub up to 1.2 m below the road finds the road again (the compression pushes it back above) instead of falling; on a banked corner of slope θ the body rests at the game's distance (the port put it closer to the road, by a factor cos²θ: 0.25 m instead of 0.30 m on 24°); the relief and the height of each material are the game's (a `Sink` of −0.014 on the kerbs of Brianza lifted the AI's wheel by 1.4 cm, the game does not read it; the port's relief had twice the amplitude and a twist between the four wheels).

**Harness** (`sim.exe wall`: `highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`, unchanged). The harness has a flat ground that is always found: it now supplies `track_ground` (a flat ground, triangle 1, added to `build/simtest/sim.c`). Against `refs_base` (f0eee99, identical to e54af45): 24 outputs identical, 8 changed, all modes of the AI (`aibrake`, `aicap`, `aicap_nsc`, `aicap_rt`, `aispin`, `aispin_ae`, `aistatic`, `drive`). Attribution by three builds: the query alone gives the 32 outputs of `refs_base` to the byte (on a flat ground, the nearest is the highest); the game's relief changes the 8 (the harness's road has `BumpAmp` 0.001: at rest the AI's loads become symmetric, 4,258 / 4,258 / 3,735 / 3,735 N instead of 4,262 / 4,254 / 3,731 / 3,740 N: the port's relief twisted the body by a few tenths of a millimetre between the diagonals, the game's is a plane at the scale of the car); the distance along the normal changes 6 of these 8 again, up to noise (the body that rolls or pitches in a corner and under braking: a few tenths of a millimetre). Results: `aicap` ±0.02 m/s² at most (Hammer 9.32 / 9.34 / 9.30 m/s², NSC 10.81 / 11.60 / 12.22, rTrainer 11.24 / 11.41), `aispin` same speed after the flick of the steering (37.90 and 37.65 m/s), same stop, final position within 0.3 m after 300 m of sliding; `drive` same gears and speeds; `aibrake` same deceleration.

**Measurements** (windowless PC, copy of `rfpc` 22f2f7c, submodule on this work (e54af45 for the before), `race drive log … steps=1 nopad`, sound at 2 %; same words before and after; laps of the AI from the `aiN` lines of each second):

| Test | Before | After |
|---|---|---|
| Jacksonville500, NSCRS06, 40 AIs, `laps=8` (11 min) | 3 `crash-track` (ai33, ai25, ai3, upside down or on their side after hits: four wheels without a triangle under the hub + 1.2 m, so **gone under the track** of the banked corners, reset 0.4 to 2.3 m higher on their sound pose), 2 `crash-flip`, 1 `removal` (ai33, stuck under the track after its reset); 24 at the finish, 9 retirements (7 engine, 1 suspension, 1 DNF); median lap 58 s, average of the best 57.25 s | **0 `crash-track`**, 1 `crash-flip`, **0 `removal`**; 26 at the finish, 10 retirements (8 engine, 1 brakes, 1 suspension: the AI's failures of `Failure Rate` 2 brought down to 8 laps, `spec_annexes_physique` §2.12); median lap 58 s, average of the best 57.20 s |
| Orchard_Lake_Oval, NSCRS06, 20 AIs (8 min 20) | 2 replacements (a safety car, a retirement garage); median lap 51 s, average of the best 50.05 s | the same; 51 s, 50.15 s |
| Brianza_JR, the profile's series (RALLYWORLD4), 20 AIs, `laps=5` | no replacement outside the stall and finish garages; median lap 71 s, average of the best 69.2 s; first 5:49.3, last 7:00.3 | the same; **68 s, 66.85 s**; first 5:44.8, last 6:40.2 |
| Brianza_JR, OWChallenge06, 20 AIs, `laps=5` | 1 `crash-flip`; 56 s, 55.0 s; first 4:44.6, last 5:36.3 | 1 `crash-flip`; 55 s, 54.65 s; first 4:44.1, last 5:07.5 |

Reading: on the banked oval, no AI goes under the track any more (that was the cause of the cars "under the corner" after a pile-up); the lap times do not move on the ovals. At Brianza, the rally cars (soft suspensions, kerbs and grass: `BumpAmp` 0.05 to 0.06 and `Sink` ±0.014 in `Brianza.tdf`) gain 2 to 3 s per lap: the port's relief shook them twice as much as the game and `Sink` raised or sank the ground of their wheels. The finishing order changes (chaotic race: 6 places out of 41 identical at Jacksonville, 15 out of 21 at Brianza RALLYWORLD4).

**Step E**: `simlog` identical to the byte between `workers=0` and `workers=2` (Jacksonville500, 40 AIs, 10,209 lines up to step 14,940; Brianza_JR, OWChallenge06, 20 AIs, 5,229 lines; after the move onto f0eee99 with `rfpc` 2041cbe, the same `simlog` of Jacksonville500 to the byte as before, in series and in parallel); `tools/simscan.py`: `phys_ai_ahead` reaches the same 32 functions, no write; its reads gain two constants (`GROUND_UP`, `UNDERTRAY_REACH`); `track_ground_mt`: no write, writes through a pointer only into its results, reads `g_pit_on`, `g_ter_count` and the grids.

**Cost**: PC (2 worker threads): 0.077 → 0.071 ms of work per frame for 32.1 → 36.0 cars per call (3.6 → 2.9 µs per car and per call of 1/40 s): the previous triangle almost always avoids walking the cell. Vita3K (Brianza_JR, the profile's series RALLYWORLD4, 12 AIs, one worker thread, `race drive log track=Brianza_JR opponents=12 laps=3`, the base f0eee99 and this work, same words; averages of the lines with 10 cars or more per call): work of the AI's passes on the worker thread 0.195 → 0.145 ms per frame for 11.4 cars (29.5 → 22.5 µs per car and per call); steps' thread: `prof ai` 0.150 → 0.152 ms, `prof track` 62 → 58 probes per frame (0.034 → 0.031 ms); `prof phys` (player, code unchanged) 0.57 → 0.59 ms (noise of the emulator). No slowdown: the search costs less than before. In both tests, 9 AIs out of 12 retire within 3 laps (the same before and after: unrelated to this work).

**Open**:
- The player (previous triangle of its probes, stacked surfaces), the second-degree ground and the HAT's flag: **done on 16 November 2026**, see "Curved ground (the game's rule)".
- ~~What remains of the AI's model around this search: the port's undertray, the compression kept in the air, the radius, the AI's jacks~~: **ported on 16 November 2026** ("AI: RallyWorld retirements, suspension of the game's model, jacks, retirement status").

### The safety car's wheels follow its suspension (the game's rule) (10 December 2026, `spec_safetycar.md` §3.3.2)

**Finding** (the author, 10 December 2026: the safety car did not look as if it had a driving physics, it seemed to float
over the road). Its physics was already an AI car's: its own VEH, HDV and tyres, integrated by the AI's physics at every
step (`ai_formation.c` `sc_setup`, `ai_field.c` `veh_for` and `plant`). Its drawing was not:
- `race_capture.c` `capture_cars` drew its four wheels where its model has them (no hub offset), with one turn for the
  four and the steer on the front ones;
- the replay's and the network's samples of slot 104 carried no suspension (`race_replay.c` `rp_car`, `race_net_car`),
  and its replay entry named the rFm's `SafetyCar` instead of the VEH it loaded (`rp_entry`).

The body moved on its suspension while the wheels stayed fixed to it: a rigid car gliding over the road, its tyres
sinking into it or hanging over it.

**The game's rule** (`spec_safetycar.md` §3.3.2). Each step, a vehicle's own update places its wheels for the drawing
by its controller type, never by its slot. An AI or remote car's wheel keeps its place across and along the car and
takes its height from its AI physics' wheel (its suspension), with its turn and its steer. The safety car is an AI car
(a remote one on a client): its wheels follow its suspension as every AI car's do.

**Port**:
- `ai_wheels` takes index -1 for the safety car, as `ai_wheel_spin` and `ai_disc_temps` already did;
- `capture_cars` draws the safety car's wheels from it (each wheel's steer, turn and hub offset), and in a replay from
  its replayed state (`rp_wheels`);
- `rp_car` and `race_net_car` record its suspension (`sc_driving`), so that a replay and a client draw it the same way;
- `rp_entry` names the VEH it loaded (`spec_replay.md` §8.3).

The AI cars' wheels (index 0 and up) are drawn as before.

**Port tools**: `watchcar=sc` (the views' car is the safety car; with `viewat=`, its low pictures) and `wheelgap`.
Every second of a session, `wheelgap` logs the safety car and the AI cars drawn within 40 m of it. For each car it gives
the body's height over the ground, then per wheel the lowest point of the drawn tyre over the ground, with the hub
offset's height. The tyre's point without the offset is the port's former drawing of the safety car.

**Measures** (PC build, Brianza_JR, 12 laps, `yellow`, the AI driving the player's car; words `race drive log nopad
track=Brianza_JR laps=12 yellow weather=0 wseed=3 watchcar=sc viewat=3.0,0.30,-7.0,0,0.25,1.0 wheelgap shotevery=4`).
The lowest point of each drawn tyre over the road, in metres:

| | F1 (2000) RVR: its Mercedes `safety.veh` | OWChallenge06: `Hammer_PC` |
|---|---|---|
| Parked at `[AUX]` 1 | now −0.002 to +0.003; before −0.011 to +0.019 (at rest, the rear tyres 1.4 to 1.9 cm over the road) | now −0.003 to +0.003; before −0.015 to +0.019 |
| Under the caution | hub offsets −0.030 to +0.046 (7.6 cm of travel); now −0.009 to +0.005; before −0.046 to +0.033 (in the braking, to −5.8 m/s², and in the corners: tyres up to 4.6 cm into the road, others up to 3.3 cm over it) | hub offsets −0.029 to +0.045 (7.4 cm of travel); now −0.009 to +0.005; before −0.045 to +0.031 |
| The session's AI cars within 40 m | −0.024 to +0.025 (unchanged) | −0.033 to +0.013 (unchanged) |

The pictures, low beside the car (parked, then rolling and braking under the caution next to the F1s or the rF3s), show
its nose dipping under braking.

**Drawn 13 to 21 cm too high: corrected on 13 December 2026.** Those measures are of its place, and the picture was not
drawn there. `race_capture.c` added the height of the car's origin over its tyres (`spin_ground_lift`) to that place, for
the car and for its shadow: right while the safety car was a point moved on the ground, wrong since it has the AI's
physics (12 November), whose place already holds that height. It is now drawn at its place like an AI car, and its shadow
too; its headlights' beams, its name and its contacts were already there. `wheelgap` now measures what is drawn.

| Lowest point of its drawn tyres over the road, in metres | before | now |
|---|---|---|
| F1 (2000) RVR, the Mercedes | 0.121 to 0.132 | −0.006 to +0.004 |
| OWChallenge06, `Hammer_PC` | 0.146 to 0.156 | −0.006 to +0.004 |
| F1 (1951) ORM, the Fiat | 0.200 to 0.222 | −0.012 to +0.011 |

(Brianza_JR: parked, leading the formation and a caution, going in, back at its place; the Fiat also on a copy of the
track without `[AUX]` 1. The AI cars beside it: −0.024 to +0.036.) An instant replay and an online client give the same
heights. At the world's origin of a track with no ground there (C1), it stands at its height over y = 0.

### The safety car's steering wheel turns (the game's rule) (13 December 2026, `spec_cameras.md` §5.1, `spec_safetycar.md` §3.3.2)

**Finding**: the steering wheel of the safety car stayed straight in the port, in the corners too. Read in the game the
same day: it turns there. The steering wheel of any car with a `WHEEL` instance follows that car's steering command,
by its controller type and never by its slot; the safety car's replay and network samples carry the command as any
car's; waiting at its place (parked, or outside a race), it gets a steering of 0 at each tick.

**Port before**: the safety car has had an AI's controller and physics since 12 November, so a steering command, but the
drawing still passed 0, the replay recorded 0, the server sent nothing, and a client left the command it received out.

**Port now** (nothing changes in the simulation, the replay's and the network's formats are the same):
- `ai_steer_input` takes index -1 for the safety car, as `ai_wheels` and `ai_wheel_spin` do; `capture_cars` reads it once
  a frame (`DrawnPieces.sc_steer`), or the replay's in a replay, and `draw_ai_exec` draws its steering wheel by it;
- `control_parked` gives it the game's 0 while it waits;
- `sc_driving` (`race_replay.c`) samples its wheels' spin, its suspension, its steering and its front wheels' lock for the
  replay (`rp_car`) and for the clients (`race_net_car`);
- on a client, `remote_driving` (`ai_tick.c`) gives the safety car what it gives any remote car: the received command, and
  its front wheels' angle from it.

In a replay and on a client its front wheels now steer too: they took their angle from the same missing command. A
replay recorded before keeps straight ones.

**Which cars show it.** A steering wheel turns where the model has a `WHEEL` instance: F1 (2000) RVR's Mercedes (all
black on black), F1 (1951) ORM's Fiat, `Panoz_PC`, Shift Street's `Camaro_PC`, HISTORIC GT's `pace.veh`, GTPC's
`lm1982_pag1.veh`. `Hammer_PC` (OWChallenge06 and others), RallyWorld's and Sports Car Challenge's have none: nothing can
turn there, in the game as in the port.

**Measured** (PC build, Brianza_JR, the formation lap, the same instants and camera before and after; s x 270 / 2
degrees, to the right when positive):

| | F1 (1951) ORM, the Fiat | `Panoz_PC` |
|---|---|---|
| Straight line | s 0.0000, 0.0° | s 0.0002, 0.0° |
| Right-hand corner | s +0.1790, +24.2° (front wheels +4.5°) | s +0.2749, +37.1° (front wheels +9.1°) |
| Left-hand corner | s −0.1062, −14.3° (front wheels −2.7°) | s −0.1927, −26.0° (front wheels −6.4°) |
| Parked, before the start and after its service | s 0, 0.0° | s 0, 0.0° |
| Before, in the four cases | 0.0° | 0.0° |

It turns around its hub, between the driver's hands (the `DRIVER` instance does not move, as in an AI car). An instant
replay gives the recorded command, in steps of 1/63 (Panoz: +35.4° and −25.7° at the same instants). Online, a
client draws the command its server sent: at the same session clock, +30.0° on the client for +29.9° on its server
(right-hand corner), straight before. Besides the steering wheel and what it casts or hides, the pictures are the same
to the pixel, an AI car's and the player's own cockpit included.

### The safety car in every session (the game's rule) (10 December 2026, `spec_safetycar.md` §3.3.10)

**Finding** (the author, 10 December 2026, Virtua_LM GTPC at Brianza Grand Prix in a race weekend): the safety car
appeared in the race only; in the game it stands at its place in the other sessions too.

**The game's rule** (`spec_safetycar.md` §3.3.10). The game loads its safety car with the track, not with the race: in
every game mode but the test day, one safety car, made once at the track's load (same VEH, livery and slot 104 for
the whole weekend). At each session's start it is put back at its starting place and parked (AI state 4): outside a
race, that place is always `[AUX]` 1. Its update runs in a race only, so in practice, qualifying and warm-up it stands
there for the whole session, its lights off, in the collision set as in the race.

**Port before**: its car was made at the race's first tick only (`ai_tick.c`, `g_race.race`), its model loaded with a
race's field only (`sc_preload`), and a multiplayer server sent its states in a race only (`race_net.c`).

**Port now**:
- `sc_in_session` (`ai_formation.c`): every session but the test day (the port's only session of kind 0, which only the
  test day mode runs);
- `sc_preload` loads its model with the field of every such session, and the session's first tick parks it on `[AUX]` 1
  (`sc_park_home`), as the race already did. A session change or a restart makes the field again (`ai_start`,
  `form_reset`) and parks it again; its model stays loaded for the weekend (`spin_body_keep`);
- nothing calls it out outside the race (the caution and the formation are the race's, unchanged): it stands with its
  warning lights off, in the cars' contacts by `Safety Car Collidable` as in the race (`ai_traffic.c`); the cars leaving
  their garages drive past it in the lane;
- online: the server's race control carries its states in every session (`race_net.c`), and a client parks it when the
  server says it is in (`ai_net_sc`), in every session;
- replay: the recorder takes it whenever it is in the session (`rp_car`, `rp_entry`), so a practice's replay shows it;
- whatever the number of AI cars (`spec_safetycar.md` §3.3.10: the game's count of safety cars comes from the game mode
  alone): the AI's ticks also run for the safety car alone (`sc_wants_ticks`, from the session's start until its first
  tick has tried to make it, then while it is there; on a client once the server's is there). `ai_update` and
  `ai_general_pass` take it as a field: its tick runs in the player's general pass, the objects' pass then in the AI's
  tick and not around the player's own pass. The first tick's parking, `sc_preload` and a client's `ai_net_sc` no
  longer wait for an AI car. The AI's tables are sized by the session's capacity (`bots_room(ai_opponents_max())`),
  never by the field: slot 104 (`SC_I`) is inside them with no AI car, and the tables sized by the field
  (`draft_update`, `route_reactions`: the field + 2) count the player's car and the safety car in their two. Before,
  with no opponent the port's AI did not step at all: no safety car in any session, nor a caution's safety car in a
  race alone (the caution itself, the steward's, did come);
- its place: as the game (`spec_safetycar.md` §3.3.10, `spec_placement.md` §3.4, §3.5), `sc_place` → `plant` →
  `phys_place_aiw` puts its reference point R (on its CG's axis at the front of its body) exactly on `[AUX]` 1, then
  on the ground under its four wheels. The position the logs give (`| sc ... x= z=`) is the car's origin, behind R by
  the nose's length: the 1.6 m seen between it and `[AUX]` 1. The placement's first step then runs the car's collision
  pass, as the game's general pass runs it on its parked safety car (`spec_contact.md` §16.1 point 4): where its body
  overlaps the track's wall beside `[AUX]` 1 the pass pushes it out. `[AUX]` 1's pitch and roll (0.003 and −0.003 rad
  at Brianza) are left out, as in all the port's placements (`spec_placement.md` §4);
- port tool: each step of `sessiontest` logs `sessiontest safety car: shown, states, at x y z, reference point x y z,
  place x y z` (`ai_safety_car_place`: R beside `[AUX]` 1).

The race is unchanged.

**Measures** (PC build, the installation's root, the AI driving the player's car; words `drive log nopad
track=<track> weather=0 wseed=3 opponents=8 camfix=swing watchcar=sc viewat=9.0,6.0,-16.0,0,0.5,2.0 shotevery=0.5`,
with `session=1` for the qualifying):
- Virtua_LM GTPC at Brianza Grand Prix (`Brianza_ItalianGP`), Practice 1 then Qualifying: `pitcrew: car kind: safety car
  LM1982_pAG1.veh` at each session's load; it stands at (281.27; −247.59), by `[AUX]` 1 (279.89; −248.48), before the
  first garage. The pictures show it parked, its lights off, the player's Porsche 935 (#61) driving past it at 25 km/h
  and an AI car (the BMW M1 of ai4, at 39 s) at 75 km/h, both in the lane beside it;
- OWChallenge06 at Brianza_JR, Practice 1 then Qualifying: its `Hammer_PC` at (281.83; −247.52), the player's rTrainer
  driving past it;
- `sessiontest log nopad opponents=6 track=Brianza_JR rfm=OWChallenge06.rfm`: at every step, from Practice 1 through
  Finish Session, Qualifying, Warmup and the race (before its start, the menu of Escape, the race again),
  `sessiontest safety car: shown 1, states 17, at 281.8 -5.1 -247.5` (17: in the session, parked);
- the race is unchanged: the smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad
  rfm=OWChallenge06.rfm`) keeps the reference's figures at 0 and 2 workers, the rain smoke main's, the harness 32/32;
- the catalogue table (word `catalog`, both roots) is the same before and after, GTPC `LM1982_pAG1`.

**Measures with no AI car** (the same build's words with `opponents=0`, OWChallenge06 at Brianza_JR unless named):
- Practice 1, the player in his car, not driven by the AI (the player's step and its general pass): from the first tick
  `| sc on=0 sh=1 pk=1 ... x=281.83 z=-247.52`; the picture shows it parked at its place, the HUD `POS. 1/1`;
- `sessiontest` (`opponents=0`): at every step, Practice 1 through Finish Session, Qualifying, Warmup, the race, the
  menu of Escape and the race again, `shown 1, states 17, at 281.8 -5.1 -247.5, reference point 279.890 -5.223
  -248.857, place 279.890 -5.229 -248.479`;
- the placement step by step (a print kept out of the branch): `Hammer_PC` posed with its origin at (281.830; −247.144),
  R exactly on `[AUX]` 1 (279.890; −248.479); its first collision pass (1 test, 1 record) moves it by 0.378 m along
  the world's −z only: origin (281.830; −247.522), R (279.890; −248.857). GTPC's Porsche 956 at Brianza Grand Prix:
  posed at (281.266; −247.514), R on `[AUX]` 1, pushed 0.080 m along −z: (281.266; −247.594). The origin stands
  2.36 m (`Hammer_PC`) and 1.68 m (the 956) behind R;
- a race alone (`race laps=8 yellow`, the AI driving the player's car): parked from the first tick; the caution forced
  120 s after the green comes at 130 s, the safety car is called out with the player in the release window, leaves the
  lane and leads him on the track (at 225 s it is at x 323.8, the player 20 m behind it); the pictures show the yellow flag,
  the safety car leaving the lane and leading;
- online on the loopback (two `rfpc`, the host `mphost ... opponents=0`, with `session=1` for the qualifying, the client
  `mpjoin=127.0.0.1:34397 mpname=Client2 mpdl=accept`, the same camera words on both): `session: Practice 1 begins
  (type 1, 0 AI)` then `Qualifying begins (type 5, 0 AI)` on both; the host's and the client's safety car at
  (281.83; −247.52) in both sessions, the client's from the server's states (`ai_net_sc`, `sc_remote_tick`); the
  pictures of the client and of the host, same camera, show it at the same place;
- replay: the instant replay of a practice alone (`softreplay=15,5,8`) shows it parked; the practice's file (`Save All
  Replay Sessions` 1 in the run's profile, `wingshots=10,12,14 wingstudio=20 watchcar=0`) holds it (`replay: slot 104
  Hammer_PC.veh`), and the studio, following it with the swingman, draws it parked at its place.

### An empty SafetyCar line, a track without [AUX] 1 (13 December 2026, public issue 9, `spec_safetycar.md` §3.3.1, §3.3.3)

A player wrote `SafetyCar = ""` in his rFm to have no safety car; the port put one on the main straight, at the pit
exit, in every session. He says the real game shows none, with an empty name or with one the mod does not have.

**The game's rule.** It has no case for an empty name: it takes the first car of the mod's sorted list, as for a name
not found (F1 (2000)'s Mercedes, F1 (1951)'s Fiat). But on a track whose AIW has no `[AUX]` 1, that car stands at the
world's origin, seldom in sight: that is most likely why he saw none. The port parked it at the end of the pit lane.

**As the game now**: without `[AUX]` 1 its place is the world's origin (`track_aux`, `lead_places`), parked, at each
session's start and at the end of its service; it goes in as far as the second pit's stall, then is put there. An AIW's
`[AUX]` places are read by their `LocationIndex`, no longer by their order in the file. With `[AUX]` 1 nothing changes:
in a race of F1 (1951) with a rolling start and a caution, the log's lines of every car are the same.

**Two port choices** (`port.h`, hidden in the launcher):
- `~Empty Safety Car Is None` (the user's decision): a `SafetyCar` line there with no name (`""`, nothing, blanks)
  means no safety car. Without the line, or with a name the mod does not have, the game's rule stays. None of the 28
  rFms read has such a line. Nothing then leads a caution, counts its laps or frees the track: an incident gives its
  local yellow only, as with `Flag Rules` under 2 (`cautions_on`), and `/throwyellow` does nothing. A rolling start's
  formation is led by the first car of the grid. The game itself has no race without a safety car to copy.
- `~Safety Car Starts In The Lane`: called out on a track without its place (a formation, a caution), it starts from the
  end of the pit lane, as the port did before; a track without a pit lane either (MetropolitanExpress) has none, as
  before. From the origin, the game's place, it may have no ground under it or no way to the track, and the whole field
  waits for it: at C1, whose road is 1.8 km away, it never moves and the formation never ends.

**Tries** (F1 (1951) with rFms of its own: an empty line, blanks, no line, a name not found, an F1's name; Brianza_JR and
a copy of it without `[AUX]`). `sessiontest`, Practice 1 to the race: none with an empty line or blanks; with the others
one at `[AUX]` 1, or at the origin in the copy. Races with a rolling start and the caution of the word `yellow`: with
the empty line the field starts behind its first car, no caution, the race ends; in the copy the formation, the caution
and both returns run to their end. Online, a host and a client: no safety car on either. A car outside the `Vehicle
Filter` is not in the mod's list unless its class is `PaceCar` (`spec_shared.md` §1.1.6): the Fiat with the classes
`51_SC,NO_AI` is passed over, with `PaceCar,51_SC,NO_AI` it is taken.

### The places kept in the formation's queue and behind the safety car (port choices) (11 December 2026, `spec_formation.md` §3.5, `spec_drapeaux.md` §3.4.6, `spec_safetycar.md` §3.5)

**Finding** (the author's notes of 7 December 2026, the race and multiplayer list §2): in a rolling start's formation
and under the safety car, AI cars pass each other and the player, and a player cannot always tell which car to stay
behind. Asked: no car passes another in the formation or under the safety car (the players' cars included), a car
speeding up only when it is too far behind its place, and a visual guide to the car to follow. The formation's pace: the
author's decision of 11 December 2026 keeps the mod's (the game's rule: the RFM's `FormationSpeedKPH`, 160 km/h in F1
2000); no pit lane speed.

**The game's rule** (kept; `ai_formation.c` `file_speed`, `law_on`):
- the formation's speed Vf is the RFM's `FormationSpeedKPH` (`formation_vf`; 80 km/h when absent); the safety car leads
  at max(Vf, 0.9 Vp) at most (F1 2000 at Mills_Long: Vf 44.4 m/s, measured at 44.0 m/s at most);
- a file's head behind the safety car: min(V_ref + 0.2 (g - 10), Vf + g - 20), settling 20 m behind it; without it, 2 Vf;
- a follower: the speed its leader will have plus 0.2 of the gap beyond its length + 2 m, and the same law on the car
  its row partner follows, on the 3D distance + 3 m within 50 m (`spec_drapeaux.md` §3.4.6); at most 2 Vf, at least
  5 m/s, smoothed. A car far behind its place speeds up by 0.2 m/s a metre of gap and a car at its place does not: the
  author's "speeding up only when too far behind" is the game's law already, kept as it is;
- under a caution, a car's place in the queue is its queue counter x L + its lap distance in its timing sector
  (`spec_safetycar.md` §3.5.3); at the caution's state 1 the safety car's sector is set to 1 and its counter is frozen.

**What the game's rule does** (measured, the three choices at 0; Mills_Long, L = 3,107.4 m):
- the heads of the two files each settle 20 m behind the safety car, whatever their row partner does; the partner's law
  reads a distance without a sign, so a car beside or ahead of the car it reads takes it for a gap behind. A pole player
  holding 30 m behind the safety car (a careful player: the test pilot `pilotgap=30`) had the second of the grid 10 m
  ahead of him twice (21.9 s and 116.9 s); with the player last, the fourth of the grid went 10 m ahead of the third as
  the heads sped up to the green (121.9 s);
- the safety car waits on `[AUX]` 1 at 3,103 m, 3.4 m short of the line, and comes out through the lane past the AIW's
  start with its timing sector at 1: its place drops by a lap there. The head of the queue then reads the safety car a
  lap behind it and crawls at the law's floor (4.6 m/s, 17 km/h) for some 125 s (from 308 s to the caution's end at 433 to 437 s, at 4.5 to 4.7 m/s) until the safety car has come round to it;
  the cars arriving at 30 m/s close up on the crawling ones.

**A port bug, corrected (no choice)**: a car crossing the line had its place set before its queue counter went up
(`bot_place`, then `line_event`): until its next step, its place was a lap low, and the cars reading it in that tick (its
followers) were at the law's floor for a tick, then took 2 s to climb back (under the caution, the car behind the head
braked from 42.9 to 24 m/s as the head crossed the line). The game reads the place from the counter and the lap distance
whenever it needs it (§3.5.3): the port now sets it again at each change of the counter (`place_again`, `ai_yellow.c`:
the line, the frozen order's correction). It changes the AI only in a formation and under a caution (the only readers of
the place).

**The port's choices** (`port.h`, `port.c`; 1 on the PC and the Vita; hidden in the launcher, a line `~Name=0` in
`rfpc.ini` gives the game's rule):
- `~Queue Places Kept` (`ai_formation.c` `row_hold`, `law_on`): in a formation's two files, the car of a row with the
  later grid place goes at most 2 m ahead of its row partner, from 2 m behind it on: a ceiling of the partner's speed a
  second ahead plus 0.4 of the signed gap along the lap + 2 m, over the law's smoothed speed, while the partner is within
  80 m behind it and is a car to follow (a player out of place is not: `spec_drapeaux_joueur.md` 3.8, too slow, then sent
  to the end of the line by the game's steward). The law on the car the row partner follows keeps the signed gap when
  the car is ahead of that car (the 3D distance only behind it). Tried and dropped: the ceiling inside the smoothed speed
  (a hold while the pole braked left the second's head climbing back at 4 m/s a second while the pole sped away: 14 m
  behind at the green's test, which never passed), and the partner's speed 2 s ahead (out of a turn, the second's car
  ran 6 m/s faster than a pole player speeding up slowly and was 10 m ahead of him). Under a caution, a car out of the
  pits takes its place in its file by its place on the track, not the tail, and its next crossing of the line counts
  (`ai_yellow.c` `file_place`, `line_count`; below);
- `~Safety Car Pickup` (`ai_formation.c` `sc_lap_seam`, `ai_tick.c`): under a caution, while the safety car's timing
  sector is the 1 the caution set, its place stays continuous when its lap distance passes the AIW's start: its counter
  goes up by a lap, so the queue follows it at once. With it, the head settles 20 m behind it from its exit on. A car
  out of the pits under the caution takes the safety car's counter (0 in the game);
- `~Formation Guide` (`race.c` `race_follow_mark`, `hud.c` `follow_mark_draw`): in the formation and under a caution,
  while the player drives in the queue, a green chevron pointing down over the car he must follow (the safety car when
  he heads the queue behind it): the car the game's "Stay Behind" message names (`ai_queue_view`). Its size falls with
  the distance as the vehicle labels' (40 x 24 pixels of the 600 at 3 m, half at 400 m), its tip above the vehicle
  label's name, shown from 3 to 400 m inside the picture's margins, whatever `Display Vehicle Labels`; never in a
  replay or while the AI drives the player's car. On an online client the car is the one the server's race control
  names (below).

**What a player sees**: the formation and the safety car at the mod's pace, as in the game; no AI car of a later grid
place drives past him in the formation while he keeps to his place; the safety car picks the queue up at once (no
crawl at 17 km/h behind a car a lap away); a green chevron over the car to follow.

**Proofs** (Mills_Long, F1 2000 RVR, 15 AI, a rolling start `form2`, 4 laps, a caution `yellow`; the player's car driven
by the test pilot holding 30 m behind the car it follows, `mppilot=200 pilotgap=30`, the AI driving it from 126 to
262 s; the queue's watch `formwatch`: a pass is a car coming from behind to more than 5 m ahead of a car of a lower rank
on the track, within 200 m (a car coming within 200 m from farther ahead is a car a lap away), a row a car 10 m ahead of
its row partner of a better grid place; a car standing under 3 m/s passed, and the player's car out of its place
passed, are told apart; a car that joins the queue or moves down it passes nobody; the watch of a caution ends at its
green):

| Race (the choices) | The player | Formation: passes, rows (a car 10 m ahead of its better partner) | The green | Caution: the head behind the safety car out of its lane | Caution: AI cars passing AI cars |
|---|---|---|---|---|---|
| the game's rule (0) | pole | 0 (2 past the player standing at the green's test, 121.3 s); 1 (ai0 10.0 m ahead of the player at 21.9 s) | 122.88 s | reads it a lap behind: 4.6 m/s (median) from 308 s to the caution's end (423 s) | 7: 1 past a car that spun, 5 past cars crawling at the law's floor, 1 by a car out of the pits (see below) |
| the port (1) | pole | 1, past a car that had spun (ai7 at 107 s, 6 more past it standing); 0 | 124.67 s | 19.7 m on average from 370 s (3.6 to 26.5 m) | 1 (ai13 past ai14 at 372.0 s, see below) |
| the game's rule (0) | last | 0; 1 (the fourth 10.0 m ahead of the third at 121.9 s, the heads speeding up to the green) | 122.67 s | a lap behind, 4.6 m/s (median) from 307 to 414 s | 1 (ai14, out of the pits: past ai12 at 30.2 against 6.5 m/s, 414.2 s) |
| the port (1) | last | 0; 0 | 123.02 s | 21.9 m on average from 330 s (19.2 to 29.7 m) | 0 |

In the formation the safety car led at 43.6 m/s at most (Vf 44.4 m/s), the heads 21.4 to 21.8 m behind it on average
(29.4 m with the pole player holding 30 m; the first races of 11 December, before the pit exit's change below, which
does not touch the formation). Under the caution the passes of the player's car are the test pilot's: too slow behind
the queue, the game's steward warns it, sends it to the end of the line ("Driving Too Slow: Moved To End Of Line"), and
the cars then pass it as the game lets them. Before the final law of the row (the ceiling held from 2 m behind the
partner on, and the partner's speed a second ahead), the race with the player last and the choices on had no green
(the second's head 14 m behind the pole at the green's test); with it, 123.02 s. In the pole race with the choices on,
from 330 to 370 s the queue's head was two cars a lap down (ai8 and ai7, the car that spun in the formation) until
their line gave them the queue's status 10 (no head in the watch's lines meanwhile).

**A car out of the pits under the caution: a port bug, corrected.** The first races (choices on) had 8 passes by two
cars that stopped during the caution before the safety car came out (ai7 at 264 s past 6 cars at 53 to 69 m/s, ai12
twice). The game's rule (`spec_safetycar.md` §3.5.1): the car comes out with a queue counter of 0 (-1 when it comes out
200 m or more ahead of the safety car while it leads), at the tail of the queue without the status 10, and its next
crossing of the line is taken back as any car's out of the file. With the safety car's counter moved up a lap by
`~Safety Car Pickup`, a counter of 0 is a lap behind the queue at once: the cars it came out ahead of take it for a car
they lap (`spec_peloton.md` §4.13: the state 22, overtaking under the caution at 0.8 Vf at least) and pass it, the cars
beside it with them; at its next line its crossing is taken back and it reads the car it follows a lap farther, so it
runs at 2 Vf through the queue. The port now gives it the safety car's counter (`ai_yellow.c`, the pit exit: -1 the
same; the safety car's stays 0 in the game, so nothing changes there with `~Safety Car Pickup` at 0) and, with
`~Queue Places Kept`, its place in its file by its place on the track (`file_place`: behind the last car of the file
whose place is ahead of its own) and its next crossing kept (`line_count`). In the two races of the table with the
choices on, the 11 cars out of the pits under the caution (1 in the pole race, 10 with the player last) joined the file
behind the car before them on the track and passed nobody; with the player last, no AI car passed another.

The pass of ai13 past ai14 in the first race with the player last (378.2 s): ai1, out of the pits with its counter a
lap off, sat beside ai14 and just ahead of ai13; later in the queue's order, it made ai13's traffic read a car it laps
(`spec_peloton.md` §4.13) and switch to the state 22, at 35.5 m/s (0.8 Vf) at least, while ai14 ran at 17.7 m/s behind
the safety car at 16.7 m/s. The A values at the switch (ai14 27, ai13 at 26.6 m/s) rule out the other trigger (0.6 A
against the other's A). The same car a lap off: gone with the correction.

What is left, the game's rules (not changed here):
- with the choices on (the pole race, 372.0 s): ai12, broken against a wall at 297 s (its mechanical failure: 6 m/s),
  held four cars behind it at the law's floor for 75 s; as a car joined the queue, the game's t* (`spec_tick.md` §4.3
  and the state 21 of its table: Vf for 2 s after the last entry into the queue while the law is under it) let them
  speed up, and ai13 went past ai14 (20.6 against 5.2 m/s) before the full-width marks of the cars ahead slowed it
  (`spec_tick.md` §4.3; the mark's cut, v - (v - vm - 1)^2 / v, is a soft one);
- with the choices at 0: the crawl behind a safety car read a lap behind (`~Safety Car Pickup` at 0, above): the cars
  whose followed car is read as passed follow the leader and crawl at the floor, the others drive on and pass them (5,
  311 to 359 s); a car out of the pits whose crossing is taken back (§3.5.1: ai6 at 416.3 s, ai14 at 414.2 s); a car
  that spun (ai14 at 284 s, 2 rad off its path, 1.2 m/s: ai12 past it at 287.6 s), which the game lets the cars pass.

The guide's pictures (a race with the player 8th on the grid, the test pilot driving, cockpit, 1280 x 720, 20, 35, 50,
65 and 80 s): the chevron over the car the message names ("Stay Behind Giancarlo Fisichella"), above the names of the
vehicle labels, smaller far away.

**Online** (11 December 2026, the author's request: the guide on a client too; `docs/MULTIPLAYER.md`, "The car each
driver follows (11 December 2026)"; protocol 24). The first try (a host and one client, Mills_Long, F1 2000, 5 AI, a
formation behind the safety car, the client 7th of 7) put the client's chevron over the safety car: the queue is the
server's, the client's own holds its car alone, and the server sent no driver the car he follows (no "Stay Behind"
message reached the client either). Now the server's race control sends each remote driver the car his steward has him
follow (`NET_EV_FOLLOW`, `net_race.c` `host_follow`; the safety car for the head behind it); on the client the
message, its reminders and the chevron name that car (`race_net_queue_view`; `race_stewards.c` `stay_behind`,
`race.c` `race_follow_mark`).

**A port bug found on the way** (`ai_formation.c` `files_make`): the server left every remote driver's car out of the
formation's files, whose cars are taken on their grid slots by their state, and a remote car's state is its own
machine's (on the track), never the grid's: the server's queue held the host and the AI alone (6 cars of 7), and an
AI car behind a remote car followed the car before it. spec_formation §3.3 puts every car in the files by its
place, the player's like the others; the server now puts a remote car on its slot there too (a client keeps its own
car alone: its queue is the server's). Offline nothing changes (no remote car).

**What is left on a client**: its own rules of the queue (the warnings "Driving Too Slow", "Driving Too Slow Under
Yellow", the move to the tail, the passes' penalties; `race_stewards.c` `queue_judge`) still judge its car against its
own queue, which holds its car alone with the safety car ahead: in the tries, "Warning: Driving Too Slow" while it kept
its place behind its car. Their reminder now names the server's car; the rules themselves are for another task
(`docs/ROADMAP.md`).

The test words: `formwatch` (the queue's watch, `ai_formwatch.c`, its lines in `log.txt`), `pilotgap=G` (the test pilot
`mppilot` holds G m behind the car it follows in a queue, `race_net.c`). The AI's parallel passes (`phys_ai_ahead`,
`tools/simscan.py`) reach none of the functions changed (58 functions reached, no write).

### AI: RallyWorld retirements, suspension of the game's model, jacks, retirement status (16 November 2026, `spec_ia_suspension.md`)

**Finding** (user): with the RallyWorld cars, 9 AIs out of 12 retire within 3 laps at Brianza_JR, and at Lienz_GP (Lienz2006) 9 to 10 out of 12 "go off" in the first corners. Reproduced on PC at the base 57b98e9: 8 retirements out of 12 at Brianza_JR, 10 out of 12 at Lienz_GP, **all** failures ("Engine" except one "Suspension"); the car that "goes off" is a car that retires (it aims 5 m beyond the edge and stops).

**1. Cause: the game's rule, with the mod's engines.** Read again in the exe (`spec_ia_suspension.md` §1): an AI's engine timer loses, on top of the time that passes, dt × boost notch × `BoostEffects[2]`; the notch is the index of the setup's `EngineBoost` setting, the file's value is read as it is. 68 of the 99 RallyWorld engines write `BoostEffects=(…, …, 1)` with a notch of 1 to 9: their timer wears 2 to 10 times faster (FBMW07: × 1.052). With the profile's `Failure Rate` 2, it is also divided by s (9 for 5 laps at Brianza_JR, 13.5 for 3). A "Hillclimb 4x4" engine (`LifetimeAvg` 9,000 s, notch 9) then lasts **100 ± 44 s** of green in a 5-lap race, a RallyCross engine at Lienz_GP 183 ± 104 s. The port already did this computation (`phys_ai_failures`); there was nothing to fix and **nothing is stuck**. Proof by the test: the same races with `QUICK Failure Rate="0"` in the test's copy of the profile: 12 finishers out of 12 at both tracks (base), no failure. The classes without boost wear (GrA5, R3, R4…) already finished (20 out of 20 at Brianza_JR, "Ground of the AI's wheels"). The real game has left no RallyWorld race result of more than a few seconds in `UserData/LOG/Results`: the proof is the reading of the exe.

**2. The AI's corner like the game** (`spec_ia_suspension.md` §2 to §5; `physics_ai.c` `ai_rates_now`, `step_ai`). What the port did in its own way and now does like the game's pass (`sub_597FB0`, `sub_592930`, preparation `sub_5A1630`):

| Element | Before | Now (the game) |
|---|---|---|
| Wheel point and radius | wheel centre of the 3D model, compression = model radius − distance + a static load offset | point under the CG at the CG's height + `RideHeight` − `Radius` of the TBC + static sinking (dry weight / stiffness of the full series); compression = effective radius − distance; the model's radius is now used only for the drawing (`Wheel.x`) |
| Effective radius | set to its rest value at each placement | set when the tyre is fitted at 0.98 × (`Radius` + 50 × `RadiusRPM`/`Radius`), kept by the placements, relaxed by a quarter per call |
| Springs, dampers | × motion ratio² when `AdjustSuspRates` = 0 (440 installed HDVs), thresholds ÷ ratio | without the motion ratio; + `SpringRubber`, + half of the third springs and dampers; thresholds −`BumpStage2` and −`ReboundStage2` as they are |
| Wheel in the air | negative compression kept (damper peak at landing) | kept compression set back to 0; after a placement, no compression change read for one call |
| Load | floor at 0 | without a floor (a fast rebound pulls the body towards the ground, the tyre gives nothing) |
| Bars | difference of the compressions × stiffness, bounded so as to give no negative load | difference of the (spring share × n_y × compression) × stiffness, capped at the smaller of the two loads |
| Bump stops | none | one per axle: below the threshold (`Packer`, `BumpTravel`), e × (c₁ + c₂ × min(e; 1 cm)) on both wheels, on the average of four passes |
| Undertray | spring, damper and friction at the four corners (`undertray_contact`, `UNDERTRAY_REACH` 0.3 m, an element of the port) | **removed**: the body meets the track only through its feelers at 40 Hz, as in the game |
| Position correction (40 Hz) | reset the kept compression | touches only the body |
| Suspension failure | +5 cm of compression (the corner went up) | the wheel point goes up by 5 cm (the corner sags) |
| Inertia of a wheel | `SpinInertiaAI`, otherwise the player's wheel + disc | 2 × `SpinInertiaAI`, or 2 × `SpinInertia` |
| Brakes | `BrakeTorqueAI` wheel by wheel | the two `BrakeTorqueAI` of the axle if both are > 0, otherwise its two `BrakeTorque` |
| Tables: front share of the roll | (average half stiffness + bar) × track² | track × (bar + stiffnesses of the two wheels) × weight share of the axle (`sub_598D90`) |
| Engine timer | boost and ram term only if it is positive; the AI's ram zero | term removed whatever its sign; intake speed of the AI (wake × `RamDraftMult` − speed) |

**3. The AI's pit jacks** (`spec_ia_suspension.md` §6; `ai_pits.c` `jack_lifts`, `physics_state.c` `phys_ai_jacks`). An AI served at its stall is no longer frozen: its physics runs, brake on, and the ground of its wheels is raised from 0 to 0.096 m in 0.6 s according to the game's schedule (`sub_563220`): front axle from 0.2 s to `TireTime[0]`, rear axle from `TireTime[1]` − `TireTime[0]` + 1.0 s to `TireTime[1]`; right side then left side for the lines per side or per wheel. Seen on the AE86 (`TireTime` 11 and 23 s, front and rear tyres): nose raised from 0.2 to 11 s (origin +4.6 cm, pitch 0.041 rad), rear from 13 to 23 s, car stayed on its stall. The player's schedule (`race.c`, "one side then the other") is not that one: it remains to be aligned (outside the scope of this work; the law is in §6 of the note).

**4. Retirement: when the status goes to 2** (`spec_ia_suspension.md` §7; `ai_traffic.c` `bot_removal`, `ai_pits.c` `begin_stop`, `ai_steps.c` `retire_check`).
- In a race, an AI that retires leaves the road and stops; it stays there, **still racing for the monitor**, until the deadline of `Vehicle Removal` (30 s without moving), which records the retirement (status 2, the car's reason) and sets it in its garage. Before, the port put it away as soon as it stopped. Outside a race: garage as soon as it stops, as before.
- `Vehicle Removal` did not leave aside, in the game, a car in the middle of retiring: the port does not either; mechanical state 2 is set only near the track.
- Gearbox stuck (gearbox failure of the AI): pit request at the 5 s checks more than two laps from the end; the race ends at the stall, reason "gearbox". Before, the car was repaired and set off again, gearbox stuck.
- AI that has finished, still for 15 s within 2.2 m: failure smoke off and, in a race, driver out of the car (`ai_driver_out`; the port does not draw a separate driver: the state is kept for the drawing).

**Measurements** (windowless PC, copy of `rfpc` 9a02791, submodule on this work or on 57b98e9 for the base; `race drive log steps=1 nopad`, sound at 2 %; laps from the `aiN` lines of each second):

| Test | Base 57b98e9 | Now |
|---|---|---|
| Brianza_JR, profile RALLYWORLD4 (Hillclimb AIs), 12 AIs, 3 laps | 4 finishers, 8 "Engine", put away as soon as they stopped | 4 finishers, 6 "Engine" and 1 "Accident" recorded by `Vehicle Removal` 30 s after the stop, 1 car upside down still at the side; average best lap 50.2 s |
| The same, `Failure Rate` 0, 5 laps | 12 finishers; median lap 52 s | 11 finishers, 1 "Accident"; 54 s |
| Lienz_GP, Lienz2006 (RallyCross AIs), 12 AIs, 2 laps | 9 "Engine", 1 "Suspension", 1 "DNF" | 9 "Engine", 1 "Suspension", 2 finishers |
| The same, `Failure Rate` 0, four draws (`seed=`) | 12, 9, 7 and 7 cars finished in the time of the test; 0, 207, 279 and 105 `CrashRecovery` resets | 6, 11, 10 and 7; 1, 0, 1 and 753 |
| Jacksonville500, NSCRS06, 20 AIs, 8 laps | 19 finishers, 1 "Engine"; median lap 58 s, average of the best 56.95 s | 19, 1; 57 s, 56.35 s |
| Orchard_Lake_Oval, NSCRS06, 20 AIs, 10 laps | 19, 1; 51 s, 49.95 s | 19, 1; 51 s, 50.05 s |
| Brianza_JR, OWChallenge06, 20 AIs, 5 laps | 20 finishers; 55 s, 54.65 s | 20; 56 s, 55.15 s |
| Mills_Long, SRGrandPrix05, 12 AIs, 3 laps | 10 finishers; 114 s, 113.7 s | 11; 114 s, 112.2 s |
| Toban_Long, SRGrandPrix05, 12 AIs, 3 laps | 9 finishers (3 failures); 137 s, 136.8 s | 8 (4 failures); 141 s, 138.3 s |
| Brianza_JR, AE86CLUB, 12 AIs, 4 laps | 12 finishers; 59.5 s, 59.0 s | 12; 60 s, 58.9 s |
| Brianza_JR, AE86CLUB, 8 AIs, fuel and wear × 7 (pit stops) | 28 stops in the test | 25 stops, cars raised then set off again |

After the move onto rfvita 64b4885 (sound of the cars; `rfpc` 024529e), the ten "now" tests give the same results to the figure, the harness the same 32 outputs and the `simlog` stays identical between `workers=0` and `workers=2`.

Reading: the lap times move by −1.5 % to +1.5 % depending on the series (inertia of the wheels doubled: acceleration a little slower, 32.2 instead of 32.7 m/s after 10 s for the Hammer; springs without the motion ratio; roll share of the tables). Lienz_GP with the RallyCross cars stays chaotic **in both** versions (cars that spin in the same chicane, that leave the ground mesh and that `CrashRecovery` resets in a loop): the number of finishers depends on the draw, not on this work. Two driving defects seen on the way, already in the base, not settled here: (a) at Orchard_Lake_Oval, in formation, the cars leave the pit lane in first gear on the rev limiter and weave (± 0.5 rad); once in five in the base, three times in five now, the leader of the queue spins and the green comes 40 s later; (b) at Lienz_GP the RallyCross cars (4-wheel drive) lock the rear under braking, shift down too early and reach the chicane in first gear on the rev limiter.

**Harness**: `sim.exe wall` unchanged (`highest origin after the hit 0.183 m, 7 impacts, engine dead 0, final x -222.42 (wall -252.4)`). Against `refs_base` (57b98e9): 20 outputs identical, 12 changed: the modes of the AI (`aibrake`, `aicap`, `aicap_nsc`, `aicap_rt`, `aispin`, `aispin_ae`, `aistatic`, `drive`) and four modes whose run-up is taken with the AI's model (`collide`, `collide_rt`, `hit3nsc`, `slow_rt`: arrival speed −20.62 → −20.61 m/s). `aistatic`: the body rests 1 cm lower (half the tyre's deflection, like the game), same loads (4,254 / 4,254 / 3,776 / 3,776 N); `aicap` Hammer 9.42 / 9.42 / 9.40 m/s² for a table at 10.36 / 10.14 / 9.95 (ratios 1.100 / 1.075 / 1.059; before 1.105 / 1.079 / 1.064).

**Step E**: `simlog` identical to the byte between `workers=0` and `workers=2` (Jacksonville500, 40 AIs, 1,228,237 lines; Brianza_JR RALLYWORLD4 with retirements and `Vehicle Removal`; Brianza_JR AE86 with 25 pit stops and their jacks, 359,613 lines); `tools/simscan.py query phys_ai_ahead` (without `track_ground`, the query of the steps' thread): 31 functions, no write, reads: the constants and `g_ai_tire_model`, `g_ambient_air`, `g_loaded`, `g_pace_skill`.

**Cost**: the AI's passes cost less (four ground probes fewer per pass). PC, work of the threads per frame: 0.055 → 0.047 ms with 20 cars (Jacksonville500), 0.043 → 0.029 ms with 12 (Brianza_JR AE86), 0.063 → 0.043 ms with 20 (OWChallenge06). Vita3K (Brianza_JR, the profile's series RALLYWORLD4, 12 AIs, one worker thread, `race drive log track=Brianza_JR opponents=12 laps=3`, the same words as the measurement of "Ground of the AI's wheels"; averages of the blocks with 10 cars or more): work of the AI's passes on the worker thread 0.156 → 0.091 ms per frame for 11.3 cars; steps' thread: parts of `prof ai` 0.236 → 0.243 ms, `prof phys` (player, code unchanged) 0.73 → 0.77 ms, step 1.62 → 1.63 ms per frame (noise of the emulator). No slowdown. A car served in the pits now does its passes (one or two cars, for the time of a service).

**Files**: `physics_ai.c` (`ai_spring_even`, `ai_wheel_rate`, `ai_rates_now`, `step_ai`, `ai_radius_mount`, `ai_roll_front`, `phys_ai_jacks`, `phys_ai_box_stuck`, `phys_ai_effects_off`; `undertray_contact` removed), `physics.h`, `ai_pits.c` (`jack_lifts`, `begin_stop`, `bot_removal`, `retire_check`, `ai_driver_out`), `ai.h`.

**Open, with the reason** (`spec_ia_suspension.md` §8):
- ~~drag of the AI according to its heights (`BodyDragHeightAvg` / `Diff`) and its own lateral and vertical drags~~: ported on 16 November 2026 (night), "AI: aerodynamics (the game's rule)";
- front/rear split of the torque of a four-wheel-drive AI (two coefficients not read again; the port keeps a quarter per wheel);
- sparks of the AI's floor and driver out after the finish: on the drawing's side;
- jacks of the player: schedule of §6 to apply in `race.c`;
- the two driving defects above (rev limiter in first gear at the pit exit of Orchard_Lake_Oval; braking of the RallyCross cars at Lienz_GP): the gearbox law and the brake pedal follow the notes, the cause is not found;
- ~~the port's ground has fewer triangles than the game's HAT~~: **done on 16 November 2026**, the port builds the game's HAT (32,531 triangles at Brianza_JR, identical to the byte to the game's file): see "Curved ground (the game's rule)".

### AI: setups of the cars, keys of the AIW, speed compensation, what remains of the model (the game's rule) (16 November 2026, evening, `spec_ai_physics.md` §6 to §12)

**Setup of an AI** (`sub_5BC880`, `sub_5B91C0`, `sub_5BBAD0` as landmarks; `ai_field.c` `ai_setup_file`, `physics_load.c` `phys_def_load_setup`, `garage.c` `garage_vehicle_setup`, `garage_fixed_setup`).
- At each session, when the cars load, the game chooses the setup file of each AI:
  - with `Fixed Setups` and `Fixed AI Setups`: the fixed setup of the track and of the vehicle's class in `FavoriteAndFixedSetups.gal` (the same choice as for the player, with the class of the AI's `.veh`; a file that has gone removes its entries), otherwise that of the HDV;
  - otherwise `<SettingsFolder>.qual.svm` (practices 3 and 4, qualifying) or `<SettingsFolder>.race.svm` (the other sessions), then `<SettingsFolder>.svm`, searched from the folder of the `.veh` up to `VehiclesDir`;
  - otherwise `UserData/` + `SettingsAIQual` (those three sessions), `SettingsAI` or `SettingsCopy` of the GDB; an absent file leaves the HDV's setup.
- The file is read like the player's, in "setting" mode over the HDV's setup, before the car's preparation. One definition per HDV, upgrade levels and setup file.
- **An AI never takes the setup of the player's garage**: an AI of the player's vehicle now has its own definition. Before, it was a copy of the player's car, with its setup. The autotest journal gives the choice (`ai vehicle … setup veh .svm`, `setup UserData/Brianza_JR.svm (absent)`…).
- On the installation, only a few car folders have a file (`FormulaIS/Season_2006`, `rTrainer`, `Rayzor`, `Rhez/2006Rhez`, `Venom`). None of the `SettingsAI` files exists in `UserData`: elsewhere, the HDV's setup, as before for a vehicle other than the player's.
- Tests: race at Brianza_JR (smoke) identical to the byte to 4784b09; Lienz_RHC (Lienz2006): the Rhez of the same vehicle as the player takes `Rhez/2006Rhez/Lienz_RHC.svm`, the Venom `Venom/Lienz_RHC.svm`; `workers=0` and `workers=2` identical.

**Keys of the AIW** (`sub_41CFE0`).
- `InsideAdjustment`, `OutsideAdjustment`, `SpeedOffset` and `RaceQualRatio` are read and never read again: without effect in the game, nothing to port.
- `LeftHandedPits` chooses the side of the animated pit crew (script `LEFT` or `NORMAL`); the game recomputes it from the player's stall when the player has one. It serves only the animated crew, which the port does not have (work item of the pits).
- `PitExtensionsStart` (Jacksonville500 only) excludes the extension points of the lane from the geometric attachment of the pit points and from the replacement in the lane. The port does neither (it follows `WP_PTRS`): nothing to port.
- `wp_cheat` / `wp_test_speed` are never read again, neither in a race nor in learning.

**Speed compensation**: `Speed Compensation` and `Speed Comp Dist` have no reader in rFactor 1.255. They are only copied between the PLR, the game modes and the championship: the port keeps the menu's value and does nothing with it, like the game.

**Landmark of the safety car** (`sub_482FD0`, `ai_yellow.c` `sc_ref`): the game compares the car's lap distance with X − 100 m. X is a float that nothing writes in the exe: 0, the timing line. The car is "at the landmark" in the last 100 metres of its lap. The window of the extra lap takes `AIRaceTimeMid` (GDB) × Vf × 1.25, 200 m at least; no installed GDB has this key. The port took X at the pit lane entry. Brianza_JR, `yellow` test: the safety car, released from the lane just before the line, has to do one more lap before the pits open (state 4 at step 21,060 instead of 14,340). The green flag falls at the same step (21,300), it depends on the laps. Smoke: only the telemetry field `ref` changes: the car parked in the lane is in the last 100 metres of the lap.

**Replacement in the pits** (`sub_41AEE0`, `sub_4322E0`, `ai_formation.c` `pits_at`, `road_out`): the game keeps the nearest point, if the position is on its route. Otherwise, it takes the point whose route is the least overstepped, among those within that overstep + 30 m. The overstep counts the side (`wp_width`), the going beyond half the way to each neighbour, and the height above the point's plane minus 3 m. The port took only the nearest one.

**Four-wheel drive of the AI** (`sub_5A1630`, `sub_597890`, `physics_ai.c` `ai_driveline`): each front wheel receives (1 − `RearSplit`) / 2 of the torque, each rear wheel `RearSplit` / 2, instead of a quarter each. The RallyCross cars have 0.55: 22.5 % per front wheel, 27.5 % per rear wheel.

**Sleep and engine cut of the AI** (`sub_5A1290`, `sub_598880`, `sub_595500`, `sub_42B5B0`; `physics_ai.c` `ai_call_passes`, `ai_driveline`, `physics_collision.c` `coll_move`, `physics.c` `place_core`; `ai_steps.c` `retire_check`; field `PhysInput.ai_engine_cut`).
- The 1/40 s call does nothing when the engine is stopped, the brake at 1, without a placement or a collision correction since the previous call, and the speed, rotation and accelerations of the last pass are almost zero.
- The AI's stopped engine stays stopped: without fuel, it comes back down to 0 through its closed torque; nothing goes to the wheels; a placement restarts it at idle.
- In a race, the 5 s check of an AI that retires cuts its engine; stopped at the side, brake on, it falls asleep until `Vehicle Removal`. Before, the engine stayed at idle and the car was integrated at each call.
- The cut goes through the call's command: it is applied at the start of the car's passes, on the thread that does them. Brianza_JR RALLYWORLD4, 12 AIs, 3 laps: the broken cars roll with the engine cut up to the side; `simlog` identical between `workers=0` and `workers=2`.

**Longitudinal coupling of the AI's tyre** (`sub_592B30`, `physics_ai.c` `ai_tyre`, `step_ai`): the body receives along the wheel F_y × (lateral slip / max(speed of the contact; 13)) × (1 − peak of the player / peak of the AI) in addition to F_x. The wheel's rotation does not take it into account, and the term is zero for a wheel held by its anchor. With the PLR's mix of 0.4, the player's peak exceeds the AI's: the term pushes the AI forwards in corners.
- Harness: `aicap` Hammer 9.68 / 9.65 / 9.65 m/s² for a table at 10.36 / 10.14 / 9.95 (ratios 1.070 / 1.050 / 1.031; before 1.100 / 1.075 / 1.059); NSC 1.278 / 1.150 / 1.128 (before 1.295 / 1.173 / 1.150); rTrainer 1.100 / 1.077 / 1.081 (before 1.107 / 1.085 / 1.089). The physics comes closer to the AI's tables.
- `aibrake`, `aispin`, `aispin_ae`, `drive` move by hundredths; `wall` and the 25 other outputs are identical.
- Smoke Brianza_JR: the AIs move from the first second (the term acts even at walking pace); the laps stay at 51–53 s as before.

**Third trajectory pass** (`sub_432BC0`, `sub_425CC0`; `ai_lines.c` `line_radius`, `geo_point`, `ai_drive.c` `reach_range`).
- For each point, the game computes the corner radius of the racing line: the perpendiculars to the direction of the point and of the next one, drawn through their line points, cross at P; the radius is the shorter of the two distances to P.
- The radius is computed again with the wet trajectory, 20 points per frame.
- The controller's waypoint step takes its reference speed from it: the car's table speed at that radius × pace, 70 m/s at most. The port took the profile's speed, which also holds the braking before the corner.
- Smoke: only the bounds of the reachable range move (by a tenth of a metre); laps unchanged; `simlog` identical between `workers=0` and `workers=2`.

**Open, with the reason** (`spec_ai_physics.md` §14, which gives what the exe says about it):
- ~~adjustment of the AIW's lines (`sub_41E7A0`)~~: ported on 16 November 2026 (night), with the geometry of the game's points ("AI: geometry of the corners and adjustment of the lines");
- ~~aerodynamic preparation of the AI (`sub_5A1630`)~~: ported on 16 November 2026 (night), "AI: aerodynamics (the game's rule)";
- ~~defect of Orchard_Lake_Oval~~: established and ported on 16 November 2026 (night), "AI: rolling start from the pit lane (the game's rule)";
- ~~defect of Lienz_GP (RallyCross)~~: taken up again on 16 November 2026 (night), "AI: engine braking at idle and lock-ups of the RallyCross cars (the game's rule)".

**The player's jacks** (`sub_563220`, `spec_ia_suspension.md` §6; `race_pits.c` `pit_update`, `physics.c` `phys_set_jacks4`).
- The player's service follows the AI's schedule: front wheels from 0.2 s up to `TireTime[0]` (four tyres or front axle asked for), rear from B − A + 1.0 s up to B (four tyres or rear axle), left ones from B − A + 0.6 s up to B, right ones from 0.6 s up to A, each from 0 to 0.096 m in 0.6 s; nothing after the tyre part of the service, nor without tyres.
- Each corner has its lift (points `FLUndertray` to `RRUndertray`). Before, one side then the other at each service, tyres or not.
- `pittest` test (Brianza_JR): front and rear lines asked for, front raised at 1 s, all four at 2 s, everything set down at 6 s (A = B = 5.5 s, end of the tyre part 6.51 s); the `pittest` line of the journal gives the lines asked for, the end of the tyre part and the four lifts.

### AI: geometry of the corners and adjustment of the lines (the game's rule) (16 November 2026, night, `spec_ai_physics.md` §15)

**What the game does.**
- **Geometry of a point** (`sub_41C290`): for line E (and the inner and outer ones), the line points of the previous point, the point and the next are set on the ground (the game's search, 1 m above, the triangle of the point's last search first). The ground under the point gives the normal n, corrected by two probes 0.71 m on either side of the chord when the ground there leans by more than 8° otherwise. In the frame (across L = n × chord, n, along F), the circles through the three points give the lateral and the vertical curvature, and gravity its three components; the point's grip is that of the material under it (0.65 `Dry` + 0.35). The AI's cornering speed, braking and traction read them (`sub_59A3F0`, `sub_59A800`, `sub_59A920`): speed factor × the point's grip, gravity along the line.
- It is done when the AIW loads and at each profile build, on the dry line; the wet trajectory does not redo it.
- **Adjustment of the lines** (`sub_41E7A0`), at the start of each profile build: for each pass of `Auto Line Smooth` (1 by default: the dry line; 2: the inner one locked), the points of the main loop from the slowest to the fastest (their cornering speed with the tables of the car being built), each tried from −4.5 to +4.5 cm by centimetre; a trial is kept when the smallest cornering speed of the point and its two neighbours strictly exceeds the best. A locked line stays where the file put it.
- **Builds**: when each session loads, one per vehicle type (the player's car apart), in race mode; at the first session of an AIW, first the player's car in reference mode; then each time the player takes the track, the player's car in reference mode. The moves add up as long as the AIW stays loaded.

**What the port did.** Its own geometry (horizontal curvature of the line points, slope towards the next point, normal and perpendicular of the AIW, redone with the wet trajectory), without the ground's grip; and a smoothing when the AIW loaded, only once, by the smallest maximum curvature, in the order of the points.

**What the port does now** (`ai_lines.c` `curv_point`, `circle_curv`, `curv_room`, `line_smooth`, `lines_build`, `ai_field.c` `bh_build`; `track_aiw.c` `track_line_move`, `track_lines_serial`). The geometry of each point is kept as long as the AIW stays loaded (like the fields of the game's points); the builds when the session loads (`bake_speeds`, flag `g_build_lines`), the player's car without a lap estimate and `ai_brake_help_build` (the player takes the track) adjust the lines then redo the geometry, the wet mix, the lengths and the free road. The braking walk reads the geometry of the line being followed (inner or outer in a queue). The Brake Help profile of the start of the session stays a port choice (reference mode, without moves). The journal says it on the `ai aiw` line: `lines: N builds, M points moved, T ms`.

**Tests** (PC, Brianza_JR, 9 rF3 AIs of 2006).
- Points 74 to 93 (the corner after the first straight): the peak curvature goes from 0.0289 to 0.0268 (point 87), from 0.0250 to 0.0237 (point 85), from 0.0206 to 0.0167 (point 91); the entry tightens by 4.5 cm per build. Three builds (reference, player, type of the AIs): 304 point moves.
- Race of 4 laps (`race drive log laps=4 track=Brianza_JR walldrive simlog steps=1 nopad`): everyone finishes, the winner in 3:31.80 instead of 3:33.52 (−0.43 s per lap), the same first three.
- Cost: 13.5 ms on the PC for the three builds (622 points). Vita3K (VPK of the branch, Brianza_JR, RALLYWORLD4 field of 12 AIs: 12 builds, 11 vehicle types and the player's reference): **315.5 ms at loading**, 1,090 moves, about 26 ms per build of 622 points; the player's taking the track does one more. On the longest track (Lienz_GP, 1,648 points) with as many types, of the order of 0.85 s at loading: no port choice, the session's loading holds it. The console gives its own figure in the `ai aiw` line of the journal (`lines: … ms`). Race launched afterwards in Vita3K: the 12 AIs racing, cornering speeds in cache without a difference (`prof ai`).
- Smoke: the `sim` lines of the AIs change from the first step (curvature of the point); the player's car does not depend on it.

### AI: aerodynamics (the game's rule) (16 November 2026, night, `spec_ai_physics.md` §16)

**What the game does** (`sub_5A1630`, `sub_593820`; elements `sub_5A9AA0`, `sub_5AA390`, `sub_5AA430`, `sub_5AA4B0`, `sub_5AB890`).
- **Five elements**: the two fenders (`[LEFTFENDER]`, `[RIGHTFENDER]`, both placed at the centre of the left fender, as the game reads it back), the front wing (lift with its height term `FWLiftHeight`), the rear wing, the body (radiator, ducts, `BodyDragHeightAvg` and `Diff`), the diffuser (lift alone, without a rear height cap or stall). Lateral and vertical drags: `Right`.x and `Down`.y of the tables of the wings and of the body.
- **Preparation in three rounds**: at 0.4 × the static ride heights, then at the heights given, on the AI's stiffnesses, by the downforce at 60 m/s (½ × 60²) split by the centre of pressure and by the pitch of the drag (60² × drag × its height above the ground at the driven axle), bounded to [0; 2 × static]. The last round gives the longitudinal drag, its base (without the body's height terms), the downforce, the drag height and the downforce arm (`AIDownforceZArm`, `AIDownforceBias`); the tables read them.
- **At each pass**: heights at points 0-1 and 2-3 of the floor interpolated between the remaining travels of the axles (floor 0); lateral and vertical drag × u², the sign following the body's speed; forwards, drag (base + height terms) and downforce × u_z², their pitch; backwards, the preparation's drag without downforce. C_L′ = downforce × min(1; u_z²/v_z²): the AI's cornering speed, braking and traction read it, so behind a car the AI expects less downforce.

**What the port did.** Three elements (body, wings) at the setup's values, without a height term, fenders or diffuser; a constant isotropic drag (|u|·u); the C_L of the tables everywhere.

**What the port does now** (`physics.c` `AiAero`, `physics_assembly.c` `ai_aero_read`, `ai_aero_at`, `ai_body_drag`, `ai_aero_setup`, `physics_ai.c` `step_ai`, `physics_ai_caps.c` `phys_ai_lift`, `phys_ai_drag`, `phys_ai_lift_now`; `ai_walk.c` `plan_speed`, `cl_now`). The preparation is redone when the car takes the AI stiffnesses of its vehicle (`phys_ai_rates`). The port's aero damage adds to the longitudinal drag and takes away from the downforce, as before.

**Preparation on four cars** (harness, `AIAERO`, debug output removed):

| Car | downforce before → after | longitudinal drag | heights at 60 m/s (static) | elements |
|---|---|---|---|---|
| NSC06 | 0.944 → 0.717 | 0.382 → 0.411 | 0.134 / 0.190 (0.140 / 0.216) | fenders, wings, diffuser |
| Hammer | 0.100 → 0.100 | 0.435 → 0.453 | 0.161 / 0.154 (0.160 / 0.160) | body only |
| rTrainer | 0.416 → 0.501 | 0.235 → 0.237 | 0.053 / 0.050 (0.060 / 0.070) | wings, diffuser |
| FBMW07 | 1.272 → 2.186 | 0.731 → 0.751 | 0.020 / 0.032 (0.038 / 0.062) | wings, diffuser |

**Harness**: `wall` unchanged (`final x -221.35`). These change, all through the AI: `aicap` (Hammer 9.64 / 9.63 m/s² instead of 9.65), `aicap_nsc` (tables 12.65 / 12.70 / 12.85 instead of 12.70 / 12.88 / 13.20: less downforce), `aicap_rt` (tables 12.25 / 12.33 / 12.65 instead of 12.22 / 12.23 / 12.45), `aibrake`, `aispin`, `aispin_ae`, `aistatic`, `drive` (top speed of the Hammer 57.6 instead of 57.7 m/s: the body drag depends on the heights), `hit3nsc` (end of the retirement within 4 cm). The 23 other outputs are identical.

**Race of 4 laps** (PC, Brianza_JR, rF3 of 2006, with the adjustment of the lines): winner in 3:28.35 instead of 3:32.96 (5db9ae4), the nine AIs at the finish within 3.4 s; smoke: only the `sim` lines of the AIs and the steward's reference (`Y`) change; `simlog` identical between `workers=0` and `workers=2`.

### AI: end of the lane limit at the XPITOUT exit line (the game's rule) (18 November 2026, `spec_garage` §3.8, `spec_stands` §8)

**The defect** (seen by the user, and in the user's journal of 17 November at Montréal, the user's car handed to the AI: 79.2 km/h held over the whole pit branch): the AIs kept the lane speed up to the end of the pit branch, where it joins the track, instead of speeding up from the exit line on.

**What the game does** (copy `p2_2`) [H]: the scene declares two trigger polygons, `XPITIN` (code −11) and `XPITOUT` (code −25), hooked to the `PITSTOP` message (`sub_48BD00`, "No pit-out poly found" without it; `sub_4848E0`). A car of slots 0 to 103 (never the safety car) that crosses `XPITOUT` (`sub_482890`) receives event 5 of its controller (`sub_4292C0`) then the lane exit of its pit object (`sub_560490`). Event 5, for an AI that drives: two internal settings at (2; 1); outside the formation (states 17 and 20) and without a caution beyond the waiting (yellow ≤ 1): forced request of line 9 (stall on the + side) or 7 at 0.005 per tick, and state 6 (free racing); otherwise state 21; in all cases **the line speed 500** (the `Vp` limit lifted), the imposed latitude at 0, the approach disarmed, the car removed from the lane's register (`sub_55DA60`). `sub_560490`: a car marked "in the pits" that leaves under the red light in a race, with `Flag Rules`, is disqualified ("Exiting Pits Under Red"); the mark drops. The return from state 9 to 6 when the waypoint comes back onto branch 0 (`sub_42C020`) is only a fallback, for a scene without `XPITOUT`.

**In the port** (`ai_pits.c`): `pit_out_line` when `XPITOUT` is crossed (the trigger test that each AI tick already does): `lane_out` set for a car in the lane (`pit_limited` false: neither cap B nor the limit of the branch's points in the braking walk), the game's line request (refused with a single line: the car keeps 8), the red light check and the mark moved there (they were at the junction of the branch); `lane_busy_behind` (the lane's register) and `ai_rain_forced` (rain light in the lane) ignore a car past the line. `lane_out` drops as soon as the car is no longer in the lane's state, and at each entry into the lane. The port's states 24 and 25 (formation of a standing start) keep their queue: no installed GDB or rFm makes a standing formation leave from the lane. (For the measurement, a field `lout` was added for the time of the test to the `aiN` line of the word `log`, then removed: the line stays that of the smoke's reference.)

**Checked** (PC, 960 × 540 window, user's profile, sound at 2 %, `testday log nopad track=Brianza_JR`, 170 s, AIs coming out of the garage): before, AI 0 drives at 27.5 m/s (99 km/h, the practice limit) from waypoint 568 (x = 222 m, the `XPITOUT` line) to waypoint 610 (x = −2 m), 225 m, then brakes for the junction; after, `lout` goes to 1 at waypoint 569 (x = 219 m), the car speeds up to 45.6 m/s (164 km/h) at waypoint 596 (x = 72 m), then brakes for the junction (16 m/s at waypoint 620, as before). AIs 2 and 6 do the same.

### AI: rolling start from the pit lane (the game's rule) (16 November 2026, night, `spec_ai_physics.md` §17)

**Finding** (Orchard_Lake_Oval, NSCRS06, formation lap from the `[ALTGRID]` grid of the pit lane): at the lane exit, the car jumped at once from the dry line to the line of its queue, 5.2 m to the side, steered to −0.46 rad at 22 m/s and spun (ai6, ai7, ai8 here); then the whole field was disqualified for leaving at red.

**What the game does.**
- The latitude of a line is that of the aimed point, **on any branch** (`sub_422EA0`): in formation, the queue's line (7 or 9) also applies in the pit lane, where the two queues drive on either side; the aimed point goes onto the track before the car, which joins the line of its queue without a jump.
- In a rolling formation, on the grid and on the approach to the cell (states 17, 24, 25), the offset of the aimed latitude is set back to 0 at each step and the aimed latitude is **bounded** to the reachable range ± 2 m (`sub_421FF0`, `spec_steer` §3.6 point 10).
- The lane exit (`sub_4292C0`, event 5) changes neither the line nor the state of a car in formation.
- "Exiting Pits Under Red" targets only a car marked in the pits: one that left its garage or entered the lane from the track; a car that left its grid cell is not (`sub_560490`, `sub_47FA60`).

**What the port does now** (`ai_drive.c` `line_mode_at`, `aim_steer`, `advance`, `ai_field.c` `leave_slot`, field `pit_mark`): the car's mode on any branch (before: the dry line in the lane and off the track), the bound in states 17, 24, 25, the pits mark for the disqualification when leaving at red (the player already had it: `race.c` `g_in_pits`).

**Proof** (PC, `race drive log laps=2 track=Orchard_Lake_Oval rfm=NSCRS06.rfm nopad`, 900,000 frames; base 5db9ae4): before, three spins (heading gap > 0.6 rad between points 302 and 316) and nine disqualifications; after, ai1 leaves the lane 0.3 m from the line of its queue, steering 0.03, no heading gap beyond 0.6 rad, no disqualification, the field racing at 73–77 m/s. Brianza_JR (smoke) has neither formation nor lane at the grid: only the safety car, on its line 12 in the lane, can be touched by it.

### AI: engine braking at idle and lock-ups of the RallyCross cars (the game's rule) (16 November 2026, night, `spec_ai_physics.md` §18)

**Finding** (PC, Lienz_GP, RallyCross field of Lienz2006, telemetry of each step): at a corner entry, throttle off and light brake, the inner rear wheel, lightly loaded, saturates; the average of the driven wheels drops, the gearbox goes down from 3rd to 1st in 0.5 s, the engine braking in 1st slows the rear and one wheel **turns backwards** (−6 rad/s at 20 m/s).

**What the game does** (`sub_597890`): the AI's revs are the gear × the average speed of the driven wheels, held at idle and at the limiter; the engine's torque goes to the wheels only if it is in the direction of what holds it: held at idle above the wheels, no engine braking; held at the limiter below them, no engine torque. The port passed the engine braking at idle, reversed when the wheels turned backwards (`physics_ai.c` `ai_driveline`, fixed).

**The rest follows the game**: split and torque of the AI's brakes (40 % at the rear for the Fiesta RC), release 0.25 + 0.75·g at saturation, full brake B_max of the four wheels, gearbox law, AI tyre (a wheel sliding sideways has little longitudinal force), fixed share of each wheel in four-wheel drive, the game's aerodynamics: read again in the exe and conforming. The lock-ups of the rear at corner entry follow from them.

**Tests**: wheels at negative speed 146 → 87 lines on the same race; harness: `aibrake` (end of the stop) and `hit3nsc` (3 cm) change, `wall` unchanged; smoke: a difference of 2 rpm on ai0 at step 19,680; `simlog` identical between `workers=0` and `workers=2`.

**Read, not ported**: the engine's torque passed to the wheels during the second half of an upshift (bounded by the remaining grip), armed by a flag whose writer is not identified (`INVENTAIRE.md` §3).

### Player's car under the AI compared with the real game: braking planned by the AI (the game's rule) (18 November 2026, `spec_ai_physics.md` §22)

**What the user saw**: the BMW Sauber #09 (`NH07.VEH`, rFm `OWChallenge06`) handed to the AI at Montréal GP. In the real game, the AI slides slightly at some corner entries; in the port, the car stays glued.

**Method**: two recordings of the real game (`rfvita_telem_014.csv`: 3 flying laps; `015`: practice 1 of a weekend, the car waits for the green in the garage, then a flying lap and a partial lap), fuel 50 L, the player's setup (`tempGarage.svm`), against the port's recording made in the same conditions (word `telem`, "The port's telemetry"). Each line is projected onto the AIW's line and the laps are compared point by point in lap distance.

**What was right**: the static load of each wheel (1,383 / 1,760 N against 1,388 / 1,752), the position of the CG in the garage, the downforce (sum of the loads − m·g within 1 % from 120 to 300 km/h, equal front share), the deceleration at full brake in a straight line (within 2 %), the full-throttle acceleration (3 %), the top speed (300 km/h), the cornering stiffness of the rear axle (load × 41.9 per radian against 41.5), the AI's steering commands.

**The first divergence: the AI braked too early.** At each corner, the port put on the brake **4 to 6 m earlier** than the game (brake beyond 0.5: 156.5 against 162 m, 646 against 650, 1,151 against 1,157, 1,918 against 1,924, 2,583 against 2,589, 3,806 against 3,813), that is 7.5 to 8.6 % of the braking distance; it arrived ahead of its plan, released the brake, entered more slowly and without sliding, and took the corner faster (minimum speed +4 to +14 km/h). Cause, in the AI's deceleration table (`sub_598D90`, 32 points every 3 m/s, `physics_ai_caps.c` `phys_ai_brake_power`): the game's mass there is m + Σ (inertia of the wheel + its share of gear² × inertia of the engine and the clutch) / **tyre radius**, not its square; the port divided by the square of an average radius (BMW: 745 kg instead of 673, a table 8 % weaker). Redone with: the braking force on the effective radius of each wheel, the engine braking × (0.91 − 0.26·(1 − g/n)²) × the average of 1/radius of the driven wheels, the engine's revs bounded to [0; limiter] (the port held them at idle). The game's table (42 m/s² at 280 km/h, drag included) is what the car achieves.

**After**: gap of the braking points brought down to 1 to 3 m (one AI tick at these speeds); laps in 76.6–77.3 s (game 76.9–77.1).

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; 31 of the 32 outputs of `refs.sh` identical to `refs_base`, `aibrake` changes only in its "brake power" column (AE86: 7.42 → 7.71 m/s² at 38 m/s, 7.06 → 7.51 at 15 m/s); smoke: the AIs differ from step 2,520 (ai0 at 60.4 instead of 60.8 m/s), `workers=0` and `workers=2` identical to the byte.

### Player's car under the AI compared with the real game: integration of the AI's body and wheels (the game's rule) (18 November 2026, `spec_ai_physics.md` §21, §23)

Continuation of the previous section (same recordings, same conditions, deceleration table already fixed). Once the braking was planned like the game, the port's car stayed calmer than the game's: less vertical movement over the bumps, wheels that slide less under braking, no saturation at corner entry. Three rules of the AI's pass, read in the exe, explain it.

**The vertical movement: explicit integration of the body** (`sub_598880`): the game moves the CG with the speed of the start of the pass and turns the body with the rotation of the start of the pass (kept in the car's axes), then applies the accelerations; the port first took the new speed (semi-implicit Euler), which damped the movements. On the straights (3,000–3,700, 1,400–1,850, 2,800–3,500 m), standard deviation of the rear load, of its change from one tick to the next, of the compression and of the vertical acceleration: game 943 N / 623 N / 5.5 mm / 2.90 m/s²; port before 740 / 355 / 4.3 / 1.67; after 924 / 609 / 5.3 / 2.86.

**The wheels: explicit rotation after the body** (`sub_5931E0`, `sub_592B30`): the game turns each wheel after the body, on the pass's torque (engine − radius × tyre force), brakes and rolling resistance opposed to the rotation; nothing makes it go through zero within a pass (stop at zero, then only an engine torque stronger than the brake starts it again in the remaining time). The tyre predicts the change of the slip over the pass and, if **twice** that change would make it go through zero, reduces the force along the wheel so that the slip is at most halved. The port solved the wheel implicitly (secant slope) and set the slip to zero. Longitudinal slip of the front wheels at full brake, 250–300 / 200–250 / 150–200 km/h: game −3.0 / −4.4 / −6.6 % (saturated 23 % of the time below 200 km/h); port before −2.3 / −3.3 / −4.9 % (2 %); after −3.2 / −4.8 / −6.9 % (30 %). Rear: game −1.4 / −3.0 / −4.4 %, port before −0.7 / −2.1 / −3.4 %, after −1.5 / −3.0 / −5.2 %. Redone with: the speed of the contact is that of the **wheel point** (at the hub's height, like the suspension), the wheel's frame is the car's floor as long as the ground's normal is within 0.995 of its vertical, the anchor of a stopped wheel compares the wheel point (x, z) with that of the last pass where the tyre was sliding, the rolling resistance × the load whatever its sign, and the aerodynamics at the head of the pass (`sub_5A1290`: `sub_593820` before `sub_597890` and `sub_597FB0`, heights of the floor from the previous pass).

**Result of the two sections** (8 laps of the port against 5 of the game; "before": the port of the morning, without the two fixes): corner entries with sliding (maximum slide of the body at 718 m: game 12.5–14.4°, before 5.3–6.4°, after 7.4–7.7°; 1,236 m: 6.0–6.3 / 3.8–5.8 / 4.6–6.8°), saturated grip under braking in a curve (hairpin: g 0.5 to 0.7 instead of 1; game 0.2 to 0.4), minimum speeds closer (718 m: game 114–118, before 127–128, after 121–123 km/h; 1,998 m: 148–150 / 156–158 / 150–154 km/h), braking points within 1–3 m of the game, laps in 77.0–78.0 s (game 76.9–77.1 s).

**Still open** (measured, not ported for lack of an established rule):
- **Hairpin**: minimum speed 67 km/h against 54; the game keeps the brake at 0.9 up to 2,678 m on a tighter trajectory (latitude +0.5 m at the apex against −0.9); planned cornering speed or adjustment of the lines (`sub_59A3F0`, `sub_41E7A0`) to compare.
- **Last chicane** (compared on 18 November 2026, next section: the game alone turns over too, 2 laps out of 12): the game too lifts two wheels on the kerb (lap 2 of `014`: roll 10.6°, left wheels in the air 0.3 s, loads from −40 kN to +14 kN), then falls back and slides; the port, before as after, lies on its side once in 8 laps (roll 88°) after the same attack of the kerb: the wheels on the outer side keep their load and their lateral force (up to 3 g) instead of bouncing.
- Saturated grip (|lateral force| / load at g < 1) 2 to 3 % lower in the port; fuel: the game burns nothing at idle while waiting in the garage (49.998 L for 25 s) and 1 % more per lap (3.17 against 3.14 L) (the game's fuel rule is ported on 18 November 2026: next section); the AI's acceleration estimate (`sub_59A920`) also divides the inertias by the radius, with a term of the wheels (+0x3108) whose factor is not established.

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; 23 of the 32 outputs of `refs.sh` identical to `refs_base` (all the player's physics); only the AI's modes change: `aibrake` ("brake power" column since the previous section; wheels sliding more under braking: front tyre use 0.22 → 0.35 at 38 m/s), `aicap`, `aicap_nsc`, `aicap_rt` (lateral grip held in a circle 3 to 5 % lower: longitudinal slip of the driven wheels), `aispin`, `aispin_ae`, `drive`, `aistatic` (1 N), `hit3nsc` (0.01 m/s). Smoke: the base gives `log_ref_current.txt` again to the byte; after, the AIs differ from step 60, stopped on the grid (yaw on the grid 1.56 → 1.55 rad), `workers=0` and `workers=2` identical to the byte. `simscan`: `phys_ai_ahead` writes nothing, reads only constants and settings.

### Player's car under the AI compared with the real game: fuel, differential, one-second update, last chicane (the game's rule) (18 November 2026, `spec_ai_physics.md` §24 to §26)

Continuation of the two previous sections. **Recordings of the real game**: `rfvita_telem_020.csv` (practice of a weekend, 12 laps, other AIs on the track) and `rfvita_telem_024.csv` (private practice, the car alone, 12 full laps: the clean reference, without traffic, like the port's test). **Port**: the same words as before ("The port's telemetry"), 30 min of session; "before" = main 653e9a6 (11 laps), "after" = this work (13 laps).

**1. The AI's fuel** (`sub_59E800`, `sub_5A1630`, `sub_5A1290`, `sub_597890`). The game burns nothing in the passes: once per second, the tank loses dt × engine speed × `FuelConsumption` × `Fuel Consumption Multiplier` × **the pedal** of the last pass (the controller's throttle, brought back through the limiter's range, 0 with an empty tank) × (1 + boost notch × `BoostEffects[1]`) × (1 + intake speed × `RamEffects[2]`), then `AI Fuel Mult`, the GDB's `AIFuelMult` and, for an AI other than the player, the strength (bit 4 of `AI Power Calibration`). The idle logic acts only in the torque: pedal up, nothing burns. Proof in recording 024: the tank drops in steps at each exact second, each 3.08 to 3.13·10⁻⁵ × throttle × engine speed of the same line (rule: 3.094·10⁻⁵). The port burned at each pass, on the throttle after the idle logic, without the boost or the intake: in the garage and in the lane, pedal up, it consumed (lap 0 of the old recording: 0.168 L, half of it during 26 s of waiting with the pedal up; the game's rule gives 0.083 L there, the game 0.080 L in recording 015). The port now does the game's rule (`physics_tyres.c` `phys_ai_second`, `ai_thr_fuel` set at the start of each pass in `ai_call_passes`); `engine_output` keeps only the engine's heat.

**2. The AIs' one-second update** (wear and warming of the tyres, 5.5 s tables, fuel, failures): the game does it every 360 steps, so every 40 lines of 1/40 s (the fuel steps of 024 are 1.000 s apart). The port rescheduled it one second after the tick that had seen it, and the rounding of the clock pushed it back by one tick: every 41 lines (1.025 s), that is 2.4 % too little fuel, wear and heating per second. It now comes back every 40 ticks (`ai_tick.c` `ai_tick`, a tolerance of half a tick, the deadline advanced by one second from the previous one); the same for the discs (eight times per second, every 5 ticks).

**3. The AI's differential** (`sub_5A1630` +0x3138, `sub_597890`, §25): the lock is ½ × (R² × inertia of the engine and the clutch + base inertia of the two driven wheels) / h × the rotation difference, that is the effective inertia of **one** wheel over the pass: twice the torque that makes the two wheels equal. It therefore makes them swap order at each pass instead of making them equal. The port took the torque that equalises. Proof in 024 (straight s 3,000-3,600): the rotation difference of the rear wheels changes sign at **each** line of telemetry (100 %), average |difference| 0.73 rad/s; port before: 2 % of the lines, 0.12 rad/s; after: 100 %, 0.70 rad/s. The lock's limit (`DiffPower`, `DiffCoast`, `DiffPreload`, `DiffPump` × `DiffPumpTorque` × 2.5) was already the game's (read again).

**4. The last chicane** (§26). The real game **turns over too** when it is alone: 024, lap 1 (on the roof 3.25 s, lap in 95.45 s) and lap 3 (135°, falls back on its wheels at s 4,011, lap in 77.30 s); with traffic (020) no turning over in 11 laps, one spin. Mechanism compared, same place and same speed in both: roll beyond 12° at s 3,948-3,950, 141 km/h, latitude −1.23 to −1.25 m (game); s 3,947-3,952, 140-142 km/h, −1.21 to −1.34 m (port). The blow comes from the left wheels on the face of the kerb: ground triangles at 40° (n_y = 0.767); the speed of the wheel point projected on their normal gives −13 to −19 m/s at the damper, 35 to 58 kN per wheel directed along this normal; the two left wheels in the same pass give 3.8 to 4 rad/s of roll. The port's ground at Montréal is the game's to the bit (`hatcheck` against the `MONTREAL_GP.hat` written by the game: 16,803 triangles, all the heights equal, flags equal), which confirms the 45 edges longer than 150 m cut like the game. Frequency: game 2 out of 12 laps (plus 0 out of 11 with traffic); port before 2 out of 11 (laps 10 and 11), after 2 out of 13 (and a roll of 68° that falls back). The port falls back on its wheels like the game, without `CrashRecovery` (which only rights a car upside down for 4 s below 5 m/s): on the roof 1.3 to 1.8 s, the lap lost by 18 s (94.75 and 94.85 s against 95.45 s). Once (before, lap 11) the port's car fell back 12.6 m from the line, in 1st, and did not get itself out (one reverse) before `Vehicle Removal` took it back to the garage: not compared, the game does not have this case in its recordings.

**5. Private practice or practice of a weekend** (read in the exe, §26): the AI's driving code compares the session type only with qualifying (5) and the race (7); the test day (0) changes nothing there apart from `Autocalibrate AI Mode` (0 here), the end of the session and the pits. `AI Driver Strength` is read only in its first entry, whatever the session; `AI Limiter` serves only the race form (`sub_42D820`), in a race only, never for the player's car, and without effect below 4 vehicles; `AI Realism` does not depend on the session. The port applies the same rules (form only in a race and outside the player, `form_check`). The port's test (practice 1 of a weekend, `opponents=0`) therefore drives like 024; a port test on a test day would bring nothing. What separates 020 from 024 is the traffic. The user's "bot that misses more in practice" comes from no session rule.

**Figures** (minimum speed in km/h, range and median; maximum slide of the body in degrees; game = 024 laps 2 and 4 to 12, port before laps 2 to 9, port after laps 4 to 13, laps without turning over):

| | game (024) | port before | port after |
|---|---|---|---|
| Corner 1-2 | 90.1–91.5 (90.9), slide 4.6–5.9 | 86.6–88.7 (87.6), 5.0–5.8 | 86.0–87.7 (86.8), 4.8–6.1 |
| Corner 3-4 (s 718) | 113.1–117.8 (114.0), slide 10.4–15.6 | 120.6–123.6 (122.0), 7.0–8.4 | 119.8–121.9 (120.8), 7.7–8.4 |
| Corner 6-7 | 91.5–94.1 (92.3) | 92.4–94.4 (93.8) | 92.0–95.4 (93.2) |
| Corner 8-9 | 144.7–148.8 (146.6), slide 5.2–10 | 146.8–154.7 (149.9), 3.6–4.6 | 144.8–157.1 (148.9), 3.6–5.2 |
| Hairpin (s 2,682) | 52.5–53.5 (53.0), slide 6.3–7.2 | 66.6–68.1 (67.7), 2.7–2.9 | 66.9–67.6 (67.4), 2.7–3.0 |
| Chicane (laps without turning over) | 105.2–116.0 (114.0), slide 7–34 | 119.5–120.0, 4.9–14.7 | 119.2–119.9, 4.9–11.6 |
| Laps | 76.50–77.32 s | 76.82–77.15 s | 76.77–77.30 s |
| Fuel per lap | 3.274 L (3.20–3.38) | 3.145 L (3.14–3.15) | 3.159 L (3.03–3.24) |
| Lap 0 in the garage, pedal up | nothing | ~3.3 ml/s (idle) | nothing |

By section against 024 (cumulative time, average laps): before and after, the port loses 0.10 s between 250 and 500 m, 0.10 s between 1,250 and 1,500 m, 0.11 s at the exit of 8-9 (2,000-2,250 m, average speed 202.7 against 207.6 km/h) and gains back 0.07 to 0.09 s at the exit of the chicane (4,000-4,250 m); with traffic (020) this exit was at +0.18 s: the gap of 020 came from the traffic.

**The remaining fuel**: the rule is now the game's (the drop per lap is 0.95 to 1.05 times the integral of the rule, as in 024: 0.99 to 1.05). The 3.5 % that remain come from the driving: the game stays 51.5 s per lap at full throttle (50.5 to 52.2), the port 48.9 s (48.4 to 51.1); the average of throttle × revs is 13,050 against 12,500 rpm.

**Still open** (measured, not ported for lack of an established rule):
- **Corner 3-4, hairpin, 1-2**: the game enters more slowly and comes out earlier at full throttle. At the apex of 3-4, the grip of the rear wheels is g = 0.43–0.54 in the game (tyres more saturated) against 0.55–0.67 in the port, the body slows by 5 to 8 m/s² under a throttle of 0.1–0.3 instead of 0 to 2.5 m/s², and the game goes to full throttle from s 720 (the 50 N lock of the reaction to sliding, `sub_426D90`, frozen by the lifted inner front wheel) when the port, already at its aimed speed, holds 0.55–0.7. `sub_426D90` read again: it does read the grip g of the wheels (+0x50, the physics object at +4 of the controller) and their loads, like the port; the gap comes from the state of the car (higher apex speed, rear less saturated), whose cause is not established (aimed cornering speed or tyre in slip). **Established on 18 November 2026**: the use of the front tyres that the walk takes away from each limit (next section).
- **Hairpin**: 67 against 53 km/h, unchanged (already noted).
- **Exit of 8-9**: −5 km/h of average speed, tied to the previous point (less time at full throttle).

**What the player sees change**:
- An AI that waits in the garage, in its stall or at idle in the lane no longer consumes anything; on the track its consumption varies from one lap to the next (3.03 to 3.24 L for the BMW) as in the game instead of being constant within 0.01 L, and the average gains 0.5 %.
- The wear and warming of the tyres of all the AIs, and their failures, advance 2.4 % faster per minute (one second of the game instead of 1.025 s): their pit stops for wear come a little earlier.
- Under acceleration, the rear wheels of an AI no longer turn stuck to each other: their difference changes direction at each 1/40 s as in the game; a car with a very tight differential holds a little less in corners (harness: NSC 2006 −1 to −2 % of maximum lateral acceleration).
- At the last chicane of Montréal, the BMW handed to the AI still goes off on the left kerb and turns over from time to time, like the real game alone on the track; it falls back on its wheels and sets off again.

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; 24 of the 32 outputs of `refs.sh` identical to `refs_base` (all the player's physics); the AI's modes change through the differential: `aistatic` (rear wheels 83.42 / 83.60 rad/s instead of 83.51 both), `aibrake` (same end of the stop, rear tyre use that alternates), `aicap`, `aicap_nsc` (lateral acceleration held 9.43 / 10.21 / 10.47 instead of 9.52 / 10.41 / 10.62 m/s²), `aicap_rt` (one lets go 0.4 s earlier), `aispin`, `aispin_ae` (1 cm), `drive` (wheels 172.1 / 172.3 instead of 172.2). Smoke (Brianza_JR, race of 12 AIs): the base gives `log_ref_current.txt` again to the byte; after, the AIs differ from step 660 (ai0 at the start, 3.2 against 3.1 m/s, the differential at the launch), race ended the same way (5 laps, back in the pits, 4.1 to 4.2 L remaining), `workers=0` and `workers=2` identical to the byte. `simscan`: `phys_ai_ahead` writes nothing and reads only constants and settings (the tank is no longer touched by the passes). VPK built without a warning.

### Player's car under the AI compared with the real game: use of the front tyres in the braking walk, gap to the line, strength of the object, gear shifts (the game's rule) (18 November 2026, `spec_speed.md` §7, `spec_ai_physics.md` §27)

Continuation of the three previous sections. **What remained**: the port took some corners faster at the apex while sliding less (corner 3-4: 121 against 114 km/h, body slide 8° against 10 to 16°; hairpin: 67 against 53 km/h), stayed less long at full throttle (48.9 against 51.5 s per lap) and burned 3.5 % less fuel.

**Method**: recording of the real game `rfvita_telem_024.csv` (private practice, the car alone, laps 2 and 4 to 12); port: the same words ("The port's telemetry"), 30 min of session; "before" = main cb2102d (recording made again: the figures of 2b89b74 within 1 or 2 km/h; recording kept outside the repository, `telem_cmp/releves_port/port_avant_cb2102d.csv`), "after" = this work (`port_apres_u_avant.csv`). The smoothing (3, 2, 1)/6 of the pedals is taken out of the game's columns to get back the request of each tick; in the port, local debug columns (margin of the walk, factor f₁, limits, use of the tyres; removed) followed the controller tick by tick.

**What could be seen.** At corner 3-4 both brake the same up to s 699; there the port let go (request 0.74 → 0.18 when passing waypoint 133: the factor of the first segment f₁ drops from 0.75 to 0.38) when the game kept 0.8 to 0.6 up to s 704. At the hairpin, the game holds the brake full on (0.86 to 0.90, the pressure B_max) down to 61 km/h and lets it go at once; the port let it go from 86 km/h. With f₁ ≈ 0.2, holding the brake full on needs a margin of the walk of about −8 m/s: a limit far below the cornering speed of the apex. At that moment the game's front tyres are very saturated (grip g 0.2 to 0.5).

**1. The rule: the use of the front tyres taken away from the limits** (`sub_4318C0` at 0x431A75, `sub_429D50`, `sub_426D90`; `spec_speed` §7.1). Each limit of the walk is V_corner × pace − U². The tick writes U **just before the walk**: the **average of the requests u of the two front tyres** at the last pass (u = |slip| / (max(|v|; 13) × peak), the AI tyre's quantity), **without a cap**. The value capped at 1 (the 0.7/0.3 mix of the reaction to sliding) is written into this field only after the walk, by the pedals' block, and nothing reads it again before the next tick. The port took this capped value: at most 1 m/s taken away. With the game's rule, front tyres sliding hard at a corner entry (u of 2 to 5) take 4 to 25 m/s away from each limit: the margin becomes very negative, the brake's scale (f₁ + 0.1 × the delay) goes up to 1, the brake stays full on until the front grips, the car arrives slower at the apex and sets off earlier at full throttle. The pack reads at the same moment the larger of the two axles (`spec_peloton` §4.7 point 10: the score of an overtaking side × max(0; 1 − s)); the port took there the front mix of the previous tick. The memory of the front predictor receives the mix before its cap (0x4274FF).

**2. The gap to the line** (`sub_429D50` at 0x42A540 and 0x42AB60; `spec_speed` §7.2, described in §3.3 a but absent from the port). Above 15 m/s, the walk takes two gaps, below and above the line, between the car's latitude at its waypoint, the aimed latitude (of the previous tick) and the line at the aimed waypoint; 3.5 m more on the side opposite a car alongside (a single line), × 2.5 under traction, × `slowwhenpushed`, × (1 − `AI Realism`) during an overtake on the side the road turns to. The radius of each corner ahead is **reduced** by the larger of the two, by 30 % at most; a gap that goes out of the road's band counts (1 + its overshoot)². The starting point takes it only with a single line in the AIW. Only the safety car escapes it.

**3. The strength of the object of the player's car** (`sub_5A1630`, `sub_5A0750`, `sub_430000`; `spec_ai_physics` §27). The object's preparation sets S = 1; only the setting up of the controller of a car **already of type 1** at loading puts the field's strength into it. The player's car, loaded as type 0, keeps S = 1 under the AI (`spec_controle_ia` §4.2, and the manual said so: "without the force"); the port applied the AIs' strength to it (0.967 at `AI Driver Strength` 95) on the grip of its tyres and on its tables. That was the "saturated grip 2 to 3 % lower" already noted (measured on the saturated wheels without a pedal: game 2.01 / 1.96 / 1.87 according to the load, port before 1.98 / 1.94 / 1.81, after 2.05 / 1.99 / 1.88).

**4. The regulator of a gear shift and the pedal of the pass** (`sub_597780`, `sub_5A1290`; `spec_ai_physics` §27). During a shift, the pass's pedal becomes (target − engine speed + 50) × 0.01 **in rad/s**, bounded to [0; 1], the target without a bound; the port computed it in rpm (the pedal went from 1 to 0 over 1 rad/s instead of 100) with a bounded target. This pedal is the one the fuel reads (the last pass of the second) and that the game's telemetry sends, with the gear engaged at 0 during the shift: recording 024 shows a throttle blip of 0.9 to 1 at each downshift under braking (1.6 % of the integral of throttle × revs over the lap). The port burned on the controller's pedal: a downshift under braking burned nothing. The port's telemetry now sends this pedal and this gear ("The port's telemetry").

**Figures** (game = 024, laps 2 and 4 to 12; port before = cb2102d, 11 laps without turning over; "1 and 2" = rules 1 and 2 alone; after = everything; minimum speed in km/h, range and median; maximum slide of the body in degrees):

| | game (024) | port before | rules 1 and 2 | after |
|---|---|---|---|---|
| Corner 1-2 | 90.1–91.5 (90.9), slide 4.6–5.9 | 86.0–88.1 (86.9), 5.0–6.0 | 88.0–89.9 (88.8) | 90.2–92.0 (91.3), 4.7–5.6 |
| Corner 3-4 (s 718) | 113.1–117.8 (114.0), slide 10.4–15.6 | 119.6–123.1 (121.7), 7.0–8.4 | 113.1–115.4 (114.6), 7.9–11.2 | 115.6–118.3 (117.8), 8.1–10.5 |
| Corner 6-7 | 91.5–94.1 (92.3), slide 5.7–7.3 | 92.6–95.2 (93.4), 4.7–6.8 | 93.4–95.2 (94.4) | 93.6–96.8 (94.8), 5.5–7.1 |
| Corner 8-9 | 144.7–148.8 (146.6), slide 5.2–10 | 146.1–153.2 (151.2), 3.2–5.4 | 144.3–148.7 (145.3), 4.5–5.7 | 147.0–155.1 (149.7), 3.8–5.1 |
| Hairpin (s 2,682) | 52.5–53.5 (53.0), slide 6.3–7.2 | 66.6–68.0 (67.5), 2.7–3.0 | 61.7–66.3 (65.1) | 64.0–67.0 (66.4), 2.5–3.3 |
| Chicane (without turning over) | 105.2–116.0 (114.0) | 119.2–120.0 (119.7) | 115.7–117.2 (116.4) | 117.3–120.4 (119.0) |
| Brake let go (below 0.5): 3-4 / 8-9 / hairpin | s 703.6 / 1,981.6 / 2,677.3 | 699.6 / 1,976.4 / 2,669.6 | 704.8 / 1,979.1 / 2,671.4 | 704.9 / 1,979.4 / 2,671.8 |
| Laps | 76.50–77.32 (76.90) | 76.78–77.30 (77.00) | 77.08–77.70 (77.38) | 76.22–76.83 (76.42) |
| Fuel per lap | 3.274 L | 3.130 L | 3.148 L | 3.183 L |
| Full throttle per lap | 51.6 s | 48.9 s | 48.7 s | 50.2 s |
| Throttle × revs under the brake (per lap) | 15,658 | 1,567 | 1,583 | 13,761 |
| Turning over at the chicane | 2 out of 12 | 1 out of 13 | 2 out of 13 | 0 out of 12 |

("Full throttle" counts the throttle column ≥ 0.99: after, the pedal of the last pass like the game, before, the controller's. The turnings over stay random: 0 to 2 out of 12 or 13 laps from one test to another, like the game.)

By section against 024 (cumulative time): before, the port lost 0.15 s per lap (0.11 s between 250 and 500 m, 0.13 s at the exit of 8-9); after it gains 0.47 (0.04 to 0.09 s per section from 750 to 1,500 m, 0.22 s from the last chicane to the line), the exit of 8-9 staying at +0.07 s. Rules 1 and 2 alone (the player's car with the field's strength) left the port 0.48 s slower; strength 1 gives it back 0.9 s.

**Still open** (measured, not ported for lack of an established rule):
- **Hairpin**: the game arrives there 2 km/h faster and steers 1.4 m earlier (steering 0.13 at s 2,664 against 0.08); its front tyres saturate much more (g 0.27 to 0.48 against 0.55 to 0.8), U there is about 3 against 1.5: it brakes down to 53 km/h, the port down to 64 to 67. The same sequence elsewhere (3-4, 8-9) settles within 1 or 2 m.
- **Exit of 3-4**: the game's rear stays more saturated when the throttle opens (s 714 to 722: g of the rear wheels 0.30 to 0.42 against 0.46 to 0.54, counter-steering −0.10 to −0.24 against −0.03 to −0.11); it reaches the apex 1 m/s slower and sets off at full throttle earlier.
- **Lap**: 0.47 s faster than the game with strength 1 (rule as read), 0.48 s slower with the field's; the game's measured saturated grip lies between the two (0.5 to 2 % below the after, 1 to 3 % above the before according to the load).
- Fuel: −2.8 % (full throttle 50.2 against 51.6 s).

**What the player sees change**:
- All the AIs: at a corner entry, when their front tyres slide (late braking in a curve, understeer), they keep the brake on longer, arrive slower at the apex then speed up again earlier and harder; their slide at the exit grows a little (BMW at 3-4: 9° instead of 8°).
- An AI pushed away from its line (overtaken, pushed wide, off the road) takes the next corners tighter and slows down by as much (2 to 3 % at 1 m from the line in a 20 m corner, much more off the road).
- An AI whose wheels spin or slide (start, corner exit) no longer chooses a side to overtake at that moment.
- At each downshift, the AIs' engine goes higher during the shift (audible throttle blip) and this counts in their fuel.
- The player's car handed to the AI (Toggle AI Control) has all the grip of its tyres, without the strength of the field's AIs: about 0.9 s per lap better at Montréal than with rule 1 alone.
- The port's telemetry (word `telem`) shows, like the game's plug-in, the pedal of the last pass (throttle blips of the downshifts, range of the limiter) and the gear at 0 during a shift.

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; 29 of the 32 outputs of `refs.sh` identical to `refs_base` (cb2102d); these change, through the shift regulator alone (the harness has neither the controller nor the player's car under the AI): `aibrake` (revs shown during the downshifts: 5,190 → 5,367 and 5,043 → 5,217 rpm; decelerations, tables and wheels identical), `drive` (start and upshifts: speeds within ±0.2 m/s, same final speed 57.6 m/s), `aistatic` (loads 4,254 → 4,253 N, CG within 2 mm). Smoke (Brianza_JR, race of 12 AIs): different from `log_ref_current.txt` from step 660 (ai1 at the start, lateral bounds and cap B: its rear wheels spin, s ≥ 1, it does not choose a side), race ended the same way (5 laps, back in the garage 1 s later), `workers=0` and `workers=2` identical to the byte. `simscan`: `phys_ai_ahead` reaches the same writes and reads as at cb2102d (the strength through `ai_skill_of`), `walk_item` writes nothing and reads no new shared variable (`road_band`, `offset_curv` in addition). Cost on PC (race of 12 AIs at Brianza_JR): step 0.249 → 0.252 ms per frame; cornering speeds taken from the cache 13 → 2 per frame (computed 70 → 79: the gaps change the curvature at each tick); walks done ahead (`walks=1`) taken 5.5 → 0.3 out of 5.6 per frame (the gaps change between the start of the tick and the walk): on the Vita, the measurement (`~AI Walk Ahead` −1) will keep the walk here; nothing in `port.h` (the same simulation on both machines). VPK built without a warning.

### Player's car under the AI compared with the real game: torque of the AI's engine (`ClutchFriction`, boost, ram air), revs at the end of the pass, strength S settled (the game's rule) (19 November 2026, `spec_ai_physics.md` §28)

Continuation of the four previous sections. **What remained** after f1ef6e9: the port lapped 0.47 s faster than the game (76.42 against 76.90 s), spent 1.4 s less per lap at full throttle and burned 2.8 % less fuel; the strength 1 given to the player's car under the AI (reading of f1ef6e9) stayed doubtful, since the field's strength made the port 0.48 s too slow.

**Method**: recording 024 of the game (private practice, the car alone, laps 2 and 4 to 12); port: the same words ("The port's telemetry"), 30 min of session; "before" = main f1ef6e9 (`telem_cmp/releves_port/port_apres_u_avant.csv`, laps 2 to 12), "after" = this work (`port_apres_couple_ia.csv`, laps 2 to 11, the 12th turned over at the chicane). Local tools (outside the repository): ratio of revs / rotation of the wheels per engaged gear, full-throttle acceleration per gear and per speed, grip G estimated on the saturated front wheels, one-second fuel steps, braking points, traces by distance.

**1. The strength of the player's car under the AI: S = 1, proved by the recording** (`sub_5A0750`, `sub_430000`, `sub_59E800`, `sub_5A0870`; §28.1). All the paths read again: the strength reaches the object only through `sub_5A0750`, which, in the same call, also multiplies the gear ratios by S^−0.27 (bit 2 of `AI Power Calibration`, 7 here). In 024, the revs divided by the average rotation of the rear wheels are exactly the setup's ratios (15.9432 / 12.4773 / 10.6643 / 9.5065 / 8.5955 / 7.8804 / 7.1765 from 1st to 7th, within 5·10⁻⁵ over 4,000 to 8,000 lines each); with the strength 0.967 they would have been 0.9 % higher. G (one-second update, fitting, wear, warming) is the port's rule, read again field by field; the recording's wear follows the same law (W after 12 laps: 0.907 / 0.918 / 0.886 / 0.895 against 0.916 / 0.924 / 0.896 / 0.902). The game's "lower saturated grip" does not come from G: estimated wheel by wheel (|lateral force| / (μ(Fz)·Fz·SE/(v + SE)·WG)), it is equal to the port's at corner 3-4 and at the entry of 8-9 (0.997 and 0.996 against 1.000 and 1.001 of D) and lower only at the slow corners where the game slides deeper and steers more, where the lateral component loses the cosine of the steering and the longitudinal share of the coupling. The reading of f1ef6e9 stands; the port was too fast through its engine (point 2).

**2. The torque of the AI's engine** (`sub_5A1630`, `sub_597410`, `sub_597450`, `sub_5974F0`, `sub_597890`, `sub_598D90`, `sub_59A920`, `sub_593C20`, `sub_593C60`, `sub_593DA0`; §28.2 to 28.4). Finding: at full throttle in a straight line, rear wheels not saturated, the game accelerates 1 to 3 % less than the port in each gear (2nd at 40 m/s: 12.63 against 12.91 m/s²; 4th at 60 m/s: 6.48 against 6.61; 5th at 65 m/s: 4.86 against 4.95; recordings 014 and 020 give the same values as 024). Rule: the AI object has its own torque table, one entry every 8 rad/s taken on the engine's curve (that of the player's table), each (closed torque − `ClutchFriction`; full torque − closed torque): both ends of the curve lose the HDV's `ClutchFriction` (BMW F1 2007: 8.35 N·m, 2.7 % of the full torque); at the evaluation come the boost (`BoostTorque`, `BoostPower`) and the ram air (`RamEffects[0]`, `[1]`) at the pass's intake speed, as for the player's engine. The port took the file's points, linear in rpm, without any of that. The same table gives the engine braking of the deceleration table (pedal 0: closed torque − `ClutchFriction`), the acceleration estimate of the tables (full throttle at an intake of 62.5428 m/s, at the revs of 1.015 v, inertias divided by the radius and not by its square, half of the wheel inertias, without a revs floor; closed at the limiter beyond), power/mass, and, through the closed torque t₀ and the difference d that the last pass stores, the "neutral" pedal of the reaction to sliding (−t₀/d), the holding pedal and the engine braking share of B_max.

**3. The engine's speed follows the wheels at the end of the pass** (`sub_598880`; §28.6). The game sets the engine's speed, in gear, to gear × average rotation of the driven wheels **after** the pass, held at idle and at limit + ½ `RevLimitLogic` + boost notch × `BoostEffects[0]`; the port kept it from the start of the pass, one pass late for the gearbox, the one-second fuel and the telemetry, and held it at the limit itself. Proof: revs / wheels = gear at each line of 024 (p10 = p90); port before 0.999 ± 0.4 %, after exactly the game. Effect: the upshifts go one tick earlier (the port from before stayed longer in the limiter's range, pedal cut).

**Figures** (game = 024, laps 2 and 4 to 12; before = f1ef6e9, laps 2 to 12; after = this work, laps 2 to 11; minimum speed in km/h, range and median; maximum slide of the body in degrees):

| | game (024) | port before | port after |
|---|---|---|---|
| Corner 1-2 | 90.1–91.5 (90.9), slide 4.6–5.9 | 90.2–92.0 (91.3), 4.7–5.6 | 88.8–91.6 (89.8), 5.6–6.7 |
| Corner 3-4 (s 718) | 113.1–117.8 (114.0), slide 10.4–15.6 | 115.6–118.3 (117.8), 8.1–10.5 | 115.7–118.1 (117.3), 9.3–12.0 |
| Corner 6-7 | 91.5–94.1 (92.3), slide 5.7–7.3 | 93.6–96.8 (94.8), 5.5–7.1 | 93.3–96.7 (94.4), 6.2–8.4 |
| Corner 8-9 | 144.7–148.8 (146.6), slide 5.2–10 | 147.0–155.1 (149.7), 3.8–5.1 | 148.2–157.2 (153.1), 4.0–5.3 |
| Hairpin (s 2,682) | 52.5–53.5 (53.0), slide 6.3–7.2 | 64.0–67.0 (66.4), 2.5–3.3 | 65.2–66.9 (66.6), 3.4–4.0 |
| Chicane (without turning over) | 105.2–116.0 (114.0) | 117.3–120.4 (119.0) | 118.1–120.0 (118.5) |
| Brake on (> 0.5): 1-2 / 3-4 / 8-9 / hairpin / chicane | s 162.4 / 651.0 / 1,925.3 / 2,588.7 / 3,813.5 | 161.9 / 650.3 / 1,923.6 / 2,588.9 / 3,812.5 | 162.8 / 651.0 / 1,924.7 / 2,589.5 / 3,814.4 |
| Brake let go (< 0.5): 3-4 / 8-9 / hairpin | s 704.5 / 1,982.7 / 2,677.8 | 705.6 / 1,980.5 / 2,672.3 | 705.5 / 1,980.5 / 2,672.2 |
| Full-throttle acceleration, 2nd at 40 m/s / 5th at 65 m/s | 12.63 / 4.86 m/s² | 12.91 / 4.95 | 12.67 / 4.80 |
| Laps | 76.50–77.32 (76.90) | 76.22–76.83 (76.42) | 76.50–77.02 (76.67) |
| Fuel per lap | 3.274 L | 3.183 L | 3.224 L |
| Full throttle per lap | 51.6 s | 50.2 s | 50.7 s |
| Throttle × revs under the brake (per lap) | 15,772 | 13,791 | 15,163 |
| Turning over at the chicane | 2 out of 12 | 0 out of 12 | 1 out of 13 (and a roll of 89° that falls back in a second test) |

By section against 024 (cumulative time): the port still gains 0.10 s from 500 to 1,000 m (exit of 3-4) and 0.07 s from 1,000 to 1,500 m, loses 0.07 s from 2,000 to 2,500 m (exit of 8-9, 236.7 against 238.6 km/h on average) and gains back 0.06 s at the chicane: 0.23 s per lap instead of 0.47.

**The remaining fuel** (−1.5 %): the rule is exact (constant of the one-second steps, median over 895 steps: 3.0997·10⁻⁵ in the game, 3.0996·10⁻⁵ in the port); the integral of throttle × revs over the lap is 0.85 % lower in the port (exits of 3-4 and 8-9: −2.1 and −3.5 % over their 500 m, chicane −1.5 %), the rest is the one-second sampling (the game burns over its 10 laps 0.7 % above the integrated rule, the port within 0.02 %).

**Still open** (measured, not ported for lack of an established rule):
- **Hairpin** (66.6 against 53.0 km/h): up to s 2,668 both brake the same (same speed, same pedal, downshifts within 0.5 m); the game steers 2 to 4 m earlier (steering 0.02 at s 2,660, 0.08 at 2,664, against −0.02 and 0.02 in the port, identical from one lap to the next in both) and starts turning from s 2,661 (yaw 0.11 to 0.28 rad/s against −0.04 to 0.09); its front then saturates (g front right 0.77 at s 2,664 against 1.00), U goes up, the walk keeps the brake at 0.86–0.89 down to 54 km/h. In the port, the rear slides more under braking in 2nd (s 2,652: rotation rear / front 0.981 against 0.991), the body takes 0.3° of slide at s 2,656-2,660 and the steering counter-steers a little; then the front lets go less (g 0.81 / 0.53 at s 2,672 against 0.51 / 0.31), the steering comes back (0.20 at s 2,676 against 0.34), U drops back and the brake is let go at s 2,672. The cause of the later steering (aimed point, line latitude at the aimed waypoint, `sub_421A30`, `sub_41E7A0`) is not established.
- **Braking in 2nd**: the port's rear slides more than the game's (in a straight line, brake > 0.5: rotation rear / front 0.980 against 0.998, 0.995 before this work; one rear wheel saturated on 65 % of the lines against 33 %, 49 % before; average rear load 1,818 against 1,885 N), the engine braking having gained `ClutchFriction`; from 3rd to 6th the rear does not saturate and the rotation difference is 0.1 to 0.4 %. No other reading of the AI's engine braking than t₀ = C − `ClutchFriction` was found (pass pedal 0 under braking, clutch fraction 1 outside the launch, `sub_5952D0` sets it back to 1 at each request; `sub_5A1630` does not read `EngineBrakingMap`).
- **Exit of 3-4**: the game opens the throttle faster (pedal 0.39 / 0.69 / 0.92 at s 716 / 718 / 720 against 0.24 / 0.40 / 0.67), counter-steers more (−0.22 against −0.11 at s 720) and its rear right wheel lifts off on the kerb 2 m earlier (load 14 N at s 724 against 1,006), which freezes the reaction to sliding (the 50 N lock) and leaves the throttle open; the rear stays more saturated (rear left wheel, s 722-726: g 0.34 to 0.45 against 0.49 to 0.60).
- **Exit of 8-9**: minimum speed 153 against 147 km/h, very variable from one lap to the next in the port (148 to 157); the port lets go of the brake 2 m earlier and sets off more slowly.
- **Vita cost** (walks ahead, f1ef6e9: 0.3 taken out of 5.6 per frame): an exact take-up is possible without touching the result. The walk done ahead starts at the start of the tick with the gaps of the previous tick (`lam_car_e`, `lam_line_e` are set by `aim_prepare` just before the walk); the tick's walk compares them bit by bit (`WalkIn`) and does the walk again as soon as they differ. Computing at the start of the tick, on a copy of the Bot, what `aim_prepare` will set (latitude of the car at its waypoint, line latitude at the aimed waypoint, with the fade's step), without side effects or a draw of `game_rand()`, would bring back the take-up for a car alone or one that does not change line; the bit-by-bit comparison keeps the result exact (`walkcheck`) whatever the take-up rate. Not done: to be measured in the Vita's performance pass (copy of a Bot per car and per tick on the steps' thread against one walk per car on the worker threads).

**What the player sees change**:
- All the AIs have the game's engine: the clutch friction (`ClutchFriction` of the HDV) taken out of the torque, the boost and the ram air added. They accelerate a little less hard (BMW F1 2007: 2 to 3 % in each gear, as in the game), brake a little harder off the throttle, and their tables (braking points, planned acceleration) follow; at Montréal the BMW handed to the AI laps in 76.7 s instead of 76.4 (game 76.9) and burns 3.22 L per lap instead of 3.18 (game 3.27).
- Their revs follow the wheels exactly: they shift up a tick earlier, stay less long at the limiter, and the revs of the port's telemetry (word `telem`) are the game's to the line.
- The player's car handed to the AI keeps all the grip of its tyres (S = 1, unchanged since f1ef6e9, now proved by the game's recording).

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; 24 of the 32 outputs of `refs.sh` identical to `refs_base` (f1ef6e9); only the AI's modes change, through the torque: `aibrake` (table: brake power 7.71 → 7.86 m/s² at 38 m/s, the engine braking gaining `ClutchFriction`; stop 0.15 s earlier), `aicap` (steering 0.877 → 0.747 at the limit, lets go at 30.2 s instead of 31.1, the same 9.20 m/s²), `aicap_nsc` (steering 0.204 → 0.205), `aicap_rt` (lets go at 36.7 s instead of 44.2, the same 11.31 m/s²), `aispin`, `aispin_ae` (speeds to 1/100), `aistatic` (holding throttle at 28 m/s 0.43 → 0.48: weaker engine), `drive` (slower acceleration: 44.1 → 42.9 m/s at 20 s, 57.6 → 57.5 m/s at 60 s; revs followed at the end of the pass). Smoke (Brianza_JR, race of 12 AIs): different from `log_ref_current.txt` from step 60 (ai0 on the grid, revs 1,277 → 1,265 rpm: idle torque minus `ClutchFriction`), race ended the same way (5 laps, 4.0 L remaining, back in the pits), `workers=0` and `workers=2` identical to the byte. `simscan`: `phys_ai_ahead` writes nothing, lets nothing escape, reads the same shared variables (plus the constant `RAD_TO_RPM` through `engine_curve_seg`); 39 functions reached instead of 35 (`ai_torque_parts`, `engine_curve_seg`, `ai_engine_follow`, `ai_rpm_top`), no draw; new calls outside the file `floorf` and `sim_expf` (the bell of the multipliers, the port's function). Cost on PC (smoke, one thread): step 0.244 → 0.253 and 0.221 → 0.225 ms per frame on the two `prof` blocks (two points of the curve per torque evaluation, found in a single search of the engine's points), within the noise of the measurement. VPK built without a warning.

### Player's car under the AI compared with the real game: steering of the slow corners (measurement of 19 November 2026, still open)

Continuation of the Montréal sections above (the game's recording 024, laps 2 and 4 to 12; port 90b6fe0, `port_apres_couple_ia.csv`). **Question**: why does the port steer 2 to 4 m later than the game at the hairpin (steering 0.08 against 0.02 at s 2,664)?

**Method**: the steering of `spec_steer.md` §3.1 to §3.7 (current waypoint, memory of the passing, slot `AIAimSpeedsPerWP`, aimed point on the line segment, arc tangent branch, ÷ 0.98 L, L = 30° for the BMW) computed again at each line of telemetry from the recorded position, heading and speed, on the raw dry line of the AIW; then, the other way round, the aimed latitude that has to be assumed to find the recorded steering again (local tool `telem_cmp/tools/steer_rec.py`, outside the repository). The port was also recorded with local columns (removed) of its aiming.

**What is established**:
- In the port, at the hairpin, the aimed latitude is exactly the line at the aimed waypoint (offset o₁ zero, bounds of the tick never active); the adjusted line moves there by ±0.14 m at most, and the line is brought back to the road edge − 1.5 m at waypoints 492 to 494.
- On the straights and the fast corners (3-4, 8-9), the game and the port ask for the same aimed latitude within 0.1 m, except three isolated waypoints (0.3 m); at the entry of the last chicane (31 m/s), 0.35 to 0.4 m.
- At the slow corners, below 30 m/s (the first threshold of the BMW's `AIAimSpeedsPerWP`: 1-2, 6-7, hairpin), the game's steering asks for an aimed latitude **0.4 to 0.9 m further inside** than the port's (hairpin, aimed waypoints 495 to 503: 0.8 to 1.1 m against 0.15 to 0.35 m from the raw line; 1-2: 0.5 to 0.8 against 0.15 m); equivalently, an aimed point about half a segment length (2.5 m) further along the line. That is the game's earlier steering at the hairpin, which makes its front saturate (U ≈ 3) and keep the brake down to 54 km/h.
- The computation of the slot and its fraction (`sub_42C020`, read again) is the port's; the memory of the passing (`sub_425CC0`: Q on the perpendicular of the passed waypoint, ℓ_p its length) too.

**Settled on 19 November 2026** (section "the point of the car that the controller reads" below): the controller measures the car by its point R, at the nose (`sub_595520`). **Leads not settled at the time**: the point P of the car that the controller reads (the port takes the car's origin, not the CG that the telemetry gives; the reconstruction of the port's steering fits with a point about 0.6 m in front of the CG; the deduced latitude moves by 0.45 m per metre of P at the hairpin, and the effect grows with the curvature, like the measured gap); the rate of the waypoint step (the game recomputes there the car's latitude and the "on the track" flag only at a new waypoint); the game's adjusted line (moves accumulated over the loaded AIW). Nothing is ported for lack of a rule as read.

**Unchanged and open**: hairpin 53.0 against 66.6 km/h; rear wheel saturated under braking in 2nd on 65 % of the lines against 33 %; exit of 3-4 (throttle, kerb, counter-steering); lap 76.67 against 76.90 s; fuel −1.5 %; turnings over at the chicane 0 to 2 out of 12 in both.

### AI: obstacle marks of a car off the track, pit straight of Montréal (the game's rule) (19 November 2026, `spec_erreurs.md` §8)

**What the user saw** (Montréal, practice 1, 9 AIs, the user's BMW `NH07` handed to the AI at 7.5 s, journal of the port built on 90b6fe0): in the middle of the pit straight, two laps out of three, the BMW braked from 260 to 97 km/h, then from 256 to 65 km/h (waypoints 783 to 7), without any caution state (`yel=0 yq=0 ys=0 yst=0`), while a yellow flag was shown "in the pits". The real game shows the same yellow, but its AIs do not slow down.

**Reproduced** (copy of the `UserData` of the user's `run` folder, read only; words `drive log nopad lanelog steps=1 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@T`, T = 3, 5, 6, 8, 9, 10, 12, 14 s, 80,000 frames, 11 to 12 laps each) with a local recording, removed, of what lowers the caps and the walk of each car on the track. With T = 8 s, the BMW goes off at the last chicane (t 112 s) into the pit entry and then stays along the lane's wall, 11 m to the left of the track, at 1 m/s, in 1st, steering at full lock towards the track (it moves 4 m in 4 s: the blocking check does not see it), its waypoint still on the main path (the reacquisition looks for another waypoint only beyond 56.6 m). As an ordinary slow car, it set at each tick the obstacle mark on the next waypoint of the main path, band [−15.8; −6.4] m, speed 1 m/s: a car of the straight at −3.8 m, 2.6 m outside the band, was allowed 1 × (1 + 2.6) = 3.6 m/s at that point and braked down to 20 m/s. The steward shows at the same time the local yellow of this slow car: that is the yellow "in the pits" that both games show. The seven other tests have no car stuck there and nothing slows down.

**The game's rule** (`sub_425CC0`, `sub_4237E0`, `sub_42D260`, `sub_4296F0`, `sub_429A30`, `sub_42B5B0`; §8 of the spec): the "on the track" flag (`0x5978`: latitude of the car at its current waypoint between the road edges ± 1 m) is tested before each obstacle mark: the mark of the ordinary slow car (which also needs a current waypoint on branch 0), the lane's braking mark (branch 1), the mark of the slow human car, those of recovery modes 0, 1, 3, 2 and 4 and of the retirement. Only the mark "until it becomes sound again" does not depend on the car's place. A slow or stopped car beyond the road edge + 1 m therefore marks nothing; the cars of the track see it only through the pack (which sets aside a car off the road + 2.5 m).

**The port** set the ordinary mark wherever the car was and on any branch, tested the road edge itself (1 m inside the game's) for the recovery and the retirement, the widths + 2.5 m for the lane's mark (since cb2102d), and nothing for the human player. It now does the game's rule (`ai_steps.c` `on_track_at`, `warn_behind`, `lane_brake_mark`, mark of the human player).

**Checked** (PC, `--Headless`, sound at 2 %):
- **Montréal, the eight tests**: before, test T = 8: 4,544 readings of a slow mark set by the BMW stuck in the lane, 29 recordings of AIs below 45 m/s in the straight (waypoints 775 to 790 and 0 to 8; 65 to 75 m/s elsewhere), the BMW itself just as slow; after: no mark read, **no slow AI in the straight** (the stuck BMW stays in the lane: see below). The seven other tests are identical before and after to the line (lines of the AIs and of the car handed to the AI), 9 to 12 entries into the lane each.
- **Brianza_JR** (copies of `runsmoke`, words of cb2102d): race of 3 laps with 12 AIs and practice 1 of 60 min with 12 AIs identical to 90b6fe0 to the line (lines of the AIs, of the lane, replacements; 1,085 and 11,174 lane marks): still **no rear hit in the lane** (in the race, a brush at 6.1 m/s with the car served at the neighbouring stall, as before).
- **Smoke** (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): different from `log_ref_current.txt` from step 4,140: the player's car (`walldrive`), stopped against the wall 4.8 m beyond the edge, no longer marks the track; the AIs that pass it brake less (ai4: margin of the walk −26.8 → −8.1 m/s, low bound −8.9 → −5.0 m); race ended the same way (5 laps, 3.9 to 4.2 L remaining, back in the garage), `workers=0` and `workers=2` identical to the byte.
- Harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` and the 32 outputs of `refs.sh` identical to `refs_base` (90b6fe0; `ai.c` is not in the harness). `simscan`: `walk_item` writes nothing and reads the same variables; `physics.c` and `track.c` unchanged. VPK built without a warning.

**Still open**:
- The rate of the flag: the game recomputes it (with the latitude `0x5744`) only at a new waypoint or when the reachable range is recomputed; the port at each tick (a fraction of a second of difference). The projected speed (floor `flt_74B4F4`) of the marks of the recovery modes is not taken up.
- The car that stays along the lane's wall at 1 m/s, steering at full lock, for several minutes: not examined (the game also shows a slow car in the pits that day; nothing says yet whether it clears it).

**What the player sees change**:
- A slow or stopped car off the track (beyond the road edge + 1 m: grass, wall, pit lane running along the track) no longer makes the AIs passing on the track brake. At Montréal, no more braking on the pit straight when a car is stuck in the lane, even with the yellow flag shown.
- The player stopped off the track no longer makes the AIs slow down; stopped on the track (or within 1 m of the edge), still does.
- An AI braking hard in the pit lane warns the following ones only if it is less than 1 m beyond the lane's edges (2.5 m before).

### Player's car under the AI compared with the real game: the point of the car that the controller reads, the latitude of the waypoint step, the slot at the stall (the game's rule) (19 November 2026, `spec_steer.md` §3.8 bis, `spec_garage.md` §3.6, `spec_speed.md` §3.3 b)

Continuation of the section "steering of the slow corners" above (the game's recording 024, laps 2 and 4 to 12; port: the same words, 30 min of session; "before" = 90b6fe0, identical to f7c1fe5 to the byte for the car alone, `telem_cmp/releves_port/port_apres_couple_ia.csv`; "after" = this work, `port_apres_point_r.csv`). **What remained**: at the hairpin the game steers 2 to 4 m earlier (steering 0.02 / 0.08 / 0.18 at s 2,660 / 2,664 / 2,668 against −0.02 / 0.02 / 0.17); below 30 m/s, the game's steering asked for an aimed latitude 0.4 to 0.9 m further inside than the port, that is an aimed point about 2.5 m further on.

**1. The point of the car that the controller reads** (`sub_595520`, `sub_595200`, `sub_425CC0`, `sub_421A30`, `sub_42C020`, `sub_429D50`; `spec_steer` §3.8 bis). The waypoint step and the steering measure the car neither by its CG nor by the origin of its model: by the placement's **reference point R** (`spec_placement` §3.3), at the car's nose, on the CG's axis, at the level of the front supports, put in the world by `sub_595520` (CG + M·(0; R_y; z_min)). From R start: the reacquisition beyond 56.6 m and the nearest waypoint, the passing test, the search for the new W₀, the memory Q of the passing, the distance g = ‖P − Q‖ that the slot and the first segment of the braking walk read, the car's latitude (0x5744), the "on the track" flag, the radii of the reachable range and the straight line of the speed, and in the steering the nose's straight line (t), the distance D and the arc cosine branch. The port took the car's origin. On the BMW F1 2007, R is 2.08 m in front of the CG and 0.23 m below it (`spin_front_z` −2.078 m, checked against the line). **Proof in the game's recording**: the steering of `spec_steer` computed again at each line of 024 from a point taken c metres in front of the recorded CG, root mean square gap to the recorded steering at the hairpin 0.168 (c = 0), 0.121 (0.6 m), 0.072 (1.2 m), **0.026 (1.95 m)**, 0.029 (2.1 m), 0.051 (2.4 m); the same minimum at 1-2 (0.078 → 0.015), 6-7 (0.060 → 0.015), 8-9 (0.032 → 0.020) and at the chicane (0.049 → 0.018). After: the aimed latitude that has to be assumed to find the recorded steering again (local tool `steer_rec.py`, P = R) is the game's within a few centimetres at the hairpin (waypoints 488 to 501) and at 8-9 (366 to 396); before, 0.4 to 1.1 m of gap.

**2. The car's latitude and the "on the track" flag are recomputed only at a new waypoint** (`sub_425CC0`) or when the aiming has left the reachable range (flag 0x3F00): the latitude from the line point of the waypoint that the step has just passed, the flag with the widths of the new W₀; in between, both stay. The port measured them at each tick on the current waypoint. The port's other readers (pack, lane, recovery, stalls, obstacle marks: `car_lat`, with the origins of the other cars) keep the origin and their own rate: the game reads 0x5744 and the CG there (`sub_430A90`, `sub_42D9D0`), not read again yet (with R alone, the pack's bounds mixed the nose's latitude and the lateral gap of the origins: contacts at the stall).

**3. The longitudinal position of the tick's bounds** (`sub_427F30` at 0x427FCA): that of the **CG**, in 3D; the port took the origin, in x and z.

**4. At the stall** (`sub_429D50`, `spec_garage` §3.6, `spec_speed` §3.3 b corrected). Within ½ K of the stall, the walk sets the slot to 0 after the tick's (the car aims at the current waypoint, at the stall's latitude): the port kept the tick's slot. And the first point of the walk takes the threshold (0 at the stall) only on the **grid cell** of a formation stop (0x57BC, `spec_formation_stop`), not on the waypoint of the stall's lane, which receives only the curvature 0.8: the brake of the approach stops the car within 0.5 m of its stall or beyond. The port held the car at 0 as soon as it had passed that waypoint: measured by its nose, it stayed 0.8 to 1.3 m before its stall, in gear at the holding throttle, until the end of the session (practice of 60 min at Brianza_JR: 4 cars out of 12 stuck after their first stop).

**The port** (`ai_field.c`): fields `ref`, `cgw` (pulled with the car, `pull_car`), `step_w`, `stall_aim0`; `mark_pass`, `past_plane`, `reacquire`, `ref_lat`, `ray_lat`, `reach_range`, `aim_prepare`, `aim_bounds`, `aim_steer`, `walk_in` (g of the walk), `plan_walk`, `approach_stall`.

**Figures** (game = 024, laps 2 and 4 to 12; before = 90b6fe0, laps 2 to 12 without turning over; after = laps 2 to 12; minimum speed in km/h, range and median; maximum slide of the body in degrees, median):

| | game (024) | before | after |
|---|---|---|---|
| Corner 1-2 | 90.1–91.5 (90.9), slide 5.6 | 88.8–91.6 (89.8), 6.1 | 89.6–90.6 (89.9), 4.4 |
| Corner 3-4 | 113.1–117.8 (114.0), slide 12.8 | 115.7–118.1 (117.3), 9.9 | 119.0–122.1 (120.5), 8.0 |
| Corner 6-7 | 91.5–94.1 (92.3), slide 6.9 | 93.3–96.7 (94.4), 7.7 | 96.7–97.6 (97.2), 5.1 |
| Corner 8-9 | 144.7–148.8 (146.6), slide 8.0 | 148.2–157.2 (153.1), 4.9 | 155.4–158.9 (158.1), 4.4 |
| Hairpin (s 2,682) | 52.5–53.5 (53.0), slide 6.8 | 65.2–66.9 (66.6), 3.7 | 61.1–62.0 (61.6), 2.9 |
| Chicane | 105.2–116.0 (114.0) | 118.1–120.0 (118.5) | 77.3–119.7 (118.2) (one spin) |
| Steering at the hairpin, s 2,656 / 2,660 / 2,664 / 2,668 / 2,672 / 2,676 | −0.006 / 0.020 / 0.081 / 0.177 / 0.294 / 0.342 | 0.014 / −0.018 / 0.020 / 0.171 / 0.261 / 0.201 | 0.017 / 0.000 / 0.075 / 0.183 / 0.221 / 0.137 |
| Brake on (> 0.5): 1-2 / 3-4 / 6-7 / 8-9 / hairpin / chicane | s 162.4 / 651.0 / 1,157.2 / 1,925.3 / 2,588.7 / 3,813.5 | 162.8 / 651.0 / 1,156.4 / 1,924.7 / 2,589.5 / 3,814.4 | 161.4 / 649.7 / 1,154.8 / 1,922.8 / 2,588.2 / 3,811.9 |
| Brake let go (< 0.5): 3-4 / 6-7 / 8-9 / hairpin | s 704.5 / 1,226.7 / 1,982.7 / 2,677.8 | 705.5 / 1,228.2 / 1,980.5 / 2,672.2 | 703.0 / 1,224.3 / 1,979.3 / 2,669.6 |
| Laps (average) | 76.50–77.32 (76.90) | 76.50–77.02 (76.67) | 76.6–77.8 (77.07) |
| Full throttle per lap | 51.6 s | 50.7 s | 50.4 s |
| Fuel per lap | 3.274 L | 3.224 L | 3.209 L |
| Turning over at the chicane | 2 out of 12 (laps 1 and 3) | 1 out of 11 | 0 out of 11 (one spin, 50°) |

By section against 024 (cumulative time): before, the port gained 0.10 s from 500 to 1,000 m and lost 0.07 s from 2,000 to 2,500 m; after, it gains 0.14 s from 500 to 1,000 m (3-4 faster at the apex), loses 0.08 s from 2,000 to 2,500 m and 0.08 s from 2,500 to 3,000 m (exit of the hairpin), and 0.13 s at the chicane (the lap of the spin).

**Still open** (measured, not ported for lack of an established rule):
- **Braking points** 1 to 2.5 m earlier than the game (one tick at these speeds): the walk now measures from the nose like the game (1.5 m more than before); before, the origin made up for it. Cause not found (decelerations of the table, curvature of the line, gaps of the walk).
- **Fast corners** (3-4, 6-7, 8-9): the port brakes earlier, finds itself slower at the same abscissa, lets go of the brake earlier (at 8-9 around 170 km/h against 167, zero brake at 160 against 157) and takes the apex 5 to 12 km/h faster. The game, faster at the entry, keeps the brake full on with the front tyres saturated (g 0.49 to 0.89 at s 1,978-1,984), its rear saturates (g 0.66 to 0.82) and the body slides up to 6° at light throttle (reaction to sliding); at 3-4 the game's rear stays saturated (g 0.13 to 0.45) up to s 736 with the throttle open and the slide stays at 8-10°, the port's falls back to 1-2° from s 722.
- **Hairpin**: 61.6 against 53.0 km/h; the steering is now the game's up to s 2,668, but the port arrives 4 km/h slower at the braking (exit of 8-9) and lets go of the brake at s 2,670 against 2,678.
- The readers of a car's latitude in the pack, the lane, the recovery and the stalls (`car_lat`, origin, at each call; the game: 0x5744 and the CG), the flag of the obstacle marks (`on_track_at`), the first point of the walk on the grid cell of a formation stop (0x57BC).
- Braking in 2nd (rear wheel saturated) and fuel (−2 %, full throttle 50.4 against 51.6 s per lap): not taken up.

**What the player sees change**:
- All the AIs aim from their nose, like the game: at the slow corners they steer earlier and tighten the apex (hairpin of Montréal: the BMW handed to the AI steers at s 2,664 like the game, minimum speed 66.6 → 61.6 km/h, game 53); they brake about 1 m earlier and take the fast corners a little faster at the apex (3-4: 117 → 120 km/h, game 114); the BMW laps in 77.1 s instead of 76.7 (game 76.9).
- In the last half distance to their stall, the AIs aim at the current waypoint and dive towards their place; none stays stopped before its stall.

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` and the 32 outputs of `refs.sh` identical to `refs_base` (`ai.c` is not in the harness). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): different from `log_ref_current.txt` from step 660 (start: ai0 on waypoint 26 instead of 25, its nose having passed it; collision counter of the AIs); the player's car (`walldrive`, full throttle, steering straight) diverges by 1 cm at 14 s (wake of the AIs in front of it), turns differently against the wall, sets off along the straight and leaves the map: `CrashRecovery` puts it back to its last safe pose 121 times ("crash-track", every 5 s, throttle still full on); race ended the same way (5 laps, 4.0 L), the AIs about 2 s later, still in the lane at the end of the 20,000 frames; `workers=0` and `workers=2` identical to the byte. Brianza_JR, 12 AIs, word `lanelog`: race of 3 laps (13 entries, one stop during the race) **without contact in the lane** (base: a brush at the neighbouring stall); practice of 60 min (58 entries, 12 services at the stall, 46 returns to the garage; base 57, 11, 46) **without a rear hit**, one side-by-side brush at the end of the session (base: two) and two contacts after `XPITOUT` with a car of the track (base: one). `simscan`: `walk_item` writes nothing, lets nothing escape and reads the same 28 shared variables; `physics.c` unchanged. Cost: two more transforms into the world per car and per tick (R and the CG, `pull_car`) and the step's latitude computed only at a new waypoint; the `prof ai` blocks of the smoke identical (before 0.01 / 0.02 ms, after the same), step of the pass 0.251–0.253 → 0.264–0.271 ms per frame, the difference coming from the unchanged physics of another scenario (the `walldrive` player who drives instead of staying against the wall); nothing in `port.h`. VPK built without a warning.

### Player's car under the AI compared with the real game: the game's point in all the readers, the drag of the tables, the coupling of the AI's tyre (the game's rule) (19 November 2026, evening, `spec_speed.md` §8, `spec_ai_physics.md` §29 and §30, `spec_peloton.md`, `spec_erreurs.md` §9)

Continuation of the previous section (the game's recording 024, laps 2 to 12; port: the same words, "The port's telemetry", 120,000 frames; "1248596" = `telem_cmp/releves_port/port_apres_point_r.csv`; "tables" = 10c9edd; "after" = 2146d44, `port_apres_couplage.csv`). **What remained**: the readers of a car's place outside the controller kept the origin; the brakings came 1 to 2.5 m (one tick) too early; at the fast corners the port let go of the brake earlier, took the apex 5 to 12 km/h too fast and did not keep the game's slide; the hairpin at 61.6 km/h (game 53.0).

**1. The game's point in all the readers** (`sub_430A90`, `sub_42D9D0`, `sub_4210F0`, `sub_4212B0`, `sub_422720`, `sub_4246B0`, `sub_423890`, `sub_4296F0`, `sub_429A30`, `sub_42B5B0`, `sub_426D90`, `sub_4237E0`, `sub_4318C0`, `sub_425CC0`, `sub_429D50`). The game reads the car's latitude in the step's field (0x5744: point R of the nose, at the passed waypoint, recomputed at a new waypoint) in the line requests, the pack, the lane's queue, the recovery (modes 0 to 4), the retirement (target and brake of state 5) and the human → AI prologue; the other cars by their CG (distances, waypoint of the other, latitude λ_o, gaps d and y); the window of interest subtracts g (0x586C); the marks and the reversing test the step's flag (0x5978). The mark of a slow car takes the latitude of its CG at the current waypoint and is set on the previous one (+0x194, behind the nose), not on the next; the step's marks (lane, slow car) are set for all the cars before all the controllers, those of the recovery and of the retirement in the car's tick, before its passes. The first point of the walk on the cell of a formation stop (0x57BC) takes the threshold. The human → AI prologue takes o₁ = t_v − line at the aimed waypoint. The port measured all this from the origin, at each call, on the current waypoint, and set the marks after the car's passes (`ai_drive.c` `step_lat`, `ai_steps.c` `step_marks`, `ai_drive.c` `car_lat`, `ai_traffic.c` `gather_near`, `pit_file`, `traffic_step`, `ai_lines.c` `post_mark`, `ai_steps.c` `warn_behind`, `lane_brake_mark`, `ai_player.c` `pl_prologue_offset`, `ai_walk.c` `plan_walk`).

**2. The drag of the tables** (`sub_598D90`, `sub_59A800`, `sub_4217B0`, `sub_593C60`, `sub_593CF0`; `spec_speed` §8.2). Cause of the tick: the game stores in the tables a drag coefficient k_tr (+0x37F4) that adds to the aero's drag the rolling resistance of the four tyres at the load of 64 m/s (`RollingResistance` / vertical stiffness / effective radius, 0.225 of the load per front tyre, 0.275 per rear tyre), brought back to v²; the deceleration planned by the walk, the coasting band of the pedals, the slipstream and the holding throttle read it. The port put the aero's drag alone there. BMW F1 2007: 0.911 instead of 0.751, 1.5 m/s² more in the planned deceleration at 280 km/h: the game's walk knows it can brake later. Before 1248596, the measurement from the origin (1.5 m behind the nose) made up for it. What was read again without a difference (order of the step, g and v of the walk, first segment, solving of the time, smoothing, output of the pedals) is in §8.1 of the spec; the steering computed again from the recording confirms that g is measured from the nose.

**3. The step's acceleration** (`sub_59A920`, `sub_425CC0`, `sub_593F50`, `sub_41AEE0`; `spec_speed` §8.3-8.4). The rolling resistance of the acceleration estimate is taken at the load of the speed (downforce included), not at the static load; a_m is computed at the larger of the expected speed of the previous tick and the speed, at the waypoint nearest the CG, floor 0. Small effect on the BMW.

**4. The coupling of the AI's tyre is a drag** (`sub_592B30`; `spec_ai_physics` §30, corrects §12). The game adds F_y · (s_y / max(|v|; 13)) · (1 − p_player / p_AI) to the force along the wheel's axis that points towards the back of the car (positive for a tyre that brakes): with the player's peak above the AI's (BMW: `AIPeakSlip` 0.06-0.07, `AITireModel` 0.30, factor ≈ −0.67), it is a drag of about 10 % of the lateral force at 9° of slip, 400 to 700 N per tyre. The port made it a push forwards. Proof in 024: at the exit of 3-4 (s 708-716), throttle and slip equal, the game's car lost 4 to 7 m/s² more along its trajectory than the port's; with the drag the loss is the same.

**Figures** (minimum speed in km/h and maximum slide of the body in degrees, medians of the laps; "on": decision line before the first line of brake > 0.05; "let go": first line below 0.5 after full brake; steering at fixed abscissas, medians):

| | game (024) | 1248596 | tables | after |
|---|---|---|---|---|
| 1-2: on / let go / vmin / slide | 160.1 / 235.9 / 91.1 / 5.5 | 159.4 / 232.6 / 89.9 / 4.4 | 160.7 / 236.7 / 89.9 / 5.7 | 161.1 / 234.3 / 89.4 / 7.6 |
| 3-4 | 649.1 / 704.5 / 114.1 / 12.7 | 647.0 / 703.0 / 120.5 / 8.0 | 647.6 / 704.2 / 119.0 / 11.2 | 648.4 / 703.2 / 116.2 / 14.5 |
| 6-7 | 1,154.4 / 1,226.6 / 92.4 / 6.9 | 1,152.5 / 1,224.3 / 97.2 / 5.2 | 1,154.4 / 1,227.6 / 94.9 / 7.8 | 1,155.8 / 1,224.7 / 94.8 / 6.0 |
| 8-9 | 1,922.5 / 1,982.6 / 146.6 / 7.5 | 1,920.7 / 1,979.3 / 158.1 / 4.4 | 1,922.1 / 1,982.3 / 152.1 / 5.9 | 1,922.2 / 1,980.9 / 152.2 / 5.8 |
| Hairpin | 2,586.3 / 2,677.8 / 52.8 / 6.8 | 2,585.6 / 2,669.6 / 61.6 / 3.1 | 2,587.2 / 2,677.8 / 54.8 / 6.1 | 2,586.9 / 2,674.8 / 58.8 / 4.5 |
| Chicane | 3,810.7 / 3,890.0 / 114.0 / 10.2 | 3,809.6 / 3,887.2 / 118.2 / 17.7 | 3,811.1 / 3,890.3 / 117.4 / 7.4 | 3,811.0 / 3,889.5 / 114.1 / 28.5 |
| Steering 3-4, s 690 / 700 / 710 / 720 | 0.073 / 0.143 / 0.051 / −0.222 | 0.062 / 0.133 / −0.008 / −0.079 | 0.066 / 0.137 / 0.037 / −0.184 | 0.065 / 0.137 / 0.011 / −0.092 |
| Steering 8-9, s 1,970 / 1,980 / 1,990 | 0.071 / 0.140 / 0.077 | 0.070 / 0.122 / 0.047 | 0.068 / 0.132 / 0.058 | 0.069 / 0.132 / 0.063 |
| Steering hairpin, s 2,660 / 2,664 / 2,668 / 2,672 / 2,676 | 0.020 / 0.081 / 0.178 / 0.294 / 0.341 | 0.000 / 0.075 / 0.183 / 0.221 / 0.137 | 0.004 / 0.087 / 0.189 / 0.275 / 0.280 | 0.006 / 0.085 / 0.186 / 0.275 / 0.248 |
| Laps (without turning over) | 76.90 (76.50–77.32) | 77.07 (76.65–77.77) | 76.63 (76.40–77.03) | 77.43 (76.95–77.98) |
| Full throttle per lap | 51.6 s | 50.4 s | 50.2 s | 51.2 s |
| Fuel per lap | 3.274 L | 3.209 L | 3.223 L | 3.289 L |
| Turning over at the chicane, laps 2 to 12 | 1 (and lap 1) | 0 | 1 | 1 |
| Slides of more than 25° at the chicane, laps 2 to 12 | 2 | 0 | 0 | 7 |

By section against 024 (cumulative time): "tables" gained 0.10 s from 750 to 1,000 m (3-4 faster at the apex) and 0.24 s at the chicane; "after" loses 0.08 s from 250 to 500 m (exit of 1-2), 0.10 s from 1,250 to 1,500 m (exit of 6-7) and 0.17 s at the chicane (slides), the rest within ±0.06 s.

**Brianza_JR, 12 AIs, word `lanelog`** (copies of `runsmoke`): race of 3 laps **without contact in the lane** (12 entries, no stop during the race that day; 1248596: 13 entries, one stop); practice of 60 min: 58 entries, 12 services at the stall, 58 returns to the garage (like 1248596), **no car stuck before its stall** (4 s at most below 1 m/s in the lane), **no rear hit**; one contact after `XPITOUT` with a car of the track (1248596: two) and three side-by-side brushes of a car diving towards its stall with the car served at the neighbouring stall at the end of the session (1248596: one). Formation and standing start (`form1`): the 12 AIs stop on their cells within 0.12 m of the places of 1248596.

**Still open** (measured):
- **Hairpin** 58.8 km/h (game 53.0): the game keeps the brake at B_max up to s 2,678 with its front tyres saturated (g 0.40 to 0.47, steering 0.31 to 0.34); the port steers less at the apex (0.25 to 0.28), its front tyres saturate less (0.58 to 0.65), U² is smaller, the brake's scale drops back (0.58 to 0.73 from s 2,670) and it lets go at s 2,675.
- **Corner exits**: the body's slide falls back faster than in the game (3-4: 2 to 4° at s 724-730 against 8°); the game's steering counter-steers longer; 8-9 stays at 152 km/h (146.6); at the chicane the BMW goes into a big slide 7 laps out of 11 against 2 in the game.
- **Lap** 77.43 s against 76.90; braking in 2nd: rear wheel saturated on 69 % of the lines against 49 % (same measurement; 67 % at 1248596); fuel +0.5 %.
- Car of the human player: the 40 Hz object receives the origin (`spec_controle_ia` §10.1); not read beyond that.

**What the player sees change**:
- All the AIs place themselves, follow each other and overtake according to their nose (their latitude) and the centre of gravity of the other cars, like the game: distances and side-by-side positions a little different at contact (half a length of difference between the origin and the CG of a single-seater).
- A slow car on the track warns those following it through the waypoint it has just passed, behind it, and no longer two waypoints ahead: the cars behind it see it at the same place as in the game; all the cars of the pack see the marks of the same pass.
- The AIs brake later (about one tick at 250-300 km/h, 1.5 to 2.5 m) and keep the brake on longer: they know they are slowed down by the rolling resistance of their tyres. At Montréal the BMW handed to the AI puts on and lets go of its brakes within a metre of the game.
- An AI sliding sideways loses speed as in the game (the drag of its tyres in slip): slower corner entries, more slide at the fast corners (3-4: 14.5°, game 12.7°), slower exits, a little more fuel; in a long slide (spin) the car stops faster. The BMW laps Montréal in 77.4 s (game 76.9).

**Tests**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; at 10c9edd the 32 outputs of `refs.sh` identical to `refs_base`; after the coupling, 24 identical, the 8 modes of the AI change: `aicap` (lateral acceleration held 9.26 / 9.22 / 9.20 → 8.84 / 8.92 / 8.90 m/s², lets go at 21 to 23 s instead of 30 to 60), `aicap_nsc` (9.43 / 10.21 / 10.47 → 9.23 / 9.97 / 10.21), `aicap_rt` (10.84 / 11.09 / 11.31 → 10.70 / 10.95 / 11.15), `aispin` and `aispin_ae` (after the flick of the steering the car sideways slows down: 22.6 → 0.8 m/s at 11.9 s for the Hammer), `aibrake`, `aistatic`, `drive` (1 rpm, 1 N, 2 mm). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): the game's point alone differs from `log_ref_current.txt` from step 1,080 (ai1: cap B 70 → 71 m/s, the pack's geometry between CGs); the final version from step 660 (ai1 at the start, 4,140 → 4,136 rpm); race ended the same way (5 laps, AIs in the lane or in the garage at the end), the `walldrive` player replaced 107 times instead of 121; `workers=0` and `workers=2` identical to the byte. `simscan`: `walk_item` writes nothing, lets nothing escape and reads the same 31 shared variables as at 1248596; `phys_ai_ahead` reaches the same writes (`track_ground`: `g_tq_calls`, `g_tq_us`) and reads as at 1248596. Cost on PC (smoke): `prof ai` blocks nearly unchanged (0.01 ms per frame before, 0.02 ms after); cornering speeds computed 81–94 → 83–100 per frame; additions: the step of each car before the controllers (one latitude at each new waypoint, two marks at most), the search for the waypoint of the CG (2 to 4 waypoints per car and per tick), k_tr at each build of the tables; nothing in `port.h`. VPK built without a warning.

### Player's car under the AI compared with the real game: the side force on the floor's axes, the engine in neutral and after a change, the recovery in the pit lane, the starter at the switch (game's rule) (20 November 2026, `spec_ai_physics.md` §31 and §32, `spec_erreurs.md` §10, `spec_controle_ia.md` §15)

Follows the section above (real game's recording 024, laps 2 to 12; port: same words, "The port's telemetry", 120 000 frames; "before" = main 983f332, kept outside the repository as `telem_cmp/releves_port/port_avant_983f332.csv`; "side force" = rule 1 alone, `port_mtl8_force_seule.csv`; "after" = this work, `port_apres_mtl8.csv`). **What remained** (`docs/ROADMAP.md`, "AI at Montreal compared with the real game"): hairpin 60.1 km/h at its slowest against 52.8, turns 8-9 152.1 against 146.6, slides of more than 25 degrees in the last chicane 5 laps out of 11 against 2, corner exits losing the slide too soon, rear wheels saturated under braking in 2nd gear on 66 % of the lines against 49 %, lap 0.6 s too slow.

**What the recording showed.** In curved braking (pedal 0.7 to 0.95, steering 0.1 to 0.2) the port decelerated 5 to 12 % more than the game (24.0 / 24.3 / 30.1 against 22.8 / 22.7 / 26.8 m/s^2 at 60 / 100 / 140 km/h), straight braking being equal; out of turns 8-9 (3 g across, full throttle, same slip and loads) the game accelerated 1 to 1.5 m/s^2 more. So the port arrived 2 to 4 km/h slower at the apex of the slow corners, released the brake earlier, saturated its front tyres less (smaller U, `spec_speed` §7.1) and steered less. In the game's garage exit (recording 015), at full lock and 6 to 10 m/s, the car accelerated at 6.4 to 7.7 m/s^2 on the 0.8 pedal that gave it 4.7 m/s^2 in a straight line: a steered wheel pushes the car forward.

**1. The side force on the floor's axes** (`sub_592B30`; `spec_ai_physics` §31). On a ground whose normal is within 0.995 of the car's vertical, the AI tyre measures the slip across the wheel along (cos a ; -sin a) of the car's x and z, a the wheel's angle, but sends the side force back along (cos a ; +sin a): a steered tyre pushed sideways pushes the car forward by F_y sin a instead of holding it back by as much. The force along the wheel goes back along its own axis. The port sent the side force along the axis it measured it on.

**2. The engine in neutral** (`sub_598880`, `sub_5A1630`; §32): free of the wheels during a change, the engine turns `EngineInertia` + `ClutchInertia`, not `EngineInertia` alone (also when it runs down with no fuel). The blip of a downshift now matches the game to the fourth digit (engine speed / (ratio x rear wheels) on the two lines in neutral, to 2nd: game 0.9513 / 1.0196, before 0.9647 / 1.0235, after 0.9509 / 1.0193; the regulator's pedal of the second line 0.33 / 0.23 / 0.33).

**3. The first pass after a change** (`sub_597890`, `sub_598880`; §32): the pass takes the engine's torque at the engine's speed of the last pass's end and checks it against the coupled speed of that pass (0 after a pass in neutral): above it no drag. The first pass in gear after a change therefore has no engine braking. The port took the coupled speed of the pass itself. Braking in 2nd gear in a straight line: rear / front wheel spin 0.9865 (game), 0.9811 (before), 0.9864 (after).

**4. The recovery in the pit lane** (`sub_4318C0`, `sub_42D260`, `sub_429800`; `spec_erreurs` §10): the game runs the slide and stuck detection and the recovery modes at every tick its state machine drives the car, the pit lane and the ways out of the garage and of the stall included. The port ran them on the track only. Needed with rule 1 at Brianza_JR (below).

**5. The starter at the switch** (`sub_59F670`; `spec_controle_ia` §15, which corrects §10.2): the object's starter timer takes the full model's time left. A car handed to the AI before its engine had started (3 s into a session at Montreal, the BMW's starter taking 3.7 s) stayed in its garage with its engine off for the whole session; it now starts its engine and leaves at the green. Real game: recording 021 (rTrainer, StarterTiming 1.5 s), handed over at 1.17 s with the engine off, engine at idle at 1.52 s.

**Figures** (game = 024; before = 983f332; after = this work; medians of the laps under 80 s; "on": the line before the first brake over 0.05; "off": the first line under 0.5 after full brake; minimum speed in km/h; body slip at its largest in degrees):

| | game (024) | before | side force alone | after |
|---|---|---|---|---|
| Turns 1-2: on / off / vmin / slip | 160.1 / 235.9 / 99.1 / 5.5 | 161.9 / 234.3 / 97.9 / 5.0 | 160.0 / 235.2 / 99.3 / 5.3 | 160.7 / 236.3 / 99.7 / 5.5 |
| Turns 3-4 | 649.1 / 704.5 / 114.1 / 12.7 | 648.6 / 703.4 / 116.0 / 14.3 | 648.2 / 704.5 / 113.9 / 13.8 | 648.4 / 704.3 / 113.4 / 13.8 |
| Turns 6-7 | 1154.4 / 1226.6 / 92.4 / 6.9 | 1156.5 / 1225.1 / 94.6 / 5.6 | 1154.7 / 1226.1 / 94.1 / 6.2 | 1155.1 / 1226.5 / 93.8 / 6.1 |
| Turns 8-9 | 1922.5 / 1982.6 / 146.6 / 7.5 | 1922.2 / 1981.2 / 152.1 / 7.1 | 1921.9 / 1981.9 / 149.4 / 5.9 | 1921.8 / 1982.8 / 148.8 / 5.7 |
| Hairpin | 2586.3 / 2677.8 / 52.8 / 6.8 | 2587.8 / 2674.3 / 60.1 / 4.2 | 2587.0 / 2677.8 / 53.0 / 6.6 | 2586.7 / 2678.0 / 52.3 / 6.8 |
| Last chicane | 3810.7 / 3890.0 / 114.5 / 9.6 | 3811.5 / 3889.6 / 114.1 / 11.1 | 3811.2 / 3890.2 / 113.8 / 8.7 | 3811.7 / 3890.3 / 113.9 / 7.0 |
| Steering at the hairpin, s 2668 / 2672 / 2676 / 2680 | 0.178 / 0.294 / 0.341 / 0.266 | 0.190 / 0.270 / 0.227 / 0.168 | 0.191 / 0.277 / 0.285 / 0.177 | 0.187 / 0.286 / 0.311 / 0.233 |
| Body slip out of turns 3-4, s 720 / 724 / 728 / 732 | 9.7 / 8.1 / 7.7 / 8.4 | 4.5 / 2.6 / 1.3 / 3.7 | 7.7 / 5.0 / 2.4 / 3.7 | 7.6 / 5.5 / 3.3 / 5.0 |
| Body slip out of turns 8-9, s 1990 / 1996 / 2002 | 5.8 / 6.0 / 3.9 | 4.8 / 2.6 / 0.7 | 5.6 / 4.6 / 1.7 | 5.5 / 4.8 / 1.6 |
| Deceleration in curved braking, 60 / 100 / 140 km/h (m/s^2) | 22.8 / 22.7 / 26.8 | 24.0 / 24.3 / 30.1 | 22.7 / 23.0 / 28.3 | 22.9 / 23.0 / 27.9 |
| Braking in 2nd: a rear wheel saturated / rear over front spin | 49 % / 0.9865 | 66 % / 0.9814 | 68 % / 0.9811 | 57 % / 0.9864 |
| Slides over 25 degrees in the last chicane, laps 2 to 12 | 2 | 5 | 1 | 1 |
| Laps (mean, range; laps over 80 s left out) | 76.94 (76.50-77.32), 11 of 11 | 77.58 (76.92-78.42), 8 of 11 | 76.96 (76.52-77.90), 11 of 11 | 76.95 (76.60-77.65), 11 of 11 |

By section against 024 (cumulated time, 250 m sections): before, the port lost 0.08 s from 250 to 500 m, 0.11 s from 1 250 to 1 500 m and 0.04 to 0.06 s in each section from 2 000 to 2 750 m; after, every section is within 0.03 s of the game except 2 250 to 2 500 m (+0.07 s, the exit of 8-9) and the last chicane (-0.34 s: the game scrubs its speed over the second kerb on 8 of its 11 laps, down to 105 to 131 km/h, the port on 3 of 11, the others at 133 to 137 km/h).

**Brianza_JR, 9 AI** (copies of `runsmoke`, word `lanelog`): race of 3 laps unchanged in outcome (9 lane entries, 9 cars home, no contact in the lane; before: one); formation and standing start: the 9 cars stop on their slots within 0.13 m of before's places. Practice, 60 min: 44 lane entries, 9 services at the stall, 35 returns to the garage, as before; but with rule 1 alone the cars, faster in the 90 degree turn out of their garage (the push of the steered wheels), hit the lane's outer wall and three of them stayed pinned there to the end of the session (18 entries only); with rule 4 the stuck detection backs them off: wall contact in a garage exit up to 18 s (before: 0.3 s at most).

**Remains open** (figured):
- **Turns 8-9**: 148.8 against 146.6 km/h; the port brakes 0.5 m earlier, then lifts at the exit (front grip 0.90 to 0.94 at s 2 082 to 2 096: F^4 of the slip reaction) where the game stays at full throttle.
- **Corner exits**: the slide still falls 2 to 4 degrees sooner out of 3-4 (s 724 to 732) and 8-9 (s 2 002); the port opens the throttle sooner at the apex (3-4, s 714 to 717: 0.49 / 0.86 against 0.25 / 0.53), the game's front staying saturated longer.
- **Braking in 2nd**: 57 % against 49 % of lines with a rear wheel saturated (the mean spins are now the game's).
- **Last chicane**: the port passes the second kerb clean on 8 laps of 11, the game on 3 (0.34 s a lap).
- **Garage exit**: the game holds the off-road cap of 0.8 for the whole straight out of the garage (recording 015, 1.1 s), the port for 0.9 m (its range flag 0x3F00 is raised at every tick of the straight: the latitude and the flag are measured again each tick, and the car comes on the road + 1 m sooner); with rule 1 this makes the turn out of the garage at Brianza_JR wide. Not read further.
- The human player's car measured at its origin by the 40 Hz object (`spec_controle_ia` §10.1).

**What the player sees change**:
- Every AI car: its steered front tyres push it forward in corners as in the game: it carries more speed into slow corners, keeps the brake longer with its fronts sliding, turns in harder and slides more out of the corners (the BMW at Montreal: hairpin at 52 km/h as in the game, laps of 76.9 s as in the game); at full lock out of a garage it accelerates harder.
- Every AI car: the blip of a downshift rises as in the game, and the first instant in gear after it has no engine braking: the rear wheels slip less after each downshift under braking.
- An AI car stuck against a wall in the pit lane or out of its garage reverses and frees itself, as on the track.
- A car handed to the AI while its engine is still being started starts it and drives away.

**Checks**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)` unchanged; 24 of the 32 outputs of `refs.sh` identical to `refs_base` (983f332); the 8 AI modes change: `aicap` (lateral acceleration held 8.84 / 8.92 / 8.90 -> 9.28 / 9.10 / 8.95 m/s^2, the car no longer breaks away before 60 s), `aicap_nsc` (9.23 / 9.97 / 10.21 -> 9.81 / 10.46 / 10.61), `aicap_rt` (10.70 / 10.95 / 11.15 -> 11.25 / 11.24 / 11.40), `aispin` and `aispin_ae` (the slalom of full-lock flicks at 0.6 pedal now gains speed: 46.7 and 62.2 m/s at most instead of 36.7 and 36.1: the push of the steered wheels, the game's rule; the mode's "speed must never grow" was the port's own expectation), `aibrake` (downshifts: 5 026 -> 5 027 rpm at 0 s, 2 776 -> 2 794 at 4 s; same stop), `drive` (upshifts 10 to 20 rpm higher), `aistatic` (2 mm). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): different from `log_ref_current.txt` from step 60 (ai0 on the grid in neutral, 1 265 -> 1 268 rpm: the engine and clutch inertia at idle), race finished the same way (5 laps, the cars in the lane or in their garage at the end); `workers=0` and `workers=2` identical byte for byte. `simscan`: `phys_ai_ahead` reaches the same writes (`track_ground`'s counters) and reads as before, 42 functions; `walk_item` writes nothing and reads the same 31 shared variables; no `game_rand()`. Cost (smoke, one thread): steps 0.269 -> 0.250 ms per frame, `prof ai` 0.11 -> 0.12 ms (one more vector per tyre and pass), within the noise of the measure; nothing in `port.h`. VPK built without any warning; `tools/check_build.py` passes (81 files).

### AI: the way out of the garage, the lane's reachable range (game's rule) (20 November 2026, evening, `spec_garage.md` §8)

Follows the section above. **What was seen**: with the side force of the steered wheels (rule 1 above), the AI cars of Brianza_JR leaving their garage in a 60 min practice touched the lane's outer wall for up to 18 s (before: 0.3 s at most). The port's garage exit at Montreal also left the off-road throttle cap of 0.8 after 0.9 m, where the real game holds it for the straight and half of the turn into the lane (recording 015).

**1. The reachable range of the lane's states** (`sub_42C020`; `spec_garage` §8): at every tick the state machine sets the range to +-100 m in the lane (state 9), +-2 m on the straight out of the garage (state 11), the road edges in state 19. The aimed latitude no longer leaves it, so the car's latitude and its flag "on the track" are measured again only at a new waypoint.

**2. The waypoint step on the straight out of the garage** (`sub_4625A0`, `sub_425CC0`, `sub_427C50`): the step runs for every car at every tick; the nose already past the lane's nearest waypoint takes the next one at once (Montreal: 851 instead of 850).

**Measured**: Montreal, garage exit of the BMW F1 2007 against recording 015: pedal 0.8 for the whole straight and the first 0.6 s of the turn as in the game, speed, steering and yaw rate within 0.1 to 0.4 m/s, 0.1 and 0.05 rad/s up to 1.7 s after the start (before: pedal 1 after 0.5 s, 0.4 to 1 m/s too fast in the turn). Laps 2 to 12 unchanged within the run-to-run spread (hairpin 52.6 km/h, game 52.8; turns 8-9 148.8; median lap 77.18 s, game 77.03; slides over 25 degrees in the last chicane 4 of 11, game 2).

**Brianza_JR**: unchanged by these two rules (the rF3's nose stands 0.19 m inside the lane's road + 1 m in its garage: no cap; the cars leave at full throttle). Practice of 60 min: 44 lane entries, 9 services, 35 returns as before; wall contact out of the garages still up to 10 s. **Cause**: rule 1 of the section above: with it removed (test only), the contacts fall back to 0.3 s at most. Out of the garage the rF3 reaches 8.6 m/s after the 4 m of `GarageDepth`, and at full lock the push of its front tyres raises it to 11 m/s in the turn, which then needs more than its grip within the 8 m left to the wall. The real game has the push at low speed too (recordings 015 and 021: +2 to +3 m/s^2 at full lock in the turn out of the garage, BMW and rTrainer); no rule was found that would keep the game's turn tighter there, and there is no recording of the real game at Brianza_JR. Open (roadmap).

**Real game's recording 026** (21 November 2026: Brianza_JR, the BMW F1 2007 handed to the AI in its garage at 2.4 s, practice; the port with the same words and `veh=NH07.VEH`): the port's way out follows it to the line. Straight at full throttle, 6.7 m/s^2 in both; the turn to full lock 0.15 m earlier in the port (car's origin at z -246.70 against -246.85, 7.6 against 7.7 m/s), then the same pedal sequence (0.50 / 0.18 / 0.03 / 0.05) and yaw rate (0.31 / 0.44 / 0.56 / 0.68 rad/s) tick after tick. They part 0.4 s into the turn: the game's left rear wheel is unloaded on the lane's edge at 0.45 s, the port's right front at 0.50 s; the controller freezes its slip reaction for 5 ticks in both, but with the front wheel off the ground the port's front use blend drops and its throttle cap recovers at once (the game's stays at about 0.5): 14.0 m/s at the apex instead of 13.2, the car 0.28 m wider (its CG at z -255.02, the game's at -254.74), the wheel back at full lock 0.1 s longer. Which wheel lifts depends on where the car crosses the edge; no rule difference was found there.

**AI fields at Brianza_JR, 60 min practice**: with the cars of the series of 026 (`OWChallenge06`, F1 2007 cars), wall contacts out of the garages of 0.2 to 0.6 s (42 lane entries, 7 services, 35 returns to the garage); with the rF3 of the smoke's profile, up to 9 s (unchanged).

**Checks**: harness unchanged (`ai.c` is not in it): `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, the same 24 of 32 outputs identical to `refs_base`. Smoke: against the previous section's reference, first difference at step 19 200 (ai0 in the lane at the end of the race: its bound `hi` 4.3 -> 6.6 m, the lane's range); `workers=0` and `workers=2` identical byte for byte. Brianza_JR race of 3 laps: 9 entries, 9 cars home, no contact in the lane; formation: the cars on their slots within 0.13 m. `simscan`: `walk_item` writes nothing and reads the same 31 shared variables. VPK without warning; `check_build.py` passes.

### The human player's car at its place, every car's lap distance at its place; a car handed to the AI along a wall; the rF3's way out of the garage against the real game (the game's rule) (21 November 2026, `spec_controle_ia.md` §16, `spec_classement.md` §1, `spec_erreurs.md` §3.4)

Follows the section above (roadmap, "Player's car and cars handed to the AI").

**1. The human player's car at its place** (`sub_593310`, `sub_578840`, `sub_5A1630`, `sub_56AF30`; `spec_controle_ia` §16). The 40 Hz object of the player's vehicle receives at every step of the full model the body's CG + R o, o being the whole car's CG aimed at by the placement less the body's CG (`MbCar.o`): the whole car's CG fixed to the body, the point `phys_draft_point` already gave the wakes. Section 10.1 of the spec called it "the origin". Every reader of a vehicle's place reads that position (+0x2898), an AI car's being its CG: the AI's readers of the other cars (the pack `gather_near`, the lane's queue `pit_file`, the traffic `traffic_step`, the lane test of a garage exit `lane_busy_behind`, the start lanes `start_lanes`, the marks of a slow human car), the files and the safety car (the 3D distance of the file law, the leader's lap distance for the release, the safety car's wait for the head, the queue's view, the player's pass before the line), the raw, cut and order lap distances (`sub_595920`, `sub_595A30`, `sub_4840F0`) that the order, the gaps, the HUD's icons, the local yellows and the Automap read, the reference time at the car's place (`sub_595B50`), the judge of the player (`sub_46B7D0`: cut track, wrong way, blue flag between the objects' positions), the commissioner's incidents and Vehicle Removal (`sub_5A0DA0`). The port gave all of them the origin of the player's model and, in the lap distances, the blue flag, the steward and the incidents, the AI cars' origins too (their CG everywhere else). Now the human car is read at its place (`ai.c` `g_pl_x`, set at each tick from its pose and `phys_place_offset`; `race.c` `place_of`, `player_place`, `player_score`) and the AI cars at theirs (`bot_point`, `bot_lap_s`, `ent_point`, `ai_point`). The timing triggers are still crossed by the origin (the game interpolates the crossing time from two other points of the car, `sub_595580`: not read further). The contacts between the player and the AI (the AI's collision pass against `PhysRival`, the pose and the box) are the physics' own geometry and do not change.

**2. A car handed to the AI along the pit lane's wall** (roadmap item of 19 November 2026, built on 90b6fe0: at Montreal the BMW handed to the AI at 8 s left the track at the last chicane into the pit entry and stayed along the lane's wall at 1 m/s). On main (0d6960f) the case is no longer seen: Montreal, 9 AIs, `drive log nopad lanelog telem steps=1 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@T`, T = 3, 5, 6, 7.5, 8, 9, 10, 12 and 14 s, 80,000 frames, each on main and on this branch (the handed car's telemetry identical to the byte between the two): the car stays slower than 3 m/s for more than 5 s only at the end of the session in its garage, and once (T = 5 s, 519 s) against a barrier off the track at 0.12 m/s, which the stuck sample frees after 4.5 s (reverse, then away). What the game does with a car that keeps moving (`sub_429800` read again; `spec_erreurs` §3.3, §3.4, §3.7): the stuck sample is the 3D distance of the object's position over 4 s, under 1 m; the slide counter needs more than 0.5 rad between the nose and the velocity above 0.5 m/s; Vehicle Removal needs 30 s within 3.4 m of a point; the waypoint step reacquires beyond 56.6 m only. None of them sees a car moving 4 m in 4 s along a wall 11 m from the line: the game leaves it there, as the port does (the real game also showed a slow car in the pits that day). No change.

**3. Brianza_JR, the rF3's way out of the garage against the real game** (the user's recordings `telem_reel_1121/rfvita_telem_027.csv` to `030.csv`, "Team rFactor #21", `rF321.VEH`, the garage at x 289.80, z -242.42, the car handed to the AI in it; the port: `drive log nopad telem lanelog steps=1 opponents=0 track=Brianza_JR rfm=OWChallenge06.rfm veh=rF321.VEH cmd=Toggle_AI_Control@1.7`, 6,000 frames). The user checked in the real game that its AI cars also touch the wall out of their garage. Turn-in = the first line with |steering| > 0.5; times after it:

| | game 027 | game 028 | game 029 | game 030 | port |
|---|---|---|---|---|---|
| Turn-in: time after the start, CG z, speed | 2.05 s, -246.59, 5.35 m/s | 1.90 s, -246.69, 5.59 | 1.87 s, -246.57, 5.51 | (recorded late) -246.58, 5.34 | 1.80 s, -246.61, 5.32 |
| Widest point of the turn: CG z at x | -255.14 at 278.59 | -255.82 at 277.85 | -255.12 at 278.58 | -255.13 at 278.59 | -255.25 at 279.08 |
| Speed in the turn (steering > 0.3) | 6.03-11.34 m/s | 6.06-12.04 | 6.06-11.33 | 6.09-11.34 | 5.96-11.31 |
| Wheel unloaded on the lane's edge (load under 100 N) | RR 0.28 s, FR 0.63 s | FR 0.28 s, RL 0.60 s, RR 0.70 s | RR 0.28 s, FR 0.30 s | FR 0.63 s | RR 0.28 s, FR 0.30 s |
| Wall contact | none seen | none seen | none seen | none seen | none (no contact record) |

Against 029 tick by tick: the same pedal sequence on the edge (0.42 / 0.64 / 0.77 / 0.80 from 0.275 to 0.35 s; port 0.42 / 0.63 / 0.75 / 0.80), the same wheel unloaded at 0.30 s (FR), the speed within 0.07 to 0.14 m/s for 1.3 s, the car 0.04 to 0.14 m wider at the end of the turn. 028, the game's widest exit (0.7 m wider and 0.7 m/s faster than its three others), holds the pedal at 0.8 for 0.85 s after the turn-in instead of 0.75 s: the game's own spread. Practice of 60 min with 9 rF3 AIs (copy of `runsmoke`, `drive log lanelog track=Brianza_JR steps=1 nopad`, 230,000 frames): 8 contacts with the lane's wall on the way out, 0.2 to 6.1 s (three over 2 s, the longest at the last garage, x 356), every car freed by the recovery, as on main to the line. No difference from the game measured: closed.

**What the player sees change**:
- The AI cars see the human player's car at its centre of gravity, as they see each other: in a pack, at the start, in the lane and behind a slow player they keep their gaps from that point (on the rTrainer about a metre behind the model's origin).
- The order, the gaps, the lap distance of the HUD and of the Automap, the blue flags, the cut track and Vehicle Removal measure every car, the player's and the AI's, at its centre of gravity: two cars side by side or a car about to be lapped are placed as in the game, a few tenths of a metre apart from before.

**Checks**: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, the 32 outputs identical to `refs_base`; PC harness (`-DMB_DOUBLE -DPHYS_DOUBLE`) `final x -222.46 (wall -252.6)`, the 32 outputs identical to `refs_pc` (`physics_aero.c` gains `phys_place_offset` only). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical byte for byte; against `log_ref_current.txt`, from step 60 only the AI cars' lap distances (`fx`, `sp`: 1 m less on the grid, the CG behind the origin) and the order's distance column (`ord`) differ, every other field identical to the end (step 19,920): the `walldrive` player never comes near the AI cars. Brianza_JR, 9 AIs: race of 3 laps with the player standing on its slot (`race drive log simlog lanelog laps=3 track=Brianza_JR steps=1 nopad`): the AI lines differ from step 3,960, the cars passing the player's car at the start (caps 66 -> 67 m/s, positions within 0.3 m), race ended the same way (9 lane entries, every car home, no contact with the player); formation and standing start (`form1`): 9 entries, 10 replacements as on main; practice of 60 min identical to main (the player in its garage). Montreal (`drive log nopad telem steps=1 opponents=0 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@4`, 120,000 frames): the telemetry identical to main to the byte; `summary.py` against 024: laps 77.18 s (game 76.94), hairpin 52.5 km/h (52.8), turns 8-9 148.7 (146.6). `simscan`: `phys_ai_ahead` writes only `g_tq_calls` and `g_tq_us` as before, `walk_item` writes nothing and reads the same 31 shared variables. Cost: one transform a tick for the human car's place and one for each AI lap distance; the `prof ai` lines of the smoke unchanged (pre 0.01, post 0.02 ms per frame). `check_build.py` passes, VPK and PC built without a warning, `doc_refs.py` 0 broken.

### AI: the steering's heading on straights and the throttle behind the safety car against the real game (the game's rule) (21 November 2026, `spec_steer.md` §0 and §3.7, `spec_speed.md` §3.4, `spec_peloton2.md` §1.6)

The user's two observations, on every track and car: on a straight the port's AI cannot hold its steering wheel still (it oscillates), where the real game's wheel is calm; in a group the port's AI jerks the brake and the throttle, where the real game's is smooth.

**Method.** The real game's recordings of a car driven by its AI (the `tools/telemetry` plugin, rows of 1/40 s): `rfvita_telem_020.csv` (Montreal, BMW `NH07.VEH`, 12 laps of practice with AIs on the track), `024` (the same alone), `026` (BMW at Brianza_JR), `031` (rF3 `rF321.VEH` at Jacksonville500 among AIs, laps at about 70 m/s) and `032` (alone). The port's recordings with the test word `telem` in the same conditions ("The port's telemetry"; 9 opponents, `opponents=9`). Straights: the AIW line turns by less than 0.02 rad from 40 m behind to 80 m ahead, speed over 25 m/s, stretches of 3 s or more. Measured there: the steering's change per tick (RMS), the steering and the yaw rate high-passed (1 s mean removed), the dominant frequency of the steering. In traffic: the pedals' episodes where the car alone (024) is flat out and off the brakes. Then, in the port, local debug columns (removed) followed the steering law and the gap keeping tick by tick.

**1. The heading of the steering law** (`sub_425CC0`, `sub_593310`, `sub_421A30`). The waypoint step writes the heading the steering and the pack read (+0x5854..+0x585C) as (-sin yaw, sin pitch, -cos yaw), the yaw and the pitch being the angles the AI's body extracts from its matrix after each pass (pitch = -asin of the nose's height, yaw = the angle of the nose's horizontal part). Its horizontal part is a unit vector whatever the pitch. The port took the nose of the matrix normalised in 3D: its horizontal part was cos(pitch) long. In the arc cosine branch of the steering (aimed waypoint on a branch other than 0, car off the track, nose across the segment: the pit lanes, a long pit exit, the garages) the cosine then never reached 1, so the angle never fell under the pitch: on a straight the wheel flipped from +pitch / lock to -pitch / lock and back every two or three ticks. The arc tangent branch (the track) reads the heading through n = u x h only: there the change is a hair (the pitch's term over a tilted normal). The port now builds the heading as the game does (`ai_drive.c` `aim_steer`).

| Jacksonville500, rF3 among 9 AIs, straights | real game 031 | port before | port after |
|---|---|---|---|
| Steering change per tick (RMS) | 0.00054 | 0.00338 | 0.00036 |
| Steering high-passed (RMS) | 0.0018 | 0.0039 | 0.0013 |
| Yaw rate high-passed (RMS, rad/s) | 0.0133 | 0.0219 | 0.0110 |
| Dominant frequency of the steering | 0.75 Hz | 4.25 Hz | 0.75 Hz |
| Pit exit straight of lap 1 (s 1638-1948 m, 250 km/h): change per tick, standard deviation | 0.00062, 0.0042 | 0.01290, 0.0147 | 0.00054, 0.0035 |
| Whole run over 20 m/s: steering reversals (change over 0.002) per second | 0.49 | 0.82 | 0.61 |

At Montreal (BMW, alone) the straights were already calm and stay so (change per tick 0.00086 in 024, 0.00062 after); the pit lane's steering change per tick at pit speed (50-62 km/h) falls from 0.127 to 0.017 (the real game 0.022 to 0.046 in 015, 020 and 024).

**2. The throttle while the safety car is out** (`sub_426D90` at 0x426F58; `spec_speed.md` §3.4 point 6). The flag the pedals test there, `byte_B21C94`, is the safety car's state, first byte: active (`spec_safetycar.md`, the state at 0xB21C94). While it is set, every controller (the safety car's own included), after ceiling B took the line speed and before the passes of B and A: within 5 m/s of ceiling A and with the hold throttle h not above the throttle, the throttle goes no higher than h (1 + x) under A or h (1 - x) + x over it, x = 0.2 (A - v). The queue behind the safety car (formation laps, cautions) thus closes on its file law with a throttle near the hold one instead of the passes' full throttle and lift. The port had no such step (`ai_tick.c`, the pedals of `ai_tick`). Jacksonville500, NSCRS, rolling start behind the safety car, the player's car under the AI among 9 AIs, the first minute of the formation (about 100 km/h): throttle change per tick (RMS) 0.147 -> 0.045, share of the ticks on the brake 38 % -> 7 %, throttle reversals 4.2 -> 1.6 per second; the second minute 0.168 -> 0.095, 29 % -> 15 %.

**3. The gap keeping's walk** (`sub_4251F0`, `spec_peloton2.md` §1.6). When the gap would close at the other car's acceleration, the walk along my waypoints takes as expected speed R + H only where that is under my speed, and elsewhere keeps the last one (the game's running margin H - v + R: the speed changes only while it is negative); the port took my speed again there (`ai_traffic.c` `keep_gap`).

**Read again and found equal to the port** (the gap keeping `sub_4251F0`, the ceiling primitive `sub_422610`, the root of the closing time `sub_420DE0`, the pedals `sub_426D90`): the follower's gap, its margin and the root, the ceiling with its floor, the passes of B (2 dt) and A, the output smoothing (3, 2, 1)/6. Behind a car at the safety distance at the same speed the law switches its ceiling on and off from one tick to the next (too close by a few centimetres: V* = v + e; the other a few centimetres per second faster: no ceiling), so the throttle goes from the hold throttle to full and back every 0.15 to 0.3 s and the brake gets short taps: Montreal, race start among 9 AIs, the brake 0.5 to 0.65 for 2 or 3 ticks every 0.25 s at 25 m/s 8 m behind a car. This is the game's law as read; no recording of the real game in a race pack exists to compare (in practice, 020, the real game also has short brake taps in traffic: 1.23 a minute of 0.17 s, peak 0.53). Not ported, the same in a single-class field: the other car's length L_o (the port takes its own).

**What the player sees change**:
- In the pit lanes, out of the garages, on a long pit exit (Jacksonville500's runs 1650 m beside the track) and wherever the AI leaves the track, the AI's steering wheel and front wheels stay still on a straight instead of shaking at 4 Hz.
- Behind the safety car (formation laps, cautions), the queue holds its speed on a steady part throttle instead of alternating full throttle and brake.

**Checks**: harness, float: 32 outputs identical to `refs_base` (`highest origin after the hit 0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`); PC (`-DMB_DOUBLE -DPHYS_DOUBLE`): 32 identical to `refs_pc` (`final x -222.87 (wall -253.0)`); `ai.c` is not in the harness. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical byte for byte; main gives `log_ref_current.txt` again to the byte; after, the first difference is at step 720, two seconds into the start: ai0's engine speed 6931 -> 6995 (the launch in the pack: the gap keeping's walk and the heading), its steering equal to the printed digit. `simscan`: `phys_ai_ahead` reaches the same writes as on main (`physics.c` and `track.c` unchanged; the changes are in the controller). Races, main against this work (9 AIs, the player's car under the AI): Brianza_JR race of 10 laps and race of 6 laps with a rolling start, Jacksonville500 race of 12 laps with cautions: every car finishes, no recovery, no retirement, the same laps; Montreal race of 6 laps: every car finishes, no recovery (after, the player's car spun at the last chicane on its second lap and lost 40 s); Brianza_JR practice of 60 min (copy of `runsmoke`): the same laps, recovery seconds 23 -> 15. Montreal alone (four hand-over times, 35 laps on main, 31 after): lap 77.05 -> 76.83 s (the game 76.94), hairpin 52.5 -> 52.2 km/h (the game 52.8; lap-to-lap spread 0.5), the 3-4 and 8-9 exits' slides unchanged. In two of the four runs on main and two of the four after, the car is caught at the wall of the last chicane's exit and stays there (roadmap, "AI at Montreal compared with the real game"). Brianza_JR, the rF3's way out of the garage: identical for the first 5.5 s (turn-in at 1.83 s, z -246.57; widest point z -255.30). VPK without warnings, PC build without warnings, `tools/check_build.py` 85 common sources compiled.

### Player's car under the AI compared with the real game: N passes a tick on the PC, the AI tyre's vertical rate at the hot pressure (the game's rule) (21 November 2026, `spec_ai_physics.md` §34, `spec_ia_suspension.md` §2)

Follows the section above (roadmap, "AI at Montreal compared with the real game"). **Method**: the real game's recording 024 (BMW `NH07.VEH` alone, laps 2 to 12) against the port's recordings with the same words ("The port's telemetry"), 120,000 frames, eight hand-over times per build (`cmd=Toggle_AI_Control@T`, T = 3, 4, 5, 6, 7, 8, 9 and 12 s), the laps pooled; the PC build (double, the AI at 53 bits) and the float build (the Vita's simulation: the PC built without `MB_DOUBLE`, `PHYS_DOUBLE` and `AI_EVAL_DOUBLE`); "before" = main 9dd19ee.

**1. N passes a tick on the PC** (`ai_tick.c` `ai_call_passes_of`; `sub_5A1290`, `spec_ai_physics` §2.1). The game runs an AI call of 1/40 s in N = `AIMinPassesPerTick` passes, N + 1 past `AIRotationThreshold`. The port counts the passes of a call of dt as ceil(dt x 40 x N), at least N; with the PC's evaluation in double ("Multibody in double precision on the PC", fourth part) 0.025f x 40 x 3 is 3.0000000447 and its ceiling 4: from that change every AI car of the PC took N + 1 passes at each tick (the BMW 4 instead of 3), the Vita N. The tick's count dt x 40 is now rounded to a float before the product, the same on both machines. Found through the differential: the sign of the rear wheels' spin difference changes from one line of 1/40 s to the next on 75 % of the lines at full throttle in 7th gear and 84 % in 5th in the game (`spec_ai_physics` §25: the lock swaps the two wheels at each pass, an odd number of passes swaps them at each line), and so in the float build; the PC before 1 % and 3 % (an even count of passes hides the swap); after 75 % and 84 %. The `prof` line's passes per frame: PC 2.9 before, 2.3 after (float 2.3).

**2. The AI tyre's vertical rate at the hot pressure** (`physics.c` `ai_tyre_rate`; `sub_583D50`, called with the setup's pressure by the AI's preparation `sub_5A1630` and its tyre's fitting `sub_5A0870`; `spec_ai_physics` §34). The AI's k_t is `SpringBase` + `SpringkPa` x P0 (`Temperatures[0]` + 273.16) / (`Temperatures[1]` + 273.16): the setup's pressure brought to the optimum temperature (the TBC's reader stores `Temperatures` optimum first). The port took the setup's pressure as it is. k_t sets the series spring, the rolling resistance, the deflection of the effective radius (r_eff += 0.25 (`Radius` + |w| `RadiusRPM` - Fz / 2 k_t - r_eff)) and the rolling drag of the tables. BMW F1 2007 at 135 kPa: 235 instead of 249 kN/m, the deflection 6 % too large, the effective radius 0.45 to 0.55 mm short at 250 to 300 km/h. Full throttle in a straight line:

| | real game (024) | port before | port after |
|---|---|---|---|
| Front spin over speed, 6th at 250-260 km/h / 7th at 290-300 (rad/m) | 3.0853 / 3.0964 | 3.0893 / 3.1012 | 3.0855 / 3.0965 |
| Revs over speed, 6th / 7th (rpm per km/h) | 66.077 / 60.274 | 66.199 / 60.399 | 66.073 / 60.273 |
| Acceleration in 6th at 250-260 km/h / in 7th at 290-300 (m/s^2) | 3.762 / 0.519 | 3.723 / 0.468 | 3.763 / 0.518 |
| Speed at s 1,900 / 3,600 / 3,800 (top, before the last chicane) (km/h) | 287.0 / 298.1 / 300.0 | 286.3 / 297.3 / 299.2 | 287.0 / 298.1 / 300.0 |

The same rate gives the player's provisional placement (`sub_578840` calls `sub_583D50` with the setup's pressure, `spec_pneu_joueur` §2, "provisional k"); the port's multibody placement takes the cold pressure there. Not changed (the player's physics, not measured).

**Figures** (medians of the laps under 80 s; the rear "saturated" = a rear wheel with g < 1 on the lines in 2nd gear with the brake over 0.5 and the steering under 0.05; "rolled over" = a roll over 80 degrees between s 3,890 and 4,100; "caught" = a run whose car stays against the wall out of the last chicane to the end; the PC and the float build after both rules):

| | game (024) | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| Laps (mean) | 76.94 | 76.90 | 76.98 | 76.97 | 76.93 |
| Hairpin / turns 8-9, vmin (km/h) | 52.8 / 146.6 | 52.8 / 149.1 | 52.3 / 148.0 | 52.4 / 148.9 | 52.6 / 148.4 |
| Body slip out of turns 3-4, s 720 / 724 / 728 / 732 (degrees) | 9.7 / 8.1 / 7.7 / 8.4 | 7.1 / 4.7 / 2.7 / 4.2 | 7.3 / 4.8 / 2.9 / 4.4 | 7.4 / 5.0 / 2.9 / 4.4 | 7.3 / 5.1 / 3.4 / 4.9 |
| Body slip out of turns 8-9, s 1,996 / 2,002 / 2,008 | 6.0 / 3.9 / 2.4 | 4.8 / 2.0 / 1.5 | 5.1 / 2.2 / 1.6 | 4.8 / 1.8 / 1.4 | 4.9 / 2.0 / 1.4 |
| Braking in 2nd: a rear wheel saturated | 49 % | 61 % | 59 % | 57 % | 58 % |
| Last chicane, s 3,940 to 4,060 (s); laps under 135 km/h at s 3,980 | 2.939; 8 of 11 | 2.678; 27 of 69 | 2.878; 37 of 88 | 2.740; 36 of 84 | 2.696; 29 of 83 |
| Laps rolled over at the last chicane | 2 of 13 (020: 0 of 13) | 8 of 85 | 25 of 104 | 19 of 100 | 16 of 99 |
| Runs with the car caught at the wall | none in 024 and 020 | 2 of 8 | 0 of 8 | 0 of 8 | 1 of 8 |

**What is left open** (measured; no rule found):
- **Turns 8-9** (148.0 against 146.6 km/h): the speed before the braking is now the game's (288.3 against 288.2 km/h) and the deceleration tick after tick too, but the port brakes one tick earlier at turns 8-9 and 3-4 (s 1,923.5 against 1,924.5 and 649.4 against 650.9; the same point within 0.4 m at turns 1-2, 6-7, the hairpin and the chicane), arrives 1 to 1.5 km/h slower at the apex, its fronts saturate less (g 0.98 to 1.00 against 0.89 to 0.92 at s 1,988 to 1,992) and the slip reaction's F^2 leaves its throttle open (0.19 / 0.33 against 0.02 / 0.12 at s 1,992 / 1,996) where the game scrubs to its minimum.
- **Corner exits**: the same chain out of 3-4 (front g 1.00 against 0.88 and 0.91 at s 712, throttle 0.62 / 0.98 against 0.39 / 0.66 at s 716 / 718); then the right front strikes the exit kerb harder (2.9 against 1.2 kN at s 722) and the left rear grips (g 0.74 to 0.90 against 0.40 to 0.46 at s 724 to 728).
- **Braking in 2nd**: at the hairpin the port's rear wheels turn 0.4 % slower against the car from the first line in 2nd (rear spin over speed 2.883 against 2.894 rad/m) and saturate one tick earlier (the 6th line against the 7th); through the downshifts themselves (the two lines in neutral, every gear) the spins are the game's within 0.1 %.
- **Last chicane**: the time lost there is now the game's within 0.06 s (the 0.26 s the port gained before came from the PC's fourth pass), but the port rolls over on 16 to 24 % of its laps against 2 of 26 in the real game's two recordings; the strikes on the kerbs' faces (the suspension `sub_592930` and `sub_597FB0` read again, the same as the port) are the cause.
- **The car caught at the wall**: it comes from the rollovers. The car lands beyond the left road edge (latitude -11 m) and drives into the end of the pit wall (x 325.6, z -3.6); the stuck sample (`sub_429800`, read again: the bearing of the current waypoint's line point E, 0.5 rad, the 4 s deadline) reverses it 2.5 m in 1.2 s, the single driving line of Montreal's AIW turns the end of the reverse into line 8 at once (`sub_427DF0`), and the car drives into the same corner again, every 4 s: the game's rules, the same as the port's.

**What the player sees change**:
- On the PC, every AI car integrates its physics in the game's number of passes (as on the Vita): the rear wheels' swap of the differential, the kerbs and the slides as in the game (the BMW at Montreal loses again at the last chicane what the game loses there).
- Every AI car's tyres are a little stiffer (the setup's pressure at the optimum temperature): its wheels turn slower for the same speed, its revs and its top speed are the game's (the BMW at Montreal: 300 km/h before the last chicane as in the game, instead of 299.2).

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): main gives `refs_base` and `refs_pc` again; after, the 23 player outputs identical, the 9 AI modes change through the tyre's rate (`aistatic`: front compression 10.6 -> 9.2 mm, effective radius 0.3339 -> 0.3353 m; `drive`: 57.5 -> 57.8 m/s at 60 s; `aicap`: 9.28 / 9.10 / 8.95 -> 9.32 / 9.13 / 9.00 m/s^2; `aibrake`, `aicap_nsc`, `aicap_rt`, `aispin`, `aispin_ae`, `hit3nsc` by a few hundredths); `wall` unchanged (`0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `-222.40 (wall -252.6)`). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): main gives `log_ref_current.txt` again to the byte; after, `workers=0` and `workers=2` identical byte for byte, the first difference at step 300 (ai1 on the grid, 1,833 -> 1,834 rpm: the rolling resistance; the passes alone from step 660, ai0 at the start 3.1 -> 3.2 m/s), every car finishes the five laps. Brianza_JR (copies of `runsmoke`, 9 AIs): race of 15 laps, formation and standing start (`form1`, 5 laps), practice of 60 min: the same outcome as main (every car home; 9 lane entries in the races; 44 entries, 9 services and 35 returns to the garage in the practice); the rF3's way out of the garage (`exits`): turn-in at z -246.63 against -246.58 on main (the game -246.57 to -246.69), the widest point z -255.82 against -255.81 (the game -255.12 to -255.82). Jacksonville500, race of 12 laps with a caution: every car home. `simscan`: `phys_ai_ahead` reaches the same 42 functions and writes (`g_tq_calls`, `g_tq_us`), reads `KELVIN` in addition; `walk_item` writes nothing and reads the same 31 shared variables. `simreal_check` 0 differing, `check_build.py` 86 sources compiled, `doc_refs.py` 0 broken. Cost (smoke, one thread): the AI's passes 19.5 -> 13.9 per frame (the PC's fourth pass gone), `prof` ai 0.13 -> 0.12 ms per frame. VPK built without a warning.

### AI: the gap keeping behind a car against the real game's recordings (the game's rule) (22 November 2026, `spec_peloton2.md` §6)

Roadmap, "Brake and throttle jerks behind a car in green-flag running": behind a car the port's AI jerks the brake and the throttle, where the user saw the real game smooth in a group.

**The real game's recordings** (`tools/telemetry`, `UserData\LOG`, read only; the results files of `UserData\LOG\Results` say the session, the field and, through their score stream, every car's time at the three timing lines):

| Recording | Track, car | Session | The car under the AI | Traffic |
|---|---|---|---|---|
| 020 | Montreal, BMW `NH07.VEH` | practice, 9 BMWs | 1,069 s, 12 laps | behind Heidfeld at 0.15 to 0.71 s for two laps, at 0.58 to 0.10 s on the eighth, then passes him |
| 021 | Montreal, rTrainer | test day | 4 s | alone |
| 022 | Montreal, BMW | test day | no (stands) | alone |
| 023, 024 | Montreal, BMW | test day | 248 s; 1,084 s (12 laps) | alone |
| 025 | Montreal, BMW | practice, 9 AIs | no (driven by hand) | |
| 026 | Brianza Junior, BMW | practice, 9 AIs | 76 s | alone on the track |
| 027 to 030 | Brianza Junior, rF3 | practice, 9 AIs | 51, 12, 11, 28 s (garage exits) | none closer than 1.9 s |
| 031 | Jacksonville, rF3 | practice, 9 AIs | 312 s | none within 0.8 s (the nearest 22 s behind for four laps) |
| 032 | Jacksonville, NSC | test day | 184 s | alone |
| 033 | Jacksonville, rTrainer | test day | no (6 s standing) | alone |
| 034 | Jacksonville, rF3 | test day | 51 s (1 lap, a stop) | alone |
| 035 | Brianza Junior, BMW | practice, 9 BMWs | 135 s (a lap and a stop) | the nearest AI 57 s behind |
| 036 | Brianza Junior, BMW | practice, 9 BMWs | no (11 s standing) | |

No recording is of a race; only 020 has the car under the AI near another.

**Measured.** The pedals' events beyond the car alone: a brake onset (over 0.05) where the alone lap (024, median of laps 2 to 12, at the same lap distance within 10 m) does not brake, and a lift (the throttle crossing under the alone throttle less 0.4) where it does not brake; per minute, above 60 km/h, while following (020: the windows behind Heidfeld, the lap of the spin left out; the port: under 1 s to the car ahead) and alone. The port: Montreal practice, the BMW among the 9 BMWs of the series (`opponents=9`, the career's `SinglePlayerFilter` set to `BMWF1` in the test copy), the car handed over at 3 to 10 s, `seed=` 11 to 22, 12 runs of each build, PC headless, sound at 2 %.

| | following | brake onsets / min | lifts / min | alone | brake / min | lifts / min |
|---|---|---|---|---|---|---|
| real game, 020 | 166 s | 5.1 | 11.9 | 829 s | 1.2 | 5.4 |
| real game, 024 | | | | 1,000 s | 0.42 | 3.9 |
| port before | 613 s | 8.7 | 19.0 | 11,289 s | 0.77 | 5.3 |
| port after | 728 s | 10.1 | 18.9 | 11,182 s | 0.81 | 5.2 |

On the straights where the car alone is flat out: in 020 behind Heidfeld at 0.15 to 0.71 s over two laps (74 s of such straights), 1 brake tap and 3 throttle dips under 0.9; at 0.15 s (12 m at 288 km/h, the timing line at s 2,507 m) the whole back straight at full throttle, 5 km/h faster than alone (the wake). At 0.10 s (8 m, the eighth lap, moving out to pass, 6.6 s): 4 brake requests of one tick (0.21 to 0.54, the smoothing leaving 1/3 and 1/6 of it on the next two ticks), every 0.25 to 1.7 s, the throttle down to 0.22 to 0.35 for 4 or 5 ticks. The port at the same 8 m on the same straight (Montreal race among the BMWs, lap 1): requests of one tick, 0.17 to 0.72, every 0.9 to 2.1 s, the throttle down to 0.27 to 0.41: the same switching. At the safety distance the real game jerks as the port does: the law of `sub_4251F0` switches there (`spec_peloton2.md` §6.2: the walk's speed at the current waypoint saw-tooths with each waypoint). What differs is how often the car is there.

**The game's rule found** (`sub_425CC0`, `spec_peloton2.md` §6.1): the other car's acceleration trend that the gap keeping reads (0x57C8: the queue count, the root `sub_420DE0`, the formation's leader speed, the lane's braking mark) is 0.2 (|V + A 1 s| - |V|), A the acceleration of the car's last pass, for every car. The port took, for the AI cars, 0.2 x the change of the speed over the tick; the human player's had the game's form. In a corner the turn's acceleration makes it positive (a car at a steady 40 m/s under 25 m/s^2: +1.6), so behind a car in a corner the root finds no closing time where the port's did. `ai.c`, `Bot.acc_trend`. Following in the port's practices (the same 24 runs; ticks of the gap keeping behind the car ahead, decision 16): in corners the share of the ticks without a target 0.17 -> 0.27, with the walk's target 0.24 -> 0.22, with the other faster (Δv > 0) 0.40 -> 0.36; on the straights unchanged. The rates of the table do not move beyond their spread: this rule is the game's but is not what makes the port's group less calm.

**Read, not ported** (`spec_peloton2.md` §6.3): the opportunity's cancellation by another car ahead within d + 10 m (`sub_4251F0`) and the candidate test by the effective downforce (`sub_42D9D0`). Neither changes the law at the safety distance. Ported on 23 November 2026 with what they read (the candidate's F is the maximum power over mass, not the downforce): section "AI: the neighbour slots, the overtaking candidate and the opportunity's cancellation" below.

**The telemetry plugin** (`tools/telemetry/rfvita_telemetry.cpp`) also writes, at each scoring update of the game (about once a second), every car's place on the lap, position, world velocity and orientation to `rfvita_scor_<n>.csv` beside `rfvita_telem_<n>.csv` (column `t`: the telemetry file's clock). Built for the 32-bit game with Visual Studio's x86 tools: `cl /LD /O2 /EHsc /MT /D_CRT_SECURE_NO_WARNINGS rfvita_telemetry.cpp /Fe:rfvitaTelemetry.dll`, copied by the player into `<rFactor>\Plugins`.

**What a recording must give to settle it**: the real game's player car under the AI in a race pack, with the new plugin (the scoring file gives the gap to the car ahead each second): Montreal, the BMW `NH07.VEH` among the 9 BMWs of `OWChallenge06` (the car picked in the game's vehicle list, so that Auto-change Opponent List gives the BMW field), the AI handed the car on the grid, 5 laps or more. The port is then measured at the same gaps.

**Test note**: the test word `veh=` does not run Auto-change Opponent List (it runs when the player picks a car in the vehicle tree, `apps.c`): with the profile's `rtSchool` filter, the BMW at Montreal races among rTrainers, 28 m/s slower on the straights. There the port makes 140 brake taps a minute at 0.15 to 0.5 s behind them (Montreal practice, 9 rTrainers): the catching of a much slower car, not a following. The roadmap's figure of 6.9 taps and 58 dips a minute (Montreal race start, 9 AIs) does not say which field it ran with.

**What the player sees change**: behind another AI car in a corner (and in the formations and cautions, whose leader speed reads the same trend), the AI caps its speed a little less often; the cars alone are unchanged.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): 32 identical to `refs_base` and `refs_pc` (`ai.c` is not in the harness; `wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `-222.40 (wall -252.6)`). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): main gives `log_ref_current.txt` again to the byte; after, `workers=0` and `workers=2` identical byte for byte, the first difference at step 780 (ai3 two seconds into the start, x 255.30 -> 255.33: the pack reads the trend); `prof ai` 0.67 ticks a frame before and after. `simscan`: `phys_ai_ahead` writes `g_tq_calls` and `g_tq_us` only, `walk_item` nothing (31 shared reads), as on main (the change is in the steps' part of `ai_tick`). `simreal_check` 0 differing of 655, `check_build.py` 86 common sources compiled, `doc_refs.py` 0 broken in both repositories. VPK without a warning, PC build without a warning. Montreal alone (the BMW, 120,000 frames): the telemetry identical to the byte before and after (no other car: the trend is not read). Brianza_JR (copies of `runsmoke`, 9 AIs, the player's car under the AI): race of 10 laps, every car home before and after (the player's rTrainer a lap down in both); practice of 60 min, 9 services, 32 returns to the garage and 9 stalls before and after.

### AI: the neighbour slots, the overtaking candidate and the opportunity's cancellation (the game's rule) (23 November 2026, `spec_peloton2.md` §7)

Roadmap, "Pack: the opportunity's cancellation and the candidate test by the downforce". The two rules left read and not ported by the section above (`sub_4251F0`, `sub_42D9D0`) read the five neighbour slots as they stand; the port's slots were rebuilt at each tick and kept nothing. `sub_4251F0`, `sub_42D9D0`, their callers and callees (`sub_430A90`, `sub_422720`, `sub_420DE0`, `sub_422610`, `sub_426D90`, `sub_425CC0`, `sub_429D50`) were read again in full and compared with `ai.c` line by line.

**The game's rules ported** (`spec_peloton2.md` §7):
- **The neighbours** (`sub_420FA0`, `sub_420F70`, `sub_422720`, `sub_430A90`): a ring of the session's cars in the vehicles' order, sorted once a step (6 cars or more) by each car's place on the lap; each car takes its five slots by walking it one car behind, one car ahead, in turn (two from behind at most), every local car taken (the ones in their garage too), by the horizontal distance; a slot whose car is at its garage spot or stall (its point R within √3 m), 109.5 m away or more, or without a waypoint, is not measured and **keeps what it measured last**. d and y are measured along and across the car's heading (the port took y across the waypoint), the 7 m rule reads the slot's previous d (the port kept it per car), and the waypoint of the other is the nearest of the 20, kept only if the car is within its road + 2.5 m (the port took the nearest one passing that test). Before, the port took the nearest cars within 109.5 m, at most two behind its heading, without the cars at their garage, stall or grid slot (`order_step`, `gather_near`, `near_geom`, `other_wp`).
- **The opportunity's cancellation** (`sub_4251F0`): when the held-up advantage opens the 1 s opportunity, another slot whose last d is between 0 and the followed car's d + 10 m closes it again, whatever that slot holds now (`keep_gap`).
- **The candidate test** (`sub_42D9D0`): `0.96 F > F_o` makes a candidate with K = 2 F / F_o − 1; `0.99 F > F_o` with my pace above 1/0.92 of the other's also. F is the AI object's +0x37FC, which is the physics object's +0x37F8 (the physics object sits 4 bytes into the AI object; `spec_peloton2.md` §6.3 took it for the C_L′): the car's maximum power over its mass at the last build of its tables, the value the career compares (`ai_power_weight`, `spec_carriere.md` §10). For a candidate, V is K unless V_c is above it.
- **The free distance's car alongside**: each other slot with |d| under my length shuts the side it is on when the move goes past it, from the slots' last measures (the port looked at the neighbours of the tick already met in its loop, the later ones not at all); 550 m when the other is off its road at its predicted latitude.
- **The player's car** (`sub_47FC20`: the local player's vehicle, whoever drives it): behind down to −0.8 a L, and a candidate when slower along its track than its expected speed, also under the AI (the port: only the human player); its expected speed starts at 0 with its AI (`sub_4304B0`). `spec_controle_ia.md` §4.6 said the contrary and is corrected.
- **The other's box**: its own length and the mean of the two widths (the port took mine for both), in the classification, the gap keeping, C, `d_e` and the overtaking cap.
- **The share of the free half road ρ** (`sub_422D90`, each step): from the car's latitude to the window's road edge on each side over half the road, falling 0.05 a step at most. The waypoint step takes it before the new waypoint's window and the car's latitude, so from those of the last tick (the port's `rho_step`, at the head of `step_marks`; a car released from its grid slot in the tick takes it from its new window). Side by side, the bound is the other's latitude ∓ ρ C (the port took 1); a decided overtaking is decided again once the ρ of its side is under 0.6 (the port never gave it up).
- **Side by side**: the flag "beside" is set after the side timers it feeds; nose behind, the gap across is held to y on its side (the port held it to |y| with the gap's sign), the cap A where my latitude plus that gap is on the other's road (the port tested the other's latitude on my waypoint); the timer of the side inside the band; nose ahead, the dropping back on the low side only inside the band.
- **The restraint on the stored advantage**: V_c becomes ½ (V_c + min(adv_max, H̃)) with the braking walk's last step of the limit under −15 m/s or its braking point (+0x3EE0, +0x56DC, now outputs of `plan_walk`), not with the planner's margin under 0 (the port's stand-in). The braking point is any point of the walk whose limit is under the car's speed now, while H̃ is the margin of the speed the car would have there braking from now: approaching a braking, H̃ stays above 0 until the braking itself, and a car held up before (adv_max > 0.1) has its closing speed pulled toward its stored advantage, up as often as down; the stand-in, with H̃ under 0, only ever pulled it down.
- **The advantage memory**: its fade every 5 s (`sub_4316E0` → `sub_42B5B0`) runs for every car the AI drives but the player's, in any session, while its state is above 4 and it has a waypoint (the port faded it with the race's form check, in a race only: in practice an AI car's advantage never faded); every placement (`sub_4304B0`) resets the opponent records (the decisions, the opportunity, the advantage and its maximum) and sets the fade due at the first driving tick (`opp_place_reset`, at the lights' placing and the player's car placed on its slot or for a session).
- **The corner indicator** of the free distance's × 0.4 and of the mistakes' 1.5 m shove is the braking walk's (+0x3ED8, `Bot.bend_all`); the port's stand-in, the road's own bend ahead (`bend_ahead`, removed), had mostly the opposite sign (19,221 ticks of 26,430 at Montreal; `spec_peloton2.md` §7.7).
- **Details of the gap keeping**: no floor on the walk's deceleration b; V* needs the current waypoint's speed above 0.9 Vmin when the gap closes before it; the caution's lateral term for every caller; the lane's file sets the slot's d to the larger gap and resets the opportunity only within 1.5 m across; the overtaking's cap B where my latitude plus the gap is on the other's road.

**Each piece alone, and all but one** (23 November 2026, evening). The first measure (24 races) showed more contacts on Montreal's first lap (12.2 to 16.7), more brake onsets behind a car (6.1 to 7.5 a minute) and the smoke's scripted car caught at a wall. An experiment build (never committed) could set each piece back to main's code; Montreal's races (5 laps among the 9 BMWs, the player's car under the AI, `seed=` 11 to 34, 24 races a configuration) gave, as the mean difference per seed ± its standard error ("lap 1": from the green to the leader's first line; contacts as episodes per car):

| piece | alone on main: lap-1 contacts | contacts | passes | all the others without it, against all: lap-1 contacts | contacts | passes |
|---|---|---|---|---|---|---|
| the neighbour slots | +2.8 ± 1.3 | +1.5 ± 3.1 | −5.7 ± 2.4 | +2.1 ± 1.3 | +1.5 ± 3.5 | −3.6 ± 2.3 |
| y across my heading | +0.5 ± 1.7 | −0.5 ± 4.9 | −4.1 ± 2.3 | +2.5 ± 1.5 | −1.9 ± 3.5 | +0.1 ± 1.9 |
| the other's waypoint | 0.0 ± 0.1 | +6.6 ± 2.7 | −1.4 ± 1.9 | 0.0 | +2.0 ± 2.3 | −0.4 ± 1.6 |
| the opportunity's cancellation (with the slots) | +1.8 ± 1.1 | +0.3 ± 2.5 | −5.0 ± 2.1 | −0.3 ± 0.5 | −2.3 ± 1.8 | −1.4 ± 1.6 |
| the candidate's F test | 0 | +1.9 ± 2.4 | +0.8 ± 2.0 | 0 | 0 | +0.4 ± 0.3 |
| the player's car as the player's | +1.9 ± 1.4 | +4.0 ± 3.0 | −1.4 ± 2.4 | +1.4 ± 0.9 | +2.2 ± 3.6 | −1.8 ± 2.5 |
| the abandon under ρ 0.6 | **−3.0 ± 1.3** | **−10.0 ± 3.4** | −9.1 ± 2.2 | **+9.5 ± 1.8** | +8.8 ± 3.8 | +6.3 ± 2.5 |
| the side by side's bound ∓ ρ C | +1.9 ± 1.5 | +3.2 ± 3.8 | −5.3 ± 2.7 | −0.5 ± 1.3 | −1.1 ± 2.6 | −1.2 ± 2.6 |
| the side by side's other rules | +0.5 ± 1.2 | −0.7 ± 3.4 | −2.7 ± 2.2 | +2.2 ± 1.4 | −2.8 ± 3.9 | −2.2 ± 2.3 |
| the restraint's trigger | **+9.5 ± 2.0** | **+10.8 ± 4.6** | −3.0 ± 2.6 | **−5.7 ± 1.3** | **−15.2 ± 3.0** | −5.3 ± 1.7 |
| the walk's corner indicator | +2.3 ± 1.3 | +1.3 ± 2.4 | −1.9 ± 2.6 | 0.0 ± 1.0 | −0.3 ± 3.7 | −0.7 ± 2.2 |
| the other's box | 0 | 0 | 0 | 0 | 0 | 0 |
| the remaining details (the gap keeping's, the road tests, the 550 m) | +1.9 ± 1.4 | −2.1 ± 3.6 | −1.2 ± 2.8 | −0.4 ± 1.4 | +1.4 ± 3.8 | +2.4 ± 3.1 |
| all of them, against main | +3.3 ± 1.5 | +6.9 ± 4.0 | −4.0 ± 2.4 | | | |

The other's box changes nothing among cars of one model, the F test never makes a candidate among them (their power over mass within 4 %), the other's waypoint nothing on the first lap. Only two pieces stand out: **the restraint's trigger raises the first-lap contacts and the abandon lowers them**; without the abandon (a third set, all the others less one more) taking the restraint's trigger away lowers them by 8.4 ± 2.2, the bound ∓ ρ C by 4.5 ± 2.3, every other piece within 2 standard errors. The brake onsets behind a car (12 practices a configuration) moved between 5.2 and 10.1 a minute with a spread of 0.8 to 3.8 between runs: no piece stands out (a few long stints behind the same car make most of the following time).

**Both read again in full** (`spec_peloton2.md` §7.3 point 5, §7.4, §7.8; `spec_peloton.md` 4.9). The restraint: the FPU stack followed from the closing speed V_c (0x42E943: ½ (min(R(W_o) + H̃, v) + v) − v_o) through the decision's holding test to 0x42EAB9: V_c > 0, `adv_max` (record +0x1C) > 0.1, then the walk's last step of the limit (0x3EE0, a double, written at 0x42ACEB) under −15 or its braking point (0x56DC: cleared at the walk's start past its 0.5 s, 0x42A937 with ebx 0; set to the point's waypoint at 0x42AED5), then V_c ← ½ (V_c + min(adv_max, 0x56E4)), 0x56E4 being the walk's margin H̃ (smoothed at the walk's end with 0x56E8, the port's `margin_h`). Its input `adv_max` grows in the gap keeping only (`sub_4251F0`), fades every 5 s (`sub_4316E0` → `sub_42B5B0`), and every placement resets it (`sub_4304B0` at 0x4308A9). The abandon: ρ⁺ and ρ⁻ copied at the decision's start (0x42DA25), compared with 0.6 after the bound of the move (0x42F6F5 with `sub_4226D0`, the low bound raised; 0x42F882 with `sub_422680`, the high bound lowered); ρ from `sub_422D90`, which `sub_425CC0` alone calls. **At the start**: the pack runs from the first tick `sub_42C020` drives the car; neither the phase, the lap, the start lane nor the lights are read on the way, so both rules hold from the green (§7.8). There, the walk does not run below its threshold speed: no braking point and the last step as placed (0), no restraint until the car is under way.

**Differences found and fixed**:
- **The advantage memory's fade**: the game fades it for every car the AI drives but the player's, in any session (`sub_4318C0` at 0x431A23: a state above 4 and a waypoint); the port faded it with the race's form check (a race only, a car with a place). Now its own 5 s clock (`adv_next`) in every session; the player's car's memory never fades, as the game's.
- **The placement's reset**: every placement resets the opponent records and puts the fade due at once (`opp_place_reset`: the lights' placing, the player's car put on its slot or placed for a session). A race's bots are new at its start in the port, so Montreal's races do not change by it.
- **ρ a step behind**: `sub_425CC0` takes it before the new waypoint's window and the car's latitude (§7.4); the port took it after them, from the window and latitude of the same tick.

So the restraint is the game's: approaching a braking (the walk sees a point under the car's speed while H̃ is still above 0), a car held up before has its closing speed pulled toward its stored advantage, which makes it decide to pass where it would have followed; the port's stand-in (H̃ under 0) only pulled it down, once the car was already braking. **The first-lap contacts that remain come from it, and the reading is sure.** Over 72 races they are at the three braking zones: the first corner (3.1 to 4.7 a race), the hairpin (3.3 to 3.4) and the last chicane (2.8 to 3.5), and half the rise is the player's car's own (1.9 to 3.2: the others leave it no room within 0.8 a of a length behind them, and its own memory never fades).

**Measured** (final). Montreal's races (`seed=` 11 to 82, 72 races; the first 24 as before), Brianza_JR's (10 laps, the smoke's profile, `seed=` 11 to 34); per race, from the green to the winner's line ± the standard error; "c02e313": the branch before this evening's fixes (the experiment build with every piece, its rules), "after": this work:

| | Montreal, passes | lap 1 | contacts | lap 1 | Brianza_JR, passes | lap 1 | contacts | lap 1 |
|---|---|---|---|---|---|---|---|---|
| main be55fd9 | 34.0 ± 1.0 | 6.2 | 40.2 ± 1.6 | 13.6 ± 0.8 | 14.6 ± 1.0 | 4.0 | 55.7 ± 2.9 | 13.8 ± 0.9 |
| c02e313 | 29.7 ± 1.0 | 5.5 | 47.0 ± 1.6 | 15.4 ± 0.7 | 10.4 ± 0.8 | 2.8 | 57.1 ± 2.5 | 12.4 ± 0.8 |
| after | 29.0 ± 1.1 | 5.0 | 45.7 ± 1.7 | 15.7 ± 0.7 | 10.0 ± 0.8 | 3.1 | 52.0 ± 2.5 | 13.3 ± 0.8 |

Paired by seed against main, Montreal after: first-lap contacts +2.0 ± 1.0, contacts +5.4 ± 2.1, passes −5.1 ± 1.4. Main's 12.2 of the first 24 races was a low sample (its 72 races give 13.6). Cars home (at most a lap down): Montreal 639 of 649 on main, 645 of 652 after; Brianza_JR all. Brianza_JR practice of 60 min (12 runs, 240,000 frames): 10.0 services and 41.8 returns to the garage a session before and after, contacts 23.9 ± 3.2 on main, 24.6 ± 3.4 c02e313, 28.8 ± 2.4 after.

Montreal practice among the 9 BMWs (the method of the section above, the player's car handed to the AI at 3 to 10 s, 72,000 frames, `seed=` 11 to 46: 36 runs; the spread by a bootstrap over the runs). "Following": under 1 s behind the car ahead; brake onsets and lifts beyond the car alone (024), per minute:

| | following | brake / min | lifts / min | free | brake / min | lifts / min | laps (median) | without a car within 1 s |
|---|---|---|---|---|---|---|---|---|
| real game, 020 | 166 s | 5.1 | 11.9 | 829 s | 1.2 | 5.4 | 77.22 | |
| real game, 024 | | | | 1,000 s | 0.42 | 3.9 | 76.94 | |
| main be55fd9 | 2,705 s | 7.6 ± 0.8 | 16.9 ± 1.0 | 32,705 s | 0.90 | 5.0 | 77.00 | 76.85 |
| c02e313 | 3,512 s | 8.3 ± 0.6 | 15.7 ± 0.6 | 31,753 s | 0.58 | 4.3 | 76.91 | 76.80 |
| after | 4,080 s | 7.7 ± 0.7 | 15.3 ± 0.8 | 31,349 s | 0.50 | 4.2 | 76.85 | 76.75 |

The brake onsets behind a car do not change: main's 6.1 of the first 12 runs was a low sample (its 36 give 7.6 ± 0.8). The car follows 50 % longer (it passes less), lifts a little less there and brakes and lifts less in free running. Alone (8 runs of 120,000 frames, `opponents=0`): the telemetry identical to main's to the byte.

**What is left**: behind a car the port brakes 1.5 times the real game's and lifts 1.3 times (7.7 and 15.3 against 5.1 and 11.9 a minute); 020 is a practice and the only recording of the car under the AI near another, so the rates at equal gaps need the race recording the section above asks for. Not ported (read): the very slow player's bonus (the player's 0x57D0, the speed over the reference speed of its waypoint step), the partner under a pending caution (0x5ACC), the held bounds written in the side by side's branches (the port keeps them at the end of its step; all three settled on 23 November 2026 in the section below: the partner ported, the held bounds' writes without effect, the bonus not ported); the human player has no waypoint step in the port: the order places him at his nearest waypoint (the port's traffic sees him in the pit lane since 23 November 2026: "AI: the human player in the pit lane"). The other placements of the game that go through `sub_4304B0` (a car put in its garage, the safety car's) are not all marked in the port: their records keep what they held.

**What the player sees change**: in a group, an AI car moving out to pass gives up when it runs out of road on that side and follows again; an AI car held up behind another uses its stored advantage to try the pass into the next braking zone, so more passes are tried and more cars touch there, at the start too; the cars alongside leave room by the road they have; an AI car passing the pit garages keeps the cars parked there in its five slots (and can miss a car ahead beyond them, as the game's); an AI behind the player's car handed to the AI treats it as the player's.

**The smoke's scripted car** (`walldrive`, the player's car at full throttle with the wheel straight). Its path first differs from main's between 17 and 17.5 s (1 cm across, at 162 km/h on the straight), the nearest AI car about 60 m ahead and no contact; it spins at 25 s in both, and after it the two paths part: on main the car ends pressed against a barrier at x −645 at 0.2 km/h, its four wheels on the ground; after, it ends at x −893 with two wheels off the ground, which the crash check sets back on the track twice every 4.75 s from 201 s on (54 times). The only link between the AI's rules and that car is the wake it drives through: with the player's wake set to 0 (an experiment build), its path, logged every 0.5 s, is the same over the whole run under main's rules and the branch's (and caught at that wall in both, 12 sets back), while the AI cars differ from step 780. No AI rule treats the scripted car (the human's controls) as anything but a car ahead; the AI's player's-car rules need the AI to drive it. The test words stay: the smoke checks that 0 and 2 workers give the same run, and its car's end is a chaotic function of the field's wakes.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): 32 identical to `refs_base` and `refs_pc` (`ai.c` is not in the harness; `wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `0.186 m ... final x -222.40 (wall -252.6)`). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): main gives `log_ref_current.txt` again to the byte; after, `workers=0` and `workers=2` identical byte for byte, the first difference at step 780 (ai1 13 s into the start: its low bound 0.3 -> -0.8 m and B 29 -> 27 m/s), the scripted car set back 54 times (none on main; above); `prof`: ai 0.13 ms a frame on main, 0.12 after, traffic 0.01 in both (0.67 ticks a frame). `simscan`: `phys_ai_ahead` writes `g_tq_calls` and `g_tq_us` only (15 shared reads), `walk_item` nothing (31), no `game_rand`, as on main. `simreal_check` 0 differing of 655, `check_build.py` 86 common sources compiled, `doc_refs.py` 0 broken in both repositories. VPK and PC builds without a warning.

### AI: the pack against the real game's race 043, and the partner under a pending caution (the game's rule) (23 November 2026, `spec_peloton2.md` §8)

Roadmap, "Brake and throttle jerks behind a car in green-flag running" and "Pack: what is left of the game's decision". The two sections above measured the follower against the practice 020, the only recording then of the car under the AI near another; the race the roadmap asked for is now recorded.

**The recording 043** (the user's, `tools/telemetry`, read only): Montreal_GP, `OWChallenge06`, the BMW `NH07.VEH` ("BMW Sauber #09") among the 10 BMWs of the series (`NH07`, `RK07`; the profile's filter `2007`), handed to the AI on the grid walk, a standing start 10th, 5 laps; the plugin's scoring stream (`rfvita_scor_043.csv`, every car every 0.5 s) and the results files. The car's engine failed on lap 5 (the profile's time-scaled failures), so laps 2 to 4 and most of 5 are in the pack. The scoring stream's positions are one tick ahead of the telemetry's clock (the player's own scoring position is its telemetry position 0.025 s later, in every row): the gaps below take the other cars 0.025 s earlier. The port's runs: `race drive log nopad telem steps=1 opponents=9 laps=5 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@2 seed=N`, N = 11 to 34, a copy of the real game's `UserData` (its filter already `2007`: the field is the game's 10 BMWs, the player 10th on the grid as in 043, the same 50 l of fuel), PC headless, sound at 2 %; a measurement build (never committed) wrote the scoring stream in the plugin's format, so that one script reads both. The gap is the lap distance to the nearest car ahead on the AIW's line; "following" is under 1 s of it; the extra brake onsets and lifts are counted against the car alone (024) as in the sections above; laps 2 to 5.

| | following | share of the time | brake / min | lifts / min | on the straights: lifts at a gap of (median, 25 %) | brake taps at (median) | time at 7-8 m / 8-9 m |
|---|---|---|---|---|---|---|---|
| real game, 043 | 281 s | 0.91 | 16.6 | 22.8 | 7.9 m, 7.6 | 7.9 m | 20 % / 11 % |
| port, PC (24 races) | 4,650 s | 0.62 ± 0.05 | 14.1 ± 0.8 | 19.1 ± 0.6 | 10.3 ± 0.6 m, 8.2 | 9.5 ± 0.6 m | 4 % / 10 % |
| port, float (24) | 4,372 s | 0.58 ± 0.06 | 16.0 ± 0.8 | 21.1 ± 1.0 | 9.4 ± 0.6 m, 8.2 | 9.3 ± 0.5 m | 5 % / 10 % |

The rates by gap (brake onsets and lifts a minute, within 60 m of the car ahead; 043 is one race: at 6-8 m its 39.0 is 47 onsets, ± 6 a minute):

| gap | 043: time, brake, lifts | PC: time, brake, lifts | float: time, brake, lifts |
|---|---|---|---|
| 0-6 m | 13.6 %, 9.2, 13.7 | 7.3 %, 14.2 ± 2.1, 17.4 ± 2.3 | 8.4 %, 15.5 ± 1.5, 18.6 ± 1.5 |
| 6-8 m | 25.1 %, 39.0, 44.0 | 9.8 %, 36.3 ± 3.1, 37.4 ± 2.3 | 10.3 %, 37.8 ± 2.8, 38.1 ± 3.6 |
| 8-10 m | 12.6 %, 23.1, 26.4 | 13.1 %, 33.0 ± 2.0, 37.1 ± 1.5 | 13.6 %, 36.8 ± 1.9, 43.4 ± 2.2 |
| 10-15 m | 9.8 %, 17.1, 29.8 | 17.6 %, 12.0 ± 0.9, 18.7 ± 1.3 | 18.4 %, 13.8 ± 1.2, 18.8 ± 1.5 |
| 15-30 m | 17.2 %, 1.2, 3.6 | 28.2 %, 6.8 ± 0.8, 11.4 ± 0.7 | 26.3 %, 7.6 ± 0.7, 13.4 ± 1.1 |
| 30-60 m | 21.7 %, 1.0, 11.5 | 24.0 %, 5.4 ± 0.9, 12.0 ± 1.1 | 23.0 %, 5.3 ± 0.8, 11.3 ± 0.9 |

**What 043 shows.** The question the roadmap left (why the port's follower sits at the safety distance more often than the game's) has its answer: in a race it does not. The game's follower spends a quarter of its time at 6-8 m and switches (lifts, brake taps of one tick) there; the port's switches at about the same rates (36 to 38 onsets a minute) but 1.5 to 2 m farther back, at 8-10 m, and spends more of its time 10 to 30 m behind. And behind a car braking for a corner 12 to 60 m ahead the port brakes sooner: at the alone lap's six braking zones (where 024 starts to brake, within ±1.5 m from lap to lap), the follower 150 m before the zone at 12 to 60 m from the car ahead starts braking −5.6 m (median, 11 zones: −48.8 behind a slow damaged car, −13.1 to +6.6 the others) from that point in 043, −14.3 m (PC, 213 zones; 70 % more than 10 m early) and −15.5 m (float, 200 zones) in the port; at the same zone and the same gap (±3 m) 84 % (PC) and 88 % (float) of the port's onsets come before the game's. The port's early onsets are its gap keeping (a measurement build logged which rule set B: 86 of 152 the root's target, 33 "too close", 23 the overtaking cap with no move yet), the car ahead braking (its trend about −8, so the queue factor n = −0.75 acc_o about 6) and the safety distance 18 to 26 m. The 2 s after the leader's onset compared at equal leader speeds (zone 650, the gap 16 to 18 m, the scoring's speeds): the game's follower brakes 6 m before its point, the port's 9 to 11 m; the port's leaders also start braking sooner relative to the follower's point (their speed 4 to 5 m/s under the follower's 30 m before it, the game's 1.4), which the port's own early reaction explains in a train.

**Read again** (`spec_peloton2.md` §8.4): the gap keeping (`sub_4251F0`, its root and its walk in the disassembly), the root (`sub_420DE0`), the slot's trend (`sub_421210`), the trend itself (`sub_425CC0`: the 40 Hz object's acceleration of its last pass, `sub_598880`), the box (+0x3ECC) and the tick's order (every waypoint step, the order, every controller, then every car's physics, `sub_4625A0` → `sub_4441B0`): the port's. One rule found missing, the drafting term (`sub_593CF0`, the drag the wake takes away), subtracted by the game from the braking walk's deceleration (so from b), from the pedals' coast band and, with several lines, from V_c; the port has none of it. It lengthens the safety distance in a wake, the opposite of the difference measured, so it is not what makes the port's follower sit farther back; not ported here (`spec_peloton2.md` §8.4; ported on 27 November 2026, section "AI: the drafting term in the braking walk and the pedals (the game's rule)"). The cause of the 1.5 to 2 m and of the earlier reaction is not found.

**The pack's decision, what was left** (`spec_peloton2.md` §7.9, §8):
- **The partner under a pending caution (0x5ACC), ported**: while a caution is pending with the order frozen (`FreezeOrder` of the series), each car takes the first car it meets ahead or alongside with its nose ahead as its partner, until no caution is pending (`sub_42D260`) or a placement; its gap is kept with a 2 m margin whatever their places: on B while it is ahead (as the approach of the stall), on A alongside (nose ahead; nose behind without the approach) and behind (off the pit branch). Behind, the gap keeping's e is under 0 and the ceiling A falls to v + e: a car that got past its partner after the call drops back behind it, the frozen order given back. `ai_traffic.c` `traffic_step`, `Bot.partner`, `opp_place_reset`.
- **The very slow player's bonus (0x57D0), not ported**: read (+200 (1 − r) on both free distances and V = max(5, V_c) when the player's car's r, its speed over the waypoint step's reference speed, is 0.4 or less), but the port runs no waypoint step for the human player, so his r has no source; 043 does not show it (when its engine failed, the nearest car was 550 m behind).
- **The held bounds written in the side by side's branches (0x5704, 0x5708): no effect in the game**: `sub_427F30` writes them at the start of each tick's bounds (the last final bounds ± 0.1), `sub_430A90` reads them before its slots, and the branches' writes come after that read and are overwritten by the next tick's `sub_427F30`. The port's held bounds are the game's: nothing to port.

**The partner, measured**: Jacksonville500, `NSCRS06.rfm` (`FreezeOrder` 1), the smoke's profile, `race drive log nopad telem steps=1 laps=8 track=Jacksonville500 rfm=NSCRS06.rfm yellow cmd=Toggle_AI_Control@T seed=N` (one caution forced at 120 s, pending 45 s), N = 11 to 34, per race over the pending phase (from "en suspens" to "partout"), the difference paired by seed ± its standard error:

| | order changes within 150 m | pairs out of the frozen order at the phase's end | contact episodes |
|---|---|---|---|
| PC before | 9.08 ± 1.51 | 4.04 ± 0.69 | 7.12 ± 0.97 |
| PC after | 3.42 ± 1.14 | 0.67 ± 0.24 | 1.25 ± 0.50 |
| PC, paired | −5.67 ± 1.25 | −3.38 ± 0.68 | −5.88 ± 1.18 |
| float before | 10.17 ± 1.46 | 5.08 ± 0.76 | 8.62 ± 1.36 |
| float after | 3.33 ± 0.99 | 1.17 ± 0.32 | 2.46 ± 1.39 |
| float, paired | −6.83 ± 1.40 | −3.92 ± 0.76 | −6.17 ± 1.85 |

The races go on as before (the field's mean distance at the run's end 22,981 and 22,962 m). Without `FreezeOrder` nothing changes: Montreal's 24 races of the table above give the same telemetry to the byte before and after.

**The start and the first lap against 043** (the same races; the green from the results' race start, 10.55 s in 043, the port's lap start): in 043 the ten cars cover 2.5, 17.3, 45.9 and 87.3 m in the 1, 2, 3 and 4 s after the green (the median car), the port's 1.4, 8.9, 25.5 and 55.9 m; the leader is at the line 2.03 s after the green (the port 2.58), at the first corner (s 250) 7.62 s (8.38), the field there spread over 1.81 s (2.31, 2.20 to 2.44); from the grid to the first corner 2 places changed (the port 0.7); at the end of lap 1 the spread 7.15 s (5.06) and 7 changes (2.5 ± 0.3, the float 1.9). The player's car in 043 waits in neutral at 14,600 rpm with the throttle at 0.27 during the lights, takes first gear 0.3 s after the green and moves at once, its engine held at 9,517 rpm while its clutch slips (28 km/h at 1 s, 78 at 2 s); the port's waits in neutral, its telemetry's engine speed 0 (the field's BMWs wait in first gear at their idle, 4,037 rpm, ai0 with one blip to 5,411), takes first gear 0.3 s after the green as the game's but moves 1.1 s after it, its engine held at 4,038 rpm (21 km/h at 2 s). Not corrected here: the grid's wait and the launch at a race's start were read and ported on 27 November 2026 (section "AI: the grid's wait and the launch at a standing start against the real game's race 043 (the game's rule)"). The game's incidents list two car-to-car contacts on lap 1 (and one against a wall); the port's records count every contact pass, not the game's heard ones, so the two are not compared.

**What the player sees change**: in a series with `FreezeOrder` (the stock cars), while a full-course caution is pending, an AI car that got past the car ahead of it after the call lets it by again and the cars touch much less; elsewhere nothing changes.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): 32 identical to `refs_base` and `refs_pc` (`ai.c` is not in the harness; `wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `0.186 m ... final x -222.40 (wall -252.6)`). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`): `workers=0` and `workers=2` identical byte for byte, both identical to `log_ref_current.txt` (no `FreezeOrder` there); the Jacksonville race with the caution (`simlog`, `seed=12`, 30,000 frames) identical byte for byte at 0 and 2 workers; `prof ai` 0.67 ticks a frame, pre 0.01 and post 0.02 ms as before. `simscan`: `phys_ai_ahead` writes `g_tq_calls` and `g_tq_us` only (15 shared reads), `walk_item` nothing (31), as before. `simreal_check` 0 differing of 655, `check_build.py` 88 common sources compiled, `doc_refs.py` 0 broken. VPK and PC builds without a warning.

### AI: the grid's wait and the launch at a standing start against the real game's race 043 (the game's rule) (27 November 2026, `spec_drapeaux.md` §3.6, `spec_controle_ia.md` §13.4)

Roadmap, "The standing start's launch against the real game". **Method**: the real game's race 043 (section above: Montreal_GP, `OWChallenge06`, the BMW `NH07.VEH` handed to the AI on the grid walk, 10th among the 10 BMWs, a standing start, its telemetry and scoring stream); the port's 24 races of that section (`race drive log nopad telem steps=1 opponents=9 laps=5 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@2 seed=N`, N = 11 to 34, a copy of the real game's `UserData` with its careers' filter set to `2007`, the field of the 10 BMWs), the PC build and the float build, "before" = main 9f2738c; a measurement build (never committed) wrote the scoring stream in the plugin's format. The green is the results' race start in 043 (10.55 s) and, in the port, the first tick of the player's car with its brake released less half a tick; the distances are each car's lap distance on the AIW's line from the green, the median car of the ten; "the line" the leader's crossing, "s 250" the first corner on lap 1.

**What 043 shows** (the player's car, its telemetry): its engine, stopped through the grid walk, runs at its idle (4,037.5 rpm) from the lights' launch (1.55 s, the scoring stream's phase 4), with the throttle's blips from the same tick on; 2.5 s after the first light (7.05 s) the throttle settles at 0.2702 and the engine at 14,614.4 rpm, held to the green, in neutral. At the green the brake goes 0.5, 0.17, 0; first gear 0.25 s later (the change's regulator holding the pedal at 0 above the launch speed, the engine at 14,383 rpm), then the launch: the engine comes down to 9,516.8 rpm in 0.5 s and stays there while the clutch slips (28 km/h at 1 s, 78 at 2 s). Its revs held, 14,614.4 rpm at 0.2702, are the middle of 9,516.8 (its launch speed) and 18,615 rpm (its limit) less (0.5 - 0.2702) / 0.004 = 57.45 rad/s, to the tenth: speeds in rad/s.

**The game's rules** (copy `p2_ai8`; `sub_430FC0`, `sub_5952D0`, `sub_425A90`, `sub_4844A0`, `sub_484560`, `sub_464AE0`, `sub_47FA60`, `sub_595480`, `sub_56BDD0`):
1. **The engines at once** (`spec_controle_ia` §13.4): at the placings of a race's phases 3 and 4 (the formation's and the lights' launch) every car's starter is started at once: the object of a car of the AI's type has its engine under its idle at the idle (`sub_595480` with 1), the player's own car its ignition on and its engine under its idle at the idle (`sub_56BDD0` with 1). The port left the engine of the player's car handed to the AI on the grid walk stopped through the lights; its own starter ran it 1.2 s after the green, and the car pulled away at its idle.
2. **The wait of the lights' phase** (`spec_drapeaux` §3.6): the controller of a waiting car in phase 4, from the phase's start (the lights' launch, 3 s before the first light), asks for neutral at every tick, at once (`sub_5952D0` with 0: no change running, no launch, the clutch fraction 1), and gives the throttle: while the time since the first light (the steward's `flt_9D4BE8`, set by the lights' message) is at most 2.5 + 2 (1/7) (G mod 8) s, G the car's index in the list of vehicles (the player's car 0), blips in parts, press and rest in turn, the tick of each change at 0, a press of (rand() % 100) x 0.01 s reading sin(0.05 k) to four decimals upward at k = floor(25 d), a rest of 1 + (rand() % 100) x 0.02 s reading it from its top (0.949) down at k = 25 - floor(25 d), d held to [0, 1]; after that, the revs held: 0.5 + 0.004 ((N_L + N_lim) / 2 - w), N_L the object's launch speed, N_lim its stored limit, w its engine speed, rad/s, held to [0, 1]. The port blipped from the first light only, by the grid slot, each rest from the press's height, and held the middle of the idle and `RevLimitLogic` in rpm: the throttle at 0 and the engine at its idle, from which every car left as out of a garage, at its idle's torque.

**In the port**: `ai_laps.c` `ai_engines_start` (`physics_service.c` `phys_ai_engine_now`), `race_start.c` `phase_engines` (at `start_lights` and the formation's start, `procedure_go`); `ai_steps.c` `grid_throttle`, `blip_step`, `grid_rev` (`physics_service.c` `phys_ai_neutral`, `phys_ai_rev_speeds`), `Bot.blip_t0`, `blip_end`, `blip_up` (the clocks at 0 at the lights' placing, `ai_lights`), the wait from the lights' launch (`ai_tick`); the pedals of the wait sent to the sound and the telemetry (`Bot.thr_out`, `Bot.cmd`).

**Figures** (24 races a build; the field: the median car's distance 1, 2, 3 and 4 s after the green, means of the races; the leader at the line and at s 250, the field's spread at s 250 and the places changed from the grid to it, means; the player's car: medians):

| | 043 | PC before | PC, rule 1 alone | PC after | float before | float after |
|---|---|---|---|---|---|---|
| Median car at 1 / 2 / 3 / 4 s (m) | 2.7 / 17.9 / 46.7 / 88.2 | 1.1 / 8.0 / 24.6 / 53.7 | 1.1 / 8.3 / 24.7 / 53.8 | 2.4 / 16.9 / 43.7 / 83.0 | 1.1 / 8.0 / 24.6 / 53.7 | 2.4 / 16.9 / 43.6 / 82.9 |
| Leader at the line / at s 250 (s after the green) | 1.99 / 7.59 | 2.62 / 8.42 | 2.62 / 8.42 | 2.00 / 7.62 | 2.62 / 8.42 | 2.00 / 7.63 |
| Spread at s 250 (s), places changed | 1.81, 4 | 2.31, 1.2 | 2.17, 1.5 | 2.19, 1.0 | 2.34, 1.2 | 2.19, 1.1 |
| Player's car: engine and throttle before the green | 14,614 rpm, 0.270 | 0 rpm (stopped), 0 | 4,038 rpm (its idle), 0 | 14,541 rpm, 0.269 | 0 rpm, 0 | 14,541 rpm, 0.269 |
| First gear / moving (s after the green) | 0.250 / 0.400 | 0.225 / 1.325 | 0.225 / 0.475 | 0.225 / 0.400 | 0.225 / 1.500 | 0.225 / 0.400 |
| Speed 1 s / 2 s after the green (km/h) | 30.6 / 80.4 | 0 / 20.0 | 16.8 / 44.3 | 33.7 / 56.9 | 0 / 15.5 | 33.7 / 56.9 |
| Engine held while the clutch slips (rpm) | 9,516.8 | 4,038 (the idle) | 4,038 | 9,364 (7,850 to 10,880 by the draw) | 4,038 | 9,364 |

The field leaves as the game's: the median car 2.4, 16.9, 43.7 and 83.0 m from the green against 2.7, 17.9, 46.7 and 88.2, the leader at the line 2.00 s after it (the game 1.99) and at the first corner 7.62 s (7.59). The player's car waits, takes first gear and moves as the game's, its engine held at its own launch speed (each car's is drawn in `LaunchRPMLogic`, 9,516.8 rpm in 043).

**What is left** (measured; not a rule found): the player's car, 10th and last on the grid, reaches 75 to 84 km/h 2 s after the green in 7 races of 24 (043: 80.4) and lifts or brakes behind the car ahead between 1.2 and 1.8 s in the others (44 to 63 km/h); the field's spread at the first corner stays 0.4 s wider than 043's. That is the pack's gap keeping at the start (roadmap, "Brake and throttle jerks behind a car in green-flag running").

**What the player sees change**: at a standing start the AI cars rev their engines on the grid from the lights' launch (blips, then the revs held high, heard), and leave at the green on their clutch from their launch speed as the game's cars do, about twice as far in the first seconds; the player's car handed to the AI on the grid with its engine stopped has it running from the lights' launch. A human player's car whose starter was still cranking at the lights' launch has its engine at its idle at once.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): main and this work 32 of 32 identical to `refs_base` and `refs_pc` (no mode of the harness has a race's phases), `wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `0.186 m, 8 impacts, engine dead 0, final x -222.40 (wall -252.6)`. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`): main gives `log_ref_current.txt` again to the byte; rule 1 alone differs from step 2,100 by the human player's car (its starter was cranking at the lights' launch, 188.7 rpm: its engine at the bottom of `IdleRPMLogic`, 1,000 rpm, at once; its position 0.1 m apart from 35 s), the field's engines already at their idle; with rule 2 the lines differ from step 120 (the field waits on its own physics from the lights' launch, brake 1 and the blips, instead of parked until the first light: the AI's collision passes counted from then), every car finishes its five laps; `workers=0` and `workers=2` identical byte for byte. `walkcheck` and `statecheck` (the smoke at 2 workers, `~AI Walk Ahead` 1): 63,752 walks checked, 0 differing (main 69,756, 0), every state use unchanged after its last save. `simscan`: `phys_ai_ahead` and `ai_call_passes` reach the same 60 functions and write `g_tq_calls` and `g_tq_us` only, `walk_item` writes nothing and reads the same 33 shared variables, as main. Cost: the smoke's `prof ai` 0.67 ticks a frame, pre 0.01 and post 0.02 ms, as main. `check_build.py --zlib` 94 common sources compiled, `doc_refs.py` 0 broken, `site_stats.py --check` up to date; the VPK and the PC built without a warning; `make_public_release.py` (dry run) 0 blocking, as main.

### AI: the drafting term in the braking walk and the pedals (the game's rule) (27 November 2026, `spec_peloton2.md` §8.4)

Roadmap, "Brake and throttle jerks behind a car in green-flag running": the rule the section "AI: the pack against the real game's race 043, and the partner under a pending caution (the game's rule)" found missing, ported with its readers and measured again. **The game's rule** (`sub_593CF0`, its disassembly; `sub_429D50` at 0x42B00F, `sub_4217B0`, `sub_42D9D0` at 0x42E9CB; `spec_peloton2` §8.4): the drag the car's wake takes away, (V² − (V − W·a)²) k_t / m, a the car's z axis in the world (the third column of the object's matrix), V the velocity along it (the velocity in the car's axes), W the mean of its two wake samples (world air speed), k_t the tables' drag; V and W·a are taken along the same axis, so the term is positive in another car's wake and 0 for a car alone. It is taken off every step's deceleration of the braking walk (the first step's into b, so the gap keeping's safety distance), off the pedals' coasting band (k_t V² / m less it, at least 0.05) and, with more than one driving line, a quarter of it off the pack's V_c. The port had none of it.

**In the port**: `ai_walk.c` `drafting` (one rule for the controller and the walk: `WalkIn.draft`, filled by `walk_in`), `plan_walk` (both steps), the pedals' block (the coasting band), the pack's V_c (`g_lines` over 1).

**Measured** (the 24 races of the section "AI: the grid's wait and the launch at a standing start against the real game's race 043 (the game's rule)", "before" its two rules; the player's car on laps 2 to 5 above 15 m/s, the gap to the nearest car ahead from the scoring streams, "following" under 1 s of it; a brake onset from under 0.01, a lift the throttle from 0.95 down in gear; the lifts and taps on the straights, |steering| under 0.05):

| | 043 | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| Following: time, share of laps 2 to 5 | 278 s, 0.80 | 4,679 s, 0.60 | 3,075 s, 0.40 | 3,420 s, 0.44 | 3,687 s, 0.47 |
| Brake onsets / lifts a minute of following | 30.0 / 32.8 | 31.0 ± 1.3 / 29.5 ± 1.0 | 32.3 ± 2.5 / 30.7 ± 3.0 | 32.7 ± 2.6 / 34.2 ± 3.6 | 29.2 ± 3.2 / 25.8 ± 2.0 |
| Lifts on the straights at a gap of (median, m) / brake taps (median, m) | 5.9 / 6.2 | 9.5 / 9.2 | 8.7 / 8.9 | 8.7 / 8.8 | 9.1 / 9.1 |

The car alone is not changed (W = 0): the practice at Montreal of the sections above (`opponents=0`, the sixteen hand-overs at 3 to 18 s, 120,000 frames) gives the same telemetry to the byte (two runs a line or two longer at the end of their frames). In a wake the walk decelerates less and brakes sooner, its b and so the gap keeping's safety distance are larger, and the coasting band is narrower. What the 24 races show of it is within their spread: the share of the time following falls on the PC (0.60 → 0.40) and rises in float (0.44 → 0.47), the two builds' sets of races being 0.16 apart before; the rates and the gaps when following move by less than a set's spread (the gaps at the lifts 9.5 → 8.7 m on the PC, 8.7 → 9.1 m in float; 043's 5.9 m). One race in 24 (PC, after) had the player's car crawling at 5 to 6 m/s behind a slow car for three minutes, its pedals switching at 4 Hz (left out by the 15 m/s). The cause of the port's longer following distance stays open (roadmap).

**What the player sees change**: an AI car in another's wake brakes a little sooner and coasts less before its braking point; alone, nothing changes.

**Checks**: harness, float and PC: 32 of 32 identical to `refs_base` and `refs_pc` (`ai.c` is not in the harness), the walls as main. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad rfm=OWChallenge06.rfm`): `workers=0` and `workers=2` identical byte for byte; against the section above's lines from step 1,080 (ai6's margin H in the first lap's pack, 44.1 → 44.0), every car finishing its five laps. `walkcheck` (`~AI Walk Ahead` 1, 2 workers) 89,580 walks checked, 0 differing; `statecheck` 0; `simscan`: `walk_item` writes nothing and reads the same 33 shared variables (the term comes in its inputs), `phys_ai_ahead` and `ai_call_passes` as main. Cost: the smoke's `prof ai` 0.67 ticks a frame, pre 0.01 and post 0.02 ms, as before. `check_build.py --zlib`, `doc_refs.py`, `site_stats.py --check`; the VPK and the PC built without a warning; `make_public_release.py` 0 blocking.

### Player's car under the AI compared with the real game: the AI's aerodynamic damage, the rollovers at the last chicane (the game's rule) (22 November 2026, `spec_degats_ia.md` §1)

Follows the section "Player's car under the AI compared with the real game: N passes a tick on the PC, the AI tyre's vertical rate at the hot pressure (the game's rule)" (roadmap, "AI at Montreal compared with the real game"). **Method**: the same as there (recording 024, laps 2 to 12; 020 beside it; the port's telemetry, `drive log nopad telem steps=1 opponents=0 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@T`, T = 3, 4, 5, 6, 7, 8, 9 and 12 s, 120,000 frames, a frozen copy of the PC's `run/UserData`), the PC build and the float build, "before" = main 6580884.

**What was seen first.** On main the figures had moved from those of the section above: turns 8-9 at 149.9 km/h (the game 146.6), the laps 77.25 s (76.94), the exits' slides shorter. Lap by lap, the runs fell in two groups: where the car had rolled over at the last chicane, its speed at s 1,910 (the end of the straight before 8-9) dropped by 2.5 to 5 km/h for the rest of the run (r_3: 287.0 on lap 1, then 284.4 to 284.7; r_8: 287.4, then 284.4, then 281.8 after its fourth roll), its hairpin rose from 52-53 to 55-62 km/h. The real game's car rolls over there too: in 024, on laps 1 and 3, the left front strikes the first kerb at s 3,939 to 3,941, the car rolls slowly onto its side at about 135 km/h (body tilted 174 and 135 degrees), and lands back on its wheels about 70 m further on, as the port's car does; but the game's speed at s 1,910 stays 287.0, 287.1, 287.2, 287.4 on laps 1 to 4, the fuel's burn alone raising it after.

**The game's rule** (`sub_5A5250`, `sub_59B4F0`, `sub_59B5B0` to `sub_59B630`, `sub_59B670`, `sub_59B3C0`, `sub_593820`, `sub_5A1630`; `spec_degats_ia` §1). An aerodynamic hit a (the same a as before: `AeroDiv` × the Damage Multiplier × the impulse, past `AeroMin`) acts on the object's own aero, for every car: its drag (+0x331C) rises by 0.225 a within 0.45 of its reference (+0x332C, the preparation's drag); past the reference + 0.15 the mechanical state goes from 0 to 1 and the downforce (+0x3324) goes halfway down to the damaged downforce (+0x3334), at each such hit; past + 0.30 it is the damaged one; the tables are built again. The damaged downforce is the body's and the diffuser's lift of the preparation's last round only (no wings, no fenders). A lost wing gives the damaged downforce at once (state 0 to 1, tables again); a repair halves the drag's excess and puts the prepared downforce back (the damaged one while the rear wing is still off), tables again. The player's model's share of the hit (its body, wing and diffuser terms) is given only to a car in the player's physics (control type 0, +0x1FB0): a car under the AI's physics, the player's handed to it included, never takes it. And the AI's passes read the damage only where `sub_593820` does: going forward the drag is the preparation's base without the body's height terms (+0x32E4) plus those terms at the pass's heights, never damaged; going backward the damaged drag; the downforce, the damaged one. A hit's drag therefore changes only the tables (the walk's drag k_tr, the acceleration estimate, the hold throttle) and the backward drag.

**What the port did**: it kept the drag's excess as a number for the mechanical state only, gave every car the player's model's damage (`aero_damage`) and added that model's drag and lift terms to the AI's two drags and its downforce; a lost wing left the AI's downforce as it was. Every hit of an AI car, a rollover's too, cost it top speed for good; a car that lost a wing kept its grip. Now `physics_damage.c` follows the game (`ai_aero_hit`; the references `ai_cd0`, `ai_df0`, `ai_dfd` set by `ai_aero_setup`; the tables built again after the car's passes, `phys_ai_take_redo`).

**Figures** (game 024 / 020; 8 runs a build, medians of the laps under 80 s; "on" and "off" as in the sections above; "rear saturated": a rear wheel with g < 1 on the lines in 2nd gear with the brake over 0.5 and the steering under 0.05, laps under 80 s; "rolled": a body tilt over 80 degrees between s 3,890 and 4,100, every lap; "caught": a run ending with the car crawling against the wall beside the start line):

| | game 024 | game 020 | PC before | PC after | float before | float after |
|---|---|---|---|---|---|---|
| Laps (mean) | 76.94 | 77.22 | 77.25 | 76.87 | 77.10 | 76.95 |
| Turns 8-9: on / off / vmin / slip | 1922.5 / 1982.6 / 146.6 / 7.5 | 1922.2 / 1982.7 / 145.7 / 7.2 | 1921.9 / 1982.0 / 149.9 / 5.7 | 1921.8 / 1982.8 / 147.9 / 6.3 | 1921.9 / 1982.0 / 149.2 / 5.8 | 1922.0 / 1982.8 / 147.9 / 6.1 |
| Turns 3-4: on / off / vmin / slip | 649.1 / 704.5 / 114.1 / 12.7 | 648.5 / 704.3 / 113.7 / 13.1 | 647.5 / 704.0 / 114.6 / 13.8 | 647.8 / 704.3 / 113.4 / 13.6 | 647.8 / 704.3 / 113.9 / 13.9 | 647.5 / 704.3 / 113.6 / 13.6 |
| Hairpin, vmin (km/h) | 52.8 | 53.4 | 53.2 | 51.9 | 52.9 | 51.8 |
| Body slip out of 3-4, s 720 / 724 / 728 / 732 (degrees) | 9.7 / 8.1 / 7.7 / 8.4 | 8.9 / 7.4 / 7.2 / 8.0 | 6.2 / 4.1 / 2.1 / 3.8 | 7.5 / 5.3 / 3.5 / 4.9 | 6.9 / 4.8 / 3.2 / 4.9 | 7.5 / 5.2 / 3.2 / 4.8 |
| Body slip out of 8-9, s 1,996 / 2,002 / 2,008 | 6.0 / 3.9 / 2.4 | 5.8 / 3.5 / 2.1 | 3.9 / 1.1 / 1.4 | 5.2 / 2.3 / 1.5 | 4.4 / 1.4 / 1.4 | 5.2 / 2.1 / 1.4 |
| Braking in 2nd: a rear wheel saturated | 49 % | 46 % | 59 % | 56 % | 58 % | 56 % |
| Last chicane, s 3,940 to 4,060 (s) | 2.939 | 2.736 | 2.821 | 2.670 | 2.766 | 2.788 |
| Laps rolled over at the last chicane | 2 of 13 | 0 of 13 | 20 of 98 | 11 of 96 | 14 of 93 | 14 of 95 |
| Runs with the car caught at the wall | none | none | 2 of 8 | 0 of 8 | 1 of 8 | 1 of 8 |

The speed at s 1,910 now stays the undamaged one after a rollover (287.0 to 288.4 km/h on every lap of the PC's runs, the game's 287.0 to 288.5), except where the roll took a wing off (one run of the PC, three of the float build: then 272 to 273 km/h and laps of 80.6 to 82.4 s for the rest of the session, as the game's damaged downforce gives; the player's car under the AI pits for fuel only, `spec_controle_ia` §4.3). The straight before 8-9 is now the game's within 0.1 km/h (286.9 against 287.0 at s 1,900; before, 0.5 km/h slower also on the laps before the first roll, from the smaller hits over `AeroMin` since the first lap). The rollovers' rate (11 to 15 % of the laps) against the game's 2 of 26 laps is not a difference the recordings can establish (with the port's rate, a sample of 26 laps with 2 or fewer rolls comes one time in three).

**What is left open** (measured; no rule found):
- **Turns 3-4 and 8-9**: from the same speed (250.0 km/h at s 628, 287.0 at s 1,900) the port still brakes earlier there, 1.3 m at 3-4 and 0.7 m at 8-9 (about half a tick), every other corner within 0.3 m; in the port's walk the binding point is the corner's second apex (waypoints 136 and 372, limits 36.7 and 45.4 m/s), and the game's margin there would be about 1 m/s larger at the same place. Read again and found equal to the port: the walk (`sub_429D50`), its next point's corner speed with the next point's dry line geometry (`sub_4215B0`, `sub_424570`), the corner speed (`sub_59A3F0`: the tables B and C by the sign of the demand, equal for a symmetric car), the deceleration (`sub_59A800`), the slipstream's term (`sub_593CF0`, 0 alone), the usage fractions (`sub_5A1630`: the HDV's `AIPerfUsage`, else the PLR's, the same for the player's car).
- **Corner exits**: the slides are closer but still short (3-4 at s 728: 3.5 against 7.7 degrees): the chain of the braking above, then the exit kerb.
- **Braking in 2nd** (the hairpin): 56 % against 49 %; the rear wheels slow one line sooner (rear over front spin 0.9912 against 0.9952 on the sixth line in 2nd); there the port's brake pedal is about 1 % higher and its rear load about 1 % lower (0.827 against 0.818, 3,680 against 3,717 N on the sixth line).
- **The car caught at the wall**: one run in eight after a rollover (the car crawls at 2 m/s, throttle 0.8 off the road, 10 m left of the line beside the start line), as before.

**What the player sees change**:
- An AI car that hits a wall, another car or the ground (a rollover) keeps its top speed; its planning (braking points, the throttle it holds) counts the drag the hit added; past a heavier damage, or with a wing lost, it loses its downforce down to its body's and diffuser's (much slower in corners) and comes in to the pits for its repair, which gives the downforce back.
- The player's car handed to the AI takes the same object damage, and none of the player's model's while the AI drives it.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): main gives `refs_base` and `refs_pc` again, and so does this work (32 of 32 identical each; `wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `0.186 m, 8 impacts, engine dead 0, final x -222.40 (wall -252.6)`): no mode hits an AI car. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): main gives `log_ref_current.txt` again to the byte, this work too (nothing in it reaches the rules changed); `workers=0` and `workers=2` identical byte for byte. Brianza_JR, 9 AIs (copies of `runsmoke`, `mechlog`, `lanelog`): race of 10 laps (`race drive log simlog lanelog mechlog laps=10 track=Brianza_JR steps=1 nopad`) and formation with a standing start (`form1`, 5 laps): the simulation lines identical to main's to the byte; practice of 60 min (`drive log lanelog mechlog track=Brianza_JR steps=1 nopad`, 230,000 frames): 44 lane entries, 9 services, 35 returns to the garage (main 43, 8, 35), the longest wall contact out of a garage 0.68 s (main 0.68 s), no change of a mechanical state in either. `simscan`: `phys_ai_ahead` reaches the same 42 functions, writes (`g_tq_calls`, `g_tq_us`) and reads as main (the hits are taken in the collision passes, on the steps' thread); `walk_item` writes nothing and reads the same 31 shared variables; no `game_rand()`. `simreal_check` 655 constants, 0 differing; `check_build.py` 87 sources compiled; `doc_refs.py` 0 broken in both repositories. Cost: the smoke's steps 0.300 -> 0.298 ms per frame, `prof ai` unchanged; one more build of the car's tables at each aerodynamic hit. VPK and PC (double and float) built without a warning.

### Player's car under the AI compared with the real game: the tables' CG height, the object's CG, the two lateral tables, the reverse's deadline (the game's rule) (22 November 2026, `spec_hdvkeys.md` AITableParams, `spec_ia_suspension.md` §2, `spec_erreurs.md` §3.5)

Follows the section "Player's car under the AI compared with the real game: the AI's aerodynamic damage, the rollovers at the last chicane (the game's rule)" (roadmap, "AI at Montreal compared with the real game"). **Method**: the same as there (recording 024, laps 2 to 12; 020 beside it; the port's telemetry, `drive log nopad telem steps=1 opponents=0 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@T`, T = 3, 4, 5, 6, 7, 8, 9 and 12 s, 120,000 frames, the frozen copy of the PC's `run/UserData` of that section), the PC build and the float build, "before" = main b399ef7 (it gives the figures of that section again to the digit).

**Where the search started.** The roadmap's lead was the table build itself (`sub_598D90`) against `phys_ai_caps` and `phys_ai_brake_power`. Read again, line by line: the deceleration table (the brake torques of the axles over the effective radii, the gear stepped down under its downshift speed, the closed-throttle torque times the ratio and 0.91 - 0.26 (1 - g / n)^2, the mass with each wheel's inertia over its radius), the drive table, the braking table's load transfer and the aero transfer are the port's. What differed is what those transfers are made of, and two smaller rules.

**The game's rules** (`sub_598D90`, `sub_5A1630`, `sub_593A30`, `sub_429800`):
1. **The tables' CG height** is the object's +0x3CC0, written once by the preparation: over the reference plane, the mass-weighted height of `Mass` at `CGHeight`, of 40 % of the tank's fuel (the setup's `FuelRange` at its top, x 0.74 kg/l, + 0.5 kg) at `FuelTankPos`'s height, and of the PM file's `fl_wheel`, `fl_spindle` ... `rr_spindle` (and `rear_axle`) at their corner's AI wheel point before the static sink (the effective radius at the tyre's mounting less `RideHeight`), those masses taken out of `Mass`; then + 0.75 x the ride heights weighted by the dry shares. Every transfer of the tables (braking, drive, the two lateral loops) takes it. The port took the car's CG over its contact points at rest: on the BMW F1 2007 0.240 m against the game's 0.228 m.
2. **The tables' shares** are the wheels' shares of the dry weight, the setup's `CGRight` and `CGRear` as they are (the object's wheel +0x1AC); so are the dry static weights of the AI's springs (their sink) and the roll split. The port moved them by the fuel's place (the player's static loads): 0.558 of the BMW's weight on the rear instead of 0.560.
3. **The lateral transfer** of each axle is over the mean of the two tracks, not over the axle's own (the BMW: 1.4598 and 1.4338 m).
4. **Two lateral tables**: B with the left wheels unloaded by the roll transfer, read for a lateral demand below 0, and C with them loaded; the curvature table takes the larger of the two. The port had C alone (they are equal on a car whose left and right wheels are alike, as the BMW's).
5. **The curvature table's search** tries the speed the step of 0.5 m/s reached before it stops (ten tries, the secant over the last two); the port stopped one try earlier.
6. **The object's CG**, the point the AI's body turns about and its wheel points are taken from: x between the left and right wheels by `CGRight`, z between the front and rear wheels by `CGRear`, both as the setup gives them (the fuel's place does not enter), the height that of 40 % of the tank (rule 1 without the ride heights). The port gave the AI the player's CG with the setup's fuel: the BMW's 5.9 mm forward of the game's (0.1 mm in height), the harness's Hammer 2.2 cm.
7. **The reverse to get unstuck** (line mode 3) ends at the next 4 s deadline whether the car moved or not (or earlier, within 0.5 rad of the bearing of the current waypoint's line point E: corrected in `spec_erreurs` §3.5, which said `wp_pos`; the port already aimed at E). The port went on reversing while the car had not moved 1 m.

**What the port does now**: `physics_assembly.c` `ai_table_cg` (the tables' CG height, `ai_hcg`) and the object's CG (`ai_cg`: the AI copies' and the player's object's `cg`, set by `ai_mark`; the AI's aero elements and its spring compensation are placed about it), `ai_dry_share` (the wheels' `ai_share`, the dry `ai_w0`), `phys_ai_caps_bc` (the two lateral tables over the mean track; `phys_ai_caps` keeps C for the harness); `ai.c` `PerfT.latb` (table B, read by the corner speed for a demand below 0, the curvature table taking the larger), `table_speed` (the tenth try), `recover_step` (the reverse's deadline).

**Figures** (game 024 / 020; 8 runs a build, medians of the laps under 80 s; columns as in the section above; "a rear saturated": `sat2`, the lines in 2nd gear with the brake over 0.5 and the steering under 0.05; "onset": the median lap distance of the last line without brake):

| | game 024 | game 020 | PC before | PC after | float before | float after |
|---|---|---|---|---|---|---|
| Laps (mean) | 76.94 | 77.22 | 76.87 | 76.89 | 76.95 | 76.99 |
| Turns 8-9: on / off / vmin / slip | 1922.5 / 1982.6 / 146.6 / 7.5 | 1922.2 / 1982.7 / 145.7 / 7.2 | 1921.8 / 1982.8 / 147.9 / 6.3 | 1922.2 / 1983.1 / 148.3 / 6.4 | 1922.0 / 1982.8 / 147.9 / 6.1 | 1922.0 / 1983.1 / 146.1 / 7.2 |
| Turns 8-9 vmin, laps 2-4 / 5-7 / 8-12 | 148.8 / 146.4 / 146.6 | 141.5 / 147.1 / 145.0 | 150.4 / 148.0 / 144.7 | 149.2 / 148.5 / 144.5 | 150.7 / 148.4 / 145.0 | 149.5 / 146.3 / 144.7 |
| Turns 3-4: on / off / vmin / slip | 649.1 / 704.5 / 114.1 / 12.7 | 648.5 / 704.3 / 113.7 / 13.1 | 647.8 / 704.3 / 113.4 / 13.6 | 647.8 / 704.4 / 113.6 / 13.9 | 647.5 / 704.3 / 113.6 / 13.6 | 647.8 / 704.3 / 113.2 / 14.0 |
| Turns 6-7 vmin | 92.4 | 91.9 | 93.4 | 93.5 | 93.8 | 92.8 |
| Hairpin vmin | 52.8 | 53.4 | 51.9 | 52.1 | 51.8 | 52.2 |
| Body slip out of 3-4, s 720 / 724 / 728 / 732 (degrees) | 9.7 / 8.1 / 7.7 / 8.4 | 8.9 / 7.4 / 7.2 / 8.0 | 7.5 / 5.3 / 3.5 / 4.9 | 8.0 / 6.1 / 4.8 / 6.0 | 7.5 / 5.2 / 3.2 / 4.8 | 8.3 / 6.1 / 4.8 / 6.4 |
| Body slip out of 8-9, s 1,996 / 2,002 / 2,008 | 6.0 / 3.9 / 2.4 | 5.8 / 3.5 / 2.1 | 5.2 / 2.3 / 1.5 | 5.3 / 3.0 / 2.0 | 5.2 / 2.1 / 1.4 | 5.7 / 3.4 / 2.0 |
| Braking in 2nd: a rear wheel saturated | 49 % | 41 % | 56 % | 53 % | 56 % | 54 % |
| 6th line in 2nd: saturated, rear / front spin | 0 %, 0.9952 | | 22 %, 0.9911 | 0 %, 0.9934 | 26 %, 0.9904 | 4 %, 0.9936 |
| 6th line in 2nd: brake, rear and front loads (N) | 0.818, 3,717, 4,825 | 0.812, 3,731, 4,896 | 0.833, 3,687, 4,848 | 0.831, 3,683, 4,838 | 0.831, 3,698, 4,839 | 0.828, 3,674, 4,829 |
| Onset, 3-4 / 8-9 | 649.1 / 1922.5 | | 647.8 / 1921.9 | 647.8 / 1922.2 | 647.5 / 1922.0 | 647.8 / 1922.0 |
| Last chicane, s 3,940 to 4,060 (s) | 2.939 | 2.736 | 2.670 | 2.702 | 2.788 | 2.837 |
| Laps rolled over at the last chicane | 2 of 13 | 0 of 13 | 11 of 96 | 18 of 88 | 14 of 95 | 16 of 102 |
| Runs with the car caught at the wall | none | none | 0 of 8 | 0 of 8 | 0 of 8 | 0 of 8 |

The steps, measured one at a time (PC / float, same runs): the tables alone (rules 1 to 3 and 5) brought the turns 8-9 minimum to 146.5 / 146.4 km/h and the exits' slides up (3-4 at s 728: 4.1 / 3.8 degrees; 8-9 at s 2,002: 3.3 / 2.6), the 2nd-gear braking unchanged (58 / 57 %); the object's CG (rule 6) brought the rear wheels' slowing to the game's (the 6th line's spin 0.9937 / 0.9929 against 0.9952; the 7th, where both saturate, 0.9891 / 0.9881 against 0.9887) and the saturated lines to 53 / 54 %, the rear load of the 6th line to 3,708 N (3,717 in the game; 3,683 in the final set: these medians move by 20 to 30 N from one set of runs to the next). The medians of turns 8-9 move by a km/h from one set of eight runs to the next with the mix of early and late laps (the PC's "after" has fewer late laps: 66 laps); by laps, the early ones are now within 0.5 km/h of the game's, the late ones still 2 km/h slower.

**What is left open** (measured; no rule found):
- **Turns 3-4**: the braking still starts 1.3 m early (647.8 against 649.1) and the minimum is 0.5 to 1 km/h under the game's on every group of laps. In a run with the walk's debug columns the port's walk binds at the second apex (waypoint 136, limit 33.8 m/s at the last line before the brake, planned speed 33.4); the game's margin there would be about 1.5 m/s larger. On the straight before it the car's speed and lateral position are the game's to 0.1 km/h and 0.01 m, and its deceleration under full brake too (22.5 against 22.6 km/h over 10 m at 230 km/h).
- **Turns 8-9 in the late laps**: from lap 8 on, 144.5 km/h against the game's 146.6, though the tyres' wear and the fuel are the game's to 0.002 and 0.6 l at every lap; the port's minimum keeps falling where the game's stays.
- **Braking in 2nd**: 53 % against 49 %; the pedal stays 1.5 % above the game's on every line (0.831 against 0.818 on the 6th), with the same loads: the planner's margin (the brake scale), not the brake's maximum.
- **The car caught at the wall**: none in these 16 runs; in a run of the steps above (the tables alone, PC) the car again crawled against the end of the pit wall (x 325, z -4) for the last 1,280 s of the run: forward at full lock into the wall's end, stuck 4 s, a reverse of about 1 s that the bearing to the line point ends, and again. Read as the game's (`sub_429800`, `sub_5A0DA0`: `Vehicle Removal` restarts its 30 s at every check above 2 m/s, which the reverse reaches): the same loop would hold the game's car; the game's recordings have two rollovers, neither ending at the wall.

**What the player sees change**:
- The AI cars brake and turn on their tables as the game builds them: a car whose CG height, weight split or tracks differ from front to rear plans its corners with the game's transfers; a car with different left and right wheels has its two corner directions.
- An AI car's body turns about the game's point: its weight sits where the setup's CG settings put it, whatever the fuel; the BMW F1 2007 under braking loads its rear wheels as the game's and locks them less.
- An AI car stuck while reversing stops reversing after 4 s, as the game's.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): main gives `refs_base` and `refs_pc` again (32 of 32 each); this work 23 of 32 identical, `wall` among them (`0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `0.186 m, 8 impacts, engine dead 0, final x -222.40 (wall -252.6)`); the nine AI outputs differ by the AI's tables and CG (`aicap`: the table's lateral acceleration 10.36 -> 10.43 m/s^2 at 15 m/s; `aistatic`: the Hammer's static loads 4,258 / 3,735 -> 4,316 / 3,677 N, its CG 2.2 cm forward; `aibrake`, `aicap_nsc`, `aicap_rt`, `aispin`, `aispin_ae`, `drive`, `hit3nsc` follow): new references `refs_base_mtl11`, `refs_pc_mtl11`. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): main gives `log_ref_current.txt` again to the byte; this work differs from the first line on, by the safety car's position (z -247.54 -> -247.52: its CG, an AI copy's, now the object's); `workers=0` and `workers=2` identical byte for byte. Brianza_JR, 9 AIs (copies of `runsmoke`): race of 10 laps and formation with a standing start (`form1`, 5 laps): every car finishes, no mechanical state changes, the last car in at 617.2 s (main 617.7) and 460.3 s (main 462.1); practice of 60 min (230,000 frames): 44 lane entries, 9 services, 35 returns to the garage (main the same), no mechanical state changes, the longest wall contact out of a garage 0.18 s (main 0.18 s). `simscan`: `phys_ai_ahead` reaches the same 42 functions, writes and reads as main; `walk_item` writes nothing and reads the same shared variables; no `game_rand()`. `simreal_check` 655 constants, 0 differing; `check_build.py` 87 sources compiled; `doc_refs.py` 0 broken in both repositories. Cost: the smoke's `prof ai` 0.14 ms a frame before and after; the tables' build does the lateral loops twice. VPK and PC (double and float) built without a warning.

### Player's car under the AI compared with the real game: the tables' read segment and the lateral tables' side (the game's rule) (23 November 2026, `spec_ai_physics.md` §35, `spec_hdvkeys.md` AITableParams)

Follows the section "Player's car under the AI compared with the real game: the tables' CG height, the object's CG, the two lateral tables, the reverse's deadline (the game's rule)" (roadmap, "AI at Montreal compared with the real game"). **Method**: the same as there (recording 024, laps 2 to 12; the port's telemetry, `drive log nopad telem steps=1 opponents=0 rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@T`, 120,000 frames, the frozen copy of the PC's `run/UserData` of that section), now sixteen hand-over times per build (T = 3 to 18 s), the PC build and the float build, "before" = main dd571b9 (with the eight times of that section it gives its figures again to the digit). A debug build of the port (never committed) wrote each braking walk of the car near turns 3-4, 8-9 and the hairpin: every point's limit, planned speed, segment factor, deceleration and corner speed.

**What the walk shows.** At turns 3-4 and 8-9 the walk binds at the second apex (waypoints 136 and 372) after four or five segments through the first apex whose margins are 10 to 35 m/s: their factor f = 0.025 × the margin (0.3 to 0.9) sets how much of the deceleration the walk counts there, so the planned speed at the second apex depends on the limits and the decelerations between the two apexes. At the hairpin, 1-2, 6-7 and the chicane (onsets within 0.3 m of the game's) the walk reaches its binding apex from the straight. The front tyres' use U is under 0.1 at the onsets (U² under 0.01 m/s) and, under braking, the fronts' grip fractions are the game's within 0.01 to 0.04 at 3-4 (the same use, 1.5 to 2.5).

**The game's rules** (`sub_597580`, `sub_598D90`, `sub_59A3F0`, `sub_59A920`, `sub_433340`; `spec_ai_physics` §35.1, §35.2):
1. **The segment of a table read.** Every read of the AI's tables by the load (A, B, C, D) and of the speed table by the curvature takes s = scale × x, then the segment k by the game's conversion to an integer of s − 0.5 (`sub_433340`: the x87's integer store, to the nearest, even on a tie; the conversion the port already follows for the career's money, the cockpit's layout and the HUD), that is the segment that holds s: an ordinary linear interpolation between the segment's two ends, the last segment extrapolating without bound. The port took the conversion for a truncation (`spec_hdvkeys` said so): k = trunc(s − 0.5), each segment serving half a step past its end, the tables read on the chord of the segment below wherever s is in the first half of its segment (on the BMW's concave tables, up to about 1 % above them). The deceleration table by the speed (`sub_5975E0`, the same conversion) was already read by the integer below.
2. **The lateral tables' side.** The corner speed reads table B (the left wheels unloaded) for a demand below 0 and C (the left wheels loaded) otherwise, in the game's sign, where a right-hand corner is a demand ≥ 0; the port counts the curvature and the banking the other way (toward +latitude) and read B for its own demand below 0: B in the right-hand corners, the opposite of the game. The BMW's B and C are equal to 10⁻⁵ (no difference at Montreal); a car whose left and right wheels or setup differ (the smoke's rF3, the stock cars) planned each corner direction with the other direction's table.

**What the port does now**: `ai_perf.c` `tab_read` (the segment by `lrintf` of s − 0.5 in the default rounding mode, the same bits on both machines) and `e_vc_margin` (B for a demand above 0 in the port's sign).

**Figures** (game 024; 16 runs a build, medians of the laps under 80 s; "on" the median lap distance of the last line without brake; "a rear saturated" the hairpin's lines in 2nd gear with the brake over 0.5 and the steering under 0.05; the sixth line in 2nd its brake pedal):

| | game 024 | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| Laps (mean) | 76.94 | 76.93 | 76.93 | 77.01 | 76.93 |
| Fuel used a lap (l) | 3.267 | 3.267 | 3.258 | 3.251 | 3.253 |
| Turns 3-4: on / vmin (km/h) | 649.1 / 114.1 | 647.9 / 113.6 | 647.9 / 113.3 | 647.9 / 113.4 | 647.9 / 113.3 |
| Turns 3-4 vmin, laps 2-4 / 5-7 / 8-12 | 115.4 / 114.4 / 113.6 | 114.5 / 113.8 / 112.8 | 114.5 / 113.4 / 112.7 | 114.6 / 113.7 / 112.7 | 114.6 / 113.7 / 112.8 |
| Turns 8-9: on / vmin | 1922.5 / 146.6 | 1922.2 / 147.9 | 1922.0 / 145.5 | 1922.0 / 146.1 | 1922.0 / 145.7 |
| Turns 8-9 vmin, laps 2-4 / 5-7 / 8-12 | 148.8 / 146.4 / 146.6 | 149.3 / 148.1 / 144.5 | 148.7 / 145.8 / 144.1 | 149.4 / 146.4 / 144.5 | 148.7 / 145.8 / 144.3 |
| Turns 1-2 / 6-7 / hairpin / chicane: on | 160.1 / 1154.4 / 2586.3 / 3810.7 | 160.1 / 1154.6 / 2586.6 / 3810.7 | 160.3 / 1154.5 / 2586.3 / 3810.9 | 160.5 / 1154.7 / 2586.4 / 3810.8 | 160.1 / 1154.5 / 2586.2 / 3810.8 |
| Body slip out of 3-4, s 720 / 724 / 728 / 732 (degrees) | 9.7 / 8.1 / 7.7 / 8.4 | 8.1 / 5.9 / 4.5 / 5.9 | 8.6 / 6.5 / 5.3 / 6.7 | 8.4 / 6.2 / 5.0 / 6.5 | 8.0 / 5.8 / 4.3 / 5.6 |
| Body slip out of 8-9, s 1,996 / 2,002 / 2,008 | 6.0 / 3.9 / 2.4 | 5.4 / 3.1 / 2.0 | 6.1 / 4.1 / 2.6 | 5.8 / 3.4 / 2.0 | 5.9 / 3.8 / 2.3 |
| Braking in 2nd at the hairpin: a rear saturated | 49 % | 53 % | 53 % | 53 % | 54 % |
| Sixth line in 2nd: brake, rear and front loads (N) | 0.818, 3,717, 4,825 | 0.830, 3,677, 4,838 | 0.826, 3,685, 4,826 | 0.828, 3,679, 4,830 | 0.829, 3,690, 4,825 |
| Laps rolled over at the last chicane | 2 of 13 | 41 of 186 | 38 of 205 | 38 of 206 | 34 of 208 |

The two rules move Montreal little, as their size says: the 8-9 minimum over all laps comes to the game's (145.5 and 145.7 against 146.6; 147.9 and 146.1 before), the slide out of 8-9 to the game's within 0.2 degree on both builds; the onset of 3-4 does not move. From one set of eight runs to the next the medians of a build move by up to 1 km/h (the mix of early and late laps, the rollovers' consequences): the figures above pool sixteen.

**What is left open** (measured; no rule found):
- **Turns 3-4**: the braking still starts 1.2 m early (647.9 against 649.1) and the minimum is about 1 km/h under the game's in every group of laps. Read again and equal: the corner geometry `sub_41C290` instruction by instruction (its probes, the normals' choice, the frame, both curvatures, the material's grip), the line adjustment `sub_41E7A0` (and the car's lateral position through 3-4 is the game's within 0.01 to 0.04 m up to s 705, so the adjusted line is too), the walk again, the sign damper, the margin's smoothing and its history. A diagnostic build with the vertical curvature taken as 0 in every corner speed (not a rule) braked 3.0 m later at 3-4 (650.9), 1 m later at 1-2, the other corners unchanged: the walk's binding apex of 3-4 lies on a crest (waypoint 136, κ_v 0.00083 1/m, the load 8 % under the flat ground's at 36.6 m/s). The game's crest there would have to weigh about half as much; its construction is the port's by the reading and the ground is the game's to the bit (`hatcheck`).
- **Turns 8-9 in the late laps**: from lap 8 on, 144.1 and 144.3 km/h against the game's 146.6. The game's minimum falls to 144.6 at lap 7, then stays at 146.3 to 146.7; the port's goes on falling by about 0.6 km/h a lap to the end, with the treads' wear (front and rear the game's to 0.002) and the fuel (3.26 l a lap, the game's 3.27) the game's. Read again and equal: the wear's grip curve (`sub_597640`, the same linear interpolation), the one-second update and the tables' rebuild.
- **Corner exits**: out of 3-4 the slide stays short (4.3 to 5.3 against 7.7 degrees at s 728); out of 8-9 it is now the game's within 0.2 degree on both builds.
- **Braking in 2nd** (the hairpin): 53 % of the lines with a rear saturated against 49 %, the pedal 1 % over the game's on the sixth line. The roadmap's lead (the brake scale of `spec_speed` 3.4, step 13) is ruled out by the walk's record: on these lines f₁ = 1 and H̃ ≈ −7, so the scale min(1; f₁ + 0.1 (−H̃)) is 1 and the pedal is B_max itself. B_max (`sub_593DA0`) read again: the port's formula; what differs is in its inputs (the wheels' F_max, the engine braking at the revs, 1.1 % lower in the port on these lines and 0.5 % at the same speed, or the brake coefficients).

**What the player sees change**:
- Every AI car reads its grip tables as the game does: corner speeds a few tenths of a percent lower where a load fell in the first half of a table's segment, braking points within a few centimetres.
- An AI car whose left and right wheels differ (a stock car's setup on an oval, a car with a left-right weight split) plans its left-hand corners with its left-hand capacity and its right-hand ones with its right-hand capacity, as the game's; until now each direction used the other's.

**Checks**: harness, float and PC (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`): 32 of 32 identical to `refs_base` and `refs_pc` (`ai.c` is not in the harness), `wall` `0.187 m, 8 impacts, engine dead 0, final x -222.82 (wall -252.9)`, PC `0.186 m, 8 impacts, engine dead 0, final x -222.40 (wall -252.6)`. Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`): main gives `log_ref_current.txt` again to the byte; this work differs from step 780 (rule 1; rule 2 alone from step 1,200, the rF3 cars' two lateral tables differing), every car finishes its five laps; `workers=0` and `workers=2` identical byte for byte. `simscan`: `walk_item` writes nothing, lets nothing escape and reads the same 28 shared variables as main; no `game_rand()`. `check_build.py` 88 sources compiled; `doc_refs.py` 0 broken. Cost: the smoke's `prof ai` 0.13 -> 0.12 ms a frame (one thread); on the Vita newlib's `lrintf` is a call where the truncation was one instruction, not measured on the console. VPK and PC (double and float) built without a warning.

### Player's car under the AI compared with the real game at Brianza_JR: the stall without a stub, the service's start, the wp_wpse point and the lane's hold (the game's rule) (23 November 2026, `spec_garage.md` §10, `spec_speed.md` §3.3 g, `spec_stands.md` §11.3)

**Method.** The real game's recordings of 22 November 2026, never compared before: `rfvita_telem_037.csv` (the `#20
rFactor Hammer`, a closed car, `SRGrandPrix05.rfm`, practice 1 of 60 minutes with 9 AIs) and `rfvita_telem_039.csv`
(the BMW Sauber #09, `NH07.VEH`, `OWChallenge06`, the same), with 035 (the same BMW case, 21 November) beside them: the
player's car handed to the AI in its garage about 2 s into the session, out at the green, one lap from the lane's
crossing of the line, the in lap (low fuel: 5 L and 4 L in the setup), the pit lane, the stop, the garage. The port in
the same conditions (`drive log nopad telem lanelog steps=1 opponents=9 track=Brianza_JR rfm=... veh=...
cmd=Toggle_AI_Control@2 fuelat=0.5,L seed=N`, the real game's `UserData` copied for each run, its careers' filters
giving the same fields of nine BMWs or nine Hammers, `~Pit Crew Sets The Minimum Stop` 0: the real game has no animated
crew), four runs per build, the PC build and the float build (the Vita's simulation types), before = main 95ee4ec. The
local tools (outside the repository) project the recordings on Brianza_JR's AIW.

**What the real game does that the port did not** (copy `p2_pit`) [H]:

1. **The stall waypoint without a stub** (`sub_430000`, `sub_41B2B0`, `sub_41AEE0`, `sub_41BC60`, `sub_431E90`,
   `sub_429D50`; `spec_garage` §10.1 to §10.3). Each car's stall waypoint is the stall stub of its pit (the one-point
   branch 105 + pitlanes + pit), else the waypoint nearest its PitPos. Brianza_JR's AIW has no stall stubs, so every car's
   stall waypoint there is a lane point, without a link: within -10 to 50 m of it along the lane the approach does
   nothing (no dive, no stop, no point with the curvature 0.8); once the car's waypoint is 10 m past it, brake 1 until
   the car is under 0.5 m/s, then it is set on PitPos / PitOri with the gear in neutral and served there. The real
   cars: the BMW drives past its stall at 22.04 m/s and stops 15 m past it, the Hammer 44 m past it, both set on their
   stall in the next 1/40 s. The port dived into the box from PitPos, as for a stub, and stopped in it. The brake 1 is the
   walk's own output, which the brake scale weighs (0.5 above 20 m/s outside a race, 1 at 15 m/s): the real brake trace
   exactly; the port put it after the scale (1 at once). The walk's curvature 0.8 is now given to the stall stub's link
   (wp_ptrs), as the game, not to the lane point nearest PitPos (they differ on about half the pits of the installed
   AIWs).
2. **The tyres and the repair at the service's start** (`sub_560670`; `spec_stands` §11.3, `spec_garage` §10.4): the
   four tyres' wear is 1.0000 in the 1/40 s the car is set on its stall. The port did them at the car's next step after
   its stop, which a car parked in its garage for good never makes: the player's car under the AI stayed in its garage
   on its worn tyres. Now at the stop's start for every AI car (the roadmap's "The AI's tyres and repair at the start of
   its service").
3. **The `wp_wpse` point is a limit for the walk's later points only** (`sub_429D50`; `spec_garage` §10.5): the real
   cars let the brake go in the 1/40 s their nose passes the point (23.1 m/s, 22.8 for a Vp of 22.2), then accelerate to
   the XPITIN line. The port also gave Vp to the walk's first point, the waypoint just passed: it kept braking 5 m past
   the point, down to 21.8 m/s.
4. **The lane's hold** (`sub_4318C0`, `sub_426D90`, `sub_422610`; `spec_speed` §3.3 g): the expected speed 0x5AAC is
   capped by ceiling B as the pedals left it, B lowered to the line speed Vp in the lane; the next tick's acceleration
   a_m, and with it the throttle's band of the pedal passes, is the one at Vp. The real cars hold 22.04 and 22.07 m/s
   for a Vp of 22.22; the port capped the expected speed by B without the lane's limit (the walk's speed, up to 73.6
   m/s, a small a_m, a narrow band): 22.18 and 22.12 m/s.

**In the port** (`ai.c`): `Bot.stall_g`, `Bot.stall_lk` (`stall_wp`), `lane_dist_build` / `lane_d` (the lanes'
distances, the game's waypoint +0x8C), `approach_stall` (the stall waypoint without a link), `WalkIn.stall_lk` (the
curvature 0.8 at the link), the stall's brake among the planner's pedals, the neutral gear in the stop's tick,
`service_start` (from `begin_stop`; the next step's `need_service` only clears the plan), the walk's first point without
the `wp_wpse` limit, the expected speed held to the lane-limited B.

**Figures** (medians; real = 035 and 039 for the BMW, 037 for the Hammer; m/s unless said):

| BMW, pit entry and stop | real | before PC | after PC | before float | after float |
|---|---|---|---|---|---|
| junction (x 796.9) / highest on the branch | 75.90 / 78.34 | 75.93 / 78.40 | 75.92 / 78.39 | 75.92 / 78.39 | 75.92 / 78.39 |
| at the `wp_wpse` point (x 546.2) | 23.06 | 22.64 | 23.18 | 22.64 | 23.24 |
| lowest after it (at x) | 23.01 (543.8) | 21.81 (540.6) | 23.16 (545.2) | 21.82 (540.4) | 23.23 (545.3) |
| highest before XPITIN (at x) / at the line | 36.00 (517.9) / 35.47 | 34.77 (515.7) / 34.63 | 37.22 (515.7) / 37.19 | 34.79 (515.5) / 34.62 | 37.29 (515.8) / 37.26 |
| lane held | 22.04 | 22.18 | 22.04 | 22.18 | 22.04 |
| stopped at x, z | 312.82, -254.24 | 327.84, -249.21 (in the box) | 312.61, -254.24 | 327.83, -249.23 | 312.62, -254.24 |
| set on PitPos (wear, gear) | next 1/40 s (1.0000, 0) | - | next 1/40 s (1.0000, 0) | - | next 1/40 s (1.0000, 0) |
| in the garage after the stop, s (wear) | 7.68 (1.0000) | 7.09 (0.9927) | 7.14 (1.0000) | 7.28 (0.9926) | 7.19 (1.0000) |

| Hammer, pit entry and stop | real | before PC | after PC | after float |
|---|---|---|---|---|
| junction / highest on the branch | 36.21 / 39.05 | 36.70 / 39.22 | 36.65 / 39.24 | 36.61 / 39.24 |
| at the `wp_wpse` point / lowest after it (at x) | 22.77 / 22.69 (543.8) | 22.58 / 22.06 (539.2) | 22.72 / 22.69 (544.6) | 22.73 / 22.70 (544.5) |
| highest before XPITIN (at x) / at the line | 25.40 (517.4) / 25.21 | 24.68 (515.9) / 24.68 | 25.71 (515.6) / 25.67 | 25.72 (515.6) / 25.69 |
| lane held | 22.07 | 22.12 | 22.06 | 22.06 |
| stopped at x, z | 258.58, -254.51 | 303.95, -249.20 (in the box) | 258.93, -254.51 | 258.91, -254.51 |
| set on PitPos (wear, gear) | same 1/40 s (1.0000, 0) | - | same 1/40 s (1.0000, 0) | same 1/40 s (1.0000, 0) |
| in the garage after the stop, s (wear) | 6.95 (1.0000) | 7.03 (0.9960) | 6.93 (1.0000) | 6.93 (1.0000) |

The fuel at the stop: 12 L/s from 1.9 to 2.4 s after the stop in the real game, 2.5 s in the port (the drawn delay);
the targets the setup's pit menu's (50 L, 40 L) in both.

| Laps (lap 1 from the lane's crossing of the line; corners' lowest speed, km/h) | BMW real | BMW after PC | BMW after float | Hammer real | Hammer after PC | Hammer after float |
|---|---|---|---|---|---|---|
| lap 1, s | 39.450 | 39.450 | 39.450 | 71.350 | 70.537 | 70.537 |
| fuel of lap 1, L | 1.695 | 1.830 | 1.796 | 1.493 | 1.433 | 1.433 |
| T1 chicane (lap 1 / lap 2) | 65.3 / 108.6 | 67.9 / 108.4 | 67.5 / 108.6 | 45.7 / 66.0 | 49.8 / 67.0 | 49.8 / 67.0 |
| T2 kink | 160.0 / 160.4 | 159.9 / 151.2 | 159.9 / 160.3 | 86.9 / 87.1 | 88.8 / 88.9 | 88.8 / 88.9 |
| T3 | 125.3 / 125.4 | 124.0 / 123.7 | 124.0 / 125.2 | 76.4 / 76.6 | 77.2 / 77.6 | 77.2 / 77.5 |
| T4 | 192.6 / 193.8 | 193.3 / 194.2 | 193.4 / 194.3 | 101.0 / 101.1 | 102.4 / 102.6 | 102.4 / 102.6 |

The laps did not change (before: 39.425 and 70.525 s). The braking points: the BMW's lap 1 the game's within 0.5 m; elsewhere the port lifts 0.2 to 2.2 m before the game (the BMW's in lap at T1 and T4, the Hammer's T3).
The fuel per lap: the AI burns once a second (`spec_ai_physics` §24), and the port's constant is the game's to four
figures (the drop over the sampled pedal x engine speed: 3.099e-5 for the BMW, 4.850e-5 for the Hammer, in the real game
and in the port alike); a lap of 39 s holds 34 to 38 non-zero samples whose phase in the second is the session's, so a
lap's fuel moves by up to 8 % with it (the BMW's integral of pedal x engine speed over the lap is the game's within
0.2 %). The in lap's T2 of the BMW on the PC (151.2) is two of the four runs held up by a field car leaving its garage.

**Checked**: the harness, float and `-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`: 32 outputs identical to `refs_base`
and `refs_pc`, `wall` at -222.82 (-252.9) and -222.40 (-252.6) (`ai.c` is not in the harness). Smoke (`race drive log
track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical to the byte; against
`log_ref_current.txt` (95ee4ec, the base build gives it to the byte) identical up to step 18,960 (line 3,151 of 3,320),
where the leader, finished, comes down the pit branch between the `wp_wpse` point and the XPITIN line (the walk's first
point, then the lane's hold and the stop past the stall). Practice 1 of 60 minutes with 9 AIs, base and after: at
Brianza_JR 9 services at the stall and 35 stops of 0 s in both, the cars now stopping 17 to 21 m past their stall
(before: in the box, 0.4 to 1.5 m from PitPos), the lane's contacts 31 against 32, every car in its garage at the end;
at Montreal_GP and Jacksonville500 (stubs everywhere, the curvature 0.8 now at the stub's link) the stops at the stall
0.4 to 1.4 m from PitPos (before 0.2 to 0.9), the same numbers of stops (Montreal 7 services against 8 within a
different session's history), no car left in the lane. `simscan`: `phys_ai_ahead`, `ai_call_passes` and `walk_item`
reach the same reads and writes as before (no write for the walk; `WalkIn` has the link). Cost: `prof ai` 0.13 ms a
frame in the smoke and 0.10 ms in a practice, before and after.

**What the player sees change**:
- at Brianza_JR (and at the few pits of other AIWs without a stall stub) the cars coming in for a stop no longer dive
  into their box: they drive past it on the lane's line at the lane's speed, brake 10 m or so past it (gently above
  20 m/s, then hard), stop 15 to 45 m on and appear on their stall at once, in neutral, on new tyres, as in the real
  game;
- the player's car handed to the AI comes out of a stop on new tyres (before: on its worn ones for the rest of the
  session), and every AI car's tyres and repair are done when its stop starts;
- down the pit entry, the cars stop braking as their nose passes the AIW's marked point (0.6 to 1.4 m/s faster just
  after it), then accelerate to the XPITIN line;
- the lane is held at 79.3 km/h for a limit of 80 (before 79.8).

**Left** (roadmap):
- the XPITIN line is met about 2 m later than in the game: the real cars brake for the lane's limit when their front
  reaches the line (the BMW's CG at x 517.9, its nose at 515.8), the port's when its origin crosses it (the CG at
  515.7), so the port reaches 37.2 m/s before the line where the game reaches 36.0 (the Hammer 25.7 against 25.4).
  The game's trigger is a scene response of the vehicle's instance (`sub_4848E0` registers TIMING and PITSTOP with the
  scene, `sub_5E1840`); the scene's test of the vehicle against the trigger polygons is not read (*read and ported on
  23 November 2026*: "The trigger lines met by the car's nose: the pit lane's lines and the timing (the game's rule)");
- on the PC only, the player's car handed to the AI in its garage before its engine has started keeps its engine off
  until the green (then 1.1 s before it moves): its AI object falls asleep at once (`spec_ai_physics` §12) because it
  creeps at 0.0002 m/s where the game's and the float build's creep at 0.0010 to 0.0013 m/s and run the starter (the
  BMW's engine at idle 1.68 s after the switch in float, 1.73 s in the real game). The cause in the PC's evaluation is
  not found (*explained and ported on 23 November 2026*: the object's pose at the switch, "Player's car under the AI at
  Brianza_JR: the object's pose at the switch (the game's rule)");
- the Hammer (the first closed car compared) is 1 to 4 km/h fast in every corner (T1 49.8 against 45.7 km/h: the real
  car brakes harder at the chicane's second apex and takes first gear), the lap 0.8 s short; its launch out of the
  garage is quicker than the game's (4.8 m/s 1 s after it moves against 3.3: the game waits 0.4 s in neutral, then
  takes up the clutch slowly at idle). Not explained (*explained and ported on 23 November 2026*: the next section);
- read, not ported: the race's walk factor on a branch reads the stored stall distance (`spec_garage` §10.3; *ported on
  23 November 2026*: "The race's walk factor on a pit branch (the game's rule)"); read again
  on 23 November 2026: it weighs the braking walk's deceleration on a branch's segments, never where the car stops (a
  race's approach is a practice's, see below);
- Montreal's open items at Brianza_JR: the early lift of Montreal's 3-4 is found again in places (0.2 to 2.2 m before
  the game: the BMW's in lap at T1 and T4, the Hammer's T3), the BMW's lap 1 lifting within 0.5 m; the BMW's T1 is
  2.6 km/h fast and T3 1.3 km/h slow; one lap per recording is too little for the late laps and the 2nd gear's
  braking.

**A race and the port's choice `~AI Turns Into Its Stall` (23 November 2026, `spec_garage` §10.3, §10.6).** The user's
race at Brianza_JR (the Hammer of SRGrandPrix05 handed to the AI) stopped past the stall and jumped onto it, as the
rule above. Read again for a race: the approach (`sub_429D50`) reads neither the session nor the car's type; the one
session test on the stored stall distance (0x597C) is the walk's segment factor on a branch, which sets the braking
walk's deceleration and adds no stop point: no rule of a race brings the car to a stall without a stub. The real game
does not turn its cars into such a stall; the user keeps the port's earlier approach as an improvement: the port's
choice `~AI Turns Into Its Stall` (`port.h`, 1 on the PC and the Vita): a stall waypoint without a link is approached as
a stub's (`ai_field.c` `stall_wp` sets `Bot.stall_turn`; `ai_steps.c` `approach_stall` takes the stub's path; `walk_in` gives the curvature
0.8 to the lane point nearest PitPos, `stop_wp`): the car turns into its box and stops on it. At 0, the game's rule
above. The other rules of this section (the tyres and the repair at the service's start, the `wp_wpse` point, the lane's
hold, the curvature at a stub's link) do not change with it.

**Checked** (PC, `race drive log track=Brianza_JR rfm=SRGrandPrix05.rfm veh=ble_01.veh opponents=9 steps=1 nopad
fuelat=1,2.5 cmd=Toggle_AI_Control@3`, 11,500 frames): at 1 the player's car under the AI stops at (312.17, −249.77) in
its box and is set on PitPos 1.32 m away (`reloc: … why=stall … moved 1.32 m`); with `~AI Turns Into Its Stall="0"` in
`rfvita_options.ini` it stops in the lane at (259.26, −254.51) and is set 53.58 m away, as before.

### Player's car under the AI compared with the real game at Brianza_JR: the AI's anti-roll bars, the AI tyre's curve and the launch from neutral (the game's rule) (23 November 2026, `spec_ai_physics.md` §36, `spec_garage.md` §3.7, `spec_speed.md` §3.4)

Follows the section above (roadmap, "AI at Brianza_JR compared with the real game"). **Method**: the same as there (the
real game's recordings 037, the Hammer, and 039 with 035, the BMW; the port's `drive log nopad telem lanelog steps=1
opponents=9 track=Brianza_JR rfm=... veh=... cmd=Toggle_AI_Control@2 fuelat=0.5,L seed=N`, N = 1 to 4, the real
game's `UserData` copied for each run, `~Pit Crew Sets The Minimum Stop` 0), four runs per car and per build, the PC
build and the float build, "before" = main d934368. Local tools outside the repository put the recordings side by side
(full-throttle acceleration by gear and speed, the saturated wheels' grip, each axle's force against its slip angle,
the rear wheels' slip under traction, the body's slip angle against the lateral acceleration).

**The physics first.** The Hammer's full-throttle acceleration on the straights was the game's within 1 to 3 % in every
gear and its saturated wheels' grip (force over load) the game's within 1 %, but: at the same slip angle the game's
outer rear wheel gave 20 to 40 % less force; at the same tractive effort its rear wheels slipped 1.43 to 1.51 times the
port's; its body slid 0.9 degree more in the corners (the slope of the body's slip angle on the lateral acceleration
35 % steeper); and its front carried 68 % of the lateral load transfer at T2 against the port's 63 %. The BMW's figures
were all the game's. The difference was the AI physics of the closed car, not its driver.

**What the game does** (copy `p2_pit`, `spec_ai_physics` §36) [H]:

1. **The AI's anti-roll bars** (`sub_5A1630`, `sub_5AA2F0`, `sub_5AA350`): the setup's bar value by the player's law
   (v + Base by spring, else Rate[0] v^Rate[1] + Base, the front one none at v = 0 with AllowNoAntiSway, default 1),
   then x AISpringRate x 0.5 and pulled to their mean by AIEvenSuspension, in the pass and in the tables' roll
   stiffness. The port divided a bar by diameter by its track squared (the Hammer's 2.17 times too soft) and tested
   AllowNoAntiSway (default 0) on the notch of both bars.
2. **The AI tyre's curve** (`sub_5A0870`, `sub_583A60`, `sub_592B30`): its initial slope S = 2,500 x (2 x the lateral
   + the braking + the tractive slip curve read at the slip 0.0001 for a peak of 1), at most 3; the force over Fmax is
   S u + (3 - 2 S) u^2 + (S - 2) u^3 up to the peak. The port took 3 for every tyre (`spec_ai_physics` 2.4 d read the
   decompiler's constants). S is 3 for the BMW F1 2007 (and the AE86's front tyres), 1.99 for the "Default" curve of
   the Hammer and the National Stock Cars, 2.01 for the rTrainer's, 2.88 for the AE86's rear: such AI tyres are up to 1.5 times
   softer at small slips.
3. **The launch from neutral** (`sub_461680`, `sub_480D90`, `sub_5A1630`, `sub_5952D0`, `sub_597890`, `sub_598880`,
   `sub_59D770`, `sub_4318C0`, `sub_430FC0`):
   - the player's car's object has a launch as every vehicle's object: its launch speed and clutch rate are drawn
     when the vehicle is prepared, the player's first at a session's load, before the field's (the port copied the full
     model's launch speed, 0: no launch, the clutch closed at once);
   - every gear request first puts the clutch fraction back to 1 and clears the launch;
   - the free engine turns on its torque x the clutch fraction, 0 during the change into first of a launch: the engine
     stays at its idle for the 0.4 s of UpshiftDelay + UpshiftClutchTime / 2 (the port ran it up toward the launch
     speed on its full torque and left at the torque of that speed);
   - the driven wheels carry the engine's inertia in any gear engaged, the launch's too (the port left it out: 8.5
     m/s^2 for the BMW on its clutch against 7.0);
   - a waiting car (states 0 to 4) goes through the tick's output smoothing with its waiting pedals: at the green the
     brake falls to 0.5 then 0.17 (the game, 037 and 039; the port's fell to 0 at once); on a race's grid the blips'
     throttle reaches the engine smoothed. The gearbox is not called while the car waits: first gear is asked for when
     it leaves, as the port did.

**In the port**: `physics_files.c` (`arb`, `ai_shape_set`, `ai_tyre`, `launch_prepare`, `phys_player_launch`,
`phys_player_to_ai`, `request_gear`, `ai_driveline`), `ai_reactions.c` (the player's vehicle's draws at the session's load,
`wait_pedals` in the player's wait and on the grid).

**Figures** (medians of four runs; real = 037 for the Hammer, 035 and 039 for the BMW; m/s unless said):

| Hammer | real | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| green to 0.5 m/s, s | 1.23 | 0.15 | 1.19 | 0.15 | 1.19 |
| speed 1 / 2 / 3 / 4 s after it moves | 3.31 / 7.36 / 8.99 / 12.81 | 4.76 / 8.25 / 9.64 / 14.31 | 3.37 / 7.41 / 8.81 / 12.70 | 4.76 / 8.25 / 9.64 / 14.31 | 3.37 / 7.41 / 8.81 / 12.70 |
| lap 1 (from the lane), s | 71.350 | 70.537 | 71.338 | 70.537 | 71.338 |
| T1 / T2 / T3 / T4, lap 1 (km/h) | 45.7 / 86.9 / 76.4 / 101.0 | 49.8 / 88.8 / 77.2 / 102.4 | 46.9 / 86.9 / 76.4 / 100.9 | 49.8 / 88.8 / 77.2 / 102.4 | 46.9 / 86.9 / 76.4 / 100.9 |
| T1 / T2 / T3 / T4, lap 2 (km/h) | 66.0 / 87.1 / 76.6 / 101.1 | 67.0 / 88.9 / 77.6 / 102.6 | 65.9 / 87.1 / 76.5 / 101.1 | 67.0 / 88.9 / 77.5 / 102.6 | 65.9 / 87.1 / 76.5 / 101.1 |
| braking on at T3 / T4, lap 1 (lap distance, m) | 478.8 / 1,323.7 | 476.6 / 1,323.4 | 478.7 / 1,324.5 | 476.6 / 1,323.4 | 478.7 / 1,324.5 |
| body slip on lateral acceleration (rad per m/s^2) | -0.00630 | -0.00466 | -0.00635 | | |

T1 on lap 1: two runs of four take first gear at the second apex and reach 45.7 km/h as the game's; the two others stay
in second (48.1 and 48.4). At T2 the four wheels' loads are the game's within 1 to 4 % (1,114, 7,184, 2,169 and 5,053 N
against 1,165, 7,190, 2,147 and 5,008). Each rule's share: the bars alone move the corners by 0.1 to 0.6 km/h, the
tyre's curve makes the rest.

| BMW | real | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| green to 0.5 m/s, s | 0.24 | 1.12 | 1.27 | 0.12 | 0.25 |
| speed 1 / 2 / 3 / 4 s after it moves | 7.51 / 13.27 / 19.41 / 21.72 | 7.66 / 13.41 / 19.82 / 21.75 | 7.40 / 13.87 / 19.44 / 21.69 | 7.60 / 13.07 / 19.45 / 21.70 | 7.72 / 13.43 / 19.81 / 21.75 |
| lap 1, s | 39.450 | 39.450 | 39.450 | 39.450 | 39.450 |
| T1 / T2 / T3 / T4, lap 1 (km/h) | 65.3 / 160.0 / 125.3 / 192.6 | 67.9 / 159.9 / 124.0 / 193.3 | 67.2 / 159.9 / 124.0 / 192.8 | 67.5 / 159.9 / 124.0 / 193.4 | 67.7 / 159.9 / 124.1 / 193.4 |

The BMW's tyres (S = 3) and bars (by spring) do not change: its runs after the bars and the curve alone are the same to
the byte as before them; only its launch changes (it now takes up its clutch from rest as the game's: 0.39 m/s 0.2 s
after the green in float against the game's 0.36, 1.12 before). On the PC the BMW's engine is still off until the green
(the roadmap's "The player's car under the AI asleep in its garage on the PC"), which delays its moving by 1.1 s
(*ported on 23 November 2026*: "Player's car under the AI at Brianza_JR: the object's pose at the switch (the game's
rule)").

Montreal (recording 024; eight hand-over times per build, T = 3 to 9 and 12 s, 120,000 frames, the frozen copy of the
PC's `run/UserData` of the earlier Montreal sections; laps 2 to 12 under 80 s): mean lap PC 76.864 s before and 76.973
after, float 77.022 and 76.845, the game 76.939; turns 3-4 onset / lowest 647.9 / 113.2 and 647.9 / 113.7 on the PC,
647.9 / 113.2 and 647.8 / 113.4 in float (the game 649.1 / 114.1); turns 8-9 1,921.9 / 146.0 and 1,921.8 / 145.8, 1,922.1
/ 145.5 and 1,922.0 / 145.7 (the game 1,922.5 / 146.6). The BMW's physics on the track does not change; the sets differ
by their launch and then by chance (the laps over 80 s, after a rollover took a wing off at the last chicane, are 10
and 27 of the PC's, 4 and 24 of the float build's: one or two runs a set).

**Checked**: the harness, float and `-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`, `wall` at -222.82 (-252.9) and
-222.40 (-252.6); 23 of 32 outputs identical to `refs_base` and `refs_pc`; the 9 others (the same in both) are the AI's
physics on the harness's cars (the Hammer by default, the NSC, the rTrainer, the AE86), told apart with variants of the
source: the evaluation order of the tyre's curve alone (u x ((S - 2) u + (3 - 2 S)) + S, the game's, for S = 3) moves
the last digit of `aibrake` (a sign of zero), `aispin` and `aispin_ae`; the curve's slope moves `aicap`, `aicap_nsc`,
`aicap_rt`, `aispin`, `aispin_ae`, `aistatic`, `drive`, `aibrake` and `hit3nsc`; the bars `aibrake`, `aicap`,
`aicap_nsc`, `aicap_rt`, `aispin`, `aistatic` and `hit3nsc`; the launch's rules `drive` (its start from neutral: 0.3 m/s
at 1 s instead of 0.6, the engine at 1,200 rpm instead of 3,342). Smoke (`race drive log track=Brianza_JR walldrive simlog steps=1
nopad`): `workers=0` and `workers=2` identical to the byte; against `log_ref_current.txt` (d934368's build gives it to
the byte) identical up to step 300 (line 42 of 3,320), where the grid's revs during the lights follow the smoothed
blips (ai0 1,683 rpm instead of 1,833); later the field's launches (their draws one place on, after the player's
vehicle's two) and the rTrainers' AI physics (their tyres' curve, S = 2.01, and their bars by diameter). `simscan`: `phys_ai_ahead`, `ai_call_passes` and `walk_item` reach
the same reads and writes as before (no write). Cost: `prof ai` 0.13 ms a frame in the smoke, 0.09 ms in the Hammer's
practice, 0.07 ms in the BMW's, before and after.

**What the player sees change**:
- the AI of the closed cars, the stock cars and the rTrainer (the cars whose TBC curves rise to their peak slower than a
  cubic) corners about 1 to 2 % slower, its body sliding more, as the game's; the AI of the BMW F1 2007 does not change;
- an AI car with anti-roll bars by diameter takes its bars at the setup's stiffness (2.2 times stiffer for the Hammer);
- the player's car handed to the AI out of its garage waits UpshiftDelay + UpshiftClutchTime / 2 in neutral at the
  green with its engine at idle, then takes up its clutch from rest (the Hammer at 3.4 m/s one second after it moves,
  as the game's 3.3); its brake is released over three ticks;
- on a race's grid the AI's engines rev a little lower during the lights (the blips smoothed), and the field's launch
  speeds and clutch rates are drawn one place later (the player's vehicle draws its own first).

**Left** (roadmap): the BMW's T1 on its first lap (67.2 and 67.7 km/h against 65.3); the Hammer's T1 in first gear in
two runs of four only; the AI's engine at idle (*ported on 23 November 2026*: "The AI's engine at idle (the game's rule)"; read, not ported: the game's AI has no idle throttle and holds a running
engine at its idle in neutral; the port's waits at 1,146 and 4,083 rpm where the game's at 1,100 and 4,038, and the
BMW's launch pulls 2.4 % harder than the game's in float).

### Player's car under the AI at Brianza_JR: the object's pose at the switch (the game's rule) (23 November 2026, `spec_ai_physics.md` §37.1)

Follows the sections above (roadmap, "The player's car under the AI asleep in its garage on the PC"). **Method**: the
real game's recordings 039 (the BMW Sauber #09, `OWChallenge06`; 035 beside it) and 037 (the Hammer #20,
`SRGrandPrix05`); the port's `drive log nopad telem lanelog steps=1 opponents=9 track=Brianza_JR rfm=... veh=...
cmd=Toggle_AI_Control@2 fuelat=0.5,L seed=N` (L 4 for the BMW, 5 for the Hammer; N = 1 to 4), the real game's
`UserData` copied for each run (its careers' filters give the fields of nine BMWs or nine Hammers), `~Pit Crew Sets The
Minimum Stop` 0, the PC build (`-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`) and the float build, "before" = main
90c8954. A debug build (never committed) wrote the object's pose, velocity and the wheels' anchors at each pass.

**What the port did.** On the PC only, the BMW handed to the AI before its engine had started kept its engine off until
the green: its object fell asleep (`spec_ai_physics` §12) and the starter, which runs in the passes, never ran. The
sleep is decided by the creep at rest, and that creep is no rule of the 53-bit evaluation: the object's CG is a float
moved by h × v at each pass (`sub_598880`); at x = 328 m a step under half the float's step (v under 0.0018 m/s along x)
does not move it, the stopped wheels' anchor springs keep their force and the velocity settles at their force over the
anchors' dampers. The real game shows the same (0.0009; 0; −0.0005 m/s in the car's axes, the position still to the
millimetre for 20 s). Where the CG freezes depends on the transient after the switch, and the port's transient was ten
times the game's: the object started 2.4 cm too deep in its springs and bounced up at 0.37 m/s (the game 0.03). On the PC
the double full model handed over 8.7·10⁻⁴ m/s along x, the bounce carried the CG over four float steps and it froze at
the anchors' equilibrium (0.0002 m/s: asleep); in float it froze at once (0.0013 m/s: awake).

**The game's rule** (`sub_593310`, `sub_59F670`, `sub_595520`, `sub_595200`, `sub_59C540`, `sub_5A1630` at 0x5A1E07): the
player's object is posed by its CG at the full model's whole-car CG (the body's CG + R o, o the car's +0x1E30), its
wheels, body and contacts hanging from that CG with the AI's own geometry; its model is drawn at that CG less R × the
whole car's CG (the object's offset of the model is the full model's less o), so where the full model was; on the way
back the full model is posed by its whole-car CG at the object's CG.

**In the port** (`physics_ai_control.c` `phys_player_to_ai`, `phys_player_from_ai`, `physics_state.c` `phys_player_shift`, `phys_wheels`; `ai.c`
`pose_model`): the object's frame moved by R (whole-car CG − the AI's CG) at the switch (`Car.pl_shift`), back at the
return; the drawn poses and the wheels of the player's car under the AI in the full model's frame.

**Figures** (medians of four runs; the BMW's switch from 039, its launch from 035 and 039):

| BMW | real | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| compression at the switch, front / rear (m) | 0.0128 / 0.0155 | 0.0354 / 0.0385 | 0.0140 / 0.0165 | 0.0355 / 0.0385 | 0.0142 / 0.0165 |
| at rest (m) | 0.0157 / 0.0199 | 0.0155 / 0.0197 | 0.0155 / 0.0197 | 0.0155 / 0.0197 | 0.0155 / 0.0197 |
| highest vertical speed in the first second (m/s) | 0.034 | 0.367 | 0.030 | 0.371 | 0.028 |
| creep at rest (m/s) | 0.0010 | 0.0002 (asleep) | 0.0018 | 0.0013 | 0.0012 |
| engine running after the switch (s) | 1.72 | at the green (29.0) | 1.68 | 1.68 | 1.68 |
| green to 0.5 m/s (s) | 0.24 | 1.27 | 0.24 | 0.25 | 0.24 |
| speed 1 / 2 / 3 / 4 s after it moves | 7.51 / 13.27 / 19.41 / 21.72 | 7.40 / 13.87 / 19.44 / 21.69 | 7.63 / 13.44 / 19.75 / 21.74 | 7.72 / 13.43 / 19.81 / 21.75 | 7.63 / 13.43 / 19.75 / 21.74 |
| T1 lowest on lap 1 (km/h) | 65.3 | 67.2 | 67.7 | 67.7 | 67.7 |

| Hammer (engine running at the switch) | real | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| compression at the switch, front / rear (m) | 0.0847 / 0.0912 | 0.0634 / 0.0704 | 0.0794 / 0.0864 | 0.0636 / 0.0706 | 0.0795 / 0.0865 |
| at rest (m) | 0.0861 / 0.0935 | 0.0861 / 0.0935 | 0.0861 / 0.0935 | 0.0861 / 0.0935 | 0.0861 / 0.0935 |
| highest vertical speed in the first second (m/s) | 0.026 | 0.182 | 0.059 | 0.183 | 0.059 |
| lap 1 (s) | 71.350 | 71.263 | 71.275 | 71.338 | 71.275 |

The PC's BMW now waits as the game's: engine running 1.68 s after the switch, out at the green in 0.24 s; its float
build did not change (its launch, lap and corners are the same to the hundredth). The Hammer, whose engine runs when it
is handed over, cannot sleep; its bounce is a third of the port's before. Left: the Hammer still starts 5 mm above the
game's pose (the full model's height at rest in its garage, not read). The waiting time to the green is the port's 28.0 s
against the game's 18.7 and 20.6 (the session's start, not compared here).

**Checked**: the smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`) gives
`log_ref_current.txt` again to the byte (no switch to the AI in it), `workers=0` and `workers=2` identical; the harness
does not switch the player's car (unchanged).

**What the player sees change**: the player's car handed to the AI in its garage before its engine has started now
starts it about 1.7 s later and leaves at the green as the game's (on the PC it waited with its engine off and left
1.1 s late); at the switch the car no longer sinks and bounces 2 cm in its springs.

### The AI's engine at idle (the game's rule) (23 November 2026, `spec_ai_physics.md` §37.2)

Follows the section above (roadmap, "The AI's engine at idle: no idle throttle, held at the idle in neutral"), the same
method and runs; "before" = the section above's "after".

**The game's rule** (`sub_597450`, `sub_597890`, `sub_5A1290`, `sub_598880`): a pass's torque is the object's table at
the pass's pedal, with no idle logic (no `IdleThrottle`) and no limiter in it; the pass's pedal is the call's, held
above the bottom of the limiter's band (+0x3180, the stored limit less the larger of RevLimitLogic × 0.5 and 0.01) to
(+0x3184 − speed) / (+0x3184 − +0x3180), speeds in rad/s; at the end of each pass an engine running with fuel is held
at its idle (+0x3188, the mean of `IdleRPMLogic`) and at the top of its range plus the boost's step, in neutral as in
gear.

**In the port** (`physics.c`): `engine_output` without the player's idle logic nor its own limiter; `ai_call_passes`
gives the passes the pedal held under the band in rad/s (`Car.ai_lo_w`, +0x3180; the torque, the tank, the launch and
the recorder read it; before, the torque took the call's pedal times its own band's share in rpm); `ai_driveline`
holds the free engine at the idle and the top (before, at 0.3 × the bottom of `IdleRPMLogic` only).

**Figures** (medians of four runs; real = 039 and 035 for the BMW, 037 for the Hammer):

| | real | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| BMW waiting in its garage (rpm) | 4,038 | 4,083 | 4,038 | 4,083 | 4,038 |
| BMW on its launch's clutch: acceleration (m/s²), engine (rpm) | 7.00, 4,038 | 7.18, 4,083 | 7.02, 4,038 | 7.18, 4,083 | 7.02, 4,038 |
| BMW speed 1 / 2 / 3 / 4 s after it moves | 7.51 / 13.27 / 19.41 / 21.72 | 7.63 / 13.44 / 19.75 / 21.74 | 7.54 / 13.52 / 19.75 / 21.74 | 7.63 / 13.43 / 19.75 / 21.74 | 7.54 / 13.52 / 19.75 / 21.74 |
| BMW lap 1 (s); T1 / T2 / T3 / T4 lowest (km/h) | 39.450; 65.3 / 160.0 / 125.3 / 192.6 | 39.450; 67.7 / 159.9 / 124.1 / 193.4 | 39.450; 67.3 / 159.9 / 124.3 / 193.7 | 39.450; 67.7 / 159.9 / 124.1 / 193.4 | 39.450; 67.3 / 159.9 / 124.3 / 193.7 |
| Hammer waiting in its garage (rpm) | 1,100 | 1,146 | 1,100 | 1,146 | 1,100 |
| Hammer on its launch (m/s²), engine (rpm) | 2.90, 1,100 | 2.81, 1,146 | 2.87, 1,100 | 2.81, 1,146 | 2.87, 1,100 |
| Hammer speed 1 / 2 / 3 / 4 s after it moves | 3.31 / 7.36 / 8.99 / 12.81 | 3.24 / 7.33 / 8.97 / 12.42 | 3.20 / 7.27 / 8.96 / 12.29 | 3.24 / 7.33 / 8.97 / 12.42 | 3.20 / 7.27 / 8.96 / 12.29 |
| Hammer lap 1 (s); T1 / T3 / T4 lowest (km/h) | 71.350; 45.7 / 76.4 / 101.0 | 71.275; 48.3 / 76.4 / 100.9 | 71.275; 48.5 / 76.5 / 100.9 | 71.275; 48.4 / 76.5 / 100.9 | 71.275; 48.5 / 76.4 / 100.9 |

The field's cars waiting in their garages (the same runs' `aiN` lines): the BMWs at 4,037 rpm (4,009 before). On a
race's grid (the smoke) the rTrainers are held at their idle, 1,150 rpm (`IdleRPMLogic` 1,000 to 1,300), between their
blips (1,247 before).

**Checked**: the harness, float and `-DMB_DOUBLE -DPHYS_DOUBLE -DAI_EVAL_DOUBLE`: `wall` at -222.82 (-252.9) and
-222.40 (-252.6); 29 of 32 outputs identical to `refs_base` and `refs_pc`, the 3 others (the same in both) the AI's
engine: `aispin` and `aispin_ae` (the pass's pedal held, not multiplied, under the limiter's band at full throttle in
the top gears), `aistatic` (the CG's x by 1 mm, the engine held at its idle at rest). Smoke (`race drive log
track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical to the byte; against
`log_ref_current.txt` identical up to step 300 (line 42 of 3,320), where ai0's revs on the grid during the lights
follow the idle hold (1,902 rpm instead of 1,683 at a blip, 1,150 instead of 1,247 between them).

**What the player sees change**: the AI's engines idle at the mean of `IdleRPMLogic` (a few dozen rpm lower in the
garages and on the grid); an AI car's launch out of its garage pulls as hard as the game's.

### The trigger lines met by the car's nose: the pit lane's lines and the timing (the game's rule) (23 November 2026, `spec_collisions_joueur.md` §26)

Follows the sections above (roadmap, "The pit lane's trigger lines met by the car's front"), the same method and runs;
"before" = the section above's "after", built with the test word `lanelog`'s new note `timing` (each timing point a
car meets in order) to compare the split times.

**The game's rule** (`sub_4848E0`, `sub_482790`, `sub_482890`, `sub_441A70`, `sub_594660`, `sub_5DD5D0`, `sub_5DC880`):
the five triggers of the SCN (`XPITIN`, `XPITOUT`: `Response=VEHICLE,PITSTOP`; `XFINISH`, `XSECTOR1`, `XSECTOR2`:
`Response=VEHICLE,TIMING`) are objects of type 7 of the collision search grid; each collision pass of a car (every 1/40
s, the player as the AI) tests its 13 segments, from S (the CG of the pass before) to each feeler's end, against them,
and a cut sends the instance's response (the pit lane's events, the scoring and the controller's events). A car
therefore meets a line with its nose; the passes after it cut the line again until S is past it, and the scoring keeps
the first (a timing point in order).

**In the port**: `physics_collision.c` `coll_pass` tests the pass's segments against the triggers (`track_triggers`) and keeps the
lines cut (`Car.trig`), those met (cut by this pass and not the one before, `trig_edge`) and those met since they were
taken (`trig_seen`, `phys_trigger_take`); `ai.c` gives each AI car's tick the lines its pass met (`Bot.trig_met`: the
scoring, the sectors and the order, the pit lane's lines, the line of a car keeping its file) and arms the 2 s decision
at every cut of the line (the game's event at every response); `race_results.c` `timing` takes the lines the player's car met
(its own passes, or the AI's passes of it, `ai_player_trig_take`) for the pit lane, the laps and the sectors, and
`player_line` the same. Until now the AI's tick crossed each line with the segment between its origins, the player with
a point 0.5 m above the origin: about 2 m later.

**Figures** (medians of four runs; real = 035 and 039 for the BMW, 037 for the Hammer; the split times from the real
game's results streams of 22 November 2026, "lap=1 point=1 / 2 t=..."):

| | real | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| BMW: highest before XPITIN, m/s (at x) | 36.00 (517.9) | 37.26 (515.8) | 36.52 (517.5) | 37.26 (515.8) | 36.52 (517.5) |
| BMW: at the XPITIN line, m/s | 35.47 | 37.23 | 36.07 | 37.23 | 36.06 |
| Hammer: highest before XPITIN (at x) | 25.40 (517.4) | 25.66 (515.0) | 25.43 (517.5) | 25.69 (515.1) | 25.42 (517.5) |
| Hammer: at the XPITIN line | 25.21 | 25.62 | 25.21 | 25.67 | 25.21 |
| BMW's lap 1: split 1 / 2 (s into the lap) | 10.052 / 25.729 | - | 10.060 / 25.760 | - | 10.060 / 25.760 |
| Hammer's lap 1: split 1 / 2 | 18.000 / 47.346 | - | 18.015 / 47.360 | 18.050 / 47.390 (one run) | 18.030 / 47.370 |
| the field's first timed lap, BMWs: split 1 / 2 | 10.306 / 26.425 (one car) | 10.365 / 26.290 | 10.325 / 26.240 | 10.365 / 26.295 | 10.350 / 26.300 |
| the field's first timed lap, Hammers: split 1 / 2 | 18.18 to 18.23 / 47.88 to 47.98 | 17.33 / 44.46 | 17.30 / 44.45 | 17.32 / 44.44 | 17.27 / 44.44 |
| Hammer's lap 1 (s); T1 lowest (km/h), gear | 71.350; 45.7, 1st | 71.275; 48.5, 2nd (4 runs of 4) | 71.375; 45.7, 1st (4 of 4) | 71.275; 48.5, 2nd | 71.375; 45.7, 1st (4 of 4) |
| BMW's lap 1 (s); T1 lowest (km/h) | 39.450; 65.3 | 39.450; 67.3 | 39.400; 67.7 | 39.450; 67.3 | 39.400; 67.7 |

(The laps here are the telemetry's crossings of the AIW's start, 1/40 s apart; "-": the player's car under the AI made no
`timing` note before, its timing was `race.c`'s.) The lines are met 2.0 to 2.4 m earlier: the line, split 1 and split 2
of every car 0.03, 0.06 and 0.04 s earlier at Brianza_JR's speeds, so a timed lap does not change and a split by 0.01 to
0.05 s. The player's car under the AI now has the game's split times within 0.03 s. The Hammer's lap from the lane takes
first gear at T1's second apex in every run, as the game's (two runs of four on 23 November with the earlier builds, none
of four just before): it now meets the XPITOUT line, and so its line out of the lane, 2 m earlier. The field's Hammers
are 0.9 and 3.4 s quicker to the splits than the game's field (other drivers and their upgrades: not compared here).

**Checked**: the harness has no trigger (a stub); its 32 outputs the same as the section above's. Smoke (`race drive log
track=Brianza_JR walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical to the byte; against the section
above's identical up to step 4,920 (line 811 of 3,320), where ai0 meets the sector 1 line one tick earlier (its
lap-open mark in the order); every car still finishes its five laps.

**What the player sees change**: every car (the player's included) meets the timing lines and the pit lane's lines with
its nose, as in the game: the AI cars brake for the lane's limit about 2 m earlier, the splits and the pit lane's
messages come a few hundredths of a second earlier.

### The race's walk factor on a pit branch (the game's rule) (23 November 2026, `spec_garage.md` §10.7)

Follows the section above (roadmap, "The race's walk factor on a pit branch"). **The game's rule** (`sub_429D50` at
0x42A0F0 to 0x42A3B9 and 0x42AE42, `sub_427C50`, `sub_42B5B0`, `sub_430000`, `sub_4304B0`): the approach keeps the
stall's distance it works out (0x597C: the stall waypoint's lane distance less the car's waypoint's, within -10 to 50 m
the horizontal distance from R to the stall waypoint, or 100 without a link), 0 at the stop and after a placement; in a
race every segment of the braking walk on a branch takes 1 when that kept distance is 35 m or more, else 0.75 (0.5
outside a race): 0.75 on the whole pit entry (the approach starts at the XPITIN line, the distance 0 since the last stop
or placement), 1 in the lane far from the stall, 0.75 within 35 m. While the approach runs with its distance under 30 m,
the main loop's segments take 0.6. The port took each walk point's distance to PitPos (1 beyond 35 m), and had no 0.6.

**In the port** (`ai.c`): `Bot.stall_d` (worked out in `approach_stall`, 0 at `begin_stop` and at the placements),
`approach_on`, `WalkIn.stall_d` and `WalkIn.approach` (the walk on the threads reads them), the factor on a branch and
the factor 0.6 in `plan_walk`.

**Checked** (PC; races `race drive log nopad lanelog steps=1 opponents=9 cmd=Toggle_AI_Control@3`: Brianza_JR, no stall
stub, `rfm=SRGrandPrix05.rfm veh=rfactor_20.veh laps=6 fuelat=1,4`, and Montreal_GP, stubs everywhere,
`rfm=OWChallenge06.rfm veh=NH07.VEH laps=4 fuelat=1,6.5`; seeds 1 and 2; `~AI Turns Into Its Stall` 0 and 1; the
player's car handed to the AI stops once in each; "before" = the section above's "after"; times in s):

| | Brianza_JR, 0: before / after | Brianza_JR, 1: before / after | Montreal_GP (0 and 1 alike): before / after |
|---|---|---|---|
| the player's car: the branch's start to the XPITIN line | 7.88, 7.88 / 7.88, 7.88 | 7.88, 7.88 / 7.88, 7.88 | 4.10, 4.03 / 4.20, 4.15 |
| the branch's start to the stop | 19.85, 19.85 / 19.95, 19.95 | 18.45, 18.45 / 18.45, 18.32 | 12.53, 12.45 / 12.65, 12.55 |
| set on PitPos from the stop (m) | 64.04, 63.80 / 65.61, 65.52 | 1.61, 1.63 / 1.61, 1.69 | 1.68, 1.71 / 1.73, 1.63 |
| the field after the flag: the branch's start to the XPITIN line (median) | 8.37, 8.02 / 8.17, 8.15 | 8.42, 8.27 / 8.42, 8.20 | 3.52, 3.72 / 3.81, 3.82 |

Every stop is made (at 0 past the stall and set on it, at 1 in the box; at Montreal at the stub), every car goes to its
garage after the flag; in the Montreal race of seed 2 after the change a field car is caught on the track 4 laps in and
removed (Vehicle Removal), a history of the race that differs from the first stop on. The practice set of the sections
above (4 runs a car and a build) is the same to the hundredth in every figure. Smoke (`race drive log track=Brianza_JR
walldrive simlog steps=1 nopad`): `workers=0` and `workers=2` identical to the byte; against the section above's
identical up to step 18,660 (line 3,106 of 3,320), where ai4, finished, plans its walk down the pit branch with 0.75
(H 20.9 m/s instead of 22.1); every car finishes its five laps. `simscan`: the walk reads the two new `WalkIn` fields,
writes nothing.

**What the player sees change**: in a race the AI cars come down the pit entry a little more slowly (a few tenths of a
second at Montreal); nothing changes outside a race.

### The BMW's first chicane at Brianza_JR, and Montreal after the four rules above (23 November 2026)

**The BMW's T1 on its lap from the lane** (roadmap, "The BMW's first chicane on its first lap"): 67.7 km/h at its lowest
on the PC and in float (four runs a build) against 66.2 and 64.4 in the real game's recordings 039 and 035 (the game
itself varies by 1.8 km/h). Compared line by line with both recordings: the downshifts are the game's (into second at s
226, into first at s 259.0 to 259.3, the regulator's blip and the revs within 100 rpm), and so is the braking of the
second apex (0.53 to 0.62 from s 273.7, released by s 279). What differs comes after the brake's release (s 278 to
281, the throttle 0.01 to 0.28 in both): the port's car slows by about 2 m/s² less (8.9, 6.7, 5.3, 3.9 against 10.6,
8.1, 6.8, 5.5 m/s² in 039) and bottoms out 1.4 km/h higher. The car's physics at full lock at 19 m/s in first gear, not
its decision; left open (roadmap). The Hammer's T1 on the same lap is the game's since the trigger lines above (first
gear at the second apex in four runs of four, 45.7 km/h).

**Montreal** (recording 024, 76.94 s; the BMW handed to the AI at T = 3 to 10 s, 120,000 frames, eight runs a build,
the real game's `UserData` copied for each run; before = main 90c8954, after = the four rules above; laps 2 to 12 under
80 s; corners: the lift's lap distance / the lowest speed, km/h):

| | game 024 | PC before | PC after | float before | float after |
|---|---|---|---|---|---|
| mean lap (s) | 76.939 | 76.886 | 76.942 | 76.951 | 76.894 |
| turns 1-2 | 160.1 / 99.1 | 160.1 / 99.8 | 160.1 / 99.7 | 160.1 / 100.0 | 160.1 / 100.1 |
| turns 3-4 | 649.1 / 114.1 | 647.8 / 113.4 | 647.9 / 113.3 | 647.8 / 113.3 | 647.7 / 113.4 |
| turns 6-7 | 1154.4 / 92.4 | 1154.5 / 93.8 | 1154.4 / 93.9 | 1154.3 / 93.7 | 1154.3 / 93.8 |
| turns 8-9 | 1922.5 / 146.6 | 1921.8 / 145.6 | 1921.9 / 145.9 | 1921.8 / 145.7 | 1922.1 / 146.2 |
| hairpin | 2586.3 / 52.8 | 2586.1 / 52.4 | 2586.2 / 52.3 | 2586.2 / 52.4 | 2586.2 / 52.3 |
| last chicane | 3810.7 / 114.5 | 3810.4 / 113.9 | 3810.8 / 113.9 | 3810.7 / 113.8 | 3810.4 / 113.8 |
| laps over 80 s (rollovers at the last chicane) | 0 of 11 | 3 of 88 | 10 of 88 | 4 of 88 | 11 of 81 |

The four rules leave Montreal as it was within the runs' spread (the earlier sections counted 34 to 41 rollovers in
about 200 laps a build; two float runs after stop at 9 and 6 laps, caught after a rollover: "A car caught at the wall of the last chicane's exit" stays open).

### AI: the braking walk on a line other than the dry one, and during a line change (the game's rule) (27 November 2026, `spec_ai_physics.md` §39)

**The game's rule** (`sub_4215B0`, `sub_424570`, `sub_429D50`; read in the disassembly while looking for how the corner
speed weighs the vertical curvature, roadmap "AI at Montreal compared with the real game"):
1. **The next points' corner speed.** The walk steps to each next point with `sub_4215B0`, which returns that point and
   the walk line's lateral curvature averaged around it (the dry line for the mode 8, the outside for 9 and 10, the
   inside for any other mode); `sub_424570` then calls the corner speed with that lateral curvature but with the point's
   dry line vertical curvature, gravity and grip, whatever the line. The line's own crest and banking are read only for
   the walk's first point. The port took the line's vertical curvature and gravity for every point of the walk.
2. **The walk's line during a line change** (`sub_429D50` at 0x429E2D). While a line change fades in, the walk reads the
   geometry of the line of the two that is not the dry line: the new one when the car leaves the dry line (mode 8), the
   old one when it comes back to it, until the fade ends; a line of 12 is walked as 7. The learned speed offsets still
   test the line itself. The port walked the new line from the request on: a car coming back to the dry line planned
   the dry line's corners while still on the inside or the outside.

**What the port does now**: `ai_walk.c` `plan_walk` takes the next points' corner speed on the dry line's geometry (`e_cv_cached`
with the line 0) and the line's lateral curvature (`line_side_next`, the game's mapping of the modes). The first point
is unchanged. `walk_in` gives the walk the line of the rule 2 (`WalkIn.gline`, from the car's line, its fade's weight
and old line); the learned offsets keep reading `WalkIn.line`.

**Measured**: with one driving line the game refuses every line but 8 to a car of the field outside a caution
(`sub_423890`), so at Montreal and Brianza_JR nothing changes: the smoke (`race drive log track=Brianza_JR walldrive
simlog steps=1 nopad`) is identical to `main` to the byte, at 0 and 2 workers, also with the field's cars sent to the
pits (`aifuelat=30,1`), and so is the BMW handed to the AI at both tracks (sixteen runs at Montreal and four at
Brianza_JR, the PC and the float build: the telemetry identical to the byte). On an oval with two driving lines
(Jacksonville500, `rfm=NSCRS06.rfm`, the smoke's words) the race differs from step 10,260 on, where the field's cars run
on the inside and the outside lines (a car's lap distance 1 m apart there; every car still running at the smoke's end,
lap 3). The rule 2 changes nothing in these tests: with it the Jacksonville500 race is the one of the rule 1 alone
to the byte (a diagnostic count found a few hundred walks on the old line of a fade there; no pedal changed).

**What the player sees change**: on a track with several driving lines (the ovals), an AI car on the inside or outside line
plans its braking on the dry line's banking and crests for every point after the first, and a car coming back to the
dry line plans on the line it leaves until its change ends, as the game's.

### Player's car under the AI compared with the real game: recording 024's second drive, the vertical curvature's inputs, the pit exit's release at Brianza_JR (measurement of 27 November 2026)

Follows the section "Player's car under the AI compared with the real game: the tables' read segment and the lateral
tables' side (the game's rule)" (roadmap, "AI at Montreal compared with the real game", "The BMW's first chicane on its
first lap"). **Method**: game 024, laps 2 to 12 under 80 s; the port's `drive log nopad telem steps=1 opponents=0
rfm=OWChallenge06.rfm track=Montreal_GP veh=NH07.VEH cmd=Toggle_AI_Control@T`, T = 3 to 18 s, 120,000 frames, sixteen
runs a build, the PC and the float build, main 93a6d26 (the two rules of the section above leave these runs identical to
the byte); every run on one frozen copy of the real game's `UserData` (the profile decides much: copies taken a few
minutes apart, the user having driven the real game in between, gave the float build's two-drive runs 55 or 10 laps over 80 s). A
diagnostic build of the port (never committed) wrote each point's corner geometry and its three ground probes, the
controller's margins and pedals every tick, and whole braking walks.

**Recording 024 was its session's second drive.** The results file of its session (test day, 18 November 2026, 20:47)
gives laps 1 and 2 under mixed control, back to the pits (recording 023, 307 s), then laps 3 to 14 under the AI (024):
the player took the track twice. The game builds the player's car's profile, the AI's line adjustment included, each
time he takes the track (`spec_ai_physics.md` §15.3), and the adjustments add up while the AIW stays loaded: 024's lines
had one adjustment more than the port's runs, which drove once (three builds: the reference build of a session without a
lap estimate, the vehicle's race build, the getting in). One more build moves 198 of Montreal's 791 main-loop points, by
up to 4.5 cm; at turns 3-4 the second apex's lateral curvatures (waypoints 134 to 136) fall by 1 to 3 %. The runs now
drive to the monitor and back first: `tomonitor=1 redrive=2` before the hand-over.

| | game 024 | PC, one drive | PC, two drives | float, one drive | float, two drives |
|---|---|---|---|---|---|
| mean lap (s) | 76.939 | 77.244 | 76.828 | 77.761 | 77.106 |
| laps over 80 s | 0 of 11 | 44 of 169 | 55 of 166 | 50 of 174 | 55 of 173 |
| turns 1-2: onset / lowest (km/h) | 160.1 / 99.1 | 160.1 / 99.9 | 160.0 / 99.1 | 158.7 / 99.0 | 159.9 / 98.8 |
| turns 3-4 | 649.1 / 114.1 | 647.8 / 113.5 | 648.5 / 115.3 | 647.3 / 113.6 | 648.4 / 114.7 |
| turns 6-7 | 1154.4 / 92.4 | 1154.1 / 93.6 | 1154.6 / 94.8 | 1153.6 / 93.1 | 1154.5 / 94.6 |
| turns 8-9 | 1922.5 / 146.6 | 1921.6 / 145.6 | 1922.6 / 147.1 | 1920.9 / 144.9 | 1922.4 / 146.8 |
| hairpin | 2586.3 / 52.8 | 2586.0 / 52.3 | 2586.3 / 52.1 | 2585.3 / 52.3 | 2586.3 / 51.9 |
| last chicane | 3810.7 / 114.5 | 3810.3 / 113.5 | 3811.0 / 115.0 | 3809.5 / 112.3 | 3811.0 / 114.5 |
| turns 3-4 lowest, laps 2-4 / 5-7 / 8-12 | 115.4 / 114.4 / 113.6 | 114.5 / 113.4 / 112.9 | 116.5 / 115.2 / 114.1 | 114.5 / 113.6 / 112.9 | 116.2 / 115.1 / 114.0 |
| turns 8-9 lowest, laps 2-4 / 5-7 / 8-12 | 148.8 / 146.4 / 146.6 | 148.8 / 145.5 / 143.8 | 149.1 / 146.7 / 145.9 | 148.7 / 145.1 / 141.4 | 148.9 / 146.6 / 145.7 |
| body slip out of 3-4, s 724 / 728 / 732 (degrees) | 8.1 / 7.7 / 8.4 | 5.4 / 3.9 / 5.3 | 7.3 / 6.6 / 7.5 | 3.5 / 1.5 / 3.6 | 7.2 / 6.5 / 7.0 |
| body slip out of 8-9, s 2,002 / 2,008 | 3.9 / 2.4 | 3.5 / 2.4 | 3.6 / 1.9 | 4.0 / 4.0 | 3.9 / 2.0 |

With the game's history every onset but 3-4's is the game's within 0.3 m, the late laps of 8-9 are 0.7 to 0.9 km/h
under the game's instead of 2.8 to 5.2, and the slide out of 3-4 is 0.8 to 1.4 degrees short of the game's (3.8 to 6.2
with one drive). Two and four
extra builds (a diagnostic build, PC) leave the onsets where they are (3-4: 648.1 and 648.0) but take 3-4's lowest
speed to 118.3 and 119.9 km/h: the game's minimums fit one extra adjustment, its session's own history. The laps over 80
s (rollovers at the last chicane, the open item "A car caught at the wall of the last chicane's exit") do not fall.

**The vertical curvature** (the lead the roadmap left: a diagnostic build with every vertical curvature halved moved the
onsets toward the game's). Read again, the port's (`spec_ai_physics.md` §39.3): the three ground probes of `sub_41C290`,
the normal's correction, the frame, the circles; the whole κ_v in the corner speed's load (`sub_59A3F0`'s disassembly);
the walk's later points on the dry line's κ_v (`sub_424570`). Measured: the crest of waypoint 136 (κ_v 0.00083 1/m) is
the ground's own, the road falling 1.39 then 1.87 cm per metre over its two 5.2 m segments, the three points on asphalt
(no `Sink`) and on triangles that overlap no other; the three heights' curvature stays within 0.00071 to 0.00075 1/m
with the points moved from −20 to +20 cm across the line. The walk at the onset (traced): it binds at waypoint 136 after
the first apex's segments, where the deceleration it counts collapses as its planned speed nears the corner's limit
(1.9 m/s² at waypoints 135 and 136, the friction ellipse full) and the segments' factor is 0.025 × their margins (0.1 to
0.9): the onset follows any small change of the limits there, which the halved crest gave and the second drive's lines
give. What is left at 3-4 (0.6 m early, a third of a 40 Hz tick at 70 m/s; the minimum 1 km/h high) stays open.

**The BMW's T1 on its lap from the lane at Brianza_JR** (recordings 039 and 035; the port's `drive log nopad telem lanelog
steps=1 opponents=9 track=Brianza_JR rfm=OWChallenge06.rfm veh=NH07.VEH cmd=Toggle_AI_Control@2 fuelat=0.5,4 seed=N`,
N = 1 to 4, a field of BMWs, the same frozen profile; a second drive changes nothing there, the lane's points are not
adjusted). On that lap the car is still on the pit exit's
branch (waypoints 617 to 621, not the main loop's 83 to 85): the second apex's brake is the walk's first point,
waypoint 618, from the centre's s 273.6 (the nose passes its line, the game's waypoint step) to 278.6, its margin H = L
− U² − v (L the point's corner speed, 21.9 m/s; U the front pair's mean use) driving the pedals through the brake scale
(f₁ = 0.5 on a branch outside a race: the plateau 0.59, the game's 0.60). Rebuilt from each recording's own state (v,
and U from the grip fractions) with the port's L, H at s 276.0 / 276.5 is −1.16 / −0.97 in 039, −1.08 / −0.87 in 035 and
−0.83 / −0.51 in the port (the PC and the float alike; the port's own walk gave −0.87 at 276.3): the game's car is 0.1 to
0.3 m/s faster there and its front pair slides a little more (U² 2.13 to 2.32 against 2.05 to 2.09). Fed with the game's
state the same decision keeps the brake to s 277-278 as the game does; then the release feeds itself (less brake, less
sliding: U² 1.75 at s 277 in the port against 2.08 and 2.46). The decision, the waypoint step and the walk are the game's;
what differs is the car's state entering the release, the speed from s 272 on (the port 0.1 to 0.16 m/s under both
recordings at s 273.5, between them before s 272) and its fronts' sliding: the physics' share, left open (roadmap).

**What the player sees change**: nothing (a measurement).

### Player's car under the AI compared with the real game: the brake's ramp at turns 3-4, the slip reaction's 50 N lock, the exits' throttle (the game's rule) (27 November 2026, `spec_speed.md` §3.4, §9)

Follows the section "Player's car under the AI compared with the real game: recording 024's second drive, the vertical
curvature's inputs, the pit exit's release at Brianza_JR" (roadmap, "AI at Montreal compared with the real game").
**Method**: that section's (024's second drive, `tomonitor=1 redrive=2`, T = 3 to 18 s, 120,000 frames, sixteen runs a
build, the PC and the float build, laps 2 to 12 under 80 s), on main 9c58346 (its float build is ec9a515's to the byte
at Montreal), every run on a new frozen copy of the real game's `UserData` (taken on 27 November 2026, 17:09: 17 of 162
laps over 80 s on the PC and 15 of 174 in float, where the copy of that section gave 55 of 166). The AI ticks of both
recordings are 40 Hz rows (the game's plugin writes the car under the AI at the AI's step).

**Turns 3-4: the onset is the game's.** Read again (`spec_speed.md` §9.1): the walk's start point, its segments' factor
and length, the first segment less the distance from the passing point (0x586C, every tick), the deceleration of
`sub_59A800` (table C whatever the side, table A, the brakes' table), the segment's time (`sub_420DE0`): the port's, but
for two cases never met there. Measured: the onset that the tables count (the last AI tick without brake) is any tick of
the 1.76 m (a 40 Hz tick at 70 m/s) before the place where the smoothed margin crosses the coasting band, uniformly with
the tick's place on the lap: the port's 152 laps (main ec9a515's PC) spread evenly over s 647.6 to 649.5 (median 648.5),
the game's eleven fall eight times between 649.0 and 649.4 (median 649.1). Two measures the tick's place does not move
give the game's: at the same distance the AI ticks' requests are the same (main ec9a515, a run: the last tick without
brake at s 648.2 to 648.3: throttle 0.88 in the game's lap 7, 0.88 and 0.89 in the port's; the first braking tick at s
650.0: brake 0.41 in the game, 0.40 to 0.50 in the port, at 650.3 0.61 and 0.52 to 0.53), and the start of the brake's
ramp (the first braking tick's brake against its distance, one slope over the laps, about 0.6 per m) is at s 649.31 in
the game, the port's at 649.34 on the PC and 649.35 in float. The other corners by the ramp (game / PC / float): turns
6-7 1154.66 / 1155.02 / 1155.09 (a steeper ramp in the port, 0.55 against 0.36 per m), 8-9 1922.68 / 1922.86 / 1922.93,
the hairpin 2587.03 / 2586.85 / 2586.84, the last chicane 3810.78 / 3811.01 / 3811.01 (turns 1-2 have no ramp to fit:
the brake is full at once).

**Turns 3-4: the minimum is the exit's.** The braking to the second apex is the game's within 0.1 to 0.5 km/h (s 652 to
712, the front grip fractions within 0.01 to 0.03); the lowest speed comes after it, at s 715 to 721 (waypoints 137 and
138), where the port picks up speed sooner (PC, medians: 115.1 against 114.6 km/h at s 718, 116.0 against 114.6 at 721,
125.9 against 124.0 at 736). There the AI ticks' throttle requests climb in both from the holding throttle; in five of
the game's eleven laps (laps 2 to 6) they stay at 0.53 to 0.68 for 3 to 7 m (the slip reaction's oversteer branch,
toward the throttle of no engine torque, the rears sliding: their grip fraction 0.40 to 0.43 in both, the game's 1 to 3
% lower), where a run of the port's holds so in two laps of eleven and reaches 1 within two to four ticks in the others;
the front right wheel leaves the ground on the exit's kerb (load under 50 N at s 715.6 to 719) in every lap of both.

**The 50 N lock (the game's rule, `spec_speed.md` §9.2).** At every tick of the pedals' block (`sub_426D90`), the least
of the four wheels' loads under 50 N sets a deadline, the tick's clock + 5 dt (+0x3E6C), and the oversteer branch, the
front-wheel drive's cut and the front predictor are skipped while the clock is at or below it; a placement sets it to −1
(`sub_4304B0`). The clock five ticks later is that deadline: the lock holds the detecting tick and the five after it,
and its test runs in the placement's second too. The port counted 5 steps from the detecting one (the detecting tick and
the four after it), inside the placement's second's test. Now `ai_reactions.c` `slip_freeze_mark` and `slip_reaction`.

**After** (main 9c58346 against this branch, sixteen runs each; the onset is the last AI tick without brake, the ramp
the brake's ramp's start):

| | game 024 | PC, main | PC, lock | float, main | float, lock |
|---|---|---|---|---|---|
| mean lap (s) | 76.939 | 76.864 | 76.867 | 76.762 | 76.910 |
| laps over 80 s | 0 of 11 | 17 of 162 | 6 of 168 | 15 of 174 | 11 of 168 |
| turns 3-4: onset / ramp / lowest (km/h) | 649.1 / 649.31 / 114.1 | 648.4 / 649.34 / 114.9 | 648.5 / 649.40 / 115.0 | 648.4 / 649.35 / 114.8 | 648.6 / 649.37 / 114.8 |
| turns 3-4 lowest, laps 2-4 / 5-7 / 8-12 | 115.4 / 114.4 / 113.6 | 116.5 / 115.1 / 114.2 | 116.2 / 115.2 / 114.2 | 116.4 / 114.9 / 114.2 | 116.4 / 115.2 / 114.3 |
| turns 8-9: onset / ramp / lowest | 1922.5 / 1922.68 / 146.6 | 1922.7 / 1922.86 / 146.9 | 1922.4 / 1922.65 / 147.1 | 1922.5 / 1922.93 / 147.0 | 1922.5 / 1922.62 / 147.2 |
| turns 8-9 lowest, laps 2-4 / 5-7 / 8-12 | 148.8 / 146.4 / 146.6 | 148.8 / 146.5 / 145.8 | 148.4 / 147.5 / 146.3 | 148.4 / 147.0 / 146.0 | 148.6 / 147.5 / 146.2 |
| lowest at 1-2 / 6-7 / hairpin / last chicane | 99.1 / 92.4 / 52.8 / 114.5 | 99.0 / 94.8 / 52.2 / 114.9 | 99.0 / 94.7 / 52.2 / 114.8 | 98.9 / 94.8 / 52.3 / 114.9 | 99.0 / 94.7 / 52.1 / 114.9 |
| body slip out of 3-4, s 724 / 728 / 736 (degrees) | 8.1 / 7.7 / 10.7 | 7.7 / 7.6 / 11.8 | 7.5 / 7.8 / 12.4 | 7.5 / 7.5 / 11.4 | 7.4 / 7.6 / 12.3 |
| body slip out of 8-9, s 2,008 | 2.4 | 2.1 | 2.2 | 2.1 | 2.1 |

Within the runs' spread (the PC and the float build of the same main differ by 0.1 to 0.5 km/h by groups of laps): 8-9's
late laps 0.2 to 0.5 km/h nearer the game's, its laps 5 to 7 0.5 to 1.0 km/h further, 3-4 unchanged. At Brianza_JR
(recordings 035 and 039, the BMW, four runs a build): every corner and pass within 0.6 m and 0.3 km/h of main's (lap 1's
T3 onset 478.5 → 477.9 on the PC, the game's 477.9 and 478.1; lap 2's T2 393.1 → 393.6 on the PC and 393.1 → 393.2 in
float, the game's 391.8 and 392.1).

**Turns 8-9, the late laps** (measured, still open). The walk binds as at 3-4 (the second apex, waypoint 372) and the
brake's ramp starts at the game's (above). The minimum is set at the exit, at the throttle's pick-up (s 1994 to 2001):
in some laps the requests climb from 0.02 by the slip reaction's ceiling (0.02 to 0.1 a tick: the front pair near its
peak, after the ceiling fell with a front wheel's grip), in others they are freed at once to 0.57 to 0.70 by s 1996.5 to
1997.9 (the ceiling released by a drop of the fronts' use, or the lock while the front right wheel is off the ground on
the exit's kerb). In the game's laps 8 to 12 three of five are freed, the two others still at 146.5 km/h; in the port's
0.26 of the laps on the PC and in float, the others at 145.6 (the freed ones at 147.0 and 147.1). The car's latitude at
the exit is the game's within 3 cm in every group of laps (s 1985 / 1995 / 2000, laps 8 to 12: −2.036 / −1.503 / −1.098
m in the game, −2.035 / −1.486 / −1.068 on the PC), and the front right wheel leaves the ground there in both (the first
tick under 50 N after s 1996: 1997.4 in the game's laps 8 to 12, 1999.5 in the port's).

**What the player sees change**: nothing visible; the AI cars' throttle out of a kerb that lifts a wheel stays free one
tick longer (25 ms).

**Tests**: harness 32 of 32 identical in float and on the PC (`sim wall` −222.82 and −222.27, main's); smoke
e6a11666b168 at 0 and 2 workers (main 214bed7e06d8): the first change at step 780, ai3 on its way out of the lane (its
revs 4,798 → 4,797); in the rain 9ea095c3344f (main c927f2a631fb), from step 840 (ai6 in the lane, throttle 0.60 →
0.58); `walkcheck` and `statecheck` clean (with `~AI Walk Ahead` 1 the same lines, 67,536 walks taken from ahead
checked, 0 differing; state uses changed after their last save 0); `tools/simscan.py`: the AI's parallel passes and
walks read and write what they did on main (no write, no shared state); the `prof ai` line unchanged; VPK and PC builds
without warning, `check_build` 94 of 94, `make_public_release` 0 blocking.

### Restart Race, the spotter's phrase and the Escape menu's sounds (the game's rule) (23 November 2026, `spec_stands` §16, `spec_son` §10.5, §18)

Three faults the user met in a race at Brianza_JR (the Hammer handed to the AI, races restarted, his journal of 23
November 2026), each read in the executable (copy `p2_crew`).

**Restart Race and the crew** (`spec_stands` §16). The game restarts the race as any session starts (`Game::Restart`,
`sub_463DD0` → `DynMan::Restart`, `sub_461680`): each car is placed in its garage (`sub_480D90` → `sub_47FA60` →
`sub_55E180`: the stop's state written 4, nothing else of the pit object touched; in single player the pit object is
not made again, `sub_481640` skipped): the game's still crew stays as it was (`crew_placed`). The port's animated crew
(a port feature) now ends its stop at every session's start (`race_start.c` `crew_session_start`: the player's crew and the
AI cars' ones gone, the wheels in the men's hands back on the cars) and is called again at each change of the stop's
state to 1 or 2 from another state (`crew_show`: the moment the game poses its own crew on the stall again), even when
the game's crew stayed shown; `crew.c` makes an instance again when its call changes. Before, a crew left shown by the
restart kept its old call: its men came out and went back at the race's start ("A MAN MOVED WITH THE CAR"), and the
next stop ran on the old clock (the new front wheels never put on: "a wheel was missing" as the car left).
- Checked (PC, `race drive log track=Brianza_JR rfm=SRGrandPrix05.rfm veh=ble_01.veh opponents=9 steps=1 nopad
  fuelat=1,2.5 cmd=Toggle_AI_Control@3,Restart_Race@97,Toggle_AI_Control@104 redrive=4`, 22,000 frames: the crew
  called at 92.44 s, the race restarted at 97 s during the approach, the car handed to the AI again, its stop at
  172 s): before, `crew 0 called with the car 50.0 m from the stall's mark … A MAN MOVED WITH THE CAR` and at the stop
  only the new RL and RR wheels `on its hub (mounted)`; after, `crew 0 gone` at the restart, a new call at 98.97 s, the
  four new wheels mounted, `the men stayed at the stall`. `fuelat=` now sets the tank once per session.

**The spotter's phrase** (`spec_son` §10.5). The spotter's files are the list of its stream (`sub_548440`); the stream's
stop (`sub_5485C0`), which every stop of all the sound makes (the return to the monitor, the Escape menu's choices,
`sub_54A620`), empties that list; leaving the track (`Sound::Post`, `sub_54FE10`) empties the queue of events too. The
port kept the event's remaining files apart from the stream and played them later, "to finish his sentence":
`spotter_stream_stopped` (called by `sound_stop_all` and `sound_track_unload`) drops them, `spotter_post` empties the
queue when the track is left.
- Checked (PC, a window, `race drive log track=Brianza_JR rfm=SRGrandPrix05.rfm veh=ble_01.veh opponents=9 nopad
  cmd=Toggle_AI_Control@3 spotlog escmenu=91.0,0.3,2 redrive=5`: Restart Race chosen in the Escape menu during the lap
  time's six files): before, files 2 to 6 of `PlayerLaptime` played after the restart; after, `spot: the stream
  stopped, 5 files of the event dropped` and nothing more of it. New `spotlog` lines: each file given to the stream.

**The Escape menu's sounds** (`spec_son` §18). The menu (`sub_4BD440`) pauses a session going on and all the sound
(`sub_54A5E0` → `sub_548890`: each voice and each stream paused where it is) when it opens; Cancel lifts the pause it made
and resumes the sound (`sub_54A600` → `sub_548900`); every other choice lifts it and stops all the sound (`sub_54A620`,
as the return to the monitor); Instant Replay leaves the session paused (`sub_44ACA0` restores that flag, and pauses the
sound, at the replay's end). The port ran no step while the menu was open but left the sound playing, frozen:
`race.c` `race_exit_request` (`g_exit_was_paused`, `g_paused`, `sound_pause_car(1)`), `exit_menu_close` and
`rp_instant_end` now do the game's.
- Checked (PC, a window, `race drive log track=Brianza_JR rfm=SRGrandPrix05.rfm veh=ble_01.veh opponents=9 nopad
  cmd=Toggle_AI_Control@3 escmenu=20,4,0 soundrec=40`: the menu opened at 20 s, Cancel 4 s later; the recording's RMS
  per half second): before 6,789 to 7,588 during the menu (the engine heard, frozen); after 0 during the menu, then 6,960
  to 8,814 at once after Cancel, the engine where it was.
- Port tool `escmenu=T,S[,C]` (`autotest.txt`, `main.c`): the Escape menu opened at the session clock T in the car,
  closed S seconds later (the wall clock's) by its choice C (0 Cancel, 1 Exit To Monitor, 2 Restart Race); the journal
  says whether the session is paused at each.

**Asked in the real game** (confirmation): `Pitcrew Detail` 2, a race at Brianza_JR, a stop asked, then Restart Race
while the car drives to the pits: at the restarted race's start the still crew should stand at the stall (a television
camera) until the next stop.
