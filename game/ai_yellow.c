/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The caution (spec_drapeaux): the files' fixes, the yellow's join and split, the frozen order, the yellow's tick,
   the queue's view, the lucky dog, the incidents and the blue flag. */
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

/* ---- Full-course yellow (spec_drapeaux 3.4, spec_safetycar 3.2.3 and 3.5, spec_tick 3.3 and 4.3, spec_stands 3.5) ----
   race.c runs the caution cycle on what this block reports: 0 none, 1 pending, 2 pits closed (closed to the player with
   ClosePits; the AI asks for no stop in it either way), 3 pits open to the lead lap, 4 open, 5 last lap, 6 restart.
   Each car joins the queue (status 10) at a crossing of the timing line once the caution is out and once it has run (a
   lap, or sector 1 seen), in state 1 only when no car with more laps is still out of it: in the order of the race. Its
   queue counter then counts only its crossings made in the queue; each crossing of the safety car from sector 2 takes
   one off everyone's, so the positions n L + s stay continuous. The single file is the game's second file (file 1
   here): state 21, the outside line 9. At a double-file restart (state 5, DoubleFileRestarts) the lead-lap cars stay
   there and the cars a lap down go to the first file (state 22, the inside line 7). A car in the pits leaves the queue;
   back out of the lane under the caution it goes to the tail without status 10 (counter -1 when it comes out 200 m ahead
   of the safety car), which it takes at its next line. At the green (6) the leader races at once and the rest keep
   their file to the line (mode 7); the cycle ends once the safety car is in and the car that led the queue crossed. */
static int ent_flaps(int e) {
    return e == FORM_PLAYER ? g_fpl.flaps : g_bot[e].flaps;
}

/* Ranks and followed cars of a file after a change: each follows the one before it, the head the leader. */
static void file_fix(int f) {
    int k;
    for (k = 0; k < g_file_n[f]; k++) {
        int e = g_file[f][k], fol = k > 0 ? g_file[f][k - 1] : -2;
        if (e == FORM_PLAYER) {
            g_fpl.file = f;
            g_fpl.rank = k;
            g_fpl.follow = fol;
        } else {
            g_bot[e].ffile = f;
            g_bot[e].frank = k;
            g_bot[e].follow = fol;
        }
    }
}

static void file_drop(int e) {
    int f, k, j;
    for (f = 0; f < 2; f++) {
        for (k = 0; k < g_file_n[f]; k++) {
            if (g_file[f][k] != e) continue;
            for (j = k; j + 1 < g_file_n[f]; j++) g_file[f][j] = g_file[f][j + 1];
            g_file_n[f]--;
            file_fix(f);
            break;
        }
    }
    if (e == FORM_PLAYER) g_fpl.on = 0;
    else if (e >= 0 && e < g_count) g_bot[e].yq = 0;
}

/* ~Queue Places Kept: a car out of the pits under the caution moved up its file from the tail to its place on the
   track, behind the last car of the file whose place is ahead of its own. At the tail, the cars of the queue it came
   out ahead of take it for a car they lap (spec_peloton 4.13: the state 22, overtaking at 0.8 Vf at least) and pass
   it, and the cars beside it with them. */
static void file_place(int e) {
    int f, k, j;
    float x = ent_x(e);
    for (f = 0; f < 2; f++) {
        for (k = 0; k < g_file_n[f]; k++) {
            if (g_file[f][k] != e) continue;
            for (j = k; j > 0 && ent_x(g_file[f][j - 1]) < x; j--) g_file[f][j] = g_file[f][j - 1];
            g_file[f][j] = e;
            file_fix(f);
            return;
        }
    }
}

static int in_file(int e) {
    int f, k;
    for (f = 0; f < 2; f++) {
        for (k = 0; k < g_file_n[f]; k++) {
            if (g_file[f][k] == e) return 1;
        }
    }
    return 0;
}

/* To the tail of the queue (spec_safetycar 3.2.3): the second file (file 1), or after a double-file split the second
   file for a car on the leader's lap (at most one behind) and the first for the rest. status10: it takes the yellow now
   (t*: 2 s with every car marking its waypoint at its own speed). */
static int ent_laps(int e);
static int leader_e(void);
static void frz_file(void);
static void yel_join(int e, double clock, int status10) {
    int f = 1;
    if (g_file_n[0] + g_file_n[1] == 0) g_ts = clock;
    if (g_ydouble) {
        int lead = leader_e();
        if (ent_laps(e) < ent_laps(lead) - 1) f = 0;
    }
    if (!in_file(e) && g_file_n[f] < GAME_FIELD_MAX) {
        g_file[f][g_file_n[f]++] = e;
        file_fix(f);
        /* The single file in the frozen order while there is one. */
        if (f == 1 && !g_ydouble) frz_file();
    }
    if (e == FORM_PLAYER) {
        g_fpl.on = 1;
        if (status10) g_pl_ystat = 10;
    } else {
        Bot *b = &g_bot[e];
        b->yq = 1;
        if (status10) b->ystat = 10;
        b->yel = b->ffile == 1 ? 21 : 22;
        b->yfail = 0;
        b->fout = 2.0f * g_vf;
        b->fboost = 0;
        b->keep_file = 0;
    }
    if (status10 && g_ai_yel.state >= 1 && g_ai_yel.state != 6) g_tstar = CLK24(clock + 2.0f);
}

/* The leader of the race: the AI car placed first, else the player. */
static int leader_e(void) {
    int i;
    for (i = 0; i < g_count; i++) {
        if (g_place[i] == 1) return i;
    }
    return FORM_PLAYER;
}

static int ent_laps(int e) {
    if (e == FORM_PLAYER) return g_ai_yel.player_laps;
    return e >= 0 && e < g_count ? g_bot[e].laps : 0;
}

/* A double-file restart (state 5): the queue is split on laps - queue counter; the cars with the highest value (the
   leader's lap) stay in the second file (outside, 21), the others go to the first (inside, 22). */
static void yel_split(void) {
    int all[g_file_n[0] + g_file_n[1] + 1], n = 0, k, best = -1000000;
    for (k = 0; k < g_file_n[1]; k++) all[n++] = g_file[1][k];
    for (k = 0; k < g_file_n[0]; k++) all[n++] = g_file[0][k];
    for (k = 0; k < n; k++) {
        int v = ent_laps(all[k]) - ent_flaps(all[k]);
        if (v > best) best = v;
    }
    g_file_n[0] = g_file_n[1] = 0;
    for (k = 0; k < n; k++) {
        int f = ent_laps(all[k]) - ent_flaps(all[k]) >= best ? 1 : 0;
        if (g_file_n[f] < GAME_FIELD_MAX) g_file[f][g_file_n[f]++] = all[k];
    }
    file_fix(0);
    file_fix(1);
    for (k = 0; k < n; k++) {
        if (all[k] != FORM_PLAYER && all[k] >= 0 && all[k] < g_count) g_bot[all[k]].yel = g_bot[all[k]].ffile == 1 ? 21 : 22;
    }
    g_ts = g_ai_clock;
}
void yel_pit_decision(Bot *b) {
    AiVeh *const AV = veh_sel(b);
    int f, R, T;
    if (b->want_pit || b->to_box || b->state != ST_TRACK || b->retired) return;
    if (b->finished || b->mech == 1) {
        b->want_pit = 1;
    } else {
        /* Tyres: the four wear grips average under 0.815 (with a PitWindow: half the window gone). */
        float avg = 0.25f * (b->wg[0] + b->wg[1] + b->wg[2] + b->wg[3]);
        f = fuel_laps(b->fuel);
        R = session_laps() - b->laps;
        T = fuel_laps(AV->cap);
        if (T < 1) T = 1;
        if (b->window > 0 ? b->laps - b->n0 >= b->window / 2 - 1 : avg < 0.815f) b->want_pit = 1;
        else if (g_race.race && f < R && ((R - f + 1) / T > (R - f) / T || f < 2)) b->want_pit = 1;
        else if (f < R && (float)R < AV->cap * AV->k - 0.2f) b->want_pit = 1;
    }
    /* The game has no queue of the pit here: at a caution's opening every car of a pit may ask at once. The port's
       choice holds the second one a lap (stall_wait_lap). */
    stall_wait_lap(b, fuel_laps(b->fuel));
    if (b->want_pit && b->ystat == 10) b->yel = 14;
}

/* A full-width mark on the car's own waypoint, at its speed: nobody plans to go faster there. */
void post_full(const Bot *b, int self, float hold) {
    int k = b->wp;
    float v = b->speed > 0 ? b->speed : 0;
    if (g_mk_n <= 0 || k < 0 || k >= g_mk_n || !mark_open(k)) return;
    if (g_mk_until[k] >= g_clock_s && v > g_mk_v[k]) return;
    g_mk_lo[k] = 1.0f;
    g_mk_hi[k] = -1.0f;
    g_mk_v[k] = v;
    g_mk_who[k] = self;
    if (g_mk_until[k] < g_clock_s + hold) g_mk_until[k] = g_clock_s + hold;
    g_mk_gen++;
}

/* The pits' reference of the caution cycle: the safety car's lap distance against X - 100 m. X is a float of the game
   that nothing writes (spec_ai_physics 9): 0, the timing line. The game folds a lap distance above X - 70 m back by a
   lap: the car is "at the reference" in the last 100 m of its lap; when it was released (or state 2 began) inside the
   window min(max(200, AIRaceTimeMid x Vf x 1.25), 0.6 L) before X - 100, one more caution lap is needed. */
static float sc_ref(void) {
    return 0.0f - 100.0f;
}

static float ref_wrap(float s, float r) {
    float L = lap_len();
    if (s > r + 30.0f) return s - L;
    if (r - (L - 30.0f) > s) return s + L;
    return s;
}

static int sc_at_ref(void) {
    Bot *b = sc_bot();
    float r = sc_ref(), s;
    int sec;
    if (!g_lead.shown || b->wp < 0) return 0;
    s = ref_wrap(bot_lap_s(b, &sec), r);
    return r < s;
}

static int sc_ref_extra(void) {
    float r = sc_ref(), L = lap_len(), w = track_gdb_value("AIRaceTimeMid", 0) * g_ai_yel.vf * 1.25f, s0;
    /* AIRaceTimeMid: a GDB key, in no installed GDB. */
    if (!(w >= 200.0f)) w = 200.0f;
    if (w > 0.6f * L) w = 0.6f * L;
    s0 = ref_wrap(g_lead.s0, r);
    return r - w < s0;
}

/* The count of a crossing of the timing line by a car of the field or the player (spec_safetycar 3.5.1): the queue
   counter up a crossing. From state 1 to 5 of the caution the queue counter keeps only the crossings made in the queue
   (status 10): a car outside it gets its +1 back whether it joins at this crossing or not (spec_classement). */
static void line_count(int e, int *qn, int *ys, double clock) {
    int st = g_ai_yel.state, ran, eligible;
    Bot *b = e == FORM_PLAYER ? 0 : &g_bot[e];
    (*qn)++;
    if (*ys == 9) *ys = 0;
    if (e == g_restart_head) g_restart_crossed = 1;
    if (b && b->lucky) b->lucky = 0;
    if (!g_yel_track) return;
    if (st == 0 || st == 6) {
        if (*ys == 10) *ys = 0;
        return;
    }
    if (st < 1 || st > 5) return;
    ran = b ? (b->laps > 0 || (b->s1 & 1)) : (g_ai_yel.player_laps > 0 || g_fpl.tsec >= 1 || g_fpl.ran);
    eligible = b ? (b->state == ST_TRACK && !b->retired && !b->finished && !b->lucky) : (g_player_on && !g_ai_yel.player_out);
    if (*ys != 10) {
        /* ~Queue Places Kept: a car already in the file (out of the pits under the caution, its counter set then from
           the safety car's) keeps this crossing. The game takes it back as any other car's: the car then reads the car
           it follows a lap farther and runs at 2 Vf through the queue (Mills_Long, F1 2000: past 6 cars at 53 to
           69 m/s). */
        if (!(port_on(PORT_QUEUE_PLACES_KEPT) && in_file(e))) (*qn)--;
        if (!ran || !eligible) return;
        if (st == 1) {
            int i, mine = ent_laps(e);
            for (i = 0; i < g_count; i++) {
                const Bot *o = &g_bot[i];
                if (i != e && o->car && o->ystat != 10 && !o->retired && !o->finished && o->state != ST_GARAGE && o->laps > mine) return;
            }
            if (e != FORM_PLAYER && g_player_on && g_pl_ystat != 10 && g_ai_yel.player_laps > mine) return;
        }
        yel_join(e, clock, 1);
    } else if (eligible && !in_file(e)) {
        yel_join(e, clock, 1);
    }
}

/* A car's place in the queues (counter x L + its lap distance) again after its counter changed: the game reads it
   from both when it needs it (spec_safetycar 3.5.3); the port keeps it, and the cars that read it before the car's
   next step would take it a lap off (its followers' file law at the floor for a tick, then 2 s to climb back). */
static void place_again(int e) {
    if (e == FORM_PLAYER) g_fpl.x = (float)g_fpl.flaps * lap_len() + g_fpl.prog;
    else g_bot[e].fx = (float)g_bot[e].flaps * lap_len() + g_bot[e].fprog;
}

/* A crossing of the timing line by a car of the field or the player: its count, then its place in the queues. */
void line_event(int e, double clock) {
    int *qn = e == FORM_PLAYER ? &g_fpl.flaps : &g_bot[e].flaps;
    int *ys = e == FORM_PLAYER ? &g_pl_ystat : &g_bot[e].ystat;
    line_count(e, qn, ys, clock);
    place_again(e);
}

/* ---- The frozen order (FreezeOrder) and Adjust Frozen Order (spec_drapeaux_joueur 3.14) ---- At the caution's state 1
   with FreezeOrder, every car on the track in its physical order (raw lap distance, from the leader on, as a ring),
   each with its frozen position x0 = laps L + s; a car gone or in the pit lane leaves it; it is emptied when the pits
   open (2 -> 3 or 4). At each insertion in the single file, the file is rebuilt in that order (the other cars after it,
   in their order) and a car whose lap relation with the frozen leader of the file differs from the frozen one gets +-1
   on its queue counter. */
typedef struct Frozen {
    int e;
    double x0;
} Frozen;
static Frozen *g_frz;
static int g_frz_n, g_frz_cap;

static double ent_xabs(int e) {
    float prog = e == FORM_PLAYER ? g_fpl.prog : g_bot[e].fprog;
    return (double)ent_laps(e) * (double)lap_len() + (double)prog;
}

static float ent_raw(int e) {
    if (e == FORM_PLAYER) {
        int w = nearest_branch(g_pl_tx[0], g_pl_tx[2], -1);
        return w >= 0 ? lap_s(w, g_pl_tx, 0) : 0;
    }
    return g_bot[e].wp >= 0 ? bot_lap_s(&g_bot[e], 0) : 0;
}

static int frz_on_track(int e) {
    TrackPoint p;
    if (e == FORM_PLAYER) return g_player_on && !g_ai_yel.player_out;
    if (e < 0 || e >= g_count) return 0;
    if (!g_bot[e].car || g_bot[e].state != ST_TRACK || g_bot[e].retired || g_bot[e].finished) return 0;
    return !(g_bot[e].wp >= 0 && wp_line(g_bot[e].wp, &p) && p.branch != 0);
}

static void frz_build(void) {
    int n = 0, i, j, lead = leader_e(), start = 0;
    Frozen tmp;
    float key[g_count + 1];
    if (g_frz_cap < g_count + 1) {
        g_frz_cap = g_count + 1;
        g_frz = xrealloc(g_frz, sizeof(Frozen) * (size_t)g_frz_cap);
    }
    for (i = 0; i < g_count; i++)
        if (frz_on_track(i)) g_frz[n++].e = i;
    if (frz_on_track(FORM_PLAYER)) g_frz[n++].e = FORM_PLAYER;
    for (i = 0; i < n; i++) {
        key[i] = ent_raw(g_frz[i].e);
        g_frz[i].x0 = ent_xabs(g_frz[i].e);
    }
    /* Physical order: the raw lap distance down (an insertion sort keeps equal keys in their order). */
    for (i = 1; i < n; i++) {
        float k = key[i];
        tmp = g_frz[i];
        for (j = i - 1; j >= 0 && key[j] < k; j--) {
            key[j + 1] = key[j];
            g_frz[j + 1] = g_frz[j];
        }
        key[j + 1] = k;
        g_frz[j + 1] = tmp;
    }
    /* The ring from the leader. */
    for (i = 0; i < n; i++)
        if (g_frz[i].e == lead) start = i;
    for (j = 0; j < start; j++) {
        tmp = g_frz[0];
        for (i = 0; i + 1 < n; i++) g_frz[i] = g_frz[i + 1];
        g_frz[n - 1] = tmp;
    }
    g_frz_n = n;
}

static void frz_upkeep(void) {
    int i, j = 0;
    for (i = 0; i < g_frz_n; i++)
        if (frz_on_track(g_frz[i].e)) g_frz[j++] = g_frz[i];
    g_frz_n = j;
}

static int frz_index(int e) {
    int i;
    for (i = 0; i < g_frz_n; i++)
        if (g_frz[i].e == e) return i;
    return -1;
}

/* The single file rebuilt in the frozen order, the counters corrected. */
static void frz_file(void) {
    int n = g_file_n[1], old[n + 1], k, i, lead = -1, m = 0;
    double best = -1.0e300;
    float L = lap_len();
    if (g_frz_n <= 0 || n <= 0) return;
    memcpy(old, g_file[1], sizeof(int) * (size_t)n);
    for (i = 0; i < g_frz_n; i++) {
        for (k = 0; k < n && old[k] != g_frz[i].e; k++) {
        }
        if (k < n && g_frz[i].x0 > best) {
            best = g_frz[i].x0;
            lead = i;
        }
    }
    for (i = 0; i < g_frz_n; i++) {
        int e = g_frz[i].e;
        for (k = 0; k < n && old[k] != e; k++) {
        }
        if (k >= n) continue;
        g_file[1][m++] = e;
        if (lead >= 0 && i != lead) {
            int le = g_frz[lead].e, want, have;
            have = ent_laps(le) + ent_flaps(e) - ent_flaps(le) - ent_laps(e);
            want = (int)floor((g_frz[lead].x0 - g_frz[i].x0) / (double)(L > 1.0f ? L : 1.0f));
            if (want != have) {
                int d = want - have;
                if (d > 1) d = 1;
                if (d < -1) d = -1;
                if (e == FORM_PLAYER) g_fpl.flaps += d;
                else g_bot[e].flaps += d;
                place_again(e);
            }
        }
    }
    for (k = 0; k < n; k++)
        if (frz_index(old[k]) < 0) g_file[1][m++] = old[k];
    g_file_n[1] = m;
    file_fix(1);
}

void ai_frozen_adjust(int who) {
    int e = who < 0 ? FORM_PLAYER : who, k, left;
    double x, L = (double)lap_len();
    if (g_frz_n <= 0 || (e != FORM_PLAYER && (e >= g_count || g_bot[e].ystat == 10)) || (e == FORM_PLAYER && g_pl_ystat == 10)) return;
    k = frz_index(e);
    if (k < 0 || g_frz_n < 2) return;
    x = ent_xabs(e);
    for (left = g_frz_n; left > 1; left--) {
        int kb = (k + 1) % g_frz_n, kc = (kb + 1) % g_frz_n;
        Frozen *E = &g_frz[k], *B = &g_frz[kb], t;
        double a, c, m, r, i0;
        if (floor((ent_xabs(B->e) - x) / L) <= floor((B->x0 - E->x0) / L)) break;
        /* Back to the middle of B's and the next one's frozen places, modulo the lap. */
        a = B->x0;
        while (a < 0) a += L;
        a = fmod(a, L);
        c = g_frz[kc].x0;
        while (c < 0) c += L;
        c = fmod(c, L);
        if (a < c) c -= L;
        m = (a + c) * 0.5;
        while (m < 0) m += L;
        for (i0 = E->x0; i0 < 0; i0 += L) {
        }
        r = fmod(i0, L);
        E->x0 += m - r;
        if (m > r) E->x0 -= L;
        /* Its place swapped with B's in the ring; the leader's end of the list kept as the game does. */
        if (k != 0 || B->x0 >= g_frz[0].x0) {
            if (k == g_frz_n - 1) {
                for (k = k - 1; k > kb; k--) {
                    t = g_frz[k];
                    g_frz[k] = g_frz[k + 1];
                    g_frz[k + 1] = t;
                }
                k = kb + 1;
            } else {
                t = *E;
                *E = *B;
                *B = t;
                k = kb;
            }
        } else {
            int j;
            for (j = kb; j < g_frz_n - 1; j++) {
                t = g_frz[j];
                g_frz[j] = g_frz[j + 1];
                g_frz[j + 1] = t;
            }
        }
    }
}

/* A crossing of the line by the safety car from sector 2, under a caution or in the formation: one more caution lap,
   one off everyone's counter (its own stays). */
void sc_line_event(void) {
    int i;
    if (!(g_ai_yel.state > 0 || g_form)) return;
    g_lead.ylaps++;
    for (i = 0; i < g_count; i++) {
        g_bot[i].flaps--;
        g_bot[i].fx -= lap_len();
    }
    g_fpl.flaps--;
    g_fpl.x -= lap_len();
}

/* The caution as race.c moves it: begin, splits, the green, the end. */
static void yel_change(int from, int to, double clock) {
    int i;
    if (from == 0 && to >= 1) {
        /* Caution out: queue counters from 0, the safety car's caution laps from 0 and its sector 1. */
        g_file_n[0] = g_file_n[1] = 0;
        g_ydouble = 0;
        g_tstar = -1.0f;
        g_restart_head = -3;
        g_restart_crossed = 0;
        g_vf = g_ai_yel.vf > 1.0f ? g_ai_yel.vf : game_kph_ms(80.0f);
        g_vp_form = g_ai_yel.vp > 1.0f ? g_ai_yel.vp : game_kph_ms(80.0f);
        g_roll_d = 50.0f + 50.0f * unit_rand();
        g_follow_t = clock;
        g_fpl.on = 0;
        g_fpl.flaps = 0;
        g_pl_ystat = 0;
        for (i = 0; i < g_count; i++) {
            Bot *b = &g_bot[i];
            b->ystat = 0;
            b->yel = 0;
            b->yq = 0;
            b->flaps = 0;
            b->yst_prev = b->state;
        }
        if (!g_lead.shown && !g_sc_remote) sc_park_home();
        g_lead.ylaps = 0;
        sc_bot()->tsec = 1;
        /* Its counter at 0 as every car's (spec_safetycar 3.5.1); only ~Safety Car Pickup moves it (sc_lap_seam). */
        sc_bot()->flaps = 0;
        g_yel_track = 1;
        /* FreezeOrder: the frozen order of the track (state 1). */
        g_frz_n = 0;
        if (g_ai_yel.freeze) frz_build();
    }
    if ((to == 3 || to == 4 || to == 0) && from >= 1 && from <= 2) g_frz_n = 0;
    if (to == 2 && from != 2 && g_lead.on) {
        int sec;
        g_lead.s0 = bot_lap_s(sc_bot(), &sec);
    }
    if ((to == 3 || to == 4) && from != 3 && from != 4) {
        /* Pits open: every car decides at once. */
        for (i = 0; i < g_count; i++) yel_pit_decision(&g_bot[i]);
    }
    if (to == 5 && from != 5) {
        /* Last lap: the safety car goes in at the end of it; a double-file restart splits the queue. */
        if (!g_sc_remote) g_lead.want_pit = 1;
        if (g_ai_yel.double_file) {
            g_ydouble = 1;
            yel_split();
        }
    }
    if (to == 6 && from != 6) {
        /* Green: the leader races, the rest keep their file to the line, line changes locked 4 to 13.98 s. */
        int lead = leader_e();
        g_restart_head = g_file_n[1] > 0 ? g_file[1][0] : (g_file_n[0] > 0 ? g_file[0][0] : -3);
        g_restart_crossed = 0;
        if (g_pl_ai && g_pl_ystat == 10) {
            /* The player's car driven by the AI (slot 0): as the field's. */
            Bot *b = &g_bot[PL_ID];
            b->yel = 0;
            if (g_fpl.on && lead != FORM_PLAYER) {
                b->keep_file = 1;
                b->fline = g_fpl.file == 1 ? 9 : 7;
                b->line_lock = CLK24(clock + CLK24(0.02f * (float)(200 + game_rand() % 500)));
                b->off1 = 0;
            }
        }
        for (i = 0; i < g_count; i++) {
            Bot *b = &g_bot[i];
            if (b->ystat != 10) continue;
            b->yahead = g_pl_ystat == 10 && b->yq && b->fx > g_fpl.x + 1.0f;
            b->yel = 0;
            if (b->yq && i != lead) {
                b->ystat = 9;
                b->keep_file = 1;
                b->fline = b->ffile == 1 ? 9 : 7;
                b->line_lock = CLK24(clock + CLK24(0.02f * (float)(200 + game_rand() % 500)));
                b->off1 = 0;
            } else {
                b->ystat = 0;
            }
            b->yq = 0;
        }
        if (g_pl_ystat == 10) g_pl_ystat = 9;
        g_file_n[0] = g_file_n[1] = 0;
        g_fpl.on = 0;
        g_ydouble = 0;
    }
    if (to == 0 && from != 0) {
        /* The end (or the flag under the caution): the safety car goes in. A car still in mode 21 or 22 goes to mode 7
           at its next tick (yel_drive); one in 14 keeps it to the lane, its file law on the car it follows (the game
           keeps its files until the next caution). */
        for (i = 0; i < g_count; i++) {
            Bot *b = &g_bot[i];
            b->yq = 0;
            if (b->ystat == 10) b->ystat = 0;
        }
        g_file_n[0] = g_file_n[1] = 0;
        g_fpl.on = 0;
        if (g_pl_ystat == 10) g_pl_ystat = 0;
        if (g_lead.shown && !g_lead.parked && !g_sc_remote) g_lead.want_pit = 1;
        g_ydouble = 0;
    }
}

/* Each tick: the safety car called out, its wait for the head, the lucky dog, the cars leaving and rejoining the queue
   by the pit lane, who follows whom. Joins and the lap counts happen at the line (line_event, sc_line_event). */
void yellow_tick(double clock) {
    int i, st = g_ai_yel.state;
    if (st != g_yel_prev) {
        yel_change(g_yel_prev, st, clock);
        g_yel_prev = st;
    }
    /* The frozen order's upkeep: a car gone or in the pit lane leaves it. */
    if (g_frz_n > 0) frz_upkeep();
    if (!g_yel_track) return;
    /* Out under the caution (states 1 to 4) once the leader is between SafetyCarReleaseDist of its lap (AIW distance,
       not cut at the line). */
    if (st >= 1 && st <= 4 && !g_lead.on && g_race.race && !g_sc_remote) {
        int lead = leader_e(), sec;
        float lpt[3];
        const float *lp = lead == FORM_PLAYER ? (g_player_on ? g_pl_x : 0) : lpt;
        if (lead != FORM_PLAYER) bot_point(&g_bot[lead], lpt);
        int lw = lead == FORM_PLAYER ? (lp ? nearest_branch(lp[0], lp[2], -1) : -1) : g_bot[lead].wp;
        if (lp && lw >= 0) {
            float s = lap_s(lw, lp, &sec), L = lap_len();
            if (s > g_sc_rel[0] * L && s < g_sc_rel[1] * L) {
                if (!g_lead.shown) {
                    sc_park_home();
                    sc_bot()->tsec = 1;
                }
                sc_activate(0, 0);
            }
        }
    }
    /* The wait ends when the head of the queue is within -50..30 m of it (the gap along the lap, or the 3D gap along the
       head's waypoint within 50 m). */
    if (g_lead.on && g_lead.wait && !g_sc_remote) {
        int h = g_file_n[1] > 0 ? g_file[1][0] : (g_file_n[0] > 0 ? g_file[0][0] : -3);
        if (h != -3 && ent_ok(h)) {
            Bot *sc = sc_bot();
            float hp[3], sp[3];
            int hw, sec;
            float L, g;
            ent_point(h, hp);
            bot_point(sc, sp);
            hw = h == FORM_PLAYER ? nearest_branch(hp[0], hp[2], -1) : g_bot[h].wp;
            L = lap_len();
            g = bot_lap_s(sc, &sec) - lap_s(hw, hp, &sec);
            TrackPoint p, q;
            while (g > 0.5f * L) g -= L;
            while (g < -0.5f * L) g += L;
            if (fabsf(g) < 50.0f && hw >= 0 && wp_line(hw, &p) && p.next >= 0 && wp_line(p.next, &q)) {
                float dx = q.x - p.x, dz = q.z - p.z, l = sqrtf(dx * dx + dz * dz);
                if (l > 1.0e-3f) g = ((sp[0] - hp[0]) * dx + (sp[2] - hp[2]) * dz) / l;
            }
            if (g >= -50.0f && g < 30.0f) g_lead.wait = 0;
        }
    }
    for (i = 0; i < g_count; i++) {
        Bot *b = &g_bot[i];
        int back;
        if (!b->car || b->state == ST_GARAGE) {
            if (b->yq) file_drop(i);
            continue;
        }
        back = b->state == ST_TRACK && b->yst_prev != ST_TRACK;
        b->yst_prev = b->state;
        if (b->yq && (b->state != ST_TRACK || b->retired || b->finished)) {
            file_drop(i);
            if (b->yel != 14 || b->state != ST_TRACK) b->yel = 0;
        }
        if (b->lucky && b->state == ST_TRACK && b->speed > 1.25f * g_vf && g_lead.on) {
            /* The safety car moves to the outside line for 2 s when the lucky dog comes up within 40 m. */
            float gap = sc_bot()->fx - b->fx;
            if (gap > 0 && gap < 40.0f) g_lead.side_until = CLK24(clock + 2.0f);
        }
        if (back && st >= 2 && st <= 5 && !b->retired && !b->finished) {
            /* Out of the pits under the caution: the tail of the queue without status 10, one lap down on the
               safety car's counter when it comes out 200 m or more ahead of the safety car in lap distance (both in
               the safety car's lap, not brought back to +-L/2: a car 1100 m "ahead" across the line is 1300 m behind,
               in the same lap). The safety car's counter is 0 in the game; ~Safety Car Pickup moves it a lap up
               (sc_lap_seam): the car out of the pits takes it, or it is a lap behind the queue. */
            int sec;
            float L = lap_len(), g = bot_lap_s(b, &sec) - bot_lap_s(sc_bot(), &sec);
            b->flaps = sc_bot()->flaps - ((g_lead.on && g >= 200.0f) ? 1 : 0);
            b->fx = (float)b->flaps * L + b->fprog;
            if (b->ystat == 10) b->ystat = 0;
            yel_join(i, clock, 0);
            if (port_on(PORT_QUEUE_PLACES_KEPT)) file_place(i);
        }
        if (b->yahead && !b->keep_file) b->yahead = 0;
        if (b->yahead && g_pl_ystat == 9 && g_player_on && g_fpl.x > b->fx + 1.0f) {
            /* The player passed this car before the line: the side, in the waypoint's lateral axis. */
            TrackPoint p;
            int w = nearest_branch(g_pl_x[0], g_pl_x[2], 0);
            float side = 0, bp[3];
            bot_point(b, bp);
            if (w >= 0 && wp_line(w, &p)) side = point_lat(&p, g_pl_x) - point_lat(&p, bp);
            g_pl_passes |= side >= 0 ? 1 : 2;
            g_pl_side = side;
            b->yahead = 0;
        }
    }
    if (!g_player_on && g_fpl.on) {
        /* In the pits (or out of the car): out of the queue, back at its tail on the track. */
        file_drop(FORM_PLAYER);
    }
    if (g_restart_head != -3 && !g_restart_crossed) {
        int e = g_restart_head;
        if (e != FORM_PLAYER && (e < 0 || e >= g_count)) g_restart_crossed = 1;
    }
    if (st >= 1 && st <= 5 && fabsf(CLK24(g_follow_t - clock)) >= 1.0f) {
        g_follow_t = clock;
        form_follow(clock);
    }
    /* The watch stops once the caution is over and nobody is left before the line. */
    if (st == 0 && g_pl_ystat != 9) {
        int left = 0;
        for (i = 0; i < g_count; i++) left |= g_bot[i].ystat == 9;
        if (!left) g_yel_track = 0;
    }
}

/* Modes 21 and 22 at each tick: 21 asks the outside line 9, 22 the inside line 7 off the lane, with a 5 s fade, forced
   after 5 s refused; in mode 21 above 1.5 Vf, a full-width mark at its speed for 0.5 s. Then the file decides the mode
   of the next tick (the second file, the single file of a caution: 21; the first file of a double-file restart or a
   queued car in no file: 22); the anti-contact rule of this tick's traffic may still make it 22. */
void yel_drive(Bot *b, int self) {
    TrackPoint p;
    int want = b->yel == 21 ? 9 : 7;
    if (b->state == ST_TRACK && b->line != want && b->fade_w <= 0 && b->wp >= 0 && wp_line(b->wp, &p) && p.branch == 0)
        line_request(b, want, 0.005f);
    if (b->yel == 21 && b->speed > 1.5f * g_vf) post_full(b, self, 0.5f);
    b->yel = (b->yq && b->ffile == 1) ? 21 : 22;
    /* Then, with no caution (state 0), or still queued (status 10) when the restart's green is given (state 6): mode 7,
       the file kept to the line, on the outside line 9 from the second file, else the inside line 7, offset 0. */
    if (g_ai_yel.state == 0 || (b->ystat == 10 && g_ai_yel.state == 6)) {
        b->yel = 0;
        b->keep_file = 1;
        b->fline = b->ffile == 1 ? 9 : 7;
        b->off1 = 0;
    }
}

void ai_set_yellow(const AiYellow *y) {
    if (y) g_ai_yel = *y;
}

static void yellow_fill(AiYellowInfo *out);

void ai_yellow_info(AiYellowInfo *out) {
    yellow_fill(out);
    if (out) g_pl_passes = 0;
}

void ai_yellow_info_peek(AiYellowInfo *out) {
    yellow_fill(out);
}

int ai_lead_debug(char *out, size_t cap) {
    const Bot *b = sc_bot();
    if (!out || !cap) return 0;
    snprintf(out, cap, "sc on=%d sh=%d pk=%d wt=%d wp=%d st=%d out=%d ln=%d v=%.1f x=%.2f z=%.2f fx=%.0f ts=%d yl=%d ref=%d/%d pit=%d A=%.0f B=%.0f "
             "thr=%.2f brk=%.2f L0=%.1f H=%.1f cl=%.2f lat=%.2f mc=%d rr=%d/%.0f/%d fm=%d ts=%.1f off=%d rc=%d bw=%d le=%d tb=%d sw=%d",
             g_lead.on, g_lead.shown, g_lead.parked, g_lead.wait, b->wp, b->state, b->outbound, b->line, b->speed, b->pos[0], b->pos[2],
             b->fx, b->tsec, g_lead.ylaps, sc_at_ref(), sc_ref_extra(), g_lead.want_pit, b->cap_a, b->cap_b, b->thr_out, b->brake, b->l0,
             b->margin_h, b->lam_car, b->lam_line, b->mech, g_rr_why, g_rr_s, g_rr_calls, g_form, g_ai_clock - g_ts, g_sc_off, b->rec, b->want_pit, lane_entry(), b->to_box, b->stop_wp);
    return 1;
}

static void yellow_fill(AiYellowInfo *out) {
    int lead = leader_e(), head;
    TrackPoint p;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    head = g_file_n[1] > 0 ? g_file[1][0] : (g_file_n[0] > 0 ? g_file[0][0] : -3);
    out->queued = g_file_n[0] + g_file_n[1];
    out->leader_in = lead == FORM_PLAYER ? g_pl_ystat == 10 : (g_bot[lead].ystat == 10 || g_bot[lead].yq);
    out->leader_laps = g_yel_track ? ent_flaps(lead) : 0;
    out->head_laps = head != -3 ? ent_flaps(head) : 0;
    out->sc_on = g_lead.on;
    out->sc_shown = g_lead.shown;
    out->sc_parked = g_lead.parked || !g_lead.shown;
    out->sc_in_lane = g_lead.shown && sc_bot()->wp >= 0 && wp_line(sc_bot()->wp, &p) && p.branch != 0;
    out->sc_laps = g_lead.ylaps;
    out->sc_at_ref = sc_at_ref();
    out->sc_ref_extra = sc_ref_extra();
    out->ready = g_ai_yel.state == 5 && roll_ready(g_clock_s);
    out->restart_crossed = g_yel_prev == 6 && (g_restart_head == -3 || g_restart_crossed);
    out->player_in = g_fpl.on;
    out->player_follow = g_fpl.on ? g_fpl.follow : -1;
    out->player_rank = g_fpl.on ? g_fpl.rank : -1;
    out->player_file = g_fpl.on ? g_fpl.file : -1;
    out->player_status = g_pl_ystat;
    out->passes = g_pl_passes;
}

/* Longest line: the player goes to the tail of the queue. */
void ai_yellow_to_tail(void) {
    if (!g_fpl.on) return;
    file_drop(FORM_PLAYER);
    yel_join(FORM_PLAYER, g_clock_s, 1);
}

/* A disqualified player leaves its queue. */
void ai_player_queue_leave(void) {
    if (g_fpl.on) file_drop(FORM_PLAYER);
    g_pl_ystat = 0;
}

/* The player's lap-open mark (spec_classement 3): 0 not yet in a race, 1 open, 2 a timed lap under way. */
int ai_player_mark(void) {
    return g_fpl.mark;
}

/* A cut track or the pits entered outside a race: a timed lap (mark 2) is open only (1). */
void ai_player_lap_spoil(int any) {
    if (any ? g_fpl.mark != 0 : g_fpl.mark == 2) g_fpl.mark = 1;
}

void ai_player_followable(int on) {
    g_pl_followable = on != 0;
}

/* The point's direction (its +0xF0, set at the AIW's load): wp_pos of its next point less its own, unit; a point with
   no next, or its own next, takes its previous point's; (0, 0, 0) with neither. */
void wp_dir(int w, const TrackPoint *p, float u[3]) {
    TrackPoint q, r;
    float a[3], b[3], d[3], l;
    int k;
    u[0] = u[1] = u[2] = 0;
    if (p->next >= 0 && p->next != w && wp_line(p->next, &q)) {
        wp_center(p, a);
        wp_center(&q, b);
    } else if (p->prev >= 0 && wp_line(p->prev, &r) && r.next >= 0 && r.next != p->prev && wp_line(r.next, &q)) {
        wp_center(&r, a);
        wp_center(&q, b);
    } else {
        return;
    }
    for (k = 0; k < 3; k++) d[k] = b[k] - a[k];
    l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l > 0)
        for (k = 0; k < 3; k++) u[k] = d[k] / l;
}

/* An entity of the files for the queue view: an AI car, or the safety car for -2 when it leads. */
static int qv_ent(int e, const float **pos, const float **vel, float *s, float *r, int *n, float *v) {
    const Bot *b;
    if (e >= 0 && e < g_count) b = &g_bot[e];
    else if (e == -2 && g_lead.on) b = sc_bot();
    else return 0;
    if (!b->car || b->wp < 0) return 0;
    /* Its place: its CG as the tick pulled it (bot_point). */
    *pos = b->cgw;
    *vel = b->vel;
    *s = b->fprog;
    *r = bot_lap_s(b, 0);
    *n = e == -2 ? 0 : b->flaps;
    *v = b->speed;
    return 1;
}

int ai_queue_follow(int index, AiQueueFollow *o) {
    int f, k;
    memset(o, 0, sizeof(*o));
    o->follow = -1;
    if (index < 0 || index >= g_count) return 0;
    for (f = 0; f < 2; f++) {
        for (k = 0; k < g_file_n[f]; k++) {
            int fol;
            if (g_file[f][k] != index) continue;
            fol = g_bot[index].follow;
            o->follow = fol == FORM_PLAYER ? AI_FOLLOW_PLAYER : fol >= 0 && fol < g_count ? fol : -2;
            o->file = f;
            o->file0 = g_file_n[0] > 0;
            o->sc_on = g_lead.on;
            return 1;
        }
    }
    return 0;
}

int ai_queue_view(int force, AiQueueView *o) {
    float L = lap_len(), u[3] = {0, 0, 0}, c[3], *pj = g_pl_tx;
    const float *pf = 0, *vf = 0;
    TrackPoint wpj;
    int f, h, wj, nf = 0;
    memset(o, 0, sizeof(*o));
    o->follow = -1;
    o->in = g_fpl.on;
    o->file = g_fpl.on ? g_fpl.file : -1;
    o->last = g_fpl.on && g_fpl.file >= 0 && g_fpl.rank == g_file_n[g_fpl.file] - 1;
    o->file0 = g_file_n[0] > 0;
    o->sc_on = g_lead.on;
    o->sc_out_t = g_sc_out_t;
    o->L = L;
    o->nj = g_fpl.flaps;
    o->sJ = g_fpl.prog;
    wj = nearest_branch(pj[0], pj[2], -1);
    if (wj < 0 || !wp_line(wj, &wpj)) return 0;
    o->rJ = lap_s(wj, pj, 0);
    /* The player's point: wp_pos, wp_perp, its direction (+0xF0), the road. */
    wp_center(&wpj, c);
    wp_dir(wj, &wpj, u);
    o->wl = wpj.width_l;
    o->wr = wpj.width_r;
    o->lamJ = (pj[0] - c[0]) * wpj.px + (pj[1] - c[1]) * wpj.py + (pj[2] - c[2]) * wpj.pz;
    o->muJ = (pj[0] - c[0]) * u[0] + (pj[1] - c[1]) * u[1] + (pj[2] - c[2]) * u[2];
    /* The general head: the second file's (the game's +0x348), else the first's. */
    h = g_file_n[1] > 0 ? g_file[1][0] : g_file_n[0] > 0 ? g_file[0][0] : -3;
    if (h == FORM_PLAYER) {
        o->head_ok = o->head_me = 1;
    } else if (h != -3 && ent_ok(h)) {
        float hp[3];
        int hw;
        ent_point(h, hp);
        hw = nearest_branch(hp[0], hp[2], -1);
        if (hw >= 0) {
            o->head_ok = 1;
            o->head_gap = wrap_half(lap_s(hw, hp, 0) - o->rJ, L);
        }
    }
    f = force != -9 ? force : (g_fpl.on ? g_fpl.follow : -1);
    if (f == -2 && !g_lead.on) {
        o->follow = -2;
        return 1;
    }
    if (!qv_ent(f, &pf, &vf, &o->sF, &o->rF, &nf, &o->vF)) return 1;
    o->follow = f;
    o->have_f = 1;
    o->f_crossed = f >= 0 && g_bot[f].ystat != 9 && g_bot[f].ystat != 10;
    o->dn = o->nj - nf;
    /* Within 20 m on the lap, F is taken where it stands along the player's point. */
    {
        float e = wrap_half(o->sF - o->sJ, L);
        if (fabsf(e) < 20.0f) o->sF = o->sF - e + (pf[0] - pj[0]) * u[0] + (pf[1] - pj[1]) * u[1] + (pf[2] - pj[2]) * u[2];
    }
    /* R: the car F follows + 5 m, the safety car + 5 m when F heads the file behind it, else F + 15 m. */
    {
        int f2 = f >= 0 ? g_bot[f].follow : -1;
        const float *p2, *v2;
        float s2, r2, sp2;
        int n2;
        if (f2 >= 0 && qv_ent(f2, &p2, &v2, &s2, &r2, &n2, &sp2)) o->R = r2 + 5.0f;
        else if (f2 == -2 && g_lead.on && qv_ent(-2, &p2, &v2, &s2, &r2, &n2, &sp2)) o->R = r2 + 5.0f;
        else o->R = o->sF + 15.0f;
    }
    /* PassingBeforeLine's frame (the player's point) and the mean speed of the others along it, weighted by the inverse
       of their distance to the player (1 m at least), F left out. */
    o->lamF = (pf[0] - c[0]) * wpj.px + (pf[1] - c[1]) * wpj.py + (pf[2] - c[2]) * wpj.pz;
    o->muF = (pf[0] - c[0]) * u[0] + (pf[1] - c[1]) * u[1] + (pf[2] - c[2]) * u[2];
    o->vF_u = vf[0] * u[0] + vf[1] * u[1] + vf[2] * u[2];
    {
        float ws = 0, sum = 0;
        int i;
        for (i = 0; i < g_count; i++) {
            const Bot *b = &g_bot[i];
            float dx, dy, dz, d, w;
            if (i == f || !b->car || b->booted) continue;
            dx = b->pos[0] - pj[0];
            dy = b->pos[1] - pj[1];
            dz = b->pos[2] - pj[2];
            d = sqrtf(dx * dx + dy * dy + dz * dz);
            w = 1.0f / (d > 1.0f ? d : 1.0f);
            ws += w;
            sum += w * (b->vel[0] * u[0] + b->vel[1] * u[1] + b->vel[2] * u[2]);
        }
        o->mean_ok = ws != 0;
        o->vmean_u = o->mean_ok ? sum / ws : 0;
    }
    return 1;
}

/* Lucky dog: out of the queue and one off its counter; it passes the safety car and takes the tail at its next line. */
void ai_lucky_dog(int index) {
    Bot *b;
    if (index < 0 || index >= g_count) return;
    b = &g_bot[index];
    if (b->yq) file_drop(index);
    b->yel = 0;
    b->lucky = 1;
    b->flaps--;
    b->fx -= lap_len();
}

/* Speed along the track at waypoint w, the profile speed there and the angle between the nose and the track. */
static void incident_fill(int w, const float pos[3], const float rot[9], const float vel[3], AiIncident *o) {
    TrackPoint p, q;
    float sx = 0, sz = -1.0f, sl, nx = -rot[6], nz = -rot[8], nl, c, lat, out;
    if (!wp_line(w, &p)) return;
    o->where = p.branch == 0 ? 1 : 2;
    /* Off the road: more than 2 m past the road edge on the side the car is (positive latitudes on the right). */
    lat = point_lat(&p, pos);
    out = lat >= 0 ? lat - p.width_r : -lat - p.width_l;
    o->off_road = (p.width_l > 0.5f || p.width_r > 0.5f) && out > 2.0f;
    /* The car's z axis points to its rear: a speed along it is a spin or a reverse. rot[4] is the up axis' height. */
    o->back_v = vel[0] * rot[6] + vel[1] * rot[7] + vel[2] * rot[8];
    o->crippled = rot[4] < 0.5f;
    if (p.next >= 0 && wp_line(p.next, &q)) {
        sx = q.x - p.x;
        sz = q.z - p.z;
    }
    sl = sqrtf(sx * sx + sz * sz);
    if (sl > 1.0e-3f) {
        sx /= sl;
        sz /= sl;
    }
    o->v_along = vel[0] * sx + vel[2] * sz;
    o->v_wp = p.branch == 0 ? ((AV->lim && w < AV->lim_n) ? AV->lim[w] : AV->top) : g_pit_ms;
    nl = sqrtf(nx * nx + nz * nz);
    c = nl > 1.0e-3f ? (nx * sx + nz * sz) / nl : 1.0f;
    if (c > 1.0f) c = 1.0f;
    if (c < -1.0f) c = -1.0f;
    o->heading = sim_acosf(c);
    o->lap_dist = lap_s(w, pos, 0);
}

int ai_incident(int index, AiIncident *o) {
    const Bot *b;
    if (!o) return 0;
    memset(o, 0, sizeof(*o));
    if (index < 0 || index >= g_count) return 0;
    b = &g_bot[index];
    o->retired = b->retired != 0;
    if (!b->car || b->wp < 0 || b->state == ST_GARAGE || b->state == ST_STOP || b->state == ST_GRID || b->finished) return 1;
    /* The stall area (stopping, leaving it) is the stall's weight in race.c. */
    if (b->state == ST_PIT && (b->stall_brake || b->exit_phase || b->leaving || b->force_on)) return 1;
    {
        /* At its place (the object's position), like the player's (race.c). */
        float bp[3];
        bot_point(b, bp);
        incident_fill(b->wp, bp, b->rot, b->vel, o);
    }
    o->crippled = o->crippled || b->rpm < 95.49297f || b->eng_dead || b->wheels_off > 0;
    return 1;
}

int ai_incident_at(const float pos[3], const float rot[9], const float vel[3], AiIncident *o) {
    int w;
    if (!o) return 0;
    memset(o, 0, sizeof(*o));
    w = nearest_any(pos[0], pos[2]);
    if (w < 0) return 0;
    incident_fill(w, pos, rot, vel, o);
    return 1;
}

/* The blue flag's look at the field (spec_penalites 3.4), the player's side in race.c. Every AI car within R
   horizontally: the gap d = (r_player - the player's car length) - r_other on the raw lap distances (wp_score and the
   projection), the other's taken L back when past the player's. A car d >= R away (far behind, or ahead) gets its bit;
   one in the lane or under 5 m/s is passed over; under tau on t = d / (mean of the two speeds) it shows the flag,
   unless the flag was not shown and its bit is set; at over tau + 0.18 s its bit goes. A race wants a car placed better
   with more laps or in another timing sector; other sessions a car on a timed lap (mark 2) while the player is not, the
   player faster than 0.4 x the profile there. Returns the nearest car showing it, -1 none. */
int ai_blue_flag(const AiBlue *in) {
    float L = lap_len(), mine, best = 1.0e30f, r2 = in->radius * in->radius;
    int i, car = -1, w = nearest_branch(in->pos[0], in->pos[2], -1);
    if (w < 0) return -1;
    mine = lap_s(w, in->pos, 0);
    for (i = 0; i < g_count; i++) {
        const Bot *b = &g_bot[i];
        unsigned char *by = &in->bits[i >> 3], bit = (unsigned char)(1u << (i & 7));
        float dx, dz, o, d, t, bp[3];
        TrackPoint p;
        if (!b->car || b->booted) continue;
        /* Both cars at their place (the objects' positions). */
        bot_point(b, bp);
        dx = bp[0] - in->pos[0];
        dz = bp[2] - in->pos[2];
        if (dx * dx + dz * dz >= r2) continue;
        o = bot_lap_s(b, 0);
        if (mine < o) o -= L;
        d = (mine - in->len) - o;
        if (!(in->radius > d)) {
            *by |= bit;
            continue;
        }
        if (b->state != ST_TRACK || (wp_line(b->wp, &p) && p.branch != 0) || b->speed < 5.0f) continue;
        t = d / ((b->speed + in->speed) * 0.5f);
        if (in->tau <= t) {
            if (in->tau + 0.18f < t) *by &= (unsigned char)~bit;
            continue;
        }
        if (!in->shown && (*by & bit)) continue;
        if (in->race) {
            if (g_place[i] <= 0 || g_place[i] >= in->place || (b->laps <= in->laps && b->tsec == in->tsec)) continue;
        } else if (in->mark == 2 || b->mark != 2 || !(in->speed > 0.4f * in->v_prof)) {
            continue;
        }
        if (d < best) {
            best = d;
            car = i;
        }
    }
    return car;
}

/* The player's car on the AIW for the steward (spec_penalites 3.2, 3.3): its waypoint (the nearest point, as its
   timing), the lateral offset from wp_pos along wp_perp (3D), the cut limits, the direction to the next line point, the
   step to the next wp_pos, the AIW sector and branch, the reference time there and the reference profile's speed. */
float *g_ref_v, *g_ref_t; /* the player's reference profile (waypoint +0xD4) and its times (+0xD8) */
int g_ref_n;
float g_ref_lap;          /* the AIW's reference lap time (+0x1B8): the longest time of branch 0 */
