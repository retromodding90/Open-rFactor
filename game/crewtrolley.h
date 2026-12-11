/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The fuel trolley (docs/PORTING.md "The fuel trolley of a private build"): a fuel rig of its own in place of a crew
 * set's fuel props, for the fuel man (crew.c, his role's Trolley= keys): a cart with a round tank, a mast and a boom,
 * all of it rigid, and two black hoses from the tank to the gun (crewhose.h). Its model is a sealed pack (crewpack.h),
 * opened only by the author's own build; without it the set's own props stay.
 *
 * The trolley stands where crew.ini puts it at the stall and never moves: its cart, tank, mast, boom and the tubes and
 * cables on them are one rigid body. Only the hoses and the gun move. Each hose leaves its own fitting on the tank (one
 * high on its side, one under it), the way the model lays it, and goes into the gun. At rest the gun lies on the cart's
 * lid, the hoses as the model lays them. When the fuel man's clips take the nozzle away from where they rest it
 * (crew.c), the gun goes from the lid to the clips' nozzle, and back when they put it down.
 */
#pragma once

#include "crewhose.h"

#include <stddef.h>
#include <stdint.h>

#define RIG_NODES_MAX 128
#define TROLLEY_STEPS 40 /* the steps a measure is kept for (crew.c's steps) */
#define TROLLEY_HOSES 2

/* crew.ini, a fuel man's [Role]: Trolley= and TrolleyLow= the packs (the full model, the light one of ~Pit Crew Low
   Model), TrolleyAt=x,y,z the mast's foot in the set's frame, TrolleyYaw= the trolley's turn about the vertical
   (degrees, from the set's +Z towards +X). */
typedef struct CrewTrolleyDef {
    char pack[64], pack_low[64];
    float at[3], yaw;
} CrewTrolleyDef;

/* The trolley of a set, read from its model once (crew.c). Places in the trolley's own frame (the mast's foot at its
   origin, y up, the boom along +Z) unless said. */
typedef struct CrewRig {
    int nodes;                             /* the model's nodes */
    int root, gun;                         /* the rigid trolley's node and the gun's */
    int hose[TROLLEY_HOSES][HOSE_NODES_MAX], npoint; /* each hose's bones, from its fixed end to the gun (as many each) */
    float rest[TROLLEY_HOSES][HOSE_NODES_MAX][3]; /* each hose's bones at rest (the gun on the lid) */
    float side_fix[TROLLEY_HOSES][3];      /* each hose's bone axis across it at its fixed end */
    /* in the gun's frame: where each hose enters the gun, the way it leaves the gun, its bone axis across it there */
    float gun_in[TROLLEY_HOSES][3], gun_dir[TROLLEY_HOSES][3], side_gun[TROLLEY_HOSES][3];
    float hose_len[TROLLEY_HOSES], radius; /* each hose's length (its bones' at rest), the hoses' radius */
    float gun_rest[16];                    /* the gun's frame at rest, on the lid */
    int nbox;
    HoseBox box[3];                        /* the cart, the tank, the mast */
    int has_boom;
    HoseBox boom;                          /* the boom with its rails, tube, stay and clamp (the hoses never reach it:
                                              its room above the car and the men, journal) */
    float place[16];                       /* the trolley's frame in the set's (TrolleyAt, TrolleyYaw) */
    int iterations;                        /* the hoses' constraint passes a step (fewer on the light model) */
    float local_centre[3], bound;          /* a sphere holding the model at rest: its centre in its frame, its radius */
    float centre[3];                       /* that sphere's centre in the set's frame */
} CrewRig;

/* What the fuel man gives the trolley each frame he is drawn with it. */
typedef struct CrewTrolleyIn {
    float now;                 /* the session's clock */
    float gun[16];             /* the clips' nozzle as the gun's frame (the set's frame): y its axis towards the hoses,
                                  z across its handles, its place the coupling's face */
    float lift;                /* 0: the gun on the lid; 1: at the clips' nozzle; between: on its way */
    HoseWorld world;           /* the car (its box) and the man's body (capsules) this frame; the trolley adds its own */
    int step;                  /* his step (the measures by step) */
} CrewTrolleyIn;

/* An instance's trolley (one per fuel man drawn with it). */
typedef struct CrewTrolley {
    int shown;                         /* posed last frame */
    float clock;                       /* the hoses' last step */
    float last_now, last_gun[16];      /* the last frame's clock and gun */
    float gun[16];                     /* the gun as drawn */
    HoseSim hose[TROLLEY_HOSES];
    /* the stop's measures (crew_trolley_report): restarts from calm hoses (a jump of the clock), each hose's farthest
       fixed end -> gun, the hoses' least room to each other; per step each hose's farthest fixed end -> gun, the lowest
       point of both, the first hose's middle; the cost */
    int restarts, frames, said;
    float chord_max[TROLLEY_HOSES], twins;
    float chord_step[TROLLEY_STEPS][TROLLEY_HOSES], low_step[TROLLEY_STEPS], mid_step[TROLLEY_STEPS][3];
    float gap_garage, gap_car, gap_men;  /* the trolley's least room to the garage's front, the car, another man (crew.c) */
    /* the boom's least room above the car, how far it reaches past the car's far side during the service (< 0: short of
       it), its least room to a man's highest joint and whose (his role, -1 none) (crew.c) */
    float boom_car, boom_past, boom_men;
    int boom_who;
    uint64_t us_sum, us_max;
    float bone[RIG_NODES_MAX][16];     /* this frame's frame of each of the model's nodes (the set's frame) */
} CrewTrolley;

/* The rig placed by its set's keys once its model's nodes and places are read (crew_trolley.c): the trolley's frame in
   the set's, the hoses' constraint passes (a fifth of their segments: fewer on the light model, which has fewer), its
   sphere's centre in the set's frame. */
void crew_rig_place(CrewRig *rig, const CrewTrolleyDef *def);
/* The trolley posed for this frame: the gun, the hoses stepped to in->now (from calm hoses after a jump of the clock:
   back, or more than TROLLEY_JUMP ahead), every node's frame in t->bone. Returns 1 when the hoses restarted. */
#define TROLLEY_JUMP 0.25f
int crew_trolley_pose(CrewTrolley *t, const CrewRig *rig, const CrewTrolleyIn *in);
/* Not drawn this frame: the next frame it is drawn starts from calm hoses. */
void crew_trolley_hide(CrewTrolley *t);
/* A new stop: its measures from nothing. */
void crew_trolley_measures_reset(CrewTrolley *t);
/* The room between the trolley (its boxes: the cart, the tank, the mast) and a box, or a point (m; < 0 inside), the
   boxes' corners measured against each other. */
float crew_trolley_gap_box(const CrewRig *rig, const HoseBox *b);
float crew_trolley_gap_point(const CrewRig *rig, const float p[3]);
/* The trolley's box k's eight corners in the set's frame. */
void crew_trolley_corners(const CrewRig *rig, int k, float out[8][3]);
/* The boom over a box (the car's): its room above it (its lowest corner above the box's highest, when the two overlap
   seen from above; 1e9 when they do not) and how far its tip reaches past the box's far side along the boom (< 0: short
   of it). 0 without a boom. */
int crew_trolley_boom_over(const CrewRig *rig, const HoseBox *b, float *above, float *past);
/* A point's distance to the boom's box (m; < 0 inside; 1e9 without a boom). */
float crew_trolley_boom_point(const CrewRig *rig, const float p[3]);
/* The stop's measures as journal lines (once; 0 when said already or nothing measured): per hose its length kept, its
   lowest point, its nearest to the trolley and to the car, its farthest fixed end -> gun; the hoses' least room to each
   other, the trolley's room to the garage's front, the car and the other men, the cost; the boom's room above the car,
   its reach past the car's far side, its room to the men (boom_who: the nearest man's name); then per step (k_step's
   names) each hose's farthest fixed end -> gun, their lowest point and the first hose's middle at the step's end. */
int crew_trolley_report(CrewTrolley *t, const CrewRig *rig, const char *boom_who, const char *const *step_names, int nsteps, char *line,
                        size_t cap);
