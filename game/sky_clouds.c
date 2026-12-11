/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The sky's clouds: the noise volume (the port's own data), the clouds' weather map (~Sky Cloud Map), the weather as
   clouds and their thresholds, the middle and high layers (~Sky Variety, ~Sky Cloud Layers). */

#include "sky.h"

#include "common.h"
#include "glview.h"
#include "hash.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "sky_internal.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ATLAS_H (LUT_Y + 68)

static float q2d_of(const float q[4], float cov);

/* ---- the noise volume (the port's own data) ---- */

static float cell_u(int x, int y, int z, int period, uint32_t salt) {
    x = ((x % period) + period) % period;
    y = ((y % period) + period) % period;
    z = ((z % period) + period) % period;
    return (float)(hash32_mix((uint32_t)(x + 131 * y + 17161 * z) * 2654435761u ^ salt) >> 8) * (1.0f / 16777216.0f);
}

/* Worley's F1 over `cells` cells a period (p in 0..1 of the period), inverted: 1 at a feature point. */
static float worley(float px, float py, float pz, int cells, uint32_t salt) {
    float x = px * (float)cells, y = py * (float)cells, z = pz * (float)cells, best = 9.0f;
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z), a, b, c;
    for (c = -1; c <= 1; c++)
        for (b = -1; b <= 1; b++)
            for (a = -1; a <= 1; a++) {
                int cx = ix + a, cy = iy + b, cz = iz + c;
                float fx = (float)cx + cell_u(cx, cy, cz, cells, salt), fy = (float)cy + cell_u(cx, cy, cz, cells, salt ^ 0x51ED270Bu),
                      fz = (float)cz + cell_u(cx, cy, cz, cells, salt ^ 0xA341316Cu);
                float d = (fx - x) * (fx - x) + (fy - y) * (fy - y) + (fz - z) * (fz - z);
                if (d < best) best = d;
            }
    return clamp01(1.0f - sqrtf(best));
}

static float fade(float t) {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

static float grad(int x, int y, int z, int period, float dx, float dy, float dz) {
    float u = cell_u(x, y, z, period, 0x3C6EF372u) * 6.2831853f, v = cell_u(x, y, z, period, 0x1B873593u) * 2.0f - 1.0f;
    float r = sqrtf(1.0f - v * v);
    return r * cosf(u) * dx + r * sinf(u) * dy + v * dz;
}

/* Gradient noise tiling over `period` lattice cells (p in 0..1 of the period), about -1..1. */
static float perlin(float px, float py, float pz, int period) {
    float x = px * (float)period, y = py * (float)period, z = pz * (float)period;
    int ix = (int)floorf(x), iy = (int)floorf(y), iz = (int)floorf(z);
    float fx = x - (float)ix, fy = y - (float)iy, fz = z - (float)iz, u = fade(fx), v = fade(fy), w = fade(fz);
    float n000 = grad(ix, iy, iz, period, fx, fy, fz), n100 = grad(ix + 1, iy, iz, period, fx - 1, fy, fz);
    float n010 = grad(ix, iy + 1, iz, period, fx, fy - 1, fz), n110 = grad(ix + 1, iy + 1, iz, period, fx - 1, fy - 1, fz);
    float n001 = grad(ix, iy, iz + 1, period, fx, fy, fz - 1), n101 = grad(ix + 1, iy, iz + 1, period, fx - 1, fy, fz - 1);
    float n011 = grad(ix, iy + 1, iz + 1, period, fx, fy - 1, fz - 1), n111 = grad(ix + 1, iy + 1, iz + 1, period, fx - 1, fy - 1, fz - 1);
    float a = lerpf(lerpf(n000, n100, u), lerpf(n010, n110, u), v), b = lerpf(lerpf(n001, n101, u), lerpf(n011, n111, u), v);
    return lerpf(a, b, w);
}

static float perlin_fbm(float x, float y, float z, int period, int octaves) {
    float s = 0, a = 1.0f, n = 0;
    int k;
    for (k = 0; k < octaves; k++) {
        s += a * perlin(x, y, z, period << k);
        n += a;
        a *= 0.5f;
    }
    return clamp01(0.5f + 0.75f * s / n);
}

/* The atlas: R the base shape (Perlin-Worley), G and B Worley at 4/8/16 and 8/16/32 cells a period (shape erosion,
   detail), A Perlin (the weather's map, the moon's seas). Made once, about a quarter of a second. */
uint8_t *atlas_make(void) {
    uint8_t *a = calloc((size_t)ATLAS * ATLAS_H, 4);
    float *vol;
    int x, y, z, c;
    if (!a) return 0;
    vol = malloc((size_t)NV * NV * NV * 4 * sizeof(float));
    if (!vol) {
        free(a);
        return 0;
    }
    for (z = 0; z < NV; z++)
        for (y = 0; y < NV; y++)
            for (x = 0; x < NV; x++) {
                float px = ((float)x + 0.5f) / NV, py = ((float)y + 0.5f) / NV, pz = ((float)z + 0.5f) / NV;
                float w4 = worley(px, py, pz, 4, 0x1234567u), w8 = worley(px, py, pz, 8, 0x2345678u), w16 = worley(px, py, pz, 16, 0x3456789u);
                float w32 = worley(px, py, pz, 32, 0x456789Au);
                float pf = perlin_fbm(px, py, pz, 4, 4);
                float wf = w4 * 0.625f + w8 * 0.25f + w16 * 0.125f;
                float *v = vol + 4 * ((size_t)x + NV * ((size_t)y + NV * (size_t)z));
                /* Perlin carried by the Worley shape: the billows of the cumulus on a connected body. */
                v[0] = clamp01(pf * 0.55f + wf * 0.6f - 0.15f);
                v[1] = wf;
                v[2] = w8 * 0.625f + w16 * 0.25f + w32 * 0.125f;
                v[3] = perlin_fbm(px, py, pz, 2, 5);
            }
    {
        /* The spread of A (the fields without a period, sk_field, keep it; the pannus' threshold is read from it). */
        double m = 0, q = 0;
        size_t i, nv = (size_t)NV * NV * NV;
        for (i = 0; i < nv; i++) {
            double x = vol[4 * i + 3];
            m += x;
            q += x * x;
        }
        m /= (double)nv;
        g_sky.a_sd = (float)sqrt(fmax(q / (double)nv - m * m, 1e-6));
    }
    for (z = 0; z < NV; z++) {
        int tx = (z % 8) * TILE, ty = (z / 8) * TILE;
        for (y = 0; y < TILE; y++)
            for (x = 0; x < TILE; x++) {
                int vx = (x - 1 + NV) % NV, vy = (y - 1 + NV) % NV;
                const float *v = vol + 4 * ((size_t)vx + NV * ((size_t)vy + NV * (size_t)z));
                uint8_t *o = a + 4 * ((size_t)(tx + x) + (size_t)ATLAS * (size_t)(ty + y));
                for (c = 0; c < 4; c++) o[c] = (uint8_t)lrintf(clamp01(v[c]) * 255.0f);
            }
    }
    free(vol);
    return a;
}

unsigned sky_noise_tex(void) {
    if (!g_sky.tex && !g_sky.tex_tried) {
        uint64_t t0 = prof_now();
        g_sky.tex_tried = 1;
        if (!g_sky.atlas && (g_sky.atlas = atlas_make()) != 0) lut_fill(g_sky.atlas);
        if (g_sky.atlas) {
            thr_table();
            thr_update();
        }
        if (g_sky.atlas) {
            GlTex t = gfx_tex_rgba(g_sky.atlas, ATLAS, ATLAS_H, 0);
            g_sky.tex = t.tex;
        }
        {
            char line[160];
            snprintf(line, sizeof(line), "sky: noise volume %dx%dx%d made in %.0f ms (texture %s)", NV, NV, NV, (double)(prof_now() - t0) / 1000.0,
                     g_sky.tex ? "made" : "refused");
            glview_log(line);
        }
    }
    return g_sky.tex;
}

/* The atlas read on the processor as the program reads it (bilinear in a slice, linear between two slices). */
static void noise_at(float x, float y, float z, float out[4]) {
    float q[3] = {x, y, z}, fz;
    int k, z0, z1, c;
    for (k = 0; k < 3; k++) q[k] -= floorf(q[k] / NV) * NV;
    z0 = (int)floorf(q[2]);
    fz = q[2] - (float)z0;
    z1 = z0 + 1 >= NV ? 0 : z0 + 1;
    for (c = 0; c < 4; c++) out[c] = 0;
    for (k = 0; k < 2; k++) {
        int zz = k ? z1 : z0, tx = (zz % 8) * TILE, ty = (zz / 8) * TILE;
        float u = q[0] + 1.0f, v = q[1] + 1.0f, w = k ? fz : 1.0f - fz;
        int iu = (int)floorf(u), iv = (int)floorf(v);
        float fu = u - (float)iu, fv = v - (float)iv;
        if (iu > TILE - 2) iu = TILE - 2;
        if (iv > TILE - 2) iv = TILE - 2;
        for (c = 0; c < 4; c++) {
            const uint8_t *p = g_sky.atlas + 4 * ((size_t)(tx + iu) + (size_t)ATLAS * (size_t)(ty + iv)) + c;
            float a = lerpf((float)p[0], (float)p[4], fu), b = lerpf((float)p[4 * ATLAS], (float)p[4 * ATLAS + 4], fu);
            out[c] += w * lerpf(a, b, fv) * (1.0f / 255.0f);
        }
    }
}

/* ---- the clouds' weather map (~Sky Cloud Map; docs/PORTING.md "The clouds' weather map (port choice)") ----
   A map of the weather under the low layer, made once a run from the port's own noise (tiling every MAP_SPAN, so the
   wind carries it without a seam): R the coverage's spread (clear spells of 10 to 40 km, clusters of about 7 km,
   equalised: a uniform share 0..1), G the cells' strength (taller, more convective clouds where high; equalised), B and
   A a warp of the volume's reads (each about 0.5, up to MAP_WARP either way, over 7 to 14 km). The program reads it
   once a point (sk_warp, at the point before the warp) and takes the volume at the warped point; so does the processor
   (map_at). */
#define MAP_N 256
#define MAP_SPREAD 1.25f        /* the weather's spread of the coverage over the map against the volume's own */
#define MAP_SCALE 1.6f          /* the volume's scale against its own without the map */

int g_map_on = -1;
uint8_t *g_map;
static unsigned g_map_tex;
static int g_map_tried;

int sky_cloud_map_on(void) {
    if (g_map_on < 0) g_map_on = port_on(PORT_SKY_CLOUD_MAP) ? 1 : 0;
    return g_map_on;
}

/* A field brought to a uniform share 0..1 by its rank (pairs value, index). */
static void map_equalise(float *pairs, float *out, int n) {
    int i;
    qsort(pairs, (size_t)n, 2 * sizeof(float), cmp_first_float);
    for (i = 0; i < n; i++) out[(int)pairs[2 * i + 1]] = (float)i / (float)(n - 1);
}

uint8_t *map_make(void) {
    const int n = MAP_N * MAP_N;
    float *r = malloc(sizeof(float) * (size_t)n), *g = malloc(sizeof(float) * (size_t)n), *pr = malloc(sizeof(float) * 2 * (size_t)n),
          *pg = malloc(sizeof(float) * 2 * (size_t)n);
    uint8_t *m = malloc((size_t)n * 4);
    int x, y, i;
    if (!r || !g || !pr || !pg || !m) {
        free(r), free(g), free(pr), free(pg), free(m);
        return 0;
    }
    for (y = 0; y < MAP_N; y++)
        for (x = 0; x < MAP_N; x++) {
            float px = ((float)x + 0.5f) / MAP_N, py = ((float)y + 0.5f) / MAP_N, c, s, wx, wz;
            i = y * MAP_N + x;
            /* the coverage: spells (periods of 2 to 8 lattice cells over the map: 41 to 10 km), clusters (Worley's
               cells, 12 over the map), a little of the finer octaves */
            c = 0.30f * perlin(px, py, 0.13f, 2) + 0.40f * perlin(px, py, 0.29f, 4) + 0.30f * perlin(px, py, 0.41f, 8) +
                0.18f * perlin(px, py, 0.57f, 16) + 0.30f * worley(px, py, 0.5f, 12, 0x6A09E667u);
            /* the cells' strength: its own octaves */
            s = 0.45f * perlin(px, py, 0.83f, 4) + 0.35f * perlin(px, py, 0.19f, 8) + 0.25f * perlin(px, py, 0.67f, 16);
            /* the warp: two smooth fields of periods 6 and 12 over the map (14 and 7 km) */
            wx = 0.7f * perlin(px, py, 0.33f, 6) + 0.3f * perlin(px, py, 0.91f, 12);
            wz = 0.7f * perlin(px, py, 0.66f, 6) + 0.3f * perlin(px, py, 0.07f, 12);
            pr[2 * i] = c, pr[2 * i + 1] = (float)i;
            pg[2 * i] = s, pg[2 * i + 1] = (float)i;
            m[4 * i + 2] = (uint8_t)lrintf(clamp01(0.5f + wx * 0.9f) * 255.0f);
            m[4 * i + 3] = (uint8_t)lrintf(clamp01(0.5f + wz * 0.9f) * 255.0f);
        }
    map_equalise(pr, r, n);
    map_equalise(pg, g, n);
    for (i = 0; i < n; i++) {
        m[4 * i] = (uint8_t)lrintf(r[i] * 255.0f);
        m[4 * i + 1] = (uint8_t)lrintf(g[i] * 255.0f);
    }
    free(r), free(g), free(pr), free(pg);
    return m;
}

unsigned sky_cloud_map_tex(void) {
    if (!sky_cloud_map_on()) return 0;
    if (!g_map_tried) {
        uint64_t t0 = prof_now();
        char line[160];
        g_map_tried = 1;
        if (!g_map) g_map = map_make();
        if (g_map) {
            GlTex t = gfx_tex_rgba(g_map, MAP_N, MAP_N, 1);
            g_map_tex = t.tex;
        }
        snprintf(line, sizeof(line), "sky: the clouds' weather map %d x %d over %.0f km made in %.0f ms (~Sky Cloud Map, texture %s)", MAP_N, MAP_N,
                 (double)MAP_SPAN / 1000.0, (double)(prof_now() - t0) / 1000.0, g_map_tex ? "made" : "refused");
        glview_log(line);
    }
    return g_map_tex;
}

/* The map at a world point (x, z), bilinear and repeating as the program reads it: 0..1 each. */
static void map_at(float x, float z, float out[4]) {
    float u = x / MAP_SPAN * MAP_N - 0.5f, v = z / MAP_SPAN * MAP_N - 0.5f, fu, fv;
    int iu, iv, c, k;
    u -= floorf(u / MAP_N) * MAP_N;
    v -= floorf(v / MAP_N) * MAP_N;
    iu = (int)floorf(u), iv = (int)floorf(v);
    fu = u - (float)iu, fv = v - (float)iv;
    for (c = 0; c < 4; c++) {
        float t[4];
        for (k = 0; k < 4; k++) {
            int a = (iu + (k & 1)) % MAP_N, b = (iv + (k >> 1)) % MAP_N;
            t[k] = (float)g_map[4 * (b * MAP_N + a) + c] * (1.0f / 255.0f);
        }
        out[c] = lerpf(lerpf(t[0], t[1], fu), lerpf(t[2], t[3], fu), fv);
    }
}

/* The warp of a world point by the map read there (sk_warp): w moved in x and z, m the map. */
static void map_warp(float w[3], float m[4]) {
    map_at(w[0], w[2], m);
    w[0] += (m[2] - 0.5f) * MAP_WARP * 2.0f;
    w[2] += (m[3] - 0.5f) * MAP_WARP * 2.0f;
}

/* ---- the weather as clouds (the port's design) ---- */

static void cloud_shape_base(CloudShape *c) {
    float k = g_sky.kind;
    c->cov = g_sky.cov;
    c->kind = k;
    c->dark = g_sky.dark;
    c->sigma = 0.060f * (1.0f + 1.0f * g_sky.dark);
    c->anvil = 0.0f;
    if (g_sky.variety) {
        /* The session's regime (~Sky Variety): its base and thickness, the spread and scale of its weather's map, its
           erosion; a rain's deck still hangs a little lower. */
        const SkyRegime *r = &g_sky.cur;
        c->base = r->base * (1.0f - 0.2f * g_sky.rain);
        c->top = c->base + r->thick;
        c->var = r->var * (1.0f - smoothstep(0.85f, 1.0f, c->cov));
        c->detail = r->detail;
        c->s_base = (float)NV / (7200.0f * r->size);
        c->s_map = (float)NV / (48000.0f * r->map);
        c->s_detail = (float)NV / (1600.0f * r->size);
        c->anvil = r->anvil;
        return;
    }
    if (k < 0.5f) {
        c->base = lerpf(700.0f, 1400.0f, k * 2.0f);
        c->top = lerpf(2300.0f, 3600.0f, k * 2.0f);
    } else {
        c->base = lerpf(1400.0f, 900.0f, (k - 0.5f) * 2.0f);
        c->top = lerpf(3600.0f, 7500.0f, (k - 0.5f) * 2.0f);
    }
    /* The coverage varies over the map (the weather's map: clear spells and darker patches), less when overcast. */
    /* The session's layer a little lower or higher, its clouds larger or smaller (sky_session); a rain's deck hangs
       lower (a third lower in a downpour). */
    c->base *= g_sky.var_base * (1.0f - 0.35f * g_sky.rain);
    c->top *= g_sky.var_base;
    c->var = 0.45f * (1.0f - smoothstep(0.75f, 1.0f, c->cov));
    c->detail = 0.35f;
    c->s_base = (float)NV / (7200.0f * g_sky.var_size);
    c->s_map = (float)NV / 48000.0f;
    c->s_detail = (float)NV / (1600.0f * g_sky.var_size);
}

/* The shape of the moment; with ~Sky Cloud Map the volume read MAP_SCALE times smaller (the map holds the clouds' layout
   now: more clouds, each as tall and narrower, a cumulus about as wide as it is tall). */
void cloud_shape(CloudShape *c) {
    cloud_shape_base(c);
    if (g_map_on > 0) c->s_base *= MAP_SCALE;
}

static float hgrad(float h, float kind, float anvil) {
    float st = clamp01(h / 0.1f) * clamp01((0.3f - h) / 0.1f + 0.0f);
    /* (~Sky Cloud Map: the cumulus's base flat, full 6 % above the layer's base, its top rounded over its last 30 %) */
    float cu = g_map_on > 0 ? clamp01(h / 0.06f) * clamp01((0.65f - h) / 0.3f)
        : clamp01(h / 0.25f) * clamp01((0.65f - h) / 0.25f);
    /* The cumulonimbus; with an anvil (~Sky Variety) its top flattened and spread: the shape raised over its last
       third, cut sharply at the top. */
    float cb = clamp01(h / 0.1f) * clamp01((1.0f - h) / lerpf(0.3f, 0.06f, anvil)) *
        (1.0f + 0.9f * anvil * smoothstep(0.68f, 0.86f, h));
    float a = clamp01(kind * 2.0f), b = clamp01(kind * 2.0f - 1.0f);
    /* Brought back to 0..1 by its highest value (the anvil's raise, 1.9 at the most): the cut (cloud_at, sk_cloud)
       takes the shape's excess over its threshold as a share of the room left above it up to 1. Above 1 the thresholds
       of the lower coverages passed 1 and that share changed sign: under a storm the sky's columns filled whole where
       the shape is empty, emptied where it is dense, a clear band and its sparkles where the threshold crossed 1 (the
       user's report: "the sky clears as the storm comes"). */
    return lerpf(lerpf(st, cu, a), cb, b) / (1.0f + 0.9f * anvil * b);
}

/* The volume's base shape at a world point w (wind applied), before the height profile; *hp the height h (0..1 in the
   layer) where the profile is read: the layer's base and top uneven (its Perlin: a deck hangs lower in places). The
   volume is read turned 28 degrees (sk_rb; its detail -47 degrees, sk_erode: their tiles share no axis) and, with
   ~Sky Cloud Map, shifted along its height by the map's warp (ys voxels: two tiles side by side read other slices). */
#define VOL_YSHIFT 32.0f /* the shift's reach (voxels) for the map's warp fields' sum about 0 (each 0..1) */
static float shape_base_u(const CloudShape *s, const float w[3], float h, float uneven, float ys, float *hp) {
    float n[4], fbm, x = w[0] * 0.88295f - w[2] * 0.46947f, z = w[0] * 0.46947f + w[2] * 0.88295f;
    noise_at(x * s->s_base, w[1] * s->s_base + ys, z * s->s_base, n);
    fbm = n[1] * 0.625f + n[2] * 0.25f + n[3] * 0.125f;
    *hp = clamp01(h - (n[3] - 0.5f) * uneven);
    return clamp01((n[0] - (fbm - 1.0f)) / (2.0f - fbm));
}

static float shape_base(const CloudShape *s, const float w[3], float h, float *hp) {
    return shape_base_u(s, w, h, 0.3f, 0.0f, hp);
}

/* ~Sky Cloud Map: the kind at a point of the map (its cells' strength about the weather's), the height it is read at
   (the layer's profile stretched: up to 1.3 times taller, down to 0.7), the base's unevenness (within 3 % for a cumulus,
   the stratus's and the storm's 15 %). The program's sk_shape. */
static float map_kind(float kind, const float m[4]) {
    return clamp01(kind + (m[1] - 0.5f) * MAP_KIND);
}

static float map_uneven(float k) {
    return lerpf(0.3f, 0.06f, clamp01(1.0f - fabsf(k * 2.0f - 1.0f) * 2.0f));
}

/* The shape before its threshold: the volume's base shape carried by the height profile of the kind at h. */
static float shape_at(const CloudShape *s, const float w[3], float h, float kind) {
    float hp, base = shape_base(s, w, h, &hp);
    return base * hgrad(hp, kind, s->anvil);
}

/* The threshold the shape must pass for a coverage (the program's sk_thr): between the five of the kind and the anvil
   of the moment (thr_update), the shares 0, 1/4, 1/2, 3/4 and 1 of the sky's columns covered. */
static float thr_of(float cov) {
    float x = clamp01(cov) * 4.0f;
    int i = (int)x;
    if (i >= 4) return g_sky.thr[4];
    return lerpf(g_sky.thr[i], g_sky.thr[i + 1], x - (float)i);
}

/* The cloud's density (0..1) at a world point w (wind applied) and height h in the layer, without the detail. */
float cloud_at(const CloudShape *s, const float w0[3], float h) {
    float m[4], base, cov, thr, hb = h * (s->top - s->base), w[3];
    if (!g_sky.atlas || h <= 0.0f || h >= 1.0f) return 0;
    /* the layer's lean (the program's sk_world) */
    w[0] = w0[0] - g_sky.shear[0] * hb * hb;
    w[1] = w0[1];
    w[2] = w0[2] - g_sky.shear[1] * hb * hb;
    if (g_map_on > 0 && g_map) {
        /* ~Sky Cloud Map (the program's sk_world, sk_shape, sk_thrat) */
        float ww[3] = {w[0], w[1], w[2]}, k, hp;
        map_warp(ww, m);
        k = map_kind(s->kind, m);
        base = shape_base_u(s, ww, h / lerpf(0.7f, 1.3f, m[1]), map_uneven(k), (m[2] + m[3] - 1.0f) * VOL_YSHIFT, &hp) * hgrad(hp, k, s->anvil);
        cov = clamp01(s->cov + (m[0] - 0.5f) * s->var * 2.0f * MAP_SPREAD);
        thr = thr_of(cov);
        return clamp01((base - thr) / fmaxf(1.0f - thr, 1e-3f));
    }
    base = shape_at(s, w, h, s->kind);
    noise_at((w[0] * 0.45399f - w[2] * 0.89101f) * s->s_map, (w[0] * 0.89101f + w[2] * 0.45399f) * s->s_map, 31.5f, m);
    cov = clamp01(s->cov + (m[3] - 0.5f) * s->var * 2.0f);
    thr = thr_of(cov);
    return clamp01((base - thr) / fmaxf(1.0f - thr, 1e-3f));
}

static int cmp_float(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* The coverage's thresholds, measured on the volume: each column's highest shape value over its height (the kind's
   profile), sorted; the threshold of a coverage c leaves the share c of the columns over it. They depend on the kind
   and the anvil (the profile) only: measured once a run for the kinds 0, 1/16 .. 1 and the anvils 0, 1/2 and 1 (an
   anvil acts above the kind 1/2 only) on the volume read at the clouds' size 1 (the share of the columns over a
   threshold is the volume's, whatever the scale it is seen at), then read between them every frame (thr_update): the
   cut follows the kind and the anvil continuously. (They were measured again at once whenever the kind had moved by
   0.04 or the clouds' size by 5 %, and the clouds' shapes jumped from a frame to the next as the weather changed: the
   user's report.) */
#define THR_KINDS 17
#define THR_ANVILS 3
#define THR_COLS 40
#define THR_H 16
static float g_thr_tab[THR_ANVILS][THR_KINDS][5];
static int g_thr_made;

static void thr_measure(const float *col, float kind, float anvil, float *v, float out[5]) {
    int c, k;
    for (c = 0; c < THR_COLS * THR_COLS; c++) {
        const float *p = col + (size_t)c * THR_H * 2;
        float best = 0;
        for (k = 0; k < THR_H; k++) {
            float x = p[2 * k] * hgrad(p[2 * k + 1], kind, anvil);
            if (x > best) best = x;
        }
        v[c] = best;
    }
    qsort(v, THR_COLS * THR_COLS, sizeof(float), cmp_float);
    for (k = 0; k <= 4; k++) out[k] = v[(int)((1.0f - (float)k / 4.0f) * (float)(THR_COLS * THR_COLS - 1))];
    /* Nothing passes at the coverage 0 (the shape is at most 1); everything that holds a cloud at 1. */
    out[0] = fminf(out[0] + 0.01f, 1.0f);
    out[4] = 0.0f;
}

void thr_table(void) {
    CloudShape s;
    float *col, *v;
    uint64_t t0 = prof_now();
    int i, j, k, a;
    if (g_thr_made || !g_sky.atlas) return;
    (void)sky_cloud_map_on(); /* (the cumulus's profile, hgrad) */
    col = malloc(sizeof(float) * THR_COLS * THR_COLS * THR_H * 2);
    v = malloc(sizeof(float) * THR_COLS * THR_COLS);
    if (!col || !v) {
        free(col);
        free(v);
        return;
    }
    memset(&s, 0, sizeof(s));
    s.s_base = (float)NV / 7200.0f;
    for (i = 0; i < THR_COLS; i++)
        for (j = 0; j < THR_COLS; j++)
            for (k = 0; k < THR_H; k++) {
                float h = ((float)k + 0.5f) / (float)THR_H, w[3] = {(float)i * 613.0f, 1400.0f + h * 2200.0f, (float)j * 587.0f};
                float *p = col + ((size_t)(i * THR_COLS + j) * THR_H + (size_t)k) * 2;
                p[0] = shape_base(&s, w, h, &p[1]);
            }
    for (a = 0; a < THR_ANVILS; a++)
        for (k = 0; k < THR_KINDS; k++) {
            float kind = (float)k / (float)(THR_KINDS - 1);
            if (a > 0 && kind <= 0.5f) memcpy(g_thr_tab[a][k], g_thr_tab[0][k], sizeof(g_thr_tab[a][k]));
            else thr_measure(col, kind, (float)a / (float)(THR_ANVILS - 1), v, g_thr_tab[a][k]);
        }
    free(col);
    free(v);
    g_thr_made = 1;
    {
        char line[160];
        snprintf(line, sizeof(line), "sky: the coverage's thresholds measured for %d kinds and %d anvils in %.1f ms", THR_KINDS, THR_ANVILS,
                 (double)(prof_now() - t0) / 1000.0);
        glview_log(line);
    }
}

/* The thresholds of the kind and the anvil of the moment, read between the measured ones. */
void thr_update(void) {
    CloudShape cs;
    float x, y;
    int i, j, k;
    if (!g_thr_made) return;
    cloud_shape(&cs);
    x = clamp01(cs.kind) * (float)(THR_KINDS - 1);
    y = clamp01(cs.anvil) * (float)(THR_ANVILS - 1);
    i = (int)x;
    j = (int)y;
    if (i > THR_KINDS - 2) i = THR_KINDS - 2;
    if (j > THR_ANVILS - 2) j = THR_ANVILS - 2;
    x -= (float)i;
    y -= (float)j;
    for (k = 0; k < 5; k++)
        g_sky.thr[k] = lerpf(lerpf(g_thr_tab[j][i][k], g_thr_tab[j][i + 1][k], x), lerpf(g_thr_tab[j + 1][i][k], g_thr_tab[j + 1][i + 1][k], x), y);
}

/* ---- the middle and high layers (~Sky Variety; the port's design) ----
   Two thin layers drawn as surfaces at their heights: the middle one an altostratus veil (the volume's Perlin, a period
   of 9 km) or an altocumulus field (its Worley cells, about 200 to 400 m, gathered in patches), the high one cirrus
   (its Perlin stretched along the high wind up to five times, its streaks bent into hooks by a slower warp). The same
   functions in the program (sk_midf, sk_highf). */

#define MID_SPAN 9000.0f
#define HIGH_SPAN 12000.0f

static void mid_field(float x, float z, float out[2]) {
    float a[4], b[4], s = (float)NV / MID_SPAN;
    noise_at(x * s, z * s, 5.5f, a);
    noise_at(x * s * 3.1f + 17.0f, z * s * 3.1f + 17.0f, 9.5f, b);
    out[0] = a[3] * 0.7f + b[3] * 0.3f;
    out[1] = b[2] * (0.45f + 1.1f * a[3]);
}

static float high_field(float x, float z, float streak) {
    float u = x * g_sky.hdir[0] + z * g_sky.hdir[1], v = -x * g_sky.hdir[1] + z * g_sky.hdir[0], s = (float)NV / HIGH_SPAN, st = lerpf(1.0f, 0.2f, streak);
    float w[4], n1[4], n2[4];
    noise_at(u * s * 0.25f, v * s * 0.6f, 3.5f, w);
    v += (w[3] - 0.5f) * 2500.0f;
    noise_at(u * s * st, v * s, 21.5f, n1);
    noise_at(u * s * st * 2.3f + 11.0f, v * s * 3.7f, 27.5f, n2);
    return n1[3] * 0.6f + n2[3] * 0.4f;
}

/* ---- the middle and high layers remade (~Sky Cloud Layers; docs/PORTING.md "The middle and high layers remade (port
   choice)") ----
   The same fields as the program's (k_layer_funcs), read once a run with the programs. The middle layer: its veil from
   two octaves of the volume's Perlin (9 and 3.7 km, turned 35 and 116 degrees), its cells the greater of two Worley
   fields (about 360 and 520 m, the second turned 67 degrees) in patches of 7.3 km; the high layer's cirrus three
   octaves along the high wind (the third its fibres), the second and third turned 9 and -6 degrees from the first:
   octaves whose periods and angles share no multiple, so no tile repeats. */
static int g_lay = -1;

int sky_cloud_layers_on(void) {
    if (g_lay < 0) g_lay = port_on(PORT_SKY_CLOUD_LAYERS) ? 1 : 0;
    return g_lay;
}

static void lrot(float x, float z, float c, float s, float out[2]) {
    out[0] = x * c - z * s;
    out[1] = x * s + z * c;
}

static float lay_veil(float x, float z) {
    float s = (float)NV / MID_SPAN, r[2], a[4], b[4];
    lrot(x, z, 0.8196f, 0.5729f, r);
    noise_at(r[0] * s, r[1] * s, 5.5f, a);
    lrot(x, z, -0.4447f, 0.8957f, r);
    noise_at(r[0] * (s * 2.43f) + 17.0f, r[1] * (s * 2.43f) + 17.0f, 9.5f, b);
    return a[3] * 0.62f + b[3] * 0.38f;
}

static float lay_patch(float x, float z) {
    float s = (float)NV / 7300.0f, r[2], a[4];
    lrot(x, z, 0.9323f, -0.3616f, r);
    noise_at(r[0] * s, r[1] * s, 47.5f, a);
    return a[3];
}

static float lay_cells(float x, float z, float p) {
    float s = (float)NV / MID_SPAN, r[2], a[4], b[4];
    lrot(x, z, 0.61566f, 0.78801f, r);
    noise_at(r[0] * (s * 3.1f), r[1] * (s * 3.1f), 9.5f, a);
    lrot(x, z, 0.3902f, 0.9208f, r);
    noise_at(r[0] * (s * 2.17f) + 29.0f, r[1] * (s * 2.17f) + 29.0f, 37.5f, b);
    return fmaxf(a[2], b[2] * 0.93f) * (0.45f + 1.1f * p);
}

static float lay_cirrus(float x, float z, float streak, float *fibres) {
    float u = x * g_sky.hdir[0] + z * g_sky.hdir[1], v = -x * g_sky.hdir[1] + z * g_sky.hdir[0], s = (float)NV / HIGH_SPAN, st = lerpf(1.0f, 0.2f, streak);
    float w[4], n1[4], n2[4], n3[4], q[2];
    noise_at(u * s * 0.25f, v * s * 0.6f, 3.5f, w);
    v += (w[3] - 0.5f) * 2500.0f;
    noise_at(u * s * st, v * s, 21.5f, n1);
    lrot(u, v, 0.9872f, 0.1593f, q);
    noise_at(q[0] * s * st * 2.3f + 11.0f, q[1] * s * 3.7f, 27.5f, n2);
    lrot(u, v, 0.9940f, -0.1094f, q);
    noise_at(q[0] * s * st * 3.7f + 5.0f, q[1] * s * 9.3f, 55.5f, n3);
    if (fibres) *fibres = n3[3];
    return n1[3] * 0.5f + n2[3] * 0.32f + n3[3] * 0.18f;
}

/* The share of the middle layer's thickness its three samples find full at a density d (sk_lprof: a veil fills it
   from d 0.5, a cell is a lens, thicker where denser). */
static float lay_occ(float d, float kind) {
    float hw = lerpf(clamp01(d * 2.0f), powf(fmaxf(d, 0.0f), 0.6f), kind);
    return (2.0f * smoothstep(0.0f, 0.22f, hw - 0.6667f) + smoothstep(0.0f, 0.22f, hw)) / 3.0f;
}

/* The layers' optical depth across them straight up at a world point (their winds applied): the warp and the coverage
   of the weather's map (the regime's spread by its share, less toward a full cover; its cells' strength 0.8 to 1.25
   times the depth), the fields' threshold. */
float mid_tau(float x, float z) {
    const SkyRegime *r = &g_sky.cur;
    float m[4] = {0.5f, 0.5f, 0.5f, 0.5f}, w[3] = {x, 0.0f, z}, cov, tv, tc, d;
    if (!g_sky.atlas || r->mid_cov < 0.002f) return 0;
    if (g_map_on > 0 && g_map) map_warp(w, m);
    cov = clamp01(r->mid_cov + (m[0] - 0.5f) * 1.1f * (1.0f - smoothstep(0.75f, 1.0f, r->mid_cov)));
    tv = q2d_of(g_sky.q2d[0], cov);
    tc = q2d_of(g_sky.q2d[1], cov);
    d = lerpf(smoothstep(tv - 0.1f, tv + 0.1f, lay_veil(w[0], w[2])),
              smoothstep(tc - 0.06f, tc + 0.06f, lay_cells(w[0], w[2], lay_patch(w[0], w[2]))), r->mid_kind);
    return lerpf(2.6f, 6.0f, r->mid_kind) * r->mid_op * lerpf(0.8f, 1.25f, m[1]) * d * lay_occ(d, r->mid_kind);
}

float high_tau(float x, float z) {
    const SkyRegime *r = &g_sky.cur;
    float m[4] = {0.5f, 0.5f, 0.5f, 0.5f}, w[3] = {x, 0.0f, z}, cov, t, f;
    if (!g_sky.atlas || r->hi_cov < 0.002f) return 0;
    if (g_map_on > 0 && g_map) map_warp(w, m);
    cov = fminf(clamp01(r->hi_cov + (m[0] - 0.5f) * 0.7f * (1.0f - smoothstep(0.8f, 1.0f, r->hi_cov))),
                fmaxf(r->hi_cov, 0.85f));
    t = q2d_of(g_sky.q2d[2], cov);
    return 0.45f * r->hi_op * lerpf(0.75f, 1.3f, m[1]) *
        smoothstep(t - 0.04f, t + 0.12f, lay_cirrus(w[0], w[2], r->hi_streak, &f)) *
        (0.45f + 0.55f * smoothstep(0.3f, 0.7f, f));
}

/* The threshold of a 2D layer for a coverage: between the quantiles measured at the session's start (1/4 .. 1). */
static float q2d_of(const float q[4], float cov) {
    float x = clamp01(cov) * 4.0f;
    if (x < 1.0f) return lerpf(1.02f, q[0], x);
    if (x < 2.0f) return lerpf(q[0], q[1], x - 1.0f);
    if (x < 3.0f) return lerpf(q[1], q[2], x - 2.0f);
    return lerpf(q[2], q[3], x - 3.0f);
}

/* The density (0..1) of the middle and high layers at a world point (their winds applied). */
float mid_density(float x, float z) {
    const SkyRegime *r = &g_sky.cur;
    float f[2], tv, tc;
    if (!g_sky.atlas || r->mid_cov < 0.002f) return 0;
    if (g_map_on > 0 && g_map) {
        float w[3] = {x, 0.0f, z}, m[4];
        map_warp(w, m);
        x = w[0], z = w[2];
    }
    mid_field(x, z, f);
    tv = q2d_of(g_sky.q2d[0], r->mid_cov);
    tc = q2d_of(g_sky.q2d[1], r->mid_cov);
    return lerpf(smoothstep(tv - 0.08f, tv + 0.08f, f[0]), smoothstep(tc - 0.05f, tc + 0.05f, f[1]), r->mid_kind);
}

float high_density(float x, float z) {
    const SkyRegime *r = &g_sky.cur;
    float t;
    if (!g_sky.atlas || r->hi_cov < 0.002f) return 0;
    t = q2d_of(g_sky.q2d[2], r->hi_cov);
    return smoothstep(t - 0.04f, t + 0.12f, high_field(x, z, r->hi_streak));
}

/* The 2D layers' quantiles, once a session (their fields are fixed: the high one turns with the session's wind). */
void quantiles_2d(void) {
    enum { N = 48 };
    static float v[3][N * N];
    int i, j, k;
    if (!g_sky.atlas) return;
    for (i = 0; i < N; i++)
        for (j = 0; j < N; j++) {
            float f[2], x = (float)i * 731.0f, z = (float)j * 677.0f;
            if (sky_cloud_layers_on()) {
                /* ~Sky Cloud Layers: the fields remade */
                v[0][i * N + j] = lay_veil(x, z);
                v[1][i * N + j] = lay_cells(x, z, lay_patch(x, z));
                v[2][i * N + j] = lay_cirrus(x * 1.9f, z * 1.7f, 1.0f, 0);
                continue;
            }
            mid_field(x, z, f);
            v[0][i * N + j] = f[0];
            v[1][i * N + j] = f[1];
            v[2][i * N + j] = high_field(x * 1.9f, z * 1.7f, 1.0f);
        }
    for (k = 0; k < 3; k++) {
        qsort(v[k], N * N, sizeof(float), cmp_float);
        for (j = 0; j < 4; j++) g_sky.q2d[k][j] = v[k][(int)((1.0f - (float)(j + 1) / 4.0f) * (float)(N * N - 1))];
    }
}
