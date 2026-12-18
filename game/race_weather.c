/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The weather of the session (weather.h): its options and seed, its restart, the track's surface and water, and
   the effects' records of each step. */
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
#include "track_fx.h"
#include "track_motion.h"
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

static void water_session(void);

/* The Weather option as the session reads it: the player file's (the season's in a championship) or the test's. The
   game's 4 ("Changing weather") is the port's Variable weather with ~Variable Weather (the spinner's fifth entry is saved
   so, a value the real game reads as its own changing weather): WEATHER_MODE_VARIABLE; the test word "weather=6" too. */
int weather_option(void) {
    int m = g_test_weather >= 0 ? g_test_weather : (int)settings_value("Weather", 0);
    if (m == 4 && port_on(PORT_VARIABLE_WEATHER)) m = WEATHER_MODE_VARIABLE;
    return m;
}

void race_test_weather(int mode) {
    g_test_weather = mode;
}

/* The session's weather seed (weather.h WeatherSetup.seed; PORTING "Dynamic sky, clouds, weathers and storms (the
   port's own)"): a new one at each session, from the clock's microseconds and a count of the seeds drawn, mixed (never
   0); the test word "wseed=N" fixes it (tests, the smoke, pictures). */
static unsigned g_test_wseed, g_wseeds;
static float g_test_wcond;

void race_test_weather_seed(unsigned seed) {
    g_test_wseed = seed;
}

void race_test_weather_cond(float cond) {
    g_test_wcond = cond;
}

/* Test word "wsteps=C0,T:C,..." (port tool, the trailer's weather): every session's weather a GDB block (mode 5, spec
   6.7) starting dry at the conditions C0, then a step of conditions C at each weather time T (s, the session's clock
   times its time scale), the game's interpolation between them. */
static WeatherBlock g_test_wblock;
static int g_test_wblock_on;

void race_test_weather_steps(const char *text) {
    const char *p = text;
    char *end;
    memset(&g_test_wblock, 0, sizeof(g_test_wblock));
    g_test_wblock.cond = (float)strtod(p, &end);
    if (end == p) return;
    g_test_wblock.air = 20.0f;
    g_test_wblock.track = 22.0f;
    p = end;
    while (*p == ',' && g_test_wblock.nsteps < WEATHER_STEPS) {
        WeatherStep *s = &g_test_wblock.step[g_test_wblock.nsteps];
        s->t = (float)strtod(p + 1, &end);
        if (*end != ':') break;
        s->cond = (float)strtod(end + 1, &end);
        s->air = 20.0f;
        g_test_wblock.nsteps++;
        p = end;
    }
    g_test_wblock_on = 1;
}

static unsigned weather_new_seed(void) {
    uint64_t t = thread_now_us();
    unsigned x = (unsigned)t ^ (unsigned)(t >> 32) ^ (++g_wseeds * 0x9E3779B9u);
    if (g_test_wseed) return g_test_wseed;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x ? x : 1u;
}

/* A replay's seed given back (its port event): the Variable weather's chronology and the sky of the session again. */
void weather_seed_replayed(const unsigned char *p, int size) {
    unsigned seed;
    if (size < 5) return;
    seed = (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
    if (seed == weather_seed()) return;
    weather_replay_seed(seed, p[4]);
    sky_session();
    {
        char line[160];
        snprintf(line, sizeof(line), "weather: the replay's seed 0x%08X (Weather mode %d): its Variable weather and its sky drawn again", seed, p[4]);
        glview_log(line);
    }
}

/* The session's start time (spec_seances 7.3): 9:00, then <Session>Start (h:m[:s]) by the rules' four levels (GDB,
   season, DefaultScoring, root), then the PLR's option (the test day and the race RaceStartingTime,
   Practice1StartingTime, QualifyingStartingTime, WarmupStartingTime; none for practices 2 to 4): 0..1439 minutes after
   midnight, -1 the track's, -2 a quarter of an hour drawn between 8:00 and 15:45, -3 any quarter of the day (the game's
   rand). */
static double session_start_time(int kind) {
    static const char *const gdb_keys[8] = {"TestDaystart", "Practice1Start", "Practice2Start", "Practice3Start", "Practice4Start",
                                            "QualifyStart", "WarmupStart", "RaceStart"};
    static const char *const plr_keys[8] = {"RaceStartingTime", "Practice1StartingTime", 0, 0, 0, "QualifyingStartingTime",
                                            "WarmupStartingTime", "RaceStartingTime"};
    char text[72];
    double t = 9.0 * 3600.0, v;
    kind &= 7;
    if ((track_gdb_text(gdb_keys[kind], text, sizeof(text)) || rfm_session_start(g_weekend.rfm, apps_season_name(), kind, text, sizeof(text))) &&
        (v = weather_clock_of(text)) >= 0)
        t = v;
    if (plr_keys[kind]) {
        int m = (int)settings_value(plr_keys[kind], -1.0f);
        if (m >= 0 && m < 1440) t = (double)m * 60.0;
        else if (m == -2) t = (double)(32 + game_rand() % 32) * 900.0;
        else if (m == -3) t = (double)(game_rand() % 96) * 900.0;
    }
    return t;
}

/* A multiplayer client's session weather as the server's (race_net_weather; spec_multijoueur 9.1): its mode, start, scale
   and seed in place of this machine's, for the session they came for (cleared at each session's start). */
ServerWeather g_net_wx;
/* The Weather mode the session's restart asked (weather_mode gives 5 for a mode 4 file: the server tells the one asked). */
int g_wx_asked;

/* At each session restart (spec 6.2, 6.4): the PLR's Weather (the season's in a championship), the start time and the
   scale: TimeScaledWeather 1 in a race, RaceTimeScale (or the failures' s with -1), 1 elsewhere, held to [0, 60] and
   truncated to the quarter; modes 4 and 5 read the session's block of the GDB (none: Sunny). */
void weather_session_restart(void) {
    WeatherSetup su;
    int kind = g_session_count ? session()->kind : SES_TEST;
    float scale = 1.0f;
    memset(&su, 0, sizeof(su));
    su.mode = g_net_wx.on ? g_net_wx.mode : weather_option();
    su.start = g_net_wx.on ? g_net_wx.start : session_start_time(kind);
    g_session_tod_min = (int)(su.start / 60.0);
    /* sigma (spec_seances 7.2): the race RaceTimeScale (-1: the failures' s), the test day RaceTimeScale unless -1, 1 in
       practice, qualifying and warm-up; only with TimeScaledWeather. */
    if (settings_value("TimeScaledWeather", 1) > 0.5f && (race_session_is_race() || kind == SES_TEST)) {
        float r = settings_value("RaceTimeScale", 1);
        scale = r == -1.0f ? (kind == SES_TEST ? 1.0f : failure_scale()) : r;
    }
    su.scale = g_net_wx.on ? g_net_wx.scale : weather_scale_of(scale);
    g_time_scale = su.scale;
    /* Mode 4 reads the file written at the track's load (spec_meteo 8), mode 5 the GDB's block. */
    if (su.mode == 4) su.have_block = wfx_mode4_block(kind, &su.block);
    else if (su.mode == 5) {
        /* The block's choice among blocks of a name reads the session's time scale (the race's or the test day's
           RaceTimeScale whatever TimeScaledWeather says, 1 otherwise), a Lap step the reference lap. */
        float raw = 1.0f;
        if (race_session_is_race() || kind == SES_TEST) {
            float r = settings_value("RaceTimeScale", 1);
            raw = r == -1.0f ? (kind == SES_TEST ? 1.0f : failure_scale()) : r;
        }
        su.have_block = track_weather_block(kind, raw, ai_ref_lap(), &su.block);
    }
    if (g_test_wblock_on && !g_net_wx.on) {
        /* Test word "wsteps=" (the trailer's weather): its block in place of the session's. */
        su.mode = 5;
        su.block = g_test_wblock;
        su.have_block = 1;
    }
    /* Outside the physics: the session (the parc ferme's rain flag from the qualifying on, cleared with a new event)
       and the storms' probabilities (spec_meteo 5.2, 7.2). */
    su.session = kind;
    su.new_event = g_session == 0;
    su.lightning_p = settings_value("Lightning Probability", 1.0f);
    su.thunder_p = settings_value("Thunder Probability", 1.5f);
    /* The session's seed: every draw of its weather and its sky (the port's) start from it. */
    su.seed = g_net_wx.on ? g_net_wx.seed : weather_new_seed();
    su.test_cond = g_net_wx.on ? 0 : g_test_wcond;
    g_wx_asked = su.mode;
    weather_restart(&su);
    {
        char line[200];
        snprintf(line, sizeof(line), "weather: session %d seed 0x%08X (%s), Weather mode %d, start %02d:%02d, scale %.2f", kind, su.seed,
                 g_net_wx.on ? "the server's" : g_test_wseed ? "fixed by the test word wseed" : "drawn for this session", weather_mode(),
                 (int)(su.start / 3600.0), (int)(su.start / 60.0) % 60, (double)su.scale);
        glview_log(line);
    }
    /* The port's sky of this session from its seed (track_set_session ran before the restart, on the last seed). */
    sky_session();
    /* The weather's restart raises its flag of the clouds' maps: the replay gets them at the next update. */
    g_rp_sky_said = 0;
    g_rp_wx_t = -1.0e30;
    /* Emulator test only ("weather=9"): a track drying after the rain (no rain, w_on 0.05, w_off 0.40), frozen, for
       the wet band, the rain lights and the AI's wet line (no installed GDB gives one). */
    if (g_test_weather == 9 && !g_net_wx.on) weather_fixed(20.0f, 25.0f, 0, 0.05f, 0.40f);
    weather_push();
    water_session();
    /* the port's rain on the cars: every car dry until it is seen (rainfx.h) */
    rainfx_cars_reset();
    wfx_session(1 + ai_count());
    particles_session();
    vfx_reset();
    memset(&g_snd_tyre, 0, sizeof(g_snd_tyre));
    g_fx_rp_t = -1.0e30;
    g_fx_net_t = -1.0e30;
    memset(g_fx_net_on, 0, sizeof(g_fx_net_on));
    memset(g_fx_rp_on, 0, sizeof(g_fx_rp_on));
}

/* ---- ~Standing Water (port.h; water.h; PORTING "Standing water, puddles and aquaplaning (port choices)") ----
   The session's water runs on the steps' thread, between the steps (never while the workers run): the weather's update
   fills and dries the ponds (water_tick), each step's wheels throw their water out at its end (step_field). The replay
   records the ponds' fill once a second (REPLAY_EV_WATER, the port's); a file's playback gives it back. */
static double g_water_wt; /* the weather's time of the last water update */

static void rp_water_record(void) {
    unsigned char b[112];
    int n, more = 0, guard = 0;
    if (!rp_rec_live() || !water_present()) return;
    do {
        n = water_record(b, (int)sizeof(b), &more);
        if (n > 0) replay_water(g_clock, b, n);
    } while (more && ++guard < 100000);
}

/* ~Dry Line (water.h): the surface in the replay, every 10 s of the session (the whole map at a restart), and the
   journal's line every 10 s; the sun the surface reads. */
static double g_dry_said_t = -1.0e30;
/* Test word "drymap=" (race.h): its times (s of the session's clock), the next one due */
#define DRYMAP_TIMES 32
static float g_drymap_t[DRYMAP_TIMES];
static int g_drymap_n, g_drymap_next;

void race_test_drymap_times(const char *text) {
    const char *p = text;
    char *end;
    g_drymap_n = 0;
    while (g_drymap_n < DRYMAP_TIMES) {
        float v = (float)strtod(p, &end);
        if (end == p) break;
        g_drymap_t[g_drymap_n++] = v;
        if (*end != ',') break;
        p = end + 1;
    }
}

static void rp_surface_record(int t0, int t1) {
    unsigned char b[112];
    int n, more = 0, guard = 0;
    if (!rp_rec_live() || !water_surface_present()) return;
    water_surface_record_range(t0, t1);
    do {
        n = water_surface_record(b, (int)sizeof(b), &more);
        if (n > 0) replay_dry(g_clock, b, n);
    } while (more && ++guard < 1000000);
}

/* The game's sun at the time of day (spec_meteo 2.2, track_tod.c tod_compute's law; here through simmath, the
   simulation's reading): the declination of the year's fraction, the world's axes by Latitude and NorthDirection, P =
   sin d U + cos d (E sin wH + N cos wH); the scene's light comes from (-P_x, |P_y|, -P_z) (the port's shadows and sky),
   the sun stands at (-P_x, P_y, -P_z). */
static void surface_sun(WaterSun *o) {
    float lat, north, yf, decl, wh, cd, sd, cf, sf, cn, sn, U[3], E[3], N[3], P[3], l;
    double H = weather_day_seconds();
    int k;
    memset(o, 0, sizeof(*o));
    if (!track_sun_frame(&lat, &north, &yf)) return;
    decl = 0.41015238f * sim_cosf(6.2831853f * (yf - 0.47f));
    wh = (float)(H * (6.283185307179586 / 86400.0));
    cd = sim_cosf(decl);
    sd = sim_sinf(decl);
    cf = sim_cosf(lat);
    sf = sim_sinf(lat);
    cn = sim_cosf(north);
    sn = sim_sinf(north);
    U[0] = -sn * cf;
    U[1] = sf;
    U[2] = -cn * cf;
    E[0] = -cn;
    E[1] = 0;
    E[2] = sn;
    N[0] = E[1] * U[2] - E[2] * U[1];
    N[1] = E[2] * U[0] - E[0] * U[2];
    N[2] = E[0] * U[1] - E[1] * U[0];
    for (k = 0; k < 3; k++) P[k] = sd * U[k] + cd * (E[k] * sim_sinf(wh) + N[k] * sim_cosf(wh));
    l = sqrtf(P[0] * P[0] + P[1] * P[1] + P[2] * P[2]);
    if (!(l > 1e-6f)) return;
    o->dir[0] = -P[0] / l;
    o->dir[1] = P[1] / l;
    o->dir[2] = -P[2] / l;
    o->ok = 1;
}

/* The surface's update at the weather's (water.h water_surface_weather), dt its weather time: its first slice now, the
   others at the next frames (surface_frame), each slice's tiles recorded in the replay every 10 s of the session (the
   cells whose wetness changed);
   once it is done, the test word's pictures and the journal's line (test word "drylog": a pass over every cell). */
static WeatherState g_dry_ws;
static float g_dry_sun_h;
static int g_dry_journal;
/* the update being recorded (one in ten seconds of the session: its slices' tiles), the last one recorded */
static int g_dry_rec_on;
static double g_dry_rec_t = -1.0e30;

void race_test_drylog(int on) {
    g_dry_journal = on;
}

static void surface_slice_record(void) {
    int t0, t1;
    if (!g_dry_rec_on) return;
    water_surface_last_slice(&t0, &t1);
    if (t1 > t0) rp_surface_record(t0, t1);
}

static void surface_done(void) {
    while (g_drymap_next < g_drymap_n && g_clock >= g_drymap_t[g_drymap_next]) {
        char tag[24];
        snprintf(tag, sizeof(tag), "%05d", (int)g_drymap_t[g_drymap_next]);
        track_surface_picture(tag);
        g_drymap_next++;
    }
    if (g_dry_journal && (g_clock - g_dry_said_t >= 10.0 || g_clock < g_dry_said_t)) {
        char line[400], st[320];
        g_dry_said_t = g_clock;
        water_surface_line(st, sizeof(st));
        snprintf(line, sizeof(line), "dryline: t %.1f s, w_on %.3f w_off %.3f track %.1f C, sun %.3f, %s", g_clock, (double)g_dry_ws.wet_on,
                 (double)g_dry_ws.wet_off, (double)g_dry_ws.track, (double)g_dry_sun_h, st);
        glview_log(line);
    }
}

static void surface_tick(double dt) {
    uint64_t t0 = prof_now();
    WaterSurfWeather sw;
    double H = weather_day_seconds();
    int done;
    weather_state(&g_dry_ws);
    memset(&sw, 0, sizeof(sw));
    sw.dt = dt;
    sw.rain = g_dry_ws.rain;
    sw.cond = g_dry_ws.cond;
    sw.air = g_dry_ws.air;
    sw.track = g_dry_ws.track;
    sw.sigma = (float)(0.5 * (1.0 - sim_cos((6.283185307179586 / 86400.0) * (H - 8100.0))));
    sw.cars = 1 + ai_count();
    sw.scale = weather_scale();
    surface_sun(&sw.sun);
    g_dry_sun_h = sw.sun.dir[1];
    g_dry_rec_on = floor(g_clock / 10.0) != floor(g_dry_rec_t / 10.0) || g_clock < g_dry_rec_t;
    if (g_dry_rec_on) g_dry_rec_t = g_clock;
    done = water_surface_weather(&sw);
    surface_slice_record();
    water_cost_add(WATER_COST_SURFACE, prof_now() - t0, 0);
    if (done) surface_done();
}

/* Each frame without a weather's update: the next slice of the surface's last one. */
static void surface_frame(void) {
    uint64_t t0;
    int done;
    if (!water_surface_pending()) return;
    t0 = prof_now();
    done = water_surface_weather_step();
    surface_slice_record();
    water_cost_add(WATER_COST_SURFACE, prof_now() - t0, 0);
    if (done) surface_done();
}

/* A session's restart: the ponds full on a wet track, empty on a dry one; ~Dry Line's surface the game's two wetnesses
   laid on the cells by the lateral table. */
static void water_session(void) {
    water_restart(weather_rain(), weather_wet_off());
    g_water_wt = weather_time();
    rp_water_record();
    if (water_surface_present()) {
        WeatherState ws;
        weather_state(&ws);
        water_surface_restart(ws.wet_on, ws.wet_off, ws.lat, WEATHER_LAT, ws.track);
        g_dry_said_t = g_dry_rec_t = -1.0e30;
        g_drymap_next = 0;
        surface_tick(0.0);
        /* the session starts on the whole of it, recorded whole */
        while (water_surface_pending()) surface_frame();
        {
            float x0, z0, cell;
            int tw, th, nt;
            water_grid(&x0, &z0, &cell, &tw, &th, &nt);
            rp_surface_record(0, nt);
        }
    }
}

static void water_tick(void) {
    uint64_t t0 = prof_now();
    double wt = weather_time();
    if (!water_present()) return;
    water_weather(wt - g_water_wt, weather_rain(), weather_wet_off());
    water_cost_add(WATER_COST_WEATHER, prof_now() - t0, 0);
    if (water_surface_present()) surface_tick(wt - g_water_wt);
    g_water_wt = wt;
    rp_water_record();
    {
        /* the journal, every 10 s of the session (the replay's check: the same water at the same time) */
        static double said = -1.0e30;
        if (g_clock - said >= 10.0 || g_clock < said) {
            char line[200], st[160];
            said = g_clock;
            water_state_line(st, sizeof(st));
            snprintf(line, sizeof(line), "water: t %.1f s, %s", g_clock, st);
            glview_log(line);
        }
    }
}

/* The wheels of the loaded car on the ground (car 0 the player's, 1 + i the AI car i) for the water they throw out. */
void water_car_wheels_add(int car, float dt) {
    float x[4], z[4], sp[4], wd[4];
    int m, i;
    if (!(dt > 0)) return;
    if (water_dry_any()) {
        /* ~Dry Line: the player's tyres dry the cells under them at the step's end */
        WaterDryWheel dw[4];
        int dm = phys_dry_wheels(dt, dw);
        water_dry_car(car, dw, dm, weather_lat_band() * ai_ref_lap());
    }
    if (!water_any()) return;
    m = phys_water_wheels(x, z, sp, wd);
    for (i = 0; i < 4; i++) {
        if (m & (1 << i)) water_eject_add(car, x[i], z[i], sp[i] * dt, wd[i]);
    }
}

/* Once per frame after the session clock: the weather's update (once a second) and the physics' copy, read by the
   player's and the AI cars' steps (spec 6.9). N: the session's vehicles, the player and the AI. Then the weather
   outside the physics (spec_meteo): sounds, storms, AI headlights, the effects around the camera of the last view. */
void weather_step(float dt) {
    uint64_t t0 = prof_now();
    if (weather_frame(dt, g_clock, 1 + ai_count())) {
        rp_weather_record();
        water_tick();
    } else {
        /* ~Dry Line: the next slice of the surface's update */
        surface_frame();
    }
    weather_push();
    prof_add(PROF_WEATHER, prof_now() - t0);
    wfx_frame(dt, g_clock, ai_count());
}

/* ---------- effects (spec_effets; vfx.c the rules, particles.c the reserves) ---------- */

void snd_tyre_take(const PhysFx *fx) {
    int i;
    for (i = 0; i < 4; i++) {
        g_snd_tyre.g[i] = fx->g[i];
        g_snd_tyre.fmax[i] = fx->fmax[i];
        g_snd_tyre.vc[i] = fx->vc[i];
        g_snd_tyre.roll[i] = fx->ter[i] ? fx->ter[i]->snd_roll : 0;
        g_snd_tyre.skid[i] = fx->ter[i] ? fx->ter[i]->snd_skid : 0;
    }
    /* The point the tyre sounds come from (the game reads it beside g and Fmax): the physics wheel's centre in the
       car's axes, copied at the same tick (the game writes its height there each tick). */
    {
        float pos[3], rot[9], d[3];
        int k;
        phys_pose(pos, rot);
        for (i = 0; i < 4; i++) {
            for (k = 0; k < 3; k++) d[k] = fx->hub[i][k] - pos[k];
            for (k = 0; k < 3; k++) g_snd_tyre.pt[i][k] = rot[3 * k] * d[0] + rot[3 * k + 1] * d[1] + rot[3 * k + 2] * d[2];
        }
        g_snd_tyre.pt_on = 1;
    }
}

/* The player's 40 Hz pass (spec_effets 1, 3.1): after a call of its physics whose steps held its collision pass; its
   backfire event (spec 7.1) from any of the call's steps. */
void fx_player(float dt) {
    PhysFxEvents ev;
    phys_take_fx(&ev);
    if (ev.backfire) vfx_backfire(0, g_clock);
    if (ev.pass) {
        PhysFx fx;
        phys_fx(&fx);
        snd_tyre_take(&fx);
        {
            /* Its discs' glow for its compact state (spec_objets_etat 7: a replay shows the recorded one). */
            PhysProbe pr;
            float glow[4];
            int c;
            phys_probe(&pr);
            for (c = 0; c < 4; c++) glow[c] = spin_body_disc_glow(0, c, pr.brake_temp[c]);
            vfx_set_glow(0, glow);
        }
        vfx_pass(0, &fx, &ev, g_clock, dt, 0);
    }
}

/* The recorder takes the effects' events of the passes (spec_effets 15.2): the backfires, the wall skids, the compact
   states (slot = car: 0 the player, 1 + i the AI car i, as rp_car numbers them). */
void fx_record(void) {
    VfxRecord r[64];
    int n, k;
    while ((n = vfx_take_records(r, 64)) > 0) {
        /* the multiplayer's: this machine's cars' effects to the other machines (spec_multijoueur 9.1, class 1) */
        for (k = 0; k < n && !g_rp_replay_mode; k++) net_fx_local(r[k].car, r[k].kind, r[k].t, r[k].state, r[k].state_n, r[k].wall);
        if (g_rp_replay_mode || g_rp_instant) continue;
        for (k = 0; k < n; k++) {
            int s = rp_rec_slot(r[k].car);
            if (s < 0) continue;
            if (r[k].kind == 0) replay_fx_state(r[k].t, s, r[k].state, r[k].state_n);
            else if (r[k].kind == 1) replay_backfire(r[k].t, s);
            else replay_wallskid(r[k].t, s, r[k].wall);
        }
    }
}

/* A car's wheels in the world: the model's tyre centres moved by the wheels' offsets (suspension), their lowest point
   (the contact, car space -y by the radius), and half the width of each tyre's mark (spec_effets 8.2). */
static void fx_contacts(int body, const float pos[3], const float rot[9], const float off[4][3], float contact[4][3], float half[4],
                        float hub[4][3], float radius[4]) {
    int c, k;
    for (c = 0; c < 4; c++) {
        float ctr[3], r = 0, l[3], w[3];
        if (!spin_body_wheel_geom(body, c, ctr, &r)) {
            if (radius) radius[c] = 0;
            contact[c][0] = contact[c][2] = 0;
            contact[c][1] = -1.0e30f;
            half[c] = 0;
            if (hub) memcpy(hub[c], pos, sizeof(hub[c]));
            continue;
        }
        for (k = 0; k < 3; k++) l[k] = ctr[k] + off[c][k];
        for (k = 0; k < 3; k++) w[k] = pos[k] + rot[k] * l[0] + rot[3 + k] * l[1] + rot[6 + k] * l[2];
        if (hub) memcpy(hub[c], w, sizeof(hub[c]));
        if (radius) radius[c] = r;
        l[1] -= r;
        for (k = 0; k < 3; k++) contact[c][k] = pos[k] + rot[k] * l[0] + rot[3 + k] * l[1] + rot[6 + k] * l[2];
        half[c] = spin_body_tyre_half(body, c);
    }
}

/* The cars the flow goes round (spec_effets_restants 5), each frame: only when one of the flow keys asks for it (all 0 by
   default and in the profiles installed). The car of the view is the player's, or the AI car followed. */
static void fx_flow_cars(void) {
    static const char *const keys[6] = {"Smoke Flow", "Rainspray Flow", "Spark Flow", "Raindrop Flow", "Tire Emitter Flow", "Engine Emitter Flow"};
    PartFlowCar cars[VFX_CARS];
    int n = 0, i, k, on = 0, ai_n = ai_count();
    for (i = 0; i < 6; i++) on |= settings_value(keys[i], 0.0f) != 0.0f;
    if (!on) {
        particles_flow_cars(0, 0, -1);
        return;
    }
    if (g_driving || rp_on()) {
        PartFlowCar *c = &cars[n];
        float fc[3];
        ReplayView v;
        c->id = 0;
        if (rp_view(-1, &v)) {
            memcpy(c->pos, v.pos, sizeof(c->pos));
            memcpy(c->rot, v.rot, sizeof(c->rot));
        } else {
            player_shown(c->pos, c->rot);
        }
        /* FlowCenter of the car's cockpit info and its feeler box, car space (spec_effets_restants 5). */
        spin_body_flow_center(0, fc);
        memset(c->lo, 0, sizeof(c->lo));
        memset(c->hi, 0, sizeof(c->hi));
        phys_box(c->lo, c->hi, 0);
        for (k = 0; k < 3; k++) c->center[k] = c->pos[k] + c->rot[k] * fc[0] + c->rot[3 + k] * fc[1] + c->rot[6 + k] * fc[2];
        n++;
    }
    for (i = 0; i < ai_n && i + 1 < VFX_CARS && n < VFX_CARS; i++) {
        PartFlowCar *c = &cars[n];
        float fc[3], cg[3];
        if (!ai_present(i) || car_ai_parked(i) || !ai_rival_box(i, c->lo, c->hi, cg)) continue;
        spin_body_flow_center(ai_body(i), fc);
        c->id = 1 + i;
        car_ai_pose(i, c->pos, c->rot);
        for (k = 0; k < 3; k++) c->center[k] = c->pos[k] + c->rot[k] * fc[0] + c->rot[3 + k] * fc[1] + c->rot[6 + k] * fc[2];
        n++;
    }
    particles_flow_cars(cars, n, g_follow_ai >= 0 ? 1 + g_follow_ai : 0);
}

void race_fx_remote(int ai, int kind, double t, const uint8_t *state, int n, const float wall[7]) {
    int c = 1 + ai, s;
    if (ai < 0 || c >= VFX_CARS || !g_active || g_rp_replay_mode) return;
    s = rp_rec_slot(c);
    if (kind == 0 && state && (n == 6 || n == 16)) {
        /* Its sparks at their places on its car and its engine's smokes at its exhaust, as its live passes would give
           them (the car is loaded here; vfx_set_places keeps the first). */
        float places[25][3], rim_r[4], engine_at[3];
        if (ai_fx_places(ai, places, rim_r, engine_at)) vfx_set_places(c, places, rim_r, engine_at);
        memset(g_fx_net_state[c], 0, VFX_STATE);
        memcpy(g_fx_net_state[c], state, (size_t)n);
        g_fx_net_on[c] = 1;
        if (s >= 0 && !g_rp_instant) replay_fx_state(t, s, state, n);
    } else if (kind == 1) {
        vfx_backfire(c, t);
        if (s >= 0 && !g_rp_instant) replay_backfire(t, s);
    } else if (kind == 2 && wall) {
        vfx_wallskid(t, wall, wall + 3, wall[6]);
        if (s >= 0 && !g_rp_instant) replay_wallskid(t, s, wall);
    }
}

/* The remote cars' effects (protocol 15): each one's last compact state from its own machine passed at 40 Hz of the
   session clock on the car as it is shown here, as the game decodes a distant car's (spec_effets 3.3) and as the replay
   passes its cars (fx_replay): its smoke, dust, sparks, spray, engine smokes and flames, and the intensities of its
   skids. */
static void fx_remote_pass(float dt, double t) {
    int i, n = ai_count();
    if (t < g_fx_net_t - 1.0e-4 || t > g_fx_net_t + 1.0) g_fx_net_t = t;
    while (g_fx_net_t + 0.025 <= t) {
        g_fx_net_t += 0.025;
        for (i = 0; i < n && i + 1 < VFX_CARS; i++) {
            float pos[3], rot[9], vel[3], contact[4][3], half[4], hub[4][3], radius[4], steer[4], roll[4], off[4][3];
            if (!g_fx_net_on[1 + i] || !ai_remote(i) || !ai_present(i) || !ai_shown(i, pos, rot, vel)) continue;
            ai_wheels(i, steer, roll, off);
            fx_contacts(ai_own_body(i), pos, rot, off, contact, half, hub, radius);
            vfx_pass_replay(1 + i, g_fx_net_state[1 + i], pos, rot, vel, hub, radius, g_fx_net_t, dt);
        }
    }
}

/* The cars the track's grass leans away from (~Grass Pushed By Cars, track_motion.h), each frame when a material asks
   for them: the nearest to the eye, GFX_MOTION_CARS at most. */
static void fx_motion_cars(void) {
    float pos[GFX_MOTION_CARS][3], d2[GFX_MOTION_CARS], p[3], rot[9];
    int n = 0, i, k, ai_n = ai_count();
    if (!motion_wants_cars() || !g_view_valid) return;
    for (i = -1; i < ai_n; i++) {
        float d;
        if (i < 0 && !(g_driving || rp_on())) continue;
        if (i >= 0 && (!ai_present(i) || car_ai_parked(i))) continue;
        if (i < 0) player_shown(p, rot);
        else car_ai_pose(i, p, rot);
        d = (p[0] - g_view_eye[0]) * (p[0] - g_view_eye[0]) + (p[2] - g_view_eye[2]) * (p[2] - g_view_eye[2]);
        /* kept in order of distance: the farthest out when all are taken */
        for (k = n < GFX_MOTION_CARS ? n++ : GFX_MOTION_CARS; k > 0 && d2[k - 1] > d; k--) {
            if (k < GFX_MOTION_CARS) {
                d2[k] = d2[k - 1];
                memcpy(pos[k], pos[k - 1], sizeof(pos[k]));
            }
        }
        if (k < GFX_MOTION_CARS) {
            d2[k] = d;
            memcpy(pos[k], p, sizeof(pos[k]));
        }
    }
    motion_cars((const float(*)[3])pos, n);
}

/* Every frame (spec_effets 8.1): each car on the track lays its skids (the player while driving or replayed, the AI
   cars present and out of their garage); then the effects are aged and their vertices written once for both views. */
void fx_frame(float dt, double t) {
    float contact[4][3], half[4], steer[4], roll[4], off[4][3], pos[3], rot[9];
    int i, n = ai_count();
    if (!rp_on()) fx_remote_pass(dt, t);
    if (g_driving || rp_on()) {
        ReplayView v;
        if (rp_view(-1, &v)) rp_wheels(&v, steer, roll, off);
        else phys_wheels(steer, roll, off);
        player_shown(pos, rot);
        fx_contacts(0, pos, rot, off, contact, half, 0, 0);
        vfx_skids(0, contact, half, t);
    }
    for (i = 0; i < n && i + 1 < VFX_CARS; i++) {
        if (!ai_present(i) || car_ai_parked(i)) continue;
        car_ai_pose(i, pos, rot);
        car_ai_wheels(i, steer, roll, off);
        /* its own wheels, also while it is shown with the temporary vehicle (Delay Vehicle Graphics: its drawing only) */
        fx_contacts(ai_own_body(i), pos, rot, off, contact, half, 0, 0);
        vfx_skids(1 + i, contact, half, t);
    }
    fx_flow_cars();
    fx_motion_cars();
    /* the track's placed effects (~Track Effects, track_fx.h), before the effects are aged */
    if (g_view_valid) trackfx_frame(dt, t, g_view_eye);
    if (g_view_valid) {
        /* The view's axes (those of its view matrix): forward, right = up x forward, up = forward x right. */
        float f[3], r[3], u[3], l;
        int k;
        for (k = 0; k < 3; k++) f[k] = g_view_target[k] - g_view_eye[k];
        l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        if (l > 1e-6f)
            for (k = 0; k < 3; k++) f[k] /= l;
        r[0] = g_view_up[1] * f[2] - g_view_up[2] * f[1];
        r[1] = g_view_up[2] * f[0] - g_view_up[0] * f[2];
        r[2] = g_view_up[0] * f[1] - g_view_up[1] * f[0];
        l = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        if (l > 1e-6f)
            for (k = 0; k < 3; k++) r[k] /= l;
        else
            r[0] = 1.0f, r[1] = r[2] = 0.0f;
        u[0] = f[1] * r[2] - f[2] * r[1];
        u[1] = f[2] * r[0] - f[0] * r[2];
        u[2] = f[0] * r[1] - f[1] * r[0];
        particles_frame(dt, t, g_view_eye, f, r, u);
    } else {
        particles_frame(dt, t, 0, 0, 0, 0);
    }
}

/* The replay's effects (spec_effets 15.2): the cars' compact states re-emitted at 40 Hz of the replay time going
   forward, from the replayed poses; going back, the marks laid after the time go and the states wait for new ones. */
void fx_replay(float dt) {
    double t = replay_time();
    int c;
    if (t < g_fx_rp_t - 1.0e-4 || t > g_fx_rp_t + 1.0) {
        if (t < g_fx_rp_t - 1.0e-4) {
            particles_rewind(t);
            memset(g_fx_rp_on, 0, sizeof(g_fx_rp_on));
        }
        g_fx_rp_t = t;
    }
    while (g_fx_rp_t + 0.025 <= t) {
        g_fx_rp_t += 0.025;
        for (c = 0; c <= RP_CARS && c < VFX_CARS; c++) {
            ReplayView v;
            float contact[4][3], half[4], hub[4][3], radius[4], steer[4], roll[4], off[4][3];
            int ai = c - 1;
            if (!g_fx_rp_on[c] || !rp_view(ai, &v)) continue;
            rp_wheels(&v, steer, roll, off);
            fx_contacts(ai < 0 ? 0 : ai_body(ai), v.pos, v.rot, off, contact, half, hub, radius);
            vfx_pass_replay(c, g_fx_rp_state[c], v.pos, v.rot, v.vel, hub, radius, g_fx_rp_t, dt);
        }
    }
    fx_frame(dt, t);
}

/* A replayed slot's car: 0 the player, 1 + i the AI car i, -1 none. */
int fx_car_of_slot(int slot) {
    int i;
    if (slot == rp_slot(-1)) return 0;
    for (i = 0; i < ai_count() && i < RP_CARS; i++) {
        if (rp_slot(i) == slot) return 1 + i;
    }
    return -1;
}

/* The formation's speed Vf: FormationSpeedKPH (the rules' four levels, 80 by default; not above 0: 80), m/s as the game
   keeps it (set beside Vp: the km/h x 0.2777777777777778 in double, stored as a float, game_kph_ms; 22.222221 at 80
   km/h). Every reader takes it: the formation, the caution's files and queue judge, the lane's braking mark. */
float formation_vf(void) {
    float vf = scoring("FormationSpeedKPH", 80.0f);
    if (!(vf > 0)) vf = 80.0f;
    return game_kph_ms(vf);
}

/* The sessions begun (a restart is a new one) and how the last one began (0 the next session or the weekend's first, 1
   the race again, 2 the weekend again): the multiplayer's server tells its clients (net.c). */
unsigned g_serial;
int g_session_how, g_next_how;
