/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's braking walk (spec_ai_freinage): its inputs (WalkIn), the walk along the line, its A/B and telemetry,
   the speed planned and the dampers' sign. */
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

static int walk_follow_next(const WalkIn *w, const TrackPoint *p, int cur) {
    /* follow_next with the pit lane's index of the inputs (lane_entry, taken on the steps' thread). */
    if (w->state == ST_TRACK && w->want_pit && lane_door_of(cur, p, w->lane_in)) return p->pit_to;
    if (slot_into(w->slot_on, w->slot_stub, w->slot_wp, p)) return p->pit_to;
    return p->next >= 0 && p->next != cur ? p->next : -1;
}

/* lrn_spd_at with the inputs: the learned offset of a point, from the car's learned file, or the session's own table
   while the AI learns (no walk is run ahead then). */
static float walk_lrn_spd_at(const WalkIn *w, int i, const TrackPoint *p) {
    if (w->line != 8 || p->branch != 0 || i < 0) return 0;
    if (w->learning) return i < g_lrn_n ? g_lrn_spd[i] : 0;
    return i < w->lt_n && w->lt_spd ? w->lt_spd[i] : 0;
}

/* A live mark ahead: the marker's speed, widened by (1 + metres outside its band), brings the limit down to
   v - (v - vm - 1)^2 / v once the car is more than 1.1 m/s faster. */
static float walk_mark_cut(const WalkIn *w, int k, float lim, float v) {
    float lo, hi, out, vm, c;
    if (k < 0 || k >= g_mk_n || !(g_mk_until[k] > g_ai_clock) || g_mk_who[k] == w->self) return lim;
    lo = g_mk_lo[k] + 0.5f;
    hi = g_mk_hi[k] - 0.5f;
    out = 0;
    /* A full-width mark (band inverted, under the caution) gives no relief off its band. */
    if (g_mk_lo[k] > g_mk_hi[k]) {
    } else if (w->lat < lo) out = lo - w->lat;
    else if (w->lat > hi) out = w->lat - hi;
    vm = g_mk_v[k] * (1.0f + out);
    if (!(v > vm + 1.1f)) return lim;
    c = v - (v - vm - 1.0f) * (v - vm - 1.0f) / v;
    if (c < 0) c = 0;
    return c < lim ? c : lim;
}

/* The car's offsets from its line for the braking walk (spec_speed 7), from the line point of each latitude's waypoint:
   d1 = the car's latitude at its waypoint (this tick) - the line's at the aimed waypoint (this tick), d2 = the aimed
   latitude (the last tick's) - the line's; below = max(0, -d1, -d2), above = max(0, d1, d2). With one driving line, 3.5
   m more above while a car runs alongside below, and below while one runs above; x 2.5 for a front-wheel drive; then x
   slowwhenpushed, x (1 - AI Realism) while passing on the side the last walk's bend turns to (past 0.25). None at 15
   m/s or less, nor for the safety car. */
static void lateral_offsets(const Bot *b, int is_sc, const PerfT *pt, float *lo, float *hi) {
    TrackAi setup;
    float d1, d2, s;
    *lo = *hi = 0;
    if (is_sc || !(b->speed > 15.0f)) return;
    d1 = b->lam_car_e - b->lam_line_e;
    d2 = b->lat_e - b->lam_line_e;
    *lo = sim_fmaxf(0, sim_fmaxf(-d1, -d2));
    *hi = sim_fmaxf(0, sim_fmaxf(d1, d2));
    if (g_lines == 1) {
        if (g_ai_clock < b->side_lo) *hi += 3.5f;
        if (g_ai_clock < b->side_hi) *lo += 3.5f;
    }
    if (pt->drive == 2) {
        *lo *= 2.5f;
        *hi *= 2.5f;
    }
    track_ai(&setup);
    s = setup.slow;
    if ((b->sigma < 0 && b->bend_all < -0.25) || (b->sigma > 0 && b->bend_all > 0.25)) s *= 1.0f - settings_value("AI Realism", 0.5f);
    *lo *= s;
    *hi *= s;
}

/* A curvature with its radius taken in by the larger offset, at most 30 %: whichever way the corner turns, the car off
   its line sees it tighter. */
static float offset_curv(float kap, float lo, float hi) {
    float m = lo > hi ? lo : hi, r, r2;
    if (kap == 0) return kap;
    r = 1.0f / kap;
    if (r > 0) r2 = 0.3f * r < m ? r - 0.3f * r : r - m;
    else r2 = -0.3f * r < m ? r + -0.3f * r : r + m;
    return r2 != 0 ? 1.0f / r2 : kap;
}

/* The car's inputs of its walk, as they stand. */
/* The approach of the stall runs (the approach flag 0x57A0 and a stall waypoint 0x56EC): a car in the lane going to its
   stall (approach_stall). */
int approach_on(const Bot *b) {
    return b->state == ST_PIT && !b->outbound && b->stop_wp >= 0 && !b->to_box && b->stall_g >= 0;
}

/* The drafting term (spec_peloton2 8.4): the drag the car's wake takes away, (V^2 - (V - W.a)^2) x the tables' drag k_t
   (0x37F4) / m, a the car's z axis in the world (the object's matrix, its third column), V its velocity along it
   (0x28C4, the velocity in the car's axes), W its wake (0x3308: the mean of its two samples, world air speed); V and
   W.a along the same axis, so a car in a wake moving its way gets a positive term, a car alone 0. The game takes it off
   the braking walk's deceleration at every step (so off b too), off the pedals' coasting band and, with several driving
   lines, a quarter of it off the pack's V_c. Read by the walk (WalkIn.draft) and the controller. */
float drafting(const Bot *b, const PerfT *pt) {
    float v, wa, r;
    if (!b || !pt || !(pt->m > 1.0f)) return 0;
    v = b->vel[0] * b->rot[6] + b->vel[1] * b->rot[7] + b->vel[2] * b->rot[8];
    wa = b->wake[2] * b->rot[8] + b->wake[1] * b->rot[7] + b->wake[0] * b->rot[6];
    r = v - wa;
    return (v * v - r * r) * pt->kt / pt->m;
}

void walk_in(const Bot *b, int self, const void *car, WalkIn *w) {
    TrackPoint w0;
    AiVeh *av = veh_of(b);
    memset(w, 0, sizeof(*w));
    w->av = av;
    w->pt = (b && b->perf.ok) ? &b->perf : &av->perf;
    w->pt_ver = w->pt->ver;
    w->cl = car ? phys_state_lift(car) : phys_ai_lift_now();
    w->mk_gen = g_mk_gen;
    w->lane_in = lane_entry();
    w->self = self;
    w->is_sc = self == SC_I;
    w->learning = g_learning;
    w->lt_n = b->lt_n;
    w->lt_spd = b->lt_spd;
    w->speed = b->speed;
    w->pace_now = b->pace_now;
    {
        /* The tyre use the walk takes off every limit (squared): the mean demand u of the two front tyres at the car's
           last pass, uncapped, as the game's tick writes it just before the walk (+0x3E7C; spec_speed 3.3 b). Saturated
           fronts (u 2 to 5 under braking into a corner) lower every limit by 4 to 25 m/s until they grip again. */
        float u[4];
        phys_state_tyre_use(car, u);
        w->u_front = 0.5f * (u[0] + u[1]);
    }
    w->margin_until = b->margin_until;
    w->lat = b->lat;
    w->ob_lo = b->ob_lo;
    w->ob_hi = b->ob_hi;
    w->ob_until = b->ob_until;
    w->ob_at = b->ob_at;
    memcpy(w->pos, b->ref, sizeof(w->pos));
    memcpy(w->pass_q, b->pass_q, sizeof(w->pass_q));
    w->stall_d = b->stall_d;
    w->draft = drafting(b, w->pt);
    w->approach = approach_on(b);
    w->wp = b->wp;
    w->state = b->state;
    w->line = b->line;
    /* The line whose curvatures, crest and banking the walk reads: while a line change fades in (the weight 0x5AA4
       above 0), the line of the two that is not the dry line's mode 8: the new one when the car leaves 8, the old one
       (0x58FC) when it comes back to 8; the mode 12 is walked as 7 (the line being 12, whatever the change). The
       learned offsets read the line itself. */
    w->gline = b->line;
    if (b->fade_w > 0) {
        if (b->fade_old != 8 && b->line == 8) w->gline = b->fade_old;
    }
    if (b->line == 12) w->gline = 7;
    w->sigma = b->sigma;
    w->outbound = b->outbound;
    w->stop_wp = b->stop_wp;
    /* The stall's link; with ~AI Turns Into Its Stall a stall without one slows the walk at the lane point nearest it
       (stop_wp), as a stub's link (a port choice). */
    w->stall_lk = b->stall_turn ? b->stop_wp : b->stall_lk;
    w->slot_on = b->slot_armed;
    w->slot_stub = b->slot_stub;
    w->slot_wp = b->slot_wp;
    w->slot_in = b->slot_in;
    memcpy(w->slot_pos, b->slot_pos, sizeof(w->slot_pos));
    w->want_pit = b->want_pit;
    lateral_offsets(b, w->is_sc, w->pt, &w->off_lo, &w->off_hi);
    w->room_lo = -b->band_lo_e;
    w->room_hi = b->band_hi_e;
    w->lines1 = g_lines == 1;
    if (w->wp >= 0 && w->wp < g_geo_n && wp_line(w->wp, &w0) && w0.width_l > 0.5f && w0.width_r > 0.5f) {
        if (b->lam_car < -w0.width_l) w->out = -w0.width_l - b->lam_car;
        else if (b->lam_car > w0.width_r) w->out = b->lam_car - w0.width_r;
    }
}

/* The braking walk's running state, point after point (plan_walk). */
typedef struct WalkRun {
    const WalkIn *w;         /* the walk's inputs */
    WalkEnv *E;
    CvEntry *cv;             /* the car's corner speed cache */
    WalkOut *o;
    int aim_wp;              /* the aimed waypoint: the bend summed up to it */
    float *walk_v;           /* where the speeds go: the car's table on the steps' thread */
    int *list_nx;            /* or, on a worker, the list of points and speeds in their order */
    float *list_rv;
    double *list_bend;
    int cur;                 /* the point the walk stands on, and its line point */
    TrackPoint p;
    int side_n;              /* the next line's side */
    int stall_mode;          /* heading for its stall */
    int mk_cur;              /* the other cars' mark on the current point, or -1 */
    int stopped;             /* the walk ended under its threshold */
    float v;                 /* the car's speed */
    float R;                 /* the speed the car would have at the current point */
    float H;                 /* the smallest margin so far */
    float bdec, f1;          /* the first segment's deceleration and factor */
    float pace, vth, kd;     /* the pace, the walk's threshold, the braking's stiffness */
    float Lk, Lraw;          /* the current point's limit, and the same without the lane, the slot and the marks */
    double bend;             /* the bend summed from the first point */
} WalkRun;

/* A slot without its branch (~AI Parks On Its Grid Slot): the step into it from the point it is taken to hang from,
   as into a slot's one-point branch (a step off the line: the straight distance, less at the first step what the car
   has covered past that point, and the factor 0.25), its limit 0 (the braking point met), and the walk ends there
   (the branch's point is its own next). From the point only once the car is in the branch (advance): a car that got
   its slot past that point (at the line's crossing, or handed to the AI on its slot) does not see it before its next
   pass, as a car past a branch's point. */
static void walk_into_slot(WalkRun *run, int k) {
    const WalkIn *w = run->w;
    WalkOut *o = run->o;
    WalkEnv *E = run->E;
    float f, d, ds, tau, df;
    float sx = w->slot_pos[0] - run->p.x, sy = w->slot_pos[1] - run->p.y, sz = w->slot_pos[2] - run->p.z;
    f = 0.25f;
    ds = sqrtf(sx * sx + sy * sy + sz * sz);
    d = e_decel_at(E, run->R, g_kap[0][run->cur], run->cur) - w->draft;
    if (k == 0) {
        float gx = w->pos[0] - w->pass_q[0], gy = w->pos[1] - w->pass_q[1], gz = w->pos[2] - w->pass_q[2];
        run->bdec = d;
        run->f1 = f;
        if (run->cur != w->wp) ds -= sqrtf(gx * gx + gy * gy + gz * gz);
        if (ds < 0.01f) ds = 0.01f;
    }
    o->bp = 1;
    df = d * f;
    if (df > 1.0e-4f) tau = (sqrtf(run->R * run->R + 4.0f * df * ds) - run->R) / (2.0f * df);
    else tau = run->R > 0.1f ? ds / run->R : 0;
    run->R -= tau * df;
    if (run->R < 2.0f) run->R = 0;
    if (run->R <= run->vth) {
        run->stopped = 1;
        return;
    }
    if (-run->R < run->H) run->H = -run->R;
}

/* The limit at the walk's next point: its corner speed (the line's curvature with the offsets taken in) x the pace,
   the learned offset, the tyres' use, then the lane's speed, the slot and the others' marks. */
static float walk_point_limit(WalkRun *run, int nx, const TrackPoint *q, int *mk_nx) {
    const WalkIn *w = run->w;
    WalkOut *o = run->o;
    WalkEnv *E = run->E;
    CvEntry *cv = run->cv;
    float kn, Ln;
    kn = ((run->stall_mode && w->stall_lk >= 0 && nx == w->stall_lk) || q->next < 0) ? 0.8f : kap_avg(nx, q->branch == 0 ? run->side_n : 0);
    if (fabs(run->bend) < 0.25) run->bend -= kn;
    if (nx == run->aim_wp) o->lr_bend = run->bend;
    if (w->off_lo != 0 || w->off_hi != 0) {
        /* Each offset x (1 + its metres past the room on its side)^2, the room the lesser of the last tick's
           road band from the line and this point's road edge from its line point; then the corner taken in. The
           bend above keeps the point's own curvature. */
        float rlo, rhi, elo, ehi, lo, hi;
        road_band(q, &rlo, &rhi);
        elo = sim_fmaxf(0, fabsf(w->off_lo) - sim_fminf(w->room_lo, q->dry - rlo));
        ehi = sim_fmaxf(0, w->off_hi - sim_fminf(w->room_hi, rhi - q->dry));
        lo = sim_fmaxf(w->off_lo, (1.0f + elo) * (1.0f + elo) * w->off_lo);
        hi = sim_fmaxf(w->off_hi, (1.0f + ehi) * (1.0f + ehi) * w->off_hi);
        kn = offset_curv(kn, lo, hi);
    }
    {
        /* The corner speed kept as returned (a float), the product with the pace never stored on its own (the
           game keeps it in its FPU registers; the PC's evaluation in double so too). On the line's lateral
           curvature but always the dry line's vertical curvature, gravity and grip of the point (the game
           passes the point's +0xBC, whatever the line; the vertical curvature and gravity it computes for the
           line are not read): on the inside or the outside, only the walk's first point takes that line's crest
           and banking. */
        float lo = walk_lrn_spd_at(w, nx, q), cvv = e_cv_cached(E, cv, kn, nx, 0);
        /* The limit's step (+0x3EE0): this point's corner speed x the pace less the last point's limit as the walk
           keeps it (the first point's, then each point's floored corner speed less the tyres' use, without what
           comes after). */
        o->dl = (double)cvv * run->pace - (double)run->Lraw;
        o->dl_set = 1;
        Ln = lo != 0 ? cvv * run->pace + lo - w->u_front * w->u_front : cvv * run->pace - w->u_front * w->u_front;
        run->Lraw = cvv * run->pace - w->u_front * w->u_front;
        if (run->Lraw < 0) run->Lraw = 0;
    }
    if (Ln < 0) Ln = 0;
    /* The braking point (+0x56DC): the first point whose limit is under the car's speed (before the lane's
       speed and the marks). */
    if (!o->bp && ((w->slot_on && w->slot_stub && nx == w->slot_wp) ? 0 : Ln) < run->v) o->bp = 1;
    if (q->wpse && !w->is_sc) Ln = g_pit_ms;
    if (w->slot_on && w->slot_stub && nx == w->slot_wp) Ln = 0;
    /* The marks of the others (not the safety car's walk: the game skips them for the special car); a mark on
       the obstacle's waypoint renews its band and its 2 s. */
    *mk_nx = -1;
    if (!w->is_sc && nx < g_mk_n && g_mk_until[nx] > g_ai_clock && g_mk_who[nx] != w->self) {
        *mk_nx = nx;
        if (o->ob_at == nx + 1) {
            o->ob_lo = g_mk_lo[nx];
            o->ob_hi = g_mk_hi[nx];
            o->ob_until = g_ai_clock + 2.0f;
        }
        Ln = walk_mark_cut(w, nx, Ln, run->v);
    }
    return Ln;
}

/* The walk's outputs at their start, the obstacle carried over; 0 when there is no walk (no limits, no tables, no
   waypoint), the obstacle then forgotten once its time is over. */
static int walk_start(const WalkIn *w, WalkEnv *E, WalkOut *o, TrackPoint *w0) {
    const AiVeh *av = w->av;
    const PerfT *pt = E->pt;
    o->h_now = 0;
    o->f1 = 1.0f;
    o->b_dec = 1.0f;
    o->full = 0;
    o->nv = 0;
    o->lr_bend = 0;
    o->bend_all = 0;
    o->dl = 0;
    o->dl_set = 0;
    o->bp = 0;
    o->l0 = 0;
    o->ob_at = w->ob_at;
    o->ob_lo = w->ob_lo;
    o->ob_hi = w->ob_hi;
    o->ob_until = w->ob_until;
    if (!av->lim || !pt->ok || w->wp < 0 || w->wp >= g_geo_n || !wp_line(w->wp, w0)) {
        if (g_ai_clock > o->ob_until) {
            o->ob_at = 0;
            o->ob_lo = 1.0f;
            o->ob_hi = -1.0f;
        }
        return 0;
    }
    return 1;
}

/* The walk's first point, the waypoint just passed: the braking's stiffness, the lines' sides, the pace, the walk's
   threshold, the car's speed, and the point's limit. */
static void walk_first_point(WalkRun *run, const TrackPoint *w0) {
    const WalkIn *w = run->w;
    WalkOut *o = run->o;
    WalkEnv *E = run->E;
    CvEntry *cv = run->cv;
    const AiVeh *av = w->av;
    const PerfT *pt = E->pt;
    TrackPoint q;
    TrackAi setup;
    int side;
    float kap;
    o->full = 1;
    track_ai(&setup);
    run->kd = g_ai_clock < w->margin_until ? 0.65f : sim_fminf(setup.stiff[pt->drive], 1.0f);
    /* Within 30 m of the stall by the approach's distance, the main loop's segments take 0.6 (spec_garage 10.7). */
    if (w->approach && w->stall_d < 30.0f) run->kd = 0.6f;
    side = w->state == ST_TRACK ? line_side(w->gline) : 0;
    run->side_n = w->state == ST_TRACK ? line_side_next(w->gline) : 0;
    run->pace = (w->sigma != 0 || g_lines > 1) ? 1.0f : (w->pace_now > 0 ? w->pace_now : 1.0f);
    run->stall_mode = w->state == ST_PIT && !w->outbound && w->stop_wp >= 0;
    run->vth = 0.9f * av->vmin - w->out;
    /* No threshold with a grid slot aimed at (the walk reads 0x57BC, not the state: the slot stays aimed when the pit
       exit's event turns a 25 into a 6). */
    if (run->vth < 0 || w0->branch != 0 || run->stall_mode || w->slot_on) run->vth = 0;
    /* From the waypoint just passed. */
    run->cur = w->wp;
    run->p = *w0;
    if (w0->prev >= 0 && w0->prev < g_geo_n && wp_line(w0->prev, &q) && (q.next == w->wp || q.pit_to == w->wp)) {
        run->cur = w0->prev;
        run->p = q;
    }
    run->R = run->v < 0.1f ? 0 : run->v;
    /* The stall's link (the lane point beside a stall stub) gets the curvature 0.8 while the car heads for its stall
       (the stall waypoint's +0x19C); a stall waypoint without a link (no stub) gives no point the 0.8. */
    kap = (run->stall_mode && w->stall_lk >= 0 && run->cur == w->stall_lk) ? 0.8f : kap_avg(run->cur, run->p.branch == 0 ? side : 0);
    if (w->lines1 && (w->off_lo != 0 || w->off_hi != 0)) {
        /* The point just passed (one driving line only; with several, no offset here): each offset x (1 + its metres
           past that point's road edge from its line point), then the corner taken in. */
        float rlo, rhi, elo, ehi, lo, hi;
        road_band(&run->p, &rlo, &rhi);
        elo = sim_fmaxf(0, fabsf(w->off_lo) - (run->p.dry - rlo));
        ehi = sim_fmaxf(0, w->off_hi - (rhi - run->p.dry));
        lo = sim_fmaxf(w->off_lo, (1.0f + elo) * w->off_lo);
        hi = sim_fmaxf(w->off_hi, (1.0f + ehi) * w->off_hi);
        kap = offset_curv(kap, lo, hi);
    }
    {
        /* The learned speed offset of the point (Autocalibrate AI Mode), before the tyre use. */
        float lo = walk_lrn_spd_at(w, run->cur, &run->p);
        run->Lk = lo != 0 ? e_cv_cached(E, cv, kap, run->cur, run->p.branch == 0 ? side : 0) * run->pace + lo - w->u_front * w->u_front
                     : e_cv_cached(E, cv, kap, run->cur, run->p.branch == 0 ? side : 0) * run->pace - w->u_front * w->u_front;
    }
    /* The bend summed from here to the aimed point (+0x3ED8, +0x3EE8), both reset before each walk. */
    run->bend = 0;
    o->lr_bend = 0;
    if (run->Lk < 0) run->Lk = 0;
    /* The waypoint's speed event (wp_wpse 1 or 7): its limit is the lane's Vp in place of its corner speed, for every
       car but the safety car, whatever its state; no mark is ever posted there (mark_open). The car from the track
       comes down the pit entry at its pace and brakes to pass this point at Vp, before the XPITIN line. The safety
       car's walk therefore has no lane speed at all: the special car skips that point and the marks, and no XPITIN line
       reaches it (the line events run for the field's slots only; the safety car's branch of the XPITIN event is never
       reached). In the lane it drives on its line speed (Vf, or 500 once it has driven on the track since its pit
       request) and on its walk, down to the stop at its place ([AUX] 1). The event is read only for the walk's later
       points (the speed pointer +0x1C8 under its deadline +0x74, in the walk's loop), never for its first point, the
       waypoint just passed, whose limit is its corner speed less the front tyres' use (or the slot's threshold): once
       the car's nose is past the point, nothing slows it there. The real game's recordings 035, 037 and 039
       (Brianza_JR): the brake let go in the 1/40 s the nose passes the point (the BMW at 23.1 m/s, the Hammer at 22.8),
       then the throttle at once. */
    /* The first point on the grid slot a formation stop aims at (0x57BC, the slot's waypoint) takes the walk's
       threshold, as every later point there does (at the start point and in the walk; spec_speed 3.3 b): the car brakes
       for the slot it is on. */
    if (w->slot_on && w->slot_stub && run->cur == w->slot_wp) run->Lk = run->vth;
    /* No limit of 0 at the stall's lane waypoint: the game's first point takes the walk's threshold only on the grid
       slot of a formation stop (0x57BC; spec_formation_stop), not on the stall, whose lane waypoint only gets the
       curvature 0.8 (a few m/s); the approach's own brake stops the car within 0.5 m of the stall or past it
       (approach_stall). */
    o->l0 = run->Lk;
    run->Lraw = run->Lk;
}

/* One step of the walk, from its point to the next: the margin there, the next point's limit, the speed the car
   would have there braking on the segment; 0 when the walk ends. */
static int walk_step(WalkRun *run, int k) {
    const WalkIn *w = run->w;
    WalkOut *o = run->o;
    WalkEnv *E = run->E;
    TrackPoint q;
    int mk_nx;
    float g = run->Lk - run->R, f, d, ds, tau, Ln, df;
    int nx, same;
    if (g < run->H) run->H = g;
    /* The smallest margin so far, at or under 0, on a marked point: that mark becomes the obstacle. */
    if (run->mk_cur >= 0 && g <= 0 && run->H >= g) {
        o->ob_at = run->mk_cur + 1;
        o->ob_lo = g_mk_lo[run->mk_cur];
        o->ob_hi = g_mk_hi[run->mk_cur];
        o->ob_until = g_ai_clock + 2.0f;
    }
    if (w->slot_on && !w->slot_stub && run->cur == w->slot_wp && (k > 0 || w->slot_in)) {
        walk_into_slot(run, k);
        return 0;
    }
    nx = walk_follow_next(w, &run->p, run->cur);
    if (nx < 0 || nx >= g_geo_n || !wp_line(nx, &q)) return 0;
    Ln = walk_point_limit(run, nx, &q, &mk_nx);
    same = q.branch == run->p.branch && nx == run->p.next;
    if (same && run->p.branch == 0) {
        f = sim_fminf(1.0f, 0.025f * sim_fmaxf(g, 0)) * run->kd;
        if (f < 0.1f) f = 0.1f;
        ds = g_len3[run->cur];
    } else if (same) {
        /* A segment on a branch: 0.5 outside a race; in a race 1 when the stall's distance the approach keeps
           (0x597C) is 35 m or more, else 0.75: one value for every branch segment of the walk, 0.75 on the pit
           entry before the approach starts (0 since the last stop or placement) and within 35 m of the stall
           (spec_garage 10.7). */
        f = g_race.race ? (w->stall_d >= 35.0f ? 1.0f : 0.75f) : 0.5f;
        ds = g_len3[run->cur];
    } else {
        float dx = q.x - run->p.x, dy = q.y - run->p.y, dz = q.z - run->p.z;
        f = 0.25f;
        ds = sqrtf(dx * dx + dy * dy + dz * dz);
    }
    /* Less the drag the wake takes away (drafting). */
    d = e_decel_at(E, run->R, g_kap[0][run->cur], run->cur) - w->draft;
    if (k == 0) {
        float gx = w->pos[0] - w->pass_q[0], gy = w->pos[1] - w->pass_q[1], gz = w->pos[2] - w->pass_q[2];
        run->bdec = d;
        run->f1 = f;
        if (run->cur != w->wp) ds -= sqrtf(gx * gx + gy * gy + gz * gz);
        if (ds < 0.01f) ds = 0.01f;
    }
    df = d * f;
    if (df > 1.0e-4f) tau = (sqrtf(run->R * run->R + 4.0f * df * ds) - run->R) / (2.0f * df);
    else tau = run->R > 0.1f ? ds / run->R : 0;
    run->R -= tau * df;
    if (run->R < 2.0f) run->R = 0;
    if (run->walk_v) {
        run->walk_v[nx] = run->R;
    } else if (run->list_nx) {
        run->list_nx[o->nv] = nx;
        run->list_rv[o->nv] = run->R;
        run->list_bend[o->nv] = run->bend;
        o->nv++;
    }
    run->cur = nx;
    run->p = q;
    run->Lk = Ln;
    run->mk_cur = mk_nx;
    if (run->R <= run->vth) {
        run->stopped = 1;
        return 0;
    }
    return 1;
}

/* The braking walk of the tick, from the waypoint just passed: each point's limit is its corner speed (line
   curvature averaged over three points) x pace - U^2; the speed the car would have there, braking on every
   segment by the available deceleration x a factor that grows with the margin at the segment's start
   (0.025 per m/s, 0.1 to 1, x AIBrakingStiffness), gives a margin at each point. The smallest margin H
   drives the pedals. The walk ends below 0.9 V_min (less the distance off the road) or at 2 m/s.
   From the inputs w alone, the car's corner speed cache cv and the track; the walk_v it sets go to walk_v (the steps'
   thread) or, in their order, to the list nx / rv (a worker). Reads nothing else that the controllers change. */
static void plan_walk(const WalkIn *w, WalkEnv *E, CvEntry *cv, int aim_wp, float *walk_v, int *list_nx, float *list_rv, double *list_bend,
                      WalkOut *o) {
    WalkRun run;
    TrackPoint w0;
    int k;
    run.w = w;
    run.E = E;
    run.cv = cv;
    run.o = o;
    run.aim_wp = aim_wp;
    run.walk_v = walk_v;
    run.list_nx = list_nx;
    run.list_rv = list_rv;
    run.list_bend = list_bend;
    run.v = w->speed;
    run.H = 9999.0f;
    run.bdec = -1.0f;
    run.f1 = 1.0f;
    run.stopped = 0;
    run.mk_cur = -1;
    if (!walk_start(w, E, o, &w0)) return;
    walk_first_point(&run, &w0);
    if (run.v > run.vth) {
        for (k = 0; k < WALK_STEPS; k++) {
            if (!walk_step(&run, k)) break;
        }
        if (run.stopped) run.H = sim_fminf(run.H, sim_fmaxf(run.v, 10.0f));
    } else {
        run.H = sim_fmaxf(run.v, 10.0f);
    }
    if (g_ai_clock > o->ob_until) {
        o->ob_at = 0;
        o->ob_lo = 1.0f;
        o->ob_hi = -1.0f;
    }
    if (run.bdec < 0) run.bdec = e_decel_at(E, run.v, g_kap[0][w->wp], w->wp);
    o->bend_all = run.bend;
    o->h_now = run.H;
    o->f1 = run.f1;
    o->b_dec = run.bdec;
}
WalkJob **g_walk_job;
int g_walk_room, g_walk_check;
unsigned g_walk_ahead, g_walk_taken, g_walk_again, g_walk_waits, g_walk_checked, g_walk_bad;
WalkTrial g_wab = {0, 0, -1, {0, 0}, {0, 0}};
int g_wab_mode; /* this tick's: walks ahead */
uint64_t g_wab_t0;

/* A new field: the A/B again. */
void walk_ab_reset(void) {
    memset(&g_wab, 0, sizeof(g_wab));
    g_wab.kept = -1;
}

void ai_test_walkcheck(int on) {
    g_walk_check = on;
}

/* Test word "telem" (port tool; PORTING "The port's telemetry"): while the AI drives the player's car, one row per AI
   tick in <own root>/UserData/LOG/rfvita_telem_NNN.csv (the first free number), with the columns, units and formats of
   the game's recorder (tools/telemetry/rfvita_telemetry.cpp). The game sends TelemInfoV2 after each general pass of
   1/40 s while the car is of type 1, filled from the AI object: the AI's pedals and command as its physics took them
   (the throttle its last pass's pedal +0x2934: held by the limiter's band, the gear change's regulator while one runs),
   the gear in mesh (neutral during a change), clutch 0, clutch rpm = engine rpm, rev limit 0 (not written for the AI),
   steering arm force 0; per wheel spin, compression, load, the tyre force along the car's x, grip fraction and tread;
   ride height, brake temperature, pressure and tread temperatures 0. The file is written on the steps' thread, after
   the tick. */
AiTelemetry g_telem = {0, -1, 0, "", ""};

void ai_test_telem(int on) {
    g_telem.on = on;
}

void ai_telem_names(const char *veh, const char *track) {
    snprintf(g_telem.veh, sizeof(g_telem.veh), "%s", veh ? veh : "");
    snprintf(g_telem.track, sizeof(g_telem.track), "%s", track ? track : "");
}

static void telem_put(const char *s) {
    if (g_telem.fd >= 0) plat_write(g_telem.fd, s, strlen(s));
}

static void telem_open(void) {
    char dir[PATH_CAP], path[PATH_CAP + 32];
    int n;
    snprintf(dir, sizeof(dir), "%s/UserData/LOG", plat_own_root(apps_root()));
    make_dirs(dir);
    for (n = 0; n < 1000; n++) {
        FsStamp st;
        snprintf(path, sizeof(path), "%s/rfvita_telem_%03d.csv", dir, n);
        if (!fs_stamp(path, &st)) break;
    }
    g_telem.fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    g_telem.t = 0;
    if (g_telem.fd < 0) {
        g_telem.on = 0;
        return;
    }
    telem_put("t,dt,vehicle,track,throttle,brake,steer,clutch,gear,rpm,clutch_rpm,max_rpm,fuel,"
              "px,py,pz,vx,vy,vz,ax,ay,az,wx,wy,wz,ox0,ox1,ox2,oy0,oy1,oy2,oz0,oz1,oz2,steer_arm");
    for (n = 0; n < 4; n++) {
        static const char *const names[4] = {"fl", "fr", "rl", "rr"};
        char head[256];
        const char *p = names[n];
        snprintf(head, sizeof(head), ",%s_rot,%s_defl,%s_ride,%s_load,%s_lat,%s_grip,%s_brake_t,%s_press,%s_t0,%s_t1,%s_t2,%s_wear",
                 p, p, p, p, p, p, p, p, p, p, p, p);
        telem_put(head);
    }
    telem_put("\n");
}
void telem_row(const PhysInput *in, float dt) {
    PhysTelem t;
    char line[1600];
    int n, w;
    if (!phys_telem(&t)) return;
    if (g_telem.fd < 0) telem_open();
    if (g_telem.fd < 0) return;
    g_telem.t += (double)dt;
    n = snprintf(line, sizeof(line), "%.4f,%.4f,\"%s\",\"%s\",%.4f,%.4f,%.4f,%.4f,%ld,%.1f,%.1f,%.1f,%.3f,", g_telem.t, (double)dt,
                 g_telem.veh, g_telem.track, (double)t.pedal, (double)in->brake, (double)in->steer, 0.0, (long)t.gear,
                 (double)t.rpm, (double)t.rpm, 0.0, (double)t.fuel);
    n += snprintf(line + n, sizeof(line) - (size_t)n, "%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,", (double)t.pos[0],
                  (double)t.pos[1], (double)t.pos[2], (double)t.lvel[0], (double)t.lvel[1], (double)t.lvel[2], (double)t.lacc[0],
                  (double)t.lacc[1], (double)t.lacc[2], (double)t.lrot[0], (double)t.lrot[1], (double)t.lrot[2]);
    n += snprintf(line + n, sizeof(line) - (size_t)n, "%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.2f", (double)t.ori[0],
                  (double)t.ori[1], (double)t.ori[2], (double)t.ori[3], (double)t.ori[4], (double)t.ori[5], (double)t.ori[6],
                  (double)t.ori[7], (double)t.ori[8], 0.0);
    for (w = 0; w < 4; w++)
        n += snprintf(line + n, sizeof(line) - (size_t)n, ",%.4f,%.5f,%.5f,%.1f,%.1f,%.4f,%.1f,%.1f,%.1f,%.1f,%.1f,%.4f", (double)t.w_rot[w],
                      (double)t.w_defl[w], 0.0, (double)t.w_load[w], (double)t.w_lat[w], (double)t.w_grip[w], 0.0, 0.0, 0.0, 0.0, 0.0,
                      (double)t.w_wear[w]);
    snprintf(line + n, sizeof(line) - (size_t)n, "\n");
    telem_put(line);
}

void walk_item(void *arg, int k, int lane) {
    WalkJob *j = g_walk_job[k];
    Bot *b = k == SC_I ? sc_bot() : &g_bot[k];
    (void)arg;
    (void)lane;
    plan_walk(&j->in, &j->env, b->cv, -1, 0, j->nx, j->rv, j->bend, &j->out);
    __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
}

/* The walk with the car's live C_L' (the car's state is the loaded one): taken from ahead when its inputs are the same,
   else walked here. */
/* The waypoint nearest the car's CG, whose geometry the step's acceleration estimate reads: from a waypoint near the
   car, forward while the horizontal distance from the CG to the waypoint's centre (wp_pos) falls, then back from it the
   same way. The game starts from the one it found last (searching again once the CG has moved 0.25 m) and, off a
   waypoint's box, looks at every waypoint; the port starts from the car's current waypoint, ahead of its nose, which
   gives the same waypoint on the track. */
static int cg_waypoint(const Bot *b) {
    TrackPoint p, q;
    float c[3], best, d;
    int found = b->wp, cur, nx, guard;
    if (b->wp < 0 || !wp_line(b->wp, &p)) return b->wp;
    wp_center(&p, c);
    best = (b->cgw[0] - c[0]) * (b->cgw[0] - c[0]) + (b->cgw[2] - c[2]) * (b->cgw[2] - c[2]);
    for (cur = b->wp, guard = 0; guard < 64 && wp_line(cur, &q) && (nx = q.next) >= 0 && nx != cur && wp_line(nx, &q); guard++) {
        wp_center(&q, c);
        d = (b->cgw[0] - c[0]) * (b->cgw[0] - c[0]) + (b->cgw[2] - c[2]) * (b->cgw[2] - c[2]);
        if (d >= best) break;
        best = d;
        found = cur = nx;
    }
    for (cur = b->wp, guard = 0; guard < 64 && wp_line(cur, &q) && (nx = q.prev) >= 0 && nx != cur && wp_line(nx, &q); guard++) {
        wp_center(&q, c);
        d = (b->cgw[0] - c[0]) * (b->cgw[0] - c[0]) + (b->cgw[2] - c[2]) * (b->cgw[2] - c[2]);
        if (d >= best) break;
        best = d;
        found = cur = nx;
    }
    return found >= 0 && found < g_geo_n ? found : b->wp;
}

void plan_speed(Bot *b, int self) {
    AiVeh *const av = veh_sel(b);
    WalkJob *j = self >= 0 && self < g_walk_room ? g_walk_job[self] : 0;
    WalkIn now;
    WalkEnv env;
    WalkOut o;
    int taken = 0, i;
    walk_in(b, self, 0, &now);
    if (j && j->on) {
        j->on = 0;
        if (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
            g_walk_waits++;
            while (!__atomic_load_n(&j->done, __ATOMIC_ACQUIRE)) {
            }
        }
        if (!memcmp(&now, &j->in, sizeof(now))) {
            taken = 1;
            g_walk_taken++;
            o = j->out;
            g_cv_hits += j->env.hits;
            g_cv_miss += j->env.miss;
            if (av->walk_v) {
                for (i = 0; i < o.nv; i++) av->walk_v[j->nx[i]] = j->rv[i];
            }
            /* The bend summed to the aimed point, as the walk would have set it with the car's aim now. */
            for (i = 0; i < o.nv; i++) {
                if (j->nx[i] == b->aim_wp) o.lr_bend = j->bend[i];
            }
        } else {
            g_walk_again++;
        }
    }
    if (!taken || g_walk_check) {
        WalkOut o2;
        memset(&env, 0, sizeof(env));
        env.pt = now.pt;
        env.ver = now.pt_ver;
        env.cl_on = 1;
        env.cl = now.cl;
        env.check_left = g_cv_checked < 4096 ? (int)(4096 - g_cv_checked) : 0;
        if (taken) {
            /* "walkcheck": walked again, compared, nothing written. */
            static int nx2[WALK_STEPS];
            static float rv2[WALK_STEPS];
            static double bend2[WALK_STEPS];
            plan_walk(&now, &env, b->cv, b->aim_wp, 0, nx2, rv2, bend2, &o2);
            g_walk_checked++;
            if (memcmp(&o2, &o, sizeof(o)) || memcmp(nx2, j->nx, sizeof(int) * (size_t)o.nv) || memcmp(rv2, j->rv, sizeof(float) * (size_t)o.nv))
                g_walk_bad++;
        } else {
            plan_walk(&now, &env, b->cv, b->aim_wp, av->walk_v, 0, 0, 0, &o);
            g_cv_hits += env.hits;
            g_cv_miss += env.miss;
            g_cv_checked += env.checked;
            g_cv_bad += env.bad;
        }
    }
    b->h_now = o.h_now;
    b->f1 = o.f1;
    b->b_dec = o.b_dec;
    b->ob_at = o.ob_at;
    b->ob_lo = o.ob_lo;
    b->ob_hi = o.ob_hi;
    b->ob_until = o.ob_until;
    b->a_m = 1.0f;
    /* The limit's last step stays the last walked one; the braking point is kept 0.5 s from its last sight (forgotten
       at a walk's start past its time, set again by the walk). */
    if (o.dl_set) b->walk_dl = o.dl;
    if (g_ai_clock > b->brk_until) b->brk_on = 0;
    if (o.bp) {
        b->brk_on = 1;
        b->brk_until = g_ai_clock + 0.5f;
    }
    if (o.full) {
        b->l0 = o.l0;
        b->lr_bend = o.lr_bend;
        b->bend_all = o.bend_all;
        /* The acceleration available, from the car (the loaded one) with its live C_L': at the larger of its speed and
           its expected speed of the last tick (0x5AAC), 0 at least (the waypoint step: the AI's acceleration at
           max(+0x5AAC, +0x57C4), stored in +0x3E9C). */
        int aw = cg_waypoint(b);
        g_cl_live = now.cl;
        g_cl_live_on = 1;
        b->a_m = sim_fmaxf(0, accel_at(sim_fmaxf(b->rec_target, b->speed), g_kap[0][aw], aw));
        g_cl_live_on = 0;
    }
}

/* Sign damper of the smoothed margin: out of a braking phase the margin restarts from 0, then +-0.01, and
   only doubles each tick, so near the limit the pedal never jumps from full throttle to full brake. */
float sign_damper(Bot *b, float h) {
    float p = b->h_prev;
    if (b->damp_mode == 1 && h > 0 && p <= 0) b->damp_mode = 0;
    if (b->damp_mode == 0) {
        if (h < 0 && p > 0) {
            h = 0;
        } else if (h < 0 && h < p && p > -1.0f) {
            h = p == 0 ? -0.01f : sim_fmaxf(h, 2.0f * p);
        } else if (h > 0 && p < 0) {
            h = 0;
        } else if (h > 0 && p >= 0 && p < 1.0f && h > p) {
            h = p == 0 ? 0.01f : sim_fminf(h, 2.0f * p);
        } else if (h > 0 && p > 1.0f) {
            b->damp_mode = 2;
        }
    } else if (b->damp_mode == 2) {
        if (h < 0 && p >= 0) b->damp_mode = 1;
    }
    b->h_prev = h;
    return h;
}
int g_ai_arcade;                /* ArcadeSupport of the PLR (ai_set_arcade) */
float g_form_t0, g_vf = 22.222221f, g_vp_form = 22.222221f;
float g_park_a;              /* ~AI Grid Park Deceleration, read at each formation's start (park_speed) */
int g_file[2][GAME_FIELD_MAX], g_file_n[2];
float g_ts = -100.0f;        /* last re-ordering of a file */
float g_follow_t;            /* the float of the clock at the last recomputation of who follows whom (+0x754) */
float g_roll_d = 75.0f;      /* D, 50..100 m past the pole's rolling position */
/* The files as the race's loading made them, before the formation (phases 0 to 2: the reconnaissance): every car of the
   field by its grid number, the cars in their garages too, each following the one before it, the heads the leader (-2).
   Nothing keeps them up before the formation (the steward does their upkeep in phase 3 only): a car the AI drives in
   the states 17 and 25 of the reconnaissance (the player's, handed to it) reads the car before it in its file wherever
   it stands, in its garage too. The player is in them (g_fpl.file, rank, follow) without being "on" them: no queue
   rule, message or announcement reads them then. */
int g_files_load;
/* The player in the files: flaps is the queue counter (crossings of the line), prog the lap distance cut at the line,
   x their position; tsec the timing sector (0 past the line, 1 past sector 1, 2 past sector 2), mark the lap-open
   mark of the order (spec_classement 3); sec1 the record's byte 0x3DD9 (sector 1 crossed in a race's formation phase,
   read by the slot's approach of the player's car under the AI). */
PlayerFile g_fpl;
/* The safety car (spec_safetycar 3.3): a car of its own, the bot SC_I (the rFm's SafetyCar vehicle with its own
   physics), driven by the AI controller like the field but not one of it: no scoring, no strategy, no recovery, pace 1,
   unseen by the others' traffic (only the head of the queue reads it, by the file law). Here its race-control state. */
QueueLead g_lead;
int g_sc_off; /* test log: what last ended its lead (1 parked home, 2 at its place, 3 peel-off, 4 green) */
float g_sc_out_t = -1.0e9f; /* the clock of its last release (the steward's "out for 10 s", spec_drapeaux_joueur 3.4) */
int g_pl_followable = 1;    /* the player may be followed in the files (spec_drapeaux_joueur 3.8) */
int g_sc_body = -1;  /* safety car body (-1 not loaded) */
char g_sc_dir[PATH_CAP], g_sc_livery[64];
/* Full-course yellow pushed by race.c, the state seen at the last tick, t* (no passing plan before it: 2 s after
   each car joins the queue), and the lap counts running since the caution. */
int g_yel_prev, g_yel_track;
float g_tstar = -1.0f;
int g_pl_ystat, g_pl_passes, g_restart_head = -3, g_restart_crossed, g_ydouble;
float g_pl_side;
