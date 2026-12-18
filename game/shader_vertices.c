/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The vertices of a material's lots (shaders.h rvert_*): their layout and their writing. */
#include "shaders.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "port.h"

/* ---- vertices ---- */

/* Vertex layouts. On the Vita a program reads the packed one: position (12 bytes), normal as three signed bytes and a
   pad (4), colour (4), the uv pairs as floats (the ground's run to ~900), tangent and binormal as signed bytes (4
   each). The basic program (no program of its own), and every program where the port's choice PORT_PACKED_VERTICES
   is off (the PC: the game's floats), read floats: position, normal (12), colour, uv pairs, tangent and binormal (12
   each). The choice is read once. */
static int g_pack = -1;

int rvert_packed(const RMat *r) {
    if (g_pack < 0) g_pack = port_value(PORT_PACKED_VERTICES) >= 0.5f;
    return r->prog >= 0 && g_pack;
}

static int uv_at(const RMat *r) {
    return rvert_packed(r) ? 20 : 28;
}

int rvert_stride(const RMat *r) {
    return uv_at(r) + 8 * r->uv_sets + (r->tangents ? (rvert_packed(r) ? 8 : 24) : 0);
}

int rvert_base_pair(const RMat *r) {
    return r->base_uv < r->uv_sets ? r->base_uv : 0;
}

int rvert_base_uv(const RMat *r) {
    return uv_at(r) + 8 * rvert_base_pair(r);
}

int rvert_color_at(const RMat *r) {
    return rvert_packed(r) ? 16 : 24;
}

int rvert_uv0_at(const RMat *r) {
    return uv_at(r);
}

static int8_t snorm8(float v) {
    float x = v * 127.0f;
    if (x > 127.0f) x = 127.0f;
    if (x < -127.0f) x = -127.0f;
    return (int8_t)(x < 0 ? x - 0.5f : x + 0.5f);
}

static void pack3(uint8_t *dst, float x, float y, float z) {
    int8_t v[4];
    float l = sqrtf(x * x + y * y + z * z);
    if (l > 1e-8f) {
        x /= l;
        y /= l;
        z /= l;
    }
    v[0] = snorm8(x);
    v[1] = snorm8(y);
    v[2] = snorm8(z);
    v[3] = 0;
    memcpy(dst, v, 4);
}

void rvert_write(const GmtPrim *p, const RMat *r, const float *off, uint8_t *dst) {
    int stride = rvert_stride(r), v, k, pk = rvert_packed(r), at = uv_at(r);
    for (v = 0; v < p->vcount; v++, dst += stride) {
        const float *s = p->verts + (size_t)v * 8;
        float *f = (float *)dst;
        uint32_t c = p->colors ? p->colors[(size_t)v * 2] : 0xFFFFFFFFu;
        f[0] = s[0] - (off ? off[0] : 0);
        f[1] = s[1] - (off ? off[1] : 0);
        f[2] = s[2] - (off ? off[2] : 0);
        if (pk) {
            pack3(dst + 12, s[3], s[4], s[5]);
            memcpy(dst + 16, &c, 4);
        } else {
            f[3] = s[3];
            f[4] = s[4];
            f[5] = s[5];
            memcpy(dst + 24, &c, 4);
        }
        f = (float *)(dst + at);
        for (k = 0; k < r->uv_sets; k++) {
            if (p->uv4) {
                f[k * 2] = p->uv4[(size_t)v * 8 + (size_t)k * 2];
                f[k * 2 + 1] = p->uv4[(size_t)v * 8 + (size_t)k * 2 + 1];
            } else {
                f[k * 2] = s[6];
                f[k * 2 + 1] = s[7];
            }
        }
        if (r->tangents) {
            uint8_t *t = dst + at + 8 * r->uv_sets;
            const float *b = p->bump ? p->bump + (size_t)v * 6 : 0;
            if (pk) {
                pack3(t, b ? b[0] : 1, b ? b[1] : 0, b ? b[2] : 0);
                pack3(t + 4, b ? b[3] : 0, b ? b[4] : 1, b ? b[5] : 0);
            } else {
                static const float k_tb[6] = {1, 0, 0, 0, 1, 0};
                memcpy(t, b ? b : k_tb, 6 * sizeof(float));
            }
        }
    }
}
