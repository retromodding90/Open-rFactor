/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's laps and sectors, its place, the engines' start and lights, and the player's timing the AI reads. */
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

/* The lap as the queue counts it: the AIW's lap_length (its wp_score distances run from 0 to it), else the length
   track.c measures. */
float lap_len(void) {
    float L = g_aw_L > 1.0f ? g_aw_L : track_lap_length();
    return L > 1.0f ? L : 1.0f;
}

int ent_ok(int e) {
    if (e == FORM_PLAYER) return g_player_on && g_fpl.on;
    return e >= 0 && e < g_count && g_bot[e].state != ST_GARAGE && g_bot[e].car;
}

float ent_x(int e) { return e == FORM_PLAYER ? g_fpl.x : g_bot[e].fx; }
float ent_prog(int e) { return e == FORM_PLAYER ? g_fpl.prog : g_bot[e].fprog; }
float ent_v(int e) { return e == FORM_PLAYER ? g_player_prev_v : g_bot[e].speed; }
float ent_a(int e) { return e == FORM_PLAYER ? g_player_acc : g_bot[e].acc_trend; }
/* An entity's place (the readers' point: g_pl_x, bot_point). */
void ent_point(int e, float out[3]) {
    if (e == FORM_PLAYER) memcpy(out, g_pl_x, sizeof(g_pl_x));
    else bot_point(&g_bot[e], out);
}
int ent_follow(int e) { return e == FORM_PLAYER ? g_fpl.follow : g_bot[e].follow; }

/* A car's grid number (1 the pole; a car loaded in its garage, its number in the grid's order), the player's too; 0
   for none. */
int ent_grid(int e) {
    if (e == FORM_PLAYER) return g_pl_grid + 1;
    return g_bot[e].grid > 0 ? g_bot[e].grid : g_bot[e].gnum;
}

/* ---- Where a car is along the lap, as the formation and the caution count it (spec_safetycar 3.5) ----
   Timing sector: 0 past the line, 1 past sector 1, 2 past sector 2, moved only in that order by the SCN's timing
   triggers (a car placed on the track takes the sector of where it stands). Lap distance s: the AIW's wp_score of the
   nearer of the car's waypoint and the one before, plus the projection along the waypoints; moved by +L in sector 2 on
   a waypoint of the AIW's sector 0 and by -L in sector 0 on one of sector 2, so the lap is cut on the timing line, not
   at the AIW's start. The queue counter goes up at each crossing of the line (the caution keeps only the crossings made
   in the queue; the safety car's crossings take one off everyone's); the position is counter x L + s. Before this the
   files counted laps where the AIW starts (115 m past the line at Barcelona): the queue joined, the cycle moved on and the
   green came that much off the line. */

float aiw_score(int w, const TrackPoint *p) {
    return (g_aw_ok && w >= 0 && w < g_aw_n) ? g_aw_score[w] : p->along;
}

int aiw_sector(int w, const TrackPoint *p) {
    float L = lap_len(), s;
    if (g_aw_ok && w >= 0 && w < g_aw_n) return g_aw_sec[w];
    s = p->along;
    return s < L / 3.0f ? 0 : (s > 2.0f * L / 3.0f ? 2 : 1);
}

float wrap_lap(float s) {
    float L = lap_len();
    int guard = 0;
    while (s >= L && guard++ < 8) s -= L;
    while (s < 0 && guard++ < 16) s += L;
    return s;
}

/* AIW lap distance at pos near waypoint w (raw, 0..L), and the AIW sector of the waypoint used. */
float lap_s(int w, const float pos[3], int *sec) {
    TrackPoint p, q, a, c;
    float dx, dz, l, s;
    if (sec) *sec = 0;
    if (w < 0 || !wp_line(w, &p)) return 0;
    if (p.prev >= 0 && p.prev != w && wp_line(p.prev, &q)) {
        float d0 = (pos[0] - p.x) * (pos[0] - p.x) + (pos[2] - p.z) * (pos[2] - p.z);
        float d1 = (pos[0] - q.x) * (pos[0] - q.x) + (pos[2] - q.z) * (pos[2] - q.z);
        if (d1 < d0) {
            w = p.prev;
            p = q;
        }
    }
    a = p;
    c = p;
    if (p.prev >= 0) wp_line(p.prev, &a);
    if (p.next >= 0) wp_line(p.next, &c);
    dx = c.x - a.x;
    dz = c.z - a.z;
    l = sqrtf(dx * dx + dz * dz);
    s = aiw_score(w, &p);
    if (l > 1.0e-3f) s += ((pos[0] - p.x) * dx + (pos[2] - p.z) * dz) / l;
    if (sec) {
        /* Past the AIW's start from its last point the car is in sector 0, short of it from the first in sector 2. */
        float L = lap_len();
        *sec = s >= L ? 0 : (s < 0 ? 2 : aiw_sector(w, &p));
    }
    return wrap_lap(s);
}

/* A bot's lap distance at its place (bot_point), from its waypoint. */
float bot_lap_s(const Bot *b, int *sec) {
    float p[3];
    bot_point(b, p);
    return lap_s(b->wp, p, sec);
}

/* The AIW lap distance of the timing line and of the two sector lines, where each trigger cuts the main line (the test
   log reports them). */
void lines_find(void) {
    int n = track_line_count(), i;
    g_tline_s[0] = g_tline_s[1] = g_tline_s[2] = -1.0f;
    for (i = 0; i < n; i++) {
        TrackPoint p, q;
        float a[3], b[3];
        int bits;
        if (!wp_line(i, &p) || p.branch != 0 || p.next < 0 || !wp_line(p.next, &q)) continue;
        a[0] = p.x;
        a[1] = p.y + 0.5f;
        a[2] = p.z;
        b[0] = q.x;
        b[1] = q.y + 0.5f;
        b[2] = q.z;
        bits = track_triggers(a, b);
        if (!bits) continue;
        {
            float s = wrap_lap(aiw_score(i, &p) + 0.5f * sqrtf((q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z)));
            if ((bits & TRIGGER_FINISH) && g_tline_s[0] < 0) g_tline_s[0] = s;
            if ((bits & TRIGGER_SECTOR1) && g_tline_s[1] < 0) g_tline_s[1] = s;
            if ((bits & TRIGGER_SECTOR2) && g_tline_s[2] < 0) g_tline_s[2] = s;
        }
    }
}

/* Lap distance cut on the timing line. */
float s_cut(float s, int tsec, int aiw_sec) {
    float L = lap_len();
    if (tsec == 2 && aiw_sec == 0) return s + L;
    if (tsec == 0 && aiw_sec == 2) return s - L;
    return s;
}

/* The scoring distance the order reads (spec_classement 1.3): the same cases held instead of moved, L in sector 2 on a
   waypoint of the AIW's sector 0, 0 in sector 0 on one of its sector 2. Cars on slots before the line are thus all at 0
   until they cross it, and keep their grid order. */
float s_hold(float s, int tsec, int aiw_sec) {
    if (tsec == 2 && aiw_sec == 0) return lap_len();
    if (tsec == 0 && aiw_sec == 2) return 0;
    return s;
}

/* The timing triggers crossed between two poses move the sector on, in order (a crossing out of order is ignored);
   1 when the line was crossed from sector 2. Outside the formation, the lap-open mark goes to 1 at sector 1 and to 2
   at the line (spec_classement 3). */
static int sector_step(int *tsec, int *mark, int bits) {
    int open = mark && !g_form;
    if ((bits & TRIGGER_SECTOR1) && *tsec == 0) {
        *tsec = 1;
        if (open && *mark == 0) *mark = 1;
    }
    if ((bits & TRIGGER_SECTOR2) && *tsec == 1) *tsec = 2;
    if ((bits & TRIGGER_FINISH) && *tsec == 2) {
        *tsec = 0;
        if (open) *mark = 2;
        return 1;
    }
    return 0;
}

/* A bot's distance and position from s and the AIW sector, and what the order reads, held once it has retired. */
void bot_place(Bot *b, float s, int sec) {
    b->fprog = s_cut(s, b->tsec, sec);
    b->fx = (float)b->flaps * lap_len() + b->fprog;
    if (!b->retired) {
        b->stsec = b->tsec;
        b->sdist = s_hold(s, b->tsec, sec);
    }
}

/* A bot (or the safety car) placed for a session or a formation: timing sector 0, as every car starts a session (a car
   on a grid slot behind the line does not count its first crossing: it is then a lap short of nothing, its distance cut
   to s - L, behind the cars past the line); its distance and position. */
void bot_line_init(Bot *b) {
    int sec;
    float s = bot_lap_s(b, &sec);
    b->tsec = 0;
    bot_place(b, s, sec);
}

/* After a bot's step: sectors from the triggers it crossed, its distance and position; returns 1 on a crossing of
   the line. */
int bot_line(Bot *b) {
    int sec, t0 = b->tsec, ev = sector_step(&b->tsec, &b->mark, b->trig_met);
    if (g_lane_log && b->tsec != t0) {
        char d[16];
        snprintf(d, sizeof(d), "point=%d", b->tsec);
        lane_note(b, "timing", d);
    }
    float s = bot_lap_s(b, &sec);
    bot_place(b, s, sec);
    return ev;
}

/* A standing start (spec_classement 3): once the lights are set, every car's lap starts at the green, in timing sector
   0 with the lap-open mark at 2. A car on a slot before the line is then s - L, its crossing from the slot is no line
   event (the line needs sector 2), and the order keeps the grid until each car is past the line. */
/* A race's placings at the formation's and the lights' phases (for every vehicle of the list, spec_controle_ia 13.4):
   in a race at the phases 3 and 4 each car's starter is started at once: an engine of the AI's type under its idle is
   at its idle, the field's and the player's car the AI drives (its object); the player's own car is race.c's. The real
   game's race 043: the player's car handed to the AI on the grid walk with its engine stopped runs at its idle (4,037.5
   rpm) from the lights' phase on. */
void ai_engines_start(void) {
    int i;
    /* The live car kept as it is now (the player's, or its copy when the AI drives it), put back below. */
    if (g_pl_ai && g_bot[PL_ID].car) phys_state_save(g_bot[PL_ID].car);
    else if (g_hold) phys_state_save(g_hold);
    for (i = -1; i < g_count; i++) {
        Bot *b = i < 0 ? &g_bot[PL_ID] : &g_bot[i];
        if ((i < 0 && !g_pl_ai) || !b->car) continue;
        phys_state_load(b->car);
        phys_ai_engine_now();
        capture(b);
    }
    /* The loaded car: the player's, or its copy when the AI drives it. */
    if (g_pl_ai && g_bot[PL_ID].car) phys_state_load(g_bot[PL_ID].car);
    else if (g_hold) phys_state_load(g_hold);
}

void ai_lights(void) {
    int i;
    for (i = 0; i < g_count; i++) {
        Bot *b = &g_bot[i];
        b->mark = 2;
        bot_line_init(b);
    }
    g_fpl.tsec = 0;
    g_fpl.mark = 2;
    /* The phase's placing (for every car): the blips' clocks at 0, a part begins at the car's first tick of the phase
       (grid_throttle). */
    for (i = -1; i < g_count; i++) {
        Bot *b = i < 0 ? &g_bot[PL_ID] : &g_bot[i];
        b->blip_t0 = b->blip_end = 0;
    }
}

/* The player's car while it is driven, in the pit lane too (ai_player_timing): the timing triggers time every car, the
   lane included. The lines are met by the car's collision passes (met: race.c's phys_trigger_take, or the AI's passes
   of the player's car, ai_player_trig_take); the lap distances and the queue's view are measured at the car's place
   (g_pl_tx: the 40 Hz object's position). */
float g_pl_tx[3];
int g_pl_timed, g_pl_trig;
double g_pl_cross[TRIGGER_N];

void ai_player_timing(const float pos[3], const float place[3], int met) {
    g_pl_timed = pos != 0;
    if (pos) memcpy(g_pl_tx, place ? place : pos, sizeof(g_pl_tx));
    if (pos) g_fpl.met |= met;
}

/* The human player's place while he drives (g_pl_tx, the pit lane included): 0 when he does not drive. */
int pl_place(float out[3]) {
    if (!g_pl_timed) return 0;
    memcpy(out, g_pl_tx, sizeof(g_pl_tx));
    return 1;
}

/* The lines the AI's passes of the player's car met since the last call (then cleared). */
int ai_player_trig_take(double *cross) {
    int b = g_pl_trig;
    if (cross) memcpy(cross, g_pl_cross, sizeof(g_pl_cross));
    g_pl_trig = 0;
    return b;
}

/* The player, once per tick from their pose. */
int player_line(void) {
    int w = nearest_branch(g_pl_tx[0], g_pl_tx[2], -1), sec, ev = 0;
    float s;
    if (w < 0) return 0;
    s = lap_s(w, g_pl_tx, &sec);
    if (!g_fpl.seen) {
        g_fpl.seen = 1;
        g_fpl.tsec = 0;
    } else {
        int bits = g_fpl.met;
        ev = sector_step(&g_fpl.tsec, &g_fpl.mark, bits);
        if ((bits & TRIGGER_SECTOR1) && g_race.race && g_race.phase == 3) g_fpl.sec1 = 1;
    }
    g_fpl.met = 0;
    g_fpl.prog = s_cut(s, g_fpl.tsec, sec);
    g_fpl.x = (float)g_fpl.flaps * lap_len() + g_fpl.prog;
    return ev;
}
