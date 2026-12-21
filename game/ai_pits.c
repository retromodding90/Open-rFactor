/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The AI's pit strategy and stops (spec_ia_stands): the line crossings, the season's and the session's plans, the
   stall's mates, the weather's tyres, the decision to stop, the service, the lane, the jacks and the crew, the stop's
   start and the exit. */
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

void cross(Bot *b) {
    AiVeh *const av = veh_sel(b);
    int index = (int)(b - g_bot);
    int bits;
    double tc;
    if (index < 0 || index >= g_count || !b->prev_valid) return;
    /* The lines its collision pass met (spec_collisions_joueur 26): each line is cut by the passes from the one its
       nose reaches it to the one its tail leaves it; the scoring takes the first (the game keeps only a timing point in
       order), the controller's event comes at each (below). */
    bits = b->trig_met;
    /* Every crossing of the line arms the decision 2 s later, whatever its scoring makes of it: the game's trigger
       sends its event 1 to the controller after the scoring (+4029 = clock + 2), the lap out of the garage and a race's
       first crossing from a slot behind the line too. */
    if (b->trig & TRIGGER_FINISH) b->line_check = g_ai_clock + 2.0f;
    /* A finished or disqualified car's crossings are not scored any more, outside a qualifying (the scoring's car test,
       spec_seances 3.3): no lap, split or results line on its way to the pits. */
    if (g_race.race ? b->finished != 0 : b->sess_done && !g_race.qualifying) return;
    if (bits & TRIGGER_SECTOR1) b->s1 |= 1;
    /* Split times for the HUD's BEST SPLIT (spec_hud 7.1); nothing reads them in the driving. */
    /* The time into the lap at a line: the crossing's double less the lap's start, a float, at 53 bits; the lap's start
       the crossing's float. The crossing is the tick's clock less the part of the tick before the line (b->cross_t). */
    if (b->lap_open && (bits & TRIGGER_SECTOR1)) b->cur_split[0] = b->cross_t[1] - g_stamp[index];
    if (b->lap_open && (bits & TRIGGER_SECTOR2)) b->cur_split[1] = b->cross_t[2] - g_stamp[index];
    /* The results' stream (spec_menus_seance_options 3.1): every timing point of the car, the stream's line at the
       clock, its et the crossing's. */
    if (bits & TRIGGER_SECTOR1) results_cross(b->slot, 1, g_clock_s, b->cross_t[1], 0, 0, 0);
    if (bits & TRIGGER_SECTOR2) results_cross(b->slot, 2, g_clock_s, b->cross_t[2], 0, 0, 0);
    if (!(bits & TRIGGER_FINISH)) return;
    tc = b->cross_t[0];
    /* In a race the line only scores a lap once the car has been past the sector 1 line since the green (or past the
       line already), as the game's lap scoring does: a car starting from a grid slot before the line opens its first
       lap there instead of scoring it. Without it, a slot more than 5 s from the line would score a lap at once (half
       the grid of Brianza_JR a lap up). */
    if (g_race.race && !b->s1) {
        b->s1 = 2;
        b->lap_open = 1;
        g_stamp[index] = (float)tc;
        b->lap_fuel = b->fuel;
        return;
    }
    b->s1 |= 2;
    if (!b->lap_open) {
        b->lap_open = 1;
        g_stamp[index] = (float)tc;
        b->lap_fuel = b->fuel;
        /* The lap out of the garage ends here, untimed; outside a race it is a lap of the car's count, as every crossing
           of the line (spec_seances 3.3). */
        if (b->remote) results_lap_pad(b->slot, b->laps);
        results_cross(b->slot, 0, g_clock_s, tc, -1.0f, av->cap > 0 ? b->fuel / av->cap : 0, g_place[index]);
        if (!g_race.race) {
            b->laps++;
            session_done_test(b, tc);
        }
        return;
    }
    {
        float t = tc - g_stamp[index];
        g_stamp[index] = (float)tc;
        /* A remote car whose laps before this machine's join came in its record: its results' lap numbers as its own
           machine's. */
        if (b->remote) results_lap_pad(b->slot, b->laps);
        results_cross(b->slot, 0, g_clock_s, tc, t > 5.0f ? t : -1.0f, av->cap > 0 ? b->fuel / av->cap : 0, g_place[index]);
        if (!(t > 5.0f)) return;
        if (!(b->best > 0) || t < b->best) {
            b->prev_best = b->best > 0 ? b->best : 0;
            b->best = t;
            b->best_split[0] = b->cur_split[0];
            b->best_split[1] = b->cur_split[1];
        }
        b->cur_split[0] = b->cur_split[1] = 0;
        b->last_lap = t;
        b->laps++;
        session_done_test(b, tc);
        if (b->lap_fuel >= b->fuel) b->last_burn = b->lap_fuel - b->fuel;
        b->lap_fuel = b->fuel;
        if (!(av->k > 0) && b->last_burn > 0.3f && b->fuel < b->last_burn && b->state == ST_TRACK) b->want_pit = 1;
        /* The flag (spec_seances 4.3): once anyone has it (phase 8), at the car's crossing; after a timed race's end,
           the car no other car (the player included) equals in laps, else at its TimedRaceNonLeaderLaps-th crossing
           after the end; else at the race's laps. The car asks for the pits 2 s later. */
        /* (A remote car's flag is its machine's: its status comes after its crossing, ai_remote_status.) */
        if (g_race.race && !b->finished && !b->remote) {
            int flag = g_race.checkered || g_ai_flag;
            /* The timed race's end against the crossing's float. */
            if (!flag && g_race.end_clock > 0 && (float)tc >= g_race.end_clock) {
                int i, lead = g_race.player_laps < b->laps;
                for (i = 0; i < g_count && lead; i++)
                    if (i != index && g_bot[i].car && g_bot[i].laps >= b->laps) lead = 0;
                if (lead || ++b->after_end >= g_race.non_leader_laps) flag = 1;
            }
            if (!flag && g_race.laps > 0 && b->laps >= g_race.laps) flag = 1;
            if (flag) {
                b->finished = 1;
                /* The car's request for the pits 2 s later, the clock's double + 2; its finish time the crossing's
                   float less the green's. */
                b->finish_at = (float)(g_clock_s + 2.0);
                b->finish_t = g_race.t_start >= 0 ? (float)tc - g_race.t_start : 0;
                g_ai_flag = 1;
            }
        }
    }
}

/* A uniform u where the game reads its shared table: rand / 32767, as the table holds them (gamerand.h). Before the
   game's generator, (rand() % 10000) / 10000 with newlib's 31 bits; with 15 bits that would favour u < 0.2768. */
float unit_rand(void) {
    return game_rand_u();
}

/* Laps of fuel as the estimate counts them, truncated after taking 0.2 (spec_stands 3.1); 100 when fuel is not
   used. Without an estimate (k = 0) that is 0 laps, as in the game. */
int fuel_laps(float litres) {
    if (!(g_mf > 0)) return 100;
    return (int)(litres * AV->k - 0.2f);
}

int session_laps(void) {
    return g_race.laps > 0 ? g_race.laps : 1000000;
}

/* Season plan (spec_stands 3.2, 3.4 f): the game loads the track's GDB as the event of the season and reads
   PitWindow (laps between stops) and PitStopStrategies (one line per driver: "N - lap,lap...") from its block. The
   installed content only has strategies for the stock cars at Orchard Lake. */

/* Test words "pitstrat=Name_Of_Driver=2_-_4,8" and "pitwindow=N" (autotest.txt; '_' for a space): a strategy line and
   a PitWindow added to the event's, the effect of the season plan seen on any track (no installed event names an
   installed driver). */
static char g_test_strat[256];
static int g_test_window;

void ai_test_season_plan(const char *strat, int window) {
    char *p;
    str_copy(g_test_strat, sizeof(g_test_strat), strat ? strat : "");
    for (p = g_test_strat; *p; p++)
        if (*p == '_') *p = ' ';
    g_test_window = window;
}
void season_plan_read(void) {
    uint8_t *text = 0;
    size_t size = 0;
    const char *p;
    int depth = 0, in_strat = 0, strat_depth = 0;
    g_pit_window = 0;
    g_strat_n = 0;
    if (!g_gdb_path[0] || !read_file(g_gdb_path, &text, &size) || !text) return;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    p = (const char *)text;
    while (*p) {
        char line[256], *c, *eq;
        size_t n = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (n + 1 < sizeof(line)) line[n++] = *p;
            p++;
        }
        while (*p == '\n' || *p == '\r') p++;
        line[n] = 0;
        c = strstr(line, "//");
        if (c) *c = 0;
        str_trim(line);
        if (!line[0]) continue;
        if (line[0] == '{') {
            depth++;
            continue;
        }
        if (line[0] == '}') {
            depth--;
            if (in_strat && depth < strat_depth) in_strat = 0;
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) {
            if (depth == 1 && strcasecmp(line, "PitStopStrategies") == 0) {
                in_strat = 1;
                strat_depth = 2;
            }
            continue;
        }
        *eq = 0;
        str_trim(line);
        {
            char *val = str_trim(eq + 1);
            if (in_strat && depth == strat_depth) {
                if (g_strat_n >= g_strat_room) {
                    g_strat_room = g_strat_room ? 2 * g_strat_room : 32;
                    g_strat = xrealloc(g_strat, sizeof(Strat) * (size_t)g_strat_room);
                }
                str_copy(g_strat[g_strat_n].name, sizeof(g_strat[0].name), line);
                str_copy(g_strat[g_strat_n].val, sizeof(g_strat[0].val), val);
                g_strat_n++;
            } else if (depth == 1 && strcasecmp(line, "PitWindow") == 0) {
                g_pit_window = atoi(val);
            }
        }
    }
    free(text);
    if (g_test_strat[0] && strchr(g_test_strat, '=')) {
        char *eq = strchr(g_test_strat, '=');
        if (g_strat_n >= g_strat_room) {
            g_strat_room = g_strat_room ? 2 * g_strat_room : 32;
            g_strat = xrealloc(g_strat, sizeof(Strat) * (size_t)g_strat_room);
        }
        *eq = 0;
        str_copy(g_strat[g_strat_n].name, sizeof(g_strat[0].name), g_test_strat);
        str_copy(g_strat[g_strat_n].val, sizeof(g_strat[0].val), eq + 1);
        *eq = '=';
        g_strat_n++;
    }
    if (g_test_window > 0) g_pit_window = g_test_window;
}

void ai_set_track_files(const char *gdb_path) {
    str_copy(g_gdb_path, sizeof(g_gdb_path), gdb_path ? gdb_path : "");
}

/* A race plan from the driver's strategy: the first character gives the stops (1, 2, 3, else 4), the next two are
   skipped, then the laps; each lap / the fuel multiplier, truncated; the first stop past 5 laps from the end cuts the
   plan there. 0 without a strategy for this driver. */
static int season_strategy(Bot *b, int L) {
    const char *s = 0, *q;
    int k, n, i;
    for (k = 0; k < g_strat_n; k++) {
        if (strcasecmp(g_strat[k].name, b->name) == 0) s = g_strat[k].val;
    }
    if (!s || !s[0]) return 0;
    n = s[0] == '1' ? 1 : s[0] == '2' ? 2 : s[0] == '3' ? 3 : 4;
    q = s;
    for (k = 0; k < 3 && *q; k++) q++;
    for (i = 0; i < 6; i++) b->plan_lap[i] = L;
    for (i = 0; i < n && i < 5; i++) {
        int lap;
        while (*q && (*q < '0' || *q > '9')) q++;
        if (!*q) break;
        lap = atoi(q);
        while (*q >= '0' && *q <= '9') q++;
        b->plan_lap[i] = g_mf > 0 ? (int)((float)lap / g_mf) : L;
    }
    b->plan_n = n;
    for (i = 0; i < n && i < 5; i++) {
        if (b->plan_lap[i] > L - 5) {
            b->plan_n = i;
            for (k = i; k < 6; k++) b->plan_lap[k] = L;
            break;
        }
    }
    for (i = 0; i < 6; i++) b->plan_end[i] = 0;
    return 1;
}

/* Session plan, at the first update of a session. Race: one relay to the end, stops come from the
   fuel rule. Practice 1, 2, warmup, test: 3 or 4 outings of 3..7 laps. Practice 3, 4: outings ending
   at laps 11, 23, 35, 47 (3 outings once in 25). Qualifying: one stop after lap 3. Every planned stop
   of a non-race session ends an outing. Start fuel (first stop + 2) laps, capped by the tank; a full
   tank with Rules=1 outside the test day. */
void plan_session(Bot *b) {
    AiVeh *const av = veh_sel(b);
    int i, L = session_laps(), kind = g_race.kind;
    float e0;
    for (i = 0; i < 6; i++) {
        b->plan_lap[i] = L;
        b->plan_end[i] = 0;
    }
    b->plan_n = 0;
    b->relay = 0;
    b->n0 = 0;
    b->done = 0;
    b->s1 = 0;
    /* PitWindow + a draw of -1, 0 or 1, kept only with both the fuel and the tyre multipliers at 1. */
    b->window = 0;
    if (g_pit_window > 0 && g_mf == 1.0f && settings_value("Tire Wear Multiplier", 1.0f) == 1.0f)
        b->window = g_pit_window + game_rand() % 3 - 1;
    if (g_race.race) {
        /* One relay to the end unless the season gives this driver a strategy; none with neither fuel nor wear. */
        b->plan_n = 0;
        season_strategy(b, L);
        if (!(g_mf > 0) && settings_value("Tire Wear Multiplier", 1.0f) <= 0) {
            b->plan_n = 0;
            for (i = 0; i < 6; i++) b->plan_lap[i] = L;
        }
    } else if (kind == 5) {
        b->plan_n = 1;
        b->plan_lap[0] = 3;
        b->plan_end[0] = 1;
    } else if (kind == 3 || kind == 4) {
        b->plan_n = game_rand() % 25 == 0 ? 3 : 4;
        for (i = 0; i < b->plan_n; i++) {
            b->plan_lap[i] = 11 + 12 * i;
            b->plan_end[i] = 1;
        }
    } else if (kind == 0 && settings_value("Autocalibrate AI Mode", 0) != 0) {
        /* A test day with Autocalibrate AI Mode: no planned stop, the first at lap 999 999 (spec_stands 2.4), without
           the draws. */
        b->plan_n = 0;
        b->plan_lap[0] = 999999;
    } else {
        int run = 0;
        b->plan_n = 3 + (game_rand() & 1);
        for (i = 0; i < b->plan_n; i++) {
            run += 3 + game_rand() % 5;
            b->plan_lap[i] = run;
            b->plan_end[i] = 1;
        }
    }
    if (b->plan_lap[0] < 1) b->plan_lap[0] = 1;
    e0 = (float)(b->plan_lap[0] + 2) * av->q;
    if (!(g_mf > 0)) e0 = 1.0f;
    if (e0 > av->cap) e0 = av->cap;
    if (av->rules == 1 && kind != 0) e0 = av->cap;
    b->fuel_target = e0;
    b->need_fuel = 1;
    b->plan_ready = 1;
    b->garage_until = 0;
    b->garage_test = 0;
    /* The AI made for the session sets the last phase the car saw to 0: its first tick in the phase 5 is a change of
       phase, which takes it out of its wait (state 0) to its garage's way out (13, no delay). */
    b->green_go = 0;
    /* Its tyres for the session (spec_meteo 6.1): rain tyres at w_on 0.25 or more, here only, never in the pits. */
    if (b->car) {
        phys_state_load(b->car);
        b->compound = phys_ai_session_tyres(weather_wet_on());
        b->wx_back = -1;
        b->wx_asked = 0;
        b->wline = -1.0f;
        phys_ai_tyres(b->tread, b->wg, b->warm, b->wpit);
        phys_state_save(b->car);
    }
}

/* The stop's state of a car of the AI (its pit object's +0x279C as the port's lane states keep it): asked until its
   XPITIN line (lane_entry), then in the lane for its stall, served (and waiting at its stall: ST_STOP), done while it
   drives out of the lane. */
int bot_stop_state(const Bot *o) {
    if (o->state == ST_STOP) return 3;
    if (o->state == ST_PIT && o->outbound && o->lane_entry) return 4;
    if (o->want_pit || o->to_box) return o->lane_entry ? 2 : 1;
    return 0;
}

/* Car j (-1 the player's car, else the field's car j) as a car of b's pit: 0 when it is not one. */
int stall_mate(const Bot *b, int j, StallMate *m) {
    const Bot *o = 0;
    float at[3];
    int k, placed;
    memset(m, 0, sizeof(*m));
    if (j < 0) {
        if (g_ai_no_player || b == &g_bot[PL_ID] || g_pl_pit != b->team) return 0;
        m->who = PL_ID;
        if (g_pl_ai && g_bot[PL_ID].car) {
            o = &g_bot[PL_ID];
        } else {
            /* The human player's car: its stop's state and fuel as race.c gives them (AiRace), its laps per litre the
               player's car's (the HUD's estimate), its place while he drives. */
            m->stop = g_race.player_stop;
            m->fuel = g_race.player_fuel;
            m->k = g_veh0.k;
            placed = pl_place(at);
            for (k = 0; k < 3; k++) at[k] -= b->stall[k];
            m->d2 = placed ? at[0] * at[0] + at[1] * at[1] + at[2] * at[2] : 1.0e12f;
            m->at_stall = m->d2 < g_veh0.len * g_veh0.len;
            return 1;
        }
    } else {
        o = &g_bot[j];
        if (o == b || o->booted || o->team != b->team) return 0;
        m->who = j;
    }
    m->stop = bot_stop_state(o);
    m->fuel = o->fuel;
    m->k = veh_of(o)->k;
    for (k = 0; k < 3; k++) at[k] = (o->car ? o->cgw[k] : o->pos[k]) - b->stall[k];
    m->d2 = at[0] * at[0] + at[1] * at[1] + at[2] * at[2];
    m->at_stall = m->d2 < veh_of(o)->len * veh_of(o)->len;
    m->leaving = o->state == ST_PIT && o->outbound && (o->exit_phase == 10 || o->exit_phase == 19);
    return 1;
}

/* Its laps of fuel as the game counts them: trunc(F k - 0.2), 100 without fuel use. */
static int mate_fuel_laps(const StallMate *m) {
    if (!(g_mf > 0)) return 100;
    return (int)(m->fuel * m->k - 0.2f);
}

/* The journal's lines of the shared stall ("stall:"), with the others of the AI's journal. */
void stall_note(const Bot *b, const char *what) {
    char line[320];
    size_t n;
    int who = (int)(b - g_bot);
    if (who == PL_ID) n = (size_t)snprintf(line, sizeof(line), "stall: t=%.2f player %s", g_ai_clock, what);
    else n = (size_t)snprintf(line, sizeof(line), "stall: t=%.2f ai%d %s", g_ai_clock, who, what);
    if (n >= sizeof(line)) n = sizeof(line) - 1;
    if (g_reloc_len + n + 2 > sizeof(g_reloc_buf)) return;
    memcpy(g_reloc_buf + g_reloc_len, line, n);
    g_reloc_len += n;
    g_reloc_buf[g_reloc_len++] = '\n';
    g_reloc_buf[g_reloc_len] = 0;
}

const char *mate_name(int who, char *buf, size_t cap) {
    if (who == PL_ID) snprintf(buf, cap, "the player's car");
    else snprintf(buf, cap, "ai%d", who);
    return buf;
}

/* ~Shared Stall Waits A Lap (port.h; PORTING "AI: two cars of one stall"): the game lets a car decide its stop while
   another car of its pit is in the lane for their stall, served there or standing on it (its queue holds only for a
   stop asked and not yet in the lane, decide_pit), and its approach ignores a car standing at its own stall, so the
   second car drives into the first. With the choice, a car whose decision has just asked for its stop (want_pit set by
   decide_pit or yel_pit_decision) while another car of its pit has asked for its own, is in the lane for the stall, is
   served or waits there, stands on the stall or is on its way out of it, asks nothing at this crossing: it decides
   again at the next one, a lap later. Not when its stop ends its session (a race's flag taken, a session's lap limit
   outside a race: it parks), nor when its fuel does not reach one more lap by the game's own estimate (f the laps of
   fuel 2 s past the line: coming in now it drives about one lap to its stall, a lap later about two; f >= 2 is F k >=
   2.2 laps): then it comes in, and the lane's hold (hold_for_stall) keeps it short of its stall while the stall is
   taken. f the car's laps of fuel (fuel_laps, its own vehicle selected). */
void stall_wait_lap(Bot *b, int f) {
    StallMate sm;
    char text[240], name[32];
    int j;
    if (!b->want_pit || !port_on(PORT_SHARED_STALL_WAITS)) return;
    if (g_race.race ? b->finished != 0 : b->sess_done) return;
    if (f < 2) return;
    for (j = -1; j < g_count; j++) {
        if (!stall_mate(b, j, &sm)) continue;
        if ((sm.stop >= 1 && sm.stop <= 3) || sm.at_stall || sm.leaving) {
            b->want_pit = 0;
            snprintf(text, sizeof(text), "waits a lap: %s of its pit (%d) has its stop (state %d%s%s), %d laps of fuel",
                     mate_name(sm.who, name, sizeof(name)), b->team, sm.stop, sm.at_stall ? ", at the stall" : "",
                     sm.leaving ? ", leaving it" : "", f);
            stall_note(b, text);
            return;
        }
    }
}

/* ~AI Weather Tyre Stops (port.h; PORTING "AI: rain tyres at a stop (the port's choice ~AI Weather Tyre Stops)"). The
   game's AI takes its rain compound at the session's preparation only (the last Wet Compound at w_on >=
   0.25, else its dry one; spec_meteo 6.1) and keeps it whatever the weather does. With the choice, an AI car (the
   player's under the AI too) changes at a stop between its dry compound and the rain compound the preparation would take
   (the game's names: Intermediate, Wet or Monsoon Compound), by three rules read from the files:
   - the tyre that grips more: the other compound is wanted only while its AI grip at the track's wetness on the path is
     the larger (spec_ia_pneus 3.4: AIGripMult x (D + (H - D) w), DryLatLong and WetLatLong of the TBC; the track's
     AIDryGrip to AIWetGrip factor is common to both). The two lines cross at the wetness where the rain tyre starts to
     win (0.27 for the one installed rain tyre, RallyWorld's SafetyCar_FiaGT, against its Soft Compound; the game's
     preparation takes it from 0.25); a TBC without a rain name never changes, nor one whose rain tyre grips less;
   - the stop pays (wx_pays): the time the better tyre gains over the laps left exceeds the stop's cost, so that a
     wetness near the crossing, or the last laps of a race, send nobody in;
   - the driver: its Aggression (its talent file's, which the game reads for the AI; a its share, 0..1) asks the gain to
     cover the stop (1 + WX_MARGIN a) times before rain tyres and (1 + WX_MARGIN (1 - a)) times before dry ones: the bold
     stay out longer on slicks as the rain comes and go back to them sooner as it dries, the careful the other way. */
#define WX_MARGIN 1.0f

/* The AI grip of compound k of vehicle v at the wetness w (spec_ia_pneus 3.4, without the track's common factor); with
   ~Slicks In The Wet a slick's at the speed spd (m/s, the car's lap's mean speed: wx_speed) and the road's water at w,
   as its tyre and its tables take it (phys_slick_table_ratio). */
static float wx_grip(const AiVeh *v, int k, float w, float spd) {
    float g = v->cmp[k].d + (v->cmp[k].h - v->cmp[k].d) * w;
    if (v->cmp[k].sw && w > 0) g *= phys_slick_table_ratio(w, phys_slick_water(w), v->cmp[k].sw_g, v->cmp[k].sw_s, spd);
    return g;
}

/* The car's mean speed over its last lap (the AIW's reference lap before it has one): the speed the weather's choice
   weighs a slick's wet grip at. */
static float wx_speed(const Bot *b) {
    float T = b->last_lap > 5.0f ? b->last_lap : ai_ref_lap(), L = track_lap_length();
    return T > 1.0f && L > 1.0f ? L / T : 0;
}

/* The wetness of car b's line (~Dry Line: what its wheels met over its last lap's length; else, and before it has
   rolled, the game's w_on), for its once-a-second grip, its tables and its weather's tyres. */
float line_wet_of(const Bot *b) {
    return water_surface_present() && b->wline >= 0.0f ? b->wline : weather_wet_on();
}

/* The compound car b would rather have at the wetness w, -1 to keep its own: on a dry compound the rain one of the
   preparation, on a rain compound the dry one it had (wx_back), else the preparation's dry one; when it grips more. */
static int wx_want(const Bot *b, const AiVeh *v, float w) {
    int k = b->compound, to;
    if (!v->cmp || k < 0 || k >= v->ncmp) return -1;
    if (v->cmp[k].rain) to = b->wx_back >= 0 && b->wx_back < v->ncmp ? b->wx_back : v->cmp_dry;
    else to = v->cmp_wet;
    if (to < 0 || to >= v->ncmp || to == k || v->cmp[to].rain == v->cmp[k].rain) return -1;
    if (!(wx_grip(v, to, w, wx_speed(b)) > wx_grip(v, k, w, wx_speed(b)))) return -1;
    return to;
}

/* The laps left to the car when it decides (2 s past the line): in a race to the flag (a timed race: the time left over
   the reference lap, if fewer), outside one to its outing's planned stop (decide_pit's record, a lap earlier in a
   qualifying). */
static float wx_laps_left(const Bot *b) {
    float R;
    if (!g_race.race) return (float)(b->plan_lap[b->relay < 6 ? b->relay : 5] - (g_race.qualifying ? 1 : 0) - b->laps);
    R = (float)(session_laps() - b->laps);
    if (g_race.laps <= 0 && g_race.t_end > g_race.t_start && ai_ref_lap() > 1.0f) {
        float r = (g_race.t_end - g_ai_clock) / ai_ref_lap();
        if (r < R) R = r;
    }
    return R;
}

/* No stop that does not pay: with R laps left at the decision the car drives this lap to its stall and R - 1 laps on
   the new tyres. Each set's grip is the AI's as the game computes it (spec_ia_pneus 3.3, 3.4): the fitted set at its
   wear (its wear curve's grip WG) and its warm-up (Theta0 + (1 - Theta0) Theta), the new set new but cold (Theta0 of its
   TBC, as the fitting leaves it; it warms in a few laps, so the gain is counted low), each times its compound's grip at
   the wetness. The gain a lap is the whole last lap T (on its tyres, about this wetness; the AIW's reference lap before
   it has one) scaled by the grip, a speed going as the square root of the grip: T (1 - sqrt(G_now / G_new)); the stop
   costs the pit branch at the lane's limit against the same length at its lap's mean speed (track_lap_length / T), plus
   the four tyres' fixed time (TireTime[1]). The stop is asked when (R - 1) x gain > cost x the driver's margin: near
   the end of a race, or for a compound that gains little, the car stays out (it still takes the wanted compound at a
   stop it makes for another reason, weather_service). */
static int wx_pays(const Bot *b, const AiVeh *v, int to, float w, float R, float *gain_out, float *cost_out) {
    float T = b->last_lap > 5.0f ? b->last_lap : ai_ref_lap(), L = track_lap_length(), lane = 0;
    float gf = 0, gt = wx_grip(v, to, w, wx_speed(b)) * v->cmp[to].cold, gain, cost = v->tire4, vmean, c0 = v->cmp[b->compound].cold;
    int i;
    *gain_out = *cost_out = 0;
    for (i = 0; i < 4; i++) gf += 0.25f * b->wg[i] * (b->warm[i] >= 1.0f ? 1.0f : c0 + (1.0f - c0) * b->warm[i]);
    gf *= wx_grip(v, b->compound, w, wx_speed(b));
    if (!(T > 1.0f) || !(gf > 0) || !(gt > 0)) return 0;
    gain = T * (1.0f - sqrtf(gf / gt));
    for (i = 0; g_lane_d && i < g_geo_n; i++) {
        if (g_lane_d[i] > lane) lane = g_lane_d[i];
    }
    vmean = L > 1.0f ? L / T : 0;
    if (lane > 0 && g_pit_ms > 0 && vmean > g_pit_ms) cost += lane * (1.0f / g_pit_ms - 1.0f / vmean);
    {
        /* The driver's margin (WX_MARGIN above). */
        float a = b->aggr / 0.95f;
        if (a < 0) a = 0;
        if (a > 1.0f) a = 1.0f;
        cost *= 1.0f + WX_MARGIN * (v->cmp[to].rain ? a : 1.0f - a);
    }
    *gain_out = gain;
    *cost_out = cost;
    return (R - 1.0f) * gain > cost;
}

/* The journal's lines of the weather's tyres ("wxtyre:"), with the others of the AI's journal. */
static void wx_note(const Bot *b, const char *what) {
    char line[320];
    size_t n;
    int who = (int)(b - g_bot);
    if (who == PL_ID) n = (size_t)snprintf(line, sizeof(line), "wxtyre: t=%.2f player lap %d %s", g_ai_clock, b->laps, what);
    else n = (size_t)snprintf(line, sizeof(line), "wxtyre: t=%.2f ai%d lap %d %s", g_ai_clock, who, b->laps, what);
    if (n >= sizeof(line)) n = sizeof(line) - 1;
    if (g_reloc_len + n + 2 > sizeof(g_reloc_buf)) return;
    memcpy(g_reloc_buf + g_reloc_len, line, n);
    g_reloc_len += n;
    g_reloc_buf[g_reloc_len++] = '\n';
    g_reloc_buf[g_reloc_len] = 0;
}

/* The decision 2 s past the line (decide_pit, after the game's rules, inside its pit's queue and before the shared
   stall's lap): a car whose rules left it out asks for its stop when its weather wants the other compound and the stop
   pays. Its vehicle's crew must change the four tyres ([PITMENU] lines for every wheel, not DamagedTiresOnly). */
static void weather_tyres(Bot *b) {
    const AiVeh *v = veh_of(b);
    float w, R, gain, cost;
    char text[240];
    int to;
    if (b->want_pit || !port_on(PORT_AI_WEATHER_TYRES) || v->tire_mask != 15 || v->damaged_only) return;
    if (g_race.race ? b->finished != 0 : b->sess_done) return;
    w = line_wet_of(b);
    to = wx_want(b, v, w);
    if (to < 0) return;
    R = wx_laps_left(b);
    if (!wx_pays(b, v, to, w, R, &gain, &cost)) {
        snprintf(text, sizeof(text), "stays out on %s (%s %.3f wants %s): %.1f laps left, %.2f s a lap at most against the stop's %.1f s",
                 v->cmp[b->compound].name, water_surface_present() ? "line w" : "w_on", w, v->cmp[to].name, R, gain, cost);
        wx_note(b, text);
        return;
    }
    b->want_pit = 1;
    b->wx_asked = 1;
    snprintf(text, sizeof(text), "asks for its stop: %s for %s (%s %.3f), %.1f laps left, %.2f s a lap at most against the stop's %.1f s",
             v->cmp[to].name, v->cmp[b->compound].name, water_surface_present() ? "line w" : "w_on", w, R, gain, cost);
    wx_note(b, text);
}

/* At its stall (begin_stop, the car loaded; before the service's time and its start): whatever asked for the stop, a car
   whose weather wants the other compound has it on its four wheels (the player's car under the AI through its crew's
   compound of each wheel, as the player's menu sets it: phys_pit_tyre, so that the car keeps it). */
static void weather_service(Bot *b) {
    const AiVeh *v = veh_of(b);
    char text[240];
    int to, w;
    if (!port_on(PORT_AI_WEATHER_TYRES) || v->tire_mask != 15 || v->damaged_only) {
        b->wx_asked = 0;
        return;
    }
    to = wx_want(b, v, line_wet_of(b));
    if (to < 0) {
        if (b->wx_asked) wx_note(b, "at its stall: its weather no longer wants other tyres, its own kept");
        b->wx_asked = 0;
        return;
    }
    if (v->cmp[to].rain) b->wx_back = b->compound;
    phys_ai_fit_compound(to);
    if (b == &g_bot[PL_ID]) {
        for (w = 0; w < 4; w++) phys_pit_tyre(w, to);
    }
    snprintf(text, sizeof(text), "at its stall: %s fitted for %s (%s %.3f)%s", v->cmp[to].name, v->cmp[b->compound].name,
             water_surface_present() ? "line w" : "w_on", line_wet_of(b),
             b->wx_asked ? "" : ", at a stop asked for another reason");
    wx_note(b, text);
    b->compound = to;
    b->svc_mask = 15;
    b->wx_asked = 0;
}

/* Decision 2 s after a line crossing. Fuel: stop when the laps of fuel are at most 2 plus the teammates carrying as
   little or less, and fewer than the laps left. Plan: the lap of the current relay is reached (one lap earlier in
   qualifying). In the session's phase 8 (a session over, a race's flag out) the car asks for the pits instead: finished
   at that crossing, it drives the rest of its lap to its stall, then its garage; a race's car that crossed just before
   the leader's flag asks too, is served and goes on. The pit's queue (spec_stands 3.4 a and b): every other car of its
   pit (stall_mate: the field's and the player's car, whoever drives it, whatever its state) whose laps of fuel are at
   most its own raises its fuel threshold by one; one whose stop is asked and not yet in the lane (state 1) makes it
   decide nothing at this crossing. */
void decide_pit(Bot *b) {
    StallMate sm;
    int f, m = 0, j, R;
    if (b->want_pit || b->to_box || b->state != ST_TRACK) return;
    if (g_race.phase == 8) {
        b->want_pit = 1;
        return;
    }
    f = fuel_laps(b->fuel);
    for (j = -1; j < g_count; j++) {
        if (!stall_mate(b, j, &sm)) continue;
        if (mate_fuel_laps(&sm) <= f) m++;
        if (sm.stop == 1) {
            char text[160], name[32];
            snprintf(text, sizeof(text), "decides nothing: %s of its pit (%d) has asked for its stop (the game's queue)",
                     mate_name(sm.who, name, sizeof(name)), b->team);
            stall_note(b, text);
            return;
        }
    }
    R = session_laps() - b->laps;
    if (f <= m + 2 && f < R) b->want_pit = 1;
    if (b == &g_bot[PL_ID]) {
        /* The player's car: the fuel rule alone (spec_controle_ia 4.3), its queue left for the pits (14); the port's
           weather tyres as the field's. */
        weather_tyres(b);
        stall_wait_lap(b, f);
        if (!b->want_pit) b->wx_asked = 0;
        if (b->want_pit && b->ystat == 10) b->yel = 14;
        return;
    }
    {
        /* The record of the current relay, the last one too (the game reads record j whatever j): the records past the
           planned stops hold the session's lap limit, so a qualifying's second outing comes in a lap before its limit;
           a practice's last outing (no limit) never by this rule. Then a car finished or disqualified comes in (status
           1 or 3: a session's lap limit reached outside a race). */
        int due = b->plan_lap[b->relay < 6 ? b->relay : 5] - (g_race.qualifying ? 1 : 0);
        if (due <= b->laps) b->want_pit = 1;
        if (g_race.race ? b->finished == 1 : b->sess_done) b->want_pit = 1;
    }
    {
        /* Tyres: one wheel's wear grip under its AIPitThreshold. Damage: the mechanical state that says pit
           (spec_degats_ia). With a PitWindow W (laps since the last stop d): the damage counts only while d < W - 5,
           and the window itself sends the car in at d >= W - 1 if the fuel does not reach the end. */
        int worn = 0, k, d = b->laps - b->n0;
        for (k = 0; k < 4; k++) {
            if (b->wg[k] < b->wpit[k]) worn = 1;
        }
        if (b->window <= 0) {
            if (b->mech == 1 || worn) b->want_pit = 1;
        } else if ((f < R && d >= b->window - 1) || worn || (b->mech == 1 && d < b->window - 5)) {
            b->want_pit = 1;
        }
    }
    /* Pits open under a caution: the caution rules too; a car of the queue keeps the file law on its way in. */
    if (g_ai_yel.state == 4) yel_pit_decision(b);
    /* ~AI Weather Tyre Stops: the weather's tyres, when nothing above asked for the stop. */
    weather_tyres(b);
    stall_wait_lap(b, f);
    if (!b->want_pit) b->wx_asked = 0;
    if (b->want_pit && b->ystat == 10) b->yel = 14;
}

/* Litres for the next relay (at the arrival): a relay j with j + 1 <= N (N the planned stops) is not the last, the fuel
   reaches the record j + 1 + 1.5 laps; the record N is the session's lap limit (every record past the planned ones
   keeps it), so the last planned stop of a practice or the first of a qualifying fills for the session's end: a full
   tank without a lap limit. The last relay (j = N): to the flag + 1.5 laps in a race, to its own record outside one.
   Between 3 and 9000 laps, capped by the tank. */
static float relay_fuel(const Bot *b) {
    AiVeh *const av = veh_sel(b);
    float laps;
    if (b->relay + 1 <= b->plan_n) laps = (float)(b->plan_lap[b->relay + 1] - b->laps) + 1.5f;
    else if (g_race.race) laps = (float)(session_laps() - b->laps) + 1.5f;
    else laps = (float)(b->plan_lap[b->relay < 6 ? b->relay : 5] - b->laps);
    if (laps < 3.0f) laps = 3.0f;
    if (laps > 9000.0f) laps = 9000.0f;
    laps *= av->q;
    /* Set through the fuel menu (spec_stands 3.8): the nearest step of FuelRange (min, step, count), at most the
       tank. */
    {
        float lo = phys_hdv("GENERAL", "FuelRange", 0, 0), step = phys_hdv("GENERAL", "FuelRange", 1, 0);
        int count = (int)phys_hdv("GENERAL", "FuelRange", 2, 0), k;
        if (step > 0 && count > 1) {
            k = (int)floorf((laps - lo) / step + 0.5f);
            if (k < 0) k = 0;
            if (k > count - 1) k = count - 1;
            laps = lo + (float)k * step;
        }
    }
    return laps < av->cap ? laps : av->cap;
}

/* What the crew does at the stall (spec_stands 3.8): the wheels of the tyre lines (DamagedTiresOnly: only a tread
   under 0.05 or a wheel gone), plus any such wheel anyway (Smart Pitcrew); the repair the damage needs (1 bodywork
   or a wing, 2 the suspension or a wheel), at most the [PITMENU] Damage options. */
/* The plan of a stop for a car of vehicle v (service_plan's; the crew's plan of the tyres before the stop reads it too,
   ai_crew_stop: nothing written). */
void service_plan_of(const Bot *b, const AiVeh *v, int *mask, int *repair) {
    const AiVeh *const av = v;
    int m = av->tire_mask, w, need = 0, bad = 0, smart = settings_value("Smart Pitcrew", 1.0f) > 0;
    for (w = 0; w < 4; w++) {
        if (b->tread[w] < 0.05f) bad |= 1 << w;
    }
    if (b->wheels_off > 0) bad |= 15;
    if (av->damaged_only) m &= bad;
    if (smart) m |= bad;
    if (b->mech >= 1 || b->dmg_x > 0) need = 1;
    if (b->wheels_off > 0) need = 2;
    if (need > av->dmg_opts) need = av->dmg_opts;
    *mask = m & 15;
    *repair = need > 0 ? need : 0;
}

static void service_plan(Bot *b, int *mask, int *repair) {
    service_plan_of(b, veh_sel(b), mask, repair);
}

/* Service time: fuel, the tyres changed and the repair, each split into a part done alongside the rest and a part in
   sequence. The time is the longest concurrent part plus all the sequential parts. Tyres: TireTime[0] for one or two,
   [1] for more, plus the longest of TireTime[2] w^4 per tyre (w = asin(v)/pi + 0.5); the concurrent candidate is
   1 + TireTime[3] of it. Damage: DamageTime[0], at least a wing's replacement when one is gone, and with the
   suspension DamageTime[2] x the severity (1 with a wheel gone), plus DamageTime[1] u. */
static float service_time(Bot *b, float from, float to, int mask, int repair) {
    AiVeh *const av = veh_sel(b);
    float conc = 0, seq = 0, worst = 0, bp;
    int w, n = 0;
    b->svc_be = b->svc_bp = b->svc_bd = 0;
    b->svc_susp = 0;
    b->svc_flow_dt = 0;
    if (to > from) {
        /* The draw u sets both the fuel's time and the start of its flow (FuelTime[2] + u FuelTime[1] after the
           service's start). */
        float u = unit_rand(), be = (to - from) / av->fill + av->insert + av->remove + u * av->fuel_rand;
        if (av->fuel_conc * be > conc) conc = av->fuel_conc * be;
        seq += (1.0f - av->fuel_conc) * be;
        b->svc_be = be;
        b->svc_flow_dt = av->insert + u * av->fuel_rand;
    }
    for (w = 0; w < 4; w++) {
        float v, u, d;
        if (!((mask >> w) & 1)) continue;
        n++;
        v = unit_rand() * 2.0f - 1.0f;
        u = sim_asinf(v) / 3.14159265f + 0.5f;
        d = av->tire_rand * u * u * u * u;
        if (d > worst) worst = d;
    }
    b->svc_tyres = 0;
    if (n > 0) {
        bp = worst + (n <= 2 ? av->tire2 : av->tire4);
        b->svc_tyres = bp;
        b->svc_bp = bp;
        if (1.0f + av->tire_conc * bp > conc) conc = 1.0f + av->tire_conc * bp;
        seq += (1.0f - av->tire_conc) * bp;
    }
    if (repair > 0) {
        float bd = av->dmg_t[0], sev = b->wheels_off > 0 ? 1.0f : 0;
        int wing = 0;
        float susp = 0;
        /* The car is loaded: begin_stop runs inside its step. */
        phys_damage_state(&wing, &susp);
        if (!(b->wheels_off > 0)) sev = susp;
        if (wing) bd = sim_fmaxf(bd, sim_fmaxf(av->fwing_t, av->rwing_t));
        if (repair >= 2) bd = sim_fmaxf(bd, av->dmg_t[2] * sev);
        bd += av->dmg_t[1] * unit_rand();
        b->svc_bd = bd;
        b->svc_susp = repair >= 2 ? sev : 0;
        if (av->dmg_t[3] * bd > conc) conc = av->dmg_t[3] * bd;
        seq += (1.0f - av->dmg_t[3]) * bd;
    }
    return conc + seq;
}

/* Another car of the lane's register closing in the pit lane behind this stall, within 55 m and above 2 m/s. The
   register (from every car's waypoint step) holds the human player too while his waypoint is on the pit branch (player:
   pl_register), and the player's car under the AI as an AI car. */
int lane_busy_behind(const Bot *b, const float *player, float player_speed) {
    float fx, fz;
    int j;
    heading_fwd(b->stall_yaw, &fx, &fz);
    for (j = 0; j <= g_count; j++) {
        const float *pos;
        float sp, along, dx, dz;
        if (j < g_count || g_pl_ai) {
            const Bot *o = &g_bot[j < g_count ? j : PL_ID];
            /* A car past the exit's line is out of the lane's register. */
            if (o == b || o->state != ST_PIT || o->lane_out || (j == g_count && !o->car)) continue;
            pos = o->pos;
            sp = o->speed;
        } else {
            if (!player) continue;
            pos = player;
            sp = player_speed;
        }
        dx = pos[0] - b->stall[0];
        dz = pos[2] - b->stall[2];
        along = dx * fx + dz * fz;
        if (along > -55.0f && along < 0 && sp > 2.0f && fabsf(-dx * fz + dz * fx) < 8.0f) return 1;
    }
    return 0;
}

/* ~Session End Like A Race (port.h, the user's choice): outside a race, once the session is over (phase 8), one of the
   field's cars coming out of the lane asks for the pits at once (advance), so every car finishes the lap it is on, comes
   in and parks. The player's car under the AI keeps the game's rule (spec_stands 12.5). */
int end_like_race(const Bot *b) {
    return !g_race.race && g_race.phase == 8 && b != &g_bot[PL_ID] && port_on(PORT_SESSION_END_LIKE_RACE);
}

/* The end of a session outside a race (phase 8) holds a field's car that has not left its garage: it no longer goes out
   (garage_exit, exit_push), whatever ~Session End Like A Race. The real game (the user's check of spec_stands 12.3
   point 1, a practice as short as the rules allow, 12 AIs and more, 3 minutes past the end): a car that has not left
   its garage when the session ends cancels its outing and does not move. The functions read give no such guard (the
   garage's exit test reads no phase nor end time, the controller's state 13 neither; spec_stands 12.8): the rule is the
   observation's, which beats the reading. The player's car under the AI keeps the game's rule (handed over in its
   garage after the end, it goes out: the player's command). */
static int end_holds_garage(const Bot *b) {
    return !g_race.race && g_race.phase == 8 && b != &g_bot[PL_ID];
}

/* Test word "exitpush=D" (port tool; PORTING "AI: a car pushed off its garage's exit (the game's rule)"): outside a
   race, a car waiting in its garage (its garage exit allowed apart from the game's exit test) leaves it at once when an
   AI car coming down the lane on the pit branch, above 2 m/s, is D to D + 2 m behind its stall along the stall's
   heading and within 8 m of it aside (lane_busy_behind's frame), so that the two meet at the garage's exit. Reads the
   other cars, writes only this one; a "lane: exitpush" line in the journal. */
static float g_exit_push;

void ai_test_exitpush(float gap) {
    g_exit_push = gap;
}

int exit_push(const Bot *b) {
    float fx, fz;
    int j;
    if (!(g_exit_push > 0) || g_race.race || b->done || g_ai_clock < b->garage_until || end_holds_garage(b)) return 0;
    heading_fwd(b->stall_yaw, &fx, &fz);
    for (j = 0; j < g_count; j++) {
        const Bot *o = &g_bot[j];
        float dx, dz, along;
        if (o == b || o->state != ST_PIT || o->lane_out || o->leaving || o->speed < 2.0f) continue;
        dx = o->pos[0] - b->stall[0];
        dz = o->pos[2] - b->stall[2];
        along = dx * fx + dz * fz;
        if (along <= -g_exit_push && along > -g_exit_push - 2.0f && fabsf(-dx * fz + dz * fx) < 8.0f) {
            char d[80];
            snprintf(d, sizeof(d), "ai%d %.1f m behind at %.1f m/s", j, -along, o->speed);
            lane_note(b, "exitpush", d);
            return 1;
        }
    }
    return 0;
}

/* Garage exit outside a race, tested every 4 s once the garage hold is over (state 13). In the last quarter of the
   session the cars go out one by one 18 s apart; any test that does not give that is a 1 in 40 draw. First of all, no
   exit while a car of the lane's register comes along the lane within 55 m behind above 2 m/s, one going to its garage
   left out (the test of a car leaving its stall, lane_busy_behind; no draw then). */
int garage_exit(Bot *b, float clock, const float *player, float player_speed) {
    float span, prog;
    if (end_holds_garage(b)) return 0;
    if (b->done || clock < b->garage_until || clock < b->garage_test) return 0;
    b->garage_test = clock + 4.0f;
    if (lane_busy_behind(b, player, player_speed)) return 0;
    if (session_laps() <= b->laps + 2) return 0;
    span = (g_race.t_end > g_race.t_start) ? g_race.t_end - g_race.t_start : 3600.0f;
    if (span > 3600.0f) span = 3600.0f;
    if (span < 1.0f) span = 1.0f;
    prog = (clock - g_race.t_start) / span;
    /* From 75 % of the session (past its end the car is held, end_holds_garage, though nothing in the game's exit test
       reads the phase, the end time or the exit light), a car goes out 18 s after the last exit allowed; within those
       18 s it still has the 1 in 40 draw of the rest of the session (the spacing's sure exit needs a session under
       about 72 s, spec_stands 3.10 point 5). */
    if (prog >= 0.75f && clock - g_last_out > 18.0f) {
        g_last_out = clock;
        return 1;
    }
    if (game_rand() % 40 == 0) {
        g_last_out = clock;
        return 1;
    }
    return 0;
}

/* World x, z of the car's AIW point: the origin plus Q in its body axes. */
void bot_ref(const Bot *b, float out[2]) {
    float q[2];
    phys_aiw_q(b->front_z, q);
    out[0] = b->pos[0] + q[0] * b->rot[0] + q[1] * b->rot[6];
    out[1] = b->pos[2] + q[0] * b->rot[2] + q[1] * b->rot[8];
}

/* A finished car that reaches its stall ends its race in its garage. */
void park_home(Bot *b, const char *why) {
    float from[3];
    memcpy(from, b->pos, sizeof(from));
    b->state = ST_GARAGE;
    b->speed = 0;
    b->to_box = 0;
    b->want_pit = 0;
    b->leaving = 0;
    b->yaw = b->home_yaw;
    yaw_rot(b->yaw, b->rot);
    b->stall_d = 0;
    phys_place_aiw(b->home, b->yaw, b->front_z);
    phys_halt();
    phys_pose(b->pos, b->rot);
    if (why) ai_reloc_note(bot_who(b), why, from, b->pos, 0);
}

/* Outside a race, the service at the stall over: the car goes to its garage (state 12, placed in its garage at the next
   tick; a car finished or out of relays waits there, state 0, for good), off its jacks, the crew's work owed to its
   next step (fuel, tyres, repair: begin_stop). The car's buffer is the live car for the move (as the jacks' step),
   saved after it. */
void serve_home(Bot *b) {
    static const float down[4] = {0, 0, 0, 0};
    if (!b->car) {
        b->state = ST_GARAGE;
        b->svc_jacks = 0;
        return;
    }
    phys_state_use(b->car);
    if (b->svc_jacks) phys_ai_jacks(down);
    b->svc_jacks = 0;
    /* The end of the service sets the tank to the target, the flow having reached it. */
    if (b->svc_flow) {
        phys_set_fuel(b->fuel_target > 0 ? b->fuel_target : veh_of(b)->cap);
        b->fuel = phys_fuel();
    }
    park_home(b, "garage-service");
    phys_state_save(b->car);
    /* The player's car with its scoring status not 0 (a session over, a qualifying's laps done): event 6 hands it back
       to the player in its garage. With status 0 (a stop for fuel before the end) the AI keeps it there, waiting for
       the rest of the session (begin_stop). */
    if (b == &g_bot[PL_ID] && g_race.player_status != 0) g_pl_home = 1;
}

/* The pit jacks of a service at time t since it began, A and B the tyre times of one or two
   wheels and of more (TireTime[0] and [1]); each lift goes from 0 to 0.096 m in 0.6 s:
   - all four tyres or the front pair asked: the front wheels from 0.2 s, down at A;
   - all four or the rear pair: the rear wheels from B - A + 1.0 s, down at B;
   - the left pair or a left wheel: the left wheels from B - A + 0.6 s, down at B;
   - the right pair or a right wheel: the right wheels from 0.6 s, down at A;
   and nothing once the tyres' part of the service is over (their time and its random delay). The law is the game's as
   it stands: with one left tyre asked, B - A + 0.6 s can come after the end of that part, and the car is never
   lifted. The tyre lines are the service's: the vehicle's offered ones (tire_menu) for an AI's own stop, those the player's
   service applied for a service the AI took over (svc_lines). */
int svc_menu(const Bot *b, const AiVeh *v) {
    return b->svc_kept ? b->svc_lines : v->tire_menu;
}

void jack_lifts(const AiVeh *v, int menu, float t, float tyres, float l[4]) {
    const float up = 0.096f, a = v->tire2, bb = v->tire4;
    float r;
    l[0] = l[1] = l[2] = l[3] = 0;
    if (!(t < tyres)) return;
    if ((menu & 3) && t < a) {
        r = (t - 0.2f) / 0.6f;
        if (r > 0) l[0] = l[1] = up * sim_fminf(r, 1.0f);
    }
    if ((menu & 5) && t < bb) {
        r = (t - (bb - a + 1.0f)) / 0.6f;
        if (r > 0) l[2] = l[3] = up * sim_fminf(r, 1.0f);
    }
    if ((menu & (8 | 32 | 128)) && t < bb) {
        r = (t - (bb - a + 0.6f)) / 0.6f;
        if (r > 0) l[0] = l[2] = up * sim_fminf(r, 1.0f);
    }
    if ((menu & (16 | 64 | 256)) && t < a) {
        r = (t - 0.6f) / 0.6f;
        if (r > 0) l[1] = l[3] = up * sim_fminf(r, 1.0f);
    }
}

/* Each wheel's lifted window of a car's service as jack_lifts lifts it (the port's animated crew: the clock its lift is
   full, the clock it drops: the end of its line or of the tyres' part), for the tyres of mask; a wheel not changed keeps
   down <= up; lifted[w]: the law lifts it (one left tyre asked can leave it down: then the tyres' part as its window).
   The law starts svc_jack_delay after the service (0 but with a crew set's TyresAfterFuel). */
void bot_jack_windows(const Bot *b, int mask, float up[4], float down[4], int lifted[4]) {
    const AiVeh *v = veh_of(b);
    const float a = v->tire2, bb = v->tire4, T = b->svc_t0 + b->svc_jack_delay, end = T + b->svc_tyres;
    const int menu = svc_menu(b, v);
    int w;
    for (w = 0; w < 4; w++) {
        up[w] = 1e9f;
        down[w] = -1e9f;
        lifted[w] = 0;
    }
    if (!(b->svc_tyres > 0)) {
        for (w = 0; w < 4; w++) up[w] = down[w] = 0;
        return;
    }
#define CREW_JACK(wheels, start, until)                                     \
    do {                                                                    \
        for (w = 0; w < 4; w++) {                                           \
            if (!(((wheels) >> w) & 1)) continue;                           \
            up[w] = sim_fminf(up[w], T + (start) + 0.6f);                   \
            down[w] = sim_fmaxf(down[w], sim_fminf(T + (until), end));      \
        }                                                                   \
    } while (0)
    if (menu & 3) CREW_JACK(3, 0.2f, a);
    if (menu & 5) CREW_JACK(12, bb - a + 1.0f, bb);
    if (menu & (8 | 32 | 128)) CREW_JACK(5, bb - a + 0.6f, bb);
    if (menu & (16 | 64 | 256)) CREW_JACK(10, 0.6f, a);
#undef CREW_JACK
    for (w = 0; w < 4; w++) {
        if (!((mask >> w) & 1)) {
            up[w] = 1e9f;
            down[w] = -1e9f;
        } else if (!(down[w] > up[w])) {
            /* Never lifted by the game's law (one left tyre asked): the tyre's part as its window. */
            up[w] = T + 0.8f;
            down[w] = end;
        } else {
            lifted[w] = 1;
        }
    }
}

static AiStopHook g_stop_hook;

void ai_stop_hook(AiStopHook fn) {
    g_stop_hook = fn;
}

/* ~Pit Crew Sets The Minimum Stop (port.h; race.c's hook, crew_min_stop): the service just timed given to the crew, which
   may make it wait for its men's gestures: a later release, a wheel's jacks held up longer (only a wheel the law lifts),
   the jacks' law started after the fuel (a set's TyresAfterFuel), the fuel's flow started later, its length kept.
   Without the hook (or the choice off, the hook then leaving the times), nothing changes. The car is loaded: begin_stop
   runs inside its step. */
static void stop_crew_times(Bot *b) {
    AiStopTimes t;
    int w;
    memset(b->svc_hold, 0, sizeof(b->svc_hold));
    b->svc_jack_delay = 0.0f;
    b->svc_one_lift = 0;
    b->crew_mask = b->svc_mask;
    bot_jack_windows(b, b->svc_mask, t.up, t.down, t.lifted);
    memcpy(b->svc_down0, t.down, sizeof(b->svc_down0));
    memcpy(b->svc_lifted, t.lifted, sizeof(b->svc_lifted));
    if (b != &g_bot[PL_ID]) {
        /* its wheel centres from R as the crew places its men (the car loaded) */
        PhysRival r;
        float q[2];
        memset(&r, 0, sizeof(r));
        phys_state_rival(0, &r);
        phys_aiw_q(b->front_z, q);
        for (w = 0; w < 4; w++) {
            b->crew_wheel[w][0] = r.wc[w][0] - q[0];
            b->crew_wheel[w][1] = r.wc[w][1];
            b->crew_wheel[w][2] = r.wc[w][2] - q[1];
        }
    }
    if (!g_stop_hook) return;
    t.index = b == &g_bot[PL_ID] ? -1 : (int)(b - g_bot);
    t.t0 = b->svc_t0;
    t.until = b->stop_until;
    t.flow_t0 = b->svc_flow_t0;
    t.flow_end = b->svc_flow_t0 - 1.0f;
    if (b->svc_flow) {
        const AiVeh *v = veh_of(b);
        float to = b->fuel_target > 0 ? b->fuel_target : v->cap;
        if (v->fill > 0 && to > b->svc_from + 0.05f) t.flow_end = b->svc_flow_t0 + (to - b->svc_from) / v->fill;
    }
    t.call = b->crew_on ? b->crew_call : -1.0f;
    t.app = b->crew_on ? b->crew_app : -1.0f;
    t.repair = b->svc_repair;
    t.repair_t = b->svc_repair ? b->svc_bd : 0.0f;
    t.parts = b->svc_parts;
    memcpy(t.stall, b->stall, sizeof(t.stall));
    t.stall_yaw = b->stall_yaw;
    memcpy(t.home, b->home, sizeof(t.home));
    for (w = 0; w < 4; w++) t.hold[w] = 0;
    t.lift_delay = 0.0f;
    t.one_lift = 0;
    g_stop_hook(&t);
    /* the law's start and its drops later by the hook's delay (the windows came back moved by it) */
    b->svc_jack_delay = t.lift_delay;
    b->svc_one_lift = t.one_lift;
    memcpy(b->svc_down0, t.down, sizeof(b->svc_down0));
    if (t.until > b->stop_until) b->stop_until = t.until;
    if (b->svc_flow && t.flow_t0 > b->svc_flow_t0) b->svc_flow_t0 = t.flow_t0;
    for (w = 0; w < 4; w++) {
        if (t.down[w] > t.up[w] && t.hold[w] > t.down[w]) b->svc_hold[w] = t.hold[w];
    }
}

void crew_track(Bot *b, float clock) {
    int heading = b->state == ST_PIT && !b->outbound && (b->stop_wp >= 0 || b->to_box), w;
    /* ~Shared Stall Waits A Lap: a car that will hold short of its taken stall (hold_for_stall) calls its crew once the
       stall is free, not while another car of its pit and that car's crew are there. */
    if (heading && !b->crew_on && !(port_on(PORT_SHARED_STALL_WAITS) && b->stop_wp >= 0 && !b->to_box && stall_taken_by(b, 0) >= 0)) {
        PhysRival r;
        float q[2];
        b->crew_on = 1;
        b->crew_call = clock;
        b->crew_app = -1.0f;
        memset(&r, 0, sizeof(r));
        phys_state_rival(0, &r);
        phys_aiw_q(b->front_z, q);
        for (w = 0; w < 4; w++) {
            b->crew_wheel[w][0] = r.wc[w][0] - q[0];
            b->crew_wheel[w][1] = r.wc[w][1];
            b->crew_wheel[w][2] = r.wc[w][2] - q[1];
        }
    }
    if (b->crew_on && heading && b->crew_app < 0) {
        float ref[2], dx, dz;
        bot_ref(b, ref);
        dx = b->stall[0] - ref[0];
        dz = b->stall[2] - ref[1];
        if (dx * dx + dz * dz < 900.0f) b->crew_app = clock;
    }
}

/* The service's start (at the stop's first tick, whatever the car and the session; spec_stands 11.3): each changed
   wheel's tyre made new (tread 1, cold), the repair of the car's menu done, and the car's tables built again at once,
   as the game rebuilds them after a tyre change; only the fuel flows during the service. The real game's recordings
   035, 037 and 039 (the player's car under the AI at Brianza_JR): the four tyres' wear at 1.0 in the 1/40 s the car is
   set on its stall. The car is loaded: begin_stop runs inside its step. */
void service_start(Bot *b) {
    /* (the pieces the repair puts back, for its crew: stop_crew_times) */
    b->svc_parts = b->svc_repair ? phys_parts_gone() : 0;
    if (b->svc_mask) phys_new_tyres(b->svc_mask);
    if (b->svc_repair) phys_ai_repair(b->svc_repair);
    if (b->svc_mask || b->svc_repair) {
        perf_build(&b->perf);
        PT = &b->perf;
        phys_ai_take_redo();
    }
}

void begin_stop(Bot *b) {
    float target;
    int ends;
    if (b == &g_bot[SC_I]) {
        /* The safety car at its place ([AUX] 1): parked, no longer leading. */
        sc_arrive(b);
        return;
    }
    /* A stop at the stall or back to the garage: one more pit stop in the results. */
    results_pit(b->slot);
    /* The approach's stall distance back to 0 (at the stop). */
    b->stall_d = 0;
    /* its own service: the jacks' law on its vehicle's tyre lines */
    b->svc_kept = 0;
    /* In a race a car whose scoring status is not 0 (finished, disqualified) has a stop of 0 s (read by the pit's
       service) and the end of the stop puts it in its garage for good. The player's car under the AI is no exception:
       its status is the player's (race.c's), and the game gives it back to the player there (ai_player_home). */
    if (b == &g_bot[PL_ID] && g_race.race && g_race.player_status != 0) {
        g_pl_home = 1;
        park_home(b, "garage-finished");
        return;
    }
    if (b->finished) {
        b->finished = 2;
        park_home(b, "garage-finished");
        return;
    }
    /* A gearbox stuck in its gear ends the race at the stall: put away, its retirement recorded with the car's reason
       (2, the gearbox, unless another failure came first). The car is loaded: begin_stop runs inside its step. */
    if (g_race.race && phys_ai_box_stuck()) {
        b->retired = 2;
        b->done = 1;
        b->dnf_why = phys_dnf_reason() ? phys_dnf_reason() : 2;
        b->rec = REC_NONE;
        park_home(b, "garage-retired");
        return;
    }
    /* Outside a race every stop ends the outing in the garage, not out of it before 180 s from the arrival (qualifying:
       done when fewer than 3 laps are left). The crew serves the car as at any stop (fuel for the next relay, taken out
       down to it except in a qualifying, the tyres and the repair of the car's menu, its random delays drawn), done
       when the car next leaves its garage. A stop of a relay whose record has the flag 8 (every planned outing of a
       practice, warm-up or test day, a qualifying's first) lasts 0 s: the car goes to its garage at once. Without it
       (the last outing, a qualifying's second, a learning test day, the player's car under the AI) the service takes
       its time at the stall, jacks and all, then the car goes to its garage (state 12, placed there at the next tick;
       serve_home). The last relay or a session over ends the session for the car. The player's car under the AI (read
       again, recording 032 of the real game): the arrival does nothing for it (no fuel of a relay, no 180 s wait), the
       end of its service puts it in its garage like any car (state 12, then 13), and state 13 sends it to state 0 there
       when its relay index is past its planned stops (j > N). The game never writes N or the records for that car (the
       planner plans only a car of type 1, and the player's car is made type 0 before it plans) and its vehicle is
       allocated without being cleared (operator new), so N is whatever the memory held: the port takes the value of
       fresh memory, 0, and the car waits in its garage for the rest of the session, as plan_end and plan_n at 0 give
       here. */
    if (b == &g_bot[PL_ID]) g_pl_stops++;
    if (!g_race.race) {
        float svc;
        ends = b->relay < 6 && b->plan_end[b->relay];
        target = b == &g_bot[PL_ID] && g_pl_fuel_to >= 0 ? g_pl_fuel_to : relay_fuel(b);
        if (g_race.qualifying && target < b->fuel) target = b->fuel;
        b->n0 = b->laps;
        b->relay++;
        /* Its session is over for the car (state 0 in its garage until the next session) with its scoring status not 0
           at the end of the stop (a crossing after the end or at the lap limit finished it), its relays used (j > N,
           state 13), or a qualifying's laps done (L <= n + 2). With the status 0 the session's end itself changes
           nothing (the steward only sets the phase 8): a car that came in after the end without crossing the line since
           keeps its relays and its way out (garage_exit). */
        if (!ends || (b == &g_bot[PL_ID] ? g_race.player_status : bot_status(b)) != 0 || b->relay > b->plan_n ||
            (g_race.qualifying && session_laps() <= b->laps + 2)) b->done = 1;
        b->fuel_target = target;
        b->need_fuel = 1;
        b->garage_until = g_ai_clock + 180.0f;
        b->garage_test = 0;
        if (b == &g_bot[PL_ID]) {
            b->svc_mask = g_pl_mask;
            b->svc_repair = g_pl_repair;
        } else {
            service_plan(b, &b->svc_mask, &b->svc_repair);
        }
        weather_service(b);
        b->need_service = 1;
        svc = service_time(b, b->fuel, target, b->svc_mask, b->svc_repair);
        service_start(b);
        if (ends) {
            park_home(b, "garage-stop");
            return;
        }
        b->stop_until = g_ai_clock + svc;
    } else {
        target = b == &g_bot[PL_ID] && g_pl_fuel_to >= 0 ? g_pl_fuel_to : relay_fuel(b);
        if (target < b->fuel) target = b->fuel;
        b->fuel_target = target;
        b->n0 = b->laps;
        /* A planned relay moves on (the last relay of a race stays). */
        if (b->relay < b->plan_n) b->relay++;
        if (b == &g_bot[PL_ID]) {
            /* The player's car: the service of the player's pit menu (the game's service reads the team's menu,
               spec_controle_ia 4.4). */
            b->svc_mask = g_pl_mask;
            b->svc_repair = g_pl_repair;
        } else {
            service_plan(b, &b->svc_mask, &b->svc_repair);
        }
        weather_service(b);
        b->stop_until = g_ai_clock + service_time(b, b->fuel, target, b->svc_mask, b->svc_repair);
        service_start(b);
    }
    b->svc_t0 = g_ai_clock;
    b->svc_jacks = 1;
    /* The fuel during the service (real game, recording 032: 2.36 to 51.1 L at 12 L/s): a target above the tank flows
       in at FuelTime[0] L/s from FuelTime[2] + u FuelTime[1] after the start, up to the target (set exactly at the end,
       need_fuel); a target below it (outside a qualifying and a race) is set at once at the start. The car is loaded:
       begin_stop runs inside its step. */
    if (!(target > 0)) target = veh_of(b)->cap;
    b->svc_from = b->fuel;
    b->svc_flow = target > b->fuel;
    b->svc_flow_t0 = g_ai_clock + b->svc_flow_dt;
    if (target < b->fuel) {
        phys_set_fuel(target);
        b->fuel = phys_fuel();
    }
    stop_crew_times(b);
    {
        float from[3];
        memcpy(from, b->pos, sizeof(from));
        b->state = ST_STOP;
        b->speed = 0;
        b->to_box = 0;
        b->want_pit = 0;
        b->leaving = 0;
        b->yaw = b->stall_yaw;
        yaw_rot(b->yaw, b->rot);
        phys_place_aiw(b->stall, b->yaw, b->front_z);
        phys_halt();
        phys_pose(b->pos, b->rot);
        ai_reloc_note(bot_who(b), "stall", from, b->pos, 0);
    }
}

/* The main point opens onto the pit lane: its pit branch leads back to the main loop. A stub that ends in itself
   (a stall or marker point hung on a main point before the real entry) would trap the car. */
/* The door with the lane's index given (the braking walk passes its own, taken on the steps' thread). */
int lane_door_of(int w, const TrackPoint *p, int lane_in) {
    return p->pit_to >= 0 && (w == lane_in || lane_in < 0);
}

int lane_door(int w, const TrackPoint *p) {
    return p->pit_to >= 0 && lane_door_of(w, p, lane_entry());
}

/* The way out of a stall (the game's state 19) sets its line at each tick, without a fade (the start-lane offset
   cleared when the line changes): on a pit branch the pitlanepaths line, or the inside line 7 when that line's latitude
   at the aimed waypoint + 4.5 m reaches the current waypoint's right road edge (+0x94, from the line point); on the
   main loop the inside line - 3.5 m (6); with one driving line, outside the formation's phase, the dry line 8. */
void exit_line(Bot *b) {
    TrackPoint cur, aim;
    int line;
    if (b->wp < 0 || !wp_line(b->wp, &cur)) return;
    if (cur.branch == 0) {
        line = 6;
    } else {
        const TrackPoint *a = (b->aim_ok && wp_line(b->aim_wp, &aim)) ? &aim : &cur;
        float hi = (cur.width_r > 0.5f ? cur.width_r : 50.0f) - 1.5f;
        line = line_lat(a, g_pit_path) - a->dry + 4.5f < hi ? g_pit_path : 7;
    }
    if (g_lines <= 1 && g_race.phase != 3) line = 8;
    b->fade_w = 0;
    if (b->line != line) {
        b->start_off = 0;
        b->line = line;
    }
}

void pit_out_line(Bot *b) {
    /* Its stop state back to 0: past this line it has not come in by XPITIN any more. */
    b->lane_entry = 0;
    if (b->state == ST_PIT || b->state == ST_TRACK) {
        if (b->state == ST_PIT) b->lane_out = 1;
        b->force_on = 0;
        if (b->form != 17 && b->form != 20 && g_ai_yel.state <= 1) {
            TrackPoint lane;
            float side = -1.0f;
            if (b->stop_wp >= 0 && wp_line(b->stop_wp, &lane)) side = point_lat(&lane, b->stall);
            line_ask(b, side > 0 ? 9 : 7, 0.005f, 1, -1.0f);
            b->form = 0;
        }
    }
    if (b->pit_mark) {
        b->pit_mark = 0;
        /* The player's car under the AI is judged on the car's own mark of the pits by race_results.c (timing): one
           vehicle, one mark. */
        if (g_race.race && !g_pit_open && g_race.flag_rules >= 1 && !b->finished && b != &g_bot[PL_ID]) {
            b->dq = 1;
            b->finished = 1;
            b->finish_at = g_ai_clock + 2.0f;
        }
    }
}

/* Into the grid slot's one-point branch, from the main point it hangs from (the car's wanted branch 0x5904, that of its
   slot while one is aimed at). The car's step (advance) and its walk (walk_follow_next) both take it. */
int slot_into(int armed, int stub, int slot, const TrackPoint *p) {
    return armed && stub && slot >= 0 && p->pit_to == slot;
}
