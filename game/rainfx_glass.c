/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's windscreen: the glass's unwrap and its fixed maps (rainfx.h; ~Rain Windscreen; docs/PORTING.md "Rain on the
   cars (the port's own, after a clean-room spec)"). Not the game's: rFactor 1.255 has no water on its glass. */
#include "rainfx.h"

#include "common.h"
#include "gfx.h"
#include "glview.h"
#include "hash.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "splash.h"
#include "unionfind.h"
#include "vec3.h"
#include "water.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RG_VERSION 2u
#define RG_MAP 512                    /* the fixed maps' side */
#define RG_GUTTER (8.0f / 2048.0f)    /* the islands' gutter in the atlas (8 texels of the water's 2048) */
#define RG_CG_MAX 4000                /* the conjugate gradients' most iterations an island */
#define RG_CORNER 9                   /* floats a corner: u v, x y z, nx ny nz (outward), exposure */
#define RG_MIN_AREA 0.002f            /* an island smaller (m^2) is left out (a strip, a bolt's glass) */
#define RG_EDGE 6.0f                  /* the edge's reach in texels of the maps */

struct RainGlassModel {
    int nverts;
    unsigned uv_tex;
    float *corner;
    int ncorner;
    float s, kmean, area;
    float lo[3], hi[3];
    int open, islands;
    RainGlassMaps maps;
    int maps_made;
    /* ~Rain Wipers: its wipers (the port's from its windscreen, or its own: rainfx_glass_own_wipers); the windscreen's
       plane (a point, across, up its slope, outward) and the glass's height over it (RG_WGX x RG_WGU over wg0..wg1) */
    RainWiper wp[RAIN_WIPERS];
    int nwp, own;
    /* the wipers deduced from its windscreen (kept while a car's own or its wiper file's take their place: the wiper
       tool switches between them); the wiper file's cycle (s; 0 the rain's) */
    RainWiper dwp[RAIN_WIPERS];
    int dnwp, dsaved;
    float fperiod;
    float wc[3], wx[3], wu[3], wn[3];
    float wg0[2], wg1[2];
    float *wgrid;
    /* the windscreen above measured for the pit crew alone (glass_crew_screen: steeper than the wipers' rule takes, no
       wiper deduced from it) */
    int crew_screen;
    const char *crew_doubt; /* port tool (log): why the pit crew has no windscreen (windscreen_doubt), 0 none said */
    float crew_span[3];     /* port tool (log): that glass's width, height up its slope (m) and area (m2) measured */
};

#define RG_WGX 48
#define RG_WGU 32

/* ---- one island: its vertices (P, 3 a vertex), its triangles (T, local), flattened into UV (2 a vertex) ---- */

typedef struct Island {
    int nv, nt;
    float *P;     /* places */
    int *T;       /* triangles */
    float *UV;    /* the result (metres, turned along its main axis, from 0) */
    float w, h;   /* its box in metres */
    float ox, oy; /* its place in the atlas (metres) */
    int part;     /* the part it belongs to */
    int *vmap;    /* its vertices' indices in the part */
    float sign;   /* the outward side of its normals (+1 or -1) */
    int kept;
    float area3;  /* its area (m^2) */
    struct Island *of; /* the island it lies on (a layer of the same glass), 0 none */
    int *dt;      /* then each vertex's triangle in it */
    float *dw;    /* and its weights there (b, c) */
} Island;

/* The squared distance from p to the triangle abc, the closest point's weights of b and c (Ericson, "Real-Time
   Collision Detection", 5.1.5). */
static float tri_closest(const float *p, const float *a, const float *b, const float *c, float *wb, float *wc) {
    float ab[3], ac[3], ap[3], bp[3], cp[3], q[3], d1, d2, d3, d4, d5, d6, va, vb, vc, den, v, w;
    int k;
    v3_sub(ab, b, a);
    v3_sub(ac, c, a);
    v3_sub(ap, p, a);
    d1 = v3_dot(ab, ap);
    d2 = v3_dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) {
        v = w = 0.0f;
        goto out;
    }
    v3_sub(bp, p, b);
    d3 = v3_dot(ab, bp);
    d4 = v3_dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) {
        v = 1.0f;
        w = 0.0f;
        goto out;
    }
    vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        v = d1 / (d1 - d3);
        w = 0.0f;
        goto out;
    }
    v3_sub(cp, p, c);
    d5 = v3_dot(ab, cp);
    d6 = v3_dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) {
        v = 0.0f;
        w = 1.0f;
        goto out;
    }
    vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        v = 0.0f;
        w = d2 / (d2 - d6);
        goto out;
    }
    va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        v = 1.0f - w;
        goto out;
    }
    den = 1.0f / (va + vb + vc);
    v = vb * den;
    w = vc * den;
out:
    for (k = 0; k < 3; k++) q[k] = a[k] + ab[k] * v + ac[k] * w - p[k];
    *wb = v;
    *wc = w;
    return v3_dot(q, q);
}

/* An island lying on the island o: every vertex within 5 cm of it (its weights kept); 1 when it does. */
static int island_on(Island *is, Island *o) {
    int i, t;
    if (!is->dt) is->dt = malloc((size_t)is->nv * sizeof(int));
    if (!is->dw) is->dw = malloc((size_t)is->nv * 2 * sizeof(float));
    if (!is->dt || !is->dw) return 0;
    for (i = 0; i < is->nv; i++) {
        float best = 1e30f;
        for (t = 0; t < o->nt; t++) {
            float wb, wc, d = tri_closest(is->P + i * 3, o->P + o->T[t * 3] * 3, o->P + o->T[t * 3 + 1] * 3, o->P + o->T[t * 3 + 2] * 3, &wb, &wc);
            if (d < best) {
                best = d;
                is->dt[i] = t;
                is->dw[i * 2] = wb;
                is->dw[i * 2 + 1] = wc;
            }
        }
        if (best > 0.05f * 0.05f) return 0;
    }
    return 1;
}

static int cmp_area(const void *a, const void *b) {
    const Island *x = *(Island *const *)a, *y = *(Island *const *)b;
    return x->area3 < y->area3 ? 1 : x->area3 > y->area3 ? -1 : 0;
}

/* The signed areas' count of folded triangles (area <= 0 against the winding) */
static int island_folds(const Island *is, const float *uv) {
    int t, n = 0;
    for (t = 0; t < is->nt; t++) {
        const float *a = uv + is->T[t * 3] * 2, *b = uv + is->T[t * 3 + 1] * 2, *c = uv + is->T[t * 3 + 2] * 2;
        float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
        if (!(area > 0.0f)) n++;
    }
    return n;
}

/* The island's main axes (e1 the longest, e2, e3 the least: about its normal) and its centre. */
static void island_axes(const Island *is, float *c, float *e1, float *e2, float *e3) {
    double m[3] = {0, 0, 0}, cv[3][3];
    float v[3][3];
    int i, a, b, it;
    for (i = 0; i < is->nv; i++)
        for (a = 0; a < 3; a++) m[a] += is->P[i * 3 + a];
    for (a = 0; a < 3; a++) c[a] = (float)(m[a] / (is->nv > 0 ? is->nv : 1));
    memset(cv, 0, sizeof(cv));
    for (i = 0; i < is->nv; i++)
        for (a = 0; a < 3; a++)
            for (b = 0; b < 3; b++) cv[a][b] += (double)(is->P[i * 3 + a] - c[a]) * (is->P[i * 3 + b] - c[b]);
    /* power iterations: the largest axis, then the next with the first taken out */
    for (a = 0; a < 3; a++)
        for (b = 0; b < 3; b++) v[a][b] = a == b ? 1.0f : 0.0f;
    for (a = 0; a < 2; a++) {
        float x[3] = {0.577f, 0.577f, 0.577f};
        if (a == 1) {
            /* a start not along the first */
            x[0] = -v[0][1];
            x[1] = v[0][0];
            x[2] = 0.3f;
        }
        for (it = 0; it < 64; it++) {
            float y[3], l;
            int k;
            for (k = 0; k < 3; k++) y[k] = (float)(cv[k][0] * x[0] + cv[k][1] * x[1] + cv[k][2] * x[2]);
            if (a == 1) {
                float d = v3_dot(y, v[0]);
                for (k = 0; k < 3; k++) y[k] -= d * v[0][k];
            }
            l = v3_len(y);
            if (!(l > 1e-12f)) break;
            for (k = 0; k < 3; k++) x[k] = y[k] / l;
        }
        if (a == 1) {
            float d = v3_dot(x, v[0]), l;
            int k;
            for (k = 0; k < 3; k++) x[k] -= d * v[0][k];
            l = v3_len(x);
            if (l > 1e-6f)
                for (k = 0; k < 3; k++) x[k] /= l;
        }
        memcpy(v[a], x, sizeof(x));
    }
    v3_cross(v[2], v[0], v[1]);
    memcpy(e1, v[0], sizeof(v[0]));
    memcpy(e2, v[1], sizeof(v[1]));
    memcpy(e3, v[2], sizeof(v[2]));
}

/* The least squares conformal map (Levy, Petitjean, Ray, Maillot 2002): per triangle, in its own plane's frame
   (q0 at 0, q1 on x, q2 above), the conformality's two equations sum_j (u_j e_jx - v_j e_jy) = 0 and
   sum_j (u_j e_jy + v_j e_jx) = 0 (e_j the edge facing vertex j), weighted by 1 / (2 sqrt(area)); two vertices pinned;
   the least squares by conjugate gradients on the normal equations (CGLS) from the start given in uv. 1 when it
   converged. */
static int island_lscm(const Island *is, float *uv, int pin0, int pin1) {
    int nt = is->nt, nv = is->nv, t, j, it, ok = 0;
    float *E = malloc((size_t)nt * 7 * sizeof(float)); /* e0x e0y e1x e1y e2x e2y weight */
    double *x = malloc((size_t)nv * 2 * sizeof(double)), *p = malloc((size_t)nv * 2 * sizeof(double));
    double *s = malloc((size_t)nv * 2 * sizeof(double)), *r = malloc((size_t)nt * 2 * sizeof(double));
    double *q = malloc((size_t)nt * 2 * sizeof(double));
    double gamma, gamma0;
    if (!E || !x || !p || !s || !r || !q) goto done;
    for (t = 0; t < nt; t++) {
        const float *a = is->P + is->T[t * 3] * 3, *b = is->P + is->T[t * 3 + 1] * 3, *c = is->P + is->T[t * 3 + 2] * 3;
        float ab[3], ac[3], n[3], ex[3], ey[3], l, q1x, q2x, q2y, area;
        v3_sub(ab, b, a);
        v3_sub(ac, c, a);
        v3_cross(n, ab, ac);
        area = 0.5f * v3_len(n);
        l = v3_len(ab);
        if (!(area > 1e-10f) || !(l > 1e-8f)) {
            memset(E + t * 7, 0, 7 * sizeof(float));
            continue;
        }
        for (j = 0; j < 3; j++) {
            ex[j] = ab[j] / l;
            n[j] /= 2.0f * area;
        }
        v3_cross(ey, n, ex);
        q1x = l;
        q2x = v3_dot(ac, ex);
        q2y = v3_dot(ac, ey);
        /* e0 = q2 - q1, e1 = q0 - q2, e2 = q1 - q0 */
        E[t * 7 + 0] = q2x - q1x;
        E[t * 7 + 1] = q2y;
        E[t * 7 + 2] = -q2x;
        E[t * 7 + 3] = -q2y;
        E[t * 7 + 4] = q1x;
        E[t * 7 + 5] = 0.0f;
        E[t * 7 + 6] = 1.0f / (2.0f * sqrtf(area));
    }
    for (j = 0; j < nv * 2; j++) x[j] = uv[j];
#define FREE(i) ((i) != pin0 && (i) != pin1)
    /* r = -(A x) over the rows (the pinned values in it: the right side) */
    for (t = 0; t < nt; t++) {
        const float *e = E + t * 7;
        double r0 = 0, r1 = 0;
        for (j = 0; j < 3; j++) {
            int i = is->T[t * 3 + j];
            r0 += x[i * 2] * e[j * 2] - x[i * 2 + 1] * e[j * 2 + 1];
            r1 += x[i * 2] * e[j * 2 + 1] + x[i * 2 + 1] * e[j * 2];
        }
        r[t * 2] = -r0 * e[6];
        r[t * 2 + 1] = -r1 * e[6];
    }
    /* s = A^T r (free unknowns only) */
#define ATR(out)                                                                     \
    do {                                                                             \
        memset(out, 0, (size_t)nv * 2 * sizeof(double));                             \
        for (t = 0; t < nt; t++) {                                                   \
            const float *e = E + t * 7;                                              \
            double w0 = r[t * 2] * e[6], w1 = r[t * 2 + 1] * e[6];                   \
            for (j = 0; j < 3; j++) {                                                \
                int i = is->T[t * 3 + j];                                            \
                if (!FREE(i)) continue;                                              \
                out[i * 2] += w0 * e[j * 2] + w1 * e[j * 2 + 1];                     \
                out[i * 2 + 1] += -w0 * e[j * 2 + 1] + w1 * e[j * 2];                \
            }                                                                        \
        }                                                                            \
    } while (0)
    ATR(s);
    memcpy(p, s, (size_t)nv * 2 * sizeof(double));
    gamma = 0;
    for (j = 0; j < nv * 2; j++) gamma += s[j] * s[j];
    gamma0 = gamma;
    for (it = 0; it < RG_CG_MAX && gamma > gamma0 * 1e-14 && gamma > 1e-30; it++) {
        double qq = 0, alpha, g2;
        for (t = 0; t < nt; t++) {
            const float *e = E + t * 7;
            double q0 = 0, q1 = 0;
            for (j = 0; j < 3; j++) {
                int i = is->T[t * 3 + j];
                q0 += p[i * 2] * e[j * 2] - p[i * 2 + 1] * e[j * 2 + 1];
                q1 += p[i * 2] * e[j * 2 + 1] + p[i * 2 + 1] * e[j * 2];
            }
            q[t * 2] = q0 * e[6];
            q[t * 2 + 1] = q1 * e[6];
            qq += q[t * 2] * q[t * 2] + q[t * 2 + 1] * q[t * 2 + 1];
        }
        if (!(qq > 0)) break;
        alpha = gamma / qq;
        for (j = 0; j < nv * 2; j++) x[j] += alpha * p[j];
        for (j = 0; j < nt * 2; j++) r[j] -= alpha * q[j];
        ATR(s);
        g2 = 0;
        for (j = 0; j < nv * 2; j++) g2 += s[j] * s[j];
        for (j = 0; j < nv * 2; j++) p[j] = s[j] + (g2 / gamma) * p[j];
        gamma = g2;
    }
#undef ATR
#undef FREE
    ok = 1;
    for (j = 0; j < nv * 2; j++) {
        if (!isfinite(x[j])) ok = 0;
        uv[j] = (float)x[j];
    }
done:
    free(E);
    free(x);
    free(p);
    free(s);
    free(r);
    free(q);
    return ok;
}

/* The island flattened: the plane fit, the conformal map from it; the one folding least (none of either folding more
   than 1 % of its triangles: the island left out); at the metric scale, turned along its main axis, from 0. */
static int island_flatten(Island *is) {
    float c[3], e1[3], e2[3], e3[3], *uv0, lo = 1e30f, hi = -1e30f, a3 = 0.0f, auv = 0.0f, k;
    int i, t, pin0 = 0, pin1 = 0, f0, f1, use = -1;
    double mxx = 0, mxy = 0, myy = 0, mx = 0, my = 0;
    island_axes(is, c, e1, e2, e3);
    uv0 = malloc((size_t)is->nv * 2 * sizeof(float));
    is->UV = malloc((size_t)is->nv * 2 * sizeof(float));
    if (!uv0 || !is->UV) {
        free(uv0);
        return 0;
    }
    for (i = 0; i < is->nv; i++) {
        float d[3], a;
        v3_sub(d, is->P + i * 3, c);
        uv0[i * 2] = v3_dot(d, e1);
        uv0[i * 2 + 1] = v3_dot(d, e2);
        a = uv0[i * 2];
        if (a < lo) {
            lo = a;
            pin0 = i;
        }
        if (a > hi) {
            hi = a;
            pin1 = i;
        }
    }
    /* the plane's side the windings turn: mirrored if most fold */
    if (island_folds(is, uv0) * 2 > is->nt)
        for (i = 0; i < is->nv; i++) uv0[i * 2] = -uv0[i * 2];
    f0 = island_folds(is, uv0);
    memcpy(is->UV, uv0, (size_t)is->nv * 2 * sizeof(float));
    if (pin0 != pin1 && island_lscm(is, is->UV, pin0, pin1)) {
        f1 = island_folds(is, is->UV);
        if (f1 * 100 <= is->nt && f1 <= f0) use = 1;
    }
    if (use < 0 && f0 * 100 <= is->nt) {
        memcpy(is->UV, uv0, (size_t)is->nv * 2 * sizeof(float));
        use = 0;
    }
    free(uv0);
    if (use < 0) return 0;
    /* the metric scale */
    for (t = 0; t < is->nt; t++) {
        const int *T = is->T + t * 3;
        float ab[3], ac[3], n[3];
        const float *a = is->UV + T[0] * 2, *b = is->UV + T[1] * 2, *cc = is->UV + T[2] * 2;
        v3_sub(ab, is->P + T[1] * 3, is->P + T[0] * 3);
        v3_sub(ac, is->P + T[2] * 3, is->P + T[0] * 3);
        v3_cross(n, ab, ac);
        a3 += 0.5f * v3_len(n);
        auv += 0.5f * fabsf((b[0] - a[0]) * (cc[1] - a[1]) - (cc[0] - a[0]) * (b[1] - a[1]));
    }
    if (!(auv > 1e-12f)) return 0;
    k = sqrtf(a3 / auv);
    /* turned along its main axis (a turn keeps the map conformal), from 0 */
    for (i = 0; i < is->nv; i++) {
        is->UV[i * 2] *= k;
        is->UV[i * 2 + 1] *= k;
        mx += is->UV[i * 2];
        my += is->UV[i * 2 + 1];
    }
    mx /= is->nv;
    my /= is->nv;
    for (i = 0; i < is->nv; i++) {
        double x = is->UV[i * 2] - mx, y = is->UV[i * 2 + 1] - my;
        mxx += x * x;
        mxy += x * y;
        myy += y * y;
    }
    {
        double ang = 0.5 * atan2(2.0 * mxy, mxx - myy);
        float cs = (float)cos(ang), sn = (float)sin(ang), x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (i = 0; i < is->nv; i++) {
            float x = (float)(is->UV[i * 2] - mx), y = (float)(is->UV[i * 2 + 1] - my);
            float u = cs * x + sn * y, v = -sn * x + cs * y;
            is->UV[i * 2] = u;
            is->UV[i * 2 + 1] = v;
            if (u < x0) x0 = u;
            if (u > x1) x1 = u;
            if (v < y0) y0 = v;
            if (v > y1) y1 = v;
        }
        for (i = 0; i < is->nv; i++) {
            is->UV[i * 2] -= x0;
            is->UV[i * 2 + 1] -= y0;
        }
        is->w = x1 - x0;
        is->h = y1 - y0;
    }
    return 1;
}

static int cmp_height(const void *a, const void *b) {
    const Island *x = *(Island *const *)a, *y = *(Island *const *)b;
    return x->h < y->h ? 1 : x->h > y->h ? -1 : 0;
}

/* Shelves in a square of side S (metres): 1 when every island fits. */
static int pack_try(Island **list, int n, float S) {
    float g = RG_GUTTER * S, x = 0.0f, y = 0.0f, sh = 0.0f;
    int i;
    for (i = 0; i < n; i++) {
        Island *is = list[i];
        float w = is->w + g, h = is->h + g;
        if (w > S) return 0;
        if (x + w > S) {
            y += sh;
            x = 0.0f;
            sh = 0.0f;
        }
        if (y + h > S) return 0;
        is->ox = x + 0.5f * g;
        is->oy = y + 0.5f * g;
        x += w;
        if (h > sh) sh = h;
    }
    return 1;
}

static void rg_cache_path(uint64_t key, char *out, size_t cap) {
    snprintf(out, cap, "%s/rainglass/%016llx.bin", plat_cache_dir(), (unsigned long long)key);
}

/* ---- the port's wipers from the windscreen (rainfx.h; ~Rain Wipers) ---- */

/* The glass's height over the windscreen's plane at (x across, u up the slope) of it, bilinear on the grid. */
static float wiper_height(const RainGlassModel *g, float x, float u) {
    float fx = (x - g->wg0[0]) / (g->wg1[0] - g->wg0[0]) * (float)(RG_WGX - 1);
    float fu = (u - g->wg0[1]) / (g->wg1[1] - g->wg0[1]) * (float)(RG_WGU - 1);
    const float *h = g->wgrid;
    int ix, iu;
    float tx, tu;
    if (!h) return 0.0f;
    fx = fx < 0.0f ? 0.0f : fx > (float)(RG_WGX - 1) ? (float)(RG_WGX - 1) : fx;
    fu = fu < 0.0f ? 0.0f : fu > (float)(RG_WGU - 1) ? (float)(RG_WGU - 1) : fu;
    ix = (int)fx;
    iu = (int)fu;
    if (ix > RG_WGX - 2) ix = RG_WGX - 2;
    if (iu > RG_WGU - 2) iu = RG_WGU - 2;
    tx = fx - (float)ix;
    tu = fu - (float)iu;
    return (h[iu * RG_WGX + ix] * (1.0f - tx) + h[iu * RG_WGX + ix + 1] * tx) * (1.0f - tu) +
           (h[(iu + 1) * RG_WGX + ix] * (1.0f - tx) + h[(iu + 1) * RG_WGX + ix + 1] * tx) * tu;
}

/* The windscreen's frame: its plane's centre C and normal N, across X and up U; its span across and up, and up in its
   middle fifth (um0, um1). */
typedef struct WindscreenFrame {
    float N[3], C[3], X[3], U[3], xmin, xmax, umin, umax, um0, um1;
} WindscreenFrame;

/* The glass facing ahead: its outward normal `facing` or more along the car's -z, not facing down. */
static void windscreen_facing(const RainGlassModel *g, unsigned char *take, int n, float facing) {
    int t, k;
    for (t = 0; t < n; t++) {
        const float *c0 = g->corner + (size_t)t * 3 * RG_CORNER, *c1 = c0 + RG_CORNER, *c2 = c1 + RG_CORNER;
        float ab[3], ac[3], fn[3], nt[3], a;
        v3_sub(ab, c1 + 2, c0 + 2);
        v3_sub(ac, c2 + 2, c0 + 2);
        v3_cross(fn, ab, ac);
        a = 0.5f * v3_len(fn);
        for (k = 0; k < 3; k++) nt[k] = c0[5 + k] + c1[5 + k] + c2[5 + k];
        v3_unit(nt, 1e-9f);
        if (-nt[2] < facing || nt[1] < -0.2f || !(a > 0.0f)) continue;
        take[t] = 1;
    }
}

/* The corners of the triangles taken joined to the millimetre (par: union-find over the triangles; slot: a hash
   table of cap places). */
static void windscreen_join_corners(const RainGlassModel *g, const unsigned char *take, int n, int *par, int *slot,
                                    int cap) {
    int t, i, j, k;
    for (t = 0; t < n; t++) par[t] = t;
    for (i = 0; i < cap; i++) slot[i] = -1;
    for (t = 0; t < n; t++) {
        if (!take[t]) continue;
        for (j = 0; j < 3; j++) {
            const float *c = g->corner + ((size_t)t * 3 + (size_t)j) * RG_CORNER + 2;
            int q[3], at;
            uint32_t h = 2166136261u;
            for (k = 0; k < 3; k++) {
                q[k] = (int)floorf(c[k] * 1000.0f + 0.5f);
                h = (h ^ (uint32_t)q[k]) * 16777619u;
            }
            for (at = (int)(h & (uint32_t)(cap - 1));; at = (at + 1) & (cap - 1)) {
                int o = slot[at];
                if (o < 0) {
                    slot[at] = t * 3 + j;
                    break;
                } else {
                    const float *oc = g->corner + (size_t)o * RG_CORNER + 2;
                    if ((int)floorf(oc[0] * 1000.0f + 0.5f) == q[0] && (int)floorf(oc[1] * 1000.0f + 0.5f) == q[1] &&
                        (int)floorf(oc[2] * 1000.0f + 0.5f) == q[2]) {
                        int ra = union_find_root(par, t), rb = union_find_root(par, o / 3);
                        par[ra] = rb;
                        break;
                    }
                }
            }
        }
    }
}

/* The windscreen: the largest piece of the glass facing ahead (triangles joined by a shared corner, to the
   millimetre), not a lamp's cover ahead of it; the others left out of take. Its area, its normal and its centre
   weighted by the area. 0 when out of memory. */
static int windscreen_piece(const RainGlassModel *g, unsigned char *take, int n, double *area, double cn[3],
                            double cc[3]) {
    int t, k;
    int *par = malloc(sizeof(int) * (size_t)n), cap = 1, *slot, best = -1;
    double *sum;
    while (cap < n * 6) cap <<= 1;
    slot = malloc(sizeof(int) * (size_t)cap);
    sum = calloc((size_t)n, sizeof(double));
    if (!par || !slot || !sum) {
        free(par);
        free(slot);
        free(sum);
        return 0;
    }
    windscreen_join_corners(g, take, n, par, slot, cap);
    for (t = 0; t < n; t++) {
        const float *c0 = g->corner + (size_t)t * 3 * RG_CORNER, *c1 = c0 + RG_CORNER, *c2 = c1 + RG_CORNER;
        float ab[3], ac[3], fn[3];
        if (!take[t]) continue;
        v3_sub(ab, c1 + 2, c0 + 2);
        v3_sub(ac, c2 + 2, c0 + 2);
        v3_cross(fn, ab, ac);
        sum[union_find_root(par, t)] += 0.5 * v3_len(fn);
    }
    for (t = 0; t < n; t++)
        if (sum[t] > 0.0 && (best < 0 || sum[t] > sum[best])) best = t;
    for (t = 0; t < n; t++) {
        const float *c0 = g->corner + (size_t)t * 3 * RG_CORNER, *c1 = c0 + RG_CORNER, *c2 = c1 + RG_CORNER;
        float ab[3], ac[3], fn[3], nt[3], a;
        if (!take[t]) continue;
        if (union_find_root(par, t) != best) {
            take[t] = 0;
            continue;
        }
        v3_sub(ab, c1 + 2, c0 + 2);
        v3_sub(ac, c2 + 2, c0 + 2);
        v3_cross(fn, ab, ac);
        a = 0.5f * v3_len(fn);
        for (k = 0; k < 3; k++) nt[k] = c0[5 + k] + c1[5 + k] + c2[5 + k];
        v3_unit(nt, 1e-9f);
        *area += a;
        for (k = 0; k < 3; k++) {
            cn[k] += nt[k] * a;
            cc[k] += (c0[2 + k] + c1[2 + k] + c2[2 + k]) / 3.0f * a;
        }
    }
    free(par);
    free(slot);
    free(sum);
    return 1;
}

/* The windscreen's plane: through its area's centre along its mean normal, across it level, up it the rest. */
static void windscreen_axes(WindscreenFrame *f, double area, const double cn[3], const double cc[3]) {
    int k;
    for (k = 0; k < 3; k++) {
        f->N[k] = (float)cn[k];
        f->C[k] = (float)(cc[k] / area);
    }
    v3_unit(f->N, 1e-9f);
    f->X[0] = 1.0f - f->N[0] * f->N[0];
    f->X[1] = -f->N[0] * f->N[1];
    f->X[2] = -f->N[0] * f->N[2];
    v3_unit(f->X, 1e-9f);
    v3_cross(f->U, f->X, f->N);
}

/* Its span across and up, and up in its middle fifth either side. */
static void windscreen_span(const RainGlassModel *g, const unsigned char *take, int n, WindscreenFrame *f) {
    int pass, t, j;
    f->xmin = f->umin = f->um0 = 1e30f;
    f->xmax = f->umax = f->um1 = -1e30f;
    for (pass = 0; pass < 2; pass++)
        for (t = 0; t < n; t++) {
            if (!take[t]) continue;
            for (j = 0; j < 3; j++) {
                const float *c = g->corner + ((size_t)t * 3 + (size_t)j) * RG_CORNER;
                float d[3], x, u;
                v3_sub(d, c + 2, f->C);
                x = v3_dot(d, f->X);
                u = v3_dot(d, f->U);
                if (!pass) {
                    f->xmin = x < f->xmin ? x : f->xmin;
                    f->xmax = x > f->xmax ? x : f->xmax;
                    f->umin = u < f->umin ? u : f->umin;
                    f->umax = u > f->umax ? u : f->umax;
                } else if (fabsf(x - 0.5f * (f->xmin + f->xmax)) < 0.2f * (f->xmax - f->xmin)) {
                    f->um0 = u < f->um0 ? u : f->um0;
                    f->um1 = u > f->um1 ? u : f->um1;
                }
            }
        }
}

/* The glass's height over the plane: its triangles laid on the grid, the outermost kept (the holes filled after). The
   grid, 0 when out of memory. */
static float *windscreen_heights(RainGlassModel *g, const unsigned char *take, int n, const WindscreenFrame *f) {
    float *grid;
    int t, i, j;
    grid = malloc(sizeof(float) * RG_WGX * RG_WGU);
    if (!grid) return 0;
    g->wg0[0] = f->xmin - 0.05f;
    g->wg1[0] = f->xmax + 0.05f;
    g->wg0[1] = f->umin - 0.08f;
    g->wg1[1] = f->umax + 0.02f;
    for (i = 0; i < RG_WGX * RG_WGU; i++) grid[i] = -1e30f;
    for (t = 0; t < n; t++) {
        float gx[3], gu[3], gh[3], area2;
        int x0, x1, u0, u1, x, u;
        if (!take[t]) continue;
        for (j = 0; j < 3; j++) {
            const float *c = g->corner + ((size_t)t * 3 + (size_t)j) * RG_CORNER;
            float d[3];
            v3_sub(d, c + 2, f->C);
            gx[j] = (v3_dot(d, f->X) - g->wg0[0]) / (g->wg1[0] - g->wg0[0]) * (float)(RG_WGX - 1);
            gu[j] = (v3_dot(d, f->U) - g->wg0[1]) / (g->wg1[1] - g->wg0[1]) * (float)(RG_WGU - 1);
            gh[j] = v3_dot(d, f->N);
        }
        area2 = (gx[1] - gx[0]) * (gu[2] - gu[0]) - (gx[2] - gx[0]) * (gu[1] - gu[0]);
        if (fabsf(area2) < 1e-9f) continue;
        x0 = (int)floorf(fminf(gx[0], fminf(gx[1], gx[2])));
        x1 = (int)ceilf(fmaxf(gx[0], fmaxf(gx[1], gx[2])));
        u0 = (int)floorf(fminf(gu[0], fminf(gu[1], gu[2])));
        u1 = (int)ceilf(fmaxf(gu[0], fmaxf(gu[1], gu[2])));
        if (x0 < 0) x0 = 0;
        if (u0 < 0) u0 = 0;
        if (x1 > RG_WGX - 1) x1 = RG_WGX - 1;
        if (u1 > RG_WGU - 1) u1 = RG_WGU - 1;
        for (u = u0; u <= u1; u++)
            for (x = x0; x <= x1; x++) {
                float w0 = ((gx[1] - (float)x) * (gu[2] - (float)u) - (gx[2] - (float)x) * (gu[1] - (float)u)) / area2;
                float w1 = ((gx[2] - (float)x) * (gu[0] - (float)u) - (gx[0] - (float)x) * (gu[2] - (float)u)) / area2;
                float w2 = 1.0f - w0 - w1, h;
                if (w0 < -0.02f || w1 < -0.02f || w2 < -0.02f) continue;
                h = w0 * gh[0] + w1 * gh[1] + w2 * gh[2];
                if (h > grid[u * RG_WGX + x]) grid[u * RG_WGX + x] = h;
            }
    }
    return grid;
}

/* The grid's holes filled from the nearest along each column, then each row; none left: 0. */
static void windscreen_fill_holes(float *grid) {
    int pass, i, j;
    for (pass = 0; pass < 2; pass++) {
        int na = pass ? RG_WGU : RG_WGX, nb = pass ? RG_WGX : RG_WGU;
        for (i = 0; i < na; i++) {
            int dir;
            for (dir = 0; dir < 2; dir++) {
                float last = -1e30f;
                for (j = 0; j < nb; j++) {
                    int b = dir ? nb - 1 - j : j, at = pass ? i * RG_WGX + b : b * RG_WGX + i;
                    if (grid[at] > -1e29f) last = grid[at];
                    else if (last > -1e29f) grid[at] = last;
                }
            }
        }
    }
    for (i = 0; i < RG_WGX * RG_WGU; i++)
        if (grid[i] < -1e29f) grid[i] = 0.0f;
}

/* The blade: its pivot 3 cm under the lowest edge's middle, on the glass's height there; about the inward normal,
   from 8 degrees above the bottom on the +x side over the top to 8 degrees above it on the other. */
static void windscreen_blade(RainGlassModel *g, const WindscreenFrame *f, float xmid, float L) {
    float pp[3], hb;
    int k;
    hb = wiper_height(g, xmid, f->um0 - 0.03f);
    for (k = 0; k < 3; k++) pp[k] = f->C[k] + f->X[k] * xmid + f->U[k] * (f->um0 - 0.03f) + f->N[k] * hb;
    memset(&g->wp[0], 0, sizeof(g->wp[0]));
    memcpy(g->wp[0].pivot, pp, sizeof(pp));
    for (k = 0; k < 3; k++) {
        g->wp[0].axis[k] = -f->N[k];
        g->wp[0].ref[k] = 0.99026807f * f->X[k] + 0.13917310f * f->U[k];
    }
    g->wp[0].r0 = 0.35f * L;
    g->wp[0].r1 = L;
    g->wp[0].sweep = 2.8623399f;
    g->wp[0].half = 0.012f;
    g->wp[0].tol = 0.12f;
    g->wp[0].law = 0;
    g->nwp = 1;
}

/* The windscreen measured: the largest piece of the glass whose outward normal is `facing` or more along the car's -z
   (windscreen_facing), its plane through its area's centre along its mean normal, its span; the triangles taken left
   in take. Its area (0: none). */
static double windscreen_measure(const RainGlassModel *g, unsigned char *take, int n, float facing,
                                 WindscreenFrame *f) {
    double area = 0.0, cn[3] = {0.0, 0.0, 0.0}, cc[3] = {0.0, 0.0, 0.0};
    memset(take, 0, (size_t)n);
    windscreen_facing(g, take, n, facing);
    if (!windscreen_piece(g, take, n, &area, cn, cc) || !(area > 0.0)) return 0.0;
    windscreen_axes(f, area, cn, cc);
    windscreen_span(g, take, n, f);
    return area;
}

/* The windscreen kept (its frame and its heights' grid): 0 when out of memory. */
static int windscreen_keep(RainGlassModel *g, const unsigned char *take, int n, const WindscreenFrame *f) {
    float *grid = windscreen_heights(g, take, n, f);
    if (!grid) return 0;
    windscreen_fill_holes(grid);
    g->wgrid = grid;
    memcpy(g->wc, f->C, sizeof(f->C));
    memcpy(g->wx, f->X, sizeof(f->X));
    memcpy(g->wu, f->U, sizeof(f->U));
    memcpy(g->wn, f->N, sizeof(f->N));
    return 1;
}

/* Why a windscreen measured is not one beyond doubt, where the pit crew's windscreen man may lay his cloth
   (crew_jobs.c; 0: it is one): at least 0.25 m2, 0.8 m wide and 0.35 m high up its slope in its middle, facing ahead
   and up (its normal 0.25 or more along the car's -z, 0.3 or more up, within 0.25 of straight ahead across), its
   middle within 0.25 m of the car's axis. A side window, a lamp's cover, a roof's glass or a piece of a wraparound
   screen fails it. */
static const char *windscreen_doubt(const WindscreenFrame *f, double area) {
    if (area < 0.25) return "smaller than 0.25 m2";
    if (f->xmax - f->xmin < 0.8f) return "narrower than 0.8 m";
    if (f->um1 - f->um0 < 0.35f) return "lower than 0.35 m up its slope";
    if (-f->N[2] < 0.25f) return "not facing ahead";
    if (f->N[1] < 0.3f) return "not facing up";
    if (fabsf(f->N[0]) > 0.25f) return "facing aside";
    if (fabsf(f->C[0]) > 0.25f) return "off the car's axis";
    return 0;
}

/* The glass's measures the crew's rule read (the log's: RainGlassModel.crew_span). */
static void screen_span_note(RainGlassModel *g, const WindscreenFrame *f, double area) {
    g->crew_span[0] = f->xmax - f->xmin;
    g->crew_span[1] = f->um1 - f->um0;
    g->crew_span[2] = (float)area;
}

/* The kept windscreen (windscreen_keep) as the pit crew takes it: its frame, its span less the heights' grid's margins
   (windscreen_heights), its area from them (kept_screen_frame); why it is not one beyond doubt, 0 sure. */
static double kept_screen_frame(const RainGlassModel *g, WindscreenFrame *f) {
    memcpy(f->N, g->wn, sizeof(f->N));
    memcpy(f->C, g->wc, sizeof(f->C));
    f->xmin = g->wg0[0] + 0.05f;
    f->xmax = g->wg1[0] - 0.05f;
    f->um0 = g->wg0[1] + 0.08f;
    f->um1 = g->wg1[1] - 0.02f;
    return (double)((f->xmax - f->xmin) * (f->um1 - f->um0)) * 0.8;
}

static const char *kept_screen_doubt(const RainGlassModel *g, WindscreenFrame *f) {
    return windscreen_doubt(f, kept_screen_frame(g, f));
}

/* The pit crew's windscreen where no wiper was deduced: the glass facing ahead down to 0.2 along the car's -z (a
   prototype's windscreen lies steeper than the wipers' rule takes: the GTPC's Group C cars, about 15 to 25 degrees
   off the horizontal), kept when it is one beyond doubt (windscreen_doubt); no wiper from it (the rain's rule
   unchanged). */
static void glass_crew_screen(RainGlassModel *g, unsigned char *take, int n) {
    WindscreenFrame f;
    double area = windscreen_measure(g, take, n, 0.2f, &f);
    if (area > 0.0) screen_span_note(g, &f, area);
    g->crew_doubt = area > 0.0 ? windscreen_doubt(&f, area) : "no glass facing ahead";
    if (!g->crew_doubt && windscreen_keep(g, take, n, &f)) g->crew_screen = 1;
}

/* Whether the driver looks through the windscreen taken: the level line ahead from his eye meets it. */
static int windscreen_before_eye(const RainGlassModel *g, const unsigned char *take, int n, const float eye[3]) {
    static const float ahead[3] = {0.0f, 0.0f, -1.0f};
    float at;
    int t;
    for (t = 0; t < n; t++) {
        const float *c = g->corner + (size_t)t * 3 * RG_CORNER + 2;
        if (take[t] && v3_ray_triangle(eye, ahead, c, c + RG_CORNER, c + 2 * RG_CORNER, &at) && at > 0.0f) return 1;
    }
    return 0;
}

/* The windscreen: the glass facing ahead (its outward normal 0.4 or more along the car's -z, not facing down), its plane
   through its area's centre along its mean normal; one blade from the middle of its lowest edge (rainfx.h). None: the
   pit crew's own measure (glass_crew_screen). An open cockpit's (a roadster's) only when its driver looks through it:
   a single-seater's or a prototype's low screen, under his eyes, has no wiper. */
static void glass_wipers_deduce(RainGlassModel *g, const RainGlassIn *in) {
    WindscreenFrame f;
    float xmid, W, L;
    unsigned char *take;
    double area;
    int n = g->ncorner / 3;
    g->nwp = 0;
    g->crew_screen = 0;
    if (n <= 0) return;
    take = calloc((size_t)n, 1);
    if (!take) return;
    area = windscreen_measure(g, take, n, 0.4f, &f);
    if (g->open && !windscreen_before_eye(g, take, n, in->eye)) {
        free(take);
        return;
    }
    if (area >= 0.12) {
        xmid = 0.5f * (f.xmin + f.xmax);
        W = f.xmax - f.xmin;
        L = fminf(f.um1 - f.um0 - 0.08f, 0.5f * W - 0.06f);
        if (W >= 0.5f && f.um1 - f.um0 >= 0.25f && L >= 0.25f) {
            if (windscreen_keep(g, take, n, &f)) windscreen_blade(g, &f, xmid, L);
            free(take);
            return;
        }
    }
    if (!g->open) glass_crew_screen(g, take, n);
    free(take);
}

/* The glass's unwrap being made: the input and each part's first vertex in the whole, the vertices' places in the
   atlas (u, v on 16 bits) and flags (1 in the atlas, 2 its normal turned, 4 a layer on another island), the islands
   and the list of those kept (packed), with the counts of the log's line. */
typedef struct GlassUnwrap {
    const RainGlassIn *in;
    const int *first;
    int n;
    uint16_t *uvq;
    uint8_t *flags;
    Island *isl, **list;
    int nisl, cap, kept, left, shared;
} GlassUnwrap;

/* The cache's key of a car's glass: the version, the body's box (the outward side), every part's vertices, triangles
   and view. */
static uint64_t glass_key(const RainGlassIn *in) {
    uint64_t key = FNV1A64_START;
    unsigned version = RG_VERSION;
    int p, i;
    key = fnv1a64(key, &version, sizeof(version));
    key = fnv1a64(key, in->lo, sizeof(in->lo));
    key = fnv1a64(key, in->hi, sizeof(in->hi));
    for (p = 0; p < in->nparts; p++) {
        const RainGlassPart *pt = &in->parts[p];
        key = fnv1a64(key, &pt->vcount, sizeof(pt->vcount));
        key = fnv1a64(key, &pt->icount, sizeof(pt->icount));
        key = fnv1a64(key, &pt->inside, sizeof(pt->inside));
        for (i = 0; i < pt->vcount; i++) key = fnv1a64(key, pt->verts + (size_t)i * 8, 6 * sizeof(float));
        key = fnv1a64(key, pt->idx, sizeof(uint16_t) * (size_t)pt->icount);
    }
    return key;
}

/* The unwrap read back from the cache (its mark, its vertex count, its islands, then the places and the flags). 1
   when it was there. */
static int glass_cache_read(RainGlassModel *g, GlassUnwrap *u, const char *path) {
    int n = u->n;
    uint16_t *uvq = u->uvq;
    uint8_t *flags = u->flags;
    int from_cache = 0;
    FILE *f = fopen(path, "rb");
    if (f) {
        uint32_t head[4] = {0, 0, 0, 0};
        if (fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x314c4752u && head[1] == (uint32_t)n &&
            fread(uvq, 4, (size_t)n, f) == (size_t)n && fread(flags, 1, (size_t)n, f) == (size_t)n) {
            from_cache = 1;
            g->islands = (int)head[2];
            u->shared = (int)head[3];
        }
        fclose(f);
    }
    return from_cache;
}

/* The islands of one part: its triangles joined by their shared vertices, then their vertices and triangles. 0 when
   out of memory. */
static int glass_part_islands(GlassUnwrap *u, int p) {
    const RainGlassIn *in = u->in;
    int i, t;
    const RainGlassPart *pt = &in->parts[p];
    int *par = malloc((size_t)pt->vcount * sizeof(int)), *root = malloc((size_t)pt->vcount * sizeof(int));
    int *loc = malloc((size_t)pt->vcount * sizeof(int));
    if (!par || !root || !loc) {
        free(par);
        free(root);
        free(loc);
        return 0;
    }
    for (i = 0; i < pt->vcount; i++) {
        par[i] = i;
        root[i] = -1;
    }
    for (t = 0; t + 2 < pt->icount; t += 3) {
        int a, b, d;
        if (pt->idx[t] >= pt->vcount || pt->idx[t + 1] >= pt->vcount || pt->idx[t + 2] >= pt->vcount) continue;
        a = union_find_root(par, pt->idx[t]);
        b = union_find_root(par, pt->idx[t + 1]);
        par[b] = a;
        d = union_find_root(par, pt->idx[t + 2]);
        par[d] = a;
    }
    for (t = 0; t + 2 < pt->icount; t += 3) {
        int r;
        Island *is;
        if (pt->idx[t] >= pt->vcount || pt->idx[t + 1] >= pt->vcount || pt->idx[t + 2] >= pt->vcount) continue;
        r = union_find_root(par, pt->idx[t]);
        if (root[r] < 0) {
            if (u->nisl == u->cap) {
                Island *nw = realloc(u->isl, (size_t)(u->cap ? u->cap * 2 : 16) * sizeof(Island));
                if (!nw) {
                    free(par);
                    free(root);
                    free(loc);
                    return 0;
                }
                u->isl = nw;
                u->cap = u->cap ? u->cap * 2 : 16;
            }
            memset(&u->isl[u->nisl], 0, sizeof(Island));
            u->isl[u->nisl].part = p;
            root[r] = u->nisl++;
        }
        is = &u->isl[root[r]];
        is->nt++;
    }
    /* their vertices and triangles */
    for (i = 0; i < pt->vcount; i++) loc[i] = -1;
    for (t = 0; t < u->nisl; t++)
        if (u->isl[t].part == p && !u->isl[t].T) {
            u->isl[t].T = malloc((size_t)u->isl[t].nt * 3 * sizeof(int));
            u->isl[t].vmap = malloc((size_t)pt->vcount * sizeof(int));
            u->isl[t].P = malloc((size_t)pt->vcount * 3 * sizeof(float));
            if (!u->isl[t].T || !u->isl[t].vmap || !u->isl[t].P) {
                free(par);
                free(root);
                free(loc);
                return 0;
            }
            u->isl[t].nt = 0;
        }
    for (t = 0; t + 2 < pt->icount; t += 3) {
        Island *is;
        int k;
        if (pt->idx[t] >= pt->vcount || pt->idx[t + 1] >= pt->vcount || pt->idx[t + 2] >= pt->vcount) continue;
        is = &u->isl[root[union_find_root(par, pt->idx[t])]];
        for (k = 0; k < 3; k++) {
            int v = pt->idx[t + k];
            if (loc[v] < 0) {
                loc[v] = is->nv;
                is->vmap[is->nv] = v;
                memcpy(is->P + is->nv * 3, pt->verts + (size_t)v * 8, 3 * sizeof(float));
                is->nv++;
            }
            is->T[is->nt * 3 + k] = loc[v];
        }
        is->nt++;
    }
    free(par);
    free(root);
    free(loc);
    return 1;
}

/* Each island flattened, its outward side and its atlas's turn found; the small ones and the folding ones left
   out. c: the body's centre. */
static void glass_islands_flatten(GlassUnwrap *u, const float c[3]) {
    const RainGlassIn *in = u->in;
    int i, t;
    for (t = 0; t < u->nisl; t++) {
        Island *is = &u->isl[t];
        const RainGlassPart *pt = &in->parts[is->part];
        float a3 = 0.0f, side = 0.0f;
        int k;
        for (i = 0; i < is->nt; i++) {
            float ab[3], ac[3], nn[3];
            v3_sub(ab, is->P + is->T[i * 3 + 1] * 3, is->P + is->T[i * 3] * 3);
            v3_sub(ac, is->P + is->T[i * 3 + 2] * 3, is->P + is->T[i * 3] * 3);
            v3_cross(nn, ab, ac);
            a3 += 0.5f * v3_len(nn);
        }
        is->area3 = a3;
        if (a3 < RG_MIN_AREA || !island_flatten(is)) {
            u->left++;
            continue;
        }
        /* the outward side: the normals away from the body's centre */
        for (i = 0; i < is->nv; i++) {
            float d[3];
            v3_sub(d, is->P + i * 3, c);
            side += v3_dot(pt->verts + (size_t)is->vmap[i] * 8 + 3, d);
        }
        is->sign = side < 0.0f ? -1.0f : 1.0f;
        /* the atlas turns with the outward normal (u, v, n right handed): mirrored when its windings turn the other
           way to it */
        {
            float turn = 0.0f;
            for (i = 0; i < is->nt; i++) {
                float ab[3], ac[3], nn[3], nv[3] = {0, 0, 0};
                for (k = 0; k < 3; k++) {
                    const float *vn = pt->verts + (size_t)is->vmap[is->T[i * 3 + k]] * 8 + 3;
                    nv[0] += vn[0];
                    nv[1] += vn[1];
                    nv[2] += vn[2];
                }
                v3_sub(ab, is->P + is->T[i * 3 + 1] * 3, is->P + is->T[i * 3] * 3);
                v3_sub(ac, is->P + is->T[i * 3 + 2] * 3, is->P + is->T[i * 3] * 3);
                v3_cross(nn, ab, ac);
                turn += v3_dot(nn, nv) * is->sign;
            }
            if (turn < 0.0f)
                for (i = 0; i < is->nv; i++) is->UV[i * 2] = is->w - is->UV[i * 2];
        }
        is->kept = 1;
        u->kept++;
    }
}

/* The islands kept, packed into the atlas: the vertices' places and flags. 0 when out of memory or when the
   packing fails. */
static int glass_islands_pack(GlassUnwrap *u) {
    const int *first = u->first;
    uint16_t *uvq = u->uvq;
    uint8_t *flags = u->flags;
    float S = 0.0f;
    int i, t;
    u->list = malloc((size_t)(u->kept > 0 ? u->kept : 1) * sizeof(Island *));
    if (!u->list) return 0;
    for (t = 0, i = 0; t < u->nisl; t++)
        if (u->isl[t].kept) u->list[i++] = &u->isl[t];
    /* a glass drawn twice (the cockpit's mesh and the body's, its faces inside and outside): an island lying on a
       larger one (each vertex within 5 cm of it) takes its places from it, every layer showing the same water;
       the others packed */
    if (u->kept > 0) {
        int np = 0, j;
        qsort(u->list, (size_t)u->kept, sizeof(Island *), cmp_area);
        for (i = 0; i < u->kept; i++) {
            Island *is = u->list[i];
            for (j = 0; j < np && !is->of; j++)
                if (island_on(is, u->list[j])) is->of = u->list[j];
            if (is->of) {
                u->shared++;
                continue;
            }
            free(is->dt);
            free(is->dw);
            is->dt = 0;
            is->dw = 0;
            u->list[np++] = is;
        }
        u->kept = np;
    }
    if (u->kept > 0) {
        float sum = 0.0f;
        qsort(u->list, (size_t)u->kept, sizeof(Island *), cmp_height);
        for (i = 0; i < u->kept; i++) sum += (u->list[i]->w + 0.02f) * (u->list[i]->h + 0.02f);
        S = sqrtf(sum / 0.9f);
        for (i = 0; i < 400 && !pack_try(u->list, u->kept, S); i++) S *= 1.02f;
        if (i == 400) return 0;
        for (i = 0; i < u->kept; i++) {
            Island *is = u->list[i];
            int k;
            for (k = 0; k < is->nv; k++) {
                int v = first[is->part] + is->vmap[k];
                float u = (is->ox + is->UV[k * 2]) / S, w = (is->oy + is->UV[k * 2 + 1]) / S;
                int qu = (int)(clamp01(u) * 65534.0f + 0.5f), qv = (int)(clamp01(w) * 65534.0f + 0.5f);
                uvq[v * 2] = (uint16_t)qu;
                uvq[v * 2 + 1] = (uint16_t)qv;
                flags[v] = (uint8_t)(1 | (is->sign < 0.0f ? 2 : 0));
            }
        }
        /* the layers: their places from the island under them */
        for (t = 0; t < u->nisl; t++) {
            Island *is = &u->isl[t], *o = is->of;
            int k;
            if (!o) continue;
            for (k = 0; k < is->nv; k++) {
                int v = first[is->part] + is->vmap[k], m;
                const int *T = o->T + is->dt[k] * 3;
                float w[3], u = 0.0f, ww = 0.0f;
                w[1] = is->dw[k * 2];
                w[2] = is->dw[k * 2 + 1];
                w[0] = 1.0f - w[1] - w[2];
                for (m = 0; m < 3; m++) {
                    u += w[m] * (o->ox + o->UV[T[m] * 2]) / S;
                    ww += w[m] * (o->oy + o->UV[T[m] * 2 + 1]) / S;
                }
                uvq[v * 2] = (uint16_t)(int)(clamp01(u) * 65534.0f + 0.5f);
                uvq[v * 2 + 1] = (uint16_t)(int)(clamp01(ww) * 65534.0f + 0.5f);
                flags[v] = (uint8_t)(1 | 4 | (is->sign < 0.0f ? 2 : 0));
            }
        }
    }
    return 1;
}

/* The unwrap written to the cache (glass_cache_read reads it back). */
static void glass_cache_write(const GlassUnwrap *u, const char *path) {
    int n = u->n;
    uint16_t *uvq = u->uvq;
    uint8_t *flags = u->flags;
    char dir[PATH_CAP];
    FILE *f;
    snprintf(dir, sizeof(dir), "%s/rainglass", plat_cache_dir());
    plat_mkdir(plat_cache_dir());
    plat_mkdir(dir);
    f = fopen(path, "wb");
    if (f) {
        uint32_t head[4] = {0x314c4752u, (uint32_t)n, (uint32_t)u->kept, (uint32_t)u->shared};
        fwrite(head, sizeof(head), 1, f);
        fwrite(uvq, 4, (size_t)n, f);
        fwrite(flags, 1, (size_t)n, f);
        fclose(f);
    }
}

/* The corners of the atlas's triangles (a triangle whose three vertices are in it), the box, the areas. 0 when
   there is none or out of memory. */
static int glass_corners(RainGlassModel *g, const GlassUnwrap *u) {
    const RainGlassIn *in = u->in;
    const int *first = u->first;
    uint16_t *uvq = u->uvq;
    uint8_t *flags = u->flags;
    float uvarea = 0.0f;
    int p, t, i;
    int nc = 0;
    float a3 = 0.0f;
    for (p = 0; p < in->nparts; p++) {
        const RainGlassPart *pt = &in->parts[p];
        for (t = 0; t + 2 < pt->icount; t += 3)
            if (pt->idx[t] < pt->vcount && pt->idx[t + 1] < pt->vcount && pt->idx[t + 2] < pt->vcount &&
                ((flags[first[p] + pt->idx[t]] & flags[first[p] + pt->idx[t + 1]] & flags[first[p] + pt->idx[t + 2]] & 5) == 1))
                nc += 3;
    }
    if (nc <= 0) return 0;
    g->corner = malloc((size_t)nc * RG_CORNER * sizeof(float));
    if (!g->corner) return 0;
    for (i = 0; i < 3; i++) {
        g->lo[i] = 1e30f;
        g->hi[i] = -1e30f;
    }
    for (p = 0; p < in->nparts; p++) {
        const RainGlassPart *pt = &in->parts[p];
        for (t = 0; t + 2 < pt->icount; t += 3) {
            float uvt[3][2], ab[3], ac[3], nn[3];
            int k;
            if (!(pt->idx[t] < pt->vcount && pt->idx[t + 1] < pt->vcount && pt->idx[t + 2] < pt->vcount &&
                  ((flags[first[p] + pt->idx[t]] & flags[first[p] + pt->idx[t + 1]] & flags[first[p] + pt->idx[t + 2]] & 5) == 1)))
                continue;
            for (k = 0; k < 3; k++) {
                int v = pt->idx[t + k], gv = first[p] + v, m;
                float *o = g->corner + (size_t)g->ncorner * RG_CORNER;
                const float *src = pt->verts + (size_t)v * 8;
                float sg = (flags[gv] & 2) ? -1.0f : 1.0f, nl;
                o[0] = uvt[k][0] = (float)uvq[gv * 2] / 65534.0f;
                o[1] = uvt[k][1] = (float)uvq[gv * 2 + 1] / 65534.0f;
                for (m = 0; m < 3; m++) {
                    o[2 + m] = src[m];
                    o[5 + m] = src[3 + m] * sg;
                    if (src[m] < g->lo[m]) g->lo[m] = src[m];
                    if (src[m] > g->hi[m]) g->hi[m] = src[m];
                }
                nl = v3_len(o + 5);
                if (nl > 1e-6f)
                    for (m = 0; m < 3; m++) o[5 + m] /= nl;
                o[8] = in->expo ? (float)in->expo[(size_t)(pt->expo_first + v) * 2] / 127.0f : 1.0f;
                if (o[8] > 1.0f) o[8] = 1.0f;
                g->ncorner++;
            }
            v3_sub(ab, pt->verts + (size_t)pt->idx[t + 1] * 8, pt->verts + (size_t)pt->idx[t] * 8);
            v3_sub(ac, pt->verts + (size_t)pt->idx[t + 2] * 8, pt->verts + (size_t)pt->idx[t] * 8);
            v3_cross(nn, ab, ac);
            a3 += 0.5f * v3_len(nn);
            uvarea += 0.5f * fabsf((uvt[1][0] - uvt[0][0]) * (uvt[2][1] - uvt[0][1]) - (uvt[2][0] - uvt[0][0]) * (uvt[1][1] - uvt[0][1]));
        }
    }
    g->area = a3;
    g->s = a3 > 0.0f ? 1.5083317f * sqrtf(uvarea / a3) : 1.0f;
    g->kmean = uvarea > 0.0f ? sqrtf(a3 / uvarea) : 1.0f;
    return 1;
}

/* The vertices' places as a texture: 1024 a row, u and v on 16 bits (none: 65535). 0 when it cannot be made. */
static int glass_uv_texture(RainGlassModel *g, const GlassUnwrap *u) {
    int n = u->n;
    uint16_t *uvq = u->uvq;
    uint8_t *flags = u->flags;
    int i;
    int rows = (n + 1023) / 1024;
    uint8_t *rgba = calloc((size_t)rows * 1024, 4);
    GlTex tex;
    if (!rgba) return 0;
    for (i = 0; i < n; i++) {
        unsigned u = (flags[i] & 1) ? uvq[i * 2] : 0xFFFFu, v = (flags[i] & 1) ? uvq[i * 2 + 1] : 0xFFFFu;
        rgba[(size_t)i * 4] = (uint8_t)(u >> 8);
        rgba[(size_t)i * 4 + 1] = (uint8_t)(u & 255u);
        rgba[(size_t)i * 4 + 2] = (uint8_t)(v >> 8);
        rgba[(size_t)i * 4 + 3] = (uint8_t)(v & 255u);
    }
    tex = gfx_tex_rgba(rgba, 1024, rows, 0);
    free(rgba);
    if (!tex.tex || tex.w != 1024) {
        if (tex.tex) gfx_tex_free(tex.tex);
        return 0;
    }
    g->uv_tex = tex.tex;
    return 1;
}

/* The unwrap made when the cache has none: the islands of every part, flattened, packed, written to the cache. 0 when
   out of memory or when the packing fails. */
static int glass_unwrap(RainGlassModel *g, GlassUnwrap *u, const char *path) {
    float c[3];
    int i, p;
    for (i = 0; i < 3; i++) c[i] = 0.5f * (u->in->lo[i] + u->in->hi[i]);
    for (i = 0; i < u->n; i++) u->uvq[i * 2] = u->uvq[i * 2 + 1] = 0xFFFF;
    /* the islands: each part's triangles joined by their shared vertices */
    for (p = 0; p < u->in->nparts; p++) {
        if (!glass_part_islands(u, p)) return 0;
    }
    glass_islands_flatten(u, c);
    if (!glass_islands_pack(u)) return 0;
    g->islands = u->kept;
    glass_cache_write(u, path);
    return 1;
}

/* The islands' memory and the unwrap's arrays let go of. */
static void glass_unwrap_free(GlassUnwrap *u) {
    int t;
    for (t = 0; t < u->nisl; t++) {
        free(u->isl[t].P);
        free(u->isl[t].T);
        free(u->isl[t].UV);
        free(u->isl[t].vmap);
        free(u->isl[t].dt);
        free(u->isl[t].dw);
    }
    free(u->isl);
    free(u->list);
    free(u->uvq);
    free(u->flags);
}

/* The model's steps after its arrays: the unwrap read from the cache or made, the corners, the port's wiper, the
   places' texture. 0 when one fails. */
static int glass_model_build(RainGlassModel *g, GlassUnwrap *u, const char *path, int *from_cache) {
    *from_cache = glass_cache_read(g, u, path);
    if (!*from_cache && !glass_unwrap(g, u, path)) return 0;
    if (!glass_corners(g, u)) return 0;
    glass_wipers_deduce(g, u->in);
    return glass_uv_texture(g, u);
}

RainGlassModel *rainfx_glass_model(const RainGlassIn *in, int *first) {
    RainGlassModel *g;
    GlassUnwrap u;
    int p, n = 0, from_cache = 0, ok;
    uint64_t t0 = prof_now();
    char path[PATH_CAP], line[300];
    if (!in || in->nparts <= 0) return 0;
    for (p = 0; p < in->nparts; p++) {
        first[p] = n;
        n += in->parts[p].vcount;
    }
    if (n <= 0) return 0;
    memset(&u, 0, sizeof(u));
    u.in = in;
    u.first = first;
    u.n = n;
    g = calloc(1, sizeof(*g));
    u.uvq = malloc((size_t)n * 4);
    u.flags = calloc((size_t)n, 1);
    ok = g && u.uvq && u.flags;
    if (ok) {
        g->nverts = n;
        g->open = in->open;
        rg_cache_path(glass_key(in), path, sizeof(path));
        ok = glass_model_build(g, &u, path, &from_cache);
    }
    if (ok) {
        snprintf(line, sizeof(line), "rain on the cars: %s: the glass's unwrap %s (%d islands, %d more lying on them, %d left out; %.2f m2 of glass, "
                 "scale s %.3f, %.2f m an atlas, %d triangles; %.1f ms)", in->name ? in->name : "a car", from_cache ? "read from the cache" : "made",
                 g->islands, u.shared, u.left, (double)g->area, (double)g->s, (double)g->kmean, g->ncorner / 3, (double)(prof_now() - t0) * 1e-3);
        glview_log(line);
        if (g->nwp > 0) {
            WindscreenFrame f;
            const char *doubt = kept_screen_doubt(g, &f);
            screen_span_note(g, &f, kept_screen_frame(g, &f));
            snprintf(line, sizeof(line),
                     "rain on the cars: %s: the port's wiper from its windscreen: its arm %.2f m, its blade from "
                     "%.2f m; the pit crew's windscreen %s%s (%.2f m wide, %.2f m up its slope, %.2f m2)",
                     in->name ? in->name : "a car", (double)g->wp[0].r1, (double)g->wp[0].r0,
                     doubt ? "refused: " : "sure", doubt ? doubt : "", (double)g->crew_span[0],
                     (double)g->crew_span[1], (double)g->crew_span[2]);
            glview_log(line);
        } else if (!g->open) {
            const char *crew = g->crew_screen ? "the pit crew's windscreen measured on its steeper glass facing ahead"
                                              : "no windscreen beyond doubt for the pit crew either: ";
            snprintf(line, sizeof(line),
                     "rain on the cars: %s: no wiper from its glass (no windscreen within the wipers' rule); %s%s "
                     "(%.2f m wide, %.2f m up its slope, %.2f m2)",
                     in->name ? in->name : "a car", crew, g->crew_screen ? "" : g->crew_doubt ? g->crew_doubt : "?",
                     (double)g->crew_span[0], (double)g->crew_span[1], (double)g->crew_span[2]);
            glview_log(line);
        }
    }
    glass_unwrap_free(&u);
    if (ok) return g;
    if (g) {
        free(g->corner);
        free(g->wgrid);
        if (g->uv_tex) gfx_tex_free(g->uv_tex);
        free(g);
    }
    for (p = 0; p < in->nparts; p++) first[p] = -1;
    return 0;
}

unsigned rainfx_glass_uv_tex(const RainGlassModel *g) {
    return g ? g->uv_tex : 0;
}

void rainfx_glass_maps_free(RainGlassModel *g) {
    int k;
    if (!g || !g->maps_made) return;
    for (k = 0; k < 5; k++)
        if (g->maps.tex[k]) gfx_tex_free(g->maps.tex[k]);
    memset(&g->maps, 0, sizeof(g->maps));
    g->maps_made = 0;
}

static void glass_forget(RainGlassModel *g);

void rainfx_glass_free(RainGlassModel *g) {
    if (!g) return;
    glass_forget(g);
    rainfx_glass_maps_free(g);
    if (g->uv_tex) gfx_tex_free(g->uv_tex);
    free(g->corner);
    free(g->wgrid);
    free(g);
}

/* ---- the fixed maps (rainfx_glass_maps) ---- */

typedef struct RgTexel {
    float p[3], n[3], tu[3], expo, lift;
    int on; /* 1 drawn, 2 dilated */
} RgTexel;

/* The default lifted zone: the top middle of the glass on its front edge (its highest corners' forward most),
   radius 0.4 x its width. */
static float maps_lift_zone(const RainGlassModel *g, float lc[3]) {
    float lr, ztop = 1e30f, ytop;
    int i;
    ytop = g->hi[1] - 0.05f * (g->hi[1] - g->lo[1]);
    for (i = 0; i < g->ncorner; i++) {
        const float *c = g->corner + (size_t)i * RG_CORNER;
        if (c[3] >= ytop && c[4] < ztop) ztop = c[4];
    }
    lc[0] = 0.5f * (g->lo[0] + g->hi[0]);
    lc[1] = g->hi[1];
    lc[2] = ztop < 1e29f ? ztop : g->lo[2];
    lr = 0.4f * (g->hi[0] - g->lo[0]);
    if (lr < 0.05f) lr = 0.05f;
    return lr;
}

/* The triangles rasterised at the texels' centres. */
static void maps_rasterise(const RainGlassModel *g, RgTexel *tx, const float lc[3], float lr) {
    int N = RG_MAP, k, t, x, y;
    for (t = 0; t + 2 < g->ncorner; t += 3) {
        const float *c0 = g->corner + (size_t)t * RG_CORNER, *c1 = c0 + RG_CORNER, *c2 = c1 + RG_CORNER;
        float x0 = c0[0] * N, y0 = c0[1] * N, x1 = c1[0] * N, y1 = c1[1] * N, x2 = c2[0] * N, y2 = c2[1] * N;
        float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0), du1, dv1, du2, dv2, det, dp1[3], dp2[3], tu[3];
        int bx0, by0, bx1, by1;
        if (fabsf(area) < 1e-9f) continue;
        du1 = c1[0] - c0[0];
        dv1 = c1[1] - c0[1];
        du2 = c2[0] - c0[0];
        dv2 = c2[1] - c0[1];
        det = du1 * dv2 - du2 * dv1;
        v3_sub(dp1, c1 + 2, c0 + 2);
        v3_sub(dp2, c2 + 2, c0 + 2);
        for (k = 0; k < 3; k++) tu[k] = (dp1[k] * dv2 - dp2[k] * dv1) / det;
        bx0 = (int)floorf(fminf(x0, fminf(x1, x2)));
        by0 = (int)floorf(fminf(y0, fminf(y1, y2)));
        bx1 = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
        by1 = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
        if (bx0 < 0) bx0 = 0;
        if (by0 < 0) by0 = 0;
        if (bx1 > N - 1) bx1 = N - 1;
        if (by1 > N - 1) by1 = N - 1;
        for (y = by0; y <= by1; y++)
            for (x = bx0; x <= bx1; x++) {
                float px = (float)x + 0.5f, py = (float)y + 0.5f;
                float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area;
                float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area;
                float w2 = 1.0f - w0 - w1, nl, d[3];
                RgTexel *e = &tx[(size_t)y * N + x];
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
                for (k = 0; k < 3; k++) {
                    e->p[k] = w0 * c0[2 + k] + w1 * c1[2 + k] + w2 * c2[2 + k];
                    e->n[k] = w0 * c0[5 + k] + w1 * c1[5 + k] + w2 * c2[5 + k];
                    e->tu[k] = tu[k];
                }
                nl = v3_len(e->n);
                if (nl > 1e-6f)
                    for (k = 0; k < 3; k++) e->n[k] /= nl;
                e->expo = w0 * c0[8] + w1 * c1[8] + w2 * c2[8];
                v3_sub(d, e->p, lc);
                e->lift = 0.3f * (1.0f - clamp01(3.0f * v3_len(d) / lr - 2.0f));
                e->on = 1;
            }
    }
}

/* The edge: a chamfer distance (3-4) from the texels off the glass, in texels. */
static void maps_edge_distance(const RgTexel *tx, float *dist) {
    int N = RG_MAP, i, pass, x, y;
    for (i = 0; i < N * N; i++) dist[i] = tx[i].on ? 1e9f : 0.0f;
    for (pass = 0; pass < 2; pass++) {
        int ys = pass ? N - 1 : 0, ye = pass ? -1 : N, st = pass ? -1 : 1;
        for (y = ys; y != ye; y += st)
            for (x = pass ? N - 1 : 0; x != (pass ? -1 : N); x += st) {
                float *d = &dist[(size_t)y * N + x];
                int nx = x - st, ny = y - st;
                if (nx >= 0 && nx < N && *d > dist[(size_t)y * N + nx] + 3.0f) *d = dist[(size_t)y * N + nx] + 3.0f;
                if (ny >= 0 && ny < N) {
                    if (*d > dist[(size_t)ny * N + x] + 3.0f) *d = dist[(size_t)ny * N + x] + 3.0f;
                    if (nx >= 0 && nx < N && *d > dist[(size_t)ny * N + nx] + 4.0f) *d = dist[(size_t)ny * N + nx] + 4.0f;
                    if (x + st >= 0 && x + st < N && *d > dist[(size_t)ny * N + x + st] + 4.0f) *d = dist[(size_t)ny * N + x + st] + 4.0f;
                }
            }
    }
}

/* The dilation: two rings of texels off the islands take their drawn neighbours' mean. */
static void maps_dilate(RgTexel *tx) {
    int N = RG_MAP, i, pass, x, y, k;
    for (pass = 0; pass < 2; pass++) {
        for (y = 0; y < N; y++)
            for (x = 0; x < N; x++) {
                RgTexel *e = &tx[(size_t)y * N + x], sum;
                int cnt = 0, dy, dx;
                if (e->on) continue;
                memset(&sum, 0, sizeof(sum));
                for (dy = -1; dy <= 1; dy++)
                    for (dx = -1; dx <= 1; dx++) {
                        const RgTexel *q;
                        if ((!dx && !dy) || x + dx < 0 || y + dy < 0 || x + dx >= N || y + dy >= N) continue;
                        q = &tx[(size_t)(y + dy) * N + x + dx];
                        if (q->on != 1 && !(pass == 1 && q->on == 3)) continue;
                        for (k = 0; k < 3; k++) {
                            sum.p[k] += q->p[k];
                            sum.n[k] += q->n[k];
                            sum.tu[k] += q->tu[k];
                        }
                        sum.expo += q->expo;
                        sum.lift += q->lift;
                        cnt++;
                    }
                if (!cnt) continue;
                for (k = 0; k < 3; k++) {
                    e->p[k] = sum.p[k] / cnt;
                    e->n[k] = sum.n[k] / cnt;
                    e->tu[k] = sum.tu[k] / cnt;
                }
                e->expo = sum.expo / cnt;
                e->lift = sum.lift / cnt;
                e->on = pass == 0 ? 3 : 2;
            }
        for (i = 0; i < N * N; i++)
            if (tx[i].on == 3 && pass == 1) tx[i].on = 2;
    }
}

/* The five maps' texels: the place (high and low bytes, in the box lo..hi) and drawn, the exposure, the normal and
   the edge, the direction of u and the stretch, the open flag and the lift. The drawn texels' exposure summed into
   esum, counted in en. */
static void maps_texels(const RainGlassModel *g, const RgTexel *tx, const float *dist, uint8_t *buf[5],
                        const float lo[3], const float hi[3], double *esum, int *en) {
    int N = RG_MAP, i, k;
    for (i = 0; i < N * N; i++) {
        const RgTexel *e = &tx[i];
        uint8_t *a0 = buf[0] + (size_t)i * 4, *a1 = buf[1] + (size_t)i * 4, *a2 = buf[2] + (size_t)i * 4, *a3 = buf[3] + (size_t)i * 4,
                *a4 = buf[4] + (size_t)i * 4;
        float tl = v3_len(e->tu);
        memset(a0, 0, 4);
        memset(a1, 0, 4);
        memset(a2, 0, 4);
        memset(a3, 0, 4);
        memset(a4, 0, 4);
        if (!e->on) continue;
        if (e->on == 1) {
            *esum += e->expo;
            (*en)++;
        }
        for (k = 0; k < 3; k++) {
            unsigned q = (unsigned)(clamp01((e->p[k] - lo[k]) / (hi[k] - lo[k])) * 65535.0f + 0.5f);
            a0[k] = (uint8_t)(q >> 8);
            a1[k] = (uint8_t)(q & 255u);
            a2[k] = (uint8_t)(clamp01(e->n[k] * 0.5f + 0.5f) * 255.0f + 0.5f);
            a3[k] = (uint8_t)(clamp01((tl > 1e-9f ? e->tu[k] / tl : 0.0f) * 0.5f + 0.5f) * 255.0f + 0.5f);
        }
        a0[3] = e->on == 1 ? 255 : 0;
        a1[3] = (uint8_t)(clamp01(e->expo) * 255.0f + 0.5f);
        a2[3] = (uint8_t)(clamp01(1.0f - dist[i] / (3.0f * RG_EDGE)) * 255.0f + 0.5f);
        a3[3] = (uint8_t)(clamp01(tl / (2.0f * g->kmean)) * 255.0f + 0.5f);
        a4[0] = g->open ? 255 : 0;
        a4[1] = (uint8_t)(clamp01(0.5f + 0.5f * e->lift) * 255.0f + 0.5f);
        /* B: none (the backend now tests each wiper at the place itself, as it is each frame) */
        a4[2] = 0;
        a4[3] = 0;
    }
}

/* The five maps made textures. 0 when one cannot be made (none kept then). */
static int maps_textures(RainGlassModel *g, uint8_t *buf[5]) {
    int N = RG_MAP, k, ok = 1;
    memset(&g->maps, 0, sizeof(g->maps));
    for (k = 0; k < 5 && ok; k++) {
        GlTex tt = gfx_tex_rgba(buf[k], N, N, 0);
        g->maps.tex[k] = tt.tex;
        if (!tt.tex || tt.w != N) ok = 0;
    }
    if (!ok) {
        for (k = 0; k < 5; k++)
            if (g->maps.tex[k]) gfx_tex_free(g->maps.tex[k]);
        memset(&g->maps, 0, sizeof(g->maps));
        return 0;
    }
    return 1;
}

int rainfx_glass_maps(RainGlassModel *g, RainGlassMaps *out) {
    RgTexel *tx;
    float *dist, pad = 0.01f, lo[3], hi[3], lc[3] = {0, 0, 0}, lr;
    uint8_t *buf[5];
    int k, ok, N = RG_MAP, en = 0;
    uint64_t t0 = prof_now();
    char line[200];
    double esum = 0.0;
    if (!g || !out) return 0;
    if (g->maps_made) {
        *out = g->maps;
        return 1;
    }
    tx = calloc((size_t)N * N, sizeof(RgTexel));
    dist = malloc((size_t)N * N * sizeof(float));
    for (k = 0; k < 5; k++) buf[k] = malloc((size_t)N * N * 4);
    ok = tx && dist && buf[0] && buf[1] && buf[2] && buf[3] && buf[4];
    if (ok) {
        for (k = 0; k < 3; k++) {
            lo[k] = g->lo[k] - pad;
            hi[k] = g->hi[k] + pad;
        }
        lr = maps_lift_zone(g, lc);
        maps_rasterise(g, tx, lc, lr);
        maps_edge_distance(tx, dist);
        maps_dilate(tx);
        maps_texels(g, tx, dist, buf, lo, hi, &esum, &en);
        ok = maps_textures(g, buf);
    }
    if (ok) {
        memcpy(g->maps.lo, lo, sizeof(lo));
        memcpy(g->maps.hi, hi, sizeof(hi));
        g->maps.s = g->s;
        g->maps.kmean = g->kmean;
        g->maps.area = g->area;
        memcpy(g->maps.lift, lc, sizeof(lc));
        g->maps.lift[3] = lr;
        g->maps.open = g->open;
        g->maps.expo = en > 0 ? (float)(esum / en) : 0.0f;
        g->maps_made = 1;
        *out = g->maps;
        snprintf(line, sizeof(line), "rain on the cars: the windscreen's fixed maps made (%d x %d, %d triangles, %.1f ms)", N, N, g->ncorner / 3,
                 (double)(prof_now() - t0) * 1e-3);
        glview_log(line);
    }
    free(tx);
    free(dist);
    for (k = 0; k < 5; k++) free(buf[k]);
    return ok;
}

/* ---- the windscreen's water each frame (rainfx.h rainfx_glass_frame) ---- */

#define RG_PLACES 40960
#define RG_SPRAY 1024

static struct {
    int id;                    /* the active car's draw id */
    RainGlassModel *seen;      /* its unwrap as spin.c drew it, at frame seen_frame */
    float pos[3], rot[9];
    unsigned seen_frame;
    RainGlassModel *g;         /* the glass whose maps are made */
    RainGlassMaps maps;
    RainGlassModel *failed;    /* its maps could not be made: not tried again */
    unsigned frame;
    int live, inside;
    float tm[4];               /* the timers' fractions */
    float dry;                 /* seconds without rain nor wetness */
    int kin;                   /* its kinematics known */
    float kpos[3], vel[3], vprev[3], acc[3];
    float phase, mouth[3];
    int have_mouth;
    uint32_t rng;
    int ring;
    float spray[RG_SPRAY * 8];
    float own[2 * RAIN_WIPERS]; /* its model's own wipers' angles (rainfx_wipers_now), when own_ok */
    int own_ok;
    float wang[RAIN_WIPERS];   /* its wipers' angles at the last frame */
    int wseen;
} G = {.dry = 1e9f, .rng = 0x9E3779B9u};

static void glass_forget(RainGlassModel *g) {
    if (G.seen == g) G.seen = 0;
    if (G.failed == g) G.failed = 0;
    if (G.g == g) {
        G.g = 0;
        G.live = 0;
        /* (the backend lets its pictures go at the next frame: no glass given) */
    }
}

static uint32_t rg_rand(void) {
    G.rng ^= G.rng << 13;
    G.rng ^= G.rng >> 17;
    G.rng ^= G.rng << 5;
    return G.rng;
}

static float rg_unit(void) {
    return (float)(rg_rand() >> 8) * (1.0f / 16777216.0f);
}

void rainfx_glass_seen(int id, RainGlassModel *g, const float pos[3], const float rot[9], const float *own) {
    if (!g || id != G.id || !pos || !rot) return;
    G.seen = g;
    memcpy(G.pos, pos, sizeof(G.pos));
    memcpy(G.rot, rot, sizeof(G.rot));
    G.seen_frame = G.frame;
    G.own_ok = own != 0;
    if (own) memcpy(G.own, own, sizeof(G.own));
}

/* ---- the wipers' motion (rainfx.h; ~Rain Wipers) ---- */

#define RG_WSLOTS 136 /* the draw ids -2 .. 133 */

static struct {
    double clock;   /* the sky's clock it was moved to */
    float phase;    /* in its cycle (0 parked) */
    float parked;   /* how long it has stood parked (s) */
    float wait;     /* the start's delay left (s) */
    int started;
    double run;     /* the cycles run since it started (a delayed blade's phase) */
} g_ws[RG_WSLOTS];

static void glass_wipers_save(RainGlassModel *g) {
    if (g->dsaved) return;
    memcpy(g->dwp, g->wp, sizeof(g->dwp));
    g->dnwp = g->nwp;
    g->dsaved = 1;
}

void rainfx_glass_set_wipers(RainGlassModel *g, const RainWiper *w, int n, float period) {
    int k;
    if (!g || !w || n <= 0) return;
    if (n > RAIN_WIPERS) n = RAIN_WIPERS;
    glass_wipers_save(g);
    memcpy(g->wp, w, sizeof(RainWiper) * (size_t)n);
    g->nwp = n;
    /* own: one of them the game's (its angles the model's) */
    g->own = 0;
    for (k = 0; k < n; k++) g->own |= w[k].law == 1;
    g->fperiod = period > 0.0f ? period : 0.0f;
}

void rainfx_glass_reset_wipers(RainGlassModel *g) {
    if (!g || !g->dsaved) return;
    memcpy(g->wp, g->dwp, sizeof(g->wp));
    g->nwp = g->dnwp;
    g->own = 0;
    g->fperiod = 0.0f;
}

int rainfx_glass_windscreen(const RainGlassModel *g, float frame[12], float span[4], float *h, int n) {
    int i, j;
    WindscreenFrame f;
    if (!g || !g->wgrid || n < 2) return 0;
    /* (the wipers' windscreen too only beyond doubt) */
    if (kept_screen_doubt(g, &f)) return 0;
    memcpy(frame, g->wc, sizeof(g->wc));
    memcpy(frame + 3, g->wx, sizeof(g->wx));
    memcpy(frame + 6, g->wu, sizeof(g->wu));
    memcpy(frame + 9, g->wn, sizeof(g->wn));
    /* the glass's own extent: the grid's margins taken off (windscreen_heights) */
    span[0] = g->wg0[0] + 0.05f;
    span[1] = g->wg1[0] - 0.05f;
    span[2] = g->wg0[1] + 0.08f;
    span[3] = g->wg1[1] - 0.02f;
    for (j = 0; j < n; j++) {
        for (i = 0; i < n; i++) {
            float x = span[0] + (span[1] - span[0]) * (float)i / (float)(n - 1);
            float u = span[2] + (span[3] - span[2]) * (float)j / (float)(n - 1);
            h[j * n + i] = wiper_height(g, x, u);
        }
    }
    return 1;
}

int rainfx_glass_deduced(const RainGlassModel *g, RainWiper out[RAIN_WIPERS]) {
    const RainWiper *w = g && g->dsaved ? g->dwp : g ? g->wp : 0;
    int n = !g ? 0 : g->dsaved ? g->dnwp : g->own ? 0 : g->nwp;
    if (n <= 0) return 0;
    if (n > RAIN_WIPERS) n = RAIN_WIPERS;
    memcpy(out, w, sizeof(RainWiper) * (size_t)n);
    return n;
}

int rainfx_glass_wipers(const RainGlassModel *g, RainWiper out[RAIN_WIPERS]) {
    if (!g || g->nwp <= 0 || !port_on(PORT_RAIN_WIPERS) || !port_on(PORT_RAIN_WINDSCREEN)) return 0;
    memcpy(out, g->wp, sizeof(RainWiper) * (size_t)g->nwp);
    return g->nwp;
}

int rainfx_glass_nearest(const RainGlassModel *g, const float p[3], float q[3]) {
    float best = 1e30f;
    int t, k, hit = 0;
    if (!g || !g->corner) return 0;
    for (t = 0; t + 2 < g->ncorner; t += 3) {
        const float *a = g->corner + (size_t)t * RG_CORNER + 2, *b = a + RG_CORNER, *c = b + RG_CORNER;
        float wb, wc, d = tri_closest(p, a, b, c, &wb, &wc);
        if (d < best) {
            best = d;
            for (k = 0; k < 3; k++) q[k] = a[k] + (b[k] - a[k]) * wb + (c[k] - a[k]) * wc;
            hit = 1;
        }
    }
    return hit;
}

int rainfx_wipers_now(int id, const RainGlassModel *g, const float *own, RainWiperNow out[RAIN_WIPERS]) {
    const RainFxNow *w = rainfx_now();
    int k, slot = id + 2;
    float T, dt, share;
    if (!g || g->nwp <= 0 || !port_on(PORT_RAIN_WIPERS) || !port_on(PORT_RAIN_WINDSCREEN)) return 0;
    if (g->own) {
        int port = 0;
        /* the game's: as it turns them, from their first angle to their second at an even speed and back */
        for (k = 0; k < g->nwp; k++) {
            const RainWiper *wp = &g->wp[k];
            float a = own ? own[k * 2] - wp->a0 : 0.0f, f;
            if (wp->law != 1) {
                port = 1;
                continue;
            }
            a = a < 0.0f ? 0.0f : a > wp->sweep ? wp->sweep : a;
            f = wp->sweep > 0.0f ? a / wp->sweep : 0.0f;
            out[k].angle = a;
            out[k].phase = own && own[k * 2 + 1] > 0.5f ? 1.0f - 0.5f * f : 0.5f * f;
            out[k].period = wp->rate > 0.0f ? 2.0f * wp->sweep / wp->rate : 0.0f;
            out[k].parked = 0.0f;
        }
        if (!port) return g->nwp;
    }
    if (slot < 0 || slot >= RG_WSLOTS) return 0;
    T = g->fperiod > 0.0f ? g->fperiod : w->wipe_period > 0.0f ? w->wipe_period : 2.0f;
    /* each car's own share of a cycle before it starts (the port's: the field's wipers out of step) */
    share = (float)(slot + 1) * 0.61803399f;
    share -= floorf(share);
    if (!g_ws[slot].started || w->clock < g_ws[slot].clock) {
        g_ws[slot].started = 1;
        g_ws[slot].clock = w->clock;
        g_ws[slot].phase = 0.0f;
        g_ws[slot].parked = 1e4f;
        g_ws[slot].wait = share * T;
        g_ws[slot].run = 0.0;
    }
    dt = (float)(w->clock - g_ws[slot].clock);
    dt = dt < 0.0f ? 0.0f : dt > 0.25f ? 0.25f : dt;
    g_ws[slot].clock = w->clock;
    if (dt > 0.0f) {
        if (w->wipe) {
            if (g_ws[slot].phase <= 0.0f && g_ws[slot].wait > 0.0f) {
                g_ws[slot].wait -= dt;
                g_ws[slot].parked += dt;
            } else {
                g_ws[slot].phase += dt / T;
                g_ws[slot].phase -= floorf(g_ws[slot].phase);
                g_ws[slot].parked = 0.0f;
                g_ws[slot].run += (double)(dt / T);
            }
        } else {
            /* off: the cycle finished, then parked */
            g_ws[slot].wait = share * T;
            if (g_ws[slot].phase > 0.0f) {
                g_ws[slot].phase += dt / T;
                g_ws[slot].run += (double)(dt / T);
                if (g_ws[slot].phase >= 1.0f) g_ws[slot].phase = 0.0f;
                g_ws[slot].parked = 0.0f;
            } else {
                g_ws[slot].parked += dt;
                g_ws[slot].run = 0.0;
            }
        }
    }
    for (k = 0; k < g->nwp; k++) {
        float ph = g_ws[slot].phase;
        if (g->wp[k].law == 1) continue;
        /* a blade of a wiper file behind the others (Delay=): its own phase, parked until its wait has run */
        if (g->wp[k].delay > 0.0f && ph > 0.0f) {
            double r = g_ws[slot].run - (double)(g->wp[k].delay / T);
            ph = r <= 0.0 ? 0.0f : (float)(r - floor(r));
        }
        out[k].angle = g->wp[k].sweep * 0.5f * (1.0f - cosf(6.2831853f * ph));
        out[k].phase = ph;
        out[k].period = T;
        out[k].parked = ph > 0.0f ? 0.0f : g_ws[slot].parked;
    }
    return g->nwp;
}

/* A box along stations (4 corners each, from v0): its sides between each two, its ends closed. */
static int box_faces(uint16_t *idx, int ni, int icap, int v0, int stations) {
    int s, f;
    for (s = 0; s + 1 < stations; s++)
        for (f = 0; f < 4; f++) {
            int a = v0 + s * 4 + f, b = v0 + s * 4 + (f + 1) % 4;
            if (ni + 6 > icap) return ni;
            idx[ni++] = (uint16_t)a;
            idx[ni++] = (uint16_t)b;
            idx[ni++] = (uint16_t)(b + 4);
            idx[ni++] = (uint16_t)a;
            idx[ni++] = (uint16_t)(b + 4);
            idx[ni++] = (uint16_t)(a + 4);
        }
    for (s = 0; s < 2; s++) {
        int e = v0 + (s ? (stations - 1) * 4 : 0);
        if (ni + 6 > icap) return ni;
        idx[ni++] = (uint16_t)e;
        idx[ni++] = (uint16_t)(e + 1);
        idx[ni++] = (uint16_t)(e + 2);
        idx[ni++] = (uint16_t)e;
        idx[ni++] = (uint16_t)(e + 2);
        idx[ni++] = (uint16_t)(e + 3);
    }
    return ni;
}

int rainfx_wipers_mesh(const RainGlassModel *g, const RainWiperNow *now, float *xyz, int cap, uint16_t *idx, int icap) {
    int k, i, j, nv = 0, ni = 0;
    if (!g || !g->wgrid || !now) return 0;
    for (k = 0; k < g->nwp; k++) {
        const RainWiper *w = &g->wp[k];
        float z0[3], dir[3], side[3], ca = cosf(now[k].angle), sa = sinf(now[k].angle);
        /* the game's are the model's own pieces, drawn with it */
        if (w->law == 1) continue;
        /* the blade (9 stations along the glass, 18 mm wide, 14 mm high) and the arm (from the pivot to the blade's
           middle, 2 cm over the glass, 14 mm wide, 12 mm high) */
        static const int stations[2] = {9, 2};
        v3_cross(z0, w->axis, w->ref);
        for (i = 0; i < 3; i++) dir[i] = ca * w->ref[i] + sa * z0[i];
        v3_cross(side, w->flat ? w->axis : g->wn, dir);
        v3_unit(side, 1e-9f);
        for (j = 0; j < 2; j++) {
            int v0 = nv, st = stations[j];
            if (nv + st * 4 > cap) return ni;
            for (i = 0; i < st; i++) {
                float r = j == 0 ? w->r0 + (w->r1 - w->r0) * (float)i / (float)(st - 1) : (i == 0 ? 0.0f : 0.5f * (w->r0 + w->r1));
                float q[3], d[3], x, u, h, base[3], hw = j == 0 ? 0.009f : 0.007f, lo = j == 0 ? 0.0015f : 0.016f, hi = j == 0 ? 0.0155f : 0.028f;
                int c, m;
                for (m = 0; m < 3; m++) q[m] = w->pivot[m] + dir[m] * r;
                if (w->flat) {
                    /* its own glass (a wiper file's): on the plane across its axis through its pivot, either side */
                    memcpy(base, q, sizeof(base));
                    lo = -hi;
                } else {
                    v3_sub(d, q, g->wc);
                    x = v3_dot(d, g->wx);
                    u = v3_dot(d, g->wu);
                    h = wiper_height(g, x, u);
                    for (m = 0; m < 3; m++) base[m] = g->wc[m] + g->wx[m] * x + g->wu[m] * u + g->wn[m] * h;
                }
                for (c = 0; c < 4; c++) {
                    float sd = (c == 0 || c == 3) ? -hw : hw, up = c < 2 ? lo : hi;
                    for (m = 0; m < 3; m++) xyz[(size_t)nv * 3 + m] = base[m] + side[m] * sd + (w->flat ? w->axis[m] : g->wn[m]) * up;
                    nv++;
                }
            }
            ni = box_faces(idx, ni, icap, v0, st);
        }
    }
    return ni;
}

int rainfx_glass_on(int id, const RainGlassModel *g) {
    return G.live && g && id == G.id && g == G.g;
}

int rainfx_glass_cabin(void) {
    return G.live && G.inside && !G.maps.open;
}

int rainfx_glass_closed(int id) {
    return G.live && G.id == id ? !G.maps.open : -1;
}

/* world -> car (the rows are the car's axes) */
static void to_car(const float *rot, const float *w, float *c) {
    int k;
    for (k = 0; k < 3; k++) c[k] = rot[k * 3] * w[0] + rot[k * 3 + 1] * w[1] + rot[k * 3 + 2] * w[2];
}

int rainfx_glass_cabin_holds(const float p[3]) {
    float d[3], c[3];
    int k;
    if (!rainfx_glass_cabin()) return 0;
    for (k = 0; k < 3; k++) d[k] = p[k] - G.pos[k];
    to_car(G.rot, d, c);
    return c[0] > G.maps.lo[0] && c[0] < G.maps.hi[0] && c[2] > G.maps.lo[2] && c[2] < G.maps.hi[2] && c[1] < G.maps.hi[1] &&
           c[1] > G.maps.lo[1] - 0.3f;
}

/* The car's glass model this frame: the one seen lately (its maps made once, *reset then); none when it is not seen,
   when the glass has been dry a minute or its maps failed (the backend's glass then let go of). */
static RainGlassModel *glass_frame_model(int id, int inside, const RainFxNow *w, int *reset) {
    GfxRainGlass gg;
    RainGlassModel *g;
    float dt = w->dt;
    G.frame++;
    G.inside = inside;
    if (id != G.id) {
        G.id = id;
        G.seen = 0;
    }
    g = G.seen && G.seen_frame + 2 >= G.frame ? G.seen : 0;
    G.dry = (w->I > 0.0f || w->W > 0.0f) ? 0.0f : G.dry + dt;
    if (g != G.g || G.dry > 60.0f || !g) {
        if (G.g) rainfx_glass_maps_free(G.g);
        G.g = 0;
    }
    if (!g || G.dry > 60.0f || g == G.failed) {
        if (G.live) {
            memset(&gg, 0, sizeof(gg));
            gfx_rain_glass(&gg);
            G.live = 0;
        }
        return 0;
    }
    if (!G.g) {
        if (!rainfx_glass_maps(g, &G.maps)) {
            G.failed = g;
            return 0;
        }
        G.g = g;
        *reset = 1;
        G.kin = 0;
        G.have_mouth = 0;
        memset(G.tm, 0, sizeof(G.tm));
    }
    return g;
}

/* The car's velocity and accelerations from its places (world), smoothed. */
static void glass_kinematics(float dt) {
    int k;
    if (dt > 0.0f) {
        if (G.kin) {
            float kv = 1.0f - expf(-dt / 0.05f), ka = 1.0f - expf(-dt / 0.15f);
            for (k = 0; k < 3; k++) {
                float vn = (G.pos[k] - G.kpos[k]) / dt;
                G.vprev[k] = G.vel[k];
                G.vel[k] += (vn - G.vel[k]) * kv;
                G.acc[k] += ((G.vel[k] - G.vprev[k]) / dt - G.acc[k]) * ka;
            }
            /* a jump (a replay's seek, a reset to the pits): measured anew */
            if (sqrtf(G.vel[0] * G.vel[0] + G.vel[1] * G.vel[1] + G.vel[2] * G.vel[2]) > 150.0f) G.kin = 0;
        }
        if (!G.kin) {
            memset(G.vel, 0, sizeof(G.vel));
            memset(G.acc, 0, sizeof(G.acc));
            G.kin = 1;
        }
        memcpy(G.kpos, G.pos, sizeof(G.kpos));
    }
}

/* The emission: the drops landing on the glass this frame, from the rain's intensity, the glass's exposure under the
   open sky and the car's speed v through the falling rain. */
static void glass_frame_emission(GfxRainGlass *gg, const RainFxNow *w, float v, float open) {
    float dt = w->dt, c, Eg, A, ratio, n, la;
    int emit;
    c = w->I * 5.0f;
    c = c < 0.0f ? 0.0f : c > 1.0f ? 1.0f : c;
    Eg = 2.0f * G.maps.expo * open;
    Eg = Eg > 1.0f ? 1.0f : Eg;
    A = 2.0f * c / (c + 1.0f) * Eg;
    ratio = sqrtf(w->fall * w->fall + v * v) / w->fall;
    if (ratio < A) ratio = A;
    n = ceilf((22500.0f + 45000.0f * A) * dt * (ratio > 1.0f ? 1.0f : ratio) / (gg->s * gg->s));
    la = 120.0f * dt;
    n *= la > 1.0f ? 1.0f : la;
    emit = n < 1.0f ? (rg_unit() < n ? 1 : 0) : (int)n;
    if (w->I <= 0.0f) emit = 0;
    gg->emit = emit > RG_PLACES ? RG_PLACES : emit;
    gg->ring = G.ring;
    G.ring = (G.ring + gg->emit) % RG_PLACES;
    gg->A = A;
    gg->p_land = w->q * Eg;
    gg->p_speed = (ratio - 1.0f) / ratio;
    gg->p_fresh = 1.111f - 0.02f * v;
    gg->p_fresh = gg->p_fresh < 0.0f ? 0.0f : gg->p_fresh > 1.0f ? 1.0f : gg->p_fresh;
    gg->budget = (0.4f + 0.6f * (w->I > 1.0f ? 1.0f : w->I)) * 40000.0f;
}

/* The spray of the car ahead, and the share of the glass's box it covers. */
static void glass_frame_spray(GfxRainGlass *gg) {
    int k;
    gg->nspray = splash_spray_near(G.pos, G.rot, G.vel, G.maps.lo, G.maps.hi, G.spray, RG_SPRAY);
    gg->spray = G.spray;
    {
        float box = (G.maps.hi[0] - G.maps.lo[0]) * (G.maps.hi[2] - G.maps.lo[2]), st = 0.0f;
        for (k = 0; k < gg->nspray; k++) {
            float r = G.spray[k * 8 + 3], sh = 3.14159265f * r * r / (box > 0.01f ? box : 0.01f);
            st += G.spray[k * 8 + 7] * (sh > 1.0f ? 1.0f : sh);
        }
        gg->up[3] = st > 1.0f ? 1.0f : st;
    }
}

/* The breath (~Rain Breath Fog): the mouth 0.1 m ahead of the eye (the car's -z ahead), from the cockpit. */
static void glass_frame_breath(GfxRainGlass *gg, int inside, const float eye[3], float v, float dt) {
    int k;
    if (inside && eye) {
        float d[3];
        for (k = 0; k < 3; k++) d[k] = eye[k] - G.pos[k];
        to_car(G.rot, d, G.mouth);
        G.mouth[2] -= 0.1f;
        G.have_mouth = 1;
    }
    if (G.have_mouth && port_on(PORT_RAIN_BREATH_FOG)) {
        const float b = 0.5f;
        float ex, sp = 2.0f - 0.18f * v;
        G.phase += dt * (3.14159265f * b + 1.5707963f * (1.0f - b));
        G.phase = fmodf(G.phase, 6.2831853f);
        ex = sinf(G.phase);
        ex = 0.2f * (ex > 0.0f ? ex : 0.0f);
        memcpy(gg->mouth, G.mouth, sizeof(G.mouth));
        gg->mouth[3] = ex * (sp < 0.0f ? 0.0f : sp > 1.0f ? 1.0f : sp);
    }
}

void rainfx_wiper_line(const RainWiper *w, float line[4]) {
    line[0] = w->arm > 0.0f ? w->lead : w->off;
    line[1] = w->arm;
    line[2] = w->turn[0];
    line[3] = w->turn[1];
}

/* The wipers (~Rain Wipers): each its sweep's frame, its angle at the last frame and now (the backend wipes the whole
   sector between them: no blade's place skipped however far it turned). */
static void glass_frame_wipers(GfxRainGlass *gg, const RainGlassModel *g, int reset) {
    int k;
    RainWiper wp[RAIN_WIPERS];
    RainWiperNow wn[RAIN_WIPERS];
    int nw = rainfx_glass_wipers(g, wp), nn = nw > 0 ? rainfx_wipers_now(G.id, g, G.own_ok ? G.own : 0, wn) : 0;
    if (nn < nw) nw = nn;
    for (k = 0; k < nw; k++) {
        float *b = &gg->wipe[k][0][0];
        memcpy(b, wp[k].pivot, 3 * sizeof(float));
        b[3] = wp[k].r0;
        memcpy(b + 4, wp[k].axis, 3 * sizeof(float));
        b[7] = wp[k].r1;
        memcpy(b + 8, wp[k].ref, 3 * sizeof(float));
        b[11] = wp[k].sweep;
        b[12] = reset || !G.wseen ? wn[k].angle : G.wang[k];
        b[13] = wn[k].angle;
        b[14] = wp[k].half;
        b[15] = wp[k].tol;
        rainfx_wiper_line(&wp[k], gg->wipe_line[k]);
        if (fabsf(b[13] - b[12]) > 1e-6f) gg->wipe_moving = 1;
        G.wang[k] = wn[k].angle;
    }
    G.wseen = nw > 0;
    gg->nwipe = nw;
}

void rainfx_glass_frame(int id, int inside, const float eye[3]) {
    const RainFxNow *w = rainfx_now();
    GfxRainGlass gg;
    RainGlassModel *g;
    float dt = w->dt, vc[3], ac[3], air[3], down[3] = {0.0f, -1.0f, 0.0f}, gc[3], rv[3], v, open;
    int k, reset = 0;
    static const float rate[4] = {40.0f, 5.0f, 2.5f, 0.5f};
    if (!port_on(PORT_RAIN_WINDSCREEN) || !port_on(PORT_RAIN_CAR_WET) || !gfx_rain_able()) return;
    g = glass_frame_model(id, inside, w, &reset);
    if (!g) return;
    glass_kinematics(dt);
    to_car(G.rot, G.vel, vc);
    to_car(G.rot, G.acc, ac);
    to_car(G.rot, down, gc);
    v = sqrtf(vc[0] * vc[0] + vc[1] * vc[1] + vc[2] * vc[2]);
    for (k = 0; k < 3; k++) air[k] = -vc[k];
    memset(&gg, 0, sizeof(gg));
    for (k = 0; k < 5; k++) gg.maps[k] = G.maps.tex[k];
    gg.reset = reset;
    gg.s = G.maps.s;
    gg.kmean = G.maps.kmean;
    gg.dt = dt;
    gg.t = (float)fmod(w->clock, 1000.0);
    for (k = 0; k < 4; k++) {
        G.tm[k] += dt * rate[k];
        gg.steps[k] = floorf(G.tm[k]);
        G.tm[k] -= gg.steps[k];
    }
    gg.I = w->I;
    gg.W = w->W;
    gg.D = w->D;
    gg.q = w->q;
    memcpy(gg.lo, G.maps.lo, sizeof(gg.lo));
    memcpy(gg.hi, G.maps.hi, sizeof(gg.hi));
    /* the open sky over the car (~Rain Shelter's map at its top) */
    {
        float top[3];
        for (k = 0; k < 3; k++) top[k] = G.pos[k] + G.rot[3 + k] * G.maps.hi[1];
        open = water_open(top[0], top[1], top[2]);
    }
    gg.open = open;
    gg.open_cockpit = G.maps.open && port_on(PORT_RAIN_CAR_DRIPS);
    glass_frame_emission(&gg, w, v, open);
    /* the rain's way against the car (world: falling, the car's velocity taken off), in the car's frame */
    {
        float rw[3] = {-G.vel[0], -w->fall - G.vel[1], -G.vel[2]}, l;
        to_car(G.rot, rw, rv);
        l = sqrtf(rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]);
        for (k = 0; k < 3; k++) gg.rain[k] = l > 1e-4f ? rv[k] / l : (k == 1 ? -1.0f : 0.0f);
        gg.rain[3] = w->fall;
    }
    /* the force on the water (g): the gravity, 0.8 of the car's accelerations against it, the air */
    for (k = 0; k < 3; k++) gg.force[k] = gc[k] - 0.8f * ac[k] / 9.81f + 0.0005f * air[k] * v;
    memcpy(gg.air, air, sizeof(air));
    gg.air[3] = v;
    gg.up[1] = 1.0f;
    glass_frame_spray(&gg);
    glass_frame_breath(&gg, inside, eye, v, dt);
    glass_frame_wipers(&gg, g, reset);
    gg.seed = (float)(rg_rand() & 0xFFFFFFu);
    gfx_rain_glass(&gg);
    G.live = 1;
    /* ~Rain Car Drips: the drops that reached an open edge of the glass (the backend's list, read back a few frames
       later) go on as the cars' 3D drops (the spec's 12.1, step 7) */
    if (G.maps.open && dt > 0.0f) {
        float esc[64 * 8];
        int ne = gfx_rain_glass_escaped(esc, 64);
        if (ne > 0) rainfx_drips_glass(G.id, G.pos, G.rot, G.vel, esc, ne);
    }
}