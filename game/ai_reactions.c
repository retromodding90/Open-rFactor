/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's path and reference lap, its mistakes and reactions (spins, slips, pedals) and the impulses between
   cars. */
#include "ai.h"

#include "apps.h"
#include "common.h"
#include "fsutil.h"
#include "gamerand.h"
#include "garage.h"
#include "loadbar.h"
#include "objects.h"
#include "particles.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "results.h"
#include "rfm.h"
#include "scalar.h"
#include "settings.h"
#include "simthread.h"
#include "spin.h"
#include "track.h"
#include "vehrefs.h"
#include "vfx.h"
#include "water.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

/* The simulation's evaluation at 53 bits on the PC, its exact and transcendental functions on the value as evaluated
   (simeval.h, PORT_AI_FLOAT_EVAL). */
#include "simeval.h"
#include "simvec.h"

#include "ai_internal.h"

/* A waypoint for the remote cars' path (ai_path_at): wp_pos, the unit direction to the next one's wp_pos and that step's
   length, wp_normal; 0 without a next point. */
static int path_wp(int i, float c[3], float dir[3], float *len, float up[3], TrackPoint *p) {
    TrackPoint n;
    float d[3], l;
    int k;
    if (i < 0 || !track_line(i, p) || p->next < 0 || !track_line(p->next, &n)) return 0;
    wp_center(p, c);
    wp_center(&n, d);
    for (k = 0; k < 3; k++) d[k] -= c[k];
    l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(l > 1.0e-4f)) return 0;
    for (k = 0; k < 3; k++) dir[k] = d[k] / l;
    *len = l;
    up[0] = p->nx, up[1] = p->ny, up[2] = p->nz;
    return 1;
}

/* A waypoint's path velocity: the unit chord from point a to point b times its reference profile's speed (+0xD4); 0
   when the chord is nil. */
static void path_chord(int a, int b, float speed, float out[3]) {
    TrackPoint pa, pb;
    float ca[3], cb[3], l;
    int k;
    memset(out, 0, 3 * sizeof(float));
    if (a < 0 || b < 0 || !track_line(a, &pa) || !track_line(b, &pb)) return;
    wp_center(&pa, ca);
    wp_center(&pb, cb);
    for (k = 0; k < 3; k++) cb[k] -= ca[k];
    l = sqrtf(cb[0] * cb[0] + cb[1] * cb[1] + cb[2] * cb[2]);
    if (!(l > 1.0e-4f)) return;
    for (k = 0; k < 3; k++) out[k] = cb[k] / l * speed;
}

int ai_path_at(const float pos[3], int *hint, float vel[3], float up[3]) {
    TrackPoint p, q;
    float c[3], dir[3], len = 0, u[3], cn[3], dn[3], ln, un[3], s, f, va[3], vb[3], sa, sb;
    int i = hint ? *hint : -1, guard, k;
    if (!g_ref_v || g_ref_n <= 0) return 0;
    if (!path_wp(i, c, dir, &len, u, &p)) {
        i = track_nearest_wp(pos, -1, 0);
        if (!path_wp(i, c, dir, &len, u, &p)) return 0;
    }
    /* Back while the place is behind the waypoint, then on while it is past its step. */
    s = (pos[0] - c[0]) * dir[0] + (pos[1] - c[1]) * dir[1] + (pos[2] - c[2]) * dir[2];
    for (guard = 0; s < 0 && guard < 64; guard++) {
        int j = p.prev;
        float s2;
        if (j < 0 || j == i || !path_wp(j, cn, dn, &ln, un, &q)) break;
        s2 = (pos[0] - cn[0]) * dn[0] + (pos[1] - cn[1]) * dn[1] + (pos[2] - cn[2]) * dn[2];
        i = j, p = q, len = ln, s = s2;
        memcpy(c, cn, sizeof(c));
        memcpy(dir, dn, sizeof(dir));
        memcpy(u, un, sizeof(u));
        if (!(s2 < 0)) break;
    }
    for (guard = 0; s > len && guard < 64; guard++) {
        int j = p.next;
        if (j < 0 || !path_wp(j, cn, dn, &ln, un, &q)) break;
        i = j, p = q, len = ln;
        s = (pos[0] - cn[0]) * dn[0] + (pos[1] - cn[1]) * dn[1] + (pos[2] - cn[2]) * dn[2];
        memcpy(c, cn, sizeof(c));
        memcpy(dir, dn, sizeof(dir));
        memcpy(u, un, sizeof(u));
    }
    f = len > 0 ? s / len : 0;
    if (f < 0) f = 0;
    if (f > 1.0f) f = 1.0f;
    if (!track_line(p.next, &q)) return 0;
    sa = i < g_ref_n ? g_ref_v[i] : 0;
    sb = p.next < g_ref_n ? g_ref_v[p.next] : 0;
    /* The waypoint's chord from its previous point to its next one; the next one's from the waypoint to the one after. */
    path_chord(p.prev >= 0 ? p.prev : i, p.next, sa, va);
    path_chord(i, q.next >= 0 ? q.next : p.next, sb, vb);
    for (k = 0; k < 3; k++) vel[k] = va[k] + (vb[k] - va[k]) * f;
    un[0] = q.nx, un[1] = q.ny, un[2] = q.nz;
    for (k = 0; k < 3; k++) up[k] = u[k] + (un[k] - u[k]) * f;
    if (hint) *hint = i;
    return 1;
}

/* The reference time at pos: the point's, its previous' and its next's times, a lap off on the far side of the line for
   a car in timing sector 0 or 2, interpolated along the previous-next chord. */
static float ref_time_at(int w, const float pos[3], int tsec) {
    TrackPoint W, P, N;
    float cw[3], cp[3], cn[3], u[3], l, a, b, tw, tp, tn, T = g_ref_lap;
    int k;
    if (!g_ref_t || w < 0 || w >= g_ref_n || !wp_line(w, &W)) return -1.0f;
    if (W.prev < 0 || W.next < 0 || W.prev >= g_ref_n || W.next >= g_ref_n || !wp_line(W.prev, &P) || !wp_line(W.next, &N)) return g_ref_t[w];
    tw = g_ref_t[w];
    tp = g_ref_t[W.prev];
    tn = g_ref_t[W.next];
    if (tsec == 0) {
        if (aiw_sector(w, &W) == 2) tw -= T;
        if (aiw_sector(W.prev, &P) == 2) tp -= T;
        if (aiw_sector(W.next, &N) == 2) tn -= T;
    } else if (tsec == 2) {
        if (aiw_sector(w, &W) == 0) tw += T;
        if (aiw_sector(W.prev, &P) == 0) tp += T;
        if (aiw_sector(W.next, &N) == 0) tn += T;
    }
    wp_center(&W, cw);
    wp_center(&P, cp);
    wp_center(&N, cn);
    for (k = 0; k < 3; k++) u[k] = cn[k] - cp[k];
    l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (!(l > 0)) return tw;
    for (k = 0; k < 3; k++) u[k] /= l;
    a = (cw[0] - cp[0]) * u[0] + (cw[1] - cp[1]) * u[1] + (cw[2] - cp[2]) * u[2];
    b = (pos[0] - cp[0]) * u[0] + (pos[1] - cp[1]) * u[1] + (pos[2] - cp[2]) * u[2];
    if (!(b > 0)) return tp;
    if (b < a) return tp + (tw - tp) * (b / a);
    if (b >= l) return tn;
    return tw + (tn - tw) * ((b - a) / (l - a));
}

int ai_track_here(const float pos[3], int tsec, AiTrackHere *o) {
    TrackPoint p, q;
    float c[3], cn[3];
    int w, k;
    memset(o, 0, sizeof(*o));
    o->wp = -1;
    o->ref_t = -1.0f;
    w = nearest_branch(pos[0], pos[2], -1);
    if (w < 0 || !wp_line(w, &p)) return 0;
    o->wp = w;
    o->branch = p.branch;
    o->sector = aiw_sector(w, &p);
    wp_center(&p, c);
    o->lat = (pos[0] - c[0]) * p.px + (pos[1] - c[1]) * p.py + (pos[2] - c[2]) * p.pz;
    o->road_l = p.width_l;
    o->road_r = p.width_r;
    o->cut_l = p.cut_l;
    o->cut_r = p.cut_r;
    if (p.next >= 0 && wp_line(p.next, &q)) {
        wp_center(&q, cn);
        for (k = 0; k < 3; k++) o->to_next[k] = cn[k] - c[k];
    }
    wp_dir(w, &p, o->dir);
    o->ref_t = ref_time_at(w, pos, tsec);
    o->v_prof = g_ref_v && w < g_ref_n ? g_ref_v[w] : 0;
    return 1;
}

float ai_ref_lap(void) {
    return g_ref_lap;
}

/* Steps 3 and 4 of the player's reference profile (spec_speed 3.2, spec_penalites 3.2.1) from the backward pass in v:
   the forward pass with the acceleration of each earlier point, then the times, each point's the previous one's plus
   the 3D step over the mean of the two speeds; a point nearer the start of the lap than its previous one starts again
   from its own lap distance. The reference lap is the longest time of branch 0. */
void ref_build(const float *v_back, int n) {
    int i;
    free(g_ref_v);
    free(g_ref_t);
    g_ref_v = xmalloc(sizeof(float) * (size_t)n);
    g_ref_t = xmalloc(sizeof(float) * (size_t)n);
    g_ref_n = n;
    g_ref_lap = 0;
    memcpy(g_ref_v, v_back, sizeof(float) * (size_t)n);
    for (i = 0; i < n; i++) {
        int cur = i, guard = 0;
        while (guard++ < n) {
            TrackPoint p, q;
            int nxt;
            float v, ds, a0, vm, a1, vn;
            if (!wp_line(cur, &p) || p.next < 0 || p.next >= n) break;
            nxt = p.next;
            if (!wp_line(nxt, &q) || q.prev != cur) break;
            v = g_ref_v[cur];
            ds = g_len3[cur];
            if (!(v > 0.1f) || !(ds > 0.01f)) break;
            a0 = accel_at(v, g_kap[0][cur], cur);
            vm = v + 0.5f * a0 * ds / v;
            if (!(vm > 0.1f)) break;
            a1 = accel_at(vm, g_kap[0][cur], cur);
            vn = v + a1 * ds / vm;
            if (!(vn > 0) || vn >= g_ref_v[nxt]) break;
            g_ref_v[nxt] = vn;
            cur = nxt;
        }
    }
    for (i = 0; i < n; i++) g_ref_t[i] = -1.0f;
    for (i = 0; i < n; i++) {
        int cur = i, guard = 0;
        while (cur >= 0 && cur < n && guard++ <= n) {
            TrackPoint p, a;
            float avg;
            if (g_ref_t[cur] >= 0 || !wp_line(cur, &p) || p.prev < 0 || p.prev >= n || !wp_line(p.prev, &a)) break;
            avg = 0.5f * (g_ref_v[p.prev] + g_ref_v[cur]);
            if (aiw_score(p.prev, &a) <= aiw_score(cur, &p)) {
                float dx = p.x - a.x, dy = p.y - a.y, dz = p.z - a.z, t;
                if (g_ref_t[p.prev] < 0) break;
                t = g_ref_t[p.prev];
                if (avg > 0) t += sqrtf(dx * dx + dy * dy + dz * dz) / avg;
                g_ref_t[cur] = t;
                if (p.branch == 0 && g_ref_lap < t) g_ref_lap = t;
            } else {
                g_ref_t[cur] = avg > 0 ? aiw_score(cur, &p) / avg : 0;
            }
            cur = p.next;
        }
    }
}

int spin_passes(void) {
    PhysProbe pr;
    float w;
    int n = AV->passes > 0 ? AV->passes : 1;
    phys_probe(&pr);
    w = sqrtf(pr.local_rot[0] * pr.local_rot[0] + pr.local_rot[1] * pr.local_rot[1] + pr.local_rot[2] * pr.local_rot[2]);
    if (AV->spin > 0 && w > AV->spin) n += 1;
    return n;
}

/* Four windows, one of them at random, once the cooldown has passed.
   Default mistakes of 0 never arms one. Composure scales only the wait. */
void arm_mistake(Bot *b) {
    float scale, span;
    int which;
    /* None while learning (the game tests its learning flag first). */
    if (g_learning || !(g_mistakes > 0.01f) || b == &g_bot[PL_ID]) return;
    /* A session's first mistake waits 0..29 s plus 30 / AI Mistakes. */
    if (!b->mistake_armed) {
        /* The placement's schedule: the wait stored as a float, then the session's double + the wait at 53 bits. */
        float wait = (float)(game_rand() % 30) + 30.0f / g_mistakes;
        b->mistake_armed = 1;
        b->mistake_next = g_clock_s + wait;
        return;
    }
    if (!(g_ai_clock > b->mistake_next)) return;
    scale = g_mistakes >= 1.0f ? g_mistakes : 1.0f;
    span = (float)(game_rand() % 500) * 0.01f;
    which = game_rand() % 4;
    if (which == 0) b->shove_until = g_ai_clock + scale * 0.75f;
    else if (which == 1) b->margin_until = g_ai_clock + scale * span;
    else if (which == 2) b->half_thr_until = g_ai_clock + scale * span;
    else b->half_brk_until = g_ai_clock + scale * span;
    b->mistake_next = g_ai_clock + (((float)(game_rand() % 25 + 1) * b->composure * 0.06f) + 50.0f) / g_mistakes;
}

/* 0.7 on the weaker of two values, 0.3 on the other. */
static float axle_mix(float a, float b) {
    return a < b ? a * 0.7f + b * 0.3f : b * 0.7f + a * 0.3f;
}

/* The 50 N lock (at every tick of the pedals' block, before the passes of B and A and whatever the placement's second):
   the least of the four wheels' loads under 50 N sets the deadline +0x3E6C to the tick's clock + 5 dt, the slip
   reaction frozen while the clock is at or below it (slip_reaction); a placement sets it to -1. The clock of the tick 5
   dt later is that deadline (0.125 s is a whole number of the float clock's steps, the float dt x 5 rounds to it): the
   game freezes the detecting tick and the five after it. */
void slip_freeze_mark(Bot *b, float dt) {
    float fz[4];
    int k;
    phys_wheel_load(fz);
    for (k = 0; k < 4; k++) {
        if (fz[k] < 50.0f) {
            b->slip_until = g_ai_clock + dt * 5.0f;
            break;
        }
    }
}

/* Throttle against tyre slip, after the two pedal passes. With F, R the front and rear grip blends
   and U the front tyre use blend (at most 1):
   - oversteer (R under 0.9 above 12 m/s): the throttle moves toward the holding throttle, all the
     way when F is under 0.75, else by (1 - R/0.9);
   - front prediction P = 1 - dU V / Rp (dU the rise of U since the last step): with P >= U above
     10 m/s the throttle is scaled by F^2, and again by F^2 when that is under the ceiling, which then
     takes the value; with P < U and U rising, the throttle drops by 5 min(V/60, 1)(P - U), twice
     when under the ceiling;
   - the ceiling caps the throttle and climbs each step by (1 - U) Rt / V, held to 0.02..1.
   A wheel under 50 N freezes the oversteer, the front-wheel drive's cut and the prediction (slip_freeze_mark). */
void slip_reaction(Bot *b, float *thr) {
    AiVeh *const AV = veh_sel(b);
    float g[4], u[4], F, R, Ur, U, V = b->speed, d;
    int frozen;
    phys_wheel_grip(g);
    phys_wheel_use(u);
    F = axle_mix(g[0], g[1]);
    R = axle_mix(g[2], g[3]);
    Ur = axle_mix(u[0], u[1]);
    U = Ur > 1.0f ? 1.0f : Ur;
    /* Frozen while the AI's clock is at or below the deadline (the clock of the tick compared with +0x3E6C, at or below
       it skips the block). */
    frozen = g_ai_clock <= b->slip_until;
    if (!frozen) {
        if (R < 0.9f && (V > 12.0f || b->slip_n > 0)) {
            float neutral = phys_neutral_throttle();
            if (F < 0.75f) {
                if (neutral < *thr) *thr = neutral;
            } else if (neutral < *thr) {
                *thr += (neutral - *thr) * (1.0f - R / 0.9f);
            }
        }
        /* Front-wheel drive: no throttle while the fronts slide and the rears hold. */
        if (PT->drive == 2 && 0.5f * (g[0] + g[1]) < 0.9f && V > 15.0f && 0.5f * (g[2] + g[3]) > 0.9f) *thr = 0;
        {
            float du = Ur - b->u_prev, P;
            if (du < 0) du = 0;
            P = 1.0f - du * V / AV->rp;
            if (P >= Ur) {
                if (V > 10.0f) {
                    *thr *= F * F;
                    if (*thr <= b->thr_cap) {
                        *thr *= F * F;
                        b->thr_cap = *thr;
                    }
                }
            } else if (Ur > b->u_prev) {
                float m = V / 60.0f > 1.0f ? 1.0f : V / 60.0f;
                *thr += 5.0f * m * (P - Ur);
                if (*thr < 0) *thr = 0;
                if (*thr <= b->thr_cap) {
                    *thr += 5.0f * m * (P - Ur);
                    if (*thr < 0) *thr = 0;
                    b->thr_cap = *thr;
                }
            }
        }
    }
    /* The use kept for the next tick's prediction is the blend before its cap (the capped one, written after it at
       +0x3E7C, is read by nothing before the next tick writes that field again). */
    b->u_prev = Ur;
    if (b->thr_cap < *thr) *thr = b->thr_cap;
    d = (1.0f - U) * AV->rt / (V > 1.0f ? V : 1.0f);
    if (d < 0.02f) d = 0.02f;
    if (d > 1.0f) d = 1.0f;
    b->thr_cap += d;
    if (b->thr_cap > 1.0f) b->thr_cap = 1.0f;
}

/* One pedal pass: it can only close the throttle and add brake. Bands: outer = max(available deceleration,
   0.1) x brake scale, inner = max(coasting deceleration, 0.05) x brake scale (the outer at least that),
   throttle = max(available acceleration, 0.1) x throttle scale. Full brake is the pedal where the tyres
   saturate. Between the inner band and zero the throttle eases from the holding throttle; front-wheel
   drive cars use 1 m/s bands. */
void pedal_pass(float error, float a3, float a4, const Bot *b, float coast, float hold, float bmax, int fwd,
                float *throttle, float *brake) {
    float t, k;
    if (fwd) {
        if (error < -1.0f) {
            t = 0;
            k = bmax;
        } else if (error <= 0) {
            t = 0;
            k = bmax * -error;
        } else if (error < 1.0f) {
            t = hold * error;
            k = 0;
        } else {
            float u = sim_fminf(error - 1.0f, 1.0f);
            t = u + (1.0f - u) * hold;
            k = 0;
        }
    } else {
        float outer = sim_fmaxf(b->b_dec, 0.1f) * a4, inner = sim_fmaxf(coast, 0.05f) * a4, band = sim_fmaxf(b->a_m, 0.1f) * a3;
        if (inner > outer) outer = inner;
        if (error < -outer) {
            t = 0;
            k = bmax;
        } else if (error < -inner) {
            t = 0;
            k = bmax * -(error + inner) / (outer - inner > 1.0e-4f ? outer - inner : 1.0e-4f);
        } else if (error < 0) {
            t = hold * (1.0f + error / inner);
            k = 0;
        } else if (error < band) {
            float u = error / band;
            t = u + (1.0f - u) * hold;
            k = 0;
        } else {
            t = 1.0f;
            k = 0;
        }
    }
    if (t > *throttle) t = *throttle;
    if (k < *brake) k = *brake;
    *throttle = t < 0 ? 0 : (t > 1.0f ? 1.0f : t);
    *brake = k < 0 ? 0 : (k > 1.0f ? 1.0f : k);
}

/* Newest sample weight w0, the one before w1, the oldest w2. */
float blend3(float hist[3], int i, float now, float w0, float w1, float w2, float div) {
    hist[i] = now;
    return (hist[i] * w0 + hist[(i + 2) % 3] * w1 + hist[(i + 1) % 3] * w2) / div;
}

/* A waiting car's pedals (the game's controller states 0 to 4: the waiting block in place of the driving blocks, then
   the tick's output smoothing as for a car driving): the tick's throttle and brake go through the (3, 2, 1)/6
   histories, the brake no lower than the tick's, and the histories' index moves on. A car waiting brake on thus leaves
   with the brake 0.5, then 0.17 (the real game's recordings 037 and 039 at the green, the player's car in its
   garage). */
void wait_pedals(Bot *b, float *thr, float *brk) {
    int slot = b->hist_i;
    float t, k;
    if (slot < 0 || slot > 2) slot = 0;
    t = blend3(b->thr_hist, slot, *thr, 3.0f, 2.0f, 1.0f, 6.0f);
    k = blend3(b->brk_hist, slot, *brk, 3.0f, 2.0f, 1.0f, 6.0f);
    if (k < b->brk_hist[slot]) k = b->brk_hist[slot];
    b->hist_i = (slot + 1) % 3;
    *thr = t < 0 ? 0 : t > 1.0f ? 1.0f : t;
    *brk = k < 0 ? 0 : k > 1.0f ? 1.0f : k;
}

/* Impulses another car owes: summed until the receiving car steps. */
/* The multiplayer's share of a contact to a remote car (ai_set_remote_kick), and the car whose pass gave the impulses
   being routed (-1 the player's car, -2 the safety car, else the AI index). */
AiRemoteKickFn g_remote_kick_fn;
int g_react_by = -1;

static void push_impulse(int index, const float imp[3], const float pt[3], const float move[3]);

void ai_push_impulse(int index, const float imp[3], const float pt[3]) {
    push_impulse(index, imp, pt, 0);
}

/* move: a remote car's share of the contact's depth (world m), else 0. */
static void push_impulse(int index, const float imp[3], const float pt[3], const float move[3]) {
    Bot *b;
    int k;
    if (index < 0 || (index >= g_count && !(index == PL_ID && g_pl_ai))) return;
    b = &g_bot[index];
    if (index < g_count && b->remote) {
        /* A remote car (spec_contact 8 point 4): its change of velocity from the impulse, Dv = J / m and
           Dw = I^-1 (r x J) on its principal moments, to the network's prediction of it (which keeps 75 %). */
        PhysRival r;
        float dv[3], dw[3], cg[3], arm[3], t[3], tl[3];
        if (!g_remote_kick_fn || !b->car) return;
        memset(&r, 0, sizeof(r));
        phys_state_rival(b->car, &r);
        if (!(r.mass > 1.0f)) return;
        for (k = 0; k < 3; k++) {
            dv[k] = imp[k] / r.mass;
            cg[k] = r.pos[k] + r.rot[k] * r.cg[0] + r.rot[3 + k] * r.cg[1] + r.rot[6 + k] * r.cg[2];
            arm[k] = pt[k] - cg[k];
        }
        t[0] = arm[1] * imp[2] - arm[2] * imp[1];
        t[1] = arm[2] * imp[0] - arm[0] * imp[2];
        t[2] = arm[0] * imp[1] - arm[1] * imp[0];
        for (k = 0; k < 3; k++) {
            float in = r.inertia[k] > 1.0e-3f ? r.inertia[k] : 1.0e-3f;
            tl[k] = (r.rot[3 * k] * t[0] + r.rot[3 * k + 1] * t[1] + r.rot[3 * k + 2] * t[2]) / in;
        }
        for (k = 0; k < 3; k++) dw[k] = r.rot[k] * tl[0] + r.rot[3 + k] * tl[1] + r.rot[6 + k] * tl[2];
        g_remote_kick_fn(index, g_react_by, dv, dw, move);
        return;
    }
    for (k = 0; k < 3; k++) {
        b->pend_imp[k] = b->pend_on ? b->pend_imp[k] + imp[k] : imp[k];
        b->pend_pt[k] = pt[k];
    }
    b->pend_on = 1;
}

void route_reactions(void) {
    PhysReaction r[g_count + 2];
    int n = phys_take_reactions(r, g_count + 2), i, k;
    for (i = 0; i < n; i++) {
        if (r[i].id < 0) {
            for (k = 0; k < 3; k++) {
                g_player_imp[k] = g_player_pend ? g_player_imp[k] + r[i].impulse[k] : r[i].impulse[k];
                g_player_pt[k] = r[i].point[k];
            }
            g_player_pend = 1;
        } else {
            push_impulse(r[i].id, r[i].impulse, r[i].point, r[i].move);
        }
    }
}

/* The ticks on which an AI car meets the other AI cars (spec_contact 1.2, spec_annexes_physique 9.3): every
   round(40 / R) ticks of 1/40 s, R = AI to AI Collision Rate of the PLR (default 20, 1 to 40; the FPU's rounding, a
   half to even): 20 Hz by default. The player is met at every tick. */
int g_aiai_due = 1;
/* The player's car is in the game's collision set: it steps and the general pass runs at its 9th steps
   (ai_general_pass); its state is g_hold during the tick. PL_HUMAN names it as the car of a pass. */
int g_coll_player;
