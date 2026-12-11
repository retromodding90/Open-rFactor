/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The vector helpers of the simulation's files that the PC evaluates at the game's 53 bits (physics*.c, ai*.c,
   objects.c; simeval.h, PORT_AI_FLOAT_EVAL). A product of sums evaluated in double and rounded once to float is not the
   one evaluated in float, so these helpers must be evaluated as those files' own code: this header comes after
   simeval.h, and only there. Everywhere else the same helpers are vec3.h's, in float.

   Vectors are float[3]. A rotation is a column-major 3 x 3 matrix: column k is the body's axis k in the world. The
   result comes last, as the simulation writes its calls. */
#pragma once

#ifndef SIM_EVAL_OPEN
#error "simvec.h is included after simeval.h: its expressions are evaluated as the simulation's"
#endif

/* math.h came with simmath.h, before simeval.h's macros (sqrtf evaluated as the simulation's). */
#include <string.h>

static inline float sim_dot3(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* out = a x b; out may be a or b. */
static inline void sim_cross3(const float a[3], const float b[3], float out[3]) {
    float r[3];
    r[0] = a[1] * b[2] - a[2] * b[1];
    r[1] = a[2] * b[0] - a[0] * b[2];
    r[2] = a[0] * b[1] - a[1] * b[0];
    memcpy(out, r, sizeof(r));
}

/* v made one long, each component divided by the length, when the length is above 1e-9 (else v is left as it is). */
static inline void sim_norm3(float v[3]) {
    float l = sqrtf(sim_dot3(v, v));
    if (l > 1e-9f) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
}

/* A body's local vector in the world: out = rot local, one component after the other (out is not local). */
static inline void sim_to_world(const float rot[9], const float local[3], float out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = rot[k] * local[0] + rot[3 + k] * local[1] + rot[6 + k] * local[2];
}

static inline float sim_dist3(const float a[3], const float b[3]) {
    float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}
