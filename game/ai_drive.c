/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's driving along its line (spec_controle_ia): the advance along the waypoints, the line chosen and asked
   for, the target and the aim, the steering. */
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

static void advance(Bot *b) {
    TrackPoint p;
    if (b->to_box) {
        begin_stop(b);
        return;
    }
    if (b->wp < 0 || !wp_line(b->wp, &p)) return;
    if (b->state == ST_TRACK && b->want_pit && lane_door(b->wp, &p)) {
        /* On the pit branch, still the game's state 8 (lane_state8) until the XPITIN line (lane_entry, ai_tick). */
        b->wp = p.pit_to;
        b->state = ST_PIT;
        b->lane_out = 0;
        b->outbound = 0;
        b->to_box = 0;
        b->pit_mark = 1;
        return;
    }
    if (b->state == ST_TRACK && slot_into(b->slot_armed, b->slot_stub, b->slot_wp, &p)) {
        /* To its grid slot's point (its own next: the car stays there). */
        b->wp = p.pit_to;
        return;
    }
    /* A slot without its branch (~AI Parks On Its Grid Slot): past the point it is taken to hang from, the car is in the
       slot's branch, its walk ending on the slot; its own waypoints go on along the main loop. */
    if (b->state == ST_TRACK && b->slot_armed && !b->slot_stub && b->slot_wp >= 0 && b->wp == b->slot_wp) b->slot_in = 1;
    if (p.next < 0) return;
    b->wp = p.next;
    if (b->state == ST_PIT && !b->outbound && !b->to_box) {
        /* Out of the lane without stopping (the stall was missed): back on the track, the request still holds. */
        TrackPoint n;
        if (wp_line(b->wp, &n) && n.branch == 0) {
            /* Its state 9 meets the main line: its next entry starts again from the state 8. */
            b->state = ST_TRACK;
            b->lane_entry = 0;
        }
    }
    if (b->state == ST_PIT && b->outbound) {
        /* Out of the lane: on the track, whatever the pit exit's light (spec_nombre_adversaires 6.5: the game holds no
           AI car at a closed exit). */
        TrackPoint n;
        if (wp_line(b->wp, &n) && n.branch == 0) {
            /* The game's state 9 meeting the main line: the free race. The exit's check under the red light is the exit
               line's (pit_out_line), with the mark of the pits: only a car marked in the pits (one that left a grid
               slot is not: the rolling start from the pit lane at Orchard_Lake_Oval, Jacksonville500 and
               Joesville_Speedway). A scene without XPITOUT ("No pit-out poly found") has no such line: the game checks
               nothing there. */
            b->state = ST_TRACK;
            b->outbound = 0;
            b->lane_entry = 0;
            /* ~Session End Like A Race: out of the lane after the session's end, the car comes in at its first pit entry
               (the lap it is on, its out lap), as a car on the track at the end finishes its lap and comes in. In the
               game such a car is finished at its out lap's crossing and asks for the pits at the next one, a lap later
               (spec_stands 12.5). */
            if (end_like_race(b)) b->want_pit = 1;
        }
    }
}

int choose_gear(void) {
    return phys_ai_gear();
}

/* Geometry of a waypoint for the lateral law. Latitudes are counted from the waypoint centre (wp_pos), as
   everywhere in this file; rFactor counts them from the line point E, which only shifts every value by the
   point's dry latitude. */
typedef struct WpG {
    TrackPoint p;
    float perp[3];   /* wp_perp, unit */
    float dir[3];    /* unit, line point E to the next line point */
    float len;       /* |next E - E|, 3D */
    float road_lo, road_hi; /* road edges less 1.5 m (wp_width 1 and 2) */
    float far_lo, far_hi;   /* far edges less 1.5 m (wp_width 3 and 4) */
} WpG;

/* A waypoint's road band from wp_pos (the game's widths +0x90, +0x94, counted from the line point: the AIW's road widths
   less 1.5 m; 50 m without one). Written once for the lateral law (wp_geom) and the braking walk (plan_walk). */
void road_band(const TrackPoint *p, float *lo, float *hi) {
    float wl = p->width_l > 0.5f ? p->width_l : 50.0f, wr = p->width_r > 0.5f ? p->width_r : 50.0f;
    *lo = -(wl - 1.5f);
    *hi = wr - 1.5f;
}

static int wp_geom(int idx, WpG *g) {
    TrackPoint n;
    float d, wl, wr, fl, fr;
    if (idx < 0 || !wp_line(idx, &g->p)) return 0;
    d = sqrtf(g->p.px * g->p.px + g->p.py * g->p.py + g->p.pz * g->p.pz);
    if (d > 1.0e-6f) {
        g->perp[0] = g->p.px / d;
        g->perp[1] = g->p.py / d;
        g->perp[2] = g->p.pz / d;
    } else {
        g->perp[0] = 1.0f;
        g->perp[1] = g->perp[2] = 0;
    }
    g->len = 0;
    g->dir[0] = g->dir[1] = g->dir[2] = 0;
    if (g->p.next >= 0 && g->p.next != idx && wp_line(g->p.next, &n)) {
        float v[3] = {n.x - g->p.x, n.y - g->p.y, n.z - g->p.z};
        g->len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (g->len > 1.0e-4f) {
            g->dir[0] = v[0] / g->len;
            g->dir[1] = v[1] / g->len;
            g->dir[2] = v[2] / g->len;
        }
    }
    wl = g->p.width_l > 0.5f ? g->p.width_l : 50.0f;
    wr = g->p.width_r > 0.5f ? g->p.width_r : 50.0f;
    fl = g->p.far_l > 0.5f ? g->p.far_l : wl;
    fr = g->p.far_r > 0.5f ? g->p.far_r : wr;
    road_band(&g->p, &g->road_lo, &g->road_hi);
    g->far_lo = -(fl - 1.5f);
    g->far_hi = fr - 1.5f;
    return 1;
}

/* The next waypoint the car will follow: the pit branch when it has chosen the pits, its grid slot's point when it aims
   at it. The braking walk follows the same
   rule from its inputs (walk_follow_next): a change here goes there too, and a field of the car it comes to read into
   WalkIn. */
int follow_next(const Bot *b, const TrackPoint *p, int cur) {
    if (b->state == ST_TRACK && b->want_pit && lane_door(cur, p)) return p->pit_to;
    if (slot_into(b->slot_armed, b->slot_stub, b->slot_wp, p)) return p->pit_to;
    return p->next >= 0 && p->next != cur ? p->next : -1;
}

/* The car crosses the line of waypoint w: remember where (the car's point R projected on E + perp t) and the length of
   that waypoint's segment. The aim fraction is the distance from that point over that length. The waypoint step
   measures the car by R (spec_steer 3.8 bis), at its nose, not by the origin of the car behind it (R is 2.08 m ahead of
   the CG on the BMW F1 2007). */
static void mark_pass(Bot *b, int w) {
    WpG g;
    float t;
    if (!wp_geom(w, &g)) return;
    t = (b->ref[0] - g.p.x) * g.perp[0] + (b->ref[1] - g.p.y) * g.perp[1] + (b->ref[2] - g.p.z) * g.perp[2];
    b->pass_q[0] = g.p.x + g.perp[0] * t;
    b->pass_q[1] = g.p.y + g.perp[1] * t;
    b->pass_q[2] = g.p.z + g.perp[2] * t;
    b->pass_len = g.len;
    b->new_wp = 1;
}

/* The car has passed its waypoint when the waypoint centre lies behind it along the raw centre step
   (wp_pos to the next wp_pos). */
static int past_plane(const Bot *b) {
    TrackPoint p, q;
    float c0[3], c1[3];
    if (b->wp < 0 || !wp_line(b->wp, &p) || p.next < 0 || !wp_line(p.next, &q)) return 0;
    wp_center(&p, c0);
    wp_center(&q, c1);
    return (c0[0] - b->ref[0]) * (c1[0] - c0[0]) + (c0[2] - b->ref[2]) * (c1[2] - c0[2]) < 0.0f;
}

/* One frame at speed can cross more than one waypoint: step until the waypoint is ahead. The first
   waypoint crossed is the one the aim fraction counts from. During the green its length goes to the
   100 m budget of the start lane. */
static void catch_up(Bot *b) {
    int guard = 0, first = 1;
    while (guard++ < 8 && past_plane(b)) {
        int prev = b->wp;
        if (first) {
            mark_pass(b, prev);
            b->step_w = prev;
            if (b->state == ST_TRACK && b->start_off != 0 && b->start_run < 100.0f) b->start_run += b->pass_len;
            first = 0;
        }
        advance(b);
        if (b->wp == prev) break;
    }
    if (!first) b->pass_w0 = b->wp;
}

/* Nearest waypoint on this branch. Farther than distance^2 3200, take a new one.
   If the car is already past that point's plane, take the next until it is ahead. */
void reacquire(Bot *b) {
    TrackPoint p;
    float dx, dz;
    int branch, n;
    if (b->wp >= 0 && wp_line(b->wp, &p)) {
        dx = b->ref[0] - p.x;
        dz = b->ref[2] - p.z;
        if (dx * dx + dz * dz <= 3200.0f) {
            catch_up(b);
            return;
        }
    }
    branch = b->state == ST_TRACK ? 0 : b->branch;
    n = nearest_branch(b->ref[0], b->ref[2], branch);
    if (n < 0) return;
    b->wp = n;
    b->new_wp = 1;
    b->step_w = n;
    catch_up(b);
}

/* The car's own latitude as every reader of the game's controller takes it: the waypoint step's (0x5744, step_lat: of
   its point R at the waypoint it last passed, counted from that waypoint's line point, held between waypoints), here in
   the frame of the waypoint p (its centre), as the port's latitudes are counted. Read by the line requests, the peloton
   and the lane's file, the recovery, the retirement and the human-to-AI prologue; the other cars' latitudes are taken
   from their CG (Near). */
float car_lat(const Bot *b, const TrackPoint *p) {
    return b->lam_car_e + p->dry;
}

/* The waypoint step's latitude of the car (0x5744): of its point R (spec_steer 3.8 bis), the nose, at a given waypoint
   (step_lat). */
static float ref_lat(const Bot *b, const TrackPoint *p) {
    float cx, cz, d;
    cx = p->x - p->px * p->dry;
    cz = p->z - p->pz * p->dry;
    d = p->px * p->px + p->pz * p->pz;
    if (!(d > 1.0e-8f)) return p->dry;
    return ((b->ref[0] - cx) * p->px + (b->ref[2] - cz) * p->pz) / d;
}

float point_lat(const TrackPoint *p, const float *pos) {
    float cx, cz, d;
    cx = p->x - p->px * p->dry;
    cz = p->z - p->pz * p->dry;
    d = p->px * p->px + p->pz * p->pz;
    if (!(d > 1.0e-8f) || !pos) return p->dry;
    return ((pos[0] - cx) * p->px + (pos[2] - cz) * p->pz) / d;
}

/* Closest of outside, inside, dry, outside+3.5, inside-3.5. The first wins a tie. */
int nearest_mode(const TrackPoint *p, float lat) {
    static const int order[5] = {9, 7, 8, 10, 6};
    int i, best = 9;
    float bd = 1.0e12f;
    for (i = 0; i < 5; i++) {
        float d = fabsf(lat - line_lat(p, order[i]));
        if (d < bd) {
            bd = d;
            best = order[i];
        }
    }
    return best;
}
static int side_timed(const Bot *b, int line);

/* The line of a racing car on the main loop. One driving line: the dry line. Several (spec_peloton 4.12, spec_erreurs
   3.6): the preferred line, drawn every 360 s among 8, 7, 9 and 10 (rand() % (lines + 1): 0 dry, 1 inside, 2 outside,
   3 or more outside + 3.5), is taken very slowly (0.0005 per tick, held 5 s) when no pass and no draft is running, no
   line change is fading, the side it moves to is clear and the line lock is over; a car heading for the pits takes the
   inside line (0.005, forced, 5 s). After a recovery the car comes back from its edge line the same way. */
void choose_line(Bot *b, int self, const float *player, float clock) {
    TrackPoint p;
    (void)self;
    (void)player;
    if (b->state != ST_TRACK || b->wp < 0 || !wp_line(b->wp, &p) || p.branch != 0) {
        /* Off the main loop (its line part): with several driving lines, the state 8 on the pit branch (up to the
           XPITIN line) keeps asking for the inside line 7, and the state 6 on branch 1 (past the XPITOUT line) prefers
           it, applied by the free race's rule; every other state leaves its line as it is: the XPITIN line asks for the
           pitlanepaths line, the XPITOUT line for 9 or 7, the way out of a stall sets its line (exit_line). With one
           line nothing but the dry line is accepted outside the caution, so the line stays 8. */
        if (g_lines > 1 && b->wp >= 0 && wp_line(b->wp, &p)) {
            if (lane_state8(b) && b->want_pit) {
                line_ask(b, 7, 0.005f, 1, 5.0f);
            } else if (b->state == ST_PIT && b->lane_out && p.branch == 1) {
                b->pref = 7;
                if (clock >= b->line_lock && b->line != b->pref && b->sigma == 0 && b->draft < 0 && b->fade_w <= 0 &&
                    !side_timed(b, b->pref))
                    line_ask(b, b->pref, 0.0005f, 0, 5.0f);
            }
        }
        return;
    }
    if (g_lines <= 1) {
        b->line = 8;
        return;
    }
    if (clock >= b->pref_next && b != &g_bot[PL_ID]) {
        static const int pick[4] = {8, 7, 9, 10};
        int r = game_rand() % (g_lines + 1);
        b->pref = pick[r > 3 ? 3 : r];
        b->pref_next = clock + 360.0f;
    }
    if (b->want_pit) {
        line_ask(b, 7, 0.005f, 1, 5.0f);
        return;
    }
    if (clock < b->line_lock) return;
    if (b->line != b->pref && b->sigma == 0 && b->draft < 0 && b->fade_w <= 0 && !side_timed(b, b->pref))
        line_ask(b, b->pref, 0.0005f, 0, 5.0f);
}

/* Speed picks the waypoint slot (AIAimSpeedsPerWP). The distance to the current
   plane is added, clamped at 2, and one whole step moves the slot forward. */
void aim_slot(float speed, float geo, int *slot, float *frac) {
    float bin_frac, total, prev, span;
    int n = 0;
    if (!(speed > 0)) speed = 0;
    while (n < 8 && speed >= AV->aim[n]) n++;
    if (n <= 0) {
        span = AV->aim[0] >= 1.0f ? AV->aim[0] : 1.0f;
        bin_frac = speed / span;
    } else {
        prev = AV->aim[n - 1];
        span = n < 8 ? AV->aim[n] - prev : 1.0f;
        if (span < 1.0f) span = 1.0f;
        bin_frac = (speed - prev) / span;
    }
    total = geo + bin_frac;
    if (total > 2.0f) total = 2.0f;
    if (total < 0) total = 0;
    if (total > 1.0f) {
        *slot = n + 1;
        *frac = total - 1.0f;
    } else {
        *slot = n;
        *frac = total;
    }
}

/* The line mode whose latitude the car follows at a waypoint: its mode, on any branch (the line's latitude of the
   waypoint, whatever its branch). A car on a pit branch is in mode 8 unless its mode is set otherwise: the formation's
   file line (a rolling start from the pit lane: the file's line of the lane's points, then of the track's as the aim
   crosses onto it), the safety car's 12. */
static int line_mode_at(const Bot *b, const TrackPoint *p) {
    (void)p;
    return b->line;
}

/* Start a line change: the latitude fades from the old line to the new one, starting exactly where the
   line latitude is now and never moving away from the new line. Rate per tick of 1/40 s. */
void line_request(Bot *b, int line, float rate) {
    TrackPoint pc, pw;
    if (line == b->line) return;
    if (b->aim_ok && wp_line(b->aim_wp, &pc)) {
        /* The fade starts on any branch; it starts from the line latitude only when the current and the aimed waypoints
           are on the same branch, else from the old line itself (offset 0). */
        int same = b->wp >= 0 && wp_line(b->wp, &pw) && pw.branch == pc.branch;
        b->fade_old = b->line;
        b->fade_off = same ? b->lam_line - (b->state == ST_TRACK ? b->start_off : 0) - line_lat(&pc, b->line) : 0;
        b->fade_w = 1.0f;
        b->fade_rate = rate;
        b->fade_emin = 100.0f;
    }
    b->line = line;
}

static int side_timed(const Bot *b, int line) {
    TrackPoint p;
    float tgt, cur;
    if (!b->aim_ok || !wp_line(b->aim_wp, &p)) return 0;
    tgt = line_lat(&p, line);
    cur = line_lat(&p, b->line);
    if (tgt < cur) return g_ai_clock < b->side_lo;
    if (tgt > cur) return g_ai_clock < b->side_hi;
    return 0;
}

int line_ask(Bot *b, int line, float rate, int forced, float hold) {
    TrackPoint p;
    if (line == b->line) return 1;
    /* The safety car keeps the line its control sets (12, 9 for the lucky dog): its traffic step keeps the lateral
       bounds only (spec_safetycar 3.3.2). */
    if (b == &g_bot[SC_I]) return 0;
    if (g_ai_clock < b->line_until) return 0;
    if (g_lines <= 1 && line != 8 && b->yel != 21 && b->yel != 22 && !sc_is_on() && b != &g_bot[SC_I]) return 0;
    if (!forced) {
        if (g_lines <= 1) {
            if (side_timed(b, line)) return 0;
        } else if ((b->aim_ok && wp_line(b->aim_wp, &p)) || (b->wp >= 0 && wp_line(b->wp, &p))) {
            /* The new line's latitude at the aimed waypoint (by default the last tick's aim) less the car's (the
               step's, 0x5744). */
            float dl = line_lat(&p, line) - car_lat(b, &p);
            int k;
            /* A car alongside (|d| under my length) on that side, nearer than the move: each of the five slots' last
               measure, whatever the slot holds now. */
            for (k = 0; k < 5; k++) {
                if (fabsf(b->sl_d[k]) < veh_of(b)->len && b->sl_y[k] * dl > 0 && fabsf(b->sl_y[k]) < fabsf(dl)) return 0;
            }
        }
    }
    line_request(b, line, rate);
    b->line_until = g_ai_clock + (hold > 0 ? hold : 10.5f - 6.5f * b->aggr);
    return 1;
}

/* Line latitude at the aimed waypoint: the mode's latitude (blended during a line change), the start
   lane, the slow wander outside qualifying, held to the road of that waypoint. A recovery or a retirement
   aims at its own latitude instead. */
/* The car's line at a waypoint as it drives it now: its line with the start-lane offset, blended with the line it is
   leaving by the fade's weight. Nothing moves (line_target steps the fade). */
/* ---------- Autocalibrate AI Mode (spec_petits_systemes 2) ---------- The AIW's learned offsets, one lateral (m) and
   one speed (m/s) offset per waypoint (the base's +8 and +0xC of each point), zero at each AIW read and kept from
   session to session while it stays loaded; the learning flag of the base, dropped only by a successful end or a new
   AIW. g_ai_no_player: a session without the local player's car (the kiosk), which the field's count reads. */
float *g_lrn_lat, *g_lrn_spd;
int g_lrn_n;
unsigned g_lrn_serial;
char g_lrn_written[PATH_CAP + 136]; /* the last file written (test log) */
char g_lrn_read_last[PATH_CAP];     /* the last file read, and the files read since ai_learn_read_take */
int g_lrn_read_n;

static float line_at_wp(const Bot *b, const TrackPoint *p) {
    float l = line_lat(p, line_mode_at(b, p)) + b->start_off;
    if (b->fade_w > 0) l = l * (1.0f - b->fade_w) + (line_lat(p, b->fade_old) + b->fade_off) * b->fade_w;
    return l;
}

static float line_target(Bot *b, int wc) {
    WpG g;
    float lam, lnew;
    if (b->rec != REC_NONE || b->retired == 1) return b->rec_lat;
    if (!wp_geom(wc, &g)) return b->lat;
    lnew = line_lat(&g.p, line_mode_at(b, &g.p));
    lam = lnew;
    if (b->fade_w > 0) {
        float lold = line_lat(&g.p, b->fade_old) + b->fade_off, e, span = fabsf(lold - lnew);
        b->fade_w -= b->fade_rate;
        if (b->fade_w < 0) b->fade_w = 0;
        lam = lnew + (lold - lnew) * b->fade_w;
        e = fabsf(lam - lnew);
        if (e > b->fade_emin) {
            if (span >= 0.1f) {
                b->fade_w = b->fade_emin / span;
                lam = lnew + (lold - lnew) * b->fade_w;
                e = b->fade_emin;
            } else {
                b->fade_w = 0;
                lam = lnew;
                e = 0;
            }
        }
        if (e < b->fade_emin) b->fade_emin = e;
    }
    /* The learned offset of the aimed point (Autocalibrate AI Mode) is not part of this latitude: the lateral law adds
       it after its offset's step, past the road band (aim_steer). */
    if (b->state == ST_TRACK) lam += b->start_off;
    /* The wander: none in qualifying, none while learning. */
    if (b->state == ST_TRACK && !g_race.qualifying && !g_learning && b->wob_per > 0)
        lam += b->wob_amp * sim_sinf(g_ai_clock / b->wob_per) * b->wob_rho;
    if (lam < g.road_lo) lam = g.road_lo;
    if (lam > g.road_hi) lam = g.road_hi;
    return lam;
}

/* Horizontal angle between a waypoint's line direction and the chord to the line point six waypoints on,
   at least 0.02411 rad. */
static float chord_angle6(const Bot *b, int w0) {
    WpG a;
    TrackPoint q;
    float cx, cz, cl, dl, c;
    int k, cur = w0;
    if (!wp_geom(w0, &a) || !(a.len > 0)) return 0.02411f;
    q = a.p;
    for (k = 0; k < 6; k++) {
        int nx = follow_next(b, &q, cur);
        if (nx < 0 || !wp_line(nx, &q)) return 0.02411f;
        cur = nx;
    }
    cx = q.x - a.p.x;
    cz = q.z - a.p.z;
    cl = sqrtf(cx * cx + cz * cz);
    dl = sqrtf(a.dir[0] * a.dir[0] + a.dir[2] * a.dir[2]);
    if (!(cl > 1.0e-3f) || !(dl > 1.0e-3f)) return 0.02411f;
    c = (cx * a.dir[0] + cz * a.dir[2]) / (cl * dl);
    if (c > 1.0f) c = 1.0f;
    if (c < -1.0f) c = -1.0f;
    c = sim_acosf(c);
    return c > 0.02411f ? c : 0.02411f;
}

/* Latitude (centre frame of waypoint g) where the horizontal line from the car's point R along (hx, hz) crosses
   the waypoint's perpendicular through its line point. */
static float ray_lat(const Bot *b, const WpG *g, float hx, float hz) {
    float px = g->perp[0], pz = g->perp[2], pl = sqrtf(px * px + pz * pz), den, num;
    if (!(pl > 1.0e-4f)) return g->p.dry;
    px /= pl;
    pz /= pl;
    den = px * hz - pz * hx;
    num = (b->ref[0] - g->p.x) * hz - (b->ref[2] - g->p.z) * hx;
    if (fabsf(den) < 1.0e-3f) return g->p.dry + (num * den >= 0 ? 50.0f : -50.0f);
    return g->p.dry + num / den;
}

/* Reachable range on a new waypoint (or once the aim has left it): where the headings yaw +- 1.2 k cross
   the aimed waypoint's perpendicular, k = min(chord angle / max(v / reference speed, 0.1), 1.3), widened
   to 2 m around the velocity line. */
static void reach_range(Bot *b, int w0, int wc) {
    AiVeh *const AV = veh_sel(b);
    WpG gc, g0;
    float pace = b->pace_now > 0 ? b->pace_now : 1.0f, prof, r, k, half, l1, l2, tv, fx, fz;
    if (!wp_geom(wc, &gc) || !wp_geom(w0, &g0)) return;
    /* The reference speed: the car's table speed at the point's turning radius (the third pass's radius,
       spec_ai_physics 13) times the pace, 70 at most. */
    (void)AV;
    prof = (g_rad && w0 >= 0 && w0 < g_geo_n) ? table_speed(g_rad[w0] > 0 ? 1.0f / g_rad[w0] : 1.0e6f) * pace : 70.0f;
    if (prof > 70.0f) prof = 70.0f;
    if (prof < 1.0f) prof = 1.0f;
    r = b->speed / prof;
    k = chord_angle6(b, w0) / (r > 0.1f ? r : 0.1f);
    if (k > 1.3f) k = 1.3f;
    half = 1.2f * k;
    l1 = ray_lat(b, &gc, -sim_sinf(b->yaw + half), -sim_cosf(b->yaw + half));
    l2 = ray_lat(b, &gc, -sim_sinf(b->yaw - half), -sim_cosf(b->yaw - half));
    b->r_lo = l1 < l2 ? l1 : l2;
    b->r_hi = l1 < l2 ? l2 : l1;
    /* The velocity line: on the main line and on the track, through the plane of the waypoint normal and
       the velocity; elsewhere the horizontal velocity (the nose under 1 m/s). */
    {
        float nv[3], den;
        nv[0] = g0.p.ny * b->vel[2] - g0.p.nz * b->vel[1];
        nv[1] = g0.p.nz * b->vel[0] - g0.p.nx * b->vel[2];
        nv[2] = g0.p.nx * b->vel[1] - g0.p.ny * b->vel[0];
        den = nv[0] * gc.perp[0] + nv[1] * gc.perp[1] + nv[2] * gc.perp[2];
        if (gc.p.branch == 0 && b->on_track && den > 0.1f) {
            tv = gc.p.dry + ((b->ref[0] - gc.p.x) * nv[0] + (b->ref[1] - gc.p.y) * nv[1] + (b->ref[2] - gc.p.z) * nv[2]) / den;
        } else {
            float vh = sqrtf(b->vel[0] * b->vel[0] + b->vel[2] * b->vel[2]);
            if (vh >= 1.0f) {
                fx = b->vel[0] / vh;
                fz = b->vel[2] / vh;
            } else {
                heading_fwd(b->yaw, &fx, &fz);
            }
            tv = (fabsf(fx) > 1.0e-6f || fabsf(fz) > 1.0e-6f) ? ray_lat(b, &gc, fx, fz) : gc.p.dry;
        }
    }
    b->t_vel = tv;
    if (b->r_lo <= tv - 2.0f) {
        if (b->r_hi < tv + 2.0f) b->r_hi = tv + 2.0f;
    } else {
        b->r_lo = tv - 2.0f;
    }
    b->range_dirty = 0;
}

/* The share of the half road free on each side (called by the waypoint step at each of its steps, before the new
   waypoint's window and the car's latitude are taken: it reads the edges of the last window, the latitude of the last
   measure and the line fade as the last tick left them): from the car's latitude to the window's road edge on that
   side, over half the road between the two edges, at most 1, at least the last step's less 0.05, at least 0; both 1
   while a line change fades in (+0x5AA4). The pack's side-by-side bounds and the overtaking's abandon read it. */
void rho_step(Bot *b) {
    b->rho_tick = g_tick_n;
    if (b->fade_w > 0) {
        b->rho_hi = b->rho_lo = 1.0f;
    } else {
        float h = 0.5f * (b->edge_hi - b->edge_lo), lo = b->lam_car_e - b->edge_lo, hi = b->edge_hi - b->lam_car_e;
        float plo = b->rho_lo - 0.05f, phi = b->rho_hi - 0.05f;
        b->rho_lo = lo < h ? (lo < 0 ? 0 : lo) / h : 1.0f;
        b->rho_hi = hi < h ? (hi < 0 ? 0 : hi) / h : 1.0f;
        if (phi > b->rho_hi) b->rho_hi = phi;
        if (plo > b->rho_lo) b->rho_lo = plo;
        if (b->rho_hi < 0) b->rho_hi = 0;
        if (b->rho_lo < 0) b->rho_lo = 0;
    }
}

/* The waypoint step's part that every reader of the car's place takes from (for every car before every controller): on
   a waypoint set by a placement or a branch change, the passage counted from the line of the waypoint before; then the
   car's latitude (0x5744) and the flag "on the track" (0x5978). Run for every car before the controllers (step_marks)
   and again, without effect, at the head of aim_prepare (a waypoint set since). */
void step_lat(Bot *b) {
    WpG g0;
    if (b->wp < 0 || !wp_geom(b->wp, &g0)) return;
    if (b->pass_w0 != b->wp) {
        /* Set by a placement or a branch change: count from the line of the waypoint before. */
        if (g0.p.prev >= 0) {
            mark_pass(b, g0.p.prev);
        } else {
            memcpy(b->pass_q, b->ref, sizeof(b->pass_q));
            b->pass_len = g0.len;
        }
        b->pass_w0 = b->wp;
        b->new_wp = 1;
        b->step_w = b->wp;
    }
    /* The car's latitude (0x5744) and the flag "on the track" (0x5978), only on a new waypoint or once the aim has left
       the reachable range (spec_steer 3.8 bis): the latitude from the line point of the waypoint the step started from
       (the one just passed), the flag with the new waypoint's road widths + 1 m. Between, both hold. */
    if (b->new_wp || b->range_dirty) {
        TrackPoint ps;
        if (!(b->step_w >= 0 && wp_line(b->step_w, &ps))) ps = g0.p;
        b->lam_car_e = ref_lat(b, &ps) - ps.dry;
        b->on_track = (g0.p.width_l > 0.5f && g0.p.width_r > 0.5f)
                          ? (b->lam_car_e + g0.p.dry > -(g0.p.width_l + 1.0f) && b->lam_car_e + g0.p.dry < g0.p.width_r + 1.0f)
                          : 1;
    }
    b->lam_car = b->lam_car_e + g0.p.dry;
}

/* Before the bounds: the aim slot and waypoint (AIAimSpeedsPerWP plus the distance from the waypoint just
   passed over that waypoint's segment), the line latitude there, where the car is across the road, and on
   a new waypoint the road edges of the window and the reachable range. */
void aim_prepare(Bot *b) {
    WpG g0;
    TrackPoint t;
    float dq[3], geo;
    int cur, k, slot;
    b->aim_ok = 0;
    if (b->wp < 0 || !wp_geom(b->wp, &g0)) return;
    step_lat(b);
    /* Autocalibrate AI Mode: the learning car's step at each new waypoint of the main path, from its latitude off the
       line there. */
    if (b->new_wp && g_learning && b->slot == 1 && g0.p.branch == 0) {
        uint64_t t0 = prof_now();
        lrn_step(b, b->wp, b->lam_car - g0.p.dry, 1, 0);
        g_lrn_us += prof_now() - t0;
        g_lrn_steps++;
    }
    if (b->new_wp) {
        /* Road edges over W0..W(2n), n the last slot, counted from each line point. */
        float elo = -100.0f, ehi = 100.0f, flo = -100.0f, fhi = 100.0f;
        int n2 = 2 * b->aim_slot, ref = g0.p.branch;
        WpG gi = g0;
        /* The obstacle mark ends when the car reaches its waypoint. */
        if (b->ob_at == b->wp + 1) {
            b->ob_at = 0;
            b->ob_lo = 1.0f;
            b->ob_hi = -1.0f;
        }
        /* Only the waypoints on the branch of Wn count (+/-100 m without one). */
        {
            TrackPoint q = g0.p;
            cur = b->wp;
            for (k = 0; k < b->aim_slot; k++) {
                int nx = follow_next(b, &q, cur);
                if (nx < 0 || !wp_line(nx, &q)) break;
                cur = nx;
                ref = q.branch;
            }
        }
        cur = b->wp;
        for (k = 0; k <= n2; k++) {
            if (gi.p.branch == ref) {
                if (gi.road_hi - gi.p.dry < ehi) ehi = gi.road_hi - gi.p.dry;
                if (gi.road_lo - gi.p.dry > elo) elo = gi.road_lo - gi.p.dry;
                if (gi.far_hi - gi.p.dry < fhi) fhi = gi.far_hi - gi.p.dry;
                if (gi.far_lo - gi.p.dry > flo) flo = gi.far_lo - gi.p.dry;
            }
            {
                int nx = follow_next(b, &gi.p, cur);
                if (nx < 0 || !wp_geom(nx, &gi)) break;
                cur = nx;
            }
        }
        /* While a car is alongside on a side, that side's edges 3.5 m in, as they are counted here. The far band is the
           band of the modes that keep only the reachable range (aim_bounds). */
        if (g_ai_clock < b->side_lo) {
            elo += 3.5f;
            flo += 3.5f;
        }
        if (g_ai_clock < b->side_hi) {
            ehi -= 3.5f;
            fhi -= 3.5f;
        }
        b->edge_lo = elo;
        b->edge_hi = ehi;
        b->wfar_lo = flo;
        b->wfar_hi = fhi;
    }
    /* A car the waypoint step did not take this tick (released from its grid slot in this tick's controller): its share
       of the free road from the edges just taken. */
    if (b->rho_tick != g_tick_n) rho_step(b);
    dq[0] = b->ref[0] - b->pass_q[0];
    dq[1] = b->ref[1] - b->pass_q[1];
    dq[2] = b->ref[2] - b->pass_q[2];
    geo = b->pass_len > 0.05f ? sqrtf(dq[0] * dq[0] + dq[1] * dq[1] + dq[2] * dq[2]) / b->pass_len : 0;
    aim_slot(b->form == 25 ? 0.5f * b->speed : b->speed, geo, &slot, &b->aim_frac);
    if (b->stall_aim0) slot = 0;
    cur = b->wp;
    t = g0.p;
    for (k = 0; k < slot; k++) {
        int nx = follow_next(b, &t, cur);
        if (nx < 0 || !wp_line(nx, &t)) break;
        cur = nx;
    }
    b->aim_wp = cur;
    b->aim_slot = slot;
    b->lam_line = line_target(b, cur);
    b->lam_line_e = wp_line(cur, &t) ? b->lam_line - t.dry : b->lam_line;
    if (b->new_wp || b->range_dirty) reach_range(b, b->wp, cur);
    /* The state machine's range (at every tick, after the step's and before the bounds and the aimed latitude read it):
       in the lane (state 9) the line point of the aimed waypoint +- 100 m; on the straight out of the garage (state 11)
       +- 2 m; rejoining the lane after the stall (state 19) the current waypoint's road edges less 1.5 m, counted from
       its line point (+0x90, +0x94). The aimed latitude then seldom leaves it, so the car's latitude and its flag "on
       the track" are measured again only at a new waypoint: out of its garage the car keeps the off-road throttle cap
       of 0.8 for the whole straight, as in the real game's recording 015. The stall's way out (state 10) keeps the
       port's own forced latitude. The states 8 (on the pit branch, before the XPITIN line) and 6 (past the XPITOUT
       line, still on the branch) keep the step's range, as on the track. */
    if (b->state == ST_PIT && b->exit_phase != 10 && !b->lane_out && !lane_state8(b)) {
        float dc = wp_line(cur, &t) ? t.dry : 0;
        if (b->leaving) {
            b->r_lo = dc - 2.0f;
            b->r_hi = dc + 2.0f;
        } else if (b->exit_phase == 19) {
            float lo, hi;
            road_band(&g0.p, &lo, &hi);
            b->r_lo = lo - g0.p.dry + dc;
            b->r_hi = hi - g0.p.dry + dc;
        } else {
            b->r_lo = dc - 100.0f;
            b->r_hi = dc + 100.0f;
        }
    }
    b->new_wp = 0;
    b->aim_ok = 1;
}

void aim_bounds(Bot *b) {
    WpG g0, gi;
    float c0[3], d0, vl, nearw, farw, s, ap, am, bp, bm, lc, lv, dc;
    int k, kmax, cur, same;
    b->lo_b = b->r_lo - 2.0f;
    b->hi_b = b->r_hi + 2.0f;
    b->rmin = b->bmin = -1.0e6f;
    b->rmax = b->bmax = 1.0e6f;
    b->band_lo_e = -1.0e6f;
    b->band_hi_e = 1.0e6f;
    if (b->form == 17 || b->form == 25 || b->yel == 21 || b->yel == 22) {
        /* Rolling formation, approach of the slot, caution queue (the game stops here in these modes): the reachable
           range +/- 2 m alone, the road band 10 m beyond it (12 m below, counted from the bound), the far band the one
           of the last pass over the window or of the last tick that measured its own. */
        TrackPoint pc;
        float dc = 0;
        b->bmin = b->lo_b - 10.0f;
        b->bmax = b->r_hi + 10.0f;
        if (b->aim_ok && wp_line(b->aim_wp, &pc)) {
            b->rmin = b->wfar_lo + pc.dry;
            b->rmax = b->wfar_hi + pc.dry;
            dc = pc.dry;
        }
        b->band_lo_e = b->bmin - dc;
        b->band_hi_e = b->bmax - dc;
        return;
    }
    if (!b->aim_ok || !wp_geom(b->wp, &g0)) return;
    wp_center(&g0.p, c0);
    /* The CG's (the game reads the body's own point, in 3D). */
    d0 = (b->cgw[0] - c0[0]) * g0.dir[0] + (b->cgw[1] - c0[1]) * g0.dir[1] + (b->cgw[2] - c0[2]) * g0.dir[2];
    if (d0 > 25.0f) d0 = 25.0f;
    if (d0 < -25.0f) d0 = -25.0f;
    vl = b->vel[0] * g0.dir[0] + b->vel[1] * g0.dir[1] + b->vel[2] * g0.dir[2];
    if (vl < 10.0f) vl = 10.0f;
    nearw = 0.5f * vl + 10.0f;
    farw = 1.5f * vl + 20.0f;
    kmax = 2 * b->aim_slot + 5;
    if (kmax > 20) kmax = 20;
    gi = g0;
    cur = b->wp;
    {
        float l0 = line_lat(&gi.p, line_mode_at(b, &gi.p));
        ap = gi.far_hi - l0;
        am = gi.far_lo - l0;
        bp = gi.road_hi - l0;
        bm = gi.road_lo - l0;
    }
    s = g0.len + d0;
    for (k = 0; k < kmax; k++) {
        if (k > 0) {
            float li = line_lat(&gi.p, line_mode_at(b, &gi.p));
            if (s > farw) break;
            if (s <= nearw) {
                if (gi.far_hi - li < ap) ap = gi.far_hi - li;
                if (gi.far_lo - li > am) am = gi.far_lo - li;
            }
            if (gi.road_hi - li < bp) bp = gi.road_hi - li;
            if (gi.road_lo - li > bm) bm = gi.road_lo - li;
        }
        s += gi.len;
        {
            int nx = follow_next(b, &gi.p, cur);
            if (nx < 0 || !wp_geom(nx, &gi)) break;
            cur = nx;
        }
    }
    if (bm > 0) bm = 0;
    if (bp < 0) bp = 0;
    {
        TrackPoint pc, p0 = g0.p;
        if (!wp_line(b->aim_wp, &pc)) return;
        lc = line_lat(&pc, line_mode_at(b, &pc));
        same = pc.branch == p0.branch;
        dc = pc.dry;
    }
    b->rmin = am + lc;
    b->rmax = ap + lc;
    b->bmin = bm + lc;
    b->bmax = bp + lc;
    b->band_lo_e = b->bmin - dc;
    b->band_hi_e = b->bmax - dc;
    /* The game keeps this far band where the window's was (the bounds write over the waypoint step's): a mode that
       keeps only the reachable range finds it until the next waypoint. */
    b->wfar_lo = b->rmin - dc;
    b->wfar_hi = b->rmax - dc;
    if (same) {
        raise_lo(b, b->rmin);
        lower_hi(b, b->rmax);
    }
    lv = b->lam_car - g0.p.dry;
    if (!(b->ob_hi > b->ob_lo)) {
        /* No obstacle mark: the road band once the car is within 2 m of the road's edge on its side (the delay before
           it, 0x5AB4, is -1 from the car's reset: always passed; a recovering or retiring car never comes here). */
        if ((lv < 0 && lv + 2.0f > b->edge_lo) || (lv > 0 && lv - 2.0f < b->edge_hi)) {
            raise_lo(b, b->bmin);
            lower_hi(b, b->bmax);
        }
    } else if (b->ob_at > 0 && wp_geom(b->ob_at - 1, &gi)) {
        /* An obstacle mark: past it on the side nearer the car's line there, counted from that line and put back on the
           line it follows now. A side is shut (100 m) when the mark reaches the far edge, or, with no car alongside on
           that side, when 3 m beyond the mark does; a side with a car alongside at the end of the last tick counts 3 m
           farther. */
        float my = line_at_wp(b, &gi.p), lo = b->ob_lo, hi = b->ob_hi, top, bot, dh, dl;
        if (hi > gi.far_hi) top = hi + 100.0f;
        else if (g_ai_clock <= b->side_hi || hi + 3.0f <= gi.far_hi) top = hi;
        else top = hi + 100.0f;
        if (lo < gi.far_lo) bot = lo - 100.0f;
        else if (g_ai_clock <= b->side_lo || !(lo - 3.0f < gi.far_lo)) bot = lo;
        else bot = lo - 100.0f;
        dh = top - my + (b->free_hi ? 0 : 3.0f);
        dl = bot - my - (b->free_lo ? 0 : 3.0f);
        if (fabsf(dh) <= fabsf(dl)) {
            dh += (b->free_hi ? 0 : -3.0f) + (b->free_lo ? 0 : 3.0f);
            raise_lo(b, dh + b->lam_line);
        } else {
            dl += (b->free_lo ? 0 : 3.0f) + (b->free_hi ? 0 : -3.0f);
            lower_hi(b, dl + b->lam_line);
        }
    }
}

/* The aimed latitude of a car that is not retiring: the offsets stepped toward the bounded line and back into the
   road band, never past a car alongside, the learned offset of the aimed waypoint, the formation's bounds. */
static float aim_latitude(Bot *b, const WpG *gc, float lam_l) {
    float lam_a;
    float star = lam_l < b->lo_b ? b->lo_b : (lam_l > b->hi_b ? b->hi_b : lam_l);
    float ostar = star - lam_l, up = 0.025f, down = 0.025f, p, vlo, vhi, x;
    if (b->sigma > 0) up = 0.07f;
    else if (b->sigma < 0) down = 0.07f;
    /* Past an obstacle mark: 0.09 both ways, and the far band alone. */
    if (b->ob_hi > b->ob_lo) up = down = 0.09f;
    if (gc->p.branch != 0) b->off2 = 0;
    {
        float bl = b->bmin, bh = b->bmax;
        if (bh < bl) {
            /* Crossed: both at their middle, as the game writes them back, for the next walk too. */
            bl = bh = 0.5f * (bl + bh);
            b->band_lo_e = b->band_hi_e = bl - gc->p.dry;
        }
        vlo = b->rmin;
        vhi = b->rmax;
        if (b->ob_hi < b->ob_lo) {
            vlo = sim_fmaxf(b->rmin, bl);
            vhi = sim_fminf(b->rmax, bh);
        }
    }
    p = (float)(b->aim_slot + 1) * 0.03f;
    x = lam_l + b->off1 - vhi;
    if (x > 0 && 0.05f * sim_fmaxf(1.0f, x) > p) p = 0.05f * sim_fmaxf(1.0f, x);
    x = vlo - (lam_l + b->off1);
    if (x > 0 && 0.05f * sim_fmaxf(1.0f, x) > p) p = 0.05f * sim_fmaxf(1.0f, x);
    x = lam_l + b->off2 - vhi;
    if (x > 0) {
        if (0.05f * sim_fmaxf(1.0f, x) > p) p = 0.05f * sim_fmaxf(1.0f, x);
        b->off2 -= 0.05f * sim_fmaxf(1.0f, x);
    }
    x = vlo - (lam_l + b->off2);
    if (x > 0) {
        if (0.05f * sim_fmaxf(1.0f, x) > p) p = 0.05f * sim_fmaxf(1.0f, x);
        b->off2 += 0.05f * sim_fmaxf(1.0f, x);
    }
    /* Alongside: pushed toward the held side by at least 0.075 per metre. */
    if (g_ai_clock < b->side_lo && lam_l + b->off2 < b->lo_b) {
        float gap = b->lo_b - (lam_l + b->off2);
        up = sim_fmaxf(0.075f * sim_fmaxf(1.0f, gap), p);
        b->off2 += 0.25f * gap;
    }
    if (g_ai_clock < b->side_hi && lam_l + b->off2 > b->hi_b) {
        float gap = lam_l + b->off2 - b->hi_b;
        down = sim_fmaxf(0.075f * sim_fmaxf(1.0f, gap), p);
        b->off2 -= 0.25f * gap;
    }
    if (lam_l + b->off1 < vlo) {
        b->off1 += p;
    } else if (lam_l + b->off1 > vhi) {
        b->off1 -= p;
    } else {
        float st = ostar - b->off1;
        if (st > up) st = up;
        if (st < -down) st = -down;
        b->off1 += st;
    }
    /* Alongside: never aim past the car beside. */
    if (b->off1 > b->o1_hi) b->off1 = b->o1_hi;
    if (b->off1 < b->o1_lo) b->off1 = b->o1_lo;
    {
        /* The learned offset of the aimed waypoint (Autocalibrate AI Mode: the AIW's while learning, else its
           <scene>.ini; 0 without either), on the dry line and the main path: added to the line's latitude once the
           offset has stepped, outside the road band and the tick's bounds, and kept in it until the next tick's (as
           the game's steering does). */
        float lo = lrn_lat_at(b, b->aim_wp, &gc->p);
        if (lo != 0) {
            lam_l += lo;
            b->lam_line = lam_l;
        }
    }
    lam_a = lam_l + b->off1;
    if (lam_a < b->rmin) lam_a += 0.1f;
    else if (lam_a > b->rmax) lam_a -= 0.1f;
    /* Rolling formation, 24 and the slot's approach (spec_steer 3.6 point 10): the aim held to the tick's bounds,
       the reachable range +- 2 m. A car of a rolling start from the pit lane keeps its file's line out of the lane
       (event 5, leaves states 17 and 20 alone): without this the aim jumped onto the file's line, 5 m aside at
       Orchard_Lake_Oval's exit, and the car steered half a radian at 22 m/s. */
    if (b->form == 17 || b->form == 24 || b->form == 25) {
        if (lam_a > b->hi_b) lam_a = b->hi_b;
        else if (lam_a < b->lo_b) lam_a = b->lo_b;
    }
    return lam_a;
}

/* Lateral law and steering, once per tick of 1/40 s. Aimed latitude = line latitude at the aimed waypoint + an offset.
   Only the offset moves at a limited rate: toward the bounded line by 0.025 m per tick (0.07 toward a pass in
   progress), back into the road band by (slot + 1) x 0.03 (at least 0.05 per metre outside). The aimed point slides
   along the line from the aimed waypoint by the slot fraction, the latitude added across. Steering: on the main line,
   on the track, with the nose along the waypoint, the angle between the line of the nose (from the car's point R, its
   front) and the aimed point, measured where the nose line crosses the aimed waypoint's perpendicular, over 0.98 x
   lock; otherwise the plain angle from the nose to the point over the lock. */
void aim_steer(Bot *b, PhysInput *in) {
    AiVeh *const AV = veh_sel(b);
    WpG gc;
    float lam_l, lam_a, A[3], T[3], d[3], h[3], u[3], n[3], den, steer = 0;
    int mode;
    in->steer = 0;
    if (!b->aim_ok || !wp_geom(b->aim_wp, &gc)) return;
    if (!b->lat_set) {
        b->off1 = b->off2 = 0;
        b->lat_set = 1;
    }
    lam_l = b->lam_line;
    if (b->retired == 1) {
        lam_a = lam_l;
    } else {
        lam_a = aim_latitude(b, &gc, lam_l);
    }
    if (b->force_on) lam_a = b->force_lat;
    if (g_ai_clock < b->shove_until && b->rec == REC_NONE) {
        /* The corner indicator K of this tick's braking walk (+0x3ED8: minus the points' line curvatures, summed while
           under 0.25; spec_erreurs 3, window 0): 1.5 m against its sign. */
        double k = b->bend_all;
        if (fabs(k) > 0.01) lam_a -= k > 0 ? 1.5f : -1.5f;
    }
    b->lat = lam_a;
    b->lat_e = lam_a - gc.p.dry;
    if (lam_a >= b->r_hi || lam_a <= b->r_lo) b->range_dirty = 1;

    /* Aimed point. */
    mode = line_mode_at(b, &gc.p);
    d[0] = gc.dir[0];
    d[1] = gc.dir[1];
    d[2] = gc.dir[2];
    if (mode != 8) {
        float a[3], e[3], m;
        TrackPoint nx;
        if (gc.p.next >= 0 && wp_line(gc.p.next, &nx) && at_lat(b->aim_wp, gc.p.in_lat, a) && at_lat(gc.p.next, nx.in_lat, e)) {
            e[0] -= a[0];
            e[1] -= a[1];
            e[2] -= a[2];
            m = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
            if (m > 1.0e-4f) {
                d[0] = e[0] / m;
                d[1] = e[1] / m;
                d[2] = e[2] / m;
            }
        }
    }
    A[0] = gc.p.x + d[0] * gc.len * b->aim_frac;
    A[1] = gc.p.y + d[1] * gc.len * b->aim_frac;
    A[2] = gc.p.z + d[2] * gc.len * b->aim_frac;
    T[0] = A[0] + gc.perp[0] * (lam_a - gc.p.dry);
    T[1] = A[1] + gc.perp[1] * (lam_a - gc.p.dry);
    T[2] = A[2] + gc.perp[2] * (lam_a - gc.p.dry);
    if (!(AV->lock > 0.05f)) return;

    /* The heading of the waypoint step (+0x5854..+0x585C): (-sin yaw, sin pitch, -cos yaw), the yaw and the pitch the
       AI's body extracts from its matrix after each pass (pitch -asin of the nose's height, yaw the angle of the nose's
       horizontal part). Its horizontal part is a unit vector whatever the pitch; it is not the nose normalised in
       3D. */
    h[0] = -sim_sinf(b->yaw);
    h[1] = -b->rot[7];
    h[2] = -sim_cosf(b->yaw);
    u[0] = 0;
    u[1] = 1.0f;
    u[2] = 0;
    {
        TrackPoint w0, wp;
        if (wp_line(b->wp, &w0) && w0.prev >= 0 && wp_line(w0.prev, &wp)) {
            u[0] = wp.nx;
            u[1] = wp.ny;
            u[2] = wp.nz;
        }
    }
    n[0] = u[1] * h[2] - u[2] * h[1];
    n[1] = u[2] * h[0] - u[0] * h[2];
    n[2] = u[0] * h[1] - u[1] * h[0];
    den = n[0] * gc.perp[0] + n[1] * gc.perp[1] + n[2] * gc.perp[2];
    if (gc.p.branch == 0 && b->on_track && den > 0.1f) {
        float t = ((b->ref[0] - A[0]) * n[0] + (b->ref[1] - A[1]) * n[1] + (b->ref[2] - A[2]) * n[2]) / den;
        float X[3], D;
        X[0] = A[0] + gc.perp[0] * t - b->ref[0];
        X[1] = A[1] + gc.perp[1] * t - b->ref[1];
        X[2] = A[2] + gc.perp[2] * t - b->ref[2];
        D = sqrtf(X[0] * X[0] + X[1] * X[1] + X[2] * X[2]);
        steer = sim_atan2f((lam_a - gc.p.dry) - t, D) / (0.98f * AV->lock);
    } else {
        float dx = T[0] - b->ref[0], dz = T[2] - b->ref[2], r = sqrtf(dx * dx + dz * dz), c;
        if (r > 1.0e-4f) {
            c = (h[0] * dx + h[2] * dz) / r;
            if (c < 1.0f) {
                float ang = sim_acosf(c < -1.0f ? -1.0f : c);
                if (h[0] * dz - h[2] * dx > 0) ang = -ang;
                steer = ang / AV->lock;
            }
        }
    }
    if (steer != steer) steer = 0;
    if (steer > 1.0f) steer = 1.0f;
    if (steer < -1.0f) steer = -1.0f;
    in->steer = steer;
}

/* Line curvature array of a line mode: dry, inside (6, 7, 12) or outside (9, 10). */
int line_side(int line) {
    if (line == 6 || line == 7 || line == 12) return 1;
    if (line == 9 || line == 10) return 2;
    return 0;
}

/* The lateral curvature's line of the braking walk's next points (which steps the walk to the next point): the dry line
   for the mode 8, the outside for 9 and 10, the inside for any other mode. The walk's first point reads its own
   (line_side: the dry line for a mode other than 6, 7, 9, 10 and 12). The two differ only for a mode the port never
   sets (11, or an AIW's pit lane path other than 6 to 10). */
int line_side_next(int line) {
    if (line == 8) return 0;
    if (line == 9 || line == 10) return 2;
    return 1;
}

/* Line curvature at a waypoint: the mean of the point and its two neighbours. */
float kap_avg(int i, int side) {
    TrackPoint p;
    float k;
    int n = 1;
    if (i < 0 || i >= g_geo_n) return 0;
    k = g_kap[side][i];
    if (wp_line(i, &p)) {
        if (p.prev >= 0 && p.prev < g_geo_n) {
            k += g_kap[side][p.prev];
            n++;
        }
        if (p.next >= 0 && p.next < g_geo_n) {
            k += g_kap[side][p.next];
            n++;
        }
    }
    return k / (float)n;
}

/* The lane's limit on: the game's state 9, its line speed Vp lowering B, the controller's only. A car from the track
   has it past the XPITIN line (lane_entry); one out of its garage or its stall once it is back on the lane's line
   (states 11, 10 and 19 have none); none past the XPITOUT line (lane_out, event 5: line speed 500). The braking walk
   never reads the line speed: its only lane speed is the wp_wpse point's. */
int pit_limited(const Bot *b) {
    return g_pit_ms > 0 && b->state == ST_PIT && !b->leaving && !b->exit_phase && !b->lane_out && (b->outbound || b->lane_entry);
}

/* The game's state 8 on the pit branch: a car come from the track, in the lane (the port's ST_PIT from the branch's
   first waypoint), its XPITIN line not crossed yet (the state holds until the event 4 of that line). The safety car
   never crosses the lane's lines (the line events run for the field's slots): in the lane it stays in this state. */
int lane_state8(const Bot *b) {
    return b->state == ST_PIT && !b->outbound && !b->lane_entry && !b->to_box;
}

/* The game's state 8 (not the caution's 14): to the pits on the track, or on the pit branch before XPITIN. */
int bot_state8(const Bot *b) {
    return b->want_pit && b->yel != 14 && (b->state == ST_TRACK || lane_state8(b));
}

/* The game's +0x5880 (the side-by-side release beyond the other's length, and the follow margin with phi): 4 - a, or 4
   since the car's state 8 ran on the track (relax4). */
float relax_of(const Bot *b) {
    return b->relax4 ? 4.0f : 4.0f - b->aggr;
}
