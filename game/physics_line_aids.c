/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The player's driving aids that follow the AIW line (spec_aides 3 to 7, spec_freins_moteur 4.4): steering help,
   braking help, spin recovery and the automatic drive into the pits. */
#include "physics.h"
#include "gamerand.h"

#include "common.h"
#include "deform.h"
#include "mbody.h"
#include "fsutil.h"
#include "garage.h"
#include "port.h"
#include "settings.h"
#include "spin.h"
#include "track.h"
#include "upfile.h"
#include "vehrefs.h"
#include "water.h"

#ifndef PHYS_HARNESS
#include "prof.h"
#endif

#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */
#include "simreal.h"

/* The simulation's evaluation at 53 bits on the PC, its exact and transcendental functions on the value as evaluated
   (simeval.h, PORT_AI_FLOAT_EVAL). */
#include "simeval.h"
#include "simvec.h"

#include "physics_internal.h"

/* ---------- the player's aids that follow the AIW line (spec_aides 3 to 7, spec_freins_moteur 4.4) ---------- */

int g_pass_player; /* the pass is the player's (integrate without direct steering) */

int line_wp(int i, LineWp *o) {
    PhysWaypoint p, q;
    preal d[3], l;
    int k;
    memset(&p, 0, sizeof(p));
    if (!g_line.get || i < 0 || !g_line.get(i, &p)) return 0;
    for (k = 0; k < 3; k++) {
        o->e[k] = p.e[k];
        o->wp[k] = p.wp[k];
        o->perp[k] = p.perp[k];
        o->dir[k] = 0;
    }
    o->wl = p.width_l;
    o->wr = p.width_r;
    o->vb = p.v_brake;
    o->wet = p.wet;
    o->prev = p.prev;
    o->next = p.next;
    o->len = 0;
    if (p.next >= 0 && g_line.get(p.next, &q)) {
        for (k = 0; k < 3; k++) d[k] = q.e[k] - p.e[k];
        l = PR_SQRT(PDOT3(d, d));
        o->len = l;
    } else if (p.prev >= 0 && g_line.get(p.prev, &q)) {
        for (k = 0; k < 3; k++) d[k] = p.e[k] - q.e[k];
        l = PR_SQRT(PDOT3(d, d));
    } else {
        return 1;
    }
    if (l > PR(1.0e-6)) {
        for (k = 0; k < 3; k++) o->dir[k] = d[k] / l;
    }
    return 1;
}

/* The point the aids that follow the line measure from: the game reads the body's position (body + 4), which is its
   centre of mass (the feelers are set from it, spec_collisions_joueur 4.2), not the model's origin: the CG in world
   space. */
static void aid_point(const Car *c, preal x[3]) {
    int k;
    PTO_WORLD(c->pl_rot, c->pl_cg, x);
    for (k = 0; k < 3; k++) x[k] += c->pl_pos[k];
}

/* The waypoint nearest the car's CG (spec_aides 0), one cache per use (0 Brake and Steering Help, 1 Spin Recovery, 2
   the wheels' wetness), looked for again only once the CG has moved more than 0.1 m (0.25 m for the wetness,
   spec_annexes_physique 6.5). -1 without a line. On the PC the game's tests of caches 0 and 1: the squared distance in
   its orders against the double 0.1 x 0.1 (0.010000000000000002); g_near_new says whether the call looked for it again
   (the line point below reads the CG's float then). */
#if !PR_FLOAT
int g_near_new;
#endif
int line_near(Car *c, int slot) {
    AidState *a = &c->aid;
    preal x[3], d[3];
    int k;
    if (!g_line.nearest || !g_line.get) return -1;
    aid_point(c, x);
    for (k = 0; k < 3; k++) d[k] = x[k] - a->near_at[slot][k];
#if PR_FLOAT
    if (a->near_wp[slot] >= 0 && PDOT3(d, d) <= (slot == 2 ? PR(0.0625) : PR(0.01))) return a->near_wp[slot];
#else
    {
        preal dd = slot == 0 ? (d[2] * d[2] + d[1] * d[1]) + d[0] * d[0] : slot == 1 ? (d[0] * d[0] + d[2] * d[2]) + d[1] * d[1] : PDOT3(d, d);
        g_near_new = 0;
        if (a->near_wp[slot] >= 0 && dd <= (slot == 2 ? PR(0.0625) : PR(0.010000000000000002))) return a->near_wp[slot];
        g_near_new = 1;
    }
#endif
    {
        float xf[3] = {(float)x[0], (float)x[1], (float)x[2]};
        a->near_wp[slot] = g_line.nearest(xf, a->near_wp[slot]);
    }
    PCOPY(a->near_at[slot], x, 3);
    return a->near_wp[slot];
}

/* The neighbour of the nearest waypoint w0 for a value interpolated on the line at x (spec_aides 0): with
   p = (E - x).dir, the previous one at p / its length when p >= 0, else the next one at -p / the length of w0; f is
   held to [0, 1]. The Vita's; the PC's is line_pt's, below. */
#if PR_FLOAT
static int line_nb(const LineWp *w0, const preal x[3], LineWp *nb, preal *f) {
    preal d[3], p;
    int k;
    for (k = 0; k < 3; k++) d[k] = w0->e[k] - x[k];
    p = PDOT3(d, w0->dir);
    if (p >= 0) {
        if (!line_wp(w0->prev, nb)) return 0;
        *f = nb->len > PR(1.0e-6) ? p / nb->len : 0;
    } else {
        if (!line_wp(w0->next, nb)) return 0;
        *f = w0->len > PR(1.0e-6) ? -p / w0->len : 0;
    }
    *f = PR_FMIN(PR(1.0), PR_FMAX(PR(0.0), *f));
    return 1;
}
#else
/* The line point of Brake Help and Steering Help on the PC, as the game works it out once per step (spec_multicorps
   29). x the CG: its double when the cache held at the step's first look (g_line_cg_f 0), the float the game searched
   with when it looked again; p = (E - x).dir in the game's order, kept as a float; f the neighbour's share, p / its
   length (the previous one) or -(p x (1 / w0's length)) (the next one), held to [0, 1]; the aim's offset, half the
   car's offset from the line ((x - E).perp in the game's order) at w0 and its neighbour, x as o0 + (o1 - o0) f from
   w0's double and z as (o1 - o0) f + o0 from its float, both stored as floats; the braking speed interpolated as the
   port's line_nb (the port's checks of an unknown speed). */
int g_line_cg_f;

typedef struct LinePt {
    LineWp w0, nb;
    int have_nb;
    preal x[3], p, f, off[3], vb;
} LinePt;

static int line_pt(Car *c, LinePt *o) {
    preal t[3], a0, a1, o0x, o0z;
    int n = line_near(c, 0), k;
    if (n < 0 || !line_wp(n, &o->w0)) return 0;
    aid_point(c, o->x);
    if (g_line_cg_f)
        for (k = 0; k < 3; k++) o->x[k] = PR_F32(o->x[k]);
    for (k = 0; k < 3; k++) t[k] = o->w0.e[k] - o->x[k];
    o->p = PR_F32((t[1] * o->w0.dir[1] + t[2] * o->w0.dir[2]) + t[0] * o->w0.dir[0]);
    for (k = 0; k < 3; k++) t[k] = o->x[k] - o->w0.e[k];
    a0 = ((t[1] * o->w0.perp[1] + t[2] * o->w0.perp[2]) + t[0] * o->w0.perp[0]) * PR(0.5);
    o0x = a0 * o->w0.perp[0];
    o->off[1] = PR_F32(a0 * o->w0.perp[1]);
    o0z = PR_F32(a0 * o->w0.perp[2]);
    o->f = 0;
    if (o->p >= 0) {
        o->have_nb = line_wp(o->w0.prev, &o->nb);
        if (o->have_nb && o->nb.len > PR(1.0e-6)) o->f = o->p / o->nb.len;
    } else {
        o->have_nb = line_wp(o->w0.next, &o->nb);
        if (o->have_nb && o->w0.len > PR(1.0e-6)) o->f = -(o->p * (PR(1.0) / o->w0.len));
    }
    o->f = PR_FMIN(PR(1.0), PR_FMAX(PR(0.0), o->f));
    if (o->have_nb) {
        for (k = 0; k < 3; k++) t[k] = o->x[k] - o->nb.e[k];
        a1 = ((t[1] * o->nb.perp[1] + t[2] * o->nb.perp[2]) + t[0] * o->nb.perp[0]) * PR(0.5);
        o->off[0] = PR_F32(o0x + (a1 * o->nb.perp[0] - o0x) * o->f);
        o->off[2] = PR_F32((a1 * o->nb.perp[2] - o0z) * o->f + o0z);
    } else {
        o->off[0] = PR_F32(o0x);
        o->off[2] = o0z;
    }
    o->vb = o->w0.vb;
    if (o->vb >= 0 && o->have_nb && o->nb.vb >= 0) o->vb += o->f * (o->nb.vb - o->vb);
    return 1;
}
#endif

/* Angle (rad) from the car's nose to the direction t, both on the ground plane, > 0 towards the car's right: the
   Vita's form of Steering Help's and Spin Recovery's headings (the PC takes the game's two arctangents). */
#if PR_FLOAT
static preal nose_angle(const Car *c, const preal t[3]) {
    preal f = -(c->pl_rot[6] * t[0] + c->pl_rot[8] * t[2]), r = -(c->pl_rot[0] * t[0] + c->pl_rot[2] * t[2]);
    return PR_ATAN2(r, f);
}
#endif

/* Autopit's pull towards the stall (spec_aides 7.5): b, the stall's lateral offset from the line at the waypoint
   nearest it, found once per stall; the share of b the aim takes at d metres before the stall, with Lambda = 2 |b| +
   11.5: all of it from 0 to 7.5 m, a quarter cosine out to Lambda before and to 7.5 - Lambda after. b kept as the game
   keeps it, a double of the player's object (+748), the cosines' pi the double. */
static preal g_stall_b;
static float g_stall_b_at[3];
int g_stall_b_ok;

static preal stall_b(void) {
    if (!g_stall_b_ok || g_stall_b_at[0] != g_ctx.stall[0] || g_stall_b_at[1] != g_ctx.stall[1] || g_stall_b_at[2] != g_ctx.stall[2]) {
        LineWp w;
        preal d[3];
        int n = g_line.nearest ? g_line.nearest(g_ctx.stall, -1) : -1, k;
        g_stall_b = 0;
        if (n >= 0 && line_wp(n, &w)) {
            for (k = 0; k < 3; k++) d[k] = g_ctx.stall[k] - w.e[k];
            g_stall_b = PDOT3(d, w.perp);
        }
        PMEMCPY(g_stall_b_at, g_ctx.stall, sizeof(g_stall_b_at));
        g_stall_b_ok = 1;
    }
    return g_stall_b;
}

static preal stall_share(preal d, preal b) {
    preal lam = PR(2.0) * PR_FABS(b) + PR(11.5), w = PR(2.0) * (lam - PR(7.5));
    if (d > 0 && d < PR(7.5)) return PR(1.0);
    if (d >= PR(7.5) && d < lam) return PR_COS(PL_PI * (d - PR(7.5)) / w);
    if (d > PR(7.5) - lam && d <= 0) return PR_COS(PL_PI * d / w);
    return 0;
}

/* Steering Help's command towards the line (spec_aides 3.1, 3.2). The aim is reach = 3 + 0.29 max(0, V.dir) m along
   the line from the nearest waypoint, x the car's CG: E itself when it is that far ahead (p = (E - x).dir), else
   waypoint by waypoint, then straight on along the last one's direction. The stop test adds a length to the distance
   walked: first |dir| (1), then the length of the segment just left (the game's), so it may stop a waypoint early and
   the straight part makes up for it; a walk that ends on a waypoint without a next one, or after a segment of no
   length, aims at that waypoint's E. The aim moves aside by half the car's offset from the line (taken at the nearest
   waypoint and its neighbour, interpolated): the car closes on the line by halves; with Autopit towards its stall, by
   `pull` metres (share x b) instead. h = (angle from the nose to the aim) / L, held to [-1, 1] (> 0 to the right: the
   help turns towards the aim); it fades under 1 m/s forward and turns over in reverse (w the speed along the car's
   rear axis: h -w h for w in (-1, 1], -h above 1). 0 without the line. */
static int steer_line_h(Car *c, preal lock, int use_pull, preal pull, preal *h_out) {
    LineWp w0, cur, nx;
    preal x[3], aim[3], reach, p, s, left, f = 0, h, w;
    int k, guard;
#if PR_FLOAT
    LineWp nb;
    preal t[3];
    int n = line_near(c, 0), have_nb;
    if (n < 0 || !line_wp(n, &w0)) return 0;
    aid_point(c, x);
    reach = PR(3.0) + PR(0.29) * PR_FMAX(PR(0.0), PDOT3(c->pl_vel, w0.dir));
    for (k = 0; k < 3; k++) t[k] = w0.e[k] - x[k];
    p = PDOT3(t, w0.dir);
#else
    /* The line point as the game works it out (line_pt): p a float, the offset's floats; reach from the velocity's
       floats (the game's store). */
    LinePt lp;
    preal vf[3];
    if (!line_pt(c, &lp)) return 0;
    w0 = lp.w0;
    aid_point(c, x);
    for (k = 0; k < 3; k++) vf[k] = PR_F32(c->pl_vel[k]);
    reach = PR(3.0) + PR(0.29) * PR_FMAX(PR(0.0), PDOT3(vf, w0.dir));
    p = lp.p;
    f = lp.f;
#endif
    if (p >= reach) {
        PCOPY(aim, w0.e, 3);
    } else {
        left = PL_FD(PR_SQRT(PDOT3(w0.dir, w0.dir)), PR_SQRT((w0.dir[1] * w0.dir[1] + w0.dir[2] * w0.dir[2]) + w0.dir[0] * w0.dir[0]));
        s = p;
        cur = w0;
        for (guard = 0; guard < 256 && s + left < reach && cur.next >= 0 && line_wp(cur.next, &nx); guard++) {
            s += cur.len;
            left = cur.len;
            cur = nx;
        }
        if (cur.next < 0 || left == 0) {
            PCOPY(aim, cur.e, 3);
        } else {
            for (k = 0; k < 3; k++) aim[k] = PR_F32(cur.e[k] + cur.dir[k] * (reach - s)); /* the game's float */
        }
    }
#if PR_FLOAT
    have_nb = line_nb(&w0, x, &nb, &f);
    {
        preal d0[3], d1[3], a0, a1, o0, o1;
        for (k = 0; k < 3; k++) {
            d0[k] = x[k] - w0.e[k];
            d1[k] = have_nb ? x[k] - nb.e[k] : 0;
        }
        a0 = use_pull ? pull : PR(0.5) * PDOT3(d0, w0.perp);
        a1 = use_pull ? pull : PR(0.5) * PDOT3(d1, nb.perp);
        for (k = 0; k < 3; k++) {
            o0 = a0 * w0.perp[k];
            o1 = have_nb ? a1 * nb.perp[k] : o0;
            aim[k] += o0 + f * (o1 - o0);
        }
    }
#else
    /* The offset the game stores as floats; Autopit's pull interpolated as the port's (the game takes w0's perp alone:
       roadmap). */
    for (k = 0; k < 3; k++) {
        preal o = lp.off[k];
        if (use_pull) {
            preal o0 = pull * w0.perp[k], o1 = lp.have_nb ? pull * lp.nb.perp[k] : o0;
            o = PR_F32(o0 + f * (o1 - o0));
        }
        aim[k] += o;
    }
#endif
#if PR_FLOAT
    for (k = 0; k < 3; k++) t[k] = aim[k] - x[k];
    h = lock > PR(1.0e-4) ? nose_angle(c, t) / lock : 0;
#else
    /* The game's heading: the nose's heading less the aim's, two arctangents, from the aim's and the CG's floats (the
       CG's whatever the cache), brought into the half turns with the floats pi and 2 pi (3.1415927, 6.2831855), times
       the lock's inverse. */
    {
        preal dl = PR_ATAN2(-c->pl_rot[8], -c->pl_rot[6]) - PR_ATAN2(aim[2] - PR_F32(x[2]), aim[0] - PR_F32(x[0]));
        if (dl > PR_F32(3.14159265)) dl -= PR_F32(6.2831853);
        else if (dl < -PR_F32(3.14159265)) dl += PR_F32(6.2831853);
        h = lock > PR(1.0e-4) ? dl * (PR(1.0) / lock) : 0;
    }
#endif
    h = PR_FMIN(PR(1.0), PR_FMAX(-PR(1.0), h));
    /* The fade's speed along the car's rear axis, in the game's order on the PC. */
    w = PL_FD(PDOT3(c->pl_vel, c->pl_rot + 6), (c->pl_rot[8] * c->pl_vel[2] + c->pl_rot[7] * c->pl_vel[1]) + c->pl_rot[6] * c->pl_vel[0]);
    if (w > -PR(1.0)) h = w <= PR(1.0) ? -h * w : -h;
    *h_out = h;
#ifdef PHYS_HARNESS
    g_aprobe.sh_h = h;
#endif
    return 1;
}

/* Steering Help (spec_aides 3.3 to 3.5): the command u1 the rack takes, from the driver's u, the lock L and the factor
   phi' of the call. Levels 1 and 2: a = min(theta / L, phi'), theta 9.5 or 6.5 degrees; u1 = u max(|h|, a) when u and h
   have the same sign, else u a: the driver steers theta by himself, more only towards the line. Level 3: u1 = h + u rho,
   rho = max(phi', h + 0.15) for u < 0, max(phi', 0.15 - h) else, held to [-1, 1]; in the pit lane the driver is ignored:
   u1 = h x (distance from the CG to the garage spot - GarageDepth + 0.5, held to [0, 1]). Without the line, u phi'. */
preal steer_help(Car *c, int level, int use_pull, preal pull) {
    preal u = c->steer_u, lock = c->steer_l, phi = c->steer_phi, h, u1;
    if (!steer_line_h(c, lock, use_pull, pull, &h)) return c->steer_u1;
    if (level >= 3) {
        if (c->dmg.pit_lane) {
            preal g = PR(1.0);
            if (g_ctx.garage_ok) {
                preal d[3];
                int k;
                aid_point(c, d);
                for (k = 0; k < 3; k++) d[k] -= g_ctx.garage[k];
                g = PR_FMIN(PR(1.0), PR_FMAX(PR(0.0), PR_SQRT(PDOT3(d, d)) - g_ctx.garage_depth + PR(0.5)));
            }
            u1 = h * g;
        } else {
            preal rho = u < 0 ? PR_FMAX(phi, h + PR(0.15)) : PR_FMAX(phi, PR(0.15) - h);
            u1 = PR_FMIN(PR(1.0), PR_FMAX(-PR(1.0), h + u * rho));
        }
    } else {
        /* theta / L as the game works it out: the lock's inverse x theta x 0.017453292519943295 (1 / L the step's); in
           float the port's theta pi / 180 / L, to the bit. */
        preal a = lock > PR(1.0e-4) ? PR_FMIN(PL_FD((level == 1 ? PR(9.5) : PR(6.5)) * PR(3.14159265) / PR(180.0) / lock,
                                                    PR(1.0) / lock * (level == 1 ? PR(9.5) : PR(6.5)) * PL_DEG), phi) : phi;
        u1 = ((u > 0 && h > 0) || (u < 0 && h < 0)) ? u * PR_FMAX(PR_FABS(h), a) : u * a;
    }
    return u1;
}

/* Brake Help (spec_aides 4.1 to 4.3, spec_freins_moteur 4.4) on the pedals T and B, measured from the car's CG. V_ref,
   the line's braking speed (the profile's backward pass, waypoint +0xD0) interpolated at the CG between the nearest
   waypoint and its neighbour; on a wet track (spec_annexes_physique 6.6), with w the mean of the two wetnesses and rho
   the car's wet / dry ratio, k = 1 + w (rho - 1) and V_ref x (k + sqrt k) / 2 when k > 0. Within 3 m/s under it, b = 1
   + (v - V_ref) / 3 (1 from V_ref up); level 1 raises B to (b + B) / 2 when b is above it, level 2 takes B = max(B, b)
   and T = max(0, min(T, 1 - b)). Level 2 above 14 m/s also guards the road's edge (read in the exe): for each of the 25
   waypoints after the nearest, the edge point on the side the nose points to (wp_pos + perp x the right width when
   nose.perp >= 0, else wp_pos - perp x the left width) and the road's edge through it, the line along up x perp; in the
   ground plane (x, z), the nose's ray from the CG crosses it at t metres (along the 3D nose). A crossing ahead (t > 0)
   counts when the edge point is within 20 m of the CG's ground point (its height taken as 0, the game's) moved t along
   the nose; t_min the nearest (500 m when none). The speed allowed is V_r = 14 + 3.1666667 (3 - |lambda|) under 3 m off
   the line (lambda at the nearest waypoint, the CG's height again 0) + 269.99994 (|c| - 0.95) when |c| > 0.95 (c the
   cosine of the nose to the line) + 0.8 t_min; above it no throttle and B = max(B, min(1, (v - V_r) / 13)), within 13
   m/s under it T <= (V_r - v) / 13. The constants are the game's floats (1 / 3, 3.1666667, 0.95, 269.99994, 0.8, 1 /
   13), in double the float's value (PR_F32). On the PC its operands too (spec_multicorps 29): the speed |V| with V's z
   read back from the float the game stores (|V|^2 = Vx^2 + (Vy^2 + Vz^2)), its float for the guard's pedals; the guard
   from the CG's float x and z, the nose in double for the first waypoint's side and its floats after, each edge point a
   float, the crossing as the game works it out (along the edge's direction (perp_z, 0, -perp_x), by the ratio of its
   two components), t_min a float, lambda and c in the game's orders. */
void brake_help(Car *c, int level, preal *T, preal *B) {
    LineWp w0, cur;
#if PR_FLOAT
    LineWp nb;
    preal x[3], v = PR_SQRT(PDOT3(c->pl_vel, c->pl_vel)), vref, f, b;
    int n = line_near(c, 0);
    if (n < 0 || !line_wp(n, &w0)) return;
    aid_point(c, x);
    vref = w0.vb;
    if (vref >= 0 && line_nb(&w0, x, &nb, &f) && nb.vb >= 0) vref += f * (nb.vb - vref);
#else
    LinePt lp;
    preal x[3], vz = PR_F32(c->pl_vel[2]), v = PR_SQRT(c->pl_vel[0] * c->pl_vel[0] + (c->pl_vel[1] * c->pl_vel[1] + vz * vz)), vref, b;
    if (!line_pt(c, &lp)) return;
    w0 = lp.w0;
    aid_point(c, x);
    vref = lp.vb;
#endif
    {
        preal wm = PR(0.5) * (g_wx.wet_on + g_wx.wet_off);
        if (vref >= 0 && wm > 0) {
            preal k = PR(1.0) + wm * (c->wet_ratio - PR(1.0));
            if (k > 0) vref *= PR(0.5) * (k + PR_SQRT(k));
        }
    }
#ifdef PHYS_HARNESS
    g_aprobe.bh_vref = vref;
#endif
    if (vref >= 0 && v > vref - PR(3.0)) {
        b = v >= vref ? PR(1.0) : PR(1.0) + (v - vref) * PR_F32(0.33333334);
        if (level == 1) {
            if (b > *B) *B = PR(0.5) * (b + *B);
        } else {
            *B = PR_FMAX(*B, b);
            *T = PR_FMAX(PR(0.0), PR_FMIN(*T, PR(1.0) - b));
        }
    }
    if (level >= 2 && v > PR(14.0)) {
        preal nose[3] = {-c->pl_rot[6], -c->pl_rot[7], -c->pl_rot[8]}, tmin = PR(500.0), d[3], lam, cs, vr;
        int j, k;
#if PR_FLOAT
        cur = w0;
        for (j = 0; j < 25 && cur.next >= 0 && line_wp(cur.next, &cur); j++) {
            preal edge[3], m[3], side = PDOT3(nose, cur.perp) >= 0 ? cur.wr : -cur.wl, den, t;
            for (k = 0; k < 3; k++) edge[k] = cur.wp[k] + cur.perp[k] * side;
            den = nose[0] * cur.perp[0] + nose[2] * cur.perp[2];
            if (den == 0) continue;
            t = ((edge[0] - x[0]) * cur.perp[0] + (edge[2] - x[2]) * cur.perp[2]) / den;
            if (!(t > 0)) continue;
            m[0] = edge[0] - (x[0] + t * nose[0]);
            m[1] = edge[1] - t * nose[1];
            m[2] = edge[2] - (x[2] + t * nose[2]);
            if (PDOT3(m, m) < PR(400.0) && t < tmin) tmin = t;
        }
        d[0] = x[0] - w0.e[0];
        d[1] = -w0.e[1];
        d[2] = x[2] - w0.e[2];
        lam = PR_FABS(PDOT3(d, w0.perp));
        cs = PR_FABS(PDOT3(nose, w0.dir));
#else
        /* The game's guard: the CG's float x and z, its height 0; the nose's floats, the first waypoint's side taken
           with its doubles; each edge point stored as a float; the crossing t along the edge's direction a = (perp_z,
           0, -perp_x) by the ratio of a's components (r = a_x / a_z when a_x is 0, else a_z / a_x); t_min a float. */
        preal cg[3] = {PR_F32(x[0]), 0, PR_F32(x[2])}, nf[3] = {PR_F32(nose[0]), PR_F32(nose[1]), PR_F32(nose[2])};
        cur = w0;
        for (j = 0; j < 25 && cur.next >= 0 && line_wp(cur.next, &cur); j++) {
            const preal *ns = j ? nf : nose;
            preal edge[3], m[3], side = (ns[1] * cur.perp[1] + ns[2] * cur.perp[2]) + ns[0] * cur.perp[0] >= 0 ? cur.wr : -cur.wl, ax = cur.perp[2],
                  az = -cur.perp[0], ex, ez, r, num, den, t;
            for (k = 0; k < 3; k++) edge[k] = PR_F32(cur.wp[k] + cur.perp[k] * side);
            ex = edge[0] - cg[0];
            ez = edge[2] - cg[2];
            if (ax == 0) {
                if (az == 0) continue;
                r = ax / az;
                num = ex - ez * r;
                den = nf[0] - r * nf[2];
            } else {
                r = az / ax;
                num = ez - ex * r;
                den = nf[2] - nf[0] * r;
            }
            if (den == 0) continue;
            t = num / den;
            if (!(t > 0)) continue;
            m[0] = edge[0] - (t * nf[0] + cg[0]);
            m[1] = edge[1] - t * nf[1];
            m[2] = edge[2] - (t * nf[2] + cg[2]);
            if ((m[0] * m[0] + m[2] * m[2]) + m[1] * m[1] < PR(400.0) && t < tmin) tmin = PR_F32(t);
        }
        d[0] = cg[0] - w0.e[0];
        d[1] = -w0.e[1];
        d[2] = cg[2] - w0.e[2];
        lam = PR_FABS((d[1] * w0.perp[1] + d[2] * w0.perp[2]) + d[0] * w0.perp[0]);
        cs = PR_FABS((nf[1] * w0.dir[1] + nf[2] * w0.dir[2]) + nf[0] * w0.dir[0]);
        /* The pedals take the speed's float. */
        v = PR_F32(v);
#endif
        vr = PR(14.0);
        if (lam < PR(3.0)) vr += (PR(3.0) - lam) * PR_F32(3.1666667);
        if (cs > PR_F32(0.95)) vr += (cs - PR_F32(0.95)) * PR_F32(269.99994);
        vr += tmin * PR_F32(0.8);
#ifdef PHYS_HARNESS
        g_aprobe.guard_vr = vr;
        g_aprobe.guard_t = tmin;
#endif
        if (v > vr) {
            *T = 0;
            *B = PR_FMAX(*B, PR_FMIN(PR(1.0), (v - vr) * PR_F32(0.07692308)));
        } else if (v > vr - PR(13.0)) {
            *T = PR_FMIN(*T, (vr - v) * PR_F32(0.07692308));
        }
    }
}

/* Spin Recovery (spec_aides 6): under 2 m/s, the car on its wheels (up axis over 0.5 high), not finished and its CG
   more than 3 m from its garage spot, a yaw torque about the car's up axis, +-19 000 - 1100 r N m, while the nose is
   more than 18 degrees off the heading wanted: the line's direction at the waypoint nearest the CG (its own cache), or
   towards the next waypoint's wp_pos when the CG is off the road there. In the lane with Autopit the car is held
   meanwhile (T 0, B 1). Level 2's push of 2000 N (off the road, not in the lane with Autopit) needs a level only
   Autopit gives, in the lane: never reached, not ported. On the PC the game's form (spec_multicorps 29): the CG's
   floats for the garage, the side and the target; the heading wanted (atan2(-t_z, t_x)) less the nose's (atan2(-n_z,
   n_x)), the nose's moved by the float 2 pi when the two are more than the double pi apart; the sums in the game's
   orders; the garage's test d^2 < 9. */
preal spin_recovery(Car *c, int autopit, preal *T, preal *B) {
    LineWp w0, nx;
#if PR_FLOAT
    preal x[3], d[3], t[3], lat, delta, r;
    int n, k;
    if (!(PDOT3(c->pl_vel, c->pl_vel) < PR(4.0)) || !(c->pl_rot[4] > PR(0.5)) || g_ctx.finished) return 0;
    aid_point(c, x);
    if (g_ctx.garage_ok) {
        for (k = 0; k < 3; k++) d[k] = x[k] - g_ctx.garage[k];
        if (!(PDOT3(d, d) > PR(9.0))) return 0;
    }
    n = line_near(c, 1);
    if (n < 0 || !line_wp(n, &w0)) return 0;
    for (k = 0; k < 3; k++) d[k] = x[k] - w0.wp[k];
    lat = PDOT3(d, w0.perp);
    if ((lat < -w0.wl || lat > w0.wr) && line_wp(w0.next, &nx)) {
        for (k = 0; k < 3; k++) t[k] = nx.wp[k] - x[k];
    } else {
        PCOPY(t, w0.dir, 3);
    }
    delta = nose_angle(c, t);
    /* 18 degrees, the game's double pi / 10 (0.3141592653589793); in float the port's 0.1 x pi. */
    if (!(PR_FABS(delta) > PL_FD(PR(0.1) * PR(3.14159265), PR(0.3141592653589793)))) return 0;
    r = PDOT3(c->pl_avel, c->pl_rot + 3);
#else
    const preal *v = c->pl_vel, *rt = c->pl_rot, *av = c->pl_avel;
    preal x[3], d[3], lat, tt, tn, delta, r;
    int n, k;
    if (!((v[2] * v[2] + v[0] * v[0]) + v[1] * v[1] < PR(4.0)) || !(rt[4] > PR(0.5)) || g_ctx.finished) return 0;
    aid_point(c, x);
    for (k = 0; k < 3; k++) x[k] = PR_F32(x[k]);
    if (g_ctx.garage_ok) {
        for (k = 0; k < 3; k++) d[k] = g_ctx.garage[k] - x[k];
        if ((d[0] * d[0] + d[2] * d[2]) + d[1] * d[1] < PR(9.0)) return 0;
    }
    n = line_near(c, 1);
    if (n < 0 || !line_wp(n, &w0)) return 0;
    for (k = 0; k < 3; k++) d[k] = x[k] - w0.wp[k];
    lat = (d[1] * w0.perp[1] + d[2] * w0.perp[2]) + d[0] * w0.perp[0];
    if ((-w0.wl > lat || lat > w0.wr) && line_wp(w0.next, &nx)) tt = PR_ATAN2(-(nx.wp[2] - x[2]), nx.wp[0] - x[0]);
    else tt = PR_ATAN2(-(preal)w0.dir[2], w0.dir[0]);
    tn = PR_ATAN2(rt[8], -rt[6]);
    if (tt - PL_PI > tn) tn += PR_F32(6.2831853);
    else if (tt + PL_PI < tn) tn -= PR_F32(6.2831853);
    delta = tt - tn;
    if (!(PR_FABS(delta) > PR(0.3141592653589793))) return 0;
    r = (rt[5] * av[2] + rt[4] * av[1]) + rt[3] * av[0];
#endif
    if (autopit) {
        *T = 0;
        *B = PR(1.0);
    }
    return (delta > 0 ? PR(19000.0) : -PR(19000.0)) - PR(1100.0) * r;
}

/* Autopit in the pit lane (spec_aides 7.3, 7.4, 7.6) on the pedals T and B; returns 1 with the stall's pull for
   Steering Help (spec 7.5). With a stop under way (states 2 and 3), d the distance left to the stall from the car's
   AIW point along the stall's heading, v_s the speed along it: e = (d + 0.5) / 2 - v_s; under 5, while d >= 0 and
   e >= -5, T = 0.2 e (e >= 0) or no throttle and B >= -0.2 e; past the stall or more than 5 m/s too fast, no throttle
   and full brake (the pull cut beyond 10 m/s too fast). Passed by more than 5 m, or passed 1.5 m aside, the stop is
   missed (phys_take_stall_missed). After the service (state 4) the pull is cut above the lane's limit along the stall.
   Traffic: another car 0 to 25 m ahead along the nose and less than 3 m aside, rho = its speed along my nose - mine
   + 9 m/s (+ 0 with the exit at red): under 5, rho < -5 stops the car, rho >= 0 caps T at 0.2 rho, between them no
   throttle and B >= -0.2 rho. After the service, the hold beside the garage until the lane worker waves and the hold
   before the exit at red (spec_stands 8.5, 8.6; g_ctx's crew_hold and exit_*). */
int autopit_drive(Car *c, preal *T, preal *B, preal *pull) {
    preal nose[3] = {-c->pl_rot[6], 0, -c->pl_rot[8]}, right[3] = {-c->pl_rot[0], 0, -c->pl_rot[2]}, my;
    int st = g_ctx.pit_state, use = 0, r, k;
    if ((st == 2 || st == 3 || st == 4) && g_ctx.stall_ok) {
        const float *sd = g_ctx.stall_dir;
        preal x[3], rel[3], d, vs, across;
        int cut = 0;
        /* On the PC the game's widths (spec_multicorps 29): the car's AIW point and its offset to the stall are floats
           (the game's stores), the speed along the stall the velocity's floats. */
        for (k = 0; k < 3; k++) x[k] = PR_F32(c->pl_pos[k] + g_ctx.ref_q[0] * c->pl_rot[k] + g_ctx.ref_q[1] * c->pl_rot[6 + k]);
        for (k = 0; k < 3; k++) rel[k] = PR_F32(g_ctx.stall[k] - x[k]);
        d = rel[0] * sd[0] + rel[2] * sd[2];
        across = PR_FABS(rel[0] * sd[2] - rel[2] * sd[0]);
        vs = PR_F32(c->pl_vel[0]) * sd[0] + PR_F32(c->pl_vel[2]) * sd[2];
        if (st != 4) {
            /* The pedals' 0.2 the game's float (0.200000003); e from d as computed, the stall's share below from its
               float (the game's store). */
            preal e = (d + PR(0.5)) * PR(0.5) - PR_FMAX(PR(0.0), vs);
            if (e >= PR(5.0)) {
                /* far and slow enough: Autopit's throttle */
            } else if (d >= 0 && e >= -PR(5.0)) {
                if (e < 0) {
                    *T = 0;
                    *B = PR_FMAX(*B, -PR_F32(0.2) * e);
                } else {
                    *T = PR_F32(0.2) * e;
                }
            } else {
                *T = 0;
                *B = PR(1.0);
                if (e < -PR(10.0)) cut = 1;
            }
            if (st == 2 && (d < -PR(5.0) || (d < 0 && across > PR(1.5)))) g_stall_missed = 1;
        } else if (vs > g_pit_speed) {
            cut = 1;
        }
        if (!cut) {
            preal b = stall_b();
            *pull = stall_share(PR_F32(d), b) * b;
            use = 1;
        }
    }
    if (st == 4 && g_ctx.crew_hold && g_ctx.garage_ok) {
        /* The lane worker has not waved yet (spec_stands 8.5): the car within 1 m of its garage spot is held. */
        preal x[3], gd[3];
        for (k = 0; k < 3; k++) x[k] = c->pl_pos[k] + g_ctx.ref_q[0] * c->pl_rot[k] + g_ctx.ref_q[1] * c->pl_rot[6 + k];
        for (k = 0; k < 3; k++) gd[k] = x[k] - g_ctx.garage[k];
        if (PDOT3(gd, gd) < PR(1.0)) {
            *T = 0;
            *B = PR(1.0);
        }
    }
    if (st == 4 && g_ctx.exit_red) {
        /* The exit at red (spec_annexes_physique 8.1, spec_stands 8.6): delta, the nearest of the exit's objects within
           100 m along the line from the CG (100 without one); a = (delta + 10) / 5 - |v|: from 5 nothing, under 10 m or
           a < -5 stopped, a < 0 no throttle and a brake of -0.2 a, else a throttle of 0.2 a. */
        preal delta = PR(100.0), a;
        int o;
        for (o = 0; o < g_ctx.exit_n; o++) {
            preal r[3];
            for (k = 0; k < 3; k++) r[k] = g_ctx.exit_obj[o][k] - c->pl_pos[k];
            if (PDOT3(r, r) < PR(10000.0)) delta = PR_FMIN(delta, PDOT3(r, g_ctx.line_dir));
        }
        /* The game's (delta + 10) x the double 0.2 on the PC; in float the port's / 5. */
        a = PL_FD((delta + PR(10.0)) / PR(5.0), (delta + PR(10.0)) * PR(0.2)) - PR_SQRT(PDOT3(c->pl_vel, c->pl_vel));
        if (a < PR(5.0)) {
            if (delta < PR(10.0) || a < -PR(5.0)) {
                *T = 0;
                *B = PR(1.0);
            } else if (a < 0) {
                *T = 0;
                *B = PR_FMAX(*B, -PR_F32(0.2) * a);
            } else {
                *T = PR_F32(0.2) * a;
            }
        }
    }
    my = PDOT3(c->pl_vel, nose);
    for (r = 0; r < g_rival_n; r++) {
        const PhysRival *o = &g_rivals[r];
        preal rel[3], along, rho;
        for (k = 0; k < 3; k++) rel[k] = o->pos[k] - c->pl_pos[k];
        along = PDOT3(rel, nose);
        if (along < 0 || along > PR(25.0) || !(PR_FABS(PDOT3(rel, right)) < PR(3.0))) continue;
        rho = PDOT3(o->vel, nose) - my + (g_ctx.exit_red ? PR(0.0) : PR(9.0));
        if (rho >= PR(5.0)) continue;
        if (rho < -PR(5.0)) {
            *T = 0;
            *B = PR(1.0);
        } else if (rho >= 0) {
            *T = PR_FMIN(*T, PR_F32(0.2) * rho);
        } else {
            *T = 0;
            *B = PR_FMAX(*B, -PR_F32(0.2) * rho);
        }
    }
    return use;
}

/* Stability Control's correction k (spec_aides 5, spec_freins_moteur 4.4), level 1: dead zone 0.08 rad, gain 0.45, cap
   0.15; level 2: 0.04, 0.9, 0.3. Only going forward (V_z < 0) above 3 m/s: e = beta + 0.5 L_max u1 - 0.1 r, with
   beta = atan2(-V_x, -V_z) the body's slip (> 0 when it moves to the right of the nose), u1 the rack's command (> 0
   right), r the yaw rate about the car's up axis (> 0 turning right), L_max the top of SteerLockRange; past the dead
   zone k = gain (e -+ zone), held to the cap. Signs read in the exe: the game subtracts its field -0.5 L_max times u1
   and 0.1 r from atan2(-V_x, -V_z), all in the car's axes (x left, z back); the brakes then take -k on the left wheels
   and +k on the right (k > 0 brakes the right side: the nose turns right, toward the velocity when beta > 0). */
preal stability_k(const Car *c, int level) {
    static const preal zone[3] = {0, PR(0.08), PR(0.04)}, gain[3] = {0, PR(0.45), PR(0.9)}, top[3] = {0, PR(0.15), PR(0.3)};
    preal vx = PDOT3(c->pl_vel, c->pl_rot), vz = PDOT3(c->pl_vel, c->pl_rot + 6), e;
    if (level <= 0 || !(vz < 0) || !(vx * vx + vz * vz > PR(9.0))) return 0;
    if (level > 2) level = 2;
    e = PR_ATAN2(-vx, -vz) + PR(0.5) * c->steer_max * c->steer_u1 - PR(0.1) * PDOT3(c->pl_avel, c->pl_rot + 3);
    if (!(PR_FABS(e) > zone[level])) return 0;
    e -= e > 0 ? zone[level] : -zone[level];
    return PR_FMIN(top[level], PR_FMAX(-top[level], gain[level] * e));
}
