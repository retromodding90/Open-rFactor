/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The laps and the timing, the penalties' lines, the standings, the results' file, the session's end and the
   next session. */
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

static void idle_step(float dt);

/* A frame at the monitor: its steps of 1/60 s (main.c: those of the game's clock, 0 while paused); the monitor's picture
   counts as seen for the frame, whatever the number of steps. */
void race_idle(int steps, int running) {
    int k;
    static uint64_t file_us;
    if (!g_active || (g_driving && !g_rp_replay_mode)) {
        file_us = 0;
        return;
    }
    if (g_rp_replay_mode) {
        /* A file in the studio moves by the frame's time (each frame; only speed 9, the export's, moves by a fixed
           1/FramesPerSecond), 0.5 s at most, so that it keeps its speed at any frame rate. */
        uint64_t now = thread_now_us();
        float dt = file_us && now > file_us ? (float)((double)(now - file_us) * 1e-6) : 1.0f / 60.0f;
        file_us = now;
        if (running) idle_step(dt > 0.5f ? 0.5f : dt);
    } else if (g_rp_instant) {
        /* The instant replay at the monitor: once a frame, by the frame's time (rp_frame_time). */
        float dt = rp_frame_time(steps);
        file_us = 0;
        if (dt > 0) idle_step(dt);
    } else {
        file_us = 0;
        for (k = 0; k < steps; k++) idle_step(1.0f / 60.0f);
    }
    if (steps > 0) rp_pass();
    if (g_monitor_seen > 0) g_monitor_seen--;
    /* Force feedback at the monitor (spec_pc_entrees 5.7: as in the session, on the watched car), on this thread after
       the frame's steps. */
    ffb_frame();
}

void race_ffb_watch(RaceFfbWatch *out) {
    ReplayView v;
    memset(out, 0, sizeof(*out));
    if (!g_active) return;
    out->session = 1;
    out->hw_plugins = g_hw_plugins;
    out->paused = g_paused || g_rp_instant || g_exit_menu;
    if (g_follow_ai >= 0) {
        AiDash dash;
        out->steer = car_ai_steer_input(g_follow_ai);
        out->brake = car_ai_brake(g_follow_ai);
        /* its wheels as the game's effects read them on the vehicle watched: rotation, contact, ground */
        out->wheels = ai_ffb_wheels(g_follow_ai, out->wheel, out->contact, out->surface);
        if (ai_dash(g_follow_ai, &dash)) {
            out->rpm = dash.rpm;
            out->rpm_max = dash.rev_limit;
            out->engine = dash.rpm / 9.5492966f;
        }
        return;
    }
    if (rp_view(-1, &v)) {
        int k;
        out->steer = v.steer;
        out->brake = v.brake;
        out->engine = v.engine;
        out->rpm = v.engine * 9.5492966f;
        out->rpm_max = phys_rev_limit();
        for (k = 0; k < 4; k++) out->wheel[k] = v.wheel[k];
        return;
    }
    out->rpm = phys_rpm();
    out->rpm_max = phys_rev_limit();
    out->steer = phys_steer_fraction();
    out->brake = phys_brake_input();
    if (g_rp_replay_mode || g_rp_instant) return;
    if (pl_ai()) {
        /* The AI drives the car: no driving force, only Mimic toward the AI's steering command (spec_pc_entrees 5.7). */
        out->steer = ai_player_steer_input();
        out->brake = ai_player_brake();
        return;
    }
    /* Autopit driving the car down the pit lane takes it out of the player's hands (M: the game's aid flag). */
    if (g_in_pits && phys_aid_level(PHYS_AID_AUTOPIT) > 0) return;
    out->own = 1;
    out->parked = !g_driving;
}

static void idle_step(float dt) {
    if (g_active && g_rp_replay_mode) {
        /* A .Vcr played back: the session is a stage, frozen; only the replay moves. */
        rp_file_step(dt);
        return;
    }
    if (g_active && rp_monitor_frame(dt)) return;
    if (g_active && !g_driving) {
        session_clock(dt);
        weather_step(dt);
        /* The race starts whether the player is in the car or at the monitor. */
        start_update();
        steward_update(dt);
        step_field(dt);
        fx_record();
        objects_step(dt);
        track_animate(dt);
        fx_frame(dt, g_clock);
        if (g_monitor_seen) {
            follow_set(1);
            cameras_pending(dt);
        }
        car_sound(dt);
    }
}

/* A car one lap down (its laps two short of the player's new count) whose next crossing, its last one plus its last
   lap, comes within p seconds of the player's flag (spec_penalites 6.3). */
static int pen_lapped_within(float p) {
    int i, n = ai_count();
    for (i = 0; i < n; i++) {
        const ResultsLap *laps;
        int laps_i = 0, nl;
        float best, prog, spd, next;
        if (!ai_present(i)) continue;
        ai_timing(i, &laps_i, &best, &prog, &spd);
        if (laps_i != g_lap - 2) continue;
        nl = results_laps(ai_slot(i), &laps);
        if (nl < 1 || !(laps[nl - 1].time > 0) || laps[nl - 1].et < 0) continue;
        next = laps[nl - 1].et + 2.0f * laps[nl - 1].time;
        if (next > 0 && next <= CLK24(g_clock + p)) return 1;
    }
    return 0;
}

/* A race's counted crossing (spec_penalites 6.1, 6.3): out of the caution queue (now and at the last crossing), each
   penalty loses a lap ("Warning: One Lap To Serve ... Penalty" with one left out of the lane); none left, or one left
   out of the lane: disqualified, "Ignored Stop/Go Penalty". At the flag each penalty still owed adds its seconds + 25
   to the race time, and a lap less when a car a lap down crosses within that time. */
static void pen_line(void) {
    int k;
    for (k = 0; k < g_pen_n; k++) {
        Penalty *p = &g_pen[k];
        if (!g_pen_queued && g_yinfo_status != 10) {
            if (p->laps != 0 && (p->laps != 1 || g_in_pits)) {
                p->laps--;
                if (p->laps == 1 && !g_in_pits) {
                    if (p->type == PEN_DRIVE_THROUGH) warn("One Lap To Serve Drive-Thru Penalty");
                    else if (p->type == PEN_STOP_GO) warn("One Lap To Serve Stop/Go Penalty");
                }
            } else {
                disqualify("Ignored Stop/Go Penalty");
                p->laps = 0;
            }
        }
        if (g_finish_status != 0) {
            char text[160];
            int add = p->secs + 25;
            g_finish_t += (float)add;
            if (pen_lapped_within((float)add)) {
                g_lap--;
                snprintf(text, sizeof(text),
                         "finished before serving penalty, subtracted 1 lap and adjusted totalET because lapped vehicle within %d seconds was detected", add);
            } else {
                snprintf(text, sizeof(text), "finished before serving penalty, added %d seconds to totalET", add);
            }
            pen_log(text);
        }
    }
    g_pen_queued = g_yinfo_status == 10;
}

/* No other car of the session (retired and disqualified ones too) has as many laps as the player: the player leads. */
static int player_leads(void) {
    int i, n = ai_count();
    for (i = 0; i < n; i++) {
        int laps = 0;
        float best, prog, spd;
        if (!ai_present(i)) continue;
        ai_timing(i, &laps, &best, &prog, &spd);
        if (laps >= g_lap) return 0;
    }
    return 1;
}

/* The player's car is finished for the session (status 1), without a message: hors course the end of the time or of the
   lap allowance (spec_seances 3.3). The session itself goes on. */
static void finish_quiet(void) {
    car_done(1, 0);
}

/* A counted crossing of the line (spec_seances 3.3, 4.3; spec_penalites 6). Outside a race every crossing counts a lap,
   the lap out of the pits too (untimed); a race counts once the car is past sector 1 since the green (from a grid slot
   before the line the first lap ends a lap later). Crossings count for a car neither finished nor disqualified, a
   finished car still in qualifying. */
/* A crossing of the line in sector order; tc its time (the step instant less the part of the tick before the line): the
   lap's time is tc less the lap's float start, at 53 bits, the next lap's start tc's float. */
static void finish_lap(double tc) {
    const Session *s = session();
    float t = tc - g_lap_start;
    int race = s->kind == SES_RACE, qual = s->kind == SES_QUALIFY, counted, timed, added = 0;
    int warn_bits = (int)settings_value("One Lap To Go Warning", 1);
    if (g_finish_status != 0 && !(qual && g_finish_status == 1)) return;
    counted = !race || g_s1_seen;
    g_s1_seen |= 2;
    g_left_garage = 1;
    /* A lap spoiled by a cut (or the pits entered outside a race) counts but has no time (spec_penalites 3.2); the lap
       out of the pits has none either. */
    timed = counted && g_lap_start >= 0 && t > 0 && !g_lap_spoiled;
    g_lap_spoiled = 0;
    if (counted) {
        float cap = phys_fuel_capacity();
        results_cross(0, 0, g_clock, tc, timed ? t : -1.0f, cap > 0 ? phys_fuel() / cap : 0, race_place());
        /* The lap's control and aids (spec_controle_ia 3.4), then a new word for the next lap. */
        results_lap_control(0, g_ctl_word);
    }
    g_ctl_word = 0;
    if (counted) {
        if (timed) {
            g_last_lap = t;
            g_split_now[0] = t;
            {
                /* The career's gain of a timed lap (apps.c), with the reference lap time of this crossing. */
                float T = ai_ref_lap();
                g_timed_laps++;
                if (g_timed_n > 0 && g_timed_T[g_timed_n - 1] == T) g_timed_k[g_timed_n - 1]++;
                else if (g_timed_n < 32) {
                    g_timed_T[g_timed_n] = T;
                    g_timed_k[g_timed_n++] = 1;
                } else g_timed_k[31]++;
            }
            if (g_best_lap <= 0 || t < g_best_lap) {
                g_prev_best = g_best_lap;
                g_best_lap = t;
                replay_hotlap(g_lap_start, (float)tc);
                g_best_split[0] = t;
                g_best_split[1] = g_sector[0];
                g_best_split[2] = g_sector[1];
            }
            spotter_player_lap(t, g_sessions[g_session].kind);
        }
        g_lap++;
        if (g_lap_fuel >= 0 && g_lap_fuel > phys_fuel()) g_fuel_per_lap = g_lap_fuel - phys_fuel();
        ai_player_lap(g_lap, g_clock);
    }
    g_lap_fuel = phys_fuel();
    g_lap_start = (float)tc;
    g_line_clock = g_clock;
    g_cur_sector = 0;
    g_sector[0] = g_sector[1] = 0;
    if (!counted || s->kind == SES_TEST) return;
    if (race) {
        float end = s->seconds > 0 ? g_green_time + s->seconds : 3.4e38f;
        int flag = game_phase() == 8;
        /* The caution's laps at the leader's own crossing in the queue (spec_seances 4.4). */
        if (g_yinfo_status == 10 && g_yel >= YEL_PENDING && g_yel <= YEL_LAST && player_leads()) {
            added = caution_laps(g_lap);
            if (g_lap > g_yel_lead_laps) g_yel_lead_laps = g_lap;
        }
        if (!flag) {
            /* After a timed race's end: the leader takes the flag, another car at its TimedRaceNonLeaderLaps-th crossing
               after the end (2 without the key); else the race's laps. */
            int by_time = 0;
            /* The timed race's end against the crossing's float. */
            if ((float)tc >= end) {
                if (player_leads()) by_time = 1;
                else if (++g_after_end >= (int)scoring("TimedRaceNonLeaderLaps", 2)) by_time = 1;
            }
            flag = by_time || (laps_total() > 0 && g_lap >= laps_total());
        }
        if (flag) {
            char name[48], team[8], cls[8], text[192];
            /* The car's flag: in the queue the player is judged (m = 2), the pit lane's speed too; no message. The
               first flag ends the session (phase 8). */
            if (g_yinfo_status == 10) queue_judge(0, 2);
            speeding_judge();
            g_checkered = 1;
            g_over = 1;
            /* Finished (with No AI Control 0: the AI takes the car, the monitor 5 s later, car_done). */
            car_done(1, 0);
            /* Its finish time the crossing's float less the green's. */
            g_finish_t = (float)tc - g_green_time;
            apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
            snprintf(text, sizeof(text), "Checkered for %s, laps=%d/%d, endET=%f/%f, crossedAfterTime=%d", name, g_lap,
                     laps_total() > 0 ? laps_total() : 2147483647, g_clock, end, g_after_end);
            results_stream("Score", g_clock, text);
        } else if ((warn_bits & 1) && !added && laps_total() > 0 && g_lap == laps_total() - 1) {
            /* One Lap To Go Warning (spec_seances 4.5): bit 1, the race's laps - 1, not when the caution added laps. */
            say(lang_tr("One Lap To Go"));
        }
        pen_line();
        return;
    }
    /* Practice, qualifying, warm-up (spec_seances 3.3, 5). */
    if (g_finish_status == 1) {
        /* A finished car crossing again in qualifying past the allowance, with No AI Control: "<laps> Laps", the number
           then "Laps" through the dictionary ("%d %s"); the disqualification looks the reason up whole again. */
        if (qual && s->laps > 0 && g_lap > s->laps && settings_value("No AI Control", 1) > 0.5f) {
            char why[96];
            snprintf(why, sizeof(why), "%d %s", g_lap, lang_tr("Laps"));
            disqualify(why);
        }
        return;
    }
    if ((s->laps > 0 && g_lap >= s->laps) || g_over) finish_quiet();
    if ((s->laps > 0 && g_lap >= s->laps - 1) || g_over) {
        /* Qualifying without No AI Control: the bars close and the monitor comes 5 s later from laps - 1. */
        if (qual && settings_value("No AI Control", 1) < 0.5f && g_mon_t0 < 0 && g_driving && !g_rp_replay_mode) g_mon_t0 = g_clock;
    } else if ((warn_bits & 5) == 5 && s->laps > 0 && g_lap == s->laps - 2) {
        say(lang_tr("One Lap To Go"));
    }
}

/* ---- Test word "ruletest" (race_test_rules): the steward's rules on the player's car, scripted ---- */
void race_test_rules(int on) {
    g_ruletest = on;
}

/* The player's car put at the waypoint w, lat metres from wp_pos along wp_perp, heading along the track, stopped. */
static void ruletest_place(int w, float lat) {
    TrackPoint p, q;
    float pos[3], yaw = 0;
    if (!track_line(w, &p)) return;
    pos[0] = p.x - p.px * p.dry + p.px * lat;
    pos[1] = p.y - p.py * p.dry + p.py * lat;
    pos[2] = p.z - p.pz * p.dry + p.pz * lat;
    if (p.next >= 0 && track_line(p.next, &q)) yaw = sim_atan2f(-(q.x - p.x), -(q.z - p.z));
    phys_place_aiw(pos, yaw, spin_front_z(0));
    phys_halt();
    refresh_pose();
    g_eye_valid = 0;
}

void ruletest_step(void) {
    char line[320];
    int step, k, used;
    AiTrackHere h;
    if (!g_ruletest || !race_session_is_race() || !g_green || !g_driving) return;
    step = (int)(CLK24(g_clock - g_green_time) - 5.0f);
    if (step < 1 || step <= g_ruletest_step || step > 9) return;
    g_ruletest_step = step;
    {
        float x[3];
        player_place(x);
        ai_track_here(x, g_pl_score.tsec, &h);
    }
    switch (step) {
    case 1: give_penalty("Test Stop/Go", PEN_STOP_GO, 10, 0); break;
    case 2: give_penalty("Test Drive-Thru", PEN_DRIVE_THROUGH, 0, 0); break;
    case 3: give_penalty("Test Longest Line", PEN_LONGEST_LINE, 0, 0); break;
    case 4: pen_serve(PEN_DRIVE_THROUGH); break;
    case 5: pen_line(); break;
    case 6:
        /* 3 m past the left cut limit (within CrashRecovery's reach, away from the pit lane): a cut starts. */
        if (h.wp >= 0) ruletest_place(h.wp, -(h.cut_l + 3.0f));
        break;
    case 7: {
        /* Back on the track 600 m on: the cut ends, scored on the reference time gained. */
        TrackPoint p;
        int w = h.wp, guard = 0;
        float d = 0;
        while (w >= 0 && d < 600.0f && guard++ < 10000 && track_line(w, &p) && p.next >= 0) {
            TrackPoint q;
            if (!track_line(p.next, &q)) break;
            d += sqrtf((q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z));
            w = p.next;
        }
        if (w >= 0 && track_line(w, &p)) ruletest_place(w, p.dry);
        break;
    }
    case 8: pen_line(); break;
    case 9:
        /* The flag with penalties owed: one lap left out of the lane disqualifies. */
        g_checkered = 1;
        take_flag("Checkered flag");
        pen_line();
        break;
    }
    used = snprintf(line, sizeof(line), "rules: step %d pens=%d", step, g_pen_n);
    for (k = 0; k < g_pen_n && used < (int)sizeof(line) - 40; k++)
        used += snprintf(line + used, sizeof(line) - (size_t)used, " %s/%d/%d", pen_name(g_pen[k].type), g_pen[k].laps, g_pen[k].secs);
    snprintf(line + used, sizeof(line) - (size_t)used, " status=%d lap=%d cuts=%d cut_on=%d x_lat=%.1f ref=%.2f/%.2f fin=%.1f stopgo=%d",
             g_finish_status, g_lap, g_cuts, g_cut_on, h.lat, h.ref_t, ai_ref_lap(), g_finish_t, g_pl[PL_STOPGO].count);
    say(line);
}

double g_obj_call_t0;
void timing(void) {
    /* The lines the car's collision passes met since the last step (spec_collisions_joueur 26: its segments, from the
       CG of the pass before to each feeler's end, against the trigger instances; a line is met when its nose reaches
       it): the player's passes, or the AI's of the player's car while it drives it. The time of each: the instant of
       the step whose pass met it (the player's: its call's start plus the pass's time into it; the AI's: its tick's
       clock) less the part of that tick before the line. */
    double cross[TRIGGER_N];
    int bits, k;
    if (pl_ai()) {
        bits = ai_player_trig_take(cross);
    } else {
        double tin[TRIGGER_N], part[TRIGGER_N];
        bits = phys_trigger_take(tin, part);
        for (k = 0; k < TRIGGER_N; k++) cross[k] = (g_obj_call_t0 + tin[k]) - part[k];
    }
    g_trig_step = bits;
    if (bits & TRIGGER_PITIN) {
        g_in_pits = 1;
        /* Driven by the AI, the pit object's part alone: the messages, the automatic pit menu and the closed lane's
           test are the player's. */
        if (!pl_ai()) pit_lane_in();
        else pit_object_in();
    }
    if (bits & TRIGGER_PITOUT) {
        /* The exit's checks (closed exit, speeding) are for a car that is in the pits: not for the car leaving its slot
           of [ALTGRID] in the lane. */
        int was = g_in_pits;
        g_in_pits = 0;
        g_left_garage = 1;
        /* The limiter's switch stays as it is: nothing in the game turns it off at the exit (the game's switch is
           called only by the command, Autopit and the AI's hand-overs), hence the hint of the limiter left on. */
        if (!pl_ai()) {
            if (was) pit_lane_out();
        } else if (was) {
            /* The AI driving the car out of the pits (type 1): the red light's check, then the pit object. */
            exit_under_red();
            pit_object_out();
        }
    }
    if (bits & (TRIGGER_PITIN | TRIGGER_PITOUT)) phys_set_pit_lane(g_in_pits);
    /* The timing points count in their order only, the line, sector 1, sector 2, the line (spec_classement 3,
       spec_seances 3.3): a crossing out of order (the line from a grid slot behind it, in the pit lane before the first
       sector) is no timing point. */
    if ((bits & TRIGGER_SECTOR1) && g_cur_sector == 0) {
        const Session *s = session();
        g_cur_sector = 1;
        g_s1_seen |= 1;
        if (g_lap_start >= 0) g_split_now[1] = g_sector[0] = cross[1] - g_lap_start;
        if (g_green) results_cross(0, 1, g_clock, cross[1], 0, 0, 0);
        /* A stop/go or a drive-through with one lap left (spec_penalites 6.2). */
        if (!g_in_pits && g_finish_status == 0 && pits_open_player()) {
            int k;
            for (k = 0; k < g_pen_n; k++) {
                if (g_pen[k].type <= PEN_DRIVE_THROUGH && g_pen[k].laps == 1) {
                    say(lang_tr("Enter Pits This Lap To Serve Penalty"));
                    break;
                }
            }
        }
        /* The qualifying's allowance (spec_seances 5): in its last lap, at each sector line, with No AI Control. */
        if (g_green && s->kind == SES_QUALIFY && s->laps > 0 && g_lap == s->laps - 1 && settings_value("No AI Control", 1) > 0.5f)
            say(lang_tr("Enter Pits To Avoid Exceeding Lap Allowance"));
    }
    if ((bits & TRIGGER_SECTOR2) && g_cur_sector == 1) {
        const Session *s = session();
        g_cur_sector = 2;
        if (g_lap_start >= 0) g_split_now[2] = g_sector[1] = cross[2] - g_lap_start;
        if (g_green) results_cross(0, 2, g_clock, cross[2], 0, 0, 0);
        if (g_green && s->kind == SES_QUALIFY && s->laps > 0 && g_lap == s->laps - 1 && settings_value("No AI Control", 1) > 0.5f)
            say(lang_tr("Enter Pits To Avoid Exceeding Lap Allowance"));
    }
    if ((bits & TRIGGER_FINISH) && g_cur_sector == 2) {
        /* A rolling start goes green before the line (start_update); the line itself only times laps. */
        g_cur_sector = 0;
        if (g_green) finish_lap(cross[0]);
    }
}

const char *race_session_name(void) {
    return g_session_count ? k_session_names[session()->kind] : "";
}

/* The monitor's session time (spec_menus_seance_options 2.7): "-:--:--" on a test day; outside a race "Paused" while
   the session is paused (the French dictionary's "Suspendu"), else the time left r = end - clock + 1 as h:mm:ss once
   the session has begun ("0:00:00" when r <= 0, "-:--:--" before its start); a race never says "Paused" (its branch has
   no such text: paused, it keeps its laps or its progress); a race by laps "m/N laps" (m the most laps of any car, "N
   laps" before the first), by time "a/b mins" ("a.a/b.b hours" for a race of more than an hour), by both "p% complete"
   (the further of the two); "*" after it when the game's time scale is not 1: the factor Time Acceleration sets
   (spec_menus_seance_options 2.7, spec_annexes_physique 7.1 point 10, spec_commandes 11.3), not the weather's
   RaceTimeScale. */
void race_session_clock(char *out, size_t cap) {
    const Session *s = session();
    size_t n;
    if (!g_session_count) {
        out[0] = 0;
        return;
    }
    if (s->kind == SES_TEST) {
        str_copy(out, cap, "-:--:--");
    } else if (s->kind != SES_RACE && (g_exit_menu || g_paused)) {
        /* "Paused", "complete", "laps", "hours", "mins" through the dictionary. */
        str_copy(out, cap, lang_tr("Paused"));
    } else if (s->kind != SES_RACE) {
        float r = s->seconds > 0 ? CLK24(GREEN_DELAY + s->seconds - g_clock) + 1.0f : CLK24(g_clock - GREEN_DELAY);
        int sec = r > 0 ? (int)r : 0;
        if (s->seconds > 0 && r > 0 && (r >= 1920000.0f || g_clock <= GREEN_DELAY)) {
            /* Before the session's start (the clock not past it), or a time beyond the game's bound: the default text
               stays. */
            str_copy(out, cap, "-:--:--");
        } else {
            snprintf(out, cap, "%d:%.2d:%.2d", sec / 3600, sec / 60 % 60, sec % 60);
        }
    } else {
        int total = laps_total(), most = g_lap, i;
        int timed = s->seconds > 0 && s->seconds < 1920000.0f;
        float run = g_green ? g_clock - g_green_time : 0;
        for (i = 0; i < ai_count(); i++) {
            int laps = 0;
            if (!ai_present(i)) continue;
            ai_timing(i, &laps, 0, 0, 0);
            if (laps > most) most = laps;
        }
        if (total > 0 && most > total) most = total;
        if (total > 0 && timed) {
            float p = sim_fmaxf((float)most / (float)total, run / s->seconds);
            snprintf(out, cap, "%d%% %s", (int)(100.0f * sim_fminf(p, 1.0f)), lang_tr("complete"));
        } else if (total > 0) {
            if (most > 0) snprintf(out, cap, "%d/%d %s", most, total, lang_tr("laps"));
            else snprintf(out, cap, "%d %s", total, lang_tr("laps"));
        } else if (timed) {
            if (s->seconds > 3600.0f) snprintf(out, cap, "%.1f/%.1f %s", run / 3600.0f, s->seconds / 3600.0f, lang_tr("hours"));
            else snprintf(out, cap, "%d/%d %s", (int)(run / 60.0f), (int)(s->seconds / 60.0f + 0.5f), lang_tr("mins"));
        } else {
            out[0] = 0;
        }
    }
    n = strlen(out);
    if (fabsf(g_time_acc - 1.0f) > 1e-4f && n + 1 < cap) snprintf(out + n, cap - n, "*");
}

int race_session_over(void) {
    return g_over;
}

/* Private qualifying (QUICK PrivateQualifying: 0 no, 1 yes, 2 the rFm's, season's or track's PrivateQualifying): the
   monitor's session name takes " (PRIVATE)". */
int race_session_private(void) {
    float v;
    if (!g_active || !g_session_count || session()->kind != SES_QUALIFY) return 0;
    v = settings_value("PrivateQualifying", 2);
    if (v > 1.5f) v = scoring("PrivateQualifying", 0);
    return v > 0.5f;
}


int race_lap(void) {
    return g_lap;
}

float race_lap_time(void) {
    return g_lap_start >= 0 ? g_clock - g_lap_start : -1.0f;
}

float race_last_lap(void) {
    return g_last_lap;
}

float race_best_lap(void) {
    return g_best_lap;
}

typedef struct Field {
    RaceStanding s;
    AiScore sc;  /* timing sector, lap-open mark, lap distance cut on the line, scoring distance, grid slot */
    float speed;
    int key;     /* 0 the player, 1 + the AI index */
} Field;

/* The order (spec_classement 2): the field is sorted every 0.25 s (every frame while a caution is pending); between two
   sorts the places hold, and each car's previous place breaks the ties. One rank per row (the field's cars,
   GAME_FIELD_MAX); a car not ranked yet comes after every ranked one, by its row. */
static int g_rank[GAME_FIELD_MAX];
static float g_rank_at = -1.0f;
static int g_rank_n, g_rank_session = -1;

static int rank_of(const Field *f) {
    return g_rank[f->key] > 0 ? g_rank[f->key] : GAME_FIELD_MAX + f->key;
}

static int prev_cmp(const void *a, const void *b) {
    return rank_of(a) - rank_of(b);
}

/* A race before the green: the grid. */
static int grid_cmp(const void *a, const void *b) {
    const Field *fa = a, *fb = b;
    int ga = fa->sc.grid > 0 ? fa->sc.grid : GAME_SLOTS, gb = fb->sc.grid > 0 ? fb->sc.grid : GAME_SLOTS;
    return ga != gb ? ga - gb : prev_cmp(a, b);
}

/* A race from the green: disqualified cars last; more laps first; on as many laps, a car that took the flag behind one
   that did not, two that did by their race time; on lap 0, a car whose lap is not open yet (nor sector 1 nor the line
   since the lights or the green) behind; then the higher timing sector, the longer scoring distance, the previous
   place. A retired car is placed by its laps and the distance it had: only a disqualification sends a car to the
   back. */
static int race_cmp(const void *a, const void *b) {
    const Field *fa = a, *fb = b;
    if (fa->s.status == 3 || fb->s.status == 3) return fa->s.status != fb->s.status ? (fa->s.status == 3 ? 1 : -1) : prev_cmp(a, b);
    if (fa->s.laps != fb->s.laps) return fb->s.laps - fa->s.laps;
    if (fa->s.status == 1 || fb->s.status == 1) {
        if (fa->s.status != fb->s.status) return fa->s.status == 1 ? 1 : -1;
        if (fa->s.finish_t != fb->s.finish_t) return fa->s.finish_t < fb->s.finish_t ? -1 : 1;
        return prev_cmp(a, b);
    }
    if (fa->s.laps == 0 && (fa->sc.mark != 0) != (fb->sc.mark != 0)) return fa->sc.mark ? -1 : 1;
    if (fa->sc.tsec != fb->sc.tsec) return fb->sc.tsec - fa->sc.tsec;
    if (fa->sc.hold != fb->sc.hold) return fa->sc.hold > fb->sc.hold ? -1 : 1;
    return prev_cmp(a, b);
}

/* Other sessions: disqualified last, a car with a time before one without, the best lap, the previous place. */
static int other_cmp(const void *a, const void *b) {
    const Field *fa = a, *fb = b;
    int ta = fa->s.best > 0, tb = fb->s.best > 0;
    if (fa->s.status == 3 || fb->s.status == 3) return fa->s.status != fb->s.status ? (fa->s.status == 3 ? 1 : -1) : prev_cmp(a, b);
    if (ta != tb) return ta ? -1 : 1;
    if (ta && fa->s.best != fb->s.best) return fa->s.best < fb->s.best ? -1 : 1;
    return prev_cmp(a, b);
}

/* Where a car is in the race, for the gaps: laps x L + the lap distance cut on the line, a car on lap 0 whose lap is
   not open yet counting as lap -1. */
static float race_x(const Field *f, float L) {
    int laps = f->s.laps == 0 && f->sc.mark == 0 ? -1 : f->s.laps;
    return (float)laps * L + f->sc.dist;
}

int race_field_n(void) {
    return 1 + ai_count();
}

/* The server's standings on a client (race_net_order): the cars' ids in its order (-1 the player, else the AI index). */
static int g_norder[GAME_SLOTS], g_norder_n;

static void net_order_apply(Field *field, int n) {
    Field tmp[n > 0 ? n : 1];
    unsigned char used[n > 0 ? n : 1];
    int m = 0, k, i;
    memset(used, 0, sizeof(used));
    for (k = 0; k < g_norder_n; k++) {
        for (i = 0; i < n; i++) {
            if (used[i] || field[i].s.ai != g_norder[k]) continue;
            used[i] = 1;
            tmp[m++] = field[i];
            break;
        }
    }
    for (i = 0; i < n; i++) {
        if (!used[i]) tmp[m++] = field[i];
    }
    memcpy(field, tmp, sizeof(Field) * (size_t)n);
}

void race_net_order(const int *id, int n) {
    int k;
    g_norder_n = 0;
    for (k = 0; id && k < n && k < GAME_SLOTS; k++) g_norder[g_norder_n++] = id[k];
    g_rank_at = -1.0f;
}

int race_standings(RaceStanding *out, int cap) {
    Field field[race_field_n()];
    /* Without the local player's car: the kiosk; a multiplayer client without a car of its own (a spectator, a
       passenger: no slot, spec_multijoueur 6.1, so no vehicle of its own in the standings). */
    int none = g_no_player || (g_net_mode && net_spectating());
    int n = 0, i, race = race_session_is_race();
    float L = track_lap_length();
    if (!g_active || !out || cap < 1) return 0;
    if (g_rank_session != g_session || g_clock < g_rank_at) {
        memset(g_rank, 0, sizeof(g_rank));
        g_rank_session = g_session;
        g_rank_at = -1.0f;
        memset(&g_pl_score, 0, sizeof(g_pl_score));
    }
    memset(&field[0], 0, sizeof(field[0]));
    apps_driver(field[0].s.name, sizeof(field[0].s.name), field[0].s.team, sizeof(field[0].s.team), field[0].s.cls, sizeof(field[0].s.cls));
    field[0].s.laps = g_lap;
    field[0].s.best = g_best_lap;
    field[0].s.player = 1;
    field[0].s.ai = -1;
    field[0].s.status = race ? g_finish_status : 0;
    field[0].s.finish_t = race ? g_finish_t : 0;
    field[0].s.dnf_why = race ? g_dnf_why : 0;
    if (field[0].s.status != 2) player_score(&g_pl_score);
    field[0].sc = g_pl_score;
    field[0].sc.grid = g_weekend.grid_slot + 1;
    field[0].speed = g_driving ? phys_speed() : 0;
    /* Without the local player's car the field is the AI's alone; the cars keep their keys. */
    n = none ? 0 : 1;
    for (i = 0; i < ai_count() && n < (int)(sizeof(field) / sizeof(field[0])); i++) {
        Field *f = &field[n];
        if (!ai_present(i)) continue;
        memset(f, 0, sizeof(*f));
        ai_driver(i, f->s.name, sizeof(f->s.name), f->s.team, sizeof(f->s.team), f->s.cls, sizeof(f->s.cls));
        ai_timing(i, &f->s.laps, &f->s.best, 0, &f->speed);
        ai_score(i, &f->sc);
        f->s.ai = i;
        f->key = none ? n + 1 : n;
        f->s.status = race ? ai_finish_status(i) : 0;
        if (race) ai_result(i, &f->s.finish_t, &f->s.dnf_why);
        n++;
    }
    if (g_rank_at < 0 || n != g_rank_n || CLK24(g_clock - g_rank_at) >= 0.25f || (race && g_yel == YEL_PENDING)) {
        /* A race whose end was simulated before the green is classified as a race too (the session in phase 8,
           spec_championnat 13 No. 7). */
        qsort(field, (size_t)n, sizeof(field[0]), !race ? other_cmp : g_green || g_sim_done ? race_cmp : grid_cmp);
        /* A multiplayer client: the server's standings (its class 3 subtype 5: each car takes its place), the cars it
           has not placed after them in this machine's order. */
        if (g_net_mode == 2 && g_norder_n > 0) net_order_apply(field, n);
        for (i = 0; i < n; i++) g_rank[field[i].key] = i + 1;
        g_rank_at = g_clock;
        g_rank_n = n;
    } else {
        qsort(field, (size_t)n, sizeof(field[0]), prev_cmp);
    }
    /* Gaps to the leader (the monitor's GAP column, spec_commissaire 2.2): laps down, else the time behind, which on
       the same lap adds up the gaps car to car (distance between them over the speed of the one behind); once both
       have the flag, the difference of their race times. */
    for (i = 0; i < n; i++) {
        field[i].s.laps_down = i == 0 ? 0 : field[0].s.laps - field[i].s.laps;
        if (field[i].s.laps_down < 0) field[i].s.laps_down = 0;
        if (i == 0) {
            field[i].s.gap = 0;
        } else if (field[i].s.status == 1 && field[0].s.status == 1) {
            field[i].s.gap = sim_fmaxf(0, field[i].s.finish_t - field[0].s.finish_t);
        } else if (field[i].s.laps_down == 0) {
            float ds = race_x(&field[i - 1], L) - race_x(&field[i], L);
            float sp = field[i].speed > 8.0f ? field[i].speed : 8.0f;
            if (ds < 0) ds = 0;
            field[i].s.gap = field[i - 1].s.gap + ds / sp;
        } else {
            field[i].s.gap = 0;
        }
        if (i < cap) out[i] = field[i].s;
    }
    return n < cap ? n : cap;
}

int race_laps_total(void) {
    return g_active && race_session_is_race() ? laps_total() : 0;
}

/* The session's lap limit: the race's laps with those the cautions added, a session's <Session>Laps (12 in a qualifying
   without the key); 0 none. */
int race_lap_limit(void) {
    if (!g_active || !g_session_count) return 0;
    return race_session_is_race() ? laps_total() : session()->laps;
}

/* ---------- Results, the simulated end of a session, restarts, leaving the car ----------
   spec_menus_seance_options 2.6, 2.9 and 3. Nothing here runs per frame: the simulation and the files are made at the
   button or the key that asks for them. */

/* A number of an ini-style file ("Key="value" // comment"), fallback when absent. */
int ini_int(const char *path, const char *key, int fallback) {
    uint8_t *text = 0;
    size_t size = 0, kl = strlen(key);
    const char *p;
    int v = fallback;
    if (!read_file(path, &text, &size) || !text) return fallback;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    for (p = (const char *)text; p && *p;) {
        const char *e = strchr(p, '\n');
        while (*p == ' ' || *p == '\t') p++;
        if (strncasecmp(p, key, kl) == 0) {
            const char *q = p + kl;
            while (*q == ' ' || *q == '\t') q++;
            if (*q == '=') {
                q++;
                while (*q == ' ' || *q == '"') q++;
                v = atoi(q);
                break;
            }
        }
        p = e ? e + 1 : 0;
    }
    free(text);
    return v;
}

/* The weekend's header (spec 3.3): the setting, the profile, the rFm, the GDB's names, the AIW lap, the race's laps and
   minutes, the rules of the mode, the opponents' filter, the connection of Multiplayer.ini; the PLR's Multi-session
   Results, Number Race Results and Disconnected Results. */
void results_open(void) {
    ResultsWeekend w;
    const Rfm *rfm = g_weekend.rfm;
    char player[48], team[32], cls[16], venue[96], course[96], event[96], dir[PATH_CAP], path[PATH_CAP];
    float free_settings;
    memset(&w, 0, sizeof(w));
    apps_driver(player, sizeof(player), team, sizeof(team), cls, sizeof(cls));
    if (!track_gdb_text("VenueName", venue, sizeof(venue))) venue[0] = 0;
    if (!track_gdb_text("TrackName", course, sizeof(course))) course[0] = 0;
    if (!track_gdb_text("EventName", event, sizeof(event))) event[0] = 0;
    w.root = apps_root();
    {
        /* The game mode (Settings Type): 1 "Practice", 2 "Quick Race" (the kiosk's), 3 "Race Weekend", 4 "Season", 5
           "Multiplayer", else "Unknown" (spec_petits_systemes 9). */
        static const char *const names[6] = {"Unknown", "Practice", "Quick Race", "Race Weekend", "Season", "Multiplayer"};
        int mode = apps_get_game_mode();
        w.setting = names[mode >= 1 && mode <= 5 ? mode : 0];
    }
    w.player_file = player;
    w.mod = rfm ? rfm->file : "";
    w.season = "";
    w.venue = venue;
    w.course = course;
    w.event = event;
    w.track_length = track_lap_length();
    w.race_laps = g_weekend.race_laps;
    w.race_time = g_weekend.race_minutes;
    w.mech_fail_rate = (int)settings_value("Failure Rate", 1);
    w.damage_mult = (int)settings_value("Damage Multiplier", 50);
    w.fuel_mult = settings_value("Fuel Consumption Multiplier", 1);
    w.tire_mult = settings_value("Tire Wear Multiplier", 1);
    w.vehicles_allowed = apps_opponent_filter();
    w.parc_ferme = (int)settings_value("ParcFerme", 3);
    w.fixed_setups = (int)settings_value("Fixed Setups", 0);
    /* FreeSettings -1: the GDB's or the rFm's; -1 there too gives 11, the value of the player's files. */
    free_settings = settings_value("FreeSettings", -1);
    if (free_settings < 0) free_settings = scoring("FreeSettings", -1);
    w.free_settings = free_settings < 0 ? 11 : (int)free_settings;
    w.fixed_upgrades = (int)settings_value("Fixed Upgrades", 0);
    w.conn_type = 2;
    w.conn_up = w.conn_down = 64;
    snprintf(dir, sizeof(dir), "%s/UserData", plat_own_root(apps_root()));
    if (find_ci(dir, player, path, sizeof(path))) {
        char file[PATH_CAP];
        str_copy(dir, sizeof(dir), path);
        if (find_ci(dir, "Multiplayer.ini", file, sizeof(file))) {
            w.conn_type = ini_int(file, "Net Connection Type", 2);
            w.conn_up = ini_int(file, "Upstream Rated KBPS", 64);
            w.conn_down = ini_int(file, "Downstream Rated KBPS", 64);
        }
    }
    w.multi_session = settings_value("Multi-session Results", 0) > 0.5f;
    w.keep = (int)settings_value("Number Race Results", 10);
    w.disconnected = settings_value("Disconnected Results", 1) > 0.5f;
    results_weekend_open(&w);
}

/* The cars of the session in the results: the player (slot 0) and each AI car by its vehicle slot. A car already listed
   keeps its laps. */
void results_field(void) {
    char name[48], team[32], cls[16];
    unsigned char code[8];
    int i;
    if (g_rp_replay_mode) return;
    /* A multiplayer client without a slot (a spectator, a passenger) has no car in the session. */
    if (!g_no_player && !(g_net_mode && net_spectating())) {
        apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        results_car(0, name, g_player_veh_path, 1);
        results_drivers(0, (const char (*)[64])g_driver_name, g_driver_n, g_driver_cur);
        if (phys_def_upgrade_code(0, code)) results_car_code(0, code);
    }
    for (i = 0; i < ai_count(); i++) {
        AiDash d;
        if (!ai_present(i)) continue;
        ai_driver(i, name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        results_car(ai_slot(i), name, ai_dash(i, &d) ? d.veh_file : "", 0);
        if (ai_upgrade_code(i, code)) results_car_code(ai_slot(i), code);
    }
}

/* ControlAndAids of the player (spec 3.3): "PlayerControl", then each aid in use (its effective level). */
static void player_aids(char *out, size_t cap) {
    static const struct {
        int aid;
        const char *name;
        int level;
    } k[] = {{PHYS_AID_TC, "TC", 1},           {PHYS_AID_ABS, "ABS", 1},          {PHYS_AID_STABILITY, "Stability", 1},
             {PHYS_AID_SHIFT, "AutoShift", 1}, {PHYS_AID_STEERING, "Steering", 1}, {PHYS_AID_BRAKING, "Braking", 1},
             {PHYS_AID_CLUTCH, "Clutch", 0},   {PHYS_AID_INVULNERABLE, "Invulnerable", 0}, {PHYS_AID_OPPOSITE, "Opposite", 0},
             {PHYS_AID_SPIN, "SpinRecovery", 0}, {PHYS_AID_AUTOPIT, "AutoPit", 0}, {PHYS_AID_LIFT, "AutoLift", 0},
             {PHYS_AID_BLIP, "AutoBlip", 0}};
    size_t i, n;
    str_copy(out, cap, "PlayerControl");
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        int lv = phys_aid_level(k[i].aid);
        if (lv <= 0) continue;
        n = strlen(out);
        if (n + 2 >= cap) break;
        if (k[i].level) snprintf(out + n, cap - n, ",%s=%d", k[i].name, lv);
        else snprintf(out + n, cap - n, ",%s", k[i].name);
    }
}

/* The session ends: the results' block is closed in the session's order, then written (results.c), and the replay is
   closed by the next start_session. */
void session_close(void) {
    RaceStanding st[race_field_n()];
    ResultsDriver d[race_field_n()];
    int n, i, k, m = 0, race = race_session_is_race();
    if (!g_active || g_rp_replay_mode || !g_session_count) return;
    g_rank_at = -1.0f;
    n = race_standings(st, race_field_n());
    for (i = 0; i < n; i++) {
        ResultsDriver *r = &d[m++];
        memset(r, 0, sizeof(*r));
        r->slot = st[i].ai < 0 ? 0 : ai_slot(st[i].ai);
        r->position = i + 1;
        r->class_position = 1;
        for (k = 0; k < i; k++) {
            if (strcasecmp(st[k].cls, st[i].cls) == 0) r->class_position++;
        }
        r->laps = st[i].laps;
        r->best = st[i].best;
        if (race) {
            AiScore sc;
            r->status = st[i].status;
            r->dnf_why = st[i].dnf_why;
            r->finish_t = st[i].finish_t;
            r->grid = st[i].ai < 0 ? g_weekend.grid_slot + 1 : (ai_score(st[i].ai, &sc) ? sc.grid : 0);
        } else if (st[i].ai >= 0) {
            /* Outside a race (spec_seances 9): "Finished Normally" for a car finished at the lap limit or the end, "DQ";
               no DNF. */
            r->status = ai_finish_status(st[i].ai) == 3 ? 3 : ai_session_done(st[i].ai) ? 1 : 0;
        } else {
            r->status = g_finish_status == 1 || g_finish_status == 3 ? g_finish_status : 0;
        }
        if (st[i].ai < 0) player_aids(r->aids, sizeof(r->aids));
        else str_copy(r->aids, sizeof(r->aids), "AIControl");
    }
    {
        /* <Points> and <ClassPoints>: the points of the car with its place, then with its class place (spec_championnat
           3.5, 13 No. 8). */
        SeasonCar cars[race_field_n() + 1];
        int ai_of[race_field_n() + 1], nc = race_season_cars(cars, ai_of, race_field_n() + 1), c;
        for (i = 0; i < m && i < n; i++) {
            for (c = 0; c < nc && ai_of[c] != st[i].ai; c++) {
            }
            d[i].points = c < nc ? season_points(cars, nc, c, session()->kind, 0) : 0;
            d[i].class_points = c < nc ? season_points(cars, nc, c, session()->kind, 1) : 0;
        }
    }
    if (race) {
        /* The place on the grid among the cars of the same class. */
        for (i = 0; i < m && i < n; i++) {
            d[i].class_grid = d[i].grid > 0 ? 1 : 0;
            for (k = 0; k < m && k < n; k++) {
                if (k != i && d[k].grid > 0 && d[i].grid > 0 && d[k].grid < d[i].grid && strcasecmp(st[k].cls, st[i].cls) == 0) d[i].class_grid++;
            }
        }
    }
    /* The cars that left the session (Boot) follow, from the results' own list (results.c). */
    results_session_close(d, m, g_clock);
    /* The career's track records and TotalLaps: the player's laps and best lap of the session. */
    if (g_close_hook && !g_no_player) g_close_hook(session()->kind, g_lap, g_best_lap);
}

/* The race grid from the qualifying (the order of its results): the player's slot and every AI entry's, kept for the
   weekend's race. A car without a time is behind those with one (the player in a championship without one starts
   last). */
static void grid_from_qualifying(void) {
    RaceStanding st[race_field_n()];
    int slots = 1 + ai_entries(), map[slots], n, i;
    for (i = 0; i < slots; i++) map[i] = -1;
    g_rank_at = -1.0f;
    n = race_standings(st, race_field_n());
    for (i = 0; i < n; i++) {
        int slot = st[i].ai < 0 ? 0 : ai_slot(st[i].ai);
        if (slot >= 0 && slot < slots) map[slot] = i;
        if (st[i].ai < 0) g_weekend.grid_slot = i;
    }
    ai_set_grid(map, slots);
}

/* A simulated lap's time (spec_seances 12): the base lap b (1.05 x the vehicle profile's lap) and the talent Speed S: x
   = (rand % 40) x 0.01 - 0.01 + 1 - S held to [0, 1], p = x^1.334, r = (rand % 50) x 0.01 + 0.5 at most 1; b + 0.25 b r
   p - 0.25. The two draws are the game's rand (gamerand.h). The keys Qualify Laptime and Race Laptime of the GDBs are
   read by nothing in 1.255 (their names' pointers have no reader). */
static float sim_lap_time(float base, float speed) {
    float x = (float)(game_rand() % 40) * 0.01f - 0.01f + 1.0f - speed, p, r;
    if (x > 1.0f) x = 1.0f;
    if (x < 0) x = 0;
    p = sim_powf(x, 1.334f);
    r = (float)(game_rand() % 50) * 0.01f + 0.5f;
    if (r > 1.0f) r = 1.0f;
    return base * 0.25f * (r * p) - 0.25f + base;
}

/* The retirement of a simulated lap: in a race only. A wheel gone is an accident (1) and the mechanical state 2 a
   failure (2); Failure Rate 3 nothing more; else an accident when u <= Crash x 0.01 / limit (the damage is always on),
   then, failures on, a failure when u <= (1 - 0.01 x CompletedLaps) / limit x k; limit the session's lap limit (2^31 -
   1 without one), u the shared table's next value (particles_u). Returns 0, 1 or 2. */
static int sim_retire(const AiSim *a, int race, float limit, int failures, float k, int rate) {
    int r = 0;
    if (!race) return 0;
    if (a->wheels_off > 0) return 1;
    if (a->mech == 2) return 2;
    if (rate == 3) return 0;
    if (particles_u() <= a->crash * 0.01f / limit) r = 1;
    if (!failures || r == 1) return r;
    return particles_u() <= (1.0f - 0.01f * a->done_laps) / limit * k ? 2 : r;
}

/* The reason of a simulated retirement: 6 the accident; for a failure the shared table's next u: under 0.3 engine (1),
   0.45 gearbox (2), 0.6 clutch (3), 0.75 suspension (4), 0.89 brakes (5), 0.91 (7), 0.93 electronics (8), 0.96 fuel
   (9), else none (0). */
static int sim_reason(int r) {
    float u;
    if (r == 1) return 6;
    u = particles_u();
    return u < 0.3f ? 1 : u < 0.45f ? 2 : u < 0.6f ? 3 : u < 0.75f ? 4 : u < 0.89f ? 5 : u < 0.91f ? 7 : u < 0.93f ? 8 : u < 0.96f ? 9 : 0;
}

/* FINISH SESSION (spec_seances 12, spec_championnat 13 No. 7): every AI car goes back to its garage, then the rest of
   the session is run by steps of 45 s of the session's clock. Each AI car still racing - laps under the limit, outside
   a race also laps + 2 under it and, outside the qualifying, laps no more than its current planned stop - adds the step
   to its time on its lap (from 0: a lap begun is begun again); its lap's time is drawn when it has none (sim_lap_time);
   once its time passes it, the lap either retires it (sim_retire, sim_reason) or counts - 1 lap in a race, 3 outside
   (out, timed, in) - with its time, its best and the overshoot carried on; it finishes at the lap limit, or in a race
   once a car had finished at the step's start (that step ends the race). The run stops at the step that finds the
   session's length (end - start) under the clock (compared as such), when nobody lapped, or after the race's first
   flag. Then every car with a lap drawn finishes that lap (one lap, its time to the clock) and every car still at
   status 0, the player's included, is finished; outside a race the clock goes to the end + 1 s. The player's car is
   never simulated. */
void race_finish_session(void) {
    const Session *s;
    int n = ai_count(), cars = n > 0 ? n : 1, i, race, place[cars], touched[cars], rate, failures, guard, go = 1;
    float k = 0, limit, tlim, sim, start, base[cars], lap[cars], acc[cars];
    AiSim a[cars];
    RaceStanding st[race_field_n()];
    if (!g_active || g_rp_replay_mode || !g_session_count || g_sim_done) return;
    s = session();
    race = s->kind == SES_RACE;
    /* Failure Rate: 1 a failure factor of 1, in a race 1 / s; 2 a factor of 1; 0 and 3 no failures. */
    rate = (int)settings_value("Failure Rate", 2);
    failures = rate == 1 || rate == 2;
    k = rate == 2 ? 1.0f : rate == 1 ? (race ? 1.0f / failure_scale() : 1.0f) : 0;
    if (!(k > 0)) failures = 0;
    limit = race ? (float)(laps_total() > 0 ? laps_total() : 0x7FFFFFFF) : (float)(s->laps > 0 ? s->laps : 0x7FFFFFFF);
    /* The session's start and its length end - start, compared with the clock as such. A race left before its green has
       no end yet in the game (its loop would only stop at a flag); the port starts its time at the simulation then
       (port's reading). */
    start = race ? (g_green ? g_green_time : g_clock) : GREEN_DELAY;
    tlim = s->seconds > 0 ? (race && !g_green ? g_clock + s->seconds : s->seconds) : 3.4e38f;
    sim = g_clock;
    for (i = 0; i < cars; i++) place[i] = touched[i] = 0;
    g_rank_at = -1.0f;
    {
        int m = race_standings(st, race_field_n()), r;
        for (r = 0; r < m; r++) {
            if (st[r].ai >= 0 && st[r].ai < n) place[st[r].ai] = r + 1;
        }
    }
    for (i = 0; i < n; i++) {
        lap[i] = -1.0f;
        acc[i] = 0;
        base[i] = 0;
        /* A remote car (multiplayer) is its own machine's: never simulated here. */
        if (!ai_present(i) || ai_remote(i) || !ai_sim_get(i, &a[i])) continue;
        touched[i] = 1;
        base[i] = a[i].base;
    }
    for (guard = 0; go && guard < 100000; guard++) {
        int over = 0, any = 0;
        if (tlim > 0 && tlim <= sim) {
            go = 0;
            break;
        }
        if (race) {
            for (i = 0; i < n; i++) over |= touched[i] && a[i].status == 1;
            over |= g_finish_status == 1;
        }
        sim += 45.0f;
        for (i = 0; i < n; i++) {
            int r;
            float carry;
            acc[i] += 45.0f;
            if (!touched[i] || a[i].status != 0 || !(base[i] > 0) || !((float)a[i].laps < limit)) continue;
            if (!race && !((float)(a[i].laps + 2) < limit && (s->kind == SES_QUALIFY || a[i].laps <= a[i].plan_lap))) continue;
            any = 1;
            if (lap[i] < 0) lap[i] = sim_lap_time(base[i], a[i].skill);
            if (!(acc[i] > lap[i])) continue;
            r = sim_retire(&a[i], race, limit, failures, k, rate);
            if (r) {
                a[i].status = 2;
                a[i].dnf_why = sim_reason(r);
            } else {
                carry = acc[i] - lap[i];
                a[i].laps += race ? 1 : 3;
                a[i].last = lap[i];
                if (!(a[i].best > 0) || lap[i] < a[i].best) a[i].best = lap[i];
                results_cross(ai_slot(i), 0, sim - carry, sim - carry, lap[i], a[i].fuel, place[i]);
                if ((float)a[i].laps >= limit || over) {
                    a[i].status = 1;
                    a[i].finish_t = sim - start - carry;
                    if (race) go = 0;
                }
                acc[i] -= lap[i];
            }
            lap[i] = -1.0f;
        }
        g_clock += 45.0f;
        if (!any) go = 0;
    }
    /* A lap drawn is finished, then every car still racing is finished. */
    for (i = 0; i < n; i++) {
        if (!touched[i] || a[i].status == 2 || a[i].status == 3) continue;
        if (lap[i] > 0) {
            a[i].laps++;
            a[i].status = 1;
            a[i].finish_t = sim + (lap[i] - acc[i]) - start;
        }
        if (a[i].status == 0) a[i].status = 1;
    }
    for (i = 0; i < n; i++) {
        if (touched[i]) ai_sim_set(i, &a[i]);
    }
    if (g_finish_status == 0) {
        g_finish_status = 1;
        g_finish_t = race && g_green ? g_clock - g_green_time : 0;
    }
    if (!race && s->seconds > 0) g_clock = GREEN_DELAY + s->seconds + 1.0f;
    if (race) g_checkered = 1;
    g_over = 1;
    g_sim_done = 1;
    g_rank_at = -1.0f;
}

/* NEXT SESSION (spec_menus_seance_options 2.6): a qualifying session is first run to its end (the grid needs times) and
   gives the race grid; the session is closed (results) and the next one ticked begins (the sessions not ticked are not
   in the weekend). */
int race_next_session(void) {
    if (!g_active || g_session + 1 >= g_session_count) {
        return 0;
    }
    if (session()->kind == SES_QUALIFY) {
        /* The end of the qualifying is simulated only with Run Qualify (spec_championnat 13 No. 5); its standings give
           the grid either way. Never in multiplayer: a server's next session goes straight to the session's change
           (spec_multijoueur 8.6), on the host as on every client, so that a car still running keeps its status on every
           machine. */
        if (!g_sim_done && g_weekend.run[4] && g_net_mode == 0) race_finish_session();
        grid_from_qualifying();
    }
    if (g_next_hook) g_next_hook(session()->kind, g_sessions[g_session + 1].kind);
    session_close();
    g_driving = 0;
    start_session(g_session + 1);
    return 1;
}

void race_set_next_hook(void (*fn)(int from_kind, int to_kind)) {
    g_next_hook = fn;
}

void race_set_career_hooks(void (*start)(int kind, int grid), void (*close)(int kind, int laps, float best), void (*restart)(void)) {
    g_start_hook = start;
    g_close_hook = close;
    g_restart_hook = restart;
}

float race_weekend_distance(void) {
    return g_weekend_m;
}

float race_drive_share(void) {
    float t = g_drive_own + g_drive_other;
    return t > 0 ? g_drive_own / t : -1.0f;
}

int race_take_timed_laps(float *T, int *count, int cap) {
    int i, n = g_timed_n < cap ? g_timed_n : cap;
    for (i = 0; i < n; i++) {
        T[i] = g_timed_T[i];
        count[i] = g_timed_k[i];
    }
    g_timed_n = 0;
    g_timed_laps = 0;
    return n;
}

int race_session_kind(void) {
    if (!g_active || !g_session_count) return 0;
    return session()->kind;
}

int race_season_cars(SeasonCar *cars, int *ai_of_car, int cap) {
    RaceStanding st[race_field_n()];
    int n, i, k, m = 0, champ = settings_is_champ();
    if (!g_active || !g_session_count) return 0;
    g_rank_at = -1.0f;
    n = race_standings(st, race_field_n());
    /* The order of the vehicle slots: the player is slot 0, or slot N after the AI entries in a championship. */
    for (k = -1; k <= ai_count(); k++) {
        int want = champ ? (k == ai_count() ? -1 : k) : k;
        if (champ && k == -1) continue;
        for (i = 0; i < n && m < cap; i++) {
            SeasonCar *c;
            const ResultsLap *laps = 0;
            int j, count;
            if (st[i].ai != want) continue;
            c = &cars[m];
            memset(c, 0, sizeof(*c));
            c->place = i + 1;
            c->class_place = 1;
            for (j = 0; j < i; j++) {
                if (strcasecmp(st[j].cls, st[i].cls) == 0) c->class_place++;
            }
            c->laps = st[i].laps;
            c->status = st[i].status;
            c->best = st[i].best;
            c->power = ai_power_weight(st[i].ai);
            str_copy(c->cls, sizeof(c->cls), st[i].cls);
            /* Laps led: the laps completed with the first place at the line. */
            count = results_laps(st[i].ai < 0 ? 0 : ai_slot(st[i].ai), &laps);
            for (j = 0; laps && j < count && j < st[i].laps; j++) c->laps_led += laps[j].place == 1;
            if (ai_of_car) ai_of_car[m] = st[i].ai;
            m++;
        }
    }
    return m;
}

int race_mid_session(void) {
    const Session *s;
    RaceStanding st[race_field_n()];
    int n, i, limit, half;
    if (!g_active || !g_session_count) return 0;
    if (g_sim_done || g_over) return 1;
    s = session();
    if (s->kind == SES_RACE) {
        if (g_green && s->seconds > 0 && CLK24(g_clock - g_green_time) >= s->seconds * 0.5f) return 1;
        limit = laps_total();
    } else {
        if (s->seconds > 0 && g_clock >= GREEN_DELAY + s->seconds) return 1;
        limit = s->laps;
    }
    /* (limit + 1) >> 1 laps at the line; without a limit, the first crossing. */
    half = limit > 0 ? (limit + 1) >> 1 : 0;
    g_rank_at = -1.0f;
    n = race_standings(st, race_field_n());
    for (i = 0; i < n; i++) {
        const ResultsLap *laps = 0;
        if (half > 0 ? st[i].laps >= half : results_laps(st[i].ai < 0 ? 0 : ai_slot(st[i].ai), &laps) > 0) return 1;
    }
    return 0;
}

void race_leave_simulate(void) {
    RaceStanding st[race_field_n()];
    int n, i, running = 0;
    if (!g_active || g_rp_replay_mode || !g_session_count || !race_session_is_race()) return;
    g_rank_at = -1.0f;
    n = race_standings(st, race_field_n());
    for (i = 0; i < n; i++) running |= st[i].status == 0;
    if (!running) return;
    if (!g_sim_done) race_finish_session();
    /* The game marks every car still at status 0 finished, the player's with its real laps. */
    if (g_finish_status == 0) {
        g_finish_status = 1;
        g_finish_t = g_green ? g_clock - g_green_time : 0;
    }
    g_rank_at = -1.0f;
}

/* Restart Race: the session is closed (results, replay) and the race starts again, the field in its garages and the
   grid at the next drive. */
void restart_race(void) {
    if (!g_active || !race_session_is_race()) return;
    /* The career pays the race left when it was half done (spec_carriere 2.11), before the session closes. */
    if (g_restart_hook && !g_rp_replay_mode && !g_no_player) g_restart_hook();
    /* A new session: results, models, pit boxes, the track's session (simthread.h). */
    sim_exclusive("restart");
    session_close();
    g_next_how = 1;
    if (g_driving) {
        g_driving = 0;
        g_eye_valid = 0;
        g_view_valid = 0;
        sound_car_mode(SOUND_CAR_MONITOR);
    }
    g_exit_menu = 0;
    start_session(g_session);
}

void race_restart_race(void) {
    snprintf(g_restart_note, sizeof(g_restart_note), "monitor button at %.1f s", g_clock);
    restart_race();
}

/* Restart Weekend: the session is closed and the weekend starts again at its first session, the grid of the setup
   back. */
void race_restart_weekend(void) {
    if (!g_active || g_weekend.test_day || g_rp_replay_mode) return;
    session_close();
    g_driving = 0;
    g_next_how = 2;
    ai_set_grid(0, 0);
    g_weekend.grid_slot = g_grid_slot0;
    start_session(0);
}

/* The monitor's buttons (spec_menus_seance_options 2.6), without the rules of the game mode (apps.c). */
int race_can_drive(void) {
    const Session *s;
    if (!g_active || g_rp_replay_mode || !g_session_count || g_sim_done || g_no_player) return 0;
    /* A multiplayer client without a slot (none given yet, "Not Ready In Time For Race", a spectator) has no car in the
       server's session (spec_multijoueur 8.3). */
    if (g_net_mode == 2 && net_own_slot() < 0) return 0;
    /* (a player's server whose host gave his car at a hot swap: he rides it until it comes back to him) */
    if (g_net_mode && net_spectating()) return 0;
    s = session();
    if (g_finish_status == 3) return 0;
    if (s->kind == SES_RACE) return g_finish_status == 0;
    /* The qualifying's allowance hides RACE from laps - 1 only without No AI Control (spec_seances 5). */
    if (s->kind == SES_QUALIFY && s->laps > 0 && g_lap >= s->laps - 1 && settings_value("No AI Control", 1) < 0.5f) return 0;
    if (s->seconds > 0 && g_clock >= GREEN_DELAY + s->seconds) return 0;
    return 1;
}

int race_can_finish(void) {
    const Session *s;
    int i;
    if (!g_active || g_rp_replay_mode || !g_session_count || g_sim_done) return 0;
    s = session();
    if (s->kind == SES_RACE) {
        if (g_finish_status == 0) return 0;
        if (s->seconds > 0 && g_green && g_clock >= g_green_time + s->seconds) return 0;
        for (i = 0; i < ai_count(); i++) {
            if (ai_present(i) && ai_finish_status(i) == 0) return 1;
        }
        return 0;
    }
    return s->kind != SES_TEST && s->seconds > 0 && g_clock < GREEN_DELAY + s->seconds;
}

int race_can_next(void) {
    int kind;
    if (!g_active || g_rp_replay_mode || !g_session_count || g_session + 1 >= g_session_count) return 0;
    kind = session()->kind;
    return kind >= SES_P1 && kind <= SES_WARMUP;
}

int race_test_day(void) {
    return g_active && g_session_count && session()->kind == SES_TEST;
}

/* Add AI and Boot: the field of the session changes; the results list the new car, the car booted is listed as
   disconnected; a booted car watched gives the camera back to the first car (the player's). */
static int add_field_car(int remote) {
    int i;
    if (!g_active || g_rp_replay_mode) return -1;
    i = remote ? ai_add_remote() : ai_add();
    if (i >= 0) {
        if (i < RP_CARS) g_ai_mass[i] = 0;
        results_field();
        pitboxes_update();
    }
    return i;
}

int race_add_ai(void) {
    return add_field_car(0);
}

int race_add_remote(void) {
    return add_field_car(1);
}

int race_can_add_ai(void) {
    /* The game's test (spec_nombre_adversaires 2.4): outside a race, the vehicles of the session, the player's included
       (a booted car has left the list), under min(Max Opponents + 1, 104), Max Opponents 19 without the key; and the
       session's tables (the console's ~Max Opponents). */
    int bound = rfm_max_opponents(apps_rfm(), 0) + 1, cars = 1 + ai_present_count();
    if (bound > GAME_FIELD_MAX) bound = GAME_FIELD_MAX;
    return g_active && !g_rp_replay_mode && !race_session_is_race() && cars < bound && cars - 1 < ai_capacity();
}

void race_boot(int ai) {
    if (!g_active || g_rp_replay_mode || ai < 0 || ai >= ai_count() || !ai_present(ai)) return;
    ai_boot(ai);
    results_car_gone(ai_slot(ai));
    if (g_watch == ai) g_watch = -1;
    g_rank_at = -1.0f;
    pitboxes_update();
}
