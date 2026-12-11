/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The fuel trolley of a private build (crewtrolley.h): the rig placed by the car, its corners and gaps, its boom over
   the car, its pose at each frame. */
#include "crewtrolley.h"

#include "prof.h"
#include "scalar.h"
#include "vec3.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* The port's own measures of the rig (no game rule: the game has no pit crew of its own). */
#define TROLLEY_FREE 0.35f    /* m of hose at the gun that may touch the car (the filler) and the man (his hands) */
#define PI_F 3.14159265f

/* A frame turned by angle about the vertical (from +Z towards +X), at a place: column-major. */
static void frame_y(float m[16], float angle, const float at[3]) {
    float c = cosf(angle), s = sinf(angle);
    memset(m, 0, 16 * sizeof(float));
    m[0] = c;
    m[2] = -s;
    m[5] = 1;
    m[8] = s;
    m[10] = c;
    m[12] = at[0];
    m[13] = at[1];
    m[14] = at[2];
    m[15] = 1;
}

void crew_rig_place(CrewRig *rig, const CrewTrolleyDef *def) {
    frame_y(rig->place, def->yaw * (PI_F / 180.0f), def->at);
    rig->iterations = (rig->npoint - 1) / 5;
    v3_point(rig->centre, rig->place, rig->local_centre);
}

/* A frame a share f of the way from a to b: its place along the straight line between theirs, its axes turned that
   share of the turn that brings a's onto b's, about that turn's own axis (a turn of any size). */
static void frame_between(const float a[16], const float b[16], float f, float out[16]) {
    float R[3][3], q[4], axis[3], s, angle, c, sn, tr;
    int i, j;
    /* the turn from a's axes to b's: R = B A^T, then its quaternion (w, x, y, z) */
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) R[i][j] = b[i] * a[j] + b[4 + i] * a[4 + j] + b[8 + i] * a[8 + j];
    }
    tr = R[0][0] + R[1][1] + R[2][2];
    if (tr > 0) {
        s = 2.0f * sqrtf(tr + 1.0f);
        q[0] = 0.25f * s, q[1] = (R[2][1] - R[1][2]) / s, q[2] = (R[0][2] - R[2][0]) / s, q[3] = (R[1][0] - R[0][1]) / s;
    } else if (R[0][0] > R[1][1] && R[0][0] > R[2][2]) {
        s = 2.0f * sqrtf(1.0f + R[0][0] - R[1][1] - R[2][2]);
        q[0] = (R[2][1] - R[1][2]) / s, q[1] = 0.25f * s, q[2] = (R[0][1] + R[1][0]) / s, q[3] = (R[0][2] + R[2][0]) / s;
    } else if (R[1][1] > R[2][2]) {
        s = 2.0f * sqrtf(1.0f + R[1][1] - R[0][0] - R[2][2]);
        q[0] = (R[0][2] - R[2][0]) / s, q[1] = (R[0][1] + R[1][0]) / s, q[2] = 0.25f * s, q[3] = (R[1][2] + R[2][1]) / s;
    } else {
        s = 2.0f * sqrtf(1.0f + R[2][2] - R[0][0] - R[1][1]);
        q[0] = (R[1][0] - R[0][1]) / s, q[1] = (R[0][2] + R[2][0]) / s, q[2] = (R[1][2] + R[2][1]) / s, q[3] = 0.25f * s;
    }
    if (q[0] < 0) {
        for (i = 0; i < 4; i++) q[i] = -q[i];
    }
    v3_set(axis, q[1], q[2], q[3]);
    sn = v3_norm(axis);
    angle = 2.0f * atan2f(sn, q[0]) * f;
    c = cosf(angle);
    s = sinf(angle);
    for (i = 0; i < 3; i++) {
        /* a's axis i turned about the axis (Rodrigues) */
        const float *v = a + 4 * i;
        float kv[3], *o = out + 4 * i;
        if (sn < 1e-7f) {
            v3_copy(o, v);
            continue;
        }
        v3_cross(kv, axis, v);
        v3_scale(o, v, c);
        v3_mad(o, o, kv, s);
        v3_mad(o, o, axis, v3_dot(axis, v) * (1.0f - c));
    }
    v3_lerp(out + 12, a + 12, b + 12, f);
    out[3] = out[7] = out[11] = 0;
    out[15] = 1;
}

/* A box of the trolley (its own frame) in the set's frame. */
static void place_box(const CrewRig *rig, const HoseBox *own, HoseBox *b) {
    int a;
    v3_point(b->c, rig->place, own->c);
    for (a = 0; a < 3; a++) v3_turn(b->ax[a], rig->place, own->ax[a]);
    v3_copy(b->h, own->h);
}

/* The trolley's box k in the set's frame. */
static void rig_box(const CrewRig *rig, int k, HoseBox *b) {
    place_box(rig, &rig->box[k], b);
}

/* The trolley's boxes in the set's frame, after the caller's (the car's, the man's body). */
static void world_add_trolley(HoseWorld *w, const CrewRig *rig) {
    int k;
    for (k = 0; k < rig->nbox && w->nbox < HOSE_BOXES; k++) rig_box(rig, k, &w->box[w->nbox++]);
    w->free_len = TROLLEY_FREE;
}

static void box_corners(const HoseBox *b, float out[8][3]) {
    int c, a;
    for (c = 0; c < 8; c++) {
        v3_copy(out[c], b->c);
        for (a = 0; a < 3; a++) v3_mad(out[c], out[c], b->ax[a], (c >> a & 1) ? b->h[a] : -b->h[a]);
    }
}

void crew_trolley_corners(const CrewRig *rig, int k, float out[8][3]) {
    HoseBox b;
    rig_box(rig, k, &b);
    box_corners(&b, out);
}

float crew_trolley_gap_point(const CrewRig *rig, const float p[3]) {
    float best = 1e9f;
    int k;
    for (k = 0; k < rig->nbox; k++) {
        HoseBox b;
        float d;
        rig_box(rig, k, &b);
        d = hose_box_distance(&b, p);
        if (d < best) best = d;
    }
    return best;
}

float crew_trolley_gap_box(const CrewRig *rig, const HoseBox *other) {
    float best = 1e9f, c[8][3];
    int k, i;
    box_corners(other, c);
    for (i = 0; i < 8; i++) {
        float d = crew_trolley_gap_point(rig, c[i]);
        if (d < best) best = d;
    }
    for (k = 0; k < rig->nbox; k++) {
        crew_trolley_corners(rig, k, c);
        for (i = 0; i < 8; i++) {
            float d = hose_box_distance(other, c[i]);
            if (d < best) best = d;
        }
    }
    return best;
}

/* The lowest and highest of eight corners on each axis. */
static void corners_span(const float c[8][3], float lo[3], float hi[3]) {
    int i, a;
    v3_copy(lo, c[0]);
    v3_copy(hi, c[0]);
    for (i = 1; i < 8; i++) {
        for (a = 0; a < 3; a++) {
            if (c[i][a] < lo[a]) lo[a] = c[i][a];
            if (c[i][a] > hi[a]) hi[a] = c[i][a];
        }
    }
}

int crew_trolley_boom_over(const CrewRig *rig, const HoseBox *b, float *above, float *past) {
    HoseBox m;
    float bc[8][3], mc[8][3], blo[3], bhi[3], mlo[3], mhi[3], far = -1e9f, d[3];
    int i;
    if (!rig->has_boom) return 0;
    place_box(rig, &rig->boom, &m);
    box_corners(b, bc);
    box_corners(&m, mc);
    corners_span(bc, blo, bhi);
    corners_span(mc, mlo, mhi);
    *above = mlo[0] < bhi[0] && blo[0] < mhi[0] && mlo[2] < bhi[2] && blo[2] < mhi[2] ? mlo[1] - bhi[1] : 1e9f;
    /* along the boom from its middle: its tip half its length out, the box's farthest corner */
    for (i = 0; i < 8; i++) {
        v3_sub(d, bc[i], m.c);
        if (v3_dot(d, m.ax[2]) > far) far = v3_dot(d, m.ax[2]);
    }
    *past = m.h[2] - far;
    return 1;
}

float crew_trolley_boom_point(const CrewRig *rig, const float p[3]) {
    HoseBox m;
    if (!rig->has_boom) return 1e9f;
    place_box(rig, &rig->boom, &m);
    return hose_box_distance(&m, p);
}

/* The gun on the lid (the set's frame). */
static void gun_on_lid(const CrewRig *rig, float out[16]) {
    int i;
    for (i = 0; i < 3; i++) v3_turn(out + 4 * i, rig->place, rig->gun_rest + 4 * i);
    v3_point(out + 12, rig->place, rig->gun_rest + 12);
    out[3] = out[7] = out[11] = 0;
    out[15] = 1;
}

/* Hose k's ends for a gun: its fitting on the tank and the way the hose leaves it (its first bone towards its second,
   at rest), where it enters the gun and the way it leaves it. */
static void hose_ends(const CrewRig *rig, int k, const float gun[16], HoseEnds *e) {
    float d[3];
    v3_point(e->fix, rig->place, rig->rest[k][0]);
    v3_sub(d, rig->rest[k][1], rig->rest[k][0]);
    v3_norm(d);
    v3_turn(e->fix_dir, rig->place, d);
    v3_point(e->gun, gun, rig->gun_in[k]);
    v3_turn(e->gun_dir, gun, rig->gun_dir[k]);
}

/* The rig's frames for this frame (the set's frame): the trolley's (every node not posed otherwise), the gun, the
   hoses. */
static void rig_bones(CrewTrolley *t, const CrewRig *rig) {
    float side_fix[3], side_gun[3], fr[HOSE_NODES_MAX][16];
    HoseEnds e;
    int k, i;
    for (k = 0; k < rig->nodes && k < RIG_NODES_MAX; k++) memcpy(t->bone[k], rig->place, sizeof(rig->place));
    memcpy(t->bone[rig->gun], t->gun, sizeof(t->gun));
    for (k = 0; k < TROLLEY_HOSES; k++) {
        hose_ends(rig, k, t->gun, &e);
        v3_turn(side_fix, rig->place, rig->side_fix[k]);
        v3_turn(side_gun, t->gun, rig->side_gun[k]);
        hose_frames(&t->hose[k], &e, side_fix, side_gun, fr);
        for (i = 0; i < rig->npoint; i++) memcpy(t->bone[rig->hose[k][i]], fr[i], sizeof(fr[i]));
    }
}

/* The step's measures: each hose's farthest fixed end -> gun so far, the lowest point, the first hose's middle now, the
   hoses' least room to each other (their points' surfaces). */
static void measure_step(CrewTrolley *t, int step) {
    const HoseSim *a = &t->hose[0], *b = &t->hose[1];
    int i, j, k;
    for (i = 2; i < a->n - 2; i++) {
        for (j = 2; j < b->n - 2; j++) {
            float d = v3_dist(a->x[i], b->x[j]) - a->r - b->r;
            if (d < t->twins) t->twins = d;
        }
    }
    for (k = 0; k < TROLLEY_HOSES; k++) {
        const HoseSim *h = &t->hose[k];
        float chord = v3_dist(h->x[0], h->x[h->n - 1]);
        if (chord > t->chord_max[k]) t->chord_max[k] = chord;
        if (step < 0 || step >= TROLLEY_STEPS) continue;
        if (chord > t->chord_step[step][k]) t->chord_step[step][k] = chord;
        for (i = 0; i < h->n; i++) {
            if (h->x[i][1] - h->r < t->low_step[step]) t->low_step[step] = h->x[i][1] - h->r;
        }
    }
    if (step >= 0 && step < TROLLEY_STEPS) v3_copy(t->mid_step[step], a->x[a->n / 2]);
}

/* One fixed step of both hoses for a gun. */
static void hoses_step(CrewTrolley *t, const CrewRig *rig, const float gun[16], const HoseWorld *w) {
    HoseEnds e[TROLLEY_HOSES];
    int k;
    for (k = 0; k < TROLLEY_HOSES; k++) hose_ends(rig, k, gun, &e[k]);
    hose_step(t->hose, TROLLEY_HOSES, e, w);
}

/* Calm hoses for a gun (the first frame the trolley is drawn, or a jump of the clock): laid as the model lays them,
   the gun on the lid; when the gun is not there, brought to it over HOSE_SETTLE steps, the hoses' speed halved at
   each (the steps not measured). */
static void calm_start(CrewTrolley *t, const CrewRig *rig, const float lid[16], const float gun[16], float lift, const HoseWorld *w) {
    HoseMeasures kept[TROLLEY_HOSES];
    float pts[HOSE_NODES_MAX][3], g[16];
    int k, i, s;
    for (k = 0; k < TROLLEY_HOSES; k++) {
        HoseSim *h = &t->hose[k];
        if (h->n != rig->npoint || h->len != rig->hose_len[k]) hose_setup(h, rig->npoint - 1, rig->hose_len[k], rig->radius, rig->iterations);
        for (i = 0; i < rig->npoint; i++) v3_point(pts[i], rig->place, rig->rest[k][i]);
        hose_place(h, (const float (*)[3])pts);
        kept[k] = h->m;
    }
    for (s = 1; s <= HOSE_SETTLE && lift > 0; s++) {
        frame_between(lid, gun, smooth01((float)s / (float)HOSE_SETTLE), g);
        hoses_step(t, rig, g, w);
        for (k = 0; k < TROLLEY_HOSES; k++) hose_slow(&t->hose[k]);
    }
    for (k = 0; k < TROLLEY_HOSES; k++) t->hose[k].m = kept[k];
}

int crew_trolley_pose(CrewTrolley *t, const CrewRig *rig, const CrewTrolleyIn *in) {
    uint64_t t0 = prof_now(), us;
    HoseWorld w = in->world;
    float lid[16], gun[16];
    int restart = !t->shown || in->now < t->clock - 1e-4f || in->now - t->clock > TROLLEY_JUMP;
    world_add_trolley(&w, rig);
    gun_on_lid(rig, lid);
    frame_between(lid, in->gun, in->lift, gun);
    if (restart) {
        calm_start(t, rig, lid, gun, in->lift, &w);
        if (t->shown) t->restarts++;
        t->clock = in->now;
    } else {
        /* fixed steps up to the clock, the gun taken between the last frame's and this one's at each */
        while (t->clock + HOSE_STEP <= in->now + 1e-6f) {
            float next = t->clock + HOSE_STEP, span = in->now - t->last_now, g[16];
            frame_between(t->last_gun, gun, span > 1e-6f ? clamp01((next - t->last_now) / span) : 1.0f, g);
            hoses_step(t, rig, g, &w);
            measure_step(t, in->step);
            t->clock = next;
        }
    }
    /* the gun drawn where it is this frame (the steps stop short of the frame's clock: the hoses' ends follow it) */
    memcpy(t->gun, gun, sizeof(gun));
    t->shown = 1;
    t->last_now = in->now;
    memcpy(t->last_gun, gun, sizeof(gun));
    rig_bones(t, rig);
    us = prof_now() - t0;
    t->us_sum += us;
    if (us > t->us_max) t->us_max = us;
    t->frames++;
    return restart;
}

void crew_trolley_hide(CrewTrolley *t) {
    t->shown = 0;
}

void crew_trolley_measures_reset(CrewTrolley *t) {
    int k, j;
    t->restarts = t->frames = t->said = 0;
    t->twins = t->gap_garage = t->gap_car = t->gap_men = 1e9f;
    t->boom_car = t->boom_past = t->boom_men = 1e9f;
    t->boom_who = -1;
    t->us_sum = t->us_max = 0;
    for (k = 0; k < TROLLEY_STEPS; k++) {
        for (j = 0; j < TROLLEY_HOSES; j++) t->chord_step[k][j] = 0;
        t->low_step[k] = 1e9f;
    }
    for (j = 0; j < TROLLEY_HOSES; j++) {
        t->chord_max[j] = 0;
        hose_measures_reset(&t->hose[j]);
    }
}

/* A measure for the journal: -1 when nothing was measured. */
static double said(float v) {
    return v < 1e8f ? (double)v : -1.0;
}

int crew_trolley_report(CrewTrolley *t, const CrewRig *rig, const char *boom_who, const char *const *step_names, int nsteps, char *line,
                        size_t cap) {
    size_t n = 0;
    int k;
    line[0] = 0;
    if (t->said || !t->frames || !t->hose[0].m.steps) return 0;
    t->said = 1;
    for (k = 0; k < TROLLEY_HOSES && n < cap; k++) {
        const HoseMeasures *m = &t->hose[k].m;
        n += (size_t)snprintf(line + n, cap - n,
                              "%sthe fuel trolley's hose %d this stop: %.2f m in %d segments, %d steps of 1/120 s; its length at most %.2f %% over "
                              "its own, %.2f %% under it; lowest %.3f m above the ground, nearest the trolley %.3f m, the car %.3f m; farthest "
                              "fixed end -> gun %.2f m",
                              k ? "\n" : "", k, rig->hose_len[k], rig->npoint - 1, m->steps, 100.0 * m->stretch, 100.0 * m->squeeze, m->ground,
                              m->trolley, said(m->car), t->chord_max[k]);
    }
    if (n < cap) {
        n += (size_t)snprintf(line + n, cap - n,
                              "\n  the hoses at least %.3f m apart; the trolley's least room to the garage's front %.2f m, the car %.2f m, another "
                              "man %.2f m; %d restarts from calm hoses; %.1f us a frame (at most %u, %d frames)",
                              said(t->twins), said(t->gap_garage), said(t->gap_car), said(t->gap_men), t->restarts,
                              (double)t->us_sum / (double)t->frames, (unsigned)t->us_max, t->frames);
    }
    if (rig->has_boom && n < cap) {
        n += (size_t)snprintf(line + n, cap - n,
                              "\n  its boom at least %.2f m above the car's box, its tip %.2f m past the car's far side during the service, at least "
                              "%.2f m from every man's highest joint (%s nearest)",
                              said(t->boom_car), said(t->boom_past), said(t->boom_men), boom_who);
    }
    for (k = 0; k < nsteps && k < TROLLEY_STEPS && n < cap; k++) {
        if (t->chord_step[k][0] <= 0) continue;
        n += (size_t)snprintf(line + n, cap - n,
                              "\n  his step %s: farthest fixed end -> gun %.2f m and %.2f m, lowest %.3f m, the first hose's middle at its end "
                              "%.2f,%.2f,%.2f",
                              step_names[k], t->chord_step[k][0], t->chord_step[k][1], t->low_step[k], t->mid_step[k][0], t->mid_step[k][1],
                              t->mid_step[k][2]);
    }
    return 1;
}
