/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's force feedback: what each step gives the steering (physics.h, PhysFfbStep), read by ffb.c and the pad's
   steering column. The simulation reads none of it. */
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

/* ---------- the port's force feedback: what each step gives the steering (physics.h, PhysFfbStep) ----------
   Only with phys_ffb_detail(1) (ffb.c). Every value is read from the step's own state and written here alone: the
   simulation reads none of them, so a run with it and one without step the same to the bit (the harness, the smoke). */
int g_ffb_detail;
/* The pad's steering column (phys_pad_detail, padsteer.h): the same detail, its last step kept (phys_pad_step). */
int g_pad_detail;
static PhysPadStep g_pad_last;
PhysFfbWheel g_ffbw[2]; /* each front wheel's at the last evaluation */
/* The pad's column (pad_push): each front tyre's slips along and across its plane and its peak slip (tyre_eval's sx,
   sy and sp: the slip is the patch's speed over the hub's), and its force across its plane told with the steering's
   sign (N, + to the right), at the last evaluation; written only while the column asks for them. */
float g_pad_sx[2], g_pad_sy[2], g_pad_sp[2], g_pad_pull[2];
static PhysFfbStep g_ffb_ring[PHYS_FFB_RING];
static unsigned g_ffb_head, g_ffb_tail; /* the steps' ring: written by the steps, read after them (phys_ffb_steps) */

void phys_ffb_detail(int on) {
    g_ffb_detail = on != 0;
    g_ffb_head = g_ffb_tail = 0;
    if (!g_pad_detail) memset(g_ffbw, 0, sizeof(g_ffbw));
}

void phys_pad_detail(int on) {
    on = on != 0;
    if (on != g_pad_detail) memset(&g_pad_last, 0, sizeof(g_pad_last));
    if (on && !g_pad_detail && !g_ffb_detail) memset(g_ffbw, 0, sizeof(g_ffbw));
    g_pad_detail = on;
}

int phys_pad_step(PhysPadStep *out) {
    *out = g_pad_last;
    return g_pad_last.n > 0;
}

/* (a x b) . u */
double ffb_triple(const double a[3], const double b[3], const double u[3]) {
    return (a[1] * b[2] - a[2] * b[1]) * u[0] + (a[2] * b[0] - a[0] * b[2]) * u[1] + (a[0] * b[1] - a[1] * b[0]) * u[2];
}

/* A body's point (its local coordinates) in the world. */
void ffb_point(const MbBody *b, const mbreal local[3], double out[3]) {
    mbreal w[3];
    int k;
    mb_to_world(b->r, local, w);
    for (k = 0; k < 3; k++) out[k] = (double)w[k] + (double)b->x[k];
}

/* Front carrier i's steering axis now: its upper ball joint U (the carrier's end of fl/fr_fore_upper) and the unit axis
   from the lower one (fore_lower) up to it, as spec_multicorps 9.1 takes it for the rack's gains. 0 without the bars. */
int ffb_axis(const MbCar *m, int i, double U[3], double u[3]) {
    const MbSys *s = &m->s;
    double lo[3], len;
    int k, j;
    if (m->kp[i][0] < 0 || m->kp[i][1] < 0) return 0;
    for (j = 0; j < 2; j++) {
        const MbCon *cc = &s->c[m->kp[i][j]];
        ffb_point(&s->b[m->carrier[i]], cc->p == m->carrier[i] ? cc->lp : cc->ln, j ? lo : U);
    }
    for (k = 0; k < 3; k++) u[k] = U[k] - lo[k];
    len = sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (!(len > 0)) return 0;
    for (k = 0; k < 3; k++) u[k] /= len;
    return 1;
}

/* The moments of a front tyre's forces about its steering axis at this evaluation (mb_tyre: P the contact, L the
   tyre's rearward axis, n the ground's normal, C the wheel's centre, f = -L and rt the slip force's axes, fx and fy
   its parts with the static anchor's, at P + L t; fz along n at C) and its contact patch. */
static float ffb_tyre_stiffness(const Car *c, int i, const double U[3], const double u[3], const preal P[3], const preal L[3], const preal n[3],
                                const preal C[3], const preal f[3], const preal rt[3], const preal pv[3], const preal vC[3], const preal ax[3],
                                const preal om[3], preal rs, preal den, preal fz, preal v, preal gamma, preal mus, const preal *an, preal ms);
static float ffb_tyre_rate_stiffness(const Car *c, int i, const double U[3], const double u[3], const preal P[3], const preal L[3], const preal n[3],
                                     const preal C[3], const preal f[3], const preal rt[3], const preal pv[3], const preal vC[3], preal rs, preal den,
                                     preal fz, preal v, preal gamma, preal mus, const preal *an, preal ms);

void ffb_tyre_detail(const Car *c, int i, const preal P[3], const preal L[3], const preal n[3], const preal C[3], const preal f[3],
                     const preal rt[3], preal fx, preal fy, preal fz, preal t, preal d, preal r, preal fmax, preal g, preal v,
                     const preal pv[3], const preal vC[3], const preal ax[3], const preal om[3], preal rs, preal den, preal gamma,
                     preal mus, const preal *an, preal ms) {
    PhysFfbWheel *o = &g_ffbw[i];
    double U[3], u[3], pu[3], cu[3], dl[3], dn[3], df[3], dr[3];
    int k;
    if (!ffb_axis(&g_mb, i, U, u)) return;
    for (k = 0; k < 3; k++) {
        pu[k] = (double)P[k] - U[k];
        cu[k] = (double)C[k] - U[k];
        dl[k] = (double)L[k];
        dn[k] = (double)n[k];
        df[k] = (double)f[k];
        dr[k] = (double)rt[k];
    }
    /* ((A - U) x F) . u for each part: the lateral force's arm L t behind P, the lateral force at P, the longitudinal
       force at P (L t is along it: no arm), the normal force at P and at C. */
    o->m_trail = (float)((double)fy * (double)t * ffb_triple(dl, dr, u));
    o->m_caster = (float)((double)fy * ffb_triple(pu, dr, u));
    o->m_scrub = (float)((double)fx * ffb_triple(pu, df, u));
    o->m_load = (float)((double)fz * ffb_triple(pu, dn, u));
    o->m_load_centre = (float)((double)fz * ffb_triple(cu, dn, u));
    o->fz = (float)fz;
    o->fmax = (float)fmax;
    o->depth = (float)d;
    o->radius = (float)r;
    o->width = (float)c->tyre[i].pl_width;
    o->speed = (float)v;
    {
        /* the patch turns with the carrier (the steering, the car's yaw), not with the wheel's own spin */
        const mbreal *cw = g_mb.s.b[g_mb.carrier[i]].w;
        o->twist_rate = (float)((double)cw[0] * dn[0] + (double)cw[1] * dn[1] + (double)cw[2] * dn[2]);
    }
    o->n_axis = (float)(dn[0] * u[0] + dn[1] * u[1] + dn[2] * u[2]);
    {
        const mbreal *bw = g_mb.s.b[g_mb.body].w;
        o->body_rate = (float)((double)bw[0] * dn[0] + (double)bw[1] * dn[1] + (double)bw[2] * dn[2]);
    }
    o->stiffness = ffb_tyre_stiffness(c, i, U, u, P, L, n, C, f, rt, pv, vC, ax, om, rs, den, fz, v, gamma, mus, an, ms);
    o->rate_stiffness = ffb_tyre_rate_stiffness(c, i, U, u, P, L, n, C, f, rt, pv, vC, rs, den, fz, v, gamma, mus, an, ms);
    o->g = (float)g;
    o->contact = 1;
}

/* v turned about the unit axis u by the angle whose cosine and sine are c and sn (Rodrigues). */
static void ffb_turn(const double v[3], const double u[3], double c, double sn, double out[3]) {
    double d = v[0] * u[0] + v[1] * u[1] + v[2] * u[2], x[3];
    x[0] = u[1] * v[2] - u[2] * v[1];
    x[1] = u[2] * v[0] - u[0] * v[2];
    x[2] = u[0] * v[1] - u[1] * v[0];
    out[0] = v[0] * c + x[0] * sn + u[0] * d * (1.0 - c);
    out[1] = v[1] * c + x[1] * sn + u[1] * d * (1.0 - c);
    out[2] = v[2] * c + x[2] * sn + u[2] * d * (1.0 - c);
}

/* The static anchor's force at an evaluation of the derivatives (mb_tyre, spec_pneu_joueur 3.12), the anchor where it
   held (an: x and z, 0 when none held at this evaluation) and not moved: the wheel's centre C2 (x, z), the axes f2, r2,
   the contact's velocity vcf, vcr on them, the speed v, MinSpeed ms, the tyre's own forces in *fx, *fy, the anchor's
   added and the sum held under its cap. */
static void ffb_anchor(const preal *an, const double C2[3], const double f2[3], const double r2[3], double vcf, double vcr, double v, double ms,
                       double fmax, double fz, double *fx, double *fy) {
    double d0, d2, dist, vc, fa, cap, ka, ca, dr, df, fm;
    if (!an) return;
    d0 = (double)an[0] - C2[0];
    d2 = (double)an[1] - C2[2];
    dist = sqrt(d0 * d0 + d2 * d2);
    vc = sqrt(vcf * vcf + vcr * vcr);
    if (dist >= 0.03 || vc >= 5.0 || v >= ms) return;
    fa = (1.0 - 0.2 * vc) * (1.0 - v / ms);
    cap = (1.0 + 0.1 * fa) * fmax;
    ka = 75.0 * fa * fmax;
    if (dist > 0.015) ka *= 2.0 - dist / 0.015;
    ca = 2.0 * sqrt(ka * fz);
    dr = d0 * r2[0] + d2 * r2[2];
    df = d0 * f2[0] + d2 * f2[2];
    *fy += ka * dr - 0.4 * ca * vcr;
    *fx += ka * df - 0.1 * ca * vcf;
    fm = sqrt(*fx * *fx + *fy * *fy);
    if (fm > cap) {
        *fx *= cap / fm;
        *fy *= cap / fm;
    }
}

/* The steering stiffness of front tyre i (physics.h, PhysFfbWheel.stiffness): the tyre evaluated again with the wheel
   turned by +-0.01 rad about its axis (U, u), the contact's velocity pv and the hub's vC as they are, the static anchor
   where it held (ffb_anchor: the wheel's centre turned away from it); tyre_eval reads the wheel and writes nothing. */
static float ffb_tyre_stiffness(const Car *c, int i, const double U[3], const double u[3], const preal P[3], const preal L[3], const preal n[3],
                                const preal C[3], const preal f[3], const preal rt[3], const preal pv[3], const preal vC[3], const preal ax[3],
                                const preal om[3], preal rs, preal den, preal fz, preal v, preal gamma, preal mus, const preal *an, preal ms) {
    /* 0.01 rad: its cosine and sine */
    const double e = 0.01, ce = 0.99995000041666526, se = 0.0099998333341666645;
    double m[2];
    int s, k;
    for (s = 0; s < 2; s++) {
        double a = s ? -se : se, pu[3], dl[3], df[3], dr[3], dn[3], P2[3], L2[3], f2[3], r2[3], at[3], F[3], vcf = 0, vcr = 0, uf = 0, t;
        double da[3], a2[3], spin, rel[3], dp[3], pv2[3], cu[3], C2[3], ox, oy;
        TyreOut o;
        for (k = 0; k < 3; k++) {
            pu[k] = (double)P[k] - U[k];
            dl[k] = (double)L[k];
            df[k] = (double)f[k];
            dr[k] = (double)rt[k];
            dn[k] = (double)n[k];
        }
        ffb_turn(pu, u, ce, a, P2);
        ffb_turn(dl, u, ce, a, L2);
        ffb_turn(df, u, ce, a, f2);
        ffb_turn(dr, u, ce, a, r2);
        /* the wheel's spin turns with it: the slip point's velocity gains spin ((a' - a) x (-n rs)) */
        for (k = 0; k < 3; k++) da[k] = (double)ax[k];
        ffb_turn(da, u, ce, a, a2);
        spin = (double)om[0] * da[0] + (double)om[1] * da[1] + (double)om[2] * da[2];
        for (k = 0; k < 3; k++) {
            da[k] = a2[k] - da[k];
            rel[k] = -(double)n[k] * (double)rs;
        }
        dp[0] = da[1] * rel[2] - da[2] * rel[1];
        dp[1] = da[2] * rel[0] - da[0] * rel[2];
        dp[2] = da[0] * rel[1] - da[1] * rel[0];
        for (k = 0; k < 3; k++) pv2[k] = (double)pv[k] + spin * dp[k];
        for (k = 0; k < 3; k++) {
            vcf += pv2[k] * f2[k];
            vcr += pv2[k] * r2[k];
            uf += (double)vC[k] * f2[k];
        }
        tyre_eval(c, i, (preal)(vcf / (double)den), (preal)(vcr / (double)den), fz, v, (preal)uf, gamma, mus, c->w[i].phi, &o);
        t = sqrt((double)o.g) * (double)c->tyre[i].pl_trail * (double)fz;
        for (k = 0; k < 3; k++) cu[k] = (double)C[k] - U[k];
        ffb_turn(cu, u, ce, a, C2);
        for (k = 0; k < 3; k++) C2[k] += U[k];
        ox = (double)o.fx;
        oy = (double)o.fy;
        ffb_anchor(an, C2, f2, r2, vcf, vcr, (double)v, (double)ms, (double)o.fmax, (double)fz, &ox, &oy);
        for (k = 0; k < 3; k++) {
            at[k] = P2[k] + L2[k] * t;
            F[k] = f2[k] * ox + r2[k] * oy;
        }
        m[s] = ffb_triple(at, F, u) + (double)fz * ffb_triple(P2, dn, u);
    }
    return (float)((m[0] - m[1]) / (2.0 * e));
}

/* The same for the wheel's turning rate (PhysFfbWheel.rate_stiffness): the tyre evaluated again with the carrier turning
   +-0.1 rad/s faster about the axis, which moves the slip point (C - n rs) and the hub across the ground: d M / d
   (d delta / dt), N m per rad/s; the geometry as it is, the static anchor where it held (its damping). */
static float ffb_tyre_rate_stiffness(const Car *c, int i, const double U[3], const double u[3], const preal P[3], const preal L[3], const preal n[3],
                                     const preal C[3], const preal f[3], const preal rt[3], const preal pv[3], const preal vC[3], preal rs, preal den,
                                     preal fz, preal v, preal gamma, preal mus, const preal *an, preal ms) {
    const double e = 0.1;
    double Cd[3] = {(double)C[0], (double)C[1], (double)C[2]};
    double m[2], ps[3], cu[3], wp[3], wc[3], pu[3], dl[3], df[3], dr[3], dn[3];
    int s, k;
    for (k = 0; k < 3; k++) {
        ps[k] = (double)C[k] - (double)n[k] * (double)rs - U[k];
        cu[k] = (double)C[k] - U[k];
        pu[k] = (double)P[k] - U[k];
        dl[k] = (double)L[k];
        df[k] = (double)f[k];
        dr[k] = (double)rt[k];
        dn[k] = (double)n[k];
    }
    /* u x (slip point - U), u x (C - U): the velocities a turn of 1 rad/s about the axis adds */
    wp[0] = u[1] * ps[2] - u[2] * ps[1];
    wp[1] = u[2] * ps[0] - u[0] * ps[2];
    wp[2] = u[0] * ps[1] - u[1] * ps[0];
    wc[0] = u[1] * cu[2] - u[2] * cu[1];
    wc[1] = u[2] * cu[0] - u[0] * cu[2];
    wc[2] = u[0] * cu[1] - u[1] * cu[0];
    for (s = 0; s < 2; s++) {
        double a = s ? -e : e, vcf = 0, vcr = 0, uf = 0, t, at[3], F[3], ox, oy;
        TyreOut o;
        for (k = 0; k < 3; k++) {
            double p2 = (double)pv[k] + a * wp[k];
            vcf += p2 * df[k];
            vcr += p2 * dr[k];
            uf += ((double)vC[k] + a * wc[k]) * df[k];
        }
        tyre_eval(c, i, (preal)(vcf / (double)den), (preal)(vcr / (double)den), fz, v, (preal)uf, gamma, mus, c->w[i].phi, &o);
        t = sqrt((double)o.g) * (double)c->tyre[i].pl_trail * (double)fz;
        ox = (double)o.fx;
        oy = (double)o.fy;
        ffb_anchor(an, Cd, df, dr, vcf, vcr, (double)v, (double)ms, (double)o.fmax, (double)fz, &ox, &oy);
        for (k = 0; k < 3; k++) {
            at[k] = pu[k] + dl[k] * t;
            F[k] = df[k] * ox + dr[k] * oy;
        }
        m[s] = ffb_triple(at, F, u) + (double)fz * ffb_triple(pu, dn, u);
    }
    return (float)((m[0] - m[1]) / (2.0 * e));
}

/* After the solve of the step's last stage (the poses its evaluation used): each front steering bar's moment about the
   axis (its multiplier along the bar, + on its posbody, spec_multicorps 4.3) and the wheel's angle per unit of the rack's
   travel: the body's end moves G df along the body's x (spec 9.2), the carrier's turns about the axis by d delta, the
   bar's length kept: d delta = G (n . x) df / (n . (u x (S - U))). */
void ffb_bar_detail(void) {
    const MbCar *m = &g_mb;
    const MbSys *s = &m->s;
    int i, k;
    for (i = 0; i < 2; i++) {
        const MbCon *st;
        double U[3], u[3], pe[3], ne[3], nb[3], len, su[3], fc[3], ux[3], den, ex[3];
        PhysFfbWheel *o = &g_ffbw[i];
        if (m->steer[i] < 0 || !ffb_axis(m, i, U, u)) continue;
        st = &s->c[m->steer[i]];
        ffb_point(&s->b[st->p], st->lp, pe);
        ffb_point(&s->b[st->n], st->ln, ne);
        for (k = 0; k < 3; k++) nb[k] = pe[k] - ne[k];
        len = sqrt(nb[0] * nb[0] + nb[1] * nb[1] + nb[2] * nb[2]);
        if (!(len > 0)) continue;
        for (k = 0; k < 3; k++) {
            int on_p = st->p == m->carrier[i];
            nb[k] /= len;
            su[k] = (on_p ? pe[k] : ne[k]) - U[k];
            fc[k] = (on_p ? 1.0 : -1.0) * (double)st->lam[0] * nb[k];
            ex[k] = (double)s->b[m->body].r[k];
        }
        o->m_bar = (float)ffb_triple(su, fc, u);
        ux[0] = u[1] * su[2] - u[2] * su[1];
        ux[1] = u[2] * su[0] - u[0] * su[2];
        ux[2] = u[0] * su[1] - u[1] * su[0];
        den = nb[0] * ux[0] + nb[1] * ux[1] + nb[2] * ux[2];
        o->ratio = den != 0 ? (float)((double)m->rack_g[i] * (nb[0] * ex[0] + nb[1] * ex[1] + nb[2] * ex[2]) / den) : 0.0f;
    }
}

/* Before the solve of the step's last stage: the moment about each front steering axis of every effort the evaluation
   put on the wheel and its carrier (their forces about their CGs and their torques, the links' reactions not yet in). */
void ffb_applied_detail(void) {
    const MbCar *m = &g_mb;
    const MbSys *s = &m->s;
    int i, j, k;
    for (i = 0; i < 2; i++) {
        double U[3], u[3], sum = 0;
        if (!ffb_axis(m, i, U, u)) continue;
        for (j = 0; j < 2; j++) {
            const MbBody *b = &s->b[j ? m->carrier[i] : m->wheel[i]];
            double r[3], f[3], t[3];
            if (!b->on) continue;
            for (k = 0; k < 3; k++) {
                r[k] = (double)b->x[k] - U[k];
                f[k] = (double)b->f[k];
                t[k] = (double)b->t[k];
            }
            sum += ffb_triple(r, f, u) + t[0] * u[0] + t[1] * u[1] + t[2] * u[2];
        }
        g_ffbw[i].m_applied = (float)sum;
    }
}

/* A step's entry (at the end of mb_step). */
static void ffb_fill(const Car *c, PhysFfbStep *e) {
    int i;
    e->t = c->clock;
    e->rack_per_u = c->steer_max > PR(1e-4) ? (float)(c->steer_phi * c->steer_l / c->steer_max) : 0.0f;
    e->speed = (float)PR_SQRT(PDOT3(c->pl_vel, c->pl_vel));
    e->steer_u = (float)c->steer_u;
    e->rack_force = g_mb.rack_force;
    {
        /* the power steering's pump driven by the engine (PhysFfbStep.assist_lost): display only, read by the force
           feedback */
        preal idle0 = pl_idle0(c);
        float share = idle0 > 0 ? (float)(c->pl_eng_omega / idle0) : 1.0f;
        e->assist_lost = share >= 1.0f ? 0.0f : share <= 0.0f ? 1.0f : 1.0f - share;
    }
    for (i = 0; i < 2; i++) {
        e->w[i] = g_ffbw[i];
        e->w[i].contact = c->w[i].contact;
        e->w[i].surface = ffb_surface(c, i);
        e->w[i].spin = (float)c->w[i].pl_omega;
    }
}

/* The step's entry in the ring. */
void ffb_push(const Car *c) {
    ffb_fill(c, &g_ffb_ring[g_ffb_head % PHYS_FFB_RING]);
    g_ffb_head++;
    if (g_ffb_head - g_ffb_tail > PHYS_FFB_RING) g_ffb_tail = g_ffb_head - PHYS_FFB_RING;
}

/* The pad's column's step (phys_pad_step): the body's yaw rate about its up axis, + to the right (the car's axes: +x
   left, +y up, +z rear, right-handed: a positive rate about +y turns the nose, -z, towards -x, the right), the front
   tyres' share in use, the step's lock; for each front tyre the steering command left before it reaches its peak slip
   along its pull: its whole slip sqrt(sx^2 + sy^2) reaches the peak slip sp when its slip across does sqrt(sp^2 - sx^2)
   (none left when its slip along is already past the peak), and the slip across follows the wheel's angle 1 for 1 (the
   patch's speed across over the hub's), the wheel's angle the command times the bars' ratio d delta / d f and the rack's
   travel per command (ffb_fill's rack_per_u); and its force across it with the steering's sign. Reads only: the
   simulation reads none of it. */
void pad_push(const Car *c) {
    PhysPadStep *e = &g_pad_last;
    int i;
    ffb_fill(c, &e->st);
    e->yaw = (float)PDOT3(c->pl_avel, c->pl_rot + 3);
    for (i = 0; i < 2; i++) {
        const Wheel *w = &c->w[i];
        float sp = g_pad_sp[i], sx = g_pad_sx[i], sy = g_pad_sy[i], across = sp * sp - sx * sx;
        float dd = fabsf(e->st.w[i].ratio * e->st.rack_per_u);
        across = across > 0 ? sqrtf(across) : 0.0f;
        e->use[i] = w->tyre_use;
        e->room[i] = w->contact && dd > 1e-4f && sp > 0 ? (across - fabsf(sy)) / dd : 2.0f;
        e->pull[i] = w->contact ? g_pad_pull[i] : 0.0f;
    }
    e->lock = (float)c->steer_l;
    e->n++;
}

int phys_ffb_steps(PhysFfbStep *out, int cap) {
    int n = 0;
    while (g_ffb_tail != g_ffb_head && n < cap) out[n++] = g_ffb_ring[g_ffb_tail++ % PHYS_FFB_RING];
    return n;
}

#if defined(PHYS_HARNESS) && defined(MB_PROF)
double g_mbprof[6];
#endif
