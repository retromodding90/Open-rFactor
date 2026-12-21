<!-- manual-parts: begin -->
# rFactor Vita porting manual (rfvita), the port's own functions, first part: the crew, the sky, the rain and the lights

A part of the manual `docs/PORTING.md`, whose first lines list its files. It holds the PC's finishing touches, the animated pit crew, the dynamic sky, its shadows and effects, the rain on the track and on the cars, the wiper tool, the Car Tool, the headlights' beams and the lit instruments. A reference to a heading of the manual leads to it in whichever file it is.

---

<!-- manual-parts: end -->

## PC finishing touches (work item 15)

16 November 2026. Spec: `docs/specs/spec_finitions_pc.md` (read in the exe, copy `p1_aero`). The PC's part: `docs/PORTING_PC.md` §28.

- **plat.h**: `plat_command_line` (the command line without the program's name, like `lpCmdLine`; "" on the Vita), `plat_tick_ms` (the system's `GetTickCount`; Vita: `sceKernelGetSystemTimeWide`), `plat_focus_pause` (1 when the loss of focus pauses the session, the game's rule; 0 with the PC's option `NoFocusPause`; 1 on the Vita), `plat_mouse_warp` (the system's pointer brought to a point of the surface; nothing on the Vita).
- **The game's trace** (`trace.c`, `trace.h`): `trace=N` and `+logtime` read in the command line; `<LogDir>trace.txt` under the own folder ("TRACE LEVEL = N", lines `"\n%-12.12s%5d: "` or `"\n%7.1fs: %-12.12s%5d: "` with the port's file and line, level 2 for the entries, 1 for the errors); from 3 on, `tracedyn.txt`: one letter per stage of each frame (menus and driving: a start, b inputs read, c drawing finished, d presented), emptied at 15,000 bytes. `main.c` traces its entries (`main`, `glview_init`, `lang_load`, `menu_load`, `apps_init`, the exit).
- **Focus**: `main.c` pauses the session only if `plat_focus_pause()`; `plat_focus` is always the real focus (sleep `Inactive Sleep Time`, Reset FFB on the return).
- **Pad of the PC's menus**: no more orange cross when the system's pointer can be moved; `display_pad_cursor` puts the pointer (the game's cursor, shapes from its exe) at the menus' cursor while the pad points; the movement made this way does not give the menus back to the mouse (one game pixel). The cross stays on the Vita (`~Drawn Cursor`) and, on the PC, without focus.
- **Caps** (read in the exe): `GMT_MAX_MATERIALS` 48 and `GMT_MAX_PRIMS` 96 removed: a GMT keeps as many materials and primitives as its file (the game creates its materials one by one, `sub_5D92A0`, and keeps the primitives in the file's block, `sub_5D4A10`); `GmtMesh.prims` and `.materials` are allocated to their number and given back by `gmt_free` (or as soon as a file does not read); the linked tables (`track.c`: terrain of the materials, blocks of the materials of an adoption, terrain of the ground; `spin.c`: liveries and uses of the materials, vertices of the shell; `objects.c`: offsets of the primitives) follow. On the Vita, `GmtMesh` goes from more than 100 KiB to less than 200 bytes. `SPIN_TEX` 256 removed (list of the textures of a model that grows). `AUDIO_VOICES` 64 kept: it is the game's bound, the 64 channels of the Miles 7.0d mixer that it does not change.
- **Force feedback**: the hit (effect 8) also gets the push that another car gives the player (`phys_apply_impulse`, like `sub_5A7780` → `sub_572390` for B); the sum is in double, brought back to the car's axes in double, its size truncated then bounded like the game. Established in the exe without a change of the port: ω_av, third term of N (the PLR's aid `Auto Pit Lane`), the force feedback at every frame of a session (monitor, garage, replay), the frame of the neutral zone.
- Checked: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, `refs.sh` identical to `refs_base`; the PC's smoke identical to the byte, `workers=0` = `workers=2`; VPK without a warning.

## PC finishing touches, end (work item 15)

18 November 2026. Spec: `docs/specs/spec_finitions_pc.md` §4.3 and §5 (completed, copy `p1_aero`, queries `pcf01` to `pcf27`, `cmd.txt` put back) and `spec_pc_entrees.md` (§5.4, list of the deduced directions, uncertainty 9). The PC's part: `docs/PORTING_PC.md` §32.

- **Compressed Textures on several threads** (`image.c`, `glview.c`): the D3DX DXT encoder (`image_dxt_dds`) cuts each level into about 128 pieces (bands of block rows, cut across when the level has few rows) and gives the pieces of **all the levels at once**, the small ones first (a filtered level reads the whole source, even the 1 × 1: they are the longest pieces), to a pool of threads (`jobs.h`); each block is written at its place, as the single thread wrote it: **same bytes**. Port choice `~Texture Encode Workers`: PC −1 (the cores minus one, 15 at most), Vita 0 (its heap). On x86-64, the encoder's rounding towards zero is set by MXCSR (seven times cheaper than `fesetround`, which also sets the useless x87 word and queries the processor at each call); the check of the 1,200 blocks against the software copy always decides. `jobs_create` accepts `THREAD_CORE_ANY` (threads not tied to a core). Test words `texenc=N` and `updig` (each encoded map and its fingerprint in the journal). RallyWorld 4.0, Barcelona_GP: 54 maps, **575.8 ms → 101.8 ms** (16 threads), 57 fingerprints identical to the code from before.
- **Force feedback, wheel in the air** (established in the exe, `spec_finitions_pc` §5): the effect (`sub_4AA060`) reads the vehicle, its methods take vehicle + 4; the effect's "+0x2ACC + 488·i" is therefore the triangle that the vehicle keeps for each wheel: for the player, the copy of the wheel's triangle of the multibody model (`sub_593310`, kept off the ground, 0 for a torn-off wheel), for an AI, its last ground probe (`sub_592930`). **A wheel in the air still reads the terrain under it.** Port: `phys_ffb` returns the class of the kept triangle (`MbCar.wheel_ter`, set with `wheel_tri` in `mb_contact`; an AI: `w->terrain` of its probe), −1 only for a torn-off wheel or one without a triangle (before: −1 as soon as the wheel left the ground).
- **Mimic Steering on an AI**: as for any watched car, the vibrations read the rotation of each wheel, the contact of the front wheels and the terrain under each wheel; `phys_ffb_wheels` takes them at the 40 Hz tick of the watched AI (`ai.c`, with its sounds), `ai_ffb_wheels` returns them, `race_ffb_watch` gives them to the force feedback (`RaceFfbWatch.wheels`, `contact`, `surface`). A replay keeps its path (recorded rotations, front right wheel). `ffblog=LogitechG27` with `Mimic Steering="1"` and `cmd=View_Next_Vehicle@8` (copy of the profile): 29,465 frames N 1, wheels at 104 / 99 rad/s, steering vibration (227,610 µs, amplitude 350), 35 frames of kerb on the edges.
- **Fixed tables of `spin.c`** (checked in the exe, `spec_finitions_pc` §4.3): `DeformableInstance` is read into an array of 128 names (`sub_58F0A0`): `SPIN_DEFORM` 32 → 128, names of 64 characters (24 before); `RestrictionSphere` / `ForceFieldSphere` counted then all allocated: `SPIN_SPHERES` 16 removed (list per model that grows, given back by `clear_model`); the game's texture manager has no bound: `SPIN_REG` 1,024 (register of the textures shared between cars) and `SPIN_WANTS` 256 (stage maps of a model waiting) removed (lists that grow). The GEN is read line by line without a bound (`sub_5E0AF0`, `sub_5DF780`): `SPIN_GEN_DIRS` 40, `SPIN_MESHES` 256, `SPIN_DEFS` 64, `SPIN_INST` 96, `SPIN_PARTS` 1,024, `SPIN_MATS` 192, `SPIN_FRAMES` 8, `SPIN_PICKS` 32, `SPIN_IMPACTS` 64 and `SPIN_OCC` 1,408 remain tables of the port, **not removed** (tables in the model, to make growable with its lifetime: remains open, for want of time in this work item).
- **Vita3K** (lock taken and given back, `xfg.PLR` unchanged, `autotest.txt` deleted, the installed `eboot.bin` put back): RallyWorld 4.0, Barcelona_GP, 12 AI (the Vita's full grid, `~Max Opponents`), `race drive log`, 260 s per test: VPK from before work item 15 (d4d773b: `GMT_MAX_MATERIALS`, `GMT_MAX_PRIMS`, `SPIN_TEX` still there) against this one (the caps removed and those of this work item): loading of the track identical (242/242 meshes, 93 materials, 125 textures), no texture reduced or missing, free GPU memory identical (819,593 KiB), the same race (same reset of ai7 at t = 130.61); heap in the race **85,724 to 85,861 KiB → 85,053 to 85,267 KiB** (−0.6 MiB: the GMT tables at the file's size), peak **113,308 → 113,452 KiB** out of 131,072 (+144 KiB, the lists that grow): the memory holds.
- Checked: harness `0.186 m, 8 impacts, engine dead 0, final x -221.35 (wall -251.5)`, `refs.sh`: 32 outputs identical to `refs_base`; the PC's smoke identical to the byte to `log_ref_current.txt`, `workers=0` = `workers=2`; `tools/simscan.py query phys_ai_ahead`: 36 functions, the only writes the counters `g_tq_*` of `track_ground` (like main), `tyre_job`: only `g_tlc`; VPK and PC without a warning.
- **What the player sees or feels that is new**: on a force feedback wheel, the kerb and the dirt can still be felt when a wheel lifts off on a kerb (before: cut while it was in the air); with `Mimic Steering`, watching an AI gives its steering, brake and kerb vibrations (before: only the engine and the driven steering wheel); shorter loadings on the PC (encoding of the textures); no picture changed.

## The ten fixed tables of spin.c made lists (20 November 2026)

Spec: `spec_finitions_pc` §4.3 (the GEN read line by line without a bound, `sub_5E0AF0`, `sub_5DF780`; a GMT's materials made one by one, `sub_5D92A0`, its primitives kept in the file's block, `sub_5D4A10`). Roadmap item "Make the 10 remaining fixed tables of spin.c growable" (closed).

- **What replaces them** (`spin.c`: `list_grow` / `LIST_ROOM`, one block per list, its capacity doubled from 16, the new items zeroed; `LIST_FIT` cuts a model's lists to their size at the end of its load, `load_vehicle_do`; `clear_model` gives them back):
  - `SPIN_PARTS` 1024: `SpinModel.parts`, one part per primitive (`part_room`); the loader's pending textures (`g_pend`, `g_pend_span`, `g_pend_slot`) are as long as the largest model's parts.
  - `SPIN_MATS` 192: `SpinModel.mats`.
  - `SPIN_INST` 96: `SpinModel.inst`. What is kept per instance outside the model (`g_dv_on` and the walks of `dv_compute`, the omni lights' lists `g_car_lights` and their parts, the feeler generation's roles) grows with the instances (`inst_scratch_room`, at the load, never during a drawing); the walks up the parents are bounded by the instance count.
  - `SPIN_FRAMES` 8: the model's `frame_tex` (a part's images from `frame_at`, `part_frame`), as many as its material has (up to the 64 that `gmt.c` reads). The BACKFIRE images' table of 100 (`bf_tex`) is a list too.
  - `SPIN_OCC` 1408: `SpinModel.occ_store`, one block sized at the upload (`occ_room`; the parts' pointers follow it).
  - `SPIN_IMPACTS` 64: `SpinModel.impacts`. Every dent of the session is replayed when the model loads again (`replay_damage`; before: the last 64); a repair empties the list, the model's end frees it.
  - `SPIN_MESHES` 256, `SPIN_GEN_DIRS` 40, `SPIN_DEFS` 64: the load's lists (`g_ld_reqs`, `g_ld_dirs`, `g_ld_defs`, given back at the end of `load_vehicle_do`), and so the showroom scene's search paths and MeshFile lines (8 each before). The GEN is read to its end (before: it stopped at the 256th mesh).
  - `SPIN_PICKS` 32: `g_picks`, the upgrades remembered for the next loads (the menus pass at most `UPG_TYPES`, 32, of `career.h`; the installed maximum is 20 types).
- **Installed mods that went beyond** (a reading tool over `GameData/Vehicles`: 2,584 VEH, every GEN in its race detail levels and as the spinner, 698 MAS, 16,389 GMT): search paths 8 at most (40), MeshFile lines 113 (256), instances 34 (96), parts 341 (1,024), materials 128 (192), upgrade types 20 (32), upgrade tokens 42 (64): none. Beyond:
  - **the occlusion's boxes**: 108 GEN and detail pairs of RallyWorld 4.0, up to 4,292 boxes (208 R2, 208 R5, Fabia S2000 and R5, 208 T16, ZX Kit Car, ZX 16V, Mercedes C9...). In a race with the 208 R2 the port drew 118 parts whole, without the occlusion's test (`occlusion: 7547 boxes in use, 440 KiB held for 10 car models, 118 parts whole`); now `10425 boxes in use, 325 KiB, 0 parts whole`. Same picture, fewer parts sent.
  - **the images**: the showroom scene's overlays (`Showroom.MAS`: `purchased.gmt` `glow`, `locked.gmt` and `not_purchased.gmt` `redglow00`; 10 images, looped animation, playback order 0 to 8, six 8, then 9). Images 08 and 09 were not loaded and entries 8 to 14 of the order showed the material's own image; now the whole animation (4 more textures, 171 KiB, in the showroom of every car). The 10 to 17 images of RallyWorld's BACKFIRE materials go through `bf_tex` (33 at most, the game's rule, unchanged), the 12 of CIVICHC's tread show only entries 0 to 3 (`spec_objets_etat` 2.1, unchanged).
- **Memory**: `SpinModel` goes from 418,608 to 15,200 bytes on the Vita (32-bit ARM sizes, zig `arm-linux-gnueabihf`); with its lists, a RallyWorld opponent model holds 58 to 93 KiB on the PC (the new `its tables` part of the `body N account` lines, with the parts, instances, materials, images and boxes counted) and 56 to 89 KiB on the Vita, against 409 KiB before; the loader's static tables are gone (pending textures 85 KiB, mesh requests 57 KiB, search paths and tokens 12 KiB). A model's lists are a handful of blocks (parts, instances, materials, images, BACKFIRE images, boxes, dents), never one per part. No bound is needed for the Vita (no `port.h` line). Not measured in Vita3K (the Vita's work comes after the PC's, the user's decision).
- **Feeler frame read from the HDV** (`spec_collisions_joueur` §4.1, roadmap item closed): already ported by 64d18fd (14 November 2026): `d = (GO.x - CG.x, -CG.y, GO.z - CG.z)` added to the HDV's feelers, for the player (`physics_load.c`, the placement's B) and the AI (`make_feelers`); manual 7de0553.
- **Checked**: 28 screenshots of four PC runs on Brianza_JR, paused at 12 s (`weather=0 steps=1`, `cmd=Pause@12`, then the cockpit, the swingman camera, four opponents by View Next Vehicle and a tracking camera): OWChallenge06 (rTrainer), SRGrandPrix05 (Hammer...), NSCRS06, RALLYWORLD4 with the 208 R2 and 9 RallyWorld opponents: **identical byte for byte** to main 809df26 (two runs of the base are identical too); the cars' loads (`car:`, `body N`) identical, the showroom with its 4 more textures. Harness: 32 outputs identical to `refs_base` (float) and to `refs_pc` (`-DMB_DOUBLE -DPHYS_DOUBLE`); smoke of the PC identical byte for byte to `log_ref_current.txt`, `workers=0` = `workers=2`; `tools/simscan.py query phys_ai_ahead`: only the `g_tq_*` counters of `track_ground`, as main; `tools/check_build.py`; VPK and PC without a warning.

## Animated pit crew (a port feature)

19 November 2026. **This is not a feature of the game.** rFactor 1.255 has neither actor nor animation in the pits: its crew is a still instance of `STARTBOX.GMT` ("Pits: crew, lane agent…", `spec_stands.md` §8.2). The port can draw an animated crew in its place, taken from a **crew set**: a folder of the port's own (a `crew.ini` and binary glTF models, "A set's format" below), in the folder of the sets ("Where the port looks for the sets" below), never among the game's files. The port ships three sets, the pack of `packs/pitcrew/` ("The crew pack in `pitcrew/`" below), found by default on both machines; without a set, nothing changes. The moments of the service read in the exe to time the animation: `spec_stands.md` §11.

**What the player sees.** At the stop's request (or at the lane's entry), the men come out of the garage one after the other and take their posts around the stall. The lollipop man waves to the approaching car, then holds it. The wheel men lean in when the car stops; each one unscrews, takes off, puts on and screws his wheel during the window in which the game lifts that wheel, then signals. The fuel man plugs the hose in when the flow starts and unplugs it when it ends. The lollipop goes up at the end of the service, then everyone goes back to the garage. If a tyre is not changed, its man stays at his post; without fuel, the fuel man stays at his post too. A stop/go served alone shows only the lollipop man. The service itself (tyres, fuel, repairs, jacks' laws, sounds) stays the game's: the crew follows it, and with `~Pit Crew Sets The Minimum Stop` (below) a stop lasts at least as long as the crew's gestures.

**Rules taken from the game** (`crew.h`, `race_capture.c` `capture_crew`):
- the local player's car has a crew, as in the game (`Pitcrew Detail` 2 and `STARTBOX.GMT` loaded: otherwise no crew, animated or not; with `~Pit Crew Full Detail`, 1 on both machines, `Pitcrew Detail` is read as 2 whatever the player's value: see the table below); the AI cars' own crews are a port choice (`~AI Pit Crews`, "The stop never shorter than the crew, and the AI cars' own crews");
- it is shown at the same moments as the game's instance, and drawn where the game draws it: at the wheel, at the monitor, and in an instant replay as it stood when the replay began; never in a file played back ("The crew in every view, and the team colours" below; until 23 November 2026, only at the wheel and outside a replay);
- it is drawn in the same views and within the same LOD distance as `STARTBOX.GMT`;
- at the service's start, it goes from the stall to the car, as the game re-poses its crew (`sub_562CA0` → `sub_55C170`).

**A gap of the port fixed on the way.** Before 19 November, the port left the `STARTBOX.GMT` instance on the stall during the service. The game re-poses it on the car: the same offset R·(0, 0.4, 2.1), but from the car's point R and in its rotation, until the next change of state. The port now does the same (`car_ref_frame`). This only shows if the car stops beside its mark.

**The call follows the game's crew, not its drawing** (22 November 2026). The game's crew stays shown after the AI's
stop of the player's car, through the monitor and the Drive ("The crew once the player's car is placed again in its
garage (the game's rule)"), but `capture_crew` draws it only at the wheel and outside a replay: the animated crew saw it
vanish at the monitor and appear at the Drive, and called its men out of the garage again while the player sat in it
(the user, 21 November 2026). `CrewView.drawn` now carries the drawing apart from `shown`: out of the views the men are
neither posed nor drawn, but the instance's call and its clock go on. Checked (PC, `--Headless`, `PitCrewDir` set,
`drive log nopad steps=1 track=Brianza_JR opponents=0 cmd=Toggle_AI_Control@5 tomonitor=2470 redrive=2480`): before,
`pitcrew: crew 0 gone at t=2470.03` then `called at t=2480.02 (state 4)`; after, one call at 2,374.67 s only, the
`pitobj:` and `aitoggle:` lines identical. Since 23 November 2026 `drawn` is the views' rule (the game's crew is drawn
at the monitor and, as it stood, in an instant replay: "The crew in every view, and the team colours" below).

**Instances.** The content (skeleton, meshes, materials, clips) is loaded once per track and shared: since 22 November 2026 every installed set the cars may need (the first by name, and the first of each car kind, crew.ini `[Set] Kind`), so that nothing loads during a session. Each crew is an instance per car and stall, made at its call (slot 0 the local player's car, `CREW_SLOT_AI(i)` AI car i's), with its view of the service (`CrewView`), its own clock of steps, its car's wheels, its garage's side and its set (its car's kind, taken at the call). The AI cars' crews are fed with `~AI Pit Crews` (see "The stop never shorter than the crew, and the AI cars' own crews").

**The port's choices** (`port.h`; like every port choice, each can be set in `rfvita_options.ini`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Animated Pit Crew` | 2 | 2 | 0: the game's crew; 1: only the roles `Lite=1` (the lollipop man); 2: the whole crew. Without a set installed, the game's crew, whatever the value. The picture only since 17 December 2026: the sets are loaded and a stop's length made from the whole crew whatever the value; the launcher's switch "Animated pit crew" (2 or 0); online a server may draw the whole crew on every machine (`~MP Force Pit Crews`; "The crew switched off, a server's forcing and the same pack online" below). Read at each frame |
| `~Pit Crew Low Model` | 1 | 0 | 1: the set's `ModelLow` (fewer triangles and bones, a smaller map) instead of its `Model`. Read at the track's load |
| `~Pit Crew CPU Skinning` | 0 | 0 | 1: the vertices turned by the processor; 0: by the GPU (skin programs), the processor only if such a program cannot be made. Read at the track's load |
| `~Pit Crew Car Kind` | 1 | 1 | 1: each car's crew is the set of its kind (`[Set] Kind`: open-wheeler or closed car, measured on the car's own model) and the fuel man's place comes from the car's model (open-wheeler: behind the driver; closed: over the rear wheel), see "What the game reads about the car's kind" below; 0: the first set for every car, the fuel man at the HDV's `FuelTankPos`. Read at each stop |
| `~Pit Crew Stock Cars` | 1 | 1 | with `~Pit Crew Car Kind`, a car that is not an open-wheeler and whose HDV has `[GENERAL] Rules=1` (the game's stock car rules, rFactor's one stock-car key) is a stock car: the stock-car set (`Kind=Stock`), else the closed-wheel set; 0: a closed car. See "The stock-car set and the stock cars" |
| `~AI Pit Crews` | 0 | 1 | 1: each AI car's own crew at its own stall, the set of its kind, posed within the game's crew's LOD distance (see "The stop never shorter than the crew, and the AI cars' own crews"); 0: the player's car's crew only. Read at the track's load |
| `~Pit Crew Sets The Minimum Stop` | 1 | 1 | 1: no stop shorter than the crew's gestures: the service lasts the longer of the game's time and the crew's work (same section); 0: the game's service exactly, the gestures squeezed into it (1 to 3 times faster). Changes the stops' durations when a set is installed. Read at each stop |
| `~Pit Crew Full Detail` | 1 | 1 | 1: the PLR's `Pitcrew Detail` read as 2, whatever the player's value or the graphics preset (Basic and Normal write 0, High 1; `settings.c` `settings_pitcrew_detail`): the game's crew (`STARTBOX.GMT`) and the lane's workers loaded at every track (`track_pits.c` `actors_load`), so the animated crew too, and the grid's hostesses all made, posed as the game poses them at 2 (`race_start.c` `girls_place`). Every player sees the crew and the stops last as long for everyone: with `~Pit Crew Sets The Minimum Stop` a stop's length depends on a crew being loaded (5 December 2026: two players in one race, one at 0, had no crew and shorter stops). The menu still shows and saves the player's value; 0: that value, as the game. Read at the track's load |
| `~Pit Crew Open-Wheel Pace` | 1.5 | 1.5 | with the minimum stop, the speed of the open-wheel set's (`Kind=Open`) service gestures on an open-wheeler (any set on another kind of car: 1, the clips' speed) |
| `~Pit Crew Closed-Wheel Pace` | 2 | 2 | the same for the closed-wheel set (`Kind=Closed`) on a closed car (its four-tyre work 24.9 s at the clips' speed, about 12.5 s at 2; the user's choice, 22 November 2026) |
| `~Pit Crew Team Colours` | 512 | 1024 | each car's crew dressed in its car's colours on one motif (`crew.ini` `TeamSuit=`, `TeamHelmet=`; the wheel gun `TeamTool=`), the coloured maps at most this many texels a side; 0: the sets' own maps ("Team colours from the car's livery: one motif"). Read at the track's load |
| `~Pit Crew Stock-Car Pace` | 1.65 | 1.65 | the same for the stock-car set (`Kind=Stock`) on a stock car: from 1.64 every tyre is changed inside the game's jacks' windows of the installed stock car (NSC06), on either garage side |

Two text keys of `rfvita_options.ini` choose the sets (no `port.h` line: they name folders): `~Pit Crew Folder` (the folder of the sets) and `~Pit Crew Set` (one set, by its folder's name).

**Where the port looks for the sets.** The folder of the sets is `~Pit Crew Folder`, else the machine's (`plat_pit_crew_dir`): on the Vita `ux0:data/rfvita/pitcrew` (beside the port's own files) when that folder is there, else `app0:pitcrew`, the pack the VPK carries; on the PC the key `PitCrewDir` of `rfpc.ini` (or `--PitCrewDir`), absolute or relative to `rfpc.exe`, by default `pitcrew` beside `rfpc.exe`, where the build copies the pack, and none when the key is given empty (`docs/PORTING_PC.md` §34). A set is a subfolder of it that holds a `crew.ini`. `~Pit Crew Set` names the one to load; else, at the track's load, the port loads the first subfolder by name and, with `~Pit Crew Car Kind`, the first one of each car kind (`[Set] Kind`), each once: one folder may hold an open-wheel set, a closed-wheel set and a stock-car set side by side, and each car gets the set of its kind (none of its kind: the first set). No path is written in the code. The journal says what was found: `pitcrew: animated crew: no set (folder "...", Mods/PitCrew): the game's crew`, or `pitcrew: animated crew: N sets loaded, each car's crew by its kind: <name> (<kind>), ...`.

**A set's format** (format 1). A set's folder holds its `crew.ini` and the models it names. `crew.ini` is text, `Key=Value` lines in sections (`[Set]`, then one `[Role]` per man); a line starting with `;` or `#` is a comment; keys and the names of steps are read without case. A key the port does not know is skipped, so an older `crew.c` reads a newer set, and a set without the later keys behaves as before. Every point is in the set's frame, the glTF's: right-handed, Y up, metres, the stall's mark at the origin, the car's front towards +Z, its left towards +X.

- `[Set]`:
  - `Name`; `Format=1`;
  - `Model` (the full model) and `ModelLow` (the light model, optional; `~Pit Crew Low Model`);
  - `Kind=Open|Closed|Stock`: the cars the set is for (open-wheelers, closed cars, stock cars; `~Pit Crew Car Kind`, `~Pit Crew Stock Cars`); none: any car;
  - `Garage=Right|Left`: the side of the car the garage is on in the clips; the port mirrors the crew when the stall's garage is on the other side;
  - `TyresAfterFuel=1`: the order of a GT stop, the car fuelled on its wheels, then lifted for its tyres once the fuel man's nozzle is out (with `~Pit Crew Sets The Minimum Stop`: "The stop never shorter than the crew, and the AI cars' own crews"); none or 0: the game's order, the tyres and the fuel at the same time;
  - `HubFL`, `HubFR`, `HubRL`, `HubRR` (`x,y,z`): the wheel centres of the clips' reference car;
  - `Filler=x,y,z`: the reference car's fuel filler (where the clips put the hose's nozzle at the plug);
  - `Tyre=<radius>,<half width>`: the clips' wheel (the wheel node at its centre, its axle the node's x);
  - `Hips=<node>`: the skeleton's hips (a man's feet's room is measured below them); `ArmL`, `ArmR` and `Spine` are read and no longer used;
  - `Livery=<slot>,<material>[,<material>...]`: the model's materials that wear the car's livery map of a pit crew's slot (`pitbody`, `pithelmet`, `lollipop`, `refueler`) in place of their own ("The crew in every view, and the team colours" below);
  - `Complete=Missing|None|<families>` (a set of the `Mods` folder only): the men of the port's own set that complete it ("Pit crews from the Mods folder" below);
  - `LentPlace=<family>,<along>,<out>` (a set of the `Mods` folder only, a line per family): where the lent men of a family stand, moved from the port's set's place ("Pit crews from the Mods folder" below);
  - `RepairPlace=<who>,<along>,<out>` (a line per man or new wheel): in a stop that repairs the car only, where one of the set's men stands or one of the new wheels his hands lay down lies, moved from the clips' place ("Pit crews from the Mods folder" below, "Places in a repair");
  - `StopLength=Gestures` (a set of the `Mods` folder only): its stops as long as its gestures take, offline and online, online never shorter than the pack's set's ("Pit crews from the Mods folder" below, "A stop's length");
  - `Version=<text>`: the set's own release, said in the journal at the load (printable ASCII, 31 characters at most; a set of the `Mods` folder: `pitcrew: Mods/PitCrew/GT/<name>: set <Name>, version <text>`, `(no Version line)` without it).
- a `[Role]` per man (16 at most):
  - `Name`;
  - `Kind=Wheel|Gun|Carrier|Lollipop|Fuel|Screen|Jack|Body|Corner`: a wheel man (one wheel); the gun man and the wheel carrier of one side, two wheels each in turn (a crew of two men a side: "Two men a side" below); the lollipop man; the fuel man; the GT set's windscreen man, air-jack man, damage crew and corner men, with their own keys ("The GT set's windscreen, air jack and damage crews" below);
  - `Wheel=FL|FR|RL|RR` for a wheel man, `Wheel=<front>,<rear>` for a gun man or a carrier, with `Partner=<the other's Name>`;
  - `Anchor=FL|FR|RL|RR|Front|Rear|Middle|Left|Right|Filler|Screen|Jack`: the point of the car he keeps his place to (`Filler`: the set's filler on the real car's, "The fuel man at the filler" below; `Screen` and `Jack`: its windscreen and its air jack's coupling, "The GT set's windscreen, air jack and damage crews" below); `Anchor2`: a two-wheel man's second wheel;
  - `Lite=1`: he is shown at `~Animated Pit Crew` 1; `StopGo=1`: he is shown for a stop/go alone;
  - `Meshes`: the names of the model's meshes he wears and carries; `Props=` those of them shown only in the steps of `PropsSteps=` ("Props shown out of the garage" below);
  - `Tool=<moved node>,<tip node>` (a wheel gun) and `Hose=<nozzle node>,<fixed node>` (the fuel hose): where his tool meets the car ("The men on the real car" below);
  - `Trolley=`, `TrolleyLow=`, `TrolleyAt=` and `TrolleyYaw=` (a fuel man): a sealed fuel trolley in place of his props when the build opens it ("The fuel trolley of a private build" below);
  - `WheelNode=<node>`, `WheelNode2=<node>`, `Carry=` and `Unused=`: the car's own wheels in his hands ("The car's own wheels in the crew's hands" below); `Appear=` is read and no longer used;
  - `ReleaseAt=<s>` and `UnplugAt=<s>`: the moment of a step's clip that gives the departure, or takes the nozzle out of the filler ("The stock-car set and the stock cars");
  - `RepairOutAtTurn=1` (a gun man or a carrier): in a stop that repairs the car only, he waits in the garage and comes out at his turn, as `OutAtTurn=1` has him do in every stop ("Pit crews from the Mods folder" below, "A wheel man out at his turn in a repair");
  - `FreeAt=<s>`, `FreeAt2=<s>`, `OnAt=<s>`, `OnAt2=<s>` (a carrier) and `DoneAt=<s>`, `DoneAt2=<s>` (a gun man): a side's wheel work overlapped, the carrier's Mount started that far into his gun man's Work, the new wheel home that far into the Mount, the gun man's part of his Work over ("The wheel's pace: the new one on as the old one is off");
  - then, for each step, its list of clips (the names of the model's animations, comma-separated, 6 at most): `Garage`, `Out`, `Ready`, `Close`, `Guide`, `Steady`, `Work`, `Signal`, `Done`, `Release`, `Await`, `Departed`, `Go`, `Plug`, `Fill`, `Unplug`, `Back`, `End`, `Cancel`; a two-wheel man's `Hold`, `Screw`, `Move`, `Work2`, `Hold2`, `Screw2`, `Signal2`, `Mount`, `After`, `Pickup`, `Steady2`, `Mount2`, `Putaway`; a lollipop man's `Match`. The steps `Garage`, `Ready`, `Steady`, `Done`, `Await`, `Fill`, `End`, `Hold`, `Hold2`, `After` and `Steady2` loop; the others play their list once. A clip the model does not have is reported in the journal and left out.
- the models: **binary glTF 2.0** (`.glb`), read by cgltf (MIT, `game/third_party/cgltf.*`, its licence shipped in the VPK and beside `rfpc.exe`):
  - a single skeleton of nodes (256 at most) for every man;
  - skinned meshes as lists of triangles with normals and UVs, 4 influences per vertex;
  - one animation per clip (rotations and translations; the scales are ignored);
  - its images PNG (glTF exporters' default: every colour type and depth, interlaced or not, `png.c`), JPEG or DDS (extension
    `MSFT_texture_dds`, preferred to a texture's own source), inside the file (only the `.glb`'s own binary chunk is read: no
    outside buffer or image file); "PNG images in a crew set's models" below.

**Making a set.** Any tool that writes binary glTF will do (Blender for example):
1. a single skeleton for all the men;
2. each man has his meshes, named in `Meshes`;
3. the clips of each role, played in the stall's frame, around a reference car whose four hubs (and filler, wheel size) are given in `[Set]`;
4. the maps in PNG, JPEG or DDS, inside the `.glb` (a DDS keeps its own levels and takes the least memory: a set for the
   Vita keeps DDS maps, "PNG images in a crew set's models");
5. `crew.ini` names the roles, their anchors and the clips of each step.

The port fits each man onto the real car: his anchor on the reference car is moved onto the same anchor of the car being served ("The men on the real car" below). The sets of `packs/pitcrew/`: an open-wheel set with one man a wheel and a stock-car set, made from free assets by a conversion script that is not in the repositories, and the closed-wheel `gt` set, made whole by the port's own generator `tools/pitcrew/` ("The GT set's windscreen, air jack and damage crews" below). Apart from that pack, no file of another game, nor anything derived from one, enters `rfvita` or `rfpc`.

**Choreography** (`crew_steps.c` `segments`). The times are the session's. The men come out of the garage at the call, 0.35 s apart each, and go from one step to the next in 0.25 s.
- **Lollipop**:
  - `Guide` on the approach (the car's point R less than 30 m from the mark, state 2);
  - `Steady` during the service;
  - `Release` to end at R;
  - `Await` 1 s, then `Departed`.
- **Wheel**: `Close` at T; `Work` from the full lift of his wheel (the jacks' windows of `sub_563220`, tyre lines applied) to its drop less 0.1 s, sped up to fit in the window (1 to 3 times) or, with the minimum stop, the window held until he is done; then `Signal` and `Done`.
- **Fuel**: `Go` and `Plug` at T, to be plugged in at the flow's start; `Fill` until the flow's end; `Unplug` before R.
- **End**: `Back` then `End`, at the earliest 0.5 s after R **and once the car has left** (see "The crew goes back once the car has left" below); a stop that ends before that (the car taken off its stall before its release or its service, the stop's state 0, a new session): every man still out goes back from where he stands, then (see "A stop that ends early" below).
- **Mirror**: a garage on the side opposite to the clips' mirrors the crew, and each wheel man takes the opposite wheel.

**Rendering.**
- The men are drawn in the opaque pass of each view, with the programs of the game's materials: they are lit like the rest of the scene.
- A shadow spot on the ground is drawn under each one (base program), like the game's simple shadows.
- The skinning is done in the vertex program. The family of programs has a flag `GfxProgDesc.skin`; the body is common (`shader_skin_body`). The palette holds 64 bones per chunk, in three rows per bone (`gfx_prog_bones`). The bones and the weights are read on 4 normalised bytes (arrays 9 and 10 of `GfxLayout`).
- vitaGL reads the palette through uniforms. Vulkan reads it by its address, in the push block (`VkPush.p2`, `docs/PORTING_PC.md` §34).
- The meshes are cut into chunks of 64 bones at most. The path through the processor stays for `~Pit Crew CPU Skinning` or when the program cannot be made.

**Cost** (line `prof pitcrew:`: instances, men, draws, triangles, bones, times of the poses and of the draws), the first open-wheel test set:
- **PC** (GPU, `crew.glb`, 6 men, 87 bones): 12 draws, 205,057 triangles. The CPU takes 0.016 ms a frame for the poses and 0.004 ms for the draws. Loading from 120 to 145 ms. The path through the processor would cost 1.97 ms a frame.
- **Vita3K** (GPU, `crew_low.glb`, 56 bones): 6 draws, 22,879 triangles. The CPU takes about 0.065 ms a frame for the poses and 0.085 ms for the draws, at 61 frames a second. Loading in 478 ms. The console's GPU is estimated at 0.75 ms a frame (33 ms per million triangles, measured on 14 November).
- **Each crew more** (the AI cars' crews, ~AI Pit Crews): the content is not loaded again; measured on 22 November 2026 (see "The stop never shorter than the crew, and the AI cars' own crews"): on the PC 0.019 ms of CPU for a crew's pose and about 90,000 triangles drawn per crew in view; on the Vita (not measured yet, ~AI Pit Crews 0) about 0.15 ms of CPU and 0.75 ms of GPU per crew in view by the figures above.

**Evidence** (19 November 2026, Brianza_JR):
- the PC's smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`), with and without a set installed, `workers=0` and `workers=2`: identical byte for byte to `log_ref_current.txt`; the simulation is neither read differently nor written;
- harness `wall` at the reference, 32 outputs of `refs.sh` identical;
- VPK without a warning;
- without a set installed: the game's `STARTBOX.GMT` crew, journal "no set";
- pictures (outside the repositories):
  - a full stop seen from afar and from close;
  - the mirror (`crewmirror`);
  - the stop/go alone;
  - the stop without a set installed;
  - three pictures under Vita3K (skin programs compiled by vitaGL, 60 frames a second).

**Test words** (`autotest.txt`, with `pittest`):
- `pitcall`: the stop is asked 8 s before the car is put on its stall, so that the crew is out;
- `pitstopgo`: likewise, with a stop/go of 10 s given first;
- `crewmirror`: the crew mirrored, whatever the garage's side.

More test words of the crew, in the sections below: `crewpics=` (pictures of the stop, in the car or at the monitor), `crewescape=`, `crewdrive=`, `crewnext=`, `nextat=`, `recreplays`, `crewlogall`, `crewground` ("A wheel on the ground stays where it lies"), `crewmove` ("Pit crews from the Mods folder"), `fuelat=`, and `pitdrive=` (a stop driven in, "A stop that does not start" in "Pits: crew, lane agent, ground outline, menu, service and drivers (the game's rule)"; with `pitstopgo`, a stop/go: "A stop that ends early").

### The crew pack in `pitcrew/` (23 November 2026)

| Set | `Name` | `Kind` | The crew | `crew.glb` (PC) | `crew_low.glb` (Vita) |
|---|---|---|---|---|---|
| `f1` | F1 MakeHuman | Open | four wheel men, a lollipop man, a fuel man with the short hose | 13.4 MB, 89 bones, 81 clips | 3.7 MB, 59 bones |
| `gt` | GT | Closed | the GT stop's 16 men (made by `tools/pitcrew/`, "The GT set's windscreen, air jack and damage crews"): a board man, a fuel man, a windscreen man, an air-jack man, a gun man and a carrier a side, the damage crews of both ends, a corner man a side | 14.3 MB, 89 bones (30 of the fingers), 181 clips | 6.4 MB, 59 bones |
| `stock` | Stock car MakeHuman | Stock | four wheel men, a chief with a pit board, a fuel man with the long hose | 13.7 MB, 93 bones, 86 clips | 3.9 MB, 63 bones |

Each set's folder holds its `crew.ini`, its two models (the mechanic 10,394 triangles in `crew.glb`, 3,012 in
`crew_low.glb`, his maps and the props' inside them) and its `CREDITS.txt`; 52.2 MB in all. The work files of the
models (the maps' paint, shade and UV templates) are not shipped: `crew.c` reads only the `.glb` files.

- **PC**: the build copies the whole pack to `dist/rfpc/pitcrew` (`platforms/pc/CMakeLists.txt`, after the link), the
  default `PitCrewDir`.
- **Vita**: the VPK carries each set's `crew.ini`, `crew_low.glb` and `CREDITS.txt` and the pack's `LICENSE.md` in
  `app0:pitcrew` (`platforms/vita/CMakeLists.txt`: 11.4 MB, 6.6 MB compressed, the VPK from 3.2 to 9.8 MB), where
  `plat_pit_crew_dir` looks when
  `ux0:data/rfvita/pitcrew` is not there. The full models stay out of the VPK: on the Vita, `~Pit Crew Low Model` 0
  needs the sets copied whole into `ux0:data/rfvita/pitcrew` (a set whose model cannot be read is left out, journal
  `pitcrew: set ...: ... cannot be read`).
- A player's own sets go into `ux0:data/rfvita/pitcrew` on the Vita (that folder then replaces the VPK's pack), or into
  the folder `PitCrewDir` names on the PC.
- The checks of 22 November 2026 ("The stop never shorter than the crew, and the AI cars' own crews", "The stock-car set
  and the stock cars") were made with the three sets of that day; the earlier figures (the cost of 19 November above, the props'
  and wheels' checks below) with earlier test sets, the same clips on another crew's meshes.

`tools/make_public_release.py` allows this folder, and only it, to hold models: `.glb` files (binary glTF 2.0, their JSON
checked as text) and `crew.ini` files, with `packs/pitcrew/LICENSE.md` present; anything else in it, or any model elsewhere,
blocks.

### One crew set for every car (11 December 2026)

The author's decision of 11 December 2026: until the generator of `tools/pitcrew/` makes an open-wheel and a stock-car
set of their own, the pack holds the `gt` set alone, and it serves every car. The `f1` and `stock` sets of the table
above are out of `packs/pitcrew/`, so out of the PC's `pitcrew` folder and the VPK. Nothing in the code changed: the
rule of the sets' choice already gives a car whose kind has no set the first set by name (`crew_load.c` `find_set`,
`crew_mods.c` `set_for`), so an open-wheeler and a stock car take `gt`, its 16 men and its order (`TyresAfterFuel`: the tyres once the
nozzle is out, with `~Pit Crew Sets The Minimum Stop`). A player's own set of a kind (`PitCrewDir`) is still taken for
that kind first. An update from 0.8.0 removes the two sets' files from the player's copy: they are in the copy's
`install.files` and not in the new version (`install.c` `unpack`).

### Pit crews from the Mods folder (16 December 2026)

The author's wish of 16 December 2026: a crew set is installed as a mod is, in the game's `Mods` folder, and it takes
the place of the port's own set of its kind; the men it does not have are lent by the port's set. For players and
modders: `docs/MODS.md`, "Pit crews". Without a set there, nothing changes: the same sets, the same pictures, the same
race.

**Where** (`game/modfs_rooms.c`, the shelves; `modfs.h` `modfs_pit_crew`). `Mods/PitCrew/GT`, `Mods/PitCrew/F1` and
`Mods/PitCrew/NASCAR`: the crews of the closed cars, the open-wheelers and the stock cars. In a kind folder a set is a
folder holding a `crew.ini` at any depth (the shallowest one's folder is the set's), or a zip that holds one (mounted,
its set's files alone, under `Mods/PitCrew/<kind>/<its name>/`, as a showroom's under `Mods/Showrooms`: never under the
game's folders, so never a mod), or the kind folder itself holding a `crew.ini` (`Mods/PitCrew/GT/crew.ini`). A folder
is read in place, offline or online (it is a crew, not a mod: `~Mod Folders` does not apply). One set a kind: the kind
folder's own, else the first by name (Windows' order); the journal lists every pack found (a folder: `mods: PitCrew/GT/<name>/: a pit crew,
read in place: its crew.ini in ...`; a zip: `mods: PitCrew/GT/<name>.zip: a pit crew: its crew.ini in <its folder in
the zip>, read as ...`). `PitCrew` is one of Open-rFactor's own folders: never a mod, never sent online, never
listed or sorted by the launcher (`modfs_folders.c` `own_folder`, `orf_modview.c` `mv_own_folder`); the launcher and
`rfpc` make the four folders in an Open-rFactor copy (`app.c` `showrooms_make`, `main.c` `pit_crew_folders_make`), never
in the player's own installation.

**Loaded** at the track's load after the pack's sets (`crew_load.c` `crew_load`, `crew_mods.c` `crew_mods_load`), each
by the same reader (`set_load`), into the same table (`SETS_MAX` 8: the pack's four and the three kinds). A set without
a `[Set] Kind` takes its folder's (GT `Closed`, F1 `Open`, NASCAR `Stock`). A set that fails (no `crew.ini`, no
`Model`, a model that cannot be read) is said and left out; its kind keeps the pack's set:
`pitcrew: Mods/PitCrew/GT/<name>: not loaded (above): the port's own crew serves its cars`. Nothing stops.

**Which set a car takes** (`crew_mods.c` `set_for`): the set of `Mods/PitCrew` of its kind; else the pack's set it
would take without the mods ("One crew set for every car" above), and in its place the set of `Mods/PitCrew` of that
set's kind if there is one. The pack's `gt` set serves every car, so a set in `Mods/PitCrew/GT` serves every car too,
until a set of `F1` or `NASCAR` is there for its own cars. A stock car without a set of its kind takes the closed
cars', as before.

**The men it lacks: `[Set] Complete=`** (format 1, read for a set of `Mods/PitCrew` only; `crew_mods.c`
`crew_complete_line`, `crew_complete_roles`). Comma-separated words, without case:
- `Missing`: each family of men the set has none of is lent by the port's set of its kind (the pack's set the car would
  take without the mods);
- a family: `Wheels` (the wheel men, gun men and carriers; `Wheel`, `Gun` and `Carrier` name it too), `Lollipop`,
  `Fuel`, `Screen` (the windscreen man), `Jack` (the air jack's man), `Body` (the damage crews), `Corner` (the corner
  men): the port's men of that family, the set's own men of it left out (`Complete=Missing,Fuel`: the port's fuel man
  with his trolley in place of the set's);
- `None`, `0`, or no key: the set alone. An unknown word is said and skipped; a set of the pack with the key is said and
  read without it.

The lent men are a second crew of the same car, its **mate** (`crew_internal.h` `Inst.mate`; `crew.c` `crew_set`): an
instance of the port's set made at the first call that needs it, fed the same view as the car's own, showing only the
lent roles (`Inst.roles_on`, `crew_steps.c` `man_in_stop`). Its men play their own set's clips at their own anchors, in
the same stop; they are drawn with the others, they wear the team's colours (`crew_colours.c`), their carried wheels and
pieces are the car's (`crew_early_end.c` `crew_wheel_carry`, `crew_jobs.c`), and the two crews of one car are one car's
for the checks (`crew_bodies.c`, `crew_feet.c`: `inst_car`): neither crew yields to its own car as to another's.
The mate knows its car by its car's own instance (`Inst.owner`), kept from one frame to the next: every crew instance
is therefore a block of its own, made when its slot is fed the first time and never moved until the track's crews go
(`crew.c` `inst_of`, `crew_load.c` `free_insts`); only the table of the slots grows as AI cars with higher slots make
their first stops. Until 17 December 2026 the instances lay side by side in that table, which moved as it grew: the
mate's car was then read from the freed block, and the author's game stopped at his second stop with a completed set,
after AI cars of higher slots had stopped (the journal's line of the mate read the set's name at that place: the set's
name is now read through `crew_mods.c` `crew_lent_to`, which checks the set's number as `crew_lent_shift` does). The
test word `crewmove` (port tool) moves the table to a new block at each growth, fills the old one and keeps it until
the track's crews go, so that a pointer kept into it reads the filling, never a block the heap has given again
("Checked" below).

**Where the lent men stand: `[Set] LentPlace=`** (format 1, read for a set of `Mods/PitCrew` only; `crew_mods.c`
`crew_lent_place_line`, `crew_lent_shift`; `crew_frame.c` `anchor_delta`). `LentPlace=<family>,<along>,<out>`, a line
per family (the families' names as in `Complete=`): the lent men of that family stand `<along>` m from the port's
set's place along the car (towards its front) and `<out>` m out from it on their side (the side of their clips'
place), their anchor's place on the real car moved by that much in every step (their walks out and home with it).
Their own reach is the port's as before: the windscreen man's cloth and free hand are laid on the real glass from
there as far as his arms and his lean take them (`crew_jobs.c` `glass_reach`). A set's own man of a family it does not
borrow, a family the pack does not lend it, and a set of the pack are not moved (the journal says it). The author's
case (16 December 2026): a set whose far wheel man knelt at the front wheel through the fuel, where the port's
windscreen man stands to clean the glass; the author kept the windscreen man and had that set's far wheel man do his
rear wheel first, so that set needs no `LentPlace=` (the key tried on it: "Checked" below).

**Places in a repair: `[Set] RepairPlace=`** (format 1, any set; `crew_mods.c` `crew_repair_place_line`,
`crew_repair_places`, `crew_repair_shift`, `crew_repair_wheel`; `crew_frame.c` `anchor_delta`, `ground_keep`). A stop
that repairs the car (`JobStop.level` > 0, `jobs_view`: `CrewView.repair_level`, the pit menu's DAMAGE line or the AI's
stop's repair, known from the request and kept from the service's start) brings the pack's damage crews to the car's
ends and its corner men to the front wheel arches for the repair's length (minutes, "The GT set's windscreen, air jack
and damage crews"), where a set made for the tyres and the fuel may have a man wait or lay its new wheels down.
`RepairPlace=<who>,<along>,<out>`, a line per man or wheel (20 lines at most; a later line for the same one replaces
it), is read in those stops only: the others are as without it.
- `<who>` a man of the set, by the `Name` of his `[Role]` (once `Complete=` has left out the men it names; the pack's
  lent men are placed by `LentPlace=`): his anchor's place on the real car moved `<along>` m along the car (towards its
  front) and `<out>` m out from it on his side (his anchor's side in the set's frame; at its middle, `Front`, `Rear`,
  `Middle`, the car's left, +X), in every step of the stop as `LentPlace=` moves a lent man: his walks out and home with
  it (`home_weight`), his turn before a garage's front from there (`front_turns`), his props in his hands. His hands
  reach for the real car as before, as far as his arms go, and his box keeps him in as any man (`keep_in_box`: never
  towards the fast lane past his clips' own place, so that `<out>` towards the lane side is taken off where the lane
  is known).
- `<who>` a new wheel, as `Carry=` names it (`nFL`, `nFR`, `nRL`, `nRR`, the set's wheels): each time it lands in that
  stop (`ground_keep`: where the span that left it put it, kept in the world until a hand takes it again) its place
  is moved `<along>` m along the car and `<out>` m out on its hub's side, in the crew's frame at that moment (the
  stall's before the service, `base_frame`); it slides there from where it was let go over `BLEND_MAX`, and the hand
  that takes it again takes it from there (its blend from where it lies to his hands over `BLEND`, as after the car
  came down off its jack): his hands go where the clips laid it, so a wheel moved more than about half a metre is seen
  to jump into them (the test below: 1.7 m, his hands on the bare ground, the wheel in them 0.25 s later; 0.45 m, his
  hands on its tyre's edge). An old wheel is not moved.
An unknown name, a line that is not `<who>,<along>,<out>` or a move over 10 m (`REPAIR_PLACE_MAX_M`) is said in the
journal and skipped. The journal says each line at the load (`pitcrew: set <Name>: RepairPlace=board: in a stop that
repairs the car, 0.90 m along the car (towards its front), 0.00 m out from it`) and, at a repair's service start, the
places it takes (`pitcrew: crew 0: a stop that repairs the car: RepairPlace= read for board, nFR, nRR`).

**A wheel man out at his turn in a repair: `[Role] RepairOutAtTurn=1`** (a gun man or a carrier, any set; `crew_steps.c`
`at_turn`, `side_out`, `crew_out_turn`). In a stop that repairs the car only, he waits in the garage and comes out at
his turn, as `OutAtTurn=1` has the pack's GT wheel men do in every stop ("The wheel men out at their turn, and the men
out of the moving cars' ways" below): he leaves so that his way out and his Close are over as his side's first wheel
goes up (`out_at_turn`), never before the car stands (until then he is in the garage, `turn_segments`); a carrier with
an `OutAfter` that long after his gun man. When his turn comes after the car stands (a stop whose fuel goes first,
`TyresAfterFuel`), his work's times do not change: they begin at his wheel's lift either way (`side_times`). A lift
sooner than his way out and his Close take from the car's standing has his work begin that much later, and the minimum
stop holds the jacks up for it (`crew_min_stop`, the repair known by `CrewStop.repair_t`), as it does for the pack's men
out at their turn: the stop is longer only when its repair is shorter than the wheels' work then. It is for a man whose
way out at the crew's call, or a new wheel he lays down on it, comes where the corner men kneel for the repair's first
minute: his way out then meets the men at work around the car at that time (the fuel man at the filler until the fuel is
in, the rear damage crew at the tail for the whole repair, the corner men leaving the front wheels), so it suits the man
whose way meets fewest of them. The journal says him in the garage at the service's start (`pitcrew: crew 0 places:
gun_far in the garage at the stop, out at his turn 50.5 s after it, at his place 64.3 s after it`).

The case (17 December 2026): a converted set whose lollipop man waits in front of the car's nose, where the pack's front
damage men cross and work, whose near wheel man lays his new wheels down beside the wheel arches before the car stops,
where the near corner man walks back and the fuel man comes to the filler, and whose far wheel man, crossing behind the
car before it comes, lays his new front wheel where the far corner man kneels for a minute (the car stopped 0.35 m off
its mark in the test, towards the lane side: the wheels laid in the stall's frame, the men working on the car's). In a
repair only: `RepairPlace=board,-0.30,-2.30` (the garage's side of the car's front, where the pack's own lollipop man
stands then; towards the lane, `<out>` was taken off by the box, and straight ahead his board met a car standing in the
next stall), `RepairPlace=nFR,0.35,0` and `RepairPlace=nRR,0.35,0`, and `RepairOutAtTurn=1` for the far wheel man: the
new front left wheel moved 0.45 m left the corner man's foot in it (3,473 frames), moved 1.70 m it jumped into the hands
that took it again; both wheel men at their turn, the near one's way out crossed the fuel man at the filler and the near
corner man ("Checked" below).

**A stop's length: the pack's set's, unless the set asks for its own (`[Set] StopLength=Gestures`).** Without the key
`~Pit Crew Sets The Minimum Stop` reads only the pack's set of the car's kind (`crew_mods.c` `crew_min_stop_set`,
`crew_steps.c` `crew_min_stop`): the same race with or without a mod set. The pack's men (a mate's) keep their set's
pace; the mod set's men play their clips fitted into the stop's windows (as with the choice off: sped up to fit, 1 to
3 times), so a set whose gestures are longer than the port's is quickened, never waited for.

The author's decision of 17 December 2026 (a set's gestures at their real speed, the stop as long as they take: "Vraie
vitesse, arrêt plus long", knowing it lengthens the stops and changes the races): a set of `Mods/PitCrew` with
`[Set] StopLength=Gestures` (format 1; any other value, or the key in a set of the pack, is the rule above; the pack's
is said in the journal) makes the stop's length itself, as the pack's sets do (online: below). `crew_min_stop_set` gives the
set the car takes then, and `crew_min_stop` reads it in two parts (`StopPart`): the set's own men at its pace
(`set_pace`: its `[Set] Pace=`, 1 the clips' own speed) and the pack's men lent to it (`crew_stop_mate`: its mate's set
and `Complete=`'s roles) at their own set's pace and side, each family's times by the same rules as before (the fuel
man's plug and unplug, the air-jack man's lance and the corner men before the jacks' law, the wheels' work at the set's
`TyresAfterFuel`, the damage crews, the lollipop man's release). Both instances of the car are then paced (`crew.c`
`crew_call`: `Inst.paced`): every gesture at its set's pace, the jacks held up and the release waited for. The player's
stop and the AI's (with `~AI Pit Crews`) by the same rule, as for the pack's sets.

Online too (the author, 17 December 2026: "non en ligne aussi on garde les durées de l'anim"), with a floor. Each
machine serves its own cars' stops (a client its car, the server its player's and its AI cars') and sends their times
to the others (`net_cars.c` `stops_frame`, protocol 15's `NET_EV_STOP`: the call, the approach, the service's start
and release, each wheel's jacks, the fuel's flow), whose crews of that remote car follow them; nobody else computes
that stop, and the server does not judge stops (its re-simulation of a client leaves the pits out: `netreplay.h`). So
the length a set makes travels as the release it already sends: the protocol and its parsers are unchanged. The floor
(`crew_min_stop`, `net_active`): online a stop made from a set of `Mods/PitCrew` is made from the pack's set too
(`crew_pack_set`), on the service's same times, and the later release kept, the whole result of that set (its jacks,
its flow, its release; the journal's set `GT: the online floor`): a set's own speed is its player's cost, never a gain
over the others (the pack is the same in every copy of a version), and a player cannot shorten another's stop (only
the car's own machine makes it). A remote car's crew of a set of `Mods/PitCrew` is fitted into the times it receives
(`crew.c` `crew_call`: not paced for `ai_remote`'s cars): at the clips' own speed when that machine made them from the
same set, quicker (1 to 3 times) in shorter ones, waiting in longer ones; the pack's men (a mate's) keep their pace, as
their own needs are the same on both machines. A machine without a set of `Mods/PitCrew` shows such a stop with the
pack's crew, paced as before (its stops are never shorter than the pack's would be: the floor). The cost: two players
with different sets stop for different times (each his set's); imposing one set's stops on everyone (the server's)
would mean sending its whole timing model (each man's steps, their clips' lengths and moments, its sides, its lollipop
man's release, a damage crew's rounds) in a new message: not done. The author's answer (17 December 2026): the set
will be served by his own server and fetched by the launcher at its update, so that every player has the same one (a
later piece of work); `[Set] Version=` says in each player's journal which set and release he has. Since 17 December
2026 a server refuses a player whose packs are not its own ("The crew switched off, a server's forcing and the same
pack online" below), so that two players of a session have the same sets.

**The journal** at the track's load: `pitcrew: set <Name>: Complete=: the pack's men of its kind complete it: Fuel,
Screen (0 of its own men left out: none)`, then `pitcrew: Mods/PitCrew/GT/<name>: set <Name> for the closed wheels, in
place of the pack's GT; completed by the pack's men: Fuel, Screen (2 men)`, and the sets' line; at each call a crew's
line names its set (`set <Name>`), and the mate's `set GT: the men it lends to <Name>`. With `LentPlace=`: `pitcrew: set
<Name>: LentPlace=Screen: the pack's men of that family -0.40 m along the car (towards its front), 0.00 m out from it`
(or why it is not read). With `StopLength=Gestures`: `pitcrew: Mods/PitCrew/GT/<name>: StopLength=Gestures: its stops as
long as its men's gestures (with ~Pit Crew Sets The Minimum Stop); online never shorter than the pack's GT makes them`
at the load; at each call of a car's crew `pitcrew: crew 0: set <Name>: StopLength=Gestures read: the stop as long as
its men's gestures and its lent men's` (`online: ..., never shorter than the pack's set's`; a remote car's: `the stop
its machine made, its men's gestures fitted into it`); and the stop's line names the set its length was made from:
`pitobj: t=... the crew's minimum stop (set <Name>, GT's men lent, its gestures at 1.00x)` (`aicrew: ... ai3: ...` for
an AI car's; `set GT: the online floor` when the pack's set made it longer online).

**Checked** (16 December 2026; PC, a test copy whose `Mods` holds only GTPC and the test sets, sound at 2 %, the autotest
words `race drive log track=Brianza_JR nopad steps=1 rfm=VLM_PTC.rfm veh=LM1983_JollyClub63.veh opponents=9
pitdrive=60,0,0 fuelat=1,5 crewlogall crewlift camfix=3 camfixnow` with eight `crewpics=` of the stall from above,
`~Dynamic Sky` 0):
- without a set in `Mods/PitCrew`: `main` and the branch give the same crew journal (its 919 `pitcrew:` lines alike but
  their times in milliseconds) and the same pictures: what differs between them is the light of two launches (no pixel
  of the difference less its 31-pixel blur above 24 levels, as between two launches of `main`); the smoke's `sim` lines
  identical to `main`'s, dry and in the rain, `workers=0` and `workers=2` alike;
- a set as a folder and the same set as a zip (its `crew.ini` two folders down): each replaces the pack's `GT` on the
  closed car, `Complete=Missing` lends the fuel man (with his trolley), the windscreen, air-jack and damage crews and
  the corner men, drawn with the set's own board man and wheel men;
- a set without `Model`: said, the pack's crew drawn; a set with its own fuel man and `Complete=Missing,fuel,Bogus`: its
  fuel man left out for the pack's, `Bogus` said and skipped; a set without `Complete=`: its five men alone;
- `tools/filefuzz` (its new target, a crew set's `crew.ini` read by `crew_load.c` and `crew_mods.c`) 60 s without a
  fault.

**Checked** (17 December 2026; the same copy and words, `~AI Pit Crews` on; a converted set of `Mods/PitCrew/GT` with
`StopLength=Gestures`, `Version=10` and its men's clips at their own speed; each man's pace from his steps in the
journal; a stop's length from the service's start to the release):
- without a set: the crew journals of `main` (4a0f9d35) and of the branch alike, the full stop's 919 lines and the
  tyres alone's 374, but their times in milliseconds and the load's count of each wheel man's spans (the `Unused=`
  lines now read: the GT set's gun men 5 instead of 4, its tyre men 7 instead of 5); the smoke's `sim` lines identical
  to `main`'s, `workers=0` and `workers=2` alike;
- the player's stops, the pack's set then the converted set: fuel and four tyres 77.22 s then 84.91 s, four tyres
  19.31 then 22.03, fuel alone 67.47 then 68.01 (no jack), a repair 813.44 both (the repair's own time is the
  longest); the AI's (nine cars): four tyres 19.31 then 22.03 (one car 23.43), fuel and four tyres 19.3 to 19.9 then
  25.6 to 27.6, the player's car under the AI 77.60 then 85.29, the longest fuel 80.14 both; every man of the set and
  every lent man at 1.00x in every stop, the set's wheel men's step between their two wheels included (before: those
  men fitted into the pack's windows, up to 1.9x);
- the same set with `Pace=3` (a copy): its men at 3.00x, the full stop 72.00 s offline, shorter than the pack's 77.22
  (no floor offline);
- a fuel-only stop whose four tyres leave the pit menu after the call, the set's wheel men already out with their new
  wheels: no jack; each new wheel carried out, put down by the car and left there through the stop (68.01 s), where
  before the `Unused=` fix and the rule of a man who goes out all the same it vanished from his hands as its tyre
  left the menu (his hands 45 m from it); the pack's men, who wait in their garage, still lose theirs there;
- online, two copies on one machine (`OWChallenge06.rfm`, the server and a client, each player's car driven by the AI,
  `mppit=60`):
  - the same set on both: each car's stop made by its own machine, 25.79 s (the pack's set's 19.31), the other's
    crew of it on the same times to the hundredth (service start, jacks, flow, release), every man at 1.00x;
  - the set on the server only: its stop 25.79 s, the client's 19.31 (the pack's); the server's crew of the client's
    car quickened to fit (its wheel men 1.56x and 1.75x), the client's pack crew of the server's car at 1.00x, waiting;
  - the `Pace=3` copy on the server, the set on the client: the server's stop made 19.31 s by the floor (`set GT: the
    online floor`, its men at 3.00x waiting for the pack's times), the client's crew of it quickened (1.56x, 1.74x);
    the client's stop 25.79 s, the server's crew of it at 1.00x;
  - the journal's `set <Name>, version 10` and, for the copy, `set <Name> Fast, version 10-fast-test` on each machine;
- `LentPlace=Screen` on copies of an earlier conversion (its far wheel man kneeling at the front wheel through the
  fuel): said at the load; the windscreen man's cloth on the glass in 1,876, 1,823 and 58 of his 3,816 frames by the
  car at -0.65 m, -0.65 m and 0.20 m out, -0.90 m (1,280 without the key); the set converted since (the rear wheel
  first) needs none: its men and the lent men into each other in the full stop: none;
- the VPK without a warning; `tools/check_build.py`; `tools/filefuzz` 60 s without a fault.

**Checked** (17 December 2026, `[Set] RepairPlace=` and `[Role] RepairOutAtTurn=`; the same copy and words; a converted
set of `Mods/PitCrew/GT` with `StopLength=Gestures`, `RepairPlace=board,-0.30,-2.30`, `RepairPlace=nFR,0.35,0`,
`RepairPlace=nRR,0.35,0` and `RepairOutAtTurn=1` on its far wheel man; the repair with the car's nose and rear wing
knocked off, the pack's own repair test):
- without a set: the crew journals of `main` (b6f98f08's crew code) and of the branch alike in the full stop (919
  lines), the tyres alone (374) and the repair (8,390), but their times in milliseconds and microseconds; the smoke's
  `sim` lines identical to `main`'s, `workers=0` and `workers=2` alike;
- the set's three other stops as before the keys: fuel and four tyres 84.91 s, fuel alone 68.01, four tyres 22.03 (from
  its zip), every man at 1.00x, the men's steps and the journal's lines of the bodies and of the car's ways unchanged
  line for line;
- the player's repair: 813.44 s, the jacks 99.42 to 115.82 s, both as before, every man at 1.00x; the journal says the
  three places at the service's start; the lollipop man at the front's garage side, clear of the front damage men and of
  the corner men; the far wheel man in the garage at the stop, out 50.5 s after it, his new front left wheel laid down
  2.1 s after the far corner man's work there ends (before: the corner man's foot 201 mm into it for 3,473 frames, 58
  s); the near new wheels off the near corner man's foot (185 mm, 26 frames before) and the fuel man's shin (151 mm, 33
  frames); left: the far wheel man and the new rear left wheel he carries behind the car through the rear damage crew at
  work (45 to 95 mm, 26 to 28 frames each, three pairs); in the garage, 16 s before the car stops, the near wheel man's
  way out past the far one waiting there with his wheels (their hands, wheels and guns 25 to 222 mm, 4 to 35 frames,
  four pairs) and the lent fuel man's hand by his front wheel (64 mm, 10 frames); the near wheel man's arm and the near
  corner man's at the service's start (116 mm, 10 frames, as before); the new wheels as their men take them (1 frame
  each; the old rear right 7);
- the player's car under the AI (`aipit`, damaged as above), nine AI cars with the set's crews, before the keys then
  with them: every stop as long (the player's car's repair 810.41 s, its jacks alike; the AI's repairs 91.55, 93.08,
  76.55 and 72.63 s; their tyres and fuel 22.03 to 27.56 s), every man at 1.00x; the four AI repairs, whose jacks lift
  2.7 to 7.8 s after the car stands, held their jacks 11.86 s longer (6.76 s with 2.7 s of fuel) for the far wheel man
  out at his turn;
- the PC and the VPK without a warning; `tools/check_build.py`; `tools/filefuzz` 60 s without a fault (its crew set with
  both keys); `tools/code_quality.py --check`; `tools/doc_refs.py`.

**Checked** (17 December 2026, the instances that never move; PC, a test root outside the repository whose
`Mods/PitCrew/GT` holds a copy of the author's set completed by the pack's men (`Complete=`), sound at 2 %; `race drive
log nopad steps=1 track=Brianza_JR rfm=OWChallenge06.rfm crewlogall opponents=5 laps=30
cmd=Toggle_AI_Control@5,Toggle_AI_Control@330,Toggle_AI_Control@336 fuelat=2,3,335 aifuelat=200,3`, 60,000 frames): the
player's car under the AI stops at 82 s (its crew and its mate called), the five AI cars at 258 to 260 s (the table
grown from 1 slot to 6), the player's car again at 374 s:
- before (`main`'s crews with the two test words): no fault, but at the second stop the mate's line says "the men it
  lends to GT" (its car read from the freed table) and its checks take its own car for another crew's ("into another
  crew's car" 1,613 frames, 422 mm at the deepest, and "the neighbours' cars coming in" with it); with `crewmove` and the
  old table kept filled, the access violation of the author's log, at the same place of ucrtbase.dll, at the second
  stop's call (the address read: the name of `g_crew_sets` at the filled set number);
- after, with and without `crewmove`: no fault, the men it lends to another set at both stops, "into another crew's car:
  none"; the crews' journals alike with and without `crewmove` but their times, and alike before but for those lines;
  the stops' service and release times (`pitobj`) identical before and after;
- the smoke's `sim` lines identical to `main`'s and to the reference, `workers=0` and `workers=2` alike; the PC and the
  VPK without a warning; `tools/check_build.py`; `tools/code_quality.py --check`; `tools/doc_refs.py`;
  `tools/site_stats.py --check`.

### The crew switched off, a server's forcing and the same pack online (17 December 2026)

The author's decision of 17 December 2026 (the stops are not the players' choice: a player may take the animated crew
away, which only takes its picture away, every player has the same crew pack, and a server may show the crews to
everyone). Three parts:

**The launcher's switch, the picture only** (`~Animated Pit Crew`, shown since this day on the Graphics page, group
"Pit crew", "Animated pit crew", ticked by default: ticked writes 2, the whole crew; unticked 0). Unticked: no animated
crew is drawn, neither the player's car's nor the AI cars' nor the men a set borrows; the game's still crew
(`STARTBOX.GMT`) is drawn in its place, as in rFactor. Every stop lasts as long: the sets are loaded at the track's load
whatever the value (`crew_load.c` `crew_load`), and a stop's length is made from the whole crew whatever is drawn
(`crew_steps.c` `crew_min_stop`, `min_stop_from`: `CREW_STOP_LEVEL`, the value 2's roles). Before, the value 0 left the
sets unloaded and the stops the game's, and 1 counted only the light crew's gestures (the lollipop man's): a player who
chose either stopped for less time than the others. The value now reaches only the picture: `crew.h`
`crew_drawn_level` (the value, 2 in a session whose server forces the crews) and `crew_drawn` (a set loaded and drawn),
read by the men's poses (`crew.c` `inst_set`), the capture (`race_capture.c` `capture_crew`, `capture_ai_crews`,
`crew_wheels`, `capture_crew_pieces`, the team colours of `crew_kinds_journal`) and the drawing (`track_draw.c`,
`track_sun.c`); the stops (`race_pits.c` `pit_min_stop`, `crew_stop_hook`; `crew_car_ends`) read `crew_active`, a set
loaded. Unticked, the sets still cost their memory and their load. The journal's lines of the load and of the stops
are the same (each set's line says the value: `~Animated Pit Crew 0`); with the value 0 no crew is called, so no
`pitcrew: crew N` line.

**A server's forcing** (`~MP Force Pit Crews`, port.h; 0 by default on both machines; hidden in the launcher: the host
ticks "Animated pit crews for every driver" on the creation page, `main_mp.c` `mpcreate_crews_box`, a dedicated server
"Animated pit crews shown to every driver" on the launcher's Dedicated page). Ticked, every machine of its sessions
draws the whole animated crew (2), whatever its player's value: the server says it in its information (protocol 27,
`NetServerInfo.crews_forced`; `docs/MULTIPLAYER.md`, "The pit crews online"), the client takes it with the session
(`net_crews.c` `crews_session`: `net: the session's pit crews: shown on every machine (the server's ~MP Force Pit
Crews)`, and in the chat box `Pit crews: shown by the server`), the host from its own choice at its opening
(`crews_host_start`), and a client that takes the server over keeps the session's. Nothing of the stops changes.

**The same pack online.** A crew pack of `Mods/PitCrew` ("Pit crews from the Mods folder" above: one per kind, `GT`,
`F1`, `NASCAR`) makes the stops of the cars of its kind when it asks for it (`StopLength=Gestures`), and its men's
gestures are its own: two players with different packs stop for different times. The author's rule: the pack is on
every player's machine (the launcher fetches it at its update) and a server refuses a player whose packs are not its
own, as it refuses another version. Each kind's pack is named by its name (its file's or folder's), its set's
`[Set] Version=` and its print (`crew.h` `crew_pack_id`, `modfs.h` `modfs_pit_crew_print`): SHA-256 of an archive's
bytes (the file the launcher fetches and checks); of a folder's files under its base (the folder of its `crew.ini`;
names starting with a dot left out), by their names relative to it in byte order, each its name, a zero byte, its bytes
and their count in 8 bytes, least significant first. The server reads its own at its opening, a client its own at its
join's start (`net_crews.c`, said in the journal: `net: this machine's crew packs: GT <name> version <v> (<print's
first 8 bytes>), F1 none, NASCAR none`). The server names its packs in its information (`NetServerInfo.crew`), the
client gives its three prints in its JOIN (`NetJoin.crew`), and the server compares them print by print (no pack on
both sides is the same): another one is refused with `NET_REFUSE_CREW`, "The server has another pit crew pack: update
Open-rFactor." (the client's failure page, in its language: `porttext.c`), and the server's journal names the kind and
both prints (`net: <address>'s GT crew pack (<print>) is not this server's (<print> <name> version <v>)`). The print,
not the name or the version: the same bytes are the same gestures, where one name may be two packs. At the JOIN, as the
platforms' refusal, once the client has answered the cookie: the HELLO keeps the version's check. Offline nothing
changes: a pack serves as before, and without one the port's own (`packs/pitcrew`) serves. The port's own pack is not
compared: it is the version's (every copy of a release has it).

**Checked** (17 December 2026; the logs and pictures outside the repository; a test copy of a crew pack of
`Mods/PitCrew/GT`, a zip of 4.3 MB whose set asks for its own stops, `StopLength=Gestures`, version 12):
- **Offline, the same stops** (`rfpc` without a window, Brianza_JR, `OWChallenge06.rfm`, 5 AI; words `race drive log
  nopad steps=1 simlog opponents=5 pitdrive=60,0,0 fuelat=1,5 aifuelat=1,3 crewlogall`: the player's car and the AI
  cars stop). Without a pack in `Mods/PitCrew`: main's build (`52e0ca03`) and this one at 2 and at 0 give the same
  5994 simulation lines (`f07ad46a497c`), the player's stop 22.23 s; main's and this one's journals at 2 are the same
  line for line (15,252 lines of the race, the crews and the network) but for five of the crews' fuel hoses' costs in
  microseconds; at 0, the same journal without its crews (no `pitcrew: crew N` line, 11 crews called at 2) and with
  the game's crew loaded (`STARTBOX.GMT`). With the pack: main's at 2 and this one's at 2 and 0 give the same 5994
  lines (`2496227e0fac`), the player's stop 29.92 s (the pack's gestures), the crews called 22 at 2 and none at 0.
  Main's build at 0 (before): no set loaded and another race (`e956f8cf42a7`), the stops the game's: the switch at 0
  made the stops shorter there.
- **Smoke** (`tools/smoke.py`, 0 and 2 workers): 3320 `sim` lines, `5b41c3defaf9`, as main's.
- **Online, the forcing** (the loopback, the host's `rfpc` and a client's in windows, both with the pack, 3 AI,
  practice, both players' cars driven by the AI and sent to their stall at 60 s, `mppit=60 crewlogall`): the host at
  `~MP Force Pit Crews` 1, the client's `~Animated Pit Crew` 0: the client's log "the session's pit crews: shown on
  every machine (the server's ~MP Force Pit Crews)", its crews called 12 times (the host's car, its own, the AI
  cars'), its pictures the animated men at work on the host's car (one kneeling at a wheel with his gun). The host
  at 0: "each player's choice", the client's crews called 0 times, the game's still crew by the host's car in its
  pictures. Both stops as long either way: the host's car 25.80 s, the client's 25.80 s and 25.79 s.
- **The dedicated server** (`dedicated.exe +dedicated` without a window, `~MP Force Pit Crews="1"` in its profile's
  `rfvita_options.ini`, the client at 0): the same line on both sides (no stop in that trial: the server's cars were
  not sent to their stalls).
- **The refusal**: the host with the pack, a client without one: the server's log `net: 127.0.0.1:62452's GT crew pack
  (none) is not this server's (f7b171a011cb3261 TestCrew version 12)`, the client's `net: join refused: The server has
  another pit crew pack: update Open-rFactor.` and its failure page with it. The pack's print in both logs is the
  zip's own SHA-256 (`sha256sum`).
- **The creation page** (`mpcreatetest page`, the box ticked): "Animated pit crews for every driver" under "Start when
  every driver is ready", both between the panel's title line and its first field, nothing covered.
- `tools/netfuzz` (the server's information with its packs, the JOIN with its prints) and `tools/filefuzz` (the crew
  target reads the set's `Version=` as the network names it) without a fault; the launcher's texts in their boxes in
  the 27 languages (`--check-fit`).

### The animated crew's props, carried wheels, departure and filler (22 November 2026)

Four additions to the set's format 1 (an older set without these keys behaves as before; an older `crew.c` ignores them):

- **Props shown out of the garage.** `[Role] Props=` names meshes of `Meshes` that are drawn only in the steps of
  `PropsSteps=` (default: every step but `Garage` and `End`). The role's props are built into chunks of their own
  (`Chunk.prop`), skipped when the man's current step is not one of them (`Man.props_on`). Before, a prop that no clip
  moves (a fuel rig standing in the stall's frame) stayed at the stall while its man waited in the garage, before the
  call and after the stop. The clips themselves carry no visibility (rotations and translations only; their events
  name the wheel and fuel moments), so the set says it. Since 22 November 2026 (the user's play-test: the rig went
  before the men) the props show from the man's first step of `PropsSteps` on and stay as long as he does: the rig is
  put out when the fuel man first comes out and goes with him, when he is back in the garage after his walk back (each
  man is gone then, "The crew goes back once the car has left" below) or with the crew.
- **The car's own wheels in the crew's hands.** `[Role] WheelNode=<node>` (the node the hands carry a wheel with,
  part of the skeleton the clips move even when no mesh is skinned to it), `Carry=<obj>,<clipA>@<tA>,<clipB>@<tB>` (the
  wheel object in his hands from clip A's time tA to clip B's tB, clips of his own steps; `oFL`..`oRR` the old wheels,
  `nFL`..`nRR` the new ones) and `Unused=` (the same for a new wheel whose tyre is not changed: put away, carried back;
  read as such since 17 December 2026: before, `carry_read` kept them as `Appear=` lines, so that such a wheel was
  never shown, the GT set's included; a role takes up to 16 `Carry=` and `Unused=` lines together, `CARRY_MAX`, more
  are named in the journal). `Appear=` is still read and no longer used. `WheelNode2=<node>` (16 December 2026, for the Mods folder's sets): a
  two-wheel man (`Wheel=<first>,<second>`) who carries both wheels at once, one in each hand: his second wheel's spans
  follow that node, his first wheel's his `WheelNode` (`role_wheel_node`, crew_load.c; the hub's turn, the hands held on
  a wheel and a wheel picked up from the ground go by it too). Without it nothing changes: `WheelNode` carries both.
  What the clips of `packs/pitcrew/` do with their one wheel node, step by step (read
  22 November 2026): the open-wheel set's wheel man holds the NEW wheel in his garage idle, carries it out
  (`Out`), holds it standing by his hand (`Ready`), lays it flat at its own place (`Close`, "r-drop"); the dismount
  takes the OLD wheel off the hub and lays it flat at another place (FL 0.74 m farther out); the mount takes the new
  one from its place onto the hub; the walk back (`Back`) picks the old one up and carries it into the garage. The
  closed-wheel set's gun man holds the new REAR wheel from his garage idle and lays it down in front of the front wheel; the carrier holds
  the new FRONT wheel from his garage idle, holds it standing (`Ready`, `Close`, `Steady`), mounts it, then takes the
  new rear wheel from where the gun man laid it (`Move`) and mounts it; the old wheels go down at their own places.
  The objects each frame (`objects_frame`; the stop's times, nothing carried from frame to frame but the hub frames):
  - which tyres are changed: once the service has started its jacks' windows; before it the plan
    (`CrewView.plan_mask`, race.c: the player's pit menu as the service reads it, each tyre line's compound and
    DamagedTiresOnly; the AI driving his car: the lines `ai_player_pit_plan` gives the AI's stop);
  - an old wheel (a changed tyre, the service started) stays on its hub until its first span, then follows each span's
    man by his node's motion from that span's start (it leaves the hub exactly), rests where a span leaves it, and is
    gone after a span that ends a `Back` step;
  - a new wheel follows its man's node itself from its first span's start (his garage idle: from the crew's call, in
    the stall's frame, before the car is there): in his hands during a span, resting where a span left it, on its hub
    after the last span's end (the mount's event), blended through that last span from the node to the car's wheel on
    its hub (it lands there exactly). A span whose end is in a step not timed yet (before the service) holds on. A tyre
    not changed: its new wheel by its `Unused` spans when its man works on another wheel of his, or goes out all the
    same (17 December 2026: his steps are made at the call, so a tyre taken off the pit menu after it leaves him
    walking out with that wheel; a set of the `Mods` folder whose men leave with the call, before the pit menu is
    settled: the wheel stays in his hands, is put down and taken back, where before it vanished), else not shown (the
    open-wheel set's clips have no other way for it: the man walks out empty-handed);
  - a span's end is evaluated on its own clip (`man_world`'s clip): the dismount's end and the mount's start are the
    same instant of the same step (`Work` plays unscrew, dismount, mount, screw), and the step's clip at that instant is
    the mount's: before 22 November 2026 (evening) the old wheel was laid at the new wheel's place.
  - a new wheel's own frame (`wheel_frame`): the node's frame in the world is the set's (glTF, right-handed) through
    the man's model, which turns its z (and its x for a mirrored crew) into the game's frame. Drawn with that frame
    alone, the car's tyre came out inside out on the clips' own garage side (a negative determinant: the user, 22
    November 2026, late evening, the new wheels half transparent, their back faces showing, from the call until the
    mechanic's mount span, which was blended onto the car's own wheel) and turned by the node's own turn on the other
    side (the closed-wheel set's new wheels showed their inner side at Jacksonville500). The node's turn where the clips put that
    new wheel on its hub (`Set.hub_turn`, read at the load from the span that ends there) is taken off and the car's
    axes put on as the model maps them: P x hub_turn^-1 x diag(mx, 1, -1), a proper rotation on both garage sides, the
    car's own wheel frame on the hub, the clips' motion mirrored for a mirrored crew. The old wheels were right: they
    follow the node's motion from the hub. Checked (PC, `pittest pitcall`, `crewpics=c2,c5,c8,...`, the build before
    and after): Brianza_JR (garage right) and Jacksonville500 (left), the Academy Racer (open-wheel set) and the Panoz
    (closed-wheel set), the new wheels carried out, laid down, standing by the men and mounted, each with its rim and
    lettering outwards (pictures before and after, outside the repositories).
  The car's wheel is hidden on its hub while the old one is off and the new one not on; each place is drawn as the
  wheel's tyre instance (`crew_wheel_carry`, `SpinWheels.carry`, `spin_draw_car`: only the player's car, never a
  spindle, its shadow from the hub left out), each place given its LOD (the GEN's LODIn / LODOut) and tested against
  the view at its own place, not the car's (the men carry the new wheels out while the car is still on the track).
  Nothing of the simulation is read or written. Checked (PC, `pittest pitcall`, `crewpics=c...`): Academy Racer, BMW F1
  2007 and Panoz (closed-wheel set): the new wheels in the men's hands from the call (`the new FL wheel ... in the hands of whmfl
  at` the call's time, in the garage); the Academy Racer's old FL wheel down at 2.16, -1.61 (set frame), its new one at
  1.41, -1.61 (before: both at 1.41), FR 1.81 / 1.27 m apart, RR 1.90 m; the closed-wheel set's gun men's new rear
  wheels laid in front of the front wheels and taken there by the carriers.
- **Two men a side (a GT-style set).** `Kind=Gun` and `Kind=Carrier`, `Wheel=<front>,<rear>`, `Anchor` / `Anchor2` (the front
  and the rear wheel: the man's place goes from one to the other through his `Move` step, or `Pickup`), `Partner=<the
  other>`. Their steps after `Close`: the gun man `Steady`, `Work` (unscrew, dismount), `Hold` (waiting with the old
  wheel down), `Screw`, `Signal` (only when the rear tyre is not changed), `Move`, `Hold2`, `Work2`, `Hold2`, `Screw2`,
  `Signal2`, `Done`; the carrier `Steady`, `Mount`, `After` (only the front changed), then the front changed `Move`
  (the clip that starts where he stood after the mount), the front not changed `Putaway` then `Pickup` (laying the new
  front wheel down, taking the new rear one from there: each clip starts where the last one ended), `Steady2`,
  `Mount2`, `Done`. Until 22 November 2026 (evening) the left carrier played both `Pickup` and `Move` (the man and the
  wheel jumped back to the front) and the right carrier's `Move` was the not-changed clip (from another place): the
  set's exporter now writes `Move`, `Pickup` and `Putaway` per carrier. They are timed together
  (`side_times`): each wheel's work (unscrew, dismount, mount, screw) inside its jacks' window, one to three times
  faster when it is shorter; the carrier mounts once the old wheel is off, the gun man screws once the new one is on;
  the rear after the front. A gun man without a carrier (no `Partner`: a Mods folder's set whose wheel man does
  everything at his wheels, 16 December 2026) who changes both his wheels takes one pace for the two, over the time
  from his first wheel's lift to his second one's drop less his `Move` (one to three times faster): before, his first
  wheel took its whole window at ease and his second one was squeezed into what was left.
- **The set by the car's kind.** `[Set] Kind=Open|Closed` (and `Stock` since 22 November 2026: "The stock-car set and the
  stock cars"); with `~Pit Crew Car Kind`, the set of the player's car's kind
  (`spin_car_kind`, measured when its model loads, after the track's crew) replaces the one loaded, between two stops
  (journal "pitcrew: the car is …: set … in place of …"); none of that kind: the first set. One `PitCrewDir` holds
  every kind's set, one subfolder each.
- **The crew goes back once the car has left.** `CrewView.away`: the car's point R from the stall's mark now. The men
  wait at their posts (`Done`, the lollipop man's `Await`) until R is more than 4 m from the mark after the release
  (`LEAVE_M`), then `Departed`, `Back` and `End`. Without the car's place, as before (the release). A car that is not
  driven out (the test word `pittest` without a driver) keeps its crew out until the stop's state is 0.
  A car put in its garage has left the stall too (the user, 22 November 2026: the men stayed at their posts "as if the
  car had not left"): the men go back. The AI's stop of the player's car ends with the car in its garage (state 4), and
  Escape puts the player's car there; the clips' garage idles stand on that very spot. **Each man is gone once his
  walk back is done** (his `End` reached after `Back`), with his tools and props (the gun, the lollipop, the hose, the
  fuel man's rig) and the wheel he carried back, in every case (the car parked in its garage, Escape and Drive, a human
  stop): the user's rule, 22 November 2026. During his garage idle and his walk back (`Garage`, `Back`) he is moved
  whole out of the car's box so that he never walks through a car parked there (`man_clear`: `CrewView.car_m`, the
  car as drawn, and its model's box, every part of LODIn 0 but the scene's, wheels included, `spin_body_car_box`; 0.35 m
  more for his body, `CLEAR_M`), by the side of the box nearest to him the first time he is in it (latched so that it
  does not flip as he walks), as far as he is in it, the most of that walk, and further out while he would stand within
  0.55 m of a man moved out before him (`SPACE_M`); what he carries goes with him (`man_world`). The distances 0.35 and
  0.55 m are the port's own. The game's still crew keeps its own rule: it stays at the stall ("The crew once the
  player's car is placed again in its garage (the game's rule)"). Journal `back in the garage at ...: gone` and `in
  the car's place in the garage at ...: moved out by its left`. Test words `crewescape=S` (Escape S seconds after the
  crew's release) and `crewdrive=S` (the monitor's DRIVE S seconds after that). A car put in its garage, or a stop
  ended otherwise, *before* its release: "A stop that ends early" below (26 November 2026).
- **The fuel man at the filler.** `[Set] Filler=x,y,z`: the clips' car's filler (the hose's nozzle at the plug's
  event). With `Anchor=Filler`, the fuel man's place is moved so that this point lands, along the car, on the real car's
  fuel tank, `FuelTankPos` of the HDV's `[GENERAL]` (from the middle of the rear axle, the only position of the fuel the
  game reads: the tank's mass, `spec_multicorps` §7), and across the car as `Right` (the middle of the right wheels).
  Without a `FuelTankPos` line, as `Right`. The game has no filler position and no animated fuel man; this is the
  port's own rule, read only from the player's files.

**The men on the real car** (22 November 2026, the user's play-tests with the rFactor Academy Racer; `crew_frame.c`
`anchor_delta`, `real_frame`, `race_capture.c` `crew_view_fill`). The clips were made around one car (its hubs 0.50 m high on its
jacks, its wheel, its filler 1.03 m high); every other car is reached from its own geometry, never from a value per car.
The rule (the user's): **a man is moved whole, his clips' pose kept; no arm is bent to reach** (a first version bent
the arms and leaned the body: "a bit broken"), and **nothing is placed by the car's place in the world before the
service** (that first version placed the fuel man by the car's filler in the world: as soon as the stop was asked, he
and the rig were drawn beside the car out on the track).
- **New keys** (written by the set's exporter): `[Set] Tyre=<radius>,<half width>` (the clips' wheel: the wheel node at
  its centre, its axle the node's x; the sets of `packs/pitcrew/`: 0.350, 0.157, measured on their wheel prop), `Hips=<node>`; `[Role]
  Tool=<moved node>,<tip node>` (the wheel gun), `Hose=<nozzle node>,<fixed node>` (the fuel hose). `ArmL=`, `ArmR=`,
  `Spine=` are read but no longer used. Read at the load: where each tool's tip met the clips' car (`Role.cref`: the tip
  nearest the clips' hub in the `Work` / `Screw` clips, `Work2` / `Screw2` for a two-wheel man's rear wheel; the nozzle
  nearest `Filler` in `Plug` / `Fill`) and the man's feet's room (`Role.room`: the lowest joint under `Hips` above the
  ground in every clip of his steps, sampled at 10 Hz).
- **The car's wheels** (`spin.c` `mark_corner`, `spin_wheel_shape`): each tyre instance's half width (half its x
  extent) and its nut, the outermost point of its meshes within 0.3 of its radius from its axle (the hub, the wheel nut
  or the rim's dish; none there: the tyre's face). `CrewView.tyre_r`, `tyre_hw`, `tyre_nut`.
- **Along and across** (`anchor_delta`, from the car's own measures: its physics' wheel centres from its point R, its
  model's filler point from its front wheels, `CrewView.filler_rel`; the same before and during the service, in the
  stall's frame then on the car's, as the game's crew): a man with a wheel gun is placed so that his gun's contact with
  the clips' car lands on the real nut (across at the nut, along at the real hub as the clips' at theirs); the fuel man
  so that his nozzle's contact lands on the filler point; another wheel man (a GT carrier) by his tyre's outer face.
- **Height**: the real hub's and filler's heights above the stall's ground come from the car in the world, so only
  from the service's start (`real_frame`: the car on its box, followed through the jacks, frozen at the release). The
  whole man goes down towards them only as far as his feet's room (a kneeling man's: 0.000 to 0.010 m), never up: what
  is left of the height is left (the Academy Racer's gun 0.09 to 0.11 m above its nut, its hubs 0.39 m high against
  the clips' 0.50; its nozzle 0.35 m above its filler).
- **The clips' wheel in a man's hands** is moved onto the real hub near it (within 0.45 m of the clips' hub, fading out
  at 1.0 m: `FIX_NEAR`, `FIX_FAR`), so that the car's own wheel leaves and lands on its hub; away from it the wheel is
  where the clips carry it.
- **The wheels put down lie on the track** (`race_capture.c` `capture_crew`): `crew_wheel_carry` gives each place its lift (the
  clips' wheel's lowest point above the stall's ground) and the weight of the real ground under it (1 resting, 0 at a
  hub or high in the hands); the wheel's centre goes, at that weight, to the track's height there (`track_height_draw`,
  the drawing's query) + its own extent down along its axle (radius x sin, half width x cos of its tilt) + the lift.
  Flat or standing as the clip leaves it, whatever its size.
- **The filler point** (`crew_view_fill`, ~Pit Crew Car Kind): an open-wheeler's 0.35 m behind the driver's eye at the
  chassis' side there; a closed car's over the front edge of its rear wheel (its hub less its radius along the car) at
  the body's side there (`spin_body_side_of`: the widest body above the front tyres' tops in that slice; none: the rear
  tyre's face); its height the body's top within 0.10 m inside that side (`spin_body_top_of`, a map of the body's highest
  point per slice of 0.1 m and band of 0.05 m across). In the world on both sides (`filler_w`, for its height) and on
  the car (`filler_rel`, for the man's place).
- **Journal** (port tools): `its tool meets the clips' car at ..., his feet's room ...` at the load; `crew 0 called with
  the car ... m from the stall's mark: the men's frames at most ... m from the mark (...): the men stay at the stall`
  (5 s after the call with the car more than 50 m away) and `crew 0 before the service: ...` at the service's start
  (more than 3 m: `A MAN MOVED WITH THE CAR`); each gun and nozzle at its contact (`the gun on the FL nut at ... s: ... m
  from it along the ground, ... m above it (the hub ... m high, the clips' ...; the man ... m lower, his feet's room
  ...)`); each wheel put down (`its centre ... m over the track`).
- The distances 0.45 / 1.0 m and 3 m (the journal's check) are the port's own (constants of `crew.c`), not the game's:
  the game has no animated crew.
- **Checked** (PC, Brianza_JR, sound at 2 %, the test sets exported again with the new keys):
  - the stop asked far from the pits: the player's car on the track 411.6 m away (`cmd=Toggle_AI_Control@5,
    Toggle_AI_Control@40,Pit_Request@45`): `the men's frames at most 0.64 m from the mark (fum): the men stay at the stall`
    (the version before: the fuel man and the rig drawn beside the car); the AI's own stop in a race, the car 733.6 m
    away when the crew was called: the same;
  - the human stop (`pittest pitcall`) on the Academy Racer, BMW F1 2007 (NH07), rF3, Panoz Esperante (closed-wheel set) and
    RallyWorld GTONE: every gun at its contact as far along the ground from the real nut as the clips' from theirs
    (0.000 to 0.042 m), above it by what the height leaves (Academy Racer 0.08 to 0.11 m, its hubs 0.39 m high; NH07
    0.04 to 0.08; rF3 0.07 to 0.10; Panoz 0.07 to 0.08; GTONE 0.02 to 0.05), the men lowered by their feet's room only
    (0.000 to 0.010 m), the arms as the clips pose them; nozzles 0.23 to 0.39 m above the open-wheelers' fillers, 0.03 m
    under the Panoz's;
  - the AI's stop of the player's car in a race of 60 laps (Academy Racer): the car gone from the stall at 2495.61 s,
    the men going back, `crew 0 gone` and `its props ... gone with the men` at 2499.51 s;
  - smoke workers 0 and 2 identical byte for byte to `log_ref_current.txt`; `tools/check_build.py`: 88 sources, no
    failure; the PC built without a warning; pictures of each stop (outside the repositories).
- **Cost** (`prof pitcrew:`, PC, 6 men): poses 0.033 to 0.034 ms a frame (0.032 before the first version, 0.040 to
  0.056 with its reach), draws unchanged (0.007 ms); the set loaded in 130 ms (142 ms before: the feet's room is a few
  milliseconds).

**What the game reads about the car's kind.** rFactor 1 has no key that tells an open-wheeler from a closed car: the
VEH's `Category` and `Classes` are the menu's tree and the series' names (free text), the HDV's `[LEFTFENDER]` /
`[RIGHTFENDER]` are aerodynamic elements (fender flares, `spec_aero_joueur` §7), the pit crew is one still
`STARTBOX.GMT` for every car (`Pitcrew Detail`), and the only other pit crew data are its livery slots (`pitbody`,
`pithelmet`, `lollipop`, `refueler`, `spec_modeles_voiture`).

**The car's kind and the fuel man's place: `~Pit Crew Car Kind`** (port choice, 1 on both machines). The car's own
model tells it (`spin_body.c` `car_kind_measure`, at each race load, before the meshes go to their buffers): a vertical ray
from 2 cm above each front tyre's top (the wheel's measure: its centre and radius) up 0.8 m, against the triangles of
every part but the wheels, the spindles, the scene's and the far LODs. No hit above either front tyre: an open-wheeler.
The journal gives each car (`spin: car kind (pit crew): <veh>: body over the front tyres LF … RF …, first <instance>
at <height>`). Seen on the installed cars: NH07 (BMW F1 2007) and rF311 (rF3) open; Hammer, Howston (SRGP), Panoz
Esperante, NSC06, AE86 and the twelve RallyWorld cars tried (OsellaPA20 included: a barchetta whose body covers its
wheels) closed. The model also gives the body's half width, slice by slice along the car and layer by layer above the
front tyres' tops. With `Anchor=Filler`, the fuel man's filler (the clips' nozzle at the plug's event) goes:
- on an open-wheeler: 0.35 m behind the driver's eye (`Eyepoint` of the VEH's cockpit file, the eye the cockpit view
  uses, taken from the middle of the front wheels so that the model's and the physics' frames meet), at the chassis'
  side there from 0.25 m under the eye up, and never farther out than 0.30 m from the eye's line (the driver's
  shoulder: the widest body there is the sidepods and mirrors). BMW F1 2007: 0.30 m from the centre line (the clips'
  0.76 m), 0.76 m forward of the clips' place;
- on a closed car: over the front edge of the rear wheel of his side (since 22 November 2026, "The men on the real
  car" above; before: the clips' offset from their rear hub, 0.89 m forward of the Panoz's right rear hub, too far from
  the car), at the body's side and its top there;
- the choice off, or the model not measured: on the HDV's `FuelTankPos` along the car, across as `Right`.
The distances 0.35, 0.25 and 0.30 m are the port's own (constants of `race_capture.c` `crew_view_fill`), not the game's.

**The pit's side.** The clips' source pack (those of `packs/pitcrew/`) has "left" pit stop sets that are not left-handed
copies: their clips are those of its right-hand sets byte for byte (every shared clip of its four crews compared: 200,
206, 264 and 94 clips, no difference), all with the garage on the car's right (-X); the left sets only lack some clips.
The port's mirror (`Garage`, `CrewView.garage_left`) stays the way to serve a garage on the car's left. Tracks with the garage on
the left (journal "garage on the car's left, the set mirrored"): Jacksonville500, TOBAN_LONG_REV; on the right:
Brianza_JR, Mills_Long_rev.

**Port tool** `crewpics=a,b,...` (`autotest.txt`, `main.c`): the screen written to `crew_NN.tga` a seconds after the
crew's service started (a plain number), after its release (`r` then the number), after the crew went away (`g`) or
after it was called (`c`),
on the session's clock as the crew saw it (`crew_test_clock`): the `pittest` stop starts on the wall clock, so its
moments are not known in advance. With `crewcam=role:az:dist:h[:ahead],...` picture k is seen from entry k, a view of
that man of the crew (`crew_test_view`), with `crewsolo` drawn alone (every crew's other men hidden); `crewlist=name`
adds a picture for each line of `<port dir>/name` (its moment, a space, its view: more pictures than the test words
hold, the men's sheets of "Evidence of 10 December"; a man's view, `crewsolo`, is turned round him by 25 degrees at a
time (12.5 since 11 December 2026) until its line to his chest (since 11 December 2026 its lines to his hips, chest
and head) is clear of the track's walls, of his car (but for its last 0.45 m: a man leaning against it) and of the
fuel trolley when it is drawn, its eye out of his garage or inside it within his box's ends, no deeper than him or
1 m past its front (the garages' own walls are not the track's), then the same at 0.6 and 0.4 of its distance, then
all that for his chest's line alone (his rig or a pillar before his legs: `, his chest's line only`),
`crewpic_clear_view`, `crewpic_lines_clear`, `crew_test_view_clear`: the journal's `crewpic N at ... turned
<degrees> ... at <m> m`, 999 when none is and the view asked is kept; a picture's moment may be the session's
clock's, `a` then the seconds: a crew called again, Le Mans's, has its `c` moments from its last call);
`crewslot=N` pictures the crew of the car of slot N on its own
clock (the player's, 0, by default); `crewlift` writes, every 0.1 s from 1 s before each crew's service to 1 s after
its release, the car's height at its four hubs as the crew sees them (`pitcrew: crew N lift t=<s from the service's
start> hubs' heights FL <m> FR <m> RL <m> RR <m>`, the set's frame: "The whole car lifted as one").

**Checked** (PC, `--Headless`, sound at 2 %, a copy of a test profile, the open-wheel test set installed in
`PitCrewDir`): `drive log nopad steps=1
track=Brianza_JR opponents=0 pittest pitcall` and `... cmd=Toggle_AI_Control@5 tomonitor=2470 redrive=2480`; the
journal's `pitcrew:` lines give each wheel off its hub, put down with the new one in the hands, and on its hub again,
inside each wheel's jacks' window; the car leaving 0.02 s after the release (placed in its garage) and the men going
back then; one call only through the monitor and the Drive; with `Toggle_AI_Control` the `pitobj:` and `aitoggle:`
lines identical to the branch's base (the `pittest` stop starts on the wall clock, so its times move from run to run).

### The stop never shorter than the crew, and the AI cars' own crews (22 November 2026)

The user's decisions of 21 and 22 November 2026: the game's service (its TireTime, its jacks' windows) is too short for
the crew's gestures, which were squeezed up to three times faster; from now on a stop is never shorter than the crew's
animation, only the open-wheelers' crew plays its gestures a little faster, and every car has its crew, the AI cars'
included. None of this is the game's (it has no animated crew): three named port choices, the game's service exactly
with the first one off.

**`~Pit Crew Sets The Minimum Stop`** (port choice, 1 on both machines, read at each stop; with an animated crew loaded).
The service lasts the longer of the game's own time (everything the game counts: tyres, fuel, repairs, settings, the
driver, a stop/go) and the time the crew's gestures need; a long service (heavy damage, a big refuel) keeps its full
length. Only the minimum changes:

- **What the crew needs** (`crew_steps.c` `crew_min_stop`, from the set of the car's kind, at the speed it plays its
  gestures, the whole crew's roles whatever is drawn: a stop/go's `StopGo` roles; until 17 December 2026 `~Animated Pit
  Crew` 1 counted its `Lite` ones only, "The crew switched off, a server's forcing and the same pack online"): each man
  walks out at the crew's call (`STAGGER` apart, his `Out`); a wheel man's close starts at the service's start or at his
  arrival, his work once his wheel is lifted (its window's start) and his close is done; the two men of a GT side are
  timed by `side_times` itself, the windows left open; the fuel man is plugged (`Go`, `Plug`) before the flow and
  unplugged after it; the lollipop man waves the car in from its approach and lifts the lollipop (`Release`) once every
  wheel's work and the unplugging are done.
- **What the service then does**: each wheel the game's law lifts is held up, at its full lift, from the law's drop
  until its man's work is done + 0.1 s (`race_pits.c` `pit_jacks`, `ai.c` jack step: the steps end the work 0.1 s before the
  drop); the fuel's flow starts once the nozzle is in (its length kept); the release comes once the work is done. Every
  gesture then plays at the set's pace (`Inst.paced`), never squeezed: the steps take the extended windows.
- **The tyres after the fuel** (a set's `TyresAfterFuel=1`: the GT set's since 8 December 2026, the user's choice from a
  real GT stop at Le Mans, where the car is fuelled on its wheels and lifted for its tyres only once the nozzle is out):
  the jacks' law itself starts once the fuel man's nozzle is out (`crew_steps.c` `min_stop_lift_delay`, after
  `min_stop_fuel_out`), its first ramp then (0.6 s before the first window's full lift, spec_stands 11.2), and every
  changed wheel's window, hold and drop moves by that delay: the player's car (`race_pits.c` `pit_jacks` and
  `pit_windows`, `g_pit_jack_delay`), an AI car (`ai_tick.c`'s jack step and `ai_pits.c` `bot_jack_windows`,
  `svc_jack_delay`) and the player's car the AI takes over at its stall (`AiPlayerService.jack_delay`). The stop then
  lasts its fuel and its tyres one after the other instead of the longer of the two. Without a fuel flow, without a
  tyre changed, without a fuel man in the stop, or with the choice off: the game's order, the delay 0 (every time the
  same to the bit). Checked (PC, `race drive log track=Brianza_JR rfm=Panoz.rfm veh=ALMS_15.veh opponents=0 pittest
  pitcall nopad`: 5 L to 50 L, four tyres, a 13 s repair): on `main` the service lasted 17.60 s, the car lifted at
  +0.8 s while the fuel flowed from +6.01 to +9.76 s; with the GT set's key, `the jacks' law 11.04 s later`, the car on
  its wheels until the nozzle was out at +11.24 s (the test's lifts 0 every second until then), lifted at +11.84 s,
  its tyres changed from +11.84 to +22.54 s, the release at 23.29 s; no gesture past its window; pictures at +8 s and
  +16 s (`crewpics=8,16`, outside the repositories): the fuel man at the filler and the car on its wheels, then the car
  up and the tyres off. The smoke's simulation lines unchanged (no GT set in it).
- **The whole car lifted as one** (an air-jack crew: a set's `Jack` role with `Plug` clips in the stop, the GT set's
  since 10 December 2026, the user's rule: the lance plugged into the car's back lifts its four wheels together, the
  car stays up as long as it is plugged whatever wheels are done, and unplugging it drops the whole car at once):
  `crew_min_stop` says so (`CrewStop.one_lift`, read off the set's roles and clips only) and times the wheel men in
  one window for every changed wheel, from the first wheel's lift to the last one's drop (`ai.h` `jacks_one_window`);
  the service then lifts every wheel as high as the highest one (`ai.h` `jacks_one_lift`: the player's car in
  `race_pits.c` `pit_jacks`, `g_pit_one_lift`; an AI car in `ai_tick.c`'s jack step, `svc_one_lift`, from
  `AiStopTimes.one_lift`; the player's car the AI takes over, `AiPlayerService.one_lift`), and the crew's views,
  the stop sent to the other machines (`ai_crew_stop`, `race_net_stop`) and the drawing take the same one window. The
  law's own lifts, drops and release are the game's: the car goes up with the first wheel the law lifts and comes down
  with the last one held (the release, never earlier than the law's, never waits on it: the wheel men of the later
  wheels may only start sooner). Without `~Pit Crew Sets The Minimum Stop`, without the crew (or, for an AI car,
  without `~AI Pit Crews`), or with a set without an air jack: every wheel its own window, as before (`one_lift` 0).
- **The same clock**: the crew's call and the car's approach (the lollipop man's guide) are taken by the simulation,
  not by a frame (`race_start.c` `g_crew.t_show`, `t_app` in `race_pits.c` `crew_step`; `ai_pits.c` `crew_track` for an AI car), and given to
  both the minimum and the crew (`CrewView.call`, `app`), so that the steps meet the times the service was given.
- **Where**: the player's stop (`pit_min_stop`, at the service's start in `pit_update`), the AI's stop of the player's car
  and, with `~AI Pit Crews`, every AI car's (`ai_pits.c` `stop_crew_times` at `begin_stop`, through race_pits.c's hook
  `crew_stop_hook`). Both run in the simulation's own serial step (the AI's tick, not its parallel passes); the only
  thing read of the crew is its sets' clip lengths and roles, loaded at the track's load (every kind's set then: see
  "Instances"), so the result depends neither on the frames, the views nor the number of workers.
- **Journal**: `pitobj: t=... the crew's minimum stop (set ..., its gestures at ...x): release a s -> b s, jacks FL
  ...->..., fuel's flow from ... -> ...` (the player's car), `aicrew: t=... aiN: ...` (an AI car), and when the jacks
  wait for the fuel `pitobj: t=... the crew's minimum stop (set ...): the tyres after the fuel, the jacks' law d s
  later` (an AI car's: `aicrew: t=... aiN: the crew's ...`); each man's steps
  `pitcrew: crew N whmfl: Close 0.00-1.76 x1.50 Work 1.76-7.00 x1.50` (times from the service's start, speed), with `A
  GESTURE PAST ITS WINDOW` when a wheel's work would end after its jacks' drop or the unplugging after the release.
  Choice off: no such line, the service's times as before.

**`~Pit Crew Open-Wheel Pace`** (port choice, 1.5 on both machines): with the minimum stop, the open-wheel set (`Kind=Open`)
on an open-wheeler plays its service's gestures 1.5 times faster; the closed-wheel set, or any set on a closed car, at
the clips' own speed (1). Why 1.5: the open-wheel set's (`packs/pitcrew/f1`) four-tyre work is long at its clips' speed (the front left man's close
2.63 s and his unscrewing, dismount, mount and screwing 7.87 s: 10.5 s; the rear right 10.0 s), against the installed F1
cars' TireTime 5.5 s (BMW F1 2007, Formula IS; the Academy Racer the default 5.5): at 1.5 the work takes 7.0 to 7.2 s, the
length of such a car's stop with its refuelling (the Academy Racer: 7.07 s for 3 L of fuel and four tyres, 7.42 s at the
test's pit menu), so that a usual F1 stop keeps its own length or grows by a second; fitting TireTime itself would need
2.2 times, which the user's "slightly faster" rules out. The walks and the idles (`Out`, `Ready`, `Steady`, `Done`,
`Back`) keep the clips' speed.

**`~Pit Crew Closed-Wheel Pace`** (port choice, 2 on both machines, the user's choice of 22 November 2026): with the minimum stop, the closed-wheel set (`Kind=Closed`) on a closed car plays its service's gestures twice as fast. Its clips change a side's front tyre then its rear one with two men a side, so a four-tyre change took at least 24.9 s at the clips' speed, twice the 7 to 12 s services of the installed closed cars (stock cars, the AI's Panoz); at 2 it takes about 12.5 s, a long service keeping its game length as before. A set on the other kind of car (no set of its kind installed) stays at the clips' speed.

**`~AI Pit Crews`** (port choice, 1 on the PC, 0 on the Vita for now): an animated crew at each AI car's own stall
(`race_capture.c` `capture_ai_crews`, slot `CREW_SLOT_AI(i)`):

- called when the car enters the lane for its stall (`ai_pits.c` `crew_track`: the game's state 2 of a stop), fed until it is
  back on the track or in its garage and its men are back in the garage (`crew_idle`); a stop without service (a car
  put in its garage at the finish) calls its men out and sends them back, as the player's crew at the lane's entry;
- the set of the car's own kind (`~Pit Crew Car Kind` on its own model: `spin_body_car_kind`), the stall's garage side
  (its garage spot across the stall), its physics' wheel centres from its point R (taken at the call and at the
  service's start, the car loaded), its model's wheels, box, filler point (`crew_view_car`: the player's measures, made
  per body by `spin_body_*`) and its driver's eye (its own cockpit file's `Eyepoint`, read once per car);
- before the service the men stand in the stall's frame, from the service's start on the car's (its point R on the
  stall's mark, where `begin_stop` puts it), as the player's crew; every rule of the player's crew applies (whole men on
  the real car, new wheels from the call, the old ones at their own places, the men gone once back, the set mirrored for a
  garage on the left);
- posed only within the game's crew's LOD distance of the frame's camera, 10 m more (`track_crew_near`: STARTBOX.GMT's
  LODOut, Track LOD bias in; Brianza_JR: ... m); further away its steps still run (cheap) and nothing is drawn;
- its wheels in the men's hands are drawn with the car (`SpinWheels.carry` now for an AI car too), or alone when the
  frame does not draw the car (`carry_only`: one of the cars `Opponent Detail` leaves out);
- drawn in every race view out of a replay (at the wheel and at the monitor: the game has no AI crew to follow), the
  game's still crew keeping its own rules for the player's car;
- the content is shared: one model and one set of clips per kind for every crew, an instance (its men's poses,
  palettes, wheels) per car being served.

Journal: `pitcrew: crew N called ... (AI car's crew)`, its service, its men's steps, `back in the garage ... gone`; the
details of each wheel, tool and prop only for the player's crew, or every crew with the test word `crewlogall`;
`crewposeall` the same and every crew posed every frame, seen or not (the census of every stop: until 11 December 2026
a crew out of the views was not posed, and the census of Le Mans said nothing of its crews 2 to 5). Test
word `fuelat=T,L` (the player's tank set to L litres at the session's clock T: an AI stop of the player's car soon after,
`cmd=Toggle_AI_Control@5`); `fuelat=T,L,T2` sets it again at T2, the player driving then (a second stop of the player's
car: `cmd=Toggle_AI_Control@5,Toggle_AI_Control@T2-5,Toggle_AI_Control@T2+1`, the car the player's again 3 s after
the second press, the game's count, and the AI reading the tank as it takes the car again).

**Checked** (PC, sound at 2 %, the sets `f1` and `gt` of `packs/pitcrew/`):

- the player's stop (`drive log nopad steps=1 track=Brianza_JR opponents=0 pitdrive=120,0,0`, the stop asked 120 m before
  the stall, deterministic): the build before and the choice off give the same 2,307 journal lines (`pitobj`,
  `pitdrive`, `t`), byte for byte; on, the Academy Racer's service 7.42 s -> 8.07 s (the lollipop's lift after the
  work), its jacks held from 5.50 s to 7.10 / 6.63 / 7.10 / 7.17 s, every gesture at 1.50x where the wheels were worked
  2.27 to 2.84 times faster before; the Panoz (`rfm=Panoz.rfm`, closed-wheel set): its 25.19 s kept, its rear jacks held to 21.10
  and 23.50 s (the GT sides' rear work, squeezed 1.16 and 1.87 times before), every gesture at 1.00x;
- the player's car under the AI (`race ... laps=10 fuelat=2,3 cmd=Toggle_AI_Control@5`): 7.07 s -> 8.98 s (the flow
  waits for the nozzle, 1.09 -> 1.87 s, the unplugging and the lollipop's lift after it), its jacks as above;
- the AI cars (`race drive log nopad steps=1 opponents=20 laps=4 aipit`, Brianza_JR, the Academy Racer; `track=Montreal_GP
  opponents=22 laps=3 veh=NH07.VEH`, the BMW F1 2007): the build before with the test word only and the choice off give
  the same 56,027 and 95,346 journal lines (`aiN`, `pitobj`, `t`, `reloc`), byte for byte; on, 20 and 21 stops, each
  crew at its own stall (the car's R 0.00 m from its mark at the service's start), the open-wheel set at 1.50x for every
  gesture, none past its window; 15 and 16 stops lengthened by 0.19 to 1.55 s (to 8.07 s, the open-wheel set's least with four
  tyres), 5 and 5 kept (the game's 6.5 to 9.5 s already longer); every man back in the garage and gone (240 and 252: each
  crew twice, at its stop and at the cars' lane entry after the finish);
- a mixed field (`rfm=ANY_DEV_ONLY.rfm`, 20 cars of 12 models): the one open-wheeler (ai6, Formula IS `form06_11`) served
  by the open-wheel set at 1.50x, the 19 closed cars by the closed-wheel set at 1.00x; that set's four tyres take 23.4 s at its clips'
  speed (each side's two men do the front, then the rear), so a closed car's four-tyre stop lasts 24.9 s at least: 17
  of the 20 stops grew (a 7.35 s service became 24.9 s), 3 kept their own (up to 25.44 s); the same with the Panoz field
  (its AI cars' TireTime 9.5 s: 12 s services became 24.9 s);
- the windowed runs (1600 x 900): the player's car stopped at its stall (`pitdrive`) and 20 AI cars stopping around it,
  both sets; pictures (outside the repositories): the player's open-wheeler's stop at 5.2 s, then up to a dozen AI
  crews working down the lane at once; the same with the Panoz. In this test the player's
  car stays in its stall, which an AI team-mate shares: that car's crew then works on the player's car's place (the game
  would not leave a car there);
- smoke (`race drive log track=Brianza_JR walldrive simlog steps=1 nopad`), workers 0 and 2: identical byte for byte to
  each other and to the reference of the base; the physics harness: 32 outputs identical
  (`sim wall`: 0.187 m, 8 impacts, -222.82); `tools/simscan.py`: the AI's parallel passes (`ahead_item`, `walk_item`,
  `phys_ai_ahead`) read and write what they did before; `tools/check_build.py`: 88 sources, no failure; the PC built
  without a warning.

**Cost** (`prof pitcrew:`, `perf:`):

- **Every crew posed when a view may draw it**: ~AI Pit Crews' crews are posed only when their stall (10 m around) is in
  the cone of the main view or of the rear view (`crew_seen`; the game's crew has no distance limit of its own on the
  installed tracks: STARTBOX.GMT's LODOut is 10 km), and once per clock of the session (the rear view's capture and the
  main view's share one pose, `Inst.pose_clock`); a crew out of the views runs its steps only.
- **A full field** (PC, the window 1600 x 900 at its own rate, `Inactive Sleep Time` off in the test's copy of the
  profile; the same run with `~AI Pit Crews` 0 and 1, from 85 to 115 s while the 20 AI cars stop around the player's
  car in the lane): 20 crews called, 15.4 drawn, 87 men, 523 draws and 1.35 million triangles a frame; 578.6 frames a
  second (1.73 ms) without them, 479.2 (2.09 ms) with them: 0.36 ms a frame, of which the crews' CPU is 0.04 ms of poses
  (one pose of a crew: 0.019 ms; posed 2.3 times a frame at 480 frames a second, once per step of the clock) and 0.14 ms
  of draws, the rest the GPU's. A frame at or under the steps' rate poses each crew in view each frame: 0.36 to 0.42 ms
  for 19 crews (the same run with the window out of focus, 35 frames a second).
- **The sets**: both kinds loaded at the track's load, 59 to 60 ms each for the sets of `packs/pitcrew/` (the content is shared:
  one model and one set of clips per kind, an instance per car being served).

**What is left**:
- the crew's sounds (the game plays none on the installation);
- more crew sets by car (a historic crew; the stock-car set exists since 22 November 2026, "The stock-car set and the
  stock cars"); the closed-wheel set's pace is `~Pit Crew Closed-Wheel Pace` (the user's choice);
- the team colours by car (the VEH's pitbody, pithelmet, lollipop and refueler slots);
- the AI cars' crews on the Vita (~AI Pit Crews 0 there): their cost measured on the console first;
- two cars of a team at one stall: closed on 23 November 2026 ("AI: two cars of one stall"): with `~Shared Stall
  Waits A Lap` the second car waits a lap or holds in the lane short of the stall, and its crew is called only once
  the stall is free; the player's car left in its stall for a whole race, as the windowed test does, holds its AI
  team-mate in the lane for as long.

### The stock-car set and the stock cars (22 November 2026)

The user's decision of 22 November 2026: stock cars get a stock-car (NASCAR-style) stop. The clips' source pack (those
of `packs/pitcrew/`) has no stock-car pit stop; its IndyCar crew is the nearest (the tyres changed side by side, a
refueller), so the stock-car set (`packs/pitcrew/stock`) is made from it, as a third set kind (`Kind=Stock`). None of it is
the game's: the game has no animated crew.

**The stock-car set's crew, step by step** (its clips read on 22 November 2026: their durations, their events and
where each man, prop and the wheel node are):
- **four wheel men, one wheel each**, as in the open-wheel set: out of the garage with the new wheel (`Out`), it held
  standing by the hand (`Ready`), laid down by the close (`Close`; the rear right man's close, dismount and mount exist
  only as the far side's variants: the new wheel laid behind the wheel), the unscrewing, the dismount (its event: the
  old wheel laid at its own place), the mount (its event), the screwing, a signal, the walk back with the old wheel.
  The hubs are the open-wheel set's clips' car's (FL 0.857, 0.501, -1.014; RR -0.858, 0.500, -3.695), the gun's tip
  within 0.011 to 0.022 m of each;
- **the front-left wheel man gives the departure**: after his screwing he stands up, raises his arm, waits so
  (`Await`) and waves the car off (`Release`, its departure event at 0.50 s: `ReleaseAt`); his own guiding signals are
  not used (the chief guides);
- **the chief with a pit board** (`Kind=Lollipop`): out of the garage to the garage side of the car's nose (5.4 m from
  the centre line; on a stall whose garage's front is nearer, turned about the mark in front of it: "A lollipop man in
  front of the garage"), the board held high (`Ready`); lowered over the stall as the car comes, its tip over the
  centre line at the stall's mark 1.7 m high (`Guide`), held there (`Steady`); taken back up once the car is on its mark
  (`Match`, 5.67 s) and held while he waits (`Await`); no departure gesture of his;
- **the fuel man on the car's left, the side away from the garage**, with a long hose from the rig on the garage side,
  over the car: out across the empty stall (`Out`), his post (`Ready`), to the filler and the plug (`Go`, `Plug`: its
  event at 0.83 s), the fill (`Fill`), the unplugging (`Unplug`, 8.83 s: the nozzle out at its event, 0.67 s,
  `UnplugAt`, then the hose walked back to his post), his post, the walk back (`Back`). The clips' filler: 0.796,
  0.995, -3.201 (the left side, 0.49 m before the rear axle);
- not used: the walks over a pit wall (the port's stalls have none), the cancels, the fuel man's other walks, the fill
  clips made for another car's filler, the chief's garage clips but his garage end.

Against the other sets: the open-wheel set has the same four wheel men (its lollipop man in front of the nose gives the
release, its fuel man on the car's right with the short hose); the closed-wheel set has two men a side doing the front
then the rear wheel. A NASCAR stop's two changers who cross from the right side to the left one have no clips in the
pack (the IndyCar wheel men's clips each serve one wheel), so that layout is kept as it is, and **the side-by-side order
is the game's own**: with the HDV's `LeftRightTires` (the NSC06's pit menu offers left tyres and right tyres) the game lifts
the right side from 1.2 s to TireTime's two-tyre time and the left side from four-tyre time + 1.2 s - two-tyre time to
four-tyre time (`sub_563220`, `race_pits.c` `pit_windows`, `ai_pits.c` `bot_jack_windows`): NSC06 (TireTime 6.5 / 11.5 s) 1.2 to
6.5 s then 6.2 to 11.5 s. Each wheel man works in his own wheel's window, so the right side's two men change their
tyres first, then the left side's.

**The set** (made by the same exporter as the two other sets, which it leaves unchanged byte for byte):
`[Set] Kind=Stock`; the roles `chm` (Lollipop, Anchor=Front, Lite, StopGo), `whmfl`, `whmfr`, `whmrl`, `whmrr`
(Wheel), `fum` (Fuel, Anchor=Filler, `Hose=<nozzle node>,<fixed node>`); three keys and one step the other sets do not
have (an older `crew.c` ignores them):
- `Match=` (a lollipop man's step, once): with it his steps are Ready, Guide (from the car's approach), Steady (the
  board over the stall) until the service's start, Match from the service's start at the clips' speed, then Await
  (looping) until the car has left (or, with a Release, until it); `crew_min_stop` is unchanged for him (no Release:
  the release waits for the work alone);
- `Await=`, `Release=` and `ReleaseAt=<s>` on a wheel man (the front-left one): after his work and his Signal he waits
  (Await) and plays his Release so that its moment `ReleaseAt` (the clip's departure event, at the set's pace) is the
  release; his tyre not changed, from his post all the same. `crew_min_stop`: the release no earlier than every work,
  the fuel man's nozzle out, and this man's work + Signal, + ReleaseAt; `ReleaseAt` also places a lollipop man's
  Release (default: the step's end, as before);
- `UnplugAt=<s>` on the fuel man: the nozzle out of the filler in his Unplug step (its event); `crew_min_stop` and the
  squeezed timing (the choice off) wait for that moment, not the step's end (the stock fuel man's Unplug walks his hose
  back for 8 s while the car may go); the journal's "A GESTURE PAST ITS WINDOW" tests the nozzle out and the wave given
  before the release;
- the fuel man's garage idle is a still clip the exporter makes, his walk's first pose held (the pack's own garage idle
  is the right-side walk's, 0.8 m away); the long hose's chain hangs from the man like the clips' wheel guns: its root
  moves in no clip, its nodes do (the exporter's rule for a role's hose).
The hips of each man move at most 0.03 m from a step's end to the next step's start along the steps played (exporter
check), but for a wheel man whose tyre is not changed (0.25 to 0.60 m, as in the open-wheel set, blended over 0.25 s).

**`~Pit Crew Stock Cars`** (port choice, 1 on both machines). rFactor 1 has one key that names a stock car: the HDV's
`[GENERAL] Rules` ("what rules to apply to garage setups (0=none, 1=stock car)"), read by the game for its garage's
stock car rules (the FR ride height made from the other three, the GDB's limits: `spec_garage_moniteur` §3.6) and by
the AI's fuel at the test day. With `~Pit Crew Car Kind`, a car whose model is not an open-wheeler and whose HDV has
`Rules=1` is a stock car (`race_pits.c` `crew_stock_of`, the AI car's vehicle through `ai_vehicle_rules`: AI index, -1 the
player's, -2 the safety car's): it takes the set `Kind=Stock` at the pace below; without a stock-car set installed,
the closed-wheel set at the closed-wheel pace (`crew_load.c` `set_for`, `crew_steps.c` `set_pace`); its fuel man's filler is a closed car's
(over the front of the rear wheel of his side). Nothing is read by name. Journal, once a race load, each car of the
field as it comes and the safety car once set up: `pitcrew: car kind: ai3 NSC06_32.veh: its model closed wheels, its
HDV's Rules=1 (the game's stock car rules): a stock car, set <the stock-car set's Name>`.

Results on the installation (22 November 2026):
- the files: the 2,584 VEH files, each to its `HDVehicle` (looked for from its folder up), and their 655 HDV: `Rules=1`
  in the three NSC06 HDVs only (`NSC06_Centennial`, `_Edgar`, `_Titan`), the 34 VEH of `NationalStockCar`; every other
  HDV `Rules=0` (one without the line: 0); three RallyWorld VEH name an HDV that is not installed (`L037_01`,
  `L037_02`, `MINIS2000_01`);
- the runs (every series' field loaded at Brianza_JR, 20 to 90 AI, and the safety cars at a caution): 295 cars, of
  which the 34 NSC06 are stock cars (the stock-car set), 33 open-wheelers (BMW F1 2007 `NH07`, rF3 x 17, Academy
  Racer x 4, Formula IS x 4, RallyWorld hill-climb F3000 / Formula cars x 7: the open-wheel set) and 228 closed cars
  (Panoz x 37, AE86 x 38, Hammer x 12, Howston, Rayzor, Rhez, Venom, ZR, the RallyWorld cars, the safety cars
  `Hammer_PC`, `Panoz_PC` and `Safetycar_FiaGT`: the closed-wheel set).

**`~Pit Crew Stock-Car Pace`** (port choice, 1.65 on both machines): with the minimum stop, the stock-car set on a stock
car plays its service's gestures 1.65 times faster. Why 1.65: each of its wheel men works inside the game's own jacks'
window of his wheel, which the installed stock car gives as 1.2 to 6.5 s (the right side) and 6.2 to 11.5 s (the left
side); the side served first has 6.4 s from the service's start (the men close from it) to its drop less 0.1 s, and its
men need 9.80 s at the clips' speed to close and work (the garage on the clips' side: the front right man) or 10.50 s
(mirrored: the far side's men, whose close lays the wheel farther): from 1.64 on every tyre is changed inside the
game's windows, on either garage side, so a stock car's two- and four-tyre stops keep the game's own length; the
release waits only for the front-left man's wave (his standing up and arm raised, 1.8 s at 1.65 after his work, which
for the left side ends at 11.0 s).

**AI crews**: with `~AI Pit Crews`, an AI stock car's crew is the stock-car set (`capture_ai_crews` reads the car's own
kind, the minimum stop through `crew_stop_hook` the same).

**Checked** (PC, sound at 2 %, the three sets of `packs/pitcrew/`, the build before and this one):
- the human stop (`drive log nopad steps=1 track=Brianza_JR opponents=0 rfm=NSCRS06.rfm pitdrive=35,3,0`): NSC06 a
  stock car, the stock-car set, the jacks 1.2-6.5 s (right) and 6.2-11.5 s (left) kept exactly (the closed-wheel set held them
  to 7.07, 12.00 and 15.65 s), the right men's work 1.20-5.97 s, the left men's 6.20-10.97 s, the front-left man's
  wave at 17.66 s = the game's release (17.66 s: its own service is longer); the crew stayed at the stall while the car
  came from 35 m; each old wheel laid at its own place, each new one on its hub at its mount;
- Jacksonville500 (an oval, the garage on the car's left: the set mirrored, `pitdrive=35,0,0`; 35,3,0 sends the car out
  of that lane): the same windows kept, the far men on the first side;
- the player's car under the AI (`race ... rfm=NSCRS06.rfm laps=10 fuelat=2,3 cmd=Toggle_AI_Control@5`): the game's
  13.14 s kept (the closed-wheel set made it 16.30 s), the nozzle in at 1.66 s for the flow at 2.77 s, out at 10.10 s, the car
  gone 1.59 s after the release, the men going back;
- the AI stock cars (`race drive log nopad steps=1 opponents=20 laps=4 aipit track=Brianza_JR rfm=NSCRS06.rfm`): 20
  stops, the 40 calls with the stock-car set, none past its window; with the closed-wheel set all 20 stops grew by 3.1 s on average
  (3.65 s at most), with the stock-car set 6 grew by 0.10 s on average (0.22 s at most: the wave after the left side's
  work when the game's random delay is short); every man back in the garage and gone;
- the open-wheel and closed-wheel stops unchanged: the human stop (`pitdrive=120,0,0`, the Academy Racer and the Panoz)
  and the AI races (20 AI, F1 field and Panoz field): the `pitobj`, `pitdrive`, `aiN`, `t`, `reloc` and `pitcrew` lines identical to the
  build before (the service line's text excepted: "gestures at the set's pace 1.50x" for "at the open-wheel pace");
- smoke workers 0 and 2 identical byte for byte to each other and to `log_ref_current.txt` (be55fd9's);
  `tools/check_build.py`: 88 sources, no failure; the PC built without a warning;
- pictures (outside the repositories): the stop step by step from behind and from the front, the same stop beside the
  closed-wheel set's, Jacksonville mirrored, the AI stock cars' crews around the player's stall.

**Cost** (`prof pitcrew:`, PC, the sets of `packs/pitcrew/`): the stock-car set 93,204 triangles for its 6 men (36 draws; the closed-wheel set 83,816,
34), loaded in 99 ms (the three sets about 250 ms); a crew's pose 0.002 ms as the others.

**What is left**:
- the chief at a garage's front nearer than his clips' 5.4 m: closed on 26 November 2026 ("A lollipop man in front of
  the garage");
- the men of `packs/pitcrew/` wear the same mechanic's outfit for every kind (no stock-car outfit, open helmet);
- a NASCAR-style crossing of the changers (no such clips in the pack).

### The crew in every view, and the team colours (crew.ini `Livery=`) (23 November 2026)

**In every view.** The animated crew is drawn where the game draws the crew it replaces ("The pit crew and the lane
worker at the monitor and in a replay, and the car's livery on them (the game's rule)"): at the wheel, at the monitor,
and in an instant replay as it stood when the replay began; never in a file played back. In an instant replay the
session is paused: `crew_hold` gives each instance its last view again, at the same clock, so that its men keep their
pose (posed once if they were not, when a view sees the stall) and nothing of their stop moves; the replayed car's
place is never given to them (it would have sent the men back to the garage, or moved them out of a car that is not
there). The car drawn in the replay keeps its own four wheels; the wheels in the men's hands stay in their hands. The
AI cars' crews (`~AI Pit Crews`) follow the same rule. Before 23 November 2026 the men were neither posed nor drawn at
the monitor or in a replay (their stop went on).

**Team colours** (a port feature: the game's crew has none of its own, but the game gives its crew's generic materials
the player's car's livery maps, "The pit crew and the lane worker at the monitor and in a replay, and the car's livery
on them (the game's rule)"). A set's `crew.ini` names which of its materials wear which of the car's pit crew's slots:

- `[Set] Livery=<slot>,<material>[,<material>...]`, one line per slot; the slot by the VEH's suffix (`pitbody`,
  `pithelmet`, `lollipop`, `refueler`) or the game's material name (`wcpitbody`...); the materials by the model's own
  names (the `.glb`'s materials, without case). A name the model does not have is reported and skipped (the light model
  `ModelLow` may name its materials otherwise: the pack's `crew_low.glb` has one material, `crew`, for everything).
- At the track's load, after the player's car, `race_session.c` `crew_liveries` asks spin.c for the car's file of each slot a set
  names (`spin_player_slot_tex`: the car's own candidates, the game's `livery_files`); an AI car's crew asks its own
  car's (`spin_slot_tex`, once per car and load). With a file, the material draws it in place of its own map (`crew_draw`,
  `CrewView.livery`); without, its own map. The maps go with the pit boxes' at the next load.
- The car's map goes through the material's UVs as the game's does: a set should name only materials mapped for the
  maps of the cars it serves. The pack's three sets name none (their MakeHuman UVs are no car's), so nothing changes by
  default and no `port.h` line is needed.
- Journal: `pitcrew: set <name>: Livery: material mh_coveralls wears the car's pitbody map`, then, once the car is
  loaded, `pitcrew: animated crew: the player's car's wcpitbody map: <file>` (or `none (the set's own map)`).

**Checked**: "The pit crew and the lane worker at the monitor and in a replay, and the car's livery on them (the game's
rule)", its pictures and journal lines; the pack's sets unchanged (no `Livery=` line), so the default crew looks as
before.

### Team colours from the car's livery: one motif (23 November 2026)

A port feature (the game's crew is one still mesh): each car's animated crew wears its car's colours, the user's request
("draw one fixed pattern, find the dominant colours of each car and give them to the mechanics, without colouring the
visor or the skin"). The port's choice `~Pit Crew Team Colours` (`port.h`; PC 1024, Vita 512: the coloured maps' side
at most; 0 the sets' own maps).

- **What is coloured**: the meshes a set's `crew.ini` names, `[Set] TeamSuit=mh_coveralls` and `TeamHelmet=mh_helmet`
  (the pack's three sets; mesh names, so that the full model, one material per mesh, and the light one, one map for
  everything, both work). The skin, the gloves (white work gloves) and the shoes (black) are not named and keep their
  maps; the helmet's dark texels (the visor, the chin, the lining: below 0.40 of brightness) keep theirs.
  A set whose `crew.ini` has neither line (a set made before them, a player's own copy of the pack) gets the MakeHuman
  mechanic's meshes `mh_coveralls` and `mh_helmet` when its model has them (`team_build`), so that every set made from
  that mechanic wears its car's colours; another model needs the lines, and a line given empty (`TeamSuit=`) keeps the
  set's own maps. The wheel gun since 7 December 2026: `TeamTool=` ("The wheel gun: a cordless
  impact wrench in the team's colours" below).
- **The motif** (one for every car and every set, `crew_colours.c` `team_build`, drawn at the set's load from the model itself):
  each texel of a named mesh's map takes the body part its triangle covers there, from the bind pose and the skin's
  weights: on the coveralls the first colour on the body and the legs, the second on the sleeves (the arms' weights, the
  shoulders with them), the third in a band at the waist (the hips' height, 7 cm) and at each cuff (7 cm from the
  wrist); on the helmet the first colour on its shell, the second in a stripe over its top from front to back (4.4 cm).
  The texels no triangle covers take a neighbour's region (four passes: the filtering across an island's edge), the
  others keep the map's own. No file is added to the pack.
- **The colours** (`crew_colours`, once per car at the race's load, as the car comes: `race_capture.c` `crew_kinds_journal`):
  the car's body map (the generic slot `wccarbody`, the file the game finds for the car: `spin_player_slot_bytes`,
  `spin_slot_bytes`) at a level of 64 texels a side at most, its transparent texels left out; each texel in one of 512
  boxes (3 bits a channel); the first colour the fullest box, the second and the third the boxes whose count times their
  distance to the colours before (up to 0.5) times 0.5 plus their chroma (a team's colour rather than a grey) is the
  largest, at least 0.3 away; then each the mean of the lit half of
  its nearest texels (the livery's baked shading left out). Deterministic; a colour not found is the first's shade, then
  white or near-black.
- **The coloured maps** (`team_map`): each texel of a region takes its colour times its brightness against its region's
  mean in the neutral map (the folds, the seams and the shading kept), RGBA with its levels, at the set's neutral map
  reduced to the choice's side; one per set and colours (two cars of a team share them), freed with the sets.
- **Drawn** (`crew_draw`): a material named by `Livery=` with the car's map wears the car's map (it comes first); else the
  coloured map of its car's colours; else the set's own. Nothing else of the drawing changes (same programs, same draws).
- **The player's car and the AI cars'** (with `~AI Pit Crews`): each car its own colours, its crew's set of its kind.
- Journal: `pitcrew: set GT MakeHuman: team colours: material mh_coveralls at 1024x1024: the motif's regions 43% / 13% /
  3% of the map, the map's own 41%`, then per car `pitcrew: team colours: crew 0 (set GT MakeHuman): livery Red_03.DDS:
  #AB1C1B 29%, #CBC7C7 6%, #A86F71 5% of the map; 2 maps, 4.28 ms`; the tail of `prof pitcrew:` gives the cars, maps,
  KiB and milliseconds of the track.

**Cost** (PC, `race drive log track=Brianza_JR rfm=SRGrandPrix05.rfm veh=Red_03.veh opponents=9 steps=1 nopad`): at the
sets' load the motif adds about 45 ms a set (each set's load 56 to 60 ms before, 101 to 104 ms after: two maps decoded
at 1024 a side and drawn on); per car about 4.3 ms (the colours, two
1024 × 1024 maps made and sent with their levels, 5.3 MiB of GPU memory per distinct colours, shared by two cars of a
team; the race with 9 AI cars of that test: 10 cars, 18 maps, 96 MiB of GPU memory, 72.5 ms in all); nothing per frame
(the pittest stop in a window, before and after: the same men, draws and triangles, poses 0.035 to 0.045 ms and draws
0.014 to 0.030 ms a frame either way). The sets keep their neutral maps and motifs at that side for
the cars that come later (about 10 MiB of memory a set on the PC). On the Vita (512 a side, the light model's one map
for the whole man: the coloured map stands for all of it, its skin and props then at 512 instead of 1024; the player's
crew only: `~AI Pit Crews` 0) the map is 4 times smaller and the set keeps 1.25 MiB; not measured on the console yet.

**Checked** (PC, a window, `drive log nopad track=Brianza_JR rfm=… veh=… opponents=0 pittest pitcall
cmd=Swingman_Camera@3 crewpics=2,5 crewpicsquit`, pictures in the swingman camera): the crews of several liveries in
their cars' colours, the visor dark, the skin and the gloves as before.

### The wheel gun: a cordless impact wrench in the team's colours (7 December 2026)

The author's request of 7 December 2026: the crew's wheel gun replaced with a model he gave (a cordless impact
wrench), set well in the hand, its black and red in the car's colours as the suits are. A port feature, like the whole
crew. The model is "Impact Wrench" by Wilbruh (@mirz1911 on Sketchfab), under CC BY 4.0, Creative Commons Attribution:
its credit, its page, its licence and the changes made are in `packs/pitcrew/LICENSE.md`, each set's `CREDITS.txt`,
`THIRD_PARTY_NOTICES.md` and the README's credits, and go with the pack wherever it goes (the public repository, the
releases, the Vita).

- **The model, converted outside the repositories** (scripts kept with the sets' exporter; nothing of the given
  archive run, its FBX read as data): its ten parts (6,359 triangles) scaled up uniformly by 2, nothing of it
  lengthened or added, placed in the old gun's frame, its maps baked into one, reduced, then put into the three sets'
  `crew.glb` and `crew_low.glb` in place of the mesh `pit_prop_airgun`. The nodes `props_airgun_TM`,
  `props_airgun_root` and `props_airgun_head` and the gun's skin are unchanged, so `crew.c` reads the gun as before
  (`Tool=props_airgun_TM,props_airgun_head`); every other mesh, skin, material and map of the models is the same,
  value for value (the Vita's atlas outside the gun's cell block for block), and so is every clip but the eight of
  each set that work a nut (below).
- **In the hand, one solid, as the model is.** The whole wrench is on `props_airgun_root`, weight 1, as the old gun
  was: no vertex on `props_airgun_head`, so no part of it moves against another. At the FBX's own scale it was small in
  the crew's glove (its handle 27 x 20 mm across, the old gun's 68 x 41; the glove 198 mm from the wrist to the
  fingertips); scaled by 2 it is 345 mm from its socket's face to its back and 398 mm high (the old gun 420 and 318),
  its handle 54 x 40 mm, its anvil and socket standing 117 mm out of its nose as the model has them. It is not
  pitched: its socket's axis is the head's turn axis, its handle's middle where the old handle's was in the right hand
  (`body_R_hand`), its socket's front face then 102 mm short of where the old gun's tip met the nut. The first version
  bridged those 102 mm with a socket extension (119 mm long and 35 mm across, the body pitched 7.3 degrees), which the
  author saw as the socket stretched (his look of the same day, against the model's page: "on the real one there is no
  stretching at all"): it is gone, and the man reaches the nut instead.
- **The man reaches the nut.** In each set's eight clips that work a nut (unscrewing and screwing at each wheel), and
  only while the gun's tip is at the nut (a weight that falls from 1 to 0 from 15 to 130 mm out along the axle from
  the nut and from 80 to 150 mm away from the axle, 0 at every clip's start and end, so the steps blend as before):
  the gun's `props_airgun_root` goes the 102 mm further toward the wheel and its `props_airgun_head` back by as much,
  so the tip, which `crew_frame.c` puts on the real car's nut (`anchor_delta`), and the head's turn stay where they were; the
  man leans toward the wheel from `body_spine_1` (31 to 66 mm at the shoulders: the least share of the 102 mm, from 30
  %, that keeps both arms under 0.95 of their length) and both arms that hold the gun reach the rest (two bones, the
  hand's turn kept, the elbow on its side; at most 0.949 of the arm's length, both hands on the gun to 0.00 mm). The
  other nodes of those clips, and the other clips, are the same value for value (the open-wheel set's 73 clips of 81,
  the GT's 87 of 95, the stock cars' 78 of 86).
- **Its map.** One map on the PC (1024 x 1024, DXT1 with its levels, material `wrench`): the model's colour map at
  three quarters of it, its labels under it; ambient occlusion (96 directions over the whole placed wrench) and the
  relief of its normal maps baked into the colour, as the other parts' shade is (the port draws the colour alone). On
  the Vita the same map at 256 in the light model's atlas, in the old gun's cell (only that cell's blocks rewritten, at
  each level).
- **Its weight.** PC 4,699 triangles (the old gun 4,694); Vita 2,178 (the old gun 249). The socket and its anvil (704)
  and the labels are kept whole on both: reduced, the Vita's socket was 9 to 14 mm off its own shape. Its anvil shaft,
  wholly inside its nose (406 triangles), is left out of both, its belt hook and that hook's screw out of the Vita's.
- **The team colours** (`~Pit Crew Team Colours`, "Team colours from the car's livery: one motif"): `[Set]
  TeamTool=pit_prop_airgun` names the gun; its body's dark grey takes the car's first colour and its red trim the
  second, as the suit's body and sleeves do; its light grey metal, socket and labels keep their map. Which texel takes
  which colour is a mask the gun's material names in its extras (`{"team_mask": <texture>}`: a PNG over the same map
  coordinates, read at its nearest texel; dark the map's own, mid grey the first colour, light the second; on the Vita
  one mask over the whole atlas, only the gun's cell set): `crew_colours.c` `team_mask_load`, `team_mask_region`. The tool's
  two regions keep their own mean brightness (`k_team_colour`: its plastic is darker than the cloth), the rest is the
  suit's code. At 0 the gun keeps its own colours; a set without the line, or a material without the mask, keeps its
  gun's map.
- **Its cost.** On the PC one more coloured map a car (the gun's material: 1024 a side with its levels, 5.3 MiB; one
  car's crew 10,922 KiB before, 16,383 KiB now) and 4 to 6 ms more to colour a car's crew at its load (8 ms before, 12
  to 14 now); the set's load 15 to 30 ms longer (its map and mask). On the Vita no map more (the gun's cell is in the
  crew's atlas, coloured with it); the light model's crew of six men 28,663 triangles each time it is drawn, its four
  guns 8,712 (with the old gun 20,947, its guns 996).
- **Checked** (7 December 2026; Brianza_JR, the open-wheel set, `pitdrive`, two liveries: Green Panther's green and
  white, BallRacing's red and white): a stop before and after, with the team colours at 0; close-ups of the hands and
  the socket on the nut while unscrewing and screwing, one at about the model page's angle, the extension's version
  beside this one at the same moments; the posed gloves against the gun over 20 moments of the clips (waiting, walking
  out and back, unscrewing, screwing, the wheel off and on, put down, the arms at their longest): in the open-wheel
  set 2,652 glove vertices inside the gun (fingers round its handle), the deepest 38.6 mm (the left glove on the
  handle's front at the rear right wheel), the extension's version 2,345 and 25.6 mm, the old gun 3,067 and 48.0 mm;
  in the GT set 1,317 and 23.4 mm (the extension's version 1,244 and 28.2). The handle's middle 20 mm higher or lower
  in the hand was worse: 4,164 vertices (the right glove through the handle) or 2,814 and 51.8 mm (the left). Against
  a real car's wheel set on the clips' nut (the open-wheel car's: its face 32 mm beyond the nut, 342 mm wide, radius
  323 mm), every 1/30 s of the clips that work a nut: neither the gun nor the man in the tyre, the wheel or the body
  over it, and nothing more under the ground than before (the man's feet as in the clips; the GT's gun man carries the
  gun 58 mm under the ground at the rear wheel, the extension's version 64, the clip's own move, away from the nut).
  Put down, its lowest point 24.3 mm under the ground (the extension's version 21.5, the old gun 15). One solid: every
  clip of the three sets, PC and Vita, every 1/60 s (15,494 frames for the open-wheel set), the gun skinned as the
  game skins it: its nose to its socket's tip 117.4 mm in every frame (the Vita's lighter nose 114.1), no vertex off
  the solid gun by more than 0.000 mm (the very first version, its socket on the head: its socket up to 34 mm off as
  the clips turned the head). The journal at the set's load: `pitcrew: set F1 MakeHuman: team colours: material wrench
  at 1024x1024: the motif's regions 0% / 0% / 0%, the tool's 25.1% / 0.9% (its mask) of the map, the map's own 74%`;
  with the light model, `material crew at 1024x1024: the motif's regions 13% / 2% / 1%, the tool's 1.7% / 0.1% (its
  mask) of the map, the map's own 82%` (as with the extension).

### The fuel trolley of a private build (7 December 2026)

The author's request of 7 December 2026: in his own build, the fuel man works from a fuel trolley in place of the
sets' fuel tower and its hose (`pit_prop_fuel_tower`, `pit_prop_fuelhose_short`), its two black hoses rigged and moved
like real hoses. A port feature, like the whole crew. Its model is one the project bought and may use inside its
program but never give, so it is shipped only sealed, and only on the PC: in the author's build, and in a PC release
built with it (`build_pc.ps1 -Public -FuelTrolley`, off by default); never in a PS Vita release. The code that reads it
is the engine's, public; the rule for such content is `docs/THIRD_PARTY_CONTENT.md`.

- **The fuel man's keys** (his `[Role]` in `crew.ini`): `Trolley=<pack>` and `TrolleyLow=<pack>` (the one read with
  `~Pit Crew Low Model` 1), found in the set's folder or the crew folder above it; `TrolleyAt=<x>,<y>,<z>` (the foot of
  its mast in the set's frame: x left, z front) and `TrolleyYaw=<degrees>` (turned about the vertical). `crew_load.c`
  `trolley_key`, `trolley_load`.
- **A sealed pack** (`game/crewpack.h`): `ORFCPAK1`, a nonce, a tag, the model's size, then the binary glTF sealed with
  XChaCha20-Poly1305 (Monocypher's `crypto_aead_lock`, `game/third_party/monocypher`) under the build's key
  (`game/crewkey.h`). The port opens it in memory (`crew_pack_open`), builds the trolley from it and wipes the bytes
  (`crypto_wipe`): nothing of the model is written to a file, a cache or the log (the journal names the pack's file
  only). A build without the trolley (the default, and every build of the public sources) links
  `game/crewkey_public.c`, which has no key: a pack never opens there.
- **Without it, the tower as before.** No pack, a pack that does not open in this build, or a model the port does not
  read: the fuel man keeps his set's own props, exactly as without the keys, and the journal says which
  (`pitcrew: set <set>: role fum: no fuel trolley (<pack> not there): the set's own props`, `... does not open in
  this build ...`, `... is not a trolley the port reads ...`). The crew sets' models are not changed.
- **What the port reads in the model** (`crew_trolley.c` `trolley_rig_read`; the node names are the port's own): `trolley_root`
  (everything that never moves), `trolley_gun` (the gun, rigid: its place at rest on the trolley), two chains
  `hose0_00`... and `hose1_00`... (each hose's bones, the first fixed on the trolley), the boxes the hoses never enter
  (`collide_cart`, `collide_tank`, `collide_mast`: a node's place the box's centre, its scale the half sizes), the
  boom's box (`collide_boom`: its room above the car and the men, journal only), the hoses' radius in the root's
  extras (`hose_radius`). The trolley is rigid: only the gun and the two hoses move.
- **The gun.** At rest on its place on the trolley; in the fuel man's hand (his clips' nozzle, `Hose=`'s tip) once his
  nozzle is 0.40 m from where his clips rest it, between the two over 0.05 to 0.40 m (a smooth step: `trolley_gun`).
- **The hoses** (`game/crewhose.c`, `game/crewhose.h`): position-based dynamics on a fixed step of 1/120 s whatever the
  frame rate, so the same at 30, 60 and 144 frames a second. Each point falls under its weight and keeps its speed
  less 1.5 % a step; then, a fifth of the hose's points times a step (8 on the PC, 4 with the light model), every
  segment is put back to its length together (one tridiagonal system along the hose), each bend kept wider than a
  radius of 0.15 m, each point within its length along the hose of both ends, and every point out of the ground (half
  its speed along it lost), the trolley's boxes, the car's box (but its last 0.35 m at the gun, which meets the filler)
  and the man's body; the two hoses keep a hose's width apart. A rubber hose's stiffness draws each point a little
  towards its neighbours' straight line. At the end of a step the lengths are solved again while a segment is more than
  0.2 % off its own (6 times at most). The hose's ends are the trolley's fitting and the gun's coupling, each leaving
  along its own direction. `crewtrolley.c` `crew_trolley_pose` steps them up to the frame's clock, the gun taken between
  the last frame's place and this one's at each step.
- **A calm start.** The first frame the trolley is shown, and after a jump of the clock (backwards, or more than 0.25 s
  forwards: the crew unseen meanwhile), the hoses start from the model's own rest, settled for one second with the gun
  brought to its place (`calm_start`): never a jolt. An instant replay holds the crew as it stood (`crew_hold`), so the
  trolley does not move under it; a file played back has no crew.
- **The journal** (`trolley_report`, when the trolley goes back with its man): each hose's most over and under its
  length, its lowest point, its nearest to the trolley and to the car, the farthest from its fixed end to the gun, per
  step of the fuel man; the hoses' least distance apart; the trolley's least room to the garage's front, the car and
  another man; its restarts from calm hoses; its cost a frame; the boom's least room above the car's box and above
  every man's highest joint (a 0.25 m sphere round it), and how far its tip reaches past the car's far side during the
  service.
- **Its place: the boom over the car** (the author's rule of 7 December 2026). The trolley stands still, its boom fixed
  (no pivot): when the car stops, the boom passes over it at a right angle, level with the fuel man's post by the
  filler; the cart stands on the fuel man's side, out of the car's way, clear of every other man's post and walks. The
  car comes in and leaves under it.


### A tyre off its hub does not turn (7 December 2026)

The author's look of 7 December 2026: a new wheel in a man's hands went from its blurred image to its sharp one and
back as the car came in fast. Each place where the crew holds a tyre or put it down (`SpinWheels.carry`) is drawn as
the car's own tyre instance, and it took the image of the car's wheel's band of spin ("Objects according to the state:
blurred wheels, tread, lights, discs of the AIs, showroom (the game's rule)": 0 under 16 rad/s, 1 under 64, 2 beyond;
-1, an AI car more than 400 m from the camera, keeps its images): the car's wheels turning fast, the tyre in the hands
showed their blur. Now (`spin_car.c` `spin_draw_car`) a tyre at a carry place takes band 0's image, and on a TREAD
material its compound's, read on a copy of the material's animation so that the car's own counter is left as it is;
the car's wheel keeps its band, and an AI car's kept images (-1) too. Checked (PC, Brianza_JR, `pitdrive`, the
open-wheel set, two liveries, the build before and after, `crewpics=c10,c10.5,...,c15.5`): the new front wheel in the
near man's hands while the car came to its stall (25 km/h, then slower): before, its rim's spokes and its lettering
smeared down to 20 km/h (band 1, as the car's own wheels) and sharp from 17 km/h; after, sharp in every picture. The
car comes out of its garage in these runs, 25 km/h at most: band 2 was not seen, read the same way. The car's own
wheel is drawn before, as it was.

### A wheel on the ground stays where it lies (7 December 2026)

The author's look of 7 December 2026: a wheel put down on the ground still moved a little as the car came down off its
jack. A resting wheel's place was the clips' place worked out again every frame (`man_world_still`, `man_world_ex`):
the man's model on his anchor by the real car's hubs (`anchor_delta`, `Inst.delta`) and his node moved onto the real
hub near it (`man_fix`, "The clips' wheel in a man's hands"), so the car's hubs coming down moved the wheel lying by
them. Now (`crew_frame.c` `ground_keep`, `ground_from`): a wheel let go on the ground has its place in the world noted the
first frame it lies there, with the span that left it, and keeps it whatever the car, its height, its jack or the
men's delta do, until a hand takes it again; that hand takes it from there: an old wheel follows his node's motion
from where it lay (as it followed it from its hub), a new wheel goes from where it lay to his hands over 0.25 s
(`BLEND`), carried by his node's motion meanwhile. A new stop forgets the places; a stop that ends early keeps its own
(its wheels as they were). Test word `crewground`: each frame, each wheel lying on the ground in the journal
(`pitcrew: crew 0: ground: the old FL wheel at t=... lies at X Y Z, landed at t=...; the clips' place ... mm from it,
the car's FL hub at height ...`), and the frame a hand takes it (`... taken at t=... by whmfl at X Y Z, ... mm from
where it lay`). Checked (PC, Brianza_JR, `pitdrive`, the open-wheel set, two liveries, `crewground`): Green Panther's
car and BallRacing's: each of the eight wheels put down (the new ones while the car stood on its jacks, the old ones
from before its jacks came down until the men took them after it left) at one place in every frame it lay (the old
left front wheel through the jacks' descent: 51 and 62 frames, its hub 92 and 91 mm lower), where the clips' place,
before the track's ground sets its height, went up to 143 mm away (the new wheels' up to 2.4 mm); each taken again 0.0
to 0.1 mm from where it lay.

### A stop that ends early (26 November 2026)

**What the user saw** (PC, 26 November 2026, a practice of rF3 at Brianza_ItalianGP, nine stops): Escape during a
stop's service (the monitor, its instant replay, then Drive) put the car back in its garage, but the men stayed at their
posts around the empty stall, then vanished at once 16 s later, when the stop's state went back to 0. In the journal:
`pitcrew: crew 0 called at t=3248.59`, the service from 3,261.66 s (its release due at 3,299.75 s), the car in its
garage at 3,283.52 s (`pitobj: t=3283.52 stop=4 crew=1 on_car=1`), `pitcrew: crew 0 gone at t=3299.57`. In the same
session Escape on the approach (1,369.82 s) and the car in its garage after its release (2,605.93 s) sent the men back
on foot.

**The cause.** `crew.c` sent the men back only once the car had left the stall *after its release* ("The crew goes back
once the car has left": `v->now >= v->release`), or at the stop's state 4 *before its service*. A car taken off its
stall during its service met neither: its men played the service to its release around a car that was not there (the
wheels taken off and put back on an empty stall, the old ones laid at heights read from the car in its garage), and the
end of the game's crew (the state 0) dropped the instance at once (`crew_set` with nothing shown). That drop also ended
every stop cut by a new session (`crew_session_start`: `crew_set(0, 0)`; `ai_crews_reset` for the AI cars' crews), a
request given up (the state 0) and a lane left before the men were back.

**The rule** (the port's own: the game has no animated crew; its still crew keeps the game's rule, "The crew once the
player's car is placed again in its garage (the game's rule)"): a stop that ends before its men have walked back sends
every man still out back to the garage on foot, from where he stands, as after a departure, then gone once there. The
stop ends early (`crew_set`, the cut `Inst.t_cut`):
- before its service, at the stop's state 4 (the car placed in its garage: Escape on the approach; the request
  withdrawn in the garage or given up there, the stall missed; an AI car put away before its service: finished, retired
  at its stall's arrival, its garage stop): as before, by the cut now;
- during its service, when the stop's state is no longer 3 before its release: the car placed in its garage or on the
  grid (Escape; a race's Escape after the green, which retires the car), the AI's stop of the player's car left by
  Escape, an AI car's stop ended before its time, the service handed to the AI (below);
- when race.c ends it with men still out (`CrewView.ended`, `crew_idle` 0): the game's crew hidden (the stop's state 0:
  a request given up on the track after `Preparation[0]`, its withdrawal by the AI, the lane left, the lane's test), or
  a new session (`CREW_ENDED_SESSION`: Restart Race, the weekend's next session; the AI cars' crews too,
  `ai_crews_reset(1)`). A new race load still drops the AI cars' crews at once (the track's crews go with it), and so
  does a car no longer in the field (no place to walk back from).

Each man then (`seg_cut`):
- still in his garage idle (not out yet: `STAGGER`): he stays in the garage, gone;
- coming out (`Out`): his `Out` to its end, then back from his post;
- with wheels of the car to bring home (one in his hands, or lying where his steps put them): his walks home with them,
  one at a time ("The wheels brought home after a stop that ends early", below; until then a wheel man at his post with
  the new wheel played his `Cancel`, which begins with that wheel lying where his `Close` puts it down: it jumped there);
- any other step (the lollipop man's guide or hold, a man at his wheel with nothing to carry, the fuel man at the
  filler, a man done): `Back` from his pose then (blended over 0.25 s, `BLEND`, as any step);
- already on his way back: as he goes.

**Their ways kept apart** (9 December 2026, the port's own, `crew_early_end.c` `cut_waits`): a man at an idle when the
stop ends (a looping step: at his post, holding what he holds) waits there before his way home, in steps of 0.5 s up to
6 s: the shortest wait whose way (his hips every 0.1 s over 16 s, as his steps and their moves have them) keeps 0.6 m
from the ways of the men before him in the roles' order, else the wait that keeps the most room; a man in any other
step goes at once. The journal's line of the cut gives each wait (`... Ready then Back after 1.5 s`). Before it, an AI
car put in its garage at a race's end with the GT crew out sent all its men home at once from their posts, through each
other (the two tyre men down to 0.08 m apart).

From the cut the instance keeps the stop's own view (the stall, the service as it went, the car as it was served, its
wheels and filler: the men's places on the real car are frozen there, `real_frame`) and takes from each frame only the
clock, the drawing and the car's place: `man_clear` keeps the men out of the car parked in its garage (in `Back` and
`Cancel` too), but not while the car still stands at its stall (the service handed to the AI: they leave its side
first). The wheels: the car is drawn with all of its own (it was placed whole: `crew_wheel_carry` hides none once the
car is off its stall); an old wheel not taken off yet stays on its hub; a wheel in a man's hands goes back with him; a
new wheel not mounted is never counted as mounted; since 26 November 2026 every wheel taken off or carried out goes back
to the garage in a man's hands (below). A new session's clock starting again from 0 does not stop the walk:
it goes on on the stop's own clock (`Inst.clock_off`; `crew_hold`, an instant replay's pose, takes it off again).

**The car handed to the AI during its service**: since 26 November 2026 no early end: the AI holds the car at its
stall and the service goes on to its release, the men's work with it ("The player's car handed to the AI during its
stop: the service goes on (the game's rule)"). Only a car stopped more than 1.75 m from its stall's mark (its point R;
the service begins up to 5 m past it) goes on through the lane (`race_control.c` `ai_switch`: the state 3 then 2): `crew_show`
keeps the crew's call and the men go back from the car; if the AI then serves the car at its stall, that service is a
new call (its men out of the garage from then).

**Journal** (port tool, one line a case): `pitcrew: crew N: <why> at t=...: the men go back: <each man's step, then the
way he goes>`, the whys `the car taken off its stall 7.97 s before its release (the stop's state 4, the car's R 4.1 m
from the stall's mark, 0.0 m from its garage spot: in its garage)`, `the stop called off before its service (...)`, `the
service handed to the AI ...`, `the stop over (the game's crew hidden: the stop's state 0)`, `a new session (every car
placed in its garage)`; `pitcrew: crew N: the session's clock went back from 32.02 to 0.02 (a new session): the men's
walk back goes on on its own clock`; then, as before, `back in the garage at ...: gone` and `gone at t=...` (on the
stop's own clock).

**Test words** (port tools, `main.c`): `crewnext=S` (the weekend's next session S seconds after `crewescape` left the
car, as the monitor's NEXT SESSION, `race_next_session`) and `nextat=T` (the same at the session's clock T, at the
monitor); `recreplays` (Record Replays for the run); `pitstopgo` with `pitdrive=` (a stop/go of 10 s given with the
request, `race_test_pit_request`: the stop serves it alone); `crewpics=` now also takes its pictures at the monitor.

**Checked** (PC, `--Headless`, sound at 2 %, fresh copies of `runsmoke`'s profile, Brianza_JR, `drive log nopad steps=1
opponents=0 rfm=OWChallenge06.rfm`, practice unless "race"; before: `main` 18099ff with the test words only, built from
the same tree; the journals and pictures outside the repositories):

| Case (words) | Before | After |
|---|---|---|
| Escape during the service, the user's case (`pitdrive=60,0,0 crewescape=-8`) | the men at their posts working the empty stall until the release (59.32 s), then back; gone at once when the state 0 came first | back from 51.33 s, every man in the garage by 59.32 s |
| Escape at the service's start (`crewescape=-11.3`), just before its release (`-1`) | at their posts until the release | back from the Escape |
| Escape on the approach (`tomonitor=40`) | back on foot (the state 4) | the same, the wheel men by their `Cancel` |
| Escape after the release (`crewescape=1`); the stop as a whole | back once the car has left | identical |
| Request withdrawn in the garage (`cmd=Request_Pit@10,Request_Pit@20`) | back on foot (the state 4) | the same, with `Cancel` |
| Request given up on the track (`cmd=Toggle_AI_Control@5,Toggle_AI_Control@60,Request_Pit@70`) | gone at once at 220.04 s (the state 0) | back on foot, gone at 228.02 s |
| Stop/go served alone, Escape (race, `pitdrive=60,0,0 pitstopgo crewescape=-4`) | the lollipop man at his post until the release | back at once; the stop/go as a whole identical |
| Retired in the stall (race, Escape after the green during the service, `crewescape=-6`) | at their posts until the release | back from the Escape |
| Service handed to the AI (`cmd=Toggle_AI_Control@50`) | called again (gone from the car, out of the garage again), gone at once at the lane's exit | back from the car, all in the garage by 58.03 s |
| The AI's stop of the player's car, Escape (`cmd=Toggle_AI_Control@5 tomonitor=2461`) | at their posts until the release | back from 2,461.03 s |
| Restart Race during the service (race, `escmenu=32,0.3,2`) | gone at once | back across the restart, gone at 39.98 s |
| Next session after Escape (`crewescape=-8 crewnext=2`) | gone at once | the walk goes on across the session, gone at 59.32 s |
| The AI cars' crews at Restart Race (race, 5 AI, `aipit escmenu=78,0.3,2`) | five crews gone at once | each walks back, gone at 85.97 s |
| An instant replay during the walk back (`recreplays crewescape=-8 crewdrive=0.3 cmd=Instant_Replay@54`) | at their posts until the release | the walk frozen (the session paused), then on: the same times as without it |
| The session's end during a stop (`sesmins=1`) | the stop goes on (the game's) | identical |

The `pitobj:`, message and session lines are identical before and after in every case (the crew reads the stop only),
and so are the smoke's simulation lines. Pictures (a window, `pitdrive=60,0,0 crewescape=-8 crewdrive=0.3
crewpics=...`, the cockpit from the garage after the Drive): before, the men kneeling at the empty stall, standing at
their posts at the release; after, walking towards the garage 1 s after the Escape, all gone 8 s after it. Cost (`prof
pitcrew:`, a window, the stop as a whole and the user's case, before and after): poses 0.009 to 0.011 ms and draws 0.019
to 0.027 ms a frame either way (a few comparisons a frame more, and race.c fills the full view only while men of an
ended stop walk back).

**Left**:
- Done since (26 November 2026): a wheel a man had laid on the ground before the cut is fetched and carried home
  ("The wheels brought home after a stop that ends early").
- Done since (26 November 2026): the car handed to the AI during its service is served there (`ai_player.c` `pl_reset`
  measures its point R: "The player's car handed to the AI during its stop: the service goes on (the game's rule)").
- The real game has no animated crew: nothing to compare.

### The wheels brought home after a stop that ends early (26 November 2026)

**What the user saw** (26 November 2026, after "A stop that ends early"): a stop cut after a man had put a wheel down
(the new one his `Close` lays by the car, or the old one his dismount has just taken off) left that wheel lying there
until he was back in the garage; then it vanished with him. No clip picked it up: in the picture of the user's case 7 s
after the service's start (Escape at 3.68 s), a wheel lies on the stall's ground with nobody near it.

**The cause.** After the cut `crew.c` gave each man his `Back` (or `Cancel` at his post), and each wheel followed only
the `Carry` spans of the stop's plan: a wheel whose next span (the mount, the carrier's pick-up, the walk home) the cut
had left out stayed where its last span had left it, and was no longer drawn once its man was gone (its spans are
looked for among the men drawn). Two more flaws of the same family: `Cancel` was played for a man at his post with the
new wheel in his hands, but that clip begins with the wheel lying where `Close` puts it down (the wheel jumped there);
and a wheel carried while its man was moved out of the parked car's box (`man_clear`) did not move with him.

**What the pack's clips do** (read in `packs/pitcrew/`, the sets' WheelNode, hands and hips sampled at 10 Hz; the three
sets alike):
- a wheel man's `Back` (the F1 and stock-car sets: `wh*_r_*o_move_to_garage_*`; the GT set's gun man and carrier) begins
  standing at his post, his WheelNode lying on the ground where his dismount laid the old wheel; he steps to it, bends,
  takes it (the node leaves its place at about 1.9 s) and walks home with it;
- his `Cancel` (`wh*_r_*n_cancel_move_*`, the F1 and stock-car sets) is the same for the new wheel: it begins with the
  node where his `Close` put the new wheel down, and he picks it up at about 1.6 s;
- the GT set's carrier picks the new rear wheel up where the gun man laid it by the front with his `Pickup` (front not
  changed) or the start of his `Move`, and carries it to the rear; no clip of the GT set walks home with it from there,
  so his walk home with it is his `Back` from the moment its own wheel is up in his hands;
- `Out` (each man) carries a new wheel from the garage to his post, one hand on it.
No new animation was made: every gesture is one of these clips.

**The rule** (the port's own; `crew_early_end.c` `trips_plan`, `crew_steps.c` `seg_trips`, `crew_frame.c` `trip_object`): every wheel of the car a man had
taken off its hub or carried out when the stop ended goes back to the garage in a man's hands:
- a wheel in his hands then: he walks home with it, his walk home (`Cancel` for a new wheel when his set has one, else
  `Back`) played from the moment its wheel is up in his hands (`WHEEL_UP`, 0.30 m above where the clip took it), the
  wheel taken from where it is into his hands over `BLEND`; coming out of the garage with it, after his `Out`;
- a wheel lying where a step of the stop put it: the man whose next span of the plan would have taken it fetches it,
  with his walk home when that clip picks it up there itself (its node within `PICK_NEAR`, 0.30 m, of the wheel: the old
  wheel by `Back`, the new one by `Cancel`), else with that next step (the GT carrier's `Pickup` or `Move`) until it is
  up in his hands, then his walk home from there; the wheel lies where it is until the clip's node leaves its place
  (`WHEEL_OFF`, 2 cm), then follows his hands' motion from that moment;
- **two wheels or more for one man** (the F1 and stock-car wheel men between the dismount and the mount: the old wheel
  laid or in his hands, the new one on the ground; the GT carrier holding the new front wheel while the new rear one and
  the old front one lie by the car): **he makes one trip per wheel**, the one in his hands first, then in the order his
  steps would have taken them; between two trips he is in the garage a moment (`TRIP_GAP`, 0.5 s, not drawn), in his
  garage idle (`TRIP_IDLE`, 0.6 s), then out again by his `Out`, his hands empty. The choice: in the clips each man has
  the gestures of his own wheels at their own places only; another man (the lollipop man and the fuel man have their
  lollipop and hose in hand, the F1 wheel men their own two wheels, the GT gun man no clip that takes a wheel by the
  front) would have to slide to a wheel his clips do not reach. One man, one wheel at a time, is what the clips can show
  without inventing a gesture;
- **his place**: each walk is the clip's own, the man moved whole in the set's frame (`Seg.d0`, `d1`, the port's rule of
  "The men on the real car"): at the step's start by what puts the clip's hips where his are (no slide when it begins,
  the move blended with his pose over `BLEND`), then, for a step that picks a wheel up, smoothly to what puts the clip's
  wheel node on the wheel at the moment it takes it (over the clip's own approach); out again, his `Out` bent so that it
  ends where that step begins. He reaches the garage that far from the clip's path, and is gone there;
- an old wheel not yet off its hub (within 2 cm) stays on it; a wheel in the hands of a man already on his way home, or
  still in his garage idle, goes with him as before; a wheel put on its hub stays there; the car is drawn with all its
  own wheels (as before);
- a wheel carried while its man is moved out of a parked car's box goes with him, and a wheel he left lying stays where
  it lies (`man_world_still`: the spans' ends measured without that move).
Every value is read in the clips but `WHEEL_UP`, `WHEEL_OFF`, `PICK_NEAR`, `TRIP_GAP` and `TRIP_IDLE`, the port's own.

**Journal** (port tool): `pitcrew: crew N <role>: brings home the <old|new> <wheel> wheel (car's <wheel>) <in his hands|
from the ground>: [out again (his Out bent X m), ][<pick-up step> then ]<Back|Cancel> from its <s> s, moved <m> m,
<m> m at the wheel; ...` (the move at the step's start, then at the wheel), at the cut; then, as before, each wheel's
`in the hands of`, `taken away` and each man's `back in the garage: gone`. The AI cars' crews do the same (their journal
with `crewlogall`).

**Checked** (PC, `--Headless`, sound at 2 %, fresh copies of `runsmoke`'s profile, Brianza_JR, `drive log nopad steps=1
opponents=0` with `rfm=OWChallenge06.rfm` (the F1 set), `Panoz.rfm` (GT) or `NSCRS06.rfm` (stock car), practice unless
"race"; before: `main` 858e02e; the journals and pictures kept outside the repository, `captures/pitcrew_follow/`):

| Case (words) | Before | After |
|---|---|---|
| F1, Escape during the service, the user's case (`pitdrive=60,0,0 crewescape=-8`) | the new FL, RL and RR wheels left lying, gone at once at 56.2 to 59.3 s; the new FR one, at the start of its mount, taken by its man's `Back` onto the old wheel's place (two wheels in one man's hands) | each wheel man: the wheel in his hands (or the one his next step takes) home, out again for the other; the 8 wheels taken home, the last at 72.1 s |
| F1, Escape at the service's start (`crewescape=-11.3`), on the approach (`tomonitor=40`); the request withdrawn in the garage (`cmd=Request_Pit@10,Request_Pit@20`) | each new wheel, in its man's hands, jumps to where the clip he plays (`Back` or `Cancel`) begins, on the ground, then goes home with him | each man walks home with it (`Cancel` from where it is up in his hands) |
| F1, Escape just before the release (`crewescape=-1`) | the 4 old wheels home by `Back` | the same |
| GT, the men done (`crewescape=-8`) | the old FL wheel (whose `Back` is the carrier's) and the new RR one left lying, gone at 76.6 and 77.2 s | the 4 old wheels home, each by the man whose clip takes it (the carrier the front one, the gun man the rear one) |
| GT, early (`crewescape=-26`) | the new RR wheel left lying, gone at 56.9 s; the carriers' new front wheels jump to where their `Back` begins | each carrier three trips: the new front wheel in his hands, the new rear one (`Move`, then `Back`), the old front one: 6 taken home, the last at 82.1 s |
| GT, mid (`crewescape=-20`) | 5 home, the new RR wheel in its carrier's hands taken by his `Back` onto the old front wheel's place | 5 taken home, one at a time |
| Stock car, early (`crewescape=-12`) | the new FL and RL wheels left lying, gone at 61.9 s | 4 taken home (`Cancel`, `Back`) |
| Stock car, mid (`crewescape=-8`) | 6 home, the new FL and RL wheels in their men's hands taken by `Back` onto the old wheels' place | the new wheels home (`Cancel`), out again for the old ones: 6 |
| The AI cars' crews at Restart Race (race, 5 AI, `aipit crewlogall escmenu=78,0.3,2`) | the crews in their stops' work walk back by `Back` from their posts, the last gone at 86.0 s | each man brings his wheels home, two trips where he had two: the last crew gone at 101.0 s |
| The next session after Escape (`crewescape=-8 crewnext=2`); Restart Race during the service (race, `escmenu=32,0.3,2`) | as the user's case: 3 wheels left lying; at Restart Race the new wheels onto the old wheels' place | 8 taken home, the last at 72.2 and 55.0 s |
| The stop as a whole (`pitdrive=60,0,0`); a stop/go served alone, Escape (race, `pitstopgo crewescape=-4`) | | identical, line for line |

In every case the `pitobj:`, message and session lines are identical before and after (the crew reads the stop only),
and so are the smoke's simulation lines. Pictures (a window, `crewdrive=0.3 crewpics=...`, the cockpit from the garage
after the Drive): the user's case before and after, 3.5 to 22 s after the service's start (after: the men take their
wheels home, come out again at 12 to 14 s, bend to the wheels left by the car and carry them home, the stall empty at
22 s); the GT and stock-car sets the same; the F1 men walking home with their new wheels after an Escape at the
service's start.

**Cost** (`prof pitcrew:`, a window held to 60 frames a second by the run's own copy of the profile, `Max Framerate`; the
blocks with men drawn): the user's case, poses 0.030 ms and draws 0.050 ms a frame before, 0.030 and 0.048 after (the men
out longer: 13 blocks instead of 8); the stop as a whole, 0.033 / 0.081 ms before, 0.034 / 0.067 after. The walks are
planned once, at the cut (a few hundred node evaluations), and cost a frame what any step costs.

**Left**:
- A man's walk out again is his `Out`, whose hand carries a new wheel from the garage: out again his hand is empty.
- The GT set's carrier can have three wheels to bring home (about 30 s); a first walk that begins away from where its
  clip begins slides him up to 1 m over the clip's approach (the GT carrier's `Back` after his `Mount2`).
- The AI cars' crews are posed only near the camera: their walks were checked in the journal (`crewlogall`), not seen.

### PNG images in a crew set's models (26 November 2026)

glTF exporters (Blender's among them) write a model's images as PNG by default. Until then `crew.c` read a set's images
as DDS (`MSFT_texture_dds`) or JPEG only: a set exported that way loaded without its maps, its men white (journal
`pitcrew: set ...: an image is neither DDS nor JPEG (image/png): left white`).

- **The decoder** (`png.c`, written for the port; zlib, already in both builds, inflates the image data): the PNG
  specification's critical chunks (`IHDR`, `PLTE`, `IDAT`, `IEND`) and `tRNS`; every colour type (grey, RGB, palette,
  grey with alpha, RGBA) at every depth it allows (1 to 16 bits; a 16-bit sample keeps its high byte), interlaced
  (Adam7) or not, the five filters. The image data is inflated a row at a time, each row unfiltered against the row
  above and written as RGBA: only the picture and two rows are held. The other chunks are skipped (gamma, colour space:
  a glTF image is sRGB, read as it is stored); the chunks' CRC is not checked (the zlib stream's Adler-32 checks the
  data).
- **In the set** (`crew_load.c` `image_bytes`, `image_make`): a texture's `MSFT_texture_dds` source first (a DDS), else its
  own source, a PNG (by its signature) or a JPEG. A PNG is decoded by `png.c` and made as the drawing makes a decoded
  picture (`gfx_tex_rgba`: repeated, its levels made by halves when its sides are powers of two, as the Vita's
  `gfx_tex_file` makes a JPEG's; the PC's makes a JPEG's levels at any side); a DDS and a JPEG as before
  (`gfx_tex_file`). The team colours (`~Pit Crew Team Colours`) read a set's PNG map too: decoded, then halved to the
  coloured maps' side as a JPEG is (`image_reduce`). Only a set's maps: the game reads no PNG, and the port's readers of
  the game's files (`image.c`, the car's livery the crew's colours are taken from) are unchanged.
- **For a set's maker**: the maps in PNG, JPEG or DDS ("A set's format" above). A PNG or JPEG map takes 4 bytes a texel
  on the GPU (a third more with its levels), a DXT1 DDS half a byte: a set for the Vita keeps DDS maps (the pack's
  `crew_low.glb`: one 1024 x 1024 DXT1 map, 0.7 MB, 5.3 MB once a PNG).

**Checked** (PC, sound at 2 %):
- the decoder alone (a test program outside the repository, zig cc, `-Wall -Wextra`, the build's zlib): 260 PNGs written
  for the test (every colour type and depth, interlaced or not, a filter drawn at random for each row, the image data
  cut into `IDAT` chunks of 1 to 300 bytes, `tRNS` keys and palettes' alphas, a `gAMA` chunk skipped) and 21 written by
  Pillow (1-bit, grey, grey with alpha, RGB, RGBA, palette, 16-bit grey; its compression levels): every texel as
  expected; 400 damaged copies (cut short, bytes changed): refused or decoded, never a fault;
- the test sets (outside the repository; nothing of the pack changed): the pack's three sets, each image of their
  `crew.glb` and `crew_low.glb` decoded at its first level (Pillow's DXT reader) and written as PNG (RGB: the maps are
  opaque), the textures' `source` the PNG and the extension removed, as an exporter writes them (the stock-car set's
  `crew.glb` from 13.7 to 9.2 MB);
- before (`main`): the PNG sets' men white, 6 images "neither DDS nor JPEG" a set; after: no such line, the men drawn
  with their maps; against the DDS sets in the same run's words (Brianza_JR, `wseed=1`, the pictures at the same moments
  of the service): the same men, their texels within a few levels: 2.5 to 3.4 % of the picture's pixels differ (the
  men's), by 1.4 levels on average and 23 at most out of 255, the rest of the picture identical (a PNG's levels are made
  from its picture where the DDS keeps its own, and the GPU reads RGBA8 where it read BC1); the team colours' motif the
  same (the same regions, to the percent);
- the load: a set's maps 1 to 2 ms as DDS, 121 to 167 ms as PNG (the image data inflated: two 2048 x 2048 and three 1024
  x 1024 RGB maps and one 512 x 512 a set), and the team colours decode two of them again; a set loaded in 105 to 111 ms
  with its DDS maps, 259 to 305 ms with PNG ones (the three sets about half a second more, at the track's load only). On
  the Vita a set's light model has one 1024 x 1024 map (not measured on the console);
- the drawing: `prof pitcrew:` (a window held to 60 frames a second, the stop in view, 7 blocks of 5 s) poses 0.036 ms
  and draws 0.050 ms a frame with the DDS set, 0.039 and 0.053 with the PNG one (the same 32 men, 193 draws, 497,000
  triangles): the CPU's draws do not read the maps' format.

### A lollipop man in front of the garage (26 November 2026)

The stock-car set's chief holds his pit board over the stall's mark from the garage side of the car's nose, 5.4 m from
the centre line: his clips were made behind a pit wall ("The stock-car set and the stock cars"). Where a garage's front
is nearer, he stood inside it: at Brianza_JR, whose garages' front is 2.90 m from its stalls' centre line, in the door's
corner, half hidden by the garage's pillar (the user, 22 November 2026). The game has no animated crew: the rule is the
port's, and it comes from the stall's own geometry, never from a value per track.

- **The garage's front** (`race_capture.c` `crew_front_fill`, once a call, the player's crew and the AI cars' alike): from the
  stall's mark and axis (`track_pit`) and the side of its garage (its garage spot), 65 rays a quarter of a metre apart
  from 8 m ahead of the mark to 8 m behind it, 1 m above it, each looking across towards the garage up to 10 m (`crew.h`
  `CREW_FRONT_*`): the first face of the track's walls each meets (`track_collide`: the faces the cars collide with, the
  garages' fronts and pillars among them), in `CrewView.front`. Nothing of the simulation is read or written.
- **At a place along the stall** (`crew_frame.c` `front_near`): the nearest wall among the rays within `CLEAR_M` (0.35 m) of
  it; with no wall there, the line across the opening from the last wall behind it to the first one ahead (a door
  between two pillars), when they are at most 8 m apart (`DOOR_M`; the doors measured: 4.5 to 6 m); else none.
- **His post** (`post_reach`, at the set's load): the farthest joint of his body towards the clips' garage in the clips
  of his steps at the car (all but `Garage`, `Out`, `Back`, `End` and `Cancel`), and where it is along: the stock-car
  set's chief 5.90 m across, 0.13 m ahead of the mark; the open-wheel and closed-wheel sets' lollipop men 2.26 m, 0.70 m
  ahead.
- **The turn** (`front_turns`, once a call, a lollipop man only: the one whose board is over the mark): when his post's
  reach (on his anchor, `CLEAR_M` more for his body) is beyond the garage's front where that joint stands, he is turned
  about the mark (his anchor's place) towards the car's front, by the smallest whole degree that puts it in front of the
  garage's front there, and never so far that he would stand in the car's way out (across: the car's half width,
  `CLEAR_M` more). His pose stays the clips' and his board stays over the mark. The turn comes as his walk out of the
  garage (`Out`) takes him to the car and goes as his walk back (`Back`, `Cancel`) takes him home, by his share of his
  anchor's place (`home_weight`, by his hips' place in his clip); none in the garage (`turn_weight`, `model_walk`).
  Until 11 December 2026 it came by his walk's time: turned about the mark, his clips' places still in the garage swung
  forward by metres, into the men waiting there. A set may keep his reach a room short of the box's front
  (`crew.ini` `TurnAheadMax=<m past the real car's front>,<m short of the box's front>`: the GT set's board man
  `99,0.90`, `gt_board.py` `TURN_ROOM`, the far side's wheel men crossing there with their wheels).
  Every other man, and a lollipop man with room, keeps the clips' place, his model's matrix the same bits as before.
- **Journal**: `pitcrew: crew 0: the stall's garage front (65 rays, N us): ... m across at the mark, the nearest ...`,
  and for each lollipop man at his first pose `pitcrew: crew N chm: the garage's front at his post ... m across, his
  reach 5.98 m (+0.35): turned 65 degrees about the mark towards the car's front: his reach 2.45 m across, 5.46 m ahead
  of the mark, the garage's front there 2.86 m` (or `in front of it, as the clips have him`).

**The tracks** (the NSC06 at its stall, `pitdrive=35,0,0`, the chief's line):

| Track | The garage's front at his post | The chief |
|---|---|---|
| Brianza_JR, Brianza_ItalianGP | 2.90 m | turned 65 degrees: his reach 2.45 m across, 5.46 m ahead of the mark |
| TOBAN_LONG | 3.23 m (a door between two pillars) | turned 63 degrees |
| Montreal_GP (the garage on the car's left, the set mirrored) | 2.17 m (a door between two pillars) | turned 71 degrees: 1.73 m across, 5.68 m ahead |
| Chinese_GP | 4.13 m | turned 53 degrees |
| NAS_BritishGP | 5.45 m | turned 12 degrees |
| Nuer_EuropeanGP | 6.35 m | as the clips have him |
| Joesville_Speedway | 8.60 m | as the clips have him |
| Jacksonville500, Orchard_Lake_Oval, Mills_Long_rev, Barcelona_GP, Lienz_GP, S_Heights_Long, ESSINGTON_LONG | none (no wall within 10 m there, or a wall on one side only) | as the clips have him |

**Checked** (PC, sound at 2 %, the sets of `packs/pitcrew/`, `wseed=1`):
- Brianza_JR, the stock-car set (`pitdrive=35,3,0` and `6,0,0`): before, the chief inside the garage's front (behind its
  wall from the front, behind the pillar from behind the car), his board over the car's nose; after, coming out through
  the garage's front in his walk out (the clips' walk crosses its wall: "Left" below), then in front of it 5.5 m ahead
  of the mark, his board over the mark, the other men where they were; the 3D pictures differ around the chief only
  (0.17 to 0.31 % of the pixels); Montreal_GP (mirrored) the same, the chief out of the garage's door and in front of
  its pillars;
- Joesville_Speedway (its garages' front 8.6 m from the stall's centre line), the stock-car set: the chief `in front of
  it, as the clips have him`; the pictures at the service's start and 3 s into it identical pixel for pixel to `main`'s,
  but for the HUD's message box (its messages' lifetime is the wall clock's);
- the open-wheel and closed-wheel sets (OWChallenge06, Panoz) at Brianza_JR and at Joesville_Speedway: their lollipop
  men in front of the garage's front (`as the clips have him`), the pictures at the service's start and 3 s into it
  identical pixel for pixel to `main`'s at both tracks, but for that message box;
- the simulation: the smoke at 0 and 2 workers identical byte for byte to each other and to `log_ref_current.txt`; the
  harness 32 / 32 in float and with the PC's definitions (`wall` -222.82 and -222.40);
- the cost: the garage's front measured once a call in 1 to 30 us (65 rays, the tracks above); the turns made once a
  call (a lollipop man's 91 angles at most), and a turned man's matrix a cosine, a sine and a few products more a frame:
  `prof pitcrew:` at 60 frames a second, the stop in view, poses 0.035 ms and draws 0.048 ms a frame before, 0.036 and
  0.050 after (the chief now in that view: 32.2 men drawn instead of 31.2).

**Left**:
- his walk out and back follow the clips' path turned: at Brianza_JR the clips' own walk out already crosses the
  garage's wall ahead of its door (the door is behind the mark there), and turned it comes out of that wall a few metres
  ahead of the door, before he stands in front of it;
- the stall's frame is the measure: a car stopped off its mark (up to 1.5 m across, 5 m past it, the service's window)
  carries its crew with it, the turned chief too.

### The GT set's windscreen, air jack and damage crews (9 December 2026)

The `gt` set of `packs/pitcrew/` is made whole by the port's own generator, `tools/pitcrew/` (Python with numpy and
Pillow, MPL-2.0; `make_set.py --inputs <folder> --out packs/pitcrew/gt`): it reads only the MakeHuman mechanic (his
meshes on MPFB's `game_engine` skeleton, with its fingers) and the wheel gun, and computes everything else: every clip,
the props (pit board, fuel rig, hose and nozzle, visor, air-jack lance and hose, cloth, spray, drill, wrench) and
their maps' atlas, `crew.ini` (its moments: `Carry=`, `ReleaseAt=`, `UnplugAt=`, the jobs' below, read off
the clips it made) and `CREDITS.txt`. No clip, skeleton, prop or name of another game is in it. The set before it was
replaced whole; the `f1` and `stock` sets are unchanged.

**How the men move** (the generator's modules; each pose solved by two-bone inverse kinematics for the arms and legs,
the fingers closed round what the hand holds):
- walks and runs by the speed (`gait.py`: a walk below 2.4 m/s, a run with its flight above), started and stopped over
  two or three shorter steps, the feet planted (heel strike, roll, toe off), the trunk leaning into the turns with the
  head leading them, the arms swinging against the legs; the men run to the car when it stops and walk back;
- loads (`body.py`, `motion.py`): a wheel of about 23 kg held before the chest, the trunk leaning back over it, the
  knees softer; a nose or a rear wing carried by two men in step;
- the reach (`body.py` `_reach_assist`): a hand's target beyond the arm, the trunk leans, bends and turns to it, the
  hips go down on bent knees, then the weight shifts over the planted feet (the hips moved up to 0.20 m) and the hips
  bend forward at their joints, each step kept only if it brings the shoulders nearer without taking his trunk, head
  or knees deeper into the car (`car.py`'s outline, on its wheels and on its jacks) or a knee off the ground below
  0.10 m; what it adds is smoothed along each clip (`gt_set.py` `smooth_reach`, four frames each way), taken back
  towards the frame's own where the smoothing would put him in the car, then bettered where a hand still misses, so
  that no frame jumps from the next; a hanging hand keeps its wrist 0.19 m off the ground (his elbow bends);
- the trunk's mass (`secondary.py`): it lags as the man starts, overshoots as he stops, sways out of a turn, the head
  after it; breathing, weight shifting from foot to foot and glances while a man waits (`acts.py`); the gun's buzz in
  the wrist and the forearm while it runs, its socket turning the nut; a hand given a new target eases there over a
  quarter of a second, carried with the man (`motion.py` `smooth_hands`);
- each man his own way of moving (`style.py`): his stride, cadence, bob, lean, stance, leading hand and reaction drawn
  once from his role's name by the generator's own sequence (PCG64 seeded with the name's CRC-32), never `game_rand()`.

`tools/pitcrew/check.py` measures the clips the generator writes (the figures below); `preview.py` draws them for the
eye. Neither is shipped.

**Its inputs** (the folder `--inputs`, outside the repositories, kept by the maintainers): the mechanic made with
MakeHuman's MPFB in Blender from the community assets of the pack's credits (`packs/pitcrew/LICENSE.md`), exported as
`mech_pc.glb` and `mech_low.glb` (his meshes for the PC and the Vita, skinned on the `game_engine` skeleton) with
`rig.json` (its bones' rest), his parts' colour maps (`<part>_diffuse.png`, `helmet_mask.png`), and the wheel gun
converted from its model (`gun.npz`, `gun.json`, `gun_map.png`, `gun_mask.png`: "The wheel gun: a cordless impact
wrench in the team's colours").

**The crew of a GT stop** (16 men, `[Role]` 16 at most since this set), in the order of the stop (`TyresAfterFuel=1`):
- the board man (`Kind=Lollipop`): the pit board over the car's nose as it comes in, held through the stop, turned and
  lifted away at the release;
- the fuel man (`Kind=Fuel`), visor down: fuel first and alone, the car on its wheels (he waits a few steps from the
  car's rear quarter, through a stop without fuel too, out of the near gun man's and carrier's ways); with a build's
  fuel trolley ("The fuel trolley of a private build"), its boom and hose, else his own rig and hose;
- the windscreen man (`Kind=Screen`): while the fuel flows, from the car's left, a cloth rubbed in circles over the
  real windscreen row after row, from its near edge in as far as he reaches, his other hand flat on the A-pillar's foot
  (before the author's third review below, a long-handled squeegee); he steps back before the jacks;
- the air-jack man (`Kind=Jack`): behind the car once it stands, his lance pushed into the car's coupling as the game's
  jacks lift it (once the nozzle is out), left in it while the car is up (he waits behind the car's far corner, out
  of the rear damage crew's way), pulled out at their last drop;
- two men a side (`Kind=Gun`, `Kind=Carrier`, "Two men a side"): the front wheel, then the rear; the gun man kneels
  ahead of the hub and the carrier stands behind it (their hips 0.6 m apart at least); the gun man lays his gun down,
  pulls the old wheel off by its tread's near shoulder (his hands about 50 degrees over its middle) and lets it down
  flat at his side (it drops the last 0.28 m from his hands), the carrier brings the new one from where it lies flat
  at the garage line, puts it on the hub, his palms slid to its outer face to push it home, and holds it there while it
  is screwed; the carrier takes the old front wheel home, the gun man the old rear one;
- the damage crew of each end (`Kind=Body`), when the game's repair has pieces of that end to put back: the old piece's
  man (`Job=Old`) undoes its fasteners (a nose's: a shuffle sideways to each), takes it off, lays it down out of the
  way and comes back to screw the new one, then takes the old one home; the new piece's two men (`Job=New`, `Lead=1`
  the one whose hands carry it) bring it out of the garage in their hands, lay it down beside the stall, lift it once
  the old one is clear, fit it and hold it while it is screwed;
- the corner men (`Kind=Corner`, one a side), when the repair mends the suspension: kneeling beside the front of the
  front wheel's arch (the near one along the car facing its back, the far one facing it; the wheel's gun man kneels
  ahead of the hub behind him), a long socket wrench in through the arch's opening onto the lower arm's joint, his other hand
  flat on the wing, from the car's stop until the repair is done or the jacks rise.

**The car's own pieces in their hands** (`crew_jobs.c`, `race_capture.c` `capture_crew_pieces`). A piece of the car the
damage crew replaces is one of its detachable pieces (the front and rear wings and the `DEBRIS` pieces, physics bits
4 to 17) across the car's middle (its middle within 0.45 m of the car's axis) at one end (within a quarter of the
wheelbase of an axle): its body's own model is drawn there, with its livery, as the pieces knocked off are ("Detached
parts and objects (the game's rule)"); nothing of a car is in the set. The pieces of a stop are those knocked off or
hanging from the call until the service starts; an end's men come only when the repair (the pit menu's `DAMAGE` line)
has some of its pieces.
- the new piece is in the lead's hands from the garage until his fit (`FitAt` in his `Go` clip; over its last 0.3 s it
  goes from his hands onto its place on the car), then on the car;
- a hanging piece is taken off the car by the old piece's man at `GrabAt` (his `Plug` clip), laid down beside the
  garage and left there: he walks home beside it, his hands free, and it stays drawn there through his `Back` and his
  `End` (before, 15 December 2026: he took it up again on his way home and stood in his `End` with nothing drawn in his
  arms); the car's own hanging piece is left out of its drawing from then;
- the game's repair is unchanged: the player's car is mended at its service's end (`service_repair`), an AI car at its
  service's start (`phys_ai_repair`); until the men fit its piece, an AI car's mended piece is left out of its drawing
  and its old piece drawn on the car for them to take off. A remote car of the multiplayer gives no repair: no damage
  crew comes.

**Their places on the real car.** `Anchor=Screen`: the set's windscreen (`[Set] Screen=`: its middle, normal, width,
length and bulge) on the real car's (the windscreen the wipers are deduced from, `~Rain Windscreen`, measured on its
model: `spin_body_windscreen`); the cloth's face and the free hand (`Glass=`) are laid on the real glass, across and
up it in proportion (the cloth turned as the real glass is from the clips', its face never under it), each arm bent
by two-bone inverse kinematics (the free hand at most 0.25 m), fully while the clip has them on its glass, not at all
once they are 12 cm off it (the windscreen man's points below, "The author's review of the set"). Without that measure (the Vita: no `~Rain Windscreen`), the front wheels'
middle moves him and his clips' own hands are shown. `Anchor=Jack`: the lance's coupling (`[Set] Jack=`) as far inside
the real car's back as in the clips' car (`Back=`). The fuel man (`Kind=Fuel`, `crew_jobs.c` `filler_reach`): his anchor
puts the clips' plug on the real filler along the ground; at another height (a lower car), the nozzle's tip and the
hose's end near it go onto the real filler (at most 0.5 m), his hands holding it go with it by two-bone inverse
kinematics (at most 0.35 m), and a lower filler brings his hips down on bent knees (45 % of the drop, at most 0.16 m,
his feet kept where they stand: `[Set] LegL=`, `LegR=`) and his trunk forward (up to 0.45 radian); fully while the clips
have the nozzle within 10 cm of their plug, not at all once it is 60 cm from it (his walks). A gun man (`Kind=Gun` in
a set with `LegL=`, `LegR=`, `crew_jobs.c` `gun_reach`): his anchor puts the clips' gun at its contact on the real nut
along the ground and lowers him within his feet's room; the rest of a hub's height other than the clips' (at most 0.15
m) moves the gun, his hands holding it with it (`hands_with_tool`, the fuel man's rule) and his trunk leant towards a
lower nut (his hips kept: he kneels); fully while the clips have the gun within 5 cm of its contact, not at all once it
is 30 cm from it. A damage crew's men: the middle of the pieces of their end (`[Set] PieceFront=`, `PieceRear=`) on the
real ones'.

**Their times** (`crew_jobs.c`; the clips at the set's own speed, `[Set] Pace=1`):
- the air-jack man: `Go` once the car stands, `Plug` so that the lance is in (`PlugAt`) at the first jack's rise (he
  then lets go of it and steps aside), `Fill` while it is up, `Unplug` (back to it) so that it is out (`UnplugAt`) at
  the last drop; no tyre changed, he stays at his post;
- the windscreen man: `Go` once the car stands, `Fill` (his cleaning loop, one round at least) to the fuel's end, ended
  before the first jack's rise and the release, `Unplug` (his tools off the glass at `OffAt`); a stop without fuel (an
  AI car's tyres alone) leaves no time for the glass before the wheel men come: he waits at his post (ahead of the
  car's nose, inside the line the far side's wheel men walk on, where he also goes back to after the glass) until the
  car has gone;
- a damage crew: the old piece's man's `Go` (undo) once the car stands, `Plug` (take off, `ClearAt` clear of the car),
  `Fill`, `Unplug` (screw, `ScrewedAt`); the new piece's men's `Go` once the old one is clear (`LiftAt`: their lift),
  `Fill` (holding) until it is screwed, `Unplug` (step back); one such round a piece of the end, the next one's men
  home (`Back`) and out again with it (`Out`) while the old piece's man waits at the car, as many rounds as end within
  the game's repair time (the last one taking the rest of the pieces); the front's and the rear's crews at once ("The
  author's second review" below); every gesture at the set's pace, up to 1.5 times faster to be screwed within the
  game's repair time;
- the corner man: `Go` once the car stands, `Fill` through the repair's time, `Unplug` (back to where he waited) before
  the first jack's rise; his wheel's gun man stays at his post until the corner man has left it (`jobs_corner_clear`),
  the two taking turns at that wheel.
With `~Pit Crew Sets The Minimum Stop`, the jacks wait for the air-jack man's lance and, for a repair of the
suspension, for each corner man to have done one round of his work and to be clear of his wheel for its gun man; the
release waits for the damage crews' work (`crew_min_stop`: `jobs_lift_ready`, `jobs_repair_need`); off, they are
squeezed into the game's times. The crew still writes nothing to the simulation.

**New `crew.ini` keys.** `[Set]`: `Pace=` (the gestures' speed, in place of `~Pit Crew Closed-Wheel Pace`), `Screen=`,
`Jack=`, `Back=`, `PieceFront=`, `PieceRear=`, `LegL=`, `LegR=` (thigh, shin, foot, as `ArmL=`). `[Role]`:
`Kind=Screen|Jack|Body|Corner`, `Anchor=Screen|Jack`, `Glass=<node>,<node>` (points under a hand laid on the real
glass), `Piece=Front|Rear`, `Job=Old|New`, `Lead=1`, `PieceNode=<node>` (where the car's piece is drawn), and the
moments `PlugAt`, `OffAt`, `GrabAt`, `ClearAt`, `LaidAt`, `PickAt`, `ScrewedAt`, `LiftAt`, `FitAt` (seconds in the
step's clip).

**Journal** (port tools): `pitcrew: crew 0 nearest men <role> (<step>) and <role> (<step>) <d> m apart at t=...` when
two men out of the garage are nearer each other than 0.8 m (their hips on the ground), and again each time those two
come 5 cm nearer.

**The men's anatomy** (9 December 2026; `tools/pitcrew/anatomy.py` the measures, `limits.py` the solver's choices,
`check_anatomy.py` the check). Every joint of every frame the generator writes, and every pose the game draws, is
measured against a human's range of motion, and the limbs against one another:

| Joint | Movement | Range used (degrees) |
|---|---|---|
| Shoulder | extension (arm back) / across the body | 60 / 45 |
| Shoulder | rotation, external / internal | 90 / 90 with the arm low, 70 from 90 degrees of elevation |
| Clavicle | elevation / depression, protraction / retraction | 30 / 10, 30 / 30 |
| Elbow | flexion / hyperextension, sideways | 150 / 5, 5 |
| Forearm | pronation / supination | 80 / 80 |
| Wrist | flexion / extension, radial / ulnar deviation | 80 / 70, 20 / 30 |
| Hip | flexion / extension, abduction / adduction, rotation | 120 / 30, 45 / 30, 45 each way |
| Knee | flexion / hyperextension, sideways | 160 / 5, 5 |
| Ankle | dorsiflexion / plantar flexion, inversion / eversion | 45 / 50, 35 / 15 |
| Ankle | the foot turned on the shin | 10, and 30 more as the knee bends to 90 degrees |
| Toes | extension / flexion | 70 / 40 |
| Spine (pelvis to chest) | flexion / extension, side, rotation | 80 / 25, 35, 45 |
| Neck | flexion / extension, side, rotation | 45 / 45, 45, 60 |

Sources: the American Academy of Orthopaedic Surgeons' table of average ranges (Greene and Heckman, *The Clinical
Measurement of Joint Motion*, AAOS 1994) for the shoulder, elbow, forearm, wrist, hip, ankle, toes, spine and neck;
the shoulder's rotation measured in its plane of elevation as the International Society of Biomechanics recommends (Wu
et al., *J. Biomech.* 38, 2005, 981-992), its internal rotation the AAOS's 70 at 90 degrees of abduction and more with
the arm low; the knee's 160 degrees and the ankle's 45 of dorsiflexion of a full squat, the weight on the foot, from
Hemmerich et al. (*J. Orthop. Res.* 24, 2006, 770-781); the tibia's rotation on the foot growing as the knee bends
(Kapandji, *The Physiology of the Joints*, vol. 2). A value counts as out past half a degree.

The limbs are capsules narrowing along their length (upper arm, forearm, hand, thigh, shin; radii from the mechanic's
own skin), the trunk elliptic cylinders round the pelvis and the spine's bones (the skin's 5 to 95 percentiles, 0.9 of
them for the suit's folds), the head a sphere: an arm against the trunk, the other arm and the legs, a leg against the
other, a hand or forearm against the head. A penetration counts past 1 cm.

The solver keeps the poses within them: each elbow and knee placed on its circle round the limb's line where the joint
ranges, the other limbs and the trunk agree best (36 candidates, the cost of an excess and of a penetration squared),
along the clip without a jump (a Viterbi path, the knees chosen first, then the clavicles and the elbows on the legs as
they are); the clavicle turned up or forward when the arm cannot keep within its ranges from where it is; the hand and
the foot turned back within the wrist's and ankle's ranges, the forearm's twist shared by its two ends (the rig has no
twist bone); a hand still into the body moved out of it. The run time's reach (`crew_jobs.c` `limb_reach`) is a
two-bone reach with the clip's own elbow or knee as its pole (out and down, forward, when the clip holds the limb
straight), its bend within 3 to 148 degrees (158 for a knee), the lower bone turned about its hinge only; a target out
of reach bends the man at the spine's node first (`reach_lean`), never the arm past its length.

**Evidence** (9 December 2026, before the author's review; the figures after it: "Evidence after the review",
below):
- the clips (`check.py` on the set written, 16 roles, 181 clips, 868 s of motion): over 2053 stances the planted foot
  slips 6.3 mm at most (95 % under 2.6 mm, 0.8 mm on average); heel strike in 367 of the 721 landings of the walks and
  runs, toe off in 409 of their 722 lifts; no knee bent backwards (0 of 52,464 leg frames); the lowest skinned point 5.2
  mm under the ground, no clip below 10 mm; walk or run by the speed in all 66 walking or running clips, 10 of the 16
  men run out and none runs back; in the turns the trunk leans into them in 1,310 of 4,007 frames and the head leads in
  2,418; the free arm against its side's leg (correlation -0.61 on average); the two men of a piece in step (the nose's
  12 and 10 steps, the rear wing's 11 and 9, at most 0.30 s apart); 42,956 hand targets, 99.9 % within 1 cm, 39.4 mm at
  worst (two frames of the far gun man's walk home rolling the old wheel); the body at most 8.9 mm inside the reference
  car (the windscreen man's, as he goes to the glass) and the gloves 7.5 mm (the new nose's second man as he holds it);
  the gun's buzz 20.9 and 21.3 mm in the wrist, 20.9 and 25.1 mm in the forearm (rms of the second difference; still:
  0.0 to 3.1 mm), its socket 3 turns; the men's walks cross 24 times out and 11 times back, never less than 1 s apart;
- in the game (Brianza_JR, `pitdrive=60,0,0 fuelat=8,8 crewlogall`, the build with the fuel trolley): Lienz2006's
  Axian_31 with its nose and rear wing knocked off (`plpart=0.8,0.3,-1.35,25000,1 plpart2=0,0.7,1.8,9000,2`): the
  service from 29.33 to 74.52 s (45.19 s, the game's repair, as on `main`), the fuel from 36.28 to 38.53 s, the front
  jacks 39.47 to 51.17 s and the rear ones 40.77 to 56.67 s; both damage crews out with the car's own nose and rear
  wing, the pieces back on the car as they fit them; the nozzle's tip on the real filler (0.63 m high, the clips' 1.02
  m) 6 mm from it along the ground and 2 mm under it, the fuel man 2.4 cm lower on bent knees; the Panoz ALMS_15: the
  service 28.98 s, the fuel from 6.0 to 9.5 s after its start, the jacks from 10.4 s, the nozzle 4 mm from its filler
  (0.80 m high) along the ground and level with it, the nearest two men 0.63 m apart (a gun man and his carrier); an AI
  car's stop without fuel with its nose knocked off and the crew mirrored (`opponents=1 aipit aipart=0.8,0.3,-1.35,25000
  crewmirror watchcar=0`, the camera on that car: an AI car's crew is posed, and measured, only near the view): 21.93
  s, the nose's crew out, the fuel man waiting at his post more than 0.8 m from every other man;
- the cost (`prof pitcrew:`, PC, the Axian's stop in view, 1280 x 720): before (the set it replaced) 21.2 men drawn a
  frame on average, 297,050 triangles, poses 0.065 ms and draws 0.038 ms a frame; after 51.8 men, 647,567 triangles,
  poses 0.041 to 0.090 ms and draws 0.083 ms (the Panoz's stop without damage: 28.6 men, 0.075 and 0.050 ms). The
  Vita, in Vita3K (the Panoz's stop, `rfm=Panoz.rfm veh=ALMS_15.veh opponents=0 pitdrive=60,0,0 fuelat=8,8`): the set
  read from `crew_low.glb` (7.0 MB) in 301 ms, 16 roles, 65 bones, 181 clips, 91 chunks, 65,494 triangles for the
  whole crew (3,756 a man; the PC's 11,132 and 89 bones, 30 of them the fingers'), without the fuel trolley; its stop
  as on the PC (the nozzle 4 mm from the filler, level with it); 11.2 men drawn a frame, 49,179 triangles, poses 0.232
  ms and draws 0.364 ms (the emulator's processor, not the console's; on the console, from the open-wheel set's cost
  above, about 2.1 ms of the GPU for the whole crew in view); the heap 81,511 KiB in use after the track's load (the
  crews' in it) and 85,167 KiB driving, of 131,072, but its top reached 131,068 KiB during that load (+6,644 KiB, from
  124,424 since the menus' showroom car), nothing refused;
- the simulation: the smoke at 0 and 2 workers `f7f077e0a266`, the rain `701f7709247f`, the harness 32 / 32 (`wall`
  -222.82 and -222.27), as on `main`.

**Left** (before the author's review; what is left after it: "Left after the review", below):
- the gun men are moved to the real hubs along the ground only: on a car whose hubs are lower than the clips' (the
  Axian's 0.34 to 0.39 m high, the clips' 0.44 m) the gun stays above the nut (2 to 7 cm there; the Panoz's 3.5 to 8
  cm);
- men nearer each other than 0.6 m in the game: during a suspension repair, the far corner man and the far gun man
  kneeling at the same wheel (0.26 m: the corner man works before the jacks rise, the gun man waits there); on the
  Axian, whose body is shorter than the clips' car, the rear carriers and the rear wing's men once it is fitted (0.52
  and 0.54 m); the old piece's man screwing the new nose or rear wing and its two holders (0.55 to 0.58 m); after the
  release, a gun man and his carrier walking home (0.58 m);
- an AI car's stop without fuel: the windscreen man still goes to the glass, and on that car he is 0.35 m from the far
  gun man kneeling at the front wheel as he steps back from it; keeping him at his post instead was tried and is worse
  (the far carrier passes him at 0.16 m with the new wheel): he needs a waiting place of his own for a stop without
  fuel, out of the carrier's way; before the service, the far carrier walking out passes him at his post at 0.49 m;
- a stop called off with the crew out (an AI car driven into its garage at the race's end): the men moved out of the
  parked car on their way home pass each other down to 0.08 m;
- the Vita: the heap's top at its limit during the track's load with this set (above); a lighter `crew_low.glb` (fewer
  keys in its clips) would give the margin back (done: its top 126,076 KiB after the review, below `main`'s, "Evidence
  after the review"); the console's own times are estimated.

**The author's review of the set (9 December 2026, evening)**, point by point:
- the windscreen man (`gt_screen.py`; `crew_jobs.c` `glass_reach`, `squeegee_onto`, `squeegee_out`, `glass_target`):
  the squeegee is held in his fist turned about the palm's normal (`props.py` `SQUEEGEE_FIST_TURN_DEG`; 30 degrees at
  this review, 70 since the second review below: held square across the fist, the glass's far side asked of his wrist
  more deviation than it has, his solved hand stayed within its ranges and the clips' edge ended 0.3 to 0.4 m under the
  glass). Each wiping frame moves his hand until the edge, as his wrist holds it, lies on the glass (`edge_onto`, the
  hand's orientation asked as the wrist took it); his place and lean at each pass are the second review's
  (`column_base`); the moves onto the glass and off it are made over it (the edge lifted 0.20 m over a column's top:
  `lifted_at`); he carries the squeegee at his side on his walks (`carry_at_side`); a frame whose squeegee or arm would
  still be inside the car (its body or its glass: `car.py` `GT.body_depth`) has his hand raised out of it (`off_body`).
  At run time
  the squeegee is carried from the clips' glass onto the real one: its edge at the same place across and up it and as
  high over it, never under it (6 mm out), turned only as the real glass is turned from the clips' (before, its handle
  was aimed again at his shoulder, an orientation his wrist could not take); that place is kept whatever his trunk does
  next (his lean towards the cloth hand had taken the edge 0.4 m into the glass), his trunk bends only for what is
  beyond where the clips have his hand (`reach_lean`), and where his arm falls short and leaves the edge in the glass
  his hand is moved out along the glass's normal, then the squeegee turned in his hand (`squeegee_out`, three rounds at
  most); the clips' glass's bulge is read as the generator makes it (across it only). Checked frame by frame
  (`crew_checks.c`: every bone, the squeegee's edge and its middle against the real glass within its span);
- a piece lost whole (`gone`, nothing hanging): nothing to take off, but its old piece's man comes out all the same
  and fastens the new one once its men have fitted it (11 December 2026: before, he stayed in the garage and the new
  piece's men held it for his screwing time with nobody screwing it, the author's GTPC stop at Brianza);
- the old piece (`gt_body.py` `make_old`): carried into the garage and laid down inside it, behind the men's way out
  (the old piece's man's `clear` moment: once he is 1.2 m from where he took it, the car's way is free of him);
- the car's way in (`crew_checks.c`): every man and object, frame by frame, from the call until the car stands,
  against its half width and 0.3 m more, from 4 m behind its tail to 0.8 m ahead of its nose; the men wait at the box's
  edge; the board man's post 1.1 m ahead of the nose (was 0.95: his forearm 6 cm into that margin as he guided the
  car);
- the fast lane: never a man, a prop or a piece past its edge (the edge read from the track's pit lane: Brianza_JR
  3.05 m from the car's middle, Mills_Short 4.42 m);
- the car's way out: from the release until the car has left its box (or 5 s after the release when it does not
  leave, a test), ahead of its nose from its near side outwards and 0.5 m beyond its far side; the near front's old
  wheel is let down 2.15 m from the car's middle (was 1.86: 0.20 m into the way ahead);
- several pieces: at this review the second end's crew waited for the first's; since the second review (below) the
  front's and the rear's crews work at once, and an end's pieces are replaced one after the other, each trip whole;
  the stop's length stays the game's (its repair time), lengthened only by `~Pit Crew Sets The Minimum Stop`;
- the turns (`motion.py` `pivot`, `turn_profile`, `stepping_feet`; `gait.py` `_Yaws`): a turn on the spot is made in
  steps, each foot lifted and set down turned, the yaw eased in and out (330 degrees a second at most, 220 carrying),
  the hips, trunk and head leading by a share; a walk's facing follows its curved path at the same rates; orientations
  are interpolated as quaternions (`slerp`); a foot getting off its toes (a knee off the ground) or onto them is turned
  flat in the first half of its step, or onto its toes in the last, and lifted 8 cm more (its toes no longer swept
  through the ground: the near gun man's 0.42 m slip as he rose from his knee); a hand's or the neck's or a foot's turn
  faster than 20 degrees in a frame is spread over the frames round it (`gt_set.py` `despike`), the forearm's twist
  unwrapped along a clip (`limits.py` `Guard.track`). `check_motion.py` measures the root's turn rate and angular
  acceleration (empty-handed and carrying) and every joint's on its parent; no motion capture was used (none was
  downloaded);
- the fuel trolley (every PC build of a release): the GT fuel man takes the nozzle from the trolley's rest, its hose
  from the trolley, and puts it back; without the trolley (the Vita, a build without it), his own rig.

**Evidence after the review** (9 December 2026, the set written again: `check.py`, 16 roles, 181 clips, 949 s):
- the clips: the men's facing turns at 324 degrees a second at most empty-handed and 276 carrying (16 frames past 250,
  of 28,659), its angular acceleration 3,030 and 2,215 degrees a second squared (3 frames past 2,500); over 2,691
  stances the planted foot slips 3.1 mm on average, 95 % under 13.2 mm, 254 mm at worst (the near gun man turning on
  his knee to the second wheel); no knee bent backwards; 94.7 % of the 47,247 hand targets within 1 cm (95 % within
  13.3 mm: the hands kept within the wrists' ranges miss their targets); the body at most 18 mm inside the reference
  car, the gloves 36 mm (the windscreen man's left hand on the wing); 697 of the 28,659 frames have a joint out of its
  range (the far carrier's shoulder lifting the new wheel onto the hub, the near gun man's wrist on his gun, the
  windscreen man's shoulder at the glass's near side), the far carrier's upper arm up to 128 mm into his chest as he
  lifts the wheel (168 frames past 10 mm);
- in the game, from above (`pitdrive=60,0,0 fuelat=8,8 crewlogall`, 5 opponents passing in the fast lane, the Axian's
  nose and rear wing knocked off): Brianza_JR, the service 47.51 s (the game's repair), the rear wing's crew out of the
  garage once the nose's are back in it; Mills_Short likewise: no man, prop or piece in the fast lane, nothing in the
  car's way in, nothing through the windscreen; GTPC's Jaguar (the fuel 111 s, the windscreen man at the glass all that
  time), with its crew as made and mirrored: nothing in the fast lane, the way in or through the glass, the squeegee's
  edge on the glass over 61 to 63 % of its width and 86 to 87 % of its height; the Axian without damage: on it over 53
  % and 86 %;
- the fuel trolley: on GTPC's Jaguar the nozzle taken from the trolley's lid, on the filler (0.82 m high) 3 mm from it
  along the ground and level with it, put back on the trolley after the fill; the same on the Axian with the crew
  mirrored (its filler on the other side); a build without the trolley: his own rig, as before;
- the poses the game drew (`crewposes`, `check.py --poses`): the Axian's stop with damage 2,606 of 33,460 frames with
  a joint out of its range (before the anatomy's work 24,206 of 47,904), the Panoz's 2,336 of 28,172 (before 18,595 of
  24,344);
- the Vita, in Vita3K (the Panoz's stop, the VPK built with the trolley): after the track's load 79,045 KiB of the heap
  in use and its top 126,076 KiB (`main`: 76,421 and 131,004), driving 82,722 and 128,636 (`main`: 80,044 and 131,068);
  `crew_low.glb` 5.4 MB, read in 270 ms.

**Left after the review**:
- the car's way out: the far side's old wheels lie beside the car's far side (0.4 m into the 0.5 m kept clear there as
  it turns out), and the far carrier steps back into it after the release (0.24 m); laying them further out needs room
  the narrowest lanes do not have (Joesville's edge 2.23 m from the car's middle);
- the anatomy's frames out of range above, the far carrier's arm in his chest as he lifts the new wheel, the near gun
  man's foot slipping as he turns on his knee; the windscreen man's hand near his helmet on the glass's near side;
- a damage stop leaves the windscreen man little time at the glass (his cleaning ends before the first jack's rise and
  starts once the nose's men are clear);
- no motion capture: every movement is the generator's.

**The author's second review (9 December 2026, night)**, point by point:
- two repairs at once (the author's rule): a piece of the front and one of the rear are replaced together, each end's
  crew from the call (`crew_jobs.c` `body_stop`); the pieces of one end one after the other, each trip whole (taken
  off, laid in the garage, the new one fetched, fitted, screwed): `crew_job_rounds` gives each piece of an end its
  round (four at most, the last taking the rest), `body_rounds` times them (the next round's old piece's man once he
  has screwed the last piece, its new piece's men once home from the last one and out again with the next piece), and
  `body_times` keeps as many rounds as end within the game's repair time (`repair_t`) with the old piece's man done at
  the car a second before the release (`body_late`), the last one taking the rest of the pieces, its gestures up to
  1.5 times faster: the stop's time stays the game's. The old pieces laid in the garage
  stay there while their man takes the next one off (`JobStop.laid`); each step of a man's plan carries its round
  (`Seg.round`) for the pieces in the men's hands (`end_pieces`). The journal says each end's pieces and rounds
  (`damage crews:`);
- a new piece's two men wait for the car, and walk home, where the clips have them whatever the car; only their work
  goes where the real piece is, their move onto it growing over their walk to the car and shrinking over their walk
  home (`crew_frame.c` `piece_weight`; before, their whole day was moved: on the Axian, whose rear piece is 1.3 m
  nearer its middle than the clips' wing, the rear wing's men crossed behind the car through the air-jack man); the
  old piece's man likewise: his move onto the real piece grows over his walk to it (`ReachAt`), shrinks as he carries
  the old one into the garage (from `OffAt` to `LaidAt`) and after he has screwed the new one (`ScrewedAt`), and the
  old pieces lie where he laid them (`old_weight`); his way into the garage passes 0.9 m behind where the new one's men
  wait with the next piece (`End.old_way`);
- the windscreen man (`gt_screen.py`): his hand never above his shoulder; his feet outside the car's side (1.30 m from
  its middle at least) at every pass, his place and his lean computed so that his shoulder is the squeegee's 0.75 m
  and his arm's 0.50 m from the pass's middle (`column_base`), the far passes reached by bending over the car (0.60
  radian at most), not by raising his arm; the handle in line with his forearm (`handle_aim`, the fist's turn 70
  degrees: `props.py` `SQUEEGEE_FIST_TURN_DEG`); his free hand on the glass only when he leans over it (0.25 radian);
  between passes the blade flicked out to his right hip (`flick`), wiped in the cloth he holds across his belly, and
  carried back over the car (its hand's arc 0.10 m); on his walks the squeegee at his side, pointing back and down
  (`carry_at_side`); nothing of him or of it inside the car (`off_body`: the body's depth with its glass);
- the joints' ranges and the limbs through one another (`tools/pitcrew/ranges.py`, the solved clips' last pass,
  `gt_set.py` `_solve_one`): each frame with a joint past its range (`anatomy.LIMITS`, 0.25 degree inside it) or a limb
  more than 8 mm into another part has the bone turned by the least turn that puts it right (a search along three
  axes, a hand's move and still more a foot's counted against it); an arm or a leg first by its swing about the line
  from its root to its end (the hand or the foot kept); three passes. The far carrier's arm in his chest came from his
  pose at the hub (his arms across his chest): he now faces the hub and his hands lie along the wheel's face
  (`gt_wheels.py` `mount`);
- the feet: the near gun man turning on his knee to lay the old wheel down had his tucked toes swing across the ground
  with his shin; his kneeling leg's foot is now lifted 4 cm as his hips turn (`gt_wheels.py` `knee_lift`) and set
  down again as he turns back. A man who picks a wheel up from where he stands, turned away from it, turns to it on
  the spot first, step by step (`pick_up`: the near carrier turned 146 degrees as he went down, on a planted foot);
- the car's way out (`gt_wheels.py`): the far side's old wheels are let down beside the gun man, then shoved out by
  his right palm (his left hand on his knee) and slide on to 2.35 m from the car's middle (`push_out`; both hands
  pushing it along had his left arm across his chest and out of its ranges), the far carrier steps clear
  (`FAR_CLEAR_X`);
- the men apart (the journal's `nearest men`, with their places in the set's frame): the corner man of a front wheel
  and its gun man met at it (2 cm apart) when the game's jacks rose before the corner man had left: with `~Pit Crew
  Sets The Minimum Stop` the jacks now wait for his work and his way clear (`jobs_lift_ready`, for a repair of the
  suspension); the rear wing's far man goes home behind the air-jack man (`REAR_WAY_BEHIND`), once that one has left
  the car's back (`jack_aside_at`), the nose's men ahead of the board man (`FRONT_WAY_AHEAD`); the near corner man
  waits off the new front wheel lying flat (he stood on it) and out of the nose's near man's way, and goes home between
  that man and the fuel man at his rig (`home_way`: 1 m from each); with another round
  of the nose's crew to come the corner men go home at once (the new nose is laid where they would wait); the far
  side's gun man and carrier go down the car's side 2.3 m from its middle past the windscreen man (they passed him at
  0.22 m on the Axian: `FAR_PAST_SCREEN_X`);
- the windscreen man in the game (`crew_jobs.c` `glass_reach`): on the Axian, whose glass is higher and steeper than
  the clips', his right arm was bent past its ranges as the squeegee was laid on it (his wrist bent back 182 degrees,
  his shoulder turned in 169, his upper arm 195 mm into his chest, his hand 113 mm into his head). The squeegee now
  turns at most 0.30 radian in his hand onto the real glass's slant (`SQUEEGEE_TURN_MAX`) and 0.10 at each of
  `squeegee_out`'s rounds; his hand moves at most 0.25 m from where his clip has it, never above his shoulder nor
  nearer it than the clip has it (`squeegee_cap`), and keeps its turn on the forearm within 0.25 radian of the clip's
  (`wrist_keep`); his trunk bends towards the squeegee only (bent towards his free hand's place on a farther glass,
  it brought his head down onto the squeegee's hand); the squeegee at his side as he walks down the car is no longer
  taken for one under the glass (`glass_target`: under the glass's plane beyond its span, as far from it as over it
  once 5 cm beyond, `GLASS_SIDE_M`). What the capped hand leaves of a farther glass is not wiped;
- the clips: the squeegee's raise out of the car's body (`gt_screen.py` `off_body`) eased over the 10 frames on
  either side (`off_body_clip`): at the end of his Go his hand jumped 0.5 m in one frame as the blade met the wing,
  it now lifts the squeegee over the wing over a third of a second; the far carrier's palms leave the new wheel's
  face straight out before he steps back (`gt_wheels.py` `HANDS_OFF_M`: turning on to his sides, his left little
  finger went 87 mm into the body ahead of the arch);
- no motion capture: none was downloaded (the author is asked first; the candidates, from the CMU Graphics Lab's
  library, are in the report of the second review).

**The author's third review (10 December 2026)**, point by point:
- the windscreen man rubs the glass with a cloth (the author: "a cloth, at worst we see him rub instead of a
  squeegee"): a rag folded into a pad flat under his right palm (`props.py` `CLOTH_*`), his fingers straight on it;
  he rubs in circles, two a second (`gt_screen.py` `CIRCLE_S`), their middle going along the glass's rows from its near
  edge in as far as his reach takes the circles' far side, then out again, row after row and back up the near edge
  (`centre_way`, `far_x`); his hand rocks a little with each circle and his chest goes with it; his left hand lies flat
  on the A-pillar's foot (`on_pillar`); he rubs standing where his walk to the glass left him (`Rubbing.stand_as`, his
  reach planned again there: a step more beside the car put his knee into the door); in the game the cloth's face is
  carried onto the real glass as the squeegee's edge was (`crew_jobs.c` `wipe_onto`, `wipe_out`, `face_height`);
- the hands on the wheels (`gt_wheels.py`, `gt_common.py`, `contact.py`): a hand laid on a wheel has its palm and
  fingers' roots on the rubber (`body.py` `hand_flat`: its grip 3.6 cm off the surface, as the windscreen man's on the
  glass; before, the fist's middle was laid on the tread and the knuckles went 1 to 2 cm into it), and every solved
  clip goes through a last pass that keeps each finger out of the wheel of its frame: a finger in it is straightened
  towards its rest as far as it needs, and turned about its knuckle out of the rubber when straight is not enough, each
  eased over four frames on either side (`contact.py` `fingers_out`, after `ranges.py`'s pass in `gt_set.py`
  `_solve_one`);
- a man takes a wheel standing before him by the top half of its tread (half past ten and half past one,
  `PICK_HANDS_UP`), bent at the hips with his knees apart (`PICK_CROUCH`: squatting low to its sides put his knees into
  it); he waits with it standing before him bent over it, both hands flat on its top (`on_top`, `BY_LEAN`), his hands
  slid from its sides onto its top as he sets it down (`stand_wheel_by`: his hand jumped there, and smoothing the jump
  left it halfway in the wheel's face); he carries it before his belly a little higher and further out (`wheel_held`:
  0.40 m ahead, its middle 1.10 m up), his steps shorter and his feet lifted less with a load in his hands
  (`gait.py` `CARRY_STRIDE`, `CARRY_LIFT`: his knees came up into it); a man rolling a wheel at his side walks with
  his feet nearer his path's line (`ROLL_FEET`: turning with it, his foot on its side stepped into its face);
- the new wheel onto its hub: the carrier stands as far out as the gun man (`Side.mount_spot`, 1.58 m from the car's
  middle), his feet side by side, holds the wheel 0.15 m off its hub before pushing it home (`MOUNT_NEAR`), brings it
  out in front of his knees before lowering it (`mount`'s `bring`), and pushes it home by its tread (his palms slid to
  its face went through the tread's shoulder);
- the old wheel's removal (`gun_work`, `OldRoll`): the nut off, the gun drawn down by the gun man's right hip, his left
  hand out round the wheel's face onto its tread (`GRAB_ROUND`), the wheel pulled straight off its hub (0.32 m), let
  down onto its tread there and pushed off along the car past him with that hand, his palm sliding round to its back
  as his arm goes out after it (`PUSH_BACK`: kept on its top, his wrist could not follow and his little finger went
  into the tread); it rolls on by itself, straight
  along the car then turning out on a 0.8 m radius, and stops 1.6 to 2.0 m from the car's middle, its face turned 45
  degrees from the car's side (`OLD_REST_X`); his hand comes up off it as it goes; none in the fast lane or in the
  car's way out; the near front one stands beside the nose's corner, 0.8 m out of the car's side and up to 0.84 m
  ahead of the nose's line (the car steers away from it as it leaves; behind that line, the only room is where the
  gun man kneels and his trailing foot lies);
- a wheel standing beside a man as he turns it where it stands slides out as it turns, its near edge kept where it
  was (`beside_out`: turning about its middle swept its half length into his leg); a man walking to a wheel standing
  on the ground goes round it (`round_wheel`: the far gun man walked through the old wheel he went to take), and round
  one lying flat as round a disc (`round_flat`, 10 December 2026: `round_wheel` read a flat wheel's upright axle as
  none and sent each of the four wheel men on his way back first to the middle of the old wheel he went to take, over
  it, then back to his place beside it);
- the wheel men's ways back once the car has gone (10 December 2026): the near carrier up the empty stall's garage-side
  half to the old front wheel (`NEAR_BACK_WAY`: before, he walked up the car's side past his gun man raising the old
  rear wheel, their arms 12 cm into each other at Brianza, and his way home crossed the gun man's at the same moment);
  the far carrier round the car's side of the old front wheel lying behind him to the old rear one (`FAR_BACK_WAY`),
  at once; the far gun man `FAR_GUN_BACK_AFTER_S` (8 s since 11 December 2026, 6 before) later, once his carrier
  has his wheel and is on his way: both men of the far side stood on the same spot between the two old wheels, and
  their ways home crossed;
- the walk (`gait.py`), against walking's measured foot paths (D. A. Winter, "Foot trajectory in human gait: a
  precise and multifactorial motor control task", Physical Therapy 72(1), 1992: the ankle highest early in the swing,
  the toes 1.3 cm over the ground in its middle, the heel coming down with almost no vertical speed) and walking's
  usual cadence (100 to 120 steps a minute at 1 to 1.5 m/s): a swinging foot is highest at a quarter of its swing (its
  knee bent most as it leaves behind him), a third of that by its middle (`swing_height`: before, highest in its second
  half, 10 to 14 cm over the ground in its middle, its knee coming up under what he carried), then kept 1.5 cm higher
  than its landing till it is over its next print and let down onto it (`_Feet._lift`, `LAND_HOVER`: its toes 3 to 5
  cm over the ground in the middle of the swing, its heel landing where it stops going forward, never skimming along
  the ground); a walker's step grows as the square root of his speed, his own stride at a brisk walk's 1.9 m/s
  (`BRISK_WALK`; `style.py` 0.78 to 0.88 m: the walk back at 1.45 m/s now 0.68 m a step and 129 steps a minute, before
  0.57 m and 153); the last two steps of a walk land flat and stay flat (before, they took the heel strike's toes-up
  pitch after landing flat and kept it as he stood: his toes 3 to 5 cm off the ground); a man standing flat lifts his
  heel before his first step as before any other; a runner's foot is highest nearer the middle of its swing (its heel
  kicked up under him, `RUN_SWING_PEAK`) and lands flat at once;
- the checks (`check.py`): a man's body and gloves in the wheel he handles (the `wheels` line); a foot on the ground
  only for five frames at least (a swinging foot's toes passing 1 to 2 cm over the ground counted as a landing: the
  heel strikes, toe offs and each man's cadence were wrong); the planted feet's slips past 3 cm listed by clip, the
  frames with a joint out of its range by clip, the cloth's face on the glass the windscreen man's alone;
- the men apart (the author's rule: 0.6 m at least between any two men, or one waits for the other, as real crews
  do): the journal says each pair's nearest (`nearest men`, each 5 cm nearer below 0.8 m, their places in the set's
  frame), every time two men come nearer than 0.6 m (`men too near`: their nearest, when, their steps and places, and
  how long: `crew_jobs.c` `near_episode`) and each man's whole plan of the stop (`plan <role>:`, every step with its
  clock and its rate, again once the car has left with the walks home then timed: `crew.c` `journal_plan`); from them
  the set's places were laid
  out again: the nose's crew and the old nose's man at homes along the garage's front, each 0.75 m from the next
  (`gt_body.py` `End`), the new nose's two men waiting beyond the board man on lines 1.95 and 3.45 m ahead of the
  nose and the old nose's man's way into the garage beyond them, 5.4 m ahead (`FRONT_WAY_AHEAD`, `End.old_way`); the
  far side's men crossing the stall ahead of the car one after the other (the far corner man last, once the
  windscreen man is down the car's side); the near gun man's way up from the rear wheel inside the fuel man at his
  rig (`gt_wheels.py` `NEAR_GUN_UP`), the near carrier's ahead of the fuel man (`NEAR_CARRIER_OUT`), the fuel man's
  wait for them on his way back (`gt_fuel.py` `WAIT`), the board man straight along the garage's line of the nose
  (`gt_board.py`); the gun man and his carrier at a wheel 0.75 m apart (`Side.mount_spot`), the far carrier's step
  back from the front wheel straight out (it went back towards his gun man: 0.58 m on the Axian, whose gun man is
  moved further out to the real nut); the windscreen man's post and his place at the glass (`gt_screen.py` `POST`,
  `WORK`: his hips were in the car's side); the old rear wing's man on the far side of the lance, 0.65 m from the new
  wing's far man and from the air-jack man (`End.old_at`);
- an end's rounds (`crew_jobs.c`): the old piece's man, the new piece screwed, waits at the car for the new one's men
  to go first, then walks away (`LeaveAt`, `OLD_AFTER_SCREW_S`; his move onto the real piece shrinks over that walk:
  `crew_frame.c` `piece_weight`); his next round waits until the new one's men are past his way to the car on their
  way home (`ClearAt` in their `Back`: `body_past`);
- the air-jack man waits at his post beside the car's near rear corner (`gt_jack.py` `POST`) until his walk to the
  valve and his lance's aim need him there, a second to spare (`crew_jobs.c` `jack_go_at`): he stood behind the car
  from the moment it stopped, in the rear wing's men's way (0.38 m from the old wing's man on the Axian), then at a
  post behind the car on the new wing's men's way to it (0.14 m from the near one). His way to the valve goes behind
  the rear wing's near man stepped back from it (`TO_VALVE`, 0.7 m), his way aside behind the old wing's man and the
  far one (`TO_FAR`, `FAR`); his place in the garage 0.7 m from the rear wing's near man's line out (that man walked
  0.25 m from him standing there). The rear wing's men step back from it each his own way (`gt_body.py`
  `REAR_STEP_BACK`: the far one behind the car's far side; out to its corner, he waited 0.51 m from the far rear
  wheel's gun man on the Axian, whose wing stands 1.3 m further ahead of its back than the clips'; the near one behind
  the car's near corner: out beside it, he stood 0.40 m from the near rear wheel's carrier waiting on the Axian, for
  15 s), the far one going home on his own line 0.95 m behind the lance (`REAR_WAY_BEHIND`), the old wing's man
  carrying it to the garage 1.25 m behind where the new wing's men wait (`End.old_way`: 0.60 m on the Axian), and
  they set off with the new one once he is 2.4 m from the car's end (`OLD_CLEAR_M`: at 1.2 m, his way, moved onto the
  Axian's wing, crossed the far one's 0.37 m from him);
- behind the car, one waits for the other (`crew_jobs.c` `JackWalks`, `clear_of_jack`): every walk of the rear's
  damage crew there (the old wing's man's to the car and away from it, the new wing's men's with it and home) waits
  until the air-jack man's steps there that cross it are over, a second apart (`JACK_PASS_S`), each man's own
  (`JackCross=` in `crew.ini`, from the generator: his walk to the valve, his wait there with the lance aimed, his way
  aside, back to it as the car drops, home once it has left): the old wing's man's ways cross them all, the far new
  man's the first, the third and the fourth (his way home runs 1.4 m behind the air-jack man's: waiting for that one
  too, he stood beside the car's back as it left), the near one's the first and the last. The old wing's man leaves
  first once the wing is screwed (his wait at the car, `WaitAt` to `LeaveAt`, held and played slower while the
  air-jack man passes: `old_unplug`), the new wing's men waiting for him when he came out of the garage this stop
  (`AfterOld`, `BodyTimes.old_out`: the far one's way home crossed his, 0.1 m apart on the Axian, the two walking side
  by side; for a wing the car had lost, no man to wait for, they stood at the car until it had left, 1.05 m in its way
  out); each new man goes home at his own time (`BodyTimes.back_go`, one each), a round after the first waiting for
  both. The old wing's man's way to the car passes
  0.65 m from the far new man holding it (0.56 m), his way away from it as far from where that man stepped back to;
  the old wing is laid 0.85 m from that man's place at home (`End.old_spot`). The journal counts a man walking past
  another at his place in the garage too (`near_journal`);
- the corner men: the near one kneels 0.8 m from the new nose's near man fitting it (`CORNER_SPOT`) and, done, goes
  behind his gun man waiting (0.85 m and more) to wait further out (`done_at`: the old front wheel now stands near
  where he waited); the far one waits 1 m and more from the windscreen man at his post (his way to the wheel 0.64 m
  from him on the Panoz, whose glass stands 0.3 m nearer the car's middle: 0.46 m before), goes up the car's far side
  outside the nose's crew and the windscreen man (`up_side`) and home along the far side's crossing line, his place
  in the garage 1.1 m from the windscreen man's; their work on the front suspension goes on while the nose's crew
  changes the nose (the two repairs at once, the author's rule, each man 0.6 m from the others);
- the car's way out (`gt_wheels.py` `OLD_PASS`, `OLD_TURN_R`, `OLD_TURN`, `OLD_REST_X`): nothing there from the
  release until the car has left its box. The far side's old wheels roll out, their rims turned 60 degrees from the
  car's side, to stand 2.45 m from its middle (out of the sweep of a car up to 1.27 m in half width, its whole tyre,
  inside a fast lane 3.05 m away; they stood 2.0 m out, 0.2 m in the sweep on the Axian); the near front one rolls
  on past the gun man's front foot, 0.8 m from its hub, before it turns square out (on 0.30 m) to stand 2.25 m from
  the car's middle beside the nose's corner (it stood 0.84 m ahead of the nose, 0.19 m in the car's way; turned out
  sooner, it rolled through his front foot). The board man lifts his board before the car goes (`gt_board.py`: the
  release, `ReleaseAt`, once it is up; his hands were 0.27 m in its way as it went). The checks (`crew_checks.c`):
  each man's and object's line (`one by one`), a wheel at the real car's radius, and the car's back as it goes (what
  it has left behind is out of its way: the air-jack man behind it, his lance out, counted 1.77 m deep), the real
  car's back on its box as it is drawn (`car_back_now`; from the clips' nose less its length, the new wing's far man
  standing behind the Axian as it went was counted 1.05 m in its way), a new piece fitted on the car going with it
  (`JobStop.on_car`: counted 2.29 m in it on the Panoz);
- the windscreen man's wrist kept 2 cm out of the real glass (`crew_jobs.c` `wipe_out`, `GLASS_WRIST_M`), whatever
  his hand's bounds leave (`wipe_cap`: it still went 2.5 cm through it for a frame or two), the cloth turned in his
  hand back down to where it was over the glass: on the Axian, whose glass is steeper than the clips', it went 3.9 cm
  through it for a fifth of a second as he began to rub;
- the solved clips' pops (`gt_set.py` `body_despike`, first of the passes, 10 December 2026): a run of frames whose hips
  are 3 cm and more (`POP_M`) off the median of the 5 frames round them (`POP_SPAN`) is the whole body eased between the
  frames on each side, three passes at most; so is a run of 6 frames at most (`POP_RUN`) the hips jump into by more than
  4 cm in a frame (`POP_JUMP_M`) and out of by more than 2 cm, too long for that median to see. The bones are eased and
  what is fixed to them, never the props' free nodes (`rig.free`: the story places them, the solver never moved them):
  the wheel node goes from one wheel to the next in a frame where a `Carry` span starts, and eased across it the game
  took the old wheel's start from a place between the two (the first set of the evening laid the old wheels down up to
  0.5 m off their places, one upright in the air at 0.53 m). In the set of 10 December 76 clips had such frames, the
  worst the gun man up from his knee to his second wheel (`gt_gun_near_move`: his hips 22 cm up and back in one frame, a
  knee on the ground taken out of the solver's reach as he stands, `body.py` `_hips_reach`) and the far gun man rolling
  the old wheel home (`gt_gun_far_back`: 8 cm and his shoulders turned 15 degrees for 4 frames); after it the largest
  left of either clip is under 3 cm;
- the solved clips (`gt_set.py` `swing_despike`): an elbow or a knee turned round its limb's line by more than 45
  degrees in a frame (the solver's choice for an arm almost straight, or the joints' pass) is spread over the frames
  around it at 20 degrees a frame, the hand or the foot kept where it is (15 such jumps, the worst 154 degrees in the
  new nose's near man's walk out), the way round that puts no frame out of a joint's range or a limb into the body
  that was not (`ranges.wrong_frames`; spread the short way, the new nose's near man's upper arm went 3.7 cm into his
  chest, the new rear wing's far man's forearm 5.2 cm into his shin); neither way can: the jump is kept; the gun man up
  from his knee in 0.65 s (`STAND_UP_S`; in 0.45 s his knee came up at 1,500 degrees a second), his hand up and down
  again in 0.5 s (`SIGNAL_S`);
- the walks' footprints (`gait.py` `_stance_yaw`): each print turned to his facing's mean over the time its foot
  stands there, not to the way's where it lies: on a sharp bend his body turned up to 85 degrees over a planted foot,
  past what his hip can turn, and the foot was twisted round on the ground (the old rear wing's man's way to the car:
  10 cm, its toes 3.4 cm into the ground). `check.py` measures a forefoot's slip at its ball, where it stands and
  turns as he pivots on it, and says the toes' tip sweeping round it then apart (it measured that tip alone). A way
  that bends by more than 70 degrees, or 55 within a step or two (a leg of it shorter than 1.2 m: `motion.py`
  `_sharp_bend`, `PIVOT_FROM`, `BEND_SHORT`; 20 bends in the set, most round a thing in his way), is walked to the
  bend, turned there on the spot in open steps (`pivot`) and walked on: walked through, the fuel man's way round the
  back of his rig laid his right foot across his left (his shins 6.6 cm into one another, the foot 9 cm round on the
  ground), the near corner man's way out his left foot turned in 22 degrees past its range;
- no motion capture was downloaded (the author is asked first); every movement is still the generator's.

**The wheel men out at their turn, and the men out of the moving cars' ways (10 December 2026)**, the author's word
of that afternoon (in GT the wheel men come out only when their turn comes):
- the GT set's wheel men (the gun men and the carriers, both sides: `crew.ini` `OutAtTurn=1`) wait in their garage
  while the car comes and is fuelled, each with one new wheel standing at his left, his hand on its top (the gun men
  their guns in their right hands), and leave it only at their turn: so that the gun man's way out and his `Close`
  end as his side's first wheel goes up (the GT stop's fuel first, `TyresAfterFuel`), never before the car stands
  (`crew_steps.c` `side_out`, `turn_segments`; `crew_min_stop` the same: a stop whose fuel is shorter than the way out
  is that much longer, the rule); a side with no tyre to change stays in the garage. Each runs his wheel rolled
  beside him straight to the corner where it goes, once (the author's rule of that afternoon): the gun man his
  first wheel's, let go by its hub, then to his place; the carrier his second wheel's, stood by its hub, then on to
  his place at the first wheel, where he takes the one his gun man let go in his `Close` (turned to its hub as he
  takes it: `gt_wheels.py` `roll_out`, `wheel_by`; the near gun man lets his go 0.15 m behind its carrier's place,
  `NEAR_GUN_BACK`, so that he stops behind the board man, his gun out of his way, and walks on to his kneeling place
  outside the board's pole). The far side's (lane side) go round the car's nose together, their wheels between them
  and it (`FAR_OUT_Z` ahead of its front: `FrontRoom`), the gun man first (to the rear wheel, the far side's first),
  his carrier `OutAfter` (0.35 s, `CARRIER_FAR_AFTER_S`) behind him with the front one, then down its side outside
  the windscreen man (`FAR_RUN_X`; the gun man's turn at the nose 2.05 m from the car's middle, `FAR_TURN_X`: inside
  the box's lane-side edge where the fast lane comes nearest, as at Le Mans); the near carrier at his own time (his
  way the longer: at his place as the first wheel goes up). Their ways (the set of 10 December): the far gun man
  12.0 m rolled and 1.3 m on, the far carrier 9.5 m and 3.1 m on, the near gun man 4.0 m and 0.5 m on, the near
  carrier 4.0 m and 1.9 m on, out in 6.8, 6.8, 3.2 and 4.8 s. The far side keeps its rear wheel first: a
  gun man kneeling behind the front wheel first would kneel beside the windscreen man still cleaning at the pillar,
  its old wheel would lie in the strip where the others walk to the rear, and the one who stands the front wheel by
  its hub must come behind the other (a man rolling a wheel past one standing at the corner would take it out of the
  box): front first there is a later change (its places, old wheels and clear made again);
- the board man (`gt_board.py`) waits in the garage `OUT_AFTER_S` after the call, takes his post
  (`POST`, 0.15 m farther back than before), holds the board at his side, and lowers it out over the car's stop
  before the car is there (`Guide`, 11 December 2026: a half step, 4 cm, the board lifted past his shoulder and down
  over the stop's mark, both hands on the pole: `GUIDE_LEAD`, 2 s before the car stands, so that its driver aims at
  it; started by `crew_steps.c` `crew_guide_start` from the car's arrival foreseen, `crew_feet.c` `feet_car_arrival`:
  its approach at its speed until it brakes to stop at the mark, the same rule for every car and track, no special
  case; `crew.ini` `GuideLead`), held there through the service (`Steady`) and lifted at the release; its earlier
  `Close` (the board swung out only once the car stood) is gone; the
  windscreen man goes a second after the car stands (`GO_AFTER_S`; on a stop without fuel the far wheel men, out as
  it stands, cross ahead of him); he waits in the garage's front behind the board man's place and ahead of the far
  gun man's (`HOME`, off the board man's way out), and goes home 2 s after his work (`BACK_AFTER_S`: on a stop without
  his work, once the far wheel men have crossed in front of him);
- the men's places in the garage stay the clips' whatever the car (`crew_frame.c` `home_weight`, the damage crews'
  rule, `piece_weight`): a man has his anchor's place on the real car (its hub, its glass, its nose) only at the car,
  none in the garage, by his hips' place in his clip between the two (5 m and 3 m from the car's middle towards the
  garage, `HOME_IN_M`, `HOME_OUT_M`): it comes as he walks out and goes as he walks home. Before, a man waiting in the
  garage stood where his anchor took him (the windscreen man 0.68 m nearer the nose by the Axian's glass, in the
  board man's way out); the fuel man and the air-jack man, whose hoses end at the garage's rigs, keep their anchors'
  places throughout. A man's place ahead of the car (`crew.ini` `Ahead=`, `ahead_place`: the far side's wheel men
  rounding its nose) comes by the same share (until 11 December 2026 the clips' places in the garage moved ahead with
  the real car's nose); a span that ends before his step does ends half a second earlier in the set (`gt_set.py`
  `AHEAD_END_LEAD`), its blend out (`AHEAD_BLEND_S`, a second) over before he lets go the new wheel he stands by its
  hub. The carrier coming out takes his second wheel's anchor (`Anchor2`) as he comes near its hub (whole within 1 m
  of it along the car, none from 1.9 m: `out_second`, `OUT_NEAR2_M`, `OUT_FAR2_M`; only a man whose `Out` ends a
  `Carry` of that wheel's new one), where he stands its new one: by his first wheel's anchor, a real car's wheelbase
  shorter than the clips' (2.34 m at Brianza, 2.70 m in the set) had him 0.4 m behind the wheel he had stood, his feet
  in it;
- the far side out of the car's way before its release (`crew.ini` `Clear=1`, the two far men's), the author's rule of
  that evening (a real lane-side man steps back a metre or so out of the car's way as the jacks come down, never round
  its nose or along the car). Since 11 December 2026 (the fifth review) the gun man goes first and his carrier
  behind him: the carrier's `Signal2`, once his second wheel is on, a step straight out from it (`FAR_TYRE_STEP`),
  facing the car, while his gun man screws it, then turned down the car on the spot; the gun man's, once it is
  screwed, his hand up as he gets up from his knee and a hurried walk down the car's side to the rear of its corner
  (`FAR_GUN_CLEAR`), where a car turning out of its box hardly moves sideways (its rear axle's arc); the carrier
  follows 1.9 s into his `Signal2` (`FAR_TYRE_GO_S`: his gun man is then on his way) to the place his gun man had
  before (`FAR_TYRE_CLEAR`). Before, the carrier went back round his gun man still kneeling (up to 15 cm into the
  fast lane at Le Mans, his body against the gun man's arm at Brianza), and stepping straight out from the front
  wheel left him in the way of a car turning out of a short box (Brianza's: the car into his legs, 34 to 81 cm). The
  old front wheel rolls on farther back before it falls (`OLD_TURN` 0.15 for the far front one: it lies by the
  rear wheel, where the car's way out never goes). `crew_min_stop` takes the release no earlier than both are there
  (`SideTimes.csig2`, `gsig2`), at the gestures' pace, the jacks coming down meanwhile: the stop's length before and
  after is in "Evidence of 10 December";
- every man still out as a car moves steps out of its way (`crew_feet.c` `feet_yields`, what the eye sees only,
  nothing written to the simulation; the wheel men, in their garage as their car comes, are out of its way), and his
  wheel with him when he holds one: his own car coming in (no farther than its mark: its
  approach; a car too fast to stop there braking at 15 m/s², `YIELD_BRAKE_MS2`, as far as that braking stops it and
  its box 0.2 m wider, `YIELD_FAST_M`: Le Mans's AI cars come in at 16 m/s and brake at 35 m/s² only once past their
  mark, sliding up to 2.8 m beyond it, turned) or leaving (from its release), a neighbour's coming in or leaving,
  each followed from its box's middle and
  heading (`feet_car_motion`) and looked at 1.5 s ahead (`YIELD_AHEAD_S`), gathering speed as it does (its speed's
  rate, `Inst.car_a`: a car starting off from its box goes farther than its speed then says; before, a neighbour's
  car leaving reached a far gun man's toes 0.55 s before he stepped away); a man nearer than 0.4 m (`YIELD_CLEAR_M`,
  the author's) to its box over that time steps to the nearest place none of them reaches (`clear_of_all`: rings of
  places round him 0.1 m apart, 2.5 m at most, on a ring the one farthest from the car: he steps back from it, facing
  it), within his box's ends and at most 0.5 m past its lane-side edge, his middle 0.45 m short of the fast lane
  (`YIELD_BEYOND_M`, `YIELD_FEET_M`, the author's rule: never a foot on it; until 11 December 2026 his body's middle
  only, a foot up to 0.15 m into it at Le Mans), 0.6 m and more from each of his crew's other men (`APART_M` from his
  middle, from his reach 0.5 m ahead of it, `KEEP_REACH_M`: a gun man's arms and gun on a nut, and from his own way
  to where his step out of a car's way takes him, `Inst.yield_to`: two men never step to the same place) and a
  tyre's radius and 0.25 m from each wheel lying on the ground (`WHEEL_KEEP_M`: his feet off it), his way there too
  (`way_clear`: never through a wheel or a man); else only 0.45 m from the men's middles (`BODY_APART_M`: their
  bodies apart); else clear of the wheels only; else the nearest place whatever they are (`crew_keeps`,
  `clear_of_all`). A place of a ring past the fast lane's room is looked at on its edge (`ring_place`: the strip
  along it, between the far side's old wheels lying there and the fast lane at Brianza's narrowest box, 5 cm wide,
  was missed between two of a ring's places). The men nearest the car's middle choose first and the others keep
  clear of where they step (`yield_order`): the far side's men down the car step back the farther as their carrier
  steps back to them, never he past them (until 11 December 2026 by their roles: the gun man took the nearest room
  and his carrier, finding none, went back through him). He steps at 1.5 m/s, slowing down over its last quarter of
  a second (`YIELD_EASE_S`: a foot's step of its own never lands far past where he stops), and back at 0.7 m/s once
  it has passed; out of the way of a car too fast for its mark he steps at a run (3 m/s, `YIELD_RUN_MS`) and keeps
  to the place he chose while it stays clear of its way and 0.45 m from the other men (`kept_place`: chosen again at
  each frame, as such a car's way swung about with its late braking, his place turned back and forth and he never
  got far); with no such place near, out of its side or behind its way (`clear_of`, short of
  the fast lane too); the journal says each man's longest such step
  (`pitcrew: crew N bodies:   <role> stepped out of <whose> way ...`);
- the walks and turns are motion capture (`tools/pitcrew/mocap_walk.py` and its modules, the captures read at the
  set's making only: `make_set.py --mocap <folder>`; the sets' `CREDITS.txt` name each capture): `motion.Builder.walk`
  plays a captured start, steps and stop laid on the man's way, `pivot` a captured turn, a short way to his side or
  behind him captured side steps or steps backwards (`STEP_WAY`); a walk at 1.6 m/s or more (`mocap_walk.HURRY`:
  the service's moves, a wheel man to his wheel, from one wheel to the other, his step out after his last) is a
  hurried transfer, its turns made as he steps off and pulls up, never on the spot (`motion.Builder.walk` then turns
  neither before nor after it); the two men carrying a new piece side by side walk the captures too (`gt_body.py`
  `pair_walk`, `mocap_walk.walk_frames`; until 10 December 2026 `gait.py`'s, the only walks left of it). The clips are
  solved in several processes (`gt_set.solve_all`): each one reads the
  captures again (`mocap_walk.use`; until 10 December 2026 they did not, and every exported walk was `gait.py`'s, its
  keys not even the length its `crew.ini` step said), and the solve stops when a clip's frames solved are not its
  story's. A walk's trunk keeps 35 % of its captured side roll about its 1.5 s mean (`mocap_walk._steady_chest`,
  `CHEST_SWAY_KEEP`, `STEADY_S`) and its trunk's spring follows the pelvis's way smoothed over a stride
  (`secondary.py` `STRIDE_S` 1.6 s, before each step's sway: the user's "il bascule de droite à gauche" of 10
  December): measured in the clips, the shoulders' and the head's roll ±1.5° in a straight walk (a real walk: under
  3°), the pelvis 2.5 to 3 cm each way (2 to 4), its roll as captured;
- a man's feet stay where they came down (`crew_feet.c` `feet_keep`): while his clip has a foot's ball down (3 cm over
  his ground, the census's rule), the place his anchors, his box or a step out of a car's way move him to takes his
  body, his leg bends to the foot (`limb_reach`); 10 cm from where his clip puts it (`FOOT_STEP_M`) the foot takes a
  step of its own (0.3 s, lifted 7 cm, the other foot down), coming down where his clip's will be and half a step's more
  as his place moves (`FOOT_LEAD`, `FOOT_AHEAD_M`: a walk's feet, the other one as far behind, never let go when he
  steps out of a car's way at 1.5 m/s), each foot in its turn (`Man.foot_next`: until 11 December 2026 the right foot
  could step again and again while the left one waited, left 0.3 m behind under a wheel he had just let go); lifted
  by his clip, it goes back to the clip's in 0.15 s. The census's feet sliding counted these moves as slides (the
  far carrier's walk home 1,041 mm at Brianza, the windscreen man's Unplug 770 mm at Le Mans: his anchor's moves
  under him);
- the journal (port tools): each man's place at the service's start (`pitcrew: crew N places: <role> in place <s> s
  before the stop (<step> then)`, or `STILL ON HIS WAY OUT`; a wheel man out at his turn: `in the garage at the stop,
  out at his turn <s> s after it, at his place <s> s after it`, or `stays in the garage`), the ground the car covered
  leaving (`the car leaving covered`, as its way in);
- every man waiting upright (in the garage, at his place, done) waits with the captured wait (`gt_common.py` `idle`:
  `mocap_work.idle_frames`, 100STYLE's idle, his weight and hands shifting), half his loop's length played on and back
  (its end his start: the loop closes); kneeling, crouched or bent over a wheel, the set's own breathing and sway;
- the windscreen man wipes with the captured window washing (`gt_screen.py` `Rubbing.captured`:
  `mocap_work.wipe_frames`, his body swaying with it) and his cloth: the capture's hand way laid on the glass across
  the rows he reaches (`far_x` to `near_x`) and up them, the cloth's face on the glass (1 to 11 mm out of it, never in),
  his left hand on the pillar, half the circles' time played on and back;
- **the motion capture folder** (`make_set.py --mocap <folder>`, `mocap_walk.use`): the generator reads the captures
  from a folder of the machine that builds the set, never from the repository (the data is not committed, nor
  shipped: only the clips made from it are, in `crew.glb` and `crew_low.glb`, with the credits of
  `packs/pitcrew/LICENSE.md` and the set's `CREDITS.txt`). The author's is `wt/crewgt_work/mocap/`, beside the
  worktrees. To build the same set, make that folder with the same files from their sources: `100style/100STYLE/
  Neutral/Neutral_FW.bvh`, `Neutral_FR.bvh`, `Neutral_ID.bvh` from "The 100STYLE Dataset" (Ian Mason, Sebastian
  Starke, Taku Komura; https://zenodo.org/records/8127870, the archive `100STYLE.zip`, its `100STYLE/Neutral/`
  members; CC BY 4.0), and `cmu_asfamc/<SS>.asf` and `cmu_asfamc/<SS>_<TT>.amc` from the CMU Graphics Lab Motion
  Capture Database (http://mocap.cs.cmu.edu/subjects/<SS>/<SS>.asf and `<SS>_<TT>.amc`; the subjects 07, 08, 14,
  23, 35, 69 and 80, the trials the credits name). They are untrusted data: only the generator's own readers
  (`mocap_read.py`) open them, run with `python -I`. Without `--mocap` the set is made with the generator's own walks
  and waits (`gait.py`, `gt_common.py` `idle`) and its own wipes (`gt_screen.py` `Rubbing.frame`).

#### Evidence of 10 December

The census runs of the evening (outside the repositories, `crewlift` and the census's journal on): Brianza_JR, the
Axian of Lienz2006, the player's stop with fuel and five AI cars stopping for tyres; Le Mans 1991, the Jaguar of
VLM_PTC, the player's stop with fuel (its law's 115 s) and an AI car's. "Before" is the set and port of the morning
(the third review), "after" the set of the evening with this port.

- **The stops' lengths** (`crew_min_stop`'s journal: the law's, then with the crew; seconds):

  | stop | the law | before | after |
  |---|---|---|---|
  | Brianza, an AI car's tyres (five) | 14.5 to 16.2 | 32.10 | 19.31 |
  | Brianza, the player's, fuel and tyres | 15.26 | 33.04 | 20.21 |
  | Le Mans, an AI car's tyres | 11.67 | 32.10 | 19.31 |
  | Le Mans, the player's, fuel and tyres | 115.31 | 141.87 | 129.15 |

- **A corner** (`pitcrew: crew N plan` lines and the set's keys; Brianza, the player's stop, seconds from the stop):
  the gun on the nut at 8.01, the nut off at 8.66 (0.65 s), the old wheel off the hub at 9.16, the carrier's Mount
  from 8.54, the new wheel on at 9.62 (0.46 s after the old one is off), screwed from 9.88 to 10.95 (1.07 s): 2.94 s
  a corner, before 9.06 s (the new wheel on 4.06 s after the old one was off). Every corner of both runs alike (the
  largest gap 0.47 s), the AI cars' first near corner too since `sync_work` (1.33 s before it).
- **The lift** (`crewlift`: the hubs' heights over the stall's ground every frame of the stop): Brianza, the player's
  car: the lance in at +7.41 s (`PlugAt`), the four hubs up together from +7.70 s (the rears) and +7.82 s (the fronts)
  to +20.25 s, 9.5 cm, 6 mm apart at most while up, down in the same frame, the lance out at +20.20 s (`UnplugAt`),
  the release at +20.21 s; the AI cars' stops alike (7 to 8 mm apart while up); Le Mans: all four up from +117.30 s to
  +126.80 s, 6 mm apart.
- **The men's census** (`census.py` of the runs: every crew of both runs, a contact counted deeper than 1 cm, each
  line a pair of parts and its frames): at Brianza 17 lines of men against men before (the deepest 167 mm), 5 after
  (151 mm: the far gun man's chest and his carrier's hand as the latter signals, at an AI car's stop), 34 of objects
  against men before (227 mm), 15 after (196 mm: the near gun man's new front wheel against the fuel man's shin in the
  garage as they go out, at the AI cars' stops); at Le Mans 4 and 3 (64 and 32 mm), 25 and 20 (179 and 123 mm: the
  board man's shin against the far new wheels standing by, the box narrower there). A man against another car: one
  line before (62 mm), none after; against his own car none in both; the feet slid 19 to 22 mm at most. The old
  wheels lie where the clips lay them (the first set of the evening laid them up to 0.5 m off, one upright in the air:
  `body_despike` had eased the wheel node across a `Carry` span's start).
- **The walks** (`sway.py`'s fast form of `crew.glb`, the 34 clips with a walk, each the half of its range): the
  pelvis's side to side travel 2.3 cm before (the median; 4.8 at most), 3.5 cm after (80 % under 4.1, 6.3 at most:
  `gt_tyres_far_out`, carrying); the shoulders' roll 5.4 degrees before (10.8 at most), 2.0 after (80 % under 2.6,
  5.6 at most); the head's 5.6 before (12.6), 2.2 after (6.4); the pelvis's roll to the level none before (the 34
  walks were `gait.py`'s: the solver's processes had not read the captures), 7.2 degrees after (the capture's).
- **The motion capture in the clips** (the stories made again, each frame's maker counted; `make_set.py --mocap`): of
  the 188 clips 131 have captured frames (their walks, turns, steps and waits, the windscreen man's wipe; a two-man
  carry's both men), 56 are the generator's keyed work alone (a man kneeling at a wheel, holding, screwing, fitting),
  one has 38 frames of `gait.py`'s (`gt_nose_old_back`: a step shorter than any captured start); about 78 % of the set's
  29,063 frames are the capture's.
- **The pops** (`pops.py`: a frame whose hips are more than 5 cm off the median of the 5 round it): 12 frames before
  (the worst 25.1 cm, `gt_gun_far_move`), 6 after (6.1 cm, `gt_gun_near_out` and `gt_tyres_near_out`, 2 frames each).

#### The fifth review (11 December 2026)

The author's fifth review (relayed): no man against another and no object against a man deeper than 2 cm in any crew
of Brianza and Le Mans, the player's stops with fuel, the AI cars' with tyres only and Le Mans's AI cars' with fuel,
nor two men nearer than 0.6 m in the journal (`men too near`); never a foot on the fast lane; every crew measured;
the stops' lengths (0.2 s at most from the fourth review's), the one lift, the wheel's pace, the walks and the wheel
men out only at their turn unchanged. What changed, by places, ways and who waits for whom:

- the far side's men: the gun man goes first and his carrier behind him (above, the far side's men out of the car's
  way);
- the board man stands farther out, his board higher (`gt_board.py` `POST`, `OVER`: 0.6 m and more from the near gun
  man kneeling at the front wheel, clear of its old wheel laid flat), comes out of the garage a step farther ahead
  (`OUT_WAY`) and is turned about the mark no nearer than 0.9 m to the box's front (`TURN_ROOM`, `TurnAheadMax`: the
  far side's wheel men cross there with their wheels);
- the windscreen man: his way in a metre ahead of the board man's way out and of the far side's wheel men's way to
  the nose (`gt_screen.py` `OUT_WAY`, `POST`), down the car's side nearer it (`DOWN`) and across ahead of the nose
  (`ACROSS_WAY`), the car's far side his alone until he is home;
- the fuel man: home 0.45 m farther back in the garage and straight out of it first, behind the near gun man's new
  wheel (`gt_fuel.py` `HOME`, `OUT_WAY`), at the filler a step ahead of it (`STAND_OFF`), back to his rig at a
  hurry once he has unplugged (out of the near carrier's way to the rear wheel before he comes);
- the near carrier: he stands the rear wheel 8 cm farther behind its hub (`gt_wheels.py` `REAR_BY_BACK`: 0.6 m and
  more from the fuel man filling ahead of him, the player's car at Brianza) and goes on round the fuel man
  (`NEAR_OUT_WAY`), his way to his second wheel outside his gun man's (`NEAR_SECOND_WAY`); the old near rear wheel
  rolls 12 cm farther along the car before it turns out (`OLD_PASS`); the far gun man goes for his old wheel 8 s after
  his carrier (`FAR_GUN_BACK_AFTER_S`);
- the far side's men's ways out round the car's nose and to their wheels (`FAR_OUT_Z`, `FAR_RUN_X`, `FAR_TURN_X`,
  `FAR_GUN_PAST`, `FAR_TYRE_ON`, `FAR_SECOND_WAY`): nearer the car, 0.45 m and more short of the fast lane at Le Mans;
- the port: every crew posed for the census (`crewposeall`; Le Mans's crews 2 to 5 had not been: "nothing measured",
  not "no contact"; Brianza's crew 4 stops last, after the census run's end before: the run now goes on 14 s past
  the player's release),
  the board man's turn and a man's place ahead by his home share (`turn_weight`, `home_weight`, `AHEAD_END_LEAD`),
  the carrier's second anchor for the carrier only (`out_second`), the steps out of a car's way (above: the men's
  keeps, the order, the fast lane's strip, the eased step) and each foot in its turn (`Man.foot_next`).

The census runs as on 10 December (`crewlift crewposeall`), "before" the set of 10 December with this port's
census, "after" the set and port of 11 December (`census.py`, a contact counted deeper than 1 cm; in brackets the
deepest):

| | Brianza before | Brianza after | Le Mans before | Le Mans after |
|---|---|---|---|---|
| men against men, deeper than 2 cm | 4 lines (151 mm) | none (none deeper than 1 cm) | 2 (32 mm) | none (5 of 1 to 2 cm, a frame each) |
| objects against men, deeper than 2 cm | 17 (196 mm) | none (one of 10 mm) | 41 (123 mm) | none (6 of 1 to 2 cm) |
| two men nearer than 0.6 m (`men too near`) | 16 | none | 14 | none |
| the fast lane (frames of a man or an object) | none | none | 85 (0.149 m: the far carrier's foot) | none |
| a man against his own car | none | none | 1 (354 mm) | 1 (284 mm: the board man's shin, the car coming in, crew 2; none since the follow-up below) |
| feet sliding, the most | 19 mm | 19 mm (21 crew 4, not measured before) | 23 mm | 23 mm |

- **The stops' lengths** unchanged (`crew_min_stop`'s journal): Brianza, an AI car's tyres 19.31 s (five), the
  player's with fuel 20.21 s; Le Mans, an AI car's tyres 19.31 s, the player's 129.15 s, the AI cars' with fuel their
  law's (98.22, 96.92, 91.62 and 77.59 s).
- **The walks** (`sway.py`'s fast form): the pelvis's side to side travel 3.5 cm (the median; 80 % under 4.0, 6.6 at
  most: `gt_tyres_far_out`, 6.3 before), the shoulders' roll 2.0 degrees (2.6; 5.7, 5.6 before), the head's 2.2 (3.6,
  3.3 before; 6.5, 6.4 before), the pelvis's roll 7.2 (7.4; 7.5): the medians as before, the far side's new ways'
  walks a little more at most.
- **The pops** (`pops.py`, a frame whose hips are more than 5 cm off its neighbours'): 4 (6 before), the
  largest 6.1 cm as before; 307 frames over 2 cm (300 before: the far side's new ways).
- **The men's sheets** (each man alone every 0.5 s from his first move to his return, his view turned round him till
  its lines to his hips, chest and head are clear of the walls, of his car and of the fuel trolley,
  `crewpic_lines_clear`; the player's and an AI car's stops at Brianza, the player's at Le Mans): 3,465 pictures of
  1280 × 720 (sheets of 640 × 360 frames, three a row, in the test folder's `sheets_g72z`); 87 without a clear view
  round the man (a grey frame: 65 as he goes into the back of his garage, 16 as he leaves it, 6 at work beside a
  pillar or his rig), 38 with his chest's line alone (the fuel man behind his rig). Looked at frame by frame, every
  man of the three stops: no arm or leg bent wrong, no limb through a body, no wheel through a leg; a wheel in the
  air is the one his carrier holds (`crewsolo` draws the man alone); the fuel man's rig and the garages' pillars still
  hide a man's legs in some frames; Le Mans's garages' wire fences are seen through.

**The follow-up: the car coming in (11 December 2026).** The author's word on the review: first the board man of Le
Mans's crew 2, whom his car coming in reached (his shin 284 mm deep at 551.65 s, 15 frames, as 354 mm before), the
same way for every crew and track. Why (a trace of his step and of the car each frame): the AI car came in at 16.4
m/s, passed its mark 0.9 m to its side still at 15 m/s, braked at 35 m/s² only then and slid 2.8 m beyond it, its
nose turning from 14 to 37 degrees towards the garage in 0.3 s, to 3.1 m across the box's middle where he waits 2.6
m across it, before the game put it back on its mark at the service's start (551.85 s). The car's way was taken no
farther than its mark (its approach, which grows again past it): it reached him only 0.3 s before the car did and he
got 0.41 m away. Looked at farther (as below), it changed each frame as the car's heading swung, and his place,
chosen again each frame, jumped back and forth (22 times by more than 0.3 m in 81 frames): he got 0.5 to 0.7 m away,
slowing down over the last quarter of a second, the car still in his foot (184 and 163 mm). The fix (`crew_feet.c`):
a car coming in too fast to stop at its mark braking at 15 m/s² is looked at as far as that braking stops it, its
box 0.2 m wider (`YIELD_BRAKE_MS2`, `YIELD_FAST_M`); a man out of its way steps at a run, 3 m/s (`YIELD_RUN_MS`),
and keeps to the place he chose while it stays clear (`kept_place`); the cars that stop at their mark (the player's,
Brianza's) and the cars leaving as before. Tried and left: the slid car's box turned 37 degrees either way where its
way ends (it ends 4 m ahead of where the car stopped: 163 mm still); a step never across or towards a moving car's
line and the place kept out of every car's way (the board man 2.2 m out, meeting the near gun man coming out on his
way back, 230 mm; Brianza's far side's men up to 1.7 m out of the car leaving, a gun into a carrier's hand, 86 mm).
The census, the same runs:

| | Brianza before | Brianza after | Le Mans before | Le Mans after |
|---|---|---|---|---|
| a man against his own car (coming in and leaving) | none | none | 1 (284 mm) | none |
| men against men, objects against men, deeper than 2 cm | none | none | none (18 mm, 13 mm) | none (18 mm, 13 mm) |
| two men nearer than 0.6 m; the fast lane | none | none | none | none |
| the board man's step out of his car coming in | none | none | crew 2 0.41 m | 0.58 to 0.92 m, crew 2 1.06 m |
| the windscreen man's | none | none | crew 2 0.32 m | 0.06 to 0.12 m, crew 2 0.35 m |
| the other men's (their longest) | as before | the same | crew 2's fuel man 0.04 m, crew 5's jack man 0.20 m (a neighbour's car) | 0.12 m (and crew 2's far gun man 0.03 m), 0.26 m |

Every other line of the journal's census, every man's plan, the jacks, the lifts and the stops' lengths (Brianza
19.31 and 20.21 s, Le Mans 19.31, 129.15, 98.22, 96.92, 91.62 and 77.59 s) are the same; the walks and the pops,
the set's, unchanged.

#### The sixth review (11 December 2026)

The author's sixth review (relayed), on his own stop: GTPC's `LM1983_JollyClub63` at `Brianza_ItalianGP` with nine AI
cars, his car hit at its nose and its tail, a repair of 79.26 s. The men looked robotic (frozen between their gestures,
every move at one speed, a blend snapping from one clip to the next); the new piece's men held it anyhow; the repair was
over long before the car left, the men standing there; a piece the air had torn half off stayed hanging; the windscreen
man wiped where his car had no glass; the front corner men walked into the wheel men. What changed:

- **the board man** (above, `GuideLead`): his board lowered over the stop's mark before the car is there, held there
  through the service (`Steady`) and lifted at the release, his hands on the pole as one holds it; where the garage's
  front is near he is turned about a point over the bonnet 0.45 m in from his board (`gt_board.py` `TURN_ABOUT`,
  `crew.ini` `TurnAbout`, `crew_frame.c` `front_turns`): his board 0.15 m ahead of the mark at a turn of 20 degrees,
  0.23 m at 30. Turned about the set's origin (before) his board went 0.4 m ahead and he and it into the nose's men of
  the author's stop (105 mm); turned about the board itself, its pole crossed the near gun man's shoulder as he stands
  up from his front wheel at Brianza_JR (73 mm);
- **the new piece's men** (`gt_body.py`): they hold it by its edges at their waist or chest, a nose resting low bent
  over it (never squatting under it), its fit at the end's own place along the car (`crew_jobs.c` `end_work_z`: the
  middle of the pieces replaced, never past the car's end), the old one taken off and carried away first;
- **the repair's whole time**: the game's repair length is read (`CrewView`) and never changed; the crew writes
  nothing. Through the rest of a long repair each new piece's man works on it in rounds (`Mend`, whole clips of it:
  `crew_jobs.c` `mend_add`, `body_mend`; down at its face no lower than his shoulders 0.2 m over his hands,
  `MEND_SHOULDER_UP`), an end repaired without a piece to replace has its dents worked on by its old piece's man
  (`body_dents`, `dents_go`), and each walks home (`Home`) before the release;
- **a hanging piece**: a piece the air tore half off (`hub_semi_parts`, read for the drawing only) is taken off by its
  end's old piece's man like a broken one;
- **the windscreen**: the man wipes only a glass the port measured beyond doubt (`rainfx_glass.c` `windscreen_doubt`:
  else the reason in the journal: smaller than 0.25 m², narrower than 0.8 m, lower than 0.35 m up its slope, not
  facing ahead, off the car's axis). Measured on every car of the installed mods: the stock cars 170 of 171, GTPC 329
  of 345 (the 16 left narrower than 0.8 m: Group C cars' screens), RallyWorld 16 of 17, SSTR 13 of 14, EnduRacers 1 of
  1, OrF_Historic 16 of 18. His plan's `Back` at the car's stop on the author's stop means he goes home then: a stop
  without fuel gives him no window before the far side's men come, and a car whose front end is repaired gives him
  none later (`crew_jobs.c` `screen_later`);
- **life** (`crew_life.c`, the set's `Life` joints; the author: life round the men at work): every man breathes over
  his clips (his chest and his shoulders); in his waits (his garage idle, his waits by the car, his look at the work
  done: `crew_life_idle`) he shifts his weight and turns his head a little and slowly; at work his head turns a little
  and quickly about the clip's own look at what his hands do (the nut, the wheel, the piece, the glass); and at any
  step he glances at a man of his crew coming by him within 1.8 m (a wheel, a piece, a tool brought) or at his car
  coming in or leaving within 15 m (`crew_life_glance`: his neck turned 45 degrees at most, over 0.35 s, held 1.4 s at
  most, the car's while it moves, then 1.2 s on his work first), each at his own rates and phases, eased in and out
  over a step's blend. A man nearer than 1.0 m is his work's mate beside him, whose hands are by his head: he is not
  turned to, and a man between 1.0 and 1.6 m only partly (`GLANCE_CLOSE_M`, `GLANCE_ROOM_M`; turned to, a kneeling gun
  man's head went 24 to 30 mm into his carrier's hand on the wheel at its hub). Only the whole body's sway stays off
  at work (it took a kneeling gun man's head 2 cm into his carrier's hand); his shoulders follow his arms in the clips
  themselves (the generator's clavicles, `limits.py` `best_clavicles`). A man's idles start from his own place in
  their loops (`crew_life_phases`); a blend from one clip to the next takes as long as its largest joint's turn asks
  (`crew.c` `BLEND_DEG_S`, at most `BLEND_MAX`), his hips and legs over the short one, his feet planted;
- **the front corner men** (`gt_body.py` `make_corner`): quicker at the wheel (`CORNER_GO_AFTER_S`, `CORNER_KNEEL_S`,
  `CORNER_IN_S`, `CORNER_OUT_S`, `CORNER_UP_S`, three pumps; down on his knee and up from it over 0.6 s and 0.65 s,
  his kneeling leg's foot first: in 0.5 s his hips rose 15 cm in a frame and that foot came down sliding), the far one
  away up his side of the car and round its nose to his garage, into his place there from behind it (the nose's far
  new piece man comes out of his 0.85 m ahead of it), the near one out to a place in the garage's front behind the
  near gun man's way out (`leave_way`, `done_at`), and each one's `ClearAt` from the moment he is 2.1 m (2.0 the far
  one) from his corner with a lead (`CORNER_CLEAR_LEAD`) that keeps the wheel men's ways out 0.85 m and more from him;
  the near one goes home only once his side's wheel men are at the car (`crew_steps.c` `crew_side_out_by`,
  `crew_jobs.c` `corner_segments`). Their order with the wheel men is the clips': the wheel men still come out only at
  their turn, and the stop is no longer (below). The far one's left hand rests on the wing while he works, his forearm
  up by his helmet: measured on his drawn poses against his head's sphere (0.106 m round, as the generator's anatomy)
  it stays 31 mm clear of it (main's clip: the same);
- **the jack man** home early on a long stop (`HomeEarly`), a step back from the car's side first (`gt_jack.py`);
- **places** (the census's contacts fixed by a place, never by a man held still): the board man's place in the garage
  0.1 m further ahead (`gt_board.py` `HOME`: 0.7 m from the windscreen man's), the far gun man kneeling 0.53 m behind
  the front wheel's axle (`gt_wheels.py` `FAR_FRONT_KNEEL_BEHIND`; 0.48: his head 21 mm into his carrier's hand at Le
  Mans; his walk from there to his place once done 5 cm shorter, his shin 20 mm from the old front wheel lying there
  at Brianza, 10 before), a new piece's man's inner place on it 0.2 m and more from a fastener the drill drives home
  (`gt_body.py` `MEND_FASTENER_CLEAR`; Le Mans's Jaguar: 24 mm; the old piece's man on his end's dents keeps his
  places);
- **the pops** (`gt_set.py` `smooth_reach`): what the reach assist still changes, by `REACH_MEND_MIN` or more, after
  its values are smoothed is smoothed onto the neighbouring frames in turn (`REACH_MENDS`).

The minimum stop (`crew_steps.c` `crew_min_stop`) is main's code: no new term, and the half-torn piece is drawn only
(`race_capture.c`: `hub_semi_parts` never feeds the minimum stop's view). Its corner men's figures (their go, work,
`ClearAt` and the gun man's close): 11.02 s against main's 11.07 the far one, which sets the corner's lift, 10.50
against 10.00 the near one (his `Out` 0.2 s shorter, his wait after his walk out longer), still shorter than the far
one's and so never the lift's. The census:

| | Brianza | Le Mans | the author's stop (Brianza_ItalianGP) |
|---|---|---|---|
| men against men deeper than 2 cm (main, now) | none, none | none (18 mm), none | 5 (174 mm), none |
| objects against men deeper than 2 cm | none, none (20 mm: the old front wheel by the far gun man's shin, a frame; 19 mm: the board's pole and the near gun man's arm) | none (13 mm), none (16 mm) | 8 (160 mm), none (12 mm) |
| a man against his own car | none, none | none, none | none, none |
| two men nearer than 0.6 m | none, none | none, none | 5, none |
| a man or an object on the fast lane | none, none | none, none | 7886 frames (0.77 m), 7661 frames (0.18 m) |

On the author's stop the box's lane edge is 2.25 m from the car's middle: the far side's men at their wheels reach past
it, by 0.18 m at most now (a carrier's forearm), 0.77 m on main. A planted foot slides 16 mm at most in every crew (22
mm on main on the author's stop; 39 mm in this review's first census: the far corner man's knee, up in 0.5 s). The
stops' lengths are main's: Brianza 19.31 and 20.21 s, Le Mans 19.31, 129.15, 98.22, 96.92, 91.62 and 77.59 s, the
author's stop released 79.26 s after it stood; the jacks' law Brianza 1.87 and 7.21 s, Le Mans 1.47 and 116.27 s, the
author's stop 10.42 s (10.47 on main). The set's pops: 237 frames over 2 cm, 4 over 5 cm (the near gun man's and
carrier's way out, 6.1 cm, as before).

How robotic it looks, measured on the clips as each man's plan plays them (the life apart) against main, the author's
stop's crew: frozen frames (every joint under 3 degrees a second) 971 against 849 (the ten men main had: 425, the
longest 0.87 s against 5.00), the share of the generator's own keyed frames 17 % against 33 % (the damage crew's four
men now at work through the repair, their rounds keyed: 22 % on the ten men main had), steps started on the same frame
by two men or more 12 against 18 (the pieces' two men together, the gun men and carriers at the game's moments), pose
jumps over 15 degrees from one step to the next 33 against 45 (in 59 and 91 step changes; the port blends them over up
to 0.5 s). On the poses as the port draws them (the life in), frozen frames in the men's work: 110 of 5826 on main (1.9
%), 43 of 14758 now (0.3 %); in their waits 1494 of 41865 (3.6 %) against 350 of 33239 (1.1 %).

#### The fast lane's edge kept (11 December 2026)

On the author's GTPC stop at Brianza_ItalianGP the fast lane's edge is 2.25 m from the car's middle, and the far side's
wheel men's clips have their hips 2.17 m out: standing by the car through the long repair their hands were up to
0.18 m in the fast lane (7661 frames). Each man is now moved in so that none of his joints (hips, arms, legs) comes
nearer its edge than 0.1 m, whatever his clip's place (`crew_frame.c` `lane_in`, in `keep_in_box`): that move made
no faster than 0.6 m/s and eased back no faster than 0.05 m/s (his feet not sliding with each swing of his arms). Not
on his walk out and between his wheels (`Out`, `Move`): the new wheels lie there by their hubs, and moved in he walked
into them (73 and 104 mm). On his stop: no frame in the fast lane once the wheel men are at the car; 129 frames left
on their walk out (0.176 m deep, their arms, as they come round the car's tail); no man in another, no object in a
man deeper than 2 cm, his own car 0, the stop 79.26 s as before. At Brianza and Le Mans nothing changes (their lanes
are wide enough): the same census and stops.

#### The wheel's pace: the new one on as the old one is off

The user's rule of 10 December 2026, from a real GT corner: the nut off in about a second, the old wheel off and the
new one on in about a second and a half, the carrier putting the new wheel on the moment the old one is off its hub
(already held there, no wait, no walk between), the gun man screwing at once, in about a second. Before, each corner
was the gun man's whole Work (his nut off, the old wheel pulled, pushed off and rolled to where it lies), then the
carrier's whole Mount, then the screwing: about 9 s a corner.

- **The clips** (`tools/pitcrew/gt_wheels.py`): the gun man's gun onto the nut 0.15 s (`GUN_ON_S`), the nut run off
  0.5 s (`GUN_SPIN_S`), his left hand round onto the tread 0.2 s (`GRAB_S`), the wheel pulled 0.3 s (`OLD_PULL_S`)
  straight off its hub and then along the car on its way (`OLD_PULL_FWD`, 0.22 m), let down onto its tread 0.05 s and
  pushed off at 4 m/s (`OLD_PUSH_V`), his hand lifted off it and on after it (`PUSH_FOLLOW`); his part over there
  (`DoneAt`), the rest of his Work only the old wheel rolling on to where it lies. The carrier stands by his hub
  nearer (the near side's `NEAR_BY_X` 2.15 m from the car's middle, before 2.60: his way in to the hub one step at most)
  and his Mount is quicker (down 0.3 s, up 0.3 s, in 0.35 s, home 0.12 s, hands off 0.12 s, a step back 0.35 s); the
  screwing: the gun back onto the nut 0.25 s (`GUN_BACK_S`), the nut run on, its last turn, the gun off it
  (`SCREW_S`).
- **When the carrier may come in** (`FreeAt`, made by the generator: `gt_wheels.py` `free_after`): the first frame of
  the gun man's Work from which the new wheel, all through the carrier's Mount, stays 3 cm (`WHEELS_CLEAR`) from the
  old wheel at the same moment of the Work (both as drums of the tyre's radius and width) and 6 cm (`HAND_R`) from the
  gun man's hand on it. `OnAt`: that long into the Mount the new wheel is home, his palms off it and his step back
  begun (`SCREW_AFTER_AWAY` of it: his arms out of the gun man's way to the nut).
- **In the game** (`crew_steps.c` `side_times`, `wheel_work`): the carrier's Mount starts `FreeAt` into the gun man's
  Work, the gun man's screwing once the new wheel is on and his own part is over (`max(FreeAt + OnAt, DoneAt)`), the
  whole at the windows' pace as before; with the minimum stop (paced), a carrier who comes later than that (the near
  one, his new rear wheel stood by its hub first, on a stop without fuel whose wheels go up as the car stands) has his
  gun man wait at the wheel in his `Steady` (`Hold2` at the second) and start his Work so late that the old wheel is
  off as the carrier comes (`sync_work`): at Brianza the near front corner's old wheel waited 1.33 s off its hub for
  him, 0.46 s since; the screwing, the drop and the release are where they were (they waited for the carrier
  already); meanwhile the gun man's Hold (gun at his hip) and the old wheel rolls on (`crew_frame.c` `wheel_spans`: a
  wheel carried in a man's clip after the step that carries it ends plays on in that clip, at its own rate,
  `Hold.own_rate`, never frozen at the step's end). A set without these keys keeps the one after
  the other.

#### The GT set's places in the box

The GT set's places are written in the set's frame (`tools/pitcrew/car.py`: the lane side `x` positive, forwards `z`
positive, its origin the car's front at its stop: the car's nose at `z` 0, its tail at -4.70, its half width 0.99 m),
and moved to the real car each frame (`crew_frame.c`: the car's hubs, its glass, its filler and its nose as drawn:
**Their places on the real car**, above). The box (`crew_bodies.c` `crew_box_limits`, the author's rule of 10 December
2026: every man's places from the real car and the real box, whatever the car's length and width) is the car parked
on its mark and the ground round it: its lane-side edge 1.4 m beyond the car's far side (`BOX_LANE_M`: a man kneeling
at a far wheel and the wheel he changes), never past the fast lane's edge (`CrewView.lane_edge`); its ends half the
way to the next car's middle ahead and behind (the cars of a row stop the same way on their marks). Each man's
anchor's move never takes his hips past the edge or the ends, 0.3 m inside them (`BOX_KEEP_M`), farther than his
clips' own place already is (`crew_frame.c` `keep_in_box`); the journal says each man moved so and how far (`kept
inside the box`).

Who waits where as the car comes (the set's frame, metres): the wheel men in their garage (`gt_wheels.py`, the
garage's front `x` -6.4: the near gun man at -6.3, -1.30, the near carrier at -6.3, -3.90, the far gun man at
-6.3, -0.15, the far carrier at -7.1, -0.25, each with his new wheel at his left), the board man at his post
(`gt_board.py` `POST`, -2.40, -0.15), the windscreen man at his (`gt_screen.py` `POST`, -5.2, 0.9), the fuel man a
step from the car with his nozzle (`gt_fuel.py` `WAIT`, -3.9, -2.75), the air-jack man at his post beside the near
rear corner (`gt_jack.py` `POST`, -2.1, -5.0): out of every way in an AI car takes into its box (it comes from the
lane at an angle, its nose swinging towards the garage, and a neighbour's tail swings through the far side as it
turns in). The
far wheel men cross ahead of the nose (`FAR_OUT_Z` 0.80 m ahead of its front: the set's `FrontRoom`) only once the car
stands, and go down its far side at `FAR_RUN_X` (2.30 m from the car's middle), inside the box.

#### The wheels on the ground

A wheel off its hub stands on its tread or lies flat where the set leaves it, in the set's frame, and the port lays
it on the ground where the car stands ("A wheel on the ground stays where it lies" above). In the GT set
(`gt_wheels.py`):
- a new wheel is rolled from the garage beside its man, upright, his hand on its top (`roll_out`), and stood by its
  hub (`Side.stand_by`: 2.15 m from the car's middle on the near side, `NEAR_BY_X`, 1.95 m on the far side,
  `FAR_BY_X`; 0.57 to 0.70 m along the car from its hub, the carrier's side of it), its rim turned a little from the
  car's side; the far gun man lets his go where it rolls by the rear hub, and his carrier turns it to the hub as he
  takes it in his `Close`;
- an old wheel pulled off its hub (0.32 m along its axle in 0.5 s, `OLD_PULL`) is let down onto its tread in front of
  the gun man (`OLD_OUT`, 0.32 m out from the hub), pushed off along the car past him (his hands on it for 0.45 m,
  `OLD_PUSH_M`, at 1.5 m/s as it leaves them), rolls on straight past his knees (`OLD_PASS`), turns out on a 0.8 m
  radius (`OLD_TURN_R`) until its rim is turned from the car's side (`OLD_TURN`), slows to a stop 1.30 to 1.55 m from
  the car's middle (`OLD_REST_X`) and falls over outwards in 0.55 s (`OLD_TIP_S`) to lie flat, face up, about a metre
  along from its hub (`OldRoll`): never lifted round the man (a wheel and tyre weighs about 23 kg), its whole tyre
  inside the box's lane-side edge, out of the car's way out and of the men's places; the near front one is rolled
  straight on and laid nearer the car, inside the board man beside its nose; the far front one rolls on farther back
  before it falls (`OLD_TURN` 0.15), by the rear wheel, where the car's way out never goes.

#### The GT set's men apart

The journal's check of the men as drawn (`crew_bodies.c`, port tool, every crew with the test word `crewlogall`, the
player's otherwise; it changes nothing drawn): each man is a set of capsules round his bones as posed (his helmet,
hips, chest, arms, hands, legs, feet and toes, 19 parts: the GT mechanic's skin and overalls measured round each
bone's axis, `tools/pitcrew/anatomy.py`), each tool he holds its boxes (its mesh's, bone by bone), each wheel off its
hub its tyre's cylinder. Every frame of the stop it measures, and says once a stop by pair (the deepest, the parts,
when, their steps):
- two men of a crew into each other deeper than 1 cm (`BODY_TOUCH_M`, the author's rule: a contact the eye sees),
  a tool or a wheel into a man who does not hold it, a man into another crew's man or car;
- a man, a tool or a wheel out of his box (beyond its lane-side edge, or past its ends: "The GT set's places in the
  box");
- his own car coming in (its last way in within 12 m of its stall, `SWEEP_OWN_M`) and leaving (from its release until
  12 m), a neighbour's coming in within 8 m of its own stall (`SWEEP_NB_M`): no man, tool or wheel in its way;
- each man's feet sliding on the ground (a foot's ball 3 cm or less over his ground is down on it, `PLANT_UP_M`): the
  most, and the most while his place was kept inside the box;
- each man's longest step out of a moving car's way (`crew_feet.c` `feet_yields`).

Its lines: `pitcrew: crew N bodies: <what>: <n> pairs, <n> frames`, then one line per pair (`<role> (<part>, <step>)
into <role> (<part>, <step>) <mm> mm at t=<s>, <n> frames`), or `none`; into another crew's man, its frames and the
deepest, then one line per man of this crew (`<role> (<part>, <step>) into another crew's <role> (<part>) <mm> mm at
t=<s>, <n> frames (set frame <x>,<z> and <x>,<z>)`: with a set of `Mods/PitCrew` and the pack's men that complete it,
whose place troubles whom, and where the two stood); another crew's wheel off its hub into a man of this one, only
when one was (`another crew's wheel into a man: <n> frames`, then a line per man: `another crew's new FL wheel
resting into <role> (<part>, <step>) ...`, or `in the hands of its <role>`): the wheels a set of `Mods/PitCrew` lays
down before its car comes in are in the lent men's way as much as in its own men's (`other_wheels`). The
author's rule for the men themselves (0.6 m at least between any two, or one waits for the other) is the clips'
(`crew_jobs.c` `JackWalks`, the steps' times): **The author's second review**, above.

#### The air lance on the car

The air-jack man's lance (`crew.ini` `Lance=`, the node of his lance in the model) is fixed to the car as it is drawn
from `PlugAt` in his `Plug` to `UnplugAt` in his `Unplug` (`crew_jobs.c` `lance_on_car`): where the clips had it on
the car at `PlugAt` (`CrewView.car_m`), so that it rises and comes down with the car on its jacks, whatever the real
car's valve height; the lance's child nodes go with it, his hands on it with them (`hands_with_tool`), and his hose's
end at the lance's back.

#### The crew's soft hoses

A man's hose (`crew.ini` `Rope=<first node>,<last node>`, a chain of nodes in the model: the air-jack man's air hose
from his lance to the garage's air line, the fuel man's from his nozzle to the fuel rig's boom) is moved as a soft hose
instead of the stiff line the clips bake (`crew_rope.c`, on `crewhose.h`, the fuel trolley's hose model: "The fuel
trolley of a private build" above; the trolley's hoses stay its own). The clips give its two ends each frame; between
them it falls, swings, settles and lies on the ground, keeps its length and stays out of the car and of the man's body
(8 passes of its constraints a step, `ROPE_ITERS`; its surface 2 cm off the ground, `ROPE_RADIUS`; its last 0.4 m at
the man's tool may touch the car, the valve or the filler, and his hands, `ROPE_FREE`). A jump of the clock longer
than 0.25 s (a new stop, a jump of the replay: `ROPE_JUMP`) starts it again from rest. Nothing of the simulation is
read or written.

## Dynamic sky, clouds, weathers and storms (the port's own)

24 November 2026. **This is not a feature of the game.** rFactor 1.255 has no sun, moon, stars or clouds of its own:
its sky is the pictures of each track's `SKY` material (`spec_ciel.md` §2.6, `spec_meteo.md` §2.4); its weathers
change only the fog's planes and, at Lienz alone, the drops (`spec_meteo.md` §0, §3, §4); its storms are events
without a picture, whose thunder files no installation has (§5.2); its selector offers Sunny, Overcast, Raining and
Monsoon (§15). The port adds, by named choices of `port.h` (each at 0 is the game exactly), a dynamic sky drawn on each
track's own dome, the scene's light that follows it, a weather that changes during the session ("Variable"), the
storms' lightning and thunder, and the rain on every track. The user's wish (23 November 2026).

**What the player sees.** The track's dome shows the atmosphere of the game's hour (blue by day, the sunrise's and the
sunset's colours, the blue hour, the night with its stars and its moon), the sun's disc and its glow, and clouds marched
through a noise volume: scattered cumulus in Sunny, a low deck in Overcast, a dark nimbostratus in Raining, towering
cumulonimbus in Monsoon, all carried by a wind on the weather's clock (faster with the time scale). The scene's light
follows: the sun reddens and dims near the horizon, dims when a cloud crosses it (its shadows then soften by the game's
own rule), overcast and rain darken the ambient and the fog. In a storm the bolts strike under the clouds and flash the
scene and the clouds, and their thunder is heard, a near thunderclap or a far rolling, after the light by the sound's
delay. When it rains, the drops fall on every track, and the rain is heard.

**The sky** (`sky.c`, `sky.h`; `track_sky.c` `sky_dome_pass`, `sky_dome_loaded`; `shaders.c` `shader_sky_ready`,
`shader_sky_bind`; `gfx.h` `GfxProgFeat.sky`, `GfxSkyParams`; `platforms/pc/src/vulkan/vk_prog_glsl.c` `sky_vertex_glsl`,
`sky_fragment_glsl`):
- **The dome**: the meshes of the instance `SKY` under `SKYBOXI`, the one whose material the game gives its pictures (all
  the installed ISI tracks and the RallyWorld ones have it: one batch, 262 to 1,090 m from the eye). They keep their
  place (the game's rule of the sky following the camera, `spec_ciel.md` §2.2) and are drawn first in the sky's pass,
  opaque, by the sky's program in place of their material; the rest of `SKYBOXI` (the distant scenery, the horizon, the
  clouds' layers) is drawn over them as the game draws it, the track's painted cloud layers left out with
  `~Sky Track Clouds` 0 ("The track's painted clouds under the dynamic sky (port choice)"). Without a `SKY` instance,
  the game's sky.
- **The program** (its text written once in `sky_program.c`, `sky_program_text`; the PC's backend maps it to GLSL), per pixel
  of the dome, from the direction of the eye: the air's single scattering on a spherical planet (Rayleigh's air, Mie's
  haze with Henyey-Greenstein's phase, an ozone layer), the sun's transmittance read in a table of the atlas; the sun's
  disc (0.00465 rad, limb-darkened) and corona; the moon (the race date's place in the lunation of 2005, the game's year,
  its direction as the game's sun of that moment ahead by the lunation; its phase lit by the sun, its seas from the
  noise); about 2,500 stars above the horizon, turning about the world's axis with the hour (the game's `Latitude` and `NorthDirection`),
  twinkling, under the sky's light; the clouds (below); the bolt; then the exposure (the zenith's light brought most of
  the way to a fixed level: the eye's adaptation), a tone curve and the display's gamma, and the game's own veil of the
  dome by the scene's fog (its fog at the dome's distance, or at the scene's `SkyFogDistance` ("Large scenes"), whole
  at the horizon, a third at the zenith).
- **The clouds**: a march through the layer's shell (its base and top by the kind of cloud) of `~Sky Cloud Steps`
  samples, empty space crossed twice as fast; the density is a Perlin-Worley shape carried by a height profile per kind
  (stratus, cumulus, cumulonimbus), cut at a threshold that leaves the coverage's share of the sky covered (thresholds
  measured on the volume once a run for the kinds and the anvils, read between them every frame), varied over a 48 km weather map, eroded by
  Worley detail; lit by the sun (by the moon at night) through a five-sample march toward it, Beer-Lambert with a powder
  term and three octaves of multiple scattering, a two-lobe phase, an ambient from the sky above and the ground below;
  faded into the sky with the distance. The weather's conditions give the coverage, the kind and the darkness (Sunny
  0.30: 0.32 scattered cumulus; Overcast 0.65: 0.82, a low deck; Raining 0.82: 0.97, dark; Monsoon 0.94: 0.99,
  cumulonimbus, nearly black), smoothed over 8 s; the wind (2 to 16 m/s, drawn from the session's seed) moves them on the
  weather's clock: where they stand is a function of the weather's time (`weather_time`), so that a replay shows them
  as the session had them. The sky reads the conditions of the next ten minutes too (`weather_cond_ahead`): it thickens
  and darkens before the rain comes.
- **The noise volume**: 64³ voxels tiling (RGBA: the Perlin-Worley shape, two Worley sums, a Perlin sum), made once per
  run at the first track (0.36 s on the PC), stored as 8 × 8 slices of 66 × 66 texels with their border in one RGBA8
  texture of 528 × 600, under which the table of the air's transmittance (128 × 64) is written. The port's own data.
- **On the console**: the Vita's backend makes no such program (`gfx_vitagl_prog.c`) and `~Dynamic Sky` is 0 there: the
  game's sky, or its light version without the clouds' march, `~Light Sky` ("A light dynamic sky on the console (port
  choice)").

**The sky turned to the game's light** (24 November 2026, `track_tod.c` `tod_compute`). The game's directional light is
(P_x, −|s|, P_z) (`spec_meteo.md` §2.3): it comes from (−P_x, |s|, −P_z), the sun's azimuth turned by half a turn. The
port's sky, its sun, its moon and its stars, is turned the same way (half a turn about the vertical: a rotation, the
sky stays a sky; the hour, the height of the sun and the moon's phase unchanged), so that the sun's disc stands where the
scene's light and the port's shadows come from (before: the disc on the side opposite to the lit faces).

**The sun, the moon and the stars follow the game's hour** (checked 24 November 2026): `track.c` `tod_update` gives
the sky the hour of the weather's clock (`weather_day_hours`: the session's start plus its time times the weather's
scale, so `RaceTimeScale` and `TimeScaledWeather` move them as the game's light) at every frame; the sun's disc, the
moon (its place and phase from the race date) and the stars (turning about the world's axis by the hour angle) are
computed from it in the program. Pictures: `sun_1700_*` (the same session at 17:00 and 17:54, time scale 60),
`moon_a`.

**The scene's light and the physical sun** (`~Sky Scene Light`; `sky_scene_light`, `track_tod.c` `tod_apply`). The sun's
direction is the game's light's (`Latitude`, `NorthDirection`, `RaceDate` of the GDB and the session's hour,
`spec_meteo.md` §2.2; without `Latitude` the game has no sun and nothing changes). The choice makes the colours the drawing reads the
atmosphere's: the sun's colour is the GDB's full day times the air's transmittance at its height against the zenith's,
faded below the horizon, times the share of it the clouds let through at the camera (the same clouds, marched along the
sun's ray on the processor, smoothed over a few frames), less with a full cover; the ambient goes from the GDB's night
toward its full day with the zenith's light (to the power 0.3, as the eye adapts), plus a share of the sunlight the
clouds take, darker under rain; the fog is the hour's, greyer and darker under clouds; a bolt flashes the ambient and the
fog. The light's direction, the brightness the AI and the HUD read (`track_brightness`) and the shadows' rule stay the
game's: the cast shadows soften and vanish by the game's own rule as the sun's colour falls toward the ambient
(`spec_ombres`, the strength 1 − w).

**Each session its own sky** (24 November 2026; the user's wish: "the same clouds at the same place at every
start"). At each session's restart `race_weather.c` draws a new 32-bit seed (`weather_new_seed`: the clock's microseconds and
a count, mixed; never 0), written to the log (`weather: session N seed 0x…`) and recorded in the replay (the port's
event, class 7, `REPLAY_EV_WEATHER_SEED`: the seed and the Weather mode, with the session's first weather state). Every
draw of the weather's own sequence at that restart starts from it (`WeatherSetup.seed`: the Variable weather's
chronology, the storms, the projection's e), on the main thread: the same seed gives the same rain, wet track and
drying at 0 and 2 workers. The port's sky starts its own sequence from it (`sky_session`): the wind (2 to 16 m/s, any
direction), where the clouds stand, their coverage and kind about the weather's (up to 0.12 for the session and 0.08
more by a drift of periods 15 to 40 min of weather time, less toward a full cover), their size (0.7 to 1.4) and the
layer's height (0.85 to 1.2): a Sunny sky goes from a few clouds to half a sky of cumulus, an Overcast one from a broken
to a closed deck, and each moves a little during the session; the weather's own conditions (the simulation's) stay the
mode's. A replay played from its file draws the chronology and the sky again from its seed (`weather_replay_seed`,
`race_replay_map`). The test word `wseed=N` fixes the seed (tests, pictures, the smoke); with the default weather
(Sunny) the simulation does not read it (no rain, no storm, the projection read by the monitor only): the PC smoke is
identical byte for byte whatever the seed.

**The weathers and "Variable"**. The four of the game are drawn as above. With `~Variable Weather`, the weather's spinner
has a fifth entry, `Variable`; the player file keeps the game's 4 ("Changing weather", `spec_meteo.md` §15: the real
game reading the profile runs its own changing weather; a new number would give it an absurd monsoon), and the port
reads 4 as `WEATHER_MODE_VARIABLE` (`race_weather.c` `weather_option`; the test word `weather=6` too). At each session's start
`weather.c` draws a chronology from the session's seed: spells of clear (0.03 to 0.28), fair (0.30 to 0.56), cloudy
(0.58 to 0.64), overcast (0.645 to 0.70), drizzle (0.71 to 0.77: rain 0.03 to 0.23 by the game's law), rain (0.77 to
0.88: 0.23 to 0.60) and downpour (0.88 to 0.99: 0.60 to 0.97, the storms' rain) weather, each held 15 to 60 min of
weather time and followed by the next by a table (mostly a neighbour, now and then a front that jumps from clear to a
downpour); inside a wet spell the rain's strength wanders (its target drawn again at each step with an even chance),
and a fair or cloudy spell has showers (a cumulonimbus passing: the conditions toward 0.82 to 0.97 for one to three
steps); the conditions glide half of the way to the target at each step (one every 3 to 7 min), the air of the daily
law of the modes 0 to 3 at the step's conditions; then the game's update follows these
steps as a GDB block's: clouds and rain from the conditions, the track's wetness and its drying, the storms of the
session, the monitor's current and projected weather. Its rain wets the track and the grip follows by the game's own
physics (`WetLatLong`, `spec_annexes_physique.md` §6), deterministic: the draws happen at the restart, on the main
thread, from the weather's sequence, never `gamerand.h`.

**Rain and storms in the sky** (24 November 2026, the user's pictures: "storms and heavy rain under a sky that looks
clear"). The deck of a rain hangs lower (a third lower in a downpour) and its base is uneven (the shape's height
profile moved by the volume's Perlin: ±15 % of the layer); its parts are lit by the ambient through the cloud above
them (thick masses darker), with darker and lighter masses at 1.2 and 4.8 km under a dark weather; the clouds' ambient
is the zenith's light greyed under a cover (the light they scatter themselves, not the clear sky's blue); far clouds
fade toward the deck's grey (no longer the clear air's); under the base the rain hangs in veils along the way to it,
thicker in its shafts (the weather's map), up to a grey horizon; a bolt lights the clouds about it from inside. The
eye adapts to the cover (the sky's exposure up to 1.5 times the clear sky's). With `~Sky Scene Light` the scene's
ambient is darker and colder under the rain (−55 % and a grey-blue tint at the darkest), its fog greyer, and the rain
and its mist bring the fog's distances nearer (half in a downpour; the game's fog planes, `track_fog_planes`, unchanged
for the AI and the HUD).

**Under the storm the sky no longer clears; the clouds no longer jump** (25 November 2026, the user's report: as a
storm came, conditions 0.97 and rain 0.9, the sky cleared instead of closing, with a large pale arc, often a crescent,
stretched sparkling patches, a sharp vertical seam and flat blue-grey areas with white shreds, from a forced coverage of
0.7 and 0.8 on; at 0.88 with the kind 0.5 it was right; and the clouds' shapes jumped from a frame to the next while the
weather changed). Three causes, all in the port's sky (`sky.c`), none in the weather:
- **The cut divided by nothing.** The density is the shape's excess over the coverage's threshold as a share of the
  room left above it up to 1, (shape − t) / (1 − t), which supposes a shape of at most 1. The anvil of `~Sky Variety`'s
  storms raises the cumulonimbus' profile over its last third up to 1.9 times (`hgrad`): the shape then passed 1, and so
  did the thresholds of the lower coverages (measured on the volume for the kind 1 with its anvil: 1.38, 1.20, 1.16 and
  1.12 at the shares 0, 1/4, 1/2 and 3/4 of the sky). Above 1 the share changed sign: the shell's empty parts filled
  whole (the flat blue-grey) and its dense parts emptied (the white shreds); where the threshold crossed 1 (a coverage of
  about 0.78, anywhere between 0.3 and 1 over the weather's map, whose spread is 0.46 for that regime) the share was
  divided by nothing: the sparkles, the seam, and the clear crescent along that line of the map, where only the anvils'
  tops still passed the cut. Without an anvil (the kind 0.5) the shape stays under 1, hence the right sky at 0.88. The
  profile is now divided by its highest value (1 + 0.9 × anvil × the cumulonimbus' share, the processor's `hgrad` and
  the program's `sk_hgrad`): the shape stays in 0..1 and the anvil still spreads the tops (the profile raised there
  against the rest); the cut's room is held at 0.001 at least (at a threshold of 1 nothing passes).
- **The storm's regime opened the sky.** A session draws its regimes band by band, each on its own: the seed of the
  trailer's storm (12,345) drew a low stratus deck (coverage 0.98) for Overcast, a ragged deck (0.93) for Raining and
  storm cells (0.76) for Monsoon, so that as the conditions rose to 0.97 the cover fell from 0.98 to 0.76. A band now
  never shows less cover nor less darkness than the band before it (`regimes_draw`: each raised to them, after the
  draws: the rest of the session's sky is unchanged); the storm's cells keep the deck's cover under their own kind,
  anvils, thickness and darkness, and the sky only darkens and closes as the weather worsens.
- **The thresholds jumped.** They were measured again at once whenever the kind of cloud had moved by 0.04 or the
  clouds' size by 5 %: every such moment, the cut of the whole sky changed in one frame. They depend on the kind and the
  anvil only (the profile); they are now measured once a run (`thr_table`, 6.8 ms on the PC at the first session) for the
  kinds 0, 1/16 .. 1 and the anvils 0, 1/2 and 1 (an anvil acts above the kind 1/2 only) on the volume read at the
  clouds' size 1 (the share of the columns over a threshold is the volume's, whatever the scale it is seen at), and read
  between them every frame (`thr_update`): the cut follows the weather continuously.
Checks (pictures kept outside the repository, `captures/skyfix/`, 960 × 540, the trailer's storm on Brianza_JR, seed 12,345, time scale 10, the
weather from 0.30 to 0.97 between 90 and 150 s): the storm at 185 s (`storm_185s_*`) and the change from 95 to 185 s
(`change_95_to_185s_*`), before and after; a monsoon from the start, natural and at the forced coverages 0.7, 0.8 and
0.97 (`storm_natural_*`, `storm_0.7_*` ...); over 95 to 130 s, the sky's mean change from a frame to the next
(`jumps_95_to_130s.png`, 480 × 270, a frame in two): before, outside the flashes, single frames of 5.1, 25.2 and 1.7
levels at 96.1, 108.9 and 127.1 s against a median of 0.2 (`jump_108.9s_before.png`: the two frames); after, none above
1.1.

**Clouds with volume** (`~Sky Cloud Volume`; 25 November 2026, the user's report: the clouds sometimes looked flat,
"almost as if it were only a texture"). Why they looked flat (the clouds' march of the program, `sky.c`):
- the march's step (about 100 m overhead, up to 1 km toward the horizon: `~Sky Cloud Steps` samples through the layer)
  is far longer than the depth a cloud's light comes from (its mean free path, tens of metres): the pixel took the light
  of one sample at a random depth up to a step inside the cloud, where the sun's light is gone on the lit side as on
  the other;
- the sun's light was marched from 7 % of the layer's thickness (85 to 170 m for a cumulus) in growing steps: even a lit
  surface counted several optical depths of shadow;
- the density is the shape's excess over the threshold as a share of the room above it, about 0.1 to 0.3 inside a
  fair-weather cumulus: an optical depth of about 10 across it, which the light crossed nearly everywhere;
- the powder term doubled the light of the inner octaves (their extinction 0.35 and 0.12 times the first's), and the
  ambient grew with the density with no cloud above to dim it: the inside and the shaded side as bright as the lit side,
  and the tone curve's shoulder (Reinhard, then the display's gamma) pressed what was left into the last tenth of white.
With `~Sky Cloud Volume` (PC 1; Vita 0, where the game's sky is drawn): where the march enters a cloud its surface is
found between the last empty sample and the first full one (the step halved four times, then the crossing read between
the two last points), and the cloud's light is read half a mean free path inside it; the sun's light is marched from
there in six doubling steps from 25 m (to 1.6 km), the first three through the eroded detail (the billows shade one
another); the light's density is the cut's share steepened, full at a quarter of the room (a cumulus' water rises
within tens of metres of its edge; the eye's opacity stays the first version's: the clouds' extent and the coverage are
unchanged); the octaves' extinction is halved at each as their weight, and the light diffused through the cloud is
added (a slab's transmission 1 / (1 + 0.11 depth), forward scattering of g about 0.85, at a quarter of an even phase:
sunlight's grey in the shade rather than the sky's blue); the sky's light from above comes through the cloud over the
point (its depth read 50, 275 and 725 m up, the same transmission). Lit tops and sides, grey bases and hollows, dark
cores with bright edges against the sun; the storm's deck, already opaque and lit by its ambient, is unchanged. The
weather map's threshold of the sample serves the reads about it (the map moves over tens of kilometres): the light's
reads cost one read of the volume each, not two. Cost (RTX 4090, 1,920 x 1,080, 8 samples, Brianza_JR at 9:00, the view
held 60 s above the trees, the frame's GPU time of the lowest `prof vk` lines, the GPU shared with other work): a field
of cumulus (seed 6) 1.05 to 1.16 ms a frame before, 1.28 after; the storm (seed 12,345, conditions 0.97) 1.55 to 1.60
ms before, 1.69 to 1.77 after: about 0.2 ms at this size, the march's few more reads where it meets a cloud. Pictures
(kept outside the repository, `captures/skyfix/`): `volume_cumulus_*` (seed 6, the four sides of the main straight seen from above the trees,
then four of them at 20 degrees: the sun behind, beside, ahead), `volume_storm_*`, each `_before` (0) and `_after` (1).

**Storms** (`weather.c` `storms_prepare`, `weather_fx.c` `wfx_storm`, `sky_lightning`). The game's law of the storms is
kept (`spec_meteo.md` §5.2); each storm's lightning and thunder now carry the delay between them. The port's sky puts the
bolt 343 m a second of that delay away (a lightning without thunder 6 to 12 km away), at an azimuth of its own: a jagged
stroke from the clouds' base to the ground with its glow, seen through the rain, four strokes over 0.4 s, the clouds lit
from inside around it, the scene's ambient and fog flashed (`~Sky Scene Light`).

**Rain** (`~Rain On Every Track`; `track_gdb.c` `tdf_load`, `particles.c` `particles_declare_own`). A track whose TDF
declares no drops takes the one installed line that does, Lienz's (`Reaction=rain Tex=raindrop.tga Max=4096
Scale=(0.5,0.5,0.3) Particle=Plane+Deformable`, its commented template in every other TDF), drawn by the game's law
(§4.1). Its reserve and its emission draw from a sequence of the port's own (never the effects' shared tables, which the
AI reads, nor the game's `rand()`): the simulation is the same with it or without it.

**Sounds** (`~Weather Sounds`; `sound.c` `sound_weather_session`, `sound_weather_thunder`, `sound_weather_rain`; the
pack of `packs/weather/`, recorded by the project's author, MPL-2.0, `packs/weather/LICENSE.md`). From `~Weather Sounds
Folder` (else `plat_weather_dir`: `weather/` beside `rfpc.exe`, copied by the PC's build; `app0:weather` in the VPK,
unless `ux0:data/rfvita/weather` exists; `WeatherDir` of `rfpc.ini`): the rain's loop streamed while it rains, at the
square root of the rain's share, muffled in the cockpit, paused with the game; a storm's thunder at its event's time, a
thunderclap (`thunderclap1` to `8`) under 1.5 km, a rolling thunder (`rolling_thunder1` to `5`) beyond, louder the nearer
and the stronger, a variant drawn from a sequence of its own (never the simulation's), in place of the game's
`Ambient\thunder_N.wav`. The thunders are loaded with a session whose weather has storms (8.7 MB), the rain read from its
file. The files stay WAV (mono, 16 bits, 22,050 Hz): the port's mixer reads them as they are.

**The port's choices** (`port.h`; each can be set in `rfvita_options.ini`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Dynamic Sky` | 0 | 1 | the `SKY` dome drawn by the port's sky (above); 0: the game's sky pictures. Read at a session's start |
| `~Sky Cloud Steps` | 0 | 64 | the clouds' march samples per pixel (8 to 256): the quality and the cost |
| `~Sky Cloud Volume` | 0 | 1 | the clouds' light resolved at their surface: lit tops and sides, grey bases and hollows (above, "Clouds with volume"); 0: the first version's light |
| `~Sky Scene Light` | 0 | 1 | the scene's sun, ambient and fog colours from the sky's atmosphere and clouds (above); 0: the GDB's colours of the hour |
| `~Variable Weather` | 1 | 1 | the spinner's fifth entry `Variable`, saved as 4 and read as the port's weather; 0: 4 is the game's mode 4 and the spinner has the game's four entries |
| `~Weather Sounds` | 1 | 1 | the rain's loop and the thunders of the pack; 0: the game's (its absent files: silence) |
| `~Rain On Every Track` | 0 | 1 | Lienz's drops on a track whose TDF has none; 0: drops only where the TDF says |

A text key names the sounds' folder (no `port.h` line): `~Weather Sounds Folder`.

**Determinism.** The sky, the scene's light, the drawing of the drops, the bolts' places and the sounds' variants read
the weather and never write it; the Variable weather and the storms' delays are drawn at the session's restart from the
session's seed, on the main thread. The PC smoke (default weather, every choice at its PC value): `sim` lines
identical byte for byte at 0 and 2 workers and to the reference of `main`; the harness: 32 outputs identical (float and
PC).

**Cost.** PC (RTX 4090, 3,440 × 1,440, 8 samples, Brianza at 13:00 in Sunny, the view raised 25°): GPU 1.65 to 1.73 ms a
frame against 0.63 to 0.70 ms with `~Dynamic Sky` and `~Sky Scene Light` at 0, so about 1.0 ms for the sky at 64 steps
(the first version, 96 steps with the air's transmittance marched in the pixel, cost 2.7 ms; at 32 steps the clouds
cost about a third less again); the processor 0.004 to 0.009 ms a frame (the atmosphere of the hour once a frame, the
sun through the clouds, the blocks); 0.36 s once per run for the noise volume; the drops as the game's at Lienz
(`spec_meteo.md` §9). **Vita**: the march would cost hundreds of milliseconds a frame on the SGX543MP4+ (960 × 544,
about 20,000 operations a pixel): `~Dynamic Sky` and `~Sky Scene Light` stay 0 and the game's sky is drawn; the Variable
weather costs its chronology at each restart (a few hundred steps, under 0.1 ms) and the storms' preparation the game's
weather already does; the sounds: the rain streamed from the card, the thunders (8.7 MB) loaded only for a stormy
session; the VPK grows by 13 MB.

**Checks** (PC, windows taken by their handle, `drive log nopad track=… look=P,H skytest=… weather=N starttime=M`; the
test words `look=P,H` and `skytest=C,K,S,A` are port tools, `main.c`):
- Brianza_JR, Montreal_GP and RallyWorld's CrimsonRoad (a test root of junctions): the dome found (`sky: dynamic sky on
  … 1 dome batches of SKY`), the sky at dawn, noon, dusk and night, the four weathers, the moon and the stars;
- Variable at the time scale 60: the conditions 0.70 → 0.65 → 0.67, the clouds opening and closing over a session;
- a monsoon: drops on Brianza (`tdf: no Reaction=rain: Lienz's drops added`), two storms heard (`thunder played 2`, the
  pack's 8 thunderclaps and 5 rolling thunders loaded), the bolts seen;
- PC Debug, the validation layer: `0 errors, 0 warnings` (monsoon with bolts; Variable at night).

**What remains.**
- **Cloud shadows on the ground and dynamic sun shadows**: done (24 November 2026), "Dynamic sun shadows, cloud shadows and raindrops (the port's own)".
- **The rain's physics**: the game's own (the wetness of the track, its drying, `WetLatLong`, the AI's rain compound at
  the preparation and its wet line, the pit menu's `WetWeather`) is ported and follows the Variable weather; the game
  has no aquaplaning nor puddles (the port's own since 24 November 2026: "Standing water, puddles and aquaplaning
  (port choices)"). Checked over long Variable races, with the AI's rain tyres at a stop (a named choice):
  "AI: rain tyres at a stop (the port's choice ~AI Weather Tyre Stops)".
- **Drops on the screen and the windscreen, the rain in the air, the wet track**: done (24 November 2026), "Dynamic sun shadows, cloud shadows and raindrops (the port's own)";
  the reflections, the puddles, the lamps in the rain and the splashes: done the same day, "Puddles, reflections, lamps
  in the rain and splashes (the port's own)".
- **A sky per session, the storms' look**: done (24 November 2026), "A sky per session: regimes and layers (the port's
  own)".
- **The Vita**: a very light sky (a gradient of the atmosphere per vertex of the dome, without clouds) could be made
  later; the console keeps the game's.

## Dynamic sun shadows, cloud shadows and raindrops (the port's own)

24 November 2026. **This is not a feature of the game.** The game's cast shadows are projected maps of the meshes its
scenes and cars declare (`spec_ombres.md`), its rain is the drops of a TDF's `Reaction=rain` (Lienz alone), and it has
neither the clouds' shadows, nor drops on the screen, nor a wet look of the track (`spec_meteo.md` §4.2, §4.4). The
port adds them on the PC by named choices of `port.h` (each at 0 is the game exactly; the Vita has none of them: its
backend makes no cascade and its programs read none). The user's wish (23 and 24 November 2026).

**Sun shadows** (`~Dynamic Shadows`; `track_sun.c` `track_sun_shadows`, `sun_view_params`; `race_capture.c` `sun_cars_exec`;
`spin_draw.c` `spin_caster_pass`; `gfx.h` `gfx_sun_shadow_make`, `gfx_sun_cascade_begin` / `_end`, `gfx_sun_shadow_set`;
`platforms/pc/src/vulkan/vk_frame_shadows.c`, `vk_prog.c`):
- **The sun** is the scene's directional light (the game's, `spec_meteo.md` §2.3, toward which the port's sky is turned:
  "Dynamic sky, clouds, weathers and storms (the port's own)"): the shadows follow the hour, its time scale included,
  and the SCN's light on a track without `Latitude`. Under 1.2° of height nothing is drawn (the sun's colour is gone);
  the strength rises to 5°.
- **The cascades** (25 November 2026: five, stable; before, four, the first 16 m): five orthographic maps of
  `~Dynamic Shadow Map Size` (4,096) texels, 32-bit float depth, about the main view's eye with the reaches 1/100,
  3/100, 9/100, 3/10 and 1 of `~Dynamic Shadow Range` (8, 24, 72, 240 and 800 m: 3.9 mm, 1.2 cm, 3.5 cm, 11.7 cm and
  39 cm a texel; a ratio of about 3 from one to the next, so that a texel of each is about as large on the screen at
  its far end as the next one's at its own: Zhang et al., "Parallel-Split Shadow Maps", 2006); each a sphere about the
  eye (every direction of the view, of its side views and of a turned camera covered: turning the camera changes no
  map); 4 km toward the sun beyond the sphere, the casters past it clamped to the near depth (the depth clamp). All
  five are drawn at every frame, their fixed casters kept from one frame to the next since 28 November 2026 (below,
  "The cascades kept and the reading once a visible pixel"); the last one leaves out the cars whose shadow lies wholly short of its blend (0.8 of
  the reach before it, their sphere stretched by their shadow's length at the sun's height: `track_sphere_visible`'s
  `g_live_hole`), read from the cascades before (a car's own penumbra never calls for the last cascade).
- **Stable texels**: each map's texels lie on a lattice of the sun's plane that stays put in the world (Valient, "Stable
  Rendering of Cascaded Shadow Maps", ShaderX6, 2008; Microsoft, "Common Techniques to Improve Shadow Depth Maps"): the
  map's centre moves only by whole texels, and the lattice is anchored near the eye (`g_sun.anchor`: moved by whole
  texels of the sun's plane to within half a texel of the eye; a move along the light changes no texel), not at the
  world's origin. The sun turning with the hour turns the lattice about its anchor: a point of the map slides through
  the texels by its distance to the anchor times the turn, now at most the map's half side times the turn (0.0025 texel
  a frame at 60 frames a second at the game's pace, whatever the cascade); about the origin, a point a kilometre away
  slid by 0.15 texel a frame (the shadows' edges crawled and shimmered, the more the farther the track from its origin).
  The matrices are made and turned to the eye in double (the world's large coordinates cancel there).
- **The casters**: the track's opaque and alpha-tested lots (whole: a lot in the box untested piece by piece, the frame's
  draws' list kept), its free objects (actors, ROTATE, billboards turned to the main camera), the animated pit crew and
  every car the main view draws as it draws them (the player's in its cockpit mode in a cockpit view; its dents, the
  CPU's normals of `deform.c` included: the cascade reads the dented vertices), at the main view's LOD, culled by the
  map's box; their opaque parts only (no blended part, no reflected copy, no beam receiver). A draw in a cascade takes
  the backend's depth program of its vertex (its model-view, its position; the crew's palette; the base map's alpha
  and the material's reference when it is tested), both faces, a slope-scaled bias.
- **The reading** (`vk_prog_glsl.c` `k_sun_funcs`: `sun_term`, `sun_share`, `sun_at`, `sun_blockers`, `sun_pcf`): every lit
  program of the game (per pixel: its `Cdir` and `Cspec`, the sun's diffuse and specular terms; per vertex, DX7: its
  colour between the one without the sun, `shader_vertex_shade_body`, and the one with it) times the sun's share at
  the pixel, by percentage-closer soft shadows (Fernando, "Percentage-Closer Soft Shadows", 2005) on the cascades:
  - the cascade by the distance from the eye (blended over the last tenth of its reach into the next);
  - the point taken off its surface by 0.4 texel of that cascade along the triangle's own normal (from the
    derivatives; Holbert, "Normal Offset Shadows", 2011), the same offset for every cascade the point reads (a shadow
    keeps its place), and every reading compared along the receiver's plane rather than at one depth (Isidoro,
    "Shadow Mapping: GPU-based Tips and Techniques", GDC 2006: the plane's depth across the map from the same normal
    turned into the map): a surface lit at a low sun never shadows itself in a wide filter;
  - the blockers: 16 gathered 2 × 2 texels (the 4 × 4 about the point, then a fixed Vogel disc of 30 cm or 4
    texels), a texel blocking when nearer the sun than the plane; none: lit;
  - the penumbra's radius: half the sun's apparent diameter (`~Dynamic Shadow Sun Size`, the real sun's 0.53°) times the
    blockers' mean height over the plane (a car's shadow sharp at its wheels, a tree's soft), at least
    `~Dynamic Shadow Filter` (0.85 texel), at most 0.8 of the disc searched;
  - where that filter reads only the 4 × 4 texels about the point (a radius of a texel at most), they decide: none
    blocking, lit; all blocking, in the shade;
  - else filtered by 24 compared readings (the GPU's bilinear comparison) on a fixed Vogel disc, the same at every pixel
    (no noise, nothing that swims on the screen when the camera moves), in the cascade where the penumbra spans at most
    the smallest filter (a wide penumbra is read from a coarser cascade, as a level of detail, blended from the finer
    one over the last 40 % before it: about 3 texels at most in a filter, which 24 readings cover);
  faded out over the last fifth of the range. The main view only (the game draws no shadow in the rear view); a mod's
  own HLSL shader reads it the same way with `~Mod Shader Shadows` (`vk_hlsl.c` `sun_text`; "Puddles, reflections,
  lamps in the rain and splashes (the port's own)"); the basic program and the unlit materials do not.
- **The game's shadows**: with the cascades the game's projected maps are not drawn (`shadows.c`, as at night); the
  blots of its casters (the dark patch under a car) stay.
- **Baked shadows** (`~Dynamic Shadows Fade Lightmaps`, 0 since 13 December 2026): on a track, a map the program's
  combination multiplies in at another uv pair than the base map (a lightmap) can fade toward white where the sun is
  hidden (the cascades or the clouds), so that its baked shadow does not darken the dynamic one twice. Nothing in the
  files tells such a lightmap from a colour, a detail or an occlusion map, and no installed track has one ("A second
  map multiplied over the first"): the choice is for a track known to be made with them. The shadows baked in the base
  maps and in the vertex colours (most of the ISI tracks) cannot be told from the rest of the picture: they stay.

**Stable and sharp shadows** (25 November 2026; the user's report: "the dynamic shadows vibrate or show steps; we want
ultra-sharp shadows"). Measured on frames captured one by one (test words `rec=`, `campath=`, `watchcar=`, `steps=1`;
Brianza_JR, a clear sky `skytest=0,-1,0,0`, `wseed=0x4DF760EE`), the causes found and what changed:
- **The lattice turned about the world's origin** (the main cause of the vibration): the maps' centres were held to
  their texels from the origin, and the sun's direction changes at every step with the hour, so the whole lattice
  turned about the origin and a point slid through the texels by its distance to the origin times the turn. A fixed
  camera on an empty track at 8:00 (no car, nothing moving but the hour): 963 m from the origin, the luminance's mean
  change from one frame to the next 0.152 (of 255) and 0.122 reversals a pixel a second (the edges shimmering); 208 m
  from the origin, 0.003 and 0.000. Now anchored near the eye ("Stable texels" above): 0.005 and 0.003 at 963 m. With
  the hour 60 times faster (`timescale=60`): 1.38 reversals a pixel a second and 8.8 % of the pixels flickering six
  times a second or more, now 0.15 and 0.05 % (what is left is the shadows' own motion with the sun).
- **A filter that shadowed its own surface**: the blockers' search and the filter compared every reading with the
  receiver's single depth; on a surface sloping from the sun (the ground at a low sun) the readings toward the sun
  found the ground itself as a blocker: a penumbra where none is, mottled, changing as the sun moved. Now along the
  receiver's plane (Isidoro), the search's margin from that plane.
- **A noise that swam on the screen**: the readings' disc was turned per pixel (a screen-space noise, interleaved
  gradient), which stays on the screen while the picture moves: the penumbrae's grain crawled with the camera. Now a
  fixed disc, wide enough in texels to need no turn (a wide penumbra read from a coarser cascade).
- **Thin blockers missed**: the search never read the point's own texels (its first reading 0.12 m away) and found
  nothing under a thin blocker's shadow (a pole, a wire, a wing): lit. Now the 4 × 4 texels about the point first.
- **A penumbra twice the sun's**: the sun's angular diameter was taken as the filter's radius; now its radius is half
  of it (a disc filter of radius r makes a transition 2r wide, as the sun's disc of angular diameter θ over a height h
  makes one θ h wide).
- **Too coarse near the camera, the steps**: at the user's 3,440 × 1,440 and vertical field of 34° a pixel is 2.1 mm at
  5 m, a texel of the first cascade was 7.8 mm (3.7 pixels, more with a low sun): steps, or blur to hide them. Now five
  cascades, the first 8 m (3.9 mm a texel), and the smallest filter 0.85 texel.
- **The far cascades in turn**: the two far ones were drawn every other frame when no step had moved the sun since the
  last frame (a frame rate above the steps'): a car's shadow in them a frame old one frame in two, a jitter of its speed
  times the frame; now every cascade at every frame.

The real sun's penumbra is kept: a car's shadow sharp at its wheels and its body (a blocker 0.3 m over the ground: a
penumbra's radius of 1.4 mm), a tree's or a roof's soft (15 m: 7 cm). Captures before (main 37b2537) and after, frame
by frame, with the numbers and two sheets, kept outside the repository: `captures/shadows/`.

**Cloud shadows** (`~Cloud Shadows`; `sky_weather.c` `sky_cloud_shadow_render`, `sky_cloud_shadow`). Once a frame a map of
1,024 × 1,024 texels over 16 km about the camera (15.6 m a texel, its centre held to its texels) is drawn by the sky's
family (`GfxProgFeat.sky` 2): each texel the share of the sun that reaches the ground's point under it through the same
clouds as the sky's (24 samples along the sun through the layer, with the detail's erosion, the forward scattering
letting 0.7 of the depth through, as `sun_visibility`), moving with the wind. The lit programs read it along the sun
down to the ground's height; the scene's sun colour then no longer takes the cloud at the camera (`~Sky Scene Light`).
Since 3 December 2026 the map follows the clouds as they are seen and the sky's light no longer follows the camera's own
sun: "Cloud shadows that follow the clouds (port choice)" (`~True Cloud Shadows`).

**The rain in the air** (`~Rain Streaks`; `sky_weather.c` `sky_rain_draw`; `particles.c`). Four cylinders about the eye (2,
4.5, 10 and 22 m), their axis along the drops' way as the camera sees it (the fall at 4 to 9 m/s with the rain's
strength, a third of the clouds' wind, less the camera's own velocity), drawn after the view's blended buckets with its
depth tested (a nearer wall hides the farther drops), added to the picture: on each, the sky's family (`sky` 4) lays
thin streaks in columns (7 to 18 cm apart), a drop's streak as long as its way in the eye's exposure (1/60 s: 15 cm
standing, a metre at speed), as thin as a drop (1.5 mm) or a pixel (its alpha shared over the pixel), as many as the
rain's strength, lit by the scene's ambient and sun and a bolt's flash, faded by the scene's fog at the cylinder's
distance; in the rear view too. The game's drops (Lienz's line, added to every track by `~Rain On Every Track`) are
then not drawn; at 0 they are, by the game's law.

**The wet track and the drops on the ground** (`~Wet Track Look`; `platforms/pc/src/vulkan/vk_prog_glsl.c` `sun_wet`). A lit surface facing
up (its own normal) wet as the dry line (`weather_wet_on`): darker (−30 %), the horizon's light (the scene's fog colour)
by Schlick's Fresnel of water, the sun's glint by its share; while it rains, within 12 to 30 m of the eye, the drops'
impacts: two grids of 0.4 m cells, each with a drop at its own pace (0.45 to 1.05 s) and place with the rain's chance, a
bright dot as it hits and a ring spreading and fading. The game's sprays behind the wheels on a wet track stay its own
(`particles.c` `particles_spray`, the TDF's spray). The reflection of the scenery, the puddles, the lamps' glints:
"Puddles, reflections, lamps in the rain and splashes (the port's own)".

**Drops on the screen** (`~Raindrops On Screen`; `sky_weather.c` `sky_drops_draw`; `gfx.h` `gfx_screen_copy`). In the cockpit
views, while it rains: the screen's wetness follows the rain (4 s to wet, 25 s to dry); over the main view the picture
just drawn (its copy) is seen through drops (`sky` 3): three grids of cells (18, 32 and 46 a view's height), a drop in a
cell for 2 to 6 s with the chance of the wetness, growing in 0.12 s, pushed up and outward by the air with the speed
(slowly down when standing), stretched along its way and gone past a cell; inside, a lens (the picture behind turned
over and smaller, a darker rim, a highlight of the sky); soft-edged (the eye looks at the road), before the HUD.

**The port's choices** (`port.h`; each can be set in `rfvita_options.ini`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Dynamic Shadows` | 0 | 1 | the sun's cascades (above); 0: the game's shadows only |
| `~Dynamic Shadow Map Size` | 0 | 4096 | each cascade's side (512 to 8,192) |
| `~Dynamic Shadow Range` | 0 | 800 | the last cascade's reach (m, 100 to 3,000); the four others 1/100, 3/100, 9/100 and 3/10 of it |
| `~Dynamic Shadow Sun Size` | 0 | 0.53 | the sun's apparent diameter (degrees, 0 to 5) giving the penumbra; 0: as sharp as the smallest filter |
| `~Dynamic Shadow Filter` | 0 | 0.85 | the smallest filter's radius (texels, 0.5 to 3): smaller, sharper with the map's steps showing; larger, softer |
| `~Dynamic Shadows Fade Lightmaps` | 0 | 0 | the share a track's lightmap fades where the sun is hidden (0 to 1; 1 before 13 December 2026) |
| `~Cloud Shadows` | 0 | 1 | the clouds' shadows on the ground (needs the dynamic sky) |
| `~Rain Streaks` | 0 | 1 | the port's rain in the air; 0: the game's drops |
| `~Wet Track Look` | 0 | 1 | the wet ground's look and the drops' impacts |
| `~Raindrops On Screen` | 0 | 1 | the drops on the windscreen or the visor in the cockpit views |

The programs read the shadows only when one of `~Dynamic Shadows`, `~Cloud Shadows` and `~Wet Track Look` is on at
their making (the game's programs exactly when all three are 0).

**Determinism.** All of it is drawing: it reads the weather, the hour and the cars, writes nothing to the simulation,
and draws from no sequence (the rain's streaks, the drops and the impacts are hashes of their place and the game's
time). The PC smoke at 0 and 2 workers: `sim` lines identical to each other and to the reference of `main`.

**Cost** (PC, RTX 4090, 3,440 × 1,440, 8 samples, Brianza_JR at 14:00, the frame's GPU time from its timestamps as the lowest of the 10-second lines (the GPU's clock follows its load: the lines vary from one to three times; another program used the GPU in some runs), the processor's from the "prof" lines):
- **Sunny, the chase camera**: 1.47 ms a frame with `~Dynamic Shadows`, `~Cloud Shadows` and `~Wet Track Look` at 0;
  1.77 to 1.85 ms with the cascades (about +0.35 ms); 1.87 to 1.92 ms with the clouds' map and the wet look too (about
  +0.1 ms). The processor: 0.43 to 0.53 ms a frame on the main thread for the cascades' draws (the far two in turn; 1.8
  ms before the lots were drawn whole and the far two in turn), 0.008 to 0.016 ms for the clouds' map. Memory: 256 MiB
  of GPU memory for the cascades, 4 MiB for the clouds' map, the screen's copy (20 MiB at this size) when drops are drawn.
- **A monsoon, the cockpit**: 1.30 ms with the game's drops and none of the new choices, 2.57 ms with all of them (the
  rain's streaks, the drops on the screen and its copy, the wet look, the cascades, the clouds' map: +1.27 ms); the
  processor 0.002 ms for the rain, 0.004 ms for the clouds' map, 0.37 to 0.42 ms for the cascades. The game's drops
  added to Brianza by `~Rain On Every Track` (big blended quads over the screen) are no longer drawn.
- **The Vita**: nothing (every choice 0; its backend makes no cascade and no such program).
- **Stable and sharp shadows** (25 November 2026; the same machine, 8 samples, Brianza_JR at 13:00, the race's start
  behind car 0 with the field about it: every car near the eye in the cascades, the worst case; two runs each, the
  frames a second and the GPU's time as the 10-second lines give them, the processor's from the "prof" lines; another
  program used the machine at times, its lines left out):
  - 3,440 × 1,440: 254 to 262 frames a second before (GPU 1.85 ms a frame, the cascades' draws 0.89 ms on the main
    thread, the recording of the frame 1.5 ms), 199 to 204 after (GPU 2.41 to 2.50 ms, the cascades 1.05 ms, the
    recording 1.68 ms); 317 to 320 without the cascades (GPU 1.52 ms);
  - 1,280 × 720: 292 to 324 frames a second before (GPU 0.60 ms), 261 to 296 after (GPU 0.94 to 0.98 ms); 530 without
    the cascades (GPU 0.36 ms);
  - the cascades' draws by cascade (the "prof sun shadows" line now gives them): 0.08 to 0.12, 0.16 to 0.27, 0.27 to
    0.34, 0.30 to 0.35 and 0.06 to 0.11 ms; the cars' draws are most of it (0.22 ms for the five without the cars):
    the last cascade leaves out the cars whose shadow falls short of it (0.34 ms before), and the far cascades are
    drawn at every frame (before, the two far ones in turn when no step had moved the sun, about three cascades a
    frame: hence the processor's +0.16 ms);
  - memory: 320 MiB of GPU memory for the five cascades at 4,096 (256 MiB for four).
- **The cars into the cascades by the depth program alone** (26 November 2026; `spin_draw.c` `draw_part_tex`, `shaders.c`
  `shader_caster_cut`): a car's part went into each cascade through its whole draw (its material's program bound with
  its parameters and its maps, a mod's registers made), though the cascade's pass draws nothing but the depth program
  of the program bound (`vk_frame_shadows.c` `sun_draw_prepare`). It now goes through the basic program's state, which the pass
  draws with the same depth program: its place through the same model-view, the same vertices, cut by its base map's
  alpha at its material's reference exactly when its program's depth is cut (its own program, tested, a uv pair for
  its base map: that pair; a mod's program, never; a blended part in the cars' cover map at 10/255, as before), its
  material neither bound nor its maps. The same depth to the bit: the 3D view read back frame by frame (`rec=`,
  `steps=1`, the weather's seed fixed by `wseed=`) at the grid's launch, 30 frames of 1,280 x 720 with the field
  about the eye, OWChallenge06 at Brianza_JR at 13:00: 0 pixels differ from main's. The cost (the same machine,
  1,280 x 720, the grid paused at 13:00 behind car 0, the field about it, three 10-second lines of two runs each):
  the materials bound for the cars 1,681 a frame before, 106 after (the main view's own); their binds 0.19 to 0.20 ms
  a frame before, 0.09 ms after; the cascades' draws on the processor 1.147 to 1.187 ms a frame before, 1.000 to
  1.089 ms after (by cascade 0.119 0.203 0.370 0.393 0.062 ms before, 0.104 0.178 0.324 0.341 0.058 ms after); 597 to
  614 frames a second before, 636 to 699 after. What remains of it is the draws themselves (1,803 parts a frame,
  0.39 to 0.42 ms for every view of the cars).

**Checks** (pictures kept outside the repository, under `captures/sky2/`, taken by the program's own capture of its frame):
- the cascades at 9:00, 13:00, 14:00 and 17:30 (`01` to `03b`): the cars', the stands' and the roofs' shadows from the
  sun's side the lit faces show, sharp at the wheels;
- a cloud crossing the sun and its shadow on the ground (`04` to `08`, `skytest=0.5,0.5 timescale=60`; the shadow seen
  crossing the track: `captures/sky3/20_*`);
- three session starts with three skies (`10` to `12`: the same words, a new seed each);
- a Variable session from clear to a downpour (`20` to `25`, `wseed=13541 timescale=60`: clear for 16 min, rain from 19,
  0.96 at 38);
- the rain at three strengths (`30` to `32`, `wcond=0.74`, `0.84`, `0.98`), its streaks, the drops on the screen and the
  wet ground in the cockpit (`40`), before (`41`, `43`, `45`: the main build) and after (`40`, `42`, `44`);
- the rain falls (the user's look at the test windows, 24 November 2026; a first build had the streaks' pattern moving
  up its axis: `sv + speed t`, now `sv - speed t`);
- the sun's glow and light at two hours of one session (`50`, `51`, `50b`, `51b`), the moon and the clouds it lights
  (`52`); the log's sky line gives their places (17:00 to 17:54 at a time scale of 60: the sun from 12.6° to 0.6° of
  height, the moon from 17.1° to 18.9°, its azimuth from −52° to −69°);
- the menus (`60`, `61`: the showroom's dark band at the left of the picture is the main build's too) and the HUD over
  the rain (`62`): no drop nor rain outside the race's main view;
- the Debug build's validation layer: 0 errors, 0 warnings with its synchronisation checks (sunny with the cascades and the clouds' map; a monsoon with the rain's streaks, the drops on the screen, the cascades and a bolt every 3 s).

**What remains.**
- The reflection of the scenery, the puddles, the headlights in the rain, the splashes and the mods' shaders' shadows:
  done (24 November 2026), "Puddles, reflections, lamps in the rain and splashes (the port's own)".
- The sun's shadows after their stable and sharp version (25 November 2026): the user's look at their own definition,
  the penumbrae wider than the search, no temporal filtering (the roadmap, "Dynamic sun shadows: what remains"); the
  cars' draws into the cascades: done (26 November 2026, above).
- The Vita: none of it (`~Dynamic Sky` is 0 there).

### The cascades kept and the reading once a visible pixel

28 November 2026. A tester's RTX 3060 at 2,560 × 1,440 at Bryce Canyon, a mod's canyon of 2,652 meshes: 36 to 50
frames a second with `~Dynamic Shadows`, 500 without, 90 with maps of 512. Measured first (the perf lines' new zones, PC manual §43; the test words `perfspan=`, `camseq=`,
`sunread=0`, `tomonitor=`, rfpc's `ZoneEveryFrame=1`), on an RTX 4090 at the same size, the tester's session (a test
day alone, 19:00, time scale 10, the car in its garage at the monitor, its cockpit, TV cockpit, swingman and nose
cameras, `wseed=7`): the card 3.0 ms a frame, 0.55 without the shadows; the cascades 1.9 ms (0.4 each, whatever its
size: 1.5 ms of it the alpha-tested lots, the canyon's trees, 45 lots of up to 24,573 indices spread over kilometres,
whose fragments' alpha test costs; the clears 0.01 ms, the lots' pieces or the lots sorted toward the sun nothing); the
reading 0.5 ms there, 1.6 to 2.2 in the driving views (0.2 of it the blockers' 16 gathers, 0.9 to 1.2 the first 24
compared readings, 0.7 the second ones of a blend). What changed, the picture kept:
- **The fixed casters kept** (`track_sun.c` `track_sun_shadows`, `g_sk`): a cascade's map keeps the track's lots (but those
  whose animated map plays) from one frame to the next while its sun camera may stay: the eye within the map's margin
  (each map is a sixteenth wider than the cascade's side, `SUN_MARGIN`: 4,352 texels for 4,096, the same texel; its
  box is centred where it was drawn, on the same lattice; the eye's sphere of reach stays inside it, so that every
  point read keeps the texels a map about the eye would give it; the depth range a map about the eye has, moved by the
  margin away from the sun), the sun turned by less than half a texel over the map's span (`SUN_KEEP_TURN`: a caster
  within the box moves its shadow by less than half a texel; the sun calls one map back a frame, the one it turned the
  most once it turned three quarters of the bound, so that the maps drawn at the same frame part), the same fixed lots
  and stretches (a signature of what the map would draw now: the LOD about the eye, the VisGroups, the lamps' glows and
  maps, a held animated map's image), the same reach and side, and its layer held by the backend (`gfx.h`
  `gfx_sun_cascade_begin(k, proj, keep)`: a device made again clears it). At every frame the moving casters are drawn
  over it at their place of the frame: the cars, the pit crew, the free objects and the ROTATE instances (each batch's
  box where its matrix puts it: Bryce Canyon's three balloons circle pivots 1.1 km away), the lots whose animated map
  plays (stepped at each of their draws as before). Where they were drawn the frame before (their spheres from
  `track_sphere_visible`, `crew_visible`, `draw_dyn`, merged into 8 rectangles at most), the fixed casters are drawn
  again first, the rectangles cleared and the draws clipped to them (`gfx_sun_cascade_clear`,
  `gfx_sun_cascade_scissor`): a depth map holds the nearest of what is drawn, in any order. A map whose moving casters
  covered a third of it is drawn whole. The small cascades (0, 1) take the lots' pieces of 384 indices their box
  reaches, the large ones whole lots. Nothing under the horizon: under 1.2° of sun no pass at all (measured at 19:42,
  0.6°: 0.00 ms).
- **The reading at the map's level**: the 24 compared readings take the map's one level (`textureLod`,
  `GL_EXT_texture_shadow_lod`) in place of `textureGrad` with null gradients: the same texels and weights (the pictures
  identical to the pixel), three times cheaper on the card.
- **Once a visible pixel** (`vk_frame_prepass.c` `vk_prepass`, rfpc option `DepthPrepass`, 1): the screen's pass of a 3D view is kept
  in the list and the depth of its plain opaque draws is drawn first into an image of its own (the depth programs; the
  same viewport, scissors, faces, depth test, function and bias, the same clears); a lit program whose draw tests the
  depth "<", "<=" or "==" without bias leaves the cascades (and the wet look) unread where its fragment is farther than
  that depth by more than 2^-20: the end of the pass covers it, by the draw that wrote the depth or by an opaque one
  nearer still. Stopped at a blended draw writing the depth (a window seen through), barred after a depth clear or a
  draw writing the depth with another function; none with the screen multisampled. The pictures identical to the
  pixel with and without it.
- **The perf lines**: the cascades one by one, the main view with its depth prepass and the shadows' reading in it (a
  probe every 2 s: a pass of its own reads the cascades once for each pixel the prepass holds, as the lit programs do),
  and the processor's wait for the card (PC manual §43).

Measured on the RTX 4090 at 2,560 × 1,440, one sample, `wseed=7`, time scale 10, `steps=1` (the game's time 1/60 s a
frame: the sun turns as at 60 frames a second, the kept cascades called back as often as for such a player), the
card's milliseconds a frame as the `perf span` lines give them (the mean of four views of 8 s each), before this work
(main d06718c with the measures' tools), after, and without `~Dynamic Shadows`; the shadows' cost is the frame less the
frame without them:

| Scene | Before | After | Without | Shadows before → after | Cascades before → after |
|---|---|---|---|---|---|
| Bryce Canyon, the monitor (the car in its garage: the tester's case), 19:00 (sun 6.5°) | 2.98 | 1.05 | 0.55 | 2.42 → 0.49 (÷ 4.9) | 1.92 → 0.38 |
| the same, 19:30 (sun 2.2°) | 3.60 | 1.17 | 0.55 | 3.05 → 0.62 (÷ 4.9) | 2.54 → 0.51 |
| the same, 15:00 (sun 44°) | 1.75 | 0.82 | 0.56 | 1.19 → 0.26 (÷ 4.5) | 0.76 → 0.17 |
| the same, 19:00, the game's time as the clock goes (856 frames a second) | 2.98 | 0.80 | 0.56 | 2.42 → 0.24 (÷ 10) | 1.91 → 0.15 |
| Bryce Canyon, alone in the car (it drives along the pit lane), 19:00 | 5.32 | 2.31 | 1.26 | 4.06 → 1.05 (÷ 3.9) | 2.12 → 0.60 |
| Bryce Canyon, a race of 10 AI cars seen from AI car 3, 19:00 | 5.87 | 2.74 | 1.62 | 4.25 → 1.12 (÷ 3.8) | 1.93 → 0.71 |
| the same in the rain (`wsteps=0.88`) | 7.91 | 4.63 | 3.77 | 4.13 → 0.85 (÷ 4.8) | 1.91 → 0.71 |
| Brianza_JR, alone in the car, noon | 1.99 | 1.33 | 1.08 | 0.90 → 0.24 (÷ 3.7) | 0.29 → 0.12 |
| Brianza_JR, a race of 10 AI cars, noon | 2.39 | 1.58 | 1.18 | 1.20 → 0.40 (÷ 3.0) | 0.30 → 0.20 |
| the same in the rain | 4.05 | 3.15 | 2.82 | 1.23 → 0.33 (÷ 3.7) | 0.31 → 0.21 |

(Brianza_JR's GDB has no `Latitude`: its SCN's sun at every hour, no low sun.) Where the cars move the small cascades
are drawn again at almost every frame (their margin is 0.5 and 1.5 m; their trees' alpha-tested fragments the bulk);
the reading left is the visible pixels' own (the probe: 0.06 to 0.18 ms) and what the prepass cannot tell, the
covered fragments of the alpha-tested and blended draws. The processor: the cascades' draws 0.22 ms a frame before,
0.49 after (the fixed lots' signature of each kept map at every frame, the rectangles drawn again). Memory: the
cascades' maps 361 MiB in place of 320 at 4,096 (1,445 in place of 1,280 at 8,192), the prepass's depth 14 MiB and the
probe's image 3.5 MiB at 2,560 × 1,440.

The pictures (outside the repository, `captures/perf_bryce/`: 2,560 × 1,440, before and after, their differences
magnified sixteen times): with the depth prepass and the readings at the map's level, the same to the pixel; with the
margin (the cascades drawn at every frame), 0.01 to 0.4 % of the pixels differ, nearly all by 1 or 2 levels of 255 (the
uv of a map 17/16 wider: the bilinear weights' last bits; the depth window moved by the margin: a surface's own depth
rounded otherwise); with the kept maps and the sun held still (`timescale=0`), to 1 level; at time scale 10 the kept
maps' sun up to half a texel behind. At the monitor: Bryce Canyon at 19:00, 0.5 to 1.1 % of the pixels differ, 0.05 to
0.2 % by more than 2 levels, 36 at most (the trees' cards and a long shadow edge on the track), at a quarter texel about
half as many; at 15:00 0.13 to 0.64 %, 72 at most, 4 and 19 pixels by more than 32; at 19:30 3 at most; with `coreasmod`
at 19:00 27 at most; in the rain the same to the pixel; Brianza_JR at noon (its sun high, turning the fastest) 0.15 to
0.8 %, 46 to 99 at most, 2 to 269 pixels by more than 32 (thin edges moved by a part of a texel: the trees behind the
stand, its rails, the barriers' tops, a step of a long shadow edge on the garage's wall), at 19:30 and in the rain the
same to the pixel. A race of 10 AI cars: Bryce Canyon at 19:00 up to 16 % of the pixels by 1 or 2 levels (the lit track:
its own depth rounded otherwise), 0.8 % by more than 2, 30 pixels by more than 32; Brianza_JR at 18:00 0.01 %, 4 at
most. The cars' shadows are drawn at every frame where the cars are: the same in these races, and frame by frame over 2
s of a race followed from an AI car (0.015 % of the pixels by more than 2 levels at most); a camera held 3 s at Bryce
Canyon at 19:00 flickers no more (its pixels turn back 0.0035 times a second, 0.0043 before).

## A sky per session: regimes and layers (the port's own)

24 November 2026. **This is not a feature of the game** (its sky is the track's pictures: "Dynamic sky, clouds, weathers
and storms (the port's own)"). The user's wish: "when a race starts, it is always the same scenario in the sky" (the
first version drew a few numbers per session about one look per weather: two of its three test starts differed by a
few small clouds), and "under the storm the sky looked clear". With `~Sky Variety` each session draws, from its weather
seed (`sky_session`, the sky's own sequence, never the simulation's), a **regime** of the sky for each band of the
weather's conditions, and the sky shows the regime of its conditions; the selector's weathers keep their character, with
a wide spread inside each.

**The regimes** (`sky.c` `regime_draw`; the shares are the port's design):
- **Best** (conditions 0.05, the Variable weather's clear spells): blue (60 %), or cirrus.
- **Sunny** (0.30): blue, a few cirrus at most (16 %); a few cumulus, small (20 %, coverage 0.10 to 0.22); a field of
  cumulus (22 %, 0.32 to 0.55, larger, in patches); cirrus streaks over a nearly empty low sky (14 %); an altocumulus
  field (12 %); towering cumulus (9 %, 4 to 6.5 km deep); cumulus under cirrus (7 %); a third of the others also get a
  little cirrus.
- **Overcast** (0.65): broken stratocumulus with blue gaps (28 %); a low stratus deck, closed, its base at 250 to
  600 m (24 %); an altostratus veil over scattered cumulus, the sun a pale disc through it (22 %); closed lumpy
  stratocumulus (26 %).
- **Raining** (0.82): nimbostratus, closed and dark (45 %); showers: congestus (coverage 0.72 to 0.88) with gaps and their rain shafts (30 %); a
  ragged deck at 250 to 450 m (25 %).
- **Monsoon** (0.94): under the storm, closed, its base at 250 to 550 m (50 %); storm cells, coverage 0.62 to 0.8 in
  cells of 5 to 10 km, their cumulonimbus 9 to 11 km tall with their anvils (50 %).
- A band never shows less cover nor less darkness than the band before it: each is raised to them after the
  draws (storm cells drawn after a closed deck keep its cover under their anvils; "Dynamic sky, clouds, weathers and
  storms (the port's own)", 25 November 2026).
- Each regime also draws the low layer's base (250 to 1,800 m) and thickness, its clouds' size (0.5 to 1.8), the
  spread and scale of the weather's map over it (clear spells, cells), the erosion of its edges, its darkness, the middle
  layer's height (3.2 to 5.5 km) and kind, the high layer's (8 to 11 km) and the air's haze (half to 2.4 times the
  textbook's: crisp or milky). The session's wind: 1.5 to 11 m/s under a clear sky, 7 to 22 m/s in a storm, any
  direction; the middle layer's a little stronger and turned up to 30 degrees, the high one 1.5 to 3 times and turned up
  to 60 degrees (the cirrus' streaks lie along it).
- The selector's weathers sit on their band (their conditions): a session shows its band's regime, its coverage drifting
  slowly (0.06, periods of 15 to 40 min of weather time); the Variable weather crossing the bands mixes the two regimes
  about its conditions (every number of the regime, over the 8 s of the sky's smoothing).
- The test word `wseed=N` gives the same regimes; the log's sky line names the regime (`regime a field of cumulus
  (middle 0.00 kind 0.80 at 4856 m, high 0.21 ...)`).

**The layers** (`sky_clouds.c` `mid_field`, `high_field`, the program's `sk_mid`, `sk_high`): two thin layers drawn as surfaces
over the air, behind the low clouds: the middle one an altostratus veil (the volume's Perlin, a period of 9 km) or an
altocumulus field (its Worley cells, about 200 to 400 m, gathered in patches), the high one cirrus (the Perlin stretched
along the high wind up to five times, its streaks bent into hooks by a slower warp); each lit by the clouds' key light
(forward scattering about the sun) and the zenith's light, its coverage cut at thresholds measured once a session on its
noise (`quantiles_2d`), faded with its distance. They dim the sun at the camera (`sun_visibility`) and on the ground (the
clouds' map), and a veil spreads the scene's light as a low deck does. With `~Sky Cloud Layers` (3 December 2026) both
are thin volumes lit as the low clouds, their patterns no longer tiled: "The middle and high layers remade (port
choice)".

**Storms** (the storm's share: the regime's darkness from 0.8 to 1): the cumulonimbus' tops spread into an anvil (the
height profile raised over its last third and cut sharply; `hgrad`, `sk_hgrad`, row 21's anvil); the base low and nearly
black, its masses sharply contrasted (the volume's Perlin at about 4 km, 1 km and 250 m where the eye's ray meets it,
from 0.04 to 1.3 times the deck's light); the clouds' ambient darker and slate-coloured; the eye adapts less (the
exposure 0.6 times at the darkest); a paler band low on the sky (the light beyond the storm's edge); the far clouds fade
to the deck's grey rather than the clear air's blue. The rain hangs in **curtains** under the clouds: twelve samples
along the eye's ray to the base (or 30 km) through the rain's columns, dense in the weather map's shafts (cells of about
2 km), streaked by a finer noise faded with the distance, thinner near the base, lit by the deck's light and a flash.
**Flashes inside the clouds** between the game's bolts: every 2 to 9 s while the storm's darkness is above 0.85 and it
rains above 0.45, 2.5 to 14 km away, the clouds lit from inside about them (3 km), the scene's ambient by a fainter
flash, from a sequence of their own (no stroke to the ground, no thunder: the game's storms keep their events and
sounds). A flash's light in the clouds (the game's bolts' too) is held to the eye's adaptation: at night, when the
exposure is a thousand times the day's, a flash is as bright as by day, not a thousand times more.

**The port's choices** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Sky Variety` | 0 | 1 | the session's regimes, the middle and high layers, the storms' look (above); 0: the first version's sky (one look per weather and the small draws) |

**Determinism.** Drawing only: the regimes come from the weather's seed on the sky's own sequence, the flashes from a
sequence of their own; nothing of the simulation is read differently or written.

**Cost** (PC, RTX 4090, 3,440 x 1,440, 8 samples, Brianza_JR at 13:00, the view raised 26 degrees; the frame's GPU time
as the lowest of the 10-second `prof vk` lines, which move by about 0.05 ms and climb in the first lines while the GPU's
clock rises): the march costs by the clouds it meets, the layers and the storm's look little: a Sunny start (seed 29,
cumulus under cirrus, coverage 0.15) 1.97 ms a frame with `~Sky Variety`, 2.37 ms without (the first version's sky of
that seed, coverage 0.39); under the storm (Monsoon, seed 1: the anvils, the base's masses, the curtains, the rain) 2.88
ms a frame with every choice of the port on. The processor: the five regimes and the 2D layers' quantiles once a
session (a few milliseconds with the thresholds), a few microseconds a frame for the regime's smoothing and the
layers in the sun's visibility.

**Checks** (pictures kept outside the repository, under `captures/sky3/`, the program's own capture of its frame, 3,440 x 1,440): six starts
of each weather (`01_*` to `05_*`: Sunny, Overcast, Raining, Monsoon, Variable), the regimes named by the log; the storm
(`10_*`), before (`10_storm_BEFORE_*`, `~Sky Variety` 0) and after.

## Directional light (port choice)

3 December 2026. **Not the game's**: the game lights a face by DX7's per-vertex light and its shaders' `sat(c x dif +
amb)`, one ambient colour from every direction and the sun's term added in the display's values. The user's report of 2
December 2026: the light looks "global", the same everywhere, and the cars and the scenery look flat. Why, measured
before (the journal's "light:" line, Brianza_JR, a few cumulus):
- **every face within some 40 degrees of the sun held at white**: the game's sum reaches 1 once the cosine c passes
  (1 - A) / S; at 13:00 (the sun at 44.5 degrees, the scene's ambient A 0.285, its sun S 0.95) every face within 41
  degrees of the sun is white, level ground (0.95) and a wall turned to the sun (0.96) alike; at 08:00 within 28
  degrees: a car's roof, bonnet and flank turned to the sun are one white, no shading across them;
- **the same ambient from every direction**: a wall turned from the sun, the underside of a wing and level ground in the
  shade all get the scene's ambient (0.285 at 13:00): the shade has no direction, nothing bluer from above, nothing
  darker underneath;
- **the ambient most of the light at a low sun**: at 17:30 (the sun at 7.8 degrees) the GDB's ambient is 77 % of level
  ground's light (lit 0.305, in the shade 0.236, a ratio of 1.29): the cast shadows hardly read;
- **two lights added in the display's values**: the sun's term and the ambient summed as encoded values, the shade's
  share of the picture larger than the share of the light it stands for.

With `~Directional Light` (PC 1; Vita 0) the port's lit programs (DX7's per-vertex light and the per-pixel programs of
the DX8 and DX9 materials; not a mod's own shader) light in linear light (the game's values to the power 2.2) and give
the game's own formula the two terms that make it that sum (`vk_prog_glsl.c` `k_dl_funcs`; the light's values from `sky.c`
`sky_dir_light` every frame, `track_sun.c` `scene_light_params`):
- **the sun on a face as the cosine of its angle**, in linear light, scaled so that level ground keeps the game's value
  in the sun (held at 1 as the game's): a wall, a car's flank and its roof each by its own angle. With `~Tone Mapping` a
  face turned to the sun passes the game's white instead of being held at 1 with level ground;
- **the sky's light by the surface's direction**: the material's ambient's scene part (`GfxMatParams.la`; its own glow,
  an emissive or a backlit instrument's least, stays the game's) times a cube of six directions made from the dynamic
  sky's atmosphere (single scattering integrated over the sky's half sphere in 8 x 16 directions, again when the sun
  moves by a quarter of a degree; level ground 1): bluer from above, the ground's bounce from below (`DL_BOUNCE`, its
  albedo 0.08; `DL_BOUNCE_SUN`, the sun's light on it seen a quarter by a face in the shade), moved toward CIE's overcast
  sky (its radiance (1 + 2 sin) / 3 of its zenith's: a wall 0.396 of level ground's, nothing from below but the bounce)
  by the low clouds' cover and an altostratus veil. `~Ambient Occlusion` multiplies it (PC manual "Ambient occlusion
  (port choice)");
- **the ambient never more than the sky's share** of level ground's light at the sun's height: twice the single
  scattering's share (`DL_SHARE`: single scattering leaves out the light scattered again), toward all of it under an
  overcast. A track whose GDB gives an ambient that is most of its light lights its shade less and its sun more;
- **the night, the lamps and what glows are the game's**: the port's light's weight rises from 0 with the sun at the
  horizon to 1 at 4.6 degrees over it; the headlights, the night lamps, the emissive and the lightmaps are as the game
  draws them.

Measured with it (the "light:" line's `directional light:` part, Brianza_JR, a few cumulus): at 08:00 the sky's share
of level ground's light 19 %, the sky's light on a wall 1.01 and from below 0.17 of level ground's; at 13:00 11 %, 0.94
and 0.26; at 17:30 the game's ambient, 77 % of level ground's light in display values, held to 45 % (the ambient times
0.73, the sun times 1.92 in linear light).

**Read** when the renderer makes its programs (the programs' text, `vk_prog_glsl.c` `dl_reads`) and every frame (the cube,
the factors). Off, the programs are the game's, byte for byte.

**Determinism.** Drawing only: nothing of the simulation is read or written.

**The port's choice** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Directional Light` | 0 | 1 | the lit programs in linear light: the sun by the cosine of each face, the sky's light by its direction from the dynamic sky, the ambient held to the sky's share (above); 0: the game's light |

Its cost (PC manual "The light, the sky and the clouds of 3 December: their cost"): within the runs' noise, about 0.02 ms
at 1,280 x 720 with 8 samples on an RTX 4090.

**Checks** (pictures kept outside the repository, 1,280 x 720, FSAA 8 samples):
`before` and `after_light` (Brianza_JR at 08:00, 13:00 and 17:30, a few cumulus, a trackside camera and the cockpit):
the cars' tops and the faces turned to the sun lit by their angle rather than one white, the faces turned from it in
the sky's light by their direction (a wing's underside about a quarter of level ground's), the shadows cast on the track
as before; `check_dl0`: `~Directional Light` 0 against the build before, identical pixel for pixel.

## Spot lights (port choice)

18 December 2026. **Not the game's**: the game reads the SCN's spot lights and lights nothing with them
(`spec_eclairage.md` §1, §3.4: a mesh with the flag 0x2000000 would take eight spots' registers, but no caller ever
fills an instance's list of spots, and the installed shaders have their spot code in a comment). Its omni lights light
an object per vertex, six at most, the six nearest its centre among those whose sphere touches it (§2.2). On a scene of
street lamps that is not enough: on the author's island (a large scene of 12,585 lamps of 31 m), the drawn height grid
under the start (384 m a side) touches 39 lamps and takes six, and over the whole island 5,019 of the 12,585 lamps over
a grid (39.9 %) are not in the list of the ground under them: the lamp posts and their glows stand over black ground,
and a car under a lamp left out of its list stays dark (the author's night captures of 18 December 2026). Cutting the
ground smaller does not do it (in tiles of 48 m, 9.6 % are still left out: a row of lamps and the streets that cross
it). The game the island comes from lights every pixel with its street lamps, as many as reach it.

**What the port does**: the spots on light the port's lit programs of the track and the cars at each pixel, as many as
reach it:
- each spot reaching a pixel gives it the omni lights' light, the game's rule of §4.1: its colour x Intensity^2 x (1 -
  d / range) x sqrt(N.l), d the distance, l the direction to the spot, N the surface's normal; within its range and
  within its cone: the pixel's direction from the spot within half the `Hotspot` angle of its `Dir` (the game's
  register holds that cosine; a spot without `Hotspot` has a cone of no angle and lights nothing, a `Hotspot` of 360
  lights the whole sphere, as an omni light);
- added where the game adds its omni lights' light, before its hold to 1 (`shader_pixel_body`'s D): DirectX 9 and 8's
  programs at the vertex normal (a bumped surface's at the face's), DirectX 7's colour lit per vertex at the face's;
- a spot named `NIGHTLIGHT...` goes on and off with the night as the omni lamps do (§5: the same delays and flickers,
  its `...GLOW` instance shown with it); another one is on while `Active`;
- every view: the main view, the mirrors, the reflections' and the wet ground's own views;
- a lamp's glow too (its `...GLOW` instance: the flare at its head, its light shaft), as the omni lights light it: by
  the spots that reach it.

**Found with it**: a lamp's glow whose instance has meshes of several LOD ranges (the island's: 0-97 m, 97-146 m,
146-506 m) was one lot (`track_build.c` `adopt_prim`: the glow's own cell took the place of the instance's cells
of a mesh with a LOD range), drawn at the range of the last mesh read: nothing of the glow within 146 m of its lamp,
the three meshes at once beyond. With its lamp an omni light each mesh had its own set of lights, so its own lot:
hidden until the lamps were spots. A glow mesh with a LOD range keeps its instance's lots, one for each mesh.

How a pixel finds its spots (`game/spots.c`): the spots on about the eye are put in a square of 64 x 64 cells of 32 m
(2 km a side, the eye in its middle), each cell listing the spots whose circle on the ground meets it (255 at most), the
square made again when the eye is more than 8 cells from its middle or a spot goes on or off. Its words (each cell's
list's first and count, the lists, one record of 12 words a spot: its place from the square's corner, its range, its
colour, 1 / range, its direction, its cone's cosine) are given with the view (`game/gfx.h` `GfxSpots`,
`GfxSunShadow.spots`); the Vulkan backend copies them into the frame's arena once a frame and the views' block points
to them (`vk_frame_shadows.c` `spot_block_write`); a lit program reads the cell under the pixel (its place in the
world from the eye's by the frame's rows) and sums its spots (`vk_prog_glsl.c` `k_spot_funcs`). By day, with every lamp
off, the square is empty and the programs read one word. The SCN's reader takes a light's `Dir` and `Hotspot`
(`track_scn.c`, `omni.h` `OmniSceneLight`); `omni.c` keeps a spot's direction and cone and lists the scene's spots
(`omni_spot`). The journal's `prof` lines say the square's figures (`spots:`).

**The port's choice** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Spot Lights` | 0 | 1 | the SCN's spots light the lit programs at each pixel (above); 0: the game's, the spots light nothing |

In the launcher (since 21 December 2026, `platforms/pc/launcher/choices.txt`): the Graphics page's Picture group,
"Spotlights", a switch, its long description port.h's comment, in the 26 languages (`gen_ui_data --check` listed it as
not described).

No installed track has a spot: their pictures do not change. For a track's maker: `docs/MODDING_TRACKS.md`.

**Determinism.** Drawing only: nothing of the simulation is read or written.

**Cost** (18-19 December 2026; the author's island at 22:00 from its start, 8 cars, `perf_bench`'s three views, their
means; RTX 4090; Low the model machine's settings, High 2.6875 x the window and FSAA 8):

| Night | lamps as omni lights (v1.16) | spots, `~Spot Lights` 1 | spots, `~Spot Lights` 0 |
|---|---|---|---|
| Low: fps, CPU, GPU (ms), draws | 129.5, 5.33, 1.71, 1,579 | 129.8, 5.11, 1.54, 744 | 132.9, 4.99, 1.51, 725 |
| High: fps, CPU, GPU (ms), draws | 178.2, 3.84, 1.33, 1,975 | 213.6, 3.12, 0.87, 714 | 209.5, 3.19, 0.90, 720 |

The spots' own cost (1 against 0): 0.03 ms of the graphics card at Low (a lit pixel sums its cell's spots), within the
runs' spread at High; the loads the same (37 s and 20 s). By day every lamp is off: a lit program reads one word. The
lamps as spots take the omni lights' sets off the island's meshes, which split its lots: at night half the draws and,
at High, 214 fps instead of 178.

**Checks** (18-19 December 2026): the PC build without warnings; `tools/check_build.py` (406 common sources, none
failed); `tools/code_quality.py --check` (no figure above its reference); `tools/doc_refs.py` (0 broken); the island's
night pictures before and after (a pool of light on the road under each lamp, the ground and the buildings about a
lamp lit where the omni lights' sets left it black, the car lit under the lamps, the glows as with the omni lamps).
Not run: the Vita (its choice is 0), the harness and the smoke (drawing only).

**What remains**: the Vita (no spot); a mod's own HLSL shader (`vk_hlsl.c`) takes no spot; the cone has one angle, no
falloff between a hotspot and a wider cone (the game's register holds one); spots do not cast shadows.

## The clouds' weather map (port choice)

3 December 2026. **Not the game's** (its sky is the track's pictures: "Dynamic sky, clouds, weathers and storms (the
port's own)"). The user's report of 2 December 2026: the clouds "are not very beautiful because they are patterns that
repeat". Why they repeated (`sky_clouds.c` `cloud_at`, the program's `sk_cloud`): the low layer's shape is one noise volume of
64 x 64 x 64 (`atlas_make`, made once a run), read every 7.2 km times the regime's clouds' size (3.6 to 13 km); the coverage's
spread over it came from the same volume's own channel at 48 km (`s_map`). From the track, the low layer is seen over
tens of kilometres: the same lattice of clouds came back three to ten times along a line of sight, the same clumps at
the same spacing to the horizon, and with a fair-weather coverage each clump was a sparse, flat smudge (the cumulus'
profile, full only a quarter of the layer above its base, gave their bases a slope and the threshold left thin bits).

**The map.** With `~Sky Cloud Map` (PC 1; Vita 0, where the game's sky is drawn) the clouds stand where a map of the
weather puts them (`sky_clouds.c` `map_make`, once a run, 256 x 256 texels over 81.92 km: 320 m a texel, tiling so that the wind
carries it without a seam; a session's offsets into it, up to 40 km, come from its weather seed as before):
- **R, the coverage's spread**: clear spells and cloudier bands (Perlin octaves of periods 41 to 5 km) and clusters
  (Worley's cells, about 7 km), equalised by rank to a uniform share 0..1. The session's coverage moves by it 1.25 times
  the weather's own spread (`MAP_SPREAD`): the coverage the regime asks for holds over the map, laid out in spells and
  clusters rather than evenly.
- **G, the cells' strength** (its own octaves, equalised): the kind of cloud moved by up to a quarter either way about the
  regime's (`MAP_KIND`: a strong cell more convective), and the profile read up to 1.3 times taller or 0.7 times flatter:
  towering and flat cumulus side by side.
- **B and A, a warp**: two smooth fields of periods 14 and 7 km shifting where the volume is read by up to 2.5 km either
  way (`MAP_WARP`). The volume's lattice is read at a different shift at each of its repeats: no clump comes back at its
  spacing.
- The volume itself read **1.6 times smaller** (`MAP_SCALE`): the map holds the clouds' layout now, the volume their
  shapes; a cumulus about as wide as it is tall.
- **The cumulus' profile**: full 6 % above the layer's base (before: 25 %), its top rounded over its last 30 %, the
  layer's base kept even within 3 % for a cumulus (the stratus' and the storm's 15 % as before): flat, level bases, the
  textbook's lifting condensation level, under billowed tops.
- **The eye's opacity** steepened as the light's already was (the density's cut full at a third of the room;
  `~Sky Cloud Volume`'s light at a quarter): sharp edges rather than a thin haze about each cloud.

The view (`sk_world`, `sk_shape`, `sk_mid`: the middle layer warped by the same map), the clouds' shadow map (the
dynamic shadows' "clouds' map", read through the same warp) and the camera's sun (`sun_visibility`) read the same
volume: a cloud's shadow and its dimming of the sun follow the cloud that is seen. The rain's curtains follow the warped
cells. The light is `~Sky Cloud Volume`'s, unchanged: lit tops, grey bases, forward scattering about the sun (silver
edges against the light, darker cores), the atmosphere's fade with distance.

**Determinism.** Drawing only: the map is the port's own noise (fixed seeds, the same each run), the session's offsets
the sky's own sequence; nothing of the simulation is read or written.

**Read** when the sky's programs are made (a change needs a restart). Off, the program's text and the volume's reads are
the first version's, byte for byte: the map's text is substituted into the program only when the choice is on
(`sky_program.c` `map_text`).

**The port's choice** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Sky Cloud Map` | 0 | 1 | the clouds laid out by the weather's map, the volume 1.6 times smaller and warped, flat cumulus bases, sharp edges (above); 0: the volume's own map (48 km), scale and profile |

**Checks** (pictures kept outside the repository, 1,280 x 720, FSAA 8 samples):
`clouds_before` and `clouds_map` (Brianza_JR, the TV camera and the view raised, 08:00 broken clouds and 13:00 a few
cumulus), `side_off` and `side_map` (the view from 300 m up toward the horizon: 13:00 cumulus, 08:00 broken, 13:00
overcast): before, the same clumps at the same spacing to the horizon; with the map, separate cumulus of many sizes with
flat grey bases, clear spells and clusters, nothing that comes back at a spacing; the overcast deck closed as before.
`check_map0`: `~Sky Cloud Map` 0 against the commit before, identical pixel for pixel.

## Cloud shadows that follow the clouds (port choice)

3 December 2026. **Not the game's** (its clouds are the sky's pictures and cast nothing: "Dynamic sun shadows, cloud
shadows and raindrops (the port's own)" made the port's `~Cloud Shadows`). The user's report of 2 December 2026: "one
does not feel that they cast shadows: instead, the light just drops". Why, measured before (the journal's "light:"
line, Brianza_JR, `wseed=7`, broken clouds, coverage 0.6):
- **the scene's ambient followed the clouds over the camera's sun**: `~Sky Scene Light` gave the ambient back 0.3 of the
  sun's light the clouds took at the camera (`sky.c` `sky_scene_light`, `lost`), for the whole scene: at 08:00 it went
  from 0.011 to 0.233 within one run (the camera's sun seen from 1.00 to 0.23), against a clear sky's ambient of about
  0.3: when a cloud passed over the camera, every shade of the picture (the cars' undersides, the stands, the shadows of
  the walls) brightened at once and the sun's side was left as it was: the scene flattened, everywhere, the cloud's
  shadow itself hardly seen;
- **the clouds' map read a softer cloud than the one seen** (before `~Sky Cloud Map`: sparse flat clumps whose density
  stayed low over hundreds of metres): its shadows were wide washes of half the sun rather than shapes with edges;
- **a cumulus's shadow is larger than what the race's views show** (0.5 to 3 km against a TV camera's or the cockpit's
  few hundred metres): the whole picture is in it or out of it, and only a wide view sees its edge pass.

With `~True Cloud Shadows` (PC 1 with `~Cloud Shadows`; Vita 0, which has no clouds' map):
- **the clouds' shadow map marched through the view's extinction** (`sky_program.c` `tcs_text`, part 2 of the sky's programs):
  with `~Sky Cloud Map` the eye's steepened extinction (`saturate(d * 3)`, its sharp edges), 40 samples along the sun
  through the layer rather than 24 (a small cumulus at a low sun is no longer stepped over), the march left once 0.1 %
  of the sun is left; the forward scattering still lets 0.7 of the depth through, as the camera's sun (`sun_visibility`,
  which takes the same extinction). The map is drawn each frame from the same warped volume, the same wind's offsets
  and the same thresholds as the view: each cloud that is seen has its shadow, where the sun of the hour puts it, moving
  with it;
- **the sun's penumbra**: the lit programs read the map through the sun's disc as seen from the ground at the clouds'
  height (`vk_prog_glsl.c` `k_cloud_disc`: four readings spread as the disc, each axis's variance r² / 4, in place of one;
  `SunP` `cl.w`, `sky_cloud_shadow_penumbra`): the radius r is the sun's angular radius (half of
  `~Dynamic Shadow Sun Size`, the real sun's 0.53 degrees) times the distance along the sun to a third of the layer
  over its base (where a cumulus is dense): 14 m at Brianza_JR at 13:00 (sun 44.5 degrees, base 1,557 m, top 3,219
  m), 23 m at 08:00 (sun 22.9 degrees, base 1,154 m, top 3,477 m), 52 m at a 10 degree sun; a shadow's edge is about twice that wide over the map's own texel
  (15.6 m), sharp under a high sun, soft at its end of the day;
- **only the sun's direct light drops in a cloud's shadow**: the map multiplies the sun's term of each lit program at
  its pixel (as before); the sky's light given back (0.3 of the sun's light the clouds take, the clouds' lit sides) no
  longer follows the camera's own sun but the share of the sun on the ground about the camera (`area_sun`: the mean of
  `sun_visibility` on 8 x 8 points 1 km apart about the camera's kilometre, two points a frame, the whole grid in 32
  frames and at a session's first frame): the same ambient wherever the camera stands in the field of clouds, the
  shade in a cloud's shadow the sky's light, as under the real sky; the light line prints that share (`about`);
- **an overcast sky** stays uniformly soft: its closed deck takes the sun everywhere on the map, the area's share 0, the
  ambient given back whole, as before.

**Read** when the sky's programs are made (the map's text, the lit programs' text), with `~Cloud Shadows`. Off, the
programs' texts and the light are the first version's, byte for byte.

**Determinism.** Drawing only: the map, its penumbra and the area's share read the sky's clouds; nothing of the
simulation is read or written (its clouds stay the game's uniform share of the sun: "A dry line drawn by the cars, and the sun
drying the track (port choices)").

**The port's choice** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~True Cloud Shadows` | 0 | 1 | with `~Cloud Shadows`: the shadow map marched through the view's extinction in 40 samples, the sun's penumbra at the clouds' height, the ambient given back by the clouds over the ground about the camera (above); 0: the first version's shadows |

**Checks** (pictures kept outside the repository, 1,280 x 720, FSAA 8 samples):
- a cloud's shadow passing over the main straight (`seq_s3`: Brianza_JR at 13:00, `wseed=3 skytest=0.45,0.55
  timescale=20`, the view held 120 m over the watched car, ten pictures 1.5 s apart, the clouds moving 150 m a second
  at that scale): the straight and the pits in the cloud's shadow, its edge crossing the grass on the right, then the
  straight in the sun; the asphalt 26 levels of 255 in the shadow, 80 in the sun (the sky's light alone against the sun
  and the sky); the same pictures with the commit before (`seq_s3_cl`: the same shadow, its shade a little lighter,
  28 levels, by the ambient given back for the camera's own sun) and with the build before the day's work
  (`seq_s3_before`: other clouds; the whole picture's light rose by a tenth within 1.5 s, no edge seen);
- `check_tcs0`: `~True Cloud Shadows` 0 against the commit before (Brianza_JR at 08:00, broken clouds, the TV camera
  and the cockpit): identical, pixel for pixel;
- `gen_ui_data --check`: the choice in the 26 languages.

## The middle and high layers remade (port choice)



3 December 2026. **Not the game's** (its sky is the track's pictures: "Dynamic sky, clouds, weathers and storms (the

port's own)"). The user's report: the old flat clouds were still drawn with the new volumetric clouds. What was flat,

found with the test words `skylayers=M` and `skylayer=MC,MK,HC,HS` and the load's line `sky: SKYBOXI's own meshes`

("Test words"; 13:00, `wseed=3 skytest=0.45,0.55`, 1,280 x 720):

- **Montreal_GP** (F1 2000 by RVR) and **Brianza_JR**: their `SKYBOXI` holds only the distant scenery (`skyboxi.gmt`,

  244 to 279 m away and −2.5 to 8.3 degrees at Montreal_GP, 930 to 1,300 m and −5.8 to 3.1 degrees at Brianza_JR): no

  painted clouds. The flat, streaky clouds that repeat over the volumetric cumulus are the dynamic sky's own high layer

  (`~Sky Variety`'s cirrus, high 0.53 in that session's regime): `skylayers=4` takes them away, `skylayers=8` (no

  volume) keeps them, `skylayers=1` changes only the horizon's scenery. The middle layer forced to altocumulus

  (`skylayer=0.7,0.9,0,0`) shows the same flat, tiled look; `skylayers=2` takes it away.

- **MetropolitanExpress** (a mod) also holds the track's own painted cloud domes under `SKYBOXI`, drawn over the dynamic

  sky: "The track's painted clouds under the dynamic sky (port choice)".



**Why the layers looked flat and tiled** (`sky_clouds.c` `mid_field`, `high_field`, the program's `sk_mid`, `sk_high`;

"A sky per session: regimes and layers (the port's own)"): each was one surface at its height, read once where the

eye's ray meets it and lit by one term (the key light's forward scattering and the zenith's light): no thickness, no

light through the cloud, no grey core. Their patterns were read in the 64 x 64 x 64 noise volume on the world's axes:

the altocumulus' cells its Worley channel at a period of 2.9 km (9 km / 3.1), the same lattice of cells every 2.9 km

along both axes to the horizon; the cirrus' two octaves on the same axes along the high wind.



With `~Sky Cloud Layers` (PC 1, with `~Sky Variety`; Vita 0, where the game's sky is drawn):

- **thin volumes** (`sky_program.c` `k_layer_funcs`, `k_layer_body`, put into the sky's program by `layers_text`): the middle

  layer 900 m thick for a veil, 350 m for altocumulus cells (by the regime's kind), marched in three samples through

  its thickness along the eye's ray, its path through it at most four thicknesses at a grazing view (a deck thickens

  toward the horizon, as a real one seen from below); its profile thicker where it is denser (`sk_lprof`: a veil fills

  it from half its density, a cell is a lens: rounded cells); its extinction 2.6 (veil) to 6 (cells) optical depths

  straight across, times the regime's opacity. The high layer in one sample, 0.45 optical depths times its opacity,

  its fibres (its third octave) taking it from 0.45 to 1 of that.

- **lit as the low clouds are** (`sk_llum`): the sun through the part of the layer above each sample (below it when

  the sun is under the layer), its height held at 0.3 at least, in three octaves of scattering with the volume's

  phase (Henyey-Greenstein, 0.8 forward and −0.3 backward); a diffuse share; the sky's ambient from the ground's light

  at the layer's base to the zenith's at its top, less where the path above is deep: bright edges toward the sun, grey

  cores, the glow about the sun. The air's haze fades them with the distance as before.

- **patterns that do not repeat**: the veil two octaves of the volume's Perlin (periods 9 and 3.7 km) turned 35 and

  116 degrees; the cells the greater of two Worley fields (periods 2.9 and 4.1 km, the second turned 67 degrees) in

  patches of 7.3 km turned −21 degrees; the cirrus three octaves along the high wind, the second and third turned 9 and

  −6 degrees (the third its fibres), bent into hooks by the slower warp as before. Octaves whose periods and angles

  share no multiple: no lattice comes back at a spacing.

- **the weather's map** (with `~Sky Cloud Map`: "The clouds' weather map (port choice)"): both layers read its warp (up

  to 2.5 km), its coverage's spread (the middle layer 1.1 times the map's share, the high one 0.7 times, less toward a

  full cover; the cirrus' cover held at 0.85 at most unless the regime asks for more, so that the map never closes it

  into a sheet) and its cells' strength (0.8 to 1.25 times the middle layer's depth, 0.75 to 1.3 times the high one's).

- **shadows that match**: the clouds' shadow map (`layers_text`, part 2 of the sky's programs) and the camera's sun

  (`sun_visibility`, `mid_tau`, `high_tau`) take the layers' optical depth across them over the sun's height (0.1 at

  least), from the same fields and the same winds: a veil dims the sun and the ground under it, an altocumulus field

  dapples the ground with its cells, cirrus barely.

- The coverage's thresholds are measured on the new fields at a session's start (`quantiles_2d`: 2,304 points, 9 noise

  samples each in place of 4). The regimes are unchanged: the veil, the altocumulus field, the cirrus' streaks, their

  heights, winds and opacities, drawn per session as before.



**Read** when the sky's programs are made (a change needs a restart). Off, the program's text and the CPU's fields are

the first version's, byte for byte (`layers_text` changes the text only when the choice is on).



**Determinism.** Drawing only: the fields are the port's own noise; nothing of the simulation is read or written (its

clouds stay the game's uniform share of the sun).



**Cost** (the PC manual's "The middle and high layers and the track's painted clouds: their cost"): at most 0.04 ms a

frame on an RTX 4090 at 1,280 x 720, about 0.2 ms at 3,440 x 1,440.



**The port's choice** (`port.h`):



| Line | Vita | PC | Effect |

|---|---|---|---|

| `~Sky Cloud Layers` | 0 | 1 | with `~Sky Variety`: its middle and high layers drawn as thin volumes lit as the low clouds, patterns that do not repeat, the weather's map, the same depth in the clouds' shadows and the camera's sun (above); 0: the first version's flat layers |



**Checks** (pictures kept outside the repository, under `captures/sky_clouds2/`, 1,280 x 720, `wseed=3

skytest=0.45,0.55`, the cockpit on the grid at 15.5 s; `before_*` with `opt=Sky_Cloud_Layers=0

opt=Sky_Track_Clouds=1`, `after_*` the choices' values; the same hours and seeds):

- `montreal_cirrus_1300` (Montreal_GP, the session's cirrus): before, flat streaks that repeat over the cumulus;

  after, fibrous cirrus along the high wind, thinner where the map clears them, nothing that comes back at a spacing;

  the picture's top 200 rows at full white (250 or more in each channel) 26 % against 42 % before, at Brianza_JR

  (`brianza_cirrus_1300`) 14 % against 27 %;

- `brianza_altocumulus_1300` (`skylayer=0.7,0.9,-1,-1`: before, the same flat cells every 2.9 km; after, rounded

  cells with grey shading, in clusters and gaps), `brianza_veil_1300` (`skylayer=0.85,0.1,-1,-1`: a veil with

  structure, thinning in spells, brighter than before about the sun: 46 % of the top rows at full white against 20 %),

  `brianza_dusk_1845` (`starttime=1125 skylayer=0.5,0.85,-1,-1`: clustered cells in the dusk's pink, not tiled);

- `Sky_Cloud_Layers=0` against the commit before (Brianza_JR at 13:00, the cockpit, `find/brz_1300_hide0`):

  identical, pixel for pixel;

- `gen_ui_data --check`: the choice in the 26 languages.



## The track's painted clouds under the dynamic sky (port choice)



3 December 2026. **Not the game's**: the game draws a track's cloud layers (the instances `CLOUDSNY…` and

`CLOUDRNY…` under `SKYBOXI`, `spec_ciel.md` §4: their alpha by the weather's n̄) with the `SKY` dome's pictures as its

whole sky. With the dynamic sky (`~Dynamic Sky`) the dome is the port's air and clouds, and those painted layers were

still drawn over it as the game draws them: two skies at once, painted cloud domes over volumetric clouds. Found on

MetropolitanExpress (a mod: `CLOUDSNY` `ssky.gmt` and `CLOUDRNY` `rsky.gmt`, 38 to 2,730 m away, −4.3 to 82.3

degrees) and RallyWorld's rondecevenole; Montreal_GP and Brianza_JR hold none (their `SKYBOXI` is their distant

scenery alone).



With `~Sky Track Clouds` 0 (PC; the Vita 1, the game's: it draws the game's sky pictures) the batches under a

`CLOUDSNY…` or `CLOUDRNY…` entry (its meshes and what hangs under it) are left out while the dynamic sky is on

(`track_sky.c` `sky_hidden`, `sky_dome_loaded`); the rest of `SKYBOXI` (the horizon, the mountains, the distant scenery)

and the domes' and `CLOUDY`'s rules are as before. The game's sky pictures (`~Dynamic Sky` 0) and the light sky

(`~Light Sky`, whose dome has no clouds of the port) keep them whatever the value: there they are the sky's clouds.

The load's line says it: `sky: dynamic sky on (...); the track's cloud layers 2 batches, left out (~Sky Track Clouds

0)` (", drawn over it (~Sky Track Clouds 1)" at 1; nothing more on a track without them).



**Read** at a track's load. At 1, the batches are drawn as before.



**Determinism.** Drawing only.



**The port's choice** (`port.h`):



| Line | Vita | PC | Effect |

|---|---|---|---|

| `~Sky Track Clouds` | 1 | 0 | under the dynamic sky, the track's painted cloud layers (`CLOUDSNY…`, `CLOUDRNY…`) drawn over it as the game draws them; 0: left out, the rest of `SKYBOXI` drawn (above); the game's sky pictures keep them whatever the value |



**Checks** (pictures kept outside the repository, under `captures/sky_clouds2/`, 1,280 x 720, MetropolitanExpress at

13:00, `wseed=3 skytest=0.45,0.55`, the view 176 m over the track toward the east, `viewworld=-3168.7,30,376,

-2168.7,206,376`):

- `metropolitan_trackclouds_drawn_1300` (`opt=Sky_Track_Clouds=1`) and `metropolitan_trackclouds_only_1300` (0), both

  with `~Sky Cloud Layers` 0: the painted layers' shapes, faint at n̄ 0, over 18.8 % of the picture, up to 10 levels of

  255, all in the sky; the scenery at the horizon unchanged;

- `before_` and `after_metropolitan_trackclouds_1300`: with both choices at their values;

- `Sky_Track_Clouds=1` with `Sky_Cloud_Layers=0` against the commit before (`find/metro_1300_hide0`): identical, pixel

  for pixel;

- `gen_ui_data --check`: the choice in the 26 languages.



## A light dynamic sky on the console (port choice)

26 November 2026. **Not the game's**: the port's dynamic sky ("Dynamic sky, clouds, weathers and storms (the port's
own)") made light enough for the console, whose GPU has no room for the clouds' march (`~Dynamic Sky` is 0 there). The
roadmap's "A light dynamic sky on the Vita".

**What the player sees** (`~Light Sky` 1; 0 on both machines until the console has measured it, below): the track's `SKY` dome shows the clear air of the game's
hour, as the dynamic sky draws it without its clouds: blue by day and paler toward the horizon, the sunrise's and the
sunset's colours, the blue hour, the night dark with the moon's faint light; the sun's disc and its corona, the moon's
disc lit by its phase; the scene's fog veiling the dome at the horizon as the game veils it. No clouds of the port, no
stars; the rest of `SKYBOXI` (the distant scenery, the horizon, the track's own cloud layers) is drawn over it as the
game draws it, and the scene's light stays the GDB's (`~Sky Scene Light` 0).

**How** (`sky_atmosphere.c` `sky_lite_params`, `lite_row`, `k_lite`; `track_sky.c` `sky_dome_pass`, `sky_dome_loaded`; `shaders.c`
kind 8; `gfx.h` `GfxProgFeat.sky` 8; `gfx_vitagl_prog.c` `lite_sky_vertex_source`, `lite_sky_fragment_source`;
`platforms/pc/src/vulkan/vk_prog.c`):
- **A table the processor fills** (64 x 32 texels, RGBA8, 8 KiB): for each direction the dynamic sky's own colour, the
  same atmosphere (`atmo`: Rayleigh's air, Mie's haze, the ozone, 12 samples along the eye's ray from 300 m), the same
  exposure (`exposure_of`, the zenith's light), tone curve and display gamma, of the key light alone: the sun, or the
  moon when its light at the zenith is the larger (the sun's twilight then gone), plus the airglow. A texel's column is
  the direction's angle phi from the key light's azimuth (u = sin(phi / 2): finer about the light), its row the
  direction's height (v = the square root of the elevation's sine: finer at the horizon); a sky lit by one light is the
  same on both sides of the light's vertical plane, so half a turn covers it. Below the horizon the horizon's colour.
- **Cheap rows**: for a given height of the eye's ray the air along it is the same whatever its azimuth (the samples'
  heights, densities and transmittance toward the eye): a row computes them once (12 samples), then each texel only
  reads the light's transmittance at each sample in a table of it made once a run (64 x 32, the law of the dynamic sky's
  `sunlight`, 1.4 ms of the emulator's processor) and computes the two phases. A table is made again, 8 rows a frame (4
  frames), when the key light has moved by a tenth of a degree or the exposure by 2 % (the first one whole at the first
  frame); the hour's values (the sun's transmittance, the moon, the exposure) are worked out again when the sun has moved
  by a twentieth of a degree.
- **The program** (kind 8; its text once in `sky.c`, wrapped in CG on the console and in GLSL on the PC like the dynamic
  sky's): the dome's position only; per pixel, the direction from the eye, the table read at (u, v), the sun's corona
  and limb-darkened disc and the moon's disc (its phase lit by the sun) from the frame's sun and moon (their colours as
  the display shows them, worked out with the hour's values), then the game's veil of the dome by the scene's fog
  (whole at the horizon, a third above the band, the dynamic sky's row 11 for a clear sky). One texture read and a few
  operations a pixel of the dome, where the game's sky reads its pictures.
- **When**: at a track's load, where the dynamic sky is off or could not be made and the scene has a `SKY` dome
  (`sky: dynamic sky off (~Dynamic Sky 0), light sky on (~Light Sky 1): ...`); a scene without a sun (no `Latitude` in
  its GDB) keeps the game's pictures. The PC keeps the dynamic sky (`~Light Sky` 0 there: nothing changes).

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Light Sky` | 0 | 0 | where the dynamic sky is off, the `SKY` dome drawn as the clear air of the hour (the dynamic sky's atmosphere in a table the processor makes again as the sun moves), the sun's and the moon's discs, the scene's fog at the horizon; 0 the game's sky pictures. Read at a session's start. The Vita's light version of the dynamic sky, 0 until the console has measured it |

**Determinism.** Drawing only: it reads the game's hour, sun and fog, writes nothing, draws from no sequence.

**Journal**: `prof sky:` every 5 s: the tables made (in the block, since the start), the processor's time of the last
table and of a frame (the mean of the block), how many times the hour's values were worked out, the transmittance's
table, the key light and the exposure.

**Seen in Vita3K** (the console's CG compiler of the emulator: `shaders: program 32 light sky: ... cache 0/2, 222 ms`,
compiled at the first load, then from the cache; pictures kept outside the repository, `captures/vita_batch/`, the
emulator's window captured, Brianza_JR, the rTrainer of OW Challenge 2006, the cockpit, `opt=Light_Sky=0` for the
game's sky): `t4_sunset_pair.png` (17:40 to 18:31 with a time scale of 40, the game's sky left, the light sky right): the
game's one blue-grey picture against the clear air going from a pale yellow to the sunset's orange at the horizon and a
pink above it; `t4_noon_night_pair.png`: at noon the game's dome picture holds painted clouds, the light sky a clear
blue paler toward the horizon (the dome's clouds are gone with its picture, as the dynamic sky replaces them by its
own); at 22:00 the game's deep blue picture with its stars against a dark grey-blue sky lit by the moon (the key light
then) with the airglow's faint orange low over the horizon. The program compiled (`cache 0/2`, then `2/2`), no GL
error.

**Cost** (Vita3K, the same runs, `prof` blocks of 5 s; the emulator's times, not the console's, whose processor is
slower and whose GPU the emulator does not time): at noon (the profile's time scale) a table every 5 to 10 s, 1.5 to
2.8 ms of the processor each (spread over 4 frames), the hour's values worked out 1 to 3 times a block, 0.004 to 0.009 ms
a frame of the processor on the mean; at sunset with a time scale of 40, 7 or 8 tables a block, 0.05 to 0.10 ms a frame;
the transmittance's table 1.4 ms once. With and without the light sky (`t4_cost_noon_on`, `t4_cost_noon_off`, 60 s of
race): 60 images a second both, `perf:` draw 3.2 to 3.3 ms both, `prof:` draw 1.95 to 1.98 ms both, the main view 227
draws against 228, 70 programs against 72 (the game's sky material's own); the GPU's time a picture (`prof pace:`) held
by the emulator's vertical sync at 13.3 ms both. The table: 8 KiB of GPU memory.

**To measure on the console** (roadmap, "A light dynamic sky on the Vita"): a race at Brianza_JR by day, then
`~Light Sky="0"` in `rfvita_options.ini` for the same race: the `prof pace:` line (the GPU's time a picture), the
`prof:` line's draw and frame times, and `prof sky:` (the processor's time a frame and the last table's); at sunset with
a time scale (the tables made most often). If the GPU's time a picture rises by more than about half a millisecond, or
the sky looks wrong (bands, a seam where the table wraps behind the sun), `~Light Sky="0"` keeps the game's pictures.

## The sky's effects (port choices)

4 December 2026, the user's request of the same day (clouds as real ones, without a pattern; a grade, a lens's flare,
the air's veil, the sun's shafts and an automatic exposure, each from the sky and the weather of the moment, measured
on the graphics card). **Not the game's**: rFactor draws its sky as pictures and has none of these; they belong to the
port's dynamic sky ("Dynamic sky, clouds, weathers and storms (the port's own)") and to the PC's picture of floating
point ("Tone mapping (port choice)" in the PC manual). None of their values is set by eye: each comes from `sky.c`'s
air, sun, clouds and light of the frame, or from a published measurement or law (the sources below). Written from the
articles and the documents; no code of another project.

### The clouds without a repeated pattern

**The cause.** Under an overcast or rainy sky the clouds showed a grid of light and dark cells. It came from the noise
volume (64^3 texels, repeated) read along the world's axes at a fixed depth for its fourth channel, with strong
contrast factors on top: the coverage's mask (x 0.3 to 1.7, tiles of 4.8 and 1.2 km), the deck's masses (x 0.45 to 1.55
at three scales in ratios of 2), the storm's rim and the rain's curtains. Once the clouds covered the sky, the volume's
period showed as a lattice.

**The fix** (`sky.c`): every 2D reading of the volume goes through axes turned by angles with no common period (28, 63,
-47 degrees...) and through a field of two or three turned and warped readings, whose spread is measured once on the
atlas (a threshold is then a share of the field, not a fixed number); the coverage's mask is gone, and a dark deck's
light varies by a field of optical depth of low contrast (Beer-Lambert on its thickness, fading with the distance), as
a nimbostratus shows no elements from the ground (WMO, *International Cloud Atlas*: "diffuse by falling rain"); under
heavy rain, pannus (the Atlas's ragged low clouds under As, Ns, Cu, Cb), its share from the rain's rate and the cover;
the volume's depth follows the weather map (each place its own slice); the layers lean with the wind's shear (an Ekman
spiral by the regime's stability; Penn State METEO 361) and the cells form and dissolve at their genus's life (fair
weather cumulus about 20 minutes, stratus hours, cumulonimbus 45 minutes); the pannus moves with the wind at its height
(the logarithmic profile). No new draw of the session's random: the simulation does not change.

### The effects

Each is a line of `port.h` (PC 1, the console 0: it has no picture of floating point), hidden in the launcher
(`choices.txt`) but `~Lens Flare` (a switch of the graphics page's Picture group since 5 December 2026, as the colour
grading's six below), read at the first frame of a race. `sky_post.c` `sky_post_frame` gives the frame's values once a frame
(the main views' cameras, rectangles and projections, the air, the sun, the lens, the exposure's target and the grade:
`gfx.h` `GfxPost`), after the views and before the world's part ends; the PC's backend (`vk_post.c`, `vk_tone.c`)
draws them in the world's pass: the air at half the screen's size, the measure on 64 x 32 cells, then one pass at the
screen's size that gives the surfaces their white, brings the air up, adds the lens and the exposure, and applies the
tone curve's table (which holds the colourfulness). The air and the lens belong to the frame's first world pass (the
main views'), the exposure and the grade to all of its passes; the menus and the showroom have none. The lights are
taken in the picture's own scale: the game shades in sRGB values, clamped (`shaders.c`: the texture times
saturate(ambient + diffuse x cos)), so a white card under a light reads min(light, 1) there and an 18 % grey card
0.4614 (its sRGB value) times the light, decoded by sRGB's curve as the pass reads the picture.

| Line | Vita | PC | What, from what |
|---|---|---|---|
| `~Sky Haze` | 0 | 1 | the air between the eye and the scenery (aerial perspective): along each pixel's ray, a step each 80 m (3 to 12, the depth's copy gives the length), `sky.c`'s Rayleigh and Mie at the step's height, lit by the sun (clear of clouds, times their share at the camera) and the sky's light (isotropic, the ground's 15 % albedo under it), integrated exactly over each step (Hillaire 2016); the surface's light times the air's transmittance plus that light; the haze grown by the humidity (relative humidity 0.5 + 0.3 cover + 0.15 rain, at most 0.95; Brock et al. 2016: f(RH) = (1 - RH)^-0.5), the sky's own air thicker with it; and the sky's multiple scattering (Hillaire 2020: Psi of the second and later orders, a table of 32 heights x 32 sun angles for 4 hazes made once with the atlas, about 0.1 s) |
| `~Sun Shafts` | 0 | 1 | with `~Sky Haze`: the sun at each step seen through the sun's cascades (one comparison) and the clouds' shadow map (`~Cloud Shadows`, `~True Cloud Shadows`), without the map the clouds' share at the camera: the shafts are the shadows in the air (Mitchell 2007 for what they are; marched as Wronski 2014); a sky pixel, whose air the sky's program holds lit, darkened by the shadows' share of the sun's light in its air as far as the clouds' base (8 km at most), times the air's share of the pixel as the dome draws it (1 - exp(-D / its clouds' aerial distance)): a share, never a light taken off, so a near deck or a low ragged cloud keeps its colour |
| `~Lens Flare` | 0 | 1 | what the sun does to a camera's lens, and only the sun seen (redone on 5 December 2026: "The lens flare redone" below). **The sun seen**: the share of its disc the picture shows, 32 readings over it (at least 2 pixels about its centre; a reading past the picture's edge takes the edge's pixel), a reading seeing the sun where the depth is the sky's or where the light passes 8 times the game's white (the sun through a glass that writes the depth), that share smoothed over 0.12 s; its light into the lens (the irradiance, pi times the scene's sun) through the clouds as the scene's light takes it (`sky.c`'s march to the sun and the deck's cover) and through the hood: whole within the centre picture, fading to nothing 10 degrees out of it, none behind the camera. **The glare** (the lens's veiling glare): about the sun by each pixel's angle from it, A / (theta^2 + theta0^2) x (1 - (theta / 30 deg)^2)^2, theta0 the sun's angular radius, carrying 1.5 % of that light (ISO 9358's index of a coated lens, 1 to 2 %; the law of a glare spread function, Talvala et al. 2007; its fall as 1 / theta^2, Stiles and Holladay, CIE 146:2002): A = 0.0006, a third of it within 1 degree, 60 % within 3, nothing past 30; in every main picture by its own rays (an ultra-wide picture or three screens alike). **The ghosts**: a declared onboard camera's lens, a protective window (N-BK7, flat, 2 mm), 8 mm of air, a biconvex singlet (N-BK7, radii 31 mm, 4 mm: f about 30 mm) with the stop at its front (f/4), its four faces with a broadband anti-reflection coating of three layers (quarter-half-quarter: Al2O3, ZrO2, MgF2 at 550 nm, 0.04 to 0.2 % across the visible; Lockhart and King 1947, Macleod), and the sensor's uncoated cover glass (4 %). Each ghost is light reflected at a later face and back at an earlier one (10 pairs): its paraxial matrix gives its centre on the line from the axis to the sun and its radius (the stop imaged), its radiance R_a R_b of that light over its disc (Hullin et al. 2011, Lee and Eisemann 2013), at 610, 550 and 465 nm (N-BK7's Sellmeier coefficients); a ghost the brightest sun leaves under 2^-12 is not drawn (13 of 30 remain, 0.01 to 0.03 % of the light together); worked out once, drawn in the centre picture. Nothing else adds light: no veil over the picture, nothing from a hidden sun, an overcast sky or the night |
| `~Auto Exposure` | 0 | 1 | the picture's exposure from its histogram: 64 x 32 cells of the scenery (the sky, and every reading past the natural light's white, are lights, not surfaces: a reflected-light meter; "The exposure that only brightens"), weighted as a camera's centre-weighted meter (75 % within the central circle of a third of the half height), 64 bins of a quarter EV, the mean of the log between 40 % and 95 % of the weight (the darkest and brightest left out; Vlachos 2008); the exposure takes back the game's share a of the difference with the scene's 18 % grey card under its light (the game's law of adaptation: the picture as the light's power 1 - a, a about 0.83; "Headlight beams as light (port choice)"), never under the game's picture and two stops over it at most (the pupil's range, 2 to 8 mm: Watson and Yellott 2012), less as the lights the game shows nearly white take the picture (none once they take 5 % of it): it only brightens, the night stays a night, the road in the beams stays the game's; reached exponentially, a third of a second toward the light and 1.7 s toward the dark (the pupil closes in about 1 s, opens in about 5 s; Pattanaik et al. 2000). `~Tone Mapping Exposure` stays its scale (a scene at its own grey keeps it) |
| `~Sky Grading` | 0 | 1 | the picture's colour as an eye in the scene sees it: its surfaces adapted, CAT02's von Kries gains from the scene's white (the ambient and the sun on level ground, through the clouds) to the clear noon's (the GDB's full day), by CIECAM02's degree of adaptation D at the adapting luminance (a fifth of the white's) times the cones' share of the eye's response (CIE 191:2010's mesopic coefficient m, for an S/P ratio of 1: 0 at 0.005 cd/m2, 1 at 5; the night's blue is the rods', not a light the cones adapt to), one matrix on the scenery's pixels in the effects' pass (the sky is a light, not a surface under the scene's light; a pass without the depth's copy, a mirror, takes it whole); the colourfulness by the light's level against the clear noon's (the Hunt effect: F_L^(1/4); CIE 159:2004), baked into the tone curve's table (Selan 2005) again when it moves by 1 %, at most every 0.25 s; the contrast is the air's (`~Sky Haze`); with `~Grade Light Colour` its degree, its scene's white and the white aimed at are the colour grading's, with `~Grade Saturation` its colourfulness is shared out by tone ("The colour grading, bloom and glare (port choices)") |
| `~Grade Curve` | 0 | 1 | the tone curve changes with the scene's light as a weather mod's grading changes it (Uchimura's curve and a minimal AgX), added after GT7's curve as that change alone: deeper blacks on a clear day, a softer overcast, the night's shadows opened; 1 its shape only (the mean grey kept), 2 its brightness too; "The colour grading, bloom and glare (port choices)" |
| `~Grade Saturation` | 0 | 1 | the colours by tone (a brightness with the green and blue weights swapped, cubed, against a threshold), `~Sky Grading`'s colourfulness shared out by tone: at night the dark tones lose their colour, the lamps keep theirs; baked into the table |
| `~Grade Sun` | 0 | 1 | facing the sun (the share of its disc seen, its height from 2 to 12 degrees), more contrast about the mean grey, a little darker and paler, never a veil; after the table |
| `~Bloom` | 0 | 1 | the eye's scattered light about the bright points (CIE 146:2002, a pyramid of octaves: Jimenez 2014), the light past twice the game's white by day, once at night, to about an eighth of the picture's height; with it `~Lens Flare`'s glare is left out (its ghosts stay) |
| `~Glare` | 0 | 1 | a star of 14 faint rays (Kawase 2003's streaks) about the light past four times the bloom's threshold only: the sun's disc seen, a glint, a lamp |
| `~Grade Light Colour` | 0 | 1 | `~Sky Grading`'s degree of adaptation from the weather mod's automatic white balance (at most 0.12, none at night or in the rain, the low sun's red kept, an overcast warmed): the light's colour mostly kept |

**Determinism.** Drawing only: nothing of the simulation is read or written, no draw of the session's random; the
simulation's lines do not change.

**The sources.** WMO, *International Cloud Atlas* (nimbostratus, pannus); Penn State METEO 361, "Vertical Wind Shear";
A. Schneider, N. Vos, "The Real-time Volumetric Cloudscapes of Horizon Zero Dawn", SIGGRAPH 2015, and A. Schneider,
"Nubis", SIGGRAPH 2017 (their ideas only); S. Hillaire, "Physically Based Sky, Atmosphere and Cloud Rendering in
Frostbite", SIGGRAPH 2016, and "A Scalable and Production Ready Sky and Atmosphere Rendering Technique", EGSR 2020;
K. Mitchell, "Volumetric Light Scattering as a Post-Process", GPU Gems 3, 2007; B. Wronski, "Volumetric Fog", SIGGRAPH
2014; C. A. Brock et al., Atmos. Chem. Phys. 16, 4987, 2016; M. B. Hullin, E. Eisemann, H.-P. Seidel, S. Lee,
"Physically-Based Real-Time Lens Flare Rendering", SIGGRAPH 2011; S. Lee, E. Eisemann, "Practical Real-Time Lens-Flare
Rendering", EGSR 2013; Schott's N-BK7 data sheet; ISO 9358 (veiling glare); E.-V. Talvala, A. Adams, M. Horowitz,
M. Levoy, "Veiling Glare in High Dynamic Range Imaging", SIGGRAPH 2007; CIE 146:2002, "CIE Equations for Disability
Glare" (the Stiles-Holladay law); H. A. Macleod, *Thin-Film Optical Filters*, and L. B. Lockhart, P. King, "Three-Layered
Reflection Reducing Coatings", JOSA 37, 1947 (the quarter-half-quarter coating); Unity's HDRP lens flare documentation
(the idea of a source just out of the screen still flaring: its "Allow Off Screen"); A. Vlachos, "Post Processing in The
Orange Box", GDC 2008; S. Lagarde, C. de Rousiers, "Moving Frostbite to Physically Based Rendering 3.0", SIGGRAPH 2014;
S. N. Pattanaik et al., "Time-Dependent Visual Adaptation for Fast Realistic Image Display", SIGGRAPH 2000;
A. B. Watson, J. I. Yellott, "A unified formula for light-adapted pupil size", Journal of Vision 12(10), 2012;
J. Selan, "Using Lookup Tables to Accelerate Color Transformations", GPU Gems 2, 2005; CIE 159:2004 (CIECAM02:
N. Moroney et al., 2002); CIE 191:2010, "Recommended System for Mesopic Photometry Based on Visual Performance".

**Checks** (pictures kept outside the repository, under `captures/sky_effects/`, `before/` the commit before the
clouds, `after/` this one, 1,280 x 720, 8 samples, Brianza_JR, F1 2000 RVR's BAR, the same test words):
- the clear noon, five pictures 2 s apart at a time scale of 20 (`clear1200_seq`): the cumulus form, drift and fade
  as the wind and their life say (their shadows fall elsewhere than before: the scenery's light differs with them);
- an overcast deck (`deck1300_up`), the rain (`rain1300_up`, `rain1300_cockpit`) and the showers (`showers1300_up`),
  looking up: no cell, lattice or repeated clump at any scale (the user's photo of 4 December showed cells); under the
  rain the scenery grey instead of blue-grey (the surfaces adapted to the rain's light), the sky as the sky draws it;
- a low sun at 17:30, broken clouds (`lowsun1730`) and a clear sky (`sunclear1730`, `skytest=0,0`): the haze over the
  far stands, two small ghosts of the sun on the line through the centre, the cockpit's shade neutral instead of blue;
- the night at 22:00 (`night2200`): the exposure within its bound, the picture about as dark as the game's (the scene's
  mean a third of a stop under the fixed exposure's), the sky's colours faded (the Hunt effect), no colour cast.

The shadows' darkening of a sky pixel was first a light taken off: under a near deck of showers it emptied the red and
the green of a low ragged cloud (a navy blue patch); it is now a share of the air's own share of the pixel. The grade
was first one table for the whole picture: it turned the rain's and the night's grey skies sepia (the gains that
neutralise the scenery's blue light warmed the sky, which that light does not light); the gains now act on the
scenery only, and the night's are the cones' share. The exposure's target was first a 2.2 power of the light: in the
dark the picture's sRGB curve reads 3 to 8 times more, and the night went two stops darker; the target is now the grey
card as the game shades it.

The cost on the graphics card: the PC manual's "The sky's effects: costs".

### The exposure's journal

A port tool (the test word `expolog=S`, PC): every S seconds of the frames' times summed, the frame's measure (the
adaptation's two texels and the histogram's 64 bins, 1,056 bytes) is copied into the frame's arena after the
adaptation's pass and read when the frame's slot comes back, its fence reached (`vk_post.c` `journal_take`,
`vk_post_journal_read`; nothing waits, as the wet look's probe), then said in one line of `log.txt`:

```
expo: 29.77 s (frame 1830): exposure +0.00 EV, aimed +0.00 (its bound 0.00); the trimmed mean -10.59, the grey -9.50
(share 0.83), median -11.12, 95th -9.37; weight 966.0, past the natural white (0.0031) 85.5 %, the lights the game
shows nearly white 55.5 %; the sun seen 0.07, its facing 0.000
```

the exposure applied (log2) and the one the measure aims at (its bound in brackets), the trimmed mean of the log2 of the
light the measure counted and the scene's grey (both log2 of the picture's linear light), the game's share a, the
histogram's median and 95th percentile, the weight counted, the shares of the scenery's weight left past the natural
light's white (a white card facing the clear sun under the scene's ambient, the game shading in clamped values: 1 by
day, the night ambient's white at night; with `~Directional Light` its own white facing the sun when larger, a high
sun's about 1.3: `GfxPost.expo_white`, `sky.h` `sky_dir_light_info`) and of the lights the game shows nearly white (from
two stops under its white to that white, the bound given back to them), then the share of the sun's disc seen and
`~Grade Sun`'s facing. The copy is made only on the frames the journal takes; the picture is not changed. The line
above: MetropolitanExpress at 22:00, the road ahead in the car's beams, 55.5 % of the scenery nearly white: no
brightening ("The exposure that only brightens").

### The exposure that only brightens

18 December 2026, the user's reports of the same day: at night on a lit track "the auto exposure lowers the brightness
even at night, so it is dark for nothing as soon as a light is in view"; "it touches every track, sometimes it gets too
dark even in full daylight".

**What the measure did** (the journal above, `expolog=0.25`, 1,280 x 720, the TV cockpit's camera, then the cockpit,
then the track's cameras; the exposure in EV over the game's picture, which is `~Auto Exposure` 0):

- **By day, the scene's grey fell with the clouds at the camera, not in the picture.** Brianza_JR at 12:00, clear: the
  grey (the target, from the light at the camera: `sky_post.c` `post_lights`, the clear sun times its share seen through
  the clouds at the eye) went from -2.47 to -5.30 (2.8 EV) where `sky.c`'s march found the sun behind a layer (seen
  0.01) while the picture's own shadows lit the scenery in full sun: the trimmed mean about -2.6 against -5.2, the
  exposure at its bound -2.00 (52 s of 127 under -0.1 EV; at 46 s the picture's centre 44.6 of 255 against the game's
  89.8). MetropolitanExpress at 12:00 the same (-2.00, 48 s of 110); Brianza_JR in the rain at 13:00 -1.20 at most (52 s
  of 104 under -0.1: the wet scenery brighter than the rain's grey, -5.5 to -5.9). The sun low (17:30): never under
  -0.06.
- **At night, the lamps.** A lamp-lit track (street lamps along its straight) at 22:00: the
  night's ambient makes a white card 0.0031 (the grey -9.50); on the grid among the lamps, 67 to 94 % of the measure's
  weight lay past that white (the lamps' glows, their cones, the pools they light), the trimmed mean -4.1 to -4.8: -2.00
  EV for 22 s. The camera turned from a wall to the straight and its lamps (`campath`): -0.55 to -2.00 EV within a
  second (32 % of the weight past the white, then 70 %). MetropolitanExpress at 22:00 (the car's own beams, `~Beam
  Light`): 60 % of the weight past the white on average, the exposure under -0.1 EV for 109 s of 122. No lamp's glow
  passed the game's white (0 %): only the night's own white tells them from the surfaces.
- `~Grade Sun` (up to 11 % darker facing the sun) was not what the user saw: its facing stayed under 0.010 in these
  runs, the sun out of the picture; it is unchanged.

**The rule** (the user's, 18 December 2026; `vk_post.c` `k_lum_fs`, `k_adapt_fs`; `sky_post.c` `post_exposure`):

1. The measure reads only the light the surfaces reflect of the scene's natural light: every reading past the natural
   white (a white card facing the clear sun under the scene's ambient, in the game's clamped shading; with `~Directional
   Light` its own white facing the sun when larger: `GfxPost.expo_white`, `sky.h` `sky_dir_light_info`) is a light and
   left out, as the sky was: a lamp, a glow and its cone, a lit sign, a glint, a reflection, the sun through a glass.
   The bloom and the glare come after the measure (they never counted).
2. The exposure never goes under 0, the game's picture: it only brightens a scene darker than its own grey, by two stops
   at most (the pupil's range), less as the lights the game shows nearly white take the picture (below), at the same
   times (a third of a second toward the light, 1.7 s toward the dark); with no surface measured (lights and sky only),
   0.
3. So a lamp brought into the picture at night counts for nothing: the exposure follows the surfaces the night lights.

**What it cannot tell.** The pool a lamp or the car's beams throw on the road is past the night's white too, and left
out with the lamp: by its light alone a lamp-lit road is not told from a glow (neither passes the game's white). At
night the exposure is then the dark surfaces', and the lit parts are brightened with them: the grid of the lamp-lit
track +0.68 EV over the game's picture (its centre 52.5 of 255 against 39.8).

**The lights the game shows nearly white** (the author's choice, 18 December 2026: "do not whiten"; `vk_post.c`
`k_lum_fs`, `k_adapt_fs`, `EXPO_TOP`). With the rule alone, the road in the car's beams (MetropolitanExpress at 22:00,
`~Beam Light`) went +0.8 to +1.0 EV over the game's picture, nearly white, its grain gone (the picture's centre 131.9 of
255 against the game's 114.5 at 30 s, 96.0 against 75.8 at 45 s). The brightening never carries to white what the game
already shows nearly white: the measure counts the lights (past the natural white) from two stops under the game's white
(the bound's reach) to that white (1: 235 of 255 on the screen through the tone curve at `~Tone Mapping Exposure` 2.5),
and the bound is given back in their share of the scenery, none left once they take the share the trimmed mean leaves
out at its top (5 %): the bound is 2 x max(0, 1 - share / 0.05) EV. By day there are none (the natural white is the
game's own white or more: Brianza_JR at noon 0.0 % over its whole lap); the street lamps of the lamp-lit track take at
most 1.0 % of it (0.5 % on its grid), the lit dials of a cockpit at night 0.8 to 1.2 %, the road in the beams up to 59 %
(55 % at 30 s, 36 % at 45 s). A light already past the game's white is not counted: the brightening cannot make it
whiter.

**The checks** (the same races and words before and after; the pictures, journals and curves kept outside the
repository). The exposure over the game's picture, its least, mean and
greatest, and the seconds under -0.1 EV:

| Run | Before | After |
|---|---|---|
| Brianza_JR 12:00, clear (127 s) | -2.00 / -0.11 / +1.80, 52 s | 0.00 / +0.43 / +1.81, 0 s |
| MetropolitanExpress 12:00 (110 s) | -2.00 / +0.14 / +2.00, 48 s | 0.00 / +0.57 / +2.00, 0 s |
| Brianza_JR 13:00, rain (104 s) | -1.20 / +0.05 / +1.21, 52 s | 0.00 / +0.24 / +1.21, 0 s |
| Brianza_JR 17:30, the sun low (139 s) | -0.06 / +0.67 / +1.54, 0 s | +0.01 / +0.67 / +1.54, 0 s |
| The lamp-lit track, 22:00 (92 s) | -2.00 / -0.14 / +1.24, 25 s | 0.00 / +0.95 / +1.64, 0 s |
| MetropolitanExpress 22:00 (122 s) | -2.00 / -1.60 / +1.18, 109 s | 0.00 / +0.22 / +1.30, 0 s |
| The lamp-lit track, 22:00, a lamp brought in (12 s) | -0.55, then -2.00 | +1.63, then +1.07 |

The ordinary clear noon is the same (Brianza_JR at 112 and 124 s: +0.85 and +0.02 before, +0.85 and +0.03 after; at 10 s
+0.50 and +0.61). MetropolitanExpress at 12:00, the rain and the low sun were measured before the lights nearly white
were counted, which changes nothing there (by day none: the natural white is 1 or more; the low sun's lights take at
most 0.8 % of its scenery, its bound stays over 1.68 against its greatest 1.54). In the beams the picture is the game's:
at 30 and 45 s the exposure 0.00 (55 % and 36 % of the scenery nearly white), the centre 114.5 and 75.8 as the game's
(at 30 s 208 pixels of the car ahead differ, by up to 49 levels: not traced, the exposure there 0.00); on the rest of
that lap +1.29 at 10 s, +0.96 at 120 s. On the lamp-lit track the grid at 7 s is the same (+0.68) and the cockpit at 60
s 0.40 EV under the rule alone (+1.60, its lit dials 0.8 %; the centre 35.9 against 41.4, the game's 19.8). The lamp
brought in gives the same pictures to the pixel as the rule alone: it moves the exposure by 0.5 EV because the surfaces
measured changed (a dark wall at -11.6, the road at -10.8), not the lamp (70 % of the weight left out, none of it nearly
white). With `~Auto Exposure` 0 the pictures are the game's (b260ca21's): the lamp-lit track's 4 and the lamp's 3
identical to the pixel, Brianza_JR's 6 within the difference the same exe makes from one run to the next (at most 1 or 2
levels of 255 on 3 of them, as b260ca21 run twice).

**The cost** (`tools/perf_bench.py`, an RTX 4090, 1,280 x 720, 7 opponents, its three views: Brianza_JR by day and at
night with the High preset's settings and with the Low's, the user's lamp-lit track at night with the High's; b260ca21's
exe, then this one, one run at a time, nothing else running): the exposure's zone 0.02 to 0.06 ms a frame before, 0.02
to 0.05 after (two comparisons more a reading); the card's frame 0.65 to 2.13 ms before, 0.64 to 2.06 after (the mean of
the 15 views 1.13 and 1.08, a view within 0.33 ms either way: the runs' noise); the processor's frame 2.36 to 5.84 ms
before, 2.35 to 5.75 after (means 3.22 and 3.27); the longest driving frame 7.4 to 48.6 ms before (a pipeline made at a
draw), 7.5 to 10.3 after. Counting the lights nearly white adds one comparison a reading and one texel read in the
adaptation's pass (not measured again).

**Left as it was.** The grey's fall by day comes from the camera's march through the clouds (`sky.c`) disagreeing with
the picture's shadow map; with the floor it can only cost a brightening (the picture is then the game's).

### The lens flare redone

5 December 2026, the user's report of the same day: the lens flare made a white veil over the whole screen; "improve
the system entirely". His picture (Brianza_HistA, the Panoz GTP, 17:30, the sun at 8 degrees ahead in the pit lane,
3,440 x 1,440): its luminance's 1st percentile 54 (8-bit sRGB), its median 63, a contrast of 27:1.

**What veiled the picture.** The same scene at 1,280 x 720 (the swingman camera, six pictures from 37 to 46 s of the
test's clock), each effect switched off in turn, the luminance's 1st percentile (the darkest regions):

| Run | p1 before | p1 after |
|---|---|---|
| the five effects (the user's settings) | 15 to 40 | 0 to 0.7 |
| `~Lens Flare` 0 | 0 to 0.7 | 0 to 0.7 |
| `~Lens Flare` alone (the four others 0) | 9 to 36 | 0 |
| `~Sky Haze` 0 | 18 to 40 | 0 to 0.7 |
| `~Sun Shafts` 0 | 18 to 37 | 0 to 0.9 |
| `~Auto Exposure` 0 | 8 to 35 | 0 |
| `~Sky Grading` 0 | 14 to 37 | 0 to 0.8 |
| the five 0 | 0 | 0 |

The veil was the lens's, and nearly all of it its uniform veiling glare: 1.5 % of the mean luminance of the whole
picture added to every pixel, sky and sun's disc included in that mean, whether the sun was seen or not. The sky's
light alone gave the floor (the darkest regions at 10 to 21 with the sun hidden); when one of the measure's 32,768
readings fell on the sun's disc (the dynamic sky's radiance there 2,500 times the sun's light, far past white), the
mean rose and the floor with it (47 to 48: the user's 54). The lift was grey and the same over the four quarters of the picture within 2 levels (its
median 18 / 18 / 18 against 3 without the flare), so the ghosts, coloured discs, added little; they were large and
bright still (one coat of MgF2, 1.3 % a face: 0.3 to 0.4 % of the sun's light, 30 discs up to 0.6 radian wide). The
readings switched it on and off: in the race's start (the sun ahead through trees, 99 pictures 0.1 s apart) the old
flare's light went from 4 to 24 % of the picture's and back between neighbouring pictures, 8 jumps of more than 5
points. The exposure, applied after it, raised it by a few levels when it brightened the picture; the air, the shafts
and the grade changed it within the pictures' differences. The clipped sky (a fifth to a quarter of the upper half
white, the same with or without the effects) is the sky's and the tone curve's, not the effects'.

**The new lens** (the table's line above): light only from the sun seen, in the field or just out of it, never a veil.
The glare's 1.5 % is the sun's irradiance into the lens, not the picture's mean: it lies about the sun (a third within
1 degree) and ends at 30 degrees; the ghosts are those of a lens coated as a camera's is (13 of 30 drawn, 0.01 to
0.03 % of the light). Both follow the share of the disc seen, read over 32 points of at least 2 pixels and smoothed
over 0.12 s: the sun through leaves or behind an edge fades in and out, a wire of a fence takes a share. The sun's
light is the scene's: the air's transmittance reddens and dims it toward the horizon (to nothing at the horizon), the
clouds take their share (an overcast or a rain: none), the night has none. The energy: the light the glare and the
ghosts add is the share the lens's faces scatter and reflect (at most 1.53 %), taken from nothing else; the disc keeps
its own (far past white, beyond the tone curve's shoulder: 1.5 % less would not show). Neither is measured by the
exposure (it reads the world's picture before the effects' pass). The glare and the ghosts are drawn by each pixel's
angle and the centre picture's projection: the same at 1,280 x 536 (21:9) and at 1,280 x 720, and in every camera
(in the cockpit the sun seen through the windscreen: a reading sees the disc by its depth, or by its light where a
glass writes the depth). The headlights
and the moon are not treated: their light into the lens is a thousandth to a millionth of the sun's, their ghosts and
glare below a step of the screen; a mod's own flares (`L2LightFlare` glows) are its own and unchanged. The game has no
sun object, sun texture or lens flare of its own (`spec_ciel` §2.6): its sun shows only in the materials' specular,
which this neither changes nor doubles (no reflection is a source of the lens's light). No starburst: the declared stop
is round and wide open (f/4).

**With the bloom.** The glare is the lens's veiling glare of the sun alone; `~Bloom` (5 December 2026, "The colour
grading, bloom and glare (port choices)") spreads every bright pixel, the sun's disc too: with it the glare is left out
(`sky.c` gives `lens_glare`'s A 0, never counted twice), the ghosts staying the lens's.

**Checks** (pictures and measures outside the repository, `captures/lensflare/`, `before/` main `62a9600f`, `after/`
this work, the same steps in both): the user's scene (the pit lane, the swingman camera, facing the low sun) at 1,280 x
720 and at 1,280 x 536; noon facing the sun (46.5 degrees up, the view held toward it); the race's start, the sun
passing behind a building's edge and through trees, frame by frame; the cockpit; the rain; the night. In the user's
scene the darkest regions went from 8 to 40 to 0 to 0.9 (the picture without the flare: 0 to 0.7), the contrast from
47 to 412:1 to over 3,500:1, and the same at 1,280 x 536 (35 and 14 before, 0.7 after); in the race's start the
flare's light is 0.1 to 1 % of the picture's and moves by at most 0.4 point between pictures 0.1 s apart (before: 4 to
24 %, jumps of 20 points), and picture by picture through the trees (99 pictures 1/60 s apart) 0.1 to 1.4 %, at most
0.15 point from one to the next (before: 4 to 24 %, 13 jumps of more than 5 points); in the rain (the clouds' cover
0.98, the sun seen 0) and at night (the sun 32 degrees under the horizon) nothing; the cockpit with the sun through the
windscreen keeps its blacks (p1 0 against 2 to 30 before). The cost on the graphics card: the PC manual's "The sky's
effects: costs".

## The colour grading, bloom and glare (port choices)

5 December 2026. **This is not a feature of the game.** rFactor 1 has no grading, no bloom and no glare: its picture is
its materials' sRGB values, clamped (`spec_ciel` §2.6). The user's wish of 5 December 2026: the PC's picture with the
look of a known weather mod's colour grading, bloom and glare (Pure LCS), without its white veil. Made again after a
clean-room behaviour specification of that mod's picture chain (a description in prose of what it does, its laws, their
numbers and their order, written for the project outside the repository); the port's author read none of the mod's code,
programs, scripts or data, and nothing of it is copied; the published formulas the specification names were read in
their publications. No table of colours (LUT), no style and no artist's look: only the mod's default picture.

Image only: the simulation reads none of it (the bench and the smoke unchanged), no draw of the game's random numbers,
nothing on the network. Six named choices, PC 1, Vita 0 (the console has no picture in floating point), each a switch of
the launcher's graphics page, Picture group, read at the first frame of a race; each at 0 gives the picture before it,
and all six at 0 with `~Tone Mapping` 0 give the game's picture to the pixel (checked below). The code: `game/grade.c`
(the laws, on the processor), `sky_post.c` `sky_post_frame` (the inputs, once a frame, and `~Grade Light Colour`'s degree),
`gfx.h` `GfxGradeIn` and `GfxGrade` (what the backend is given), `vk_post.c` (the bloom's pyramid, the glare's streaks,
the facing of the sun) and `vk_tone.c` (the tone curve's table, which holds the curve's change and the colourfulness by
tone).

| Line | Vita | PC | What |
|---|---|---|---|
| `~Grade Curve` | 0 | 1 | the tone curve changes with the scene's light as the mod's: deeper blacks on a clear day, a softer overcast, the night's shadows opened; 1 its shape only (the mean grey kept: `~Auto Exposure` alone sets the brightness), 2 its brightness too (for comparison), 0 none |
| `~Grade Saturation` | 0 | 1 | the colours by tone: by day every tone a little more colourful, at night the dark tones lose their colour while the lamps and the lit signs keep theirs; `~Sky Grading`'s colourfulness (the Hunt effect) shared out by tone instead of over the whole picture |
| `~Grade Sun` | 0 | 1 | facing the sun, the dazzle drawn by the picture, never as a veil: more contrast about the mean grey, a little darker (up to 11 %) and paler (up to 30 %), by the share of the sun's disc seen and its height |
| `~Bloom` | 0 | 1 | the light the eye scatters about the bright points (the sun, its glints, the lamps at night): only the light past twice the game's white by day (once at night), spread to about an eighth of the picture's height, 1.35 % of it an octave; never a uniform veil |
| `~Glare` | 0 | 1 | a star of 14 faint rays about the brightest points only (the sun's disc seen, a glint, a lamp at night) |
| `~Grade Light Colour` | 0 | 1 | with `~Sky Grading`, the light's colour mostly kept, as the mod's automatic white balance keeps it: the sunset stays orange, the shade and the cockpit a little bluer; 0 `~Sky Grading`'s own degree (CIECAM02's, about 0.9 by day: nearly the whole cast taken out) |

### The chain

One pass at the screen's size (the effects' pass of "The sky's effects (port choices)") and the tone curve's table, in
this order: the picture decoded; `~Sky Grading`'s CAT02 on the scenery (its degree `~Grade Light Colour`'s); the air
(`~Sky Haze`); **the bloom and the glare added** (light, before the exposure); the lens's ghosts (`~Lens Flare`); times
the exposure (`~Auto Exposure`); encoded; the table: **the colourfulness by tone** and the Hunt factor, times 2.5, GT7's
curve, **the curve's change R**; then **the facing of the sun**; the dither. The exposure's measure reads the picture
before the bloom, the glare and the facing of the sun: the exposure never chases its own halo. The bloom's pyramid and
the glare's streaks are drawn in the frame's first world pass (the main views'), before the effects' pass; the frame's
later passes (the mirrors) take the table (the curve, the colourfulness) and the facing of the sun, not the bloom nor
the glare.

The mod's grading is driven by its exposure X, the factor its camera needs (0.03 a clear day, larger as the scene
darkens). The port's exposure is the game's law of adaptation, bounded: it does not say how dark the scene is. The
**scene's light index** is read instead from the light the scene is lit by, on the processor (`grade.c` `grade_inputs`):
X = 0.03 (L_day / L_A)^q, L_A the adapting luminance (a fifth of the natural light's illuminance over pi, as `~Sky
Grading` takes it), L_day the clear full day's, q fixed once on the port's sky so that the sun 10 degrees under the
horizon (the end of the civil twilight) gives 0.25, the mod's value at that height: q = 0.1653. The overcast and the
rain raise it through L_A, as they raise the mod's. Its seven weights (A the half-light: the twilight, a dark overcast;
N the night; J the day; V the bright day; S the dark, as N but more gradual; L some light left; T the very bright day
only; each 0 to 1) are linear ramps of X between the specification's points; with them the sun's height h and its ramps
(w_sun = sat(h / 15), w_day = sat((h + 12) / 9), w_twi = sat((h + 9) / 18)), the clouds' cover O (`cloud_shape`), the
rain, the sun's share hidden at the camera and the camera in the car (`race_camera_inside`). The log's line `sky: the
colour grading's index` gives them at the first frame: a clear noon at Brianza_JR X 0.032, the low sun of 17:30 0.045,
the rain 0.085, 22:00 0.259.

### `~Grade Curve`

The mod's whole curve on the grey axis, F(u) for its exposed value u: u x 1.075 to the power 1.025; a branch through the
minimal AgX (its log2 range -12.47393 to 4.026069, its polynomial of degree 6) and the ASC CDL's slope and power; the
value mixed toward that branch by 0.85 x min(v, 1)^0.4; its gain; Uchimura's curve (a toe of power c, a linear section
from m of length l and slope a, an exponential shoulder to P); its gamma. The parameters follow the specification's laws
of the weights, the cover, the shade and the camera, at the mod's defaults (its realism 0.5, its soft look 0.354, its
exposure's raise 0.5, its neutral style; no slider in the port). The port keeps GT7's curve and adds after it only the
mod's **change**: R = F_now o F_ref^-1 on the screen's values, F_ref the curve of the clear full day of reference (X
0.03, the sun high, no cloud, the same camera), so that the clear noon of reference is unchanged. With 1, F_now's input
is scaled so that the 18 % grey stays where it is (the shape: toe, shoulder and gamma, not the brightness); with 2 the
whole change (the overcast half a stop brighter, the night's shadows lifted as the mod lifts them: against `~Auto
Exposure`'s "the night stays a night", for comparison only). R is held on 64 values (at (j / 63)^2) and taken per
channel, baked into the 48^3 table with the rest when it moves by more than 0.002, at most every 0.25 s (`vk_tone.c`
`vk_tone_grade`).

### `~Grade Saturation`

Before the curve, a texel's colourfulness by its brightness g = (10 kappa Y')^3 held to 1 (Y' its value with the green
and blue weights swapped, kappa taking the table's input to the mod's exposed value where the clear day's curve shows
the 18 % grey): the share sat(2 sqrt(threshold) - g) of a factor Sat, with Sat = lerp(Hunt, 1 + 0.3 DXj^2, V) and the
threshold lerp(0.10 + 0.10 J, 1 - 0.6 DXj, V) (DXj = 0.354 V), divided by the same at the clear day of reference (the
mod's global 0.95 - 0.025 x its realism cancels there: a clear noon keeps its colours). The mod's night factor 0.5 is
replaced by `~Sky Grading`'s Hunt factor (CIECAM02's colourfulness F_L^(1/4) against the clear noon's): one effect of
the night, not two; the dark tones take it, the lit ones are freed of it. Without `~Sky Grading`, Hunt is 1.

### `~Grade Sun`

The facing of the sun Fs (0 to 0.5) is read on the graphics card in the adaptation's second texel (`vk_post.c`): half
the share of the sun's disc seen (the lens flare's measure, 32 readings), the sun within the centre picture (faded over
its last tenth), through the clouds at the camera, by its height (nothing under 2 degrees, all from 12), coming in a
third of a second and going in 1.7 s (the pupil's times of `~Auto Exposure`). After the table, on the screen's value: a
contrast about the shown 18 % grey (a power each side of it, of exponent 1 + (k_half - 1) Fs / 0.5, k_half the ratio of
the mod's curve's log slopes at the grey with Fs 0.5 and without: the mod raises its curve's slope a by Fs), the
brightness x (1 - 0.25 Fs^0.67 (1 - 1.25 x 0.25)) shown as that factor to the power of the curve's log slope, and the
colourfulness about the luminance x (1 - 0.75 Fs (1 - 0.65 x 0.25)). No light is added: the mod's dazzle never veils.

### `~Bloom`

From the picture after the air, at half the screen's size, its light exposed: past a threshold T = 3 - max(2 x 0.5,
(1.75 + 0.5 x 0.5)(1 - J)) (2 by day, 1 at night: the mod's law), a soft knee of half T; each pixel's light held to
1,600 times the game's white before the exposure. The sun's disc gives its own light (the scene's sun over the disc's
solid angle: the sky draws it at a picture's value, not as the light it is), held to the same cap. A pyramid of octaves
(Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare", SIGGRAPH 2014: 13 readings down, a 3 x 3
tent up, the levels added) down to a level of 8 rows or more: 6 levels from 640 x 360 at 1,280 x 720, its last texel
about an eighth of the picture's height: the bloom's reach, never the whole screen. Its strength: a sum of octaves of
equal weight falls as 1 / theta^2, the law of the eye's scattered light of CIE 146:2002 (Vos, van den Berg, the
Stiles-Holladay disability glare, age-adjusted: L_veil / E = 10 (1 + (A / 70)^4) / theta^2, theta in degrees, A 25
years), which gives each octave of angle 2 pi k (pi / 180)^2 ln 2 = 1.348 % of the light, k = 10 (1 + (25 / 70)^4);
times the mod's day and night factor (3 + 7 sqrt(w_twi)) / 10 (0.3 at night). Added before the exposure (the pyramid's
light back to the scene's), keeping the pixel's colour where the bloom outweighs it (the more saturated the pixel, the
more its hue kept: the bloom brightens, it does not whiten). With `~Bloom` the lens's glare about the sun of `~Lens
Flare` is left out (`sky.c` gives its A 0: never counted twice); the ghosts stay the lens's.

### `~Glare`

The streaks of Kawase ("Frame Buffer Postprocessing Effects in DOUBLE-S.T.E.A.L (Wreckless)", GDC 2003) about the light
past four times the bloom's threshold only (the first level's alpha): 7 lines through the source (14 rays: the mod's 7
branches, a 7-blade stop's diffraction or the lashes': Spencer, Shirley, Zimmerman, Greenberg, "Physically-Based Glare
Effects for Digital Images", SIGGRAPH 1995), at pi / 2 + i pi / 7, at a quarter of the screen's size, each group of 4
lines in 4 passes of 7 readings (1, 4, 16, 64 texels apart, weighed a^(b |s|), a = exp(-1 / L)), L the mod's star
lengths 0.084 (the first three passes) and 0.138 (the last) of the picture's width. Its strength: the mod's star
luminance 0.15 x its share 0.625 times the bloom's whole light (its 6 levels, each of the bloom's share): about 0.76 %
of that light by day, in the colour of the bloom's light about the pixel. No Airy disc, no star of the driver's own (the
mod has them off); a hidden sun gives none (only the picture's pixels make stars).

### `~Grade Light Colour`

The mod's automatic white balance is partial: it takes out at most an eighth of the light's colour, its degree D = 0.75
x 0.5 x w_sun x 0.325 x w_day x (1 - the rain) (at most 0.1219), none at night or in the full rain, less as the sun is
low; the sun's colour counts in the scene's white only from 5 degrees up (whole from 20: the low sun's red is the light,
not a cast to take out; under it the sun's light counts as a grey of its luminance); an overcast sky's white is warmed
(the white aimed at x (1 + w, 1, 1 - w), w = 0.2 sat(O w_twi)). The port keeps one balance, `~Sky Grading`'s CAT02: this
law gives it its degree in place of CIECAM02's D and the mesopic share, its scene's white and its white aimed at
(`grade.c` `grade_light`, `sky.c`). The log's line `sky: ~Grade Light Colour` gives D and CAT02's gains: 0.1219 at a
clear noon (gains 1.006, 0.998, 0.983), 0.066 at 17:30 (the sun at 8 degrees), 0.061 in the rain (0.5), 0 at night.
Without it `~Sky Grading` takes nearly the whole cast out (D about 0.9 by day): the sunset greyer, the cockpit neutral.

### The uncertainties decided

The specification marks what it could not know (its §16); each that this work touched, the choice and why:
- **The curve's absolute domain** (where the scene's mean grey falls on the mod's curve): R compares the mod's curve
  with itself, so its scale cancels; the port's grey is placed where the clear day's curve shows the screen's 18 % grey
  (0.4614), the point both curves show alike (`grade.c` `grey_u`).
- **Uchimura's pedestal** b is left out: R keeps black black, as GT7 does.
- **The tables' interpolation**: linear between the points (the weights' ramps), the rule of the mod's own fallback.
- **The order of the AgX matrices' operands**: without effect here: R is taken on the grey axis, which those matrices
  leave grey.
- **The curve made monotone** (its running maximum on its table of 256 points from 2^-14 to 2^4) for its inverse.
- **The scene's index q and the dark cockpit**: q fixed on the port's sky (0.1653, above); no term for the cockpit: the
  index is the scene's light (the weather and the hour), not what the camera frames; the mod's curve already differs in
  the car (its toe's power raised by at most 0.4 there, 0.8 outside) and `~Auto Exposure` sets the brightness. The
  cockpit's captures (noon, rain, 17:30) show no lifted black.
- **The brightness's power in the colourfulness by tone** (squared on one of the mod's two paths, cubed on the other):
  cubed, the path whose computation the specification describes; the colourfulness taken about the luminance in linear
  light (the table's space), which keeps each texel's luminance exact.
- **The facing of the sun's contrast** (an equivalent slope for the mod's + Fs on its curve's slope): k_half, the ratio
  of the curve's log slopes at the grey, computed on the reimplemented curve whenever its inputs move; its times (the
  mod's not found): the pupil's of `~Auto Exposure`, the same adaptation.
- **The bloom's strength and its cap**: from CIE 146 for its reference age (25 years), the night's 0.3 from the mod's
  own law (its luminance 9 against 30); the cap of 1,600 times the game's white, the mod's 16 units of a buffer whose
  white is 0.01.
- **The glare's unit and strength**: the threshold in the exposed picture (1 the white), four times the bloom's (the
  specification asks for a higher one: two stops above, only the points far past the white: the sun's disc, glints,
  lamps; the bright sky of a day, about 1 to 3, makes none); the lengths as shares of the picture's width; the star's
  luminance read as a share of the glare's light (taken as 0.094 of the light itself, the sun's star crossed half the
  picture).
- **The open sky about the camera** (the mod's 16 probes, 0 in a tunnel) is not measured by the port: taken as 1.
- **The mesopic share** of `~Sky Grading` is not kept with `~Grade Light Colour`: its degree is 0 at night already.
- **The sun's colour in the white**: taken out about its luminance (a grey of the same light), in the game's values as
  the game adds its lights.
- **The costs** (estimated in the specification): measured, in the PC manual's "The sky's effects: costs".


**Checks** (pictures and measures outside the repository, `captures/grading/` with a page of the pictures side by side,
`before/` main `e27be476`, `after/` this work, the same steps in both; at 1,280 x 720, the user's scene at 1,280 x 536):
the clear noon of broken cumulus and a cloudless noon in the cockpit, the overcast looking up, the rain in the cockpit,
the low sun of 17:30 through broken cumulus and in a clear sky, the night at 22:00, the user's scene (the Panoz GTP_11
at Brianza_HistA, 17:30, the swingman camera, the low sun ahead), noon facing the sun; `~Grade Light Colour` 0 and 1.
The six at 0 against main: the cockpit's cloudless noon 0.02 % of the pixels by one step (main against itself the same),
the noon of broken cumulus 0.42 % by one step (the table's bake falls a frame apart); with `~Tone Mapping` 0 too, the
same picture to the pixel (the game's). `~Grade Curve` 1 alone at the cloudless noon (X 0.0314, the cover 0) against
none: a mean difference of 0.18 step of 255, at most 2 (R the identity on the clear day, as it should be); at the noon
of broken cumulus (the cover 0.55) 2.4, at most 15: the cover's laws. No veil came back: the darkest tones (the
luminance's first percentile, 8-bit) stay where they were (within 0.2 step) or go down (the user's scene 0.7 to 0.1 and
0.8, its contrast 4,607:1 to 45,226 and 4,147; the low sun 0.9 to 1.0, the overcast 2.8 to 3.0, the cockpit's noons, the
rain and the night 0); the night's median 1.1 to 4.1 (its shadows opened, still a night), the rain's 18.9 to 25.0; the
colourfulness (the mean of max - min of R, G, B) of the overcast 5.3 to 11.4, the rain 3.1 to 7.3, the night 3.9 to 7.9,
the low sun 9.2 to 11.9. Facing the sun at noon (58 to 75 % of the picture a sky past the white): main's glare over the
sun hidden by a canopy is gone; the bloom lifts the dark parts near so much sky (their fifth percentile 2 to 24 steps
within 6 to 12 % of the picture's height from it, 0 to 12 farther): the eye's veiling glare of that light, bounded by
the pyramid; the sky itself stays white, past the screen's white, which neither `~Grade Sun` (at most 11 % darker at the
grey) nor `~Grade Curve` brings back. `~Grade Light Colour` 1 against 0: the shade keeps the sky's blue and the sunlit
faces the sun's orange (with 0 the blue is taken out: the shade turns warm); the colourfulness of the low sun 9.5 to
11.9, of the rain 4.6 to 7.3. The cost on the graphics card: the PC manual's "The sky's effects: costs" (67.7): 0.08 ms
at 1,280 x 720 on an RTX 4090, the bloom 0.05 and the glare 0.02 of it.

## Puddles, reflections, lamps in the rain and splashes (the port's own)

24 November 2026. **This is not a feature of the game** (it has no wet look, `spec_meteo.md` §4.2, §4.4; its spray is
the TDF's quads, §4.3). The user's wish: puddles and true reflections on the wet track, the headlights lighting the rain
and mirrored by the road, splashes and sprays more real than the game's. All of it on the PC (the Vita has none: its
backend makes no such program), each a named choice, at 0 the game's.

**Reflections** (`~Wet Reflections`; `track_wet.c` `track_scene_copy`, `track_sun.c` `sun_view_params`; `gfx.h` `gfx_screen_depth_copy`;
`platforms/pc/src/vulkan/vk_frame_copies.c` `vkg_screen_depth_copy`, `vk_prog_glsl.c` `ssr_trace`, `ssr_far`). After the main view
(before the drops on the screen and the 2D; in the car's views and, since 28 November 2026, at the monitor), while the
ground is wet or it rains, the screen's picture and depth are copied (the picture resolved from its 8 samples, the
depth resolved by sample 0) with the view's camera. The next frame's main view reads them: a wet surface facing up
mirrors what its reflected ray meets in that picture (the ray marched through the last frame's depth, 28 steps growing
from 8 cm, 5 more to refine the hit; faded at the picture's edges), the sky of the picture where the ray leaves the
scene on the screen, beyond the picture what it shows nearest in the ray's azimuth, the horizon's light (the fog's
colour) only where nothing of that is in the picture: the cars, the scenery, the sky and the lamps' flares of the last
frame (16.7 ms at 60 frames a second: the camera's move is taken out by the reprojection, the cars' own move is not). A
rough wet asphalt mirrors less than a puddle; a coloured surface (grass) less than a grey one; a road the track's TDF
names mirrors as asphalt whatever its colour ("White puddles at the walls' feet, no reflection at the monitor, the roads
of a mod (28 November 2026)" below). Since 4 December 2026 what that picture does not hold (past its edges, behind a
car, the cockpit or a wall) is looked for in a view of the wet ground's own, drawn before the main view (`~Wet Mirror
View`): "Reflections past the picture: the wet ground's own view (4 December 2026)" below.

**Puddles** (`~Puddles`; `sky_weather.c` `sky_puddle_params`, `sky_puddle_at`; the programs' `wt_at`): since the evening of
24 November 2026 the standing water of `~Standing Water`'s map, where the track's relief holds it (the same water the
physics finds), its rim only roughened by a fixed noise, over a pond's cells only and never higher than its water:
"Standing water, puddles and aquaplaning (port choices)". (It was a fixed pattern of value noise cut at a threshold the
track's wetness lowered, the same on any ground.) In a puddle
the surface is flat water (the world's up), darker, a mirror, the sun's glint sharper, the rain's rings livelier; on
the paved surfaces only (asphalt, concrete), never on grass. The same function on the processor (`sky_puddle_at`) gives
the same water at the same place for any reader that wants it (it reads the map, writes nothing).

**The lamps** (`lights.c` `lights_lamps`): of the cars whose headlights are shown (the game's rule, `spec_phares`), the
nearest to the camera first, eight lamps: each car's projector (its place, direction and opening, spec_phares 6.2) as a
headlamp, and a tail lamp (the projector's place mirrored to the rear across the car's origin). On the wet ground
(`~Wet Reflections`) each glints toward the eye, stretched as on a wet road (a broad lobe on asphalt, a sharp one in a
puddle), in its cone (a tail lamp: its half space), falling off with the distance.

**The headlights in the rain** (`~Headlights In Rain`; `sky_weather.c` `sky_rain_draw`, the rain's program): the rain's
streaks lit by the lamps in their cones (a headlamp's colour its car's with `~Beam Light`, the mod's tint with
`~Beam Colour From The Mod`, else the warm white; the tail lamps red), and the rain's mist glowing in each headlamp's
beam (its core, 10 to 25 degrees about its axis) over each of the four cylinders' slab (the beams seen in the rain),
its strength the rain's. With `~Beam Light` since 30 November 2026 the lamps light the drops as they light the road
(their photometry, profile and exposure, the drops' phase function, a streak's share of the drop's time): "Headlight
beams as light (port choice)", the rain in the lamps' light.

**Splashes and spray** (`~Rain Splashes`, `~Rain Splash Veil`, `~Rain Splash Pixels`, `~Rain Splash Budget`, `~Rain
Splash Workers`; `splash.c` `splash_draw`, `splash_car` through `sky_weather.c` `sky_spray_car`; the sky's program kinds 5 and 7):
while it rains, each drop's impact as the rain's physics and the ground make it, drawn by itself while it is wide
enough on the screen and together with the others beyond, to the end of the view: "The rain's splashes: the impacts, the
distance and the veil (port choices)" below. On a wet track, the drops each wheel throws where it is, by the water
under it then, carried by the car's wake (`~Spray Drops`, since 26 November 2026: "The cars' spray: drops thrown by the
wheels (port choice)" below); with `~Spray Drops` 0 the first spray: behind each car faster than 8 m/s (the 24
nearest) a plume of 14 soft puffs along its way (its place less its velocity times 0.05 to 1.1 s; the velocity from its
places on the sky's clock), wider and thinner the older, denser with the speed and the wetness, lit by the scene. The
game's spray (the TDF's, `particles_spray`) is left as it is: its emission shares the effects' sequences with the
simulation.

**The port's choices** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Wet Reflections` | 0 | 1 | the wet ground mirrors the last frame's picture, the lamps glint on it (needs `~Wet Track Look`); 0: the horizon's light only |
| `~Wet Mirror View` | 0 | 1 | with `~Wet Reflections`, what the last picture does not hold is mirrored from a view of the wet ground's own (the main camera mirrored in the ground's plane, half the screen's size; hidden in the launcher, a part of Wet reflections); 0 the last picture alone |
| `~Puddles` | 0 | 1 | the standing water of `~Standing Water`'s map drawn ("Standing water, puddles and aquaplaning (port choices)"); 0 none |
| `~Headlights In Rain` | 0 | 1 | the lamps light the rain's streaks and mist; 0 the scene's light only |
| `~Rain Splashes` | 0 | 1 | the rain's splashes on the ground (below) and the port's spray behind the cars; 0 none |
| `~Rain Splash Veil` | 0 | 1 | the splashes too small or too far to be drawn by themselves, as a veil and glints over the wet ground of the main view; 0 none |
| `~Rain Splash Pixels` | 0 | 3 | the least width on the screen (pixels) of a splash's crown drawn by itself |
| `~Rain Splash Budget` | 0 | 4000 | the most splashes drawn by themselves in a frame; past it the least drop drawn grows with the distance |
| `~Rain Splash Workers` | 0 | -1 | the threads that build the splashes beside the drawing thread (-1: the cores but one, twelve at most) |
| `~Spray Drops` | 0 | 12000 | the cars' spray as drops thrown by the wheels (below, "The cars' spray: drops thrown by the wheels (port choice)"), the most parcels of drops in the air; 0 the first plume |
| `~Mod Shader Shadows` | 0 | 1 | a mod's own HLSL shader reads the sun's cascades and the clouds' map (below); 0 as written |
| `~Rain Car Shelter` | 0 | 48 | no rain on what a car's own body covers (below), the cars' first cover map's reach about the eye (m; two rings at 4 and 16 times it); 0 the wet look's first rule |

**Shadows on a mod's own shaders** (`~Mod Shader Shadows`; `platforms/pc/src/vulkan/vk_hlsl.c` `sun_text`, `sun_globals`, `sun_wrap`,
`vk_frame_shadows.c` `vk_sun_rows`). A mod's own HLSL shaders (RallyWorld's `Shared/RW`: bump and specular maps, Fresnel cube
maps, the light flares) read the game's light from their pixel registers c0 to c3 (spec_shaders 13.2: c1 the sun's
diffuse, c3 its specular); a material naming one of them was drawn without the port's shadows. The
PC's backend wraps such a pixel shader once more (the text the mod gives, untouched): the globals bound to c1 and c3
become statics, and an entry around the mod's finds its pixel's point in the view from its depth (the view's projection
inverted, `GfxSunShadow.iproj`, and the draw's viewport), reads the share of the sun there as the port's programs do (the
cascades, 8 blockers and 12 compared readings, and the clouds' map), sets c1 and c3 to the sun's light times that share,
and calls the mod's entry: its own lighting, with the sun's part shaded. The rows are the port's own pixel registers
(from c34, placed past the mod's); the maps are read through the bindless table, the mod's descriptor set 1.

**The light of the day in a mod's c1** (30 November 2026, the user's report: "the cars' reflection when the weather is
bad or dark is not really there any more", the Shift Street's 360 Modena; `vk_hlsl.c` `day_uses`, `sun_wrap`; `sky.c`
`sky_day_scale`; `GfxSunShadow.cl` z). The wrapper set c1 to the sun's light times its share at the pixel, but the mods
read c1 two ways: as the sun's light on the surface (times N.L, beside the ambient c0) and as their measure of the day
(the game gives c1 the hour's sun colour, which no weather of the game dims, `spec_meteo` §3.1): SSTR's and SRW's Fresnel
car paints light their environment map's reflection by it (`cubeDiffuse = diffuseColor + ...`), ANT's, SRW's and SGT's
car paints scale their reflection and their highlights by one `day` made from it, its tracks' windows and lamps glow
as it falls. Under a deck that hides the sun (the share 0) those reflections were gone, and in a building's shade too.
Now, in the mod's text as the wrapper edits it:
- **a use of c1 is the sun's** when its product holds a dot product with the light (the light's register c2, a name
  holding "light", or a value made from them) or a value made from one, or when its sum holds the ambient c0: it keeps
  the share; **any other use is the day's**, read as `rfv_day_c1`: c1 times `sky_day_scale`, without the share. The day
  is the sky's light: the scene's ambient against the clear sky's at that hour (at most 1; 1 under a clear sky and
  without `~Sky Scene Light`, the game's c1), the sun's colour brought back where it holds the clouds (no clouds' map).
  An overcast sky is as bright as a clear one away from the sun or brighter (the CIE's standard overcast sky: its zenith
  9 / (7 pi) of its horizontal illuminance, 300 + 21,000 sin h lux by Krochmann and Seidl: 8,400 cd/m2 at a 75 degree
  sun, against 2,000 to 8,000 for a clear blue sky), so that an environment map's reflection keeps its light there; the
  rain's darker light dims it with the ambient;
- **a highlight the day scales** (a value of the sun's shape, made from a dot product with the light but from none of
  c0, c1, c3, that meets a value of the day in a product: ANT's `specular * day`, its `(cube + specular2) * fresnel`)
  takes the share itself (its plain assignments times `rfv_sunv`): the reflection keeps the day's light, the sun's
  highlights stay in the shadow;
- a shader that writes c1 keeps one c1 (as before); c3 (the sun's specular) keeps the share everywhere.
The shaders' line in `shaders.txt` says it ("c1 read 1 times as the sun's light, 3 as the day's, 2 highlights given the
share"): over the Shift Street series' 468 mod shaders, every one compiled; ANT's, SRW's and SGT's car paints 3 or 4
uses of the day and 2 highlights, SSTR's Fresnel cube maps 1 use of the day, its lights and windows only the day's.
SSTR's own car paint (`SSTR_GENERIC01_T0S0CUBE`, the 360 Modena's and the Enzo's body) reads c1 for the sun alone and
lights its reflection by the ambient (`dayTime = saturate(ambientColor.b * 2)`): unchanged, its reflection there
already (the ambient's blue 0.435 under Mills' rain at 13:00: 0.87 of its full light); seen on a start straight into
the race (not after a change of series, whose missing shaders were the other cause: "Change of series (port choice)"),
in the clear, the overcast, the rain and at dusk, its picture the same before and after. Checked (pictures outside the
repository, `captures/weather_look/`): the McLaren MP4/4 (SRW's `L2FresnelNOBump`, ANT's body) on Mills' grid in the
rain at 13:00, the body's luminance (a box about it) mean 27.5, standard deviation 14.4, 95th percentile 50.9 before,
33.2, 22.3 and 75.6 after (the sky and the stands in its paint again), clear 93.0, 67.2 and 255.

**A closed car's cabin** (the user's wish, 24 November 2026: no rain inside a closed car, its drops on its glass, an
open car's on the screen; `sky_weather.c` `sky_cabin`, `race_draw.c` `race_draw_execute`; a closed car by the pit crew's rule, a
body part above a front tyre, `spin_car_kind`): in the cockpit view of a closed car the rain's nearest cylinder (2 m,
which crosses the cabin) is left out, and the drops on the screen are drawn only where the picture shows the scene
beyond 2 m (the quad at that depth tested against the view's): the outside seen through the windscreen and the windows,
never the cabin's inside; an open car's drops stay on the whole screen (the visor). The drops follow the speed as
before; they are not laid on the glass meshes themselves (no file names a cockpit's part as glass) and the wipers do not
clear them.

**The rain under a car's own body** (`~Rain Car Shelter`; the user's report of 26 November 2026: the rain's rings inside
the closed cockpit of the Panoz Esperante GT2; `track_wet.c` `track_car_cover`, `track_sun.c` `sun_view_params`; `race_capture.c`
`shadow_maps_exec`; `spin_draw.c` `spin_caster_pass` 2, `part_hidden`; `shaders.c` `shader_car_draw`; `gfx.h`
`gfx_car_cover_*`, `GfxMatParams.car`, `GfxSunShadow.cover`; `platforms/pc/src/vulkan/vk_frame_shadows.c` `vkg_car_cover_*`,
`vk_prog_glsl.c` `car_open`, `sun_wet`). The cause: the wet look took every lit surface facing up near the eye, and its
shelter (`~Rain Shelter`) knows only the track's roofs: a closed car's dashboard, seats and floor were wet and ringed
under its roof and glass, seen from its cockpit or through its windows. The rule, one for every car and drawn from its
own meshes: the rain falls from above, and a car's surface under another surface of the cars does not take it.
- **The cars' cover map**: once a frame before the main view, while the track is wet or it rains (and the wet look, the
  rain's streaks or the splashes' veil are on), an orthographic depth map seen from straight above about the main
  view's eye: 48 m each way (the choice's value), 3.125 cm a texel (3,072 × 3,072), from 48 m above the eye to as much
  below it, its centre held to whole texels (the covers' edges do not crawl as the eye moves). It is drawn as a sun
  cascade is (the depth programs, every face, the depth clamp) but without a bias, with every part each car of the main
  view draws there at that view's level of detail: its opaque parts, its blended ones too (the glass covers the
  dashboard) cut by their base map's alpha at 10/255 (a lamp's glow switched off, the clear part of a picture, covers
  nothing; the panes' least alpha in the installed cars is 0.07), and a car seen from its cockpit with its outside
  body as well (its roof and its windscreen cover the cockpit whatever the cockpit's own meshes hold). Each texel holds
  the highest car surface over it.
- **A car's surface** facing up is under cover where that highest surface lies more than 1 cm above it (plus what its
  own slope rises over 0.71 texel: its own surface, met where the texel was drawn), wholly 3 cm higher: there it takes
  neither the wet look's wetness (darker, the reflections, the lamps' glints) nor the rings. A car's surfaces take the
  rain's wetness only, never the ground's standing water (the puddles and the water in the road's texture under a car
  were drawn on it, its roof and its cabin included).
- **The rain's impacts** stop under a car on every surface: no rings on the road under a car's overhang (the ground keeps
  its wetness: it was wet before the car came); the rain's streaks and the splashes' veil take none at a point under a
  car's surface 5 cm or more above it (`SKY_SHELTER`: inside a cabin, under the body).
- **What stays**: an open cockpit keeps the rain that falls into it (its seat, its floor, the driver's shoulders where
  nothing is above them; under the bodywork, the wheel, the helmet, none); the roof, the bonnet and the wings take the
  rain; a closed car's cabin is dry from its cockpit, from the TV cockpit and through its windows, at any distance
  within the rings (below; until 27 November 2026 beyond 48 m from the eye a car's inside kept the wet look's first
  rule: darker and glossy through its windows). The game draws no rain on the cars
  (`spec_meteo.md` §4.2, §4.4): at 0 the wet look is its first version exactly (no map, the programs read none). The
  Vita has none.
- **The rings: every car in sight** (27 November 2026; `track_wet.c` `track_car_cover`, `track_car_cover_seen`; `vk_prog.c`
  `car_open`): two more maps about the eye, each four times the reach and the texel of the one before, the same 3,072
  texels a side: 48 m at 3.125 cm, 192 m at 12.5 cm, 768 m at 50 cm. A ring holds every car of the main view that is
  not wholly in the map before it: each car is drawn into one map, two for a car across an edge; a point reads the first map whose box holds it (its square, and from its
  top down to its floor), and the slope's margin is that map's texel. The texel grows with the distance as a car's size
  on the screen shrinks: at a ring's outer edge a texel is seen as the first map's at 48 m (about 1.5 pixels of a 1,440
  pixel picture under the game's 34 degrees: 3 cm at 48 m, 12.5 cm at 192 m, 50 cm at 768 m), at its inner edge four
  times that (a band of a few pixels along a higher surface's edge, the bonnet against the windscreen's foot, taken as
  covered: the slope's margin keeps the windscreen itself wet). Why 768 m and no further: a car's side window (about
  0.4 m) is under one pixel beyond about 900 m in that picture, and the scene's fog in the rain hides it well before;
  a ring without a car is not read (its map cleared). The maps cost the GPU's memory (36 MiB each, 108 in all) and one
  depth pass each while it rains or the track is wet (a ring's pass draws only its own cars, at the view's level of
  detail: the far cars' lowest). Measured (PC, Release, RTX 4090, 1,280 x 720, 8 samples; RallyWorld's EvoX at
  Brianza_JR at 22:00 in a monsoon, 11 AI cars, the cockpit view, the field leaving the grid and going ahead, blocks of
  5 s): the cover's pass on the processor 0.04 ms a frame before (no car of the view within 48 m) and 0.24 to 0.34 ms
  after (13.5 to 19 car draws a frame into the ring of 768 m); the GPU's time a frame 3.05, 2.83, 2.95, 2.83, 2.36,
  2.04, 1.87 ms before and 3.14, 2.88, 3.01, 2.90, 2.42, 2.11, 1.95 after (0.06 to 0.08 ms more), 3 to 10 % fewer
  frames a second in those blocks (the driver held the window to about 31 frames a second in some blocks of both runs,
  its clocks down: left aside). Checked (pictures outside the repository, `captures/lamps/t4_far_cars/`): the grid in
  the rain by day seen from behind the pole, and through a lens of 8 degrees (`FovBelow34`, `Vertical FOV Angle` 8)
  toward the cars 25 to 90 m back: at the choice's 48 m the far cars' windows are a few pixels and the change hardly
  shows; with a first reach of 8 m (rings of 32 and 128 m) the 599 GT500's cabin, 25 m away, is wet through its rear
  window before and dry after. The `prof` line gives the cars drawn into each map. The Vulkan validation layer
  (`--Validation 1`): 0 errors, 0 warnings at night dry, in a monsoon, and in a monsoon with three views.
- **The other rain effects there**: the drops on the screen (a closed car's cockpit: only through the glass, above) and
  the rain's nearest cylinder left out of a closed car's cockpit are unchanged; the splashes drawn one by one fall on
  the ground only (a car's floor hides those under it).
- **The beams' light on a car** (`~Beam Light`; 26 November 2026, `vk_prog_glsl.c` `proj_light_fragment_glsl`, `spin_car.c`
  `spin_project`, `gfx.h` `GfxProjParams.car`): the beam as a light darkens a wet surface and adds the water's
  reflection of the two lamps; on a car's surface it took the ground's rule (the rain's wetness and the ground's water
  under it, its puddles and the water in the road's texture, under no cover): a car's inside under its roof was lit as a
  wet road, and its body as a puddle where one lay under it. It now takes the car's rule of the wet look: the rain's
  wetness only where the cars' cover map leaves the surface open, never the ground's water. Pictures outside the
  repository, `captures/cameras_costs/task3_cover/`: the Panoz GT2 field at night in a monsoon 14 s after the start
  (`steps=1`, `wseed=`, `~Beam Colour From The Mod` 0 in both so that only this differs), the cars ahead lit by the
  beams lose the puddle's gloss the ground under them gave their decks and bumpers (2,481 pixels at most in a frame
  of 1,280 x 720 from the cockpit, 25,701 in 12 frames); the track, the rain and everything else the same to the bit.
- **Only the cars the main view can show** (26 November 2026, `track_wet.c` `track_car_cover_view`,
  `track_car_cover_seen`, `race_draw.c` `main_views`, `spin_car.c` `spin_draw_car`): only the main view reads the map (the rear
  view, the reflections' mappers and the other passes read none), and only at the points it shows (a pixel's point
  reads the texel it lies in). A car (its bounding sphere, the one that culls it in the main view, grown by one texel's
  diagonal) is left out of the map when neither it nor anything under it lies in sight of the main view's pictures
  (one, or three with `SubViews`; their volumes as their `track_draw` makes them, from the lens and range already set
  for it): the capsule from its sphere down without end (a point under a car, however low, is under its cover)
  against each side of each picture's volume, the vertical line through it meeting the volume within the bounds the
  sides leave (`track_car_cover_seen`). The player's own car is always drawn into it; an opponent with panels lying
  away from it (`~Soft Pieces`) too. The "prof sun shadows" line gives the cars tested and left out a frame. The same
  picture to the bit (the 3D view read back frame by frame, `rec=`, `steps=1`, `wseed=`, the Panoz GT2 field in a
  monsoon at 13:00, 30 frames of the grid's launch from the cockpit and 30 from the TV cockpit, `~Beam Light` and
  `~Beam Colour From The Mod` 0 in both runs: 0 pixels differ from main's). The
  same again from the pole car's TV cockpit, the field behind it out of sight (6 of the 10 cars
  left out). The cost (the same machine, 1,280 x 720, the grid paused in a monsoon at 13:00, the Panoz GT2 field of 10,
  three 10-second lines of two runs each): from the pole car's TV cockpit, 6 of the 10 cars left out a frame, the map's
  draws 0.349 to 0.364 ms of the processor a frame before, 0.153 to 0.157 ms after (280 to 293 frames a second before,
  290 to 300 after); from the TV cockpit and the cockpit of the player's car in its slot, the 8 cars within the map's
  reach all in sight or over something in sight, none left out: 0.249 to 0.288 ms before, 0.224 to 0.243 ms after (the
  cars' parts drawn by the depth program alone, "Dynamic sun shadows, cloud shadows and raindrops (the port's own)").
- **Cost** (PC, RTX 4090, 1,720 x 720, 8 samples, Brianza_JR in a monsoon at 13:00, the Panoz GT2 and its field of
  10, the `prof` lines of two runs each, main against this change): the map's draws 0.22 ms of the processor a frame at
  the grid (every car within its reach), 0.07 to 0.09 ms once the field spreads, nothing in the dry (not drawn); the
  frame's recording 1.52 ms before, 1.69 to 1.72 ms after (the cockpit, the field spread); the GPU's time within the
  runs' spread (1.96 ms before, 1.92 and 2.18 ms after); 427 frames a second before, 397 to 409 after; dry, 636 and
  624. Memory: 36 MiB of GPU memory. The showroom's path is unchanged (its car is drawn by `spin_draw`, no map: the
  menus at 1,065 to 2,623 frames a second before, 1,990 after when the desktop did not hold the window to 38.6).
- **Checks** (pictures kept outside the repository, `captures/cockpit_rain_showroom/`, the program's own capture of its
  frame, 1,720 x 720, a monsoon at 13:00 on Brianza_JR, before: main 485c14f): the Panoz GT2's cabin seen from
  inside (`viewat=0.0,1.05,0.35,-0.45,0.3,-0.15`): the rings on its floor and dashboard before, none after
  (`gt2_inside_compare.png`); the cockpit and the TV cockpit of the Panoz GT2, a RallyWorld Mazda 2 (a closed saloon),
  the F1 2000 (an open car: its bodywork, its cockpit's rim and the nose keep their rain) and the NSCRS (`*_compare.png`;
  the four cars' TV cockpit cameras sit on the roof or the bonnet, which keep the rain); a build that tinted the cars'
  surfaces by the cover over them (red: covered; `cover_map_debug/`): the dashboards, the seats and the floors red, the
  roofs and the bonnets not, a lamp's glow switched off covering nothing once its alpha cut the map. The Release
  build's validation layer (`--Validation 1`, the GT2's cockpit and a Mazda 2's chase view in a monsoon): 0 errors, 0
  warnings. The PC smoke at 0 and 2 workers: `sim` lines identical to each other and to `main`'s; the harness 32/32.

**The HUD over the drops** (the user's report, 24 November 2026: the HUD hidden or cut by the cockpit with the drops on
the screen): the drops' pass (`sky_drops_draw`) left the depth test on for what followed; the 2D drawn after it (the
HUD, the messages, the cockpit's gauges, the virtual mirrors) was tested against the 3D's depth and hidden behind the
cockpit. It now restores the 2D's state (`glview_end_scene`): the 3D, the drops (which read and bend the 3D picture
only), then all the 2D over them.

**Determinism.** Drawing only: the copies, the reflections, the puddles, the lamps, the splashes and the spray read the
weather, the water's map, the cars' places and the game's time, write nothing, and draw from no sequence of the game's
(hashes of place and time; the splashes their own named sequence, `splash.c` `splash_rng`).

**Cost** (PC, RTX 4090, 3,440 x 1,440, 8 samples, Brianza_JR in a monsoon at 13:00, the cockpit at the grid as the
field leaves; the GPU's time as above): 2.85 ms a frame with every choice; 2.57 ms without the reflections and the
puddles (about +0.28 ms: the march of the wet pixels and the copies); 2.80 ms without the splashes and the spray (about
+0.05 ms); 2.62 ms with none of the four (+0.23 ms; the measures move by 0.05 ms). The processor: the copies 0.033 ms a
frame (recorded, not waited for), the splashes and the spray 0.031 ms a frame (about 400 quads), the lamps and the
puddles' parameters a few microseconds. Memory: the depth's copy (4 bytes a pixel: 20 MiB at this size), the picture's
copy (20 MiB, the drops' own). The mods' shaders: CrimsonRoad 1.85 against 1.78 ms a frame (within the noise: its
surfaces are drawn by the port's programs, below); Brianza drawn entirely through the mods' path (`coreasmod`), the
wrapper's cascades read on every surface.

**Checks** (pictures kept outside the repository, under `captures/sky3/`, 3,440 x 1,440, the program's own capture of its frame):
- the wet day (`30_*`, a monsoon at 13:00, three moments as the field leaves: the red wall, the grandstands and the sky
  mirrored on the road, the puddles darker and sharper, the cars' spray; before: the main build);
- the night (`40_*`, `42_*`, `43_*`: Panoz cars at 22:00, the player's headlights switched on at 11 s, in the rain and
  in a monsoon: the beams on the wet road and in the rain, the sky's flashes held to the night's exposure; before: the
  main build);
- the mods' shaders (`51_*`: Brianza drawn through the mods' path, `coreasmod`: the cascades' shadows on every
  surface, none with `~Mod Shader Shadows` 0; a run whose wrapper coloured each pixel by its share of the sun showed
  the shadowed faces where the port's programs have theirs, the rear view without, as the port's); RallyWorld's
  CrimsonRoad (`50_*`): its surfaces are drawn by the port's programs (its GMTs name the core shaders: only its light
  flares are the mod's), shadowed before as after;
- the HUD over the drops (`60_*`, `61_*`: before, cut by the cockpit; after, whole);
- the cabins in a monsoon (`70_*` NSC and `71_*` Panoz, closed: the drops only through the glass, no streak inside;
  before, the streaks and the drops over the dashboard and the pillars; `72_*` F1 2000 and `60_*` rTrainer, open: the
  drops on the whole screen);
- the Debug build's validation layer: 0 errors, 0 warnings (Brianza_JR in a monsoon by day and at night with the
  lamps, the reflections' copies at 8 samples; RallyWorld's CrimsonRoad, one sample: the depth's copy by a copy); with
  the test word `coreasmod` (the core shaders through the mods' path) 5 errors, the same with `~Mod Shader Shadows` 0:
  a core shader's register array over another register and a varying its vertex shader does not write, not the
  wrapper's.

**What remains.**
- The reflections read the last frame: a car's own move (not the camera's) shows a frame late in its reflection; what
  is off the screen is not mirrored (what the last picture shows nearest in the ray's azimuth takes its place, the
  horizon's light where nothing of it is in the picture).
- The splashes' heights: since 25 November 2026 each 0.5 m cell's own ground and slope (below); a splash no longer
  floats on a kerb's edge.
- The Vita: none of it.

### White puddles at the walls' feet, no reflection at the monitor, the roads of a mod (28 November 2026)

The user's picture of 28 November 2026 (a mod's expressway, "C1 Outer/Inner Circular Route", in the rain, the monitor's
whole picture through its swingman camera): white streaks in saw teeth at the foot of the barriers on both sides of the
road, and no reflection on the wet road, there and, he says, anywhere on that track. Four causes, each seen in a debug
colouring of the wet look (a local build, not kept: the puddle's share in red, the march's hit in green, the fallback in
blue) and in the pictures of the monitor and of the car before and after (kept outside the repository,
`captures/puddles_reflections/`):
- **The monitor took no copy.** The copies of the main view for the next frame's reflections were taken in the car's
  views only (`race.c`, in the block of the drops on the screen); the monitor's picture (a session watched, the
  monitor's replays) is a main view too, and its wet ground read no copy (`GfxSunShadow.refl` 0): every wet pixel
  mirrored the horizon's light, the same flat colour everywhere (no pylon, no cable, no sky in the road), and where the
  water is a mirror (a puddle at a grazing angle, Fresnel near 1) that light at its full strength. Now the monitor's
  view takes them as the car's views do (`race_draw_execute`); the drops on the screen stay the car's.
- **Puddles made of the runoff.** The atlas holds the runoff's film held to the texture's depth (0.457 mm) in tenths of
  a millimetre: 5, that is 0.5 mm, over the depth; with the rim's noise (0.25 mm either way) the program drew a puddle
  on about half of every cell the runoff fills, the lines where it gathers: the feet of the kerbs, the walls and the
  barriers. That is no pond's water: such a cell has no level, so the cut of 26 November 2026 ("The water's level",
  "Standing water, puddles and aquaplaning (port choices)") never applied, and a raised foot over it took the flat
  mirror too: a band of irregular mirrors stepped by the cells along every barrier, white with the cause above. The
  processor's reader (`sky_weather.c` `sky_puddle_at`, `water.c` `water_depth`) reads the ponds alone; the program now does the
  same (`vk_prog_glsl.c` `wt_at`, `wt_above`, `wt_level_cell`): a puddle only where a pond holds water about the point (one
  of its four cells), never higher than that water; the runoff stays in the texture (its share of the texture's depth,
  as before); a pond whose level is out of the code's range keeps no cut, as before. Brianza_JR's pit lane in the rain:
  its specks of mirror gone (the debug picture `03_*`), its ponds as they were.
- **The fallback brighter than the scene.** Where the reflected ray leaves the last picture (above it, beside it, behind
  the eye) the program took the horizon's light (the fog's colour, x 0.85): in a dark rain under the clouds a light grey
  far brighter than the sky drawn, which the grazing mirrors (a puddle, the top of a barrier's foot) showed almost
  whole. Now (`ssr_far`) what the last picture shows nearest to the ray in its azimuth, from the ray down to the horizon
  (the eye space's world up), four directions on that arc: the first whose point of the picture is the far scene (beyond
  500 m, where the march of a near pixel ends, or past nine tenths of the view's far plane: the sky, the far scenery,
  the fog of a short view), else the nearest to the ray it shows (what stands in the way: a deck, a roof, the cabin's
  roof above the windscreen), else (nothing of that arc in the picture, or no copy at all) the horizon's light as
  before. It is never brighter than what the picture holds near that direction. Metropolitan Express at 19:10 in the
  rain, at the monitor: the barrier's foot up to 243 of 255 before against a road at 40, 30 pixels of its band over 120;
  after, 150 at most and 2 pixels over 120.
- **The roads mirrored as grass.** The wet look weighs what a surface mirrors by its colour, "a coloured surface (grass)
  less than a grey one" (`kr` = F (0.35 + 0.45 grey), the gloss 0.25 + 0.45 grey), the colour being the lit one: under
  the rain's light Brianza_JR's asphalt is (0.088, 0.098, 0.123), its chroma (max - min) / max 0.33 (the median of the
  road's pixels at the grid), grey 0.02: every stock road reflected as grass, and a mod's road as its texture's tint and
  its light fell (Metropolitan Express's parking 0.17: grey 0.9). Now a material the TDF names in a paved and legal
  block (`Sound=dry`, `wet` or `rumble` and `Legal=true`: the game's own words for a road and a kerb; `water_paved`) is
  a road (`track.c` `g_mat_wet`, `material_states`, `shaders.c` `shader_road_draw`, `GfxMatParams.road`; the material
  block's `kr.w` 2): grey 1 whatever its colour; any other surface keeps the colour's rule (grass, the tops of walls,
  the roofs, the cars: as before). Kept beside the scene's materials, not in them: two materials the TDF tells apart but
  that draw alike still share one material (a road when one of them is), so the batches, their order and the dry picture
  are the game's. The stock roads now mirror the scene as the rule meant for asphalt (Brianza_JR in the rain: the cars,
  the red wall and the grandstands in the road); the user's look decides whether that is the wet road he wants.

What was looked at and does not lose the reflection: Metropolitan Express's roads are the core `L2DiffuseT0` (10
materials, 843 batches, every one the port's lit program, which reads the wet look: the load's "wet:" line); its parking
under the open sky (1.00) and at the weather's wetness (0.40 in the rain: `~Dry Line`'s cells); its map covers only the
squares of its stalls and garages (its AIW has no lap, `lap_length=0`: no corridor), and off the map the ground takes
the game's wetness and no puddle, as any ground; its vertex colours and stages change the lit colour only (the rule
above now ignores it on a road). What keeps no wet look at all: a mod's own HLSL shader (`vk_hlsl.c`: no wet look), an
unlit material (`L0NoLighting`, a DX7 non-directional block) and a material drawn without a program; the load's line
counts their road batches (none at Metropolitan Express, Brianza_JR, Montreal_GP and Sardian Heights).

**The journal's lines** (port tool; `race_draw.c` `wet_line`, `track_wet.c` `track_wet_survey`, `track_wet_ground`, `gfx.h`
`gfx_wet_stats`, `gfx_prog_reads_wet`; on the PC `vk_frame.c` `vk_wet_probe`, `vk_prog_glsl.c` `wst_put`), for a tester's log:
- at the track's load, "wet: the track's roads ... drawn by N materials in B batches": by what (the port's programs that
  read the wet look, its unlit ones, a mod's shader, none), then the eight most drawn by name, shader and batches;
- every 5 s while the main view reads the wet look: under the player's car, the ground's terrain (paved and legal or
  not), the materials drawn there (the roads first; each a road of the TDF or not, its shader, whether its program reads
  the wet look), the open sky (`~Rain Shelter`), the wetness (`~Dry Line`'s cell, else the game's w_off), the ponds'
  water and the puddle; then the screen since the last line: of a sample of its pixels (every 16th of every 16th row,
  4,096 at most, on a frame every 2 s; each keeps the nearest fragment the wet look drew there, by an atomic minimum of
  its depth), the share no wet look drew (the sky, a mod's shader, an unlit material), not facing up, dry under a roof
  or a car, wet; of the wet, the puddles, the roads of the TDF, the reflection found in the last picture (the march's
  hit, the picture's sky in the ray's direction), else the far scene along the azimuth, the nearest thing there, the
  horizon's light, no copy; and the mean luminance of the surfaces, of what they mirror (where the reflection was not
  found apart) and of the light the water reflects. The probe needs the device's stores from the pixel programs
  (`fragmentStoresAndAtomics`, asked when the device has it; without it the line says "no probe"); the Vita and the null
  renderer count nothing.

**Checks** (pictures and texts kept outside the repository, `captures/puddles_reflections/`; the PC, RTX 4090, 1,280 x
720, 8 samples, `steps=1`; before: `main` b2a2593):
- dry, the same to the pixel: Brianza_JR in the swingman and in the cockpit (the car under the AI), with `coreasmod`, at
  22:00, at the monitor's whole picture; Montreal_GP; Metropolitan Express in the swingman and at the monitor: 19
  pictures, the 3D view identical (`30_*.txt`; in 3 of them the HUD's message box differs, its messages coming by the
  real clock, in either run);
- in the rain (`wseed=7`, Raining, and a monsoon): Metropolitan Express by day, at 19:10 and at 22:00, at the monitor
  and in the swingman and the cockpit (`01_*`, `10_*` to `12_*`); Brianza_JR in the swingman and the cockpit with the
  car under the AI, in a monsoon, at the monitor, the Panoz cars at 20:30 at the monitor (`02_*` to `07_*`); Montreal_GP
  and Sardian Heights under the AI (`08_*`, `09_*`); the debug colourings (`03_*`, `20_*`, `21_*`). The monitor mirrors
  the scene (Brianza's pit lane its wall and its sign, where it showed specks of the horizon's light), no mirror on the
  runoff, the stock roads and the mod's mirroring the cars and the walls;
- the load's line at seven RallyWorld stages (CrimsonRoad, Monte Carlo's Saint-Laurent, the Targa Florio, Pikes Peak,
  Alicante's Tudons, Transfagarasan's GSS3, Santo Stefano's hill climb): 7 to 801 road materials, every batch drawn by
  the port's lit programs (`L2DiffuseT0`, `L2SpecularMapT0`, `L2BumpSpecMapT0`, `L2BumpSpecT0`);
- the simulation untouched (drawing only, the journal's lines read it): the harness 32 of 32 in float and in the PC's
  precision (walls -222.82 and -222.27), the PC smoke at 0 and 2 workers `8dbc545ff42e` (3,320 `sim` lines, main's), in
  the rain `efac0b44e23c` (main's: the aquaplaning reads the ponds, `water_depth`, which this change leaves as they
  were);
- the builds: the PC (with `Open-rFactor.exe`) and the VPK without a warning, `check_build` 111 sources compiled, none
  failed; `simscan`: the AI's parallel passes write nothing new (the ground queries' two counters, as before).

**Cost** (the "perf" lines, the graphics card's time a frame, the same machine; the car alone on its grid slot in the
swingman, three runs each, main / this change): Brianza_JR dry, the main view 0.12 / 0.12 to 0.13 ms (the card 0.68 /
0.69 to 0.76); in the rain 0.27 / 0.28 (0.96 to 0.97 / 0.98); Metropolitan Express's parking in the rain 0.19 to 0.27 /
0.21 to 0.25; at the monitor 0.24 / 0.32 (its reflections now: the copies and the march, as in the car). The probe's
programs test the depth before they run (`layout(early_fragment_tests)`, only in the lit programs that cut nothing by
their alpha, which have neither a discard nor a depth of their own: the same test before or after): a program that
stores runs for every fragment otherwise, the hidden ones too, and the main view took 0.20 ms dry and 0.41 ms in the
rain with it (measured, then mended). The probe's frame every 2 s: a copy of 32 KiB at most out of the GPU's memory and
its sums on the processor. Some runs shared the card with another program's tests: their lines left out.

**What remains.**
- The user's picture names "C1 Outer/Inner Circular Route" in the monitor's bar; the archive given for it (Metropolitan
  Express, one GDB) shows "METROPOLITANEXPRESS" there: his own copy of the track is another one, or another version. Its
  next log in the rain (the "wet:" lines) tells which of the causes above it was; the white streaks of his picture match
  the first three (a corridor map with runoff along its barriers, seen at the monitor).
- Metropolitan Express's AIW has no lap: no map of the water along its roads (puddles, the dry line and the roofs only
  on its stalls' squares). Done on 30 November 2026: "Standing water, puddles and aquaplaning (port choices)", without
  the AIW's corridor.
- The probe samples the nearest fragment that ran the wet look: where a mod's shader or an unlit surface stands in front
  of a lit one, the farther one is counted; two fragments of a pixel racing may leave the farther's (a sample, not a
  count).
- The Vita: none of it.

### White squares on a map of the ground, white edges at the corridor's (2 December 2026)

The user's report of 2 December 2026: the puddles are fine on a track with an AIW, but without one they make no sense
(Metropolitan Express in the rain: big ugly squares, all white), and a few puddles' edges still turn white on the
tracks that work. Seen again in the rain (`weather=2 wseed=7`, 1,280 x 720, 8 samples): Metropolitan Express's parking
(the swingman camera on the player's car), Brianza_JR's pond at the chicane and Bryce Canyon's run-off (a mod's track
with its AIW's corridor; `viewworld=` cameras), and in a debug colouring of the wet look (a local build, not kept: the
puddle's share in red, the runoff's in green, the surface's wetness in blue, the tone mapping off):
- **The squares were neither ponds nor runoff**: no pond within 150 m of the parking, no runoff there; the blue alone
  rose past 1, in blocks along the map's cells (1.53 m there), most at their rims. `~Dry Line`'s surface is drawn from
  an atlas of the map's tiles, R a cell's wetness and A 1 on a cell with a ground, read bilinear as R / A so that the
  reading renormalises where the map's cells end (`vk_prog_glsl.c` `wt_surf`); R was written on every cell of a tile, those
  without a ground too (`water.c` `water_surface_texels`), while A was 0 there: next to such a cell R / A rose past 1,
  up to 20 where the ground's share fell to 0.02, and the wet look took it as the wetness (the surface darkened by 0.3
  times it, the mirror's light added times it). A map of the ground leaves out every cell under two paved levels (more
  than 2 m apart): Metropolitan Express's decks are dotted with them, and its parking became a patchwork of mirrors
  with white rims (black where they mirrored something dark), staircased along the cells.
- **The white edges** were the same reading at the corridor's edge, on every map: where the corridor ends (a barrier's
  foot, the grass beyond a run-off), where its runoff gathers and its puddles lie. Brianza_JR had white specks and
  dashes along a barrier's foot and a dark dotted line across the grass at the corridor's edge, Bryce Canyon a dark line
  across its run-off and white glints along its kerb.
Now R is 0 where A is (the wetness weighted by the ground, as the drawing reads it), and the drawing holds the reading
to 1; the physics reads the surface by its own function (`water_surface_wet`), unchanged. The ponds of a map of the
ground follow a rule of their own ("Standing water, puddles and aquaplaning (port choices)", the ponds of a map of the
ground): none at Metropolitan Express's 1.53 m cells. The pictures (kept outside the repository, `captures/puddles/`,
`b_*` before and `a_*` after, the same test words): Metropolitan Express's parking evenly wet, no square; Brianza_JR
the same but at the corridor's edges (the barrier's foot and the grass without their specks and dots), its pond at the
chicane as it was; Bryce Canyon without the dark line and the glints. A track with its corridor keeps its map
(Brianza_JR its 139 ponds, Bryce Canyon its one) and its simulation: the harness, the smoke dry and in the rain, the
same to the byte.

### Reflections past the picture: the wet ground's own view (4 December 2026)

The user's picture of 4 December 2026 (Shift Street's Ferrari 360 Modena in the rain): the wet road's reflections
depend on what the camera sees, and at the picture's edges nothing is reflected. `~Wet Reflections` (above) finds a
reflection in the last frame's picture only; what that picture does not hold (past its edges, behind a car or a wall,
under a car's body, behind the cockpit) it could only guess: the picture's sky in the ray's direction, else the far
scene along its azimuth, the nearest thing there or the horizon's light.

**Measured on main.** Since this day the wet look's probe also tells how each march in the last picture ended (the
"wet:" lines of `log.txt`). At Brianza_JR in the rain (`weather=3 wseed=7`, 20 cars, the rTrainer driven at 140 km/h
by `mppilot`, 1,280 x 720), of the wet pixels, line by line:
- in the cockpit: a hit 37 to 80 %, out of the picture 0.1 to 1.6 %, **passed behind something 19 to 56 %** (the cars
  ahead, our own car's nose and wheels: the reflection shows them from below, the picture from above), its steps run
  out 0 to 4 %;
- from a TV camera (`camseq`): a hit 36 to 57 %, **out of the picture 1 to 57 %** (what stands below the picture's
  bottom edge and over its top), passed behind something 7 to 37 %;
- low in front of a car (`viewat`): **out of the picture 26 to 60 %**, its steps run out 2 to 26 %;
- behind a car in the pack: its steps run out 16 to 47 % (the ray toward the sky over the trees);
- a puddle of the main straight (`viewworld`): its steps run out 35 %, out of the picture 8 %.
Every pixel of those took a guess: from the TV camera the horizon's light alone painted 17 to 26 % of the wet pixels.

**What is done** (`~Wet Mirror View`; `track_wet.c` `track_wet_view`, `wet_view_plane`; `race_draw.c` `wet_view_exec`,
`wet_view_cars`; `gfx.h` `gfx_target_depth_copy`; `vk_frame_copies.c` `vkg_target_depth_copy`; `vk_prog_glsl.c` `wmv_trace`).
Before the main view, while its ground is wet or it rains, a view of its own: the main camera mirrored in the
horizontal plane of the ground it looks at (where its axis of sight meets the ground, 2 m to 300 m out, or the ground
under the eye where that is lower; under the watched car where neither answers), its eye under the ground looking up,
its frustum the main view's turned over. It draws the track, its details at half their distances (the rear view's
rule), and the cars as the main view poses them (their LODs from the main camera at half their distances; ours always,
the others while they look big enough from the main camera to mirror more than a few pixels: a sphere of 2.5 m over a
30th of the picture's half height, 12 rows of 720: within 102 m at the cockpit's 72.5 degrees, 425 m at a TV camera's
20); no sky, no effects, no shadows, no lamps, no rain. Its target is half the screen's size with a margin of 15 % past
its field on each side (736 x 414 at 1,280 x 720, floating point with `~Tone Mapping`), its depth copied after it. The
ground facing up is not drawn: from below its faces turn their backs and are culled, so no clip plane is needed (an
oblique near plane, Lengyel's, was considered); what stands between that eye and a point (a ground lower than the
plane) is caught by the test below. It is bound turned sideways as the rear view is, so its pipelines are of the rear
view's kind.

On the ground the main view draws, where the march in the last picture found nothing whole, the reflected ray is
marched in that view's depth from the point itself: on a ground in its plane the ray is that eye's own ray through the
point, so what the view shows beyond the point is the reflection; a sloping or cambered ground bends it a little, which
the march (24 steps growing 1.35 times from 8 cm plus 1.5 % of the point's distance, 4 halvings at the hit) and the
margin take. A point hidden from that eye (its depth nearer by more than 25 cm or 2 %) or a ray leaving its picture
gives nothing; nothing beyond the point (the sky, past its far plane) keeps today's sky. The hit is taken as the last
picture's: the same share of the surface's gloss, the last picture's own hit first and that view filling what it leaves
(their coverages combined, a + (1 - a) m), faded over the last 8 % of its half side: no seam between the two. The blur,
the strength and the share are today's (the roughness, the water, Fresnel). A part of `~Wet Reflections`: without it,
without rain or a wet ground, nothing is drawn and nothing changes.

Every animation steps as without it: the track's animated maps do not step in it, the cars' take the main view's step
(the view's count lent). Its time on the processor and its plane in the "wet:" lines, its graphics card's in the
"reflections" zone of the perf lines.

**Measured after** (the same words, the shares averaged over each run's lines): of the wet pixels, the share whose
reflection now comes from that view is 11 to 13 % in the cockpit, 14 to 17 % from the TV camera, 19 % low in front of a
car, 8 % behind a car in the pack, 7 % in the puddle. The guesses (the far scene along the azimuth, the nearest thing
there, the horizon's light) fall from 13 % to 5 to 8 % in the cockpit, from 28 to 38 % to 11 to 18 % from the TV camera
(the horizon's light alone from 17 to 26 % to 1 to 4 %), from 6 to 2.5 % in the pack, from 16 to 11 % in the puddle. Of
the wet pixels, the march in that view hits for 20 to 31 % (some of them only filling what the last picture's own hit
leaves), ends on nothing beyond the point for 31 to 44 % (the sky, kept as it was), leaves its picture for 0 to 14 %
(the most low in front of a car, whose rays climb over its field), finds the point hidden from its eye for 0.5 to 1.4 %.
The pictures (kept outside the repository, `captures/wet_reflections_offscreen/`, `b_*` before and `a_*` after, the five
views): under a car seen from the side its body's colour where the horizon's grey was, the barriers and the trees
mirrored down to the picture's bottom edge, no seam where the last picture's reflection ends; the rest of the picture as
it was.

**Its cost** (`perfspan=35,60`, 1,500 frames; the PC, RTX 4090; each pair run back to back, the card otherwise idle):
in the cockpit a frame 5.32 ms before, 5.58 ms after (+0.26 ms), the graphics card 2.14 then 2.23 ms (the view itself
0.05 ms in the "reflections" zone, its march in the main view 0.03 ms); from the TV camera a frame 5.09 then 5.38 ms
(+0.29 ms), the card 2.09 then 2.23 ms (the view 0.07 ms, the march 0.06 ms). On the processor the view takes 0.3 to
0.8 ms a frame (0.67 in the cockpit, 0.79 from the TV camera, 0.3 low in front of a car and in the puddle, 0.7 in the
pack): its draws, the cars' mostly (about 0.08 ms a car near the camera; every car drawn in it cost 2.2 ms more, hence
the size rule). A run whose card was shared with another game measured 0.41 ms for the view, every zone then 1.5 to 2
times longer: the times above are the idle card's. Its pipelines are the rear view's kind: with an empty cache a race
in the cockpit made 91 pipelines by its draws instead of 87 (3 keys more), and the next races made them ahead
(`PipelinesAhead`).

**Read for it** (no code taken): Shawn Hargreaves's notes on MotoGP's wet roads (the picture turned over for the far
scenery, true mirrored low-detail bikes so that a wheel's reflection joins its wheel, the reflection faded where the
approximation breaks); Epic Games' documentation of the planar reflections of Unreal Engine (a second drawing of the
scene from the mirrored camera, which shows what the screen does not; a lower resolution and an extra field against the
bent rays; its cost the scene's draws, which a smaller picture does not lower). Looked up only: Eric Lengyel's
oblique near plane (not needed here) and Tomasz Stachowiak's stochastic screen-space reflections (SIGGRAPH 2015).

**What remains**: the sky is not drawn in that view (past the picture the sky in the ray's direction is still the
picture's, else the guesses above); one plane a frame, the ground the camera looks at: a hill, a banking, a bridge or a
pit lane at another height is reached only within the march's margin; the cars past the size rule, the effects, the
particles, the lamps' flares and the rain are not in it (the lamps glint on the ground as before); its cost on the
processor is the scene's draws again (about 0.08 ms a car near the camera); with three screens it is drawn from the
centre's camera, the side screens finding in it what its field holds; the Vita has none.

### The rain's splashes: the impacts, the distance and the veil (port choices)

25 November 2026. **This is not a feature of the game** (its rain has no splash on the ground: `spec_meteo.md` §4). The
user's report: "the splashes show only over a very short distance and it is not beautiful; they should be more discreet
and varied, it is always the same thing" (the rings in the water, the wet look's, are not concerned and are untouched).

**What was wrong** (measured on `main` 37b2537 with the trailer's tools, the frames of a run with the choice at 0
subtracted from the same run's, kept outside the repository: `captures/splashes/`, `sheet_*.png`). The splashes lay on a square grid of
0.5 m cells about the eye, 16 by 16: none beyond 8 m along the world's axes (from a camera 1.2 m above the road, a
straight edge across the road about 6 m ahead, nothing past it; from the cockpit and the TV cameras, a patch about the
car). Every splash was the same quad, 18 cm wide and 14 cm tall, the same eight droplets in the same pattern, rising
and falling over 0.21 to 0.48 s, 85 % opaque: white blocks of 5 to 8 pixels at 1,280 x 720 (twice that at 3,440 x
1,440), alike on the asphalt, the grass, the kerbs and in the puddles, a few hundred a frame (260 to 400 in a monsoon).

**The impacts** (`splash.c`; the laws are published ones, the port's code its own):
- the drops' sizes: Marshall and Palmer (1948), N(D) = N0 e^(-L D), N0 = 8,000 m^-3 mm^-1, L = 4.1 I^-0.21 mm^-1 at the
  rain rate I of `water_rain_mmh` (Raining 5.7 mm/h, Monsoon 29 mm/h);
- their speed at the ground: Gunn and Kinzer's (1949) terminal velocities as fitted by Atlas, Srivastava and Sekhon
  (1973), v = 9.65 - 10.3 e^(-0.6 D) m/s; the impacts of the drops above D per square metre and second are the
  integral of N v, in closed form (in a monsoon about 2,000 splashing impacts per square metre and second, in the rain
  about 490);
- whether a drop splashes: the limit of Cossali, Coghe and Marengo (1997) between deposition and splash on a wetted
  wall, We Oh^-0.4 >= 2100 + 5880 H^1.44 (We the Weber number, Oh the Ohnesorge number, H the film over the drop's
  diameter), as reviewed by Yarin (2006, "Drop impact dynamics", Annu. Rev. Fluid Mech. 38): on the road's film (the
  texture's depth the runoff fills, `WATER_MTD_MM`) a drop splashes from 1.21 mm, a smaller one only ripples (the wet
  look's rings); in a puddle (the map's water deeper than the drop, `water_depth`) a crown from 1.65 mm (the limit at H
  = 1), the jet of the crater's collapse for any drop;
- the crown: its base widening as the square root of the time (Yarin and Weiss 1995, r = (D V t)^1/2, the order-one
  factor taken as 1), its rim rising at the droplets' launch speed and flaring outward (0.5 rad on the road, 0.65 on a
  kerb, whose slope drains a thinner film, 0.25 in a puddle; times 0.75 to 1.25 per splash), broken after the drop's
  capillary time (rho D^3 / sigma)^1/2 (10 ms for a 2 mm drop) into the droplets of its fingers, as many as 0.4 We^1/2
  (5 to 24; the rim's Rayleigh-Plateau instability sets the count, Deegan, Brunet and Eggers 2008), a fifth of the drop
  each, thrown at 0.08 to 0.18 of its speed, then ballistic under Stokes' drag with Schiller and Naumann's correction;
  the oblique drop (the wind's third, as the rain's streaks) leans its crown and throws its droplets downwind;
- a puddle: an upright crown and Worthington's jet after 2.5 capillary times, rising at 0.10 to 0.16 of the drop's speed
  (0.07 to 0.12 for a drop too small for a crown), and the drop it pinches off (0.6 D) going on; on grass the drop breaks
  on the blades (two to five droplets from 2 to 6 cm, no crown); on gravel and dirt it digs in (three to six heavier,
  darker droplets); a rough asphalt's prompt splash (Range and Feuillebois 1998) is not drawn: its droplets, a twentieth
  of a millimetre thrown at metres a second, give less than a thousandth of a pixel's light;
- the ground of each impact: a cache of 0.5 m cells about the eye, each read once from the track (`track_surface_mt`:
  its height, slope and the TDF's sound of its material: road, kerb, grass, gravel and dirt), the water's map for the
  puddles and the roofs (`~Rain Shelter`: no splash under a roof).

**Seen from the eye.** A quad turned to the eye with its base toward it, the splash drawn as the eye sees it from its
elevation (program kind 5): the crown's rim (an ellipse beaded by its fingers), the sheet (a water film mirroring the
light about it by Schlick's Fresnel of water at the angle the eye meets it, front and back: nearly clear across its
middle, bright at its silhouette), the droplets (each its own flight, drawn as its streak in the eye's exposure of 1/60
s), the jet and its drop; each element's coverage of the pixel kept when it is smaller than a pixel (its own area over
the area drawn: a droplet's streak spreads its light, never adds to it), the crown spread over its growth in the
exposure. The light: a drop shows the light about it more than the ground behind it (it refracts and reflects a field
of view of about 165 degrees, Garg and Nayar 2004): the horizon's light the wet look mirrors (the fog's colour) or the
scene's ambient, a quarter of the sun, the sun again behind the splash (its droplets scatter forward), the lightning's
flash, and the lamps of `~Headlights In Rain` in their cones, three times brighter when the lamp is behind the splash
toward the eye (Tatarchuk 2006, ATI's ToyShop: the splashes backlit by the street lamps); in the fog of its distance.

**Variety.** Each impact's numbers come from its own key (its band of diameters, its cell, its slot of 20 ms and its
rank: `splash_rng`, a counter hashed, the port's own sequence, never `game_rand` nor `rand`): its place and instant, its
drop's diameter (Marshall and Palmer's law in its band), its launch speed and angle, its crown's flare and lean, the
phase and count of its fingers, each droplet's azimuth, speed (0.75 to 1.25), angle (+-0.15 rad) and size (0.6 to 1.4),
a blade's height. A cell's impacts in a slot are a Poisson count of the flux, drawn by inversion: the same splashes as
long as the rain stays, the same splash at every frame of its life. No two splashes are alike and none repeats.

**The distance.** A splash is drawn by itself while its crown at its breakup is at least `~Rain Splash Pixels` (3)
pixels wide on the screen: the reach follows the screen's definition and the view's angle (a 3 mm drop's to about 24 m
at 1,280 x 720 from the chase camera, to the 32 m limit at 3,440 x 1,440), the smaller drops nearer; its droplets only where one of them
at rest covers a third of a pixel across (else the crown alone, most of its light); no further than 32 m, the last
quarter faded; past `~Rain Splash Budget` (4,000 alive) the least drop drawn grows with the distance. A splash that
starts or stops being drawn fades in its diameter's last tenth: none pops in. All the others, the smaller and the
farther, are drawn together by the veil (`~Rain Splash Veil`, program kind 7, a pass over the main view's depth copied
before the splashes): over a surface facing up, in the open (`SKY_SHELTER`) and past a closed cabin's 2 m, the layer
of the splashes not drawn by themselves (their opacity per square metre of ground, tabled each frame by distance from
the same splashes' light: the road's, the grass's by the water map's paved cells, 1.6 times in a puddle) seen through
as a thin layer, its optical depth that opacity over the cosine of the eye's ray with the ground (a low eye sees it
thicken toward the horizon); part of it as glints: cells of the world (two levels, from 1 cm by powers of two) holding
a third of a glint each, a glint now and then in a cell (a flash fading over a splash's life, about the size of a crown
or of a pixel), their share falling as more cells fall in one pixel, where the even veil takes over. The splashes'
light thus goes on to the end of the view without an edge, the drawn ones thinning out into the glints and the glints
into the veil. By the physics the veil is light: in a monsoon its optical depth is about 0.0015 over the cosine (5 %
at the horizon from a cockpit), in the rain a tenth of that.

**What the processor does.** Each band of diameters (0.25 mm wide) has its own world grid (a power of two holding four
of its impacts in a slot of the strongest rain), looked at only within the reach of its drops, in the view's cone and
frustum; a cell looks back over as many slots as its splashes may live (its droplets' flight where they are seen, else
its crown's 1.5 capillary times, a puddle's jet where the ponds' cache, 1 m cells read again every second, holds
water). The work is shared by `~Rain Splash Workers` threads (`jobs.h` `jobs_run_lanes`): the bands' rows cut into
128 units taken as the threads come, drawn, and their caches' notes kept, in the order of fixed shares (the shares of
the old fixed partition: four workers' with `-1`, the count's otherwise), so that the splashes are the same whatever
the count; the threads read the caches only, and what they found missing is kept by the drawing thread after them, as
they read it (PC manual, "The splashes' work on every core").

**Cost** (PC, RTX 4090, Brianza_JR in a monsoon at 13:00 with the whole field, the chase camera 5 m behind car 0; the
same frames at each run (`steps=1`), the 10-second windows after the start; another program used the GPU at times, the
measures move by about 0.1 ms; the `prof vk` and `prof sky rain` lines):
- 1,280 x 720: the GPU 1.37 ms a frame on `main` 37b2537, 1.44 ms now (1.32 with `~Rain Splashes` 0): about +0.1 ms. The
  drawing thread: the splashes 0.04 ms a frame before (260 to 490 quads), 0.35 ms now (about 2,200 splashes drawn by
  themselves, 17,000 impacts looked at, four workers beside it; 1.2 ms with `~Rain Splash Workers` 0), the veil's
  0.035 ms of it.
- 3,440 x 1,440: the GPU 4.65 ms a frame before, 4.85 ms now (4.57 with `~Rain Splashes` 0, 4.72 without the veil):
  about +0.3 ms, the veil a third of it. The drawing thread: 0.04 ms before, 0.41 ms now (about 2,050 splashes).
- Memory: the lanes' quads (five lanes of 4,064 quads of 240 bytes: 4.9 MB), the ground's and the ponds' caches (0.7 MB),
  the main view's depth copied once more a frame (the reflections' copy is taken after the view).
- The Vita: nothing (every choice 0).

**What remains.**
- The splashes are as small as the physics makes them: a 2 mm drop's crown is 3 cm wide and 7 mm tall at its breakup,
  its droplets a third of a millimetre. To be judged against a recording of rain on a road (the crown's sheet's
  reflectance, a fifth on average, is the least certain number).
- The droplets at night: a backlit droplet focuses a lamp into a point far brighter than its area says; the port lights
  it three times, not as a caustic.
- Seen while measuring: two of thirteen long real-time runs of this build (14,000 frames at 3,440 x 1,440) ended with an
  access violation after their last line, at the program's end; none of seven runs of `main`, none of the shorter ones.
  Not reproduced since; to watch.
- The Vita: none of it (its backend makes no sky program).

### The cars' spray: drops thrown by the wheels (port choice)

26 November 2026. **This is not a feature of the game** (its spray is the TDF's quads, `Reaction=spray`, one particle
per car at its centre, `spec_meteo.md` §4.3, and no installed TDF declares it). The user's report (26 November 2026):
the spray behind the cars looked very bad: its trail was a straight line instead of following the car's path, and over
a dry patch the whole of it stopped at once instead of only the part laid over the dry road; real drops should rise
from the back of the car, many of them making a light mist.

**What was wrong** (`~Rain Splashes`' first spray, `splash.c` `spray_field`, kept as `~Spray Drops` 0): 14 soft quads
per car at its place less its velocity of the moment times 0.05 to 1.1 s, so along its heading now and not where it
went; their density from the whole track's wetness w_on, the car's speed and its standing water now, and `~Rain
Shelter` at its place now: the whole plume came and went at once, and over `~Dry Line`'s dry line it stayed (w_on).

**The drops** (`~Spray Drops`, `splash.c` `spr_throw`, `spr_fly`, `spr_lane`, `spray_drops`; `race_capture.c` `spray_car` gives
each car's tyres and box from its model, `spin.h` `spin_body_wheel_geom`, `spin_body_wheel_shape`, `spin_body_car_box`).
Each wheel throws parcels of drops where it is at that moment (its contact between the last frame's and this one's, each
parcel at its own instant of the frame, flying the rest of it), by the water under it then; a parcel in the air flies on
whatever the road under it does. The laws (the port's code its own; the published ones named):
- the mechanisms of Weir, Strange and Wood (1978), as Gaylard et al.'s 2017 review of the cars' surface contamination
  gives them (Proc. IMechE D, doi 10.1177/0954407017695141; the FHWA's splash and spray study, FHWA-HRT-15-062, models
  the four for a vehicle's speed and the water's film): the tread's pickup and the
  capillary adhesion (the water the tread carries out of the contact, flung off behind and above the wheel: the spray
  proper) and, in standing water, the side waves and the bow wave (larger drops on ballistic paths that fall back);
- the water a wheel meets: its tyre's width times its speed times the water under it: the texture's water, the
  wetness w times the road's mean texture depth (`WATER_MTD_MM`, the equivalence `~Aquaplaning` reads), w the cell's
  of `~Dry Line` (the game's w_off off the map) or, without it, the game's wetness at the wheel (its lateral table from
  the AIW's nearest waypoint, as the game's spray reads it, `spec_meteo.md` §4.3); and the standing water over the
  texture (`water_depth`: what the physics throws out of the pond, `water_eject_add`). All of the standing water is
  thrown (what the simulation takes out of the pond as the wheel passes; the port throws 80 % of it as side waves, 20 %
  as a bow wave), a quarter of the
  texture's (`SPR_TEX_SHARE`, the one number no measurement was found for: the rest stays in the texture under the
  rubber and the road keeps its wetness as a car passes; with a quarter, the drops under 0.1 mm, which float away,
  carry off per metre of a car's path the order of what the game's drying law takes, 1.8 to 2.5 g against 1.2 to 1.3 g
  at Brianza_JR, 2.42 km in 50 to 56 s);
- the sizes: a rolling tyre's sheet breaks into drops of 80 to 9,000 µm, their mean 800 µm at a Weber number of 2,700,
  falling as We^-1/2 (Radovich and Browand, APS DFD 2010, "Experiments on spray from a rolling tire"; We over a
  groove's half width, 5 mm: 6.3 m/s); the mean size goes with the tyre's speed, barely with the water's depth or the
  tread (Otxoterena et al., SAE 2025-01-8763): 0.8 mm × 6.28 / v (0.17 mm at 108 km/h, 0.10 mm at 180), a log-normal
  law (the range as ±3 sigma: sigma_g 2.2), a parcel's size drawn by the drops' cross-sections; a drop through the air
  faster than its critical Weber number allows breaks up (We 12: Pilch and Erdman 1987, Int. J. Multiphase Flow 13):
  the largest one left at the throw (0.8 mm at 30 m/s of slip, 0.3 mm at 50);
- the throw: the tread's water leaves the contact's rear along the tyre at its peripheral speed, most of it low (the
  contact's sheet, Radovich and Browand; a rotating tyre's droplet field, Strohbücker et al., SAE 2019-01-5068), from
  0.12 to 1.37 rad round the tyre, its speed spread about the peripheral one (15 %) and across (12 %); the side waves
  out of either side of the tyre, along with it and low; the bow wave ahead of it;
- the air: the car's wake, its velocity deficit (the air the car drags, in the ground's frame) falling as x^-2/3 and its
  width growing as x^1/3 behind a bluff body (the self-similar axisymmetric wake: Tennekes and Lumley 1972, "A First
  Course in Turbulence", chapter 4), from two frontal scales (sqrt of the model's width times height) behind it, about the axis of its
  path where it threw the parcel, at half its height; its turbulence a third of its deficit (the drops carried by its
  vortices, the cloud unsteady: SAE 2022-01-0893), the air's velocity about a parcel an Ornstein-Uhlenbeck process of
  the eddies' time; the session's wind near the ground (a third of the clouds', as the rain's streaks); a drop slips
  through the air by its inertia (Stokes' time with Schiller and Naumann's correction) and falls by its weight: a drop
  that falls faster than the eddies can lift it lands on the road (its parcel ends), for the others the ground reflects
  the air's eddies (Wilson and Flesch 1993, "Flow boundaries in random-flight dispersion models", J. Appl. Meteor. 32):
  the large ones fall back, the small ones float as a mist that spreads (Taylor's dispersion, less for a drop too heavy
  to follow the eddies), thicker with the speed, lasting behind the car (8 s at most, or until its column's optical
  depth falls under 2e-4).

**Drawn as drops near the eye and as a mist farther** (the sky's program kind 5, shapes 8 to 10). A parcel stands for
many drops of one size (a Lagrangian spray's parcel); the pool holds `~Spray Drops` of them (12,000 on the PC, 16,000 at
most), the throw's rate keeping it about four fifths full (the parcels' mean life measured as they end), each wheel
taking its share by the light its drops give (their cross-sections a second) and by its car's size on the screen (its
nearness to the eye as a lens of 50 degrees of vertical field would show it: a zoomed camera's far car is near) and its
trail's place in the view (a fifth of the share outside it), so that the same water is drawn by more parcels where the
screen shows it large and fewer where it shows it small, each carrying its share of that light; a wheel's share of
less than a parcel a frame keeps its water for its next parcel:
- a parcel of a few drops (8 at most): each drop at its place in the parcel's spread, drawn as its streak in the eye's
  exposure (its velocity against the eye's and its turn's, 1/60 s), its coverage of the pixel kept (the splashes'
  droplets');
- a parcel of mist: a Gaussian cloud of its drops, its column's optical depth through its middle their extinction (twice
  their cross-sections) over its spread (Beer and Lambert); stretched along the car's path by the wake's shear (shear
  dispersion, Taylor 1953 and Aris 1956: the variance along the flow grows as 2 S^2 s2 T_L, S the wake's shear rate
  where the parcel is, s2 its spread, T_L the eddies' Lagrangian time) and along its way on the screen over the eye's
  exposure (a uniform motion's variance, the way's square over 12), the quad laid along the two axes of that
  covariance; its edge torn by the wake's eddies (its radius moved in and out by billows of its own size and their
  wisps, the sky's noise volume's Worley cells, its density times the radius's scale squared so that its drops are
  kept), turning over in about half a second;
- near the eye, where its drops can be told apart (a drop a fifth of a pixel wide or more, a twentieth of a drop or
  fewer to a pixel), the same cloud as its drops' streaks: the quad cut in cells along the streak, up to two drops a
  cell by Poisson's law of the density there, their sum taken to the cloud's optical depth (its mean kept);
- a cloud wider on the screen than a ninth of its height (80 pixels at 720; its quad's half side) is drawn by one parcel
  in k (k its area over that one's; which ones by their seeds, the same from frame to frame, a parcel whose draw lies
  near the share kept fading in and out over a quarter of it), its optical depth k times: the near clouds overlap by
  the hundred (a chase camera in the field's spray), their mean kept for a k-th of the pixels' work (in the peloton
  below the GPU's frame took 12.7 ms without it, 1.9 to 2.1 ms with it); every cloud fades to nothing at its quad's
  edge;
- the light: the splashes' (the horizon's light or the ambient, a quarter of the sun, the lightning), the sun's glow
  through the drops where its disc shows (a Henyey and Greenstein phase function, g 0.85, half of it: the drops' Mie lobe
  and their multiple scattering; the sun behind the cloud as the eye sees it glows through it), the lamps of
  `~Headlights In Rain` through the same phase (the head lamps in their car's colour, `~Beam Colour From The Mod`; the
  tail lamps red: their glow about the lamps seen from behind), against the hour's light as the wet look's glints take
  them (`lights_tail_glint`: with `~Beam Light` nothing by day, all of it at night), in the fog of its distance; a car
  whose lamps are not lit gives its mist no lamp's light.

**The port's choice** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Spray Drops` | 0 | 12000 | with `~Rain Splashes`, the drops thrown by the wheels (above), the most parcels in the air at once (16,000 at most); 0 the first version's plume of puffs behind each car |

In the launcher, page "Graphics", its Advanced card, heading "Splashes": "Spray drops", a slider from the simple plume (0) to 16,000.
The Vita has neither (its backend makes no sky program: `~Rain Splashes` 0).

**Determinism.** Drawing only: it reads the cars' drawn places and models, the water's map, `~Dry Line`'s cells, the
weather and the AIW, writes nothing to the simulation (the parcels' own waypoint search, not the effects'), and draws
from its own named sequence (`splash_rng`'s hashes of a car, a wheel, a frame and a rank), never `game_rand` nor `rand`.
The parcels fly on the splashes' lanes (`~Rain Splash Workers`, a fixed share of the pool each: the same parcels
whatever the count).

**What was seen** (pictures kept outside the repository, `captures/spray/`, the program's own capture of its frame,
1,280 x 720, 8 samples, PC; before: `main` fa969ef, `~Spray Drops` not there; the same words, `steps=1`, `wseed=7`):
- a peloton in the rain (`01_*`: Brianza_JR in a monsoon, 0.88, at 13:00, OWChallenge06's field of 10, a chase camera
  10 m behind AI car 6, 40 to 55 s into the race): before, the puffs in a straight line behind each car; after, the
  spray rising behind each wheel and drifting along the cars' path as a mist, thicker on the straight at speed, the car
  ahead dimmed in it;
- a car going from the wet to the dry (`02_*`: the back straight, `~Dry Line` and `~Sun Drying` after a rain that stops,
  `timescale=20`, `wsteps=0.88,240:0.88,300:0.30`, 107 to 112 s: its first part in the trees' shade still wet, the rest
  in the sun dry): before, no spray at all (the game's w_on of the whole track, dried); after, a mist behind the cars
  in the shade, none thrown in the sun, the mist already in the air drifting on; `05_*`: the corner before it, the cars
  on its dry line, no spray (the line dried by their tyres);
- the trail along the path (`03_*`: the cars under the footbridge of the back straight, in the rain, 104 to 108 s):
  before, the puffs strung out along each car's heading of the moment, off the track; after, the spray at the cars'
  wheels and along where they went; `04_*`: a camera 3 m behind a rear wheel.

**Cost** (PC, RTX 4090, 1,280 x 720, 8 samples, the peloton above, the same frames 30 to 60 s; the `perf`, `prof sky
rain` and `prof vk` lines; before: `main` fa969ef): 380 frames a second before, 348 to 354 after; the drawing thread
2.1 ms a frame before, 2.3 to 2.4 after; the splashes and the spray 0.195 ms a frame before (the plume), 0.46 to 0.59 ms
after, the drops 0.27 to 0.40 ms of it (5,800 to 10,100 parcels in the air, 1,400 to 1,700 quads drawn, on the
splashes' five lanes); the GPU 1.88 ms a frame before, 1.94 to 2.09 ms after. Memory: the pool 1.2 MB (12,000 parcels of
100 bytes), its quads 2.9 MB.

**Checks.** The PC smoke at 0 and 2 workers: the `sim` lines identical to each other and to `log_ref_current.txt`
(3,320 lines); the same words in the rain (`wsteps=0.88 wseed=7`): the `sim` lines identical to `main`'s (the spray and
the water's drawing read the simulation only); the harness 32/32 at float and double. The Debug build's validation
layer in the rain with the peloton (10,676 parcels in the air, the puddles): 0 errors, 0 warnings.

**The camera, the replays and the colour (27 November 2026).** The user's first race with the drops (26 November):
the system is right, three things to improve. Pictures kept outside the repository (`captures/spray2/`, the program's
own capture of its 3D view, 1,280 x 720, 8 samples, PC; before: `main` 9f2738c with the test word below; Brianza_JR
in a monsoon, 0.88, at 13:00, OWChallenge06's field, `steps=1`, `wseed=7`).
- **The look changed with the camera.** From a trackside camera the spray was fainter, or drawn as larger particles,
  than from the driver's. The causes: the pool's share among the cars went by the distance alone, so that a camera far
  from the field, zoomed or not, shared it evenly among its cars, each one's spray drawn by fewer, heavier parcels
  (their clouds coarser, and paler: the transmittance of a few thick clouds is more than that of many thin ones of the
  same mean); the drops near the eye drawn as drops only within 40 m (a zoomed camera saw as a mist what the driver
  saw as drops), the parcels and the throws cut at 400 m and 300 m whatever the lens; the near clouds' thinning in
  pixels (a larger screen thinned more); and the drops' streaks taken from the eye's velocity alone: a trackside
  camera panning after a car (still, but turning) drew the car's drops as streaks as long as their way past a still
  camera, their light spread thin. Now each car's share goes by its size on the screen (its distance as a lens of 50
  degrees would show it) and its trail's place in the view (a fifth outside it); the drops' detail and the thinning go
  by sizes on the screen only (the thinning by a ninth of the screen's height, a parcel near its draw fading in and
  out); the eye's turn is taken with its velocity (`sky_weather.c` `sky_camera_turn`, from its axes frame to frame: a drop's
  velocity as the eye sees it is its own less the eye's less the turn's at its place), for the drops' streaks and the
  mist's spread over the exposure. Seen (`01_*`: the same moment, 46.0 s, from the driver of car 6, from a camera
  14 m from car 8 with a lens of 40 degrees panning after it, and from a camera on the same line 145 m away zoomed
  ten times, 4.2 degrees): before, the zoomed camera's spray a thin veil (the mean luminance of the trail behind car 8,
  0 to 255: 33 to 46 against 44 to 82 from the near camera); after, 61 to 78 against 48 to 82, the same trail at the
  same size on the screen.
- **The replays.** The drops changed with the replay's speed (sped up, the spray "exploded", larger and more abundant)
  and, at a pause, went as if the cars had stopped. The cause: a replay's cars move on the replay's time while the
  port's effects stepped on the sky's clock, which runs on the frames' real time (`track_animate`); a car's speed was
  its drawn places over that clock, the replay's speed times its own (x4: four times as fast, its water thrown four
  times as fast and as much; a pause: none, a slow motion: an eighth), and the drops flew on that clock. Now the rain's
  streaks and the drops on the screen, the splashes, the wet look's rings and the spray step on the scene's clock
  (`sky.h` `sky_scene_time`, set by `race.c` as it publishes a frame: the replayed moment's time while a replay plays,
  the sky's clock otherwise): a car's speed is its places over the replay's own
  time (smoothed over a time, 0.039 s, not a frame), a pause steps nothing and draws the same parcels, a step back
  forgets them (and measures the speeds anew), as before. Two faults of the throw showed with the speeds and are fixed
  with it: a wheel's water of a frame without a parcel was lost (a wheel's share is often less than a parcel a frame: a
  far car, a high frame rate, a slow motion, which drew less than half the spray), now kept for its next parcel; and a
  parcel flew the rest of the frame after its throw instead of the part since (a parcel thrown at the frame's end flew
  a whole frame ahead of the wheel: a few decimetres at 60 frames a second, metres in fast motion); the wake is read at
  each step's middle and the steps are 0.025 s at most (the deficit falls fastest in the first tenths of a second).
  Seen (`02_*`: an instant replay of the same moment, 44.0 to 45.2 s, the chase camera 10 m behind car 6, at the
  game's speeds x1/8, x1 and x4 and, by the test word `softrate`, x0.5 and x2; then paused, four pictures 20 frames
  apart): before, the spray at x1/8 nearly gone, at x2 a pink wall over the screen
  and at x4 large clouds (the mean luminance of the region about the cars ahead, 0 to 255: 27, 66, 88, 147 and 92
  from x1/8 to x4), the pause's pictures different (the spray falling away, 54 then 31; the rain going on); after, the
  five speeds alike (74, 97, 82, 83 and 67: as much as the spray's own turbulence moves it from one picture to the next
  at x1, 77 to 108), the four pictures of the pause the same to the bit.
- **The colour.** The spray turned a little toward red. The user's word (27 November 2026): the red mist he saw behind
  the F1 he drove came, to his eye, from its rain light, and a lamp's red where it reaches is right: keep the tail
  lamps' red as it is, and check that a car without a lit lamp gives its mist no red. What was found: the kind 5 program read the quads' colour as it
  came, where `gfx.h`'s vertex colour is blue, green, red, alpha (D3DCOLOR's, as the meshes' programs read it,
  `.zyxw`): the splashes' and the spray's red and blue were swapped (`vk_prog_glsl.c` `sky_vertex_glsl`), a bluish daylight
  or night drawn warm on every car's mist, lamps or not, and a tail lamp's red drawn blue (checked by a build whose mist
  was given a pure red light: red on the screen now, blue before by the same reading); and the drops' phase function
  had its sign the other way (its glow about the point opposite the sun, a low sun's orange on the clouds seen with the
  sun behind the eye; a tail lamp's on the clouds seen from ahead of the car, its weakest seen from behind). Now the
  colour is read as `gfx.h` gives it and the phase's angle is the scattering's; the lamps' reach and strength are as
  they were (`spr_mist_light`): a tail lamp's red stays about it, glowing seen from behind, and a car whose lamps are
  not lit (`lights_lamps`: the cars whose headlights are shown) gives its mist no red. The rain light is not one of the
  lamps that light the mist (it is the car's own lit object, `spin.c` `LIGHT_RAIN`), before as now: its own red, seen
  through the mist, is unchanged. Seen (`03_*`: 4.5 m behind and beside a car's rear wheels): OWChallenge06's car 8, no
  lamp, at 13:00 and at 22:00: before, its mist warm by day (the trail's red less blue -1 to +3 against the sky's
  bluish grey) and orange at night; after, grey by day like the sky's light (-9 to -13), dark blue-grey at night, no
  red; F1 2000's car 2, its rain light lit, at 13:00: before, its mist pink-beige like every car's, about the rain
  light's own red glow; after, grey, the rain light's glow the same; a Panoz at 22:00 with its head and tail lamps on:
  before, an orange tint over the dark scene; after, none.
- **The particle.** A cloud of mist was a round Gaussian (the noise read over a few of its texels across the quad).
  Now it takes the wake's shear along the car's path (shear dispersion, Taylor 1953 and Aris 1956: the variance along
  the flow grows as 2 S^2 s2 T_L, S the shear rate of the wake's profile where the parcel is) and its way over the
  exposure (a cloud passing a still camera blurred along it as a drop is streaked, sharp to a camera panning after it),
  the quad laid along the two axes of that covariance; its edge is torn by the wake's eddies, its radius moved in and
  out by billows of its own size and their wisps (the sky's noise volume's Worley cells), its drops kept.

**Test words** (`main.c`): `softreplay=A,B,N,S,K` (the soft pieces' `softreplay=A,B,N`): the replay's command S held
while it plays (`replay.h` `REPLAY_*`: 4 slow motion, 5 play, 6 fast forward), then the replay paused and K pictures
(`replay_pNN.tga`) 20 frames apart; `softrate=X`: the instant replay's play at X times the real time
(`replay_test_rate`: speeds the game does not have, x0.5, x2).

**Cost** (PC, RTX 4090, the peloton of the replays' pictures, the chase camera 10 m behind car 6, the race's blocks with
the field's spray in the air and the window in front: a window without the focus sleeps as the game does, Inactive
Sleep Time; two runs each, before and after in turn; the `perf`, `prof sky rain` and `prof vk` lines): at 1,280 x 720
the drops 0.33 ms a frame of the drawing thread before, 0.42 ms after (7,900 and 8,500 parcels in the air, 1,580 and
1,750 quads: the water kept by the wheels of a small share, the stretched clouds' quads), the GPU 2.06 and 2.14 ms a
frame; at 1,920 x 1,080 the drops 0.58 and 0.61 ms (the splashes and the spray together 0.99 and 0.98 ms), the GPU
3.08 and 3.23 ms (a cloud of mist reads the noise twice, its billows and its wisps). Memory: 4 bytes more a parcel
(48 KB at 12,000).

**Checks.** The PC smoke at 0 and 2 workers: the `sim` lines identical to each other and to `log_ref_current.txt`
(3,320 lines); in the rain (`wsteps=0.88 wseed=7`): identical to `main`'s (the effects read the simulation only); the
harness 32/32 at float and double (walls -222.82 and -222.40); the Debug build's validation layer in the rain with the
peloton, an instant replay at x4 then paused: 0 errors, 0 warnings.

**What remains.**
- The share of the texture's water a tyre throws (`SPR_TEX_SHARE`, a quarter) is the one number without a measurement:
  a car's spray measured on a wet track (the visibility behind it, SAE J2245's contrast method) would set it.
- The wake: one shape for every car (a bluff body's, scaled by its model's box): an open-wheeler's rear wing and its
  upwash, a closed car's wheel arches (which hold its front wheels' spray), the vortices of a car's corners are not
  drawn as such; the drops do not wet the following car or the camera (the drops on the screen are the rain's).
- The mist is lit as a whole (single scattering, half its phase even); it casts no shadow and takes none from the sun's
  cascades or the clouds' map; its parcels are not sorted (they blend in the pool's order).
- A drop landing on the road ends there (no splash of its own); a parcel's ground is the plane of the road where it was
  thrown (a kerb or a step farther on is not read).
- The user's look at a wet race (the mist's density, the drops near the eye), at the trackside cameras and in the
  replays; the shear's stretch and the torn edge against pictures of real spray.
- In a paused replay the sky's clouds and lightning and the game's animations go on with the frames' time (the sky's
  own clock, not the scene's; nothing of it moved within the 60 frames of the test's pause).
- A replay played backward forgets the parcels at every frame (a step back): no spray while it runs backward.
- A rain light (`spin.c` `LIGHT_RAIN`, an F1's) does not light the mist, before as now: only the head and tail lamps of
  `lights_lamps` (the cars whose headlights are shown) do. The red the user saw behind his F1 was the colour's swap
  (every car's mist pink by day) about the rain light's own glow; a lit rain light as a lamp of the mist (a rear fog
  lamp's 150 to 300 cd, ECE R38: about 4.8 m of reach by the tail lamps' law) needs its place in the model (`spin.c`),
  and the user's choice.
- The Vita: none (`~Rain Splashes` 0).

## Standing water, puddles and aquaplaning (port choices)

24 November 2026. **This is not a feature of the game** (`spec_meteo` §16.4: its rain is a wetness of 0 to 1, a grip
blend without a depth of water; no string of the executable names a puddle, aquaplaning or a roof over the rain). The
user's wish: puddles where the track's relief holds water, a grip that changes with them, aquaplaning, and no rain
under the roofs. Four named choices, each at 0 the game's: `~Standing Water` (the map of the water, its value the
map's cell), `~Aquaplaning` (the tyre in it), `~Rain Shelter` (the roofs), `~Puddles` (drawn from the map since this
date; it was a fixed noise pattern, "Puddles, reflections, lamps in the rain and splashes (the port's own)"). The PC
has them all; the Vita none (its backend draws no puddle, and the map's build would cost it about 8 s a track, below).

**The map** (`water.c` `water_build`; `track_water.c` `water_load`, `water_quad`, `water_spot`, `water_roof_gather`; kept in
`<cache>/ground/<scene>.wtr` with a key made of the ground's own number, the cell and `WATER_VERSION`). Made once per
track from the game's own ground (the HAT just built), over the AIW's corridor: each waypoint's quad to its next, from
`wp_pos` across the widest of its road, far and collision widths plus 2 m (40 m at most) each side, a quad longer than
200 m (a jump of the path) left out, where quads overlap the nearest waypoint's; and a square about each pit stall (12
m a side) and garage spot (20 m), at its height. A cell (0.5 m on the PC, `~Standing Water`'s value) takes the ground
under its centre nearest the corridor's height (the AI wheels' query, from 3 m above it: a bridge over the track is
not the track) and whether its material holds water: a TDF block that sounds as a road or a kerb (`Sound=dry`, `wet`
or `rumble`; a block without the key sounds dry): asphalt and concrete. Grass, gravel, dirt and sand take the water
in. The cells are kept by tiles of 16 x 16, only those the corridor touches.
**Without the AIW's corridor** (30 November 2026, the user's request: the water on the tracks whose AIW has no lap;
`track_water.c` `water_next`, `water_path_on_ground`, `water_ground_quad`, `water_piece`). Metropolitan Express (a mod's
town of expressways, in an archive) had a map of its stalls' and garages' squares alone (4,942 cells), for two reasons
of its AIW, both read in the file: every link of its paths is written one point back (point i's previous i - 2, its
next i itself: 4,255 of its 4,266 points), and its paths lie 0.8 to 4 km from any triangle of the scene's ground but
at its stalls (an AIW of another layout). Two rules, nothing read from the track's name:
- a point of the path (`wp_bitfields` without its bit 1) linked to itself joins the file's following point when that
  one is a point of the path of the same branch within twice the AIW's `waypointspan` (10 m without it): the points of
  a path follow each other in the file. Of the 140 AIW installed here (the game's 39 and the mods', RallyWorld's 100,
  Metropolitan Express) only Metropolitan Express's has such points; every other AIW's points linked to themselves are
  off the path (its grid spots, its stalls' points: `wp_bitfields` 1), left as they were;
- when no quad of the AIW's path lies over the game's ground (the ground under its middle within 3 m of its height:
  no path, or a path of another scene), the map is made over the ground itself: the triangles of the game's ground (the
  HAT, its `HATTarget` meshes) whose terrain is paved (a road or a kerb of the TDF, the same rule as the cells'), each
  cell whose centre lies in one at the triangle's own height there, with the stalls' and garages' squares; where its
  triangles lie over each other more than 2 m apart (a road under a deck: the roofs' clearance) the cell is left out
  (the map holds one ground a cell, and either level kept there walled the other in: the deck's cells about the road
  under it made basins 3 m deep, the first met 1.4 m), so that the water leaves the map there as at its edge. Such a
  ground can be large (Metropolitan Express: 3.76 km2 of paved triangles, 15 million cells of 0.5 m): the map then takes
  cells 1.25 times as wide at a time until its tiles hold at most 4,194,304 cells (2^22: about 150 MB with `~Dry Line`'s
  surface, ten times Mills_Long's 409,036; `WATER_CELLS_MAX`). A track whose AIW gives its corridor keeps it, cell and
  all (the choice of the corridor is part of the cache's key).
Metropolitan Express now: 1,494,337 cells of 1.53 m (13,292 tiles, 87.6 MB), 26 ponds (2.78 m3 in all at most, most of
them 2 to 22 mm deep, two of a cell or two down to 1.1 m: pits between the levels left out), built in 6.4 s (its roofs 3.9 s: 21,003 meshes read again), the runoff, the puddles, the
dry line and the roofs over its streets; the load's "water:" line says which corridor it took and how many links it
joined. The game's tracks keep their maps (Mills_Long 409,036 cells, 55 ponds, as before). Its simulation changes with
the water under its cars (`~Aquaplaning`, `~Dry Line`): the harness and the smoke run on tracks with a corridor, the
same to the byte.
**The ponds of a map of the ground** (2 December 2026, the user's report: "White squares on a map of the ground, white
edges at the corridor's"; `water.c` `water_build`, `WaterBuildIn` `pond_max` and `ponds_off`; `track_water.c` `water_load`).
Its depressions are not all a road's sags:
- a depression deeper than 25.5 mm (`WATER_GROUND_POND_MM`, the deepest water the puddles' atlas tells) is the ground's
  mesh: two paved layers less than 2 m apart, a hole between triangles (Metropolitan Express: a cell 655 mm deep,
  another 1,141 mm); no pond there;
- with cells wider than the choice's (the ground too large for 2^22 cells) no pond at all: the drawing cuts a puddle
  at its pond's level over the four cells about a point (`vk_prog_glsl.c` `wt_above`), a square two cells wide (3 m at
  1.53 m), and such a cell spreads the road's relief over 2.3 m2, wider than the sags that would hold its puddles: the
  port does not know where on those roads the water would stand.
Its runoff (a wetter, glossier ground where the water gathers) and `~Dry Line`'s surface stay. Metropolitan Express
now: 1,505,855 cells of 1.53 m and no pond (the load's "water:" line: "its 26 depressions hold no pond"); in the rain
its cars no longer meet those ponds' water (`~Aquaplaning` over 435 m2 of its 3.5 km2, 2,778 L). A map of the ground at
the choice's cell (a smaller ground without a corridor) keeps its ponds up to 25.5 mm; a track whose AIW gives its
corridor keeps its map as it was (Brianza_JR the same 139 ponds, Bryce Canyon its one). `WATER_VERSION` 6 (the cache's
stats count the depressions left out); the replays' water records keep theirs (`WATER_RECORD_VERSION` 5: the same
layout, the map's hash guarding the ponds' numbers).
- **Depressions**: a priority flood (Barnes, Lehman and Mulla 2014, "Priority-Flood: an optimal depression-filling and
  watershed-labeling algorithm", Computers & Geosciences 62) from the outlets: every cell that does not hold water and
  the corridor's edge. A connected set of paved cells the flood raised to one level is a pond, kept when its deepest
  cell is deeper than the road's texture (below); its cells' depths under its spill, its spill (the cell it overflows
  at, toward the pond it overflows into, if any), its own catchment (the cells whose water runs into it and into no
  pond above it). No noise places the water: the relief does.
- **Runoff**: the area upstream of each cell (its specific area a, m), spread to the lower neighbours by their slopes
  (Freeman 1991, "Calculating catchment area with divergent flow based on a regular grid", Computers & Geosciences
  17, exponent 1.1), down the flood's tree on a flat; the depth of a kinematic sheet flow over dense asphalt, PAVDRN's
  (Anderson, Huebner, Reed, Warner and Henry 1998, NCHRP report 1-29; Huebner, Anderson, Warner and Reed 1997, as FDOT
  report BE570, 2020, gives it): y = [n a I / (36.1 S^0.5)]^0.6 mm (a in m, I the rain in mm/h, S the slope, at the
  least AASHTO's least grade 0.3 %), with Manning's n = 0.0823 N_R^-0.174 (N_R = a I / nu), that is y = 0.0297 (a
  I)^0.4956 S^-0.3. The game's ground has no drainage cross-fall of its own: Brianza_JR's paved cells' slopes are
  0.30 / 0.41 / 1.57 % (10, 50 and 90 %), a fifth of them at or below the least grade, so the sheet flow's depths over
  the texture would be its geometry's, not the track's. The map keeps each cell's excess of g = a^0.4956 S^-0.3 over
  the paved cells' median (where the slope, the flats and the gathering add to the film the game's wetness already
  stands for), and the drawing shows that much more water, capped at the texture's depth: a wetter, glossier ground,
  never standing water. The physics does not feel it (a film changes nothing beyond the game's wetness, below).
- **The road's texture**: a dense-graded asphalt's mean texture depth, 0.018 inch = 0.457 mm (FDOT BE570, table 15).
  Water within it lies between the asperities; above it (WFT, the water film thickness: the depth less the MTD) it
  stands over the road.

Measured (PC, 0.5 m, build of the map with its roofs, the first load; then from the cache):

| Track | Cells (paved, under a roof) | Ponds (area, volume full, deepest) | Map | Built (ground's queries, roofs) | From the cache |
|---|---|---|---|---|---|
| Brianza_JR | 296,503 (180,027, 11,258) | 139 (112.5 m², 0.99 m³, 32.7 mm) | 4,300 KiB | 150 to 192 ms (16 to 17, 74 to 78) | 4.4 to 4.6 ms |
| Montreal_GP | 447,771 (262,208, 16,403) | 8 (17.5 m², 0.01 m³, 3.7 mm) | 7,013 KiB | 202 ms (27, 40) | |
| S_Heights_Long | 154,815 (154,815, 24,083) | 3 (2.2 m², 0.00 m³, 4.7 mm) | 3,200 KiB | 144 ms (12, 73) | |
| RallyWorld's CrimsonRoad | 2,330,505 (1,104,285, 545,408) | 1 (0.5 m², 0.00 m³, 4.7 mm) | 43,105 KiB | 1,139 ms (196, 150) | |

Brianza holds its water in strips at the foot of the kerbs and in a few dips (its largest: 18.5 m², 7 mm, where the
lap's last corner meets the pit lane's branch; 7.5 m², 33 mm, on the hairpin's inside); Montreal, flat, a few shallow
ones (64 % of its paved cells at the least grade, the deepest 3.7 mm); CrimsonRoad, a mountain road (its paved cells'
median slope 6.7 %), drains (one pond). Sardian Heights' corridor, city streets between walls, is paved throughout.

**The session's water** (`water_restart`, `water_weather`, `water_eject_add`, `water_eject_apply`; `race_weather.c`
`water_session`, `water_tick`; the steps' thread, between the steps, never while the workers run).
- **The rain**: the weather's rain h (0 to 1) as I = 50 h^2.381 mm/h (`water_rain_mmh`). The game draws 4,096 sqrt(h)
  drops about the eye (`spec_meteo` §4.1); a rain's drops in the air number N0 / Lambda = 1,951 R^0.21 a cubic metre
  (Marshall and Palmer 1948, "The distribution of raindrops with size", J. Meteorology 5: N(D) = N0 e^(-Lambda D), N0
  = 8,000 m⁻³ mm⁻¹, Lambda = 4.1 R^-0.21 mm⁻¹), so sqrt(h) goes as R^0.21 and R as h^2.381; h = 1, the strongest
  the game makes, as 50 mm/h, where the Met Office's "violent" shower starts. Raining (h 0.40) 5.6 mm/h, Monsoon
  (0.80) 29 mm/h.
- **Filling** (the weather's update, once a second): each pond takes its own catchment's rain (I times its area times
  the second) and passes what overflows to the pond below it, in the flood's order. The runoff's drawing follows I.
- **Drying**: with the game's wetness off the path w_off (`weather.h`, its drying law): as w_off falls, every pond's
  volume falls in the same ratio; at w_off 0 none holds water (a dry track has no puddle); at a session's start or
  restart the ponds are full when w_off > 0, empty when it is 0. The path dries first in the game (w_on < w_off); the
  wheels clear the ponds on it (next).
- **The wheels**: each step, each wheel on the ground of every car (the player's, `race.c`, and the AI's, `ai_tick.c`
  `ai_tick`'s serial loop) throws out the water above the texture in its way, its tyre's width times the distance
  times that depth, from its pond: kept in a list and applied at the end of the step in the order the wheels came, so
  that no wheel of the step reads another's change (the result is the same for any number of workers). The rain
  fills the pond again: Brianza in the rain, the field crossing its ponds after the start takes them from 986 to 975
  litres, full again within ten seconds.
- **Read only elsewhere**: the physics reads the depth under a wheel (`water_depth`, the ponds' depth bilinear between
  the cells' centres; the AI's passes on the workers too: the map does not change while they run); the drawing reads a
  texture of it.
- **The replay** (`replay.h` `REPLAY_EV_WATER`, `race_weather.c` `rp_water_record`, `replay_water`): once a second, the ponds
  whose fill (a 255th of their volume) changed, each in 4 bytes (a check of the map first); a file played back starts
  with every pond empty and applies the records in order (again from the start on a seek backward); the runoff from
  the replayed rain. The instant replay shows the live water.

**The tyre in the water** (`~Aquaplaning`; `physics_multibody.c` `wheel_wetness`, `aqua_eval`, `mb_tyre`, `physics_ai.c` `ai_tyre`). Under each
wheel body's centre, the standing water y (mm):
- **within the texture** (y up to 0.457 mm): it wets the wheel's ground, its wetness raised to y / MTD (the game's full
  wetness once the texture is flooded): the game's own wet laws at that wheel, the tyre's `WetLatLong` and the ground's
  `WET`, its heating. A film changes nothing more: the game's wetness already stands for it.
- **above it** (WFT = y - MTD), dynamic hydroplaning. The critical speed of PAVDRN: under 2.4 mm of WFT 26.04
  WFT^-0.259 mph (WFT in inches), above 3.09 A with A = max(10.409 / WFT^0.06 + 3.507, (28.952 / WFT^0.06 - 7.817)
  MTD^0.14); it is Gallaway's (1979, "Pavement and geometric design criteria for minimizing hydroplaning", FHWA-RD-79-31)
  SD^0.04 P^0.3 (1 + TD)^0.06 A for a spin-down of 10 %, a tyre at 30 psi and a tread of 0.3 / 32 inch. The tyre's own
  pressure P (psi, its running pressure) and tread TD (32nds of an inch) by Gallaway's exponents: x (P / 30)^0.3 ((1 +
  TD) / 1.3)^0.06. A rain tyre (its compound's `WetWeather=1`) has a new tread of 10/32 inch (the commonest new
  tread) times its tread left; any other compound is a slick (TD 0). With `~Slicks In The Wet` (since 25 November 2026)
  every compound but a slick has that tread, a road tyre's too ("Slicks in the wet (port choice)"). For the reference tyre: 113 km/h at 1 mm of
  water, 96 at 1.5 mm, 77 at 3 mm, 75 at 5 mm, 72 at 10 mm.
- **The load the water bears**: the water's pressure in front of the footprint grows as the square of the speed and
  bears the whole load at the critical speed (Horne and Dreher 1963, "Phenomena of pneumatic tire hydroplaning", NASA
  TN D-2056): the share left on the ground, 1 - (v / v_p)^2 (v the wheel's speed over the ground), takes the tyre's
  grip down with it (partial hydroplaning), none at or past v_p (total).
- **The water's drag**: the water the tyre pushes away, 1/2 rho v^2 C_D b WFT, C_D 0.75 for an isolated tyre (the JAA's AMJ
  25X1591 for contaminated runways, as Giesberts and Gooden, "Precipitation drag of snow and standing water", ICAS 2000,
  give it: the displaced area the water's depth times the tyre's width), rho 1,000 kg/m³, b the tyre's `Width` (TBC),
  against the wheel's motion over the ground, at its contact. A wheel alone in a puddle pulls the car toward its side;
  the side force falls with the grip, and the self-aligning moment with it (the steering goes light).
- **The AI's body** (`ai_tyre`, `step_ai`) takes the same law at its four wheels: its Fmax times the share left on the
  ground and its grip at the wheel's wetness against the track's (the tyre's and the track's wet blends), and the same
  drag. It reads the water as the player's car does: under its wheels, never ahead.

Measured (the harness, `tools/simtest/sim.c` `aqua`: a straight paved road with puddles 6 m long across it, one every
20 m, full; the car at full throttle between them, off in the water, steering straight; PC's build):
- rTrainer (slicks), 5 mm: at 51.5 km/h the load left 0.42, Fmax 0.29 to 0.38 of the dry road's just before; at 62.6
  km/h 0.19 and 0.15 to 0.17; at 65.9 km/h 0.10 and 0.07 to 0.08; from 72.5 km/h none (v_p 70.1 km/h): total. The
  drag from 77 N to 143 N a wheel. At 1.5 mm v_p 89.7 km/h, Fmax 0.44 to 0.58 at 51.5 km/h.
- RallyWorld's FiaGT (its Samur safety car), 5 mm at 39.7 km/h: its dry Soft compound keeps 0.25 to 0.30 of its Fmax
  (v_p 65.8 km/h), its Wet Compound 0.58 to 0.66 (v_p 76.0 km/h; the wet grip and the tread); at 1.5 mm 0.30 to 0.37
  against 0.66 to 0.76 (v_p 84.3 and 97.3 km/h). Its left wheels alone in the water: the yaw rate rises from 0.011 to
  0.073 rad/s over four puddles at 40 to 60 km/h with the wheel straight (the pull), against 0.002 to 0.005 both sides
  in.
- Formula IS (a light open-wheeler), 5 mm both sides: at 45 to 50 km/h its rear keeps 4 % of its Fmax and the car
  spins as the throttle lifts (yaw rate up to 3 rad/s); on rain tyres the same at 45 km/h (v_p 74 km/h).
- The AI's body (rTrainer, 5 mm): Fmax 0.49 to 0.57 of the dry road's at 46.6 km/h, the same v_p 70.1 km/h.

**The AI over the race** (Brianza_JR, OWChallenge06, the player's car under the AI from 5 s, 9 AIs, 6 laps, weather
seed 7): Raining, the median lap 54.0 s with `~Aquaplaning` and without it, every car at the flag; Monsoon, 62.0 s
against 61.0 s, every car at the flag, one recovery with it (none without). The AI loses little: its line crosses
Brianza's ponds at the kerbs' feet. A port choice that made the AI read the water on its line (its corner speed at each
waypoint taking the share of the load the water leaves, never past v_p) was tried: Raining 56.0 s (it slowed for the
five waypoints it found), Monsoon 63.0 s; not kept, as nothing calls for it (what remains, below).

**The roofs** (`~Rain Shelter`; `track_water.c` `water_roof_material`, `water_roof_tri`, `water_roof_mesh`,
`water_roof_gather`; `water.c` `water_open`). Found with the map (then cached with it): every mesh the scene draws (not
the sky's, not a free object, a billboard, a moving or hidden one), its file read again as the ground's are, its
triangles in the world; an opaque material's only (neither the sky's, nor blended, nor alpha-tested by a stage's key):
the garages' and grandstands' roofs, the bridges' and footbridges' decks, a tunnel's ceiling, the covered pits. Not the
nets, the fences, the trees' leaves or the glass, which a picture's alpha cuts or which is transparent: the rain goes
through them (a tree drips all the same). A surface over a cell's centre 2 m or more above its ground and less than 60
m: the lowest is the cell's roof (2 m: higher than the barriers, walls, kerbs and tyre stacks a car runs beside, lower
than any installed garage, bridge or tunnel; a vertical face lies over no cell). Its height is kept to 5 cm. Not the
collision: many roofs have none (a footbridge's deck, a grandstand's roof), and the HAT has one height a place. Not a
depth map of the drawing from above: the simulation needs the roofs (its cells under a roof take no rain) at the
track's load, the same on every machine, and the drawing reads the same map. Brianza: 11,258 cells (the garages, the
two footbridges, the pit lane's boards); Sardian Heights: 24,083 (its tunnel, its bridges, its garages).
- **Every Track Detail** (11 December 2026): the roofs and the shade (`~Sun Drying`, below) come from every instance of
  the scene, whatever the profile's Track Detail. An instance the setting leaves out (its VisGroups outside the load
  mask) keeps, for the map alone, the meshes the scene would draw there, at their poses (`track_scn.c`
  `scn_water_mesh_line`, `scn_water_poses`, `scn_water_req`): never drawn, never in the collision, given back once the
  map is made. Before, the map was made at the Track Detail of the track's first load, and its cache kept it at every
  other one: at Low, the rain fell under Mills_Long's tents, grandstand and footbridges (104 meshes read against 310),
  and two players online whose first loads differed had different water, so a different grip. Mills_Long: the map's
  file is byte-identical at Track Detail 0 and 3 (before: 1,159,739 bytes differed). Its build takes 0.86 s at both
  (the roofs 105 ms; before, 58 ms at 0 and 110 ms at 3), once: then it comes from the cache. `WATER_VERSION` 7: every
  cached map is made again. A port bug found on the way: the ponds' list of tiles left two words unset in the cache's
  file (a tile a pond comes back to is counted twice and kept once); it is zeroed, so the file is the same at every
  build (`water.c`).
- **The water**: a cell under a roof takes no rain, holds no pond and has no runoff of its own (the water may run under
  it).
- **The drawing** (the PC's backend): no streak of `~Rain Streaks` under a roof (the streak's point in the world tested
  against the roof over its cell: rfpc's `SKY_SHELTER`, the sky's program); no splash, ring, puddle or spray (`sky.c`
  `splash_draw`, `sky_spray_car`; the wet look's `wt_open`); the ground dry to the eye, with a soft edge (the roof's
  share bilinear over a cell); `~Raindrops On Screen`: no new drop while the eye is under a roof (`sky.c`
  `g_s_open`), those on the screen dry and run off as in the open.
- **The game's wetness** is unchanged under a roof: the game has one wetness for the whole track (and one for the
  path); a garage's floor stays as wet as the track for the grip. A lower wetness there would be another choice.
- **Not done**: the rain's sound under a roof (the loop of `~Weather Sounds` plays the same).

**The drawing** (`~Puddles`; `track_water.c` `water_gpu_params`, the textures; `sky_weather.c` `sky_puddle_at`; `platforms/pc/src/vulkan/vk_prog.c`
`wt_at`, `pd_noise`, `sun_wet`, `proj_light_fragment_glsl`). Two textures: a table (a texel per tile of the map's box:
its slot in the atlas) and an atlas of 18 x 18 texel slots (a tile and its neighbours' border): R the water's depth in
tenths of a millimetre (25.5 mm at most), G the paved cells, B and A the roof's code (16 bits). Sent at the load, then
the tiles whose water changed (a few a second as the wheels and the rain change them; the whole atlas when many do).
The programs read the depth bilinear between the cells' centres: a puddle where it rises above the texture, its rim
moved by a fixed value noise of 0.35 m and 0.13 m (no table, no texture, not drawn from the session) by up to 0.25 mm
of depth either way: the relief places the water, the noise only roughens its rim (only a pond's: since 28 November
2026 no puddle where no pond holds water, the runoff staying in the texture; until then the runoff's full texel and the
noise made mirrors along every kerb, wall and barrier: "White puddles at the walls' feet, no reflection at the monitor,
the roads of a mod (28 November 2026)"). **The water's level** (26 November
2026, found while filming the trailer: a pond's water drawn as a plane that hid the lower ground about it from a low
camera, at Brianza's last corner, until a car threw the water out): the map's depth is the water over the ground it
read (the HAT's), and every surface facing up over a pond's cells took it, whatever its height: the kerb beside the 33
mm pond, drawn a few centimetres above that ground, took the pond's flat mirror across its width, a raised sheet of
water over the kerb and the road's edge beyond. The atlas's B and A now hold, on a pond's cells (a cell under a roof
holds none), its water's level from the map's base in 5 mm (`water_tile_texels`, from 0x8000; `GfxSunShadow.wroof[3]`
its unit); the programs (`wt_above`) take the highest level of the four cells about the pixel and draw the water only
as deep as it stands over the drawn surface, 1 cm allowed for the level's step and the drawn ground's own: a kerb or a
wall's foot above the level stays out of it, a surface under it shows the water. `sky_puddle_at` (the processor's
reader, by the map's cells) does not know the drawn surface's height. In a puddle the surface is flat
water (the world's up), darker, a mirror (`~Wet Reflections`), the lamps' glints and the beams (`~Beam Light`) on it as
on water; the runoff below the texture a wetter, glossier ground. The cars' spray (`~Rain Splashes`) is denser, taller
and wider when a wheel runs in standing water, with a burst of droplets at each such wheel (`water_car_wheels`). The
puddle's picture is the water the physics finds (the same map, the same depths), not another pattern.

**Pictures** (kept outside the repository, `captures/puddles/`, the program's own capture of its frame, 1,600 x 900, PC): the maps from
above (`map_*`, test word `watermap=H[,X,Z,R]`: grey the paved ground, green the ground that takes the water in,
orange stripes under a roof, blue the water by depth (deep blue the ponds, a faint tint the runoff), white the AIW's
lap, yellow its pit lane): Brianza_JR whole and four crops (the back straight's kerbs, the garages, a footbridge, the
two largest ponds), Montreal_GP, Sardian Heights, RallyWorld's CrimsonRoad. In the rain (`viewworld=` cameras at the
ponds of the map): Brianza's largest pond by day with `~Puddles` 1 and 0 (`10_`, `11_`), the back straight's kerbs
(`12_`, `13_`); at 22:00 with Panoz cars, headlights on, as the field crosses it (`20_` to `23_`). The roofs in a
monsoon: a Brianza garage from inside, the rain outside, none inside (`30_`; `31_` with `~Rain Shelter` 0); a
footbridge (`32_`, `33_`, `34_` the difference x 4); Sardian Heights' tunnel in the cockpit, a picture a second: the
streaks and the drops on the screen before, inside no streak, no splash and no new drop (the last ones drying), the rain
again after (`40_` to `45_`; `46_` to `51_` with
`~Rain Shelter` 0: the streaks and splashes inside). The physics (`physics/aqua_*`: each puddle crossed, per wheel)
and the AI's races (`physics/ai_races_*`); the replay: the litres of the session and of the file
(`replay_water_session_vs_file.txt`, `replay2_*`) and the largest pond seen from the same place in the session and
in the file played back (`60_` to `62_`).

**The port's choices** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Standing Water` | 0 | 0.5 | the map of the water the track holds and gathers (its cell, m), filled by the rain, dried with the track, emptied by the wheels; 0 none (the game's wetness alone) |
| `~Aquaplaning` | 0 | 1 | a wheel in the map's water: wetter in the texture's water, lifted and dragged above it; 0 the game's tyre |
| `~Rain Shelter` | 0 | 1 | no rain under the roofs found in the scene (the water, the streaks, the splashes, the wet look, the drops on the screen); 0 the rain everywhere, as the game |
| `~Puddles` | 0 | 1 | the map's water drawn (needs `~Standing Water`); 0 none |

**Determinism.** The map is made from the game's files alone, the same on every machine, and cached with a key; the
session's water changes only on the steps' thread between the steps (the weather's update, the end of a step), in a
fixed order; the AI's passes read it. The harness (no track, no map) 32 of 32 identical; the smoke dry and in a
monsoon identical byte for byte at 0 and 2 workers; with `~Aquaplaning` 0 the monsoon's smoke differs from step 1,260
(an AI car in a pond: the choice acts). The drawing reads the map and the weather and writes nothing.

**Cost** (PC). The map: above (150 to 200 ms at the first load of a track like Brianza, 1.1 s for a 20 km stage, then
5 ms from the cache; 4 to 7 MiB, 43 MiB for CrimsonRoad); its textures 2.1 MiB (Brianza), 3.3 MiB (Montreal), 21 MiB
(CrimsonRoad). In the session (`prof water:`): the weather's update and the wheels' water under 0.001 ms a frame
(about 27 wheels a step with the field), the tiles sent 0.001 ms a frame. The physics: a bilinear read under each
wheel each step. The smoke (headless, `prof:`, ms a frame): in a monsoon the player 0.080, the AI 0.140, with the four
choices at their PC values and at 0 alike; dry 0.080 and 0.135, `log_ref_current.txt` 0.113 and 0.173 (another day's
run: no rise). The GPU (1,600 x 900, 8 samples, the camera at Brianza's largest pond in a monsoon): 1.23 to 1.30 ms a
frame, 1.17 to 1.25 ms with the four choices at 0 (about +0.05 ms: the map's reads in the wet look and the rain). The Vita (not built: its column is 0): its processor runs the build about 51 times slower than the
PC's (the solver's measure, "Simulation spread over several threads"): about 8 s for Brianza at 0.5 m, 2 s at 1 m (and
1.1 MiB), at each new track.

**Checks** (24 November 2026, base c73bcf1 / rfpc ac9c8a0):
- the harness float and PC: 32 of 32 identical to `refs_base` and `refs_pc` (`sim wall` −222.82 and −222.40);
- the PC smoke dry at 0 and 2 workers identical byte for byte, and to `log_ref_current.txt` (3,320 `sim` lines); in a
  monsoon (`weather=3 wseed=7`) at 0 and 2 workers identical;
- `simscan`: the parallel passes (`phys_ai_ahead`, `ahead_item`, `walk_item`) read the map (`g_w`, `water_depth`) and
  the choices' flags set at the load, write nothing new (the ground queries' counters, unchanged), draw nothing;
- `check_build.py`: 92 sources, none failed; `simreal_check.py`: 657 constants, 0 differ; `doc_refs.py` (rfvita and
  rfpc): no broken reference;
- the replay (`replaytest replayscan`, Raining): the ponds' litres of the file played back the session's at each
  record (986.4 L, the field's crossing 970.6 L in the file at 30 s, 974.7 L in the session at 31.5 s), and again after
  a seek backward;
- the PC and the VPK build without a warning; the Debug build's validation layer in a monsoon (puddles, roofs, the
  headlights at night): 0 errors, 0 warnings (Brianza_JR at 22:00 in a monsoon, Panoz cars with their headlights,
  356 s from the cockpit: the puddles, the footbridges' roofs, the beams on the water).

**What remains.**
- The AI reads the water under its wheels only; it slows for a puddle only by what its tyres feel. Reading it ahead
  (tried, above) is not needed on the installed tracks; a track with deep water on the racing line would call for it.
- Past v_p the drag is the displacement's alone (no planing drag); a rear tyre in its front tyre's cleared path is
  not drier (each wheel reads the map; the AMJ gives factors for trailing tyres closer than two widths, not taken).
- The roofs come only over the map: a TV camera off the corridor under a grandstand's roof still sees the rain; a
  path of the AIW through a mountain (CrimsonRoad's link from the finish back to the start) is marked as under a roof,
  harmless (no car, no camera there), and its cells take memory (half of CrimsonRoad's 43 MiB).
- Walls and kerbs drawn higher than the HAT's ground: a pond at a kerb's foot can lie partly under the kerb's mesh
  (since 26 November 2026 the kerb stays out of the water, the drawing above; the physics' water is the map's).
- The instant replay shows the live water, not the recorded one. In the replay studio's small view a puddle mirrors
  the studio's panels (`~Wet Reflections` reads the whole last frame's picture), as the wet road did before.
- The rain's sound under a roof; the grip's wetness under a roof (the game's, unchanged).
- A few of the nearest streaks can show at the top of the picture under a roof (seen once in a garage, three faint
  streaks against dozens with the choice at 0).
- A light open-wheeler (Formula IS) spins as it lifts in 5 mm of water at 45 km/h, its rear axle keeping 4 % of its
  grip: what the laws give; to check against a driver's feel.
- The Vita: none of it.

**To ask the user**: a drive through Brianza_JR's last corner (the largest pond, 18.5 m²) and the back straight's
kerbs in Raining then Monsoon, with slicks then rain tyres, steering straight then on the line: the pull, the light
steering, the speed at which the car lets go; Sardian Heights' tunnel and Brianza's garages in a monsoon from the
cockpit and the TV cameras (the rain stopping, the drops running off, the floor dry); the same with `~Aquaplaning` 0
and `~Rain Shelter` 0 in `rfvita_options.ini` to feel the difference.

## Slicks in the wet (port choice)

25 November 2026. **This is not the game's** (`spec_meteo` §16.1: its tyre blends `DryLatLong` to `WetLatLong` by the
wetness whatever the tyre, `spec_pneu_joueur` §3.8, `spec_ia_pneus` §3.4). The user's wish: a slick stays the same on a
dry track, but in the wet it no longer grips as the game's slick does; without a tread to drain the water it loses much
of its grip, the more water there is and the faster it goes; a rain tyre grips in the wet, and on the dry it is not as
good as a slick. **The user's first rule: on a dry track no existing tyre changes**, the choice on or off. One named
choice, `~Slicks In The Wet` (`port.h`; 0 the game's tyre).

**Why.** Many authors gave their slicks a `WetLatLong` close to their dry grip: ISI's SRGP Race compounds (Hammer 0.898,
Howston 0.890, ZR 0.872 of their `DryLatLong`), the Rhez 2005's Race (0.807), the rTrainer's Slicks (1.000), the F1 2000
mod's Soft and Hard (1.001 and 1.029). With the game's blend such a slick grips in the rain almost as on the dry, so a
realistic rain tyre is never quicker: the game's AI fits its `Wet Compound` by its name at w_on ≥ 0.25 (`spec_meteo`
§6.1), then `~AI Weather Tyre Stops` sends it back to its slicks at its next stop, rain or monsoon (measured below,
the choice at 0: the SRGP field "stays out on Wet Compound, wants Race", and a car that stops for another reason has its
Race fitted at w_on 0.80).

**The rule** (`physics_files.c` `phys_slick_share`, `slick_wet`, `slick_ground`, `physics_tyres.c` `tyre_eval`, `physics_ai.c` `ai_tyre`, `physics_multibody.c` `slick_ai_ratio`,
`phys_ai_slick_tables`, `phys_slick_table_ratio`; `ai.c` `perf_slick`, `wx_grip`). A slick on a paved ground in the wet
keeps, of its dry grip, the share a smooth tyre keeps of a treaded one's on wet asphalt at its speed, never more than its
own `WetLatLong`; the road's water x blends it in (since 14 December 2026, "The road's water x" below; from 25 November
the wetness w did, as the game blends `WetLatLong`):
- the player's tyre: μ = p (Dry − x (Dry − min(Wet, Dry k(v)))) on each axis, x the road's water at the wheel's wetness
  w (the game's, with the water of `~Standing Water` in the texture), v the hub's speed over the ground;
- the AI's tyre: its grip factor (its blend D + (H − D) w, `spec_ia_pneus` §3.4) times (D + (min(H, D k(v)) − D) x) / (D
  + (H − D) w), v the contact's speed, w the wetness its grip factor was set with (or the water's, deeper), x the road's
  water at w;
- the AI's tables: their capacities read at a speed (the corner speed, the braking, the drive, the curvature table)
  times the same ratio at that speed, from the wheels' grips, the wetness the tables were built with and the road's
  water then: the AI drives for the grip its tyre has (it brakes earlier and corners slower: it does not plan with a
  grip its tyre lacks);
- `~AI Weather Tyre Stops`: a slick's AI grip at the car's lap's mean speed (track length over its last lap) and the
  road's water at the wetness it weighs;
- `~Aquaplaning`: every compound but a slick has a tread (a road tyre's new tread is as deep as a rain tyre's, 10/32
  inch); with the choice at 0 only a `WetWeather=1` compound has one, as before.
Only on a paved ground (a TDF block that sounds dry, wet or rumble: asphalt, concrete, kerbs; the materials
`~Standing Water` fills) or none (the game's grip 1): the measurements are on asphalt; grass, gravel and dirt keep the
game's wet grip.

**The road's water x** (`physics_files.c` `phys_slick_film`, `phys_slick_water`; 14 December 2026, the user's request: a
slick kept too much of its grip in the rain). Gallaway's pairs were run under the rain simulator with the pads'
texture already full, less than 1 mm of water over it: k(v) is the share on a road whose texture is full. Where the
texture holds less water the asperities stand dry above it and a smooth tyre loses less; on a dry road it loses nothing.
The share is taken in proportion to the water: x, the water in the road's texture over the texture's depth
(`WATER_MTD_MM`, 0.457 mm, the port's dense asphalt), from 0 on a dry road to 1 once the texture is full, and k(v) whole
from there on. The water is the deeper of two:
- the wheel's wetness w as the port counts it in the texture (w × MTD, `water.h`): the track drying after the rain, and,
  with `~Standing Water`, a pond's water raising the wheel's w;
- the sheet flow the rain h keeps on a reference track (`water.c` `water_film_mean_mm`): PAVDRN's depth y = K (a
  I)^0.4956 S^-0.3 (`water.h`; I = 50 h^2.381 mm/h, `water_rain_mmh`) averaged over the drained width L (its integral
  over the width: y(L) / 1.4956), on a track built to the bounds of the FIA's circuit rules: 12 m wide (FIA
  International Sporting Code, Appendix O, 2023, art. 7.3: a track width of at least 12 m) and drained across that whole
  width at a cross-fall of 1.5 % (art. 7.5: a cross-fall not less than 1.5 %, between the two edges of the track or from
  its centreline to an edge).

That track's texture is full from h = 0.334 on (3.7 mm/h: the game's Raining, 0.4, and every heavier rain); a rain of h
0.1 (0.2 mm/h) fills a quarter of it (x 0.24), h 0.2 (1.1 mm/h) a little more than half (x 0.55). Why a reference track
and not the runoff `~Standing Water` draws: the game's ground has no drainage cross-fall of its own (Brianza_JR's paved
cells, a median slope of 0.4 %), and the depths its geometry would give are not its track's ("Standing water, puddles
and aquaplaning (port choices)"); the reference stands for a track as the rules build it, the same on every track, with
no map. The rule is written once (`phys_slick_water`) and read by the player's tyre, the AI's tyre, its tables and the
weather stops; when the rain stops x is w again, the rule as it was. The weather's rain reaches it with the rest of the
weather (`phys_set_weather`, between the steps: the AI's passes only read it). Measured on the bench (the player's tyre
as the port computes it, 4 kN, the peak of its lateral force over its dry one, the road's own loss left out; rain h =
w):

| SRGP Hammer, Race (WetLatLong 0.90 of its DryLatLong) | x | 30 km/h: w's blend → x's | 100 km/h: w's blend → x's |
|---|---|---|---|
| w = h = 0.10 | 0.24 | 0.981 → 0.955 | 0.950 → 0.879 |
| w = h = 0.36 | 1.00 | 0.933 → 0.813 | 0.819 → 0.496 |
| w = h = 0.70 | 1.00 | 0.869 → 0.813 | 0.647 → 0.496 |
| w = h = 1.00 | 1.00 | 0.813 → 0.813 | 0.496 → 0.496 |

A slick whose own `WetLatLong` is below the share keeps that one, by the same x. The rain tyres and the road tyres do not
change (their grip at the same points identical to the hundredth before and after), nor anything on the dry (x is read
only on a wet wheel). The AI's grip is its blend at w times the ratio: at each point above it is the player's share.

**The share k(v)**, measured: Gallaway, Rose, Scott and Schiller 1974, "Influence of water depths on friction properties
of various pavement types", Texas Transportation Institute research report 138-6 (Texas Highway Department and FHWA),
tables 3-6, 3-8, 3-10 and 3-16. A locked-wheel skid trailer (ASTM E 274) under a rain simulator at 20, 40 and 60 mph,
the same tyres bald and with a full tread: the ASTM E-249 skid tyre (no tread and 10/32 inch) and a Goodyear Wide Oval
F70-14 (0 to 2/32 and 6 to 9/32 inch), at 32 psi, on the four hot-mix asphalt pads of the Texas A&M Research Annex
(texture depths 0.012, 0.026, 0.031 and 0.032 inch: 0.30 to 0.81 mm, the port's dense asphalt's 0.457 mm among them).
The pairs with less than 1 mm of water over the texture (15: the road wet without standing water to speak of, what the
game's wetness stands for), the smooth tyre's skid number over the treaded one's:

| Speed | 20 mph (32.2 km/h) | 40 mph (64.4 km/h) | 60 mph (96.6 km/h) |
|---|---|---|---|
| Smooth over treaded, mean of the 15 pairs (standard deviation, extremes) | 0.813 (0.080, 0.69 to 0.95) | 0.572 (0.103, 0.33 to 0.67) | 0.496 (0.112, 0.26 to 0.65) |
| The treaded tyre's skid number, mean of the same pairs (all 44 pairs) | 55 (55) | 43 (43) | 28 (28) |

Between the speeds measured k(v) is interpolated, outside them held (no extrapolation): 0.813 below 32 km/h, 0.496
above 97 km/h. The 29 pairs with 1 to 3.6 mm of water give 0.83 / 0.54 / 0.58: past 40 mph the treaded tyre too starts
to plane, which `~Aquaplaning` takes with each tyre's tread. The same physics, measured elsewhere: on wet concrete,
circumferential grooves cut into smooth aircraft tyres raised their braking friction most at the higher speeds, while the
dry friction hardly depended on the tread (Horne and Leland 1962, NASA TN D-1376; smooth treads 0.14 to 0.175 at 50
knots, 0.06 to 0.085 at 100); a thin film on a smooth surface is enough for viscous hydroplaning, down to low speeds, and
a surface's texture drains it (Horne, Yager and Taylor 1968, NASA TN D-4406); the dynamic hydroplaning is `~Aquaplaning`'s
(Horne and Dreher 1963, NASA TN D-2056; Gallaway 1979).

**The treaded tyre** in the same conditions loses grip with speed too (its skid number 55, 43 and 28 at 20, 40 and 60
mph above): the game's treaded tyres (road and rain compounds) keep the game's wet grip, without a speed term (the
user's wish: only the slick changes). The reference of the share is the treaded tyre of the same rubber with its dry
grip on a wet road but for the road's own loss: the TDF's `Wet` on every tyre, which ISI's TBC note says comes on top of
the tyre's terms (its example: a rain tyre with a wet grip of 1.35 for a dry one of 1.30).

**Which compound is a slick** (`physics_files.c` `compound_slick`, read with the TBC). The TBC has no key for a tread, and no
number tells a slick from a road tyre: the stock cars' Street, Sport and race compounds share their slip peaks (the
SRGP Race's `LatPeak` 0.285 at high load, the Street's 0.285), temperatures (ZR's Street and Race both 101 °C), wear rates
(Hammer's Street and Race both 2.4e-7) and wet / dry ratios (Street 0.89 to 1.14, slicks 0.41 to 1.03); ZR's Street and
Race differ in their grip alone. What the files do say: the game's own marks of a rain tyre, `WetWeather=1` (the pit
menu's, `spec_meteo` §7.1) and the names its AI takes for rain (`Intermediate Compound`, `Wet Compound`, `Monsoon
Compound`, `spec_stands` §3.3), and the compound's name, the one the player reads in the garage. A compound is a slick
unless one of them marks it as treaded: `WetWeather=1`, a rain name of the game, or a word of a treaded tyre within its
name, any case: for rain `wet`, `rain`, `inter`, `monsoon` (and `pluie`, `lluvia`, `pioggia`, `regen`), for the road
`street`, `road`, `sport`, `radial`, `touring`, `semi` (semi-slick), `season` (all-season), `winter`, `snow`, `rally`, for
loose surfaces `gravel`, `dirt`, `mud`, `terrain`, `offroad` (and `tierra`, `terre`, `sterrato`, `schotter`), and `tread`.
No car, file or mod is named. The installed content (TBCs of `GameData\Vehicles`, the log's `ai vehicle` lines give
each car's): 41 compound names read as slicks (Soft, Medium, Hard and their kinds, Dry, Race, Slick, Slicks, Slick Tires,
the Esperante's D1 to D5, Qualifying, the RallyWorld's Asphalt and Asfalt, ASFALTO, AVON, Pirelli, Hillclimb, Biasply),
23 as treaded (Street, BF Goodrich / Michelin / Pirelli Street, Sport, Sports, Sport Asphalt, Sport Gravel, Pirelli
Semi-slicks, Gravel and Gravel Tires, TIERRA, G. Tierra, RallyRaid Tyres, Rallycross tires, All Terrain, the F1 2000
mod's Full Wet, Intermediate and Wet, FBMW07's Wet), 3 as rain by the game's names (RallyWorld's safety car).
**Limits**: a name says what the author called the tyre. A race slick named with such a word keeps the game's wet grip
(the Panoz GTR-1's `Sports`, whose upgrade says "Racing slick tires": the safe side, nothing changes); a treaded tyre
named without one is taken for a slick (RallyWorld's tarmac rally tyres `Asphalt` and `ASFALTO`, treaded in reality, and
the AE86 mod's `Biasply`); a name in another language than those words is not read. The modders' guide
(`docs/MODDING_RAIN_TYRES.md`) says what to declare.

**What a slick keeps in full wet** (w = 1; the TBC's own ratio when it is the lower):

| Compound (its WetLatLong / DryLatLong) | 32 km/h | 64 km/h | 97 km/h and above |
|---|---|---|---|
| rTrainer Slicks (1.000), F1 2000 Soft (1.001), SRGP Race (0.87 to 0.90), Rhez 2005 Race (0.807) | 0.81 | 0.57 | 0.50 |
| rF3 Dry (0.701), NSC06 Dry (0.56 to 0.68) | 0.70; 0.56 to 0.68 | 0.57; 0.56 to 0.57 | 0.50 |
| Panoz GT1 and GT2 (0.59 to 0.61), Esperante GTS (0.62) | 0.59 to 0.62 | 0.57 | 0.50 |
| Formula IS (0.41) | 0.41 (the TBC's, unchanged) | 0.41 | 0.41 |
| rTrainer Street (1.000), Esperante Street (0.89), a rain compound | treaded: the TBC's, unchanged | | |

**The values** (`port.h`): PC 1 and Vita 1. A rule of the simulation the user asked for, the same on both machines so
that a car drives alike on both; it needs no map (the game's wetness and rain, `~Standing Water`'s water when there is
one) and
costs a few multiplications a wheel and a table read, only in the wet with a slick (the AI's `prof:` cost in an rTrainer
race in Raining 0.23 to 0.24 ms a frame with it, 0.22 to 0.23 without; none on the dry, where the code is not entered).

**The dry does not change** (the user's first rule). Every new branch is entered only with a wetness above 0 (the
player's wheel, the AI's grip factor, the tables' and the weather choice's wetness); on the dry the code runs the
game's expressions as before, and the factors the tables multiply in are 1.0 exactly. Proved: for every car tested, a
race on the dry with the choice at 1 and at 0 gives `sim` lines identical byte for byte, and the same lap times (below);
the smoke on the dry is identical to `log_ref_current.txt`; the harness 32 of 32 identical.

**The stock cars' rain tyres** (the port's installer adds a `Wet Compound` to the stock cars' TBCs in the copy it makes,
made from each car's dry compound by the rules, never by hand, PC manual "Rain tyres in the copy"; the mods get none
by themselves: their authors add theirs, the guide says how, or the player makes one in his copy with the launcher's
tyres manager, PC manual "The tyres manager"):
`DryLatLong` = the slick's x 0.6^(1/3) = 0.843 (a full-wet tread keeps at most 60 % of land, FIA F1 Technical
Regulations of the grooved era art. 12.6.5, and rubber friction falls as the pressure to the -1/3, Schallamach 1952),
`WetLatLong` = its `DryLatLong`. They agree with the rule: on the dry 0.843 of the slick's grip (the dry runs below: 4.7
to 6.5 % slower, Pirelli's 6 % for intermediates on a dry track); in full wet 0.843 against the slick's 0.50 to 0.81 (the
treaded tyre over the smooth one in Gallaway's pairs: 1.23 to 2.0); the two cross at w = (1 − 0.843) / (1 − k): 0.31 at
the 97 km/h and more of Brianza's laps, near the 0.25 at which the game's AI fits rain tyres. Nothing in them was
changed. The installed rain compounds of the mods: RallyWorld's safety car's (Intermediate, Wet and Monsoon Compound)
have 0.90, 0.87 and 0.87 of its Soft Compound's dry grip, FBMW07's `Wet` (its `WetWeather` commented out) 0.86 to 0.89 of
its slicks': weaker on the dry, as they should be. The F1 2000 mod's `Full Wet`, `Intermediate` and `Wet` (separate TBCs
its HDV does not name) have a `DryLatLong` of 2.13, as high as its Soft's 2.108 and above its Hard's 2.051: as good as a
slick on the dry. Left as it is (the port never changes a mod), and reported here.

**Measured** (PC, the AI's races at Brianza_JR: `race drive log steps=1 nopad seed=7 rfm=<series> track=Brianza_JR
veh=<car> weather=0|2|3 laps=6 opponents=11 cmd=Toggle_AI_Control@5 simlog`, the choice at 1 and at 0 in the profile's
`rfvita_options.ini`; test series made of the stock rFm with only their vehicle filter changed, the player's car a
player-only Hammer where the class is AI-only, handed to the AI at 5 s and left out; three test roots of the
installation's folders: the stock cars as they are, the stock cars with the rain compound the port's installer will add,
and the same with that compound named `Dry`, the name the game's AI fits on a dry track). The median of the laps without
a stop, s, and against the dry slick; Raining w 0.40, Monsoon w 0.80; slick 0 → 1: the choice at 0, then at 1; the rain
tyre's at 1 (at 0 the same to a few hundredths but for the field's traffic):

| Car (compound; its WetLatLong / DryLatLong) | Dry, slick | Dry, rain tyre | Raining, slick 0 → 1 | Raining, rain tyre | Monsoon, slick 0 → 1 | Monsoon, rain tyre |
|---|---|---|---|---|---|---|
| rTrainer (Slicks 1.00) | 59.22 | 62.56 (+5.6 %) | 60.33 (+1.9 %) → 64.39 (+8.7 %) | 62.89 (+6.2 %) | 62.19 (+5.0 %) → 72.62 (+22.6 %) | 65.39 (+10.4 %) |
| SRGP Hammer (Race 0.90) | 55.30 | 57.98 (+4.8 %) | 57.15 (+3.3 %) → 60.66 (+9.7 %) | 59.42 (+7.4 %) | 60.51 (+9.4 %) → 70.67 (+27.8 %) | 62.44 (+12.9 %) |
| SRGP Howston (Race 0.89) | 55.50 | 58.10 (+4.7 %) | 56.93 (+2.6 %) → 60.05 (+8.2 %) | 59.11 (+6.5 %) | 60.11 (+8.3 %) → 70.71 (+27.4 %) | 61.97 (+11.7 %) |
| SRGP ZR (Race 0.87) | 55.70 | 58.70 (+5.4 %) | 58.22 (+4.5 %) → 61.58 (+10.6 %) | 60.56 (+8.7 %) | 63.07 (+13.2 %) → 76.38 (+37.1 %) | 64.22 (+15.3 %) |
| Rhez 2005 GT1 (Race 0.81) | 61.41 | 64.69 (+5.3 %) | 64.50 (+5.0 %) → 69.11 (+12.5 %) | 66.94 (+9.0 %) | 75.53 (+23.0 %) → 89.71 (+46.1 %) | 74.19 (+20.8 %) |
| Panoz GTR-1 1997/1998 (Hard 0.60) | 49.07 | 52.27 (+6.5 %) | 53.66 (+9.3 %) → 54.85 (+11.8 %) | 53.09 (+8.2 %) | 63.84 (+30.1 %) → 66.67 (+35.9 %) | 56.73 (+15.6 %) |
| Panoz GT2 2006/2007 (Hard 0.61) | 52.02 | 54.30 (+4.4 %) | 56.63 (+8.9 %) → 57.91 (+11.3 %) | 55.62 (+6.9 %) | 63.69 (+22.4 %) → 66.16 (+27.2 %) | 58.20 (+11.9 %) |
| rF3 (Dry 0.70) | 50.91 | 53.20 (+4.5 %) | 54.30 (+6.7 %) → 56.00 (+10.0 %) | 54.64 (+7.3 %) | 61.22 (+20.3 %) → 66.00 (+29.6 %) | 57.30 (+12.6 %) |
| Formula IS (Super Soft 0.41: unchanged) | 38.86 | 41.07 (+5.7 %) | 44.08 (+13.4 %) → 44.17 (+13.7 %) | 43.25 (+11.3 %) | chaos both ways (41 and 60 recoveries) | 45.43 (+16.9 %) |
| F1 2000 mod, slicks only (Soft 1.00) | 39.64 | none | 40.75 (+2.8 %) → 45.02 (+13.6 %) | none | 42.55 (+7.3 %) → 61.62 (+55.4 %) | none |
| FBMW07 mod, slicks only to the AI (Hard 0.94) | 38.37 | none | 39.79 (+3.7 %) → 43.14 (+12.4 %) | none | 45.31 (+18.1 %) → 66.68 (+73.8 %) | none |
| rTrainer Street (road, 1.00: treaded) | 64.12 | none | 65.50 → 65.50 | none | 67.38 → 67.62 | none |
| Esperante (BF Goodrich Street, road, 0.89: treaded) | 63.11 | none | 65.22 → 65.11 | none | 69.75 → 69.75 | none |

These races were run on 25 November 2026, the share blended in by the wetness. With the road's water (14 December
2026, "The road's water x" above) a slick's tyre in Raining and in Monsoon (rains that fill the texture) keeps k(v)
whole: 0.50 of its dry grip at 97 km/h and more, where the wetness's blend left it 0.80 and 0.60; the races were not run
again.

- **The dry**: for each of the fifteen fields (the nine test series, and the six stock ones again with their rain
  compound in the TBC) the race at 1 and at 0 gives `sim` lines identical byte for byte (17,988 lines each, to step
  89,940) and the same laps to the hundredth. The rain tyres on the dry, unchanged by the choice: 4.4 to 6.5 % slower
  than the slick (Pirelli's figure for intermediates on a dry track, 5 to 6 s on a lap of 1 min 30 s: 5.6 to 6.7 %).
- **The slicks in the wet**: at 0, the SRGP, Rhez 2005 and rTrainer slicks are 1.9 to 5.0 % slower in Raining and 5.0 to
  23 % in Monsoon, quicker than their own rain tyre but for the Rhez in Monsoon (the game's numbers); at 1, 8.2 to 12.5
  % and 22.6 to 46 %, slower than the rain tyre in every case, which is then 1.6 to 4.1 % quicker in Raining and 11 to 21
  % in Monsoon (the eight fields with one). The slicks the TBC already made weaker (Panoz 0.60, rF3 0.70) lose a little
  more at speed (+2.4 to +3.3 points in Raining, +4.8 to +9.3 in Monsoon); the Formula IS's 0.41 is lower than the
  share and does not change. In Monsoon (w 0.80) a slick keeps 0.60 to 0.66 of its dry grip at 64 to 97 km/h and more,
  the rain tyre 0.843 of the slick's: by the square root of the grip, 13 to 19 % of lap time, measured 11 to 21 %.
- **The road tyres** keep the game's wet grip (rTrainer Street, the Esperante's: their laps at 0 and 1 the same in
  Raining; in Monsoon the rTrainer Street 0.4 % slower at 1, its tread now counted against aquaplaning in the ponds).
- **The AI's stops** (`~AI Weather Tyre Stops`, `wxtyre:` lines). At 0, on their rain tyres in the rain, the rTrainer,
  SRGP, Rhez and rF3 fields want their slicks back ("stays out on Wet Compound ... wants Race": 61 to 66 lines a race,
  the stop not paying over 6 laps) and a car that stops for another reason has them fitted: an SRGP car at w_on 0.40 and
  another at 0.80, three cars of the Rhez and Panoz GTR-1 field at 0.80. At 1: none of it (0 lines). The player's car under the AI, on its slick,
  asks for the rain tyre in Monsoon (Formula IS, rF3) at 0 and at 1. The slicks-only fields (F1 2000, FBMW07, and the
  road cars) make no weather stop.
- **The slicks-only fields** are slow and keep racing: every car of the F1 2000 field running to the flag in Monsoon, no
  retirement; 13 recoveries over the race at 1 (none at 0), 4 with `~Aquaplaning` at 0: most of them are a slick in
  Brianza's ponds, which the AI reads only under its wheels ("Standing water, puddles and aquaplaning (port choices)",
  what remains). The game's own Formula IS on its slick (0.41) has 41 recoveries in Monsoon at 0.
- **A changing weather** (`weather=6 wseed=893 timescale=3`, 30 laps: dry, then rain from the second lap, w_on up to
  0.57 around the tenth, the rain stopping at the fourteenth and the racing line dry again near the end): at 1 the rTrainer and SRGP fields ask for their rain tyres at
  laps 3 to 5 (w_on 0.345 to 0.43; 0.9 to 2.2 s a lap at most against stops of 17 to 24 s), all 11 changed once (two
  through a shared stall's lap, one at a stop for another reason), and keep them to the flag: their slicks win again
  below w_on 0.31, from lap 18, where the stop no longer pays (123 to 126 `stays out` lines). One change, no way back:
  no round trip. At 0 nobody stops (the TBC's slick grips more at any wetness) and the race on slicks is 5.5 to 6.1 %
  shorter (1,824 s against 1,936 s for the rTrainer, 1,725 against 1,819 s for the SRGP). The F1 2000 mod, slicks only:
  no stop either way, 1,405 s against 1,271 s (+10.5 %), 5 recoveries at 1 (none at 0), no retirement.
- **0 and 2 workers**: the smoke in a monsoon (`weather=3 wseed=7`, OWChallenge06) identical byte for byte; at 0 it is
  `main`'s byte for byte, at 1 it departs at step 900 (an rF3 on its `Dry` slick in the wet). The dry smoke identical to
  `log_ref_current.txt` at 0 and 2 workers.
- **Cost**: the AI's `prof:` line in the rain with slicks 0.23 to 0.24 ms a frame at 1 against 0.22 to 0.23 at 0
  (rTrainer, Raining); the monsoon smoke 0.20 to 0.22 both ways; nothing on the dry.

**Checks** (25 November 2026, base `b59b4d0`): the harness float and PC 32 of 32 identical to `refs_base` and `refs_pc`
(`sim wall` −222.82 and −222.40; its new `SLICK=0` sets the choice to the game's); the PC smoke on the dry at 0 and 2
workers identical byte for byte and to `log_ref_current.txt`, in a monsoon at 0 and 2 workers identical, at 0 `main`'s
byte for byte; `simscan`: the AI's parallel passes (`phys_ai_ahead`, `ahead_item`, `walk_item`) write nothing and read
the choice's flag set at the load and the share's two constant tables, no `game_rand()`; `check_build.py` 92 sources,
none failed; `simreal_check.py` 657 constants, 0 differ; `doc_refs.py` no broken reference; the PC and the VPK build
without a warning.

**Measurements** (kept with the project's captures, outside the repository: the races' tables and logs, the `wxtyre`
lines, the classification of the installed compounds, the source's 44 pairs).

**What remains.**
- The share is measured locked (a skid trailer's sliding tyre) and applied to the tyre's peak; held below 32 and above 97
  km/h. A measurement of a rolling, cornering smooth tyre in a known film would refine it.
- A slick's wet grip is the same share of its dry one on every compound; the TBC has nothing to tell a softer slick's
  wet grip from a harder one's.
- The treaded tyres keep the game's wet grip, without the speed term the measurements show for them too.
- Which compound is a slick is read from its name (above).
- The tables carry the wheels' wetness of their build (every 5.5 + 2r s) and the road's paved ground everywhere; the
  AI's tyre itself reads its wheel's ground.

**To ask the user**: a race at Brianza_JR in Raining then Monsoon with the rTrainer on its Slicks, then on its Wet
Compound (the pit menu lists it in a race); the same with an SRGP Hammer; the feel of the slick at speed (the straight's
end, the fast kerbs) against the slow hairpin; the AI staying on its rain tyres; the same with `~Slicks In The Wet="0"`
in `rfvita_options.ini` to feel the game's slick.

## Cold slicks (port choice)

15 December 2026. **This is not the game's** (`spec_pneu_joueur` §4.7: the tread's grip falls with its distance to the
optimum temperature as 1 − ½ (`GripTempPress[0]` ΔT / T_opt)², T_opt in kelvins, the pressure's term added inside the
square; `spec_ia_pneus` §3.3: the game's AI starts from the same term at its start temperature, Θ₀). The author found a
cold slick and a hot one grip almost alike, in every series. His choice of 15 December 2026: below its optimum a slick
loses grip as published race slick curves give it, carried on down to the cold tyre. One named choice, `~Cold Slick
Grip` (`port.h`; 0 the game's tyre).

**Why** (the physics harness, a local mode outside the repository: the tread and the carcass at one temperature, the
pressure set cold, a load of 3000 N, the force's peak in % of its peak at the optimum). The game's law is a square: flat
near the optimum. A slick of a GT mod (all its 297 dry compounds: `GripTempPress` 2.25, an optimum of 90 °C,
34 of them 80 °C, a start at 20 °C) keeps 99.4 % at 80 °C, 97.4 % at 60 °C, 94.3 % at 40 °C, 90.2 % at 20 °C; ISI's
Formula IS (optimum 105 °C) 98.3, 96.0, 88.6 and 77.8 %; the AE86's tyre (`GripTempPress` 0.9) 98.1 % at 20 °C. A race
slick's published curve loses about twice as much between 40 °C and its window (below).

**The rule** (`physics_tyres.c` `tyre_cold_share`, `tyre_after`, `tyre_ai_cold`). For a slick (`physics_files.c`
`compound_slick`, the reading of "Slicks in the wet (port choice)", kept in the tyre at its load) under the optimum
T_opt of its own TBC (`Temperatures` or `OptimumTemp`: every mod keeps its window), with ΔT = T_opt − T in degrees:
- the grip the temperature alone leaves, the game's G_T = 1 − ½ min(1, e_T)² (e_T the temperature's term of §4.7),
  becomes min(G_T, 1 − 0.0019 ΔT): 0.19 % of the grip a degree under the optimum, never less loss than the game's; the
  rule is a share s = min(1, (1 − 0.0019 ΔT) / G_T) of the game's grip;
- the player's tyre: Φ = (1 − ½ g²) WG s, g = min(1, e_T + e_P) and WG the game's: a pressure off its optimum adds its
  own loss as in the game and does not steepen the slope;
- the game's AI (`spec_ia_pneus` §3.3): Θ₀ s at its start temperature (`tyre_ai_cold`), its rise Θ the game's; the same
  Θ₀ for a new set's cold grip that `~AI Weather Tyre Stops` weighs (`phys_compound_ai_grip`, `ai_pits.c` `wx_pays`);
  with `~AI Player Physics` each AI car runs the player's tyre and its rule above.
The first version of the same day put the rule's term inside the game's square (√(2 × 0.0019 ΔT) in the place of e_T):
with the pressure's term e_P of 0.05 to 0.10 the loss just under the optimum grew to 0.4 to 0.8 % a degree (2.3 % at
5 degrees under it instead of 0.95 %), so the rule became the share above.
Over the optimum, the pressure's term, the wear and the heating stay the game's; a treaded or rain compound keeps the
game's rule. Cold, the loss is 13.3 % at 20 °C under an optimum of 90 °C (the GT mod), 9.5 % at 40 °C, 5.7 % at
60 °C, 1.9 % at 80 °C; under an optimum of 105 °C (the Formula IS) the game's own loss stays the larger below about
25 °C (77.8 % at 20 °C), the rule's above it.

**The slope's sources** (the curves set on the tyre's optimum; read 13 to 15 December 2026):
- R. West and D. Limebeer, "Optimal tyre management for a high-performance race car", Vehicle System Dynamics 60(1),
  2022, figure 2(a): the grip of a soft F1 tyre against its temperature, 1.00 from 90 to 105 °C, 0.983 at 80 °C, 0.945
  at 60 °C, 0.907 at 40 °C (a straight line of about 0.19 % a degree), 0.986 at 120 °C and 0.951 at 160 °C (read in
  the PDF's vector paths). The curve is called representative, its data's origin unsaid. Confidence medium to low.
- P. Symonds, Autosport, 8 December 2024: a peak near 105 °C, 1 % lost at 100 and at 115 °C, "typical" figures; the
  same slope (0.2 % a degree). Confidence medium to low.
- Pirelli, "Seeing through the window", 2017: each F1 compound has a window of about 30 °C, its peak over 100 °C for
  the high-range ones; no figure of loss. Confidence good for the window.
- D. Harsh and B. Shyrokau, "Tire Model with Temperature Effects for Formula SAE Vehicle", Applied Sciences 9(24),
  5328, 2019, figures 5 and 6: a Formula SAE tyre measured on the track from 40 to 65 °C, its grip changing by a few
  percent. Confidence medium (measured, on a short range).
Over the optimum the game and the curve agree (at 120 °C the mod's slick keeps 98.9 % in the game, the curve 98.6 %):
nothing changes there.

**The extrapolation, the author's choice.** The last sourced point is about 50 °C under the optimum (West and
Limebeer's 40 °C). **Carrying the slope further down, to the cold tyre, is an extrapolation the author chose** on 15
December 2026; no published measurement of a GT or single-seater slick's grip from 20 °C to its window was found (the
makers keep theirs, the Formula SAE Tire Test Consortium's data are for its members). His reasons:
- rubber's friction follows one bell-shaped master curve of the sliding speed, which the temperature shifts by the WLF
  law (K. A. Grosch, "The relation between the friction and visco-elastic properties of rubber", Proceedings of the
  Royal Society A 274, 1963); a slick's compound puts that bell's peak at its working temperature, and on its cold side
  the friction keeps falling as the compound nears its glass transition, it does not level off (Michelin, "The tyre:
  Grip", 2001, pages 15 and 16: ten times the frequency is 7 to 8 °C colder, a tread's glass transition from −60 to
  0 °C at 10 Hz; B. Lorenz, B. N. J. Persson et al., European Physical Journal E 34:129, 2011: 10 °C about a decade);
- B. N. J. Persson, "Rubber friction: role of the flash temperature", Journal of Physics: Condensed Matter 18, 7789,
  2006, equation 9b and figures 22 and 25: the friction against the temperature, its fall on the cold side of the peak
  as steep as on the hot side; and the hysteresis alone falls from 40 to 100 °C (E. Fina, PhD thesis, University of
  Surrey, 2016), so the cold loss is the contact's and the adhesion's, which the slope stands for;
- the drivers' accounts of slicks run cold: Le Mans Hypercars without blankets lost "more than 15 seconds" (Coletta)
  and "20 to 30 seconds" (Ye) a lap until the tyres were warm, half a lap or more to warm them (Motor Sport, 15 June
  2024); F1 tyres started without blankets, Pirelli's data: on a cold track the first lap 2 s slower and up to 0.6 s
  the next, the window reached after two laps, one on a hot track (A. Harrington, Sports Illustrated, 18 August 2023).
  Losses of that size need a cold grip well under the game's 90 % at 20 °C; the straight line gives 86.7 %.
The straight line is the simplest continuation of the sourced slope; its loss at 20 °C stays within what the physics
and the accounts give.

**Which compounds.** A slick by `compound_slick`: not `WetWeather=1`, not one of the game's rain names, no word of a
tread in its name (the list of "Slicks in the wet (port choice)", `docs/MODDING_RAIN_TYRES.md`). **Limits**: a road
tyre named by its brand and model alone is read as a slick and loses that grip when cold: Shift_Street's `Used Standard
Tire` (optimum 60 °C), `Toyo R1R`, `Yokohama AD08`, the AE86's `Biasply` (optimum 95 °C, at 20 °C 98.1 % by the game,
85.6 % with the rule). A treaded name keeps the game's tyre: ISI's SRGP `Street` compounds (the Hammer, measured: the
same to the digit). `docs/MODDING_RAIN_TYRES.md` asks the modders to name a road tyre with a word of a tread.

**The values** (`port.h`): PC 1 and Vita 1, the author's decision of 15 December 2026, the same on both machines so that
a race is the same; read at each car's load (`physics_load.c` `hub_rule_read`), and carried in the re-simulation's copy
of the port's choices (`physrp_keys.h`). Not in the launcher, as the other choices that change the race (the author's
words: the game is this way); a line `~Cold Slick Grip=0` written in `rfpc.ini` by hand gives the game's tyre.

**The out lap.** The heating stays the game's (`spec_pneu_joueur` §4: the tread warms by its slip and its load, the
carcass and the air behind it); a car leaves its garage at its TBC's start temperature (the GT mod's 20 °C, the
stock cars' 20 to 35 °C), so the rule weighs most on the out lap, the standing start's lap and the laps after a stop.
Measured below: on the game's AI tyre (the game's AI, and the player's car under Toggle AI Control) the warm-up Θ is at
0.88 at the end of the first lap (after the formation lap) and at 1 after the fourth (`spec_ia_pneus` §3.3): the GT
car loses 0.36 s on its first lap, about 0.2 s on the next two, nothing after. On the player's model (the player, and
the AI with `~AI Player Physics`) a tread that settles under its optimum keeps the rule's loss for the whole stint:
0.04 to 0.23 s a lap at Brianza_JR for an rF3, where the game's flat law cost almost nothing ("The heating, measured").

**The heating, measured** (15 December 2026, test word `heatlog`: at each car's line one `heatlap:` line in the log,
the lap's means of each tread (its three zones) and carcass, the zones at the line and the grip Φ's mean, or on the AI
tyre its warm-up Θ; `ai_tick.c` `heat_note`, read only: the smoke the same to the byte with the word). The AI cars on
the player's model, the AI driving; the game's own heating with each mod's values:
- the rF3 at Brianza_JR (optimum 80 °C, start 35 °C, a standing start, no formation lap): the treads' means 60 to 71 °C
  over the second lap, 67 to 81 °C over the fourth, then steady: the fronts 69 to 78 °C, the rears 78 to 84 °C, Φ 0.97
  to 0.99;
- the GT mod at its Monza 2003 (optimum 90 °C for every car, start 20 °C, a formation lap): at the end of
  the first racing lap the zones 59 to 89 °C in front, 85 to 127 °C behind; steady from the third lap: the GT cars
  (Ferrari 550, Viper, Saleen) 81 to 99 °C in front and 110 to 132 °C behind, the N-GT cars (Porsche 996, Ferrari 360)
  69 to 86 °C in front and 96 to 110 °C behind: their right front 13 to 21 °C under the optimum all race (the rule's
  loss there 2.5 to 4.0 %, the game's 0.3 to 0.8 %), the rears 6 to 42 °C over it;
- the game's AI tyre (the player's car under the AI): Θ's share of the grip 0.91 to 0.92 at the end of the GT
  car's first racing lap, 0.97 to 0.98 after the second, 1 from the sixth; the rF3's 0.91 to 0.92, then 0.92 to 0.94,
  0.98 to 0.99 after the tenth.
So the game's tread reaches a steady temperature in one to three laps, as a real slick without blankets (F1, Pirelli's
data: its window after one lap on a hot track, two on a cold one, A. Harrington, Sports Illustrated, 18 August 2023;
the Le Mans Hypercars without blankets in 2024: half a lap or more, Motor Sport, 15 June 2024; a Formula Student tyre
measured by infrared: +12.6 °C in 3.5 minutes on average, T. Stroud, K. H. Du Preez, T. I. van Niekerk, R&D Journal
SAIMechE 31, 2015). Where it settles is each mod's: its TBC (`Heating`, `Transfer`, one optimum for every compound in
the GT mod) and its setups (pressures, cambers). The real championship let the teams preheat their tyres in a
heating cupboard and took them to the grid without thermal protection (its 2008 and 2009 sporting regulations, articles
66 g and 117); no temperature is given, and the mod starts them at 20 °C.

**Measured** (15 December 2026; the harness's local mode of "Why"; the races with the branch's `rfpc.exe`, the words
`race drive log nopad steps=1 seed=1`, the player's car handed to the AI at 2 s, `cmd=Toggle_AI_Control@2`, closed by
Restart Race, then the same with `--~Cold Slick Grip 0`; each car's lap against its own with the choice off, the median
over the field):
- the grip's peak in % of the optimum's, off / on: the GT mod's Viper's front (optimum 90 °C) 90.2 / 86.4 at 20 °C,
  94.3 / 89.7 at 40 °C, 97.4 / 93.5 at 60 °C, 99.4 / 97.7 at 80 °C, the same at the optimum and over it (its rear 85.9
  at 20 °C, the rule on); the Formula IS (105 °C) 77.8 / 77.8 at 20 °C, 88.6 / 85.8 at 40 °C, 96.0 / 91.9 at 60 °C,
  98.3 / 95.0 at 80 °C; the rF3's `Dry` (80 °C) the same to 40 °C (86.5), 91.8 / 90.5 at 50 °C, 95.7 / 94.0 at 60 °C,
  98.5 / 97.1 at 70 °C; the SRGP Hammer's `Street` the same to the digit. Against the peak the loss is the rule's
  share times the game's own loss at that temperature, its pressure's term with it (the pressure set cold here);
- the player's car driven by the AI alone (`opponents=0`; the AI's tyre and its warm-up Θ): the GT mod's
  Ferrari 550 at its Monza 2003 +0.36, +0.18, +0.19 and +0.04 s on its laps 1 to 4 (105 s); the rF3 at Brianza_JR the
  same to the millisecond (its game's cold grip Θ₀, 0.901 at its start temperature of 35 °C, is already under the
  rule's 0.915);
- one AI car on the player's model beside it (`opponents=1`): an rF3 +0.08 s on its first lap, then +0.04 to +0.23 s on
  each of the seven others (48 s: 0.1 to 0.5 %); the GT mod's Ferrari 360 (N-GT) +0.06 to +0.69 s on its laps 2 to 5
  (114 s; its first lap 3.7 s quicker, the start's own events);
- full fields (27 GT cars at Monza, 10 rF3s at Brianza_JR): a lap moves by up to 2 s with the race's own events
  whichever the choice; each car's best lap against its own, the median: GT +0.56 s (the AI on the player's model),
  −0.06 s (the game's AI, `aiphysics=0`), rF3 +0.47 s.

**Checks** (15 December 2026, `tools/check_all.py` against main d3910bb7):
- the Vita and PC builds without a warning; check_build, the Python tools, doc_refs, gen_ui_data (279 choices, 0 to
  translate) passed; site_stats fails as on main (the site's figures, written at the merge); `code_quality.py`: no
  figure over its reference (the long lines 10586 on main, 10584);
- simscan: the AI's worker code (`phys_ai_ahead`) reads and writes what main's does; the rule runs on the main thread
  only (the cars on the player's model never go to a worker, `g_cold_slick` is set at the load);
- the harness: 28 of its 32 outputs the same to the byte; the four others are slicks under their optimum: `mbrest` of
  the National Stock Car, the Formula BMW and the AE86 (a car set down at rest on its cold tyres: it settles within
  0.2 mm of main's place), `mbtime` of the National Stock Car (189.4 km/h after 20 s instead of 189.2);
- the smoke (`runsmoke`'s UserData): 0 and 2 workers the same; with `--~Cold Slick Grip 0` the same to the byte as
  main's reference 308a9519c9c0; its new reference 5b41c3defaf9, the first difference at step 1140 (19 s) on ai1, an
  rF3 on the player's model (`~AI Player Physics`): its tread over 41 °C, where the rule's loss passes the game's for
  the rF3's `Dry` (optimum 80 °C); with the root UserData b8fade63c075 became bb5274b5a079 (step 1260, ai1), in the
  rain dd5628fbd327 became 355bfbf562f7 (step 8280, the player's car, the only one on slicks);
- prof: the physics 0.85 to 0.88 ms a frame off, 0.85 to 0.86 ms on, the tyres 0.27 to 0.29 ms both;
- the network id: eb063880 became 72dc83d2 (no online play with main's build).

**What remains.**
- The heating: measured ("The heating, measured"), the game's kept; the GT mod's N-GT fronts under their optimum
  and its rears over it are the mod's values (its TBC, its setups), for the author to decide in his mod.

**To ask the user**: a run of the GT mod at Monza from the garage on cold tyres, the first two laps against the
third.

## Rain treads (port choices)

28 November 2026, the user's request: a rain tyre mounted on a stock car shows a grooved tread, a design of the car's
kind. **The mechanism is the game's** (`spec_objets_etat` §3, §3.1): the faces of a wheel whose material is named
`TREAD`, `TREADMED` or `TREADLOW` show the image of the car's compound (0 dry, 1 "Intermediate Compound", 2 "Wet
Compound", 3 "Monsoon Compound"), the entry of the texture's reading order at that number; the port has drawn it since
18 November ("Objects according to the state: blurred wheels, tread, lights, discs of the AIs, showroom (the game's
rule)"). No stock car has such a material: **the copy the installer makes receives one** for the cars it gives a rain
tyre (`docs/PORTING_PC.md`, "Rain treads in the copy"), in rFactor's own format, so that the real game would show it
too. Two named choices add what the game does not do.

**What the game does, read again** (`spec_objets_etat` §3.1): one image per car, the compound fitted last (the rear's
when the front and the rear differ); the three materials looked up by name in the global registry, so that every car
draws its `TREAD` with the first car's definition (its textures); a `TREAD` material never blurs (the compound's image
replaces the band's each time the band changes); each stage reads its own reading order with the primitive's one
counter; a texture with several images is the files `<name>NN` read in the stage's order.

**`~Tread Per Car`** (`port.h`, PC 1, Vita 1): `matreg.c` renames the three names apart after each car's load
(`matreg_car_end`), as the game renames its generic materials (`spec_modeles_voiture` §4.8): every car keeps its own
`TREAD` and its own images. Off: the game's registry, the first car loaded with a `TREAD` gives its textures to every
other car's (in a mixed field of stock cars on their rain tyres, every car shows the first car's tread texture laid on
its own wheels' UV: the real game's picture).

**`~Tread Per Wheel`** (`port.h`, PC 1, Vita 1): each wheel's `TREAD` shows the image of the compound mounted on that
wheel (`physics_state.c` `phys_tread_wheels`: the player's per wheel, the AI's front and rear; `ai.c` `ai_wheel_spin`, `race.c`,
`spin_car.c` `g_spin_tread`). Off: the game's, the compound mounted last on the four wheels (`phys_tread_image`).

Nothing else changes: the simulation does not read either choice; the showroom shows image 0 (`spec_objets_etat` §5);
the replay, the monitor and the cockpit view show the compound the drawing has, as before.

**The installed content** (`docs/PORTING_PC.md`, "Rain treads in the copy"): in the copy, the wheels of the rain tyre's
level of the 10 stock cars (13 MAS: the Formula IS, rF3, the rTrainer's Slicks upgrade, the Hammer's Racing Slick Tires,
the Howston's GP1 and RS-GT, the ZR's Type Z, the Rhez 2005's GT1, the Rhez 2006's RGT1 and RS-GT, the Rayzor's and the
Venom's RC1 and RS-GT, the Panoz GT1, GT2 and GTS) have their tread's faces in a material of their own, its texture two
files read in the order 0, 1, 1, 1: image 0 the car's own tread texture byte for byte, images 1 to 3 the same with the
grooves of a design of the car's kind. The three names are given so that the cars of one stock series never share one
(Open Wheel Challenge: Formula IS `TREAD`, rF3 `TREADMED`, rTrainer `TREADLOW`; SR Grand Prix: Hammer `TREAD`, Howston
`TREADMED`, ZR and Rhez 2005 `TREADLOW`, which already share their stock material `RHZ_SLKTR`: the one read first gives
the other its grooves; Lienz: Rayzor `TREAD`, Venom `TREADMED`, Rhez 2006 `TREADLOW`; Panoz: GT1 `TREAD`, GT2
`TREADMED`, GTS `TREADLOW`): the real game shows every other car its own in its series; a field mixing series shares a
name (the first car's textures, as above).

**Checked** (28 November 2026, a copy made by the branch's installer from a stock rFactor 1.255, windowed, sound at 2 %;
pictures in the user's local folder of captures):
- the dry at rest is the game's: on the copy with the choices at 1, the Open Wheel Challenge's field (Formula IS player,
  rF3, rTrainer, FBMW opponents, 6 frames at 5 s) is the same picture to the pixel as on the same copy with the treads
  taken out; on the player's installation (no `TREAD`), `main` and the branch give the same pictures on Brianza_JR
  (`wseed=7`, 6 frames) and with `coreasmod` (6 frames); the showroom of the Formula IS shows image 0 (its pictures do not
  compare to the pixel: the showroom turns with the real time, `main` against `main` differs as much);
- with the choices at 0 in that dry field, the same picture to the pixel as well (the names given by series: no car of
  a stock series takes another's tread; with one name for every car, the rF3's tread had drawn the Formula IS's
  texture, 369 pixels of the frame);
- the rain: the AI's Formula IS and rF3 on their `Wet Compound` show the F1 2006 extreme weather and Formula 3 designs,
  the Panoz GT1, GT2 and GTS theirs on their rear tyres; the player's rTrainer (Slicks), Hammer (Racing Slick) and
  Rayzor (RC1) on their `Wet Compound` in the sun show theirs, on their dry compound the stock tread; the cockpit view
  (the Formula IS's front tyres) and an instant replay show the player's grooves; `~Tread Per Wheel` with a Panoz GTS on
  a dry front and a wet rear compound: grooves at the rear only (images 0, 0, 2, 2), at 0 on the four (the rear
  compound, fitted last); `~Tread Per Car` at 0 in a mixed field in the rain (`ANY_DEV_ONLY`, the player's
  Formula IS loaded first, a Panoz GT1 opponent, both `TREAD`): the GT1 draws the Formula IS's tread texture on its
  UV, at 1 its own grooves;
- cost: the Formula IS player's model takes two textures more, 2,730 KiB (two TGA of 512 × 512 with their levels), and
  four primitives; `~Tread Per Car` costs nothing in a stock series (no name shared there), and in the mixed field
  above (12 opponents) 43 KiB more in the registry (the GT1's own two textures, DXT). The Vita keeps 1: at most the
  tread textures of the cars sharing a name, from a few tens of KiB to 2.7 MiB a car model.

**Both sides of the car, and the grooves' relief** (28 November 2026, the user's report "the left ones have the groove
the other way round from the right" and his request for bump maps; `spec_objets_etat` §3.2, §3.3; `docs/PORTING_PC.md`,
"Rain treads in the copy").
- **Why the grooves were reversed.** A car's four wheels read one tread texture. Measured on every wheel GMT of the 13
  units at every level of detail (each one's mapping d(s, w) / d(u, v), s round the tyre with the forward rotation, w
  across it): the right wheels of the rF3, Howston, ZR, Rhez 2005, Rhez 2006, Rayzor, Venom and the three Panoz are their
  left wheels turned half a turn about the vertical over the same texels (round and across reversed); the Hammer's are
  mirrored across (the same sense round); the rTrainer's have texels of their own; the Formula IS's left and right have
  their own band, but its lower level of the left wheels runs over the band turned half a turn against the higher (and
  the right one's mirrored across). The grooves were drawn once, in the front left's sense: its chevron came out
  backwards on the right wheels of ten cars and on the Formula IS's distant left wheels; and on the wheels that drew it,
  it pointed backwards too (its arms, not its tip, leading in the forward rotation). The stock dry textures of the
  Howston, Rhez 2006, Rayzor and Venom draw such chevrons themselves: the real game shows them reversed on one side.
- **The answer, the safest of the four weighed** (a choice of the installer's content, in the game's format). One
  texture serves both sides and its file 00 must stay the stock one, so a directional pattern cannot point forwards on
  wheels that read it in opposite senses. Weighed: reversing the tread's UV on one side (the dry picture changes: the
  stock textures are not symmetric round the tyre, and four of them carry their own chevrons); a material per side (the
  three global names are already one per car of each stock series: a second name per car would make the real game draw
  one car's tread on another); a choice of the port that turns the texture at the draw (the real game would still show
  it reversed); a pattern that every wheel shows the same way (kept). Each unit's design is now written for one half of
  the tread, the other half by the relations its wheels' mappings show (`unit_mode`): a chevron with its tip leading
  where every wheel reads the texels the same way round (rTrainer, Hammer), an S where a wheel reads them turned (the ten
  cars above), the chevron and its mirror together where both kinds meet (Formula IS). The user may prefer a chevron on
  the near level of the Formula IS (its far left wheels reversed), or chevrons with the dry picture of one side changed:
  both are options for later.
- **The relief.** Six cars' treads already read a bump map (`L2BumpSpecMapT0`, and `L1BumpSpecMapT0` at the DX8
  level): the Formula IS, rF3, rTrainer, Hammer, ZR and Rhez 2005. Their bump stage gets two files as the base: file 00
  the stock bump map at rest byte for byte, file 01 the grooves' walls (`tex_relief`): the game reads every stage with the
  primitive's counter, so the relief comes with the rain compounds, and the port now does the same (the manual's
  "Objects according to the state", "The other stages' images"). The other seven cars' treads have no bump map
  (`L2DiffuseT0`, `L2SpecularMapT0`, no tangents on their primitives): a relief there would take another shader, whose
  lighting changes the dry tread (`spec_objets_etat` §3.2): they keep the darkened grooves, which every level shows
  (a DX7 card or `Shader Level` 1 draws the base map alone; the Vita draws the bump map too, `~Program Max Maps` 3
  keeping the base, specular and bump maps).

**Checked** (28 November 2026, copies made by the branch's installer from a stock rFactor 1.255 and one made by `aed8e2d`,
windowed 1,280 × 720, sound at 2 %; pictures in the user's local folder of captures):
- the dry is unchanged: on a copy, the Formula IS, rF3, Panoz GT1 and Hammer (Racing Slick) on their dry compound, each
  wheel from close by, are the same pictures to the pixel (16 of 16, 0 pixels) with the treads in and taken out;
- the sense: from above the front and rear axles of the rF3 on its `Wet Compound`, `aed8e2d`'s chevrons point opposite
  ways left and right, the branch's S the same way; the Hammer's chevrons run as its stock tread texture's (ISI's own,
  the same way on both sides); the Formula IS shows the same lattice on the four wheels;
- the relief: the Formula IS, rF3, rTrainer and Hammer on the `Wet Compound` show the grooves' walls lit by the sun
  (strong in the sun, faint under the rain's flat light), the Panoz the darkened grooves as before;
- a copy made by `aed8e2d`, updated by the branch's program: its 13 MAS, listed in `rfpc\tread\tread.txt` with the
  SHA-256 `aed8e2d` wrote, are put back from their kept copies and made again ("held an earlier version's treads: put
  back as the game's", then "rebuilt ... as expected"), the list holding the new SHA-256;
- cost (the player's car's textures in the GPU heaps in a copy, the port's count, `aed8e2d` against the branch, the
  `Wet Compound`): Formula IS +8,714 KiB (its bump map's file 01 and the stages' images of "The other stages'
  images"), rF3 +1,379 KiB, Hammer +176 KiB, rTrainer +1,427 KiB, Panoz GT1 0; no draw added, the same shaders. The Vita
  loads the same files (their sides at most 512, under `~Texture Max Size` 1024): not measured in Vita3K.

**Until 30 November 2026** the AI cars of a GEN with tyre upgrades (Hammer, Howston, ZR, Rhez 2005 and 2006, Rayzor,
Venom, rTrainer) were drawn with each upgrade's level 0 (`spin_load.c` `load_body`: one model per GEN, no levels), where the
game writes an AI's GEN with its installed levels (`spec_modeles_voiture` §3.1; its `AIUpgradeClass`): they kept the
wheels of their first level, which have no `TREAD`. Since then each takes its own levels ("The upgrade file read once,
the upgrades bought as in the game, a replayed car's levels (the game's rule)").

## A dry line drawn by the cars, and the sun drying the track (port choices)

26 November 2026. **This is not the game's** (`spec_meteo` §16.1, "Weather outside the physics"): the game has two
wetnesses for the whole track, w_on on the racing line and w_off off it; w_on dries by dt (1 + N + 0.1 max(T_track, 0))
/ 86,400 (N the session's vehicles, dt the weather's time), w_off the same without N; each wheel of the player's car
reads one or the other by its distance to the AIW's wet line through the lateral table, a band of one width all around
the lap, wherever the cars really drive; the AI reads w_on alone; one track temperature for the whole track; nothing of
it is drawn. The user's wish (26 November 2026, after a session in which the rain stopped): a dry line where the cars
pass, to the eye and in the grip, and the sun warming the track where it shines, a part in the sun drying before a part
in the shade. Two named choices, each at 0 the game's model exactly:

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Dry Line` | 0 | 1 | a wetness of the track's surface per cell of `~Standing Water`'s map: the rain wets it whole, it dries by the game's law off the path, the tyres dry the cells they roll over; read by the wheels, the AI and the wet look; 0 the game's two wetnesses |
| `~Sun Drying` | 0 | 1 | with `~Dry Line`: a temperature per cell (the game's law, its sun term where the sun reaches the cell) and the sun's light a cell absorbs evaporating its water, the scenery's shade from a map of the horizon made at the track's load; 0 the game's drying law alone |

Both need `~Standing Water`'s map (0 on the Vita) and are hidden in the launcher (they change the race). The Vita keeps
the game's model: the map is not built there, and the horizons alone would cost it about 20 s a track (below).

**The surface** (`water.c` `water_surface_restart`, `water_surface_weather`, `water_dry_car`, `surface_dry_apply`;
`race_weather.c` `water_session`, `surface_tick`; `water.h`). Each cell of the map (0.5 m on the PC, the AIW's corridor and the
stalls' and garages' squares, `~Standing Water`) has a wetness w (0 to 1, the game's wetness; w times the road's mean
texture depth, 0.457 mm, is the water in the texture, the equivalence `~Aquaplaning` already reads) and, with `~Sun
Drying`, a temperature T.
- **At a session's restart**: each cell the lateral table's wetness at its distance to the AIW's wet line (kept per
  cell at the map's build, in 1/16 m), w_off past the table and on the squares: the game's own state, laid on the cells.
  T the game's track temperature.
- **The rain** (the weather's update, once a second): w rises to the rain h at once, as the game's w_on and w_off: every
  cell alike.
- **Drying without the cars**: never under h, by the game's law off the path, dt (1 + 0.1 max(T, 0)) / 86,400, T the
  cell's temperature (the game's track temperature without `~Sun Drying`): a cell no car touches dries as the game's
  w_off.
- **The sun** (`~Sun Drying`): a sunlit cell's water also evaporates by the sun's light it absorbs:
  - the clear sky's direct normal irradiance 1,353 x 0.7^(AM^0.678) W/m² (Meinel and Meinel 1976, "Applied Solar
    Energy"), the air mass AM = 1 / (sin e + 0.50572 (e + 6.07995°)^-1.6364) of Kasten and Young (1989, "Revised optical
    air mass tables and approximation formula", Applied Optics 28), e the sun's elevation: the game's own sun
    (`spec_meteo` §2.2, its Latitude, NorthDirection and RaceDate, `race_weather.c` `surface_sun` through `simmath`), on a level
    ground (x sin e);
  - times the asphalt's absorptivity 0.90, 1 less the solar reflectance of an aged asphalt at its darkest (about 0.05
    new, 0.10 to 0.20 aged: Lawrence Berkeley National Laboratory's Heat Island Group, "Cool pavements"), the
    game's share of the sun through the clouds 1 - c (its own sun term's, c the conditions: 0.70 in Sunny), and the
    share of the sun's disc (0.53°) above the cell's horizon (below);
  - of which a wet surface evaporates 1.26 Δ / (Δ + γ), at most all of it (Priestley and Taylor 1972, "On the
    assessment of surface heat flux and evaporation using large-scale parameters", Monthly Weather Review 100), Δ the
    slope of the saturation vapour pressure at T and γ = 0.665e-3 P kPa/°C at P = 101.3 kPa, the latent heat 2.45 MJ/kg
    (FAO-56, Allen, Pereira, Raes and Smith 1998, eqs. 7, 8, 13; the files give no altitude: the sea's level); the share
    read in a table of every quarter of a degree made once from `simmath`;
  - a wetness of 1 being 0.457 kg/m² of water, 1.12 MJ/m² evaporate it. At Brianza_JR at 14:00 (the sun at 39°, 833
    W/m² of beam, 529 on the ground), Sunny, 25 °C: 309 W/m² evaporating, about 1.0 of wetness an hour in the sun,
    against 0.15 an hour in the shade (the game's law at 25 °C): a cell in the sun dries about seven times faster.
- **The temperature** (`~Sun Drying`): the game's law of the track's temperature (`spec_annexes_physique` 6.3) for the
  cell: toward air + 1.5 - 3 w + 6 (1 - c) σ(H) S + 0.1 N at 0.002 dt a second (equal to it past 500 s), w the cell's,
  S the share of the sun over it: the game's sun term only where the sun reaches the cell. The drying reads the
  temperature before the update, as the game's.
- **The update's eight slices**: the weather's update of the surface runs over eight frames, an eighth of the tiles
  each in their order, its inputs (the weather, the sun) taken at the update; the whole of it at a session's start. One
  pass over Brianza_JR's 395,520 cells (1,545 tiles) takes about 3 ms on the PC: a frame's spike once a second
  otherwise.
- **The tyres** (`~Dry Line`; `water_dry_car`, each step's cars applied at the step's end, `race_session.c` `step_field`). The
  game says how much the cars dry (its N term: each vehicle 1 / 86,400 a second of the weather's time over the path's
  band); the port puts it where the cars roll. Per metre a car's wheels roll (their mean), the car takes from the cells
  under them B T / 86,400 x the weather's time scale (wetness x m²): B = 4.47 m, the band over which the game's path
  dries in full (the lateral table's integral of 1 - k, both sides, `weather.c` `weather_lat_band`), T the AIW's
  reference lap (`ai_ref_lap`). A lap of it takes from the cells under its wheels the water the game's car takes from its
  band in a lap (at the reference lap's time), on the weather's clock as the game's N term. Its wheels share it by the
  heat each gives the water (`wheel_heat`), so that the drying goes as each tyre's width, load, slip and heat:
  - its sliding: the force its contact transmits times its sliding speed over the step, of which e_w / (e_r + e_w) goes
    into the water (a heat made between two bodies goes into each by its effusivity e = sqrt(k ρ c));
  - its warm tread's conduction: 2 (T_tread - T) e_r e_w / (e_r + e_w) sqrt(t / π) a square metre over the area it
    rolled (two bodies touching for t: Carslaw and Jaeger 1959, "Conduction of Heat in Solids", chapter 2), t its footprint's
    time, the footprint's length over the speed, the length the load over the tyre's running pressure and its width (a
    footprint at its pressure);
  - the tread a soft rubber (k 0.13 W/m K, ρ 1,100 kg/m³, c 2,010 J/kg K), the film water at 300 K (k 0.613, ρ 997,
    c 4,179; Incropera and DeWitt, "Fundamentals of Heat and Mass Transfer", tables A.3 and A.6);
  - the player's tread temperature its tyre's zones' mean; the AI tyre's warm-up read as the temperature it stands for,
    the TBC's starting temperature when cold, its optimum when warm (the two ends of its grip's law, `spec_ia_pneus`
    3.1);
  - each wheel's share leaves the four cells about it as it reads them (bilinear), never under h. A car that does not
    roll dries nothing (the game counts every vehicle of the session, in its garage too).
  So the line the cars take dries first, narrow where they all follow one line, wider where they spread, still wet off
  it; a sliding wheel or a hot tyre dries more of it.

**The shade** (`~Sun Drying`; `track_water.c` `water_shade_tri`, `water_horizon_build`, with the map, kept in its cache). At
the track's load, with the roofs' pass (the same meshes read again): the scenery's top over the map's box and 150 m
about it, at 1 m (the blocks of 2 x 2 cells; coarser over a box past 4 million texels), from every mesh the scene draws
(at every Track Detail, as the roofs)
but the sky's, the moving and the blended ones (the alpha-tested ones, the trees' leaves, nets and fences, taken as
solid), each face's footprint and its edges (a wall, a tree's crossed cards). Then over each block, from 5 cm above its
ground, in 16 directions, the steepest rise to that top out to 150 m (every 0.7 texel, then 6 % farther): a map of the
horizon, kept as 255 t / (1 + t) of its tangent t (exact arithmetic, no transcendental function: the same map on every
machine). At each weather's update the sun's share of a block is the share of its disc above the horizon in its
direction (the two nearest of the 16, between them). The shade moves with the sun through the day, as the cascades'
shadows do; a horizon map is the classic way (Max 1988, "Horizon mapping: shadows for bump-mapped surfaces", The Visual
Computer 4; for a terrain's sun, Dozier, Bruno and Downey 1981, "A faster solution to the horizon problem", Computers &
Geosciences 7). Brianza_JR: 165,830 faces of the scenery over the box,
the horizons in 432 ms; Sardian Heights 172,519 and 216 ms; at 14:00 22 % of Brianza's paved cells in the shade, 37 %
of Sardian Heights'.

**The clouds.** The drawn clouds' shadows (`~Cloud Shadows`) do not reach the simulation: the race must not depend on a
choice the launcher lets the player change (`~Dynamic Sky`, `~Cloud Shadows`), nor on the drawn frames (the sky's
coverage is smoothed frame by frame, and its maps are drawn by the GPU). The sun's share through the clouds is the
game's, 1 - c, the same over the track. A cloud's shadow crosses a circuit in one to three minutes (the sky's wind, 2 to
16 m/s, over clouds of a kilometre); the game's track temperature takes 500 s to follow a change: over a drying, the
shadows passing come to the share of the sky they cover, which c holds.

**Readers.**
- **The player's car** (`physics_multibody.c` `wheel_wetness`): each wheel body's centre reads the cells (bilinear) in place of
  the lateral table (the table off the map); `~Aquaplaning` raises it in the texture's water as before. The tyre's wet
  grip, the ground's (`DRY` - w (`DRY` - `WET`)), the tyre's heating (φ = 1 + h + w) read that wetness.
- **The AI** (`physics_ai.c` `ai_tyre`, `physics_tyres.c` `phys_ai_second`; `ai_tick.c` `dry_wheels`, `ai_pits.c` `line_wet_of`, `ai_lines.c` `wet_k_at`):
  - each wheel at each pass: its grip times the AI's wet blends at the cells' wetness over the same at the wetness its
    once-a-second factor holds (`ai_wet_ratio`: the tyre's D + (H - D) w and the track's AIDryGrip + (AIWetGrip -
    AIDryGrip) w, `spec_ia_pneus` 3.4); `~Aquaplaning` and `~Slicks In The Wet` at that wetness;
  - its line's wetness, the wheels' cells over its last lap's length (each tick moves it toward the wheels' mean by the
    distance rolled over the lap's length), in place of w_on in its once-a-second grip factor, hence its tables (the
    game rebuilds them every 5.5 + 2r s), and in `~AI Weather Tyre Stops`' choice (the gain of its other tyre, the
    `wxtyre:` lines say "line w");
  - its wet line: the game's λ = dry + (1 - k) (wet - dry) per waypoint, k = 1 - (w at its dry line's point + w at its
    wet line's point) / 2 (the game's (w_on + w_off) / 2, each read where its line runs), read once a second; a new line
    when they moved by over 0.05 on average (the game's step on its one k: the line is made again as often as the
    game's would be), by the game's four passes of 20 waypoints a frame and a car's speed profile a frame. (A first form
    took any one waypoint's move of 0.05: the line was made again every few seconds as the line dried.)
- **The wet look** (`vk_prog_glsl.c` `wt_surf`, `sun_wet` and the beams' wet ground; `track_water.c` `water_gpu_params`): a second
  atlas of the map's tiles (the water's slots), R the wetness weighted by A, A the cells with a ground, read through the
  water's table and bilinear as R / A, renormalised at the map's edge, in place of w_on (`GfxSunShadow.dry`; off the map
  the game's w_off): the dry line matt, its edges and the shade glossy. Sent at its first use, then the tiles whose
  wetness or sun changed by a 255th. (Until 2 December 2026 R held the wetness of the cells without a ground too, and
  R / A rose past 1 beside them: "White squares on a map of the ground, white edges at the corridor's".)
- **Unchanged**: the game's w_on, w_off and lateral table still run (the weather's update): the monitor's "(Wet)", the
  wet sounds, the first spray (`~Spray Drops` 0 reads w_on; the drops read the cells: "The cars' spray: drops thrown
  by the wheels (port choice)"), the rain light, the AI's headlights,
  the fog, the session's compound at the preparation (the surface is the game's at a restart), the replay's weather.

**Determinism.** The surface is written at two places of the frame, both on the steps' thread with no worker running:
the weather's update (`water_tick`) and the end of a step (`step_field`: the cars' drying, in the order they came, then
the ponds' water). The AI's passes (`phys_ai_ahead`) read the cells under their wheels (the map is still while they run);
the AI's line reads it at `ai_update`'s serial start, its line's wetness in the serial loop. The session's laws go
through `simmath` (`sim_asinf`, `sim_atan2f`, `sim_powf`, `sim_expf`); the horizon map is exact arithmetic; the map is
built from the game's files alone: the surface is the same on every machine given the same inputs, which is what the
coming online play needs (each machine runs the same steps). `tools/simscan.py`: below.

**The replay** (`replay.h` `REPLAY_EV_DRY`, `water_surface_record`, `race_weather.c` `rp_surface_record`, `race_replay.c` `rp_water_frame`).
The surface cannot be rebuilt from a replay: the file holds the cars' places, not their loads, slips and treads. It is
recorded: every 10 s of the session, at each slice of the weather's update (an eighth of the tiles a frame), the
cells of its tiles with a ground (the corridor's) whose wetness changed by a 63rd since the last record, as runs (a cell index, then a
gap and a length in varints and the bytes), the whole map at a session's start (a first form at a 255th took about
four times as much: in the sun every cell changes by a 255th within 15 s); a file's playback starts
from an empty map and applies the records in order (again from the start on a seek backward); the session's map is kept
while a file plays. Brianza_JR's drying race recorded and
played back (`replaytest replayscan`, the file at x4, its first 640 s): the paved cells' mean, sun and shade wetness of
the file within 0.009 of the session's at the same time, under a 63rd (0.558 / 0.551 / 0.583 at 400 s against 0.560 /
0.552 / 0.588; the first form at a 255th within 0.003); the least cell within 0.043 (a cell the cars dried between two
records 10 s apart). The race's file (16 cars): 13.3 MB for 46 minutes, 4.8 KB a second, against 8.9 MB for 61 minutes
with the choices at 0, 2.4 KB a second; 18 MiB held while it records against 3. The coming online
play: every machine runs the same steps from the same inputs (the map from the game's files by exact arithmetic, the
laws through `simmath`), so each rebuilds the surface identically; a file records it because it holds no load, slip or
tread.

**Pictures and measurements** (kept outside the repository, `captures/dryline_sun/`; test words `drymap=T1,T2,...[@X,Z,R]`:
the surface from above at those times of the session, dry near white, wet deep blue, a little darker in the shade, the
AIW's line dotted red; `drylog`: once a second for the first four AI cars each wheel's distance to the wet line, its
cells' wetness and the lateral table's there, every car's laps with its line's wetness and compound, and every 10 s
the surface's line `dryline:`: the paved cells' wetness, in the sun and in the shade). The runs:
OWChallenge06, 15 AIs and the player's car under the AI from 5 s, 40 laps from 14:00, `timescale=1`, `wsteps=0.88,240:0.88,300:0.30`
(rain h 0.60 until 240 s, clearing to Sunny at 300 s), `wseed=7`:
- **Brianza_JR** (the map 296,503 cells; at 14:00 in March the sun at 39°, 22 % of the paved cells in the shade, 25
  % at the race's end; the rain stops at 300 s): the paved cells in the sun 0.514 at 508 s, 0.336 at 1,017 s, 0.177 at
  1,527 s, 0.054 at 2,037 s, 0.004 from 2,290 s; in the shade 0.579, 0.537, 0.490, 0.445, 0.425 at the same times (the
  game's w_off 0.590 to 0.518). The cars' line, as the field's wheels meet it over a lap (its median car's line
  wetness): 0.431 at lap 10, 0.158 at lap 20, 0.046 at lap 30, 0.016 at lap 39 (the game's w_on 0.510, 0.387, 0.264,
  0.154); with `~Sun Drying` at 0 (the tyres alone) 0.504, 0.338, 0.188, 0.105: the cars dry the line they really take
  somewhat faster than the game's path (the same water from fewer cells), the sun much faster where it shines. The
  pictures from above (`map_brianza_*`, `crop_brianza_*`): the dry line white through the first chicane, narrow where
  the field follows one line, wider at the hairpin's entry where it spreads, two tracks on the straights; the long
  right-hand corner's inside in the trees' shade deep blue at 1,200 s while the line beside it in the sun is dry and the
  line through the shade only lighter.
- **The wheels** (`drylog`, the first four AI cars, a line a second): within 1 m of the AIW's wet line their cells read
  0.292 on average over the race against the lateral table's 0.426 there; farther out 0.213 against 0.469: the game's
  band is centred on the AIW's path (`wp_pos`; every installed AIW's wet line is 0), where the cars drive is not; the
  cells follow the cars and the sun.
- **The laps** (the field's median lap, its mean over laps 5 to 9, 15 to 19, 25 to 29 and 35 to 39; the cars on their
  rain tyres): at 0 (the game's) 56.2, 55.4, 55.0 and 54.4 s; at 1 56.4, 54.6, 54.1 and 53.9: 0.8 to 0.9 s a lap
  quicker in the middle of the race (the line drier where the cars take it, the parts in the sun drier), 0.5 s at the
  end, alike while it rains; with the tyres alone 56.2, 55.1, 54.4 and 54.2. Both fall as the track dries.
- **The AI back to its dry tyres** (`~AI Weather Tyre Stops`): NSCRS06 at Brianza_JR with the test word `raintyre`
  (the stock cars' TBCs without a rain tyre get one): every car on its rain tyre from the start, all 16 back on Dry at
  laps 19 to 21 (their line's wetness 0.17 to 0.23, 1.4 to 3.4 s a lap against stops of 30 to 40 s; the game's w_on
  0.39 to 0.34 then); at 0 (the game's w_on) the first car is back on Dry at lap 30 (w_on 0.23) and 7 of the 16 still
  run their rain tyres at lap 42. Sardian Heights (OWChallenge06, its short pit lane: stops of 9 to 18 s): all 16 on
  Dry at laps 14 to 18 (their line's wetness 0.09 to 0.14; the game's w_on 0.31 to 0.22 then). OWChallenge06 at
  Brianza_JR (its installed rain tyre close to its slick, a stop of 28 s): nobody stops (1.9 s a lap at most at the
  end against the stop), as at 0.
- **Sardian Heights** (a city's streets between buildings, 154,815 cells; 37 % of the paved cells in the shade at
  14:00, half at the end): the sun's cells dry by 1,730 s, the shade's 0.434 then and 0.337 at 2,746 s; the dry line
  white along the streets, the walls' shade deep blue (`map_sardian_*`, `crop_sardian_street_*`: a street fully in the
  buildings' shade, its line only lighter, the next block in the sun dry).
- **The look** (`shots_brianza_*`, `shots_sardian_*`: the program's own capture of its frame, PC, a fixed camera,
  `timescale=5`): Brianza_JR's long right-hand corner from 8 m over its outside (`shots_brianza_corner_*`, 40 to 460 s of
  the session, 200 to 2,300 s of weather): in the rain at 40 s the road dark and glossy; at 160 s the part in the sun
  matt and drying, the trees' shade on the corner's inside dark and glossy; at 280 s the road in the sun dry, the shade's
  band still wet; at 460 s the lower sun's shade over the inside, the cars' line through it lighter. Sardian Heights' street
  between buildings (`shots_sardian_street_*`): at 160 s the part in the sun matt beside the walls' shade, dark and glossy.
  The Debug build's validation layer through the rain and the drying: 0 errors, 0 warnings (Brianza_JR, 142 s at
  `timescale=5`, 3,440 x 1,440, 8 samples).

**Cost** (PC). The map's build (Brianza_JR, the first load): 635 ms with both choices against 164 ms at 0 (the roofs'
pass reading the meshes 113 ms against 76: the scenery's faces too; the horizons 432 ms); from the cache 6.2 ms against
4.3; 9,806 KiB against 4,300 (per cell the wetness, the temperature, the record's 63rd and the distance code; the
horizons 1.5 MiB). Sardian Heights 385 ms (the horizons 216 ms), 7,305 KiB. The session (Brianza_JR's drying race, 16
cars, headless, alone, `prof` and `perf` lines in mid-race): the surface's slices 0.053 ms a frame on average (the
`prof:` line's weather 0.054 against 0.000 at 0), the cars' drying 0.0024 ms (43 wheels a step), the surface's tiles
for the drawing 0.027 ms; the AI 0.24 against 0.23 ms (its wheels' reads), its line 0.003 against 0.000 (read once a
second; made again more often as the line dries, the game's own speed profile of a car a frame then: the `perf:`
line's worst step 5.7 to 6.3 ms in most windows of 10 s against 3.9 to 6.1 at 0, where the game's one k moves less
often). One pass over every cell would take about 3 ms: hence the eight slices. The GPU (3,440 x 1,440, 8 samples, the corner above in the rain then the drying):
3.92 to 5.09 ms a frame against 3.89 to 5.02 at 0, the same windows 0.00 to 0.07 ms more (the surface's atlas read on
the wet ground). On a dry track without rain (every cell at 0) the surface's update returns at once: no pass over the
cells (their temperatures, read only by the drying, start again from the track's when it rains); the dry smoke's `prof:`
line's weather 0.000 as at 0, its `perf:` line alike (the worst step 3.0 against 2.8 ms). The
Vita: not built (its column is 0): its processor runs such work about 51 times slower than the PC's (the solver's
measure, "Simulation spread over several threads"): the horizons alone would take it about 22 s a track, a pass over
the cells about 150 ms; the game's model is kept there.

**Checks** (26 November 2026, base `92f7247`): the harness float and PC 32 of 32 identical to `refs_base` and `refs_pc`
(`sim wall` −222.82 and −222.40; it has no track, so no map); the PC smoke on the dry at 0 and 2 workers identical byte
for byte and to `log_ref_current.txt` (3,320 `sim` lines: a dry track, every cell at 0, nothing changes); the drying
races at 0 and 2 workers identical byte for byte, Brianza_JR (45,312 `sim` lines) and Sardian Heights (45,312), and
their `dryline:`, `dry:`, `drylap:` and `wxtyre:` lines; `simscan`: the AI's parallel passes (`phys_ai_ahead`,
`ahead_item`, `walk_item`) write nothing new (the ground queries' counters, as before), read the map (`g_w`:
`water_surface_wet`, `cells4`) and the choices' flags set at the load (`g_dry`), no `game_rand()`; `check_build.py` 93
sources, none failed; `doc_refs.py` no broken reference; `gen_ui_data --check` 147 port choices (43 in the launcher), 0
to translate or to update; `site_stats.py --write` then `--check`; the PC and the VPK build without a warning;
`make_public_release.py` (a dry run) 0 blocking, 23 to review (the large text files, `track.c` among them now at 602
KiB, and the third-party notices, as before); the Debug build's validation layer through the rain and the drying: 0
errors, 0 warnings.

**What remains.**
- The clouds' shadows: the simulation takes the game's uniform share of the sun (1 - c), not the drawn clouds' map (a
  visual choice of the launcher, smoothed frame by frame). A cloud field of the simulation's own, the same on every
  machine and drawn by the sky, would let a cloud's shadow slow the drying where it passes.
- The tyres heat against the game's single track temperature, not the cell's; the AI's speed tables hold its line's
  mean wetness over a lap, so it meets a wet patch in the shade at the lap's mean grip (its tyre then reads the patch).
- The spray (`~Rain Splashes`) and the wet sounds read the game's w_on: over a dry line the plume and the wet rolling
  sound stay (ROADMAP, the spray's item).
- Under a roof the surface takes the rain as the game's wetness does (`~Rain Shelter` keeps the rain off the roofed
  cells' water and look, not off their wetness); a garage's floor dries in the shade.
- The shade's casters: a tree's leaves, a net or a fence are solid for the sun (the alpha test's holes are not read); the
  ground's slope is not in the sun's angle on a cell; a scenery 150 m away or more casts no shade; 16 directions.
- The wetness under the map's cells only: off the corridor (a TV camera's far grass) the wet look takes the game's
  w_off.
- The replay keeps the map at a 63rd of the wetness; a playback that works the weather's and the sun's drying
  out again would need only the tyres' records.
- The tyres' share of the game's drying has no measurement of a tyre's own drying behind it (a wheel's pass over a wet
  film, the water it throws and evaporates): the game's total per car stands for it.

**To ask the user**: a drying race at Brianza_JR and at Sardian Heights (`Weather` 6, or a session whose rain stops),
from the cockpit and the TV cameras: where the dry line forms and how wide, how many laps it takes, the parts in the
trees' and the buildings' shade drying later, the grip on the line against off it; the AI going back to its dry tyres;
the same with `~Dry Line="0"` and `~Sun Drying="0"` in `rfvita_options.ini` to see the game's.

## Rain on the cars (the port's own, after a clean-room spec)

3 December 2026. **This is not a feature of the game.** rFactor 1.255 keeps its cars dry in the rain: no water on a
body, no drop on a windscreen (`spec_meteo.md` §4.2); its wipers, when a car declares them (`WIPERLEFT`, `WIPERFIGHT`;
no installed car and no car of the mods read does), sweep without end from the car's creation, rain or not, with no
control and no weather input (`spec_meteo.md` §4.2, read again on 3 December 2026; the port moves them the same way,
`spin_draw.c` `spin_wipers_step`). The user's wish of 3 December 2026: the cars taking the rain as a known rain effect shows
it, made again after a clean-room behaviour spec of that effect (a description in prose of what it does, written for
the project; the port's author read none of that effect's code, programs or data, and nothing of it is copied). It
comes in three parts, all done (this section): the bodywork (Part 1), the windscreen with its wipers (Part 2), and the
camera's lens, the mirror and the drops leaving the cars (Part 3).

Image only: the simulation reads none of it (the bench and the smoke unchanged), no draw is taken from the game's random
numbers (`gamerand.h`: the drops' sequence is the port's own, named, `rainfx_maps.c`), nothing goes on the network.
Each piece is a named choice (below); at 0 the picture is the game's exactly, the programs' text the one before byte for
byte. PC 1, Vita 0.

**The weather's quantities** (`game/rainfx.c` `rainfx_frame`, called by `race.c` on the sky's clock and taken once a
frame by the frame's number, `rainfx_now`; the cars are captured twice a frame when the cockpit's rear view is drawn,
and until Part 2 the second call left the frame a step of 0: in the cockpit the tiled drops and the windscreen's water
then stood still):
- I, the rain's intensity: 0.05 √R, R the rain's rate of the port's weather (mm/h, `water.h` `water_rain_mmh`; the
  storm's 50 mm/h gives 0.354);
- W, the wetness: max(I, 0.2 w_off), w_off the game's track wetness (`spec_meteo.md` §2);
- E, the standing water: `~Standing Water`'s ponds' fill (summed twice a second), else I^0.1 followed with a lag;
- D, the dryness, 1 − sat(max(3 I, 100 W)): every wetness of a car is capped at 1 − D;
- q, the soft start, sat(80 I) I^0.15: the share of the 60 Hz steps a drop lands on the maps (below).

**Each vertex's exposure and heat** (`game/rainfx_expo.c` `rainfx_expo_model`, at a car model's load from `spin_rain.c`
`rain_expo_prepare`): how much of the sky each vertex of a model sees. 256 directions over the upper half of the sphere
(a spiral of the golden angle); for each, a depth map of the model seen from it (2,048 x 2,048, on the processor), each
vertex lifted 2 cm along its normal and counted when nothing of the car is in front of it; its exposure sat(count / (256
x 0.28)), on 7 bits. The shelters are the model's opaque parts of its nearest level of detail; the glass shelters only
what the cockpit's view draws (the cockpit's model, the steering wheel), tried a second time with it: a closed cabin
stays dry behind its windows, an open one takes the rain from above (the spec counts no windscreen as a shelter; without
the glass a closed car's dashboard took the rain through it: the port's choice). Its heat: within an ellipsoid about
each wheel (0.3 x 0.5 x 0.5 m, a heat of 0.5) and about each exhaust (the box of the car's `BACKFIRE` parts: 0.3 x 0.3 x
0.6 m, 0.3 m ahead of it, and a sphere of 0.15 m; 0.5 each). Made once per model on the processor's cores (1.1 to 1.6 s on
the author's machine for the cars tried), kept in the cache (`rainexp/<key>.bin`, the key a hash of the model's
vertices, faces, shelters and heat sources), read at the later loads; never without a renderer that draws it
(`gfx_rain_able`: the null renderer of the smoke and the dedicated server, the Vita). The lit programs fetch it per
vertex (a texture of the model's vertices, 1,024 a row: its first vertex and the part's class in a 32-byte block per
draw).

**Each car's wetness** (`game/rainfx_car.c` `rainfx_car_block`, from `spin_draw.c` `rain_car_bind` at each car's draw): a
map of 32 x 32 cells of the car seen from above (its box widened by 0.6 m), moved on at a pace by the car's distance
(every frame within 8 m, then every 2, 3, 4 and 10 frames). A cell wets under the open sky over its top (`~Rain
Shelter`'s map, `water_open`) times sat(10 I), and near a wheel by the water that wheel runs in at speed
(`water_car_wheels`): toward 0.8 of its exposure, at 0.1 a second; it dries at 0.0025 a second below half and at 0.02
above (the water running off), in steps of a quarter second (a car unseen for minutes catches up in 64 steps at
most), never past 1 − D. Its mean (the central 12 x 12 cells of the map halved) every 13 updates. A car first seen is as
wet as the weather (0.8 sat(10 max(I, W))). A replay going back keeps the maps. Its block for the programs (1,152 bytes
a car and a frame): the world into the car's frame, the map's box, the map's 1,024 bytes within 40 m (the mean
beyond), the heat's share (whole while the car moves; cut by its wetness when it stands), I, E.

**The wet materials** (`platforms/pc/src/vulkan/vk_prog_glsl.c` `k_car_rain`, `car_rain`, in place of the wet look's rule
for a car's part): its wetness is the vertex's exposure (twice it, at most 1) less its heat, times the car's map at the
point (bilinear between the cells' centres) within 40 m, its mean beyond. The paint and the glass darkened by 0.35 of
it, a rough surface (the tyres: a part on a wheel's corner) by 0.7; a film of water over it (the fixed drops' normals,
three ways in the car's frame: the top at 1 a metre, the sides at 1.8, their slope times 1.5); the sky and the scene
mirrored with Fresnel's term (`~Wet Reflections`' reflections when on, else the horizon's light), the sun's highlight
of power 80, all as much as the surface is wet.

**The drops and the streaks** (`~Rain Car Drops`; the landings and the runs `game/rainfx_maps.c`, the maps
`platforms/pc/src/vulkan/vk_rain.c`). Two maps repeated over every car, moved on at 60 Hz (four steps a frame at most):
- the drops' map (1,024 x 1,024): at a step a drop lands with the probability q (its size at random, int(20 s²) small
  ones about it), drawn as an ellipse with a ragged edge; its state spreads (each texel the mean of itself and its four
  neighbours two texels away), a fresh drop becomes film, the film thins by 0.02 a step, the spreading's speed is ten
  times the film's rise at the texel in the step (the spec's "the mean less G" read with G what the texel held: read
  with G after the thinning it would be 0.2 wherever a film lies and put every film under the drops' mask); its picture
  the normal at three scales flattened where the film lies, the cover, the height;
- the streaks' map (2,048 x 2,048): a drop big enough runs (its threshold 0.99 down to 0.93: lower at speed, the least
  at 200 km/h of the player's car, and lower in a heavy rain), and a drop resting where another lands runs too; a run
  goes mostly down, turned aside by the noise of its place, at 0.01 to 0.4 of the map a second, for a second (4,000 at
  most, the spec's budget; past 3,800 they age ten times faster), drawing its trail; the trails fade by 0.04 a step,
  never above 0.8;
- a fixed drops' texture (1,024 x 1,024, 2,600 round caps, made once by the port's own sequence) for the film above.
Nothing is made before the first rain of the run; 10 s after the last drop or run the steps stop until the next.

The lit programs read them in the car's frame turned with its speed (steps of a sixth of 200 km/h either way, each
step's angle sign(x) (√|x| + |x|) / 2 rad, the two steps about the speed blended by sat(3 frac(s) − 1)): on the top
(facing up past 0.4, within 30 m, faded from 20 m) the drops' map at 1.8 a metre, two readings offset by a noise of the
place (eight steps) blended; on the sides (facing up under 0.8, within 20 m, faded from 14 m) the streaks' map on the
side's plane, the two nearest of four diagonals blended, at 2.25 a metre; top and sides blended by sat((up − 0.4) 2.5);
their mask sat(4 a − 6 (1 − e sat(5 up + 3))), e the open sky over the point times the vertex's exposure, the strength
and sat(10 I); each drop a lens of water on the wet surface: one surface and one mirror, the drops' normal mixed into
the film's by the mask, the surface at least as wet as the mask, the sun's highlight of power 250 in place of 80 by the
mask. The spec mirrors the drops' cubemap at its 5.5th level; the port, which has no cubemap, mirrors what the wet
surface mirrors (`~Wet Reflections`): a second mirror added over the wet one made grey patches wherever the mask lay
(seen and corrected on 3 December 2026).
The maps are read with the gradients of the point on the screen, taken at the program's head. Not on a car's own glass
seen from inside it, nor on the glass that holds the windscreen's water (below): one set of drops there, not two.

**What the water mirrors** (4 December 2026, the user's report of the same evening on Shift Street's 360 Modena in the
storm, seen from outside: "the rain's shader on the car is great, but the drops are perhaps slightly too white"). A
drop is water: it shows the paint under it, the scene about the car mirrored by Fresnel's term, the sun only where it
lights (the spec's 7.5 and 4.2: its mirror is a cubemap of the car's surroundings). Measured first, on `main`: in the
user's picture (the storm, the sun hidden: his session's `sun seen 0.00`, so no highlight) the drops' far rims at 0.60
(linear luminance, the hood's 99th percentile), 24 times the sky above them (0.025); in a marked test copy with the
series' own programs (Shift Street's `ShadersDir`, the rain drawn over them) in the same storm (`weather=3`, the
weather's seed fixed, a 15:00 start), the hood's 99th percentile at 0.356 and its 99.9th at 0.699 under a sky of 0.14,
and seen from low in front the whole screen turning white within seconds, again and again. The cause: the mirror reads
the last picture (`~Wet Reflections`), and the car's own water is in it. A ray the water's normal sends into the part's
own surface (a drop's far rim, the film's slope, seen grazing) was marched as it was and met at its first step the
surface it left; a ray grazing past the car's edge, or going on along the view, read the car's own pixel or its
neighbour's. Either way a drop's rim took its own light of the frame before, frame after frame toward c / (1 - F):
white rims, and where the rain is drawn over a mod's programs (its premultiplied output adds to the picture) the post's
veil over the whole screen. The two rules since (`vk_prog_glsl.c` `k_car_env`, read by `car_rain_terms` and by the
windscreen's water seen from outside, `glass_fragment_glsl`):
- a ray sent below the surface's plane does not leave the car: the lacquer or the glass under the water sends it back
  up, mirrored by that plane, by their own Fresnel term (Schlick's with n 1.5: 0.04 facing, 1 grazing), the rest going
  into the paint the pixel already shows;
- the water mirrors the car's surroundings, never the car itself: the march (`car_trace`, `ssr_trace`'s) ends without a
  hit where it meets the car, and the picture in the ray's direction, then along its azimuth down to the horizon
  (`car_far`, `ssr_sky`'s and `ssr_far`'s rules), skips what is the car's. A point of the eye's space is the car's when
  it lies over the body's footprint (the wetness map's box less its 0.6 m widening on each side, `rainfx_car.c`
  `RC_WIDEN`) within the box's diagonal of the mirroring point (`car_self`); a point of the last picture is taken in the
  direction it was read in, at its depth, the eye taken as still (`car_seen`).

No number was set by eye: the spec's terms are unchanged, the lacquer's and the glass's Fresnel term added. Measured
after, the same test words: the hood's 99th percentile 0.109 and 99.9th 0.146 (the sky's 99th 0.144, its median 0.080;
the hood's median 0.0192 against 0.0194 before: the paint and the film as they were); seen from low in front, 32
pictures over 3 s, the frames' means of 31 to 42 (sRGB) where they ran from 31 to 255 (6 of them white over more than
half the screen), no pixel saturated; with the port's own programs only (no `ShadersDir`), the hood's 99.9th
percentile from 0.215 to 0.085. The sun's highlight stays where it lights: at noon
under a clear sky (`skytest=0,-1,0,0`, the sun seen 0.87) the drops' glints on the hood and the doors, the sun's
colour (the clear sky's, `s.sc`). The spec's own rule does not make the drops too white; the port's reading of the
last picture did. Its cost: a depth read more where the picture is read in the ray's direction, a few products a
sample; not measured apart.

**Every material takes the rain, whatever program draws it** (3 December 2026, the user's report of the same day: "on
the Golf 2 there are no drops, neither on the windscreen nor on the body"). The rain on the cars was written into the
lit programs of the port's own families (`vk_prog_glsl.c` `rain_reads`): a car's part drawn by any other program stayed as
the game draws it. The Golf GTI 16v Mk2 of Shift Street (`Golf92_01.veh`, in `rFactor SSTR.zip`) is drawn for a good
part by the mod's own HLSL shaders: its body (`WCCARBODY`, `SSTRDX9GENERIC01T0S0CUBE`), its windows (`GENERIC_WINDOWS`,
`SSTRDX9GENERIC03T0S0CUBE`), its lamps' glass and its cabin (`L2BUMPSPECMAPT0CUSTOM`...): 23 of its race model's 59
materials, 32.4 m² of its 90.7 (test word `matrain`, below). The causes, each seen:
- a draw of a mod's program never took the rain: the backend's draw of a mod's program returned before it, and its
  shader has none (`vk_hlsl.c`);
- the windscreen's water is drawn over the glass's draws (`vk_frame_rain.c` `vk_glass_over`), but not over a mod's: the Golf's glass, drawn
  by the mod's shader, had its water simulated every frame (its emission, its passes, the lines of the log) and never
  drawn;
- a mod's program never received the part's model-view nor the view's frame (the common code gives them to the mod's
  registers, `hlsl_modelview`, `hlsl_material`): a water drawn over its draw with the program's own copies fell outside
  the view (the first try of this work: the body unchanged, the frame's counters showing the draws).
None of the leads the user's log suggested was the cause: the Golf's exposure is made (its body's mean 0.96), its
cockpit is closed (a roof over it, its windows' water and wiper made), and its parts of the cockpit's view stay dry
behind its glass (their exposure 0.00 to 0.07, the glass 0.83). The drizzle of the user's session (I 0.048) shows fewer
drops, not none: the body's drops take sat(10 I) = 0.5 of their mask and the windscreen's landings fall with A (the
spec's numbers); with the Golf's programs taking the rain they show on its roof, its body and its windscreen.

The rule, one for every car (no car, file or material named): a car's part whose program does not read the rain (a mod's
own shader, a program of the port's lit by no light: a cockpit's `L0NoLighting` faces and mirrors) has it drawn over
each of its draws by the port's own program (`vk_prog_glsl.c` `rain_over_vertex_glsl`, `vk_frame_rain.c` `vk_rain_over`;
`gfx.h` `gfx_prog_reads_rain`): right after the draw, the same vertices and indices, the part's model-view and the
view's frame (which the common code now gives a mod's program too, `shaders.c` `rain_over_on`), the part's exposure,
heat and class as the lit programs fetch them; the lit programs' own terms of the water (`car_rain_terms`: the share of
the surface's colour the water keeps, the light it adds) premultiplied over what the draw left, through the fog as the
lit programs' fog takes them; the depth tested as the part's, not written, two steps nearer (a mod's vertex shader makes
its position from its own registers). Only where the material draws (`gfx.h` `gfx_rain_part_cover`): its base map's
alpha cut by the material's alpha test, and on a blended part the water weighted by it as the blend weights the lit
programs' own. The common code names the base map's uv pair by its number, as `gfx.h` asks (`shaders.h`
`rvert_base_pair`); until 14 December 2026 it gave the pair's offset in the vertex (28 bytes), which the backend refused
as no pair: no part had its cover, and the water was drawn over the whole of each drawn triangle, the transparent texels
of a blended or tested part included (the user's capture of the GT mod's Ferrari 550 at rest in the rain: a wet
rectangle where its exhaust's flame, a blended picture empty while it does not fire, is drawn; corrected). The
windscreen's water is drawn over a mod's glass the same way (its position from the layout's first array). A part that is
light, not a surface, takes no water whatever its program (`GFX_RAIN_LIGHT`, `spin_rain.c` `rain_expo_prepare`): a
lamp's glow (a blended part of an instance the game switches as a light) or a part blended by adding its light (its
destination's factor one: the Golf's flares `FLARER`, `FLAREF`, its `REARGLOWR2`); before, the lit programs gave such
quads a wet sheen, and the water drawn over them showed their whole rectangle (seen on the Golf's rear, corrected).
Drawn only while the car holds water or the rain falls on it (its mean, I or a cell of its map); a triangle none of
whose vertices sees the sky takes none (cut before the sun's share is read). In the dry nothing more is drawn; at 0
(`~Rain Car Wetness`), nothing is made.

**The cars surveyed** (`matsurvey matrainonly`, each series' cars loaded as a session loads them, the user's mods read
in place: rFactor's own 308 cars under `ANY_DEV_ONLY.rfm`, Shift Street's 1,330, RallyWorld's 1,977; 3,615 race models):
- materials drawn by a mod's own shader, dry before and now drawn over: Shift Street 857 cars, 4,145 materials (the
  mod's `SSTRDX9GENERIC01T0S0CUBE` alone 1,684, its windows' `SSTRDX9GENERIC03T0S0CUBE` 268, `L2SRW_WINDOW` 181...);
  rFactor's cars and RallyWorld's none (their materials are the port's families);
- materials drawn by a program of the port's lit by no light, dry before and now drawn over: rFactor's 100 cars (each a
  cockpit's mirror, `L1NoLightingT0`), Shift Street's 41 cars (70: `L0NoLighting` faces and mirrors), RallyWorld's 44
  (56);
- the windscreen's water drawn over a mod's glass, unseen before: Shift Street's 581 cars;
- materials without a program, or with one that reads no rain: none in any series (every car's material has a program
  at `ShaderLevel` 3);
- lights that take no water (a lamp's glow, a part adding its light): rFactor's 237 cars, Shift Street's 1,245,
  RallyWorld's 1,901;
- outside parts facing up over the body's middle left dry by their exposure: rFactor's 9 cars (slivers of the Esperante
  cabrio's body, 0.00 m²), Shift Street's 103 (146 parts, 47.9 m²), RallyWorld's 109 (137 parts, 66.8 m²): not the
  port's, the model's own geometry covers them: an engine under its bonnet (the Camaro SS of RallyWorld, 4.55 m²), the
  body's inner panels and the cabin's surfaces the outside's view draws too (the BMW CSL 3.0, the Alpina B6 GT3 and
  the Bentley of RallyWorld: their dry parts no higher than 0.62 of the body's height, under the bonnet and the boot;
  their roofs take the rain), a few badges;
- the cabin's glass without the windscreen's water: Shift Street's 16 cars (247 parts), RallyWorld's 13 (57): the
  unwrap's own rule (an island under 20 cm² or folding: a dash's LEDs and rev bars, a visor, a single-seater's small
  screen), their tiled drops kept; closed cars with no glass's unwrap: Shift Street's 8 and RallyWorld's 2, models with
  no blended glass over the body's middle (a quad, a snowmobile, two buggies, a sprint car; a DeLorean, a Reliant Robin,
  a Corolla S2000 whose windows are not blended: no glass by the port's rule).
Found on the way, not a dry part: some closed cars' cockpits taken for open ones (their view's mean exposure over 0.25
and no roof found by `rain_roof_over_cockpit`: Shift Street's Lancia 037, Charger 68, Bentley Arnage, Aston Martin DB5):
they took no wiper and their lens drops showed in the cabin. Corrected on 4 December 2026: the sky is sought over the
driver's eye (below, "The sky over the driver").

**The windscreen's glass and its unwrap** (`~Rain Windscreen`; `game/rainfx_glass.c`, at a car model's load from
`spin.c`; the spec's 9.1 to 9.3). The glass is the model's blended parts of its nearest level of detail whose middle
stands above half the body's height (the cabin's windows, not the lamps' covers), not a wheel's, a wiper's or a lamp
instance's (their glow quads are blended too); the cockpit view's parts are marked. A car's wiper file may change that
finding a part at a time (its `[Glass]`, `~Wiper Files`: "The race wipes as the tool does, the glass chosen, the blades
from the cockpit"). A cockpit is open when its opaque
parts' mean exposure passes 0.25 (the Esperante coupe 0.17, its cabrio 0.50) and the body leaves the sky over the
driver open (below, "The sky over the driver"). The unwrap is the port's own (no library):
each part's islands (triangles joined by shared vertices) flattened by a least squares conformal map (Lévy et al.,
2002: two equations a triangle in its own plane, two vertices pinned at the ends of the main axis, solved by conjugate
gradients from the plane's fit), the plane's fit kept where it folds less, an island that folds either way or under 20
cm² left out; every island at the metric scale, turned along its main axis, packed in shelves with a gutter of 8 texels
of 2,048. A glass drawn twice (the cockpit's mesh and the body's, its two faces) takes its places from the island it
lies on (each vertex within 5 cm), so that every layer shows the same water. The scale s = 1.5083317 √(the atlas's area
/ the glass's area) (the coupe 3.06 m² of glass, s 0.611; the cabrio 2.02 m², s 0.840); the places in a texture of 1,024
vertices a row (16 bits each), kept in the cache (`rainglass/<key>.bin`: the unwrap is the model's, its liveries share
it). When a car becomes the one the camera follows, five fixed maps of 512 x 512 are drawn on the processor (the place,
the exposure, the outward normal, the edge, the tangent and the map's local scale, the zones: open, the default lifted
zone), dilated by 2 texels. The wipers' sweep was a sixth zone until 4 December 2026, fixed when the maps were made;
the graphics card now tests each texel against the wipers every frame ("The wiped surface follows the blades" below).

**The sky over the driver** (`spin_rain.c` `rain_roof_over_cockpit`, `rain_driver_eye`; 4 December 2026). A cockpit whose
view's parts see the sky (their mean exposure over 0.25) is still closed when the body covers the sky over the driver:
of 61 directions from the driver's eye within 30 degrees of the vertical (rings every 7.5 degrees: 1, 6, 12, 18 and 24
directions), three quarters or more (46) meet a triangle of the model's nearest level (opaque or glass). A closed car's
roof and windows meet all of them (nearly every closed car surveyed: 61); an open car's windscreen frame ahead of the
eye, a roll hoop or an airbox behind it meet fewer than two thirds (38 at most among the open cars below). The eye is
the cockpit camera's at rest (`race_cameras.c` `race_vehicle_eye`: the cockpit info's `Eyepoint` plus the vehicle's `COCKPIT`
camera's `PositionOffset`, read as the car's load reads them, spec_cameras §4.1 and §4.2, without the seat's setting,
the head's movement or the vibration; a vehicle that gives neither, the game's base point without a cockpit file: the
centre of its four wheels + 0.75 m): the camera's offset counts (the Charger 68's `Eyepoint` stands over its roof, its
camera 0.55 m lower). Each part is laid out where the game draws it (`SpinPart.lay`: a mesh moved by its own matrix, two
of Shift Street's bodies by 0.45 m); a wheel's corner (its tyre, its spindle) and the driver's own instances (`HELMET`,
`BODY`, or `DRIVER` without one, `ARMS`: the eye is inside the helmet) are no roof. The eye inside a shell, every
direction down to the horizon (469 directions on the same rings, down to 72) met within 0.25 m of it (a head's size):
a head modelled with the body or the cockpit and not named as the driver's, or a piece of the body around a camera
set behind the driver; the shell is no roof: a direction counts when it meets a surface farther than the farthest of
the directions' nearest ones, or a mesh that does not close every direction within 0.25 m by itself (the DeLoreans of
Shift Street keep their roof, the Stratos of RallyWorld its roof beyond the head of its body's driver).

Until that day five rays rose straight up from 0.3 m above the middle of the cockpit view's parts: most of their
vertices are the dashboard's, so that middle lay ahead of the driver, under the windscreen, which stands less than
0.3 m above it there (the Lancia 037: the middle at 0.46 m, the glass's top at 0.72 m, the rays from 0.76 m; the
Charger 68: 0.07 m, 0.32 m and 0.37 m; Shift Street's Lamborghini Diablo SV: 0.49 m, 0.71 to 0.78 m and 0.79 m): the
rays started above the glass and ahead of the roof, and closed cars were taken for open ones, while the same middle
under a roadster's windscreen frame or a single-seater's cowl gave open cars a roof.

How the ambiguous ones are classed, from their models alone (each read in the survey's words, the cover of 61): a
convertible, a roadster or a speedster whose model has no roof is open (Shift Street's Ferrari 458 Spider 0, Alfa
Romeo 8C Spider 28, Aston Martin DBS 0, Lamborghini LP570 Spyder 0, Audi R8 Spyder 0, Mercedes SLR Stirling Moss 8;
rFactor's Panoz Esperante roadsters and its pace car: 0); a coupe-cabriolet whose model has its roof down is open (Shift Street's Peugeot 307 CC: 38, its
windscreen's frame and the folded roof, nothing straight over the eye); a targa whose model has its panels off is
open (the Porsche 918 Spyder of Shift Street and of RallyWorld: 0), with its panel on closed (Shift Street's Porsche
911 Targa 1974: 61); a roll cage without a roof is open (the Ariel Atom: 4); a car whose model has its roof is closed
whatever its windows let in (the Golf of Shift Street, the Lancia 037, the Porsche Boxster of RallyWorld: 61); a sprint
car's top wing over the driver is a roof (48: closed, as before). Shift Street's Alfa Romeo 2300 Touring (`ALFA23`),
reported with the closed cars, is open: its model has nothing over the eye but the driver's helmet (0), and its own
cockpit view shows the sky over a low windscreen. The user decides these; the rule is the same for every car.

The survey (`matsurvey matrainonly`, before: main c651d124, after: this rule):
- Shift Street (1,330 cars): open 150 before, 116 after. 66 cars of 43 models become closed (the Lancia 037, the
  Charger 68, the Bentley Arnage, the Aston Martin DB5, the Diablo SV, the Bugatti Veyron, the Ferrari F40 and F50 GT,
  the Lamborghini Miura, the Lancia Stratos, the Maserati Ghibli and MC12 GT1, the muscle cars, the Porsche 904, the
  Saleen S7...); 32 cars of 27 models become open (the convertibles, roadsters and
  speedsters above, the pre-war Grand Prix cars, the MG TC, the Austin-Healey 100, the 1953 Corvette, the Morgan 3
  Wheeler, the Tron cars, a horse carriage). Of the 556 cars whose view sees the sky, 440 are closed by their roof (436 at
  61, the others 48 to 60) and 116 open (96 at 0, the others 3 to 38).
- RallyWorld (1,977 cars): open 261 before, 79 after. 186 cars of 60 models become closed (the group B and group A
  cars, the kit cars, the kartcross buggies and their roofs, the Race of Champions coupes and GT cars...); 4 become
  open (the Porsche 918 Spyder). Of the 738 cars whose view sees the sky, 659 are closed at 61 and 79 open at 0 (the
  hill-climb single-seaters and open prototypes: Osella, Radical, F2, F3000, BT52, Ferrari 333 SP).
- rFactor (308 cars): open 72 before, 73 after: the Panoz pace car, a roadster, becomes open; none becomes closed. The
  73 whose view sees the sky are all open at 0 (the Formula BMW, Formula IS, rF3 and rTrainer single-seaters, the
  Esperante roadsters); the other 235 never see it (their view's mean exposure 0.25 or less), as before.
- Left, open cars classed closed (3 models, 8 cars), each by its own camera: the Red Bull of Shift Street's F1 2016
  (its cockpit camera 0.6 m behind the other teams', inside the engine cover: every direction met within 0.38 m), the
  Lola B2K10 of Shift Street (its camera under the closed passenger side's cover) and RallyWorld's hill-climb WSL (6
  liveries: the eye inside the body, every direction met within 0.50 m). Tried and not kept: counting only the faces
  drawn toward the eye (the side a culled material shows) opens 7 of them, but 11 closed models whose roofs have outer
  faces only (Shift Street's two Civics, McLaren 570GT, Berlingo, F100, 308 GTI, Prelude, R5, Zonda C12;
  RallyWorld's Peugeot 905 Evo and Mazda Furai) open with them.

**The water on the windscreen** (`~Rain Windscreen`; `platforms/pc/src/vulkan/vk_glass.c`, every frame on the graphics
card before the views; the spec's 9.4 to 9.6, 12.0 and 12.1). Only the glass of the car the camera follows holds this
water (one set of passes, the other cars keep the tiled drops):
- the spray's source: the glass seen from above in the car's frame (256 x 256): the parcels of `~Spray Drops` within 1 m
  above the glass's box and 2 m below (`splash.c` `splash_spray_near`), their velocity and amount; projected into the
  atlas (512 x 512) with the exposure e: the amount a (1 − 0.5 e) + 0.5 e, the fog, the impact's cosine and speed;
- the drops: 40,960 places (the spec's 40,000), one pass a frame: the candidates landing (lerp(22,500, 67,500, A) dt
  sat(ratio) / s² of them, times sat(120 dt); the probability the soft start times E; the share of the speed (ratio − 1)
  / ratio; round fresh ones sat(1.111 − 0.02 v)), the rain's and the speed's tested against the glass's facing and its
  exposure, the spray's by the impact's angle (a fifth of the grazing ones bounce for 0.5 s), kept anyway where water
  already lies; then every drop moved on in the spec's order: the dry weather, the clinging, the zones, the ageing with
  the budget (0.4 + 0.6 I) x 40,000, the film taking 70 %, the edge, the air; the car ahead's spray; an open glass's
  edge; the forces (1 g, 0.8 of the car's accelerations, the air squared x 0.0005 and the headwind's lift, projected on
  the glass), the side push past ±0.7 and three probes ahead; the friction, the flow, the move capped at 0.008 of the
  atlas a sixtieth of a second;
- the water (two pictures of 2,048 x 2,048 times min(1 / s, 1), with their levels): faded by lerp(0.05, 0.4) / s a
  sixtieth of a second (a noise of the place choosing between them), held under 1 − D, the drops drawn into it (each a
  round lens stretched along its way, its outline ragged, a ring when fresh, its radius from its volume and its spread);
  the final map from it (the water's normal and height);
- the film (the water blurred, 16 readings in a disc) and the fog, which rises toward the breath's and the spray's and
  fades by 0.01 a step of the 5 Hz timer.

The glass is drawn with it by a program of its own over each draw of that car's glass, whatever the material's program
(`vk_prog_glsl.c` `glass_vertex_glsl`; the cockpit's windscreen of the Esperante coupe is drawn by an unlit program, which
reads no light at all): the place and the glass's normal by the vertex's index, the water's normal the glass's tilted by
the final map's slope; the wet look's mirror on the drops (Fresnel's term), the sun's highlight of power 250, the fog
and the film a veil, all by the weather's √(1 − D).

**The view through the drops** (`~Rain Glass Refraction`, the spec's 9.6): from the cockpit, what is behind the glass is
bent through each drop: the screen copied once before the glass is drawn, read where the ray leaving the water goes (a
thin prism's (n − 1) = 0.33 times the tilt, through the view's projection), nothing past water's critical angle at a
drop's steep rim (it mirrors the cabin). Each drop shows the scene upside down, the ground in its top half, as on a real
windscreen.

**The breath** (`~Rain Breath Fog`, the spec's 9.5): 10 cm before the driver's eye, its phase turning at π b + (π / 2)
(1 − b) a second, b = 0.5 (a breath every 2.7 s), its fog 0.2 sat(sin(phase)) sat(2 − 0.18 v), v the car's speed in m/s
(gone at 40 km/h); a sphere of 0.2 m about the mouth, its edge ragged.

**The wipers** (`~Rain Wipers`, the spec's 10.1 to 10.5 and the wipers' step of its 12.1). The game's own wipers are the
instances `WIPERLEFT` and `WIPERFIGHT` (the second name as the executable spells it) that `sub_58D890` turns, every frame,
whatever the weather, from their first angle to their second at their second rate and back, about the model's y axis
through their origin (`sub_5D2E50`); `WIPERREAR` is not moved. The port moves them the same way (`rearview.c`
`rv_wiper_step`, `spin_draw.c` `spin_wipers_step`), and a model that has them hands their sweep to the water (`spin_wipers.c`
`rain_own_wipers`, at the model's load, before its meshes go to the graphics card: the pivot, the reach (a wiper
file's, else from the turned parts' farthest vertex) and the blade's own line, `wiper_line`: "The wiped surface follows
the blades" below). No installed car and no
car of the mods read names those instances (Shift_Street's `WIPERLF`, `WIPERRF`, `WIPERCR` are meshes the game never
turns), so, as the spec advises where a car has no wiper's animation (its 18.4), every closed car takes one wiper made
by the port from its windscreen (`rainfx_glass.c` `glass_wipers_deduce`): the largest connected piece of forward-facing
glass (its normal ahead past 0.4, not facing down past 0.2, corners joined at 1 mm), at least 0.12 m², 0.5 m wide and
0.25 m high in its middle; its plane through the area's centroid along the mean normal; the pivot 3 cm under the lowest
edge's middle; one arm (a race car's single central wiper) of min(the middle's height − 0.08, half the width − 0.06) m,
its blade the outer 65 %, a sweep of 164° from 8° above the rest line, its law (1 − cos 2π φ) / 2. Drawn black (a blade
of 18 x 14 mm along the glass, an arm 16 to 28 mm above it) after the opaque parts, within 80 m, while the track holds
water. On the graphics card:
- the wipers' buffer (512 x 512 over the atlas): each texel of the glass tested against every wiper as the frame gives
  it, covered when within the blade's span and between the blade's angles at the last frame and now (the whole sector it
  went over: no place skipped however fast it turns), its angle counted from the blade's own line at its distance from
  the pivot, with the move that puts a drop there just ahead of the blade;
- the drops under a turning blade: carried with it (1 % of those it meets, until it stops) or pushed just ahead of it,
  their own velocity then 1 to 10 % of the blade's, their volume kept, gone if pushed off the glass; under a still blade
  pushed out; the water under the blade wiped, its film and its fog too (the spec's 9.4, 8: "combined with the blade";
  the fog rises again at its own pace);
- the traces (1,024 x 1,024, with their levels): where a blade passes, its streaks (a fixed noise along its arm, the
  blade's wear, times the water it wiped), faded by 0.04 a step of the 5 Hz timer, read blurred as a veil; beside
  them, each texel's time since a blade last passed (a 255th a step of the 40 Hz timer, 6.4 s at most);
- the arc behind a blade: a drop landing in the wipers' sweep is kept by sat(the time since a blade last passed there x
  0.5 sat(5 I)), the pace the other cars' wiped arcs fill again at (below): behind the blade the glass is clear, a few
  thin streaks on it, and the drops come back over 2 s of heavy rain (8 s of drizzle).
They start and stop with the weather (the spec's 10.5 without the player's control, which the game does not have): on
when I or W pass 0.003, off when both are under 0.002; a cycle of 1.2 s when I ≥ 0.1, else 2 s (the two speeds of
FMVSS 104); each car's start delayed by its own share of a cycle (fract((its slot + 1) 0.618)). The other cars' glass
(the spec's 10.4): their wiped arcs, the glass's whole water held off where a blade passed (the film's wetness, so its
darkening, its mirror and its fixed drops' slope, and the drops) and filled again in 2 s of heavy rain (sat(the time
since the blade x 0.5 sat(5 I))), from each wiper's phase and parked time in the car's block (`vk_prog_glsl.c` `car_wipe`);
the same on the glass of the car the camera follows seen from outside, whose film lies under the windscreen's water.
Until 4 December 2026 only the drops were held off: the film's fixed drops stayed behind the blade ("The race wipes as
the tool does, the glass chosen, the blades from the cockpit", below).

The wiped arc (3 December 2026, the user's report of the same day: "I see the sweep with its surface, but the rain is
not really wiped, or not enough, when the blade passes"). The blade did wipe: a run where no drop may land in the
wipers' sweep showed the arc clear behind it, the water pushed to its ends. What hid it: the landings. With the spec's
numbers (lerp(22,500, 67,500, A) candidates a second over the atlas, some 17,000 a square metre of glass in the rain,
each fresh impact drawn up to 8.6 times its radius while it gathers) the arc behind the blade was covered again within a
tenth of a second, as wet as ahead of it; then the fog's veil (0.3 of the fog's colour where the rain reaches the glass)
lay on the arc, never wiped. Tried and left: the traces off (the same picture), the fresh impacts gathering five times
faster (the arc barely clearer). The rule since: the arc behind a blade fills again at the pace the port gives the
other cars' wiped arcs (the spec's 10.4: the drops' landings in the sweep kept by sat(the time since a blade passed x
0.5 sat(5 I))), and the blade takes the film and the fog with the water (the spec's 9.4, 8); the spec's emission, sizes
and squash are kept. The car's own wipers (`WIPERLEFT`, `WIPERFIGHT`) go through the same buffer and the same rule
(their angles in place of the port's); no installed car carries them: tried by reading. Seen on the Golf of Shift
Street in the rain and the storm, from its cockpit, a picture every 0.04 s through a sweep, before and after.

**The drops on the lens** (`~Rain Lens Drops`, the spec's 11.1 and 12.4; `game/rainfx_lens.c`, from `race_draw.c`
`lens_drops` over the main view just drawn, before the 2D): up to 512 drops on the view, simulated on the processor on
the sky's clock (a paused replay holds them), drawn as the sky's kind 9 with the scene's copy under them. Each 1/120 s a
candidate at a random point of the view, 1 m ahead of the camera, born with the spec's count exposure × sat(0.2 − 2 cos
t) × flux × (0.1 + 0.9 (x + 0.1 slip)²) × (0.33 + 0.67 x²) (x the point's place across the view, −1..1; t the angle
between the camera's axis and the rain's way against it; the flux (I / fall) √(v² + fall²), v the camera's speed; the
exposure 4 samples of `~Rain Shelter`'s map along the rain's way, none under the followed car's box for a camera outside
it); the spray's parcels (`~Spray Drops`) coming at the lens always give drops. A drop clings while its reserve lasts,
then slides at gravity × 0.05 + the air × 0.04 − 2 × the camera's acceleration (g) in the camera's axes, the head wind
pushing it out from the centre and up; it lives 1 to 2 s (20 times faster past rank 384), then its water falls 2 a
second. Near (the car's cameras: an open car's cockpit, the nose, the onboard and chase cameras): a bump of radius 0.07
of the view's height, twice that at birth, the copy read moved by −3 h × slope × 3.5 and blurred as its level 6 h, its
alpha sat(6 h). Far (the track's cameras): radius 0.03, the copy turned over about the drop's centre. None in a closed
cabin (the cockpit and TV cockpit of a car whose glass's water saw it closed, else whose body covers its front tyres):
the windscreen's water stands for them. The drops on the screen (`~Raindrops On Screen`) are left out where these are
drawn.

**The drops on the mirror** (`~Rain Mirror Drops`, the spec's 11.2; `rainfx_lens.c` `rainfx_mirror_draw`, from `race_draw.c`
`mirror_exec` into the rear view's map just drawn, while I is over 0.001): the map copied (`gfx_target_copy`, a copy of
the render target bound, its size and colour), then one quad over it (the sky's kind 10). Four layers of drops, each its
cells across the mirror's height and its speed: 2.54 and 0.127, 7.42 and 0.371, 22.78 and 1.139, 67.42 and 3.371; the
cells laid in the mirror's heights (its width the aspect its two fields give, 64° by 14° by default); each cell's drop
at its own place (0.5 + 0.3 (sin 3 × 2π h, cos 7 × 2π h) of the cell, h the cell's value), in one of 8 states as the
layer runs by (a new value each eighth of an 8-cell run), there with the chance I^0.4 × 0.3 + 0.7, its radius 0.12 to
0.32 of the cell, its edge from 0.6 of it, weighing 0.35. The layers run along the rain's way against the mirror's
camera as its picture shows it (the fall, the ground's wind and the camera's velocity; turned over with the picture;
straight down when it shows none), by the fall run by (10 + 15 I metres a second of the sky's clock) times their speed.
A drop's colour: the mirror's picture blurred under it (32 samples over 0.02 × 0.2 of the map, each weighing 1 + its
luminance), x / (1 + x) in the world's HDR picture (`~Tone Mapping`), 30 % toward the scene's ambient; its alpha the
drops × (0.5 + 0.5 I).

**The drops leaving the cars** (`~Rain Car Drips`, the spec's 12.2; `game/rainfx_drips.c`: each model's sources at its
load from `spin_rain.c` `rain_expo_prepare`, each car of the frame from `rain_car_bind`, the frame's step and the draw from
`track.c` in the main view's last bucket, after the rain's streaks): up to 2,000 drops (the effect's limit; the choice's
value) and 512 rings, on the processor, on the sky's clock. The sources, from each car within 20 m of the eye, each
1/120 s (the spec's 12.0 step):
- its wet body: 512 points drawn by their areas on its opaque surfaces of the nearest level of detail facing up (the
  face's normal 0.5 or more up) under 0.8 m over its lowest point, not its wheels nor what only the cockpit's view
  draws; a point kept by its wetness map's cell (§8 of the spec, Part 1's map); two candidates a step at 30 m/s and
  over, half a candidate at rest; born 2 mm off the surface, leaving it along its normal at 0.2 to 0.8 m/s, with the
  car's velocity;
- its edges: 256 points drawn by their lengths on the edges of its surfaces facing up where no other face of the part
  facing up continues them (a boundary, or a crease to a face that faces sideways or down: a wing's edges, the roof's);
  once the car is soaked (its mean past half: the water runs off), a candidate a step kept by sat(2 (w − 0.5)), falling
  from 2 mm under the edge, living 2 s (the spec's slow ones);
- its wheel arches: each wheel's carried water (the spec's accumulator: down by e^(−6 dt), its (1 − sat(1.5 dt))⁴ a
  frame written per second; up by the water's depth under it in metres × its turn in rad/s × 3 dt × the speed) drips
  from over the tyre (5 % out of its radius, along its length) while it is under 0.15, that many × 15 drops a step;
  over 0.15 the tread throws it, which is `~Spray Drops`' part (below);
- the open glass of the car the camera follows (`~Rain Windscreen`, an open cockpit's zones): the drops that reach an
  open edge of the glass (the spec's 12.1, step 7) go on as 3D drops from that edge, down its slope (their velocity
  along the glass and 0.3 m/s down the force on the water), living 2 s. The drops' pass lists them on the graphics card
  (64 a frame, by an atomic counter into a buffer of the host's memory, one list a frame's slot) and the processor reads
  a slot's list when the slot comes round again (its frame done: read without waiting, a frame or two late).
Each drop: a radius of 1 to 2 mm; its life 1, falling 2 a second (0.5 the slow ones, 20 past rank 0.75 × the limit);
its velocity toward the ground's wind at 0.5 a second times its age; the four nearest cars' air: a bubble of 4 √s m (s =
sat(speed / 90 − 0.05), the speed in m/s) pushing it out from the car's centre (10 s f m/s², f its depth in the
bubble) and carrying it at the car's velocity (at 4 f a second); gone in a wheel's sphere of the eight nearest cars, and
in the closed cabin of the car the camera follows seen from inside it (within its glass's box, under its top: the
spec's "behind its occlusion"); the gravity; within 5 mm of the road's plane under the car it left (the plane through
the car's wheels' lowest points along its up, the spray's rule) it lands: a ring on the wet road (W over 0), 0.5 s, its
radius 4 cm × (0.25 + 0.75 t) growing as it fades ((1 − t)², t its age over 0.5 s). Drawn the farthest first (the
spec's sort), the sky's kind 11: a quad facing the eye, 4 radii wide, stretched along the drop's velocity against the
car it left over 0.01 s; a drop under three quarters of a pixel drawn at that size, its alpha its share of it; its
outline ragged by a noise of its angle (12 % of its radius), its edge soft from three quarters; lit as a ball of water:
the light seen through it at its middle, the light it mirrors toward its rim (Schlick's Fresnel of water, 0.02), the
sun's glint where its normal halves the sun's way and the eye's; in the fog of its distance. A ring: its wall a fifth of
its radius, the light it mirrors, alpha 0.6.

The tyres' part of the spec's 12.2 (the water a tyre carries thrown by its tread, its wake, the rooster tail) is
`~Spray Drops`' (the PORTING section "The cars' spray: drops thrown by the wheels (port choice)": its parcels are thrown
from each wheel's contact with the water under it, the published laws' sizes and speeds, the car's wake): not drawn
again. What it lacked, the drips from the wheel arches out of the water at a low speed, is this choice's: they are drops
leaving the car, not spray, and they need the car's sources and its rings.

**The spec's open points, the port's choices** (its 17.1 and 17.2): the global rain factor that sets the windscreen's
landings (17.1, 4): 5, c = sat(5 I); the breath's b and v (17.2, 12): b = 0.5 and v the car's speed in m/s; the glass's
weather factor √(1 − x) (17.2, 13): x the dryness D; the player's wipers' suggestion (17.2, 14): the weather alone, as
above; the two faces of a glass (17.2, 16): one water for every layer (the island each lies on); the two channels of the
windscreen's water read as a flow (17.2, 21): the flow the drops draw (RG of the water's state). Choices of the port
where the spec gives no number: a fresh impact gathers into its bead at exp(−12 t) (a quarter of a second: at the spec's
rate of landings a slower one covered the glass with impacts); the substeps of 10.3 replaced by the exact sector; the
mask of 10.2 the analytic sector, not 1,000 poses played; the dirt per wiper simplified into a fixed streak along the
arm; the arc behind a blade filling again at the pace of the other cars' wiped arcs (the spec says nothing of the
landings there; at its numbers the arc was covered again within a tenth of a second, above). Two quirks not copied (its 17.3): the zones' map uses every slot (the spec's reader used one in two), and the fades
the spec ties to the frame rate (the dirt per wiper) are written per step of a timer. Not made: the hand wipe and the
blow of 9.5 (on the mouse's buttons, which drive the game's own controls in the cockpit) and the "advanced glass"
variant of 9.4.

Part 3's (the spec leaves them open, or the port reads them so): the lens's direction of arrival is the rain's real way
against the camera (the spec's normalize(wind − v / 30) has no fall, and no way at all for a camera standing in still
air); the lens's height map is each drop's own bump at the map's cap (0.8), the slope taken over a texel of the spec's
quarter-resolution map and the move in those texels; the lens's blur 16 samples over a disc of 2^(6 h) pixels in place
of a level of a blurred copy; the spray read from `~Spray Drops`' parcels in place of a camera of the splashes; the
quantities written per step of time (its 17.3). The mirror's four pairs read as each layer's cells across the mirror's
height and its speed in its cells a metre of fall (the second 20 times the first in each: every layer runs at 0.05 of
the mirror's height a metre); the threshold I^0.4 × 0.3 + 0.7 read as the chance a cell holds a drop (more drops in a
heavier rain); the 8 states as the drop's turns as its layer runs 8 cells; the colour's x / (1 + x) only in the world's
HDR picture (in the game's picture the values are the screen's already: it would halve them); a layer whose cells are
under 2 pixels fades out (its drops would be the pixels' noise: the 1,024 x 64 map's finest layer); the mirror's mask
the whole map (the game's rear view is one picture). The drips' counts the spec leaves open (two candidates a step at
speed, half at rest; one for the edges), their leaving speed off the body, the edges' rule, the bubble's speed in m/s
and its push and carry, the budget's rank (0.75 of the limit, the lens's own), the ring's growth; the drop's refraction
of the scene (the picture behind it, not there to read inside the view's pass, as its mean: half the ambient and half
the horizon's light, the fog's colour) and the light it mirrors (the horizon's, 1.2 times). Not made: the spray the car
ahead throws on a car as drops (the spec's count with a distance and a proximity its 17.2 leaves unnamed): the leader's
spray is `~Spray Drops`' parcels, which fly through the follower and land on its windscreen (Part 2); the drips' shadows,
lamps and screen-space reflections (the spec's "other passes"); the lens's photo mode and its choice per kind of camera
(the port's: near on the car's cameras, far on the track's, none in a closed cabin).

**The port's choices** (`port.h`):

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Rain Car Wetness` | 0 | 1 | the cars take the rain: each vertex's exposure and heat, each car's wetness map, the wet materials (the value: the strength, 0..1); 0 the game's: no water on the cars |
| `~Rain Car Drops` | 0 | 1 | with `~Rain Car Wetness`, the drops and the streaks on the body and the glass seen from outside (the value: their strength, 0..1); 0 none, no map made |
| `~Rain Windscreen` | 0 | 1 | with `~Rain Car Wetness`, the glass's unwrap made at a model's load and the water on the glass of the car the camera follows (its drops, trails, film and fog); 0 none: the glass as the game draws it |
| `~Rain Glass Refraction` | 0 | 1 | with `~Rain Windscreen`, from the cockpit, the scene bent through the drops (the screen copied once before the glass); 0 the water seen without bending what is behind it |
| `~Rain Breath Fog` | 0 | 1 | with `~Rain Windscreen`, the driver's breath fogs the glass near his mouth while the car stands or creeps; 0 none |
| `~Rain Wipers` | 0 | 1 | with `~Rain Windscreen`, the wipers wipe the water: the car's own (`WIPERLEFT`, `WIPERFIGHT`) or one made by the port on each closed car's windscreen, switched with the rain; their streaks, the wiped arcs on every car's glass seen from outside; 0 none (the water stays where it lies; the game's own wipers still turn as the game turns them) |
| `~Rain Lens Drops` | 0 | 1 | while it rains, drops on the camera's lens: large and out of focus near the car's cameras, small on the track's, none in a closed cabin; the drops on the screen (`~Raindrops On Screen`) left out where these are drawn; 0 none |
| `~Rain Mirror Drops` | 0 | 1 | while it rains, four layers of drops running across the rear view's mirror, each the mirror's picture blurred under it; 0 none (the mirror as the game draws it) |
| `~Rain Car Drips` | 0 | 2000 | with `~Rain Car Wetness`, the drops leaving the wet cars within 20 m (their body, their wings' and roof's edges, their wheel arches, an open car's windscreen), carried by the near cars' air, gone in their wheels, a ring where they land on the wet road (the value: the most drops at once, 2,000 the effect's limit); 0 none |

All nine are on the launcher's Graphics page, in its Advanced card, under "Rain on the cars" (`~Rain Car Wetness` and `~Rain Car Drops`
sliders of 0 to 100 %, `~Rain Car Drips` a slider of 0 to 2,000, the others switches). The programs are made with them:
a change to or from 0 takes effect at the next start.

**On the Vita** (the spec's budget for a small machine): 0, nothing made, nothing read (its renderer has no such
program). A Vita version would keep the weather's quantities and the exposure (made at the load on the processor and
cached, as on the PC), the wetness map of the few nearest cars at 16 x 16 and the mean for the others, and one fixed
drops' texture in place of the two maps moved on each frame; nothing read back from the graphics chip. For the glass
(the spec's 18.3): no simulation in an unwrap, an animated drops' texture laid on the windscreen's own texture
coordinates and the wipers' mask as a sector drawn over it, a few hundred drops at most; no copy of the screen (no
refraction), no breath. For Part 3: the lens's drops a few dozen lit bumps over the view without bending it (no copy of
the screen), the mirror's one layer of a drops' texture run along the fall, the drips a few hundred on the processor
drawn as points, without rings. Not made.

**Its limits** (Part 1):
- the animated pit crew (skinned, not a car's part) takes no rain; a car's parts drawn by a mod's own HLSL shader take
  it since "Every material takes the rain, whatever program draws it" (above);
- the spec's fabric, absorbent and "water that stays" classes are not told apart: a part is paint, glass (by its
  blending) or a tyre (a part on a wheel's corner);
- the drops' run threshold follows the player's car speed for every car (the maps are shared);
- the water a wheel throws on its own car is a simple model (the deepest water under its wheels, at speed);
- the runs move on the processor and go to the card as instances (4,000 at most);
- the spec's tiny drops (its 5.3) come with the glass (Part 2), the other cars' spray on a car with Part 3.

**Its limits** (Part 2):
- only the glass of the car the camera follows holds the simulated water (the spec's own rule); the other cars keep the
  tiled drops and show their wiped arcs;
- the spec's emission (some 2,000 candidates a frame on the coupe in the rain) covers the glass outside the wipers'
  sweep within a few seconds; inside it the arc behind a blade fills again over 2 s of heavy rain (the wiped arc,
  above);
- one wiper, central, for every closed car: from the driver's seat of the Esperante coupe its arc covers the lower
  middle and the right of the windscreen, not the top left; a car whose wipers are baked into its body (the Esperante)
  still shows its parked blades under the turning one (no rule picks body triangles out);
- an open cockpit takes no wiper, and its small screens are glass only when the model blends them;
- the hand wipe and the blow (the spec's 9.5) and its "advanced glass" are not made.
- in heavy rain at speed the windscreen above the wiper's arc holds a sheet of water and large drops: bent by the
  water (`~Rain Glass Refraction`), the view through it shows the scene turned over inside the drops and a wavy sheet on
  the side windows; without the bending the glass keeps only the drops' light and its veil;
- no closed mod car tried carries the game's two wiper instances (`WIPERLEFT`, `WIPERFIGHT`): the mods' wipers in the game
  folder and in `Mods` are named otherwise (the Golf of Shift_Street: `WIPERRFEXT`...) and stand still, as in the game;
  such a car takes the port's wiper over its own. The path of a car's own wipers is tried only by reading;
- the glass is told from the body's box without its stray pieces (`spin_rain.c` `rain_body_box`: the 0.1 % lowest and
  highest vertices left out along each axis, 5 cm wider) and a cockpit is open only with no roof over the
  driver (`rain_roof_over_cockpit`): the Golf of Shift_Street, whose cockpit holds a triangle 4 m up and whose windows let the
  sky reach its inside, had no glass, then an open cockpit; its glass and its wiper are found, and its water shows since
  the water is drawn over a mod's glass too ("Every material takes the rain, whatever program draws it", above).

**Its limits** (Part 3):
- the drips are 1 to 2 mm: past a few metres they are under a pixel (drawn at three quarters of one, faint); they show
  near the eye (an open cockpit, a close chase camera) and by their rings on the road;
- a model's points come from its opaque parts facing up: a floor's upper face or a cockpit's inside counts when it is
  under 0.8 m and the cockpit's view does not draw it alone;
- one picture for all the mirrors (the game's rear view): its drops are the same in each mirror; with the spec's
  numbers a drop's alpha is about a quarter (0.35 × (0.5 + 0.5 I)) and its colour the mirror's own picture blurred: the
  drops are discreet;
- the open glass's drops are the active car's only (the simulated glass is the followed car's, the spec's rule), read
  a frame or two late, and only on a graphics card that allows its fragment programs to store (the RTX 4090 tried
  does; on one that does not, none leave the glass);
- the drips are not lit by the lamps, cast no shadow and take none.

**What remains**: the user's look at the three parts in a wet race.

**Cost**: PC manual, "Rain on the cars: passes, resources and cost (3 December 2026)" (Part 1), "Rain on the cars:
the glass, its passes and cost (3 December 2026)" (Part 2), "Rain on the cars: the lens, the mirror and the drips
(3 December 2026)" (Part 3) and "Rain on the cars: every material, the wiped arc (3 December 2026)".

**How it was verified**: the harness's 32 outputs, the walls and the smoke at 0 and 2 workers unchanged (the
simulation untouched); the rain's smoke unchanged; at Brianza_JR (`~Rain On Every Track`), with Panoz.rfm and
OWChallenge06.rfm, in the drizzle, the rain, the storm and the drying, on the grid and at speed, from the chase, cockpit
(its mirrors) and trackside cameras, a car following another: before and after with the same test words; a closed
car's cockpit (`veh=Esp_CoupeRed.veh`) with the choice on and off. The validation layer in a rain scene: no error of
this work (the 11 it reports come from a mod's HLSL programs, `main`'s too).

Part 2 (the glass), the same words before and after: the Esperante coupe's cockpit in the rain, the drizzle and the
drying (on the grid, at speed, its mirrors), the chase camera in the pack and behind it, the trackside camera; the open
OWChallenge06 in the storm; the Golf of Shift_Street (a closed mod car, loose: `~Mods Folder Only` 0 for the run, a line read until 8 December 2026) in
the rain; each choice off in turn (`~Rain Windscreen` 0: the picture of Part 1); a sequence of the wipers at the grid,
one picture a tenth of a second. The water's normal was tilted twice at first: the sheet in heavy rain turned dark at
its edges (light bent past the glass's critical angle); the spec's single tilt corrected it (the captures before and
after). The validation layer on the closed car in the rain: no error of this work (the same 11 from a mod's HLSL
programs).

Part 3 (the lens, the mirror, the drips), the same words before (Part 2's program) and after: the Esperante coupe in the
rain, the drizzle and the drying, the open OWChallenge06 in the storm; its cockpit on the grid and at speed (its
mirrors), the chase camera in the pack and behind it, the trackside camera; after with the three choices at 0: the open
car's cockpit on the grid the same as before to the pixel (the coupe's runs before were drawn at another window size,
compared by eye). Seen: the lens's large drops on the chase cameras and in the open car's cockpit, none in the coupe's
closed cockpit, where the screen's drops of before are left out too; the mirror's drops (a picture of the coupe's
mirror with the choice off and on, and their difference six times: the four layers' drops, discreet as the spec's
numbers make them); the drips' rings beside the cars on the wet road and the drops at the open car's wings, the open
car's glass giving its drops to the drips (5 to 41 a run, read back). The first program wrote the open glass's drops
through a block of memory without a GPU address: the device was lost five times in the storm (the device's fault
report: a fault in the page at address 0); the list's buffer now has its own address. The validation layer on the open car in
the storm: no error of this work (the same 11 from a mod's HLSL programs).

Every material and the wiped arc (3 December 2026), the same words before (`main`'s program) and after, from a test root
of the clean installation's folders and the user's `Mods` (read in place, not marked): the Golf of Shift Street in the
user's drizzle (I 0.050, his session's 0.048), the rain and the storm, on the grid, at speed and from its cockpit, three
of the series' cars about it: before, its body and its glass as dry as in the user's session; after, its body darker and
glossy with its drops, its windscreen and windows holding their water. The causes were each seen first: a solid colour
drawn over the mod's draws showed nothing (the model-view missing), then the body (given), then the rectangles of its
flares' quads (the light's class). The wiped arc: a picture every 0.04 s through a sweep in the rain and the storm, before
and after, and the runs that told the causes apart (no landing in the sweep: the arc clear behind the blade; the traces
off; the impacts gathering faster). `matsurvey matrainonly` over the three series (above). The validation layer on the
Golf in the rain: the same 11 errors before and after, from a mod's HLSL programs.

## The wiper tool (the port's own)

**Since Car Tool** (the evening of 4 December 2026): the tool is the wipers' module of Car Tool ("Car Tool (the port's
own)", `docs/CAR_TOOL.md`). Its start, the car's choice and its load into the studio, the studio's camera and drawing,
the bar at the top (the way there, Back, Quit), the question before leaving work not saved and the generic part of the
test script are the shell's (`game/cartool.c`); the launcher's card is "Car Tool", and its "Wipers per car" kept the
Export and the Undo until 5 December 2026 (since then Car Tool's: "Car Tool's Export: the cars ticked into a zip
named"). What follows is the tool as it was written; its own parts (the panel, the wizard, the blades, the export's
stage) are unchanged.

**Why** (the user's wish of 3 and 4 December 2026): "a tool that shows the car in 3D and sets its wipers: where they
are, one or two, and so on, and exports them to assign them". rFactor 1.255 turns a car's `WIPERLEFT` and `WIPERFIGHT`
instances with its cockpit info's `WiperAngles` and `WiperRates` ("Mirrors and rendering of the cockpit"); no installed
car and no mod tried names them (the Golf of Shift Street names its blade `WIPERRFEXT`, which nothing turns), so every
closed car takes the port's own wiper, deduced from its windscreen (`~Rain Wipers`, "Rain on the cars (the port's own,
after a clean-room spec)"). The tool lets the player, or a modder, give a car its real wipers: its own blade, detached
from the mesh it is merged with when it must be, turned about the pivot he sets, or the port's blade placed where he
wants it, and the wiped surface laid on the windscreen, then seen in the rain.

**The architecture** (decided first, 4 December 2026):

- **The 3D view is a mode of `rfpc`** (`rfpc.exe +wipertool "<rFm file>" "<VEH file>"`), never a second 3D engine in the
  launcher: `rfpc` already has the renderer, the GMT, GEN and cockpit readers, the rain on the cars and both kinds of
  wipers. Since the second version (below) the mode is an **editor**: the player's car alone in a studio, loaded as a
  race loads it (the same model reader, the same upgrades' tokens), without a track, a session or weather; the first
  version started the game's race weekend and held the car on the grid. What the tool shows is still what a session
  shows: **Try in a race** drives that session with the file being set.
- **The controls are in `rfpc`'s window**: the mouse orbits about the car (right button), pans (middle button), zooms
  (wheel), selects, drags the handle and sweeps the blade (left button); the panels set the rest. Picking a face and
  placing a pivot need the view's ray and the model's own triangles, which only `rfpc` holds; driving them from the
  launcher would need a channel to the game for every move of the mouse. The editor is drawn with the menus' font, its
  texts in the game's language (`porttext.c`).
- **The launcher** (`Open-rFactor.exe`, the Tools page, a card "Wipers") chooses the car, starts `rfpc` in that mode,
  and, for a car of a mod, exports the tool's settings to the car's own files or takes them back out.
- **What the tool writes: the port's file** (`game/wiperfile.h`, `docs/MODDING_WIPERS.md`), one per car model, read
  when a race loads the model, as `steering.ini` is for the steering: `Wipers\<the GEN's path under GameData\Vehicles,
  its separators as underscores>.ini` beside `rfpc.exe` (the tool's), else `<GEN name>.wipers.ini` beside the GEN (a
  modder's). A car whose own files declare the game's wipers keeps the game's rule: of the port's file only its blades
  of the port's own (since the second version) and its `[Glass]` (since "The race wipes as the tool does, the glass
  chosen, the blades from the cockpit") are read for it.
  A car of the game itself is never touched: the port's file is its whole assignment.
- **The export of a mod's car** writes only the files that change (the GEN with the real `WIPERLEFT` / `WIPERFIGHT`
  instances, the GMT of a detached blade and of the mesh it left, the cockpit info with `WiperAngles` / `WiperRates`)
  into the launcher's own archive `Mods\~Open-rFactor wipers.zip`, each file at its own path and made over the mod
  archive's file it replaces (`modarc.h` `ArcOver`, as the rain tyres of the cars in archives): the mod's archive is
  never written, the car does not appear twice (no VEH is added), a mod updated has its own file read again, and taking
  the car's files out of the launcher's archive puts everything back. A marked copy only (`OpenRFactor.install`).

**The tool** (`game/wipertool.c`, its part of `game/spin.c`, the file `game/wiperfile.c`; 4 December 2026):

- **The start** (`main_session.c` `cartool_words`, until Car Tool `wipertool_words`): `+wipertool "<rFm>" "<VEH>" "<track>"`
  becomes the test words `opponents=0 weather=3 rfm= veh= track=`, written before `autotest.txt`'s (the session of "Try
  in a race"; `race` and `drive` added when it is asked); a name with spaces keeps them (`test_word_name`). Until then
  `main.c` draws the editor's frame instead of the menus' (`cartool_studio`, `cartool_studio_frame`; until Car Tool
  `wipertool_studio`, `wipertool_studio_frame`).
- **The car** is the player's model as a race loads it (`spin_race_model`, its VEH's upgrade levels), with the file
  being set (`spin_wipers_tool`), drawn by `track_studio_draw` (`track.h`: no track, a neutral light, a floor, its grid
  and the car's shadow) with the car's own programs; every change is seen at once: a change that moves a mesh (an
  instance, faces detached, a piece moved) loads the model again by itself (`spin_wipers_reload`), the rest moves the
  blades live. `spin_wipers_pick` gives the face under the mouse (its mesh, its instance, the primitive and the
  triangle, the point and the normal), from the model's own triangles in the pose they are drawn with.
- **The panel** (372 pixels at 720 lines, the menus' font, its texts in the game's language: `porttext.c`): Outside /
  Cockpit (the view; the cockpit view draws what the game draws from the seat); the car's blades (`Mode=Mesh`) or the
  port's (`Mode=Shader`); one or two blades and the one being set; the left button's tool: **Faces** (a face added or
  taken back), **Piece** (the connected piece under the mouse, a merged blade at once: `spin_wipers_piece`), **Instance**
  (the instance under the mouse turned as the blade), **Pivot** (the point clicked), **Axis** (the normal of the face
  clicked, upwards: the glass's normal turns a blade along the glass), **Rest** (the shader blade's way from the pivot,
  its reach to the point); `Axis: the car's up` and `Pivot: the model's` put the model's own back (the instance's origin,
  its parent's vertical), `Clear the faces`; the first and second angles (degrees, by 1 and 10), the speed (degrees a
  second; 0 for a shader blade: the rain's period), the reach and the width of the wiped surface. The right button turns
  about the car, the wheel brings it nearer (each notch 10 %). The marks: each blade's pivot and axis, the wiped surface
  in blue (the rain's own, since 4 December 2026: "The wiped surface follows the blades" below).
- **The start's blades**: the player's file when there is one; else the model's instances named `WIPER...` (not the
  game's two); else the port's own wiper deduced from the windscreen (`rainfx_glass_deduced`, `spin_wipers_deduced`):
  the tool starts where the race draws it.
- **Save** writes the file (`wiper_file_text`) as `Wipers\<key>.ini` beside `rfpc.exe`; its reader keeps the smaller
  angle first, as the game bounces between them.

**The export** (`wipertool_export.c` `stage_export`, `platforms/pc/shared/orf_wiperarc.c`, `platforms/pc/launcher/wipers.c`):

- At Save, for a car read from a mod archive in `Mode=Mesh`, the tool writes the mod's files its blades change beside
  the player's file (`Wipers\<key>\`, at their paths from the game's folder) with their list `export.txt` (`Over=` a
  mod's file changed, `New=` a file of its own); an earlier list is removed first. The GEN (`wiper_gen_rename`,
  `wiper_gen_meshfile`, `wiper_gen_add`, `wiper_gen_wrap`): a blade instance renamed `WIPERLEFT` / `WIPERFIGHT`, its
  meshes replaced by copies whose vertices are moved to the pivot (`gmt_edit_repivot`), in an instance `ORW_AXIS1` /
  `ORW_AXIS2` oriented to the axis when it is not the car's up (the game turns a blade about its parent's y); detached
  faces: the mesh replaced by a copy without them (`gmt_edit_faces`), each blade's faces a mesh of its own under the
  root. The cockpit info: `WiperAngles` and `WiperRates` (radians, the second rate the game reads given in both places).
  An instance the GEN does not write itself (made by an upgrade's tokens, as the Golf's `WIPERLFINT<UPNUMBER>`, its mesh
  `<WIPERLFINT>`) is not exported: the tool says so, its port's file still turns it.
- (Until 5 December 2026; now Car Tool's, into a zip the player names: "Car Tool's Export: the cars ticked into a zip
  named".) The launcher's Tools page lists each car with an export or with files in its archive: **Export** puts them
  into `Mods\~Open-rFactor wipers.zip` (`wiper_arc_export`: the changed files made over the mod's, the note naming the
  car, the archive and the date), **Undo** takes them out (`wiper_arc_undo`; the archive removed with its last car); a
  car whose mod changed since its export is offered Export again. Its state: ready, exported and read, the mod changed,
  hidden by an archive read after the launcher's, the launcher's archive turned off. Command line (tests):
  `--wipers-list`, `--wipers-click <GEN key>`.

**Verified** (4 December 2026, a marked test copy with a zip of Shift Street's Golf alone, read only from the SSTR
archive): the Golf's tool in the rain, its `WIPERRFEXT` and `WIPERLFINT` assigned, their axis set from the glass, the
angles 0 to -90 at 120 degrees a second: both blades sweep across the windscreen (preview); Save with both: the file
written, the export refused for `WIPERLFINT` (an upgrade's tokens); with `WIPERRFEXT` alone: the GEN, the cockpit info
and three re-pivoted meshes staged; the launcher's Export (`--wipers-click`): the archive with the five files, the state
"exported"; an rfpc race in the monsoon: `wipers: ... its own files turn the game's wipers (WiperRates)`, the blade
sweeps as `WIPERLEFT`; Undo: the archive removed, the car ready again. The Golf's cockpit instance carries a still copy
of each blade (`Golf92_wiper_rf_lod0.gmt`), which stays at rest beside the turning one. Panoz's Esperante coupe (a car
of the game): the port's blade deduced, its speed set to 90 degrees a second, saved as a shader file; an rfpc race in the
monsoon: `wipers: Panoz\EspCoupe_Upgrades.gen: the player's wiper file, the port's blades`, the drawn blade sweeping.

### The wiper tool's second version: an editor, a wizard, eight blades (4 December 2026)

**Why** (the user's trial of the first version): "not intuitive enough": a mesh detached could then be neither selected,
nor moved, nor made to move; two blades at most; the car list badly sorted. The second version keeps the file, the
export and `rfpc`'s mode, and replaces the panel by an editor.

- **The studio** (`wipertool.c` `studio_load`, `studio_car`; `track_draw.c` `track_studio_draw`): the car alone, a floor
  with a grid of 0.5 m lines and the car's soft shadow, a gradient behind, a soft light; **Rain** puts the port's rain
  on the car's glass (`rainfx_studio`: 25 mm an hour, the wiped surfaces behind the blades). Opening, from the start of
  the process to the car shown: 12.3 s with the first version (menus, the race weekend, the track), about 2 s now (the
  car read in 0.5 s, `wipertool: the car ... loaded in ... s` in the log).
- **The screen**: the toolbar at the top (the tools Select, Move, Turn, Pivot, keys 1 to 4; the views Free, Front,
  Side, Top, Rear, Cockpit, framed on the car's box; Undo, Redo, Help); on the left the wizard and the parts list (each
  instance and its meshes, a box to hide one, a blade's pieces marked with its number); the view in the middle (the
  piece under the pointer lit, the selection outlined, the handle, the pivot, the axis, the swept arc on the glass);
  on the right the blades (up to `WIPER_BLADES`, 8) and the active blade's values (its piece, its glass, Place: Move,
  Turn, Pivot, Axis, As the model; Sweep: the angles, the speed, the delay, the reach, the width); at the bottom Play /
  Pause, x1 / x0.25, From the start, Rain, Save, Try in a race, Quit, and a help line that says what each mouse button
  does at that moment. The tool's messages show in a box at the view's foot.
- **The wizard**, one per blade: 1 choose the blade (a click on the car or in the list; a `WIPER...` piece or an instance
  of its own taken whole, a blade merged into another mesh detached at once: `spin_wipers_piece`; the body refused), 2
  detach (Ctrl+click a face, Shift+click a joined piece), 3 pivot (the handle's arrows, or Ctrl+click on the surface; the
  axis then across the blade's glass at its point nearest the pivot: "The wiper's pivot axis taken on the glass"
  below), 4 sweep (the blade grabbed and turned by hand to its rest, then to the other end), 5 speed, 6 try, 7 save
  and export (since the evening of 4 December, 6 glass, 7 try, 8 save and export: "The race wipes as the tool does, the
  glass chosen, the blades from the cockpit" below). Each step is ticked when done; Previous and Next go back and forth.
- **Selection and handle**: the parts list and the view select the same piece (Esc deselects, F frames it); the handle's
  arrows move a piece (`Move=`, metres in car space), its rings turn it about its centre (`Turn=`, degrees), the arrows
  and Page Up / Page Down by 1 cm or 1 degree (Shift finer, Ctrl larger), the fields typed or turned by the wheel; As the
  model puts it back. A moved piece is drawn moved (`wiper_blade_matrix`) and exported moved (its meshes placed).
- **Undo and redo**: Ctrl+Z / Ctrl+Y over 59 steps (`HIST`), each a whole `WiperFile`; quitting with changes not saved
  asks (save and quit, quit without saving, cancel); F1 shows every key.
- **N blades** (`wiperfile.h`): `[Blade1]` to `[Blade8]`, each with its own `Mode`, `Game`, `Glass`, `Delay`, `Move`,
  `Turn`, `Centre`; a file of the first tool (no `Game=` key) reads its first two blades as the game's. Two blades at
  most are the game's (`wiper_game_rank`): at a mod's export they become `WIPERLEFT` and `WIPERFIGHT`; the others are
  the port's only (slots `3 + k` of `spin.c`'s `WSLOTS`, their instance renamed `ORWBLADE<k+1>` as the model loads),
  shipped beside the GEN in the modder's file `<GEN>.wipers.ini`. The game never turns `WIPERREAR`, so a rear wiper is
  a blade of the port's. A port's blade on an instance keeps its own name in the export (`stage_export`): the port
  renames it as it reads the file, so that an instance an upgrade's tokens make (the Golf's rear `WIPERCREXT`) is
  exported too; only a game's blade on such an instance is refused, as before.
- **The rear window in the mirror** (the user's question): the cockpit's mirror draws the car's own body only with
  `Self In Cockpit Rearview` & 2 ("Mirrors and rendering of the cockpit"; 0 in the profiles tried), so neither the rear
  window nor its blade is in the mirror; the port's rain on the mirror is the picture's own drops (`~Rain Mirror Drops`,
  "Rain on the cars: the lens, the mirror and the drips"), which no blade wipes. The rear blade and its wiped glass show
  from the outside cameras (the swingman behind the car).
- **The launcher's list** (gone on 5 December 2026: "Car Tool's Export: the cars ticked into a zip named"; "Wipers per
  car", `platforms/pc/launcher/wipers.c` with `cartree.c`, the tree of "Steering
  per car" shared): every car of the copy grouped by series, searchable, each with its mark (the player's wiper file,
  exported or a modder's file, the game's own wipers); the car chosen: the wiper tool, the state of its file, its Export
  or Undo. An Export sets the player's file's `Exported=1` (and Undo 0), so that `rfpc` then reads the modder's file the
  export shipped (`spin_wipers.c` `wf_begin`). Command line (tests): `--wipers-cars [filter]`.
- **The test script** (port tool, `wtscript=<file>`, `wipertool.c` "the test script"): the editor driven as a player
  drives it (clicks on the labels drawn, the parts, the handle's arrows, a sweep by hand, the keys), its state and
  pictures in the log; the checks below ran through it.

**Verified** (4 December 2026, the marked test copy with Shift Street's Golf alone; pictures kept outside the
repository): the wizard on the Golf, one picture a step: `WIPERRFEXT` chosen on the car (an instance: nothing to
detach), selected again in the list, moved 2 cm by the handle's red arrow then put back (As the model), 1 cm each way
by the keys; the pivot raised 5 mm, the axis across the glass (-0.105, 0.838, -0.535); the sweep by hand from -4.7 to
79.6 degrees; the speed typed (120), Ctrl+Z (90) and Ctrl+Y (120); Play, x0.25, Rain, the cockpit view; saved. A second
blade on the rear window: `WIPERCREXT` (the port's), its axis across the rear glass, swept 0 to 150.7 degrees, saved;
the export staged with the modder's file for it. The launcher's Export (`--wipers-click`; the player's file then
`Exported=1`), then an rfpc race of one lap in the monsoon at Brianza_JR, three AI cars, the AI driving the Golf:
`wipers: ... the modder's wiper file, 1 blade(s)`, the front blade turned as the game's `WIPERLEFT`, the rear one as
the port's, its arm seen sweeping from the swingman; the cockpit's mirror without the car's body (as above); the lap
run to the flag (the Golf 2nd of 4) at about 110 to 210 frames a second. Before the Exported mark, the same race read
the player's file (its port's blade only, the car's own files turning the game's two): the rear blade turned as well.
The Panoz pace car, asked as a closed car of the game, is a roadster (open: "The sky over the driver" above), so its glass
takes neither the rain's water nor the port's drawn blades (the rain's open-cockpit rule: no wiped grid,
`glass_wipers_deduce`); in the editor, read in 1.7 s, two port's drawn blades had their pivots placed by Ctrl+click on
its windscreen (`PANOZ_PC_WINDSHIELD.GMT`), the axis across the glass under them, the angles typed, saved: the file
is right, the blades are not drawn on that car.

### The wiper's pivot axis taken on the glass (4 December 2026)

**Why** (the user's trial on Shift Street's Ferrari 360 Modena, a car of its Addons): the blade's axis could not be
tilted to match the windscreen. His pivot (0.545, 0.597, -1.037), on the scuttle under the windscreen, had the axis
(-0.034, 0.999, -0.033): a Ctrl+click off the glass and **Across glass** both took the body's normal under the pivot (a
scuttle is nearly flat), 21.8 degrees from the windscreen's normal there, so the blade turned off the glass at one end
and into it at the other; nothing tilted the axis by hand, and nothing showed that it was off.

- **The axis from the blade's glass** (`spin_wipers.c` `spin_wipers_glass_near`; `wipertool.c` `blade_glass`,
  `axis_from_glass`): the blade's glass (`Glass=`: the windscreen, the rear window, or the glass mesh named) at its
  point nearest the pivot (the cabin's glass: the parts of the rain's windscreen unwrap, nearest LOD; the closest point
  of each triangle by Ericson's regions), its normal averaged over the faces within 6 cm of that point (each weighted by
  its area, at most the disc's, and by its nearness), turned out of the car (away from the middle of the car's box). The
  windscreen's faces are those whose outward normal looks forward (-z at least 0.2 and at least |x|, y not below -0.2),
  the rear window's backward; a glass mesh named but not found falls back on any glass. Never the body's normal. Within
  50 cm of the pivot; beyond, the axis stays and the tool says why ("The blade's glass is not near the pivot: choose its
  glass (Glass:); the axis stays" when another glass is near, else "No glass near the pivot: the axis stays").
- **Ctrl+click**: the pivot goes on the surface under the pointer. On the blade's own glass (its nearest point within 2
  cm of the click), the same rule (the averaged normal there); on another glass, that glass's normal under the pointer,
  out of the car; elsewhere, the rule above. With Ctrl held in the pivot's step or tool the handle is not picked, so
  that a pivot can be Ctrl+clicked where it already is (the user's case). The Ctrl+click also measures the piece's reach
  again from the new pivot (`reach_of_piece`, the rule of a piece just chosen).
- **The rings** (`tilt_way`, `DRAG_TILT`): in the Pivot tool (or at step 3 with Select), two rings on the red point tilt
  the axis about the pivot: the magenta one about the car's x made square to the axis (forward or back; the car's y when
  the axis lies along x), the violet one about the axis crossed with that (to the side). Dragged on the ring's plane
  when it faces the eye (the cosine above 0.3), else along the ring's tangent on the screen; Shift a tenth. The arc and
  the wiped surface follow each frame (`spin_wipers_live`; the sector is keyed on the axis); each gesture is one step of
  the history (Ctrl+Z / Ctrl+Y), Escape puts it back. The axis is drawn as a magenta line through the pivot, 20 cm each
  side (in the pivot's step and tool, and at the sweep step); the help line names the ring under the pointer.
- **The angle shown**: under the Axis fields, "N deg from the glass" (the arc cosine of |axis . normal|, the normal of
  the rule above, kept by pivot, glass and load), green under 5 degrees, orange above, a grey "No glass near the pivot"
  without one; beside the pointer while a ring is dragged. The test script's `state` logs it.
- **The wizard's step 3**: "Ctrl+click the body where the wiper's arm comes out: the pivot goes there, its axis across
  the glass. The rings on the red point tilt the axis if needed." The new texts in the seven languages of `porttext.c`.
- **A piece's box** (`spin_wipers_box`): the vertices its triangles use. A piece detached from a mesh keeps the whole
  mesh's vertices (the blades' split in `spin.c`), so its box was the mesh's: the turn's centre, the start of the wiped
  surface and the reach deduced were the body's (the user's file: Reach 0.72 to 2.20 m, the wiped surface far off the
  glass).
- **The test script**: `point X Y Z` (the pointer on a point of the car, what is under it logged, then a click) and
  `ring R DEG N` (a tilting ring grabbed where it moves most on the screen, then turned).

**Verified** (4 December 2026, the marked test copy with an archive of Shift Street's 360 Modena (Addons) and Golf;
pictures kept outside the repository): main c0baf069, copied: the user's file read as he left it, axis (-0.034, 0.999,
-0.033); its **Across glass** (the old rule) gave (0.206, 0.966, -0.155), the arc off the glass. The branch: the user's
file shows "21.8 deg from the glass" in orange; a Ctrl+click on the scuttle at his pivot (the hood's surface met at
(0.544, 0.620, -1.040)): axis (0.146, 0.922, -0.358), "0.0 deg from the glass" in green, the reach measured again (0.22
to 0.68 m); the sweep by hand from 0 to 80 degrees, the blade on the glass, Rain and Play, the wiped fan on the
windscreen. The forward ring by 10 degrees: (0.144, 0.971, -0.191), 10.0 degrees; Ctrl+Z back, Ctrl+Y again; the side
ring by 8: 12.5 degrees; with Shift by 10: 13.1 (a tenth); three Ctrl+Z: back to 0.0. A Ctrl+click on the windscreen
itself at (0.259, 0.814, -0.568): axis (0.082, 0.921, -0.380). The same on a fresh blade (the user's taken away, the
wiper clicked on the body: 444 faces detached): the axis the car's up, 22.3 degrees from the glass, then the same axis;
reach 0.19 to 0.59 m. The Golf (the second version's workflow): `WIPERRFEXT` taken, its pivot (-0.331, 0.760, -0.863),
**Axis across the glass** (-0.116, 0.830, -0.545) (the former ray: (-0.105, 0.838, -0.535) with the pivot 5 mm higher),
saved with the mod's files ready for the launcher's Export. `porttexts`: 219 texts in 7 languages, all fit.

### The wiped surface follows the blades (4 December 2026)

**Why** (the user's trial on Shift Street's 360 Modena with his wiper file: the trace the blade leaves in the rain did
not meet the blade at the start and at the end of its pass). Three causes, found by reading and by the tool's pictures:
- the surface the rain wipes was fixed when the glass's maps were made (map 4's B, `rainfx_glass.c` `wiper_covers`,
  once a car): the wipers' pass worked on its texels only, and the drops landing beyond it were not held back; a change
  of the pivot, the axis, the angles or the reach in the wiper tool then wiped only within the old surface, the trace
  cut where that ended;
- the rain's way at a blade's first angle was the mean way of every vertex of its piece (`rain_own_wipers`), and a
  piece detached from a mesh keeps the whole mesh's vertices: for the 360's blade, cut from the body, the way to the
  body's middle; the surface was a fan of radii from the pivot, whereas a blade seldom lies along a radius (its arm
  bends: the 360's blade's line passes 1.1 cm from the pivot as the user left it, 9.9 cm with the pivot moved 10 cm);
- the tool's blue surface took its way from the piece's box (`blade_ref`): a third reference.

**The surface each frame** (`vk_glass.c` `wipe_at`, `in_sweep`): the wipers' pass (W) tests every texel of the glass
(its normal not 0: the glass and its dilated ring) against every wiper as the frame gives it, and the drops' landing
the same test over each wiper's whole sweep; map 4's B is 0. Nothing on the processor, nothing uploaded, nothing made
again at a change: the frame's block of the wipers (`GfxRainGlass` `wipe`) already carried every wiper. The cost: the
pass runs over the glass's texels instead of the sweep's (a few dozen operations a texel and a wiper); the zone of the
rain's maps, the words of `docs/PORTING_PC.md` §63.3 with the 360 in the storm, 0.39 ms from the cockpit before and
after, 0.37 to 0.71 ms from the chase cameras in both runs (their scatter; `docs/PORTING_PC.md` §64.5).

**One rule for the blade's line** (`spin_wipers.c` `wiper_line`; the tool reads it through `spin_wipers_line`): for a turned
piece (the game's `WIPERLEFT`, `WIPERFIGHT`, a wiper file's pieces), its vertices (its triangles', the nearest level of
detail, else every level; a triangle without area draws nothing and is left out since 12 December 2026,
`drawn_corner`: the Export leaves such triangles in a blade's mesh), each where it is drawn at the blade's first angle
(`wt_lay_point`, then the file's `Move=`
and `Turn=`), across the axis through the pivot; the reach the wiper file's (else 35 to 100 % of the farthest vertex,
the port's rule); in 16 rings along the reach the vertices within 15 mm of the lowest toward the glass (the side of the
glass's nearest point, `rainfx_glass_nearest`: the rubber lies on the glass, the arm rides above it), their mean one
point of the blade; the straight line through those points (their main axis; a point more than 2 cm off it left out
once), turned outward: the way of the sweep's start (`RainWiper` `ref` at the first angle) and the line's signed
distance from the pivot (`off`, along axis x way). A place at r from the pivot is counted from asin(off / r) beyond that
way, so that the wiped surface starts and ends along the blade: the cockpit's glass (`wipe_at`), the other cars' glass
(`vk_prog_glsl.c` `car_wipe`) and the tool's blue surface (`wipertool.c` `sector_make`) read the same line. Its cost: 0.28
ms a blade on the 360 (with the glass's nearest point among its 4,470 triangles), once at each change
(`spin_wipers_live` asks for the rain's wipers again; the tool's surface is keyed on the blade's values), nothing while
nothing changes: no hitch during a gesture. The port's drawn blades (`Mode=Shader`, `rainfx_wipers_mesh`) stay along
their radius (`off` 0).

**The data**: `RainWiper` `off` (`rainfx.h`); `GfxRainGlass` `wipe_line` (`gfx.h`; the glass's block in `vk_glass.c`
56 vec4 now, `v[48 + k]`); `GfxRainCar` `wp[32 + k]` (`vk_prog_glsl.c` `RainC` `wp[40]`, 128 bytes more a car drawn).

**The Vita**: `gfx_rain_able` is 0 there and `gfx_rain_glass` does nothing (`platforms/vita/src/gfx_vitagl.c`): no
rain on the glass, nothing to change.

**Verified** (4 December 2026, a marked test copy with an archive of Shift Street's 360 Modena (Addons) and Golf, the
user's wiper file for the 360 copied; `main`'s program (593c3fab) copied beside the branch's; the tool driven by its
test script: Rain at step 4, Play 8 s then Pause, the blade posed at its ends through its angles, pictures from above
and from the cockpit, the second blade chosen for the clear pictures; pictures kept outside the repository):
- the user's file (0 to 90 degrees), the blade posed at its end: before, the blue surface's last edge 10 to 15 degrees
  short of the blade (from the cockpit) and no trace of the outside glass on the windscreen; after, the blue surface
  and both glasses' traces end along the blade;
- the angles 20 to 90, the blade posed at 20 degrees: after, the trace and the blue surface start along it;
- the pivot moved 10 cm (the line then 9.9 cm off the pivot: `wtscript: blade 1's line: found way -1.000 -0.031 -0.000
  off -9.9 cm (279 us)`): before, the cockpit glass's trace kept to the old surface and the outside one was turned away
  from the blade; after, both follow the blade at both ends;
- the Golf (the port's drawn blade): its course unchanged, in a race in the monsoon from its cockpit;
- no car of rFactor 1 names `WIPERLEFT` or `WIPERFIGHT` (their GEN files and archives searched): the game's own wipers
  were tried through the 360's file (its blade the game's `WIPERLEFT`), in a race in the monsoon from its cockpit.

### The race wipes as the tool does, the glass chosen, the blades from the cockpit (4 December 2026)

**Why** (the user's trial of the same evening, Shift Street's 360 Modena with his wiper file): the wiped surface showed
in the tool and not in the race, from either view, while the blades turned; the rain fell on glass that is no window
(the gauges' glass, wet from the driver's seat) and nothing chose it; from the cockpit the glass was wiped with no blade
to be seen. And in Car Tool no digit could be typed into a value.

**The race's wipe** (`spin_load.c` `load_vehicle_run`, `spin_wipers.c` `rain_own_wipers`). The turned pieces' wipers (the game's
`WIPERLEFT`, `WIPERFIGHT`, a wiper file's pieces) were measured at the first frame of rain, on the pieces' vertices
(`wiper_line`). In a race `upload_parts` frees a part's vertices once the graphics card has them (unless the part is
dented or soft); only the wiper tool keeps the player's model's (`g_wt_keep`). The measure then found no vertex, no
wiper reached the glass, and the race drew no wiped surface. The measure now runs at the load, after the rain's exposure
and glass (`rain_expo_prepare`) and before `upload_parts`, as the other readers of the processor's meshes do; the tool
still measures again at each change. The cause, not a symptom: nothing else read the vertices after the upload.

**The glass chosen a part at a time** (`wiperfile.c` `[Glass]`, `spin_wipers.c` `wf_glass_mark`, `spin_rain.c` `glass_auto`,
`glass_candidate`, `rain_glass_prepare`; `wipertool.c` the Glass step). The glass the rain falls on is the port's own
finding (above, "The windscreen's glass and its unwrap"), which takes the 360's gauges' glass
(`360M_CPIT_INTERIOR.GMT`, primitive 5: blended, its middle above half the body) and leaves the Golf's front indicators'
lenses (`GOLF92_BUMPER_F_A_LOD1.GMT`, 4 and 5: low on the body). The unit of a choice is the finding's own: a part
(`SpinPart`), one primitive of a mesh, its faces of one material, at the nearest level of detail. The finding takes or
leaves parts whole and the unwrap works on them, so a finer choice could not be kept; a mesh or an instance would not
tell a window from its frame or a lens from its lamp. A part is named by its mesh's file and the primitive's rank, the
numbers a blade's `Faces=` uses, the same at each load (the rest of a mesh blades are detached from keeps its
primitives, `gmt_edit_faces`). The wiper file's `[Glass]` holds `On=MESH:PRIM` (given the rain) and `Off=MESH:PRIM`
(left dry), 64 at most (`WIPER_GLASS_MAX`); a part not named keeps the finding, and a file without the section changes
nothing. Each part of a mesh adopted at the load is marked (`wf_glass_mark`, before the blades' split), and
`rain_glass_prepare` reads the mark first: a part left dry is left, a part given the rain is taken when it can carry
water (blended, the nearest level of detail, not a wheel's, not a blade's: `glass_candidate`, which takes the lamps'
lenses the finding leaves), the others by the finding (`glass_auto`). The unwrap's cache key holds the parts, so a new
choice makes its own unwrap. A car whose own files turn the game's wipers reads the section too (`wf_begin`: its file
is read for its port-only blades and its glass). No new port choice: `~Wiper Files` 0 reads no file.

The tool's step 6, **Glass** (8 steps now; `STEP_GLASS`): the list of the model's candidates (`spin_wipers_glass_parts`:
each mesh's primitive once, its triangles, whether the cockpit's view draws it, what the finding says), blue given the
rain, orange left dry, "by hand" when the file names it, "Cockpit" for the cockpit's own; on the car the same colours
(`wt_marks_draw`), the part under the pointer white; with Rain on, only that part is tinted, so the water shows. A click
on the car or in the list turns a part over (the file names it only where it differs from the finding:
`wiper_glass_set`), and the model is loaded again (`needs_reload` compares the sections), the glass's unwrap with it;
**Rain** in that step lets the rain fall at once (the clock runs, as Play); **As found** empties the section. Save
writes it; at a mod's export the modder's file `<GEN>.wipers.ini` carries it, also without any blade of the port's (a
file whose blades are the game's, which the car's own files then turn), a part of a mesh blades were cut from named on
its rest `<mesh>_orwrest.gmt`. The texts in the seven languages (`porttext.c`).

**The blades from the cockpit** (`spin_draw.c` `dv_compute`). The game draws `WIPERLEFT`, `WIPERFIGHT` and `WIPERREAR` in the
outside's mode only: they are instances of the root's like the others, off in the cockpit's modes ("Mirrors and
rendering of the cockpit"; `spec_retros_cockpit` 5). A car whose own files turn them keeps that rule. A wiper file's
blades are the port's addition (`~Wiper Files`), and the wiped glass the driver sees should have its blade: in the
cockpit's modes (the cockpit, the TV cockpit) each turned piece of a wiper file is drawn, it alone (`dv_set` on its
instance and its meshes; the instances above it walked without their meshes: not the body it was cut from), not in the
rear view's pre-drawing. The blades turn in the car's frame as from outside, and the cockpit's vibration moves the eye
only (`race.c`), so the blades, the glass and the cockpit shake together. The port's drawn blades (`Mode=Shader`,
`rain_wipers_draw`) were drawn in every view already. Cost from the 360's cockpit: 4 draws and 6,188 triangles more a
frame (`prof gpu`: 259 draws and 186,348 triangles before, 263 and 192,536 after).

**The glass's whole water wiped seen from outside** (4 December 2026, the user's report of the same evening: the blades
wipe the water seen from the cockpit and the runoff seen from outside, "but not the drops that settle outside"). Seen
from outside, a car's glass shows two layers of the rain: the windscreen's water of the car the camera follows (its
simulation, wiped by the blade, `vk_glass.c`), and the wet materials' film over the glass (`vk_prog_glsl.c` `car_rain_terms`,
"The wet materials" above), whose normal comes from the fixed drops' texture: 2,600 round caps, settled drops that never
move. Only the tiled drops' exposure took the wipers' coverage (`car_wipe`; on the followed car's glass the tiled drops
are left out, its own water holding the drops): the film, its darkening, its mirror and its caps stayed behind the
blade. Now the glass's whole water (the parts of the glass class, the glass chosen by a wiper file's `[Glass]`
included, whatever program draws them: the lit programs and the rain drawn over a mod's) is the wet film times the share
an arc holds again, the drops too: behind each blade no settled drop and no runoff, then both come back with the rain
at the pace the windscreen's own water fills its arcs at (sat(the time since the blade x 0.5 sat(5 I))). It holds for
every car with blades, its own (`WIPERLEFT`, `WIPERFIGHT`), a wiper file's or the port's, all in the car's block that
`car_wipe` reads. The cockpit's view is not changed (the windscreen's water, wiped already); nothing changes in dry
weather (the car holds no water); when the rain stops, the arcs the blades wiped last stay clear, as on the
windscreen's own water (no drop lands to fill them). Seen in the marked test copy (`wt/drops_copy`) on the 360 with the
user's wiper file in the storm, the windscreen from three quarters in front and from low in front, and the cockpit,
before and after: on the 360's glass as the test copy draws it (blended by its alpha) the film is faint once its caps no
longer take their own light back ("What the water mirrors" above), and the pictures with this rule and without it
differ by one level at most.

**Typing in Car Tool** (`cartool.c` `cartool_key_char`). Car Tool's boxes took a key's character from the game's tables
with the queue's modifiers (`uikeys_char`): on an AZERTY keyboard the top row types signs without Shift, which a number
box drops, and the keypad typed nothing, the game reading Num Lock only while its key is held (`UIKEY_NUMLOCK`, the
state DirectInput gives). Car Tool's own rule: the keypad by its keys' places whatever Num Lock; in a number box the top
row's ten keys their digits whatever Shift and the layout, the key right of its 0 the minus; any other key as the
keyboard's language types it. The wiper tool's values and the list's search read it; while a value is typed no other
key of the tool acts (`keys_input`), as before. The game's menus keep the game's rule.

**A key held in Car Tool** (`cartool.c` `cartool_typing`, `main_menu.c` `ui_keys_frame`; the user's report of the same
evening: "a digit pressed barely, and it types many"). The interface's queue (`uikeys.c`) was made with the menus'
page modes whenever no box of the game had the keyboard, Car Tool's boxes included: there the keypad's keys (71 to 81,
55, 181) and Backspace are pressed again at every frame while held, so a keypad digit held for a tenth of a second
typed itself six times at 60 frames a second, and Backspace emptied a box at once. The queue now takes the typing
modes of the game's text boxes while a box of Car Tool's studio has the keys (the list, whose search reads every key;
a module whose `typing` says so: the wiper tool while a value is typed): a key once at its press, then again after
the profile's Key Repeat Rate delay (0.3 s by default) and at its rate, Escape and Enter once. The tool's other keys
(the arrows' nudge, its shortcuts) keep the page modes when no value is typed. Checked by reading `uikeys_frame`'s two
tables; the builds and the smoke as below.

**Verified** (4 December 2026, the marked test copy `wt/wglass_copy` with an archive of Shift Street's 360 Modena and
Golf, read only from the SSTR archive; `main` d990dbc1's program beside the branch's; pictures kept outside the
repository):
- the 360 with the user's file, a race in the storm at Brianza_JR (`weather=3`), the cockpit: before, the blades turned
  over a windscreen never wiped; after, the wiped fan behind each blade, as in the tool;
- the same from the cockpit: before, no blade; after, both blades sweep in front of the driver; from the swingman as
  before;
- the 360's Glass step: 14 parts listed, the gauges' glass (`360M_CPIT_INTERIOR.GMT:5`, "found glass") turned dry, saved
  (`[Glass]` `Off=360M_CPIT_INTERIOR.GMT:5`); the race: `rain on the cars: 360_Modena.veh: 2 part(s) of its glass chosen
  by its wiper file's [Glass]`, the gauges dry, the windscreen's water as before, one draw of the water fewer;
- the Golf's step: its front indicators' lenses (`found not glass`) given the rain by the list: the unwrap from 636 to
  726 triangles (a click on its headlight's lens meets primitive 0, opaque, which the list does not offer);
- the Golf (no wiper file, the port's own wiper), a race from its cockpit: its course unchanged;
- typing on the French keyboard: the speed and an angle by the top row without Shift, a pivot's field by the keypad
  (Num Lock not held), the width with the minus key, the search with both: before, no digit came; after, every one,
  and no shortcut fired;
- no car of rFactor 1 names `WIPERLEFT` or `WIPERFIGHT` (the base `GameData` and the mods' 3,908 GEN files searched):
  the game's own wipers were tried through the 360's file, as before;
- `porttexts`: 270 texts in 7 languages, 0 that do not fit.

**The cockpit's own wiper** (the user's report of 8 December 2026: "some cars also have an interior wiper model in the
cockpit view, so we end up with two models, one that moves and one that does not; we should be able to set the outside
one and the cockpit's, hide the one that is not part of the view, and the editor's cockpit view should not lock the
camera at the driver's eye"). The game draws `WIPERLEFT` and `WIPERFIGHT` from outside only ("What the game does not
do", `docs/MODDING_WIPERS.md`); many cars carry a wiper of their own in the COCKPIT instance's meshes (Shift Street's
Golf: `Golf92_wiper_rf_lod0.gmt`), which the game shows still from the driver's seat. The port drew the wiper file's
blades from the cockpit too, so the turning outside blade and the cockpit's still one stood side by side.

- **A blade's views** (`wiperfile.h` `WiperBlade.view`, the file's `View=`): both (none written: every file before),
  `Outside` or `Cockpit`. The watched car's display modes (`spin_draw.c` `dv_compute`, `spin_wipers.c` `wf_view_on`):
  the cockpit draws the blades of both views and the cockpit's, the TV cockpit (the body, not the COCKPIT instance) the
  blades of both views and the outside's, the outside and the rear view's pre-drawing keep the game's rule but for a
  blade of the cockpit's, drawn only where the COCKPIT instance's meshes are. Another car (no display mode) follows its
  instances' views: a blade of the cockpit's takes the COCKPIT instance's (`wf_views`, after `classify_instances`).
- **The tool** (`wipertool.c` `blade_view`, `blade_twin`, `blade_same_motion`; `wipertool_panels.c`): a piece taken
  from the cockpit's own model (the COCKPIT instance or below it: `SpinPick.inside`) makes a blade of the cockpit's; a
  blade made the cockpit's is the port's (the game draws no wiper from there) and the outside's blades of its glass drawn
  from both views become the outside's, said in the tool's message; the panel's row **Seen** (Both, Outside, Cockpit)
  changes it, and **Same as outside** gives a blade of the cockpit's the motion of the outside's blade of its glass (its
  pivot, axis, angles, reach, width, speed and delay), so that both sweep together. A change of view loads the model
  again (the instances' views are set at the load). Choosing a piece with the cockpit's model drawn, the pick lets the
  pieces of the blades that are not the cockpit's through (`spin_wipers_pick`'s `through_outside`): an outside blade
  drawn over the cockpit's copy of its wiper would take the click. An instance taken from the parts list ("Use the
  selection", `take_selection`) follows the same rule as one clicked.
- **The camera** (`cartool.h` `CarToolView.inside`, `cartool.c` `cartool_leave_eye`; `wipertool_view.c` `eye_left`):
  the view Cockpit draws the car as the driver's view does (the display mode 1, the picks too) and puts the camera at
  the driver's eye; the right button looks around there, and the wheel, the middle button or Shift+right take the
  camera from the eye (looking the same way, its centre the point under the pointer) to one that turns, moves and comes
  as near as 5 cm, low enough to look up at the windscreen from the dashboard, the cockpit's model still drawn. Another
  view draws the outside's again; the toolbar's Cockpit stays lit while the cockpit's model is drawn.
- **The export** (`wipertool_export.c` `blade_cockpit`): a blade of the cockpit's is not written into the mod's files,
  which keep its piece as it is (rFactor 1 shows it still, as before); the shipped modder's file names it as the
  player's file does (its instance, or its faces of its mesh and their placement), and the port detaches and turns it
  as it reads the file. A blade of the cockpit's detached from a mesh an outside's blade is detached from too is
  refused (that mesh is replaced by a copy without them).

**Verified** (8 December 2026, `cartool +wipertool Shift_Street.rfm Golf92_01.veh` on a test folder whose `Mods` holds
the Golf alone, copied from Shift Street's archive; a window of 1280 x 720, `nopad`, sound at 2 %; the wiper tool's
script):

- the branch's build, no warning;
- blade 1 the instance `WIPERRFEXT` clicked from outside (seen from both); **+**, **Cockpit**: the camera at the
  driver's eye, the cockpit's model drawn; the parked wipers lie under the dashboard from there;
- `GOLF92_WIPER_RF_LOD0.GMT` selected in the list, Shift+right: the camera free (`state`: "the camera free", the
  cockpit's model still drawn), **F**, a turn to the front: the pick under the pointer `GOLF92_WIPER_RF_LOD0.GMT`,
  instance COCKPIT; clicked: blade 2 "the cockpit's, turns in Open-rFactor only" (the port's), 146 faces detached into
  `ORWBLADE2`, Seen: Cockpit; blade 1 Seen: Outside by itself;
- **Same as outside**: blade 2's pivot (-0.331, 0.760, -0.863) and axis those of blade 1;
- the cockpit's display seen from the front: the pick finds no point of `WIPERRFEXT` (blade 1 not drawn there);
  **Front**: the cockpit's model not drawn, `WIPERRFEXT` found;
- **Cockpit** again, Shift+right: the camera leaves the eye; Seen **Both**, then **Cockpit**: blade 2's view follows;
- the right panel with its row Seen fits the window in French; `porttexts`: 328 texts in 7 languages, 0 that do not
  fit.

### A blade's cockpit version: the tabs Outside and Cockpit (8 December 2026)

**Why** (the user's report of 8 December 2026: "so how did you separate the wiper from the cockpit mode? do I have to
create a new blade? it is neither explicit nor intuitive", then "each blade should have its outside and inside
version, so maybe a tab"). The first way (a blade added with **+** in the Cockpit view, the row **Seen**) worked but
said nothing: the cockpit's blade was a blade like the others, paired with the outside's by its glass alone.

- **The link** (`wiperfile.h` `WiperBlade.outside`, the file's `OutsideBlade=`): a blade of the cockpit's names the
  outside blade it is the cockpit version of (1 + its number; a key older readers skip). The drawing does not read it
  (`View=` stays the only rule of the views); the tool's file is linked again at its load when a blade of the cockpit's
  has none (a file of the first way: the nearest outside blade of its glass without a version, by their pivots:
  `wipertool_cockpit.c` `cockpit_links_check`), and the shipped modder's file leaves it out (`wipertool_export.c`
  `blade_cockpit`: its numbers are the tool's file's).
- **The tabs** (`wipertool_panels.c` `blade_chips`, `view_tabs`, `cockpit_card`; `wipertool_cockpit.c`): the chips are
  the wipers (an outside blade, a blade of the cockpit's of no outside one; a green line under a wiper with a cockpit
  version), the tabs **Outside version** and **Cockpit version** their two versions. The tab is the view: Cockpit puts
  the camera at the driver's eye (the outside's camera kept, given back by Outside), and the toolbar's views change the
  tab too; the active blade follows the view at every frame (`cockpit_tab_follow`, at the frame's start and again after
  the toolbar and the tabs, so that an Undo or a change of view never shows the other version's panel for one frame: the
  cockpit version from the cockpit, its outside blade from outside). The panel's texts and the tool's messages name the
  wiper's number ("Blade 2 (cockpit)", `blade_label`).
- **The tab Cockpit without a version** (`cockpit_card`): how the cockpit shows the blade (the same piece, or not drawn:
  `View=Outside`), then the cockpit's copy found by itself (`cockpit_found`, once per step of the history and load of
  the model): a piece of the cockpit's own model (`SpinOutline.inside`) named for a wiper, the nearest to the outside
  piece's middle within a metre (an instance taken whole; a mesh through a pick on it, rays toward its middle from
  fourteen ways: `found_by_name`), else a face of the cockpit's model within 6 cm of a point of the outside piece (its
  middle, its pivot, between and beyond) met by rays along the blade's axis either way, down and along the car, the
  car's body refused as by a click (`found_by_place`); every ray lets the outside's blades through and passes the glass.
  **Set the cockpit's wiper** makes the version (`cockpit_version_make`): a new blade of that piece, the cockpit's (the
  port's, `View=Cockpit`), linked, with the outside blade's glass and motion (`motion_copy`: pivot, axis, angles, reach,
  width, speed, delay) and its steps done but Save, in one step of the history; its outside blade `View=Outside`.
  Nothing found: the pick of the cockpit's wiper is armed by itself once, a click on a piece of the cockpit's model
  makes the version (`cockpit_clicked`; the bottom bar says so, Escape leaves it).
- **A wiper of several pieces** (`cockpit_whole_mesh`; `spin.h` `spin_wipers_mesh_faces`): a cockpit's wiper is often
  one mesh of pieces that do not touch (arm, blade, the pivot's cap), where a pick takes only the piece under it; a mesh
  named for a wiper whose box's diagonal is at most 1.5 times the outside piece's and 5 cm is taken whole (every face of
  its parts the model keeps), any other piece as the pick joins it (`piece_of_pick`).
- **Removing** (`wipertool.c` `blade_remove`): a cockpit version alone (its outside blade drawn from both views again,
  active), or a blade with its cockpit version; the links of the blades after them renumbered (`cockpit_links_dropped`).
  A piece taken from the cockpit's model at step 1 still makes a blade of the cockpit's, now linked to the nearest
  outside blade of its glass and given its motion while its own pivot is not set (`view_of_piece`). The row **Seen**
  moves under **Advanced** (closed at the start).

**Verified** (8 December 2026, Shift Street's Golf, whose cockpit draws its own wiper, `GOLF92_WIPER_RF_LOD0.GMT`, a
mesh of 1,576 triangles in several pieces): its tab Cockpit found that mesh by its name; **Set the cockpit's wiper**
made blade 2, "Blade 1 (cockpit)", linked to blade 1, of the whole mesh (1,576 faces, where the pick alone had taken 66)
with blade 1's motion, blade 1 `View=Outside`; the tab Outside chose blade 1 with the outside's camera given back, the
toolbar's Cockpit blade 2; **Remove this version** gave blade 1 back to both views and the card again, Undo brought
blade 2 back in the cockpit; the file saved `View=Outside` for blade 1 and `View=Cockpit`, `OutsideBlade=1` for blade 2,
and opened again it linked them the same way. The test word `porttexts`: 353 texts in 7 languages, none that does not
fit.

### A sweep's start and end, either way round (12 December 2026)

**Why** (the user's wish of 12 December 2026: "a way to swap the start and the end of the wipers, for some may go the
other way"). A blade always started from the smaller of its two angles: the file's reader sorted them, the panel raised
a second angle typed below the first up to it (a sweep of 0 degrees), and only the
hand gesture could turn a blade the other way, by turning its axis over. Two blades modelled at opposite ends of their
pass could not go up together.

- **The file's angles are its start, then its end** (`wiperfile.h` `WiperBlade.angle`), the end above the start or below
  it. The reader no longer sorts them, the panel takes them as typed, the gesture writes the sweep as turned and leaves
  the axis alone. A file the tool wrote before has its smaller angle first: it reads as it did.
- **The game's rule kept** (`rearview.c` `rv_wiper_step`, `spec_retros_cockpit` 5: from the smaller angle up to the
  larger). `wiper_blade_turn` gives a blade's turn as the game has it: for an end below the start, the opposite axis and
  both angles' signs changed, the same turn. `wf_place` keeps that axis and those angles in the model (`wiper_over` 1),
  so that the turning, the drawing, the rain's wiped surface and the blade's line know one way only; the tool reads the
  file's own way back (`spin_wipers_now`, `spin_wipers_pose`, `spin_wipers_line`).
- **Swap start and end** (`wipertool.c` `blade_swap_ends`): the two angles exchanged, the cockpit version's or the
  outside blade's with them while both turn alike, every blade back at its start, one step of the history.
- **The ends named on the car** (`wipertool_view.c` `sweep_ends_draw`): the wiped surface's first edge in green,
  "Start", its last in orange, "End", at every step but Glass.
- **The axis's buttons keep the blade's way** (`axis_along`): "Axis across the glass", "The car's up" and a Ctrl+click
  lay the axis on the side it already points to; a blade whose axis points into the car (the port's drawn blade, a
  sweep the former gesture turned over) kept its angles but went the other way.
- **The Export** (`wipertool_export.c` `wiper_game_angles`): the game starts every wiper from its angle 0, so a sweep
  from -80 to 0 degrees began at its end. A first angle below 0 is written a whole turn further on (280 to 360), the
  same places, and the game puts the blade at its start at its first step.

**Verified** (12 December 2026, a marked test copy with RallyWorld's Impreza 2001 and Shift Street's Golf alone in
`Mods`, the user's wiper file of the Impreza copied; Car Tool driven by its test script; pictures kept outside the
repository):
- nine sweeps (from 0 to 82 to -80 to -10, both ways round) written, read back, then turned by the game's rule from its
  angle 0: the first step puts the blade at the sweep's start and the next ones take it toward its end, on the axis and
  angles of the export;
- the Impreza's second blade, 0 to 82: after "Swap start and end", 82 to 0, the blade at the top of its sweep, "Start"
  and "End" exchanged on the car; Play: it comes down while the first goes up; Ctrl+Z and Ctrl+Y; -82 typed as the end
  is kept;
- the Golf: the cockpit's version of its blade and the outside blade swapped together from the tab Cockpit; swapped and
  exported, its cockpit info gets `WiperAngles=(4.7124, 6.2832)` (270 to 360 degrees) and its GEN the opposite axis;
- a race of the Impreza with both blades swapped: in the rain the two sweep the whole arc and the windscreen is wiped;
  in the dry they stay where the car's model has them, as before;
- `porttexts`: 367 texts in 7 languages, 0 that do not fit.

**Open** (seen in these tests, there before): a car opened from its exported files shows the port's own blades only;
after "Undo the export" the editor still holds these, and a Save then writes the player's file without the game's two.

### A blade made of faces of several meshes (12 December 2026)

**Why** (the user's wish of 12 December 2026: "let us select faces that come from several different meshes for the
wiper"). A modeller may put the arm in one GMT and its blade or its rubber in another; the tool refused the second one
("Faces of one mesh only").

- **The blade's faces** (`wiperfile.h` `WiperBlade`, `WiperMesh`): one list, a run for each mesh in the order the meshes
  came, each run sorted; 16 meshes (`WIPER_MESHES`) and 4096 faces (`WIPER_FACES_MAX`) at most. Every reader goes through
  `wiper_mesh_find`, `wiper_mesh_faces`, `wiper_has_face`, `wiper_face_add` and `wiper_face_remove`; a mesh's name is
  compared in one place (`wiper_mesh_eq`).
- **The file**: the first mesh keeps `Mesh=` and `Faces=`, the next ones are `Mesh2=` and `Faces2=` to `Mesh16=` and
  `Faces16=`. A blade of one mesh is written as before, byte for byte; 0.8.1 and before read the first mesh of the others.
- **The model** (`spin_wipers.c` `wf_split`, `wf_blade_instance`): as each mesh loads, the faces each blade has of it go
  into that blade's one instance, whatever the order of the meshes, so that the turning, the wiped surface, the blade's
  line and the cockpit's view know one blade as before.
- **The tool** (`wipertool.c` `edit_faces`, `faces_picked`): Ctrl+click and Shift+click take any mesh; a blade that is an
  instance is made of that instance's faces first, every LOD of it (`instance_as_faces`); a click on a face the blade
  has takes it, or its joined piece, off. Refused and said: a window (a click beside a thin wiper falls on the
  windscreen behind it; `pick_on_window`: see-through and longer than 1.3 m, which no wiper is, for a thin blade drawn
  with a see-through texture is glass for the rain too), the car's body (a piece longer than that, be it in the blade's
  own mesh: a bonnet, a door; or one of 4096 faces and more, `piece_is_body`), a piece another blade has (the message
  names that blade), a piece of the cockpit's model in an outside blade and the other way round, a mesh or a face too
  many (the blade then as it was; a piece is asked for with one face more than a blade holds, so that a larger one is
  refused, never taken cut). One step of the history a click. Ctrl or Shift and a click at another step say that this is step
  2's: at step 1 the click chose another piece in place of the blade's.
- **From the driver's seat** (`pick`) the clicks that add a piece pass the windscreen: a wiper lies behind it, and
  hiding the windscreen in the list may hide the wiper with it (one mesh for both on Shift Street's 1969 Shelby).
- **The wiped surface follows the piece** (`reach_measured`): the reach was measured when the piece was chosen and when
  its pivot was set, so that a rubber added to its arm afterwards was not wiped along its whole length. It is measured
  again at each piece added or taken off, unless it was set by hand (it then differs from the one the piece gives).
- **A joined piece found at once** (`spin_wipers.c` `mesh_faces_join`): the search compared every corner with every other
  one; a Shift+click on the cabin of a detailed car (28,786 triangles in one mesh), or its tab Cockpit, held Car Tool
  for a minute. The corners are now sorted along one axis and meet their neighbours only: the same pieces, in
  milliseconds.
- **The Export** (`wipertool_export.c` `blade_faces`, `wiper_gen_add`): one instance a blade, a `MeshFile=` line for each
  mesh it has faces of, each with its mesh's LOD range; each mesh of the GEN replaced by its copy without any blade's
  faces, once. A mesh only an upgrade's tokens name is not the GEN's to change: the save says so, and the player's file
  turns the blade.
- **The files of an export have no fixed number** (`wipertool_export.c` `stage_put`, `orf_wiperarc.c` `StageList`,
  `note_lists`, `car_note`): a blade brings two files a mesh, 256 for eight blades of 16 meshes. The list of the save
  was a text of 4096 bytes, written past its end from about 50 files (Car Tool stopped at "Save"), the zip's reader took
  the first 64, and the note that names a car's new files was cut at 4096 bytes. The lists now grow, the note is read
  where it lies in the zip; a note longer than a zip's field can hold (64 KB) refuses the export and says why.
- **The faces' numbers on a car whose pieces the deformation cuts** (`spin_soft.c` `soft_clip_part`; a defect found here,
  there before for one mesh). The soft pieces cut a part's triangles along its panels after the load, so that a triangle's
  rank was no longer its number in the file: the faces chosen on such a car (the Golf's front wiper, 96 faces, 156 once
  cut) were others at the next load. Each piece now keeps its triangle's number (`WT_TRI`, kept while the tool is on, or
  for a part already cut for a blade) and counts once.
- **The rain wiped after the Export too** (`spin_wipers.c` `tri_empty`, `drawn_corner`; there before for one mesh). A
  blade's exported mesh keeps every triangle of the mesh it comes from, those that are not the blade's made of one
  corner three times at their old place (`gmt_edit_faces`: the numbers stay the file's). The blade's line was measured
  on them too, so on the whole body: the 1969 Shelby's driver's wiper reached from 0.91 to 2.59 m instead of 0.20 to
  0.56 m, its way far from the blade's; it turned and the rain stayed. A triangle without area draws nothing: it no
  longer counts in the line nor in a piece's box, so that the cars exported before wipe without another Export; nor
  among a whole mesh's faces (`mesh_faces_out`: an exported blade of 62 faces took no other piece, "At most 4096 faces
  for one blade"). Seen on the Shelby and, exported by the program before, RallyWorld's 135i, X6, G37, RS5, Impreza,
  Clio Cup and F40 and Shift Street's 360 Modena; the line of a mesh without such a triangle is the same to the last
  digit. A blade cut inside a strip by single faces (Ctrl+click; never a joined piece) keeps slivers that are drawn,
  the Export's to correct: no wiper of the installed cars is in a strip.
- **The exported car's new meshes where the game looks for them** (`wipertool_export.c` `stage_export`, `stage_found`;
  `wiperfile.c` `wiper_gen_search`). The Export put its new meshes into the GEN's folder, which the game searches only
  when a `SearchPath` of the GEN names it: else the car lost its body in a race, in rFactor 1 too (Shift Street's
  Barracuda, `SearchPath=<VEHDIR>` alone; the Porsche 906, whose `<TEAMDIR>` is each VEH's folder). Read in the window
  of each VEH, 595 of the 1,884 GENs that the author's cars draw are so. Each new mesh is now looked for in the exported
  GEN's window, for the car loaded and for every VEH of the catalogue that draws that GEN (`spin_gen_folders`,
  `carlist_gen_vehicles`: the reading of a car's load, not a copy of it), and must be the first file of its name there.
  When one is not, the export is made again with the meshes in `<GEN name>_orw` beside the GEN and one `SearchPath` line
  for it before all the others; the search is done again, and a mesh still not found refuses the export. Not the GEN's
  own folder added to its window: files loose beside the GEN would then come before the mod's MASFiles (46 of those
  GENs have some, 10 cars would read another file). Not a path in `MeshFile=` (a blank ends it, and the port keeps 63
  characters of it). Not a folder already searched: it is the whole series' (1,411 mesh names are in several cars).
  A car whose meshes were found before exports the same files, byte for byte (the Shelby, the 997 GT3, the Mini).
- **An export undone in the tool**: the mods are mounted again and the car opened again (`cartool_reopen`). The model in
  memory was still the exported one, without the meshes the player's file names: a Save wrote that file without its
  faces, and the next Export took the old files. The exports an earlier version made are searched too, when the car is
  opened (its state says it) and when they are ticked in the Export's window (refused).

**Verified** (12 December 2026, the test copy of the section above):
- unit checks of the list and the file: added and taken off in any order, two blades on one mesh, 16 meshes and 4096
  faces at their limits, written and read back, the keys in any order; the user's twelve wiper files and eleven GENs
  through the former code and this one: the same texts;
- the Golf: its front wiper (an instance of three LODs) and Shift+click on the other one: 296 faces of 4 meshes (96, 72
  and 32, then 96: the files' own counts), off again 200 of 3, one face off 295, Ctrl+Z and Ctrl+Y; the bonnet and the
  cockpit's copy refused; saved, the car opened again: the same;
- a race of it in the rain, seen from in front: the two wipers turn as one about the one pivot, the third stays; from
  the driver's seat the cockpit's version made of two meshes does too;
- the Impreza's first blade with a face of the front bumper and one of the rear wing: exported, its GEN holds three
  `MeshFile=` lines in `WIPERLEFT` and three `_orwrest` meshes; the car opened from the zip is complete; the same for a
  blade of the port's only, by its shipped file;
- Shift Street's 1969 Shelby GT500, whose arm, frame and clip are in one mesh and whose rubber is in another, outside as
  in the cockpit: each of its two wipers made of 106 faces, piece by piece, the cockpit's copy of the driver's of 128;
  the windscreen and the bonnet refused; one face and one piece taken off, Undo and Redo, saved, opened again, exported
  (nine files, every mesh the GEN names is there), raced in the rain: nothing of them stays behind, outside or from the
  driver's seat (the passenger's wiper's own copy in the cockpit was not set: it stays there, as the tab Cockpit says);
- the same car's file written four ways (its angles in order, the same sweep by the opposite axis, the ends swapped, the
  opposite axis with a negative start, one blade over 200 degrees), each raced from the player's file and from its
  export: the blades take the same places and go the way the file says;
- the Endurance Series' 997 GT3, whose one wiper stands upright in the middle of the windscreen, the end of its pass,
  and is there three times in the model (outside, the TV cockpit, the cockpit) and once more in the cockpit's body: its
  two ends by hand, swapped, the cockpit's copy of three pieces, saved, exported, the export undone; raced from the file
  and from the export: one blade, the wiped surface on its side, outside and from the driver's seat;
- RallyWorld's Mini Cooper S: its two wipers by the parts list, saved, exported, raced; its ends swapped, then the car
  left without saving: the file as it was;
- `porttexts`: 375 texts in 7 languages, 0 that do not fit.

### A wiper on two arms (13 December 2026)

**Why** (the user's wish of 13 December 2026: "a small function that can be ticked for the wipers that have a double
arm for the blade; those are jointed: the blade takes no rotation as it sweeps"). A wiper turned in one block lies down
on the glass; on the Porsches 904 and 906 and the Ferrari 330 P two arms hold the blade upright, on the Fiat-Abarths and
one Simca Rallye 2 a bar joins two blades, one arm each: the same motion.

- **One motion** (`wiperarm.c`, pure geometry, no file, no model): the first arm turns by the sweep's angle about its
  pivot; the carried part (the blade and its mount, or two blades and their bar) goes with that arm's end and keeps its
  direction; the second arm turns about its own pivot and reaches its own hold on the carried part. Everything that
  draws, wipes, casts a shadow, shows in the tool or measures such a wiper asks `wiper_arms_matrix`.
- **The linkage.** Two arms and their holds are a four-bar linkage. With arms alike and parallel the carried part does not
  turn at all. The models are some millimetres off, with holds only 2 to 5 cm apart, and the true linkage of such a model
  turns the blade by a lot or jams. So the linkage is used when it closes over the whole sweep and turns the carried
  part by less than 5 degrees (`LINK_TURN_MOST`); else the blade keeps its direction, what the user asked, and the
  second arm's length gives. `Linkage=1` (the tool's second box) asks for the linkage all the same, when it closes.
- **The file** (`wiperfile.c`, `docs/MODDING_WIPERS.md` "The file"): `DoubleArm=1`, `FirstArm=`, `SecondArm=`, `Pivot2=`,
  `End=`, `End2=`, `Linkage=`. Any number of blades: the list grows (`wiper_file_room`), 64 at most (`WIPER_BLADES_MAX`), the
  model's slots too (`WiperSlot`, `wslots_room`); only the blades whose meshes the car has are drawn and wiped. 0.8.1 and
  before skip the keys they do not know and turn the wiper in one block; of more than 8 blades they read the first 8.
- **On a curved windscreen** (`wiper_arms_lay`, `spin_wiperarm.c` `wf_arms`). The blade's rubber is found on the carried part
  (the longest straight run of its points, twice for two blades), nine points of it, and the glass under each, at 33
  steps of the sweep: the carried part is raised, tipped along the blade and rolled about it so that the rubber keeps
  the distance the model gives it, 0.5 mm at least (a rubber modelled inside its glass is raised out of it). The second
  turn of the arms' ends follows.
- **What it wipes** (`spin_wiperarm.c` `wslot_wiped`, `rainfx.h` `RainWiper.arm`, `rainfx_wiper_line`; the programs
  `vk_glass.c` `wipe_at`, `vk_prog_glsl.c` `car_wipe_arm`): the band of a line that goes with an arm's end without turning, not a
  sector. One more sum a fragment for such a wiper, none for the others.
- **The box** (`wipertool_arms.c`; "Double arm: the blade does not turn"). From the piece chosen the tool takes every slim
  piece nearer than 8 mm, one after the other; the straight ones of 15 cm and more are bars; two bars alike, one end
  of each held by the rest, are the arms, the bar between them or beside them the blade. Two arms modelled as one piece
  are cut between them (`piece_cut`). The pivots' caps go with the arm whose free end is nearest. The farther levels of
  detail take the roles of the near one. A click corrects a piece, Ctrl+click a face; a click takes of a piece only what
  has the role clicked. The cockpit's own two-arm wiper is found whole, from the outside blade's place; a cockpit that
  models one arm alone (the 330 P's) gives the bar held by another whose free end is nearest the outside's pivots.
- **The Export**: the game knows one turn about one axis, so `WIPERLEFT` holds the whole wiper and turns in one block in
  rFactor 1; the modder's file beside the GEN names the arms, and the port moves them.
- **Both sides of the blades** (`PORT_WIPER_BOTH_SIDES`, `spin_wiperarm.c` `wf_both_sides`). A cockpit's blade is often a
  sheet modelled for the driver's eye; turned, it showed its missing back. The parts a wiper file moves get their
  second side as faces of their own with their normals turned over, so that their light is right, once at the load. A
  face of something solid (another face behind it within 3 cm, turned the other way) stays alone. No state of the
  renderer changes, and nothing else of the car is touched.

**The rain on the glass**, defects found with the same cars:

- **Windscreens without drops** (`spin_rain.c` `rain_expo_prepare`, `rain_roof_over_cockpit`, `glass_auto`). The car's
  collision mesh, never drawn, was counted as a roof over it: 49 models of one mod had a dry windscreen. A mesh the game
  never draws is now neither a roof nor a glass.
- **Dry dashboards** (`rainfx_expo.c` `rx_try`, `rx_pieces_dry`). With that hull gone, the top of some dashboards took
  water: a vertex was tried 2 cm out along its normal, which is past the glass at a windscreen's foot, and a dashboard
  that reaches out of the body by a corner let the water run in along its triangles. What a closed cockpit's view draws
  is now tried at 2 mm as well, and a piece of it whose mean exposure is under a quarter takes none. An open car's
  cockpit takes the rain as before.
- **A roadster's wiper.** The same mesh made roadsters closed cars; they are open again, and the port's own wiper was for
  closed cars only. An open car has one when its driver looks through the windscreen (the level line ahead from his eye
  meets it: `rainfx_glass.c` `windscreen_before_eye`), so not a single-seater nor a low prototype.
- **The port's own wiper in the mirror** (`spin_draw.c` `dv_screen_seen`). The mirror's view of the watched car leaves its
  body out, as the game does; the port's drawn wiper, which is no instance of the model, did not know it and hung
  across the mirror. It is now drawn where the body is.

**Verified** (PC, 13 December 2026; races in the rain on copies, the pictures and the logs outside the repository):

- **The tool** on nine models of one mod (the 904, the 906 and its Targa Florio version, four Fiat-Abarths, the Simca, the
  330 P), each by one click on the wiper and the box: both arms, both pivots and the blade found, outside and in the
  cockpit. A piece corrected with the mouse, Ctrl+Z, the save, the Export to a zip made for the test and its Undo, a
  race with the exported zip.
- **The motion**, measured on the model's own vertices at five angles of the sweep: the blade's direction changes by 0.02
  degrees at most outside on the 904, 0.10 on the 906, 0.78 on the 330 P, 0.57 at most in a cockpit; the second arm
  stays within 0.06 mm of its pivot and of its hold. Its length changes by 9 mm outside on the 904 (52 mm in its
  cockpit), 5 mm on the 906, 3 mm on the 330 P, 1 mm on the Fiat-Abarths, not at all on the Simca. The rubber stays 0.1
  to 13 mm over the outside glass, as the models lay it.
- **The true linkage** of those models (what `Linkage=1` gives): it jams on the 904 (the direction kept); it turns the blade
  by 10.6 degrees at most on the 906 and the 330 P, by 0.2 on the Fiat-Abarths, by 0.3 on the Simca.
- **The races**: the five cars at six instants, outside and from the driver's seat, the glass wiped under the rubber; a
  left-hand drive Jaguar E-Type with a file of 12 blades, its three wipers turning.
- **Files from before**: the author's twelve files and five more cars: the wipers at the same pixels as with the build
  before. The 906's new file read by the build before: the wiper in one block, no error.
- **The rain**: the survey (`matrainonly`) of 675 cars of seven installs of series, the same glass with drops and the same
  open or closed cockpits; 113 cars of the mod at fault changed, all as wanted. After the dry dashboards 496 cars were
  surveyed again: the same glass and cockpits, only pieces inside the closed cars drier.
- **The cost**: 13 cars in the rain, 1920 x 1080, from a 906's seat: a frame of 3.57 ms before and after; the graphics card
  2.68 ms, then 2.78 (the windscreens and bonnets that now take the rain).
- `tools/simtest`: 32 of 32 outputs in float and in double, walls -222.82 and -222.27. The smoke at 0 and 2 workers and the
  smoke in the rain the same as `main`'s (`544179a9f69b`, `3f95893ad350`). filefuzz's new target (`wipers.c`): 537,173
  files, no fault. `porttexts`: every text of the box fits in the 7 languages.
- Not done: two meshes of one car under one name (a far level of detail of some models): the mesh's name is the key of
  the file, of the tool's picking and of the Export alike.

## Car Tool (the port's own)

**Why** (the user's wish of 4 December 2026): "take the studio made for the wipers, rename it Car Tool, the all-in-one
tool for the cars, and make it open on a page that lets us choose what to do: create a car, edit one, which
modification". Not a rule of the game: a tool of the port, a mode of the engine that loads no session; nothing of a race
changes, so no port choice. Its texts are the port's own (`porttext.c`, the game's 7 languages); its name, "Car Tool",
is the same in every language (the user's decision). For players and modders: `docs/CAR_TOOL.md`.

**A closed program** (the author's decision of 5 December 2026: the tools are part of the project's own creation, to be
used with its launcher, their sources not given): Car Tool is `cartool.exe`, beside `rfpc.exe` (`dist\rfpc`, a copy's
`rfpc` folder), under the launcher's licence (`platforms/pc/launcher/LICENSE.txt`, which covers both programs). It is
the engine's objects (`rfpc_game`) and Car Tool's own files, `cartool.c`, `cartool_modules.c` and `wipertool.c`
(`cmake/sources.cmake` `RFV_SOURCES_CARTOOL`, headers `SPDX-License-Identifier: LicenseRef-Open-rFactor-Launcher`),
linked with `rfpc.exe`'s libraries and options, as a window program (no console) with its icon
(`platforms/pc/CMakeLists.txt` `rfpc_program`, built where `game/cartool.c` is); the three files stay out of the public
repository (`tools/public_release.txt`). `rfpc.exe`, in the working repository too, is exactly what the public sources
build: it links `cartool_public.c` (`RFV_SOURCES_CARTOOL_PUBLIC`), the interface of `cartool.h` that `main.c` calls,
Car Tool absent: `+cartool`, `+wipertool` and `wtscript=` write once "cartool: Car Tool is not in this program: it comes
with Open-rFactor's releases (cartool.exe), opened by their launcher's Tools page", and `cartool_start` answers 0, so
that `cartool_words` adds none of its words and the game starts as without them. The Vita links the public piece too
(it has neither mouse nor keyboard). What a race needs of the tool's work stays public: the wiper file's reader
(`wiperfile.c`), the engine's helpers of `spin.c` that draw and wipe the blades ("The wiper tool"), the list of the
cars (`carlist.c`, `cartree.c`). Nothing of the game changes: `cartool.exe` runs the same engine, `rfpc.exe` the same
game.

**The start** (`main_session.c` `cartool_words`, `cartool.c` `cartool_start`): `cartool +cartool` opens the home; `+wipertool
"<rFm>" "<VEH>" ["<track>"]` (the wiper tool's words, still accepted, and its scripts with them) opens Car Tool on that
car's wipers directly, the way at the top already "Car Tool > the car > Wipers". The launcher's Tools page, card "Car
Tool", "Open Car Tool", starts `cartool.exe +cartool` from the copy's `rfpc` folder as Play starts the game (`wipers.c`
`wipers_cartool`, refused while the game or Car Tool runs: `app_game_state` counts the copy's `cartool.exe` as its game;
`PORTING_PC.md` §40.13 and §40.17). Until a session starts, `main.c` draws Car Tool's frame instead of the menus'
(`cartool_studio`, `cartool_studio_frame`), the system's cursor shown.

**The pages** (`cartool.c`; one frame each, drawn over the studio of the wiper tool: `cartool_studio_draw`, a floor, its
grid, a soft light, the car's shadow; the window's title "Car Tool", "Car Tool — <module>" in a module: `plat.h`
`plat_window_title`):

- **The bar** (`top_bar`): the way there, Car Tool > the car > the module, each part a way back (`go`); **Back**
  (`go_back`; Escape too, except in a module, whose Escape is its own, and in the list, where it first clears the
  search); **Quit**.
- **The home** (`page_home`): "What do you want to do?" and two cards over the empty studio turning slowly. **Create a
  car** is greyed, its badge **Soon**; a click says in one sentence that it comes in a later version (`say`, 6 s, gone
  when the page changes). **Edit a car** opens the list.
- **The list** (`page_list`, `carlist.c`, the tree `cartree.c`): below. A click on a series opens it, on a car loads it
  (`car_choose`, `car_load`: the shell's load of the car's model as a race loads it, `spin_race_model`, its box, its
  driver's eye and its floor read for the camera); the search box above (typed text by Car Tool's rule of the keys,
  `cartool_key_char`: "The race wipes as the tool does, the glass chosen, the blades from the cockpit" above; Escape
  clears it, the wheel scrolls).
- **The car's page** (`page_car`): the car turning slowly (the right button turns it, the wheel zooms), its name, its
  example, its VEH file, then **Modifications**: one card per module (its name, its sentence, the car's state for it, in
  colour when it is the player's), and a discreet line "Other modifications will come"; **Change car** goes back to the
  list. Leaving the car's page never asks: a module's work is saved or dropped when the module is left.
- **A module** (`module_open`): its own frame under the bar.
- **The question** (`question`): leaving a module whose work is not saved (Back, the way at the top, Quit, the window's
  close box: `plat_close_asked`) asks first: "Save and leave" (or "Save and quit"), "Leave without saving" (or "Quit
  without saving"), "Cancel". Left without saving, the module's `close` puts the car back as its files have it.

**The modules** (`cartool.h` `CarToolModule`, the list `cartool_modules.c` `g_cartool_modules`): a module gives its
name and sentence, `available` (its card greyed when 0), `state` (a word or two for the list, a sentence for the car's
page, and its kind for the badge's colour), `prepare` (before each load of the car), `open`, `frame` (`CARTOOL_STAY`, or
`CARTOOL_RACE` for "Try in a race"), `dirty`, `save`, `close`, `script` (its own actions of the test script). The shell
gives it the studio, its camera (`g_car_view`, `cartool_view_preset`, `cartool_orbit`, `cartool_look`, `cartool_pan`,
`cartool_zoom`, `cartool_view_ray`, `cartool_project`), the studio's rain (`cartool_rain`), the pointer and the keys of
the frame (`cartool_pointer`, `cartool_keys`: none while the question is open), the bar's height and the script's labels
(`cartool_hit`). The first module is the wiper tool (`wipertool.c` `g_wiper_module`; "The wiper tool (the port's
own)"). The next one is a file, a line of `g_cartool_modules`, a line of `cmake/sources.cmake` and its texts: nothing of
the shell changes.

**The list of the cars: the launcher's rule, rebuilt in `rfpc`.** The launcher's lists ("Steering per car", the tyres
manager, "Wipers per car") read the cars through `platforms/pc/shared/orf_cars.c` and `orf_modview.c`, parts of the
launcher, a closed program: `rfpc`, free software, does not link them. `carlist.c` (`carlist_build`) rebuilds the same list from
what `rfpc` holds already, the game's catalogue of the vehicles (`content.h`: every VEH of the copy, the mods' archives
and folders mounted by `modfs.c`, `~Mod Archives`, `~Mod Folders`) and the series (`rfm.h`):

- a car is one HDV (`HDVehicle=` of its VEH files, found under the VEH's `VehiclesDir` as the game finds it);
- its series are the rFm files whose vehicle filter is not `*` and takes one of its VEH files under the rFm's own
  `VehiclesDir` (the copy's `Config.ini` one when the rFm names none);
- a car in no series is listed under "Other cars (in no series)" by its first folder under `VehiclesDir`;
- its example is a VEH's `Description=`, else its team; the car loaded is a VEH of its first series, else of a series
  whose filter takes every vehicle (`*`).

Since each series reads its own mod apart (21 December 2026: "Each series' mod apart (port choice)"), the list is
read with every mod, as rFactor's own series read them (`apps.c` `apps_every_mod`), and the car chosen is loaded under
a series of its own, its own mod's first, opened over its own archive as its race opens it (`car_series_open`,
`carlist.h` `CarListTry`).

The tree (the groups, the sort by folder, series and name, the search on the name and the HDV, the rows' text) is the
launcher's `cartree.c`, shared: it moved to `game/cartree.c` (no dependency; the launcher's `launcher.cmake` builds it
from there, its lists fill it from `orf_cars.c` as before). Each car carries its state for the modules (`car_badge`:
the module's `state` asked once per car, when its row is first drawn; the badge at the row's end).

**Export and Undo stayed in the launcher until 5 December 2026.** The export of a mod's car's blades (`orf_wiperarc.c`)
reads the copy through the launcher's view of the mods (`orf_modview.c`) and writes with the launcher's archive of the
rain tyres (`orf_rainarc.c`): both closed, `rfpc` cannot link them, and a copy of them in `game/` would put the
launcher's code under the GPL. So the screen "Wipers per car" stayed, under the card "Car Tool", for the Export and the
Undo of the car chosen (its "Wiper tool" button gone: the editing is Car Tool's). Once Car Tool became a closed program
of its own, they moved into it ("Car Tool's Export: the cars ticked into a zip named").

**"Try in a race"** (a module's `CARTOOL_RACE`): the session of the words (`opponents=0 weather=3`, the track given or
the profile's) with the car of Car Tool (`cartool_race_car`: its series' rFm, its VEH), driven; a line at the top of
the screen says how to come back (`cartool_frame`). Once the session is left (`race_active` 0), `cartool_studio` loads
the car again (`back`: the module's `prepare` keeps its work) and reopens the module.

**The test script** (port tool; `wtscript=<file>` among the test words; `cartool.c` `wts_action`, `wts_frame`): a line a
step, as a player would: `wait N` (frames, `Ns` seconds), `click LABEL` and `hover LABEL` (a label drawn in that frame:
a button, a card, a series, a car's HDV, a part of the way at the top; the label found once, the button let go even when
the press changed the page), `orbit`, `wheel`, `key` (a name, or a key's DirectInput code: `key 0x4F`), `type`, `hold`,
`shot NAME` (`wt_NAME.tga`), `log`; then the module's own (`script`; the wipers' `glass` logs the Glass step's parts,
and `scroll MESH:PRIM` in that step brings a part's row into its list). It waits while a car or the list loads.

**Verified** (4 December 2026, a marked test copy with junctions to an rFactor 1 installation, Shift Street's archive and
a Ferrari 360 as a folder of `Mods`; the window 1280 x 720, sound at 2 %, `nopad`; pictures kept outside the
repository):

- the launcher's `--gui-cartool`: "Car Tool opens.", `rfpc.exe +cartool` started, the home in French;
- the home: "Create a car" greyed with its badge, its sentence on a click; "Edit a car" opens the list (34 cars in 6
  series, read in 0.01 s);
- the list: Shift Street Mod opened (the Golf's three HDVs and the 360 of the folder under it), the search "golf", the
  Golf loaded from the ZIP (3.9 s the first time); Escape cleared the search, "360" found the folder's 360, loaded;
- the car's page with its state, the Wipers module, a part chosen (`part WIPERRFEXT`), Back: the question, "Save and
  leave": the file written (`rfpc\Wipers\Shift_Street_VW_Golf_Mk2_Golf92.ini`), the car's page saying so;
- the launcher's Export of that file (`--wipers-click`): the list then marked the Golf "Exported", the car's page
  "exported into the mod's files by the launcher"; the Undo (`--wipers-click` again): `Exported=0`, the archive gone;
- `+wipertool Shift_Street.rfm Golf92_01.veh` with a script of the wiper tool's: the Golf's wipers opened directly;
- "Try in a race" from the module: the session at Brianza_JR, left at its clock 20 s (`mpleavetrack=20`), the car
  loaded again and the module reopened, then Back and Quit.

**Verified** (5 December 2026, Car Tool made a closed program; windows of 1280 x 720 at most, sound at 2 %, `nopad`):

- the branch's build, no warning: `rfpc.exe` (11,962,368 bytes) and `cartool.exe` (12,094,976 bytes) side by side in
  `dist\rfpc`, both window programs (the PE subsystem 2) with the icon; `Open-rFactor.exe` packs 371 files of
  `dist\rfpc`, `cartool.exe` among them;
- the public export (`tools/make_public_release.py --rev HEAD`): 0 blocking, 818 files, none of Car Tool's three,
  `cartool.h` and `cartool_public.c` in it; its tree built by `platforms/pc/build_pc.ps1` alone ("cartool.exe: Car
  Tool's sources are not in this checkout"), no warning, `rfpc.exe` only; that `rfpc.exe +cartool` (headless, 900
  frames, the frozen profile): the absence line once, then the menus as without the word, its end clean;
- a marked test copy updated by the branch's packed `Open-rFactor.exe` (`--install` on the copy: "port: 371 files"):
  its `rfpc` folder holds `cartool.exe`, identical to the build's, listed in `install.files`;
- `orf_gen_ui_data --check`: 0 texts to translate or to update in the 26 languages.

### Car Tool's Export: the cars ticked into a zip named (5 December 2026)

**Why** (the coordinator's brief of 5 December 2026, then the user's wish the same day: at Car Tool's Export, ask which
cars to put in and the zip's name, so that a zip of wipers can be given under the name he likes): the launcher's
"Wipers per car" kept the Export and the Undo only because `rfpc` could not link the launcher's closed code; Car Tool
being a closed program of its own, they moved into its wipers' module and the launcher's screen went. Not a rule of the
game: a tool of the port. In a race nothing changes: `modfs.c` mounts a member made over a mod's file by that file's
size and CRC whatever the archive's name ("Mod archives (port choice)", "A file made over another archive's file").

**Where** (`wipertool_panels.c` `export_panel`, the step "Save and export"): under Save and Add a blade, **Export into the
mod** and **Undo the export**. A button that cannot act is greyed and a sentence under them says why: a car that is not
in a mod's archive, a copy that is not Open-rFactor's (no `OpenRFactor.install`: the player's own installation is
never written), work not saved, no export ready (Save makes it), the car already exported (the launcher's rule: Car Tool
reads the exported files, so the car is undone before it is exported again; a car whose mod's file changed since is
exported again at once). Then the car's state and its zip (green when the game reads its files; orange when the mod's
file changed, when another archive's file made over the same one is read instead, or when its zip is turned off). The
state is read again after each action (`export_read`), the list's marks when the module is left (`module_leave`).

**The window** (`export_box`, the question `ASK_EXPORT`): the cars ready (`wiper_export_cars`), as boxes to tick, the
loaded car first and ticked; each row ends with "ready" or the zip it is in. The zip's name, `~Open-rFactor wipers`
first (`WIPER_EXPORT_ZIP`), `.zip` after it, typed with Car Tool's keys (code page 850, the game's fonts: `wx_utf8`
makes the file's UTF-8 name, `shown_name` the other way); under it the name's check in one sentence (green for a new zip
or one of ours completed, orange otherwise), and "A car is in one zip at a time". **Export** (Enter) is greyed until a
car is ticked and the name is good; **Cancel** (Escape) closes. A success closes the window and says where the cars
went.

**The name** (`wiperexport.h` `wiper_export_name`, `WE_NAME_*`): a file name of Windows, no folder: no control
character nor `< > : " / \ | ? *`, no dot or space at its end, not a device's (CON, PRN, AUX, NUL, COM1 to COM9, LPT1 to
LPT9), 200 bytes at most; no folder of Mods of that name (with or without `.zip`: it would be read in the zip's place).
An archive of Mods of that name must be one of ours, else it is refused with its reason ("another person's mod is never
written"; the launcher's rain tyres' archive is not ours either); one that cannot be read is refused too. One of ours
is completed: its other cars stay.

**Ours, whatever the name** (`orf_wiperarc.c` `wiper_arc_ours`): a zip read whole whose every member made over another
archive's file (`ArcOver`) carries the note "Open-rFactor wipers" with its car, and whose other members are the new
files those notes list (`files=`). The states, the window's rows and the Undo find a car in any of them, a zip renamed
by hand included. **One zip per car** (`wiper_arc_export`): the cars' earlier files are replaced in the zip named, then
taken out of every other zip of ours (rewritten, or removed once empty); a member of another zip on the same mod's file
for a car not exported now refuses the Export (that car is undone first), so that two of our zips never lay a file over
the same one. The mod's file a member is made over is found whatever the zip's place in the alphabetical order
(`own_arc_below` over the whole list), as `modfs.c` mounts it. The Undo (`wiper_arc_undo`) takes the car out of every
zip of ours that holds it; each car's wiper file says so (`Exported=`).

**The code**: `game/wiperexport.h` (closed, plain C) is what `wipertool.c` calls; `orf_wiperarc.c` writes it over the
copy's mods as `rfpc` reads them (`orf_modview.c`) with the writing of the own archives (`orf_ownarc.c`, taken out of
`orf_rainarc.c`, which uses it too). The four shared files are built into `cartool.exe` only
(`platforms/pc/CMakeLists.txt`, `rfpc_cartool_shared`, among Car Tool's private lines); `orf_ownarc.c` and
`wiperexport.h` stay out of the public repository (`tools/public_release.txt`). The launcher lost the card "Wipers per
car" (`wipers.c`'s screen, its window, its Slint page, its 25 texts in each language file); `wipers.c` keeps the card
"Car Tool" and its "Open Car Tool". Its Mods page never offers "Unpack to edit" for a zip with a member made over
another archive's file (`mods_internal.h` `MArc.over`): a zip of ours renamed by hand is not a mod to unpack.

**Verified** (5 December 2026; windows of 1280 x 720, sound at 2 %, `nopad`; the F1 (2000) RVR mod's archive copied
into each test root's own `Mods`; the pictures and the zips' listings kept outside the repository):

- the build, no warning (`rfpc.exe`, `cartool.exe`, the launcher);
- a root that is not Open-rFactor's (junctions to an rFactor 1 installation): Save of the Arrows' port's drawn blade
  made its export (in `rfpc\run`, the installation not written); Export and Undo greyed, "Only in a copy made by
  Open-rFactor: the player's own installation is never written.";
- a marked copy: the Arrows and the BAR saved; the Arrows exported under the first name: `~Open-rFactor wipers.zip`
  holds `GameData/`, `A21.gen` made over the mod's (CRC 5BA38D24, 22,406 bytes) with its note and `A21.wipers.ini`;
  its state "Exported into ~Open-rFactor wipers.zip: the game reads its new wipers.", Export greyed; Undo: the zip
  removed, the car ready again;
- both cars ticked, the name typed `essais wipers`: one zip of five members, two notes; the BAR's Undo left the zip with
  the Arrows alone;
- that zip renamed by hand `Mes essuie-glaces.zip`: the Arrows' state named it; its Undo removed it;
- the mod's archive's name typed: refused with its sentence, Export greyed; Escape closed the window; the mod's archive
  unchanged (its SHA-256 the original's);
- the launcher's `--shot` on the copy: the Tools page without "Wipers per car";
- `porttexts`: every text of the port fits in the 7 languages.

## Headlight beams as light (port choice)

24 November 2026. **This is not the game's rule**: the user's wish ("the headlights' lighting a real beam of light on
the ground instead of a texture"). Two named choices, `~Beam Light` and `~Beam In Air`; at 0 the game's projection
("Headlights (the game's rule)").

**What the game draws** (`spec_phares.md` §6.5): the car's `HEADLIGHT` projector lays its picture (`HEADLIGHT1.DDS` of
`cmaps.mas`) over what its almost parallel camera reaches, as a screen (`InvDstColor, One`) of the picture x
sqrt(max(0, N.l)) x the receiver's base map, without fog. Its light is painted in the picture (`HEADLIGHT1`: white from
5 to 18 m ahead, 0.74 at 26 m, 0.42 at 42 m, 0.1 at 55 m for the 26 m projectors of most mods), whatever the distance
from the lamps; l is the projector's own direction (23 degrees down), not the way to the lamps, so a wall facing the car
and the road get about the same; the screen brightens a dark surface as much as its picture allows, by day as by night;
the ground behind the nose inside a mesh of the list takes the picture's clamped edge. Seen from the cockpit it reads as
a picture laid on the road.

**What the port does with `~Beam Light`** (`lights.c` `lights_view_pass`, `car_lamps`, `car_hot`, `beam_exposure`,
`lights_receiver_blend`; `shaders.c` `shader_proj_light_text`, `proj_program`; `spin_meshes.c` `projector_lamps`, `lamp_faces`,
`beam_stencil`; `gfx_vitagl_prog.c`; `platforms/pc/src/vulkan/vk_prog.c`, `vk_frame_draw.c`):
- **The same beams, receivers and passes as the game**: which cars, `Max Headlights`, `~Max Beams`, the watched car's
  first, `Headlights On Cars` with `Dyn`, `~No Beams On Cars`, never the car that carries it, the mirror's cameras, the
  receivers' lists and their 0.1033 s, the pass after the transparent buckets, its depth: unchanged. The receivers whose
  material draws with a mod's HLSL shader are lit like the others: the pass draws every receiver with its own program
  (`f.proj`), from the receiver's vertices and base map, whatever program the material draws with (`coreasmod`:
  Brianza drawn through the mods' path, lit the same). Only the program (`GfxProgFeat.proj` 2, made at the track's load
  for each vertex layout, as the game's) and the blend change: added (`ONE, ONE`; `SRCALPHA, ONE` on a blended
  receiver).
- **The lamps** (each lamp at its own place since 26 November 2026; `spin_meshes.c` `lamp_faces`): two, one each side, where
  the light comes from: the faces that light up, the triangles of the materials the game switches with the headlights
  (the material groups with images of the meshes `HLGLO_DS` and `HLGLO_PS` of `HLIGHTDS` / `HLIGHTPS`, spec_phares 5.2),
  of the nearest level of detail that has them (a far level may merge both lamps into one quad), split by the side of
  the body's centre plane each triangle's centre lies on, whatever mesh holds it, each side's lamp at the centre of its
  faces weighted by their area (car space); a head lamp's faces those in the body's front half, a brake lamp's those in
  its rear half, all of them when none lies there (28 November 2026: a glow mesh may hold the other end's lamps too,
  SSTR's 997 GT3 RS's `HLGLO_DS` its tail lamps, whose centre fell behind the car's: "A mod's cars surveyed one by one
  (port tool `carsurvey`, 28 November 2026)"); a head lamp with no face in the front half has none, its lamps at the nose
  as below (the same day: the Dodge_ChargerDAY's closed lights, whose two head lamp instances take a mesh of its tail
  lamps alone, sent its beams out of its tail; the game's beam lights the road ahead, the user saw it). A mesh carrying
  both lamps is split by side (560 of the 595 GENs with both
  sides have one, a quarter of its faces' area or more on each side: RallyWorld's glow meshes, one for both instances or
  for one of them; the Panoz GT2 a mesh a side), several lamps on a side give one lamp at their centre. One side only (5
  GENs: two instances on the same mesh, as RallyWorld's `A4DTM`, or a mesh that never switches): the other side its
  mirror image across the centre plane, head lamps coming in pairs symmetric about the vehicle's median plane (ECE R48,
  their places in width). Without the pair (47 of the 647 installed GENs with a projector, RallyWorld's rallycross cars
  among them, as in the game that shows no lamp on them) both lamps at the body's nose 0.65 m above its floor on its
  axis (ECE R48 puts dipped headlamps 0.5 to 1.2 m high); a car without both head lamp instances, `HLIGHTDS` and
  `HLIGHTPS`, has no beam at all since 28 November 2026, as in the game (spec_phares 6.1). The 595 cars with both sides: their lamps 0.22 to 1.68 m apart
  (1.16 m the median), the Panoz Esperante GT2's at x = -0.73 and +0.73 m, 0.45 m high, 1.90 m ahead of the car's
  centre. Until 26 November 2026 the port averaged the spheres' centres of those meshes into one lamp on the car's axis,
  lit with both lamps' intensity: the beam left the middle of the nose (the user's report on the Panoz). The log's
  `lamps:` line gives each model's lamps (below). The car's forward is its projector's direction on the car's level.
- **The light at a point** (per pixel): E = the sum over the two lamps of I x S_i x V_i x max(0, N.l_i) / d_i^2, each
  lamp with its own direction l_i, distance d_i, vertical profile V_i and stencil S_i, nothing behind it (a soft edge
  from its side).
  - I, `~Beam Light`'s value: each lamp's peak intensity, 20,000 cd: a dipped headlamp's (ECE R112 class B asks at
    least 10,100 cd at its 50 m and 75 m points; halogen lamps give about 15,000 to 25,000);
  - S, the stencil: the projector's picture where the game's camera puts it (its texture matrix, clamped, unchanged),
    its brightness held to 1 from 0.3 up: the mod's shape, its width and reach and its soft edges, not its painted fall
    with the distance, which the light now has by itself. Each lamp casts it from its own place: S_i is the picture
    moved across by the lamp's offset from the pair's middle (in the picture's coordinates, spec_phares 6.2: 0.5 x the
    offset on the projector's right and up axes / 1.3 R, the almost parallel projection's, within 1 % over the ground
    it lights), so that near the car each lamp's light starts at that lamp and far ahead the two overlap as the mod
    painted them, the pattern wider by the lamps' spacing. It is read from the picture's smooth copy (below);
  - V, a dipped beam's vertical profile (ECE R112): by t, the tangent of the point's drop under the lamps' horizontal,
    V = min(1, t_hot / t) under the hot spot (the foreground at 5 m gets about a tenth of the peak, as the regulation's
    zone I keeps it), the cut-off from two thirds of t_hot up to the horizontal (the point 75R gives at least half the
    peak), 3 % above it (the glare zone's few hundred candelas), nothing from 4 degrees up. t_hot aims each car's hot
    spot at the far end of its stencil on level ground (where the projector's square's upper side meets the floor's
    plane: the reach the mod gave its beam): 0.6 degree for the 26 m projectors (their stencil reaches 57 m), 0.3 for
    the long lights' (`LONGHEADLIGHT1`, 105 m); the regulation's 50V and 75R points are at 0.86 and 0.57 degree;
  - N.l toward the lamps, d from them: a wall or a car facing the lamps takes their whole light, the road at a grazing
    angle little, and the ground's light falls as 1 / d^2 beyond the foreground.
- **The stencil's smooth copy** (`spin_projectors.c` `beam_stencil`, 26 November 2026): the stencil was the picture's brightness
  made three times steeper (smoothstep from 0 to 0.3) after the GPU's filtering, which brought the picture's own steps
  out as a staircase along the beam's edges (the user's report): in a DXT block a brightness of 0 to 0.3 has 10 levels
  of red and blue and 19 of green (the end points' 5 and 6 bits: steps of up to 0.15 of the stencil, made blocky by each
  block of 4 x 4 texels having its own two end points), and the texels' bilinear filtering is straight between texels,
  its kinks steepened too. Every installed projector picture is a DXT one but 10 (spec_phares 14), so every car showed
  it, the most where the edge is the sharpest: the long lights' `LONGHEADLIGHT1.DDS` (161 RallyWorld GENs), whose
  stencil the copy changes by 0.029 rms along its edge and 0.92 at the most (a hard edge of the picture: one texel from
  black to lit), the stock `HEADLIGHT1.DDS` to `HEADLIGHT3.DDS` (DXT5, 512 x 512) by 0.020 rms and 0.20 to 0.27 at the
  most. The picture as a 32-bit TGA steps less (0.012 to 0.018 rms: its 8 bits, only the bilinear kinks), but no
  installed car shows one: the game looks for `<name>.DDS` first and the ten GENs that name `headlight1.tga` find
  `HEADLIGHT1.DDS` (spec_phares 14). The picture has one level and is read without mips, so far ahead at a grazing
  angle its texels also flickered. The copy, made once at the
  car's load from the file's own bytes (its first level decoded): the brightness max(r, g, b) low-passed by a box of the
  compression's block (4 texels) applied twice, across and down (a tent of 7 texels: the block's period and its
  harmonics removed, the edge widened by about a texel, 0.1 m on the ground for the 26 m projectors), then held to 1
  from 0.3 up, stored in 8 bits with its mips, read trilinear and clamped. The same rule for every picture, compressed or
  not; the mod's shape stays. Without the copy (a picture that cannot be decoded) the picture itself, its brightness held
  in the program as before (`lamp2.w`). The log's `lamps: ~Beam Light's stencil` line gives each copy and what it takes
  away along the edge. The game's projection (`~Beam Light` 0) takes the picture as the game makes it ("Headlights (the
  game's rule)": one level, keyed, `Compressed Textures`' DXT for a picture that is not one). The copy and the colour
  below are made once per picture in the scene and shared by the cars that have it. With `~Projector Per Car` (1 on
  both machines, 27 November 2026, the user's wish; `spin_projectors.c` `upload_projector`), a picture is the file a car's own
  window finds for its `Texmap` (its archive and member, or its loose path, kept under the name and a hash of that
  place): two cars that find the same file share it, a car whose file differs keeps its own picture and its own lamps'
  colour (the Veloster N3's blue picture on the Veloster alone). At 0 the game's registry: one picture per name for the
  scene, the first car loaded that names it giving it to every later car (spec_phares 14), its colour with it.
- **The lamps' colour, the mod's** (`~Beam Colour From The Mod`, 26 November 2026, the user's wish: "the Panoz GT2 has
  yellow headlights"; `spin_projectors.c` `beam_colour`): the game's beam is its projector picture's colour laid on what it reaches
  (spec_phares 6.5), and the mods paint their lamps' colour there against the stock white `HEADLIGHT1.DDS`: the stock
  `HEADLIGHT3.DDS` is pale yellow (its lit texels' mean 0.558, 0.562, 0.430: the Panoz GT2 and GTR-1, the Venom, the
  2005 Rhez), `HEADLIGHT2.DDS` a xenon's blue-white (0.527, 0.530, 0.617: the Panoz Esperante road cars, the 2006 Rhez,
  the Howston, the Rayzor), the Veloster N3's picture blue (`COCKPITWRC3.MAS`'s `HEADLIGHT1.DDS`). Read once at the car's
  load (no cost a frame): the mean colour of the picture's lit texels (its brightness 0.3 or more, the stencil's lit
  area); within 0.006 of the grey in CIE 1976 u'v' (the tolerance of a nominal white light, ANSI C78.377's Duv, about a
  7-step MacAdam ellipse) it is a white and the lamps keep the warm white (`HEADLIGHT1.DDS` 0.003, `LONGHEADLIGHT1.DDS`
  0.001 to 0.003: 627 of the 647 GENs, unchanged); beyond, its tint (the mean over its own luminance) colours the warm
  white as it stands against the stock white picture in the game, the result brought back to the warm white's luminance
  (the lamps' intensity kept): the Panoz GT2's beam (1.009, 0.945, 0.622) against the warm white (1, 0.93, 0.80), the
  xenons' (0.986, 0.922, 0.923). 20 GENs are tinted (the list and the survey kept outside the repository,
  `captures/beams_lamps/`; 21 until 27 November 2026, when RallyWorld's Civic Mk4 showed its own warm yellow
  `HEADLIGHT1.TGA`, which the game never reads: `captures/lamps/`). As in the game a name's picture is the first car's
  of the scene: a Veloster N3 loaded first gives its blue to every car of the field whose projector names
  `HEADLIGHT1`, a white `HEADLIGHT1.DDS` loaded first makes the Veloster's white. Each lamp's light on the ground, its wet glints and the beams in the air take it (the air's
  rows 38 to 45, a car's colour each), and since 26 November 2026 the rain's streaks, the splashes and their veil
  that its head lamps light (`~Headlights In Rain`: `lights.h` `LightsLamp.colour`, the programs' rows 40 to 47, the
  splashes' light on the processor; its tail lamps keep their red): the Panoz GT2 field at night in a monsoon 14 s
  after the start, the rain over the track ahead pale yellow in its lamps (`captures/cameras_costs/task4_rain_colour/`,
  `steps=1`, `wseed=`); the OWChallenge06 field, its pictures white, the same 12 frames to the bit as before. The glows
  of the lamps (the materials switched with them, their "on" image x
  their emissive colour) were measured too and left aside: they are the lamp's face as seen, not the light on the road
  (the Panoz GT2's a saturated yellow, 0.998, 0.864, 0.010, but 276 of the 586 white-pictured cars whose glows were read
  have glows beyond the white tolerance, orange or red halos of white lamps: a 993 GT2's 0.960, 0.455, 0.282). Off
  (`~Beam Colour From The Mod` 0): the warm white for every car.
- **What it adds**: the receiver's base map x its material's diffuse x the lamps' colour x (1 - exp(-k E)), times the
  scene's fog fraction (linear on the distance, as the materials'): its own colour (dark asphalt, white lines, green
  grass, a red wall each answer by theirs), linear for a faint light, the surface's own colour at the most (as the full
  day shows it) for a strong one. The lamps' colour is the port's lamps' (1, 0.93, 0.80), a warm white.
- **The gloss of a dry surface** (27 November 2026; `shaders.c` `shader_proj_light_text`, `shader_proj_bind`; `spin_car.c`
  `spin_project`; `track_draw.c` `project_lot_bind`; `vk_prog.c` `proj_light_*_glsl`; `gfx_vitagl_prog.c`): the specular each
  receiver's material gives the sun, given the lamps. The game's term of the material's own program (`shader_pixel_body`:
  a lit family with the Blinn term, DX9 or DX8, or Direct3D's specular per vertex of DX7) is pow(|N.H|, its power) x its
  specular colour x the sun's colour, x its specular map where the program reads one; for each lamp the sun's colour is
  that lamp's light on the surface (its E as above, x N.l: nothing from a lamp behind the surface or grazing it), H the
  half vector between the lamp and the eye. Added through the same response as the diffuse: the material's specular
  colour (0..1) x its specular map (read at the uv pair its program reads it at; white without one) x (1 - exp(-the two
  lamps' lobes)) x the fog fraction, the material's own power: its colour at the most, as the full day's sun shows its
  highlight. No value of the port's: the power, the colour and the map are the material's. A material whose program
  has no specular (the diffuse families, the unlit) takes none; the vertex's normal, not a bump map (the beam's pass
  reads none). The inside of a car takes no gloss: its cockpit's parts (an instance shown only in the cockpit view) and
  every part of the car the view is in (its wheel, its dashboard about the eye). The beams have no shadows (below: what
  remains), so the lamps of the cars behind light a car's inside through its body; their gloss there turned the
  dashboard and the wheel's hub of the cockpit view white on the grid at night (the first try's pictures,
  `captures/lamps/t3_gloss/`); their diffuse light there stays as before. What shows: the paint of the cars ahead and
  around, their highlights where a lamp's reflection meets the eye (a car's bonnet and roof lit by the car behind it,
  seen from ahead), the guardrails' metal, the white lines, and the asphalt itself where its material is glossy (ISI's
  Brianza's is: the road between two cars shines toward the lamps of the one facing the eye, the dry road's glare of
  lamps coming toward one); one's own lamps on the road ahead reflect away from the eye, as on a wet road. Kerbs take it
  as any receiver (their material's own specular). Pictures outside the repository, `captures/lamps/t3_gloss/`
  (RallyWorld's EvoX at Brianza_JR at 22:00, dry, 7 AI cars on the grid, the headlights on at 4 s, the picture at 9 s,
  `steps=1`; `_pair` before above after): `cars_road_from_ahead` and `cars_closeup` (a fixed place ahead of the second
  car looking back, `viewat=`: the Mazda 787B's and the far cars' paint lit by the cars behind them, the road between
  them), `guardrail_own_car` (the guardrail's metal and one's own car's rear lit by the field behind), `left_side`,
  `cockpit_unchanged` (the cockpit view: the same picture but the rear view's mirror). Cost (PC, Release, RTX 4090,
  1,280 x 720, 8 samples; the same race with 11 AI cars, blocks of 5 s from the start): the beams' pass on the
  processor 1.43, 1.32, 1.01, 0.82, 0.47 ms a frame before and 1.47, 1.40, 1.07, 0.87, 0.49 after (3 to 6 % more: the
  specular map bound, the material's specular read), the GPU's time a frame 1.63, 1.62, 1.48, 1.41, 1.18 ms before and
  1.65, 1.64, 1.49, 1.41, 1.19 after (0.01 to 0.02 ms more), 366 and 479 frames a second before, 355 and 465 after (the
  same runs; the frame rates of the window are noisy by a few per cent). The Vita: nothing (`~Beam Light` 0). (`beam_exposure`): the game's picture shows each hour as an eye adapted to it
  sees it, from the GDB's colours of the hour. Its two ends are known physically:
  - the full day: the GDB's day ambient plus its day directional on level ground (ISI's tracks: (80,89,126) and
    (255,255,255), luminances 0.35 and 1) is a clear sky's 115,000 lux under a high sun (about 100,000 direct and 15,000
    from the sky): k_day = 1.35 / 115,000 = 1.18e-5 per lux;
  - the night: the night ambient plus the night directional, the moon's light in the game's lighting ((5,10,23) and
    (30,30,30): 0.039 and 0.118), is a moonlit night's 0.25 lux (a full moon high in the sky): k_night = 0.156 / 0.25 =
    0.625 per lux;
  - between them the eye adapts as the natural light of the sun's height E_nat (the usual clear-sky tables: 115,000 lux
    under a high sun, 55,000 at 30 degrees, 14,000 at 10, 700 at sunset, 3.4 at the end of civil twilight, 0.008 of
    nautical, 0.0006 under the stars; the moon's 0.25 added), by the power that joins the two ends: k = k_day x
    (115,000 / E_nat)^a, a = ln(k_night / k_day) / ln(115,000 / 0.25) = 0.83 on ISI's tracks (the sky's own exposure
    goes as the zenith's light to the power 0.75), held between k_day and k_night;
  - **the weather's light** (30 November 2026, the user's report: "they work great at night, but in full day, even
    when it is dark, they hardly light: they do not take the lack of light into account when the weather is bad and
    dark"; `sky.c` `sky_light_ratio`): the eye adapts to the light the scene is drawn with, not to the hour alone. By
    the law above the picture's light k E goes as E^(1 - a): a scene the port's sky draws at r times the light of a
    clear sky at the same hour (the ambient and the sun on level ground, the clouds' and the rain's dimming, at the
    camera, the lightning's flash left out) shows a natural light r^(1 / (1 - a)) times the clear sky's, about r^5.9,
    and the eye's exposure follows it (held to k_night). Until then an overcast sky let a quarter of the light through
    whatever the scene showed, and the rain nothing more. Mills_Long in the rain at 13:00 (the scene at 0.26 of the
    clear sky's light): k 3.77e-5 per lux before, 2.55e-3 after; the beams on the road ahead (a box over it, the picture
    with the lamps less the one without) 0.1 % of its luminance before, 3.9 % after (6 levels of 255 at the 95th
    percentile), as at the start of a dusk; at 17:00 in the rain (the scene at 0.69, a low sun's light mostly the sky's)
    1.4e-4 and 2.1e-4; at night the same (k_night); under a clear sky the same picture (r = 1). Without `~Sky Scene
    Light` the scene is not darkened and r is 1;
  - what it gives (lamps 0.6 m high, the 26 m projectors' hot spot): at night the pair puts 17 lux on level ground 5 m
    ahead (k E = 10: the asphalt shown as its picture), 4.2 lux at 10 m (93 % of its colour), 1.05 lux at 20 m (48 %),
    0.47 lux at 30 m (25 %), 0.26 lux at 40 m (15 %), 0.17 lux at 50 m (10 %, about the night's own ambient on it):
    the mod's painted fall at mid range, steeper beyond; a car 20 m ahead takes about 70 lux on its lower body (its own
    colours). At sunset (k = 8.3e-4) that car shows 6 % of its colour; at the end of civil twilight (k = 0.067) the road
    at 10 m 25 %; by day (k_day) a wall 30 m ahead at the hot spot, 44 lux, adds 0.05 % (nothing). The beam is strong at
    night and gone by day because it adds to the scene's light: nothing is tuned to the picture.
- **On a wet ground** (the PC's backend, with `~Wet Track Look`; rfpc's `proj_light_fragment_glsl`): where the wet look
  finds water (a surface facing up, the track's wetness, `~Puddles`' water), the beam's light is darkened as the wet
  look darkens the surface, and the water reflects each lamp's light toward the eye: Schlick's Fresnel of water x a
  normalized Blinn-Phong lobe from rough wet asphalt (power 60) to a puddle's mirror (2,000), on the water's normal, x
  the same exposure and curve. One's own beams on a flat wet road reflect away from the eye (a wet road is dark in one's
  own lights); a car coming toward the camera, or the camera beyond a curve, gets their glints. The head lamps' glints
  of `~Wet Reflections` (`sun_wet`'s lamps) are left to it; the tail lamps' stay, their light as the beams' (a pair of
  10 cd tail lamps, ECE R7's rear position lamps give 4 to 17 cd, under the same exposure: `lights_tail_glint`, 0.06 of
  the glints' scale at night against 0.5 before, which made a red pool of a tail lamp seen at its real place).
- **The port's lamps** (`lights_lamps`, read by `~Wet Reflections` and `~Headlights In Rain`): with the choice, each
  car's pair of head lamps (above; their beam along the car's forward, dipped to the hot spot; the cosine of the
  stencil's half width) and its pair of tail lamps (the faces of the brake lamps' meshes `BLGLO_DS` / `BLGLO_PS` by the
  same rule: 637 GENs with both sides, 1 mirrored from one side; else each head lamp mirrored through the body's centre,
  9 GENs), each lamp at its place with half of the pair's light (an entry of the lamps' list holds the pair: `pos`,
  `pos2`, `share`, so that the programs' eight entries still hold four cars' heads and tails): the tail lamps' glints on
  the wet ground each with half the colour, the streaks of the rain and the splashes lit from each lamp with the reach x
  the square root of a half (their light goes as the reach squared); without it, as before (the projector's own place,
  26 m ahead and plunging for most mods, one lamp an entry). In the rain each tail lamp lights the streaks within 1.5 m
  (a pair's 2.1 m: 2 x 10 cd against the head lamps' 2 x 20,000 at the rain program's reach of 55 m, 39 m a head lamp;
  14 m before the choice).
- **`~Beam In Air`** (PC; `lights_air_draw`, `air_view_rows`, `k_air`, the sky's program kind 6): over each picture of
  the main view, with the camera that picture was drawn with (the three views of `SubViews` each with its own since 27
  November 2026: until then the centre's camera was used across the whole screen), before its copies,
  the light the air scatters toward the eye from the two lamps (each side's, at its place) of each of the 8 cars nearest
  the eye whose beams the view drew, marched along each pixel's ray to the scene's depth (`gfx_screen_depth_copy`),
  inside each lamp's beam (the same profile V, across a soft cone of the stencil's half width about the car's forward),
  150 m at most, in 16 equiangular steps a lamp (the 1 / r^2 of a point light cancelled) jittered per pixel (the sky's
  block 48 rows since 26 November 2026: four a car, the lamps' two places, the forward, the up axis, and each car's
  colour, `~Beam Colour From The Mod`). The medium: the mist the weather adds to the track's own dry fog
  (`track_fog_mist`: the scene's fog as drawn, the AIW's intermediate and downpour planes and the sky's rain, as an
  extinction by Koschmieder's 3.912 / visibility, less the SCN's dry fog: the track's haze is its picture's depth, not a
  mist), its droplets by a two-term Henyey-Greenstein phase (90 % forward g = 0.8, 10 % backward g = -0.3, the usual fit
  of water droplets'), and the clear air's molecules (Rayleigh, 1.16e-5 per m); dimmed by the scene's whole fog on the
  way. Shown with the same exposure and curve (radiance x pi x k). In the rain the beams' cones, a veil in one's own
  beams and the "white wall" of a downpour. Drawn only when the weather adds a mist to the clear air (dry and clear, the
  air's own glow would show only about the lamps one faces: not worth the pass) and when a lamp seen 1 m away could add
  half a level of the picture (not by day). The rain's own glow of the head lamps (`~Headlights In Rain`'s mist) is then
  left to it; its streaks stay lit by the lamps.
- **The rain in the lamps' light** (30 November 2026, the user's report: "lower the lighting of the rain: we see the
  drops too much and the road not enough with the headlights on"; `lights.c` `lights_drop_light`, `lights_drop_text`
  (the programs' `lk_drop`), `lights_lamp_rows`; `sky.c` the rain's program; `splash.c` `splash_light`,
  `spr_mist_light`, the veil's program): the rain's streaks, the splashes, their veil and the spray's drops and mist
  took each head lamp's colour x 6 / (1 + d^2 / (0.06 x 39^2)), whatever the hour, above the cut-off as below it: 2.9 at
  10 m for each lamp of a pair, by day as by night, a curtain of lit streaks over the road ahead to 50 m. With
  `~Beam Light` each lamp now lights water as it lights the road: the same intensity (~Beam Light's peak; a tail lamp
  10 cd), the same vertical profile V (above the cut-off only the glare's 3 %, a tenth under the hot spot at 5 m) and
  half width, the same exposure k, through the same curve. A drop intercepts the light on twice its cross-section (large
  drops' extinction efficiency 2, half of it the diffraction peak) and sends it by its phase function p (the air's
  droplets', 0.9 HG(0.8) + 0.1 HG(-0.3)): it looks as bright as k E x 2 pi p(theta) on the scale of a white surface
  facing the lamp, about 0.16 of it seen from behind the lamps (one's own), many times more against the light (an
  oncoming car's); a mist's parcel and the splashes' veil once (their optical depth holds the extinction). A streak is a
  drop that crossed it during the picture: each of its points holds the drop for its diameter over the streak's length
  (pi / 4 of it over the drop's disc: Garg and Nayar, "Photorealistic rendering of rain streaks", ACM SIGGRAPH 2006),
  0.008 standing in the rain, 0.0014 at 50 m/s; the streak's lit part goes through the fog's fraction at its cylinder
  and the curve, on its cover of the pixel. The splashes' and the spray's drops already keep their light over their
  streak (their area over the area drawn). By day nothing; at night the drops within ten metres or so of the lamps and
  below their cut-off, the farther rain over the road dark as the road's own light falls. The rain's own light (the
  scene's, the artistic opacity of its streaks), the mist in the beams (`~Beam In Air`) and the model without `~Beam
  Light` (the projector's place as a lamp) are as they were. Checked (pictures outside the
  repository, `captures/weather_look/`: the 360 Modena on Mills_Long's grid at 22:00 in the rain, its lamps on, `wseed=7`,
  the drops on the screen off; the picture with the streaks less the one without, high-passed (less its 9 x 9 median:
  the thin bright lines the streaks draw, apart from the runs' broad differences), over the windscreen): from the
  cockpit 0.58 % of the pixels lit by more than 10 levels of 255 before (0.12 % by more than 30, +23.9 on average), 0.30
  % after (0.01 %, +14.4); another run 0.71 % and 0.18 %; behind the car 0.24 % and 0.18 % (by more than 30: 0.02 % and
  none); by day in the rain at 13:00, the lines the lamps add 0.08 % before, 0.03 % after. The road's light under the
  beams is the same at night (k_night).

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Beam Light` | 0 | 20000 | each beam a light added to what it reaches: the receiver's colour x the lamps' illuminance (the value: each lamp's peak, cd) x the eye's exposure of the hour; 0 the game's projection |
| `~Beam In Air` | 0 | 1 | with `~Beam Light`, the beams seen in the air: the weather's mist and the air scatter the lamps' light toward the eye; 0 none |
| `~Beam Colour From The Mod` | 1 | 1 | with `~Beam Light`, each car's lamps the colour its mod gave its projector picture (the warm white tinted as the picture stands against the stock white one; a white picture keeps the warm white), read at the load; 0 the warm white for every car |

**The Vita**: 0 for `~Beam Light` and `~Beam In Air` (`~Beam Colour From The Mod` 1: read at the load, nothing
without the beams as light). The beam as a light is written for it too (the same shared text in its CG wrapper; the same
pass, triangles and maps as the game's projection, a few more operations a pixel); the air needs the sky's screen
programs, which the console has not. **Seen in Vita3K** (26 November 2026, the test word `opt=Beam_Light=20000`,
RallyWorld's EvoX at Brianza_JR at 22:00 with four AI cars, `~Max Beams` 4, the headlights on at 4 s, the emulator's
window captured; pictures and journals kept outside the repository, `captures/vita_batch/t2_*`): its CG programs compile
with the console's compiler (9 programs `headlight beam light`, one for each receiver's layout and alpha test, 100 to
500 ms each at the first load, then read from the cache), each car's two lamps at their places (`lamps:` lines: the
EvoX's at x = -0.69 and +0.72 m), the stencil's smooth copy (512 x 512 in RGBA8 with its mips: 1.3 MiB of the GPU's
memory a car model with a projector) and the warm white; the road and the guardrails lit from the lamps and falling off
with the distance as on the PC, where the game's projection brightens all it reaches flatly (`t2_beams_pair.png`, the
game's projection left). The player's own cabin takes the light of the cars behind through its body (no shadows in the
beams: "Headlight beams as light: what remains"). In the emulator, on the grid (the same scene, two blocks of 5 s, the
emulator's times, not the console's): the beams' pass on the processor 1.56 and 1.75 ms a frame with the light against
1.30 and 1.43 ms with the game's projection (the same receivers, about 5 to 6 beams a frame: the light's program binds
its lamps' rows for each receiver), the frame's draw 6.4 and 6.6 ms against 6.1 and 6.5, the GPU's time a picture 22.5
and 23.6 ms against 22.3 and 23.3. **To measure on the console** (roadmap, "The headlight beams as light on the
console"): `~Beam Light="20000"` in `rfvita_options.ini`, a race at night with the headlights on (RallyWorld's EvoX at
Brianza_JR, a few AI cars, `~Max Beams` 4), the same race without the line; in each, at the grid and in the race, the
`prof lights:` line (its pass a frame), `prof pace:` (the GPU's time a picture), the `prof:` line's draw and the
images a second of `perf:`; and whether the beams look as in Vita3K.

**Determinism.** Drawing only: it reads the cars' places, the weather and the hour, writes nothing, draws from no
sequence (the air's jitter is a hash of the pixel).

**Journal**: the `prof lights:` line gives the choices' values, the hour's exposure (`exposure ... per lux`, the
mean of the frames) and the beams in the air (`~Beam In Air`: the frames drawn, the lamps a frame, two a car since 26
November 2026, the processor's time). At each car model's load (`~Beam Light` above 0), three `lamps:` lines: its GEN,
its head and tail lamps (two sides, one side mirrored, the nose; the triangles they come from, the meshes on each side
and those carrying both lamps; each lamp's place, car space); its stencil's copy (the picture, its size, what the copy
takes away along the edge, rms and at the most); its colour (the colour taken and why, the picture's lit texels' mean
and its distance from the grey in u'v', the glows' for comparison).

**Cost** (PC, Release, RTX 4090, 2,560 x 1,440, 8 samples; Brianza_JR at 22:00, 5 AI cars, 5 to 7 beams a frame;
the GPU's time a frame of `prof vk:`, the beams' pass on the processor of `prof lights:`, three blocks of 5 s): dry,
the game's projection 2.59 to 3.02 ms of GPU, the beams as light 2.55 to 2.82 (the same draws, triangles and maps; a
few more operations a pixel: within the noise), the pass 0.19 to 0.31 ms either way; in a monsoon with the chase
camera, the game's 2.53 to 2.73 ms, the light without the air 2.58 to 2.93, with it 2.71 to 2.97 (the air about 0.1
ms at this size, 0.034 to 0.039 ms a frame of processor for its rows and the depth's copy). Dry and clear the air is
not drawn (above). The Vita: nothing (both 0).

**Cost of each lamp's place, the smooth stencil and the mod's colour** (26 November 2026; PC, Release, RTX 4090, 2,560 x
1,440; Brianza_JR at 22:00, the Panoz GT2 and 11 AI cars on the grid then leaving, 11 to 12 beams a frame, the chase
camera, `before` `main`, `after` this work, runs of 75 s, blocks of 5 s): the beams' pass on the processor is the same,
block for block (1.18 and 1.16 ms a frame at the start with 12 beams, 0.59 and 0.56 a little later, 0.17 and 0.16 once
the field has gone, dry; the same in a monsoon: the same draws and lists), the air's rows 0.03 to 0.04 ms a frame either
way. The GPU's time a frame (`prof vk:`) from the blocks above 100 frames a second only (the driver held many of the
test windows to about 34, a window in the background with its clocks down, which makes their times meaningless): dry,
2.32 to 3.45 ms (median 2.57, 5 blocks) before and 2.40 to 3.45 (median 2.52, 9 blocks) after, within the noise (a
second reading of the stencil and the second lamp's few operations a pixel); in a monsoon with the air drawn, 3.53 to
3.65 ms in a whole run's steady blocks before (8 lamps in the air) and 3.67 to 3.85 after (16 lamps): about 0.17 ms more
(median 3.63 to 3.81), the air's second march a car. At the load: the stencil's copy and the colour's reading (the
picture decoded, a filter of 7 taps across and down; not timed apart), the copy 1.3 MiB of the GPU's memory a car model
with a projector (512 x 512 in RGBA8 with its mips). The Vita: nothing (`~Beam Light` 0).

**Checks** (pictures kept outside the repository, `captures/beams/`, the program's own capture of its window, 1,280 x 720, 8 samples,
Brianza_JR, RallyWorld 4's series with its EvoX unless named, 5 AI cars, `wseed=7`, the headlights switched on at 4 s;
each `_a_before` the game's projection (`~Beam Light` 0 in the run's copy of the profile), `_b_after` the choices'
defaults, `_pair` both, before above):
- `01_evox_night_cockpit` (22:00, on the grid behind the field's lamps, then the field leaving), `02_evox_night_chase`
  (the chase camera): the road lit near the car and falling off to the stencil's end, the guardrail and the walls facing
  the lamps lit more than the road beside them, the cars ahead lit in their own colours, nothing behind the car (the game
  lights the ground about the car's tail with its picture's clamped edge); the game's flat brightening over everything
  the screens of six beams reach is gone;
- `03_hammer_night_cockpit`, `04_hammer_night_chase`: ISI's Hammer (the SR Grand Prix series), its 17 m projector;
- `05_f1_2000_night_cockpit`: F1 2000's cars have no `HEADLIGHT` projector (nor the rTrainer, the NSC or the Formula
  BMW): no beam in the game, none with the choice; the picture is the same;
- `06_evox_wet_night_cockpit`, `07_evox_wet_night_trackside` (`weather=9`: a wet track, no rain): the wet road darker
  in the beams, the tail lamps' red glints on it from the trackside camera behind the field;
- `08_evox_rain_night_cockpit`, `09_evox_rain_night_chase` (`weather=2`), `10_evox_monsoon_night_chase`,
  `11_evox_monsoon_night_trackside` (`weather=3`): the beams' veil in the rain, the cones over the road ahead, the
  streaks lit near the lamps, the puddles dark in one's own lights;
- `12_evox_day_cockpit`, `13_evox_day_chase` (14:00, the player's headlights on): the same picture before and after;
- `14_evox_rain_night_coreasmod`: Brianza drawn through the mods' path (`coreasmod`): its receivers lit the same.

Measures and other checks:
- Harness: `wall` line `final x -222.82 (wall -252.9)` (float) and `-222.40 (wall -252.6)` (the PC's doubles), 32
  outputs identical to `refs_base` and to `refs_pc`. PC smoke (`rfm=OWChallenge06.rfm`): 0 and 2 workers identical byte
  for byte, and identical to `log_ref_current.txt`.
- The Vulkan validation layer (`--Validation 1`, the Release build; 22:00 in the rain, the chase camera, 5 to 6 beams a
  frame, the air drawn): 0 errors, 0 warnings. With `coreasmod`: every program made (the beam's light among them, none
  refused), and the same 3 errors with `~Beam Light` at 0 and at 20000 (a core shader's SPIR-V and a varying its
  vertex shader does not write, through the mods' path: not the beams').
- `tools/check_build.py`: 91 common sources compiled, none failed. The VPK builds without a warning.

**The air with three views** (27 November 2026; `lights.c` `lights_view_pass`, `air_view_rows`, `lights_air_draw`;
`race_draw.c` `race_draw_execute`): with `SubViews` 2 the main view is three pictures, each drawn with its own camera (the
centre's turned by plus and minus its horizontal field), but the air kept the last pass's camera, the centre's, and
drew it once over the whole screen: the lamps' glow of the side views stood where the centre's camera put them, and the
centre's own was stretched three times across. Now each picture's pass keeps its cars, its eye, its view and its
projection (the frame's last three), and the air is drawn over each picture's rectangle with its own rows, from the one
depth's copy of the screen. One picture: as before. Checked (pictures outside the repository, `captures/lamps/`): a
window of 2,400 x 600 with `SubViews` 2 and `WidescreenUI` 0, RallyWorld's EvoX at Brianza_JR at 22:00 in a monsoon,
7 AI cars, a fixed place behind the car (`viewat=`); the air alone (the picture less the same one with `~Beam In Air`
0, x 4): before, a glow spread over the three pictures; after, the glow about each car's lamps in the picture that
shows them, none in a side picture without lamps. Cost: one depth's copy as before, three quads of a third of the
screen each, the rows made three times (on the processor, a few microseconds).

**Checks of the lamps' places, the smooth stencil and the mod's colour** (26 November 2026; pictures kept outside the
repository, `captures/beams_lamps/`, the program's own capture of its window, 1,280 x 720, Brianza_JR at 22:00, 5 AI
cars, `wseed=7`, the headlights switched on at 4 s, the picture at 9 s; `_a_before` `main` before this work, `_b_after`
the choices' defaults, `_c_after_colour0` with `~Beam Colour From The Mod` 0, `_pair` before above after; most views
from a fixed place in the car's space, `viewat=`, with the chase camera's display of the car):
- the Panoz Esperante GT2 (`ALMS_15.veh`): `01_panoz_ground` (behind and above), `02_panoz_nose` (straight down ahead of
  the nose), `03_panoz_wall` (in its garage, the pit wall across the lane lit), `04_panoz_rainfront` (a monsoon, from
  ahead: the wet road's glints and the mist's glow under each lamp, where before one column rose from the middle of the
  nose), `05_panoz_rainnose` (a monsoon, from the side of the nose: the glow leaves the lamp), `06_panoz_wetfront` (a wet
  track), `07_panoz_rear` (from behind, wet), `08_panoz_cockpit`, `09_panoz_edge` and `09_panoz_edge_closeup` (the
  beam's far edge, x 3: the staircase before, a smooth edge after); the beam pale yellow after (its `HEADLIGHT3.DDS`),
  `01_panoz_ground_0_c_after_colour0` the same with the warm white;
- RallyWorld's EvoX (`LONGHEADLIGHT1.DDS`, a white picture): `10_evox_ground`, `11_evox_rainfront` (two lamps' glints and
  glows where one was), `12_evox_rear`, `13_evox_edge` and its close-up;
- the AE86 Levin (AE86 N2): `14_ae86_ground`, `15_ae86_rainfront`, `16_ae86_edge` and its close-up;
- ISI's Hammer (the SR Grand Prix series, `HEADLIGHT1.DDS`, white): `17_hammer_ground` with `_c_after_colour0`, the
  same picture to the byte (a white picture keeps the warm white), `18_hammer_rainfront`;
- the survey of the installed cars (`feeltest`, every accepted VEH of the 9 series loaded, the `lamps:` lines):
  `survey_lamps_colours.txt`, its figures above (the lamps, the pictures, the 21 tinted GENs and their colours, the
  glows).

**What remains** (also in the roadmap, "Headlight beams as light: what remains"):
- No shadow in the beams: a car between the lamps and what they light does not shade it (nor in the game's
  projection); a car behind lights the inside of the car ahead through its body, in the cockpit view too.
- The dry gloss (since 27 November 2026, above) reads the vertex's normal, not a bump map, and a mod's shader by the
  family its name gives (the port's reading of the game's shaders), not its own specular formula; a car's inside takes
  none (no shadows in the beams).
- The same intensity for every car (no xenon, LED or main beams of their own, the mod's stencil setting the reach); the
  colour is the mod's picture's (`~Beam Colour From The Mod`), not the lamps' type.
- The 47 GENs without the pair of head lamp meshes (RallyWorld's rallycross cars among them): both lamps at the nose's
  centre, as before (the game shows no lamp on them).
- The Vita: 0 until the console has measured it (above: seen in Vita3K; the roadmap's "The headlight beams as light on
  the console").

## Lit instruments with the headlights (port choice)

24 November 2026. **This is not a feature of the game**: the user's wish ("the dials in the cockpit view lit when the
headlights are switched on, and the screens when there are some, instead of an all-black cabin"); the user confirmed
that the real game does not do it. A named choice, `~Lit Instruments`; at 0 the game's.

**What the game draws** (see "Analogue cockpit", "Composition of the cockpit faces…", "Dynamic reflections, wheels and
suspensions, animations and instruments per car…"; `spec_aiguilles.md`, `spec_lcd_tableau.md`, `spec_shaders.md`
§13.3):
- The instruments are maps of the cockpit's materials. A gauge's face (the texture its cockpit info's
  `<Prefix>Background` names, or the game's default and fallbacks) and a readout's or the LCD's face (the material its
  `<Name>Background` names) are render targets the game draws into at each frame: the file's picture, then the needles or
  the glyphs. The `cockpit displays:` line of the journal lists them for each car.
- They are lit as any material, by the scene's block of light: ambient = min(1, the scene's ambient × the material's
  ambient × I + its emissive), the sun's diffuse and specular over it (`shader_light_block`). Nothing else lights them: no
  light of the instruments, nothing tied to the headlights (`spec_phares.md` §5: the headlights change only the lamps'
  pictures and the beam). At night the scene's ambient is small (the GDB's night; with `~Sky Scene Light` the sky's), so
  a face is as bright as its material's emissive: ISI's faces and readouts have 1 (Howston, Hammer, the rTrainer's LCD;
  the NSC's dials 0.78), F1 2000's readouts 0 (BAR) to 0.5 in red (Arrows), most of RallyWorld's dials, clusters and
  screens 0: black at night.
- The LEDs the cockpit drives show their picture (image 01) and the port draws them unlit when on, as the mirror: no
  change.

**What the port does with the choice** (`spin_meshes.c` `lit_class`, `spin_car.c` `spin_draw_car`; `shaders.c` `backlight_of`,
`shader_light_block`; `cockpit_displays.c` `cockpit_is_face`, `cockpit_names`; `sky.c` `sky_sun_at_camera`):
- **When**: while the car's headlights are on: its byte, the player's `Headlights` command or the steward's switching on
  (a car without the headlights' instances at night, or while the game drives it: `spec_phares.md` §4), an AI car's by
  the game's rule, in a replay the recording's. Each car its own: the player's cockpit is the request; a watched AI car's
  cockpit and a car's instruments seen through its windows follow the same rule.
- **Which parts** (one rule for every car and mod, from what the port knows of the instruments):
  - by the cockpit info: the faces the port draws into (the gauges with their needles, the readouts, the LCD), and the
    materials the cockpit info names though the game does not draw into them (a dial left as its file's picture);
  - by the model: a material whose name or base map's name holds LCD, SCREEN, DISP, MFD, MOTEC, GPS, NAVI, DIGI, GAUGE,
    DIAL, SPEEDO or TACH (a screen, a dial, a gauge cluster, a needle of its own mesh), never with WIND, GLASS, DIRT,
    LENS, VISOR, BANNER, SURROUND, RING, BEZEL, REFL, _REF, LIGHT, ATTACH or NAVIGAT (glass, reflection layers, what
    frames a face, lamps, and words that only hold one of the others), never an LED (a map with images: its state is its
    picture; a name starting with LED, or ending with two digits: a slot of a row, as the game's RPM LEDs) nor a glow
    (ONE as the destination's factor). No file says what a screen is: the words come from the installed cars' materials;
    they find 497 material names, 1,503 materials in 549 archives, 654 of them without an emissive (black at night in
    the game). A map the model marks a render target is not taken by itself: installed models mark a glove box, pedals or
    a whole cabin's map so, and the game draws only into the faces the cockpit info names;
  - switches: a name holding BUTTON, SWITCH or BTN (20 names in 17 archives), with 0.3 of the light;
  - the rest of the cabin: untouched.
- **How**: the face keeps the scene's light, with the backlight as its least: its ambient term is the larger of the
  game's and B × c (`SHADE_BACKLIT`, the materials' block of light: the same programs, the mods' shaders' c12 and pixel
  c0 too). c is the hue of the material's own emissive when it has one (an author's red readout stays red), else white:
  a face's picture holds its own colours (the markings, a red zone, an LCD's green or amber), as a real cluster's lamps
  light the printed film in front of them, and a tinted lamp would colour them all. B = v × w: v the choice's value; w
  how dark the scene is by the game's own measure of the dark, the sun's brightness b = |sun colour| (0..√3,
  `spec_meteo.md` §2.3): w = 0 from b = 0.94 up (the game's AI switches its headlights on under it, `spec_phares.md`
  §2), 1 from 0.5 down (the game's steward asks for the headlights under it, §4), in proportion between. b is that of
  the colour the view's materials are lit with, times the share of the sun the clouds let through at the camera when the
  colour does not hold it (`~Sky Scene Light` with `~Cloud Shadows`): a dark storm lights the instruments as the night
  does. By day w = 0: nothing changes; a cloud passing over the sun may raise w, but the face, already lit by the day's
  ambient over 0.6, does not change.
- **The value**: 0.6 on both machines. A face's white marking shows at 0.6 of its picture (153 of 255) at night, a black
  dial stays black, the cabin about it keeps the night's ambient: readable, not glaring; a face whose material already
  gives it more keeps its own light (ISI's: no change). 1 makes the faces as bright as ISI's.
- **Journal**: `lit instruments (~Lit Instruments v): by the cockpit info …; by the model …; switches …` at each race
  model's load (the player's, then `of body N` for each opponent model), and `lit instruments: backlight b (headlights
  h)` when the player's car's backlight comes on, goes off or moves by a tenth.

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Lit Instruments` | 0.6 | 0.6 | the light of the instruments at night while the headlights are on, a share of their picture (0..1); 0 the game's |

**Determinism.** Drawing only: it reads the headlights' byte, the view's light and the sky's share of the sun, writes
nothing, draws from no sequence. Harness: `wall` line `final x -222.82 (wall -252.9)` (float) and `-222.40 (wall
-252.6)` (the PC's doubles), 32 outputs identical to `refs_base` and to `refs_pc`. PC smoke (`rfm=OWChallenge06.rfm`):
0 and 2 workers identical byte for byte, and identical to `log_ref_current.txt` (by day, the backlight 0).

**Cost.** The GPU: nothing (the same programs, draws and passes; only the lit faces' ambient values differ). The
processor: per view one root and the choice's key; per part drawn one test; a lit face's material bound again when the
part before it was the same material without the backlight. Measured (PC, Release, 1,280 × 720, Brianza_JR at 22:00,
RallyWorld's EvoX, its seven lit parts, the headlights on, the cockpit view): the cars' drawing 0.05 ms a frame with the choice and without (the materials' binds 0.01 ms; 97.2 materials bound a frame against 97.0), the Vulkan recording 0.45 ms both, the GPU 0.88 ms a frame against 1.01 (a spike of 30 ms in the latter: the same within the noise), 936 draws a frame against 934. The Vita: the same, on (0.6): no
program, map or pass is added; to read on the console with `prof car:`.

**Seen in Vita3K** (26 November 2026; the test word `opt=Lit_Instruments=0` for the game's; RallyWorld's EvoX and Touareg
at Brianza_JR at 22:00, four AI cars, the headlights on at 4 s, the cockpit, the emulator's window captured; pictures
and journals kept outside the repository, `captures/vita_batch/t3_*`): the EvoX's dials, their needles and its screen
lit (`t3_evox_lit_dials.png`: `TACHO`, `SPEEDO`, `MITSU_BOOST`, `MITSUBISHI_EVOX_GAUGES`, `MITSUBISHI_EVOX_LCD`), the
Touareg's digital dash and its navigation screen lit (`t3_treg_lit_pair.png`), black with the choice at 0. The `prof
car:` line in the emulator follows the cars in view, which the field's draw and its start change from a run to the next:
in the first two blocks at the grid, 310.6 and 299.6 materials bound a frame, binds 0.69 and 0.66 ms, draw calls 0.75
and 0.72 ms with the choice, 259.5 and 243.4, 0.61 and 0.56 ms, 0.59 and 0.56 ms without, other cars in view: nothing
that the choice adds can be told apart at the emulator's precision. Once, the Touareg's picture
with the choice on came out as triangles stretched across the screen; three runs after it (on, on, off) were right:
the emulator's own vertex ring ("Triangle explosion in Vita3K: the emulator's vertex ring"; 26 to 27 MiB of vertex
streams a frame in these runs, on and off alike). **To measure on the console** (roadmap, "The lit instruments on the
console"): a night race with the headlights on in RallyWorld's EvoX or Touareg, the `prof car:` line (materials bound,
binds, draw calls) and `prof pace:` with the choice and with `~Lit Instruments="0"` in `rfvita_options.ini`, at the
grid; the dials lit, readable, not glaring.

**Checks** (pictures kept outside the repository, `captures/cocklight/`, the window of the PC's build captured by its handle, 1,280 × 720,
Brianza_JR at 22:00 without opponents; each `_a_off` / `_b_on` pair the same run before and after the headlights, `_pair`
both, `_pair_cockpit` the cabin):
- `01_rallyworld_evox_night`: RallyWorld's EvoX (`MITSU_TACHO.TGA`, `MITSU_SPEEDO.TGA`, `mitsu_evox_boost.tga`, two
  readouts, its cluster `MITSUBISHI_EVOX_GAUGES` and its screen `MITSUBISHI_EVOX_LCD`, all without emissive): black, then
  the dials with their needles, the readouts and the screen lit, the cabin about them as dark as before;
- `02_rallyworld_touareg_screen_night`: RallyWorld's Touareg (`TREG_NAVI`, its navigation screen, its digital dash
  `TREG_SPEED1` / `TREG_SPEED2` and three readouts): lit;
- `03_f1_2000_bar_night`: F1 2000's BAR (readouts `TYR_GEARS`, `TYR_SPEED` without emissive): the gear and the speed in
  the font's red; the car has no headlights' instances: the steward shows them at night by itself (`spec_phares.md` §4);
- `04_hammer_night`, `05_nsc_night`, `06_rtrainer_night`: ISI's faces and LCD already lit by their materials (1, 0.78):
  no change, the beam only (the NSC and the rTrainer have no beam);
- `07_rallyworld_evox_day`: 14:00, the headlights on: the picture unchanged (`backlight 0.00`);
- `08_rallyworld_evox_storm_day`: 14:00 in a monsoon (`weather=3`, `~Sky Scene Light`): the backlight whole (`0.60`), the
  dials lit;
- choice at 0 (`rfvita_options.ini` of the run's copy of the profile): `backlight 0.00`, the game's picture;
- the Debug build's validation layer: 0 errors, 0 warnings (the EvoX at 22:00, the headlights on at 6 s, 2,400 frames).

**What remains.**
- The words are the port's: an instrument named otherwise stays dark (`KMH`, `HIZ`, `DEVIR`, `VELO`, a brand's name;
  the AE86's dials, painted in its dashboard's map, cannot be told from it), and a part named like one is lit (a gauge
  cluster's plastic about the dials, `MITSUBISHI_EVOX_GAUGES`).
- Without `~Sky Scene Light` (the Vita) a storm by day does not light them: the game's sun of the hour only.
- A material without a program (the fixed pipeline's fallback) keeps the scene's light only.
- The Vita: not looked at in Vita3K nor on the console (the same programs; nothing added to draw).

## Lit cockpit pictures with the headlights (port choice)

14 December 2026. **This is not a feature of the game**: the user's wish ("use the same method already working in the
original rFactor"), for a mod whose screens have a lit picture (a mod's converted cars: their `MOTECNL` beside
`MOTECL`). A named choice, `~Lit Cockpit Pictures`; at 0 the game's.

**What the game does** (`spec_phares.md` §1.1, §5.1 to §5.3; `spec_aiguilles.md` §5; `spec_retros_cockpit.md`
§3.2):
- The headlights change the image of two meshes only: the first mesh named `HLGLO_DS` in the first instance named
  `HLIGHTDS` of the whole car, the same for `HLGLO_PS` (the mesh's name is its `MeshFile`'s). A material whose base
  texture has several images (`<base>00`, `<base>01`) shows image 1 while the headlights are shown, image 0 otherwise.
- From the cockpit (display mode 1) the game hides the car's root with all it holds, then shows again, each alone (not
  its children): the front wing, the rear wing and rear tyres (by option), the front wheels, spindles and suspension
  (`FrontWheelsInCockpit`), `ARMS`, `WHEEL`, `COCKPIT`, the damage variant. A lamp's instance stays hidden there, and so
  does any instance inside `COCKPIT`: no mesh of a mod's can be a glow seen from the seat.
- The only instances a mod's files can switch in the cockpit are the damage variant's (`DeactivateInstance` /
  `ActivateInstance`, the root's children), shown while the car is damaged: a wing, a wheel or a debris part gone.
- The cockpit's own pictures with images are its LEDs (the cockpit info's `RPMLED` row, `LEDLF`... on `COCKPIT` and
  `WHEEL`), driven by the engine, the pit request and the flags; nothing follows the headlights.

So the game cannot show a lit screen from the seat with the headlights: the port's choice gives the glows' rule, and
nothing else, to the pictures made as theirs where the driver sees them.

**What the port does with the choice** (`spin_meshes.c` `head_image_part`, `part_files`, `part_clock`; `spin_car.c`
`part_image`, `headlights_shown`):
- **Which parts**: a part of the instance `COCKPIT` or `WHEEL` (the instances the game's LEDs are on; not their
  children) whose material's base stage has several images and the animation mode 0 (none), and that is none of the
  instruments the cockpit drives: an LED, a gauge's face, a readout's or the LCD's face, the mirror. As the LEDs, only
  where the instruments are bound: the player's car, an opponent's with Load Opponent Cockpits.
- **Why the mode 0**: the glows' own stages carry the modes 5 and 6 (`spec_circuits.md` §11.0: no step, the lights the
  code sets), and so do the cabins' LEDs and shift lights that the cockpit info does not name, which the game leaves at
  image 0. Taken with the modes 5 and 6, the rule lit them all at night: 1 628 materials in 456 car GENs of the mods
  installed on the test machine and of rFactor's own cars (14 December 2026, every cockpit and steering wheel mesh read:
  rFactor's cars 588, rFactor SSTR 369, RallyWorld 202, a GT mod as then installed 219, OrF_Historic 160,
  WEC2425 80, GTPC 8, Sports Car Challenge 2). The mode 0, no animation at all, is the one mark of the format no
  installed cabin's picture carries: 0 materials, against 27 in 25 GENs of the converted cars' screens (each
  screen's lit copy laid over it, written so for this choice: MODS.md). Not counted: the 4 903 models of 31 727 that
  cannot be read (encrypted).
- **Which image**: the glows' rule, the car's own counter: image 1 while its headlights are shown (the player's
  switch, the steward's, an AI car's rule, a replay's byte), image 0 otherwise; a picture of one image shows it always
  (an image past the playback order changes nothing, `spec_phares.md` §5.1).
- **Not changed**: every other part, the lamps' meshes, the materials' light (a picture keeps its material's own
  emissive; `~Lit Instruments` leaves a part with images alone, as an LED).
- **The mods**: a car without such a picture is drawn as before.
- **For a mod author**: [MODS.md](../MODS.md), "A cockpit picture lit with the headlights (for modders)".
- **Journal**: `lit cockpit pictures (~Lit Cockpit Pictures): <materials>` (or `none`) after the `lit instruments` line,
  at each race model's load (`of body N` for an opponent's).

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Lit Cockpit Pictures` | 1 | 1 | a cockpit or steering wheel picture of several images (mode 0) shows image 1 while the headlights are on; 0 the game's (image 0 always) |

## Full cockpit displays (port choice)

14 December 2026. **This is not a feature of the game**: the author's wish for the screens of cars made for another game
(the converted cars: a MoTeC of 70 bars along the revs, its fuel, the session's word), which the game's instruments
cannot all show. A named choice, `~Full Cockpit Displays`; at 0 the game's.

**What the game has** (`spec_aiguilles.md` §4, §5; `spec_lcd_tableau.md` §1): 32 RPM LEDs (the cockpit info's `RPMLED`
row, lit by the revs over the rev limit's span), the status LEDs, the readouts of the gear, the speed, the place and the
laps, and the LCD's pages. No fuel readout (the fuel is a needle, `FuelLevel`, and a line of the LCD's page 3), no word
of the session, no lamp past the 32nd. A screen with more lamps can only share the 32 (several bars on one LED), and its
fuel and words have no place.

**What the port does with the choice** (`cockpit_full.c`; `cockpit.c` `cockpit_parse`, `bind_local`, `cockpit_frame`;
`cockpit_displays.c` `fuel_items`, `readout_items`, `cockpit_lap_time`, `cockpit_update`; `race_draw.c`
`instruments`), from keys of the cockpit info that the game does not read:
- **Rows of lamps**: `RPMBar=<prefix>`, `RPMBarCount=n`, `RPMBarRange=(low, high)`, and the same three with `RPMLight`.
  Lamp k is the material `<prefix>NN` (two digits: a row holds 100 names); it shows its image 1 from
  `low + k (high - low) / n` revs while the electrics are on, its image 0 otherwise. While a cockpit names a row or the
  limit light, the game's 32 RPM LEDs stay at their image 0: the screen's own lamps show the revs.
- **The limit light**: `RPMLimitLight=<material>` shows its image 1 while the game's last RPM LED would be lit (the
  rule of `spec_aiguilles.md` §5.2, the chaser included), image 0 otherwise.
- **Words**: `DisplayWords=<prefix>`: the headings `<prefix>FUEL`, `<prefix>SPEED`, `<prefix>LAPTIME` and
  `<prefix>GEAR` show their image 1 always (written on such a screen at all times); `<prefix>PRACTICE` (a practice or
  a test day), `<prefix>QUALIFY`, `<prefix>WARMUP` and `<prefix>RACE` during that session while the electrics are on.
- **The fuel readout**: `FuelFont`, `FuelBackground`, `FuelScale`, `FuelAlphaColor` as the game's `Gears` readout
  (`spec_lcd_tableau.md` §1.1), and `FuelAlign=LEFT`, `CENTER` or `RIGHT`: the text at the left of the readout's
  picture, its middle or its right edge (in the picture's pixels, as the standings' mode places its texts). The text is
  the fuel as the port's HUD writes it (`hud_fuel_amount`: whole litres, gallons to a tenth with the imperial units),
  of the player's car only, with the electrics on (the game gives an AI car's fuel gauge a fixed 0.5, `spec_aiguilles`:
  it knows no AI car's fuel there), not in a replay (no fuel recorded). Its background needs no render target: the game,
  which does not read the key, would show a target it never draws in.
- **Second readings** (14 December 2026), for a car whose two screens (the wheel's and the dashboard's) both show the
  gear, the speed or the lap time, which the game's single readouts can show on one of them only: `Gears2`, `Speed2`
  and `LapTime2`, each with the four keys of the game's `Gears` readout (`Font`, `Background`, `Scale`, `AlphaColor`).
  `Gears2` and `Speed2` write the very texts of the game's `Gears` and `Speed` readouts (`cockpit_displays.c`
  `readout_items`: the gear's glyph, "R" or "N", the speed on three digits in the units of `Speed Units`), while the
  electrics are on; `LapTime2` the time of the LCD's first line on page 0 (`CURRENT:`, `hud.c` `text_standard`: the
  lap just done for 15 s after the line, else the running timed lap), whatever page the LCD shows, for the player's
  car or a watched AI car, powered, as the LCD shows its page 0, not in a replay; all at the readout's pen origin as
  the gear's. Their backgrounds, as the fuel's, need no render target.
- **Choice off**: the lamps', limit light's and words' keys are still read, so that their materials stay the cockpit's
  (never a picture the headlights light, `~Lit Cockpit Pictures`), and show their image 0; the readouts' keys (the
  fuel's and the second readings') are not read.
  The game's 32 LEDs work as the game's.
- **In the game itself** none of these keys is read: a mod made for both keeps every such material's image 0 a picture
  of nothing (alpha 0, the stage marked for the alpha test of reference 1) and the port's readouts' backgrounds
  pictures of nothing; the game then shows the screen with its 32 LEDs as before. The game takes a line of its cockpit
  info by its whole key (`sub_60B1B0`: the text before `=`, compared whole without case to each of its names), so no
  key of the port's is read there.
- **Not established** (the other game's executable is not read): the words' places of the session have no font
  parameters in its files (the converter writes them in the large font from their left); the screens' `Modes` (111
  cars) are not shown, what is written there is not known; 19 cars of the source write `Display1RPMBarRange` for
  `Display1RPMBarsRange`: how the other game reads it is not known, the converter leaves those bars unlit and says so.
- **For a mod author**: [MODS.md](../MODS.md), "A full screen in the cockpit (for modders)".
- **Journal**: the cockpit's report (`cockpit displays: ...` at each race model's load) names the fuel readout when it
  is bound and ends with `full displays (~Full Cockpit Displays on|off): RPMBar <prefix> count n from low to high rpm;
  ... lamp materials, limit light ..., words ...` when the cockpit has any.

| Line | Vita | PC | Effect |
|---|---|---|---|
| `~Full Cockpit Displays` | 1 | 1 | a cockpit info's rows of lamps, limit light, words and fuel readout drawn (the game's 32 RPM LEDs then held off); 0 the game's (those materials at image 0, no fuel readout) |
