/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's dynamic sky (sky.h; docs/PORTING.md): its state, its session's regimes and its tick, the lightning, the
   scene's light, its status and test lines. The clouds' fields are in sky_clouds.c, the atmosphere and the light sky
   in sky_atmosphere.c, the weather's effects in sky_weather.c, the program's text in sky_program.c, the effects over
   the world's picture in sky_post.c (sky_internal.h). */

#include "sky.h"

#include "glview.h"
#include "lights.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "sky_internal.h"
#include "track.h"
#include "weather.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static float rnd(void);
static float ic_rnd(void);

#define AREA_STEP 1000.0f
static struct {
    float v[AREA_N * AREA_N];
    int next, full;
} g_area;

/* The dynamic sky (sky.h; PORTING "Dynamic sky, clouds, weathers and storms (the port's own)"). Nothing here is the
   game's: the atmosphere is the textbook single scattering of a spherical planet (Rayleigh's air, Mie's haze with
   Henyey-Greenstein's phase, an ozone layer), the clouds the usual ray march of a noise volume (a Perlin-Worley
   shape eroded by Worley detail, a height profile per kind of cloud, Beer-Lambert's light with a powder term and
   three octaves of multiple scattering), written for this port from the published methods. */

const float k_br[3] = {5.802e-6f, 13.558e-6f, 33.1e-6f};
const float k_bm = 12.0e-6f, k_em = 13.3e-6f; /* a light haze (clear air is about a third of it) */

SkyState g_sky = {.steps = 64, .sun = {{0, 1, 0}, {0, 1, 0}, {1, 0, 0}, 0, 0.22f, 43200.0f, 0}, .cov = 0.3f, .kind = 0.5f, .wind = {6.0f, 3.0f},
         .var_size = 1.0f, .var_base = 1.0f, .ev_p = {1500.0f, 2300.0f}, .sun_vis = 1.0f, .sun_share = 1.0f, .area_vis = -1.0f, .ratio = 1.0f, .day_scale = 1.0f, .exposure = 1.0f, .rng = 0x9E3779B9u,
         .test_cov = -1.0f, .test_kind = -1.0f};

/* Test word "skylayers=M" (sky_test_layers): the layers left out of the dynamic sky's pictures; "skylayer=..."
   (sky_test_layer_values): the middle layer's coverage and kind, the high layer's coverage and streaks forced (< 0 the
   regime's). */
int g_test_layers;
static float g_test_lay[4] = {-1.0f, -1.0f, -1.0f, -1.0f};

/* The time of the scene drawn for the port's effects that move with it (the rain's streaks, the drops on the screen,
   the splashes and the spray, splash.c): the sky's clock, or while a replay plays the replayed moment's (sky_scene_time,
   race.c): they follow the replay's speed, stand still at its pause (the picture frozen) and start again from a seek.
   The sky's clock itself runs on the frame's real time in a replay (track_animate). */
static int g_fx_replay;
static double g_fx_t;

void sky_scene_time(int replay, double t) {
    g_fx_replay = replay;
    g_fx_t = t;
}

double fx_clock(void) {
    return g_fx_replay ? g_fx_t : g_sky.clock;
}

double sky_scene_clock(void) {
    return fx_clock();
}

static float rnd(void) {
    return xorshift_unit(&g_sky.rng);
}

/* The storms' flashes' own sequence (never the sky's: they are drawn at the frames' pace). */
static float ic_rnd(void) {
    if (!g_sky.ic_rng) g_sky.ic_rng = 0x2545F491u;
    return xorshift_unit(&g_sky.ic_rng);
}

int sky_dome_on(void) {
    return port_on(PORT_DYNAMIC_SKY);
}

int sky_light_on(void) {
    return port_on(PORT_SKY_SCENE_LIGHT);
}

int sky_enabled(void) {
    return sky_dome_on() || sky_light_on();
}

float sky_sun_at_camera(void) {
    return g_sky.light ? g_sky.sun_share : 1.0f;
}

float sky_light_ratio(void) {
    return g_sky.light ? g_sky.ratio : 1.0f;
}

float sky_day_scale(void) {
    return g_sky.light ? g_sky.day_scale : 1.0f;
}

void sky_light_parts(float amb_back[3], float *sun_seen, float *area_sun, float *cover, float *wind) {
    int k;
    for (k = 0; k < 3; k++) amb_back[k] = g_sky.light && g_sky.sun.ok ? g_sky.amb_back[k] : 0.0f;
    *sun_seen = g_sky.sun_vis;
    *area_sun = g_sky.area_vis;
    *cover = g_sky.cov;
    *wind = sqrtf(g_sky.wind[0] * g_sky.wind[0] + g_sky.wind[1] * g_sky.wind[1]);
}

/* ---- per session, per frame ---- */

void sky_set_sun(const SkySun *s) {
    if (s) g_sky.sun = *s;
}

/* The sky's sequence from the session's weather seed (never the simulation's): the same seed, the same sky. */
static unsigned sky_state(unsigned seed) {
    unsigned x = seed ^ 0x5BD1E995u;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x ? x : 0x9E3779B9u;
}

/* ---- the session's regimes (~Sky Variety; the port's design) ---- */

static const float k_band_c[SKY_BANDS] = {0.05f, 0.30f, 0.65f, 0.82f, 0.94f};
static const char *const k_regime_name[] = {"blue",
                                            "a few cumulus",
                                            "a field of cumulus",
                                            "cirrus",
                                            "altocumulus",
                                            "towering cumulus",
                                            "cumulus under cirrus",
                                            "broken stratocumulus",
                                            "a low stratus deck",
                                            "an altostratus veil",
                                            "closed stratocumulus",
                                            "nimbostratus",
                                            "showers",
                                            "a ragged deck",
                                            "under the storm",
                                            "storm cells",
                                            "the weather's"};

static float rr(float a, float b) {
    return a + (b - a) * rnd();
}

/* One band's regime, drawn from the sky's sequence: the share of each regime is the port's design; each keeps the
   band's character (a Sunny sky is never closed, a Monsoon never blue) with a wide spread inside it. */
/* The values a regime starts from, before its band's draws: the low layer's clouds, the middle and high layers, the
   air from crisp (half the textbook's haze) to a summer's milky haze (2.4 times). */
static void regime_defaults(SkyRegime *r) {
    memset(r, 0, sizeof(*r));
    r->kind = 0.5f;
    r->size = rr(0.8f, 1.3f);
    r->base = rr(1000.0f, 1600.0f);
    r->thick = rr(1200.0f, 2000.0f);
    r->var = rr(0.25f, 0.45f);
    r->detail = rr(0.28f, 0.42f);
    r->map = rr(0.6f, 1.5f);
    r->mid_kind = rnd() < 0.5f ? rr(0.0f, 0.25f) : rr(0.75f, 1.0f);
    r->mid_h = rr(3200.0f, 5500.0f);
    r->mid_op = rr(0.55f, 0.9f);
    r->hi_streak = rr(0.45f, 1.0f);
    r->hi_h = rr(8000.0f, 11000.0f);
    r->hi_op = rr(0.4f, 0.8f);
    r->haze = expf(rr(-0.7f, 0.88f));
}

/* Band 0, the best weather (u: the regime's draw): blue, now and then cirrus. */
static void regime_best(SkyRegime *r, float u) {
    r->type = u < 0.6f ? 0 : 3;
    r->hi_cov = u < 0.6f ? rr(0.0f, 0.12f) : rr(0.25f, 0.65f);
    r->haze = expf(rr(-0.7f, 0.2f));
}

/* Band 1, Sunny (u: the regime's draw): blue, a few cumulus, a field of cumulus, cirrus, altocumulus, towering
   cumulus or cumulus under cirrus; a third of the others also get a little cirrus. */
static void regime_sunny(SkyRegime *r, float u) {
    if (u < 0.16f) {
        r->type = 0;
        r->hi_cov = rnd() < 0.5f ? 0.0f : rr(0.0f, 0.12f);
    } else if (u < 0.36f) {
        r->type = 1;
        r->cov = rr(0.1f, 0.22f);
        r->kind = rr(0.45f, 0.55f);
        r->size = rr(0.5f, 0.9f);
        r->base = rr(1100.0f, 1800.0f);
        r->thick = rr(900.0f, 1600.0f);
    } else if (u < 0.58f) {
        r->type = 2;
        r->cov = rr(0.32f, 0.55f);
        r->kind = rr(0.48f, 0.58f);
        r->size = rr(0.8f, 1.4f);
        r->base = rr(900.0f, 1500.0f);
        r->thick = rr(1400.0f, 2400.0f);
        r->var = rr(0.3f, 0.5f);
    } else if (u < 0.72f) {
        r->type = 3;
        r->cov = rr(0.0f, 0.05f);
        r->hi_cov = rr(0.45f, 0.85f);
        r->hi_streak = rr(0.6f, 1.0f);
        r->hi_op = rr(0.55f, 0.85f);
    } else if (u < 0.84f) {
        r->type = 4;
        r->cov = rr(0.0f, 0.08f);
        r->mid_cov = rr(0.35f, 0.7f);
        r->mid_kind = rr(0.8f, 1.0f);
        r->mid_op = rr(0.65f, 0.95f);
    } else if (u < 0.93f) {
        r->type = 5;
        r->cov = rr(0.15f, 0.3f);
        r->kind = rr(0.62f, 0.74f);
        r->size = rr(1.0f, 1.5f);
        r->base = rr(1000.0f, 1500.0f);
        r->thick = rr(4000.0f, 6500.0f);
        r->dark = 0.05f;
    } else {
        r->type = 6;
        r->cov = rr(0.16f, 0.32f);
        r->hi_cov = rr(0.3f, 0.6f);
    }
    if (r->type != 3 && r->type != 6 && r->hi_cov <= 0.0f && rnd() < 0.35f) r->hi_cov = rr(0.08f, 0.35f);
}

/* Band 2, Overcast (u: the regime's draw): broken stratocumulus, a low stratus deck, an altostratus veil over
   scattered cumulus, or closed stratocumulus. */
static void regime_overcast(SkyRegime *r, float u) {
    if (u < 0.28f) {
        r->type = 7;
        r->cov = rr(0.62f, 0.82f);
        r->kind = rr(0.22f, 0.34f);
        r->size = rr(1.0f, 1.7f);
        r->base = rr(700.0f, 1300.0f);
        r->thick = rr(1200.0f, 2000.0f);
        r->var = rr(0.35f, 0.5f);
        r->dark = rr(0.08f, 0.2f);
        r->mid_cov = rnd() < 0.5f ? rr(0.0f, 0.5f) : 0.0f;
    } else if (u < 0.52f) {
        r->type = 8;
        r->cov = rr(0.97f, 1.0f);
        r->kind = rr(0.0f, 0.08f);
        r->base = rr(250.0f, 600.0f);
        r->thick = rr(1200.0f, 2000.0f);
        r->detail = rr(0.15f, 0.25f);
        r->var = 0.1f;
        r->dark = rr(0.15f, 0.3f);
    } else if (u < 0.74f) {
        r->type = 9;
        r->cov = rr(0.12f, 0.4f);
        r->kind = rr(0.4f, 0.52f);
        r->base = rr(900.0f, 1500.0f);
        r->thick = rr(900.0f, 1600.0f);
        r->mid_cov = rr(0.85f, 1.0f);
        r->mid_kind = rr(0.0f, 0.15f);
        r->mid_op = rr(0.75f, 0.95f);
        r->mid_h = rr(3000.0f, 4500.0f);
        r->dark = 0.1f;
    } else {
        r->type = 10;
        r->cov = rr(0.86f, 0.95f);
        r->kind = rr(0.16f, 0.3f);
        r->base = rr(600.0f, 1100.0f);
        r->thick = rr(1200.0f, 1800.0f);
        r->detail = rr(0.4f, 0.55f);
        r->dark = rr(0.15f, 0.3f);
    }
}

/* Band 3, Raining (u: the regime's draw): nimbostratus, showers or a ragged deck, under a middle layer. */
static void regime_raining(SkyRegime *r, float u) {
    if (u < 0.45f) {
        r->type = 11;
        r->cov = rr(0.97f, 1.0f);
        r->kind = rr(0.08f, 0.2f);
        r->base = rr(300.0f, 750.0f);
        r->thick = rr(2000.0f, 3500.0f);
        r->dark = rr(0.65f, 0.85f);
        r->detail = rr(0.2f, 0.35f);
    } else if (u < 0.75f) {
        r->type = 12;
        r->cov = rr(0.72f, 0.88f);
        r->kind = rr(0.66f, 0.8f);
        r->base = rr(700.0f, 1100.0f);
        r->thick = rr(4000.0f, 6500.0f);
        r->var = rr(0.4f, 0.5f);
        r->dark = rr(0.5f, 0.7f);
        r->size = rr(1.0f, 1.6f);
    } else {
        r->type = 13;
        r->cov = rr(0.93f, 1.0f);
        r->kind = rr(0.2f, 0.3f);
        r->base = rr(250.0f, 450.0f);
        r->thick = rr(1500.0f, 2500.0f);
        r->detail = rr(0.5f, 0.65f);
        r->dark = rr(0.7f, 0.9f);
    }
    r->mid_cov = rr(0.5f, 1.0f);
    r->mid_kind = rr(0.0f, 0.2f);
    r->haze = expf(rr(0.0f, 0.9f));
}

/* Band 4, Monsoon (u: the regime's draw): under the storm, or storm cells; cumulonimbus with their anvils. */
static void regime_monsoon(SkyRegime *r, float u) {
    if (u < 0.5f) {
        r->type = 14;
        r->cov = rr(0.96f, 1.0f);
        r->base = rr(250.0f, 550.0f);
        r->thick = rr(8000.0f, 10500.0f);
        r->size = rr(1.1f, 1.6f);
    } else {
        r->type = 15;
        r->cov = rr(0.62f, 0.8f);
        r->base = rr(400.0f, 750.0f);
        r->thick = rr(9000.0f, 11000.0f);
        r->var = rr(0.45f, 0.5f);
        r->map = rr(0.4f, 0.8f);
        r->size = rr(1.2f, 1.8f);
    }
    r->kind = rr(0.88f, 1.0f);
    r->dark = rr(0.92f, 1.0f);
    r->anvil = 1.0f;
    r->detail = rr(0.3f, 0.45f);
    r->mid_cov = rr(0.6f, 1.0f);
    r->mid_kind = rr(0.0f, 0.2f);
    r->haze = expf(rr(0.2f, 0.9f));
}

static void regime_draw(int band, SkyRegime *r) {
    float u = rnd();
    regime_defaults(r);
    switch (band) {
    case 0: regime_best(r, u); break;
    case 1: regime_sunny(r, u); break;
    case 2: regime_overcast(r, u); break;
    case 3: regime_raining(r, u); break;
    default: regime_monsoon(r, u); break;
    }
}

/* The regime of the conditions c: the bands' own at their conditions (the selector's weathers sit on them), mixed
   between two bands (the Variable weather crossing them). */
static void regime_at(float c, SkyRegime *out) {
    int i, k, n = (int)(offsetof(SkyRegime, type) / sizeof(float));
    float t;
    if (c <= k_band_c[0]) {
        *out = g_sky.reg[0];
        return;
    }
    if (c >= k_band_c[SKY_BANDS - 1]) {
        *out = g_sky.reg[SKY_BANDS - 1];
        return;
    }
    for (i = 0; i < SKY_BANDS - 2 && c > k_band_c[i + 1]; i++) {
    }
    t = smoothstep(0.0f, 1.0f, (c - k_band_c[i]) / (k_band_c[i + 1] - k_band_c[i]));
    for (k = 0; k < n; k++) ((float *)out)[k] = lerpf(((const float *)&g_sky.reg[i])[k], ((const float *)&g_sky.reg[i + 1])[k], t);
    out->type = t < 0.5f ? g_sky.reg[i].type : g_sky.reg[i + 1].type;
}

/* The session's regimes and winds (~Sky Variety), after the draws the sky makes without it. */
static void regimes_draw(void) {
    float c0 = weather_cond_now(), lo, hi, v, a, am, ah, vm, vh;
    int b;
    for (b = 0; b < SKY_BANDS; b++) regime_draw(b, &g_sky.reg[b]);
    /* The worse the weather, the more covered and the darker its low layer: a band never shows less cover or less
       darkness than the band before it (each raised to them). A storm's cells drawn under the cover of the rain's deck
       before them opened the sky as the storm came (the user's report: "under the storm the sky must grow darker and
       more covered, never clear"). */
    for (b = 1; b < SKY_BANDS; b++) {
        g_sky.reg[b].cov = fmaxf(g_sky.reg[b].cov, g_sky.reg[b - 1].cov);
        g_sky.reg[b].dark = fmaxf(g_sky.reg[b].dark, g_sky.reg[b - 1].dark);
    }
    /* The wind by the weather the session starts in: light under a clear sky's high pressure, strong in a storm. */
    lo = lerpf(1.5f, 7.0f, smoothstep(0.3f, 0.94f, c0));
    hi = lerpf(11.0f, 22.0f, smoothstep(0.3f, 0.94f, c0));
    v = lo + (hi - lo) * powf(rnd(), 1.3f);
    a = rnd() * 6.2831853f;
    g_sky.wind[0] = v * cosf(a);
    g_sky.wind[1] = v * sinf(a);
    /* The middle layer's wind a little stronger, turned up to 30 degrees; the high one (the jet's) 1.5 to 3 times, turned
       up to 60 degrees: the cirrus' streaks lie along it. */
    am = a + (rnd() - 0.5f) * 1.05f;
    vm = v * (1.1f + 0.5f * rnd());
    ah = a + (rnd() - 0.5f) * 2.1f;
    vh = fmaxf(v, 4.0f) * (1.5f + 1.5f * rnd());
    g_sky.mwind[0] = vm * cosf(am);
    g_sky.mwind[1] = vm * sinf(am);
    g_sky.hwind[0] = vh * cosf(ah);
    g_sky.hwind[1] = vh * sinf(ah);
    g_sky.hdir[0] = cosf(ah);
    g_sky.hdir[1] = sinf(ah);
    for (b = 0; b < 2; b++) {
        g_sky.moff0[b] = rnd() * 60000.0;
        g_sky.hoff0[b] = rnd() * 60000.0;
    }
    memcpy(g_sky.moff, g_sky.moff0, sizeof(g_sky.moff));
    memcpy(g_sky.hoff, g_sky.hoff0, sizeof(g_sky.hoff));
}

void sky_session(void) {
    float a, v;
    int k;
    /* Each session its own sky, from the weather's seed (weather.h weather_seed: drawn anew at each session, recorded in
       the replay): the wind (2 to 16 m/s, any direction), where the clouds stand, their coverage and kind about the
       weather's (a quarter of the way into the neighbouring weathers), their size (0.7 to 1.4) and the layer's height
       (0.85 to 1.2), and their slow drift over the session (periods of 15 to 40 min of weather time). With ~Sky
       Variety, then, the regimes of the session (regimes_draw). */
    g_sky.seed = weather_seed();
    g_sky.rng = sky_state(g_sky.seed);
    a = rnd() * 6.2831853f;
    v = 2.0f + 14.0f * powf(rnd(), 1.4f);
    g_sky.dome = sky_dome_on();
    g_sky.light = sky_light_on();
    g_sky.steps = (int)port_value(PORT_SKY_CLOUD_STEPS);
    if (g_sky.steps < 8) g_sky.steps = 8;
    if (g_sky.steps > 256) g_sky.steps = 256;
    g_sky.volume = port_on(PORT_SKY_CLOUD_VOLUME);
    g_sky.wind[0] = v * cosf(a);
    g_sky.wind[1] = v * sinf(a);
    g_sky.smooth_set = 0;
    g_sky.bolt_on = 0;
    g_sky.flash = 0;
    g_sky.sun_vis = 1.0f;
    g_sky.off0[0] = rnd() * 40000.0;
    g_sky.off0[1] = rnd() * 40000.0;
    g_sky.off0[2] = rnd() * 4000.0;
    g_sky.vz_set = 0;
    g_sky.shear[0] = g_sky.shear[1] = 0.0f;
    g_area.full = 0;
    g_area.next = 0;
    memcpy(g_sky.off, g_sky.off0, sizeof(g_sky.off));
    g_sky.var_cov = 2.0f * rnd() - 1.0f;
    g_sky.var_kind = 2.0f * rnd() - 1.0f;
    g_sky.var_size = 0.7f + 0.7f * rnd();
    g_sky.var_base = 0.85f + 0.35f * rnd();
    for (k = 0; k < 2; k++) {
        g_sky.ev_p[k] = (15.0f + 25.0f * rnd()) * 60.0f;
        g_sky.ev_ph[k] = rnd() * 6.2831853f;
    }
    g_sky.bolt_seed = rnd();
    g_sky.said_t = 0;
    g_sky.said_once = 0;
    g_sky.ic_t = 0;
    g_sky.ic_on = 0;
    g_sky.ic_rng = sky_state(g_sky.seed ^ 0x1C0FFEEu);
    g_sky.variety = port_on(PORT_SKY_VARIETY);
    memset(&g_sky.cur, 0, sizeof(g_sky.cur));
    g_sky.cur.type = 16;
    g_sky.cur.size = g_sky.cur.map = g_sky.cur.haze = 1.0f;
    memset(g_sky.mwind, 0, sizeof(g_sky.mwind));
    memset(g_sky.hwind, 0, sizeof(g_sky.hwind));
    if (g_sky.variety) {
        regimes_draw();
        regime_at(fmaxf(weather_cond_now(), weather_cond_ahead(600.0f) - 0.03f), &g_sky.cur);
        g_sky.ic_t = 2.0f;
    }
    (void)sky_cloud_map_on();
    if (sky_enabled() && g_map_on > 0 && !g_map) g_map = map_make();
    if (sky_enabled() && !g_sky.atlas) {
        uint64_t t0 = prof_now();
        g_sky.atlas = atlas_make();
        if (g_sky.atlas) lut_fill(g_sky.atlas);
        snprintf(g_sky.said, sizeof(g_sky.said), "noise volume %dx%dx%d made in %.0f ms", NV, NV, NV, (double)(prof_now() - t0) / 1000.0);
    }
    /* The coverage's thresholds of this session's clouds (measured once a run, read for their kind), the 2D layers'. */
    if (g_sky.atlas) {
        if (g_sky.variety) {
            g_sky.cov = g_sky.cur.cov;
            g_sky.kind = g_sky.cur.kind;
            g_sky.dark = g_sky.cur.dark;
            quantiles_2d();
        }
        thr_table();
        thr_update();
    }
}

/* The session's slow drift (periods of 15 to 40 min of weather time t, s): -1..1. */
static float session_drift(float t) {
    return 0.6f * sinf(6.2831853f * t / g_sky.ev_p[0] + g_sky.ev_ph[0]) + 0.4f * sinf(6.2831853f * t / g_sky.ev_p[1] + g_sky.ev_ph[1]);
}

/* The session's own sky about the weather's (sky_session): the coverage moved by up to 0.12 for the session and 0.08
   more by its drift (less toward a full cover), the kind by up to 0.12 and 0.05; t the weather's time (s). */
static void session_sky(float t, float *cov, float *kind) {
    float ev = session_drift(t);
    float room = 1.0f - smoothstep(0.85f, 1.0f, *cov);
    *cov = clampf(*cov + (0.12f * g_sky.var_cov + 0.08f * ev) * room, 0.02f, 1.0f);
    *kind = clamp01(*kind + 0.12f * g_sky.var_kind + 0.05f * ev);
}

/* The weather's conditions as the sky's coverage, kind of cloud and darkness (the port's design, 0..1): Sunny (0.30)
   scattered fair-weather cumulus, Overcast (0.65) a low stratocumulus deck, Raining (0.82) a dark nimbostratus,
   Monsoon (0.94) towering cumulonimbus, nearly black; the conditions between them in between. */
static void clouds_of(float c, float *cov, float *kind, float *dark) {
    if (c <= 0.6f) *cov = 0.12f + 0.40f * c / 0.6f;
    else if (c <= 0.65f) *cov = 0.52f + 0.30f * (c - 0.6f) / 0.05f;
    else if (c <= 0.7f) *cov = 0.82f + 0.14f * (c - 0.65f) / 0.05f;
    else *cov = 0.96f + 0.04f * clamp01((c - 0.7f) / 0.3f);
    if (c <= 0.55f) *kind = 0.5f;
    else if (c <= 0.70f) *kind = lerpf(0.5f, 0.12f, (c - 0.55f) / 0.15f);
    else if (c <= 0.85f) *kind = lerpf(0.12f, 0.3f, (c - 0.70f) / 0.15f);
    else *kind = lerpf(0.3f, 1.0f, clamp01((c - 0.85f) / 0.1f));
    *dark = smoothstep(0.55f, 0.95f, c);
}

/* The low layer's lean (docs/PORTING.md "The clouds without a repeated pattern"): a parcel rising from the base at w
   (m/s) through a wind that grows by du/dz meets, z metres up, a wind faster by du/dz z and is carried (du/dz) z^2 /
   (2 w) downwind of its base: the cloud leans. The shear is the low layer's wind to the middle layer's (~Sky Variety:
   their heights); w about 2 m/s in a fair cumulus, up to about 12 in a cumulonimbus; a stratiform deck (the kind under
   0.25) does not lean (it is not built by updraughts). Without ~Sky Variety there is no middle wind: no lean. */
static void shear_update(void) {
    CloudShape cs;
    float dz, wup, f;
    g_sky.shear[0] = g_sky.shear[1] = 0.0f;
    if (!g_sky.variety) return;
    cloud_shape(&cs);
    dz = g_sky.cur.mid_h - cs.base;
    if (dz < 500.0f) return;
    wup = cs.kind <= 0.5f ? 2.0f : lerpf(2.0f, 12.0f, (cs.kind - 0.5f) * 2.0f);
    f = smoothstep(0.25f, 0.45f, cs.kind) / (2.0f * wup * dz);
    g_sky.shear[0] = (g_sky.mwind[0] - g_sky.wind[0]) * f;
    g_sky.shear[1] = (g_sky.mwind[1] - g_sky.wind[1]) * f;
}

/* The clouds' growth and fading: the volume slides along its height through the layer's profile at vz, so a feature
   (the base shape's Worley cell, a quarter of its tile) forms and goes in its lifetime: a stratiform deck's hours
   (3 h), a fair cumulus's 20 minutes, a cumulonimbus cell's 45 (Met Office, NOAA; docs/PORTING.md). Set at the
   session's first frame from its clouds (a rate that moved later would jump the clouds). */
static float clouds_vz(void) {
    CloudShape cs;
    float life, cell;
    cloud_shape(&cs);
    cell = 0.25f * (float)NV / fmaxf(cs.s_base, 1e-6f);
    life = cs.kind <= 0.5f ? lerpf(10800.0f, 1200.0f, clamp01(cs.kind * 2.0f))
        : lerpf(1200.0f, 2700.0f, (cs.kind - 0.5f) * 2.0f);
    return cell / life;
}

/* The pannus' height and the deck's (m above the ground, a raining deck's) and the ground's roughness length z0 (open
   country): the wind's logarithmic profile u(z) ~ ln(z / z0) gives the pannus the share ln(PANNUS_H / z0) / ln(DECK_H /
   z0) of the deck's wind (0.94). */
#define PANNUS_H 450.0
#define DECK_H 750.0
#define Z0_GROUND 0.1

void sky_tick(float dt, double session_t) {
    /* The sky thickens and darkens before the rain comes: the conditions of the next ten minutes of weather time (the
       Variable weather's steps) when they are worse. */
    float c = fmaxf(weather_cond_now(), weather_cond_ahead(600.0f) - 0.03f), cov, kind, dark, k, sc = weather_scale();
    SkyRegime r;
    if (!sky_enabled()) return;
    if (dt < 0) dt = 0;
    if (dt > 0.25f) dt = 0.25f;
    g_sky.clock += dt;
    g_sky.session_t = session_t;
    memset(&r, 0, sizeof(r));
    if (g_sky.variety) {
        /* The regime of the conditions, its coverage drifting slowly over the session (less toward a full cover). */
        regime_at(c, &r);
        r.cov = clampf(r.cov + 0.06f * session_drift((float)weather_time()) * (1.0f - smoothstep(0.85f, 1.0f, r.cov)),
                       0.0f, 1.0f);
        if (g_test_lay[0] >= 0) r.mid_cov = g_test_lay[0];
        if (g_test_lay[1] >= 0) r.mid_kind = g_test_lay[1];
        if (g_test_lay[2] >= 0) r.hi_cov = g_test_lay[2];
        if (g_test_lay[3] >= 0) r.hi_streak = g_test_lay[3];
        cov = r.cov;
        kind = r.kind;
        dark = r.dark;
    } else {
        clouds_of(c, &cov, &kind, &dark);
        session_sky((float)weather_time(), &cov, &kind);
    }
    if (g_sky.test_cov >= 0) cov = g_sky.test_cov;
    if (g_sky.test_kind >= 0) kind = g_sky.test_kind;
    k = 1.0f - expf(-dt / 8.0f);
    if (!g_sky.smooth_set) {
        g_sky.cov = cov;
        g_sky.kind = kind;
        g_sky.dark = dark;
        if (g_sky.variety) g_sky.cur = r;
        g_sky.smooth_set = 1;
    } else {
        /* Toward the weather over about eight seconds (the conditions move by steps). */
        g_sky.cov += (cov - g_sky.cov) * k;
        g_sky.kind += (kind - g_sky.kind) * k;
        g_sky.dark += (dark - g_sky.dark) * k;
        if (g_sky.variety) {
            int i, n = (int)(offsetof(SkyRegime, type) / sizeof(float));
            for (i = 0; i < n; i++) ((float *)&g_sky.cur)[i] += (((float *)&r)[i] - ((float *)&g_sky.cur)[i]) * k;
            g_sky.cur.type = r.type;
        }
    }
    if (g_sky.variety) {
        g_sky.cur.cov = g_sky.cov;
        g_sky.cur.kind = g_sky.kind;
        g_sky.cur.dark = g_sky.dark;
    }
    g_sky.rain = weather_rain();
    /* The coverage's thresholds follow the kind of cloud and the anvil (their profile changes the columns' values),
       continuously. */
    thr_update();
    /* The atmosphere of the hour, once a frame for every view and step. */
    {
        uint64_t t0 = prof_now();
        frame_consts();
        g_sky.cpu_us += prof_now() - t0;
        g_sky.cpu_frames++;
    }
    /* The session's sky said once, three seconds in (the log; then with the "prof track" lines). */
    g_sky.said_t += dt;
    if (!g_sky.said_once && g_sky.said_t > 3.0f) {
        char line[800];
        g_sky.said_once = 1;
        sky_status(line, sizeof(line));
        glview_log(line);
    }
    /* The wind carries the clouds on the weather's clock (the session's time times its scale), and they slowly grow
       and fade (the volume's third axis): where they stand is the weather's time's, so that a replay shows them as the
       session had them. */
    (void)sc;
    shear_update();
    if (!g_sky.vz_set) {
        g_sky.vz = clouds_vz();
        g_sky.vz_set = 1;
    }
    {
        double wt = weather_time(), pw = log(PANNUS_H / Z0_GROUND) / log(DECK_H / Z0_GROUND);
        g_sky.off[0] = g_sky.off0[0] + (double)g_sky.wind[0] * wt;
        g_sky.off[1] = g_sky.off0[1] + (double)g_sky.wind[1] * wt;
        g_sky.off[2] = g_sky.off0[2] + (double)g_sky.vz * wt;
        g_sky.poff[0] = g_sky.off0[0] + 17000.0 + pw * (double)g_sky.wind[0] * wt;
        g_sky.poff[1] = g_sky.off0[1] - 23000.0 + pw * (double)g_sky.wind[1] * wt;
        for (int i = 0; i < 2; i++) {
            g_sky.moff[i] = g_sky.moff0[i] + (double)g_sky.mwind[i] * wt;
            g_sky.hoff[i] = g_sky.hoff0[i] + (double)g_sky.hwind[i] * wt;
        }
    }
    /* The bolt: a stroke and its return strokes over half a second, the flash of the scene with it. */
    if (g_sky.bolt_on) {
        g_sky.bolt_age += dt;
        if (g_sky.bolt_age > 0.9f) g_sky.bolt_on = 0;
    }
    if (g_sky.test_every > 0) {
        g_sky.test_t += dt;
        if (g_sky.test_t >= g_sky.test_every) {
            g_sky.test_t = 0;
            sky_lightning(0.9f, 1.0f + 4.0f * rnd());
            if (g_sky.test_az != 0) {
                /* An azimuth asked (the trailer's pictures): the bolt toward it, within 12 degrees. */
                float a = (g_sky.test_az + 24.0f * (rnd() - 0.5f)) * 0.017453293f;
                g_sky.bolt_pos[0] = g_sky.bolt_dist * cosf(a);
                g_sky.bolt_pos[2] = g_sky.bolt_dist * sinf(a);
            }
        }
    } else if (g_sky.test_every < 0) {
        /* skytest with S < 0 (pictures): a bolt held on, -S seconds of thunder away, toward the azimuth asked, its
           strokes going round every 0.4 s. */
        float d = -g_sky.test_every * 343.0f, a = g_sky.test_az * 0.017453293f;
        g_sky.bolt_on = 1;
        g_sky.bolt_i = 1.0f;
        g_sky.bolt_dist = d;
        g_sky.bolt_pos[0] = d * cosf(a);
        g_sky.bolt_pos[2] = d * sinf(a);
        g_sky.bolt_age = (float)fmod(g_sky.clock, 0.4);
    }
    /* In a storm (~Sky Variety: a storm's darkness and a hard rain), flashes inside the clouds between the game's bolts,
       every 2 to 9 s, 2.5 to 14 km away (sheet lightning: no stroke to the ground, no thunder of the game's). */
    if (g_sky.variety && g_sky.dark > 0.85f && g_sky.rain > 0.45f) {
        g_sky.ic_t -= dt;
        if (g_sky.ic_t <= 0) {
            float a = ic_rnd() * 6.2831853f, d = 2500.0f + 11500.0f * ic_rnd();
            g_sky.ic_on = 1;
            g_sky.ic_age = 0;
            g_sky.ic_i = 0.45f + 0.55f * ic_rnd();
            g_sky.ic_pos[0] = d * cosf(a);
            g_sky.ic_pos[2] = d * sinf(a);
            g_sky.ic_pos[1] = 0.15f + 0.5f * ic_rnd();
            g_sky.ic_t = 2.0f + 7.0f * ic_rnd();
        }
    }
    if (g_sky.ic_on) {
        g_sky.ic_age += dt;
        if (g_sky.ic_age > 0.9f) g_sky.ic_on = 0;
    }
}

/* The bolt's flicker: strokes at 0, 0.07, 0.19 and 0.33 s, each fading in about 60 ms. */
float bolt_flicker(float age) {
    static const float k_at[4] = {0.0f, 0.07f, 0.19f, 0.33f}, k_amp[4] = {1.0f, 0.55f, 0.8f, 0.35f};
    float v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        float t = age - k_at[i];
        if (t >= 0) v += k_amp[i] * expf(-t / 0.06f);
    }
    return v > 1.0f ? 1.0f : v;
}

void sky_lightning(float intensity, float thunder_delay) {
    float d, a;
    if (!sky_enabled()) return;
    /* The thunder's delay says how far (sound at 343 m/s); without a thunder the bolt is beyond hearing. */
    d = thunder_delay >= 0 ? fmaxf(400.0f, 343.0f * thunder_delay) : 6000.0f + 6000.0f * rnd();
    a = rnd() * 6.2831853f;
    g_sky.bolt_dist = d;
    g_sky.bolt_pos[0] = d * cosf(a);
    g_sky.bolt_pos[2] = d * sinf(a);
    g_sky.bolt_i = intensity;
    g_sky.bolt_age = 0;
    g_sky.bolt_seed = rnd();
    g_sky.bolt_on = 1;
}

/* The exposure of the hour: the zenith's luminance brought most of the way to a fixed level (the eye's adaptation),
   down to the night's. */
static float exposure_of(float zen_lum) {
    float e = 0.6f / fmaxf(zen_lum, 1e-7f);
    float day = 0.6f / 0.12f;
    return fminf(day * powf(e / day, 0.75f), 4000.0f);
}

/* The camera's sun through the clouds (Beer-Lambert along the sun's ray, the shape without its detail). */
static float sun_visibility(const float eye[3], float ground_y, const float L[3]) {
    CloudShape s;
    float camh = eye[1] - ground_y, t0, t1, st, od = 0;
    int i;
    cloud_shape(&s);
    if (!g_sky.atlas || L[1] < 0.01f) return 1.0f;
    if (s.cov < 0.01f && !(g_sky.variety && (g_sky.cur.mid_cov > 0.002f || g_sky.cur.hi_cov > 0.002f))) return 1.0f;
    t0 = fmaxf(0.0f, (s.base - camh) / L[1]);
    t1 = fmaxf(0.0f, (s.top - camh) / L[1]);
    if (t1 - t0 > 30000.0f) t1 = t0 + 30000.0f;
    st = (t1 - t0) / 24.0f;
    for (i = 0; i < 24; i++) {
        float t = t0 + st * ((float)i + 0.5f), w[3], y = camh + L[1] * t;
        w[0] = eye[0] + L[0] * t + (float)g_sky.off[0];
        w[1] = y + (float)g_sky.off[2];
        w[2] = eye[2] + L[2] * t + (float)g_sky.off[1];
        {
            float d = cloud_at(&s, w, (y - s.base) / (s.top - s.base));
            /* ~True Cloud Shadows with ~Sky Cloud Map: the view's extinction (its sharp edges) */
            if (g_tcs > 0 && g_map_on > 0) d = clamp01(d * 3.0f);
            od += d * s.sigma * st;
        }
        if (od > 12.0f) break;
    }
    /* Forward scattering lets part of the light through a thin cloud's edge (the silver lining); the middle and high
       layers over the camera along the sun (~Sky Variety). */
    {
        float v = expf(-od * 0.7f);
        const SkyRegime *r = &g_sky.cur;
        if (g_sky.variety && sky_cloud_layers_on()) {
            /* ~Sky Cloud Layers: the layers' depth along the sun, as their shadows' (k_layer_shadow) */
            float ly = fmaxf(L[1], 0.1f), mo[2], ho[2];
            int k;
            for (k = 0; k < 2; k++) {
                mo[k] = (float)fmod(g_sky.moff[k], 1200000.0);
                ho[k] = (float)fmod(g_sky.hoff[k], 1200000.0);
            }
            if (r->mid_cov > 0.002f) v *= expf(-mid_tau(eye[0] + L[0] * (r->mid_h - camh) / L[1] + mo[0], eye[2] + L[2] * (r->mid_h - camh) / L[1] + mo[1]) / ly);
            if (r->hi_cov > 0.002f) v *= expf(-high_tau(eye[0] + L[0] * (r->hi_h - camh) / L[1] + ho[0], eye[2] + L[2] * (r->hi_h - camh) / L[1] + ho[1]) / ly);
            return v;
        }
        if (g_sky.variety && r->mid_cov > 0.002f)
            v *= 1.0f - 0.85f * clamp01(mid_density(eye[0] + L[0] * (r->mid_h - camh) / L[1] + (float)g_sky.moff[0],
                                                    eye[2] + L[2] * (r->mid_h - camh) / L[1] + (float)g_sky.moff[1]) *
                                        r->mid_op);
        if (g_sky.variety && r->hi_cov > 0.002f)
            v *= 1.0f - 0.45f * high_density(eye[0] + L[0] * (r->hi_h - camh) / L[1] + (float)g_sky.hoff[0], eye[2] + L[2] * (r->hi_h - camh) / L[1] + (float)g_sky.hoff[1]) * r->hi_op;
        return v;
    }
}

/* ~True Cloud Shadows: the sun's share on the ground about the camera, the mean of sun_visibility on 8 x 8 points 1 km
   apart about the camera's kilometre (the camera moving within it moves none), two points a frame in turn (the whole
   grid in 32 frames; all of it at the first call of a session): the light the clouds take from the sun over the ground
   the camera sees, which their lit sides give back to the sky's light. */
static float area_sun(const float eye[3], const float L[3]) {
    float cx = floorf(eye[0] / AREA_STEP + 0.5f) * AREA_STEP, cz = floorf(eye[2] / AREA_STEP + 0.5f) * AREA_STEP, sum = 0;
    int i, n = g_area.full ? 2 : AREA_N * AREA_N;
    for (i = 0; i < n; i++) {
        int j = g_area.next;
        float p[3] = {cx + ((float)(j % AREA_N) - 3.5f) * AREA_STEP, g_sky.ground + 2.0f, cz + ((float)(j / AREA_N) - 3.5f) * AREA_STEP};
        g_area.v[j] = sun_visibility(p, g_sky.ground, L);
        g_area.next = (j + 1) % (AREA_N * AREA_N);
    }
    g_area.full = 1;
    for (i = 0; i < AREA_N * AREA_N; i++) sum += g_area.v[i];
    return sum / (float)(AREA_N * AREA_N);
}

SkyFrame g_sky_frame;

void frame_consts(void) {
    const SkySun *s = &g_sky.sun;
    float zen[3] = {0, 1, 0}, p[3] = {0, RE + 300.0f, 0}, p2[3] = {0, RE + 2000.0f, 0}, Tk[3], nl[3], night, l;
    float sun_i = s->ok ? SUN_I : 0.0f;
    int k;
    if (!g_sky_frame.set) {
        sunlight(p, zen, g_sky_frame.Tz);
        atmo(zen, zen, SUN_I, 300.0f, g_sky_frame.noon);
    }
    g_sky_frame.set = 1;
    memcpy(g_sky_frame.sun, s->sun, sizeof(g_sky_frame.sun));
    sunlight(p, s->sun, g_sky_frame.Tn);
    atmo(zen, s->sun, SUN_I, 300.0f, g_sky_frame.now);
    moon_of(g_sky_frame.moon, &g_sky_frame.lit);
    /* The moon's light in the air only while the sun's is faint (else nothing it adds shows: one march saved). */
    g_sky_frame.moon_i = SUN_I * 2.5e-6f * 60.0f * g_sky_frame.lit * smoothstep(-0.05f, 0.05f, g_sky_frame.moon[1]) *
        (1.0f - smoothstep(-0.10f, 0.0f, s->sun[1]));
    /* The clouds' light: the sun while it lights them, the moon at night. */
    night = 1.0f - smoothstep(-0.10f, -0.02f, s->sun[1]);
    if (night < 0.5f) {
        sunlight(p2, s->sun, Tk);
        for (k = 0; k < 3; k++) {
            g_sky_frame.key[k] = s->sun[k];
            g_sky_frame.keyc[k] = sun_i * Tk[k];
        }
    } else {
        sunlight(p2, g_sky_frame.moon, Tk);
        for (k = 0; k < 3; k++) {
            g_sky_frame.key[k] = g_sky_frame.moon[k];
            g_sky_frame.keyc[k] = g_sky_frame.moon_i * Tk[k];
        }
    }
    if (g_sky_frame.key[1] < 0.02f) g_sky_frame.key[1] = 0.02f;
    l = sqrtf(g_sky_frame.key[0] * g_sky_frame.key[0] + g_sky_frame.key[1] * g_sky_frame.key[1] +
              g_sky_frame.key[2] * g_sky_frame.key[2]);
    for (k = 0; k < 3; k++) g_sky_frame.key[k] /= l;
    /* The zenith's light: the sun's (already above), the moon's, the airglow. */
    atmo(zen, g_sky_frame.moon, g_sky_frame.moon_i, 300.0f, nl);
    for (k = 0; k < 3; k++)
        g_sky_frame.zl[k] = (s->ok ? g_sky_frame.now[k] : 0.0f) + nl[k] + 0.00012f * (k == 2 ? 2.0f : 1.0f);
    g_sky.exposure = exposure_of(light_luminance(g_sky_frame.zl));
}

void sky_scene_light(const float eye[3], const SkyLight *game, const SkyLight *day, const SkyLight *night, SkyLight *out) {
    const SkySun *s = &g_sky.sun;
    const float *Tn = g_sky_frame.Tn, *Tz = g_sky_frame.Tz, *sky_noon = g_sky_frame.noon, *sky_now = g_sky_frame.now;
    float vis, cover, rainy, h, ambr[3], fl, clear_sun[3], sun_clouds = 1.0f;
    uint64_t t0;
    int k;
    *out = *game;
    out->fog_scale = 1.0f;
    g_sky.sun_share = 1.0f;
    g_sky.ratio = g_sky.day_scale = 1.0f;
    if (!g_sky.light || !s->ok) return;
    /* The rain and its mist bring the fog nearer: half the distances in a downpour. */
    out->fog_scale = 1.0f - 0.5f * g_sky.rain;
    if (!g_sky_frame.set) frame_consts();
    t0 = prof_now();
    h = s->sun[1];
    /* The sun's colour through the air of its height (frame_consts), from the GDB's full day at the zenith. (The march
       takes ~True Cloud Shadows' extinction: its choice read first.) */
    (void)sky_true_cloud_shadows_on();
    vis = sun_visibility(eye, g_sky.ground, s->sun);
    /* Smoothed over a quarter of a second: the clouds move continuously but the march is coarse. */
    g_sky.sun_vis += (vis - g_sky.sun_vis) * 0.25f;
    g_sky.area_vis = -1.0f;
    if (sky_true_cloud_shadows_on() && g_cloud_shadow.ok > 0) g_sky.area_vis = area_sun(eye, s->sun);
    cover = smoothstep(0.55f, 0.95f, g_sky.cov);
    /* An altostratus veil (~Sky Variety) spreads the light as a low deck does, by its opacity. */
    if (g_sky.variety) cover = fmaxf(cover,
        0.8f * g_sky.cur.mid_cov * g_sky.cur.mid_op * (1.0f - 0.6f * g_sky.cur.mid_kind));
    rainy = g_sky.dark;
    {
        /* With the clouds' shadow map (~Cloud Shadows) each pixel's sun is dimmed by the clouds over it: the colour is the
           clear sky's. */
        float horizon = smoothstep(-0.015f, 0.06f, h), share = g_sky.sun_vis * (1.0f - 0.85f * cover);
        int per_pixel = g_cloud_shadow.ok > 0 && port_on(PORT_CLOUD_SHADOWS);
        float clouds = per_pixel ? 1.0f : share;
        g_sky.sun_share = per_pixel ? share : 1.0f;
        for (k = 0; k < 3; k++) {
            clear_sun[k] = day->sun[k] * (Tz[k] > 1e-6f ? Tn[k] / Tz[k] : 0.0f) * horizon;
            out->sun[k] = clear_sun[k] * clouds;
            g_sky.sun_clear[k] = clear_sun[k];
        }
        g_sky.share_cam = share;
        sun_clouds = clouds;
    }
    /* The ambient: the GDB's night under it, toward its full day with the sky's light (the zenith's radiance against
       noon's), bluer at dusk; the light the clouds take from the sun given back diffuse; darker under rain. */
    for (k = 0; k < 3; k++) {
        float r = sky_noon[k] > 1e-9f ? sky_now[k] / sky_noon[k] : 0.0f;
        /* Seen as the sky is (the eye adapts: the exposure goes as the zenith's light to the power 0.25), the scene's ambient
           follows the zenith's light to about that power. */
        ambr[k] = clamp01(powf(fmaxf(r, 0.0f), 0.3f));
    }
    for (k = 0; k < 3; k++) {
        /* (~True Cloud Shadows: by the clouds over the ground about the camera, not over its own sun: a cloud's shadow
           takes the sun's direct light where it falls, and only there) */
        float seen = g_sky.area_vis >= 0.0f ? g_sky.area_vis : g_sky.sun_vis;
        float lost = day->sun[k] * (1.0f - seen * (1.0f - 0.85f * cover)) * smoothstep(-0.02f, 0.25f, h);
        out->ambient[k] = night->ambient[k] + (day->ambient[k] - night->ambient[k]) * ambr[k] + 0.30f * lost;
        /* Under the rain darker and colder (a grey-blue light). */
        static const float k_cold[3] = {0.93f, 0.97f, 1.02f};
        out->ambient[k] *= (1.0f - 0.55f * rainy) * (1.0f + (k_cold[k] - 1.0f) * rainy);
        g_sky.amb_back[k] = 0.30f * lost * (1.0f - 0.55f * rainy) * (1.0f + (k_cold[k] - 1.0f) * rainy);
        if (out->ambient[k] < night->ambient[k] * 0.6f) out->ambient[k] = night->ambient[k] * 0.6f;
    }
    {
        /* The scene's light on level ground as drawn (the ambient, the sun at its height times its share at the camera),
           against the same hour's under a clear sky (the clouds' and the rain's light left out, the ambient's own law of
           the hour kept), the lightning's flash left out: how much the weather darkens the scene, 1 under a clear sky.
           The beams' exposure reads it (lights.c beam_exposure: the eye adapts to the scene's own light). */
        float hs = h > 0.0f ? h : 0.0f, amb_clear[3], now, clear, sky;
        for (k = 0; k < 3; k++) amb_clear[k] = night->ambient[k] + (day->ambient[k] - night->ambient[k]) * ambr[k];
        now = light_luminance(out->ambient) + light_luminance(out->sun) * g_sky.sun_share * hs;
        clear = light_luminance(amb_clear) + light_luminance(clear_sun) * hs;
        g_sky.ratio = clear > 1e-6f ? fminf(now / clear, 1.0f) : 1.0f;
        if (!(g_sky.ratio > 0.0f)) g_sky.ratio = 1.0f;
        /* The mods' measure of the day (their environment map's light): the sky's light, the scene's ambient, against
           the clear sky's at the hour, never above it. An overcast sky is as bright as a clear one away from the sun or
           brighter (CIE's overcast sky: its zenith 9 / (7 pi) of its horizontal illuminance, 300 + 21,000 sin h lux
           by Krochmann and Seidl: 8,400 cd/m2 at a 75 degree sun, a clear sky's blue 2,000 to 8,000), the sun's own
           light lost to the clouds aside: here the ambient takes back 0.3 of that light, the rain darkens it. */
        sky = light_luminance(amb_clear) > 1e-6f
            ? fminf(light_luminance(out->ambient) / light_luminance(amb_clear), 1.0f) : 1.0f;
        g_sky.day_scale = (sky > 0.0f ? sky : 1.0f) / fmaxf(sun_clouds, 0.02f);
        memcpy(g_sky.amb_now, out->ambient, sizeof(g_sky.amb_now));
        for (k = 0; k < 3; k++) g_sky.sun_now[k] = out->sun[k] * g_sky.sun_share;
    }
    /* The fog: the hour's (the game's), greyer and darker under the clouds, to match their base. */
    {
        float g = light_luminance(game->fog), dim = (1.0f - 0.35f * cover) * (1.0f - 0.45f * rainy);
        for (k = 0; k < 3; k++) out->fog[k] = lerpf(game->fog[k], g, 0.9f * cover) * dim;
    }
    /* The lightning's flash. */
    fl = g_sky.bolt_on ? bolt_flicker(g_sky.bolt_age) * g_sky.bolt_i * (g_sky.bolt_dist < 3000.0f ? 1.0f : 3000.0f / g_sky.bolt_dist) : 0.0f;
    if (!g_sky.bolt_on && g_sky.ic_on) {
        float d = sqrtf(g_sky.ic_pos[0] * g_sky.ic_pos[0] + g_sky.ic_pos[2] * g_sky.ic_pos[2]);
        fl = bolt_flicker(g_sky.ic_age) * g_sky.ic_i * 0.45f * fminf(1.0f, 2500.0f / fmaxf(d, 1.0f));
    }
    g_sky.flash = fl;
    for (k = 0; k < 3; k++) {
        static const float k_fc[3] = {0.32f, 0.35f, 0.45f};
        out->ambient[k] += fl * k_fc[k];
        out->fog[k] += fl * 0.35f * k_fc[k];
        out->ambient[k] = clamp01(out->ambient[k]);
        out->sun[k] = clamp01(out->sun[k]);
        out->fog[k] = clamp01(out->fog[k]);
    }
    g_sky.cpu_us += prof_now() - t0;
}

/* The share of the sky's columns (a 24 x 24 grid over 24 km, 8 heights each) where the shape holds a cloud: what a
   coverage gives (the threshold of cloud_at is set by it). */
static float cover_measured(const CloudShape *s) {
    int i, j, k, hit = 0;
    if (!g_sky.atlas) return -1.0f;
    for (i = 0; i < 24; i++)
        for (j = 0; j < 24; j++)
            for (k = 0; k < 8; k++) {
                float h = ((float)k + 0.5f) / 8.0f, w[3];
                w[0] = (float)i * 1000.0f + (float)g_sky.off[0];
                w[1] = s->base + h * (s->top - s->base) + (float)g_sky.off[2];
                w[2] = (float)j * 1000.0f + (float)g_sky.off[1];
                if (cloud_at(s, w, h) > 0.02f) {
                    hit++;
                    break;
                }
            }
    return (float)hit / (24.0f * 24.0f);
}

void sky_status(char *out, size_t cap) {
    CloudShape s;
    cloud_shape(&s);
    snprintf(out, cap,
             "sky: dynamic %s (~Dynamic Sky %d, ~Sky Cloud Steps %d, ~Sky Cloud Volume %d, ~Sky Scene Light %d, ~Sky Variety %d), seed 0x%08X (cover %+.2f, kind %+.2f, size %.2f, height %.2f), regime %s (middle %.2f kind %.2f at %.0f m, high %.2f streaks %.2f at %.0f m, haze %.2f, size %.2f), clouds cover %.2f (measured %.2f) kind %.2f dark %.2f base %.0f top %.0f m, wind %.1f m/s toward %.0f deg, sun seen %.2f, the scene's light %.2f of the clear sky's (ambient %.3f %.3f %.3f, sun %.3f %.3f %.3f; the mods' day %.2f), exposure %.1f, processor %.3f ms a frame, sun at %.1f deg az %.0f, moon at %.1f deg az %.0f lit %.2f%s%s",
             g_sky.dome ? "on" : "off", g_sky.dome, g_sky.steps, g_sky.volume, g_sky.light, g_sky.variety, g_sky.seed, (double)g_sky.var_cov, (double)g_sky.var_kind, (double)g_sky.var_size,
             (double)g_sky.var_base, k_regime_name[g_sky.cur.type < 0 || g_sky.cur.type > 16 ? 16 : g_sky.cur.type], (double)g_sky.cur.mid_cov,
             (double)g_sky.cur.mid_kind, (double)g_sky.cur.mid_h, (double)g_sky.cur.hi_cov, (double)g_sky.cur.hi_streak, (double)g_sky.cur.hi_h,
             (double)g_sky.cur.haze, (double)g_sky.cur.size, (double)s.cov, (double)cover_measured(&s), (double)s.kind, (double)s.dark, (double)s.base,
             (double)s.top, (double)sqrtf(g_sky.wind[0] * g_sky.wind[0] + g_sky.wind[1] * g_sky.wind[1]),
             (double)(atan2f(g_sky.wind[1], g_sky.wind[0]) * 57.29578f), (double)g_sky.sun_vis, (double)sky_light_ratio(), (double)g_sky.amb_now[0], (double)g_sky.amb_now[1], (double)g_sky.amb_now[2],
             (double)g_sky.sun_now[0], (double)g_sky.sun_now[1], (double)g_sky.sun_now[2], (double)sky_day_scale(), (double)g_sky.exposure,
             g_sky.cpu_frames ? (double)g_sky.cpu_us / 1000.0 / (double)g_sky.cpu_frames : 0.0, (double)(asinf(g_sky.sun.sun[1]) * 57.29578f),
             (double)(atan2f(g_sky.sun.sun[2],
             g_sky.sun.sun[0]) * 57.29578f), (double)(asinf(g_sky_frame.moon[1]) * 57.29578f),
             (double)(atan2f(g_sky_frame.moon[2], g_sky_frame.moon[0]) * 57.29578f), (double)g_sky_frame.lit, g_sky.said[0] ? ", " : "", g_sky.said);
    g_sky.cpu_us = g_sky.cpu_frames = 0;
}

void sky_test(float coverage, float kind, float lightning_every, float azimuth) {
    g_sky.test_cov = coverage;
    g_sky.test_kind = kind;
    g_sky.test_every = lightning_every;
    g_sky.test_az = azimuth;
}

void sky_test_layers(int mask) {
    g_test_layers = mask;
}

void sky_test_layer_values(const float v[4]) {
    memcpy(g_test_lay, v, sizeof(g_test_lay));
}
