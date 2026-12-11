/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* 4 x 4 matrices of float, column-major as OpenGL's (column c is m[4 c .. 4 c + 3]), for the code evaluated in float:
   the views and projections of the renderer's logic, the lights and shadows, the occlusion, the mod shaders' registers,
   the wiper files. The result comes first. */

#include <string.h>

/* out = a b; out may be a or b. */
static inline void m4_mul(float out[16], const float a[16], const float b[16]) {
    float t[16];
    int r, c;
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            t[c * 4 + r] = a[r] * b[c * 4] + a[4 + r] * b[c * 4 + 1] + a[8 + r] * b[c * 4 + 2] +
                a[12 + r] * b[c * 4 + 3];
        }
    }
    memcpy(out, t, sizeof(t));
}

/* The same product summed from 0, one term after the other: a sum of -0 comes out +0 where m4_mul gives -0 (the mod
   shaders' registers, hlsl.c, and the wiper files' poses, wiperfile.c, are computed so). out may be a or b. */
static inline void m4_mul_from_zero(float out[16], const float a[16], const float b[16]) {
    float t[16];
    int r, c, k;
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            float s = 0.0f;
            for (k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            t[c * 4 + r] = s;
        }
    }
    memcpy(out, t, sizeof(t));
}

/* The inverse of a view (an orthogonal 3 x 3, a mirror allowed, and a translation): the transposed rotation, and the
   place turned back. out is not v. */
static inline void m4_view_inverse(float out[16], const float v[16]) {
    int r, c;
    memset(out, 0, 16 * sizeof(float));
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) out[c * 4 + r] = v[r * 4 + c];
    }
    for (r = 0; r < 3; r++) out[12 + r] = -(out[r] * v[12] + out[4 + r] * v[13] + out[8 + r] * v[14]);
    out[15] = 1.0f;
}

/* out = m transposed: its rows as columns (row r of m is m[r], m[4 + r], m[8 + r], m[12 + r]). out is not m. */
static inline void m4_transpose(float out[16], const float m[16]) {
    int r, c;
    for (r = 0; r < 4; r++) {
        for (c = 0; c < 4; c++) out[r * 4 + c] = m[c * 4 + r];
    }
}
