/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The pits (spec_stands): the pit lane's limit and its objects, the pit worker and the crew, the drivers, the pit
   menu, the service's time and the stop's step. */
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

/* Pit lane speed limit by session: RacePitKPH for test days, warm-ups and races, NormalPitKPH otherwise. */
float race_pit_limit_kph(void) {
    int kind = g_session_count ? session()->kind : SES_TEST;
    int racing = kind == SES_TEST || kind == SES_WARMUP || kind == SES_RACE;
    /* The rules' four levels (GDB, season, DefaultScoring, root), 80 without. */
    float kph = g_active ? scoring(racing ? "RacePitKPH" : "NormalPitKPH", 0) : 0;
    if (kph <= 0) kph = g_weekend.pit_kph[racing];
    return kph > 0 ? kph : 80.0f;
}

/* The lane's limit Vp as the game keeps it: a float, the rules' km/h times 0.2777777777777778 in double (game_kph_ms);
   80 km/h gives 22.222221 m/s, one float under 80 / 3.6f. Every reader of the lane's limit takes it: the player's pit
   limiter and messages, the steward's speeding judge, the incidents' lane threshold, the AI's line speed in the lane,
   its wp_wpse point and its caps' floor, the formation's and the caution's files. */
float race_pit_vp(void) {
    return game_kph_ms(race_pit_limit_kph());
}

/* "Pit Speed Limit: N kph" (mph with Speed Units 0), said to the player's car when it has no pit limiter (SpeedLimiter
   0): at the lane's entry and when the player gets in in the lane. "Pit Speed Limit:" and the unit go through the
   dictionary; N is Vp x 3.6 (x 2.236936292054402 in mph) rounded to the nearest integer, ties to even: the game stores
   it with the x87 unit, which rounds in its rounding mode (to the nearest: Direct3D 9 sets the precision, not the
   rounding), whatever the precision of the product. At 80 km/h 79.99999695 gives 80 kph (50 mph), at 100 km/h 100, at
   60 km/h 60. The real game shows 80 entering the lane (the user's check), where the reading took the conversion for a
   truncation (79 at the steps' 53 bits): read again, spec_commandes 23.5. */
void say_pit_speed_limit(void) {
    int kph = settings_value("Speed Units", 1) > 0.5f;
    double p = (double)race_pit_vp() * (kph ? 3.6 : 2.236936292054402);
    char text[96];
    snprintf(text, sizeof(text), "%s %d %s", lang_tr("Pit Speed Limit:"), (int)lrint(p), lang_tr(kph ? "kph" : "mph"));
    say(text);
}

/* The pits open to the player: always without ClosePits; with it, closed while the caution is pending and in its state
   2; in state 3 open to a car at most a lap down, and with exactly one lap down not behind the leader on the lap
   distance. */
int pits_open_player(void) {
    RaceStanding st[race_field_n()];
    int n, d;
    if (!race_session_is_race() || !g_yel_close) return 1;
    if (g_yel == YEL_PENDING || g_yel == YEL_CLOSED) return 0;
    if (g_yel != YEL_LEAD) return 1;
    n = race_standings(st, race_field_n());
    if (n < 1) return 1;
    d = st[0].laps - g_lap;
    if (d > 1) return 0;
    if (d <= 0) return 1;
    {
        AiScore me, ld;
        player_score(&me);
        if (st[0].ai >= 0) ai_score(st[0].ai, &ld);
        else ld = me;
        return me.dist >= ld.dist;
    }
}

/* The pit object's part of the entry into the lane (for every car, whoever drives it; spec_stands 8.3): the stop's
   state 2, the crew shown on the stall; the time stands for the request when none was made. */
void pit_object_in(void) {
    if (game_phase() != 3) g_pl_approach = 1;
    if (g_pit_state != PIT_SERVICE) {
        if (g_pit_state != PIT_REQUESTED) g_pit_request = g_clock;
        g_pit_state = PIT_APPROACH;
        crew_show();
    }
    g_pit_mark = 1;
}

/* Entering the pit lane (spec_penalites 5.1): every car is coming in for service, asked for or not (the entry time then
   stands for the request). The stop is allowed when the pits are open to the player ("Warning: Entered Closed Pitlane
   (Cannot Make Pitstop)" otherwise); the entry is under green without a caution; a car without a pit limiter is told
   the lane's limit; outside a race a timed lap is spoiled. */
void pit_lane_in(void) {
    int asked = g_pit_state == PIT_REQUESTED;
    pit_object_in();
    g_pit_can_stop = pits_open_player();
    if (!g_pit_can_stop) warn("Entered Closed Pitlane (Cannot Make Pitstop)");
    g_pit_green = !race_session_is_race() || g_yel == YEL_NONE;
    /* In the queue: judged at the pit entry (m = 3), before the lane takes it out of its file. */
    if (g_yinfo_status == 10) queue_judge(0, 3);
    g_pit_stopped = 0;
    /* The car's SpeedLimiter, not its switch (the player's object +0x278C). */
    if (!phys_has_speed_limiter()) say_pit_speed_limit();
    if (!race_session_is_race() && ai_player_mark() == 2) {
        ai_player_lap_spoil(0);
        g_lap_spoiled = 1;
    }
    /* Automatic Pit Menu: the entry event, with the request event when the car had not asked. */
    hud_pit_event(0);
    if (!asked) hud_pit_event(1);
}

/* The pit object's part of the exit from the lane (for every car, whoever drives it, at the XPITOUT polygon): the
   stop's state back to 0, the crew and the lane worker hidden. */
void pit_object_out(void) {
    g_pl_approach = 0;
    if (g_pit_state == PIT_LEAVING || g_pit_state == PIT_APPROACH) g_pit_state = PIT_NONE;
    g_garage4 = 0;
    g_pit_mark = 0;
    g_worker.state = 0;
}

/* The exit from the lane under the exit's red light (for the types 0 and 1, spec_drapeaux_joueur 1): the player
   disqualified in a race ("Exiting Pits Under Red"), fined 100 credits elsewhere; the AI driving the player's car
   disqualified in a race without a message or a debit (its status 3; the text and the credits are the human's), nothing
   outside a race (the game fines the type 0 only). */
void exit_under_red(void) {
    if (pit_exit_open() || flag_rules() == 0) return;
    if (!pl_ai()) {
        if (race_session_is_race()) disqualify("Exiting Pits Under Red");
        else fine("Exiting Pits Under Red", 100.0f);
    } else if (race_session_is_race() && g_finish_status != 3) {
        car_done(3, 0);
        ai_player_queue_leave();
        ai_note("aitoggle: out of the pits under the exit's red light: disqualified (Exiting Pits Under Red), no message");
    }
}

/* Leaving the pit lane (spec_penalites 5.2): under the exit's red light a disqualification in a race, a fine of 100
   credits elsewhere; a car that went through without stopping, having come in under green, serves its first
   drive-through. The pit lane's speed is judged by the steward where the car leaves the speed zone. */
void pit_lane_out(void) {
    exit_under_red();
    if (!g_pit_stopped && g_pit_green && pen_count(PEN_DRIVE_THROUGH) > 0) pen_serve(PEN_DRIVE_THROUGH);
    g_pit_can_stop = g_pit_green = 1;
    hud_pit_exit();
    pit_object_out();
}

/* ---------- The player's pit crew, lane worker and box outline (pitcrew.cpp, onscreen.cpp; spec_stands 8.2 to 8.7)
   The game makes them for the local player's car only. The crew (STARTBOX.GMT) stands at the stall from the request (or
   the lane's entry) until the stop's state is 0 again; the lane worker stands in the lane beside the garage, holding the
   car (state 1) until no car of the lane is less than 5.5 s away at a whole second of the state 4, then waving (2); the
   box outline is drawn round the stall (states 1 and 2) and round the grid slot (reconnaissance, or 30 s into a
   formation lap before a standing start) while the car is not lined up. */

/* The game's stop state of the player's car (the pit object's +2020): 1 asked, 2 in the lane for the stall, 3 the
   service, 4 done, and 4 too once placed in its garage until it leaves the lane. */
int stop_state(void) {
    switch (g_pit_state) {
    case PIT_REQUESTED:
        return 1;
    case PIT_APPROACH:
        return 2;
    case PIT_SERVICE:
        return 3;
    case PIT_LEAVING:
        return 4;
    default:
        return g_garage4 && g_in_pits ? 4 : 0;
    }
}

/* The lane worker's place: from the garage spot, the lane's nearest point (a point of the lane, else none) and its
   direction d to the next; none when the garage faces along the lane (|d.f| > 0.8); the left worker when (f x d).y <=
   0, else the right one; at the garage's place along the lane, a quarter of the garage's offset from the line across it
   (2.25 m at least, its side kept), 0.05 x a draw in x and z, turned to face across the lane (its x along d, d turned
   back when the offset is negative) with 0.05 x a draw more, on the ground. Three draws of the game's table are made
   whenever a lane point is found (the port's game_rand_u, gamerand.h). */
void worker_place(void) {
    float g[3], gyaw, f[3], d[3] = {0, 0, 0}, len, along, across, s, pos[3], yaw, y, n[3];
    int i, best = -1, count = track_line_count();
    TrackPoint p, q;
    float bd = 1.0e30f;
    g_worker.side = -1;
    if (g_spawn_spot < 0 || !track_garage(g_spawn_pit, g_spawn_spot, g, &gyaw)) return;
    for (i = 0; i < count; i++) {
        float dd;
        if (!track_line(i, &p) || p.branch == 0) continue;
        dd = (p.x - g[0]) * (p.x - g[0]) + (p.y - g[1]) * (p.y - g[1]) + (p.z - g[2]) * (p.z - g[2]);
        if (dd < bd) {
            bd = dd;
            best = i;
        }
    }
    if (best < 0 || !track_line(best, &p) || p.next < 0 || !track_line(p.next, &q)) return;
    d[0] = q.x - p.x;
    d[1] = q.y - p.y;
    d[2] = q.z - p.z;
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len > 0) {
        for (i = 0; i < 3; i++) d[i] /= len;
    }
    f[0] = -sim_sinf(gyaw);
    f[1] = 0;
    f[2] = -sim_cosf(gyaw);
    if (fabsf(d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) > 0.8f) return;
    g_worker.side = f[2] * d[0] - f[0] * d[2] <= 0 ? 0 : 1;
    along = (g[0] - p.x) * d[0] + (g[1] - p.y) * d[1] + (g[2] - p.z) * d[2];
    across = (g[0] - p.x) * p.px + (g[1] - p.y) * p.py + (g[2] - p.z) * p.pz;
    s = across * 0.25f;
    if (s >= 0 && s < 2.25f) s = 2.25f;
    else if (s <= 0 && s > -2.25f) s = -2.25f;
    pos[0] = p.x + p.px * s + d[0] * along + 0.05f * (2.0f * game_rand_u() - 1.0f);
    pos[1] = p.y + p.py * s + d[1] * along;
    pos[2] = p.z + p.pz * s + d[2] * along + 0.05f * (2.0f * game_rand_u() - 1.0f);
    if (s < 0) {
        for (i = 0; i < 3; i++) d[i] = -d[i];
    }
    yaw = 0.05f * (2.0f * game_rand_u() - 1.0f) - sim_atan2f(d[2], d[0]);
    if (track_height(pos[0], pos[2], pos[1] + 8.0f, &y, n)) pos[1] = y;
    memcpy(g_worker.pos, pos, sizeof(pos));
    memset(g_worker.rot, 0, sizeof(g_worker.rot));
    g_worker.rot[0] = sim_cosf(yaw);
    g_worker.rot[2] = -sim_sinf(yaw);
    g_worker.rot[4] = 1.0f;
    g_worker.rot[6] = sim_sinf(yaw);
    g_worker.rot[8] = sim_cosf(yaw);
}

/* At 53 bits, as the game's world pass runs them (spec_multicorps 23): the pit workers. Evaluated so on the PC
   (simeval.h, PORT_AI_FLOAT_EVAL), until simeval_end.h; the rest of this file as the game's frame, at Direct3D's 24
   bits (in float). */
#include "simeval.h"
/* Once a second of the state 4: with d the lane's direction at the car's point, another car of the lane that would
   reach the car's place along d in 0 to 5.5 s keeps the worker holding (2 -> 1); none, he waves (1 -> 2). */
static void worker_second(void) {
    float d[3], my, len;
    int i, n = ai_count(), coming = 0, wp;
    TrackPoint p, q;
    if (g_worker.side < 0 || g_worker.state == 0) return;
    wp = aid_line_nearest(g_pos, g_worker.hint);
    g_worker.hint = wp;
    if (wp < 0 || !track_line(wp, &p) || p.next < 0 || !track_line(p.next, &q)) return;
    d[0] = q.x - p.x;
    d[1] = q.y - p.y;
    d[2] = q.z - p.z;
    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len > 0) {
        for (i = 0; i < 3; i++) d[i] /= len;
    }
    my = g_pos[0] * d[0] + g_pos[1] * d[1] + g_pos[2] * d[2];
    for (i = 0; i < n; i++) {
        float pos[3], rot[9], vel[3], v;
        if (!ai_in_lane(i) || !ai_rival(i, pos, rot, vel)) continue;
        v = vel[0] * d[0] + vel[1] * d[1] + vel[2] * d[2];
        if (v != 0) {
            float t = (my - (pos[0] * d[0] + pos[1] * d[1] + pos[2] * d[2])) / v;
            if (t > 0 && t < 5.5f) coming = 1;
        }
    }
    if (!coming && g_worker.state == 1) {
        g_worker.state = 2;
        g_worker.clock = 0;
    } else if (coming && g_worker.state == 2) {
        g_worker.state = 1;
        g_worker.clock = 0;
    }
}

/* The car's frame for the crew: its turn and its point R (the AIW point of the car). */
static void car_ref_frame(float f[12]) {
    float q[2];
    int k;
    phys_aiw_q(spin_front_z(0), q);
    memcpy(f, g_rot, 9 * sizeof(float));
    for (k = 0; k < 3; k++) f[9 + k] = g_pos[k] + q[0] * g_rot[k] + q[1] * g_rot[6 + k];
}

/* The lane's test at the end of the pit object's step, whoever drives the car (spec_stands 14.1, 14.7): a pit object
   marked in the lane whose vehicle's waypoint (the game's search from the waypoint kept, at the car's place, the 40 Hz
   object's position) is not a point of the lane (wp_branchID 1) looks again without a starting point; still not one,
   the lane is left as at its exit line but without its true exit's part: the stop's state 0 whatever it was (the crew
   hidden), the mark cleared, the exit's red light judged, the lane worker hidden. A car put in its garage (after the
   AI's stop, or placed again) is in the state 4 marked in the lane: where the garage's nearest waypoint is not a lane
   point, its crew goes at the next whole second; where it is one, the crew stays. */
static void pit_lane_test(void) {
    float x[3], d[3];
    TrackPoint p;
    int wp, k;
    if (!g_pit_mark) return;
    player_place(x);
    for (k = 0; k < 3; k++) d[k] = x[k] - g_pit_wp_at[k];
    if (g_pit_wp < 0 || d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 0.0625f) {
        g_pit_wp = aid_line_nearest(x, g_pit_wp);
        memcpy(g_pit_wp_at, x, sizeof(x));
    }
    if (g_pit_wp >= 0 && track_line(g_pit_wp, &p) && p.branch == 1) return;
    g_pit_wp = aid_line_nearest(x, -1);
    memcpy(g_pit_wp_at, x, sizeof(x));
    wp = g_pit_wp;
    if (wp >= 0 && track_line(wp, &p) && p.branch == 1) return;
    {
        char line[160];
        snprintf(line, sizeof(line), "pitobj: t=%.2f the car's waypoint %d (branch %d) is not a lane point: the lane left (stop %d -> 0)",
                 g_clock, wp, wp >= 0 && track_line(wp, &p) ? p.branch : -1, stop_state());
        ai_note(line);
    }
    g_pit_state = PIT_NONE;
    g_pit_ai_stop = 0;
    g_pit_arrived = 0;
    exit_under_red();
    pit_object_out();
}

/* Each step, whoever drives the car (the pit object's step runs for every car): the lane's test (every step in the
   states 1 to 3, at each whole second in the states 0 and 4: the step returns at once otherwise); the crew by the
   stop's state; the worker's clock in the state 2, the test at each whole second of the state 4 (the step counter
   modulo 360 of the game's 1/360 s steps). A journal line at each change of the stop's state, the crew or the
   worker. */
void crew_step(float dt) {
    int st, was_shown = g_crew.shown, was_served = g_crew.served, was_state;
    static int worker_was, journal_state;
    was_state = journal_state;
    st = stop_state();
    if ((st >= 1 && st <= 3) || floorf(g_clock) != floorf(g_clock - dt)) pit_lane_test();
    st = stop_state();
    /* Only the game's change of the state moves the crew: to 1 or 2 shown on the stall, to 0 hidden; the placements'
       direct writes leave it (crew_placed). */
    if (st != g_crew.state) {
        if (st == 1 || st == 2) {
            crew_show();
        } else if (st == 0) {
            g_crew.shown = 0;
            g_crew.served = 0;
            if (g_crew.called) g_crew.ended = CREW_ENDED_HIDDEN;
            g_crew.called = 0;
        }
    }
    if (g_pit_state == PIT_SERVICE && g_pit_t0 != g_crew.t0) {
        g_crew.t0 = g_pit_t0;
        car_ref_frame(g_crew.car);
        g_crew.served = 1;
    }
    if (g_crew.shown && !g_crew.served && st == 2 && g_crew.t_app < 0) {
        /* the car comes in its lane: the animated crew's lollipop man waves it in from 30 m (crew.h CrewView.app) */
        float spos[3], syaw;
        if (track_pit(stall_pit(), spos, &syaw)) {
            SlotOffset o;
            slot_offset(spos, syaw, &o);
            if (o.dist3 < 30.0f) g_crew.t_app = g_clock;
        }
    }
    g_crew.state = st;
    if (g_worker.state == 2) g_worker.clock += dt;
    else g_worker.clock = 0;
    if (st == 4 && floorf(g_clock) != floorf(g_clock - dt)) worker_second();
    if (st != was_state || g_crew.shown != was_shown || g_crew.served != was_served || g_worker.state != worker_was) {
        char line[440];
        snprintf(line, sizeof(line), "pitobj: t=%.2f stop=%d crew=%d on_car=%d worker=%d/%d ai=%d in_pits=%d fuel=%.2f info=\"%s\"",
                 g_clock, st, g_crew.shown, g_crew.served, g_worker.side, g_worker.state, pl_ai(), g_in_pits, phys_fuel(),
                 st == 3 || was_state == 3 ? g_pit_timer_text : "");
        ai_note(line);
        worker_was = g_worker.state;
    }
    journal_state = st;
}
#include "simeval_end.h"
/* Wheels each tyre line changes: bit i is wheel i (LF RF LR RR), as phys_new_tyres takes them. */
const int k_pl_wheels[PL_COUNT] = {0, 0, 15, 3, 12, 5, 10, 1, 2, 4, 8};
static const char *const k_corner_names[4] = {"FRONTLEFT", "FRONTRIGHT", "REARLEFT", "REARRIGHT"};
PitLine g_pl[PL_COUNT];
/* The compound each wheel is held to (spec_stands 8.9, the vehicle's +15796..+15808): the setup's dry compound at the
   first menu of a qualifying, warm-up or race of the weekend; -1 none. */
int g_cmp_hold[4] = {-1, -1, -1, -1};
/* The tyre lines the last service applied (bit l for line l): the jacks' calendar; the jacks' end. */
static int g_pit_jack_lines;
static float g_pit_jacks_end;
/* The drivers of the player's car (the vehicle's four names, spec_stands 8.11): the player's name first, then the VEH's
   Driver2 to Driver4 (port's reading for the player's car: no installed VEH has a Driver2); the one at the wheel; the
   changes made in the session (<NumDriverChanges>). */
char g_driver_name[4][64], g_driver_veh[64]; /* g_driver_veh: the VEH's Description (the stream's Vehicle=) */
int g_driver_n = 1, g_driver_cur, g_driver_changes;

/* The current driver of the player's car (the chat's colour). */
const char *player_driver_now(void) {
    return g_driver_cur >= 0 && g_driver_cur < g_driver_n ? g_driver_name[g_driver_cur] : g_driver_name[0];
}
static int g_driver_switch; /* the new driver's bit asks the other side to drive (after the change) */
/* On the network the car's drivers are the records' (race_net_drivers): the DRIVER line's choice of one of them at a stop
   is a swap (g_net_pit_driver, then at the stop's end g_net_pit_swap and its time). */
int g_net_drivers, g_net_pit_driver = -1, g_net_pit_swap = -1;
double g_net_pit_at;

/* The VEH's Driver2..Driver4 (the game reads Driver, then Driver1 to Driver4 into the four names, line by line). */
void drivers_read(const char *veh_path) {
    uint8_t *text = 0;
    size_t size = 0;
    char team[8], cls[8];
    int k;
    memset(g_driver_name, 0, sizeof(g_driver_name));
    g_driver_veh[0] = 0;
    apps_driver(g_driver_name[0], sizeof(g_driver_name[0]), team, sizeof(team), cls, sizeof(cls));
    if (veh_path && veh_path[0] && read_file(veh_path, &text, &size) && text) {
        const char *p = (const char *)text, *end = p + size;
        while (p < end) {
            char line[256], *eq, *v;
            size_t n = 0;
            while (p < end && *p != '\n' && *p != '\r') {
                if (n + 1 < sizeof(line)) line[n++] = *p;
                p++;
            }
            while (p < end && (*p == '\n' || *p == '\r')) p++;
            line[n] = 0;
            if ((eq = strstr(line, "//")) != 0) *eq = 0;
            eq = strchr(line, '=');
            if (!eq) continue;
            *eq = 0;
            v = str_trim(eq + 1);
            if (*v == '"') {
                char *q = strchr(++v, '"');
                if (q) *q = 0;
            }
            for (k = 2; k <= 4; k++) {
                char key[16];
                snprintf(key, sizeof(key), "Driver%d", k);
                if (strcasecmp(str_trim(line), key) == 0) str_copy(g_driver_name[k - 1], sizeof(g_driver_name[0]), v);
            }
            if (strcasecmp(str_trim(line), "Description") == 0) str_copy(g_driver_veh, sizeof(g_driver_veh), v);
        }
        free(text);
    }
    /* The drivers are the names in front without a gap (the game counts up to the first empty one). */
    for (g_driver_n = 1; g_driver_n < 4 && g_driver_name[g_driver_n][0]; g_driver_n++) {
    }
    {
        /* The test word "telem" names its rows like the game's recorder: the VEH's Description, the GDB's TrackName. */
        char tn[96] = "";
        track_gdb_text("TrackName", tn, sizeof(tn));
        ai_telem_names(g_driver_veh, tn);
    }
    g_driver_cur = 0;
    g_driver_changes = 0;
    settings_driver_labels((const char (*)[64])g_driver_name, g_driver_n);
}

/* Another driver at the wheel; a name that changes during the session is a DriverChange of the results' stream
   ("Slot=%d Vehicle="%s" Old="%s" New="%s""), counted. */
static void driver_change(int n) {
    if (n < 0 || n >= g_driver_n) return;
    if (strcmp(g_driver_name[g_driver_cur], g_driver_name[n]) != 0) {
        char line[200];
        snprintf(line, sizeof(line), "Slot=%d Vehicle=\"%s\" Old=\"%s\" New=\"%s\"", g_weekend.grid_slot, g_driver_veh, g_driver_name[g_driver_cur], g_driver_name[n]);
        results_stream("DriverChange", g_clock, line);
        g_driver_changes++;
        results_driver_changes(0, g_driver_changes);
    }
    g_driver_cur = n;
    results_drivers(0, (const char (*)[64])g_driver_name, g_driver_n, g_driver_cur);
}
static int g_pl_sel = PL_FUEL;
static float g_pl_key_t = -100.0f;      /* clock of the last menu key: the crew waits 3 s while the page is shown */
static float g_fuel_min, g_fuel_step;    /* the fuel line's scale: FuelRange, from 0 with Relative Fuel Strategy */
int g_stops_done;                 /* stops served this session: the next planned fuel and the PIT: line */
static char g_pit_desc[160];

void race_test_pitstop(float fuel, const float wear[4]) {
    float pos[3], yaw = 0;
    int k;
    if (!g_active || !g_driving || !track_pit(stall_pit(), pos, &yaw)) return;
    phys_set_fuel(fuel);
    /* Some body damage, for the DAMAGE line and the repair. */
    phys_test_body_damage(0.05f);
    damage_line();
    for (k = 0; k < 4; k++) phys_set_tyre_wear(k, wear[k]);
    if (g_pit_state == PIT_NONE) {
        g_pit_state = PIT_REQUESTED;
        g_pit_request = g_clock;
        crew_show();
        say(lang_tr("Pitstop Requested"));
        hud_pit_event(1);
    }
    phys_place_aiw(pos, yaw, spin_front_z(0));
    phys_halt();
    refresh_pose();
    g_eye_valid = 0;
    g_in_pits = 1;
    pit_lane_in();
    phys_set_pit_lane(1);
}

/* Test word "pitdrive" (port tool, main.c): the stop asked, the player's car put in the pit lane, back metres before its
   stall's mark along the stall's axis and side metres across (> 0 to the stall's right), standing, its heading the
   stall's; then main.c drives it in like a driver (forced inputs) and race_test_pit_probe gives what the service's start
   reads (pit_update: the car's point R against the mark, its heading, its speed, the stop's state). */
void race_test_pit_place(float back, float side) {
    float pos[3], yaw = 0, f[2], r[2];
    if (!g_active || !g_driving || !track_pit(stall_pit(), pos, &yaw)) return;
    f[0] = -sim_sinf(yaw);
    f[1] = -sim_cosf(yaw);
    r[0] = -f[1];
    r[1] = f[0];
    pos[0] += -f[0] * back + r[0] * side;
    pos[2] += -f[1] * back + r[1] * side;
    if (g_pit_state == PIT_NONE) {
        g_pit_state = PIT_REQUESTED;
        g_pit_request = g_clock;
        crew_show();
        say(lang_tr("Pitstop Requested"));
        hud_pit_event(1);
    }
    phys_place_aiw(pos, yaw, spin_front_z(0));
    phys_halt();
    refresh_pose();
    g_eye_valid = 0;
    g_in_pits = 1;
    pit_lane_in();
    phys_set_pit_lane(1);
}

void race_test_pit_driver(int n) {
    if (!g_active || n < 0 || n >= g_driver_n) return;
    g_pl[PL_DRIVER].option = n;
}

/* Test word "limitdrive" (port tool, main.c): the player's car put standing on a grid slot, in any session (a practice
   keeps its NormalPitKPH: the limiter's speed at the lane's limit, on a straight). */
void race_test_grid_put(int slot) {
    float pos[3], yaw = 0;
    if (!g_active || !g_driving || !track_grid(slot, pos, &yaw)) return;
    phys_place_aiw(pos, yaw, spin_front_z(0));
    phys_halt();
    refresh_pose();
    g_eye_valid = 0;
    phys_engine_start(1);
}

/* Test word "putwp" (main.c): the player's car put standing at pos (its point R there) with the heading yaw, the engine
   running at once. */
void race_test_put(const float pos[3], float yaw) {
    if (!g_active || !g_driving) return;
    phys_place_aiw(pos, yaw, spin_front_z(0));
    phys_halt();
    refresh_pose();
    g_eye_valid = 0;
    phys_engine_start(1);
}

int g_lf_contacts; /* "lanefollow": the player's car records with a car logged (race_test_lane_put) */

/* Test word "lanefollow" (port tool, main.c): the player's car put standing in the pits: at its garage's spot (where
   the game's pack does not see it: within sqrt 3 m of it), or at pos with the heading yaw (its point R there), on the
   lane, its stop asked as race_test_pit_place asks it. */
void race_test_lane_put(const float pos[3], float yaw, int lane) {
    float at[3], ay = 0;
    if (!g_active || !g_driving) return;
    if (lane) g_lf_contacts = 1;
    if (lane == 2) {
        /* Out of its garage onto the pit branch: no longer in the pits. */
        g_in_pits = 0;
        phys_set_pit_lane(0);
    }
    if (lane) {
        memcpy(at, pos, sizeof(at));
        ay = yaw;
        if (g_pit_state == PIT_NONE) {
            g_pit_state = PIT_REQUESTED;
            g_pit_request = g_clock;
            crew_show();
            say(lang_tr("Pitstop Requested"));
            hud_pit_event(1);
        }
    } else if (!track_garage(g_spawn_pit >= 0 ? g_spawn_pit : 0, g_spawn_pit >= 0 && g_spawn_spot >= 0 ? g_spawn_spot : 0, at, &ay)) {
        return;
    }
    phys_place_aiw(at, ay, spin_front_z(0));
    phys_halt();
    /* The engine running at once (the placement stops it until StarterTiming): the script drives off at once. */
    if (lane) phys_engine_start(1);
    refresh_pose();
    g_eye_valid = 0;
    /* Put on the lane past the XPITIN line (lane 1), the car is in the pits; on the pit branch before it (lane 2), it
       crosses the line as it drives in. */
    if (lane == 2) return;
    if (lane && !g_in_pits) {
        g_in_pits = 1;
        pit_lane_in();
    }
    g_in_pits = 1;
    phys_set_pit_lane(1);
}

int race_test_pit_probe(RacePitProbe *p) {
    float pos[3], yaw = 0, fx, fz, rx, rz, q[2], ref[2], cx, cz, cl;
    SlotOffset o;
    if (!g_active || !track_pit(stall_pit(), pos, &yaw)) return 0;
    slot_offset(pos, yaw, &o);
    fx = -sim_sinf(yaw);
    fz = -sim_cosf(yaw);
    phys_aiw_q(spin_front_z(0), q);
    ref[0] = g_pos[0] + q[0] * g_rot[0] + q[1] * g_rot[6];
    ref[1] = g_pos[2] + q[0] * g_rot[2] + q[1] * g_rot[8];
    rx = ref[0] - pos[0];
    rz = ref[1] - pos[2];
    cx = -g_rot[6];
    cz = -g_rot[8];
    cl = sqrtf(cx * cx + cz * cz);
    p->along = o.along;
    p->across = o.across;
    p->side = rx * -fz + rz * fx;
    p->dist3 = o.dist3;
    p->dot = o.dot;
    p->turn = cl > 1e-4f ? (cx * -fz + cz * fx) / cl : 0; /* the car's nose towards the stall's right (sin of the angle) */
    p->speed = phys_speed();
    p->state = g_pit_state;
    p->arrived = g_pit_arrived;
    p->in_pits = g_in_pits;
    p->front_z = spin_front_z(0);
    {
        /* the outline's length, as it is drawn (phys_body_span) */
        float len = 0, wid = 0;
        phys_body_span(&len, &wid);
        p->outline_len = len + 0.25f;
    }
    return 1;
}

/* Test word "pitcall" (with "pittest"): the stop asked before the car is put on its box, as a driver asks it a lap
   before, so that the crew has come out when the car stops; "pitstopgo": a stop/go penalty of 10 s given first (the
   menu's STOP/GO line then says Yes: the stop serves the penalty alone). */
void race_test_pit_request(int stopgo) {
    float pos[3], yaw = 0;
    if (!g_active || !g_driving || g_pit_state != PIT_NONE) return;
    if (stopgo) give_penalty("Test", PEN_STOP_GO, 10, 0);
    /* The car waits on its box out of the lane's state (the cameras that follow it show the box while the crew comes
       out); race_test_pitstop then enters the lane there. */
    if (track_pit(stall_pit(), pos, &yaw)) {
        phys_place_aiw(pos, yaw, spin_front_z(0));
        phys_halt();
        refresh_pose();
        g_eye_valid = 0;
    }
    g_pit_state = PIT_REQUESTED;
    g_pit_request = g_clock;
    say(lang_tr("Pitstop Requested"));
    hud_pit_event(1);
}

int race_test_pit_line(char *out, size_t cap) {
    float wear[4];
    static const char *const states[5] = {"none", "requested", "approach", "service", "leaving"};
    if (!g_active) return 0;
    phys_tyre_wear(wear, 0);
    snprintf(out, cap, "pittest t=%.1f state=%s fuel=%.2f to=%.2f wear=%.3f %.3f %.3f %.3f mask=%d repair=%d damaged=%d dmgline=%d timer=%.1f release=%.1f "
             "lines=%d tyres_end=%.2f jacks=%.3f %.3f %.3f %.3f desc=%s | msg=%s",
             g_clock, states[g_pit_state < 5 ? g_pit_state : 0], phys_fuel(), g_pit_fuel_to, wear[0], wear[1], wear[2], wear[3],
             g_pit_mask, g_pit_repair, phys_body_damaged(), g_pl[PL_DAMAGE].option, g_pit_state == PIT_SERVICE ? g_clock - g_pit_t0 : 0.0f,
             g_pit_state == PIT_SERVICE ? g_pit_release - g_pit_t0 : 0.0f, g_pit_tire_lines, g_pit_tire_end, g_pit_lift[0], g_pit_lift[1],
             g_pit_lift[2], g_pit_lift[3], g_pit_desc, g_message);
    return 1;
}

static int is_tyre_line(int l) {
    return l >= PL_TIRES && l <= PL_RR;
}

/* [PITMENU] key with the default the HDV comments give. */
int pitmenu(const char *key, int index, int def) {
    return (int)phys_hdv("PITMENU", key, index, (float)def);
}

int relative_fuel(void) {
    return settings_value("Relative Fuel Strategy", 0) > 0.5f;
}

static int imperial(void) {
    return settings_value("Measurement Units", 0) > 0.5f;
}

/* Litres of the setup's planned stop n (1..3): PitstopNRange read on the FuelRange scale. */
float planned_fuel(int n) {
    char key[40];
    PhysSetting *s;
    snprintf(key, sizeof(key), "GENERAL.Pitstop%d", n);
    s = phys_setting_find(key);
    return s ? phys_setting_value(s) : phys_fuel_capacity();
}

void fuel_option_from(float litres) {
    PitLine *l = &g_pl[PL_FUEL];
    int o = g_fuel_step > 0 ? (int)floorf((litres - g_fuel_min) / g_fuel_step + 0.5f) : 0;
    if (o < 0) o = 0;
    if (o > l->count - 1) o = l->count - 1;
    l->option = o;
}

float fuel_choice(void) {
    return g_fuel_min + g_fuel_step * (float)g_pl[PL_FUEL].option;
}

/* The wheel whose held compound a tyre line's options follow: R TIRES and RL TIRE the rear left, FR TIRE the front
   right, RR TIRE the rear right, the other lines the front left. */
static int line_wheel(int l) {
    return l == PL_RTIRES || l == PL_RL ? 2 : l == PL_FR ? 1 : l == PL_RR ? 3 : 0;
}

/* The restricted lists: CompoundRestrictions' bit 1, or a session whose free settings lack 0x10 (a fixed setup or a
   parc ferme holding, garage_adjust_mask). */
static int tyres_restricted(void) {
    return (pitmenu("CompoundRestrictions", 0, 0) & 1) || !(garage_adjust_mask() & 0x10);
}

/* The compound of option k of tyre line l, -1 for "No Change" (0) and beyond the list (spec_stands 8.9). Restricted:
   the TBC's compounds in order, a rain one (WetWeather=1) in the test day, the warm-up and the race or once the track
   has been wet in the session (spec_meteo 7.1), a dry one only when it is the compound the line's wheel is held to, or
   when that wheel holds none. Otherwise option k is compound k - 1, every one of them. */
int pl_compound_of(int l, int k) {
    int n = phys_compound_count(), i, hold, kind;
    if (k <= 0) return -1;
    if (!tyres_restricted()) return k - 1 < n ? k - 1 : -1;
    hold = g_cmp_hold[line_wheel(l)];
    kind = g_session_count ? session()->kind : SES_TEST;
    for (i = 0; i < n; i++) {
        int ok = phys_compound_wet(i) ? kind == SES_TEST || kind == SES_WARMUP || kind == SES_RACE || weather_track_wetted()
                                      : hold < 0 || hold == i;
        if (ok && --k == 0) return i;
    }
    return -1;
}

/* Tyre options: "No Change" then the compounds pl_compound_of lists. An option beyond a shorter list stays until a key
   moves it; it reads as "No Change". */
static void tyre_counts(void) {
    int l;
    for (l = PL_TIRES; l <= PL_RR; l++) {
        int c = 1;
        while (pl_compound_of(l, c) >= 0) c++;
        g_pl[l].count = c;
    }
}

/* Damage: N/A until the car is hurt, then the repair the damage needs, at most the HDV's Damage. */
void damage_line(void) {
    PitLine *l = &g_pl[PL_DAMAGE];
    int wing, max = pitmenu("Damage", 0, 1), need = 0;
    float susp;
    int wheels = phys_damage_state(&wing, &susp);
    if (phys_body_damaged() || wing) need = 1;
    if (susp > 0 || wheels > 0) need = 2;
    if (need > max) need = max;
    if (need <= 0) {
        l->count = 1;
        l->option = 0;
        return;
    }
    if (l->count != max + 1 || l->option < need) l->option = need;
    l->count = max + 1;
}

/* Stop/go: N/A without one to serve, Yes by default once one is owed. */
void stopgo_line(void) {
    PitLine *l = &g_pl[PL_STOPGO];
    int owed = pen_count(PEN_STOP_GO) > 0;
    if (!owed) {
        l->count = 1;
        l->option = 0;
    } else if (l->count != 2) {
        l->count = 2;
        l->option = 0;
    }
}

/* The menu as the setup fills it at the start of a session. */
void menu_reset(void) {
    static const int setup_lines[] = {PL_LFENDER, PL_RFENDER, PL_FWING, PL_RWING, PL_WEDGE, PL_RADIATOR, PL_TRACKBAR};
    static const char *const setup_keys[] = {"BODYAERO.LeftFenderFlare", "BODYAERO.RightFenderFlare", "FRONTWING.FW",
                                             "REARWING.RW", "GENERAL.Wedge", "BODYAERO.Radiator", "SUSPENSION.LeftTrackBar"};
    PhysSetting *front = phys_setting_find("GENERAL.FrontTireCompound");
    PhysSetting *rear = phys_setting_find("GENERAL.RearTireCompound");
    float fmin = phys_hdv("GENERAL", "FuelRange", 0, 1.0f), fstep = phys_hdv("GENERAL", "FuelRange", 1, 1.0f);
    int fcount = (int)phys_hdv("GENERAL", "FuelRange", 2, 100.0f), l, c;
    memset(g_pl, 0, sizeof(g_pl));
    g_pl[PL_STOPGO].visible = pitmenu("StopGo", 0, 1);
    g_pl[PL_FUEL].visible = pitmenu("Fuel", 0, 1);
    g_pl[PL_TIRES].visible = pitmenu("AllTires", 0, 0);
    g_pl[PL_FTIRES].visible = pitmenu("FrontRearTires", 0, 1);
    g_pl[PL_RTIRES].visible = pitmenu("FrontRearTires", 1, 1);
    g_pl[PL_LTIRES].visible = pitmenu("LeftRightTires", 0, 0);
    g_pl[PL_RITIRES].visible = pitmenu("LeftRightTires", 1, 0);
    for (c = 0; c < 4; c++) {
        char key[48];
        g_pl[PL_FL + c].visible = pitmenu("IndividualTires", c, 0);
        snprintf(key, sizeof(key), "%s.Pressure", k_corner_names[c]);
        g_pl[PL_PRESS + c].set = phys_setting_find(key);
        g_pl[PL_PRESS + c].visible = pitmenu("Pressure", c, 0) && g_pl[PL_PRESS + c].set;
        snprintf(key, sizeof(key), "%s.SpringRubber", k_corner_names[c]);
        g_pl[PL_RUBBER + c].set = phys_setting_find(key);
        g_pl[PL_RUBBER + c].visible = pitmenu("SpringRubber", c, 0) && g_pl[PL_RUBBER + c].set;
    }
    for (c = 0; c < (int)(sizeof(setup_lines) / sizeof(setup_lines[0])); c++) {
        static const char *const pm_keys[] = {"FenderFlare", "FenderFlare", "FrontWing", "RearWing", "Wedge", "Radiator", "TrackBar"};
        static const int pm_index[] = {0, 1, 0, 0, 0, 0, 0};
        static const int pm_def[] = {0, 0, 1, 0, 0, 0, 0};
        PitLine *p = &g_pl[setup_lines[c]];
        p->set = phys_setting_find(setup_keys[c]);
        p->visible = pitmenu(pm_keys[c], pm_index[c], pm_def[c]) && p->set;
    }
    g_pl[PL_DRIVER].visible = pitmenu("Driver", 0, 1);
    g_pl[PL_DAMAGE].visible = pitmenu("Damage", 0, 1) > 0;
    /* The car is prepared from its setup again: no value the crew set stands (spec_stands 8.10). */
    phys_pit_clear();
    for (l = 0; l < PL_COUNT; l++) {
        PitLine *p = &g_pl[l];
        p->count = 1;
        p->wrap = l == PL_STOPGO || is_tyre_line(l) || l == PL_DRIVER || l == PL_DAMAGE;
        if (p->set) {
            p->count = p->set->count > 0 ? p->set->count : 1;
            p->option = p->posed = p->set->setting;
        }
    }
    /* The drivers of the car (spec_stands 8.11): one option each, the current one chosen. */
    g_pl[PL_DRIVER].count = g_driver_n > 0 ? g_driver_n : 1;
    g_pl[PL_DRIVER].option = g_pl[PL_DRIVER].posed = g_driver_cur;
    {
        /* What the session lets the crew change (the free settings garage_adjust_mask): the fuel without its bit 8, the
           front wing without 0x40, every other setup line once the mask is not whole. */
        int mask = garage_adjust_mask();
        g_pl[PL_FUEL].locked = !(mask & 8);
        g_pl[PL_FWING].locked = !(mask & 0x40);
        if (mask != 0x7FFFFFFF) {
            for (l = PL_LFENDER; l < PL_DAMAGE; l++) {
                if (l != PL_FWING && l != PL_DRIVER) g_pl[l].locked = 1;
            }
        }
    }
    /* Fuel: the FuelRange steps, from 0 when the menu gives the litres to add. */
    g_fuel_min = relative_fuel() ? 0.0f : fmin;
    g_fuel_step = fstep > 0 ? fstep : 1.0f;
    g_pl[PL_FUEL].count = fcount + (relative_fuel() && fstep > 0 ? (int)(fmin / fstep) : 0);
    if (g_pl[PL_FUEL].count < 1) g_pl[PL_FUEL].count = 1;
    fuel_option_from(planned_fuel(1));
    if (g_session_count && (session()->kind == SES_QUALIFY || session()->kind == SES_WARMUP || session()->kind == SES_RACE)) {
        /* The compound each wheel is held to: the first menu of a qualifying, warm-up or race holds a wheel without one
           to the setup's compound when it is a dry one, the front one for the front wheels (all of them with
           CompoundRestrictions' bit 2), the rear one for the others. */
        int c;
        for (c = 0; c < 4; c++) {
            const PhysSetting *s = c < 2 || (pitmenu("CompoundRestrictions", 0, 0) & 2) ? front : rear;
            int k = s ? s->setting : 0;
            if (g_cmp_hold[c] < 0 && k >= 0 && k < phys_compound_count() && !phys_compound_wet(k)) g_cmp_hold[c] = k;
        }
    }
    /* Tyres: each line on the option of the setup's compound (the front one for F TIRES, the rear one for the others,
       as the game fills them), option 1 when its list has none; a line the HDV does not offer on "No Change". */
    tyre_counts();
    for (l = PL_TIRES; l <= PL_RR; l++) {
        PhysSetting *s = l == PL_FTIRES ? front : rear;
        int k;
        g_pl[l].option = 1;
        for (k = 1; k < g_pl[l].count; k++) {
            if (pl_compound_of(l, k) == (s ? s->setting : 0)) {
                g_pl[l].option = k;
                break;
            }
        }
        if (!g_pl[l].visible) g_pl[l].option = 0;
    }
    stopgo_line();
    damage_line();
    g_pl_sel = PL_FUEL;
    g_stops_done = 0;
}

/* Up / Down: the next selectable line, wrapping, skipping the hidden and single-option ones; FUEL if none. */
static int pl_selectable(int l) {
    return g_pl[l].visible && g_pl[l].count > 1;
}

static void pl_move(int dir) {
    int k, l = g_pl_sel;
    for (k = 0; k < 2 * PL_COUNT; k++) {
        l = (l + dir + PL_COUNT) % PL_COUNT;
        if (pl_selectable(l)) {
            g_pl_sel = l;
            return;
        }
    }
    g_pl_sel = PL_FUEL;
}

void race_pit_key(int up, int down, int inc, int dec) {
    PitLine *l;
    if (!g_active || !(up || down || inc || dec)) return;
    g_pl_key_t = g_clock;
    stopgo_line();
    damage_line();
    /* One key per frame: Up, then Down, then Inc, then Dec. */
    if (up) {
        pl_move(-1);
        return;
    }
    if (down) {
        pl_move(1);
        return;
    }
    if (!pl_selectable(g_pl_sel)) return;
    l = &g_pl[g_pl_sel];
    if (is_tyre_line(g_pl_sel)) tyre_counts();
    /* A line the session's free settings hold does not move. */
    if (l->locked) return;
    l->option += inc ? 1 : -1;
    if (l->wrap) l->option = (l->option + l->count) % l->count;
    else if (l->option < 0) l->option = 0;
    else if (l->option > l->count - 1) l->option = l->count - 1;
}

static void pl_label(int l, char *out, size_t cap) {
    static const char *const fixed[PL_COUNT] = {
        "STOP/GO:", "FUEL:", "TIRES:", "F TIRES:", "R TIRES:", "LF TIRES:", "RT TIRES:", "FL TIRE:", "FR TIRE:", "RL TIRE:",
        "RR TIRE:", 0, 0, 0, 0, "DRIVER:", "WEDGE:", 0, "TRACK BAR:", "FL PRESS:", "FR PRESS:", "RL PRESS:", "RR PRESS:",
        "FL RUBBER:", "FR RUBBER:", "RL RUBBER:", "RR RUBBER:", "DAMAGE:"};
    int flags = (int)phys_hdv("GENERAL", "GarageDisplayFlags", 0, 0);
    if (fixed[l]) {
        str_copy(out, cap, fixed[l]);
    } else if (l == PL_LFENDER || l == PL_RFENDER) {
        snprintf(out, cap, "%c %s", l == PL_LFENDER ? 'L' : 'R', (flags & 0x80) ? "FLIP UP:" : "FENDER:");
    } else if (l == PL_FWING) {
        int f = flags & 0x18;
        str_copy(out, cap, f == 8 ? "F WING:" : f == 16 ? "F SPLITTER:" : f == 24 ? "F AIR DAM:" : "FRONT DF:");
    } else if (l == PL_RWING) {
        int f = flags & 0x60;
        str_copy(out, cap, f == 0x20 ? "R WING:" : f == 0x40 ? "R SPOILER:" : "REAR DF:");
    } else {
        str_copy(out, cap, (flags & 2) ? "RADIATOR:" : "GRILLE:");
    }
    /* The label through the dictionary (translated where the menu is drawn). */
    str_copy(out, cap, lang_tr(out));
}

/* A setup line's value at option o: the range's base + step x o, in double as the game keeps its ranges. */
static double pl_val(const PitLine *p, int o) {
    return p->set ? p->set->dbase + p->set->dstep * (double)o : 0.0;
}

/* The game's rounding to an integer (to the nearest). */
static int pl_round(double v) {
    return (int)floor(v + 0.5);
}

/* The game's way of showing a value against the one on the car: v alone at the posed option, else "v (-d)" below it and
   "v (+d)" above it (by the options), d = posed - v or v - posed, in the format given; with whole numbers (round) both
   are rounded apart. */
static void pl_fmt(char *out, size_t cap, const char *fmt, int round, double v, double vp, int o, int op) {
    char a[32], d[32];
    double diff = o < op ? vp - v : v - vp;
    if (round) {
        snprintf(a, sizeof(a), fmt, pl_round(v));
        snprintf(d, sizeof(d), fmt, pl_round(diff));
    } else {
        snprintf(a, sizeof(a), fmt, v);
        snprintf(d, sizeof(d), fmt, diff);
    }
    if (o == op) snprintf(out, cap, "%s", a);
    else snprintf(out, cap, "%s (%c%s)", a, o < op ? '-' : '+', d);
}

static void pl_value(int l, char *out, size_t cap) {
    const PitLine *p = &g_pl[l];
    int flags = (int)phys_hdv("GENERAL", "GarageDisplayFlags", 0, 0), same = p->option == p->posed;
    if (l == PL_STOPGO) {
        int left = 0, k;
        for (k = 0; k < g_pen_n; k++) {
            if (g_pen[k].type == PEN_STOP_GO) {
                left = g_pen[k].laps;
                break;
            }
        }
        /* "N/A", "Yes" / "No", "Lap" / "Laps" through the dictionary. */
        if (p->count < 2) str_copy(out, cap, lang_tr("N/A"));
        else snprintf(out, cap, "%s (%d %s)", lang_tr(p->option == 0 ? "Yes" : "No"), left, lang_tr(left == 1 ? "Lap" : "Laps"));
    } else if (l == PL_FUEL) {
        float v = fuel_choice(), k = ai_player_fuel_k();
        char laps[16] = "";
        if (k > 0) snprintf(laps, sizeof(laps), "/%d", (int)(v * k));
        if (imperial()) snprintf(out, cap, "%s%4.1f%s", relative_fuel() ? "+" : "", v * 0.264172f, laps);
        else snprintf(out, cap, "%s%d%s", relative_fuel() ? "+" : "", (int)floorf(v + 0.5f), laps);
    } else if (is_tyre_line(l)) {
        int k = pl_compound_of(l, p->option);
        str_copy(out, cap, k < 0 ? lang_tr("No Change") : lang_compound(phys_compound_name(k)));
    } else if (l == PL_DRIVER) {
        /* The chosen driver's name, 11 characters at most ("%.11s"). */
        snprintf(out, cap, "%.11s", g_driver_name[p->option >= 0 && p->option < 4 ? p->option : 0]);
    } else if (l == PL_DAMAGE) {
        static const char *const repair[3] = {"Do Not Repair", "Repair Body", "Repair All"};
        str_copy(out, cap, lang_tr(p->count < 2 ? "N/A" : repair[p->option < 0 ? 0 : p->option > 2 ? 2 : p->option]));
    } else if (!p->set) {
        out[0] = 0;
    } else if (l == PL_LFENDER || l == PL_RFENDER || l == PL_TRACKBAR) {
        /* Fender flares (the step + 1 with GarageDisplayFlags' bit 0x80) and the track bar: the value in cm, or inches. */
        if (l != PL_TRACKBAR && (flags & 0x80)) pl_fmt(out, cap, "%d", 1, p->option + 1, p->posed + 1, p->option, p->posed);
        else if (imperial()) pl_fmt(out, cap, "%.2f", 0, pl_val(p, p->option) * 100.0 * 0.3937007874015748, pl_val(p, p->posed) * 100.0 * 0.3937007874015748, p->option, p->posed);
        else pl_fmt(out, cap, "%.1f", 0, pl_val(p, p->option) * 100.0, pl_val(p, p->posed) * 100.0, p->option, p->posed);
    } else if (l == PL_FWING) {
        pl_fmt(out, cap, "%d", 1, p->option + 1, p->posed + 1, p->option, p->posed);
    } else if (l == PL_RWING) {
        /* The step + 1 with GarageDisplayFlags' bit 1, else the value rounded; the difference "(%d)" below, "(+%d)" above. */
        int v = (flags & 1) ? p->option + 1 : pl_round(pl_val(p, p->option));
        int d = (flags & 1) ? p->option - p->posed : pl_round(pl_val(p, p->option) - pl_val(p, p->posed));
        if (same) snprintf(out, cap, "%d", v);
        else if (p->option < p->posed) snprintf(out, cap, "%d (%d)", v, d);
        else snprintf(out, cap, "%d (+%d)", v, d);
    } else if (l == PL_WEDGE) {
        snprintf(out, cap, "%.2f %s", pl_val(p, p->option), lang_tr("turns"));
    } else if (l == PL_RADIATOR) {
        /* N/A with one option, the step + 1 with GarageDisplayFlags' bit 2, else 100 - the value, in %. */
        if (p->count == 1) {
            str_copy(out, cap, lang_tr("N/A"));
        } else if (flags & 2) {
            pl_fmt(out, cap, "%d", 1, p->option + 1, p->posed + 1, p->option, p->posed);
        } else {
            double v = 100.0 - pl_val(p, p->option), vp = 100.0 - pl_val(p, p->posed);
            if (same) snprintf(out, cap, "%d%%", pl_round(v));
            else if (p->option < p->posed) snprintf(out, cap, "%d%% (-%d%%)", pl_round(v), pl_round(vp - v));
            else snprintf(out, cap, "%d%% (+%d%%)", pl_round(v), pl_round(v - vp));
        }
    } else if (l >= PL_PRESS && l < PL_PRESS + 4) {
        if (imperial()) pl_fmt(out, cap, "%.1f", 0, pl_val(p, p->option) * 0.1450377377387031, pl_val(p, p->posed) * 0.1450377377387031, p->option, p->posed);
        else pl_fmt(out, cap, "%d", 1, pl_val(p, p->option), pl_val(p, p->posed), p->option, p->posed);
    } else if (l >= PL_RUBBER && l < PL_RUBBER + 4) {
        /* 0 at the first step (detached), else the value x 0.001, x 5.710147 more in imperial units; rounded. */
        double m = imperial() ? 5.710147155067049 : 1.0;
        double v = p->option ? pl_val(p, p->option) * 0.001 * m : 0.0, vp = p->posed ? pl_val(p, p->posed) * 0.001 * m : 0.0;
        pl_fmt(out, cap, "%d", 1, v, vp, p->option, p->posed);
    } else {
        out[0] = 0;
    }
}

/* Test word "tyrelist" (port tool): the pit menu's tyre options of the player's car (the all-tyres line), "No Change"
   and each compound it lists now, as the menu writes them. */
int race_test_pit_tyres(char *out, size_t cap) {
    PitLine *p = &g_pl[PL_TIRES];
    int keep = p->option, o;
    size_t at = 0;
    out[0] = 0;
    if (!g_active) return 0;
    tyre_counts();
    for (o = 0; o < p->count && at < cap; o++) {
        char txt[64];
        p->option = o;
        pl_value(PL_TIRES, txt, sizeof(txt));
        at += (size_t)snprintf(out + at, cap - at, "%s%d %s", o ? ", " : "", o, txt);
    }
    p->option = keep;
    return 1;
}

int race_pit_lines(RacePitLine *out, int cap, int *selected) {
    int l, n = 0;
    if (selected) *selected = -1;
    if (!g_active || !out) return 0;
    stopgo_line();
    damage_line();
    /* A selected line that lost its options gives the selection to the previous selectable one. */
    if (!pl_selectable(g_pl_sel)) pl_move(-1);
    for (l = 0; l < PL_COUNT && n < cap; l++) {
        if (!g_pl[l].visible) continue;
        pl_label(l, out[n].label, sizeof(out[n].label));
        pl_value(l, out[n].value, sizeof(out[n].value));
        out[n].selectable = pl_selectable(l);
        if (l == g_pl_sel && selected) *selected = n;
        n++;
    }
    return n;
}

/* The planned stops of the setup's strategy for the PIT: line (spec_hud 7.3): each stint is the laps its fuel lasts
   less Race Stint Offset. */
int next_pit_lap(void) {
    PhysSetting *ns = phys_setting_find("GENERAL.NumPitstops");
    PhysSetting *fs = phys_setting_find("GENERAL.Fuel");
    int n = ns ? (int)phys_setting_value(ns) : 0, i, lap;
    float k = ai_player_fuel_k(), off = settings_value("Race Stint Offset", 0);
    if (n <= 0 || g_stops_done >= n) return 0;
    if (!(k > 0)) return 1024 * (g_stops_done + 1);
    lap = (int)((fs ? phys_setting_value(fs) : phys_fuel()) * k) - (int)off;
    for (i = 1; i <= g_stops_done; i++) lap += (int)(planned_fuel(i) * k) - (int)off;
    return lap;
}

/* The service's sum and description (for every car; shown for the player's car whoever drives it): an item of time t
   with its concurrent share c adds (1 - c) t to the sequential part, named in the description when it is 1 s or more,
   and is the concurrent part's candidate c t. */
typedef struct PitSum {
    float seq, conc, conc_t;
    const char *conc_label;
} PitSum;

static void pit_item(PitSum *s, const char *label, float t, float c) {
    char part[96];
    s->seq += t * (1.0f - c);
    if (t * (1.0f - c) >= 1.0f) {
        snprintf(part, sizeof(part), "%s%s %.0f %s", g_pit_desc[0] ? ", " : "", lang_tr(label), t * (1.0f - c), lang_tr("sec"));
        strncat(g_pit_desc, part, sizeof(g_pit_desc) - strlen(g_pit_desc) - 1);
    }
    if (t * c > s->conc) {
        s->conc = t * c;
        s->conc_t = t;
        s->conc_label = label;
    }
}

/* At 53 bits, as the game's world pass runs them (spec_multicorps 23): the pit object's service. Evaluated so on the PC
   (simeval.h, PORT_AI_FLOAT_EVAL), until simeval_end.h; the rest of this file as the game's frame, at Direct3D's 24
   bits (in float). */
#include "simeval.h"
/* The tyres' item: its concurrent candidate is 1 s + its share of B_p. */
static void pit_tyre_item(PitSum *s, float bp, float share) {
    pit_item(s, "TIRES:", bp, share);
    if (1.0f + share * bp > s->conc) {
        s->conc = 1.0f + share * bp;
        s->conc_t = bp;
        s->conc_label = "TIRES:";
    }
}

/* The longest concurrent job closes the description when it is not named in it yet. */
static void pit_desc_close(const PitSum *s) {
    char part[96];
    if (s->conc_t > 0 && s->conc_label && s->conc_label[0] && !strstr(g_pit_desc, lang_tr(s->conc_label))) {
        /* The labels and "sec" through the dictionary. */
        snprintf(part, sizeof(part), "%s%s %.0f %s", g_pit_desc[0] ? ", " : "", lang_tr(s->conc_label), s->conc_t, lang_tr("sec"));
        strncat(g_pit_desc, part, sizeof(g_pit_desc) - strlen(g_pit_desc) - 1);
    }
}

/* The setup lines whose option is not the car's: the value set on the car, the line's option posed; each a
   concurrent job of its time (the fender flares FenderFlareTime, the wings FrontWingTime and RearWingTime, the
   wedge, the radiator, the track bar). */
static void setup_line_jobs(PitSum *sum) {
    int i;
    static const struct {
        int line;
        const char *key;
        float def;
    } jobs[] = {{PL_LFENDER, "FenderFlareTime", 3.5f}, {PL_RFENDER, "FenderFlareTime", 3.5f}, {PL_FWING, "FrontWingTime", 8.0f},
                {PL_RWING, "RearWingTime", 8.0f},       {PL_WEDGE, "WedgeTime", 3.5f},         {PL_RADIATOR, "RadiatorTime", 5.0f},
                {PL_TRACKBAR, "TrackBarTime", 3.5f}};
    char label[24];
    int changed = g_pit_mask != 0;
    for (i = 0; i < (int)(sizeof(jobs) / sizeof(jobs[0])); i++) {
        PitLine *p = &g_pl[jobs[i].line];
        if (!p->set || p->option == p->posed) continue;
        pl_label(jobs[i].line, label, sizeof(label));
        pit_item(sum, label, phys_hdv("PITMENU", jobs[i].key, 0, jobs[i].def), 1.0f);
        p->posed = p->option;
        phys_pit_value(p->set, p->option);
        changed = 1;
    }
    /* Pressures alone with PressureOnTheFly (kind 1), the spring rubbers (kind 5). */
    for (i = 0; i < 4; i++) {
        PitLine *p = &g_pl[PL_PRESS + i];
        if (!pitmenu("PressureOnTheFly", 0, 0) || !p->set || p->option == p->posed) continue;
        p->posed = p->option;
        phys_pit_value(p->set, p->option);
        pl_label(PL_PRESS + i, label, sizeof(label));
        pit_item(sum, label, phys_hdv("PITMENU", "PressureTime", 0, 2.5f), 1.0f);
        changed = 1;
    }
    for (i = 0; i < 4; i++) {
        PitLine *p = &g_pl[PL_RUBBER + i];
        if (!p->set || p->option == p->posed) continue;
        p->posed = p->option;
        phys_pit_value(p->set, p->option);
        pl_label(PL_RUBBER + i, label, sizeof(label));
        pit_item(sum, label, phys_hdv("PITMENU", "SpringRubberTime", 0, 3.0f), 1.0f);
        changed = 1;
    }
    if (changed) {
        /* The car with the crew's values (the garage's setup is left as it is), then the new tyres. */
        phys_pit_apply();
        if (g_pit_mask) phys_new_tyres(g_pit_mask);
    }
}

/* Pit stop duration from the HDV's crew times: sequential parts add up, concurrent parts overlap; the description lists
   them for "Pitstop Description". */
static float service_time(int stopgo_only) {
    float t, prep;
    PitSum sum = {0, 0, 0, ""};
    int i, n = 0, l, mask = 0;
    g_pit_desc[0] = 0;
#define PIT_ITEM(label, time, share) pit_item(&sum, (label), (time), (share))
    /* Preparation: late crews add (request + Preparation[1] - now) x Preparation[2], at most Preparation[3], among
       the concurrent jobs. */
    prep = sim_fmaxf(0.0f, sim_fminf((g_pit_request + phys_hdv("PITMENU", "Preparation", 1, 25.0f) - g_clock) *
                                 phys_hdv("PITMENU", "Preparation", 2, 0.5f),
                             phys_hdv("PITMENU", "Preparation", 3, 4.5f)));
    g_pit_fuel_from = phys_fuel();
    g_pit_fuel_to = relative_fuel() ? sim_fminf(phys_fuel_capacity(), sim_fmaxf(1.0f, g_pit_fuel_from + fuel_choice())) : fuel_choice();
    g_pit_mask = 0;
    g_pit_repair = 0;
    g_pit_repair_t = g_pit_repair_susp = 0;
    g_pit_repaired = 0;
    if (stopgo_only) return 0;
    if (g_pit_fuel_to < g_pit_fuel_from) {
        /* A target below the tank: nothing taken out in a qualifying or a race (the message), elsewhere the tank set to
           it at once, without time. A target above it flows in, in every session (below). */
        if (race_session_is_race() || session()->kind == SES_QUALIFY) {
            if (g_pit_fuel_to < g_pit_fuel_from - 0.05f) say(lang_tr("Fuel cannot be removed during qualifying or race"));
            g_pit_fuel_to = g_pit_fuel_from;
        } else {
            phys_set_fuel(g_pit_fuel_to);
            g_pit_fuel_from = g_pit_fuel_to;
        }
    }
    g_pit_fuel_rate = phys_hdv("PITMENU", "FuelTime", 0, 12.0f);
    if (g_pit_fuel_rate <= 0) g_pit_fuel_rate = 12.0f;
    g_pit_fuel_t0 = g_clock + prep + phys_hdv("PITMENU", "FuelTime", 2, 1.0f) + phys_hdv("PITMENU", "FuelTime", 1, 2.0f) * frand();
    if (fabsf(g_pit_fuel_to - g_pit_fuel_from) > 0.05f) {
        t = fabsf(g_pit_fuel_to - g_pit_fuel_from) / g_pit_fuel_rate + phys_hdv("PITMENU", "FuelTime", 2, 1.0f) +
            phys_hdv("PITMENU", "FuelTime", 3, 0.5f) + phys_hdv("PITMENU", "FuelTime", 1, 2.0f) * frand();
        PIT_ITEM("FUEL:", t, phys_hdv("PITMENU", "FuelTime", 4, 1.0f));
    }
    if (settings_value("Smart Pitcrew", 1) > 0.5f) {
        /* Smart Pitcrew: a damaged tyre no line changes puts the most precise offered line over its wheel, when on "No
           Change", on the option of the compound the wheel runs on: the menu itself changes. */
        static const int best[4][4] = {{PL_FL, PL_FTIRES, PL_LTIRES, PL_TIRES},
                                       {PL_FR, PL_FTIRES, PL_RITIRES, PL_TIRES},
                                       {PL_RL, PL_RTIRES, PL_LTIRES, PL_TIRES},
                                       {PL_RR, PL_RTIRES, PL_RITIRES, PL_TIRES}};
        for (i = 0; i < 4; i++) {
            int w = 0, k, line = -1;
            for (l = PL_TIRES; l <= PL_RR; l++) {
                if (g_pl[l].option != 0 && (k_pl_wheels[l] >> i) & 1) w = 1;
            }
            if (w || !phys_tyre_damaged(i)) continue;
            for (k = 0; k < 4 && line < 0; k++) {
                if (g_pl[best[i][k]].visible) line = best[i][k];
            }
            if (line < 0 || g_pl[line].option != 0) continue;
            for (k = 1; k < g_pl[line].count; k++) {
                if (pl_compound_of(line, k) == phys_wheel_compound(i)) {
                    g_pl[line].option = k;
                    break;
                }
            }
        }
    }
    /* Tyres: the wheels of every line on a compound (the times count them even where DamagedTiresOnly leaves a tyre
       on): the longest of their draws plus TireTime[0] for two wheels at most, else TireTime[1]; its concurrent part
       comes 1 s later. */
    for (l = PL_TIRES; l <= PL_RR; l++) {
        if (g_pl[l].option != 0) mask |= k_pl_wheels[l];
    }
    for (i = 0; i < 4; i++) n += (mask >> i) & 1;
    {
        float extra = 0, bp = 0;
        for (i = 0; i < 4; i++) {
            if ((mask >> i) & 1) {
                float k = sim_asinf(2.0f * frand() - 1.0f) / 3.14159265f + 0.5f;
                extra = sim_fmaxf(extra, phys_hdv("PITMENU", "TireTime", 2, 2.0f) * k * k * k * k);
            }
        }
        if (n) {
            float share = phys_hdv("PITMENU", "TireTime", 3, 1.0f);
            bp = extra + phys_hdv("PITMENU", "TireTime", n <= 2 ? 0 : 1, 5.5f);
            /* Sequential (1 - share) B_p; concurrent 1 + share B_p (+ the preparation, below). */
            pit_tyre_item(&sum, bp, share);
        }
        /* The jacks: from the service's start to the tyres' end, the preparation included (+0x2204). */
        g_pit_jacks_end = g_clock + bp + prep;
        g_pit_tire_end = bp + prep;
    }
    /* Each line's compound on its wheels, a new tyre at the pressure of the wheel's PRESS line; with DamagedTiresOnly
       only on a damaged tyre. The line's jacks are called. */
    g_pit_mask = 0;
    g_pit_jack_lines = 0;
    g_pit_tire_lines = 0;
    for (l = PL_TIRES; l <= PL_RR; l++) {
        int cmp = pl_compound_of(l, g_pl[l].option), w;
        if (cmp < 0) continue;
        g_pit_jack_lines |= 1 << l;
        g_pit_tire_lines = g_pit_jack_lines >> PL_TIRES;
        for (w = 0; w < 4; w++) {
            if (!((k_pl_wheels[l] >> w) & 1)) continue;
            if (pitmenu("DamagedTiresOnly", 0, 0) && !phys_tyre_damaged(w)) continue;
            g_pit_mask |= 1 << w;
            phys_pit_tyre(w, cmp);
            if (g_pl[PL_PRESS + w].set) phys_pit_value(g_pl[PL_PRESS + w].set, g_pl[PL_PRESS + w].option);
        }
    }
    setup_line_jobs(&sum);
    if (g_pl[PL_DRIVER].option != g_pl[PL_DRIVER].posed) {
        /* The driver: DriverTime[0] + a draw x DriverTime[1] + x DriverTime[2] (x the game's measure of the body's
           points, kept in [0, 1]: 0 here, spec_stands 8.13), concurrent DriverTime[3]; then the change and the switch
           between the player and the AI by the new driver's bit of AI Controls Driver. On the network a driver of the
           car riding it (the game's test) takes it at the stop's end instead: no change here (spec_multijoueur 6.2); on
           a client, and on a player's server once its host's car has riders (step 5's rest: the game's host is a node
           as the others). */
        int bits = (int)settings_value("AI Controls Driver", 2.0f), bit;
        t = phys_hdv("PITMENU", "DriverTime", 0, 11.0f) + frand() * phys_hdv("PITMENU", "DriverTime", 1, 1.5f);
        PIT_ITEM("DRIVER:", t, phys_hdv("PITMENU", "DriverTime", 3, 1.0f));
        g_pl[PL_DRIVER].posed = g_pl[PL_DRIVER].option;
        if (g_net_mode && g_net_drivers && g_pl[PL_DRIVER].option > 0 && g_pl[PL_DRIVER].option < g_driver_n) {
            g_net_pit_driver = g_pl[PL_DRIVER].option;
        } else {
            driver_change(g_pl[PL_DRIVER].option);
            bit = (bits >> g_driver_cur) & 1;
            if (bit != pl_ai()) g_driver_switch = 1;
        }
    }
    {
        int wing;
        float susp;
        PitLine *p = &g_pl[PL_DAMAGE];
        phys_damage_state(&wing, &susp);
        if (p->visible && p->count > 1 && p->option > 0) {
            t = phys_hdv("PITMENU", "DamageTime", 0, 8.5f);
            if (wing) t = sim_fmaxf(t, sim_fmaxf(phys_hdv("PITMENU", "FrontWingTime", 1, 8.0f), phys_hdv("PITMENU", "RearWingTime", 1, 33.0f)));
            if (p->option == 2) t = sim_fmaxf(t, phys_hdv("PITMENU", "DamageTime", 2, 90.0f) * susp);
            t += phys_hdv("PITMENU", "DamageTime", 1, 1.0f) * frand();
            PIT_ITEM("DAMAGE:", t, phys_hdv("PITMENU", "DamageTime", 3, 1.0f));
            g_pit_repair = p->option;
            g_pit_repair_t = t;
            g_pit_repair_susp = p->option == 2 ? susp : 0.0f;
        }
    }
#undef PIT_ITEM
    /* The preparation runs alongside the concurrent jobs; the longest of them closes the description. */
    sum.conc += prep;
    pit_desc_close(&sum);
    return sum.seq + sum.conc;
}

/* The description of the AI's service of the player's car (the game's service for a car of the AI's type: no
   preparation), from the AI's times of its fuel, tyres and repair. */
void pit_desc_ai(const AiPlayerStop *s) {
    PitSum sum = {0, 0, 0, ""};
    g_pit_desc[0] = 0;
    if (s->be > 0) pit_item(&sum, "FUEL:", s->be, s->fuel_conc);
    if (s->bp > 0) pit_tyre_item(&sum, s->bp, s->tire_conc);
    if (s->bd > 0) pit_item(&sum, "DAMAGE:", s->bd, s->dmg_conc);
    pit_desc_close(&sum);
}

/* The jacks' lifts at a time of the service (spec_ia_suspension 6, spec_stands 8.8): with T its start, A = TireTime[0],
   B = TireTime[1], each lift from 0 to 0.096 m in 0.6 s: the front pair (TIRES or F TIRES applied) from T + 0.2, down
   at T + A; the rear pair (TIRES or R TIRES) from T + B + 1 - A, down at T + B; the left side (LF TIRES, FL or RL TIRE)
   from T + B + 0.6 - A, down at T + B; the right side (RT TIRES, FR or RR TIRE) from T + 0.6, down at T + A; nothing
   once the jacks' time is over. Points 0-3: front left, front right, rear left, rear right. */
static void pit_jacks_law(float t, float lift[4]) {
    float a = phys_hdv("PITMENU", "TireTime", 0, 5.5f), b = phys_hdv("PITMENU", "TireTime", 1, 5.5f), h = 0.096f;
    int f = g_pit_jack_lines;
#define JACK_RAMP(from, to) (t < (to) ? h * sim_fminf(1.0f, sim_fmaxf(0.0f, (t - (from)) / 0.6f)) : 0.0f)
    lift[0] = lift[1] = lift[2] = lift[3] = 0;
    if (g_pit_t0 + t >= g_pit_jacks_end) return;
    if (f & ((1 << PL_TIRES) | (1 << PL_FTIRES))) lift[0] = lift[1] = JACK_RAMP(0.2f, a);
    if (f & ((1 << PL_TIRES) | (1 << PL_RTIRES))) lift[2] = lift[3] = JACK_RAMP(b + 1.0f - a, b);
    if (f & ((1 << PL_LTIRES) | (1 << PL_FL) | (1 << PL_RL))) lift[0] = lift[2] = JACK_RAMP(b + 0.6f - a, b);
    if (f & ((1 << PL_RITIRES) | (1 << PL_FR) | (1 << PL_RR))) lift[1] = lift[3] = JACK_RAMP(0.6f, a);
#undef JACK_RAMP
}

/* ~Pit Crew Sets The Minimum Stop (port.h, crew_min_stop): each wheel's jacks held up until its crew's man is done (0:
   the law's), the law's own drop then and whether the law lifts it (only such a wheel is held up); the law's start
   delayed by g_pit_jack_delay (a crew set's TyresAfterFuel: the car lifted once the fuel is in; 0 otherwise); an
   air-jack crew's whole car lifted as one (g_pit_one_lift: ai.h jacks_one_lift). */
float g_pit_hold[4], g_pit_down0[4];
int g_pit_one_lift;
static int g_pit_lifted[4];
static float g_pit_jack_delay;

static void pit_jacks(float t, float lift[4]) {
    int w;
    pit_jacks_law(t - g_pit_jack_delay, lift);
    for (w = 0; w < 4; w++) {
        if (g_pit_hold[w] > 0 && g_pit_lifted[w] && g_pit_t0 + t >= g_pit_down0[w] && g_pit_t0 + t < g_pit_hold[w]) lift[w] = 0.096f;
    }
    if (g_pit_one_lift) jacks_one_lift(lift);
}

/* The player's service's lifted windows as pit_jacks' law lifts the wheels: each wheel up once its lifts are full, down
   when the first of them drops, none after the jacks' time; a tyre changed that the law never lifts (one left tyre
   asked): the tyres' part as its window (lifted 0). A tyre not changed: up = down = 0. The law starts
   g_pit_jack_delay after the service. */
void pit_windows(float out_up[4], float out_down[4], int lifted[4]) {
    float a = phys_hdv("PITMENU", "TireTime", 0, 5.5f), b = phys_hdv("PITMENU", "TireTime", 1, 5.5f);
    float T = g_pit_t0 + g_pit_jack_delay;
    int f = g_pit_jack_lines, w;
    float up[4] = {1e9f, 1e9f, 1e9f, 1e9f}, dn[4] = {-1e9f, -1e9f, -1e9f, -1e9f};
#define CREW_LIFT(mask, u, d)                                   \
    do {                                                        \
        int w_;                                                 \
        for (w_ = 0; w_ < 4; w_++) {                            \
            if (!(((mask) >> w_) & 1)) continue;                \
            up[w_] = sim_fminf(up[w_], (u));                    \
            dn[w_] = sim_fmaxf(dn[w_], (d));                    \
        }                                                       \
    } while (0)
    if (f & ((1 << PL_TIRES) | (1 << PL_FTIRES))) CREW_LIFT(3, T + 0.8f, T + a);
    if (f & ((1 << PL_TIRES) | (1 << PL_RTIRES))) CREW_LIFT(12, T + b + 1.6f - a, T + b);
    if (f & ((1 << PL_LTIRES) | (1 << PL_FL) | (1 << PL_RL))) CREW_LIFT(5, T + b + 1.2f - a, T + b);
    if (f & ((1 << PL_RITIRES) | (1 << PL_FR) | (1 << PL_RR))) CREW_LIFT(10, T + 1.2f, T + a);
#undef CREW_LIFT
    for (w = 0; w < 4; w++) {
        out_up[w] = out_down[w] = 0;
        lifted[w] = 0;
        if (!((g_pit_mask >> w) & 1)) continue;
        if (!(dn[w] > up[w])) {
            up[w] = T + 0.8f;
            dn[w] = T + g_pit_tire_end;
        } else {
            lifted[w] = 1;
        }
        out_up[w] = up[w];
        out_down[w] = sim_fminf(dn[w], g_pit_jacks_end + g_pit_jack_delay);
        if (!(out_down[w] > out_up[w])) lifted[w] = 0;
    }
}

/* The stall's garage on the car's left (the animated crew mirrored): the garage's spot across the stall's x axis. */
int garage_left_of(const float spos[3], float syaw, const float g[3]) {
    return (g[0] - spos[0]) * sim_cosf(syaw) + (g[2] - spos[2]) * -sim_sinf(syaw) > 0.0f;
}

static int player_garage_left(void) {
    float spos[3], syaw, g[3], gy;
    if (!track_pit(stall_pit(), spos, &syaw) || !track_garage(stall_pit(), g_spawn_spot >= 0 ? g_spawn_spot : 0, g, &gy)) return 0;
    return garage_left_of(spos, syaw, g);
}

/* ~Pit Crew Stock Cars (port.h): a car's kind for the animated crew from its model's (1 an open-wheeler, 0 a closed car,
   -1 not measured) and its vehicle: a car that is not an open-wheeler whose HDV applies the game's stock car rules
   ([GENERAL] Rules=1, spec_garage_moniteur 3.6: the one key of rFactor that names a stock car) is a stock car (2). ai: AI
   car index, -1 the player's car. */
int crew_stock_of(int model_kind, int ai) {
    if (model_kind == 1 || !port_on(PORT_PIT_CREW_STOCK_CARS) || ai_vehicle_rules(ai) != 1) return model_kind;
    return 2;
}

/* ~Pit Crew Car Kind (port.h): the car's kind for the animated crew (its set, its pace), -1 with the choice off. */
static int crew_car_kind(int ai) {
    if (!port_on(PORT_PIT_CREW_CAR_KIND)) return -1;
    return crew_stock_of(ai < 0 ? spin_car_kind() : spin_body_car_kind(ai_body(ai)), ai);
}

/* The journal's line of a minimum stop whose jacks wait for the fuel (a crew set's TyresAfterFuel), none otherwise. */
static void crew_delay_note(const char *tag, const char *who, const CrewStop *cs) {
    char line[200];
    if (!(cs->lift_delay > 0)) return;
    snprintf(line, sizeof(line), "%s: t=%.2f %s%sthe crew's minimum stop (set %s): the tyres after the fuel, "
             "the jacks' law %.2f s later", tag, g_clock, who, who[0] ? ": " : "", cs->set, cs->lift_delay);
    ai_note(line);
}

/* ~Pit Crew Sets The Minimum Stop (port.h, crew.h crew_min_stop): the player's service just timed (pit_update) made to
   wait for the animated crew's gestures: the release, each wheel's jacks (their start too, after the fuel, with a set's
   TyresAfterFuel), the fuel's flow; a longer game's service keeps its own times. Without a crew set, or the choice off,
   nothing changes (and no journal line). */
static void pit_min_stop(void) {
    CrewStop cs;
    char line[400];
    int w;
    memset(g_pit_hold, 0, sizeof(g_pit_hold));
    memset(g_pit_lifted, 0, sizeof(g_pit_lifted));
    g_pit_jack_delay = 0.0f;
    g_pit_one_lift = 0;
    if (!port_on(PORT_PIT_CREW_MIN_STOP) || !crew_active()) return;
    memset(&cs, 0, sizeof(cs));
    cs.kind = crew_car_kind(-1);
    cs.stopgo = g_pit_stopgo && !g_pit_service;
    cs.garage_left = player_garage_left();
    cs.call = g_crew.shown ? g_crew.t_show : -1.0f;
    cs.app = g_crew.shown ? g_crew.t_app : -1.0f;
    cs.t0 = g_pit_t0;
    cs.release = g_pit_release;
    if (g_pit_service) pit_windows(cs.up, cs.down, g_pit_lifted);
    cs.fuel0 = g_pit_fuel_t0;
    cs.fuel1 = g_pit_fuel_t0 - 1.0f;
    if (g_pit_service && g_pit_fuel_to > g_pit_fuel_from + 0.05f && g_pit_fuel_rate > 0)
        cs.fuel1 = g_pit_fuel_t0 + (g_pit_fuel_to - g_pit_fuel_from) / g_pit_fuel_rate;
    if (g_pit_repair) {
        const HubEntry *e = hub_hist_at(0, g_clock);
        cs.repair_t = g_pit_repair_t;
        cs.repair_ends = crew_car_ends(0, phys_parts_gone() | (e ? e->semi : 0), e ? e->semi : 0);
        cs.susp_job = g_pit_repair >= 2 && g_pit_repair_susp > 0;
    }
    if (!crew_min_stop(&cs)) return;
    snprintf(line, sizeof(line), "pitobj: t=%.2f the crew's minimum stop (set %s, its gestures at %.2fx): release %.2f s -> %.2f s, jacks FL %.2f->%.2f "
             "FR %.2f->%.2f RL %.2f->%.2f RR %.2f->%.2f, fuel's flow from %.2f -> %.2f", g_clock, cs.set, cs.pace, g_pit_release - g_pit_t0,
             cs.until - g_pit_t0, cs.down[0] - g_pit_t0, cs.hold[0] - g_pit_t0, cs.down[1] - g_pit_t0, cs.hold[1] - g_pit_t0, cs.down[2] - g_pit_t0,
             cs.hold[2] - g_pit_t0, cs.down[3] - g_pit_t0, cs.hold[3] - g_pit_t0, cs.fuel1 > cs.fuel0 ? cs.fuel0 - g_pit_t0 : -1.0f,
             cs.fuel1 > cs.fuel0 ? cs.fuel_t0 - g_pit_t0 : -1.0f);
    ai_note(line);
    crew_delay_note("pitobj", "", &cs);
    /* the law's start and its drops later by the delay (cs's windows came back moved by it) */
    g_pit_jack_delay = cs.lift_delay;
    g_pit_one_lift = cs.one_lift;
    memcpy(g_pit_down0, cs.down, sizeof(g_pit_down0));
    g_pit_release = cs.until;
    if (cs.fuel1 > cs.fuel0) g_pit_fuel_t0 = cs.fuel_t0;
    for (w = 0; w < 4; w++) {
        if (cs.down[w] > cs.up[w] && cs.hold[w] > cs.down[w]) g_pit_hold[w] = cs.hold[w];
    }
}

/* The same for an AI's stop (ai_pits.c begin_stop's hook, AiStopTimes): the player's car under the AI (its own crew), or an AI
   car with ~AI Pit Crews (its crew at its stall, the set of its own kind). */
void crew_stop_hook(AiStopTimes *t) {
    CrewStop cs;
    char line[400], who[48];
    int w;
    if (!port_on(PORT_PIT_CREW_MIN_STOP) || !crew_active() || (t->index >= 0 && !port_on(PORT_AI_PIT_CREWS))) return;
    memset(&cs, 0, sizeof(cs));
    if (t->index < 0) {
        cs.kind = crew_car_kind(-1);
        cs.garage_left = player_garage_left();
        cs.call = g_crew.shown ? g_crew.t_show : -1.0f;
        cs.app = g_crew.shown ? g_crew.t_app : -1.0f;
    } else {
        cs.kind = crew_car_kind(t->index);
        cs.garage_left = garage_left_of(t->stall, t->stall_yaw, t->home);
        cs.call = t->call;
        cs.app = t->app;
    }
    cs.t0 = t->t0;
    cs.release = t->until;
    memcpy(cs.up, t->up, sizeof(cs.up));
    memcpy(cs.down, t->down, sizeof(cs.down));
    cs.fuel0 = t->flow_t0;
    cs.fuel1 = t->flow_end;
    if (t->repair) {
        cs.repair_t = t->repair_t;
        cs.repair_ends = crew_car_ends(t->index < 0 ? 0 : ai_own_body(t->index), t->parts, 0);
        cs.susp_job = t->repair >= 2;
    }
    if (!crew_min_stop(&cs)) return;
    if (t->index < 0) snprintf(who, sizeof(who), "the player's car under the AI");
    else snprintf(who, sizeof(who), "ai%d", t->index);
    snprintf(line, sizeof(line), "%s: t=%.2f %s: the crew's minimum stop (set %s, its gestures at %.2fx): release %.2f s -> %.2f s, jacks FL %.2f->%.2f "
             "FR %.2f->%.2f RL %.2f->%.2f RR %.2f->%.2f, fuel's flow from %.2f -> %.2f", t->index < 0 ? "pitobj" : "aicrew", g_clock,
             who, cs.set, cs.pace, t->until - t->t0, cs.until - t->t0,
             cs.down[0] - t->t0, cs.hold[0] - t->t0, cs.down[1] - t->t0, cs.hold[1] - t->t0, cs.down[2] - t->t0, cs.hold[2] - t->t0,
             cs.down[3] - t->t0, cs.hold[3] - t->t0, cs.fuel1 > cs.fuel0 ? cs.fuel0 - t->t0 : -1.0f, cs.fuel1 > cs.fuel0 ? cs.fuel_t0 - t->t0 : -1.0f);
    ai_note(line);
    crew_delay_note(t->index < 0 ? "pitobj" : "aicrew", who, &cs);
    t->until = cs.until;
    t->flow_t0 = cs.fuel_t0;
    t->lift_delay = cs.lift_delay;
    t->one_lift = cs.one_lift;
    memcpy(t->up, cs.up, sizeof(t->up));
    memcpy(t->down, cs.down, sizeof(t->down));
    for (w = 0; w < 4; w++) t->hold[w] = cs.hold[w];
}

/* The service's repair on the player's car (the full model, its drawing, the replay's message), once. */
void service_repair(void) {
    float susp;
    int wing;
    if (!g_pit_repair || g_pit_repaired) return;
    g_pit_repaired = 1;
    /* The game's message of the repair (class 5, sub-type 1 for the full one), which its replay keeps. */
    if (rp_rec_live() && rp_rec_slot(0) >= 0) replay_repair(g_clock, rp_rec_slot(0), g_pit_repair == 2);
    phys_repair_body(g_pit_repair == 2);
    if (!phys_damage_state(&wing, &susp)) spin_car_repair();
    /* The repair's record: the dents are only brought down to 1. */
    {
        int z;
        for (z = 0; z < 8; z++) g_zone_dent[z] = g_zone_dent[z] > 1 ? 1 : g_zone_dent[z];
    }
    g_wing_gone[0] = g_wing_gone[1] = 0;
}

/* The end of the player's service. A service the AI took over (g_pit_kept): the AI's car is the live one, its jacks and
   its tank are ai.c's (the AI's stop ends at the same release), the full model waiting has neither. */
void service_done(void) {
    float down[4] = {0, 0, 0, 0};
    int live = !g_pit_kept;
    if (live) phys_set_jacks4(down);
    memset(g_pit_lift, 0, sizeof(g_pit_lift));
    if (g_pit_stopgo) pen_serve(PEN_STOP_GO);
    closed_pit_served();
    /* The end of a flow the AI began sets the tank to its target. */
    if (live && !g_pit_service && g_pit_fuel_t0 < 1e8f) phys_set_fuel(g_pit_fuel_to);
    if (g_pit_service) {
        PhysSetting *ns = phys_setting_find("GENERAL.NumPitstops");
        int planned = ns ? (int)phys_setting_value(ns) : 0;
        /* The tyres and the setup lines were set on the car when the service began; the fuel is now the target. */
        if (live) phys_set_fuel(g_pit_fuel_to);
        service_repair();
        /* The next stop proposes the next planned fuel; the tyre choices stay. */
        g_stops_done++;
        if (planned > 0) fuel_option_from(planned_fuel(g_stops_done + 1 > 3 ? 3 : g_stops_done + 1));
        damage_line();
    }
    stopgo_line();
    g_pit_state = PIT_LEAVING;
    if (!g_pit_ai_stop) results_pit(0);
    g_pit_ai_stop = 0;
    if (g_pit_kept) g_pit_kept_t0 = g_pit_t0;
    g_pit_kept = 0;
    /* No message: the game's only sign is its crew's sound, which never plays (no crew actor, spec_stands 8.10). */
}

/* The player's service under way, for the AI that takes the car over at its stall (ai_player_take, pl_serve_on): its
   times, its jacks' tyre lines and time, the crew's minimum stop's holds, its fuel's flow, its repair's level. */
void pit_service_view(AiPlayerService *s) {
    int w;
    memset(s, 0, sizeof(*s));
    s->t0 = g_pit_t0;
    s->until = g_pit_release;
    if (g_pit_service) {
        s->lines = g_pit_tire_lines;
        s->mask = g_pit_mask;
        s->tyres = g_pit_jacks_end - g_pit_t0;
        s->repair = g_pit_repaired ? 0 : g_pit_repair;
        for (w = 0; w < 4; w++) {
            s->hold[w] = g_pit_hold[w];
            s->down0[w] = g_pit_down0[w];
            s->lifted[w] = g_pit_lifted[w];
        }
        s->jack_delay = g_pit_jack_delay;
        s->one_lift = g_pit_one_lift;
    }
    s->flow = g_pit_fuel_t0 < 1e8f && g_pit_fuel_to > g_pit_fuel_from + 0.05f;
    s->from = g_pit_fuel_from;
    s->to = g_pit_fuel_to;
    s->flow_t0 = g_pit_fuel_t0;
}

/* "<description>, Pit Timer: x.x", the time since the service began (the description with Pitstop Description), posted
   at each step of the service of the player's car, whoever drives it (the stall of the local player's vehicle, not its
   type). */
void pit_timer_say(void) {
    char *text = g_pit_timer_text;
    const size_t cap = sizeof(g_pit_timer_text);
    if (settings_value("Pitstop Description", 1) > 0.5f && g_pit_desc[0])
        snprintf(text, cap, "%s, %s %.1f", g_pit_desc, lang_tr("Pit Timer:"), g_clock - g_pit_t0);
    else
        snprintf(text, cap, "%s %.1f", lang_tr("Pit Timer:"), g_clock - g_pit_t0);
    hud_message_keyed("pit timer", text, 3);
}

/* Port tool (log.txt, the stop's journal): the player's car standing near its stall, the stop asked, outside the window of
   the service's start (pit_update): once per standstill, where its point R (the front of the car, spec_placement 3.3)
   is against the stall's mark, so that a stop that does not start says why. Nothing of the simulation is read or
   written beyond what pit_update reads. */
int g_pit_short_said;

static void pit_short_note(const SlotOffset *o) {
    char line[400];
    if (phys_speed() > 0.5f) g_pit_short_said = 0;
    if (g_pit_short_said || phys_speed() > 0.2f || o->dist3 > 12.0f) return;
    if (!(o->dist3 > 5.0f || o->along > 5.0f || o->along < -1.5f || o->across > 1.5f || o->dot < 0.85f)) return;
    g_pit_short_said = 1;
    snprintf(line, sizeof(line), "pitobj: t=%.2f the car stands at its stall outside the service's window: its point R (the car's front) %.2f m %s the "
             "mark, %.2f m across, %.2f m from it, heading %.3f (the window: 1.5 m short to 5 m past, 1.5 m across, 5 m, 0.85): no service "
             "until it stops inside", g_clock, fabsf(o->along), o->along < 0 ? "short of" : "past", o->across, o->dist3, o->dot);
    ai_note(line);
}

/* The Pit Request command (read at every frame of the session, the pause included): nothing or a stop done ->
   requested; requested -> nothing; ignored in the lane and during the service. */
void pit_request_command(void) {
    if (g_done) return;
    if (g_pit_state == PIT_NONE || g_pit_state == PIT_LEAVING) {
        g_pit_state = PIT_REQUESTED;
        g_pit_request = g_clock;
        crew_show();
        g_ready_said = 0;
        hud_message_remove(lang_tr("Pitstop Unrequested"));
        say(lang_tr("Pitstop Requested"));
        hud_pit_event(1);
    } else if (g_pit_state == PIT_REQUESTED) {
        g_pit_state = PIT_NONE;
        hud_message_remove(lang_tr("Pitstop Requested"));
        say(lang_tr("Pitstop Unrequested"));
    }
}

/* Stopping in the player's box. */
void pit_update(const RaceInput *in, float dt) {
    float pos[3], yaw;
    if (g_done) return;
    if (in->pit_request) pit_request_command();
    if (g_pit_state == PIT_REQUESTED) {
        if (!g_ready_said && g_clock - g_pit_request >= phys_hdv("PITMENU", "Preparation", 1, 25.0f)) {
            g_ready_said = 1;
            say(lang_tr("Crew Is Ready For Pitstop"));
        }
        /* The crew gives up silently. */
        if (g_clock - g_pit_request > phys_hdv("PITMENU", "Preparation", 0, 150.0f)) g_pit_state = PIT_NONE;
    }
    if (g_pit_state == PIT_SERVICE) {
        /* The jacks of the service by the tyre lines it applied. */
        if (g_pit_service) {
            float lift[4];
            pit_jacks(g_clock - g_pit_t0, lift);
            phys_set_jacks4(lift);
            memcpy(g_pit_lift, lift, sizeof(g_pit_lift));
        }
        if (g_driver_switch) {
            /* The new driver's bit: the other side drives from now (at the change). */
            g_driver_switch = 0;
            ai_switch();
            if (g_pit_state != PIT_SERVICE || pl_ai()) return;
        }
        /* The fuel's flow: also the rest of the AI's flow when the car was given back during its service (no flow
           otherwise: its start at 1e9). */
        if (g_clock > g_pit_fuel_t0) {
            float f = g_pit_fuel_from + (g_pit_fuel_to > g_pit_fuel_from ? 1.0f : -1.0f) * g_pit_fuel_rate * (g_clock - g_pit_fuel_t0);
            phys_set_fuel(g_pit_fuel_to > g_pit_fuel_from ? sim_fminf(f, g_pit_fuel_to) : sim_fmaxf(f, g_pit_fuel_to));
        }
        if (g_pit_ai_stop && floorf(g_clock) != floorf(g_clock - dt)) {
            /* The test journal: the rest of the AI's service, the car given back to the player. */
            char line[96];
            snprintf(line, sizeof(line), "pitobj: t=%.2f the AI's service goes on, the player's: fuel %.2f", g_clock, phys_fuel());
            ai_note(line);
        }
        pit_timer_say();
        if (g_clock >= g_pit_release) service_done();
        return;
    }
    if (!g_in_pits || !g_green || !track_pit(stall_pit(), pos, &yaw)) {
        g_pit_arrived = 0;
        return;
    }
    {
        /* The stop/go is served at the stop when chosen on the menu and the car came in under green; it lasts the
           seconds of the first stop/go owed. */
        int chosen = g_pl[PL_STOPGO].count > 1 && g_pl[PL_STOPGO].option == 0;
        int stopgo = chosen && pen_count(PEN_STOP_GO) > 0 && g_pit_green;
        int smart = settings_value("Smart Pitcrew", 1) > 0.5f;
        int skip = (smart ? stopgo : chosen) && !pitmenu("StopGoSimultaneous", 0, 0);
        SlotOffset o;
        slot_offset(pos, yaw, &o);
        if (!(stopgo || g_pit_state == PIT_APPROACH)) {
            g_pit_arrived = 0;
            return;
        }
        if (!g_pit_arrived) pit_short_note(&o);
        /* At the stall (spec_placement 3.8): the reference point R within 5 m of PitPos, at most 1.5 m short of it and
           5 m past it along the stall's axis, 1.5 m across, the heading within acos 0.85, stopped (0.2 m/s) short of
           the mark, under 2 m/s past it. Then the service begins once the car stands at 0.2 m/s (retried at each frame,
           the window no longer tested). */
        if (!g_pit_arrived) {
            if (o.dist3 > 5.0f || o.along > 5.0f || o.along < -1.5f || o.across > 1.5f || o.dot < 0.85f) return;
            if (phys_speed() > (o.along > 0 ? 2.0f : 0.2f)) return;
            g_pit_arrived = 1;
        }
        if (phys_speed() > 0.2f) return;
        /* Stopped at its stall in a lane closed to it, without No AI Control: the interface state 2, back to the
           monitor (spec_replacements 8.2). */
        if (!g_pit_can_stop && settings_value("No AI Control", 1) < 0.5f) {
            if (g_monitor_at < 0) g_monitor_at = g_clock;
            return;
        }
        /* The crew waits while the driver is still choosing on the pit page. */
        if (hud_page() == 2 && g_clock - g_pl_key_t < 3.0f) return;
        g_pit_stopgo = stopgo;
        g_pit_stopped = 1;
        /* With STOP/GO = Yes the regular service is skipped: with Smart Pitcrew only when the penalty is really served,
           otherwise as soon as it is chosen, unless StopGoSimultaneous. */
        g_pit_service = g_pit_state == PIT_APPROACH && !skip;
        g_pit_t0 = g_clock;
        g_pit_release = g_clock + (stopgo ? (float)pen_first_secs(PEN_STOP_GO) : 0) + service_time(!g_pit_service);
        if (!g_pit_service) g_pit_fuel_t0 = 1e9f;
        pit_min_stop();
        if (g_net_pit_driver > 0) {
            /* The stop's driver swap: at the service's end and half a second. */
            g_net_pit_swap = g_net_pit_driver;
            g_net_pit_at = (double)g_pit_release + 0.5;
            g_net_pit_driver = -1;
        }
        g_pit_state = PIT_SERVICE;
        g_pit_arrived = 0;
    }
}
#include "simeval_end.h"
