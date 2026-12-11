/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* A camera that projects from an apex, set along one axis: a headlight's beam (lights.c, spec_phares 6.2) and the sun's
   camera of a shadow map (shadows.c, spec_ombres 3.2). */

#include "vec3.h"

#include <string.h>

typedef struct ProjCam {
    float r[3], u[3], f[3];    /* its right, up and forward axes */
    float a[3];                /* its apex */
    float point[3];            /* the point of the axis it is set from: the projector's place, the map's centre */
    float tanh, near_d, far_d; /* the tangent of its half opening; its near and far distances from the apex */
    float radius;              /* the sun's camera: its map's radius */
} ProjCam;

/* The volume's planes, inside where n.p + d >= 0. */
static inline void projcam_planes(const ProjCam *k, float pl[6][4]) {
    float n[3];
    int i, j;
    for (j = 0; j < 4; j++) {
        /* x <= t z, x >= -t z, y <= t z, y >= -t z */
        const float *ax = j < 2 ? k->r : k->u;
        float s = (j & 1) ? 1.0f : -1.0f;
        for (i = 0; i < 3; i++) n[i] = k->f[i] * k->tanh + s * ax[i];
        v3_unit(n, 1e-8f);
        memcpy(pl[j], n, sizeof(n));
        pl[j][3] = -v3_dot(n, k->a);
    }
    memcpy(pl[4], k->f, sizeof(float) * 3);
    pl[4][3] = -(v3_dot(k->f, k->a) + k->near_d);
    for (i = 0; i < 3; i++) pl[5][i] = -k->f[i];
    pl[5][3] = v3_dot(k->f, k->a) + k->far_d;
}

/* The volume's eight corners: corner c is on the right side with its bit 0, the upper with bit 1, the far with
   bit 2. */
static inline void projcam_corners(const ProjCam *k, float out[8][3]) {
    int c, i;
    for (c = 0; c < 8; c++) {
        float z = (c & 4) ? k->far_d : k->near_d, h = z * k->tanh;
        float sx = (c & 1) ? h : -h, sy = (c & 2) ? h : -h;
        for (i = 0; i < 3; i++) out[c][i] = k->a[i] + k->f[i] * z + k->r[i] * sx + k->u[i] * sy;
    }
}
