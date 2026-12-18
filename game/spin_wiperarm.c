/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The car model's side of its wiper file's pieces (wiperfile.h; docs/MODDING_WIPERS.md): the list of the model's
   wipers, a jointed blade's arms measured on the model and its blade laid on the car's glass (wiperarm.h), the surface
   such a blade wipes, the second side of the pieces the file moves. */
#include "spin.h"
#include "common.h"
#include "glview.h"
#include "gmt.h"
#include "matreg.h"
#include "occl.h"
#include "omni.h"
#include "physics.h"
#include "port.h"
#include "rainfx.h"
#include "rearview.h"
#include "shaders.h"
#include "shadows.h"
#include "soft.h"
#include "texanim.h"
#include "track.h"
#include "vec3.h"
#include "wiperarm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "spin_internal.h"

/* ---- the model's wipers ---- */

static void slot_default(WiperSlot *s) {
    memset(s, 0, sizeof(*s));
    s->axis[1] = 1.0f;
    s->inst = -1;
}

int wslots_room(int n) {
    int k;
    if (!LIST_ROOM(g_m->ws, g_m->ws_cap, n)) return 0;
    for (k = g_m->ws_n; k < n; k++) slot_default(&g_m->ws[k]);
    if (n > g_m->ws_n) g_m->ws_n = n;
    return 1;
}

void wslots_none(void) {
    int k;
    for (k = 0; k < g_m->ws_n; k++) {
        free(g_m->ws[k].arms);
        slot_default(&g_m->ws[k]);
    }
    g_m->ws_n = 0;
}

void wslots_free(SpinModel *m) {
    int k;
    for (k = 0; k < m->ws_n; k++) free(m->ws[k].arms);
    free(m->ws);
    m->ws = 0;
    m->ws_n = m->ws_cap = 0;
}

int wipers_turned_by_game(void) {
    int k;
    for (k = 0; k < WIPER_GAME_BLADES && k < g_m->ws_n; k++)
        if (g_m->ws[k].turn.rate[1] > 0.0f)
            return dv_find(k_wiper_game_names[0]) >= 0 || dv_find(k_wiper_game_names[1]) >= 0;
    return 0;
}

void wf_drop(void) {
    if (g_m->wf) wiper_file_free(g_m->wf);
    free(g_m->wf);
    g_m->wf = 0;
    g_m->wf_on = g_m->wf_src = g_m->wf_own = 0;
}

/* ---- a jointed blade measured on the model ---- */

/* A triangle's corners in the car at the model's pose, its piece's own move (Move=, Turn=) made; m 0 none. */
static void pose_triangle(const SpinPart *part, int t, const float *m, float c[3][3]) {
    int k;
    for (k = 0; k < 3; k++) {
        wt_lay_point(part, part->verts + (size_t)part->indices[t * 3 + k] * 8, c[k]);
        if (m) v3_point(c[k], m, c[k]);
    }
}

/* The pieces of slot w of a role the model draws: of its nearest level of detail (far 0), else of any. */
static int role_part(const SpinPart *part, int w, int role, int far) {
    return part->instance == g_m->ws[w].inst && part->wt_blade && part->wt_role == role && part->verts &&
           part->indices && !part->scene && part_drawn(part) && (far || part->lod_in <= 0.0f);
}

/* The vertex farthest from a place (across the axis) of the pieces of a role, in out: 0 none. */
static int role_farthest(int w, int role, const float from[3], const float *pm, float out[3]) {
    const float *n = g_m->ws[w].axis;
    float best = 0.0f, c[3][3], d[3];
    int p, t, k;
    for (p = 0; p < g_part_count; p++) {
        if (!role_part(&g_parts[p], w, role, 0)) continue;
        for (t = 0; t < g_parts[p].icount / 3; t++) {
            pose_triangle(&g_parts[p], t, pm, c);
            for (k = 0; k < 3; k++) {
                v3_sub(d, c[k], from);
                v3_mad(d, d, n, -v3_dot(d, n));
                if (v3_dot(d, d) <= best) continue;
                best = v3_dot(d, d);
                v3_copy(out, c[k]);
            }
        }
    }
    return best > 0.0f;
}

/* The carried piece's surface as points about a centimetre apart, seen along the axis: x, y across it, h its height
   away from the glass. */
typedef struct CarriedPoints {
    float (*p)[3];
    int n, cap;
    float at[3], x[3], y[3], up[3]; /* the frame: the first hold, the directions of x and y, away from the glass */
} CarriedPoints;

#define POINT_STEP 0.01f
/* Points along one side of a triangle at most: a piece is a blade's size. */
#define SIDE_POINTS 120

static void points_add(CarriedPoints *q, const float p[3]) {
    float d[3];
    if (!LIST_ROOM(q->p, q->cap, q->n + 1)) return;
    v3_sub(d, p, q->at);
    v3_set(q->p[q->n++], v3_dot(d, q->x), v3_dot(d, q->y), v3_dot(d, q->up));
}

/* Points over a triangle, rows along its longest side. */
static void points_triangle(CarriedPoints *q, float c[3][3]) {
    float side[3], l[3], area, l0, n[3], e[3], a[3], b[3], p[3];
    int k, at = 0, i, j, nu, nv, row;
    for (k = 0; k < 3; k++) {
        l[k] = v3_dist(c[k], c[(k + 1) % 3]);
        if (l[k] > l[at]) at = k;
    }
    l0 = l[at];
    if (!(l0 > 0.0f)) return;
    v3_sub(side, c[(at + 1) % 3], c[at]);
    v3_sub(e, c[(at + 2) % 3], c[at]);
    v3_cross(n, side, e);
    area = v3_len(n);
    if (!(area > 0.0f)) return;
    nu = 1 + (int)fminf(l0 / POINT_STEP, SIDE_POINTS);
    nv = 1 + (int)fminf(area / l0 / POINT_STEP, SIDE_POINTS);
    for (j = 0; j <= nv; j++) {
        v3_lerp(a, c[at], c[(at + 2) % 3], (float)j / (float)nv);
        v3_lerp(b, c[(at + 1) % 3], c[(at + 2) % 3], (float)j / (float)nv);
        row = j == nv ? 0 : 1 + nu * (nv - j) / nv;
        for (i = 0; i <= row; i++) {
            v3_lerp(p, a, b, row ? (float)i / (float)row : 0.0f);
            points_add(q, p);
        }
    }
}

/* A straight blade among the points: its way (cos, sin), its line's distance from the origin along (-sin, cos), its
   ends along the way, the length its points cover (m). */
typedef struct BladeLine {
    float c, s, off, from, to, length;
} BladeLine;

#define LINE_WAYS 60      /* directions tried over half a turn */
#define LINE_BINS 256     /* lines side by side, a centimetre apart */
#define LINE_CELLS 256    /* a line's cells, a centimetre each */
#define LINE_HALF 0.015f  /* a point within this of a line is on it */

static int cells_on(const uint32_t cell[LINE_CELLS / 32]) {
    int k, n = 0;
    for (k = 0; k < LINE_CELLS; k++) n += (int)(cell[k / 32] >> (k % 32)) & 1;
    return n;
}

/* 1 when a point belongs to the half asked for (side -1 the one toward the first hold, 1 the other, 0 both): split
   across the way from hold to hold. */
static int on_side(const float p[3], const float holds[2], int side) {
    float l2 = holds[0] * holds[0] + holds[1] * holds[1];
    return !side || (p[0] * holds[0] + p[1] * holds[1] < 0.5f * l2) == (side < 0);
}

/* The line a blade's length of points lies on, the longest: among the points of a half (on_side); across: not along
   the way from hold to hold (the bar between two blades). 0 none. */
static int blade_line(const CarriedPoints *q, const float holds[2], int side, int across, BladeLine *best) {
    static uint32_t cell[LINE_BINS][LINE_CELLS / 32];
    float l = hypotf(holds[0], holds[1]);
    int way, i, b;
    memset(best, 0, sizeof(*best));
    for (way = 0; way < LINE_WAYS; way++) {
        float a = 3.14159265f * (float)way / LINE_WAYS, c = cosf(a), s = sinf(a);
        if (across && fabsf(c * holds[0] + s * holds[1]) > 0.7f * l) continue;
        memset(cell, 0, sizeof(cell));
        for (i = 0; i < q->n; i++) {
            const float *p = q->p[i];
            int x = (int)floorf((p[0] * c + p[1] * s) * 100.0f) + LINE_CELLS / 2;
            int y = (int)floorf((p[1] * c - p[0] * s) * 100.0f) + LINE_BINS / 2, k;
            if (x < 0 || x >= LINE_CELLS || !on_side(p, holds, side)) continue;
            for (k = y - 1; k <= y + 1; k++)
                if (k >= 0 && k < LINE_BINS) cell[k][x / 32] |= 1u << (x % 32);
        }
        for (b = 0; b < LINE_BINS; b++) {
            float length = 0.01f * (float)cells_on(cell[b]);
            if (length <= best->length) continue;
            best->length = length;
            best->c = c;
            best->s = s;
            best->off = ((float)(b - LINE_BINS / 2) + 0.5f) * 0.01f;
        }
    }
    return best->length > 0.05f;
}

/* The line brought through its points' middle and along them (least squares), then its ends. */
static void line_refine(const CarriedPoints *q, const float holds[2], int side, BladeLine *l) {
    int pass, i;
    for (pass = 0; pass < 3; pass++) {
        double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, k;
        float lo = 1e9f, hi = -1e9f, c, s, way[2];
        for (i = 0; i < q->n; i++) {
            float x = q->p[i][0] * l->c + q->p[i][1] * l->s, y = q->p[i][1] * l->c - q->p[i][0] * l->s - l->off;
            if (fabsf(y) > LINE_HALF || !on_side(q->p[i], holds, side)) continue;
            n += 1;
            sx += x;
            sy += y;
            sxx += (double)x * x;
            sxy += (double)x * y;
            lo = fminf(lo, x);
            hi = fmaxf(hi, x);
        }
        if (n < 2 || n * sxx - sx * sx < 1e-9) return;
        l->from = lo;
        l->to = hi;
        k = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        /* y = off' + k x about the line: turned by atan(k) */
        c = (float)(1.0 / sqrt(1.0 + k * k));
        s = (float)(k / sqrt(1.0 + k * k));
        l->off = (float)(l->off + (sy - k * sx) / n) * c;
        way[0] = l->c;
        way[1] = l->s;
        l->c = way[0] * c - way[1] * s;
        l->s = way[1] * c + way[0] * s;
    }
}

/* The blade on a line as the glass meets it: at WIPER_RUBBER_POINTS places from one end to the other, its lowest point
   toward the glass (the rubber's edge). */
static void line_rubber(const CarriedPoints *q, const float holds[2], int side, const BladeLine *l, WiperRubber *r) {
    float step = (l->to - l->from) / WIPER_RUBBER_POINTS, low[WIPER_RUBBER_POINTS];
    int i, k;
    for (k = 0; k < WIPER_RUBBER_POINTS; k++) low[k] = 1e9f;
    for (i = 0; i < q->n; i++) {
        const float *p = q->p[i];
        float x = p[0] * l->c + p[1] * l->s;
        if (fabsf(p[1] * l->c - p[0] * l->s - l->off) > LINE_HALF || !on_side(p, holds, side)) continue;
        k = (int)((x - l->from) / step);
        k = k < 0 ? 0 : k >= WIPER_RUBBER_POINTS ? WIPER_RUBBER_POINTS - 1 : k;
        low[k] = fminf(low[k], p[2]);
    }
    for (k = 0; k < WIPER_RUBBER_POINTS; k++) {
        float x = l->from + (l->to - l->from) * (float)k / (WIPER_RUBBER_POINTS - 1), h = low[k];
        /* (a place without a point of its own: the one beside) */
        for (i = 1; i < WIPER_RUBBER_POINTS && h > 1e8f; i++) {
            if (k - i >= 0) h = fminf(h, low[k - i]);
            if (k + i < WIPER_RUBBER_POINTS) h = fminf(h, low[k + i]);
        }
        v3_mad(r->p[k], q->at, q->x, x * l->c - l->off * l->s);
        v3_mad(r->p[k], r->p[k], q->y, x * l->s + l->off * l->c);
        v3_mad(r->p[k], r->p[k], q->up, h);
    }
}

/* The blades of the carried piece of slot w: two when each half of it, about the middle of its holds, has one, side by
   side (the bar between them lies from hold to hold); else one. */
#define BLADE_LEAST 0.15f /* a blade is this long at least (m) */
#define BLADES_APART 0.12f
static void carried_rubbers(int w, WiperArms *a, const float *pm, const float up[3]) {
    CarriedPoints q;
    BladeLine l[2];
    float c[3][3], holds[2], d[3];
    int p, t, far;
    memset(&q, 0, sizeof(q));
    v3_copy(q.at, a->end);
    v3_copy(q.x, a->x);
    v3_copy(q.up, up);
    v3_cross(q.y, q.up, q.x);
    for (far = 0; far < 2 && !q.n; far++) {
        for (p = 0; p < g_part_count; p++) {
            if (!role_part(&g_parts[p], w, WIPER_ROLE_CARRIED, far)) continue;
            for (t = 0; t < g_parts[p].icount / 3; t++) {
                pose_triangle(&g_parts[p], t, pm, c);
                points_triangle(&q, c);
            }
        }
    }
    v3_sub(d, a->end2, a->end);
    holds[0] = a->two ? v3_dot(d, q.x) : 0.0f;
    holds[1] = a->two ? v3_dot(d, q.y) : 0.0f;
    a->rubbers = 0;
    if (hypotf(holds[0], holds[1]) > BLADES_APART && blade_line(&q, holds, -1, 1, &l[0]) &&
        blade_line(&q, holds, 1, 1, &l[1]) && l[0].length > BLADE_LEAST && l[1].length > BLADE_LEAST &&
        fabsf(l[0].c * l[1].c + l[0].s * l[1].s) > 0.95f) {
        for (t = 0; t < 2; t++) {
            line_refine(&q, holds, t ? 1 : -1, &l[t]);
            line_rubber(&q, holds, t ? 1 : -1, &l[t], &a->rubber[t]);
        }
        a->rubbers = 2;
    } else if (blade_line(&q, holds, 0, 0, &l[0])) {
        line_refine(&q, holds, 0, &l[0]);
        line_rubber(&q, holds, 0, &l[0], &a->rubber[0]);
        a->rubbers = 1;
    }
    free(q.p);
}

/* ---- the car's glass seen along a blade's axis ---- */

typedef struct GlassFace {
    float p[3][3]; /* its corners: x, y across the axis, h along it */
    float n[3];    /* its normal in the car, on the blade's side */
} GlassFace;

typedef struct GlassSeen {
    GlassFace *f;
    int n, cap;
    float at[3], x[3], y[3], up[3];
} GlassSeen;

/* A glass of two layers: the outer one within this of the one met (m). */
#define GLASS_LAYERS 0.012f

static int arms_glass_at(void *ctx, const float p[3], const float up[3], float about, float *h, float n[3]) {
    const GlassSeen *g = ctx;
    float d[3], x, y, hp, best = 1e30f, meet;
    int i, pass, at = -1;
    (void)up;
    v3_sub(d, p, g->at);
    x = v3_dot(d, g->x);
    y = v3_dot(d, g->y);
    hp = v3_dot(d, g->up);
    for (pass = 0; pass < 2; pass++) {
        float nearest = best;
        for (i = 0; i < g->n; i++) {
            const float(*c)[3] = g->f[i].p;
            float ax = c[1][0] - c[0][0], ay = c[1][1] - c[0][1], bx = c[2][0] - c[0][0], by = c[2][1] - c[0][1];
            float det = ax * by - ay * bx, u, v;
            if (fabsf(det) < 1e-12f) continue;
            u = ((x - c[0][0]) * by - (y - c[0][1]) * bx) / det;
            v = (ax * (y - c[0][1]) - ay * (x - c[0][0])) / det;
            if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
            meet = c[0][2] + u * (c[1][2] - c[0][2]) + v * (c[2][2] - c[0][2]) - hp;
            /* the nearest to the height asked for, then the outer layer beside it */
            if (pass == 0 ? fabsf(meet - about) < fabsf(best - about) : meet > best && meet < nearest + GLASS_LAYERS) {
                best = meet;
                at = i;
            }
        }
        if (at < 0) return 0;
    }
    *h = best;
    v3_copy(n, g->f[at].n);
    return 1;
}

/* A transparent part of the car's that may be its glass: of its nearest level of detail, not a lamp's glow nor a
   wiper's. */
static int glass_part(const SpinPart *part) {
    int i = part->instance;
    return !part->scene && part->verts && part->indices && part->dst_blend != GFX_ZERO && part->dst_blend != GFX_ONE &&
           part->lod_in <= 0.0f && part_drawn(part) && !part->corner && !part->wt_blade &&
           (i < 0 || (g_inst[i].light == LIGHT_NONE && wslot_of_name(g_inst[i].name) < 0));
}

/* The car's glass within reach of a first hold, of the view's own parts (inside 1 the cockpit's, 0 the others'). */
static void glass_seen(GlassSeen *g, const WiperArms *a, const float up[3], int inside, float reach) {
    int p, t, k;
    g->n = 0;
    v3_copy(g->at, a->pivot);
    v3_copy(g->x, a->x);
    v3_copy(g->up, up);
    v3_cross(g->y, up, a->x);
    for (p = 0; p < g_part_count; p++) {
        if (!glass_part(&g_parts[p]) || wt_inst_inside(g_parts[p].instance) != inside) continue;
        for (t = 0; t < g_parts[p].icount / 3; t++) {
            GlassFace f;
            float c[3][3], e1[3], e2[3], d[3], lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
            pose_triangle(&g_parts[p], t, 0, c);
            for (k = 0; k < 3; k++) {
                v3_sub(d, c[k], g->at);
                v3_set(f.p[k], v3_dot(d, g->x), v3_dot(d, g->y), v3_dot(d, g->up));
                lo[0] = fminf(lo[0], f.p[k][0]);
                lo[1] = fminf(lo[1], f.p[k][1]);
                hi[0] = fmaxf(hi[0], f.p[k][0]);
                hi[1] = fmaxf(hi[1], f.p[k][1]);
            }
            if (lo[0] > reach || lo[1] > reach || hi[0] < -reach || hi[1] < -reach) continue;
            v3_sub(e1, c[1], c[0]);
            v3_sub(e2, c[2], c[0]);
            v3_cross(f.n, e1, e2);
            if (!v3_made_unit(f.n, 1e-12f)) continue;
            if (v3_dot(f.n, up) < 0.0f) v3_scale(f.n, f.n, -1.0f);
            if (!LIST_ROOM(g->f, g->cap, g->n + 1)) return;
            g->f[g->n++] = f;
        }
    }
}

/* The farthest the arms carry a point of the blades from the first pivot. */
static float arms_reach(const WiperArms *a) {
    float most = a->arm, d;
    int r, k;
    for (r = 0; r < a->rubbers; r++)
        for (k = 0; k < WIPER_RUBBER_POINTS; k++) {
            d = a->arm + v3_dist(a->rubber[r].p[k], a->end);
            most = fmaxf(most, d);
        }
    return most;
}

/* The middle of the car's box (its nearest level of detail, its wheels with it). */
static void car_middle(float mid[3]) {
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    int p, v, k;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->scene || !part->verts || part->lod_in > 0.0f || part->icount < 12) continue;
        for (v = 0; v < part->vcount; v++)
            for (k = 0; k < 3; k++) {
                lo[k] = fminf(lo[k], part->verts[(size_t)v * 8 + k]);
                hi[k] = fmaxf(hi[k], part->verts[(size_t)v * 8 + k]);
            }
    }
    for (k = 0; k < 3; k++) mid[k] = lo[k] < hi[k] ? 0.5f * (lo[k] + hi[k]) : 0.0f;
}

/* Slot w's arms from the file's blade b, its blade laid on the glass; a hold the file leaves at 0 is the arm's farthest
   point from its pivot. None (the blade turns in one block) when the model has no first arm. */
static void slot_arms(int w, const WiperBlade *file, const float mid[3]) {
    WiperSlot *s = &g_m->ws[w];
    const float *pm = s->pm_on ? s->pm : 0;
    GlassSeen g;
    WiperBlade *b = malloc(sizeof(*b));
    WiperArms *a = malloc(sizeof(*a));
    float up[3], d[3];
    int inside = file->view == WIPER_VIEW_COCKPIT, pass, ok;
    if (!b || !a) goto out;
    *b = *file;
    v3_copy(b->pivot, s->pivot);
    ok = v3_dot(b->end, b->end) > 0.0f || role_farthest(w, WIPER_ROLE_ARM, b->pivot, 0, b->end);
    if (v3_dot(b->pivot2, b->pivot2) > 0.0f && !(v3_dot(b->end2, b->end2) > 0.0f))
        role_farthest(w, WIPER_ROLE_ARM2, b->pivot2, 0, b->end2);
    if (!ok || !wiper_arms_make(a, b, s->axis, s->turn.angle[0], s->turn.angle[1], pm)) goto out;
    v3_sub(d, a->end, mid);
    v3_scale(up, s->axis, v3_dot(d, s->axis) < 0.0f ? -1.0f : 1.0f);
    carried_rubbers(w, a, pm, up);
    memset(&g, 0, sizeof(g));
    /* the view's own glass, else the other's */
    for (pass = 0; pass < 2 && !a->laid; pass++) {
        glass_seen(&g, a, up, pass ? !inside : inside, arms_reach(a));
        wiper_arms_lay(a, up, arms_glass_at, &g);
    }
    free(g.f);
    s->arms = a;
    a = 0;
out:
    free(a);
    free(b);
}

/* log.txt: what the port made of a jointed blade. */
#define TO_DEGREES 57.29578f
static void arms_log(int k, const WiperArms *a) {
    char line[300];
    float lo[3] = {0.0f, 0.0f, 0.0f}, hi[3] = {0.0f, 0.0f, 0.0f};
    size_t n;
    int i;
    if (!a) {
        snprintf(line, sizeof(line), "wipers: blade %d: no arm found on the model: turned in one block", k + 1);
        glview_log(line);
        return;
    }
    n = (size_t)snprintf(line, sizeof(line), "wipers: blade %d: arms of %.0f and %.0f mm, %d rubber(s); ", k + 1,
                         (double)a->arm * 1000.0, (double)a->arm2 * 1000.0, a->rubbers);
    if (a->link)
        n += (size_t)snprintf(line + n, sizeof(line) - n, "turned by its linkage, %.1f degrees at most; ",
                              (double)(a->most * TO_DEGREES));
    else if (a->two)
        n += (size_t)snprintf(line + n, sizeof(line) - n, "keeps its way, the second arm gives %.1f mm (its linkage "
                              "%s, %.1f degrees at most); ", (double)a->give * 1000.0,
                              a->closes ? "closes" : "does not close", (double)(a->most * TO_DEGREES));
    if (!a->laid) snprintf(line + n, sizeof(line) - n, "no glass under it");
    for (i = 0; a->laid && i <= WIPER_LAY_STEPS; i++) {
        const float *l = &a->lay[i].lift;
        int c;
        for (c = 0; c < 3; c++) {
            lo[c] = fminf(lo[c], l[c]);
            hi[c] = fmaxf(hi[c], l[c]);
        }
    }
    if (a->laid)
        snprintf(line + n, sizeof(line) - n, "laid on its glass: raised %.1f to %.1f mm, tipped %.1f to %.1f, rolled "
                 "%.1f to %.1f degrees", (double)lo[0] * 1000.0, (double)hi[0] * 1000.0, (double)(lo[1] * TO_DEGREES),
                 (double)(hi[1] * TO_DEGREES), (double)(lo[2] * TO_DEGREES), (double)(hi[2] * TO_DEGREES));
    glview_log(line);
}

void wf_arms(int log) {
    const WiperFile *f = g_m->wf;
    float mid[3];
    int k, w, any = 0;
    if (!f || !g_m->wf_on) return;
    for (k = 0; k < f->count; k++) {
        if ((w = wf_slot(k)) < 0) continue;
        free(g_m->ws[w].arms);
        g_m->ws[w].arms = 0;
        if (!f->blade[k].jointed) continue;
        if (!any) car_middle(mid);
        any = 1;
        dv_roles();
        slot_arms(w, &f->blade[k], mid);
        if (log) arms_log(k, g_m->ws[w].arms);
    }
}

/* ---- the surface a jointed blade wipes ---- */

/* The carried piece's turn as a growing angle t of the sweep makes it, t (k[0] + k[1] t): the best of least squares. */
static void turn_fit(const WiperArms *a, float k[2]) {
    double tt = 0, t3 = 0, t4 = 0, ty = 0, tty = 0, det;
    float t0 = wiper_arms_turn(a, a->from);
    int i;
    k[0] = k[1] = 0.0f;
    if (!a->link) return;
    for (i = 1; i <= 32; i++) {
        double t = (a->to - a->from) * i / 32.0, y = wiper_arms_turn(a, a->from + (float)t) - t0;
        tt += t * t;
        t3 += t * t * t;
        t4 += t * t * t * t;
        ty += t * y;
        tty += t * t * y;
    }
    det = tt * t4 - t3 * t3;
    if (fabs(det) < 1e-12) return;
    k[0] = (float)((ty * t4 - tty * t3) / det);
    k[1] = (float)((tty * tt - ty * t3) / det);
}

int wslot_wiped(int w, float half, RainWiper *out, int cap) {
    const WiperArms *a = g_m->ws[w].arms;
    float start[16], d[3], u[3], v[3], hold[3], s0, s1, off;
    int r, n = 0;
    if (!a) return 0;
    wiper_arms_matrix(a, WIPER_ROLE_CARRIED, a->from, start);
    for (r = 0; r < a->rubbers && n < cap; r++, n++) {
        RainWiper *o = &out[n];
        const float *p0 = a->rubber[r].p[0], *p1 = a->rubber[r].p[WIPER_RUBBER_POINTS - 1];
        memset(o, 0, sizeof(*o));
        v3_point(d, start, p0);
        v3_point(u, start, p1);
        v3_point(hold, start, a->end);
        v3_sub(u, u, d);
        v3_mad(u, u, a->axis, -v3_dot(u, a->axis));
        if (!(v3_unit(u, 1e-6f) > 1e-6f)) return n;
        v3_sub(d, d, hold);
        s0 = v3_dot(d, u);
        s1 = s0 + v3_dist(p0, p1);
        /* its way the one it reaches farther to from the hold */
        if (-s0 > s1) {
            float t = -s0;
            s0 = -s1;
            s1 = t;
            v3_scale(u, u, -1.0f);
        }
        v3_cross(v, a->axis, u);
        off = v3_dot(d, v);
        /* the turn's centre moved so that the blade's line passes by the hold */
        v3_mad(o->pivot, a->pivot, v, off);
        v3_copy(o->axis, a->axis);
        v3_copy(o->ref, u);
        v3_sub(d, hold, a->pivot);
        o->r0 = s0;
        o->r1 = s1;
        o->arm = a->arm;
        o->lead = atan2f(v3_dot(d, v), v3_dot(d, u));
        turn_fit(a, o->turn);
        o->half = half;
        o->sweep = a->to - a->from;
        o->tol = 1.0f;
        o->law = 1;
        o->a0 = a->from;
        o->rate = g_m->ws[w].turn.rate[1];
    }
    return n;
}

/* ---- both sides of the pieces ---- */

/* The front of a part's face: the side its winding shows. */
static void face_front(const SpinPart *part, int t, float n[3]) {
    const uint16_t *ix = part->indices + (size_t)t * 3;
    const float *a = part->verts + (size_t)ix[0] * 8;
    float e1[3], e2[3];
    v3_sub(e1, part->verts + (size_t)ix[1] * 8, a);
    v3_sub(e2, part->verts + (size_t)ix[2] * 8, a);
    v3_cross(n, e2, e1);
    v3_unit(n, 1e-20f);
}

/* 1 when face t is a wall of something solid: straight behind it, a wall's thickness away at most, a face of the part
   turned the other way. Its second side is never seen but through the model's own slits. */
#define WALL_THICK 0.03f
static int face_of_solid(const SpinPart *part, int t) {
    const uint16_t *ix = part->indices + (size_t)t * 3;
    float o[3] = {0.0f, 0.0f, 0.0f}, n[3], d[3], at;
    int k, u;
    for (k = 0; k < 3; k++) v3_mad(o, o, part->verts + (size_t)ix[k] * 8, 1.0f / 3.0f);
    face_front(part, t, n);
    /* (from a hair before the face: a sheet modelled with its two sides has the other at no distance) */
    v3_mad(o, o, n, 1e-4f);
    v3_scale(d, n, -1.0f);
    for (u = 0; u < part->icount / 3; u++) {
        const uint16_t *iu = part->indices + (size_t)u * 3;
        float m[3];
        if (u == t) continue;
        if (!v3_ray_triangle(o, d, part->verts + (size_t)iu[0] * 8, part->verts + (size_t)iu[1] * 8,
                             part->verts + (size_t)iu[2] * 8, &at) || at < 0.0f || at > WALL_THICK)
            continue;
        face_front(part, u, m);
        if (v3_dot(m, n) < 0.0f) return 1;
    }
    return 0;
}

/* A part's vertices its sheets use given again after the others, their normals turned over, and each such face again,
   turned over, after itself (WT_BACK in its number): the port draws the second side of what a wiper file moves as the
   game draws the first, with its own light. A face of something solid (face_of_solid) stays alone. */
static void part_both_sides(SpinPart *part) {
    int nt = part->icount / 3, n = part->vcount, t, k, ni = 0;
    int *copy = malloc(sizeof(int) * (size_t)(part->vcount + 1));
    uint16_t *idx = malloc(sizeof(uint16_t) * (size_t)(part->icount * 2 + 1));
    uint32_t *num = malloc(sizeof(uint32_t) * (size_t)(nt * 2 + 1));
    float *verts = 0, *uv4 = 0, *bump = 0;
    uint32_t *colors = 0;
    if (!copy || !idx || !num) goto out;
    for (k = 0; k < part->vcount; k++) copy[k] = -1;
    for (t = 0; t < nt; t++) {
        const uint16_t *ix = part->indices + (size_t)t * 3;
        int both = !face_of_solid(part, t), f;
        for (f = 0; f <= both; f++, ni++) {
            /* (the copies' places follow: they are known once every face has been seen) */
            num[ni] = f ? WT_TRI(part, t) | WT_BACK : WT_TRI(part, t);
            for (k = 0; k < 3; k++) idx[ni * 3 + k] = ix[f ? (3 - k) % 3 : k];
        }
        for (k = 0; k < 3 && both; k++)
            if (copy[ix[k]] < 0) copy[ix[k]] = n++;
    }
    if (n == part->vcount || n > 65535) goto out;
    for (t = 0; t < ni; t++)
        for (k = 0; k < 3 && num[t] & WT_BACK; k++) idx[t * 3 + k] = (uint16_t)copy[idx[t * 3 + k]];
#define ROOM(to, from, each) \
    if ((from) && !((to) = malloc(sizeof(*(to)) * (each) * (size_t)n))) goto out; \
    if (from) memcpy((to), (from), sizeof(*(to)) * (each) * (size_t)part->vcount)
    ROOM(verts, part->verts, 8);
    ROOM(uv4, part->uv4, 8);
    ROOM(colors, part->colors, 2);
    ROOM(bump, part->bump, 6);
#undef ROOM
    for (k = 0; k < part->vcount; k++) {
        int c = copy[k], i;
        if (c < 0) continue;
        memcpy(verts + (size_t)c * 8, part->verts + (size_t)k * 8, 8 * sizeof(float));
        for (i = 3; i < 6; i++) verts[(size_t)c * 8 + i] = -verts[(size_t)c * 8 + i];
        if (uv4) memcpy(uv4 + (size_t)c * 8, part->uv4 + (size_t)k * 8, 8 * sizeof(float));
        if (colors) memcpy(colors + (size_t)c * 2, part->colors + (size_t)k * 2, 2 * sizeof(uint32_t));
        if (bump) memcpy(bump + (size_t)c * 6, part->bump + (size_t)k * 6, 6 * sizeof(float));
    }
#define TAKE(of, made) track_scratch_free(of), (of) = (made), (made) = 0
    TAKE(part->verts, verts);
    TAKE(part->uv4, uv4);
    TAKE(part->colors, colors);
    TAKE(part->bump, bump);
    TAKE(part->indices, idx);
#undef TAKE
    free(part->wt_tri);
    part->wt_tri = num;
    num = 0;
    part->vcount = n;
    part->icount = ni * 3;
out:
    free(copy);
    free(idx);
    free(num);
    free(verts);
    free(uv4);
    free(colors);
    free(bump);
}

void wf_both_sides(void) {
    int p, w;
    if (!g_m->wf || !g_m->wf_on || !port_on(PORT_WIPER_BOTH_SIDES)) return;
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        if (part->scene || !part->verts || !part->indices || !part_rmat(part)->cull) continue;
        w = part->instance >= 0 ? wslot_of_name(g_inst[part->instance].name) : -1;
        if (part->wt_blade || (w >= 0 && wf_blade_of(w) >= 0)) part_both_sides(part);
    }
}
