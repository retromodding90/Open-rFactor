# The game's routines and data the port follows

The port's code names no address of the game's programs: its comments say in words what the game does and why. This
map keeps the traceability those addresses gave. For each system (a source file, or a `.c` file and its `.h`), each
function, structure field, constant or file of the port is listed with the routines (`sub_XXXXXX`), data (`dword_`,
`byte_`, `flt_`...) and addresses of `rFactor.exe` it follows (of `rFactor Dedicated.exe` where the note says so), and
the words of the comment that cited them. An empty Port cell continues the row above.

The addresses are landmarks for a reader of the executable (`docs/CONTRIBUTING.md`, "Clean room (non-negotiable)");
the behaviour itself is written in the specifications (`docs/specs/spec_*.md`) and the manuals.
`tools/code_quality.py` checks that every name of the Port column still exists in its section's files (figure
`exe_map_names`): a name renamed or removed in the code is renamed or removed here too, and a new landmark goes here,
never into the code.

## `game/ai.c`, `game/ai.h`, `game/ai_internal.h`

| Port | Game | Note |
|---|---|---|
| `PerfT.a` | `sub_598D90` | … table B (`sub_598D90`) |
| `Bot.stall_g` | `sub_430000` | The game's stall waypoint (0x56EC, set by `sub_430000` at each session) |
|  | `sub_41B2B0` | … the stall stub of the car's pit (the one-point branch GAME_SLOTS + pitlanes + pit, `sub_41B2B0`) |
|  | `sub_41AEE0` | … + pit, `sub_41B2B0`), else the waypoint nearest the stall (`sub_41AEE0`) |
| `Bot.stall_d` | `sub_429D50` | The stall's distance the approach keeps (0x597C, `sub_429D50`) |
|  | `sub_4304B0`, `sub_42B5B0` | … 0 after a placement and at the stop (`sub_4304B0`, `sub_42B5B0`, the stop) |
| `Bot.pit_mark` | `sub_47FA60`, `sub_560290`, `sub_560490` | Marked "in the pits" (the pit object's +2032, `sub_47FA60` / `sub_560290` / `sub_560490` as landmarks) |
| `Bot.lane_entry` | `sub_482890`, `sub_4292C0`, `sub_560290` | … past the XPITIN line (`sub_482890`: event 4 to the controller, `sub_4292C0`, its state 9 and line speed Vp; `sub_560290`, its stop state 2 to 4) |
| `Bot.lane_out` | `sub_482890`, `sub_4292C0` | Past the pit exit's line (XPITOUT, the game's event 5 to the controller, `sub_482890` -> `sub_4292C0`) |
|  | `sub_55DA60` | … limit Vp off) and out of the lane's register (`sub_55DA60`) |
| `Bot.blip_t0` | `sub_430FC0` | … throttle's blips on the grid in the lights' phase (`sub_430FC0`) |
|  | `sub_4304B0` | … +0x594C), both 0 at every placement (`sub_4304B0`) |
| `Bot.relax4` | `sub_430000` | … - a from the AI's making for the session (`sub_430000`) |
|  | `sub_42C020` | … 4 once its state 8 ran on the track (`sub_42C020` writes 4 there each tick; nothing else writes it) |
| `Bot.ok_t` | `sub_4304B0` | … 0 at a placement (`sub_4304B0`) |
|  | `sub_42D560` | … session's double + 5 s at the AI's reset (`sub_42D560`) |
| `Bot.adv_next` | `sub_4316E0` | clock after which the advantage memory fades next (`sub_4316E0`'s 0x56F4; -1 at a placement) |
| `Bot.partner` | `sub_42D9D0`, `sub_42D260`, `sub_4304B0` | The partner under a pending caution (0x5ACC: the opponent record of the first car met ahead or alongside with my nose ahead while a caution with the order frozen is pending, `sub_42D9D0`; cleared by `sub_42D260` once no caution is pending and by every placement, `sub_4304B0`) |
| `Bot.green_go` | `sub_430FC0` | … until then it waits in its garage (state 0, `sub_430FC0`) |
| `Bot.a_mode` | `sub_42C020`, `sub_428A00` | … in formation and in the caution queue, else 500 (`sub_42C020`; read by the anti-contact rule, `sub_428A00`) |
| `Bot.ob_at` | `sub_429D50` | The obstacle mark (`sub_429D50`) |
| `Bot.free_lo` | `sub_42D260` | … the last tick, no car alongside on that side (`sub_42D260`) |
| `Bot.trig` | `sub_595580` | … clock less the part of the tick before it (by TRIGGER_* bit, `sub_595580`) |
| `Bot.ref` | `sub_595520` | … waypoint step and the steering measure the car by (`sub_595520`, spec_steer 3.8 bis) |
|  | `sub_427F30` | … world) for the tick's bounds (`sub_427F30`) |
| `Bot.step_w` | `sub_425CC0` | … waypoint the step started from when it passed one (`sub_425CC0`'s latitude) |
| `Bot.wfar_lo` | `sub_425CC0` | … edges over the aim window, from each line point (`sub_425CC0`) |
| `Bot.lat_e` | `sub_429D50` | … of the next tick reads of the lateral law (`sub_429D50`, spec_speed 7) |
| `Bot.svc_t0` | `sub_563220` | The service's pit jacks (`sub_563220` as a landmark) |
| `Bot.svc_kept` | `sub_42D560` | … its stall for the player's service it took over (pl_reset, `sub_42D560`: the game's state 2 there; ai_player_serving) |
| `Bot.svc_flow` | `sub_560670`, `sub_563220` | The fuel's flow of the service (`sub_560670`, `sub_563220`) |
| `Bot.driver_out` | `sub_5A0DA0` | … the driver has left the car (`sub_5A0DA0` as a landmark) |
| `Bot.ro_next` | `sub_422720`, `sub_430A90` | The neighbours (`sub_422720`, `sub_430A90`; manual, "AI: the neighbour slots, the overtaking candidate and the opportunity's cancellation") |
| `Bot.rho_hi` | `sub_422D90` | … half road free on each side of the car (`sub_422D90` at each step: +0x5840 high, +0x5844 low) |
| `Bot.walk_dl` | `sub_42D9D0` | The pack's restraint on the stored advantage reads both (`sub_42D9D0`) |
| `Bot.lt_lat` | `sub_424F90` | … ini (lateral and speed offsets by waypoint index, lt_n points, 0 none; `sub_424F90`) |
| `g_clock_s` | `dbl_9D5C80` | … g_clock_s, the game's double (`dbl_9D5C80`) |
|  | `sub_4325A0`, `sub_4304B0`, `sub_430FC0`, `sub_46C6F0`, `sub_563220`, `sub_560670` | … c's clock (the marks' poster `sub_4325A0`, the first mistake's schedule `sub_4304B0`, the lights' phase `sub_430FC0`, the scoring's crossing `sub_46C6F0`, the stall's jacks and fuel `sub_563220`, `sub_560670`) |
|  | `sub_425CC0` | … g_ai_clock, the controller's own float copy of it (+0x5838, the float of the double, set at each tick by `sub_425CC0`) |
| `CLK24` | `sub_486690`, `sub_48B200`, `sub_4863B0`, `sub_48A3B0`, `sub_488180`, `sub_4844A0` | … steward's functions of the formation and of the caution (`sub_486690`, `sub_48B200`, `sub_4863B0`, `sub_48A3B0`, `sub_488180`, the lights `sub_4844A0`: spec_multicorps 30) |
| `g_pl_x` | `sub_593310` | … which the full model's step writes at every step (`sub_593310`) |
| `g_pl_drive` | `sub_441F80`, `sub_4625A0`, `sub_425CC0` | … see every car that is out of its garage (`sub_441F80`: the vehicle's +0x5F08, `sub_4625A0` steps `sub_425CC0` for each of them, the human's included) |
|  | `sub_4245B0`, `sub_424630` | His point R (the one `sub_4245B0` and `sub_424630` compare with his garage's spot and his stall) |
| `g_pl_home` | `sub_4292C0`, `sub_480D90` | … a stop with the car's scoring status not 0 (`sub_4292C0` event 6 -> `sub_480D90`) |
| `g_pl_phase` | `sub_430FC0` | … car last saw while the AI held it waiting (state 0; `sub_430FC0`'s +0x5814) |
| `StallMate` | `dword_756A78`, `sub_4314E0` | … the game walks its whole list of cars (`dword_756A78` for Value, `sub_4314E0`) |
|  | `sub_42BFC0` | … stall), its fuel and its own laps per litre (`sub_42BFC0` reads the car's own estimate) |
|  | `sub_424630` | … stall's mark, where a car of the pit stops (its place, the 40 Hz object's position the game's readers take, within its own length of the mark; the game's own test of a car "at its stall", `sub_424630`, within sqrt 3 m, only hides such a car from the others) |
| `ai_pose_carry` | `sub_5A6500` | A car's pose carried dt seconds on (`sub_5A6500`, the game's frame update of every vehicle's graphics) |
| `pose_model` | `sub_5A1630`, `0x5A1E07` | AI draws its model pl_shift behind its object's frame (phys_player_shift: the full model's frame, as the game's object offset of the model, `sub_5A1630` at `0x5A1E07`) |
| `pose_shown` | `sub_5A6500` | The pose drawn (the game's frame update of every vehicle's graphics, `sub_5A6500`) |
| `ai_wheels` | `sub_5A6500`, `sub_588C70` | The safety car's wheels as an AI car's (the game's update of every vehicle's wheels chooses by the controller type, never by the slot: `sub_5A6500` -> `sub_588C70`; spec_safetycar 3.3.2) |
| `ai_rain_forced` | `sub_5960C0` | The rain light forced (`sub_5960C0`, spec_phares 3.4) |
|  | `sub_482890`, `sub_560290` | … the car between the pit entry and the exit (the game's stop states 2 to 4: from the XPITIN trigger, `sub_482890` -> `sub_560290`, to the exit; a car that left its garage has not crossed it) |
|  | `sub_560490` | … exit's line the car is out of the lane (`sub_560490`: its stop state 0) |
| `profile_lap` | `sub_46CA10` | The lap an AI car expects to drive (the port's reading for the simulated end of a session: the game's estimate, `sub_46CA10`, was not read) |
|  | `flt_74B658`, `sub_41F0F0` | The lap time of a car's vehicle profile (the time the game's +0xD8 gives the main loop, `flt_74B658` after `sub_41F0F0`) |
| `ai_power_weight` | `sub_59D750` | … game builds for him when he takes the track (`sub_59D750`) |
|  | `sub_5A71A0` | … the tables its vehicle was given at the load (`sub_5A71A0`) |
| `ai_sim_get` | `sub_470760`, `sub_428730`, `sub_422C30` | The game's simulation (`sub_470760`, `sub_428730`, `sub_422C30`) |
| `ai_sim_set` | `sub_46CC50` | … race the simulation's end finishes every car still running (`sub_46CC50`) |
| `ai_set_ballast` | `sub_526630` | /setmass on a field car (`sub_526630` on every machine) |
| `ai_caution_status` | `sub_4B60D0` | The HUD's yellow of a watched car reads it (`sub_4B60D0`) |
| `ai_net_driver` | `sub_47F770` | A remote car's driver at the wheel now (a multiplayer hot swap, spec_multijoueur 6.2: the vehicle's current driver, `sub_47F770`) |
| `AiSim.base` | `sub_428730` | … 05 x its vehicle profile's lap (`sub_428730`) |
| `AiSim.plan_lap` | `sub_422C30` | the lap of its current planned stop (`sub_422C30`) |
| `AiRace.phase` | `sub_464AE0` | the session's phase (the steward's, `sub_464AE0`) |
| `AiRace.form_type` | `dword_9D4B3C` | the race's start (`dword_9D4B3C`) |
| `AiRemote.cvel` | `sub_5BF780` | … velocities the drawing carries the pose by between ticks (the game's: the target's, `sub_5BF780`; ~MP Smooth Cars: the shown car's own) |
| `AiNetScore` | `sub_528670`, `sub_469E00` | … car's scoring as a driver swap hands it over (spec_multijoueur 6.2: the game's class 5 subtype 4, the car's scoring record, follows the swap's state, `sub_528670` -> `sub_469E00`) |
| `AiPlayerService` | `sub_47F710` | … with reset (the command, `sub_47F710`) |
|  | `sub_59F670` | … without (the type alone, `sub_59F670`: AI Controls Driver, the finish, the classification) |
|  | `sub_4292C0` | … the car's AI approach flag (0x57A0: set by the lane's entry line whoever drives, `sub_4292C0` event 4; cleared by its exit line and the placements) |
|  | `sub_42D560` | The reset (`sub_42D560`(-1)) |
| `AiPlayerStop` | `sub_4277C0` | … asked (the AI's request, `sub_4277C0`, up until the stall) |
| `ai_pose_shown` | `sub_5A6500` | The pose drawn (the game's frame update of the vehicles, `sub_5A6500`) |
| `ai_motion` | `sub_480530`, `sub_59C8E0` | A car's motion as a sample takes it (spec_replay 3.1, `sub_480530`): its state carried to the sample's clock (`sub_59C8E0`), its own velocity and angular velocity |
| `ai_timing` | `sub_595A30` | … the lap distance cut on the timing line (spec_classement 1.2, `sub_595A30` as a landmark) |
| `AiScore.hold` | `sub_4840F0` | … or 0 where the timing and AIW sectors differ (`sub_4840F0`) |
| `ai_driver_out` | `sub_5A0DA0`, `sub_5A6500` | … finished a race and has stood still 15 s (`sub_5A0DA0` and `sub_5A6500` as landmarks: the game then hides the car's driver) |
| `AiQueueView` | `sub_595A30` | … s the lap distance cut on the line (`sub_595A30`) |
|  | `sub_595920` | … `sub_595A30`), r the raw one (`sub_595920`) |

## `game/ai_drive.c`

| Port | Game | Note |
|---|---|---|
| `line_ask` | `sub_482890` | The pit exit's line crossed (the trigger XPITOUT of the scene: the game's message PITSTOP with the code -25, `sub_482890`, for the field's slots 0 to 103, the safety car never) |
|  | `sub_4292C0` | Event 5 to the controller (`sub_4292C0`) |
|  | `sub_560490` | Then the lane's exit for its pit object (`sub_560490`) |
|  | `sub_422EA0` | The new line's latitude at the aimed waypoint (`sub_422EA0`'s default, the last tick's aim) |
|  | `sub_423890` | … `sub_422EA0`'s default, the last tick's aim) less the car's (the step's, 0x5744; `sub_423890`) |
|  | `sub_423890` | … five slots' last measure, whatever the slot holds now (`sub_423890`) |
| `advance` | `sub_42C020` | Its state 9 meets the main line (`sub_42C020`) |
|  | `sub_42C020` | The game's state 9 meeting the main line (`sub_42C020`) |
|  | `sub_560490` | … check under the red light is the exit line's (pit_out_line, `sub_560490`) |
| `mark_pass` | `sub_595520` | The waypoint step measures the car by R (`sub_595520`, spec_steer 3.8 bis) |
| `car_lat` | `sub_423890` | Read by the line requests (`sub_423890`) |
|  | `sub_42D9D0`, `sub_430A90` | … `sub_423890`), the peloton and the lane's file (`sub_42D9D0`, `sub_430A90`) |
|  | `sub_4296F0`, `sub_429A30` | … `sub_42D9D0`, `sub_430A90`), the recovery (`sub_4296F0`, `sub_429A30`) |
|  | `sub_42B5B0`, `sub_426D90` | … `sub_4296F0`, `sub_429A30`), the retirement (`sub_42B5B0`, `sub_426D90` in state 5) |
|  | `sub_4318C0` | … `sub_42B5B0`, `sub_426D90` in state 5) and the human-to-AI prologue (`sub_4318C0`) |
|  | `sub_4210F0` | … the other cars' latitudes are taken from their CG (Near, `sub_4210F0`) |
| `ref_lat` | `sub_425CC0` | The waypoint step's latitude of the car (0x5744, `sub_425CC0`) |
|  | `sub_595520` | … of its point R (`sub_595520`, spec_steer 3.8 bis) |
| `nearest_mode` | `sub_4230B0` | … 5 (`sub_4230B0`) |
| `choose_line` | `sub_42D260` | Off the main loop (`sub_42D260`, its line part) |
| `line_mode_at` | `sub_422EA0` | … its mode, on any branch (`sub_422EA0` as a landmark: the line's latitude of the waypoint, whatever its branch) |
| `line_request` | `sub_423890` | The fade starts on any branch (`sub_423890`) |
| `g_lrn_lat` | `sub_424450` | … line at a waypoint as it drives it now (`sub_424450`) |
|  | `sub_431CC0` | … +0xC of each point), zero at each AIW read (`sub_431CC0`) |
|  | `byte_74B4B8` | … the learning flag of the base (`byte_74B4B8`) |
|  | `byte_73476D` | … a session without the local player's car (the kiosk, `byte_73476D` = 0) |
| `line_target` | `sub_421FF0`, `0x422435` | … it after its offset's step, past the road band (aim_steer, `sub_421FF0` at `0x422435`) |
|  | `0x423030` | … none in qualifying, none while learning (`0x423030`) |
| `reach_range` | `sub_425CC0` | The reference speed (`sub_425CC0`) |
|  | `sub_59A3B0` | … the car's table speed at the point's turning radius (`sub_59A3B0`, the third pass's radius, spec_ai_physics 13) |
| `rho_step` | `sub_422D90` | … he share of the half road free on each side (`sub_422D90`, called by the waypoint step `sub_425CC0` at each of its steps, before … |
|  | `sub_425CC0` | … he share of the half road free on each side (`sub_422D90`, called by the waypoint step `sub_425CC0` at each of its steps, before the new waypoint's window and the car's … |
| `step_lat` | `sub_425CC0` | … that every reader of the car's place takes from (`sub_425CC0`, for every car before every controller) |
|  | `sub_425CC0` | … or once the aim has left the reachable range (`sub_425CC0`; spec_steer 3.8 bis) |
| `aim_prepare` | `sub_425CC0`, `0x426799` | … step at each new waypoint of the main path (`sub_425CC0` at `0x426799`) |
|  | `sub_425CC0` | … obstacle mark ends when the car reaches its waypoint (`sub_425CC0`) |
|  | `sub_425CC0` | Only the waypoints on the branch of Wn count (+/-100 m without one; `sub_425CC0`) |
|  | `sub_42C020` | The state machine's range (`sub_42C020`, at every tick, after the step's and before the bounds and the aimed latitude read it) |
| `aim_bounds` | `sub_427F30` | Rolling formation, approach of the slot, caution queue (`sub_427F30` stops here in these modes) |
|  | `sub_425CC0` | … the one of the last pass over the window (`sub_425CC0`) |
|  | `sub_427F30` | The CG's (`sub_427F30` reads the body's own point, in 3D; until 19 November 2026 the origin's, in x and z) |
|  | `sub_427F30`, `sub_425CC0` | … game keeps this far band where the window's was (`sub_427F30` writes over `sub_425CC0`'s) |
|  | `sub_427F30` | An obstacle mark (`sub_427F30`) |
| `aim_steer` | `sub_421A30`, `sub_595520` | … waypoint, the angle between the line of the nose (from the car's point R, its front: `sub_421A30` by `sub_595520`) |
|  | `sub_421FF0` | … 09 both ways, and the far band alone (`sub_421FF0`) |
|  | `sub_421FF0` | … at their middle, as the game writes them back (`sub_421FF0`) |
|  | `sub_421FF0`, `0x4223EE`, `0x42243B` | … bounds, and kept in it until the next tick's (`sub_421FF0` at `0x4223EE`..`0x42243B`) |
|  | `sub_421FF0` | Rolling formation, 24 and the slot's approach (`sub_421FF0`, spec_steer 3.6 point 10) |
|  | `sub_4292C0` | … lane keeps its file's line out of the lane (`sub_4292C0`, event 5, leaves states 17 and 20 alone) |
|  | `sub_425CC0` | The heading of the waypoint step (`sub_425CC0`, +0x5854..+0x585C) |
|  | `sub_593310` | AI's body extracts from its matrix after each pass (`sub_593310`: pitch -asin of the nose's height, yaw the angle of the nose's horizontal part) |
| `line_side_next` | `sub_4215B0` | … lateral curvature's line of the braking walk's next points (`sub_4215B0`, which steps the walk to the next point) |
| `pit_limited` | `sub_42C020` | … the game's state 9 (`sub_42C020`) |
|  | `sub_422B20`, `sub_422610` | … `sub_42C020`), its line speed Vp lowering B (`sub_422B20`(18), `sub_422610`) |
|  | `sub_4292C0` | … from the track has it past the XPITIN line (the event 4 of `sub_4292C0`, lane_entry) |
|  | `sub_429D50` | The braking walk never reads the line speed (`sub_429D50`) |
| `lane_state8` | `sub_42C020` | … branch's first waypoint), its XPITIN line not crossed yet (`sub_42C020` case 8 holds until the event 4 of that line) |
|  | `sub_482890` | The safety car never crosses the lane's lines (`sub_482890` runs for the field's slots) |
| `relax_of` | `sub_42D9D0` | The game's +0x5880 (`sub_42D9D0`: the side-by-side release beyond the other's length, and the follow margin with phi) |

## `game/ai_field.c`

| Port | Game | Note |
|---|---|---|
| `bh_build` | `sub_59D750`, `sub_41F0F0` | … the build moves the lines first (`sub_59D750` -> `sub_41F0F0` as landmarks) |
| `ai_brake_help_build` | `sub_4BC3B0`, `sub_59D750` | … car again in reference mode, the lines' adjustment included (`sub_4BC3B0` -> `sub_59D750`) |
| `start_branch` | `sub_4304B0` | … car of a race leaves its grid slot on (`sub_4304B0` as a landmark: at a race's reset the AI's path is the start location, spec_nombre_adversaires 6.5) |
| `plant` | `sub_5A1630` | Launch rpm and clutch rate drawn once per car (`sub_5A1630`) |
|  | `sub_4304B0` | The placement's line (`sub_4304B0`) |
|  | `sub_5B2910`, `sub_47FA60`, `sub_4304B0` | … safety car placed at its place has it too (`sub_5B2910` -> `sub_47FA60` -> `sub_4304B0`) |
|  | `sub_4304B0`, `0x43087A` | The approach's stall distance 0 (`sub_4304B0`, `0x43087A`) |
|  | `sub_4304B0` | … +0x3E6C) at -1 (`sub_4304B0`) |
|  | `sub_4304B0` | … +0x57E4) at 0 (`sub_4304B0`, with the expected speed +0x5AAC) |
| `talent_player` | `sub_428B90` | … of the player's car when the AI drives it (spec_controle_ia 4.2, `sub_428B90` as a landmark) |
|  | `sub_428B90` | … ub_428B90 jumps to its end (spec_petits_systemes 2): no file, no scale. |
| `apply_talent` | `sub_428B90` | … utocalibrate AI Mode (spec_petits_systemes 2): `sub_428B90` jumps to its end, before the RCD and before the PLR's scales; … |
| `ai_setup_file` | `sub_5BC880`, `sub_5B91C0`, `sub_5BBAD0` | An AI car's setup file (`sub_5BC880`, `sub_5B91C0`, `sub_5BBAD0` as landmarks) |
|  | `sub_476440` | … veh's folder and each parent folder up to VehiclesDir (`sub_476440`, the walk of the .veh's own files) |
| `veh_for` | `sub_5B91C0` | Its setup (`sub_5B91C0`) |
| `pit_group_at` | `sub_483220`, `sub_4835B0`, `sub_4835F0` | The pits of the game's table (spec_nombre_adversaires 3.3; `sub_483220`, `sub_4835B0`, `sub_4835F0` as landmarks) |
| `pit_share` | `sub_4835F0` | How many cars share pit t (`sub_4835F0` as a landmark) |
| `group_pit` | `sub_480190` | The pit of a car (`sub_480190` as a landmark; spec_placement 3.9, spec_modeles_voiture 6.4.4) |
| `garage_search` | `sub_480190` | The game's garage search (spec_nombre_adversaires 3.3; `sub_480190` as a landmark) |
| `ai_player_garage` | `sub_482E80` | The player's garage (`sub_482E80` as a landmark) |
|  | `sub_480B90`, `sub_481980` | … first placement of the weekend and kept for it (the game sets a car's pit to -1 only when it loads or unloads the vehicle, `sub_480B90` / `sub_481980`) |
| `occupy_pits` | `sub_52FA50`, `sub_480B90`, `sub_480D90`, `sub_482E80`, `sub_480190` | … garage on each machine when the car loads there (`sub_52FA50` -> `sub_480B90` sets its pit to -1, `sub_480D90` -> `sub_482E80` -> `sub_480190`) |
|  | `sub_4647E0` | … in multiplayer every car again in the slots' order (`sub_4647E0`) |
| `ai_garages_again` | `sub_4647E0`, `sub_480190` | The race's search again in multiplayer (`sub_4647E0` -> `sub_480190` on each car of the slot table, after the grid's places) |
|  | `sub_4647E0` | The server's race in multiplayer (`sub_4647E0`) |
| `stall_wp` | `sub_430000` | The game's stall waypoint (`sub_430000`, at each session) |
|  | `sub_41B2B0`, `sub_41B170` | … point of the branch GAME_SLOTS + pitlanes + pit (the stall branches follow the lanes' and the grid slots'; `sub_41B2B0` -> `sub_41B170`, the nearest of that branch to PitPos) |
|  | `sub_41AEE0` | … that branch to PitPos), else the waypoint nearest PitPos (`sub_41AEE0`: the main loop and the lanes) |
| `bot_make` | `sub_41B8C0`, `sub_41B840` | … may be there, and stopping at pit 0's stall (the game's tables bound a negative index to 0, `sub_41B8C0` / `sub_41B840`) |
|  | `sub_480A90` | A replayed car's own levels, its entry's code (`sub_480A90`) |
|  | `sub_430000` | … ini (`sub_430000`, in every session) |
|  | `sub_4304B0` | … `sub_430000`, in every session) and the learning step's reset (`sub_4304B0`: armed, nothing due) |
| `ai_start` | `sub_461680`, `sub_480D90`, `sub_59D750` | … this AIW), the player's car in reference mode first (`sub_461680` -> `sub_480D90` -> `sub_59D750` as landmarks) |
|  | `sub_428730` | … then each vehicle in race mode, the player's first (`sub_428730`) |
|  | `sub_472580` | Without the local player's car (the kiosk, `sub_472580`) |
|  | `sub_461680`, `sub_480D90`, `sub_5A1630` | … are prepared in their list's order, the player's first (`sub_461680` -> `sub_480D90` -> `sub_5A1630` as landmarks) |
|  | `sub_480B90` | The cars in the game's search grid (`sub_480B90` as a landmark) |
| `g_stamp` | `sub_4D8E70`, `sub_4D9110` | Add AI (`sub_4D8E70` / `sub_4D9110` as landmarks, spec_menus_seance_options 2.6) |
| `ai_boot` | `sub_4D8BF0`, `sub_4D8DB0` | Boot (`sub_4D8BF0` / `sub_4D8DB0`) |
|  | `sub_481980`, `sub_420F90` | … the ring is made again (`sub_481980` resets it, `sub_420F90`) |
|  | `sub_481980` | Its vehicle unloaded, it leaves the search grid (`sub_481980`) |
|  | `sub_481980` | The vehicle is unloaded (`sub_481980` as a landmark) |
| `session_done_test` | `sub_46A350` | … limit or comes at the end's time or later (`sub_46A350`, spec_seances 3.3) |
|  | `sub_46A5C0` | The time is the crossing's (`sub_46A5C0` compares the session's end with the crossing's time it is given, the event's on a remote car) |

## `game/ai_formation.c`

| Port | Game | Note |
|---|---|---|
| `sc_is_on` | `sub_423890` | A line change asked as the game asks it (`sub_423890`, spec_peloton 4.12) |
| `file_index` | `sub_481C80` | A car's index in a file (-2 not in it; `sub_481C80`) |
|  | `sub_482360` | … file when it is there, else in the first (`sub_482360`) |
| `near_on` | `sub_41B170` | … line to the next point), the point after it (`sub_41B170` as a landmark) |
| `road_out` | `sub_4322E0` | How far pos is outside a point's road (`sub_4322E0` with its flag set, spec_ai_physics 10) |
| `pits_at` | `sub_42D560`, `sub_41AEE0` | … pits, as the AI reset finds a car's place (`sub_42D560`, `sub_41AEE0` as landmarks, spec_ai_physics 10) |
| `sc_activate` | `sub_427C50` | … the nearest point of the pit lane, branch 1 (`sub_427C50`) |
| `sc_in_session` | `sub_4612F0`, `dword_756A74` | The safety car in every session but a test day: the game's count of safety cars, set at the track's load from the game mode (`sub_4612F0`, `dword_756A74`; spec_safetycar 3.3.10) |
| `sc_park_home` | `sub_461680`, `sub_486A50` | … parked at each session's start, on `[AUX]` 1 outside a race (`sub_461680`, `sub_486A50`; spec_safetycar 3.3.10) |
| `lead_places`, `track_aux` | `sub_41B740` | An `[AUX]` place the AIW does not give is the world's origin: the array is set to zero before the AIW's reading and `sub_41B740` hands it out as it stands (spec_safetycar 3.3.3) |
| `lead_places` | `sub_430000`, `sub_429D50` | … the safety car stops at the second pit's stall before it is put on its place (`sub_430000` gives the stall, `sub_429D50` brakes and poses; spec_safetycar 3.3.3) |
| `sc_wants_ticks` | `sub_4612F0`, `sub_461680` | The AI's ticks for the safety car alone, with no AI car: the load and the restart walk the special cars by their own count, never the field's (`sub_4612F0`, `sub_461680`; spec_safetycar 3.3.10, spec_contact 16.1) |
| `ai_safety_car_place` | `sub_41B740`, `sub_59C540`, `sub_595200` | Its reference point R beside `[AUX]` 1: the game poses R exactly on `[AUX]` 1's position (`sub_41B740`, `sub_59C540`, `sub_595200`; spec_safetycar 3.3.10) |
|  | `sub_42D560` | … pits, else the nearest point of the main line (`sub_42D560`) |
| `form_follow` | `sub_481D70` | … ahead, or dropping back) is no car to follow (`sub_481D70`) |
| `law_on` | `sub_423C40` | Vf in the formation's phase before a standing start (`sub_423C40`: type 1 and phase 3 only) |
| `law_ok` | `sub_486690` | … the caution the files are kept up each second (`sub_486690`: a car in its garage or out of the race is followed by nobody, ent_ok) |
|  | `sub_48B200` | … the files of the race's loading are not (before the formation, `sub_48B200`) |
|  | `sub_423C40`, `sub_468500` | … car before it wherever it stands, its garage too (`sub_423C40` reads the file's car with no test; `sub_468500` drops the gap only for a remote car gone 0.8 s) |
| `slot_wp_of` | `sub_41B270` | … grid slot, the one a formation stop aims at (0x57BC, `sub_41B270`) |
|  | `sub_41ACB0` | … its third pointer) and its own next (`sub_41ACB0`) |
|  | `sub_4215B0` | … take it from the main point it hangs from (`sub_4215B0`) |
| `g_sc_remote` | `sub_5B29F0` | ---- The multiplayer's safety car (spec_multijoueur 8.9: on a client, the server's: class 3 subtypes 24 to 27 switch it on and off, `sub_5B29F0`; its states travel as slot 104's, its line crossings as the server's, slot 104 too) |
| `ai_sc_score` | `sub_4B9E70`, `byte_B21C94` | The safety car's place for the Automap (`sub_4B9E70` draws it while it is shown, `byte_B21C94`) |
| `ai_sc_label` | `sub_4BA630` | … car while it is shown, for the vehicle labels (`sub_4BA630`: its name over it whatever Safety Car Collidable) |
| `files_make` | `sub_486800` | The two files (`sub_486800`, at the race's loading) |
| `ai_files_load` | `sub_489470`, `sub_486800` | The files of the race's loading (`sub_489470` -> `sub_486800`) |
|  | `sub_595A30` | … once, as the game's lap distance reads it there (`sub_595A30`: the nearest waypoint of any branch, the timing sector's cut) |
|  | `sub_486800` | The race's loading (`sub_486800`) |
| `form_track` | `sub_486690` | Each second (`sub_486690`) |
|  | `sub_48B200`, `sub_486690` | … does no upkeep of the files in the formation (`sub_48B200` skips `sub_486690`, spec_petits_systemes 1) |
| `slot_approach` | `sub_429D50` | The game's approach (`sub_429D50`) |
| `ai_form_teleport` | `sub_464AE0`, `sub_47FA60`, `sub_4304B0` | The phase's placing makes every car's AI again (`sub_464AE0` -> `sub_47FA60` -> `sub_4304B0`, lined up or not) |
| `ai_form_skip` | `sub_4863B0` | The rolling start's skip (`sub_4863B0`, spec_formation 3.8) |
|  | `sub_59C540` | … . field - 1), not set on the ground (`sub_59C540` without it) |
|  | `sub_5A1100` | … `sub_59C540` without it), moving at v along its nose (`sub_5A1100`) |
|  | `sub_560490` | … `sub_5A1100`), its timing sector 2, its pit lane left (`sub_560490` without a true exit: nothing for a car on the track) |
|  | `sub_42D560` | … queue counter from 0 and its AI made again (`sub_42D560` with 0: the smoothed output 2 Vf, 1 s of boost, the nearest point of the main line, the formation's mode) |
|  | `sub_42D560` | … last good instant the session's double + 5 s (`sub_42D560`) |

## `game/ai_laps.c`

| Port | Game | Note |
|---|---|---|
| `s_hold` | `sub_4840F0` | The scoring distance the order reads (spec_classement 1.3, `sub_4840F0` as a landmark) |
| `ai_engines_start` | `sub_484560` | A standing start (spec_classement 3, `sub_484560` as a landmark) |
|  | `sub_464AE0`, `sub_47FA60` | … race's placings at the formation's and the lights' phases (`sub_464AE0` -> `sub_47FA60` for every vehicle of the list, spec_controle_ia 13.4) |
|  | `sub_595480` | … and 4 each car's starter is started at once (`sub_595480` with 1) |
|  | `sub_56BDD0` | … c's (`sub_56BDD0` with 1) |
|  | `sub_595480` | … started at once, under its idle at its idle (`sub_595480` with 1) |
| `ai_lights` | `sub_47FA60`, `sub_4304B0` | The phase's placing (`sub_47FA60` -> `sub_4304B0` for every car) |
|  | `sub_484560` | … sector to 0 and its lap-open mark to 2 (`sub_484560`) |
| `g_pl_tx` | `sub_595A30`, `sub_595920` | … the queue's view are measured at the car's place (g_pl_tx: the 40 Hz object's position, `sub_595A30`, `sub_595920`) |
| `ai_player_trig_take` | `sub_595580` | … less the part of the tick before the line (`sub_595580`) |

## `game/ai_learn.c`

| Port | Game | Note |
|---|---|---|
| `lrn_lat_at` | `sub_421FF0`, `0x422400`, `sub_429D50`, `0x42A850`, `0x42AD20` | … mode 8), on the main path only (`sub_421FF0` at `0x422400`, `sub_429D50` at `0x42A850` and `0x42AD20`) |
| `lrn_find` | `sub_430000`, `sub_476440` | Its file, as the game looks for it (`sub_430000` -> `sub_476440`) |
| `lrn_read` | `sub_424F90` | The tables of a car's file (`sub_424F90`) |
| `lrn_write` | `sub_41BF90` | The file of the learning car (`sub_41BF90`) |
| `lrn_step` | `sub_424860` | One learning step at waypoint w (`sub_424860`) |
| `lrn_lap` | `sub_4316E0` | The learning car's lap (`sub_4316E0`, 2 s after its line) |
| `name_at` | `sub_4BD200`, `sub_423430` | The chat's line to the cars the AI drives (`sub_4BD200` -> `sub_423430`) |
| `lrn_begin` | `sub_430FC0` | The test day's start of the learning (`sub_430FC0`, the car's first tick in its phase 5) |
|  | `sub_427C50` | … its garage left at once (`sub_427C50`) |
| `ai_set_no_player` | `byte_73476D` | A session without the local player's car (the kiosk, [AUTOLAUNCH] QuickRace; the game's `byte_73476D` = 0) |
| `ai_learn_read_take` | `sub_430000` | … files the field's cars read since the last call (`sub_430000`) |

## `game/ai_lines.c`

| Port | Game | Note |
|---|---|---|
| `g_aw_score` | `sub_432510`, `sub_422EA0` | … c's (spec_safetycar 3.1, `sub_432510` / `sub_422EA0` as landmarks: from the line point E, locked values kept where the file put them, the others from the widths) |
| `aiw_lines` | `sub_41AEE0` | … how many pit lanes the AIW has (the second lane's branch 2 then counts beside the main line and the first lane where the AI reset looks for the car's place, `sub_41AEE0` as a landmark) |
| `circle_curv` | `sub_41A620` | … a3, a4) (`sub_41A620` as a landmark) |
| `curv_e` | `sub_41E7A0` | … the dry line's (the builds put E there first, `sub_41E7A0` as a landmark) |
|  | `sub_41E420` | … a landmark), or the wet blend of the moment (blend: the geometry made when the AIW is read, `sub_41E420`) |
| `curv_line_pt` | `sub_432760` | … line s at waypoint j for the geometry below (`sub_432760` as a landmark) |
| `curv_point` | `sub_41C290` | The corner speed's geometry of waypoint i (`sub_41C290` as a landmark, spec_ai_physics 15) |
| `line_radius` | `sub_432BC0` | The racing line's turning radius at point i (`sub_432BC0` as a landmark, spec_ai_physics 13) |
| `curv_room` | `sub_41E420` | When the AIW has been read (`sub_41E420` as a landmark) |
| `geo_lens` | `sub_4327A0` | … its 3D length to the next point (`sub_4327A0` as a landmark) |
| `g_lane_d` | `sub_41BC60` | Each waypoint's distance along its pit lane (the game's waypoint +0x8C, set once after the AIW's load, `sub_41BC60`) |
|  | `sub_431E90` | … difference of the stall waypoint's and the car's waypoint's (`sub_431E90`) |
| `line_smooth` | `sub_41E7A0` | The line adjustment (`sub_41E7A0` as a landmark, spec_ai_physics 15) |
| `g_ls_builds` | `sub_41F0F0` | … lines' part of a build of a speed profile (`sub_41F0F0` as a landmark) |
| `g_build_lines` | `sub_428730` | … a profile for each vehicle type of the session (`sub_428730` as a landmark; its static flag allows one pass a load) |
| `mark_open` | `sub_41CFE0` | … pointer is the lane's Vp with an infinite deadline (`sub_41CFE0`) |
|  | `sub_4325A0` | … the game's posting (`sub_4325A0`) |
| `post_mark` | `sub_4237E0`, `0x42383C` | Mark the waypoint the car last passed (its current waypoint's previous, +0x194; `sub_4237E0` at `0x42383C`) |
|  | `sub_4325A0` | The poster reads the session's double (`sub_4325A0`) |
|  | `sub_429D50` | … the walk reads it with the controller's float (`sub_429D50`) |

## `game/ai_perf.c`

| Port | Game | Note |
|---|---|---|
| `bot_point` | `sub_595A30`, `sub_595920`, `sub_4840F0` | … the lap distances (`sub_595A30`, `sub_595920`, `sub_4840F0`: the order, the files, the safety car, the flags) |
|  | `sub_46B7D0` | … the safety car, the flags), the blue flag's radius (`sub_46B7D0`) |
| `g_kap` | `sub_41C290` | The corner speed's geometry of each waypoint (`sub_41C290` as a landmark, spec_ai_physics 15) |
| `g_rad` | `sub_432BC0` | … turning radius at each point, the game's third pass (`sub_432BC0`, its +0x108; spec_ai_physics 13) |
| `tab_read` | `sub_597580`, `sub_598D90`, `sub_59A3F0`, `sub_59A920` | rFactor's table read (`sub_597580`, and the same code inline in `sub_598D90`, `sub_59A3F0` and `sub_59A920`; spec_ai_physics 35) |
|  | `sub_433340` | … 5 to an integer (`sub_433340`: the x87's integer store, to the nearest, ties to even) |
| `g_cl_live_on` | `sub_59A3F0` | C_L' of the last pass, which a wake lowers (`sub_59A3F0` as a landmark, +0x37FC; spec_ai_physics 16) |
| `e_vc_margin` | `sub_59A3F0` | … capacity with the speed factor and the ground's grip (`sub_59A3F0` as a landmark) |
| `e_decel_at` | `sub_59A800` | … brakes, whichever is less, plus drag and the climb (gravity along the line, `sub_59A800` as a landmark) |
| `accel_at` | `sub_59A920` | … 03 of the side force and the climb (`sub_59A920` as a landmark) |
| `table_ratio` | `sub_598D90` | … 5 reached (`sub_598D90` as a landmark: the search stops only once the step left is under 0.4; until 22 November 2026 the port stopped before trying that speed, its secant over the two tries before it) |
|  | `sub_598D90` | The larger of the two sides' capacities (`sub_598D90`) |
| `load_params` | `sub_5960C0` | … the rain light shown in the pit lane (`sub_5960C0`, spec_phares 3.4) |
|  | `sub_51C120` | … gear of a watched car turns red above it (`sub_51C120`, spec_hud 5) |
| `g_bh_v` | `sub_4BC3B0`, `sub_59D750`, `sub_41F0F0` | … again, in reference mode, each time the player drives (`sub_4BC3B0` -> `sub_59D750` -> `sub_41F0F0` as landmarks) |

## `game/ai_pits.c`

| Port | Game | Note |
|---|---|---|
| `park_home` | `sub_480190` | … entry d is the vehicle slot 1 + d (the player is slot 0, `sub_480190`'s "slot") |
| `cross` | `sub_46C6F0` | … the scoring takes the first (`sub_46C6F0` keeps only a timing point in order) |
|  | `sub_482790`, `sub_46C6F0`, `sub_4292C0` | … its event 1 to the controller after the scoring (`sub_482790` -> `sub_46C6F0`, then `sub_4292C0`(1): +4029 = clock + 2) |
|  | `sub_469EA0` | … crossings are not scored any more, outside a qualifying (`sub_469EA0`'s car test, spec_seances 3.3) |
|  | `sub_46C6F0` | The time into the lap at a line (`sub_46C6F0`) |
|  | `sub_595580` | … less the part of the tick before the line (`sub_595580`, b->cross_t) |
|  | `sub_46A5C0` | … the line already), as the game's lap scoring does (`sub_46A5C0` as a landmark) |
|  | `sub_46A5C0` | The flag (`sub_46A5C0`, spec_seances 4.3) |
|  | `sub_46A5C0` | The timed race's end against the crossing's float (`sub_46A5C0`) |
|  | `flt_73400C` | … pits 2 s later, the clock's double + 2 (`flt_73400C`) |
|  | `sub_46A5C0` | … its finish time the crossing's float less the green's (`sub_46A5C0`) |
| `plan_session` | `sub_42B940` | A test day with Autocalibrate AI Mode (`sub_42B940` case 0) |
|  | `sub_430000` | … sets the last phase the car saw to 0 (`sub_430000`) |
|  | `sub_430FC0` | … state 0) to its garage's way out (13, no delay; `sub_430FC0`) |
| `mate_fuel_laps` | `sub_42BFC0` | Its laps of fuel as the game counts them (`sub_42BFC0`) |
| `stall_wait_lap` | `sub_430A90` | … approach ignores a car standing at its own stall (`sub_430A90`) |
| `WX_MARGIN` | `sub_4225A0` | … takes its rain compound at the session's preparation only (`sub_4225A0`: the last Wet Compound at w_on >= 0.25, else its dry one; spec_meteo 6.1) |
| `decide_pit` | `sub_4316E0`, `sub_4277C0` | … flag out) the car asks for the pits instead (`sub_4316E0` -> `sub_4277C0`) |
|  | `sub_4314E0` | The pit's queue (`sub_4314E0`, spec_stands 3.4 a and b) |
|  | `sub_4314E0` | … record of the current relay, the last one too (`sub_4314E0` reads record j whatever j) |
| `relay_fuel` | `sub_4278F0` | Litres for the next relay (`sub_4278F0`, at the arrival) |
|  | `sub_42B940` | … the record N is the session's lap limit (every record past the planned ones keeps it, `sub_42B940`) |
| `service_time` | `sub_560670` | … the fuel's time and the start of its flow (FuelTime[2] + u FuelTime[1] after the service's start, `sub_560670` +2080) |
| `lane_busy_behind` | `sub_55D530` | … this stall, within 55 m and above 2 m/s (`sub_55D530`) |
|  | `sub_55DA60`, `sub_425CC0` | The register (`sub_55DA60`, from every car's waypoint step `sub_425CC0`) |
|  | `sub_55DA60` | … the exit's line is out of the lane's register (`sub_55DA60` at event 5) |
| `end_holds_garage` | `sub_55D530`, `sub_42C020`, `sub_427C50` | The functions read give no such guard (`sub_55D530` reads no phase nor end time, state 13 of `sub_42C020` and `sub_427C50` neither; spec_stands 12.8) |
| `g_exit_push` | `sub_55D530` | … outside a race, a car waiting in its garage (its garage exit allowed apart from the test of `sub_55D530`) |
| `garage_exit` | `sub_42C020` | … every 4 s once the garage hold is over (state 13, `sub_42C020`) |
|  | `sub_55D530` | First of all (`sub_55D530`) |
|  | `sub_55D530` | From 75 % of the session (past its end the car is held, end_holds_garage, though nothing in `sub_55D530` reads the phase, the end time or the exit light) |
| `serve_home` | `sub_563220`, `sub_427AC0`, `sub_42C020` | … the car goes to its garage (`sub_563220` -> `sub_427AC0`: state 12, placed in its garage at the next tick by `sub_42C020`; a car finished or out of relays waits there, state 0, for good) |
|  | `sub_563220` | … of the service sets the tank to the target (`sub_563220`) |
|  | `sub_480D90` | … hands it back to the player in its garage (`sub_480D90`) |
| `svc_menu` | `sub_563220` | … of a service at time t since it began (`sub_563220` as a landmark) |
| `service_start` | `sub_560670` | The service's start (`sub_560670`, at the stop's first tick, whatever the car and the session; spec_stands 11.3) |
|  | `sub_5A0870` | … each changed wheel's tyre made new (`sub_5A0870`: tread 1, cold) |
| `begin_stop` | `sub_429D50`, `0x42A290` | The approach's stall distance back to 0 (`sub_429D50` at the stop, `0x42A290`) |
|  | `sub_422C60`, `sub_560670` | … finished, disqualified) has a stop of 0 s (`sub_422C60`, read by `sub_560670`) |
|  | `sub_563220`, `sub_4292C0`, `sub_480D90` | … the stop puts it in its garage for good (`sub_563220` -> `sub_4292C0` event 6 -> `sub_480D90`) |
|  | `sub_480D90` | The player's car under the AI is no exception: its status is the player's (race.c's), and `sub_480D90` gives it back to the player there (ai_player_home). |
|  | `sub_4278F0`, `sub_422C60` | … in its gear ends the race at the stall (`sub_4278F0` and `sub_422C60` as landmarks) |
|  | `sub_4278F0` | … out of it before 180 s from the arrival (`sub_4278F0`; qualifying: done when fewer than 3 laps are left) |
|  | `sub_560670` | The crew serves the car as at any stop (`sub_560670`: fuel for the next relay, taken out down to it except in a qualifying, the tyres and the repair of the car's menu, its random delays drawn) |
|  | `sub_422C60` | … or test day, a qualifying's first) lasts 0 s (`sub_422C60`) |
|  | `sub_427AC0`, `sub_42C020` | … and all, then the car goes to its garage (`sub_427AC0`: state 12, placed there at the next tick, `sub_42C020`; serve_home) |
|  | `sub_4278F0` | … er the AI (read again on 21 November 2026, recording 032 of the real game): the arrival's `sub_4278F0` does nothing for it (`sub_47FC20`: no fuel of a relay, no 180 s wait), … |
|  | `sub_47FC20` | … the arrival's `sub_4278F0` does nothing for it (`sub_47FC20`: no fuel of a relay, no 180 s wait) |
|  | `sub_42B940`, `sub_480D90` | … never writes N or the records for that car (`sub_42B940` plans only a car of type 1, and `sub_480D90` makes the player's car type 0 before it plans) |
|  | `sub_481AA0` | … plans) and its vehicle is allocated without being cleared (operator new, `sub_481AA0`) |
|  | `sub_4292C0`, `sub_480D90` | … status not 0 at the end of the stop (`sub_4292C0` event 6 -> `sub_480D90`: a crossing after the end or at the lap limit finished it) |
|  | `sub_427AC0` | … > N, state 13), or a qualifying's laps done (`sub_427AC0`: L <= n + 2) |
|  | `sub_488900` | … the status 0 the session's end itself changes nothing (`sub_488900` only sets the phase 8) |
|  | `sub_560670`, `sub_563220` | The fuel during the service (`sub_560670`, `sub_563220`; real game, recording 032: 2.36 to 51.1 L at 12 L/s) |
| `exit_line` | `sub_42C020` | The way out of a stall (the game's state 19, `sub_42C020`) |
|  | `sub_427DF0` | … sets its line at each tick, without a fade (`sub_427DF0`: the start-lane offset cleared when the line changes) |
| `pit_out_line` | `sub_560490` | Its stop state back to 0 (`sub_560490`) |
| `slot_into` | `sub_4215B0` | … one-point branch, from the main point it hangs from (`sub_4215B0`: the car's wanted branch 0x5904, that of its slot while one is aimed at) |

## `game/ai_player.c`

| Port | Game | Note |
|---|---|---|
| `pl_sync` | `sub_427E40` | Its formation's state comes from its reset (pl_reset, `sub_427E40`: 17 or 25 with its slot aimed, in the phases 1 and 3) |
|  | `sub_4292C0` | … a car racing there (6: the pit exit's line turned its 25 into a 6, `sub_4292C0`) |
|  | `sub_4318C0` | … transition from the human, at the AI's first tick (`sub_4318C0`'s prologue, spec_steer 3.9, spec_tick 4.5) |
| `pl_prologue_offset` | `sub_4318C0`, `0x431960` | The prologue's lateral offset (`sub_4318C0` at `0x431960`) |
| `pl_bot_make` | `sub_4304B0` | … formation stop's aim) and the placement's file law output (`sub_4304B0`: 99,999.9, no boost) |
| `phase_state` | `sub_427E40` | … reset of the AI gives from the session's phase (`sub_427E40`, spec_tick 3.6) |
| `pl_serve_on` | `sub_430FC0`, `sub_563220` | … way at its stall goes on under the AI (pl_reset at the stall: the game's state 2, which holds the car, brake 1, `sub_430FC0`, while the pit object's service runs on as it began, `sub_563220`, whatever drives the car; spec_controle_ia 19) |
|  | `sub_560670` | … and its repair put on the AI's car now (service_start: the game sets them at the service's start, `sub_560670`) |
|  | `sub_427AC0` | … release the car leaves as after its own stop (in a race the way out once the exit is allowed; outside a race its garage, `sub_427AC0` then event 6, its relay used) |
|  | `sub_427AC0` | the stop's end as after the AI's own (begin_stop; `sub_427AC0` at the release) |
| `pl_reset` | `sub_42D560` | The AI's reset of the car (`sub_42D560`(-1); spec_controle_ia 3.1 point 4, spec_tick 3.6) |
|  | `sub_430FC0` | … state 0) outside a race, at the session's green (`sub_430FC0`) |
|  | `sub_595520` | … then in the lane, its point R (`sub_595520`) |
|  | `sub_482E30` | … 75 m of its stall's mark (3D, `sub_482E30`) |
|  | `sub_482E80` | … its R within GarageDepth of its garage's spot (`sub_482E80`) |
|  | `sub_4304B0` | … 0 since the car was last placed (`sub_4304B0`, every placement) |
|  | `sub_42D560`, `sub_4286F0` | The game's reset ends with the grid's parity line (`sub_42D560` -> `sub_4286F0`, 7 or 9 with several driving lines) |
|  | `sub_47F710` | … several driving lines), Toggle AI Control then sets 8 (`sub_47F710`) |
|  | `sub_470B20` | The player's grid number outside a race (+0x3D18, set at the session's start, `sub_470B20`) |
|  | `sub_42D560` | … +0x57E4) the session's double + 5 s (`sub_42D560`) |
|  | `sub_425CC0`, `0x426CF3`, `0x4260CF` | … the car posts no slow-car mark (the clock's copy less it over 1 s, `sub_425CC0` at `0x426CF3`; the human car's 3 s at `0x4260CF`) |
|  | `sub_42D260` | … and is healthy again at once in a recovery (under 0.5 s, `sub_42D260`) |
|  | `sub_427E40` | The formation's phase state (`sub_427E40`, phases 1 and 3) |
|  | `sub_42D560` | … nothing else of the formation is set (the file law's output and boost stay as the last placement left them, `sub_42D560` with -1) |
|  | `sub_4292C0` | With its approach flag (the lane's entry line crossed, `sub_4292C0` event 4, which the reset leaves) |
|  | `sub_429D50` | … state 1 or 2), the 9 approaches its stall (`sub_429D50`) |
|  | `sub_430FC0` | (The same flag after the stop, the pit object's state 4, would stop the car at its stall again and put it back on it before it leaves, `sub_430FC0`: read, not seen in the game, not ported: it goes on through the lane.) |
| `pl_type_ai` | `sub_59F670`, `sub_480D90`, `sub_4BD950`, `sub_51BF50` | … to the AI's without a reset of its AI (`sub_59F670` alone: the getting in with AI Controls Driver, `sub_480D90`; the finish with No AI Control 0, `sub_4BD950`; the classification's end, `sub_51BF50`) |
|  | `sub_593F50` | … under way the type change refreshes the car's waypoint (`sub_593F50`) |
|  | `sub_427C00` | … n a session under way the type change refreshes the car's waypoint (`sub_593F50`) and calls `sub_427C00`: the imposed latitude 0 and, from the state 0 every placement leaves … |
|  | `sub_4304B0` | … 0 and, from the state 0 every placement leaves (`sub_4304B0`) |
|  | `sub_467030` | … in its garage or the pit lane too (no way out of the garage, no lane limit: it does not wait for the session's green; outside a race the exit's red light fines only a human, `sub_467030`) |
|  | `sub_4304B0` | The placement's values (`sub_4304B0`) |
| `ai_player_take` | `sub_4318C0` | … transition from the human at the AI's first tick (the type changed: `sub_4318C0`'s prologue, pl_sync) |
| `ai_player_starter` | `sub_4BC3B0`, `sub_595480` | The getting in of a car the AI drives (`sub_4BC3B0` -> `sub_595480` with 0, the vehicle of the AI's type) |
|  | `sub_4BC3B0`, `sub_595480` | … its starter armed (`sub_4BC3B0` -> `sub_595480` with 0) |
| `ai_player_to_slot` | `sub_464AE0`, `sub_47FA60` | … car the AI drives placed for a race's start (the phase's change, `sub_464AE0` -> `sub_47FA60`) |
|  | `sub_59C540` | … put as the AI's car (`sub_59C540` on the object: its engine running) |
|  | `sub_4304B0` | … onto its grid slot, stopped, waiting for the green (`sub_4304B0`: state 0) |
|  | `sub_4304B0` | The placement's AI (`sub_4304B0`) |
| `ai_player_give` | `sub_5960C0` | Its limiter as it hands over (`sub_5960C0`) |
|  | `sub_563220` | … as the game's service goes on whatever the type (`sub_563220`) |
| `ai_player_session` | `sub_47FA60`, `sub_4304B0` | Placed again (`sub_47FA60` -> `sub_4304B0` for every car) |
|  | `sub_47FA60` | … as the player's, with its setup's fuel and tyres (`sub_47FA60`) |
|  | `sub_563220` | … the tank and the tyres within the service itself (`sub_563220`) |
| `ai_player_home` | `sub_4292C0`, `sub_480D90` | … a stop with the car's scoring status not 0 (`sub_4292C0` event 6 -> `sub_480D90`) |

## `game/ai_reactions.c`

| Port | Game | Note |
|---|---|---|
| `path_chord` | `sub_5BFC60` | A waypoint's path velocity (`sub_5BFC60`) |
| `ref_time_at` | `sub_595B50` | The reference time at pos (`sub_595B50`) |
| `arm_mistake` | `sub_42D0F0`, `byte_74B4B8` | None while learning (`sub_42D0F0` tests `byte_74B4B8` first) |
|  | `sub_4304B0` | The placement's schedule (`sub_4304B0`) |
| `slip_freeze_mark` | `sub_426D90`, `0x426E68` | The 50 N lock (`sub_426D90` at `0x426E68`, at every tick of the pedals' block, before the passes of B and A and whatever the placement's second) |
|  | `sub_4304B0` | … a placement sets it to -1 (`sub_4304B0`) |
| `slip_reaction` | `sub_426D90`, `0x42711F`, `0x42735E` | … the AI's clock is at or below the deadline (`sub_426D90` at `0x42711F` and `0x42735E`: the clock of the tick compared with +0x3E6C, at or below it skips the block) |
|  | `sub_426D90`, `0x4274FF` | … next tick's prediction is the blend before its cap (`sub_426D90` at `0x4274FF`; the capped one, written after it at +0x3E7C, is read by nothing before the next tick writes that field again) |
| `wait_pedals` | `sub_4318C0`, `sub_430FC0` | A waiting car's pedals (the game's controller states 0 to 4: `sub_4318C0` calls `sub_430FC0` in place of the driving blocks, then the tick's output smoothing as for a car driving) |

## `game/ai_steps.c`

| Port | Game | Note |
|---|---|---|
| `blip_step` | `0x734018` | One step of the blips' throttle (the table of 26 values at `0x734018`) |
| `grid_throttle` | `sub_430FC0` | A car waiting in a race's lights' phase (the controller's phase 4, `sub_430FC0`; spec_drapeaux 3.6) |
|  | `sub_4844A0`, `sub_484560` | … 6), from the phase's start (the lights' launch, 3 s before the first light: `sub_4844A0`, `sub_484560`) |
|  | `sub_5952D0` | … as in any wait, neutral asked at every tick (`sub_5952D0` with 0, grid_rev) |
|  | `flt_9D4BE8` | … - while the time since the first light (the steward's `flt_9D4BE8`, so negative before it) |
|  | `sub_430FC0` | The phase reads the session's double (`sub_430FC0`, at 53 bits) |
| `grid_rev` | `sub_5952D0` | Neutral at once (`sub_5952D0` with 0, at every tick of the phase) |
| `recover_step` | `sub_42D260`, `sub_429800`, `sub_429A30`, `sub_4296F0` | The game runs the detection and the recovery (`sub_42D260`, `sub_429800`, `sub_429A30`, `sub_4296F0`) |
|  | `sub_4318C0`, `sub_42C020` | … at every tick its state machine drives the car (`sub_4318C0`: a state above 4 and `sub_42C020` driving) |
|  | `sub_429800` | … at the deadline, whether the car moved or not (`sub_429800`: 4 s at most) |
|  | `sub_429A30` | The step's flag "on the track" (0x5978, `sub_429A30` at its mode 1 test) |
| `retire_state` | `sub_42B5B0` | Retirement, at the 5 s checks (spec_stands 3.6, `sub_42B5B0` as a landmark) |
|  | `sub_4318C0`, `sub_4316E0`, `sub_42B5B0` | The checks run for every driving state above 4 (`sub_4318C0` calls `sub_4316E0`, then `sub_42B5B0`, for them all) |
|  | `sub_5A0DA0` | Vehicle Removal put out of use in the lane (stuck there 30 s, `sub_5A0DA0`) |
| `retire_check` | `sub_42B5B0`, `sub_595500` | … cut again at each of its 5 s checks (`sub_42B5B0`, `sub_595500`; the physics call applies it, spec_ai_physics 12) |
|  | `sub_42B5B0` | … it asks for the pits now (the same checks, `sub_42B5B0` as a landmark) |
| `retire_aim` | `sub_42B5B0`, `0x42B728` | (`sub_42B5B0` reads the step's latitude 0x5744 at `0x42B728`.) |
| `warn_ref` | `sub_425CC0`, `0x426C16`, `0x426CE0`, `0x426D64`, `sub_42D260`, `sub_4296F0`, `sub_429A30`, `sub_42B5B0` | … speed for a while or pointing off the track (`sub_425CC0`: the flag tested at `0x426C16` before the lane's mark and this one, branch 0 at `0x426CE0`, the mark at `0x426D64`; `sub_42D260`, `sub_4296F0`, `sub_429A30`, `sub_42B5B0`: the flag before each mark) |
|  | `sub_42D260` | … car before every controller, step_marks), the others the tick's (`sub_42D260` and the recovery and retirement steps it calls: step = 0, in the car's controller, before its passes) |
| `lane_brake_mark` | `sub_425CC0` | The lane's braking mark (the end of `sub_425CC0`, at every car's waypoint step) |
|  | `flt_9D4B70` | … under -1) and faster than the formation's speed Vf (FormationSpeedKPH, `flt_9D4B70`; strictly) |
|  | `sub_4325A0` | … 25 s (`sub_4325A0`) |
| `step_marks` | `sub_4625A0`, `sub_425CC0`, `sub_4318C0` | The waypoint step of every car before any controller (`sub_4625A0`: `sub_425CC0` for every car, then `sub_4318C0` for every car) |
|  | `sub_425CC0`, `0x426C16`, `0x426D64` | … step, the lane's braking mark and the slow car's (`sub_425CC0` at `0x426C16` to `0x426D64`) |
| `hold_for_stall` | `sub_430A90` | … approach ignores a car standing at its own stall (`sub_430A90`: a car within sqrt 3 m of its garage spot or its stall is no neighbour) |
| `approach_stall` | `sub_429D50` | Into the stall (`sub_429D50`) |
|  | `sub_429D50`, `0x42A129`, `0x42A1BB` | The stall's distance the approach keeps (0x597C, `sub_429D50` at `0x42A129` to `0x42A1BB`) |
|  | `sub_431E90` | … the stall waypoint's lane distance less the car's waypoint's (`sub_431E90`) |
|  | `sub_429D50` | … stall waypoint without a link (no stall stub: Brianza_JR), `sub_429D50` [H]: its distance D along the lane less the car's waypoint's (sub_431 … |
|  | `sub_431E90` | … distance D along the lane less the car's waypoint's (`sub_431E90`) |
|  | `sub_429D50`, `sub_431E90` | The game reads no session here (`sub_429D50`, `sub_431E90`: a race's approach is a practice's) |
|  | `sub_429D50`, `0x42A32F` | … the slot to 0 after the aim's own slot (`sub_429D50` at `0x42A32F`, spec_garage 3.6; read by the bounds, the lateral law and the steering of this tick) |
| `draft_update` | `sub_593310` | … its whole CG aimed at by the placement (`sub_593310`, physics.c) |
|  | `sub_45FA80` | … of its own counted here, its mean is 0 (the game samples every vehicle, the parked one in its garage out of every wake: `sub_45FA80`) |

## `game/ai_tick.c`

| Port | Game | Note |
|---|---|---|
| `ai_wake_mean` | `sub_595F60` | … its bot's, the wake it meets now (the vehicle's own field, `sub_595F60`) |
| `bots_room` | `sub_4304B0` | … expected speed starts at 0 with his car's AI (`sub_4304B0`: +0x5AAC) |
| `ai_call_passes_of` | `sub_5A1290` | N for the game's tick of 1/40 s (`sub_5A1290`: N = AIMinPassesPerTick passes of 1/(40 N) s, one more past AIRotationThreshold) |
| `ai_tick` | `sub_425CC0` | … clock its float, the controller's copy (+0x5838, `sub_425CC0`) |
|  | `sub_4625A0` | Eight times a second, as the game's 45th step (`sub_4625A0`) |
|  | `flt_9D4B6C` | The lane's limit Vp as the game keeps it (`flt_9D4B6C`, race_pit_vp) |
|  | `sub_425CC0`, `sub_429D50`, `sub_42C020` | … 9 Vp of state 8 (`sub_425CC0`, `sub_429D50`, `sub_42C020`) |
|  | `sub_425CC0` | … \|V\|), G from the velocity change of the tick (at every waypoint step, `sub_425CC0`: the pit lane included) |
|  | `sub_425CC0` | Only on the track (0x5978: the widths + 1 m at its waypoint; `sub_425CC0` at the human car's mark, as for an AI car's) |
|  | `sub_430FC0` | The player's car waiting (state 0, `sub_430FC0`) |
|  | `sub_42D560` | … turns green with it) the car's AI is reset (`sub_42D560`(-1), the player's car only: the field's cars wait in their garage, 13) |
|  | `sub_430FC0`, `sub_42C020` | … 1), takes the formation's mode from where it stands (`sub_430FC0`: 20, then 17 or 24 by the start, `sub_42C020`) |
|  | `sub_430FC0` | … at the car's first tick of a test day (its phase 5 from the opening, `sub_430FC0`) |
|  | `sub_430FC0` | Outside a race a car waits in its garage (state 0, `sub_430FC0`) |
|  | `sub_4316E0` | The learning car's lap first (`sub_4316E0`) |
|  | `sub_4277C0` | Pits closed by the caution (and in its state 2 the AI asks for no stop at all, `sub_4277C0`) |
|  | `sub_430FC0` | The player's car waiting (state 0, `sub_430FC0`: brake 1, throttle 0, the wheel straight) |
|  | `sub_595480` | … and an engine stopped with the AI's starter armed (the getting in with AI Controls Driver, `sub_595480` with 0) |
|  | `sub_563220`, `sub_596180` | … the crew's jacks lift the ground under its wheels (`sub_563220`, `sub_596180` as landmarks) |
|  | `sub_563220`, `sub_560670` | … time and the fuel's flow read the session's double (`sub_563220`, `sub_560670`: at 53 bits, the stop's time stored as a float) |
|  | `sub_563220` | The fuel's flow (`sub_563220`) |
|  | `sub_4316E0`, `sub_42B5B0` | … s, every car the AI drives but the player's (`sub_4316E0` -> `sub_42B5B0`: the AI's control type, a state above 4 and a current waypoint, in any session) |
|  | `sub_425CC0` | The waypoint step's passage and search (`sub_425CC0`) |
|  | `sub_4625A0` | … `sub_425CC0`) run for every car at every AI tick (`sub_4625A0`) |
|  | `sub_42C020` | Mode 7 (`sub_42C020`) |
|  | `sub_42C020` | A as the mode sets it before the traffic (`sub_42C020`) |
|  | `sub_429D50`, `sub_596240`, `sub_5952D0` | … the stop puts the gear in neutral at once (`sub_429D50` -> `sub_596240` -> `sub_5952D0`(0); the real game's recordings 035, 037 and 039: gear 0 from the row the car is set on its stall) |
|  | `sub_42D260` | … of a car alongside, for the next tick's bounds (`sub_42D260`; not the safety car) |
|  | `sub_42D260`, `sub_4318C0` | The line part of the same block (`sub_42D260`, after the traffic, the lateral law, the steering and the pedals of the tick, `sub_4318C0`) |
|  | `sub_42D260` | … the tick's (`sub_42D260`) |
|  | `sub_4217B0` | … the car's speed less what its wake takes away (`sub_4217B0`; drafting) |
|  | `sub_429D50` | … approach_stall) is the walk's own output (`sub_429D50`: throttle 0 and brake 1 among the planner's pedals) |
|  | `sub_42C020` | … from the track since it asked for the pits (`sub_42C020`, state 8) |
|  | `byte_B21C94`, `sub_426D90`, `0x426F58` | While the safety car is out (its state's first byte, `byte_B21C94`; `sub_426D90` at `0x426F58`) |
|  | `sub_4318C0`, `0x431B6C`, `sub_426D90` | Held to ceiling B as the pedals left it (`sub_4318C0` at `0x431B6C`, after `sub_426D90`) |
|  | `sub_422610` | B is lowered to the line speed Vp there (`sub_422610`) |
|  | `sub_5952D0`, `sub_4318C0` | … in a race in the second after the green (`sub_5952D0`, from the gearbox of the AI's controller `sub_4318C0`) |
|  | `sub_4441B0` | The objects advance once every car has (`sub_4441B0`) |
|  | `sub_46C6F0`, `sub_595580` | The time of each line it met (`sub_46C6F0` -> `sub_595580`) |
|  | `sub_59DD00`, `sub_5B2180` | … body scraping as its last collision pass left it (`sub_59DD00` sets it, `sub_5B2180` asks sound 39 each frame from it: spec_son 13.2) |
|  | `sub_4AA060` | and what the force feedback reads of it (`sub_4AA060` on the vehicle watched) |
|  | `sub_598D90`, `sub_59B4F0`, `sub_59B670` | … tables again, as the game builds them at once (`sub_598D90` from `sub_59B4F0` and `sub_59B670`; spec_degats_ia 1) |
|  | `sub_59E800` | … green, never while it is in a caution queue (status 10, `sub_59E800` as a landmark) |
|  | `sub_5A6E50` | … in neither list of CrashRecovery nor of Vehicle Removal (`sub_5A6E50` runs for slots 0 to 103 only, spec_replacements 8.1) |
|  | `sub_482890`, `sub_4292C0`, `sub_560290` | The pit entry's line (the trigger XPITIN, code -11 of the message PITSTOP, `sub_482890` -> event 4 of `sub_4292C0`, and `sub_560290`; out of the formation's phase) |
|  | `sub_46A5C0` | The record's byte 0x3DD9 (`sub_46A5C0`) |
|  | `sub_425CC0` | The acceleration trend the others' gap keeping reads (+0x57C8, `sub_425CC0` at each waypoint step, from the 40 Hz object) |
|  | `sub_420DE0` | … a car in a corner the gap keeping's root (`sub_420DE0`) |
|  | `sub_42B5B0`, `sub_4278F0`, `sub_5A0DA0` | … for the monitor, until Vehicle Removal records its retirement (bot_removal; `sub_42B5B0`, `sub_4278F0` and `sub_5A0DA0` as landmarks) |
|  | `sub_441ED0` | After every car's pass, the objects' own (`sub_441ED0`) |
| `remote_driving` | `sub_480F30`, `sub_5A6500` | A remote car's steering as its machine sent it, in its command (`sub_480F30`, control type 2), which its steering wheel follows (`sub_5A6500`); the safety car's too |
| `control_parked` | `sub_4318C0`, `sub_430FC0` | The safety car waiting at its place: in its controller's states 0 to 4 each tick calls `sub_430FC0`, whose steering is 0 (`sub_4318C0`) |
| `ai_net_temp_body` | `sub_480B90`, `sub_47FB20`, `sub_590CB0`, `sub_481640` | Delay Vehicle Graphics (spec_multijoueur 2, `sub_480B90`, `sub_47FB20`, `sub_590CB0`, `sub_481640`) |

## `game/ai_traffic.c`

| Port | Game | Note |
|---|---|---|
| `ai_contact` | `sub_4243C0` | An AI car touched by a car (spec_contact 16.9, `sub_4243C0` as a landmark) |
| `crash_recovery` | `sub_5A6E50` | CrashRecovery (PLR QUICK / MULTI CrashRecovery, default 3; `sub_5A6E50` as a landmark; spec_replacements 2) |
| `ai_removal_near_track` | `sub_5A0DA0` | Vehicle Removal's place (`sub_5A0DA0` as a landmark, spec_replacements 3) |
| `bot_removal` | `sub_5A0DA0` | Vehicle Removal (PLR "Vehicle Removal", 30 s; `sub_5A0DA0` as a landmark; spec_replacements 3) |
|  | `sub_467C70`, `sub_467BF0` | … is where an AI car's finish status becomes 2 (`sub_467C70`, the retirement event with the car's reason, read by `sub_467BF0`) |
| `Near.slot` | `sub_422720` | … . 4 (`sub_422720`: by distance) |
| `Near.d_prev` | `sub_430A90` | the d its slot held from its last measure (the 7 m rule, `sub_430A90`) |
| `other_wp` | `sub_4246B0` | Waypoint of another car (`sub_4246B0`) |
| `near_veh` | `sub_4251F0` | The other's own length (`sub_4251F0`: its 0x3ECC; until 23 November 2026 the port took mine) |
|  | `sub_4251F0` | … each other slot's last d (`sub_4251F0` after the opportunity: the five slots' 0x3F3C, whatever each holds now; spec_peloton2 6.3) |
| `keep_gap` | `sub_4251F0` | … elsewhere it keeps the last one (`sub_4251F0`: the running margin H - v + R, the speed taken only while it is negative) |
|  | `sub_4251F0` | … current waypoint's too when the gap closes before it (`sub_4251F0`; until 23 November 2026 the port did not test that one) |
|  | `sub_4251F0` | … keeps it in its registers up to the call (`sub_4251F0`) |
| `fade_advantage` | `sub_42B5B0` | … the remembered advantage over each opponent fades (`sub_42B5B0`) |
| `opp_place_reset` | `sub_4304B0`, `0x4308A9` | The opponent records as every placement leaves them (`sub_4304B0`, the loop at `0x4308A9`) |
| `pl_register` | `sub_425CC0`, `sub_55DA60` | The human player in the lane's register (`sub_425CC0` -> `sub_55DA60`: a car whose waypoint steps from the main loop onto the pit branch 1 is registered, and leaves it back on branch 0; the human's waypoint step runs as every car's) |
| `pl_parked_now` | `sub_4245B0`, `sub_424630` | … his point R within sqrt 3 m of either (`sub_4245B0`, `sub_424630` on his car, as for every car of the pack; a car without a pit takes the pit 0's) |
| `ro_member` | `sub_420FA0`, `sub_420F70`, `sub_422720` | The game's running order of the cars (`sub_420FA0`, `sub_420F70`; the ring `sub_422720` walks; manual, "AI: the neighbour slots, the overtaking candidate and the opportunity's cancellation") |
|  | `sub_41AEE0` | … is placed at the waypoint nearest to its place (`sub_41AEE0`) |
| `pl_parked_place` | `sub_482E80` | … his garage's spot (the AIW's, `sub_482E80` as a landmark) |
| `order_step` | `sub_420FA0` | … if the cars changed and its step of sorting (`sub_420FA0`) |
|  | `sub_420E90` | … from the car nearest to it on the lap (`sub_420E90`) |
| `ro_parked` | `sub_4245B0`, `sub_424630` | … its point R within sqrt 3 m of either (`sub_4245B0`, `sub_424630`) |
| `ro_insert` | `sub_422720` | … five slots by the horizontal distance between the places (`sub_422720`: the first slot it is nearer than, the later ones moved down by one when that one held a car; nothing past the fifth) |
| `gather_near` | `sub_422720`, `sub_430A90` | The neighbours (`sub_422720`, then `sub_430A90`'s filters) |
|  | `sub_422720` | … ahead steps on once, its car not looked at (`sub_422720`) |
|  | `sub_430A90` | … included, but at his garage's spot or his stall (`sub_430A90` reads every car's slot alike) |
| `near_geom` | `sub_430A90`, `sub_4212B0` | What each slot measures of its car (`sub_430A90`, `sub_4212B0`) |
|  | `sub_4212B0` | One expression, the differences never stored on their own (as the game's `sub_4212B0` keeps them) |
| `near_is_pl` | `sub_47FC20` | The player's car (`sub_47FC20`: the local player's vehicle, whoever drives it, the AI included) |
| `near_onroad` | `sub_420D50` | A line latitude x on the other's waypoint's road (`sub_420D50` on its waypoint: from its line point, within the road's edge on the side of x) |
| `imposed_weight` | `sub_42D9D0` | … it turns into its stall), else 0 (`sub_42D9D0`) |
| `pit_file` | `sub_430A90` | … 7 m rule on the slot's own last d (`sub_430A90`) |
|  | `sub_420D50` | On its road (`sub_420D50` on its waypoint, as on the track; until 23 November 2026 the port took 1.5 m more) |
|  | `sub_4251F0` | … followed (the gap keeping before the decision reads the slot's speed difference along my heading; the one of the file, after it, the other's speed along its waypoint, `sub_4251F0`) |
|  | `sub_42D9D0` | … of the two gaps, no opportunity, and the file (`sub_42D9D0`; until 23 November 2026 the port shut the opportunity whatever the gap across, and kept the d) |
| `CARE_GAP` | `sub_4245B0`, `sub_424630` | A car at its garage's spot or its stall (within sqrt 3 m, which the game's pack leaves out: `sub_4245B0`, `sub_424630`) |
|  | `sub_42D9D0` | … the game's own file distance (`sub_42D9D0`: v_o + d' - 7) |
| `draft_try` | `sub_425820` | The draft (`sub_425820`, spec_peloton 4.10) |
| `multi_follow` | `sub_42D9D0` | … the five slots' last measure, whatever it holds now (`sub_42D9D0`) |
| `traffic_step` | `sub_4292C0` | … the game's state 6 (event 5 of `sub_4292C0`) |
|  | `sub_42C020` | … 9 Vp all through the state 8 (`sub_42C020` case 8) |
|  | `sub_42C020` | The state 8 on the track (or without a stall, `sub_42C020` case 8) |
|  | `sub_42D9D0` | … the track's peloton too (`sub_42D9D0` runs for every car in those states, whatever its branch) |
|  | `sub_42D260` | … no partner (`sub_42D260`, every tick, after the pack; nothing reads it before the next pack) |
|  | `sub_42D9D0` | The lane's two flags of the peloton (`sub_42D9D0`) |
|  | `sub_42D9D0`, `sub_428A00` | The modes of the formations and of the caution (spec_peloton 4.2, 4.13; `sub_42D9D0`, `sub_428A00`) |
|  | `sub_430A90` | … measure and that is slower now is left out (`sub_430A90`: the slot's own d, whichever car it held then) |
|  | `sub_4304B0` | … the player's car, 500 unless the AI drove it (reset with the session, `sub_4304B0`) |
|  | `sub_42D9D0` | … own length and the mean of the two widths (`sub_42D9D0`: its 0x3ECC, 0x3ED0; until 23 November 2026 the port took mine for both) |
|  | `sub_4210F0`, `sub_430A90` | … its velocity plus its physics' acceleration (`sub_4210F0` with 1 s, `sub_430A90`) |
|  | `sub_430A90` | … measure and that is slower now is left out (`sub_430A90`: the slot's own d, whichever car it held then; until 23 November 2026 the port kept that d per car) |
|  | `sub_42D9D0` | … its speed and its distance (R.v_o, R.d; `sub_42D9D0` before the window) |
|  | `sub_42D9D0`, `0x42DC64` | … distance the step counts from the waypoint last passed (0x586C, g of the slot: from the car's point R, `sub_42D9D0` at `0x42DC64`'s neighbourhood) |
|  | `sub_47FC20` | … the player's car (whoever drives it, `sub_47FC20`) |
|  | `sub_42D9D0` | … that flag as it was, this tick's clearing too (`sub_42D9D0`; until 23 November 2026 the port set the flag first and gave no timer at its clearing) |
|  | `sub_42D9D0` | The partner under a pending caution (`sub_42D9D0`, 0x5ACC) |
|  | `sub_42D9D0` | Alongside (`sub_42D9D0`) |
|  | `sub_422D90` | … free half road on the other side x C (`sub_422D90`, until 23 November 2026 the port took 1) |
|  | `sub_42D9D0` | … with my nose behind, my partner without the approach (`sub_42D9D0`) |
|  | `sub_42D9D0`, `sub_4251F0` | … it turns into its stall), else 0 (`sub_42D9D0`, `sub_4251F0`) |
|  | `sub_42D9D0` | Candidate (`sub_42D9D0`; manual, "AI: the neighbour slots, the overtaking candidate and the opportunity's cancellation") |
|  | `sub_42D9D0`, `0x42E9CB` | … a quarter of the drag the wake takes away (`sub_42D9D0` at `0x42E9CB`; drafting) |
|  | `sub_42D9D0` | … pass, as the tick writes them before the walk (+0x3E7C, +0x3E80; `sub_42D9D0` reads them, spec_peloton 4.7 point 10) |
|  | `sub_42D9D0` | … the limit under -15 m/s or its braking point (+0x3EE0, +0x56DC; `sub_42D9D0`) |
|  | `sub_42D9D0` | … 75 (`sub_42D9D0`, spec_peloton 4.7 point 3) |
|  | `sub_42D9D0`, `sub_420D50` | … the other off its road at its predicted latitude (`sub_42D9D0`, `sub_420D50`) |
|  | `sub_42D9D0` | … other slot's last measure, whatever the slot holds now (`sub_42D9D0`; until 23 November 2026 the port looked at the neighbours of this tick already met in its loop) |
|  | `sub_42D9D0` | … the corner indicator of the last braking walk (+0x3ED8, double; `sub_42D9D0`) |
|  | `sub_42D9D0` | … or more), or 400 off both without a stall (`sub_42D9D0`) |
|  | `sub_42D9D0`, `sub_422D90` | … 6 (`sub_42D9D0`, `sub_422D90`) |

## `game/ai_walk.c`

| Port | Game | Note |
|---|---|---|
| `lateral_offsets` | `sub_429D50`, `0x42A540` | … car's offsets from its line for the braking walk (`sub_429D50` at `0x42A540`, spec_speed 7) |
| `offset_curv` | `sub_429D50`, `0x42A730`, `0x42AC2A` | … in by the larger offset, at most 30 % (`sub_429D50` at `0x42A730` and `0x42AC2A`) |
| `approach_on` | `sub_429D50`, `0x42A0F0` | The approach of the stall runs (`sub_429D50` at `0x42A0F0`: the approach flag 0x57A0 and a stall waypoint 0x56EC) |
| `drafting` | `sub_593CF0` | The drafting term (`sub_593CF0`, spec_peloton2 8.4) |
|  | `sub_429D50`, `0x42B00F` | … it off the braking walk's deceleration at every step (`sub_429D50` at `0x42B00F`, so off b too) |
|  | `sub_4217B0` | … so off b too), off the pedals' coasting band (`sub_4217B0`) |
|  | `sub_42D9D0`, `0x42E9CB` | … lines, a quarter of it off the pack's V_c (`sub_42D9D0` at `0x42E9CB`) |
| `walk_in` | `sub_4318C0`, `0x431A75` | … the game's tick writes it just before the walk (`sub_4318C0` at `0x431A75`, +0x3E7C; spec_speed 3.3 b) |
|  | `sub_429D50`, `0x429E2D` | … line whose curvatures, crest and banking the walk reads (`sub_429D50` at `0x429E2D`) |
| `plan_walk` | `sub_429D50`, `0x42A1C3` | … 6 (`sub_429D50` at `0x42A1C3`, spec_garage 10.7) |
|  | `sub_429D50`, `sub_4292C0` | No threshold with a grid slot aimed at (`sub_429D50` reads 0x57BC, not the state: the slot stays aimed when the pit exit's event turns a 25 into a 6, `sub_4292C0`) |
|  | `sub_429D50` | … 8 while the car heads for its stall (`sub_429D50`: the stall waypoint's +0x19C) |
|  | `sub_429D50`, `0x42A6BE` | … from its line point), then the corner taken in (`sub_429D50` at `0x42A6BE`) |
|  | `0x42A850` | Autocalibrate AI Mode), before the tyre use (`0x42A850`) |
|  | `sub_429D50` | The waypoint's speed event (wp_wpse 1 or 7, `sub_429D50`) |
|  | `sub_429D50` | … the special car skips that point and the marks (`sub_429D50`) |
|  | `sub_482890`, `sub_5B2910` | … `sub_429D50`), and no XPITIN line reaches it (`sub_482890` runs for the field's slots only; the safety car's branch of the XPITIN event, `sub_5B2910` and its line 12, is never reached) |
|  | `sub_429D50` | … event is read only for the walk's later points (the speed pointer +0x1C8 under its deadline +0x74, in the loop of `sub_429D50`) |
|  | `sub_429D50` | … the walk's threshold, as every later point there does (`sub_429D50` at the start point and in the walk; spec_speed 3.3 b) |
|  | `sub_429D50` | … only on the grid slot of a formation stop (0x57BC, `sub_429D50`; spec_formation_stop) |
|  | `sub_429D50`, `0x42AB60` | … then the corner taken in (`sub_429D50` at `0x42AB60`) |
|  | `sub_424570`, `sub_59A3F0`, `sub_4215B0` | … line's vertical curvature, gravity and grip of the point (`sub_424570` passes the point's +0xBC, +0xC0 and +0xCC to `sub_59A3F0`, whatever the line; the vertical curvature and gravity `sub_4215B0` returns for the line are not read) |
|  | `sub_429D50` | … first point whose limit is under the car's speed (before the lane's speed and the marks; `sub_429D50`) |
|  | `sub_429D50` | The marks of the others (not the safety car's walk: `sub_429D50` skips them for the special car) |
|  | `sub_429D50`, `0x42AE42` | A segment on a branch (`sub_429D50` at `0x42AE42`) |
|  | `sub_429D50`, `0x42B00F` | Less the drag the wake takes away (`sub_429D50` at `0x42B00F`; drafting) |
| `g_telem` | `sub_4625A0`, `0x462B52`, `sub_460E80` | … 1/40 s while the car is of type 1 (`sub_4625A0` at `0x462B52`, `sub_460E80`) |
|  | `sub_596F10`, `sub_596BA0`, `sub_596B60` | … `sub_4625A0` at `0x462B52`, `sub_460E80`), filled from the AI object (`sub_596F10`, `sub_596BA0`, `sub_596B60`) |
| `cg_waypoint` | `sub_425CC0`, `sub_593F50`, `sub_41AEE0` | … car's CG, whose geometry the step's acceleration estimate reads (`sub_425CC0` -> `sub_593F50` -> `sub_41AEE0` as landmarks) |
| `plan_speed` | `sub_429D50` | … 5 s from its last sight (`sub_429D50`: forgotten at a walk's start past its time, set again by the walk) |
|  | `sub_425CC0`, `sub_59A920` | … 0x5AAC), 0 at least (the waypoint step, `sub_425CC0`: `sub_59A920` at max(+0x5AAC, +0x57C4), stored in +0x3E9C) |
| `g_files_load` | `sub_486800`, `sub_489470` | The files as the race's loading made them (`sub_486800` in `sub_489470`) |
|  | `sub_48B200`, `sub_486690` | Nothing keeps them up before the formation (`sub_48B200` calls `sub_486690` in phase 3 only) |
|  | `sub_423C40`, `sub_468500` | … its file wherever it stands, in its garage too (`sub_423C40`, `sub_468500`) |

## `game/ai_yellow.c`

| Port | Game | Note |
|---|---|---|
| `ent_laps` | `sub_484B70` | To the tail of the queue (spec_safetycar 3.2.3, `sub_484B70` as a landmark) |
| `yel_join` | `sub_484B70` | … file in the frozen order while there is one (`sub_484B70`) |
| `yel_split` | `sub_485020` | A double-file restart (state 5, `sub_485020`) |
| `yel_pit_decision` | `sub_430E40` | The game has no queue of the pit here (`sub_430E40`) |
| `sc_ref` | `sub_482FD0` | The pits' reference of the caution cycle (`sub_482FD0` as a landmark) |
| `sc_ref_extra` | `sub_476CD0` | … a GDB key (`sub_476CD0`) |
| `line_event` | `sub_46A5C0` | … back whether it joins at this crossing or not (`sub_46A5C0` as a landmark, spec_classement) |
| `Frozen` | `sub_488180`, `sub_48A3B0`, `sub_484B70`, `sub_48A870` | FreezeOrder) and Adjust Frozen Order (spec_drapeaux_joueur 3.14; `sub_488180` state 1, `sub_48A3B0`, `sub_484B70`, `sub_48A870` as landmarks) |
| `frz_file` | `sub_484B70` | … file rebuilt in the frozen order, the counters corrected (`sub_484B70`) |
| `yel_change` | `sub_488180` | … the frozen order of the track (`sub_488180`, state 1) |
|  | `sub_42C020` | … 22 goes to mode 7 at its next tick (yel_drive, `sub_42C020`) |
| `yellow_tick` | `sub_48A3B0` | … car gone or in the pit lane leaves it (`sub_48A3B0`) |
| `yel_drive` | `sub_42C020` | Modes 21 and 22 at each tick (`sub_42C020`) |
|  | `sub_42C020` | … second file, else the inside line 7, offset 0 (`sub_42C020`) |
| `ai_player_queue_leave` | `sub_467D60`, `sub_482250` | A disqualified player leaves its queue (`sub_467D60` -> `sub_482250` as landmarks) |
| `ai_player_lap_spoil` | `sub_46B7D0` | … cut track or the pits entered outside a race: a timed lap (mark 2) is open only (1), `sub_46B7D0` / `sub_467F20`. |
|  | `sub_467F20` | … k or the pits entered outside a race: a timed lap (mark 2) is open only (1), `sub_46B7D0` / `sub_467F20`. |
| `wp_dir` | `sub_4327A0` | The point's direction (its +0xF0, `sub_4327A0` at the AIW's load) |
| `ai_blue_flag` | `sub_46B7D0` | The blue flag's look at the field (spec_penalites 3.4, `sub_46B7D0` as a landmark) |

## `game/apps.c`, `game/apps.h`, `game/apps_internal.h`

| Port | Game | Note |
|---|---|---|
| `g_up_prev` | `unk_B1DB5C` | … showroom's car is shown with on the upgrades page (the game's list at `unk_B1DB5C`) |
|  | `sub_4E86D0` | … owned) when the page comes or the car changes (`sub_4E86D0`) |
|  | `sub_4E1420` | … to it, a picked class's types to its levels (`sub_4E1420`) |
|  | `0x4D3D80` | … the tree marks those levels with " *" (near `0x4D3D80`) |
| `QUAL_N` | `sub_4C1390`, `sub_4C1330`, `sub_4CEA30` | Edit Grid's two panes (`sub_4C1390`, `sub_4C1330`, `sub_4CEA30`) |
| `apps_set_game_mode` | `dword_755B88` | The game mode is the player file's Settings Type (`dword_755B88`) |
| `g_skin_entry` | `dword_754FB0` | The menu's one current skin (`dword_754FB0`, the player file's Player Livery) |
| `QUICK_CHATS` | `sub_4C36B0` | The game has twelve boxes, one class (`sub_4C36B0`, spec_pages_osc 1.6) |
|  | `sub_4C3910`, `sub_4C3AA0`, `sub_4C3BB0` | … page's entry, kept at its exit and at Enter (`sub_4C3910`, `sub_4C3AA0`, `sub_4C3BB0`; spec_interface_restante 3.4) |
| `apps_page_shown` | `sub_50CB10` | Vcr (`sub_50CB10`) |
|  | `sub_4DF0C0` | … slider takes its value from the controller file's keys (+0x5C, `sub_4DF0C0`) |
| `vehicle_allowed` | `sub_471150` | The right to drive (`sub_471150` as a landmark) |
| `champ_opponents_bounds` | `sub_4D9BA0` | The championship's AI DRIVERS (APP_SPINBOX_CH_NUMOPPONENTS; `sub_4D9BA0` as a landmark, spec_nombre_adversaires 2.3) |
|  | `sub_5BE880` | … to Max Opponents, the picked season's own keys first (the game's lookup, `sub_5BE880`) |
| `open_mod` | `sub_4654D0` | The system's cursor waits while the mod loads (shape 1, `sub_4654D0`; spec_pc_video 9.2) |
|  | `sub_5BD200`, `sub_5BD2A0` | As the game loading a mod (`sub_5BD200`, then `sub_5BD2A0` as landmarks; PORTING "The game's random generator") |
|  | `sub_4654D0`, `sub_4636A0` | … its LanguagesDir / LanguagesFile from the rFm's ConfigOverrides first (`sub_4654D0` then `sub_4636A0`; spec_langue 1.2) |
|  | `sub_4738D0` | The multipliers (`sub_4738D0`) |
|  | `sub_474BE0` | … the player file's Vehicle File, then Auto-change Opponent List (`sub_474BE0`) |
|  | `sub_4654D0` | … into the player file's at each loading of the mod (`sub_4654D0`) |
|  | `sub_474BE0` | A new career given a starting vehicle has every class of the rFm's vehicles as both its filters (`sub_474BE0`, from 0x474E93) |
|  | `sub_4E4420` | … the rFm's Max Opponents, 19 when it has none (`sub_4E4420`, spec_menus_seance_options 6.2, C13; spec_nombre_adversaires 2.2) |
| `apps_career_seat` | `sub_4E86D0` | Entering the menus (`sub_4E86D0` as a landmark; at start and when a session is left) |
| `known_rfms` | `sub_45BD50` | … ini (`sub_45BD50` as a landmark) |
| `gal_vehicle_classes` | `sub_4786C0` | … gal files them (`sub_4786C0` with the upgrade class) |
| `load_profile` | `dword_754FB0` | The current skin is the player file's Player Livery (`dword_754FB0`) |
|  | `dword_755B88` | Settings Type (`dword_755B88`, 0 to 6, the player file's value as the game keeps it) |
|  | `sub_52C180` | … game empties the received setups' folder at its start (Game::Enter -> `sub_52C180`) |
|  | `sub_45C3B0` | … gal with the player file (`sub_45C3B0`) |
| `apps_init` | `sub_4C3BB0` | The session's chat box takes its line at Enter (`sub_4C3BB0`) |
|  | `sub_45F290` | PLR under UserData (`sub_45F290`) |
| `skin_to_plr` | `dword_754FB0`, `sub_58B0A0` | … when it changes, as the game keeps it there (`dword_754FB0`; the race's car takes it, `sub_58B0A0`) |
| `skin_settle` | `sub_4789D0` | After a change of car (`sub_4789D0`) |
| `skin_follow` | `sub_4CB7B0` | … a car of the career's garage gives its Skin= (`sub_4CB7B0`) |
| `skin_pick` | `sub_4D57C0` | A line of the skin list picked (`sub_4D57C0`) |
| `car_sheet` | `sub_4EAA70` | … vehicle sheet when the VEH gives no such key (`sub_4EAA70`) |
| `ChatLine` | `sub_4BD200` | … spec_petits_systemes 2) ---- Every line of the chat (`sub_4BD200`) |
|  | `sub_508DE0` | … each box wraps it to its width (`sub_508DE0`) |
|  | `sub_504F80` | … `sub_508DE0`) and chooses its last row (`sub_504F80`) |
|  | `dword_74FC68` | … with Autoscroll (`dword_74FC68`, on at the start) |
| `apps_chat_add` | `sub_504F80` | … the last row shown (`sub_504F80` with the flag) |
|  | `sub_4BD200` | … line of the session's chat for the chat boxes (APP_SELBOX_MULTIPLAYERCHAT, `sub_4BD200`) |
| `chat_wrap` | `sub_508DE0` | … line wrapped as `sub_508DE0` does: while what is left is wider than the box, a piece of it (255 ch … |
| `up_prev_sync` | `sub_4E86D0` | … showroom's levels set again from the car's installed ones (`sub_4E86D0`: the owned car's list, else every type at 0) |
| `season_state` | `sub_4EC820` | The season list (`sub_4EC820`) |
| `veh_description` | `sub_47D9D0` | A vehicle record's description (the record's +504, `sub_47D9D0`; spec_carriere 4.3) |
| `OPP_CLASSES` | `dword_9D4344` | … the flags AI_ONLY and NO_AI are not classes (M: the content of the game's table, `dword_9D4344`, is not established) |
| `classes_ticks` | `sub_4654D0`, `sub_4E17C0`, `sub_473FF0` | … the mode in use's), apart from the career's SinglePlayerFilter (`sub_4654D0`, `sub_4E17C0`, `sub_473FF0`) |
|  | `sub_4599B0` | … and GPRIX's back into the career at each save of it (`sub_4599B0`) |
| `classes_to_filter` | `sub_4E17C0` | The ticks became the opponents' filter (CURNT, then PRACT, QUICK and GPRIX when the page is left, `sub_4E17C0`) |
| `auto_opponents` | `sub_473FF0` | Auto-change Opponent List (player file, 1 by default; `sub_473FF0`) |
| `season_vehicle_filter` | `sub_4727F0` | The Vehicle Filter of a championship's season (`sub_4727F0`, spec_championnat 1.3, 13 No. 10) |
| `apps_ai_filter` | `sub_477AB0` | Filter add all / remove all / invert all (codes 29 to 31, `sub_477AB0`) |
| `TALENT_INFO` | `sub_4E6E40` | … install, and the block's "Driver Info" keys APP_TEXTVALUE_DRIVERSTATS shows (`sub_4E6E40`) |
| `lookups_set` | `sub_5BE880` | The lookups of the championship and the career (`sub_5BE880`) |
| `catalog_of_cch` | `sub_46D930` | … the whole path, else the file's name, without case (`sub_46D930`) |
| `apps_set_no_player` | `sub_472580` | A new weekend's field (DynMan::Init, `sub_472580`) |
|  | `sub_472580`, `byte_73476D` | … the draw does not take the player's vehicle (`sub_472580` with `byte_73476D` = 0) |
| `apps_weekend_field` | `sub_4ED5E0` | … the profile's general save writes the career (`sub_4ED5E0`, spec_championnat 7) |
|  | `sub_472580` | … the player alone (`sub_472580`, spec_seances 6.1) |
|  | `sub_472580` | Without the local player's car (the kiosk, `sub_472580`) |
|  | `sub_472580` | A new weekend's field, before the weekend is built (`sub_472580`) |
| `apps_ai_info` | `sub_46D930`, `sub_472580` | The slot's driver (`sub_46D930`, `sub_472580`) |
| `apps_career_debit` | `sub_46EE70`, `sub_467030`, `sub_467D60` | The steward's debit of a fine or a disqualification (`sub_46EE70`, called at once by `sub_467030` and `sub_467D60`) |
|  | `sub_46EE70` | A fine's or a disqualification's debit, at once (`sub_46EE70`) |
| `apps_season_name` | `dword_75288C`, `sub_5BE730` | The season of the rules' lookups (the game's `dword_75288C`, read by `sub_5BE730`; spec_seances 2) |
|  | `sub_4654D0` | … the one the menus set for the lookups (lookups_set: the championship's current season, none outside it, as the game's menus set or clear it through `sub_4654D0`) |
| `g_grid_pick` | `sub_4E3400`, `sub_45F810`, `sub_4D7830` | The monitor's row r, as rFactor writes it (spec_commissaire 2; `sub_4E3400`, `sub_45F810`, `sub_4D7830` as landmarks) |
|  | `sub_4CA710` | … the standings), the game's "right click" on a driver (`sub_4CA710`) |
| `list_geom` | `sub_508C20` | PP_Unique_Display_TrackStats is a select box too: its lines are added by the select box's `sub_508C20` (`sub_4CDBF0`); … |
|  | `sub_4CDBF0` | … its lines are added by the select box's `sub_508C20` (`sub_4CDBF0`) |
|  | `sub_5021C0` | A select box's line (`sub_5021C0`) |
|  | `sub_511EC0`, `sub_5E2E70` | … measured in its first font at the font's Scale (the cell less 2, truncated: `sub_511EC0`, `sub_5E2E70`) |
|  | `sub_508C20`, `sub_508B80` | … plus the line spacing, the first number of Caption3 (read when a line is added, `sub_508C20`; 0 by the constructor, `sub_508B80`) |
| `draw_list` | `sub_502340` | A select box's line (`sub_502340`) |
|  | `sub_508C20` | Font1, in their own colour when it gave one (none of the single-player lists does: every line their fillers add, `sub_508C20`, has no colour) |
|  | `sub_5027F0` | … x), centred on the line (`sub_5027F0`) |
| `activate_row` | `sub_4E1420` | A class package (`sub_4E1420`) |
|  | `sub_4E1420` | … the level picked, the other types as they were (`sub_4E1420`) |
|  | `sub_4E1780`, `sub_4E19F0` | … the filter is written with the career (`sub_4E1780` to `sub_4E19F0`) |
|  | `sub_4D7150` | … on a row waits for the input in POPUP_CONTROL_SET (`sub_4D7150`) |
|  | `sub_4CEAD0` | A double click (`sub_4CEAD0`, the system's 500 ms) |
| `studio_place` | `sub_50B2D0` | The time of a point of the timeline (`sub_50B2D0`) |
|  | `sub_50B5A0` | … `sub_50B2D0`) or of its pointer (`sub_50B5A0`) |
| `studio_draw_timeline` | `sub_50B0B0` | The timeline (`sub_50B0B0`) |
|  | `sub_541B30` | Each box shows the clip's picture (a target the size of the box where the scene is drawn with the clip's camera, `sub_541B30`, race_studio_thumb) |
| `studio_draw_pointer` | `sub_50B470` | The pointer (`sub_50B470`) |
| `apps_right_press` | `sub_4C1130` | … the session's grid (APP_UNIQUE_SELBOX_RACEGRID and its kinds, `sub_4C1130`) |
|  | `sub_4E0600` | … profile's name at the top of the MAIN layer (APP_TEXTVALUE_PROFILENAME, `sub_4E0600`) |
|  | `sub_50B380`, `sub_50B670` | The time placed as by a release, then Split (`sub_50B380`, `sub_50B670`) |
| `apps_wheel` | `sub_503D50` | … apps_scroll), a scroll box 32 units (`sub_503D50` as a landmark) |
| `series_refresh` | `sub_4654D0` | Nothing when the rFm is the one open (the game, `sub_4654D0`: the same rFm reloads nothing) |
|  | `sub_4654D0`, `sub_464E80` | … reads again at a change of rFm, the talents (*.rcd under DriversDir, `sub_4654D0` -> `sub_464E80`) |
|  | `sub_4D5CE0`, `sub_4E5C10` | … `sub_464E80`), and the flags' folder, read at each picture (OptionsFlags, `sub_4D5CE0`, `sub_4E5C10`) |
| `spin_texts` | `sub_4DACA0` | … writes its kept preset again at every such frame (`sub_4DACA0`, Auto by its rule from Config.ini) |
| `spin_relooked` | `sub_509270` | … is translated, whole, before it is measured and drawn (its byte +0x34D, set by the spinners' base `sub_509270`) |
|  | `sub_4C0270` | (its byte +0x34D, set by the spinners' base `sub_509270`), except the garage's spinners of `sub_4C0270` (all but the corners' FL/FR/RL/RR and SYMMETRIC) and the seat's two ( … |
|  | `sub_4C4970` | … the corners' FL/FR/RL/RR and SYMMETRIC) and the seat's two (`sub_4C4970`) |
| `SliderState` | `sub_506F90`, `sub_500280`, `sub_5001F0`, `sub_4FDD00`, `sub_502120`, `sub_500350` | ---- sliders (Generic_Slider and its classes: `sub_506F90`, `sub_500280`, `sub_5001F0`, `sub_4FDD00`, `sub_502120`, `sub_500350`; spec_pages_osc 1.5) |
|  | `sub_4C0010`, `sub_4C0110`, `sub_4C00D0` | … the press, at each arrow and at the release (`sub_4C0010`, `sub_4C0110`, `sub_4C00D0`) |
| `slider_follow` | `sub_5020C0` | The cursor's x taken by a held thumb (`sub_5020C0`) |
| `slider_garage_apply` | `sub_5B8C10` | … garage's basic slider gives its value to the garage (`sub_5B8C10`: every basic setting computed again) |
| `slider_press` | `sub_502120`, `sub_4C0010` | A press inside the widget (`sub_502120`; the garage's `sub_4C0010`) |
| `slider_release` | `sub_4FDDB0`, `sub_4C00D0` | The release (`sub_4FDDB0`; the garage's `sub_4C00D0`: its value given to the garage) |
| `slider_page_shown` | `sub_4FDCC0` | The page shown (+0xA0, `sub_4FDCC0`) |
|  | `sub_4E22C0` | … the garage's value read again (`sub_4E22C0`) |
| `draw_slider` | `sub_4DF100` | The strength slider's refresh, each frame it is shown (`sub_4DF100`) |
|  | `sub_4BFF80` | … ub_4BFF80: while the setup is custom, "Custom", the thumb hidden (+0x130) and t … |
|  | `sub_4C0010` | … 5 (`sub_4C0010`) |
|  | `sub_506F90` | … the value's share of the whole widget, less 2 (`sub_506F90`) |
| `text_box_pointer` | `sub_502B60` | The game's mouse on a text box (`sub_502B60` each frame while held) |
| `career_race_start` | `sub_4711E0` | A race begins (`sub_4711E0`, Steward::Restart) |
| `career_session_close` | `sub_474690` | A session closes (`sub_474690`) |
|  | `sub_46EE20` | … then the gains of the player's timed laps (`sub_46EE20`: 0.15 x the AIW's lap time each) |
|  | `sub_467D60` | … lap time each) and the debits of his disqualifications (`sub_467D60`: 2 % of the credits, at least of 5 000) |
|  | `flt_74B658` | … x the AIW's reference lap time of its crossing (+0x1B8, `flt_74B658`) |
| `season_prepare` | `sub_471120`, `sub_470F30` | Prepare the current race (`sub_471120` -> `sub_470F30`) |
|  | `sub_453EB0` | The player drives the season's vehicle (`sub_453EB0`) |
|  | `sub_46D930` | … the entries their controls (`sub_46D930`) |
| `apps_champ_grid` | `sub_46D930` | The championship's grid (`sub_46D930`: grid = CurrentGridPosition + 1) |
| `apps_season_grid` | `sub_470B20` | Starting Pos 105, "Selected Season" (`sub_470B20`, spec_reglages E.1) |
| `champ_next_session` | `sub_4BCA80`, `sub_4647E0` | Next Session in a championship (`sub_4BCA80`, `sub_4647E0`) |
|  | `sub_472E30` | … for each session skipped and one for the move (`sub_472E30`) |
|  | `sub_4647E0`, `sub_4596C0` | The qualifying's gain, in every mode (`sub_4647E0` -> `sub_4596C0`) |
| `apps_champ_leave` | `sub_4BDA30` | Leaving a session of the championship (`sub_4BDA30`) |
|  | `sub_4BCBC0` | … still running has the race simulated, the race carried (`sub_4BCBC0`: with the mark, then always by the advance) |
|  | `sub_4BCD20`, `sub_4BD900` | TotalChampionships, windrivers), winconstructors, the next track and its video (`sub_4BCD20`, `sub_4BD900`) |
|  | `sub_45C3B0` | … session, the player file and the career are saved (`sub_45C3B0`) |
|  | `sub_481980` | MetersDriven (DynMan::Post, `sub_481980`) |
| `g_stand_rows` | `sub_4E6A60` | … drivers' standings of CAREER_PAGE_ONE and CAREER NEXT RACE STANDINGS (59 and 68, `sub_4E6A60`(1)) |
| `season_status_text` | `sub_4C8EB0` | CAREER_PAGE_ONE's season status (`sub_4C8EB0`) |
| `apps_draw` | `sub_4E86D0` | … back shows the car with its installed levels again (`sub_4E86D0`) |
|  | `sub_4EEC30`, `sub_4D1500` | The team's background (class 265, `sub_4EEC30`; its loader `sub_4D1500`, entry +0xA0) |
|  | `sub_506E90` | … jpg of the menus' pictures, at its own size (`sub_506E90`) |
|  | `sub_4FD9D0` | The toggles (their common method `sub_4FD9D0`, entry +0xA4 of four classes) |
|  | `dword_74FC68`, `sub_4E1F50` | … the chat box's Autoscroll (`dword_74FC68`, `sub_4E1F50`) |
|  | `dword_AB917C`, `sub_4CCEE0` | … `dword_74FC68`, `sub_4E1F50`), Relevant Setups Only, the owned teams only (`dword_AB917C`, `sub_4CCEE0`) |
|  | `sub_4DDBE0` | "No Games Available" (`sub_4DDBE0`'s texts) |
|  | `sub_4C9310` | … ub_4C9310: the class of the owned vehicle as its installed upgrades make it, "V … |
|  | `sub_4C9430` | … capitals under the dictionary's locale, then through the dictionary (`sub_4C9430`) |
|  | `sub_4E05E0` | Its first drawing (+0xA0, `sub_4E05E0`) |
|  | `sub_4E06B0` | P) Name" with its place in the session (`sub_4E06B0`, spec_pages_osc 5 T2) |
|  | `sub_4C96A0` | The monitor (`sub_4C96A0`) |
|  | `sub_4E06B0` | The game's texts (`sub_4E06B0`, spec_pages_osc 5 T2) |
|  | `sub_481B70` | Rounded to the nearest (the FPU's fistp, `sub_481B70`) |
|  | `sub_4E06B0`, `sub_44A730` | The followed car's timing at the replay time (`sub_4E06B0` with `sub_44A730`, from the timing lines of the file) |
|  | `sub_4E06B0` | The followed car's upgrade code (`sub_4E06B0`) |
|  | `sub_4C94A0` | PRIVATE)", each part translated (`sub_4C94A0`) |
|  | `sub_4CA710` | "SECTORS" while the list shows a driver's laps (`sub_4CA710`) |
|  | `sub_508C20` | A list of lines (the vertical tyre temperatures, `sub_508C20`) |
|  | `sub_506E90` | Over the frame (`sub_506E90`) |
|  | `sub_4DE920`, `sub_4FD1A0` | … without two pairs, the frame only (`sub_4DE920`, `sub_4FD1A0`: the widget's own pairs first, which the port does not keep: none in UI.OSC) |
| `apps_click` | `sub_502120` | … a press (`sub_502120`) |
|  | `sub_50B2D0`, `sub_50B5A0` | The release on the timeline places the time (`sub_50B2D0`, `sub_50B5A0`) |
|  | `sub_4CEF70` | … the warning page, the sale waits for its OK (`sub_4CEF70`) |
|  | `sub_4C1990` | The button of a full-screen video (`sub_4C1990`, spec_pc_video 9.15) |
|  | `sub_4E3B50` | LOAD CIRCUIT (`sub_4E3B50`) |
|  | `sub_4E3B50` | With a G27, the game's devices made again first (`sub_4E3B50`) |
|  | `sub_4C31D0` | Load (`sub_4C31D0`) |
| `replay_button` | `sub_50A990` | … the studio's APP_BUTTON_RF_* (`sub_50A990`) |
|  | `sub_4C2F30` | … `sub_50A990`) on the playback, the older APP_BUTTON_REPLAY* (`sub_4C2F30`) |
|  | `sub_4CF660` | Accept of DELETE REPLAY (`sub_4CF660`) |
|  | `sub_4C2F30` | … a file's studio its camera becomes the current clip's (`sub_4C2F30` case 194) |
| `apps_mp_team_select` | `sub_4E3B50` | SELECT with the series' vehicles, or NO_PLAYER_CARS_PAGE without any (`sub_4E3B50`, spec_multijoueur 3.5) |
| `qual_move` | `sub_4C1330`, `sub_4CEA30` | A double click's move (`sub_4C1330` then `sub_4CEA30`) |
| `mp_button` | `sub_4C2300`, `sub_535950` | Refresh (`sub_4C2300` -> `sub_535950`) |
|  | `sub_535BD0` | the list's columns (`sub_535BD0` through code 0 to 4: name, ping, circuit, players, the series) |
|  | `sub_529A30` | the network settings' Hosting Test (`sub_529A30`) |
|  | `sub_4BE390` | … its monitor, as the game's JOIN tab does then (`sub_4BE390` case 10, spec_multijoueur 8.8.1) |
|  | `sub_4C2540` | The vote page's Setup (`sub_4C2540` code 167) |
|  | `sub_4C2540` | The game's Request Replay (`sub_4C2540` code 166) |
| `apps_button` | `sub_4CEEB0` | Ok of NAME CONTROLLER (`sub_4CEEB0`) |
|  | `sub_4CEF70` | CAREER_VEHICLE_IN_ACTIVE_SEASON's OK (`sub_4CEF70` type 122) |
|  | `sub_471110` | … player drives the vehicle is removed from the career (`sub_471110`) |
|  | `sub_4C1890`, `sub_4BB5A0` | NEXT RACE (`sub_4C1890` -> `sub_4BB5A0`) |
|  | `sub_4EC550` | Create (`sub_4EC550`) |
|  | `sub_471FE0`, `sub_471B20` | The opponents drawn once (`sub_471FE0` -> `sub_471B20`) |
|  | `sub_4727F0` | … among the season's Vehicle Filter, the season's vehicle taken (`sub_4727F0`) |
|  | `sub_4EC550` | Resume (`sub_4EC550` type 124) |
| `apps_exit_save` | `sub_4ED5E0` | … the profile's general save writes the career (`sub_4ED5E0`, spec_championnat 7) |
| `apps_widget_state` | `sub_4D8880`, `sub_4C1A80` | … and Rename are hidden without a file to pick (`sub_4D8880`, `sub_4C1A80`) |
|  | `sub_4C3270` | RENAME REPLAY's Accept also without a typed name (`sub_4C3270`) |
|  | `sub_4C15A0` | Ok is hidden while the name is empty (`sub_4C15A0`) |
|  | `sub_4C2A10` | … shown in the menus only, not with a session (`sub_4C2A10`) |
|  | `sub_4D8370`, `sub_4D8A00`, `sub_4E3D20`, `sub_4D8DB0`, `sub_4D9110` | The session's buttons (spec_menus_seance_options 2.6; updates `sub_4D8370`, `sub_4D8A00`, `sub_4E3D20`, `sub_4D8DB0`, `sub_4D9110` and those of Restart Race / Weekend as landmarks) |
|  | `sub_4C3430` | Edit Grid (`sub_4C3430`) |
|  | `sub_4C1540` | Accept once the left pane is empty (`sub_4C1540`) |
|  | `sub_4C1810` | … greyed while the name is empty (`sub_4C1810`) |
|  | `sub_4CF510` | CAREER_SEASON_SELECT (`sub_4CF510`) |
|  | `sub_4CF600` | NEXT RACE (`sub_4CF600`, each frame) |
|  | `sub_4CF2A0` | VEHICLE_PAGE and its tabs (`sub_4CF2A0`) |
| `apps_pointer` | `sub_502120` | … the press (`sub_502120`) |
|  | `sub_5021A0` | … `sub_502120`), the thumb following the cursor while held (`sub_5021A0`) |
|  | `sub_4FDDB0` | … `sub_5021A0`), the release (`sub_4FDDB0`) |
| `apps_frame` | `sub_4D6980` | The showroom's career overlay (`sub_4D6980`) |
|  | `unk_B1DB5C` | … upgrades page the showroom shows the levels picked there (the game's list at `unk_B1DB5C`) |
| `apps_upgrade_levels` | `sub_52C6E0`, `sub_530560`, `sub_480A90` | … its slot's record, whose code is the ready message's (`sub_52C6E0`, `sub_530560` -> `sub_480A90`) |
| `apps_net_ready_code` | `sub_52C6E0` | … ub_52C6E0: no owned record, no levels (the code stays zero); … |
|  | `sub_585CE0` | … else its installed levels packed (`sub_585CE0` on the owned record) |
|  | `sub_52C6E0` | The upgrade code of the multiplayer's ready message (`sub_52C6E0`, spec_multijoueur 9.4) |
| `apps_first_start` | `sub_4EA230` | … the menus open FIRST_PROFILE_PAGE (`sub_4EA230`) |
| `apps_replay_upgrade_codes` | `sub_480A90` | … the levels of the upgrade codes their entries record (`sub_480A90`; phys_set_upgrade_code) |
| `apps_get_game_mode` | `dword_755B88` | The game mode the menus last gave (`dword_755B88`: 1 Testing, 2 Quick Race, 3 Race Weekend, 4 championship, 6 replay) |

## `game/apps_replay.c`

| Port | Game | Note |
|---|---|---|
| `g_rf_code` | `sub_480A90` | each entry's upgrade code (`sub_480A90`) |
| `studio_button` | `sub_50A990`, `sub_50C850`, `sub_50CBD0`, `sub_50C950` | The studio's buttons on a file played (`sub_50A990`, `sub_50C850`, `sub_50CBD0`, `sub_50C950`) |
|  | `sub_50CBD0` | Save (`sub_50CBD0`) |
|  | `sub_50C950` | Save As (`sub_50C950`) |
| `g_rp_overwrite` | `sub_4D0240` | RENAME REPLAY's Accept (`sub_4D0240`, spec_menus_seance_options 5.3) |

## `game/apps_lists.c`

| Port | Game | Note |
|---|---|---|
| `odometer_text` | `sub_4EAA70` | The vehicle sheet's odometer (`sub_4EAA70`) |
| `rows_career_stats` | `sub_4EF550`, `sub_4C0590`, `sub_4E2C50`, `sub_4C0610` | APP_UNIQUE_DISPLAY_CAREERSTATS (`sub_4EF550` case 2, `sub_4C0590`; its labels `sub_4E2C50`, its rows `sub_4C0610`) |
| `template_value` | `sub_4EAA70` | … ub_4EAA70 |
| `up_row_text` | `0x4D3D80` | A tree line's state (near `0x4D3D80`) |
| `build_upgrades` | `sub_4E7650` | "CLASS PACKAGES" first, a class a line (`sub_4E7650`) |
| `lap_row` | `sub_4D7C40` | The pinned driver's lap table (`sub_4D7C40`) |
|  | `sub_4C0EE0` | The game also works out the lap's average speed (OfficialMeters of the GDB, `sub_4C0EE0`, over the time) |
| `monitor_row` | `sub_4E3400` | The laps column (`sub_4E3400`) |
|  | `sub_45F810` | "DQ" and the reasons through the dictionary (`sub_45F810`) |
| `build_rows` | `sub_4D2270` | The game's line (`sub_4D2270`, class 55) |
|  | `sub_5BD6C0` | … the vehicle's price with a comma every three digits (`sub_5BD6C0`) |
|  | `sub_4D5710` | … no row without entries (`sub_4D5710`) |
|  | `sub_4D7C40` | … the standings again (`sub_4D7C40`) |
|  | `sub_4E3400` | The grey icon (`sub_4E3400`) |
|  | `sub_4EC820` | " through the dictionary (`sub_4EC820`) |
|  | `sub_4E6E40` | APP_TEXTVALUE_DRIVERSTATS (`sub_4E6E40`, no gizmo of the installed UI.OSC: for a mod's) |
|  | `sub_4E1420`, `sub_4CC710` | A class package (`sub_4E1420`, then `sub_4CC710`) |
|  | `sub_4CC710` | … ub_4CC710: "Price: <price>", an empty line, "Description: <text>", an empty lin … |
|  | `sub_4E1420` | … type's level above 1 is the level below it (`sub_4E1420`) |
|  | `dword_AB9188` | " whenever the level has one (`dword_AB9188` not 0: Shift Street's -1 too) |
|  | `sub_4D5A60` | The current entry (`sub_4D5A60`) |
|  | `sub_4C1430` | Edit Grid's panes (`sub_4C1430`) |
| `scroll_family` | `sub_5096D0` | The class draws as a scroll box (Generic_ScrollBox and its classes, drawn by `sub_5096D0`: the thumb is frame 5 between Offset_Pair 6 and 7, the items' frames 6 and up) |
|  | `sub_4FE940`, `sub_5027F0` | … 6 and up) rather than as a select box (Generic_SelectBox and its classes, `sub_4FE940` / `sub_5027F0`: the thumb is frame 3 under Offset_Pair 0, frame 4 under the chosen and hovered lines) |
|  | `sub_5096D0` | Read from the factories' tables (spec_interface_restante 6, which counted the track tree among the select boxes: its table draws with `sub_5096D0`, as the vehicle and upgrade trees and the opponents' filter) |

## `game/apps_field.c`

| Port | Game | Note |
|---|---|---|
| `filter_count` | `sub_47C580` | The vehicles of the rFm a filter takes (`sub_47C580`, mode 4: no unlock test, AI_ONLY and NO_AI cars kept) |
| `career_filters_loaded` | `sub_4654D0` | After a career's loading, as the game (`sub_4654D0`, from 0x465F4E: the career's filters into the player file's, then each mode's taking no vehicle replaced by `dword_9D4348`) |
|  | `sub_47C090`, `sub_47C580` | … every class (`sub_47C090`'s list), a filter taking no vehicle (`sub_47C580` mode 4) |
|  | `sub_4599B0` | The game's next save of the career copies GPRIX's and MULTI's into its two filters (`sub_4599B0`) |
| `car_in_pool` | `sub_47C580` | The possible opponents (`sub_47C580`, mode 1) |
| `g_field` | `sub_471B20` | … the draw (`sub_471B20`, spec_carriere 4) |
|  | `sub_46D930` | … .A-1 with their drivers (`sub_46D930`, spec_championnat 2.2) |
| `draw_caps` | `sub_471B20` | Max Vehicles Per Class of the event's GDB (`sub_471B20`) |
| `mode_opponents` | `sub_45C070` | Outside a championship the field (the game's Value, `sub_45C070`) |
|  | `sub_476CD0` | … held to 1 and to the event's Max Vehicles (its block of the track's GDB, `sub_476CD0`; 104 without the key) |
| `field_from_season` | `sub_46D930` | The season's entries as the field (`sub_46D930`) |
| `field_add_one` | `sub_4D8E70` | Add AI (`sub_4D8E70`) |
| `safety_car_vehicle` | `sub_4709A0` | The safety car: the rFm's `SafetyCar` (`safetycar.veh` without it) among the mod's own list, else that list's first VEH (`sub_4709A0`; spec_safetycar 3.3.1) |
|  | `sub_5A71A0`, `sub_4809D0`, `sub_5BE880` | … the field's own list, race cars included (the AI's loader takes its cars from it by the index `sub_4809D0` keeps at +0x5D30, `sub_5A71A0`); the key through the rules' lookup, GDB event, season, root (`sub_5BE880`; the port: the root's) |

## `game/apps_career.c`

| Port | Game | Note |
|---|---|---|
| `season_takes` | `sub_4EC320` | An owned vehicle that a season's Vehicle Filter takes (`sub_4EC320`, M) |
| `g_stats` | `sub_4CDBF0` | BASICPROFILEPAGE's statistics (`sub_4CDBF0`) |
| `stats_cb` | `sub_4CDBF0`, `sub_476CD0` | The track's name as the page shows it (`sub_4CDBF0` through `sub_476CD0` on the rFm's tracks) |
|  | `sub_4CDBF0` | " and each heading through the dictionary (`sub_4CDBF0`) |
| `pay_pair` | `sub_4712D0` | The mode's pair (`sub_4712D0`) |
| `car_force` | `sub_4713E0` | A car's strength (`sub_4713E0`) |
| `race_gain` | `sub_4721B0` | The race's gain (`sub_4721B0`) |
| `qual_gain` | `sub_472050` | The qualifying's gain (`sub_472050`) |
| `reward_season` | `sub_472320` | The season's reward (`sub_472320`) |
| `career_race_end` | `sub_471260` | A race arrives (`sub_471260`) |
| `career_key` | `sub_4738D0` | The multipliers of the career loaded (`sub_4738D0`) |
| `veh_team_cb` | `sub_46DA30` | The Team of a season entry's VEH (`sub_46DA30`, +0x78) |
| `champ_carry` | `sub_4596C0`, `sub_472A10` | What the session carries to the season (`sub_4596C0` -> `sub_472A10`) |
|  | `sub_472A10`, `sub_472320` | … the season's reward (`sub_472A10` -> `sub_472320`) |

## `game/apps_mp.c`

| Port | Game | Note |
|---|---|---|
| `has_word_ci` | `sub_4C3BB0` | The chat box's text at Enter (TEXTINPUT_MULTI_CHATINPUT, `sub_4C3BB0`) |
| `chat_cheat` | `sub_4C3BB0` | The career's three words (`sub_4C3BB0`: compared letter by letter, the whole text) |
|  | `sub_60DBF0`, `sub_474570` | … the mod whose classes name neither AI_ONLY nor PACECAR (without case, `sub_60DBF0`; `sub_474570`, the career's purchase) |
| `qual_fill` | `sub_4C1390` | … the host's own car first), the right one emptied (`sub_4C1390`, at the page's entry) |
| `qual_enact` | `sub_4C1550` | Accept (`sub_4C1550`) |
|  | `sub_522420` | … race_grid_set), and the server notes the edit (its "New client joined after qualifying positions were manually edited" warning, `sub_522420`) |
| `apps_mp_setting_text` | `sub_4E0DB0` | The client's RACE SETTINGS texts (APP_TextValue_MPSetting_*, `sub_4E0DB0`; spec_multijoueur 3.9) |
| `aid_level_text` | `sub_4DD640`, `sub_4E0DB0` | An allowed level's words, the rules page's own (`sub_4DD640`, `sub_4E0DB0`) |
| `race_length_text` | `sub_4E0DB0` | The race's length in laps and time (`sub_4E0DB0`) |
| `race_start_text` | `sub_4E0DB0` | The race's start time in 12 hours (`sub_4E0DB0`) |
| `apps_mp_lobby_aid` | `sub_4C4B60`, `sub_501A30` | The list's read-only check boxes of the server picked (`sub_4C4B60`, the box's state `sub_501A30`) |

## `game/apps_widgets.c`

| Port | Game | Note |
|---|---|---|
| `profile_spin_text` | `sub_4D5590` | The vehicle record's description (`sub_4D5590`, the record's +504, the field the vehicle list shows) |
|  | `sub_4C5530` | … profile's name as it is stored, its case kept (`sub_4C5530` through +0xC4: "xfg" in the real game, 21 November 2026 capture) |
|  | `sub_4E5700` | … of the list the box drops are in capitals (`sub_4E5700`) |
| `profile_spin_step` | `sub_4DE7C0` | … or previous PLR of the list, in a loop (`sub_4DE7C0`) |
| `GearCol` | `sub_4FE940` | Beside the spinners the theme's own select box bar ("select box small": the column of its picture between its arrows, Offset_Pairs 0 and 1 its track, frame 3 its thumb; `sub_4FE940` as the landmark of its look) |
| `spin_caption` | `0x4FFA20` | A spinner's caption (the spinners' draw, `0x4FFA20`, shared by every spin box and drop-down spin box) |
|  | `sub_4FF620` | … says when it is exactly "l", "r" or "c" (`sub_4FF620`, without case) |
|  | `sub_509270` | … `sub_4FF620`, without case), right otherwise (the constructor's 1, `sub_509270`; every spinner of UI.OSC) |
|  | `sub_4C0270` | … sits in the box of pairs 0 and 1 (the garage's, `sub_4C0270`: its mode 0) |
| `pair_x` | `sub_4FD0C0`, `sub_4FD130` | … the widget's position plus the pair), -1 without it (`sub_4FD0C0`, `sub_4FD130`) |
| `slider_write` | `sub_4FDD00`, `sub_5001F0`, `sub_4C7480`, `sub_4C73E0` | The value written from the pixel (`sub_4FDD00` then `sub_5001F0`; the Exaggerate Yaw class's `sub_4C7480` then its notch, `sub_4C73E0`) |
| `slider_refresh` | `sub_500280` | The frame's refresh (+0xA4, `sub_500280`) |
| `slider_arrow` | `sub_500350`, `sub_4C0110` | An arrow (`sub_500350`; the garage's `sub_4C0110`) |
| `TEXTBOX_LINES` | `sub_509100`, `sub_4FE9B0`, `sub_5064E0`, `sub_502950`, `sub_502B60` | ---- Generic_Text_Box (`sub_509100`; its lines `sub_4FE9B0` then `sub_5064E0`, its drawing `sub_502950`, its drag `sub_502B60`; spec_pages_osc 1.4) |

## `game/apps_draw.c`

| Port | Game | Note |
|---|---|---|
| `draw_caption` | `sub_508B10` | … a text widget's (the APP_TextValue_* classes are built on Generic_Text_Align_Left, `sub_508B10` with 1) |
| `value_relooked` | `sub_508B10`, `sub_4ED300` | … the mark its class's constructor sets (`sub_508B10`, +0x12C; spec_langue 5); the server list's APP_TextValues_MPInfo_* class too (`sub_4ED300`) |
| `picture_file` | `sub_4C6870` | … tga (`sub_4C6870`; without the file the game shows DFCarIcon.bmp, a picture this installation does not have) |
|  | `sub_4D1500` | … jpg (`sub_4D1500`: the VEH's folder, then the record's Manufacturer, +632, then "MainBK.jpg"; none installed) |
| `draw_mp_text` | `sub_4C8AD0` | The server picked's texts of the list (APP_TextValues_MPInfo_*, `sub_4C8AD0`) |
| `draw_mp_setting` | `sub_4E0DB0` | The RACE SETTINGS rows ("spinner blank gizmo client MP", `sub_4E0DB0`) |

## `game/apps_input.c`

| Port | Game | Note |
|---|---|---|
| `profile_button` | `sub_4EB2B0` | … of PROFILE ADD and FIRST_PROFILE_PAGE creates the profile typed (`sub_4EB2B0`) |
|  | `sub_4D0B20` | … ub_4D0B20: the name is taken (compared without case). |
|  | `sub_45C600` | … controllers plugged in, a G25's or a G27's own (`sub_45C600`) |
|  | `sub_459800` | … for the new profile, DISPLAY made Ultra unless Custom (`sub_459800`) |
| `can_buy_vehicle` | `sub_46E860`, `sub_46F830`, `sub_46E880`, `sub_46FA70`, `sub_46E910` | … of the vehicle and upgrade buttons, without their action (`sub_46E860`, `sub_46F830`, `sub_46E880`, `sub_46FA70`, `sub_46E910` as landmarks) |
| `upgrade_test` | `sub_4CF2A0` | … a class package's own (`sub_4CF2A0`) |
| `box_place` | `sub_503730`, `sub_503A40`, `sub_500FA0` | A scroll box under the game's mouse (`sub_503730`, `sub_503A40`, `sub_500FA0` as landmarks; spec_pc_video 9.8.11) |
| `box_pointer` | `sub_4D3950` | … show, as many as the box holds less one (`sub_4D3950`) |
| `list_pointer` | `sub_4FE5D0` | The game keeps the thumb at the nearest pixel (`sub_4FE5D0`) |
|  | `sub_4FE660` | … line at that height, kept among the lines shown (`sub_4FE660`) |
| `spinner_pointer` | `sub_4E8B00` | … at the release, where the button is let go (`sub_4E8B00`) |
| `g_drag_name` | `sub_4C2D70` | … held on the setups' list (the first frame held, its +0x3C, `sub_4C2D70`) |
|  | `sub_4CFD90` | … let go over a folder of the folders' list (`sub_4CFD90`) |
|  | `sub_4CF9B0` | … `sub_4CFD90`), Load (`sub_4CF9B0`) |
|  | `sub_4D0010` | … `sub_4CF9B0`), Delete (`sub_4D0010`) |
|  | `sub_4D01F0` | … `sub_4D0010`) or Assign (`sub_4D01F0`) |
| `apps_widget_state` | `sub_4D9110`, `sub_525DD0` | The monitor's Next Session, Boot and Add AI on the multiplayer's server (`sub_4D9110`; Add AI's room `sub_525DD0` with 1) |

## `game/audio.c`, `game/audio.h`

| Port | Game | Note |
|---|---|---|
| `AUDIO_VOICES` | `sub_548060`, `sub_54A140` | DIG_MIXER_CHANNELS, 64 by default), which the game never changes (it sets only two other preferences, `sub_548060`, `sub_54A140`; spec_finitions_pc 4.2) |

## `game/camera.c`, `game/camera.h`

| Port | Game | Note |
|---|---|---|
| `rearm` | `sub_435FA0` | … ub_435FA0: bounds kept (lo at least 0; … |
| `camera.h` | `sub_43C210`, `sub_435FA0` | … the game's automatic director (spec_cameras 1.10; `sub_43C210`, `sub_435FA0` as landmarks) |
| `camera_director_arm` | `sub_435F10` | The camera manager's modes the director compares (`sub_435F10`) |

## `game/career.c`, `game/career.h`

| Port | Game | Note |
|---|---|---|
| `class_max_score` | `sub_585C00` | A class's MaxScoreForClass, else the Prices of its AIList (`sub_585C00`) |
| `upgrades_class` | `sub_4760F0` | The last element of the VEH's Category (`sub_4760F0`: the game keeps "Category,Team" and takes the element before the last comma) |
|  | `sub_4C9310`, `sub_476190` | "Class as configured" of a vehicle (APP_TEXTVALUE_CARCLASS, `sub_4C9310` -> `sub_476190`) |
| `round_money` | `sub_433340` | The game's conversion (`sub_433340`, spec_carriere 2.1) |
| `add_owned` | `sub_474570` | The smallest ID >= 0 no owned vehicle uses (`sub_474570`, spec_carriere 2.10) |
| `grant_starting_vehicles` | `sub_474BE0` | … file of a known vehicle stays in the draw (`sub_474BE0`) |
| `entry_reset` | `sub_46D8D0` | An entry reset (`sub_46D8D0`) |
| `new_season` | `sub_470D60` | A new season (the game's constructor `sub_470D60`) |
| `season_remove` | `sub_470350` | … season at rank i taken out of the list (`sub_470350`) |
| `CCH_LINE_MAX` | `sub_475150`, `sub_60AC00`, `sub_609CB0` | The career file read a line of 767 bytes at most, CR and LF counted (spec_petits_systemes 5.4) |
|  | `sub_60A1E0`, `sub_60A000`, `sub_60FD90` | … opened in binary, its plain path (header key 0), a reader of bytes that stops after the LF |
| `parse_career` | `sub_60AE60`, `sub_475150`, `sub_46DB00` | A cut's empty line: among the career's keys the reading ends; a season's block closes |
| `entry_norm` | `sub_60AE60` | … an entry block as the game's reader sees it (`sub_60AE60`, spec_championnat 13 No. 2) |
| `entry_line` | `sub_46D490` | One line of a [PLAYER] / [OPPONENTnn] block (`sub_46D490`) |
| `career_number` | `sub_5BD740` | … ub_5BD740 (and `sub_5BD6C0` with the thousands): rounded to one decimal, ".0" tak … |
|  | `sub_5BD6C0` | `sub_5BD740` (and `sub_5BD6C0` with the thousands) |
|  | `sub_5BD740`, `sub_5BD6C0` | … as the career file and the standings write it (`sub_5BD740`, `sub_5BD6C0`) |
| `track_line` | `sub_4734E0` | One line of a [PLAYERTRACKSTAT] block (`sub_4734E0`) |
| `parse_career` | `sub_46D490` | [PLAYER] / [OPPONENTnn] of a season (`sub_46D490`) |
| `career_create_season` | `sub_472BE0` | … status 2) is removed first (`sub_472BE0`) |
|  | `sub_46D8D0` | Every entry reset (`sub_46D8D0`) |
|  | `sub_4727F0` | … `sub_46D8D0`), then the player and the opponents drawn (`sub_4727F0`) |
|  | `sub_472BE0`, `sub_4727F0` | CREATE SEASON (`sub_472BE0`, `sub_4727F0`; spec_championnat 1.2, 1.3) |
| `name_sort` | `sub_470570`, `sub_46EFC0`, `sub_46D430` | The game's sort of a list by name (`sub_470570`, its merge `sub_46EFC0`, its test `sub_46D430`) |
| `career_track_stats` | `sub_472010`, `sub_4CDBF0` | … their name, then each track's records by their class (`sub_472010` at `sub_4CDBF0`'s start) |
| `career_save` | `sub_46F310` | The 22 keys in the game's order and formats (`sub_46F310`) |
|  | `sub_585740` | … ub_585740: the type, its installed level and the two words of its owned levels, … |
|  | `sub_46D730` | … always, then each active opponent by its entry's number (`sub_46D730`) |
|  | `sub_474F20` | [PLAYERTRACKSTAT] blocks, no empty line between them (`sub_474F20`) |
| `career_open` | `sub_4738D0` | A new career (`sub_4738D0`) |
|  | `sub_4738D0` | The game's reset before the reading: AIRealism and the AI strengths −1 (`sub_4738D0`) |
| `career_ai_to_settings` | `sub_4654D0`, `sub_436110`, `sub_457C50` | At the loading of a career, its AIRealism (≥ 0) and AI strengths (> 0) into the player file, each within its option's range (`sub_4654D0`; `sub_436110`, `sub_457C50`) |
| `money_add` | `sub_46EDE0` | … with an amount added as the game adds it (`sub_46EDE0`) |
| `own_and_install` | `sub_586570` | A level owned and installed (`sub_586570`) |
| `career_upgrade_test` | `sub_46FA70` | Buy (`sub_46FA70`) |
|  | `sub_46E880` | Sell (`sub_46E880`) |
|  | `sub_46E910` | Install (`sub_46E910`) |
| `do_buy` | `sub_46FBB0` | … buy (`sub_46FBB0`) |
|  | `sub_46FC20` | … `sub_46FBB0`), sell (`sub_46FC20`) |
|  | `sub_46E9D0` | … `sub_46FC20`), install (`sub_46E9D0`) |
| `do_sell` | `sub_585880` | … owned and the installed level the highest still owned (`sub_585880`) |
| `career_install_upgrade` | `sub_46E9D0` | … ub_46E9D0. |
| `upgrades_net_levels` | `sub_52C6E0` | … ub_52C6E0: the class the installed levels score (`sub_585940`), when it names one … |
|  | `sub_585940` | … the class the installed levels score (`sub_585940`) |
|  | `sub_52C6E0` | The levels a car's multiplayer record carries (`sub_52C6E0`, spec_multijoueur 9.4) |
| `career_package_price` | `sub_4E1420` | … ub_4E1420: for each type, its class level (an Incremental type's levels from 0 … |
|  | `sub_4E1420` | Its price (`sub_4E1420`) |
|  | `sub_46FC90`, `sub_46FE10`, `sub_46FEF0` | The tests (`sub_46FC90` buy, `sub_46FE10` sell, `sub_46FEF0` install; action 0, 1, 2) |
| `career_package_test` | `sub_46FC90` | Buy (`sub_46FC90`) |
|  | `sub_46FE10` | Sell (`sub_46FE10`) |
|  | `sub_46FEF0` | Install (`sub_46FEF0`) |
| `career_package_action` | `sub_46FBB0`, `sub_46E9D0` | … test lets it, then installed when it may be (`sub_46FBB0`, `sub_46E9D0`) |
|  | `sub_46FC20` | Each type's class level sold when it may be (`sub_46FC20`) |
|  | `sub_586570` | Each type's class level installed (`sub_586570`) |
| `UPG_LEVELS` | `sub_585640` | a type's levels at most (the upgrade code's, `sub_585640`) |
| `UpgradeLevel.prerequisite` | `sub_586E20` | … the game's reader reads no such key (`sub_586E20`) |
| `UpgradeClass.max_score` | `sub_585C00` | … the Prices of its AIList's levels (`sub_585C00`) |
| `UpgradeSet.packages` | `sub_586E20` | … more than 2 types and more than 1 class (`sub_586E20`'s flag) |
| `upgrades_score_class` | `sub_585940` | The class the installed levels score (`sub_585940`) |
| `upgrades_code_pack` | `sub_585CE0` | … per type of the set, in the file's order (`sub_585CE0`, upfile_code_pack's rule) |
| `career_add_exp` | `sub_46EDB0`, `sub_46EDE0` | … and credits plus d, saturated to the 32-bit integers (`sub_46EDB0`, `sub_46EDE0`) |
| `career_round` | `sub_433340` | The x87 conversion of a float (`sub_433340`) |
| `career_set_mults` | `sub_4738D0` | The multipliers of a career load (`sub_4738D0`) |
| `career_track_session` | `sub_474690` | A session closed (`sub_474690`) |
| `career_season_opponents` | `sub_46E590` | The active opponents of a season (`sub_46E590`) |
| `career_seasons_using` | `sub_4CEF70` | … [PLAYER] VehFile against the owned vehicle's File=, without case (`sub_4CEF70`) |
| `career_remove_seasons_using` | `sub_471110`, `sub_470350` | Sell Car forced (APP_BUTTON_CAREER_SELLVEHICLEFORCE, `sub_471110` / `sub_470350`) |
| `career_buy_upgrade` | `sub_46FA70`, `sub_46FBB0` | Buy (`sub_46FA70`, `sub_46FBB0`) |
|  | `sub_46E880`, `sub_46FC20` | Sell (`sub_46E880`, `sub_46FC20`) |
|  | `sub_46E910`, `sub_46E9D0` | Install (`sub_46E910`, `sub_46E9D0`) |
|  | `sub_4CF2A0` | The test alone (the button greyed while it fails, `sub_4CF2A0`) |

## `game/cinema.c`, `game/cinema.h`

| Port | Game | Note |
|---|---|---|
| `CNode` | `sub_60D110`, `sub_60D3E0`, `sub_60DA80`, `sub_60D920`, `sub_60D3A0` | ---------- The game's text tree (`sub_60D110`, `sub_60D3E0`, `sub_60DA80`, `sub_60D920`, `sub_60D3A0`) |
| `WALK_POINTS` | `sub_55B580`, `sub_55BAF0` | ---------- The walk along the grid (`sub_55B580` to `sub_55BAF0`; spec 6) |
| `walk_reset` | `sub_55B580` | … ub_55B580: the walk's state back to its start, its camera gone. |
| `walk_path` | `sub_55B070` | … ub_55B070: n cars, n + 5 points; … |
| `walk_cam_update` | `sub_440530` | The TrackingCam's frame (`sub_440530`; Flags1 0, no offset) |
| `walk_update` | `sub_55B5E0` | … ub_55B5E0: the target, the pace toward node k (1 m/s/s up, 1.5 down, 0 to 3.25) |
| `walk_camera` | `sub_55B970` | … ub_55B970: the camera made, its path laid, activated and aimed. |
| `walk_end` | `sub_55B030` | … ub_55B030 (once): the TV channel emptied, module 1 posted at once, the camera k … |
| `walk_step` | `sub_55BAF0` | … ub_55BAF0: one frame of the walk; … |
| `Action` | `sub_55A330`, `sub_55AFD0` | ---------- The script (`sub_55A330` to `sub_55AFD0`; spec 2, 3) |
| `camera_named` | `sub_55A410` | … ub_55A410. |
| `action_read` | `sub_55A660` | … ub_55A660: 1 when the node gives an action (to run or to skip), 0 when the scri … |
| `action_next` | `sub_55AC90` | … ub_55AC90: the node after the current action's, whatever its name. |
| `script_reset` | `sub_55ABC0` | … ub_55ABC0. |
| `cinema_prepare` | `sub_55A510` | … ub_55A510: the GDB's path cut at its last dot (the first character never), ".ci … |
|  | `sub_55AFD0`, `sub_55ACC0` | … ub_55AFD0, `sub_55ACC0`. |
|  | `sub_489470` | The start of a race (`sub_489470`) |
| `k_nations` | `off_69B408`, `sub_477790` | The game's 165 nationalities (`off_69B408`, the driver's index into it, `sub_477790`) |
| `cinema_stop` | `sub_55AFA0` | … walk ended if one runs, then the script stopped (`sub_55AFA0`) |
| `cinema_nationality` | `sub_477790` | … the first one, "Albanian", when the table lacks it (`sub_477790`) |

## `game/cockpit.c`, `game/cockpit.h`, `game/cockpit_internal.h`

| Port | Game | Note |
|---|---|---|
| `Gauge.rank` | `sub_565120` | … 0 Background, 1 and 2 the fallbacks (`sub_565120`) |
| `Gauge.value` | `sub_5664F0` | … highest prev, from min, -FLT_MAX until the first update (`sub_5664F0`: the peak takes the previous frame's value, so it starts at min and never goes under it, spec_aiguilles 3) |
| `k_prefix` | `sub_565120` | The face of a gauge (`sub_565120`, spec_aiguilles 2.2) |
|  | `sub_5D8930` | … is compared with the loaded names without their extension (`sub_5D8930`) |
| `k_digital` | `sub_5D98B0` | The background is a material name, compared whole (`sub_5D98B0`: no extension taken off) |
| `same_name` | `sub_5D8930` | The given name against a loaded texture's (`sub_5D8930`, in capitals) |
| `gauge_max` | `sub_566290` | … the tachometer's replaced by the rev limit with RelativeTachometer (`sub_566290`) |
|  | `sub_566520` | … is not above 0 is neither reset nor drawn (`sub_566520`) |
| `decode_named` | `sub_564B30`, `sub_564B70`, `sub_564BB0`, `sub_5D2550` | … texture of one level with a zero key word (`sub_564B30`, `sub_564B70`, `sub_564BB0`: `sub_5D2550` with the texture flags 0x204, the stage flags 0x1, so never DXT; spec_aiguilles 2.2) |
| `settle_background` | `sub_5F0830` | … face is the file's picture in an A8R8G8B8 target (`sub_5F0830`, spec_aiguilles 1.1) |
| `bind_gauge` | `sub_566E00`, `sub_565120` | Bound whatever its Range (`sub_566E00` calls `sub_565120` even with max 0: the frame's update tests it) |
| `load_font` | `sub_566E00` | … digital displays' fonts as the game's 16-bit font textures (`sub_566E00`; display.h) |
| `bind_local` | `sub_5D98B0` | … material named by its key, whole and in capitals (`sub_5D98B0`) |
| `cockpit_render` | `sub_566520` | … the game neither resets nor draws the face (`sub_566520`) |
|  | `sub_565120` | … size, and neither is drawn without the needle's picture (`sub_565120`) |
| `mirror_exists` | `sub_43A380` | The rear view exists (`sub_43A380`, spec_retros_cockpit 1.8) |
| `mirror_base` | `sub_5D1B20` | … its name cut at its last dot, without case (`sub_5D1B20`) |
| `cockpit_mirror_note` | `sub_5D1B20`, `sub_5D0D80` | … under the name of the file loaded, in capitals (`sub_5D1B20`, `sub_5D0D80`) |
| `CockpitValues.pit_lights` | `sub_5668A0` | LEDPSR never lights (`sub_5668A0`) |
| `CockpitValues.overheat` | `sub_5668A0` | The status LEDs' rules (`sub_5668A0`, spec_aiguilles 5.3) |
|  | `sub_4B8CC0` | LEDSL blinks while the engine overheats (`sub_4B8CC0`) |
|  | `sub_4B8D30` | … `sub_4B8CC0`), LEDLF while the fuel is low (`sub_4B8D30`) |
|  | `sub_4B60D0` | … 1), LEDFY as the yellow icon (`sub_4B60D0`, its blinking resolved) |
| `CockpitValues.chaser` | `sub_4B80B0` | The RPM LEDs chase (`sub_4B80B0`) |
| `cockpit_mirror` | `sub_43A380` | The rear view exists (the texture MIRROR.BMP a render target and the REARVIEW view, `sub_43A380`) |

## `game/cockpit_displays.c`

| Port | Game | Note |
|---|---|---|
| `pen_of` | `sub_433340` | … rounded to the nearest, ties to even (`sub_433340`) |
| `put_text` | `sub_4B81E0`, `sub_4B8250`, `sub_5E2980` | A text in the display's font, scale and colour (`sub_4B81E0` / `sub_4B8250`, `sub_5E2980`) |
| `readout_items` | `sub_565340` | … and "N" through the dictionary, three characters at most (`sub_565340`) |
| `lcd_standings` | `sub_5654E0` | Page 1 on the LCD (`sub_5654E0`) |
| `frame_line` | `sub_5D75D0`, `sub_5FEC20` | … lines drawn under the state word 0x100 (`sub_5D75D0`, `sub_5FEC20`: neither blending nor alpha test) |
|  | `sub_5F0830` | The game's face is A8R8G8B8 (the 32-bit render target format when the card accepts it, `sub_5F0830`) |
| `lcd_pit` | `sub_565F90`, `sub_4B95D0` | Page 2 on the LCD (`sub_565F90` -> `sub_4B95D0`, pen origin (2, 2)) |
| `g_dmg_rect` | `sub_565A70` | Page 3 on the LCD (`sub_565A70`) |
| `lcd_aids` | `sub_5684C0`, `sub_566E00` | Page 4 on the LCD (`sub_5684C0`, the polygon of `sub_566E00`) |
| `cockpit_lcd` | `sub_5685D0` | The page on the LCD (`sub_5685D0`) |
| `cockpit_update` | `sub_5664F0` | The peak (`sub_5664F0`) |
|  | `sub_566520` | … only for a gauge whose top is above 0 (`sub_566520`) |
|  | `sub_4B80B0` | RPM LEDs (`sub_4B80B0`) |
|  | `sub_5668A0` | Status LEDs (`sub_5668A0`) |
|  | `sub_566240` | … half of each second, its frame 1 the second (`sub_566240`) |
| `cockpit_needles` | `sub_565120` | … no quad at all, the peak's neither (`sub_565120`) |

## `game/common.c`, `game/common.h`

| Port | Game | Note |
|---|---|---|
| `game_kph_ms` | `sub_489470`, `flt_9D4B6C` | … in km/h as the game keeps it in m/s (`sub_489470`: the lane's limit Vp, `flt_9D4B6C`) |
| `format_thousands` | `sub_5BD6C0` | An integer with a comma every three digits (`sub_5BD6C0`: 8500 is "8,500"; the HUD's revs, the garage's values) |

## `game/content.c`, `game/content.h`

| Port | Game | Note |
|---|---|---|
| `k_track_keys` | `sub_5BBFF0` | … the garage's Settings folders of the mod's tracks (garage.c, `sub_5BBFF0`) |
| `ScanGdb` | `sub_47CAF0`, `sub_47BA20` | … each the GDB of the same path and name (`sub_47CAF0`, `sub_47BA20`) |
| `content_filter` | `sub_47CAF0`, `sub_47BA20` | The mod's scenes (setup.cpp, `sub_47CAF0` and `sub_47BA20`; spec_petits_systemes 5) |
|  | `sub_4654D0`, `sub_47D2B0`, `sub_47C9A0` | … it, the game's rule at a change of series (its scene kept by name in the scenes read again, `sub_4654D0` -> `sub_47D2B0` -> `sub_47C9A0`) |
| `SkinList` | `sub_47ADE0` | ---- skins of a vehicle (spec_modeles_voiture 6.4.1, `sub_47ADE0` as a landmark) |
| `settings_line` | `sub_60AE60` | A line as the game's settings reader leaves it (`sub_60AE60`) |
| `skin_value` | `sub_60B1B0` | "KEY=value" of a normalized line (`sub_60B1B0`) |
| `accept_vehicles` | `sub_47E8E0` | The mod's VEH scan, its filter with `\|PACECAR` added (`sub_47E8E0`; spec_shared 1.1.6) |
| `content_list_find` | `sub_4709A0` | The VEH of the mod's own list by its file name after the last `\` (`sub_4709A0`) |
| `content_list_head` | `sub_478AD0`, `sub_4756D0` | The list sorted by "Category,Team" once the scan is done (`sub_478AD0`, its compare `sub_4756D0`) |
| `list_key` | `sub_47D9D0` | A VEH's key: `Category` (`Misc` without one), a comma, its `Team`, read by the VEH's reader (`sub_47D9D0`) |
| `Catalog.list_head` | `0x9D42E4` | The mod's list (count +4, VEH records +8 in the sorted order, by path +0xC) |

## `game/controls.c`, `game/controls.h`

| Port | Game | Note |
|---|---|---|
| `Binding` | `sub_4A6680`, `sub_4A6EB0` | … bound to nothing and shows no name for it (`sub_4A6680`, `sub_4A6EB0`) |
| `CmdDef` | `sub_4A6EF0` | … - <key>"), the name the game's controls page shows (`sub_4A6EF0`, one per binding: spec_commandes 1.1, 18 point 4) |
|  | `sub_4A55B0` | … takes its shown name from the player file's text (`sub_4A55B0`) |
| `Preset.shown` | `sub_4E5700` | "LOGITECHG27" on the game's path (`sub_4E5700`) |
| `g_preset_cur` | `dword_73C28C`, `sub_4C5650` | The game's current name of the PRESETS list (`dword_73C28C`, written by `sub_4C5650`) |
|  | `sub_4C31D0`, `sub_4A0130` | … ini (`sub_4C31D0`, `sub_4A0130`) |
| `mode_of_internal` | `sub_4AB1D0` | … read mode of a binding of the game's table (spec_commandes 1.3, `sub_4AB1D0`) |
| `joy_codes` | `sub_4A4CD0` | The game's interleaved table of the controllers' codes (`sub_4A4CD0`; spec_pc_entrees 2.3) |
| `elem_name` | `sub_4A6EB0` | The name the game shows for a controller code (its table of 9-character names, `sub_4A6EB0`) |
| `k_game_defaults` | `sub_4A0310` | The game's registration defaults of the bindings (`sub_4A0310`; spec_commandes 1.5) |
| `k_key_preset` | `sub_4A1FD0` | … give every command but the pedals, steering and paddles (`sub_4A1FD0`; spec_commandes 1.5) |
| `k_key_preset_unbound` | `sub_4A1FD0` | … 30 commands Basic Controls 1, 2 and 3 unbind (`sub_4A1FD0`) |
| `game_registration` | `sub_4A0310` | The game's registry as it starts (`sub_4A0310`) |
| `game_basic_preset` | `sub_4A1FD0` | Basic Controls 1, 2, 3 without a file (`sub_4A1FD0`; spec_pc_entrees 2.7) |
| `g_by_internal` | `sub_4A6B70` | … the fixed keys the game sets first (`sub_4A6B70`: both Ctrl, left Alt, both Shift, [ ], the keypad's 1..9, * and /, Backspace and the arrows held; - and = repeated; the rest a single press) |
| `curve_of` | `sub_4A5DF0`, `sub_4A5F70` | The game's axis curve (spec_reglages B.2; `sub_4A5DF0`, `sub_4A5F70`) |
| `game_load_base` | `sub_4A3350` | … bindings the game reads a profile's controller file over (`sub_4A3350`, when the file's path is not the one read last: spec_pc_entrees 14.1) |
| `steer_axis` | `sub_4A80B0` | Reads the three slots and the keyboard (`sub_4A80B0`) |
| `controls_sample` | `sub_4AB950`, `sub_4A6760` | The input thread's sample of some commands (`sub_4AB950` -> `sub_4A6760`; spec_pc_entrees 16) |
|  | `sub_4A7CE0` | … no mode, no edge (the thread's elements keep their raw state, `sub_4A7CE0`) |
| `basic_labels` | `sub_4E4630` | The Basic Controls list of the PC (`sub_4E4630`) |
| `k_sections` | `sub_4A0310` | … sections of the game's controller file in its order (the keys `sub_4A0310` registers in them) |
|  | `sub_4A0270`, `sub_45C3B0` | … the game writes every key of its registry (`sub_4A0270`, at each save of the profile, `sub_45C3B0`) |
| `line_with_value` | `sub_4A0270` | A key=value line written as the game writes it (`sub_4A0270`: the key, its value in quotes, the comment the game gives that key, none for a binding) |
| `merge_over` | `sub_4C31D0`, `sub_4A0130`, `sub_4E4690` | Load (`sub_4C31D0` -> `sub_4A0130`; Basic Controls with a controller's name, `sub_4E4690`) |
|  | `sub_453790` | … the preset's keys read over the current ones (`sub_453790`) |
| `game_missing_file` | `sub_4A3350` | … none, its bindings stay Basic Controls 2 or 1 (`sub_4A3350`) |
|  | `sub_4A1FD0` | … ub_4A1FD0 also sets the Basic Controls key: written with the file's keys (setti … |
| `game_load` | `sub_4A8140` | … the keyboard's cooperative level (Keyboard Flags, `sub_4A8140`) |
| `controls_shown_name` | `sub_4A55B0` | … ub_4A55B0: the player file's text of that Quick Chat, compared without case. |
| `game_binding_name` | `sub_4A6EB0` | The game's names (`sub_4A6EB0`) |
| `controls_row_text` | `sub_4C0CC0` | "-EMPTY-" included) through the dictionary (`sub_4C0CC0`) |
| `g_cap_center_axis` | `sub_4D7150`, `sub_4ACFD0`, `sub_4ABE50`, `sub_4D6E00` | ---- the game's capture (spec_pc_entrees 2.8; `sub_4D7150`, `sub_4ACFD0`, `sub_4ABE50`, `sub_4D6E00`) |
| `controls_query_text` | `sub_4D7150` | … the names of the keys and the commands too (`sub_4D7150`) |
| `controls_analog_filter` | `sub_4AD200`, `sub_4AD180`, `sub_4AD040` | Analog Control Filter (spec_reglages B.3.2; `sub_4AD200`, `sub_4AD180`, `sub_4AD040`) |
| `cmp_game` | `sub_4E5700` | The game's order (`sub_4E5700`, its file list's sort 0) |
| `port_file` | `sub_4E5700` | … folder, as the game lists them without opening them (`sub_4E5700`) |
| `preset_set_current` | `sub_4C5650` | The game's current name of the list (`sub_4C5650`) |
| `controls_presets_scan` | `sub_4E8BB0`, `sub_4E5700` | PRESETS (APP_DROPDOWNSPINBOX_CONTROLLERFILE; `sub_4E8BB0`, `sub_4E5700`) |
|  | `sub_4D0C00` | … the game's current name (`sub_4D0C00`; the first entry when it is empty) |
| `controls_preset_step` | `sub_4C5650` | … gives the file chosen to the game's current name (`sub_4C5650`) |
| `controls_basic` | `sub_4E4690` | A controller's name (`sub_4E4690`) |
|  | `sub_4A1FD0` | the game's preset (Basic Controls 2 and 3 without a file) |
| `controls_new_profile` | `sub_45C600` | A profile created (`sub_45C600`; spec_pc_entrees 1.4) |
|  | `sub_4A3430` | … controller, 3 with only a second one, else 1 (`sub_4A3430`) |
|  | `sub_4A34B0` | The new profile's registry starts from the registration defaults (`sub_4A34B0` resets every key) |
|  | `sub_45C600` | A profile just created (apps.c, before it is loaded; `sub_45C600`, spec_pc_entrees 1.4 and 14) |
| `controls_preset_load` | `sub_4C31D0` | Load (`sub_4C31D0`) |
| `controls_preset_save` | `sub_4CEEB0`, `sub_4A34B0` | … ub_4CEEB0 -> `sub_4A34B0`: the registry's file becomes the preset saved; … |
| `controls_axis_curve_at` | `sub_4A61D0` | … curve at a position p over the axis's range (`sub_4A61D0`: the raw value p R + min, without the rule of a raw 0) |
| `CTL_FRONT_TOUCH_BIT` | `sub_4AB1D0` | The game's read modes (spec_commandes 1.3, `sub_4AB1D0`) |
| `controls_assigned` | `sub_4A4C60` | The game's "assigned" test (`sub_4A4C60`) |
| `controls_axis_binding` | `sub_4A61D0` | … .1), and the game's curve at a position (`sub_4A61D0`) |

## `game/credits.c`, `game/credits.h`

| Port | Game | Note |
|---|---|---|
| `credits_draw` | `sub_4E2830`, `sub_4E2320` | EXIT GAME's credits (APP_ANIMATION_CREDITS, spec_menus_avant_piste 2.2; `sub_4E2830`, `sub_4E2320` as landmarks) |

## `game/crew.c`, `game/crew.h`, `game/crew_internal.h`

| Port | Game | Note |
|---|---|---|
| `crew.c` | `sub_55BE70` | … the game has * none (spec_stands 8.2: no actor, no animation, `sub_55BE70` opens no file) |
| `crew.h` | `sub_562CA0`, `sub_55C170` | … game re-poses its crew at the * service's start (`sub_562CA0` -> `sub_55C170`) |

## `game/crew_frame.c`

| Port | Game | Note |
|---|---|---|
| `base_frame` | `sub_562CA0` | … stall before the service, the car once it began (the game re-poses its crew on the car then, `sub_562CA0`) |

## `game/d3dxdxt.c`, `game/d3dxdxt.h`

| Port | Game | Note |
|---|---|---|
| `ztrunc` | `sub_5F0830` | … the arithmetic is x87 at 24 bits of precision (Direct3D 9 sets it when rFactor makes its device, without D3DCREATE_FPU_PRESERVE, `sub_5F0830`) |



## `game/deform.c`, `game/deform.h`

| Port | Game | Note |
|---|---|---|
| `DENT_REACH_ADD` | `sub_58A830` | The game's constants of the operations (`sub_58A830`) |
| `skip_space` | `sub_58F0A0` | ---- the settings (`sub_58F0A0`) |
| `deform_settings_read` | `sub_60B4C0` | … reads these keys on any line of the file (`sub_60B4C0` for each line, no section) |
| `op_same` | `sub_58CD40`, `sub_58A830` | ---- the list (`sub_58CD40`, `sub_58A830`) |
| `deform_list_put` | `sub_58CFC0`, `sub_58D010` | A repair of either kind (`sub_58CFC0`, `sub_58D010`) |
| `deform_field_lists` | `sub_58A010`, `sub_58A830` | ---- the vertices (`sub_58A010`, `sub_58A830`) |
| `deform_apply` | `sub_58A830` | … 5 cm of it (`sub_58A830`) |
|  | `sub_58A830` | One operation on a set (`sub_58A830`'s cases) |
| `deform.h` | `sub_58F0A0`, `sub_58A010`, `sub_58CF10`, `sub_58CD40`, `sub_58A830` | The deformation of the cars' bodies (vehgfx.cpp: `sub_58F0A0` reads the damage file's [VERTEX] keys, `sub_58A010` prepares each deformable instance, `sub_58CF10` / `sub_58CD40` put an operation in its list, `sub_58A830` moves the vertices; spec_deformation.md) |
| `DeformOp` | `sub_58A830` | An operation's type (the game's numbers, `sub_58A830`) |
|  | `sub_58CFC0` | … 5 cm of its rest place (`sub_58CFC0`: the repair at a stop, class 5) |
|  | `sub_58D010` | … 2 puts every vertex back at its rest place (`sub_58D010`: the reset of a car with the first argument 0, class 1, sub-type 8) |
|  | `sub_58CD40` | An operation (`sub_58CD40`'s 36 bytes) |
| `DeformSettings` | `sub_58F0A0` | The damage file's vertex keys (`sub_58F0A0` reads them on every line of the file, whatever its section; DefaultLimit and RestrictionLimit 1 when absent) |
| `deform_limit2` | `sub_58A010` | A vertex's limit, squared (`sub_58A010`) |
| `DeformPlan` | `sub_58CD40`, `sub_58A830` | The list of operations (`sub_58CD40`, `sub_58A830`) |
|  | `sub_58CFC0`, `sub_58D010` | … kind joins only a list that holds an operation (`sub_58CFC0`, `sub_58D010`: an empty list is left as it is, its time too) |
| `deform_list_clear` | `sub_58FAF0` | The list emptied, its time 0 (`sub_58FAF0`: the restart of a session) |
| `DeformSet` | `sub_58A010` | … field_at[f + 1]), `sub_58A010`: a rest place nearer the centre than the sphere's radius plus the ver … |

## `game/display.c`, `game/display.h`

| Port | Game | Note |
|---|---|---|
| `display_zone_for` | `sub_48DFA0` | ---- the zone (§4.1, `sub_48DFA0` as a landmark) |
| `config_int` | `sub_495250` | … the game reads it when it opens the video (`sub_495250`) |
| `display_mouse_to_menu` | `sub_4A7AE0` | Borne to the surface (`sub_4A7AE0` as a landmark) |
|  | `sub_511250` | … and down, then into the zone's 800 x 600 (`sub_511250`) |
| `g_cur_visible` | `sub_4A7A40`, `sub_4A5C70`, `sub_4A5CB0`, `sub_4A5CD0` | ---- the cursor (§4.6, §9.2, §9.3; `sub_4A7A40`, `sub_4A5C70`, `sub_4A5CB0` / `sub_4A5CD0` as landmarks) |
| `display_cursor_files` | `sub_4A7A40` | … its exe's resources 105 to 108 (`sub_4A7A40`) |
|  | `sub_4A7A40` | … hands the platform the four shapes the game loads (`sub_4A7A40`) |
| `display_limit` | `sub_48F620`, `sub_48F070` | … loop's frame passes Delay Video Swap to the presentation (`sub_48F620` -> `sub_48F070`) |
|  | `sub_48F070`, `sub_48F620` | … same limiter on the same clock, the presentation waits (the game presents every picture through its limiter, `sub_48F070`, and passes Delay Video Swap only from the end of the main loop's frame, `sub_48F620`; spec 9.9) |
| `limit_frame` | `sub_48F070` | … its exit, just before the frame is presented (`sub_48F070`, §9.7) |
| `display_ui_image` | `sub_516600` | The menus' images (`sub_516600`) |
| `display_ui_font` | `sub_5E39C0` | A bitmap font (`sub_5E39C0`) |
| `display_subviews` | `sub_4379A0` | … the side views' projections the exe makes (`sub_4379A0`) |
| `display_low_detail_ui` | `sub_516600` | … it, the game makes the menus' images compressed textures (DXT5 for an image with alpha, DXT1 otherwise, `sub_516600`) |
|  | `sub_5E39C0` | … digital displays) 16-bit textures of 4 bits a channel (A4R4G4B4, `sub_5E39C0`) |

## `game/ffb.c`, `game/ffb.h`

| Port | Game | Note |
|---|---|---|
| `g_dirt_was` | `sub_4AA060` | … and the surfaces' signature the rumble pad's jolt compares (`sub_4AA060`) |
| `g_model` | `sub_4A84F0` | … 1 s (the game's jolt fades over that time, `sub_4A84F0`) |
| `device_ok` | `sub_4A84F0` | … 10,000 x FFB Gain cut towards zero (`sub_4A84F0` converts it under the truncating rounding mode) |
| `create_effects` | `sub_4A84F0` | The ten effects as the game makes them (`sub_4A84F0`; 5.1 to 5.3) |
| `ffb_reset` | `sub_4A84F0` | … effect at level 0, nor with FFB Gain 0 (`sub_4A84F0` skips each of the eleven slots when either is 0; the strength slider at 0 %) |
| `ffb_session_drive` | `sub_4BC3B0` | … devices enumerated, the bindings and the effects made again (`sub_4BC3B0`) |
| `ffb_start_button` | `sub_4E3B50` | … ub_4E3B50: with a G27's lights object, the inputs are made again (HWInput::Setu … |
|  | `sub_4E3B50` | The menus' button that loads the session (LOAD CIRCUIT, `sub_4E3B50`; spec_pc_entrees 6) |
| `curve_axis` | `sub_57EB80` | … wheel from its neutral position, over the axis's travel (`sub_57EB80`) |
| `ffb_frame` | `sub_4AA060` | … without Mimic Steering, neither flag either (`sub_4AA060`) |
|  | `sub_4AA060` | Real Feel, the game's plugin (`sub_4AA060`, spec_pc_entrees 5.4 point 9) |
|  | `sub_4AA060` | … 300) x 40 000 to the sum's first axis (`sub_4AA060`, spec_pc_entrees 14.3) |
|  | `sub_4AA060` | … size in double, truncated, then held to +-10 000 (`sub_4AA060`) |
|  | `sub_4AA060` | Effect 9 (`sub_4AA060`) |
| `FfbParams` | `sub_4A0310` | … game's defaults and bounds when a key is missing (5.8, `sub_4A0310`) |
| `ffb_session_start` | `sub_4BC3B0` | … its driving begins (the passage to real time: the devices enumerated again and the effects made again when the force feedback's options changed since, `sub_4BC3B0`) |
| `ffb_settings_mark` | `sub_4DF100`, `sub_4BBA50` | The strength slider shown (`sub_4DF100` each frame, `sub_4BBA50`) |

## `game/ffbmodel.c`, `game/ffbmodel.h`

| Port | Game | Note |
|---|---|---|
| `ffb_neutral_distance` | `sub_57EB80` | The game's neutral distance (`sub_57EB80`; ffb.c) |

## `game/gamerand.h`

| Port | Game | Note |
|---|---|---|
| `gamerand.h` | `0x63FDB1`, `0x63FDBE` | … ) of the C run-time rFactor was built with (MSVC 2005; in the exe, srand at `0x63FDB1` and rand at `0x63FDBE` as landmarks) |
| `game_rand_u` | `sub_5BD200` | … game makes the values of its shared table u (rand x 1/32767 in float, `sub_5BD200`) |

## `game/garage.c`, `game/garage.h`, `game/garage_internal.h`

| Port | Game | Note |
|---|---|---|
| `Trk.key` | `sub_5B8C90` | SettingsFolder as written (`sub_5B8C90`) |
| `folder_name` | `sub_5BBFF0` | … as the game makes it from the track's key (`sub_5BBFF0`) |
| `title_case` | `sub_5B8C40` | The game's title case of a settings folder (`sub_5B8C40`) |
| `ffix_unit` | `sub_5B3960` | … number, a space and the unit through the dictionary (the garage's units, `sub_5B3960`; spec_langue 2.6) |
| `g_net_fixed_rule` | `dword_B237B8`, `sub_5BC880` | The game's garage lock (`dword_B237B8`, set by `sub_5BC880`) |
| `fuel_text` | `sub_5B6F70` | "N/A", "lap", "laps" through the dictionary (`sub_5B6F70`: the .svm the game writes in French says "(30tours )") |
| `up_code` | `sub_5B77B0`, `sub_47FB50`, `sub_585CE0` | … the vehicle's upgrade code (`sub_5B77B0` -> `sub_47FB50` -> `sub_585CE0`; spec_physique_inventaire 3.5) |
| `garage_vehicle_setup` | `sub_5B91C0`, `sub_5BBAD0` | An AI car's setup file (`sub_5B91C0`, `sub_5BBAD0` as landmarks) |
|  | `sub_5B91C0` | An AI car's setup (`sub_5B91C0`) |
| `garage_adjust_mask` | `dword_B237B8`, `sub_5BC880` | The settings the session lets the player change (the game's `dword_B237B8`, set when a session starts, `sub_5BC880`) |
| `GarageTrack` | `sub_5BBFF0` | A track of the mod's list (the game's track list, `sub_5BBFF0`) |

## `game/garage_monitor.c`

| Port | Game | Note |
|---|---|---|
| `read_context` | `sub_5BC880` | … fixed setup holds the garage only on the network (`sub_5BC880`: a server with Fixed Setups, or a client given the server's fixed setup) |
| `garage_arrive` | `sub_5BC880` | The player's vehicle takes its favourite (`sub_5BC880`: the .gal's entry for the track and its classes, copied over tempGarage.svm and read) |
|  | `sub_5BC730` | Then the Settings folders (`sub_5BC730`, after the vehicles) |
|  | `sub_5BC880` | the server's fixed setup over it (`sub_5BC880`'s received message) |
| `garage_visible` | `sub_4C2E20` | … save dialog is hidden while the name is empty (`sub_4C2E20`, spec_menus_seance_options 4.2) |
| `garage_caption` | `sub_4CD470` | Each title through the dictionary (`sub_4CD470`) |
| `garage_slider_text` | `sub_4E22C0`, `sub_5063A0` | … class's caption 0, the "Custom" the page's display adds (`sub_4E22C0`, `sub_5063A0`) |
|  | `sub_4BFF80` | The basic sliders' text each frame (`sub_4BFF80`) |
|  | `byte_B23880`, `sub_5B8C10` | … while the setup is not the sliders' own (the garage's Custom flag, `byte_B23880`: set at a load, a setting changed by hand; cleared by a slider's press, `sub_5B8C10`) |
| `engine_temp_text` | `sub_5B6C30`, `flt_B23B94`, `flt_B23B98` | One recorded temperature, the water's or the oil's (`sub_5B6C30`; `flt_B23B94`, `flt_B23B98`) |
| `temps_text` | `sub_5B6C80` | … ub_5B6C80: the unit as written, "C." or "F." (not through the dictionary). |
|  | `sub_4D6770` | A line per zone, zone 2 to 0 (`sub_4D6770` adds them to the gizmo's list) |
|  | `sub_5B3770` | " (`sub_5B3770`) |
| `garage_text` | `sub_4C9C80`, `sub_5BAB50` | … and the names in angle brackets through the dictionary (`sub_4C9C80`, `sub_5BAB50`) |
|  | `sub_4C91F0`, `sub_5BAA60` | The favourite's name without its folder and extension (`sub_4C91F0`, `sub_5BAA60`) |
|  | `sub_5B85F0` | " and the units through the dictionary (`sub_5B85F0`) |
|  | `sub_4E05A0`, `byte_755CF0` | The speed unit's word (`sub_4E05A0`, `byte_755CF0`) |
| `save_path` | `sub_4CFF50` | … svm" (`sub_4CFF50`) |
| `garage_click` | `sub_4D0180`, `sub_4D0140` | Assign (`sub_4D0180` → `sub_4D0140`) |
| `garage_button` | `sub_4CFF50` | Accept of the save dialog (`sub_4CFF50`) |
|  | `sub_4D00A0`, `sub_5BB590` | … gal entries go with it (`sub_4D00A0` → `sub_5BB590`) |
| `gear_shift_speed` | `sub_5B4F00` | … 0 = first) at its upshift point, m/s (`sub_5B4F00`) |
| `garage_draw_gears` | `sub_4DE920` | The chart (`sub_4DE920`) |
|  | `sub_5B4ED0` | The game counts seven gears at most (`sub_5B4ED0`) |
|  | `sub_5B4ED0` | … from the first, up to the first missing one (`sub_5B4ED0`) |
| `garage_slider_live` | `sub_4C0010`, `sub_4C0110`, `sub_4C00D0` | The basic sliders take the mouse and the arrows (`sub_4C0010`, `sub_4C0110`, `sub_4C00D0`: every setting free, not a fixed setup nor parc ferme) |
| `garage_set_sources` | `sub_4786C0` | … gal files them (`sub_4786C0`: the VEH Classes without the classes of its upgrade file, then the class its installed upgrades score) |

## `game/garage_setups.c`

| Port | Game | Note |
|---|---|---|
| `translated_svm` | `sub_5BBFF0` | … svm" after (`sub_5BBFF0`) |
| `settings_folders` | `sub_5BC730`, `sub_5BBFF0` | The Settings folders at a track's load (`sub_5BC730` → `sub_5BBFF0`) |
| `up_differs` | `sub_5866F0` | … a,b), decoded as the game decodes a code (`sub_5866F0`: each level held under its type's last; a type past the code's end at level 0) |
| `gal_load` | `sub_4CFD90` | … 14) and dropped on a folder of the list (`sub_4CFD90`) |
|  | `sub_4D0010` | … on Delete (`sub_4D0010`) |
|  | `sub_5BB8E0` | Read once per player (`sub_5BB8E0`) |
| `received_name` | `sub_5B9130` | The received setups' folder (`sub_5B9130`) |
| `garage_received_save` | `sub_526750` | A setup another player sent (`sub_526750` with Keep Received Setups) |
| `garage_received_clear` | `sub_529D70`, `sub_52C180` | Keep Received Setups' end of the folder (`sub_529D70` at 1, the session left; `sub_52C180` at 2, the program's start) |
| `garage_fixed_hold` | `sub_5BC880`, `sub_5BAC30` | The server's fixed setup received (the game: class 5 subtype 39 kept, then `sub_5BC880` for the player's car, which loads it with `sub_5BAC30` over the HDV's setup and holds the garage to the FreeSettings) |
| `GalEntry` | `sub_5BA570`, `sub_5B8D40`, `sub_5B8F10` | An AutoLoadEntry (`sub_5BA570`, read by `sub_5B8D40`, written by `sub_5B8F10`) |
| `g_fav` | `unk_B23C10` | The favourite of the last arrival or Assign (the .gal object's +0x10, `unk_B23C10`) |
| `gal_type` | `sub_5B9110` | The session type of an entry (`sub_5B9110`) |
| `gal_file` | `sub_4CD0E0` | … gal (`sub_4CD0E0`) |
| `gal_write` | `sub_5BA960`, `sub_5B8F10` | The file as the game writes it (`sub_5BA960`, `sub_5B8F10`) |
| `gal_forget` | `sub_5BB590` | Every entry of a file goes (`sub_5BB590`: a setup deleted, or missing when looked for) |
| `gal_find` | `sub_5BBAD0` | … favourite of the current track for the player's vehicle (`sub_5BBAD0`) |
| `garage_fixed_setup` | `sub_5BBAD0` | An AI car's fixed setup (`sub_5BBAD0` for another car than the player's) |
|  | `sub_5BBAD0` | … setup assigned to the track and a vehicle class (the fixed setups, `sub_5BBAD0`) |
| `gal_set` | `sub_5BBCC0` | A favourite set (`sub_5BBCC0`) |
| `garage_gal_save` | `sub_45C3B0`, `sub_5BA960` | … as the game writes it with the player file (`sub_45C3B0` calls `sub_5BA960`) |
| `garage_net_fixed` | `sub_5BC880` | The fixed setups on the network (spec_multijoueur 6.3, spec_garage_moniteur 3.8; `sub_5BC880`) |

## `game/glview.c`, `game/glview.h`

| Port | Game | Note |
|---|---|---|
| `glview_stage_keeps_alpha` | `sub_5D0FD0` | The game's format choice (`sub_5D0FD0`) |
| `glview_upload_cube_stage` | `sub_5D0FD0` | The cube keeps the file's format (a cube stage's texture is never made DXT, `sub_5D0FD0`) |
|  | `sub_5D1B20`, `sub_5F2CF0` | A cube stage's file as the game loads it (`sub_5D1B20` makes a cube stage's texture a cube; LoadDDSImage, `sub_5F2CF0`) |

## `game/gmt.c`, `game/gmt.h`

| Port | Game | Note |
|---|---|---|
| `read_name` | `sub_5D92A0`, `sub_5D88D0`, `sub_5D0D80`, `sub_5D8930` | … bytes up to the first NUL, whatever the bytes (`sub_5D92A0` reads both blocks as they are; the material registry compares names with strcmp, `sub_5D88D0`; a texture's name is put in capitals by the C locale's _strupr, ASCII letters only, `sub_5D0D80`, `sub_5D8930`) |
| `gmt_mesh_name` | `sub_5D4A10` | … ub_5D4A10's copy of the name it loaded: 511 bytes at most (`sub_5C9190`) |
|  | `sub_5C9190` | … 511 bytes at most (`sub_5C9190`) |
|  | `sub_5D4A10` | … gives a mesh that a scene's MeshFile line loaded (`sub_5D4A10`, spec_modeles_voiture 4.1) |
|  | `sub_5DDB10` | … the line's value in capitals (the scene reader's _strupr, `sub_5DDB10`) |
|  | `sub_5D78E0` | … ' (`sub_5D78E0`: the extension goes, a folder written before the name stays) |
|  | `sub_5D26E0` | … _stricmp), it replaces it, its first 63 bytes (`sub_5D26E0`) |
| `parse_plain_owned` | `sub_5D4A10` | … bytes up to the first NUL, whatever the bytes (the loader reads the file whole, `sub_5D4A10`) |
|  | `sub_5DB570` | C locale's _strupr when the mesh is set up (`sub_5DB570`) |
| `gmt_pose_rows` | `sub_5C7EC0` | The game's yaw-pitch-roll turn (`sub_5C7EC0`, row vectors: v' = v Rz(z) Rx(x) Ry(y), the angles reduced modulo 2 pi) |
|  | `sub_5D2F00` | … v Rz(z) Rx(x) Ry(y), the angles reduced modulo 2 pi) and the place: an instance's pose as `sub_5D2F00` sets it (spec_scene_reflets 2). |
|  | `sub_5D2F00`, `sub_5C7EC0` | P) from a place and the game's three angles (`sub_5D2F00` -> `sub_5C7EC0`: yaw-pitch-roll, reduced modulo 2 pi; spec_scene_reflets 2) |
| `GMT_MAX_STAGES` | `sub_5D92A0` | … reads its material library one material at a time (`sub_5D92A0`) |
|  | `sub_5D7AA0` | The game's only bound on a material: 16 stages ("Too many textures stages specified for material", `sub_5D7AA0`) |
| `GMT_ANIM_GUARD` | `sub_5D92A0` | Nor on an animated stage's images or the entries of its playback order (`sub_5D92A0` reads both counts unbounded and allocates the order's words; spec_circuits 11.0) |
| `order_keep` | `sub_5D92A0` | The playback orders of the animated stages (the file's 32-bit words, `sub_5D92A0`) |
|  | `sub_5D4A10` | … and keeps the primitives in the file's own block (`sub_5D4A10`) |
| `gmt_head_pose` | `sub_5D4A10` | … pose a GMT gives the instance that loads it (`sub_5D4A10`: its header's place at 0x13C and angles at 0x148, the last MeshFile of an instance's block wins) |

## `game/hat.c`, `game/hat.h`

| Port | Game | Note |
|---|---|---|
| `pool_node` | `sub_552C70` | … z and height, made when it is not there (`sub_552C70`) |
| `pt_mid` | `sub_551920` | The middle of two points (`sub_551920`) |
| `list_add` | `sub_552DC0` | A triangle joins a list (`sub_552DC0`) |
| `pt_dist2` | `sub_551960`, `sub_551990` | The square of the distance of two points (`sub_551960`, `sub_551990`) |
| `list_add_cut` | `sub_553BC0` | A triangle of the scene joins the first list (`sub_553BC0`) |
| `NODE_TRIS` | `sub_552650`, `sub_551DD0` | ---------- smoothing (`sub_552650`, `sub_551DD0`) |
| `node_smooth` | `sub_551DD0` | A node's smoothed height (`sub_551DD0`) |
| `list_smooth` | `sub_552650` | The smoothing of a list (`sub_552650`) |
| `solve` | `sub_554420` | ---------- the surface of a triangle (`sub_554420`) |
|  | `sub_60CD10` | Gauss-Jordan as the game does it (`sub_60CD10`) |
| `poly_h` | `sub_5533A0` | … x, z), in the game's order (`sub_5533A0`) |
| `side_terms` | `sub_554420` | … bx, bz), the game's terms (`sub_554420`) |
| `poly_agree` | `sub_555990`, `sub_555720` | ---------- the filter (`sub_555990`, `sub_555720`) |
|  | `sub_553E80` | Two surfaces agree at a node (`sub_553E80`) |
| `whole_nodes` | `sub_553D60` | … .3] were cut from (`sub_553D60`) |
| `half_nodes` | `sub_553DA0` | … 1 to 3) to the corner opposite (`sub_553DA0`) |
| `group_kind` | `sub_555720` | What becomes of the four pieces of a triangle (`sub_555720`) |
| `shrunk_sides` | `sub_552730`, `sub_552560` | ---------- triangles over one another (`sub_552730`, `sub_552560`) |
|  | `sub_551BC0` | A triangle's sides, each moved 1 mm inwards (`sub_551BC0`) |
| `sides_cross` | `sub_552390` | Two sides cross away from their ends (`sub_552390`) |
| `tris_overlap` | `sub_552560` | Triangle a lies over triangle b (`sub_552560`) |
| `list_flags` | `sub_552730` | The flag of every triangle of the final list (`sub_552730`) |
| `hat_build` | `sub_5569B0` | The scene's triangles (`sub_5569B0`) |
|  | `sub_587C20` | The normal's function (`sub_587C20`) |
|  | `sub_555990` | … cut in four at the middles of its sides (`sub_555990`) |
|  | `sub_551CF0` | … one takes its place, and is not looked at (`sub_551CF0`) |
|  | `sub_554420` | The surfaces, lowered by the material's Sink (`sub_554420` as the tree's leaves call it) |
| `tri_try` | `sub_5533A0` | One triangle against the query (`sub_5533A0`) |
| `hat_query` | `sub_5533A0` | The game's query (`sub_5533A0` over the triangles under the point) |

## `game/hlsl.c`, `game/hlsl.h`

| Port | Game | Note |
|---|---|---|
| `hlsl_material` | `sub_5F6F30` | Pixel c4 (`sub_5F6F30`, spec_shaders_restes 4.7) |
| `ShDef.saddr` | `sub_5F97C0`, `sub_607DA0`, `sub_602C40` | … game into the stage n of the material's level (`sub_5F97C0`, `sub_607DA0`, applied by `sub_602C40`) |

## `game/hud.c`, `game/hud.h`

| Port | Game | Note |
|---|---|---|
| `hud.c` | `sub_519AE0` | Landmarks of the exe: `sub_519AE0` (HUD init), `sub_517930` (backgrounds), `sub_51AFC0` (stats bar), sub_51C … |
|  | `sub_517930` | Landmarks of the exe: `sub_519AE0` (HUD init), `sub_517930` (backgrounds), `sub_51AFC0` (stats bar), `sub_51C120` (tachometer), sub_5 … |
|  | `sub_51AFC0` | Landmarks of the exe: `sub_519AE0` (HUD init), `sub_517930` (backgrounds), `sub_51AFC0` (stats bar), `sub_51C120` (tachometer), `sub_51C600` (MFD pages), sub_51B … |
|  | `sub_51C120` | … arks of the exe: `sub_519AE0` (HUD init), `sub_517930` (backgrounds), `sub_51AFC0` (stats bar), `sub_51C120` (tachometer), `sub_51C600` (MFD pages), `sub_51B690` (pit page), sub_5192 … |
|  | `sub_51C600` | E0 (HUD init), `sub_517930` (backgrounds), `sub_51AFC0` (stats bar), `sub_51C120` (tachometer), `sub_51C600` (MFD pages), `sub_51B690` (pit page), `sub_519290` (icons), `sub_4B5960` / … |
|  | `sub_51B690` | … 0 (backgrounds), `sub_51AFC0` (stats bar), `sub_51C120` (tachometer), `sub_51C600` (MFD pages), `sub_51B690` (pit page), `sub_519290` (icons), `sub_4B5960` / `sub_4B4BC0` (message cent … |
|  | `sub_519290` | AFC0 (stats bar), `sub_51C120` (tachometer), `sub_51C600` (MFD pages), `sub_51B690` (pit page), `sub_519290` (icons), `sub_4B5960` / `sub_4B4BC0` (message centre), `sub_4B9E70` (Automa … |
|  | `sub_4B5960` | … b_51C120 (tachometer), `sub_51C600` (MFD pages), `sub_51B690` (pit page), `sub_519290` (icons), `sub_4B5960` / `sub_4B4BC0` (message centre), `sub_4B9E70` (Automap). |
|  | `sub_4B4BC0` | … hometer), `sub_51C600` (MFD pages), `sub_51B690` (pit page), `sub_519290` (icons), `sub_4B5960` / `sub_4B4BC0` (message centre), `sub_4B9E70` (Automap). |
|  | `sub_4B9E70` | … es), `sub_51B690` (pit page), `sub_519290` (icons), `sub_4B5960` / `sub_4B4BC0` (message centre), `sub_4B9E70` (Automap). |
| `g_netproblem` | `sub_4B7D20` | … a laggy label's mark (`sub_4B7D20`) |
| `font_build` | `sub_4B5800`, `sub_519810` | … the HUD's fonts as the game's 16-bit font textures (`sub_4B5800`, `sub_519810`; display.h) |
| `hud_glyph` | `sub_5E2E70`, `sub_5E2980` | The game takes no code page (`sub_5E2E70`, `sub_5E2980`; spec_langue 3.1) |
| `line_lv` | `sub_4B8250` | … on xl, value left-aligned on xv, both at y (`sub_4B8250`) |
| `hud_load` | `sub_519810` | … mas by its full path (`sub_519810`) |
| `hud_commands` | `sub_51E260` | … page keys are read while the HUD is shown (`sub_51E260`) |
|  | `sub_4B9B00` | Up / Down / Inc / Dec by page (`sub_4B9B00`) |
| `race_gap` | `sub_4B8A60` | … two rows in a race, the ahead one first (`sub_4B8A60`, race_hud_gap) |
| `g_stand_frame` | `sub_4B9260` | The standings window (`sub_4B9260`) |
| `fuel_text` | `sub_4B9110` | Fuel as "litres/laps" (`sub_4B9110`) |
| `text_status` | `sub_47FC20` | FUEL only when the watched car is the player's (`sub_47FC20`) |
| `cut_name` | `sub_51C600`, `sub_5654E0` | A name cut until its width fits max_w (the loop of `sub_51C600` and `sub_5654E0`) |
| `DMG_LAYERS` | `sub_4B92F0`, `sub_4B8570`, `sub_4B7170`, `sub_517930` | ---------- The damage picture HUDDAMAGEBKGD (spec_hud 7.4; `sub_4B92F0`, `sub_4B8570`, `sub_4B7170`, `sub_517930`) |
| `temp_color` | `sub_4B84B0` | Tyre temperature colour (`sub_4B84B0`) |
| `k_bar_x` | `sub_517930` | The tyres' polygon in DAMAGE_13 (`sub_517930`) |
| `dmg_state` | `sub_4B7170` | The state of each part (`sub_4B7170`) |
|  | `sub_4B8570` | The tyres (`sub_4B8570`) |
|  | `sub_4B7780` | … 29 px x the tread left from its top (`sub_4B7780`: green above 0.8, yellow above 0.5, red) |
| `page_unavailable` | `sub_51E260`, `sub_51C600` | The pages 2 to 5 unavailable (`sub_51E260`, `sub_51C600`) |
| `page_aids` | `sub_51C600` | … of the base scale, each label through the dictionary (`sub_51C600`, `0051D54B` "Invulnerable" ... `0051D80E` "Reverse"; before 27 November 2026 the port drew them in English) |
|  | `0051D54B` | the aids' labels through the dictionary: `0051D54B` "Invulnerable" ... `0051D80E` "Reverse" |
|  | `0051D80E` | the last label, "Reverse" |
| `stats_bar` | `sub_4B6EA0` | The watched car's place (`sub_4B6EA0`) |
| `tachometer` | `sub_4B5FB0` | Gear of the watched car (`sub_4B5FB0`: R, N or the digit) |
|  | `sub_51C120` | … engine turns faster than its upshift point, yellow otherwise (`sub_51C120`) |
|  | `sub_4B9110` | Fuel "litres/laps" in green, only for the player's car (`sub_4B9110`) |
|  | `sub_5A1630` | … car's rev limit at its factory setting in rpm (`sub_5A1630` +0x3CC8, read at each frame; 0 when not above 0: the needle stays at 225) |
| `icons` | `sub_4B6190` | The watched car's blue flag (`sub_4B6190`) |
|  | `sub_4B8D70` | White flag (`sub_4B8D70` as a landmark) |
|  | `sub_4B60D0` | Yellow (`sub_4B60D0`) |
|  | `sub_4B8CC0` | Overheating (130, `sub_4B8CC0`) |
|  | `sub_4B8D30` | … 130, `sub_4B8CC0`), low fuel (98, `sub_4B8D30`: under 0.05 x Fuel Consumption Multiplier of the tank) |
|  | `sub_4B6030` | Fuel Consumption Multiplier of the tank), the pit request (140 for states 1 to 3; the test of `sub_4B6030` gives 0 or 1, so 141 never shows) |
| `map_dot` | `sub_4B9E70` | ---------- Automap (spec_hud 11, `sub_4B9E70`) |
|  | `sub_5E2E70` | … 7, centred on its place along the line (its width and (cell - 2) height measured at that scale, `sub_5E2E70`) |
|  | `sub_5E2D00` | … the glyph is drawn without blending (`sub_5E2D00`) |
| `automap` | `sub_41ACB0` | … height up when the point's pit side is set (its lane joins the lap on the side wp_perp points away from, `sub_41ACB0`) |
|  | `sub_4B9E70` | … race_map_lane), every car alike (the safety car too, `sub_4B9E70` tests it the same way) |
| `replay_help_text` | `sub_5BDC80` | … text of the menus' kind on the help bar (`sub_5BDC80`; spec_pc_video 9.1) |
| `replay_overlay` | `sub_4371A0` | … or without Allow Letterboxing) the help bar (`sub_4371A0`) |
|  | `sub_44AEC0` | The game's keys are the keyboard's arrows and Ctrl (`sub_44AEC0`) |
| `g_exit_s` | `sub_4BBBB0`, `sub_4BC010`, `sub_4BB770` | The game's box (`sub_4BBBB0`, `sub_4BC010`, `sub_4BB770`; spec_interface_restante 1) |
| `hud_exit_menu_line` | `dword_AB98A4`, `sub_517930`, `sub_4BCFA0` | … its texture is the HUD's atlas (`dword_AB98A4` of `sub_517930`, else HUDTEXTURE.TGA read from RFHUD.MAS, `sub_4BCFA0`) |
|  | `sub_4BC010` | … the drawing (`sub_4BC010`) |
|  | `sub_4BBF70` | … only there, stays at the 0 of its opening (`sub_4BBF70`) |
|  | `sub_4BB770` | … the pointer's rectangles have no width (`sub_4BB770`) |
|  | `sub_4BB8D0` | … `sub_4BB770`), so the button let go picks nothing (`sub_4BB8D0`, the box's only input) |
|  | `sub_4BB770` | The game's rectangles (the line's, strict inequalities, `sub_4BB770`) |
| `labels_draw` | `sub_4BA630`, `sub_4B7D20`, `sub_4B7CC0` | … in and out over each second of the clock (`sub_4BA630`, `sub_4B7D20`, `sub_4B7CC0`) |
| `seating_draw` | `sub_51E260`, `sub_51B0E0`, `sub_51B1B0` | Show Seating (Multiplayer.ini, 0 by default; `sub_51E260` -> `sub_51B0E0`, `sub_51B1B0`) |
| `logo` | `sub_4371A0` | Logo Seconds (`sub_4371A0`, spec_affichage_restes 6) |
| `hud_frame` | `sub_4BCE50` | … black bars of the way back to the monitor (No AI Control 0, `sub_4BCE50`) |
|  | `sub_517930` | … of the overlay's 1024 x 768, the whole width (`sub_517930`; spec_mods_seuls 7) |
|  | `dword_756A64` | The watched car's (`dword_756A64`) |
|  | `sub_4BA630` | … multiplayer bit kept), on the network the multiplayer bit (`sub_4BA630`) |
|  | `sub_517760` | Page 3's background 0x100 (`sub_517760`) |
| `hud_message` | `sub_4B5960` | Message centre (`sub_4B5960`) |
| `hud_message_remove_containing` | `sub_4B4A30` | Removes the messages that contain this text (`sub_4B4A30` with its search flag, spec_commandes 1.6: "Speed Limiter:", "Brake Bias (F:R)", "Engine Boost:", "Seat Position:", "Mirror Position:", ...) |
| `hud_display_mode` | `sub_4B9B00` | The Display Mode command (`sub_4B9B00`) |
| `hud_pit_event` | `sub_519570` | Automatic Pit Menu (`sub_519570`) |
| `hud_pit_exit` | `sub_5195F0` | … forced open by the automatic pit menu hides again (`sub_5195F0`) |

## `game/image.c`, `game/image.h`

| Port | Game | Note |
|---|---|---|
| `bmp32_alpha` | `sub_5EF800`, `sub_5CD150` | The game makes its texture of that format (`sub_5EF800`, `sub_5CD150`) |
| `widen` | `sub_5CCC70`, `sub_5CD150` | … 12) ---- The game reads a picture through D3DX (`sub_5CCC70`, `sub_5CD150`) |
|  | `sub_5D1B20` | A kind it refuses is refused here (the material's map is then not loaded, `sub_5D1B20`) |
|  | `sub_603030` | The engine's texture formats (`sub_603030`) |
|  | `sub_603330` | … ..), whose texture Direct3D makes A8R8G8B8 (`sub_603330`, D3DXCreateTexture) |
| `image_stage_key` | `sub_6036E0` | … copied into a target of the game's own format (`sub_6036E0`) |
|  | `sub_5D1B20` | … 14 never pass the flag on to their texture (`sub_5D1B20`) |
| `pic_format` | `sub_603030`, `sub_5CD150` | … format of what Direct3D reads a picture file as (`sub_603030`: the format the game makes its texture of, `sub_5CD150`) |
| `image_format_alpha` | `sub_5CCB60`, `sub_603330` | The texture of the file's own format (`sub_5CCB60`, `sub_603330`) |
| `dds_raw_texture` | `sub_5CD150`, `sub_603030` | The texture the game makes of an uncompressed DDS (`sub_5CD150`: the file's own format, read by D3DX, `sub_603030`) |
|  | `sub_603330` | … has no number for, whose texture D3DXCreateTexture makes A8R8G8B8 (`sub_603330`) |
| `decode_raw` | `sub_5F2CF0` | An uncompressed level as the game's texture holds it (`sub_5F2CF0`, spec_materiaux_textures 12) |
| `image_auto_dxt_format` | `sub_5CD150`, `sub_5F2CF0` | … its levels are copied as they are (`sub_5CD150`, `sub_5F2CF0`) |
|  | `sub_5D0FD0` | A8R8G8B8, X8R8G8B8 and A4R4G4B4, DXT1 for every other format (`sub_5D0FD0`) |
| `image_dxt_source_bits` | `sub_5CD150` | … is first loaded into, of the file's own format (`sub_5CD150`) |
|  | `sub_5CD150` | … the texture a picture file is first loaded into (its own format, `sub_5CD150`) |
| `image_dxt_dds` | `sub_5F2B70` | … k, its levels - 1) (`sub_5F2B70`; a picture has one) |
|  | `sub_5F2B70` | DDS_DXT5 in memory, as the game's Direct3D makes it (`sub_5F2B70`) |

## `game/intro.c`, `game/intro.h`

| Port | Game | Note |
|---|---|---|
| `intro_fade` | `sub_604420` | … the game changes no ramp (`sub_604420`) |
|  | `sub_604420` | … b - a) x t / seconds (`sub_604420`) |
|  | `sub_4968D0`, `sub_604420` | … from table 'from' to table 'to' in 'seconds', blocking (`sub_4968D0` -> `sub_604420`) |
| `intro_picture` | `sub_510830` | … ub_510830 (spec_affichage_restes 1.3): the picture's top left corner, 1024 pixe … |
|  | `sub_510830` | A full picture of the game (`sub_510830`: the start's stills, the loading screen) |
| `intro_still` | `sub_510510` | … the game folder), then OptionsDir + the name (`sub_510510` twice) |
|  | `sub_48E140` | A still picture of the start (`sub_48E140`) |
| `intro_start` | `sub_510C10` | The game's title at each reading of the menus (`sub_510C10`, spec_affichage_restes 2) |
|  | `sub_510150` | The first reading of the menus' file (`sub_510150`, once a run) |
| `intro.h` | `sub_604420` | … one table to another, blocking, in full screen only (a window: * nothing, `sub_604420`) |
| `INTRO_TITLE_SECONDS_CHECKED` | `sub_510C10` | … jpg's time (`sub_510C10`, spec_affichage_restes 2) |

## `game/kiosk.c`, `game/kiosk.h`

| Port | Game | Note |
|---|---|---|
| `k_modes` | `off_742E00` | The six names of Mode= (`off_742E00`) |
| `kiosk_read` | `sub_60AE60` | The section's lines run to the next section (`sub_60AE60` returns 1 at a section) |
|  | `sub_495250` | … ini's [AUTOLAUNCH] of the game folder (`sub_495250`) |
| `kiosk.h` | `sub_5BCB80`, `sub_5BD100` | … ini's [AUTOLAUNCH] (spec_petits_systemes 9; config.cpp, `sub_5BCB80` to `sub_5BD100` as landmarks) |
| `kiosk_idle` | `sub_5BCE00` | The main menu's idle counter (`sub_5BCE00`) |
| `kiosk_first_frame` | `sub_5BCD10` | … launch, at the first frame of the launched session (`sub_5BCD10`) |

## `game/lang.c`, `game/lang.h`

| Port | Game | Note |
|---|---|---|
| `lang.c` | `sub_51EB00`, `sub_51E830`, `sub_51E640`, `sub_51EA10`, `sub_41A5E0` | The game's language dictionary (spec_langue ; landmarks `sub_51EB00` the load, `sub_51E830` a line, `sub_51E640` an entry, `sub_51EA10` the lookup, `sub_41A5E0` its neighbour) |
| `find` | `sub_51EA10` | ---- lookup (`sub_51EA10`) |
| `LineReader` | `sub_51EB00`, `sub_60FD90`, `sub_51E830`, `sub_51E640` | ---- reading (`sub_51EB00`, `sub_60FD90`, `sub_51E830`, `sub_51E640`) |
| `load_bytes` | `sub_51E640` | … no entry (`sub_51E640`) |

## `game/lights.c`, `game/lights.h`

| Port | Game | Note |
|---|---|---|
| `lights_car` | `sub_58D890` | … another keeps its Active= (`sub_58D890`, spec_phares 6.1) |

## `game/loadbar.c`, `game/loadbar.h`

| Port | Game | Note |
|---|---|---|
| `g_lb.scene` | `sub_5E8B00` | the scene's callback is set (`sub_5E8B00`) |
| `draw` | `sub_48FC10` | One picture of the load (`sub_48FC10`) |
| `scene_fraction` | `sub_5C95F0` | The callback's fraction (`sub_5C95F0`) |
| `loadbar.h` | `sub_48FC10`, `sub_5C95F0`, `sub_4900B0`, `sub_4612F0` | * The game's loading screen (spec_affichage_restes 1; `sub_48FC10`, `sub_5C95F0`, `sub_4900B0`, `sub_4612F0` as landmarks) |
| `loadbar_scene_start` | `sub_5DFC10` | … file and its MeshFile lines counted the game's way (`sub_5DFC10`: every line of every Instance block, nested ones too, whatever its VisGroups) |
| `loadbar_scene_file` | `sub_5E0AF0` | A scene file opened (`sub_5E0AF0`, "first") |
| `loadbar_scene_meshes` | `sub_5DB570` | The meshes the game would have loaded so far (`sub_5DB570`, one per MeshFile line of a kept instance) |
| `loadbar_scene_end` | `sub_4900B0` | … 8 (`sub_4900B0`'s end) |
| `loadbar_vehicles_start` | `sub_4612F0` | The cars (`sub_4612F0`) |

## `game/main.c`, `game/main_internal.h`

| Port | Game | Note |
|---|---|---|
| `skip_gizmo` | `sub_4D6980` | … while the player file's Display Driver Stats is 1 (`sub_4D6980`: hidden and inactive, neither drawn nor found by a press; spec_interface_restante 2.3) |
| `text_box` | `sub_50CB10` | … name box of the replay studio is one too (`sub_50CB10`) |
| `g_img` | `sub_4FD7C0`, `sub_4FD2C0`, `sub_506D70` | … game's images of a button under the game's mouse (~Touch Gestures off; spec_pc_video 9.8.2, `sub_4FD7C0`, `sub_4FD2C0`, `sub_506D70` as landmarks) |
| `draw_tabs` | `sub_504850` | … as written in the OSC with its leading spaces (" PLAYER" -> " JOUEUR"; `sub_504850`) |
| `hit_gizmo` | `sub_512CD0` | … as the game finds the widget of a press (`sub_512CD0`, spec_pc_video 9.8.17) |
|  | `sub_513E70` | … layer's widgets first, the last that holds the point (the game draws the page, then the layer's widgets over it: `sub_513E70`) |
| `hover_widget` | `sub_510A30` | The widget under the pointer (the manager's widget under the mouse, `sub_510A30`) |
| `draw_help_gizmos` | `sub_509370`, `sub_500400`, `sub_500430` | … each GENERIC_TOOLTIPGIZMO of the layer and of the page (`sub_509370`; `sub_500400`, `sub_500430` as landmarks) |
| `hit_tab` | `sub_4EBBF0`, `sub_501C10` | The tab under the point (`sub_4EBBF0`, `sub_501C10`) |
| `replay_keys` | `sub_44AEC0` | … arrows and Ctrl, fixed keys whatever the controller file (`sub_44AEC0`; a gamepad's d-pad does nothing there) |
| `studio_keys` | `sub_546330`, `sub_540010` | The studio's keys while a file plays (spec_replay 9.8; the game's keyboard, `sub_546330` and `sub_540010`) |
|  | `sub_44AEC0` | … the keys outside the studio (`sub_44AEC0`) |
| `g_shot_root` | `sub_48F620` | The main loop's own commands (`sub_48F620`, spec_commandes 1.4) |
| `main_commands` | `sub_48F620` | … monitor a race past its green is not paused (`sub_48F620`) |
|  | `sub_48F620` | The main loop's fixed keys (`sub_48F620`, the keyboard of the PC) |
| `monitor_commands` | `sub_4527B0` | Instant Replay (`sub_4527B0`: the monitor's replay, the tape delay) |
| `drive_frame` | `sub_5A6500` | … draws every vehicle carried to its frame's game clock (`sub_5A6500`) |
| `exit_menu_frame` | `sub_463F90`, `sub_4BD440`, `sub_4420A0`, `sub_4625A0` | … vehicles' pass at every frame with the box open (`sub_463F90`: `sub_4BD440`, then `sub_4420A0` and `sub_4625A0`) |
|  | `sub_461870` | D440, then `sub_4420A0` and `sub_4625A0`), the session paused under it: the car's commands of `sub_461870` (the aids, Pit Request, the limiter...), Headlights (`sub_5A6500`) and … |
|  | `sub_5A6500` | … ..), Headlights (`sub_5A6500`) |
|  | `sub_4BB770` | The game lights only the line under the pointer (`sub_4BB770`) |
| `PAGE_MAIN` | `sub_4BE390`, `sub_4DDB30` | … exe opens by name in its codes and buttons (`sub_4BE390`, `sub_4DDB30`, spec_menus_avant_piste 1.3) |
| `dlbox_draw` | `sub_4B7510` | … 2f%c" (the game's text, `sub_4B7510`) |
| `vote_replay_button` | `sub_4C2540` | … the game's APP_Button_Multiplayer_Request_Replay (`sub_4C2540` code 166) |
| `autotest_log` | `sub_588E20` | The player's wheels as drawn on the full physics (`sub_588E20`) |
| `g_kiosk_music_held` | `sub_54A440` | … ub_54A440: the music stopped by the way back, until a session is left again |
| `g_kiosk_music` | `sub_5BCD10` | the launched session has the menus' music (`sub_5BCD10`) |
| `build_weekend` | `sub_48BD00` | Quick Race goes to the race at once (`sub_48BD00`: mode 2 -> session 7) |
|  | `sub_5BCC50`, `sub_436110` | … 05 (`sub_5BCC50`, `sub_436110`: in the option's bounds) |
|  | `sub_46D930` | … the season's grid (CurrentGridPosition + 1, `sub_46D930`) |
|  | `sub_470B20` | … the whole grid from the GDB's Qualifying list (`sub_470B20`) |
| `leave_session` | `sub_4BDA30`, `sub_522940` | In multiplayer the session's leave closes the network (`sub_4BDA30` -> `sub_522940`, spec_multijoueur 8.8.1) |
|  | `sub_4BDA30` | … the race carried to the season, the files saved (`sub_4BDA30`) |
| `kiosk_launch` | `sub_45F240` | CRFile: `sub_45F240` puts the name in the game's setup and counts the field again; … |
| `kiosk_session_first` | `sub_5BCD10` | The launched session's first frame (`sub_5BCD10`) |
| `kiosk_leave` | `sub_5BCF50` | Leaving the launched session (`sub_5BCF50`) |
| `run_code` | `sub_4BE390` | … ub_4BE390 (15): with a session loaded and the replay studio's edited flag up (b … |
|  | `byte_AEDFD4` | … session loaded and the replay studio's edited flag up (`byte_AEDFD4`) |
|  | `sub_4BE390` | … ub_4BE390 (9): nothing while a session is loaded; … |
|  | `sub_4BE390` | … ub_4BE390 (13): game mode 6 and the replay files, the studio once a replay is l … |
|  | `sub_4BE390` | … ub_4BE390 (14): the EXIT GAME page (credits), after a confirmation when a sessi … |
|  | `sub_4DE380` | The list at the page's activation (`sub_4DE380`) |
| `game_pointer` | `sub_510FE0` | … takes the keyboard back from a text box first (`sub_510FE0` at the press, not at a double-click) |
|  | `sub_509CB0` | … press, the tab under the pointer at the release (`sub_509CB0`, spec_pc_video 9.8.7) |
|  | `sub_4BFD60` | The showroom's left press (`sub_4BFD60`) |
|  | `sub_514260` | … class that answers it plays the widget's click sound (`sub_514260`: its method +0x4C returns 0) |
|  | `sub_4BFD70`, `sub_4BFD80` | The showroom keeps its right button until a release (`sub_4BFD70`, `sub_4BFD80`: the camera's distance and the car's move with Miscellaneous, spin_showroom_turn) |
|  | `sub_50B380` | … the class answered without its sound (the replay studio's timeline, `sub_50B380`) |
|  | `sub_4BFD80` | A release lets the showroom's two buttons go (`sub_4BFD80`) |
| `g_mfps` | `sub_5124E0` | The menus' frame counter (Ctrl+F, `sub_5124E0` as a landmark) |
| `tooltip_draw` | `sub_5125B0` | Message Center Detail of the player file not 0 (`sub_5125B0`; not HUD, spec_interface_restante 4.2) |
| `next_text_box` | `sub_502C10` | Tab in a box that has the game's keyboard (`sub_502C10`) |
| `exit_menu_mouse` | `sub_4BB8D0`, `sub_4BB770` | … of Escape in the car under the game's mouse (`sub_4BB8D0`, `sub_4BB770` as landmarks; spec_pc_video 9.3) |
| `main` | `sub_4636A0`, `sub_4EF050` | The language dictionary before the interface reads its OSC (`sub_4636A0` before `sub_4EF050`; spec_langue 1.2) |
|  | `sub_4EA230` | No profile yet (`sub_4EA230`) |
|  | `sub_4EF050` | … first start's pages, the name box taking the keyboard (`sub_4EF050`) |
|  | `sub_533310`, `sub_4BDA30` | … the main menu, as the game's network frame does (`sub_533310`: `sub_4BDA30`, "Reset Main Nav Menu", MAIN MENU) |
|  | `sub_5BCD10` | … the kiosk's session has it too (`sub_5BCD10`) |
|  | `sub_54A440` | … back stops it until a session is left again (`sub_54A440`) |
|  | `sub_4BD440` | … no key while it is open, only its mouse (`sub_4BD440`) |
|  | `sub_4BCE50` | … 5 s after the finish, back to the monitor (`sub_4BCE50`) |
|  | `sub_5BCE00` | … pad or the screens moved since the frame before (`sub_5BCE00`) |
|  | `sub_4BD440`, `sub_5BCF50` | … button or a touch bring the main menu back (`sub_4BD440` -> `sub_5BCF50`) |
|  | `sub_4BCF20`, `sub_4BCE50` | … field's first car finished with No AI Control 0 (`sub_4BCF20` -> `sub_4BCE50`) |
|  | `sub_4C3BB0` | Typed in the monitor's chat box and entered there (its own action, `sub_4C3BB0`) |
|  | `sub_4BD440`, `sub_5BCF50` | The way back (`sub_4BD440` -> `sub_5BCF50`) |
|  | `sub_4BCF20` | … or the automatic return of No AI Control 0 (`sub_4BCF20`) |
|  | `sub_4390B0` | … rear look of the cameras watched on the monitor (`sub_4390B0` runs with the camera manager whatever the page: Rear Look, or Look Left and Right together with Alternate Rearlook Activation; spec_cameras 1.4) |
|  | `sub_4DDB30` | Start is the EXIT button (`sub_4DDB30`) |
|  | `sub_512C00` | Enter its EnterTarget, Escape its EscTarget (`sub_512C00`) |
|  | `sub_472580` | Day 1 is the player alone, the game's rule (`sub_472580`, spec_seances 6.1) |
|  | `sub_4BC3B0` | … bik first (`sub_4BC3B0`, movie.h) |
|  | `sub_452240` | PLAY REPLAY (`sub_452240`) |
|  | `sub_480A90` | … vehicle with the levels its entry's upgrade code gives (`sub_480A90`) |
|  | `sub_5BCB70` | … loop the kiosk's launch and its counter start again (`sub_5BCB70`) |
|  | `sub_5A6500` | The vehicles drawn at the frame's game clock (`sub_5A6500`) |
|  | `sub_543690` | … by the last frame's timeline, before the frame's views (`sub_543690`) |

## `game/main_autotest.c`

| Port | Game | Note |
|---|---|---|
| `autotest_replay` | `sub_4513A0` | … its file written again with its timeline (`sub_4513A0`) |

## `game/main_cmdtest.c`

| Port | Game | Note |
|---|---|---|
| `g_stepcmd` | `sub_461870` | … ..) act at every frame (`sub_461870` at the head of the world loop) |

## `game/main_draw.c`

| Port | Game | Note |
|---|---|---|
| `inside_widget` | `sub_4FD060`, `sub_501C10` | The game's test of a widget's rectangle (`sub_4FD060`, and the navbar's tabs, `sub_501C10`) |
| `widget_caption` | `sub_4FD4C0` | … a button's (Generic_Button_Normal and the classes built on it, `sub_4FD4C0`) |
|  | `sub_508B10` | … a text's (Generic_Text_Align_Left / Center / Right: justification 1, 2, 3 given by the factory, `sub_508B10`) |
|  | `sub_4FDED0` | … justification unless Caption2 starts with C, L or R (`sub_4FDED0`) |
| `NAV_SLIDE_US` | `sub_508530` | … 25 s of time (`sub_508530`) |
| `button_family` | `sub_4FD060` | A widget the press finds (`sub_4FD060`, spec_pages_osc 5 T1) |
| `draw_text_box` | `sub_507A30` | … one by one, the end of the text shows (`sub_507A30`) |
| `navbar_tab_text` | `sub_504850` | A tab's name (`sub_504850`) |

## `game/main_drive.c`

| Port | Game | Note |
|---|---|---|
| `car_input` | `sub_48B200` | "Press SPACE To Skip Formation Lap" (`sub_48B200`) |
|  | `sub_4390B0` | The game's glances take the commands' values (`sub_4390B0`) |
| `exit_box_over` | `sub_4BD440` | … of Escape over a multiplayer session that goes on (`sub_4BD440` pauses only off the network; the game's session loop runs the world and the vehicles with the box open) |

## `game/main_drive_tests.c`

| Port | Game | Note |
|---|---|---|
| `replay_key_command` | `sub_44AEC0` | The replay's command from the keys outside the studio (spec_replay 6.3, `sub_44AEC0`) |

## `game/main_menu.c`

| Port | Game | Note |
|---|---|---|
| `g_room_right` | `sub_4BFD70`, `sub_4BFD80` | … showroom took the right button's press, until a release (`sub_4BFD70`, `sub_4BFD80`) |
| `class_click` | `sub_4DDB30` | EXIT (`sub_4DDB30`, id 0x73) |
|  | `sub_4D8540` | BasicControlNav (`sub_4D8540`) |
|  | `sub_4DDB30` | LEAVE TRACK in a championship (`sub_4DDB30` type 116) |
| `tab_under` | `sub_4BFD60` | The showroom a left press goes to (`sub_4BFD60`) |
|  | `sub_512CD0` | The press goes to one widget, as any press (`sub_512CD0`) |
| `g_tip` | `sub_5125B0`, `sub_513ED0` | The floating tooltip of the game's mouse (`sub_5125B0`, `sub_513ED0` as landmarks; spec_pc_video 9.8.13) |
| `just_shift` | `sub_5BD950` | … a w x h box anchored at a point (`sub_5BD950`: 0 left, 1 right, 2 centred; 3 to 5 the same at the bottom; 6 to 8 centred vertically) |

## `game/main_perf.c`

| Port | Game | Note |
|---|---|---|
| `g_clock_state` | `sub_463F90`, `sub_4625A0` | … in the car and at the monitor alike (`sub_463F90` runs the simulation, `sub_4625A0`, in every frame whatever is shown: the driving views, the monitor or the other pages of a session) |
|  | `sub_48F620` | … 5 s per frame (`sub_48F620`, spec_perf 2.2, spec_commandes 11.3) |

## `game/main_session.c`

| Port | Game | Note |
|---|---|---|
| `kiosk_log` | `sub_5BCC50` | … h) ---------- The launch (`sub_5BCC50`) |
|  | `sub_5BCF50` | The way back (`sub_5BCF50`) |

## `game/mas.c`, `game/mas.h`

| Port | Game | Note |
|---|---|---|
| `mas_member_name` | `sub_5CFB00` | … s the game keeps it: the directory record's bytes up to the first NUL, whatever they are (`sub_5CFB00` reads the 256-byte records as they are; … |
|  | `sub_5CF9B0` | … `sub_5CF9B0`, the file search's, and `sub_547900`, the spotter's, compare the wanted … |
|  | `sub_547900` | … `sub_5CF9B0`, the file search's, and `sub_547900`, the spotter's, compare the wanted name with each record's name by th … |

## `game/matreg.c`, `game/matreg.h`

| Port | Game | Note |
|---|---|---|
| `k_generic` | `0x742990` | The game's generic materials (the table at `0x742990`, spec_modeles_voiture 6.1) |
| `matreg_mesh` | `sub_5D92A0` | … the first definition replaces this one (`sub_5D92A0` drops the one just read) |
| `k_tread` | `sub_590CB0` | The materials whose image follows the compound (spec_objets_etat 3; `sub_590CB0` looks them up by these names) |
| `matreg_car_end` | `sub_589120` | Renamed whoever registered it (`sub_589120` looks the name up) |
|  | `sub_589120` | … the 23 of the game's table) renamed apart (`sub_589120`) |
| `matreg.h` | `sub_5D92A0`, `sub_5D88D0`, `sub_5DB570` | * The game's registry of materials by name (spec_materiaux_textures 1; `sub_5D92A0`, `sub_5D88D0`, `sub_5DB570`) |
|  | `sub_589120` | … ..) are * renamed after their car's load (`sub_589120`) |

## `game/menu.c`, `game/menu.h`

| Port | Game | Note |
|---|---|---|
| `prop_nocase` | `sub_50E980` | … without case, as the game's widget reader compares them (`sub_50E980`) |
| `read_tip` | `sub_4FC8E0` | … the menu when the widget gives any, else 0 (the defaults of `sub_4FC8E0`) |
| `read_gizmo` | `sub_50E980` | … language of the dictionary read at the OSC's reading (`sub_50E980`, spec_langue 2.2) |
|  | `sub_4FDED0` | … or R without case, sets a text widget's justification (`sub_4FDED0`) |
|  | `sub_50E980` | … x,y) keys, in the file's order (`sub_50E980` adds each to the widget's list; the garage's basic sliders carry four) |
| `collect_tabs` | `sub_504850` | … the dictionary's key at each draw (`sub_504850`) |
| `read_navbar` | `sub_50A250`, `sub_50A180` | The CUSTOMDATA keys of the tabs' text (`sub_50A250` reads them; defaults of the vertical navbar's constructor, `sub_50A180`: scale 1, white text, a pulse of 0.75 s) |
| `own_offsets` | `sub_4FD0C0` | … own Offset keys reads them before its set's pairs (`sub_4FD0C0`: the own pair k while k is below their count, else the set's pair k) |
| `menu_load` | `sub_511950` | … takes the widgets of the page of that name (the last one of the menus' order, `sub_511950`) |
|  | `sub_5122F0` | … game draws, updates and searches those in its place (`sub_5122F0`) |
| `TipStyle` | `sub_50E980` | A widget's tooltip keys beyond TOOLTIP (spec_interface_restante 4.1; read without case, `sub_50E980`) |
| `Gizmo.attr_own` | `sub_50E980` | With its own Offset keys (read without case, in order; `sub_50E980`) |
| `Navbar.attribute` | `sub_504850` | The tabs' text (`sub_504850`) |
| `Page.pointer` | `sub_5122F0` | … page whose widgets this one shows, finds and updates (`sub_5122F0`; none in the installed OSC files) |
| `menu_gizmo_attribute` | `sub_4FD0C0`, `sub_4FD130`, `sub_4FD1A0` | … has more than k, else the set's k-th Offset_Pair (`sub_4FD0C0`, `sub_4FD130`, `sub_4FD1A0`) |

## `game/movie.c`, `game/movie.h`

| Port | Game | Note |
|---|---|---|
| `open_video` | `sub_5E5980`, `sub_5DE270` | … video of the menus, as the game opens one (`sub_5E5980`, `sub_5DE270`) |
| `PICS` | `sub_510640` | … copies each frame into a texture the GPU draws (`sub_510640`: A8R8G8B8, a square at least as large as the video, the video's part sampled; the port: a texture of the video's own size, the same texels) |
| `key_down` | `sub_48F2E0` | ---- the full-screen videos (`sub_48F2E0`) |
| `full_present` | `sub_510580` | One picture presented through the limiter (`sub_510580`: every picture of a video goes through Max Framerate) |
| `movie_play` | `sub_5E5CE0` | One frame (`sub_5E5CE0`) |
|  | `sub_48F2E0` | A full-screen video (`sub_48F2E0`) |
| `ANIMS` | `sub_505640` | ---- the menus' animated backgrounds (Generic_BinkAnimation and the widgets above it, `sub_505640`) |
| `movie_widgets_frame` | `sub_508020` | … its widget is gone (`sub_508020` closes it) |
| `movie_widget_draw` | `sub_506810`, `sub_515950` | … the video's width and height when it opens it (`sub_506810`: "binkASurf", `sub_515950`) |
| `MATVIDS` | `sub_5D1B20`, `sub_5D1350`, `sub_5E6030` | BIK textures) ---- The game (`sub_5D1B20`, `sub_5D1350`, `sub_5E6030`) |
| `movie.h` | `sub_48F2E0` | … and the * championship's, played over the whole interface (`sub_48F2E0`) |
| `MasLibrary` | `sub_5DE270` | … name, for a video its path does not give (`sub_5DE270`; spec_pc_video 9.15) |
| `movie_intro` | `sub_510150` | The start's videos (`sub_510150`, the first reading of the menus' file, whatever Play Movies) |
| `movie_championship_race` | `sub_4BDA30` | … race of the championship came back to the menus (`sub_4BDA30`; spec 9.15) |
| `movie_championship_track` | `sub_4BCDD0` | … bik (`sub_4BCDD0`, the season's next track chosen) |
| `movie_championship_start` | `sub_4BC3B0` | … the menus leave for a race of the championship (`sub_4BC3B0`) |
| `movie_none` | `sub_5DA390` | rFactor Dedicated.exe's Bink opener, which returns nothing |

## `game/nav.c`, `game/nav.h`

| Port | Game | Note |
|---|---|---|
| `mark_network` | `sub_4C32E0` | The game's rule (`sub_4C32E0`, spec_langue 1.7) |
| `nav_game_mode` | `dword_755B88` | Game modes, numbered as the exe (`dword_755B88`) |

## `game/net.c`, `game/net.h`, `game/net_internal.h`

| Port | Game | Note |
|---|---|---|
| `ini_set_value` | `sub_45C600`, `sub_447EE0` | … it, and written in the profile's file at once (the game writes the whole file with the profile, `sub_45C600` -> `sub_447EE0`: every key on its line, its comment after it) |
| `net_server_text` | `sub_447130` | Join Password and MOTD, as the game registers them (`sub_447130`) |
| `usable_peer` | `sub_5337D0` | … a peer's rate (`sub_5337D0`) |
| `Peer.svm` | `sub_526AE0` | … the fixed setup last sent to it (its file: sent again only when another one is due, `sub_526AE0`) |
| `g_hp` | `sub_461870`, `sub_528A10`, `sub_52D580` | … once he gave his car at a hot swap (as the game's host: `sub_461870`, `sub_528A10`, `sub_52D580` have no check of the host) |
| `g_lost_t` | `sub_533310` | … the game's network frame (`sub_533310`) |
| `net_car_latency` | `sub_4BA630`, `sub_524090`, `sub_524010` | A field car's latency as the labels show it (`sub_4BA630` -> `sub_524090`, `sub_524010`) |
|  | `sub_523610` | … a remote car's, its node's latency (`sub_523610`; the port's measure, the springs' own: on the server the client's round trip by half, on a client its own to the server by half) |
| `net_seating` | `sub_51E260`, `sub_51B0E0`, `sub_4B5F20`, `sub_4B5F30`, `sub_4B7070` | The seats of a car (`sub_51E260` -> `sub_51B0E0`, `sub_4B5F20`, `sub_4B5F30`, `sub_4B7070`) |
|  | `sub_532CE0` | … its drivers (the participant, then the passengers riding it: `sub_532CE0`) |
| `vehicle_of` | `sub_530560` | … best lap too, as every slot's record carries them (`sub_530560`'s laps word and time) |
|  | `sub_5278B0` | … on the server the passengers riding it (`sub_5278B0`: three at most after its participant) |
| `host_slots` | `sub_52C6E0` | Its record's code is its ready message's (`sub_52C6E0` runs on the host too, "Setting self as server node") |
| `banned` | `sub_5246C0` | … txt, "address unique-id name" a line (`sub_5246C0`) |
| `host_ready` | `sub_531170` | No slot in the race (`sub_531170`) |
|  | `sub_480B90` | Delay Vehicle Graphics (`sub_480B90`) |
|  | `sub_530560` | Its own record too (the game sends every node the joiner's, `sub_530560`) |
|  | `sub_530820` | … ub_530820: a joiner after the qualifying order was edited. |
|  | `sub_530820` | A driver coming back (`sub_530820`) |
| `results_names_watch` | `sub_532CE0` | … of a car this machine shows are its record's (the participant, then its co-drivers: the vehicle's drivers of the game, `sub_532CE0`) |
| `host_ride` | `sub_5278B0` | … a spectator rides a car or stops (class 3 subtype 39: the notice to the drivers of the car left and of the car taken, "is now riding with you." / "is no longer riding with you."; the vehicle's drivers made again with it, `sub_5278B0`) |
| `host_swap` | `sub_528A10` | (step 5's rest: or the host, who gave this car and rides it, as the game's: `sub_528A10` looks for a passenger of that name, the host's node among them) |
|  | `sub_461870` | Allow Hotswaps is the command's (`sub_461870`) |
|  | `sub_560670`, `sub_528670` | … a stop's DRIVER line swaps without it (`sub_560670` tests only that the driver rides the car, `sub_528670`) |
|  | `sub_461870`, `sub_528A10` | The game asks nothing of the co-driver's own car (`sub_461870`, `sub_528A10`: a passenger of the car; riding it needed its VEH installed, "Vehicle File Missing") |
|  | `sub_581220` | … his machine takes the slot's vehicle (`sub_581220`) |
|  | `sub_52D580` | The car is the co-driver's now (`sub_52D580`) |
|  | `sub_52D580` | … takes it here first, as a client's machine does (`sub_52D580`'s passenger with the take-over bit) |
| `net_passenger_select` | `sub_52D580`, `sub_52AE90` | A client's Passenger Select (`sub_52D580` -> `sub_52AE90`) |
| `client_swap_in` | `sub_581220` | The slot's car loaded now, during the countdown (`sub_581220` at the take-over makes the player's physics from the slot's vehicle, whatever car this machine chose: its VEH and its record's upgrade code) |
|  | `sub_52D580`, `sub_59F670`, `sub_572CE0` | The take-over (`sub_52D580`'s passenger with its bit: the car its own, the setup kept but for the steering lock and the brake pressure, the physics made again, then `sub_59F670`(0, 1) from the remote car and `sub_572CE0`'s inner state, "GO!") |
| `swap_frame` | `sub_528670` | The setup in parts (`sub_528670` with Driver Swap Setups: the garage's settings) |
|  | `sub_56B270` | The car's inner state (`sub_56B270`) |
|  | `sub_59F670`, `sub_47F770` | … car here at once, shown from its last state (`sub_59F670`(2, 1): the vehicle keeps its pose and becomes remote, its driver the co-driver, `sub_47F770`) |
|  | `sub_52D580` | … shown here as his, the host its passenger (`sub_52D580`) |
| `drop_peer` | `sub_52A480` | Its record kept for its return (`sub_52A480`) |
| `net_grid_edited` | `sub_4C1550`, `sub_522420` | Edit Grid's Accept on the host's page (`sub_4C1550` -> `sub_522420`) |
|  | `sub_530820` | … a joiner after it makes the server warn (`sub_530820`) |
| `cross_in` | `sub_5B2A90` | The server's safety car's crossings come for slot 104 (a client takes them, `sub_5B2A90`) |
| `net_send_setup` | `sub_4C2540` | The vote page's Setup (`sub_4C2540` code 167) |
|  | `sub_41A570` | A car of its own (`sub_41A570`) |
| `client_svm` | `sub_5BC880` | … at each arrival, the garage held to the FreeSettings (class 5 subtype 39 kept, `sub_5BC880`) |
| `host_fixed_watch` | `sub_5BC880` | … its own garage held with Fixed Setups (`sub_5BC880`) |
| `host_session_watch` | `sub_529880` | … every client follows it (spec_multijoueur 8.1: class 3 subtypes 0 and 44, `sub_529880`) |
|  | `sub_523EC0` | "Spectators Disallowed In Race" (`sub_523EC0`) |
| `relay` | `sub_534600` | … the client's car or to the car it views (`sub_534600`) |
|  | `sub_534600` | The safety car first while it leads (the game's start order on, `sub_534600`) |
| `client_send_car` | `sub_480780` | … 5 m/s (`sub_480780`) |
| `remote_pose` | `sub_5A7BD0` | … kept at its latest state's height over the ground (the game's remote cars collide with the track within Remote Vehicle Collision of the machine's own car, `sub_5A7BD0`; the port has no pass for them; with ~MP Grounded Cars at any distance) |
|  | `sub_5BF780` | … the target's velocities (the game's, `sub_5BF780`) |
| `hold_frame` | `sub_52A480` | … leaving drops it, his laps kept for a return (`sub_52A480`) |
| `net_host_start` | `sub_527D50`, `sub_5259A0` | … host applies its own information as a client does (`sub_527D50` -> `sub_5259A0`) |
| `net_close` | `sub_52C3D0` | … setup and the garage's hold go with the session (`sub_52C3D0` forgets the message) |
|  | `sub_529D70` | … the received setups go with the session (`sub_529D70`) |
| `net_client_ready` | `sub_52C6E0` | The ready message's code (`sub_52C6E0`) |
|  | `sub_585940` | Upgrades, the levels of the class package they score (`sub_585940`) |
| `cap_aids` | `sub_5259A0` | The server's aids cap the client's (spec_multijoueur 8.7, `sub_5259A0`) |
| `client_vehicle` | `sub_530820`, `sub_532CE0`, `sub_47F770` | … a co-driver riding it took it over (a hot swap; `sub_530820` keeps a vehicle whose VEH is the record's, `sub_532CE0` makes its drivers again and `sub_47F770` its current one) |
|  | `sub_532CE0`, `sub_5278B0` | … car's drivers, its participant then the passengers riding it (`sub_532CE0`, `sub_5278B0`) |
|  | `sub_530560` | … second name unloads the slot and loads it again (`sub_530560`) |
|  | `sub_530560` | The record's laps and best lap (the vehicle message's laps and time, `sub_530560`) |
|  | `sub_480B90` | Delay Vehicle Graphics (`sub_480B90`) |
| `client_clock` | `sub_52A1C0` | The clock (spec_multijoueur 11.1, `sub_52A1C0`) |
| `lq_take` | `sub_537590` | A server of another protocol's version answered the list (spec_multijoueur 3.2: the game lists every server whose game is rFactor, whatever its version, `sub_537590`, by its name alone, and refuses the join, "Incompatible game versions.") |
| `BOOK_MAX` | `sub_535950` | … .2): the game starts its Internet update (Multiplayer Enum Type 1) or its LAN update (0), `sub_535950`. |
| `g_rsock` | `sub_529A30` | The hosting test (the game's Hosting Test, `sub_529A30`: its matchmaker connected back to the host's ports; the port: a reachable port node is asked to send to them) |
| `net_lan_search` | `sub_535950` | "Starting LAN update on ports %d - %d" (`sub_535950`) |
| `net_list_busy` | `sub_4DDBE0` | … .." (`sub_4DDBE0`) |
| `net_list_stop` | `sub_4DE470` | Stop (REFRESHGAMELISTSTOP, `sub_4DE470`) |
| `net_bookmarks_load` | `sub_535520`, `sub_536A20` | ---- the favourites (bookmarks.xml, spec_multijoueur 1.3, 3.2; `sub_535520` reads, `sub_536A20` writes) |
| `net_session_lost` | `sub_533310` | … the main menu, as the game's network frame does (`sub_533310`, spec_multijoueur 8.8.1) |
| `net_list_refresh` | `sub_535950` | … list refreshed as the JOIN tab and Refresh do (spec_multijoueur 3.2, `sub_535950`) |
| `host_rank_rule` | `sub_447130` | RC Rank Type, Minimum and Maximum, registered with Multiplayer.ini (`sub_447130`; spec_multijoueur 3.4) |

## `game/net_cars.c`

| Port | Game | Note |
|---|---|---|
| `stop_pack` | `sub_5A7520`, `sub_491C60` | … game applies its crew's event to a remote car (`sub_5A7520`, `sub_491C60`: the replay's too) |
| `DMG_RING` | `sub_5A5250` | … 1), its dents among them (`sub_5A5250`: class 1 sub-type 7, its point and vector) |

## `game/net_admin.c`

| Port | Game | Note |
|---|---|---|
| `command_local` | `sub_52DD70` | Votes only with a dedicated server (spec_multijoueur 5.2: rFactor.exe's `sub_52DD70` looks at the server information's dedicated bit) |
| `mass_put` | `sub_526630` | A slot's penalty mass (`sub_526630`, on every machine) |
| `command_admin` | `sub_52DD70` | The administrator's commands on the server (spec_multijoueur 4.3; `sub_52DD70` runs them where the session is decided) |
|  | `sub_48A810` | … a number of laps over 1 for its length (`sub_48A810`) |
|  | `sub_529880` | … to the warm-up from the warm-up or the race (`sub_529880` with 6) |
|  | `sub_52DD70`, `sub_526630` | … 0 to 255 kg on the car (`sub_52DD70` -> `sub_526630`: class 2 subtype 6, the slot and the mass, applied on every machine: the driver's machine in its car's physics, every machine in its shown car's mass and its results' PenaltyMass) |
| `net_ai_room` | `sub_525DD0` | The server's AI cars held under Maximum AI (`sub_525DD0`) |

## `game/net_swap.c`

| Port | Game | Note |
|---|---|---|
| `driver_peer` | `sub_52D580`, `sub_52AE90`, `sub_461870`, `sub_528A10`, `sub_528670`, `sub_531170` | ---- passengers and driver swaps (spec_multijoueur 6.2; `sub_52D580`, `sub_52AE90`, `sub_461870`, `sub_528A10`, `sub_528670`, `sub_531170` cases 37 to 39) |
| `codriver_peer` | `sub_528430` | The co-driver peer of a slot's car named so (`sub_528430`: a passenger of that car whose name is the driver's) |
| `slot_driver_change` | `sub_52D580` | … slot s changes hands at a hot swap's time (`sub_52D580`) |
| `host_hand_ask` | `sub_461870` | A client's Driver Hot Swap (`sub_461870`) |
|  | `sub_528A10` | … co-driver riding it, the next driver after the current (`sub_528A10`: the passenger of that name) |
|  | `sub_528670` | " meanwhile, then the car's state and its setup (`sub_528670`) |
|  | `sub_581220` | … loads the slot's car meanwhile, whatever car he chose (`sub_581220`) |
|  | `sub_461870` | The host's own car too, as the game's host (`sub_461870` has no check of the host; step 5's rest) |
|  | `sub_560670` | A client's swap at a pit stop (`sub_560670`) |
|  | `sub_528A10` | … the car makes the swap at the stop's end (its service with the driver's time, then half a second: the time to him, class 3 subtype 38, `sub_528A10`) |
| `shown_from_own` | `sub_59F670` | … car becomes a field car shown from the network (the game's vehicle stays and becomes a remote one, `sub_59F670`(2, 1)) |

## `game/net_race.c`

| Port | Game | Note |
|---|---|---|
| `g_svm_serial` | `sub_5B3D30` | The game's message holds the garage's notches (class 5 subtype 38, `sub_5B3D30`) |
|  | `sub_5B77B0` | … svm (`sub_5B77B0`) |
| `g_svm_press` | `sub_4C2540` | the vote page's Setup pressed (its 3 s, `sub_4C2540`) |
| `svm_keep` | `sub_526750` | … another player sent, kept as the game keeps it (`sub_526750` with Keep Received Setups: 0 not accepted, 1 kept until the next track, 2 until the program ends, 3 for ever) |
|  | `sub_521680` | … see Received folder)" in the chat box (`sub_521680`) |
| `svm_relay` | `sub_524280` | The server's relay of a setup (`sub_524280`) |
| `g_replay_press` | `sub_4C2540`, `sub_522C50` | The game's Request Replay (APP_Button_Multiplayer_Request_Replay, `sub_4C2540` code 166 -> `sub_522C50`) |
|  | `sub_51F720` | … 14), which the server turns into its current replay (`sub_51F720`) |
|  | `sub_522C50` | … nothing on a server (`sub_522C50` asks only as a client) |
| `host_fixed` | `sub_5A71A0`, `sub_526AE0` | The server with Fixed Setups (`sub_5A71A0` -> `sub_526AE0`) |
|  | `sub_5BC880`, `sub_5BBAD0` | … assigns to the track and to that car's class (`sub_5BC880` for another player's car, `sub_5BBAD0`) |
| `nc_along` | `sub_41AEE0` | … its nearest waypoint's (the game's search, `sub_41AEE0`) |

## `game/net_migrate.c`

| Port | Game | Note |
|---|---|---|
| `MG_SILENCE` | `sub_4BDA30`, `sub_522940` | … back") ---- The game's server closes with its host (spec_multijoueur 8.8.1: `sub_4BDA30` -> `sub_522940`, "Connection lost" on the clients, the main menu 5 s later) |
| `back_proof` | `sub_52A480`, `sub_530820` | … game's server unloads a departed driver's car at once (spec_multijoueur 8.8: `sub_52A480` keeps his name, Unique ID, VEH, upgrade code and laps, and the same four at a later join outside a race get his laps back, `sub_530820`; in a race "Not Ready In Time For Race") |
|  | `sub_52D580` | … as a hot swap hands it to a co-driver (its state and its laps, `sub_52D580`'s way) |
| `hold_session` | `sub_52A480`, `sub_530820` | … in the other sessions the game's rule at once (spec_multijoueur 8.8, `sub_52A480`: the car unloaded, its laps kept for a join with the same name, Unique ID, VEH and upgrade code, `sub_530820`) |

## `game/net_listserver.c`

| Port | Game | Note |
|---|---|---|
| `reach_text` | `sub_529A30` | … the game's texts (`sub_529A30`) |

## `game/net_list.c`

| Port | Game | Note |
|---|---|---|
| `list_queue_frame` | `sub_538AC0` | … at most Concurrent Server Updates in flight (the game's larger of it and three times the declared download, `sub_538AC0`: no declared connection, ~MP Net Rate) |
| `g_sort_rev` | `sub_535BD0` | The list's sorts (spec_multijoueur 3.2: GAME NAME, PING, CIRCUIT, PLAYERS, RACE SERIES; Game List Sort Method 0 to 4, `sub_535BD0`) |

## `game/net_frame.c`

| Port | Game | Note |
|---|---|---|
| `client_join_steps` | `sub_4C1CD0` | The join page's 8 s (`sub_4C1CD0`) |
| `test_words` | `sub_529880` | … his car again after the server's change of session (`sub_529880` sends him to the monitor) |
| `host_samples` | `sub_52B900` | The server's own cars sampled into its pool (`sub_52B900`: every 0.01 s; the port at each frame with a step) |
| `host_peers` | `sub_61AC30` | The transport's 25 s of silence (`sub_61AC30`) |
|  | `sub_523CB0` | … the server's 300 s without a car state (`sub_523CB0`) |

## `game/net_receive.c`

| Port | Game | Note |
|---|---|---|
| `client_unreliable_in` | `sub_533310` | … clients only see their transport's session gone, "Connection lost" (`sub_533310`) |

## `game/netcar.c`, `game/netcar.h`

| Port | Game | Note |
|---|---|---|
| `share` | `sub_5C0B30` | The shares of the extrapolation (`sub_5C0B30`) |
| `path_frame` | `sub_5BF4C0` | A frame of the path (`sub_5BF4C0`) |
| `netcar_extrapolate` | `sub_5C0B30`, `sub_5BFC60` | The AI path's bend (Path Prediction, `sub_5C0B30` with `sub_5BFC60`) |
|  | `sub_5C0B30` | … extrapolated state of s at the common time t (`sub_5C0B30`, the AI path's bend with p's Path Prediction and path) |
| `spring_step` | `sub_524DA0` | … 025 s of the springs to the time t (`sub_524DA0`) |
|  | `sub_524CD0` | … stiffness at the latency's factor (`sub_524CD0`) |
|  | `sub_524A10` | … vertical one at least an eighth of that bound (`sub_524A10`) |
| `netcar_shown` | `sub_524CD0` | The factor of the springs (`sub_524CD0`) |
|  | `sub_524DA0` | The fixed sub-steps up to t (one a tick of the AI's 40 Hz, `sub_524DA0` in the game's tick) |
|  | `sub_5A6500` | … as the game carries every car to its time (`sub_5A6500`) |
| `netcar.h` | `sub_5C0B30` | … the state extrapolated to the time shown (11.2, `sub_5C0B30`) |
|  | `sub_524DA0`, `sub_524A10`, `sub_524CD0` | … 025 s (11.3, `sub_524DA0`, `sub_524A10`, `sub_524CD0`) |
| `netcar_take` | `sub_533AC0` | … session, or 5 s older than the one kept (spec_multijoueur 9.1, `sub_533AC0`) |


## `game/netdl.c`, `game/netdl.h`, `game/netdl_internal.h`

| Port | Game | Note |
|---|---|---|

## `game/netdl_host.c`

| Port | Game | Note |
|---|---|---|
| `item_walk` | `sub_51F720` | REPLAYFILE's symbolic request turned into the server's replay (`sub_51F720`) |

## `game/netproto.c`, `game/netproto.h`

| Port | Game | Note |
|---|---|---|
| `inner_q` | `sub_56B270`, `sub_572CE0` | The game's 120 bytes of a swap (`sub_56B270`, `sub_572CE0`) |
|  | `sub_433340` | … `sub_433340`'s rounding of (v - lo) k; … |
| `net_inner_unpack` | `sub_572CE0` | The bends back (`sub_572CE0`) |
| `find_in` | `sub_535520` | ---- the favourites' file (bookmarks.xml, `sub_535520`) |
| `NET_HZ_MAX` | `sub_52B900` | … 01 s (10.2, `sub_52B900`) |
| `NetVehicle.pit` | `sub_480190` | … .2) as the server searched them (`sub_480190`; the server's own search, carried so that every machine has the same: spec_multijoueur 8.10) |
| `NetVehicle.co_n` | `sub_5278B0` | … the passengers riding it (spec_multijoueur 6.2: the vehicle's drivers after its participant, four in all, `sub_5278B0`) |
| `NET_EV_STOP` | `sub_5A7520` | a car's pit stop as its machine serves it (the game applies its crew's event to a remote car, `sub_5A7520`) |
| `NetControl.sc` | `sub_5B29F0` | The safety car (class 3 subtypes 24 to 27 on a client, `sub_5B29F0`) |
| `NET_INNER_BYTES` | `sub_56B270`, `sub_572CE0` | The car's inner state at a driver swap (spec_multijoueur 6.2: the game's 120 bytes, `sub_56B270` packs them, `sub_572CE0` puts them back) |
|  | `sub_59F670` | … co-driver takes the car where his machine shows it (`sub_59F670`) |
| `NetInner.bend` | `sub_5728A0` | … .1 (the game's restore turns it into 5 degrees x bend, `sub_5728A0`) |
| `NetSwap.pit` | `sub_560670` | … the swap of a pit stop's DRIVER line (`sub_560670`) |
| `NetSwap.lap_open` | `sub_469E00` | With the state, the car's scoring (the game's scoring record, class 5 subtype 4, sent after it, `sub_469E00`) |

## `game/netsvm.c`, `game/netsvm.h`

| Port | Game | Note |
|---|---|---|
| `NETSVM_LINE` | `sub_5B3D30` | The game sends the garage's notches (`sub_5B3D30`) |
|  | `sub_5B77B0` | … svm file (`sub_5B77B0`) |
| `netsvm_file_base` | `sub_526750` | A file name made of a driver's name (the game names a received setup after its sender, `sub_526750`) |

## `game/objects.c`, `game/objects.h`

| Port | Game | Note |
|---|---|---|
| `OBJ_STEP` | `sub_4625A0`, `sub_558BF0` | … run in the game's world pass at 53 bits (`sub_4625A0`, `sub_558BF0`; spec_multicorps 23) |
| `objects.c` | `sub_444640`, `sub_443930`, `sub_443CA0`, `sub_4441B0`, `sub_558680`, `sub_558370`, `sub_558BF0`, `sub_559C50`, `sub_557A60`, `sub_557E50`, `sub_59AC10`, `sub_445A50` | … the game's CollObjects / DynMan / searchgrid code (`sub_444640`, `sub_443930`..`sub_443CA0`, `sub_4441B0`, `sub_558680`, `sub_558370`, `sub_558BF0`, `sub_559C50`, `sub_557A60`, `sub_557E50`, `sub_59AC10`, `sub_445A50` as landmarks) |
| `OBJ_RECS` | `sub_557A30` | an object's pass keeps 16 records (`sub_557A30`) |
| `ObjState.rp_state` | `sub_441C90` | the replay's state (`sub_441C90`, its +12) |
| `Obj.radius` | `sub_589790` | … its farthest vertex from the origin (`sub_589790`) |
| `Obj.reach` | `sub_558680` | its contact points' (`sub_558680`: out by the sag) |
| `Obj.wheel_x` | `sub_558370` | … half width and radius, the sag in (`sub_558370`) |
| `turn` | `sub_634B20` | … of angle \|w\| about w, applied to the axes (the body's `sub_634B20`) |
| `inv_inertia` | `sub_622FD0`, `sub_557620` | … 1/I) R^T applied to a world vector (`sub_622FD0`, `sub_557620`) |
| `world_inertia` | `sub_623100` | … the angular momentum of a spin (`sub_623100`) |
| `set_spin` | `sub_624710` | The spin set (`sub_624710`) |
| `list_drop` | `sub_445C40`, `sub_445CF0` | … its place taken by the last one (`sub_445C40`, `sub_445CF0`) |
| `wake_drop` | `sub_442240` | Out of the awake list (`sub_442240`) |
| `obj_list_asleep` | `sub_446470` | An object into the sleeping lists at its cells (`sub_446470`) |
| `obj_list_awake` | `sub_443E00` | Awake (`sub_443E00`) |
| `obj_list_sleep` | `sub_443E30` | Asleep (`sub_443E30`) |
| `obj_defaults` | `sub_557700` | Body defaults (`sub_557700`) |
| `objects_add` | `sub_5DC880` | The triangles in the mesh's own order (the game's test, `sub_5DC880`) |
|  | `sub_442B20` | Centre of gravity (`sub_442B20`) |
|  | `sub_443A50` | A sign's inertia is its mesh box's (`sub_443A50`) |
| `obj_mesh_points` | `sub_558680` | The contact points of a mesh object (`sub_558680`) |
| `obj_wheel_shape` | `sub_558370` | A wheel's nine points (`sub_558370`) |
| `wheel_points` | `sub_558470` | A wheel's points at its turn (`sub_558470`) |
| `objects_finish` | `sub_444640` | … grid's sleeping lists in the game's order of creation (`sub_444640`) |
| `wp_nearest` | `sub_41AEE0` | … waypoint as the game finds it for an object (`sub_41AEE0` with the collision widths; track_nearest_wp) |
| `obj_removable` | `sub_557890` | Taken away when stopped (`sub_557890`: the nearest waypoint searched again) |
|  | `sub_519CA0` | … a car's part always (`sub_519CA0`) |
| `obj_on_road` | `sub_558BF0` | On the road's surface (`sub_558BF0`) |
| `obj_event` | `sub_441C90` | … .28), then it is "written" (`sub_441C90`) |
| `objects_reset` | `sub_4440C0`, `sub_443E60` | The track's objects (`sub_4440C0`, `sub_443E60`) |
| `obj_wake` | `sub_443D40` | A sleeping object wakes (`sub_443D40`) |
| `obj_hit` | `sub_444000`, `sub_558B70` | An impulse J at the world point p (`sub_444000`, `sub_558B70`) |
|  | `sub_6248A0` | J / m) and its angular momentum (r x J, `sub_6248A0`) |
| `obj_move` | `sub_441BC0`, `sub_557810` | An object moved by d along n (`sub_441BC0`, `sub_557810`) |
| `Hit` | `sub_558BF0` | ---------- the ground (`sub_558BF0`) |
| `forces` | `sub_558BF0` | Forces of one evaluation at the given state (`sub_558BF0`) |
| `obj_step` | `sub_558BF0`, `sub_623410`, `sub_623640` | … 5 ms by the midpoint (`sub_558BF0` over the body's `sub_623410` and `sub_623640`) |
|  | `sub_559C50` | … through the world inverse inertia of the new axes (`sub_559C50`) |
|  | `sub_557810` | … moved is also where the next travel segment starts (`sub_557810` writes it there) |
| `obj_advance` | `sub_559C50` | One awake object at the pass (`sub_559C50`) |
| `objects_advance` | `sub_446430` | The awake lists of the cells are made again (`sub_446430`) |
|  | `sub_441F00` | … written again at the next frame of a recording (`sub_441F00`) |
|  | `sub_441C90`, `sub_443E30` | It leaves (`sub_441C90`, `sub_443E30`) |
|  | `sub_4625A0` | The 40 Hz pass, in the game's order (`sub_4625A0`) |
| `cb_candidates` | `sub_59AC10` | ---------- contacts with a car (spec_collisions_joueur 12.1, 12.2; `sub_59AC10`) |
|  | `sub_446940` | The query of a car's pass (`sub_446940`) |
| `tri_inside` | `sub_5DC310` | … b - a)) as the game tests it (`sub_5DC310`) |
| `obj_cut` | `sub_5DC880` | … ends[] against an object's CollTarget triangles at its pose (`sub_5DC880`) |
| `cb_cut` | `sub_441A70` | A sign (spec 12.2; `sub_441A70` case 2) |
| `cb_vertex` | `sub_59AC10` | Cone, post, wheel, wing, part (spec 12.1; `sub_59AC10`) |
| `cb_react` | `sub_444000` | The object's side of a car's record (`sub_444000` for the object) |
| `OORec` | `sub_557A60`, `sub_557E50` | ---------- objects against objects (`sub_557A60`, `sub_557E50`) |
| `g_part_src` | `sub_445A50`, `sub_443510`, `sub_4418D0`, `sub_444220` | ---------- the cars' parts (spec_circuits 4.9; `sub_445A50`, `sub_443510`, `sub_4418D0`, `sub_444220`) |
| `obj_part_make` | `sub_443510` | … a car's piece set up from the car's instance (`sub_443510` on it) |
|  | `sub_4418D0` | … when given, the damage file's seven values over them (`sub_4418D0`) |
|  | `sub_441730` | … pivot gets where its instance was (its grid centre until the next pass, `sub_441730`) |
| `obj_part_wake` | `sub_443E00` | Into the awake list (`sub_443E00`) |
| `cb_launch` | `sub_445A50`, `sub_444220` | A piece knocked off (physics.c through PhysObjects.launch; `sub_445A50`, `sub_444220`) |
|  | `sub_444220`, `sub_624710` | … angular momentum from it with the axes just set (`sub_444220`: the pose, then `sub_624710`) |
|  | `sub_443E00` | A wake (`sub_443E00`) |
| `g_rp_all_t` | `sub_441F00` | Each frame of a recording (`sub_441F00`) |
| `obj_take_event` | `sub_444220` | … object back in the recorded state and wakes it (`sub_444220`) |
|  | `sub_445660`, `sub_443510` | … is first set up again from the car's instance (`sub_445660` -> `sub_443510`: the type's and the GDB's values, not the damage file's) |
| `objects_car_enter` | `sub_480B90`, `sub_481980` | The cars in the search grid (`sub_480B90`, `sub_481980` as landmarks) |
| `ObjPartMesh.big` | `sub_558680` | … vertices of its largest mesh the contact points take (`sub_558680`'s choice, in order) |
| `objects_replay_frame` | `sub_441F00` | Each frame of a recording (`sub_441F00`) |

## `game/omni.c`, `game/omni.h`

| Port | Game | Note |
|---|---|---|
| `omni_scene_light` | `sub_5EE120`, `sub_5EE1D0` | The colour already x its intensity, then once more (`sub_5EE120`, `sub_5EE1D0`) |
| `omni_session_start` | `sub_5C3C80` | ---- the night lamps (spec 5, `sub_5C3C80` as a landmark) |
| `omni_take` | `sub_5CF650`, `sub_5EE7C0` | A group's Light line (spec_scene_reflets 6, `sub_5CF650`, `sub_5EE7C0`) |

## `game/opponents.c`, `game/opponents.h`

| Port | Game | Note |
|---|---|---|
| `Cmp` | `sub_4703F0` | The game's merge sort on a list (`sub_4703F0` and the vehicles' list sort) |
| `opponents_draw` | `sub_47C580` | The candidates by Description, without case (`sub_47C580`) |
|  | `sub_46CD80` | Its key (`sub_46CD80`) |
|  | `sub_471480` | … the keys ascending, ties the right first (`sub_471480`) |
| `opponents.h` | `sub_471B20`, `sub_47C580`, `sub_46CD80`, `sub_471480` | The game's draw of the opponents (`sub_471B20` "GenerateOpponents", `sub_47C580`, `sub_46CD80`, `sub_471480`; spec_carriere.md 4) |

## `game/particles.c`, `game/particles.h`

| Port | Game | Note |
|---|---|---|
| `g_drop_mix` | `sub_5BD2A0` | … drops' offsets mix the wall clock in the game (`sub_5BD2A0` as a landmark) |
| `particles_random_tables` | `sub_5BD200` | The game's two shared tables of 256 (`sub_5BD200` as a landmark) |
| `particles_parse` | `sub_49BD00` | The word anywhere in the line, whatever its case (`sub_49BD00`) |
|  | `sub_49BD00` | … + S + D when the envelope is given (`sub_49BD00`) |
| `same_reaction` | `sub_49AE90` | … one reaction (`sub_49AE90`) |
| `cap_at` | `sub_5EC0F0` | An internal system must be a Plane (`sub_5EC0F0`: "Plane is the only supported type"; Box and Cross alone make none) |
| `unit_random` | `sub_498060`, `sub_49C5E0` | A unit axis from three reads (`sub_498060`, `sub_49C5E0` as landmarks) |
| `particles_smoke` | `sub_4986A0` | A smoke (`sub_4986A0` as a landmark; spec_effets_restants 7.2) |
| `particles_spray` | `sub_498480` | A spray (`sub_498480` as a landmark; spec_meteo 4.3; spec_effets_restants 7.2) |
| `particles_sparks` | `sub_4991E0` | A spray of sparks (`sub_4991E0` as a landmark; spec_effets 10.2; spec_effets_restants 1.3) |
| `particles_mark` | `sub_49B1E0` | The game's corners (`sub_49B1E0`) |
| `particles_wallskid` | `sub_499A90` | Axis 2 = n x axis 1, normalised (`sub_499A90` as a landmark) |
| `trail_quad` | `sub_498E00`, `sub_498C40` | A trail quad (drops, sparks; `sub_498E00`, `sub_498C40` as landmarks) |
| `FLOW_CARS_MAX` | `sub_498870`, `sub_4989D0`, `sub_49D060`, `sub_49CCC0`, `sub_49D6C0`, `sub_49D360` | ---- the flow round the cars (spec_effets_restants 5; `sub_498870`, `sub_4989D0`, `sub_49D060`, `sub_49CCC0`, `sub_49D6C0`, `sub_49D360` as landmarks) |
| `particles_flow_cars` | `sub_4979B0` | … z of their centre, as the game keeps them (`sub_4979B0`) |
| `flow_sphere` | `sub_498870` | … inside is pushed out along that normal and narrows (`sub_498870`) |
| `flow_box` | `sub_4989D0` | Round a car's box (`sub_4989D0`) |
| `rain_quads` | `sub_49D360` | The fall (`sub_49D360`) |
| `stamp_quad` | `sub_5EB920`, `sub_5C7EC0` | The quad of a non-deformable particle (`sub_5EB920`, `sub_5C7EC0` as landmarks; spec_effets_restants 4) |
| `marks_age` | `sub_499E00` | … its factor - age / Duration), 0 past it (`sub_499E00` as a landmark) |
| `particles_draw` | `sub_5EB7F0` | … ground marks take the depth bias Overlay Z Bias (`sub_5EB7F0`) |
| `PartReaction` | `sub_49BD00`, `sub_4982F0`, `sub_49B110` | A Reaction= of the TDF (reader `sub_49BD00`, defaults `sub_4982F0` and `sub_49B110` as landmarks; spec_effets 2.1) |
| `particles_declare` | `sub_49AE90` | … lines whose values are all equal are one reaction (`sub_49AE90`) |

## `game/physics.c`, `game/physics.h`, `game/physics_internal.h`

| Port | Game | Note |
|---|---|---|
| `PL_FUEL_DENSITY` | `sub_572E80`, `sub_57F6F0` | … 74 (`sub_572E80`, `sub_57F6F0`; spec_freins_moteur 5) |
| `PL_PI` | `dbl_673F38`, `dbl_6EFB58`, `dbl_6EFE58`, `dbl_673F30` | … 2 / pi and 2 pi are its doubles (`dbl_673F38`, `dbl_6EFB58`, `dbl_6EFE58`, `dbl_673F30`) |
|  | `dbl_6EFB08` | … 017453292519943295 (`dbl_6EFB08`) |
| `PL_GRAVITY` | `dbl_6EFDD0`, `dbl_6A7CA0` | … 81 (`dbl_6EFDD0`, and -9.81 `dbl_6A7CA0`) |
| `AI_PREP_GRAVITY` | `sub_5A1630` | The AI's preparation (`sub_5A1630`) |
|  | `dbl_6EFDD0` | … 81 (`dbl_6EFDD0`) |
|  | `flt_6A807C`, `sub_598D90` | … 8100004 (`flt_6A807C`, `sub_598D90`) |
| `GROUND_UP` | `sub_592930` | … hub, accepting no surface more than this above it (`sub_592930` as a landmark, spec_ia_pneus 3.8) |
| `WHEEL_BEND_MAX` | `sub_5728A0` | A bent wheel (spec_annexes_physique 7.5, `sub_5728A0`) |
| `Tyre.ai_shape` | `sub_5A0870` | The AI tyre's curve (`sub_5A0870`, ai_shape_set) |
| `Wheel.PR_PAIR` | `sub_5A9470`, `sub_57F6F0` | … its car's wheel blocks with %lf and keeps them (`sub_5A9470`, `sub_57F6F0`; spec_multicorps 20) |
| `Wheel.brake_temp` | `sub_569330` | disc, K (the game's, `sub_569330`) |
| `Wheel.ai_fy` | `sub_597890` | … its side force of the last pass, N (the game's wheel +388, read by `sub_597890`) |
| `Wheel.ai_ks` | `sub_5A1630` | AI corner as the game prepares it (`sub_5A1630` as a landmark, spec_ai_physics 2.3) |
|  | `sub_59C540` | … ground) and the rate its change is read with (1 / the pass of the last call; both 0 after a placement, so the passes of the call after it read no change of compression, `sub_59C540` as a landmark) |
| `Wheel.ai_share` | `sub_5A1630` | … setup's CGRight and CGRear alone, the fuel left out (the object's wheel +0x1AC, set by the preparation, `sub_5A1630` as a landmark) |
| `Wheel.ai_xr` | `sub_592930`, `sub_596B60` | … the game's wheel +0x7C, its telemetry's mSuspensionDeflection (`sub_592930`, `sub_596B60` as landmarks) |
| `Damage.part_coll` | `sub_5A8C90` | The pieces' own values for the objects they become (`sub_5A8C90`: xxxMassInertia, xxxCollParams; mass, inertia, spring, damper, friction) |
| `Damage.cover` | `sub_587FD0` | … 0-11) whose instance it names (`sub_587FD0`) |
| `Damage.bend` | `sub_5728A0` | … bent wheels, in double as the game keeps them (`sub_5728A0`) |
| `AeroTable` | `sub_5AB930` | … aero with %lf and keeps them for its car (`sub_5AB930`; spec_multicorps 20) |
| `Trans.delay` | `sub_577170` | … shift delay, s (read and counted in double: the game's 53-bit pass, `sub_577170`) |
| `Trans.seq_dir` | `sub_57BE30` | The player's object's memory of its commands (`sub_57BE30`, spec_commandes 4.2, 4.4) |
| `AiAero` | `sub_5A1630` | The aero elements as the AI's preparation reads them (`sub_5A1630` as a landmark, spec_ai_physics 16) |
| `Car.PR_PAIR` | `sub_571F60` | … the top of SteerLockRange, radians: the player's in double as the game's range reader and `sub_571F60` work them out (the range's ends x 0.017453292519943295, then min + st … |
|  | `dbl_9D5C80` | … player's counted in double as the game's session time (`dbl_9D5C80`) |
| `Car.arb` | `sub_5AA2F0`, `sub_5AA350` | the anti-roll bars' values, front and rear (`sub_5AA2F0`, `sub_5AA350`) |
| `Car.ai_idle_w` | `sub_5A1630` | The AI object's engine speeds in rad/s (`sub_5A1630`, ai_mark) |
| `Car.ai_up_w` | `sub_5A1630` | the AI's upshift speed, rad/s (+0x3244, `sub_5A1630`: the stored limit x UpshiftAlgorithm) |
| `Car.tc_grip` | `sub_57F6F0` | … double as the game's preparation copies its HDV's doubles (`sub_57F6F0`) |
| `Car.ai_cg` | `sub_5A1630` | … object's CG in car space, fixed by the preparation (`sub_5A1630` as a landmark) |
| `Car.bias_n` | `sub_56C040`, `sub_56C1F0`, `sub_56C1B0` | The onboard adjustments (spec_commandes 6.1, 6.2; `sub_56C040`, `sub_56C1F0`, `sub_56C1B0`) |
| `Car.ai_even` | `sub_598D90`, `sub_59B4F0`, `sub_59B670`, `sub_59B3C0` | … its tables to build again (ai_redo: an aero hit, a wing lost, a repair; the game builds them at once, `sub_598D90` from `sub_59B4F0`, `sub_59B670`, `sub_59B3C0`; the controller does it after the car's passes, phys_ai_take_redo) |
| `Car.ai_acc_l` | `sub_5A1290` | AI sleep (`sub_5A1290`, spec_ai_physics 12) |
| `Car.ai_plane` | `sub_5A1630`, `sub_597FB0` | AI suspension (`sub_5A1630`, `sub_597FB0` as landmarks) |
| `Car.ai_ae` | `sub_5A1630`, `sub_593820` | AI aero (spec_ai_physics 16; `sub_5A1630` and `sub_593820` as landmarks) |
| `Car.ai_cd0` | `sub_5A1630` | The aero damage's references (`sub_5A1630`, the object's +0x332C, +0x3330, +0x3334) |
| `Car.ai_kt` | `sub_598D90` | The tables' drag (`sub_598D90`, the object's +0x37F4) |
| `Car.ballast` | `sub_572E80` | … with the aids' weight penalties for the player's car (`sub_572E80`) |
|  | `sub_526630`, `sub_5A1630` | … `sub_572E80`), in the mass of an AI object (`sub_526630`, `sub_5A1630`) |
| `Car.ai_thr_fuel` | `sub_5A1290`, `sub_597890` | … of its last pass, 0 with an empty tank (`sub_5A1290`, `sub_597890` as landmarks) |
| `Car.shift_up` | `sub_5952D0` | … the change running is an upshift (the game's +0x3236, `sub_5952D0`) |
| `Car.scr_vol` | `sub_59DD00` | The body scraping of its last collision pass (sound 39, `sub_59DD00`) |
| `g_tab_u` | `sub_5BD200`, `sub_5BD340` | ---------- the game's shared draws (`sub_5BD200`, `sub_5BD340` as landmarks) |
|  | `sub_5BD340` | Its "normal" draw (`sub_5BD340`) |
| `tab_normal` | `sub_5BD340` | The game's centred draw of unit spread (`sub_5BD340`) |
|  | `sub_5BD2A0` | … one u of the counter as the game's does (`sub_5BD2A0`) |
| `VehDef.code` | `sub_585CE0` | those levels as the upgrade code (`sub_585CE0`) |
| `VehDef.setup` | `sub_5B91C0` | an AI definition's setup file (`sub_5B91C0`) |
| `PIT_VALUES` | `sub_595FE0`, `sub_596010` | The pit crew's values on the player's car (`sub_595FE0`, `sub_596010`, spec_stands 8.10) |
| `phys_apply_impulse` | `sub_5A7780`, `sub_572390`, `sub_568B40` | … push is a jolt of the force feedback too (`sub_5A7780` -> `sub_572390` -> `sub_568B40`) |
| `ai_torque_parts` | `sub_5A1630`, `sub_597410`, `sub_597450`, `sub_5974F0` | The AI object's engine torque (spec_ai_physics 28; `sub_5A1630`, `sub_597410`, `sub_597450` and `sub_5974F0` as landmarks) |
| `ai_skill_of` | `sub_59E800`, `sub_598D90`, `sub_592B30` | … object, on its tyres' grip G and its tables (+0x3620; `sub_59E800`, `sub_598D90`, `sub_592B30` as landmarks) |
|  | `sub_5A1630` | … every object's preparation sets it to 1 (`sub_5A1630`) |
|  | `sub_5A0750` | … , `sub_592B30` as landmarks): every object's preparation sets it to 1 (`sub_5A1630`) and only `sub_5A0750` changes it, called by the controller's set-up (`sub_430000`) for a car … |
|  | `sub_430000` | … only `sub_5A0750` changes it, called by the controller's set-up (`sub_430000`) |
| `Head.held_dp` | `sub_5A6500`, `sub_57EB20`, `sub_5927C0` | … each frame only for a vehicle of type 0 (`sub_5A6500` case 0 -> `sub_57EB20`, `sub_5927C0`) |
| `ai_tyre_rate` | `sub_583D50`, `sub_5A1630`, `sub_5A0870` | AI vertical tyre rate (`sub_583D50`, which the AI's preparation `sub_5A1630` and its tyre's fitting `sub_5A0870` call with the setup's pressure, as landmarks) |
| `ai_radius_mount` | `sub_5A0870` | AI effective radius as a tyre is mounted (`sub_5A0870` as a landmark) |
| `place_core` | `sub_4625A0`, `sub_5A7BD0` | … no body scraping until its next pass (the game's parked car has its records treated, none, at every general pass, the monitor's included: `sub_4625A0` -> `sub_5A7BD0`) |
|  | `sub_59C540` | A placement wakes an AI car (`sub_59C540` as a landmark) |
|  | `sub_5A1630` | … 16 (`sub_5A1630`) |
| `engine_output` | `sub_597450`, `sub_597890` | … and the pass's pedal, the table's as it is (`sub_597450`, from `sub_597890`; spec_ai_physics 37.2) |
|  | `sub_59E800` | … the tank itself empties once a second (phys_ai_second, `sub_59E800` as a landmark) |
|  | `sub_597450` | … with the car as the game's +0x3198 and +0x319C (`sub_597450`) |
| `relief_k` | `sub_49A1E0` | The material's wave number as the game keeps it (`sub_49A1E0` as a landmark) |
| `g_ffb_jolt` | `sub_568B40` | … world), summed in double as the game sums them (`sub_568B40`) |
|  | `sub_5A7780`, `sub_572390` | … collision passes and those another car's pass gives it (`sub_5A7780` calls `sub_572390` for the player as A and as B; spec_finitions_pc 5) |
| `JACK_K` | `sub_596180`, `sub_56B0D0` | … player's car on four jacks under body points 0-3 (`sub_596180`, `sub_56B0D0`) |
|  | `sub_57F6F0` | … +0x2114 + 8j) is written by the car's preparation (`sub_57F6F0`, the loop that gives the 12 body points their first height: the same value goes to both) |
| `phys_set_jacks4` | `sub_56B0D0` | The game's anchor, one double summed in its order (`sub_56B0D0`) |
| `player_controls` | `sub_57B810` | … above 8 m/s nothing (`sub_57B810`, spec_contact 16.12) |
| `MbCar.wheel_ter` | `sub_4AA060`, `sub_593310` | and its material (the force feedback reads it, in the air too: `sub_4AA060` through the vehicle's copy, `sub_593310`) |
| `request_gear` | `sub_5952D0` | The AI's change (`sub_5952D0`) |
|  | `sub_5A1630` | UpshiftClutchTime / 2, or DownshiftDelay + DownshiftClutchTime / 2 (the times `sub_5A1630` prepares; until 16 November 2026 the delay alone) |
|  | `sub_597890` | … one engaged) raises its flag, which the driveline reads (`sub_597890`) |
|  | `sub_5952D0` | Every request ends a launch (`sub_5952D0`: the clutch fraction back to 1, the launch's flag cleared) |
|  | `sub_5952D0` | … reverse the game's engaged gear is -1, not 0 (`sub_5952D0`) |
| `player_steer` | `sub_57BE30` | … v / V_r) pi) (`sub_57BE30`) |
| `integrate` | `sub_4625A0` | … the objects' advance and their pass around the player's (`sub_4625A0`) |
| `PhysInput.clutch` | `sub_4AD200`, `sub_57BE30` | … step as the game's input layer gives its step (`sub_4AD200` -> `sub_57BE30`, spec_commandes 4.1) |
| `PhysInput.ai_engine_cut` | `sub_595500` | An AI car's engine cut before the call (`sub_595500`: a retiring car at its 5 s checks in a race) |
| `PhysInput.ai_first_timer` | `sub_5952D0` | … in a race in the second after the green (`sub_5952D0`) |
| `PhysInner` | `sub_56B270`, `sub_572CE0` | The car's inner state a driver swap hands over (spec_multijoueur 6.2: the game's 120 bytes, `sub_56B270` on the driver's machine, `sub_572CE0` on the co-driver's) |
| `phys_set_contact_hook` | `sub_4243C0` | … the caller's reaction (`sub_4243C0` as a landmark) |
| `phys_ai_first_gear_ready` | `sub_5952D0` | … l (box free, no change running, neutral engaged, first not already asked): the case where `sub_5952D0` may draw the green's timer (PhysInput.ai_first_timer). |
| `PhysObjects.launch` | `sub_5A5250`, `sub_445A50` | … off a car by the damage of a record (`sub_5A5250` -> `sub_445A50`) |
| `PHYS_SHEET_POINTS` | `sub_4EAA70` | The vehicle sheet's figures (`sub_4EAA70`) |
| `PhysImpact.rec_kind` | `sub_5A7BD0` | A record of the player's own collision pass (the results' Incident stream, `sub_5A7BD0`) |
| `PhysDent` | `sub_5A5250`, `sub_58FB40` | … dents every car's body at each damage past AeroMin (`sub_5A5250` -> `sub_58FB40`) |
| `PhysPartModel` | `sub_590CB0`, `sub_5A1630` | The loaded car's race model (`sub_590CB0`, `sub_5A1630`) |
| `PhysAidCtx.arcade_hold` | `sub_57BE30` | ArcadeSupport (PLR, `sub_57BE30`'s mode 3, spec_petits_systemes 1) |
| `PhysTelem` | `sub_596F10`, `sub_596BA0`, `sub_596B60` | TelemInfoV2 holds for a car on the AI's physics (type 1; `sub_596F10`, `sub_596BA0`, `sub_596B60` as landmarks) |

## `game/physics_aero.c`

| Port | Game | Note |
|---|---|---|
| `aero_place` | `sub_57F6F0` | The game's preparation (`sub_57F6F0`) |
| `aero_wake` | `sub_578840` | … from the body's CG and takes z0 = o_z (car +0x1E40, `sub_578840`: the whole car's CG aimed at less the body's) |
| `phys_draft_point` | `sub_593310` | The loaded car's point and acceleration for the wakes (`sub_593310`, spec_aero_joueur 10.4) |
|  | `sub_593310`, `sub_598880` | … an AI car: its last pass), as the game's `sub_593310` / `sub_598880` keep it for the wakes. |
|  | `sub_593310` | … at its whole CG aimed at by the placement (body CG + R o, `sub_593310`) |

## `game/physics_ai.c`

| Port | Game | Note |
|---|---|---|
| `ai_tyre` | `sub_592B30` | … the coupling's factor (`sub_592B30`, spec_ai_physics 12) |
|  | `sub_5A0870` | S) u + S, S the tyre's initial slope (ai_shape_set, `sub_5A0870`) |
| `ai_driven_mean` | `sub_598880`, `sub_597780` | … driven wheels' mean spin as the game forms it (`sub_598880`, the object's +0x30EC; `sub_597780`) |
| `ai_engine_follow` | `sub_598880` | The engine follows the wheels it is geared to (`sub_598880`, spec_ai_physics 28.6, 33) |
|  | `sub_598880` | The launch in 1st (`sub_598880` as a landmark, spec_garage 3.7) |
|  | `0x598C84` | The run-down as the game's (`0x598C84`) |
| `ai_driveline` | `sub_597890` | The AI's starter (`sub_597890`, at each of its passes) |
|  | `sub_595480` | … the field's engines start at once (`sub_595480` with 1) |
|  | `sub_598880` | A stopped engine stays stopped (`sub_598880` as a landmark: the engine's speed is only worked out while it turns and has fuel) |
|  | `sub_597780`, `sub_59D770` | The change's regulator (`sub_597780`, from `sub_59D770` at the start of each pass) |
|  | `sub_597890`, `sub_598880` | … engine's torque of the pass times the clutch fraction (+0x323C, `sub_597890`: the torque the pass keeps, +0x318C, which the free engine turns on, `sub_598880`) |
|  | `sub_597890`, `sub_5952D0` | The second half of an upshift (`sub_597890`, the flag +0x3236 set by the request, `sub_5952D0`) |
|  | `sub_598880` | … the engine turns its own and the clutch's inertia (`sub_598880` as a landmark: the object's +0x3170, 1 / (EngineInertia + ClutchInertia), as for the stopped engine) |
|  | `sub_598880` | … plus the boost's step in neutral as in gear (`sub_598880`; spec_ai_physics 37.2) |
|  | `sub_597890` | The launch in 1st (`sub_597890` as a landmark) |
|  | `sub_59D770` | … engine's inertia in any gear engaged, the launch's too (`sub_59D770`: at each change of the gear engaged, each driven wheel's inertia + ratio^2 x (EngineInertia + ClutchInertia) x its share) |
|  | `sub_598880` | … . the limiter (`sub_598880` as a landmark) |
|  | `sub_597890` | What reaches the wheels (`sub_597890`) |
|  | `sub_597890` | … are floats in rad/s compared exactly, with no tolerance (`sub_597890`) |
|  | `sub_5A1630`, `sub_597890` | … 2 of it, each rear wheel RearSplit / 2 (`sub_5A1630`, `sub_597890` as landmarks, spec_ai_physics 11; the setting's value, 0 without its range) |
|  | `sub_5A1630`, `sub_597890` | The lock's rate (`sub_5A1630`, its +0x3138 for each gear; `sub_597890` as landmarks, spec_ai_physics 25) |
| `AiRates` | `sub_5A1630` | … call, as the game prepares them with the car (`sub_5A1630` as a landmark, spec_ai_physics 2.3, spec_ia_pneus 3.5) |
| `ai_wheel_spin` | `sub_5931E0` | … wheel's spin over a pass, after the body's integration (`sub_5931E0` as a landmark) |
| `step_ai` | `sub_593820`, `sub_597890`, `sub_597FB0`, `sub_5A1290` | Aero first, as the game's pass runs it (`sub_593820` before `sub_597890` and `sub_597FB0`, `sub_5A1290` as landmarks) |
|  | `sub_593820` | The intake's speed of an AI car (`sub_593820` as a landmark) |
|  | `sub_597FB0`, `sub_592930` | Suspension, as the game's pass runs it (`sub_597FB0` and `sub_592930` as landmarks; spec_ai_physics 2.3, spec_ia_pneus 3.5 and 3.8) |
|  | `sub_597FB0` | The heights at the undertray's front and rear points (spec_ia_suspension 3 point 5, `sub_597FB0` as a landmark) |
|  | `sub_592B30` | Tyres (`sub_592B30` as a landmark, spec_ai_physics 2.4) |
|  | `sub_597FB0` | The contact's velocity is the wheel point's (the point at the hub's height the suspension reads, `sub_597FB0` as a landmark) |
|  | `sub_592B30` | The game's tyre (`sub_592B30` as a landmark) |
|  | `sub_592B30`, `0x592F39`, `0x592F6D` | … cos a, +sin a) (`sub_592B30`, `0x592F39` to `0x592F6D`, the force along the wheel along f) |
|  | `sub_592B30` | The cut (`sub_592B30`) |
|  | `sub_592B30` | The coupling (`sub_592B30`) |
|  | `sub_598880` | Rigid body, as the game integrates it (`sub_598880` as a landmark, spec_ai_physics 2.8) |
|  | `sub_60C4F0` | … the angle h x spin about the spin's axis (`sub_60C4F0` as a landmark) |
| `ai_call_passes` | `sub_595500` | The engine cut by the controller (`sub_595500`) |
|  | `sub_5A1290` | Sleep (`sub_5A1290` as a landmark, spec_ai_physics 12) |
|  | `sub_5A1290` | The pass's pedal (+0x2934, `sub_5A1290`) |
|  | `sub_597890`, `sub_597450` | … the engine's torque reads it (`sub_597890`, `sub_597450`: 0 with an empty tank) |
|  | `sub_5A1290` | After the call's passes (`sub_5A1290` as a landmark) |

## `game/physics_ai_caps.c`

| Port | Game | Note |
|---|---|---|
| `ref_q` | `sub_595580`, `sub_46C6F0` | The part of the pass's tick before a line (`sub_595580` from the scoring's crossing, `sub_46C6F0`; spec_collisions_joueur 26, spec_multicorps 30) |
|  | `sub_595200` | … the feeler's end) and the car's reference point R (`sub_595200`: on the CG's axis at the body's front, at the front tyres' contact level, ref_q) |
|  | `sub_595200` | The point the game places a car by (spec_placement 3.3, `sub_595200` as a landmark) |
| `ai_roll_front` | `sub_598D90` | … the roll stiffness, as the game's tables take it (`sub_598D90` as a landmark; the composition spec_hdvkeys left open) |
| `phys_ai_caps_bc` | `sub_598D90` | … the mean of the two tracks, for each axle (`sub_598D90` as a landmark: until 22 November 2026 each axle's own track) |
|  | `sub_598D90` | … for a demand below 0), C with them loaded (`sub_598D90`'s two loops; equal on a car whose left and right wheels are alike) |
| `mb_surface_under` | `sub_56DD80` | … the first probe of its lattice (`sub_56DD80` as a landmark) |
| `phys_wheel_surface` | `sub_5A6E50` | CrashRecovery's count (`sub_5A6E50` as a landmark, spec_replacements 2.2) |
|  | `sub_592930` | … the triangle of its last ground probe (a triangle under its hub, at most 1.2 m above it, with no lower limit: `sub_592930`, spec_ia_pneus 3.8) |
| `rot_angles` | `sub_593310`, `sub_60BE80` | The game's angles of a pose (`sub_593310`, `sub_60BE80` as landmarks) |
| `phys_recover` | `sub_596240`, `sub_59C540`, `sub_56AF30` | CrashRecovery's placement (`sub_596240`, `sub_59C540` with no setting on the ground, `sub_56AF30` as landmarks; spec_replacements 2.3) |
| `phys_set_forward_speed` | `sub_5A1100` | … loaded car set moving at v along its nose (`sub_5A1100` as a landmark; the rolling start's skip, spec_formation 3.8) |
| `phys_origin_for` | `sub_59C540` | … its origin (`sub_59C540` without the setting on the ground, spec_placement 3.6) |
| `phys_shown_motion` | `sub_5A6500` | … carries the live car's pose by between its states (`sub_5A6500` as a landmark; PORTING "Cost of the simulation") |
|  | `sub_5A6500` | … carries the loaded car's pose by between its states (the game's `sub_5A6500`) |
| `phys_vehicle_removed` | `sub_5A0DA0` | Vehicle Removal's mark on the car (`sub_5A0DA0` as a landmark, spec_replacements 3) |
| `phys_power_weight` | `sub_598D90` | … +14332 the championship and the career compare between cars (`sub_598D90` as a landmark, spec_carriere 10) |
|  | `sub_597450` | … rev limit in rad/s), w x the full-throttle torque (the AI object's engine table, ClutchFriction and the power skill in it, the boost step and the ram air at 62.5428 m/s: ai_torque, `sub_597450` on the object's +0x3190) |
|  | `sub_598D90` | W/kg), the vehicle's value +14332 (`sub_598D90` as a landmark) |
| `phys_ai_lift` | `sub_598D90` | … m/s)^2 of the whole car, the AI's preparation's (the tables', `sub_598D90` as a landmark: +0x3324, +0x331C) |
| `phys_ai_table_drag` | `sub_598D90`, `0x599D19` | The drag coefficient of the AI's tables (`sub_598D90` at `0x599D19`, the object's +0x37F4) |
|  | `sub_5A0870` | … each tyre's RollingResistance over its vertical rate (+0x140 of the wheel's block, set at the mounting, `sub_5A0870`) |
|  | `sub_59A800` | Read by the braking walk's deceleration (`sub_59A800`) |
|  | `sub_4217B0` | … `sub_59A800`), the coast band of the pedals (`sub_4217B0`) |
|  | `sub_593CF0` | … `sub_4217B0`), the drafting term (`sub_593CF0`) |
|  | `sub_593C60` | … `sub_593CF0`) and the holding throttle (`sub_593C60`) |
|  | `sub_59A920` | … the acceleration estimate (`sub_59A920`) |
|  | `sub_598D90` | … the drag plus the tyres' rolling at 64 m/s (`sub_598D90`'s +0x37F4) |
| `phys_ai_roll_parts` | `sub_59A920` | The rolling of the AI's acceleration estimate (`sub_59A920`'s end) |
|  | `sub_59A920` | The rolling of the AI's acceleration estimate (`sub_59A920`) |
| `ai_downshift_rpm` | `sub_5A1630` | … the game sets them up when the car loads (`sub_5A1630` as a landmark) |
| `phys_ai_brake_power` | `sub_598D90` | … the entry of the table of decelerations by speed (`sub_598D90` as a landmark, 32 points every 3 m/s; spec_speed 3.1) |
|  | `sub_5974F0` | The object's table at pedal 0 (`sub_5974F0` as a landmark) |
| `phys_ai_engine_accel` | `sub_59A920` | … motive part of the AI's acceleration estimate at v (`sub_59A920` as a landmark, spec_ai_physics 28.4) |
| `phys_ai_brake_max` | `sub_593DA0` | The closed part of the last pass's torque (`sub_593DA0` reads the object's +0x3198) |
| `phys_ai_hold` | `sub_593C60` | The last pass's closed part and span (`sub_593C60` reads the object's +0x3198, +0x319C) |
|  | `sub_593C60` | The tables' drag (+0x37F4, `sub_593C60`) |

## `game/physics_ai_control.c`

| Port | Game | Note |
|---|---|---|
| `ai_upshift_w` | `sub_5A1630`, `0x5A2F26` | The object's upshift speed (+0x3244, `sub_5A1630` at `0x5A2F26`) |
| `ai_mark` | `sub_5A1630` | The AI suspension's state as the car is prepared (`sub_5A1630` as a landmark) |
|  | `sub_5A1630` | The object's engine speeds (`sub_5A1630`, spec_ai_physics 28.6) |
| `launch_prepare` | `sub_5A1630` | The AI's launch (`sub_5A1630`, as it prepares the car; spec_ai_physics 18) |
|  | `sub_5A1630`, `0x5A2E09` | The launch speed in rad/s (+0x3174, `sub_5A1630` at `0x5A2E09`) |
| `g_pl_launch_u` | `sub_461680`, `sub_480D90`, `sub_5A1630` | The player's vehicle prepared for the session (`sub_461680` -> `sub_480D90` -> `sub_5A1630` as landmarks) |
| `g_pl_full` | `sub_593310` | … with its pose, speeds, wheels, gear, rpm and fuel (`sub_593310`, spec 10.1) |
| `phys_set_ballast` | `sub_526630` | /setmass (spec_multijoueur 4.3, `sub_526630` on every machine) |
|  | `sub_572E80` | … player's in its tank with the aids' weight penalties (`sub_572E80`) |
|  | `sub_526630` | … `sub_572E80`), an AI object's in its mass (`sub_526630`) |
| `phys_player_ai_session` | `sub_4BD440` | … goes back to the full model without any transfer (the end of the real time, `sub_4BD440`: only the type changes) |
| `phys_player_to_ai` | `sub_5A1630`, `sub_595480` | … object as the game prepares it with the car (`sub_5A1630`, `sub_595480` as landmarks) |
|  | `sub_593310` | What the full model's step writes into the object (`sub_593310`, spec 10.1) |
|  | `sub_59F670` | … he object's starter takes the full model's time left (`sub_59F670` as a landmark: the object's +0x31E0 from the full model's +0x291C, at … |
|  | `sub_597890`, `sub_577170`, `sub_595480` | … both are the starter's timer, run down by `sub_597890` and `sub_577170`, set by `sub_595480` and `sub_56BDD0`; … |
|  | `sub_56BDD0` | … oth are the starter's timer, run down by `sub_597890` and `sub_577170`, set by `sub_595480` and `sub_56BDD0`; … |
|  | `sub_59F670` | The switch (`sub_59F670`, spec 3.1 point 1) |
|  | `sub_593310` | … he object's CG is the full model's whole-car CG (`sub_593310` writes the object's position, its CG, as the body's CG + R o at every … |
|  | `sub_59F670`, `sub_59C540` | … `sub_59F670` places the object there, `sub_59C540` keeping the point R; … |
|  | `sub_5A1630` | … the preparation, `sub_5A1630` at `0x5A1E07`, gives the player's object the model's offset less o): th … |
|  | `0x5A1E07` | … the preparation, `sub_5A1630` at `0x5A1E07`, gives the player's object the model's offset less o): the object, wh … |
| `pose_moving` | `sub_5780E0` | The full model posed in motion (`sub_5780E0`, spec 3.2 point 4, 10.3) |
| `phys_player_from_ai` | `sub_59C540`, `sub_56AF30` | … full model's whole-car CG put at the object's CG (`sub_59C540` moving the full model onto the object's position, `sub_56AF30`) |
| `inner_of` | `sub_56B270` | The inner state of a driver swap (spec_multijoueur 6.2; `sub_56B270` packs it on the driver's machine) |
| `inner_put` | `sub_572CE0` | The inner state put back on the car (`sub_572CE0`) |
|  | `sub_5728A0` | … inner state put back on the car (`sub_572CE0`): the bytes, each wheel's bends made again by `sub_5728A0`'s rule (a bend of 5 degrees times the value sent, in a direction draw … |
| `phys_neutral_throttle` | `sub_593C20` | Throttle that gives no drive and no engine braking (`sub_593C20` as a landmark) |
| `phys_take_moving` | `sub_52D580`, `sub_581220`, `sub_59F670`, `sub_572CE0` | The co-driver takes the car in motion (spec_multijoueur 6.2, `sub_52D580`: `sub_581220`, `sub_59F670`(0, 1), `sub_572CE0`) |
|  | `sub_5780E0` | … given that velocity and no spin, each wheel at its rolling speed, the gear by the rule of `sub_5780E0` (pose_moving); … |
| `phys_ai_launch` | `sub_5A1630` | AI launch from neutral (`sub_5A1630`) |

## `game/physics_assembly.c`

| Port | Game | Note |
|---|---|---|
| `yaw_read` | `sub_5AB930` | … 017453292519943295 (`sub_5AB930`) |
| `player_aero_setup` | `sub_5AB930` | … aero with %lf and keeps them for its car (`sub_5AB930`; spec_multicorps 20) |
| `ai_aero_read` | `sub_5A1630` | The AI's aero elements (`sub_5A1630` as a landmark, spec_ai_physics 16) |
| `ai_aero_setup` | `sub_5A1630` | The AI's aero preparation (`sub_5A1630` as a landmark, spec_ai_physics 16) |
|  | `sub_5A1630`, `0x5A3BA6`, `0x5A3BC2` | The damage's references (`sub_5A1630` at `0x5A3BA6` to `0x5A3BC2`) |
| `ai_dry_share` | `sub_5A1630` | Wheel i's share of the dry weight (the AI object's wheel +0x1AC, `sub_5A1630` as a landmark) |
| `ai_table_cg` | `sub_5A1630`, `sub_593A30` | The CG height of the AI's tables (the object's +0x3CC0, set by the preparation; `sub_5A1630` and `sub_593A30` as landmarks; spec_ia_suspension 2) |
| `phys_apply_settings` | `sub_57F6F0` | … the game's preparation copies them from its HDV's doubles (`sub_57F6F0`) |
|  | `sub_571F60` | … he player's in double as the game's range reader and `sub_571F60` (steer_lock_pl). |
|  | `sub_5A0870` | … pit crew mounted on that wheel alone replaces it (`sub_5A0870`, spec_stands 8.10) |
|  | `sub_5A1630` | The AI car's corner (`sub_5A1630` as a landmark) |
|  | `sub_5A1630` | The dry weight by the setup's CG settings alone (`sub_5A1630` as a landmark) |
|  | `sub_5A1630` | At the AI's 53 bits as the game's preparation (`sub_5A1630`) |
|  | `sub_57F6F0` | The bounds in kelvins as the game prepares them (`sub_57F6F0`; the disc's temperature is kept in kelvins) |
|  | `sub_57F6F0` | … the game's middle of the two bounds in kelvins (`sub_57F6F0`) |
|  | `sub_5A1630` | The AI car's bump stops, one per axle (`sub_5A1630` as a landmark) |
|  | `sub_5A1630` | The AI object's CG (`sub_5A1630` as a landmark) |
|  | `sub_5A1630`, `sub_5AA2F0`, `sub_5AA350` | … values, which the AI object takes as its bars (`sub_5A1630` -> `sub_5AA2F0` front, `sub_5AA350` rear, the player's law: spec_suspension_coins 4; then x AISpringRate x 0.5, pulled to their mean by AIEvenSuspension, ai_bars) |
|  | `sub_5A1630` | … when both are above 0, else its two BrakeTorque (`sub_5A1630` as a landmark) |
|  | `sub_5A1630` | … or twice SpinInertia when it is 0 or absent (`sub_5A1630` as a landmark: the wheel block's inertia, to which the pass adds the engine's share in gear) |

## `game/physics_collision.c`

| Port | Game | Note |
|---|---|---|
| `fx_ai_bottom` | `sub_597FB0` | An AI car's bottom (spec_effets_restants 1.2, `sub_597FB0` as a landmark) |
| `ai_track_due` | `sub_594070` | Whether an AI car's pass tests the track (spec_annexes_physique 9.2, `sub_594070` as a landmark) |
| `coll_point_speed` | `sub_594AF0` | … tyre's surface speed there, less its part along n (spec_contact 16.5, `sub_594AF0`) |
| `hull_inside` | `sub_5DC310` | … inside the triangle v0 v1 v2 of normal n (spec_contact 16.2.1, `sub_5DC310`) |
| `coll_move` | `sub_594850` | The car moved by mv without speed (spec_contact 16.8, `sub_594850`) |
|  | `sub_594850` | AI car wakes when the collision pass moves it (`sub_594850` as a landmark) |
|  | `sub_594850` | … the game's correction moves the body and nothing else (`sub_594850` as a landmark) |
| `kick_state` | `sub_5A7780` | … of a car record takes its side at once (spec_contact 16.7, `sub_5A7780` for B) |
| `coll_pass` | `sub_5A7BD0`, `sub_4625A0` | … putting it back to 0, its pitch to 1 (`sub_5A7BD0`, called by the general pass `sub_4625A0` for every vehicle at each tick of 40 Hz; spec_son 13.2) |
|  | `sub_441A70`, `sub_594660`, `sub_5DD5D0` | … from S to each feeler's end with no shift (`sub_441A70` case 7, `sub_594660` with no velocity, `sub_5DD5D0`) |
|  | `sub_482790`, `sub_482890` | … a cut sends the instance's response (Response=VEHICLE,TIMING or PITSTOP of the SCN: `sub_482790`, `sub_482890`) |
|  | `sub_59DD00` | … it has fallen, what they meet makes no record (`sub_59DD00`; spec_contact 3.1) |
|  | `sub_59AC10` | … come first, in the order the query met them (`sub_59AC10` during the query) |
|  | `sub_59DD00` | A sign (type 2, `sub_59DD00`) |
|  | `sub_572390`, `sub_568B40` | The same force goes to the force feedback's jolt (`sub_572390` -> `sub_568B40`) |
|  | `sub_5A7BD0` | … record heard is the loudest by the game's laws (`sub_5A7BD0`, spec_son 13) |
|  | `sub_5A5250` | … or a part's record cuts a tyre by TireCutSharp (`sub_5A5250`) |
|  | `sub_5A7BD0` | What the record met, for the results' Incident stream (the player's own records, `sub_5A7BD0`) |
| `phys_scrape_sound` | `sub_59DD00` | The body scraping of the car's last collision pass (sound 39, `sub_59DD00`, spec_son 13) |

## `game/physics_damage.c`

| Port | Game | Note |
|---|---|---|
| `ai_aero_hit` | `sub_59B4F0` | The object's aero hit of size a (`sub_59B4F0`; spec_degats_ia 1) |
| `part_launch` | `sub_5A5250`, `sub_445A50`, `sub_444220` | A piece comes off (`sub_5A5250` -> `sub_445A50`, `sub_444220`) |
| `DentHull` | `sub_58FB40`, `sub_58CF10` | … h) ---- The game dents a car's body (`sub_58FB40` -> `sub_58CF10` for each deformable instance) |
|  | `sub_5DC880` | … them, whose moved vertices the other cars' segments meet (`sub_5DC880` reads the mesh's vertices; the plane's normal and the spheres the test starts from are those of the load) |
| `dent_hull_run` | `sub_58A830` | … plan of the hull's list done on its vertices (`sub_58A830`) |
| `dent_car` | `sub_58CF10` | \|v\| as the game measures it (`sub_58CF10`) |
| `cover_check` | `sub_5A5250` | The radiator cover lost (`sub_5A5250`, after each DEBRIS piece that comes off, alone or with its wheel) |
|  | `sub_5722A0` | … the radiator takes the last notch of its RadiatorRange (`sub_5722A0`(30, ...), the value the preparation keeps at car +0x2264) |
| `HUB_Q` | `sub_5728A0` | … it bends the player's wheels only (`sub_5728A0`: toe and camber turned on the carrier) |
|  | `sub_57B3F0` | … turned on the carrier) or tears a wheel off (`sub_57B3F0`) |
| `part_go_as` | `sub_5A5250` | A piece knocked off (`sub_5A5250`'s branch for the wings and the DEBRIS) |
|  | `sub_59B670` | … downforce is the damaged one, the tables built again (`sub_59B670` cases 4 and 5; spec_degats_ia 1) |
| `impact_damage` | `sub_5A5250` | Invulnerability, or in the pit lane with Autopit on (spec_contact 16.11, `sub_5A5250`) |
|  | `sub_59B5B0`, `sub_59B5F0`, `sub_59B630`, `sub_59B4F0` | The object's own aero (`sub_59B5B0`, `sub_59B5F0`, `sub_59B630`: `sub_59B4F0` for every car) |
|  | `sub_572730`, `sub_572760`, `sub_5727B0` | … model's only on a car in the player's physics (control type 0, +0x1FB0: `sub_572730`, `sub_572760`, `sub_5727B0`) |
|  | `sub_58FB40` | The dent of its body (`sub_58FB40`) |
|  | `sub_5A5250` | Pieces knocked off (`sub_5A5250`) |
| `phys_dent_clear` | `sub_590210` | Every car's hull back at rest, its list emptied (`sub_590210` with its first argument 1: the restart of a session) |
| `phys_dent_time` | `sub_58C270` | The hulls brought to the time t (`sub_58C270`: a replay's time set; going back before an operation done, a hull is made again from its rest with the operations it kept up to t) |
| `phys_body_reset` | `sub_480D90`, `sub_590210` | The loaded car reset with the first argument 0 (`sub_480D90` -> `sub_590210`: the return to the monitor, the getting in) |
|  | `sub_463F90`, `sub_492E30`, `sub_491C60`, `sub_58FEB0` | … the frame's pass over the messages handles at once (`sub_463F90` -> `sub_492E30` -> `sub_491C60` -> `sub_58FEB0`) |
|  | `sub_58D010` | A list without an operation takes none (`sub_58D010`) |

## `game/physics_drivetrain.c`

| Port | Game | Note |
|---|---|---|
| `g_pass_cmd` | `sub_4AD200`, `sub_57BE30` | … bytes, the clutch pedal, TC Override and Launch Control (`sub_4AD200` -> `sub_57BE30`, spec_commandes 4) |
| `driven_sum_v` | `sub_573720` | … speeds, accelerations) in the game's order (`sub_573720`) |
| `trans_ratios` | `sub_5B2F40` | The gear's overall ratio as the game computes it (spec 2.2, `sub_5B2F40`) |
| `trans_request` | `sub_56C330` | The request's type (`sub_56C330`) |
| `launch_step` | `sub_568AE0` | VS_LAUNCH_CONTROL_TOGGLE at the arming (`sub_568AE0`) |
| `seq_filters` | `sub_57BE30` | … counts as none for the memory of the step (`sub_57BE30`) |
| `trans_controls` | `sub_57BE30` | Manual requests (`sub_57BE30` after the automatic box) |
|  | `sub_577170`, `sub_4625A0` | … delay down in double, by the step in double (`sub_577170` under the 53-bit precision the general pass sets, `sub_4625A0`) |
| `trans_pass` | `sub_573720` | … the shaft's and the wheels' speeds have one type (`sub_573720`, spec_multicorps 21) |
|  | `sub_573720` | Events (spec 5.7, `sub_573720`) |
| `tank_noise` | `sub_56BE70` | The end-of-tank misfires' noise (`sub_56BE70`) |

## `game/physics_engine_life.c`

| Port | Game | Note |
|---|---|---|
| `failure_rate` | `sub_59E800` | An AI car's failures at its once-a-second update (spec_annexes_physique 2.12, `sub_59E800` as a landmark) |
| `misfire_table` | `sub_577170` | The misfires of a partial failure (`sub_577170`) |
| `brake_disc` | `sub_569330` | As the game's (`sub_569330`) |
|  | `sub_57F6F0` | … w the wear rate times the Failure Rate's factor (`sub_57F6F0` multiplies it at the preparation) |
| `aid_penalty` | `sub_572E80` | … game's tank step starts from the vehicle's penalty mass (/setmass, `sub_572E80`) |
| `engine_heat_after` | `sub_572E80` | … 5358549222797928 and the heating's pi are the game's doubles (`sub_572E80`) |
| `after_pass` | `sub_569330` | The discs' ambient in kelvins as the game's (`sub_569330`) |

## `game/physics_files.c`

| Port | Game | Note |
|---|---|---|
| `steer_lock_pl` | `sub_5B5140`, `sub_5AB930` | … 017453292519943295 x step (`sub_5B5140`, the scale `sub_5AB930` gives SteerLockRange) |
|  | `sub_571F60` | … 0.017453292519943295 x step (`sub_5B5140`, the scale `sub_5AB930` gives SteerLockRange), and `sub_571F60` takes notch x step + min: the setting's notch for the lock, n - 1 for … |
| `engine_points` | `sub_5AAD90` | The game's reader (`sub_5AAD90`, vehload.cpp) |
| `load_engine` | `sub_5AAD90` | SpeedLimiter (`sub_5AAD90` into the engine's +0x2304, copied to the car's +0x278C at its preparation) |
|  | `sub_60B240` | … %d)" or "%d" (`sub_60B240`) |
|  | `sub_5AA540` | … 1 when no line writes it (constructor `sub_5AA540`) |
| `hermite_fit` | `sub_5831E0` | … the game divides its coefficients by its maximum (0, `sub_5831E0`) |
| `ai_shape_set` | `sub_5A0870` | The AI tyre's curve (`sub_5A0870`, as it fits an AI tyre) |
|  | `sub_583A60` | LatCurve twice, BrakingCurve and TractiveCurve, read as the player's (`sub_583A60`, slip_curve) |
|  | `sub_592B30` | … the AI tyre's force over the demand (`sub_592B30`) |
| `finish_curve` | `sub_5831E0` | The game's reader (`sub_5831E0`, tire_manager.cpp) |
|  | `sub_5831E0` | … curve with no positive value is divided by 0 (`sub_5831E0`'s normalisation) |
|  | `sub_57AC20` | … a curve or one its TBC does not have (`sub_57AC20`: "Could not find one of tire slip curves") |
| `tyre_key` | `sub_584160` | The player's in the reader's radians (x 0.017453292519943295, `sub_584160`) |

## `game/physics_head.c`

| Port | Game | Note |
|---|---|---|
| `phys_head_setup` | `sub_56D3D0` | … 017453292519943295 (`sub_56D3D0`) |

## `game/physics_line_aids.c`

| Port | Game | Note |
|---|---|---|
| `g_near_new` | `sub_57BE30` | PC the game's tests of caches 0 and 1 (`sub_57BE30`) |
| `g_line_cg_f` | `sub_57BE30` | … as the game works it out once per step (`sub_57BE30`, spec_multicorps 29) |
| `g_stall_b` | `sub_57BE30` | … game keeps it, a double of the player's object (+748, `sub_57BE30`; the port's float until 27 November 2026) |
| `steer_line_h` | `sub_57BE30` | The game's heading (`sub_57BE30`) |
| `steer_help` | `sub_57BE30` | … 017453292519943295 (`sub_57BE30`, 1 / L the step's) |
| `brake_help` | `sub_57BE30` | The constants are the game's floats (1 / 3, 3.1666667, 0.95, 269.99994, 0.8, 1 / 13: `sub_57BE30`) |
|  | `sub_568BE0` | … waypoint's side and its floats after, each edge point a float, the crossing as the game's `sub_568BE0` works it out (along the edge's direction (perp_z, 0, -perp_x), by the … |
|  | `sub_57BE30`, `sub_568BE0` | The game's guard (`sub_57BE30`, `sub_568BE0`) |
| `spin_recovery` | `sub_57BE30` | On the PC the game's form (`sub_57BE30`, spec_multicorps 29) |
|  | `sub_57BE30` | 18 degrees, the game's double pi / 10 (0.3141592653589793, `sub_57BE30`) |
| `autopit_drive` | `sub_57BE30` | On the PC the game's widths (`sub_57BE30`, spec_multicorps 29) |
|  | `sub_57BE30` | … 2 (`sub_57BE30`) |

## `game/physics_load.c`

| Port | Game | Note |
|---|---|---|
| `def_hull_limits` | `sub_58A010` | The hull's vertex limits and the ForceFieldSpheres' vertices (`sub_58A010` on the root instance, whose meshes the hull is) |
| `make_feelers` | `sub_5A1630` | The game's 13 feelers relative to the CG (`sub_5A1630`; spec_contact 3.1 and 13.4, spec_collisions_joueur 4.1) |
|  | `sub_589620` | … ub_589620 along (+-1, 0, -+1): the root, the tyre, FWING for a front corner. |
| `load_feelers` | `sub_5A1630` | … y less the CG's height over the reference plane (`sub_5A1630`: d = (GOx - CGx, -CGy, GOz - CGz) in the model's frame, where the plane lies at -GOy; o.y is the plane here) |
| `body_aero_set` | `sub_56A200` | … lift with the radiator's value and the brake ducts' (spec_aero_joueur 5; `sub_56A200` for a new radiator value, which also gives the water's cooling: radiator_cooling reads c->radiator) |
| `load_damage` | `sub_58F0A0` | … read on every line as the game reads them (`sub_58F0A0`) |
|  | `sub_5A8B60` | … the file does not give keeps the game's default (`sub_5A8B60`) |
|  | `sub_5A8B60` | … key the game's threshold stays at its initial FLT_MAX (`sub_5A8B60` as a landmark) |
|  | `sub_587FD0` | RadiatorCoverInstance (`sub_587FD0`) |
|  | `sub_5A8B60` | The objects' values of the pieces (`sub_5A8B60`'s defaults: mass 10, inertia 1, 1, 1, spring 2 500, damper 60, friction 0.7; a value missing on its line keeps its default) |
| `phys_set_part_model` | `sub_5A1630` | … 0, 0) in the damage file is its instance's (`sub_5A1630`: the pose of its instance, the pivot of its last MeshFile, when it has one) |
| `up_track_entry` | `sub_585B80` | … any case), else the last "*" entry (`sub_585B80`) |
|  | `sub_585B80` | The game's lookup (`sub_585B80`) |
| `VC_MAX` | `sub_47BA20`, `sub_47FD30` | … ini (spec_physique_inventaire 9.5; `sub_47BA20` reads, `sub_47FD30` uses) |
| `vc_list_line` | `sub_60AE60` | … list line as the game's line reader normalises it (`sub_60AE60`) |
| `vc_key` | `sub_4786C0`, `sub_47FD30` | … ini (`sub_4786C0` as `sub_47FD30` asks it) |
| `up_levels` | `sub_47FD30` | The level of each UpgradeType (spec 3.3, `sub_47FD30`) |
|  | `sub_480A90` | A replayed vehicle (`sub_480A90`) |
|  | `sub_5866F0` | … the levels of its replay's upgrade code (`sub_5866F0`) |
| `UpCode` | `sub_44E5B0`, `sub_480A90`, `sub_5866F0` | … replay the levels of the code its entry records (`sub_44E5B0` -> `sub_480A90` -> `sub_5866F0`) |
|  | `sub_47FD30` | … `sub_44E5B0` -> `sub_480A90` -> `sub_5866F0`), then the track's configuration (`sub_47FD30`) |
| `veh_levels_of` | `sub_47FD30` | … as the game reads it (upfile_load: no brace counted), and the level of each of its types (`sub_47FD30`'s list, the vehicle's +0x5F30, the one the HDV, the GEN, the cockpit … |
| `phys_cockpit_text` | `sub_590CB0`, `sub_5662B0`, `sub_5641F0` | A vehicle's cockpit info as the game reads it (`sub_590CB0` -> `sub_5662B0`, then `sub_5641F0` on the result) |
|  | `sub_47FD30` | … level is the one the HDV is merged with (`sub_47FD30`'s list, the vehicle's +0x5F30: the player's installed levels, or an AI car's AIUpgradeClass, then the track's configuration; a type the list does not name is level 0) |
|  | `sub_5662B0` | A vehicle's cockpit info as the game reads it (`sub_5662B0`) |
| `phys_sfx_text` | `sub_5B2460`, `sub_586000`, `sub_5B0380` | A vehicle's sounds as the game reads them (`sub_5B2460`, `sub_586000`, then the reader `sub_5B0380` on the result) |
|  | `sub_5B2460` | A vehicle's sounds as the game reads them (`sub_5B2460`) |
| `phys_sheet` | `sub_4EAA70` | The vehicle sheet's figures (APP_SELBOX_VEHICLEDESCRIPTION's <power>, <torque> and <mass>; `sub_4EAA70`) |
|  | `sub_5A9E80` | RPMTorque point, at full throttle without boost nor ram (`sub_5A9E80`) |
| `phys_set_track` | `sub_48BD00`, `byte_9D4B56` | The track reader's oval types (`sub_48BD00`, `byte_9D4B56` = 0) |
| `load_files` | `sub_5B91C0` | An AI definition's setup file (`sub_5B91C0`) |
| `phys_def_load_setup` | `sub_5B91C0` | The same with an AI car's setup file (`sub_5B91C0`; 0 or "" the HDV's setup) |
|  | `sub_590CB0`, `sub_5A1630` | … pieces of its race model that can come off (`sub_590CB0`, `sub_5A1630`) |
|  | `sub_5B91C0` | The same with an AI car's setup file (`sub_5B91C0`) |
| `phys_def_upgrade_code` | `sub_47FB50`, `sub_585CE0` | … what a replay's entry records (`sub_47FB50` -> `sub_585CE0`) |

## `game/physics_mb_setup.c`

| Port | Game | Note |
|---|---|---|
| `mb_wheel_xz` | `sub_578840` | The wheel positions in the model frame (spec 7 point 1, spec_placement 3.1, spec_physique_inventaire 9.4; `sub_578840`) |
|  | `sub_5893A0`, `sub_589310` | … on the middle of the race model's root box ((min + max) / 2 of the vertices of the root instance's meshes of the best mark, `sub_5893A0` and `sub_589310`: the box the feeler generation reads, SpinFeelShape) |
| `mb_setup` | `sub_578840` | … in double in its order too (`sub_578840`) |
|  | `sub_56DD80` | … 2) the game's double (`sub_56DD80`) |

## `game/physics_multibody.c`

| Port | Game | Note |
|---|---|---|
| `wheel40` | `sub_594AF0`, `sub_59DD00` | A wheel of the 40 Hz state (spec_contact 17.3, the wheel's point and radius `sub_594AF0` and `sub_59DD00` read) |
|  | `sub_593310` | … whose height follows the player's suspension at every step (the wheel body's centre, the game's copy of the full model, `sub_593310`) |
| `mb_hub_local` | `sub_569640`, `sub_6349D0` | … the carrier's own axes, the same on both sides (`sub_569640` -> `sub_6349D0`: the carrier's matrix times the rotation; the carriers' axes are not mirrored, the toe's sign of each wheel is the bend's own, + for wheels 0 and 3) |
|  | `sub_5728A0` | … with them, so the hinge holds the bent wheel (`sub_5728A0`) |
| `tyre_ground` | `sub_56DD80` | One of the game's probes for a tyre (`sub_56DD80` as a landmark; spec_sol_hat 4.3) |
|  | `sub_554130` | … a corner of the 3p mesh (the game's `sub_554130`: a hint that lies over or under another triangle is not kept) |
|  | `sub_5541F0` | … else a lattice point (`sub_5541F0`: any hint is kept) |
| `mb_contact` | `sub_56DD80` | The second sphere is always there in the game (`sub_56DD80`) |
|  | `sub_56DD80` | … each cell cut as the game cuts it (`sub_56DD80`; spec_sol_hat 4.3) |
| `mb_tyre` | `sub_56DD80` | Effects only (spec_effets_restants 1.2, `sub_56DD80` as a landmark) |
| `mb_step` | `sub_581500` | … +0xC4) as the game's call ends (`sub_581500`) |
| `car_accel_end` | `sub_593310`, `sub_598880` | … at the end of a call, for the wakes (`sub_593310`, `sub_598880`) |
| `phys_wheel_axes` | `sub_56BBE0`, `sub_588E20` | … as the game draws them on the full physics (`sub_56BBE0` gives `sub_588E20` the wheel body's and its carrier's orientation in the body's frame) |
|  | `sub_56BBE0`, `sub_588E20` | … the game draws the wheels and pulls the suspensions (`sub_56BBE0`, `sub_588E20`) |

## `game/physics_service.c`

| Port | Game | Note |
|---|---|---|
| `phys_ai_starter_arm` | `sub_595480`, `sub_4BC3B0` | The starter of a car the AI drives (`sub_595480` with 0 on a vehicle of the AI's type, at the getting in, `sub_4BC3B0`) |
|  | `sub_595480` | The starter of the loaded AI car armed (`sub_595480` with 0: the getting in of a car the AI drives) |
| `phys_ai_engine_now` | `sub_595480`, `sub_47FA60` | … of a car the AI drives started at once (`sub_595480` with 1 on a vehicle of the AI's type: a race's placing at the formation's and the lights' phases, `sub_47FA60`) |
|  | `sub_595480` | The loaded AI car's engine started at once (`sub_595480` with 1: the race's placings of the formation and the lights) |
| `phys_ai_neutral` | `sub_5952D0` | Neutral at once for a car the AI drives (`sub_5952D0` with 0, the controller of a car waiting in a race's lights' phase at every tick) |
|  | `sub_5952D0` | The loaded AI car in neutral at once (`sub_5952D0` with 0) |
| `phys_ignition` | `sub_461870` | … starter is launched, turned over by the Ignition command (`sub_461870`) |
| `phys_brake_bias` | `sub_56C040` | Bias Forward / Rearward (`sub_56C040`) |
| `phys_boost_step` | `sub_56C1F0` | Increment / Decrement Boost (`sub_56C1F0`) |
|  | `sub_461870`, `sub_56C1B0` | Temporary Boost (`sub_461870`, `sub_56C1B0`) |
| `phys_tyre_damaged` | `sub_596070` | … ub_596070: the wear's grip under 0.05, or the player's wheel gone. |
| `phys_repair_body` | `sub_59B3C0`, `sub_57B5F0` | A repair in the pits (`sub_59B3C0`, `sub_57B5F0`; spec_aero_joueur 9.2, spec_annexes_physique 7.7) |
|  | `sub_58FF30` | … the two wings back on the car (their records, `sub_58FF30`) |
|  | `sub_560670` | The repair's message (`sub_560670`: class 5, 0 or 1) |
|  | `sub_58FDC0`, `sub_58CFC0` | … class 5, 0 or 1) trims the body's deformation (`sub_58FDC0` -> `sub_58CFC0`: the operation of type 1 in each deformable instance, every vertex brought within 7.5 cm of its rest place) |
| `phys_ai_repair` | `sub_59B3C0` | AI repair at its stall (`sub_59B3C0`; spec_degats_ia 2) |
| `phys_pit_value` | `sub_560670` | The pit crew's work on the player's car (`sub_560670`, spec_stands 8.10) |
|  | `sub_596070` | … a tyre the crew sees as damaged (`sub_596070`: wear grip under 0.05, or the wheel gone) |
| `phys_ai_take_redo` | `sub_598D90`, `sub_59B4F0`, `sub_59B670`, `sub_59B3C0` | The loaded car's tables are to be built again (an aero hit, a lost wing or a repair changed its drag or its downforce: the game builds them at once, `sub_598D90` from `sub_59B4F0`, `sub_59B670`, `sub_59B3C0`) |

## `game/physics_state.c`

| Port | Game | Note |
|---|---|---|
| `phys_trigger_bits` | `sub_5A1630`, `0x5A1E07` | CG less R x the full model's whole-car CG (the object's offset of the model, +0xAF8, set by the preparation to the full model's less o, `sub_5A1630` at `0x5A1E07`) |
|  | `sub_595580` | … the part of the pass's tick before the line (part[k]: the scoring's crossing is the step instant less it, `sub_595580`) |
| `phys_telem` | `sub_5952D0` | … neutral while a change runs (`sub_5952D0` sets it to 0 at the request) |
| `phys_gear_shown` | `sub_5952D0` | … the game's AI is in neutral then (`sub_5952D0`) |
|  | `sub_593310` | … the engaged one, neutral through a change's delay (`sub_593310` publishes the engaged gear +0x2B98; the gear asked for never leaves the physics) |
| `phys_upshift_rpm` | `sub_5A1630` | … the upshift point U of its gearbox (rpm, the game's +0x3244 of the car's object, `sub_5A1630`: UpshiftAlgorithm[0] x the limiter, or the limiter's steps above its first + UpshiftAlgorithm[1]) |
|  | `sub_57BE30` | … its first + UpshiftAlgorithm[1]) and the launch control's state (0 off, 1 armed, 2 launching; the game's +0x293C of the engine object, `sub_57BE30`) |
| `ffb_surface` | `sub_4AA060` | … under a wheel as the force feedback reads it (`sub_4AA060`) |
|  | `sub_593310` | … player's is the copy of its tyre's ground triangle (`sub_593310`, the wheel body's + 0x2D4: the first corner's triangle off the ground, the one under the contact point after a contact) |
|  | `sub_592930` | … a contact), an AI's its last ground probe's triangle (`sub_592930`: the triangle under the hub, none more than 1.2 m above it) |
| `phys_ai_discs` | `sub_59B790` | The AI's discs (spec_objets_etat 7, `sub_59B790`, 8 times a second for a car of the AI's physics) |
|  | `sub_5A1630` | … 53 (`sub_5A1630`) |
| `tread_image_of` | `sub_588B50`, `sub_55DC40` | The image of a compound's TREAD materials (`sub_588B50` with `sub_55DC40`'s category) |
| `phys_tread_image` | `sub_5A0D30` | … the right rear's (the game sets the four wheels in order, `sub_5A0D30`) |
| `phys_ffb` | `sub_4A4B30` | The sum in the car's axes, in double (`sub_4A4B30`) |
| `phys_player_shift` | `sub_5A1630`, `0x5A1E07` | … car space) behind the frame of phys_pose (the full model's whole-car CG less the AI object's CG, `sub_5A1630` at `0x5A1E07`) |
| `phys_ai_jacks` | `sub_596180`, `sub_592930` | The pit jacks under an AI car's wheels (`sub_596180` and `sub_592930` as landmarks, spec_ia_pneus 3.8) |
| `phys_ai_box_stuck` | `sub_4278F0` | … its race ends at its next pit stop (`sub_4278F0` as a landmark) |
| `phys_ai_effects_off` | `sub_5A0DA0` | … car that finished and has stood still 15 s (`sub_5A0DA0` as a landmark) |
| `phys_wheel_spin` | `sub_588A70` | … each wheel's spin (rad/s, the value the game gives `sub_588A70`) |
|  | `sub_588B50`, `sub_55DC40` | … of its TREAD materials from the compound last mounted (`sub_588B50` with `sub_55DC40`: Intermediate Compound 1, Wet Compound 2, Monsoon Compound 3, any other 0) |

## `game/physics_tyres.c`

| Port | Game | Note |
|---|---|---|
| `peak_set` | `sub_5830F0` | … and as the game keeps it 1 / c (`sub_5830F0`) |
|  | `sub_56DD80` | … 1 / c) F pi with the double pi (`sub_56DD80`) |
| `camber_shape` | `sub_56DD80` | … 90 degrees the game's double pi / 2 (`sub_56DD80`) |
| `tyre_consts` | `sub_584160` | … camber in radians as the TBC's reader turns it (x 0.017453292519943295, `sub_584160`) |
|  | `sub_57AC20` | … double pi / 2, 2 / pi and pi (`sub_57AC20`) |
|  | `sub_57AC20` | … ub_57AC20 writes "Tire optimum camber angle should be less than 90 degrees" to … |
| `phys_ai_second` | `sub_59E800` | The fuel first (`sub_59E800` as a landmark) |
| `phys_ai_failures` | `sub_59E800` | The boost's and the ram's wear, whatever its sign (`sub_59E800` as a landmark) |

## `game/plat.h`

| Port | Game | Note |
|---|---|---|
| `PlatJoyInfo.actuator` | `sub_4A5580` | their axes in the device's own order (the game's enumeration of the device's axes, `sub_4A5580`) |
| `PlatTtfAtlas` | `sub_5E39C0`, `sub_5E2160` | TTF file (a PC: GDI; spec_affichage_restes 5.2, `sub_5E39C0` and `sub_5E2160` as landmarks) |

## `game/port.c`, `game/port.h`

| Port | Game | Note |
|---|---|---|
| `PortChoice.PORT_ALL_CONTROLLERS` | `sub_4A6680`, `sub_4A6EB0` | … game reads such a pair as bound to nothing (`sub_4A6680`, its name none: `sub_4A6EB0`) |
| `PortChoice.PORT_EXIT_BOX_KEYS` | `sub_4BD440` | … only the mouse while it is open (`sub_4BD440`, spec_interface_restante 1.5) |
| `PortChoice.PORT_SKIP_FORMATION_PAD` | `sub_48B200` | … keyboard's Space of "Press SPACE To Skip Formation Lap" (`sub_48B200`, spec_formation 3.8) |
| `PortChoice.PORT_KIOSK_PAD_RETURN` | `sub_4BD440` | … the Escape key of the keyboard only (`sub_4BD440`: code 1 of the keyboard's queue) |
| `PortChoice.PORT_STUDIO_PAD_UNDO` | `sub_53F730`, `sub_53F790` | … redo), once a press (`sub_53F730`, `sub_53F790`) |
| `PortChoice.PORT_HELP_BAND` | `sub_500400` | … a band, nothing when no widget is under it (`sub_500400`, spec_interface_restante 10.1) |
| `PortChoice.PORT_AI_TURNS_INTO_STALL` | `sub_429D50` | … 0 the game's rule (`sub_429D50`) |
| `PortChoice.PORT_AI_PARKS_ON_GRID_SLOT` | `sub_41B270` | … 0 the game's rule (`sub_41B270` finds no slot, 0x57BC stays 0) |
| `PortChoice.PORT_AI_WEATHER_TYRES` | `sub_4225A0` | … and the rain compound the game's preparation would take (the game's names: Intermediate, Wet or Monsoon Compound; `sub_4225A0`) |
| `PortChoice.PORT_PIT_CREW_STOCK_PACE` | `sub_563220` | … do one wheel in the game's own jacks' windows (NSC06 TireTime 6.5 s two tyres, 11.5 s four: the right side lifted 1.2 to 6.5 s, the left 6.2 to 11.5 s, `sub_563220`) |
| `PortChoice.PORT_TREAD_PER_WHEEL` | `sub_588B50` | … one image for the car, the compound mounted last (`sub_588B50`) |
| `PortChoice.PORT_SERIES_REFRESH` | `sub_48E5E0` | … the program started with, kept for the whole run (VidMan::Enter, `sub_48E5E0`; spec_reglages E.4) |
| `PortChoice.PORT_ONLINE_MONITOR_REPLAY` | `sub_44DDE0` | The game plays it while the session goes on (`sub_44DDE0`: online only at the monitor, never paused) |
| `PortChoice.PORT_MP_SMOOTH_CARS` | `sub_52A1C0` | … 10 % while more than 100 ms is left (the game shifts it at once each second, spec_multijoueur 11.1, `sub_52A1C0`: every remote car jumped by its speed times the shift) |
|  | `sub_5BF780` | … the springs' sub-steps by the shown car's own velocity (the game's by the target's, 11.3, `sub_5BF780`: a saw-tooth at 40 Hz while the springs pull) |
| `PortChoice.PORT_REPLAY_REQUEST_BUTTON` | `sub_4C2540` | … the game has a Request Replay (APP_Button_Multiplayer_Request_Replay, `sub_4C2540` code 166: the server's replay brought to the client, spec_multijoueur 14) |

## `game/profile.c`, `game/profile.h`

| Port | Game | Note |
|---|---|---|
| `profile_create` | `sub_4EB2B0` | ---- creating and deleting (`sub_4EB2B0`; deletion M) |

## `game/pylon.c`, `game/pylon.h`

| Port | Game | Note |
|---|---|---|
| `pylon_load` | `sub_4BAF80` | The GDB's keys and the game's defaults (`sub_4BAF80`) |
| `pylon_due` | `sub_4B7670` | … time, 1 s again once it is below 0 (`sub_4B7670`) |
| `put_glyph` | `sub_5E2980` | One glyph as the game's quad (`sub_5E2980`) |
| `pylon_number_of` | `sub_47F890` | The game keeps 7 characters of it (`sub_47F890`) |
| `pylon.h` | `sub_4BAF80`, `sub_4B7670` | The number pylon of a track (spec_circuits 11.1; onscreen.cpp, `sub_4BAF80` and `sub_4B7670` as landmarks) |

## `game/race.c`, `game/race.h`, `game/race_internal.h`

| Port | Game | Note |
|---|---|---|
| `g_no_player` | `byte_73476D` | A session without the local player's car (the kiosk's QuickRace, the game's `byte_73476D` = 0; spec_petits_systemes 9) |
| `TrackCam.lpos` | `sub_43DC30`, `sub_440050` | … 1 without), read by both classes of trackside cameras (`sub_43DC30`, `sub_440050`) |
|  | `sub_43C7B0` | … `sub_43DC30`, `sub_440050`) and given to the sound each frame (`sub_43C7B0`) |
| `g_net_mode` | `sub_527D50`, `sub_5259A0` | … the server's Must Be Stopped and Forced Driving View (spec_multijoueur 8.7: its information's bits, applied by every machine, the host's too, `sub_527D50` -> `sub_5259A0`) |
| `g_cam_held` | `byte_74EF6C` | A cinematic script holds the cameras (CAMERA_ACQUIRE_CONTROL, `byte_74EF6C`) |
|  | `sub_43B2B0` | … the track camera's automatic choice stops (`sub_43B2B0`; spec_mods_seuls 3) |
| `g_clock` | `dbl_9D5C80` | The session clock, seconds into the session (`dbl_9D5C80`) |
|  | `sub_48F620` | … as the game's end of frame adds the frame's (`sub_48F620`, one of the functions that put the x87 at 53 bits: spec_multicorps 23, 26) |
| `g_exit_was_paused` | `byte_AB8AC4` | … yte_AB8AC4: the session was paused already when that menu opened |
| `g_timed_T` | `flt_74B658`, `sub_46A5C0` | … the AIW's reference lap time at each line crossing (`flt_74B658`, the time the career's lap gain takes, `sub_46A5C0`) |
| `g_zone_dent` | `sub_58FB40` | … dent severity of the eight places round the body (RaceHud.dent, `sub_58FB40`) |
| `g_limiter_hint` | `byte_73476C` | … yte_73476C: the hint of the limiter left on, once in the run (`sub_577170`) |
|  | `sub_577170` | … of the limiter left on, once in the run (`sub_577170`) |
| `g_drive_watch` | `sub_43B8E0`, `sub_4390B0` | The cameras' manager (spec_commandes 10; `sub_43B8E0`, `sub_4390B0`) |
| `g_sound_gear` | `sub_56C330`, `sub_5952D0` | … gear-change sounds are events of each car's own gearbox (the player's `sub_56C330`, the AI's `sub_5952D0`, spec_son 4.3) |
| `g_snd_tyre` | `sub_593310` | … into the vehicle at the car's 40 Hz tick (`sub_593310` as a landmark) |
| `g_hit_j` | `sub_5A7BD0` | … of the player's car since its last sound frame (`sub_5A7BD0`) |
| `chat_color` | `sub_4BD200` | The chat box's colour of a line (`sub_4BD200`) |
|  | `sub_4BB3B0` | … field's), from the game's table of 132 dark colours (`sub_4BB3B0`: red, green and blue in steps of 0x11 up to 0x55, a^2 + g^2 + b^2 <= 30, black left out) |
| `chat_line` | `sub_4B4930` | " then the text (`sub_4B4930`: "%s: ") |
|  | `sub_52F560` | … name at most 63 characters and the line 127 (`sub_52F560`) |
|  | `sub_4BD200` | The session's chat boxes (`sub_4BD200`) |
|  | `sub_54AA40` | … the line in its colour, the box's sound (`sub_54AA40`(4, 1)) |
| `race_chat_typed` | `sub_4C3BB0` | A line typed in the chat's box (`sub_4C3BB0`) |
|  | `byte_73476D` | … race_load makes a session without the local player's car (the game's `byte_73476D` = 0: the field alone in the order, the results and the pictures, nothing to drive, the cameras on the field's cars) |
|  | `sub_4C3BB0` | A line typed in the chat's box (`sub_4C3BB0`, spec_petits_systemes 2) |
| `learn_event` | `sub_430FC0`, `sub_41C150`, `sub_4316E0` | What Autocalibrate AI Mode says (ai.c's hook; `sub_430FC0`, `sub_41C150`, `sub_4316E0`) |
|  | `sub_530350`, `sub_52F560` | … the exe's English format and posted through the chat (`sub_530350` -> `sub_52F560`) |
|  | `sub_4316E0`, `sub_423430` | English in every language (`sub_4316E0`, `sub_423430`) |
|  | `sub_423430` | The replies to the chat's "status" and "finish" (`sub_423430`) |
| `g_ai_due` | `sub_461870` | … spec_controle_ia) ---------- The command asks for a switch (`sub_461870`) |
| `g_mon_t0` | `sub_4BCF20`, `sub_4BCE50` | No AI Control 0 (spec_controle_ia 2.6; `sub_4BCF20`, `sub_4BCE50`) |
| `build_sessions` | `sub_4647E0` | … goes back to Practice 1 as the game's does (`sub_4647E0`(1)) |
| `place_of` | `sub_593310` | … which the full model's step writes at every step (`sub_593310`) |
|  | `sub_595A30`, `sub_595920`, `sub_4840F0` | … the lap distances and the order (`sub_595A30`, `sub_595920`, `sub_4840F0`) |
|  | `sub_46B7D0` | … `sub_595A30`, `sub_595920`, `sub_4840F0`), the flags and the blue flag (`sub_46B7D0`) |
|  | `sub_5A0DA0` | … `sub_46B7D0`), the steward's cut track, the incidents, Vehicle Removal (`sub_5A0DA0`) |
| `g_crash` | `sub_5A6E50` | … 3) for the player's car as for the AI (`sub_5A6E50` as a landmark; spec_replacements 2) |
| `g_rp_saved_watch` | `sub_44AB70`, `sub_44AD50` | … the free view as the instant replay found them (`sub_44AB70` keeps the focused vehicle and the free view's switch, `sub_44AD50` gives them back at its end when the player is in the car) |
| `SlotOffset.dist3` | `sub_469F00` | the same in 3D (`sub_469F00` as a landmark: the grid's alignment and the false start) |
| `SEV_CARS` | `sub_48A870` | … each car still in the race weighs in afresh (spec_commissaire 1, `sub_48A870` as a landmark) |
| `PitLine.posed` | `sub_55EF40`, `sub_560670` | The option on the car (the setup's, then what the last service set: `sub_55EF40`, `sub_560670`) |
| `race_update` | `dword_AB8AE0` | Vehicle Removal (`dword_AB8AE0` = 2, spec_replacements 8) |
|  | `sub_48B200` | The keyboard's Space in a race (`sub_48B200`: the steward's +228, kept until the session starts again) |
|  | `sub_482F60`, `sub_463490` | The Restart Race command (spec_commandes 11.4; `sub_482F60`, `sub_463490`) |
|  | `sub_5A6500` | Horn (spec_commandes 7.2; `sub_5A6500`) |
|  | `sub_577170`, `sub_57BE30` | … through the dictionary here, on the main thread (`sub_577170`, `sub_57BE30` translate them as they post them) |
|  | `sub_57BE30`, `sub_56C000` | The limiter's switch at each step (`sub_57BE30` -> `sub_56C000`) |
|  | `sub_577170` | Then the hint (`sub_577170`) |
| `race_run_steps` | `sub_4625A0` | The player car's driving time above 1 m/s (`sub_4625A0`) |
|  | `sub_4527B0` | The replay's pass of the frame (`sub_4527B0`) |
| `race_pause_command` | `sub_4634E0` | Pause (`sub_4634E0`) |
|  | `sub_48F620` | A multiplayer session (spec_multijoueur 8.7, `sub_48F620`) |
| `race_pause_command_ok` | `sub_48F620` | The Pause command's own condition (`sub_48F620`; spec_commandes 11.2) |
|  | `sub_48F620` | … in a race from the green to the end (`sub_48F620`) |
| `race_monitor_look` | `sub_4390B0` | … watched car's cameras, the player out of the car (the vehicle cameras' update reads the looks whatever the page, `sub_4390B0`) |
| `race_time_slow_command` | `sub_48F620`, `sub_48E3B0` | Ctrl+G, a fixed key of the game's main loop (`sub_48F620`, `sub_48E3B0`) |
| `race_time_acc_command` | `sub_48E3B0` | Time Acceleration (`sub_48E3B0`) |
| `race_frame_scale` | `sub_48F620`, `dword_7508EC` | … sets the scale back to 1 at every frame (`sub_48F620` with `dword_7508EC` = 2, as a network event would; spec_commandes 22.5) |
| `exit_items` | `sub_4BD440`, `sub_4BBF70` | Escape in the car (`sub_4BD440`, `sub_4BBF70` as landmarks, spec_menus_seance_options 2.9) |
|  | `sub_4BBF70` | Restart Race (`sub_4BBF70`) |
| `race_exit_request` | `sub_4BD440` | Must Be Stopped (`sub_4BD440`) |
|  | `sub_4BD440` | The menu opened (`sub_4BD440`, its state 0 -> 1, single player) |
|  | `byte_AB8AC4` | … the session's pause flag kept (`byte_AB8AC4`) |
|  | `sub_4634E0` | … a session going on is paused (`sub_4634E0`(1)) |
|  | `sub_54A5E0`, `sub_548890` | … so is every voice and stream of the sound (`sub_54A5E0`, the sound system's method +20, `sub_548890`: each voice of the pool and each stream paused where it is) |
|  | `sub_4BD440`, `sub_4634E0`, `sub_521C90` | Off the network only (`sub_4BD440`: `sub_4634E0`(1) and the sound's pause when `sub_521C90` is 0) |
| `exit_menu_close` | `sub_4BD440` | The menu closed (`sub_4BD440`, its state 1) |
|  | `sub_4634E0` | … a pause the menu made is ended (`sub_4634E0`(0)) |
|  | `sub_44ACA0` | … 0)) unless Instant Replay was chosen (the replay begins on the paused session, `sub_44ACA0` restores that flag at its end) |
|  | `sub_54A600`, `sub_548900` | … back where they were when the session goes on (`sub_54A600`, the method +24, `sub_548900`) |
|  | `sub_54A620`, `sub_548820` | … every other choice stops every voice and stream (`sub_54A620`, the method +16, `sub_548820`, as the return to the monitor does) |
| `race_exit_menu` | `sub_4BD440` | … squared above 16) without falling faster than 20 m/s (`sub_4BD440`, state 1) |
|  | `sub_4BC010` | The reading of `sub_4BC010` found a lookup in the dictionary; … |
| `race_follow_ai` | `dword_756A64` | … cameras follow, which the HUD and the instruments show (`dword_756A64`) |
|  | `dword_756A64` | … follow, the one the HUD and the instruments show (`dword_756A64`) |
| `race_map_lane` | `sub_4B9E70` | The Automap's offset of a car (`sub_4B9E70`) |
| `race_start_lights` | `sub_488900` | The reconnaissance laps (`sub_488900`, phase 1) |
| `race_hud_car` | `sub_4B8CC0`, `sub_4B7170` | … the engine of the damage picture stay the player's (`sub_4B8CC0` asks the watched car to be the player's, `sub_4B7170` reads the player's engine) |
| `race_hud` | `sub_4B8D70` | … line, as the white and chequered icons read it (`sub_4B8D70`) |
|  | `sub_51C120`, `sub_4B8CC0`, `sub_4B8D30`, `sub_4B60D0`, `sub_4B7170` | The watched car's instruments for the HUD (`sub_51C120`, `sub_4B8CC0`, `sub_4B8D30`, `sub_4B60D0`, `sub_4B7170`) |
| `hud_yellow` | `sub_4B60D0` | The yellow icon and LEDFY of a car (`sub_4B60D0`) |
| `aid_commands` | `sub_461870`, `sub_4610D0` | The 11 aids' commands (spec_commandes 13, spec_aides 1.3; `sub_461870` -> `sub_4610D0`) |
|  | `sub_4610D0` | … the state each through the dictionary, in that order (`sub_4610D0`, a buffer of 128 bytes) |
|  | `sub_4610D0`, `sub_4D6200` | … steps, as an aid changed in the options does (`sub_4610D0`'s first write, `sub_4D6200` for the APP_SPINBOX_DRIVINGAIDS_* spinners; spec_aides 1.3) |
| `paused_car_commands` | `sub_4625A0`, `sub_461870` | … loop still runs at every frame, its time 0 (`sub_4625A0` -> `sub_461870` is skipped only at the monitor and in a replay) |
|  | `sub_461870` | … 0 -> `sub_461870` is skipped only at the monitor and in a replay), so the car's commands of `sub_461870` act there as when it goes on: Reset Force Feedback, Pit Request, Spee … |
|  | `dbl_9D5C70` | … the boost, Ignition, Starter, the seat and the mirror (on the frame's real time, `dbl_9D5C70`) |
|  | `sub_539CC0` | AI Control, Driver Hot Swap and the hardware plugins (`sub_539CC0`, every frame of the session) |
|  | `sub_4390B0` | Toggle Mirror is the camera manager's (`sub_4390B0`) |
|  | `sub_5A6500` | … read by the player's vehicle's pass of the frame (`sub_5A6500`, type 0, in the car) |
|  | `sub_463F90`, `sub_4420A0` | … every frame, pause and the box of Escape included (`sub_463F90` -> `sub_4420A0`) |
|  | `sub_54A5E0` | … 57) on a voice pool paused with the session (`sub_54A5E0`) |
| `camera_manager_commands` | `sub_43B8E0`, `sub_4390B0`, `sub_433A30` | The camera manager's commands read at every frame (`sub_43B8E0`, `sub_4390B0`, `sub_433A30`; spec_commandes 10) |
|  | `sub_43A4C0`, `sub_43ACC0` | … the controller file's HMD Left/Right, Up/Down and Fore/Aft Range (`sub_43A4C0`, `sub_43ACC0`) |
| `race_commands_frame` | `sub_461870` | The aids act in the pause too (`sub_461870` runs at every frame of the session in the car) |
|  | `sub_4634E0` | … it pauses the session (`sub_4634E0`(1)) |
|  | `sub_463F90`, `sub_4BD440`, `sub_4420A0`, `sub_4625A0` | … 1)) and the world loop still runs under it (`sub_463F90` calls `sub_4BD440`, then `sub_4420A0` and `sub_4625A0`, at every frame) |
|  | `sub_43C7B0`, `sub_43B8E0` | The camera manager's commands of the frame (`sub_43C7B0` -> `sub_43B8E0`) |
|  | `byte_74EF6C` | … only the Replay Studio locks them (`byte_74EF6C`) |
| `race_monitor_commands` | `sub_463F90`, `sub_43C7B0`, `byte_AB8ADC` | … runs its camera manager there as in the car (`sub_463F90` calls `sub_43C7B0` whether the interface is shown or not, `byte_AB8ADC`) |
|  | `sub_461870` | … the car's own commands (`sub_461870`) |
|  | `sub_4BAE20` | … `sub_461870`) return at the monitor, the HUD's (`sub_4BAE20`) |
|  | `sub_482F60` | … `sub_4BAE20`) and Restart Race (`sub_482F60`) |
|  | `sub_539CC0` | … use of hardware plugins every frame of the session (`sub_539CC0`) |
|  | `sub_43C7B0`, `sub_43C210` | The automatic director armed (`sub_43C7B0`: `sub_43C210` in place of the commands) |
|  | `sub_52D580` | Passenger Select (`sub_52D580`) |
|  | `sub_539CC0` | … commands, the looks) and Toggle use of hardware plugins (`sub_539CC0`) |
| `label_project` | `sub_4BA630` | Display Vehicle Labels (spec_commandes 12.1; `sub_4BA630`) |
| `race_labels` | `sub_4BA630` | … ub_4BA630 |
|  | `sub_524010` | … remote car whose node lags past Collision Fade Thresh (`sub_524010`) |
|  | `sub_524090` | … car's label ends with its latency, " [n]" ms (`sub_524090`) |
|  | `sub_4BA630` | … the laggy remote cars only (`sub_4BA630`) |
| `RaceWeekend.grid_of_slot` | `sub_46D930` | … the season's CurrentGridPosition (`sub_46D930`) |
| `RaceLabel` | `sub_4BA630` | Display Vehicle Labels (spec_commandes 12.1; `sub_4BA630`) |
| `RaceLabel.laggy` | `sub_4BA630` | a remote car whose node lags (Display Laggy Labels, `sub_4BA630`) |
| `RacePitLine` | `sub_55DA90`, `sub_55F620` | The pit menu of the MFD's pit page (spec_hud 8, `sub_55DA90` / `sub_55F620`) |
| `RaceHud.dent` | `sub_58FB40` | … .2 of the eight places round the body (`sub_58FB40`) |
| `RaceHud.control` | `sub_51E260` | its control type (`sub_51E260`) |
| `RaceHud.up_rpm` | `sub_51C120` | … the gear turns red above it (`sub_51C120`) |
| `RaceHud.full_rpm` | `sub_5A1630` | … the rev limit of the factory setting (`sub_5A1630`) |
| `RaceHud.overheat` | `sub_4B8CC0` | the player's engine overheats (`sub_4B8CC0`: oil above H0 + 3 H1 with failures on, the watched car the player's) |
| `RaceHud.fuel_low` | `sub_4B8D30` | … 05 x Fuel Consumption Multiplier of the tank (`sub_4B8D30`) |
| `RaceHud.yellow_lit` | `sub_4B60D0` | the yellow icon and LEDFY now (`sub_4B60D0`: a local yellow where it is; under a caution its first half of each second, or lit in the queue with the caution pending or the safety car out) |
| `RaceHud.engine_state` | `sub_4B7170` | the damage picture's engine (`sub_4B7170`, part 11) |
| `RaceHud.follow` | `sub_4822F0` | the Automap's car to follow (`sub_4822F0`) |

## `game/race_cameras.c`

| Port | Game | Note |
|---|---|---|
| `load_vehicle_cams` | `sub_5662B0` | The cockpit info is the game's merged text (`sub_5662B0`, phys_cockpit_text: the file, the VEH itself when it names none that is found, then the CPIT= lines of the vehicle's upgrade levels; ai: an AI car's) |
|  | `sub_563D10` | the reader's default (`sub_563D10`) |
| `apply_starting_view` | `sub_43B6A0` | View in multiplayer, the player driving his own car (`sub_43B6A0`) |
| `vehicle_cam_far` | `sub_475FD0`, `sub_434370` | … of every vehicle loaded and of the camera set (`sub_475FD0`, `sub_434370`) |
| `attached_view` | `sub_58E2B0` | Eyepoint moved by the head and the seat (Seat Adjustment Up and Aft, `sub_58E2B0`) |
|  | `sub_58E2B0` | The seat (`sub_58E2B0`, spec_commandes 8) |
|  | `sub_58E2B0` | … cockpit's vibration moves the eye along the world's axes (`sub_58E2B0`, spec_retros_cockpit 6) |
| `free_view_set` | `sub_436970` | The free view on or off (`sub_436970`) |
| `say_tmode` | `sub_43B8E0` | The group's message (`sub_43B8E0`) |
| `enter_trackside` | `sub_439840` | The trackside cameras taken without a press (`sub_439840`(10, 1)) |
| `cameras_step` | `dbl_9D5C78` | … choice and aim on the frame's game time dt (dt_s, `dbl_9D5C78`) |
|  | `dbl_9D5C70`, `sub_43D170`, `sub_4390B0` | … smoothing and the glances on its real time real (dt_r, `dbl_9D5C70`: the vehicle's cameras' update `sub_43D170` and the glances `sub_4390B0` take that one; spec_cameras 4.3, 8, spec_reglages C 2.1) |
| `cameras_replay_pending` | `sub_43ACC0` | … the track's cameras move by the replay's own time (`sub_43ACC0`: dt_s is the replay's step, its size for the path and the zoom, signed for the aim, backward while rewinding) |
| `load_track_cams` | `sub_43C7B0`, `sub_43FFD0`, `sub_43DBE0` | A set ListenerPos negated as Position: the camera manager negates the point the camera's method 8 gives (`sub_43C7B0`; `sub_43FFD0`, `sub_43DBE0`; spec_son 20.1) |
| `forced_view_frame` | `sub_43C7B0`, `sub_463F90` | The game's camera tick (`sub_43C7B0`, called by `sub_463F90` once a frame) |
|  | `sub_4420A0`, `sub_5A6500` | … every vehicle is posed at the frame's game clock (`sub_4420A0`, `sub_5A6500`) |
|  | `sub_5882E0`, `sub_43B2B0`, `sub_588980`, `sub_58E2B0` | … its graphics pose (vehicle + 0xAB4: the trackside aim `sub_5882E0` and choice `sub_43B2B0`, the vehicle's cameras `sub_588980` and `sub_58E2B0`) |
|  | `dbl_9D5C78` | The track's cameras move by the frame's game time (`dbl_9D5C78`; the replay's while one plays) |
|  | `dbl_9D5C70` | … and the glances move by the frame's real time (`dbl_9D5C70`, measured between two ticks) |
|  | `sub_43C3C0` | Forced Driving View, each frame (`sub_43C3C0`) |
|  | `sub_43B6A0` | … is replaced by the starting view under the rule (`sub_43B6A0`) |
| `rp_frame_time` | `sub_463F90`, `sub_4420A0`, `dbl_752530` | … replay clock once a frame by the frame's time (`sub_463F90` gives `sub_4420A0` the replay's clock, `dbl_752530`, at each frame; spec_cameras 8.4) |
| `view_vehicle` | `sub_43B830`, `sub_435E00`, `sub_43B8C0` | View Next / Previous / Original Vehicle (spec_commandes 10.2; `sub_43B830`, `sub_435E00`, `sub_43B8C0`) |
| `camera_change` | `sub_43A270` | Push To change camera view (spec_cameras 1.9; `sub_43A270`) |
| `swingman_adjust` | `sub_4390B0`, `sub_433A30` | The swingman's adjustments (spec_cameras 1.6, 4.4; `sub_4390B0`, `sub_433A30`) |
| `free_view_frame` | `sub_43B8E0`, `sub_439DD0` | The free view at every frame (spec_commandes 10.4; `sub_43B8E0`, `sub_439DD0`) |

## `game/race_capture.c`

| Port | Game | Note |
|---|---|---|
| `car_ai_head` | `sub_5976B0` | … stands still at its place or without its driver (`sub_5976B0`: engine speed 0 and within 2 m of its garage, or the driver gone, spec_replacements 8.3) |
| `crew_view_fill` | `sub_563220` | The jacks' windows are pit_jacks' (`sub_563220`) |
| `capture_crew` | `sub_4C8510` | … at the wheel and at the monitor (its picture draws the scene's MAINVIEW, `sub_4C8510`) |
|  | `sub_5A7520`, `sub_491C60` | … an instant replay as they stood when it began (nothing runs the pit object of a replayed car, and the replay applies the crew's event to a remote car only: `sub_5A7520`, `sub_491C60`) |
|  | `sub_55C170` | … 1) from the stall (`sub_55C170`) |
|  | `sub_562CA0` | … at the same offset from the car's point R (`sub_562CA0`) |
|  | `sub_4BAE20`, `sub_4BA220` | The box outline (`sub_4BAE20`, `sub_4BA220`) |
|  | `sub_469F00` | … while the car is not lined up on it (`sub_469F00`) |
|  | `sub_469F00` | Lined up (`sub_469F00`(0, 0)) |
| `outline_draw` | `sub_5D7710` | The outline's four segments as the game's line list (`sub_5D7710`) |
| `capture_beams` | `sub_439840` | … draws them with the driving and onboard cameras only (`sub_439840`) |
| `g_pyl_num` | `sub_4B7670` | ---------- The number pylon (pylon.h; spec_circuits 11.1; `sub_4B7670` from OnScreen's frame) |
| `g_dir_clock` | `sub_43C210` | ---------- The automatic director (camera.h; spec_cameras 7.2; `sub_43C210` in the camera manager's frame) |
| `capture_cars` | `sub_5960C0` | … pit lane for a car whose engine has SpeedLimiter (`sub_5960C0`, spec_phares 3.4) |
|  | `sub_588E20` | … camber, toe), as the game draws them (`sub_588E20`) |
|  | `sub_5A6500`, `sub_588C70` | The safety car's wheels: an AI car's, each one's height from its own suspension (the wheels' update chooses by the controller type, never by the slot: `sub_5A6500` -> `sub_588C70`; spec_safetycar 3.3.2) |
| `draw_ai_exec` | `sub_5B2BA0` | … its byte +0x17AF, "leading" (`sub_5B2BA0`, spec_circuits 11.3) |
| `DrawnPieces.sc_steer` | `sub_4420A0`, `sub_5A6500`, `sub_47F580`, `sub_58D890` | The safety car's steering as drawn: every vehicle's update of the frame reaches slot 104 too (`sub_4420A0` -> `sub_5A6500`) and copies its steering command to the value shown (`sub_47F580`), which turns its WHEEL instance (`sub_58D890`; spec_cameras 5.1) |
| `draw_car_exec` | `sub_4BA220` | The box outline, in the main view only (`sub_4BA220` draws in the main camera's view) |

## `game/race_control.c`

| Port | Game | Note |
|---|---|---|
| `ai_switch` | `sub_4863B0` | The rolling start's skip at its clock (`sub_4863B0`) |
|  | `sub_47F710` | The switch itself (`sub_47F710`) |
|  | `sub_4B3C90` | … to the AI, its bit, the force feedback reset (`sub_4B3C90`) |
|  | `sub_560670` | … its repair is the car's from its start (`sub_560670`, put on the full model now, which waits; ai.c puts it on the AI's car) |
|  | `sub_42D560` | At its stall (its point R within 1.75 m of the mark, `sub_42D560`) |
|  | `sub_563220` | … 2) and the service goes on as it began (`sub_563220` whatever the type) |
|  | `sub_563220` | The service goes on whatever the type (`sub_563220`) |
| `aid_line_get` | `sub_41AEE0` | The nearest waypoint is the game's (track_nearest_wp, `sub_41AEE0`) |
| `aid_line_nearest` | `sub_41AEE0` | The game's search (`sub_41AEE0` with the collision widths, as every call of the game passes; track_nearest_wp) |
| `aid_context` | `sub_4625A0` | … 53 bits, as the game's world pass runs them (`sub_4625A0`'s tree; spec_multicorps 23) |
|  | `sub_57BE30` | … the aids' context of the player's step (`sub_57BE30`) |
|  | `sub_5A6490` | … `sub_57BE30`) and the controls' second (`sub_5A6490`) |
|  | `sub_57BE30` | ArcadeSupport (`sub_57BE30`, spec_petits_systemes 1) |
| `ctl_player` | `sub_59D340` | The player's part of the word (`sub_59D340`) |
| `ctl_second` | `sub_5A6490` | Once a second of the session (`sub_5A6490`) |
| `toggle_ai` | `sub_461870` | Each step, at the command's place (`sub_461870`, spec 2.3) |
|  | `sub_4292C0`, `sub_480D90` | … of a stop with the car finished or disqualified (`sub_4292C0` event 6 -> `sub_480D90`) |
|  | `sub_59F670` | AI Controls Driver gives it to the AI again (`sub_59F670`(1, 0): not ported, the AI keeps it parked) |
|  | `sub_47FA60`, `sub_55E180` | Placed in its garage (`sub_47FA60` -> `sub_55E180`) |
| `ai_drop` | `sub_4BD440`, `sub_480D90` | The car leaves the AI without a transfer (placed again, a new session: `sub_4BD440`, `sub_480D90`) |
| `g_bias_t` | `sub_461870` | … in the order the game reads them each frame (`sub_461870`, spec_commandes 1.4) |
|  | `sub_463F90`, `sub_539CC0` | … then Toggle use of hardware plugins (`sub_463F90` -> `sub_539CC0`, each frame of the session) |
|  | `sub_45FA00` | Bias Forward / Rearward's own repeat (`sub_45FA00`) |
| `bias_command` | `sub_56C040` | One step of the brake bias (`sub_56C040`) |
| `boost_command` | `sub_56C1F0` | One step of the boost chosen (`sub_56C1F0`) |
| `hw_plugins_command` | `sub_539CC0` | Toggle use of hardware plugins (spec_commandes 15; `sub_539CC0`, every frame of the session, in the car and at the monitor) |
| `car_commands` | `sub_4625A0` | … 53 bits, as the game's world pass runs them (`sub_4625A0`'s tree; spec_multicorps 23) |
|  | `sub_45F5F0`, `sub_45FA00`, `sub_461870` | … the car's commands (`sub_45F5F0`, `sub_45FA00`, `sub_461870`) |
|  | `sub_45F5F0`, `sub_56C000` | Speed Limiter (spec_commandes 6.3; `sub_45F5F0`, `sub_56C000`) |
|  | `sub_577170` | … ny press puts out the hint of `sub_577170` for the rest of the run (`byte_73476C`, `sub_461870`). |
|  | `byte_73476C`, `sub_461870` | … hint of `sub_577170` for the rest of the run (`byte_73476C`, `sub_461870`) |
|  | `sub_461870` | " then "On" or "Off", each through the dictionary (`sub_461870`) |
|  | `sub_461870`, `sub_45FA00` | Bias Forward / Rearward (6.1; `sub_461870`, `sub_45FA00`) |
|  | `sub_461870` | Adjust Seat Fore / Aft / Up / Down (8; `sub_461870`) |
| `looks_of` | `sub_4390B0` | The glances' commands (`sub_4390B0`) |
| `toggle_mirror` | `sub_4390B0` | Toggle Mirror (spec_commandes 7.3; `sub_4390B0`, the cameras' manager) |
| `pit_ai_object` | `sub_4277C0`, `sub_562F90` | … the AI's request (`sub_4277C0` -> `sub_562F90`: the state 1 from 0 or 4, without a message) |
|  | `sub_427840`, `sub_562FB0` | … 0 or 4, without a message) and its withdrawal (`sub_427840` -> `sub_562FB0`) |
|  | `sub_563750` | … `sub_427840` -> `sub_562FB0`), the request given up after Preparation[0] (`sub_563750`) |
|  | `sub_562CA0`, `sub_563220` | … the state 3, its start and end the service's (`sub_562CA0`, `sub_563220`) |
|  | `sub_560670` | … `sub_562CA0`, `sub_563220`), its description the AI's times (no preparation for a car of the AI's type, `sub_560670`) |
|  | `sub_563750` | AI's type, `sub_560670`), "Pit Timer" posted at each step (`sub_563750`: the local player's stall) |
|  | `sub_563220` | … on, its information posted, its end at its release (`sub_563220`: service_done, the AI's car keeping its jacks and tank; the AI's stop ends then too) |
|  | `sub_563220` | A stop of 0 s (the arrival's state 3 ends at once, `sub_563220`) |
| `limiter_autopit` | `sub_57BE30`, `sub_56C000` | … limiter's switch at each step of the player's car (`sub_57BE30` -> `sub_56C000`, spec_aides 12 point 2) |
|  | `sub_56C000` | … when it changes on a car with a limiter (`sub_56C000` called not silent) |

## `game/race_draw.c`

| Port | Game | Note |
|---|---|---|
| `prepare_view` | `sub_43C7B0` | The camera manager's listener (`sub_43C7B0`, spec_son 13.6) |
| `disp_mode_of` | `sub_439780` | … display mode of the watched car for a camera (`sub_439780`) |
| `rear_view_on` | `sub_4342E0` | … the rear view is drawn (`sub_4342E0`, spec_perf 1.3) |
| `mirror_prepare` | `sub_58E350` | The mirror's pose (spec_retros_cockpit 1.3 to 1.5; `sub_58E350`) |
| `instruments` | `sub_5687C0` | The instruments of the watched car (`sub_5687C0`) |
|  | `sub_5687C0` | AI Control is an AI car to its instruments (control type 1, `sub_5687C0`) |
|  | `sub_5668A0` | The status LEDs' rules on the watched car (`sub_5668A0`) |
|  | `sub_4B80B0` | … the player's and its launch control is not off (`sub_4B80B0`) |
|  | `dword_756A6C` | The pit menu of the player's car (`dword_756A6C`) |
|  | `sub_4B92F0` | … picture composed once for the HUD and the LCD (HUDDAMAGEBKGD, `sub_4B92F0`) |
| `race_offscreen_prepare` | `sub_5687C0`, `dword_756A64` | The watched car's instruments (`sub_5687C0` reads `dword_756A64`) |
| `worldref_frame` | `sub_58D060` | WORLDREF's car (spec_scene_reflets 5.4, `sub_58D060`) |
|  | `sub_43B4C0` | … become 0 in their order, then the watched one (`sub_43B4C0` puts the old one back to 0 first) |
| `race_draw_prepare` | `sub_55BAF0` | … script's walk along the grid shows its own TrackingCam (`sub_55BAF0`; spec_mods_seuls 6) |
| `race_draw_execute` | `sub_5EAF70` | The reflection mappers' maps, before the main view (`sub_5EAF70` renders them before each view) |

## `game/race_net.c`

| Port | Game | Note |
|---|---|---|
| `race_net_delay_graphics` | `sub_480B90` | … ub_480B90: not a dedicated server, the option on, a multiplayer session, not th … |
|  | `sub_4BC7C0` | … in the port, this machine's player in his car (at the monitor `sub_4BC7C0` loads them at once) |
| `delayed_graphics_load` | `sub_481640`, `sub_4BC7C0`, `sub_461680` | The delayed graphics given back (`sub_481640` from `sub_4BC7C0` at the monitor and from `sub_461680` at a session's start) |
| `race_seating` | `dword_756A64` | The car the cameras show (`dword_756A64`) |
|  | `sub_5283B0` | … no seat of this machine (`sub_5283B0` without a session) |
|  | `sub_51E260` | Show Seating (`sub_51E260`) |
| `race_net_control_get` | `sub_469940` | … state, the laps the cautions added, the local yellows (the slow cars' lap distances and how long they stay: the port's form of the sector flags the game sends in each car's scoring record, `sub_469940`) |
| `net_host_rule` | `sub_489470`, `sub_488900`, `sub_4844A0` | The server's start in multiplayer (`sub_489470`, `sub_488900`, `sub_4844A0`; spec_multijoueur 8.9) |
| `race_net_ride` | `sub_52AE90`, `sub_5BC880` | A passenger (spec_multijoueur 6.2, `sub_52AE90` -> `sub_5BC880`) |
| `race_net_countdown` | `sub_461870`, `sub_52D580` | A hot swap's countdown in the message centre (`sub_461870`, `sub_52D580`) |
| `race_net_hand_car` | `sub_52D580`, `sub_59F670` | … machine hands its car over at a hot swap (`sub_52D580`'s participant whose slot another node now drives: its vehicle becomes a remote one, `sub_59F670`(2, 1)) |
| `race_net_take_car` | `sub_52D580`, `sub_581220`, `sub_59F670`, `sub_572CE0` | The co-driver's machine takes the car (`sub_52D580`'s passenger with the take-over bit: its vehicle the player's, the physics made again from it, `sub_581220`, then `sub_59F670`(0, 1) and `sub_572CE0`, "GO!") |
|  | `sub_59F670`, `sub_5780E0` | … the car in motion where this machine shows it (`sub_59F670` from a remote car: its shown place, axes and velocity, every body of the car given that velocity, `sub_5780E0`) |
| `race_net_penalty` | `sub_4673F0`, `sub_4678E0` | … or taken off the player's car by the server (/addpenalty, /subpenalty: the game's `sub_4673F0` and `sub_4678E0` on the car's record, spec_multijoueur 4.3) |
| `race_goto_session` | `sub_529880` | The session of that kind begun (a multiplayer client following the server's change, its "Next session" or a restart, class 3 subtypes 0 and 44: `sub_529880` sends every machine back to its monitor and the session changes; the server's /restartwarmup) |
| `race_net_throw_yellow` | `sub_48A810` | The multiplayer's administrator (spec_multijoueur 4.3, `sub_48A810`) |
| `race_net_drivers` | `sub_532CE0` | The car's drivers on the network (spec_multijoueur 6.2: the vehicle's drivers are its participant's and its passengers', `sub_532CE0`) |
| `race_net_pit_swap` | `sub_560670` | … stop's DRIVER line on a co-driver riding the car (`sub_560670`) |
| `race_net_vehicle` | `sub_581220` | … machine loads the slot's car before it takes it (spec_multijoueur 6.2: `sub_581220` makes the player's physics again from the slot's vehicle with that vehicle's own upgrade list) |
| `race_net_temp_body` | `sub_480B90`, `sub_4BC7C0`, `sub_461680` | … back at the monitor or the next session begins (`sub_480B90`, `sub_4BC7C0`, `sub_461680`) |

## `game/race_pits.c`

| Port | Game | Note |
|---|---|---|
| `player_driver_now` | `sub_530350`, `sub_52F560`, `sub_4BD200` | ---------- The chat outside a network (spec_petits_systemes 2: `sub_530350` -> `sub_52F560`, `sub_4BD200`) |
|  | `sub_4BD200` | The current driver of the player's car (the chat's colour, `sub_4BD200`) |
| `race_pit_vp` | `flt_9D4B6C`, `sub_489470` | The lane's limit Vp as the game keeps it (`flt_9D4B6C`, `sub_489470`) |
|  | `sub_46B7D0` | … player's pit limiter and messages, the steward's speeding judge (`sub_46B7D0`) |
|  | `sub_48A870` | … `sub_46B7D0`), the incidents' lane threshold (`sub_48A870`) |
|  | `sub_425CC0`, `sub_429D50`, `sub_42C020` | … the lane, its wp_wpse point and its caps' floor (`sub_425CC0`, `sub_429D50`, `sub_42C020`) |
|  | `flt_9D4B6C` | … limit Vp in m/s as the game keeps it (`flt_9D4B6C`: game_kph_ms of race_pit_limit_kph) |
| `say_pit_speed_limit` | `sub_560290` | … at the lane's entry (`sub_560290`) |
|  | `sub_4BC3B0` | … and when the player gets in in the lane (`sub_4BC3B0`) |
|  | `sub_481B70` | N is Vp x 3.6 (x 2.236936292054402 in mph) rounded to the nearest integer, ties to even: `sub_481B70` is an x87 FISTP, which rounds in the unit's rounding mode (to the nea … |
| `pits_open_player` | `sub_55E1C0` | The pits open to the player (`sub_55E1C0`) |
| `pit_object_in` | `sub_560290` | … pit object's part of the entry into the lane (`sub_560290` for every car, whoever drives it; spec_stands 8.3) |
| `pit_lane_in` | `sub_560290` | Entering the pit lane (`sub_560290`, spec_penalites 5.1) |
|  | `sub_467F20` | … outside a race a timed lap is spoiled (`sub_467F20`) |
|  | `byte_B1D6BC` | The car's SpeedLimiter, not its switch (`byte_B1D6BC`, the player's object +0x278C) |
| `pit_object_out` | `sub_560490`, `sub_482890` | … pit object's part of the exit from the lane (`sub_560490` for every car, whoever drives it: `sub_482890` calls it at the XPITOUT polygon) |
| `exit_under_red` | `sub_560490` | … exit from the lane under the exit's red light (`sub_560490`, for the types 0 and 1, spec_drapeaux_joueur 1) |
|  | `sub_467D60` | … in a race without a message or a debit (`sub_467D60`: its status 3; the text and the credits are the human's) |
|  | `sub_467030` | … the credits are the human's), nothing outside a race (`sub_467030` fines the type 0 only) |
| `pit_lane_out` | `sub_560490` | Leaving the pit lane (`sub_560490`, spec_penalites 5.2) |
| `stop_state` | `sub_47FA60` | … done, and 4 too once placed in its garage (`sub_47FA60`) |
|  | `sub_560490` | … `sub_47FA60`) until it leaves the lane (`sub_560490`) |
| `worker_place` | `sub_55C870` | The lane worker's place (`sub_55C870`) |
| `worker_second` | `sub_4625A0` | … 53 bits, as the game's world pass runs them (`sub_4625A0`'s tree; spec_multicorps 23) |
|  | `sub_55C740`, `sub_55E270` | … the pit workers (`sub_55C740`, `sub_55E270`) |
|  | `sub_55E270` | Once a second of the state 4 (`sub_55E270`) |
| `car_ref_frame` | `sub_595520` | … its turn and its point R (the AIW point of the car, `sub_595520`) |
| `pit_lane_test` | `sub_563750` | … he lane's test at the end of `sub_563750`, whoever drives the car (spec_stands 14.1, 14.7): a pit object marked … |
|  | `sub_593F50`, `sub_41AEE0` | … pit object marked in the lane whose vehicle's waypoint (`sub_593F50`, the game's search of `sub_41AEE0` from the waypoint kept, at the car's place, the 40 Hz object's position) |
|  | `sub_560490` | … its exit line but without its true exit's part (`sub_560490` with 0) |
|  | `sub_562B80` | … the stop's state 0 whatever it was (the crew hidden, `sub_562B80`) |
|  | `sub_42C020`, `sub_47FA60`, `sub_55E180` | A car put in its garage (after the AI's stop, `sub_42C020` state 12, or placed again, `sub_47FA60` -> `sub_55E180`) |
| `crew_step` | `sub_563750` | Each step, whoever drives the car (`sub_563750` runs for every car) |
|  | `sub_563750` | … the lane's test (every step in the states 1 to 3, at each whole second in the states 0 and 4: `sub_563750` returns at once otherwise) |
|  | `sub_55C740` | … the worker's clock in the state 2 (`sub_55C740`) |
|  | `sub_563750` | … test at each whole second of the state 4 (`sub_563750`: the step counter modulo 360 of the game's 1/360 s steps) |
|  | `sub_562E30` | … nly a change of the state through `sub_562E30` moves the crew (`sub_562B80`): to 1 or 2 shown on the stall, to 0 hidde … |
|  | `sub_562B80` | … change of the state through `sub_562E30` moves the crew (`sub_562B80`) |
| `k_pl_wheels` | `sub_55DA90`, `sub_55E8D0`, `sub_55EF40`, `sub_55F620`, `sub_560670` | ---------- The pit menu of the MFD (spec_hud 8; `sub_55DA90`, `sub_55E8D0`, `sub_55EF40`, `sub_55F620`, `sub_560670`) |
| `g_pit_jack_lines` | `sub_563220` | … the jacks' calendar (`sub_563220`) |
| `g_driver_name` | `sub_47D9D0` | The drivers of the player's car (the vehicle's four names, `sub_47D9D0`, spec_stands 8.11) |
| `g_driver_switch` | `sub_47F710` | … new driver's bit asks the other side to drive (`sub_47F710` after the change) |
| `drivers_read` | `sub_47D9D0` | … .Driver4 (`sub_47D9D0` reads Driver, then Driver1 to Driver4 into the four names, line by line) |
|  | `sub_4DBF60` | … drivers are the names in front without a gap (`sub_4DBF60` counts up to the first empty one) |
| `driver_change` | `sub_47F770` | … ub_47F770: another driver at the wheel; … |
| `race_test_lane_put` | `sub_4245B0` | … at its garage's spot (where the game's pack does not see it: within sqrt 3 m of it, `sub_4245B0`) |
| `race_test_pit_request` | `sub_560670` | … a stop/go penalty of 10 s given first (the menu's STOP/GO line then says Yes: the stop serves the penalty alone, `sub_560670`) |
| `line_wheel` | `sub_55E030` | … wheel whose held compound a tyre line's options follow (`sub_55E030`) |
| `tyres_restricted` | `sub_55E030` | The restricted lists (`sub_55E030`) |
| `pl_compound_of` | `sub_55E030` | … 0) and beyond the list (`sub_55E030`, spec_stands 8.9) |
| `tyre_counts` | `sub_55E890` | Tyre options (`sub_55E890`) |
| `damage_line` | `sub_55DF00` | … repair the damage needs, at most the HDV's Damage (`sub_55DF00`) |
| `stopgo_line` | `sub_55E700` | … to serve, Yes by default once one is owed (`sub_55E700`) |
| `menu_reset` | `sub_55EF40` | … setup fills it at the start of a session (`sub_55EF40`) |
|  | `sub_55EF40` | What the session lets the crew change (`sub_55EF40`, the free settings garage_adjust_mask) |
|  | `sub_55EF40` | The compound each wheel is held to (`sub_55EF40`) |
| `race_pit_key` | `sub_55F570`, `sub_55F5D0` | … line the session's free settings hold does not move (`sub_55F570`, `sub_55F5D0`) |
|  | `sub_4B7430`, `sub_55F570`, `sub_55F5D0` | Inc / Dec while the pit page is shown (`sub_4B7430`, `sub_55F570` / `sub_55F5D0`) |
| `pl_label` | `sub_55DA90` | The label through the dictionary (`sub_55DA90`, translated where the menu is drawn) |
| `pl_round` | `sub_481B70` | The game's rounding to an integer (`sub_481B70`: to the nearest) |
| `pl_fmt` | `sub_55F620` | … showing a value against the one on the car (`sub_55F620`) |
| `pl_value` | `sub_55F620` | "Yes" / "No", "Lap" / "Laps" through the dictionary (`sub_55F620`) |
| `PitSum` | `sub_560670` | The service's sum and description (`sub_560670`, for every car; shown for the player's car whoever drives it) |
| `pit_tyre_item` | `sub_4625A0` | … 53 bits, as the game's world pass runs them (`sub_4625A0`'s tree; spec_multicorps 23) |
|  | `sub_560670`, `sub_563220`, `sub_563750` | … the pit object's service (`sub_560670`, `sub_563220`, `sub_563750`) |
|  | `sub_560670` | … candidate is 1 s + its share of B_p (`sub_560670`) |
| `pit_desc_close` | `sub_560670` | The labels and "sec" through the dictionary (`sub_560670`) |
| `service_time` | `sub_560670` | Pit stop duration from the HDV's crew times (`sub_560670`) |
|  | `sub_560670` | … the tank set to it at once, without time (`sub_560670`) |
|  | `sub_560670` | Smart Pitcrew (`sub_560670`) |
|  | `sub_596070` | … a damaged tyre (`sub_596070`) |
|  | `sub_560670` | … its concurrent part comes 1 s later (`sub_560670`) |
|  | `sub_563220` | The jacks (`sub_563220`) |
|  | `sub_5A0870` | Each line's compound on its wheels (`sub_5A0870`) |
|  | `sub_596010` | … tyre at the pressure of the wheel's PRESS line (`sub_596010`) |
|  | `sub_563220` | The line's jacks are called (`sub_563220`) |
|  | `sub_595FE0` | The setup lines whose option is not the car's (`sub_595FE0`) |
|  | `sub_596010` | Pressures alone with PressureOnTheFly (`sub_596010` kind 1) |
|  | `sub_560670` | The driver (`sub_560670`) |
|  | `sub_5949E0` | DriverTime[0] + a draw x DriverTime[1] + x DriverTime[2] (x the game's `sub_5949E0` of the body's points, kept in [0, 1]: 0 here, spec_stands 8.13) |
|  | `sub_47F770` | … then the change (`sub_47F770`) |
|  | `sub_528670` | … the network a driver of the car riding it (`sub_528670`'s test) |
| `pit_desc_ai` | `sub_560670` | … description of the AI's service of the player's car (`sub_560670` for a car of the AI's type: no preparation) |
| `pit_jacks_law` | `sub_563220` | The jacks' lifts at a time of the service (`sub_563220`, spec_ia_suspension 6, spec_stands 8.8) |
| `pit_windows` | `sub_563220` | … service's lifted windows as pit_jacks' law lifts the wheels (`sub_563220`) |
| `service_repair` | `sub_560670` | The game's message of the repair (`sub_560670`: class 5, sub-type 1 for the full one) |
|  | `sub_491C60`, `sub_58FDC0` | The repair's record (`sub_491C60` cases 0 and 1 -> `sub_58FDC0`) |
| `service_done` | `sub_563220` | The end of the player's service (`sub_563220`) |
|  | `sub_563220` | … the AI began sets the tank to its target (`sub_563220`) |
|  | `sub_560670` | … were set on the car when the service began (`sub_560670`) |
|  | `sub_563220` | … the fuel is now the target (`sub_563220`) |
| `pit_timer_say` | `sub_563750` | … the service of the player's car, whoever drives it (`sub_563750`: the stall of the local player's vehicle, not its type) |
| `pit_request_command` | `sub_562EE0`, `sub_461870` | The Pit Request command (`sub_562EE0`, read by `sub_461870` at every frame of the session, the pause included) |
| `pit_update` | `sub_562EE0`, `sub_563750`, `sub_562CA0` | Stopping in the player's box (`sub_562EE0`, `sub_563750`, `sub_562CA0`) |
|  | `sub_563220` | … of the service by the tyre lines it applied (`sub_563220`) |
|  | `sub_47F710` | … the other side drives from now (`sub_47F710` at the change) |
|  | `sub_563220` | The fuel's flow (`sub_563220`) |
|  | `sub_560670` | … the menu and the car came in under green (`sub_560670`) |
|  | `sub_562FD0` | At the stall (`sub_562FD0`, spec_placement 3.8) |
|  | `sub_562CA0` | … 2 m/s (`sub_562CA0`, retried at each frame, the window no longer tested) |
|  | `sub_563750` | … the interface state 2, back to the monitor (`sub_563750`, spec_replacements 8.2) |
|  | `sub_560670`, `sub_528A10` | The stop's driver swap (`sub_560670` -> `sub_528A10`) |

## `game/race_replay.c`

| Port | Game | Note |
|---|---|---|
| `player_shown` | `sub_5A6500` | The player's car as the game draws it (`sub_5A6500`) |
| `car_ai_spin` | `sub_5A6500` | … tick, moved only within the game's 400 m gate (`sub_5A6500`, type 1) |
|  | `sub_480F30` | … while a replay plays, the recorded ones, ungated (`sub_480F30`) |
| `rp_rec_slot` | `byte_73476D` | A session without the local player's car (the kiosk, `byte_73476D` = 0) |
|  | `sub_472580` | … puts its AI cars at the slots from 0 (`sub_472580`) |
|  | `sub_450060` | … as the last session with a player left it (`sub_450060` writes +0x1C18 only with a player; 0 at the first, the manager being zeroed) |
|  | `sub_44C3B0` | … reading turns into the first slot with an entry (`sub_44C3B0`) |
| `other_sound_load` | `sub_480A90` | … a replayed car's entry's code (`sub_480A90`) |
| `race_chat_show` | `sub_4BD200` | … the results' stream, as the game shows a chat (`sub_4BD200`) |
| `rp_entry` | `sub_44A3D0`, `sub_47FB50` | … second name), the upgrade code of the vehicle's levels (`sub_44A3D0` -> `sub_47FB50`: its list after the track's configuration, spec_physique_inventaire 3.5) |
|  | `sub_44A170` | The safety car's entry: the VEH it loaded (`sub_44A170`, spec_replay 8.3) |
| `sc_driving` | `sub_5A6500` | The safety car's suspension in the recorder's and the network's samples, as an AI car's (`sub_5A6500`; spec_safetycar 3.3.2) |
|  | `sub_451F50`, `sub_480530`, `sub_4814A0` | … and its steering command, packed as any car's: the recorder samples every slot, 104 too (`sub_451F50` -> `sub_480530`), the server sends every vehicle it drives (`sub_4814A0`) |
| `rp_begin` | `sub_4524D0` | Session start (`sub_4524D0`) |
| `rp_cross` | `sub_46C6F0` | … lap's float start, at 53 bits, the event's float (`sub_46C6F0`) |
|  | `sub_46C6F0` | The car's fuel over its tank at the crossing (`sub_46C6F0`: the 11th byte) |
| `rp_pass` | `sub_4527B0` | The recorder's pass of a frame (`sub_4527B0`, each frame with the session's clock; spec_replay 3.1) |
|  | `sub_441F00` | … they changed, the cars, then the free objects' events (`sub_441F00`) |
| `g_rp_wx_t` | `sub_5C3C80` | session time of the weather's state last written (`sub_5C3C80`: weather +80) |
| `g_rp_dent` | `sub_58FB40`, `sub_58FDC0` | a replayed car's dents (its body's eight places: `sub_58FB40`, `sub_58FDC0`) |
| `rp_vehicle_sound` | `sub_5AFE80`, `sub_5AFFF0`, `sub_5A7BD0` | … c (`sub_5AFE80`, `sub_5AFFF0`, `sub_5A7BD0` record theirs) |
| `rp_storm` | `sub_5C3C80` | A storm's event as it happens (`sub_5C3C80` sends it as a message: lightning class 1, 6; thunder class 2, 1) |
| `rp_weather_record` | `sub_5C3C80` | After the weather's update of the frame (`sub_5C3C80`) |
|  | `sub_5C1AF0` | … the clouds' maps once after the session's start (`sub_5C1AF0`, the state's time then put far back) |
| `dent_add` | `sub_58FB40` | The dent of the place hit (`sub_58FB40`) |
| `DentPend` | `sub_5A5250` | … the replay's message of a dent (`sub_5A5250`: class 1, sub-type 7, every car) |
|  | `sub_44AB70`, `sub_58C270` | … going back makes a body again from its list (`sub_44AB70` -> `sub_58C270`) |
| `dents_take` | `sub_5A5250` | The game's message (`sub_5A5250`: class 1, sub-type 7) |
|  | `sub_58FB40` | … severity of the place hit on the player's HUD (`sub_58FB40`) |
| `dents_clear` | `sub_590210` | Every car's deformation forgotten (a new session: `sub_590210` with its first argument 1) |
| `dents_frame` | `sub_44AB70` | … the hulls with them (an instant replay going back makes them again too, as the game's meshes are one: `sub_44AB70`) |
| `rp_event_more` | `sub_491C60` | The game's events of a playback beyond the effects' (`sub_491C60`) |
|  | `sub_5C2470`, `sub_5C1BB0` | … the clouds' maps act in a file's playback only (`sub_5C2470`, `sub_5C1BB0`: not in an instant replay) |
|  | `flt_B24544` | The track's flash value (`flt_B24544`) |
|  | `sub_491C60` | The thunder (`sub_491C60` class 2, 1) |
|  | `sub_59B3C0`, `sub_58FDC0` | A repair at the stop (class 5, 0 or 1 -> `sub_59B3C0` then `sub_58FDC0`) |
|  | `sub_58CFC0` | … dents brought down to 1 and the body's trim (`sub_58CFC0`: its list's operation of type 1, every vertex within 7.5 cm of its rest place) |
|  | `sub_590210` | A car reset in its garage (`sub_590210` with its first argument 0: the return to the monitor, the getting in; class 1, sub-type 8) |
|  | `sub_491C60`, `sub_58FEB0` | … class 1, sub-type 8) read back (`sub_491C60` -> `sub_58FEB0`, as live) |
|  | `sub_58D010` | … the body's full repair (`sub_58D010`: type 2, every vertex at its rest place) |
|  | `sub_491BB0` | … the payload's float, the reset's clock (written past the header after `sub_491BB0`) |
|  | `sub_58FB40` | A deformation of the body (class 1, 7 -> `sub_58FB40`) |
| `rp_end` | `sub_452860` | Session end (`sub_452860`) |
| `rp_event` | `sub_491C60`, `sub_5AFDA0` | A vehicle's sound (`sub_491C60` class 2, sub-type 0 on a replayed vehicle -> `sub_5AFDA0`) |
| `rp_instant_end` | `sub_44ACA0` | The session's pause flag as the replay found it (`sub_44ACA0`) |
|  | `sub_44AD50` | … car and the free view's switch come back too (`sub_44AD50`: the camera commands of the replay may have moved them, race_commands_frame) |
|  | `sub_436970` | … puts the free view's angles and offsets to zero (`sub_436970`) |
| `rp_camera_now` | `sub_435F10` | … the camera manager's group (`sub_435F10`: 1, 2, 4, 8 a group of the track's cameras, 9 their cycle; 11 nose, 12 cockpit, 13 TV cockpit, 14 onboard, 15 swingman) |
| `rp_camera_apply` | `sub_541DE0` | A clip's camera made the active one (`sub_541DE0`, each frame of the studio's picture) |
| `race_studio_camera_to_clip` | `sub_4C2F30`, `sub_44B5F0` | REPLAYCHANGEVEHICLE in a file's studio (`sub_4C2F30` case 194 -> `sub_44B5F0`) |
|  | `sub_44B5F0` | … the active camera becomes the current clip's (`sub_44B5F0`) |
| `RP_THUMBS` | `sub_541B30`, `sub_543690` | The clips' pictures on the studio's timeline (spec_replay 9.9, 16.5; `sub_541B30`, `sub_543690`) |
| `race_studio_thumbs_exec` | `sub_543690` | … ub_543690 for each picture to make: the clip's camera made the active one, the … |
|  | `sub_541C80` | … holds the current time made the active one again (`sub_541C80`) |
| `rp_file_step` | `sub_5455E0` | A new timeline's clip takes the active camera (`sub_5455E0`) |
|  | `sub_50C600` | … the picture shows the clip's (`sub_50C600`) |
|  | `sub_5C3C80` | The weather of a playback (`sub_5C3C80` with the replay's time) |
| `race_instant_replay` | `sub_4527B0` | The Instant Replay command (`sub_4527B0`, every frame of the session in real time, in the car and at the monitor alike; spec_replay 5.1, spec_commandes 11.1) |
| `rp_monitor_step` | `sub_4BC7C0`, `byte_752593` | … raises the request at the return to the monitor (`sub_4BC7C0`, `byte_752593`) |
|  | `sub_44DDE0` | … the next frame of the recording starts it (`sub_44DDE0`) |
| `race_tape_delay` | `sub_4C96A0` | The monitor's text (`sub_4C96A0`) |
|  | `sub_481B70` | … the replay's delay behind the session, rounded (`sub_481B70`) |
|  | `sub_4C96A0` | … its delay behind the session, s (`sub_4C96A0`) |
| `race_set_display_lead` | `sub_5A6500` | … draws every vehicle carried to the frame's game clock (`sub_5A6500`) |

## `game/race_results.c`

| Port | Game | Note |
|---|---|---|
| `race_idle` | `sub_543810` | … file in the studio moves by the frame's time (`sub_543810` each frame; only speed 9, the export's, moves by a fixed 1/FramesPerSecond) |
| `race_ffb_watch` | `sub_4AA060` | … the game's effects read them on the vehicle watched (`sub_4AA060`) |
| `pen_lapped_within` | `sub_46A5C0` | … lap, comes within p seconds of the player's flag (`sub_46A5C0`, spec_penalites 6.3) |
| `pen_line` | `sub_46A5C0` | A race's counted crossing (`sub_46A5C0`, spec_penalites 6.1, 6.3) |
| `finish_quiet` | `sub_46A350` | … end of the time or of the lap allowance (`sub_46A350`, spec_seances 3.3) |
| `finish_lap` | `sub_46A5C0` | A counted crossing of the line (`sub_46A5C0`, spec_seances 3.3, 4.3; spec_penalites 6) |
|  | `sub_595580` | … tc its time (the step instant less the part of the tick before the line, `sub_595580`) |
|  | `sub_46C6F0` | … at 53 bits, the next lap's start tc's float (`sub_46C6F0`) |
|  | `sub_46EE20` | The career's gain of a timed lap (`sub_46EE20`, apps.c) |
|  | `sub_46A5C0` | The timed race's end against the crossing's float (`sub_46A5C0`) |
|  | `sub_46A350` | The car's flag (`sub_46A350`) |
|  | `sub_46A5C0` | Its finish time the crossing's float less the green's (`sub_46A5C0`) |
|  | `sub_46A5C0` | "<laps> Laps", the number then "Laps" through the dictionary ("%d %s", `sub_46A5C0` at `0046B3EF`; until 27 November 2026 the port wrote "Laps" in English) |
|  | `sub_4BCE50` | … monitor comes 5 s later from laps - 1 (`sub_4BCE50`) |
| `timing` | `sub_46C6F0`, `sub_595580` | The time of each (`sub_46C6F0` -> `sub_595580`) |
|  | `sub_560290` | … menu and the closed lane's test are the player's (`sub_560290` with the type 0) |
|  | `sub_560490` | … are for a car that is in the pits (`sub_560490` as a landmark) |
|  | `sub_56C000` | … in the game turns it off at the exit (`sub_56C000` is called only by the command, Autopit and the AI's hand-overs) |
|  | `sub_560490` | The AI driving the car out of the pits (`sub_560490`, type 1) |
|  | `sub_46A5C0` | A stop/go or a drive-through with one lap left (`sub_46A5C0`, spec_penalites 6.2) |
| `race_session_clock` | `sub_4C9790` | The monitor's session time (`sub_4C9790` as a landmark, spec_menus_seance_options 2.7) |
|  | `dbl_9D5C54` | "*" after it when the game's time scale is not 1: `dbl_9D5C54`, the factor Time Acceleration sets (spec_menus_seance_options 2.7, sp … |
|  | `sub_4C9790` | "Paused", "complete", "laps", "hours", "mins" through the dictionary (`sub_4C9790`) |
| `race_session_private` | `sub_4C94A0` | PRIVATE)" (`sub_4C94A0`) |
| `g_rank` | `sub_486E90` | The order (spec_classement 2, `sub_486E90` as a landmark) |
| `grid_cmp` | `sub_482B80` | … the grid (`sub_482B80`) |
| `race_cmp` | `sub_482BC0` | A race from the green (`sub_482BC0`) |
| `other_cmp` | `sub_482A10` | Other sessions (`sub_482A10`) |
| `race_x` | `sub_4B8A60` | … lap is not open yet counting as lap -1 (`sub_4B8A60`) |
| `race_lap_limit` | `dword_9D4B20` | The session's lap limit (`dword_9D4B20`) |
| `results_open` | `sub_4871F0` | The weekend's header (`sub_4871F0` as a landmark, spec 3.3) |
|  | `dword_755B88`, `sub_4871F0` | The game mode (Settings Type, `dword_755B88`; `sub_4871F0`) |
| `session_close` | `sub_463490` | The session ends (`sub_463490` as a landmark) |
|  | `sub_48C600` | <Points> and <ClassPoints> (`sub_48C600`) |
|  | `sub_474690` | The career's track records and TotalLaps (`sub_474690`) |
| `sim_lap_time` | `sub_46CA10` | A simulated lap's time (`sub_46CA10`, spec_seances 12) |
|  | `sub_428730` | … the base lap b (1.05 x the vehicle profile's lap, `sub_428730`) |
| `sim_retire` | `sub_470650` | The retirement of a simulated lap (`sub_470650`) |
|  | `sub_46C9E0` | … 01 / limit (the damage is always on, `sub_46C9E0`'s first argument) |
|  | `dword_9D4B20` | … limit the session's lap limit (`dword_9D4B20`, 2^31 - 1 without one) |
|  | `dword_B23C50` | … 1 without one), u the shared table's next value (particles_u, `dword_B23C50`) |
| `sim_reason` | `sub_471630` | The reason of a simulated retirement (`sub_471630`) |
| `race_finish_session` | `sub_4C1AE0`, `sub_4C0F30`, `sub_470760`, `sub_471630`, `sub_46CC50` | FINISH SESSION (`sub_4C1AE0`, `sub_4C0F30`, `sub_470760`, `sub_471630`, `sub_46CC50`; spec_seances 12, spec_championnat 13 No. 7) |
|  | `dword_752F88` | Failure Rate (`dword_752F88`) |
|  | `flt_9D4B24` | The session's start (`flt_9D4B24`) |
|  | `sub_471630` | … end - start, compared with the clock as such (`sub_471630`) |
|  | `sub_46CC50` | … ub_46CC50: a lap drawn is finished, then every car still racing is finished. |
| `race_next_session` | `sub_4D8AC0` | NEXT SESSION (`sub_4D8AC0`, spec_menus_seance_options 2.6) |
|  | `sub_4D8AC0` | … of the qualifying is simulated only with Run Qualify (`sub_4D8AC0`, spec_championnat 13 No. 5) |
|  | `sub_4C21D0`, `sub_529880`, `sub_4647E0` | … server's next session goes straight to the session's change (`sub_4C21D0` -> `sub_529880` -> `sub_4647E0`, spec_multijoueur 8.6) |
| `race_season_cars` | `sub_46A5C0` | … laps completed with the first place at the line (`sub_46A5C0`) |
| `race_leave_simulate` | `sub_46CC50` | … status 0 finished, the player's with its real laps (`sub_46CC50`) |
|  | `sub_4BDA30` | Leaving a race of the championship (`sub_4BDA30`) |
| `restart_race` | `sub_4C21D0` | Restart Race (`sub_4C21D0` with 7) |
| `race_restart_weekend` | `sub_4C2260` | Restart Weekend (`sub_4C2260` with 1) |
| `race_add_ai` | `sub_4D8E70` | Add AI (`sub_4D8E70`) |
|  | `sub_4D8BF0` | … `sub_4D8E70`) and Boot (`sub_4D8BF0`) |
| `race_can_add_ai` | `sub_4C2150`, `sub_4C2170` | The game's test (`sub_4C2150`, its bound from `sub_4C2170`; spec_nombre_adversaires 2.4) |
| `race_mid_session` | `byte_9D4B82` | The session's "half done" mark (`byte_9D4B82`, spec_championnat 13 No. 5) |

## `game/race_session.c`

| Port | Game | Note |
|---|---|---|
| `race_procedure_begin` | `sub_489470`, `sub_488900` | The reconnaissance laps (spec_formation 3.2; `sub_489470` and `sub_488900`, phases 0 and 1) |
|  | `sub_464AE0` | No car is placed at the opening (the phase change places none in phase 1, `sub_464AE0`) |
|  | `sub_427E40` | … the AI keeps its garage (its mode 0 holds it, `sub_427E40` sets no other in phase 1 save for a car reset then, a car the AI is given) |
|  | `sub_464AE0`, `sub_47FA60`, `sub_4304B0` | … with its type kept and its AI's state 0 (`sub_464AE0`, `sub_47FA60`, `sub_4304B0`) |
|  | `sub_47FA60`, `sub_55E1A0` | Placed on its slot (`sub_47FA60` -> `sub_55E1A0`) |
| `to_start` | `sub_482E80` | … without one, garage 0 of pit 0 (`sub_482E80` as a landmark, the index -1 bounded to 0) |
|  | `sub_47FA60`, `sub_55E180` | … 4, marked in the lane, the lane worker hidden (`sub_47FA60`, `sub_55E180`) |
|  | `sub_562B80` | … the crew left as it was (only a change to the state 0 hides it, `sub_562B80`) |
|  | `sub_59C540` | The placement forgets the vehicle's waypoint (`sub_59C540`) |
|  | `sub_480D90`, `sub_590210`, `sub_5900A0`, `sub_5A71A0` | The car reloaded (`sub_480D90` -> `sub_590210` -> `sub_5900A0`: every part's record back on the car, the wings, the wheels and the DEBRIS; `sub_5A71A0`: its physics read again from its files) |
|  | `sub_58FAF0` | … the reset's message at the return to the monitor (body_reset; a new session emptied the lists before, `sub_58FAF0`) |
|  | `sub_480D90`, `sub_581D10` | The car reloaded (`sub_480D90`, `sub_581D10`) |
|  | `sub_5A6500`, `byte_AB8ADC` | … its horn's flag is cleared at the monitor (`sub_5A6500`, type 0, `byte_AB8ADC` set) |
| `start_session` | `sub_461680`, `sub_481640` | … session's start shows every car with its own graphics (`sub_461680` -> `sub_481640`) |
|  | `sub_44AD50` | Replay command's, the tape delay), as getting in does (`sub_44AD50`: the camera of its start back, no bars) |
|  | `sub_4711E0`, `byte_73476D` | … none without the player's car (the kiosk; `sub_4711E0` tests `byte_73476D`) |
|  | `sub_489470` | The steward's restart (`sub_489470`) |
|  | `sub_41E420` | The grid of the session (`sub_41E420` as a landmark) |
|  | `sub_590210`, `sub_58FAF0` | And every car's body back at rest (`sub_590210` with its first argument 1: `sub_58FAF0`) |
|  | `sub_4647E0` | The server's race in multiplayer (`sub_4647E0`, the grid's places set: "Multiplayer mode: setting vehicle places for RACE") |
|  | `sub_489470`, `sub_486800` | … two files of a formation or a rolling start (`sub_489470` -> `sub_486800`) |
|  | `sub_489470` | The race's script, its walkthrough's hostesses (`sub_489470` state 7; spec_mods_seuls 5, 8) |
|  | `sub_489470` | … l player's car (the kiosk's): nobody gets in, the start procedure goes on from state 7 of `sub_489470` at once (its phase: reconnaissance, walkthrough or the start, chosen … |
| `crew_liveries` | `sub_47FF90`, `sub_5626D0`, `sub_590CB0`, `sub_589120`, `sub_58B0A0` | … for the car and gives the car's livery files (`sub_47FF90`: `sub_5626D0`, then `sub_590CB0`: `sub_589120`, `sub_58B0A0`) |
| `race_load` | `sub_480B90`, `sub_47FF90`, `sub_5626D0` | … is made with its vehicle at the track's load (`sub_480B90` -> `sub_47FF90` -> `sub_5626D0`) |
|  | `sub_4900B0` | … 8 (loadbar.h, `sub_4900B0`) |
|  | `sub_4612F0` | The game's loading screen for the cars (`sub_4612F0`) |
|  | `sub_590CB0`, `sub_5A1630` | … pieces of its race model that can come off (`sub_590CB0`, `sub_5A1630`) |
|  | `sub_4647E0` | A championship's weekend starts at the season's session (LOAD CIRCUIT: `sub_4647E0`(1), then RaceSession) |
| `race_unload` | `sub_48D5C0` | Leaving the track (Steward::Post, `sub_48D5C0` as a landmark) |
|  | `sub_4BC7C0` | … the session left for the menus (the effects made again at zero, `sub_4BC7C0`) |
| `place_on_grid` | `sub_464AE0` | … its grid slots, the player's car too while driven (the game's phase change places every car not lined up, `sub_464AE0`) |
|  | `sub_464AE0` | … or the formation, "Begin Formation Lap" with Recon Timer (`sub_464AE0`, phase 3) |
| `procedure_go` | `sub_464AE0` | … phase 4), the hostesses taken away (`sub_464AE0`, phase above 2) |
|  | `sub_464AE0` | The change of phase (`sub_464AE0`) |
| `body_reset` | `sub_480D90`, `sub_590210`, `sub_4BC7C0`, `sub_4BC3B0` | The player's car reset with the first argument 0 (`sub_480D90` -> `sub_590210`; the return to the monitor, `sub_4BC7C0`, and the getting in, `sub_4BC3B0`) |
|  | `sub_463F90`, `sub_492E30`, `sub_491C60`, `sub_58FEB0` | … at once by the frame's pass over the messages (`sub_463F90` -> `sub_492E30` -> `sub_491C60` -> `sub_58FEB0`) |
|  | `sub_58D010` | … the body's full repair (`sub_58D010`, type 2: every vertex at its rest place) |
| `race_start_drive` | `sub_4BC3B0`, `sub_44AD50` | Getting in (`sub_4BC3B0` -> `sub_44AD50`) |
|  | `sub_437960` | … the camera of its start back, no bars (`sub_437960` with 0) |
|  | `sub_4BC3B0`, `sub_480D90` | Getting in prepares the car again (`sub_4BC3B0` -> `sub_480D90` with 0) |
|  | `sub_4BC3B0` | Getting in (`sub_4BC3B0`) |
|  | `sub_480D90`, `sub_59F670`, `sub_427C00` | … drives the car from the moment it is prepared (`sub_480D90`; only its type changes, `sub_59F670`: no message, no reset of the force feedback, no reset of its AI: the placement's state 0 becomes the race's 6 where the car stands, `sub_427C00`) |
|  | `sub_480D90` | The starting driver at the wheel (`sub_480D90`; a number past the car's drivers keeps the first, port's reading) |
|  | `sub_4BC3B0`, `sub_595480` | Getting in (`sub_4BC3B0` -> `sub_595480` with 0) |
|  | `sub_4BC3B0` | Then, outside a race's phases 2 to 4 (`sub_4BC3B0`, with the starter above) |
|  | `sub_489470`, `sub_464AE0` | … the grid from the race's loading in the game (`sub_489470`, `sub_464AE0`'s placings) |
| `race_stop_drive` | `sub_4BC7C0` | Back to the monitor (`sub_4BC7C0` as a landmark, spec_menus_seance_options 2.9) |
|  | `dword_7531F4` | … results, replay) and the race starts again (the game's further condition, `dword_7531F4`, is not identified: not tested) |
|  | `sub_4BC7C0` | With reconnaissance laps the race is not started again (`sub_4BC7C0` reads Reconnaissance) |
|  | `sub_4BC7C0`, `sub_481640` | … at the monitor the delayed vehicles' graphics are loaded (`sub_4BC7C0` -> `sub_481640`) |
|  | `sub_4BC7C0`, `sub_480D90` | The car reloaded in its garage (`sub_4BC7C0` -> `sub_480D90` with 0, to_start) |
|  | `sub_4BC7C0` | … ub_4BC7C0 -> `sub_54A620`: every voice and stream stopped (a skid, a scrape, the … |
|  | `sub_54A620` | … ub_4BC7C0 -> `sub_54A620`: every voice and stream stopped (a skid, a scrape, the spotter's phra … |
| `session_clock` | `sub_488900` | … s + their length, without a message either time (`sub_488900`, spec_seances 3.2) |
|  | `sub_4BD950` | The winner's flag starts the classification (the first flag of a race, `sub_4BD950`) |
| `pit_exit_open` | `sub_487B50` | The pit exit's light (`sub_487B50`, spec_drapeaux_joueur 3.13) |
|  | `sub_488900` | … from their start until Recon Pit Open seconds later (`sub_488900`, phase 1) |
| `time_remaining` | `sub_488900` | … ub_488900 |
| `push_race_control` | `sub_4314E0` | … and fuel for the AI cars of its pit (`sub_4314E0` walks every car, the player's included) |

## `game/race_sound.c`

| Port | Game | Note |
|---|---|---|
| `objects_step` | `sub_4625A0` | The objects' 40 Hz pass runs with the cars' (spec_contact 17.1, `sub_4625A0`) |
| `hit_sound_j` | `sub_5A7BD0`, `sub_491C60` | The results' Incident stream (spec_penalites 11; `sub_5A7BD0`, `sub_491C60`) |
|  | `sub_5AFB20` | … what the same sound already asked in this frame (`sub_5AFB20`; the sound's sample by its level, round(3 v), the game's extra draw of a level not counted) |
|  | `sub_5A7BD0` | A record's impulse as the hit sounds weigh it (`sub_5A7BD0`) |
| `rp_objects_step` | `sub_5A7BD0` | The replayed cars run no collision pass (the game's pass is a local car's, `sub_5A7BD0`) |
| `sound_wheel_points` | `sub_59FCA0` | Where a car's tyre sounds come from (spec_son 3.2, `sub_59FCA0`) |
| `spot_frame` | `sub_54F1E0` | The spotter's frame (spec_son 10.7, `sub_54F1E0`) |
| `tyre_sound_at` | `sub_59F260` | A replayed or remote car's tyres (spec_son 3.5, `sub_59F260`, the game's control types 2 and 3) |
| `car_sound` | `sub_5B2180` | … silent (`sub_5B2180`: the engine only for a car on the track) |
|  | `sub_5B1EB0` | The gearbox's whine (spec_son 4.4, `sub_5B1EB0`) |
|  | `sub_5A0430` | The starter's sound reads the full model's starter (`sub_5A0430`, type 0: the timers of the player's physics) |
|  | `sub_581D10` | … the game resets the model at the monitor (`sub_581D10`) |
|  | `sub_5A0430` | … its sound reads the AI object's own timer (`sub_5A0430`, type 1) |
|  | `sub_47F710` | … by the AI the car is an AI vehicle (`sub_47F710`) |
|  | `sub_5A6500` | Both are the full model's while it drives (`sub_5A6500`, type 0) |
|  | `byte_AB8ADC` | … the horn's flag only outside the monitor (`byte_AB8ADC` clear) |
|  | `sub_581D10` | … 0) and for the car reloaded at the monitor (`sub_581D10`) |

## `game/race_start.c`

| Port | Game | Note |
|---|---|---|
| `scoring` | `sub_489470` | Session lengths (`sub_489470`, spec_seances 3.1) |
|  | `sub_484650` | Rules of the series (`sub_484650`, spec_seances 2) |
|  | `sub_5BE880` | … scoring3 leaves DefaultScoring out (`sub_5BE880`: NumStartingLights, PitOrderByQualifying) |
| `stall_pit` | `sub_482E30` | The player's stall (`sub_482E30` as a landmark) |
|  | `sub_41B840` | … the stall of its pit, pit 0's without one (the game's table bounds the index -1 to 0, `sub_41B840`) |
| `g_green` | `sub_466F10` | The game's penalty types (`sub_466F10` as a landmark) |
| `g_nc` | `sub_48B200` | … steward decides the session, as offline), 2 a client (the steps the game runs only where the session is decided, `sub_48B200`, are the server's: its race control, g_nc, is applied at each step, net_follow) |
| `g_space` | `sub_48B200`, `sub_488900`, `sub_4863B0` | The formation's skip (spec_formation 3.8; `sub_48B200`, `sub_488900`, `sub_4863B0`) |
|  | `sub_489470`, `sub_488900` | The reconnaissance laps (spec_formation 3.2; `sub_489470`, `sub_488900` phases 0 and 1) |
| `g_pit_can_stop` | `sub_560290`, `sub_560490` | The pit lane (`sub_560290`, `sub_560490`) |
| `g_pit_kept` | `sub_563220` | … its end is the pit object's (`sub_563220`, pit_ai_object: service_done without the full model) |
| `g_pl_approach` | `sub_4292C0`, `sub_4304B0`, `sub_429D50` | The car's AI approach flag (the AI object's 0x57A0, whoever drives: set by the lane's entry line outside the formation's phase, `sub_4292C0` event 4; cleared by its exit line, event 5, the placements, `sub_4304B0`, and the AI's own stop at the stall, `sub_429D50`) |
| `g_pit_arrived` | `sub_563750` | … passed, the service waits for the car to stand (`sub_563750` state 3) |
| `g_garage4` | `sub_47FA60` | … state 4 of a car placed in its garage (`sub_47FA60`) |
|  | `sub_560490` | … `sub_47FA60`), until it leaves the lane (`sub_560490`) |
| `g_pit_mark` | `sub_560290` | … set by the lane's entry (`sub_560290`) |
|  | `sub_55E180` | … `sub_560290`) and by the placement in the garage (`sub_55E180`) |
|  | `sub_560490` | … `sub_55E180`), cleared by the lane's exit (`sub_560490`) |
|  | `sub_55E1A0` | … `sub_560490`) and the placement on the grid (`sub_55E1A0`) |
|  | `sub_563750` | Apart from the vehicle's own "in the pits" (g_in_pits): the lane's test of `sub_563750` clears the mark alone. |
|  | `sub_593F50` | … g_pit_wp, g_pit_wp_at: the vehicle's waypoint as `sub_593F50` keeps it (searched again once the car's place has moved 0.25 m, or wi … |
|  | `sub_59C540` | … the vehicle's waypoint as `sub_593F50` keeps it (searched again once the car's place has moved 0.25 m, or without one; a placement, `sub_59C540`, forgets it) |
| `g_crew` | `sub_562B80`, `sub_562CA0` | … the player's car as the stop's state moves it (`sub_562B80`, `sub_562CA0`; spec_stands 8.3, 11.1) |
|  | `sub_595520`, `sub_55C170` | … the car's point R and on the car's turn (`sub_595520`, `sub_55C170`) |
|  | `sub_562E30`, `sub_562B80` | … the change to the state 1 or 2 (`sub_562E30` -> `sub_562B80`) |
| `crew_show` | `sub_562E30`, `sub_562B80` | … game's crew and poses it again on the stall (`sub_562E30` -> `sub_562B80`) |
| `crew_placed` | `sub_562E30` | … placement writes the stop's state directly, without `sub_562E30` (`sub_47FA60`: `sub_55E180` the state 4 in its garage, `sub_55E1A0` the sta … |
|  | `sub_47FA60`, `sub_55E180`, `sub_55E1A0` | A placement writes the stop's state directly, without `sub_562E30` (`sub_47FA60`: `sub_55E180` the state 4 in its garage, `sub_55E1A0` the state 0 on the grid) |
|  | `sub_4304B0` | (a placement clears the car's AI approach flag, `sub_4304B0`) |
| `crew_session_start` | `sub_463DD0`, `sub_461680`, `sub_480D90`, `sub_47FA60`, `sub_481640` | The start of a session, a restarted race's included (Game::Restart, `sub_463DD0` -> DynMan::Restart, `sub_461680`: each car placed in its garage by `sub_480D90` -> `sub_47FA60`, its stop's state written 4 directly; the pit object is not made again in a single-player session, `sub_481640` skipped) |
| `start_loc` | `sub_489470` | The start location of a race (`sub_489470` as a landmark, spec_nombre_adversaires 6.5) |
| `phase_engines` | `sub_464AE0`, `sub_47FA60` | The placings of a race's phases 3 and 4 (`sub_464AE0` -> `sub_47FA60`, spec_controle_ia 13.4) |
|  | `sub_595480`, `sub_56BDD0` | … once, the engine under its idle at its idle (`sub_595480` with 1 for the AI's type: ai_engines_start; the player's own car, `sub_56BDD0` with 1: its ignition on, phys_engine_start) |
| `start_lights` | `sub_464AE0` | … the change of phase lowers the steward's +229 (`sub_464AE0`) |
|  | `sub_4844A0` | The launch (`sub_4844A0`, in the frame at 24 bits) |
|  | `sub_484560` | … the server's launch (its class 3 subtype 10, applied by `sub_484560` on every machine) |
| `g_finish_status` | `sub_467600`, `sub_467980` | A list of six entries at most, oldest first (`sub_467600`, `sub_467980` as landmarks) |
| `pen_receive` | `sub_467600` | A penalty received (`sub_467600`) |
| `give_penalty` | `sub_4673F0` | A penalty given (`sub_4673F0`) |
|  | `sub_4673F0` | The prefix and the reason through the dictionary (`sub_4673F0`; spec_langue 2.3) |
| `pen_serve` | `sub_467980` | The first penalty of a type served (`sub_467980`) |
| `pen_first_secs` | `sub_4678E0` | The seconds of the first penalty of a type (`sub_4678E0`) |
| `warn` | `sub_467320` | … <why>" (`sub_467320`) |
|  | `sub_467320` | … ub_467320 |
| `car_done` | `sub_4BD950`, `sub_539AF0` | ArcadeSupport 1 (`sub_4BD950` -> `sub_539AF0`(0), spec_petits_systemes 1) |
|  | `sub_4BD950` | No AI Control 0 (PLR, spec_controle_ia 2.6, 10.5; `sub_4BD950`) |
|  | `sub_59F670` | The game changes only the car's type there (`sub_59F670`, no reset of its AI) |
| `g_cls_on` | `sub_4BD950`, `sub_51A7F0`, `sub_51E0E0`, `sub_51BF50`, `sub_51B600`, `sub_51A9C0` | The classification after the winner's flag (the HUD's module 18, posted when a car takes the flag in first place, `sub_4BD950`; `sub_51A7F0`, `sub_51E0E0`, `sub_51BF50`, `sub_51B600`, `sub_51A9C0`; spec_controle_ia 2.6) |
| `classif_step` | `sub_51BF50` | The winner's banner follows (module 16, `sub_51BF50`) |
| `g_ov_cur` | `sub_519450`, `sub_519BD0`, `sub_51AA50`, `sub_517400`, `sub_517350` | ---------- The broadcast overlays (Broadcast Overlay; `sub_519450`, `sub_519BD0`, `sub_51AA50`, `sub_517400`, `sub_517350`) |
|  | `sub_4BB640` | … its laps n with n mod 5 = 1 (`sub_4BB640`) |
|  | `sub_4BD950` | … mod 5 = 2, and at the winner's flag (`sub_4BD950`) |
|  | `sub_51BF50` | … classification that hands the player's car to the AI (`sub_51BF50`) |
|  | `sub_55B030`, `sub_55BAF0` | … 1, 2) are posted by the cinematic scripts only (`sub_55B030`, `sub_55BAF0`: no installed content has them, INVENTAIRE 16) |
|  | `sub_517590`, `sub_5E4330` | … this version its texts are placed off the screen (`sub_517590` takes the 1024 x 768 positions for fractions of the target, `sub_5E4330`) |
|  | `sub_517930` | … the target, `sub_5E4330`) and its background has no height (`sub_517930`, background 1) |
| `ov_exists` | `sub_517400` | The modules the game makes for a mode (`sub_517400`) |
| `ov_post_ex` | `sub_519450` | … the cinematic scripts' posting, started in the same frame (`sub_519450`'s third argument) |
| `ov_clear` | `sub_519450` | … ub_519450(-1): the channel emptied at once (no wait set). |
| `ov_next` | `sub_516D70` | … ub_516D70: the module on show moves to its next element: module 1 starts its 4 … |
| `g_mon_lb` | `sub_5BCD10` | … at its first frame (`sub_5BCD10`) |
|  | `sub_516D30` | … `sub_5BCD10`) the channel's module 1 asked for (`sub_516D30`(1): posted by the channel's frame) |
|  | `sub_4338B0` | … bars of the camera manager closing over 3 s (`sub_4338B0`(3)) |
|  | `sub_437960` | … 1 s (`sub_437960`) |
| `race_kiosk_field_done` | `sub_4BCF20`, `sub_4BCE50`, `sub_5BCF50` | The automatic return of No AI Control 0 (`sub_4BCF20` -> `sub_4BCE50` -> `sub_5BCF50`) |
|  | `sub_4612F0` | Init (`sub_4612F0`) |
|  | `sub_45F6C0` | … control type 0 and, finding none, to slot 0 (`sub_45F6C0`(0)) |
|  | `dword_AB9928` | With the TV channel empty (`dword_AB9928` == -1) |
|  | `sub_4BCF20`, `sub_4BCE50` | No AI Control 0 with the kiosk's session (`sub_4BCF20` -> `sub_4BCE50`) |
| `GapRec` | `sub_4B8A60`, `sub_595B50` | ---------- The HUD's gaps between two cars (`sub_4B8A60`, `sub_595B50`; spec_classement 6) |
| `gap_ref` | `sub_595B50` | The reference time at a car's place (`sub_595B50`) |
| `race_hud_gap` | `sub_4B8A60` | … ahead) to car b (`sub_4B8A60`) |
|  | `sub_4B8A60` | … ahead) to car b (`sub_4B8A60`; ai -1 the player) |
| `ov_laps` | `sub_4BB640` | The laps the cars complete (`sub_4BB640` at each one) |
| `ov_step` | `sub_51BD30` | While the watched car is the winner (`sub_51BD30`: finished, first) |
| `disqualify` | `sub_467D60` | … -D credits)" (`sub_467D60`) |
|  | `sub_46EE70` | The career is debited at once (`sub_46EE70`) |
|  | `sub_5BD6C0` | … is what it took, written by the game's separators (`sub_5BD6C0`) |
|  | `sub_467D60` | ", the reason and "credits" through the dictionary (`sub_467D60`) |
| `fine` | `sub_467030` | … <why>" (`sub_467030`, "%s %s %s %s": "Fined", D, "Credits:", the reason) |
|  | `sub_46EE70` | … the career debited at once (`sub_46EE70`) |
|  | `sub_467030` | " and the reason through the dictionary (`sub_467030`) |
| `player_removal` | `sub_4625A0` | … 53 bits, as the game's world pass runs them (`sub_4625A0`'s tree; spec_multicorps 23) |
|  | `sub_5A0DA0` | … the player's car's removal (`sub_5A0DA0`) |
|  | `sub_5A0DA0` | Vehicle Removal (PLR "Vehicle Removal", 30 s; `sub_5A0DA0` as a landmark; spec_replacements 3) |
|  | `dword_AB8AE0` | … not, the game sets the player's interface state 2 (`dword_AB8AE0`, "leave the track", spec_replacements 8.2) |
|  | `dword_AB8AE0` | … or not, the player's interface state goes to 2 (`dword_AB8AE0`, "leave the track", spec_replacements 8.2) |
| `go_green` | `sub_488900` | … start's green judges the player in its file first (`sub_488900`, phase 3: m = 1) |
|  | `sub_488900` | … the skip's prompt taken off (`sub_488900`, phase 3) |
|  | `sub_488900`, `sub_4843A0`, `sub_488180` | The spotter's GreenFlag with "Green Flag!" at the rolling start's green only (`sub_488900` phase 3), never at a standing start's lights out (`sub_4843A0`); the restart's is `sub_488180` state 6 (spec_son 20.2) |
|  | `sub_469F00` | False start, judged at the green on standing starts (spec_penalites 4, `sub_469F00`) |
| `lined_up` | `sub_469F00` | The grid's alignment in the formation (`sub_469F00` with the message) |
| `form_lights` | `sub_4844A0`, `sub_464AE0` | The lights launch after a formation (`sub_4844A0`, then the phase 4's placing, `sub_464AE0`) |
| `skip_step` | `sub_48B200`, `sub_488900` | The formation's skip (spec_formation 3.8; `sub_48B200` and `sub_488900`, phase 3) |
| `g_recon_text` | `sub_483140` | … ss" of the reconnaissance timer (`sub_483140`) |
| `recon_step` | `sub_4888D0` | … before the end, without the walkthrough, the hostesses go (`sub_4888D0`, spec_mods_seuls 8) |
| `g_cin_gdb` | `sub_489470`, `sub_488900`, `sub_48B200`, `sub_484870` | … the pre-race presentation (spec_mods_seuls 5 to 8; `sub_489470` state 7, `sub_488900`, `sub_48B200`, `sub_484870`) |
|  | `sub_484870` | … on the track's cameras, the starting view given back (`sub_484870`, once: the steward's +229, g_walk_cam) |
|  | `sub_464AE0`, `byte_9D4B55` | Every change of phase lowers that byte again (`sub_464AE0` writes `byte_9D4B55`, the steward's +229) |
|  | `sub_484870` | … teward's +229) and the frames of the formation (phase 3) and of the lights (phase 4) call `sub_484870` (`sub_488900` cases 3 and 4): at their first frame the starting view co … |
|  | `sub_488900` | … phase 4) call `sub_484870` (`sub_488900` cases 3 and 4) |
| `cin_cam_select` | `sub_439CC0` | … ub_439CC0: a vehicle camera takes the view; … |
| `girls_remove` | `sub_4888D0` | The hostesses taken away (`sub_4888D0`) |
| `girls_place` | `sub_485650` | … ub_485650 (spec_mods_seuls 8): for each car of the field, the game's order, a m … |
| `phase2_session` | `sub_489470` | … ub_489470 state 7: the script stopped, the .cin read, PreRacePresentation chose … |
| `phase2_view` | `sub_484870` | … ub_484870 (the steward's +229 down): the script stopped; … |
|  | `sub_43B6A0` | … the starting view (`sub_43B6A0`) |
| `phase2_step` | `sub_488900`, `sub_48B200` | A frame of phase 2 (`sub_488900` case 2, then `sub_48B200` case 2) |
| `start_update` | `sub_488900` | The formation's and the lights' frames (`sub_488900` cases 3 and 4) |
|  | `sub_484870` | … he formation's and the lights' frames (`sub_488900` cases 3 and 4): `sub_484870`, the starting view given back once after each change of phase, the pl … |
|  | `sub_48B200` | The skip is the deciding machine's (`sub_48B200`) |
| `race_tv_band` | `sub_517930` | … black over the lower two thirds of the picture (`sub_517930`, spec_mods_seuls 7) |

## `game/race_stewards.c`

| Port | Game | Note |
|---|---|---|
| `steward_reset` | `sub_489470` | The steward's start of a session (`sub_489470`) |
|  | `sub_46A390` | The score record's reset (`sub_46A390`) |
|  | `sub_46A390` | The caution rules' fields (`sub_46A390`) |
| `queue_enter` | `sub_468350` | The player takes status 10 (`sub_468350`) |
| `caution_start` | `sub_488180` | The caution's messages (`sub_488180`, spec_drapeaux_joueur 3.11) |
| `lucky_dog` | `sub_486C10` | The game's line for any car (`sub_486C10`) |
| `caution_laps` | `sub_46A5C0` | … at a crossing of the leader in the queue (`sub_46A5C0`, spec_seances 4.4) |
| `sc_ready` | `sub_482FD0` | The pits' reference of the cycle (`sub_482FD0` as a landmark) |
| `caution_cycle` | `sub_48A3B0` | The caution cycle (`sub_48A3B0` as a landmark, spec_safetycar 3.5.4) |
|  | `sub_48A810` | … caution thrown by the multiplayer's administrator with its laps (/throwyellow n, `sub_48A810`) |
|  | `sub_488180` | … in its queue while the state is still 5 (`sub_488180`, m = 1) |
|  | `sub_488180` | The green (`sub_488180`, state 0) |
| `race_headlights_shown` | `sub_5A6500` | … spec_phares 2, 4) ---- The Headlights command (`sub_5A6500`) |
|  | `sub_46B7D0` | The steward's night check (`sub_46B7D0`) |
| `player_at_place` | `sub_4625A0` | … 53 bits, as the game's world pass runs them (`sub_4625A0`'s tree; spec_multicorps 23) |
|  | `sub_46B7D0` | … the steward's tick of 40 Hz (`sub_46B7D0`: the lane's speeding, the cuts, the queues and the yellows) |
|  | `sub_595840` | Within 2 m of its place (`sub_595840`, the car's AIW point, phys_aiw_q, against the place's) |
| `dark_tick` | `sub_46B7D0` | Each part through the dictionary, the key's name too (`sub_46B7D0`) |
| `game_phase` | `sub_46B7D0` | ---------- The player's steward at 40 Hz (`sub_46B7D0` as a landmark, spec_penalites 3) |
| `rules_on` | `sub_469EA0` | The rules' common test (`sub_469EA0`) |
| `speeding_judge` | `sub_46A250` | … car leaves the speed zone, and at its flag (`sub_46A250`, spec_penalites 5.3) |
| `heading_cos` | `sub_5957D0` | … heading, velocity) (`sub_5957D0`) |
| `q_warn` | `sub_468690` | ---------- The player's caution rules (`sub_468690` as a landmark, spec_drapeaux_joueur 2, 3) |
| `stay_behind` | `sub_467F50` | "Stay Behind" (`sub_467F50`) |
|  | `sub_467F50` | … looked up whole once more before it is posted (`sub_467F50`, `004681E5`) |
|  | `sub_467F50` | Each part through the dictionary (`sub_467F50`) |
|  | `004681E5` | the text composed looked up whole once more before it is posted |
| `q_remind` | `sub_4683F0` | The reminder (`sub_4683F0`) |
| `q_lapped` | `sub_468430` | "Lapped Field Under Yellow" (`sub_468430`) |
|  | `sub_468430` | The whole text through the dictionary (`sub_468430`) |
| `q_passed` | `sub_4684C0` | A passing penalty under the 100 s rule (`sub_4684C0`) |
| `q_to_tail` | `sub_484F80` | … to the tail of its file, keeping status 10 (`sub_484F80`) |
| `queue_judge` | `sub_468690` | The warning and "Laps" through the dictionary (`sub_468690`) |
| `stew_tick` | `sub_46B7D0` | … the object's position), which the game's judge reads (`sub_46B7D0`) |
| `closed_pit_served` | `sub_563220` | The end of a stop (`sub_563220`, spec_penalites 5.4) |
| `steward_update` | `sub_468350` | Status 10 (`sub_468350`) |
|  | `sub_484B70` | … penalty is served by the place in the queue (`sub_484B70`) |
|  | `sub_48A870`, `sub_48B200` | … the incidents and the caution's cycle are the server's (`sub_48A870` runs in `sub_48B200`, only where the session is decided) |
|  | `sub_46B7D0` | … only while the player drives (`sub_46B7D0`, spec_controle_ia 4.9) |
|  | `sub_486690`, `sub_482490` | … the files' upkeep announces a new car to follow (`sub_486690` -> `sub_482490`) |
|  | `sub_48B200` | … no upkeep in the formation (`sub_48B200`, spec_petits_systemes 1) |
|  | `sub_487D30` | The ovals' caution lamps (`sub_487D30`, spec_circuits 11.2) |

## `game/race_weather.c`

| Port | Game | Note |
|---|---|---|
| `session_start_time` | `sub_489470`, `sub_483AC0` | The session's start time (`sub_489470`, `sub_483AC0`; spec_seances 7.3) |
| `weather_session_restart` | `flt_9D4B38` | … blocks of a name reads the session's time scale (`flt_9D4B38`: the race's or the test day's RaceTimeScale whatever TimeScaledWeather says, 1 otherwise) |
|  | `sub_5C6860` | … weather's restart raises its flag of the clouds' maps (`sub_5C6860`) |
| `snd_tyre_take` | `sub_59FCA0` | The point the tyre sounds come from (`sub_59FCA0` reads it beside g and Fmax) |
|  | `sub_593310` | … in the car's axes, copied at the same tick (`sub_593310` writes its height there each tick) |
| `formation_vf` | `flt_9D4B70`, `sub_489470` | … 80), m/s as the game keeps it (`flt_9D4B70`, set by `sub_489470` beside Vp: the km/h x 0.2777777777777778 in double, stored as a float, game_kph_ms; 22.222221 at 80 km/h) |

## `game/rainfx.c`, `game/rainfx.h`

| Port | Game | Note |
|---|---|---|
| `RAIN_WIPERS` | `sub_58D890` | … 255 turns a car's WIPERLEFT and WIPERFIGHT instances (`sub_58D890`, every frame, every car: from their first angle to their second at their second rate and back, whatever the weather; WIPERREAR stays; spin.c spin_wipers_step) |

## `game/rearview.c`, `game/rearview.h`

| Port | Game | Note |
|---|---|---|
| `rv_virtual_quads` | `flt_734274`, `flt_734294` | Fractions of the zone (`flt_734274` ... `flt_734294`) |
| `RvMirror` | `sub_58E8D0` | The mirror at the car's load (`sub_58E8D0`) |
| `rv_moving` | `sub_58E350` | Moving Rearview (`sub_58E350`) |
| `RvQuad` | `sub_438100`, `sub_4380A0` | The virtual mirrors (`sub_438100`, `sub_4380A0`) |
| `RvVibration` | `sub_49FC90`, `sub_58E190` | The cockpit's vibration (`sub_49FC90`, `sub_58E190`) |
| `RvWiper` | `sub_58D890` | A wiper (`sub_58D890`) |

## `game/replay.c`, `game/replay.h`, `game/replay_internal.h`

| Port | Game | Note |
|---|---|---|
| `replay.c` | `sub_4524D0` | Landmarks of the exe: `sub_4524D0` (session start), `sub_4527B0` (each frame), `sub_451F50` / `sub_480530` (ca … |
|  | `sub_4527B0` | Landmarks of the exe: `sub_4524D0` (session start), `sub_4527B0` (each frame), `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / sub … |
|  | `sub_451F50` | Landmarks of the exe: `sub_4524D0` (session start), `sub_4527B0` (each frame), `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), sub_4 … |
|  | `sub_480530` | Landmarks of the exe: `sub_4524D0` (session start), `sub_4527B0` (each frame), `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / sub_4 … |
|  | `sub_44EFD0` | … b_4524D0 (session start), `sub_4527B0` (each frame), `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / sub_4 … |
|  | `sub_44D870` | … sion start), `sub_4527B0` (each frame), `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer … |
|  | `sub_450110` | (each frame), `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer and frames), `sub_44C02` … |
|  | `sub_451330` | … , `sub_451F50` / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer and frames), `sub_44C020` (header), s … |
|  | `sub_4505D0` | … / `sub_480530` (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer and frames), `sub_44C020` (header), `sub_452860` (se … |
|  | `sub_44EDB0` | (car samples), `sub_44EFD0` / `sub_44D870` (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer and frames), `sub_44C020` (header), `sub_452860` (session end), s … |
|  | `sub_44C020` | … 44D870 (thinning), `sub_450110` / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer and frames), `sub_44C020` (header), `sub_452860` (session end), `sub_44DBA0` (hotlap), `sub_4501D0` ( … |
|  | `sub_452860` | … b_450110 / `sub_451330` / `sub_4505D0` / `sub_44EDB0` (buffer and frames), `sub_44C020` (header), `sub_452860` (session end), `sub_44DBA0` (hotlap), `sub_4501D0` (reading), `sub_44AB70` … |
|  | `sub_44DBA0` | … b_4505D0 / `sub_44EDB0` (buffer and frames), `sub_44C020` (header), `sub_452860` (session end), `sub_44DBA0` (hotlap), `sub_4501D0` (reading), `sub_44AB70` / `sub_44ACA0` (instant repl … |
|  | `sub_4501D0` | (buffer and frames), `sub_44C020` (header), `sub_452860` (session end), `sub_44DBA0` (hotlap), `sub_4501D0` (reading), `sub_44AB70` / `sub_44ACA0` (instant replay), `sub_44B060` (spee … |
|  | `sub_44AB70` | … `sub_44C020` (header), `sub_452860` (session end), `sub_44DBA0` (hotlap), `sub_4501D0` (reading), `sub_44AB70` / `sub_44ACA0` (instant replay), `sub_44B060` (speeds), `sub_450CC0` / sub_ … |
|  | `sub_44ACA0` | … eader), `sub_452860` (session end), `sub_44DBA0` (hotlap), `sub_4501D0` (reading), `sub_44AB70` / `sub_44ACA0` (instant replay), `sub_44B060` (speeds), `sub_450CC0` / `sub_450710` (playb … |
|  | `sub_44B060` | … nd), `sub_44DBA0` (hotlap), `sub_4501D0` (reading), `sub_44AB70` / `sub_44ACA0` (instant replay), `sub_44B060` (speeds), `sub_450CC0` / `sub_450710` (playback). |
|  | `sub_450CC0` | … ap), `sub_4501D0` (reading), `sub_44AB70` / `sub_44ACA0` (instant replay), `sub_44B060` (speeds), `sub_450CC0` / `sub_450710` (playback). |
|  | `sub_450710` | D0 (reading), `sub_44AB70` / `sub_44ACA0` (instant replay), `sub_44B060` (speeds), `sub_450CC0` / `sub_450710` (playback). |
| `pack_sample` | `sub_480F30` | … index of the car's current driver among its drivers (`sub_480F30` -> vehicle +23564: whose name the replay texts show) |
| `interp_sample` | `sub_5C0520`, `sub_5BFEC0` | A car's state between two of its samples (spec_replay 6.5: `sub_5C0520` sends the car states to `sub_5BFEC0`; its other branch, with the angular velocities, is the free objects') |
| `join_share` | `sub_5BFEC0` | The share of the way, the 5 s and the cut at 25 m/s over the car's speed |
| `join_place` | `sub_5BF260` | The cubic in time through both places with both velocities |
| `join_axes` | `sub_60C170`, `sub_60C9F0`, `sub_60C150` | The shortest turn between the two orientations (`sub_60C170` the quaternion of three angles, `sub_60C9F0` the mix, `sub_60C150` back to the angles) |
| `flush_oldest` | `sub_44EDB0` | Writes the oldest slice to the working stream (3.6, `sub_44EDB0`) |
| `fits` | `sub_44D870` | A sample found again between its two neighbours within the fidelity's tolerance (3.2, `sub_44D870`) |
| `thin_slot` | `sub_44EFD0`, `sub_44BBA0`, `sub_44BB80`, `sub_44ED10` | Thinning (3.2, `sub_44EFD0`): the samples not looked at yet (`sub_44BBA0`), marked as looked at (`sub_44BB80`), those found again taken out (`sub_44ED10`) |
| `replay_wallskid` | `sub_5A7BD0`, `sub_499A90` | A wall skid (spec_replay 10.4, `sub_5A7BD0` / dispatch `sub_499A90`) |
|  | `sub_592630` | … packed as an object's, the wall's normal at 1/127 (`sub_592630`) |
| `replay_fx_state` | `sub_490840` | A car's compact effects state (spec_effets_restants 2.3, spec_replay 10.4; dispatch `sub_490840`) |
| `replay_standings` | `sub_491C60` | The standings (spec_replay 10.5, dispatch `sub_491C60`) |
| `replay_vehicle_sound` | `sub_5AFE80`, `sub_5AFFF0`, `sub_5A7BD0`, `sub_491270` | A vehicle's sound (spec_replay 10.1; `sub_5AFE80`, `sub_5AFFF0` for the gear changes 24..29, `sub_5A7BD0` for the hits; packed by `sub_491270`) |
|  | `sub_5AFE80`, `sub_5AFFF0`, `sub_491270` | A vehicle's sound as the game records it (class 2, sub-type 0, 3 bytes; `sub_5AFE80`, `sub_5AFFF0`, `sub_491270`) |
| `replay_deform` | `sub_5A5250` | A body's deformation (`sub_5A5250`) |
|  | `sub_592630` | … the vector, each at 1/127 in three signed bytes (`sub_592630`) |
|  | `sub_5A5250`, `sub_58FB40` | A deformation of a car's body (class 1, sub-type 7, 10 bytes; `sub_5A5250` -> `sub_58FB40`) |
| `replay_weather` | `sub_5C3C80`, `sub_5C1D20` | The weather's state (`sub_5C3C80` -> `sub_5C1D20`) |
|  | `sub_5C1D20` | The weather's state (class 1, sub-type 4, 14 bytes, `sub_5C1D20`) |
|  | `sub_5C1AF0` | … sub-type 4, 14 bytes, `sub_5C1D20`) and the clouds' maps (class 1, sub-type 5, two names, `sub_5C1AF0`) |
|  | `sub_5C3C80` | … one byte, value x 255 truncated (`sub_5C3C80`) |
| `replay_sky` | `sub_5C1AF0` | The clouds' maps (`sub_5C1AF0`) |
| `replay_storm` | `sub_5C3C80` | A storm's event (`sub_5C3C80`) |
| `replay_body_reset` | `sub_590210` | A car reset with the first argument 0 (`sub_590210`: the return to the monitor, the getting in) |
|  | `dbl_9D5C80`, `sub_491BB0` | … 8, four bytes, the float of the reset's clock (`dbl_9D5C80`, written past the header right after `sub_491BB0`, before the frame's recorder takes the message) |
|  | `sub_58FEB0` | … the time the dispatcher gives the body's full repair (`sub_58FEB0`) |
|  | `sub_590210` | A car reset in its garage (class 1, sub-type 8, 4 bytes: the reset's clock as a float; `sub_590210` with its first argument 0: the return to the monitor, the getting in) |
|  | `sub_58FEB0` | … its reading, as live, repairs the whole body (`sub_58FEB0`) |
| `replay_repair` | `sub_560670` | A repair at the stop (`sub_560670` at the service's start, repair asked) |
|  | `sub_58FDC0` | … no payload: the game writes the header alone, its dispatcher reads the float it passes to `sub_58FDC0` (the time of the body's trim, `sub_58CFC0`) from the message's memory p … |
|  | `sub_58CFC0` | … its dispatcher reads the float it passes to `sub_58FDC0` (the time of the body's trim, `sub_58CFC0`) |
|  | `sub_560670` | A car's repair at its stop (class 5, sub-type 1 for the full repair, else 0; `sub_560670`) |
|  | `sub_58FDC0` | … 5 cm (`sub_58FDC0`) |
| `replay_lap` | `sub_46C6F0`, `sub_44BA90`, `sub_44A520` | A timing line crossed (spec_replay 10.3; written by `sub_46C6F0`, read by `sub_44BA90` / `sub_44A520`) |
|  | `dword_9C8148` | … copied into the vehicle) is a network client's only (`dword_9C8148` == 2) |
|  | `sub_46C6F0` | … the car's fuel over its tank at the crossing (the 11th byte, rounded x 255: the lap's fuel of the results, `sub_46C6F0`) |
| `OBJECT_BYTES` | `sub_441C90`, `sub_445660` | A free object's state (spec_replay 10.2, `sub_441C90` / `sub_445660`) |
|  | `sub_490870`, `sub_4909E0`, `sub_490C90`, `sub_4412F0` | … 24 bytes as the game packs them (`sub_490870`, `sub_4909E0`, `sub_490C90`, `sub_4412F0`; every rounding the FPU's, to the nearest) |
| `VcrWrite` | `sub_44C470` | … class 3 / sub-type 6 elements of the others (`sub_44C470`) |
| `replay_begin` | `sub_4524D0` | Session start (`sub_4524D0`) |
| `ReplayView` | `sub_44B060` | Speed commands (`sub_44B060`) |

## `game/replay_file.c`

| Port | Game | Note |
|---|---|---|
| `track_name` | `sub_4524D0` | … through the dictionary, then cut at the first comma (`sub_4524D0`; spec_langue 2.7) |
| `replay_end` | `sub_44DBA0` | … the dictionary in the file's name, the notice too (`sub_44DBA0`) |
|  | `sub_44C020` | … session's clock from the first pass to the last (`sub_44C020`: this+7220, this+7224) |
|  | `sub_452860` | Session end (`sub_452860`) |
| `read_header` | `sub_44A9A0` | … 05 is refused (`sub_44A9A0`) |
|  | `sub_4501D0` | … the start is the first frame's time (`sub_4501D0`) |

## `game/replay_playback.c`

| Port | Game | Note |
|---|---|---|
| `LapRec` | `sub_44A520` | A timing line crossed, as the replay keeps it (`sub_44A520`) |
| `lap_add` | `sub_44A520` | … ub_44A520: what was kept at this time or later goes first. |
| `tape_element` | `sub_44BA90`, `sub_44A6F0` | The timing lines are read with the frames' index (`sub_44BA90` -> `sub_44A6F0`) |
|  | `sub_491C60` | … acting on a live session or a network only (`sub_491C60`) |
| `refresh` | `sub_44D1D0` | … again only when the 40 Hz step index changes (6.4, `sub_44D1D0`) |
|  | `sub_4420A0`, `sub_5A6500`, `sub_44CFF0`, `sub_5C0520` | … is interpolated at the replay's time at every frame (`sub_4420A0` -> `sub_5A6500`, control type 3 -> `sub_44CFF0` -> `sub_5C0520`) |
| `replay_command` | `sub_44B060` | The manager's speeds (`sub_44B060`) |
|  | `sub_546330` | … a file's are the studio's (`sub_546330`: the same keys give the same speeds) |
| `replay_studio_seek` | `sub_541FE0` | The studio placed its time (`sub_541FE0`) |
| `replay_place` | `sub_491C60` | The replay's place of a car (the standings of class 3, sub-type 5, `sub_491C60`) |
|  | `sub_44A730` | … its timing texts (`sub_44A730`) |
| `replay_lap_info` | `sub_44A730` | … timing texts of a car at the replay time (`sub_44A730`) |
| `give` | `sub_491C60` | … three values, then the cars' slots in order (`sub_491C60`) |
|  | `sub_499A90` | … position, normal, amount (`sub_499A90`'s inputs) |
|  | `sub_58FB40` | Sparks (`sub_58FB40`) |
|  | `sub_5C2470` | The weather's state (14 bytes, `sub_5C2470`) |
|  | `sub_5C1BB0` | … 14 bytes, `sub_5C2470`) and the clouds' maps (two names, `sub_5C1BB0`) |
|  | `sub_491C60` | … one byte / 255 (`sub_491C60`) |
|  | `sub_59B3C0`, `sub_58FDC0` | A repair (`sub_59B3C0` with the full flag, then `sub_58FDC0`) |
|  | `sub_491320` | A vehicle's sound (`sub_491320`) |
| `replay_step` | `sub_543810` | … the studio's timeline (`sub_543810`) |
| `replay_file_open` | `sub_4501D0` | … the range from the first frame (`sub_4501D0`) |
|  | `sub_53FE80` | The studio plays the file (`sub_53FE80`, state 1) |
|  | `sub_452240` | Loads the whole file for playback (`sub_452240`) |
| `studio_job` | `sub_44C470` | Save and Save As (`sub_44C470`) |
| `replay_upgrade_code` | `sub_47FB50` | … code of the file's last entry of a slot (`sub_47FB50` as the texts read it) |
| `replay_file_close` | `sub_4513A0` | The replay left (`sub_4513A0`) |
|  | `sub_4513A0` | Leaving the replay (`sub_4513A0`) |
| `replay_instant_start` | `sub_44AB70` | Instant replay (`sub_44AB70`) |
| `replay_instant_finish` | `sub_44AD50` | The end (`sub_44AD50`) |
| `replay_progress` | `sub_4371A0` | Help bar of the instant replay (`sub_4371A0`) |
| `replay_studio_save` | `sub_44C470` | … an existing one only with overwrite, else -1): `sub_44C470`. |
| `replay_studio_camera` | `sub_5455E0` | … a new timeline's clip takes it (`sub_5455E0`) |

## `game/results.c`, `game/results.h`

| Port | Game | Note |
|---|---|---|
| `buf_text` | `sub_4846D0` | The game's text for its XML (`sub_4846D0`, spec_petits_systemes 7.4) |
| `ResCar.driver_changes` | `sub_48C600` | <NumDriverChanges>, written when not 0 (`sub_48C600`) |
| `ResCar.code` | `sub_47FB50` | … the vehicle's upgrade code (`sub_47FB50`) |
| `results_cross` | `sub_46C6F0`, `sub_595580` | … crossing's time as the scoring keeps it, its float (`sub_46C6F0`: the step instant less the part of the tick before the line, `sub_595580`) |
|  | `sub_486760` | … the stream's line the clock's double itself (`sub_486760`) |
|  | `sub_595580` | … cross the crossing's time (the step instant less the part of its tick before the line, `sub_595580`) |
|  | `sub_486760`, `sub_46A5C0` | … double, the crossing's et its float, as the game's (`sub_486760`, `sub_46A5C0`) |
| `ctl_text` | `sub_48C600` | The text of a word (`sub_48C600`) |
| `driver` | `sub_48C600` | The name of the driver at the wheel (`sub_48C600`: the vehicle's current name) |
|  | `sub_5BD740` | The points as the game writes its numbers (`sub_5BD740`: one decimal, ".0" taken off) |
|  | `sub_48C600` | … closed at a change and at the last lap (`sub_48C600`) |
|  | `sub_48C600` | <Swap> (`sub_48C600`) |
| `results.h` | `sub_4871F0`, `sub_487730`, `sub_48C600`, `sub_48B6D0`, `sub_48D5C0`, `sub_463490` | The results files of the game (spec_menus_seance_options 3; `sub_4871F0`, `sub_487730`, `sub_48C600`, `sub_48B6D0`, `sub_48D5C0`, `sub_463490` as landmarks) |
| `results_car_code` | `sub_48C600`, `sub_47FB50` | Its UpgradeCode (`sub_48C600` -> `sub_47FB50`: the vehicle's levels as the upgrade code, 8 bytes written in order) |
| `results_car_ballast` | `sub_48C600` | … <PenaltyMass> after the finish status when above 0 (`sub_48C600`) |
| `results_driver_changes` | `sub_47F770` | The driver changes of a car in the session (`sub_47F770`) |
| `results_drivers` | `sub_47F770` | … starts with) and the one at the wheel now (`sub_47F770`) |
|  | `sub_48C600` | … the driver of that moment, for the results' <Swap> (`sub_48C600`) |
| `results_stream` | `dbl_9D5C80`, `sub_486760` | "Score", "Penalty" or "Incident", et the session clock's double (the game writes `dbl_9D5C80` itself, `sub_486760`) |
| `results_lap_control` | `sub_48C600` | The car's ControlAndAids then follow its laps (`sub_48C600`) |

## `game/rfm.c`, `game/rfm.h`

| Port | Game | Note |
|---|---|---|
| `k_config_keys` | `sub_4654D0` | ConfigOverrides keys the game applies (`sub_4654D0` as a landmark) |
| `rfm_config_folder` | `sub_493A10` | A Config.ini folder key: the series' value when it gives one and not empty, else the default; it ends with a backslash (`sub_493A10`) |
| `pit_group_add` | `sub_483220` | "PitGroup = <vehicles sharing the pit>, <group name>" (`sub_483220` as a landmark, spec_nombre_adversaires 3.3) |
|  | `sub_48FC10` | The loading screen's bar (`sub_48FC10` reads it with atol; spec_affichage_restes 1.1) |
|  | `sub_4738D0` | … ub_4738D0 as a landmark: "no", "false", "0" -> 0 (own to drive); … |
| `aos_for` | `sub_464F90` | An additional season (`sub_464F90`, spec_petits_systemes 4) |
| `rfm_scan` | `sub_479C60` | ConfigOverrides cannot move it), at any depth (`sub_479C60`) |
|  | `sub_464F90`, `sub_4654D0` | The additional seasons of GamesDir (`sub_464F90`, called by the rFm's loader `sub_4654D0`) |
|  | `sub_4654D0` | The network's limits (`sub_4654D0`) |
| `Rfm.pit_groups` | `sub_60D920` | The game keeps the whole name (a node value, up to 255 characters, `sub_60D920`) |
|  | `sub_47F690` | … copy of the VEH's PitGroup, 63 characters at most (`sub_47F690`) |
| `Rfm.root_key` | `sub_484650` | The rules' other levels (`sub_484650`, spec_seances 2) |
| `rfm_max_opponents` | `sub_5BE880` | Min Championship Opponents as the game looks them up (`sub_5BE880` as a landmark) |
| `rfm_rule` | `sub_484650` | … the game looks it up after the track's GDB (`sub_484650`, spec_seances 2) |
|  | `sub_5BE880` | … none), then DefaultScoring (unless no_default: `sub_5BE880`'s three levels) |
| `Rfm.seasons` | `sub_4654D0`, `sub_4EC820` | Every Season node of the rFm, without a bound (spec_petits_systemes 5.4) |
| `Rfm.starting_vehicles` | `sub_474BE0` | Every StartingVehicle key, without a bound (spec_petits_systemes 5.4) |
| `rfm_filter_match` | `sub_477AB0` | The filters' grammar: terms and words of any length, up to 4,095 of each kind (spec_petits_systemes 5.4) |

## `game/season.c`, `game/season.h`

| Port | Game | Note |
|---|---|---|
| `GNode` | `sub_5BE880` | ---------- the game's text files as trees (`sub_5BE880`'s lookup) |
| `lookup` | `sub_5BE880` | … ub_5BE880: the event's block, the season's, the rFm's root. |
| `season_gdb_key` | `sub_476CD0` | … ub_476CD0 without a section (`sub_476C70`(0)): a key of the current event's block … |
|  | `sub_476C70` | `sub_476CD0` without a section (`sub_476C70`(0)) |
|  | `sub_476CD0` | … of the current event's block of the GDB only (`sub_476CD0` without a section: Max Vehicles) |
| `other_scoring` | `sub_46EAA0`, `sub_46EA10` | ---------- points (`sub_46EAA0`, `sub_46EA10`) |
| `min_laps` | `sub_46EA10` | The minimum of laps (`sub_46EA10`) |
| `season_status` | `sub_4C8EB0` | Each text through the dictionary (`sub_4C8EB0`; spec_langue 2.2) |
|  | `sub_4C8EB0` | SEASONSTATUS (`sub_4C8EB0`) |
| `team_points` | `sub_46E5E0` | … ub_46E5E0: the points of the entries (player then the active opponents' range) |
| `season_lookup_set` | `sub_472A10`, `sub_46F260`, `sub_46EAA0`, `sub_472E30`, `sub_46E7E0`, `sub_4E6A60`, `sub_4C8EB0` | The championship as the game runs it (spec_championnat.md; `sub_472A10`, `sub_46F260`, `sub_46EAA0`, `sub_472E30`, `sub_46E7E0`, `sub_4E6A60`, `sub_4C8EB0` as landmarks) |
|  | `sub_5BE880` | … season's block of the rFm and the rFm's root (`sub_5BE880`) |
| `SeasonCar` | `sub_46EAA0` | A car of the session for the points (`sub_46EAA0`) |
|  | `sub_46F260` | … `sub_46EAA0`) and the season (`sub_46F260`) |
| `season_carry` | `sub_472A10` | What a session carries to the season (`sub_472A10`, only while RaceOver is 0) |
| `season_advance` | `sub_472E30` | One step of the weekend (`sub_472E30`) |
| `season_standings` | `sub_4E6A60` | The drivers' standings (`sub_4E6A60`(1)) |
| `season_constructor_position` | `sub_46E670`, `sub_46E5E0` | PointsPosition), and the constructors' position of a team (`sub_46E670`: 1 + the other teams, by name, with strictly more points; a team's points sum the entries whose team contains its name, `sub_46E5E0`) |

## `game/settings.c`, `game/settings.h`

| Port | Game | Note |
|---|---|---|
| `k_mp_aid_lmh` | `sub_4DD640` | … he rules page's allowed aids (`sub_4DD640`: 0 "Disallowed"; … |
| `g_aicd_labels` | `sub_4DBF60` | The drivers' spinners (`sub_4DBF60`, spec_menus_seance_options 13) |
| `WEATHER_GAME` | `sub_4E6DF0` | The weather's spinner (`sub_4E6DF0`: Sunny, Overcast, Raining, Monsoon) |
| `k_defs` | `sub_4DD520` | … step by one with a wrap at its bounds (`sub_4DD520`) |
|  | `sub_4DD640` | … `sub_4DD520`), its text by the aid and the level (`sub_4DD640`) |
|  | `sub_4C7700` | … strength slider goes from -100 % to 100 % (`sub_4C7700`) |
| `k_display` | `sub_458600` | DISPLAY (`sub_458600`, spec_affichage_restes 3.1; it corrects spec_effets 14.1, whose Ultra gave Special FX 3) |
| `k_audio` | `sub_458C20` | AUDIO (`sub_458C20`, spec_son 6) |
| `settings_save` | `sub_45C3B0` | … path's controller file, as the game writes them there (`sub_45C3B0` saves it with the player file) |
| `settings_get` | `sub_4D9BA0` | … lower bound of the game's (settings_floor) is tried first, then the upper one, as `sub_4D9BA0` does. |
| `settings_set` | `sub_45C600` | … ini's value (written with the profile, `sub_45C600`) |
| `settings_ffb_strength_load` | `sub_4DF0C0` | … read at the page's entry (`sub_4DF0C0`) |
| `settings_ffb_strength_apply` | `sub_4DF100` | … frame the slider is shown, and when it moves (`sub_4DF100`) |
|  | `sub_4A0310` | … key the file lacks counts as the exe's default (`sub_4A0310`: 1.0, 11,500, 1.5) |
| `bounded` | `sub_458600` | Auto (5, `sub_458600` with the kept value only) |
| `display_preset_apply` | `sub_458600` | The kept DISPLAY preset written again (`sub_458600` called with the kept value) |
| `settings_new_profile_presets` | `sub_459800` | Auto by its rule), Basic Audio (`sub_459800`) |
|  | `sub_4EB2B0`, `sub_459800` | A profile just made (`sub_4EB2B0` -> `sub_459800`) |
| `slider_text` | `sub_4BFE90`, `sub_4C74F0` | The force feedback sliders' text, the value over the bounds' width (`sub_4BFE90`; the class `sub_4C74F0`) |
|  | `sub_4C7780`, `sub_4DF340` | … ub_4C7780, `sub_4DF340`: "%d%%" of the integer. |
|  | `sub_4C73E0` | … ub_4C73E0: the notch q of 41 over the range less 20, "%d%%" of 5 q. |
|  | `sub_4C7360` | … ub_4C7360: the share of the range x 100, cut. |
|  | `sub_4C8810`, `sub_4DF100` | … ub_4C8810, `sub_4DF100`: the value x 100, cut. |
|  | `sub_4BFDF0` | … ub_4BFDF0: the value x 100 + 0.5, cut. |
| `settings_text` | `sub_4DD640` | … ub_4DD640: "Nose", ", " and "Cockpit", each through the dictionary. |
|  | `sub_4DAFD0` | "AM" / "PM" through the dictionary (`sub_4DAFD0`) |
|  | `sub_4DF100` | The slider's class's text (the strength slider's "%d%%" of the value x 100 cut towards zero: `sub_4DF100`) |
| `settings_display_preset_frame` | `sub_4DACA0`, `sub_458600` | … game does at every frame its spinner is drawn (`sub_4DACA0` -> `sub_458600`, spec_affichage_restes 3) |
| `settings_driver_labels` | `sub_4DBF60` | The drivers' spinners of the player's car (`sub_4DBF60`) |

## `game/shaders.c`, `game/shaders.h`

| Port | Game | Note |
|---|---|---|
| `g_defs` | `sub_5F9610`, `sub_5F8820` | … game keeps them in a list without a bound (the engine's shader list, `sub_5F9610`, `sub_5F8820`) |
| `created` | `sub_5F97C0` | … block with a ShaderLevel within the cap ShaderLevel gives (1 DX7: blocks of level 0; 2 DX8: 0 and 1; 3: all, `sub_5F97C0`; a block without ShaderLevel is not created) |
| `gfx_parse` | `sub_5F97C0` | WRAP, CLAMP or MIRROR, without case (`sub_5F97C0`; another word is the game's -1, left to the texture's own addressing here) |
|  | `sub_5F97C0` | … a stage's list in a table of 32 entries (`sub_5F97C0`) |
| `shaders_read_file` | `sub_5DE270` | File=), found as the game's file opener finds it (`sub_5DE270`, spec_shaders_restes 2, point 11) |
|  | `sub_5FB460` | … then below the search path the shader load adds (ShadersDir, `sub_5FB460`) |
| `shaders_init` | `sub_5F0830` | … once, from its own folder, when its rendering starts (`sub_5F0830`) |
|  | `sub_48DEA0`, `sub_608050`, `sub_5EFE50` | … 0), and 0 or any other value into none (`sub_48DEA0`, `sub_608050`, `sub_5EFE50`) |
|  | `sub_5FB460` | … lists, opened by its name as every shader file (`sub_5FB460`) |
|  | `sub_5FB460` | … name below the game's folder or ShadersDir comes first (`sub_5FB460`) |
| `shader_pixel_body` | `sub_5D1B20` | … with bilinear filtering) at u = the dot product (`sub_5D1B20`) |
| `def_language_only` | `sub_5F97C0` | … the game sets the language and reads no text (its pointer stays null, nothing is compiled, `sub_5F97C0`) |
| `resolve_samplers` | `sub_607DA0` | … level's stages when the block has a pixel shader (`sub_607DA0`: levels 1 and 2) |
| `SPEC_MAPS` | `sub_5D1B20` | ---- the engine's generated maps (stage types 9 and 14, `sub_5D1B20`) |
|  | `sub_602E70` | … 5 (D3DXFillCubeTexture, `sub_602E70`) |
| `shader_bind_lit` | `sub_5D1B20` | … engine's own maps for a SpecularPowerMap or Normalizer stage (`sub_5D1B20`) |
| `shader_proj_bind` | `sub_600E40` | … its stage's level bias, the projected map with none (`sub_600E40`, spec_materiaux_textures 5) |
| `shaders_series_reset` | `sub_48E5E0`, `sub_5F0830`, `sub_607970`, `sub_5FB460` | … game reads its shaders once, when its rendering starts (VidMan::Enter, `sub_48E5E0`: the engine's shader folder set from ShadersDir, then `sub_5F0830`, `sub_607970`, `sub_5FB460`) |
|  | `sub_45F470`, `sub_457A50`, `sub_4654D0` | … `sub_5FB460`), after the profile's series has applied its ConfigOverrides (PlayerFile::Enter, `sub_45F470` -> `sub_457A50` -> `sub_4654D0`) |
|  | `sub_493DF0` | … a series chosen afterwards sets ShadersDir again (`sub_493DF0`) |

## `game/shot.c`, `game/shot.h`

| Port | Game | Note |
|---|---|---|
| `shot_poll` | `sub_48EFD0` | … ub_48EFD0 |
| `shot_request` | `sub_48EFD0`, `sub_5CD000`, `sub_604BD0` | The Screenshot command (spec_commandes 12.3; `sub_48EFD0`, `sub_5CD000`, `sub_604BD0`) |

## `game/simeval.h`

| Port | Game | Note |
|---|---|---|
| `simeval.h` | `sub_4625A0` | … c it runs in its world pass (`sub_4625A0`'s tree) |

## `game/sndfmt.c`, `game/sndfmt.h`

| Port | Game | Note |
|---|---|---|
| `set_sample` | `sub_5AF040` | A sample's value as the game reads it (`sub_5AF040`, spec_son 1) |
|  | `sub_5AF040` | The game reads the name with "%s" (`sub_5AF040`, spec_son 1) |
| `view_gain_one` | `sub_484960` | Every sample of a view, for the gain's start (the game's entry starts with gain 1 and no name, `sub_484960`) |

## `game/sound.c`, `game/sound.h`

| Port | Game | Note |
|---|---|---|
| `Dflt` | `sub_5B2460` | … sfx as the game reads it (`sub_5B2460`) |
|  | `byte_B216D0` | … read, then kept for the run whatever the series (its flag, `byte_B216D0`, is never cleared) |
| `sound_series_refresh` | `sub_4EF050`, `sub_510150`, `sub_50F1C0`, `sub_50F9F0`, `sub_511CC0` | … by name, when its options object reads the OSC (`sub_4EF050` -> `sub_510150` -> `sub_50F1C0` / `sub_50F9F0` -> `sub_511CC0`, from OptionsSounds then) |
|  | `sub_5110C0` | … -> `sub_511CC0`, from OptionsSounds then), and keeps each name's (`sub_5110C0`) |
|  | `sub_493B00` | … a series chosen afterwards sets OptionsSounds (`sub_493B00`) |
| `music_update` | `sub_54AC60`, `sub_54ACD0`, `sub_54AE40`, `sub_54AEB0` | The music (spec_son 8; `sub_54AC60`, `sub_54ACD0`, `sub_54AE40`, `sub_54AEB0` as landmarks) |
| `sound_music_fade_in` | `sub_54AC60`, `sub_54AE40` | The kiosk's session (`sub_54AC60` then `sub_54AE40`(3), spec_petits_systemes 9) |
| `voice_init` | `sub_549700`, `sub_549200`, `sub_547ED0` | ---- voices and their pool (spec_son 2.3; `sub_549700`, `sub_549200`, `sub_547ED0` as landmarks) |
| `voice_apply` | `sub_547DB0` | The camera's ListenerVol multiplies every voice's level (`sub_547DB0` reads the sound object's +0xA4, which the camera manager sets each frame: spec_son 13.6) |
| `wav_name` | `sub_548C70` | A sample's name as the game opens it (`sub_548C70` as a landmark) |
| `car_find` | `sub_548C70` | … sample of a vehicle as the game finds it (`sub_548C70`) |
| `bank_view` | `sub_5AF900`, `sub_5AF2C0` | … sfx names its sample (`sub_5AF900` makes the slot's entry for any name, `sub_5AF2C0` counts the entries) |
| `BankSrc` | `sub_5B2460` | Where a vehicle's sounds are read from (`sub_5B2460`) |
| `bank_read` | `sub_5B2460` | … sfx as its load reads it (`sub_5B2460`) |
| `veh_ask` | `sub_5AFDA0`, `sub_5AFE20` | A request of the frame (`sub_5AFDA0` / `sub_5AFE20` as landmarks) |
| `layer_pitch` | `sub_5AF110`, `sub_5AF270` | … / NaturalRPM, 0 when NaturalRPM is 0 or less (the table keeps 1 / natural, 0 then; `sub_5AF110`, `sub_5AF270`) |
| `veh_layers` | `sub_5AF330` | … coast or power) at this volume (`sub_5AF330`) |
|  | `sub_5AF2C0`, `sub_5B2890` | … game's table stands once the bank's samples are read (`sub_5AF2C0`, `sub_5B2890`) |
| `veh_tranny` | `sub_5B1EB0` | The gearbox whine (`sub_5B1EB0` as a landmark) |
| `veh_frame` | `sub_5B2180` | A vehicle's frame (`sub_5B2180` as a landmark) |
| `sound_stop_all` | `sub_4BC7C0`, `sub_54A620`, `sub_548820` | Back to the monitor (`sub_4BC7C0` -> `sub_54A620`, the sound system's method +16, `sub_548820`) |
|  | `sub_54A620` | Back to the monitor (`sub_54A620`) |
| `car_tyres` | `sub_5A0430`, `sub_59FAD0`, `sub_59FCA0`, `sub_5A00F0` | The tyre sounds of the car watched (spec_son 3; `sub_5A0430`, `sub_59FAD0`, `sub_59FCA0`, `sub_5A00F0` as landmarks) |
| `car_tyres_replay` | `sub_59F260` | A replayed car's tyres (spec_son 3.5, `sub_59F260` as a landmark) |
| `car_wind` | `sub_5A0430` | The wind (spec_son 5; `sub_5A0430`, for the car the camera follows only) |
|  | `sub_45FA80`, `sub_595F60` | … being the mean of the car's two wake samples (`sub_45FA80` -> `sub_595F60`, every vehicle at the wakes' tick: 0 out of every wake, a car's own wake never counts) |
| `car_brakes` | `sub_5B1D70` | The brakes' hiss (spec_son 5; `sub_5B1D70` as a landmark) |
| `g_vask_hook` | `sub_5AFE80`, `sub_5AFFF0`, `sub_5A7BD0` | The vehicle sounds the game also records (class 2, sub-type 0: `sub_5AFE80`, `sub_5AFFF0`, `sub_5A7BD0` write the number, the priority, the volume and the pitch they ask) |
| `sound_car_update` | `sub_5B2180` | The body scraping of its last collision pass (`sub_5B2180`: sound 39, priority 1, at its point; spec_son 13) |
| `sound_other` | `sub_5B2180` | Its body scraping, as the car the camera follows (`sub_5B2180`: every car's sound object asks 39, priority 1) |
| `sound_listener_cam` | `sub_43C7B0` | The camera manager's frame (`sub_43C7B0`) |
|  | `sub_43C7B0` | What the camera manager gives the listener after it (`sub_43C7B0`, spec_son 13.6) |
| `sound_track_unload` | `sub_54B4F0` | Post (`sub_54B4F0`) |
|  | `sub_54FE10` | … the spotter's object emptied, its queue and its stream (`sub_54FE10`) |
| `sound_emitter` | `sub_5515B0`, `sub_48BD00` | The scene's HELICOPTER instance (`sub_5515B0`, made by the track's load `sub_48BD00`) |
| `crowd_target` | `sub_54A6B0` | The crowd's level (`sub_54A6B0` as a landmark) |
| `sound_event` | `sub_486D90` | The start lights (spec_son 7; `sub_486D90` as a landmark) |
| `sound_vehicle_ask` | `sub_491C60`, `sub_5AFDA0` | A replayed vehicle's sound (`sub_491C60` class 2, sub-type 0 -> `sub_5AFDA0`) |
|  | `sub_5AFDA0` | … the replay's class 2, sub-type 0 events (`sub_5AFDA0` on the replayed car) |
| `sound_chat_in` | `sub_4BD200`, `sub_54AA40` | The chat box's sound of a new line (`sub_4BD200` -> `sub_54AA40`(4): options\chatMessageIn.wav of SoundDir, one of the game's system sounds as the thunder is) |
|  | `sub_54AA40` | The chat box's new line (options\chatMessageIn.wav of SoundDir, `sub_54AA40`(4)) |

## `game/spin.c`, `game/spin.h`, `game/spin_internal.h`

| Port | Game | Note |
|---|---|---|
| `SPIN_DEFORM` | `sub_5E0AF0`, `sub_5DF780` | … reads a GEN line by line without a bound (`sub_5E0AF0`, `sub_5DF780`: search paths, MAS files, instances and meshes made one at a time) |
|  | `sub_58F0A0` | … of a damage file, as the game reads them (`sub_58F0A0`: an array of 128 names, the lines past it left out) |
| `SpinPart.spin_img` | `sub_588A70` | … base stage has images, which follow its wheel's spin (`sub_588A70`; its wheel: corner) |
|  | `sub_588A30` | … 2 when its material is TREAD, TREADMED or TREADLOW (then the compound's image, `sub_588A30`) |
| `SUSP_RING` | `sub_58B9E0`, `sub_58BF10` | A part of a mesh the suspension pulls (spec_circuits 11.4; vehgfx.cpp, `sub_58B9E0` at the load, `sub_58BF10` at each frame) |
| `STAGE_IMAGES` | `sub_5D1350` | … the level other than the base with several images (spec_objets_etat 3.1, `sub_5D1350`) |
| `MeshReq.reg` | `sub_5DFD30`, `sub_5D4E20` | … by name when it loads, in the GEN's order (`sub_5DFD30` loads the GMT with `sub_5D4E20` before it reads the line's keys; spec_materiaux_textures 1) |
| `GenBlock` | `sub_5DFD30`, `sub_5D4A10`, `sub_5D2F00`, `sub_58B2B0`, `sub_588E20`, `sub_58D890` | ---- Where the game draws an instance's meshes (spec_modeles_voiture 3.9; `sub_5DFD30`, `sub_5D4A10`, `sub_5D2F00`, `sub_58B2B0`, `sub_588E20`, `sub_58D890`) |
|  | `sub_5D4A10`, `sub_5D2F00` | Loading a MeshFile poses its instance with that header (`sub_5D4A10` -> `sub_5D2F00`) |
|  | `sub_5D3620` | … at one pose, under its parent instance's (a child's world is its pose times its parent's, `sub_5D3620` -> `sub_5C7B00`; … |
|  | `sub_5C7B00` | … nder its parent instance's (a child's world is its pose times its parent's, `sub_5D3620` -> `sub_5C7B00`; … |
|  | `sub_590CB0` | … the car's root (SLOT<ID>, `sub_590CB0`'s this+4) |
|  | `sub_58D890`, `sub_4CD250` | … takes the car's place and angles at each frame (`sub_58D890`; the showroom's `sub_4CD250` the same) |
|  | `sub_5D3370` | … .RRSPINDLE (`sub_5D3370`: the first instance of that exact name) |
|  | `sub_58B2B0` | … c, the same for a corner's tyre and spindle (`sub_58B2B0`) |
|  | `sub_588E20`, `sub_588D50` | … each frame at the wheel with its own turn (`sub_588E20`, `sub_588D50`) |
| `GenBlock.dropped` | `sub_5DFD30` | left out by its VisGroups (`sub_5DFD30`) |
| `SpinInstance.piece` | `sub_590CB0` | the piece whose object it is (FWING, RWING, DEBRISn, LFTIRE.. RRTIRE: `sub_590CB0`) |
| `SpinPiece` | `sub_558680` | … 8 of its largest mesh the contact points take (`sub_558680`'s choice, geometry alone) |
| `FOLLOW_K` | `sub_58A010` | … each vertex's normal is made from after a dent (`sub_58A010`: those of its mesh with a vertex within 5 mm of it, facing away from its instance's origin, distinct normals, 7 at most; adj[adj_at[v] .. adj_at[v + 1]) |
| `WSLOTS_GAME` | `sub_590CB0` | … by name under SLOT<ID> as the game finds them (`sub_590CB0`) |
| `SpinModel.wheel_centre` | `sub_58B2B0` | … once the game has centred it at the load (`sub_58B2B0`: its pose, the block's last MeshFile's, plus the centre of the box of its meshes of the best mark in their own frame, x moved by the cockpit info's WheelOffsets; piece_finish, wheel_centres) |
| `SpinModel.wheel_offsets` | `sub_58B2B0` | … added in x to each tyre's centring (`sub_58B2B0`) |
| `g_room_dist` | `flt_73C254` | The showroom camera's distance (`flt_73C254`: 5 m; with Miscellaneous the right drag moves it between 0.5 and 20 m) |
| `aux_tyre_corner` | `sub_590CB0` | … in the name picks it, else the left front (`sub_590CB0`) |
| `spin_tyre_instance` | `sub_590CB0` | LFTIRE, RFTIRE, LRTIRE and RRTIRE by their exact name (`sub_590CB0` finds them so) |
| `mesh_light` | `sub_5D2A10`, `sub_58D890` | … is HLGLO_DS / HLGLO_PS / BLGLO_DS / BLGLO_PS exactly (`sub_5D2A10`, strcmp; the car keeps that one mesh per lamp, `sub_58D890`) |
| `piece_of_name` | `sub_590CB0`, `sub_590180` | … and the piece it goes with, by its name (`sub_590CB0` looks the instances up by their whole name: FWING, RWING, DEBRIS0..11, LFTIRE, RFTIRE, LRTIRE, RRTIRE; the spindles LFSPINDLE.. go with their wheel, `sub_590180`) |
| `SuspCar` | `sub_58D890` | At the start of a car's draw (`sub_58D890`'s conditions) |
|  | `sub_58BF10`, `sub_58D890` | The pull a car's suspension keeps (`sub_58BF10` writes the vertices of the car's own mesh only while `sub_58D890`'s conditions hold, for the wheels its display mode pulls whose tyre is there; the mesh keeps its last shape otherwise) |
| `DentCar` | `sub_58F0A0`, `sub_58A010`, `sub_58CF10`, `sub_58CD40`, `sub_58A830` | … dents the meshes of every DeformableInstance of every car (`sub_58F0A0`, `sub_58A010`, `sub_58CF10`, `sub_58CD40`, `sub_58A830`) |
| `CarAnim` | `sub_5D1350`, `sub_5D0950` | spec_circuits 11 (`sub_5D1350`, `sub_5D0950`) |
| `spin_skin_refresh` | `sub_4C04F0` | … on the showroom car without loading the model again (`sub_4C04F0`, spec_modeles_voiture 6.4.2) |
| `SpinWheels.axle` | `sub_588E20`, `sub_56BBE0` | The full physics' car (`sub_588E20` with `sub_56BBE0`, full 1) |
|  | `sub_588D50` | … the AI's model (`sub_588D50`) |
| `SpinWheels.spin` | `sub_588A70` | The blurred images of the tyre instances (spec_objets_etat 2, `sub_588A70`) |
|  | `sub_588B50` | … image of each wheel's TREAD materials, the car's compound (spec_objets_etat 3, `sub_588B50`: 0 dry, 1 intermediate, 2 wet, 3 monsoon) |
| `SPIN_FEEL_DIRS` | `sub_5A1630`, `sub_589620`, `sub_5893A0` | … the game's feeler generation reads from a race model (spec_contact 3.1 and 13; `sub_5A1630` with `sub_589620` and `sub_5893A0`) |

## `game/spin_car.c`

| Port | Game | Note |
|---|---|---|
| `wheel_transform` | `sub_588E20`, `sub_588D50` | … centred tyre instance, and its spindle, at the wheel (`sub_588E20`, `sub_588D50`) |
|  | `sub_588E20` | The full physics' wheel (`sub_588E20`) |
| `light_image` | `sub_58D890` | The image the game asks of a lamp (spec_phares 5.2, `sub_58D890`) |
|  | `sub_5D0950` | It sets the lamp's counter (`sub_5D0950`: an image past the playback order changes nothing) |
| `spin_draw_car` | `sub_58D890` | … camera on the ground are left as they were (`sub_58D890`, spec_cameras 5.1.4) |
|  | `sub_588A70` | spec_objets_etat 2 (`sub_588A70`) |
|  | `sub_5D3750` | … the view is still tested by its reflected sphere (`sub_5D3750`) |
|  | `sub_58D890` | WARNINGLIGHT (`sub_58D890`: on, image 1 then played; off, image 0 then stopped; the car's warning byte, the safety car's "leading") |
| `spin_part_model` | `sub_590CB0`, `sub_5A1630` | The pieces of a race model (physics.c, at a vehicle's load; `sub_590CB0`, `sub_5A1630`) |

## `game/spin_dent.c`

| Port | Game | Note |
|---|---|---|
| `dent_face_normal` | `sub_587C20` | The face normal of the game's dent (`sub_587C20` on the triangle's vertices in their order, as the hull's, spec_contact 16.2.1) |
| `dent_origin` | `sub_58A010` | … origin, the one its faces are told outward from (`sub_58A010` tests a face against the vertex's place in its instance's frame) |
|  | `sub_587D00` | … another's the same centring (`sub_587D00` type 9: 0.3 the mean of its first mesh, 0.7 the centre of the box of its meshes of LODIn 0) |
| `dent_faces` | `sub_58A010` | … each vertex's normal is made from after a dent (`sub_58A010`) |
| `dent_prepare` | `sub_58F0A0`, `sub_58A010` | The model's tables of the deformation (`sub_58F0A0`, `sub_58A010`) |
| `dent_normals` | `sub_58A830` | The normals of a moved part (`sub_58A830`'s end) |
| `dent_run` | `sub_58A830` | … plan of a car's list done on its parts (`sub_58A830`) |

## `game/spin_draw.c`

| Port | Game | Note |
|---|---|---|
| `dv_find` | `sub_58F0A0`, `sub_58B9E0`, `sub_58BF10` | ---- The suspension pulled with the wheels (spec_circuits 11.4; vehgfx.cpp: `sub_58F0A0` reads the damage file's xxSuspIns and xxSuspConn, `sub_58B9E0` prepares at the load, `sub_58BF10` pulls at each frame) |
|  | `sub_58BF10` | … goes to its rigid copy carried by the wheel (`sub_58BF10`: its offset from the wheel's place at the load, turned about z by the carrier's camber, then put at the wheel's place of now in x and y, z kept) |
|  | `sub_588D50` | On the AI's model the spindle only steers (`sub_588D50`) |
|  | `sub_5D3370` | … he first instance of that name (any case) under the root SLOT<ID>, as `sub_5D3370` looks for it; … |
| `g_dv_mode` | `sub_5D2FC0` | … 3) ---- Each instance has the game's two switches (`sub_5D2FC0`) |
|  | `sub_58D060` | … 1 cockpit, 2 TV cockpit, 3 nothing) sets them (`sub_58D060`) |
|  | `sub_436D90` | … the main view's (`sub_436D90`) |
|  | `0x436F90` | … `sub_436D90`) or the rear view's (`0x436F90`) |
| `dv_compute` | `sub_58D060` | The mode (`sub_58D060`) |
| `spin_wipers_step` | `sub_58D890` | The wipers of every model, once a frame (`sub_58D890`: every car, whatever its distance; spec_retros_cockpit 5) |
|  | `sub_58D890` | … game's frame moves two of them, WIPERLEFT and WIPERFIGHT (`sub_58D890`'s loop runs twice) |
| `inst_off` | `sub_58FFB0` | … the piece it goes with knocked off (`sub_58FFB0` hides it; ~Part Needs A Support: the pieces it rested on all knocked off) |
| `part_hidden` | `sub_58D060` | … car whose driver has left it is drawn empty (`sub_58D060` with the driver flag off) |
| `draw_part_tex` | `sub_5D1350` | … each its own order's file at the counter (`sub_5D1350`) |
| `race_reflect_plane` | `sub_5EDCB0` | … none once a PLANAR reflection mapper took the scene's (`sub_5EDCB0` clears the scene's 0x400 and sets 0x2: the copies are drawn into its map instead, spec_scene_reflets 5.4) |
| `spin_wheel_report` | `sub_590CB0`, `sub_5D3370` | … the model's steering wheel, the instance named WHEEL (`sub_590CB0` finds it by its name, `sub_5D3370`) |
|  | `sub_58D060` | … name, `sub_5D3370`), and whether the cockpit's view draws it (the mode's switches, dv_compute: it and every instance above it walked, `sub_58D060`) |
| `ps_part_cause` | `sub_5DFD30`, `sub_5DAE60` | A part whose LODOut is not past its LODIn is drawn at no distance: the game keeps both as the line writes them (`sub_5DFD30`) and its LOD test draws a mesh only between them (`sub_5DAE60`; spec_modeles_voiture 3.5) |
|  | `sub_5A0870`, `sub_588B50` | … the tyre compound changes only the tread's image (`sub_5A0870` → `sub_588B50`), never a mesh's LOD |

## `game/spin_gen.c`

| Port | Game | Note |
|---|---|---|
| `visgroup_load_mask` | `sub_58D890` | … switched only when both instances of the pair exist (`sub_58D890`: HLIGHTDS and HLIGHTPS, BLIGHTDS and BLIGHTPS, spec_phares 5.2) |
|  | `sub_58D890` | … follows the headlights only with both head lamp instances (`sub_58D890` switches the projector in the same place, spec_phares 6.1) |
|  | `sub_5D3370` | … finds it by its name in the car's scene (`sub_5D3370`) |
|  | `sub_5DFD30` | … bit outside the load mask leaves its block out (`sub_5DFD30`) |
| `render_off` | `sub_5DFD30` | … only TRUE draws that mesh (spec_modeles_voiture 3.3, 3.4; `sub_5DFD30`) |
| `expand_gen_line` | `sub_58C300` | … the game does it on a normalized GEN line (`sub_58C300`) |
|  | `sub_5DD7A0` | … line from its first "//", in quotes or not (`sub_5DD7A0`) |
|  | `sub_586E20` | "//" came from the token, from an upgrade's value (GEN=<RCAGEEXISTS>="//": the quotes keep it in the upgrade file, `sub_586E20`) |
|  | `sub_58C300` | … its two marks write "//" (`sub_58C300`) |
| `parse_projector` | `sub_5DF080` | … .. } in car space (spec_phares 1.2: `sub_5DF080`'s keys and defaults; Filter, Frames, AnimRate and AnimType are on no car) |
| `gen_dir_line` | `sub_5DDD60`, `sub_5DD9F0`, `sub_5DDB10` | … a line of several keys the word after it (`sub_5DDD60`, `sub_5DD9F0`, `sub_5DDB10`) |
|  | `sub_5DD9F0` | A line of a single `=` that ends at it has no value, and then no key (`sub_5DD9F0`; spec_shared 2.2) |
| `add_mesh_req` | `sub_5D4A10`, `sub_5D4E20`, `sub_5DFD30`, `sub_5E0AF0` | A mesh the game cannot load fails its instance, every instance above it and the scene's reading (`sub_5D4A10` → `sub_5D4E20` → `sub_5DFD30` → `sub_5E0AF0`); the port passes over the one mesh (spec_modeles_voiture 3.4, ROADMAP) |
|  | `sub_590CB0`, `sub_460FC0` | … a car's GEN that fails gives "Unable to read", its root looked up by name, then the multiplayer's stand-in TEMPNETVEH (`sub_590CB0`, `sub_460FC0`) |
| `feel_role` | `sub_5D3370`, `sub_590CB0` | FWING and RWING by their exact names under it (`sub_5D3370`, from `sub_590CB0`) |
| `gen_reflect_plane` | `sub_5DFD30` | … says Render=False, is not loaded with its whole block (`sub_5DFD30`) |
| `gen_closing` | `sub_58C300` | The game never gives a car's GEN itself to its scene reader: `sub_58C300` (vehgfx.cpp) first writes it again, each line normalized by `sub_60AE6` … |
|  | `sub_60AE60` | … its scene reader: `sub_58C300` (vehgfx.cpp) first writes it again, each line normalized by `sub_60AE60` (normalize_line: its leading and trailing blanks, tabs included, and … |
|  | `sub_5E0AF0`, `sub_5DE5A0`, `sub_5DD7A0` | … expand_gen_line), and the scene reader reads that copy (`sub_5E0AF0` -> `sub_5DE5A0` -> `sub_5DD7A0`: the comment from the first "//", in quotes or not, and the trailing spaces taken off) |
|  | `sub_58D060` | … draws the steering wheel only under the car's root (dv_compute, `sub_58D060`) |
| `line_key_floats` | `sub_5E0AF0`, `sub_5DFD30` | GEN read as the game reads a scene file (`sub_5E0AF0`, `sub_5DFD30`; spec_petits_systemes 7.2) |
| `parse_gen` | `sub_5E77B0` | The car switches the first projector named HEADLIGHT (`sub_5E77B0`) |
|  | `sub_5DFD30` | Render= on the instance's own line (`sub_5DFD30`, its branch of the lines without MeshFile) |
|  | `sub_5E6F00` | … 0x40000, its meshes not drawn wherever the line stands (the view's test reads it at each frame, `sub_5E6F00`) |
|  | `sub_5DFD30` | MeshFile poses the instance with its Pos= / Orient= (`sub_5DFD30`'s branch of such lines) |
|  | `sub_4CD6F0` | … instances named COCKPIT and MIRROR, with what they hold (`sub_4CD6F0`, spec_objets_etat 5) |
|  | `sub_5DFD30` | … without looking at the mesh's Render= / Visible= flag (`0x1000000`, `sub_5DFD30`) |
|  | `sub_5D5400`, `sub_6021B0` | … is drawn from the projector's mesh without testing them (`sub_5D5400`, `sub_6021B0`) |
| `parse_upgrade_defs` | `sub_586E20` | … of that level as the game's reader keeps them (upfile_load, `sub_586E20`: no brace counted; the token between '<' and '>', its value up to a quote: GEN=<X>="//" is "//", GEN=<X>="" and GEN=<X>= are empty) |
|  | `sub_58C300` | A token defined more than once takes every value, one after the other: `sub_58C300` writes the value of each definition it meets, the types in their orde … |

## `game/spin_livery.c`

| Port | Game | Note |
|---|---|---|
| `livery_files` | `sub_58B0A0`, `sub_5898C0` | … files for a generic slot, in the game's order (`sub_58B0A0`, `sub_5898C0`) |
|  | `sub_58B0A0`, `sub_5898C0` | … dds, nnn the car's vehicle slot (`sub_58B0A0`, `sub_5898C0`; spec_materiaux_textures 3) |

## `game/spin_load.c`

| Port | Game | Note |
|---|---|---|
| `parse_physical` | `sub_58F0A0` | … the instance that moves with each wheel's suspension (`sub_58F0A0`) |
| `parse_damage` | `sub_58F0A0` | … the file, as the game's first pass reads it (`sub_58F0A0`: 128 names at most) |
| `wiper_floats` | `sub_5641F0` | … first and second rate, its first and second angle (`sub_5641F0`; spec_retros_cockpit 5) |
| `wheel_offsets` | `sub_5641F0` | … the four wheels' values (`sub_5641F0` reads the four of one line; a line with fewer keeps those it has) |
| `cockpit_text` | `sub_590CB0` | … default 1) and BodySparks (default 0, every car's: the game reads its cockpit info for each vehicle's graphics, `sub_590CB0` as a landmark) |
|  | `sub_5662B0` | The text is the game's merged one (`sub_5662B0`, phys_cockpit_text) |
| `wslot_of_name` | `sub_5D2E50` | … a wiper turns about its instance's origin (`sub_5D2E50`, as the steering wheel) |
| `game_corner` | `sub_5D3370` | … .RRSPINDLE under the root (`sub_5D3370`, strcmp, gen_poses) |
|  | `sub_588E20`, `sub_588D50` | … the game places at the wheel at each frame (`sub_588E20`, `sub_588D50`) |
|  | `sub_4E8190` | … . or that name with _n (`sub_4E8190`, showroom_tilt) |
| `blk_post` | `sub_5D3370` | The blocks of a subtree, its children first (`sub_5D3370`'s search: each child's children before the child itself) |
| `k_feel_dir` | `sub_5A1630` | The feeler generation's directions (spin.h, SpinFeelShape; the constants of `sub_5A1630`) |
| `FeelAcc` | `sub_589620`, `sub_5893A0`, `sub_589310` | … their reach along their direction, and the root's box (`sub_589620`, `sub_5893A0` and `sub_589310`) |
| `load_vehicle_run` | `sub_58C300` | … dash, an opponent "Opponent Detail" with the low-detail dash (`sub_58C300`, spec_cameras 5.2.3) |
|  | `sub_589120` | The car's generic materials renamed after its load (`sub_589120`, spec_materiaux_textures 1.2) |
| `scn_body` | `sub_460FC0` | A scene file given in place of a VEH (the multiplayer's temporary vehicle, <VehiclesDir>MultiplayerVehicle.SCN, `sub_460FC0`) |
| `ask_levels` | `sub_47FD30` | Its GEN tokens of its own levels (the vehicle's list as its physics takes it, `sub_47FD30`: its AIUpgradeClass, or a replayed car's code, then the track's configuration; spec_son 19.3, spec_modeles_voiture 3.1) |
|  | `sub_58C300` | GEN is still loaded at Opponent Detail with <DASHLOW> (`sub_58C300`, spec_cameras 5.2.3, spec_perf 3.5) |

## `game/spin_meshes.c`

| Port | Game | Note |
|---|---|---|
| `receivers_by_top` | `sub_5D66C0`, `sub_5D6610`, `sub_5E7A60`, `sub_5E7BD0` | … receivers of the shadows as the game lists them (spec_ombres 1.3, read again on 26 November 2026 in `sub_5D66C0`, `sub_5D6610` and `sub_5E7A60` / `sub_5E7BD0`) |
| `measure` | `sub_590CB0`, `sub_5893A0`, `sub_589540` | The placement's front (spec_placement 3.3; `sub_590CB0`, `sub_5893A0`, `sub_589540`) |
|  | `sub_589310` | … box of the root's meshes of the best mark (`sub_589310`: LODIn 0, then not a shadow object made, then not CollTarget: the feelers' box) |

## `game/spin_pieces.c`

| Port | Game | Note |
|---|---|---|
| `piece_sample` | `sub_590CB0` | A piece's mesh while the model loads (`sub_590CB0`'s pieces; spec_circuits 4.9) |
|  | `sub_558680` | … ub_558680's choice, geometry alone: the farthest from the origin, then each tim … |
| `PieceAcc` | `sub_589310` | … gives its instance, the meshes of the instance's list (`sub_589310`'s marks) |
| `PieceAcc.sum` | `sub_442B20` | … its vertices' sum (each addition stored as a float, as `sub_442B20`) |
| `mesh_mark` | `sub_589310` | Its mark in its instance's list (`sub_589310`) |
| `piece_list` | `sub_442B20`, `sub_58B2B0`, `sub_5893A0` | … mesh of a piece's instance list, in file order (the centring's inputs: `sub_442B20`, `sub_58B2B0` through `sub_5893A0`) |
| `piece_finish` | `sub_590CB0`, `sub_587D00`, `sub_442B20` | A wing or a DEBRIS (`sub_590CB0` -> `sub_587D00` -> `sub_442B20`, type 4 or 5) |
|  | `sub_5893A0` | … box of the meshes of the list's best mark (`sub_5893A0`) |
|  | `sub_58B2B0` | A tyre (`sub_58B2B0`) |
|  | `sub_5D2D20` | The instance's origin moves by c, unturned (`sub_5D2D20`) |
|  | `sub_442A20` | … `sub_5D2D20`), and its meshes' own vertices by -c (`sub_442A20`) |
| `SUP_CELL` | `sub_58A010` | … within 5 mm of a face of the other (the game's own tolerance for one point, the faces a normal is made from: `sub_58A010`) |

## `game/spin_projectors.c`

| Port | Game | Note |
|---|---|---|
| `PROJ_STAGE_FLAGS` | `sub_5E7FD0`, `sub_5D1B20`, `sub_5D0FD0`, `sub_5D0A40` | The projector's picture as the game makes it (spec_phares 14, read to its end on 27 November 2026; `sub_5E7FD0`, `sub_5D1B20`, `sub_5D0FD0`, `sub_5D0A40`) |
| `upload_projector` | `sub_5D77C0` | DDS first, then the name with its own extension (.BMP when it has none: `sub_5D77C0`) |

## `game/spin_showroom.c`

| Port | Game | Note |
|---|---|---|
| `overlay_of` | `sub_58C300` | … scn in front of the car's spinner GEN (`sub_58C300`) |
| `load_showroom` | `sub_500C90` | The camera takes the scene's first view (`sub_500C90`: SPINNERVIEW only without one) |
| `showroom_tilt` | `sub_4E8190` | spec_objets_etat 5 (`sub_4E8190`) |
| `room_shadow_pass` | `sub_601420`, `sub_5DFD30` | … car's shadow only when its line's word is DYNAMIC (`sub_601420`: the moving list is handed to a shadow with flag `0x10000000`, set by that word alone in `sub_5DFD30`; the showroom's scene has the bits 0x40000 and 0x80000 it also asks for) |
| `room_sky_buckets` | `sub_500C90`, `sub_5E91B0`, `sub_5EAF70`, `sub_5EAB50`, `sub_6017A0` | … engine's own view drawing, as the race's view is (the spinner's widget `sub_500C90` calls `sub_5E91B0`, then `sub_5EAF70` and `sub_5EAB50` for each view, which asks `sub_6017A0` for the eight buckets) |
| `room_draw` | `sub_4D5F70` | The game's showroom camera (`sub_4D5F70`, spec_interface_restante 5.2) |
|  | `flt_73C254` | … on a sphere of 5 m (`flt_73C254`, which Miscellaneous lets the right drag change) |
|  | `sub_5EE5C0`, `sub_5DEA20` | … scene's light setter makes its direction a unit vector (`sub_5EE5C0`, called by the SCN's Light reader `sub_5DEA20`) |
| `spin_showroom_turn` | `sub_4D5F70` | The camera at each frame (`sub_4D5F70`) |
|  | `dword_75599C` | With the player file's Miscellaneous (`dword_75599C`; 0 in the game's files, no widget sets it) |
|  | `sub_4CD250` | The game's yaw goes down by turn (`sub_4CD250`) |
|  | `sub_5C7EC0` | Its orientation (`sub_5C7EC0`: local z to (sin yaw, 0, cos yaw)) |
|  | `sub_4E21F0`, `sub_4CD250`, `sub_4D5F70` | The showroom turned by the game's mouse (~Touch Gestures off; spec_pc_video 9.8.10; `sub_4E21F0`, `sub_4CD250`, `sub_4D5F70` as landmarks) |
|  | `sub_4D5F70` | … the player file's Miscellaneous (both buttons move the car, the right one the camera's distance, the left one tilts all the way round; `sub_4D5F70`) |
| `spin_set_showroom_state` | `sub_4D6980` | The showroom's career overlay (Vview.scn instances purchased, locked, not_purchased, `sub_4D6980`) |

## `game/spin_textures.c`

| Port | Game | Note |
|---|---|---|
| `texture_files` | `sub_5D1B20`, `sub_5D0FD0`, `sub_5DE270` | … the first over the whole window, then the second (`sub_5D1B20` -> `sub_5D0FD0` -> `sub_5DE270`, the first found wins) |
| `TexKind` | `sub_5D1B20`, `sub_5D8930` | … registry of textures by name for every stage type (spec_materiaux_textures 2.1; `sub_5D1B20`, `sub_5D8930`) |
|  | `sub_5DB570`, `sub_5D86F0` | … the first stage of the scene that names it (each GMT in the load's order, its primitives in turn, each one's material at its drawn level, `sub_5DB570` -> `sub_5D86F0`, its stages in order) |
| `tex_kind_stage` | `sub_5D1B20` | … not the engine's generated maps (SpecularPowerMap 9, CubeNormalizer 14, types 15 and 99: `sub_5D1B20`'s own branches) |
| `upload_stage` | `sub_5D1B20` | … its files <name>NN (`sub_5D1B20`, spec_objets_etat 3.1) |

## `game/spotter.c`, `game/spotter.h`

| Port | Game | Note |
|---|---|---|
| `Entry` | `sub_54FC90` | The queue (`sub_54FC90`) |
| `g_look_at` | `sub_550B90` | The trigger's state (`sub_550B90`'s object) |
| `normal` | `flt_B24054` | The game's normal table's draw (`flt_B24054`, spec_annexes 11.3) |
| `load_mas_names` | `sub_547900` | The member's whole name (`sub_547900` compares it with _stricmp, mas.h) |
| `clip_find` | `sub_548BB0` | … of the script, found when the script is read (`sub_548BB0`) |
| `numeric` | `sub_54F250` | … ', '-', '+', 'e', 'E' (`sub_54F250`) |
| `parse_block` | `sub_54F250` | One block of the script into list (`sub_54F250`) |
| `event_find` | `sub_54EA50` | … searched by halves with a comparison that ignores case (`sub_54EA50`) |
| `script_open` | `sub_550010` | … 1 (`sub_550010`) |
| `path_prediction` | `sub_447130` | … ini (the network's options, `sub_447130`: 1 by default, 0 to 1) |
| `spotter_stream_stopped` | `sub_5485C0` | The stream's stop empties its list of files (`sub_5485C0`) |
|  | `sub_548820`, `sub_5485C0` | The voice stream stopped by the sound system (Sound's stop of every voice and stream, `sub_548820`: the stream's own stop, `sub_5485C0`, closes its file and empties its list) |
| `spotter_post` | `sub_54FE10` | Post (`sub_54FE10`) |
|  | `sub_54B4F0`, `sub_54FE10` | The track left (Sound::Post, `sub_54B4F0` -> `sub_54FE10`) |
| `round_even` | `sub_54F040`, `sub_54ED80` | ---- playing an event (`sub_54F040`, `sub_54ED80`) |
| `eval_variable` | `sub_54E630` | A variable (spec_son 10.3, `sub_54E630`) |
| `stream_busy` | `sub_54FC90`, `sub_54E980`, `sub_54F0C0` | ---- the queue (`sub_54FC90`, `sub_54E980`, `sub_54F0C0`) |
| `spotter_box` | `sub_550B90` | ---- the cars around (spec_son 10.7; CommTrigger.cpp, `sub_550B90`) |
|  | `sub_5A1630` | … -x) (`sub_5A1630`) |
| `path_velocity` | `sub_5BFC60` | The path's velocity at a point (`sub_5BFC60`) |
| `Rec` | `sub_550860` | One car at one of the two moments (`sub_550860`) |
| `predict` | `sub_5C0B30` | … network's extrapolation of the car's compact state by dt (`sub_5C0B30`, spec_son 10.7) |
|  | `sub_5506A0` | The frame (`sub_5506A0`) |
| `gaps` | `sub_550A60` | … seen from the player's record s at moment k (`sub_550A60`) |
| `SpotFrame` | `sub_54F1E0` | One frame of the session's sound (`sub_54F1E0`) |
|  | `sub_54AFC0`, `sub_54F1E0` | The sound's frame runs the spotter at every frame, whatever the camera (`sub_54AFC0` -> `sub_54F1E0`; spec_son 20.2) |

## `game/stepin.c`, `game/stepin.h`

| Port | Game | Note |
|---|---|---|
| `g_u` | `sub_4AD200` | The digital ramps (the game's input object, `sub_4AD200`) |
| `RING` | `sub_4AB950` | ---- the sampling thread (Fixed Rate Inputs: StartAddress, `sub_4AB950`) |
| `g_s.n_total` | `dword_AB1A34` | samples taken (`dword_AB1A34`) |
|  | `dword_AB1A38` | … `dword_AB1A34`) and the newest's place in the ring (`dword_AB1A38`) |
| `g_s.interval` | `flt_AB19D0` | time from the sample before (`flt_AB19D0`) |
| `sampled` | `sub_4AD200` | The samples at the aimed instant (`sub_4AD200` with the thread) |
| `ramp_linear` | `sub_4AD200` | ---- the digital ramps (spec_reglages B.4; `sub_4AD200`, at every step with its length h) |
| `stepin_frame_end` | `sub_4625A0`, `dbl_756C68` | The lead (`sub_4625A0`, `dbl_756C68`) |
|  | `sub_4625A0` | … the lead of the next frame's aimed instants (`sub_4625A0`) |
| `stepin.h` | `sub_4AD200`, `sub_57BE30` | … the game's input layer gives them to its step (`sub_4AD200`, called by `sub_57BE30` with the step's length and the game time at its end; spec_commandes 4.1, spec_reglages B.3 and B.4, spec_pc_entrees 1.2 and 16) |
|  | `sub_4AB950` | … about every 9 ms into a ring of 16 (the 19 commands of the step, `sub_4AB950`) |
|  | `sub_4AD200`, `sub_4625A0` | … bytes from the nearer one, never back in time (`sub_4AD200`, `sub_4625A0`) |

## `game/studio.c`, `game/studio.h`

| Port | Game | Note |
|---|---|---|
| `studio.c` | `sub_5430D0` | … ehaviour notes: docs/specs/spec_replay.md section 9 (landmarks of the exe: `sub_5430D0` / `sub_545490` the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / … |
|  | `sub_545490` | … ehaviour notes: docs/specs/spec_replay.md section 9 (landmarks of the exe: `sub_5430D0` / `sub_545490` the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` th … |
|  | `sub_542510` | … /specs/spec_replay.md section 9 (landmarks of the exe: `sub_5430D0` / `sub_545490` the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` the undo images, sub_543 … |
|  | `sub_544B70` | … eplay.md section 9 (landmarks of the exe: `sub_5430D0` / `sub_545490` the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` the undo images, `sub_543810` the speed … |
|  | `sub_543150` | (landmarks of the exe: `sub_5430D0` / `sub_545490` the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` the undo images, `sub_543810` the speeds, `sub_545CF0` Split … |
|  | `sub_5456A0` | … the exe: `sub_5430D0` / `sub_545490` the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` the undo images, `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` … |
|  | `sub_543810` | … 45490 the block, `sub_542510` / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` the undo images, `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, sub … |
|  | `sub_545CF0` | … 2510 / `sub_544B70` a clip, `sub_543150` / `sub_5456A0` the undo images, `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Mo … |
|  | `sub_545D50` | … a clip, `sub_543150` / `sub_5456A0` the undo images, `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / s … |
|  | `sub_545DE0` | … 0 / `sub_5456A0` the undo images, `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / … |
|  | `sub_545EB0` | … undo images, `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / previous clip, sub_ … |
|  | `sub_545FE0` | … `sub_543810` the speeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / previous clip, `sub_546110` to sub … |
|  | `sub_5459A0` | … eeds, `sub_545CF0` Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / previous clip, `sub_546110` to `sub_5462E0` the bookm … |
|  | `sub_545A60` | CF0 Split, `sub_545D50` Copy, `sub_545DE0` Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / previous clip, `sub_546110` to `sub_5462E0` the bookmarks, sub_542 … |
|  | `sub_546110` | … 45DE0 Delete, `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / previous clip, `sub_546110` to `sub_5462E0` the bookmarks, `sub_5429E0` the clip of a time, `sub_542B7` … |
|  | `sub_5462E0` | … `sub_545EB0` / `sub_545FE0` Move, `sub_5459A0` / `sub_545A60` next / previous clip, `sub_546110` to `sub_5462E0` the bookmarks, `sub_5429E0` the clip of a time, `sub_542B70` / `sub_542C00` … |
|  | `sub_5429E0` | … ve, `sub_5459A0` / `sub_545A60` next / previous clip, `sub_546110` to `sub_5462E0` the bookmarks, `sub_5429E0` the clip of a time, `sub_542B70` / `sub_542C00` the boundaries, `sub_543CB` … |
|  | `sub_542B70` | … t / previous clip, `sub_546110` to `sub_5462E0` the bookmarks, `sub_5429E0` the clip of a time, `sub_542B70` / `sub_542C00` the boundaries, `sub_543CB0` / `sub_543D60` / `sub_543E30` pla … |
|  | `sub_542C00` | … clip, `sub_546110` to `sub_5462E0` the bookmarks, `sub_5429E0` the clip of a time, `sub_542B70` / `sub_542C00` the boundaries, `sub_543CB0` / `sub_543D60` / `sub_543E30` placing, inserti … |
|  | `sub_543CB0` | … 2E0 the bookmarks, `sub_5429E0` the clip of a time, `sub_542B70` / `sub_542C00` the boundaries, `sub_543CB0` / `sub_543D60` / `sub_543E30` placing, inserting, removing). |
|  | `sub_543D60` | … arks, `sub_5429E0` the clip of a time, `sub_542B70` / `sub_542C00` the boundaries, `sub_543CB0` / `sub_543D60` / `sub_543E30` placing, inserting, removing). |
|  | `sub_543E30` | … 9E0 the clip of a time, `sub_542B70` / `sub_542C00` the boundaries, `sub_543CB0` / `sub_543D60` / `sub_543E30` placing, inserting, removing). |
| `clip_init` | `sub_5445A0`, `sub_544840` | A new clip (`sub_5445A0`, `sub_544840`) |
| `clip_clone` | `sub_5449F0` | A clip's copy (`sub_5449F0`) |
| `clip_shift` | `sub_542260` | The whole clip moved by d (`sub_542260`) |
| `bm_add` | `sub_543510` | A bookmark at t (`sub_543510`) |
| `clip_at` | `sub_5429E0` | The clip of t (`sub_5429E0`) |
| `next_boundary` | `sub_542B70` | The boundary after t (`sub_542B70`) |
| `prev_boundary` | `sub_542C00` | The boundary before t (`sub_542C00`) |
| `tr_shift` | `sub_542DD0` | … that start at a or after move by d (`sub_542DD0`) |
| `overlaps` | `sub_541930` | … b[ against a clip (`sub_541930`) |
| `tr_place` | `sub_543CB0` | The clip placed at t (`sub_543CB0`) |
| `tr_remove` | `sub_543E30` | The clip of t taken out (`sub_543E30`) |
| `tr_insert` | `sub_543D60` | A clip put in at t (`sub_543D60`) |
| `timeline_reset` | `sub_5455C0` | … ub_5455C0: paused, no track, time 0. |
| `map_clip` | `sub_5422B0` | The deepest sub-clip of t (`sub_5422B0`) |
| `studio_source` | `sub_5434A0` | … ub_5434A0: the clip of t, the first before the timeline, the last after it. |
| `snapshot` | `sub_53FDB0` | … ub_53FDB0: the index moves on, the images after it go, this one is added. |
| `read_clip_text` | `sub_53F280` | … made again by its name, with its default values (`sub_53F280`) |
| `restore` | `sub_53F4C0`, `sub_5456A0` | … ub_53F4C0 / `sub_5456A0`: the image read back; … |
| `studio_read` | `sub_545290` | … ub_545290: each clip placed at its start (refused when it overlaps). |
|  | `sub_545490`, `sub_5430D0` | Vcr block (`sub_545490` / `sub_5430D0`) |
|  | `sub_4501D0`, `sub_53FDB0` | … studio_read takes an undo image (`sub_4501D0` then `sub_53FDB0`) |
| `studio_frame` | `sub_5455E0` | … ub_5455E0: a track of type 1 with one clip of the whole replay placed at 0, the … |
|  | `sub_540D80`, `sub_543810` | Each frame of a file playback (`sub_540D80`, `sub_543810`) |
|  | `sub_5455E0` | … new timeline of a block without a type-1 track (one clip from start to end of the replay, the camera given, `sub_5455E0`) |
| `studio_bookmark_next` | `sub_542E30` | … ub_542E30: the first bookmark past t + 0.1 in the clip of t and the clips after … |
|  | `sub_542F10` | … ub_542F10: the last bookmark before t - 0.1, from the clip of t (or the last) b … |
| `studio.h` | `sub_53FE80` | Every file played back is played through it (`sub_53FE80`) |
| `StudioCamera` | `sub_543810`, `sub_541F90` | Speeds of the timeline (`sub_543810`, `sub_541F90`) |
|  | `sub_5445A0`, `sub_541C80` | A clip's camera (`sub_5445A0`, `sub_541C80`) |
| `studio_clear` | `sub_5455C0` | No track, time 0, paused (a recording's block: `sub_5455C0`) |
| `studio_set_active` | `sub_53F8C0` | State of the studio (`sub_53F8C0`) |
| `studio_time` | `sub_5434A0` | … end], the replay time of its time (`sub_5434A0`) |
| `studio_seek` | `sub_541FE0` | Places the time (`sub_541FE0`) |
| `studio_clip_count` | `sub_53F690` | … the current one (the clip of the time, the last at the end: `sub_53F690`) |
| `studio_clip_camera` | `sub_50C600`, `sub_541DE0` | The current clip's camera (applied each frame to the picture, `sub_50C600` -> `sub_541DE0`) |
| `studio_camera_changed` | `sub_44B5F0`, `sub_541C80` | The camera became another one during the playback (`sub_44B5F0` -> `sub_541C80`) |
| `studio_split` | `sub_544840` | … the active camera (a copy takes its name, `sub_544840`) |
| `studio_undo` | `sub_53F730`, `sub_53F790` | Ctrl+Z / Ctrl+Y (`sub_53F730`, `sub_53F790`) |
| `studio_edited` | `byte_AEDFD4` | The edited flag (`byte_AEDFD4`) |
| `studio_windows` | `sub_44C470` | The windows the Save keeps (`sub_44C470`) |
| `studio_clip_take_dirty` | `sub_541B30` | Thumbnails of the clips (`sub_541B30`) |

## `game/texanim.c`, `game/texanim.h`

| Port | Game | Note |
|---|---|---|
| `texanim_entry` | `sub_5D1350` | … entry of the playback order the counter points at (\|counter\|, not bounded by this order: another stage of the material reads its own order with it, `sub_5D1350`) |
| `TexAnim.seq` | `sub_5D92A0`, `sub_5D1350` | The whole playback order, as the game keeps it (`sub_5D92A0`) and reads it at the counter (`sub_5D1350`) |
| `texanim_play` | `sub_5D1640`, `sub_5D1770`, `sub_5D1510`, `sub_5D0950` | The engine's four calls on an animated material (`sub_5D1640`, `sub_5D1770`, `sub_5D1510`, `sub_5D0950` as landmarks) |

## `game/textinput.c`, `game/textinput.h`

| Port | Game | Note |
|---|---|---|
| `BoxRule` | `sub_4C36B0`, `sub_4C36F0`, `sub_4C3660` | The game's settings of each box (`sub_4C36B0`, `sub_4C36F0`, `sub_4C3660`; spec_interface_restante 3.4) |
| `k_rules` | `sub_50CB10` | The replay studio's Save As (`sub_50CB10`: 251 characters, 30 "W" wide; a box of the base class: any code) |
| `fits_width` | `sub_513470` | The width limit (`sub_513470`) |
| `type_char` | `sub_4FEBF0` | A character typed (`sub_4FEBF0`) |
| `take_text` | `sub_4FED00` | … the box's filter and capacity (the text set is cut at the first refused character, `sub_4FED00`; the port drops it and goes on) |
| `g_enter_hook` | `sub_4C3BB0` | A box's own action at Enter (the session's chat: its line sent, the box emptied; `sub_4C3BB0`) |
| `resets_at_press` | `sub_4FEE60` | The box's text set back at the press (`sub_4FEE60`, spec_interface_restante 3.1, 3.4) |
|  | `sub_4FEDE0` | … c_interface_restante 3.1, 3.4): to the initial copy the game keeps only for a text set by `sub_4FEDE0`, which no box of the single player modes is (the multiplayer game's n … |
| `textinput_keys` | `sub_502C10` | The game's text box and its keys (`sub_502C10` as a landmark, spec_pc_video 9.8.8) |
| `textinput_blur` | `sub_510FE0` | … gives the keyboard back, its text kept as typed (a left press elsewhere, the game's `sub_510FE0`) |
| `textinput_set_enter_hook` | `sub_4C3BB0` | … the session's chat (`sub_4C3BB0`) |

## `game/trace.c`, `game/trace.h`

| Port | Game | Note |
|---|---|---|
| `trace_init` | `sub_5BD5A0` | "trace=N" anywhere in the line (`sub_5BD5A0`) |
|  | `sub_5BD410` | … no trace (the level back to 0, as `sub_5BD410`) |
| `trace_frame` | `sub_5BD4A0` | The start of a frame of the loop (`sub_5BD4A0`) |

## `game/track.c`, `game/track.h`, `game/track_internal.h`

| Port | Game | Note |
|---|---|---|
| `Lamp` | `sub_48BD00`, `sub_487BF0` | The steward's lamps (Steward::Init, `sub_48BD00` and `sub_487BF0` as landmarks) |
| `g_grid` | `sub_41B4E0` | The grid (spec_nombre_adversaires 3.2, spec_placement 2.1; `sub_41B4E0` as a landmark) |
| `g_alt` | `sub_41CFE0`, `sub_41B4E0`, `sub_41E420` | [ALTGRID] (spec_nombre_adversaires 6.5; `sub_41CFE0`, `sub_41B4E0`, `sub_41E420` as landmarks) |
| `Wp.pit_side` | `sub_41ACB0` | the waypoint's byte +0x68 (`sub_41ACB0`) |
| `session_mask` | `sub_48EB50` | The session's bits (VidMan::Restart, `sub_48EB50` as a landmark) |
| `track_publish` | `sub_5D12F0` | … frame on the frame's game time, before its draws (`sub_5D12F0` from the scene's frame) |
| `RmapName` | `sub_5DF950`, `sub_5EDCB0`, `sub_5ED800`, `sub_5ED0D0`, `sub_5ED430`, `sub_5ED490`, `sub_58D060` | ---- ReflectionMapper= (spec_scene_reflets 5.4: `sub_5DF950` reads the block, `sub_5EDCB0` / `sub_5ED800` make the mapper and its views, `sub_5ED0D0` its map, `sub_5ED430` its reflectors, `sub_5ED490` renders it before each view, `sub_58D060` gives WORLDREF its car) |
| `track_load` | `sub_5CE060` | The groups' bounds from their instances' vertices (spec_scene_reflets 6, `sub_5CE060`) |
| `TrackPoint.wpse` | `sub_41CFE0` | wp_wpse first value 1 or 7 (`sub_41CFE0`) |
| `TrackAi.pit_path` | `sub_41CFE0` | … the driving line asked for in the pit lane (`sub_41CFE0` reads both values; the AI reads only the first, the second is never read) |
| `TrackTriggerCut` | `sub_5DD440`, `sub_5DC880`, `sub_5E1410` | … segments s -> ends[i] meet, in the game's order (a trigger instance's triangles in their order, each against the segments in theirs: `sub_5DD440`, `sub_5DC880`, whose first cut sends the response the scoring takes, `sub_5E1410`) |

## `game/track_aiw.c`

| Port | Game | Note |
|---|---|---|
| `resolve_line` | `sub_432510` | Inside and outside lines as the game puts them (spec_safetycar 3.1, `sub_432510` as a landmark) |
| `track_line_move` | `sub_41E7A0` | The line adjustment's move of a point (spec_ai_physics 15, `sub_41E7A0` as a landmark; ai_lines.c line_smooth) |
|  | `sub_41E7A0` | The line adjustment's move (ai_lines.c line_smooth, `sub_41E7A0` as a landmark) |
| `wp_commit` | `sub_41CFE0` | … the game makes its table of number_waypoints entries (`sub_41CFE0`, 0x1CC bytes each) |
| `wp_finish` | `sub_41ACB0` | … pit side of each point of a pit lane (`sub_41ACB0`, at the end of the AIW's read, branch 1..pitlanes) |
|  | `sub_595920`, `sub_4840F0` | Lap distance and lap as the game has them (spec_safetycar 3.5.2, `sub_595920` and `sub_4840F0` as landmarks) |
| `parse_aiw` | `sub_4327A0` | … the cut margins make the steward's cut track limits (spec_penalites 3.2, `sub_4327A0` as a landmark) |
|  | `sub_41CFE0` | Two integers (`sub_41CFE0`, defaults 7 and 9) |
|  | `sub_4292C0`, `sub_42C020` | … line and on the way out of a stall (`sub_4292C0` event 4, `sub_42C020` state 19) |
|  | `sub_41CFE0` | The waypoint's speed event (`sub_41CFE0`) |
| `wp_box_out` | `sub_41AEE0`, `sub_4322E0` | ---------- The game's nearest waypoint (`sub_41AEE0` and `sub_4322E0`; spec_aides 7.8) |
|  | `sub_4322E0` | How far p lies out of waypoint w's box (`sub_4322E0`) |
| `track_pitlanes` | `sub_41B270` | … the grid slots' one-point branches start after them (grid number + pitlanes, `sub_41B270`) |
| `track_nearest_wp` | `sub_41AEE0` | The game's nearest waypoint to p (`sub_41AEE0`, spec_aides 7.8) |
|  | `sub_4322E0` | … falls, kept when the point lies in its box (`sub_4322E0`: past its widths, road or collision, along the segments past 0.51 of their length, 3 m off its plane) |
| `track_pit_side` | `sub_41ACB0` | … +0x68) of an AIW waypoint (`sub_41ACB0`) |

## `game/track_build.c`

| Port | Game | Note |
|---|---|---|
| `tri_append_mesh` | `sub_5DCE50` | … mesh's triangles in the order the game tests them (`sub_5DCE50`: the mesh's own list, GmtMesh.tris; the primitives' order when the file has none) |
| `adopt` | `sub_5ED490` | … in lots of its own, its sphere tested alone (`sub_5ED490` tests each mesh's) |

## `game/track_draw.c`

| Port | Game | Note |
|---|---|---|
| `visible_sides` | `sub_5ED490`, `sub_5EA6B0` | … meshes whose sphere meets its own, whatever their LOD (`sub_5ED490` puts them in the buckets itself, `sub_5EA6B0`) |
| `dyn_laws` | `sub_497010` | The ROTATE laws of one picture (spec_scene_reflets 4, `sub_497010`) |
| `draw_dyn` | `sub_5ED490` | … reflector mesh's sphere against its own, whatever the LOD (`sub_5ED490`) |
| `track_draw` | `sub_5ED490` | … its reflector meshes in the buckets itself, VisGroups untested (`sub_5ED490`) |
|  | `sub_5FF900` | … a view with Clear=True clears to its Color (spec_scene_reflets 8, `sub_5FF900`) |
|  | `sub_5CBE50` | … its own colour (`sub_5CBE50`: grey `0x808080`, black for a PLANAR one) |
|  | `sub_6017A0` | … pit windows) and no longer from bucket 5 on (`sub_6017A0`, spec_materiaux_textures 7) |

## `game/track_gdb.c`

| Port | Game | Note |
|---|---|---|
| `g_weather.tw` | `sub_5C26A0` | … both wetnesses, before OnPathWetness and OffPathWetness (`sub_5C26A0`'s order) |
| `track_weather_block` | `sub_5C26A0` | The names tried (`sub_5C26A0`) |
|  | `sub_5C26A0` | … 30, the starting value of the reader (`sub_5C26A0`) |
| `weather_key` | `sub_60D3A0` | … block's keys are its first ones of each name (`sub_60D3A0`) |
|  | `sub_5C26A0` | … after a step ends the chain of steps there (`sub_5C26A0`, chained at the block's choice) |
| `gdb_load` | `sub_60D3A0` | The game takes the first child of a name (`sub_60D3A0`, spec_circuits 9) |
|  | `sub_5C26A0` | Each session block is kept with its value (`sub_5C26A0` chooses among the blocks of a name) |
|  | `sub_48BD00` | The steward's road-course byte (`sub_48BD00`, spec_son 10.7) |
|  | `sub_483220` | ReversePitOrder (`sub_483220` as a landmark) |
| `ter_commit` | `sub_49A1E0`, `sub_499F90` | One [FEEDBACK] block (spec_circuits 3.2; `sub_49A1E0` / `sub_499F90` as landmarks) |
|  | `sub_49A1E0` | The block's own files (`sub_49A1E0`) |
| `ground_mesh` | `sub_5569B0` | A mesh of the ground (spec_sol_hat 2.1: every HATTarget mesh of the scene's instances, `sub_5569B0`) |
| `ground_load` | `sub_5572A0` | Always Rebuild HAT (PLR, `sub_5572A0`) |

## `game/track_ground.c`

| Port | Game | Note |
|---|---|---|
| `sg_far` | `sub_442DE0` | … x, y, z), double (`sub_442DE0` as a landmark) |
| `sg_mesh` | `sub_589310`, `sub_5893A0` | … grid's level of a mesh for the instance's box (`sub_589310`, `sub_5893A0`) |
|  | `sub_444640` | A fixed collision instance (`sub_444640`) |
| `sg_finish` | `sub_446060` | After the scene's meshes (`sub_446060`) |
| `ground_probe` | `sub_554130`, `sub_5541F0` | The game's ground probe (`sub_554130` and `sub_5541F0` as landmarks; spec_sol_hat 4) |
|  | `sub_554130` | … with any = 0 (the AI's wheels, the placements, the corners of the player's mesh: `sub_554130`) |
| `sg_inside` | `sub_5DC310` | … b - a)) as the game tests it (`sub_5DC310`, spec_contact 16.2.1) |
| `sg_meets` | `sub_445F70` | … centre p, radius rq) meets a fixed collision instance (`sub_445F70`) |
| `track_feelers_game` | `sub_446AE0` | The query's first cell (`sub_446AE0`) |
| `track_ground_any` | `sub_5541F0` | … the points of their lattice and under their contact (`sub_5541F0`; spec_sol_hat 4.3) |

## `game/track_groups.c`

| Port | Game | Note |
|---|---|---|
| `SCG_STORAGE` | `sub_5DF780`, `sub_5E8C70`, `sub_5CF470`, `sub_5CF650`, `sub_5CF7A0`, `sub_5CF8F0`, `sub_5CE060`, `sub_5C8470`, `sub_5CEDC0`, `sub_5CDE10`, `sub_5CDEF0`, `sub_5EAB50` | ---- Group= and GroupMethod (spec_scene_reflets 6; `sub_5DF780`, `sub_5E8C70`, `sub_5CF470`, `sub_5CF650`, `sub_5CF7A0`, `sub_5CF8F0`, `sub_5CE060`, `sub_5C8470`, `sub_5CEDC0`, `sub_5CDE10`, `sub_5CDEF0`, `sub_5EAB50`) |
| `ScnGroup.name` | `sub_5CDDA0` | upper case, 31 letters at most (`sub_5CDDA0`) |
| `scg_line` | `sub_5DF780` | A line of a Group= block (`sub_5DF780`) |
| `scg_search` | `sub_5D3370` | … the top level) as the game searches it (`sub_5D3370`) |
| `scg_resolve` | `sub_5E8C70` | The groups take their instances, lights, links and neighbours (`sub_5E8C70`, after the scene is read) |
|  | `sub_5D49D0` | The scene's lists (`sub_5D49D0`) |
| `scg_jacobi` | `sub_5C8470` | … matrix by Jacobi's rotations as the game does them (`sub_5C8470`: at most 50 sweeps, a threshold of sum / 45 in the first four, an off-diagonal element dropped from the sixth sweep when it no longer changes the diagonal; the rotations made from the identity, no sorting) |
| `scg_bound` | `sub_5CE060` | A group's bounds from its vertices (`sub_5CE060`) |
| `scg_current` | `sub_5CEDC0` | The current group for a camera (`sub_5CEDC0`) |
| `scg_view` | `sub_5EAB50` | The groups a view draws, and how many times (`sub_5EAB50`) |
| `rmap_resolve` | `sub_5ED800` | Its views' reach (`sub_5ED800`: far x sqrt(tan^2 fx/2 + tan^2 fy/2), the largest of its views) |
|  | `sub_5DF950` | no map (`sub_5DF950` makes one for a size above 0) |
|  | `sub_5D0D80` | … ub_5D0D80: "Texture %s is not power of 2 size", "Error creating reflection mapp … |
|  | `sub_5E0AF0`, `sub_5E0FF0`, `sub_5EA4F0` | … the block's read fails, so does the scene's (`sub_5E0AF0` stops, `sub_5E0FF0`, `sub_5EA4F0` "Error initializing scene file") |
|  | `sub_4900B0`, `sub_463B40` | … initializing scene file"), and the session's load stops there (`sub_4900B0` "CUBE error loading scene file", `sub_463B40`) |
|  | `sub_5ECFF0` | Its timer starts with it (`sub_5ECFF0`) |
| `rmap_render` | `sub_5ED490` | A mapper's map drawn now (`sub_5ED490`'s end) |
|  | `sub_5ED800` | … the axis looked along and the view's up (`sub_5ED800`'s angles) |
| `track_mappers_frame` | `sub_58D060` | WORLDREF has its car before the game's first picture (the cars are put on the track, `sub_58D060`, during the session's load) |
|  | `sub_5ECFF0`, `sub_5E4630`, `sub_5E4750` | … timer, started with the mapper at the scene's load (`sub_5ECFF0`; `sub_5E4630` / `sub_5E4750`) |
|  | `sub_58D060` | … the last display mode change to 0 or 2 (`sub_58D060`) |
|  | `sub_5ECD60`, `sub_5ED490` | The instance's place (`sub_5ECD60` keeps the instance; `sub_5ED490` takes its place) |
|  | `sub_58D060` | … track_mapper_follow gives WORLDREF its car's place (`sub_58D060`: the car whose display mode last became 0 or 2; 0: none) |
| `rmap_lot_in` | `sub_5ED490` | … 0 for the fixed scene) meets the mapper's (`sub_5ED490`) |
| `track_group_method` | `sub_43B2B0` | Dynamic) for the trackside cameras (`sub_43B2B0`) |
|  | `sub_43A4C0` | LinkSingle) for the car's cameras (`sub_43A4C0`) |

## `game/track_pits.c`

| Port | Game | Note |
|---|---|---|
| `girls_load` | `sub_485650` | The grid hostesses' models (`sub_485650`, spec_mods_seuls 8) |
| `track_grid_sign_map` | `sub_5BDDC0` | … ub_5BDDC0 on the signs' global materials: the first of the names found (the tra … |

## `game/track_scn.c`

| Port | Game | Note |
|---|---|---|
| `Frame.mainview` | `sub_5CC420` | a View= block named MAINVIEW (the game finds its main view by that name, `sub_5CC420`) |
| `sinst_place` | `sub_5D4A10` | … its first mesh's origin as its load posed it (`sub_5D4A10`) |
| `ypr_rows` | `sub_5C7EC0` | The game's yaw-pitch-roll turn (`sub_5C7EC0`, row vectors: v' = v Rz(z) Rx(x) Ry(y)) |
| `rotate_spec` | `sub_4971E0` | … from its name, read as the game reads it (spec_scene_reflets 4, `sub_4971E0`) |
| `reflect_plane` | `sub_5E9100` | … a, b, c, d) (`sub_5E9100`) |
| `scn_closing` | `sub_5DE5A0`, `sub_5DD7A0` | The game's closing line of a scene file (`sub_5DE5A0`, `sub_5DD7A0`; spec_petits_systemes 7.2) |
| `scn_meshfile_lines` | `sub_5DFC10` | The game's total before it reads the scene (`sub_5DFC10`) |
| `trigger_close` | `sub_48BD00`, `sub_444640` | … without case) is a timing trigger, whatever its lines (`sub_48BD00` finds the five by name, `sub_444640` leaves them out of the fixed collision and puts them in the search grid as triggers, spec_collisions_joueur 3.1, 26) |
|  | `sub_5DD440` | LOD, is a trigger plane the cars' segments cut (`sub_5DD440`) |
| `parse_scn_text` | `sub_5DF950` | … mapper's reader takes these lines for its Reflector= ones (`sub_5DF950`) |
|  | `sub_5DF780`, `sub_5DF950` | … its lines name instances, they make none (`sub_5DF780`, `sub_5DF950`) |
|  | `sub_43A380` | The rear view exists only with this view (`sub_43A380` looks for REARVIEW; spec_retros_cockpit 1.8) |
|  | `sub_5DF780` | … the scene's group, in the order of the blocks (`sub_5DF780`) |
|  | `sub_5DEA20` | … the game's defaults (`sub_5DEA20`) |
|  | `sub_5E0AF0` | … ub_5E0AF0: DYNAMIC on 7 letters, LINKSINGLE on 10; … |
|  | `sub_5DE600`, `sub_5FF900` | Clear and Color (spec_scene_reflets 8, `sub_5DE600`, `sub_5FF900`) |
|  | `sub_5DE600` | The view MAINVIEW's ClipPlanes, its block's last such line (`sub_5DE600`) |
|  | `sub_475FD0`, `sub_434370` | Init puts into every vehicle camera (`sub_475FD0`, `sub_434370`; spec_reglages 4.1) |
|  | `sub_5DFD30` | Moveable, Stamp, Billboard (`sub_5DFD30`) |
|  | `sub_5D3620` | … the Stamp is tested first (`sub_5D3620`) |
|  | `sub_5DFD30` | Render= on an instance's own line (`sub_5DFD30`, its branch of the lines without MeshFile) |
|  | `sub_5E6F00` | … whose instance has the flag fails the view's test (`sub_5E6F00` reads it through the mesh's instance, +0x15C) |
|  | `sub_5D2FC0` | … children are instances of their own and stay drawn (`sub_5D2FC0` hides "the instance alone" by the same flag, spec_ciel 3.2) |
|  | `sub_5D3040`, `sub_5E9100` | An instance's ReflectPlane is its own and the scene's (`sub_5D3040`, `sub_5E9100`) |
|  | `sub_444640`, `sub_5DD440` | … trigger's every CollTarget mesh is tested whatever its first (`sub_444640`, `sub_5DD440`) |
|  | `sub_5DFD30` | The instance's CollTarget bit (`sub_5DFD30`) |
|  | `sub_48BD00` | … so does the HELICOPTER instance's (`sub_48BD00`) |
|  | `sub_5D4A10` | … the instance at the GMT's own pivot and turn (`sub_5D4A10`) |
|  | `sub_5DD440` | … every CollTarget mesh of the instance, whatever its LOD (`sub_5DD440`, spec_collisions_joueur 25.3) |
|  | `sub_5DF950` | … of the Reflector lines goes on past this block (`sub_5DF950`) |

## `game/track_sky.c`

| Port | Game | Note |
|---|---|---|
| `sky_find` | `sub_5D3370` | The game's search by name (`sub_5D3370` as a landmark) |
| `sky_loaded` | `sub_5C2F80` | The end of the load (`sub_5C2F80` as a landmark) |
| `track_cloud_maps_set` | `sub_5C1BB0`, `sub_5C19F0` | A replay's clouds' maps (class 1, sub-type 5 -> `sub_5C1BB0` -> `sub_5C19F0`) |
| `logo_material` | `sub_483920`, `sub_483640` | The pit stalls' team logos (`sub_483920`, `sub_483640`; spec_mods_seuls 9) |
| `track_cloud_maps` | `sub_5C19F0` | … other names swap the WCCLOUD materials' maps at once (`sub_5C19F0`) |

## `game/track_textures.c`

| Port | Game | Note |
|---|---|---|
| `lamps_prepare` | `sub_487BF0`, `sub_48BD00` | … steward's lamps of the scene, from its instances' names (`sub_487BF0`: every instance whose name holds "CautionLight", its glow "CAUTIONGLOW" followed by what comes after it; `sub_48BD00`: PITLIGHTIN and PITGLOWIN) |
| `banim_make` | `sub_482CF0` | … a lamp's stopped at image 0 (`sub_482CF0`) |
| `banim_images` | `sub_5D1B20` | The textures of an animated material's base stage, its files 00 to frames - 1 loaded as the game loads them (`sub_5D1B20`: one texture per image, `%.2d` numbering, the stage's settings; spec_circuits 11.0) |
| `stage_image` | `sub_5D1B20` | … the game creates every image of an animated stage with its stage's settings (`sub_5D1B20`) |
| `base_file` | `sub_5D1B20` | … two digits at least, as the game names an animated stage's images (`sub_5D1B20`: `%.2d`, `.DDS` then the map's own extension) |
| `banim_drawn` | `sub_5EAA40`, `sub_5D1400` | … its animation steps when its clock is due (`sub_5EAA40` then `sub_5D1400`) |
| `lamps_apply` | `sub_487B50` | The steward's states (`sub_487B50`) |
| `track_texture` | `sub_49BD00` | … the scene's maps, unless its Pixel line says NoReduceDetail (the stage flag 0x1, `sub_49BD00`; spec_materiaux_textures 4) |
|  | `sub_49BD00` | NoReduceDetail is the stage flag 0x1 (`sub_49BD00`) |
| `track_caution_lights` | `sub_487D30`, `sub_489470` | The steward's lamps (spec_circuits 11.2; `sub_487D30`, `sub_489470` as landmarks) |

## `game/ui.c`, `game/ui.h`

| Port | Game | Note |
|---|---|---|
| `FontSheet` | `sub_5E3370`, `sub_5E30F0` | A menu font is an ISI bitmap font sheet (`sub_5E3370`, `sub_5E30F0`; PORTING "Fonts of the menus (ISI bitmap)") |
| `ui_menu_to_px` | `sub_4DE920` | … pixel as the game places a 2D line's ends (`sub_4DE920`) |
| `ui_line_px` | `sub_4C5790`, `sub_510480` | … thick, as the game's 2D line list draws it (`sub_4C5790`, `sub_510480`) |
| `glyph_index` | `sub_5E2E70`, `sub_5E2980` | The game's fonts take no code page (`sub_5E2E70`, `sub_5E2980`; spec_langue 3.1) |
| `load_sheet` | `sub_5E3370`, `sub_5E30F0` | The game's reading of a font sheet (`sub_5E3370` for 32-bit texels, `sub_5E30F0` for 16-bit ones) |
| `glyph_uv` | `sub_5E3370` | … the grid line, cell - 1 wide and high (`sub_5E3370`) |
| `sheet_draw` | `sub_5E2980` | … its cell - 1 texels, set at the pen (`sub_5E2980`) |
| `ui_text_place` | `sub_513260` | … ub_513260: centred both ways, whatever the box's height. |
|  | `sub_513320` | … ub_513320 (left) and `sub_5133C0` (right): centred vertically only in a box talle … |
|  | `sub_5133C0` | … ub_513320 (left) and `sub_5133C0` (right): centred vertically only in a box taller than the line. |
|  | `sub_513320`, `sub_5133C0`, `sub_513260` | … .y1 (`sub_513320` 'l', `sub_5133C0` 'r', `sub_513260` 'c'; whole units, C divisions) |
| `ui_caption_text` | `sub_4FDED0` | … lower than its text is set again around it (`sub_4FDED0`, each frame, the widget keeping the new rectangle) |
|  | `sub_4FDED0` | A text widget's caption (Generic_Text_Align_* and the classes built on it, APP_TextValue_*: `sub_4FDED0`) |
| `ui_surface_part` | `sub_506C20` | … of a picture as the game's widgets draw one (`sub_506C20`, a slider's bar up to its thumb) |
| `ui_text_height` | `sub_5E2E70` | The game's measured height of a line (`sub_5E2E70`) |
| `ui_text_measure` | `sub_511EC0`, `sub_5E2E70` | A menu text measured as the game measures it (`sub_511EC0` -> `sub_5E2E70`) |
| `ui_caption_button` | `sub_4FD4C0` | A button's caption (Generic_Button_Normal and the classes built on it: `sub_4FD4C0`) |

## `game/uikeys.c`, `game/uikeys.h`

| Port | Game | Note |
|---|---|---|
| `repeat_times` | `sub_4A5920`, `sub_4EEFD0`, `sub_4EF050` | The queue's repeat (`sub_4A5920` reads it; `sub_4EEFD0` sets it from the player file's Key Repeat Rate at each frame of the menus without a text box holding the keyboard, `sub_4EF050`) |
| `uikeys_char` | `sub_4AE090` | … are in the code page 850 of its fonts (`sub_4AE090`: the Italian "£" 0x9C, "ì" 0x8D; spec_langue 3.2) |

## `game/upfile.c`, `game/upfile.h`

| Port | Game | Note |
|---|---|---|
| `up_game_line` | `sub_60AE60` | … of the upgrade file leaves it before comparing it (`sub_60AE60`) |
| `up_game_pair` | `sub_60B1B0` | "Key=value" as the game's reader matches it (`sub_60B1B0`) |
| `up_game_num` | `sub_60B3B0`, `sub_60B4C0`, `sub_60B240` | A number of the key (`sub_60B3B0`, `sub_60B4C0`, `sub_60B240`) |
| `upfile_load` | `sub_5863E0` | … with its "Type=level" lines up to the same end (`sub_5863E0`: the first number of the value) |
|  | `sub_5863E0` | "Type=level" (`sub_5863E0`) |
|  | `sub_60D050` | … each line appended (`sub_60D050`) |
| `upfile.h` | `sub_586E20` | … its VEH's Upgrades=) as the game's reader takes it (`sub_586E20`; spec_son 19.1, spec_physique_inventaire 3.3) |
| `UP_TYPE_LEVELS` | `sub_585640` | levels of a type the upgrade code can hold (`sub_585640`: "Only 64 levels allowed") |
| `upfile_code_bits` | `sub_585CE0`, `sub_5866F0` | The upgrade code (`sub_585CE0` packs it, `sub_5866F0` unpacks it) |
|  | `sub_585640` | … level in as many bits as its levels need (`sub_585640`: 1 bit under 3 levels, 2 under 5, 3 under 9, 4 under 17, 5 under 33, else 6) |

## `game/vfx.c`, `game/vfx.h`

| Port | Game | Note |
|---|---|---|
| `due` | `sub_49DB30` | … its spacing either way, or the horizontal distance did (`sub_49DB30` as a landmark) |
| `code_axis` | `sub_490C90` | The game's coding of a velocity on 32 bits (`sub_490C90` as a landmark) |
| `compact_send` | `sub_594EB0` | The state's sending (`sub_594EB0` as a landmark) |
| `vfx_pass` | `sub_59B9E0`, `sub_577A50` | The game's order (`sub_59B9E0`, `sub_577A50` as landmarks) |
| `vfx_backfire_frame` | `sub_5D0950` | Set only when the material has that image (`sub_5D0950`) |

## `game/vidstats.c`, `game/vidstats.h`

| Port | Game | Note |
|---|---|---|
| `g_vs.made` | `sub_48D840` | The counter (`sub_48D840`) |
| `set_mode` | `sub_48D990` | The counter's mode (`sub_48D990`) |
| `make_font` | `sub_5E2160` | The font's texture (`sub_5E2160`) |
| `draw_text` | `sub_5E3FF0` | The text (`sub_5E3FF0` with the place in pixels) |
| `gauge` | `sub_602890`, `sub_5FF5E0` | The gauge (`sub_602890`, `sub_5FF5E0`) |
| `vidstats_frame` | `sub_48DA40` | The counter (`sub_48DA40`) |
| `vidstats.h` | `sub_48D840`, `sub_48D990`, `sub_48DA40`, `sub_48F620`, `sub_602890`, `sub_5FF5E0` | * The game's frame counter and texture memory gauge (spec_affichage_restes 5; `sub_48D840`, `sub_48D990`, `sub_48DA40`, * `sub_48F620`, `sub_602890`, `sub_5FF5E0` as landmarks) |

## `game/weather.c`, `game/weather.h`

| Port | Game | Note |
|---|---|---|
| `om24` | `sub_5C3C80`, `sub_5C3730` | … run outside the game's world pass, from its frame (`sub_5C3C80` -> `sub_5C3730`) |
| `clouds_rain` | `sub_5C2020` | Clouds and rain of the conditions (`sub_5C2020`) |
| `steps_at` | `sub_5C3730` | … t and the next, the last one's after it (`sub_5C3730`, at 24 bits: float arithmetic) |
|  | `sub_5C6860` | … so that an earlier time takes the first two (the 30 updates before the start, from -300 s, `sub_5C6860`) |
| `update` | `sub_5C3730` | One update (`sub_5C3730`, spec 6.3) |
| `weather_restart` | `sub_5C6860` | 4 or 5 without a block (`sub_5C6860` falls to the modes' switch, whose default is 0.30) |
|  | `sub_5C3730` | … 30, which the mode's interpolation of the steps keeps (`sub_5C3730`) |
|  | `sub_5C6860` | … the start's plus t, not taken modulo the day (`sub_5C6860`) |
| `weather_t24` | `sub_5C3C80` | … its hour as the game's frame works them out (`sub_5C3C80`, at 24 bits) |
| `weather_frame` | `sub_5C3C80` | … ub_5C3C80: the countdown less the frame's time; … |
| `round_fpu` | `sub_5C1D20`, `sub_5C23A0`, `sub_5C2470`, `sub_5C3C80` | ---- the replay's weather (spec_replay 10.6; `sub_5C1D20`, `sub_5C23A0`, `sub_5C2470`, `sub_5C3C80` in a playback) |
| `weather_net_state` | `sub_5C2470` | The server's state on a multiplayer client (spec_multijoueur 9.1; the game's class 1 subtype 4 applied live by `sub_5C2470`) |
| `weather_day_seconds` | `sub_5C3C80` | … as the game's frame keeps it at each frame (`sub_5C3C80`: the weather's +100, a float of 24 bits) |
| `weather_random_text` | `sub_5C39C0` | The file (`sub_5C39C0`) |
| `weather_text_block` | `sub_60D3A0` | The first child of a name only (`sub_60D3A0`, spec_circuits 9) |
| `weather_pack` | `sub_5C1D20` | … the state as the game records it (class 1, sub-type 4, `sub_5C1D20`) |
|  | `sub_5C2470` | … such a state played back from a file (`sub_5C2470`) |
|  | `sub_5C3C80` | … a playback's frame (`sub_5C3C80` without its update) |
| `weather_class_of` | `sub_5C2150` | The class of conditions c (spec_meteo 7.3, `sub_5C2150`) |

## `game/weather_fx.c`, `game/weather_fx.h`

| Port | Game | Note |
|---|---|---|
| `wfx_monitor_text` | `sub_4E03B0`, `sub_4E0450` | The game's texts (`sub_4E03B0`, `sub_4E0450`) |
| `mode4_make` | `sub_5C6860` | … txt (`sub_5C6860`: "%sweather.txt" with the log folder, the one of trace.txt and results.xml) |

## `game/wiperfile.c`, `game/wiperfile.h`

| Port | Game | Note |
|---|---|---|
| `wiper_cockpit_edit` | `sub_5641F0` | … cockpit info with the game's keys of the blades (WiperAngles and WiperRates, radians and radians a second, a pair per blade in the order left, "fight", rear: `sub_5641F0`) |



## `platforms/pc/shared/orf_config.c`, `platforms/pc/shared/orf_config.h`

| Port | Game | Note |
|---|---|---|
| `k_lines` | `sub_495250` | At its start (`sub_495250`, called by WinMain before anything else, and again at each mod's load) |
|  | `sub_4941E0`, `sub_493780` | … writes one with the values it holds, its defaults (`sub_4941E0`, the defaults of the configuration's constructor `sub_493780`) |



## `platforms/pc/shared/orf_vidmode.c`, `platforms/pc/shared/orf_vidmode.h`

| Port | Game | Note |
|---|---|---|
| `orf_vidmode.h` | `sub_5EFFB0`, `sub_48E5E0`, `sub_5EF0C0` | Written from the spec's prose (`sub_5EFFB0`, `sub_48E5E0`, `sub_5EF0C0` as landmarks) |

## `platforms/pc/src/platform/plat_pc.c`

| Port | Game | Note |
|---|---|---|
| `g_instance` | `sub_4668D0` | One rFactor at a time, as the game (OSMan::Enter, `sub_4668D0`; spec_finitions_pc 2.1) |
| `single_instance` | `sub_4EFDE0` | … exe, which takes no named mutex at all (its start, `sub_4EFDE0`'s program, opens no rFactor_APP_MUTEX_; its CreateMutexA calls are the unnamed locks of its threads) |
| `process_words` | `sub_4661E0` | The game's words for the process (WinMain, `sub_4661E0`) |

## `platforms/pc/src/platform/plat_pc_dinput.c`

| Port | Game | Note |
|---|---|---|
| `k_axis_ofs` | `sub_4A8140`, `sub_4A5920` | … refused, acquired again at once after a failed read (`sub_4A8140`, `sub_4A5920`) |
| `LIST_MAX` | `sub_4B3D70` | ---- opening the slots (HWInput::Setup, `sub_4B3D70`) |
| `actuator_cb` | `sub_4A5580` | The game's list of a device's actuators (`sub_4A5580`, EnumObjects on its axes) |
| `slot_describe` | `sub_4A82D0` | What the game reads of an opened device (`sub_4A82D0`) |
| `pc_joy_test_command` | `sub_4BC3B0` | The game's re-enumeration (`sub_4BC3B0`: the effects freed, the devices listed again, the effects made again) |
| `dev_read` | `sub_4A80B0`, `sub_4A5F70` | ---- reading, once a frame (`sub_4A80B0`, `sub_4A5F70`) |
| `plat_joy_sample` | `sub_4AB950`, `sub_4A7CE0`, `sub_4A5F70` | The input thread's sample (Fixed Rate Inputs, `sub_4AB950` -> `sub_4A7CE0` -> `sub_4A5F70`) |
| `FX_MAX` | `sub_4A84F0`, `sub_4AA060` | ---- force feedback (`sub_4A84F0`, `sub_4AA060`; spec_pc_entrees 5) |
| `fx_params` | `sub_4A84F0` | DIEFFECT of an effect as the game fills it (`sub_4A84F0`) |
| `plat_ffb_device` | `sub_4A84F0` | The first effect on a device (`sub_4A84F0`) |
| `plat_ffb_actuators` | `sub_4AA060` | The pause (`sub_4AA060`) |
| `plat_ffb_leds` | `sub_4A4B90` | The G27's rev lights (`sub_4A4B90`) |
| `kbd_open` | `sub_4A8140` | The game's rule (`sub_4A8140`; spec_finitions_pc 2.4) |
|  | `byte_AAD7A8` | … when the flags' 1 differs from the game's WindowedMode (Config.ini, the kind of its window: `byte_AAD7A8`) |
| `pc_joy_window` | `sub_463840` | The game opens its devices once its window exists (HWInput::Setup after VidMan::Enter, `sub_463840`) |
| `pc_kbd_read` | `sub_4A5920` | Acquired again at once (`sub_4A5920`) |

## `platforms/pc/src/platform/plat_pc_input.c`

| Port | Game | Note |
|---|---|---|
| `plat_cursor_load_exe` | `sub_4A7A40` | … the game takes with LoadCursor from its own module (`sub_4A7A40`) |

## `platforms/pc/src/vulkan/vk_core.c`

| Port | Game | Note |
|---|---|---|
| `vk_core_lost` | `sub_5FF150` | … game, under Direct3D 9, meets it at its presentation (`sub_5FF150`, spec_finitions_pc 6.3) |
