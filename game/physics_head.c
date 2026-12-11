/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The driver's head (spec_reglages C.3): a rigid head held to the body by springs, which the cockpit's camera
   follows. */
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

Head g_head;

/* Three components of a line, as the player's preal (kv_entry_pr). */
#define KV_PR3(dst, e) do { int j_; for (j_ = 0; j_ < 3; j_++) (dst)[j_] = kv_entry_pr(e, j_); } while (0)

static void mat_mul_vec(const preal m[9], const preal v[3], preal out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = m[k] * v[0] + m[3 + k] * v[1] + m[6 + k] * v[2];
}

void mat_tmul_vec(const preal m[9], const preal v[3], preal out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = m[3 * k] * v[0] + m[3 * k + 1] * v[1] + m[3 * k + 2] * v[2];
}

/* Rotation vector (axis x angle) of a rotation matrix. */
static void rot_vector(const preal m[9], preal out[3]) {
    preal c = PR(0.5) * (m[0] + m[4] + m[8] - PR(1.0)), a, s;
    out[0] = m[5] - m[7];
    out[1] = m[6] - m[2];
    out[2] = m[1] - m[3];
    c = PR_FMAX(PR(-1.0), PR_FMIN(PR(1.0), c));
    a = PR_ACOS(c);
    s = PR_SIN(a);
    if (s > PR(1e-6)) {
        preal f = a / (PR(2.0) * s);
        out[0] *= f;
        out[1] *= f;
        out[2] *= f;
    } else {
        out[0] *= PR(0.5);
        out[1] *= PR(0.5);
        out[2] *= PR(0.5);
    }
}

/* Rotation matrix of a rotation vector (column-major). */
static void rot_matrix(const preal v[3], preal m[9]) {
    preal a = PR_SQRT(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    preal x = 0, y = 0, z = 0, c = PR_COS(a), s = PR_SIN(a), t = PR(1.0) - c;
    if (a > PR(1e-9)) {
        x = v[0] / a;
        y = v[1] / a;
        z = v[2] / a;
    }
    m[0] = c + x * x * t;     m[3] = x * y * t - z * s; m[6] = x * z * t + y * s;
    m[1] = y * x * t + z * s; m[4] = c + y * y * t;     m[7] = y * z * t - x * s;
    m[2] = z * x * t - y * s; m[5] = z * y * t + x * s; m[8] = c + z * z * t;
}

/* The head relative to the body: position from its rest point (car frame) and rotation vector, both x Head Physics,
   the rotation also x Head Rotation; held to MinPos..MaxPos / MinOri..MaxOri when clamp is set. */
void head_offset(const Car *c, preal dp[3], preal dr[3], int clamp) {
    preal hp = settings_value("Head Physics", PR(1.0)), hr = settings_value("Head Rotation", PR(1.0));
    preal d[3], rel[9];
    int k, j;
    for (k = 0; k < 3; k++) d[k] = g_head.pos[k] - c->pl_pos[k];
    mat_tmul_vec(c->pl_rot, d, dp);
    for (k = 0; k < 3; k++) dp[k] = hp * (dp[k] - g_head.ref[k]);
    /* rel = R_body^T R_head */
    for (j = 0; j < 3; j++) mat_tmul_vec(c->pl_rot, g_head.rot + 3 * j, rel + 3 * j);
    rot_vector(rel, dr);
    for (k = 0; k < 3; k++) dr[k] *= hp * hr;
    if (!clamp) return;
    for (k = 0; k < 3; k++) {
        dp[k] = PR_FMAX(g_head.min_pos[k], PR_FMIN(g_head.max_pos[k], dp[k]));
        dr[k] = PR_FMAX(g_head.min_ori[k], PR_FMIN(g_head.max_ori[k], dr[k]));
    }
}

/* The head at its rest point on the body, still. */
static void head_place(const Car *c) {
    preal p[3];
    int k;
    mat_mul_vec(c->pl_rot, g_head.ref, p);
    for (k = 0; k < 3; k++) {
        g_head.pos[k] = c->pl_pos[k] + p[k];
        g_head.vel[k] = c->pl_vel[k];
        g_head.avel[k] = 0;
    }
    PMEMCPY(g_head.rot, c->pl_rot, sizeof(g_head.rot));
}

/* One step of the head against the body's state (world): springs, gravity, semi-implicit Euler. When still is set
   the body is held at rest (settling under 1 g at load). */
void head_step(const Car *c, preal h) {
    preal force[3] = {0, -g_head.mass * PL_GRAVITY, 0}, torque[3] = {0, 0, 0}, cgw[3], tl[3], al[3], a[3];
    int i, k;
    {
        /* A car placed somewhere else (garage, grid, reset) takes its head along. */
        preal rest[3], gap[3];
        mat_mul_vec(c->pl_rot, g_head.ref, rest);
        for (k = 0; k < 3; k++) gap[k] = g_head.pos[k] - c->pl_pos[k] - rest[k];
        if (PDOT3(gap, gap) > PR(0.09)) head_place(c);
    }
    PTO_WORLD(c->pl_rot, c->pl_cg, cgw);
    for (k = 0; k < 3; k++) cgw[k] += c->pl_pos[k];
    for (i = 0; i < g_head.springs; i++) {
        const HeadSpring *sp = &g_head.spring[i];
        preal bl[3], pb[3], ph[3], ah[3], d[3], vb[3], vh[3], w[3], n[3], arm[3], x, xc, ke, ce, f[3], len;
        for (k = 0; k < 3; k++) bl[k] = g_head.ref[k] + sp->body[k];
        mat_mul_vec(c->pl_rot, bl, pb);
        for (k = 0; k < 3; k++) pb[k] += c->pl_pos[k];
        mat_mul_vec(g_head.rot, sp->head, ah);
        for (k = 0; k < 3; k++) ph[k] = g_head.pos[k] + ah[k];
        for (k = 0; k < 3; k++) {
            d[k] = pb[k] - ph[k];
            arm[k] = pb[k] - cgw[k];
        }
        PCROSS3(c->pl_avel, arm, vb);
        PCROSS3(g_head.avel, ah, vh);
        for (k = 0; k < 3; k++) w[k] = (c->pl_vel[k] + vb[k]) - (g_head.vel[k] + vh[k]);
        if (sp->type == 0) {
            mat_mul_vec(c->pl_rot, sp->dir, n);
        } else {
            len = PR_SQRT(PDOT3(d, d));
            if (len < PR(1e-9)) continue;
            for (k = 0; k < 3; k++) n[k] = d[k] / len;
        }
        x = PDOT3(n, d);
        if (sp->coll > 0 && PR_FABS(x) < sp->coll) continue;
        xc = PR_FMAX(-PR(0.05), PR_FMIN(PR(0.05), x));
        ke = sp->k + sp->k2 * xc;
        ce = sp->c + sp->c2 * xc;
        if (sp->type == 2) {
            for (k = 0; k < 3; k++) f[k] = ke * x * n[k] + ce * w[k];
        } else {
            preal m = ke * x + ce * PDOT3(n, w);
            if (sp->coll > 0 && m * x < 0) m = 0;
            for (k = 0; k < 3; k++) f[k] = m * n[k];
        }
        for (k = 0; k < 3; k++) force[k] += f[k];
        PCROSS3(ah, f, n);
        for (k = 0; k < 3; k++) torque[k] += n[k];
    }
    for (k = 0; k < 3; k++) {
        g_head.vel[k] += h * force[k] / g_head.mass;
        g_head.pos[k] += h * g_head.vel[k];
    }
    /* Angular: the torque in the head frame over its diagonal inertia. */
    mat_tmul_vec(g_head.rot, torque, tl);
    for (k = 0; k < 3; k++) al[k] = tl[k] / (g_head.inertia[k] > PR(1e-6) ? g_head.inertia[k] : PR(1e-6));
    mat_mul_vec(g_head.rot, al, a);
    for (k = 0; k < 3; k++) g_head.avel[k] += h * a[k];
    {
        preal dv[3], dm[9], r[9];
        int j;
        for (k = 0; k < 3; k++) dv[k] = g_head.avel[k] * h;
        rot_matrix(dv, dm);
        for (j = 0; j < 3; j++) mat_mul_vec(dm, g_head.rot + 3 * j, r + 3 * j);
        PMEMCPY(g_head.rot, r, sizeof(r));
    }
}

void phys_head_setup(const char *veh_path, const float eye[3]) {
    static Kv kv[96];
    char dir[PATH_CAP], name[96], path[PATH_CAP];
    const Kv *k;
    static Kv veh[256];
    int n, i, j, squared = 0;
    memset(&g_head, 0, sizeof(g_head));
    if (!veh_path || !veh_path[0]) return;
    n = read_kv(veh_path, veh, (int)(sizeof(veh) / sizeof(veh[0])));
    k = n > 0 ? kv_find(veh, n, 0, "HeadPhysics") : 0;
    if (!k || !k->str[0]) return;
    str_copy(name, sizeof(name), k->str);
    parent_of(veh_path, dir, sizeof(dir));
    /* A reference of the VEH (spec_shared 1): from its folder up to VehiclesDir, ".INI" added without a dot; the AE86
       names a HeadPhysics.ini found in GameData\Vehicles. */
    if (!veh_ref_find(dir, vref_vehicles_dir(), name, ".INI", path, sizeof(path))) return;
    n = read_kv(path, kv, 96);
    if (n <= 0) return;
    g_head.mass = PR(6.0);
    g_head.inertia[0] = g_head.inertia[1] = g_head.inertia[2] = PR(0.03);
    for (j = 0; j < 3; j++) {
        g_head.min_pos[j] = PR(-0.05);
        g_head.max_pos[j] = PR(0.05);
        g_head.min_ori[j] = PR(-0.1);
        g_head.max_ori[j] = PR(0.1);
    }
    for (i = 0; i < n; i++) {
        const Kv *e = &kv[i];
        HeadSpring *sp = g_head.springs > 0 ? &g_head.spring[g_head.springs - 1] : 0;
        if (strcasecmp(e->key, "HeadMass") == 0 && e->n) g_head.mass = e->v[0] > 0.1f ? kv_entry_pr(e, 0) : PR(0.1);
        else if (strcasecmp(e->key, "HeadInertia") == 0 && e->n >= 3) KV_PR3(g_head.inertia, e);
        else if (strcasecmp(e->key, "MinPos") == 0 && e->n >= 3) KV_PR3(g_head.min_pos, e);
        else if (strcasecmp(e->key, "MaxPos") == 0 && e->n >= 3) KV_PR3(g_head.max_pos, e);
        /* The limits in radians as the reader turns them, each value x 0.017453292519943295; in float the port's x pi /
           180, to the bit. */
        else if (strcasecmp(e->key, "MinOri") == 0 && e->n >= 3) {
            for (j = 0; j < 3; j++) g_head.min_ori[j] = PL_FD(kv_entry_pr(e, j) * PR(3.14159265) / PR(180.0), kv_entry_pr(e, j) * PL_DEG);
        } else if (strcasecmp(e->key, "MaxOri") == 0 && e->n >= 3) {
            for (j = 0; j < 3; j++) g_head.max_ori[j] = PL_FD(kv_entry_pr(e, j) * PR(3.14159265) / PR(180.0), kv_entry_pr(e, j) * PL_DEG);
        } else if (strcasecmp(e->key, "Spring") == 0 && g_head.springs < HEAD_SPRINGS) {
            sp = &g_head.spring[g_head.springs++];
            memset(sp, 0, sizeof(*sp));
            sp->type = strncasecmp(e->str, "Sliding", 7) == 0 ? 0 : strncasecmp(e->str, "Normal", 6) == 0 ? 1 : 2;
            squared = 0;
        } else if (sp && strcasecmp(e->key, "SpringDir") == 0 && e->n >= 3) KV_PR3(sp->dir, e);
        else if (sp && strcasecmp(e->key, "SpringHead") == 0 && e->n >= 3) KV_PR3(sp->head, e);
        else if (sp && strcasecmp(e->key, "SpringBody") == 0 && e->n >= 3) KV_PR3(sp->body, e);
        else if (sp && strcasecmp(e->key, "SpringCollLen") == 0 && e->n) sp->coll = kv_entry_pr(e, 0);
        else if (sp && strcasecmp(e->key, "SpringSquared") == 0 && e->n >= 2) {
            sp->k2 = kv_entry_pr(e, 0);
            sp->c2 = kv_entry_pr(e, 1);
            squared = 1;
        } else if (sp && strcasecmp(e->key, "SpringParams") == 0 && e->n >= 2) {
            sp->k = kv_entry_pr(e, 0);
            sp->c = kv_entry_pr(e, 1);
            if (!squared) sp->k2 = sp->k * PR(20.0) / PR(3.0);
        }
    }
    if (g_head.springs <= 0) return;
    if (eye) PCOPY(g_head.ref, eye, 3);
    g_head.on = 1;
    /* Settling at load: the head sinks under 1 g, body still, until it stops; the body's attachment points then
       move and turn by that sag (as seen through Head Physics / Head Rotation, without bounds), and the head goes
       back to its rest point: still under 1 g the view does not move. */
    {
        Car body;
        preal dp[3], dr[3], m[9];
        memset(&body, 0, sizeof(body));
        body.pl_rot[0] = body.pl_rot[4] = body.pl_rot[8] = PR(1.0);
        head_place(&body);
        for (i = 0; i < 65536; i++) {
            head_step(&body, i < 2048 ? PR(1.0) / PR(720.0) : PR(1.0) / PR(360.0));
            if (i > 256 && PDOT3(g_head.vel, g_head.vel) < PR(1e-10) && PDOT3(g_head.avel, g_head.avel) < PR(1e-10)) break;
        }
        head_offset(&body, dp, dr, 0);
        /* The body points take, from the head's rest point, the place they had from the sagged head. */
        for (j = 0; j < 3; j++) dr[j] = -dr[j];
        rot_matrix(dr, m);
        for (i = 0; i < g_head.springs; i++) {
            HeadSpring *sp = &g_head.spring[i];
            preal b[3];
            for (j = 0; j < 3; j++) b[j] = sp->body[j] - dp[j];
            mat_mul_vec(m, b, sp->body);
        }
        pl_take(&g_car);
        head_place(&g_car);
    }
}

int phys_head_offset(float dpos[3], float drot[3]) {
    preal dp[3], dr[3];
    if (!g_head.on) {
        memset(dpos, 0, 3 * sizeof(float));
        memset(drot, 0, 3 * sizeof(float));
        return 0;
    }
    if (g_car.ai_body) {
        /* The player's car driven by the AI: no head simulated (the full model is frozen), the offsets as they were at
           the switch (spec_controle_ia 4.8, "frozen"). */
        PCOPY(dpos, g_head.held_dp, 3);
        PCOPY(drot, g_head.held_dr, 3);
        return 1;
    }
    pl_take(&g_car);
    head_offset(&g_car, dp, dr, 1);
    PCOPY(dpos, dp, 3);
    PCOPY(drot, dr, 3);
    return 1;
}
