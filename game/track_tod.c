/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The time of day (spec_shaders 5.6, 5.9; spec_meteo 2) and the weather's fog (spec_meteo 3): the GDB's colours,
   the sun's place, the light of an hour computed and applied, the NIGHT_ materials, the fog's planes. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

static void tod_apply(const TodOut *o);

/* ---- time of day (spec_shaders 5.6, 5.9; spec_meteo 2) ---- */

/* A GDB colour of a state (0..255 in the file), the game's default without the key. */
static void tod_color(const char *state, const char *what, const float def[3], float out[3]) {
    char key[48];
    float v[6];
    int k;
    snprintf(key, sizeof(key), "%s%sRGB", state, what);
    if (track_gdb_tuple(key, v, 6) >= 3) {
        for (k = 0; k < 3; k++) out[k] = v[k] / 255.0f;
    } else {
        for (k = 0; k < 3; k++) out[k] = def[k] / 255.0f;
    }
}

static void mix3(const float *a, const float *b, float t, float *out) {
    int k;
    for (k = 0; k < 3; k++) out[k] = a[k] + (b[k] - a[k]) * t;
}

void tod_load(void) {
    /* States: night, sunrise, day, sunset; the game's defaults when the GDB has no key. */
    static const char *const k_state[4] = {"Night", "Sunrise", "Day", "Sunset"};
    static const float k_amb[4][3] = {{25.5f, 25.5f, 25.5f}, {76.5f, 51, 51}, {76.5f, 76.5f, 76.5f}, {76.5f, 51, 51}};
    static const float k_sun[4][3] = {{51, 51, 51}, {229.5f, 204, 178.5f}, {255, 255, 255}, {178.5f, 178.5f, 127.5f}};
    static const float k_fog[3] = {0, 0, 0};
    static const char *const months[12] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
    static const int first_day[12] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    char date[72];
    float lat;
    int s, k, m;
    if (g_tod.loaded) return;
    g_tod.loaded = 1;
    /* Without Latitude the game takes 0 and works the sun and the hour's colours out all the same (spec_ciel 1.3). */
    lat = track_gdb_value("Latitude", 0.0f);
    g_tod.ok = 1;
    g_tod.lat = lat * 0.017453293f;
    for (s = 0; s < 4; s++) {
        tod_color(k_state[s], "Ambient", k_amb[s], g_tod.amb[s]);
        tod_color(k_state[s], "Directional", k_sun[s], g_tod.sun[s]);
        tod_color(k_state[s], "Fog", k_fog, g_tod.fog[s]);
    }
    {
        /* The defaults, then SkyBlendRange, then SkyBlendSunAngles (degrees, as sines), each taken only with its four
           values read and in order (a < b, c >= b, d > c), else the one before stays (spec_ciel 1.3). */
        float v[4];
        g_tod.range[0] = -0.35f;
        g_tod.range[1] = -0.05f;
        g_tod.range[2] = 0.05f;
        g_tod.range[3] = 0.35f;
        if (track_gdb_tuple("SkyBlendRange", v, 4) == 4 && v[0] < v[1] && v[2] >= v[1] && v[3] > v[2]) memcpy(g_tod.range, v, sizeof(v));
        if (track_gdb_tuple("SkyBlendSunAngles", v, 4) == 4 && v[0] < v[1] && v[2] >= v[1] && v[3] > v[2])
            for (k = 0; k < 4; k++) g_tod.range[k] = sinf(v[k] * 0.017453293f);
    }
    g_tod.yday = 80; /* March 21 */
    /* The game's fraction of the year (spec_meteo 2.2): (day + the month's offset) / 365.25 held to [0, 1]; "March 21"
       without the key (0.2211), 0.22 for a date it cannot read. */
    g_tod.year_f = (21.0f + 59.75f) / 365.25f;
    if (track_gdb_text("RaceDate", date, sizeof(date))) {
        static const float k_off[12] = {0.5f, 31.5f, 59.75f, 89.75f, 119.75f, 150.75f, 180.75f, 211.75f, 242.75f, 272.75f, 303.75f, 333.75f};
        char *t = str_trim(date), *sp = strchr(t, ' ');
        g_tod.year_f = 0.22f;
        for (m = 0; m < 12; m++) {
            if (strncasecmp(t, months[m], 3) == 0) {
                float d = sp ? (float)atof(sp + 1) : 1.0f, f = (d + k_off[m]) / 365.25f;
                g_tod.yday = first_day[m] + (sp ? atoi(sp + 1) : 1);
                g_tod.year_f = f < 0 ? 0 : f > 1.0f ? 1.0f : f;
            }
        }
    }
    g_tod.north = track_gdb_value("NorthDirection", 0) * 0.017453293f;
    {
        char v[32];
        g_tod.head_req = track_gdb_text("HeadlightsRequired", v, sizeof(v)) && (strncasecmp(str_trim(v), "true", 4) == 0 || atoi(v) != 0);
    }
    {
        /* ShadowMinSunAngle, degrees, kept as a sine; 0.325 without the key (spec_ombres 7). */
        float a = track_gdb_value("ShadowMinSunAngle", -1000.0f);
        g_tod.shadow_min = a > -999.0f ? sinf(a * 0.017453293f) : 0.325f;
    }
}

/* ---- the weather's fog and cloud layers (spec_meteo 3.2 to 3.4), at every frame of a session ---- */
void fog_weather(void) {
    float wbar = 0.5f * (weather_wet_on() + weather_wet_off()), n = weather_clouds_smooth();
    float x = 0.45f * wbar + 0.475f * weather_rain() + 0.075f * n, tau;
    const float *a, *b;
    int k;
    x = x < 0 ? 0 : x > 1.0f ? 1.0f : x;
    /* Dry -> intermediate under the level L, intermediate -> deluge above; the mode and the colour stay the scene's
       and the hour's. */
    if (x < g_wfog.level) {
        a = g_wfog.dry;
        b = g_wfog.inter;
        tau = x / g_wfog.level;
    } else {
        a = g_wfog.inter;
        b = g_wfog.rainy;
        tau = (x - g_wfog.level) / (1.0f - g_wfog.level);
    }
    if (g_wfog.level > 0) {
        float o[3];
        for (k = 0; k < 3; k++) o[k] = a[k] + tau * (b[k] - a[k]);
        g_fog_in = o[0];
        g_fog_out = o[1];
        g_fog_density = o[2];
        g_fog_rain_ext = 0.0f;
        if (port_on(PORT_RAIN_VISIBILITY) && g_fog_out > 0) {
            /* ~Rain Visibility (port.h): the far plane no nearer than the visibility of the rain falling, no farther
               than the dry day's; the near plane and the density in the same ratio. The visibility observed in a rain
               of R mm/h: V = 11.6 R^-0.63 km (Atlas 1953, "Optical extinction by rainfall", J. Meteor. 10: his
               empirical law, read at the contrast of 0.055 an observer loses a dark object at), its extinction
               -ln 0.055 / V = 0.25 R^0.63 per km. The drawn fog is linear: an object keeps 5.5 % of its contrast at
               94.5 % of the way to the far plane, so that the plane at V shows what an observer sees in such a rain. */
            float r = water_rain_mmh(weather_rain());
            float v = r > 0.01f ? 11600.0f * powf(r, -0.63f) : 1.0e9f;
            float far = v > g_fog_out ? v : g_fog_out;
            if (g_wfog.dry[1] > 0 && far > g_wfog.dry[1]) far = g_wfog.dry[1];
            if (far > g_fog_out) {
                float s = far / g_fog_out;
                g_fog_in *= s;
                g_fog_out = far;
                g_fog_density /= s;
                if (far == v) g_fog_rain_ext = 2.9004f / v;
            }
        }
    }
    /* The cloud layers follow n at the drawing (sky_frame_vertices, spec_ciel 4.4). */
}

void track_fog_planes(float out[3]) {
    out[0] = g_fog_in;
    out[1] = g_fog_out;
    out[2] = g_fog_density;
}

float track_brightness(void) {
    return g_bright;
}

float track_sun_sine(void) {
    return g_sun_sine;
}

void track_tod_colours(int state, float amb[3], float sun[3]) {
    int k;
    tod_load();
    if (state < 0 || state > 3) state = 2;
    for (k = 0; k < 3; k++) {
        amb[k] = g_tod.amb[state][k];
        sun[k] = g_tod.sun[state][k];
    }
}

/* A fog's extinction (1/m) from its planes and mode as the scene draws it: linear, the visibility at its end (Koschmieder:
   3.912 over the distance where 2 % of the contrast is left); EXP its density; EXP2 the same visibility as its density
   gives (exp(-(k d)^2) = 0.02 at d = 1.978 / k). */
static float fog_extinction(float in, float out, float density, int mode) {
    (void)in;
    if (mode == 2) return density > 0.0f ? density : 0.0f;
    if (mode == 3) return density > 0.0f ? 3.912f * density / 1.978f : 0.0f;
    return out > 1.0f ? 3.912f / out : 3.912f;
}

float track_fog_mist(float *now) {
    float d = g_wfog.dry[1] > 0.0f ? fog_extinction(g_wfog.dry[0], g_wfog.dry[1], g_wfog.dry[2], g_fog) : 0.0f;
    float n = g_fog ? fog_extinction(g_fog_in * g_fog_scale, g_fog_out * g_fog_scale, g_fog_density / g_fog_scale, g_fog) : 0.0f;
    /* ~Rain Visibility's linear plane is the rain's visibility at a contrast of 0.055, not 0.02: its extinction is the
       rain's own (fog_weather) */
    if (g_fog == 1 && g_fog_rain_ext > 0.0f) n = g_fog_rain_ext;
    if (now) *now = n;
    return n > d ? n - d : 0.0f;
}

void track_light(float amb[3], float sun[3], float dir[3]) {
    const float *a = g_scene.ambient, *s = g_scene.light_color, *d = g_scene.light_dir;
    int k;
    if (g_tod_due && g_tod_step.tod_ok) {
        a = g_tod_step.ambient;
        s = g_tod_step.light_color;
        d = g_tod_step.light_dir;
    }
    for (k = 0; k < 3; k++) {
        if (amb) amb[k] = a[k];
        if (sun) sun[k] = s[k];
        if (dir) dir[k] = d[k];
    }
}

int track_headlights_required(void) {
    tod_load();
    return g_tod.head_req;
}

int track_weather_summary(char *out, size_t cap) {
    if (!out || !cap) return 0;
    snprintf(out, cap,
             "fog: SCN %.0f/%.0f/%.4f, AIW level %.4f intermediate %.0f/%.0f/%.5f downpour %.0f/%.0f/%.5f%s; read without effect (1.255): "
             "IntermediateFogColor %s(%.1f %.1f %.1f), RainyFogColor %s(%.1f %.1f %.1f), RainyDarkness %s(%.3f %.3f); GrooveWidthWet %.2f; %s",
             g_wfog.dry[0], g_wfog.dry[1], g_wfog.dry[2], g_wfog.level, g_wfog.inter[0], g_wfog.inter[1], g_wfog.inter[2], g_wfog.rainy[0],
             g_wfog.rainy[1], g_wfog.rainy[2], g_wfog.have_level ? "" : " (defaults)", g_wfog.have_inter_color ? "" : "missing ",
             g_wfog.inter_color[0], g_wfog.inter_color[1], g_wfog.inter_color[2], g_wfog.have_rainy_color ? "" : "missing ", g_wfog.rainy_color[0],
             g_wfog.rainy_color[1], g_wfog.rainy_color[2], g_wfog.have_darkness ? "" : "missing ", g_wfog.darkness[0], g_wfog.darkness[1],
             g_wfog.groove_wet, particles_status());
    return 1;
}

int track_day_of_year(void) {
    tod_load();
    return g_tod.yday;
}

int track_sun_frame(float *lat, float *north, float *year_f) {
    if (!g_scene_loaded) return 0;
    tod_load();
    *lat = g_tod.lat;
    *north = g_tod.north;
    *year_f = g_tod.year_f;
    return g_tod.ok;
}

/* The frame of an animated sky stage at sequence case k: the material's playback order, else frame k. */
static unsigned sky_frame(const TMat *m, int s, int k) {
    int f = k < m->seq_n[s] ? m->seq[s][k] : k;
    if (f >= m->frame_n[s]) f = m->frame_n[s] - 1;
    return m->frames[s][f < 0 ? 0 : f];
}

void track_set_time(float hours, int yday) {
    TodOut o;
    if (!g_scene_loaded) return;
    tod_compute(hours, yday, &o);
    tod_apply(&o);
}

/* A NIGHT_ material's emissive (spec_eclairage 6): white while the sun is under the horizon, black above; its file's
   until the session's first switch. Given to a material made after the switch too (a region read while driving:
   PORTING.md, "Regions seen while driving"). */
void night_material_state(RMat *r) {
    int k;
    if (!r->night || g_night_mat < 0) return;
    for (k = 0; k < 3; k++) r->emi[k] = g_night_mat ? 0.0f : 1.0f;
}

/* The NIGHT_ materials' switch: when the sun crosses the horizon (and at a session's start). */
static void night_materials(int day) {
    int i;
    if (day == g_night_mat) return;
    g_night_mat = day;
    for (i = 0; i < g_mat_count; i++) night_material_state(&g_mats[i].r);
}

static void tod_apply(const TodOut *o) {
    int i, k;
    if (!o->tod_ok) {
        /* No Latitude: the SCN's colours and sun stay, and it is day. */
        track_set_daylight(1);
        night_materials(1);
        g_bright = o->bright;
        g_sun_sine = 1.0f;
        g_lt_tod = 0;
        for (k = 0; k < 3; k++) {
            g_lt_amb[k] = g_scene.ambient[k];
            g_lt_sun[k] = g_scene.light_color[k];
        }
        return;
    }
    g_sun_sine = o->sun_s;
    g_lt_tod = 1;
    for (k = 0; k < 3; k++) {
        g_lt_amb[k] = o->ambient[k];
        g_lt_sun[k] = o->light_color[k];
    }
    night_materials(o->day);
    for (k = 0; k < 3; k++) g_scene.light_dir[k] = o->light_dir[k];
    track_set_daylight(o->day);
    for (k = 0; k < 3; k++) {
        g_scene.ambient[k] = o->ambient[k];
        g_scene.light_color[k] = o->light_color[k];
        /* The fog's colour goes to the engine as whole numbers 0..255, rounded to the nearest (spec_ciel 5.2). */
        g_fog_color[k] = rintf(o->fog_color[k] * 255.0f) / 255.0f;
    }
    g_bright = o->bright;
    sky_set_sun(&o->sky);
    if (sky_light_on()) {
        /* ~Sky Scene Light (sky.h): the colours the drawing reads made the dynamic sky's (the brightness the steps read
           stays the game's, set above). */
        SkyLight game, day, night, out;
        for (k = 0; k < 3; k++) {
            game.ambient[k] = o->ambient[k];
            game.sun[k] = o->light_color[k];
            game.fog[k] = o->fog_color[k];
            day.ambient[k] = g_tod.amb[2][k];
            day.sun[k] = g_tod.sun[2][k];
            day.fog[k] = g_tod.fog[2][k];
            night.ambient[k] = g_tod.amb[0][k];
            night.sun[k] = g_tod.sun[0][k];
            night.fog[k] = g_tod.fog[0][k];
        }
        sky_scene_light(g_sky_eye, &game, &day, &night, &out);
        g_fog_scale = port_on(PORT_RAIN_VISIBILITY) ? 1.0f : out.fog_scale > 0.05f ? out.fog_scale : 1.0f;
        for (k = 0; k < 3; k++) {
            g_scene.ambient[k] = out.ambient[k];
            g_scene.light_color[k] = out.sun[k];
            g_fog_color[k] = rintf(out.fog[k] * 255.0f) / 255.0f;
        }
    }
    sky_domes(o);
    for (i = 0; i < g_mat_count && g_mat_frame[0]; i++) {
        TMat *m = &g_mats[i];
        /* Only with the SKY instance and on the SKY material (spec_ciel 3.3; without them, the domes). */
        if (!m->frame_n[0] || i != g_sky_mat || !g_sky_named) continue;
        g_mat_frame[0][i] = sky_frame(m, 0, o->sky_k);
        if (m->frame_n[1]) {
            g_mat_frame[1][i] = sky_frame(m, 1, o->sky_k);
            m->r.k = o->sky_f;
        }
    }
}

/* The light of an hour (the game's sun, spec_meteo 2.2 to 2.4): computed only, tod_apply sets it. */
void tod_compute(float hours, int yday, TodOut *o) {
    float decl, e, t = 0, wh, P[3], cd, sd, cf, sf, cn, sn, U[3], E[3], N[3], fyear, sky_f = 0;
    float out_amb[3], out_sun[3], out_fog[3];
    const float *range;
    int from, to, sky_k, k, morning;
    double H;
    memset(o, 0, sizeof(*o));
    tod_load();
    if (!g_tod.ok) {
        o->bright = sqrtf(g_scene.light_color[0] * g_scene.light_color[0] + g_scene.light_color[1] * g_scene.light_color[1] +
                          g_scene.light_color[2] * g_scene.light_color[2]);
        return;
    }
    o->tod_ok = 1;
    range = g_tod.range;
    /* The game's sun (spec_meteo 2.2): declination 0.41015238 cos(2 pi (f - 0.47)) of the year's fraction f; the
       world's axis U = (-sin psi cos phi, sin phi, -cos psi cos phi) (phi Latitude, psi NorthDirection), E = (-cos psi, 0,
       sin psi), N = E x U; the sun P = sin d U + cos d (E sin wH + N cos wH): solar noon at 12:00, no time zone. */
    fyear = yday == g_tod.yday ? g_tod.year_f : ((float)yday - 0.5f) / 365.25f;
    decl = 0.41015238f * cosf(6.2831853f * (fyear - 0.47f));
    H = fmod((double)hours * 3600.0, 86400.0);
    if (H < 0) H += 86400.0;
    morning = H < 43200.0;
    wh = (float)(H * (6.283185307179586 / 86400.0));
    cd = cosf(decl);
    sd = sinf(decl);
    cf = cosf(g_tod.lat);
    sf = sinf(g_tod.lat);
    cn = cosf(g_tod.north);
    sn = sinf(g_tod.north);
    U[0] = -sn * cf;
    U[1] = sf;
    U[2] = -cn * cf;
    E[0] = -cn;
    E[1] = 0;
    E[2] = sn;
    N[0] = E[1] * U[2] - E[2] * U[1];
    N[1] = E[2] * U[0] - E[0] * U[2];
    N[2] = E[0] * U[1] - E[1] * U[0];
    for (k = 0; k < 3; k++) P[k] = sd * U[k] + cd * (E[k] * sinf(wh) + N[k] * cosf(wh));
    {
        float l = sqrtf(P[0] * P[0] + P[1] * P[1] + P[2] * P[2]);
        if (l > 1e-6f)
            for (k = 0; k < 3; k++) P[k] /= l;
    }
    e = P[1];
    /* The port's dynamic sky (sky.h): the sun's direction, the world's axis, the frame's east, the hour angle; turned
       to the game's light. The game's directional light is (P_x, -|s|, P_z) (below, spec_meteo 2.3): it comes from
       (-P_x, |s|, -P_z), the sun's azimuth turned by half a turn. The sky's sun, axis and east are turned the same way
       (half a turn about the vertical: a rotation, the sky stays a sky), so that its sun's disc, its moon and its stars
       stand where the scene's light and the port's shadows come from. */
    for (k = 0; k < 3; k++) {
        float flip = k == 1 ? 1.0f : -1.0f;
        o->sky.sun[k] = flip * P[k];
        o->sky.pole[k] = flip * U[k];
        o->sky.east[k] = flip * E[k];
    }
    o->sky.hour_angle = wh;
    o->sky.year_f = fyear;
    o->sky.day_s = (float)H;
    o->sky.ok = 1;
    /* The directional light (P_x, -|s|, P_z): it always comes from above. */
    o->light_dir[0] = P[0];
    o->light_dir[1] = -fabsf(e);
    o->light_dir[2] = P[2];
    /* Day above the horizon, night under it: VisGroups 512 / 1024 (spec_circuits 1.6, spec_meteo 2.3), with the same
       sun and date as the colours. */
    o->day = e > 0;
    /* Morning goes night -> sunrise -> day, afternoon day -> sunset -> night. */
    {
        int dusk = morning ? 1 : 3;
        if (e < range[0]) {
            from = to = 0;
        } else if (e < range[1]) {
            from = 0;
            to = dusk;
            t = (e - range[0]) / (range[1] - range[0]);
        } else if (e < range[2]) {
            from = to = dusk;
        } else if (e < range[3]) {
            from = dusk;
            to = 2;
            t = (e - range[2]) / (range[3] - range[2]);
        } else {
            from = to = 2;
        }
    }
    /* The sky's sequence case k and the weight f of its second stage (spec_meteo 2.4, the table {0, 3, 5, 6}): night 6;
       morning 6 fading to 0 between a and b, 0, 0 fading on between c and d; day 3; evening 3 fading between d and c,
       5, 5 fading between b and a. Brianza: SKY04, SKY04 -> SKY00, SKY00, SKY00 -> SKY01, SKY01, SKY01 -> SKY03, SKY03,
       SKY03 -> SKY04: SKY02 never shows. */
    if (e <= range[0]) {
        sky_k = 6;
    } else if (e >= range[3]) {
        sky_k = 3;
    } else if (morning) {
        if (e < range[1]) {
            sky_k = 6;
            sky_f = (e - range[0]) / (range[1] - range[0]);
        } else if (e <= range[2]) {
            sky_k = 0;
        } else {
            sky_k = 0;
            sky_f = (e - range[2]) / (range[3] - range[2]);
        }
    } else {
        if (e > range[2]) {
            sky_k = 3;
            sky_f = 1.0f - (e - range[2]) / (range[3] - range[2]);
        } else if (e >= range[1]) {
            sky_k = 5;
        } else {
            sky_k = 5;
            sky_f = 1.0f - (e - range[0]) / (range[1] - range[0]);
        }
    }
    mix3(g_tod.amb[from], g_tod.amb[to], t, out_amb);
    mix3(g_tod.sun[from], g_tod.sun[to], t, out_sun);
    mix3(g_tod.fog[from], g_tod.fog[to], t, out_fog);
    for (k = 0; k < 3; k++) {
        o->ambient[k] = out_amb[k];
        o->light_color[k] = out_sun[k];
        o->fog_color[k] = out_fog[k];
    }
    /* Its brightness |directional| (0..sqrt 3): the AI headlights (spec_meteo 6.4). */
    o->bright = sqrtf(out_sun[0] * out_sun[0] + out_sun[1] * out_sun[1] + out_sun[2] * out_sun[2]);
    o->sky_k = sky_k;
    o->sky_f = sky_f;
    o->sun_s = e;
    o->day_s = (float)H;
}
