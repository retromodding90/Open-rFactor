/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The faces composed on the processor: the needles' quads drawn only where they can colour (their spans row by row,
   with NEON on the console), the gauges composed, and the emulator's tests of the faces (autotest words). */
#include "cockpit.h"
#include "rearview.h"
#include "display.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"

#include "image.h"
#include "lang.h"
#include "settings.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#include "cockpit_internal.h"

/* The needle quad in face pixels (x right, y down from the top row), corners rounded to the pixel as the game does;
   the corners follow the needle bitmap's (0,0), (1,0), (1,1), (0,1) (spec_aiguilles). */
void needle_quad(const Gauge *g, int nw, int nh, float value, float xy[8]) {
    float uv[4][2];
    int i;
    needle_uvs(g, nw, nh, value, uv);
    for (i = 0; i < 4; i++) {
        xy[i * 2] = floorf(uv[i][0] * (float)g->bg_w + 0.5f);
        xy[i * 2 + 1] = floorf(uv[i][1] * (float)g->bg_h + 0.5f);
    }
}

/* Pixels a quad touches (its bounding box, one pixel wider for the bilinear footprint). */
void quad_box(const float xy[8], int r[4]) {
    float x0 = xy[0], x1 = xy[0], y0 = xy[1], y1 = xy[1];
    int i;
    for (i = 1; i < 4; i++) {
        x0 = fminf(x0, xy[i * 2]);
        x1 = fmaxf(x1, xy[i * 2]);
        y0 = fminf(y0, xy[i * 2 + 1]);
        y1 = fmaxf(y1, xy[i * 2 + 1]);
    }
    r[0] = (int)floorf(x0) - 1;
    r[1] = (int)floorf(y0) - 1;
    r[2] = (int)ceilf(x1) + 1;
    r[3] = (int)ceilf(y1) + 1;
}

/* The bitmap's texel at (u, v), bilinear and clamped as the GPU samples a clamped texture: texel centres at
   (i + 0.5) / size. */
static void sample_bilinear(const uint8_t *src, int sw, int sh, float u, float v, float out[4]) {
    float x = u * (float)sw - 0.5f, y = v * (float)sh - 0.5f;
    int x0 = (int)floorf(x), y0 = (int)floorf(y), k;
    float fx = x - (float)x0, fy = y - (float)y0;
    int xa = x0 < 0 ? 0 : x0 >= sw ? sw - 1 : x0, xb = x0 + 1 < 0 ? 0 : x0 + 1 >= sw ? sw - 1 : x0 + 1;
    int ya = y0 < 0 ? 0 : y0 >= sh ? sh - 1 : y0, yb = y0 + 1 < 0 ? 0 : y0 + 1 >= sh ? sh - 1 : y0 + 1;
    const uint8_t *p00 = src + ((size_t)ya * (size_t)sw + (size_t)xa) * 4, *p10 = src + ((size_t)ya * (size_t)sw + (size_t)xb) * 4;
    const uint8_t *p01 = src + ((size_t)yb * (size_t)sw + (size_t)xa) * 4, *p11 = src + ((size_t)yb * (size_t)sw + (size_t)xb) * 4;
    for (k = 0; k < 4; k++) {
        float top = (float)p00[k] + ((float)p10[k] - (float)p00[k]) * fx;
        float bot = (float)p01[k] + ((float)p11[k] - (float)p01[k]) * fx;
        out[k] = top + (bot - top) * fy;
    }
}

/* The needle drawn the way the GPU draws the game's quad (two triangles 0-1-2 and 0-2-3, texture coordinates
   interpolated across each, bilinear, alpha test > 0, SRC_ALPHA / INV_SRC_ALPHA), over the pixels of clip only. The
   face stays opaque. The reference of raster_needle (it visits every pixel of the quad's box): "faceold" composes with
   it, "facecheck" composes each face again with it and compares (face_test). */
void raster_quad_ref(uint8_t *dst, int dw, int dh, const int clip[4], const float xy[8], const uint8_t *src, int sw, int sh) {
    static const float k_uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    static const int k_tri[2][3] = {{0, 1, 2}, {0, 2, 3}};
    float e[2][2][3]; /* per triangle, the barycentric weights of its first two corners as a x + b y + c */
    int ok[2], box[4], x, y, t;
    if (!src || sw < 1 || sh < 1) return;
    for (t = 0; t < 2; t++) {
        const int *v = k_tri[t];
        float ax = xy[v[0] * 2], ay = xy[v[0] * 2 + 1], bx = xy[v[1] * 2], by = xy[v[1] * 2 + 1];
        float cx = xy[v[2] * 2], cy = xy[v[2] * 2 + 1];
        float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax), inv;
        ok[t] = area < -1e-6f || area > 1e-6f;
        inv = ok[t] ? 1.0f / area : 0.0f;
        e[t][0][0] = (by - cy) * inv;
        e[t][0][1] = (cx - bx) * inv;
        e[t][0][2] = (bx * cy - by * cx) * inv;
        e[t][1][0] = (cy - ay) * inv;
        e[t][1][1] = (ax - cx) * inv;
        e[t][1][2] = (cx * ay - cy * ax) * inv;
    }
    quad_box(xy, box);
    if (box[0] < clip[0]) box[0] = clip[0];
    if (box[1] < clip[1]) box[1] = clip[1];
    if (box[2] > clip[2]) box[2] = clip[2];
    if (box[3] > clip[3]) box[3] = clip[3];
    rect_clip(box, dw, dh);
    for (y = box[1]; y < box[3]; y++) {
        float py = (float)y + 0.5f;
        for (x = box[0]; x < box[2]; x++) {
            float px = (float)x + 0.5f;
            for (t = 0; t < 2; t++) {
                const int *v = k_tri[t];
                float w0, w1, w2, u, vv, s[4];
                uint8_t *d;
                int a, k;
                if (!ok[t]) continue;
                w0 = e[t][0][0] * px + e[t][0][1] * py + e[t][0][2];
                w1 = e[t][1][0] * px + e[t][1][1] * py + e[t][1][2];
                w2 = 1.0f - w0 - w1;
                /* A pixel on the shared edge 0-2 is the first triangle's (tested first). */
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                u = w0 * k_uv[v[0]][0] + w1 * k_uv[v[1]][0] + w2 * k_uv[v[2]][0];
                vv = w0 * k_uv[v[0]][1] + w1 * k_uv[v[1]][1] + w2 * k_uv[v[2]][1];
                sample_bilinear(src, sw, sh, u, vv, s);
                a = (int)(s[3] + 0.5f);
                if (a <= 0) break;
                d = dst + ((size_t)y * (size_t)dw + (size_t)x) * 4;
                for (k = 0; k < 3; k++) {
                    int c = (int)((s[k] * (float)a + (float)d[k] * (float)(255 - a)) / 255.0f + 0.5f);
                    d[k] = (uint8_t)(c > 255 ? 255 : c);
                }
                d[3] = 255;
                break;
            }
        }
    }
}
#define FACE_TEST_COST 4
#define FACE_TEST_SCALAR 8
static uint64_t g_cost_split[3]; /* "facecost": the needles' runs, picture put back, drawing (us, all gauges) */
#define PICK_RUNS 64
static struct {
    int use;               /* -1 still timing, 0 plain, 1 NEON */
    unsigned n[2];
    uint64_t us[2];
    unsigned long px[2];
} g_pick[PICK_KINDS] = {{-1, {0, 0}, {0, 0}, {0, 0}}, {-1, {0, 0}, {0, 0}, {0, 0}}};
static int g_pick_now[PICK_KINDS]; /* the form of the composition under way */

/* The form for the next composition of this kind. */
int pick_neon(int kind) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if (face_test() & FACE_TEST_SCALAR) return g_pick_now[kind] = 0;
    if (g_pick[kind].use >= 0) return g_pick_now[kind] = g_pick[kind].use;
    return g_pick_now[kind] = g_pick[kind].n[1] < g_pick[kind].n[0];
#else
    (void)kind;
    return 0;
#endif
}

/* The time and pixels of the composition just done with that form; the choice once both have PICK_RUNS. */
void pick_done(int kind, uint64_t us, int px) {
    static const char *const what[PICK_KINDS] = {"needles", "readouts"};
    int f = g_pick_now[kind];
    char line[200];
    if (g_pick[kind].use >= 0 || px <= 0 || (face_test() & FACE_TEST_SCALAR)) return;
#if !defined(__ARM_NEON) && !defined(__ARM_NEON__)
    return;
#endif
    g_pick[kind].n[f]++;
    g_pick[kind].us[f] += us;
    g_pick[kind].px[f] += (unsigned long)px;
    if (g_pick[kind].n[0] < PICK_RUNS || g_pick[kind].n[1] < PICK_RUNS) return;
    {
        double plain = (double)g_pick[kind].us[0] / (double)g_pick[kind].px[0], neon = (double)g_pick[kind].us[1] / (double)g_pick[kind].px[1];
        g_pick[kind].use = neon < plain;
        snprintf(line, sizeof(line), "cockpit faces: %s %.1f ns a pixel plain, %.1f with NEON (%u + %u compositions) -> %s", what[kind],
                 plain * 1000.0, neon * 1000.0, g_pick[kind].n[0], g_pick[kind].n[1], g_pick[kind].use ? "NEON" : "plain");
        glview_log(line);
    }
}

/* The quad's two triangles: per triangle the weights of its first two corners as a x + b y + c, with the operations of
   raster_quad_ref (the same numbers). */
typedef struct QuadSetup {
    float e[2][2][3];
    int ok[2];
} QuadSetup;

static const int k_quad_tri[2][3] = {{0, 1, 2}, {0, 2, 3}};

static void quad_setup(const float xy[8], QuadSetup *q) {
    int t;
    for (t = 0; t < 2; t++) {
        const int *v = k_quad_tri[t];
        float ax = xy[v[0] * 2], ay = xy[v[0] * 2 + 1], bx = xy[v[1] * 2], by = xy[v[1] * 2 + 1];
        float cx = xy[v[2] * 2], cy = xy[v[2] * 2 + 1];
        float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax), inv;
        q->ok[t] = area < -1e-6f || area > 1e-6f;
        inv = q->ok[t] ? 1.0f / area : 0.0f;
        q->e[t][0][0] = (by - cy) * inv;
        q->e[t][0][1] = (cx - bx) * inv;
        q->e[t][0][2] = (bx * cy - by * cx) * inv;
        q->e[t][1][0] = (cy - ay) * inv;
        q->e[t][1][1] = (ax - cx) * inv;
        q->e[t][1][2] = (cx * ay - cy * ax) * inv;
    }
}

/* Pixels: how far the runs reach beyond the exact region (the float rounding of the bounds and of the samples, both
   far smaller). */
#define SPAN_MARGIN 0.5f

/* (u, v) as raster_quad_ref interpolates them in triangle t, as functions a x + b y + c of the pixel's sample point:
   first triangle (corners 0, 1, 2) u = w1 + w2 = 1 - w0, v = w2 = 1 - w0 - w1; second (0, 2, 3) u = w1, v = w1 + w2 =
   1 - w0. */
static void quad_uv_map(const QuadSetup *q, int t, float m[2][3]) {
    const float *e0 = q->e[t][0], *e1 = q->e[t][1];
    if (t == 0) {
        m[0][0] = -e0[0];
        m[0][1] = -e0[1];
        m[0][2] = 1.0f - e0[2];
        m[1][0] = -(e0[0] + e1[0]);
        m[1][1] = -(e0[1] + e1[1]);
        m[1][2] = 1.0f - e0[2] - e1[2];
    } else {
        memcpy(m[0], e1, sizeof(m[0]));
        m[1][0] = -e0[0];
        m[1][1] = -e0[1];
        m[1][2] = 1.0f - e0[2];
    }
}

/* The point of triangle t's plane at (u, v), from the corners (the map quad_uv_map undoes). */
static void quad_point(const float xy[8], int t, float u, float v, float p[2]) {
    int k;
    for (k = 0; k < 2; k++) {
        if (t == 0) p[k] = xy[k] + u * (xy[2 + k] - xy[k]) + v * (xy[4 + k] - xy[2 + k]);
        else p[k] = xy[k] + u * (xy[4 + k] - xy[6 + k]) + v * (xy[6 + k] - xy[k]);
    }
}

/* Plain comparisons (scalar.h's minf and maxf) and integer floor and ceiling for the runs (fminf, fmaxf, floorf and
   ceilf are library calls on the console, and the runs take hundreds of them a face); the values are finite and well
   within the int range. */
static inline int ifloor(float x) {
    int i = (int)x;
    return (float)i > x ? i - 1 : i;
}

static inline int iceil(float x) {
    int i = (int)x;
    return (float)i < x ? i + 1 : i;
}

/* The pixels of the face (dw x dh) where the quad can colour: those whose sample point (x + 0.5, y + 0.5), placed in
   the picture by either triangle's (u, v), falls in one of the shape's boxes. Each triangle maps a box to a
   parallelogram: per row, its run is where u and v both lie in the box (widened by SPAN_MARGIN pixels); a row keeps
   one run, from the leftmost to the rightmost of its boxes' (flo, fhi: float rows of dh). Returns 1 when every pixel of
   the runs that lies in a triangle samples the picture (sw x sh) at texel coordinates X, Y with 0 <= X < sw - 1 and
   0 <= Y < sh - 1 (no clamping, floor = truncation: raster_needle's short path); this takes the boxes' hull carried
   from one triangle's plane to the other's. */
static int quad_spans(const QuadSetup *q, const float xy[8], const NeedleShape *s, int dw, int dh, int sw, int sh, float *flo, float *fhi,
                      Spans *out) {
    float m[2][2][3], mu[2] = {0, 0}, mv[2] = {0, 0}, iu[2] = {0, 0}, iv[2] = {0, 0}, hull[4] = {3e38f, 3e38f, -3e38f, -3e38f};
    float lim[4] = {3e38f, 3e38f, -3e38f, -3e38f};
    int box[4], t, t2, k, y, ya, yb;
    out->y0 = out->y1 = 0;
    out->safe = 1;
    if (!s || s->n < 1) return 1;
    quad_box(xy, box);
    rect_clip(box, dw, dh);
    if (box[2] <= box[0] || box[3] <= box[1]) return 1;
    for (y = box[1]; y < box[3]; y++) {
        flo[y] = 3e38f;
        fhi[y] = -3e38f;
    }
    ya = box[3];
    yb = box[1];
    for (t = 0; t < 2; t++) {
        if (!q->ok[t]) continue;
        quad_uv_map(q, t, m[t]);
        mu[t] = SPAN_MARGIN * sqrtf(m[t][0][0] * m[t][0][0] + m[t][0][1] * m[t][0][1]);
        mv[t] = SPAN_MARGIN * sqrtf(m[t][1][0] * m[t][1][0] + m[t][1][1] * m[t][1][1]);
        iu[t] = m[t][0][0] != 0.0f ? 1.0f / m[t][0][0] : 0.0f;
        iv[t] = m[t][1][0] != 0.0f ? 1.0f / m[t][1][0] : 0.0f;
    }
    for (k = 0; k < s->n; k++) {
        const float *b = s->box[k];
        hull[0] = minf(hull[0], b[0]);
        hull[1] = minf(hull[1], b[1]);
        hull[2] = maxf(hull[2], b[2]);
        hull[3] = maxf(hull[3], b[3]);
        for (t = 0; t < 2; t++) {
            float u0, u1, v0, v1, p[2], ymin = 3e38f, ymax = -3e38f;
            int c, r0, r1;
            if (!q->ok[t]) continue;
            u0 = b[0] - mu[t];
            v0 = b[1] - mv[t];
            u1 = b[2] + mu[t];
            v1 = b[3] + mv[t];
            for (c = 0; c < 4; c++) {
                quad_point(xy, t, c & 1 ? u1 : u0, c & 2 ? v1 : v0, p);
                ymin = minf(ymin, p[1]);
                ymax = maxf(ymax, p[1]);
            }
            r0 = ifloor(maxf(ymin, (float)box[1])) - 1;
            r1 = iceil(minf(ymax, (float)box[3])) + 1;
            if (r0 < box[1]) r0 = box[1];
            if (r1 > box[3]) r1 = box[3];
            for (y = r0; y < r1; y++) {
                float py = (float)y + 0.5f, ku = m[t][0][1] * py + m[t][0][2], kv = m[t][1][1] * py + m[t][1][2];
                float lo = (float)box[0], hi = (float)box[2], a, z;
                if (iu[t] != 0.0f) {
                    a = (u0 - ku) * iu[t];
                    z = (u1 - ku) * iu[t];
                    lo = maxf(lo, minf(a, z));
                    hi = minf(hi, maxf(a, z));
                } else if (ku < u0 || ku > u1) {
                    continue;
                }
                if (iv[t] != 0.0f) {
                    a = (v0 - kv) * iv[t];
                    z = (v1 - kv) * iv[t];
                    lo = maxf(lo, minf(a, z));
                    hi = minf(hi, maxf(a, z));
                } else if (kv < v0 || kv > v1) {
                    continue;
                }
                if (!(lo <= hi)) continue;
                if (lo < flo[y]) flo[y] = lo;
                if (hi > fhi[y]) fhi[y] = hi;
                if (y < ya) ya = y;
                if (y + 1 > yb) yb = y + 1;
            }
        }
    }
    if (ya >= yb) return 1;
    for (y = ya; y < yb; y++) {
        int xa = 0, xb = 0;
        if (flo[y] <= fhi[y]) {
            /* Pixel x when its centre x + 0.5 lies in [lo, hi]. */
            xa = iceil(flo[y] - 0.5f);
            xb = ifloor(fhi[y] - 0.5f) + 1;
            if (xa < box[0]) xa = box[0];
            if (xb > box[2]) xb = box[2];
        }
        out->lo[y] = (int16_t)xa;
        out->hi[y] = (int16_t)xb;
    }
    out->y0 = ya;
    out->y1 = yb;
    /* Where the runs' pixels sample: the boxes' hull (widened as the runs are), carried by one triangle's plane and read
       back by either triangle. */
    for (t = 0; t < 2; t++) {
        if (!q->ok[t]) continue;
        for (k = 0; k < 4; k++) {
            float p[2];
            quad_point(xy, t, k & 1 ? hull[2] + mu[t] : hull[0] - mu[t], k & 2 ? hull[3] + mv[t] : hull[1] - mv[t], p);
            for (t2 = 0; t2 < 2; t2++) {
                float u, v;
                if (!q->ok[t2]) continue;
                u = m[t2][0][0] * p[0] + m[t2][0][1] * p[1] + m[t2][0][2];
                v = m[t2][1][0] * p[0] + m[t2][1][1] * p[1] + m[t2][1][2];
                lim[0] = minf(lim[0], u);
                lim[1] = minf(lim[1], v);
                lim[2] = maxf(lim[2], u);
                lim[3] = maxf(lim[3], v);
            }
        }
    }
    out->safe = lim[0] * (float)sw - 0.5f >= 0.01f && lim[2] * (float)sw - 0.5f <= (float)sw - 1.01f && lim[1] * (float)sh - 0.5f >= 0.01f &&
                lim[3] * (float)sh - 0.5f <= (float)sh - 1.01f;
    return out->safe;
}

/* r gets every pixel of a (one run per row: two runs of a row become one, with what lies between). */
static void spans_join(Spans *r, const Spans *a) {
    int y;
    for (y = a->y0; y < a->y1; y++) {
        if (a->lo[y] >= a->hi[y]) continue;
        if (r->lo[y] >= r->hi[y]) {
            r->lo[y] = a->lo[y];
            r->hi[y] = a->hi[y];
        } else {
            if (a->lo[y] < r->lo[y]) r->lo[y] = a->lo[y];
            if (a->hi[y] > r->hi[y]) r->hi[y] = a->hi[y];
        }
        if (y < r->y0) r->y0 = y;
        if (y + 1 > r->y1) r->y1 = y + 1;
    }
}

/* Bytes as floats (the same values as a conversion, read from memory). */
static float g_byte_float[256];

static void byte_floats(void) {
    int k;
    if (g_byte_float[255] != 0.0f) return;
    for (k = 0; k < 256; k++) g_byte_float[k] = (float)k;
}

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
/* raster_needle's short path (s->safe) on the NEON unit, four pixels side by side: each lane does what the VFP does for
   one value, so every number is the same as raster_quad_ref's. VMLA rounds the product, then the sum, as the VFPv3's
   chained VMLA; round to nearest; VCVT to integers truncates as the C casts; the comparisons with 0 are the C ones (no
   value is NaN); NEON's flushing of denormals is never met (the barycentric weights are 0 or above 1e-13: products of
   whole corner coordinates by 1 / area, at least 1 / 512^2, and their sums; the texel weights are 0 or above 2^-30;
   the colours are bytes). Then, per pixel: the four texels and the face's pixel read straight into NEON registers, the
   bilinear sample and the blend on the four channels at once, the divisions by 255 as in raster_needle (a pixel
   whose quotient lies within 1 / 4096 of a whole number is divided on the VFP). n pixels from d, the first sampled at
   px0. */
static void needle_row_neon(uint8_t *d, int n, float px0, const QuadSetup *q, const float ry[2][2], const uint32_t *tex, int sw, float fsw,
                            float fsh) {
    static const float k_step[4] = {0, 1, 2, 3};
    static const uint32_t k_tail[5][4] = {{0, 0, 0, 0}, {~0u, 0, 0, 0}, {~0u, ~0u, 0, 0}, {~0u, ~0u, ~0u, 0}, {~0u, ~0u, ~0u, ~0u}};
    const float32x4_t step = vld1q_f32(k_step), one = vdupq_n_f32(1.0f), half = vdupq_n_f32(0.5f);
    const float32x4_t inv255 = vdupq_n_f32(1.0f / 255.0f);
    const uint32x4_t ok0 = vdupq_n_u32(q->ok[0] ? ~0u : 0u), ok1 = vdupq_n_u32(q->ok[1] ? ~0u : 0u);
    const uint32x4_t m4094 = vdupq_n_u32(4094u), rgb = vld1q_u32(k_tail[3]);
    const int32x4_t ione = vdupq_n_s32(1);
    int32_t sidx[4];
    uint32_t sin[4];
    float sfxy[8];
    int i, k;
    for (i = 0; i < n; i += 4, d += 16) {
        const float32x4_t px = vaddq_f32(vdupq_n_f32(px0 + (float)i), step);
        float32x4_t w0 = vaddq_f32(vaddq_f32(vmulq_n_f32(px, q->e[0][0][0]), vdupq_n_f32(ry[0][0])), vdupq_n_f32(q->e[0][0][2]));
        float32x4_t w1 = vaddq_f32(vaddq_f32(vmulq_n_f32(px, q->e[0][1][0]), vdupq_n_f32(ry[0][1])), vdupq_n_f32(q->e[0][1][2]));
        float32x4_t w2 = vsubq_f32(vsubq_f32(one, w0), w1);
        float32x4_t x0 = vaddq_f32(vaddq_f32(vmulq_n_f32(px, q->e[1][0][0]), vdupq_n_f32(ry[1][0])), vdupq_n_f32(q->e[1][0][2]));
        float32x4_t x1 = vaddq_f32(vaddq_f32(vmulq_n_f32(px, q->e[1][1][0]), vdupq_n_f32(ry[1][1])), vdupq_n_f32(q->e[1][1][2]));
        float32x4_t x2 = vsubq_f32(vsubq_f32(one, x0), x1);
        /* w < 0 read from the sign bit (GCC turns NEON's float comparisons into VFP ones without -ffast-math): the
           same test, as no weight of a set-up triangle is ever -0 (a sum is -0 only from two -0, and a triangle's three
           coefficients are never all zero; 1 - w0 = 0 is +0). */
        uint32x4_t in0 = vbicq_u32(ok0, vreinterpretq_u32_s32(vshrq_n_s32(
                                            vorrq_s32(vorrq_s32(vreinterpretq_s32_f32(w0), vreinterpretq_s32_f32(w1)), vreinterpretq_s32_f32(w2)), 31)));
        uint32x4_t in1 = vbicq_u32(ok1, vreinterpretq_u32_s32(vshrq_n_s32(
                                            vorrq_s32(vorrq_s32(vreinterpretq_s32_f32(x0), vreinterpretq_s32_f32(x1)), vreinterpretq_s32_f32(x2)), 31)));
        /* The first triangle wins on the shared edge, as in raster_quad_ref. */
        float32x4_t u = vbslq_f32(in0, vaddq_f32(w1, w2), x1), v = vbslq_f32(in0, w2, vaddq_f32(x1, x2));
        float32x4_t sx = vsubq_f32(vmulq_n_f32(u, fsw), half), sy = vsubq_f32(vmulq_n_f32(v, fsh), half);
        int32x4_t ix = vcvtq_s32_f32(sx), iy = vcvtq_s32_f32(sy);
        float32x4x2_t f;
        f.val[0] = vsubq_f32(sx, vcvtq_f32_s32(ix));
        f.val[1] = vsubq_f32(sy, vcvtq_f32_s32(iy));
        vst1q_s32(sidx, vmlaq_n_s32(ix, iy, sw));
        vst1q_u32(sin, vandq_u32(vorrq_u32(in0, in1), vld1q_u32(k_tail[n - i < 4 ? n - i : 4])));
        vst2q_f32(sfxy, f);
        for (k = 0; k < 4; k++) {
            const uint32_t *p;
            uint8_t *dp = d + 4 * k;
            float32x2_t fxy;
            float32x4_t v00, v10, v01, v11, vt, vb, vs, vd, num;
            uint16x8_t ab, cd;
            int32x4_t ti;
            uint32x4_t nearv;
            uint32x2_t near2;
            int a;
            if (!sin[k]) continue;
            p = tex + sidx[k];
            if (!((p[0] | p[1] | p[sw] | p[sw + 1]) >> 24)) continue; /* alpha 0: a = 0 */
            fxy = vld1_f32(sfxy + 2 * k);
            ab = vmovl_u8(vreinterpret_u8_u32(vld1_u32(p)));
            cd = vmovl_u8(vreinterpret_u8_u32(vld1_u32(p + sw)));
            v00 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(ab)));
            v10 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(ab)));
            v01 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(cd)));
            v11 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(cd)));
            vt = vmlaq_lane_f32(v00, vsubq_f32(v10, v00), fxy, 0);
            vb = vmlaq_lane_f32(v01, vsubq_f32(v11, v01), fxy, 0);
            vs = vmlaq_lane_f32(vt, vsubq_f32(vb, vt), fxy, 1);
            a = vgetq_lane_s32(vcvtq_s32_f32(vaddq_f32(vs, half)), 3);
            if (a <= 0) continue;
            vd = vcvtq_f32_u32(vmovl_u16(vget_low_u16(vmovl_u8(vreinterpret_u8_u32(vld1_dup_u32((const uint32_t *)(const void *)dp))))));
            num = vmlaq_f32(vmulq_f32(vs, vcvtq_f32_s32(vdupq_n_s32(a))), vd, vcvtq_f32_s32(vdupq_n_s32(255 - a)));
            ti = vcvtq_n_s32_f32(vmlaq_f32(half, num, inv255), 12);
            nearv = vceqq_u32(vandq_u32(vreinterpretq_u32_s32(vaddq_s32(ti, ione)), m4094), vdupq_n_u32(0));
            nearv = vandq_u32(nearv, rgb);
            near2 = vorr_u32(vget_low_u32(nearv), vget_high_u32(nearv));
            if (vget_lane_u32(vpmax_u32(near2, near2), 0)) {
                float nk[4];
                uint32_t out = 0xFF000000u;
                int j;
                vst1q_f32(nk, num);
                for (j = 0; j < 3; j++) {
                    int c = (int)(nk[j] / 255.0f + 0.5f);
                    out |= (uint32_t)(c > 255 ? 255 : c) << (8 * j);
                }
                memcpy(dp, &out, 4);
            } else {
                uint8x8_t c8 = vqmovn_u16(vcombine_u16(vqmovun_s32(vshrq_n_s32(ti, 12)), vdup_n_u16(0)));
                vst1_lane_u32((uint32_t *)(void *)dp, vorr_u32(vreinterpret_u32_u8(c8), vdup_n_u32(0xFF000000u)), 0);
            }
        }
    }
}
#endif

/* The needle quad (set up in q) drawn over the pixels of s that are also in clip, with the operations of
   raster_quad_ref in the same order: the face comes out the same, bit for bit. Shortcuts that keep every result:
   - the row's y terms are taken once (the same products);
   - a sample whose four texels have no alpha is left at once (raster_quad_ref finds alpha 0 there: the pixel stays);
   - the colour is only computed past the alpha test;
   - s->safe (quad_spans): every texel coordinate is >= 0 and leaves room for the next texel, so floorf is the
     truncation and the clamps change nothing; the four texels are read as words;
   - the blend's division by 255 then + 0.5 and truncation: the product by the float nearest 1 / 255 lands within
     5e-5 of the quotient (both roundings, and the reciprocal's own error, on values up to 255), so its truncation is
     the same whenever its fraction is more than 1 / 4096 away from a whole number; the few others are divided.
   Returns the pixels visited. */
static int raster_needle(uint8_t *dst, int dw, const QuadSetup *q, const Spans *s, const Spans *clip, const uint8_t *src, int sw, int sh) {
    const float *f8 = g_byte_float, fsw = (float)sw, fsh = (float)sh;
    const uint32_t *tex = (const uint32_t *)src;
    int y, ya = s->y0 > clip->y0 ? s->y0 : clip->y0, yb = s->y1 < clip->y1 ? s->y1 : clip->y1, n = 0;
    if (!src || sw < 1 || sh < 1) return 0;
    byte_floats();
    for (y = ya; y < yb; y++) {
        int xa = s->lo[y] > clip->lo[y] ? s->lo[y] : clip->lo[y], xb = s->hi[y] < clip->hi[y] ? s->hi[y] : clip->hi[y], x;
        float py = (float)y + 0.5f, px, ry[2][2];
        uint8_t *d;
        if (xa >= xb) continue;
        n += xb - xa;
        ry[0][0] = q->e[0][0][1] * py;
        ry[0][1] = q->e[0][1][1] * py;
        ry[1][0] = q->e[1][0][1] * py;
        ry[1][1] = q->e[1][1][1] * py;
        px = (float)xa + 0.5f;
        d = dst + ((size_t)y * (size_t)dw + (size_t)xa) * 4;
        if (s->safe) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
            if (g_pick_now[PICK_NEEDLES]) {
                needle_row_neon(d, xb - xa, px, q, (const float(*)[2])ry, tex, sw, fsw, fsh);
                continue;
            }
#endif
            for (x = xa; x < xb; x++, px += 1.0f, d += 4) {
                int t;
                for (t = 0; t < 2; t++) {
                    const uint32_t *p;
                    uint32_t c00, c10, c01, c11, dc, out;
                    float w0, w1, w2, u, v, sx, sy, fx, fy, top, bot, fa, fb;
                    int ix, iy, a, k;
                    if (!q->ok[t]) continue;
                    w0 = q->e[t][0][0] * px + ry[t][0] + q->e[t][0][2];
                    w1 = q->e[t][1][0] * px + ry[t][1] + q->e[t][1][2];
                    w2 = 1.0f - w0 - w1;
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    /* raster_quad_ref's sums of corner weights times 0 or 1, the zero terms left out (adding them
                       changes at most the sign of a zero, which the next step drops). */
                    if (t == 0) {
                        u = w1 + w2;
                        v = w2;
                    } else {
                        u = w1;
                        v = w1 + w2;
                    }
                    sx = u * fsw - 0.5f;
                    sy = v * fsh - 0.5f;
                    ix = (int)sx;
                    iy = (int)sy;
                    fx = sx - (float)ix;
                    fy = sy - (float)iy;
                    p = tex + (size_t)iy * (size_t)sw + (size_t)ix;
                    c00 = p[0];
                    c10 = p[1];
                    c01 = p[sw];
                    c11 = p[sw + 1];
                    if (!((c00 | c10 | c01 | c11) >> 24)) break; /* alpha 0: a = 0 */
                    top = f8[c00 >> 24] + (f8[c10 >> 24] - f8[c00 >> 24]) * fx;
                    bot = f8[c01 >> 24] + (f8[c11 >> 24] - f8[c01 >> 24]) * fx;
                    a = (int)(top + (bot - top) * fy + 0.5f);
                    if (a <= 0) break;
                    fa = (float)a;
                    fb = (float)(255 - a);
                    memcpy(&dc, d, 4);
                    out = 0xFF000000u;
                    for (k = 0; k < 24; k += 8) {
                        float tk = f8[(c00 >> k) & 255u] + (f8[(c10 >> k) & 255u] - f8[(c00 >> k) & 255u]) * fx;
                        float bk = f8[(c01 >> k) & 255u] + (f8[(c11 >> k) & 255u] - f8[(c01 >> k) & 255u]) * fx;
                        float num = (tk + (bk - tk) * fy) * fa + f8[(dc >> k) & 255u] * fb;
                        float r = num * (1.0f / 255.0f) + 0.5f;
                        int c = (int)(r * 4096.0f);
                        if (((c + 1) & 4095) < 2) c = (int)(num / 255.0f + 0.5f) << 12;
                        c >>= 12;
                        out |= (uint32_t)(c > 255 ? 255 : c) << k;
                    }
                    memcpy(d, &out, 4);
                    break;
                }
            }
            continue;
        }
        for (x = xa; x < xb; x++, px += 1.0f, d += 4) {
            int t;
            for (t = 0; t < 2; t++) {
                const uint8_t *p00, *p10, *p01, *p11;
                float w0, w1, w2, u, v, sx, sy, fx, fy, top, bot, fa, fb;
                int ix, iy, xa_, xb_, ya_, yb_, a, k;
                if (!q->ok[t]) continue;
                w0 = q->e[t][0][0] * px + ry[t][0] + q->e[t][0][2];
                w1 = q->e[t][1][0] * px + ry[t][1] + q->e[t][1][2];
                w2 = 1.0f - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                if (t == 0) {
                    u = w1 + w2;
                    v = w2;
                } else {
                    u = w1;
                    v = w1 + w2;
                }
                /* sample_bilinear, floorf done on the integer (exact for these values). */
                sx = u * fsw - 0.5f;
                sy = v * fsh - 0.5f;
                ix = (int)sx;
                iy = (int)sy;
                if ((float)ix > sx) ix--;
                if ((float)iy > sy) iy--;
                fx = sx - (float)ix;
                fy = sy - (float)iy;
                xa_ = ix < 0 ? 0 : ix >= sw ? sw - 1 : ix;
                xb_ = ix + 1 < 0 ? 0 : ix + 1 >= sw ? sw - 1 : ix + 1;
                ya_ = iy < 0 ? 0 : iy >= sh ? sh - 1 : iy;
                yb_ = iy + 1 < 0 ? 0 : iy + 1 >= sh ? sh - 1 : iy + 1;
                p00 = src + ((size_t)ya_ * (size_t)sw + (size_t)xa_) * 4;
                p10 = src + ((size_t)ya_ * (size_t)sw + (size_t)xb_) * 4;
                p01 = src + ((size_t)yb_ * (size_t)sw + (size_t)xa_) * 4;
                p11 = src + ((size_t)yb_ * (size_t)sw + (size_t)xb_) * 4;
                if (!(p00[3] | p10[3] | p01[3] | p11[3])) break; /* alpha 0: a = 0 */
                top = f8[p00[3]] + (f8[p10[3]] - f8[p00[3]]) * fx;
                bot = f8[p01[3]] + (f8[p11[3]] - f8[p01[3]]) * fx;
                a = (int)(top + (bot - top) * fy + 0.5f);
                if (a <= 0) break;
                fa = (float)a;
                fb = (float)(255 - a);
                for (k = 0; k < 3; k++) {
                    float tk = f8[p00[k]] + (f8[p10[k]] - f8[p00[k]]) * fx;
                    float bk = f8[p01[k]] + (f8[p11[k]] - f8[p01[k]]) * fx;
                    int c = (int)(((tk + (bk - tk) * fy) * fa + f8[d[k]] * fb) / 255.0f + 0.5f);
                    d[k] = (uint8_t)(c > 255 ? 255 : c);
                }
                d[3] = 255;
                break;
            }
        }
    }
    return n;
}

/* The picture back over the pixels of s: their box in r, their count returned. */
static int face_restore_spans(Face *f, const uint8_t *bg, const Spans *s, int r[4]) {
    int y, n = 0;
    r[0] = f->w;
    r[1] = f->h;
    r[2] = r[3] = 0;
    for (y = s->y0; y < s->y1; y++) {
        int a = s->lo[y], b = s->hi[y];
        size_t at;
        if (a >= b) continue;
        at = ((size_t)y * (size_t)f->w + (size_t)a) * 4;
        memcpy(f->px + at, bg + at, (size_t)(b - a) * 4);
        n += b - a;
        if (a < r[0]) r[0] = a;
        if (b > r[2]) r[2] = b;
        if (y < r[1]) r[1] = y;
        r[3] = y + 1;
    }
    return n;
}

/* A gauge's face on the CPU: of the needles that moved, the pixels the old and the new one cover get the picture back,
   then the peak needle and the needle are drawn over those pixels (each over the part its shape reaches); the face is
   then what the game draws on its whole target, picture, peak needle, needle. The first time, the whole face. Returns
   the pixels the needles visited. */
int gauge_compose(Gauge *g, const float qn[8], const float qp[8]) {
    QuadSetup sn, sp;
    Spans *redo = &g->redo, swap;
    int moved_n = !g->posted || memcmp(qn, g->quad_n, sizeof(g->quad_n)) != 0;
    int moved_p = !g->posted || memcmp(qp, g->quad_p, sizeof(g->quad_p)) != 0;
    int r[4], drawn = 0, copied, y;
    uint64_t t0 = face_test() ? glview_now() : 0, t1, t2;
    if (g->nd_px) quad_setup(qn, &sn);
    if (g->pk_px) quad_setup(qp, &sp);
    if (moved_n) {
        g->tn.y0 = g->tn.y1 = 0;
        if (g->nd_px) quad_spans(&sn, qn, &g->nd_shape, g->bg_w, g->bg_h, g->nd_w, g->nd_h, g->row_mem, g->row_mem + g->bg_h, &g->tn);
    }
    if (moved_p) {
        g->tp.y0 = g->tp.y1 = 0;
        if (g->pk_px) quad_spans(&sp, qp, &g->pk_shape, g->bg_w, g->bg_h, g->pk_w, g->pk_h, g->row_mem, g->row_mem + g->bg_h, &g->tp);
    }
    if (!g->posted) {
        for (y = 0; y < g->bg_h; y++) {
            redo->lo[y] = 0;
            redo->hi[y] = (int16_t)g->bg_w;
        }
        redo->y0 = 0;
        redo->y1 = g->bg_h;
    } else {
        memset(redo->lo, 0, sizeof(int16_t) * (size_t)g->bg_h);
        memset(redo->hi, 0, sizeof(int16_t) * (size_t)g->bg_h);
        redo->y0 = g->bg_h;
        redo->y1 = 0;
        if (moved_p) {
            spans_join(redo, &g->sp);
            spans_join(redo, &g->tp);
        }
        if (moved_n) {
            spans_join(redo, &g->sn);
            spans_join(redo, &g->tn);
        }
        if (redo->y1 < redo->y0) redo->y0 = redo->y1 = 0;
    }
    if (moved_n) {
        swap = g->sn;
        g->sn = g->tn;
        g->tn = swap;
    }
    if (moved_p) {
        swap = g->sp;
        g->sp = g->tp;
        g->tp = swap;
    }
    t1 = t0 ? glview_now() : 0;
    copied = face_restore_spans(&g->face, g->bg_px, redo, r);
    t2 = t0 ? glview_now() : 0;
    if (g->pk_px) drawn += raster_needle(g->face.px, g->bg_w, &sp, &g->sp, redo, g->pk_px, g->pk_w, g->pk_h);
    if (g->nd_px) drawn += raster_needle(g->face.px, g->bg_w, &sn, &g->sn, redo, g->nd_px, g->nd_w, g->nd_h);
    if (t0) {
        /* "facecost": the runs, the picture put back, the drawing. */
        g_cost_split[0] += t1 - t0;
        g_cost_split[1] += t2 - t1;
        g_cost_split[2] += glview_now() - t2;
    }
    glview_count(GLC_FACE_DRAWN, drawn);
    glview_count(GLC_FACE_COPIED, copied);
    if (r[2] > r[0] && r[3] > r[1]) face_changed(&g->face, r);
    return drawn;
}

/* The pixels raster_quad_ref visits for a quad: its box inside clip and the face. */
int box_area(const float xy[8], const int clip[4], int w, int h) {
    int b[4];
    quad_box(xy, b);
    if (b[0] < clip[0]) b[0] = clip[0];
    if (b[1] < clip[1]) b[1] = clip[1];
    if (b[2] > clip[2]) b[2] = clip[2];
    if (b[3] > clip[3]) b[3] = clip[3];
    rect_clip(b, w, h);
    return b[2] > b[0] && b[3] > b[1] ? (b[2] - b[0]) * (b[3] - b[1]) : 0;
}

/* ---- emulator tests of the faces (port) ---- */

static int g_face_test = -1;

/* Words of ux0:data/rfvita/autotest.txt, a file only the emulator's copy of the data has, read once: "faceold" composes
   the gauges the former way (raster_quad_ref over the quads' boxes: the cost before); "facecheck" composes each CPU
   face again from its picture after each change, with the former code (raster_quad_ref, raster_item over the whole
   face), and compares it with the face, pixel by image_rgb_at (log "facecheck ...", pictures face_*.tga); "facecost"
   (also with the two others) logs the time and pixels of each face's composing ("facecost ..."), also where no "prof"
   line is written (the monitor); "facescalar" keeps the NEON unit out (raster_needle's short path and raster_item
   channel by channel, the same numbers: Vita3K emulates NEON much slower than the console runs it). Without them
   nothing changes. */
int face_test(void) {
    if (g_face_test < 0) {
        char text[PATH_CAP];
        size_t n = 0;
        FILE *f;
        snprintf(text, sizeof(text), "%s/autotest.txt", plat_port_dir());
        f = fopen(text, "rb");
        g_face_test = 0;
        if (f) {
            n = fread(text, 1, sizeof(text) - 1, f);
            fclose(f);
        }
        text[n] = 0;
        if (strstr(text, "faceold")) g_face_test |= FACE_TEST_OLD;
        if (strstr(text, "facecheck")) g_face_test |= FACE_TEST_CHECK;
        if (strstr(text, "facecost")) g_face_test |= FACE_TEST_COST;
        if (strstr(text, "facescalar")) g_face_test |= FACE_TEST_SCALAR;
        if (strstr(text, "faceinks")) g_face_test |= FACE_TEST_INKS;
    }
    return g_face_test;
}

/* "facecost": per face, the composings, their time and the pixels the rasterisers visited; a line every 300. */
typedef struct FaceCost {
    unsigned n;
    uint64_t us;
    unsigned long px;
} FaceCost;
static FaceCost g_cost[G_COUNT + D_COUNT];

void face_cost(int slot, const char *name, uint64_t us, int px) {
    FaceCost *c = &g_cost[slot];
    char line[160];
    if (!face_test()) return;
    c->n++;
    c->us += us;
    c->px += (unsigned long)px;
    if (c->n % 300) return;
    snprintf(line, sizeof(line), "facecost %s (%s path): %u composed, %.1f us and %.0f px drawn per face", name,
             (face_test() & FACE_TEST_OLD) ? "former" : (face_test() & FACE_TEST_SCALAR) ? "new, no NEON" : "new, picked", c->n,
             (double)c->us / (double)c->n, (double)c->px / (double)c->n);
    glview_log(line);
    if (slot < G_COUNT && !(face_test() & FACE_TEST_OLD)) {
        snprintf(line, sizeof(line), "facecost needles: runs %.1f us, picture put back %.1f us, drawing %.1f us per face (all gauges)",
                 (double)g_cost_split[0] / (double)c->n, (double)g_cost_split[1] / (double)c->n, (double)g_cost_split[2] / (double)c->n);
        glview_log(line);
    }
}

/* A w x h RGBA picture as a 32-bit TGA, top row first. */
int tga_write(const char *path, const uint8_t *px, int w, int h) {
    uint8_t hdr[18], *row;
    FILE *f;
    int x, y;
    if (!px || w < 1 || h < 1) return 0;
    f = fopen(path, "wb");
    if (!f) return 0;
    memset(hdr, 0, sizeof(hdr));
    hdr[2] = 2;
    hdr[12] = (uint8_t)(w & 255);
    hdr[13] = (uint8_t)(w >> 8);
    hdr[14] = (uint8_t)(h & 255);
    hdr[15] = (uint8_t)(h >> 8);
    hdr[16] = 32;
    hdr[17] = 0x28; /* top row first, 8 alpha bits */
    fwrite(hdr, 1, sizeof(hdr), f);
    row = xmalloc((size_t)w * 4);
    for (y = 0; y < h; y++) {
        const uint8_t *p = px + (size_t)y * (size_t)w * 4;
        for (x = 0; x < w; x++) {
            row[x * 4] = p[x * 4 + 2];
            row[x * 4 + 1] = p[x * 4 + 1];
            row[x * 4 + 2] = p[x * 4];
            row[x * 4 + 3] = p[x * 4 + 3];
        }
        fwrite(row, 1, (size_t)w * 4, f);
    }
    free(row);
    fclose(f);
    return 1;
}

typedef struct FaceCheck {
    unsigned checks, bad, pixels, worst;
} FaceCheck;
static FaceCheck g_check[G_COUNT + D_COUNT];
static uint8_t *g_check_px;
static size_t g_check_cap;

/* Room for a reference picture of w x h. */
uint8_t *check_buffer(int w, int h) {
    size_t need = (size_t)w * (size_t)h * 4;
    if (need > g_check_cap) {
        free(g_check_px);
        g_check_px = xmalloc(need);
        g_check_cap = need;
    }
    return g_check_px;
}

/* The face against its reference: counts, the first difference, a line every 300 checks, both pictures at the 30th
   and the 600th check (ux0:data/rfvita/face_NAME_N_new.tga / _ref.tga). */
void check_face(int slot, const char *name, const uint8_t *px, const uint8_t *ref, int w, int h) {
    FaceCheck *c = &g_check[slot];
    size_t i, count = (size_t)w * (size_t)h, first = 0;
    unsigned n = 0, worst = 0;
    char line[200];
    for (i = 0; i < count; i++) {
        const uint8_t *a = px + i * 4, *b = ref + i * 4;
        int k;
        if (!memcmp(a, b, 4)) continue;
        if (!n) first = i;
        n++;
        for (k = 0; k < 4; k++) {
            unsigned d = a[k] > b[k] ? (unsigned)(a[k] - b[k]) : (unsigned)(b[k] - a[k]);
            if (d > worst) worst = d;
        }
    }
    c->checks++;
    if (n) {
        const uint8_t *a = px + first * 4, *b = ref + first * 4;
        c->bad++;
        c->pixels += n;
        if (worst > c->worst) c->worst = worst;
        if (c->bad <= 3) {
            snprintf(line, sizeof(line), "facecheck %s: check %u differs, %u pixels (max %u), first at %d,%d: %02X%02X%02X%02X, reference %02X%02X%02X%02X",
                     name, c->checks, n, worst, (int)(first % (size_t)w), (int)(first / (size_t)w), a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
            glview_log(line);
        }
    }
    if (c->checks == 30 || c->checks == 600) {
        char path[PATH_CAP];
        snprintf(path, sizeof(path), "%s/face_%s_%04u_new.tga", plat_port_dir(), name, c->checks);
        tga_write(path, px, w, h);
        snprintf(path, sizeof(path), "%s/face_%s_%04u_ref.tga", plat_port_dir(), name, c->checks);
        tga_write(path, ref, w, h);
    }
    if (c->checks % 300 == 0) {
        snprintf(line, sizeof(line), "facecheck %s: %u compared, %u differ (%u pixels, max %u)", name, c->checks, c->bad, c->pixels, c->worst);
        glview_log(line);
    }
}

/* A gauge's face composed again from its picture with raster_quad_ref over the whole face, and compared. */
void gauge_check(const Gauge *g, int index, const float qn[8], const float qp[8]) {
    const int all[4] = {0, 0, g->bg_w, g->bg_h};
    uint8_t *ref;
    if (!g->face.px) return;
    ref = check_buffer(g->bg_w, g->bg_h);
    memcpy(ref, g->bg_px, (size_t)g->bg_w * (size_t)g->bg_h * 4);
    if (g->pk_px) raster_quad_ref(ref, g->bg_w, g->bg_h, all, qp, g->pk_px, g->pk_w, g->pk_h);
    if (g->nd_px) raster_quad_ref(ref, g->bg_w, g->bg_h, all, qn, g->nd_px, g->nd_w, g->nd_h);
    check_face(index, k_prefix[index], g->face.px, ref, g->bg_w, g->bg_h);
}

/* GPU path: the file's picture copied over the whole face as is (no blending), then quads blended with
   SRC_ALPHA / INV_SRC_ALPHA and the alpha test (spec_aiguilles). */
void face_open(Face *f) {
    static const float uv[8] = {0, 0, 1, 0, 1, 1, 0, 1};
    float xy[8] = {0, 0, (float)f->w, 0, (float)f->w, (float)f->h, 0, (float)f->h};
    glview_target_begin2d(&f->target);
    gfx_blend(0);
    glview_draw_quad(f->bg.tex, xy, uv, RGBA8(255, 255, 255, 255));
    glview_flush();
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_basic_alpha_test(GFX_GREATER, 0.0f);
}

void face_close(void) {
    glview_flush();
    gfx_basic_alpha_test(0, 0.0f);
}
