/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A message's bytes read and written field by field (little-endian): the cursors of the game's protocol (netproto.c) and
   of the list server's (listproto.c). A reader never goes past its n bytes: a field missing, or out of the bounds its
   caller gives, marks the whole message bad (rd_end 0) and nothing of it is used; a writer out of room marks it bad the
   same way (wr_end 0). Header only: a tool that reads one of the protocols needs no other file. */
#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

typedef struct Rd {
    const uint8_t *p;
    int n, at, bad;
} Rd;

typedef struct Wr {
    uint8_t *p;
    int cap, at, bad;
} Wr;

static inline const uint8_t *rd_take(Rd *r, int k) {
    const uint8_t *q;
    if (r->bad || k < 0 || r->n - r->at < k) {
        r->bad = 1;
        return 0;
    }
    q = r->p + r->at;
    r->at += k;
    return q;
}

static inline unsigned rd_u8(Rd *r) {
    const uint8_t *q = rd_take(r, 1);
    return q ? q[0] : 0;
}

static inline unsigned rd_u16(Rd *r) {
    const uint8_t *q = rd_take(r, 2);
    return q ? (unsigned)q[0] | (unsigned)q[1] << 8 : 0;
}

static inline uint32_t rd_u32(Rd *r) {
    const uint8_t *q = rd_take(r, 4);
    return q ? (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24 : 0;
}

static inline double rd_f64(Rd *r, double lo, double hi) {
    const uint8_t *q = rd_take(r, 8);
    uint64_t u = 0;
    double v;
    int i;
    if (!q) return 0;
    for (i = 7; i >= 0; i--) u = u << 8 | q[i];
    memcpy(&v, &u, 8);
    if (!isfinite(v) || v < lo || v > hi) {
        r->bad = 1;
        return 0;
    }
    return v;
}

static inline float rd_f32(Rd *r, float lo, float hi) {
    uint32_t u = rd_u32(r);
    float v;
    memcpy(&v, &u, 4);
    if (r->bad || !isfinite(v) || v < lo || v > hi) {
        r->bad = 1;
        return 0;
    }
    return v;
}

static inline unsigned rd_range(Rd *r, unsigned v, unsigned lo, unsigned hi) {
    if (v < lo || v > hi) r->bad = 1;
    return v;
}

static inline void rd_bytes(Rd *r, void *out, int k) {
    const uint8_t *q = rd_take(r, k);
    if (q) memcpy(out, q, (size_t)k);
    else memset(out, 0, (size_t)k);
}

/* A text: its length on a byte, at most max, then its bytes; no control character. out holds max + 1. */
static inline void rd_text(Rd *r, char *out, int max) {
    int k = (int)rd_u8(r), i;
    const uint8_t *q;
    out[0] = 0;
    if (k > max) {
        r->bad = 1;
        return;
    }
    q = rd_take(r, k);
    if (!q) return;
    for (i = 0; i < k; i++) {
        if (q[i] < 32 || q[i] == 127) {
            r->bad = 1;
            return;
        }
        out[i] = (char)q[i];
    }
    out[k] = 0;
}

static inline int rd_end(Rd *r) {
    return !r->bad && r->at == r->n;
}

static inline uint8_t *wr_take(Wr *w, int k) {
    uint8_t *q;
    if (w->bad || w->cap - w->at < k) {
        w->bad = 1;
        return 0;
    }
    q = w->p + w->at;
    w->at += k;
    return q;
}

static inline void wr_u8(Wr *w, unsigned v) {
    uint8_t *q = wr_take(w, 1);
    if (q) q[0] = (uint8_t)v;
}

static inline void wr_u16(Wr *w, unsigned v) {
    uint8_t *q = wr_take(w, 2);
    if (q) q[0] = (uint8_t)v, q[1] = (uint8_t)(v >> 8);
}

static inline void wr_u32(Wr *w, uint32_t v) {
    uint8_t *q = wr_take(w, 4);
    if (q) q[0] = (uint8_t)v, q[1] = (uint8_t)(v >> 8), q[2] = (uint8_t)(v >> 16), q[3] = (uint8_t)(v >> 24);
}

static inline void wr_f64(Wr *w, double v) {
    uint64_t u;
    uint8_t *q = wr_take(w, 8);
    int i;
    memcpy(&u, &v, 8);
    for (i = 0; q && i < 8; i++) q[i] = (uint8_t)(u >> (8 * i));
}

static inline void wr_f32(Wr *w, float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    wr_u32(w, u);
}

static inline void wr_bytes(Wr *w, const void *in, int k) {
    uint8_t *q = wr_take(w, k);
    if (q) memcpy(q, in, (size_t)k);
}

/* A text as rd_text reads it: cut at max bytes; a control character is written as a space (never refused here: the
   writer's own text, a name of the profile). */
static inline void wr_text(Wr *w, const char *s, int max) {
    int k = 0, i;
    uint8_t *q;
    while (s && s[k] && k < max) k++;
    wr_u8(w, (unsigned)k);
    q = wr_take(w, k);
    for (i = 0; q && i < k; i++) {
        uint8_t c = (uint8_t)s[i];
        q[i] = c < 32 || c == 127 ? ' ' : c;
    }
}

static inline int wr_end(Wr *w) {
    return w->bad ? 0 : w->at;
}
