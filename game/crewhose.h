/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/*
 * The fuel trolley's hoses (docs/PORTING.md "The fuel trolley of a private build", its hoses): each a chain of points
 * from its fixed end on the trolley's tank to the fuel man's gun, moved like a rubber fuel hose, the two side by side
 * and kept out of each other. A function of the port only (the game has no pit crew of its own: crew.h); nothing of the
 * simulation is read or written.
 *
 * Position-based dynamics on a fixed step (HOSE_STEP, whatever the frame rate): each point falls under its weight and
 * keeps its speed, a little of it lost at each step (the hose swings, then settles); then, a few times a step, all the
 * segments are put back to their lengths together (one system along the hose: it never stretches), each point kept
 * within its length along the hose of both ends, each bend kept wider than the hose's smallest radius, and every point kept out of the ground, the
 * trolley, the car and the man's body. A rubber hose's stiffness: at each step every point is drawn a little towards
 * the middle of its two neighbours. The first segment leaves the fixed end the way the hose leaves its fitting, the last
 * one leaves the gun along its axis. Hoses stepped together keep a hose's width apart. Everything is in the crew set's
 * frame (y up, the stall's ground at y 0).
 */

#define HOSE_NODES_MAX 48
#define HOSE_STEP (1.0f / 120.0f) /* s */
#define HOSE_BOXES 4
#define HOSE_CAPSULES 2
#define HOSE_SETTLE 120 /* the steps of a calm start's settling (one second) */

/* A box the hose stays out of: its centre, its three axes (one long, columns) and its half sizes along them. */
typedef struct HoseBox {
    float c[3], ax[3][3], h[3];
} HoseBox;

/* A rounded segment the hose stays out of (a man's body). */
typedef struct HoseCapsule {
    float a[3], b[3], r;
} HoseCapsule;

/* A hose's two ends at a moment: the fixed end and the way the hose leaves it, the gun's end (where the hose goes into
   the gun) and the way the hose leaves the gun; the directions one long. */
typedef struct HoseEnds {
    float fix[3], fix_dir[3], gun[3], gun_dir[3];
} HoseEnds;

/* What the hose stays out of: the ground, boxes (the trolley's parts, the car: car_box its index, -1 none) and the man's
   body (capsules). The points within free_len of the gun along the hose may touch the car and the body: the man's hands
   hold the gun, and the gun sits on the filler. */
typedef struct HoseWorld {
    int nbox, ncap, car_box;
    HoseBox box[HOSE_BOXES];
    HoseCapsule cap[HOSE_CAPSULES];
    float free_len;
} HoseWorld;

/* The measures since hose_measures_reset: the most the hose's length went over its own and under it (shares of it),
   the lowest clearance of its surface above the ground, to the trolley's boxes and to the car (m: < 0 inside), the steps
   made. */
typedef struct HoseMeasures {
    float stretch, squeeze, ground, trolley, car;
    int steps;
} HoseMeasures;

typedef struct HoseSim {
    int n, iters;            /* points (segments + 1), the constraints' passes a step */
    float len, seg, r;       /* its length, a segment's, its radius (m) */
    float x[HOSE_NODES_MAX][3], p[HOSE_NODES_MAX][3]; /* each point now and a step before */
    HoseMeasures m;
} HoseSim;

/* A hose of that many segments (HOSE_NODES_MAX - 1 at most), length and radius, its constraints passed that many times
   a step. */
void hose_setup(HoseSim *h, int segments, float length, float radius, int iterations);
/* The hose's points put at those places (n of them), with no speed. */
void hose_place(HoseSim *h, const float (*pts)[3]);
/* Half the hose's speed taken away (a calm start settles with it at each step). */
void hose_slow(HoseSim *h);
/* One step of HOSE_STEP of count hoses side by side (e[k] the ends of h[k] at the step's end): each kept out of the
   others by their radii. */
void hose_step(HoseSim *h, int count, const HoseEnds *e, const HoseWorld *w);
void hose_measures_reset(HoseSim *h);
/* The points' frames for the hose's bones (column-major, the set's frame): each point's place (the ends' four put where
   e has them now), its axis along the hose (from the fixed end towards the gun) as column 1, column 0 an axis across it
   carried along the hose without turning about it (side_fix at the fixed end), the turn that brings it onto side_gun
   at the gun spread evenly along the hose, column 2 their cross product. */
void hose_frames(const HoseSim *h, const HoseEnds *e, const float side_fix[3], const float side_gun[3], float (*out)[16]);
/* The signed distance from a point to a box (< 0 inside). */
float hose_box_distance(const HoseBox *b, const float p[3]);
