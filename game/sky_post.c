/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The sky's effects over the world's picture (docs/PORTING.md "The sky's effects (port choices)"): the lens's ghosts
   and glare, the picture's colour and the frame's pass. */

#include "sky.h"

#include "glview.h"
#include "grade.h"
#include "lights.h"
#include "prof.h"
#include "scalar.h"
#include "sky_internal.h"
#include "track.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- the sky's effects over the world's picture (docs/PORTING.md "The sky's effects (port choices)") ----
   What the backend's pass of the world adds to it (gfx.h GfxPost; the PC's vk_post.c and vk_tone.c), each from the sky
   and the weather of the moment.

   The lens of ~Lens Flare, declared (an onboard camera's): a protective window (N-BK7, flat, 2 mm), 8 mm of air, a
   biconvex singlet (N-BK7, radii 31 mm, 4 mm thick: f about 30.6 mm) with the stop at its front (f/4), the four faces
   of both with a broadband anti-reflection coating (the quarter-half-quarter of three layers at 550 nm: Al2O3 1.63 on
   the glass, a half wave of ZrO2 2.10, MgF2 1.38 to the air; Lockhart and King 1947, H. A. Macleod, "Thin-Film
   Optical Filters": its reflectance by the layers' characteristic matrices, 0.04 to 0.2 % across the visible), and the
   sensor's cover glass (uncoated: Fresnel's 4 %). Each ghost is light reflected twice, at a later face j and back at
   an earlier face i (M. B. Hullin et al., "Physically-Based Real-Time Lens Flare Rendering", SIGGRAPH 2011; S. Lee
   and E. Eisemann, "Practical Real-Time Lens-Flare Rendering", EGSR 2013): its path's paraxial matrix (the unfolded
   system: a refraction (n2 - n1) / R the same both ways, a mirror -2 n / R, a transfer d / n) gives its centre on the
   line from the picture's axis to the sun (the chief ray's image against the sun's, m) and its radius (the stop's edge
   imaged, rho = |A| a / f radians); its light is R_i R_j of the sun's irradiance into the lens spread over that disc
   (a radiance R_i R_j / (pi max(rho, alpha)^2) times it; the sun's disc of angular radius alpha), at three wavelengths
   (610, 550, 465 nm: N-BK7's index by Schott's Sellmeier coefficients). The ghosts take their share of the sun seen,
   never more: a coated lens's ghosts are faint, the sensor's own reflection (the mirror image of the sun through the
   flat window, m = -1) the brightest. */
#define LENS_FACES 5
static double nbk7(double um) {
    double l2 = um * um;
    return sqrt(1.0 + 1.03961212 * l2 / (l2 - 0.00600069867) + 0.231792344 * l2 / (l2 - 0.0200179144) + 1.01046945 * l2 / (l2 - 103.560653));
}

/* The reflectance at normal incidence, at um, of the lens's coating on glass of index ng (the same from either side):
   its layers from the air inward, each its index and its optical thickness in quarter waves of 550 nm; the product of
   their characteristic matrices [[cos d, i sin d / n], [i n sin d, cos d]] keeps a real diagonal and an imaginary
   off-diagonal (held as a, b, c, e: [[a, i b], [i c, e]]); then B = a + i b ng, C = i c + e ng, r = (B - C) / (B + C). */
static double coat_r(double um, double ng) {
    static const double nl[3] = {1.38, 2.10, 1.63}, ql[3] = {1.0, 2.0, 1.0};
    double a = 1.0, b = 0.0, c = 0.0, e = 1.0, re, im, rd, id;
    int k;
    for (k = 0; k < 3; k++) {
        double dl = 3.14159265358979 * 0.5 * ql[k] * 0.55 / um, cs = cos(dl), sn = sin(dl);
        double a2 = a * cs - b * nl[k] * sn, b2 = a * sn / nl[k] + b * cs, c2 = c * cs + e * nl[k] * sn, e2 = -c * sn / nl[k] + e * cs;
        a = a2;
        b = b2;
        c = c2;
        e = e2;
    }
    re = a - e * ng;
    im = b * ng - c;
    rd = a + e * ng;
    id = b * ng + c;
    return (re * re + im * im) / (rd * rd + id * id);
}

/* m = T(d) m, m = P(phi) m (a 2 x 2 ray matrix A B C D on y, n u) */
static void ray_t(double m[4], double d) {
    m[0] += d * m[2];
    m[1] += d * m[3];
}

static void ray_p(double m[4], double phi) {
    m[2] -= phi * m[0];
    m[3] -= phi * m[1];
}

static void lens_ghosts(void) {
    static const double um[3] = {0.610, 0.550, 0.465};
    const double a = 3.75, flat = 0.0;
    int c, i, j, k, n = 0;
    for (c = 0; c < 3; c++) {
        double ng = nbk7(um[c]), R[4] = {flat, flat, 31.0, -31.0}, n1[4] = {1.0, ng, 1.0, ng}, n2[4] = {ng, 1.0, ng, 1.0}, d[4] = {2.0, 8.0, 4.0, 0.0};
        double rf[LENS_FACES], m[4] = {1, 0, 0, 1}, f, lst = 2.0 / ng + 8.0;
        for (k = 0; k < 4; k++) rf[k] = coat_r(um[c], ng);
        rf[4] = (ng - 1.0) * (ng - 1.0) / ((ng + 1.0) * (ng + 1.0));
        /* the main image: the back focal distance that focuses the parallel light, the focal length */
        for (k = 0; k < 4; k++) {
            ray_p(m, R[k] != 0.0 ? (n2[k] - n1[k]) / R[k] : 0.0);
            if (k < 3) ray_t(m, d[k] / n2[k]);
        }
        d[3] = -m[0] / m[2];
        ray_t(m, d[3]);
        f = m[1];
        for (i = 0; i < LENS_FACES; i++)
            for (j = i + 1; j < LENS_FACES; j++) {
                double g[4] = {1, 0, 0, 1}, rho, share;
                for (k = 0; k < j; k++) {
                    ray_p(g, R[k] != 0.0 ? (n2[k] - n1[k]) / R[k] : 0.0);
                    ray_t(g, d[k] / n2[k]);
                }
                if (j < 4 && R[j] != 0.0) ray_p(g, -2.0 * n1[j] / R[j]);
                for (k = j - 1; k > i; k--) {
                    ray_t(g, d[k] / n2[k]);
                    ray_p(g, R[k] != 0.0 ? (n2[k] - n1[k]) / R[k] : 0.0);
                }
                ray_t(g, d[i] / n2[i]);
                if (R[i] != 0.0) ray_p(g, 2.0 * n2[i] / R[i]);
                ray_t(g, d[i] / n2[i]);
                for (k = i + 1; k < 4; k++) {
                    ray_p(g, R[k] != 0.0 ? (n2[k] - n1[k]) / R[k] : 0.0);
                    ray_t(g, d[k] / n2[k]);
                }
                rho = fabs(g[0]) * a / f;
                share = rf[i] * rf[j] / (3.14159265358979 * fmax(rho, SUN_RADIUS) * fmax(rho, SUN_RADIUS));
                /* A ghost the brightest sun (E = pi) leaves under 2^-12 (a quarter of the 8-bit screen's first step at the
                   exposure's highest, four times) is not drawn: it cannot show. */
                if (n >= GFX_POST_GHOSTS || share * 3.14159265358979 < 1.0 / 4096.0) continue;
                g_post.ghost[n][0] = (float)((g[1] - g[0] * lst) / f);
                g_post.ghost[n][1] = (float)rho;
                g_post.ghost[n][2] = (float)share;
                g_post.ghost[n][3] = (float)c;
                n++;
            }
    }
    g_post.ghosts = n;
}

/* The lens's glare (its veiling glare): light scattered by the glass's faces and the barrel, spread about the sun by
   a glare spread function (E.-V. Talvala et al., "Veiling Glare in High Dynamic Range Imaging", SIGGRAPH 2007: the
   glare a small bright spot makes, by its distance): A / (theta^2 + theta0^2), the classic law of the scattered light's
   fall (1 / theta^2: Stiles and Holladay, the CIE's disability glare, 1 to 30 degrees), its core the sun's own disc
   (theta0 its angular radius), bounded at 30 degrees (the law's range; (1 - (theta / bound)^2)^2 to 0 there), carrying
   1.5 % of the sun's irradiance into the lens (a coated lens's veiling glare index, ISO 9358: 1 to 2 %): A from that
   share, integrated over the disc (u = theta^2: pi A J, J = [c^2 ln(c / u0) - 2 c (c - u0) + (c^2 - u0^2) / 2] / U^2,
   U the bound squared, u0 = theta0^2, c = U + u0). Only the sun seen brings it: nothing comes from the rest of the
   picture, never a veil over all of it. A later bloom that spreads every bright pixel would draw a halo about the sun's
   disc too: it then takes this glare's place (A 0), the ghosts staying the lens's (docs/PORTING.md "The lens flare
   redone"). */
#define LENS_GLARE_SHARE 0.015
#define LENS_GLARE_BOUND 0.5235988 /* 30 degrees */
#define LENS_HOOD 0.1745329f       /* 10 degrees: how far out of the picture the hood lets the sun's light in */
#define LENS_VIS_TAU 0.12f         /* the sun's seen share smoothed over 0.12 s: no flicker behind a fence or leaves */
static void lens_glare(float out[3]) {
    double u0 = (double)SUN_RADIUS * SUN_RADIUS, U = LENS_GLARE_BOUND * LENS_GLARE_BOUND, c = U + u0;
    double J = (c * c * log(c / u0) - 2.0 * c * (c - u0) + 0.5 * (c * c - u0 * u0)) / (U * U);
    out[0] = (float)(LENS_GLARE_SHARE / (3.14159265358979 * J));
    out[1] = (float)u0;
    out[2] = (float)LENS_GLARE_BOUND;
}

/* A value of the game's picture to light: sRGB's curve, as the effects' pass reads the picture (vk_post.c pp_dec). The
   game shades in those values, clamped (shaders.c: the texture times saturate(ambient + diffuse x cos)): a white card
   under a light reads min(light, 1) there. */
static float pic_lin(float s) {
    s = s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
    return s <= 0.04045f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f);
}

/* CIECAM02's luminance-level adaptation factor F_L of an adapting luminance (cd/m2). */
static float cam_fl(float la) {
    float k = 1.0f / (5.0f * la + 1.0f), k4 = k * k * k * k;
    return 0.2f * k4 * (5.0f * la) + 0.1f * (1.0f - k4) * (1.0f - k4) * cbrtf(5.0f * la);
}

/* linear Rec. 709 to CAT02's cones (CIE 159:2004's M_CAT02 after the sRGB primaries' matrix to XYZ, D65) */
static void cat02(const float rgb[3], float lms[3]) {
    lms[0] = 0.3904725f * rgb[0] + 0.5499044f * rgb[1] + 0.0089016f * rgb[2];
    lms[1] = 0.0709259f * rgb[0] + 0.9631074f * rgb[1] + 0.0013581f * rgb[2];
    lms[2] = 0.0231427f * rgb[0] + 0.1280122f * rgb[1] + 0.9360519f * rgb[2];
}

/* The scene's lights in the picture's scale (sky_post_frame): the ambient, the clear sun, a white card under the
   ambient alone, facing the sun, on level ground (the scene's white), an 18 % grey card there (its sRGB value 0.4614
   times the light: the game's shading), and a white card facing the clear sun (the most the natural light gives a
   surface: the clouds' map may let the sun through whole where the camera's share is low). */
typedef struct PostLights {
    float amb[3], sun[3], white[3], grey[3], white_sun[3];
} PostLights;

/* The pictures, the centre (the last drawn) first: each one's rectangle, its projection's terms, its eye's axes in the
   world (e2w) and in the centre camera's (e2c). eye: the cameras' place, vc: the centre camera's view. 0 when a
   picture has no camera. */
static int post_views(GfxPost *p, int views, const float *rect, float eye[3], float vc[16]) {
    float view[16], proj[16];
    int k, i, j;
    for (k = 0; k < views; k++) {
        int src = k == 0 ? views - 1 : k - 1;
        if (!lights_view_camera(views, src, eye, view, proj)) return 0;
        if (k == 0) memcpy(vc, view, 16 * sizeof(float));
        memcpy(p->rect[k], rect + src * 4, sizeof(p->rect[k]));
        p->proj[k][0] = proj[0];
        p->proj[k][1] = proj[5];
        p->proj[k][2] = proj[8];
        p->proj[k][3] = proj[9];
        p->proj[k][4] = proj[10];
        p->proj[k][5] = proj[14];
        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++) {
                p->e2w[k][i * 3 + j] = view[4 * i + j];
                p->e2c[k][i * 3 + j] = vc[i] * view[j] + vc[4 + i] * view[4 + j] + vc[8 + i] * view[8 + j];
            }
    }
    return 1;
}

/* The scene's lights (PostLights) under the sun at height h, share of it reaching the camera. */
static void post_lights(PostLights *l, float h, float share) {
    int k;
    for (k = 0; k < 3; k++) {
        float w = g_sky.amb_now[k] + g_sky.sun_clear[k] * fmaxf(h, 0.0f) * share;
        l->amb[k] = pic_lin(g_sky.amb_now[k]);
        l->sun[k] = pic_lin(g_sky.sun_clear[k]);
        l->white[k] = pic_lin(w);
        l->grey[k] = pic_lin(0.4614f * fminf(w, 1.0f));
        l->white_sun[k] = pic_lin(g_sky.amb_now[k] + g_sky.sun_clear[k]);
    }
}

/* The air: sky.c's (the haze of the frame's row 18), its light in the scene's scale: the sun's irradiance pi x its
   colour (a white card facing it reads its colour), the sky's radiance its ambient (a white card under a uniform sky
   reads the sky's radiance), the ground's under it (half of the sphere about, Lambertian 0.15). eye: the cameras'
   place. */
static void post_air(GfxPost *p, const float eye[3], const PostLights *l, float share) {
    float hz = g_sky.haze_row > 0.0f ? g_sky.haze_row : 1.0f;
    CloudShape cs;
    int k;
    p->eye_h = eye[1] - g_sky.ground;
    memcpy(p->sun, g_sky.sun.sun, sizeof(p->sun));
    for (k = 0; k < 3; k++) {
        p->sun_air[k] = 3.14159265f * l->sun[k];
        p->sky_air[k] = 0.5f * l->amb[k] + 0.5f * MS_ALBEDO * l->white[k];
        p->beta_r[k] = k_br[k];
    }
    p->sun_seen = share;
    cloud_shape(&cs);
    p->beta_m = k_bm * hz;
    p->ext_m = k_em * hz;
    p->h_r = 8000.0f;
    p->h_m = 1200.0f;
    p->g = 0.76f;
    p->cloud_base = cs.cov > 0.01f ? cs.base : 1e9f;
    p->reach = 0.5f * CLOUD_SPAN;
    p->aerial = g_sky.aerial > 1.0f ? g_sky.aerial : 40000.0f;
}

/* The lens's ghosts and glare, said in the log. */
static void lens_say(void) {
    char line[512];
    float gl[3];
    size_t n;
    int k;
    lens_glare(gl);
    n = (size_t)snprintf(line, sizeof(line), "sky: the lens (~Lens Flare): %d ghosts of 30 drawn, the glare A %.3g about the sun to %.0f deg; "
                         "the green ghosts (m/rho/radiance per irradiance):", g_post.ghosts, (double)gl[0], (double)gl[2] * 57.29578);
    for (k = 0; k < g_post.ghosts && n < sizeof(line); k++)
        if (g_post.ghost[k][3] == 1.0f)
            n += (size_t)snprintf(line + n, sizeof(line) - n, " %.3f/%.4f/%.3g", (double)g_post.ghost[k][0], (double)g_post.ghost[k][1],
                                  (double)g_post.ghost[k][2]);
    glview_log(line);
}

/* The sun's angle out of the centre picture (0 within it), e its direction in the centre camera's axes, in front of
   it: along each axis, its tangent's angle past the frustum's edge (the projection's P0 P8, P5 P9: ndc = P0 x / -z -
   P8); its place in the picture (sun_ndc) too. */
static float sun_out_of_picture(GfxPost *p, const float e[3]) {
    float tx = e[0] / -e[2], ty = e[1] / -e[2], dx, dy;
    float x0 = atanf((p->proj[0][2] - 1.0f) / p->proj[0][0]), x1 = atanf((p->proj[0][2] + 1.0f) / p->proj[0][0]);
    float y0 = atanf((p->proj[0][3] - 1.0f) / p->proj[0][1]), y1 = atanf((p->proj[0][3] + 1.0f) / p->proj[0][1]);
    dx = fmaxf(fmaxf(atanf(tx) - x1, x0 - atanf(tx)), 0.0f);
    dy = fmaxf(fmaxf(atanf(ty) - y1, y0 - atanf(ty)), 0.0f);
    p->sun_ndc[0] = (p->proj[0][0] * e[0] + p->proj[0][2] * e[2]) / -e[2];
    p->sun_ndc[1] = (p->proj[0][1] * e[1] + p->proj[0][3] * e[2]) / -e[2];
    return sqrtf(dx * dx + dy * dy);
}

/* The lens: the sun in the centre picture (vc: its camera's view), its light into the lens through the clouds (the
   camera's march) and the hood, the lens's glare about it and its ghosts (lens_ghosts, lens_glare); the sun's place for
   ~Grade Sun too (the share of its disc seen: vk_post.c's measure) and ~Bloom (its disc's light). */
static void post_lens(GfxPost *p, const float vc[16], const PostLights *l) {
    float e[3], el, out = 1.0f, hood;
    int k;
    if (g_post.flare && !g_post.ghosts) {
        lens_ghosts();
        if (!g_post.said) {
            lens_say();
            g_post.said = 1;
        }
    }
    for (k = 0; k < 3; k++) e[k] = vc[k] * p->sun[0] + vc[4 + k] * p->sun[1] + vc[8 + k] * p->sun[2];
    el = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
    if (el > 1e-6f)
        for (k = 0; k < 3; k++) p->sun_eye[k] = e[k] / el;
    if (e[2] < -1e-3f) out = sun_out_of_picture(p, e);
    /* The hood: the camera's housing, cut to the field, lets the sun's light reach the front glass up to LENS_HOOD out
       of the picture, less and less (a light just out of the field still flares a lens: Unity's "Allow Off Screen" for
       the same reason); behind the camera none. */
    hood = 1.0f - smoothstep(0.0f, LENS_HOOD, out);
    p->sun_on = hood > 0.0f && e[2] < -1e-3f ? 1.0f : 0.0f;
    p->sun_rad = SUN_RADIUS;
    /* the irradiance into the lens (a card facing the sun reads the scene's sun: pi x it), through the clouds as the
       scene's light takes it (the camera's march and the deck's cover: share_cam), the hood's share; the night's sun
       under the horizon gives none (its colour fades there) */
    for (k = 0; k < 3; k++) p->sun_lens[k] = 3.14159265f * l->sun[k] * g_sky.share_cam * hood;
    p->vis_tau = LENS_VIS_TAU;
    if (g_post.flare) {
        lens_glare(p->glare);
        /* ~Bloom draws the eye's scattered light about the sun: the lens's glare left out, never counted twice */
        if (g_post.bloom) p->glare[0] = 0.0f;
        p->ghosts = g_post.ghosts;
        memcpy(p->ghost, g_post.ghost, sizeof(p->ghost));
    }
}

void sky_post_test_frame(float dt) {
    g_post.test_dt = dt;
}

void sky_post_test_log(float every) {
    g_post.test_log = every > 0.0f ? every : 0.0f;
}

/* The exposure: the scene's 18 % grey card under its light (the ambient and the sun on level ground), the game's law
   of adaptation (lights.c: the picture as the light's power 1 - a), the pupil's range (2 to 8 mm: two stops, only to
   brighten; the exposure never under 0, the game's picture: docs/PORTING.md "The exposure that only brightens") and
   its times (it closes in about 1 s, opens in about 5 s: time constants of a third of those), the measure's bound (a
   white card facing the clear sun under the scene's ambient: what passes it is a light, not a surface), the frame's
   time. Returns the scene's light (lux). */
static float post_exposure(GfxPost *p, const PostLights *l) {
    float adapt = 0.0f, lux = lights_scene_lux(&adapt), dl[8];
    uint64_t now;
    sky_dir_light_info(dl);
    p->expo_target = log2f(fmaxf(light_luminance(l->grey), 1e-7f));
    p->expo_k = adapt;
    p->expo_range = 2.0f;
    p->expo_bright = 1.0f / 3.0f;
    p->expo_dark = 5.0f / 3.0f;
    /* (with ~Directional Light a face turned to the sun may pass the game's white: the larger of the two) */
    p->expo_white = fmaxf(light_luminance(l->white_sun), dl[7]);
    p->expo_log = g_post.test_log;
    now = prof_now();
    p->dt = g_post.t_prev && now > g_post.t_prev ? (float)((double)(now - g_post.t_prev) * 1e-6) : 0.0f;
    if (p->dt > 1.0f) p->dt = 0.0f;
    if (g_post.test_dt > 0.0f) p->dt = g_post.test_dt;
    g_post.t_prev = now;
    return lux;
}

/* The grade's white: CAT02 from the scene's white to the clear noon's (the GDB's full day: its ambient and its sun at
   the zenith), by CIECAM02's degree of adaptation D at the adapting luminance L_A = 20 % of the white's (E / pi), times
   the cones' share of the eye's response (CIE 191:2010's mesopic coefficient m for an S/P ratio of 1: 0.767 + 0.3334
   log10 L_A, 0 at 0.005 cd/m2, 1 at 5: the night's blue is the rods', not a light the cones adapt to); on the surfaces
   only (vk_post.c: the sky is a light); the colourfulness as F_L^(1/4) against the clear noon's (the Hunt effect), L_A
   at least 0.4 cd/m2 (the cones'). With ~Grade Light Colour its degree is the weather mod's (grade.c grade_light: at
   most about 0.12, none at night or in the rain), the sun's colour in the scene's white around its luminance only as
   the sun is low (5 to 20 degrees, in the game's values as the game adds its lights), the white aimed at warmed under
   an overcast sky. h: the sun's height, lux: the scene's light, share: the sun's share at the camera. */
static void post_white_balance(GfxPost *p, float h, float lux, float share, const PostLights *l) {
    float da[3], ds[3], wr[3], lw[3], lr[3], la = 0.2f * lux / 3.14159265f, ld = 0.2f * lights_day_lux() / 3.14159265f, D, yw, yr;
    int k;
    track_tod_colours(2, da, ds);
    for (k = 0; k < 3; k++) wr[k] = pic_lin(da[k] + ds[k]);
    if (g_post.glight) {
        float sc, warm, ys = light_luminance(g_sky.sun_clear), wd[3];
        D = grade_light(&p->gin, &sc, &warm);
        for (k = 0; k < 3; k++) wd[k] = pic_lin(g_sky.amb_now[k] + (ys + sc * (g_sky.sun_clear[k] - ys)) * fmaxf(h, 0.0f) * share);
        cat02(wd, lw);
        yw = light_luminance(wd);
        wr[0] *= 1.0f + warm;
        wr[2] *= 1.0f - warm;
    } else {
        D = 1.0f - (1.0f / 3.6f) * expf((-la - 42.0f) / 92.0f);
        D *= fminf(fmaxf(0.767f + 0.3334f * log10f(fmaxf(la, 1e-6f)), 0.0f), 1.0f);
        cat02(l->white, lw);
        yw = light_luminance(l->white);
    }
    cat02(wr, lr);
    yr = light_luminance(wr);
    if (yw > 1e-9f && yr > 1e-9f)
        for (k = 0; k < 3; k++) p->cat[k] = lw[k] > 1e-12f ? D * lr[k] * (yw / yr) / lw[k] + 1.0f - D : 1.0f;
    p->chroma = fminf(powf(cam_fl(fmaxf(la, 0.4f)) / cam_fl(ld), 0.25f), 1.0f);
    if (g_post.glight && !g_post.said_light) {
        char line[256];
        g_post.said_light = 1;
        snprintf(line, sizeof(line), "sky: ~Grade Light Colour: the degree of adaptation %.4f (the sun at %.1f deg, rain %.2f), CAT02's gains %.4f %.4f %.4f",
                 (double)D, (double)p->gin.h, (double)p->gin.rain, (double)p->cat[0], (double)p->cat[1], (double)p->cat[2]);
        glview_log(line);
    }
}

/* The colour grading of the frame (grade.c grade_frame), its index said once in the log. */
static void post_grading(GfxPost *p, int inside) {
    grade_frame(&p->gr, &p->gin, g_post.gcurve, g_post.gsat, g_post.gsun, g_post.bloom, g_post.glare, p->grade ? p->chroma : 1.0f, p->dt);
    if (!g_post.said_grade) {
        char line[512];
        g_post.said_grade = 1;
        snprintf(line, sizeof(line), "sky: the colour grading's index X = 0.03 (L_day / L_A)^%.4f (the sun 10 deg under the horizon: 0.25); now the sun at "
                   "%.1f deg, X %.4f, A %.2f N %.2f J %.2f V %.2f S %.2f L %.2f T %.2f, cover %.2f, rain %.2f, sun hidden %.2f, inside %d",
                   (double)grade_index_power(), (double)p->gin.h, (double)p->gin.x, (double)p->gin.w[GRADE_A], (double)p->gin.w[GRADE_N],
                   (double)p->gin.w[GRADE_J], (double)p->gin.w[GRADE_V], (double)p->gin.w[GRADE_S], (double)p->gin.w[GRADE_L],
                   (double)p->gin.w[GRADE_T], (double)p->gin.cover, (double)p->gin.rain, (double)p->gin.shade, inside);
        glview_log(line);
    }
}

/* The frame's pass of the sky's effects over the world's picture (gfx.h GfxPost): the pictures, the air, the lens,
   the exposure and the colour's grade. views: the pictures (rect: each one's rectangle), inside: the camera in the car. */
/* 1 when one of the effects is on (post_ask) and the dynamic sky gives its light. */
static int post_any(void) {
    post_ask();
    if (!(g_post.haze || g_post.flare || g_post.expo || g_post.grade || g_post.gcurve || g_post.gsat || g_post.gsun ||
          g_post.bloom || g_post.glare))
        return 0;
    return g_sky.dome && g_sky.light;
}

void sky_post_prepare(void) {
    GfxPost p;
    if (!post_any()) return;
    memset(&p, 0, sizeof(p));
    p.haze = g_post.haze;
    p.flare = g_post.flare;
    p.expo = g_post.expo;
    p.grade = g_post.grade;
    p.gr.bloom = g_post.bloom;
    p.gr.glare = g_post.glare;
    gfx_post_prepare(&p);
}

void sky_post_frame(int views, const float *rect, int inside) {
    GfxPost p;
    PostLights l;
    float eye[3], vc[16], h, share, lux;
    if (!post_any() || !g_sky.sun.ok || views <= 0 || views > GFX_POST_VIEWS || !rect) return;
    memset(&p, 0, sizeof(p));
    if (!post_views(&p, views, rect, eye, vc)) return;
    p.views = views;
    p.haze = g_post.haze;
    p.shafts = g_post.shafts;
    p.flare = g_post.flare;
    p.expo = g_post.expo;
    p.grade = g_post.grade;
    h = g_sky.sun.sun[1];
    share = g_sky.share_cam;
    post_lights(&l, h, share);
    post_air(&p, eye, &l, share);
    if (g_post.flare || g_post.gsun || g_post.bloom || g_post.glare) post_lens(&p, vc, &l);
    lux = post_exposure(&p, &l);
    {
        /* the colour grading's inputs (grade.c: the sun's ramps, the scene's light index and its weights, the clouds'
           cover, the rain, the sun's share hidden at the camera, the camera in the car) */
        CloudShape cs;
        cloud_shape(&cs);
        grade_inputs(&p.gin, h, lux, cs.cov, g_sky.rain, share, inside);
    }
    p.cat[0] = p.cat[1] = p.cat[2] = 1.0f;
    p.chroma = 1.0f;
    if (g_post.grade) post_white_balance(&p, h, lux, share, &l);
    post_grading(&p, inside);
    gfx_post(&p);
}
