/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The sky's weather effects: the clouds' shadow map (~Cloud Shadows), the drops on the screen, the rain in the air
   (~Rain Streaks) and the puddles (~Puddles). */

#include "sky.h"

#include "glview.h"
#include "lights.h"
#include "port.h"
#include "prof.h"
#include "rainfx.h"
#include "scalar.h"
#include "shaders.h"
#include "sky_internal.h"
#include "splash.h"
#include "track.h"
#include "water.h"
#include "weather.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- the clouds' shadow map (~Cloud Shadows) and the drops on the screen (~Raindrops On Screen) ----
   PORTING "Dynamic sun shadows, cloud shadows and raindrops (the port's own)". Both are drawn by the sky's family of
   programs (gfx.h GfxProgFeat.sky 2 and 3) on a quad: its four corners at -1..1, read by the program as its position. */

#define CLOUD_MAP 1024          /* the clouds' map's side (texels) */

CloudShadowMap g_cloud_shadow;

/* ~True Cloud Shadows (the port's design; docs/PORTING.md "Cloud shadows that follow the clouds (port choice)"), read
   once a run with ~Cloud Shadows. */
int g_tcs = -1;

int sky_true_cloud_shadows_on(void) {
    if (g_tcs < 0) g_tcs = port_on(PORT_TRUE_CLOUD_SHADOWS) && port_on(PORT_CLOUD_SHADOWS) ? 1 : 0;
    return g_tcs;
}

float sky_cloud_shadow_penumbra(void) {
    return g_cloud_shadow.frame_ok && sky_true_cloud_shadows_on() ? g_cloud_shadow.pen : 0.0f;
}

static int g_cabin; /* sky_cabin: the main view is a closed car's cockpit */

void sky_cabin(int closed) {
    g_cabin = closed;
}

static struct {
    int tried, ok;
    float wet, t;               /* the drops' wetness of the screen (smoothed), their clock */
    double clock;               /* the scene's clock at the last call (the frame's game time between two: fx_clock) */
    uint64_t us;
    unsigned frames;
} g_dr;
/* ~Rain Shelter: the share of the open sky over the main view's eye (sky_rain_draw), 1 in the open. */
static float g_s_open = 1.0f;

/* The quad (position, normal, colour, uv: the layout of the sky's programs). */
static unsigned quad_buffer(void) {
    static unsigned buf;
    if (!buf) {
        float v[4][9];
        static const float k_c[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        int i;
        memset(v, 0, sizeof(v));
        for (i = 0; i < 4; i++) {
            uint32_t white = 0xFFFFFFFFu;
            v[i][0] = k_c[i][0];
            v[i][1] = k_c[i][1];
            v[i][5] = 1.0f;
            memcpy(&v[i][6], &white, 4);
            v[i][7] = k_c[i][0] * 0.5f + 0.5f;
            v[i][8] = k_c[i][1] * 0.5f + 0.5f;
        }
        buf = gfx_buf_new();
        if (buf && !gfx_buf_data(buf, GFX_VERTICES, sizeof(v), v, 0, "sky quad")) gfx_buf_free(&buf);
    }
    return buf;
}

/* The quad's vertex layout: position, normal, colour, uv. */
static void quad_layout(GfxLayout *l) {
    memset(l, 0, sizeof(*l));
    l->stride = 36;
    l->off[0] = 0;
    l->off[1] = 12;
    l->off[2] = 24;
    l->off[3] = 28;
    l->present = 15u;
}

static void quad_draw(void) {
    static const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
    GfxLayout l;
    quad_layout(&l);
    gfx_bind_vertices(g_cloud_shadow.quad);
    shader_sky_arrays(&l);
    gfx_draw_indexed_client(idx, 6);
    gfx_bind_vertices(0);
}

void sky_screen_quad(void) {
    if (!g_cloud_shadow.quad) g_cloud_shadow.quad = quad_buffer();
    if (g_cloud_shadow.quad) quad_draw();
}

/* The rows of the middle and high layers and the storm (~Sky Variety; 0 without): row 24 the middle layer (coverage,
   kind, height, opacity), 25 the high one (coverage, streaks, height, opacity), 26 their winds' offsets (middle x, z,
   high x, z), 27 the high wind's direction (x, z), the storm's share, 1 (the regimes' look); 28 to 30 the 2D layers'
   quantiles (veil, cells, cirrus). */
void layer_rows(GfxSkyParams *out) {
    const SkyRegime *r = &g_sky.cur;
    int k;
    if (!g_sky.variety) return;
    out->v[24][0] = (g_test_layers & 2) ? 0.0f : r->mid_cov;
    out->v[24][1] = r->mid_kind;
    out->v[24][2] = r->mid_h;
    out->v[24][3] = r->mid_op;
    out->v[25][0] = (g_test_layers & 4) ? 0.0f : r->hi_cov;
    out->v[25][1] = r->hi_streak;
    out->v[25][2] = r->hi_h;
    out->v[25][3] = r->hi_op;
    /* (~Sky Cloud Layers: the middle layer's octaves share no period, its offset runs as the high one's) */
    out->v[26][0] = (float)fmod(g_sky.moff[0], sky_cloud_layers_on() ? 1200000.0 : 90000.0);
    out->v[26][1] = (float)fmod(g_sky.moff[1], sky_cloud_layers_on() ? 1200000.0 : 90000.0);
    out->v[26][2] = (float)fmod(g_sky.hoff[0], 1200000.0);
    out->v[26][3] = (float)fmod(g_sky.hoff[1], 1200000.0);
    out->v[27][0] = g_sky.hdir[0];
    out->v[27][1] = g_sky.hdir[1];
    out->v[27][2] = smoothstep(0.8f, 1.0f, g_sky.dark);
    out->v[27][3] = 1.0f;
    for (k = 0; k < 4; k++) {
        out->v[28][k] = g_sky.q2d[0][k];
        out->v[29][k] = g_sky.q2d[1][k];
        out->v[30][k] = g_sky.q2d[2][k];
    }
}

/* The probit (the normal law's quantile) of p, from Winitzki's approximation of the inverse error function. */
static float probit(float p) {
    float x = clampf(2.0f * p - 1.0f, -0.999999f, 0.999999f), l = logf(1.0f - x * x), a = 0.147f, t = 2.0f / (3.14159265f * a) + l * 0.5f;
    float e = sqrtf(fmaxf(sqrtf(t * t - l / a) - t, 0.0f));
    return 1.41421356f * (x < 0.0f ? -e : e);
}

/* Rows 32 to 34: the low layer's lean (shear_update); the pannus under a raining deck (its offsets, its height above the
   ground, on); the spread of the fields without a period (sk_field) for the deck's depth (0.2 / A's spread: a deck's
   depth varies by about a fifth), the pannus' threshold for its share of the sky, A's spread. The pannus: ragged shreds
   a few hundred metres under a raining deck (WMO, the Cloud Atlas's supplementary feature), at most half of the sky in a
   downpour (rain 1 under a full cover); their threshold the normal law's quantile of that share on the field with its
   erosion (spread 1.166 times A's). */
void lean_rows(const CloudShape *cs, GfxSkyParams *out) {
    float sd = g_sky.a_sd > 0.01f ? g_sky.a_sd : 0.085f, c = 0.5f * clamp01(g_sky.rain) * smoothstep(0.6f, 0.95f,
        cs->cov);
    out->v[32][0] = g_sky.shear[0];
    out->v[32][1] = g_sky.shear[1];
    out->v[33][0] = (float)fmod(g_sky.poff[0], 480000.0);
    out->v[33][1] = (float)fmod(g_sky.poff[1], 480000.0);
    out->v[33][2] = fmaxf(cs->base - 400.0f, 0.5f * cs->base);
    out->v[33][3] = g_sky.variety ? smoothstep(0.01f, 0.05f, c) : 0.0f;
    out->v[34][0] = 0.2f / sd;
    out->v[34][1] = 0.5f + 1.166f * sd * probit(1.0f - fmaxf(c, 0.0015f));
    out->v[34][2] = sd;
}

/* Row 31 (~Sky Cloud Map): on, the world's metres to the map's texture, the warp's reach (each way: twice the
   difference of its texel from 0.5), the cells' strength's spread of the kind. */
void map_row(GfxSkyParams *out) {
    if (g_map_on <= 0) return;
    out->v[31][0] = 1.0f;
    out->v[31][1] = 1.0f / MAP_SPAN;
    out->v[31][2] = MAP_WARP * 2.0f;
    out->v[31][3] = MAP_KIND;
}

/* The rows the clouds' programs read: the camera and the ground, the wind, the clouds, the thresholds. */
static void cloud_rows(const float eye[3], float ground_y, GfxSkyParams *out) {
    CloudShape cs;
    int k;
    cloud_shape(&cs);
    if (g_test_layers & 8) cs.cov = 0.0f;
    for (k = 0; k < 3; k++) out->v[4][k] = eye[k];
    out->v[4][3] = ground_y;
    out->v[5][0] = (float)fmod(g_sky.off[0], 9600.0 * 50.0);
    out->v[5][1] = (float)fmod(g_sky.off[1], 9600.0 * 50.0);
    out->v[5][2] = (float)fmod(g_sky.off[2], 9600.0 * 50.0);
    out->v[5][3] = (float)fmod(g_sky.clock, 3600.0);
    out->v[6][0] = cs.cov;
    out->v[6][1] = cs.kind;
    out->v[6][2] = cs.sigma;
    out->v[6][3] = cs.dark;
    out->v[7][0] = cs.base;
    out->v[7][1] = cs.top;
    out->v[7][2] = cs.var;
    out->v[7][3] = cs.detail;
    out->v[8][0] = cs.s_base;
    out->v[8][1] = cs.s_map;
    out->v[8][2] = cs.s_detail;
    out->v[8][3] = (float)g_sky.steps;
    for (k = 0; k < 4; k++) out->v[20][k] = g_sky.thr[k + 1];
    out->v[21][0] = g_sky.thr[0];
    out->v[21][1] = cs.anvil;
    out->v[18][0] = 300.0f;
    out->v[18][1] = 1.0f;
    layer_rows(out);
    map_row(out);
    lean_rows(&cs, out);
}

int sky_cloud_shadows_on(void) {
    return port_on(PORT_CLOUD_SHADOWS) && sky_enabled() && g_cloud_shadow.ok >= 0;
}

void sky_cloud_shadow_prepare(void) {
    GfxLayout l;
    if (!sky_cloud_shadows_on()) return;
    quad_layout(&l);
    /* the map: one sample, no depth (sky_cloud_shadow_render's target) */
    shader_sky_target_prepare(2, &l, 0);
}

void sky_cloud_shadow_render(const float eye[3]) {
    GfxSkyParams sp;
    const float *L = g_sky.sun.sun;
    float texel = CLOUD_SPAN / (float)CLOUD_MAP, x0, z0, g = g_sky.ground;
    uint64_t t0;
    g_cloud_shadow.frame_ok = 0;
    if (!sky_cloud_shadows_on() || !g_sky.sun.ok || L[1] < 0.02f) return;
    if (!g_cloud_shadow.tried) {
        char line[200];
        g_cloud_shadow.tried = 1;
        g_cloud_shadow.ok = shader_sky_kind_ready(2) && sky_noise_tex() && (g_cloud_shadow.quad = quad_buffer()) != 0 &&
                          glview_target_create(&g_cloud_shadow.t, CLOUD_MAP, CLOUD_MAP, 0)
                      ? 1
                      : -1;
        snprintf(line, sizeof(line), "sky: the clouds' shadow map %s (~Cloud Shadows, %d x %d over %.0f m)", g_cloud_shadow.ok > 0 ? "made" : "not made on this machine",
                 CLOUD_MAP, CLOUD_MAP, (double)CLOUD_SPAN);
        glview_log(line);
    }
    if (g_cloud_shadow.ok <= 0) return;
    t0 = prof_now();
    /* Its centre held to its texels (the shadows do not crawl as the camera moves). */
    x0 = floorf(eye[0] / texel + 0.5f) * texel;
    z0 = floorf(eye[2] / texel + 0.5f) * texel;
    memset(&sp, 0, sizeof(sp));
    cloud_rows(eye, g, &sp);
    sp.v[22][0] = x0;
    sp.v[22][1] = z0;
    sp.v[22][2] = CLOUD_SPAN;
    sp.v[23][0] = L[0];
    sp.v[23][1] = L[1];
    sp.v[23][2] = L[2];
    glview_target_bind(&g_cloud_shadow.t, 0);
    gfx_viewport(0, 0, CLOUD_MAP, CLOUD_MAP);
    gfx_scissor(0, 0, 0, 0, 0);
    gfx_depth_test(0);
    gfx_depth_write(0);
    gfx_blend(0);
    gfx_cull(0);
    {
        /* the "perf" lines' zone of the sky and its clouds (gfx_gpu_zone) */
        int zone = gfx_gpu_zone(GFX_ZONE_SKY);
        if (shader_sky_kind_bind(2, &sp, sky_noise_tex())) quad_draw();
        gfx_gpu_zone(zone);
    }
    shader_unbind();
    glview_target_bind(0, 0);
    gfx_depth_test(1);
    gfx_depth_write(1);
    /* A point p goes along the sun down to the ground's height g, then to the map: u = (x' - x0) / span + 0.5, v the
       same with z (column-major). */
    memset(g_cloud_shadow.world, 0, sizeof(g_cloud_shadow.world));
    g_cloud_shadow.world[0] = 1.0f / CLOUD_SPAN;
    g_cloud_shadow.world[4] = -L[0] / (L[1] * CLOUD_SPAN);
    g_cloud_shadow.world[12] = (-x0 + L[0] / L[1] * g) / CLOUD_SPAN + 0.5f;
    g_cloud_shadow.world[5] = -L[2] / (L[1] * CLOUD_SPAN);
    g_cloud_shadow.world[9] = 1.0f / CLOUD_SPAN;
    g_cloud_shadow.world[13] = (-z0 + L[2] / L[1] * g) / CLOUD_SPAN + 0.5f;
    g_cloud_shadow.world[15] = 1.0f;
    /* ~True Cloud Shadows: the sun's disc (~Dynamic Shadow Sun Size, the real sun's 0.53 degrees) seen from the ground
       through the layer at a third of its depth over its base (where a cumulus's light is taken: its dense lower part),
       along the sun: the radius of the penumbra of a cloud's edge, as a share of the map's span. */
    g_cloud_shadow.pen = 0.0f;
    if (sky_true_cloud_shadows_on()) {
        CloudShape c;
        float sun = port_value(PORT_DYNAMIC_SHADOW_SUN), d;
        cloud_shape(&c);
        sun = sun < 0.0f ? 0.0f : sun > 5.0f ? 5.0f : sun;
        d = fmaxf(c.base + 0.35f * (c.top - c.base), 0.0f) / L[1];
        g_cloud_shadow.pen = tanf(0.5f * sun * 0.017453293f) * d / CLOUD_SPAN;
    }
    g_cloud_shadow.frame_ok = 1;
    g_cloud_shadow.us += prof_now() - t0;
    g_cloud_shadow.frames++;
}

int sky_cloud_shadow(float world_to_map[16], unsigned *tex) {
    if (!g_cloud_shadow.frame_ok) return 0;
    memcpy(world_to_map, g_cloud_shadow.world, sizeof(g_cloud_shadow.world));
    *tex = g_cloud_shadow.t.tex;
    return 1;
}

void sky_drops_draw(float x, float y, float w, float h, float speed, int cockpit) {
    GfxSkyParams sp;
    int sw, sh;
    float rain = weather_rain() * g_s_open, dt = (float)(fx_clock() - g_dr.clock);
    unsigned copy;
    uint64_t t0;
    if (!port_on(PORT_SCREEN_RAINDROPS) || g_dr.ok < 0) return;
    g_dr.clock = fx_clock();
    if (dt < 0) dt = 0;
    if (dt > 0.25f) dt = 0.25f;
    /* The screen's wetness: toward the rain's share in about 4 s when it rains, drying in about 25 s; none outside the
       cockpit views (the drops sit on the windscreen or the visor). Under a roof (~Rain Shelter: the eye's open sky,
       g_s_open) no rain comes: the drops there run off as they dry. */
    if (!cockpit) {
        g_dr.wet = 0;
        return;
    }
    g_dr.wet += ((rain > g_dr.wet ? rain : 0.0f) - g_dr.wet) * (1.0f - expf(-dt / (rain > g_dr.wet ? 4.0f : 25.0f)));
    g_dr.t += dt;
    if (g_dr.wet < 0.01f) return;
    /* in the closed cabin of the car whose windscreen holds its water (~Rain Windscreen), that water stands for them */
    if (cockpit && rainfx_glass_cabin()) return;
    if (!g_dr.tried) {
        g_dr.tried = 1;
        g_dr.ok = shader_sky_kind_ready(3) && (g_cloud_shadow.quad = quad_buffer()) != 0 ? 1 : -1;
        glview_log(g_dr.ok > 0 ? "sky: drops on the screen ready (~Raindrops On Screen)" : "sky: no drops on the screen on this machine");
    }
    if (g_dr.ok <= 0) return;
    t0 = prof_now();
    copy = track_scene_copy_now();
    if (!copy) copy = gfx_screen_copy();
    if (!copy) return;
    gfx_screen_size(&sw, &sh);
    memset(&sp, 0, sizeof(sp));
    sp.v[22][0] = (float)fmod((double)g_dr.t, 1000.0);
    sp.v[22][1] = g_dr.wet;
    /* The speed's share: the air blows the drops away from 0 to 60 m/s. */
    sp.v[22][2] = clamp01(speed / 60.0f);
    sp.v[22][3] = w / (h > 1.0f ? h : 1.0f);
    /* The view in the copy (row 0 the screen's top; the view's y from the screen's bottom). */
    sp.v[23][0] = x / (float)sw;
    sp.v[23][1] = ((float)sh - (y + h)) / (float)sh;
    sp.v[23][2] = w / (float)sw;
    sp.v[23][3] = h / (float)sh;
    gfx_viewport((int)x, (int)y, (int)w, (int)h);
    gfx_scissor(0, 0, 0, 0, 0);
    /* A closed car: the drops only where the scene lies beyond 2 m (the outside seen through the glass), the quad at that
       depth tested against the view's (row 21: its depth; the cabin's inside is nearer). */
    sp.v[21][0] = g_cabin ? track_view_depth(2.0f) : 0.0f;
    gfx_depth_test(g_cabin);
    gfx_depth_func(GFX_LESS);
    gfx_depth_write(0);
    gfx_cull(0);
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    if (shader_sky_kind_bind(3, &sp, copy)) quad_draw();
    shader_unbind();
    /* Back to the 2D state the view's end left (glview_end_scene: no depth test): the HUD drawn next stays over the
       whole picture (the depth test left on hid the 2D behind the cockpit's 3D: the user's report). */
    glview_end_scene();
    g_dr.us += prof_now() - t0;
    g_dr.frames++;
}

void sky_fx_prof_line(char *out, size_t cap) {
    char pen[64] = "";
    /* ~True Cloud Shadows: the radius of the sun's disc at the clouds' height on the ground (m) */
    if (sky_true_cloud_shadows_on()) snprintf(pen, sizeof(pen), ", the sun's penumbra %.1f m", (double)(g_cloud_shadow.pen * CLOUD_SPAN));
    snprintf(out, cap, "prof sky effects: clouds' shadow map %s (%u frames, %.3f ms a frame on the processor%s), drops on the screen %s (wetness %.2f, %u frames, %.3f ms a frame)",
             g_cloud_shadow.ok > 0 ? "on" : "off", g_cloud_shadow.frames, g_cloud_shadow.frames ? (double)g_cloud_shadow.us / 1000.0 / (double)g_cloud_shadow.frames : 0.0, pen, g_dr.ok > 0 ? "on" : "off",
             (double)g_dr.wet, g_dr.frames, g_dr.frames ? (double)g_dr.us / 1000.0 / (double)g_dr.frames : 0.0);
    g_cloud_shadow.us = g_dr.us = 0;
    g_cloud_shadow.frames = g_dr.frames = 0;
}

/* ---- the port's rain in the air (~Rain Streaks) ----
   Four cylinders about the eye (2, 4.5, 10 and 22 m), their axis along the drops' way as the camera sees it (the fall
   at 4 to 9 m/s with the rain's strength, pushed by the wind, less the camera's own velocity), drawn after the scene's
   blended buckets with its depth tested (a nearer wall hides the farther drops) and added to the picture: on each, the
   sky's family program (GfxProgFeat.sky 4) lays thin streaks in columns, a drop's streak as long as its way in the eye's
   exposure (1/60 s), as thin as a drop or a pixel (its alpha shared over the pixel), as many as the rain's strength
   gives, lit by the scene's ambient and sun and a lightning's flash, faded by the scene's fog at the cylinder's
   distance. The game's drops (the TDF's Reaction=rain) are then not drawn. */

#define RAIN_SEG 64

static struct {
    int tried, ok;
    unsigned buf;
    uint16_t idx[RAIN_SEG * 6];
    float last_eye[3], cam_v[3];
    float last_ax[9], cam_w[3]; /* the eye's axes (right, up, back) at the last frame; its turn (rad/s, world) */
    double last_clock;
    int have_eye;
    uint64_t us;
    unsigned frames;
} g_rn;

int sky_rain_streaks_on(void) {
    return port_on(PORT_RAIN_STREAKS) && g_rn.ok >= 0;
}

/* The unit cylinder (radius 1, z -1..1) in the sky programs' layout. */
static unsigned rain_mesh(void) {
    static float v[RAIN_SEG * 2][9];
    int i;
    uint32_t white = 0xFFFFFFFFu;
    for (i = 0; i < RAIN_SEG; i++) {
        float a = 6.2831853f * (float)i / (float)RAIN_SEG;
        int k;
        for (k = 0; k < 2; k++) {
            float *q = v[i * 2 + k];
            memset(q, 0, 9 * sizeof(float));
            q[0] = cosf(a);
            q[1] = sinf(a);
            q[2] = k ? 1.0f : -1.0f;
            q[5] = 1.0f;
            memcpy(&q[6], &white, 4);
        }
        {
            int a0 = i * 2, a1 = i * 2 + 1, b0 = ((i + 1) % RAIN_SEG) * 2, b1 = b0 + 1;
            uint16_t *t = g_rn.idx + i * 6;
            t[0] = (uint16_t)a0, t[1] = (uint16_t)b0, t[2] = (uint16_t)b1;
            t[3] = (uint16_t)a0, t[4] = (uint16_t)b1, t[5] = (uint16_t)a1;
        }
    }
    {
        unsigned b = gfx_buf_new();
        if (b && !gfx_buf_data(b, GFX_VERTICES, sizeof(v), v, 0, "rain cylinder")) gfx_buf_free(&b);
        return b;
    }
}

/* The camera's velocity and turn from its places and axes on the scene's clock (fx_clock: a replay's time), smoothed
   over 0.047 s (0.3 of the way a frame at 60 frames a second, whatever the rate or the replay's speed); a cut (a jump
   over 150 m/s or a turn over 12 rad/s), a long frame: still; a pause or a step back: kept. The turn: the axes now
   against the last's, M = the sum of each axis now times its last = I + [w]x dt (a camera panning after a car sees the
   car's drops as still as the car). */
static void rain_camera_motion(const float eye[3], const float view[16]) {
    double clk = fx_clock(), dt = clk - g_rn.last_clock;
    float ax[9];
    int k;
    for (k = 0; k < 3; k++) {
        ax[k] = view[k * 4];
        ax[3 + k] = view[k * 4 + 1];
        ax[6 + k] = view[k * 4 + 2];
    }
    if (g_rn.have_eye && dt > 1e-4 && dt < 0.5) {
        float v[3], w[3], M[9], s2, w2, kk = 1.0f - expf(-(float)dt / 0.047f);
        int a, b;
        for (k = 0; k < 3; k++) v[k] = (float)((eye[k] - g_rn.last_eye[k]) / dt);
        for (a = 0; a < 3; a++)
            for (b = 0; b < 3; b++)
                M[a * 3 + b] = ax[a] * g_rn.last_ax[b] + ax[3 + a] * g_rn.last_ax[3 + b] + ax[6 + a] * g_rn.last_ax[6 + b];
        w[0] = (float)((double)(M[7] - M[5]) / (2.0 * dt));
        w[1] = (float)((double)(M[2] - M[6]) / (2.0 * dt));
        w[2] = (float)((double)(M[3] - M[1]) / (2.0 * dt));
        s2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
        w2 = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
        if (s2 > 150.0f * 150.0f || w2 > 12.0f * 12.0f) v[0] = v[1] = v[2] = w[0] = w[1] = w[2] = 0;
        for (k = 0; k < 3; k++) {
            g_rn.cam_v[k] += (v[k] - g_rn.cam_v[k]) * kk;
            g_rn.cam_w[k] += (w[k] - g_rn.cam_w[k]) * kk;
        }
    } else if (!(dt > 0)) {
        /* a pause or a step back: the motion kept */
    } else {
        g_rn.cam_v[0] = g_rn.cam_v[1] = g_rn.cam_v[2] = 0;
        g_rn.cam_w[0] = g_rn.cam_w[1] = g_rn.cam_w[2] = 0;
    }
    memcpy(g_rn.last_eye, eye, sizeof(g_rn.last_eye));
    memcpy(g_rn.last_ax, ax, sizeof(g_rn.last_ax));
    g_rn.last_clock = clk;
    g_rn.have_eye = 1;
}

/* A frame's rain (sky_rain_draw): the view and the scene's light and fog, the rain's strength, the drops' way seen
   from the camera (A) with two axes across it and their speed, the lamps that light them, the cylinders' layout. */
typedef struct RainFrame {
    const float *eye, *view, *ambient, *sun, *fog, *fog_color;
    int main_view;
    float rain, A[3], e1[3], e2[3], speed;
    LightsLamp lamps[GFX_LAMPS];
    int nl;
    GfxLayout layout;
} RainFrame;

/* ~Rain Splashes: the splashes about the eye, their veil and the cars' spray (also on a wet track without rain;
   splash.h). */
static void rain_splashes(const RainFrame *r) {
    SplashIn si;
    si.eye = r->eye;
    si.view = r->view;
    si.ambient = r->ambient;
    si.sun = r->sun;
    si.sun_dir = g_sky.sun.sun;
    si.fog = r->fog;
    si.fog_color = r->fog_color;
    si.wind = g_sky.wind;
    si.clock = fx_clock();
    si.flash = g_sky.flash;
    si.main_view = r->main_view;
    si.cabin = g_cabin;
    splash_draw(&si);
}

/* The drops' way seen from the camera: the fall (drizzle slower), a third of the clouds' wind, less the camera's; two
   axes across it. */
static void rain_way(RainFrame *r) {
    float vr[3], fall, len;
    int k;
    fall = 4.0f + 5.0f * sqrtf(r->rain);
    vr[0] = 0.3f * g_sky.wind[0] - g_rn.cam_v[0];
    vr[1] = -fall - g_rn.cam_v[1];
    vr[2] = 0.3f * g_sky.wind[1] - g_rn.cam_v[2];
    r->speed = sqrtf(vr[0] * vr[0] + vr[1] * vr[1] + vr[2] * vr[2]);
    for (k = 0; k < 3; k++) r->A[k] = vr[k] / r->speed;
    if (fabsf(r->A[1]) < 0.9f) {
        r->e1[0] = r->A[2], r->e1[1] = 0, r->e1[2] = -r->A[0];
    } else {
        r->e1[0] = 0, r->e1[1] = -r->A[2], r->e1[2] = r->A[1];
    }
    len = sqrtf(r->e1[0] * r->e1[0] + r->e1[1] * r->e1[1] + r->e1[2] * r->e1[2]);
    for (k = 0; k < 3; k++) r->e1[k] /= len;
    r->e2[0] = r->A[1] * r->e1[2] - r->A[2] * r->e1[1];
    r->e2[1] = r->A[2] * r->e1[0] - r->A[0] * r->e1[2];
    r->e2[2] = r->A[0] * r->e1[1] - r->A[1] * r->e1[0];
}

/* The program's parameters of the rain's cylinder j (radius R, half height H, f: the fog's fraction at it): the
   lamps' rows, the cylinder's axes, the drops' light, the clock, the drops' speed and streaks. */
static void rain_cylinder_params(GfxSkyParams *sp, const RainFrame *r, int j, float R, float H, float f) {
    int k;
    memset(sp, 0, sizeof(*sp));
    {
        /* With ~Beam Light each lamp lights the drops as the road (lights.c lights_drop_light, lk_drop: its intensity,
           its beam's profiles, the exposure, the drops' phase function). Before the choice (the projector as a lamp):
           the program's colour x reach^2 / d^2 far from them, 55 m a head lamp, 14 m a tail lamp from the
           projector's mirrored place, each lamp of a pair its reach x the share's square root. */
        float reach[GFX_LAMPS];
        for (k = 0; k < r->nl; k++) reach[k] = (r->lamps[k].head ? 55.0f : -14.0f) * (r->lamps[k].pair ? sqrtf(r->lamps[k].share) : 1.0f);
        lights_lamp_rows(sp, r->lamps, r->nl, r->eye, reach);
    }
    for (k = 0; k < 3; k++) {
        sp->v[17][k] = r->e1[k];
        sp->v[18][k] = r->e2[k];
        sp->v[19][k] = r->A[k];
    }
    sp->v[19][3] = (float)r->nl;
    /* With the beams in the air (~Beam In Air, lights.c) the mist's glow in the head lamps' beams is theirs: row 21
       leaves it out here (the streaks stay lit by the lamps). */
    sp->v[21][0] = lights_beam_light() && port_on(PORT_BEAM_IN_AIR) ? 1.0f : 0.0f;
    /* Row 0: the drops' light (the scene's ambient, a share of its sun, the lightning's flash); row 22: the cylinder
       (radius, half height), the clock, the rain's strength; row 23: the drops' speed, the layer, its share of the
       drops, the streak's length. */
    for (k = 0; k < 3; k++) {
        float c = r->ambient[k] * 0.9f + r->sun[k] * 0.25f + g_sky.flash * 0.6f;
        sp->v[0][k] = c * f + r->fog_color[k] * (1.0f - f) * 0.6f;
    }
    sp->v[0][3] = 0.55f * (0.35f + 0.65f * f);
    /* the fog's fraction at the cylinder (the lamps' light on the drops through it, as the beams') */
    sp->v[24][3] = f;
    sp->v[22][0] = R;
    sp->v[22][1] = H;
    sp->v[22][2] = (float)fmod(fx_clock(), 600.0);
    sp->v[22][3] = r->rain;
    /* ~Rain Shelter: the eye's place, for the streaks' points in the world */
    for (k = 0; k < 3; k++) sp->v[24][k] = r->eye[k];
    sp->v[23][0] = r->speed;
    sp->v[23][1] = (float)j;
    sp->v[23][2] = 0.35f + 0.65f * sqrtf(r->rain);
    sp->v[23][3] = fminf(fmaxf(r->speed / 60.0f, 0.08f), 2.5f);
}

/* The rain's cylinder j about the eye, its radius 2 to 22 m, three times as high, along the drops' way. 0 when its
   program cannot be bound. */
static int rain_cylinder_draw(const RainFrame *r, int j) {
    static const float k_r[4] = {2.0f, 4.5f, 10.0f, 22.0f};
    GfxSkyParams sp;
    float R = k_r[j], H = R * 3.0f, M[16], mv[16], f;
    int k;
    memset(M, 0, sizeof(M));
    for (k = 0; k < 3; k++) {
        M[k] = r->e1[k] * R;
        M[4 + k] = r->e2[k] * R;
        M[8 + k] = r->A[k] * H;
        M[12 + k] = r->eye[k];
    }
    M[15] = 1.0f;
    gfx_mat_mul(mv, r->view, M);
    f = fog_factor(r->fog, R);
    rain_cylinder_params(&sp, r, j, R, H, f);
    if (!shader_sky_kind_bind(4, &sp, sky_noise_tex())) return 0;
    shader_modelview(mv);
    gfx_bind_vertices(g_rn.buf);
    shader_sky_arrays(&r->layout);
    gfx_draw_indexed_client(g_rn.idx, RAIN_SEG * 6);
    return 1;
}

/* The port's rain (~Rain Streaks) after a view's blended buckets: the camera's motion (main view), the splashes, then
   the drops as streaks in four cylinders about the eye, added to the picture. */
void sky_rain_draw(const float eye[3], const float view[16], const float ambient[3], const float sun[3], const float fog[4], const float fog_color[3],
                   int main_view) {
    RainFrame r;
    uint64_t t0;
    int j;
    r.rain = weather_rain();
    if (!port_on(PORT_RAIN_STREAKS) || g_rn.ok < 0) return;
    if (main_view) rain_camera_motion(eye, view);
    r.eye = eye;
    r.view = view;
    r.ambient = ambient;
    r.sun = sun;
    r.fog = fog;
    r.fog_color = fog_color;
    r.main_view = main_view;
    rain_splashes(&r);
    if (r.rain < 0.005f) return;
    if (!g_rn.tried) {
        g_rn.tried = 1;
        g_rn.ok = shader_sky_kind_ready(4) && sky_noise_tex() && (g_rn.buf = rain_mesh()) != 0 ? 1 : -1;
        glview_log(g_rn.ok > 0 ? "sky: the port's rain ready (~Rain Streaks)" : "sky: no port's rain on this machine");
    }
    if (g_rn.ok <= 0) return;
    t0 = prof_now();
    /* ~Rain Shelter: the eye under a roof (the screen's drops then stop coming) */
    if (main_view) g_s_open = port_on(PORT_RAIN_SHELTER) ? water_open(eye[0], eye[1], eye[2]) : 1.0f;
    rain_way(&r);
    memset(&r.layout, 0, sizeof(r.layout));
    r.layout.stride = 36;
    r.layout.off[1] = 12;
    r.layout.off[2] = 24;
    r.layout.off[3] = 28;
    r.layout.present = 15u;
    gfx_depth_test(1);
    gfx_depth_write(0);
    gfx_depth_func(GFX_LEQUAL);
    gfx_cull(0);
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_ONE);
    /* ~Headlights In Rain: the lamps of the cars whose headlights are shown, the nearest first (lights.c), their places
       from the eye in the world (rows 1, 3 ..: place and reach, negative for a tail lamp; 2, 4 ..: direction and the
       cone's cosine; 32 + k: a pair's second lamp, w 1; 40 + k: a head lamp's light, its car's colour as on the ground,
       ~Beam Colour From The Mod); rows 17 to 19 the cylinder's axes. */
    r.nl = port_on(PORT_HEADLIGHTS_IN_RAIN) && main_view ? lights_lamps(eye, r.lamps, GFX_LAMPS) : 0;
    /* A closed car's cockpit: the nearest cylinder (2 m) would cross its cabin: left out (the rain only beyond its glass). */
    for (j = g_cabin && main_view ? 1 : 0; j < 4; j++)
        if (!rain_cylinder_draw(&r, j)) break;
    gfx_bind_vertices(0);
    shader_unbind();
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    g_rn.us += prof_now() - t0;
    g_rn.frames++;
}

/* ~Rain Splashes: the cars of the frame, on the scene's clock (splash.c). */
void sky_spray_car(const SplashCar *car) {
    splash_car(car, fx_clock());
}

void sky_camera_velocity(float v[3]) {
    memcpy(v, g_rn.cam_v, sizeof(g_rn.cam_v));
}

void sky_camera_turn(float w[3]) {
    memcpy(w, g_rn.cam_w, sizeof(g_rn.cam_w));
}

void sky_ground_wind(float w[2]) {
    w[0] = 0.3f * g_sky.wind[0];
    w[1] = 0.3f * g_sky.wind[1];
}

void sky_rain_prof_line(char *out, size_t cap) {
    char sp[1000];
    splash_prof_part(sp, sizeof(sp));
    snprintf(out, cap, "prof sky rain: the port's rain %s (%u frames drawn, %.3f ms a frame on the processor), camera %.1f m/s; %s",
             g_rn.ok > 0 ? "on" : "off", g_rn.frames, g_rn.frames ? (double)g_rn.us / 1000.0 / (double)g_rn.frames : 0.0,
             (double)sqrtf(g_rn.cam_v[0] * g_rn.cam_v[0] + g_rn.cam_v[1] * g_rn.cam_v[1] + g_rn.cam_v[2] * g_rn.cam_v[2]), sp);
    g_rn.us = 0;
    g_rn.frames = 0;
}

/* ---- the puddles (~Puddles: ~Standing Water's map; the port's design) ----
   Where the map's water (water.h) rises above the road's texture, a puddle. A fixed value noise on integer hashes (no
   table, no texture; 0.35 m and 0.13 m, not drawn from the session) moves its edge by up to 0.25 mm of depth either
   way, half the texture's depth: the relief places the water, the noise only roughens its rim. The programs read the
   same (platforms/pc/src/vulkan/vk_prog_glsl.c pd_noise, read by wt_at). */

#define PD_EDGE_MM 0.25f
#define PD_EDGE_M 0.35f

static float pd_cell(int32_t x, int32_t z, uint32_t k) {
    uint32_t h = ((uint32_t)x * 0x8DA6B343u) ^ ((uint32_t)z * 0xD8163841u) ^ (k * 0xCB1AB31Fu);
    h ^= h >> 13;
    h *= 0x5BD1E995u;
    h ^= h >> 15;
    return (float)(h >> 8) * (1.0f / 16777216.0f);
}

static float pd_noise(float x, float z, uint32_t k) {
    float fx = floorf(x), fz = floorf(z), u = x - fx, v = z - fz;
    int32_t ix = (int32_t)fx, iz = (int32_t)fz;
    u = u * u * (3.0f - 2.0f * u);
    v = v * v * (3.0f - 2.0f * v);
    return lerpf(lerpf(pd_cell(ix, iz, k), pd_cell(ix + 1, iz, k), u), lerpf(pd_cell(ix, iz + 1, k), pd_cell(ix + 1, iz + 1, k), u), v);
}

void sky_puddle_params(float prm[4]) {
    prm[0] = port_on(PORT_PUDDLES) && water_present() ? 1.0f : 0.0f;
    prm[1] = WATER_MTD_MM;
    prm[2] = PD_EDGE_MM;
    prm[3] = PD_EDGE_M;
}

float sky_puddle_at(float x, float z, const float prm[4]) {
    float d, qx, qz, n;
    if (!(prm[0] > 0.0f) || !(prm[3] > 0.0f)) return 0.0f;
    d = water_depth(x, z);
    if (!(d > 0.0f)) return 0.0f;
    qx = x / prm[3];
    qz = z / prm[3];
    n = pd_noise(qx, qz, 1u) * 0.6f + pd_noise(qx * 2.7f, qz * 2.7f, 2u) * 0.4f;
    return smoothstep(0.0f, 0.4f, d - prm[1] + prm[2] * (2.0f * n - 1.0f));
}
