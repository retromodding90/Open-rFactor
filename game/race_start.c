/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The start (spec_depart): the stalls and the crew shown, the grid's places, the start's lights and modes, the
   penalties, the classification and the overlays, the gaps, the formation lap, the reconnaissance, the cinema of the
   start and the start's step. */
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

/* The player's stall: the stall of its pit, pit 0's without one (the game's table bounds the index -1 to 0). */
int stall_pit(void) {
    return g_spawn_pit >= 0 ? g_spawn_pit : 0;
}

int g_green;
float g_green_time;
int g_start_mode;
float g_formation_t0;
float g_lights_t0 = -1.0f;
float g_green_at;
int g_left_slot;
/* The multiplayer (net.c, race_net_mode; spec_multijoueur 8.9): 0 offline, 1 the server (its steward decides the
   session, as offline), 2 a client (the steps the game runs only where the session is decided are the server's: its
   race control, g_nc, is applied at each step, net_follow). */

NetControl g_nc;
int g_nc_on;
float g_still_since = -1.0f, g_roll_green = -1.0f;
/* The formation's skip (spec_formation 3.8): the Space key seen (the steward's +228, kept until the session starts
   again), the skip's clock (+212: g_skip 0 none, 1 due at g_skip_at, 2 done) and the formation speed Vf (m/s). The
   reconnaissance laps (spec_formation 3.2; the start procedure's phases 0 and 1): 0 none, 1 waiting for their start
   (phase 0), 2 under way (phase 1), 3 over; their start and end clocks. */
int g_space, g_skip;
float g_skip_at, g_form_vf = 22.222221f;
int g_recon;
float g_recon_t0, g_recon_end;
static float g_test_skip = -1.0f; /* test word "skipform": Space that many s into the formation (2; "skipform=S"), -1 none */
int g_done;
float g_speeding;
Penalty g_pen[PEN_MAX];
int g_pen_n;
float g_fines; /* the fines of the session (score record +0xC4) */
/* The pit lane: may stop there (the pits open to the player at the entry), entered under green (no caution at the
   entry), stopped in it; and the score record's "in the queue at the last crossing". */
int g_pit_can_stop = 1, g_pit_green = 1, g_pit_stopped;
int g_pen_queued;
int g_pit_state;
float g_pit_request, g_pit_release, g_pit_fuel_t0, g_pit_fuel_from, g_pit_fuel_rate;
float g_pit_t0; /* service start, for "Pit Timer" */
char g_pit_timer_text[200]; /* the last "Pit Timer" text posted, for the journal's pitobj line */
int g_pit_mask, g_pit_repair, g_pit_service, g_pit_stopgo;
/* The service's repair as its crew shows it (the GT set's damage crew, crew_jobs.c): its time, the suspension's
   share */
float g_pit_repair_t, g_pit_repair_susp;
/* The player's service the AI took over at its stall (Toggle AI Control during it, ai_switch; ai_player_serving): the
   pit object's service goes on as it began (its times, its description, the crew), the AI holding the car on its jacks
   and filling its tank (ai.c); its end is the pit object's (pit_ai_object: service_done without the full model).
   g_pit_kept_t0: the start of a service so ended, whose AI stop is not taken again as a new one. */
int g_pit_kept;
float g_pit_kept_t0 = -1.0f;
int g_pit_repaired; /* the service's repair is on the car (service_repair: at its end, or when the AI took it) */
/* The car's AI approach flag (the AI object's 0x57A0, whoever drives: set by the lane's entry line outside the
   formation's phase; cleared by its exit line, event 5, the placements, and the AI's own stop at the stall): what the
   AI that takes the car in the lane goes by (ai_player_take). */
int g_pl_approach;
int g_pit_arrived; /* the stall's arrival test passed, the service waits for the car to stand */
/* The game's stop state 4 of a car placed in its garage, until it leaves the lane. */
int g_garage4;
/* The pit object's mark "in the lane" (+2032, spec_stands 14.1): set by the lane's entry and by the placement in the
   garage, cleared by the lane's exit and the placement on the grid. Apart from the vehicle's own "in the pits"
   (g_in_pits): the pit object's lane test clears the mark alone. g_pit_wp, g_pit_wp_at: the vehicle's waypoint as the
   game keeps it (searched again once the car's place has moved 0.25 m, or without one; a placement forgets it), and the
   place it was searched at. */
int g_pit_mark, g_pit_wp = -1;
float g_pit_wp_at[3];
/* The player's lane worker (spec_stands 8.4): side -1 none, 0 left, 1 right; state 0 hidden, 1 holding, 2 waving; the
   clock of his wave (s); his pose (turn as rows, place); the hint of the car's lane point. */
PitWorker g_worker = {-1, 0, -1, 0, {0, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 0, 0}};
/* The crew of the player's car as the stop's state moves it (spec_stands 8.3, 11.1), whoever drives the car: shown and
   put on the stall at the states 1 and 2, hidden at 0, left as it is at 3 and 4; at the service's start put again on
   the car, at the same offset R (0, 0.4, 2.1) from the car's point R and on the car's turn, until the next state that
   moves it. served: the crew stands on the car; car: its frame then (rows of the turn, the point R). crew_show: the
   change to the state 1 or 2, at once, as a request and the lane's entry can come in the same step as the service's
   start. */
/* t_show, t_app (the port's animated crew, crew.h: its call and the lollipop man's guide as the simulation takes them,
   so that its minimum stop, crew_min_stop, and its steps read the same clock): the step of its call (crew_show), the
   step the car's point R came within 30 m of the stall's mark in the state 2 (-1 not yet). called: the animated crew's
   stop is on (from its call to the state 0, or to the start of the next session: crew_session_start); the game's crew
   follows shown alone. ended: how that stop ended (crew.h CREW_ENDED_HIDDEN, CREW_ENDED_SESSION), for its men still
   out (capture_crew). */
PitCrewState g_crew = {0, 0, 0, 0, 0, -1.0f, {0}, -1.0f, -1.0f, {0}, -1.0f, 0};
int g_crew_kinds_said; /* the cars whose kind for the animated crew the journal gave this race load, the player's first */

/* A change of the stop's state to 1 or 2 shows the game's crew and poses it again on the stall, whether it was shown or
   not. For the port's animated crew a change from any other state (0, 3 or 4, g_crew.state still the state before the
   change) is a new call: its clock starts again (t_show), its men come out for this stop; 1 then 2 (the request, then
   the lane's entry) is the same call. The car handed to the AI during its service (ai_switch: the state 3, then 2, the
   AI's stop from now on) is the same call: its men, at the car, are not called out again from the garage; the service
   they were doing is over for them (crew.c, "A stop that ends early"). */
void crew_show(void) {
    if (!g_crew.shown || !g_crew.called || (g_crew.state != 1 && g_crew.state != 2 && !(g_crew.state == 3 && pl_ai()))) {
        g_crew.t_show = g_clock;
        g_crew.t_app = -1.0f;
    }
    g_crew.shown = 1;
    g_crew.called = 1;
    g_crew.served = 0;
    g_crew.ended = 0;
}

/* A placement writes the stop's state directly, without the game's change of state (the state 4 in its garage, the
   state 0 on the grid): the crew stays as it was, shown or hidden, on the stall or on the car. */
void crew_placed(void) {
    g_crew.state = stop_state();
    /* (a placement clears the car's AI approach flag) */
    g_pl_approach = 0;
}

/* The start of a session, a restarted race's included (Game::Restart -> DynMan::Restart: each car placed in its garage,
   its stop's state written 4 directly; the pit object is not made again in a single-player session). The game's crew
   keeps its rule (crew_placed: shown or hidden as it was). The port's animated crews (a port feature, crew.h) end their
   stops there: their men still out walk back to the garage (CrewView.ended CREW_ENDED_SESSION: capture_crew,
   capture_ai_crews; manual "Animated pit crew (a port feature)", "A stop that ends early"), the car's wheels whole (the
   placement repairs it), their next call the next change to the state 1 or 2 (crew_show). */
void crew_session_start(void) {
    g_crew.called = 0;
    g_crew.ended = CREW_ENDED_SESSION;
    g_crew.t0 = -1.0f;
    ai_crews_reset(1);
}

/* The jacks' calendar of the player's service (spec_ia_suspension 6): the tyre lines asked (bit l - PL_TIRES) and the
   end of the tyres' part of the service (their time and its random delay), s from its start. */
int g_pit_tire_lines;
float g_pit_tire_end, g_pit_lift[4];
float g_pit_fuel_to;
int g_ready_said;
float g_lap_fuel = -1.0f, g_fuel_per_lap;

/* rand / 32767 (gamerand.h). */
float frand(void) {
    return game_rand_u();
}

int flag_rules(void) {
    return (int)settings_value("Flag Rules", 2);
}

/* Rules of the series (spec_seances 2): the track's GDB, then the current season's block of the rFm, its
   DefaultScoring, its root; the game's default without any. scoring3 leaves DefaultScoring out (NumStartingLights,
   PitOrderByQualifying). */
float scoring(const char *key, float fallback) {
    float v = track_gdb_value(key, -1.0e30f);
    if (v > -1.0e29f) return v;
    return g_weekend.rfm ? rfm_rule(g_weekend.rfm, apps_season_name(), key, fallback, 0) : fallback;
}

static float scoring3(const char *key, float fallback) {
    float v = track_gdb_value(key, -1.0e30f);
    if (v > -1.0e29f) return v;
    return g_weekend.rfm ? rfm_rule(g_weekend.rfm, apps_season_name(), key, fallback, 1) : fallback;
}

/* Measured from the car's AIW point (the front of the body on the CG axis), as rFactor does. */
void slot_offset(const float pos[3], float yaw, SlotOffset *o) {
    float fx = -sim_sinf(yaw), fz = -sim_cosf(yaw), q[2], ref[3];
    float rx, ry, rz;
    phys_aiw_q(spin_front_z(0), q);
    ref[0] = g_pos[0] + q[0] * g_rot[0] + q[1] * g_rot[6];
    ref[1] = g_pos[2] + q[0] * g_rot[2] + q[1] * g_rot[8];
    ref[2] = g_pos[1] + q[0] * g_rot[1] + q[1] * g_rot[7];
    rx = ref[0] - pos[0];
    rz = ref[1] - pos[2];
    ry = ref[2] - pos[1];
    float cx = -g_rot[6], cz = -g_rot[8];
    float cl = sqrtf(cx * cx + cz * cz);
    o->dist = sqrtf(rx * rx + rz * rz);
    o->dist3 = sqrtf(rx * rx + ry * ry + rz * rz);
    o->along = rx * fx + rz * fz;
    o->across = fabsf(rx * fz - rz * fx);
    o->dot = cl > 1e-4f ? (cx * fx + cz * fz) / cl : 0;
}

static int grid_offset(SlotOffset *o) {
    float pos[3], yaw;
    if (!track_grid(g_weekend.grid_slot, pos, &yaw)) return 0;
    slot_offset(pos, yaw, o);
    return 1;
}

static int g_test_start = -1;

/* Emulator test only: force the start type (0 standing, 1 formation, 2 rolling, 4 fast rolling). */
void race_test_start(int mode) {
    g_test_start = mode;
}

void race_test_skip_formation(float after) {
    g_test_skip = after;
}

int start_mode(void) {
    int m = g_test_start >= 0 ? g_test_start : (int)settings_value("Formation Lap", START_DEFAULT);
    if (m == START_DEFAULT) {
        int force = (int)settings_value("Force Formation", 0);
        /* The rules' four levels (GDB, season, DefaultScoring, root); without the key the game starts standing. */
        m = (int)scoring("FormationAndStart", -1.0f);
        if (m < 0 || m > START_ROLLING) m = START_STANDING;
        if (m == START_STANDING && (force & 1)) m = START_FORMATION;
        else if (m == START_FORMATION && (force & 2)) m = START_STANDING;
        else if (m == START_ROLLING && (force & 8)) m = START_FAST_ROLLING;
    }
    return m < 0 || m > START_FAST_ROLLING ? START_STANDING : m;
}

/* The start location of a race (spec_nombre_adversaires 6.5): the key of its start type, StandingStartLoc,
   FormationStandingStartloc or RollingStartLoc (a fast rolling start too), from the GDB, then the rFm, 0 without. Not
   0, the field lines up on [ALTGRID] and the AI starts on that branch of the AIW (the pit lane). */
int start_loc(void) {
    static const char *const keys[3] = {"StandingStartLoc", "FormationStandingStartloc", "RollingStartLoc"};
    int type = g_start_mode == START_FORMATION ? 1 : g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING ? 2 : 0;
    return (int)scoring(keys[type], 0);
}

/* NumStartingLights (the three levels without DefaultScoring), 5 without, 1 to 6 (spec_seances 10). */
int lights_count(void) {
    int n = (int)scoring3("NumStartingLights", 5);
    return n < 1 ? 1 : n > 6 ? 6 : n;
}

int g_walk_cam; /* the steward's +229 (below, with phase 2) */

/* The placings of a race's phases 3 and 4 (spec_controle_ia 13.4): every car's starter started at once, the engine
   under its idle at its idle (the game's starter call with 1 for the AI's type: ai_engines_start; the player's own car,
   its ignition on, phys_engine_start). */
void phase_engines(void) {
    ai_engines_start();
    if (g_driving && !pl_ai()) phys_engine_start(1);
}

void start_lights(void) {
    /* The lights' phase (4) begins: the change of phase lowers the steward's +229, its first frame gives the starting
       view back (phase2_view from start_update). */
    g_walk_cam = 0;
    /* The launch (in the frame at 24 bits): the first light the clock's double + 3 as a float, the green (that + 2r) +
       5, r the shared table's next uniform. */
    if (g_net_mode == 2 && g_nc_on && g_nc.lights_t0 >= 0) {
        /* A client: the server's launch (its class 3 subtype 10, applied on every machine), on the common clock. */
        g_lights_t0 = g_nc.lights_t0;
        g_green_at = g_nc.green_at;
    } else {
        g_lights_t0 = CLK24(g_clock + 3.0f);
        g_green_at = (g_lights_t0 + 2.0f * frand()) + 5.0f;
    }
    phase_engines();
    /* Every car's lap now starts at the green, from timing sector 0 (spec_classement 3), the player's too. */
    ai_lights();
    g_cur_sector = 0;
}

/* ---------- The player's penalties, disqualifications and fines (spec_penalites 2) ---------- A list of six entries at
   most, oldest first: type, laps left to serve it (LapsToServePenalty when it comes, 3 without the key) and seconds.
   With AdditivePenalties, or six entries already, a new one goes into the first entry instead. Nothing is given to a
   car whose finish status is not 0. The AI is never penalised automatically (spec_drapeaux 3.8). */
int g_finish_status, g_dnf_why;
float g_finish_t;
int g_wheel_lost;
/* The clock when the player goes back to the monitor at once (-1 none): Vehicle Removal, the stop at the stall of a
   closed lane without No AI Control (the 5 s way back of a finished or disqualified player is race_auto_monitor's); the
   player's crossings after a timed race's end (spec_seances 3.4, 4.3). */
float g_monitor_at = -1.0f;
int g_after_end;

const char *pen_name(int type) {
    return type == PEN_STOP_GO ? "Stop/Go" : type == PEN_DRIVE_THROUGH ? "Drive Thru" : type == PEN_LONGEST_LINE ? "Longest Line" : "Error";
}

int pen_count(int type) {
    int k, n = 0;
    for (k = 0; k < g_pen_n; k++) n += g_pen[k].type == type;
    return n;
}

/* The results' Penalty stream: "<driver> <what>". */
void pen_log(const char *what) {
    char name[48], team[8], cls[8], text[256];
    apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
    snprintf(text, sizeof(text), "%s %s", name, what);
    results_stream("Penalty", g_clock, text);
}

/* A penalty received: the laps it takes away, then a new entry or the first one changed. */
static void pen_receive(int type, int secs, int laps_off) {
    char text[160];
    g_lap -= laps_off;
    if (g_pen_n > 0 && ((int)scoring("AdditivePenalties", 0) != 0 || g_pen_n >= PEN_MAX)) {
        Penalty *f = &g_pen[0];
        int add = secs >= 10 ? secs : 10;
        if (type == PEN_STOP_GO) {
            if (f->type == PEN_STOP_GO) {
                f->secs += add;
            } else {
                f->type = PEN_STOP_GO;
                f->secs = secs;
            }
        } else if (f->type != PEN_STOP_GO) {
            f->secs += add;
        } else {
            f->type = type;
            f->secs = add;
        }
    } else {
        Penalty *p = &g_pen[g_pen_n++];
        p->type = type;
        p->laps = (int)scoring("LapsToServePenalty", 3);
        p->secs = secs;
    }
    snprintf(text, sizeof(text), "received %s penalty, %ds, %dlaps. Result: penalties=%d, 1st=%s,%ds", pen_name(type), secs, laps_off, g_pen_n,
             pen_name(g_pen[0].type), g_pen[0].secs);
    pen_log(text);
    stopgo_line();
}

/* A penalty given: "Stop/Go Penalty: <why>" (Drive-Thru, Longest Line), then received. */
void give_penalty(const char *why, int type, int secs, int laps_off) {
    static const char *const pre[3] = {"Stop/Go Penalty:", "Drive-Thru Penalty:", "Longest Line Penalty:"};
    char text[128];
    if (g_finish_status != 0) return;
    /* The prefix and the reason through the dictionary (spec_langue 2.3). */
    snprintf(text, sizeof(text), "%s %s", type >= 0 && type <= 2 ? lang_tr(pre[type]) : "ERROR!", lang_tr(why));
    say(text);
    if (secs > 63) secs = 63; /* the event's six bits */
    pen_receive(type, secs, laps_off);
}

/* The first penalty of a type served: it leaves the list, the others move up. */
void pen_serve(int type) {
    char text[128];
    int k, i;
    for (k = 0; k < g_pen_n && g_pen[k].type != type; k++) {
    }
    if (k < g_pen_n) {
        for (i = k; i < g_pen_n - 1; i++) g_pen[i] = g_pen[i + 1];
        g_pen_n--;
    }
    snprintf(text, sizeof(text), "served 1st %s penalty, result: penalties=%d, 1st=%s,%ds", pen_name(type), g_pen_n, pen_name(g_pen[0].type),
             g_pen[0].secs);
    pen_log(text);
    stopgo_line();
}

/* The seconds of the first penalty of a type, 0 without one. */
int pen_first_secs(int type) {
    int k;
    for (k = 0; k < g_pen_n; k++)
        if (g_pen[k].type == type) return g_pen[k].secs;
    return 0;
}

/* "Warning: <why>", for a car still racing. */
void warn(const char *why) {
    char text[128];
    if (g_finish_status != 0) return;
    snprintf(text, sizeof(text), "%s %s", lang_tr("Warning:"), lang_tr(why));
    say(text);
}

/* The player's car done for the session: status 1 finished, 2 retired, 3 disqualified; text the message (0 none). */
void car_done(int status, const char *text) {
    g_finish_status = status;
    g_finish_t = g_finish_status == 1 && race_session_is_race() && g_green ? g_clock - g_green_time : 0;
    /* The game keeps the first failure it saw (spec_commissaire 2.1): a wheel torn off is the accident, then the car's
       first failure (engine 1, suspension 4, brakes 5: spec_annexes_physique 2.5, 2.9, 7.5), then the dry tank; a plain
       retirement has none ("DNF"). */
    g_dnf_why = g_finish_status != 2 ? 0 : g_wheel_lost ? 6 : phys_dnf_reason() ? phys_dnf_reason() : phys_fuel() <= 0.001f ? 9 : 0;
    g_done = 1;
    /* The car's end is not the session's (spec_seances 3.4): g_over is the session's (time over, phase 8). */
    g_pit_state = PIT_NONE;
    if (text) say(text);
    /* ArcadeSupport 1 (spec_petits_systemes 1): at the player's finish the hardware plugins are switched off, with the
       command's messages. */
    if (g_finish_status == 1 && g_arcade == 1 && !g_rp_replay_mode) {
        g_hw_plugins = 0;
        hud_message_remove(lang_tr("Hardware Plugins Enabled"));
        say(lang_tr("Hardware Plugins Disabled"));
    }
    /* No AI Control 0 (PLR, spec_controle_ia 2.6, 10.5): at the finish the AI takes the car over at once and the
       trackside cameras show it. The game changes only the car's type there (no reset of its AI): the placement's state
       0 becomes the race's 6, a state the AI kept stays (ai_player_take without reset). */
    if (g_finish_status == 1 && settings_value("No AI Control", 1.0f) < 0.5f && g_driving && !pl_ai() && !g_rp_replay_mode &&
        ai_player_take(g_pit_state, g_pl_approach, 0, g_clock, 0)) {
        ai_player_lap(g_lap, -1.0f);
        enter_trackside();
    }
    if ((g_finish_status == 1 || g_finish_status == 3) && settings_value("No AI Control", 1.0f) < 0.5f && g_driving && !g_rp_replay_mode)
        g_mon_t0 = g_clock;
}

void take_flag(const char *text) {
    car_done(strncmp(text, "Disq", 4) == 0 ? 3 : strncmp(text, "Retired", 7) == 0 ? 2 : 1, text);
}

/* The classification after the winner's flag (the HUD's module 18, posted when a car takes the flag in first place;
   spec_controle_ia 2.6). It lasts 60 s at most. If the leader still races at its start it first shows its title 2 s;
   then its rows are the cars with at least the leader's laps (taken once), and it holds 2 s on a page while the rows
   end a page of 6, are the whole field, or reach the player's row (that one only once, unless cars behind still race).
   It is over at its 60 s, or out of a hold once the leader has finished and the rows reach the player's place with the
   player finished, or with every car shown. Over, with No AI Control 0, the leader and the player finished: the
   player's car the AI's, the trackside cameras on the leader and the winner's banner (module 16) posted, which takes
   the channel; otherwise it ends. It runs as a module of the broadcast overlays (below): posted, and drawn off the
   screen as the game draws it. */
int g_cls_on, g_cls_state, g_cls_laps, g_cls_count, g_cls_mark, g_cls_seen, g_cls_banner, ov_after = -1;
static float g_cls_t, g_cls_title, g_cls_page;

static void classif_start(void) {
    g_cls_on = 1;
    g_cls_state = 0;
    g_cls_t = 60.0f;
    g_cls_title = g_cls_page = 0;
    g_cls_laps = g_cls_count = g_cls_mark = 0;
}

static void classif_step(float dt) {
    RaceStanding st[race_field_n()];
    int n, i, me = -1, done;
    if (!g_cls_on || !race_session_is_race()) return;
    n = race_standings(st, race_field_n());
    if (n <= 0) return;
    for (i = 0; i < n; i++) {
        if (st[i].ai < 0) me = i + 1;
    }
    if (g_cls_state == 0) {
        g_cls_state = 2;
        if (st[0].status == 0) {
            g_cls_state = 1;
            g_cls_title = 2.0f;
        }
    } else if (g_cls_state == 1) {
        if (g_cls_title <= 0) g_cls_state = 2;
    } else {
        int hold;
        if (g_cls_laps == 0) g_cls_laps = st[0].laps;
        for (i = 0, g_cls_count = 0; i < n; i++) g_cls_count += st[i].laps >= g_cls_laps;
        hold = (g_cls_count > 0 && g_cls_count % 6 == 0) || g_cls_count == n;
        if (me > 0 && g_cls_count == me && me != n) {
            hold = 1;
            if (g_cls_mark) {
                int k = me + 1;
                while (k < n && st[k - 1].status != 0) k++;
                if (k >= n) hold = 0;
            }
            g_cls_mark = 1;
        }
        if (hold) g_cls_page = 2.0f;
        done = g_cls_t <= 0 || (g_cls_page <= 0 && (g_cls_count == n || (st[0].status == 1 && me > 0 && g_cls_count >= me && g_finish_status != 0)));
        if (done) {
            if (settings_value("No AI Control", 1.0f) >= 0.5f || st[0].status != 1 || g_finish_status == 0) {
                g_cls_on = 0;
                return;
            }
            /* The winner's banner follows (module 16). */
            if (!g_cls_banner) {
                g_cls_banner = 1;
                g_cls_on = 0;
                ov_after = 16;
            }
            if (g_driving && !pl_ai() && !g_rp_replay_mode && ai_player_take(g_pit_state, g_pl_approach, 0, g_clock, 0)) ai_player_lap(g_lap, -1.0f);
            enter_trackside();
            g_drive_watch = st[0].ai;
            return;
        }
    }
    if (g_cls_t > 0) g_cls_t -= dt;
    if (g_cls_title > 0) g_cls_title -= dt;
    if (g_cls_page > 0) g_cls_page -= dt;
}

/* ---------- The broadcast overlays (Broadcast Overlay) ---------- The HUD's TV modules share one channel. Offline only
   three are ever posted: 12, the watched car against the car ahead or behind, at each of its laps n with n mod 5 = 1;
   18, the classification, at each lap n >= 2 of the car in first place with n mod 5 = 2, and at the winner's flag; 16,
   the winner's banner, at the end of a classification that hands the player's car to the AI. The others (0 "STARTING
   GRID", 1, 2) are posted by the cinematic scripts only (no installed content has them, INVENTAIRE 16), 6 and 7 ("JUMP
   START PENALTY") by nothing. A module is posted with Broadcast Overlay on, when it exists for the game mode (12, 16
   and 18 in modes 2 to 5, Settings Type; none of them in a test day), out of a replay, and when the module on show is
   not of an equal or higher priority (16: 52, 18: 51, 12: 49), the same module starting again. It runs 0.5 s after its
   posting, then each frame until it ends, the next one 0.5 s later. In this version its texts are placed off the screen
   (the game takes the 1024 x 768 positions for fractions of the target) and its background has no height (background
   1): the game shows nothing of them, and neither does the port; what they do besides (the classification's end) is
   kept. Module 12 lasts 4 s, module 16 up to 20 s while the watched car is the winner. */
static int g_ov_cur = -1;
static float g_ov_wait, g_ov_t;
static int g_ov_laps[GAME_FIELD_MAX], g_ov_known;

void ov_reset(void) {
    g_ov_cur = -1;
    g_ov_wait = 0;
    ov_after = -1;
    g_ov_known = 0;
}

static int ov_prio(int id) {
    return id == 0 ? 100 : id == 16 ? 52 : id == 18 ? 51 : id == 12 || id == 2 ? 49 : 50;
}

/* The modules the game makes for a mode: 1 in modes 1 to 5, 0, 12, 16, 18 in modes 2 to 5, 2 in 3 to 5. */
static int ov_exists(int id, int mode) {
    if (mode < 1 || mode > 5) return 0;
    if (id == 1) return 1;
    if (id == 2) return mode >= 3;
    return mode >= 2;
}

/* at_once: the cinematic scripts' posting, started in the same frame (the posting's third argument). Durations: 12 4 s,
   16 20 s at most, 1 4 s (its "next" starts it again), 2 10 s; 0 never ends by itself (only the channel's emptying,
   spec_mods_seuls 7). */
static void ov_post_ex(int id, int at_once) {
    int mode = (int)settings_value("Settings Type", 2);
    if (settings_value("Broadcast Overlay", 1) == 0 || !ov_exists(id, mode) || g_rp_replay_mode) return;
    if (g_ov_cur >= 0 && g_ov_cur != id && ov_prio(g_ov_cur) >= ov_prio(id)) return;
    g_ov_cur = id;
    g_ov_wait = at_once ? 0.0f : 0.5f;
    g_ov_t = id == 12 || id == 1 ? 4.0f : id == 16 ? 20.0f : id == 2 ? 10.0f : id == 0 ? 3.0e38f : 0;
    if (id == 18) classif_start();
}

void ov_post(int id) {
    ov_post_ex(id, 0);
}

/* The channel emptied at once (no wait set). */
static void ov_clear(void) {
    g_ov_cur = -1;
}

/* The module on show moves to its next element: module 1 starts its 4 s again; the others' elements are their texts,
   off the screen. */
static void ov_next(void) {
    if (g_ov_cur == 1) g_ov_t = 4.0f;
}

int race_tv_band(void) {
    return g_active && g_ov_cur == 0 && g_ov_wait <= 0;
}

/* ---------- The kiosk's session (spec_petits_systemes 9) ---------- Without the local player's car (race_set_no_player
   before the load); at its first frame the channel's module 1 asked for (posted by the channel's frame), the black bars
   of the camera manager closing over 3 s on the monitor's picture; at the way back, opening in 0.1 s. The bars: 0 open
   .. 1 closed, moving at their rate on the frame's real time. */
float g_mon_lb, g_mon_lb_to, g_mon_lb_rate;
static uint64_t g_mon_lb_us;

void race_set_no_player(int on) {
    g_no_player = on != 0;
    ai_set_no_player(on);
}

int race_no_player(void) {
    return g_no_player;
}

void race_kiosk_begin(void) {
    ov_post(1);
    g_mon_lb = 0;
    g_mon_lb_to = 1.0f;
    g_mon_lb_rate = 1.0f / 3.0f;
    g_mon_lb_us = 0;
}

void race_kiosk_end(void) {
    g_mon_lb_to = 0;
    g_mon_lb_rate = 1.0f / 0.1f;
}

/* The automatic return of No AI Control 0 in a session without the player's car: the game reads the finish of its
   "player's vehicle" pointer, which DynMan::Init sets to the first slot of control type 0 and, finding none, to slot 0:
   the first car drawn, whose slot is 0 there (H). With the TV channel empty. */
int race_kiosk_field_done(void) {
    int st;
    if (!g_active || !g_no_player || settings_value("No AI Control", 1) != 0 || g_ov_cur >= 0 || ai_count() <= 0) return 0;
    st = race_session_is_race() ? ai_finish_status(0) : ai_session_done(0);
    return st == 1 || st == 3;
}

float race_monitor_letterbox(void) {
    uint64_t now = thread_now_us();
    float dt = g_mon_lb_us && now > g_mon_lb_us ? (float)((double)(now - g_mon_lb_us) * 1e-6) : 0;
    g_mon_lb_us = now;
    if (g_mon_lb < g_mon_lb_to) {
        g_mon_lb += g_mon_lb_rate * dt;
        if (g_mon_lb > g_mon_lb_to) g_mon_lb = g_mon_lb_to;
    } else if (g_mon_lb > g_mon_lb_to) {
        g_mon_lb -= g_mon_lb_rate * dt;
        if (g_mon_lb < g_mon_lb_to) g_mon_lb = g_mon_lb_to;
    }
    return g_active ? g_mon_lb : 0;
}

/* ---------- The HUD's gaps between two cars (spec_classement 6) ---------- Each car keeps the timing of its lap in
   progress and of the one before (the game keeps every lap, +15760): the clock its lap began and its two splits from
   the line. */
typedef struct GapRec {
    int lap;          /* the laps completed when that lap began, -1 none */
    float t0, s1, s2; /* its start (clock), sector 1 and 2 splits from it, 0 not yet */
} GapRec;
static GapRec g_gap_rec[GAME_FIELD_MAX][2];
static int g_gap_known;

void gap_reset(void) {
    g_gap_known = 0;
}

/* A car's timing now: laps, lap start, splits; ai -1 the player. */
static void gap_timing(int ai, int *laps, float *t0, float *s1, float *s2, int *tsec) {
    AiScore sc;
    if (ai < 0) {
        player_score(&sc);
        *laps = g_lap;
        *t0 = g_lap_start;
        *s1 = g_split_now[1];
        *s2 = g_split_now[2];
    } else {
        AiDash ad;
        float now[2] = {0, 0}, prev = 0;
        ai_dash(ai, &ad);
        ai_score(ai, &sc);
        ai_lap_splits(ai, now, &prev);
        *laps = ad.laps;
        *t0 = ad.lap_start;
        *s1 = now[0];
        *s2 = now[1];
    }
    *tsec = sc.tsec;
}

/* Every frame of a race: the records of each car (its lap in progress, the one before when it completes it). */
void gap_poll(void) {
    int n = race_field_n(), i;
    if (!race_session_is_race()) return;
    for (i = 0; i < n && i < GAME_FIELD_MAX; i++) {
        int ai = i - 1, laps, tsec;
        float t0, s1, s2;
        GapRec *r = g_gap_rec[i];
        if (ai >= 0 && !ai_present(ai)) continue;
        gap_timing(ai, &laps, &t0, &s1, &s2, &tsec);
        if (!g_gap_known) r[0].lap = r[1].lap = -1;
        if (r[0].lap != laps) {
            r[1] = r[0];
            r[0].lap = laps;
            r[0].s1 = r[0].s2 = 0;
        }
        r[0].t0 = t0 > 0 ? t0 : 0;
        if (tsec >= 1) r[0].s1 = s1;
        if (tsec >= 2) r[0].s2 = s2;
    }
    g_gap_known = 1;
}

static const GapRec *gap_rec(int ai, int lap) {
    int k = ai + 1, j;
    if (k < 0 || k >= GAME_FIELD_MAX || !g_gap_known) return 0;
    for (j = 0; j < 2; j++) {
        if (g_gap_rec[k][j].lap == lap) return &g_gap_rec[k][j];
    }
    return 0;
}

/* The reference time at a car's place: the AIW's reference times of its waypoint and the next and previous ones, a lap
   off across the line by its timing sector, along the chord. */
static float gap_ref(int ai, int tsec) {
    AiTrackHere o;
    float pos[3];
    if (ai < 0) player_place(pos);
    else ai_point(ai, pos);
    return ai_track_here(pos, tsec, &o) ? o.ref_t : -1.0f;
}

/* The gap from car a (ahead) to car b: a car on lap 0 whose lap is not open counts as lap -1. On the same lap, the
   difference of their reference times; with Realtime Splits off, the difference of their crossings of the timing point
   b last crossed on that lap (its line, sector 1 or 2), or of their race times once b has the flag on a lap a has no
   record of. One lap more for a, and b ahead of it on the track: the reference lap less the difference. Otherwise whole
   laps (one less when a is behind b on the track). 1 with *secs or *laps, 0 when the game has no gap. */
int race_hud_gap(int a, int b, float *secs, int *laps) {
    AiScore sa, sb;
    int la, lb, ta, tb, fb = 0;
    float ra, rb, total_a = 0, total_b = 0;
    RaceStanding st[race_field_n()];
    int n, i;
    *secs = 0;
    *laps = 0;
    if (!g_active || a == b) return 0;
    if (a < 0) player_score(&sa);
    else ai_score(a, &sa);
    if (b < 0) player_score(&sb);
    else ai_score(b, &sb);
    n = race_standings(st, race_field_n());
    la = lb = 0;
    for (i = 0; i < n; i++) {
        if (st[i].ai == a) {
            la = st[i].laps;
            total_a = st[i].finish_t;
        }
        if (st[i].ai == b) {
            lb = st[i].laps;
            fb = st[i].status;
            total_b = st[i].finish_t;
        }
    }
    if (la == 0 && sa.mark == 0) la = -1;
    if (lb == 0 && sb.mark == 0) lb = -1;
    ta = sa.tsec;
    tb = sb.tsec;
    ra = gap_ref(a, ta);
    rb = gap_ref(b, tb);
    if (la == lb || (la == lb + 1 && ra < rb)) {
        const GapRec *pa, *pb;
        *secs = la == lb ? ra - rb : ai_ref_lap() - rb + ra;
        if (settings_value("Realtime Splits", 1) != 0) return 1;
        pa = gap_rec(a, lb);
        pb = gap_rec(b, lb);
        if (lb >= 0 && pa && pb) {
            float xa = tb == 1 ? pa->s1 : tb == 2 ? pa->s2 : 0, xb = tb == 1 ? pb->s1 : tb == 2 ? pb->s2 : 0;
            if (pa->t0 > 0 && pb->t0 > 0 && (tb == 0 || (xa > 0 && xb > 0))) {
                *secs = pa->t0 + xa - pb->t0 - xb;
                return 1;
            }
            return 0;
        }
        if (fb == 1 && !pb) {
            *secs = total_a - total_b;
            return 1;
        }
        return 0;
    }
    if (la <= lb) return 0;
    *laps = ra < rb ? la - lb - 1 : la - lb;
    return 1;
}

/* The laps the cars complete (at each one), the session's races. */
void ov_laps(void) {
    RaceStanding st[race_field_n()];
    int n, i, watched = g_follow_ai;
    if (!race_session_is_race()) return;
    n = race_standings(st, race_field_n());
    for (i = 0; i < n; i++) {
        int key = st[i].ai < 0 ? 0 : 1 + st[i].ai;
        if (key >= GAME_FIELD_MAX) continue;
        if (g_ov_known && st[i].laps > g_ov_laps[key]) {
            int laps = st[i].laps;
            if (st[i].ai == watched && laps % 5 == 1) ov_post(12);
            if (i == 0 && laps >= 2 && (laps + 3) % 5 == 0) ov_post(18);
        }
        g_ov_laps[key] = st[i].laps;
    }
    g_ov_known = 1;
}

void ov_step(float dt) {
    if (g_ov_cur < 0) return;
    if (g_ov_wait > 0) {
        g_ov_wait -= dt;
        return;
    }
    if (g_ov_cur == 18) {
        classif_step(dt);
        if (!g_cls_on) {
            g_ov_cur = -1;
            g_ov_wait = 0.5f;
        }
        if (ov_after >= 0) {
            int id = ov_after;
            ov_after = -1;
            ov_post(id);
        }
        return;
    }
    g_ov_t -= dt;
    if (g_ov_cur == 16) {
        /* While the watched car is the winner (finished, first). */
        RaceStanding st[race_field_n()];
        int n = race_standings(st, race_field_n());
        if (n <= 0 || st[0].ai != g_follow_ai || st[0].status != 1) g_ov_t = -1.0f;
    }
    if (g_ov_t <= 0) {
        g_ov_cur = -1;
        g_ov_wait = 0.5f;
    }
}

/* The black bars of the way back to the monitor (No AI Control 0): 0 open .. 1 closed (10 % of the height each). */
float race_letterbox(void) {
    float f;
    if (!g_active || !g_driving || g_mon_t0 < 0) return 0;
    f = CLK24(g_clock - g_mon_t0) / 0.5f;
    return f < 0 ? 0 : f > 1.0f ? 1.0f : f;
}

/* 1 once, when the way back to the monitor is due (main.c then leaves the car, as Exit To Monitor). */
int race_auto_monitor(void) {
    if (!g_active || !g_driving || g_mon_t0 < 0 || g_clock < g_mon_t0 + 5.0f) return 0;
    g_mon_t0 = -1.0f;
    ai_note("aitoggle: No AI Control 0, back to the monitor 5 s after the finish");
    return 1;
}

/* "Disqualified: <why> (-D credits)": finish status 3, out of its caution queue. The career is debited at once: Money
   += round(-FineMoneyMult x 2 % of max(money ; 5000)); D is what it took, written by the game's separators. */
void disqualify(const char *why) {
    disqualify_said(lang_tr(why));
}

/* The same with its reason already in the player's language (a port's text). */
void disqualify_said(const char *reason) {
    char amount[24], text[200];
    int money = apps_career_money();
    if (g_finish_status == 3) return;
    apps_money_text(apps_career_debit(0.02f * (float)(money > 5000 ? money : 5000)), amount, sizeof(amount));
    /* "Disqualified:" and "credits" through the dictionary. */
    snprintf(text, sizeof(text), "%s %s (-%s %s)", lang_tr("Disqualified:"), reason, amount, lang_tr("credits"));
    /* Status 3 given here: the translated text no longer tells it (take_flag reads the English prefix). */
    car_done(3, text);
    ai_player_queue_leave();
}

/* "Fined D Credits: <why>" ("%s %s %s %s": "Fined", D, "Credits:", the reason), for a car still racing: the career
   debited at once, D what it took; nothing without a debit; the session's fines add up D. */
void fine(const char *why, float credits) {
    char amount[24], text[160];
    int d;
    if (g_finish_status != 0) return;
    d = apps_career_debit(credits);
    if (d <= 0) return;
    apps_money_text(d, amount, sizeof(amount));
    /* "Fined", "Credits:" and the reason through the dictionary. */
    snprintf(text, sizeof(text), "%s %s %s %s", lang_tr("Fined"), amount, lang_tr("Credits:"), lang_tr(why));
    say(text);
    g_fines += (float)d;
}

/* At 53 bits, as the game's world pass runs them (spec_multicorps 23): the player's car's removal. Evaluated so on the
   PC (simeval.h, PORT_AI_FLOAT_EVAL), until simeval_end.h; the rest of this file as the game's frame, at Direct3D's 24
   bits (in float). */
#include "simeval.h"
/* Vehicle Removal (PLR "Vehicle Removal", 30 s; spec_replacements 3) for the player's car, at each CrashRecovery check,
   whatever its bits. Measured while the car races (finish status 0) under 2 m/s: from a point it left by more than 1 +
   0.08 VR m on its wheels (up axis 0.5 or more), the time it stays there, as long as No AI Control is 0, its engine is
   stopped or a wheel is gone, the green has been given, it is not in its pit service and not within 2 m of its garage.
   Past VR seconds the car is out (mechanical state 2, engine smoke out) when it stands within 7 m of the road's edge or
   on a side whose collision width is not wider than the road. Near or not, the game sets the player's interface state 2
   ("leave the track", spec_replacements 8.2): the player goes back to the monitor, retired in a race after the green,
   the car reloaded in its garage. With No AI Control (1 by default) none of this applies to the player. */
void player_removal(void) {
    float vr = settings_value("Vehicle Removal", 30.0f), v = phys_speed(), cg[3], d[3], r2, susp;
    float t = g_crash.rm_t;
    int k, wing;
    g_crash.rm_t = 0;
    if (!g_driving || v * v > 4.0f || g_finish_status != 0) return;
    player_place(cg);
    for (k = 0; k < 3; k++) d[k] = cg[k] - g_crash.rm_ref[k];
    r2 = (1.0f + 0.08f * vr) * (1.0f + 0.08f * vr);
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > r2 && g_rot[4] >= 0.5f) {
        memcpy(g_crash.rm_ref, cg, sizeof(cg));
        return;
    }
    if (settings_value("No AI Control", 1) > 0.5f) return;
    if (phys_damage_state(&wing, &susp) == 0 && phys_rpm() > 0.1f) return;
    if (!g_green || g_pit_state == PIT_SERVICE) return;
    {
        float gpos[3], gyaw = 0, rp[3];
        int pit = g_spawn_pit >= 0 ? g_spawn_pit : 0, spot = g_spawn_pit >= 0 ? g_spawn_spot : 0;
        if (track_garage(pit, spot, gpos, &gyaw)) {
            phys_ref_point(spin_front_z(0), rp);
            for (k = 0; k < 3; k++) d[k] = rp[k] - gpos[k];
            if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 4.0f) return;
        }
        g_crash.rm_t = t + 0.125f;
        if (!(g_crash.rm_t > vr)) return;
        /* Near the track the car is out (mechanical state 2); near or not, the player's interface state goes to 2
           ("leave the track", spec_replacements 8.2): back to the monitor at the next frame, retired in a race after
           the green, the car reloaded in its garage (race_stop_drive). */
        if (ai_removal_near_track(cg)) phys_vehicle_removed();
        if (g_monitor_at < 0) g_monitor_at = g_clock;
        {
            float from[3];
            memcpy(from, g_pos, sizeof(from));
            ai_reloc_note(-1, "removal", from, g_pos, "Vehicle Removal: back to the monitor");
        }
        (void)gyaw;
    }
}
#include "simeval_end.h"

void go_green(void) {
    SlotOffset o;
    /* The rolling start's green judges the player in its file first (phase 3: m = 1). */
    if (race_session_is_race() && (g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING) && g_driving) queue_green();
    g_green = 1;
    g_green_time = g_clock;
    g_lights_t0 = -1.0f;
    if (!race_session_is_race()) return;
    g_lap_start = g_clock;
    g_s1_seen = 0;
    /* "Green Flag!" and the spotter's GreenFlag for a rolling start only: a standing start's green is the lights going
       out, which neither says nor asks anything, whatever the view (spec_seances 3.2, spec_son 20.2); the skip's
       prompt taken off (phase 3). */
    if (g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING) {
        hud_message_remove(lang_tr("Press SPACE To Skip Formation Lap"));
        sound_commentary("GreenFlag", 0, 0, 0);
        say(lang_tr("Green Flag!"));
    }
    /* False start, judged at the green on standing starts (spec_penalites 4): in its slot when stopped (0.5 m/s),
       within 2.5 m, at most 1.75 m ahead (no bound behind) and heading within acos 0.75; a car in the pit lane is
       always right. Otherwise a drive-through within 7.5 m, a 10 s stop/go within 15 m, else disqualified. */
    if ((g_start_mode == START_STANDING || g_start_mode == START_FORMATION) && g_driving && !g_in_pits && grid_offset(&o)) {
        int ok = phys_speed() <= 0.5f && o.dist3 <= 2.5f && o.along <= 1.75f && o.dot >= 0.75f;
        if (!ok && flag_rules() != 0) {
            if (o.dist3 <= 7.5f) give_penalty("False Start", PEN_DRIVE_THROUGH, 0, 0);
            else if (o.dist3 <= 15.0f) give_penalty("False Start", PEN_STOP_GO, 10, 0);
            else disqualify("False Start");
        }
    }
}

/* The grid's alignment in the formation (with the message): "Not Lined Up Properly" (level 2) while the player is
   within 20 m of the slot and not in it (stopped under 1 m/s, within 2 m, at most 1.375 m ahead, heading within acos
   0.85), taken off once in it. */
static int lined_up(int say_it) {
    SlotOffset o;
    int ok;
    if (g_in_pits) return 1;
    if (!grid_offset(&o)) return 0;
    ok = phys_speed() <= 1.0f && o.dist3 <= 2.0f && o.along <= 1.375f && o.dot >= 0.85f;
    if (say_it) {
        if (ok) hud_message_remove(lang_tr("Not Lined Up Properly"));
        else if (o.dist3 < 20.0f) hud_message(lang_tr("Not Lined Up Properly"), 2);
    }
    return ok;
}

/* The player back on their grid slot, stopped. */
static void player_to_slot(void) {
    float pos[3], yaw = 0, from[3];
    if (!track_grid(g_weekend.grid_slot, pos, &yaw)) return;
    memcpy(from, g_pos, sizeof(from));
    phys_place_aiw(pos, yaw, spin_front_z(0));
    phys_halt();
    crash_reset();
    /* Put back on its slot in the formation or the race, the engine starts at once (spec_freins_moteur 2.6). */
    phys_engine_start(1);
    refresh_pose();
    g_eye_valid = 0;
    ai_reloc_note(-1, "grid-slot", from, g_pos, 0);
}

/* The lights launch after a formation (then the phase 4's placing): every AI car not lined up goes onto its slot, the
   player's too (a player at the monitor is not put on a slot). */
void form_lights(void) {
    {
        /* Test log: when the lights come and how the field stood then (the AI cars, the player's under the AI apart). */
        char line[200];
        int n = 0, mis = 0, moving = 0;
        ai_form_alignment(&n, &mis, &moving);
        snprintf(line, sizeof(line), "formation: the lights at t %.2f s, %.2f s into the formation, %d of %d AI cars not lined up (%d moving)%s",
                 g_clock, g_clock - g_formation_t0, mis, n, moving, g_space ? ", Space" : "");
        ai_note(line);
    }
    /* The player's car the AI drives is placed with the AI's cars (its copy, ai_form_teleport), the player's here. */
    ai_form_teleport();
    if (g_driving && pl_ai()) refresh_pose();
    else if (g_driving && !lined_up(0)) player_to_slot();
    g_still_since = -1.0f;
    start_lights();
}
static void skip_rolling(void) {
    float tp[3], ty, pp[3], py = 0;
    if (!track_teleport(0, tp, &ty) || (tp[0] == 0 && tp[1] == 0 && tp[2] == 0)) return;
    if (g_driving && !pl_ai() && g_ai_due < 0) {
        ai_switch();
        if (pl_ai()) g_ai_due = g_clock + 3.0f;
    }
    if (!ai_form_skip(0.75f * g_form_vf, 1 + ai_count(), g_clock, pp, &py)) return;
    if (g_driving && !pl_ai() && (pp[0] != 0 || pp[1] != 0 || pp[2] != 0)) {
        float ang[3] = {0, py, 0}, org[3], from[3];
        memcpy(from, g_pos, sizeof(from));
        phys_origin_for(spin_front_z(0), pp, ang, org);
        phys_recover(org, ang);
        phys_set_forward_speed(0.75f * g_form_vf);
        refresh_pose();
        g_eye_valid = 0;
        ai_reloc_note(-1, "skip-formation", from, g_pos, 0);
    }
    g_cur_sector = 2;
}

/* The formation's skip (spec_formation 3.8; phase 3): while no skip is due and neither the lights nor the green are
   set, the Space key (or, for the fast rolling start, 1.5 s into the formation) asks for it, otherwise "Press SPACE To
   Skip Formation Lap" is posted again (level 3). Before a standing start the lights launch at once; a rolling start
   shows "Skipping Formation Lap ..." for 3 s, then skips (skip_rolling). */
static void skip_step(void) {
    int rolling = g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING;
    if (g_green || !g_race_started || g_start_mode == START_STANDING || g_recon == 1 || g_recon == 2) return;
    if (g_test_skip >= 0 && g_driving && g_clock >= g_formation_t0 + g_test_skip) {
        g_test_skip = -1.0f;
        g_space = 1;
    }
    if (g_skip == 0 && g_lights_t0 < 0 && g_roll_green < 0) {
        if (g_space || (g_start_mode == START_FAST_ROLLING && g_clock > g_formation_t0 + 1.5f)) {
            hud_message_remove(lang_tr("Press SPACE To Skip Formation Lap"));
            hud_message_remove(lang_tr("Beginning Formation Lap"));
            if (!rolling) {
                form_lights();
            } else {
                g_skip = 1;
                g_skip_at = g_clock + 3.0f;
            }
        } else {
            hud_message(lang_tr("Press SPACE To Skip Formation Lap"), 3);
        }
    }
    if (g_skip == 1) {
        if (g_clock <= g_skip_at) {
            hud_message(lang_tr("Skipping Formation Lap ..."), 3);
        } else {
            hud_message_remove(lang_tr("Skipping Formation Lap ..."));
            g_skip = 2;
            skip_rolling();
        }
    }
}

/* The race's run-up to the green.
   Formation then standing start: from 20 s after the formation began, the lights launch once the whole
   field is lined up, or once at most a quarter of it is not and none of those moves for more than 10 s;
   every car not lined up, the player included, is then put on its slot.
   Rolling start: the green falls 1 s after the AI says the field is ready (leader gone, head of the files
   in the last quarter past the pole's rolling position + D, files settled). */
/* The reconnaissance laps' options (PLR): Recon Pit Open and Recon Pit Closed, seconds, 300 and 150, 30 to 900. */
float recon_option(const char *key, float def) {
    float v = settings_value(key, def);
    return v < 30.0f ? 30.0f : v > 900.0f ? 900.0f : v;
}

/* "<prefix>mm:ss" of the reconnaissance timer: the time t + 1, the previous second's text taken off. */
char g_recon_text[64];
static void recon_say(float t, const char *prefix) {
    char text[64];
    float v = t + 1.0f;
    int m = (int)(v / 60.0f), s = (int)(v - (float)m * 60.0f);
    snprintf(text, sizeof(text), "%s%02d:%02d", prefix, m, s);
    if (g_recon_text[0] && strcmp(text, g_recon_text) != 0) hud_message_remove(g_recon_text);
    str_copy(g_recon_text, sizeof(g_recon_text), text);
    hud_message(text, 3);
}

static void recon_clear(void) {
    if (g_recon_text[0]) hud_message_remove(g_recon_text);
    g_recon_text[0] = 0;
}
static void recon_step(void) {
    float shut, left;
    if (g_recon != 1 && g_recon != 2) return;
    if (g_recon == 1) {
        if (g_clock < g_recon_t0) return;
        g_recon = 2;
        ai_note("recon: the pit exit opens");
    }
    left = g_recon_end - g_clock;
    /* 15 s before the end, without the walkthrough, the hostesses go (spec_mods_seuls 8). */
    if (left < 15.0f && !walkthrough()) girls_remove();
    if (left <= 0) {
        recon_clear();
        g_recon = 3;
        ai_note("recon: over, the start procedure");
        race_procedure_begin();
        return;
    }
    shut = recon_option("Recon Pit Open", 300.0f) + g_recon_t0 - g_clock;
    if (settings_value("Recon Timer", 1.0f) < 0.5f) return;
    if (shut >= 0) {
        recon_say(shut, lang_tr("Time until pit closes: "));
    } else {
        if (shut > -0.5f) recon_clear();
        recon_say(left, "");
    }
}

/* ---------- The steward's phase 2: the pre-race presentation (spec_mods_seuls 5 to 8) ---------- A race with Grid
   Walkthrough (by game mode; QUICK 1 in the installed profile) goes through phase 2 before its formation or lights,
   script or not: the view on the track's cameras at its first frame; the track's .cin event PreRacePresentation started
   and played; its end when the script does not play and 4 s (formation, rolling) or 1.5 s (standing) have gone, or on
   Space once the script has played 1 s, or at 300 s; once the script does not play and 3 s (1.5 s) have gone, the
   script stopped and, the player in the car on the track's cameras, the starting view given back (once: the steward's
   +229, g_walk_cam). Every change of phase lowers that byte again (the steward's +229) and the frames of the formation
   (phase 3) and of the lights (phase 4) call phase2_view: at their first frame the starting view comes back whatever
   phase 2 did. A standing start reaches phase 2's end first (1.5 s): the view comes back as the lights' phase begins, 3
   s before the first light. The grid hostesses stand from the race's start (walkthrough or reconnaissance laps) until
   the formation or the lights. */
char g_cin_gdb[PATH_CAP], g_cin_veh[PATH_CAP];
int g_walk_on, g_walk_cam, g_girls_on;
float g_walk_t0, g_walk_end, g_cin_dt;
static int g_cin_key[GAME_SLOTS], g_cin_place[GAME_SLOTS], g_cin_n; /* the cars (0 the player, 1 + AI), their places */
/* Port tool ("prof cinema:"): phase 2's frames and their time (script and walk), the hostesses' placing. */
static uint64_t g_cin_us, g_cin_place_us;
static unsigned g_cin_frames;

void race_cinema_prof_line(char *out, size_t cap, int frames) {
    (void)frames;
    snprintf(out, cap, "prof cinema: %u frames of phase 2, %.3f ms each (script and walk), hostesses placed in %.2f ms, script state %d", g_cin_frames,
             g_cin_frames ? (double)g_cin_us / 1000.0 / (double)g_cin_frames : 0.0, (double)g_cin_place_us / 1000.0, cinema_state());
    g_cin_frames = 0;
    g_cin_us = 0;
}

int walkthrough(void) {
    return race_session_is_race() && settings_value("Grid Walkthrough", 1.0f) != 0;
}

/* The cars in the game's vehicle order (the player's first here) and their places now. */
static void cin_cars(void) {
    RaceStanding st[race_field_n()];
    int n = race_standings(st, race_field_n()), i, a;
    g_cin_n = 0;
    g_cin_key[g_cin_n++] = 0;
    for (a = 0; a < ai_count() && g_cin_n < GAME_SLOTS; a++) {
        if (ai_present(a)) g_cin_key[g_cin_n++] = 1 + a;
    }
    for (i = 0; i < GAME_SLOTS; i++) g_cin_place[i] = 0;
    for (i = 0; i < n; i++) {
        int key = st[i].ai < 0 ? 0 : 1 + st[i].ai;
        if (key < GAME_SLOTS) g_cin_place[key] = i + 1;
    }
}

/* Camera handles: a track camera 1 + its index, a vehicle camera 0x1000 + CAM_*, an onboard 0x2000 + its index. */
#define CINH_VEH 0x1000
#define CINH_ONB 0x2000

static int cin_cam_find(const char *name) {
    static const char *const fixed[4] = {"COCKPIT", "TVCOCKPIT", "NOSECAM", "SWINGMAN"};
    static const int cams[4] = {CAM_COCKPIT, CAM_TV_COCKPIT, CAM_NOSE, CAM_SWINGMAN};
    int i;
    for (i = 0; i < 4; i++) {
        if (strcasecmp(name, fixed[i]) == 0) return CINH_VEH + cams[i];
    }
    for (i = 0; i < onboard_count(); i++) {
        const LocalCam *c = onboard_cam(i);
        if (c && strcasecmp(name, c->name) == 0) return CINH_ONB + i;
    }
    for (i = 0; i < g_tcam_count; i++) {
        if (strcasecmp(name, g_tcam[i].name) == 0) return 1 + i;
    }
    return 0;
}

static int cin_cam_player(void) {
    int v = (int)settings_value("Starting View", 1);
    return CINH_VEH + (v == 1 ? CAM_COCKPIT : v == 2 ? CAM_NOSE : v == 3 ? CAM_SWINGMAN : CAM_TV_COCKPIT);
}

static int cin_cam_current(void) {
    float e[3], l[2], f, c[2], lod;
    if (cinema_walk_view(e, l, &f, c, &lod)) return CINEMA_WALK_CAM;
    if (g_camera == CAM_TRACKSIDE && g_tcam_count > 0) return 1 + (g_tcam_cur >= 0 ? g_tcam_cur : 0);
    if (g_camera == CAM_ONBOARD) return CINH_ONB + g_onboard;
    return CINH_VEH + g_camera;
}

/* A vehicle camera takes the view; a track camera becomes the track set's current one, seen only when the view is on
   the track's cameras. */
static void cin_cam_select(int h) {
    if (h <= 0 || h == CINEMA_WALK_CAM) return;
    if (h <= g_tcam_count && h < CINH_VEH) {
        tcam_activate(h - 1);
    } else if (h >= CINH_ONB) {
        if (h - CINH_ONB < onboard_count()) {
            leave_spectator();
            g_onboard = h - CINH_ONB;
            g_lc_valid = 0;
            set_vehicle_view(CAM_ONBOARD);
        }
    } else if (h >= CINH_VEH && h - CINH_VEH <= CAM_SWINGMAN) {
        leave_spectator();
        g_lc_valid = 0;
        set_vehicle_view(h - CINH_VEH);
    }
}

static void cin_cam_hold(int on) {
    g_cam_held = on;
}

static void cin_trackside(void) {
    enter_trackside();
}

static int cin_n(void) {
    return g_cin_n;
}

static int cin_place(int i) {
    return i >= 0 && i < g_cin_n ? g_cin_place[g_cin_key[i]] : 0;
}

static int cin_id(int i) {
    return i >= 0 && i < g_cin_n ? g_cin_key[i] - 1 : -1;
}

static int cin_player(void) {
    return -1;
}

static int cin_watched(void) {
    return g_follow_ai;
}

static void cin_watch(int id) {
    if (g_driving) g_drive_watch = id;
    else g_watch = id;
}

static int cin_slot(int slot, float pos[3]) {
    float yaw;
    return track_grid(slot, pos, &yaw);
}

static void cin_log(const char *line) {
    glview_log(line);
}

static void cin_host(void) {
    static int done;
    CinemaHost h;
    if (done) return;
    done = 1;
    memset(&h, 0, sizeof(h));
    h.cam_find = cin_cam_find;
    h.cam_player = cin_cam_player;
    h.cam_current = cin_cam_current;
    h.cam_select = cin_cam_select;
    h.cam_hold = cin_cam_hold;
    h.cam_trackside = cin_trackside;
    h.cars = cin_n;
    h.car_place = cin_place;
    h.car_id = cin_id;
    h.car_player = cin_player;
    h.watched = cin_watched;
    h.watch = cin_watch;
    h.grid_slot = cin_slot;
    h.tv_post = ov_post_ex;
    h.tv_clear = ov_clear;
    h.tv_next = ov_next;
    h.rand = game_rand;
    h.note = cin_log;
    cinema_host(&h);
}

/* The hostesses taken away. */
void girls_remove(void) {
    int k;
    if (!g_girls_on) return;
    for (k = 0; k < 4; k++) track_grid_girls_pose(k, 0, 0);
    g_girls_on = 0;
    ai_note("gridgirls: taken away");
}

/* The grid girls (spec_mods_seuls 8): for each car of the field, the game's order, a model drawn by rand() % 3, its
   slot's pose moved R (0.25 nu2, 0, 0.25 nu1 - 1.25) and turned 0.1 nu3 (the effects' centred table), rand() & 1 for
   its animation (none is read); made when Pitcrew Detail reaches its level (0 for grid places 1, 4, 7... and the
   player's car, else 1): the model on the ground (its lowest point), drawn 1.02 m lower from Pitcrew Detail 2, its sign
   0.2 m higher; the signs' shared WCNUMBER and WCFLAG maps those of the last car made. */
static void girls_place(void) {
    static float pose[4][GAME_SLOTS][12];
    int count[4] = {0, 0, 0, 0}, detail = settings_pitcrew_detail(), i, k, last = -1;
    char line[160];
    girls_remove();
    if (!track_grid_girls_ready()) return;
    cin_cars();
    for (i = 0; i < g_cin_n; i++) {
        int key = g_cin_key[i], model = game_rand() % 3, grid, level, made;
        float pos[3], yaw, n1, n2, n3, rows[9] = {0, 0, 0, 0, 1, 0, 0, 0, 0}, y, gy, nrm[3];
        if (key == 0) {
            grid = g_weekend.grid_slot + 1;
        } else {
            AiScore sc;
            memset(&sc, 0, sizeof(sc));
            ai_score(key - 1, &sc);
            grid = sc.grid;
        }
        level = (grid >= 1 && (grid - 1) % 3 == 0) || key == 0 ? 0 : 1;
        made = detail >= level;
        track_grid(grid - 1, pos, &yaw);
        n1 = particles_nu();
        n2 = particles_nu();
        for (k = 0; k < 3; k++) {
            float r0 = k == 0 ? sim_cosf(yaw) : k == 2 ? -sim_sinf(yaw) : 0, r2 = k == 0 ? sim_sinf(yaw) : k == 2 ? sim_cosf(yaw) : 0;
            pos[k] += 0.25f * n2 * r0 + (0.25f * n1 - 1.25f) * r2;
        }
        y = pos[1];
        if (made && track_height(pos[0], pos[2], pos[1] + 8.0f, &gy, nrm)) y = gy - track_grid_girl_low(model);
        n3 = particles_nu();
        yaw += 0.1f * n3;
        (void)game_rand();
        if (!made) continue;
        rows[0] = sim_cosf(yaw);
        rows[2] = -sim_sinf(yaw);
        rows[6] = sim_sinf(yaw);
        rows[8] = sim_cosf(yaw);
        if (detail >= 2) {
            float *p = pose[model][count[model]++];
            memcpy(p, rows, sizeof(rows));
            p[9] = pos[0];
            p[10] = y - 1.02f;
            p[11] = pos[2];
        }
        {
            float *p = pose[3][count[3]++];
            memcpy(p, rows, sizeof(rows));
            p[9] = pos[0];
            p[10] = y + 0.2f;
            p[11] = pos[2];
        }
        last = key;
    }
    for (k = 0; k < 4; k++) track_grid_girls_pose(k, (const float(*)[12])pose[k], count[k]);
    g_girls_on = 1;
    if (last >= 0) {
        /* The sign's maps: <Number>.BMP else WCNUMBER.BMP; <NATIONALITY>.BMP else WCFLAG.BMP. */
        char veh[PATH_CAP], num[16], nat[48], name[48], team[8], cls[8], nfile[32], ffile[64];
        const char *nums[2], *flags[2];
        if (last == 0) {
            str_copy(veh, sizeof(veh), g_cin_veh);
            str_copy(nat, sizeof(nat), settings_string("Nationality", ""));
        } else {
            if (!apps_ai_file(last - 1, veh, sizeof(veh))) veh[0] = 0;
            ai_driver(last - 1, name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
            apps_driver_nationality(name, nat, sizeof(nat));
        }
        num[0] = 0;
        if (veh[0]) pylon_number_of(veh, num, sizeof(num));
        snprintf(nfile, sizeof(nfile), "%s.BMP", num);
        str_copy(ffile, sizeof(ffile), cinema_nationality(nat));
        for (k = 0; ffile[k]; k++) {
            if (ffile[k] >= 'a' && ffile[k] <= 'z') ffile[k] = (char)(ffile[k] - 'a' + 'A');
        }
        if (strlen(ffile) < 27) strcat(ffile, ".BMP");
        nums[0] = nfile;
        nums[1] = "WCNUMBER.BMP";
        flags[0] = ffile;
        flags[1] = "WCFLAG.BMP";
        track_grid_sign_map(0, nums, 2);
        track_grid_sign_map(1, flags, 2);
        snprintf(line, sizeof(line), "gridgirls: %d + %d + %d hostesses, %d signs (Pitcrew Detail %d), signs %s / %s", count[0], count[1], count[2], count[3],
                 detail, nfile, ffile);
    } else {
        snprintf(line, sizeof(line), "gridgirls: none made (Pitcrew Detail %d)", detail);
    }
    glview_log(line);
}

/* The script stopped, the .cin read, PreRacePresentation chosen; the hostesses with the walkthrough or reconnaissance
   laps. */
void phase2_session(void) {
    cin_host();
    g_walk_on = 0;
    g_walk_cam = 0;
    g_cam_held = 0;
    girls_remove();
    if (!race_session_is_race()) return;
    cin_cars();
    cinema_prepare(g_cin_gdb, "PreRacePresentation");
    if (g_recon || walkthrough()) {
        uint64_t t0 = prof_now();
        girls_place();
        g_cin_place_us = prof_now() - t0;
    }
}

/* The game's starting view (the steward's +229 down): the script stopped; the player in the car with the view on the
   track's cameras: the starting view. */
static void phase2_view(void) {
    if (g_walk_cam) return;
    cinema_stop();
    if (g_driving && g_camera == CAM_TRACKSIDE) apply_starting_view();
    g_walk_cam = 1;
}

/* A frame of phase 2. */
static void phase2_step(void) {
    float dt = g_cin_dt, t_end = g_start_mode == START_STANDING ? 1.5f : 4.0f, t_view = g_start_mode == START_STANDING ? 1.5f : 3.0f;
    int idle;
    uint64_t t0 = prof_now();
    g_cin_frames++;
    if (!g_walk_cam) {
        enter_trackside();
        g_walk_cam = 1;
    }
    cin_cars();
    if (cinema_state() == 2) cinema_start();
    cinema_step(dt);
    g_cin_us += prof_now() - t0;
    if (g_net_mode != 2 && g_clock >= g_walk_end) {
        ai_note("phase 2: 300 s");
        g_walk_on = 0;
        procedure_go();
        return;
    }
    idle = !cinema_playing();
    if (g_net_mode != 2 && ((g_space && cinema_clock() > 1.0f) || (idle && g_clock > g_walk_t0 + t_end))) {
        cinema_stop();
        g_walk_on = 0;
        ai_note(g_space ? "phase 2: Space" : "phase 2: over");
        procedure_go();
    } else if (idle && g_clock > g_walk_t0 + t_view) {
        g_walk_cam = 0;
        phase2_view();
    }
}

void start_update(void) {
    SlotOffset o;
    recon_step();
    if (g_net_mode == 1) net_host_rule();
    if (g_net_mode == 2) net_follow();
    if (g_green || !g_race_started) return;
    if (g_walk_on) {
        phase2_step();
        return;
    }
    /* The formation's and the lights' frames: phase2_view, the starting view given back once after each change of
       phase, the player in the car on the track's cameras. */
    phase2_view();
    if (g_driving && grid_offset(&o) && o.dist > 30.0f) g_left_slot = 1;
    if (g_start_mode == START_FORMATION && g_lights_t0 < 0 && g_skip != 1) {
        int n = 0, mis = 0, moving = 0, me;
        ai_form_alignment(&n, &mis, &moving);
        n++;
        /* A player at the monitor (out of the car before the green) does not hold the start, nor is put on a slot; from
           15 s into the formation the player is told when not lined up (spec_formation 3.6.5). */
        me = !g_driving || lined_up(CLK24(g_clock - g_formation_t0) >= 15.0f);
        if (!me) {
            mis++;
            if (phys_speed() > 1.0f) moving++;
        }
        if (CLK24(g_clock - g_formation_t0) < 20.0f || !(mis == 0 || (mis <= n / 4 && moving == 0))) {
            g_still_since = -1.0f;
        } else if (mis > 0 && g_still_since < 0) {
            g_still_since = g_clock;
        }
        /* (On a client the server launches the lights: net_follow.) */
        if (g_net_mode != 2 && CLK24(g_clock - g_formation_t0) >= 20.0f &&
            (mis == 0 || (g_still_since >= 0 && CLK24(g_clock - g_still_since) > 10.0f)))
            form_lights();
    }
    if (g_net_mode != 2 && (g_start_mode == START_ROLLING || g_start_mode == START_FAST_ROLLING) && g_roll_green < 0 && g_skip != 1 &&
        ai_rolling_ready(g_clock))
        g_roll_green = g_clock + 1.0f;
    /* The skip is the deciding machine's: never a client's. */
    if (g_net_mode != 2) skip_step();
    if (g_roll_green >= 0 && g_clock >= g_roll_green) {
        g_roll_green = -1.0f;
        go_green();
        return;
    }
    if (g_lights_t0 >= 0 && g_clock >= g_green_at) go_green();
}
int g_yel, g_yel_close, g_yel_freeze, g_yel_double, g_yel_n, g_yel_lap0, g_yel_lap_state, g_yel_extended;
int g_yel_leader_seen, g_extra_laps, g_yel_lead_laps;
float g_sev[SEV_CARS], g_local_d[SEV_CARS], g_local_until[SEV_CARS];
float g_sev_next, g_sev_sum;
int g_test_yellow = -1; /* emulator: -1 normal, 0 none, 1 one forced 120 s after the green (no other), 2 natural cautions */
int g_yel_forced;
int g_yel_thrown; /* the multiplayer's /throwyellow n (n > 1, its laps) or /clearyellow (2): 0 none */
/* The player's steward at 40 Hz (stew_tick, below; spec_penalites 3): the pit lane's speed zone at the last pass, the
   player's caution status the AI reported (10 in the queue), the cut under way (laps, place, branch and reference time
   at its start, its time, its lowest cos(heading, velocity)) and the session's cuts, the metres driven the wrong way,
   the blue flag (shown, its car, its time on that car, one hysteresis bit per AI car), the lap that will not be timed. */
int g_pit_zone, g_yinfo_status;
int g_cut_on, g_cut_laps, g_cut_place, g_cut_branch, g_cuts;
float g_cut_t0, g_cut_time, g_cut_min;
float g_wrong;
float g_blue_t;
int g_blue_on, g_blue_car = -1;
unsigned char g_blue_bits[(GAME_SLOTS + 7) / 8];
int g_lap_spoiled;
int g_ruletest, g_ruletest_step; /* the test word "ruletest" (race_test_rules) and its last step */
int g_exit_green;                /* a race's pit exit light has turned green (pit_exit_open) */
/* The player's caution rules (spec_drapeaux_joueur 1.2, the score record +0x110 to +0x134): the head's timer, the
   "too slow" timer, the reference and last gaps, the last reminder, the car followed and since when, the car last
   announced, the last passing judged, judged once in this queue, may be followed; the car followed when the green was
   given (kept while the port's files are gone, -9 none); the warnings shown at the last pass (for the log). */
float g_q_head_t, g_q_slow_t, g_q_g0, g_q_prev, g_q_remind_t, g_q_follow_t, g_q_pass_t;
int g_q_follow, g_q_said, g_q_judged, g_q_followable = 1, g_q_green_f = -9;
float g_q_announce_t;
unsigned g_q_warns, g_q_warns_prev;
