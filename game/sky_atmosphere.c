/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The sky's atmosphere: the scene's light computed on the processor, the multiple scattering (~Sky Haze), the moon,
   the directional light (~Directional Light), the fog and the program's parameters, and the light sky of the console
   (~Light Sky). */

#include "sky.h"

#include "glview.h"
#include "lights.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "sky_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RA 6460000.0f

static const float k_bo[3] = {0.650e-6f, 1.881e-6f, 0.085e-6f};

#define MOON_RADIUS 0.0045f

static void ms_at(float hz, float h, float mu, float out[3]);

/* The air's transmittance toward a light from a height h (0..60 km) at the cosine mu of the light's angle from the
   local zenith (-0.25..1), in the atlas under its slices: column u = sqrt((mu + 0.25) / 1.25) x 127, row LUT_Y +
   sqrt(h / 60 km) x 63 (the program's sk_sunlight reads it: one read instead of a march). */
static void ms_fill(uint8_t *a);

/* ---- the atmosphere on the processor (the scene's light) ---- */

static int sphere(const float o[3], const float d[3], float r, float t[2]) {
    float b = o[0] * d[0] + o[1] * d[1] + o[2] * d[2], c = o[0] * o[0] + o[1] * o[1] + o[2] * o[2] - r * r, h = b * b - c;
    if (h < 0) return 0;
    h = sqrtf(h);
    t[0] = -b - h;
    t[1] = -b + h;
    return 1;
}

SkyPost g_post;

void post_ask(void) {
    if (g_post.asked) return;
    g_post.asked = 1;
    g_post.haze = port_on(PORT_SKY_HAZE);
    g_post.shafts = g_post.haze && port_on(PORT_SUN_SHAFTS);
    g_post.flare = port_on(PORT_LENS_FLARE);
    g_post.expo = port_on(PORT_AUTO_EXPOSURE);
    g_post.grade = port_on(PORT_SKY_GRADING);
    g_post.gcurve = (int)(port_value(PORT_GRADE_CURVE) + 0.5f);
    if (g_post.gcurve < 0) g_post.gcurve = 0;
    g_post.gsat = port_on(PORT_GRADE_SATURATION);
    g_post.gsun = port_on(PORT_GRADE_SUN);
    g_post.bloom = port_on(PORT_BLOOM);
    g_post.glare = port_on(PORT_GLARE);
    g_post.glight = port_on(PORT_GRADE_LIGHT_COLOUR);
}

static int post_on(const int *which) {
    post_ask();
    return *which;
}

static void dens3(float hgt, float out[3]) {
    out[0] = expf(-hgt / 8000.0f);
    out[1] = expf(-hgt / 1200.0f);
    out[2] = fmaxf(0.0f, 1.0f - fabsf(hgt - 25000.0f) / 15000.0f);
}

static void ext(const float od[3], float out[3]) {
    int k;
    for (k = 0; k < 3; k++) out[k] = k_br[k] * od[0] + k_em * od[1] + k_bo[k] * od[2];
}

/* The air's transmittance from a point (planet frame) toward a light; 0 behind the planet. */
void sunlight(const float p[3], const float L[3], float out[3]) {
    float t[2], od[3] = {0, 0, 0}, e[3], ds;
    int j, k;
    if (sphere(p, L, RE, t) && t[0] > 0) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    if (!sphere(p, L, RA, t)) {
        /* Outside the air, looking past it. */
        out[0] = out[1] = out[2] = 1.0f;
        return;
    }
    ds = t[1] / 8.0f;
    for (j = 0; j < 8; j++) {
        float q[3], d[3];
        for (k = 0; k < 3; k++) q[k] = p[k] + L[k] * ds * ((float)j + 0.5f);
        dens3(sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]) - RE, d);
        for (k = 0; k < 3; k++) od[k] += d[k] * ds;
    }
    ext(od, e);
    for (k = 0; k < 3; k++) out[k] = expf(-e[k]);
}

/* ---- the sky's multiple scattering (~Sky Haze; S. Hillaire, "A Scalable and Production Ready Sky and Atmosphere
   Rendering Technique", EGSR 2020, its section 5.5) ----
   The light the air scatters twice and more, summed as Hillaire sums it: at a height h with the sun at the cosine mu
   from the local zenith, the second order L2 (the sun's light through the air to every point about, scattered there
   once with an isotropic phase toward h, the ground's light a Lambertian ALBEDO) and the share fms of an isotropic light
   the air about gives back (the orders after it: the geometric series 1 / (1 - fms)); Psi = L2 / (1 - fms) per unit
   of the sun's light, each point of the sky's march adding sigma_s Psi (the program's sk_atmo; atmo here). A table of
   MS_N heights (0 to 60 km, by the root) x MS_N cosines (-1 to 1) for MS_HAZES hazes (1, 2, 4, 8 times sky.c's light
   haze: the weather's between them by its log), made once with the atlas (MS_DIRS directions of a Fibonacci sphere,
   MS_STEPS steps each) into its free corner: columns 128 + 32 k, rows LUT_Y to LUT_Y + 31, the root of Psi / g_ms_max.
   The ground's albedo: grass and asphalt's 0.15 (they reflect about 0.1 to 0.25). */
#define MS_N 32
#define MS_HAZES 4
#define MS_DIRS 32
#define MS_STEPS 16
static float g_ms[MS_HAZES][MS_N][MS_N][3];
static float g_ms_max;
static int g_ms_ok;
static float g_trl[64][128][3]; /* lut_fill's transmittance in floats */

/* The sky's radiance along d from altitude alt, lit by L at intensity I (the program's sk_atmo). */
void atmo(const float d[3], const float L[3], float I, float alt, float out[3]) {
    float o[3] = {0, RE + alt, 0}, t[2], tmax, ds, mu, pr, pm, g = 0.76f, od[3] = {0, 0, 0}, sr[3] = {0, 0, 0}, sm[3] = {0, 0, 0};
    float ms[3] = {0, 0, 0};
    int i, k, msk = g_ms_ok && post_on(&g_post.haze);
    if (!sphere(o, d, RA, t)) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    tmax = t[1];
    if (sphere(o, d, RE, t) && t[0] > 0) tmax = t[0];
    ds = tmax / 12.0f;
    mu = d[0] * L[0] + d[1] * L[1] + d[2] * L[2];
    pr = 0.0596831f * (1.0f + mu * mu);
    pm = 0.1193662f * (1.0f - g * g) * (1.0f + mu * mu) / ((2.0f + g * g) * powf(fmaxf(1.0f + g * g - 2.0f * g * mu, 1e-4f), 1.5f));
    for (i = 0; i < 12; i++) {
        float p[3], dn[3], e[3], tl[3];
        for (k = 0; k < 3; k++) p[k] = o[k] + d[k] * ds * ((float)i + 0.5f);
        dens3(sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) - RE, dn);
        for (k = 0; k < 3; k++) od[k] += dn[k] * ds * 0.5f;
        ext(od, e);
        sunlight(p, L, tl);
        for (k = 0; k < 3; k++) {
            float tr = expf(-e[k]) * tl[k];
            sr[k] += tr * dn[0] * ds;
            sm[k] += tr * dn[1] * ds;
        }
        if (msk) {
            /* ~Sky Haze: the orders after the first (the light haze's table: the processor's air is the textbook's) */
            float psi[3], r = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            ms_at(0.0f, r - RE, (p[0] * L[0] + p[1] * L[1] + p[2] * L[2]) / r, psi);
            for (k = 0; k < 3; k++) ms[k] += expf(-e[k]) * psi[k] * (k_br[k] * dn[0] + k_bm * dn[1]) * ds;
        }
        for (k = 0; k < 3; k++) od[k] += dn[k] * ds * 0.5f;
    }
    for (k = 0; k < 3; k++) out[k] = I * (sr[k] * k_br[k] * pr + sm[k] * k_bm * pm + ms[k]);
}

void lut_fill(uint8_t *a) {
    int i, j, k;
    for (j = 0; j < 64; j++)
        for (i = 0; i < 128; i++) {
            float u = (float)i / 127.0f, v = (float)j / 63.0f, mu = u * u * 1.25f - 0.25f, h = v * v * 60000.0f;
            float p[3] = {0, RE + h, 0}, L[3] = {sqrtf(fmaxf(0.0f, 1.0f - mu * mu)), mu, 0}, T[3];
            uint8_t *o = a + 4 * ((size_t)i + (size_t)ATLAS * (size_t)(LUT_Y + j));
            sunlight(p, L, T);
            for (k = 0; k < 3; k++) o[k] = (uint8_t)lrintf(clamp01(T[k]) * 255.0f);
            o[3] = 255;
        }
    /* ~Sky Haze: the multiple scattering's tables (once, about 30 ms) */
    if (port_on(PORT_SKY_HAZE)) {
        uint64_t t0 = prof_now();
        char line[160];
        ms_fill(a);
        snprintf(line, sizeof(line), "sky: the multiple scattering's tables %s in %.0f ms (~Sky Haze: Hillaire 2020, %d x %d x %d hazes, Psi at most %.3g)",
                 g_ms_ok ? "made" : "not made", (double)(prof_now() - t0) / 1000.0, MS_N, MS_N, MS_HAZES, (double)g_ms_max);
        glview_log(line);
    }
}

static void trl_at(float h, float mu, float out[3]) {
    float u = sqrtf(clamp01((mu + 0.25f) / 1.25f)) * 127.0f, v = sqrtf(clamp01(h / 60000.0f)) * 63.0f, fu, fv;
    int i = (int)u, j = (int)v, k;
    if (i > 126) i = 126;
    if (j > 62) j = 62;
    fu = u - (float)i;
    fv = v - (float)j;
    for (k = 0; k < 3; k++)
        out[k] = (g_trl[j][i][k] * (1.0f - fu) + g_trl[j][i + 1][k] * fu) * (1.0f - fv) + (g_trl[j + 1][i][k] * (1.0f - fu) + g_trl[j + 1][i + 1][k] * fu) * fv;
}

/* Psi of the table hz (0..MS_HAZES-1, fractional: between two) at h, mu. */
static void ms_at(float hz, float h, float mu, float out[3]) {
    float u = clamp01(mu * 0.5f + 0.5f) * (MS_N - 1), v = sqrtf(clamp01(h / 60000.0f)) * (MS_N - 1), fu, fv, fz;
    int i = (int)u, j = (int)v, z = (int)hz, k, t;
    if (i > MS_N - 2) i = MS_N - 2;
    if (j > MS_N - 2) j = MS_N - 2;
    if (z > MS_HAZES - 2) z = MS_HAZES - 2;
    if (z < 0) z = 0;
    fu = u - (float)i;
    fv = v - (float)j;
    fz = clamp01(hz - (float)z);
    for (k = 0; k < 3; k++) {
        float s[2];
        for (t = 0; t < 2; t++) {
            const float(*m)[MS_N][3] = g_ms[z + t];
            s[t] = (m[j][i][k] * (1.0f - fu) + m[j][i + 1][k] * fu) * (1.0f - fv) + (m[j + 1][i][k] * (1.0f - fu) + m[j + 1][i + 1][k] * fu) * fv;
        }
        out[k] = s[0] + (s[1] - s[0]) * fz;
    }
}

static void ms_fill(uint8_t *a) {
    static const float hz[MS_HAZES] = {1.0f, 2.0f, 4.0f, 8.0f};
    float dir[MS_DIRS][3];
    int i, j, k, d, s, z;
    for (j = 0; j < 64; j++)
        for (i = 0; i < 128; i++) {
            float u = (float)i / 127.0f, v = (float)j / 63.0f, mu = u * u * 1.25f - 0.25f, h = v * v * 60000.0f;
            float p[3] = {0, RE + h, 0}, L[3] = {sqrtf(fmaxf(0.0f, 1.0f - mu * mu)), mu, 0};
            sunlight(p, L, g_trl[j][i]);
        }
    for (d = 0; d < MS_DIRS; d++) {
        float y = 1.0f - (2.0f * (float)d + 1.0f) / (float)MS_DIRS, r = sqrtf(fmaxf(0.0f, 1.0f - y * y)), ph = (float)d * 2.3999632f;
        dir[d][0] = r * cosf(ph);
        dir[d][1] = y;
        dir[d][2] = r * sinf(ph);
    }
    g_ms_max = 0.0f;
    for (z = 0; z < MS_HAZES; z++)
        for (j = 0; j < MS_N; j++)
            for (i = 0; i < MS_N; i++) {
                float v = (float)j / (MS_N - 1), h = v * v * 60000.0f, mu = (float)i / (MS_N - 1) * 2.0f - 1.0f;
                float p0[3] = {0, RE + h, 0}, L[3] = {sqrtf(fmaxf(0.0f, 1.0f - mu * mu)), mu, 0}, l2[3] = {0, 0, 0}, fm[3] = {0, 0, 0};
                for (d = 0; d < MS_DIRS; d++) {
                    float t[2], tmax, ds, od[3] = {0, 0, 0}, q[3];
                    int ground;
                    if (!sphere(p0, dir[d], RA, t)) continue;
                    tmax = t[1];
                    ground = sphere(p0, dir[d], RE, t) && t[0] > 0.0f;
                    if (ground) tmax = t[0];
                    ds = tmax / MS_STEPS;
                    for (s = 0; s < MS_STEPS; s++) {
                        float dn[3], r, ts[3];
                        for (k = 0; k < 3; k++) q[k] = p0[k] + dir[d][k] * ds * ((float)s + 0.5f);
                        r = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
                        dens3(r - RE, dn);
                        trl_at(r - RE, (q[0] * L[0] + q[1] * L[1] + q[2] * L[2]) / r, ts);
                        for (k = 0; k < 3; k++) {
                            float ss = k_br[k] * dn[0] + k_bm * hz[z] * dn[1], st = k_br[k] * dn[0] + k_em * hz[z] * dn[1] + k_bo[k] * dn[2];
                            float tv = expf(-(od[k] + st * ds * 0.5f));
                            l2[k] += tv * ss * ts[k] * ds * 0.0795775f;
                            fm[k] += tv * ss * ds;
                            od[k] += st * ds;
                        }
                    }
                    if (ground) {
                        float r, ts[3], mg;
                        for (k = 0; k < 3; k++) q[k] = p0[k] + dir[d][k] * tmax;
                        r = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
                        mg = (q[0] * L[0] + q[1] * L[1] + q[2] * L[2]) / r;
                        trl_at(0.0f, mg, ts);
                        for (k = 0; k < 3; k++) l2[k] += expf(-od[k]) * ts[k] * fmaxf(mg, 0.0f) * MS_ALBEDO * 0.3183099f;
                    }
                }
                for (k = 0; k < 3; k++) {
                    float L2 = l2[k] / MS_DIRS, f = fminf(fm[k] / MS_DIRS, 0.99f);
                    g_ms[z][j][i][k] = L2 / (1.0f - f);
                    if (g_ms[z][j][i][k] > g_ms_max) g_ms_max = g_ms[z][j][i][k];
                }
            }
    if (!(g_ms_max > 0.0f)) return;
    for (z = 0; z < MS_HAZES; z++)
        for (j = 0; j < MS_N; j++)
            for (i = 0; i < MS_N; i++) {
                uint8_t *o = a + 4 * ((size_t)(128 + 32 * z + i) + (size_t)ATLAS * (size_t)(LUT_Y + j));
                for (k = 0; k < 3; k++) o[k] = (uint8_t)lrintf(sqrtf(clamp01(g_ms[z][j][i][k] / g_ms_max)) * 255.0f);
                o[3] = 255;
            }
    g_ms_ok = 1;
}

/* The moon of the hour: the game has none; the port's, from the race date's place in a lunation (the cycle of 2005,
   the game's year: a new moon on 10 January 2005, 29.53 days a lunation). Its direction as the game's sun of that
   moment, its ecliptic longitude ahead of the sun's by the lunation's angle: declination 0.41015238 cos(2 pi (f - 0.47 +
   age)), hour angle w H - 2 pi age. lit: the lit share of its disc seen from the earth. */
void moon_of(float dir[3], float *lit) {
    const SkySun *s = &g_sky.sun;
    float days = s->year_f * 365.25f + (float)(s->day_s / 86400.0) - 9.5f, age = days / 29.530589f, d, wh, N[3], cd, sd;
    int k;
    age -= floorf(age);
    d = 0.41015238f * cosf(6.2831853f * (s->year_f - 0.47f + age));
    wh = s->hour_angle - 6.2831853f * age;
    N[0] = s->east[1] * s->pole[2] - s->east[2] * s->pole[1];
    N[1] = s->east[2] * s->pole[0] - s->east[0] * s->pole[2];
    N[2] = s->east[0] * s->pole[1] - s->east[1] * s->pole[0];
    cd = cosf(d);
    sd = sinf(d);
    for (k = 0; k < 3; k++) dir[k] = sd * s->pole[k] + cd * (s->east[k] * sinf(wh) + N[k] * cosf(wh));
    {
        float l = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
        for (k = 0; k < 3; k++) dir[k] /= l > 1e-6f ? l : 1.0f;
    }
    *lit = 0.5f * (1.0f - cosf(6.2831853f * age));
}

/* ---- ~Directional Light (the port's design; docs/PORTING.md "Directional light") ----
   The sky's light on six directions from the atmosphere above (atmo, single scattering, integrated over the sky's half
   sphere: 8 x 16 directions, again when the sun has moved by a quarter of a degree), the sun's through the air
   (sunlight), the ground's bounce; the low clouds' overcast (and an altostratus veil) moves it toward the overcast sky's
   (CIE's: its radiance (1 + 2 sin) / 3 of its zenith's; a wall gets 0.396 of level ground's). Single scattering
   leaves out the light scattered again: the sky's share of the light on level ground is taken DL_SHARE times its
   own. */
#define DL_BOUNCE 0.08f     /* the ground's albedo for its bounce: asphalt 0.1, grass 0.2, less what stands about a car */
#define DL_BOUNCE_SUN 0.25f /* the share of the sun's light on the ground a face turned from the sky sees: the ground
                               about it lies mostly in its own shadow and its neighbours' (a roof's underside, a car's
                               flank, a stand's back) */
#define DL_SHARE 2.0f       /* the clear sky's light on level ground, times the single scattering's */

static struct {
    int ok;
    float L[3];
    float sun[3];  /* the sun's irradiance across its rays at the ground (SUN_I x the air's transmittance) */
    float E[6][3]; /* the clear sky's irradiance on +x, -x, +y, -y, +z, -z (single scattering) */
    float info[8]; /* the journal's: the ambient's factor, the sun's (G), the cube's walls and floor (G); the white */
} g_dl;

static void dl_integrate(const float L[3]) {
    enum { NT = 8, NP = 16 };
    float p[3] = {0.0f, RE + 300.0f, 0.0f}, T[3];
    int i, j, a, k;
    memset(g_dl.E, 0, sizeof(g_dl.E));
    for (i = 0; i < NT; i++) {
        float th = ((float)i + 0.5f) / (float)NT * 1.5707963f, st = sinf(th), ct = cosf(th);
        for (j = 0; j < NP; j++) {
            float ph = ((float)j + 0.5f) / (float)NP * 6.2831853f, d[3], r[3], w = st * (1.5707963f / (float)NT) * (6.2831853f / (float)NP);
            d[0] = st * cosf(ph);
            d[1] = ct;
            d[2] = st * sinf(ph);
            atmo(d, L, SUN_I, 300.0f, r);
            for (a = 0; a < 6; a++) {
                float c = d[a >> 1] * ((a & 1) ? -1.0f : 1.0f);
                if (c <= 0.0f) continue;
                for (k = 0; k < 3; k++) g_dl.E[a][k] += r[k] * c * w;
            }
        }
    }
    sunlight(p, L, T);
    for (k = 0; k < 3; k++) g_dl.sun[k] = SUN_I * T[k];
    memcpy(g_dl.L, L, sizeof(g_dl.L));
    g_dl.ok = 1;
}

static float dl_lin(float x) {
    return x > 0.0f ? powf(x, 2.2f) : 0.0f;
}

void sky_dir_light(const float L[3], const float amb[3], const float sun[3], float *on, float sunk[3], float cube[6][4]) {
    float h = L[1], w = smoothstep(0.0f, 0.08f, h), c = 0.0f, A, S, G, up, share, ka = 1.0f;
    int a, k;
    *on = 0.0f;
    for (k = 0; k < 3; k++) sunk[k] = 1.0f;
    for (a = 0; a < 6; a++)
        for (k = 0; k < 4; k++) cube[a][k] = 1.0f;
    memset(g_dl.info, 0, sizeof(g_dl.info));
    if (!port_on(PORT_DIRECTIONAL_LIGHT) || !(w > 0.0f)) return;
    if (!g_dl.ok || L[0] * g_dl.L[0] + L[1] * g_dl.L[1] + L[2] * g_dl.L[2] < 0.99999f) dl_integrate(L);
    /* the overcast's share: the low clouds' cover, an altostratus veil by its opacity (as ~Sky Scene Light's) */
    if (sky_enabled()) {
        c = smoothstep(0.45f, 0.95f, g_sky.cov);
        if (g_sky.variety) c = fmaxf(c,
            0.8f * g_sky.cur.mid_cov * g_sky.cur.mid_op * (1.0f - 0.6f * g_sky.cur.mid_kind));
    }
    /* The cube, each channel: the sky on a direction against level ground's, the ground's bounce from below (the light
       it gets: the sky's, and the sun's on the part of it a face in the shade sees lit), mixed toward the overcast's. */
    for (k = 0; k < 3; k++) {
        float e_up = fmaxf(DL_SHARE * g_dl.E[2][k], 1e-6f), sky_k = DL_SHARE * 1.0f, ground_c, ground_o;
        ground_c = DL_BOUNCE * (DL_BOUNCE_SUN * g_dl.sun[k] * h + e_up) / e_up;
        ground_o = DL_BOUNCE;
        for (a = 0; a < 6; a++) {
            float ny = a == 2 ? 1.0f : a == 3 ? -1.0f : 0.0f;
            float clear = (a == 3 ? 0.0f : sky_k * g_dl.E[a][k] / e_up) + ground_c * 0.5f * (1.0f - ny);
            float over = (a == 2 ? 1.0f : a == 3 ? 0.0f : 0.396f) + ground_o * 0.5f * (1.0f - ny);
            cube[a][k] = clear + (over - clear) * c;
        }
    }
    /* The ambient never more than the sky's share of the light on level ground at the sun's height (the game's sum in
       the display's values, in linear light): a track whose ambient is most of its light lights its shade less, its
       sun more. */
    A = light_luminance(amb);
    S = light_luminance(sun);
    G = fminf(1.0f, S * h + A);
    up = DL_SHARE * light_luminance(g_dl.E[2]);
    share = up / fmaxf(up + light_luminance(g_dl.sun) * h, 1e-6f);
    share = share + (1.0f - share) * c;
    if (dl_lin(A) > 1e-6f && dl_lin(A) > share * dl_lin(G)) ka = share * dl_lin(G) / dl_lin(A);
    for (a = 0; a < 6; a++)
        for (k = 0; k < 3; k++) cube[a][k] *= ka;
    /* The sun: in linear light, level ground lit as the game's (its value in the sun, held to 1), never less than the
       game's sun itself. */
    for (k = 0; k < 3; k++) {
        float g = fminf(1.0f, sun[k] * h + amb[k]), s = dl_lin(sun[k]), sl = (dl_lin(g) - dl_lin(amb[k]) * ka) / fmaxf(h, 1e-3f);
        sunk[k] = s > 1e-5f ? fminf(fmaxf(sl / s, 1.0f), 4.0f) : 1.0f;
    }
    *on = w;
    g_dl.info[0] = ka;
    g_dl.info[1] = (sunk[0] * 0.2126f + sunk[1] * 0.7152f + sunk[2] * 0.0722f);
    g_dl.info[2] = light_luminance(cube[2]);
    g_dl.info[3] = 0.25f *
        (light_luminance(cube[0]) + light_luminance(cube[1]) + light_luminance(cube[4]) + light_luminance(cube[5]));
    g_dl.info[4] = light_luminance(cube[3]);
    g_dl.info[5] = c;
    g_dl.info[6] = share;
    {
        /* the brightest a white surface this light lights can be (linear light): facing the sun and the brightest of
           the sky's directions */
        float white[3];
        for (k = 0; k < 3; k++) {
            float top = 0.0f;
            for (a = 0; a < 6; a++) top = fmaxf(top, cube[a][k]);
            white[k] = dl_lin(amb[k]) * ka * top + dl_lin(sun[k]) * sunk[k];
        }
        g_dl.info[7] = light_luminance(white);
    }
}

void sky_dir_light_info(float out[8]) {
    memcpy(out, g_dl.info, sizeof(g_dl.info));
}

float fog_factor(const float fog[4], float d) {
    int mode = (int)lrintf(fog[3]);
    if (mode <= 0) return 1.0f;
    if (mode == 1) return fog[1] > fog[0] ? clamp01((fog[1] - d) / (fog[1] - fog[0])) : (d < fog[1] ? 1.0f : 0.0f);
    if (mode == 2) return expf(-fog[2] * d);
    return expf(-(fog[2] * d) * (fog[2] * d));
}

/* Row 12, 13: the bolt (world foot x, the clouds' base y, z, intensity; seed, distance, age); row 19: the clouds lit
   from inside by it or by a storm's flash. */
static void bolt_rows(const CloudShape *cs, const float eye[3], float ground_y, const float fog[4], GfxSkyParams *out) {
    int k;
    if (g_sky.bolt_on) {
        float fl = bolt_flicker(g_sky.bolt_age) * g_sky.bolt_i;
        out->v[12][0] = eye[0] + g_sky.bolt_pos[0];
        out->v[12][1] = ground_y + cs->base + 200.0f;
        out->v[12][2] = eye[2] + g_sky.bolt_pos[2];
        out->v[12][3] = fl;
        out->v[13][0] = g_sky.bolt_seed;
        out->v[13][1] = g_sky.bolt_dist;
        out->v[13][2] = g_sky.bolt_age;
        out->v[13][3] = 0.35f + 0.65f * fog_factor(fog, g_sky.bolt_dist);
        /* Row 19: the clouds lit from inside by it. */
        out->v[19][0] = fl * 2.5f;
        out->v[19][1] = fl * 2.7f;
        out->v[19][2] = fl * 3.2f;
        out->v[19][3] = g_sky.variety ? 2500.0f : 1500.0f;
    } else if (g_sky.ic_on) {
        /* A storm's flash inside the clouds (~Sky Variety): no stroke (row 12's intensity 0), the clouds lit about it. */
        float fl = bolt_flicker(g_sky.ic_age) * g_sky.ic_i;
        out->v[12][0] = eye[0] + g_sky.ic_pos[0];
        out->v[12][1] = ground_y + cs->base + g_sky.ic_pos[1] * (cs->top - cs->base);
        out->v[12][2] = eye[2] + g_sky.ic_pos[2];
        out->v[12][3] = 0.0f;
        out->v[19][0] = fl * 3.0f;
        out->v[19][1] = fl * 3.2f;
        out->v[19][2] = fl * 3.8f;
        out->v[19][3] = 3000.0f;
    }
    if (g_sky.variety) {
        /* ~Sky Variety: a flash's light against the eye's adaptation (at night the exposure is a thousand times the
           day's: the flash as bright as by day, not a thousand times more). */
        float fsc = fminf(1.0f, 8.0f / fmaxf(g_sky.exposure, 1e-3f));
        for (k = 0; k < 3; k++) out->v[19][k] *= fsc;
    }
}

void sky_params(const float eye[3], float ground_y, const float fog[4], const float fog_color[3], float dome_distance, GfxSkyParams *out) {
    const SkySun *s = &g_sky.sun;
    CloudShape cs;
    const float *moon = g_sky_frame.moon, *key = g_sky_frame.key, *keyc = g_sky_frame.keyc, *zl = g_sky_frame.zl;
    float moon_i, sun_i = s->ok ? SUN_I : 0.0f;
    uint64_t t0 = prof_now();
    int k;
    (void)fog_color;
    memset(out, 0, sizeof(*out));
    g_sky.ground = ground_y;
    if (!g_sky_frame.set) frame_consts();
    cloud_shape(&cs);
    if (g_test_layers & 8) cs.cov = 0.0f;
    moon_i = g_sky_frame.moon_i;
    /* Row 0, 1: the sun and the moon (direction, intensity for the air). */
    for (k = 0; k < 3; k++) {
        out->v[0][k] = s->sun[k];
        out->v[1][k] = moon[k];
    }
    out->v[0][3] = sun_i;
    out->v[1][3] = moon_i;
    /* Row 2, 3: the clouds' light, the sun while it lights them, the moon at night: direction and colour. */
    for (k = 0; k < 3; k++) {
        out->v[2][k] = key[k];
        out->v[3][k] = keyc[k];
    }
    /* Row 4: the camera, the ground's height. Row 5: the wind's offsets and the clock. */
    for (k = 0; k < 3; k++) out->v[4][k] = eye[k];
    out->v[4][3] = ground_y;
    out->v[5][0] = (float)fmod(g_sky.off[0], 9600.0 * 50.0);
    out->v[5][1] = (float)fmod(g_sky.off[1], 9600.0 * 50.0);
    out->v[5][2] = (float)fmod(g_sky.off[2], 9600.0 * 50.0);
    out->v[5][3] = (float)fmod(g_sky.clock, 3600.0);
    /* Row 6, 7, 8: the clouds. */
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
    /* Row 9, 10: the clouds' ambient from above (the zenith's sky) and below (the ground's light), the exposure, the
       stars' brightness. */
    for (k = 0; k < 3; k++) {
        /* Under a cover the clouds are lit by the light they scatter themselves: the zenith's light greyed. */
        float zg = lerpf(zl[k], light_luminance(zl) * 1.05f, smoothstep(0.5f, 1.0f, cs.cov));
        out->v[9][k] = zg * 1.1f * (1.0f - 0.6f * cs.dark);
        out->v[10][k] = zg * 0.45f * (1.0f - 0.7f * cs.dark) + g_sky.flash * 0.02f;
        if (g_sky.variety) {
            /* ~Sky Variety: a storm's clouds darker and slate-coloured (the light they let through is greenish-blue). */
            static const float k_slate[3] = {0.82f, 0.95f, 1.08f};
            float st = smoothstep(0.8f, 1.0f, cs.dark);
            out->v[9][k] *= (1.0f - 0.3f * st) * (1.0f + (k_slate[k] - 1.0f) * st);
            out->v[10][k] *= (1.0f - 0.45f * st) * (1.0f + (k_slate[k] - 1.0f) * st);
        }
    }
    /* Under a cover the eye adapts to its lower light: the sky's exposure up to 1.5 times the clear sky's. */
    out->v[9][3] = g_sky.exposure * (1.0f + 0.5f * smoothstep(0.5f, 1.0f, cs.cov));
    /* ~Sky Variety: under a storm the eye does not adapt as far (the sky stays dark). */
    if (g_sky.variety) out->v[9][3] *= 1.0f - 0.4f * smoothstep(0.8f, 1.0f, cs.dark);
    out->v[10][3] = (1.0f - smoothstep(-0.12f, -0.02f, s->sun[1])) * 0.0035f;
    /* Row 11: the scene's fog on the dome: the game's own veil of it (its fog at the dome's distance), whole at the
       horizon and down to a share of it at the band's height (sine of the elevation) and above; the clouds' aerial
       distance. */
    {
        float f2 = fog_factor(fog, 2000.0f), fd = fog_factor(fog, dome_distance);
        out->v[11][0] = 0.40f;
        out->v[11][1] = 0.35f - 0.25f * smoothstep(0.6f, 1.0f, cs.cov);
        out->v[11][2] = 40000.0f * (0.25f + 0.75f * f2) * (1.0f - 0.6f * g_sky.rain);
        if (g_sky.variety) out->v[11][2] = 40000.0f * (0.45f + 0.55f * f2) * (1.0f - 0.35f * g_sky.rain) / fmaxf(g_sky.cur.haze, 0.5f);
        out->v[11][3] = 1.0f - fd;
        g_sky.aerial = out->v[11][2];
    }
    bolt_rows(&cs, eye, ground_y, fog, out);
    /* Row 14, 15: the celestial frame (the stars turn about the world's axis with the hour). */
    for (k = 0; k < 3; k++) {
        out->v[14][k] = s->pole[k];
        out->v[15][k] = s->east[k];
    }
    out->v[14][3] = s->hour_angle;
    out->v[15][3] = 1.0f;
    /* Row 16: the moon's disc (its light, its angular radius). */
    for (k = 0; k < 3; k++) out->v[16][k] = (k == 2 ? 0.95f : 1.0f) * SUN_I * 0.0045f *
        smoothstep(-0.02f, 0.02f, moon[1]);
    out->v[16][3] = MOON_RADIUS;
    /* Row 17: the sun's disc (radius, radiance), the airglow, the rain's darkness. Row 18: the air (altitude of the
       eye for it, the haze's density x). */
    out->v[17][0] = SUN_RADIUS;
    out->v[17][1] = 2500.0f;
    out->v[17][2] = 0.000015f;
    out->v[17][3] = g_sky.rain;
    /* Row 20, 21: the coverage's thresholds (shares 1/4, 1/2, 3/4, 1; and 0). */
    for (k = 0; k < 4; k++) out->v[20][k] = g_sky.thr[k + 1];
    out->v[21][0] = g_sky.thr[0];
    out->v[21][1] = cs.anvil;
    /* Row 21's third: ~Sky Cloud Volume (the clouds' light resolved at their surface). */
    out->v[21][2] = g_sky.volume ? 1.0f : 0.0f;
    out->v[18][0] = 300.0f;
    out->v[18][1] = (1.0f + 2.0f * (1.0f - fog_factor(fog, 4000.0f))) * (g_sky.variety ? g_sky.cur.haze : 1.0f);
    if (post_on(&g_post.haze)) {
        /* ~Sky Haze: the haze grown by the humidity (C. A. Brock et al. 2016, Atmos. Chem. Phys. 16, 4987: the aerosols'
           scattering f(RH) = (1 - RH)^-gamma, gamma about 0.46 to 0.58: 0.5 here), against the textbook's at 50 %. The
           humidity of the weather: 50 % under a clear sky, toward 80 % under an overcast (its climatological mean), 95 %
           in a downpour. */
        float rh = fminf(0.5f + 0.3f * clamp01(g_sky.cov) + 0.15f * clamp01(g_sky.rain), 0.95f);
        out->v[18][1] *= powf((1.0f - rh) / 0.5f, -0.5f);
        out->v[18][2] = g_ms_max;
        out->v[18][3] = g_ms_ok ? 1.0f : 0.0f;
    } else {
        out->v[18][2] = out->v[18][3] = 0.0f;
    }
    g_sky.haze_row = out->v[18][1];
    layer_rows(out);
    map_row(out);
    lean_rows(&cs, out);
    g_sky.cpu_us += prof_now() - t0;
}

/* ---- the light sky (~Light Sky: PORTING "A light dynamic sky on the console (port choice)") ----
   The clear air of the hour without the clouds' march, for a GPU that has no room for it (the console's): the sky's
   colour for each direction as the dynamic sky finds it (the same atmosphere, exposure, tone curve and display gamma;
   the key light's alone, the sun, or the moon when its light in the air is the larger, and the airglow), worked out by
   the processor into a table of 64 x 32 texels that the dome's program reads by the direction's angle phi from the key
   light's azimuth (u = sin(phi / 2): finer about the light) and its height (v = sqrt of the elevation's sine: finer at
   the horizon). For a given height of the eye's ray the air along it is the same whatever its azimuth (its samples'
   heights, densities and transmittance toward the eye): a row of the table computes them once, then each texel only
   reads the light's transmittance at each sample (a table of it made once a run, sunlight's law) and the phases. A new
   table is made, a few rows a frame, when the key light has moved by a tenth of a degree or the exposure by 2 % (the
   first one whole); the sun's disc and corona and the moon's disc, its phase lit by the sun, are drawn by the program
   at the frame's sun and moon; the game's veil of the dome by the scene's fog. No cloud, no star: the track's own
   layers of SKYBOXI are drawn over it as the game draws them. */
#define LITE_W 64
#define LITE_H 32
#define LITE_ROWS_A_FRAME 8
#define LITE_N 12 /* samples along the eye's ray (the dynamic sky's) */
#define LITE_LUT_MU 64
#define LITE_LUT_H 32

static struct {
    float lut[LITE_LUT_H][LITE_LUT_MU][3]; /* the air's transmittance toward a light: mu -0.25..1, height 0..60 km */
    int lut_ok;
    uint8_t px[LITE_H][LITE_W][4]; /* the table being made */
    int row;                       /* its next row, -1: none being made */
    float key[3], key_i, expo;     /* the table being made: its key light, the light's intensity, the exposure */
    int key_moon;
    unsigned tex;                  /* the table shown */
    float shown_key[3], shown_expo;
    int shown_moon;
    unsigned frame;                /* the frame whose rows were made */
    float at_sun[3];               /* the sun when the hour's values below were worked out */
    int at_ok;
    float disc[3], corona[3], moon_disc[3]; /* the discs as the display shows them (rows 2, 3, 5) */
    unsigned consts;               /* the hour's values worked out (port tool, the "prof sky:" line) */
    uint64_t us, lut_us, table_us, table_t0; /* the processor: this block's, the transmittance's table, the last table */
    unsigned frames, tables, tables_block;
} g_lite = {.row = -1};

static void lite_lut(void) {
    uint64_t t0 = prof_now();
    int i, j;
    for (j = 0; j < LITE_LUT_H; j++)
        for (i = 0; i < LITE_LUT_MU; i++) {
            float u = (float)i / (float)(LITE_LUT_MU - 1), v = (float)j / (float)(LITE_LUT_H - 1), mu = u * u * 1.25f - 0.25f,
                  h = v * v * 60000.0f;
            float p[3] = {0, RE + h, 0}, L[3] = {sqrtf(fmaxf(0.0f, 1.0f - mu * mu)), mu, 0};
            sunlight(p, L, g_lite.lut[j][i]);
        }
    g_lite.lut_ok = 1;
    g_lite.lut_us = prof_now() - t0;
}

/* The air's transmittance toward a light from a point at the radius r (planet frame) whose direction makes mu with it
   (the table's, read between its texels; 0 under the table's lowest angle). */
static void lite_trans(float r, float mu, float out[3]) {
    float u, v, fu, fv;
    int iu, iv, k;
    if (mu < -0.25f) {
        out[0] = out[1] = out[2] = 0.0f;
        return;
    }
    u = sqrtf(fminf((mu + 0.25f) / 1.25f, 1.0f)) * (float)(LITE_LUT_MU - 1);
    v = sqrtf(clampf((r - RE) / 60000.0f, 0.0f, 1.0f)) * (float)(LITE_LUT_H - 1);
    iu = (int)u;
    iv = (int)v;
    if (iu > LITE_LUT_MU - 2) iu = LITE_LUT_MU - 2;
    if (iv > LITE_LUT_H - 2) iv = LITE_LUT_H - 2;
    fu = u - (float)iu;
    fv = v - (float)iv;
    for (k = 0; k < 3; k++) {
        float a = lerpf(g_lite.lut[iv][iu][k], g_lite.lut[iv][iu + 1][k], fu);
        float b = lerpf(g_lite.lut[iv + 1][iu][k], g_lite.lut[iv + 1][iu + 1][k], fu);
        out[k] = lerpf(a, b, fv);
    }
}

/* The display's value of a radiance (the dynamic sky's: the exposure, Reinhard's curve, the gamma), 0..1. */
static void lite_display(const float c[3], float expo, float out[3]) {
    int k;
    for (k = 0; k < 3; k++) {
        float x = fmaxf(c[k], 0.0f) * expo * 1.3f;
        out[k] = powf(x / (1.0f + x), 0.4545f);
    }
}

/* Row j of the table being made: the eye's ray at the elevation of the row, every azimuth about the key light. */
static void lite_row(int j) {
    static const float glow[3] = {0.6f, 0.8f, 1.6f};
    float v = (float)j / (float)(LITE_H - 1), se = v * v, ce = sqrtf(fmaxf(0.0f, 1.0f - se * se));
    float ky = g_lite.key[1], kx = sqrtf(fmaxf(0.0f, 1.0f - ky * ky)), r0 = RE + 300.0f, o[3] = {0, r0, 0}, d0[3] = {0, se, ce};
    float t[2], tmax, ds, ts[LITE_N], rs[LITE_N], tv[LITE_N][3], dr[LITE_N], dm[LITE_N], od[3] = {0, 0, 0};
    float g = 0.76f;
    int i, n, k;
    /* The air along the ray (the same for every azimuth): the samples' distance, radius, densities and the
       transmittance toward the eye, as atmo. */
    tmax = sphere(o, d0, RA, t) ? t[1] : 0.0f;
    if (sphere(o, d0, RE, t) && t[0] > 0) tmax = t[0];
    ds = tmax / (float)LITE_N;
    for (n = 0; n < LITE_N; n++) {
        float dn[3], e[3];
        ts[n] = ds * ((float)n + 0.5f);
        rs[n] = sqrtf(ts[n] * ts[n] + 2.0f * r0 * se * ts[n] + r0 * r0);
        dens3(rs[n] - RE, dn);
        for (k = 0; k < 3; k++) od[k] += dn[k] * ds * 0.5f;
        ext(od, e);
        for (k = 0; k < 3; k++) tv[n][k] = expf(-e[k]);
        for (k = 0; k < 3; k++) od[k] += dn[k] * ds * 0.5f;
        dr[n] = dn[0] * ds;
        dm[n] = dn[1] * ds;
    }
    for (i = 0; i < LITE_W; i++) {
        float u = (float)i / (float)(LITE_W - 1), phi = 2.0f * asinf(u), cp = cosf(phi), mu, pr, pm, x;
        float sr[3] = {0, 0, 0}, sm[3] = {0, 0, 0}, col[3], m[3];
        uint8_t *px = g_lite.px[j][i];
        for (n = 0; n < LITE_N; n++) {
            float tl[3];
            lite_trans(rs[n], (ce * cp * ts[n] * kx + (r0 + se * ts[n]) * ky) / rs[n], tl);
            for (k = 0; k < 3; k++) {
                float tr = tv[n][k] * tl[k];
                sr[k] += tr * dr[n];
                sm[k] += tr * dm[n];
            }
        }
        mu = ce * cp * kx + se * ky;
        pr = 0.0596831f * (1.0f + mu * mu);
        x = fmaxf(1.0f + g * g - 2.0f * g * mu, 1e-4f);
        pm = 0.1193662f * (1.0f - g * g) * (1.0f + mu * mu) / ((2.0f + g * g) * x * sqrtf(x));
        for (k = 0; k < 3; k++) col[k] = g_lite.key_i * (sr[k] * k_br[k] * pr + sm[k] * k_bm * pm) + glow[k] * 0.000015f;
        lite_display(col, g_lite.expo, m);
        for (k = 0; k < 3; k++) px[k] = (uint8_t)lrintf(clamp01(m[k]) * 255.0f);
        px[3] = 255;
    }
}

/* The key light of the hour (the sun, or the moon when its light at the zenith is the larger) and its intensity. */
static void lite_key(float key[3], float *key_i, int *moon) {
    const SkySun *s = &g_sky.sun;
    float zen[3] = {0, 1, 0}, ms[3] = {0, 0, 0};
    int k;
    if (g_sky_frame.moon_i > 0.0f) atmo(zen, g_sky_frame.moon, g_sky_frame.moon_i, 300.0f, ms);
    *moon = g_sky_frame.moon_i > 0.0f && (!s->ok || light_luminance(ms) > light_luminance(g_sky_frame.now));
    for (k = 0; k < 3; k++) key[k] = *moon ? g_sky_frame.moon[k] : s->sun[k];
    *key_i = *moon ? g_sky_frame.moon_i : s->ok ? SUN_I : 0.0f;
}

int sky_lite_params(const float fog[4], float dome_distance, GfxSkyParams *out, unsigned *tex) {
    const SkySun *s = &g_sky.sun;
    unsigned frame = glview_frame_number();
    uint64_t t0 = prof_now();
    float T[3], c[3], r0 = RE + 300.0f;
    int k;
    memset(out, 0, sizeof(*out));
    *tex = 0;
    /* The game's sky where it has no sun (no Latitude in the GDB). */
    if (!s->ok) return 0;
    if (frame != g_lite.frame) {
        /* Once a frame (the views share it): the hour's sun, moon and exposure when the sun has moved by a twentieth
           of a degree (the discs' colours with them); a table's rows. */
        int moved;
        g_lite.frame = frame;
        g_lite.frames++;
        if (!g_lite.lut_ok) lite_lut();
        moved = !g_lite.at_ok || s->sun[0] * g_lite.at_sun[0] + s->sun[1] * g_lite.at_sun[1] + s->sun[2] * g_lite.at_sun[2] < 0.9999996f;
        if (moved) {
            frame_consts();
            memcpy(g_lite.at_sun, s->sun, sizeof(g_lite.at_sun));
            g_lite.at_ok = 1;
            g_lite.consts++;
            /* The sun's disc and corona through the air at the eye (the dynamic sky's radiances: 2,500 and 0.004 times
               the sun's), the moon's disc fully lit (its mean albedo), as the display shows them. */
            lite_trans(r0, s->sun[1], T);
            for (k = 0; k < 3; k++) c[k] = T[k] * SUN_I * 2500.0f;
            lite_display(c, g_sky.exposure, g_lite.disc);
            for (k = 0; k < 3; k++) c[k] = T[k] * SUN_I * 0.004f;
            lite_display(c, g_sky.exposure, g_lite.corona);
            memset(g_lite.moon_disc, 0, sizeof(g_lite.moon_disc));
            if (g_sky_frame.moon[1] > -0.02f) {
                lite_trans(r0, g_sky_frame.moon[1], T);
                for (k = 0; k < 3; k++) c[k] = T[k] * (k == 2 ? 0.95f : 1.0f) * SUN_I * 0.0045f *
                    smoothstep(-0.02f, 0.02f, g_sky_frame.moon[1]) * 0.55f;
                lite_display(c, g_sky.exposure, g_lite.moon_disc);
            }
        }
        if (g_lite.row < 0 && moved) {
            float key[3], key_i;
            int moon;
            lite_key(key, &key_i, &moon);
            if (!g_lite.tex || moon != g_lite.shown_moon ||
                key[0] * g_lite.shown_key[0] + key[1] * g_lite.shown_key[1] + key[2] * g_lite.shown_key[2] < 0.9999985f ||
                fabsf(g_sky.exposure - g_lite.shown_expo) > 0.02f * g_lite.shown_expo) {
                memcpy(g_lite.key, key, sizeof(key));
                g_lite.key_i = key_i;
                g_lite.key_moon = moon;
                g_lite.expo = g_sky.exposure;
                g_lite.row = 0;
                g_lite.table_t0 = 0;
            }
        }
        if (g_lite.row >= 0) {
            /* The first table whole, the next ones a few rows a frame. */
            int stop = g_lite.tex ? g_lite.row + LITE_ROWS_A_FRAME : LITE_H;
            uint64_t r_us = prof_now();
            for (; g_lite.row < LITE_H && g_lite.row < stop; g_lite.row++) lite_row(g_lite.row);
            g_lite.table_t0 += prof_now() - r_us;
            if (g_lite.row >= LITE_H) {
                GlTex t = glview_upload_rgba(&g_lite.px[0][0][0], LITE_W, LITE_H, 0);
                if (t.tex) {
                    if (g_lite.tex) glview_free_tex(g_lite.tex);
                    g_lite.tex = t.tex;
                    memcpy(g_lite.shown_key, g_lite.key, sizeof(g_lite.key));
                    g_lite.shown_expo = g_lite.expo;
                    g_lite.shown_moon = g_lite.key_moon;
                    g_lite.tables++;
                    g_lite.tables_block++;
                    g_lite.table_us = g_lite.table_t0;
                }
                g_lite.row = -1;
            }
        }
    }
    if (!g_lite.tex) {
        g_lite.us += prof_now() - t0;
        return 0;
    }
    *tex = g_lite.tex;
    /* Row 0: the table's key light's azimuth (its horizontal direction, x and z). */
    {
        float h = sqrtf(g_lite.shown_key[0] * g_lite.shown_key[0] + g_lite.shown_key[2] * g_lite.shown_key[2]);
        out->v[0][0] = h > 1e-5f ? g_lite.shown_key[0] / h : 1.0f;
        out->v[0][1] = h > 1e-5f ? g_lite.shown_key[2] / h : 0.0f;
    }
    /* Rows 1 to 3: the sun (direction, 1 / its angular radius), its disc and its corona as the display shows them.
       Rows 4, 5: the moon (direction, 1 / its angular radius), its disc fully lit, w 1 above the horizon. */
    for (k = 0; k < 3; k++) {
        out->v[1][k] = s->sun[k];
        out->v[2][k] = g_lite.disc[k];
        out->v[3][k] = g_lite.corona[k];
        out->v[4][k] = g_sky_frame.moon[k];
        out->v[5][k] = g_lite.moon_disc[k];
    }
    out->v[1][3] = 1.0f / SUN_RADIUS;
    out->v[4][3] = 1.0f / MOON_RADIUS;
    out->v[5][3] = g_sky_frame.moon[1] > -0.02f ? 1.0f : 0.0f;
    /* Row 6: the game's veil of the dome by the scene's fog (the dynamic sky's row 11, a clear sky). */
    out->v[6][0] = 0.40f;
    out->v[6][1] = 0.35f;
    out->v[6][3] = 1.0f - fog_factor(fog, dome_distance);
    g_lite.us += prof_now() - t0;
    return 1;
}

void sky_lite_prof_line(char *out, size_t cap) {
    float f = g_lite.frames ? 1.0f / (float)g_lite.frames : 0.0f;
    snprintf(out, cap,
             "prof sky: light sky (~Light Sky %g): %u tables made in this block (%u since the start, the last %.2f ms of the processor, "
             "%d rows a frame), the hour's values worked out %u times, %.3f ms a frame of the processor; the air's transmittance's table "
             "%.1f ms once; key light %s, exposure %.1f",
             (double)port_value(PORT_LIGHT_SKY), g_lite.tables_block, g_lite.tables, (double)g_lite.table_us / 1000.0, LITE_ROWS_A_FRAME,
             g_lite.consts, (double)g_lite.us / 1000.0 * (double)f, (double)g_lite.lut_us / 1000.0, g_lite.shown_moon ? "the moon" : "the sun",
             (double)g_lite.shown_expo);
    g_lite.consts = 0;
    g_lite.us = 0;
    g_lite.frames = 0;
    g_lite.tables_block = 0;
}
