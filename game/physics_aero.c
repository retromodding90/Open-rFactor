/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The player's aero at each evaluation (spec_aero_joueur 1.4-1.7, 2.3-2.6, 3-8) and the drafting between the cars
   (spec_annexes_physique 4, spec_aero_joueur 10). */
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

/* ---------- the player's aero: each evaluation (spec_aero_joueur 1.4-1.7, 2.3-2.6, 3-8) ---------- */

/* Heights under the body points, with the material's relief as for the tyres, and under the front wing's centre,
   without (spec 2.3, 2.5), from the pose: the game's probe from 0.15 m above the point (track_ground: the surface
   nearest that origin, none more than 0.35 m above it, the triangle of the point's last probe tried first). A point
   with no ground keeps its height; the wing then takes FWMaxHeight. A lost front wing is not measured. */
void aero_heights(Car *c) {
    PlayerAero *a = &c->pa;
    int j, k;
    for (j = 0; j < BODY_POINTS; j++) {
        preal p[3];
        float gy, n[3];
        const TrackTerrain *ter = 0;
        if (a->same[j] != j) {
            a->h[j] = a->h[a->same[j]];
            continue;
        }
        PTO_WORLD(c->pl_rot, a->pl_pt[j], p);
        for (k = 0; k < 3; k++) p[k] += c->pl_pos[k];
        if (track_ground(p[0], p[1] + PR(0.15), p[2], PR(0.35), &a->tri[j], &gy, n, &ter)) {
            a->h[j] = p[1] - (ground_relief(ter, p[0], p[2]) + gy);
            if (n[1] < 0) {
                n[0] = -n[0];
                n[1] = -n[1];
                n[2] = -n[2];
            }
            PCOPY(a->n[j], n, 3);
            a->mu[j] = ter ? ter->coll_frict : 0;
            a->ter[j] = ter;
        }
    }
    if (a->wing[0].on && !c->dmg.wing_off[0]) {
        preal p[3];
        float gy;
        PTO_WORLD(c->pl_rot, a->wing[0].at, p);
        for (k = 0; k < 3; k++) p[k] += c->pl_pos[k];
        a->h_fw = track_ground(p[0], p[1] + PR(0.15), p[2], PR(0.35), &a->fw_tri, &gy, 0, 0) ? p[1] - gy : a->fw_max_height;
    }
}

/* Heights before the first evaluation, then measured from the pose. The game's preparation gives point j the value of
   the setup's entry at 0x300 j (the same value becomes jack j's own offset): for points 0-3 the RideHeight of wheel j,
   which the port takes; for points 4-11 the entries read past the four wheel blocks, general settings 2, 14, 26, 38, 50
   (rear compound, left track bar, a third spring's damper, coast, 5th gear: none negative) and three reads past the
   setup's 57 general settings, which the port cannot have. Those heights only matter for a point that finds no ground
   at the first evaluation, and only when under 0 (body against ground): the port gives them their corner's ride height
   (spec_aero_joueur 14.1, lifted). */
void aero_place(Car *c) {
    PlayerAero *a = &c->pa;
    int j;
    pl_take(c);
    for (j = 0; j < BODY_POINTS; j++) {
        a->h[j] = c->w[j & 3].pl_ride_height;
        a->n[j][0] = a->n[j][2] = 0;
        a->n[j][1] = 1.0f;
        a->mu[j] = 0;
        a->tri[j] = 0;
    }
    a->fw_tri = 0;
    a->h_fw = a->fw_max_height;
    a->wake_on = 0;
    memset(a->wake, 0, sizeof(a->wake));
    c->ram_speed = 0;
    aero_heights(c);
}

/* The body against the ground at the body points (spec 2.6, inventory 4.19): under the surface, a spring |k| (-h) and
   a damper -|c| v.n along the ground's normal; while that pushes, a friction |mu| mu_mat against the sliding speed,
   proportional to it below 1 m/s. */
void body_ground(Car *c, const preal cgw[3], preal force[3], preal torque[3]) {
    const PlayerAero *a = &c->pa;
    int j, k;
    for (j = 0; j < BODY_POINTS; j++) {
        const preal *n = a->n[j];
        preal p[3], arm[3], v[3], vt[3], f[3], t[3], vn, fn, len, mu;
        if (a->same[j] != j || !(a->h[j] < 0)) continue;
        PTO_WORLD(c->pl_rot, a->pl_pt[j], p);
        for (k = 0; k < 3; k++) arm[k] = p[k] + c->pl_pos[k] - cgw[k];
        PCROSS3(c->pl_avel, arm, v);
        for (k = 0; k < 3; k++) v[k] += c->pl_vel[k];
        vn = PDOT3(v, n);
        fn = a->ut_k * -a->h[j] - a->ut_c * vn;
        if (!(fn > 0)) continue;
        for (k = 0; k < 3; k++) vt[k] = v[k] - vn * n[k];
        len = PR_SQRT(PDOT3(vt, vt));
        if (len > PR(1.0)) {
            for (k = 0; k < 3; k++) vt[k] /= len;
        }
        fn *= (preal)a->count[j];
        mu = a->ut_mu * a->mu[j];
        for (k = 0; k < 3; k++) {
            f[k] = fn * (n[k] - mu * vt[k]);
            force[k] += f[k];
        }
        PCROSS3(arm, f, t);
        for (k = 0; k < 3; k++) torque[k] += t[k];
    }
}

/* The wake's air speed in car axes at car-space depth z (spec 10.5): A' + (B' - A') (1 + k (z - z0)) / 2 with k =
   DraftBalanceMult; the game measures z from the body's CG and takes z0 = o_z (car +0x1E40, the whole car's CG aimed at
   less the body's), so z - z0 is the depth from the whole car's CG; inside a call of the multibody car the Car's CG is
   the body's, and mb_whole_cg_z gives the whole car's (spec_aero_joueur 10.7, 14.7, lifted; z0 was the body's CG). */
static void aero_wake(const Car *c, preal z, preal w[3]) {
    const PlayerAero *a = &c->pa;
    preal t;
    int k;
    if (!a->wake_on) {
        w[0] = w[1] = w[2] = 0;
        return;
    }
    t = PR(0.5) * (PR(1.0) + a->draft_balance * (z - mb_whole_cg_z(c)));
    for (k = 0; k < 3; k++) {
        preal al = PDOT3(c->pl_rot + 3 * k, a->wake[0]), bl = PDOT3(c->pl_rot + 3 * k, a->wake[1]);
        w[k] = al + (bl - al) * t;
    }
}

/* ---------- drafting (spec_annexes_physique 4, spec_aero_joueur 10) ----------
   Eight times a second every car on the track leaves a wake along the arc it is driving, and every car samples the
   others' 1 m ahead of and 1 m behind its CG. The samples stay fixed in world axes until the next update; the player's
   aero turns them into car axes at each evaluation (aero_wake), the AI takes their mean. */

#define WAKE_ROWS 137
#define WAKE_COLS 16
#define WAKE_LEAD 25.0025f /* the leader's row */

static float g_draft_rfm[7];
static unsigned g_draft_rfm_mask;
float g_ai_wake[3]; /* the AI car's mean wake for its next call (world), phys_set_ai_wake */

void phys_set_drafting(const float v[7], unsigned mask) {
    int k;
    g_draft_rfm_mask = v ? mask : 0;
    for (k = 0; k < 7; k++) g_draft_rfm[k] = v ? v[k] : 0;
}

/* The loaded vehicle's wake table (spec_aero_joueur 10.3), built with its definition: each key of [BODYAERO], else the
   series' Drafting{} (phys_set_drafting), else the game's default (0.195, 2, 2, 1.9, 0.35, 2, 5). Row i runs from 25.0025
   rows ahead of the leader (g = 1 - (25.0025 - i) / 25.0025, A = b g^e_L, side s = g^e_SL) to 112 behind it
   (g = 1 - (i - 25.0025) / 112, A = b g^e_F, s = g^e_SF); its core half-width W = max(0.1, w - 0.8 + i / 14) columns.
   Column j < W: A (1 - j / W); W <= j < W + 5.5: a negative side band -(1 / 2.75) min(sigma A / W, A) s t, t rising
   from 0 to 2.75 and back over it; the last row and column 0. Values are per unit of the leader's speed. */
void draft_setup(void) {
    static const char *const keys[7] = {"BaseDropoff", "LeadingExponent", "FollowingExponent", "VehicleWidth", "SideEffect",
                                        "SideLeadingExponent", "SideFollowingExponent"};
    static const float defs[7] = {0.195f, 2.0f, 2.0f, 1.9f, 0.35f, 2.0f, 5.0f};
    float *p = D->draft;
    int i, j, k;
    for (k = 0; k < 7; k++) {
        p[k] = kv_value(D->hdv, D->hdv_count, "BODYAERO", keys[k], 0, (g_draft_rfm_mask >> k & 1) ? g_draft_rfm[k] : defs[k]);
    }
    if (!D->draft_t) D->draft_t = xmalloc(sizeof(float) * WAKE_ROWS * WAKE_COLS);
    for (i = 0; i < WAKE_ROWS; i++) {
        float x = (float)i, wi = sim_fmaxf(0.1f, p[3] - 0.8f + x / 14.0f), g, a, side;
        if (x < WAKE_LEAD) {
            g = 1.0f - (WAKE_LEAD - x) / WAKE_LEAD;
            a = p[0] * sim_powf(g, p[1]);
            side = sim_powf(g, p[5]);
        } else {
            g = 1.0f - (x - WAKE_LEAD) / 112.0f;
            a = p[0] * sim_powf(g, p[2]);
            side = sim_powf(g, p[6]);
        }
        for (j = 0; j < WAKE_COLS; j++) {
            float y = (float)j, t = 0;
            if (i == WAKE_ROWS - 1 || j == WAKE_COLS - 1) t = 0;
            else if (y < wi) t = a * (1.0f - y / wi);
            else if (y < wi + 5.5f) t = -(1.0f / 2.75f) * sim_fminf(p[4] * a / wi, a) * side * (y < wi + 2.75f ? y - wi : wi + 5.5f - y);
            D->draft_t[i * WAKE_COLS + j] = t;
        }
    }
}

/* A leader's wake (spec_aero_joueur 10.2): its arc's centre C, radius R and angle theta of its CG about C, sigma = its
   horizontal speed V (negative turning the other way), the wake's length 1.39 V and width 0.888 sqrt V. */
typedef struct WakeLead {
    const float *t;
    float c[2], r, theta, sigma, len, wid, reach2;
    float x[3];
} WakeLead;

/* The wake at sample s from one leader (spec_aero_joueur 10.4 steps 1-5), q: its value along the arc (0 outside). */
static int wake_sample(const WakeLead *l, const float s[3], float *q, float *phi) {
    float d[3], dx, dz, dl, u, w, fu, fw, a0, a1;
    int k, i, j;
    for (k = 0; k < 3; k++) d[k] = s[k] - l->x[k];
    if (sim_dot3(d, d) >= l->reach2) return 0;
    dx = s[0] - l->c[0];
    dz = s[2] - l->c[1];
    *phi = sim_atan2f(dx, dz);
    dl = l->sigma <= 0 ? *phi - l->theta : l->theta - *phi;
    while (dl > 3.14159265f) dl -= 6.2831853f;
    while (dl <= -3.14159265f) dl += 6.2831853f;
    u = dl * l->r * (float)WAKE_ROWS / l->len + WAKE_LEAD;
    if (!(u > 0 && u < 135.99998f)) return 0;
    w = fabsf(l->r - sqrtf(dx * dx + dz * dz)) * (float)WAKE_COLS / l->wid;
    if (!(w < 14.999998f)) return 0;
    i = (int)u;
    j = (int)w;
    fu = u - (float)i;
    fw = w - (float)j;
    a0 = l->t[i * WAKE_COLS + j] + (l->t[i * WAKE_COLS + j + 1] - l->t[i * WAKE_COLS + j]) * fw;
    a1 = l->t[(i + 1) * WAKE_COLS + j] + (l->t[(i + 1) * WAKE_COLS + j + 1] - l->t[(i + 1) * WAKE_COLS + j]) * fw;
    *q = (a0 + (a1 - a0) * fu) * l->sigma;
    return 1;
}

/* Every car's wake samples (spec_annexes_physique 4.1, spec_aero_joueur 10.2, 10.4): each car with a vehicle (def >= 0)
   and some horizontal speed leaves a wake; each car samples the others' (never its own) at its CG minus and plus its z
   axis. A sample is the sum of q (cos phi, 0, -sin phi), scaled by sqrt(sum q^2) / sum |q|. */
void phys_wake(PhysWakeCar *cars, int n) {
    WakeLead lead[n > 0 ? n : 1];
    int i, j, s, k;
    for (i = 0; i < n; i++) {
        const PhysWakeCar *v = &cars[i];
        WakeLead *l = &lead[i];
        float vh = sqrtf(v->vel[0] * v->vel[0] + v->vel[2] * v->vel[2]), dx, dz, lat, kap;
        const VehDef *def = v->def >= 0 && v->def < g_def_n ? g_defs[v->def] : 0;
        l->t = def ? def->draft_t : 0;
        l->reach2 = 0;
        if (!l->t || !(vh > 1.0e-3f)) continue;
        dx = v->vel[0] / vh;
        dz = v->vel[2] / vh;
        l->len = 1.39f * vh;
        l->wid = 0.888f * sqrtf(vh);
        l->reach2 = l->len * l->len + l->wid * l->wid;
        lat = v->acc[0] * dz - v->acc[2] * dx;
        kap = 0.55f * lat;
        l->r = kap != 0 ? sim_fminf(vh * vh / fabsf(kap), 1.0e6f) : 1.0e6f;
        l->sigma = kap >= 0 ? vh : -vh;
        l->c[0] = v->cg[0] + (kap >= 0 ? 1.0f : -1.0f) * l->r * dz;
        l->c[1] = v->cg[2] - (kap >= 0 ? 1.0f : -1.0f) * l->r * dx;
        l->theta = sim_atan2f(v->cg[0] - l->c[0], v->cg[2] - l->c[1]);
        memcpy(l->x, v->cg, sizeof(l->x));
    }
    for (j = 0; j < n; j++) {
        PhysWakeCar *f = &cars[j];
        for (s = 0; s < 2; s++) {
            float pt[3], sum[3] = {0, 0, 0}, sa = 0, s2 = 0;
            for (k = 0; k < 3; k++) pt[k] = f->cg[k] + (s ? f->z[k] : -f->z[k]);
            for (i = 0; i < n; i++) {
                float q, phi;
                if (i == j || !(lead[i].reach2 > 0) || !wake_sample(&lead[i], pt, &q, &phi)) continue;
                sum[0] += q * sim_cosf(phi);
                sum[2] -= q * sim_sinf(phi);
                sa += fabsf(q);
                s2 += q * q;
            }
            for (k = 0; k < 3; k++) f->wake[s][k] = sa > 0 ? sum[k] * sqrtf(s2) / sa : 0;
        }
    }
}

/* The loaded car's samples A (1 m ahead) and B (1 m behind), world air speed: the player's aero reads them. */
void phys_set_wake(const float a[3], const float b[3]) {
    PlayerAero *pa = &g_car.pa;
    PCOPY(pa->wake[0], a, 3);
    PCOPY(pa->wake[1], b, 3);
    pa->wake_on = sim_dot3(a, a) > 0 || sim_dot3(b, b) > 0;
}

void phys_set_ai_wake(const float w[3]) {
    int k;
    for (k = 0; k < 3; k++) g_ai_wake[k] = w ? w[k] : 0;
}

/* The loaded car's point and acceleration for the wakes (spec_aero_joueur 10.4): the player's multibody car at the
   whole car's CG aimed at by the placement (body CG + R o), the others at their CG; the acceleration of the car's last
   evaluation (phys_accel). */
void phys_draft_point(float x[3]) {
    const Car *c = &g_car;
    float l[3];
    int k;
    mb_whole_cg(c, l);
    sim_to_world(c->rot, l, x);
    for (k = 0; k < 3; k++) x[k] += c->pos[k];
}

void phys_place_offset(float l[3]) {
    mb_whole_cg(&g_car, l);
}

void phys_accel(float a[3]) {
    PCOPY(a, g_car.acc, 3);
}

/* Yaw factor f(psi) (spec 1.5) from the element's local air speed: [1 - S (1 - cos^8 psi)] P(psi), the peak
   P = 1 + (M - 1)(1 - cos(pi psi / psi_p)) / 2 below 2 psi_p; 1 in still air. */
static preal yaw_factor(const AeroYaw *y, preal ux, preal uz) {
    preal q = ux * ux + uz * uz, c, f;
    if (!(q > 0)) return PR(1.0);
    c = uz * uz / q;
    c *= c;
    f = PR(1.0) - y->side * (PR(1.0) - c * c);
    if (y->half != 0 && y->k > 0) {
        preal psi = PR_FABS(PR_ATAN2(ux, -uz));
        if (psi < y->peak2) f *= PR(1.0) + y->half * (PR(1.0) - PR_COS(y->k * psi));
    }
    return f;
}

/* Force of a table element in car axes (spec 1.4): each axis meets the triplet of its direction of motion (left,
   up, aft when positive), times its square; the lift of the fore/aft triplet takes the lift speed s. fore replaces
   the file's Fore triplet. */
static void table_force(const preal dir[6][3], const preal fore[3], const preal u[3], preal s, preal f[3]) {
    const preal *x = dir[u[0] > 0 ? 0 : 1], *y = dir[u[1] > 0 ? 2 : 3];
    preal z[3];
    preal x2 = u[0] * u[0], y2 = u[1] * u[1], z2 = u[2] * u[2];
    if (u[2] > 0) PCOPY(z, dir[4], 3);
    else PCOPY(z, fore, 3);
    f[0] = x[0] * x2 + y[0] * y2 + z[0] * z2;
    f[1] = x[1] * x2 + y[1] * y2 + z[1] * s * s;
    f[2] = x[2] * x2 + y[2] * y2 + z[2] * z2;
}

/* Arm of a car-space point from the CG (world), and the point's velocity in car axes. */
static void aero_point(const Car *c, const preal cgw[3], const preal at[3], preal arm[3], preal u[3]) {
    preal p[3], v[3];
    int k;
    PTO_WORLD(c->pl_rot, at, p);
    for (k = 0; k < 3; k++) arm[k] = c->pl_pos[k] + p[k] - cgw[k];
    PCROSS3(c->pl_avel, arm, v);
    for (k = 0; k < 3; k++) v[k] += c->pl_vel[k];
    for (k = 0; k < 3; k++) u[k] = PDOT3(c->pl_rot + 3 * k, v);
}

/* A car-axes force at the point of arm arm. */
static void aero_push(const Car *c, const preal arm[3], const preal fl[3], preal force[3], preal torque[3]) {
    preal fw[3], t[3];
    int k;
    PTO_WORLD(c->pl_rot, fl, fw);
    PCROSS3(arm, fw, t);
    for (k = 0; k < 3; k++) {
        force[k] += fw[k];
        torque[k] += t[k];
    }
}

/* The elements (spec 1.6, 3-8) from the aero heights: hf, hr held to [0, BodyMaxHeight], h4 the raw mean of points
   0-3, hfw held to [0, FWMaxHeight]. The body and the diffuser take the CG's speed, the wings, the fenders and the
   intake their point's; the wake comes off the relative speed, and adds to the lift speed of the body and the
   diffuser while it takes from the others' (spec 1.6, 10.6). */
void aero_forces(Car *c, const preal cgw[3], preal hf, preal hr, preal h4, preal hfw, preal force[3], preal torque[3],
                 AeroOut *out) {
    const PlayerAero *a = &c->pa;
    preal vg[3], wl[3], tr[3] = {0, 0, 0}, ub[3], sb, wb[3], w[3], arm[3], u[3], fl[3], fore[3], tw[3];
    int e, k;
    if (out) memset(out, 0, sizeof(*out));
    for (k = 0; k < 3; k++) {
        vg[k] = PDOT3(c->pl_rot + 3 * k, c->pl_vel);
        wl[k] = PDOT3(c->pl_rot + 3 * k, c->pl_avel);
    }
    /* Body (spec 5): Fore.y prepared (radiator, ducts, damage), Fore.z the base drag and the ride-height terms; no
       yaw factor; BodyRot. */
    aero_wake(c, a->body.at[2], wb);
    for (k = 0; k < 3; k++) ub[k] = vg[k] - wb[k];
    sb = vg[2] + a->body.draft * PR_FMIN(wb[2], 0);
    fore[0] = a->body.pl_dir[5][0];
    fore[1] = c->aero[0].pl_lift + c->dmg.lift_add[0];
    fore[2] = c->aero[0].pl_drag + c->dmg.drag_add[0] + c->pl_drag_height_avg * PR(0.5) * (hf + hr) + c->pl_drag_height_diff * PR_FABS(hf - hr);
    table_force(a->body.pl_dir, fore, ub, sb, fl);
    aero_point(c, cgw, a->body.at, arm, u);
    aero_push(c, arm, fl, force, torque);
    for (k = 0; k < 3; k++) tr[k] -= a->body.rot[k] * wl[k] * PR_FABS(wl[k]);
    if (out) {
        PMEMCPY(out->f[0], fl, sizeof(fl));
        out->yaw[0] = PR(1.0);
        out->body_drag = fore[2];
    }
    /* Diffuser (spec 6): the body's relative speed and wake, its own draft multiplier; moving forward, its coefficient
       in the rear height (capped), the front height and the rake (held), less the stall near the ground; only
       downforce is applied, along the body's y at its centre. */
    sb = vg[2] + a->diff_draft * PR_FMIN(wb[2], 0);
    if (a->diff_on && sb < 0) {
        preal hp = PR_FMIN(hr, a->pl_diff_lim[1]), r = hr - hf - a->pl_diff_rake[0], cd, f;
        r = PR_FMAX(-a->pl_diff_lim[2], PR_FMIN(a->pl_diff_lim[2], r));
        cd = a->pl_diff_base[0] + c->dmg.diffuser_add + a->pl_diff_base[1] * hp + a->pl_diff_base[2] * hp * hp + a->pl_diff_front * hf +
             a->pl_diff_rake[1] * r + a->pl_diff_rake[2] * r * r;
        if (a->pl_diff_lim[0] != 0) {
            preal hmin = PR_FMIN(hf, hr), hs = hmin + a->diff_s0 * (h4 - hmin);
            if (hs < a->pl_diff_lim[0]) cd *= hs > 0 ? a->diff_a[0] + (a->diff_a[1] + a->diff_a[2] * hs) * hs : a->diff_a[0];
        }
        f = yaw_factor(&a->diff_yaw, ub[0], ub[2]);
        if (out) {
            out->diff_c = cd;
            out->yaw[1] = f;
        }
        if (f * cd < 0) {
            fl[0] = fl[2] = 0;
            fl[1] = f * cd * sb * sb;
            aero_point(c, cgw, a->diff_at, arm, u);
            aero_push(c, arm, fl, force, torque);
            if (out) PMEMCPY(out->f[1], fl, sizeof(fl));
        }
    }
    /* Fenders (spec 7): lift with the yaw factor while moving forward, drag on the whole relative speed. */
    for (e = 0; e < 2; e++) {
        preal s, f;
        if (!a->fender_on[e]) continue;
        aero_point(c, cgw, a->fender_at[e], arm, u);
        aero_wake(c, a->fender_at[e][2], w);
        s = u[2] - a->fender_draft[e] * PR_FMIN(w[2], 0);
        for (k = 0; k < 3; k++) u[k] -= w[k];
        f = u[2] < 0 ? yaw_factor(&a->fender_yaw[e], u[0], u[2]) : PR(1.0);
        fl[0] = 0;
        fl[1] = f * a->pl_fender_lift[e] * s * s;
        fl[2] = a->pl_fender_drag[e] * u[2] * u[2];
        aero_push(c, arm, fl, force, torque);
        if (out) {
            PMEMCPY(out->f[2 + e], fl, sizeof(fl));
            out->yaw[2 + e] = f;
        }
    }
    /* Wings (spec 3, 4): the whole table, Fore.y = f (C_L + damage [+ FWLiftHeight h_FW]), Fore.z = C_D + damage;
       nothing once torn off. */
    for (e = 0; e < 2; e++) {
        const AeroTable *t = &a->wing[e];
        preal s, f;
        if (!t->on || c->dmg.wing_off[e]) continue;
        aero_point(c, cgw, t->at, arm, u);
        aero_wake(c, t->at[2], w);
        s = u[2] - t->draft * PR_FMIN(w[2], 0);
        for (k = 0; k < 3; k++) u[k] -= w[k];
        f = yaw_factor(&t->yaw, u[0], u[2]);
        fore[0] = t->pl_dir[5][0];
        fore[1] = c->aero[1 + e].pl_lift + c->dmg.lift_add[1 + e] + (e == 0 ? a->pl_fw_lift_height * hfw : 0);
        if (out && e == 0) out->cl_fw = fore[1];
        fore[1] *= f;
        fore[2] = c->aero[1 + e].pl_drag + c->dmg.drag_add[1 + e];
        table_force(t->pl_dir, fore, u, s, fl);
        /* ~Part Loss Changes The Car (port choice): a half that hangs or is gone takes its share of the wing's force. */
        if (g_hub.loss_on && (c->dmg.part_semi[e] || c->dmg.part_cut[e])) {
            preal keep = (preal)wing_keep(&c->dmg, e);
            for (k = 0; k < 3; k++) fl[k] *= keep;
        }
        aero_push(c, arm, fl, force, torque);
        for (k = 0; k < 3; k++) tr[k] -= t->rot[k] * wl[k] * PR_FABS(wl[k]);
        if (out) {
            PMEMCPY(out->f[4 + e], fl, sizeof(fl));
            out->yaw[4 + e] = f;
        }
    }
    /* Rot torques, summed in car axes. */
    PTO_WORLD(c->pl_rot, tr, tw);
    for (k = 0; k < 3; k++) torque[k] += tw[k];
    /* Intake speed (spec 8), read by the engine's RamEffects: forward speed at RamCenter, less RamDraftMult |W_z|
       when the wake blows forward. */
    aero_point(c, cgw, a->ram_at, arm, u);
    aero_wake(c, a->ram_at[2], w);
    c->ram_speed = -u[2] + a->pl_ram_draft * PR_FMIN(w[2], 0);
    if (out) out->ram = c->ram_speed;
}

/* One evaluation of the player's aero from the measured heights (spec 2.4): h_F and h_R the means of points 0-1 and
   2-3 held to [0, BodyMaxHeight], h4 the raw mean of the four, h_FW held to [0, FWMaxHeight]. */
void player_aero(Car *c, const preal cgw[3], preal force[3], preal torque[3], AeroOut *out) {
    PlayerAero *a = &c->pa;
    preal hf = PR(0.5) * (a->h[0] + a->h[1]), hr = PR(0.5) * (a->h[2] + a->h[3]), h4 = PR(0.5) * (hf + hr);
    hf = PR_FMIN(PR_FMAX(hf, 0), c->body_max_height);
    hr = PR_FMIN(PR_FMAX(hr, 0), c->body_max_height);
    a->h_fw = PR_FMIN(PR_FMAX(a->h_fw, 0), a->fw_max_height);
    aero_forces(c, cgw, hf, hr, h4, a->h_fw, force, torque, out);
}
