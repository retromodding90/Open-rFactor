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

/* Where the line from o along d meets the triangle (a, b, c), either side of it: 1 with its distance in lengths of d
   (below 0 behind o), 0 past its edges or along it. */
static inline int v3_ray_triangle(const float o[3], const float d[3], const float a[3], const float b[3],
                                  const float c[3], float *at) {
    float e1[3], e2[3], p[3], q[3], t[3], det, u, v;
    v3_sub(e1, b, a);
    v3_sub(e2, c, a);
    v3_cross(p, d, e2);
    det = v3_dot(e1, p);
    if (fabsf(det) < 1e-12f) return 0;
    v3_sub(t, o, a);
    u = v3_dot(t, p) / det;
    if (u < 0.0f || u > 1.0f) return 0;
    v3_cross(q, t, e1);
    v = v3_dot(d, q) / det;
    if (v < 0.0f || u + v > 1.0f) return 0;
    *at = v3_dot(e2, q) / det;
    return 1;
}

/* The point of triangle a, b, c nearest to p (o), by the region p projects into (Ericson, Real-Time Collision
   Detection, 5.1.5): a corner, an edge or the face. */
static inline void v3_nearest_on_triangle(float o[3], const float p[3], const float a[3], const float b[3],
                                          const float c[3]) {
    float ab[3], ac[3], bc[3], ap[3], bp[3], cp[3], d1, d2, d3, d4, d5, d6, va, vb, vc, den;
    v3_sub(ab, b, a);
    v3_sub(ac, c, a);
    v3_sub(bc, c, b);
    v3_sub(ap, p, a);
    v3_sub(bp, p, b);
    v3_sub(cp, p, c);
    d1 = v3_dot(ab, ap), d2 = v3_dot(ac, ap);
    d3 = v3_dot(ab, bp), d4 = v3_dot(ac, bp);
    d5 = v3_dot(ab, cp), d6 = v3_dot(ac, cp);
    vc = d1 * d4 - d3 * d2;
    vb = d5 * d2 - d1 * d6;
    va = d3 * d6 - d5 * d4;
    if (d1 <= 0.0f && d2 <= 0.0f) {
        v3_copy(o, a);
    } else if (d3 >= 0.0f && d4 <= d3) {
        v3_copy(o, b);
    } else if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        v3_mad(o, a, ab, d1 / (d1 - d3));
    } else if (d6 >= 0.0f && d5 <= d6) {
        v3_copy(o, c);
    } else if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        v3_mad(o, a, ac, d2 / (d2 - d6));
    } else if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) {
        v3_mad(o, b, bc, (d4 - d3) / ((d4 - d3) + (d5 - d6)));
    } else {
        den = 1.0f / (va + vb + vc);
        v3_mad(o, a, ab, vb * den);
        v3_mad(o, o, ac, vc * den);
    }
}
