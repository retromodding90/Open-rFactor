/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The track's objects and the incidents of each step, and the cars' sounds (spec_son). */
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

/* ---------- the track's free objects (spec_circuits 4), day and night (spec 1.6) ---------- */

/* The objects' 40 Hz pass runs with the cars' (spec_contact 17.1): in the AI's tick (ai_drive.c: the cars advance, the
   objects advance, every car's collision pass meets them, the objects' pass), or around the player's own pass when
   there is no field (phys_set_objects_tick). When neither runs (no field, the player not driving), the session still
   owes them their passes, on its clock. */
void objects_step(float dt) {
    double t;
    (void)dt;
    if (!objects_count()) return;
    while ((t = objects_tick_due(g_clock)) > 0) {
        objects_set_clock(t);
        objects_advance(t);
        objects_pass(t);
    }
}

/* The cars' pieces for the objects (objects.h ObjPartSource): the car of a grid key (ours, the safety car, AI car i), its
   model's piece (PHYS_GONE_* bit by the type and place), its vehicle slot for the replay's numbers (the safety car none);
   a shadow of its own with Shadows 3 or more as it comes off (spec_ombres 1.4). */
int piece_source(int car, int type, int index, ObjPartMesh *out) {
    SpinPieceShape ps;
    int body, slot, half = type != OBJ_WHEEL && index >= PHYS_CHUNK ? index / PHYS_CHUNK : 0, bit;
    if (half) index %= PHYS_CHUNK;
    bit = type == OBJ_WHEEL ? index : type == OBJ_WING ? 4 + index : 6 + index;
    if (car == AI_GRID_PLAYER) {
        body = 0;
        slot = 0;
    } else if (car == AI_GRID_SC) {
        body = ai_sc_body();
        slot = -1;
    } else {
        int i = car - AI_GRID_FIELD;
        if (i < 0 || i >= ai_count()) return 0;
        body = ai_body(i);
        slot = ai_slot(i);
    }
    if (body < 0 || !(half ? spin_chunk_shape(body, bit, half, &ps) : spin_piece_shape(body, bit, &ps))) return 0;
    out->name = ps.name;
    out->big = ps.pts;
    out->nbig = ps.npts;
    out->first = ps.first;
    out->nfirst = ps.nfirst;
    memcpy(out->lo, ps.lo, sizeof(out->lo));
    memcpy(out->hi, ps.hi, sizeof(out->hi));
    out->grid_r = ps.grid_r;
    memcpy(out->pivot, ps.pivot, sizeof(out->pivot));
    out->slot = slot;
    out->shadow = !half && ps.has_cast && shadows_level() >= 3;
    return 1;
}

int piece_slot_car(int slot) {
    int i, n = ai_count();
    if (slot == 0) return AI_GRID_PLAYER;
    for (i = 0; i < n; i++) {
        if (ai_slot(i) == slot) return AI_GRID_FIELD + i;
    }
    return -1;
}

/* The objects' pass around the player's own (no field): the session's clock at the call's start (objects_set_clock)
   plus the time into the call. */
void obj_tick_advance(float t_into_call) {
    double now = g_obj_call_t0 + t_into_call;
    objects_set_clock(now);
    objects_advance(now);
}
void obj_tick_pass(float t_into_call) {
    objects_pass(g_obj_call_t0 + t_into_call);
}

/* The vehicle sound of a hit by what was struck (spec_circuits 3.5; spec_collisions_joueur 11.1): HIT_WALL (40) for the
   road, wet, rumble strip, solid wall and guard rail names; HIT_OTHERCAR (45) for grass, dirt, gravel and tyre walls;
   the TDF's own InsideColl / OutsideColl (51); VS_HIT_CONE (50) for a free object (the likely one, spec 8.6). */
int hit_kind_of(int surface) {
    switch (surface) {
    case TERRAIN_SOUND_GRASS:
    case TERRAIN_SOUND_DIRT:
    case TERRAIN_SOUND_GRAVEL:
    case TERRAIN_SOUND_TIREWALL:
    case TERRAIN_SOUND_CAR: return SOUND_HIT_CAR;
    case TERRAIN_SOUND_OWN_COLL: return SOUND_HIT_TIREWALL;
    case TERRAIN_SOUND_OBJECT: return SOUND_HIT_CONE;
    default: return SOUND_HIT_WALL;
    }
}

/* The results' Incident stream (spec_penalites 11): a record of the player's own collision pass whose hit sound sounds
   is reported. The sound's volume v is (J - 1000) / 4000 (a free object's: 0.025 (0.004 J - 4), as the sound reads it),
   heard over 0.01, held to 1, and only when louder than what the same sound already asked in this frame (the sound's
   sample by its level, round(3 v), the game's extra draw of a level not counted). The line: "<driver>(<slot>) reported
   contact (<v>) with another vehicle <driver>(<slot>)" for a car, else "... with
   <Cone|Post|Sign|Wheel|Wing|Part|Track|Immovable>", v in 31 steps (5 bits); never for a disqualified player. heard:
   the frame's volumes by sound (car 4 levels, wall 4, object, own collision sound). */
/* A record's impulse as the hit sounds weigh it: J, or for a free object the J' that gives its volume (J sqrt(1/m) - 4)
   / 40 under the others' law (J' - 1000) / 4000, m the object's mass. */
float hit_sound_j(const PhysImpact *im) {
    if (im->rec_kind == PHYS_REC_OBJECT) {
        float m = objects_mass(im->rec_id);
        if (m > 0) return 1000.0f + 100.0f * (im->impulse / sqrtf(m) - 4.0f);
    }
    return im->impulse;
}

void incident(const PhysImpact *im, float heard[10]) {
    static const char *const objs[OBJ_TYPES] = {"Cone", "Post", "Sign", "Wheel", "Wing", "Part"};
    char me[48], team[8], cls[8], text[256];
    int kind, level, at, t;
    float v, q;
    if (im->rec_kind == PHYS_REC_NONE || g_finish_status == 3 || g_rp_replay_mode) return;
    kind = hit_kind_of(im->surface);
    v = (hit_sound_j(im) - 1000.0f) * 0.00025f;
    if (!(v > 0.01f)) return;
    if (v > 1.0f) v = 1.0f;
    level = (int)(v * 3.0f + 0.5f);
    if (level > 3) level = 3;
    at = kind == SOUND_HIT_CAR ? level : kind == SOUND_HIT_WALL ? 4 + level : kind == SOUND_HIT_CONE ? 8 : 9;
    if (v <= heard[at]) return;
    heard[at] = v;
    q = (float)(int)(v * 31.0f + 0.5f) / 31.0f;
    apps_driver(me, sizeof(me), team, sizeof(team), cls, sizeof(cls));
    if (im->rec_kind == PHYS_REC_CAR) {
        snprintf(text, sizeof(text), "%s(%d) reported contact (%.2f) with another vehicle %s(%d)", me, 0, q, ai_bot_name(im->rec_id),
                 im->rec_id == -2 ? GAME_SLOTS - 1 : ai_slot(im->rec_id));
    } else {
        t = im->rec_kind == PHYS_REC_OBJECT ? objects_type(im->rec_id) : -1;
        snprintf(text, sizeof(text), "%s(%d) reported contact (%.2f) with %s", me, 0, q,
                 im->rec_kind == PHYS_REC_TRACK ? "Track" : im->rec_kind == PHYS_REC_IMMOVABLE ? "Immovable" : t >= 0 && t < OBJ_TYPES ? objs[t] : "Unknown");
    }
    results_stream("Incident", g_clock, text);
    {
        /* The test log's line (log.txt, with the session's messages). */
        int k = snprintf(g_msg_notes + g_msg_notes_len, sizeof(g_msg_notes) - (size_t)g_msg_notes_len, "incident: %s (t %.2f s)\n", text, g_clock);
        if (k > 0 && g_msg_notes_len + k < (int)sizeof(g_msg_notes)) g_msg_notes_len += k;
        else g_msg_notes[g_msg_notes_len] = 0;
    }
}

/* Replay of the objects (spec_circuits 4.8): each event puts an object in its recorded state and wakes it; the objects'
   physics plays on, and the replayed cars meet them, as they did. A seek: a file starts the objects from their places
   and takes, for each, its latest event up to the time; an instant replay starts from the live state and takes, for
   each, its earliest event from the time on. */
static void rp_obj_latest(int slot, int kind, const void *data, int size) {
    (void)slot;
    if (kind >= REPLAY_EV_OBJECT && kind < REPLAY_EV_OBJECT + OBJ_TYPES) objects_replay_event(kind - REPLAY_EV_OBJECT, data, size, replay_time(), 1);
    if (kind == REPLAY_EV_CHUNK) objects_replay_chunk(data, size, replay_time(), 1);
}

static void rp_obj_earliest(int slot, int kind, const void *data, int size) {
    (void)slot;
    if (kind >= REPLAY_EV_OBJECT && kind < REPLAY_EV_OBJECT + OBJ_TYPES) objects_replay_event(kind - REPLAY_EV_OBJECT, data, size, replay_time(), 2);
    if (kind == REPLAY_EV_CHUNK) objects_replay_chunk(data, size, replay_time(), 2);
}

void rp_objects_seek(double t) {
    if (g_rp_instant) {
        objects_restore();
        objects_scan_begin(2);
        replay_events(t, g_rp_live + 1.0, rp_obj_earliest);
    } else {
        objects_reset();
        objects_scan_begin(1);
        replay_events(-1.0e30, t, rp_obj_latest);
    }
    g_rp_obj_t = t;
}

/* After each replay step: the objects run on the replay's time (40 Hz), or a seek when it went back or far ahead. The
   replayed cars run no collision pass (the game's pass is a local car's): the objects follow their events and their own
   physics, objects against objects. */
void rp_objects_step(float dt) {
    double t = replay_time();
    track_animate(dt);
    if (t < g_rp_obj_t - 1.0e-3 || t > g_rp_obj_t + 5.0) {
        rp_objects_seek(t);
        return;
    }
    while (g_rp_obj_t + 0.025 <= t) {
        g_rp_obj_t += 0.025;
        objects_set_clock(g_rp_obj_t);
        objects_advance(g_rp_obj_t);
        objects_pass(g_rp_obj_t);
    }
}

static int sound_surface_of(int terrain_sound) {
    switch (terrain_sound) {
    case TERRAIN_SOUND_WET: return SOUND_SURF_WET;
    case TERRAIN_SOUND_GRASS: return SOUND_SURF_GRASS;
    case TERRAIN_SOUND_DIRT: return SOUND_SURF_DIRT;
    case TERRAIN_SOUND_GRAVEL: return SOUND_SURF_GRAVEL;
    case TERRAIN_SOUND_RUMBLE: return SOUND_SURF_RUMBLE;
    default: return SOUND_SURF_DRY;
    }
}

/* The effects' sounds of the car heard (spec_effets 6.4, 7.2): its backfire (one of VS_BACKFIRE_1..3), VS_ON_FIRE at
   its flames' intensity; the other cars' are given with them (field_sound). */
void fx_sounds(SoundCarState *s, int car) {
    s->backfire = vfx_take_backfire_sound(car);
    s->fire = vfx_fire(car);
}

/* Where a car's tyre sounds come from (spec_son 3.2): its wheels' centres in its axes, at their height of the moment.
   The player's from its physics wheels (snd_tyre_take); an AI car's from its model's wheels moved by the offsets its
   suspension gives them (ai_wheels), the AI giving no wheel position of its own. */
static void sound_wheel_points(int body, int ai, SoundCarState *s) {
    float steer[4], roll[4], off[4][3];
    int c, k;
    if (ai < 0 && g_snd_tyre.pt_on) {
        memcpy(s->wheel_pt, g_snd_tyre.pt, sizeof(s->wheel_pt));
        return;
    }
    memset(off, 0, sizeof(off));
    if (ai >= 0) ai_wheels(ai, steer, roll, off);
    for (c = 0; c < 4; c++) {
        float r = 0;
        if (!spin_body_wheel_geom(body, c, s->wheel_pt[c], &r)) memset(s->wheel_pt[c], 0, sizeof(s->wheel_pt[c]));
        else for (k = 0; k < 3; k++) s->wheel_pt[c][k] += off[c][k];
    }
}

/* The other cars of the field (spec_son 0), after the car heard: each AI car's engine, gearbox, gear changes, backfire
   and fire from its place; then the vehicles' sounds, the ambience and the voices of the step. heard: the AI car the
   camera follows (already given), -1 none. */
/* The spotter's frame (spec_son 10.7): the player's car and the field as it looks at them, then its queue. Its vehicle
   phase is the green flag's (5): racing, no caution, not over; not finished; out of the pit lane. */
static void spot_frame(void) {
    static SpotCar *cars;
    static int cap;
    SpotFrame f;
    SpotCar me;
    ReplayCar rc;
    float lo[3], hi[3], cg[3];
    int i, n = ai_count(), k = 0;
    memset(&f, 0, sizeof(f));
    memset(&me, 0, sizeof(me));
    if (n > cap) {
        SpotCar *nc = realloc(cars, (size_t)n * sizeof(SpotCar));
        if (nc) {
            cars = nc;
            cap = n;
        }
    }
    memset(&rc, 0, sizeof(rc));
    if (rp_car(0, &rc)) {
        memcpy(me.pos, rc.pos, sizeof(me.pos));
        memcpy(me.rot, rc.rot, sizeof(me.rot));
        memcpy(me.vel, rc.vel, sizeof(me.vel));
        memcpy(me.spin, rc.spin, sizeof(me.spin));
        if (phys_box(lo, hi, cg)) spotter_box(lo, hi, cg, &me);
        me.present = g_driving && !g_in_pits;
    }
    me.id = 0;
    for (i = 0; i < n && i < cap; i++) {
        SpotCar *c = &cars[k];
        memset(c, 0, sizeof(*c));
        memset(&rc, 0, sizeof(rc));
        c->id = 1 + i;
        if (!rp_car(1 + i, &rc)) continue;
        memcpy(c->pos, rc.pos, sizeof(c->pos));
        memcpy(c->rot, rc.rot, sizeof(c->rot));
        memcpy(c->vel, rc.vel, sizeof(c->vel));
        if (!rc.no_spin) memcpy(c->spin, rc.spin, sizeof(c->spin));
        if (ai_rival_box(i, lo, hi, cg)) spotter_box(lo, hi, cg, c);
        c->present = !car_ai_parked(i) && !rc.in_pits;
        k++;
    }
    f.clock = g_clock;
    f.session = g_sessions[g_session].kind;
    f.oval = track_is_oval();
    f.racing = g_active && !g_over && g_finish_status == 0 && (!race_session_is_race() || (g_green && g_yel == YEL_NONE));
    f.player = &me;
    f.cars = cars;
    f.count = k;
    spotter_frame(&f);
}

/* A replayed or remote car's tyres (spec_son 3.5, the game's control types 2 and 3): each wheel's ground block, its
   contact from the wheel's height over the ground (body: the car's wheels; pos, rot: its pose; susp: each hub's height
   from its modelled place), the intensity of its hard mark from its compact state (state, 0 none). */
void tyre_sound_at(int body, const float pos[3], const float rot[9], const float susp[4], const unsigned char *state,
                   int roll[4], int skid[4], float contact[4], float hard[4]) {
    int c;
    for (c = 0; c < 4; c++) {
        float ctr[3], r = 0, w[3], y = 0, nrm[3];
        const TrackTerrain *ter;
        int k;
        roll[c] = skid[c] = 0;
        contact[c] = hard[c] = 0;
        if (!spin_body_wheel_geom(body, c, ctr, &r)) continue;
        ctr[1] += susp[c];
        for (k = 0; k < 3; k++) w[k] = pos[k] + rot[k] * ctr[0] + rot[3 + k] * ctr[1] + rot[6 + k] * ctr[2];
        ter = 0;
        if (!track_surface(w[0], w[2], w[1] + 1.0f, &y, nrm, &ter)) continue;
        contact[c] = 10.0f * (y + r + 0.05f - w[1]);
        contact[c] = contact[c] < 0 ? 0 : contact[c] > 1.0f ? 1.0f : contact[c];
        roll[c] = ter ? ter->snd_roll : 17;
        skid[c] = ter ? ter->snd_skid : 34;
        if (state) hard[c] = (float)((state[3 - c] >> 3) & 7) / 7.0f; /* wheel c: byte 3 - c */
    }
}

/* ~Opponent Sounds At The Load (port.h; docs/PORTING_PC.md "No load during the race"): the files of every field car's
   sounds read with the session's field, on the worker threads, rather than when each car first leaves its garage (a
   frame of 1.5 s in a practice for a bank of 40 MiB). */
void field_sounds_prepare(void) {
    int i, n = ai_count();
    for (i = 0; i < n; i++) other_sound_prepare(i, ai_vehicle_file(i));
    sound_others_read();
}

static void field_sound(float dt, int heard) {
    int i, n = ai_count();
    for (i = 0; i < n; i++) {
        AiSound as;
        SoundOther o;
        float rot[9];
        int remote = ai_remote(i) && !rp_on();
        int back = i == heard ? 0 : vfx_take_backfire_sound(1 + i);
        if (i == heard || !ai_sound(i, &as)) continue;
        if (!sound_other_loaded(1 + i, as.veh_file) && as.present) other_sound_load(i, as.veh_file);
        memset(&o, 0, sizeof(o));
        /* A remote car sounds while it is shown (its engine from its machine's revs and throttle, spec_multijoueur 11:
           the controls and the engine's speed travel in its state), collidable or not. */
        o.present = as.present && (remote ? ai_shown(i, o.pos, rot, o.vel) : car_ai_rival(i, o.pos, rot, o.vel));
        if (remote && o.present) {
            /* Its tyres, heard whether it is watched or not (spec_son 3.5: the game's remote cars, type 2, as its
               replayed ones): from its pose shown here, its hubs as its machine sent them and its compact state (the
               effects' event, protocol 15). */
            float steer[4], roll[4], off[4][3], susp[4];
            int k;
            ai_wheels(i, steer, roll, off);
            for (k = 0; k < 4; k++) susp[k] = off[k][1];
            o.replayed = 1;
            tyre_sound_at(ai_own_body(i), o.pos, rot, susp, 1 + i < VFX_CARS && g_fx_net_on[1 + i] ? g_fx_net_state[1 + i] : 0, o.roll_id, o.skid_id,
                          o.rp_contact, o.rp_skid);
        }
        o.rpm = as.rpm;
        o.idle_rpm = as.idle_rpm;
        o.max_rpm = as.rev_limit;
        o.throttle = as.throttle;
        o.gear = as.gear;
        o.shaft_rpm = as.shaft_rpm;
        o.torque = as.torque;
        o.speed_frac = as.speed_frac;
        o.backfire = back;
        o.fire = vfx_fire(1 + i);
        /* Its passes' hit (spec_contact 16.10). */
        o.impact_impulse = as.hit_j;
        o.impact_kind = hit_kind_of(as.hit_surface);
        memcpy(o.impact_pt, as.hit_pt, sizeof(o.impact_pt));
        /* Its body scraping (spec_son 13.2). */
        o.scrape = as.scrape;
        o.scrape_pitch = as.scrape_pitch;
        memcpy(o.scrape_pt, as.scrape_pt, sizeof(o.scrape_pt));
        sound_other(1 + i, &o);
    }
    {
        /* The start lights' sounds (spec_son 7): one at each light more, the green's when they go out; and the phase the
           crowd follows in a race: the lights (seconds to the green), the race (laps done over its laps - 1), its end. */
        static int was_mode, was_lit;
        static float over_t = -1.0f;
        int count = 0, lit = 0, mode = race_start_lights(&count, &lit);
        if (mode == 1 && lit > (was_mode == 1 ? was_lit : 0)) sound_event(SOUND_EV_LIGHT_RED);
        if (mode == 2 && was_mode == 1) sound_event(SOUND_EV_LIGHT_GREEN);
        was_mode = mode;
        was_lit = lit;
        if (!g_over) over_t = -1.0f;
        else if (over_t < 0) over_t = g_clock;
        if (!race_session_is_race()) {
            sound_race_phase(0, 0);
        } else if (g_over) {
            sound_race_phase(8, g_clock - over_t);
        } else if (g_green) {
            int total = laps_total();
            sound_race_phase(5, total > 1 ? (float)leader_laps() / (float)(total - 1) : 1.0f);
        } else if (g_walk_on) {
            sound_race_phase(2, 0);
        } else if (mode == 1) {
            sound_race_phase(4, g_lights_t0 + 4.0f - g_clock);
        } else {
            sound_race_phase(0, 0);
        }
    }
    spot_frame();
    sound_field_frame(dt);
}

/* The player's car's starter, gearbox, body and wheels for its sounds (car_sound). The starter (spec_son 4.5):
   the loop while it cranks, the catch once when its timer passes StarterTiming[2] with the engine still (under
   idle / 128). The gear changes' pitch: the share of the top speed. */
static void player_drive_sounds(SoundCarState *s, const PhysProbe *probe) {
    int i;
    static int was_cranking;
    PhysSound ps;
    float p[3], r[9];
    phys_sound(&ps);
    s->starter = ps.cranking;
    s->starting = was_cranking && !ps.cranking && probe->rpm < probe->idle_rpm / 128.0f;
    was_cranking = ps.cranking;
    g_sound_start = 0;
    s->speed_frac = ps.speed_frac;
    /* The gearbox's whine (spec_son 4.4) by the car's type: on the player's physics the output shaft's spin and
       torque; driven by the AI (an AI vehicle) the mean spin of the driven wheels x the final drive and the
       engine's torque, 0 in neutral, as every AI car's (phys_sound). */
    s->drive_rpm = ps.shaft_rpm;
    s->drive_torque = ps.torque;
    for (i = 0; i < 4; i++) s->wheel_spin[i] = ps.wheel_spin[i];
    s->car = 0;
    phys_body(p, r, s->vel);
    /* The air around it, for its wind: the mean of its wake samples (0 parked at the monitor; the AI's bot's when
       the AI drives it; spec_son 5). */
    ai_wake_mean(-1, s->air);
    memcpy(s->pos, g_pos, sizeof(s->pos));
    memcpy(s->rot, g_rot, sizeof(s->rot));
    sound_wheel_points(0, -1, s);
    /* The starter's sound reads the full model's starter (type 0: the timers of the player's physics). The port
       launches the starter at the car's placement and runs it only while the player drives; the game resets the
       model at the monitor and launches it as the driver gets in: a parked car at the monitor does not crank.
       Driven by the AI, the car is of the AI's type: its sound reads the AI object's own timer (type 1), armed at
       the getting in (ai_player_starter) and run down by its passes. */
    if (!g_driving) s->starter = s->starting = 0;
}

/* The engine, tyres and body as heard from the current camera. */
void car_sound(float dt) {
    SoundCarState s;
    PhysProbe probe;
    AiDash ad;
    float speed = phys_speed();
    int i, watched = !g_driving && g_monitor_seen && g_follow_ai >= 0 && ai_dash(g_follow_ai, &ad);
    memset(&s, 0, sizeof(s));
    phys_probe(&probe);
    /* The monitor's AI car is heard with its own vehicle's sounds. */
    sound_car_watch(watched ? ad.veh_file : 0);
    if (watched) {
        /* The monitor's AI car: its engine, pedals and speed, its tyres rolling on the road. */
        speed = ad.speed;
        s.rpm = ad.rpm;
        s.idle_rpm = ad.idle_rpm > 0 ? ad.idle_rpm : probe.idle_rpm;
        s.max_rpm = ad.rev_limit > 0 ? ad.rev_limit : phys_rev_limit();
        s.throttle = ad.throttle;
        s.brake = ad.brake;
        s.speed = speed;
        s.gear = ad.gear;
        sound_gear_owner(1 + g_follow_ai, s.gear);
        s.shifted_up = s.gear > g_sound_gear;
        s.shifted_down = s.gear < g_sound_gear;
        g_sound_gear = s.gear;
        if (s.shifted_down) g_downshift_time = ad.downshift_delay > 0 ? ad.downshift_delay : 0.2f;
        else if (g_downshift_time > 0) g_downshift_time -= dt;
        s.downshifting = g_downshift_time > 0;
        for (i = 0; i < 4; i++) {
            s.wheel_speed[i] = speed;
            s.load[i] = (ad.mass > 0 ? ad.mass : g_mass) * 2.45f;
        }
        /* Its tyre sounds from its wheels (spec_son 3.1): the AI tyre's g, Fmax and sliding speed at its 40 Hz tick;
           a car that is not on the player's physics skids from g 0.5 and never scrubs. */
        s.have_grip = ai_tyre_sound(g_follow_ai, s.grip, s.fmax, s.slide_speed, s.roll_id, s.skid_id);
        s.full_physics = 0;
        s.non_player = !race_camera_inside();
        s.inside = race_camera_inside();
        {
            /* The vehicle 1 + i: its own sounds, its place; its gearbox and the share of its top speed from its tick. */
            AiSound as;
            s.car = 1 + g_follow_ai;
            if (!sound_other_loaded(s.car, ad.veh_file)) other_sound_load(g_follow_ai, ad.veh_file);
            memcpy(s.pos, g_fpos, sizeof(s.pos));
            memcpy(s.rot, g_frot, sizeof(s.rot));
            memcpy(s.vel, g_fvel, sizeof(s.vel));
            /* The air around it, for its wind: the mean of its wake samples (spec_son 5). */
            ai_wake_mean(g_follow_ai, s.air);
            if (ai_sound(g_follow_ai, &as)) {
                s.drive_rpm = as.shaft_rpm;
                s.drive_torque = as.torque;
                s.speed_frac = as.speed_frac;
                /* Its passes' hit (spec_contact 16.10). */
                s.impact_impulse = as.hit_j;
                s.impact_kind = hit_kind_of(as.hit_surface);
                memcpy(s.impact_pt, as.hit_pt, sizeof(s.impact_pt));
                s.impact_pt_set = as.hit_j > 0;
                /* Its body scraping (spec_son 13.2). */
                s.scrape = as.scrape;
                s.scrape_pitch = as.scrape_pitch;
                memcpy(s.scrape_pt, as.scrape_pt, sizeof(s.scrape_pt));
            }
            for (i = 0; i < 4; i++) s.wheel_spin[i] = speed / 0.3f;
            sound_wheel_points(ai_body(g_follow_ai), g_follow_ai, &s);
            if (ai_remote(g_follow_ai) && !rp_on()) {
                /* A remote car watched: its tyres as every remote car's (spec_son 3.5, field_sound), its brakes as a
                   replayed car's (the pedal 0.75 when it brakes). */
                float steer[4], roll[4], off[4][3], susp[4];
                ai_wheels(g_follow_ai, steer, roll, off);
                ai_wheel_spin(g_follow_ai, s.wheel_spin, 0);
                for (i = 0; i < 4; i++) susp[i] = off[i][1];
                s.replayed = 1;
                tyre_sound_at(ai_own_body(g_follow_ai), g_fpos, g_frot, susp,
                              1 + g_follow_ai < VFX_CARS && g_fx_net_on[1 + g_follow_ai] ? g_fx_net_state[1 + g_follow_ai] : 0, s.roll_id, s.skid_id,
                              s.rp_contact, s.rp_skid);
            }
        }
        fx_sounds(&s, 1 + g_follow_ai);
        sound_car_update(&s, dt);
        field_sound(dt, g_follow_ai);
        {
            /* The player's own car (vehicle 0) while the monitor watches an AI car: parked in its garage (the monitor
               reloads it, and the AI never drives it there), it is off the track: silent (the engine only for a car on
               the track). */
            SoundOther parked;
            memset(&parked, 0, sizeof(parked));
            sound_other(0, &parked);
        }
        return;
    }
    s.rpm = probe.rpm;
    s.idle_rpm = probe.idle_rpm;
    s.max_rpm = phys_rev_limit();
    s.throttle = phys_engine_dead() ? 0 : pl_throttle();
    s.brake = pl_brake();
    s.speed = speed;
    s.gear = phys_gear();
    sound_gear_owner(0, s.gear);
    s.shifted_up = s.gear > g_sound_gear;
    s.shifted_down = s.gear < g_sound_gear;
    g_sound_gear = s.gear;
    if (s.shifted_down) g_downshift_time = phys_hdv("DRIVELINE", "DownshiftDelay", 0, 0.2f);
    else if (g_downshift_time > 0) g_downshift_time -= dt;
    s.downshifting = g_downshift_time > 0;
    player_drive_sounds(&s, &probe);
    for (i = 0; i < 4; i++) {
        float surface_speed = probe.wheel_rot[i] * probe.roll_radius[i];
        s.slip_lat[i] = probe.wheel_slip[i];
        s.wheel_speed[i] = surface_speed;
        s.slip_long[i] = (surface_speed - speed) / sim_fmaxf(speed, 1.0f);
        s.load[i] = probe.surface[i] < 0 ? 0 : probe.wheel_load[i];
        s.surface[i] = sound_surface_of(probe.surface[i]);
        /* The tyre sounds (spec_son 3.1): the wheels as the 40 Hz tick left them. */
        s.grip[i] = g_snd_tyre.g[i];
        s.fmax[i] = g_snd_tyre.fmax[i];
        s.slide_speed[i] = g_snd_tyre.vc[i];
        s.roll_id[i] = g_snd_tyre.roll[i];
        s.skid_id[i] = g_snd_tyre.skid[i];
    }
    s.have_grip = 1;
    /* The vehicle's type (spec_son 3.2, 3.3, 2.1): 0 on the player's physics (skids from g 0.83, the scrub, a priority
       more); driven by the AI the car is an AI vehicle: skids from g 0.5, no scrub, no priority more (spec_
       controle_ia: "le jeu le lit sur l'objet"). */
    s.full_physics = !pl_ai();
    s.impact = g_hit_j / g_mass;
    s.impact_impulse = g_hit_j;
    s.impact_kind = g_hit_kind;
    memcpy(s.impact_pt, g_hit_pt, sizeof(s.impact_pt));
    s.impact_pt_set = g_hit_j > 0;
    g_hit_j = 0;
    phys_scrape_sound(&s.scrape, &s.scrape_pitch, s.scrape_pt);
    s.inside = race_camera_inside();
    /* The horn held (57) and the traction control's cut of the last step (58 at min(1, 4 x it), spec_son 4). Both are
       the full model's while it drives (type 0): the horn's flag only outside the monitor (the game's monitor flag
       clear), the cut 0 for the AI's type (its case writes 0) and for the car reloaded at the monitor. */
    s.horn = g_driving && g_horn;
    s.tc = g_driving && !pl_ai() ? phys_tc_cut() : 0.0f;
    s.traction_control = s.tc > 0;
    /* Going into reverse sounds as a gear up, as the game's gearbox calls it (spec_son 4.3). */
    if (s.shifted_down && s.gear < 0) {
        s.shifted_down = 0;
        s.shifted_up = 1;
    }
    fx_sounds(&s, 0);
    sound_car_update(&s, dt);
    field_sound(dt, -1);
}
