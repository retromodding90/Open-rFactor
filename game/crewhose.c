/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuel hose of the animated pit crew (crew.h): its setup, its shape stepped and placed at each frame, the port's
   own measures of a rubber hose. */
#include "crewhose.h"

#include "vec3.h"

#include <math.h>
#include <string.h>

/* The port's own measures of a rubber fuel hose (no game rule: the game has no pit crew of its own). */
#define HOSE_GRAVITY 9.81f /* m/s2 */
#define HOSE_DAMP 0.015f   /* of a point's speed lost each step: a swing halves in about 0.4 s */
#define HOSE_STIFF 0.08f   /* how far a step brings each point's two neighbours towards a straight line's distance */
#define HOSE_BEND_R 0.15f  /* m: the smallest radius the hose's middle line bends to */
#define HOSE_GRIP 0.5f     /* of a point's speed along the ground lost each step it touches it */
#define HOSE_LEN_TOL 0.002f /* of a segment: the most a segment may be off its length when a step ends */
#define HOSE_LEN_PASSES 6   /* the most times the lengths are solved again when a step ends */

void hose_setup(HoseSim *h, int segments, float length, float radius, int iterations) {
    memset(h, 0, sizeof(*h));
    if (segments > HOSE_NODES_MAX - 1) segments = HOSE_NODES_MAX - 1;
    if (segments < 4) segments = 4;
    h->n = segments + 1;
    h->len = length;
    h->seg = length / (float)segments;
    h->r = radius;
    h->iters = iterations < 1 ? 1 : iterations;
    hose_measures_reset(h);
}

void hose_measures_reset(HoseSim *h) {
    h->m.stretch = h->m.squeeze = 0;
    h->m.ground = h->m.trolley = h->m.car = 1e9f;
    h->m.steps = 0;
}

/* The two points at each end are held: the first segment leaves the fixed end, the last one the gun. */
static int held(const HoseSim *h, int i) {
    return i < 2 || i > h->n - 3;
}

/* How far a point moves when a constraint moves it and another: a held one not at all. */
static float give(const HoseSim *h, int i) {
    return held(h, i) ? 0.0f : 1.0f;
}

static void pin_ends(HoseSim *h, const HoseEnds *e) {
    v3_copy(h->x[0], e->fix);
    v3_mad(h->x[1], e->fix, e->fix_dir, h->seg);
    v3_copy(h->x[h->n - 1], e->gun);
    v3_mad(h->x[h->n - 2], e->gun, e->gun_dir, h->seg);
}

/* Two points (of one hose or two) put back at a distance d (at least, when least is 1), each moved by its share (wa,
   wb: a held one does not move). */
static void points_apart(float *a, float wa, float *b, float wb, float d, int least) {
    float v[3], l, k;
    if (wa + wb <= 0) return;
    v3_sub(v, b, a);
    l = v3_len(v);
    if (l < 1e-9f || (least && l >= d)) return;
    k = (l - d) / (l * (wa + wb));
    v3_mad(a, a, v, wa * k);
    v3_mad(b, b, v, -wb * k);
}

/* Two points of a hose put back at a distance d (at least, when least is 1). */
static void keep_apart(HoseSim *h, int i, int j, float d, int least) {
    points_apart(h->x[i], give(h, i), h->x[j], give(h, j), d, least);
}

/* Two hoses side by side: no point of one within both radii of a point of the other (the free ones moved). */
static void twins_apart(HoseSim *a, HoseSim *b) {
    float d = a->r + b->r, lo[3], hi[3];
    int i, j, k;
    /* the second hose's box, grown by both radii: most of the first's points are far from it */
    for (k = 0; k < 3; k++) lo[k] = 1e9f, hi[k] = -1e9f;
    for (j = 2; j < b->n - 2; j++) {
        for (k = 0; k < 3; k++) {
            if (b->x[j][k] - d < lo[k]) lo[k] = b->x[j][k] - d;
            if (b->x[j][k] + d > hi[k]) hi[k] = b->x[j][k] + d;
        }
    }
    for (i = 2; i < a->n - 2; i++) {
        const float *p = a->x[i];
        if (p[0] < lo[0] || p[0] > hi[0] || p[1] < lo[1] || p[1] > hi[1] || p[2] < lo[2] || p[2] > hi[2]) continue;
        for (j = 2; j < b->n - 2; j++) {
            if (v3_dist2(a->x[i], b->x[j]) < d * d) points_apart(a->x[i], 1.0f, b->x[j], 1.0f, d, 1);
        }
    }
}

/* Every segment at its length at once: the segments' constraints solved together along the hose, linearised about
   where the points are (one linear system, tridiagonal: each segment shares a point with the next; Thomas' elimination),
   each point moved by its share (a held one not at all). Swept one segment after another, a long hose comes back to its
   length only over many passes (it sags, stretched, under its weight); solved together, in one. Returns how far the
   farthest segment was off its length before (a share of a segment). */
static float lengths(HoseSim *h) {
    float dir[HOSE_NODES_MAX][3], c[HOSE_NODES_MAX], diag[HOSE_NODES_MAX], up[HOSE_NODES_MAX], lam[HOSE_NODES_MAX], worst = 0;
    int first = 1, last = h->n - 3, s; /* the segments with a free point (the end ones join two held points) */
    for (s = first; s <= last; s++) {
        v3_sub(dir[s], h->x[s + 1], h->x[s]);
        c[s] = h->seg - v3_norm(dir[s]);
        if (fabsf(c[s]) > worst) worst = fabsf(c[s]);
    }
    /* the system's diagonal (both points' shares) and beside it (the shared point's share, by how the two segments
       turn), eliminated downwards, then each segment's correction upwards */
    for (s = first; s <= last; s++) {
        diag[s] = give(h, s) + give(h, s + 1);
        up[s] = s < last ? -give(h, s + 1) * v3_dot(dir[s], dir[s + 1]) : 0.0f;
        if (s > first) {
            float k = up[s - 1] / diag[s - 1];
            diag[s] -= k * up[s - 1];
            c[s] -= k * c[s - 1];
        }
    }
    for (s = last; s >= first; s--) lam[s] = (c[s] - (s < last ? up[s] * lam[s + 1] : 0.0f)) / diag[s];
    for (s = first; s <= last; s++) {
        v3_mad(h->x[s], h->x[s], dir[s], -give(h, s) * lam[s]);
        v3_mad(h->x[s + 1], h->x[s + 1], dir[s], give(h, s + 1) * lam[s]);
    }
    return worst / h->seg;
}

/* The lengths solved again while a segment is still more than HOSE_LEN_TOL off its own (the system is linearised: a
   fast gun moves the points farther than one solve brings back), HOSE_LEN_PASSES times at most. */
static void lengths_kept(HoseSim *h) {
    int pass;
    for (pass = 0; pass < HOSE_LEN_PASSES && lengths(h) > HOSE_LEN_TOL; pass++) {
    }
}

/* The rubber's stiffness and its smallest bend: each point's two neighbours drawn a share of the way towards a straight
   line's distance (2 segments: the share made so that the passes of a step give HOSE_STIFF together, whatever their
   number), and kept at least the chord of a bend of radius HOSE_BEND_R apart. Neither shortens the hose: only the
   segments' lengths say how long it is. */
static void bends(HoseSim *h, float share) {
    float turn = h->seg / HOSE_BEND_R, chord = 2.0f * h->seg * cosf(0.5f * (turn < 3.0f ? turn : 3.0f));
    int i;
    for (i = 1; i < h->n - 1; i++) {
        float before = v3_dist(h->x[i - 1], h->x[i + 1]);
        keep_apart(h, i - 1, i + 1, before + (2.0f * h->seg - before) * share, 0);
        keep_apart(h, i - 1, i + 1, chord, 1);
    }
}

/* No point farther from either end than its length along the hose: the hose follows a fast gun at once. */
static void reach(HoseSim *h) {
    int i;
    for (i = 2; i < h->n - 2; i++) {
        const float *end[2] = {h->x[0], h->x[h->n - 1]};
        float most[2] = {(float)i * h->seg, (float)(h->n - 1 - i) * h->seg};
        int k;
        for (k = 0; k < 2; k++) {
            float v[3], l;
            v3_sub(v, h->x[i], end[k]);
            l = v3_len(v);
            if (l > most[k]) v3_mad(h->x[i], end[k], v, most[k] / l);
        }
    }
}

float hose_box_distance(const HoseBox *b, const float p[3]) {
    float q[3], out = 0, in = -1e9f;
    int k;
    v3_sub(q, p, b->c);
    for (k = 0; k < 3; k++) {
        float d = fabsf(v3_dot(q, b->ax[k])) - b->h[k];
        if (d > 0) out += d * d;
        if (d > in) in = d;
    }
    return out > 0 ? sqrtf(out) : in;
}

/* A point out of a box grown by the hose's radius: moved out through the face it is nearest to. */
static void out_of_box(const HoseBox *b, float r, float p[3]) {
    float q[3], best = 1e9f, depth[3];
    int k, face = -1;
    v3_sub(q, p, b->c);
    for (k = 0; k < 3; k++) {
        float s = v3_dot(q, b->ax[k]);
        depth[k] = b->h[k] + r - fabsf(s);
        if (depth[k] <= 0) return;
        if (depth[k] < best) {
            best = depth[k];
            face = k;
        }
    }
    v3_mad(p, p, b->ax[face], v3_dot(q, b->ax[face]) >= 0 ? depth[face] : -depth[face]);
}

/* A point out of a capsule grown by the hose's radius: moved out from the capsule's axis. */
static void out_of_capsule(const HoseCapsule *c, float r, float p[3]) {
    float ab[3], ap[3], s, l2, near[3], v[3], d;
    v3_sub(ab, c->b, c->a);
    v3_sub(ap, p, c->a);
    l2 = v3_dot(ab, ab);
    s = l2 > 1e-12f ? v3_dot(ap, ab) / l2 : 0.0f;
    s = s < 0 ? 0 : s > 1 ? 1 : s;
    v3_mad(near, c->a, ab, s);
    v3_sub(v, p, near);
    d = v3_len(v);
    if (d >= c->r + r || d < 1e-6f) return;
    v3_mad(p, near, v, (c->r + r) / d);
}

/* Every free point out of the ground, the boxes and the body (the car and the body not near the gun). */
static void collide(HoseSim *h, const HoseWorld *w) {
    int i, k;
    for (i = 2; i < h->n - 2; i++) {
        float *x = h->x[i], low = h->r;
        int near_gun = (float)(h->n - 1 - i) * h->seg < w->free_len;
        for (k = 0; k < w->nbox; k++) {
            if (!(near_gun && k == w->car_box)) out_of_box(&w->box[k], h->r, x);
        }
        for (k = 0; k < w->ncap && !near_gun; k++) out_of_capsule(&w->cap[k], h->r, x);
        if (x[1] < low) {
            /* on the ground: held there, and its speed along it partly lost */
            x[1] = low;
            h->p[i][0] = x[0] - (x[0] - h->p[i][0]) * (1.0f - HOSE_GRIP);
            h->p[i][2] = x[2] - (x[2] - h->p[i][2]) * (1.0f - HOSE_GRIP);
        }
    }
}

static void measure(HoseSim *h, const HoseWorld *w) {
    float total = 0, dev;
    int i, k;
    for (i = 0; i + 1 < h->n; i++) total += v3_dist(h->x[i], h->x[i + 1]);
    dev = (total - h->len) / h->len;
    if (dev > h->m.stretch) h->m.stretch = dev;
    if (-dev > h->m.squeeze) h->m.squeeze = -dev;
    for (i = 2; i < h->n - 2; i++) {
        int near_gun = (float)(h->n - 1 - i) * h->seg < w->free_len;
        if (h->x[i][1] - h->r < h->m.ground) h->m.ground = h->x[i][1] - h->r;
        for (k = 0; k < w->nbox; k++) {
            float d = hose_box_distance(&w->box[k], h->x[i]) - h->r;
            if (k != w->car_box && d < h->m.trolley) h->m.trolley = d;
            if (k == w->car_box && !near_gun && d < h->m.car) h->m.car = d;
        }
    }
    h->m.steps++;
}

/* The step's motion: each free point keeps its speed (less HOSE_DAMP) and falls; the held ones go where the ends are,
   their speed not kept. */
static void move(HoseSim *h, const HoseEnds *e) {
    float fall = HOSE_GRAVITY * HOSE_STEP * HOSE_STEP;
    int i;
    for (i = 0; i < h->n; i++) {
        float v[3];
        if (held(h, i)) {
            v3_copy(h->p[i], h->x[i]);
            continue;
        }
        v3_sub(v, h->x[i], h->p[i]);
        v3_copy(h->p[i], h->x[i]);
        v3_mad(h->x[i], h->x[i], v, 1.0f - HOSE_DAMP);
        h->x[i][1] -= fall;
    }
    pin_ends(h, e);
    for (i = 0; i < h->n; i++) {
        if (held(h, i)) v3_copy(h->p[i], h->x[i]);
    }
}

/* Hoses side by side kept apart, each pair. */
static void all_apart(HoseSim *h, int count) {
    int k, j;
    for (k = 0; k < count; k++) {
        for (j = k + 1; j < count; j++) twins_apart(&h[k], &h[j]);
    }
}

void hose_step(HoseSim *h, int count, const HoseEnds *e, const HoseWorld *w) {
    int it, k;
    for (k = 0; k < count; k++) move(&h[k], &e[k]);
    for (it = 0; it < h[0].iters; it++) {
        float share = 1.0f - powf(1.0f - HOSE_STIFF, 1.0f / (float)h[0].iters);
        for (k = 0; k < count; k++) {
            lengths(&h[k]);
            bends(&h[k], share);
            reach(&h[k]);
            collide(&h[k], w);
        }
        /* side by side */
        all_apart(h, count);
    }
    /* apart, then the lengths, then the ground and the boxes again: each hose leaves the step at its length */
    all_apart(h, count);
    for (k = 0; k < count; k++) {
        lengths_kept(&h[k]);
        collide(&h[k], w);
        measure(&h[k], w);
    }
}

void hose_place(HoseSim *h, const float (*pts)[3]) {
    int i;
    for (i = 0; i < h->n; i++) {
        v3_copy(h->x[i], pts[i]);
        v3_copy(h->p[i], pts[i]);
    }
}

void hose_slow(HoseSim *h) {
    int i;
    for (i = 0; i < h->n; i++) v3_lerp(h->p[i], h->p[i], h->x[i], 0.5f);
}

/* A unit axis across t: v less its part along t, else any axis across t. */
static void across(float out[3], const float v[3], const float t[3]) {
    v3_mad(out, v, t, -v3_dot(v, t));
    if (v3_norm(out) < 1e-6f) {
        float o[3] = {fabsf(t[0]) < 0.9f ? 1.0f : 0.0f, fabsf(t[0]) < 0.9f ? 0.0f : 1.0f, 0};
        v3_mad(out, o, t, -v3_dot(o, t));
        v3_norm(out);
    }
}

void hose_frames(const HoseSim *h, const HoseEnds *e, const float side_fix[3], const float side_gun[3], float (*out)[16]) {
    float x[HOSE_NODES_MAX][3], t[HOSE_NODES_MAX][3], a[HOSE_NODES_MAX][3], want[3], c[3], turn;
    int n = h->n, i;
    memcpy(x, h->x, sizeof(float) * 3 * (size_t)n);
    v3_copy(x[0], e->fix);
    v3_mad(x[1], e->fix, e->fix_dir, h->seg);
    v3_copy(x[n - 1], e->gun);
    v3_mad(x[n - 2], e->gun, e->gun_dir, h->seg);
    for (i = 0; i < n; i++) {
        /* along the hose: the bisector of the point's two segments (the ring between them is not pinched) */
        v3_sub(t[i], x[i < n - 1 ? i + 1 : i], x[i > 0 ? i - 1 : i]);
        if (v3_norm(t[i]) < 1e-9f) v3_set(t[i], 0, -1, 0);
        across(a[i], i ? a[i - 1] : side_fix, t[i]);
    }
    /* the turn about the hose that brings the last axis onto the gun's, spread along it (no twist at one place) */
    across(want, side_gun, t[n - 1]);
    v3_cross(c, a[n - 1], want);
    turn = atan2f(v3_dot(c, t[n - 1]), v3_dot(a[n - 1], want));
    for (i = 0; i < n; i++) {
        float f = turn * (float)i / (float)(n - 1), ta[3], b[3], *m = out[i];
        v3_cross(ta, t[i], a[i]);
        v3_scale(b, a[i], cosf(f));
        v3_mad(b, b, ta, sinf(f));
        v3_cross(c, b, t[i]);
        m[0] = b[0], m[1] = b[1], m[2] = b[2], m[3] = 0;
        m[4] = t[i][0], m[5] = t[i][1], m[6] = t[i][2], m[7] = 0;
        m[8] = c[0], m[9] = c[1], m[10] = c[2], m[11] = 0;
        m[12] = x[i][0], m[13] = x[i][1], m[14] = x[i][2], m[15] = 1;
    }
}
