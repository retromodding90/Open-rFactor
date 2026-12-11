/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Test word "formwatch" (port tool): the queue of the formation and of the caution watched at each AI tick, read only
   (nothing of the simulation changes). Every pass between two cars of the queue is told (a car more than 5 m ahead of
   a car of a lower rank in either file, both on the track outside the lane), a row's car of the later grid place
   more than 10 m ahead of its partner, the safety car passed, and each second the safety car's speed, the head's, the
   queue's slowest and fastest, and the gaps to the cars followed. The lines go to the hook the autotest gives
   (ai_set_formwatch). */
#include "ai.h"

#include "common.h"
#include "physics.h"
#include "scalar.h"
#include "track.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

#include "simeval.h"
#include "simvec.h"

#include "ai_internal.h"

enum {
    FW_MAX = GAME_FIELD_MAX + 1, /* the AI cars and the player */
    FW_PLAYER = GAME_FIELD_MAX   /* the player's row in the tables */
};

static void (*g_fw_log)(const char *line);
static int g_fw_on_prev;                 /* the watch ran at the last tick */
static double g_fw_next;                 /* the next second's line */
static int g_fw_passes, g_fw_sc_passes;  /* since the watch began */
static int g_fw_stood;                   /* passes and rows of a car standing (under 3 m/s: a spin, a stall) */
static int g_fw_out;                     /* passes of the player's car out of its place (not to be followed) */
static unsigned char g_fw_ahead[FW_MAX][FW_MAX]; /* [a][b]: car a was counted ahead of car b, which is before it */
static unsigned char g_fw_after[FW_MAX][FW_MAX]; /* [a][b]: at the last tick, both watched and car a after car b */
static int g_fw_sc_ahead[FW_MAX];
static int g_fw_rows;                    /* a row's two cars: the one of the later grid place 10 m ahead of the other */
static unsigned char g_fw_row_ahead[FW_MAX];

void ai_set_formwatch(void (*hook)(const char *line)) {
    g_fw_log = hook;
}

static int watch_row(int e) { return e == FORM_PLAYER ? FW_PLAYER : e; }

static void name_of(int e, char *out, size_t cap) {
    if (e == FORM_PLAYER) snprintf(out, cap, "the player");
    else if (e == -2) snprintf(out, cap, "the safety car");
    else snprintf(out, cap, "ai%d", e);
}

/* A car the watch counts: in the queue, on the track and outside the lane; under a caution once it has the queue's
   status 10 (past the line under the yellow: before it, the cars race to the line). */
static int on_track(int e) {
    if (!ent_ok(e)) return 0;
    if (!g_form && (e == FORM_PLAYER ? g_pl_ystat : g_bot[e].ystat) != 10) return 0;
    if (e == FORM_PLAYER) return g_player_on;
    return g_bot[e].state == ST_TRACK;
}

/* The queue's cars, each with its rank in its file and the file. A car must stay behind every car of a lower rank,
   in its file and in the other (the file law follows the car before it and the one its row partner follows); the two
   cars of a rank, side by side, may be either way. */
static int queue_cars(int *ents, int *rank, int *file) {
    int f, k, n = 0;
    for (f = 0; f < 2; f++) {
        for (k = 0; k < g_file_n[f] && n < FW_MAX; k++) {
            ents[n] = g_file[f][k];
            rank[n] = k;
            file[n] = f;
            n++;
        }
    }
    return n;
}

static void tell(const char *phase, double clock, const char *what) {
    char line[256];
    snprintf(line, sizeof(line), "formwatch: t %.2f %s: %s", clock, phase, what);
    g_fw_log(line);
}

/* A pass: car b from a car's length (5 m) to 200 m ahead of car a of a lower rank on the track, from behind it (their
   places' difference brought within half a lap: a queue counter a lap apart, as a car joining the queue at the line
   has, is no pass, nor a car 200 m or more ahead, as half a lap away, nor a car that comes within 200 m from farther
   ahead); told once until b is back behind. A car that comes into the watch or into a later rank ahead of a (it joins
   the queue, the steward moves it to the end of the line) passed nobody: counted only once behind a and ahead again.
   Car a standing (under 3 m/s: a spin, a stall) or the player's car out of its place (not to be followed,
   spec_drapeaux_joueur 3.8): the game lets the cars pass it, told apart. A row: the same from 10 m. The safety car
   passed: a car from 5 to 200 m ahead of it while it leads, from behind it. */
static void watch_passes(const char *phase, double clock, const int *ents, const int *rank, const int *file, int n) {
    int i, j;
    char what[220], na[24], nb[24];
    for (i = 0; i < n; i++) {
        for (j = 0; j < n; j++) {
            int a = ents[i], b = ents[j];
            float lead;
            unsigned char *was = &g_fw_ahead[watch_row(b)][watch_row(a)];
            unsigned char *after = &g_fw_after[watch_row(b)][watch_row(a)];
            if (rank[j] <= rank[i] || !on_track(a) || !on_track(b)) {
                *was = *after = 0;
                continue;
            }
            lead = wrap_half(ent_x(b) - ent_x(a), lap_len());
            if (!*after) {
                *after = 1;
                *was = lead > 5.0f;
            } else if (lead >= 200.0f) {
                *was = 1;
            } else if (lead > 5.0f && !*was) {
                int stood = ent_v(a) < 3.0f, out = !stood && a == FORM_PLAYER && !g_pl_followable;
                *was = 1;
                name_of(a, na, sizeof(na));
                name_of(b, nb, sizeof(nb));
                snprintf(what, sizeof(what),
                         "%s %d: %s (rank %d of file %d) ahead of %s (rank %d of file %d) by %.1f m, "
                         "%.1f against %.1f m/s",
                         stood ? "a standing car passed" : out ? "the player out of his place passed" : "pass",
                         stood ? ++g_fw_stood : out ? ++g_fw_out : ++g_fw_passes, nb, rank[j] + 1, file[j], na,
                         rank[i] + 1, file[i], lead, ent_v(b), ent_v(a));
                tell(phase, clock, what);
            } else if (lead < 0) {
                *was = 0;
            }
        }
    }
    /* A row of two files: the car of the later grid place more than 10 m ahead of its partner (side by side is the
       row's place; the rank's passes above do not count it). */
    for (i = 0; i < n; i++) {
        for (j = 0; j < n; j++) {
            int a = ents[i], b = ents[j];
            float lead;
            unsigned char *was = &g_fw_row_ahead[watch_row(b)];
            if (rank[j] != rank[i] || file[j] == file[i] || ent_grid(b) <= ent_grid(a)) continue;
            if (!on_track(a) || !on_track(b)) {
                *was = 0;
                continue;
            }
            lead = wrap_half(ent_x(b) - ent_x(a), lap_len());
            if (lead >= 200.0f) {
                *was = 1;
            } else if (lead > 10.0f && !*was) {
                int stood = ent_v(a) < 3.0f;
                *was = 1;
                name_of(a, na, sizeof(na));
                name_of(b, nb, sizeof(nb));
                snprintf(what, sizeof(what),
                         "%s %d: %s (grid %d) ahead of its row partner %s (grid %d) by %.1f m, %.1f against %.1f m/s",
                         stood ? "a standing car passed" : "row", stood ? ++g_fw_stood : ++g_fw_rows, nb,
                         ent_grid(b), na, ent_grid(a), lead, ent_v(b), ent_v(a));
                tell(phase, clock, what);
            } else if (lead < 0) {
                *was = 0;
            }
        }
    }
    for (i = 0; i < n; i++) {
        int e = ents[i], *was = &g_fw_sc_ahead[watch_row(e)];
        float lead = g_lead.on && on_track(e) ? wrap_half(ent_x(e) - sc_bot()->fx, lap_len()) : -1.0f;
        if (lead >= 200.0f) {
            *was = 1;
        } else if (lead > 5.0f && !*was) {
            *was = 1;
            g_fw_sc_passes++;
            name_of(e, na, sizeof(na));
            snprintf(what, sizeof(what), "the safety car passed by %s (rank %d of file %d) by %.1f m%s", na,
                     rank[i] + 1, file[i], lead, sc_bot()->state == ST_PIT ? " (the safety car in the lane)" : "");
            tell(phase, clock, what);
        } else if (lead < 0) {
            *was = 0;
        }
    }
}

/* Each second: the safety car, the head, the queue's speeds and the gaps to the cars followed. */
static void second_line(const char *phase, double clock, const int *ents, const int *rank, int n) {
    char what[320], hn[24];
    int i, head = -1, gaps = 0, far = 0;
    float vmin = 1.0e9f, vmax = 0, gmin = 1.0e9f, gmax = 0, gsum = 0, sc_v = g_lead.on ? sc_bot()->speed : 0;
    float head_gap = 0;
    for (i = 0; i < n; i++) {
        int e = ents[i], fol = ent_follow(e);
        float v, gap = -1.0f;
        if (!on_track(e)) continue;
        v = ent_v(e);
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
        if (rank[i] == 0 && (head < 0 || ent_x(e) > ent_x(head))) head = e;
        if (fol >= 0 && on_track(fol)) gap = ent_x(fol) - ent_x(e);
        else if (fol == -2 && g_lead.on) gap = sc_bot()->fx - ent_x(e);
        if (gap >= 0) {
            gaps++;
            gsum += gap;
            if (gap < gmin) gmin = gap;
            if (gap > gmax) gmax = gap;
            if (gap > 40.0f) far++;
        }
    }
    if (head >= 0 && g_lead.on) head_gap = sc_bot()->fx - ent_x(head);
    if (head >= 0) name_of(head, hn, sizeof(hn));
    else snprintf(hn, sizeof(hn), "none");
    snprintf(what, sizeof(what),
             "Vf %.1f Vp %.1f m/s; safety car %s %.1f m/s; head %s %.1f m/s, %.1f m behind it; "
             "queue %d: %.1f to %.1f m/s, gaps %.1f/%.1f/%.1f m (%d over 40 m); player follows %d; "
             "passes %d, rows %d, of the safety car %d, of a standing car %d, of the player out of his place %d",
             g_vf, g_vp_form, g_lead.on ? "leading" : "in", sc_v, hn, head >= 0 ? ent_v(head) : 0, head_gap, n,
             vmin < 1.0e8f ? vmin : 0, vmax, gaps ? gmin : 0, gaps ? gsum / (float)gaps : 0, gmax, far,
             g_fpl.on ? g_fpl.follow : -9, g_fw_passes, g_fw_rows, g_fw_sc_passes, g_fw_stood, g_fw_out);
    tell(phase, clock, what);
}

/* At each AI tick (ai_tick, before the controllers): the formation until its green, the caution while it has a
   queue until its green (state 6: the cars are free of their limits, spec_safetycar 3.5.4). */
void formwatch_tick(double clock) {
    int ents[FW_MAX], rank[FW_MAX], file[FW_MAX], n;
    const char *phase = g_form ? "formation" : g_ai_yel.state > 0 && g_ai_yel.state < 6 ? "caution" : 0;
    if (!g_fw_log) return;
    if (!phase || g_file_n[0] + g_file_n[1] <= 0) {
        if (g_fw_on_prev) {
            char what[200];
            snprintf(what, sizeof(what),
                     "the queue is over: passes %d, rows %d, of the safety car %d, of a standing car %d, of the player "
                     "out of his place %d",
                     g_fw_passes, g_fw_rows, g_fw_sc_passes, g_fw_stood, g_fw_out);
            tell("end", clock, what);
        }
        g_fw_on_prev = 0;
        return;
    }
    if (!g_fw_on_prev) {
        memset(g_fw_ahead, 0, sizeof(g_fw_ahead));
        memset(g_fw_sc_ahead, 0, sizeof(g_fw_sc_ahead));
        memset(g_fw_row_ahead, 0, sizeof(g_fw_row_ahead));
        memset(g_fw_after, 0, sizeof(g_fw_after));
        g_fw_passes = g_fw_rows = g_fw_sc_passes = g_fw_stood = g_fw_out = 0;
        g_fw_next = clock;
        tell(phase, clock, "the queue's watch begins");
    }
    g_fw_on_prev = 1;
    n = queue_cars(ents, rank, file);
    watch_passes(phase, clock, ents, rank, file, n);
    if (clock >= g_fw_next) {
        g_fw_next = clock + 1.0;
        second_line(phase, clock, ents, rank, n);
    }
}
