/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The re-simulation's state (port; multiplayer cheating, netreplay.c): the car's fields a client's window carries,
   their hash and their check. */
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

/* ---------- the re-simulation's state (port; multiplayer cheating, netreplay.c) ----------
   The player's car between two calls (phys_step) as another machine needs it to run the same calls again (manual,
   "Multiplayer: the re-simulation"): what its steps change, walked field by field (rp_walk), never what its files and
   its setup make: the machine that runs it loads the same vehicle with the same setup (phys_load_body,
   phys_apply_settings), so that a car's power, grip, mass or geometry are always its files'. Each field given is held
   to its bounds (a number that is not finite, an index past its table: the state is refused, nothing of it kept as
   an index). The grounds' materials go by their numbers in the scene (track_terrain_number). What the session sets
   around the car before each call (the weather, the aids' context, the limiter, the pit lane, the wake, the pass's grid
   and front, the dents' clock, the starter's key, the failures' scale) is the call's environment (PhysRpEnv), apart. */
#ifndef PHYS_HARNESS
typedef struct RpBuf {
    unsigned char *p;
    size_t n, cap;
    int mode;              /* 0 take, 1 give, 2 measure */
    int bad;               /* give: the first field out of its bounds (1 + its number); -1 the bytes end before the walk */
    int field;             /* fields walked */
    int ter_bad;           /* take: a material that is not the scene's */
    unsigned long long sig; /* the walk's kinds and sizes */
    int line;              /* the source line of the field being walked (rp_field_line) */
    long want;             /* measure: the offset whose field's line is wanted (-1 none), found there */
    int found;
    int bad_line;          /* give: the source line of the first field refused */
} RpBuf;

enum { RPK_F = 1, RPK_D, RPK_I, RPK_U, RPK_B, RPK_T, RPK_P, RPK_M };

static int rp_open(RpBuf *b, unsigned kind, size_t bytes) {
    b->sig = (b->sig ^ ((unsigned long long)kind * 0x9E3779B97F4A7C15ull + bytes)) * 0x100000001B3ull;
    b->field++;
    if (b->mode == 2) {
        if (b->want >= 0 && !b->found && (long)b->n <= b->want && b->want < (long)(b->n + bytes)) b->found = b->line;
        b->n += bytes;
        return 0;
    }
    if (b->n + bytes > b->cap) {
        if (!b->bad) b->bad = -1;
        b->n = b->cap;
        return 0;
    }
    return 1;
}

static void rp_refuse(RpBuf *b) {
    if (!b->bad) {
        b->bad = b->field;
        b->bad_line = b->line;
    }
}

static void rp_f_(RpBuf *b, float *f, int n, double lo, double hi) {
    size_t sz = (size_t)n * sizeof(float);
    int k;
    if (!rp_open(b, RPK_F, sz)) return;
    for (k = 0; k < n; k++) {
        float x;
        if (b->mode == 0) {
            memcpy(b->p + b->n + (size_t)k * sizeof(float), &f[k], sizeof(float));
            continue;
        }
        memcpy(&x, b->p + b->n + (size_t)k * sizeof(float), sizeof(float));
        if (!((double)x >= lo && (double)x <= hi)) rp_refuse(b);
        else f[k] = x;
    }
    b->n += sz;
}

static void rp_d_(RpBuf *b, double *f, int n, double lo, double hi) {
    size_t sz = (size_t)n * sizeof(double);
    int k;
    if (!rp_open(b, RPK_D, sz)) return;
    for (k = 0; k < n; k++) {
        double x;
        if (b->mode == 0) {
            memcpy(b->p + b->n + (size_t)k * sizeof(double), &f[k], sizeof(double));
            continue;
        }
        memcpy(&x, b->p + b->n + (size_t)k * sizeof(double), sizeof(double));
        if (!(x >= lo && x <= hi)) rp_refuse(b);
        else f[k] = x;
    }
    b->n += sz;
}

/* The player's reals (preal) and the multibody's (mbreal): float or double by the build (simreal.h, mbody.h), their
   kind in the signature by their size. */
static void rp_p_(RpBuf *b, preal *f, int n, double lo, double hi) {
#if PR_FLOAT
    rp_f_(b, (float *)f, n, lo, hi);
#else
    rp_d_(b, (double *)f, n, lo, hi);
#endif
}

static void rp_m_(RpBuf *b, mbreal *f, int n, double lo, double hi) {
    if (sizeof(mbreal) == sizeof(double)) rp_d_(b, (double *)(void *)f, n, lo, hi);
    else rp_f_(b, (float *)(void *)f, n, lo, hi);
}

static void rp_i_(RpBuf *b, int *f, int n, int lo, int hi) {
    size_t sz = (size_t)n * sizeof(int32_t);
    int k;
    if (!rp_open(b, RPK_I, sz)) return;
    for (k = 0; k < n; k++) {
        int32_t x;
        if (b->mode == 0) {
            x = (int32_t)f[k];
            memcpy(b->p + b->n + (size_t)k * sizeof(x), &x, sizeof(x));
            continue;
        }
        memcpy(&x, b->p + b->n + (size_t)k * sizeof(x), sizeof(x));
        if (x < lo || x > hi) rp_refuse(b);
        else f[k] = (int)x;
    }
    b->n += sz;
}

static void rp_u_(RpBuf *b, unsigned *f, int n) {
    size_t sz = (size_t)n * sizeof(uint32_t);
    int k;
    if (!rp_open(b, RPK_U, sz)) return;
    for (k = 0; k < n; k++) {
        uint32_t x;
        if (b->mode == 0) {
            x = (uint32_t)f[k];
            memcpy(b->p + b->n + (size_t)k * sizeof(x), &x, sizeof(x));
            continue;
        }
        memcpy(&x, b->p + b->n + (size_t)k * sizeof(x), sizeof(x));
        f[k] = x;
    }
    b->n += sz;
}

static void rp_b_(RpBuf *b, unsigned char *f, int n, unsigned hi) {
    size_t sz = (size_t)n;
    int k;
    if (!rp_open(b, RPK_B, sz)) return;
    for (k = 0; k < n; k++) {
        if (b->mode == 0) {
            b->p[b->n + (size_t)k] = f[k];
            continue;
        }
        if (b->p[b->n + (size_t)k] > hi) rp_refuse(b);
        else f[k] = b->p[b->n + (size_t)k];
    }
    b->n += sz;
}

/* A ground's material by its number in the scene (two bytes). */
static void rp_t_(RpBuf *b, const TrackTerrain **f, int n) {
    size_t sz = (size_t)n * 2;
    int k;
    if (!rp_open(b, RPK_T, sz)) return;
    for (k = 0; k < n; k++) {
        unsigned char *q = b->p + b->n + (size_t)k * 2;
        int num, ok;
        if (b->mode == 0) {
            num = track_terrain_number(f[k]);
            if (num < 0) {
                b->ter_bad = 1;
                num = 0;
            }
            q[0] = (unsigned char)num;
            q[1] = (unsigned char)(num >> 8);
            continue;
        }
        num = q[0] | (q[1] << 8);
        {
            const TrackTerrain *t = track_terrain_by_number(num, &ok);
            if (!ok) rp_refuse(b);
            else f[k] = t;
        }
    }
    b->n += sz;
}

/* Each field walked with its source line (rp_field_line: a test word's divergence named by its line). */
#define rp_f(b, ...) ((b)->line = __LINE__, rp_f_((b), __VA_ARGS__))
#define rp_d(b, ...) ((b)->line = __LINE__, rp_d_((b), __VA_ARGS__))
#define rp_p(b, ...) ((b)->line = __LINE__, rp_p_((b), __VA_ARGS__))
#define rp_m(b, ...) ((b)->line = __LINE__, rp_m_((b), __VA_ARGS__))
#define rp_i(b, ...) ((b)->line = __LINE__, rp_i_((b), __VA_ARGS__))
#define rp_u(b, ...) ((b)->line = __LINE__, rp_u_((b), __VA_ARGS__))
#define rp_b(b, ...) ((b)->line = __LINE__, rp_b_((b), __VA_ARGS__))
#define rp_t(b, ...) ((b)->line = __LINE__, rp_t_((b), __VA_ARGS__))

/* A float and its player's real (PR_PAIR): one field in float. */
#if PR_FLOAT
#define RP_PAIR(b, f, p, n, lo, hi) rp_p((b), (p), (n), (lo), (hi))
#else
#define RP_PAIR(b, f, p, n, lo, hi) (rp_f((b), (f), (n), (lo), (hi)), rp_p((b), (p), (n), (lo), (hi)))
#endif

/* Bounds: wide enough for any car driven (a crash included), tight enough that nothing past them is a number the steps
   could not take (a triangle's number is checked by the ground's query, a material's by its number). */
#define RP_POS 1.0e6
#define RP_VEL 2000.0
#define RP_SPIN 1.0e4
#define RP_TEMP 1.0e5
#define RP_BIG 1.0e12
#define RP_NONE 1.5e30 /* a ground cache's height where no ground was found: -1e30 */
#define RP_TRI 0x3FFFFFFF

static void rp_wheel(RpBuf *b, Wheel *w) {
    RP_PAIR(b, &w->omega, &w->pl_omega, 1, -RP_SPIN, RP_SPIN);
    RP_PAIR(b, &w->roll, &w->pl_roll, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->spin_angle, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->x, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->x_prev, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->load, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->brake_temp, 1, 0, RP_TEMP);
    rp_p(b, &w->brake_cu, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->brake_applied, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->disc, 1, 0, 10.0);
    /* (the wheel's inertia with the disc's wear, which the step's end sets) */
    rp_p(b, &w->spin_inertia, 1, 0, RP_BIG);
    /* (the thickness the disc breaks at: drawn at the car's preparation, spec_annexes_physique 2.9) */
    rp_p(b, &w->disc_fail, 1, -10.0, 10.0);
    rp_p(b, &w->tread_temp, 1, 0, RP_TEMP);
    rp_p(b, &w->air_temp, 1, 0, RP_TEMP);
    rp_p(b, &w->pressure, 1, 0, 1.0e7);
    /* (the tyre's rate at its pressure, which the step's end sets: the next step's first forces read it) */
    RP_PAIR(b, &w->tyre_rate, &w->pl_tyre_rate, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->camber_ground, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->lat_force, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->slip_sin, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->dry_f, 1, -RP_BIG, RP_BIG);
    rp_t(b, &w->terrain, 1);
    rp_i(b, &w->ground_tri, 1, 0, RP_TRI);
    rp_f(b, &w->wear, 1, -1.0, 2.0);
    rp_f(b, &w->wear_grip, 1, -10.0, 10.0);
    rp_f(b, &w->grip_used, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->tyre_use, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->p0, 1, 0, 1.0e7);
    rp_p(b, &w->t_dep, 1, 0, RP_TEMP);
    rp_d(b, w->tz, 3, 0, RP_TEMP);
    rp_d(b, &w->tc, 1, 0, RP_TEMP);
    rp_d(b, &w->wear_acc, 1, -1.0, 2.0);
    rp_p(b, &w->phi, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->t_fz, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->t_d, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->t_u, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->gamma, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->t_mus, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->wet, 1, -10.0, 10.0);
    rp_f(b, &w->aq_y, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->aq_c, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->aq_vp, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->aq_drag, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->fmax, 1, -RP_BIG, RP_BIG);
    rp_f(b, &w->vc, 1, -RP_BIG, RP_BIG);
    rp_p(b, &w->xs, 1, -RP_BIG, RP_BIG);
    rp_p(b, w->pa, 3, -RP_POS, RP_POS);
    rp_i(b, &w->pa_on, 1, 0, 1);
    rp_d(b, &w->pa_t, 1, -RP_BIG, RP_BIG);
    rp_i(b, &w->ground, 1, 0, 1);
    rp_i(b, &w->contact, 1, 0, 1);
}

/* The car's pose and motion, its steering and aids, its engine, tank and box (rp_walk). */
static void rp_walk_motion(RpBuf *b) {
    /* the pose */
    Car *c = &g_car;
    Trans *t = &c->t;
    int i;
    RP_PAIR(b, c->pos, c->pl_pos, 3, -RP_POS, RP_POS);
    RP_PAIR(b, c->rot, c->pl_rot, 9, -2.0, 2.0);
    RP_PAIR(b, c->vel, c->pl_vel, 3, -RP_VEL, RP_VEL);
    RP_PAIR(b, c->avel, c->pl_avel, 3, -RP_SPIN, RP_SPIN);
    rp_p(b, c->acc, 3, -RP_BIG, RP_BIG);
    rp_d(b, &c->clock, 1, -RP_BIG, RP_BIG);
    RP_PAIR(b, &c->sim_time, &c->pl_sim_time, 1, -RP_BIG, RP_BIG);
    /* the steering and the aids */
    RP_PAIR(b, &c->steer, &c->pl_steer, 1, -100.0, 100.0);
    rp_p(b, &c->steer_u, 1, -RP_BIG, RP_BIG);
    rp_p(b, &c->steer_l, 1, -RP_BIG, RP_BIG);
    rp_p(b, &c->steer_phi, 1, -RP_BIG, RP_BIG);
    rp_p(b, &c->steer_u1, 1, -RP_BIG, RP_BIG);
    rp_f(b, &c->aid.rev_t, 1, -RP_BIG, RP_BIG);
    rp_i(b, c->aid.near_wp, NEAR_SLOTS, -1, RP_TRI);
    rp_p(b, &c->aid.near_at[0][0], NEAR_SLOTS * 3, -RP_POS, RP_POS);
    rp_i(b, &c->aid.wet_wp, 1, -1, RP_TRI);
    rp_f(b, c->aid.wet_e, 3, -RP_POS, RP_POS);
    rp_f(b, c->aid.wet_perp, 3, -RP_POS, RP_POS);
    /* the engine, the tank and the box */
    rp_f(b, &c->rpm, 1, -RP_BIG, RP_BIG);
    RP_PAIR(b, &c->eng_omega, &c->pl_eng_omega, 1, -RP_SPIN, RP_SPIN);
    rp_f(b, &c->clutch, 1, -10.0, 10.0);
    rp_i(b, &c->lc_state, 1, 0, 2);
    rp_i(b, &c->bias_cur, 1, 0, c->bias_n > 0 ? c->bias_n - 1 : 0);
    for (i = 0; i < 4; i++) {
        RP_PAIR(b, &c->w[i].brake_u, &c->w[i].pl_brake_u, 1, -RP_BIG, RP_BIG);
        rp_f(b, &c->w[i].brake, 1, -RP_BIG, RP_BIG);
    }
    rp_i(b, &c->boost_chosen, 1, 0, c->boost_n > 0 ? c->boost_n - 1 : 0);
    rp_f(b, &c->boost_step, 1, 0, c->boost_n > 0 ? (double)(c->boost_n - 1) : 0.0);
    rp_f(b, &c->ram_speed, 1, -RP_BIG, RP_BIG);
    rp_p(b, &c->tc_cut, 1, -RP_BIG, RP_BIG);
    rp_f(b, &c->shaft_torque, 1, -RP_BIG, RP_BIG);
    rp_d(b, &c->oil_temp, 1, 0, RP_TEMP);
    rp_d(b, &c->water_temp, 1, 0, RP_TEMP);
    rp_f(b, &c->oil_kpa, 1, -RP_BIG, RP_BIG);
    RP_PAIR(b, &c->fuel, &c->pl_fuel, 1, 0, 1.0e4);
    rp_f(b, &c->handbrake, 1, -10.0, 10.0);
    rp_i(b, &c->ignition, 1, 0, 1);
    rp_i(b, &c->brake_hold, 1, 0, 1);
    RP_PAIR(b, &c->starter_t, &c->pl_starter_t, 1, -RP_BIG, RP_BIG);
    rp_p(b, &c->gamma, 1, -RP_BIG, RP_BIG);
    rp_p(b, &c->tank_m, 1, 0, 1.0e5);
    rp_p(b, &c->pen_mass, 1, 0, 1.0e5);
    rp_d(b, &c->life, 1, -RP_BIG, 1.0e300);
    rp_p(b, &c->life_sev, 1, -RP_BIG, RP_BIG);
    rp_f(b, c->life_fx, 3, -RP_BIG, RP_BIG);
    rp_i(b, &c->eng_full_off, 1, 0, 1);
    rp_i(b, &c->dnf_reason, 1, 0, 64);
    rp_i(b, &c->gear, 1, -1, c->gear_count);
    rp_i(b, &c->shift_target, 1, -1, c->gear_count);
    rp_p(b, &t->ws, 1, -RP_SPIN, RP_SPIN);
    rp_p(b, &t->c, 1, -10.0, 10.0);
    rp_p(b, &t->cs, 1, -10.0, 10.0);
    rp_i(b, &t->dir, 1, -1, 1);
    rp_i(b, &t->dir_copy, 1, -1, 1);
    rp_d(b, &t->timer, 1, -RP_BIG, RP_BIG);
    rp_p(b, &t->axle, 1, -RP_BIG, RP_BIG);
    rp_p(b, &t->tg, 1, -RP_BIG, RP_BIG);
    rp_p(b, &t->shaft, 1, -RP_BIG, RP_BIG);
    rp_i(b, &t->last_type, 1, -16, 16);
    rp_i(b, &t->last_target, 1, -2, c->gear_count); /* -2: no request yet */
    rp_p(b, &t->last_date, 1, -RP_BIG, RP_BIG);
    rp_i(b, &t->seq_dir, 1, -1, 2);
    rp_i(b, &t->neutral_held, 1, 0, 1);
}

/* The collision pass's memory, the jacks, the aero's grounds, the damage and the wheels (rp_walk). */
static void rp_walk_contacts_and_damage(RpBuf *b) {
    /* the collision pass's memory, an impulse from another car, the jacks */
    Car *c = &g_car;
    Damage *dm = &c->dmg;
    PlayerAero *pa = &c->pa;
    int i;
    rp_f(b, c->coll_s, 3, -RP_POS, RP_POS);
    rp_u(b, &c->coll_steps, 1);
    rp_f(b, c->coll_f, 3, -RP_BIG, RP_BIG);
    rp_f(b, c->coll_t, 3, -RP_BIG, RP_BIG);
    rp_f(b, &c->coll_fric, 1, -RP_BIG, RP_BIG);
    rp_f(b, &c->coll_slide, 1, -RP_BIG, RP_BIG);
    rp_f(b, c->ext_f, 3, -RP_BIG, RP_BIG);
    rp_f(b, c->ext_t, 3, -RP_BIG, RP_BIG);
    rp_i(b, &c->ext_n, 1, 0, 1 << 20);
    rp_i(b, &c->jacks_on, 1, 0, 1);
    rp_p(b, &c->jack_base[0][0], 12, -RP_POS, RP_POS);
    rp_p(b, c->jack_lift, 4, -RP_BIG, RP_BIG);
    rp_u(b, &c->li_steps, 1);
    rp_f(b, &c->li_j, 1, -RP_BIG, RP_BIG);
    rp_f(b, c->li_p, 3, -RP_BIG, RP_BIG);
    rp_i(b, &c->li_on, 1, 0, 1);
    /* the aero's grounds (the wake is the call's environment) */
    rp_p(b, pa->h, BODY_POINTS, -RP_BIG, RP_BIG);
    rp_p(b, &pa->n[0][0], BODY_POINTS * 3, -2.0, 2.0);
    rp_p(b, pa->mu, BODY_POINTS, -RP_BIG, RP_BIG);
    rp_t(b, pa->ter, BODY_POINTS);
    rp_p(b, &pa->h_fw, 1, -RP_BIG, RP_BIG);
    rp_i(b, pa->tri, BODY_POINTS, 0, RP_TRI);
    rp_i(b, &pa->fw_tri, 1, 0, RP_TRI);
    /* the damage's state (a broken car replays as it broke: phys_rp_broken only says it in the log) */
    rp_f(b, dm->lift_add, 3, -RP_BIG, RP_BIG);
    rp_f(b, dm->drag_add, 3, -RP_BIG, RP_BIG);
    rp_f(b, &dm->diffuser_add, 1, -RP_BIG, RP_BIG);
    rp_i(b, &dm->engine_dead, 1, 0, 1);
    rp_i(b, dm->part_off, PHYS_PARTS, 0, 1);
    rp_i(b, dm->wing_off, 2, 0, 1);
    rp_i(b, dm->wheel_off, 4, 0, 1);
    rp_i(b, dm->flat, 4, 0, 1);
    rp_p(b, dm->bend, 4, -1.0, 1.0);
    rp_p(b, dm->bend_camber, 4, -1.0, 1.0);
    rp_p(b, dm->bend_sum, 4, -RP_BIG, RP_BIG);
    rp_p(b, &dm->hub_shift[0][0], 12, -1.0, 1.0);
    rp_p(b, &dm->hub_turn[0][0], 8, -1.0, 1.0);
    rp_f(b, dm->hub_set, 4, -RP_BIG, RP_BIG);
    rp_b(b, dm->part_semi, PHYS_PARTS, 2);
    rp_f(b, dm->part_wear, PHYS_PARTS, -RP_BIG, RP_BIG);
    rp_b(b, dm->part_cut, PHYS_PARTS, 2);
    rp_f(b, &dm->part_hurt[0][0], PHYS_PARTS * 3, -RP_BIG, RP_BIG);
    rp_i(b, &dm->detached, 1, 0, 1 << 20);
    /* the object's aero as the hits and a lost wing left it (ai_aero_hit, part_go_as, wing_share_lost: the self-test found
       a car whose wing came off replayed apart from its first call without them) */
    rp_f(b, &c->ai_cd, 1, -RP_BIG, RP_BIG);
    rp_f(b, &c->ai_df, 1, -RP_BIG, RP_BIG);
    rp_f(b, &c->ai_kt, 1, -RP_BIG, RP_BIG);
    rp_f(b, &c->ai_cl_now, 1, -RP_BIG, RP_BIG);
    for (i = 0; i < 4; i++) rp_wheel(b, &c->w[i]);
}

/* The multibody's state, when the car has it (rp_walk). */
static void rp_walk_multibody(RpBuf *b) {
    /* the multibody: its bodies' motion, the links' multipliers, the tyres' grounds */
    Car *c = &g_car;
    MbCar *m = &g_mb;
    int i, k;
    if (!c->mb || !m->on) return;
    for (i = 0; i < m->s.nb && i < MB_BODIES; i++) {
        MbBody *y = &m->s.b[i];
        rp_m(b, y->x, 3, -RP_POS, RP_POS);
        rp_m(b, y->r, 9, -2.0, 2.0);
        rp_m(b, y->v, 3, -RP_VEL, RP_VEL);
        rp_m(b, y->l, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->w, 3, -RP_SPIN, RP_SPIN);
        rp_m(b, y->iw, 6, -RP_BIG, RP_BIG);
        rp_m(b, y->f, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->t, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->x0, 3, -RP_POS, RP_POS);
        rp_m(b, y->r0, 9, -2.0, 2.0);
        rp_m(b, y->v0, 3, -RP_VEL, RP_VEL);
        rp_m(b, y->l0, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->w0, 3, -RP_SPIN, RP_SPIN);
        rp_m(b, y->fe, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->te, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->f1, 3, -RP_BIG, RP_BIG);
        rp_m(b, y->t1, 3, -RP_BIG, RP_BIG);
        rp_i(b, &y->on, 1, 0, 1);
        rp_i(b, &y->noturn, 1, 0, 1);
    }
    for (i = 0; i < m->s.nc && i < MB_CONS; i++) {
        rp_m(b, m->s.c[i].lam, 3, -RP_BIG, RP_BIG);
        rp_i(b, &m->s.c[i].off, 1, 0, 1);
    }
    rp_m(b, m->s.lam, MB_ROWS, -RP_BIG, RP_BIG);
    /* ~Hub Damage's geometry as the hits left it (mb_bend: the ball joint's point and the wheel moved once, at the hit;
       the wheel's axes turned when its bend changed): a copy without it moved its wheels again at its first call */
    for (i = 0; i < 4; i++) {
        MbCon *bj = &m->s.c[m->jball[i]], *hj = &m->s.c[m->jhinge[i]];
        rp_p(b, m->hub_at[i], 5, -1.0, 1.0);
        rp_p(b, m->bend_at[i], 2, -RP_BIG, RP_BIG);
        rp_m(b, m->rel[i], 9, -2.0, 2.0);
        rp_m(b, bj->lp, 3, -RP_BIG, RP_BIG);
        rp_m(b, bj->ln, 3, -RP_BIG, RP_BIG);
        rp_m(b, hj->hp, 3, -2.0, 2.0);
        rp_m(b, hj->up, 3, -2.0, 2.0);
        rp_m(b, hj->hn, 3, -2.0, 2.0);
    }
    rp_f(b, m->last, 18, -RP_POS, RP_POS);
    rp_p(b, m->rs, 4, -RP_BIG, RP_BIG);
    for (i = 0; i < 4; i++) {
        for (k = 0; k < MB_GRID_CACHE + MB_CORNER_CACHE; k++) {
            MbGridPt *g = k < MB_GRID_CACHE ? &m->grid[i][k] : &m->corner[i][k - MB_GRID_CACHE];
            rp_i(b, &g->ix, 1, -(1 << 28), 1 << 28);
            rp_i(b, &g->iz, 1, -(1 << 28), 1 << 28);
            rp_i(b, &g->ok, 1, 0, 1);
            rp_i(b, &g->hint, 1, 0, RP_TRI);
            rp_i(b, &g->tri, 1, 0, RP_TRI);
            rp_i(b, &g->kept, 1, 0, 1);
            rp_i(b, &g->form, 1, 0, 2);
            rp_f(b, &g->top, 1, -RP_POS, RP_POS);
            /* -1e30: no ground under the probe (mb_grid_point) */
            rp_f(b, &g->y, 1, -RP_NONE, RP_POS);
            rp_f(b, &g->base, 1, -RP_NONE, RP_POS);
            rp_t(b, &g->ter, 1);
        }
    }
    rp_i(b, m->wheel_tri, 4, 0, RP_TRI);
    rp_t(b, m->wheel_ter, 4);
}

static void rp_walk(RpBuf *b) {
    Car *c = &g_car;
    /* what the machine that runs the state again has as well: the tyres mounted, the penalty mass */
    rp_i(b, &c->compound, 1, c->compound, c->compound);
    rp_i(b, &c->compound_rear, 1, c->compound_rear, c->compound_rear);
    rp_f(b, &c->ballast, 1, c->ballast, c->ballast);
    rp_walk_motion(b);
    rp_walk_contacts_and_damage(b);
    rp_walk_multibody(b);
}

static int rp_ready(void) {
    return g_loaded && g_cp == &g_own && !g_car.ai_body && !g_car.pl_car;
}

int phys_rp_bytes(void) {
    RpBuf b;
    if (!rp_ready()) return 0;
    memset(&b, 0, sizeof(b));
    b.mode = 2;
    b.want = -1;
    rp_walk(&b);
    return (int)b.n;
}

unsigned long long phys_rp_sig(void) {
    RpBuf b;
    if (!rp_ready()) return 0;
    memset(&b, 0, sizeof(b));
    b.mode = 2;
    b.want = -1;
    b.sig = 0xCBF29CE484222325ull;
    rp_walk(&b);
    return b.sig ^ (unsigned long long)b.n;
}

/* The source line of the walk's field at byte offset (the test word mprpself's divergence), 0 past the walk. */
int phys_rp_field_line(int offset) {
    RpBuf b;
    if (!rp_ready() || offset < 0) return 0;
    memset(&b, 0, sizeof(b));
    b.mode = 2;
    b.want = offset;
    rp_walk(&b);
    return b.found;
}

int phys_rp_take(void *out, int cap) {
    RpBuf b;
    if (!rp_ready() || !out || cap <= 0) return 0;
    memset(&b, 0, sizeof(b));
    b.p = out;
    b.cap = (size_t)cap;
    rp_walk(&b);
    if (b.bad) return 0;
    return b.ter_bad ? -1 : (int)b.n;
}

/* What the steps change between calls only by the driver's onboard commands (phys_brake_bias, phys_boost_temporary): the
   brakes' command of a wheel as the setup made it or as the rear share's step makes it, the boost's step a whole step. */
static int rp_onboard_ok(const Car *c, const float ref_u[4], const float ref_b[4], const preal ref_pu[4]) {
    float r = c->bias_base + c->bias_width * (float)c->bias_cur;
    preal pr = c->pl_bias_base + c->pl_bias_width * (preal)c->bias_cur;
    int i;
    for (i = 0; i < 4; i++) {
        const Wheel *w = &c->w[i];
        float u = c->brake_pressure * (i < 2 ? 1.0f - r : r);
        preal pu = c->pl_brake_pressure * (i < 2 ? PR(1.0) - pr : pr);
        int as_set = w->brake_u == ref_u[i] && w->brake == ref_b[i] && w->pl_brake_u == ref_pu[i];
        int as_step = c->bias_n >= 2 && w->brake_u == u && w->brake == w->brake_max * u && w->pl_brake_u == pu;
        if (!as_set && !as_step) return 0;
    }
    (void)pr;
    return c->boost_step == (float)(int)c->boost_step;
}

/* The source line of the field the last phys_rp_give refused (0: none, or the bytes too short). */
static int g_rp_give_line;

int phys_rp_give_line(void) {
    return g_rp_give_line;
}

int phys_rp_give(const void *in, int bytes) {
    RpBuf b;
    float ref_u[4], ref_b[4];
    preal ref_pu[4];
    int i;
    if (!rp_ready() || !in || bytes <= 0) return 0;
    for (i = 0; i < 4; i++) {
        ref_u[i] = g_car.w[i].brake_u;
        ref_b[i] = g_car.w[i].brake;
        ref_pu[i] = g_car.w[i].pl_brake_u;
    }
    memset(&b, 0, sizeof(b));
    b.p = (unsigned char *)(uintptr_t)in;
    b.cap = (size_t)bytes;
    b.mode = 1;
    rp_walk(&b);
    g_rp_give_line = b.bad > 0 ? b.bad_line : 0;
    if (b.bad || b.n != (size_t)bytes) return 0;
    return rp_onboard_ok(&g_car, ref_u, ref_b, ref_pu) ? 1 : -1;
}

void phys_rp_env_take(PhysRpEnv *e) {
    int k;
    memset(e, 0, sizeof(*e));
    e->wx = g_wx;
    e->ctx = g_ctx;
    e->limiter_on = g_limiter_on;
    e->pit_speed = g_pit_speed;
    e->pit_lane = g_car.dmg.pit_lane;
    e->wake_on = g_car.pa.wake_on;
    for (k = 0; k < 3; k++) {
        e->wake[0][k] = (float)g_car.pa.wake[0][k];
        e->wake[1][k] = (float)g_car.pa.wake[1][k];
    }
    e->fail_scale = g_fail_scale;
    e->dent_clock = g_dent_clock;
    e->pass_fz = g_pass_fz;
    e->pass_grid = g_self_grid;
    e->grid_key = g_car.grid_key;
    e->starter_bound = g_starter_bound;
    e->water_surface = water_surface_present() != 0;
}

void phys_rp_env_give(const PhysRpEnv *e) {
    int k;
    phys_set_weather(&e->wx);
    g_ctx = e->ctx;
    g_limiter_on = e->limiter_on != 0;
    g_pit_speed = e->pit_speed;
    g_car.dmg.pit_lane = e->pit_lane != 0;
    for (k = 0; k < 3; k++) {
        g_car.pa.wake[0][k] = e->wake[0][k];
        g_car.pa.wake[1][k] = e->wake[1][k];
    }
    g_car.pa.wake_on = e->wake_on != 0;
    g_fail_scale = e->fail_scale > 0 ? e->fail_scale : 1.0f;
    g_dent_clock = e->dent_clock;
    g_pass_fz = e->pass_fz;
    g_self_grid = e->pass_grid;
    g_car.grid_key = e->grid_key;
    g_starter_bound = e->starter_bound != 0;
}

unsigned phys_rp_draws(void) {
    return g_rp_draws;
}

int phys_rp_broken(void) {
    const Damage *dm = &g_car.dmg;
    int i;
    if (dm->engine_dead || dm->wing_off[0] || dm->wing_off[1]) return 1;
    for (i = 0; i < PHYS_PARTS; i++) {
        if (dm->part_off[i] || dm->part_semi[i] || dm->part_cut[i]) return 1;
    }
    for (i = 0; i < 4; i++) {
        if (dm->wheel_off[i] || dm->flat[i]) return 1;
        if (dm->hub_shift[i][0] != 0 || dm->hub_shift[i][1] != 0 || dm->hub_shift[i][2] != 0 || dm->hub_turn[i][0] != 0 ||
            dm->hub_turn[i][1] != 0)
            return 1;
    }
    return 0;
}

void phys_rp_pose(float pos[3], float rot[9], float vel[3]) {
    phys_body(pos, rot, vel);
}
/* The car between two calls as the steps leave it, the call's environment and what the rest of the game takes from it
   (impacts, lines met, sounds, effects) set aside: a 64-bit hash, the same before a call as after the one before it
   unless something else than the steps changed the car (a pit stop, a repair, a setup, a placement). */
static Car g_rp_scratch;

static void rp_car_masked(Car *c) {
    memcpy(c, &g_car, sizeof(Car));
    /* A float taken into its double by a reader between calls (pl_take: the CG of the setup after a call, read by the
       wheels' drawing) is what the call's own pl_take does first: the copy taken already, as the call will see it. */
    pl_take(c);
    memset(c->dmg.out, 0, sizeof(c->dmg.out));
    c->dmg.out_n = 0;
    c->dmg.pit_lane = 0;
    c->dmg.scrape_force = c->dmg.scrape_speed = 0;
    memset(c->pa.wake, 0, sizeof(c->pa.wake));
    c->pa.wake_on = 0;
    c->grid_key = 0;
    c->trig = c->trig_edge = c->trig_seen = 0;
    memset(c->trig_part, 0, sizeof(c->trig_part));
    memset(c->seen_part, 0, sizeof(c->seen_part));
    memset(c->seen_tin, 0, sizeof(c->seen_tin));
    c->lc_sounds = 0;
    c->snd_j = 0;
    memset(c->snd_pt, 0, sizeof(c->snd_pt));
    c->snd_surf = 0;
    c->scr_vol = c->scr_pitch = 0;
    memset(c->scr_pt, 0, sizeof(c->scr_pt));
    c->fx_backfire_t = 0;
    c->fx_backfire_n = 0;
    c->fx_rim_mask = 0;
    memset(c->fx_rim_p, 0, sizeof(c->fx_rim_p));
    memset(c->fx_rim_v, 0, sizeof(c->fx_rim_v));
    memset(c->fx_aib_req, 0, sizeof(c->fx_aib_req));
    c->fx_aib_nreq = 0;
    memset(c->fx_aib_n, 0, sizeof(c->fx_aib_n));
    memset(c->fx_aib_side, 0, sizeof(c->fx_aib_side));
    memset(c->fx_aib_v, 0, sizeof(c->fx_aib_v));
}

unsigned long long phys_rp_car_hash(void) {
    Car *c = &g_rp_scratch;
    const unsigned char *p = (const unsigned char *)c;
    unsigned long long h = 0xCBF29CE484222325ull;
    size_t i;
    rp_car_masked(c);
    for (i = 0; i < sizeof(Car); i += 8) {
        unsigned long long x = 0;
        memcpy(&x, p + i, sizeof(Car) - i < 8 ? sizeof(Car) - i : 8);
        h = (h ^ x) * 0x100000001B3ull;
        h ^= h >> 29;
    }
    return h;
}

/* Test words of the re-simulation (net.c "mpcheat="): the player's car made stronger than its files on this machine only,
   as a cheat that writes into the game's memory would: the engine's full-throttle torque times k (its closed throttle
   kept), the tyres' forces times k (their load curves' terms), the body's mass times k. */
int phys_test_cheat(int kind, float k) {
    Car *c = &g_car;
    int i, a, j;
    if (!g_loaded || c->ai_body || !(k > 0)) return 0;
    switch (kind) {
    case PHYS_CHEAT_POWER:
        for (i = 0; i < D->eng_n; i++) D->eng_d[i] = (preal)k * (D->eng_t0[i] + D->eng_d[i]) - D->eng_t0[i];
        return D->eng_n > 0;
    case PHYS_CHEAT_GRIP:
        for (i = 0; i < 4; i++) {
            for (a = 0; a < 2; a++) {
                for (j = 0; j < 3; j++) c->w[i].ls[a][j] *= (preal)k;
            }
        }
        return 1;
    case PHYS_CHEAT_MASS:
        if (!c->mb || !g_mb.on) return 0;
        {
            MbBody *y = &g_mb.s.b[g_mb.body];
            mbreal in[3];
            for (j = 0; j < 3; j++) in[j] = y->in[j] * (mbreal)k;
            mb_body_mass(y, y->m * (mbreal)k, in);
        }
        return 1;
    default: return 0;
    }
}
#endif
