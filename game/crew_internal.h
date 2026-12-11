/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the animated pit crew share and nothing else reads (crew.h is the rest of the game's view): the
   sets, their roles and clips, the instances and their men, and the functions one crew file calls in another. Included
   last by each of them. */
#pragma once

#define ROLES_MAX 16
#define MAN_CHUNKS 16  /* a role's chunks at most (its meshes in pieces of GFX_SKIN_BONES bones, then its props') */
#define SETS_MAX 4     /* the sets loaded: the first by name, and the first of each car kind (crew.ini [Set] Kind) */
#define STEP_CLIPS 6
#define NODES_MAX 256
#define BLEND 0.25f    /* s: a step's pose blended from the last one's, */
#define BLEND_MAX 0.5f /* and up to this long when the two are far apart (BLEND_DEG_S: crew.c blend_length) */
#define BLEND_DEG_S 150.0f /* deg/s: the fastest a joint is taken from the last step's pose to the next one's */
#define STAGGER 0.35f  /* s: each role leaves the garage this much after the one before */
#define INF 1.0e30f
#define HOME_EARLY_S 30.0f     /* s: a HomeEarly man done this long before the release goes home then (home_at), */
#define HOME_EARLY_WAIT_S 2.0f /* s: after a last look at the car */
#define LEAVE_M 4.0f   /* m: the car's R this far from the stall's mark after the release has left; the men go back */
#define GARAGED_M 3.0f /* m: the car's R this near its garage spot is parked in the garage: the men do not go back into it */
#define SEGS 32        /* a man's steps at most (a stop's, then his walks home with its wheels: Inst.trip) */
#define TRIPS 4        /* a man's walks home with a wheel at most, after a stop that ended early */
#define TRIP_GAP 0.5f  /* s: in the garage between two walks (not drawn), then his garage idle (TRIP_IDLE), then out */
#define TRIP_IDLE 0.6f
#define WHEEL_UP 0.30f /* m: a wheel this far above where a step picked it up is up in his hands (the walk home from there) */
#define WHEEL_OFF 0.02f /* m: the step's wheel node this far from its start: the man has the wheel (it leaves its place) */
#define CLEAR_M 0.35f  /* m: a man's body around his joints (out of the car's box: man_clear; in front of a wall: front_turns) */

/* Kinds: a wheel man (one wheel, the F1 sets); the gun man and the wheel carrier of one side of the car, two wheels each in
   turn (Wheel=front,rear; the GT sets: the gun man unscrews and takes the old wheel off, the carrier puts the new one on;
   Partner names the other); the lollipop man; the fuel man; the GT set's windscreen man, air-jack man, damage crew (a
   piece of an end of the car replaced: Job=Old, Job=New) and corner man (crew_jobs.c). */
#define ROPE_NODES 48 /* the most nodes of a hose's chain (crewhose.h HOSE_NODES_MAX) */
enum { K_WHEEL, K_LOLLIPOP, K_FUEL, K_GUN, K_CARRIER, K_SCREEN, K_JACK, K_BODY, K_CORNER };
/* the joints the men's life turns (crew_life.c), in [Set] Life's order */
enum { LIFE_SWAY, LIFE_CHEST, LIFE_SHOULDER_L, LIFE_SHOULDER_R, LIFE_NECK, LIFE_HEAD, LIFE_JOINTS };
enum { S_GARAGE, S_OUT, S_READY, S_CLOSE, S_GUIDE, S_STEADY, S_WORK, S_SIGNAL, S_DONE, S_RELEASE, S_AWAIT, S_DEPARTED,
       S_GO, S_PLUG, S_FILL, S_UNPLUG, S_BACK, S_END, S_CANCEL,
       /* the two-wheel men's (Gun, Carrier) */
       S_HOLD, S_SCREW, S_MOVE, S_WORK2, S_HOLD2, S_SCREW2, S_SIGNAL2, S_MOUNT, S_AFTER, S_PICKUP, S_STEADY2, S_MOUNT2,
       S_PUTAWAY,
       /* the stock-car set's chief: his pit board taken back once the car is on its mark */
       S_MATCH,
       /* the GT set's damage crew at work on the car through the rest of a long repair (crew_jobs.c mend_add), and an
          old piece's man's walk home from the car's end with nothing in his hands (a repair of dents alone) */
       S_MEND, S_HOME, S_STEPS };
/* The car kinds (CrewView.kind, crew.ini [Set] Kind): an open-wheeler, a closed car, a stock car (a closed car under the
   game's stock car rules, ~Pit Crew Stock Cars); -1 unknown. */
enum { CAR_CLOSED = 0, CAR_OPEN = 1, CAR_STOCK = 2 };
/* The car's wheels the crew handles (crew.ini Carry): 0..3 the old ones (FL FR RL RR, the set's frame), 4..7 the new. */
#define CARRY_MAX 10
#define OBJS 8
/* Anchors: the point of the car a role keeps its place to (the reference car's against the real one). */
/* Filler: the set's Filler point put on the real car's fuel tank (HDV FuelTankPos) along the car, at the side of its right
   wheels (Right's x); without a tank line or a Filler point, as Right. */
/* Screen: the set's Screen point on the real windscreen (CrewView.scr; without its measure, as Front); Jack: the set's
   Jack point at the real car's back, as Rear. */
enum { A_FL, A_FR, A_RL, A_RR, A_FRONT, A_REAR, A_MIDDLE, A_LEFT, A_RIGHT, A_FILLER, A_SCREEN, A_JACK, A_NONE };

typedef struct Sampler {
    int n, comps;
    float dt;      /* > 0: the keys are dt apart from time 0 (most clips), the last one maybe nearer, else times[] */
    float last;    /* the last key's time */
    const float *times; /* n, or 0 (shared by the clip's samplers with the same keys' times) */
    float *vals;   /* n x comps, or 0: */
    int16_t *q;    /* a rotation's n x 4 numbers as the model gives them, in 16 bits (crew_low.glb) */
} Sampler;

typedef struct Clip {
    char name[64];
    float dur;
    int16_t *rot, *tra; /* per node: its sampler, -1 none (the rest pose) */
} Clip;

typedef struct Node {
    int parent;
    float t[3], r[4], s[3];
    int legs; /* 1: the man's hips, a node above them or a joint of his legs (crew_load.c mark_legs) */
} Node;

typedef struct Chunk {
    int mat;
    int nb;
    int16_t node[GFX_SKIN_BONES];
    float ibm[GFX_SKIN_BONES][16]; /* column-major */
    int vcount, icount, stride;    /* stride: the material's layout (rvert_stride), + 8 with skin */
    unsigned vbo, ibo;             /* the GPU path: the vertex with its joints and weights */
    float *bind;                   /* the processor's path: position, normal, uv (8 floats) per vertex */
    uint8_t *jw;                   /* joints then weights, 8 bytes per vertex */
    float *scratch;                /* the processor's path: 8 floats per vertex */
    uint8_t *out;                  /* the processor's path: the layout's bytes */
    float sphere[4];               /* bind space */
    int prop;                      /* a mesh of its role's Props: drawn only in its PropsSteps */
    int rig;                       /* the fuel trolley's (Role.rig): node[] are its model's, posed by Inst.trolley */
} Chunk;

typedef struct Mat {
    RMat r;
    unsigned tex;
    char name[48]; /* the model's material name (crew.ini Livery= names it) */
    int lv;        /* crew.ini Livery=: 1 + the pit crew's livery slot whose car map it wears (CrewView.livery), 0 none */
} Mat;

/* A wheel in a man's hands (crew.ini Carry=obj,clipA@tA,clipB@tB): from clip A's time tA to clip B's time tB (clips of
   his steps), the wheel object follows his WheelNode. */
typedef struct CarryDef {
    int obj;
    int ca, cb;
    float ta, tb;
    int unused; /* crew.ini Unused=: a new wheel's span when its tyre is not changed (put away, carried back) */
} CarryDef;

typedef struct Role {
    char name[32];
    int kind, wheel, wheel2, anchor, anchor2, lite, stopgo;
    char partner_name[32];
    int partner;
    int clip[S_STEPS][STEP_CLIPS];
    int nclip[S_STEPS];
    char meshes[512];
    char props[512];     /* Props: meshes of Meshes shown only in the steps of prop_steps (the fuel rig, out of the garage) */
    uint64_t prop_steps; /* PropsSteps: a bit per step */
    /* ReleaseAt: the release's moment in his Release step at the clips' speed (the stock set's wheel man waving the car
       off: his clip's event); UnplugAt: the nozzle out of the filler in his Unplug step (the stock set's fuel man walks his
       hose back after it). < 0: the step's end (the other sets, made before these keys). */
    float release_at, unplug_at;
    int chunk0, nchunk;
    int hips;      /* a node near the man's middle (blob shadow, culling): "body_hips" or the first joint */
    /* The car's wheels in his hands (WheelNode, Carry, Appear): the node, the spans, the times a new wheel shows before
       his hands take it (resting where they will). */
    char wheel_name[64];
    int wheel_node;
    CarryDef carry[CARRY_MAX];
    int ncarry;
    CarryDef appear[4];
    int nappear;
    /* The tool he works the car with (crew.ini Tool=<moved node>,<tip node>: a wheel gun, moved whole; Hose=<tip
       node>,<fixed node>: a fuel hose, its chain bent from its nozzle to its fixed end), and where its tip met the clips'
       car (cref: per wheel slot, the wheel's and the rear one's, or the filler), each hand's distance to the tip then. */
    char tool_names[2][64];
    int tool_node, tool_tip;
    /* Lance=<node>: the air-jack man's lance, fixed to the car while it is in its valve (crew_jobs.c lance_on_car);
       Rope=<tip>,<fixed>: a hose's chain from the end his tool holds to its fixed end, moved as a soft hose
       (crew_rope.c) */
    int lance_node;
    char lance_name[64], rope_names[2][64];
    int rope[ROPE_NODES], nrope;
    int hose[16], nhose;
    int has_cref[2];
    float cref[2][3], hold_ref[2][2];
    float room; /* the lowest of his body's joints above the ground in all his clips: how far he may be lowered */
    /* His farthest reach towards the clips' garage at his post: the farthest of his body's joints across, on the garage's
       side of the clips' car's centre line (reach), and that joint's place along (reach_z, the set's z: the car's front
       +Z), in the clips of his steps out of the garage's (all but Garage, Out, Back, End and Cancel); -INF without such
       a clip. A lollipop man's post is kept in front of the garage's front with it (front_turns), turned no farther
       ahead than turn_ahead[0] past the car's front and turn_ahead[1] short of his box's front (TurnAheadMax=a,b; INF:
       no limit), about the set's origin or about turn_about (TurnAbout=x,z, the set's frame: the GT set's board man
       about a point over the bonnet in from his board, which stays near the stall's mark). */
    float reach, reach_z, turn_ahead[2], turn_about[2];
    int has_turn_about;
    /* A lollipop man's guide (the GT set's board man: the board lowered out over the car's stop) over this long at
       least before the car stands, started from its arrival foreseen (crew_feet.c feet_car_arrival; GuideLead=s); 0:
       at its approach (CrewView.app). */
    float guide_lead;
    /* The fuel trolley in place of his Props (crew.ini Trolley=...: crewtrolley.h): its keys, its rig once its pack
       opened (0: the set's own props), where his clips rest the nozzle (its tip at the start of his Out's first clip, in
       their frame; rest_ok 0: unknown, the gun always at the nozzle). */
    CrewTrolleyDef trolley;
    CrewRig *rig;
    float nozzle_rest[3];
    int nozzle_rest_ok;
    /* The GT set's jobs (crew_jobs.c). Each moment in its step's clip at the clips' speed, < 0 none.
       Jack: PlugAt (the lance in, in Plug), UnplugAt (out, in Unplug). Screen: OffAt (his step back from the glass
       begins, in Unplug); Glass=<node>,<node>: the points laid on the real windscreen (the cloth's face, a hand).
       Body: Piece= the car's end (0 Front, 1 Rear), Job= (0 Old, 1 New), Lead=1 the new piece's man whose PieceNode
       carries it; GrabAt, OffAt, ClearAt, LaidAt (in Plug), ScrewedAt, WaitAt, LeaveAt (in Unplug: up from his work,
       his wait at the car's end begins; his walk away from it), PickAt (in Back); LiftAt, FitAt (in Go), ClearAt (in
       Back: past the old piece's man's way to the car, his next round waits for it), AfterOld=1 (home only once the
       old piece's man has left the car's end and is back where he waits: their ways cross), JackCross= the air-jack
       man's steps behind the car whose places cross his ways (Go: to the valve, Steady: at it, Plug: aside, Unplug:
       back to it and away, Back: home; crew_jobs.c clear_of_jack). Corner: ClearAt (clear of his wheel on his way
       back, in Unplug). Carrier: CloseAfter, his Close not before his gun man's has run that long. Gun, Carrier:
       Clear=1, his Signal2 takes him out of the car's way as it leaves (the GT set's far side: the car turns out
       across it at once), the release not before its end (crew_min_stop); OutAtTurn=1, he waits in the garage and
       comes out at his turn (the GT set's wheel men: at his place as his side's first wheel goes up, never before
       the car stands); OutAfter, a carrier's way out that long after his gun man's (s: their ways made for one
       another). */
    int piece_end, job, lead;
    char piece_name[64], glass_names[2][64];
    int piece_node, glass[2][4]; /* the glass points: the node, then its arm's upper arm, forearm and hand (-1 none) */
    float plug_at, off_at, grab_at, clear_at, laid_at, screwed_at, pick_at, lift_at, fit_at, close_after;
    float reach_at; /* an old piece's man: when his walk reaches the car's end in his Go and his Unplug (ReachAt) */
    float leave_at; /* and when he walks away from it in his Unplug (LeaveAt; none: from ScrewedAt) */
    float wait_at;  /* and when his wait there begins, up from his work (WaitAt; none: he never waits longer) */
    int after_old;  /* a new piece's man: home once the old piece's man is back where he waits (AfterOld) */
    int clear;      /* a two-wheel man whose Signal2 takes him out of the car's way out (Clear) */
    int home_early; /* his way home (Back) stays clear of the car's place: home before the release in a long stop
                       (HomeEarly; crew_steps.c home_at) */
    int out_turn;   /* a two-wheel man out of the garage only at his turn (OutAtTurn) */
    float out_after; /* a carrier's way out that long after his gun man's (OutAfter, s; < 0 none) */
    /* a side's wheel work (crew_steps.c side_times), each moment in a step's clip, < 0 none (the clip's end): the
       carrier's FreeAt/FreeAt2, in his gun man's Work, the old wheel off its hub and far enough on its way for the new
       one to come in (his Mount starts then), and his OnAt/OnAt2, in his Mount, the new wheel home on its hub and his
       hands off it (the gun man screws from then); the gun man's DoneAt/DoneAt2, his part of his Work over (the rest
       of the clip only the old wheel rolling on to where it lies: crew_frame.c wheel_spans). [0] the first wheel's,
       [1] the second's. */
    float free_at[2], done_at[2], on_at[2];
    int jack_cross; /* the air-jack man's steps that cross his ways (JackCross: bits 0 to 4, Go to Back) */
    /* when he is at the front of the stall, on the nose's crew's way there (Ahead=Step:from:to, his step's own
       seconds; to < 0: to the step's end; from < 0: never): crew_jobs.c front_walks */
    float ahead[S_STEPS][2];
    int has_ahead;
} Role;

typedef struct Seg {
    int step;
    float a, b, rate;
    /* A walk home with a wheel after a stop that ended early (Inst.trip; else all 0): the step's own time at a (its
       clips played from there), the man moved whole in his data frame (x, z) by d0 at a, then towards d1, reached at rb
       (smoothly), its trip (1 + the trip's index, 0 none) and its part (1 the step that picks the wheel up, 2 the walk
       home), the clock the wheel leaves its place in his hands (< 0: in his hands from a). round: a damage crew's
       man's round of the stop its step belongs to (body_segments: 0 the first, and every other man's). */
    float off, d0[2], d1[2], rb, lift;
    int trip, part, round;
} Seg;

/* A man's walk home with one of the car's wheels after a stop that ended early ("A stop that ends early", trips_plan):
   the wheel (the object), whether it was in his hands then; the step that picks it up from where it lies (-1: the walk
   home picks it up itself, or it is in his hands), from its own time pick_off (the span of the plan that took it there)
   to pick_carry (up in his hands), the wheel leaving its place at pick_lift; the walk home (Back, Cancel) from home_off
   (0, or its own carry time when the wheel is already in his hands), the wheel leaving its place at home_lift; the
   moves of the man for each (data frame x, z: from where he stands to the clip's place, then so that his hands meet the
   wheel), and, out again for it, the move his Out ends with (od: where that step begins). */
typedef struct Trip {
    int obj, held, pick, home;
    float pick_off, pick_lift, pick_carry, home_off, home_lift;
    float pd0[2], pd1[2], hd0[2], hd1[2], od[2];
} Trip;

/* Port tool (journal, crew_bodies.c): a capsule of a man's body (world), its radius at each end. */
#define BODY_BONES 20 /* the bones a man's parts are measured from (k_body_bones) */
/* those bones (Set.body_bone) */
enum {
    BB_PELVIS, BB_SPINE2, BB_SPINE3, BB_HEAD, BB_UPPERARM_L, BB_UPPERARM_R, BB_LOWERARM_L, BB_LOWERARM_R, BB_HAND_L,
    BB_HAND_R, BB_FINGERS_L, BB_FINGERS_R, BB_THIGH_L, BB_THIGH_R, BB_CALF_L, BB_CALF_R, BB_FOOT_L, BB_FOOT_R,
    BB_BALL_L, BB_BALL_R
};
#define BODY_PARTS 19 /* his parts: his head, his trunk's four, each arm's three, each leg's four */
typedef struct Capsule {
    float a[3], b[3], ra, rb;
} Capsule;

/* A man's foot kept where it came down (crew_feet.c feet_keep): down, at w (world); a step of its own since step_t (< 0
   none) from from to w; the move its leg made last frame (d, his data frame) and, once it lifts, that move fading out
   from free_t (< 0 none). */
typedef struct FootKeep {
    int down;
    float w[3], from[3], d[3], free_d[3];
    float step_t, free_t;
} FootKeep;

typedef struct Man {
    int on;            /* drawn this frame */
    int props_on;      /* its role's Props drawn (the step is one of its PropsSteps) */
    int props_said;    /* the props' state the journal said last */
    int push_side;     /* man_clear: the side of the car's box he was moved out by (-1 none yet) */
    float push;        /* how far (m), the most this stop: he is never put back into the car */
    float push_w[2];   /* that move in the world (x, z): the wheel he carries goes with him */
    float blend_a, blend_len; /* the start of the step his pose was last blended into, that blend's length (crew.c) */
    float model[16];   /* data frame -> world */
    int flip;          /* the model turns the faces over */
    float centre[3];   /* world, for the view's tests */
    float face[3];     /* world: the way his hips face, level (port tool: the test word crewcam's view) */
    float top[3];      /* world: his highest joint this frame (a head, a raised hand or tool; the fuel trolley's boom's room,
                          journal), top_ok 0 not known */
    int top_ok;
    float vis[3], vis_r; /* the sphere the views test (world): around his centre, his fuel trolley's too */
    float ground[3];   /* the blob shadow's centre */
    float *pal;        /* the palettes of its role's chunks, rows (12 floats a bone) */
    int pal_cap;
    /* the processor's path (~Pit Crew CPU Skinning): his role's chunks' vertices this frame, a buffer each */
    unsigned dvbo[MAN_CHUNKS], dframe[MAN_CHUNKS];
    /* a damage crew's man: his PieceNode in the world this frame (crew_jobs.c), the step and its clip's time then */
    float piece_w[16];
    float lance_car[16]; /* the lance in the car's frame from the moment it went in (lance_in) */
    int lance_in;
    struct CrewRope *rope; /* his hose's points (crew_rope.c), 0 until first drawn */
    int piece_step;
    float piece_t;
    /* port tool (journal, crew_bodies.c): his parts this frame, his hips (world), measured this frame */
    Capsule part[BODY_PARTS];
    float part_mid[3], part_r; /* round them all: his hips and the farthest part's reach from them */
    int parts_on;
    /* his feet (crew_feet.c): each kept on the ground, the clock they were last kept, his data frame's origin then, the
       foot whose turn it is to step first (the other one stepped last) */
    FootKeep foot[2];
    float foot_t, foot_o[3];
    int foot_next;
    /* his life (crew_life.c): his hips' place (world) and the clock last frame, his speed there (m/s, level); his
       glance at a man of his crew coming by or at his car moving: whom (a role, -1 the car), its weight, how long it
       has been held, his time on his work since the last one */
    float was[3], was_t, speed;
    int glance_who;
    float glance_w, glance_held, glance_rest;
} Man;

/* The damage crew's stop (crew_jobs.c): the car's pieces knocked off and hanging seen from the call until the service
   starts (the AI's car is mended at its service's start), its repair then, the ends whose pieces its men replace and
   each end's pieces' middle in the set's frame; this frame's pieces drawn and those of the car left out. */
#define JOB_PIECES 16
#define NEAR_EPS 16 /* port tool (journal): two men too near each other, this many pairs at once at most */
/* Port tool (journal): two men too near each other (crew_jobs.c near_journal), from when they came that near (t0) until
   they are far enough again: the roles, their steps at the nearest, the nearest (m), when and their places then (set
   frame x, z). */
typedef struct NearEp {
    unsigned char a, b, sa, sb;
    float d, t, t0;
    float pa[2], pb[2];
} NearEp;
typedef struct JobStop {
    unsigned gone, semi;
    int level, susp_job, ends, ends_ok;
    /* the ends the repair mends without a piece to replace (its body's dents, crew_jobs.c jobs_view: bits as ends), and
       the dents' middle at each end before the service (CrewView.dent_ends, dent_mid) */
    int dents, dent_ends;
    float dent_mid[2][3];
    float repair_t;
    float end_c[2][3];
    int rounds[2];                          /* each end's rounds (crew_job_rounds) */
    unsigned round_bits[2][CREW_BODY_ROUNDS]; /* and each round's pieces */
    /* each end's old pieces laid down beside the garage: its old piece's man's node there (end_pieces), laid_ok the
       ends it was seen at */
    float laid[2][16];
    int laid_ok;
    int npiece;
    CrewPiece piece[JOB_PIECES];
    unsigned on_car; /* the pieces (bits of piece's index) fitted, moving with the car: none of the crew's checks */
    unsigned hide;
    unsigned mended; /* the ends the men have mended in the drawing this frame (bit 0 the front, 1 the rear) */
    unsigned cut;    /* the halves the air tore off the pieces (CrewView.cut) until the service starts */
    /* port tool (journal): each two men's nearest this stop out of the garage below NEAR_LOG_M, in cm + 1 (0: never) */
    unsigned char near_cm[ROLES_MAX][ROLES_MAX];
    NearEp near_ep[NEAR_EPS]; /* and the pairs too near each other now */
    int near_n;
} JobStop;

/* Port tool (journal, crew_checks.c): one check's tally over a stop: frames of a man or an object in what it checks,
   the deepest (m), when, whose (a role, -1 a wheel, -2 a damage crew's piece) and which point. */
typedef struct CheckHit {
    int n, who;
    float depth, t;
    const char *what;
} CheckHit;

/* The stop's checks: past the fast lane's edge, in the car's way in and its way out, through the windscreen; the
   windscreen man's frames by the car, those with his cloth's face on the glass and the span it covered (across from
   and to, up from and to); out_by: the way out's, each man's (role) and the wheels' and pieces' (after the roles).
   said: told in the journal. */
#define CREW_CHECK_THROUGH_M 0.01f /* m: a point this far under the glass is through it */
/* Port tool (journal, crew_bodies.c): one pair's tally over a stop: its frames deeper than the touch, the deepest (m),
   when, the two parts (or a tool's box, a wheel's holder, another instance) and the two steps (or roles) then. */
typedef struct BodyHit {
    int n;
    float depth, t;
    short pa, pb, sa, sb;
    short at_cm[4]; /* the set's x and z (cm) of its two things' middles at the deepest frame (hit_place) */
} BodyHit;
/* The stop's bodies: each two men of the crew (men[a][b], a < b), each wheel (OBJS' index) and each man's tools (by
   their man) into each man, this crew's men into another crew's men and car, each man, wheel and piece out of the box
   (its lane-side edge box_edge across from the car's middle), each man and the wheels into his own car's box as it
   comes in and as it leaves. */
#define SWEEP_BINS 28
#define SWEEP_FROM_M -9.0f
#define SWEEP_STEP_M 0.5f
typedef struct BodyChecks {
    BodyHit men[ROLES_MAX][ROLES_MAX], wheel[OBJS][ROLES_MAX], tool[ROLES_MAX][ROLES_MAX];
    BodyHit other_men, other_car, out_man[ROLES_MAX], out_wheel[OBJS], out_piece;
    BodyHit car_in[ROLES_MAX + 1], car_out[ROLES_MAX + 1]; /* into its own car coming in, leaving (the last: a wheel) */
    /* each man's anchor moved by his box's limits (crew_frame.c keep_in_box): frames, the most, which limit (0 the
       lane-side edge, 1 the front, 2 the back), his step; the clock of the last frame counted */
    BodyHit kept[ROLES_MAX];
    float kept_at[ROLES_MAX];
    /* each man's feet on the ground (crew_bodies.c feet_slide): where each planted foot's ball came down (planted 0
       when it is off the ground); how far one has moved from there, the most (pa the foot, 0 his left), on any frame
       and on a frame his place was kept inside the box; the clock he was last measured at (a man posed again after
       frames unposed, far from the view, comes down afresh) */
    float plant[ROLES_MAX][2][3], plant_t[ROLES_MAX];
    float other_car_at[2]; /* that other car's middle at the deepest of other_car (this set's x across, z along) */
    unsigned char planted[ROLES_MAX][2];
    BodyHit slide[ROLES_MAX], kept_slide[ROLES_MAX];
    float box_edge, box_end[2], car_end[2]; /* the box's lane-side edge across, its ends and its car's (the set's z) */
    /* the ground the cars covered coming in (0 his own, 1 the neighbours' to theirs) and his own leaving (2), across
       (lowest, highest x) by SWEEP_STEP_M along the set's z from SWEEP_FROM_M */
    float sweep[3][SWEEP_BINS][2];
    int sweep_n[3][SWEEP_BINS];
} BodyChecks;
typedef struct CrewChecks {
    int said, glass_frames, on_glass;
    CheckHit lane, way_in, way_out, glass;
    CheckHit out_by[ROLES_MAX + 2];
    float cov[4];
    BodyChecks body;
} CrewChecks;

/* Port tool (journal, crew_bodies.c): a tool's box as drawn this frame (world frame, unit axes; its half sizes), the
   set's box (Set.tools) and its man. */
typedef struct BodyTool {
    int box, role;
    float m[16], half[3];
} BodyTool;

typedef struct Inst {
    int live;
    int set;    /* its set (g_crew_sets): its car's kind's, taken at the call */
    int posed;  /* its men were posed this frame (CrewView.near): its wheels in their hands are known */
    float pose_clock; /* the session's clock they were posed at */
    int paced;  /* ~Pit Crew Sets The Minimum Stop at the call: the gestures at the set's pace, the stop waits for them */
    float pace;
    int logged; /* the log's lines of this stop: 1 called, 2 the service's times, 3 its plan once the car left */
    CrewView v;
    /* t_cut: the stop ended before its men were back (crew_set, "A stop that ends early"): each man's steps up to then,
       then his way back (seg_cut); 0 none. clock_off: added to the session's clock once a new session's clock went back
       during that walk (its steps keep their own clock). */
    float t_call, t_app, t_cut, t_left, clock_off;
    /* t_lower: a GuideLead lollipop man's guide's start (crew_steps.c crew_guide_start); 0 not yet */
    float t_lower;
    /* The service's windows as last seen during it: after the release the game's (or the AI's) jacks and fuel clocks are
       gone, but the men's steps (Done, Back) and the wheels put down still follow what was done. */
    int kept;
    float up[4], down[4], fuel0, fuel1, t0, release;
    int filler_said; /* the journal gave the fuel man's place on the filler */
    int hubs_said;   /* the journal gave the real car's hubs against the set's */
    float lift_said; /* the clock the journal last gave the car's hubs' heights (test word "crewlift") */
    int held_said;   /* the journal said the car is in its garage, the men held at their posts */
    unsigned back_said; /* the journal said the man back in the garage, gone (bit per role) */
    int tool_said[ROLES_MAX]; /* the journal gave the man's tool on the real car (bit per wheel slot) */
    float tool_best[ROLES_MAX][2], tool_best_t[ROLES_MAX][2], tool_res[ROLES_MAX][2][3]; /* the tool's tip nearest its contact,
                                                                                            when, its place against the real one then */
    /* port tool: before the service, how far each man's frame went from the stall's mark and the car from it (the men
       stay at the stall while the car comes: journal at the service's start) */
    float pre_man, pre_car;
    int pre_who, pre_said;
    /* The car's wheels the crew handles: each object's state this frame (0 none: on its hub or not there; 1 off the hub and
       drawn at place; 2 an old one taken away, 3 a new one on its hub), its hub's frame latched (the car's wheel centre in
       the world: an old one's until it leaves the hub, a new one's until it is on), the journal's last state. */
    int ostate[OBJS], osaid[OBJS], ohold[OBJS];
    float oplace[OBJS][16], ohub[OBJS][16];
    /* a wheel let go on the ground (ground_keep): its place in the world as it landed (oground_ok), the span that left it
       there (oground_by, 0 a stop that ended early) and the clock then */
    float oground[OBJS][16], oground_t[OBJS];
    int oground_ok[OBJS];
    const CarryDef *oground_by[OBJS];
    /* each place's ground (crew_wheel_carry): the clips' wheel's lowest point above the stall's ground, the weight of
       the real ground under it (1 resting, 0 at a hub or high in the hands) */
    float olift[OBJS], ogw[OBJS];
    /* this frame's real car in the set's frame (real_frame): each set wheel's real centre, the fuel man's filler */
    int rh_ok, rfill_ok;
    float rh[4][3], rfill[3];
    int stopgo, mirror;
    float t0_seen;
    float delta[ROLES_MAX][3];
    /* each man's step out of a moving car's way (crew_feet.c feet_yields: the set's x, z), where it takes him (the
       same), the clock it was last made, the deepest this stop (its why: 0 his car coming in, 1 leaving, 2 a
       neighbour's) and when */
    float yield[ROLES_MAX][2], yield_to[ROLES_MAX][2], yield_t, yield_most[ROLES_MAX], yield_most_t[ROLES_MAX];
    /* each man's move in off the fast lane, and when it was last eased (crew_frame.c lane_in) */
    float lane_pull[ROLES_MAX], lane_pull_t[ROLES_MAX];
    int yield_why[ROLES_MAX];
    /* its car's motion (crew_feet.c feet_car_motion: its box's middle, its heading, their rates, the world's x, z),
       the clock then, car_ok 0 none yet */
    float car_p[2], car_yaw, car_v[2], car_w, car_t;
    float car_a; /* and its speed's rate (m/s2, along its way: a car starting off is looked at as it gathers speed) */
    int car_ok;
    /* each man turned about the stall's mark at his post, radians (front_turns: a lollipop man whose post is inside the
       garage's front), the turns made for this call (turn_ok) */
    float turn[ROLES_MAX];
    int turn_ok;
    /* how far ahead the lollipop man's turn took his post (front_turns): the men crossing ahead of the car (Role.ahead)
       pass that much farther ahead, in front of him */
    float ahead_push;
    Man man[ROLES_MAX];
    /* crew_test_clock's moments: the clock last seen, the service's start and release, the crew gone, its call */
    float tc_now, tc_t0, tc_rel, tc_gone, tc_call;
    int tc_have;
    int men_out; /* its men not yet gone back into the garage (its roles shown), -1 not counted yet */
    /* A stop that ends early (trips_plan): each man's walks home with the car's wheels left out of their hubs; each
       wheel then (omode: 0 as it was when the stop ended, its state cut_state at its place orest; 1 as its steps
       carry it, a man already on his way home with it; 2 brought home by its trip otrip = role x TRIPS + k), the place a
       wheel was in when a walk home took it in his hands (olatch, olatch_seg its step, olatch_ok); omove: the snapshot's
       distance a wheel in a man's hands has moved since his span took it (trips_plan). */
    Trip trip[ROLES_MAX][TRIPS];
    int ntrip[ROLES_MAX];
    /* cut_wait: each man's wait at his post after the cut before his way home (trips_plan: their ways kept apart) */
    float cut_wait[ROLES_MAX];
    int omode[OBJS], otrip[OBJS], cut_state[OBJS], olatch_ok[OBJS], olatch_seg[OBJS];
    float orest[OBJS][16], olatch[OBJS][16], omove[OBJS];
    CrewTrolley *trolley; /* the fuel man's trolley (Role.rig): its gun and hoses this stop; 0 until drawn */
    JobStop job;
    CrewChecks chk;
    BodyTool *tool_now; /* port tool (journal, crew_bodies.c): this frame's tools as drawn */
    int ntool_now, tool_cap;
} Inst;

/* ~Pit Crew Team Colours (crew_team_livery): a material the meshes crew.ini TeamSuit= / TeamHelmet= / TeamTool= name are
   drawn with, its neutral map at the coloured maps' side (RGBA) and the motif's region of each texel (0 the map's own, 1
   to 3 the suit's and the helmet's, 4 and 5 the tool's: k_team_colour), each region's mean brightness in the neutral map */
#define TEAM_MATS 4
#define TEAM_PARTS 8
#define TEAM_SUIT 0
#define TEAM_HELMET 1
#define TEAM_TOOL 2
#define TEAM_REGIONS 6
typedef struct TeamSet {
    int mat, w, h;
    uint8_t *reg, *rgba;
    float lref[TEAM_REGIONS];
} TeamSet;

/* Port tool (test word "crewposes"): how many bones the pose dump writes (k_pose_bones). */
#define POSE_BONES 21
/* Port tool (journal, crew_bodies.c): a box of a man's tool: his role, the bone it moves with (its frame), whether it
   is one of his Props (drawn only in their steps), its mesh's vertices' extent in that bone's frame. */
typedef struct ToolBox {
    int role, node, prop;
    float lo[3], hi[3];
    char mesh[32];
} ToolBox;
typedef struct Set {
    int loaded;
    char name[64], dir[PATH_CAP];
    int garage_right;
    float hub[4][3];
    int has_filler;
    float filler[3];
    /* [Set] Tyre=radius,half width: the clips' car's wheel (the wheel node at its centre, its axle the node's x) */
    int has_tyre;
    float tyre[2];
    /* [Set] ArmL / ArmR=<upper arm>,<forearm>,<hand>, Spine=<node>, Hips=<node>: the skeleton's arms (a two-bone reach
       to the real car's nut, wheel and filler), the node the upper body leans at, the man's middle; -1 none */
    char arm_names[2][3][48], spine_name[48], hips_name[48];
    int arm[2][3], spine, hips;
    /* [Set] Life=<hips' sway>,<chest>,<left shoulder>,<right shoulder>,<neck>,<head>: the joints the men's life turns
       (crew_life.c); -1 each one not named */
    char life_names[LIFE_JOINTS][48];
    int life[LIFE_JOINTS];
    /* [Set] LegL / LegR=<thigh>,<shin>,<foot>: the skeleton's legs, its feet kept where they stand as a man is lowered
       (the GT set's fuel man on a real filler lower than the clips': crew_jobs.c filler_reach); -1 none */
    char leg_names[2][3][48];
    int leg[2][3];
    /* each new wheel's node turn on its hub in the clips (the end of a Carry span that puts it on), column-major 3 x 3:
       the node's frame against the wheel's own (wheel_frame) */
    float hub_turn[4][9];
    int kind;             /* [Set] Kind: 1 Open (open-wheelers), 0 Closed, -1 any (~Pit Crew Car Kind picks the set) */
    int tyres_after_fuel; /* [Set] TyresAfterFuel=1: the car lifted and its tyres changed once the fuel is in (GT) */
    float pace;           /* [Set] Pace=: the gestures' speed (0: the port's choice, ~Pit Crew Closed-Wheel Pace...) */
    /* [Set] Screen=: the clips' car's windscreen (its middle on the glass, its outward normal, its width and length up
       the glass, how far its middle bulges out of its side edges' line); Jack=: its air jack's coupling, Back=: its
       back */
    int has_screen, has_jack, has_back;
    float screen[9], jack[3], back;
    /* [Set] FrontRoom=: the room the men crossing ahead of the clips' car take ahead of its front (their farthest
       reach; 0: none); a real box shorter than that ahead of its car puts the lollipop man back beside its nose */
    float front_room;
    /* [Set] PieceFront=, PieceRear=: the middle of the clips' car's pieces its damage crew replaces at each end */
    int has_piece[2];
    float piece_c[2][3];
    int nodes;
    Node node[NODES_MAX];
    int order[NODES_MAX]; /* parents first */
    int nclips;
    Clip *clips;
    int nsamp;
    Sampler *samp;
    float *keys; /* every sampler's values and times, in one block (set_clips) */
    int16_t *qkeys; /* and the rotations a model gives in 16 bits, in another */
    int nmats;
    Mat *mats;
    int nchunks;
    Chunk *chunks;
    int nroles;
    Role role[ROLES_MAX];
    int cpu;              /* the processor turns the vertices (~Pit Crew CPU Skinning, or a program refused) */
    unsigned lv_mask;     /* [Set] Livery=: the pit crew's livery slots its materials wear (bit k: CREW_LIVERY_FIRST + k) */
    int team_n;           /* the materials coloured (~Pit Crew Team Colours) */
    TeamSet team[TEAM_MATS];
    int team_parts;       /* [Set] TeamSuit=, TeamHelmet=: the meshes the motif colours, and their part (TEAM_SUIT...) */
    int team_named;       /* a TeamSuit= or TeamHelmet= line was read, even empty: no default meshes (team_build) */
    char team_mesh[TEAM_PARTS][48];
    int team_kind[TEAM_PARTS];
    int tris_role[ROLES_MAX];
    unsigned blob;        /* the men's blob shadow map */
    int pose_bone[POSE_BONES]; /* the bones the pose dump writes (k_pose_bones), -1 absent */
    /* port tool (journal, crew_bodies.c): the bones a man's parts are measured from (k_body_bones; body_ok: all
       there), and the boxes of the men's tools (their meshes prop_*, bone by bone) */
    int body_bone[BODY_BONES], body_ok;
    ToolBox *tools;
    int ntools, tools_cap;
} Set;
extern Set *g_cur;
#define g_set (*g_cur)
extern int g_journal_all;
#define JOURNAL(slot) ((slot) == 0 || g_journal_all)
/* Port tool (test word "crewposes"): the men's bones the pose dump writes, by name (crew_frame.c pose_dump). */
extern const char *const k_pose_bones[POSE_BONES];
extern int g_pose_dump;
void pose_dump(int r, float now);

/* ---- the roles' geometry: their meshes in chunks of GFX_SKIN_BONES bones at most ---- */

typedef struct Build {
    int mat;
    int nb;
    int16_t node[GFX_SKIN_BONES];
    float ibm[GFX_SKIN_BONES][16];
    float *v;      /* 8 floats */
    uint8_t *jw;   /* 8 bytes */
    uint16_t *idx;
    int vcount, vcap, icount, icap;
} Build;

/* The man out of the car's box (CrewView.box_lo, box_hi on car_m, the car as drawn, wheels included; CLEAR_M more for
   his body): moved whole, his pose kept, by the side of the box nearest to him the first time he is in it (latched: the
   side does not flip as he walks), as far as he is in it, the most of that walk. Only in his garage idle and his walk
   back (Garage, Back, Cancel; back in the garage he is gone): at the stall the men work at the car itself, and a man
   whose stop ended early (Inst.t_cut) while the car still stands at its stall (handed to the AI, which drives it away)
   walks back from his post at it, cleared once the car has left it (LEAVE_M). */
#define SPACE_M 0.55f /* m between two men moved out of the car */

/* crew.c: * The animated pit crew. */
/* crew_life.c: the men's life over their clips, the angles (degrees) of a man's at a moment, turned onto his joints
   as his skeleton is posed (crew.c man_pose). */
typedef struct CrewLife {
    float deg[LIFE_JOINTS];
    float look[3], look_w; /* his glance (crew_life_glance): its target in his data frame (the set's), its weight */
} CrewLife;
int crew_life_idle(int step);
void crew_life_at(CrewLife *L, int slot, int r, float now, float idle);
void crew_life_glance(Inst *in, int r, float now, CrewLife *L);
void crew_life_moved(Man *m, float now);
void crew_life_turn(const CrewLife *L, int node, float *local);
void crew_life_phases(int slot, Seg segs[ROLES_MAX][SEGS], const int nseg[ROLES_MAX]);

extern const char *const k_step[S_STEPS];
extern const uint8_t k_loop[S_STEPS];
extern const char *const k_anchor[A_NONE];
extern Set g_crew_sets[SETS_MAX];
extern int g_nsets;
extern Inst *g_inst;
extern int g_ninst;
extern int g_test_mirror;
extern int g_ground_log;
void set_use(int k);
Inst *inst_of(int slot, int make);
extern float g_local[NODES_MAX * 10], g_prev[NODES_MAX * 10], g_world[NODES_MAX * 16];
extern int g_quiet;
extern int g_snap;
void crew_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void m_trs(float m[16], const float t[3], const float q[4], const float s[3]);
void m_mul(float out[16], const float a[16], const float b[16]);
void m_point(const float m[16], const float p[3], float out[3]);
void m_inv(float out[16], const float m[16]);
void pal_rows(float *o, const float M[16]);

/* crew_load.c: a crew set read. */
int node_index(const cgltf_data *d, const cgltf_node *n);
void sample(const Sampler *s, float u, float *out);
float extras_number(const cgltf_extras *e, const char *name, float def);
void material_make(Mat *m, const char *name, const char *map);
const cgltf_image *image_bytes(const cgltf_data *d, const cgltf_texture *t, const uint8_t **bytes, size_t *size, const char **name);
unsigned image_make(const cgltf_data *d, const cgltf_texture *t);
void chunk_finish(Build *b, int role);
void role_primitive(const cgltf_data *d, const cgltf_node *nd, const cgltf_primitive *pr, int role, Build *b, int mat_base);
int set_for(int kind);
void node_world(int clip, float t, int node, float out[16]);
int node_named(const cgltf_data *d, const char *name);

/* crew_colours.c: ~Pit Crew Team Colours. */
void team_line(const char *val, int kind);
void team_free_set(void);
void team_free(void);
extern int g_ntmaps, g_tmaps_cap;
extern uint64_t g_team_us;
extern unsigned g_team_bytes, g_team_cars;
void team_build(const cgltf_data *d);
unsigned team_tex(int slot, int set, int mat);

/* crew_trolley.c: the fuel trolley in the crew. */
int trolley_load(Role *ro, int r, Build *b);
void trolley_nozzle_rest(Role *ro);
void man_top(const Role *ro, Man *m);
void trolley_report(Inst *in, const Role *ro, int slot);
void trolley_frame(Inst *in, const Role *ro, Man *m, const Seg *sg, float now, int slot);

/* crew_steps.c: the steps. */
int role_in_stop(const Role *ro, int stopgo, int mode);
float clip_dur(const Role *ro, int step);
float set_pace(const Set *S, int car_kind);
float release_at_s(const Set *S, const Role *ro);
float unplug_at_s(const Set *S, const Role *ro);
/* The set's frame at the stall in the world (no man's anchor: base_frame before the service), crew_trolley.c. */
void stall_model(const Inst *in, float out[16]);
/* What a hose of a man stays out of, in the set's frame (set_of_world: the world to it; E: his data frame to it): the
   car's box as drawn and his trunk and legs (crew_trolley.c). */
struct HoseWorld;
void hose_world_of(const Inst *in, const Role *ro, const float set_of_world[16], const float E[16],
                   struct HoseWorld *w);
/* A man's hose (Role.rope) moved as a soft hose this frame, its nodes put where it lies (crew_rope.c); its memory. */
void rope_pose(Inst *in, const Role *ro, Man *m);
void rope_free(Man *m);
int segments(const Inst *in, const Role *ro, int role, Seg *s);
int seg_clip(const Role *ro, const Seg *sg, float t, float *ct);
void pose_at(const Role *ro, const Seg *sg, float t, float *out);

/* crew_frame.c: an instance's frame. */
void real_hubs(const Inst *in, float hub[4][3]);
void base_frame(const Inst *in, float when, float rows[9], float place[3]);
/* The box's limits in the set's frame (lane-side edge, front and back ends) and the real car's front and back there
   (crew_bodies.c); a man's middle kept at least BOX_KEEP_M inside them (his body, his arms: keep_in_box). */
int crew_box_limits(const Inst *in, float lim[3], float car_ends[2]);
/* A point's distance to the segment from a to b (crew_jobs.c). */
float seg_point_dist(const float a[3], const float b[3], const float p[3]);
#define BOX_KEEP_M 0.30f
/* m: two men's hips at least this far apart (the author's rule; else said, port tool: crew_jobs.c) */
#define APART_M 0.6f
void bodies_kept(Inst *in, int r, float moved, int side, int step);
float delta_one(const Seg *sg, float t, int k);
void model_walk(Inst *in, const Role *ro, int r, float t, const Seg *seg, int n, const float hub[4][3], float out[16], int slot,
                int walk);
void model_at(Inst *in, const Role *ro, int r, float t, const Seg *seg, int n, const float hub[4][3], float out[16], int slot);
float front_near(const CrewView *v, float z);
void front_turns(Inst *in, const float hub[4][3], int slot);
void real_frame(Inst *in);
void tool_journal(Inst *in, const Role *ro, int r, const float hub[4][3], int slot);
float clip_abs(const Role *ro, const Seg *seg, int n, int clip, float t, int *step);
void objects_frame(Inst *in, int slot, Seg segs[][SEGS], const int *nseg, const float hub[4][3]);
void m_blend(float out[16], const float a[16], const float b[16], float s);

/* crew_early_end.c: a stop that ends early. */
void trips_plan(Inst *in, int slot, int mode, float E);

/* The game's jacks lift a wheel over 0.6 s, up to its window's full lift (spec_stands 11.2). */
#define JACK_RAMP_S 0.6f

/* crew_steps.c: the pieces of a man's plan the jobs' plans share. */
float inst_pace(const Inst *in);
float clip_dur_s(const Set *S, const Role *ro, int step);
/* A moment of a step's clip (PlugAt...) within it; its end when not given (< 0) or past it. */
float moment_s(const Set *S, const Role *ro, int step, float at);
int seg_add(Seg *s, int n, const Role *ro, int step, float a, float b, float rate);
float once_end(const Role *ro, int step, float a, float rate);
int seg_back(Seg *s, int n, const Role *ro, float b0);
float home_at(const Inst *in, const Role *ro, float last, float L);
float crew_left_at(const Inst *in);
/* When the first of the wheel men crossing ahead of the car on their way out leaves the garage (INF: none). */
float crew_crossers_out(const Inst *in);
float crew_far_clear(const Inst *in);
/* When the last of those wheel men is at his first wheel (his way out over), -INF none (the service started). */
float crew_crossers_by(const Inst *in);
/* When the wheel men of the set's wheel w's side are out at their places, -INF none works (the service started). */
float crew_side_out_by(const Inst *in, int w);

/* crew_jobs.c: the GT set's windscreen, air-jack, damage and corner men. */
int jobs_role_on(const Inst *in, const Role *ro);
/* The rounds of an end's damage crew this stop (body_times: one piece a round, as many as end within the game's
   repair time), 0 before the service starts. */
int jobs_rounds(const Inst *in, int end);
int jobs_segments(const Inst *in, const Role *ro, Seg *s, int n, float out_end, float L);
/* A damage crew's man's steps (K_BODY): in the garage until the car stands, then out at his turn, his walk out over as
   his first walk to the car's end starts (never before the call), and his work; with nothing to do, in the garage. */
int jobs_body_segments(const Inst *in, const Role *ro, int role, Seg *s, float L);
float jobs_corner_clear(const Inst *in, int w);
float jobs_lift_ready(const Set *S, const CrewStop *s, int mode, float p);
float jobs_repair_need(const Set *S, const CrewStop *s, int mode, float p);
int jobs_anchor(const Inst *in, const Role *ro, int anchor, const float hub[4][3], float a_ref[3], float a_real[3]);
void jobs_view(Inst *in);
void jobs_reach(Inst *in, const Role *ro, int r, Man *m, const Seg *sg);
void jobs_frame(Inst *in, int slot, Seg segs[][SEGS], const int *nseg);
/* A world point against the real windscreen (port tool): its place across and up the glass, its height over the glass
   there (< 0 under it); 0 without the measure. */
int jobs_glass_at(const CrewView *v, const float w[3], float *x, float *u, float *h);
/* A world point in the set's frame of the instance (crew_frame.c). */
void crew_world_to_set(const Inst *in, const float w[3], float out[3]);

/* crew_checks.c (port tool, journal): man r's bones this frame (g_world, his step), the wheels, pieces and trolley this
   frame, the stop's report once the car has left its box (ended: the crew's end, said whatever the phase). */
void checks_man(Inst *in, const Role *ro, int r, const Man *m, int step);
void checks_objects(Inst *in);
void checks_report(Inst *in, int slot, int ended);
/* crew_bodies.c (port tool, journal): man r's parts and tools this frame (g_world just posed); each frame the crew's
   men, tools and wheels against one another, the other crews and the box (all posed); the stop's report; at the set's
   load its bones and each role's tools' boxes (a mesh of its own: prop, one of its Props). */
extern const char *const k_body_bones[BODY_BONES];
void bodies_man(Inst *in, int r, Man *m);
void bodies_frame(Inst *in, int slot, Seg segs[][SEGS], const int *nseg);
void bodies_report(Inst *in, int slot);
struct cgltf_data;
struct cgltf_node;
void bodies_load(const struct cgltf_data *d, int role, int prop, const struct cgltf_node *nd);
void bodies_bones(const struct cgltf_data *d);
/* crew_feet.c: each car's motion (once a frame, its crew's update), each man's step out of a moving car's way (his
   place's move, the set's frame, added to his anchor's at the frame's clock), his feet kept where they came down, and
   the stop's report of those steps (journal). */
void feet_car_motion(Inst *in);
float feet_car_arrival(const Inst *in);
void crew_guide_start(Inst *in);
void feet_yields(Inst *in);
void feet_yield_apply(const Inst *in, int r, float t, float d[3]);
void feet_keep(const Inst *in, Man *m);
void feet_report(const Inst *in, int slot);
/* crew_jobs.c: a limb bent so that its end moves by delta (its middle joint towards pole when about straight), a knee
   bent this much at most (radians: 158 degrees). */
#define KNEE_BEND_MAX 2.76f
void limb_reach(const int limb[3], const float delta[3], const float pole[3], float bend_max);
/* A man's step now in his plan (-1 none; crew_jobs.c). */
int step_now(const Seg *seg, int n, float now);
/* The wheels' names (FL FR RL RR, the set's). */
extern const char *const k_wn[4];
