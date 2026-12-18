/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The one motion of a jointed wiper (wiperfile.h DoubleArm=; docs/MODDING_WIPERS.md "A wiper on two arms"): two arms
   about two pivots hold a blade (or two blades and the bar between them) that goes with their ends without turning on
   the glass, as on the Porsches 904 and 906 or a Fiat-Abarth. The first arm leads: it turns about its pivot as a blade
   in one block does. The carried piece goes with the first arm's hold. The second arm stands on its own pivot and
   reaches its own hold on the carried piece.
   Two arms and their two holds are a four-bar linkage. Where the model's holds and pivots make a true parallelogram, or
   nearly, the carried piece is turned as that linkage turns it (link): each arm keeps its length. A model's holds are
   a few millimetres off, some centimetres apart: elsewhere that linkage would turn the blade by ten degrees and more,
   or would not close. The carried piece then keeps its way and the second arm gives: it grows or shrinks to its hold
   (`give`, a few millimetres on a car whose arms are alike).
   On a curved glass the carried piece is raised and tipped to lie on it as it does in the model's pose (wiper_arms_lay),
   its way seen along the axis unchanged. Every part of the port that places, wipes, shows or measures such a wiper asks
   wiper_arms_matrix. Pure geometry: no file, no model. Car space (m: x left, y up, z back), angles in radians. */
#pragma once

#include "wiperfile.h"

#define WIPER_LAY_STEPS 32   /* the glass's table: steps from one end of the sweep to the other */
#define WIPER_RUBBER_POINTS 9 /* points of a blade's rubber laid on the glass */
#define WIPER_RUBBERS 2       /* blades one carried piece has at most */

/* A blade's rubber in the model's pose: points of its edge on the glass, from one end to the other. */
typedef struct WiperRubber {
    float p[WIPER_RUBBER_POINTS][3];
} WiperRubber;

/* The carried piece on the glass at an angle: raised along the axis, tipped along the blade, rolled about it. */
typedef struct WiperLay {
    float lift, pitch, roll;
} WiperLay;

typedef struct WiperArms {
    float axis[3];            /* the arms' turns (unit) */
    float pivot[3], end[3];   /* the first arm: its pivot, its hold (the model's pose) */
    float pivot2[3], end2[3]; /* the second */
    int two;                  /* there is a second arm */
    float from, to;           /* the sweep's angles, the smaller first */
    int link;                 /* 1: the carried piece turns as the linkage makes it, 0: it keeps its way */
    int closes;               /* the linkage closes at every angle of the sweep */
    float most;               /* it closes: the greatest turn it gives the carried piece either way */
    float give;               /* the second arm's greatest change of length when the carried piece keeps its way (m) */
    /* the linkage across the axis, from the first pivot: x along the first arm in the model's pose, y axis cross x */
    float x[3], y[3];
    float arm, hold, arm2;    /* the first arm, between the holds, the second arm (m) */
    float p2[2], way2, side;  /* the second pivot; the way from hold to hold (its angle); the side it folds to */
    WiperRubber rubber[WIPER_RUBBERS]; /* the blades the carried piece has (the model's pose), found on it by the caller */
    int rubbers;
    int laid;                 /* the table below is the glass's (0: a flat glass, or none) */
    float line[3];            /* the blades' line in the model's pose (unit) */
    WiperLay lay[WIPER_LAY_STEPS + 1];
} WiperArms;

/* The arms of blade b turning about `axis` (unit) from angle a0 to a1 (a0 below a1), its holds placed by `pm` (the
   piece's own move, column-major; 0 none); laid on no glass yet. 0 when its first arm has no length. */
int wiper_arms_make(WiperArms *m, const WiperBlade *b, const float axis[3], float a0, float a1, const float pm[16]);
/* The carried piece's turn about the axis at angle a (0 when it keeps its way). */
float wiper_arms_turn(const WiperArms *m, float a);
/* The turn the linkage gives it, whether the file uses it or not; 0 the linkage does not close there. */
int wiper_arms_linkage(const WiperArms *m, float a, float *turn);
/* A piece's placement at angle a (column-major 4 x 4, car space), by its role (WIPER_ROLE_*): identity at 0 but for
   the glass's lay. */
void wiper_arms_matrix(const WiperArms *m, int role, float a, float out[16]);

/* The glass under a point: its height along `up` (unit) from p, the nearest to `about` (m) of those the line meets, the
   outer layer of a glass of two; its normal in n, on up's side. 0 none there. */
typedef int (*WiperGlassAt)(void *ctx, const float p[3], const float up[3], float about, float *h, float n[3]);
/* Lays the carried piece on the glass along its sweep: its rubbers kept as far from it as in the model's pose, never
   through it. up: the axis or its opposite, away from the glass. 0 and no table when the rubbers meet no glass. */
int wiper_arms_lay(WiperArms *m, const float up[3], WiperGlassAt at, void *ctx);
