/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the port's dynamic sky (sky.c and sky_*.c) share and nothing else reads: the sky's state, the
   frame's constants, and the functions one of these files calls in another. */
#pragma once

#include "sky.h"

#include <stdint.h>

#define NV 64                  /* the noise volume's side (voxels, tiling) */
#define TILE (NV + 2)          /* a slice with its border */
#define ATLAS (8 * TILE)       /* 8 x 8 slices */
#define LUT_Y (ATLAS + 4)      /* the air's transmittance under them: 128 x 64 texels from this row */

/* The atmosphere (metres, per metre). */
#define RE 6360000.0f

#define SUN_I 20.0f            /* the sun's radiance scale for the atmosphere */
#define SUN_RADIUS 0.00465f    /* the sun's angular radius (rad) */

/* A regime of the sky (~Sky Variety; the port's design, PORTING "A sky per session: regimes and layers (the port's
   own)"): what one session's sky shows for one band of the weather's conditions. The low layer (the volume's march):
   its coverage, kind (0 stratus, 0.5 cumulus, 1 cumulonimbus), darkness, the size of its clouds, its base and its
   thickness (m above the ground), the spread and the scale of the weather's map over it (clear spells, cells), the
   erosion of its edges; the middle layer (an altostratus veil 0 to an altocumulus field 1) and the high layer (cirrus:
   streaks along the high wind), each a coverage, a kind, a height and an opacity; the air's haze (times the textbook's
   light haze); its anvils (the cumulonimbus' tops spread). */
typedef struct SkyRegime {
    float cov, kind, dark, size, base, thick, var, detail, map;
    float mid_cov, mid_kind, mid_h, mid_op;
    float hi_cov, hi_streak, hi_h, hi_op;
    float haze, anvil;
    int type;
} SkyRegime;

#define SKY_BANDS 5

typedef struct SkyState {
    int dome, light, steps, volume;
    SkySun sun;
    /* ~Sky Variety: the regimes the session drew for the bands of the conditions (best, sunny, overcast, raining,
       monsoon), the one shown now (smoothed toward the conditions' band), the middle and high layers' winds and
       offsets, the 2D layers' thresholds (the noise's quantiles: veil, cells, cirrus, at the shares 1/4 .. 1). */
    int variety;
    SkyRegime reg[SKY_BANDS], cur;
    float mwind[2], hwind[2], hdir[2];
    double moff[2], hoff[2], moff0[2], hoff0[2];
    float q2d[3][4];
    /* Flashes inside a storm's clouds between the game's bolts (~Sky Variety): the next one's wait (s), on, its age,
       place (x, z from the camera, its height's share of the layer), intensity; their own sequence. */
    float ic_t, ic_age, ic_pos[3], ic_i;
    int ic_on;
    unsigned ic_rng;
    /* The weather as the sky shows it, smoothed: coverage, kind, darkness; the session's wind (m/s, x and z) and the
       clouds' offsets; the render clock. */
    float cov, kind, dark, rain;
    int smooth_set;
    float wind[2];
    double off[3], off0[3], clock, session_t;
    /* The low layer's lean with height (shear_update: the offset of its height above the base squared, per metre), its
       clouds' growth and fading (vz, m/s along the volume's height: set at the session's first frame), the pannus'
       offsets (they drift with the wind at their height), the spread of the volume's Perlin (A; atlas_make). */
    float shear[2], vz, a_sd;
    int vz_set;
    double poff[2];
    /* The session's own sky (drawn from the weather's seed, sky_session): its coverage and kind about the weather's
       (var_cov, var_kind, -1..1), the clouds' size and the layer's height (factors), their slow drift over the session
       (two periods and phases of the weather's time), the seed they were drawn for. */
    float var_cov, var_kind, var_size, var_base, ev_p[2], ev_ph[2];
    unsigned seed;
    /* The last bolt: where (x, z from the camera of the moment), its cloud base, intensity, age; the flash. */
    float bolt_pos[3], bolt_i, bolt_age, bolt_seed, bolt_dist;
    int bolt_on;
    float flash;
    /* The sun's visibility through the clouds at the camera, smoothed (~Sky Scene Light); the share of the sun's light
       the clouds let through there that the scene's sun colour does not hold (sky_sun_at_camera). */
    float sun_vis, sun_share;
    float area_vis; /* ~True Cloud Shadows: the sun's share on the ground about the camera (area_sun), -1 none */
    /* The scene's light on level ground as drawn against the clear sky's at the same hour (sky_light_ratio), and the
       factor that brings the scene's sun colour to the light of the day the mods' shaders read in it (sky_day_scale);
       the frame's ambient and sun (the journal's line). */
    float ratio, day_scale, amb_now[3], sun_now[3];
    /* The ambient the clouds over the camera's sun gave back (0.30 of the sun's light they take; the journal's "light:"
       line, sky_light_parts). */
    float amb_back[3];
    /* The scene's sun clear of the clouds and its share at the camera through them; the air's haze of the frame (row
       18: the sky's effects read them, sky_post_frame). */
    float sun_clear[3], share_cam, haze_row, aerial;
    float exposure, ground, said_t;
    uint64_t cpu_us, cpu_frames; /* the processor's time of the sky (sky_tick, the scene's light, the blocks) and the frames */
    float thr[5]; /* the coverage's thresholds for the kind and the anvil of the moment (thr_update) */
    int said_once;
    unsigned rng;
    /* skytest */
    float test_cov, test_kind, test_every, test_t, test_az;
    /* The noise atlas (CPU copy for the sun's visibility) and its texture. */
    uint8_t *atlas;
    unsigned tex;
    int tex_tried;
    char said[160];
} SkyState;

#define MAP_SPAN 81920.0f       /* 320 m a texel */
#define MAP_WARP 2500.0f        /* the warp's reach either way (m) */
#define MAP_KIND 0.5f           /* the cells' strength's spread of the kind (either way: half of it) */

/* The block's cloud rows from the smoothed coverage / kind / darkness: the layer's base and top, the extinction, the
   scales. Shared by the program's block and the processor's march. */
typedef struct CloudShape {
    float cov, kind, dark, sigma, base, top, var, detail;
    float s_base, s_map, s_detail, anvil;
} CloudShape;

/* The sky's effects over the world's picture (~Sky Haze, ~Sun Shafts, ~Lens Flare, ~Auto Exposure, ~Sky Grading;
   sky_post_frame): their choices, read once a run; the lens's ghosts, worked out once; the clock of the eye's
   adaptation (a test's fixed frames' own time instead with "steps=N": sky_post_test_frame). */
typedef struct SkyPost {
    int asked, haze, shafts, flare, expo, grade;
    int gcurve, gsat, gsun, bloom, glare, glight; /* the colour grading's choices (grade.c): ~Grade Curve's value,
                                                     ~Grade Saturation, ~Grade Sun, ~Bloom, ~Glare, ~Grade Light
                                                     Colour */
    int ghosts;
    float ghost[GFX_POST_GHOSTS][4];
    uint64_t t_prev;
    float test_dt;
    float test_log; /* the exposure's journal: a line every test_log seconds (sky_post_test_log), 0 none */
    int said, said_grade, said_light;
} SkyPost;

#define MS_ALBEDO 0.15f

#define CLOUD_SPAN 16000.0f     /* its span about the camera (m): 15.6 m a texel */

typedef struct CloudShadowMap {
    GlTarget t;
    int tried, ok, frame_ok;
    unsigned quad;              /* the quad's vertex buffer */
    float world[16];            /* world -> the map's coordinates, along the sun to the ground */
    float pen;                  /* ~True Cloud Shadows: the sun's disc's radius at the clouds' height (the map's share) */
    uint64_t us;
    unsigned frames;
} CloudShadowMap;

/* ~True Cloud Shadows: the sun's share on the ground about the camera (area_sun), its points' last values. */
#define AREA_N 8

/* What the atmosphere gives for the hour, worked out once a frame (sky_tick; the views and the steps read it): the
   sun's transmittance at the camera and at the zenith, the zenith's radiance now and at noon (the scene's light), the
   moon, the clouds' key light, the zenith's light with the moon and the airglow (the clouds' ambient), the exposure. */
typedef struct SkyFrame {
    int set;
    float sun[3];
    float Tn[3], Tz[3], noon[3], now[3];
    float moon[3], lit, moon_i;
    float key[3], keyc[3], zl[3];
} SkyFrame;

/* sky.c: the sky's state, its regimes, its tick and the scene's light */
extern const float k_br[3];
extern const float k_bm, k_em;
extern SkyState g_sky;
extern int g_test_layers;
double fx_clock(void);
float bolt_flicker(float age);
extern SkyFrame g_sky_frame;
void frame_consts(void);

/* sky_clouds.c: the clouds' fields */
uint8_t *atlas_make(void);
extern int g_map_on;
extern uint8_t *g_map;
uint8_t *map_make(void);
void cloud_shape(CloudShape *c);
float cloud_at(const CloudShape *s, const float w0[3], float h);
void thr_table(void);
void thr_update(void);
float mid_tau(float x, float z);
float high_tau(float x, float z);
float mid_density(float x, float z);
float high_density(float x, float z);
void quantiles_2d(void);

/* sky_atmosphere.c: the atmosphere and the light sky */
extern SkyPost g_post;
void post_ask(void);
void sunlight(const float p[3], const float L[3], float out[3]);
void atmo(const float d[3], const float L[3], float I, float alt, float out[3]);
void lut_fill(uint8_t *a);
void moon_of(float dir[3], float *lit);
float fog_factor(const float fog[4], float d);

/* sky_weather.c: the clouds' shadows, the drops, the rain and the puddles */
extern CloudShadowMap g_cloud_shadow;
extern int g_tcs;
void layer_rows(GfxSkyParams *out);
void lean_rows(const CloudShape *cs, GfxSkyParams *out);
void map_row(GfxSkyParams *out);
