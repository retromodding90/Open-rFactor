/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The track's materials that move (track_motion.h): the port's own design. */
#include "track_motion.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "common.h"
#include "glview.h"
#include "port.h"
#include "sky.h"

/* The ground's wind at which a sway is its formula's (the wind's unit direction): a light breeze; the sway grows with
   the wind up to three times that. A flag waves in proportion up to twice. */
#define WIND_REF 3.0f
#define SWAY_MOST 3.0f
#define FLAG_MOST 2.0f
#define TWO_PI 6.2831853f

enum { BY_HEIGHT, BY_U, BY_1U, BY_V, BY_1V };

typedef struct MotionMat {
    char name[64];
    uint8_t kind, by;
    float v[4];
} MotionMat;

static MotionMat *g_mat;
static int g_mat_n, g_mat_cap, g_push, g_refused;
static double g_time;
static float g_car[GFX_MOTION_CARS][3];
static int g_car_n;

void motion_reset(void) {
    free(g_mat);
    g_mat = 0;
    g_mat_n = g_mat_cap = g_push = g_refused = 0;
    g_car_n = 0;
}

static int weight_word(const char *w, int kind) {
    static const char *const k[] = {"Height", "U", "-U", "V", "-V"};
    int i;
    if (!w || !w[0]) return kind == MOTION_SWAY ? BY_HEIGHT : BY_U;
    for (i = 0; i < 5; i++) {
        if (strcasecmp(w, k[i]) == 0) return i;
    }
    return -1;
}

int motion_add(int kind, const char *material, const float v[4], const char *weight) {
    MotionMat *m;
    int by = weight_word(weight, kind);
    if (kind == MOTION_SWAY && !port_on(PORT_FOLIAGE_WIND)) return 0;
    if (kind == MOTION_FLAG && !port_on(PORT_WAVING_FLAGS)) return 0;
    if (by < 0 || !material || !material[0] || (kind != MOTION_SWAY && kind != MOTION_FLAG) ||
        (kind == MOTION_FLAG && by == BY_HEIGHT) || !LIST_ROOM(g_mat, g_mat_cap, g_mat_n + 1) || g_mat_n >= INT16_MAX) {
        g_refused++;
        return 0;
    }
    m = &g_mat[g_mat_n++];
    memset(m, 0, sizeof(*m));
    str_copy(m->name, sizeof(m->name), material);
    m->kind = (uint8_t)kind;
    m->by = (uint8_t)by;
    memcpy(m->v, v, sizeof(m->v));
    /* A push without ~Grass Pushed By Cars, or with no reach, is none. */
    if (kind == MOTION_SWAY && (!port_on(PORT_GRASS_PUSH) || !(m->v[2] > 0.0f))) m->v[2] = m->v[3] = 0.0f;
    if (kind == MOTION_SWAY && m->v[2] > 0.0f) g_push = 1;
    return 1;
}

void motion_log(void) {
    char line[160];
    int i, flags = 0;
    if (!g_mat_n && !g_refused) return;
    for (i = 0; i < g_mat_n; i++) flags += g_mat[i].kind == MOTION_FLAG;
    snprintf(line, sizeof(line), "track motion: %d materials sway (%s), %d wave, %d lines not kept", g_mat_n - flags,
             g_push ? "pushed by the cars" : "not pushed", flags, g_refused);
    glview_log(line);
}

int motion_of(const char *material, int *id) {
    int i;
    for (i = g_mat_n - 1; i >= 0; i--) {
        if (strcasecmp(g_mat[i].name, material) == 0) {
            *id = i;
            return g_mat[i].kind;
        }
    }
    return MOTION_NONE;
}

int motion_wants_cars(void) {
    return g_push;
}

void motion_tick(float dt) {
    if (dt > 0.0f) g_time += dt;
}

void motion_cars(const float (*pos)[3], int n) {
    if (n > GFX_MOTION_CARS) n = GFX_MOTION_CARS;
    if (n < 0) n = 0;
    if (n) memcpy(g_car, pos, (size_t)n * sizeof(g_car[0]));
    g_car_n = n;
}

/* A world direction, and a world point, in the view's eye space. */
static void eye_dir(const float view[16], float x, float y, float z, float out[4]) {
    int j;
    for (j = 0; j < 3; j++) out[j] = view[j] * x + view[4 + j] * y + view[8 + j] * z;
}

static void eye_point(const float view[16], const float p[3], float out[4]) {
    int j;
    eye_dir(view, p[0], p[1], p[2], out);
    for (j = 0; j < 3; j++) out[j] += view[12 + j];
}

void motion_rows(int id, const float view[16], float rows[GFX_MOTION_ROWS][4]) {
    const MotionMat *m;
    float wind[2], speed, s, dir[2] = {0.0f, 0.0f};
    int i;
    memset(rows, 0, sizeof(float) * 4 * GFX_MOTION_ROWS);
    if (id < 0 || id >= g_mat_n) return;
    m = &g_mat[id];
    sky_ground_wind(wind);
    speed = sqrtf(wind[0] * wind[0] + wind[1] * wind[1]);
    if (speed > 1e-4f) dir[0] = wind[0] / speed, dir[1] = wind[1] / speed;
    s = speed / WIND_REF;
    /* Row 0: the wind's direction times its strength (a sway), and the time's phase; row 1: the up axis, and a
       flag's strength; row 2: the material's numbers; then the cars. The phases are kept within a turn. */
    eye_dir(view, dir[0] * fminf(s, SWAY_MOST), 0.0f, dir[1] * fminf(s, SWAY_MOST), rows[0]);
    eye_dir(view, 0.0f, 1.0f, 0.0f, rows[1]);
    memcpy(rows[2], m->v, sizeof(m->v));
    if (m->kind == MOTION_SWAY) {
        rows[0][3] = (float)fmod(g_time, (double)TWO_PI);
    } else {
        rows[0][3] = (float)fmod(g_time * (double)m->v[2], (double)TWO_PI);
        rows[1][3] = fminf(s, FLAG_MOST);
    }
    for (i = 0; m->v[2] > 0.0f && m->kind == MOTION_SWAY && i < g_car_n; i++) {
        eye_point(view, g_car[i], rows[3 + i]);
        rows[3 + i][3] = 1.0f;
    }
}

/* The weight a coordinate of the base uv pair gives (BY_U .. BY_1V), held to 0..1. */
static float uv_weight(int by, const float *s) {
    float w = by == BY_U ? s[6] : by == BY_1U ? 1.0f - s[6] : by == BY_V ? s[7] : 1.0f - s[7];
    return w < 0.0f ? 0.0f : w > 1.0f ? 1.0f : w;
}

/* The side a face looks to: the sign of its normal's largest axis (the same axis for a face and its back). */
static float face_side(const float *n) {
    float ax = fabsf(n[0]), ay = fabsf(n[1]), az = fabsf(n[2]);
    float c = ax >= ay && ax >= az ? n[0] : ay >= az ? n[1] : n[2];
    return c < 0.0f ? -1.0f : 1.0f;
}

/* The height of a primitive's lowest vertex along the up axis: the foot of a mesh placed in the world, whose pivot
   (the world's origin) is not its foot. */
static float lowest_along(const GmtPrim *p, const float *up) {
    float low = 0.0f;
    int v;
    for (v = 0; v < p->vcount; v++) {
        const float *s = p->verts + (size_t)v * 8;
        float h = s[0] * up[0] + s[1] * up[1] + s[2] * up[2];
        if (v == 0 || h < low) low = h;
    }
    return low;
}

void motion_write(const RMat *r, const GmtPrim *p, const GmtMesh *mesh, uint8_t *dst) {
    const MotionMat *m;
    const float *o = mesh->origin, *up = mesh->basis + 3;
    int stride = rvert_stride(r), at = rvert_uv0_at(r) + 8 * (r->uv_sets - 1), v;
    /* A mesh whose pivot is the world's origin has its vertices placed in the world (most of a stock track's): each
       vertex its own phase, a tenth of its x + z (a gust going through the trees); else its instance's pivot's
       x + z. */
    int world = o[0] == 0.0f && o[1] == 0.0f && o[2] == 0.0f;
    float phase, foot;
    if (!r->motion || r->motion_id < 0 || r->motion_id >= g_mat_n || r->uv_sets < 2) return;
    m = &g_mat[r->motion_id];
    phase = (float)fmod((double)o[0] + (double)o[2], (double)TWO_PI);
    foot = world ? lowest_along(p, up) : o[0] * up[0] + o[1] * up[1] + o[2] * up[2];
    for (v = 0; v < p->vcount; v++, dst += stride) {
        const float *s = p->verts + (size_t)v * 8;
        float pair[2];
        if (m->by == BY_HEIGHT) {
            float h = s[0] * up[0] + s[1] * up[1] + s[2] * up[2] - foot;
            pair[0] = h > 0.0f ? h : 0.0f;
        } else {
            pair[0] = uv_weight(m->by, s);
        }
        if (m->kind == MOTION_FLAG) pair[0] *= face_side(s + 3);
        pair[1] = world ? (float)fmod(0.1 * ((double)s[0] + (double)s[2]), (double)TWO_PI) : phase;
        memcpy(dst + at, pair, sizeof(pair));
    }
}
