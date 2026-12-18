/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The one motion of a jointed wiper: its linkage, its pieces' placements, its blade laid on the glass (wiperarm.h). */
#include "wiperarm.h"
#include "mat4.h"
#include "vec3.h"

#include <math.h>
#include <string.h>

/* The linkage is used when it turns the carried piece by less than this either way (5 degrees: the eye does not see it,
   each arm keeps its length); past it, a model's holds are too far off for it to be a car's. */
#define LINK_TURN_MOST 0.0872665f
/* Steps of the sweep the linkage is tried at. */
#define LINK_STEPS 48
/* A hold nearer than this to its pivot is no arm (m). */
#define ARM_LEAST 0.02f
/* The rubber's least height over the glass (m): a blade the model holds in its glass is raised out of it. */
#define RUBBER_GAP 0.0005f
/* A rubber the model holds deeper than this in the glass, or farther than this above it, is not on that glass (m). */
#define RUBBER_DEEP 0.015f
#define RUBBER_HIGH 0.15f
/* Passes of the blade's lay at one angle, and of the table's smoothing. */
#define LAY_PASSES 3
#define SMOOTH_PASSES 2

static float angle_in_half_turn(float a) {
    while (a > 3.14159265f) a -= 6.28318531f;
    while (a < -3.14159265f) a += 6.28318531f;
    return a;
}

/* ---- placements ---- */

static void mat_identity(float m[16]) {
    int k;
    memset(m, 0, 16 * sizeof(float));
    for (k = 0; k < 4; k++) m[k * 5] = 1.0f;
}

/* m, then a turn by a about the unit axis n through the origin. */
static void mat_turn(float m[16], const float n[3], float a) {
    float c = cosf(a), s = sinf(a), u = 1.0f - c, r[16];
    mat_identity(r);
    r[0] = c + n[0] * n[0] * u;
    r[1] = n[1] * n[0] * u + n[2] * s;
    r[2] = n[2] * n[0] * u - n[1] * s;
    r[4] = n[0] * n[1] * u - n[2] * s;
    r[5] = c + n[1] * n[1] * u;
    r[6] = n[2] * n[1] * u + n[0] * s;
    r[8] = n[0] * n[2] * u + n[1] * s;
    r[9] = n[1] * n[2] * u - n[0] * s;
    r[10] = c + n[2] * n[2] * u;
    m4_mul(m, r, m);
}

/* m, then a move by way times d. */
static void mat_move(float m[16], const float d[3], float way) {
    int k;
    for (k = 0; k < 3; k++) m[12 + k] += d[k] * way;
}

/* ---- the linkage, across the axis ---- */

/* The first arm's hold at angle a, across the axis from the first pivot. */
static void hold_at(const WiperArms *m, float a, float q[2]) {
    q[0] = m->arm * cosf(a);
    q[1] = m->arm * sinf(a);
}

int wiper_arms_linkage(const WiperArms *m, float a, float *turn) {
    float q[2], d[2], l, x;
    *turn = 0.0f;
    if (!m->two || m->hold < 1e-4f) return 0;
    hold_at(m, a, q);
    d[0] = m->p2[0] - q[0];
    d[1] = m->p2[1] - q[1];
    l = sqrtf(d[0] * d[0] + d[1] * d[1]);
    if (l < 1e-6f) return 0;
    /* the triangle of the first hold, the second pivot and the second hold */
    x = (l * l + m->hold * m->hold - m->arm2 * m->arm2) / (2.0f * l * m->hold);
    if (!(fabsf(x) <= 1.0f)) return 0;
    *turn = angle_in_half_turn(atan2f(d[1], d[0]) + m->side * acosf(x) - m->way2);
    return 1;
}

float wiper_arms_turn(const WiperArms *m, float a) {
    float t = 0.0f;
    if (m->link) wiper_arms_linkage(m, a, &t);
    return t;
}

/* The second arm's change of length at angle a when the carried piece keeps its way (m). */
static float arm2_give(const WiperArms *m, float a) {
    float q[2], x, y;
    hold_at(m, a, q);
    x = q[0] + m->hold * cosf(m->way2) - m->p2[0];
    y = q[1] + m->hold * sinf(m->way2) - m->p2[1];
    return sqrtf(x * x + y * y) - m->arm2;
}

/* A place across the axis, from the first pivot. */
static void flat_place(const WiperArms *m, const float p[3], float q[2]) {
    float d[3];
    v3_sub(d, p, m->pivot);
    q[0] = v3_dot(d, m->x);
    q[1] = v3_dot(d, m->y);
}

/* The linkage's measures from the model's pose, and what it makes of the carried piece over the sweep. */
static void linkage_measure(WiperArms *m, int choice) {
    float e[2], h[2], w, turn;
    int k, ok;
    flat_place(m, m->pivot2, m->p2);
    flat_place(m, m->end, e);
    flat_place(m, m->end2, h);
    m->hold = hypotf(h[0] - e[0], h[1] - e[1]);
    m->arm2 = hypotf(h[0] - m->p2[0], h[1] - m->p2[1]);
    m->way2 = atan2f(h[1] - e[1], h[0] - e[0]);
    w = (m->p2[0] - e[0]) * (h[1] - e[1]) - (m->p2[1] - e[1]) * (h[0] - e[0]);
    m->side = w < 0.0f ? -1.0f : 1.0f;
    m->closes = 1;
    for (k = 0; k <= LINK_STEPS; k++) {
        float a = m->from + (m->to - m->from) * (float)k / (float)LINK_STEPS;
        m->give = fmaxf(m->give, fabsf(arm2_give(m, a)));
        ok = wiper_arms_linkage(m, a, &turn);
        m->closes &= ok;
        if (ok) m->most = fmaxf(m->most, fabsf(turn));
    }
    m->link = m->closes && (choice == WIPER_LINK_TURNS || (choice == WIPER_LINK_AUTO && m->most < LINK_TURN_MOST));
}

int wiper_arms_make(WiperArms *m, const WiperBlade *b, const float axis[3], float a0, float a1, const float pm[16]) {
    float d[3], h;
    memset(m, 0, sizeof(*m));
    v3_copy(m->axis, axis);
    v3_copy(m->pivot, b->pivot);
    v3_copy(m->pivot2, b->pivot2);
    v3_copy(m->end, b->end);
    v3_copy(m->end2, b->end2);
    if (pm) {
        v3_point(m->end, pm, m->end);
        v3_point(m->end2, pm, m->end2);
    }
    m->from = a0;
    m->to = a1;
    v3_sub(d, m->end, m->pivot);
    h = v3_dot(d, m->axis);
    v3_mad(d, d, m->axis, -h);
    m->arm = v3_len(d);
    if (!(m->arm > ARM_LEAST)) return 0;
    v3_scale(m->x, d, 1.0f / m->arm);
    v3_cross(m->y, m->axis, m->x);
    v3_copy(m->line, m->y);
    m->two = v3_dot(b->pivot2, b->pivot2) > 0.0f && v3_dot(b->end2, b->end2) > 0.0f &&
             v3_dist(m->pivot2, m->end2) > ARM_LEAST;
    if (m->two) linkage_measure(m, b->link);
    return 1;
}

/* ---- the pieces' placements ---- */

static WiperLay lay_at(const WiperArms *m, float a) {
    WiperLay l = {0.0f, 0.0f, 0.0f};
    float t;
    int k;
    if (!m->laid) return l;
    t = (a - m->from) / (m->to - m->from) * (float)WIPER_LAY_STEPS;
    t = !(t > 0.0f) ? 0.0f : t > (float)WIPER_LAY_STEPS ? (float)WIPER_LAY_STEPS : t;
    k = (int)t;
    if (k >= WIPER_LAY_STEPS) k = WIPER_LAY_STEPS - 1;
    t -= (float)k;
    l.lift = m->lay[k].lift + (m->lay[k + 1].lift - m->lay[k].lift) * t;
    l.pitch = m->lay[k].pitch + (m->lay[k + 1].pitch - m->lay[k].pitch) * t;
    l.roll = m->lay[k].roll + (m->lay[k + 1].roll - m->lay[k].roll) * t;
    return l;
}

/* The carried piece at angle a, laid by l: turned as the linkage turns it, tipped and rolled about the first arm's
   hold, taken where that hold is. Its line seen along the axis is turned by the linkage alone. */
static void carried_matrix(const WiperArms *m, float a, const WiperLay *l, float out[16]) {
    float turn = wiper_arms_turn(m, a), side[3], line[3], at[3];
    mat_identity(out);
    mat_move(out, m->end, -1.0f);
    mat_turn(out, m->axis, turn);
    v3_turn(line, out, m->line);
    /* (a turn about line x axis raises the line's far end) */
    v3_cross(side, line, m->axis);
    v3_norm(side);
    if (l->pitch != 0.0f) mat_turn(out, side, l->pitch);
    v3_turn(line, out, m->line);
    if (l->roll != 0.0f) mat_turn(out, line, l->roll);
    /* the hold's place: the first arm's end turned by a, raised */
    v3_sub(at, m->end, m->pivot);
    {
        float r[16];
        mat_identity(r);
        mat_turn(r, m->axis, a);
        v3_turn(at, r, at);
    }
    v3_add(at, at, m->pivot);
    v3_mad(at, at, m->axis, l->lift);
    mat_move(out, at, 1.0f);
}

/* An arm from its pivot p to its hold e of the model's pose, the hold now at `to`: turned by a about the axis, tipped
   the little that is left, its length made the one between the two. */
static void arm_matrix(const WiperArms *m, const float p[3], const float e[3], float a, const float to[3],
                       float out[16]) {
    float way[3], want[3], n[3], l, w, s, k;
    int r, c;
    mat_identity(out);
    mat_move(out, p, -1.0f);
    mat_turn(out, m->axis, a);
    v3_sub(way, e, p);
    v3_turn(way, out, way);
    v3_sub(want, to, p);
    l = v3_norm(way);
    w = v3_norm(want);
    if (l > ARM_LEAST && w > ARM_LEAST) {
        v3_cross(n, way, want);
        s = v3_norm(n);
        if (s > 1e-7f) mat_turn(out, n, atan2f(s, v3_dot(way, want)));
        /* along its length alone */
        k = w / l - 1.0f;
        for (c = 0; c < 4; c++) {
            float along = v3_dot(want, out + c * 4);
            for (r = 0; r < 3; r++) out[c * 4 + r] += k * along * want[r];
        }
    }
    mat_move(out, p, 1.0f);
}

void wiper_arms_matrix(const WiperArms *m, int role, float a, float out[16]) {
    WiperLay l = lay_at(m, a);
    float carried[16], to[3], was[2], now[2];
    carried_matrix(m, a, &l, carried);
    if (role == WIPER_ROLE_ARM) {
        v3_point(to, carried, m->end);
        arm_matrix(m, m->pivot, m->end, a, to, out);
    } else if (role == WIPER_ROLE_ARM2 && m->two) {
        /* its own turn about its pivot, from its hold then to its hold now */
        v3_point(to, carried, m->end2);
        flat_place(m, m->end2, was);
        flat_place(m, to, now);
        a = atan2f(now[1] - m->p2[1], now[0] - m->p2[0]) - atan2f(was[1] - m->p2[1], was[0] - m->p2[0]);
        arm_matrix(m, m->pivot2, m->end2, a, to, out);
    } else {
        memcpy(out, carried, sizeof(carried));
    }
}

/* ---- the carried piece laid on the glass ---- */

#define LAID_POINTS (WIPER_RUBBER_POINTS * WIPER_RUBBERS)

/* The rubbers over the glass at a pose: each point's height (c), its place along the blade and across it (from the
   first hold), the points that met the glass; the plane through the heights (across only with two rubbers), the least
   height, the glass's mean normal's lean across the blade. */
typedef struct RubberFit {
    float c[LAID_POINTS], s[LAID_POINTS], t[LAID_POINTS];
    unsigned char on[LAID_POINTS];
    int n;
    float along, aside, least, lean;
} RubberFit;

/* The solver's givens: the arms, the side the blade lies on, the glass; the model's pose. */
typedef struct LayWork {
    const WiperArms *m;
    float up[3], sign; /* sign: 1 up is the axis, -1 its opposite */
    WiperGlassAt at;
    void *ctx;
    RubberFit rest;
} LayWork;

/* The plane c = k + along s + aside t through the heights met, by least squares (two: t too). */
static void fit_plane(RubberFit *f, int two) {
    double n = 0, s = 0, t = 0, c = 0, ss = 0, st = 0, tt = 0, sc = 0, tc = 0, det;
    int i;
    for (i = 0; i < LAID_POINTS; i++) {
        if (!f->on[i]) continue;
        n += 1.0;
        s += f->s[i];
        t += f->t[i];
        c += f->c[i];
    }
    s /= n;
    t /= n;
    c /= n;
    for (i = 0; i < LAID_POINTS; i++) {
        double x = f->s[i] - s, y = f->t[i] - t, z = f->c[i] - c;
        if (!f->on[i]) continue;
        ss += x * x;
        st += x * y;
        tt += y * y;
        sc += x * z;
        tc += y * z;
    }
    det = ss * tt - st * st;
    f->along = ss > 1e-9 ? (float)(sc / ss) : 0.0f;
    f->aside = 0.0f;
    if (two && det > 1e-12) {
        f->along = (float)((sc * tt - tc * st) / det);
        f->aside = (float)((tc * ss - sc * st) / det);
    }
}

/* The rubbers at angle a laid by l: 1 when enough of them meet the glass. */
static int rubber_fit(const LayWork *w, float a, const WiperLay *l, int pose, RubberFit *f) {
    const WiperArms *m = w->m;
    float mat[16], line[3], aside[3], hold[3], nsum[3] = {0.0f, 0.0f, 0.0f};
    int i, all = m->rubbers * WIPER_RUBBER_POINTS;
    memset(f, 0, sizeof(*f));
    f->least = 1e30f;
    if (pose) mat_identity(mat);
    else carried_matrix(m, a, l, mat);
    v3_turn(line, mat, m->line);
    v3_mad(line, line, w->up, -v3_dot(line, w->up));
    v3_norm(line);
    v3_cross(aside, w->up, line);
    v3_point(hold, mat, m->end);
    for (i = 0; i < all; i++) {
        float p[3], d[3], n[3], h;
        v3_point(p, mat, m->rubber[i / WIPER_RUBBER_POINTS].p[i % WIPER_RUBBER_POINTS]);
        v3_sub(d, p, hold);
        f->s[i] = v3_dot(d, line);
        f->t[i] = v3_dot(d, aside);
        if (!w->at(w->ctx, p, w->up, w->rest.on[i] && !pose ? -w->rest.c[i] : 0.0f, &h, n)) continue;
        f->on[i] = 1;
        f->c[i] = -h;
        f->least = fminf(f->least, -h);
        v3_add(nsum, nsum, n);
        f->n++;
    }
    if (f->n < WIPER_RUBBER_POINTS / 2) return 0;
    fit_plane(f, m->rubbers > 1);
    f->lean = atan2f(v3_dot(nsum, aside), v3_dot(nsum, w->up));
    return 1;
}

/* The carried piece at angle a brought over the glass as it is in the model's pose, from the lay of the step beside
   (in *l). 0: too little glass there, *l as it was. */
static int lay_solve(const LayWork *w, float a, WiperLay *l) {
    RubberFit f;
    WiperLay now = *l;
    float want = fmaxf(w->rest.least, RUBBER_GAP);
    int pass, i, two = w->m->rubbers > 1;
    for (pass = 0; pass < LAY_PASSES; pass++) {
        float pitch, roll = 0.0f, least = 1e30f;
        if (!rubber_fit(w, a, &now, 0, &f)) return 0;
        /* the heights' slope along the blade, and from one blade to the other, as in the model's pose; a blade alone
           rolled as the glass's normal leans */
        pitch = w->rest.along - f.along;
        if (two) roll = w->rest.aside - f.aside;
        for (i = 0; i < LAID_POINTS; i++)
            if (f.on[i]) least = fminf(least, f.c[i] + pitch * f.s[i] + roll * f.t[i]);
        now.pitch += pitch * w->sign;
        now.roll = two ? now.roll + roll : w->rest.lean - f.lean;
        now.lift += (want - least) * w->sign;
    }
    *l = now;
    return 1;
}

static void lays_smooth(WiperArms *m) {
    WiperLay was[WIPER_LAY_STEPS + 1];
    int pass, k;
    for (pass = 0; pass < SMOOTH_PASSES; pass++) {
        memcpy(was, m->lay, sizeof(was));
        for (k = 1; k < WIPER_LAY_STEPS; k++) {
            m->lay[k].lift = 0.25f * (was[k - 1].lift + 2.0f * was[k].lift + was[k + 1].lift);
            m->lay[k].pitch = 0.25f * (was[k - 1].pitch + 2.0f * was[k].pitch + was[k + 1].pitch);
            m->lay[k].roll = 0.25f * (was[k - 1].roll + 2.0f * was[k].roll + was[k + 1].roll);
        }
    }
}

int wiper_arms_lay(WiperArms *m, const float up[3], WiperGlassAt at, void *ctx) {
    LayWork w;
    WiperLay none = {0.0f, 0.0f, 0.0f}, l;
    RubberFit f;
    float a[WIPER_LAY_STEPS + 1], want;
    int k, way, first, laid = 0;
    m->laid = 0;
    if (m->rubbers < 1 || !(m->to - m->from > 0.01f)) return 0;
    memset(&w, 0, sizeof(w));
    w.m = m;
    v3_copy(w.up, up);
    w.sign = v3_dot(up, m->axis) < 0.0f ? -1.0f : 1.0f;
    w.at = at;
    w.ctx = ctx;
    v3_sub(m->line, m->rubber[0].p[WIPER_RUBBER_POINTS - 1], m->rubber[0].p[0]);
    v3_norm(m->line);
    if (!rubber_fit(&w, 0.0f, &none, 1, &w.rest)) return 0;
    if (w.rest.least < -RUBBER_DEEP || w.rest.least > RUBBER_HIGH) return 0;
    memset(m->lay, 0, sizeof(m->lay));
    for (k = 0; k <= WIPER_LAY_STEPS; k++) a[k] = m->from + (m->to - m->from) * (float)k / (float)WIPER_LAY_STEPS;
    /* from the step nearest the model's pose out to both ends, each from the one beside */
    first = (int)((0.0f - m->from) / (m->to - m->from) * (float)WIPER_LAY_STEPS + 0.5f);
    first = first < 0 ? 0 : first > WIPER_LAY_STEPS ? WIPER_LAY_STEPS : first;
    lay_solve(&w, a[first], &m->lay[first]);
    for (way = -1; way <= 1; way += 2) {
        l = m->lay[first];
        for (k = first + way; k >= 0 && k <= WIPER_LAY_STEPS; k += way) {
            laid += lay_solve(&w, a[k], &l);
            m->lay[k] = l;
        }
    }
    if (!laid) return 0;
    lays_smooth(m);
    /* never lower than in the model's pose, nor through the glass */
    want = fmaxf(w.rest.least, RUBBER_GAP);
    for (k = 0; k <= WIPER_LAY_STEPS; k++) {
        if (rubber_fit(&w, a[k], &m->lay[k], 0, &f) && f.least < want) m->lay[k].lift += (want - f.least) * w.sign;
    }
    m->laid = 1;
    return 1;
}
