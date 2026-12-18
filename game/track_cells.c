/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The draw order's cells (port choice ~Draw Cells; PORTING "Large scenes: regions, shared meshes, scaled instances and
   height grids (port choices)", "The draw cells"). The game tests every lot of the scene in each view; a scene of tens
   of thousands of lots pays that in the main view, the mirror and each of the sun's cascades. Here the lots of the draw
   order are put at the load in loose cells of the ground: a lot goes to the cell of its centre at the smallest level
   whose cells are as wide as its box (192 m, then 384 m...), and each cell keeps the box of its lots' boxes, the box
   of their LOD centres and the widest LOD range among them. A view first tests each cell as visible_sides tests a lot
   (its sides, then its LOD reach), and walks only the lots of the cells that pass, in the draw order: a lot a cell
   leaves out would have failed its own test (its box inside the cell's, its LOD centre inside the cell's LOD box, its
   range inside the cell's), so the same lots are drawn in the same order. */
#include "track.h"
#include "glview.h"
#include "hat.h"
#include "mas.h"
#include "matreg.h"
#include "omni.h"
#include "shaders.h"
#include "shadows.h"
#include "sky.h"
#include "texanim.h"

#include "common.h"
#include "plat.h"
#include "port.h"
#include "track_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The smallest cells' side (metres); a level's cells are twice its level below's. */
#define CELL_BASE 192.0f
#define CELL_LEVELS 16

typedef struct DrawCell {
    float c[3], e[3];     /* the box of its lots' boxes, widened a little (cell_widen) */
    float lc[3], le[3];   /* the box of its lots' LOD centres (a merged lot's: its members' box) */
    float in2, out2;      /* the smallest LODIn^2 and the largest LODOut^2 of its lots */
    int no_lod;           /* a lot of it has no LOD range: the cell's LOD reach is not tested */
    int first, count;     /* its lots' positions in the draw order, g_cell_pos[first..first + count), ascending */
} DrawCell;

static DrawCell *g_cells;
static int g_cell_n, *g_cell_pos, g_cell_total;
/* The positions of the draw order the last view kept (one bit each), and what that view was. */
static uint64_t *g_cand;
static int g_cand_words;
static struct {
    Frustum fr;
    float eye[3], bias;
    int refl, valid;
} g_cand_view;
/* Test word "cellcheck": each view's lots its cells leave out, tested as the walks test them; a lot that test would
   keep is a fault (none expected), counted in the log's line every 2,000 views. */
static struct {
    int on;
    unsigned views, left, seen;
} g_check;

/* The level and cell of a lot: the smallest level whose cells are as wide as its box on the ground. */
static void lot_cell(const Batch *b, int *level, int *cx, int *cz) {
    float width = 2.0f * (b->e[0] > b->e[2] ? b->e[0] : b->e[2]), side = CELL_BASE;
    int k = 0;
    while (k < CELL_LEVELS - 1 && width > side) {
        side *= 2.0f;
        k++;
    }
    *level = k;
    *cx = (int)floorf(b->c[0] / side);
    *cz = (int)floorf(b->c[2] / side);
}

static uint64_t cell_key(int level, int cx, int cz) {
    return (uint64_t)(unsigned)level << 56 ^ (uint64_t)(uint32_t)(cx & 0x0FFFFFFF) << 28 ^ (uint32_t)(cz & 0x0FFFFFFF);
}

/* A box grown by a little more than the rounding of the views' tests, so that a cell never leaves out a lot whose
   own test it would pass. */
static void cell_widen(float c[3], float e[3], const float lo[3], const float hi[3]) {
    int k;
    for (k = 0; k < 3; k++) {
        c[k] = 0.5f * (lo[k] + hi[k]);
        e[k] = 0.5f * (hi[k] - lo[k]) * 1.001f + 0.01f + fabsf(c[k]) * 1e-6f;
    }
}

/* Each position of the draw order's cell (cell_of[p]), the cells made by an open table of their keys. */
static int cells_number(int *cell_of, int total) {
    int cap = 64, p, n = 0;
    uint64_t *keys;
    int *ids;
    while (cap < 2 * total) cap *= 2;
    keys = malloc((size_t)cap * sizeof(uint64_t));
    ids = malloc((size_t)cap * sizeof(int));
    if (!keys || !ids) {
        free(keys);
        free(ids);
        return -1;
    }
    for (p = 0; p < cap; p++) ids[p] = -1;
    for (p = 0; p < total; p++) {
        int level, cx, cz;
        uint64_t key;
        unsigned h;
        lot_cell(&g_batches[g_order[p]], &level, &cx, &cz);
        key = cell_key(level, cx, cz);
        h = (unsigned)((key * 0x9E3779B97F4A7C15ull) >> 40) & (unsigned)(cap - 1);
        while (ids[h] >= 0 && keys[h] != key) h = (h + 1) & (unsigned)(cap - 1);
        if (ids[h] < 0) {
            keys[h] = key;
            ids[h] = n++;
        }
        cell_of[p] = ids[h];
    }
    free(keys);
    free(ids);
    return n;
}

/* A cell's boxes and LOD range from its lots. */
static void cell_bounds(DrawCell *c) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    float llo[3] = {1e30f, 1e30f, 1e30f}, lhi[3] = {-1e30f, -1e30f, -1e30f};
    int i, k;
    c->in2 = INFINITY;
    c->out2 = 0.0f;
    c->no_lod = 0;
    for (i = c->first; i < c->first + c->count; i++) {
        const Batch *b = &g_batches[g_order[g_cell_pos[i]]];
        for (k = 0; k < 3; k++) {
            if (b->c[k] - b->e[k] < lo[k]) lo[k] = b->c[k] - b->e[k];
            if (b->c[k] + b->e[k] > hi[k]) hi[k] = b->c[k] + b->e[k];
            if (b->lod_c[k] - b->lod_e[k] < llo[k]) llo[k] = b->lod_c[k] - b->lod_e[k];
            if (b->lod_c[k] + b->lod_e[k] > lhi[k]) lhi[k] = b->lod_c[k] + b->lod_e[k];
        }
        if (!b->lod) c->no_lod = 1;
        if (b->lod_in2 < c->in2) c->in2 = b->lod_in2;
        if (b->lod_out2 > c->out2) c->out2 = b->lod_out2;
    }
    cell_widen(c->c, c->e, lo, hi);
    cell_widen(c->lc, c->le, llo, lhi);
}

void draw_cells_free(void) {
    free(g_cells);
    free(g_cell_pos);
    free(g_cand);
    g_cells = 0;
    g_cell_pos = 0;
    g_cand = 0;
    g_cell_n = g_cell_total = g_cand_words = 0;
    g_cand_view.valid = 0;
}

/* The cells of the draw order, at the upload's end (after build_order); none when the choice is off or the heap has no
   room (every lot is then tested in each view, as the game). */
void draw_cells_make(void) {
    int total = g_order_start[ORD_COUNT], p, n, *cell_of, *fill;
    char line[200];
    draw_cells_free();
    if (!port_on(PORT_DRAW_CELLS) || total < 1) return;
    cell_of = malloc((size_t)total * sizeof(int));
    n = cell_of ? cells_number(cell_of, total) : -1;
    g_cells = n > 0 ? calloc((size_t)n, sizeof(DrawCell)) : 0;
    g_cell_pos = g_cells ? malloc((size_t)total * sizeof(int)) : 0;
    g_cand_words = (total + 63) / 64;
    g_cand = g_cell_pos ? malloc((size_t)g_cand_words * sizeof(uint64_t)) : 0;
    fill = g_cand ? malloc((size_t)n * sizeof(int)) : 0;
    if (!fill) {
        free(cell_of);
        draw_cells_free();
        return;
    }
    for (p = 0; p < total; p++) g_cells[cell_of[p]].count++;
    for (p = 0, g_cell_total = 0; p < n; p++) {
        g_cells[p].first = fill[p] = g_cell_total;
        g_cell_total += g_cells[p].count;
    }
    for (p = 0; p < total; p++) g_cell_pos[fill[cell_of[p]]++] = p;
    for (p = 0; p < n; p++) cell_bounds(&g_cells[p]);
    g_cell_n = n;
    free(fill);
    free(cell_of);
    memset(&g_check, 0, sizeof(g_check));
    g_check.on = glview_compat_word("cellcheck");
    snprintf(line, sizeof(line), "track cells: %d lots of the draw order in %d cells (~Draw Cells, %g m and up)", total,
             n, (double)CELL_BASE);
    glview_log(line);
}

/* The cell's box wholly outside a side of the view, as visible_sides tests a lot's. */
static int cell_out_of_view(const DrawCell *c, const Frustum *fr) {
    int i;
    for (i = 0; i < 5; i++) {
        const float *n = fr->n[i];
        float s = n[0] * c->c[0] + n[1] * c->c[1] + n[2] * c->c[2] + fr->d[i];
        float reach = fabsf(n[0]) * c->e[0] + fabsf(n[1]) * c->e[1] + fabsf(n[2]) * c->e[2];
        if (s + reach < 0.0f) return 1;
    }
    return 0;
}

/* Every lot of the cell outside its LOD range seen from eye: its LOD box's nearest point beyond the widest LODOut, or
   its farthest within the smallest LODIn (members_reach's test with a wider margin). */
static int cell_out_of_range(const DrawCell *c, const float eye[3], float bias) {
    float near2 = 0.0f, far2 = 0.0f;
    int k;
    if (c->no_lod) return 0;
    for (k = 0; k < 3; k++) {
        float d = fabsf(c->lc[k] - eye[k]), n = d - c->le[k], f = d + c->le[k];
        if (n > 0.0f) near2 += n * n;
        far2 += f * f;
    }
    return near2 * bias * 0.998f > c->out2 || far2 * bias * 1.002f <= c->in2;
}

static void cells_check(const Frustum *fr, const float eye[3]) {
    char line[200];
    int p;
    for (p = 0; p < g_cell_total; p++) {
        if (g_cand[p >> 6] >> (p & 63) & 1u) continue;
        g_check.left++;
        if (track_lot_seen(p, fr, eye)) g_check.seen++;
    }
    if (++g_check.views % 2000u) return;
    snprintf(line, sizeof(line), "track cells check: %u views, %u lots left out by their cells, %u of them seen by their "
             "own test", g_check.views, g_check.left, g_check.seen);
    glview_log(line);
}

/* The candidates of a view: the positions of the lots of the cells it sees (1 when the cells are in use); kept while
   the next view is the same (the main view's classes, a cascade's walks). */
int draw_cells_view(const Frustum *fr, const float eye[3]) {
    float bias = track_lod_bias();
    int i, refl = g_refl_draw != 0;
    if (!g_cells) return 0;
    if (g_cand_view.valid && g_cand_view.refl == refl && g_cand_view.bias == bias &&
        !memcmp(&g_cand_view.fr, fr, sizeof(*fr)) && !memcmp(g_cand_view.eye, eye, sizeof(g_cand_view.eye)))
        return 1;
    memset(g_cand, 0, (size_t)g_cand_words * sizeof(uint64_t));
    for (i = 0; i < g_cell_n; i++) {
        const DrawCell *c = &g_cells[i];
        int k;
        if (cell_out_of_view(c, fr) || (!refl && cell_out_of_range(c, eye, bias))) continue;
        for (k = c->first; k < c->first + c->count; k++) {
            int p = g_cell_pos[k];
            g_cand[p >> 6] |= 1ull << (p & 63);
        }
    }
    g_cand_view.fr = *fr;
    memcpy(g_cand_view.eye, eye, sizeof(g_cand_view.eye));
    g_cand_view.bias = bias;
    g_cand_view.refl = refl;
    g_cand_view.valid = 1;
    if (g_check.on) cells_check(fr, eye);
    return 1;
}

/* The first candidate of the last view at position p or after it (g_cell_total past the last). */
int draw_cells_next(int p) {
    int w;
    uint64_t bits;
    if (p >= g_cell_total) return p;
    w = p >> 6;
    bits = g_cand[w] & (~0ull << (p & 63));
    while (!bits) {
        if (++w >= g_cand_words) return g_cell_total;
        bits = g_cand[w];
    }
    return (w << 6) + __builtin_ctzll(bits);
}
