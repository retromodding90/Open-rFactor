/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The replay (replay.h): the cars' records and events, the dents', hubs' and soft panels' histories, the
   recording's frame, the instant replay, the playback of a file, its cameras and sounds, and the Replay Studio's
   thumbnails. */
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

int rp_on(void) {
    return g_active && replay_playing();
}

int rp_slot(int ai) {
    if (ai < 0) return g_rp_mapped ? g_rp_player_slot : 0;
    if (ai >= RP_CARS) return -1;
    return g_rp_mapped ? g_rp_ai_slot[ai] : ai + 1;
}

int rp_view(int ai, ReplayView *v) {
    return rp_on() && replay_view(rp_slot(ai), v);
}

/* The wheels drawn from a replayed state: front steer = steering x the lock seen while recording (0.35 rad when the
   file does not give it, a choice of the port), roll angle integrated from the recorded spin, the hub height. */
void rp_wheels(const ReplayView *v, float steer[4], float roll[4], float offset[4][3]) {
    float lock = v->lock > 0 ? v->lock : 0.35f;
    int k;
    for (k = 0; k < 4; k++) {
        steer[k] = k < 2 ? v->steer * lock : 0;
        roll[k] = v->roll[k];
        offset[k][0] = offset[k][2] = 0;
        offset[k][1] = v->susp[k];
    }
}

/* What the views and the drawing read of AI car i: its replayed state while a replay plays, else the pose the game draws
   (its last tick carried to the frame's game clock, ai_pose_shown). */
void car_ai_pose(int i, float pos[3], float rot[9]) {
    ReplayView v;
    if (rp_view(i, &v)) {
        memcpy(pos, v.pos, sizeof(v.pos));
        memcpy(rot, v.rot, sizeof(v.rot));
        return;
    }
    ai_pose_shown(i, pos, rot);
}

/* The frame's game clock past the end of the steps of the state the drawing reads (main.c: the time not yet stepped;
   race_set_display_lead). g_showlog: the test word "showlog" (race_test_showlog). */
float g_shown_lead;
int g_showlog;

void race_test_showlog(int on) {
    g_showlog = on;
}

/* Test word "camlog" (port; tools/camlog.py): a line a frame of the main view on where the watched car falls in it.
   g_cam_thumbs: the studio's clip pictures are being drawn (not the main view). */
int g_camlog, g_cam_thumbs;

void race_test_camlog(int on) {
    g_camlog = on;
}

void race_set_display_lead(float lead) {
    g_shown_lead = lead;
    ai_set_display_lead(lead);
}

/* The player's car as the game draws it: its state carried to the frame's game clock by its body's velocity and spin;
   the AI's pose while the AI drives it; a replayed pose as it is. The views, the cameras and the effects read it; the
   steps keep g_pos. */
void player_shown(float pos[3], float rot[9]) {
    ReplayView v;
    if (rp_view(-1, &v)) {
        memcpy(pos, g_pos, sizeof(g_pos));
        memcpy(rot, g_rot, sizeof(g_rot));
    } else if (ai_player_driven()) {
        ai_player_pose_shown(pos, rot);
    } else {
        float sv[3], sw[3];
        phys_shown_motion(sv, sw);
        ai_pose_carry(g_pos, g_rot, sv, sw, g_shown_lead, pos, rot);
    }
}

int car_ai_rival(int i, float pos[3], float rot[9], float vel[3]) {
    ReplayView v;
    if (rp_view(i, &v)) {
        memcpy(pos, v.pos, sizeof(v.pos));
        memcpy(rot, v.rot, sizeof(v.rot));
        memcpy(vel, v.vel, sizeof(v.vel));
        return 1;
    }
    if (rp_on()) return 0;
    return ai_rival(i, pos, rot, vel);
}

void car_ai_wheels(int i, float steer[4], float roll[4], float offset[4][3]) {
    ReplayView v;
    if (rp_view(i, &v)) rp_wheels(&v, steer, roll, offset);
    else ai_wheels(i, steer, roll, offset);
}

/* The spins the blurred images of AI car i read (spec_objets_etat 2.2): its own at its last tick, moved only within the
   game's 400 m gate (type 1); while a replay plays, the recorded ones, ungated. */
void car_ai_spin(int i, SpinWheels *w) {
    ReplayView v;
    ai_wheel_spin(i, w->spin, w->tread);
    w->spin_set = 1;
    w->spin_gate = 1;
    if (rp_view(i, &v)) {
        memcpy(w->spin, v.wheel, sizeof(w->spin));
        w->spin_gate = 0;
    }
}

float car_ai_brake(int i) {
    ReplayView v;
    return rp_view(i, &v) ? v.brake : ai_brake(i);
}

float car_ai_steer_input(int i) {
    ReplayView v;
    return rp_view(i, &v) ? v.steer : ai_steer_input(i);
}

int car_ai_parked(int i) {
    return rp_on() ? 0 : ai_in_garage(i);
}
static float g_rp_sc_prev[3];
static double g_rp_sc_t = -1.0;
int g_session_tod_min;     /* the session's time of day at its start (minutes), for the replay's header */
static uint8_t g_rp_order[GAME_SLOTS]; /* the standings last written to the replay */
static int g_rp_order_n = -1;

/* The recording's slot of a car (0 the player, 1 + i the AI car i), -1 none. A session without the local player's car
   (the kiosk) has no player's slot: the game puts its AI cars at the slots from 0, and its recorder keeps the player's
   slot of the replay manager as the last session with a player left it (the game writes +0x1C18 only with a player; 0
   at the first, the manager being zeroed): the cars are recorded at their slots from 0, no entry for the player, and
   the header names slot 0, which a reading turns into the first slot with an entry. */
int rp_rec_slot(int car) {
    if (car == 0) return g_no_player ? -1 : 0;
    return g_no_player ? car - 1 : car;
}

/* The recording's car of a slot (0 the player, 1 + i the AI car i), -1 none. */
static int rp_rec_car(int slot) {
    if (slot == RP_SC_SLOT) return slot;
    if (!g_no_player) return slot;
    return slot >= 0 && slot < RP_CARS ? slot + 1 : -1;
}

/* The safety car's suspension at its last tick, each wheel's hub offset as an AI car's (the recorder's and the
   multiplayer's samples of slot 104: it is recorded as the others, spec_replay 8.3, spec_safetycar 3.3.2). */
static void sc_susp(float susp[4]) {
    float steer[4], roll[4], off[4][3];
    int k;
    ai_wheels(-1, steer, roll, off);
    for (k = 0; k < 4; k++) susp[k] = off[k][1];
}

/* The recorder's source (spec_replay 3.1), from the accessors of the physics and the AI. */
int rp_car(int slot, ReplayCar *c) {
    float steer[4], roll[4], off[4][3], p[3], r[9];
    int k;
    slot = rp_rec_car(slot);
    if (slot == RP_SC_SLOT) {
        /* The safety car while it is shown: its pose, its wheels' turn and steer; its velocity from its last pose. */
        float rl = 0, st = 0;
        int body = -1;
        char dir[8], liv[8];
        if (!ai_safety_car(c->pos, c->rot, &rl, &st, &body, dir, sizeof(dir), liv, sizeof(liv))) {
            g_rp_sc_t = -1.0;
            return 0;
        }
        if (g_rp_sc_t >= 0 && g_clock - g_rp_sc_t > 1e-4 && g_clock - g_rp_sc_t < 1.0) {
            for (k = 0; k < 3; k++) c->vel[k] = (c->pos[k] - g_rp_sc_prev[k]) / (float)(g_clock - g_rp_sc_t);
        }
        memcpy(g_rp_sc_prev, c->pos, sizeof(g_rp_sc_prev));
        g_rp_sc_t = g_clock;
        /* Its wheels' spin, the AI's own as the game records it (+0x2974 of each wheel; spec_objets_etat 2.2), and its
           suspension. */
        ai_wheel_spin(-1, c->wheel, 0);
        sc_susp(c->susp);
        c->no_spin = 1;
        c->headlights = 1;
        c->parts = 0x3FFFFu & ~ai_sc_parts_gone();
        /* Its steering command is not kept by the AI (only the wheels' angle): 0. */
        c->steer = 0;
        return 1;
    }
    if (slot == 0) {
        PhysProbe pr;
        memcpy(c->pos, g_pos, sizeof(c->pos));
        memcpy(c->rot, g_rot, sizeof(c->rot));
        phys_body(p, r, c->vel);
        phys_probe(&pr);
        memcpy(c->spin, pr.local_rot, sizeof(c->spin));
        phys_wheels(steer, roll, off);
        for (k = 0; k < 4; k++) {
            c->susp[k] = off[k][1];
            c->wheel[k] = pr.wheel_rot[k];
        }
        c->engine = pr.rpm * 0.10471976f;
        c->gear = phys_gear_shown();
        c->throttle = pl_throttle();
        c->brake = pl_brake();
        c->steer = g_driving ? g_steer_input : 0;
        c->headlights = race_headlights_shown();
        c->in_pits = g_in_pits;
        /* Present parts (notes A): the wheels still on, the wings and DEBRIS pieces not knocked off (PHYS_GONE_* bits). */
        c->parts = 0x3FFFFu & ~phys_parts_gone();
        if (fabsf(g_steer_input) > 0.05f) c->lock = steer[0] / g_steer_input;
        return 1;
    }
    {
        int i = slot - 1;
        AiDash d;
        if (i < 0 || i >= ai_count() || i >= RP_CARS) return 0;
        ai_pose(i, c->pos, c->rot);
        if (!ai_rival(i, p, r, c->vel)) memset(c->vel, 0, sizeof(c->vel));
        memset(&d, 0, sizeof(d));
        ai_dash(i, &d);
        ai_wheels(i, steer, roll, off);
        /* Its wheels' spin: the AI model's own, as the game records it (+0x2974 of each wheel; spec_objets_etat 2.2). */
        ai_wheel_spin(i, c->wheel, 0);
        for (k = 0; k < 4; k++) c->susp[k] = off[k][1];
        c->no_spin = 1;
        c->engine = d.rpm * 0.10471976f;
        c->gear = d.gear;
        c->throttle = d.throttle;
        c->brake = d.brake;
        c->steer = ai_steer_input(i);
        {
            AiIncident inc;
            c->in_pits = ai_incident(i, &inc) && inc.where == 2;
        }
        c->parts = 0x3FFFFu & ~ai_parts_gone(i);
        if (fabsf(c->steer) > 0.05f) c->lock = ai_steer(i) / c->steer;
        return 1;
    }
}

/* AI car ai's upgrade levels for the reading of its sounds: a replayed car's entry's code, else its AIUpgradeClass
   (until phys_ai_code_end). */
static void ai_sound_levels(int ai) {
    unsigned char code[8];
    int has = ai_replay_upgrade_code(ai, code);
    phys_ai_code_begin(has ? code : 0);
}

/* AI car ai's sounds (its vehicle 1 + ai), read with its own levels. */
void other_sound_load(int ai, const char *veh_file) {
    ai_sound_levels(ai);
    sound_other_load(1 + ai, veh_file);
    phys_ai_code_end();
}

/* The files AI car ai's sounds will read, gathered with its own levels (~Opponent Sounds At The Load). */
void other_sound_prepare(int ai, const char *veh_file) {
    ai_sound_levels(ai);
    sound_other_prepare(veh_file);
    phys_ai_code_end();
}

/* The multiplayer's car states (net.c): car 0 the player's, 1 + i the AI car i, -1 the safety car, as the recorder
   samples them, with the AI's angular velocity in its car axes (its last tick's spin) and its gear. 0 when there is
   none. */
int race_net_car(int car, ReplayCar *c, int *gear) {
    memset(c, 0, sizeof(*c));
    if (car == -1 && g_active && !g_rp_replay_mode) {
        /* The safety car while it is shown (the multiplayer's slot 104): sampled as the recorder samples it (rp_car), its
           velocity from its last sample here (the recorder's own left alone). */
        static float prev[3];
        static double prev_t = -1.0;
        float rl = 0, st = 0;
        int body = -1, k;
        char dir[8], liv[8];
        if (!ai_safety_car(c->pos, c->rot, &rl, &st, &body, dir, sizeof(dir), liv, sizeof(liv))) {
            prev_t = -1.0;
            return 0;
        }
        if (prev_t >= 0 && g_clock - prev_t > 1e-4 && g_clock - prev_t < 1.0) {
            for (k = 0; k < 3; k++) c->vel[k] = (c->pos[k] - prev[k]) / (float)(g_clock - prev_t);
        }
        if (g_clock != prev_t) {
            memcpy(prev, c->pos, sizeof(prev));
            prev_t = g_clock;
        }
        ai_wheel_spin(-1, c->wheel, 0);
        sc_susp(c->susp);
        c->no_spin = 1;
        c->headlights = 1;
        c->parts = 0x3FFFFu & ~ai_sc_parts_gone();
        if (gear) *gear = 0;
        return 1;
    }
    if (!g_active || g_rp_replay_mode || car < 0 || (car > 0 && car - 1 >= ai_count())) return 0;
    if (car > 0 && !ai_present(car - 1)) return 0;
    if (!rp_car(g_no_player ? car - 1 : car, c)) return 0;
    if (car > 0) {
        float rot[9], w[3], since;
        int k;
        if (ai_tick_state(car - 1, rot, w, &since)) {
            for (k = 0; k < 3; k++) c->spin[k] = rot[3 * k] * w[0] + rot[3 * k + 1] * w[1] + rot[3 * k + 2] * w[2];
        }
    }
    if (gear) *gear = c->gear;
    return 1;
}

/* A client's session clock moved to the server's (spec_multijoueur 11.1, net.c): between frames only. */
void race_clock_shift(double d) {
    if (g_active && !g_rp_replay_mode) g_clock += d;
}

/* A chat line or a system message of the multiplayer (net.c): the session's chat boxes, the car's message centre with
   Allow Chat In Car, the replay and the results' stream, as the game shows a chat. */
void race_chat_show(const char *line, int in_car) {
    if (!line || !line[0]) return;
    apps_chat_add(line, chat_color(line));
    sound_chat_in(1.0f);
    if (!g_active) return;
    if (in_car) hud_message(line, 0);
    replay_message(g_clock, 0, line, 0);
    results_stream("Chat", g_clock, line);
}

/* Who drives what (spec_replay 8.3): the driver, the VEH's file name, the livery's file name (the second name), the
   upgrade code of the vehicle's levels (its list after the track's configuration, spec_physique_inventaire 3.5). */
static int rp_entry(int slot, ReplayEntry *e) {
    char team[32], cls[16], dir[PATH_CAP], liv[PATH_CAP];
    memset(e, 0, sizeof(*e));
    slot = rp_rec_car(slot);
    if (slot < 0) return 0;
    if (slot == RP_SC_SLOT) {
        /* The mod's safety car (its entry in the game's file: the driver of its VEH, the VEH it loaded, no livery
           name). */
        float p[3], r[9], rl, st;
        int body;
        if (!ai_safety_car(p, r, &rl, &st, &body, dir, sizeof(dir), liv, sizeof(liv))) return 0;
        str_copy(e->driver, sizeof(e->driver), ai_bot_name(-2));
        str_copy(e->veh, sizeof(e->veh), path_base(ai_vehicle_file(-2)));
        return 1;
    }
    if (slot == 0) {
        apps_driver(e->driver, sizeof(e->driver), team, sizeof(team), cls, sizeof(cls));
        str_copy(e->veh, sizeof(e->veh), path_base(apps_vehicle_path()));
        if (apps_player_livery(liv, sizeof(liv))) str_copy(e->skin, sizeof(e->skin), path_base(liv));
        phys_def_upgrade_code(0, e->upgrade);
        return 1;
    }
    if (slot - 1 >= ai_count()) return 0;
    {
        /* The car's own VEH (cheap: the opponent pool is not walked again). */
        AiDash d;
        ai_driver(slot - 1, e->driver, sizeof(e->driver), team, sizeof(team), cls, sizeof(cls));
        if (ai_dash(slot - 1, &d)) str_copy(e->veh, sizeof(e->veh), path_base(d.veh_file));
        ai_livery(slot - 1, dir, sizeof(dir), liv, sizeof(liv));
        str_copy(e->skin, sizeof(e->skin), path_base(liv));
        ai_upgrade_code(slot - 1, e->upgrade);
    }
    return 1;
}

/* The group of the record that marks a file carrying the records of the soft pieces (soft_rec_piece), and whether
   the session's recording has it yet (soft_frame). */
#define SOFT_REC_MARK 255
static int g_soft_marked;

/* Session start: the recorder, unless a file is being played. */
void rp_begin(void) {
    ReplayStart st;
    const Rfm *rfm = apps_rfm();
    char rfm_file[64] = "";
    if (g_rp_replay_mode) return;
    memset(&st, 0, sizeof(st));
    if (rfm) str_copy(rfm_file, sizeof(rfm_file), rfm->file);
    st.root = apps_root();
    st.gdb_path = apps_track_path();
    st.rfm_file = rfm_file;
    st.season = "";
    st.session = g_session_count ? session()->kind : 0;
    /* The player's slot of the header: ours, 0; without the local player's car, the one the last session with a player
       left (always 0 in the port: its player is the vehicle of slot 0). */
    st.player_slot = 0;
    st.slots = (g_no_player ? 0 : 1) + (ai_count() < RP_CARS ? ai_count() : RP_CARS);
    st.start_minutes = g_session_tod_min;
    st.sc_slot = RP_SC_SLOT;
    st.car = rp_car;
    st.entry = rp_entry;
    g_rp_said = 0;
    g_rp_sc_t = -1.0;
    g_rp_order_n = -1;
    replay_begin(&st);
    /* The records of the soft pieces' marker, at the session's first frame recorded (soft_frame). */
    g_soft_marked = 0;
}

/* The recording's slot of a car of the results (its vehicle slot, ai_slot): ours 0, AI car i 1 + i (rp_rec_slot). */
static int rp_slot_of_vehicle(int vslot) {
    int i, n = ai_count();
    if (vslot == 0) return rp_rec_slot(0);
    for (i = 0; i < n && i < RP_CARS; i++) {
        if (ai_slot(i) == vslot) return rp_rec_slot(1 + i);
    }
    return -1;
}

/* A timing line crossed (results.c, every car): the replay's timing event (class 3, 6; spec_replay 10.3). */
void rp_cross(int vslot, int point, double et, float into, int lap) {
    int s = rp_slot_of_vehicle(vslot), car = s >= 0 ? rp_rec_car(s) : -1;
    float fuel = 0;
    /* The multiplayer: a car this machine drives tells the session its crossing (spec_multijoueur 12; net.c keeps the
       machine's own cars, queued for the next frame's datagrams). */
    if (net_active()) {
        float nf = 0;
        if (vslot == 0) {
            float cap = phys_fuel_capacity();
            nf = cap > 0 ? phys_fuel() / cap : 0;
        }
        net_cross(vslot, point, et, into, lap, nf);
    }
    if (s < 0 || car < 0 || !replay_recording() || g_rp_replay_mode) return;
    /* At a sector line, the time into the lap is the car's time since its lap began (the start the lap's time at the
       line is taken from: the green for the first lap of a race), not only since its last crossing of the line. */
    if (point != 0) {
        float start = -1.0f;
        if (car == 0) {
            start = g_lap_start;
        } else {
            AiDash d;
            if (ai_dash(car - 1, &d)) start = d.lap_start;
        }
        /* The crossing's double less the lap's float start, at 53 bits, the event's float. */
        if (start >= 0 && et >= start) into = (float)(et - start);
    }
    /* The car's fuel over its tank at the crossing (the 11th byte). */
    if (car == 0) {
        float cap = phys_fuel_capacity();
        fuel = cap > 0 ? phys_fuel() / cap : 0;
    } else {
        AiSim sim;
        if (ai_sim_get(car - 1, &sim)) fuel = sim.fuel;
    }
    replay_lap(g_clock, s, into, (float)et, lap, point, fuel);
}

/* The standings of the field while recording (class 3, 5; spec_replay 10.5): written when the order changes. */
static void rp_standings(void) {
    int cap = race_field_n(), n, r, k = 0, same;
    RaceStanding st[cap > 0 ? cap : 1];
    uint8_t order[GAME_SLOTS];
    if (!replay_recording() || g_rp_replay_mode || cap <= 0) return;
    n = race_standings(st, cap);
    for (r = 0; r < n && k < GAME_SLOTS; r++) {
        int s = st[r].ai < 0 ? rp_rec_slot(0) : st[r].ai < RP_CARS ? rp_rec_slot(1 + st[r].ai) : -1;
        if (s >= 0) order[k++] = (uint8_t)s;
    }
    same = k == g_rp_order_n && memcmp(order, g_rp_order, (size_t)k) == 0;
    if (same) return;
    memcpy(g_rp_order, order, (size_t)k);
    g_rp_order_n = k;
    replay_standings(g_clock, order, k);
}

/* The recorder's pass of a frame (each frame with the session's clock; spec_replay 3.1): the standings when they
   changed, the cars, then the free objects' events. After the frame's steps: a frame without a step leaves the clock
   where it was, and the pass waits for more than 0.01 s. */
void rp_pass(void) {
    if (!g_active || !replay_recording() || g_rp_replay_mode || g_rp_instant) return;
    rp_standings();
    replay_pass(g_clock);
    objects_replay_frame(g_clock);
}

/* ---- the game's other recorded events (spec_replay 10.1, 10.6) ---- */
double g_rp_wx_t = -1.0e30;   /* session time of the weather's state last written (weather +80) */
static unsigned char g_rp_wx[14];     /* that state (+84) */
int g_rp_sky_said;             /* the clouds' maps written since the session's start (+76 lowered) */
int g_rp_dent[RP_CARS + 1][8]; /* a replayed car's dents (its body's eight places) */

int rp_rec_live(void) {
    return g_active && replay_recording() && !g_rp_replay_mode && !g_rp_instant;
}

/* A gear change's or a hit's sound asked by sound.c (the game records theirs). */
void rp_vehicle_sound(int car, int id, int prio, float vol, float pitch) {
    int s;
    if (!rp_rec_live()) return;
    s = rp_rec_slot(car);
    if (s >= 0) replay_vehicle_sound(g_clock, s, id, prio, vol, pitch);
}

/* A storm's event as it happens (the game sends it as a message: lightning class 1, 6; thunder class 2, 1). */
void rp_storm(int kind, float value) {
    if (!rp_rec_live()) return;
    replay_storm(g_clock, kind == WEATHER_EV_THUNDER, value);
}

/* After the weather's update of the frame: the clouds' maps once after the session's start (the state's time then put
   far back), then the state when it differs from the last written or 2.5 s after it. */
void rp_weather_record(void) {
    unsigned char st[14];
    if (!rp_rec_live()) return;
    if (!g_rp_sky_said) {
        char s[32], r[32];
        /* The port's weather seed of the session first (its class 7: a replay draws the same Variable weather's
           chronology and the same sky again). */
        replay_weather_seed(g_clock, weather_seed(), weather_mode());
        track_cloud_maps(s, r, sizeof(s));
        replay_sky(g_clock, s, r);
        g_rp_sky_said = 1;
        g_rp_wx_t = -1.7e38;
    }
    weather_pack(st);
    if (fabs(g_clock - g_rp_wx_t) > 2.5 || memcmp(st, g_rp_wx, sizeof(st)) != 0) {
        replay_weather(g_clock, st);
        memcpy(g_rp_wx, st, sizeof(st));
        g_rp_wx_t = g_clock;
    }
}

/* The dent of the place hit: the eighth of the turn round the body of the point (car space, +x left, +z rear), at least
   1 for a deformation of 0.35 m or less, else 2. */
static void dent_add(int dent[8], const float point[3], float depth) {
    int z = ((int)lrintf(sim_atan2f(point[2], point[0]) * 1.2732395f) + 10) % 8;
    if (z < 0) z += 8;
    if (depth * depth <= 0.1225f) dent[z] = dent[z] < 1 ? 1 : dent[z];
    else dent[z] = 2;
}

/* ---- The deformation of the cars' bodies (spec_deformation) ---- The physics dents every car's hull at its damage and
   gives each operation (phys_take_dent); the steps' thread takes them at the end of each step (dents_take): the
   replay's message of a dent (class 1, sub-type 7, every car), the player's HUD places, and the drawing's queue (each
   car by its draw id: 0 the player, 1 + i the AI car i, -2 the safety car). The main thread hands the queue to the
   cars' bodies before its views and brings every body to the time drawn (dents_frame): a replay going back makes a body
   again from its list. */
typedef struct DentPend {
    int car;
    DeformOp op;
} DentPend;
static DentPend *g_dent_pend;
static int g_dent_pend_n, g_dent_pend_cap;
static unsigned g_dent_seen; /* operations handed since the last line of the log */
static float g_dent_log_t;

static void dent_pend(int car, const DeformOp *op) {
    if (g_dent_pend_n >= g_dent_pend_cap) {
        int cap = g_dent_pend_cap ? 2 * g_dent_pend_cap : 64;
        DentPend *grown = realloc(g_dent_pend, (size_t)cap * sizeof(DentPend));
        if (!grown) return;
        g_dent_pend = grown;
        g_dent_pend_cap = cap;
    }
    g_dent_pend[g_dent_pend_n].car = car;
    g_dent_pend[g_dent_pend_n].op = *op;
    g_dent_pend_n++;
}

/* The drawing's model of a car by its draw id; -1 none. */
static int dent_body(int car) {
    if (car == 0) return 0;
    if (car == -2) return ai_sc_body();
    if (car >= 1 && car - 1 < ai_count()) return ai_body(car - 1);
    return -1;
}
typedef struct HubHist {
    HubEntry *e;
    int n, cap;
} HubHist;
typedef struct HubPend {
    int car;
    HubEntry e;
} HubPend;
static HubHist *g_hub_hist;
static int g_hub_hist_n;
static HubPend *g_hub_pend;
static int g_hub_pend_n, g_hub_pend_cap;

static void hub_hist_put(int car, const HubEntry *e) {
    HubHist *h;
    int at, k = car + 2;
    if (k < 0) return;
    if (k >= g_hub_hist_n) {
        int n = k + 1 > 2 * g_hub_hist_n ? k + 1 : 2 * g_hub_hist_n;
        HubHist *grown = realloc(g_hub_hist, (size_t)n * sizeof(HubHist));
        if (!grown) return;
        memset(grown + g_hub_hist_n, 0, (size_t)(n - g_hub_hist_n) * sizeof(HubHist));
        g_hub_hist = grown;
        g_hub_hist_n = n;
    }
    h = &g_hub_hist[k];
    for (at = 0; at < h->n; at++) {
        if (memcmp(&h->e[at], e, sizeof(*e)) == 0) return;
    }
    if (h->n >= h->cap) {
        int cap = h->cap ? 2 * h->cap : 8;
        HubEntry *grown = realloc(h->e, (size_t)cap * sizeof(HubEntry));
        if (!grown) return;
        h->e = grown;
        h->cap = cap;
    }
    at = h->n;
    while (at > 0 && h->e[at - 1].t > e->t) at--;
    memmove(h->e + at + 1, h->e + at, (size_t)(h->n - at) * sizeof(HubEntry));
    h->e[at] = *e;
    h->n++;
}

/* The car's hubs at the time t: its last entry not after t, 0 none (the game's: no hub moved). */
const HubEntry *hub_hist_at(int car, float t) {
    const HubHist *h;
    int at;
    if (car + 2 < 0 || car + 2 >= g_hub_hist_n) return 0;
    h = &g_hub_hist[car + 2];
    for (at = h->n - 1; at >= 0; at--) {
        if (h->e[at].t <= t) return &h->e[at];
    }
    return 0;
}

static void hubs_clear(void) {
    int i;
    for (i = 0; i < g_hub_hist_n; i++) g_hub_hist[i].n = 0;
    g_hub_pend_n = 0;
    phys_hub_clear();
}

static void hub_entry_of(HubEntry *e, const float *f) {
    int w;
    memset(e, 0, sizeof(*e));
    e->t = f[24];
    for (w = 0; w < 4; w++) {
        memcpy(e->shift[w], f + 6 * w, 3 * sizeof(float));
        e->turn[w][0] = f[6 * w + 3];
        e->turn[w][1] = f[6 * w + 4];
        e->set[w] = f[6 * w + 5];
    }
    memcpy(&e->semi, f + 25, sizeof(e->semi));
    memcpy(&e->cut, f + 26, sizeof(e->cut));
}

/* The steps' changes (dents_take, the steps' thread): the replay's event, then the drawing's queue (dents_frame). */
static void hubs_take(void) {
    PhysHub ph;
    while (phys_take_hub(&ph)) {
        int car = ph.grid == AI_GRID_PLAYER ? 0 : ph.grid == AI_GRID_SC ? -2 : 1 + ph.grid - AI_GRID_FIELD, w;
        float f[REPLAY_HUB_FLOATS];
        for (w = 0; w < 4; w++) {
            memcpy(f + 6 * w, ph.shift[w], 3 * sizeof(float));
            f[6 * w + 3] = ph.turn[w][0];
            f[6 * w + 4] = ph.turn[w][1];
            f[6 * w + 5] = ph.set[w];
        }
        f[24] = ph.time;
        memcpy(f + 25, &ph.semi, sizeof(ph.semi));
        memcpy(f + 26, &ph.cut, sizeof(ph.cut));
        if (car >= 0 && rp_rec_live() && rp_rec_slot(car) >= 0) replay_hub(g_clock, rp_rec_slot(car), f);
        if (car >= 0) {
            /* To the other machines when the car is this one's (net.c, protocol 20). */
            NetDamage nd;
            memset(&nd, 0, sizeof(nd));
            nd.kind = 1;
            nd.time = ph.time;
            for (w = 0; w < 4; w++) {
                memcpy(nd.shift[w], ph.shift[w], sizeof(nd.shift[w]));
                nd.turn[w][0] = ph.turn[w][0];
                nd.turn[w][1] = ph.turn[w][1];
                nd.set[w] = ph.set[w];
            }
            nd.semi = ph.semi;
            nd.cut = ph.cut;
            net_damage_local(car, &nd);
        }
        if (g_hub_pend_n >= g_hub_pend_cap) {
            int cap = g_hub_pend_cap ? 2 * g_hub_pend_cap : 16;
            HubPend *grown = realloc(g_hub_pend, (size_t)cap * sizeof(HubPend));
            if (!grown) continue;
            g_hub_pend = grown;
            g_hub_pend_cap = cap;
        }
        g_hub_pend[g_hub_pend_n].car = car;
        hub_entry_of(&g_hub_pend[g_hub_pend_n].e, f);
        g_hub_pend_n++;
    }
}

/* The hubs' changes the physics has queued, into the history at once (the car reloaded at the monitor: its pieces back on
   it before the next frame draws it). Under sim_exclusive only. */
void hubs_now(void) {
    int i;
    hubs_take();
    for (i = 0; i < g_hub_pend_n; i++) hub_hist_put(g_hub_pend[i].car, &g_hub_pend[i].e);
    g_hub_pend_n = 0;
}

/* The dedicated program draws nothing, so dents_frame never moves the steps' hubs into their history there: its loop
   does (race.h). */
void race_dedicated_frame(void) {
    int i;
    if (!g_active) return;
    for (i = 0; i < g_hub_pend_n; i++) hub_hist_put(g_hub_pend[i].car, &g_hub_pend[i].e);
    g_hub_pend_n = 0;
    g_dent_pend_n = 0;
}

/* A remote car's damage from its own machine (net.c, protocol 20): its body's operations into the drawing's queue (with
   ~Deform AI Cars, as its own machine's: dents_take), its hubs into its history; the replay records them as its own. */
void race_damage_remote(int ai, const NetDamage *d) {
    int car = 1 + ai, s, k, w;
    if (ai < 0 || ai >= ai_count() || !d || !g_active || g_rp_replay_mode) return;
    s = rp_rec_live() ? rp_rec_slot(car) : -1;
    if (d->kind == 0) {
        for (k = 0; k < d->count && k < NET_DMG_OPS; k++) {
            DeformOp op;
            memset(&op, 0, sizeof(op));
            op.type = d->op[k].type;
            op.time = d->op[k].time;
            memcpy(op.p, d->op[k].p, sizeof(op.p));
            memcpy(op.v, d->op[k].v, sizeof(op.v));
            op.len = sqrtf(op.v[2] * op.v[2] + op.v[1] * op.v[1] + op.v[0] * op.v[0]);
            if (op.type == DEFORM_DENT && s >= 0) replay_deform(g_clock, s, op.p, op.v, op.time);
            if (port_on(PORT_DEFORM_AI_CARS)) dent_pend(car, &op);
        }
    } else {
        float f[REPLAY_HUB_FLOATS];
        HubEntry e;
        memset(f, 0, sizeof(f));
        for (w = 0; w < 4; w++) {
            memcpy(f + 6 * w, d->shift[w], 3 * sizeof(float));
            f[6 * w + 3] = d->turn[w][0];
            f[6 * w + 4] = d->turn[w][1];
            f[6 * w + 5] = d->set[w];
        }
        f[24] = d->time;
        memcpy(f + 25, &d->semi, sizeof(d->semi));
        memcpy(f + 26, &d->cut, sizeof(d->cut));
        if (s >= 0) replay_hub(g_clock, s, f);
        hub_entry_of(&e, f);
        hub_hist_put(car, &e);
    }
}

int race_net_hubs(int car, NetDamage *d) {
    const HubHist *h;
    const HubEntry *e;
    int w, any = 0;
    if (car + 2 < 0 || car + 2 >= g_hub_hist_n || !d) return 0;
    h = &g_hub_hist[car + 2];
    if (h->n <= 0) return 0;
    e = &h->e[h->n - 1];
    memset(d, 0, sizeof(*d));
    d->kind = 1;
    d->time = e->t;
    for (w = 0; w < 4; w++) {
        memcpy(d->shift[w], e->shift[w], sizeof(d->shift[w]));
        d->turn[w][0] = e->turn[w][0];
        d->turn[w][1] = e->turn[w][1];
        d->set[w] = e->set[w];
        any |= e->set[w] != 0;
    }
    d->semi = e->semi;
    d->cut = e->cut;
    return any || e->semi || e->cut;
}

/* A replay's event of a car's hubs: its floats, the time last. */
static void hub_replayed(int car, const void *data, int size) {
    float f[REPLAY_HUB_FLOATS];
    HubEntry e;
    if (car < 0 || size < 25 * (int)sizeof(float)) return;
    memset(f, 0, sizeof(f));
    memcpy(f, data, size < (int)sizeof(f) ? (size_t)size : sizeof(f));
    hub_entry_of(&e, f);
    hub_hist_put(car, &e);
}

/* The halves the air tore off car at or before the time t, 2 bits a piece (bit 0 its low half, bit 1 its high half): a half
   torn off still lies on the track as its object once a repair put the piece back (as the game's pieces knocked off, until
   Parts Duration, spec_circuits 10.6). */
unsigned hub_hist_cut_by(int car, float t) {
    const HubHist *h;
    unsigned cut = 0;
    int at;
    if (car + 2 < 0 || car + 2 >= g_hub_hist_n) return 0;
    h = &g_hub_hist[car + 2];
    for (at = 0; at < h->n && h->e[at].t <= t; at++) cut |= h->e[at].cut;
    return cut;
}

/* ---- The soft pieces' records (PORTING "Soft pieces in the replays and at the monitor (port choice)") ---- Each car's
   records of its soft pieces (spin.h spin_car_soft_capture), by its draw id (index id + 2) and within it by the
   record's key (its group and kind), in the order of their times: the live drawing's, kept for the session's instant
   replays (in the car and at the monitor) and written by the recorder (replay_soft); a file's, read at once when it
   opens (race_replay_map). A replay draws them (spin_car_soft_play): an instant replay always, a file when it carries
   them (a marker, group SOFT_REC_MARK, written at the start of each recorded session); a file without them (an older
   one) runs the panels again on its cars. */
typedef struct SoftRecRef {
    float t;
    int off, size;
} SoftRecRef;
typedef struct SoftKey {
    int key, n, cap;
    SoftRecRef *e;
} SoftKey;
typedef struct SoftHist {
    SoftKey *k;
    int nk, capk;
    unsigned char *pool;
    size_t used, cap;
} SoftHist;
static SoftHist *g_soft_hist;
static int g_soft_hist_n;
static int g_soft_tl;         /* the file played carries the records */
/* A record's pieces read back from a file, by slot (replay_soft). */
typedef struct SoftAsm {
    int seq, count, size;
    unsigned have;
    unsigned char b[15 * REPLAY_SOFT_PIECE];
} SoftAsm;
static SoftAsm *g_soft_asm;
/* Two records in a row bracket the state's motion between them (a still spell ends with its last record written again,
   spin.c SNAP_GAP_STILL): the panels are carried from the first toward the second; further apart than this (a file
   whose records were cut), the first is held. */
#define SOFT_REC_SPAN 1.0f

static void soft_hist_clear(void) {
    int i, k;
    for (i = 0; i < g_soft_hist_n; i++) {
        for (k = 0; k < g_soft_hist[i].nk; k++) g_soft_hist[i].k[k].n = 0;
        g_soft_hist[i].used = 0;
    }
    g_soft_tl = 0;
    if (g_soft_asm) memset(g_soft_asm, 0, (size_t)256 * sizeof(SoftAsm));
}

/* The records kept (port tool, the log): their count and bytes. */
static void soft_hist_size(unsigned *recs, size_t *bytes) {
    int i, k;
    *recs = 0;
    *bytes = 0;
    for (i = 0; i < g_soft_hist_n; i++) {
        for (k = 0; k < g_soft_hist[i].nk; k++) {
            *recs += (unsigned)g_soft_hist[i].k[k].n;
            *bytes += (size_t)g_soft_hist[i].k[k].cap * sizeof(SoftRecRef);
        }
        *bytes += g_soft_hist[i].cap;
    }
}

static void soft_hist_put(int car, const unsigned char *rec, int size) {
    SoftHist *h;
    SoftKey *sk = 0;
    float t;
    int idx = car + 2, key, k, at;
    if (idx < 0 || size < 8 || rec[1] == SOFT_REC_MARK) return;
    if (idx >= g_soft_hist_n) {
        int n = idx + 1 > 2 * g_soft_hist_n ? idx + 1 : 2 * g_soft_hist_n;
        SoftHist *grown = realloc(g_soft_hist, (size_t)n * sizeof(SoftHist));
        if (!grown) return;
        memset(grown + g_soft_hist_n, 0, (size_t)(n - g_soft_hist_n) * sizeof(SoftHist));
        g_soft_hist = grown;
        g_soft_hist_n = n;
    }
    h = &g_soft_hist[idx];
    key = SPIN_SOFT_KEY(rec);
    for (k = 0; k < h->nk && !sk; k++) {
        if (h->k[k].key == key) sk = &h->k[k];
    }
    if (!sk) {
        if (h->nk >= h->capk) {
            int cap = h->capk ? 2 * h->capk : 16;
            SoftKey *grown = realloc(h->k, (size_t)cap * sizeof(SoftKey));
            if (!grown) return;
            h->k = grown;
            h->capk = cap;
        }
        sk = &h->k[h->nk++];
        memset(sk, 0, sizeof(*sk));
        sk->key = key;
    }
    if (h->used + (size_t)size > h->cap) {
        size_t cap = h->cap ? 2 * h->cap : 4096;
        unsigned char *grown;
        while (cap < h->used + (size_t)size) cap *= 2;
        if (!(grown = realloc(h->pool, cap))) return;
        h->pool = grown;
        h->cap = cap;
    }
    if (sk->n >= sk->cap) {
        int cap = sk->cap ? 2 * sk->cap : 16;
        SoftRecRef *grown = realloc(sk->e, (size_t)cap * sizeof(SoftRecRef));
        if (!grown) return;
        sk->e = grown;
        sk->cap = cap;
    }
    memcpy(h->pool + h->used, rec, (size_t)size);
    memcpy(&t, rec + 4, sizeof(t));
    at = sk->n;
    while (at > 0 && sk->e[at - 1].t > t) at--;
    memmove(sk->e + at + 1, sk->e + at, (size_t)(sk->n - at) * sizeof(SoftRecRef));
    sk->e[at].t = t;
    sk->e[at].off = (int)h->used;
    sk->e[at].size = size;
    sk->n++;
    h->used += (size_t)size;
}

/* spin.h SpinSoftGet: car's record of the key at the time t (the last at or before it), the next one and the share of
   the way to it (0 when they are further apart than SOFT_REC_SPAN). */
static int soft_hist_get(void *ctx, int car, int key, float t, const unsigned char **a, int *asize, const unsigned char **b, int *bsize, float *f) {
    const SoftHist *h;
    const SoftKey *sk = 0;
    int k, lo, hi;
    (void)ctx;
    *a = *b = 0;
    *asize = *bsize = 0;
    *f = 0;
    if (car + 2 < 0 || car + 2 >= g_soft_hist_n) return 0;
    h = &g_soft_hist[car + 2];
    for (k = 0; k < h->nk && !sk; k++) {
        if (h->k[k].key == key) sk = &h->k[k];
    }
    if (!sk || !sk->n || sk->e[0].t > t) return 0;
    lo = 0;
    hi = sk->n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (sk->e[mid].t <= t) lo = mid;
        else hi = mid - 1;
    }
    *a = h->pool + sk->e[lo].off;
    *asize = sk->e[lo].size;
    if (lo + 1 < sk->n) {
        float span = sk->e[lo + 1].t - sk->e[lo].t;
        *b = h->pool + sk->e[lo + 1].off;
        *bsize = sk->e[lo + 1].size;
        if (span > 0.0f && span <= SOFT_REC_SPAN) *f = (t - sk->e[lo].t) / span;
        if (*f > 1.0f) *f = 1.0f;
    }
    return 1;
}

/* spin.h SpinSoftPut: a record of the live drawing, kept and recorded. */
static void soft_rec_put(void *ctx, int car, const unsigned char *rec, int size) {
    (void)ctx;
    soft_hist_put(car, rec, size);
    if (car >= 0 && rp_rec_live() && rp_rec_slot(car) >= 0) replay_soft(g_clock, rp_rec_slot(car), rec, size);
}

/* A file's piece of a record (REPLAY_EV_SOFT): put together by slot, then kept for its car (or the file's marker). */
static void soft_rec_piece(int slot, const unsigned char *p, int size) {
    SoftAsm *s;
    int idx, count, room = REPLAY_SOFT_PIECE;
    if (slot < 0 || slot > 255 || size < 3) return;
    if (!g_soft_asm && !(g_soft_asm = calloc(256, sizeof(SoftAsm)))) return;
    s = &g_soft_asm[slot];
    idx = p[1] >> 4;
    count = p[1] & 15;
    if (!count || idx >= count || size - 2 > room) return;
    if (s->seq != p[0] || s->count != count) {
        s->seq = p[0];
        s->count = count;
        s->have = 0;
        s->size = 0;
    }
    memcpy(s->b + idx * room, p + 2, (size_t)(size - 2));
    if (idx == count - 1) s->size = idx * room + size - 2;
    s->have |= 1u << idx;
    if (s->have != (1u << count) - 1u || s->size < 8) return;
    if (s->b[1] == SOFT_REC_MARK) g_soft_tl = 1;
    else soft_hist_put(fx_car_of_slot(slot), s->b, s->size);
    s->have = 0;
    s->count = 0;
}

/* A car's wheels drawn with its hubs at the time drawn: the shift along the car and the turn for the pulled suspension;
   fold (a car drawn without the full physics: the AI's model, a replay) also moves the wheels by the shift, turns them
   by the toe and has them drawn with the camber (spin.h SpinWheels). */
void hub_draw(int car, SpinWheels *wh, int fold) {
    const HubEntry *e = hub_hist_at(car, rp_on() ? (float)replay_time() : g_clock);
    int w, k;
    memset(wh->hub_z, 0, sizeof(wh->hub_z));
    memset(wh->hub_toe, 0, sizeof(wh->hub_toe));
    memset(wh->hub_cam, 0, sizeof(wh->hub_cam));
    wh->hub_fold = 0;
    if (!e) return;
    wh->hub_fold = fold;
    for (w = 0; w < 4; w++) {
        if (e->set[w] == 0) continue;
        wh->hub_z[w] = e->shift[w][2];
        wh->hub_toe[w] = e->turn[w][0];
        wh->hub_cam[w] = e->turn[w][1];
        if (!fold) continue;
        for (k = 0; k < 3; k++) wh->offset[w][k] += e->shift[w][k];
        wh->steer[w] += e->turn[w][0];
    }
}

int race_test_hub_line(int car, char *out, size_t cap) {
    SpinWheels wh;
    float spin[4], c[4][3], r, drag = port_value(PORT_HUB_DRAG_FROM) - port_value(PORT_HUB_DAMAGE_FROM),
                               lock = port_value(PORT_HUB_LOCK_FROM) - port_value(PORT_HUB_DAMAGE_FROM);
    int w, k, body = car == 0 ? 0 : ai_body(car - 1), tread[4] = {0, 0, 0, 0};
    size_t n;
    if (!g_active || (car > 0 && (car - 1 >= ai_count() || !ai_present(car - 1)))) return 0;
    memset(&wh, 0, sizeof(wh));
    if (car == 0) {
        ReplayView rv;
        phys_wheel_spin(spin);
        if (rp_view(-1, &rv)) {
            rp_wheels(&rv, wh.steer, wh.roll, wh.offset);
            memcpy(spin, rv.wheel, sizeof(spin));
        } else {
            phys_wheels(wh.steer, wh.roll, wh.offset);
            wh.full = phys_wheel_axes(wh.axle, wh.up);
        }
    } else {
        car_ai_wheels(car - 1, wh.steer, wh.roll, wh.offset);
        ai_wheel_spin(car - 1, spin, tread);
    }
    hub_draw(car, &wh, !wh.full);
    for (w = 0; w < 4; w++) {
        if (!spin_body_wheel_geom(body, w, c[w], &r)) memset(c[w], 0, sizeof(c[w]));
        for (k = 0; k < 3; k++) c[w][k] += wh.offset[w][k];
    }
    n = (size_t)snprintf(out, cap, "hublog: t %.2f%s car %d wheelbase L %.3f R %.3f track F %.3f R %.3f FL at (%.2f %.2f %.2f) spin %.1f %.1f %.1f %.1f", rp_on() ? replay_time() : g_clock, rp_on() ? " (replay)" : "",
                         car, c[2][2] - c[0][2], c[3][2] - c[1][2], c[0][0] - c[1][0], c[2][0] - c[3][0], c[0][0], c[0][1], c[0][2], spin[0], spin[1], spin[2],
                         spin[3]);
    {
        const HubEntry *e = hub_hist_at(car, rp_on() ? (float)replay_time() : g_clock);
        if (e && e->semi && n < cap) n += (size_t)snprintf(out + n, cap - n, "; pieces hanging %#x", e->semi);
        if (e && e->cut && n < cap) n += (size_t)snprintf(out + n, cap - n, "; halves torn off %#x", e->cut);
        for (w = 0; e && w < 4 && n < cap; w++) {
            if (e->set[w] == 0) continue;
            n += (size_t)snprintf(out + n, cap - n, "; hub %d shift (%+.3f %+.3f) toe %+.2f camber %+.2f deg set %.2f%s", w, e->shift[w][0],
                                  e->shift[w][2], e->turn[w][0] * 57.29578f, e->turn[w][1] * 57.29578f, e->set[w],
                                  e->set[w] >= lock ? " locked" : e->set[w] > drag ? " rubbing" : "");
        }
    }
    return 1;
}

/* Test word "hubwatch" (port tool, main.c; PORTING "Multiplayer: the sound, the damaged AI cars and their hubs"): AI car
   ai while one of its hubs is moved: each hub's set (locked, rubbing), the hub's changes kept so far, and the AI's line. */
int race_test_hub_watch(int ai, char *out, size_t cap) {
    const HubEntry *e;
    const HubHist *h;
    char dbg[900];
    float drag = port_value(PORT_HUB_DRAG_FROM) - port_value(PORT_HUB_DAMAGE_FROM),
          lock = port_value(PORT_HUB_LOCK_FROM) - port_value(PORT_HUB_DAMAGE_FROM);
    size_t n;
    int w, any = 0;
    if (!g_active || ai < 0 || ai >= ai_count() || !(e = hub_hist_at(1 + ai, g_clock))) return 0;
    for (w = 0; w < 4; w++) any |= e->set[w] > 0;
    if (!any) return 0;
    h = &g_hub_hist[1 + ai + 2];
    n = (size_t)snprintf(out, cap, "hubwatch: t=%.1f ai%d changes %d since %.1f", g_clock, ai, h->n, e->t);
    for (w = 0; w < 4 && n < cap; w++) {
        n += (size_t)snprintf(out + n, cap - n, " %s%.2f%s", w ? "" : "sets ", e->set[w],
                              e->set[w] >= lock ? "L" : e->set[w] > drag ? "R" : "");
    }
    if (n < cap && ai_debug_line(ai, dbg, sizeof(dbg))) snprintf(out + n, cap - n, " | %.200s", dbg);
    return 1;
}

void dents_take(void) {
    PhysDent pd;
    while (phys_take_dent(&pd)) {
        int car = pd.grid == AI_GRID_PLAYER ? 0 : pd.grid == AI_GRID_SC ? -2 : 1 + pd.grid - AI_GRID_FIELD, k;
        DeformOp op;
        memset(&op, 0, sizeof(op));
        op.type = pd.type;
        op.time = pd.time;
        for (k = 0; k < 3; k++) {
            op.p[k] = pd.p[k];
            op.v[k] = pd.v[k];
        }
        op.len = sqrtf(op.v[2] * op.v[2] + op.v[1] * op.v[1] + op.v[0] * op.v[0]);
        if (pd.type == DEFORM_DENT) {
            /* The game's message (class 1, sub-type 7), whatever the car: the point, the vector and the time the body
               orders its operations by. */
            if (car >= 0 && rp_rec_live() && rp_rec_slot(car) >= 0) replay_deform(g_clock, rp_rec_slot(car), op.p, op.v, op.time);
            /* The dent severity of the place hit on the player's HUD: the eighth of the turn round the body (car space,
               +x left, +z rear) of (round(atan2(z, x) 4 / pi) + 10) mod 8: 0 front, 1 front left, 2 left, 3 rear left,
               4 rear, 5 rear right, 6 right, 7 front right; 0.35 m or less at least 1, deeper 2. */
            if (car == 0) dent_add(g_zone_dent, op.p, op.len);
        }
        /* The AI cars' bodies with ~Deform AI Cars only (their models keep no tables without it). */
        if (car == 0 || port_on(PORT_DEFORM_AI_CARS)) dent_pend(car, &op);
        if (car >= 0) {
            /* To the other machines when the car is this one's (net.c, protocol 20: the game sends its class 1 events). */
            NetDamage nd;
            memset(&nd, 0, sizeof(nd));
            nd.count = 1;
            nd.op[0].type = (uint8_t)(op.type < 0 || op.type > 2 ? 0 : op.type);
            nd.op[0].time = op.time;
            memcpy(nd.op[0].p, op.p, sizeof(nd.op[0].p));
            memcpy(nd.op[0].v, op.v, sizeof(nd.op[0].v));
            net_damage_local(car, &nd);
        }
    }
    hubs_take();
}

/* Every car's deformation forgotten (a new session). */
void dents_clear(void) {
    phys_dent_clear();
    spin_car_dent_clear(-3);
    g_dent_pend_n = 0;
    hubs_clear();
    soft_hist_clear();
}

/* A replay draws the records of the soft pieces: an instant replay (the live drawing's), a file that carries them. The
   test word "softrerun" (main.c wingshots): the replays run the panels again, as for an older file. */
static int g_soft_rerun;

void race_test_soft_rerun(int on) {
    g_soft_rerun = on != 0;
}

static int soft_play_on(void) {
    return rp_on() && !g_soft_rerun && (g_rp_instant || g_soft_tl);
}
static void soft_frame(float t) {
    float pos[3], rot[9];
    unsigned gone;
    int i, n = ai_count(), play = soft_play_on(), keep = !rp_on() && replay_recording();
    ReplayView v;
    const HubEntry *e;
    if (!port_on(PORT_SOFT_PIECES) && !port_on(PORT_PART_AIR_TEAR)) return;
    spin_soft_clock(t);
    if (keep && !g_soft_marked && rp_rec_live()) {
        /* The file carries the records (race_replay_map): its marker, a record of group SOFT_REC_MARK (the port's event,
           class 7, slot 255), once the recorder has its first pass. */
        unsigned char mark[8] = {1, SOFT_REC_MARK, 0, 0, 0, 0, 0, 0};
        memcpy(mark + 4, &t, sizeof(t));
        g_soft_marked = replay_soft(g_clock, 255, mark, (int)sizeof(mark));
    }
    /* Each car's pieces stepped on its pose at the time drawn, then what changed recorded (the session records: its
       instant replays draw it); in a replay that has the records, each car's pieces made from them. */
    if (!g_no_player) {
        player_shown(pos, rot);
        gone = rp_view(-1, &v) ? 0x3FFFFu & ~v.parts : phys_parts_gone();
        e = hub_hist_at(0, t);
        spin_use_body(0);
        if (play) {
            spin_car_soft_play(0, t, pos, rot, e ? e->semi : 0, gone, e ? e->cut : 0, soft_hist_get, 0);
        } else {
            spin_car_soft(0, t, pos, rot, e ? e->semi : 0, gone, e ? e->cut : 0);
            if (keep) spin_car_soft_capture(0, t, soft_rec_put, 0);
        }
    }
    for (i = 0; i < n; i++) {
        int body = ai_body(i);
        if (body < 0 || !ai_present(i)) continue;
        car_ai_pose(i, pos, rot);
        gone = rp_view(i, &v) ? 0x3FFFFu & ~v.parts : ai_parts_gone(i);
        e = hub_hist_at(1 + i, t);
        spin_use_body(body);
        if (play) {
            spin_car_soft_play(1 + i, t, pos, rot, e ? e->semi : 0, gone, e ? e->cut : 0, soft_hist_get, 0);
        } else {
            spin_car_soft(1 + i, t, pos, rot, e ? e->semi : 0, gone, e ? e->cut : 0);
            if (keep) spin_car_soft_capture(1 + i, t, soft_rec_put, 0);
        }
    }
    spin_use_body(0);
    {
        /* Port tool (log): every second of the clock while a lattice is on; the records made and kept. */
        static float last_t = -1.0f;
        if (fabsf(t - last_t) >= 1.0f) {
            char line[600];
            unsigned made, made_bytes, kept, rec_us;
            size_t kept_bytes;
            size_t len;
            last_t = t;
            spin_soft_report(line, sizeof(line));
            spin_soft_rec_report(&made, &made_bytes, &rec_us);
            soft_hist_size(&kept, &kept_bytes);
            len = strlen(line);
            if (kept && len < sizeof(line))
                snprintf(line + len, sizeof(line) - len, "; records %u made (%u bytes), %u kept (%u KiB), %.2f ms%s", made, made_bytes, kept,
                         (unsigned)((kept_bytes + 1023) / 1024), (double)rec_us / 1000.0, play ? ", the replay drawn from them" : "");
            if (!strstr(line, " 0 pieces on") || !strstr(line, "(objects 0), 0 panels off") || made) glview_log(line);
        }
    }
}

void dents_frame(void) {
    float t = rp_on() ? (float)replay_time() : g_clock;
    int i, n = ai_count();
    /* In a replay drawn from the records of the soft pieces, a dent kicks no panel (the records hold what it did). */
    spin_soft_play(soft_play_on());
    for (i = 0; i < g_dent_pend_n; i++) {
        const DentPend *d = &g_dent_pend[i];
        int body = dent_body(d->car), off = 0;
        if (body < 0) continue;
        spin_use_body(body);
        if (d->op.type != DEFORM_DENT) off = spin_car_dent_off(d->car);
        spin_car_dent(d->car, &d->op);
        if (d->op.type != DEFORM_DENT) {
            /* A repair (port tool, the log): the drawn body's vertices away from their rest places before and after. */
            char line[200];
            snprintf(line, sizeof(line), "dents: car %d %s (type %d) at %.2f s: %d vertices of its drawn body off their rest places before, %d after",
                     d->car, d->op.type == DEFORM_REPAIR ? "full repair" : "trim to 7.5 cm", d->op.type, (double)d->op.time, off,
                     spin_car_dent_off(d->car));
            glview_log(line);
        }
        g_dent_seen++;
    }
    g_dent_pend_n = 0;
    for (i = 0; i < g_hub_pend_n; i++) hub_hist_put(g_hub_pend[i].car, &g_hub_pend[i].e);
    g_hub_pend_n = 0;
    /* Each body at the time drawn; the hulls with them (an instant replay going back makes them again too, as the
       game's meshes are one). */
    spin_use_body(0);
    spin_car_dent_time(0, t);
    for (i = 0; i < n; i++) {
        int body = ai_body(i);
        if (body < 0) continue;
        spin_use_body(body);
        spin_car_dent_time(1 + i, t);
    }
    if (ai_sc_body() >= 0) {
        spin_use_body(ai_sc_body());
        spin_car_dent_time(-2, t);
    }
    spin_use_body(0);
    phys_dent_time(t);
    soft_frame(t);
    if (g_dent_seen && fabsf(CLK24(g_clock - g_dent_log_t)) >= 1.0f) {
        char line[300], hull[96];
        int cars, ops;
        unsigned bytes;
        g_dent_log_t = g_clock;
        g_dent_seen = 0;
        spin_dent_report(line, sizeof(line));
        phys_dent_stats(&cars, &ops, &bytes);
        snprintf(hull, sizeof(hull), "; hulls: %d cars dented, %d operations kept, %u KiB", cars, ops, (bytes + 1023u) / 1024u);
        if (strlen(line) + strlen(hull) < sizeof(line)) strcat(line, hull);
        glview_log(line);
    }
}

/* The game's events of a playback beyond the effects'. */
static void rp_event_more(int slot, int kind, const void *data, int size) {
    /* The weather and the clouds' maps act in a file's playback only (not in an instant replay). */
    int file = g_rp_replay_mode && !g_rp_instant;
    if (kind == REPLAY_EV_WEATHER && size >= 14) {
        if (file) weather_replay_state(data);
        return;
    }
    if (kind == REPLAY_EV_WEATHER_SEED) {
        if (file) weather_seed_replayed(data, size);
        return;
    }
    if (kind == REPLAY_EV_SKY && size >= 2) {
        char s[32], r[32];
        const char *p = data;
        size_t a = strnlen(p, (size_t)size);
        if (!file || (int)a + 1 >= size) return;
        str_copy(s, sizeof(s), p);
        str_copy(r, sizeof(r), p + a + 1);
        track_cloud_maps_set(s, r);
        return;
    }
    if (kind == REPLAY_EV_LIGHTNING) {
        /* The track's flash value: set, read by nothing in 1.255. */
        return;
    }
    if (kind == REPLAY_EV_THUNDER && size >= (int)sizeof(float)) {
        /* The thunder (class 2, 1): one of the three sounds drawn by the game's rand(), at the byte's volume. */
        float v;
        memcpy(&v, data, sizeof(v));
        sound_thunder(game_rand() % 3 + 1, v);
        return;
    }
    if (kind == REPLAY_EV_REPAIR && size >= (int)(sizeof(float) + sizeof(int))) {
        /* A repair at the stop (class 5): the dents brought down to 1 and the body's trim (its list's operation of type
           1, every vertex within 7.5 cm of its rest place), whatever the level. Its time: the message's (the game's is
           the message memory's past the header, undefined). */
        int car = fx_car_of_slot(slot), z;
        DeformOp op;
        if (car < 0 || car > RP_CARS) return;
        for (z = 0; z < 8; z++) g_rp_dent[car][z] = g_rp_dent[car][z] > 1 ? 1 : g_rp_dent[car][z];
        memset(&op, 0, sizeof(op));
        op.type = DEFORM_TRIM;
        op.time = (float)replay_event_time();
        if (car == 0 || port_on(PORT_DEFORM_AI_CARS)) dent_pend(car, &op);
        return;
    }
    if (kind == REPLAY_EV_VEHICLE + 8) {
        /* A car reset in its garage (the return to the monitor, the getting in; class 1, sub-type 8) read back (as
           live): the body's full repair (type 2, every vertex at its rest place) and its eight dents at 0. Its time:
           the payload's float, the reset's clock (written past the header); the element's time for an older port file,
           which has no payload. */
        int car = fx_car_of_slot(slot);
        DeformOp op;
        if (car < 0 || car > RP_CARS) return;
        memset(g_rp_dent[car], 0, sizeof(g_rp_dent[car]));
        memset(&op, 0, sizeof(op));
        op.type = DEFORM_REPAIR;
        op.time = (float)replay_event_time();
        if (size >= (int)sizeof(float)) memcpy(&op.time, data, sizeof(float));
        if (car == 0 || port_on(PORT_DEFORM_AI_CARS)) dent_pend(car, &op);
        return;
    }
    if (kind == REPLAY_EV_HUB) {
        /* A car's hubs (~Hub Damage, the port's event). */
        hub_replayed(fx_car_of_slot(slot), data, size);
        return;
    }
    if (kind == REPLAY_EV_SPARKS && size >= (int)(7 * sizeof(float))) {
        /* A deformation of the body (class 1), whatever the car: its dent's place, and its body's operation (the point
           and the vector as the message carries them, the key it orders them by; an operation already in its list is
           not done again). */
        const float *d = data;
        int car = fx_car_of_slot(slot), k;
        DeformOp op;
        if (car < 0 || car > RP_CARS) return;
        memset(&op, 0, sizeof(op));
        op.type = DEFORM_DENT;
        op.time = d[6];
        for (k = 0; k < 3; k++) {
            op.p[k] = d[k];
            op.v[k] = d[3 + k];
        }
        op.len = sqrtf(op.v[2] * op.v[2] + op.v[1] * op.v[1] + op.v[0] * op.v[0]);
        dent_add(g_rp_dent[car], d, op.len);
        if (op.len > 0.0f && (car == 0 || port_on(PORT_DEFORM_AI_CARS))) dent_pend(car, &op);
        return;
    }
}

/* Session end: saved for a race or with Save All Replay Sessions. */
void rp_end(void) {
    if (replay_recording()) replay_end(race_session_is_race(), 0);
}

/* The car the cameras follow: ours, or on the monitor the AI picked in the list. */
float g_fpos[3], g_frot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, g_fspeed;
int g_follow_ai = -1;
int g_monitor_seen; /* the monitor picture was drawn last frame */
int g_cam_now;      /* camera of the picture being drawn */
/* The game time the steps gave the cameras since their last tick (signed while a replay plays backward), and the lead of
   the followed car's drawn pose at that tick (cameras_frame). */
float g_cam_pending, g_cam_lead;

/* Test word "watchcar=N" (port tool, the trailer's pictures): the cameras follow AI car N while it is present, in the
   car as at the monitor (-1: the game's choice). */
int g_test_watch = -1;

void race_test_watch(int ai) {
    g_test_watch = ai;
}

/* Test word "carlog" (port tool, the trailer's pictures: where a car leaves the road): every quarter of a second of a
   session, each car's speed and place (the player's as "car -1"), and the pieces knocked off as they appear. Reads only. */
static int g_test_carlog, g_carlog_frames, g_carlog_pieces;

void race_test_carlog(int on) {
    g_test_carlog = on;
}

void race_test_carlog_frame(void) {
    char line[200];
    int i, n;
    if (!g_test_carlog || !g_active || (g_carlog_frames++ % 15) != 0) return;
    if (g_driving) {
        float p[3], r[9], v[3];
        phys_body(p, r, v);
        snprintf(line, sizeof(line), "carlog: t %.2f car -1 %.1f m/s at %.1f %.2f %.1f", (double)g_clock, (double)sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]),
                 (double)p[0], (double)p[1], (double)p[2]);
        glview_log(line);
    }
    for (i = 0; i < ai_count(); i++) {
        int laps;
        float best, prog, spd, p[3], r[9];
        if (!ai_present(i)) continue;
        car_ai_pose(i, p, r);
        ai_timing(i, &laps, &best, &prog, &spd);
        snprintf(line, sizeof(line), "carlog: t %.2f car %d %.1f m/s at %.1f %.2f %.1f lap %d", (double)g_clock, i, (double)spd, (double)p[0], (double)p[1], (double)p[2], laps);
        glview_log(line);
    }
    n = objects_drawn_count();
    for (i = g_carlog_pieces; i < n; i++) {
        int car, type, index, shadow;
        float p[3], r[9];
        if (!objects_drawn_piece(i, &car, &type, &index, &shadow, p, r)) continue;
        snprintf(line, sizeof(line), "carlog: t %.2f piece %d of car key %d type %d at %.1f %.2f %.1f", (double)g_clock, i, car, type, (double)p[0], (double)p[1], (double)p[2]);
        glview_log(line);
    }
    if (n > g_carlog_pieces) g_carlog_pieces = n;
}

/* Test word "wheelgap" (port tool): every second of a session, the safety car and each AI car drawn within 40 m of it,
   as the frame draws them: its body's height over the ground under it, then per wheel (LF RF LR RR) the lowest point
   of the drawn tyre over the ground under its centre (the model's wheel centre moved by the drawn hub offset, less the
   tyre's radius) and, in parentheses, that hub offset's height. Reads the drawing's state only. */
static int g_test_wheelgap;
static double g_wheelgap_t = -1.0;

void race_test_wheelgap(int on) {
    g_test_wheelgap = on;
}

static void wheelgap_line(const char *who, int body, const float pos[3], const float rot[9], const float off[4][3]) {
    char line[320];
    float gy = 0;
    int k, n;
    track_height_draw(pos[0], pos[2], pos[1] + 2.0f, &gy, 0);
    n = snprintf(line, sizeof(line), "wheelgap: t %.2f %s at %.1f %.1f: body %.3f over the ground; tyres", g_clock, who,
                 (double)pos[0], (double)pos[2], (double)(pos[1] - gy));
    for (k = 0; k < 4 && n > 0 && (size_t)n < sizeof(line); k++) {
        float c[3], r, w[3], wy = 0;
        int a;
        if (!spin_body_wheel_geom(body, k, c, &r)) continue;
        for (a = 0; a < 3; a++) {
            w[a] = pos[a] + rot[a] * (c[0] + off[k][0]) + rot[3 + a] * (c[1] + off[k][1]) + rot[6 + a] * (c[2] + off[k][2]);
        }
        track_height_draw(w[0], w[2], w[1] + 2.0f, &wy, 0);
        n += snprintf(line + n, sizeof(line) - (size_t)n, " %.3f (%.3f)", (double)(w[1] - r - wy), (double)off[k][1]);
    }
    glview_log(line);
}

void race_test_wheelgap_frame(void) {
    char who[32];
    int i;
    if (!g_test_wheelgap || !g_active || !g_dp.sc_on || (g_clock >= g_wheelgap_t && g_clock - g_wheelgap_t < 1.0)) return;
    g_wheelgap_t = g_clock;
    wheelgap_line("safety car", g_dp.sc_body, g_dp.sc_pos, g_dp.sc_rot, g_dp.sc_wheels.offset);
    for (i = 0; i < g_dp.ncars; i++) {
        const DrawCar *c = &g_dp.car[i];
        float dx = c->pos[0] - g_dp.sc_pos[0], dz = c->pos[2] - g_dp.sc_pos[2];
        if (dx * dx + dz * dz > 40.0f * 40.0f) continue;
        snprintf(who, sizeof(who), "ai%d", c->ai);
        wheelgap_line(who, c->body, c->pos, c->rot, c->wheels.offset);
    }
}

/* ---------- replay playback (spec_replay 5 and 6) ---------- */

/* Our car's pose at the replay time (the physics keeps its own state, given back at the end). */
static void rp_pose_player(void) {
    ReplayView v;
    if (rp_view(-1, &v)) {
        memcpy(g_pos, v.pos, sizeof(g_pos));
        memcpy(g_rot, v.rot, sizeof(g_rot));
    }
}

/* Events of the frames crossed: a body impact of the followed car is heard. */
static void rp_event(int slot, int kind, const void *data, int size) {
    if (kind == REPLAY_EV_VEHICLE + 2 && size >= 6) {
        /* A car's compact state (spec_effets_restants 2.3: the game's vehicle event, class 1 / 2, 6 or 16 bytes). */
        int c = fx_car_of_slot(slot);
        if (c >= 0 && c <= RP_CARS) {
            memset(g_fx_rp_state[c], 0, VFX_STATE);
            memcpy(g_fx_rp_state[c], data, (size_t)(size < VFX_STATE ? size : VFX_STATE));
            g_fx_rp_on[c] = 1;
        }
        return;
    }
    if (kind == REPLAY_EV_VEHICLE) {
        /* A backfire (spec_effets 7.2): played on the car of the replay, its sound if it is the one heard. */
        int c = fx_car_of_slot(slot);
        if (c >= 0) vfx_backfire(c, replay_time());
        return;
    }
    if (kind == REPLAY_EV_WALLSKID && size >= 28) {
        float w[7];
        memcpy(w, data, sizeof(w));
        vfx_wallskid(replay_time(), w, w + 3, w[6]);
        return;
    }
    if (kind >= REPLAY_EV_OBJECT && kind < REPLAY_EV_OBJECT + OBJ_TYPES) {
        /* A free object's state (spec_circuits 4.8). */
        objects_replay_event(kind - REPLAY_EV_OBJECT, data, size, replay_time(), 0);
        return;
    }
    if (kind == REPLAY_EV_CHUNK) {
        /* A piece's half the air tore off (~Part Torn Off By The Air, the port's event). */
        objects_replay_chunk(data, size, replay_time(), 0);
        return;
    }
    if (kind == REPLAY_EV_IMPACT && size >= 16 && slot == rp_slot(g_follow_ai)) {
        float v;
        memcpy(&v, (const char *)data + 12, sizeof(v));
        if (v > g_rp_impact) g_rp_impact = v;
        return;
    }
    if (kind == REPLAY_EV_CONTACT && size >= (int)(4 * sizeof(float))) {
        /* A vehicle's sound (class 2, sub-type 0 on a replayed vehicle): its number, priority, volume and pitch, asked
           on that car. */
        const float *c = data;
        int car = fx_car_of_slot(slot);
        if (car >= 0) sound_vehicle_ask(car, (int)c[0], (int)c[1], c[2], c[3]);
        return;
    }
    rp_event_more(slot, kind, data, size);
}

/* A replayed car's tyre sounds (spec_son 3.5): per wheel, how close it is to the ground (10 x (ground + radius + 0.05 -
   the wheel's height), held to 0..1), the rolling and skid sounds of the block under it, and the hard-skid intensity
   of its recorded state (bits 3..5 of the wheel's byte, over 7; spec_effets 3.3). */
static void rp_tyre_sound(int car, const ReplayView *v, int roll[4], int skid[4], float contact[4], float hard[4]) {
    tyre_sound_at(car == 0 ? 0 : ai_body(car - 1), v->pos, v->rot, v->susp, car >= 0 && car <= RP_CARS && g_fx_rp_on[car] ? g_fx_rp_state[car] : 0,
                  roll, skid, contact, hard);
}

/* The followed car heard from its recorded state (engine, pedals, speed), as the game rebuilds these sounds. */
static void rp_car_sound(float dt) {
    SoundCarState s;
    ReplayView v;
    AiDash ad;
    int ai = g_follow_ai, k, dash = ai >= 0 && ai_dash(ai, &ad);
    if (!rp_view(ai, &v)) return;
    memset(&s, 0, sizeof(s));
    sound_car_watch(dash ? ad.veh_file : 0);
    s.rpm = v.engine * 9.5492966f;
    s.idle_rpm = dash && ad.idle_rpm > 0 ? ad.idle_rpm : phys_idle_rpm();
    s.max_rpm = dash && ad.rev_limit > 0 ? ad.rev_limit : phys_rev_limit();
    s.throttle = v.throttle;
    s.brake = v.brake;
    s.speed = sqrtf(v.vel[0] * v.vel[0] + v.vel[1] * v.vel[1] + v.vel[2] * v.vel[2]);
    s.gear = v.gear;
    sound_gear_owner(1 + ai, s.gear);
    /* A file with the game's vehicle sounds (class 2, 0) gives its gear changes and hits as events (rp_event): as in the
       game, whose replayed vehicles run no gearbox, none is made from the recorded gear or the port's impacts. */
    s.shifted_up = !replay_vehicle_sounds() && s.gear > g_sound_gear;
    s.shifted_down = !replay_vehicle_sounds() && s.gear < g_sound_gear;
    g_sound_gear = s.gear;
    for (k = 0; k < 4; k++) {
        s.wheel_speed[k] = s.speed;
        s.load[k] = (dash && ad.mass > 0 ? ad.mass : g_mass) * 2.45f;
    }
    if (replay_vehicle_sounds()) g_rp_impact = 0;
    s.impact = g_rp_impact;
    s.impact_impulse = g_rp_impact * g_mass;
    s.impact_kind = SOUND_HIT_WALL;
    g_rp_impact = 0;
    s.inside = race_camera_inside();
    s.non_player = ai >= 0 && !s.inside;
    /* A replayed car (spec_son 3.5): its vehicle, its place, its wheels' spins; its tyres from its recorded state. */
    s.car = 1 + ai;
    s.replayed = 1;
    if (dash && !sound_other_loaded(s.car, ad.veh_file)) other_sound_load(ai, ad.veh_file);
    memcpy(s.pos, v.pos, sizeof(s.pos));
    memcpy(s.rot, v.rot, sizeof(s.rot));
    memcpy(s.vel, v.vel, sizeof(s.vel));
    for (k = 0; k < 4; k++) s.wheel_spin[k] = v.wheel[k];
    rp_tyre_sound(1 + ai, &v, s.roll_id, s.skid_id, s.rp_contact, s.rp_skid);
    fx_sounds(&s, 1 + ai);
    sound_car_update(&s, dt);
    {
        /* The other replayed cars: engine and tyres from their recorded states. */
        int i, n = ai_count();
        for (i = -1; i < n; i++) {
            ReplayView o;
            SoundOther so;
            AiDash od;
            if (i == ai || !rp_view(i, &o)) continue;
            memset(&so, 0, sizeof(so));
            if (i >= 0) {
                if (!ai_dash(i, &od)) continue;
                if (!sound_other_loaded(1 + i, od.veh_file)) other_sound_load(i, od.veh_file);
                so.idle_rpm = od.idle_rpm;
                so.max_rpm = od.rev_limit;
            } else {
                so.idle_rpm = phys_idle_rpm();
                so.max_rpm = phys_rev_limit();
            }
            so.present = 1;
            memcpy(so.pos, o.pos, sizeof(so.pos));
            memcpy(so.vel, o.vel, sizeof(so.vel));
            so.rpm = o.engine * 9.5492966f;
            so.throttle = o.throttle;
            so.gear = o.gear;
            so.backfire = vfx_take_backfire_sound(1 + i);
            so.fire = vfx_fire(1 + i);
            so.replayed = 1;
            so.silent_shifts = replay_vehicle_sounds();
            rp_tyre_sound(1 + i, &o, so.roll_id, so.skid_id, so.rp_contact, so.rp_skid);
            sound_other(1 + i, &so);
        }
    }
    sound_field_frame(dt);
}

void rp_instant_end(void) {
    replay_instant_close();
    g_rp_instant = 0;
    /* The session's pause flag as the replay found it: a paused session's sounds paused with it (the instant replay
       chosen in the menu of Escape, which leaves the session paused). */
    if (g_paused) sound_pause_car(1);
    /* The objects as they were when the replay began; the soft pieces too (the replay drew their records). */
    objects_restore();
    objects_record(1);
    spin_soft_restore();
    /* The camera of the moment the replay began comes back, and our car's live pose. */
    g_camera = g_rp_saved_cam[0];
    g_vcam = g_rp_saved_cam[1];
    g_drive_k = g_rp_saved_cam[2];
    g_onboard = g_rp_saved_cam[3];
    g_spectator = g_rp_saved_cam[4];
    g_tcam_cur = g_rp_saved_cam[5];
    g_drone = g_rp_saved_drone;
    if (g_driving) {
        /* In the car the watched car and the free view's switch come back too (the camera commands of the replay may
           have moved them, race_commands_frame); the switch set again puts the free view's angles and offsets to
           zero. */
        g_drive_watch = g_rp_saved_watch;
        free_view_set(g_rp_saved_free);
    }
    refresh_pose();
    g_eye_valid = 0;
    g_lc_valid = 0;
    g_tc_reset = 1;
}

void rp_instant_step(const RaceInput *in, float dt) {
    g_rear_look = 0;
    if (in->driving_cameras && !camera_director_armed()) press_driving();
    if (in->onboard_cameras && !camera_director_armed()) press_onboard();
    if (in->swingman_camera && !camera_director_armed()) press_swingman();
    if (in->spectator_cameras && !camera_director_armed()) press_spectator();
    if (in->tracking_cameras && !camera_director_armed()) press_tracking();
    {
        double before = replay_time();
        replay_step(dt, rp_event);
        if (replay_instant_state() == 3) {
            rp_instant_end();
            return;
        }
        /* The sky shows the replayed moment's time of day; the weather itself waits (the session is paused). */
        weather_view_time(replay_time());
        rp_objects_step(dt);
        rp_pose_player();
        fx_replay(dt);
        follow_set(0);
        cameras_replay_pending(before);
    }
    rp_car_sound(dt);
}

/* The active camera as the studio keeps it (spec_replay 9.3): the camera manager's group (1, 2, 4, 8 a group of the
   track's cameras, 9 their cycle; 11 nose, 12 cockpit, 13 TV cockpit, 14 onboard, 15 swingman), the camera's name, the
   watched car's slot. */
static void rp_camera_now(StudioCamera *c) {
    memset(c, 0, sizeof(*c));
    if (g_camera == CAM_TRACKSIDE) {
        c->group = g_tmode;
        if (g_tcam_cur >= 0 && g_tcam_cur < g_tcam_count) str_copy(c->name, sizeof(c->name), g_tcam[g_tcam_cur].name);
    } else {
        const LocalCam *lc = g_camera == CAM_SWINGMAN ? local_cam("SWINGMAN") : attached_cam(g_camera);
        c->group = g_camera == CAM_NOSE ? 11 : g_camera == CAM_COCKPIT ? 12 : g_camera == CAM_TV_COCKPIT ? 13 : g_camera == CAM_ONBOARD ? 14 : 15;
        if (lc) str_copy(c->name, sizeof(c->name), lc->name);
    }
    c->target = rp_slot(g_watch >= 0 && g_watch < ai_count() ? g_watch : -1);
}

/* A clip's camera made the active one (each frame of the studio's picture): its group; its camera by name when the view
   is on the track's cameras; its car. */
static void rp_camera_apply(const StudioCamera *c) {
    int i, n = ai_count();
    if (c->group >= 11 && c->group <= 15) {
        static const int cam_of[5] = {CAM_NOSE, CAM_COCKPIT, CAM_TV_COCKPIT, CAM_ONBOARD, CAM_SWINGMAN};
        if (g_camera != cam_of[c->group - 11]) {
            set_vehicle_view(cam_of[c->group - 11]);
            g_lc_valid = 0;
        }
    } else if (c->group == 1 || c->group == 2 || c->group == 4 || c->group == 8 || c->group == 9) {
        if (g_tcam_count > 0 && (g_camera != CAM_TRACKSIDE || g_tmode != c->group)) {
            g_camera = CAM_TRACKSIDE;
            g_tmode = c->group;
            g_tmask = c->group == 9 ? 1 : c->group;
            g_tc_reset = 1;
        }
        if (g_camera == CAM_TRACKSIDE && c->name[0] && (g_tcam_cur < 0 || strcasecmp(g_tcam[g_tcam_cur].name, c->name) != 0)) {
            for (i = 0; i < g_tcam_count; i++) {
                if (strcasecmp(g_tcam[i].name, c->name) == 0) {
                    g_tcam_cur = i;
                    g_tc_reset = 1;
                    break;
                }
            }
        }
    }
    if (c->target != rp_slot(g_watch >= 0 && g_watch < n ? g_watch : -1)) {
        if (c->target == rp_slot(-1)) g_watch = -1;
        for (i = 0; i < n && i < RP_CARS; i++) {
            if (rp_slot(i) == c->target) g_watch = i;
        }
    }
}

/* REPLAYCHANGEVEHICLE in a file's studio: the next car, then the active camera is the current clip's. */
void race_studio_camera_to_clip(void) {
    StudioCamera c;
    if (!race_replay_mode_on()) return;
    rp_camera_now(&c);
    studio_camera_changed(&c);
}

void race_studio_camera_now(StudioCamera *out) {
    rp_camera_now(out);
}

/* The clips' pictures on the studio's timeline (spec_replay 9.9, 16.5): each clip a render target the size of its box
   on the screen, where the scene is drawn with the clip's camera at the replay's current time; made again when the clip
   is marked modified or its box's size changes by more than half. The menus ask for them while they are drawn
   (race_studio_thumb: the box, the clip's camera of the moment) and they are drawn at the start of the next frame,
   before the main view (race_studio_thumbs_exec), the way the rear view is; a place no clip asked for in a frame is
   freed. Targets like the others: a lost device makes them again cleared (the Vulkan backend), and they come back at
   the clip's next change, by the game's rule. */
#define RP_THUMBS 64
static struct {
    GlTarget t;
    StudioCamera cam;
    int taken, made, used, pending, w, h;
} g_thumb[RP_THUMBS];

unsigned race_studio_thumb(int clip, int w, int h) {
    int id = studio_clip_thumb(clip), k;
    if (w <= 0 || h <= 0) return 0;
    if (id < 1 || id > RP_THUMBS || !g_thumb[id - 1].taken) {
        for (k = 0; k < RP_THUMBS && g_thumb[k].taken; k++) {
        }
        if (k >= RP_THUMBS) return 0;
        memset(&g_thumb[k], 0, sizeof(g_thumb[k]));
        g_thumb[k].taken = 1;
        g_thumb[k].pending = 1;
        id = k + 1;
        studio_clip_set_thumb(clip, id);
    }
    k = id - 1;
    g_thumb[k].used = 1;
    g_thumb[k].w = w;
    g_thumb[k].h = h;
    studio_clip_cam(clip, &g_thumb[k].cam);
    if (studio_clip_take_dirty(clip)) g_thumb[k].pending = 1;
    if (g_thumb[k].made && (abs(w - g_thumb[k].t.w) * 2 > g_thumb[k].t.w || abs(h - g_thumb[k].t.h) * 2 > g_thumb[k].t.h)) g_thumb[k].pending = 1;
    return g_thumb[k].made ? g_thumb[k].t.tex : 0;
}

static void thumb_free(int k) {
    int i, n = studio_clip_count();
    if (g_thumb[k].made) glview_target_free(&g_thumb[k].t);
    memset(&g_thumb[k], 0, sizeof(g_thumb[k]));
    for (i = 0; i < n; i++) {
        if (studio_clip_thumb(i) == k + 1) studio_clip_set_thumb(i, 0);
    }
}

/* The studio's thumbnails, for each picture to make: the clip's camera made the active one, the cameras' pass, the
   scene drawn into the target (its shadow maps and reflection maps first, as before any view), then the camera of the
   clip that holds the current time made the active one again. */
void race_studio_thumbs_exec(void) {
    static unsigned targets_epoch;
    StudioCamera before, cur;
    int k, any = 0;
    if (gfx_targets_epoch() != targets_epoch) {
        /* The targets' pictures lost (the PC's device made again: cleared): every picture made again. */
        targets_epoch = gfx_targets_epoch();
        for (k = 0; k < RP_THUMBS; k++) {
            if (g_thumb[k].made) g_thumb[k].pending = 1;
        }
    }
    for (k = 0; k < RP_THUMBS; k++) {
        if (!g_thumb[k].taken) continue;
        if (!g_thumb[k].used) {
            thumb_free(k);
            continue;
        }
        g_thumb[k].used = 0;
        if (g_thumb[k].pending) any = 1;
    }
    if (!any || !g_active || !replay_file_active() || !race_monitor_visible()) return;
    rp_camera_now(&before);
    g_cam_thumbs = 1;
    for (k = 0; k < RP_THUMBS; k++) {
        GlTarget *t = &g_thumb[k].t;
        uint64_t t0 = prof_now();
        if (!g_thumb[k].taken || !g_thumb[k].pending) continue;
        g_thumb[k].pending = 0;
        if (g_thumb[k].made && (t->w != g_thumb[k].w || t->h != g_thumb[k].h)) {
            glview_target_free(t);
            g_thumb[k].made = 0;
        }
        if (!g_thumb[k].made) {
            if (!glview_target_create(t, g_thumb[k].w, g_thumb[k].h, 1)) continue;
            g_thumb[k].made = 1;
        }
        rp_camera_apply(&g_thumb[k].cam);
        follow_set(1);
        cameras_step(0, 0);
        race_draw_prepare(0, 0, (float)t->w, (float)t->h, 1);
        if (!g_dp.view) continue;
        shadow_maps_exec();
        if (track_mappers()) {
            static const float k_up[3] = {0, 1, 0};
            track_mappers_frame(g_dp.eye, g_dp.target, g_dp.have_up ? g_dp.up : k_up, track_lens_fov(g_dp.lens[0]), g_dp.lens[1] > 0 ? g_dp.lens[1] : 0.5f,
                                g_dp.range[0] > 0 ? g_dp.range[0] : 1000.0f);
        }
        g_dp.view = 0;
        glview_target_bind(t, 0);
        view_draw(0, 0, (float)t->w, (float)t->h, g_dp.eye, g_dp.target, g_dp.have_up ? g_dp.up : 0);
        glview_target_bind(0, 0);
        if (g_dp.attached) spin_set_view(SPIN_VIEW_OUTSIDE);
        {
            char line[160];
            snprintf(line, sizeof(line), "studio: clip picture %d drawn %dx%d, camera group %d \"%s\", car slot %d, %.2f ms of the CPU", k + 1,
                     t->w, t->h, g_thumb[k].cam.group, g_thumb[k].cam.name, g_thumb[k].cam.target, (double)(prof_now() - t0) / 1000.0);
            glview_log(line);
        }
    }
    g_cam_thumbs = 0;
    rp_camera_apply(studio_clip_camera(&cur) ? &cur : &before);
    follow_set(1);
    cameras_step(0, 0);
}

/* ~Standing Water in a file's playback: the ponds' records up to the replay's time (from the start again when it went
   back), the runoff from the replayed rain. */
static double g_rp_water_t = -1.0e30;

static void rp_water_one(int slot, int kind, const void *data, int size) {
    (void)slot;
    if (kind == REPLAY_EV_WATER) water_replay_apply(data, size);
    else if (kind == REPLAY_EV_DRY) water_surface_replay_apply(data, size);
}

static void rp_water_frame(void) {
    double t = replay_time();
    if (!water_present()) return;
    if (t < g_rp_water_t) {
        water_replay_reset();
        water_surface_replay_reset();
        g_rp_water_t = -1.0e30;
    }
    if (t > g_rp_water_t) replay_events(g_rp_water_t, t, rp_water_one);
    {
        /* the journal, every 10 s of the replay */
        if (floor(t / 10.0) != floor(g_rp_water_t / 10.0)) {
            char line[200], st[160];
            water_state_line(st, sizeof(st));
            snprintf(line, sizeof(line), "water replay: t %.1f s, %s", t, st);
            glview_log(line);
            if (water_surface_present()) {
                char sl[400], ss[320];
                water_surface_line(ss, sizeof(ss));
                snprintf(sl, sizeof(sl), "dryline replay: t %.1f s, %s", t, ss);
                glview_log(sl);
            }
        }
    }
    g_rp_water_t = t;
    water_replay_rain(weather_rain());
}

void rp_file_step(float dt) {
    StudioCamera cam;
    if (!replay_file_active()) return;
    /* A new timeline's clip takes the active camera; the picture shows the clip's. */
    rp_camera_now(&cam);
    replay_studio_camera(&cam);
    if (g_monitor_seen && studio_clip_camera(&cam)) rp_camera_apply(&cam);
    double before = replay_time();
    /* The weather of a playback (the game's weather step with the replay's time): its states come from the file's
       events, the smoothed clouds run with the replay's time moved, the time of day is the replayed moment's. */
    replay_step(dt, rp_event);
    weather_replay_frame((float)(replay_time() - before));
    weather_view_time(replay_time());
    rp_water_frame();
    rp_objects_step(dt);
    rp_pose_player();
    fx_replay(dt);
    if (g_monitor_seen) {
        follow_set(1);
        cameras_replay_pending(before);
        rp_car_sound(dt);
    }
}

static int rp_instant_begin(void);

/* The Instant Replay command (every frame of the session in real time, in the car and at the monitor alike; spec_replay
   5.1, spec_commandes 11.1): only while the session records (Record Replays or Record Hotlaps at its start), never with
   the menu of Escape open; again, or Escape, ends it. In the car the session pauses under it; at the monitor it plays
   as the monitor's replay (the tape delay, rp_monitor_frame). */
int race_instant_replay(void) {
    if (!g_active || g_rp_replay_mode || g_exit_menu) return 0;
    /* Not in the car in a multiplayer session (spec_multijoueur 8.7, spec_replay 5); nor at the monitor with ~Online
       Monitor Replay 0 (the session would wait for it). */
    if (net_active() && (g_driving || !port_on(PORT_ONLINE_MONITOR_REPLAY)) && !g_rp_instant) return 0;
    if (g_rp_instant) {
        /* Instant Replay again: the end. */
        replay_instant_finish();
        return 1;
    }
    return rp_instant_begin();
}

/* The instant replay at the monitor (spec_replay 11): Auto Monitor Replay raises the request at the return to the
   monitor; the next frame of the recording starts it, paused session, at the monitor's camera; the monitor then says
   "Tape Delay: n s". */

static void rp_monitor_step(float dt) {
    double before = replay_time();
    replay_step(dt, rp_event);
    if (replay_instant_state() == 3) {
        rp_instant_end();
        return;
    }
    weather_view_time(replay_time());
    rp_objects_step(dt);
    rp_pose_player();
    fx_replay(dt);
    if (g_monitor_seen) {
        follow_set(1);
        cameras_replay_pending(before);
        rp_car_sound(dt);
    }
}

/* At the monitor: 1 when the frame was the instant replay's (the session waits). */
int rp_monitor_frame(float dt) {
    if (g_rp_monitor_req && g_net_mode && !port_on(PORT_ONLINE_MONITOR_REPLAY)) {
        /* ~Online Monitor Replay 0: not online (the session never waits there; port.h) */
        g_rp_monitor_req = 0;
        say("replay: the monitor's instant replay not played online (~Online Monitor Replay 0): the session goes on");
    }
    if (g_rp_monitor_req && !g_rp_instant && !g_driving && !g_rp_replay_mode) {
        g_rp_monitor_req = 0;
        rp_instant_begin();
    }
    if (!g_rp_instant || g_driving) return 0;
    rp_monitor_step(dt);
    return 1;
}

/* The monitor's text: the replay's delay behind the session, rounded, during it. */
int race_tape_delay(void) {
    if (!g_active || !g_rp_instant) return 0;
    return (int)lrint(g_clock - replay_time());
}

static int rp_instant_begin(void) {
    if (!replay_recording()) return 0;
    if (!replay_instant_start(g_clock, settings_value("Allow Letterboxing", 1) > 0.5f)) return 0;
    g_rp_saved_cam[0] = g_camera;
    g_rp_saved_cam[1] = g_vcam;
    g_rp_saved_cam[2] = g_drive_k;
    g_rp_saved_cam[3] = g_onboard;
    g_rp_saved_cam[4] = g_spectator;
    g_rp_saved_cam[5] = g_tcam_cur;
    g_rp_saved_drone = g_drone;
    g_rp_saved_watch = g_drive_watch;
    g_rp_saved_free = g_free;
    g_rp_instant = 1;
    g_rp_frame_lead = g_shown_lead;
    /* The objects' live state is kept for the end; they replay from the start of the window (spec_circuits 4.8). The
       soft pieces' live states too: the replay draws their records (spin_car_soft_play). */
    objects_save();
    objects_record(0);
    spin_soft_save();
    g_rp_live = g_clock;
    rp_objects_seek(replay_time());
    rp_pose_player();
    /* The marks laid after the replay's start go (spec_effets 2.2); the effects replay from the window's start. */
    particles_rewind(replay_time());
    memset(g_fx_rp_on, 0, sizeof(g_fx_rp_on));
    g_fx_rp_t = replay_time();
    g_eye_valid = 0;
    g_lc_valid = 0;
    return 1;
}

void race_instant_replay_stop(void) {
    if (g_rp_instant) replay_instant_finish();
}

int race_instant_active(void) {
    return g_rp_instant;
}

void race_replay_mode(int on) {
    /* ~Standing Water: the session's water kept while a file plays, the file's own from its start */
    if (on && !g_rp_replay_mode) {
        water_save();
        water_replay_reset();
        water_surface_save();
        water_surface_replay_reset();
    } else if (!on && g_rp_replay_mode) {
        water_restore();
        water_surface_restore();
    }
    g_rp_water_t = -1.0e30;
    if (!on) phys_set_upgrade_code(0, 0, 0);
    g_rp_replay_mode = on;
    g_rp_mapped = 0;
    /* A file played back moves the objects by its events only; its first step puts them at the replay's time. */
    objects_record(!on);
    g_rp_obj_t = -1.0e30;
}

int race_replay_mode_on(void) {
    return g_active && g_rp_replay_mode;
}

/* A file's hub events and the records of its soft pieces, every one at once (its seeks and its way back read the cars'
   hubs and pieces at their time). */
static void rp_hub_all(int slot, int kind, const void *data, int size) {
    if (kind == REPLAY_EV_HUB) hub_replayed(fx_car_of_slot(slot), data, size);
    if (kind == REPLAY_EV_SOFT) soft_rec_piece(slot, data, size);
}

void race_replay_map(int player_slot, const int *ai_slots, int n) {
    int i;
    g_rp_player_slot = player_slot;
    for (i = 0; i < RP_CARS; i++) g_rp_ai_slot[i] = i < n ? ai_slots[i] : -1;
    g_rp_mapped = 1;
    /* ~Hub Damage: the file's hubs, by car and time; the records of its soft pieces (an older file has none: its pieces
       are run again). */
    hubs_clear();
    soft_hist_clear();
    replay_events(-1.0e30, 1.0e30, rp_hub_all);
    {
        char line[160];
        unsigned kept;
        size_t bytes;
        soft_hist_size(&kept, &bytes);
        snprintf(line, sizeof(line), "replay: the soft pieces %s (%u records, %u KiB)", g_soft_tl ? "drawn from the file's records" : "run again (no records)", kept,
                 (unsigned)((bytes + 1023) / 1024));
        glview_log(line);
    }
    {
        /* The file's weather seed at once (its event is at the session's start: a seek past it would not give it). */
        unsigned char p[8];
        int size = replay_port_event(REPLAY_EV_WEATHER_SEED, p, (int)sizeof(p));
        if (size >= 5) weather_seed_replayed(p, size);
    }
    g_watch = -1;
    g_last_follow = -2;
}

/* REPLAYCHANGEVEHICLE: the next car for the camera (ours, then the AI cars in turn). */
void race_watch_next(void) {
    int n = ai_count();
    g_watch = g_watch + 1 >= n ? -1 : g_watch + 1;
}

int race_replay_slot(void) {
    int ai = !g_rp_instant && g_watch >= 0 && g_watch < ai_count() ? g_watch : -1;
    return rp_on() ? rp_slot(ai) : -1;
}

/* The followed car's driver and gauges at the replay time (replay page texts); 0 outside a replay. */
int race_replay_car(char *driver, size_t cap, float *speed, float *rpm, int *gear) {
    ReplayView v;
    int ai = !g_rp_instant && g_watch >= 0 && g_watch < ai_count() ? g_watch : -1;
    if (!rp_view(ai, &v)) return 0;
    if (driver && cap) {
        char team[32], cls[16];
        if (ai < 0) apps_driver(driver, cap, team, sizeof(team), cls, sizeof(cls));
        else ai_driver(ai, driver, cap, team, sizeof(team), cls, sizeof(cls));
    }
    if (speed) *speed = sqrtf(v.vel[0] * v.vel[0] + v.vel[1] * v.vel[1] + v.vel[2] * v.vel[2]);
    if (rpm) *rpm = v.engine * 9.5492966f;
    if (gear) *gear = v.gear;
    return 1;
}
