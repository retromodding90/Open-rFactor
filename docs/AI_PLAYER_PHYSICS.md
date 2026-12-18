# AI cars on the player's physics (the port choice `~AI Player Physics`)

*Written by Martino Cesaratto (hotak92), who offered it to the project in
[discussion #10](https://github.com/retromodding90/Open-rFactor/discussions/10), with the AI's plugin point
([AI_PLUGIN.md](AI_PLUGIN.md)); part of the engine since 0.8.2, MPL-2.0 like the rest of it.*

rFactor 1 moves its AI cars with a model of their own: one body on four wheels, the AI tyre, 2 or 3 passes of 1/80 s in
each tick of 1/40 s (the AI object, `physics_ai.c`). The human player's car runs on the full model: the multibody car of
its PM file, the player's tyre, steps of 1/360 s (`physics_multibody.c`). This page is about a choice of the port, not
of the game: with `~AI Player Physics` at 1 every AI car of the field runs on the human's model, each with a model of
its own, at the human's 360 Hz. It is off by default (the project author's decision of 18 December 2026): on the PC
the launcher's switch turns it on, the Vita never runs it; online the server decides for its session (section "The
choice"); at 0 nothing changes: the simulation is the game's to the byte (section "Off: the game's, to the byte").

## What it does

| | The AI object (the game's, the default; always the Vita's) | `~AI Player Physics` at 1 (the launcher's switch ticked) |
|---|---|---|
| model | one body, the AI suspension and tyre | the multibody model of the car's own PM, built from its own vehicle and setup (`mb_setup`) |
| step | 1/80 s (`AIMinPassesPerTick`), on the steps' workers | 1/360 s, the human's: 360 steps a second of physics time, on the steps' thread, in the game's order (section "How a car is stepped") |
| tyre and grip | the AI tyre, the track's `AIDryGrip` / `AIWetGrip`, the driver's skill | the player's tyre (`tyre_eval`), the human's grip: no AI grip key acts on its body |
| gearbox | the object's own box, the controller's gear requests | the player's automatic box with the auto clutch, Auto Lift and Auto Blip shifts the forward gears (the controller still asks first from neutral, neutral and reverse); the vehicle's own HDV (`SemiAutomatic`, shift times, lift and blip) does the rest. A car an external plugin shifts has these step aside for it ([AI_PLUGIN.md](AI_PLUGIN.md), "The controls") |
| controller | the stock AI | the stock AI, planning on the player's tyre: its tables, its speed profile, its ground and its compounds' grips from the player's tyre (section "The controller plans on the player's tyre") |
| damage | the AI's | the player's mechanical model (wheels off, bends, wings, parts), spared as an AI car's (`g_ai_spared`); no dents drawn, nothing in the human's Incident stream |
| wetness | the path's (`w_on`) | the path's, as the AI's (not the human's lateral table) |

The safety car stays on the AI object (it is set up mid-race and parked most of the time). A car whose PM the model
cannot run stays on the AI object too; the journal says which (below).

The car is, to the physics, a car of the human's kind that is not the human's: `Car.ai_body` 0, `Car.mb` 1, and two
new fields, `mb_id` (its model: 1 the human's, 2 and above one of the AI cars') and `ai_full` (1). Everything that is
the human's alone (force feedback, the pad, the Starter key and its message, the pit limiter's button, Launch Control,
ArcadeSupport's hold, the driving aids, the Incident stream) keeps to the human's car.

## The choice

`~AI Player Physics` (port.h; `rfvita_options.ini` / the PC's options): 0 the game's (the default on both machines,
`game/port.c`), 1 on. The launcher shows it on its Advanced page, card "The AI": the switch "AI on the player's physics
(Martino Cesaratto)"; unticked (the default), the original game's AI. Ticked, the launcher writes `~AI Player Physics=1`
into the copy's `rfpc.ini`; unticked it takes the line out (a choice at the table's value is never written).

- Read at each session's start (`race.c` `start_field`), written into each car as it is planted (`ai_field.c`
  `plant`); nothing is read per tick.
- **Online, the server decides** (the author's words of 17 December 2026; protocol 26; docs/MULTIPLAYER.md, "The AI the
  server chooses"): the server, the host who plays or the dedicated server (its own profile's `rfvita_options.ini`, the
  launcher's Dedicated page; without a line there the machine's value, 0 by default), takes its own value for its
  session when it opens, and every machine of the session runs with it whatever its own, so two players never differ by
  it. The server drives the AI cars; a machine never steps a car it shows (another machine's): it stays on the AI's
  object, posed by the states it receives. A car taken over in motion (a departed driver's car the AI holds, the field
  of a server taken over) is made again on the player's model at its pose; a server taken over (`~Host Migration`) goes
  on with the session's choice. The server list and the chat box at the join say it ("AI: on the player's physics", "AI:
  original").
- **Not on the Vita**: off whatever its value (cost, below).
- The test word `aiphysics=1` in `autotest.txt` sets it for a run, as `workers=N` sets the workers.

The journal says it, every 30 lines of the test log and at the program's end, only when the choice made a model:
`ai physics: N cars on the player's model; models made M, freed F` (and the first PM refused, if any). The models of a
session are freed at its end, whichever way it ends, so a run that leaves its last session through the menus ends with
M = F. A run cut short by `QuitAfter` (the PC's frame limit) leaves through `plat_exit` inside its session, as the game
leaves every other allocation, and the last session's models are not freed: its last line shows them (for example
`models made 15, freed 12` with three cars).

## How a car is stepped

Each car on the player's model has its own `MbCar` (`physics_ai_full.c` makes it at the planting, frees it where the
bot's state goes: `ai_reset`, a car planted again, the safety car's bot). The human's model `g_mb` stays where it is
and as it is; every function of the model takes the model of the car it is given (`mb_of`).

The engine steps the car where it stepped its AI object: in the stock AI's pass, which runs once per tick of 1/40 s,
the stock controller's own rate of decision. Each call of that pass covers the tick's 1/40 s, and it is split as an AI
body's, so the game's general pass is unchanged (`ai_tick.c` needs no change):

1. `phys_step_ai_move`: the car's steps of 1/360 s over the call's length, 9 of them (`integrate`, its third mode); its
   collision pass waits.
2. `phys_ai_pass`: at its turn in the game's order, its collision pass and the end of its call.

The call is only where the engine runs the steps. The car's physics is one step of 1/360 s after the other, its clock
1/360 s further at each and running on from one call to the next (only its collision pass waits for the call's end, as
the human's comes after every 9th of his steps); what reads it step by step (the step hook, below) sees 360 steps a
second of physics time.

A car parked (engine stopped, brake at 1, nothing since its last call, at rest) takes no step, as the AI object
sleeps, and its clock stands still: a field in its garages costs nothing.

These calls run inside the human's call (the general pass, every 9th step of the human's car). What the human's call
keeps in the physics' globals and a nested call would rewrite (the aid levels, the gearbox's profile of the call, the
human's Repeat Shifts, Hold Clutch On Start, Pitcrew Push and Auto Reverse, the brake wear's factor, the instant of
the human's collision pass, the player's tyre lanes) is kept when the AI's pass begins and put back when it ends
(`full_keep`, `full_restore`). With the choice off the pass touches none of it and the same values go back.

## The step hook (for an external driver)

`phys_set_step_hook` (physics.h) sets one hook, called at each step of 1/360 s of every car on the player's model, on
the steps' thread, the car loaded:

```c
typedef struct PhysStepHook {
    void (*before)(void *ctx, int id, PhysInput *in, double t); /* the controls of this step */
    void (*after)(void *ctx, int id, double t);                 /* the step done: read only */
    void *ctx;
    int (*aids)(void *ctx, int id); /* what the driver takes over for a car: PHYS_TAKE_CMD/GEAR/CLUTCH, 0 none */
} PhysStepHook;
void phys_set_step_hook(const PhysStepHook *hook); /* 0 clears it */
int phys_full_id(const void *car);                 /* the id of a car's saved state */
```

- `before` gets a copy of the call's commands to change: `steer` (-1 to 1 of the AI's lock), `throttle`, `brake`
  (0 to 1), `handbrake`, `clutch` (the Clutch In pedal) and the direct gear (`direct_on`, `direct`). A hook that
  changes nothing changes nothing. The copy's `select_gear` is the stock controller's gear request as this step takes
  it: the call's request at the call's first step, `PHYS_NO_GEAR` at the others (they consume none).
- `after` is a read-only moment: the `phys_*` readers of the loaded car read the car at the step's end.
- `aids` says what the driver takes over for a car (`PHYS_TAKE_*`, physics.h), asked at its call's start (the aid
  levels, `aids_read`) and at each step (the command path): `CMD` the car's commands are the driver's (the step reads
  its copy as the player's commands), `GEAR` it asks the gears (the automatic box, Auto Lift and Auto Blip step aside,
  the auto clutch stays), `CLUTCH` it works the clutch too (the auto clutch steps aside). 0: the car keeps the aids of
  an AI car on the player's model; NULL: no driver takes any. The latch is the driver's to keep (the plugin point holds
  it per car, its last control answer's); the physics only reads it.
- **The gears are the driver's alone while it holds `GEAR`.** The call's request (the port's test words', the stock
  controller's `select_gear`) goes with the call's first step, and is then left out: the stock controller's gear never
  overrides the driver's direct gear, a gear of the driver's that it asks again included (a repeated direct gear is no
  new request, and needs no stock one beside it).
- **The latch is each step's.** The gearbox's aids of a step (`aids_pass`: the shift mode, the auto clutch, Auto Lift
  and Auto Blip) are the automatic ones of an AI car on the player's model less the latch of that step, read after the
  hook's `before`: a driver that takes the gears or gives them back within a call, or fails in it, has the box step
  aside or return at that step, the call's own steps still to run included. The aid levels of the call (`g_aid`: the
  weight the aids put in the tank) stay those of its start.
- `id` is the car's model id (above 1, never 0 for such a car; `phys_full_id` gives it from a bot's saved state); `t`
  the car's physics clock in seconds, at the step's start before and at its end after. It goes 1/360 s further at each
  step and stands still while the car takes none, and its zero is the car's own, not the session's: a driver counts
  the car's steps and its physics time from the first step it sees, and does what it does more slowly at whole
  dividers of those 360 steps a second. The 9 steps of one call are no unit of the hook: it is called once a step.
- The hook allocates nothing, draws nothing and touches only the car it is given: the simulation stays the same byte
  for byte whatever the thread count. Without a hook (the default) nothing is called.
- **Its user: the AI's plugin point** ([AI_PLUGIN.md](AI_PLUGIN.md), "The steps"). A plugin the player names in his
  profile and that asks for the steps or the controls has the hook set for a session run with this choice on: it
  receives each car's state after each of its steps, numbered by the car's steps from its first of the session and
  stamped with its physics time (360 a second), and a plugin that asks for the controls gives them before each step
  ([AI_PLUGIN.md](AI_PLUGIN.md), "The controls"), the `aids` latch stepping the automatic aids aside for a car it
  shifts. Without this choice a plugin receives no steps and gives no controls (it is told the sessions and their cars
  only).

## The controller plans on the player's tyre

The car runs the player's tyre, so its controller plans with it, as the stock AI plans with the tyre its object runs:
every grip the controller plans with is taken from the player's tyre of the car, in the AI tables' own shapes and
units. Nothing is measured or fitted: each quantity is the player's tyre's own formula (`tyre_eval`), read from the
same TBC keys.

| What the controller plans with | The AI tyre's (the game's) | On the player's model |
|---|---|---|
| the tables' force of a wheel at load F (`ai_phi`, `physics_ai_caps.c`): braking (A), lateral (B, C) and drive (D) by load | F x the AI load cubic on the mean of `LoadSensLat` and `LoadSensLong` x `AIGripMult` x the mean of `DryLatLong` x the once-a-second factor x the strength | F x the wheel's own load cubic of the axis (`tyre_consts`: `LoadSensLat` for B and C, `LoadSensLong` for A and D) x (`DryLatLong` - w (`DryLatLong` - `WetLatLong`)) of the axis x the wheel's grip Phi (temperature, pressure and wear, `tyre_after`) x the strength (`pl_phi`) |
| the load transfers' estimate in the same tables | one sum for the pitch and the roll | the longitudinal sum for the pitch, the lateral one to start the roll |
| the wetness w the grips are planned at | the path's, or `~Dry Line`'s line wetness, once a second (`phys_ai_second`) | the same rule, the same instant (kept in `Wheel.ai_wet`) |
| the ground under each waypoint (`geo_grip`, `ai_perf.c`) | 0.65 x the material's `Dry` + 0.35 | the material's `Dry` - w (`Dry` - `Wet`), the player's `ground_grip` |
| `~Slicks In The Wet`'s factor of the tables (`phys_ai_slick_tables`) | `AIGripMult` x the grips | the grips, without `AIGripMult` |
| the compounds' grips of `~AI Weather Tyre Stops` (`phys_compound_ai_grip`, `phys_compound_slick_grip`) | `AIGripMult` x the means of `DryLatLong` and `WetLatLong` | the means, without `AIGripMult` |
| the brake's ceiling (`phys_ai_brake_max`) | the AI tyre's force ceiling of the last pass | the player's tyre's force ceiling of the last step (`Wheel.fmax`) |

- **The vehicle's tables and speed profile** (built once a session from the vehicle's template, before any car of it is
  planted) are on the player's tyre too: the AI builds them with `phys_ai_plan_player` on, the tyre new and at its
  optimum (Phi 1) and dry, as the AI tyre's start from a factor of 1. Each car then builds its own every 5.5 + 2r s, as
  the game's, from its own tyre's state. Brake Help's profile (the human's aid) and the safety car's vehicle stay the
  AI tyre's.
- **What stays the stock design's**: the strength S (the track's `WorstAdjust` / `MidAdjust` / `BestAdjust` by the AI
  Driver Strength) multiplies the planned grip as it multiplies the AI tables; the vehicle's usage fractions
  (`AIPerfUsage`: Brake_Power 0.98 on the decelerations, Brake_Grip 0.9725 on A, Corner_Grip 0.97 on B and C, by
  default) and the game's 0.97 on D are applied on top, unchanged. The body is at the player's grip whatever the strength: below 1 the
  controller plans under what its car can do.
- **Not the AI's keys**: `AIGripMult` and the track's `AIDryGrip` / `AIWetGrip` act on nothing of such a car, body or
  plan.
- **The speed factor** `SpeedEffects[0]` (S0 / (S0 + V)) and the decelerations of the brakes and the engine
  (`phys_ai_brake_power`, no tyre) were already the same keys for both and are unchanged.

## What the stock controller reads

The stock controller reads each wheel's grip to drive: its slip reaction (the throttle times the front grip squared,
and the ceiling that follows it), its spin recovery and its gear rule (`phys_wheel_grip`, `ai_reactions.c`). On the AI
tyre that grip is a grip fraction: 1 up to the tyre's peak slip, the peak slip over the slip past it (spec_ai_physics
2.4). The player's tyre keeps another quantity under the same name, its g: the secant over the initial slope (spec_pneu_joueur
3.9), which the player's ABS, traction control and automatic box read, 0.91 to 0.95 at a small slip and about 0.6 at
the peak, well under 1 before the tyre gives anything up. Read as the AI's, it had the controller cut the throttle on
every straight: at Montreal with the 2007 BMW the slip reaction held the throttle at 0.65 to 0.83 at full speed (15
December 2026, the first four AI cars every 0.1 s).

A car on the player's model therefore answers the controller with the AI's own measure from its player's tyre: the
grip fraction of its use, the combined slip over the peak slip of its tyre file (`ai_grip_fraction` of
`Wheel.tyre_use`, `ai_wheel_grip`, `physics_internal.h`), the same rule the AI tyre applies. Its own g is unchanged,
for its aids and for a plugin's state (`grip_used`).

## The pedals held at the tyres' peak

The controller decides its pedals once a tick (1/40 s) for a tyre that keeps its peak force past the peak: on the AI
tyre a locked or spinning wheel still gives the most it can, so the controller never lets go of one. The player's tyre
loses force past its peak; with the stock pedals the AI cars' front wheels locked from 61 m/s at the first braking of
Montreal and stayed locked down to 15 m/s for more than 3 s (the use of the fronts 0.97, 1.39, 2.94, then 6.2), the
cars went on straight, and those that left the road spun in first gear at the limiter, with no recovery (they kept
moving), until their engines broke: the "DNF Engine" of 7 to 9 of the 9 BMWs in each race there.

At each step of 1/360 s the stock controller's pedals are held where the tyres they load give their most
(`full_step_pedals`, `physics_ai_full.c`): the brake times the least grip fraction of the four wheels at the last step,
the throttle times the least of the driven wheels that spin (their contact sliding back, `Wheel.t_sx` below 0). A
wheel under its peak changes nothing. A driven wheel slowed by the engine's braking keeps the throttle (lifting would
hold it slower). The tick's pedals stay the controller's own; only the step's share of them follows the tyres.

A plugin is given these commands as the stock controller's of the step (the step hook's `pin`), and what it sets
replaces them; it sees the same state as before (`grip_used`, the player's g, among the wheels' values), and a plugin
that only receives leaves the race the same to the byte as with no plugin.

## What is not in it

- **The controller's other reads** answer as for a full-model car: wear and the player's slow quantities are the
  player's; what the controller reads of an object's last pass is given from the full model: the brake's ceiling
  (`phys_ai_brake_max`) from the player tyre's force ceiling, the engine's torque parts (`phys_ai_hold`) from the
  object's table at the engine's speed. The AI's own warm-up (`ai_theta`, which `~AI Weather Tyre Stops` weighs a
  compound's grip with), the brake glow (`phys_ai_discs`) and the mechanical damage level the controller reads to pit
  (`phys_ai_mech`) are not mapped from the full model yet.
- **The brakes are the player's**: they fade with their temperature and their discs wear (the time-scaled failure rate
  included), where the AI object's give `BrakeTorqueAI` whatever their state. Its setup is the car's own: nothing opens
  the ducts of a car whose discs run hot ("The races measured").
- **New tyres between two builds**: the player's Phi is not reset at a tyre change (it follows from the next step), so
  the tables a stop builds at once carry the old tyres' Phi until the next build (5.5 + 2r s).
- **The replays and the re-simulation**: the model is not in the replay (as for the human's car); the re-simulation's
  copy (`physrp_names.h`) has the new names.
- **Per class**: all the AI cars or none, in this version.

## Cost

The unit: a car on the player's model costs time on **the steps' thread** (the thread that runs the simulation, the
main one), for each second of race, whatever the frame rate. Measured by the project (15 December 2026; rfpc.exe of
this branch, headless, `steps=1`, a frame being 1/60 s of race; Intel Core i9-13900KS, the process held to one thread
of each performance core, affinity 0x5555; NSCRS06 at Jacksonville500, the series' stock cars, the race's 120th to
300th second; the journal's `perf drive:` and `prof phys:` lines, medians of their 5-second blocks; two runs that
the machine's other programs slowed down, to 2.8 and 10.1 ms, left out):

| AI cars | the steps a frame of 1/60 s, choice off | on | more, a car |
|---|---|---|---|
| 10 | 0.24 ms | 1.31 ms | 0.11 ms |
| 20 | 0.42 to 0.48 ms | 1.81 to 1.83 ms | 0.07 ms |
| 40 | 0.77 to 1.21 ms | 3.64 to 4.10 ms | 0.07 ms |
| 63 (the series' largest field) | 1.32 ms | 5.77 ms | 0.07 ms |

- **About 0.07 ms more per car per 1/60 s of race on this machine**: 4.2 ms of the steps' thread per car per second of
  race. At 60 frames a second that is 0.07 ms a frame per car (1.3 to 1.4 ms for 20 cars, 2.9 ms for 40, 4.5 ms for 63);
  at 165 frames a second 0.026 ms a frame per car: the same work, spread over more frames. hotak92's own measure
  (rfpc.exe under Wine on his PC, Brianza_JR, OWChallenge06, 3 AI cars, 2 workers) was 0.10 ms per car per 1/60 s: 6 ms
  per car per second of race, some 17 µs per car per step of 1/360 s; parked after the flag, the cars cost nothing more
  than the AI object's.
- **One step of 1/360 s of one car: 12 to 14 µs** (`prof phys:`, 6 steps a car a frame), of which the player's tyre
  40 to 45 %, the multibody solver 30 to 33 %, the ground 8 %, the stages 5 to 6 %: the human's own physics, nothing
  added to it. The game's AI object costs about 0.02 ms per car per 1/60 s, partly on the steps' workers; the full
  model runs on the steps' thread only (`phys_ai_ahead` refuses it), so the workers have less to do and the steps'
  thread more.
- **In a window** (`tools/perf_bench.py`, OWChallenge06 at Brianza_JR with its 21 AI cars, 1,920 x 1,080, 1/60 s of
  race a frame as headless, the frame's processor time in its three views): 1.5 to 1.8 ms more a frame at High, 1.6 to
  2.0 ms at Maximum, 1.5 to 1.9 ms at Very low (the graphics preset changes nothing of it); 40 stock cars at
  Jacksonville500 at High: 2.4 to 3.8 ms more (three runs). The graphics card's time: no difference of its own.
- **The session's first seconds**: the player's model checks the solver's vector form, then times its three forms in
  turn (12 blocks of 512 trials, some 20 s of race) and keeps the fastest (`physics_prof.c`). The AI cars on the
  player's model keep the scalar form meanwhile (`player_solve`), then take the player's choice: following the form on
  trial, they ran the vector one, about four times as slow on the PC (65 µs a trial against 15), and the race's first 10
  s took 3.4 to 4.1 ms of steps a frame with 21 AI cars against 2.1 after, the longest frame 28.5 to 29.4 ms against
  15.3 to 16.3 off. Since the AI cars keep out of it, those 10 s take 1.9 to 2.3 ms (the solver 0.7 ms a frame against
  2.2 to 2.6) and the longest frame is 18.3 to 19.0 ms, the race the same to the byte.
- **The worst frame**: no long frame of the simulation's own besides. The race is the same to the byte at each run, but
  its frames over 50 ms fall at different moments each time (20 cars: 192 to 209 s, then 318 s; 40 cars: 140 to 150 s,
  then none), so they come from the machine's other programs, not from a moment of the race; the longest frame of the
  quiet run of 40 cars is 14.7 ms on (8.5 ms off).
- **Loading**: no difference that can be measured: from the program's start to the race's first frame, its sessions
  and their fields loaded, 5.3 to 6.0 s off and on, with 20 and with 63 cars (three runs each, the clock's step 0.25 s).
- **Memory**: one `MbCar` per car, about 282 KB on the PC (185 KB in the Vita's float); the process's peak private
  memory grew by 11 MiB with 40 cars and 45 MiB with 63 (none with 20).
- **The ROG Ally X** (a prediction, nothing run on it): its Ryzen Z1 Extreme's single-thread rating is 3,522 against
  the i9-13900KS's 4,715 (PassMark), so with the margin of `tools/perf_model.py` (1.25) about 0.12 ms per car per 1/60
  s: 2.4 ms more a frame with 20 AI cars, 4.8 ms with 40, 7.6 ms with 63. Its processor's frame at High (the window's
  runs, the three views) goes from 4.3 to 6.5 ms to 7.0 to 8.9 ms with 21 AI cars, and from 5.9 to 7.6 ms to 10.2 to
  11.7 ms with 40: under its graphics card's 16.7 to 18 ms (its 55 to 60 frames a second at High), so the frame rate
  should hold while the card is the limit; what shrinks is the room left for the processor's own peaks, by those 2.4 or
  4.8 ms. With 63 cars the processor's frame comes near the card's.
- **The Vita** cannot carry it (the human's physics alone is 1.5 ms per step on its Cortex-A9): off there.
- **The two corrections** ("What the stock controller reads", "The pedals held at the tyres' peak") add, per car and
  step, a pass over the four wheels: nothing measurable. The same runs (NSCRS06 at Jacksonville500, the race's 120th to
  300th second, affinity 0x5555), the merge (main 91c7f630) and the corrections in turn, twice each: the steps a frame
  1.86 and 2.06 ms against 1.75 and 2.68 with 20 AI cars, 3.35 and 3.91 against 3.49 and 3.76 with 40; the two runs of
  one build differ by more than the builds (15 December 2026).

## The races measured

Measured by the project (15 December 2026): rfpc.exe headless, `steps=1`, five laps, the player's car handed to the
game's AI at 2 s (`cmd=Toggle_AI_Control@2`), the race closed by the Restart Race command so that its results file is
written, seeds 1 and 2; the opponents of the real game's own races (the profile's copy given the class: the 2007 BMW,
the GP3 Howston; for the GT, the 2003 GT and N-GT classes of a GT mod, 26 AI cars); the
test profile's failures time-scaled (`QUICK Failure Rate` 2) unless said. "Before": the choice as merged (main
91c7f630); "after": with the two corrections of "What the stock controller reads" and "The pedals held at the tyres'
peak". Best: the AI's best lap; median: the median of all the AI's laps after the first; spins: the car's heading
more than 90 degrees from the track's above 5 m/s, once an episode, from the journal's `aiN` lines (in the race's laps
+ after the flag).

| race | the game's AI (0) | before (1) | after (1) | the real game |
|---|---|---|---|---|
| Montreal_GP, 2007 BMW, 9 AI, seed 1 | best 77.04, median 78.98; 7/9 (Engine, DNF); spins 3 + 0 | best 112.66; 1/9, 7 "Engine"; 59 spins | best 79.95, median 81.25; 7/9 (Brakes, Suspension); spins 22 + 23 | best 77.03, median 81.70; 8/9 |
| the same, seed 2 | 77.11, 80.05; 8/9 (Engine); 4 + 0 | 109.03; 0/9; 40 | 79.40, 82.45; 9/9; 16 + 16 | |
| the same, Failure Rate 1, seed 1 | 77.04, 79.38; 9/9; 3 + 0 | | 79.70, 82.36; 9/9; 0 + 2 | |
| the same, Failure Rate 1, seed 2 | 77.08, 80.15; 9/9; 4 + 1 | | 79.03, 80.78; 9/9; 3 + 7 | |
| Montreal, rolling start (`form1`) | 77.14, 79.22; 9/9; 8 + 0 | 106.38; 0/9 | 79.54, 81.67; 9/9; 11 + 16 | |
| Montreal in the rain (`wsteps=0.88`), at 640 s | 125.54, 148.37; none at the flag, 1 DNF (Gearbox); 39 spins | 175.85; all DNF | 131.38, 140.85; none at the flag, no DNF; 56 spins | |
| Brianza_JR, GP3 Howston, 9 AI, seed 1 | 54.78, 58.80; 9/9; 0 | 64.50; 9/9; 31 spins | 55.81, 59.70; 9/9; 0 | qualifying best 62.44 |
| the same, seed 2 | 54.29, 58.81; 9/9; 0 | 63.22; 9/9; 6 | 55.53, 59.78; 9/9; 0 | |
| Mills_Long, Panoz (GT), 23 AI, seed 1 | 76.66, 81.93; 23/23; 7 + 0 | 84.79; 23/23; 33 | 79.02, 84.36; 22/23 (Engine); 32 + 0 | |
| the same, seed 2 | 75.68, 85.48; 23/23; 4 + 0 | 86.80; 22/23; 20 | 79.68, 93.10; 22/23 (DNF); 62 + 4 | |
| Monza 2003, GT (13 AI) | 105.63, 107.92; 13/13 | | 107.53, 109.44; 13/13 | fastest race lap 1:45.649 |
| the same, N-GT (13 AI) | 113.73, 114.46; 13/13; 1 spin in the field | | 115.19, 117.03; 13/13; 0 | 1:51.840 |
| Barcelona 2003, GT | 103.26, 107.12; 13/13 | | 104.01, 107.40; 13/13 | 1:45.081 |
| the same, N-GT | 109.23, 110.37; 13/13; 0 | | 109.76, 111.45; 13/13; 0 | 1:49.504 |

(The real times: racingsportscars.com, the GT races of 19 October 2003 at Monza and of 6 April 2003 at Barcelona.)

- **No car retires "Engine" from the controller any more**: at Montreal no car leaves the road in the first three laps,
  and the cars that do are not left at the limiter. The "Engine" of Mills_Long seed 1 is a car's engine failing on the
  road in its fourth lap (braking from 54 m/s), as the game's AI's at Montreal, not a car left at the limiter.
- **2 to 3 % slower than the game's AI** (Montreal 2.0 to 2.9 s at best, Mills 2.4 to 4.0, Brianza_JR 1.0 to 1.2, the
  GT 0.5 to 1.9), and faster than the real game's own AI at Barcelona's GT (104.01 against 1:45.081). The loss is
  spread over the braking zones and the slow corners (`aiN` lines every 0.1 s at Montreal and Mills): the front discs
  of the 2007 BMW run at 1,140 to 1,490 deg C at the end of the long brakings, where BrakeResponseCurve gives about
  0.76 of the torque (the AI object's brakes neither fade nor wear: `BrakeTorqueAI`, "not currently affected by cold
  or faded brakes" in the vehicle's file).
- **The worn discs** (Montreal): every spin of Montreal falls in the fourth lap and after the flag. The front discs wear
  from 28 mm through their failure thickness (14.5 mm) in three to four laps: the time-scaled failure rate counts a
  five-lap race as the full race's wear, and those temperatures wear a disc several times faster than the optimum's.
  The game's AI reaches the same temperatures in its own disc model (`phys_ai_discs`: 1,200 to 1,370 deg C, the same
  brake use a lap), so the heat is the pace's and the stock ducts' (BrakeDuctSetting 3), not the controller's; only
  the player's model wears the discs. With Failure Rate 1 the same races end with 9 of 9 and 0 to 3 spins in the race
  (the game's AI 3 and 4).
- **What is left**: Mills_Long's spins in traffic (32 and 62 against 7 and 4), the rain's (56 against 39), the pace
  lost in the brakings, and the stops: the cars on the player's model stop less (Montreal 2 against 11 to 15 in five
  laps, none in the rain against 7), the controller's reads of the AI object's damage and warm-up not being mapped yet
  (below).
- **Before the corrections** the AI cars lapped 8 to 35 s slower: a statement of 15 December 2026 said the human's car,
  handed to the game's AI, lapped "76.2 to 76.6 s at Montreal on the same full physics"; that was wrong: the game hands
  the human's car to the AI on the AI object (`phys_player_to_ai`), not on the full model, and that time says nothing
  of the full model.

## Off: the game's, to the byte

With the choice at 0 (the default: the launcher's switch unticked, or online a server's at 0; always on the Vita) no AI
car is ever flagged, no model is made, and every new branch is false; the human's model is the same object at the same
address and every operation on it is the same. The port's choices line of the journal gains `AI Player Physics=0`;
nothing else of the log changes. The proof is the project's own: the physics bench's 32 outputs identical in both
precisions, and the smoke's `sim` lines identical with 0, 2 and 8 workers and in the rain, against `main`.
