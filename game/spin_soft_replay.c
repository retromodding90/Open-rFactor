/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The soft panels in the replay: their poses packed into snapshots, captured, played back, saved and restored. */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "glview.h"
#include "gmt.h"
#include "gmtcrypt.h"
#include "fsutil.h"
#include "image.h"
#include "lights.h"
#include "physics.h"
#include "mas.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "race.h"
#include "rainfx.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "texcache.h"
#include "texanim.h"
#include "track.h"
#include "upfile.h"
#include "matreg.h"
#include "modfs.h"
#include "wiperfile.h"


#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

static void snap_put16(unsigned char *p, int v) {
    p[0] = (unsigned char)(v & 255);
    p[1] = (unsigned char)((v >> 8) & 255);
}

static int snap_get16(const unsigned char *p) {
    int v = p[0] | p[1] << 8;
    return v >= 32768 ? v - 65536 : v;
}

static int snap_q16(float v) {
    float r = v >= 0.0f ? v + 0.5f : v - 0.5f;
    if (r > 32767.0f) r = 32767.0f;
    if (r < -32767.0f) r = -32767.0f;
    return (int)r;
}

/* A unit quaternion (w, x, y, z) as a rotation vector (its axis times its angle, the angle up to pi), and back. */
static void snap_quat_rv(const float q[4], float r[3]) {
    float w = q[0], x = q[1], y = q[2], z = q[3], s, a;
    int k;
    if (w < 0.0f) {
        w = -w;
        x = -x;
        y = -y;
        z = -z;
    }
    s = sqrtf(x * x + y * y + z * z);
    if (!(s > 1.0e-7f)) {
        r[0] = 2.0f * x;
        r[1] = 2.0f * y;
        r[2] = 2.0f * z;
        return;
    }
    a = 2.0f * atan2f(s, w);
    r[0] = x / s * a;
    r[1] = y / s * a;
    r[2] = z / s * a;
    for (k = 0; k < 3; k++) {
        if (!(r[k] == r[k])) r[k] = 0.0f;
    }
}

static void snap_rv_quat(const float r[3], float q[4]) {
    float a = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]), s;
    if (!(a > 1.0e-7f)) {
        q[0] = 1.0f;
        q[1] = 0.5f * r[0];
        q[2] = 0.5f * r[1];
        q[3] = 0.5f * r[2];
    } else {
        s = sinf(0.5f * a) / a;
        q[0] = cosf(0.5f * a);
        q[1] = r[0] * s;
        q[2] = r[1] * s;
        q[3] = r[2] * s;
    }
    s = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (s > 1.0e-12f) {
        int k;
        for (k = 0; k < 4; k++) q[k] /= s;
    }
}

/* A group's signature: its box at rest in millimetres, summed with weights (two models' groups of the same panels and
   hinges differ there). */
static int snap_group_sign(const SoftGroup *gr) {
    unsigned h = 0;
    int k;
    for (k = 0; k < 3; k++) {
        h = h * 31u + (unsigned)(int)floorf(gr->lo[k] * 1000.0f + 0.5f);
        h = h * 31u + (unsigned)(int)floorf(gr->hi[k] * 1000.0f + 0.5f);
    }
    return (int)(h & 0xFFFFu);
}

/* A state's record (SPIN_SOFT_REC_MAX bytes at most): its size. */
static int snap_encode(const SoftState *s, int g, int kind, float t, unsigned char *out) {
    const SoftBody *b = &s->b;
    const SoftGroup *gr = &g_m->sg[g];
    int n, k, at, ns = 0;
    out[0] = SNAP_VER;
    out[1] = (unsigned char)g;
    out[2] = (unsigned char)(kind | 4);
    out[3] = (unsigned char)b->np;
    memcpy(out + 4, &t, 4);
    out[8] = (unsigned char)b->ng;
    out[9] = (unsigned char)b->nh;
    out[10] = (unsigned char)(s->mode < 0 ? 0 : s->mode);
    out[11] = (unsigned char)s->cut;
    snap_put16(out + 12, (int)(b->loose & 0xFFFFu));
    snap_put16(out + 14, (int)(b->gone & 0xFFFFu));
    snap_put16(out + 16, (int)(b->broken & 0xFFFFu));
    at = SNAP_HEAD;
    for (k = 0; k < gr->nclu && k < SOFT_CLUSTERS; k++) {
        if (s->clu_body[k] == CLU_OWN) continue;
        out[at++] = (unsigned char)k;
        out[at++] = s->clu_body[k];
        ns++;
    }
    out[18] = (unsigned char)ns;
    out[19] = (unsigned char)(gr->bit + 1);
    snap_put16(out + 20, snap_group_sign(gr));
    for (n = 0; n < b->np; n++) {
        float r[3];
        if (b->gone >> n & 1u) continue;
        if (b->loose >> n & 1u) {
            memcpy(out + at, b->x[n], 12);
            at += 12;
        } else {
            for (k = 0; k < 3; k++) snap_put16(out + at + 2 * k, snap_q16((b->x[n][k] - b->c0[n][k]) * SNAP_UNIT));
            at += 6;
        }
        snap_quat_rv(b->q[n], r);
        for (k = 0; k < 3; k++) snap_put16(out + at + 2 * k, snap_q16(r[k] * SNAP_TURN));
        at += 6;
    }
    return at;
}

/* Whether a record fits group g of the model drawn (its panels and hinges, its bodies' entries all there). */
static int snap_fits(const unsigned char *r, int size, int g) {
    const SoftGroup *gr;
    unsigned loose, gone;
    int np, ns, n, need;
    if (!r || size < 8 || r[0] != SNAP_VER || r[1] != g || g >= g_m->sg_n) return 0;
    if (!(r[2] & 4)) return 1;
    gr = &g_m->sg[g];
    if (size < SNAP_HEAD || r[8] != gr->L.nu * gr->L.nv || r[9] != gr->L.nv * (gr->L.nu - 1) + (gr->L.nv - 1) * gr->L.nu) return 0;
    if (r[19] != gr->bit + 1 || (r[20] | r[21] << 8) != snap_group_sign(gr)) return 0;
    np = r[3];
    ns = r[18];
    if (np < r[8] || np > SOFT_BODIES || ns > SOFT_CLUSTERS) return 0;
    loose = (unsigned)(r[12] | r[13] << 8);
    gone = (unsigned)(r[14] | r[15] << 8);
    need = SNAP_HEAD + 2 * ns;
    for (n = 0; n < np; n++) {
        if (gone >> n & 1u) continue;
        need += (loose >> n & 1u) ? 18 : 12;
    }
    return size >= need;
}

/* The bodies' poses a record holds (each body not gone: its place, in the frame's axes or the world's, and its turn), c0
   the bodies' rest centres; the bodies given, a bit each. */
static unsigned snap_poses(const unsigned char *r, float (*c0)[3], float (*x)[3], float (*q)[4]) {
    unsigned loose = (unsigned)(r[12] | r[13] << 8), gone = (unsigned)(r[14] | r[15] << 8), have = 0;
    int n, k, at = SNAP_HEAD + 2 * r[18];
    for (n = 0; n < r[3]; n++) {
        float rv[3];
        if (gone >> n & 1u) continue;
        if (loose >> n & 1u) {
            memcpy(x[n], r + at, 12);
            at += 12;
        } else {
            for (k = 0; k < 3; k++) x[n][k] = c0[n][k] + (float)snap_get16(r + at + 2 * k) / SNAP_UNIT;
            at += 6;
        }
        for (k = 0; k < 3; k++) rv[k] = (float)snap_get16(r + at + 2 * k) / SNAP_TURN;
        at += 6;
        snap_rv_quat(rv, q[n]);
        have |= 1u << n;
    }
    return have;
}

/* State s of group g made from record a (its bodies' poses carried toward record b's by f, when b has the same bodies in
   the same places: on the piece or come off). */
static void snap_apply(SoftState *s, int g, const unsigned char *a, const unsigned char *b, float f) {
    const SoftGroup *gr = &g_m->sg[g];
    SoftBody *bd = &s->b;
    float xb[SOFT_BODIES][3], qb[SOFT_BODIES][4];
    unsigned have_a, have_b = 0;
    int n, k, ns = a[18], sp;
    soft_build(bd, &gr->L);
    memset(s->clu_body, CLU_OWN, sizeof(s->clu_body));
    /* The groups come off alone, each a body of its own made again from its panel (soft_spare), in their bodies' order. */
    for (sp = bd->ng; sp < a[3]; sp++) {
        for (k = 0; k < ns; k++) {
            int cl = a[SNAP_HEAD + 2 * k], body = a[SNAP_HEAD + 2 * k + 1];
            if (body != sp || cl >= gr->nclu) continue;
            soft_spare(bd, gr->clu_pan[cl], gr->clu_lo[cl], gr->clu_hi[cl]);
            break;
        }
        if (bd->np != sp + 1) soft_spare(bd, 0, bd->blo[0], bd->bhi[0]);
    }
    for (k = 0; k < ns; k++) {
        int cl = a[SNAP_HEAD + 2 * k];
        if (cl < SOFT_CLUSTERS) s->clu_body[cl] = a[SNAP_HEAD + 2 * k + 1];
    }
    bd->loose = (unsigned)(a[12] | a[13] << 8);
    bd->gone = (unsigned)(a[14] | a[15] << 8);
    bd->broken = (unsigned)(a[16] | a[17] << 8);
    s->mode = a[10];
    s->cut = a[11];
    have_a = snap_poses(a, bd->c0, bd->x, bd->q);
    /* Carried toward the next record only with the same bodies, the same panels come off, gone and broken (a change of
       them is the moment of the next record). */
    if (b && f > 0.0f && b[3] == a[3] && !memcmp(b + 12, a + 12, 6)) have_b = snap_poses(b, bd->c0, xb, qb);
    for (n = 0; n < bd->np; n++) {
        float d;
        if (!(have_a >> n & have_b >> n & 1u)) continue;
        d = bd->q[n][0] * qb[n][0] + bd->q[n][1] * qb[n][1] + bd->q[n][2] * qb[n][2] + bd->q[n][3] * qb[n][3];
        for (k = 0; k < 3; k++) bd->x[n][k] += f * (xb[n][k] - bd->x[n][k]);
        for (k = 0; k < 4; k++) bd->q[n][k] += f * ((d < 0.0f ? -qb[n][k] : qb[n][k]) - bd->q[n][k]);
        d = sqrtf(bd->q[n][0] * bd->q[n][0] + bd->q[n][1] * bd->q[n][1] + bd->q[n][2] * bd->q[n][2] + bd->q[n][3] * bd->q[n][3]);
        if (d > 1.0e-12f)
            for (k = 0; k < 4; k++) bd->q[n][k] /= d;
    }
    for (n = 0; n < bd->np; n++) bd->hold[n] = 0.0f;
    soft_refold(bd);
    s->on = 1;
    s->seen = 0;
    bd->quiet = 60;
}

void spin_car_soft_capture(int car, float t, SpinSoftPut put, void *ctx) {
    DentCar *dc;
    SoftCar *sc;
    unsigned char rec[SPIN_SOFT_REC_MAX];
    uint64_t t0;
    int g, kd, n, k;
    if (!put || g_soft_play || g_m->sg_n <= 0 || !(dc = dent_car_of(car, 0)) || !(sc = dc->soft) || sc->groups != g_m->sg_n) return;
    t0 = prof_now();
    for (kd = 0; kd < SOFT_KINDS; kd++) {
        for (g = 0; g < sc->groups; g++) {
            SoftState *s = sc->st[kd][g];
            SnapLast *L = sc->last[kd] ? sc->last[kd][g] : 0;
            const SoftBody *b;
            float ts, dev = 0;
            int discrete, size;
            if (!s || !s->on) {
                if (L && L->on) {
                    /* Given back (a repair, the car reloaded at the monitor, a piece knocked off again): a record
                       without the state. */
                    rec[0] = SNAP_VER;
                    rec[1] = (unsigned char)g;
                    rec[2] = (unsigned char)kd;
                    rec[3] = 0;
                    memcpy(rec + 4, &t, 4);
                    put(ctx, car, rec, 8);
                    g_snap_recs++;
                    g_snap_bytes += 8;
                    L->on = 0;
                    L->pending = 0;
                }
                continue;
            }
            /* A piece's object and a half's: the time of their last step (spin_draw_piece, spin_draw_chunk). */
            ts = kd == SOFT_CAR || !s->seen ? t : s->pt;
            if (L && L->on && s->ver == L->ver && !L->pending) {
                L->tprev = ts;
                continue;
            }
            if (!L) {
                if (!sc->last[kd] && !(sc->last[kd] = calloc((size_t)sc->groups, sizeof(SnapLast *)))) return;
                if (!(L = sc->last[kd][g] = calloc(1, sizeof(SnapLast)))) return;
            }
            b = &s->b;
            discrete = !L->on || L->np != b->np || L->mode != (s->mode < 0 ? 0 : s->mode) || L->cut != s->cut || L->loose != (b->loose & 0xFFFFu) ||
                       L->gone != (b->gone & 0xFFFFu) || L->broken != (b->broken & 0xFFFFu) || memcmp(L->clu, s->clu_body, sizeof(L->clu)) != 0;
            if (!discrete) {
                for (n = 0; n < b->np; n++) {
                    float dq = 0, sg;
                    if (b->gone >> n & 1u) continue;
                    for (k = 0; k < 3; k++) dev = maxf(dev, fabsf(b->x[n][k] - L->x[n][k]));
                    for (k = 0; k < 4; k++) dq += b->q[n][k] * L->q[n][k];
                    sg = dq < 0.0f ? -1.0f : 1.0f;
                    for (k = 0; k < 4; k++) dev = maxf(dev, fabsf(b->q[n][k] - sg * L->q[n][k]) * (SNAP_TOL_X / SNAP_TOL_Q));
                }
            }
            L->ver = s->ver;
            if (!discrete) {
                int still = L->on && dev < SNAP_STILL_X && fabsf(s->fp[0] - L->fp[0]) < 0.01f && fabsf(s->fp[1] - L->fp[1]) < 0.01f &&
                            fabsf(s->fp[2] - L->fp[2]) < 0.01f;
                /* Within the tolerance: nothing (a move left pending is recorded where it ends). */
                if (dev <= SNAP_TOL_X && !(L->pending && dev > 1.0e-4f)) {
                    L->pending = 0;
                    L->tprev = ts;
                    continue;
                }
                if (ts - L->t < (still ? SNAP_GAP_STILL : SNAP_GAP)) {
                    L->pending = 1;
                    L->tprev = ts;
                    continue;
                }
            }
            if (L->on && L->rec_n && !L->pending && L->tprev > L->t) {
                /* After a still spell: the last record again at the last time the state was seen so. */
                memcpy(rec, L->rec, (size_t)L->rec_n);
                memcpy(rec + 4, &L->tprev, 4);
                put(ctx, car, rec, L->rec_n);
                g_snap_recs++;
                g_snap_bytes += (unsigned)L->rec_n;
            }
            size = snap_encode(s, g, kd, ts, rec);
            put(ctx, car, rec, size);
            g_snap_recs++;
            g_snap_bytes += (unsigned)size;
            memcpy(L->rec, rec, (size_t)size);
            L->rec_n = size;
            memcpy(L->fp, s->fp, sizeof(L->fp));
            L->on = 1;
            L->pending = 0;
            L->t = ts;
            L->tprev = ts;
            L->np = b->np;
            L->mode = s->mode < 0 ? 0 : s->mode;
            L->cut = s->cut;
            L->loose = b->loose & 0xFFFFu;
            L->gone = b->gone & 0xFFFFu;
            L->broken = b->broken & 0xFFFFu;
            memcpy(L->clu, s->clu_body, sizeof(L->clu));
            memcpy(L->x, b->x, sizeof(L->x));
            memcpy(L->q, b->q, sizeof(L->q));
        }
    }
    g_snap_us += (unsigned)(prof_now() - t0);
}

void spin_soft_play(int on) {
    g_soft_play = on != 0;
}

void spin_car_soft_play(int car, float t, const float pos[3], const float rot[9], unsigned semi, unsigned gone, unsigned cut, SpinSoftGet get,
                        void *ctx) {
    DentCar *dc;
    SoftCar *sc;
    uint64_t t0 = prof_now();
    int g, kd;
    if (g_m->sg_n <= 0 || !get) return;
    dc = dent_car_of(car, 0);
    sc = dc ? soft_car(dc, 0) : 0;
    for (kd = 0; kd < SOFT_KINDS; kd++) {
        for (g = 0; g < g_m->sg_n; g++) {
            const unsigned char *a = 0, *b = 0;
            int asz = 0, bsz = 0;
            float f = 0;
            SoftState *s = sc ? sc->st[kd][g] : 0;
            if (!get(ctx, car, g * SOFT_KINDS + kd, t, &a, &asz, &b, &bsz, &f) || !snap_fits(a, asz, g) || !(a[2] & 4)) {
                /* At rest at this time (before its first record, or given back); a half's object made at its drawing
                   without a record (soft_object_frame) stays. */
                if (s && !(kd == SOFT_HALF && !s->rec_a && s->rec_f < 0.0f)) soft_kind_off(sc, g, kd);
                continue;
            }
            if (!sc) {
                if (!(dc = dent_car_of(car, 1)) || !(sc = soft_car(dc, 1))) {
                    g_snap_us += (unsigned)(prof_now() - t0);
                    return;
                }
            }
            if (b && (!snap_fits(b, bsz, g) || !(b[2] & 4))) b = 0;
            if (!s) {
                if (!(s = calloc(1, sizeof(SoftState)))) continue;
                sc->st[kd][g] = s;
                s->ver = 1;
            }
            if (s->rec_a != a || s->rec_b != b || s->rec_f != f) {
                snap_apply(s, g, a, b, f);
                s->rec_a = a;
                s->rec_b = b;
                s->rec_f = f;
                s->ver++;
            } else if (s->b.loose && kd == SOFT_CAR) {
                /* The panels come off live in the world: drawn again as the car moves. */
                s->ver++;
            }
            if (kd == SOFT_CAR) {
                memcpy(s->fp, pos, sizeof(s->fp));
                memcpy(s->fr, rot, sizeof(s->fr));
                s->fon = 1;
            }
        }
    }
    if (sc) {
        sc->semi = semi;
        sc->gone = gone;
        sc->cut = cut;
    }
    g_snap_us += (unsigned)(prof_now() - t0);
}

/* The live states while an instant replay draws the records (spin_soft_save, spin_soft_restore): every model's cars'
   states of every kind, and their cars' motion. */
typedef struct SoftSaved {
    SpinModel *m;
    int c, kind, g;
    SoftState st;
} SoftSaved;
typedef struct SoftSavedCar {
    SpinModel *m;
    int c, seen;
    float t, pos[3], vel[3], acc[3];
    unsigned semi, gone, cut;
} SoftSavedCar;
static SoftSaved *g_soft_saved;
static SoftSavedCar *g_soft_saved_car;
static int g_soft_saved_n, g_soft_saved_car_n, g_soft_saved_on;

void spin_soft_save(void) {
    int slot, c, kd, g, n = 0, nc = 0;
    g_soft_saved_n = g_soft_saved_car_n = 0;
    for (slot = 0; slot <= g_body_slots; slot++) {
        const SpinModel *m = g_models[slot];
        for (c = 0; m && c < m->dcar_n; c++) {
            const SoftCar *sc = m->dcar[c].soft;
            if (!sc) continue;
            nc++;
            for (kd = 0; kd < SOFT_KINDS; kd++)
                for (g = 0; g < sc->groups; g++) n += sc->st[kd][g] != 0;
        }
    }
    free(g_soft_saved);
    free(g_soft_saved_car);
    g_soft_saved = n ? malloc((size_t)n * sizeof(SoftSaved)) : 0;
    g_soft_saved_car = nc ? malloc((size_t)nc * sizeof(SoftSavedCar)) : 0;
    g_soft_saved_on = 1;
    for (slot = 0; slot <= g_body_slots; slot++) {
        SpinModel *m = g_models[slot];
        for (c = 0; m && c < m->dcar_n; c++) {
            const SoftCar *sc = m->dcar[c].soft;
            if (!sc) continue;
            if (g_soft_saved_car) {
                SoftSavedCar *k = &g_soft_saved_car[g_soft_saved_car_n++];
                k->m = m;
                k->c = c;
                k->seen = sc->seen;
                k->t = sc->t;
                memcpy(k->pos, sc->pos, sizeof(k->pos));
                memcpy(k->vel, sc->vel, sizeof(k->vel));
                memcpy(k->acc, sc->acc, sizeof(k->acc));
                k->semi = sc->semi;
                k->gone = sc->gone;
                k->cut = sc->cut;
            }
            for (kd = 0; kd < SOFT_KINDS; kd++) {
                for (g = 0; g < sc->groups; g++) {
                    SoftSaved *v;
                    if (!sc->st[kd][g] || !g_soft_saved) continue;
                    v = &g_soft_saved[g_soft_saved_n++];
                    v->m = m;
                    v->c = c;
                    v->kind = kd;
                    v->g = g;
                    v->st = *sc->st[kd][g];
                }
            }
        }
    }
}

void spin_soft_restore(void) {
    SpinModel *was = g_m;
    int slot, c, kd, g, i;
    if (!g_soft_saved_on) return;
    g_soft_saved_on = 0;
    for (slot = 0; slot <= g_body_slots; slot++) {
        SpinModel *m = g_models[slot];
        for (c = 0; m && c < m->dcar_n; c++) {
            SoftCar *sc = m->dcar[c].soft;
            if (!sc) continue;
            g_m = m;
            for (kd = 0; kd < SOFT_KINDS; kd++)
                for (g = 0; g < sc->groups; g++) soft_kind_off(sc, g, kd);
        }
    }
    for (i = 0; i < g_soft_saved_car_n; i++) {
        const SoftSavedCar *k = &g_soft_saved_car[i];
        SoftCar *sc = k->c < k->m->dcar_n ? k->m->dcar[k->c].soft : 0;
        if (!sc) continue;
        sc->seen = k->seen;
        sc->t = k->t;
        memcpy(sc->pos, k->pos, sizeof(sc->pos));
        memcpy(sc->vel, k->vel, sizeof(sc->vel));
        memcpy(sc->acc, k->acc, sizeof(sc->acc));
        sc->semi = k->semi;
        sc->gone = k->gone;
        sc->cut = k->cut;
    }
    for (i = 0; i < g_soft_saved_n; i++) {
        const SoftSaved *v = &g_soft_saved[i];
        SoftCar *sc = v->c < v->m->dcar_n ? v->m->dcar[v->c].soft : 0;
        SoftState *s;
        if (!sc || v->g >= sc->groups || sc->st[v->kind][v->g] || !(s = malloc(sizeof(SoftState)))) continue;
        *s = v->st;
        /* Its buffers made again at its next drawing (soft_kind_off gave them back). */
        s->ver++;
        s->frame = 0;
        sc->st[v->kind][v->g] = s;
    }
    g_m = was;
    free(g_soft_saved);
    free(g_soft_saved_car);
    g_soft_saved = 0;
    g_soft_saved_car = 0;
    g_soft_saved_n = g_soft_saved_car_n = 0;
}

void spin_car_soft_reload(int car) {
    DentCar *dc;
    SoftCar *sc;
    int g;
    if (g_m->sg_n <= 0 || !(dc = dent_car_of(car, 0)) || !(sc = soft_car(dc, 0))) return;
    for (g = 0; g < sc->groups; g++) soft_group_off(sc, g);
}

void spin_soft_digest(int car, char *out, size_t cap) {
    DentCar *dc = g_m->sg_n > 0 ? dent_car_of(car, 0) : 0;
    SoftCar *sc = dc ? dc->soft : 0;
    size_t n = 0;
    int g, kd;
    if (cap) out[0] = 0;
    if (!sc || sc->groups != g_m->sg_n) {
        snprintf(out, cap, "no soft pieces");
        return;
    }
    for (kd = 0; kd < SOFT_KINDS; kd++) {
        for (g = 0; g < sc->groups && n < cap; g++) {
            const SoftState *s = sc->st[kd][g];
            const SoftBody *b;
            float off = 0, turn = 0, lx = 0, ly = 0, lz = 0;
            int k, on = 0, lo = 0;
            if (!s || !s->on) continue;
            b = &s->b;
            for (k = 0; k < b->np; k++) {
                if (b->gone >> k & 1u) continue;
                if (b->loose >> k & 1u) {
                    lx += b->x[k][0];
                    ly += b->x[k][1];
                    lz += b->x[k][2];
                    lo++;
                    continue;
                }
                off += sqrtf((b->x[k][0] - b->c0[k][0]) * (b->x[k][0] - b->c0[k][0]) + (b->x[k][1] - b->c0[k][1]) * (b->x[k][1] - b->c0[k][1]) +
                             (b->x[k][2] - b->c0[k][2]) * (b->x[k][2] - b->c0[k][2]));
                turn += 2.0f * acosf(fabsf(b->q[k][0]) < 1.0f ? fabsf(b->q[k][0]) : 1.0f);
                on++;
            }
            n += (size_t)snprintf(out + n, cap - n, "%s%s %d: %d bodies, loose %#x gone %#x broken %#x, mean offset %.1f mm turn %.2f deg", n ? "; " : "",
                                  kd == SOFT_CAR ? "car" : kd == SOFT_HALF ? "half" : "object", g, b->np, b->loose, b->gone, b->broken,
                                  on ? 1000.0 * off / on : 0.0, on ? 57.29578 * turn / on : 0.0);
            if (lo && n < cap) n += (size_t)snprintf(out + n, cap - n, ", %d off at (%.2f %.2f %.2f)", lo, lx / lo, ly / lo, lz / lo);
        }
    }
    if (!n) snprintf(out, cap, "all at rest");
}

void spin_soft_rec_report(unsigned *recs, unsigned *bytes, unsigned *us) {
    *recs = g_snap_recs;
    *bytes = g_snap_bytes;
    *us = g_snap_us;
    g_snap_recs = g_snap_bytes = g_snap_us = 0;
}
