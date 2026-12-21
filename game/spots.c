/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * ~Spot Lights: the square of cells about the eye the lit programs find the spots lighting a pixel in (spots.h; the
 * manual's "Spot lights (port choice)").
 */
#include "spots.h"

#include "common.h"
#include "omni.h"
#include "port.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The square: SPOT_SIDE cells of SPOT_CELL metres a side about the eye (2 km), made again once the eye is more than
   SPOT_MOVE cells from its centre; a cell lists SPOT_CELL_MAX spots at most; SPOT_WORDS words a spot's record. */
#define SPOT_CELL 32.0
#define SPOT_SIDE 64
#define SPOT_MOVE 8
#define SPOT_CELL_MAX 255u
#define SPOT_WORDS 12u

static struct {
    uint32_t *w; /* the words (gfx.h GfxSpots) */
    int w_cap;
    uint32_t count[SPOT_SIDE * SPOT_SIDE]; /* a cell's spots while the square is made */
    int *picked;                           /* the spots in the square (omni_spot's numbers), in the scene's order */
    int picked_cap;
    int cx, cz;     /* the square's centre cell */
    unsigned epoch; /* omni_spot_epoch when made */
    int made, spots, makes;
    size_t listed;
    GfxSpots out;
} g_sq;

/* The cells a spot's sphere reaches (its square on the ground, cut to the square of cells): 0 none. */
static int spot_cells(const OmniSpot *s, int *x0, int *x1, int *z0, int *z1) {
    double ox = g_sq.out.x0, oz = g_sq.out.z0;
    *x0 = (int)floor((s->pos[0] - s->range - ox) / SPOT_CELL);
    *x1 = (int)floor((s->pos[0] + s->range - ox) / SPOT_CELL);
    *z0 = (int)floor((s->pos[2] - s->range - oz) / SPOT_CELL);
    *z1 = (int)floor((s->pos[2] + s->range - oz) / SPOT_CELL);
    if (*x1 < 0 || *z1 < 0 || *x0 >= SPOT_SIDE || *z0 >= SPOT_SIDE) return 0;
    if (*x0 < 0) *x0 = 0;
    if (*z0 < 0) *z0 = 0;
    if (*x1 >= SPOT_SIDE) *x1 = SPOT_SIDE - 1;
    if (*z1 >= SPOT_SIDE) *z1 = SPOT_SIDE - 1;
    return 1;
}

/* 1 when the spot's sphere reaches the cell's column (its circle on the ground meets the cell's square). */
static int spot_reaches(const OmniSpot *s, int x, int z) {
    double lo_x = g_sq.out.x0 + x * SPOT_CELL, lo_z = g_sq.out.z0 + z * SPOT_CELL;
    double dx = s->pos[0] < lo_x ? lo_x - s->pos[0] : s->pos[0] > lo_x + SPOT_CELL ? s->pos[0] - lo_x - SPOT_CELL : 0.0;
    double dz = s->pos[2] < lo_z ? lo_z - s->pos[2] : s->pos[2] > lo_z + SPOT_CELL ? s->pos[2] - lo_z - SPOT_CELL : 0.0;
    return dx * dx + dz * dz <= (double)s->range * s->range;
}

/* A spot's record: its place from the square's corner (the world's height), its range, its colour, 1 / range, its
   direction, the cosine of half its cone (floats as their bits). */
static void spot_record(uint32_t *r, const OmniSpot *s) {
    float f[SPOT_WORDS];
    f[0] = (float)(s->pos[0] - g_sq.out.x0);
    f[1] = s->pos[1];
    f[2] = (float)(s->pos[2] - g_sq.out.z0);
    f[3] = s->range;
    memcpy(f + 4, s->col, sizeof(s->col));
    f[7] = 1.0f / s->range;
    memcpy(f + 8, s->dir, sizeof(s->dir));
    f[11] = s->cos_half;
    memcpy(r, f, sizeof(f));
}

/* The spots on whose sphere reaches the square: into g_sq.picked, each counted in the cells it reaches. 0 short of
   room. */
static int square_pick(void) {
    int k, n = omni_spot_count();
    memset(g_sq.count, 0, sizeof(g_sq.count));
    g_sq.spots = 0;
    for (k = 0; k < n; k++) {
        OmniSpot s;
        int x0, x1, z0, z1, x, z, any = 0;
        omni_spot(k, &s);
        if (!s.on || !(s.range > 0.0f) || !spot_cells(&s, &x0, &x1, &z0, &z1)) continue;
        for (z = z0; z <= z1; z++) {
            for (x = x0; x <= x1; x++) {
                if (!spot_reaches(&s, x, z)) continue;
                g_sq.count[z * SPOT_SIDE + x]++;
                any = 1;
            }
        }
        if (!any) continue;
        if (!LIST_ROOM(g_sq.picked, g_sq.picked_cap, g_sq.spots + 1)) return 0;
        g_sq.picked[g_sq.spots++] = k;
    }
    return 1;
}

/* The words: each cell's word (its list's first << 8 | its count), the cells' lists, the records. 0 short of room. */
static int square_words(void) {
    size_t cells = (size_t)SPOT_SIDE * SPOT_SIDE, list = 0, total, c;
    uint32_t *w;
    int i;
    for (c = 0; c < cells; c++) list += g_sq.count[c] < SPOT_CELL_MAX ? g_sq.count[c] : SPOT_CELL_MAX;
    total = cells + list + (size_t)g_sq.spots * SPOT_WORDS;
    if (total > (size_t)INT32_MAX || !LIST_ROOM(g_sq.w, g_sq.w_cap, (int)total)) return 0;
    w = g_sq.w;
    list = cells;
    for (c = 0; c < cells; c++) {
        uint32_t n = g_sq.count[c] < SPOT_CELL_MAX ? g_sq.count[c] : SPOT_CELL_MAX;
        w[c] = (uint32_t)(list - cells) << 8 | n;
        list += n;
        g_sq.count[c] = 0;
    }
    g_sq.listed = list - cells;
    g_sq.out.rec_at = (unsigned)list;
    for (i = 0; i < g_sq.spots; i++) {
        OmniSpot s;
        int x0, x1, z0, z1, x, z;
        omni_spot(g_sq.picked[i], &s);
        spot_record(w + list + (size_t)i * SPOT_WORDS, &s);
        spot_cells(&s, &x0, &x1, &z0, &z1);
        for (z = z0; z <= z1; z++) {
            for (x = x0; x <= x1; x++) {
                size_t at = (size_t)z * SPOT_SIDE + (size_t)x;
                if (!spot_reaches(&s, x, z) || g_sq.count[at] >= (w[at] & 0xFFu)) continue;
                w[cells + (w[at] >> 8) + g_sq.count[at]++] = (uint32_t)i;
            }
        }
    }
    g_sq.out.words = w;
    g_sq.out.nwords = total;
    return 1;
}

/* The square about the cell (cx, cz) for the spots on now. */
static void square_make(int cx, int cz) {
    g_sq.cx = cx;
    g_sq.cz = cz;
    g_sq.epoch = omni_spot_epoch();
    g_sq.made = 1;
    g_sq.makes++;
    g_sq.out.x0 = (cx - SPOT_SIDE / 2) * SPOT_CELL;
    g_sq.out.z0 = (cz - SPOT_SIDE / 2) * SPOT_CELL;
    g_sq.out.cell = (float)SPOT_CELL;
    g_sq.out.side = SPOT_SIDE;
    g_sq.out.serial++;
    if (!square_pick() || !square_words()) g_sq.spots = 0;
}

const GfxSpots *spots_about(const float eye[3], float eye_o[4]) {
    int cx, cz;
    if (!port_on(PORT_SPOT_LIGHTS) || omni_spot_count() == 0) return 0;
    cx = (int)floor(eye[0] / SPOT_CELL);
    cz = (int)floor(eye[2] / SPOT_CELL);
    if (!g_sq.made || g_sq.epoch != omni_spot_epoch() || abs(cx - g_sq.cx) > SPOT_MOVE ||
        abs(cz - g_sq.cz) > SPOT_MOVE) {
        square_make(cx, cz);
    }
    if (!g_sq.spots) return 0;
    eye_o[0] = (float)(eye[0] - g_sq.out.x0);
    eye_o[1] = eye[1];
    eye_o[2] = (float)(eye[2] - g_sq.out.z0);
    eye_o[3] = (float)(1.0 / SPOT_CELL);
    return &g_sq.out;
}

void spots_status(char *out, size_t cap) {
    snprintf(out, cap, "spots: %d in the scene, %d on in the square about the eye (%d cells of %.0f m a side), "
             "%zu listed, made %d times", omni_spot_count(), g_sq.spots, SPOT_SIDE, SPOT_CELL, g_sq.listed, g_sq.makes);
}
