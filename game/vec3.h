/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Three-component vectors of float, for the code evaluated in float: the cameras, the lights and shadows, the rain's
   effects, the pit crew, the tools, the network's checks. The simulation's files that the PC evaluates at the game's 53
   bits (physics*.c, ai*.c, objects.c) have their own, simvec.h's, evaluated as their code. The result comes first. */
#pragma once

#include <math.h>

static inline void v3_set(float o[3], float x, float y, float z) {
    o[0] = x;
    o[1] = y;
    o[2] = z;
}

static inline void v3_copy(float o[3], const float a[3]) {
    o[0] = a[0];
    o[1] = a[1];
    o[2] = a[2];
}

static inline void v3_sub(float o[3], const float a[3], const float b[3]) {
    o[0] = a[0] - b[0];
    o[1] = a[1] - b[1];
    o[2] = a[2] - b[2];
}

static inline void v3_add(float o[3], const float a[3], const float b[3]) {
    o[0] = a[0] + b[0];
    o[1] = a[1] + b[1];
    o[2] = a[2] + b[2];
}

/* o = a + b * s */
static inline void v3_mad(float o[3], const float a[3], const float b[3], float s) {
    o[0] = a[0] + b[0] * s;
    o[1] = a[1] + b[1] * s;
    o[2] = a[2] + b[2] * s;
}

static inline void v3_scale(float o[3], const float a[3], float s) {
    o[0] = a[0] * s;
    o[1] = a[1] * s;
    o[2] = a[2] * s;
}

/* o = a + (b - a) * s */
static inline void v3_lerp(float o[3], const float a[3], const float b[3], float s) {
    o[0] = a[0] + (b[0] - a[0]) * s;
    o[1] = a[1] + (b[1] - a[1]) * s;
    o[2] = a[2] + (b[2] - a[2]) * s;
}

static inline float v3_dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static inline void v3_cross(float o[3], const float a[3], const float b[3]) {
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    o[0] = x;
    o[1] = y;
    o[2] = z;
}

static inline float v3_len(const float a[3]) {
    return sqrtf(v3_dot(a, a));
}

static inline float v3_dist(const float a[3], const float b[3]) {
    float d[3];
    v3_sub(d, a, b);
    return v3_len(d);
}

/* the distance squared (no root: comparisons against a distance squared) */
static inline float v3_dist2(const float a[3], const float b[3]) {
    float d[3];
    v3_sub(d, a, b);
    return v3_dot(d, d);
}

/* a made one long; its length before, 0 (and a left as it is) when it has none */
static inline float v3_norm(float a[3]) {
    float l = v3_len(a);
    if (l > 1e-12f) v3_scale(a, a, 1.0f / l);
    return l;
}

/* a divided by its length, component by component, when that length is above least (else a left as it is); its length
   before. v3_norm multiplies by the inverse instead, which may differ in the last bit. */
static inline float v3_unit(float a[3], float least) {
    float l = v3_len(a);
    if (l > least) {
        a[0] /= l;
        a[1] /= l;
        a[2] /= l;
    }
    return l;
}

/* v3_unit as a yes or no: 1 when a was made one long, 0 when its length was not above least (or not a number). */
static inline int v3_made_unit(float a[3], float least) {
    return v3_unit(a, least) > least;
}

/* A direction turned by a column-major 3 x 3 rotation (column k is the body's axis k in the world): o = rot v. */
static inline void v3_rotate(float o[3], const float rot[9], const float v[3]) {
    float r[3];
    int k;
    for (k = 0; k < 3; k++) r[k] = rot[k] * v[0] + rot[3 + k] * v[1] + rot[6 + k] * v[2];
    v3_copy(o, r);
}

/* A point of a column-major affine matrix's frame in its parent's: o = m p. */
static inline void v3_point(float o[3], const float m[16], const float p[3]) {
    float r[3];
    int k;
    for (k = 0; k < 3; k++) r[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
    v3_copy(o, r);
}

/* A direction of that frame in its parent's: o = m v, without the place. */
static inline void v3_turn(float o[3], const float m[16], const float v[3]) {
    float r[3];
    int k;
    for (k = 0; k < 3; k++) r[k] = m[k] * v[0] + m[4 + k] * v[1] + m[8 + k] * v[2];
    v3_copy(o, r);
}
