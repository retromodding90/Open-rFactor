/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The test words that drive (autotest.txt, port tools): the steps of fxdrive, putwp, limitdrive, gearlog, the
   recording, conehit, partlog, the cameras' tests, the hubs' watch, walldrive, geardrive, ffbdrive, fuelat,
   pitdrive, lanefollow, the HUD's test, the replay's and the studio's keys, the replay's test and the soft bodies'
   replay. */

#include "ai.h"

#include "common.h"
#include "controls.h"
#include "fsutil.h"
#include "glview.h"
#include "hud.h"
#include "main_internal.h"
#include "menu.h"
#include "objects.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "race.h"
#include "replay.h"
#include "settings.h"
#include "simthread.h"
#include "sky.h"
#include "studio.h"
#include "track.h"

#include <math.h>

void hold_key(HoldKey *k, float value, float dt, int *tap, int *page_step, int dir) {
    if (value > 0.5f) {
        if (k->t < 0) {
            k->t = 0;
            k->fired = 0;
        }
        k->t += dt;
        if (!k->fired && k->t >= 0.5f) {
            k->fired = 1;
            *page_step = dir;
        }
    } else {
        if (k->t >= 0 && !k->fired) *tap = 1;
        k->t = -1.0f;
    }
}

/* The camera shows the HUD (spec_hud 3): nosecam, TV cockpit and swingman always, the cockpit with "Allow HUD in
   cockpit", the onboard and trackside cameras with "Any Camera HUD". */
int hud_camera_ok(void) {
    switch (race_camera_kind()) {
    case 0: return settings_value("Allow HUD in cockpit", 1) > 0.5f;
    case 1:
    case 2:
    case 4: return 1;
    default: return settings_value("Any Camera HUD", 1) > 0.5f;
    }
}

/* Emulator test word "hudtest" (autotest.txt): once in the car, the MFD page moves on every 6 s (the long press of
   Pit Menu Inc), on the pit page Down and Inc are pressed and a stop is requested; the page and the pit lines go to the
   log. Without the word nothing changes. */
int g_hudtest;
int g_pittest_page; /* "pittest": 1 = show the vehicle status page once */

/* Test word "fxdrive" (autotest.txt): the player's car driven by a script once the race is green, so that the effects
   show without a hand on the pad: 6 s of full throttle with upshifts, 3 s of full braking with a downshift every 0.5 s
   (backfires), then 4 s of full throttle on full lock (a slide: tyre smoke and skids), 2 s braking; again. */
int g_fxdrive;

void fxdrive_step(RaceInput *in) {
    static int frame;
    int t, ph;
    if (!g_fxdrive || !race_driving() || !race_green()) return;
    t = frame++;
    ph = t % (15 * 60);
    /* The swingman camera at the start: the car seen from outside (its BACKFIRE, its smoke and skids behind it). */
    if (t == 0) in->swingman_camera = 1;
    in->forced = 1;
    in->steer = 0;
    in->throttle = 0;
    in->brake = 0;
    in->handbrake = 0;
    /* 0-3 s full throttle (second gear at 1.2 s), 3-4 s braking with a downshift at once (high revs: a backfire), 4-8 s
       full throttle on full lock (a slide: tyre smoke and skids), 8-10 s braking, 10-15 s half throttle. */
    if (ph < 180) {
        in->throttle = 1.0f;
        if (ph == 2 && phys_gear() < 1) in->select_gear = 1;
        if (ph == 72 && phys_gear() < 2) in->select_gear = 2;
    } else if (ph < 240) {
        in->brake = 1.0f;
        if (ph == 182 && phys_gear() >= 2) {
            char line[120];
            in->select_gear = phys_gear() - 1;
            snprintf(line, sizeof(line), "fxdrive: downshift at %.0f rpm (limiter %.0f), gear %d", phys_rpm(), phys_rev_limit(), phys_gear());
            log_line(line);
        }
    } else if (ph < 480) {
        in->throttle = 1.0f;
        in->steer = 1.0f;
    } else if (ph < 600) {
        in->brake = 1.0f;
    } else {
        in->throttle = 0.5f;
    }
    if (t % 300 == 0) {
        char line[96];
        snprintf(line, sizeof(line), "fxdrive: frame %d phase %d", t, ph / 60);
        log_line(line);
    }
}

/* Test word "limitdrive=G[,S]" (port tool; PORTING "Commands: the pit speed limiter, available or not (the game's
   rule)"): once the session is green, the player's car driven straight at full throttle with its pit limiter switched
   on (the command pressed once, at the third frame: on a car that has one, ignition on, Autopit 0) and the throttle
   control aid at 3 for the run, through the gears up to gear G (each change past 97 % of the rev limit, or 2 s after
   the one before), and every quarter of a second a line: the session's time, the gear, the revs, the speed (km/h), the
   limiter's switch and the pedal. With S, 3 s after getting in the car is first put standing on grid slot S (from 1): a
   practice starts it in its garage and keeps the lane's NormalPitKPH. The speed the limiter holds, gear by gear,
   against the real game's. */
int g_limitdrive, g_limitdrive_slot;

/* Test word "putwp=K[,T]" (port tool, the open tracks' proofs, PORTING "Open tracks and rally stages"): at T s of the
   session's clock (2 without), once, the player's car put standing on point K of the AI's path, heading to the point
   after it (race_test_put); "cmd=" with "Toggle AI Control" then has the AI drive it on from there, and "carlog" logs
   where it goes. */
int g_putwp = -1;
float g_putwp_t = 2.0f;

void putwp_step(void) {
    static int done;
    TrackPoint a, b;
    char line[200];
    if (g_putwp < 0 || done || !race_driving() || race_clock() < (double)g_putwp_t) return;
    done = 1;
    if (!track_line(g_putwp, &a) || !track_line(a.next >= 0 ? a.next : g_putwp + 1, &b)) {
        log_line("putwp: no such point of the AI's path");
        return;
    }
    {
        float pos[3] = {a.x, a.y, a.z}, yaw = atan2f(-(b.x - a.x), -(b.z - a.z));
        race_test_put(pos, yaw);
        snprintf(line, sizeof(line), "putwp: t %.2f the player's car put on the path's point %d (%.1f %.2f %.1f), heading %.3f", race_clock(), g_putwp,
                 pos[0], pos[1], pos[2], yaw);
        log_line(line);
    }
}

void limitdrive_step(RaceInput *in) {
    static int frame, placed;
    static float next_line = -1.0f, shifted = -10.0f;
    int t;
    /* In a race, once green; on a grid slot, as soon as the player drives (a practice has no green to wait for). */
    if (g_limitdrive <= 0 || !race_driving() || (!race_green() && g_limitdrive_slot <= 0)) return;
    if (g_limitdrive_slot > 0 && !placed) {
        if (++frame < 180) return;
        race_test_grid_put(g_limitdrive_slot - 1);
        log_line("limitdrive: the car put on its grid slot");
        placed = 1;
        frame = 0;
        return;
    }
    t = frame++;
    in->forced = 1;
    in->steer = 0;
    in->brake = 0;
    in->handbrake = 0;
    in->throttle = 1.0f;
    if (t == 2) in->speed_limiter = 1;
    if (phys_gear() < 1) {
        in->select_gear = 1;
        shifted = race_clock();
    } else if (phys_gear() < g_limitdrive && ((phys_rpm() > 0.97f * phys_rev_limit() && race_clock() > shifted + 1.0f) || race_clock() > shifted + 2.0f)) {
        in->select_gear = phys_gear() + 1;
        shifted = race_clock();
    }
    if (race_clock() >= next_line) {
        char line[160];
        next_line = race_clock() + 0.25f;
        snprintf(line, sizeof(line), "limitdrive: t %.2f gear %d rpm %.0f speed %.2f km/h limiter %d pedal %.2f", race_clock(), phys_gear(),
                 phys_rpm(), phys_speed() * 3.6f, race_limiter(), phys_throttle_input());
        log_line(line);
    }
}

/* Test word "gearlog" (autotest.txt; PORTING "Commands of a frame without a step"): in the car, every press of
   Shift Up and Shift Down as the frame read it (its value past 0.5, counted at its first frame) and every change of the
   player's gear at the start of a frame (the state the frame before left), with the real time since getting in and the
   steps of the frame before; the counts at each line. A press and the gear it passed can be compared over a run. Each AI
   car's gear changes too, as its dashboard reads them ("gear: ai N t ... gear a -> b"). */
int g_gearlog, g_gearlog_steps;
/* Test word "mirroradj": the keyboard's left Shift held for the seat commands (the mirror's adjustment; the Vita has no
   keyboard, spec_commandes 20.5). */
int g_mirroradj;

void gearlog_frame(const ControlState *cs, int steps_before) {
    static int was_up, was_down, gear = -100, n_up, n_down, n_changes;
    static uint64_t t0;
    int up = cs->value[CTL_SHIFT_UP] > 0.5f, down = cs->value[CTL_SHIFT_DOWN] > 0.5f, g = phys_gear();
    char line[200];
    float t;
    if (!g_gearlog) return;
    if (!t0) t0 = thread_now_us();
    t = (float)(thread_now_us() - t0) * 1e-6f;
    if (gear != -100 && g != gear) {
        n_changes++;
        snprintf(line, sizeof(line), "gear: t %.3f gear %d -> %d (steps of the frame before %d); presses up %d down %d, changes %d", t, gear, g,
                 steps_before, n_up, n_down, n_changes);
        log_line(line);
    }
    gear = g;
    if (up && !was_up) n_up++;
    if (down && !was_down) n_down++;
    if ((up && !was_up) || (down && !was_down)) {
        snprintf(line, sizeof(line), "gear: t %.3f press %s; presses up %d down %d, changes %d", t, up && !was_up ? "Shift Up" : "Shift Down", n_up,
                 n_down, n_changes);
        log_line(line);
    }
    was_up = up;
    was_down = down;
    {
        static int ai_gear[GAME_SLOTS], ai_known[GAME_SLOTS];
        int i;
        for (i = 0; i < ai_count() && i < GAME_SLOTS; i++) {
            AiDash d;
            if (!ai_present(i) || !ai_dash(i, &d)) continue;
            if (ai_known[i] && d.gear != ai_gear[i]) {
                snprintf(line, sizeof(line), "gear: ai %d t %.3f gear %d -> %d at %.1f km/h, %.0f rpm", i, t, ai_gear[i], d.gear, d.speed * 3.6f, d.rpm);
                log_line(line);
            }
            ai_gear[i] = d.gear;
            ai_known[i] = 1;
        }
    }
}

/* Test word "walldrive" (autotest.txt; PORTING "Generated feelers"): once the race is green, the player's car goes
   straight ahead at full throttle, a gear up every 2.5 s from the first (auto clutch; on the frame count alone, so that
   "serial" and "parallel" get the same commands), until it meets whatever lies ahead; its speed and place go to the
   log every half second. */
int g_walldrive;
/* Test word "wallthrottle=F" (with walldrive, the soft pieces' tests): the throttle held at F instead of 1 (a car that
   spins its wheels away at full throttle, as the F1 2000 in first gear). */
float g_wallthrottle = 1.0f;
/* Test word "soundrec=S": seconds of the sound's output to record from the first frame in the car (0 none, or started). */
float g_soundrec_s;

/* Test word "rec=NAME,T0,T1" (port tool, the trailer's pictures): the 3D view of every frame whose session clock is in
   [T0, T1] s, read before the HUD is drawn, written as raw RGBA8 rows (the bottom row first) to <port dir>/rec in pieces
   of "recchunk=N" frames (300 by default): NAME_0001.rgba.part, renamed NAME_0001.rgba once full, so that another
   program can compress each piece and take it away while the run goes on. "recstep=N": one frame in N kept (previews).
   "recquit": the program ends once T1 is passed. With "steps=1" every frame is one 1/60 s step of the game, so the
   pieces play at 60 frames a second whatever the machine's own frame rate. */
char g_rec_name[64];
float g_rec_t0, g_rec_t1;
static FILE *g_rec_f;
static uint8_t *g_rec_px;
int g_rec_w, g_rec_h, g_rec_done, g_rec_quit, g_rec_chunk = 300, g_rec_step = 1;
static unsigned g_rec_frames, g_rec_seen, g_rec_piece;
/* "skyfrom=T" with "skytest=" (the trailer's storm): skytest's lightning held back until the session's clock T. */
float g_sky_from, g_sky_args[4];
/* "testpriv" with "testday" (the trailer's empty track at dawn): the private Test Day. */
int g_testpriv;

/* The open piece closed and renamed to its final name. */
static void rec_close_piece(void) {
    char a[PATH_CAP], b[PATH_CAP];
    if (!g_rec_f) return;
    fclose(g_rec_f);
    g_rec_f = 0;
    snprintf(b, sizeof(b), "%s/rec/%s_%04u.rgba", plat_port_dir(), g_rec_name, g_rec_piece);
    snprintf(a, sizeof(a), "%s.part", b);
    remove(b);
    rename(a, b);
}

void rec_frame(void) {
    char path[PATH_CAP], line[PATH_CAP + 96];
    int w = (int)SCREEN_W, h = (int)SCREEN_H;
    float t;
    if (g_sky_from > 0 && race_clock() >= g_sky_from) {
        sky_test(g_sky_args[0], g_sky_args[1], g_sky_args[2], g_sky_args[3]);
        g_sky_from = 0;
        log_line("skyfrom: the lightning of skytest begins");
    }
    if (!g_rec_name[0] || g_rec_done) return;
    t = race_clock();
    if (t <= 0 || t < g_rec_t0) return;
    if (t > g_rec_t1 || (g_rec_w && (w != g_rec_w || h != g_rec_h))) {
        rec_close_piece();
        free(g_rec_px);
        g_rec_px = 0;
        g_rec_done = 1;
        snprintf(line, sizeof(line), "rec: %s ended at %.3f s, %u frames of %dx%d in %u pieces", g_rec_name, (double)t, g_rec_frames, g_rec_w, g_rec_h,
                 g_rec_piece);
        log_line(line);
        if (g_rec_quit) plat_exit();
        return;
    }
    if (g_rec_seen++ % (unsigned)g_rec_step != 0) return;
    if (!g_rec_px) {
        if (w <= 0 || h <= 0) return;
        snprintf(path, sizeof(path), "%s/rec", plat_port_dir());
        plat_mkdir(path);
        g_rec_px = malloc((size_t)w * (size_t)h * 4);
        if (!g_rec_px) {
            g_rec_done = 1;
            log_line("rec: the recording could not start");
            return;
        }
        g_rec_w = w;
        g_rec_h = h;
        snprintf(line, sizeof(line), "rec: %s started at %.3f s, %dx%d, one frame in %d, pieces of %d frames", g_rec_name, (double)t, w, h, g_rec_step,
                 g_rec_chunk);
        log_line(line);
    }
    if (!g_rec_f) {
        g_rec_piece++;
        snprintf(path, sizeof(path), "%s/rec/%s_%04u.rgba.part", plat_port_dir(), g_rec_name, g_rec_piece);
        g_rec_f = fopen(path, "wb");
        if (!g_rec_f) {
            g_rec_done = 1;
            log_line("rec: a piece could not be opened");
            return;
        }
    }
    gfx_finish();
    if (gfx_read_pixels(0, 0, w, h, g_rec_px)) {
        fwrite(g_rec_px, 4, (size_t)w * (size_t)h, g_rec_f);
        g_rec_frames++;
        if (g_rec_frames % (unsigned)g_rec_chunk == 0) rec_close_piece();
    }
}

/* Test word "conehit" (with walldrive; PORTING "Detached parts and objects (the game's rule)"): 4 s after the green,
   the track's first cone is set down 25 m ahead of the player's car on its way; then its state and the player's hits go
   to the log every quarter of a second for 8 s. */
int g_conehit;

static void conehit_step(int t) {
    static int id = -1;
    char line[200];
    if (!g_conehit) return;
    if (t == 240) {
        float pos[3], rot[9], vel[3];
        phys_body(pos, rot, vel);
        id = objects_test_drop(OBJ_CONE, pos[0] - rot[6] * 25.0f, pos[2] - rot[8] * 25.0f);
        snprintf(line, sizeof(line), "conehit: object %d set down 25 m ahead at %.1f km/h", id, 3.6f * sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]));
        log_line(line);
    }
    if (id >= 0 && t > 240 && t <= 720 && t % 15 == 0) {
        float p[3], up[3], v, j = 0, age, pt[3];
        int awake;
        if (!objects_test_state(id, p, up, &v, &awake)) return;
        phys_last_impact(&age, &j, pt);
        snprintf(line, sizeof(line), "conehit: t %.2f s object (%.2f %.2f %.2f) up (%.2f %.2f %.2f) %.2f m/s awake %d; player last impact %.0f N s %.2f s ago",
                 t / 60.0f, p[0], p[1], p[2], up[0], up[1], up[2], v, awake, j, age);
        log_line(line);
    }
}

/* Test word "partlog" (with walldrive; PORTING "Detached parts and objects (the game's rule)"): the pieces knocked off
   the cars, as the drawing has their objects, every quarter of a second: car key, type, place, origin, up axis, own
   shadow. */
int g_partlog;

static void partlog_step(int t) {
    char line[220];
    float pos[3], rot[9];
    int id, n, car, type, index, shadow;
    if (!g_partlog || t % 15 != 0) return;
    n = objects_drawn_count();
    for (id = 0; id < n; id++) {
        if (!objects_drawn_piece(id, &car, &type, &index, &shadow, pos, rot)) continue;
        snprintf(line, sizeof(line), "partlog: t %.2f s object %d car %d type %d index %d at (%.2f %.2f %.2f) up (%.2f %.2f %.2f) shadow %d",
                 t / 60.0f, id, car, type, index, pos[0], pos[1], pos[2], rot[3], rot[4], rot[5], shadow);
        log_line(line);
    }
    /* Every awake object (the track's too), with its speed: a flight or a state that is not a number shows here. */
    n = objects_count();
    for (id = 0; id < n; id++) {
        float p[3], up[3], v;
        int awake;
        if (!objects_test_state(id, p, up, &v, &awake) || !awake) continue;
        snprintf(line, sizeof(line), "partlog: t %.2f s awake %d type %d at (%.2f %.2f %.2f) up (%.2f %.2f %.2f) %.2f m/s", t / 60.0f, id,
                 objects_type(id), p[0], p[1], p[2], up[0], up[1], up[2], v);
        log_line(line);
    }
}

/* Test word "hublog" (~Hub Damage, port.h): the player's car and AI car 0, as drawn, every quarter of a second of the
   driving frames after the green (race_test_hub_line), and our car's in a replay (replaytest). */
int g_hublog;
/* Test word "camfix=N" (port tool): once the race is green, the player's own camera N (0 cockpit, 1 TV cockpit, 2 nose,
   3 swingman, 4 trackside), held: the pictures of a run at one view. */
int g_camfix = -1;
/* "camfixnow" (port tool, the trailer's pictures): camfix's camera set as soon as the player is in the car, on the grid
   too (an outside camera draws every car whole, the followed one included). */
int g_camfix_now;

static void camfix_step(void) {
    static const char *const k_name[3] = {"Cockpit", "TV Cockpit", "Nose"};
    static int done;
    int k;
    if (g_camfix < 0 || done || !race_active() || (!race_green() && !g_camfix_now) || !race_driving()) return;
    done = 1;
    if (g_camfix == 3) race_camera_press(RACE_CAMS_SWINGMAN);
    else if (g_camfix == 4) race_camera_press(RACE_CAMS_TRACKING);
    else
        for (k = 0; k < 4 && strcmp(race_camera_name(), k_name[g_camfix]) != 0; k++) race_camera_press(RACE_CAMS_DRIVING);
}

CameraSequence g_camseq;

static void camseq_step(void) {
    static const char *const k_name[3] = {"Cockpit", "TV Cockpit", "Nose"};
    char line[96];
    int k, v;
    if (g_camseq.done >= g_camseq.n || !race_active() || race_clock() < (double)g_camseq.t[g_camseq.done]) return;
    v = g_camseq.v[g_camseq.done++];
    if (v == 3) race_camera_press(RACE_CAMS_SWINGMAN);
    else if (v == 4) race_camera_press(RACE_CAMS_TRACKING);
    else if (v >= 0 && v < 3)
        for (k = 0; k < 4 && strcmp(race_camera_name(), k_name[v]) != 0; k++) race_camera_press(RACE_CAMS_DRIVING);
    snprintf(line, sizeof(line), "camseq: view %s at %.2f s", race_camera_name(), race_clock());
    log_line(line);
}

/* Test word "hubwatch" (port tool; ~Hub Damage): every 2 s of the session's clock, each AI car whose hub is moved
   (race_test_hub_watch), at the monitor, in the car and on a dedicated server alike; with it the queue behind that car
   (the AI cars running within 150 m behind it on the lap) and the AI cars that passed it since its hub moved (each
   crossing of its place from behind to ahead within half a lap). */
int g_hubwatch;

void hubwatch_step(void) {
    static double next;
    static float *gap;
    static int *passed, cap;
    char line[1300];
    float L = track_lap_length(), at[GAME_SLOTS];
    int i, j, n = ai_count();
    if (!g_hubwatch || !race_active()) return;
    if (race_clock() < next - 10.0) next = 0;
    if (race_clock() < next) return;
    next = race_clock() + 2.0;
    if (n > cap) {
        free(gap);
        free(passed);
        gap = xmalloc((size_t)n * (size_t)n * sizeof(*gap));
        passed = xmalloc((size_t)n * sizeof(*passed));
        memset(gap, 0, (size_t)n * (size_t)n * sizeof(*gap));
        memset(passed, 0, (size_t)n * sizeof(*passed));
        cap = n;
    }
    for (i = 0; i < n && i < GAME_SLOTS; i++) {
        int laps = 0;
        float d = 0;
        ai_timing(i, &laps, 0, &d, 0);
        at[i] = (float)laps * L + d;
    }
    for (i = 0; i < n && i < GAME_SLOTS; i++) {
        int behind = 0;
        size_t k;
        if (!race_test_hub_watch(i, line, sizeof(line) - 60)) continue;
        for (j = 0; j < n && j < GAME_SLOTS; j++) {
            float g = at[j] - at[i], was = gap[(size_t)i * (size_t)n + (size_t)j];
            if (j == i) continue;
            if (g < 0 && g > -150.0f) behind++;
            if (was < 0 && was > -0.5f * L && g > 0 && g < 0.5f * L) passed[i]++;
            gap[(size_t)i * (size_t)n + (size_t)j] = g;
        }
        k = strlen(line);
        snprintf(line + k, sizeof(line) - k, " | queue %d within 150 m behind, passed by %d", behind, passed[i]);
        log_line(line);
    }
}

void hublog_step(void) {
    static int t;
    char line[700];
    camfix_step();
    camseq_step();
    hubwatch_step();
    if (!g_hublog || !race_active() || !race_green() || !race_driving() || t++ % 15 != 0) return;
    if (race_test_hub_line(0, line, sizeof(line))) log_line(line);
    if (race_test_hub_line(1, line, sizeof(line))) log_line(line);
}

void walldrive_step(RaceInput *in) {
    static int frame;
    int t;
    if (!g_walldrive || !race_driving() || !race_green()) return;
    t = frame++;
    conehit_step(t);
    partlog_step(t);
    in->forced = 1;
    in->steer = 0;
    in->throttle = g_wallthrottle;
    in->brake = 0;
    in->handbrake = 0;
    if (t % 150 == 2 && t / 150 < 6) in->select_gear = 1 + t / 150;
    if (t % 30 == 0) {
        char line[160];
        float pos[3], rot[9], vel[3];
        phys_body(pos, rot, vel);
        snprintf(line, sizeof(line), "walldrive: t %.1f s gear %d %.1f km/h at (%.2f %.2f %.2f) heading (%.2f %.2f)", t / 60.0f, phys_gear(),
                 3.6f * sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]), pos[0], pos[1], pos[2], -rot[6], -rot[8]);
        log_line(line);
    }
}

/* Test word "roam" (port tool; PORTING "Regions while driving"): once the race is green, the player's car is put on
   the first point of roam.txt (the port's folder: one point a line, "x z [km/h]", 80 km/h without) headed to the
   second, then driven from point to point by a pursuit of the route 12 m and 0.7 s ahead, at the points' speed and what
   the route's turns allow (4 m/s2 sideways, braking at 4), the game's automatic box shifting (Shift Mode 3 for the
   run); every second a line: the time, the point aimed at, the speed, the place and the height of the car's origin
   over the ground under it ("no ground": none under it). A car that went less than 3 m in 3 s backs up 4 s, its wheel
   turned the other way, then goes on; a stopped engine is started again (neutral, the starter). At the route's end the
   car brakes and a line says so. With "steps=1" each frame is one step, so the same commands every run. */
int g_roam;
static struct {
    float (*p)[3]; /* x, z, m/s */
    int n, cap, next, done, backs, starts;
    float stuck_at[2]; /* where the car was when its 3 s began */
    double next_log, last_shift, stuck_since, back_until, last_start;
} g_rm;

static int roam_read(void) {
    char path[PATH_CAP], line[160];
    uint8_t *text = 0;
    size_t size = 0;
    const char *cur;
    port_dir_path(path, sizeof(path), "roam.txt");
    if (!read_file(path, &text, &size)) return 0;
    text = realloc(text, size + 1);
    if (!text) return 0;
    text[size] = 0;
    for (cur = (const char *)text; *cur;) {
        size_t len = strcspn(cur, "\r\n");
        float x, z, kmh = 80.0f;
        snprintf(line, sizeof(line), "%.*s", (int)(len < sizeof(line) ? len : sizeof(line) - 1), cur);
        cur += len;
        while (*cur == '\r' || *cur == '\n') cur++;
        if (sscanf(line, "%f %f %f", &x, &z, &kmh) < 2 || !LIST_ROOM(g_rm.p, g_rm.cap, g_rm.n + 1)) continue;
        g_rm.p[g_rm.n][0] = x;
        g_rm.p[g_rm.n][1] = z;
        g_rm.p[g_rm.n][2] = kmh / 3.6f;
        g_rm.n++;
    }
    free(text);
    return g_rm.n >= 2;
}

/* The car put standing on the route's first point, headed to the second, the ground under it made first. */
static void roam_put(void) {
    float at[1][3] = {{g_rm.p[0][0], 0.0f, g_rm.p[0][1]}}, pos[3], gy = 0, yaw;
    char line[200];
    track_drive_step((const float (*)[3])at, 1);
    if (!track_height_draw(at[0][0], at[0][2], 1.0e4f, &gy, 0)) {
        log_line("roam: no ground under the route's first point");
        g_rm.done = 1;
        return;
    }
    pos[0] = at[0][0], pos[1] = gy, pos[2] = at[0][2];
    yaw = atan2f(-(g_rm.p[1][0] - pos[0]), -(g_rm.p[1][1] - pos[2]));
    race_test_put(pos, yaw);
    g_rm.next = 1;
    g_rm.stuck_since = -1.0;
    snprintf(line, sizeof(line), "roam: %d points, the car put at (%.1f %.2f %.1f) heading %.3f", g_rm.n, pos[0], pos[1],
             pos[2], yaw);
    log_line(line);
}

/* The point to steer at: look metres along the route from the car through its next point. */
static void roam_aim(const float pos[3], float look, float aim[2]) {
    float dist = 0, x = pos[0], z = pos[2];
    int k;
    aim[0] = g_rm.p[g_rm.n - 1][0], aim[1] = g_rm.p[g_rm.n - 1][1];
    for (k = g_rm.next; k < g_rm.n; k++) {
        float qx = g_rm.p[k][0], qz = g_rm.p[k][1], seg = sqrtf((qx - x) * (qx - x) + (qz - z) * (qz - z));
        if (dist + seg >= look) {
            float f = seg > 0.0f ? (look - dist) / seg : 0.0f;
            aim[0] = x + f * (qx - x), aim[1] = z + f * (qz - z);
            return;
        }
        dist += seg;
        x = qx, z = qz;
    }
}

/* The speed the route allows over the next 300 m: each point's own, and each turn through three points 8 m apart or
   more (4 m/s2 sideways, braking at 4 to it). The turns are taken from three points behind the next one, so that the
   turn the car is in counts too. */
static float roam_speed(void) {
    float px[64], pz[64], pd[64], dist = 0, target = g_rm.p[g_rm.next][2];
    int k = g_rm.next > 3 ? g_rm.next - 3 : 0, m = 0;
    px[0] = g_rm.p[k][0], pz[0] = g_rm.p[k][1], pd[0] = 0;
    for (k++; k < g_rm.n && dist < 300.0f; k++) {
        float qx = g_rm.p[k][0], qz = g_rm.p[k][1];
        if (k > g_rm.next) {
            float sx = qx - g_rm.p[k - 1][0], sz = qz - g_rm.p[k - 1][1];
            dist += sqrtf(sx * sx + sz * sz);
        }
        if (k >= g_rm.next && g_rm.p[k][2] < target) target = g_rm.p[k][2];
        if (m < 63 && (qx - px[m]) * (qx - px[m]) + (qz - pz[m]) * (qz - pz[m]) >= 64.0f) {
            m++;
            px[m] = qx, pz[m] = qz, pd[m] = dist;
        }
    }
    for (k = 1; k + 1 <= m; k++) {
        float ux = px[k] - px[k - 1], uz = pz[k] - pz[k - 1], wx = px[k + 1] - px[k], wz = pz[k + 1] - pz[k];
        float sx = ux + wx, sz = uz + wz;
        float lu = sqrtf(ux * ux + uz * uz), lw = sqrtf(wx * wx + wz * wz), ls = sqrtf(sx * sx + sz * sz);
        float kap, vc;
        if (lu < 1.0f || lw < 1.0f || ls < 1.0f) continue;
        kap = 2.0f * fabsf(ux * wz - uz * wx) / (lu * lw * ls);
        if (kap < 1.0e-4f) continue;
        vc = sqrtf(4.0f / kap);
        vc = sqrtf(vc * vc + 2.0f * 4.0f * pd[k]);
        if (vc < target) target = vc;
    }
    return target;
}

/* The game's automatic box shifts (Shift Mode 3); first gear is taken from neutral or reverse, at most every 0.3 s. */
static void roam_first_gear(RaceInput *in) {
    double now = race_clock();
    if (now - g_rm.last_shift <= 0.3 && now >= g_rm.last_shift) return;
    if (phys_gear() < 1) {
        in->select_gear = 1;
        g_rm.last_shift = now;
    }
}

/* A car that went less than 3 m in 3 s (against a wall, a rail, a tree) backs up 4 s in reverse, its wheel turned the
   other way; 1 while it does. */
static int roam_backing(RaceInput *in, const float pos[3]) {
    double now = race_clock();
    float dx = pos[0] - g_rm.stuck_at[0], dz = pos[2] - g_rm.stuck_at[1];
    if (now < g_rm.back_until) {
        if (phys_gear() != -1) in->select_gear = -1;
        in->throttle = 0.7f;
        in->steer = -in->steer;
        return 1;
    }
    if (g_rm.stuck_since < 0.0 || now < g_rm.stuck_since || dx * dx + dz * dz > 9.0f) {
        g_rm.stuck_since = now;
        g_rm.stuck_at[0] = pos[0], g_rm.stuck_at[1] = pos[2];
        return 0;
    }
    if (now - g_rm.stuck_since < 3.0) return 0;
    {
        char line[160];
        snprintf(line, sizeof(line), "roam: t %.1f held still at (%.1f %.2f %.1f), backing up (%d)", now, pos[0], pos[1],
                 pos[2], ++g_rm.backs);
        log_line(line);
    }
    g_rm.back_until = now + 4.0;
    g_rm.stuck_since = -1.0;
    g_rm.last_shift = now + 4.0;
    return 1;
}

/* A stopped engine (a stall after a hit: a profile that binds the Starter key keeps it from restarting by itself):
   neutral, and the starter every 2 s; 1 while it is stopped. */
static int roam_engine(RaceInput *in) {
    double now = race_clock();
    char line[120];
    if (phys_rpm() >= 300.0f) return 0;
    if (phys_gear() != 0) in->select_gear = 0;
    if (now - g_rm.last_start <= 2.0 && now >= g_rm.last_start) return 1;
    in->starter = 1;
    g_rm.last_start = now;
    snprintf(line, sizeof(line), "roam: t %.1f the engine stopped, the starter (%d)", now, ++g_rm.starts);
    log_line(line);
    return 1;
}

static void roam_log(const float pos[3], float v, float target) {
    char line[220];
    float gy = 0;
    if (race_clock() < g_rm.next_log && race_clock() > g_rm.next_log - 2.0) return;
    g_rm.next_log = race_clock() + 1.0;
    size_t n;
    snprintf(line, sizeof(line), "roam: t %.1f point %d/%d %.1f km/h (target %.1f) gear %d %.0f rpm at (%.1f %.2f %.1f)",
             race_clock(), g_rm.next, g_rm.n, v * 3.6f, target * 3.6f, phys_gear(), phys_rpm(), pos[0], pos[1], pos[2]);
    n = strlen(line);
    if (track_height_draw(pos[0], pos[2], pos[1] + 2.0f, &gy, 0)) {
        snprintf(line + n, sizeof(line) - n, " %.2f m over the ground", pos[1] - gy);
    } else {
        snprintf(line + n, sizeof(line) - n, " no ground");
    }
    log_line(line);
}

void roam_step(RaceInput *in) {
    float pos[3], rot[9], vel[3], aim[2], target, v, d[3], lx, lz, look;
    if (!g_roam || !race_driving() || !race_green()) return;
    if (!g_rm.n && !g_rm.done && !roam_read()) {
        log_line("roam: roam.txt has fewer than two points");
        g_rm.done = 1;
    }
    if (g_rm.done) return;
    in->forced = 1;
    in->steer = in->throttle = in->brake = in->handbrake = 0;
    if (!g_rm.next) {
        roam_put();
        in->brake = 1.0f;
        return;
    }
    phys_body(pos, rot, vel);
    v = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
    /* The next point is passed once the car is within 15 m of it or past its perpendicular. */
    while (g_rm.next < g_rm.n) {
        float qx = g_rm.p[g_rm.next][0] - pos[0], qz = g_rm.p[g_rm.next][1] - pos[2];
        float sx = g_rm.p[g_rm.next][0] - g_rm.p[g_rm.next - 1][0];
        float sz = g_rm.p[g_rm.next][1] - g_rm.p[g_rm.next - 1][1];
        if (qx * qx + qz * qz > 225.0f && qx * sx + qz * sz > 0.0f) break;
        g_rm.next++;
    }
    if (g_rm.next >= g_rm.n) {
        log_line("roam: the end of the route");
        roam_log(pos, v, 0.0f);
        in->brake = 1.0f;
        g_rm.done = 1;
        return;
    }
    roam_aim(pos, 12.0f + 0.7f * v, aim);
    target = roam_speed();
    d[0] = aim[0] - pos[0], d[1] = 0.0f, d[2] = aim[1] - pos[2];
    lx = rot[0] * d[0] + rot[2] * d[2];
    lz = rot[6] * d[0] + rot[8] * d[2];
    look = sqrtf(lx * lx + lz * lz);
    if (look < 1.0f) look = 1.0f;
    in->steer = fmaxf(-1.0f, fminf(1.0f, -20.0f * lx / (look * look)));
    if (roam_engine(in) || roam_backing(in, pos)) {
        roam_log(pos, v, target);
        return;
    }
    if (v < target) in->throttle = fmaxf(0.0f, fminf(1.0f, 0.3f + 0.4f * (target - v)));
    else if (v > target + 0.5f) in->brake = fmaxf(0.0f, fminf(1.0f, 0.5f * (v - target)));
    roam_first_gear(in);
    roam_log(pos, v, target);
}

/* Test word "geardrive" (port tool; manual "More than seven forward gears (an extension of the engine)"): once the race
   is green, the player's car goes straight ahead at full throttle from first gear (the auto clutch and the throttle
   control aid at 3, as limitdrive) and shifts up as a player at the paddle does (the sequential request, as Shift Up)
   each time its revs pass 95 % of its rev limit, at most every 0.3 s, up to its last forward gear; every quarter of a
   second a line: the session's time, the gear engaged, the gears, the revs, the speed. */
int g_geardrive;
/* "mppilot=V[,S]" (port tool, race_net.c race_test_pilot): the player's car driven along the line at V km/h at most
   (from grid slot S outside a race); with "pilotgap=G" it holds its place G m behind the car it follows in the
   formation's and a caution's queue. */
float g_mppilot;
int g_mppilot_slot;
/* "veh=FILE.veh" for a client of "mpjoin": its car in the server's series (CLIENT TEAM SELECT's choice). */
char g_mpjoin_veh[64];

void geardrive_step(RaceInput *in) {
    static int frame, last = -1000;
    int t;
    if (!g_geardrive || !race_driving() || !race_green()) return;
    t = frame++;
    if (t == 0) {
        /* The car's gearbox ratios, gear by gear. */
        char line[600];
        size_t n;
        int g;
        snprintf(line, sizeof(line), "geardrive: %d forward gears, ratios", phys_gear_count());
        for (g = 1; g <= phys_gear_count(); g++) {
            n = strlen(line);
            snprintf(line + n, sizeof(line) - n, " %.3f", phys_gear_ratio(g));
        }
        log_line(line);
    }
    in->forced = 1;
    in->steer = 0;
    in->throttle = 1.0f;
    in->brake = 0;
    in->handbrake = 0;
    if (phys_gear() < 1) {
        if (t - last > 18) {
            in->select_gear = 1;
            last = t;
        }
    } else if (phys_gear() < phys_gear_count() && phys_rpm() > 0.95f * phys_rev_limit() && t - last > 18) {
        in->shift = 1;
        last = t;
    }
    if (t % 15 == 0) {
        char line[160];
        snprintf(line, sizeof(line), "geardrive: t %.2f gear %d of %d rpm %.0f speed %.1f km/h", race_clock(), phys_gear_shown(), phys_gear_count(),
                 phys_rpm(), phys_speed() * 3.6f);
        log_line(line);
    }
}

/* Test word "ffbdrive=NAME" (port tool; PORTING "Force feedback: the port's model"): once the race is green, the
   player's car driven by a script for the force feedback's curves (with "ffblog"), on the frame count alone:
   "park": 8 s at rest, the brakes held, the wheel swept from lock to lock every 4 s; then 12 s rolling in first at a
   fifth of the throttle, swept likewise; then full throttle, the wheel let go. "corner": up to 60 km/h on a straight
   (the speed held), then the steering from 0 to 0.8 in 6 s, held 2 s, let go over 0.5 s. A line every half second. */
int g_ffbdrive; /* 1 park, 2 corner */

void ffbdrive_step(RaceInput *in) {
    static int frame;
    int t;
    float v;
    if (!g_ffbdrive || !race_driving() || !race_green()) return;
    t = frame++;
    v = phys_speed();
    in->forced = 1;
    in->steer = 0;
    in->throttle = 0;
    in->brake = 0;
    in->handbrake = 0;
    if (t == 2) in->select_gear = 1;
    if (g_ffbdrive == 1) {
        if (t < 8 * 60) {
            in->brake = 1.0f;
            in->steer = sinf(6.2831853f * (float)t / 240.0f);
        } else if (t < 20 * 60) {
            in->throttle = 0.2f;
            in->steer = sinf(6.2831853f * (float)(t - 8 * 60) / 240.0f);
        } else {
            in->throttle = 1.0f;
        }
    } else {
        /* the speed held by the pedals (a frame's proportional step), the steering from the frame count */
        float e = 60.0f / 3.6f - v;
        in->throttle = e > 0 ? (e > 3.0f ? 1.0f : 0.3f + 0.23f * e) : 0.0f;
        in->brake = e < -1.0f ? 0.3f : 0.0f;
        if (t > 2 && t < 600 && t % 150 == 2) in->select_gear = 1 + t / 150;
        if (t >= 600 && t < 600 + 360) in->steer = 0.8f * (float)(t - 600) / 360.0f;
        else if (t >= 960 && t < 1080) in->steer = 0.8f;
        else if (t >= 1080 && t < 1110) in->steer = 0.8f * (1.0f - (float)(t - 1080) / 30.0f);
    }
    if (t % 30 == 0) {
        char line[160];
        snprintf(line, sizeof(line), "ffbdrive: t %.1f s gear %d %.1f km/h steer %.3f throttle %.2f brake %.2f", t / 60.0f, phys_gear(), 3.6f * v, in->steer,
                 in->throttle, in->brake);
        log_line(line);
    }
}

/* Test word "pitdrive=B,S,G" (port tool): 3 s after the green the stop is asked and the player's car is put in the pit
   lane B metres before its stall's mark and S metres to the stall's right (race_test_pit_place), standing in first
   gear; then it is driven in like a driver: steered onto the stall's axis, at most 7 m/s, slowing (1.5 m/s2) to stop
   its point R G metres along the stall's axis from the mark (G < 0: short of it, G > 0: past it), held on the brake once
   stopped. Every quarter of a second within 40 m: what the service's start reads (pit_update), and when the stop's state
   changes. With "pitstopgo" (port tool, the animated crew's stop/go: "A stop that ends early"), a stop/go penalty of
   10 s is given with the request (race_test_pit_request), so that the stop serves it alone. */
float g_pitdrive_back = -1.0f, g_pitdrive_side, g_pitdrive_goal;
int g_pitdrive_stopgo;
/* Test word "mppitswap=T" (port tool, the multiplayer's swap at a stop): at the session's clock T, the player driving,
   the pit menu's DRIVER line on the car's second driver (a co-driver riding it), then the stop as "pitdrive=30,0,0" drives
   it, in any session (the script of the pitdrive word, the test pilot "mppilot" stopped meanwhile). */
float g_mppitswap_t = -1.0f;
int g_mppitswap_on;
/* Test word "fuelat=T,L[,T2]" (port tool): at the session's clock T, the player driving, the tank set to L litres (a
   stop for fuel soon after, the AI driving the car too: the minimum stop's tests, crew.h), and again at T2 when it is
   given (a second stop: its crew called again); each once a session (a restarted race sets them again: its clock goes
   back). */
float g_fuelat_t = -1.0f, g_fuelat_l, g_fuelat_t2 = -1.0f, g_fuelat_seen;
static unsigned g_fuelat_done; /* bit 0 the tank set at T, bit 1 at T2 */

void fuelat_step(void) {
    char line[96];
    int k;
    if (g_fuelat_t < 0) return;
    if (race_clock() < g_fuelat_seen) g_fuelat_done = 0;
    g_fuelat_seen = race_clock();
    if (!race_driving()) return;
    for (k = 0; k < 2; k++) {
        float at = k ? g_fuelat_t2 : g_fuelat_t;
        if (at < 0 || ((g_fuelat_done >> k) & 1u) || race_clock() < at) continue;
        phys_set_fuel(g_fuelat_l);
        snprintf(line, sizeof(line), "fuelat: t %.2f the tank set to %.1f L%s", race_clock(), g_fuelat_l,
                 k ? " again" : "");
        log_line(line);
        g_fuelat_done |= 1u << k;
    }
}

void pitdrive_step(RaceInput *in) {
    static int frame, placed, last_state = -1;
    RacePitProbe p;
    float d, vt, steer;
    char line[400];
    if (g_mppitswap_t >= 0 && !g_mppitswap_on && race_driving() && race_clock() >= g_mppitswap_t) {
        g_mppitswap_on = 1;
        g_pitdrive_back = 30.0f, g_pitdrive_side = 0, g_pitdrive_goal = 0;
        race_test_pit_driver(1);
        frame = 179;
        log_line("mppitswap: the DRIVER line on the second driver, the stop asked");
    }
    if (g_pitdrive_back < 0 || !race_driving() || (!race_green() && !g_mppitswap_on)) return;
    frame++;
    if (frame < 180) return;
    if (!placed) {
        placed = 1;
        if (g_pitdrive_stopgo) race_test_pit_request(1);
        race_test_pit_place(g_pitdrive_back, g_pitdrive_side);
        log_line(g_pitdrive_stopgo ? "pitdrive: a stop/go given, the stop asked, the car put in the lane before its stall"
                                   : "pitdrive: the stop asked, the car put in the lane before its stall");
    }
    if (!race_test_pit_probe(&p)) return;
    /* the distance left to the point where R is to stop */
    d = g_pitdrive_goal - p.along;
    in->forced = 1;
    in->handbrake = 0;
    if (frame < 240) in->select_gear = 1;
    /* onto the stall's axis: the side error and the heading (the nose to the right: turn > 0) */
    steer = 0.35f * p.side + 1.8f * p.turn;
    in->steer = steer < -1.0f ? -1.0f : steer > 1.0f ? 1.0f : steer;
    vt = d > 0.15f ? sqrtf(2.0f * 1.5f * d) : 0.0f;
    if (vt > 7.0f) vt = 7.0f;
    if (vt <= 0.0f) {
        in->throttle = 0;
        in->brake = 1.0f;
    } else if (p.speed < vt) {
        in->throttle = 0.25f * (vt - p.speed) > 0.5f ? 0.5f : 0.25f * (vt - p.speed);
        in->brake = 0;
    } else {
        in->throttle = 0;
        in->brake = 0.4f * (p.speed - vt) > 1.0f ? 1.0f : 0.4f * (p.speed - vt);
    }
    if ((d < 40.0f && frame % 15 == 0) || p.state != last_state) {
        snprintf(line, sizeof(line), "pitdrive: t %.2f state %d arrived %d in_pits %d: R %.2f m to go, %.2f across (side %+.2f), dist3 %.2f, dot %.3f, "
                 "%.2f m/s, front_z %.2f, outline %.2f, R along %.2f | steer %.2f throttle %.2f brake %.2f",
                 race_clock(), p.state, p.arrived, p.in_pits, d, p.across, p.side, p.dist3, p.dot, p.speed, p.front_z, p.outline_len, p.along,
                 in->steer, in->throttle, in->brake);
        log_line(line);
        last_state = p.state;
    }
}

/* Test word "lanefollow=B,G[,E]" (port tool; manual "AI: the human player in the pit lane"): the user's case, the human
   player slowing down in the lane to turn into his stall with an AI car behind him. 3 s after the green his car is put
   standing at its garage's spot (out of the way); when an AI car going to a stall past his comes G metres behind the
   lane point B metres before his stall's lane point (along the pit branch, or along the lap while it is on the track;
   no other car driving on the lane from it to 40 m past the point: ai_test_lane_trigger), his car is put standing on
   the lane's line there, its stop asked and its engine running (E = 1: a point of the pit branch before the XPITIN
   line, the car out of the pits until it crosses it), and driven like a driver: along the lane's line at the lane's
   limit less 0.5 m/s (throttle with an integral, 0.6 at most under 8 m/s, gears by the revs), then braking hard (target speed sqrt(3^2 + 2 x 9 x d), d the lane
   distance left to three times the stall's offset from the lane's line, 8 m at least, before his stall's lane point)
   down to 3 m/s, then onto his stall (steered at its mark, the heading against the stall's axis; 3 m/s at most, 1.5
   m/s2 down to its mark), held on the brake there. The AI cars behind him on the lane log every
   tick ("lanefollow:" lines, ai.c lf_journal), the script every 1/6 s ("lanefollow: human ..."). */
float g_lf_back = -1.0f, g_lf_gap, g_lf_entry;

void lanefollow_step(RaceInput *in) {
    static int frame, phase, t_place, last_shift;
    static float thr_i;
    float pos[3], rot[9], vel[3], v, vlim, vt, d, hx, hz, ax, az, cross, dot, steer;
    AiLaneProbe lp;
    char line[320];
    if (g_lf_back < 0 || !race_driving() || !race_green()) return;
    frame++;
    if (frame < 180) return;
    in->forced = 1;
    in->handbrake = 0;
    in->steer = 0;
    in->throttle = 0;
    in->brake = 1.0f;
    if (phase == 0) {
        race_test_lane_put(0, 0, 0);
        log_line("lanefollow: the player's car parked at its garage's spot");
        phase = 1;
        return;
    }
    if (phase == 1) {
        float at[3], yaw;
        int who;
        if (!ai_test_lane_trigger(g_lf_back, g_lf_gap, at, &yaw, &who)) return;
        race_test_lane_put(at, yaw, g_lf_entry > 0 ? 2 : 1);
        ai_test_lane_watch(1);
        snprintf(line, sizeof(line), "lanefollow: t %.2f the player's car put on the lane %.0f m before its stall, ai%d %.0f m behind", race_clock(),
                 g_lf_back, who, g_lf_gap);
        log_line(line);
        phase = 2;
        t_place = frame;
        return;
    }
    phys_body(pos, rot, vel);
    v = sqrtf(vel[0] * vel[0] + vel[2] * vel[2]);
    if (frame - t_place < 30) in->select_gear = 1;
    if (phase == 2) {
        if (!ai_test_lane_probe(pos, 6.0f + 0.5f * v, &lp) || lp.wp < 0) return;
        vlim = race_pit_vp() - 0.5f;
        /* The turn in starts 3 x the stall's offset from the lane's line before its lane point (8 m at least). */
        d = lp.to_stall - (3.0f * fabsf(lp.stall_lat) > 8.0f ? 3.0f * fabsf(lp.stall_lat) : 8.0f);
        vt = sqrtf(9.0f + 18.0f * (d > 0 ? d : 0));
        if (vt > vlim) vt = vlim;
        hx = -rot[6];
        hz = -rot[8];
        ax = lp.aim[0] - pos[0];
        az = lp.aim[2] - pos[2];
        /* the aim's side along (-hz, hx), the side pitdrive's law steers away from (steer > 0 the other way) */
        cross = hx * az - hz * ax;
        dot = hx * ax + hz * az;
        steer = 1.2f * atan2f(-cross, dot);
        in->steer = steer < -1.0f ? -1.0f : steer > 1.0f ? 1.0f : steer;
        in->brake = 0;
        /* Throttle: proportional with an integral (the speed held at the target, as a limiter would). */
        if (v < vt) {
            thr_i += 0.5f * (vt - v) / 60.0f;
            if (thr_i > 0.6f) thr_i = 0.6f;
            in->throttle = 0.3f * (vt - v) + thr_i;
            if (in->throttle > 1.0f) in->throttle = 1.0f;
        } else if (v - vt < 0.7f) {
            thr_i -= 0.5f * (v - vt) / 60.0f;
            if (thr_i < 0) thr_i = 0;
            in->throttle = thr_i - 0.3f * (v - vt) > 0 ? thr_i - 0.3f * (v - vt) : 0;
        } else {
            in->brake = 1.5f * (v - vt) > 1.0f ? 1.0f : 1.5f * (v - vt);
        }
        /* No wheelspin off the line (the throttle 0.6 under 8 m/s). */
        if (v < 8.0f && in->throttle > 0.6f) in->throttle = 0.6f;
        if (frame - last_shift > 30 && phys_gear() >= 1) {
            if (phys_rpm() > 0.9f * phys_rev_limit() && phys_gear() < phys_gear_count() && in->brake == 0 && v > 4.0f * (float)phys_gear()) {
                in->shift = 1;
                last_shift = frame;
            } else if (phys_rpm() < 0.45f * phys_rev_limit() && phys_gear() > 1) {
                in->shift = -1;
                last_shift = frame;
            }
        }
        if (d <= 0) phase = 3;
        if (frame % 10 == 0) {
            snprintf(line, sizeof(line), "lanefollow: human t %.3f phase 2 to_stall %.2f v %.2f vt %.2f thr %.2f brk %.2f gear %d steer %.2f stall_lat %.2f", race_clock(),
                     lp.to_stall, v, vt, in->throttle, in->brake, phys_gear(), in->steer, lp.stall_lat);
            log_line(line);
        }
        return;
    }
    {
        RacePitProbe p;
        if (!race_test_pit_probe(&p)) return;
        d = -p.along;
        /* Toward the mark (its side over the distance left), the heading against the stall's axis. */
        steer = 1.5f * (asinf(p.turn < -1.0f ? -1.0f : p.turn > 1.0f ? 1.0f : p.turn) + atan2f(p.side, d > 1.5f ? d : 1.5f));
        in->steer = steer < -1.0f ? -1.0f : steer > 1.0f ? 1.0f : steer;
        vt = d > 0.15f ? sqrtf(3.0f * d) : 0.0f;
        if (vt > 3.0f) vt = 3.0f;
        in->brake = 0;
        if (vt <= 0) in->brake = 1.0f;
        else if (p.speed < vt) in->throttle = 0.25f * (vt - p.speed) > 0.5f ? 0.5f : 0.25f * (vt - p.speed);
        else in->brake = 0.4f * (p.speed - vt) > 1.0f ? 1.0f : 0.4f * (p.speed - vt);
        if (frame - last_shift > 20 && phys_gear() > 1) {
            in->shift = -1;
            last_shift = frame;
        }
        if (frame % 10 == 0) {
            snprintf(line, sizeof(line), "lanefollow: human t %.3f phase 3 mark %.2f across %.2f v %.2f state %d arrived %d", race_clock(), d, p.across,
                     p.speed, p.state, p.arrived);
            log_line(line);
        }
        if (frame - t_place > 60 * 60) ai_test_lane_watch(0);
    }
}

void hudtest_step(HudInput *hi, RaceInput *in) {
    static int frame;
    int t = frame++, phase = t % 360;
    char line[200];
    if (!g_hudtest) return;
    if (phase == 0 && t > 0) {
        hi->page_step = 1;
        snprintf(line, sizeof(line), "hudtest page %d", (hud_page() + 1) % 7);
        log_line(line);
    }
    if (hud_page() == 2) {
        if (phase == 120) hi->menu_down = 1;
        if (phase == 180) hi->menu_inc = 1;
        if (phase == 240) in->pit_request = 1;
        if (phase == 300) {
            RacePitLine pl[28];
            int sel, n = race_pit_lines(pl, 28, &sel), k;
            for (k = 0; k < n; k++) {
                snprintf(line, sizeof(line), "hudtest pit %s%.23s %.47s", k == sel ? "> " : "", pl[k].label, pl[k].value);
                log_line(line);
            }
        }
    }
}

/* The replay's command from the keys outside the studio (spec_replay 6.3), in the game's order: Up stops (pause); Left
   rewinds (x4 with a Ctrl held, else x1/8 with Down held); Down is slow motion (x1/8); Right fast-forwards (x4); no key
   plays. */
static int replay_key_command(int up, int left, int right, int down, int ctrl) {
    if (up) return REPLAY_PAUSE;
    if (left) return ctrl ? REPLAY_FAST_REWIND : down ? REPLAY_SLOW_REWIND : REPLAY_REWIND;
    if (down) return REPLAY_SLOW;
    if (right) return REPLAY_FAST_FORWARD;
    return REPLAY_PLAY;
}

/* The instant replay's keys from the car: the game's are the keyboard's arrows and Ctrl, fixed keys whatever the
   controller file (a gamepad's d-pad does nothing there). The Vita has no keyboard (~Vita Pad Bindings): its d-pad, L
   or R standing for the Ctrl. */
void replay_keys(unsigned b) {
    if (port_on(PORT_VITA_PAD_BINDINGS))
        replay_command(replay_key_command(!!(b & PLAT_BTN_UP), !!(b & PLAT_BTN_LEFT), !!(b & PLAT_BTN_RIGHT),
                                          !!(b & PLAT_BTN_DOWN), !!(b & (PLAT_BTN_LTRIGGER | PLAT_BTN_RTRIGGER))));
    else
        replay_command(replay_key_command(controls_key_held(200), controls_key_held(203), controls_key_held(205),
                                          controls_key_held(208), controls_key_held(29) || controls_key_held(157)));
}

/* The studio's keys while a file plays (spec_replay 9.8; the game's keyboard): Up pauses; Left plays backward (x4 with
   a Ctrl, x1/8 with Down), Right x4, Down x1/8; once none of them is held after one was, play. Space plays or pauses;
   Ctrl+Z / Ctrl+Y undo / redo once a press. The keys are the keyboard's (the PC): the Vita's d-pad moves the menus'
   cursor there, the studio's buttons do the same. */
void studio_keys(void) {
    static int used, undo_held;
    static int space_was;
    int up = controls_key_held(200), left = controls_key_held(203), right = controls_key_held(205), down = controls_key_held(208);
    int ctrl = controls_key_held(29) || controls_key_held(157), space = controls_key_held(57);
    if (race_instant_active() && !race_driving()) {
        /* The instant replay at the monitor (Auto Monitor Replay): the keys outside the studio. */
        replay_command(replay_key_command(up, left, right, down, ctrl));
        return;
    }
    if (!replay_file_active()) {
        used = 0;
        return;
    }
    if (up) {
        studio_set_speed(STUDIO_PAUSE);
        used = 1;
    } else if (left) {
        studio_set_speed(ctrl ? STUDIO_RR4 : down ? STUDIO_SLOW_BACK : STUDIO_BACK);
        used = 1;
    } else if (right) {
        studio_set_speed(STUDIO_FF4);
        used = 1;
    } else if (down) {
        studio_set_speed(STUDIO_SLOW_FWD);
        used = 1;
    } else if (used) {
        used = 0;
        studio_set_speed(STUDIO_PLAY);
    }
    if (space && !space_was) studio_set_speed(studio_speed() == STUDIO_PAUSE ? STUDIO_PLAY : STUDIO_PAUSE);
    space_was = space;
    if (ctrl && controls_key_held(44)) {
        if (!undo_held) studio_undo();
        undo_held = 1;
    } else if (ctrl && controls_key_held(21)) {
        if (!undo_held) studio_redo();
        undo_held = 1;
    } else {
        undo_held = 0;
    }
}

/* Emulator test word "replaytest" (autotest.txt), with "race drive": 40 s after getting in, an instant replay (the
   speeds in turn: play, rewind, fast forward, slow motion, pause, play to the end); 30 s later a second one ended by the
   command; at 150 s the car is left and the session closed (the .Vcr is written), the REPLAY page opened, its first file
   played in the studio page (play, x4, change of car and of camera), the replay time and the followed car logged every
   second. */
int g_replaytest, g_replaycost; /* "replaycost": only the recorder's line every 5 s */
int g_piecelog; /* "piecelog" (the soft pieces' tests, below): the halves torn off in the replays too */
/* "studiotest" (with a .Vcr in ReplayDir): replaytest's studio half without the drive before it (PORTING "Replay
   Studio"): the replay's track is the run's first load. */
int g_studiotest;
uint64_t g_rt_t0;
void replaytest_log(const char *what) {
    char line[320];
    float speed = 0, rpm = 0;
    int gear = 0;
    char driver[48] = "";
    race_replay_car(driver, sizeof(driver), &speed, &rpm, &gear);
    /* The weather the playback shows (a file's: its recorded states, spec_replay 10.6): rain, wetness on and off the path. */
    snprintf(line, sizeof(line), "replaytest %s: t %.2f cmd %d lb %.2f state %d car %s %.1f km/h %.0f rpm gear %d wx %.3f %.3f %.3f", what,
             replay_time(), replay_current_command(), replay_letterbox(), replay_instant_state(), driver, speed * 3.6f, rpm, gear,
             weather_rain(), weather_wet_on(), weather_wet_off());
    log_line(line);
    if (g_hublog) {
        /* ~Hub Damage: our car's hubs as the replay draws them. */
        char hl[700];
        if (race_test_hub_line(0, hl, sizeof(hl))) log_line(hl);
    }
    if (g_piecelog) {
        /* ~Part Torn Off By The Air: the halves torn off as the replay has their objects. */
        int id, n = objects_drawn_count(), car, type, index, shadow;
        float pos[3], rot[9];
        for (id = 0; id < n; id++) {
            if (!objects_drawn_piece(id, &car, &type, &index, &shadow, pos, rot) || index < PHYS_CHUNK) continue;
            snprintf(line, sizeof(line), "replaytest %s: car %d's half %d of piece type %d index %d at (%.2f %.2f %.2f) up (%.2f %.2f %.2f)", what, car,
                     index / PHYS_CHUNK, type, index % PHYS_CHUNK, pos[0], pos[1], pos[2], rot[3], rot[4], rot[5]);
            log_line(line);
        }
    }
    if (replay_file_active()) {
        /* The studio's timeline and the followed car's timing texts (spec_replay 9, 10.3). */
        char st[600];
        int sec, lap;
        float a, b, c, d;
        replay_lap_info(race_replay_slot(), &sec, &lap, &a, &b, &c, &d);
        snprintf(line, sizeof(line), "replaytest timing: slot %d place %d sector %d lap %d sector %.3f / %.3f lap %.3f / %.3f",
                 race_replay_slot(), replay_place(race_replay_slot()), sec, lap, a, b, c, d);
        log_line(line);
        studio_debug_line(st, sizeof(st));
        log_line(st);
    } else if (race_instant_active() && !race_driving()) {
        snprintf(line, sizeof(line), "replaytest monitor: tape delay %d s", race_tape_delay());
        log_line(line);
    }
}

void replaytest_step(void) {
    static const int cmds[] = {REPLAY_PLAY, REPLAY_PLAY, REPLAY_REWIND, REPLAY_REWIND, REPLAY_FAST_FORWARD, REPLAY_SLOW, REPLAY_SLOW,
                               REPLAY_PAUSE, REPLAY_PLAY};
    static int last_sec = -1;
    uint64_t now = thread_now_us();
    int sec;
    if (!g_replaytest && !g_replaycost) return;
    if (!g_rt_t0) g_rt_t0 = now;
    sec = (int)((now - g_rt_t0) / 1000000ull);
    if (sec == last_sec) return;
    last_sec = sec;
    if (g_replaytest && (sec == 40 || sec == 75)) {
        int ok = race_instant_replay();
        log_line(ok ? "replaytest: instant replay on" : "replaytest: instant replay refused");
    }
    if (race_instant_active()) {
        if (sec >= 40 && sec < 75 && sec - 40 < (int)(sizeof(cmds) / sizeof(cmds[0]))) replay_command(cmds[sec - 40]);
        if (sec == 80) {
            race_instant_replay();
            log_line("replaytest: instant replay command again (end)");
        }
        replaytest_log("instant");
    }
    if (sec % 5 == 0) {
        char line[256];
        if (replay_debug_line(line, sizeof(line))) log_line(line);
    }
}

/* Test word "softreplay=A,B,N" (the soft pieces' tests): A s after the green (the session's clock) an instant replay
   starts, goes back to the session's time B and plays; N pictures (<port dir>/replay_NN.tga) every 0.15 s of its time
   from B, each with the replay's state in the log (replaytest_log, with "hublog" and "piecelog" its pieces); the program
   ends 30 frames after the last. "softreplay=A,B,N,S,K" (the spray's tests): the replay's command S held while it plays
   instead of the keys' (replay.h REPLAY_*: 4 slow motion, x1/8; 5 play; 6 fast forward, x4), and after the N pictures
   the replay paused and K pictures more (replay_pNN.tga) 20 frames apart: a paused replay's picture does not change.
   "softrate=X": the instant replay's play at X times the real time (speeds the game does not have: x0.5, x2). */
float g_srp_at = -1.0f, g_srp_from, g_srp_green = -1.0f;
int g_srp_n, g_srp_stage, g_srp_done, g_srp_cmd = -1, g_srp_pause_n, g_srp_wait;

void softreplay_frame(void) {
    char path[PATH_CAP], line[PATH_CAP + 64];
    if (g_srp_at < 0.0f) return;
    if (g_srp_stage == 0) {
        float t;
        if (!race_active() || !race_green() || !race_driving()) return;
        t = race_clock();
        if (g_srp_green < 0.0f || t < g_srp_green) g_srp_green = t;
        if (t - g_srp_green < g_srp_at) return;
        if (!race_instant_replay()) {
            log_line("softreplay: the instant replay refused");
            g_srp_at = -1.0f;
            return;
        }
        replay_seek(g_srp_from);
        replay_command(g_srp_cmd >= 0 ? g_srp_cmd : REPLAY_PLAY);
        g_srp_stage = 1;
        snprintf(line, sizeof(line), "softreplay: instant replay at %.2f s after the green, from %.2f s of the session", t - g_srp_green, g_srp_from);
        log_line(line);
        return;
    }
    if (g_srp_stage == 1 && race_instant_active() && g_srp_done < g_srp_n && replay_time() >= g_srp_from + 0.15 * g_srp_done) {
        snprintf(path, sizeof(path), "%s/replay_%02d.tga", plat_port_dir(), g_srp_done);
        glview_shot(path);
        replaytest_log("soft");
        g_srp_done++;
        if (g_srp_done >= g_srp_n) {
            g_srp_stage = 2;
            if (g_srp_pause_n > 0) {
                replay_command(REPLAY_PAUSE);
                g_srp_stage = -1;
                g_srp_done = 0;
            }
        }
        return;
    }
    if (g_srp_stage == -1 && race_instant_active() && ++g_srp_wait >= 20) {
        g_srp_wait = 0;
        snprintf(path, sizeof(path), "%s/replay_p%02d.tga", plat_port_dir(), g_srp_done);
        glview_shot(path);
        replaytest_log("soft pause");
        if (++g_srp_done >= g_srp_pause_n) g_srp_stage = 2;
        return;
    }
    if (g_srp_stage >= 2 && ++g_srp_stage == 32) {
        log_line("softreplay: the last picture taken, the test ends");
        plat_exit();
    }
}

/* Set while the menu of Escape holds the session, and at a session's first frame: the next frame starts the game's clock
   again (no catch-up; frame_clock). */
int g_drive_paused;
/* Set by every frame that is not a driving frame (the menus, the monitor, the menu of Escape): the "perf:" and "cmd
   timeacc:" block of the driving frames then leaves that time out (port tool). */
int g_off_drive;

/* The steps beside the drawing (simthread.h): on unless the test word "serial" (autotest.txt) or the port key
   ~Simulation Threads="0" (rfvita_options.ini, a way back to one core on the console). g_par_drawn: the last frame drew
   the race (a driving frame or the menu of Escape), so the views' preparation reads the state it read. */
int g_par_mode = 1;
int g_par_drawn;
/* The time one step of 1/60 s takes on this machine, smoothed (us; 0 unknown), and the frames whose catch-up was
   limited since the last "perf:" line (see drive_frame). "nocatchlimit" in autotest.txt (tests) turns the limit off. */
float g_step_cost_us;
int g_catch_limited, g_catch_off, g_slow_frames;

/* The player's tyres on the steps' workers (physics.h, phys_set_tyre_lanes; ~Player Tyre Threads), set while no step
   runs. */
static void tyre_push(int seq, void (*fn)(void *arg, int item, int lane), void *arg, int item) {
    sim_work_push(seq, fn, arg, item);
}

void tyre_lanes_set(void) {
    static const PhysTyreLanes lanes = {sim_workers, sim_work_open, tyre_push, sim_work_wait, sim_work_drain, sim_work_spin, track_ground_mt,
                                        track_ground_any_mt};
    phys_set_tyre_lanes(&lanes, (int)port_value(PORT_PLAYER_TYRE_THREADS));
}
