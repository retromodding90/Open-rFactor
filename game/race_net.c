/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The race under the multiplayer (net.h): the server's grid, sessions, control, cars, results, rules, garages and
   weather given to the session. */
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
#include "dedicated.h"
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
#include "weather_physics.h"
#include "camera.h"
#include "cinema.h"
#include "pylon.h"
#include "drone.h"

#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */

#include "race_internal.h"

int race_net_temp_body(void) {
    if (g_temp_body < 0) {
        char vrel[PATH_CAP], vdir[PATH_CAP], path[PATH_CAP], line[PATH_CAP + 96];
        int k;
        const char *root = apps_root();
        rfm_config_value(root, "VehiclesDir", "GameData\\Vehicles\\", vrel, sizeof(vrel));
        for (k = 0; vrel[k]; k++) {
            if (vrel[k] == '\\') vrel[k] = '/';
        }
        while (k > 0 && vrel[k - 1] == '/') vrel[--k] = 0;
        if (!resolve_from(root, vrel, vdir, sizeof(vdir))) snprintf(vdir, sizeof(vdir), "%s/%s", root, vrel);
        g_temp_body = find_ci(vdir, "MultiplayerVehicle.SCN", path, sizeof(path)) ? spin_load_body(path) : 0;
        snprintf(line, sizeof(line), "net: the temporary vehicle (Delay Vehicle Graphics): %s, body %d", g_temp_body > 0 ? path : "none", g_temp_body);
        glview_log(line);
    }
    return g_temp_body > 0 ? g_temp_body : 0;
}

int race_net_delay_graphics(void) {
    /* Not a dedicated server, the option on, a multiplayer session, not the race; and, in the port, this machine's
       player in his car (at the monitor the game loads them at once). */
    return g_active && g_net_mode && g_driving && !race_session_is_race() && net_option("Delay Vehicle Graphics", 1) > 0.5f;
}

/* The delayed graphics given back (at the monitor and at a session's start). */
void delayed_graphics_load(const char *when) {
    int n = ai_temp_bodies_off();
    if (n > 0) {
        char line[160];
        snprintf(line, sizeof(line), "net: Delay Vehicle Graphics: %d car(s) shown with their own graphics now (%s)", n, when);
        glview_log(line);
    }
}

void race_seating(int *count, int *own, int *role) {
    /* The car the cameras show: the one watched, else this machine's own. */
    int v = g_driving ? g_follow_ai : (g_watch >= 0 ? g_watch : g_follow_ai);
    *count = 1;
    *own = -1;
    *role = -1;
    if (!g_active) return;
    if (g_net_mode) {
        net_seating(v, count, own, role);
        return;
    }
    /* Off line: the player's car's drivers (the VEH's), a field car one; no seat of this machine (the game's seating
       without a session). */
    if (v < 0) *count = g_driver_n > 0 ? g_driver_n : 1;
}

/* ---------- The multiplayer's session (net.c; spec_multijoueur 8, 12) ---------- */

void race_net_ai_set(int on) {
    g_net_ai = on != 0;
}

int race_net_ai(void) {
    return g_net_ai;
}

void race_net_mode(int mode) {
    g_net_mode = mode == 1 || mode == 2 ? mode : 0;
    if (g_net_mode != 2) g_nc_on = 0;
    /* A client's safety car is the server's (spec_multijoueur 8.9). */
    ai_set_sc_remote(g_net_mode == 2);
}

/* A client's session takes the server's number (step 5: a client that takes the server over goes on with the session's
   numbers, which its clients follow). */
void race_net_serial(unsigned serial) {
    g_serial = serial;
}

unsigned race_session_serial(int *how) {
    if (how) *how = g_session_how;
    return g_serial;
}

int race_session_table(int *kind, float *seconds, int *laps, int cap) {
    int i, n = g_session_count < cap ? g_session_count : cap;
    for (i = 0; i < n; i++) {
        kind[i] = g_sessions[i].kind;
        seconds[i] = g_sessions[i].seconds;
        laps[i] = g_sessions[i].laps;
    }
    return n;
}

void race_net_sessions(const int *kind, const float *seconds, const int *laps, int n) {
    int i;
    g_ns_n = 0;
    for (i = 0; kind && i < n && i < 8; i++) {
        if (kind[i] < SES_TEST || kind[i] > SES_RACE) continue;
        g_ns_kind[g_ns_n] = kind[i];
        g_ns_secs[g_ns_n] = seconds[i] > 0 ? seconds[i] : 0;
        g_ns_laps[g_ns_n++] = laps[i] > 0 ? laps[i] : 0;
    }
}

/* The server's steward as its race control (spec_multijoueur 8.5, 8.9): the phase and the start's times (the game's
   class 3 subtypes 10 and 11), the caution's state, the laps the cautions added, the local yellows (the slow cars' lap
   distances and how long they stay: the port's form of the sector flags the game sends in each car's scoring
   record). */
void race_net_control_get(NetControl *c) {
    int k;
    memset(c, 0, sizeof(*c));
    c->serial = (uint16_t)g_serial;
    c->formation_t0 = c->lights_t0 = c->green_at = c->green_time = -1.0f;
    if (!g_active || !g_session_count) return;
    c->session = (uint8_t)session()->kind;
    c->phase = (uint8_t)game_phase();
    c->started = (uint8_t)(g_race_started != 0);
    c->walk = (uint8_t)(g_walk_on != 0);
    c->green = (uint8_t)(g_green != 0);
    {
        /* The race's length (the weekend's last session; /racelength may change it). */
        const Session *r = &g_sessions[g_session_count - 1];
        c->race_laps = (uint16_t)(r->laps > 0 ? (r->laps < 1500 ? r->laps : 1500) : 0);
        c->race_minutes = (uint16_t)(r->seconds > 0 ? (r->seconds < 86400.0f ? r->seconds / 60.0f + 0.5f : 1440) : 0);
    }
    if (race_session_is_race()) {
        c->yellow = (uint8_t)(g_yel >= 0 && g_yel <= YEL_RESTART ? g_yel : 0);
        c->pits_closed = (uint8_t)pits_closed_now();
        c->checkered = (uint8_t)(g_checkered || ai_checkered());
        c->extra_laps = (uint16_t)(g_extra_laps > 0 ? (g_extra_laps < 1000 ? g_extra_laps : 1000) : 0);
    }
    /* Its safety car (the game's class 3 subtypes 24 to 27), in every session: in it, leading, waiting, going in, parked. */
    c->sc = (uint8_t)ai_sc_bits();
    if (g_race_started && g_formation_t0 >= 0) c->formation_t0 = g_formation_t0;
    if (g_lights_t0 >= 0) {
        c->lights_t0 = g_lights_t0;
        c->green_at = g_green_at;
    }
    if (g_green && g_green_time >= 0) c->green_time = g_green_time;
    for (k = 0; k < SEV_CARS - 1 && c->zones < NET_ZONES; k++) {
        if (!(g_local_until[k] > g_clock)) continue;
        c->zone_dist[c->zones] = g_local_d[k] < 0 ? 0 : g_local_d[k] > 1.0e5f ? 1.0e5f : g_local_d[k];
        c->zone_until[c->zones++] = g_local_until[k];
    }
}

int race_net_follow_of(int ai, int *follow, int *file, int *file0) {
    AiQueueFollow q;
    *follow = -1;
    *file = *file0 = 0;
    if (!g_active || !race_session_is_race() || game_phase() == 8) return 0;
    if (!((g_race_started && !g_green) || g_yel != YEL_NONE)) return 0;
    if (!ai_queue_follow(ai, &q)) return 0;
    *file = q.file;
    *file0 = q.file0;
    if (q.follow == -2) return q.sc_on ? 2 : 0;
    *follow = q.follow == AI_FOLLOW_PLAYER ? -1 : q.follow;
    return 1;
}

int race_net_queue_view(AiQueueView *qv) {
    int ai = -1, file = 0, file0 = 0, k = net_follow_view(&ai, &file, &file0);
    /* Where that car is and how fast it goes, as this machine shows it (the player's queue view read on it). */
    if (!k || !ai_queue_view(k == 2 ? -2 : ai, qv)) {
        memset(qv, 0, sizeof(*qv));
        qv->follow = -1;
    }
    if (!k) return 0;
    qv->in = 1;
    qv->follow = k == 2 ? -2 : ai;
    if (k == 2) qv->sc_on = 1;
    qv->file = file;
    qv->file0 = file0;
    return 1;
}

void race_net_control_set(const NetControl *c) {
    if (!c) {
        g_nc_on = 0;
        return;
    }
    g_nc = *c;
    g_nc_on = 1;
}

/* The server's start in multiplayer (spec_multijoueur 8.9): the presentation at the race's loading, a formation (or a
   rolling start) at 35 s of the session's clock (5 s offline), a standing start's lights once the clock has passed 32
   s; whoever is in his car (the port's offline start waits for the player: race_start_drive). Its phase changes and the
   lights' launch go to the clients as its race control (net.c). The dedicated server's too (it has no player: until 11
   December 2026 the port began its race's start at the race's loading, as the kiosk's offline race without a player,
   so that its first driver found the formation under way). With ~MP Ready Start the start waits for its drivers first
   (net_ready.c). */
void net_host_rule(void) {
    if (!race_session_is_race() || g_race_started || g_recon == 1 || g_recon == 2 || (g_no_player && !ded_on())) return;
    if (net_ready_wait()) return;
    if (g_clock >= race_start_clock()) race_procedure_begin();
}

double race_start_clock(void) {
    return walkthrough() ? 0.0 : g_start_mode == START_STANDING ? 32.0 : 35.0;
}

int race_start_waitable(void) {
    return g_active && !g_rp_replay_mode && race_session_is_race() && !g_race_started && !g_recon;
}

void race_net_not_ready(const char *why) {
    if (!g_active || g_rp_replay_mode || !race_session_is_race() || g_finish_status != 0) return;
    disqualify_said(why);
}

/* A client's step under the server's race control (g_nc): the local yellows and the caution's state as the server's; in a
   race the start's procedure begun with the server's, its presentation ended with it, the lights launched at the server's
   times (start_lights takes them), the green with the server's (its time kept for the race's timed end). */
void net_follow(void) {
    int k;
    if (!g_nc_on || !g_session_count || g_nc.session != session()->kind) return;
    if (g_sessions[g_session_count - 1].kind == SES_RACE) {
        /* The race's length as the server has it now (/racelength); the minutes compared as they travel (whole). */
        Session *r = &g_sessions[g_session_count - 1];
        int m = r->seconds > 0 ? (int)(r->seconds / 60.0f + 0.5f) : 0;
        r->laps = g_nc.race_laps;
        if (m != g_nc.race_minutes) r->seconds = g_nc.race_minutes * 60.0f;
    }
    for (k = 0; k < SEV_CARS; k++) g_local_until[k] = -1.0f;
    for (k = 0; k < g_nc.zones && k < SEV_CARS - 1; k++) {
        g_local_d[k] = g_nc.zone_dist[k];
        g_local_until[k] = g_nc.zone_until[k];
    }
    /* The server's safety car, in every session: in it, leading, waiting for the head, going in (spec_multijoueur 8.9). */
    ai_net_sc(g_nc.sc);
    if (!race_session_is_race()) return;
    if (g_nc.yellow != g_yel) {
        /* The caution's messages as the server's steward says them at its start (caution_start); the other states only
           change the flag, the pits and the text (race_flags). */
        char line[96];
        if (g_yel == YEL_NONE && g_nc.yellow == YEL_PENDING) caution_start();
        snprintf(line, sizeof(line), "race control: the caution's state %d (the server's) at %.2f s", g_nc.yellow, g_clock);
        ai_note(line);
        g_yel = g_nc.yellow;
    }
    /* The pits closed as the server's steward has them (the caution's states 1 and 2): the client's own car's stop
       judged by them (closed_pit_served). */
    if (g_yel == YEL_PENDING || g_yel == YEL_CLOSED) g_yel_close = g_nc.pits_closed;
    g_extra_laps = g_nc.extra_laps;
    if (g_green) return;
    if (g_nc.started && !g_race_started && g_recon != 1 && g_recon != 2) race_procedure_begin();
    if (!g_race_started) return;
    if (g_walk_on && !g_nc.walk) {
        cinema_stop();
        g_walk_on = 0;
        ai_note("phase 2: ended by the server");
        procedure_go();
    }
    if (!g_walk_on && g_nc.lights_t0 >= 0 && g_lights_t0 < 0) {
        if (g_start_mode == START_FORMATION) form_lights();
        else start_lights();
    }
    if (g_nc.green) {
        go_green();
        if (g_nc.green_time >= 0) g_green_time = g_nc.green_time;
    }
}

/* The server's grid (spec_multijoueur 8.4): the player's place (0-based) on a client; the car moved there when it waits
   on the grid already, the formation's files made again. */
void race_net_grid_place(int place) {
    if (!g_active || place < 0 || place >= GAME_SLOTS || place == g_weekend.grid_slot) return;
    g_weekend.grid_slot = place;
    if (!race_session_is_race() || g_race_started) return;
    if (g_start_mode == START_FORMATION || g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING)
        ai_files_load(g_start_mode == START_FORMATION ? 1 : 2, formation_vf(), race_pit_vp(), g_weekend.grid_slot);
    place_on_grid();
}

/* The client's own car's garage as the server searched it (spec_multijoueur 8.10, net.c): kept for the weekend as its own
   search would be; the car put there again while it waits at the monitor, else its stall for the stops from now on. */
/* A passenger (spec_multijoueur 6.2): the monitor watches the car ridden from its cockpit (ai: its field entry; -1
   stops). */
void race_net_ride(int ai) {
    if (!g_active || g_driving) return;
    if (ai < 0 || ai >= ai_count() || !ai_present(ai)) {
        g_watch = -1;
        return;
    }
    g_watch = ai;
    leave_spectator();
    g_lc_valid = 0;
    set_vehicle_view(CAM_COCKPIT);
}

/* A hot swap's countdown in the message centre: "You Lose Control In:" or "You Gain Control In:", n, "second(s)",
   posted again each frame (the text before taken out by its part). */
void race_net_countdown(const char *part, const char *text) {
    if (!g_active) return;
    hud_message_remove_containing(part);
    if (text && text[0]) hud_message(text, 3);
}

/* The driver's machine hands its car over at a hot swap (the take-over's participant whose slot another node now
   drives: its vehicle becomes a remote one): the player leaves the car without retiring, the car back in its garage;
   the session goes on (the passenger's view, race_net_ride). */
void race_net_hand_car(void) {
    if (!g_active || !g_driving) return;
    if (pl_ai()) ai_drop();
    g_exit_menu = 0;
    g_driving = 0;
    g_eye_valid = 0;
    g_view_valid = 0;
    sound_car_mode(SOUND_CAR_MONITOR);
    to_start();
    body_reset("handed over at a driver swap");
    g_driver_changes++;
    results_driver_changes(0, g_driver_changes);
}

/* The co-driver's machine takes the car (its passenger with the take-over bit: its vehicle the player's, the physics
   made again from it, "GO!"): getting in, then the car in motion where this machine shows it (set from a remote car:
   its shown place, axes and velocity, every body of the car given that velocity), the inner state of the driver's
   machine put back (the tyres, the discs, the wheels' damage, the fuel, the aero damage, the engine's life), its laps;
   the setup given before (Driver Swap Setups). */
int race_net_take_car(const float pos[3], const float rot[9], const float vel[3], int in_pits, const PhysInner *in, int laps) {
    if (!g_active || g_no_player || g_rp_replay_mode) return 0;
    if (!g_driving) race_start_drive();
    if (pl_ai()) ai_drop();
    phys_take_moving(pos, rot, vel, in);
    crash_reset();
    g_in_pits = in_pits != 0;
    g_garage4 = 0;
    g_pit_mark = 0;
    g_pit_wp = -1;
    g_worker.state = 0;
    crew_placed();
    phys_set_pit_lane(g_in_pits);
    g_lap = laps > 0 ? laps : 0;
    g_left_garage = 1;
    refresh_pose();
    g_eye_valid = 0;
    g_driver_changes++;
    results_driver_changes(0, g_driver_changes);
    say(lang_tr("GO!"));
    return 1;
}

int race_player_ai(void) {
    return g_active && pl_ai();
}

int race_net_vehicle(const char *veh_path, const unsigned char code[8]) {
    static unsigned char loaded_code[8];
    static int loaded;
    char line[PATH_CAP + 160];
    if (!g_active || g_no_player || g_rp_replay_mode || g_driving || !veh_path || !veh_path[0] || !code) return 0;
    if (loaded && strcasecmp(g_player_veh_path, veh_path) == 0 && memcmp(loaded_code, code, 8) == 0) return 1;
    sim_exclusive("swap car");
    /* Its levels from its record's code in every reading (the player's VEH taken as a replay takes an entry's). */
    phys_set_upgrade_code(0, 0, 0);
    phys_set_upgrade_code(veh_path, 0, code);
    sound_car_load(veh_path);
    {
        static SpinUpgradePick picks[32];
        const char *types[32];
        int levels[32], n = phys_veh_levels(veh_path, 0, types, levels, 32), i;
        for (i = 0; i < n; i++) {
            picks[i].type = types[i];
            picks[i].level = levels[i];
        }
        spin_race_model(veh_path, picks, n);
    }
    crew_liveries();
    cockpit_reserve_mirror();
    phys_set_upgrades(0, 0, 0);
    phys_load(veh_path);
    steering_car();
    {
        PhysPartModel pm;
        if (spin_part_model(0, &pm)) phys_set_part_model(&pm);
    }
    g_mass = phys_hdv("GENERAL", "Mass", 0, 1000.0f);
    load_cameras(g_cin_gdb, veh_path);
    {
        const LocalCam *ck = local_cam("COCKPIT");
        float eye[3] = {0, 0, 0};
        if (ck) v3_add(eye, g_eyepoint, ck->pos);
        phys_head_setup(veh_path, eye);
    }
    veh_value(veh_path, "PitGroup");
    if (!g_veh_value[0]) veh_value(veh_path, "Team");
    str_copy(g_pit_group, sizeof(g_pit_group), g_veh_value);
    str_copy(g_player_veh_path, sizeof(g_player_veh_path), veh_path);
    str_copy(g_cin_veh, sizeof(g_cin_veh), veh_path);
    memcpy(loaded_code, code, 8);
    loaded = 1;
    to_start();
    snprintf(line, sizeof(line), "net: the slot's car loaded as this machine's: %s, %s", veh_path, phys_upgrade_note());
    glview_log(line);
    return 1;
}

void race_net_results_take(int ai, int to_player) {
    int slot;
    if (!g_active || g_rp_replay_mode || ai < 0 || ai >= ai_count()) return;
    slot = ai_slot(ai);
    if (to_player) {
        char name[48], team[32], cls[16];
        unsigned char code[8];
        apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        results_car(0, name, g_player_veh_path, 1);
        if (phys_def_upgrade_code(0, code)) results_car_code(0, code);
        results_car_take(0, slot);
    } else {
        results_car_take(slot, 0);
    }
}

void race_net_score_get(AiNetScore *o) {
    memset(o, 0, sizeof(*o));
    o->laps = g_lap;
    o->lap_open = g_lap_start >= 0;
    o->lap_start = g_lap_start >= 0 ? g_lap_start : -1.0f;
    o->s1 = g_s1_seen;
    o->split[0] = g_sector[0];
    o->split[1] = g_sector[1];
    o->best = g_best_lap;
    o->best_split[0] = g_best_split[1];
    o->best_split[1] = g_best_split[2];
    o->last = g_last_lap;
}

void race_net_score_set(const AiNetScore *s) {
    if (!g_active) return;
    g_lap = s->laps > 0 ? s->laps : 0;
    g_lap_start = s->lap_open ? s->lap_start : -1.0f;
    g_s1_seen = s->s1;
    g_sector[0] = s->split[0];
    g_sector[1] = s->split[1];
    g_split_now[1] = s->split[0];
    g_split_now[2] = s->split[1];
    g_cur_sector = s->split[1] > 0 ? 2 : s->split[0] > 0 ? 1 : 0;
    g_best_lap = s->best;
    g_best_split[0] = s->best;
    g_best_split[1] = s->best_split[0];
    g_best_split[2] = s->best_split[1];
    g_last_lap = s->last;
    if (s->lap_open) g_line_clock = s->lap_start;
    ai_player_lap(g_lap, -1.0f);
}

void race_net_drivers(const char (*names)[64], int n) {
    int k;
    if (!g_active || !names || n < 1) return;
    if (n > 4) n = 4;
    for (k = 0; k < 4; k++) str_copy(g_driver_name[k], sizeof(g_driver_name[k]), k < n ? names[k] : "");
    g_driver_n = n;
    g_driver_cur = 0;
    g_net_drivers = 1;
    g_pl[PL_DRIVER].count = g_driver_n;
    if (g_pl[PL_DRIVER].option >= g_driver_n) g_pl[PL_DRIVER].option = 0;
    if (g_pl[PL_DRIVER].posed >= g_driver_n) g_pl[PL_DRIVER].posed = 0;
    settings_driver_labels((const char (*)[64])g_driver_name, g_driver_n);
    results_drivers(0, (const char (*)[64])g_driver_name, g_driver_n, g_driver_cur);
}

int race_net_pit_swap(char *name, size_t cap, double *at) {
    if (g_net_pit_swap < 1 || g_net_pit_swap >= g_driver_n) {
        g_net_pit_swap = -1;
        return 0;
    }
    str_copy(name, cap, g_driver_name[g_net_pit_swap]);
    *at = g_net_pit_at;
    g_net_pit_swap = -1;
    return 1;
}

static int g_pilot_m;
static float g_pilot_gap;

void race_test_pilot_gap(float gap_m) {
    g_pilot_gap = gap_m;
}

/* "pilotgap=G": in the formation's or a caution's queue the pilot holds its place as a player would, G m behind the car
   it follows (that car's speed and a quarter of the gap's error), at the formation's speed when it heads a queue with
   no safety car. 0 when it is in no queue. */
static int pilot_queue_speed(float *speed) {
    AiQueueView qv;
    float d;
    if (g_pilot_gap <= 0 || !g_race_started) return 0;
    /* (on a client the car the server's race control names, else its own queue's) */
    if (!(g_net_mode == 2 && race_net_queue_view(&qv)) && !(ai_queue_view(-9, &qv) && qv.in)) return 0;
    if (!qv.have_f) {
        *speed = formation_vf();
        return 1;
    }
    d = wrap_half(qv.sF - qv.sJ - qv.L * (float)qv.dn, qv.L);
    *speed = sim_fmaxf(0.0f, qv.vF + 0.25f * (d - g_pilot_gap));
    return 1;
}

int race_test_pilot(float vmax_kmh, int grid_slot, RaceInput *in) {
    static int hint = -1;
    static double next_log = -1.0, last_shift = -1.0e9, in_t0 = -1.0;
    TrackPoint p, q;
    float v = phys_speed(), dist = 0, look, d[3], lx, lz, target, rpm, lim, queue_v = 0;
    int wp, k, n, g, queue;
    if (!g_active || !g_driving || g_rp_replay_mode || pl_ai()) {
        in_t0 = -1.0;
        return 0;
    }
    in->forced = 1;
    in->steer = in->throttle = in->brake = in->handbrake = 0;
    queue = pilot_queue_speed(&queue_v);
    if (race_session_is_race() && !g_green && !queue) {
        in->brake = 1.0f;
        return 1;
    }
    if (grid_slot > 0 && !race_session_is_race() && g_in_pits && !g_left_garage) {
        /* Out of the garage onto the grid slot, 2 s after getting in. */
        if (in_t0 < 0 || g_clock < in_t0) in_t0 = g_clock;
        if (g_clock - in_t0 < 2.0) {
            in->brake = 1.0f;
            return 1;
        }
        race_test_grid_put(grid_slot - 1);
        g_in_pits = 0;
        g_garage4 = 0;
        g_pit_mark = 0;
        g_left_garage = 1;
        phys_set_pit_lane(0);
        hint = -1;
        glview_log("mppilot: the car put on its grid slot");
        return 1;
    }
    wp = track_nearest_wp(g_pos, hint, 0);
    if (wp < 0 || !track_line(wp, &p)) return 1;
    hint = wp;
    /* The line ahead (its dry points): the point to steer at, 12 m and 0.7 s of the speed ahead; and the speed the
       curvature allows over 300 m (the turn through three points 8 m apart, 10 m/s2 sideways), less what braking at
       7 m/s2 gains before each of them. */
    look = 12.0f + 0.7f * v;
    target = vmax_kmh / 3.6f;
    {
        float px[64], pz[64], pd[64], aim = -1.0f;
        int m = 0;
        q = p;
        px[0] = q.x - q.px * q.dry;
        pz[0] = q.z - q.pz * q.dry;
        pd[0] = 0;
        d[0] = q.x - q.px * q.dry, d[1] = q.y - q.py * q.dry, d[2] = q.z - q.pz * q.dry;
        for (n = 0, k = wp; n < 600 && dist < 300.0f; n++) {
            TrackPoint r;
            float rx, rz;
            if (q.next < 0 || !track_line(q.next, &r)) break;
            dist += sqrtf((r.x - q.x) * (r.x - q.x) + (r.y - q.y) * (r.y - q.y) + (r.z - q.z) * (r.z - q.z));
            k = q.next;
            q = r;
            rx = q.x - q.px * q.dry;
            rz = q.z - q.pz * q.dry;
            if (aim < 0 && dist >= look) {
                aim = dist;
                d[0] = rx, d[1] = q.y - q.py * q.dry, d[2] = rz;
            }
            if (m < 63 && (rx - px[m]) * (rx - px[m]) + (rz - pz[m]) * (rz - pz[m]) >= 64.0f) {
                m++;
                px[m] = rx, pz[m] = rz, pd[m] = dist;
            }
        }
        (void)k;
        for (n = 1; n + 1 <= m; n++) {
            float ux = px[n] - px[n - 1], uz = pz[n] - pz[n - 1], wx = px[n + 1 <= m ? n + 1 : n] - px[n], wz = pz[n + 1 <= m ? n + 1 : n] - pz[n];
            float lu = sqrtf(ux * ux + uz * uz), lw = sqrtf(wx * wx + wz * wz), sx = ux + wx, sz = uz + wz, ls = sqrtf(sx * sx + sz * sz);
            float cr = fabsf(ux * wz - uz * wx), kap, vc;
            if (n + 1 > m || lu < 1.0f || lw < 1.0f || ls < 1.0f) continue;
            kap = 2.0f * cr / (lu * lw * ls);
            if (kap < 1.0e-4f) continue;
            vc = sqrtf(10.0f / kap);
            vc = sqrtf(vc * vc + 2.0f * 7.0f * pd[n]);
            if (vc < target) target = vc;
        }
        g_pilot_m = m;
        d[0] -= g_pos[0];
        d[1] -= g_pos[1];
        d[2] -= g_pos[2];
    }
    lx = g_rot[0] * d[0] + g_rot[1] * d[1] + g_rot[2] * d[2];
    lz = g_rot[6] * d[0] + g_rot[7] * d[1] + g_rot[8] * d[2];
    look = sqrtf(lx * lx + lz * lz);
    if (look < 1.0f) look = 1.0f;
    /* Pursuit: the curvature 2 lx / L^2 through a wheelbase of about 3 m and a lock of about 0.3 rad (+x the car's left). */
    in->steer = sim_fmaxf(-1.0f, sim_fminf(1.0f, -20.0f * lx / (look * look)));
    if (g_in_pits) target = sim_fminf(target, 50.0f / 3.6f);
    if (queue) target = sim_fminf(target, queue_v);
    if (v < target) in->throttle = sim_fmaxf(0.0f, sim_fminf(1.0f, 0.3f + 0.4f * (target - v)));
    else if (v > target + 1.0f) in->brake = sim_fmaxf(0.0f, sim_fminf(1.0f, 0.25f * (v - target)));
    g = phys_gear();
    rpm = phys_rpm();
    lim = phys_rev_limit();
    /* In a queue, a careful player: at most 60 % of the throttle in the two first gears, the next gear at 80 % of the rev
       limit, the gear below at 35 % and the first under 60 km/h only (cold tyres at the formation's pace: a first gear
       taken at 105 km/h spun the car; at 45 % of the throttle it fell 100 m behind the car it follows). */
    if (queue && g <= 2) in->throttle = sim_fminf(in->throttle, 0.6f);
    if (rpm < 0.7f * phys_idle_rpm() && v < 3.0f) {
        /* The engine not running yet (the driver's starter turns it only in neutral, spec_freins_moteur 2.6). */
        if (g != 0) in->select_gear = 0;
        in->throttle = 0;
        last_shift = g_clock;
    } else if (g_clock - last_shift > 0.3 || g_clock < last_shift) {
        if (g < 1) {
            in->select_gear = 1;
            last_shift = g_clock;
        } else if (g < phys_gear_count() && rpm > (queue ? 0.8f : 0.93f) * lim && v * 3.6f > 15.0f * (float)g) {
            in->shift = 1;
            last_shift = g_clock;
        } else if (g > 1 && rpm < (queue ? 0.35f : 0.5f) * lim && (!queue || g > 2 || v * 3.6f < 60.0f)) {
            in->shift = -1;
            last_shift = g_clock;
        }
    }
    if (g_clock >= next_log || g_clock < next_log - 2.0) {
        char line[200];
        next_log = g_clock + 1.0;
        snprintf(line, sizeof(line), "mppilot: t %.2f wp %d (line %d points) %.1f km/h (target %.1f) gear %d rpm %.0f steer %.2f throttle %.2f brake %.2f%s%s",
                 g_clock, wp, g_pilot_m, (double)(v * 3.6f), (double)(target * 3.6f), g, (double)rpm, (double)in->steer, (double)in->throttle, (double)in->brake,
                 g_in_pits ? " (pit lane)" : "", queue ? " (in the queue)" : "");
        glview_log(line);
    }
    return 1;
}

void race_net_rules(int must_stop, int forced_view) {
    g_net_must_stop = must_stop != 0;
    g_net_forced_view = forced_view < 0 ? 0 : forced_view > 4 ? 4 : forced_view;
}

void race_net_garage(int pit, int spot) {
    if (!g_active || g_no_player) return;
    ai_set_garage(-1, pit, spot);
    if (!g_driving && !g_rp_replay_mode) {
        to_start();
        return;
    }
    g_spawn_pit = pit;
    g_spawn_spot = spot;
}

/* The server's weather on a client (spec_multijoueur 9.1: the game's class 1 subtypes 4 and 5 go through the same queue
   as the network's events and a client applies them as a playback does, spec_replay 10.1, 10.6). The setup: the server
   session's weather seed, Weather mode, start and scale (the port's Variable weather, its storms and its sky are drawn
   from the seed: the same on both machines at the same weather time), the mode 4 file drawn again from the server's
   seed, and the clouds' maps the server drew; the session's weather starts again with them. The state: the server's
   weather as the game packs it, which this machine's own update then follows (clouds, rain, both wetnesses, air,
   track, the parc ferme's flag). */
void race_net_weather(unsigned seed, int mode, unsigned m4_seed, double start, float scale, const char *cloud_s, const char *cloud_r) {
    if (!g_active || g_rp_replay_mode || !g_session_count) return;
    if (mode == 4 && m4_seed && m4_seed != wfx_mode4_seed()) wfx_mode4_again(m4_seed);
    g_net_wx.on = 1;
    g_net_wx.mode = mode;
    g_net_wx.seed = seed;
    g_net_wx.start = start;
    g_net_wx.scale = scale;
    weather_session_restart();
    if (cloud_s && cloud_r && (cloud_s[0] || cloud_r[0])) track_cloud_maps_set(cloud_s, cloud_r);
}

void race_net_weather_state(const unsigned char state[14]) {
    if (!g_active || g_rp_replay_mode) return;
    weather_net_state(state);
    weather_push();
}

/* The server's session weather for its clients (net.c): the seed, the mode, the start, the scale. */
void race_net_weather_setup(unsigned *seed, int *mode, double *start, float *scale) {
    *seed = weather_seed();
    *mode = g_wx_asked;
    *start = weather_start();
    *scale = weather_scale();
}

/* The race's grid as the cars' ids in their order (the player -1, else the AI index) and its edit by the server (Edit
   Grid, /editgrid): the places are those the start's procedure puts the cars on (ai_set_grid; the AI cars' numbers). */
int race_grid_order(int *id, int cap) {
    int place[GAME_SLOTS + 1], who[GAME_SLOTS + 1], n = 0, i, k;
    if (!g_active) return 0;
    place[n] = g_weekend.grid_slot;
    who[n++] = -1;
    for (i = 0; i < ai_count() && n < GAME_SLOTS; i++) {
        int g = ai_grid_number(i);
        if (!ai_present(i) || g <= 0) continue;
        place[n] = g - 1;
        who[n++] = i;
    }
    for (i = 1; i < n; i++) {
        int p0 = place[i], w0 = who[i];
        for (k = i; k > 0 && place[k - 1] > p0; k--) {
            place[k] = place[k - 1];
            who[k] = who[k - 1];
        }
        place[k] = p0;
        who[k] = w0;
    }
    for (i = 0; i < n && i < cap; i++) id[i] = who[i];
    return n < cap ? n : cap;
}

void race_grid_set(const int *id, int n) {
    int slots = 1 + ai_entries(), map[slots + 1], i;
    if (!g_active || n <= 0) return;
    for (i = 0; i <= slots; i++) map[i] = -1;
    for (i = 0; i < n; i++) {
        if (id[i] < 0) {
            map[0] = i;
            g_weekend.grid_slot = i;
        } else if (id[i] < ai_count()) {
            int v = ai_slot(id[i]);
            if (v > 0 && v < slots) map[v] = i;
            ai_set_grid_number(id[i], i + 1);
        }
    }
    ai_set_grid(map, slots);
    if (race_session_is_race() && !g_race_started &&
        (g_start_mode == START_FORMATION || g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING))
        ai_files_load(g_start_mode == START_FORMATION ? 1 : 2, formation_vf(), race_pit_vp(), g_weekend.grid_slot);
}

int race_player_status(int *why, float *finish_t) {
    if (why) *why = g_dnf_why;
    if (finish_t) *finish_t = g_finish_t;
    return g_active ? g_finish_status : 0;
}

/* A penalty given or taken off the player's car by the server (/addpenalty, /subpenalty: the game's penalty calls on
   the car's record, spec_multijoueur 4.3): type 0 stop/go of secs, 1 drive-through, 2 longest line; taken off, 3 every
   one. */
void race_net_penalty(int add, int type, int secs) {
    int k, i;
    if (!g_active || !g_session_count) return;
    if (add) {
        if (type >= PEN_STOP_GO && type <= PEN_LONGEST_LINE) give_penalty("", type, type == PEN_STOP_GO ? secs : 0, 0);
        return;
    }
    for (k = 0; k < g_pen_n;) {
        if (type == 3 || g_pen[k].type == type) {
            for (i = k; i < g_pen_n - 1; i++) g_pen[i] = g_pen[i + 1];
            g_pen_n--;
            pen_log("penalty removed by the administrator");
            if (type != 3) break;
        } else {
            k++;
        }
    }
    stopgo_line();
}

/* Laps added to or taken from the player's car (/changelaps, -10..10: the game's class 2 subtype 7). */
void race_net_laps(int delta) {
    if (!g_active || delta < -10 || delta > 10) return;
    g_lap += delta;
    if (g_lap < 0) g_lap = 0;
}

/* The session of that kind begun (a multiplayer client following the server's change, its "Next session" or a restart,
   class 3 subtypes 0 and 44: the game sends every machine back to its monitor and the session changes; the server's
   /restartwarmup): the session closed (results, replay) and that one started again from its beginning. 0 when the
   weekend has no such session. */
int race_goto_session(int kind) {
    int i;
    if (!g_active || g_rp_replay_mode || !g_session_count) return 0;
    for (i = 0; i < g_session_count && g_sessions[i].kind != kind; i++) {
    }
    if (i == g_session_count) return 0;
    sim_exclusive("multiplayer session");
    session_close();
    if (g_driving) {
        g_driving = 0;
        g_eye_valid = 0;
        g_view_valid = 0;
        sound_car_mode(SOUND_CAR_MONITOR);
    }
    g_exit_menu = 0;
    g_next_how = i == g_session ? 1 : 0;
    start_session(i);
    return 1;
}

/* The multiplayer's administrator (spec_multijoueur 4.3): /throwyellow, with Flag Rules 2 and a safety car
   (cautions_on) in a race under way, the full-course caution pending (its laps the number given when over 1);
   /clearyellow (laps -1) the caution's laps back to 2. 1 done. */
int race_net_throw_yellow(int laps) {
    if (!g_active || !race_session_is_race()) return 0;
    if (laps < 0) {
        if (g_yel == YEL_PENDING) g_yel_thrown = 2;
        else if (g_yel != YEL_NONE) g_yel_n = 2;
        return 1;
    }
    if (flag_rules() != 2 || !cautions_on() || !g_green || g_yel != YEL_NONE || g_checkered || ai_checkered()) return 0;
    caution_start();
    g_yel_thrown = laps > 1 ? laps : 0;
    return 1;
}

/* /racelength: the race's laps and minutes (0 none) for the weekend's race (its clients take them with the race
   control). */
void race_net_race_length(int laps, float minutes) {
    Session *r;
    if (!g_active || !g_session_count) return;
    r = &g_sessions[g_session_count - 1];
    if (r->kind != SES_RACE) return;
    r->laps = laps < 0 ? 0 : laps > 1500 ? 1500 : laps;
    r->seconds = minutes > 0 ? (minutes < 1440 ? minutes : 1440) * 60.0f : 0;
}

float race_net_race_minutes(void) {
    if (!g_active || !g_session_count || g_sessions[g_session_count - 1].kind != SES_RACE) return 0;
    return g_sessions[g_session_count - 1].seconds / 60.0f;
}

int race_start_begun(void) {
    return g_active && race_session_is_race() && g_race_started;
}
