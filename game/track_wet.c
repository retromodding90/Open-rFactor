/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's wet look (~Rain Car Shelter, ~Wet Reflections, ~Wet Mirror View): the cars' cover map, the copies
   of the screen and the wet ground's own view. */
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

/* ---- ~Rain Car Shelter (port.h; PORTING "Puddles, reflections, lamps in the rain and splashes (the port's own)") ----
   Not the game's: the rain on the cars is the port's wet look. Once a frame before the main view, while its programs
   read the wet look or the rain (the track wet or the rain falling): the cars' cover map, an orthographic depth map
   seen from straight above, about the main view's eye (the choice's reach each way, COVER_TEXEL a texel, its centre
   held to whole texels so that the covers' edges do not crawl as the eye moves; from the eye's height plus the reach
   down to as much below it), of every part each car of the main view draws there at its LOD (race.c; spin.c's cover
   pass: the blended parts, the glass, too, and a car seen from its cockpit with its outside body as well). Each texel
   holds the highest car surface over it: the main view's programs read it (sun_view_params), so that the rain stops
   under a car's own body. The rings: GFX_COVER_MAPS maps about the eye, the first the choice's reach at COVER_TEXEL,
   each next one COVER_RING times the reach and the texel of the one before, the same side (3,072 texels at 48 m): 48,
   192 and 768 m. A ring holds the cars that are not wholly in the map before it (a car across the edge is in both); a
   point reads the first map whose box holds it. The texel then grows with the distance as a car's size on the screen
   shrinks: at a ring's outer edge a texel is seen as at the first map's (3 cm at 48 m, 12.5 cm at 192 m, 50 cm at 768
   m: about 1.5 pixels of a 1,440-pixel picture under the game's 34 degrees), at its inner edge four times that. */
#define COVER_TEXEL 0.03125f
#define COVER_RING 4.0f
CarCover g_cover;

void track_car_cover_view(const float eye[3], const float target[3], const float *up, float w, float h) {
    float f[3], r[3], u[3];
    /* The lens and the range the main view's track_draw takes (track_set_lens, track_set_view_range: set for it
       already), its far plane times the detail's factor, its picture's aspect (a GPU test's half size keeps it). */
    float fov = g_lens_fov > 1.0f ? g_lens_fov : g_scene.fov_y;
    float far = (g_lens_far > 0.0f ? g_lens_far : g_scene.far_plane) * g_detail_f;
    if (!eye) {
        g_cover.vols = 0;
        return;
    }
    if (g_cover.vols >= 3) return;
    view_frame(eye, target, up, f, r, u);
    frustum_build(&g_cover.vol[g_cover.vols++], eye, f, r, u, fov, fmaxf(w, 8.0f) / fmaxf(h, 8.0f), far);
}

int track_car_cover_seen(const float c[3], float radius) {
    int v, i, k = g_cover.drawing - 1;
    if (k < 0 || g_cover.vols <= 0) return 1;
    /* The texels its surfaces fill: a point reads the texel it lies in (car_open), within one texel's diagonal of them. */
    radius += 1.5f * g_cover.texel[k];
    if (k > 0) {
        /* A ring: a car wholly in the map before it (its sphere in that map's box, a texel of it inside its edge) is read
           there; its points never read this one. */
        float in = g_cover.reach[k - 1] - g_cover.texel[k - 1];
        if (fabsf(c[0] - g_cover.cx[k - 1]) + radius <= in && fabsf(c[2] - g_cover.cz[k - 1]) + radius <= in &&
            c[1] + radius <= g_cover.top[k - 1] && c[1] - radius >= g_cover.top[k - 1] - 2.0f * g_cover.reach[k - 1]) {
            g_cover.cars_inner++;
            return 0;
        }
    }
    for (v = 0; v < g_cover.vols; v++) {
        const Frustum *fr = &g_cover.vol[v];
        /* The capsule from the sphere down without end (a point under a car, however low, is under its cover) against
           each side of the volume grown by the radius: along the vertical line through c, n.p + d >= 0 is a lower or an
           upper bound on the height; the line meets the volume where the bounds leave room, at most c's height. */
        float lo = -1e30f, hi = c[1];
        int out = 0;
        for (i = 0; i < 5 && !out; i++) {
            const float *n = fr->n[i];
            float a = n[0] * c[0] + n[2] * c[2] + fr->d[i] + radius * sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (n[1] > 1e-6f) lo = fmaxf(lo, -a / n[1]);
            else if (n[1] < -1e-6f) hi = fminf(hi, -a / n[1]);
            else if (a < 0.0f) out = 1;
        }
        /* (1 cm of slack for the rounding of large coordinates.) */
        if (!out && lo <= hi + 0.01f) {
            g_cover.cars_in[k]++;
            return 1;
        }
    }
    g_cover.cars_out++;
    return 0;
}

int track_car_cover_on(void) {
    if (!g_scene_loaded || g_cover.made[0] < 0 || port_value(PORT_RAIN_CAR_SHELTER) <= 0.0f) return 0;
    if (!port_on(PORT_WET_TRACK_LOOK) && !port_on(PORT_RAIN_STREAKS) && !port_on(PORT_RAIN_SPLASH_VEIL)) return 0;
    return weather_wet_on() > 0.01f || weather_rain() > 0.0f;
}

void track_car_cover(const float eye[3], TrackExtra cars, void *ctx) {
    float R0 = port_value(PORT_RAIN_CAR_SHELTER), P[16], m[16], saved_mv[16], saved_ffp[16], saved_eye[3];
    const float *saved_cur;
    Frustum saved_fr, fr;
    int saved_on = g_live_on, saved_mirror = g_in_mirror, side, k, maps = 0;
    unsigned saved_mask = g_track_run_mask;
    uint64_t t0 = prof_now();
    for (k = 0; k < GFX_COVER_MAPS; k++) g_cover.on[k] = 0;
    if (!cars || !track_car_cover_on()) return;
    R0 = R0 < 8.0f ? 8.0f : R0 > 128.0f ? 128.0f : R0;
    side = (int)(2.0f * R0 / COVER_TEXEL + 0.5f);
    /* Made, or made again (at another size, or after the device was lost and made again: the backend lets it go). */
    for (k = 0; k < GFX_COVER_MAPS; k++) {
        float R = R0 * powf(COVER_RING, (float)k), texel = COVER_TEXEL * powf(COVER_RING, (float)k);
        if (!gfx_car_cover_make(k, side)) {
            /* This machine has none (the Vita, the null renderer): never asked again; one that had it (a device being
               made again) is asked at the next frame. */
            if (g_cover.made[k] != side) g_cover.made[k] = -1;
            break;
        }
        if (g_cover.made[k] != side) {
            char line[200];
            g_cover.made[k] = side;
            snprintf(line, sizeof(line), "rain: the cars' cover map %d made, %d x %d (~Rain Car Shelter, %.0f m about the eye, %.3f m a texel)", k, side,
                     side, (double)R, (double)texel);
            glview_log(line);
        }
        g_cover.reach[k] = R;
        g_cover.texel[k] = texel;
        g_cover.cx[k] = floorf(eye[0] / texel + 0.5f) * texel;
        g_cover.cz[k] = floorf(eye[2] / texel + 0.5f) * texel;
        g_cover.top[k] = eye[1] + R;
        maps = k + 1;
    }
    if (!maps) return;
    /* What the main view's track_draw sets, kept and given back (as track_sun_shadows). */
    memcpy(saved_mv, g_view_mv, sizeof(saved_mv));
    memcpy(saved_ffp, g_ffp_view, sizeof(saved_ffp));
    memcpy(saved_eye, g_live_eye, sizeof(saved_eye));
    saved_cur = g_track_cur_mv;
    saved_fr = g_live_fr;
    g_in_mirror = 0;
    g_track_run_mask = g_session_mask & g_day_mask;
    memcpy(g_live_eye, eye, sizeof(g_live_eye));
    g_live_on = 1;
    shader_caster_pass(1);
    spin_caster_pass(2);
    for (k = 0; k < maps; k++) {
        float R = g_cover.reach[k];
        /* The camera at the top over the centre, looking down: x along the world's x, y along its -z, its depth the
           height under the top (0 to 2R). */
        memset(m, 0, sizeof(m));
        m[0] = 1.0f;
        m[9] = -1.0f;
        m[6] = 1.0f;
        m[12] = -g_cover.cx[k];
        m[13] = g_cover.cz[k];
        m[14] = -g_cover.top[k];
        m[15] = 1.0f;
        ortho_matrix(-R, R, -R, R, 0.0f, 2.0f * R, P);
        /* The box: its four sides and its floor. */
        memset(&fr, 0, sizeof(fr));
        fr.n[0][0] = 1.0f;
        fr.d[0] = -(g_cover.cx[k] - R);
        fr.n[1][0] = -1.0f;
        fr.d[1] = g_cover.cx[k] + R;
        fr.n[2][2] = 1.0f;
        fr.d[2] = -(g_cover.cz[k] - R);
        fr.n[3][2] = -1.0f;
        fr.d[3] = g_cover.cz[k] + R;
        fr.n[4][1] = 1.0f;
        fr.d[4] = -(g_cover.top[k] - 2.0f * R);
        g_live_fr = fr;
        memcpy(g_view_mv, m, sizeof(g_view_mv));
        memcpy(g_ffp_view, m, sizeof(g_ffp_view));
        g_track_cur_mv = g_view_mv;
        g_mv_serial++;
        gfx_car_cover_begin(k, P);
        gfx_basic_modelview(m);
        gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
        gfx_basic_lighting(0);
        gfx_depth_write(1);
        gfx_depth_func(GFX_LESS);
        gfx_blend(0);
        g_cover.drawing = k + 1;
        {
            unsigned was = g_cover.cars_in[k];
            cars(ctx);
            /* A ring with no car: not read (its map cleared, nothing over it). */
            g_cover.on[k] = k == 0 || g_cover.cars_in[k] != was;
        }
        g_cover.drawing = 0;
        shader_unbind();
        gfx_basic_alpha_test(0, 0.0f);
        gfx_cull(0);
        gfx_car_cover_end();
    }
    spin_caster_pass(0);
    shader_caster_pass(0);
    memcpy(g_view_mv, saved_mv, sizeof(g_view_mv));
    memcpy(g_ffp_view, saved_ffp, sizeof(g_ffp_view));
    memcpy(g_live_eye, saved_eye, sizeof(g_live_eye));
    g_track_cur_mv = saved_cur;
    g_mv_serial++;
    g_live_fr = saved_fr;
    g_live_on = saved_on;
    g_in_mirror = saved_mirror;
    g_track_run_mask = saved_mask;
    gfx_basic_modelview(g_ffp_view);
    gfx_basic_lighting(1);
    for (k = 0; k < maps; k++) g_cover.on[k] = g_cover.on[k] && gfx_car_cover_tex(k) != 0;
    g_cover.us += prof_now() - t0;
    g_cover.frames++;
}

/* ~Wet Reflections: the main view being drawn (its view and projection), and the last copies of the screen with the
   camera they were drawn from, the frame they were taken in, their place in the screen. */
ScreenHistory g_hist;

unsigned track_scene_copy(float x, float y, float w, float h, int want_copy) {
    int on = port_on(PORT_WET_REFLECTIONS) && port_on(PORT_WET_TRACK_LOOK) && g_hist.have &&
             (weather_wet_on() > 0.01f || weather_rain() > 0.0f || (port_on(PORT_PUDDLES) && water_any()));
    unsigned color, depth = 0;
    uint64_t t0;
    g_hist.have = 0;
    if (!on && !want_copy) return 0;
    t0 = prof_now();
    color = gfx_screen_copy();
    if (on && color) depth = gfx_screen_depth_copy();
    g_hist.now = color;
    g_hist.now_frame = gfx_frame_number();
    if (depth) {
        gfx_screen_size(&g_hist.sw, &g_hist.sh);
        memcpy(g_hist.pview, g_hist.view, sizeof(g_hist.pview));
        memcpy(g_hist.pproj, g_hist.proj, sizeof(g_hist.pproj));
        g_hist.color = color;
        g_hist.depth = depth;
        g_hist.frame = gfx_frame_number();
        g_hist.rview[0] = x / (float)g_hist.sw;
        g_hist.rview[1] = ((float)g_hist.sh - (y + h)) / (float)g_hist.sh;
        g_hist.rview[2] = w / (float)g_hist.sw;
        g_hist.rview[3] = h / (float)g_hist.sh;
        g_hist.copies++;
    }
    g_hist.us += prof_now() - t0;
    return color;
}

float track_view_depth(float d) {
    float z = -g_hist.proj[10] * d + g_hist.proj[14], w = d;
    if (!g_hist.proj[15] && w > 0.0f) {
        float n = z / w;
        return n < -1.0f ? 0.0f : n > 1.0f ? 1.0f : (n + 1.0f) * 0.5f;
    }
    return 0.0f;
}

unsigned track_scene_copy_now(void) {
    return g_hist.now_frame == gfx_frame_number() ? g_hist.now : 0;
}

/* ~Wet Mirror View: the plane's height, the ground the main view looks at: where its axis of sight meets the ground
   (steps of a quarter from 2 m, within 300 m) or the ground under the eye, the lower of the two (a camera on a bank
   over the track, a road rising ahead); fallback where neither answers. */
static float wet_view_plane(const float eye[3], const float target[3], float fallback) {
    float d[3], l, t, gy, nrm[3], at = 1e9f;
    const TrackTerrain *ter = 0;
    int k;
    for (k = 0; k < 3; k++) d[k] = target[k] - eye[k];
    l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l > 1e-4f && d[1] < -0.01f * l) {
        for (k = 0; k < 3; k++) d[k] /= l;
        for (t = 2.0f; t < 300.0f; t *= 1.25f) {
            float p[3];
            for (k = 0; k < 3; k++) p[k] = eye[k] + d[k] * t;
            if (track_surface_mt(p[0], p[2], eye[1] + 1.0f, &gy, nrm, &ter) && p[1] <= gy) {
                at = gy;
                break;
            }
        }
    }
    if (track_surface_mt(eye[0], eye[2], eye[1], &gy, nrm, &ter) && gy < at) at = gy;
    return at < 1e8f ? at : fallback;
}

int track_wet_view(const float eye[3], const float target[3], const float *up, float fov_y, float near_plane, float far_plane, float lod,
                   float fallback, float w, float h, TrackExtra cars, void *ctx) {
    float e2[3], t2[3], u2[3], fy, plane;
    int tw, th, zone;
    uint64_t t0;
    g_wv.on = 0;
    if (!g_scene_loaded || !port_on(PORT_WET_MIRROR_VIEW) || !port_on(PORT_WET_REFLECTIONS) || !port_on(PORT_WET_TRACK_LOOK)) return 0;
    if (!(weather_wet_on() > 0.01f || weather_rain() > 0.0f || (port_on(PORT_PUDDLES) && water_any()))) return 0;
    plane = wet_view_plane(eye, target, fallback);
    if (eye[1] - plane < 0.05f || w < 32.0f || h < 32.0f) return 0;
    t0 = prof_now();
    tw = (int)(w * WV_SCALE * WV_GUARD + 0.5f);
    th = (int)(h * WV_SCALE * WV_GUARD + 0.5f);
    if (tw > 2048 || th > 2048) {
        float k = 2048.0f / (float)(tw > th ? tw : th);
        tw = (int)((float)tw * k);
        th = (int)((float)th * k);
    }
    if (g_wv.t.w != tw || g_wv.t.h != th || !g_wv.t.tex) {
        glview_target_free(&g_wv.t);
        if (!glview_target_create(&g_wv.t, tw, th, GFX_TARGET_DEPTH | GFX_TARGET_WORLD)) {
            g_wv.fails++;
            return 0;
        }
    }
    /* the camera mirrored in the plane y = plane: its eye, its target and its up (the main view's frustum mirrored) */
    e2[0] = eye[0], e2[1] = 2.0f * plane - eye[1], e2[2] = eye[2];
    t2[0] = target[0], t2[1] = 2.0f * plane - target[1], t2[2] = target[2];
    if (up) u2[0] = up[0], u2[1] = -up[1], u2[2] = up[2];
    else u2[0] = 0.0f, u2[1] = -1.0f, u2[2] = 0.0f;
    fy = 2.0f * atanf(tanf(track_lens_fov(fov_y) * 0.5f * 3.14159265f / 180.0f) * WV_GUARD) * 180.0f / 3.14159265f;
    memcpy(g_wv.eye, eye, sizeof(g_wv.eye));
    g_wv.plane = plane;
    zone = gfx_gpu_zone(GFX_ZONE_REFLECTIONS);
    /* turned over sideways as the rear view's picture is: the rear view's pipelines (the same winding of the front faces
       on its target), made ahead at a load once the rear view has drawn the material (vk_prog.c, the keys known); the
       programs read it through its own projection, which holds the turn */
    glview_target_bind(&g_wv.t, 1);
    track_set_lens(fy, near_plane);
    track_set_view_range(far_plane, lod);
    /* the scenery's details at half their distances, as the rear view's (spec_perf: its LOD scale 0.5) */
    g_lod_mul *= 4.0f;
    track_set_camera_up(u2);
    g_wet_view = 1;
    track_draw(0, 0, (float)tw, (float)th, e2, t2, cars, ctx);
    g_wet_view = 0;
    g_wv.depth = gfx_target_depth_copy();
    g_wv.color = g_wv.t.tex;
    glview_target_bind(0, 0);
    gfx_gpu_zone(zone);
    g_wv.us += prof_now() - t0;
    if (!g_wv.depth) {
        g_wv.fails++;
        return 0;
    }
    g_wv.on = 1;
    g_wv.frame = gfx_frame_number();
    g_wv.views++;
    return 1;
}

void track_wet_view_take(unsigned *views, unsigned *fails, double *ms, float *plane) {
    *views = g_wv.views;
    *fails = g_wv.fails;
    *ms = (double)g_wv.us / 1000.0;
    *plane = g_wv.plane;
    g_wv.views = g_wv.fails = 0;
    g_wv.us = 0;
}

/* ~Wet Track Look's lines (track.h): what draws a material for the wet look (shaders.h shader_wet_kind). */
static const char *wet_kind_name(int k) {
    return k == 1 ? "the port's program, the wet look read" : k == 2 ? "the port's unlit program, no wet look" : k == 3 ? "a mod's own shader, no wet look"
                                                                                                         : "no program, no wet look";
}

/* A batch of the fixed scene the wet look may draw on (not the sky's, not a moving object's). */
static int wet_batch(const Batch *b) {
    return b->mat >= 0 && b->mat < g_mat_count && !b->dyn && !b->cloud && !b->sky_dome && !b->sky_follow && !b->given_up && !g_mats[b->mat].r.sky;
}

void track_wet_survey(char *out, size_t cap) {
    int *n, i, kinds[4] = {0, 0, 0, 0}, mats = 0, batches = 0, shown = 0;
    size_t len;
    out[0] = 0;
    if (!g_mat_wet || !g_mat_count) return;
    n = calloc((size_t)g_mat_count, sizeof(int));
    if (!n) return;
    for (i = 0; i < g_batch_count; i++) {
        const Batch *b = &g_batches[i];
        if (wet_batch(b) && g_mat_wet[b->mat].road) n[b->mat]++;
    }
    for (i = 0; i < g_mat_count; i++) {
        if (!n[i]) continue;
        mats++;
        batches += n[i];
        kinds[shader_wet_kind(&g_mats[i].r) & 3] += n[i];
    }
    snprintf(out, cap, "wet: the track's roads (the materials its TDF's paved and legal blocks name: the wet look takes them as asphalt whatever their colour) drawn by %d materials in %d batches: %d batches by the port's programs that read the wet look, %d by its unlit ones, %d by a mod's own shader, %d without a program",
             mats, batches, kinds[1], kinds[2], kinds[3], kinds[0]);
    /* the most drawn first, then those that do not read the wet look */
    for (;;) {
        int best = -1;
        for (i = 0; i < g_mat_count; i++) {
            if (n[i] > 0 && (best < 0 || n[i] > n[best] || (n[i] == n[best] && shader_wet_kind(&g_mats[i].r) != 1 && shader_wet_kind(&g_mats[best].r) == 1)))
                best = i;
        }
        if (best < 0) break;
        len = strlen(out);
        if (shown >= 8) {
            snprintf(out + len, cap > len ? cap - len : 0, "; and %d more", mats - shown);
            break;
        }
        snprintf(out + len, cap > len ? cap - len : 0, "%s %s (%s, %s, %d batches)", shown ? ";" : ":", g_mat_wet[best].name, g_mat_wet[best].shader,
                 wet_kind_name(shader_wet_kind(&g_mats[best].r)), n[best]);
        n[best] = -1;
        shown++;
    }
    free(n);
}

int track_wet_ground(float x, float y, float z, char *out, size_t cap) {
    int i, found[3], nf = 0, pass;
    size_t len;
    out[0] = 0;
    if (!g_mat_wet) return 0;
    /* the roads first, then any other material */
    for (pass = 0; pass < 2 && nf < 3; pass++) {
        for (i = 0; i < g_batch_count && nf < 3; i++) {
            const Batch *b = &g_batches[i];
            int k, seen = 0;
            if (!wet_batch(b) || (pass == 0) != (g_mat_wet[b->mat].road != 0)) continue;
            if (x < b->lo[0] || x > b->hi[0] || z < b->lo[2] || z > b->hi[2] || y < b->lo[1] - 0.5f || y > b->hi[1] + 0.5f) continue;
            for (k = 0; k < nf; k++) seen |= found[k] == b->mat;
            if (!seen) found[nf++] = b->mat;
        }
    }
    for (i = 0; i < nf; i++) {
        const TMatWet *w = &g_mat_wet[found[i]];
        len = strlen(out);
        snprintf(out + len, cap > len ? cap - len : 0, "%s%s (%s%s, %s)", i ? ", " : "", w->name, w->road ? "a road of the TDF, " : "", w->shader,
                 wet_kind_name(shader_wet_kind(&g_mats[found[i]].r)));
    }
    return nf;
}

void track_sun_prof_line(char *out, size_t cap) {
    double f = g_sun.frames ? 1000.0 * (double)g_sun.frames : 1.0;
    int k;
    size_t n;
    snprintf(out, cap, "prof sun shadows: %s, %u frames with cascades, processor %.3f ms a frame (the %d cascades' draws:", g_sun.made > 0 ? "on" : "off",
             g_sun.frames, (double)g_sun.us / f, GFX_SUN_CASCADES);
    for (k = 0; k < GFX_SUN_CASCADES; k++) {
        n = strlen(out);
        snprintf(out + n, cap > n ? cap - n : 0, " %.3f", (double)g_sun.us_k[k] / f);
        g_sun.us_k[k] = 0;
    }
    /* each map kept or drawn whole (why: the eye left its margin, the sun turned, its fixed lots changed, the moving
       casters covered a third of it, the start), the rectangles drawn again a kept frame and their share of the map */
    n = strlen(out);
    snprintf(out + n, cap > n ? cap - n : 0, "; kept / drawn whole (eye, sun, lots, moving, start), rectangles a kept frame (share):");
    for (k = 0; k < GFX_SUN_CASCADES; k++) {
        double side = g_sun.mside > 0 ? (double)g_sun.mside : 1.0;
        n = strlen(out);
        snprintf(out + n, cap > n ? cap - n : 0, " %u/%u (%u %u %u %u %u) %.1f (%.2f%%)", g_sk[k].kept, g_sk[k].drawn, g_sk[k].why[0], g_sk[k].why[1], g_sk[k].why[2],
                 g_sk[k].why[3], g_sk[k].why[4], g_sk[k].kept ? (double)g_sk[k].rects / g_sk[k].kept : 0.0,
                 g_sk[k].kept ? 100.0 * g_sk[k].rect_texels / ((double)g_sk[k].kept * side * side) : 0.0);
        g_sk[k].kept = g_sk[k].drawn = g_sk[k].rects = 0;
        g_sk[k].rect_texels = 0.0;
        memset(g_sk[k].why, 0, sizeof(g_sk[k].why));
    }
    n = strlen(out);
    snprintf(out + n, cap > n ? cap - n : 0,
             "); wet reflections' copies %u (%.3f ms each); the cars' cover maps %u frames (%.3f ms each; cars drawn %.1f %.1f %.1f a frame "
             "into the maps of %.0f, %.0f and %.0f m, %.1f left out of sight, %.1f left to the map before)",
             g_hist.copies, g_hist.copies ? (double)g_hist.us / 1000.0 / (double)g_hist.copies : 0.0, g_cover.frames,
             g_cover.frames ? (double)g_cover.us / 1000.0 / (double)g_cover.frames : 0.0,
             g_cover.frames ? (double)g_cover.cars_in[0] / (double)g_cover.frames : 0.0,
             g_cover.frames ? (double)g_cover.cars_in[1] / (double)g_cover.frames : 0.0,
             g_cover.frames ? (double)g_cover.cars_in[2] / (double)g_cover.frames : 0.0, (double)g_cover.reach[0], (double)g_cover.reach[1],
             (double)g_cover.reach[2], g_cover.frames ? (double)g_cover.cars_out / (double)g_cover.frames : 0.0,
             g_cover.frames ? (double)g_cover.cars_inner / (double)g_cover.frames : 0.0);
    g_sun.us = 0;
    g_sun.frames = 0;
    g_hist.us = 0;
    g_hist.copies = 0;
    g_cover.us = 0;
    g_cover.frames = 0;
    memset(g_cover.cars_in, 0, sizeof(g_cover.cars_in));
    g_cover.cars_out = g_cover.cars_inner = 0;
}
