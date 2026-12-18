/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The stewards (spec_drapeaux): the cautions and the safety car, the night's lights, the world pass's judges
   (speeding, cuts, blue flags, the queues) and the flags. */
#include "race.h"

#include "ai.h"
#include "apps.h"
#include "cockpit.h"
#include "common.h"
#include "controls.h"
#include "crew.h"
#include "display.h"
#include "fsutil.h"
#include "gamerand.h"
#include "garage.h"
#include "glview.h"
#include "hud.h"
#include "lang.h"
#include "lights.h"
#include "loadbar.h"
#include "net.h"
#include "netreplay.h"
#include "objects.h"
#include "occl.h"
#include "particles.h"
#include "physics.h"
#include "prof.h"
#include "profile.h"
#include "rainfx.h"
#include "replay.h"
#include "scalar.h"
#include "sky.h"
#include "results.h"
#include "season.h"
#include "ffb.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shadows.h"
#include "simthread.h"
#include "plat.h"
#include "port.h"
#include "sound.h"
#include "spotter.h"
#include "spin.h"
#include "splash.h"
#include "steering.h"
#include "stepin.h"
#include "studio.h"
#include "track.h"
#include "vec3.h"
#include "vfx.h"
#include "water.h"
#include "weather.h"
#include "weather_fx.h"
#include "camera.h"
#include "cinema.h"
#include "pylon.h"
#include "drone.h"

#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

#include "race_internal.h"

void race_test_yellow(int mode) {
    g_test_yellow = mode;
}


void steward_reset(void) {
    int k;
    g_yel = YEL_NONE;
    /* The steward's start of a session: the pit entry's lamps to state 1, the caution lamps off (spec_circuits
       11.2). */
    track_pitin_lights(1);
    track_caution_lights(0);
    g_yel_close = g_yel_freeze = g_yel_double = g_yel_n = g_yel_lap0 = g_yel_lap_state = g_yel_extended = 0;
    g_yel_leader_seen = g_extra_laps = g_yel_lead_laps = 0;
    for (k = 0; k < SEV_CARS; k++) {
        g_sev[k] = 0;
        g_local_until[k] = -1.0f;
    }
    g_sev_next = g_sev_sum = 0;
    g_yel_forced = 0;
    g_wheel_lost = 0;
    g_dark_acc = g_dark_t = 0;
    g_dark_was = g_auto_lights = 0;
    /* The score record's reset: the penalties, the cuts, the wrong way, the blue flag. */
    g_pen_n = 0;
    memset(g_pen, 0, sizeof(g_pen));
    g_fines = 0;
    g_pen_queued = 0;
    g_pit_zone = g_yinfo_status = 0;
    g_cut_on = g_cuts = 0;
    g_wrong = 0;
    g_blue_t = 0;
    g_blue_on = 0;
    g_blue_car = -1;
    memset(g_blue_bits, 0, sizeof(g_blue_bits));
    g_lap_spoiled = 0;
    g_pit_can_stop = g_pit_green = 1;
    g_pit_stopped = 0;
    g_ruletest_step = 0;
    g_exit_green = 0;
    /* The caution rules' fields. */
    g_q_head_t = g_q_slow_t = g_q_g0 = g_q_prev = 0;
    g_q_judged = 0;
    g_q_followable = 1;
    ai_player_followable(1);
    g_q_follow = 0x7fffffff;
    g_q_remind_t = g_q_follow_t = g_q_pass_t = -1.0e30f;
    g_q_said = -2;
    g_q_green_f = -9;
    g_q_announce_t = 0;
    g_q_warns = g_q_warns_prev = 0;
}

/* The player takes status 10: the same fields, the last car announced -99. */
static void queue_enter(void) {
    g_q_head_t = g_q_slow_t = g_q_g0 = g_q_prev = 0;
    g_q_judged = 0;
    g_q_followable = 1;
    ai_player_followable(1);
    g_q_follow = 0x7fffffff;
    g_q_remind_t = g_q_follow_t = g_q_pass_t = -1.0e30f;
    g_q_said = -99;
}

/* Race length in laps with the laps the cautions added (0 for a timed race). */
int laps_total(void) {
    const Session *s = session();
    return s->laps > 0 ? s->laps + g_extra_laps : 0;
}

/* The pit lane is closed to the player with ClosePits, while the caution is pending and in its state 2 (the AI asks for
   no stop in state 2 either way). */
int pits_closed_now(void) {
    return g_yel_close && (g_yel == YEL_PENDING || g_yel == YEL_CLOSED);
}

int leader_laps(void) {
    RaceStanding st[race_field_n()];
    return race_standings(st, race_field_n()) > 0 ? st[0].laps : 0;
}

/* One car's weight at this look; *slow is set when it is under its threshold (a local yellow where it is). */
static float incident_weight(const AiIncident *o, float since, int race, float vp, float spin, int *slow) {
    float th, w, c = 0;
    *slow = 0;
    if (o->where == 0) {
        th = -1.0f;
        w = 0.05f;
    } else if (o->where == 2) {
        th = 0.5f * vp;
        w = 0.3f;
    } else {
        th = sim_fmaxf(0.21f * o->v_wp, o->v_wp - 60.0f);
        w = 1.0f;
    }
    if (race && since < 20.0f) th = sim_fminf(th, 4.0f * since - 10.0f);
    if (o->v_along < th) {
        float r = o->v_along / sim_fmaxf(1.0f, th), b;
        if (r < 0) r = 0;
        if (r > 1.0f) r = 1.0f;
        b = 1.0f - r * r;
        *slow = 1;
        if (o->off_road) c = 0.1f * w * b + (o->crippled ? 0.05f * w : 0);
        else c = 0.3f * w * b + (o->crippled ? 0.1f * b + 0.05f * w : 0);
    }
    if (o->back_v > 5.0f) c += spin * w * (o->off_road ? 0.67f : 1.0f);
    return c;
}

/* Full-course cautions: Flag Rules 2 and a safety car in the session, which leads the queue, counts the caution's laps
   and frees the track when it goes in. Without one (an rFm whose SafetyCar line is empty), an incident's local yellow
   only, as with Flag Rules under 2. */
int cautions_on(void) {
    return flag_rules() >= 2 && (ai_sc_bits() & 1);
}

void caution_start(void) {
    int k;
    const char *ev;
    g_yel_close = scoring("ClosePits", 0) > 0;
    g_yel_freeze = scoring("FreezeOrder", 0) > 0;
    g_yel = YEL_PENDING;
    g_yel_n = 0;
    g_yel_double = 0;
    g_yel_leader_seen = 0;
    g_yel_lead_laps = leader_laps();
    for (k = 0; k < SEV_CARS; k++) g_sev[k] = 0;
    /* The caution's messages (spec_drapeaux_joueur 3.11). */
    say(lang_tr(g_yel_freeze ? (g_yel_close ? "Full-Course Yellow Pending (Track Order Frozen): Pits Closed" : "Full-Course Yellow Pending (Track Order Frozen)")
                             : (g_yel_close ? "Full-Course Yellow Pending: Pits Closed" : "Full-Course Yellow Pending")));
    ev = g_yel_freeze ? (g_yel_close ? "PendingFrozenClosed" : "PendingFrozen") : (g_yel_close ? "PendingClosed" : "Pending");
    sound_commentary(ev, 0, 0, 0);
}

static void incidents(int race, int oval) {
    const Session *s = session();
    float since = g_clock - g_green_time, vp = race_pit_vp(), lim, spin, sum = 0, afo;
    int i, n = ai_count(), fcy;
    /* Every 0.07 s of session clock, as the game's |t - last| >= 0.07. */
    if (g_clock < g_sev_next) return;
    g_sev_next = g_clock + 0.07f;
    lim = settings_value("Safety Car Thresh", 1.0f) * scoring(oval ? "SafetyCarOvalMult" : "SafetyCarRoadMult", 1.0f);
    afo = settings_value("Adjust Frozen Order", 1.0f);
    if (afo > 2.0f) afo = 2.0f;
    spin = scoring(oval ? "SpinOvalSeverity" : "SpinRoadSeverity", 0);
    fcy = race && cautions_on() && g_test_yellow != 0 && g_yel == YEL_NONE && !ai_checkered() && !g_checkered;
    /* Not on the leader's last lap, nor in a timed race's last 2 s. */
    if (s->laps > 0 && leader_laps() >= laps_total() - 1) fcy = 0;
    if (s->seconds > 0 && g_clock >= g_green_time + s->seconds - 2.0f) fcy = 0;
    if (n > SEV_CARS - 1) n = SEV_CARS - 1;
    for (i = 0; i <= n; i++) {
        AiIncident o;
        int k = i < n ? i : SEV_CARS - 1, slow;
        g_sev[k] = 0;
        if (i < n) {
            ai_incident(i, &o);
        } else {
            float pos[3], rot[9], vel[3];
            if (!g_driving || g_done) continue;
            float x[3];
            phys_body(pos, rot, vel);
            place_of(pos, rot, x);
            ai_incident_at(x, rot, vel, &o);
            if (g_in_pits) o.where = 2;
            if (g_pit_state == PIT_SERVICE) o.where = 0;
            o.crippled = o.crippled || phys_rpm() < 95.49297f || phys_engine_dead() || g_wheel_lost;
            o.retired = race && g_finish_status == 2;
        }
        if (o.retired) continue;
        g_sev[k] = incident_weight(&o, since, race, vp, spin, &slow);
        sum += g_sev[k];
        /* Adjust Frozen Order (PLR, 1.0, 0 to 2; spec_drapeaux_joueur 3.14): a car out of the queue weighing more than
           A x the threshold moves down the frozen order past each car that passed it. */
        if (race && afo > 0 && g_sev[k] > afo * lim) ai_frozen_adjust(i < n ? i : -1);
        if (slow && o.where == 1) {
            g_local_d[k] = o.lap_dist;
            g_local_until[k] = g_clock + 2.0f;
        }
    }
    g_sev_sum = sum;
    if (fcy && g_test_yellow != 1 && sum > lim) {
        caution_start();
    } else if (fcy && g_test_yellow == 1 && !g_yel_forced && since >= 120.0f) {
        g_yel_forced = 1;
        caution_start();
    }
}

/* Lucky dog (LuckyDog, or "Lucky Dog Override"; bit 1 ovals, bit 2 road courses), with at least LuckyDogLapsLeft
   laps to go: the first car one lap down is let past the safety car at the last caution lap. */
static void lucky_dog(int oval) {
    RaceStanding st[race_field_n()];
    int rule = (int)settings_value("Lucky Dog Override", -1.0f), n, k, left;
    if (rule < 0) rule = (int)scoring("LuckyDog", 0);
    if (!(rule & (oval ? 1 : 2))) return;
    n = race_standings(st, race_field_n());
    if (n < 2) return;
    left = laps_total() > 0 ? laps_total() - st[0].laps : 1000;
    if (left < (int)scoring("LuckyDogLapsLeft", 10)) return;
    for (k = 1; k < n; k++) {
        char text[160];
        if (st[k].laps != st[0].laps - 1) continue;
        if (st[k].ai >= 0) ai_lucky_dog(st[k].ai);
        /* The game's line for any car: on screen, in the results' stream as a score line; the commentary for the
           player's car only. "Lucky dog" and "has free pass to lap the field" through the dictionary, each on its own,
           around the name between quotes. */
        snprintf(text, sizeof(text), "%s \"%s\" %s", lang_tr("Lucky dog"), st[k].name, lang_tr("has free pass to lap the field"));
        say(text);
        results_stream("Score", g_clock, text);
        if (st[k].ai < 0) sound_commentary("PlayerLuckyDog", 0, 0, 0);
        return;
    }
}

/* The laps a caution adds at a crossing of the leader in the queue (spec_seances 4.4), its laps after the crossing
   given; returns them. FinishUnderCaution (none without the key): with the leader 3 to 1 laps short of the end, for a
   value of 3 or more, or 1 and 2 before a restart's green, the laps short + 2 (odd values) or + 3 (even), when
   positive. CountCautionLaps present and 0 only: one lap when FinishUnderCaution added none. Both only for a race with
   a lap count; the AI's strategy hears of them. The lines go to the results' Score stream, not the screen. */
int caution_laps(int laps) {
    int limit = laps_total(), add = 0, fuc = (int)scoring("FinishUnderCaution", 0);
    char text[128];
    if (limit <= 0) return 0;
    if (laps >= limit - 3 && laps <= limit - 1 && (fuc >= 3 || (fuc >= 1 && g_yel_extended != 2))) {
        add = laps - limit + ((fuc & 1) ? 2 : 3);
        if (add > 0) {
            g_yel_extended = 1;
            snprintf(text, sizeof(text), "Adding %d lap(s) to avoid finishing under caution (FinishUnderCaution=%d)", add, fuc);
            results_stream("Score", g_clock, text);
        } else {
            add = 0;
        }
    }
    if (scoring("CountCautionLaps", -1.0f) == 0 && add == 0) {
        add = 1;
        results_stream("Score", g_clock, "Incrementing MaxLaps because CountCautionLaps=0");
    }
    if (add > 0) {
        g_extra_laps += add;
        ai_add_laps(add);
    }
    return add;
}

/* The pits' reference of the cycle: the safety car is passing X - 100 m (X = 0, the timing line: spec_ai_physics 9)
   with at least a caution laps behind it, one more when it started that state within the window before the
   reference. */
static int sc_ready(const AiYellowInfo *yi, int a) {
    return yi->sc_at_ref && yi->sc_laps >= a + yi->sc_ref_extra;
}

/* The caution cycle (spec_safetycar 3.5.4): 1 -> 2 when the leader has taken the yellow at the line (N =
   MinimumYellowLaps + a draw up to RandomYellowLaps); 2 -> 3 or 4 when the safety car passes the pits' reference with
   PitsClosedLaps - 1 caution laps (4 directly if N <= LeadYellowLaps, if N reaches the end, or if the next reference
   would already do), 3 -> 4 at the next one; 4 -> 5 once the safety car has crossed the line N - 1 times; 5 -> 6 at the
   green test; 6 -> 0 once the safety car is in and the car that led the queue crossed. State 2 comes whatever
   ClosePits: the pits are closed to the player only with it, the AI asks for no stop in it either way. */
static void caution_cycle(const AiYellowInfo *yi, int oval) {
    int guard;
    if (g_yel == YEL_NONE) return;
    /* The flag under the caution ends it; the field takes it at the line. */
    if (ai_checkered() || g_checkered) {
        g_yel = YEL_NONE;
        return;
    }
    /* The leader's crossings in the queue (an AI car's; the player's own is in finish_lap): the laps the caution adds. */
    {
        int real = leader_laps();
        if (real > g_yel_lead_laps) {
            g_yel_lead_laps = real;
            if (g_yel <= YEL_LAST && yi->leader_in) caution_laps(real);
        }
    }
    for (guard = 0; guard < 6; guard++) {
        int before = g_yel;
        switch (g_yel) {
        case YEL_PENDING:
            if (yi->leader_in) {
                int mn = (int)scoring("MinimumYellowLaps", 2), rnd = (int)scoring("RandomYellowLaps", 1);
                int pcl = (int)scoring("PitsClosedLaps", 1);
                g_yel_n = mn + (rnd > 0 ? game_rand() % (rnd + 1) : 0);
                if (g_yel_n < 1) g_yel_n = 1;
                /* A caution thrown by the multiplayer's administrator with its laps (/throwyellow n). */
                if (g_yel_thrown > 1) g_yel_n = g_yel_thrown;
                g_yel_thrown = 0;
                g_yel_lap0 = pcl - 1 < 0 ? 0 : pcl - 1;
                g_yel = YEL_CLOSED;
                say(lang_tr(g_yel_close ? "Full-Course Yellow: Pits Closed" : "Full-Course Yellow"));
                sound_commentary(g_yel_close ? "CautionClosed" : "Caution", 0, 0, 0);
            }
            break;
        case YEL_CLOSED:
            if (sc_ready(yi, g_yel_lap0)) {
                int direct = g_yel_n <= (int)scoring("LeadYellowLaps", 2) || (laps_total() > 0 && g_yel_n + leader_laps() >= laps_total()) ||
                             sc_ready(yi, g_yel_lap0 + 1);
                g_yel = direct ? YEL_OPEN : YEL_LEAD;
                if (g_yel_close) {
                    say(lang_tr(direct ? "Pits Open" : "Pits Open To Lead Lap Vehicles"));
                    sound_commentary(direct ? "PitsOpen" : "PitsOpenLead", 0, 0, 0);
                }
            }
            break;
        case YEL_LEAD:
            if (sc_ready(yi, g_yel_lap0 + 1)) {
                g_yel = YEL_OPEN;
                if (g_yel_close) {
                    say(lang_tr("Pits Open"));
                    sound_commentary("PitsOpen", 0, 0, 0);
                }
            }
            break;
        case YEL_OPEN:
            if (yi->sc_laps >= g_yel_n - 1) {
                /* Last caution lap: double file when DoubleFileRestarts (or "Double File Override") allows it with
                   at least that many laps left. */
                int dfr = (int)settings_value("Double File Override", -1.0f), left;
                if (dfr < 0) dfr = (int)scoring("DoubleFileRestarts", 0);
                left = laps_total() > 0 ? laps_total() - leader_laps() : 1000;
                g_yel_double = dfr > 0 && left >= dfr;
                g_yel = YEL_LAST;
                /* Not when a car has already reached the race's laps - 1. */
                if (!(laps_total() > 0 && leader_laps() >= laps_total() - 1))
                    say(lang_tr(g_yel_double ? "Full-Course Yellow: Green Flag Next Time Around (Double File Restart)" : "Full-Course Yellow: Green Flag Next Time Around"));
                sound_commentary(g_yel_double ? "CautionEndDouble" : "CautionEnd", 0, 0, 0);
                lucky_dog(oval);
            }
            break;
        case YEL_LAST:
            if (yi->ready) {
                /* The restart judges the player in its queue while the state is still 5 (m = 1). */
                if (g_driving && g_yinfo_status == 10) queue_green();
                g_yel = YEL_RESTART;
                /* FinishUnderCaution 1 and 2 add laps no more once the restart's green is given. */
                g_yel_extended = 2;
                hud_message_remove(lang_tr("Cannot Wave Green Yet"));
                say(lang_tr("Green Flag!"));
                sound_commentary("GreenFlag", 0, 0, 0);
            }
            break;
        case YEL_RESTART:
            if (yi->restart_crossed && !yi->sc_on) {
                g_yel = YEL_NONE;
                /* The green (state 0): every longest line penalty left is purged. */
                while (pen_count(PEN_LONGEST_LINE) > 0) pen_serve(PEN_LONGEST_LINE);
            }
            break;
        }
        if (g_yel == before) break;
        /* The green is shown at least until the AI has taken it (its reply comes with the next frame). */
        if (g_yel == YEL_RESTART) break;
        /* A new state is reported to the AI before the next test on the same reference. */
        if (g_yel == YEL_LEAD) break;
    }
}

/* ---- the headlights (spec_phares 2, 4) ---- The Headlights command: the car's switch turned over and the steward's
   two warnings taken off. The steward's night check, at 40 Hz with dt 0.025 s, the player's car in full physics only:
   under a sun of brightness 0.5 on a HeadlightsRequired track, the headlights off, the car away from its place (garage,
   or its grid slot before a race's green): the game's automatic driving (Autopit in the lane: throttle and brake not
   the player's) lights them itself; else 15 s of warnings counted over the session (2 s given back at each new
   warning), then the disqualification "Driving In Dark Without Headlights". The warnings need a binding of Headlights
   (the key's name is in the text); the disqualification comes without. The steward's state: g_dark_* (with
   g_headlights). */
int race_headlights_shown(void) {
    return g_headlights || g_auto_lights;
}

void headlights_command(void) {
    g_headlights = !g_headlights;
    hud_message_remove(lang_tr("Headlights Are Now Required"));
    hud_message_remove_containing(lang_tr("Turn On Headlights:"));
}

/* At 53 bits, as the game's world pass runs them (spec_multicorps 23): the steward's tick of 40 Hz (the lane's
   speeding, the cuts, the queues and the yellows). Evaluated so on the PC (simeval.h, PORT_AI_FLOAT_EVAL), until
   simeval_end.h; the rest of this file as the game's frame, at Direct3D's 24 bits (in float). */
#include "simeval.h"
/* Within 2 m of its place (the car's AIW point, phys_aiw_q, against the place's): its garage, or its grid slot before a
   race's green (M: the game's flag that picks the grid). */
static int player_at_place(void) {
    float pos[3], yaw = 0, q[2], ref[3], dx, dy, dz;
    int have = race_session_is_race() && !g_green ? track_grid(g_weekend.grid_slot, pos, &yaw)
                                                  : track_garage(g_spawn_pit >= 0 ? g_spawn_pit : 0, g_spawn_spot >= 0 ? g_spawn_spot : 0, pos, &yaw);
    if (!have) return 0;
    phys_aiw_q(spin_front_z(0), q);
    ref[0] = g_pos[0] + g_rot[0] * q[0] + g_rot[6] * q[1];
    ref[1] = g_pos[1] + g_rot[1] * q[0] + g_rot[7] * q[1];
    ref[2] = g_pos[2] + g_rot[2] * q[0] + g_rot[8] * q[1];
    dx = ref[0] - pos[0];
    dy = ref[1] - pos[1];
    dz = ref[2] - pos[2];
    return dx * dx + dy * dy + dz * dz < 4.0f;
}

/* The steward's night check in log.txt ("lights:" lines, written with the relocations' journal, race_simlog_take):
   each warning that starts, the automatic headlights and the disqualification. */
char g_light_notes[1024];
int g_light_notes_len;

static void light_note(const char *text) {
    int n = snprintf(g_light_notes + g_light_notes_len, sizeof(g_light_notes) - (size_t)g_light_notes_len, "lights: %s (t %.2f s, warned %.2f s)\n",
                     text, g_clock, g_dark_t);
    if (n > 0 && g_light_notes_len + n < (int)sizeof(g_light_notes)) g_light_notes_len += n;
}

/* lat: the car's lateral offset from its waypoint (wp_perp, positive on the right), road_l / road_r that point's road. */
static void dark_tick(float dt, float lat, float road_l, float road_r) {
    int warn = 0, was_auto = g_auto_lights;
    float r = phys_feeler_reach() + 0.1f, c[3];
    g_auto_lights = 0;
    /* Laterally on the road of its waypoint, the reach of its feelers + 0.1 m included (spec_phares 4 point 4). */
    if (g_driving && !g_rp_replay_mode && !g_rp_instant && track_brightness() < 0.5f && !g_headlights && track_headlights_required() &&
        lat < road_r + r && lat > -(road_l + r) && !player_at_place()) {
        /* A car without either headlight instance (HLIGHTDS, HLIGHTPS) shows its headlights by itself, no warning. */
        if (!spin_instance_center("HLIGHTDS", c) && !spin_instance_center("HLIGHTPS", c)) {
            g_auto_lights = 1;
            if (!was_auto) light_note("night, a car without headlight instances: headlights shown by the steward");
        } else if (g_finish_status != 3) {
            g_dark_t += dt;
            if (g_dark_t <= 15.0f) {
                if (!g_dark_was) {
                    g_dark_t -= 2.0f;
                    if (g_dark_t < 0.0f) g_dark_t = 0.0f;
                    light_note(controls_assigned(CTL_HEADLIGHTS) ? "night without headlights: warnings" : "night without headlights (Headlights unbound: no warning)");
                }
                if (controls_assigned(CTL_HEADLIGHTS)) {
                    char key[64], text[128];
                    controls_binding_text(CTL_HEADLIGHTS, key, sizeof(key));
                    hud_message(lang_tr("Headlights Are Now Required"), 3);
                    /* Each part through the dictionary, the key's name too. */
                    snprintf(text, sizeof(text), "%s %s", lang_tr("Turn On Headlights:"), lang_tr(key));
                    hud_message(text, 3);
                }
                warn = 1;
            } else {
                hud_message_remove(lang_tr("Headlights Are Now Required"));
                hud_message_remove_containing(lang_tr("Turn On Headlights:"));
                disqualify("Driving In Dark Without Headlights");
                light_note("Disqualified: Driving In Dark Without Headlights");
            }
        }
    }
    g_dark_was = warn;
}

/* ---------- The player's steward at 40 Hz (spec_penalites 3) ---------- For the player's car driven by the player, in
   this order: the pit lane speed, the cut track, the wrong way, the blue flag, the headlights (above), then the caution
   rules. Its state: g_speeding and g_pit_zone, g_cut_*, g_wrong, g_blue_* (with g_dark_*), declared with the
   caution's. */

/* The game's session phase (spec_seances 1): 0 before, 3 formation, 4 lights, 5 green, 6 caution (states 1 to 5), 8 the
   checkered flag out or the session over. A test day is green throughout. */
int game_phase(void) {
    const Session *s = session();
    if (!g_session_count) return 0;
    if (s->kind == SES_TEST) return 5;
    if (s->kind != SES_RACE) return g_over ? 8 : g_green ? 5 : 0;
    if (g_checkered || ai_checkered()) return 8;
    if (g_green) return g_yel != YEL_NONE && g_yel != YEL_RESTART ? 6 : 5;
    if (g_lights_t0 >= 0) return 4;
    if (g_recon == 1) return 0;
    if (g_recon == 2) return 1;
    return g_race_started && g_start_mode != START_STANDING ? 3 : 2;
}

/* The rules' common test: Flag Rules at least level, a phase of 3, 5, 6 or 8, a car neither finished nor disqualified
   (a finished car stays judged in qualifying). */
static int rules_on(int level) {
    int ph = game_phase(), st = g_finish_status, qual = g_session_count && session()->kind == SES_QUALIFY;
    if (flag_rules() < level) return 0;
    if ((st == 1 || st == 3) && !(st == 1 && qual)) return 0;
    return ph == 3 || ph == 5 || ph == 6 || ph == 8;
}

/* The pit lane speed judged where the car leaves the speed zone, and at its flag (spec_penalites 5.3). */
void speeding_judge(void) {
    float a = scoring("PitSpeedingAllowance", 4.0f);
    if (!(g_speeding > 0)) return;
    if (a < g_speeding && flag_rules() != 0) {
        int k = (int)((g_speeding - a) / (a * 5.0f));
        if (race_session_is_race()) {
            if (k <= 0) give_penalty("Speeding In Pitlane", PEN_DRIVE_THROUGH, 0, 0);
            else give_penalty("Speeding In Pitlane", PEN_STOP_GO, 10, 0);
        } else {
            fine("Speeding In Pitlane", (float)k * 50.0f + 100.0f);
        }
    }
    g_speeding = 0;
}

/* The end of a cut (spec_penalites 3.2): its score, the warning or the penalty, the lap that will not count. */
static void cut_end(const AiTrackHere *h, const float vel[3]) {
    int race = race_session_is_race(), place = race_place();
    float g = 0, s, vl = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]), dv = 0;
    g_cut_on = 0;
    if (race && place < g_cut_place) g = 0.725f * (float)(g_cut_place - place);
    if (g_cut_branch == 0 && h->branch == 0 && ai_ref_lap() > 0 && g_cut_time > 0) {
        float d = h->ref_t - g_cut_t0 + (float)(g_lap - g_cut_laps) * ai_ref_lap(), r = d / g_cut_time - 0.9f;
        if (r > 0) g += r * 0.375f;
        g += (d - g_cut_time) * 0.675f;
    }
    if (vl > 0) dv = (h->dir[0] * vel[0] + h->dir[1] * vel[1] + h->dir[2] * vel[2]) / vl;
    s = dv - 1.0f + g + g_cut_min;
    if (g_ruletest) {
        char note[160];
        snprintf(note, sizeof(note), "rules: cut end s=%.2f g=%.2f min=%.2f dv=%.2f time=%.2f t0=%.2f t1=%.2f br=%d/%d", s, g, g_cut_min, dv, g_cut_time,
                 g_cut_t0, h->ref_t, g_cut_branch, h->branch);
        say(note);
    }
    if (!(s > 1.75f) || flag_rules() < 1) return;
    if (race && (g_cuts > 1 || s > 2.75f)) give_penalty("Cut Track", PEN_STOP_GO, 10, 0);
    else warn("Cut Track");
    g_cuts++;
    /* The lap-open mark: outside a race it is never 0 (spec_seances 3.3). */
    if (!race || ai_player_mark() != 0) {
        ai_player_lap_spoil(1);
        g_lap_spoiled = 1;
        if (!race) say(lang_tr("Lap Will Not Count"));
    }
}

/* cos(heading, velocity): the speed along the car's nose over its size, 0 at rest. */
static float heading_cos(const float rot[9], const float vel[3]) {
    float l = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
    return l > 0 ? -(vel[0] * rot[6] + vel[1] * rot[7] + vel[2] * rot[8]) / l : 0;
}

/* The blue flag (spec_penalites 3.4): any session at the green, out of the lane, within 8 m of the cut limit, faster
   than 1 m/s, not in private qualifying, BlueFlags n >= 1 (the PLR's, 7: the series', 3 without, 0..6). */
static void blue_tick(float dt, float x, float v, const float pos[3], float v_prof, int tsec) {
    int n = (int)settings_value("BlueFlags", 7), race = race_session_is_race(), shown = g_blue_on, was = g_blue_car;
    AiBlue b;
    if (n >= 7) n = (int)scoring("BlueFlags", 3);
    if (n > 6) n = 6;
    g_blue_on = 0;
    if (g_in_pits || game_phase() != 5 || !(x < 8.0f) || !(v > 1.0f) || race_session_private() || n < 1) {
        g_blue_t = 0;
        memset(g_blue_bits, 0, sizeof(g_blue_bits));
        return;
    }
    memset(&b, 0, sizeof(b));
    memcpy(b.pos, pos, sizeof(b.pos));
    b.speed = v;
    phys_body_span(&b.len, 0);
    b.race = race;
    b.place = race_place();
    b.laps = g_lap;
    b.tsec = tsec;
    b.mark = ai_player_mark();
    b.radius = shown ? 105.0f : 100.0f;
    b.tau = n == 1 ? 0.5f : (float)(n - 1) * 0.2f + 0.1f;
    if (g_session_count && session()->kind == SES_QUALIFY) b.tau += b.tau;
    if (shown) b.tau += 0.18f;
    b.v_prof = v_prof;
    b.shown = shown;
    b.bits = g_blue_bits;
    g_blue_car = ai_blue_flag(&b);
    g_blue_on = g_blue_car >= 0;
    if (g_blue_on && g_blue_car == was && race) {
        float t0 = g_blue_t;
        g_blue_t += dt;
        if (flag_rules() != 0 && n > 1 && g_blue_t > 18.0f) {
            if (t0 <= 18.0f) {
                say(lang_tr("Blue Flag Warning: Move over soon or be penalized"));
            } else if (g_blue_t > 30.0f) {
                give_penalty("Ignored Blue Flags", PEN_DRIVE_THROUGH, 0, 0);
                g_blue_t = 0;
            }
        }
    } else {
        g_blue_t = 0;
    }
}

/* ---------- The player's caution rules (spec_drapeaux_joueur 2, 3) ---------- Only the local player is judged; every
   rule measures the player J against F, the car it should follow in its file (the safety car for the head when it
   leads). */

/* A warning the judge shows again at each pass (level 3); its start goes to the log. */
static void q_warn(unsigned bit, const char *text) {
    hud_message(text, 3);
    g_q_warns |= bit;
    if (!(g_q_warns_prev & bit)) {
        int n = snprintf(g_msg_notes + g_msg_notes_len, sizeof(g_msg_notes) - (size_t)g_msg_notes_len, "msg: %s (t %.2f s)\n", text, g_clock);
        if (n > 0 && g_msg_notes_len + n < (int)sizeof(g_msg_notes)) g_msg_notes_len += n;
        else g_msg_notes[g_msg_notes_len] = 0;
    }
}

/* "Stay Behind": "Formation Lap:" (phase 3 or before) or "Caution Lap:", the driver of F or "The Safety Car", and the
   line while the first file is in use; level 2, the last one taken off first. Shown only while the leader has laps to
   go, before the flag, when F is a car or the safety car leads; F is kept as announced either way. While the leader has
   laps to go, the messages holding "Stay Behind" and those holding "Stay Behind The Safety Car" (each through the
   dictionary) go first, before the flag's and F's checks; the text composed is looked up whole once more before it is
   posted. On an online client F, the line and the safety car's lead are those the server's race control names
   (protocol 24), whatever the client's own queue (its car alone) says. */
static void stay_behind(const AiQueueView *qv, int forced) {
    char text[160], name[48], team[32], cls[16];
    const char *shown;
    AiQueueView srv;
    int f, oval = track_is_oval(), left;
    if (g_net_mode == 2) {
        race_net_queue_view(&srv);
        qv = &srv;
    }
    f = qv->follow;
    if (!forced && f == g_q_said) return;
    g_q_said = f;
    left = laps_total() > 0 ? laps_total() - leader_laps() : 1;
    if (left <= 0) return;
    hud_message_remove_containing(lang_tr("Stay Behind"));
    hud_message_remove_containing(lang_tr("Stay Behind The Safety Car"));
    if (game_phase() == 8 || !(f >= 0 || qv->sc_on)) return;
    /* Each part through the dictionary: the lap's word, "Stay Behind" or "Stay Behind The Safety Car", the line ("(In
       Right Line)"...). */
    snprintf(text, sizeof(text), "%s ", lang_tr(game_phase() <= 3 ? "Formation Lap:" : "Caution Lap:"));
    if (f >= 0) {
        size_t l = strlen(text);
        ai_driver(f, name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        snprintf(text + l, sizeof(text) - l, "%s %s", lang_tr("Stay Behind"), name);
    } else {
        str_copy(text + strlen(text), sizeof(text) - strlen(text), lang_tr("Stay Behind The Safety Car"));
    }
    if (qv->file0) {
        size_t l = strlen(text);
        const char *side = qv->file == 1 ? (oval ? "(In Outside Line)" : "(In Right Line)") : (oval ? "(In Inside Line)" : "(In Left Line)");
        snprintf(text + l, sizeof(text) - l, " %s", lang_tr(side));
    }
    shown = lang_tr(text);
    hud_message(shown, 2);
    replay_message(g_clock, 0, shown, 2);
    {
        int n = snprintf(g_msg_notes + g_msg_notes_len, sizeof(g_msg_notes) - (size_t)g_msg_notes_len, "msg: %s (t %.2f s)\n", shown, g_clock);
        if (n > 0 && g_msg_notes_len + n < (int)sizeof(g_msg_notes)) g_msg_notes_len += n;
        else g_msg_notes[g_msg_notes_len] = 0;
    }
}

/* The reminder: at most every 15 s. */
static void q_remind(const AiQueueView *qv) {
    if (g_clock - g_q_remind_t <= 15.0f) return;
    g_q_remind_t = g_clock;
    stay_behind(qv, 1);
}

/* "Lapped Field Under Yellow": a 10 s stop/go with n laps taken off. */
static void q_lapped(int n) {
    char text[48];
    give_penalty("Lapped Field Under Yellow", PEN_STOP_GO, 10, n);
    if (n == 1) str_copy(text, sizeof(text), "1 Lap Also Deducted");
    else snprintf(text, sizeof(text), "%d Laps Also Deducted", n);
    /* The whole text through the dictionary. */
    say(lang_tr(text));
}

/* A passing penalty under the 100 s rule. */
static void q_passed(const char *why) {
    if (fabs(g_clock - g_q_pass_t) <= 100.0f) return;
    give_penalty(why, PEN_STOP_GO, 10, 0);
    g_q_pass_t = g_clock;
}

/* The player back to the tail of its file, keeping status 10. */
static void q_to_tail(void) {
    say(lang_tr("Driving Too Slow: Moved To End Of Line"));
    ai_yellow_to_tail();
}

/* m: 0 the 40 Hz watch, 1 the green (rolling start, restart), 2 the flag, 3 the pit entry. */
void queue_judge(float dt, int m) {
    AiQueueView qv;
    float vf = formation_vf(), slow_prev, pos[3], rot[9], vel[3], v, L;
    int ph = game_phase(), st = g_yinfo_status, keep, G, f;
    /* The four warnings come off: each shows only while its rule shows it again. */
    hud_message_remove_containing(lang_tr("Warning: Driving Too Slow"));
    hud_message_remove(lang_tr("Warning: Accelerating Too Early"));
    hud_message_remove(lang_tr("Warning: You Are Ahead Of The Car You Should Be Following"));
    keep = g_q_followable;
    g_q_followable = 1;
    slow_prev = g_q_slow_t;
    g_q_slow_t = 0;
    /* In the lane at the green or later (not at the pit entry's own judgement), outside a race, or done: out of the file. */
    if ((g_in_pits && m != 3 && ph >= 5) || !race_session_is_race() || g_finish_status != 0) {
        ai_player_queue_leave();
        g_q_head_t = 0;
        ai_player_followable(1);
        return;
    }
    if (g_in_pits && m != 3) {
        g_q_head_t = 0;
        ai_player_followable(1);
        return;
    }
    /* The player's car driven by the AI (Toggle AI Control): the preamble only (spec_drapeaux_joueur 2). */
    if (pl_ai()) {
        ai_player_followable(1);
        return;
    }
    G = g_yel == YEL_RESTART || (ph == 5 && (st == 9 || st == 10));
    if (!G) g_q_green_f = -9;
    if (!ai_queue_view(G && g_q_green_f != -9 ? g_q_green_f : -9, &qv)) {
        ai_player_followable(1);
        return;
    }
    L = qv.L > 1.0f ? qv.L : 1.0f;
    f = qv.follow;
    if (f != g_q_follow) {
        g_q_follow = f;
        g_q_follow_t = g_clock;
    }
    phys_body(pos, rot, vel);
    v = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
    if (f == -2 && !qv.sc_on) {
        /* The head of the file without the safety car (3.3). */
        if (m != 0) {
            if (qv.nj > 0) q_lapped(qv.nj);
            g_q_head_t = 0;
        } else if (v >= 0.3f * vf || ph < 3) {
            if (v <= 2.0f * vf) {
                hud_message_remove(lang_tr("Warning: Accelerating Too Early"));
                g_q_head_t = 0;
            } else if (!G && g_yel != YEL_PENDING && g_yel != YEL_CLOSED && (qv.head_me || (qv.head_ok && qv.head_gap < 1.0f))) {
                q_warn(1, lang_tr("Warning: Accelerating Too Early"));
                g_q_head_t += dt;
                if (g_q_head_t > 5.0f || (g_q_head_t > 1.5f && v > 2.5f * vf)) {
                    g_q_head_t = -5.0f;
                    give_penalty("Accelerated Too Early", PEN_DRIVE_THROUGH, 0, 0);
                }
            }
        } else {
            q_warn(2, lang_tr("Warning: Driving Too Slow Under Yellow"));
            g_q_head_t += dt;
            if (g_q_head_t > 5.0f) {
                g_q_head_t = 0;
                if (!qv.last) q_to_tail();
            }
        }
        ai_player_followable(g_q_followable);
        return;
    }
    if (!qv.have_f) {
        ai_player_followable(g_q_followable);
        return;
    }
    /* Laps up on F (3.7). */
    if (qv.dn > 2 || (qv.dn == 2 && qv.sF < qv.sJ)) {
        disqualify("Lapped Field Multiple Times");
        return;
    }
    if (qv.dn < 0 || (qv.dn == 0 && qv.sF >= qv.sJ)) {
        /* Behind F: too slow (3.4). */
        float d = qv.sF - qv.sJ;
        if (m == 0 && !G) {
            if (d < 0) d += L;
            if (d > L) d -= L;
            if (d > 50.0f) q_remind(&qv);
            if (d <= 75.0f || qv.vF >= vf + 15.0f || g_clock - g_q_follow_t <= 3.0f || (f == -2 && g_clock - qv.sc_out_t <= 10.0f)) {
                g_q_prev = d;
            } else {
                if (slow_prev == 0) g_q_g0 = d;
                g_q_slow_t = slow_prev + dt;
                if (g_q_slow_t > 0.5f && d > g_q_g0) {
                    char text[96];
                    float x = (qv.sF - qv.sJ - L * (float)qv.dn) / (L > 1.0f ? L : 1.0f);
                    /* The warning and "Laps" through the dictionary. */
                    if (x > 0.5f) snprintf(text, sizeof(text), "%s (-%.1f %s)", lang_tr("Warning: Driving Too Slow"), x, lang_tr("Laps"));
                    else str_copy(text, sizeof(text), lang_tr("Warning: Driving Too Slow"));
                    q_warn(4, text);
                }
                if (g_q_slow_t > 9.5f) {
                    if (d < g_q_g0) {
                        g_q_g0 = d;
                        g_q_slow_t = 0;
                    } else if (qv.last) {
                        if (ph <= 3 && g_pen_n == 0 && d > 0.5f * L) {
                            give_penalty("Driving Too Slow", PEN_STOP_GO, 10, 0);
                            g_q_slow_t = -5.0f;
                        }
                    } else {
                        q_to_tail();
                        g_q_slow_t = 0;
                    }
                }
                g_q_followable = keep;
                if (d > 100.0f && d > g_q_g0 && d > g_q_prev && g_q_slow_t > 4.5f) g_q_followable = 0;
                g_q_prev = d;
            }
        }
    } else if (!G) {
        /* Ahead of F before the green (3.5). */
        float R = qv.sJ + wrap_half(qv.R - qv.sJ, L);
        g_q_followable = keep;
        if (qv.dn > 0 || R < qv.sJ) g_q_followable = 0;
        if (m == 0 || g_q_judged) {
            q_remind(&qv);
            q_warn(8, lang_tr("Warning: You Are Ahead Of The Car You Should Be Following"));
        } else {
            g_q_judged = 1;
            if (qv.dn <= 0) {
                const char *why = m == 1 ? "Illegally Passed Before Green" : m == 2 ? "Illegally Passed Before Finish"
                                  : qv.sF + 15.0f < qv.sJ ? "Illegally Passed Before Pit Entrance" : 0;
                if (why) q_passed(why);
            } else {
                q_lapped(qv.dn);
            }
        }
    } else if (!qv.f_crossed) {
        /* Ahead of F once the green is given, before the line: PassingBeforeLine (3.6). F past the line has left the
           file: the player then heads it and nothing is judged before the line. */
        if (qv.lamF > -qv.wl && qv.lamF < qv.wr && fabsf(qv.muF - qv.muJ) < 30.0f && !(qv.mean_ok && qv.vF_u <= 0.75f * qv.vmean_u)) {
            int rule = (int)scoring(track_is_oval() ? "PassingBeforeLineOval" : "PassingBeforeLineRoad", 0);
            int ok = rule == 3 || (rule == 1 && qv.lamJ > qv.lamF) || (rule == 2 && qv.lamJ < qv.lamF);
            if (ok) g_q_pass_t = g_clock;
            else q_passed("Illegally Passed Before Start/Finish");
        }
    }
    ai_player_followable(g_q_followable);
}

/* The 40 Hz watch's call (spec_drapeaux_joueur 2.1): under a caution (Flag Rules 2, states 2 to 7) the player in its
   file with status 10 (the port's 9 of state 6: the game keeps 10 and the files to the line); else, Flag Rules 1, the
   rolling formation, or the first lap of a rolling start before the line. */
static void queue_watch(float dt) {
    int ph = game_phase(), st = g_yinfo_status;
    g_q_warns_prev = g_q_warns;
    g_q_warns = 0;
    if (rules_on(2) && g_yel != YEL_NONE) {
        AiQueueView qv;
        int in = ai_queue_view(-9, &qv) && qv.in;
        if (g_yel >= YEL_CLOSED && ((st == 10 && in) || (g_yel == YEL_RESTART && st == 9))) queue_judge(dt, 0);
    } else if (flag_rules() >= 1) {
        if (ph == 3 ? (g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING) : (ph >= 5 && ph <= 7 && g_lap == 0 && st == 9))
            queue_judge(dt, 0);
    }
}

/* A judgement at the green (rolling start, restart): F is kept for the rule before the line. */
void queue_green(void) {
    AiQueueView qv;
    queue_judge(0, 1);
    g_q_green_f = ai_queue_view(-9, &qv) && qv.have_f ? qv.follow : -9;
}

static void stew_tick(float dt) {
    float pos[3], rot[9], vel[3], v, x;
    AiTrackHere h;
    AiScore sc;
    int race = race_session_is_race();
    phys_body(pos, rot, vel);
    /* The car's place (the object's position), which the game's judge reads. */
    place_of(pos, rot, pos);
    ai_player_score(pos, &sc);
    v = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
    /* The pit lane speed: (|v| - limit)^1.5 dt over the speed zone. */
    if (g_in_pits) {
        float over = v - race_pit_vp();
        if (!g_pit_zone) g_speeding = 0;
        g_pit_zone = 1;
        if (over > 0) g_speeding += over * sqrtf(over) * dt;
    } else if (g_pit_zone) {
        g_pit_zone = 0;
        speeding_judge();
    }
    if (!ai_track_here(pos, sc.tsec, &h)) return;
    x = h.lat >= 0 ? h.lat - h.cut_r : -(h.lat + h.cut_l);
    /* The cut track: from more than 2.5 m past the cut limit back to within 1 m. */
    if (!rules_on(1) || g_yinfo_status == 10) {
        g_cut_on = 0;
    } else if (g_cut_on) {
        float c = heading_cos(rot, vel);
        if (c < g_cut_min) g_cut_min = c;
        g_cut_time += dt;
        if (x < 1.0f) cut_end(&h, vel);
    } else if (x > 2.5f) {
        g_cut_on = 1;
        g_cut_laps = g_lap;
        g_cut_place = race_place();
        g_cut_branch = h.branch;
        g_cut_t0 = h.ref_t;
        g_cut_time = 0;
        g_cut_min = heading_cos(rot, vel);
    }
    /* The wrong way: the metres driven against the next waypoint. */
    {
        float l = sqrtf(h.to_next[0] * h.to_next[0] + h.to_next[1] * h.to_next[1] + h.to_next[2] * h.to_next[2]);
        float s = vel[0] * h.to_next[0] + vel[1] * h.to_next[1] + vel[2] * h.to_next[2];
        if (s >= 0 || !(l > 0)) {
            g_wrong = 0;
        } else {
            float was = g_wrong;
            g_wrong -= s / l * dt;
            if (was <= 10.0f && g_wrong > 10.0f) say(lang_tr("Wrong Way"));
            if (flag_rules() >= 1 && g_wrong > 96.0f && (!race || g_finish_status != 1 || h.sector == 2)) disqualify("Wrong Way");
        }
    }
    blue_tick(dt, x, v, pos, h.v_prof, sc.tsec);
    dark_tick(dt, h.lat, h.road_l, h.road_r);
    if (race) queue_watch(dt);
}

static void steward_tick40(float dt) {
    g_dark_acc += dt;
    while (g_dark_acc >= 0.025f) {
        g_dark_acc -= 0.025f;
        if (g_driving && !g_rp_replay_mode && !g_rp_instant) stew_tick(0.025f);
    }
}

/* The end of a stop (spec_penalites 5.4): a player who entered a closed lane (no stop allowed there) gets
   ClosedPitPenalty's type (1, a drive-through, without the key; none outside 0..2), 0 s, "Pitted On Closed Pitlane". */
void closed_pit_served(void) {
    int kind;
    if (g_pit_can_stop) return;
    kind = (int)scoring("ClosedPitPenalty", 1);
    if (kind >= 0 && kind <= 2) give_penalty("Pitted On Closed Pitlane", kind, 0, 0);
}
#include "simeval_end.h"

void steward_update(float dt) {
    AiYellowInfo yi;
    AiYellow ay;
    int race = race_session_is_race(), oval = track_is_oval();
    if (!g_active) return;
    ai_yellow_info(&yi);
    if (yi.player_status == 10 && g_yinfo_status != 10) {
        /* Status 10: the caution rules' fields start again; a longest line penalty is served by the place in the queue:
           the player joins at its tail. */
        queue_enter();
        if (pen_count(PEN_LONGEST_LINE) > 0) pen_serve(PEN_LONGEST_LINE);
    }
    g_yinfo_status = yi.player_status;
    exit_light_step();
    time_remaining();
    /* On a client the incidents and the caution's cycle are the server's (the game runs them only where the session is
       decided): its local yellows and caution state come with its race control (net_follow). */
    if (g_green && g_net_mode != 2) incidents(race, oval);
    if (race && g_green && g_net_mode != 2) caution_cycle(&yi, oval);
    /* The player's flags and penalties: only while the player drives (spec_controle_ia 4.9). */
    if (!pl_ai()) steward_tick40(dt);
    /* Each second, the files' upkeep announces a new car to follow (on a client the server's, stay_behind). */
    /* ArcadeSupport at a rolling start: no upkeep in the formation (spec_petits_systemes 1). */
    if (race && (yi.player_in || g_net_mode == 2) && g_driving && !pl_ai() && g_clock >= g_q_announce_t &&
        !(g_arcade && game_phase() == 3 && (g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING))) {
        AiQueueView qv;
        g_q_announce_t = g_clock + 1.0f;
        if (g_net_mode == 2 || ai_queue_view(-9, &qv)) stay_behind(&qv, 0);
    }
    (void)oval;
    memset(&ay, 0, sizeof(ay));
    ay.state = race ? g_yel : YEL_NONE;
    ay.pits_closed = race && pits_closed_now();
    ay.freeze = g_yel_freeze;
    ay.double_file = g_yel_double;
    ay.vf = formation_vf();
    ay.vp = race_pit_vp();
    ay.player_laps = g_lap;
    ay.player_out = g_finish_status != 0;
    ai_set_yellow(&ay);
    ruletest_step();
    /* The ovals' caution lamps (spec_circuits 11.2): 2 in a stopped session (the game's phase 7, which a solo session
       never reaches), off before the green, else lit in the caution's states 1 to 5 (not at the restart). */
    {
        int ph = game_phase();
        track_caution_lights(ph == 7 ? 2 : ph < 5 ? 0 : race && g_yel >= YEL_PENDING && g_yel <= YEL_LAST ? 1 : 0);
    }
}

int race_flags(char *text, size_t cap) {
    int f = 0;
    if (text && cap) text[0] = 0;
    if (!g_active) return 0;
    if (race_session_is_race() && g_yel != YEL_NONE) {
        static const char *const names[] = {"", "FULL COURSE YELLOW", "FULL COURSE YELLOW - PITS CLOSED",
                                            "FULL COURSE YELLOW - PITS OPEN (LEAD LAP)", "FULL COURSE YELLOW - PITS OPEN",
                                            "GREEN FLAG NEXT LAP", "GREEN FLAG"};
        f |= g_yel == YEL_RESTART ? RACE_FLAG_GREEN : RACE_FLAG_CAUTION;
        if (text && cap) {
            if (g_yel == YEL_PENDING && g_yel_close) str_copy(text, cap, names[YEL_CLOSED]);
            else if (g_yel == YEL_CLOSED && !g_yel_close) str_copy(text, cap, names[YEL_PENDING]);
            else if (g_yel == YEL_LAST && g_yel_double) str_copy(text, cap, "DOUBLE-FILE RESTART - GREEN FLAG NEXT LAP");
            else str_copy(text, cap, names[g_yel]);
        }
    }
    if (g_driving && g_green) {
        AiScore me;
        player_score(&me);
        if (local_yellow_at(me.dist)) f |= RACE_FLAG_YELLOW;
    }
    if (g_blue_on) f |= RACE_FLAG_BLUE;
    return f;
}

/* A local yellow at that lap distance (the lap distance cut on the line): a yellow zone from 30 m behind to 300 m ahead,
   with the session's LocalYellows. */
int local_yellow_at(float pd) {
    float L = track_lap_length();
    int k;
    if (!g_active || !g_green || scoring(track_is_oval() ? "LocalYellowsOval" : "LocalYellowsRoad", 1) <= 0) return 0;
    for (k = 0; k < SEV_CARS - 1; k++) {
        float ahead;
        if (!(g_local_until[k] > g_clock)) continue;
        ahead = g_local_d[k] - pd;
        if (L > 1.0f) {
            while (ahead < -0.5f * L) ahead += L;
            while (ahead >= 0.5f * L) ahead -= L;
        }
        if (ahead > -30.0f && ahead < 300.0f) return 1;
    }
    return 0;
}

/* race_flag_debug without its times (us), for the "simlog" lines (race_simlog, below). */
int g_dbg_no_time;
int g_simlog_every;
unsigned g_simlog_step;
char *g_simlog_buf;
size_t g_simlog_len, g_simlog_cap;

int race_flag_debug(char *out, size_t cap) {
    char sc[320];
    AiYellowInfo yi;
    if (!out || !cap) return 0;
    ai_lead_debug(sc, sizeof(sc));
    ai_yellow_info_peek(&yi);
    {
        float worst = 0;
        int k;
        for (k = 0; k < SEV_CARS; k++) worst = sim_fmaxf(worst, g_sev[k]);
        /* sev = player / heaviest car / sum over the field at the last 0.07 s look. */
        /* The player's car: where it is, the ground under it (track_height from 2 m above), its up axis, in the car. */
        float gy = 0;
        int ground = track_height(g_pos[0], g_pos[2], g_pos[1] + 2.0f, &gy, 0);
        /* The order as placed: per row the car (P the player), laps / timing sector / lap-open mark / scoring distance. */
        char ord[24 * race_field_n()];
        RaceStanding st[race_field_n()];
        int n = race_standings(st, race_field_n()), used = 0;
        ord[0] = 0;
        for (k = 0; k < n && used < (int)sizeof(ord) - 24; k++) {
            AiScore c;
            char who[12];
            if (st[k].ai >= 0) {
                ai_score(st[k].ai, &c);
                snprintf(who, sizeof(who), "%d", st[k].ai);
            } else {
                c = g_pl_score;
                str_copy(who, sizeof(who), "P");
            }
            used += snprintf(ord + used, sizeof(ord) - (size_t)used, "%s%s:%d/%d/%d/%.0f", k ? "," : "", who, st[k].laps, c.tsec, c.mark, c.hold);
        }
        /* The player's collision passes since the last line: passes / contact records / strongest impulse (N s) / time (us). */
        int co_p, co_r;
        float co_j;
        unsigned co_us;
        /* The track's free objects since the last line: awake now / wakes / taken away / time in their passes (us). */
        int ob_a, ob_h, ob_r;
        unsigned ob_us;
        phys_coll_stats(&co_p, &co_r, &co_j, &co_us);
        /* The AI cars' passes the same way (spec_annexes_physique 9): passes / track tests / records / time (us); the
           failures' time scale s of the session. */
        int ai_p, ai_t, ai_r;
        unsigned ai_us;
        phys_ai_coll_stats(&ai_p, &ai_t, &ai_r, &ai_us);
        objects_stats(&ob_a, &ob_h, &ob_r, &ob_us);
        if (g_dbg_no_time) co_us = ai_us = ob_us = 0;
        snprintf(out, cap, "Y=%d n=%d pcl=%d scl=%d ref=%d/%d extra=%d q=%d lin=%d rdy=%d pl=%d/%d sev=%.2f/%.2f/%.2f blue=%d fl=%d "
                 "pp=%.1f/%.2f/%.1f gy=%.2f/%d up=%.2f drv=%d slot=%d co=%d/%d/%.0f/%u aic=%d/%d/%d/%u fs=%.2f "
                 "wx=%d:%02d/x%.2f/%.2f/%.2f/%.2f/%.3f/%.3f/%.2f ob=%d/%d/%d/%u ord=%s | %s", g_yel,
                 g_yel_n, g_yel_lap0, yi.sc_laps, yi.sc_at_ref, yi.sc_ref_extra, g_extra_laps, yi.queued, yi.leader_in, yi.ready, yi.player_status,
                 yi.player_follow, g_sev[SEV_CARS - 1], worst, g_sev_sum, g_blue_on, race_flags(0, 0), g_pos[0], g_pos[1], g_pos[2], gy, ground,
                 g_rot[4], g_driving, g_weekend.grid_slot, co_p, co_r, co_j, co_us, ai_p, ai_t, ai_r, ai_us, failure_scale(),
                 (int)(weather_day_seconds() / 3600.0), (int)(weather_day_seconds() / 60.0) % 60, weather_scale(), weather_air(),
                 weather_track(), weather_rain(), weather_wet_on(), weather_wet_off(), weather_clouds(), ob_a, ob_h, ob_r, ob_us, ord, sc);
    }
    return 1;
}
