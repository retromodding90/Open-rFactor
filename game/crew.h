/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The animated pit crew (a function of the port, not of the game: docs/PORTING.md "Animated pit crew").
 *
 * The game's own crew is one still instance of STARTBOX.GMT (spec_stands 8.2, 8.3; track_pits.c actors_load,
 * race_capture.c capture_crew). When a crew set is installed (a folder of the port's own, never the game's files:
 * crew.ini and glTF 2.0 binary models, read with cgltf), the port's choice ~Animated Pit Crew (port.h) draws it in
 * place of that instance: for the same car (the local player's), at the same moments (shown from the stop's request or
 * the lane's entry until the stop's state is 0 again), placed on the stall and then on the car where the game re-poses
 * its crew at the service's start, each man's clips timed on the service's own times (spec_stands 11). The simulation
 * is never read for anything but what race.c gives in CrewView, and nothing is written back: the service, its durations
 * and the jacks stay the game's, except with ~Pit Crew Sets The Minimum Stop (port.h, crew_min_stop below): then the
 * service waits for the men's gestures, the one place where the set's clips reach the simulation, through the times
 * race.c and ai.c give their stops. Without a set nothing changes; the choice at 0 changes only the picture (the game's
 * crew drawn, the stops as long: crew_drawn_level).
 *
 * Content: the installed sets (the first by name, and the first of each car kind, crew.ini [Set] Kind: Open, Closed,
 * Stock), each loaded once at the track's load and shared by every instance (skeleton, meshes, materials, clips);
 * instances: one per car and stall, made when its crew is called, each with its own view, clock of steps, wheels and
 * set (its car's kind). Slot 0 is the local player's car (as the game); with ~AI Pit Crews (port.h) slot
 * CREW_SLOT_AI(i) is AI car i's own crew at its own stall.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define CREW_SLOT_AI(i) (1 + (i))
/* CrewView.ended's reasons. */
#define CREW_ENDED_HIDDEN 1
#define CREW_ENDED_SESSION 2
/* The pit crew's livery slots (crew.ini Livery=, CrewView.livery): pitbody, pithelmet, lollipop, refueler, the game's
   generic slots 8 to 11 (spec_modeles_voiture 6.1). */
#define CREW_LIVERY_SLOTS 4
#define CREW_LIVERY_FIRST 8
/* The garage's front along a stall (CrewView.front, race_capture.c crew_front_fill): ray k at CREW_FRONT_FROM - k x
   CREW_FRONT_STEP m ahead of the stall's mark (behind it once negative), CREW_FRONT_HIGH m above the mark, looking
   across towards the stall's garage as far as CREW_FRONT_REACH m. The port's own measures: rays a quarter of a metre
   apart from 8 m ahead of the mark to 8 m behind it (a car and its crew, a lollipop man turned ahead of the nose), at a
   man's hips, farther than any set's post reaches. */
#define CREW_FRONT_N 65
/* The other cars standing by a stall (CrewView.other, race_capture.c crew_view_others): this many at most, the nearest,
   within CREW_OTHERS_REACH_M of the stall's mark along its centre line and CREW_OTHERS_ACROSS_M across it. */
#define CREW_OTHERS 4
#define CREW_OTHERS_REACH_M 14.0f
#define CREW_OTHERS_ACROSS_M 4.0f
#define CREW_FRONT_FROM 8.0f
#define CREW_FRONT_STEP 0.25f
#define CREW_FRONT_HIGH 1.0f
#define CREW_FRONT_REACH 10.0f

/* The windscreen's heights the crew is given (CrewView.scr_h): a grid this many points each way. */
#define CREW_SCR_N 8
/* m: an end of a car whose dents add up to this depth is one its damage crew mends (CrewView.dent_ends) */
#define CREW_DENT_MEND_M 0.01f

/* What the race gives an instance at each frame (race_capture.c capture_crew), the session's clock and the stall's
   frame. */
typedef struct CrewView {
    int shown;          /* the game's crew is shown (the stop asked or the car in the lane for the stall, until state 0) */
    int drawn;          /* it is in this frame's views: every view draws the game's crew while it is shown (at the wheel,
                           at the monitor, in an instant replay; never in a file played back: spec_stands 15); the men
                           are posed and drawn only then; their call and its clock follow shown alone */
    int state;          /* the game's stop state 0..4 */
    int stopgo;         /* the stop serves a stop/go penalty only (no service): the lollipop man alone */
    int started;        /* the service has started: t0, release, the windows are known */
    float now;          /* the session's clock, s */
    float t0, release;  /* the service's start and end */
    float up[4], down[4]; /* each wheel's jacks up and down (LF RF LR RR); down <= up: its tyre is not changed */
    float fuel0, fuel1; /* the fuel's flow; fuel1 <= fuel0: none added */
    float stall[12];    /* the stall: turn rows (x left, y up, z back), then its place */
    float car[12];      /* the car at the service's start: its turn rows, then its reference point R (the stall's mark) */
    float wheel[4][3];  /* the car's wheel centres from R, car axes (LF RF LR RR) */
    int garage_left;    /* the stall's garage is on the car's left */
    float approach;     /* the car's R point from the stall's mark while it comes in the lane, m; < 0 unknown */
    float away;         /* the car's R point from the stall's mark now, m (the men go back once the car has left); < 0 unknown */
    float garage_dist;  /* the car's R from its garage spot, m (the car parked in the garage the men would walk into); < 0 unknown */
    int kind;           /* ~Pit Crew Car Kind: 1 an open-wheeler, 0 a closed car, 2 a stock car (~Pit Crew Stock Cars: a closed
                           car whose HDV applies the game's stock car rules), -1 unknown or the choice off */
    float eye[3];       /* the driver's eye (cockpit file Eyepoint) from the middle of the front wheels, car axes */
    float body_hw;      /* the chassis' half width behind the driver (open-wheeler, crew.c's fuel point), m; < 0 unknown */
    char body_profile[200]; /* port tool: that slice's half width, layer by layer (journal) */
    float hubw[4][16];  /* each wheel's centre on the car in the world (the car's frame there, column-major: the frame the
                           car draws its wheel in), FL FR RL RR; hubw_ok 0 unknown */
    int hubw_ok;
    float tank[3];      /* HDV FuelTankPos: the fuel tank from the middle of the rear axle, car axes (Anchor=Filler) */
    /* The car's own wheels (its model, LF RF LR RR): radius, half width, the nut where the gun meets it (from the centre,
       outwards); tyre_ok 0 unknown. */
    float tyre_r[4], tyre_hw[4], tyre_nut[4];
    int tyre_ok;
    /* The fuel filler point on the car's body in the world, [0] on its left, [1] on its right (~Pit Crew Car Kind:
       open-wheeler behind the driver, closed car over the rear wheel); filler_ok 0 unknown. */
    float filler_w[2][3];
    int filler_ok;
    int plan_mask, plan_ok; /* the tyres the stop will change, known from the request (bit per wheel, LF RF LR RR) */
    /* The GT set's own men (crew_jobs.c). The stop's repair: the pit menu's DAMAGE line (repair_level: 0 none, 1 the
       body, 2 with the suspension; known from the request), the game's time for it once the service has started
       (repair_t), the suspension's share of it (susp > 0: the corner men come). The car's pieces knocked off and those
       hanging now (physics.h PHYS_GONE_* bits), its body (spin.h: 0 the player's), its model's frame in the world now
       (model_m, column-major) and the middle of its front wheels on its model (front_mid). Its pieces the damage crew
       may replace (piece[]: a wing or DEBRIS across the car's middle at one end, end 0 the front, 1 the rear, and the
       others by the half of the car they are in, side; its pivot on the model and its middle from front_mid, model
       axes, z back). Its back (back_rel: its rearmost point, back
       from front_mid) and its windscreen (~Rain Windscreen's measure, scr_ok 0 none: its plane's point from front_mid,
       then across it level towards the car's left, up its slope and outward, model axes; the glass's span on it, across
       from and to, up from and to; its height over the plane at CREW_SCR_N x CREW_SCR_N points of that span, up by
       rows). */
    int repair_level;
    float repair_t, susp;
    unsigned gone, semi;
    unsigned cut; /* the halves the air tore off its pieces (physics.h PhysHub.cut: 2 bits a piece; in semi too) */
    int body;
    float model_m[16], front_mid[3];
    int npiece;
    struct {
        int bit, end;
        int side; /* a piece off the car's middle or between its ends (a skirt, a fender): its half's end crew takes
                     it only hanging (race_capture.c crew_view_jobs, the drawn view's alone) */
        float pivot[3], mid[3];
        float lo_z, hi_z; /* its front and back along the car (from front_mid, model axes, z back) */
    } piece[14];
    float back_rel;
    int back_ok;
    /* The body's dents since its last repair (the drawing's deformation of the car, spin_body_dents): the ends whose
       dents are CREW_DENT_MEND_M deep or more in all (bit 0 the front half of the car, 1 the rear one: split at the
       middle of its wheelbase), and their middle (weighted by depth, from front_mid, model axes, z back). */
    int dent_ends;
    float dent_mid[2][3];
    int dent_car; /* the car's draw id (spin_body_dents, spin_body_near; CREW_NO_DENTS: the minimum stop's view) */
    float mid_z; /* the middle of its wheelbase on its model (z back): the ends' split */
    float scr[12], scr_span[4], scr_h[CREW_SCR_N * CREW_SCR_N];
    float scr_side; /* the body's half width by the glass's low edge (model frame), m; < 0 unknown */
    int scr_ok;
    /* The car where it is now, as it is drawn (its model's placement in the world, column-major) and its model's box:
       the men never stand inside it (a car parked in its garage, where their garage idles are); box_ok 0 unknown. */
    float car_m[16], box_lo[3], box_hi[3];
    int box_ok;
    float filler_rel[3]; /* that point on the car: across (its half width there, > 0), up and back from the middle of its
                            front wheels (model axes); what places the fuel man along and across, also before the service */
    float call;         /* the crew's call on the session's clock as the simulation took it (crew_min_stop's); < 0: the
                           frame the instance first sees it shown */
    int ended;          /* the stop is over while its men are still out (crew_idle 0): CREW_ENDED_HIDDEN the game's crew
                           hidden (the stop's state 0: its request withdrawn or given up, the lane left),
                           CREW_ENDED_SESSION a new session (every car placed in its garage, the session's clock from
                           0); they walk back to the garage, and the view gives only the clock, the drawing and the
                           car's place (car_m, box, away, garage_dist, livery): the stop's own (stall, service, wheels)
                           stay the instance's. 0: the stop on */
    float app;          /* the car's approach (its R within 30 m of the stall's mark in the lane: the lollipop man's guide)
                           as the simulation took it; < 0: the frame's (state 2 and approach) */
    int near;           /* the stall within the game's crew's LOD distance of this frame's camera: the men are posed only
                           then (an AI car's crew; the player's always) */
    /* The car's livery maps of the pit crew's slots (the VEH's pitbody, pithelmet, lollipop and refueler: the game's
       generic materials wcpitbody, wcpithelmet, wclollipop, wcrefueler, spec_modeles_voiture 6.7), each 0 when the car
       has none: a set's material that crew.ini Livery= names for a slot wears it in place of its own map. */
    unsigned livery[CREW_LIVERY_SLOTS];
    /* The stall's garage front (the port's measure, made once a call): for each ray (CREW_FRONT_N), the distance from the
       stall's centre line across to the first face of the track's walls towards its garage (track_collide: the faces the
       cars collide with), < 0 none within CREW_FRONT_REACH; front_ok 0 not measured. A lollipop man's post inside it is
       turned about the stall's mark (crew_frame.c front_turns). */
    float front[CREW_FRONT_N];
    int front_ok;
    /* The pit lane's fast lane beside the stall (the port's measure from the AIW, made once a call: race_capture.c
       crew_lane_edge): its edge as a distance across from the stall's centre line, away from the garage; no man nor
       anything he lays down goes past it. lane_ok 0 unknown. */
    float lane_edge;
    int lane_ok;
    /* The stall's box along the pit lane (the port's measure from the track's pit spots, race_capture.c crew_box_ends):
       half the distance from the stall's mark to the next stall's of its row ahead and behind, m; <= 0 none within
       reach. No man nor anything he lays down goes past them from his car's middle (the neighbours' boxes). */
    float box_ahead, box_behind;
    /* The other cars by the stall without a crew at work round them (the port's measure each frame, race_capture.c
       crew_view_others: the safety car parked in the lane, a car standing there whose crew is not out): each its
       model's placement in the world (column-major) and its model's box. No man nor anything he holds goes into them
       (the clips' ways stay clear of where such a car stands by: the nose's crew's within 3 m of the car's front, the
       stall's; the men crossing ahead kept short of it, crew_frame.c ahead_room), the journal says any frame into one
       (crew_bodies.c standing_contacts). The cars whose crew is out are their crews' (Inst). Before (the author's
       review of 12 December 2026): with the safety car parked ahead of the author's stall, beyond any stall of its
       row, the old nose's man worked on its body and carried his piece over it. */
    int nother;
    float other_m[CREW_OTHERS][16], other_lo[CREW_OTHERS][3], other_hi[CREW_OTHERS][3];
} CrewView;

/* ~Pit Crew Sets The Minimum Stop (port.h): the stop never shorter than the crew's gestures. The simulation gives the
   service as the game times it (its start, release, each wheel's lifted window, the fuel's flow) and the crew's call;
   the set of the car's kind (the pack's; offline a set of Mods/PitCrew with StopLength=Gestures, with the pack's men
   lent to it: crew_mods.c crew_min_stop_set) gives the times its men's work needs at the speed the set plays it (an
   open-wheel set's: ~Pit Crew Open-Wheel Pace): each changed wheel's man from the service's start (or his arrival from
   the garage) through his close and his work, within his wheel's lifted window; the fuel man plugged before the flow
   and out after it; the lollipop up once the work is done; a set with TyresAfterFuel (the GT stop) has the jacks' law
   itself wait until the fuel man's nozzle is out, the air-jack man's lance is in and, for a repair of the suspension,
   the corner men are clear of the front wheels (crew_jobs.c jobs_lift_ready). Out: each wheel's jacks held up until
   (never before the game's drop), the jacks' law's delay, the flow's start (never before the game's) and the release
   (never before the game's). Reads only the sets' clip lengths, fixed from the track's load: callable from the
   simulation's step. 0 when no set is loaded or the choice is off (the times left as they are). */
typedef struct CrewStop {
    int kind;             /* the car's kind (~Pit Crew Car Kind: 1 open, 0 closed, 2 a stock car, -1 unknown): its set */
    int stopgo;           /* a stop/go served alone (the lollipop man) */
    int garage_left;      /* the stall's garage on the car's left (the set mirrored: each wheel man takes the other side) */
    float call;           /* the crew's call (< 0 unknown: the men taken as ready) */
    float app;            /* the car's approach (CrewView.app), < 0 unknown */
    float t0, release;    /* the game's service */
    float up[4], down[4]; /* each wheel's lifted window (LF RF LR RR); down <= up: its tyre is not changed. In, and out
                             moved later by lift_delay */
    float fuel0, fuel1;   /* the fuel's flow; fuel1 <= fuel0: none */
    /* out */
    float hold[4];        /* each wheel's jacks up until (its down when the game's window is enough; 0 not changed) */
    float lift_delay;     /* the jacks' law started that much later (TyresAfterFuel: the tyres once the fuel is in) */
    int one_lift;         /* a set whose air-jack man plugs a lance in (the GT set's): the whole car up as one, from the
                             first wheel's lift to the last one's drop (ai.h jacks_one_lift, jacks_one_window) */
    float fuel_t0;        /* the flow's start */
    float until;          /* the release */
    float pace;           /* the speed the set plays the gestures at */
    /* the game's repair (CrewView.repair_t, from the service's start) and the ends of the car its damage crew replaces
       pieces of (bit 0 the front, bit 1 the rear: crew_job_ends), bits 2 and 3 those of them with a piece still
       hanging to take off, bits 4 to 7 the front's rounds and 8 to 11 the rear's (crew_job_rounds: race_capture.c
       crew_car_ends) */
    float repair_t;
    int repair_ends;
    int susp_job;         /* the repair mends the suspension: the corner men work (crew_jobs.c) */
    char set[64];         /* the set's name (journal) */
} CrewStop;
int crew_min_stop(CrewStop *s);
/* The instance of a slot has no man left out (never called, or each back in the garage and gone): race.c stops feeding an
   AI car's crew then, and gives a stop that is over (CrewView.ended) only while it is not. */
int crew_idle(int slot);

/* At a track's load (after the game's crew): the sets of the port's keys (~Pit Crew Set names one; else the first by name
   and the first of each car kind), when the game's crew could be made (start_box: STARTBOX.GMT was loaded, Pitcrew
   Detail 2), whatever ~Animated Pit Crew (their gestures give the stops their length). 1 when a set is loaded. */
int crew_load(int start_box);
void crew_unload(void);
/* A set is loaded: the stops are made from it (crew_min_stop). */
int crew_active(void);
/* The crew drawn (docs/PORTING.md "The crew switched off, a server's forcing and the same pack online"): ~Animated Pit
   Crew (0 the game's crew, 1 the light crew, 2 the whole crew), 2 in a network session whose server forces the crews
   (net.h net_crews_forced). The picture only: no stop reads it. */
int crew_drawn_level(void);
/* A set is loaded and drawn (crew_drawn_level 1 or 2): the game's STARTBOX instance of the player's car is not drawn. */
int crew_drawn(void);
/* The pack of Mods/PitCrew's kind folder k (modfs.h modfs_pit_crew: GT, F1, NASCAR) as a network session compares it:
   its name, its set's [Set] Version= and its print (SHA-256: an archive's bytes; a folder's files under the folder of
   its crew.ini, by their names relative to it in byte order, each its name, its size and its bytes). */
#define CREW_PACK_NAME_MAX 31
#define CREW_PACK_VERSION_MAX 15
typedef struct CrewPackId {
    char name[CREW_PACK_NAME_MAX + 1];
    char version[CREW_PACK_VERSION_MAX + 1];
    uint8_t print[32];
} CrewPackId;
/* Kind folder k's pack read now (its files hashed); 0 with none there (*out all zero). */
int crew_pack_id(int k, CrewPackId *out);
/* The name of the set a car of this kind takes (CrewView.kind's values; the journal), "" with no set loaded. */
const char *crew_set_name(int kind);
/* An instance's view for this frame (slot 0: the local player's car; CREW_SLOT_AI(i): AI car i's): its steps and its
   pose are made now. A stop that ends before its men have walked back (docs/PORTING.md "Animated pit crew (a port
   feature)", "A stop that ends early"): the car taken off its stall before its release or before its service (the
   stop's state no longer 3, or 4 before the service), or the view's ended: each man still out goes back to the garage
   from there on foot, and brings home, one at a time, the car's wheels he had taken off or carried out ("The wheels
   brought home after a stop that ends early"). v 0, or v->shown 0: the instance gone at once (its men no longer drawn). */
void crew_set(int slot, const CrewView *v);
/* An instant replay (spec_stands 15.3: nothing moves the game's crew during a replay, which draws it as it stood when the
   replay began): the instance's last view given again, the session's clock still, so that its men stand as they were;
   posed from that view when a view of the frame sees its stall (near), else not drawn. Nothing when it is not out. */
void crew_hold(int slot, int near);
/* ~Pit Crew Team Colours (port.h): the colours of a slot's car (0 the local player's, CREW_SLOT_AI(i) AI car i's) from its
   livery's body map (the generic slot wccarbody's file, its name and bytes, as the car finds it), and the maps of its
   crew's set (its car's kind: CrewView.kind) coloured with them on the materials crew.ini TeamSuit=, TeamHelmet= and
   TeamTool= name.
   Once per car at its load (the caller keeps what it gave); no colours (no map, the choice at 0, no set loaded, a set
   without those keys): the set's own maps. */
void crew_team_livery(int slot, int kind, const char *file, const uint8_t *data, size_t size);
/* The same made ahead on the models' load thread from a car's livery body map as it finds it (spin_livery.c
   livery_warm): its colours and its crew's coloured maps, for every set a car's kind can take, kept for
   crew_team_livery, which uses them when it is given the same file (PORTING "Models loaded without holding a
   frame"). */
void crew_team_ahead(const char *file, const uint8_t *data, size_t size);
/* 1 when crew_team_ahead would make them (a crew drawn with its team's colours on the AI's cars: a race's track). */
int crew_team_ahead_wanted(void);
/* The pit crew's livery slots the loaded sets' materials wear (crew.ini Livery=): bit k the slot CREW_LIVERY_FIRST + k.
   0: no set names one, and no car's map is looked for. */
unsigned crew_livery_slots(void);
/* The instances in a 3D view's opaque pass (track.c): view_mv the programs' view matrix, ffp_view the basic program's
   (the men's blob shadows), eye the view's eye; visible(c, r) a sphere of the world in the view, lod_ok(c) a point
   within the game's crew's LOD distances. mirror: the rear view. */
typedef struct CrewDrawCtx {
    const float *view_mv, *ffp_view, *eye;
    int (*visible)(const float c[3], float r);
    int (*lod_ok)(const float c[3]);
    int mirror;
} CrewDrawCtx;
void crew_draw(const CrewDrawCtx *ctx);
/* The car's own wheels in the crew's hands (crew.ini WheelNode, Carry, Appear): for the wheel corner (0..3, LF RF LR RR)
   of the car of an instance, *hidden 1 when no wheel is on its hub (the old one off, the new one not on yet), and the
   places (column-major, at most 2: the old wheel, the new one) of the wheel's centre frame in the world, as hubw gives
   it on the car: where the wheel is drawn this frame (a wheel the car lost: its new one on its hub too, drawn from
   the car's hidden wheel). 0 places: the wheel as the car draws it. ground[k]: the place's
   lift (the clips' wheel's lowest point above the stall's ground, m) and the weight (0..1) of the real ground under it:
   the caller sets the wheel's centre at that weight to the track's height there + the real wheel's own extent down
   (its radius and half width along its axle) + the lift; 1 for a wheel resting on the ground. */
int crew_wheel_carry(int slot, int corner, float places[2][16], float ground[2][2], int *hidden);
int crew_wheel_place(int slot, int corner, const float w[3], const float axle[3], float at[3], float hub[3],
                     float *yaw);
/* The damage crew's pieces (crew_jobs.c): the car's own pieces its men carry, lay down or have fitted, each as its
   object is drawn (spin_draw_piece: the PHYS_GONE_* bit, the place of its pivot and its axes, column-major), the
   instance's slot with it. At most cap; their number. Valid after the frame's crew_set calls. */
typedef struct CrewPiece {
    int slot, bit;
    int half;      /* the half of it left (1 low, 2 high: the air tore the other off), 0 the whole piece */
    unsigned gone; /* the car's pieces not drawn with it (those drawn apart, those still off the car) */
    float pos[3], rot[9];
} CrewPiece;
int crew_pieces(CrewPiece *out, int cap);
/* The pieces of a slot's car the drawing leaves out this frame (PHYS_GONE_* bits): those its damage crew is replacing,
   until the new one is fitted (the car's own, an AI's put back at its service's start, waits for it). */
unsigned crew_hidden_parts(int slot);
/* The ends of a slot's car its damage crew has mended in the drawing by now (bit 0 the front, bit 1 the rear: its new
   pieces fitted, its dents beaten out), and the split between them (mid_z: the middle of its wheelbase, model axes, z
   back); 0 none. The car's soft panels at those ends are drawn at rest from then (spin_car_soft_mend). */
unsigned crew_mended_ends(int slot, float *mid_z);
/* The ends of a car whose pieces its damage crew replaces (bit 0 the front, bit 1 the rear): of a CrewView's pieces
   (crew_view_jobs), those knocked off or hanging (PHYS_GONE_* bits). */
int crew_job_ends(const CrewView *v, unsigned parts);
/* The rounds of an end's damage crew (end 0 the front, 1 the rear) for a CrewView's pieces knocked off or hanging
   (parts): one piece a round, one after the other, the last of CREW_BODY_ROUNDS taking the rest; bits[t] (none: NULL)
   the pieces of round t. Returns the rounds (0: none). */
#define CREW_BODY_ROUNDS 4
int crew_job_rounds(const CrewView *v, unsigned parts, int end, unsigned *bits);
/* The tail of the "prof pitcrew:" line (port tool): instances and men drawn, bones, triangles, the time of the steps
   and poses and of the draws, per frame; resets the counts. */
void crew_prof_tail(char *out, size_t cap, int frames);
/* Test word "crewmirror" (autotest.txt): the crew mirrored whatever the garage's side (a test of the mirrored crew). */
void crew_test_mirror(int on);
/* Test word "crewlogall" (autotest.txt): the AI cars' crews' detailed journal too (their wheels, tools, props), all 1;
   "crewposeall" (all 2): with every crew posed and checked even out of the views (the census of every stop). */
void crew_test_journal(int all);
/* Test word "crewground" (autotest.txt): each frame, each wheel lying on the ground in the journal (its place in the
   world, where the clips would put it, the car's hub's height). */
void crew_test_ground(int on);
/* Test word "crewlift" (autotest.txt): every 0.1 s of a service the car's four hubs' heights in the journal (the jacks'
   lift as the crew sees it: an air-jack set lifts the whole car as one). */
void crew_test_lift(int on);
/* Test word "crewmove" (autotest.txt): the crews' instances' table moved to a new block at each slot it grows by (an AI
   car's first stop with a higher slot), its old block filled and kept until the track's crews go, so that a pointer
   kept into it from one frame to the next reads the filling (manual "Pit crews from the Mods folder"). */
void crew_test_move(int on);
/* Test word "crewposes" (port tool): the player's crew's bones written each frame of the service to
   <port dir>/crew_poses.bin, for the anatomy's figures of what the game draws (tools/pitcrew/check.py --poses). */
void crew_test_poses(int on);
/* Test word "crewholdoff" (port tool): the men's hands left where the clips and the port's other moves put them, off
   what they hold (crew_hold.c), its measure still in the journal: the hands' figures before their reach. */
void crew_test_hold(int off);
/* Port tool (test word "crewcam=", main_cmdtest.c): a view of the man of the role named of the crew of slot ("stall":
   its mark, facing the stall's front), cam: from az degrees round from his front (towards his left, or his right when
   the car's middle is on his left), dist metres from his hips, h metres over the ground, the view's point moved ahead
   metres along his front (eye and target in the world); solo: he is drawn alone from then on (every crew's other men
   hidden); 0 when he is not drawn. A role named "role/l" or "role/r": the view's point his left or right hand's fist (h
   metres over it, less 0.1), the views of the hands on what they hold; "role/h": his head's middle (the view of where
   he looks). */
int crew_test_view(int slot, const char *role, const float cam[4], int solo, float eye[3], float target[3]);
/* Port tool (the men's sheets, main_cmdtest.c): whether the line from eye to at (world) of a view of the crew of slot
   is clear of its car (its model's box, but for the line's last 0.45 m) and of the fuel trolley drawn, and the eye out
   of its garage (on the lane's side of the garage's front) or inside it within its ends and no deeper than at or 1 m
   past its front (its walls inside are not the track's collision faces); 1 without that crew. */
int crew_test_view_clear(int slot, const float eye[3], const float at[3]);
/* Port tool (the men's sheets, main_cmdtest.c): whether a close view of a hand ("role/l", "role/r") from eye to at
   (world: his fist) stays outside its man's body (the journal's measure of his parts: the eye 0.12 m clear of them, the
   line clear of all but that hand's own arm), or of his head ("role/h": the line clear of all his body short of the
   head), and of the damage crew's pieces (through_pieces: the eye alone outside them, its line may cross them: a hand
   under the piece it holds); 1 for any other view or without his parts. */
int crew_test_view_body(int slot, const char *role_hand, const float eye[3], const float at[3], int through_pieces);
/* Port tool (test word "crewpics=", main.c): an instance's moments on the session's clock: t[0] the clock it last saw,
   t[1] its service's start, t[2] its release, t[3] when it went away (its men no longer shown), t[4] when it was called.
   Bit k of the result: t[k] is known. */
int crew_test_clock(int slot, float t[5]);
