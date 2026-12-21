/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The pieces of a car that come off (spec_contact 17): their meshes and instances, their halves, and the support
   of the instances that never come off (~Part Needs A Support). */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "glview.h"
#include "gmt.h"
#include "gmtcrypt.h"
#include "fsutil.h"
#include "image.h"
#include "lights.h"
#include "physics.h"
#include "mas.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "race.h"
#include "rainfx.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "texcache.h"
#include "texanim.h"
#include "track.h"
#include "upfile.h"
#include "matreg.h"
#include "modfs.h"
#include "wiperfile.h"


#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

/* A piece's mesh while the model loads (spec_circuits 4.9): the instance takes the pose of its last mesh
   (spec_scene_reflets 2); a piece keeps its first mesh's vertices and the contact points' choice of its largest mesh,
   its own vertices (the GMT's, before its matrix: B (v - pivot)), their box and farthest one. */
static void piece_sample(SpinPiece *pc, const float *v, int n) {
    int want = n < 8 ? n : 8, got = 0, i, j;
    /* The game's choice, geometry alone: the farthest from the origin, then each time the farthest from those taken
       (the first of equals). objects.c makes it again on these points, in this order, the same. */
    while (got < want) {
        float best = -1.0f;
        int bi = 0;
        for (i = 0; i < n; i++) {
            const float *q = v + (size_t)i * 3;
            float score;
            if (got == 0) {
                score = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
            } else {
                score = 3.4028235e38f;
                for (j = 0; j < got; j++) {
                    float dx = q[0] - pc->pts[j][0], dy = q[1] - pc->pts[j][1], dz = q[2] - pc->pts[j][2], d = dx * dx + dy * dy + dz * dz;
                    if (d < score) score = d;
                }
            }
            if (best < score) {
                best = score;
                bi = i;
            }
        }
        memcpy(pc->pts[got++], v + (size_t)bi * 3, 3 * sizeof(float));
    }
    pc->npts = got;
}

/* While a race model loads, each piece's meshes (spec_contact 18): the own vertices of its drawn meshes in load order
   (the first one's and the largest one's places kept), and for the centring the game gives its instance, the meshes of
   the instance's list (the game's marks): the first one's vertices' sum, each mark's box. */
typedef struct PieceAcc {
    float *v;
    int nv, cap;
    int first_n;       /* the first drawn mesh: v[0 .. first_n) */
    int big0, big_n;   /* the largest drawn mesh: v[big0 .. big0 + big_n) */
    int listed;        /* meshes of the instance's list so far */
    float sum[3];      /* the list's first mesh: its vertices' sum (each addition stored as a float) */
    int sum_n;
    int mark_n[5];
    float lo[5][3], hi[5][3];
} PieceAcc;
static PieceAcc g_pacc[PHYS_GONE_N];

/* A vertex of a mesh in its GMT's own frame (before the GMT's matrix: B (v - pivot)), as the game keeps it. */
static void mesh_own(const GmtMesh *mesh, const float *q, float o[3]) {
    float d[3];
    int k;
    for (k = 0; k < 3; k++) d[k] = q[k] - mesh->origin[k];
    for (k = 0; k < 3; k++) o[k] = mesh->basis[3 * k] * d[0] + mesh->basis[3 * k + 1] * d[1] + mesh->basis[3 * k + 2] * d[2];
}

void piece_begin(void) {
    int b;
    for (b = 0; b < PHYS_GONE_N; b++) {
        free(g_pacc[b].v);
        memset(&g_pacc[b], 0, sizeof(g_pacc[b]));
    }
}

void piece_mesh(int inst, const GmtMesh *mesh) {
    SpinInstance *in;
    SpinPiece *pc;
    PieceAcc *a;
    int nv = 0, p, i;
    if (inst < 0 || inst >= g_inst_count) return;
    in = &g_inst[inst];
    memcpy(in->pivot, mesh->origin, sizeof(in->pivot));
    memcpy(in->basis, mesh->basis, sizeof(in->basis));
    in->posed = 1;
    if (in->piece < 0 || in->piece >= PHYS_GONE_N) return;
    pc = &g_m->piece[in->piece];
    a = &g_pacc[in->piece];
    for (p = 0; p < mesh->prim_count; p++) nv += mesh->prims[p].vcount;
    if (nv <= 0) return;
    if (!LIST_ROOM(a->v, a->cap, (a->nv + nv) * 3)) return;
    if (pc->inst < 0) {
        pc->inst = inst;
        a->first_n = nv;
    }
    if (nv > a->big_n) {
        a->big0 = a->nv;
        a->big_n = nv;
    }
    for (p = 0; p < mesh->prim_count; p++) {
        const GmtPrim *pr = &mesh->prims[p];
        for (i = 0; i < pr->vcount; i++) mesh_own(mesh, pr->verts + (size_t)i * 8, a->v + (size_t)a->nv++ * 3);
    }
}

/* Its mark in its instance's list: 0 unless LODIn is 0; then 4, or 2 for a shadow object whose shadow is made (the PLR
   Shadows allows the moving shadows for a Moveable instance, the fixed ones otherwise, spec_circuits 1.4), less 1 for a
   CollTarget. -1: not in the list (a ShadowObject without its shadow stays only as a CollTarget). */
int mesh_mark(const MeshReq *r) {
    int shadow = 0;
    if (r->shadow) {
        int s = (int)settings_value("Shadows", 1.0f);
        shadow = g_inst[r->inst].moveable ? s >= 2 : (s == 1 || s >= 3);
        if (!shadow && !r->coll) return -1;
    }
    return r->lod_in != 0.0f ? 0 : (shadow ? 2 : 4) - (r->coll ? 1 : 0);
}

/* A mesh of a piece's instance list, in file order (the centring's inputs). */
void piece_list(const MeshReq *r, const GmtMesh *mesh) {
    PieceAcc *a;
    int b, mark, p, i, k;
    if (r->inst < 0 || r->inst >= g_inst_count || (b = g_inst[r->inst].piece) < 0 || b >= PHYS_GONE_N) return;
    if ((mark = mesh_mark(r)) < 0) return;
    a = &g_pacc[b];
    if (!a->mark_n[mark]) {
        for (k = 0; k < 3; k++) {
            a->lo[mark][k] = FLT_MAX;
            a->hi[mark][k] = -FLT_MAX;
        }
    }
    a->mark_n[mark]++;
    for (p = 0; p < mesh->prim_count; p++) {
        const GmtPrim *pr = &mesh->prims[p];
        for (i = 0; i < pr->vcount; i++) {
            float o[3];
            mesh_own(mesh, pr->verts + (size_t)i * 8, o);
            for (k = 0; k < 3; k++) {
                if (o[k] < a->lo[mark][k]) a->lo[mark][k] = o[k];
                if (o[k] > a->hi[mark][k]) a->hi[mark][k] = o[k];
                if (!a->listed) a->sum[k] = a->sum[k] + o[k];
            }
            if (!a->listed) a->sum_n++;
        }
    }
    a->listed++;
}

/* The model loaded: each piece's instance centred as the game does it at the car's load (spec_contact 18), then its own
   vertices about its origin (its first mesh's, the contact points' choice on its largest one, their box and farthest
   one). A wing or a DEBRIS (type 4 or 5): c = 0.3 x the mean of the vertices of the first mesh of the instance's list +
   0.7 x the centre of the box of the meshes of the list's best mark. A tyre: c = that box's centre, x moved by the
   cockpit info's WheelOffsets of the wheel (its object's origin: the cylinder of its contact points is about it; the
   damage measures a wheel from its hub, not from here). The instance's origin moves by c, unturned, and its meshes' own
   vertices by -c: the car is drawn as before when its GMT has no turn (every installed piece); the damage measures the
   piece from its new origin (a position of (0, 0, 0) in the damage file is its instance's) and the object it becomes is
   built about it. */
void piece_finish(void) {
    int b, k, i;
    for (b = 0; b < PHYS_GONE_N; b++) {
        SpinPiece *pc = &g_m->piece[b];
        PieceAcc *a = &g_pacc[b];
        SpinInstance *in;
        float box[3] = {0, 0, 0}, c[3] = {0, 0, 0}, d;
        int m, best = -1;
        if (pc->inst < 0 || a->nv <= 0) {
            free(a->v);
            memset(a, 0, sizeof(*a));
            continue;
        }
        in = &g_inst[pc->inst];
        for (m = 4; m >= 0 && best < 0; m--) {
            if (a->mark_n[m]) best = m;
        }
        if (best >= 0) {
            for (k = 0; k < 3; k++) box[k] = (a->lo[best][k] + a->hi[best][k]) * 0.5f;
        }
        if (b >= 4) {
            const double w = 0.69999999f;
            double mean[3] = {0, 0, 0};
            if (a->sum_n > 0) {
                for (k = 0; k < 3; k++) mean[k] = (double)a->sum[k] * (1.0 / (double)a->sum_n);
            }
            for (k = 0; k < 3; k++) c[k] = (float)(mean[k] * (1.0 - w) + (double)box[k] * w);
        } else {
            memcpy(c, box, sizeof(c));
            c[0] = (float)((double)box[0] + (double)g_m->wheel_offsets[b]);
        }
        memcpy(pc->pivot0, in->pivot, sizeof(pc->pivot0));
        memcpy(pc->centre, c, sizeof(pc->centre));
        for (k = 0; k < 3; k++) in->pivot[k] = in->pivot[k] + c[k];
        pc->turned = 0;
        for (k = 0; k < 9; k++) {
            if (in->basis[k] != ((k % 4) == 0 ? 1.0f : 0.0f)) pc->turned = 1;
        }
        for (i = 0; i < a->nv; i++) {
            float *o = a->v + (size_t)i * 3;
            d = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
            if (d > pc->grid_r0) pc->grid_r0 = d;
            for (k = 0; k < 3; k++) o[k] = o[k] - c[k];
            for (k = 0; k < 3; k++) {
                if (i == 0 || o[k] < pc->lo[k]) pc->lo[k] = o[k];
                if (i == 0 || o[k] > pc->hi[k]) pc->hi[k] = o[k];
            }
            d = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
            if (d > pc->grid_r) pc->grid_r = d;
        }
        pc->big_n = a->big_n;
        piece_sample(pc, a->v + (size_t)a->big0 * 3, a->big_n);
        pc->first = malloc((size_t)a->first_n * 3 * sizeof(float));
        if (pc->first) {
            memcpy(pc->first, a->v, (size_t)a->first_n * 3 * sizeof(float));
            pc->nfirst = a->first_n;
        }
        free(a->v);
        memset(a, 0, sizeof(*a));
    }
}

/* A race model's wheels' centres (wheel_centre, spec_placement 3.1): each tyre instance's origin after the centring
   piece_finish made, the game's W_i, read by the physics and the drawing alike; an instance never posed (no mesh drawn)
   keeps its measure. The log gives each one's move from the tyre's measure where its own file's pivot puts it
   (wheel_geom): its length, then x y z. */
void wheel_centres(void) {
    float d[4] = {0, 0, 0, 0}, e3[4][3] = {{0}};
    int c, k, moved = 0;
    for (c = 0; c < 4; c++) {
        const SpinPiece *pc = &g_m->piece[c];
        if (!g_wheel_found[c] || pc->inst < 0 || pc->inst >= g_inst_count || !g_inst[pc->inst].posed) continue;
        for (k = 0; k < 3; k++) {
            float e = g_inst[pc->inst].pivot[k] - g_wheel_geom[c][k];
            g_m->wheel_centre[c][k] = g_inst[pc->inst].pivot[k];
            e3[c][k] = e;
            d[c] += e * e;
        }
        d[c] = sqrtf(d[c]);
        if (d[c] > 0.00005f) moved = 1;
    }
    if (moved) {
        static const char *const k_name[4] = {"LF", "RF", "LR", "RR"};
        char line[400];
        size_t n = (size_t)snprintf(line, sizeof(line), "spin: the wheels' centres, their tyre instances' origins (spec_placement 3.1), from the tyres' measure:");
        for (c = 0; c < 4 && n < sizeof(line); c++) {
            n += (size_t)snprintf(line + n, sizeof(line) - n, " %s %.4f (%+.4f %+.4f %+.4f)", k_name[c], d[c], e3[c][0], e3[c][1], e3[c][2]);
        }
        if (n < sizeof(line)) snprintf(line + n, sizeof(line) - n, " m");
        glview_log(line);
    }
}

/* ~Part Torn Off By The Air (port.h): each piece's halves as objects of their own (physics_damage.c chunk_go): the
   vertices of its first mesh on each side of its box's middle along its length (x or z, the longer: physics_damage.c's
   halves), about the half's middle (its object's origin), in the piece's own axes. */
void piece_halves(void) {
    int b, h, i, k;
    for (b = 4; b < PHYS_GONE_N; b++) {
        SpinPiece *pc = &g_m->piece[b];
        const SpinInstance *in;
        int ax;
        if (pc->inst < 0 || !pc->first || pc->nfirst <= 0) continue;
        in = &g_inst[pc->inst];
        ax = pc->hi[0] - pc->lo[0] >= pc->hi[2] - pc->lo[2] ? 0 : 2;
        for (h = 0; h < 2; h++) {
            float mid = 0.5f * (pc->lo[ax] + pc->hi[ax]), d[3], off[3];
            int n = 0;
            free(pc->hfirst[h]);
            pc->hfirst[h] = malloc((size_t)pc->nfirst * 3 * sizeof(float));
            pc->hn[h] = 0;
            pc->hr[h] = 0;
            if (!pc->hfirst[h]) continue;
            /* The half's middle from the piece's origin (car axes), in the piece's own axes. */
            for (k = 0; k < 3; k++) d[k] = 0.5f * (pc->lo[k] + pc->hi[k]);
            d[ax] += (h == 0 ? -0.25f : 0.25f) * (pc->hi[ax] - pc->lo[ax]);
            for (k = 0; k < 3; k++) off[k] = in->basis[3 * k] * d[0] + in->basis[3 * k + 1] * d[1] + in->basis[3 * k + 2] * d[2];
            for (i = 0; i < pc->nfirst; i++) {
                const float *o = pc->first + (size_t)i * 3;
                float car = 0, *to = pc->hfirst[h] + (size_t)n * 3, r;
                int j;
                /* Its place along the piece in the car's axes (the piece's origin plus its own axes turned). */
                for (j = 0; j < 3; j++) car += in->basis[3 * j + ax] * o[j];
                if ((h == 0) != (car < mid)) continue;
                for (k = 0; k < 3; k++) to[k] = o[k] - off[k];
                r = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
                for (k = 0; k < 3; k++) {
                    if (n == 0 || to[k] < pc->hlo[h][k]) pc->hlo[h][k] = to[k];
                    if (n == 0 || to[k] > pc->hhi[h][k]) pc->hhi[h][k] = to[k];
                }
                if (r > pc->hr[h]) pc->hr[h] = r;
                n++;
            }
            pc->hn[h] = n;
        }
    }
}

/* ---- The pieces' supports (port.h ~Part Needs A Support; PORTING "Nothing hangs on nothing: pieces and panels without
   a support (port choice)") ---- The game's pieces have no support: each wing and DEBRIS is mounted on its car whatever
   went before it (spec_contact 17.4, 18.1: a piece goes alone or with its child instances, of which no installed car
   has any). A piece that rests on another (a flap on its wing, a wing on its pylons, a fin on a cover) stays where it
   was when that one goes, held by nothing. The port reads what rests on what from the model's own meshes at its load:
   two instances touch where a vertex of one lies within 5 mm of a face of the other (the game's own tolerance for one
   point, the faces a normal is made from) or an edge of one crosses a face of the other, at each one's closest level of
   detail; an instance that touches nothing rests on the nearest one. A piece's two halves (physics_damage.c's, across
   its longest side) touch on their own sides of its middle. Held is what reaches the body (the root instance, SLOT)
   through touching instances (instances that never come off join the pieces they touch). The simulation drops a piece
   that no longer reaches the body (physics_damage.c support_check: its PhysPartModel.support); the drawing carries an
   instance that never comes off and rests only on pieces gone with the first of them (inst_carrier). */
#define SUP_CELL 0.1f
#define SUP_MAX_CELLS 4096
typedef struct SupRec {
    int64_t key;
    int tri;
} SupRec;

static int sup_rec_cmp(const void *a, const void *b) {
    const SupRec *x = a, *y = b;
    if (x->key != y->key) return x->key < y->key ? -1 : 1;
    return x->tri - y->tri;
}

static int64_t sup_key(int x, int y, int z) {
    return ((int64_t)(x & 0x1FFFFF) << 42) | ((int64_t)(y & 0x1FFFFF) << 21) | (int64_t)(z & 0x1FFFFF);
}

/* The squared distance of p to the triangle a, b, c (its closest point). */
static float sup_point_tri(const float *p, const float *a, const float *b, const float *c) {
    float ab[3], ac[3], ap[3], bp[3], cp[3], d1, d2, d3, d4, d5, d6, va, vb, vc, v, w, q[3], den;
    int k;
    for (k = 0; k < 3; k++) {
        ab[k] = b[k] - a[k];
        ac[k] = c[k] - a[k];
        ap[k] = p[k] - a[k];
        bp[k] = p[k] - b[k];
        cp[k] = p[k] - c[k];
    }
    d1 = v3_dot(ab, ap);
    d2 = v3_dot(ac, ap);
    d3 = v3_dot(ab, bp);
    d4 = v3_dot(ac, bp);
    d5 = v3_dot(ab, cp);
    d6 = v3_dot(ac, cp);
    if (d1 <= 0 && d2 <= 0) return v3_dot(ap, ap);
    if (d3 >= 0 && d4 <= d3) return v3_dot(bp, bp);
    if (d6 >= 0 && d5 <= d6) return v3_dot(cp, cp);
    vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        v = d1 / (d1 - d3);
        for (k = 0; k < 3; k++) q[k] = p[k] - (a[k] + v * ab[k]);
        return v3_dot(q, q);
    }
    vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        w = d2 / (d2 - d6);
        for (k = 0; k < 3; k++) q[k] = p[k] - (a[k] + w * ac[k]);
        return v3_dot(q, q);
    }
    va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        for (k = 0; k < 3; k++) q[k] = p[k] - (b[k] + w * (c[k] - b[k]));
        return v3_dot(q, q);
    }
    den = va + vb + vc;
    if (!(fabsf(den) > 1.0e-20f)) return v3_dot(ap, ap);
    v = vb / den;
    w = vc / den;
    for (k = 0; k < 3; k++) q[k] = p[k] - (a[k] + ab[k] * v + ac[k] * w);
    return v3_dot(q, q);
}

/* Whether the segment p0 p1 crosses the triangle a, b, c (its point in hit). */
static int sup_seg_tri(const float *p0, const float *p1, const float *a, const float *b, const float *c, float hit[3]) {
    float e1[3], e2[3], d[3], h[3], s[3], q[3], det, u, v, t;
    int k;
    for (k = 0; k < 3; k++) {
        e1[k] = b[k] - a[k];
        e2[k] = c[k] - a[k];
        d[k] = p1[k] - p0[k];
        s[k] = p0[k] - a[k];
    }
    h[0] = d[1] * e2[2] - d[2] * e2[1];
    h[1] = d[2] * e2[0] - d[0] * e2[2];
    h[2] = d[0] * e2[1] - d[1] * e2[0];
    det = v3_dot(e1, h);
    if (fabsf(det) < 1.0e-12f) return 0;
    u = v3_dot(s, h) / det;
    if (u < 0 || u > 1) return 0;
    q[0] = s[1] * e1[2] - s[2] * e1[1];
    q[1] = s[2] * e1[0] - s[0] * e1[2];
    q[2] = s[0] * e1[1] - s[1] * e1[0];
    v = v3_dot(d, q) / det;
    if (v < 0 || u + v > 1) return 0;
    t = v3_dot(e2, q) / det;
    if (t < 0 || t > 1) return 0;
    for (k = 0; k < 3; k++) hit[k] = p0[k] + t * d[k];
    return 1;
}

/* Whether the triangles x and y touch (a corner of one within the gap of the other, an edge of one through the other):
   the point where, in at. */
int sup_tris_touch(const float *const x[3], const float *const y[3], float at[3]) {
    int s, k;
    for (s = 0; s < 2; s++) {
        const float *const *p = s ? y : x, *const *q = s ? x : y;
        for (k = 0; k < 3; k++) {
            if (sup_point_tri(p[k], q[0], q[1], q[2]) <= SUP_GAP * SUP_GAP) {
                memcpy(at, p[k], 3 * sizeof(float));
                return 1;
            }
        }
        for (k = 0; k < 3; k++) {
            if (sup_seg_tri(p[k], p[(k + 1) % 3], q[0], q[1], q[2], at)) return 1;
        }
    }
    return 0;
}
/* The instances that take part: what is drawn outside the car, but the wheels, their spindles and what turns with them,
   the steering wheel, the driver, the exhaust's flame. */
static int sup_inst_ok(int i) {
    const SpinInstance *in = &g_inst[i];
    int w = inst_gone(i);
    if (w >= 0 && w < 4) return 0;
    if (in->aux_corner || in->steering || in->arms || in->driver || in->backfire || !(in->show & SHOW_OUTSIDE)) return 0;
    return 1;
}

/* Which half of piece b a point (car space) lies in: 0 low, 1 high (physics_damage.c's halves: its box's middle along
   x or z, the longer). */
static int sup_half(int b, const float p[3]) {
    const SpinPiece *pc = &g_m->piece[b];
    const SpinInstance *in;
    int ax;
    if (b < 4 || b >= PHYS_GONE_N || pc->inst < 0) return 0;
    in = &g_inst[pc->inst];
    ax = pc->hi[0] - pc->lo[0] >= pc->hi[2] - pc->lo[2] ? 0 : 2;
    return p[ax] < in->pivot[ax] + 0.5f * (pc->lo[ax] + pc->hi[ax]) ? 0 : 1;
}

/* Each vertex's distance to the hinges between its panels again (its soft_word), the hinges' axes moved. */
static void soft_words(int g) {
    const SoftLayout *L = &g_m->sg[g].L;
    int p, v;
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        if (part->soft != g + 1 || !part->sw) continue;
        for (v = 0; v < part->vcount; v++) {
            uint32_t w = part->sw[v];
            unsigned need = w >> 8 & 0x3FFu;
            part->sw[v] = soft_word((int)(w & 15u), (int)(w >> 4 & 15u), need, soft_side_distance(L, need, part->verts + (size_t)v * 8));
        }
    }
}

/* What a soft group's groups of triangles rest on (SoftGroup.clu_sup, pan_sup; the drawing's anchors, soft_settle):
   each triangle of its instance's closest level (its group: SpinPart.scl) against the triangles of the other instances
   in its cells, as support_prepare's test; what it touches gives the body (an instance that never comes off and is the
   body's), a piece's half (where it touches), or what an instance that never comes off and is not the body's rests on.
   The groups that touch nothing and that no group touching something reaches through the joins rest on themselves
   (clu_self: as the model has them, they never come off for this). Then each hinge runs on the join whose groups rest
   on something (a wing folds about the element its pylons carry: soft_group_axes). body_unit: the body's unit of
   unit_comp (the instances that never come off and touch). */
static void support_panels(int nn, const int *node_of, const int *node_inst, const int *unit_comp, int body_unit, const SupRec *rec, size_t nrec,
                           const int *tri_part, const int *tri_at, int nt) {
    unsigned char *got;
    int g, t, k;
    if (g_m->sg_n <= 0 || nn <= 0) return;
    got = malloc((size_t)SOFT_CLUSTERS * (size_t)nn);
    if (!got) return;
    for (g = 0; g < g_m->sg_n; g++) {
        SoftGroup *gr = &g_m->sg[g];
        int na = gr->inst >= 0 && gr->inst < g_inst_count ? node_of[gr->inst] : -1, any = 0;
        unsigned reach, grow;
        memset(gr->clu_sup, 0, sizeof(gr->clu_sup));
        memset(gr->pan_sup, 0, sizeof(gr->pan_sup));
        gr->pan_ok = 0;
        if (na < 0 || gr->nclu <= 0) continue;
        memset(got, 0, (size_t)SOFT_CLUSTERS * (size_t)nn);
        for (t = 0; t < nt; t++) {
            const SpinPart *pa = &g_parts[tri_part[t]];
            const float *x[3];
            float lo[3], hi[3];
            int c0[3], c1[3], cx, cy, cz, cl, j;
            if (pa->instance != gr->inst || !pa->scl) continue;
            cl = pa->scl[pa->indices[tri_at[t]]];
            if (cl >= gr->nclu) continue;
            for (k = 0; k < 3; k++) {
                lo[k] = 1e30f;
                hi[k] = -1e30f;
            }
            for (j = 0; j < 3; j++) {
                x[j] = pa->verts + (size_t)pa->indices[tri_at[t] + j] * 8;
                for (k = 0; k < 3; k++) {
                    if (x[j][k] < lo[k]) lo[k] = x[j][k];
                    if (x[j][k] > hi[k]) hi[k] = x[j][k];
                }
            }
            for (k = 0; k < 3; k++) {
                c0[k] = (int)floorf((lo[k] - SUP_GAP) / SUP_CELL);
                c1[k] = (int)floorf((hi[k] + SUP_GAP) / SUP_CELL);
            }
            for (cx = c0[0]; cx <= c1[0]; cx++) {
                for (cy = c0[1]; cy <= c1[1]; cy++) {
                    for (cz = c0[2]; cz <= c1[2]; cz++) {
                        int64_t key = sup_key(cx, cy, cz);
                        size_t l = 0, h = nrec, r;
                        while (l < h) {
                            size_t m = (l + h) / 2;
                            if (rec[m].key < key) l = m + 1;
                            else h = m;
                        }
                        for (r = l; r < nrec && rec[r].key == key; r++) {
                            const SpinPart *pb = &g_parts[tri_part[rec[r].tri]];
                            int nb = node_of[pb->instance], ib = g_inst[pb->instance].piece;
                            unsigned char *gt = &got[cl * nn + nb];
                            const float *y[3];
                            float at[3];
                            unsigned bits;
                            if (nb == na || *gt == 3 || (*gt && ib < 4)) continue;
                            for (j = 0; j < 3; j++) y[j] = pb->verts + (size_t)pb->indices[tri_at[rec[r].tri] + j] * 8;
                            if (!sup_tris_touch(x, y, at)) continue;
                            if (ib >= 4) {
                                int hb = sup_half(ib, at);
                                if (*gt >> hb & 1u) continue;
                                *gt |= (unsigned char)(1u << hb);
                                bits = PHYS_SUP_BIT(ib - 4, hb);
                            } else {
                                *gt = 3;
                                bits = unit_comp[nb] == body_unit ? PHYS_SUP_BODY : g_m->inst_sup[pb->instance];
                            }
                            gr->clu_sup[cl] |= bits;
                            if (bits) any = 1;
                        }
                    }
                }
            }
        }
        if (!any) continue;
        for (k = 0; k < gr->nclu; k++) gr->pan_sup[gr->clu_pan[k]] |= gr->clu_sup[k];
        /* The groups that touch nothing and that no touching group reaches rest on themselves. */
        reach = 0;
        for (k = 0; k < gr->nclu; k++)
            if (gr->clu_sup[k]) reach |= 1u << k;
        do {
            grow = reach;
            for (k = 0; k < gr->nlink; k++) {
                const SoftLink *lk = &gr->link[k];
                if (grow >> lk->a & 1u) grow |= 1u << lk->b;
                if (grow >> lk->b & 1u) grow |= 1u << lk->a;
            }
            if (grow == reach) break;
            reach = grow;
        } while (1);
        gr->clu_self = ~reach & (gr->nclu >= 32 ? 0xFFFFFFFFu : (1u << gr->nclu) - 1u);
        gr->pan_ok = 1;
        /* The hinges on the joins of what rests on something; the vertices' distances to them again. */
        soft_group_axes(gr, 1);
        soft_words(g);
    }
    free(got);
}

/* Port tool (test word "denttest", the census; PORTING "Nothing hangs on nothing: pieces and panels without a support
   (port choice)"): the groups of triangles of the instances that never come off (their closest level; a group: the
   triangles that share a corner's place, within 0.2 mm) that touch no group joined to the body's but touch a piece:
   what would hang on the pieces' halves once they are gone, below the instance's level that inst_carrier carries. */
typedef struct IslV {
    int64_t key;
    int v;
} IslV;

static int isl_v_cmp(const void *a, const void *b) {
    const IslV *x = a, *y = b;
    if (x->key != y->key) return x->key < y->key ? -1 : 1;
    return x->v - y->v;
}

/* The census's line in the log (island_census): the groups joined to the body's component only through pieces,
   and those touching nothing. */
static void island_report(int ni, const int *comp, const int *isl_inst, const int *isl_tris, const unsigned *isl_on,
                          int body) {
    char out[1600];
    size_t len;
    int k, n_on = 0, t_on = 0, n_none = 0, t_none = 0, n_all = 0;
    unsigned *comp_on = calloc((size_t)ni, sizeof(unsigned));
    if (!comp_on) return;
    for (k = 0; k < ni; k++)
        if (g_inst[isl_inst[k]].piece < 4) comp_on[comp[k]] |= isl_on[k];
    snprintf(out, sizeof(out), "spin: islands census: %s:", strrchr(g_m->graphics, '/') ? strrchr(g_m->graphics, '/') + 1 : g_m->graphics);
    for (k = 0; k < ni; k++) {
        if (g_inst[isl_inst[k]].piece >= 4) continue;
        n_all++;
        if (comp[k] == body) continue;
        if (comp_on[comp[k]]) {
            n_on++;
            t_on += isl_tris[k];
            len = strlen(out);
            if (len < sizeof(out) - 64)
                snprintf(out + len, sizeof(out) - len, " %s(%d tris, on %#x%s)", g_inst[isl_inst[k]].name, isl_tris[k], comp_on[comp[k]],
                         g_m->inst_sup && g_m->inst_sup[isl_inst[k]] ? ", carried" : "");
        } else {
            n_none++;
            t_none += isl_tris[k];
        }
    }
    len = strlen(out);
    snprintf(out + len, sizeof(out) - len, "; %d groups, %d on pieces only (%d triangles), %d touching nothing joined (%d triangles)", n_all, n_on, t_on,
             n_none, t_none);
    glview_log(out);
    free(comp_on);
}

static void island_census(int nn, const int *node_of, const int *node_inst, const SupRec *rec, size_t nrec, const int *tri_part, const int *tri_at,
                          int nt) {
    int *tri_isl = 0, *par = 0, *isl_inst = 0, *isl_tris = 0, *comp = 0, p, t, k, ni = 0, root = dv_find("SLOT"), body = -1, most = 0;
    unsigned *isl_on = 0;
    size_t a0, a1, a, b;
    if (!g_dent_census || nt <= 0) return;
    tri_isl = malloc((size_t)nt * sizeof(int));
    if (!tri_isl) return;
    for (t = 0; t < nt; t++) tri_isl[t] = -1;
    /* The groups of each part of the instances that never come off: the triangles sharing a corner's place. */
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        IslV *v = 0;
        int *rep = 0, *vpar = 0, *root_isl = 0, i;
        if (part->instance < 0 || node_of[part->instance] < 0 || g_inst[part->instance].piece >= 4) continue;
        for (t = 0; t < nt && tri_part[t] != p; t++) {}
        if (t >= nt) continue;
        v = malloc((size_t)part->vcount * sizeof(IslV));
        rep = malloc((size_t)part->vcount * sizeof(int));
        vpar = malloc((size_t)part->vcount * sizeof(int));
        root_isl = malloc((size_t)part->vcount * sizeof(int));
        if (!v || !rep || !vpar || !root_isl) {
            free(v);
            free(rep);
            free(vpar);
            free(root_isl);
            continue;
        }
        for (i = 0; i < part->vcount; i++) {
            const float *x = part->verts + (size_t)i * 8;
            int64_t q[3];
            for (k = 0; k < 3; k++) q[k] = (int64_t)floorf(x[k] / 0.0002f + 0.5f) & 0x1FFFFF;
            v[i].key = q[0] << 42 | q[1] << 21 | q[2];
            v[i].v = i;
            vpar[i] = i;
            root_isl[i] = -1;
        }
        qsort(v, (size_t)part->vcount, sizeof(IslV), isl_v_cmp);
        for (i = 0; i < part->vcount; i++) rep[v[i].v] = i > 0 && v[i].key == v[i - 1].key ? rep[v[i - 1].v] : v[i].v;
        for (t = 0; t < nt; t++) {
            int x0, x1, x2;
            if (tri_part[t] != p) continue;
            x0 = union_find_root(vpar, rep[part->indices[tri_at[t]]]);
            x1 = union_find_root(vpar, rep[part->indices[tri_at[t] + 1]]);
            x2 = union_find_root(vpar, rep[part->indices[tri_at[t] + 2]]);
            if (x0 != x1) vpar[x0] = x1;
            x1 = union_find_root(vpar, x1);
            if (x2 != x1) vpar[x2] = x1;
        }
        for (t = 0; t < nt; t++) {
            int r;
            if (tri_part[t] != p) continue;
            r = union_find_root(vpar, rep[part->indices[tri_at[t]]]);
            if (root_isl[r] < 0) root_isl[r] = ni++;
            tri_isl[t] = root_isl[r];
        }
        free(v);
        free(rep);
        free(vpar);
        free(root_isl);
    }
    /* The pieces: one group each (per instance). */
    {
        int *piece_isl = malloc((size_t)nn * sizeof(int));
        if (!piece_isl) goto out;
        for (k = 0; k < nn; k++) piece_isl[k] = g_inst[node_inst[k]].piece >= 4 ? ni++ : -1;
        for (t = 0; t < nt; t++) {
            if (tri_isl[t] < 0) tri_isl[t] = piece_isl[node_of[g_parts[tri_part[t]].instance]];
        }
        free(piece_isl);
    }
    par = malloc((size_t)ni * sizeof(int));
    isl_inst = malloc((size_t)ni * sizeof(int));
    isl_tris = calloc((size_t)ni, sizeof(int));
    isl_on = calloc((size_t)ni, sizeof(unsigned));
    comp = malloc((size_t)ni * sizeof(int));
    if (!par || !isl_inst || !isl_tris || !isl_on || !comp) goto out;
    for (k = 0; k < ni; k++) par[k] = k;
    for (t = 0; t < nt; t++) {
        if (tri_isl[t] < 0) continue;
        isl_inst[tri_isl[t]] = g_parts[tri_part[t]].instance;
        isl_tris[tri_isl[t]]++;
    }
    /* Each pair of triangles of two groups in a cell: groups of the instances that never come off join where they
       touch; a group touching a piece notes it. */
    for (a0 = 0; a0 < nrec; a0 = a1) {
        for (a1 = a0 + 1; a1 < nrec && rec[a1].key == rec[a0].key; a1++) {}
        for (a = a0; a < a1; a++) {
            int ta = rec[a].tri, ia = tri_isl[ta], pa = g_inst[g_parts[tri_part[ta]].instance].piece;
            const float *x[3];
            if (ia < 0) continue;
            for (k = 0; k < 3; k++) x[k] = g_parts[tri_part[ta]].verts + (size_t)g_parts[tri_part[ta]].indices[tri_at[ta] + k] * 8;
            for (b = a + 1; b < a1; b++) {
                int tb = rec[b].tri, ib = tri_isl[tb], pb = g_inst[g_parts[tri_part[tb]].instance].piece;
                const float *y[3];
                float at[3];
                if (ib < 0 || ib == ia || (pa >= 4 && pb >= 4)) continue;
                if (pa < 4 && pb < 4 && union_find_root(par, ia) == union_find_root(par, ib)) continue;
                if (pa >= 4 && (isl_on[ib] >> (pa - 4) & 1u)) continue;
                if (pb >= 4 && (isl_on[ia] >> (pb - 4) & 1u)) continue;
                for (k = 0; k < 3; k++) y[k] = g_parts[tri_part[tb]].verts + (size_t)g_parts[tri_part[tb]].indices[tri_at[tb] + k] * 8;
                if (!sup_tris_touch(x, y, at)) continue;
                if (pa >= 4) isl_on[ib] |= 1u << (pa - 4);
                else if (pb >= 4) isl_on[ia] |= 1u << (pb - 4);
                else par[union_find_root(par, ia)] = union_find_root(par, ib);
            }
        }
    }
    /* The body's: the component of the root's largest group. */
    for (k = 0; k < ni; k++) {
        comp[k] = union_find_root(par, k);
        if (isl_inst[k] == root && isl_tris[k] > most) {
            most = isl_tris[k];
            body = comp[k];
        }
    }
    island_report(ni, comp, isl_inst, isl_tris, isl_on, body);
out:
    free(tri_isl);
    free(par);
    free(isl_inst);
    free(isl_tris);
    free(isl_on);
    free(comp);
}

/* Port tool (test word "denttest", the census): a line per model on what rests on what. */
static void support_census(int nn, const int *node_inst, const unsigned char *touch, const int *linked);

/* support_prepare's work: the instances kept as the graph's nodes, their triangles and the cells of 10 cm they
   cover, what touches what, the units joined. */
typedef struct SupWork {
    int *node_of, *node_inst; /* an instance's node, -1; a node's instance */
    int *tri_part, *tri_at;   /* a triangle's part and its first index */
    int *unit_comp, *linked;
    unsigned char *touch;     /* nn x nn: the halves of two nodes that touch */
    float *lod;               /* each instance's closest level of detail */
    SupRec *rec;              /* the cells the triangles cover */
    size_t nrec, cap;
    int nn, nt, root, nu;
} SupWork;

/* The triangles of the levels kept, and the cells of 10 cm their boxes (5 mm more) cover; 0 without memory. */
static int sup_cells(SupWork *w) {
    int p, t, k;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->instance < 0 || w->node_of[part->instance] < 0 || part->scene || part->corner || !part->verts || !part->indices ||
            part->lod_in != w->lod[part->instance])
            continue;
        for (t = 0; t + 2 < part->icount; t += 3) {
            float lo[3], hi[3];
            int c0[3], c1[3], x, y, z, j;
            for (k = 0; k < 3; k++) {
                lo[k] = 1e30f;
                hi[k] = -1e30f;
            }
            for (j = 0; j < 3; j++) {
                const float *v = part->verts + (size_t)part->indices[t + j] * 8;
                for (k = 0; k < 3; k++) {
                    if (v[k] < lo[k]) lo[k] = v[k];
                    if (v[k] > hi[k]) hi[k] = v[k];
                }
            }
            for (k = 0; k < 3; k++) {
                c0[k] = (int)floorf((lo[k] - SUP_GAP) / SUP_CELL);
                c1[k] = (int)floorf((hi[k] + SUP_GAP) / SUP_CELL);
            }
            if ((int64_t)(c1[0] - c0[0] + 1) * (c1[1] - c0[1] + 1) * (c1[2] - c0[2] + 1) > SUP_MAX_CELLS) continue;
            w->tri_part[w->nt] = p;
            w->tri_at[w->nt] = t;
            for (x = c0[0]; x <= c1[0]; x++) {
                for (y = c0[1]; y <= c1[1]; y++) {
                    for (z = c0[2]; z <= c1[2]; z++) {
                        if (w->nrec >= w->cap) {
                            size_t nc = w->cap ? 2 * w->cap : 4096;
                            SupRec *grown = realloc(w->rec, nc * sizeof(SupRec));
                            if (!grown) return 0;
                            w->rec = grown;
                            w->cap = nc;
                        }
                        w->rec[w->nrec].key = sup_key(x, y, z);
                        w->rec[w->nrec].tri = w->nt;
                        w->nrec++;
                    }
                }
            }
            w->nt++;
        }
    }
    return 1;
}

/* Each pair of triangles of two instances in a cell (sorted by instance: a cell of one instance's only is passed),
   once (in the cell of the lowest corner of their boxes' common part): whether they touch, on which halves of the
   pieces. */
static void sup_touches(SupWork *w) {
    int k;
    size_t a0, a1, a, b, room = 0;
    SupRec *run = 0;
    for (a0 = 0; a0 < w->nrec; a0 = a1) {
        int mixed = 0, cell[3];
        for (a1 = a0 + 1; a1 < w->nrec && w->rec[a1].key == w->rec[a0].key; a1++) {
            if (w->node_of[g_parts[w->tri_part[w->rec[a1].tri]].instance] != w->node_of[g_parts[w->tri_part[w->rec[a0].tri]].instance]) mixed = 1;
        }
        if (!mixed) continue;
        if (a1 - a0 > room) {
            SupRec *grown = realloc(run, (a1 - a0) * sizeof(SupRec));
            if (!grown) break;
            run = grown;
            room = a1 - a0;
        }
        /* The run by instance (its key the instance's node). */
        for (a = a0; a < a1; a++) {
            run[a - a0].key = w->node_of[g_parts[w->tri_part[w->rec[a].tri]].instance];
            run[a - a0].tri = w->rec[a].tri;
        }
        qsort(run, a1 - a0, sizeof(SupRec), sup_rec_cmp);
        cell[0] = (int)(w->rec[a0].key >> 42 & 0x1FFFFF);
        cell[1] = (int)(w->rec[a0].key >> 21 & 0x1FFFFF);
        cell[2] = (int)(w->rec[a0].key & 0x1FFFFF);
        for (a = 0; a < a1 - a0; a++) {
            const SpinPart *pa = &g_parts[w->tri_part[run[a].tri]];
            int na = (int)run[a].key;
            const float *x[3];
            for (k = 0; k < 3; k++) x[k] = pa->verts + (size_t)pa->indices[w->tri_at[run[a].tri] + k] * 8;
            for (b = a + 1; b < a1 - a0 && run[b].key == run[a].key; b++) {}
            for (; b < a1 - a0; b++) {
                const SpinPart *pb = &g_parts[w->tri_part[run[b].tri]];
                int nb = (int)run[b].key, ia, ib, j, lo0[3];
                const float *y[3];
                float at[3], lo[3];
                unsigned char bit, tb = w->touch[na * w->nn + nb];
                ia = g_inst[w->node_inst[na]].piece;
                ib = g_inst[w->node_inst[nb]].piece;
                /* Done already: a plain pair touches once; a pair with a piece on each of its halves. */
                if (tb == 15 || (tb && ia < 4 && ib < 4) || (ia < 4 && ib >= 4 && (tb & 3u) == 3u) || (ib < 4 && ia >= 4 && (tb & 5u) == 5u))
                    continue;
                for (k = 0; k < 3; k++) y[k] = pb->verts + (size_t)pb->indices[w->tri_at[run[b].tri] + k] * 8;
                for (k = 0; k < 3; k++) {
                    float l0 = 1e30f, l1 = 1e30f;
                    for (j = 0; j < 3; j++) {
                        if (x[j][k] < l0) l0 = x[j][k];
                        if (y[j][k] < l1) l1 = y[j][k];
                    }
                    lo[k] = (l0 > l1 ? l0 : l1) - SUP_GAP;
                    lo0[k] = (int)floorf(lo[k] / SUP_CELL);
                }
                if ((lo0[0] & 0x1FFFFF) != cell[0] || (lo0[1] & 0x1FFFFF) != cell[1] || (lo0[2] & 0x1FFFFF) != cell[2]) continue;
                if (!sup_tris_touch(x, y, at)) continue;
                bit = (unsigned char)(1u << (2 * (ia >= 4 ? sup_half(ia, at) : 0) + (ib >= 4 ? sup_half(ib, at) : 0)));
                w->touch[na * w->nn + nb] |= bit;
                w->touch[nb * w->nn + na] |= (unsigned char)(1u << (2 * (ib >= 4 ? sup_half(ib, at) : 0) + (ia >= 4 ? sup_half(ia, at) : 0)));
            }
        }
    }
    free(run);
}

/* One unit not with the body linked to the nearest instance; 0 when every unit is with the body. */
static int sup_link_one(SupWork *w) {
    int p, k;
    int a, b, hit, best_a = -1, best_b = -1;
    float best = 1e30f, bp[3] = {0, 0, 0};
    for (a = 0; a < w->nu; a++) w->unit_comp[a] = a;
    do {
        hit = 0;
        for (a = 0; a < w->nn; a++) {
            for (b = 0; b < w->nn; b++) {
                unsigned char tb = w->touch[a * w->nn + b];
                int ha, hb;
                for (ha = 0; ha < 2; ha++) {
                    for (hb = 0; hb < 2; hb++) {
                        int ua = 2 * a + ha, ub = 2 * b + hb, m;
                        if (!(tb >> (2 * ha + hb) & 1u)) continue;
                        m = w->unit_comp[ua] < w->unit_comp[ub] ? w->unit_comp[ua] : w->unit_comp[ub];
                        if (w->unit_comp[ua] != m || w->unit_comp[ub] != m) {
                            w->unit_comp[ua] = w->unit_comp[ub] = m;
                            hit = 1;
                        }
                    }
                }
            }
            /* A piece's crease; an instance's two units are one. */
            if (w->unit_comp[2 * a] != w->unit_comp[2 * a + 1]) {
                int m = w->unit_comp[2 * a] < w->unit_comp[2 * a + 1] ? w->unit_comp[2 * a] : w->unit_comp[2 * a + 1];
                w->unit_comp[2 * a] = w->unit_comp[2 * a + 1] = m;
                hit = 1;
            }
        }
    } while (hit);
    /* The first instance not with the body: the nearest of the others to it, by their vertices (at their closest
       levels; its own at most 256, the others' in the cells within 0.3 m of its box, else 1 m). */
    for (a = 0; a < w->nn && w->unit_comp[2 * a] == w->unit_comp[2 * w->node_of[w->root]]; a++) {}
    if (a >= w->nn) return 0;
    {
        float ilo[3] = {1e30f, 1e30f, 1e30f}, ihi[3] = {-1e30f, -1e30f, -1e30f}, reach;
        int nv = 0, stride, pass;
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *pa = &g_parts[p];
            int v;
            if (pa->instance != w->node_inst[a] || pa->scene || pa->corner || !pa->verts || pa->lod_in != w->lod[pa->instance]) continue;
            for (v = 0; v < pa->vcount; v++) {
                for (k = 0; k < 3; k++) {
                    if (pa->verts[(size_t)v * 8 + k] < ilo[k]) ilo[k] = pa->verts[(size_t)v * 8 + k];
                    if (pa->verts[(size_t)v * 8 + k] > ihi[k]) ihi[k] = pa->verts[(size_t)v * 8 + k];
                }
            }
            nv += pa->vcount;
        }
        stride = nv > 256 ? nv / 256 : 1;
        for (pass = 0; pass < 2 && best_b < 0 && nv > 0; pass++) {
            int c0[3], c1[3], x, y, z;
            reach = pass ? 1.0f : 0.3f;
            for (k = 0; k < 3; k++) {
                c0[k] = (int)floorf((ilo[k] - reach) / SUP_CELL);
                c1[k] = (int)floorf((ihi[k] + reach) / SUP_CELL);
            }
            for (x = c0[0]; x <= c1[0]; x++) {
                for (y = c0[1]; y <= c1[1]; y++) {
                    for (z = c0[2]; z <= c1[2]; z++) {
                        int64_t key = sup_key(x, y, z);
                        size_t lo = 0, hi = w->nrec, r;
                        while (lo < hi) {
                            size_t mid = (lo + hi) / 2;
                            if (w->rec[mid].key < key) lo = mid + 1;
                            else hi = mid;
                        }
                        for (r = lo; r < w->nrec && w->rec[r].key == key; r++) {
                            const SpinPart *pb = &g_parts[w->tri_part[w->rec[r].tri]];
                            int nb = w->node_of[pb->instance], j, v = 0;
                            if (w->unit_comp[2 * nb] == w->unit_comp[2 * a]) continue;
                            for (p = 0; p < g_part_count; p++) {
                                const SpinPart *pa = &g_parts[p];
                                int vv;
                                if (pa->instance != w->node_inst[a] || pa->scene || pa->corner || !pa->verts || pa->lod_in != w->lod[pa->instance])
                                    continue;
                                for (vv = 0; vv < pa->vcount; vv++, v++) {
                                    const float *q = pa->verts + (size_t)vv * 8;
                                    if (v % stride) continue;
                                    for (j = 0; j < 3; j++) {
                                        const float *s = pb->verts + (size_t)pb->indices[w->tri_at[w->rec[r].tri] + j] * 8;
                                        float d = (q[0] - s[0]) * (q[0] - s[0]) + (q[1] - s[1]) * (q[1] - s[1]) + (q[2] - s[2]) * (q[2] - s[2]);
                                        if (d < best) {
                                            best = d;
                                            best_a = a;
                                            best_b = nb;
                                            memcpy(bp, s, sizeof(bp));
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (best_a < 0 || best_b < 0) {
        best_a = a;
        best_b = w->node_of[w->root];
    }
    {
        int ia = g_inst[w->node_inst[best_a]].piece, ib = g_inst[w->node_inst[best_b]].piece;
        w->touch[best_a * w->nn + best_b] |= (unsigned char)(1u << (2 * (ia >= 4 ? sup_half(ia, bp) : 0) + (ib >= 4 ? sup_half(ib, bp) : 0)));
        w->touch[best_b * w->nn + best_a] |= (unsigned char)(1u << (2 * (ib >= 4 ? sup_half(ib, bp) : 0) + (ia >= 4 ? sup_half(ia, bp) : 0)));
        w->linked[best_a] = best_b + 1;
    }
    return 1;
}

/* The instances that never come off, joined where they touch (a piece apart): the one with the body is the body. */
static void sup_fixed_groups(SupWork *w) {
    int a, b, hit;
    for (a = 0; a < w->nn; a++) w->unit_comp[a] = a;
    do {
        hit = 0;
        for (a = 0; a < w->nn; a++) {
            if (g_inst[w->node_inst[a]].piece >= 4) continue;
            for (b = 0; b < w->nn; b++) {
                int m;
                if (g_inst[w->node_inst[b]].piece >= 4 || !w->touch[a * w->nn + b]) continue;
                m = w->unit_comp[a] < w->unit_comp[b] ? w->unit_comp[a] : w->unit_comp[b];
                if (w->unit_comp[a] != m || w->unit_comp[b] != m) {
                    w->unit_comp[a] = w->unit_comp[b] = m;
                    hit = 1;
                }
            }
        }
    } while (hit);
    /* Each piece's halves: the halves of the pieces it touches, the body when it touches the body's instances, every
       piece touching an instance it touches that is not the body's (a bracket between two pieces). An instance not
       the body's: the pieces' halves it rests on. */
    for (a = 0; a < w->nn; a++) {
        int ia = g_inst[w->node_inst[a]].piece;
        if (ia >= 4) continue;
        if (w->unit_comp[a] == w->unit_comp[w->node_of[w->root]]) continue;
        for (b = 0; b < w->nn; b++) {
            int c, ib;
            for (c = 0; c < w->nn; c++) {
                if (w->unit_comp[c] != w->unit_comp[a]) continue;
                ib = g_inst[w->node_inst[b]].piece;
                if (ib < 4 || !w->touch[c * w->nn + b]) continue;
                if (w->touch[c * w->nn + b] & 5u) g_m->inst_sup[w->node_inst[a]] |= PHYS_SUP_BIT(ib - 4, 0);
                if (w->touch[c * w->nn + b] & 10u) g_m->inst_sup[w->node_inst[a]] |= PHYS_SUP_BIT(ib - 4, 1);
            }
        }
    }
    for (a = 0; a < w->nn; a++) {
        int ia = g_inst[w->node_inst[a]].piece, ha;
        if (ia < 4) continue;
        for (b = 0; b < w->nn; b++) {
            int ib = g_inst[w->node_inst[b]].piece;
            for (ha = 0; ha < 2; ha++) {
                unsigned tb = w->touch[a * w->nn + b] >> (2 * ha) & 3u, *s = &g_m->sup[ia - 4][ha];
                if (!tb) continue;
                if (ib >= 4) {
                    if (tb & 1u) *s |= PHYS_SUP_BIT(ib - 4, 0);
                    if (tb & 2u) *s |= PHYS_SUP_BIT(ib - 4, 1);
                } else if (w->unit_comp[b] == w->unit_comp[w->node_of[w->root]]) {
                    *s |= PHYS_SUP_BODY;
                } else {
                    *s |= g_m->inst_sup[w->node_inst[b]] & ~(PHYS_SUP_BIT(ia - 4, 0) | PHYS_SUP_BIT(ia - 4, 1));
                }
            }
        }
    }
}

void support_prepare(void) {
    SupWork w = {0};
    int i, p;
    uint64_t t0 = prof_now();
    memset(g_m->sup, 0, sizeof(g_m->sup));
    free(g_m->inst_sup);
    g_m->inst_sup = 0;
    g_m->sup_ok = 0;
    if (!load_port_on(PORT_PART_SUPPORT) || g_inst_count <= 0) return;
    w.root = dv_find("SLOT");
    w.node_of = malloc((size_t)g_inst_count * sizeof(int));
    w.node_inst = malloc((size_t)g_inst_count * sizeof(int));
    w.lod = malloc((size_t)g_inst_count * sizeof(float));
    g_m->inst_sup = calloc((size_t)g_inst_count, sizeof(unsigned));
    if (w.root < 0 || !w.node_of || !w.node_inst || !w.lod || !g_m->inst_sup) goto out;
    /* Each instance's closest level of detail. */
    for (i = 0; i < g_inst_count; i++) {
        w.lod[i] = 1e30f;
        w.node_of[i] = -1;
    }
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->instance < 0 || part->scene || part->corner || !part->verts || !part->indices || part->icount < 3) continue;
        if (part->lod_in < w.lod[part->instance]) w.lod[part->instance] = part->lod_in;
    }
    for (i = 0; i < g_inst_count; i++) {
        if (w.lod[i] < 1e29f && (i == w.root || sup_inst_ok(i))) {
            w.node_of[i] = w.nn;
            w.node_inst[w.nn++] = i;
        }
    }
    if (w.node_of[w.root] < 0 || w.nn < 2) goto out;
    /* The triangles of those levels, and the cells of 10 cm their boxes (5 mm more) cover. */
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->instance < 0 || w.node_of[part->instance] < 0 || part->scene || part->corner || !part->verts || !part->indices ||
            part->lod_in != w.lod[part->instance])
            continue;
        w.nt += part->icount / 3;
    }
    w.tri_part = malloc((size_t)(w.nt > 0 ? w.nt : 1) * sizeof(int));
    w.tri_at = malloc((size_t)(w.nt > 0 ? w.nt : 1) * sizeof(int));
    w.touch = calloc((size_t)w.nn * (size_t)w.nn, 1);
    if (!w.tri_part || !w.tri_at || !w.touch) goto out;
    w.nt = 0;
    if (!sup_cells(&w)) goto out;
    qsort(w.rec, w.nrec, sizeof(SupRec), sup_rec_cmp);
    sup_touches(&w);
    /* What touches nothing that reaches the body rests on the nearest instance (its vertices' nearest to the others'):
       a piece set a little apart by its maker. Units: a piece's half or an instance; a piece's halves join at its
       crease. */
    w.nu = 2 * w.nn;
    w.unit_comp = malloc((size_t)w.nu * sizeof(int));
    w.linked = calloc((size_t)w.nn, sizeof(int));
    if (!w.unit_comp || !w.linked) goto out;
    while (sup_link_one(&w)) {}
    sup_fixed_groups(&w);
    /* The soft groups' panels: what each one's triangles touch (the drawing's anchors). */
    support_panels(w.nn, w.node_of, w.node_inst, w.unit_comp, w.unit_comp[w.node_of[w.root]], w.rec, w.nrec, w.tri_part,
                   w.tri_at, w.nt);
    g_m->sup_ok = 1;
    support_census(w.nn, w.node_inst, w.touch, w.linked);
    island_census(w.nn, w.node_of, w.node_inst, w.rec, w.nrec, w.tri_part, w.tri_at, w.nt);
    {
        char line[160];
        snprintf(line, sizeof(line), "supports: %d instances, %d triangles, %u cells taken, %.1f ms", w.nn, w.nt,
                 (unsigned)w.nrec, (double)(prof_now() - t0) / 1000.0);
        glview_log(line);
    }
out:
    free(w.node_of);
    free(w.node_inst);
    free(w.lod);
    free(w.tri_part);
    free(w.tri_at);
    free(w.touch);
    free(w.rec);
    free(w.unit_comp);
    free(w.linked);
}

static void support_census(int nn, const int *node_inst, const unsigned char *touch, const int *linked) {
    char out[3000];
    size_t len;
    int a, b, n = 0;
    if (!g_dent_census) return;
    {
        const char *name = strrchr(g_m->graphics, '/');
        const char *bs = strrchr(g_m->graphics, '\\');
        if (!name || (bs && bs > name)) name = bs;
        snprintf(out, sizeof(out), "spin: supports census: %s:", name ? name + 1 : g_m->graphics);
    }
    for (a = 0; a < nn; a++) {
        const SpinInstance *in = &g_inst[node_inst[a]];
        int h;
        if (in->piece < 4 && !g_m->inst_sup[node_inst[a]]) continue;
        len = strlen(out);
        snprintf(out + len, sizeof(out) - len, "%s %s%s [", n++ ? ";" : "", in->name, in->piece >= 4 ? "" : " (on pieces only)");
        for (b = 0; b < nn; b++) {
            if (!touch[a * nn + b]) continue;
            len = strlen(out);
            snprintf(out + len, sizeof(out) - len, " %s%s", g_inst[node_inst[b]].name, linked[a] == b + 1 ? "(nearest)" : "");
        }
        len = strlen(out);
        snprintf(out + len, sizeof(out) - len, " ]");
        if (in->piece >= 4) {
            for (h = 0; h < 2; h++) {
                len = strlen(out);
                snprintf(out + len, sizeof(out) - len, " h%d %#x", h + 1, g_m->sup[in->piece - 4][h]);
            }
        }
    }
    glview_log(out);
}

/* Port tool, in log.txt at each race model's load: its pieces that can come off (the instances it has) and what their
   objects' copies of the vertices take (the first meshes kept). */
void piece_log(void) {
    char out[640];
    size_t len, cap = sizeof(out);
    unsigned bytes = 0;
    int b, n = 0;
    snprintf(out, cap, "pieces that can come off:");
    for (b = 0; b < PHYS_GONE_N; b++) {
        const SpinPiece *pc = &g_m->piece[b];
        if (pc->inst < 0) continue;
        len = strlen(out);
        snprintf(out + len, cap - len, " %s (%d/%d)", g_inst[pc->inst].name, pc->nfirst, pc->big_n);
        bytes += (unsigned)pc->nfirst * 12u;
        n++;
    }
    len = strlen(out);
    snprintf(out + len, cap - len, "%s; first meshes kept %u KiB", n ? "" : " none", (bytes + 1023u) / 1024u);
    glview_log(out);
}
