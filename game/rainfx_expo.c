/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The port's rain on the cars: each vertex's exposure to the rain and its heat (rainfx.h rainfx_expo_model). */
#include "rainfx.h"

#include "common.h"
#include "gfx.h"
#include "glview.h"
#include "hash.h"
#include "jobs.h"
#include "plat.h"
#include "prof.h"
#include "vec3.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The directions of the sky a vertex is tried against, the side of each one's depth map, the share of them seen that
   counts as fully exposed, the vertex's step out along its normal before it is tried (the port's: 2 cm, against a
   surface finding itself), the file's version (2: the glass shelters what the cockpit's view draws; 3: not the glass
   the cockpit's view draws itself, whose water lies outside it). */
#define RX_DIRS 256
#define RX_SIDE 2048
#define RX_FULL 0.28f
#define RX_LIFT 0.02f
#define RX_VERSION 3u

/* The threads that make the maps at most (each holds a map of RX_SIDE x RX_SIDE floats, 16 MiB). */
#define RX_LANES 16

typedef struct RxJob {
    const RainExpoIn *in;
    float c[3], r;        /* the sphere every vertex is in */
    int lanes, insides;
    int nverts;
    const int *first;     /* each part's first vertex in the model's list */
    float *map[RX_LANES]; /* per thread: its depth map */
    uint16_t **seen;      /* per thread: the directions each vertex saw */
} RxJob;

/* The k-th direction of the upper half of the sky, equal solid angles (its cosine to the up axis uniform, the azimuth
   on the golden angle): car space, +y up. */
static void rx_dir(int k, float d[3], float u[3], float v[3]) {
    float y = ((float)k + 0.5f) / (float)RX_DIRS, s = sqrtf(fmaxf(1.0f - y * y, 0.0f)), a = (float)k * 2.39996323f, l;
    d[0] = s * cosf(a);
    d[1] = y;
    d[2] = s * sinf(a);
    /* u: horizontal, across d; v = d x u */
    u[0] = -d[2];
    u[1] = 0.0f;
    u[2] = d[0];
    l = sqrtf(u[0] * u[0] + u[2] * u[2]);
    if (l < 1e-6f) {
        u[0] = 1.0f;
        u[2] = 0.0f;
    } else {
        u[0] /= l;
        u[2] /= l;
    }
    v[0] = d[1] * u[2] - d[2] * u[1];
    v[1] = d[2] * u[0] - d[0] * u[2];
    v[2] = d[0] * u[1] - d[1] * u[0];
}

/* One triangle into the depth map (the highest toward the sky kept). x, y in texels, z the height along d. A texel's
   barycentric weights w0 and w1 (their numerators over the area) are negative exactly when their numerators are of the
   area's opposite sign (none of these quotients is small enough to round to zero): the divisions are made only for the
   texels that pass that test. */
static void rx_tri(float *map, const float *a, const float *b, const float *c) {
    float minx = fminf(a[0], fminf(b[0], c[0])), maxx = fmaxf(a[0], fmaxf(b[0], c[0]));
    float miny = fminf(a[1], fminf(b[1], c[1])), maxy = fmaxf(a[1], fmaxf(b[1], c[1]));
    float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    int x0, x1, y0, y1, x, y, up = area > 0.0f;
    if (fabsf(area) < 1e-12f) return;
    x0 = (int)floorf(minx);
    x1 = (int)ceilf(maxx);
    y0 = (int)floorf(miny);
    y1 = (int)ceilf(maxy);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > RX_SIDE - 1) x1 = RX_SIDE - 1;
    if (y1 > RX_SIDE - 1) y1 = RX_SIDE - 1;
    for (y = y0; y <= y1; y++) {
        float py = (float)y + 0.5f;
        for (x = x0; x <= x1; x++) {
            float px = (float)x + 0.5f;
            float n0 = (b[0] - px) * (c[1] - py) - (b[1] - py) * (c[0] - px);
            float n1 = (c[0] - px) * (a[1] - py) - (c[1] - py) * (a[0] - px);
            float w0, w1, w2, z;
            if (up ? n0 < 0.0f || n1 < 0.0f : n0 > 0.0f || n1 > 0.0f) continue;
            w0 = n0 / area;
            w1 = n1 / area;
            w2 = 1.0f - w0 - w1;
            if (w2 < 0.0f) continue;
            z = w0 * a[2] + w1 * b[2] + w2 * c[2];
            if (z > map[(size_t)y * RX_SIDE + x]) map[(size_t)y * RX_SIDE + x] = z;
        }
    }
}

/* The parts of one role (occluder, or glass) into the map, seen from d (u, v across it). */
static void rx_parts(const RxJob *j, float *map, const float *d, const float *u, const float *v, int glass) {
    const RainExpoIn *in = j->in;
    float scale = (float)RX_SIDE * 0.5f / j->r;
    int p, i;
    for (p = 0; p < in->nparts; p++) {
        const RainExpoPart *pt = &in->parts[p];
        if (!(glass ? pt->glass : pt->occluder) || !pt->verts || !pt->idx) continue;
        for (i = 0; i + 2 < pt->icount; i += 3) {
            float q[3][3];
            int e, m;
            for (e = 0; e < 3; e++) {
                const float *s = pt->verts + (size_t)pt->idx[i + e] * 8;
                float r[3];
                for (m = 0; m < 3; m++) r[m] = s[m] - j->c[m];
                q[e][0] = (v3_dot(r, u) * scale) + (float)RX_SIDE * 0.5f;
                q[e][1] = (v3_dot(r, v) * scale) + (float)RX_SIDE * 0.5f;
                q[e][2] = v3_dot(r, d);
            }
            rx_tri(map, q[0], q[1], q[2]);
        }
    }
}

/* Each vertex of the outside's parts and of the glass (late 0) or of the rest the cockpit's view draws (1), stepped out
   along its normal: seen from d when nothing of the map stands above it toward d (a texel and a half of slack, the
   map's own step). */
static void rx_try(const RxJob *j, const float *map, const float *d, const float *u, const float *v, uint16_t *seen,
                   int late) {
    const RainExpoIn *in = j->in;
    float scale = (float)RX_SIDE * 0.5f / j->r, texel = 2.0f * j->r / (float)RX_SIDE;
    int p, i;
    for (p = 0; p < in->nparts; p++) {
        const RainExpoPart *pt = &in->parts[p];
        if (!pt->verts || (pt->inside && !pt->glass) != late) continue;
        for (i = 0; i < pt->vcount; i++) {
            const float *s = pt->verts + (size_t)i * 8;
            float r[3], x, y, z;
            int m, ix, iy;
            for (m = 0; m < 3; m++) r[m] = s[m] + s[3 + m] * RX_LIFT - j->c[m];
            x = v3_dot(r, u) * scale + (float)RX_SIDE * 0.5f;
            y = v3_dot(r, v) * scale + (float)RX_SIDE * 0.5f;
            z = v3_dot(r, d);
            ix = (int)x;
            iy = (int)y;
            if (ix < 0 || iy < 0 || ix >= RX_SIDE || iy >= RX_SIDE || z >= map[(size_t)iy * RX_SIDE + ix] - 1.5f * texel)
                seen[j->first[p] + i]++;
        }
    }
}

/* The direction k on the thread `lane` (its own map and counts): its depth map of the occluding parts and the outside's
   vertices tried against it, the glass's too (the cockpit's own windscreen: its water lies outside it, under the same
   sky as the body's glass); then the glass added to it and the other vertices the cockpit's view draws tried (behind
   its windows a closed cockpit stays dry, an open one still takes the rain from above). Each vertex's count is a sum
   over the directions: the same whichever thread tried which. */
static void rx_direction(void *arg, int k, int lane) {
    RxJob *j = (RxJob *)arg;
    float *map = j->map[lane], d[3], u[3], v[3];
    uint16_t *seen = j->seen[lane];
    size_t t;
    rx_dir(k, d, u, v);
    for (t = 0; t < (size_t)RX_SIDE * RX_SIDE; t++) map[t] = -1e30f;
    rx_parts(j, map, d, u, v, 0);
    rx_try(j, map, d, u, v, seen, 0);
    if (j->insides) {
        rx_parts(j, map, d, u, v, 1);
        rx_try(j, map, d, u, v, seen, 1);
    }
}

/* The threads' maps and counts let go of. */
static void rx_lanes_free(RxJob *j) {
    int c;
    for (c = 0; c < j->lanes; c++) {
        free(j->seen[c]);
        free(j->map[c]);
    }
    free(j->seen);
}

/* The heat of a point: each ellipsoid's sat(k 0.2 (1 - d)^2), d its distance scaled by the radii, combined as a screen. */
static float rx_heat(const RainExpoIn *in, const float *p) {
    float h = 0.0f;
    int e;
    for (e = 0; e < in->nheat; e++) {
        const float *q = in->heat[e];
        float dx = (p[0] - q[0]) / q[3], dy = (p[1] - q[1]) / q[4], dz = (p[2] - q[2]) / q[5];
        float d = sqrtf(dx * dx + dy * dy + dz * dz), c;
        if (d >= 1.0f) continue;
        c = q[6] * 0.2f * (1.0f - d) * (1.0f - d);
        if (c > 1.0f) c = 1.0f;
        h = h * (1.0f - c) + c;
    }
    return h;
}

static void rx_cache_path(uint64_t key, char *out, size_t cap) {
    snprintf(out, cap, "%s/rainexp/%016llx.bin", plat_cache_dir(), (unsigned long long)key);
}

/* The cache's key: the version and the settings, every part's vertices (place, normal), triangles and role, the heat. */
static uint64_t rx_key(const RainExpoIn *in) {
    uint64_t key = FNV1A64_START;
    unsigned version = RX_VERSION;
    int p;
    key = fnv1a64(key, &version, sizeof(version));
    for (p = 0; p < in->nparts; p++) {
        const RainExpoPart *pt = &in->parts[p];
        int i;
        key = fnv1a64(key, &pt->vcount, sizeof(pt->vcount));
        key = fnv1a64(key, &pt->occluder, sizeof(pt->occluder));
        key = fnv1a64(key, &pt->glass, sizeof(pt->glass));
        key = fnv1a64(key, &pt->inside, sizeof(pt->inside));
        if (!pt->verts) continue;
        for (i = 0; i < pt->vcount; i++) key = fnv1a64(key, pt->verts + (size_t)i * 8, 6 * sizeof(float));
        if ((pt->occluder || pt->glass) && pt->idx) key = fnv1a64(key, pt->idx, sizeof(uint16_t) * (size_t)pt->icount);
    }
    key = fnv1a64(key, in->heat, sizeof(in->heat[0]) * (size_t)in->nheat);
    return key;
}

/* The exposure and heat of n vertices read from the cache's file: 0 when it has none for them. */
static int rx_cache_read(const char *path, uint8_t *rg, int n) {
    FILE *f = fopen(path, "rb");
    int from_cache = 0;
    if (f) {
        uint32_t head[2] = {0, 0};
        if (fread(head, sizeof(head), 1, f) == 1 && head[0] == 0x31505852u && head[1] == (uint32_t)n &&
            fread(rg, 1, (size_t)n * 2, f) == (size_t)n * 2)
            from_cache = 1;
        fclose(f);
    }
    return from_cache;
}

/* The exposure and heat of n vertices written to the cache's file. */
static void rx_cache_write(const char *path, const uint8_t *rg, int n) {
    char dir[PATH_CAP];
    FILE *f;
    snprintf(dir, sizeof(dir), "%s/rainexp", plat_cache_dir());
    plat_mkdir(plat_cache_dir());
    plat_mkdir(dir);
    f = fopen(path, "wb");
    if (f) {
        uint32_t head[2] = {0x31505852u, (uint32_t)n};
        fwrite(head, sizeof(head), 1, f);
        fwrite(rg, 1, (size_t)n * 2, f);
        fclose(f);
    }
}

GlTex rainfx_expo_model(const RainExpoIn *in, int *first) {
    GlTex none = {0, 0, 0};
    GlTex tex;
    RxJob job;
    int p, n = 0, rows, k, from_cache = 0, kept = 0, dropped = 0, cock_n = 0, cock_sum = 0;
    uint8_t *rg = 0, *rgba;
    uint64_t key, t0 = prof_now();
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    char path[PATH_CAP], line[320];
    if (!in || in->nparts <= 0) return none;
    for (p = 0; p < in->nparts; p++) {
        const RainExpoPart *pt = &in->parts[p];
        first[p] = n;
        if (pt->verts) n += pt->vcount;
    }
    if (n <= 0) return none;
    key = rx_key(in);
    rg = malloc((size_t)n * 2);
    if (!rg) return none;
    rx_cache_path(key, path, sizeof(path));
    from_cache = rx_cache_read(path, rg, n);
    if (!from_cache) {
        Jobs *pool;
        int cores = thread_core_count(), c, failed = 0;
        for (p = 0; p < in->nparts; p++) {
            const RainExpoPart *pt = &in->parts[p];
            int i, m;
            if (!pt->verts) continue;
            for (i = 0; i < pt->vcount; i++)
                for (m = 0; m < 3; m++) {
                    float v = pt->verts[(size_t)i * 8 + m];
                    if (v < lo[m]) lo[m] = v;
                    if (v > hi[m]) hi[m] = v;
                }
        }
        memset(&job, 0, sizeof(job));
        job.in = in;
        for (k = 0; k < 3; k++) job.c[k] = 0.5f * (lo[k] + hi[k]);
        job.r = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2])) + RX_LIFT + 0.05f;
        /* the directions taken one by one by the machine's threads (RX_LANES at most), each with its map and counts */
        job.lanes = cores > RX_LANES ? RX_LANES : cores < 1 ? 1 : cores;
        job.nverts = n;
        job.first = first;
        for (p = 0; p < in->nparts; p++) job.insides |= in->parts[p].inside && !in->parts[p].glass && in->parts[p].verts;
        job.seen = calloc((size_t)job.lanes, sizeof(uint16_t *));
        if (!job.seen) {
            free(rg);
            return none;
        }
        pool = job.lanes > 1 ? jobs_create("rain exposure", job.lanes - 1, THREAD_CORE_ANY, 256 * 1024) : 0;
        job.lanes = 1 + jobs_workers(pool);
        for (c = 0; c < job.lanes; c++) {
            job.seen[c] = calloc((size_t)n, sizeof(uint16_t));
            job.map[c] = malloc(sizeof(float) * RX_SIDE * RX_SIDE);
            if (!job.seen[c] || !job.map[c]) failed = 1;
        }
        if (!failed) jobs_run_lanes(pool, rx_direction, &job, RX_DIRS);
        jobs_free(pool);
        if (failed) {
            /* (no memory for the maps: none this run) */
            rx_lanes_free(&job);
            free(rg);
            return none;
        }
        /* exposure = sat(seen / (256 x 0.28)) on 0..127, heat on 0..255; a part none of whose vertices passes 10/127
           takes none (a closed cockpit's inside stays dry) */
        for (p = 0; p < in->nparts; p++) {
            const RainExpoPart *pt = &in->parts[p];
            int i, top = 0;
            if (!pt->verts) continue;
            for (i = 0; i < pt->vcount; i++) {
                int v = first[p] + i, s = 0, e;
                for (c = 0; c < job.lanes; c++) s += job.seen[c][v];
                e = (int)(127.0f * fminf((float)s / ((float)RX_DIRS * RX_FULL), 1.0f) + 0.5f);
                rg[(size_t)v * 2] = (uint8_t)e;
                rg[(size_t)v * 2 + 1] = (uint8_t)(255.0f * rx_heat(in, pt->verts + (size_t)i * 8) + 0.5f);
                if (e > top) top = e;
            }
            if (pt->inside) {
                for (i = 0; i < pt->vcount && top > 10; i++) cock_sum += rg[(size_t)(first[p] + i) * 2];
                cock_n += pt->vcount;
            }
            if (top <= 10) {
                for (i = 0; i < pt->vcount; i++) rg[(size_t)(first[p] + i) * 2] = 0;
                dropped++;
            } else {
                kept++;
            }
        }
        rx_lanes_free(&job);
        rx_cache_write(path, rg, n);
    }
    /* the texture: 1024 vertices a row, R the exposure (0..127), G the heat */
    rows = (n + 1023) / 1024;
    rgba = calloc((size_t)rows * 1024, 4);
    if (!rgba) {
        free(rg);
        return none;
    }
    for (k = 0; k < n; k++) {
        rgba[(size_t)k * 4] = rg[(size_t)k * 2];
        rgba[(size_t)k * 4 + 1] = rg[(size_t)k * 2 + 1];
        rgba[(size_t)k * 4 + 3] = 255;
    }
    tex = gfx_tex_rgba(rgba, 1024, rows, 0);
    free(rgba);
    if (in->keep) {
        *in->keep = rg;
        rg = 0;
    }
    free(rg);
    if (from_cache) {
        snprintf(line, sizeof(line), "rain on the cars: %s: the exposure of %d vertices read from the cache (%.1f ms)", in->name ? in->name : "a car",
                 n, (double)(prof_now() - t0) * 1e-3);
    } else {
        snprintf(line, sizeof(line), "rain on the cars: %s: the exposure of %d vertices made (%d directions, %d x %d maps; %d parts kept, %d dry; "
                 "drawn in the cockpit's view %d vertices, their mean exposure %.2f; %.0f ms)", in->name ? in->name : "a car", n, RX_DIRS, RX_SIDE,
                 RX_SIDE, kept, dropped, cock_n, cock_n ? (double)cock_sum / (127.0 * cock_n) : 0.0, (double)(prof_now() - t0) * 1e-3);
    }
    glview_log(line);
    if (tex.w != 1024) {
        /* (the GPU's memory short: a smaller texture would not map vertices to texels) */
        gfx_tex_free(tex.tex);
        return none;
    }
    return tex;
}
