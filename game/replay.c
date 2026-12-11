/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The replays (replay.h; spec_replay): the packed fields and the rotations of a sample, the 50-byte car sample, the
   streams in memory or in their temporary files, the replays' folder and the recorder. The rest is in replay_file.c
   (the .Vcr written and read) and replay_playback.c (the playback); replay_internal.h is what they share. */
#include "replay.h"

#include "byteorder.h"
#include "common.h"
#include "fsutil.h"
#include "lang.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "rfm.h"
#include "settings.h"
#include "studio.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "replay_internal.h"

/* ---------- packed fields (their bytes little-endian: byteorder.h) ---------- */

static int sign_extend(uint32_t v, int bits) {
    uint32_t m = 1u << (bits - 1);
    v &= (1u << bits) - 1u;
    return (int)((v ^ m) - m);
}

/* The game's packings (spec_replay 10), below. */
static int round_to_int(float v);
static void pack_pos(const float p[3], uint8_t *o);
static uint32_t pack_quat(const float q[4]);
static void unpack_quat(uint32_t w, float q[4]);

/* ---------- rotations: quaternions (w, x, y, z), car to world ---------- */

static void quat_of(const float r[9], float q[4]) {
    /* r is column-major: element (row i, column j) is r[j * 3 + i]. */
    float m00 = r[0], m11 = r[4], m22 = r[8], tr = m00 + m11 + m22, s;
    if (tr > 0) {
        s = sqrtf(tr + 1.0f) * 2.0f;
        q[0] = 0.25f * s;
        q[1] = (r[5] - r[7]) / s;
        q[2] = (r[6] - r[2]) / s;
        q[3] = (r[1] - r[3]) / s;
    } else if (m00 > m11 && m00 > m22) {
        s = sqrtf(1.0f + m00 - m11 - m22) * 2.0f;
        q[0] = (r[5] - r[7]) / s;
        q[1] = 0.25f * s;
        q[2] = (r[3] + r[1]) / s;
        q[3] = (r[6] + r[2]) / s;
    } else if (m11 > m22) {
        s = sqrtf(1.0f + m11 - m00 - m22) * 2.0f;
        q[0] = (r[6] - r[2]) / s;
        q[1] = (r[3] + r[1]) / s;
        q[2] = 0.25f * s;
        q[3] = (r[7] + r[5]) / s;
    } else {
        s = sqrtf(1.0f + m22 - m00 - m11) * 2.0f;
        q[0] = (r[1] - r[3]) / s;
        q[1] = (r[6] + r[2]) / s;
        q[2] = (r[7] + r[5]) / s;
        q[3] = 0.25f * s;
    }
}

static void rot_of_quat(const float q[4], float r[9]) {
    float w = q[0], x = q[1], y = q[2], z = q[3];
    r[0] = 1 - 2 * (y * y + z * z);
    r[1] = 2 * (x * y + w * z);
    r[2] = 2 * (x * z - w * y);
    r[3] = 2 * (x * y - w * z);
    r[4] = 1 - 2 * (x * x + z * z);
    r[5] = 2 * (y * z + w * x);
    r[6] = 2 * (x * z + w * y);
    r[7] = 2 * (y * z - w * x);
    r[8] = 1 - 2 * (x * x + y * y);
}

static void qmul(const float a[4], const float b[4], float o[4]) {
    float r[4];
    r[0] = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3];
    r[1] = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
    r[2] = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1];
    r[3] = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
    memcpy(o, r, sizeof(r));
}

/* q made of length 1; the identity when that length is under 1e-9 (one that is not a number divides). */
static void quat_unit(float q[4]) {
    float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    int k;
    if (n < 1e-9f) {
        q[0] = 1;
        q[1] = q[2] = q[3] = 0;
        return;
    }
    for (k = 0; k < 4; k++) q[k] /= n;
}

/* Rotation by the vector v (axis x angle). */
static void qexp(const float v[3], float q[4]) {
    float a = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), s;
    if (a < 1e-7f) {
        q[0] = 1;
        q[1] = 0.5f * v[0];
        q[2] = 0.5f * v[1];
        q[3] = 0.5f * v[2];
        quat_unit(q);
        return;
    }
    s = sinf(0.5f * a) / a;
    q[0] = cosf(0.5f * a);
    q[1] = v[0] * s;
    q[2] = v[1] * s;
    q[3] = v[2] * s;
}

/* The rotation vector of a unit quaternion (shortest way). */
static void qlog(const float q0[4], float v[3]) {
    float q[4], s, a;
    memcpy(q, q0, sizeof(q));
    if (q[0] < 0) {
        int k;
        for (k = 0; k < 4; k++) q[k] = -q[k];
    }
    s = sqrtf(q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (s < 1e-7f) {
        v[0] = 2 * q[1];
        v[1] = 2 * q[2];
        v[2] = 2 * q[3];
        return;
    }
    a = 2.0f * atan2f(s, q[0]);
    v[0] = q[1] / s * a;
    v[1] = q[2] / s * a;
    v[2] = q[3] / s * a;
}

/* The file's three angles (notes A): the game's car-to-world matrix is Ry(yaw) Rx(pitch) Rz(roll). */
static void angles_of(const float r[9], float e[3]) {
    float s = fmaxf(-1.0f, fminf(1.0f, r[7]));
    e[0] = -asinf(s);
    e[1] = atan2f(r[6], r[8]);
    e[2] = atan2f(r[1], r[4]);
}

static void rot_of_angles(const float e[3], float r[9]) {
    float sa = sinf(e[0]), ca = cosf(e[0]), sb = sinf(e[1]), cb = cosf(e[1]), sc = sinf(e[2]), cc = cosf(e[2]);
    /* rows of the game's matrix, stored by columns here */
    float m[9];
    m[0] = sb * sa * sc + cc * cb;
    m[1] = sb * sa * cc - sc * cb;
    m[2] = sb * ca;
    m[3] = sc * ca;
    m[4] = cc * ca;
    m[5] = -sa;
    m[6] = sc * cb * sa - cc * sb;
    m[7] = sa * cc * cb + sb * sc;
    m[8] = cb * ca;
    r[0] = m[0];
    r[1] = m[3];
    r[2] = m[6];
    r[3] = m[1];
    r[4] = m[4];
    r[5] = m[7];
    r[6] = m[2];
    r[7] = m[5];
    r[8] = m[8];
}

static int code_of(float v, float scale, float limit, int extreme) {
    if (v > limit) return extreme;
    if (v < -limit) return -extreme;
    return (int)lrintf(v * scale);
}

static unsigned susp_code(float d) {
    float a = fabsf(d);
    int m;
    if (a >= 0.12304688f) {
        m = (int)lrintf((a - 0.125f) * 64.0f);
        if (m > 31) m = 31;
        if (m < 0) m = 0;
        m += 32;
    } else {
        m = (int)lrintf(a * 256.0f);
        if (m > 31) m = 31;
    }
    return (unsigned)m | (d < 0 ? 64u : 0u);
}

static float susp_value(unsigned c) {
    unsigned m = c & 63;
    float v = m < 32 ? (float)m / 256.0f : 0.125f + (float)(m - 32) / 64.0f;
    return (c & 64) ? -v : v;
}

static unsigned wheel_code(float w) {
    float a = fabsf(w);
    int c;
    if (a < 3.96875f) {
        c = (int)lrintf(a * 16.0f);
        if (c > 63) c = 63;
    } else if (a < 19.875f) {
        c = 64 + (int)lrintf((a - 4.0f) * 4.0f);
        if (c > 127) c = 127;
    } else if (a < 83.5f) {
        c = 128 + (int)lrintf(a - 20.0f);
        if (c > 191) c = 191;
    } else {
        int k = (int)lrintf((a - 84.0f) * 0.25f);
        if (k > 63) k = 63;
        if (k < 0) k = 0;
        c = 192 + k;
    }
    return (unsigned)c | (w < 0 ? 256u : 0u);
}

static float wheel_value(unsigned c) {
    unsigned m = c & 255;
    float v;
    if (m < 64) v = (float)m / 16.0f;
    else if (m < 128) v = 4.0f + (float)(m - 64) * 0.25f;
    else if (m < 192) v = 20.0f + (float)(m - 128);
    else v = 84.0f + (float)(m - 192) * 4.0f;
    return (c & 256) ? -v : v;
}

/* A car's state message: its slot, the sample's size, 8 + its gear in the subtype, the session, the class 0. The game's
   subtypes of a car's state run from 7 (reverse) to 15 (seventh gear); a car of more forward gears (the engine's
   extension, PHYS_GEARS_MAX: manual, "More than seven forward gears (an extension of the engine)") goes on up to
   8 + PHYS_GEARS_MAX, inside the range the game keeps for the car states (7 to 48, spec_replay 3.4). */
static uint32_t state_header(int slot, int gear, int session) {
    if (gear < -1) gear = -1;
    if (gear > PHYS_GEARS_MAX) gear = PHYS_GEARS_MAX;
    return (uint32_t)(slot & 0xFF) | ((uint32_t)SAMPLE_BYTES << 8) | ((uint32_t)(8 + gear) << 18) |
           ((uint32_t)(session & 31) << 24) | ((uint32_t)CLASS_STATE << 29);
}

static void pack_sample(const ReplayCar *c, const float acc[3], uint8_t *p) {
    uint32_t w0 = 0, w1, d0, d1;
    int k, vx, vy, vz, wx, wy, wz, ax, az, code;
    float e[3];
    memset(p, 0, SAMPLE_BYTES);
    code = (int)lrintf(fmaxf(-1.0f, fminf(1.0f, c->steer)) * 63.0f) + 64;
    w0 |= (uint32_t)code & 0x7Fu;
    if (c->headlights) w0 |= 0x80u;
    if (c->brake > 0.025f) w0 |= 0x800u;
    w0 |= ((uint32_t)lrintf(fmaxf(0.0f, fminf(1.0f, c->throttle)) * 31.0f) & 0x1Fu) << 12;
    if (c->in_pits) w0 |= 0x20000u;
    code = (int)lrintf(c->engine * 7.0f);
    if (code < 0) code = 0;
    if (code > 0x3FFF) code = 0x3FFF;
    w0 |= (uint32_t)code << 18;
    ax = code_of(acc[0], 32.0f, 63.96875f, 2047);
    az = code_of(acc[2], 32.0f, 63.96875f, 2047);
    /* Bits 18..19: the index of the car's current driver among its drivers (the vehicle's +23564: whose name the replay
       texts show). */
    w1 = (c->parts & 0x3FFFFu) | (((uint32_t)c->driver & 3u) << 18) | (((uint32_t)az & 0xFFu) << 24);
    write_le32(p, w0);
    write_le32(p + 4, w1);
    for (k = 0; k < 4; k++) write_le16(p + 8 + 2 * k, susp_code(c->susp[k]) | (wheel_code(c->wheel[k]) << 7));
    vx = code_of(c->vel[0], 32.0f, 255.97f, 8191);
    vy = code_of(c->vel[1], 20.0f, 102.35f, 2047);
    vz = code_of(c->vel[2], 32.0f, 255.97f, 8191);
    wx = code_of(c->spin[0], 64.0f, 0.984f, 63);
    wy = code_of(c->spin[1], 64.0f, 3.984f, 255);
    wz = code_of(c->spin[2], 64.0f, 1.984f, 127);
    d0 = ((uint32_t)vx & 0x3FFFu) | (((uint32_t)vy & 0xFFFu) << 14) | (((uint32_t)vz & 0x3Fu) << 26);
    d1 = ((uint32_t)(vz >> 6) & 0xFFu) | (((uint32_t)wz & 0xFFu) << 8) | (((uint32_t)wy & 0x1FFu) << 16) | (((uint32_t)wx & 0x7Fu) << 25);
    write_le32(p + 16, d0);
    write_le32(p + 20, d1);
    write_le16(p + 24, (((unsigned)ax & 0xFFFu) << 4) | (((unsigned)az >> 8) & 0xFu));
    for (k = 0; k < 3; k++) write_le_float(p + 26 + 4 * k, c->pos[k]);
    angles_of(c->rot, e);
    for (k = 0; k < 3; k++) write_le_float(p + 38 + 4 * k, e[k]);
}

void unpack_sample(const uint8_t *p, uint32_t hdr, float t, Sample *s) {
    uint32_t w0 = read_le32(p), w1 = read_le32(p + 4), d0 = read_le32(p + 16), d1 = read_le32(p + 20);
    unsigned a = read_le16(p + 24);
    float e[3];
    int k;
    s->t = t;
    s->steer = (float)((int)(w0 & 0x7F) - 64) / 63.0f;
    s->headlights = (w0 & 0x80u) != 0;
    s->brake = (w0 & 0x800u) != 0;
    s->throttle = (float)((w0 >> 12) & 0x1F) / 31.0f;
    s->in_pits = (w0 & 0x20000u) != 0;
    s->engine = (float)(w0 >> 18) / 7.0f;
    s->parts = w1 & 0x3FFFFu;
    s->driver = (int)((w1 >> 18) & 3u);
    for (k = 0; k < 4; k++) {
        unsigned w = read_le16(p + 8 + 2 * k);
        s->susp[k] = susp_value(w & 0x7F);
        s->wheel[k] = wheel_value(w >> 7);
    }
    s->vel[0] = (float)sign_extend(d0, 14) / 32.0f;
    s->vel[1] = (float)sign_extend(d0 >> 14, 12) / 20.0f;
    s->vel[2] = (float)sign_extend((d0 >> 26) | ((d1 & 0xFF) << 6), 14) / 32.0f;
    s->spin[0] = (float)sign_extend(d1 >> 25, 7) / 64.0f;
    s->spin[1] = (float)sign_extend(d1 >> 16, 9) / 64.0f;
    s->spin[2] = (float)sign_extend(d1 >> 8, 8) / 64.0f;
    s->acc[0] = (float)sign_extend(a >> 4, 12) / 32.0f;
    s->acc[1] = 0;
    s->acc[2] = (float)sign_extend((w1 >> 24) | ((a & 0xF) << 8), 12) / 32.0f;
    for (k = 0; k < 3; k++) s->pos[k] = read_le_float(p + 26 + 4 * k);
    for (k = 0; k < 3; k++) e[k] = read_le_float(p + 38 + 4 * k);
    rot_of_angles(e, s->rot);
    quat_of(s->rot, s->q);
    quat_unit(s->q);
    s->gear = (int)((hdr >> 18) & 0x3F) - 8;
}

/* The same 50 bytes for the multiplayer's car states (net.c; docs/MULTIPLAYER.md "Step 2": the game's network and replay
   share one record, spec_multijoueur 9.2). The gear travels apart (the message's subtype in the game). */
void replay_car_pack(const ReplayCar *c, const float acc[3], unsigned char out[REPLAY_CAR_BYTES]) {
    pack_sample(c, acc, out);
}

void replay_car_unpack(const unsigned char in[REPLAY_CAR_BYTES], ReplayCar *c, float acc[3]) {
    Sample s;
    unpack_sample(in, state_header(0, 0, 0), 0, &s);
    memset(c, 0, sizeof(*c));
    memcpy(c->pos, s.pos, sizeof(c->pos));
    memcpy(c->rot, s.rot, sizeof(c->rot));
    memcpy(c->vel, s.vel, sizeof(c->vel));
    memcpy(c->spin, s.spin, sizeof(c->spin));
    memcpy(c->susp, s.susp, sizeof(c->susp));
    memcpy(c->wheel, s.wheel, sizeof(c->wheel));
    c->engine = s.engine;
    c->throttle = s.throttle;
    c->brake = (float)s.brake;
    c->steer = s.steer;
    c->headlights = s.headlights;
    c->in_pits = s.in_pits;
    c->parts = s.parts;
    c->driver = s.driver;
    if (acc) memcpy(acc, s.acc, 3 * sizeof(float));
}

/* The quaternion and position packing of the replay (pack_quat, pack_pos) for the multiplayer's short form. */
unsigned replay_quat_pack(const float rot[9]) {
    float q[4];
    quat_of(rot, q);
    quat_unit(q);
    return pack_quat(q);
}

void replay_quat_unpack(unsigned w, float rot[9]) {
    float q[4];
    unpack_quat(w, q);
    quat_unit(q);
    rot_of_quat(q, rot);
}

/* Interpolation (6.5; the port's own scheme on the note's description): positions linear; the orientation is carried
   from the earlier sample by the mean of the two recorded angular velocities (car axes), then what is left to reach the
   later sample is spread over the interval. */
static void interp_rot(const Sample *a, const Sample *b, float f, float q[4]) {
    float dt = b->t - a->t, w[3], v[3], qp[4], qe[4], r[4], rv[3], qa[4], qr[4], qb[4];
    int k;
    memcpy(qb, b->q, sizeof(qb));
    if (qb[0] * a->q[0] + qb[1] * a->q[1] + qb[2] * a->q[2] + qb[3] * a->q[3] < 0) {
        for (k = 0; k < 4; k++) qb[k] = -qb[k];
    }
    if (!(dt > 0) || dt > 2.0f) {
        /* No usable interval: the shortest rotation between the two. */
        float inv[4] = {a->q[0], -a->q[1], -a->q[2], -a->q[3]};
        qmul(inv, qb, r);
        qlog(r, rv);
        for (k = 0; k < 3; k++) rv[k] *= f;
        qexp(rv, qr);
        qmul(a->q, qr, q);
        quat_unit(q);
        return;
    }
    for (k = 0; k < 3; k++) w[k] = 0.5f * (a->spin[k] + b->spin[k]);
    for (k = 0; k < 3; k++) v[k] = w[k] * dt;
    qexp(v, qe);
    qmul(a->q, qe, qp); /* carried to the later time */
    {
        float inv[4] = {qp[0], -qp[1], -qp[2], -qp[3]};
        qmul(inv, qb, r); /* left to correct, car axes */
    }
    qlog(r, rv);
    for (k = 0; k < 3; k++) v[k] = w[k] * dt * f;
    qexp(v, qe);
    qmul(a->q, qe, qa);
    for (k = 0; k < 3; k++) rv[k] *= f;
    qexp(rv, qr);
    qmul(qa, qr, q);
    quat_unit(q);
}

void interp_sample(const Sample *a, const Sample *b, float t, Sample *o) {
    float f = b->t > a->t ? (t - a->t) / (b->t - a->t) : 0;
    int k;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    *o = *a;
    o->t = t;
    for (k = 0; k < 3; k++) {
        o->pos[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * f;
        o->vel[k] = a->vel[k] + (b->vel[k] - a->vel[k]) * f;
        o->spin[k] = a->spin[k] + (b->spin[k] - a->spin[k]) * f;
    }
    for (k = 0; k < 4; k++) {
        o->susp[k] = a->susp[k] + (b->susp[k] - a->susp[k]) * f;
        o->wheel[k] = a->wheel[k] + (b->wheel[k] - a->wheel[k]) * f;
    }
    o->engine = a->engine + (b->engine - a->engine) * f;
    o->throttle = a->throttle + (b->throttle - a->throttle) * f;
    o->steer = a->steer + (b->steer - a->steer) * f;
    interp_rot(a, b, f, o->q);
    rot_of_quat(o->q, o->rot);
}
static int g_tmp_counter;

static int stream_open_file(Stream *s) {
    /* The game's ANSI path as the system's (common.h, spec_langue 3.3). */
    char sys_path[PATH_CAP];
    s->f = fopen(path_to_system(s->path, sys_path, sizeof(sys_path)), "w+b");
    if (!s->f) return 0;
    /* Large writes: a slice of ~1 kB a twentieth of a second otherwise reaches the card in small pieces. The buffer is
       a block of the Vita's large-block space, which fclose gives back through the platform (plat_vita.c). */
    setvbuf(s->f, 0, _IOFBF, 65536);
    return 1;
}

int stream_create(Stream *s, int mem, const char *dir) {
    memset(s, 0, sizeof(*s));
    s->mem = mem;
    /* The file's name in both cases: a stream in memory goes on in it past ~Replay Memory Limit. */
    snprintf(s->path, sizeof(s->path), "%s_vcr%d.tmp", dir, g_tmp_counter++);
    if (!mem) {
        make_dirs(dir);
        if (!stream_open_file(s)) return 0;
    }
    s->open = 1;
    return 1;
}

/* A stream in memory past ~Replay Memory Limit (port.h; the PC: never): what it holds is written to its file, and it
   goes on there as a stream of Record To Memory 0 (same bytes, same offsets). 0 when the file cannot be made: the
   stream stays in memory, the game's rule. */
static int stream_spill(Stream *s) {
    char dir[PATH_CAP], *slash;
    str_copy(dir, sizeof(dir), s->path);
    slash = strrchr(dir, '/');
    if (slash) {
        slash[1] = 0;
        make_dirs(dir);
    }
    if (!stream_open_file(s)) return 0;
    if (s->len && fwrite(s->buf, 1, s->len, s->f) != s->len) {
        fclose(s->f);
        s->f = 0;
        plat_remove(s->path);
        return 0;
    }
    free(s->buf);
    s->buf = 0;
    s->cap = 0;
    s->mem = 0;
    s->reading = 0;
    s->spilled = 1;
    return 1;
}

void stream_write(Stream *s, const void *data, size_t n) {
    if (!s->open || !n) return;
    if (s->mem && s->len + n > (size_t)port_value(PORT_REPLAY_MEMORY_LIMIT) * 1024u && port_value(PORT_REPLAY_MEMORY_LIMIT) > 0)
        stream_spill(s);
    if (s->mem) {
        if (s->len + n > s->cap) {
            size_t c = s->cap ? s->cap : 262144;
            while (c < s->len + n) c *= 2;
            s->buf = xrealloc(s->buf, c);
            s->cap = c;
        }
        memcpy(s->buf + s->len, data, n);
    } else {
        if (s->reading) {
            fseek(s->f, (long)s->len, SEEK_SET);
            s->reading = 0;
        }
        fwrite(data, 1, n, s->f);
    }
    s->len += n;
}

size_t stream_read(Stream *s, size_t off, void *out, size_t n) {
    if (!s->open || off >= s->len) return 0;
    if (off + n > s->len) n = s->len - off;
    if (s->mem) {
        memcpy(out, s->buf + off, n);
        return n;
    }
    if (s->cache && off >= s->cache_off && off + n <= s->cache_off + s->cache_len) {
        memcpy(out, s->cache + (off - s->cache_off), n);
        return n;
    }
    if (!s->reading) {
        fflush(s->f);
        s->reading = 1;
    }
    if (n > CACHE_BYTES / 2) {
        fseek(s->f, (long)off, SEEK_SET);
        return fread(out, 1, n, s->f);
    }
    if (!s->cache) s->cache = xmalloc(CACHE_BYTES);
    fseek(s->f, (long)off, SEEK_SET);
    s->cache_off = off;
    s->cache_len = fread(s->cache, 1, CACHE_BYTES, s->f);
    if (n > s->cache_len) n = s->cache_len;
    memcpy(out, s->cache, n);
    return n;
}

void stream_free(Stream *s) {
    if (!s->open) return;
    if (s->mem) {
        free(s->buf);
    } else {
        fclose(s->f);
        plat_remove(s->path);
    }
    free(s->cache);
    memset(s, 0, sizeof(*s));
}

/* ---------- ReplayDir ---------- */

/* ReplayDir of Config.ini under the port's own folder for the game folder root (plat_own_root: root itself on the
   Vita, run/ on the PC, where the player's game folder is never written, an Open-rFactor copy's own root): the
   recorder's files and the .Vcr are written there and the replays listed from there. */
void replay_dir(const char *root, char *out, size_t cap) {
    char rel[192], *c;
    const char *base = plat_own_root(root);
    rfm_config_value(root, "ReplayDir", "REPLAYFRIDGE\\REPLAYS\\", rel, sizeof(rel));
    for (c = rel; *c; c++) {
        if (*c == '\\') *c = '/';
    }
    while (rel[0] == '/') memmove(rel, rel + 1, strlen(rel));
    {
        char found[PATH_CAP];
        size_t n = strlen(rel);
        if (n && rel[n - 1] == '/') rel[n - 1] = 0;
        if (rel[0] && resolve_from(base, rel, found, sizeof(found))) snprintf(out, cap, "%s/", found);
        else snprintf(out, cap, "%s/%s/", base, rel);
    }
}

int replay_list(const char *root, char **names) {
    char dir[PATH_CAP], *all = 0, *p;
    const char **pick;
    int n, i, count = 0;
    size_t used = 0;
    *names = 0;
    /* A write of ~Replay Save Thread that has ended gives its working copy (_vcr*.tmp) and its memory back here (the
       REPLAY page lists the files after a replay is left), not only at the next session. */
    job_reap();
    replay_dir(root, dir, sizeof(dir));
    n = dir_list(dir, &all);
    if (n <= 0) {
        free(all);
        return 0;
    }
    pick = xmalloc(sizeof(char *) * (size_t)n);
    for (p = all, i = 0; i < n; i++, p += strlen(p) + 1) {
        if (str_ends_ci(p, ".vcr")) pick[count++] = p;
    }
    qsort(pick, (size_t)count, sizeof(char *), cmp_text_pointer_ci);
    for (i = 0; i < count; i++) used += strlen(pick[i]) + 1;
    if (count) {
        *names = xmalloc(used);
        used = 0;
        for (i = 0; i < count; i++) {
            size_t k = strlen(pick[i]) + 1;
            memcpy(*names + used, pick[i], k);
            used += k;
        }
    }
    free(pick);
    free(all);
    return count;
}

/* Seconds since 1970 of a file's date as the file system gives it (days from the civil date; the time zone does not
   matter to the two days of replay_clean_temp). 0 for an unknown date. */
static long long file_seconds(const PlatTime *t) {
    long long y = (long long)t->year - (t->month <= 2), era, days;
    unsigned yoe, doy, doe, m = t->month;
    if (!t->year || m < 1 || m > 12) return 0;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (153u * (m > 2 ? m - 3 : m + 9) + 2u) / 5u + t->day - 1u;
    doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    days = era * 146097 + (long long)doe - 719468;
    return days * 86400 + t->hour * 3600 + t->minute * 60 + t->second;
}

void replay_clean_temp(const char *root) {
    char dir[PATH_CAP], *all = 0, *p;
    int n, i;
    long long now = plat_unix_time();
    replay_dir(root, dir, sizeof(dir));
    n = dir_list(dir, &all);
    for (p = all, i = 0; i < n; i++, p += strlen(p) + 1) {
        if (strncasecmp(p, "_vcr", 4) == 0 && str_ends_ci(p, ".tmp")) {
            char path[PATH_CAP];
            PlatStat st;
            long long t;
            snprintf(path, sizeof(path), "%s%s", dir, p);
            if (plat_stat(path, &st) != 0) continue;
            t = file_seconds(&st.mtime);
            if (now > 0 && t > 0 && now - t > 172800) plat_remove(path);
        }
    }
    free(all);
}
Recorder g;

Ref g_refs[REPLAY_SLOTS][REFS];
static short g_ref_n[REPLAY_SLOTS];

/* The "prof replay:" line's counts since the last line (port tool): passes and their time, elements buffered, slices
   written to the working stream (their time: sorting, packing and the write) and their bytes. */
RecorderProf g_prof;

int replay_recording(void) {
    return g.on;
}

static const float k_interval[5] = {1.0f / 6.0f, 1.0f / 8.0f, 1.0f / 10.0f, 1.0f / 12.0f, 1.0f / 24.0f};
static const float k_tol_pos[5] = {0.26f, 0.19f, 0.13f, 0.08f, 0.04f};
static const float k_tol_ori[5] = {0.078f, 0.057f, 0.039f, 0.024f, 0.012f};

static Elem *new_elem(float t, uint32_t hdr, const void *data, int size) {
    Slice *sl;
    Elem *e;
    if (g.next == g.first) return 0;
    sl = &g.ring[(g.next - 1) % RING];
    if (sl->n == sl->cap) {
        sl->cap = sl->cap ? sl->cap * 2 : 32;
        sl->e = xrealloc(sl->e, sizeof(Elem) * (size_t)sl->cap);
    }
    e = &sl->e[sl->n++];
    g_prof.elems++;
    if (size > ELEM_DATA) size = ELEM_DATA;
    e->t = t;
    e->hdr = (hdr & ~(0x3FFu << 8)) | ((uint32_t)size << 8);
    e->dead = 0;
    e->size = (uint8_t)size;
    memcpy(e->data, data, (size_t)size);
    return e;
}

static Elem *ref_elem(const Ref *r) {
    if (r->seq < g.first || r->seq >= g.next) return 0;
    return &g.ring[r->seq % RING].e[r->idx];
}

/* Writes the oldest slice to the working stream (3.6): frames of the elements within 0.02 s of the earliest one left,
   each element its header, a time offset byte (1/4000 s, 255 past 63.75 ms) and its payload. */
void flush_oldest(void) {
    Slice *sl = &g.ring[g.first % RING];
    int *order, n = 0, i, j, s;
    uint8_t *out;
    size_t used = 0, cap;
    uint64_t t_in = thread_now_us(), dt;
    for (s = 0; s < REPLAY_SLOTS; s++) {
        int drop = 0;
        while (drop < g_ref_n[s] && g_refs[s][drop].seq <= g.first) drop++;
        if (drop) {
            memmove(g_refs[s], g_refs[s] + drop, sizeof(Ref) * (size_t)(g_ref_n[s] - drop));
            g_ref_n[s] = (short)(g_ref_n[s] - drop);
        }
    }
    order = xmalloc(sizeof(int) * (size_t)(sl->n + 1));
    for (i = 0; i < sl->n; i++) {
        if (!sl->e[i].dead) order[n++] = i;
    }
    for (i = 1; i < n; i++) {
        int v = order[i];
        for (j = i; j > 0 && sl->e[order[j - 1]].t > sl->e[v].t; j--) order[j] = order[j - 1];
        order[j] = v;
    }
    cap = (size_t)n * (5 + ELEM_DATA) + (size_t)n * 6 + 16;
    out = xmalloc(cap);
    for (i = 0; i < n;) {
        float t0 = sl->e[order[i]].t;
        int k = i;
        size_t head = used;
        while (k < n && sl->e[order[k]].t - t0 <= 0.02f) k++;
        if (g.fx_n == g.fx_cap) {
            g.fx_cap = g.fx_cap ? g.fx_cap * 2 : 4096;
            g.fx = xrealloc(g.fx, sizeof(FrameIx) * (size_t)g.fx_cap);
        }
        g.fx[g.fx_n].t = t0;
        g.fx[g.fx_n].off = (uint32_t)(g.stream.len + head);
        g.fx[g.fx_n].n = (uint32_t)(k - i);
        g.fx_n++;
        write_le_float(out + used, t0);
        write_le16(out + used + 4, (unsigned)(k - i));
        used += 6;
        for (j = i; j < k; j++) {
            const Elem *e = &sl->e[order[j]];
            float d = (e->t - t0) * 4000.0f;
            write_le32(out + used, e->hdr);
            out[used + 4] = (uint8_t)(d >= 255.0f ? 255 : (int)lrintf(fmaxf(0.0f, d)));
            memcpy(out + used + 5, e->data, e->size);
            used += 5 + e->size;
            g.items++;
        }
        if (g.rec_start < 0) g.rec_start = t0;
        g.rec_end = t0;
        i = k;
    }
    stream_write(&g.stream, out, used);
    free(out);
    free(order);
    sl->n = 0;
    g.first++;
    dt = thread_now_us() - t_in;
    g_prof.flushes++;
    g_prof.bytes += used;
    g_prof.flush_us += dt;
    if (dt > g_prof.flush_max) g_prof.flush_max = dt;
}

static void new_slice(void) {
    if (g.next - g.first >= RING) flush_oldest();
    g.ring[g.next % RING].n = 0;
    g.next++;
}

/* Thinning (3.2): the 12 newest waiting samples of a slot, when there are 9 at least; a middle one goes when the
   playback interpolation between kept neighbours finds it again within the fidelity's tolerance (vertical error x 2.5);
   at fidelity 3 and 4 a change of a part between the neighbours keeps them. The port checks every sample already
   dropped between the two neighbours as well. */
static int fits(const Sample *a, const Sample *b, const Sample *s) {
    float f = b->t > a->t ? (s->t - a->t) / (b->t - a->t) : 0, d[3], q[4], dq;
    int k;
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    /* The position first (cheap), the orientation only when it fits. */
    for (k = 0; k < 3; k++) d[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * f - s->pos[k];
    d[1] *= 2.5f;
    if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > g.tol_pos * g.tol_pos) return 0;
    interp_rot(a, b, f, q);
    dq = fabsf(q[0] * s->q[0] + q[1] * s->q[1] + q[2] * s->q[2] + q[3] * s->q[3]);
    if (dq > 1.0f) dq = 1.0f;
    return 2.0f * acosf(dq) <= g.tol_ori;
}
DecCache *g_dec[REPLAY_SLOTS];

static const Sample *decoded(int slot, const Ref *r) {
    DecCache *c = g_dec[slot];
    const Elem *e = ref_elem(r);
    int i;
    if (!e) return 0;
    if (!c) {
        c = g_dec[slot] = xmalloc(sizeof(DecCache));
        for (i = 0; i < DEC_CACHE; i++) c->seq[i] = -1;
        c->next = 0;
    }
    for (i = 0; i < DEC_CACHE; i++) {
        if (c->seq[i] == r->seq && c->idx[i] == r->idx) return &c->s[i];
    }
    i = c->next;
    c->next = (c->next + 1) % DEC_CACHE;
    c->seq[i] = r->seq;
    c->idx[i] = r->idx;
    unpack_sample(e->data, e->hdr, e->t, &c->s[i]);
    return &c->s[i];
}

static void thin_slot(int s) {
    Ref *r = g_refs[s];
    int n = g_ref_n[s], first = n > THIN_WINDOW ? n - THIN_WINDOW : 0, m = n - first, i, a, k, out;
    const Sample *smp[THIN_WINDOW];
    unsigned char gone[THIN_WINDOW];
    if (m < 9) return;
    for (i = 0; i < m; i++) {
        smp[i] = decoded(s, &r[first + i]);
        if (!smp[i]) return;
    }
    memset(gone, 0, sizeof(gone));
    a = 0;
    for (k = 1; k < m - 1; k++) {
        int ok = !(g.fidelity >= 3 && smp[a]->parts != smp[k + 1]->parts) && smp[k + 1]->t - smp[a]->t > 0.02f;
        int j;
        for (j = a + 1; ok && j <= k; j++) ok = fits(smp[a], smp[k + 1], smp[j]);
        if (ok) gone[k] = 1;
        else a = k;
    }
    out = first;
    for (i = 0; i < m; i++) {
        if (gone[i]) {
            Elem *e = ref_elem(&r[first + i]);
            if (e) e->dead = 1;
        } else {
            r[out++] = r[first + i];
        }
    }
    g_ref_n[s] = (short)out;
}

/* The slots the recorder asks for: the field's, then the safety car's (104). */
static int slot_at(int k) {
    if (k < g.slots) return k;
    return k == g.slots && g.st.sc_slot >= g.slots && g.st.sc_slot < REPLAY_SLOTS ? g.st.sc_slot : -1;
}

static void identity(double clock) {
    int s, i, k;
    for (k = 0; k <= g.slots; k++) {
        ReplayEntry e;
        int have, open = -1;
        if ((s = slot_at(k)) < 0) continue;
        have = g.st.entry && g.st.entry(s, &e);
        for (i = g.ent_n - 1; i >= 0; i--) {
            if (g.ent[i].slot == s && g.ent[i].end == OPEN_TIME) {
                open = i;
                break;
            }
        }
        if (open >= 0 && (!have || strcmp(g.ent[open].e.driver, e.driver) != 0 || strcasecmp(g.ent[open].e.veh, e.veh) != 0)) {
            g.ent[open].end = (float)clock;
            open = -1;
        }
        if (have && open < 0 && g.ent_n < ENTRY_CAP) {
            g.ent[g.ent_n].slot = s;
            g.ent[g.ent_n].e = e;
            g.ent[g.ent_n].start = (float)clock;
            g.ent[g.ent_n].end = OPEN_TIME;
            g.ent_n++;
        }
    }
}

void drop_recording(void) {
    int i;
    for (i = 0; i < RING; i++) {
        free(g.ring[i].e);
        g.ring[i].e = 0;
        g.ring[i].n = g.ring[i].cap = 0;
    }
    stream_free(&g.stream);
    free(g.fx);
    free(g.ent);
    g.fx = 0;
    g.ent = 0;
    g.fx_n = g.fx_cap = g.ent_n = 0;
    memset(g_ref_n, 0, sizeof(g_ref_n));
    for (i = 0; i < REPLAY_SLOTS; i++) {
        free(g_dec[i]);
        g_dec[i] = 0;
    }
    g.on = 0;
}

/* The names of the track's SCN and AIW as the header keeps them (spec_replay 8.2: the file names with their extension,
   as found by the track's loading): <stem>.scn / .aiw found without case in the GDB's folder, else the stem with the
   extension in capitals. */
static void scene_names(const char *gdb, char *scn, char *aiw, size_t cap) {
    char dir[PATH_CAP], stem[64], *all = 0, *p, *slash;
    int n, i, k;
    str_copy(dir, sizeof(dir), gdb);
    slash = strrchr(dir, '/');
    if (!slash) slash = strrchr(dir, '\\');
    str_copy(stem, sizeof(stem), slash ? slash + 1 : dir);
    if ((p = strrchr(stem, '.')) != 0) *p = 0;
    if (slash) slash[1] = 0;
    else dir[0] = 0;
    snprintf(scn, cap, "%s.SCN", stem);
    snprintf(aiw, cap, "%s.AIW", stem);
    n = dir[0] ? dir_list(dir, &all) : 0;
    for (p = all, i = 0; i < n; i++, p += strlen(p) + 1) {
        for (k = 0; k < 2; k++) {
            char want[80];
            snprintf(want, sizeof(want), "%s%s", stem, k ? ".aiw" : ".scn");
            if (strcasecmp(p, want) == 0) str_copy(k ? aiw : scn, cap, p);
        }
    }
    free(all);
}

void replay_begin(const ReplayStart *s) {
    int rr, rh, fid;
    char last[160];
    job_finish();
    str_copy(last, sizeof(last), g.last_save);
    if (g.on) drop_recording();
    memset(&g, 0, sizeof(g));
    str_copy(g.last_save, sizeof(g.last_save), last);
    rr = settings_value("Record Replays", 1) > 0.5f;
    rh = settings_value("Record Hotlaps", rr ? 1.0f : 0.0f) > 0.5f;
    if (!s || (!rr && !rh) || !s->car) return;
    g.st = *s;
    str_copy(g.root, sizeof(g.root), s->root ? s->root : "");
    str_copy(g.gdb, sizeof(g.gdb), s->gdb_path ? s->gdb_path : "");
    str_copy(g.rfm, sizeof(g.rfm), s->rfm_file ? s->rfm_file : "");
    str_copy(g.season, sizeof(g.season), s->season ? s->season : "");
    g.st.root = g.root;
    g.st.gdb_path = g.gdb;
    scene_names(g.gdb, g.scn, g.aiw, sizeof(g.scn));
    g.record_replays = rr;
    g.record_hotlaps = rh;
    fid = (int)settings_value("Replay Fidelity", 4);
    if (fid < 0) fid = 0;
    if (fid > 4) fid = 4;
    g.fidelity = fid;
    g.interval = k_interval[fid];
    g.tol_pos = k_tol_pos[fid];
    g.tol_ori = k_tol_ori[fid];
    g.super_player = settings_value("Super Player Replay", 1) > 0.5f;
    g.slots = s->slots > REPLAY_SLOTS ? REPLAY_SLOTS : s->slots;
    replay_dir(g.root, g.dir, sizeof(g.dir));
    if (!stream_create(&g.stream, settings_value("Record To Memory", 0) > 0.5f, g.dir)) {
        snprintf(g.last_save, sizeof(g.last_save), "replay: cannot open the working stream in %s", g.dir);
        return;
    }
    g.ent = xmalloc(sizeof(EntryRec) * ENTRY_CAP);
    g.last_pass = -1.0e9;
    g.last_ident = -1.0e9;
    g.rec_start = g.rec_end = -1.0;
    g.hot0 = g.hot1 = -1.0f;
    g.first = g.next = 0;
    g.on = 1;
}

void replay_pass(double clock) {
    uint64_t t0, dt;
    if (!g.on) return;
    t0 = thread_now_us();
    pass(clock);
    dt = thread_now_us() - t0;
    g.cost += dt;
    g.cost_n++;
    if (dt > g.cost_max) g.cost_max = dt;
    g_prof.passes++;
    g_prof.pass_us += dt;
    if (dt > g_prof.pass_max) g_prof.pass_max = dt;
}

void pass(double clock) {
    double d;
    int s, kk;
    d = clock - g.last_pass;
    /* A pass only when the clock moved on by more than 0.01 s (3.1). */
    if (d <= 0.01) return;
    if (d > 1.0) d = 1.0;
    if (g.last_pass < -1.0e8) g.begin_clock = clock;
    g.last_pass = clock;
    g.last_clock = clock;
    /* A new slice each sampling interval (3.6). */
    g.ring_acc += (float)d;
    if (g.next == g.first || g.ring_acc > g.interval) {
        g.ring_acc = 0;
        new_slice();
    }
    /* Who drives what, every 0.15 s (3.5). */
    if (clock - g.last_ident >= 0.15) {
        g.last_ident = clock;
        identity(clock);
    }
    for (kk = 0; kk <= g.slots; kk++) {
        ReplayCar c;
        float acc[3] = {0, 0, 0};
        uint8_t p[SAMPLE_BYTES];
        Elem *e;
        int k, near;
        float q[4];
        if ((s = slot_at(kk)) < 0) continue;
        g.slot_acc[s] += (float)d;
        /* Past the interval the slot's counter goes back to 0 (not less the interval) and a sample is taken. */
        if (g.have_prev[s] && g.slot_acc[s] <= g.interval) continue;
        g.slot_acc[s] = 0;
        memset(&c, 0, sizeof(c));
        if (!g.st.car(s, &c)) {
            g.have_prev[s] = 0;
            continue;
        }
        if (c.lock > 0) g.lock[s] = c.lock;
        quat_of(c.rot, q);
        quat_unit(q);
        near = g.have_prev[s] && clock - g.prev_t[s] > 1e-4 && clock - g.prev_t[s] < 1.0;
        if (near) {
            for (k = 0; k < 3; k++) acc[k] = (c.vel[k] - g.prev_vel[s][k]) / (float)(clock - g.prev_t[s]);
        }
        if (c.no_spin) {
            /* The rotation since the last sample, in the car's axes. */
            memset(c.spin, 0, sizeof(c.spin));
            if (near) {
                float inv[4] = {g.prev_q[s][0], -g.prev_q[s][1], -g.prev_q[s][2], -g.prev_q[s][3]}, r[4], v[3];
                qmul(inv, q, r);
                qlog(r, v);
                for (k = 0; k < 3; k++) c.spin[k] = v[k] / (float)(clock - g.prev_t[s]);
            }
        }
        memcpy(g.prev_q[s], q, sizeof(q));
        memcpy(g.prev_vel[s], c.vel, sizeof(c.vel));
        g.prev_t[s] = clock;
        g.have_prev[s] = 1;
        pack_sample(&c, acc, p);
        e = new_elem((float)clock, state_header(s, c.gear, g.st.session), p, SAMPLE_BYTES);
        if (e) {
            Ref *r;
            if (g_ref_n[s] >= REFS) {
                memmove(g_refs[s], g_refs[s] + 1, sizeof(Ref) * (REFS - 1));
                g_ref_n[s]--;
            }
            r = &g_refs[s][g_ref_n[s]++];
            r->seq = g.next - 1;
            r->idx = (int)(e - g.ring[(g.next - 1) % RING].e);
        }
    }
    /* One slot in twelve, in turn; the player's samples stay with Super Player Replay (3.3). */
    for (s = g.pass % 12; s < REPLAY_SLOTS; s += 12) {
        if (g.super_player && s == g.st.player_slot) continue;
        thin_slot(s);
    }
    g.pass++;
}

static uint32_t port_header(int slot, int sub) {
    return (uint32_t)(slot & 0xFF) | ((uint32_t)(sub & 63) << 18) | ((uint32_t)(g.st.session & 31) << 24) | ((uint32_t)CLASS_PORT << 29);
}

void replay_message(double clock, int slot, const char *text, int level) {
    uint8_t p[ELEM_DATA];
    size_t n;
    if (!g.on || !text || !text[0]) return;
    n = strlen(text);
    if (n > ELEM_DATA - 1) n = ELEM_DATA - 1;
    p[0] = (uint8_t)level;
    memcpy(p + 1, text, n);
    new_elem((float)clock, port_header(slot, REPLAY_EV_MESSAGE), p, (int)n + 1);
}

void replay_impact(double clock, int slot, const float point[3], float speed) {
    uint8_t p[16];
    if (!g.on) return;
    write_le_float(p, point[0]);
    write_le_float(p + 4, point[1]);
    write_le_float(p + 8, point[2]);
    write_le_float(p + 12, speed);
    new_elem((float)clock, port_header(slot, REPLAY_EV_IMPACT), p, 16);
}

void replay_weather_seed(double clock, unsigned seed, int mode) {
    uint8_t p[5];
    if (!g.on) return;
    write_le32(p, seed);
    p[4] = (uint8_t)mode;
    new_elem((float)clock, port_header(255, REPLAY_EV_WEATHER_SEED), p, 5);
}

/* Effects (spec_effets 15.2): the backfire is the game's vehicle event (class 1, sub-type 0, no payload); the wall
   skid (its layout in the game codes the height in a way not read) and the compact state of a car's effects (the game's
   way into the replay is not read, spec 17.9) are the port's events. */
void replay_backfire(double clock, int slot) {
    uint32_t hdr;
    if (!g.on) return;
    hdr = (uint32_t)(slot & 0xFF) | ((uint32_t)(g.st.session & 31) << 24) | ((uint32_t)CLASS_VEHICLE << 29);
    {
        static const uint8_t none = 0;
        new_elem((float)clock, hdr, &none, 0);
    }
}

static uint32_t game_header(int slot, int cls, int sub) {
    return (uint32_t)(slot & 0xFF) | ((uint32_t)(sub & 63) << 18) | ((uint32_t)(g.st.session & 7) << 24) | ((uint32_t)cls << 29);
}

static int unit127(float v) {
    return v > 1.0f ? 127 : v < -1.0f ? -127 : round_to_int(v * 127.0f);
}

/* A wall skid (spec_replay 10.4): class 1, sub-type 9, 28 bytes: the position packed as an object's, the wall's normal
   at 1/127, the amount x 255; the game leaves the last 16 bytes as the message's memory held them (written 0 here). */
void replay_wallskid(double clock, int slot, const float data[7]) {
    uint8_t p[28];
    int k;
    if (!g.on) return;
    memset(p, 0, sizeof(p));
    pack_pos(data, p);
    for (k = 0; k < 3; k++) p[8 + k] = (uint8_t)(int8_t)unit127(data[3 + k]);
    {
        float a = data[6] * 255.0f;
        int v = round_to_int(a);
        p[11] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    new_elem((float)clock, game_header(slot, CLASS_VEHICLE, 9), p, 28);
}

/* A car's compact effects state (spec_effets_restants 2.3, spec_replay 10.4; dispatch): the game's vehicle event, class
   1, sub-type 2, its 6 or 16 bytes as vfx_compact gives them (the wheels' skid integer in bits 6 and 7). */
void replay_fx_state(double clock, int slot, const uint8_t *state, int n) {
    uint8_t p[16];
    if (!g.on || !state || (n != 6 && n != 16)) return;
    memcpy(p, state, (size_t)n);
    new_elem((float)clock, game_header(slot, CLASS_VEHICLE, 2), p, n);
}

/* The standings (spec_replay 10.5, dispatch): class 3, sub-type 5, slot 255: three values of the leader (-1: none
   known), then the cars' slots in their order; the replay's places come from them. */
void replay_standings(double clock, const uint8_t *slots, int n) {
    uint8_t p[12 + REPLAY_SLOTS];
    if (!g.on || n < 0) return;
    if (n > REPLAY_SLOTS) n = REPLAY_SLOTS;
    write_le_float(p, -1.0f);
    write_le_float(p + 4, -1.0f);
    write_le_float(p + 8, -1.0f);
    memcpy(p + 12, slots, (size_t)n);
    new_elem((float)clock, game_header(255, 3, 5), p, 12 + n);
}

/* A vehicle's sound (spec_replay 10.1; the gear changes 24..29 and the hits): class 2, sub-type 0, the header's bits
   27..28 at 1, 3 bytes: a word of the pitch ((p - 0.25) x 136.26666, 0..511, bits 0..8), the volume (x 31, 0..31, bits
   9..13) and the priority (bits 14..15), then the sound's number. The game's hits add a fourth byte, the other party
   (only its network's log reads it). */
void replay_vehicle_sound(double clock, int slot, int id, int prio, float vol, float pitch) {
    uint8_t p[3];
    int v, q;
    if (!g.on || slot < 0 || slot >= REPLAY_SLOTS || id < 0 || id > 255) return;
    v = vol < 0 ? 0 : vol > 1.0f ? 31 : round_to_int(vol * 31.0f);
    q = pitch < 0.25f ? 0 : pitch > 4.0f ? 511 : round_to_int((pitch - 0.25f) * 136.26666f);
    write_le16(p, (unsigned)(q + ((v + 32 * (prio & 3)) << 9)));
    p[2] = (uint8_t)id;
    new_elem((float)clock, game_header(slot, 2, 0) | (1u << 27), p, 3);
}

/* A car's hubs (~Hub Damage, the port's): class 7, its floats as given (100 bytes). */
void replay_hub(double clock, int slot, const float data[REPLAY_HUB_FLOATS]) {
    uint8_t p[REPLAY_HUB_FLOATS * 4];
    int k;
    if (!g.on || slot < 0 || slot >= REPLAY_SLOTS) return;
    for (k = 0; k < REPLAY_HUB_FLOATS; k++) write_le_float(p + 4 * k, data[k]);
    new_elem((float)clock, port_header(slot, REPLAY_EV_HUB), p, (int)sizeof(p));
}

/* A record of a car's soft pieces (the port's, class 7, sub-type REPLAY_EV_SOFT, spin.h): in pieces of at most
   ELEM_DATA bytes, each the record's number for its slot, its piece's place and the count, then its bytes (the game
   skips them by their size, as every class 7 element). */
int replay_soft(double clock, int slot, const void *rec, int size) {
    static uint8_t seq[256];
    uint8_t p[ELEM_DATA];
    int room = REPLAY_SOFT_PIECE, count, i, ok = 1;
    if (!g.on || slot < 0 || (slot >= REPLAY_SLOTS && slot != 255) || !rec || size <= 0) return 0;
    count = (size + room - 1) / room;
    if (count > 15) return 0;
    seq[slot]++;
    for (i = 0; i < count; i++) {
        int n = size - i * room < room ? size - i * room : room;
        p[0] = seq[slot];
        p[1] = (uint8_t)(i << 4 | count);
        memcpy(p + 2, (const uint8_t *)rec + i * room, (size_t)n);
        if (!new_elem((float)clock, port_header(slot, REPLAY_EV_SOFT), p, n + 2)) ok = 0;
    }
    return ok;
}

void replay_water(double clock, const unsigned char *data, int size) {
    if (!g.on || !data || size <= 0 || size > ELEM_DATA) return;
    new_elem((float)clock, port_header(255, REPLAY_EV_WATER), data, size);
}

void replay_dry(double clock, const unsigned char *data, int size) {
    if (!g.on || !data || size <= 0 || size > ELEM_DATA) return;
    new_elem((float)clock, port_header(255, REPLAY_EV_DRY), data, size);
}

/* A body's deformation: class 1, sub-type 7, 10 bytes: the point over (2, 1.5, 3.5) and the vector, each at 1/127 in
   three signed bytes, then the float the body orders its operations by. */
void replay_deform(double clock, int slot, const float point[3], const float vec[3], float key) {
    uint8_t p[10];
    if (!g.on || slot < 0 || slot >= REPLAY_SLOTS) return;
    p[0] = (uint8_t)(int8_t)unit127(point[0] * 0.5f);
    p[1] = (uint8_t)(int8_t)unit127(point[1] * 0.66666669f);
    p[2] = (uint8_t)(int8_t)unit127(point[2] * 0.2857143f);
    p[3] = (uint8_t)(int8_t)unit127(vec[0]);
    p[4] = (uint8_t)(int8_t)unit127(vec[1]);
    p[5] = (uint8_t)(int8_t)unit127(vec[2]);
    write_le_float(p + 6, key);
    new_elem((float)clock, game_header(slot, CLASS_VEHICLE, 7), p, 10);
}

/* The weather's state: class 1, sub-type 4, slot 255, 14 bytes as packed by the weather. */
void replay_weather(double clock, const unsigned char state[14]) {
    if (!g.on || !state) return;
    new_elem((float)clock, game_header(255, CLASS_VEHICLE, 4), state, 14);
}

/* The clouds' maps: class 1, sub-type 5, slot 255, the two names each with its NUL. */
void replay_sky(double clock, const char *clouds_s, const char *clouds_r) {
    uint8_t p[96];
    size_t a = strlen(clouds_s ? clouds_s : ""), b = strlen(clouds_r ? clouds_r : "");
    if (!g.on) return;
    if (a > 31) a = 31;
    if (b > 31) b = 31;
    memcpy(p, clouds_s ? clouds_s : "", a);
    p[a] = 0;
    memcpy(p + a + 1, clouds_r ? clouds_r : "", b);
    p[a + 1 + b] = 0;
    new_elem((float)clock, game_header(255, CLASS_VEHICLE, 5), p, (int)(a + b + 2));
}

/* A storm's event: the lightning class 1, sub-type 6, the thunder class 2, sub-type 1, slot 255, one byte: the value x
   255 truncated. */
void replay_storm(double clock, int thunder, float value) {
    uint8_t p[1];
    int v = (int)(value * 255.0f);
    if (!g.on) return;
    p[0] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
    new_elem((float)clock, thunder ? game_header(255, 2, 1) : game_header(255, CLASS_VEHICLE, 6), p, 1);
}

/* A car reset with the first argument 0 (the return to the monitor, the getting in): class 1, sub-type 8, four bytes,
   the float of the reset's clock (written past the header right after it, before the frame's recorder takes the
   message): the time the dispatcher gives the body's full repair. */
void replay_body_reset(double clock, int slot) {
    uint8_t p[4];
    if (!g.on || slot < 0 || slot >= REPLAY_SLOTS) return;
    write_le_float(p, (float)clock);
    new_elem((float)clock, game_header(slot, CLASS_VEHICLE, 8), p, 4);
}

/* A repair at the stop (at the service's start, repair asked): class 5, sub-type 1 for the full repair, else 0, and no
   payload: the game writes the header alone, its dispatcher reads the float it passes to the body's trim (its time)
   from the message's memory past it (whatever an earlier message left there). */
void replay_repair(double clock, int slot, int full) {
    static const uint8_t none[1] = {0};
    if (!g.on || slot < 0 || slot >= REPLAY_SLOTS) return;
    new_elem((float)clock, game_header(slot, 5, full ? 1 : 0), none, 0);
}

/* A timing line crossed (spec_replay 10.3): class 3, sub-type 6, 11 bytes: the time into the lap at that line (-1
   unknown), the crossing time, the lap (bits 0..13, 0x3FFF none) with the line (bits 14..15: 1 sector 1's end, 2 sector
   2's, 0 the lap's), the car's fuel over its tank x 255 rounded as the FPU does (the vehicle's +12636 x +12644: fuel x
   1 / tank; the dispatcher keeps the lowest of a lap in its record, +0x12, the results' fuel=). The header's bits
   27..28 are 3 at the lap's line, 2 at a sector's (3 - (line != 0)). The game's 14-byte form (three more bytes copied
   into the vehicle) is a network client's only. */
void replay_lap(double clock, int slot, float into_lap, float crossing, int lap, int line, float fuel) {
    uint8_t p[11];
    int f;
    if (!g.on || slot < 0 || slot >= REPLAY_SLOTS) return;
    write_le_float(p, into_lap);
    write_le_float(p + 4, crossing);
    write_le16(p + 8, (unsigned)((lap < 0 || lap > 0x3FFE ? 0x3FFF : lap) | ((line & 3) << 14)));
    f = round_to_int(fuel * 255.0f);
    p[10] = (uint8_t)(f < 0 ? 0 : f > 255 ? 255 : f);
    new_elem((float)clock, game_header(slot, 3, 6) | ((uint32_t)(line != 0 ? 2 : 3) << 27), p, 11);
}

/* v rounded to the nearest integer (lrintf: a half to the even one, the default rounding) */
static int round_to_int(float v) {
    return (int)lrintf(v);
}

/* x and z at 1/64 m on 22 bits, y at 1/128 m on 20 bits split over the two words' tops. */
static void pack_pos(const float p[3], uint8_t *o) {
    int x = p[0] > 32767.98f ? 0x1FFFFF : p[0] < -32767.98f ? -2097151 : round_to_int(p[0] * 64.0f);
    int y = p[1] > 4095.9919f ? 0x7FFFF : p[1] < -4095.9919f ? -524287 : round_to_int(p[1] * 128.0f);
    int z = p[2] > 32767.98f ? 0x1FFFFF : p[2] < -32767.98f ? -2097151 : round_to_int(p[2] * 64.0f);
    uint32_t w0 = ((uint32_t)x & 0x3FFFFFu) | ((uint32_t)y << 22);
    uint32_t w1 = ((uint32_t)z & 0x3FFFFFu) | (((uint32_t)y << 12) & 0xFFC00000u);
    write_le32(o, w0);
    write_le32(o + 4, w1);
}

void unpack_pos(const uint8_t *in, float p[3]) {
    uint32_t w0 = read_le32(in), w1 = read_le32(in + 4);
    p[0] = (float)sign_extend(w0, 22) / 64.0f;
    p[2] = (float)sign_extend(w1, 22) / 64.0f;
    p[1] = (float)(int32_t)((w1 & 0xFFC00000u) + ((w0 >> 10) & 0x3FF000u)) / 524288.0f;
}

/* The quaternion (w, x, y, z of the game's matrix, the port's convention) without its largest part: its index on 2 bits,
   the three others on 10 bits each, x 722.66315 + 511; the sign made positive on the part left out. */
static uint32_t pack_quat(const float q[4]) {
    int big = 0, k, n = 0;
    float s = 1.0f;
    int c[3];
    for (k = 1; k < 4; k++) {
        if (fabsf(q[k]) > fabsf(q[big])) big = k;
    }
    if (q[big] < 0) s = -1.0f;
    for (k = 0; k < 4; k++) {
        if (k != big) c[n++] = round_to_int(s * q[k] * 722.66315f) + 511;
    }
    return ((uint32_t)big << 30) | (((uint32_t)c[0] & 0x3FFu) << 20) | (((uint32_t)c[1] & 0x3FFu) << 10) | ((uint32_t)c[2] & 0x3FFu);
}

static void unpack_quat(uint32_t w, float q[4]) {
    float c[3], big;
    int k, n = 0, at = (int)(w >> 30);
    c[0] = (float)((int)((w >> 20) & 0x3FF) - 511) * 0.0013837706f;
    c[1] = (float)((int)((w >> 10) & 0x3FF) - 511) * 0.0013837706f;
    c[2] = (float)((int)(w & 0x3FF) - 511) * 0.0013837706f;
    big = 1.0f - c[0] * c[0] - c[1] * c[1] - c[2] * c[2];
    big = big > 0 ? sqrtf(big) : 0;
    for (k = 0; k < 4; k++) q[k] = k == at ? big : c[n++];
}

/* One part of the spin: x and z on 11 bits (10 + a range bit), y on 10 (9 + the bit): 1/8 rad/s up to 63.875 (31.875 for
   y), beyond it 1/4 rad/s from 63.75 (31.75) up to 191.5 (95.5). */
static uint32_t spin_code(float v, float lim, float far_lim, float base, uint32_t range_bit, int hi) {
    int c;
    if (v <= lim) {
        if (v >= -lim) return (uint32_t)round_to_int(v * 8.0f) & ~range_bit;
        if (v >= -far_lim) return (uint32_t)round_to_int((v + base) * 4.0f);
        return (uint32_t)(-hi);
    }
    if (v <= far_lim) {
        c = round_to_int((v - base) * 4.0f);
        return (uint32_t)c | range_bit;
    }
    return (uint32_t)(hi | (int)range_bit);
}

static uint32_t pack_spin(const float s[3]) {
    uint32_t x = spin_code(s[0], 63.875f, 191.5f, 63.75f, 0x400u, 511), y = spin_code(s[1], 31.875f, 95.5f, 31.75f, 0x200u, 255);
    uint32_t z = spin_code(s[2], 63.875f, 191.5f, 63.75f, 0x400u, 511);
    return (x & 0x7FFu) + (((y & 0x3FFu) + (z << 10)) << 11);
}

static void unpack_spin(uint32_t w, float s[3]) {
    float v;
    if (w & 0x400u) {
        v = (float)((int32_t)(w << 22) >> 22) * 0.25f;
        s[0] = v >= 0 ? v + 63.75f : v - 63.75f;
    } else {
        s[0] = (float)((int32_t)(w << 22) >> 22) * 0.125f;
    }
    if (w & 0x100000u) {
        v = (float)((int32_t)((w & 0xFFFFF800u) << 12) >> 23) * 0.25f;
        s[1] = v >= 0 ? v + 31.75f : v - 31.75f;
    } else {
        s[1] = (float)((int32_t)((w & 0xFFFFF800u) << 12) >> 23) * 0.125f;
    }
    if ((int32_t)w < 0) {
        v = (float)((int32_t)((w & 0xFFE00000u) << 1) >> 22) * 0.25f;
        s[2] = v >= 0 ? v + 63.75f : v - 63.75f;
    } else {
        s[2] = (float)((int32_t)((w & 0xFFE00000u) << 1) >> 22) * 0.125f;
    }
}

static int vel_code(float v) {
    return v > 255.99001f ? 0x7FFF : v < -255.99001f ? -32767 : round_to_int(v * 128.0f);
}

void replay_object(int type, const ReplayObject *o) {
    uint8_t p[OBJECT_BYTES];
    uint32_t hdr;
    float q[4];
    int k;
    if (!g.on || !o || type < 0 || type > 5) return;
    write_le16(p, (unsigned)o->number);
    pack_pos(o->pos, p + 2);
    quat_of(o->rot, q);
    quat_unit(q);
    write_le32(p + 10, pack_quat(q));
    write_le32(p + 14, pack_spin(o->spin));
    for (k = 0; k < 3; k++) write_le16(p + 18 + 2 * k, (unsigned)vel_code(o->vel[k]) & 0xFFFFu);
    hdr = 0xFFu | ((uint32_t)type << 18) | ((uint32_t)(((g.st.session & 7) + 8 * (o->state & 3)) & 31) << 24) |
          ((uint32_t)CLASS_STATE << 29);
    new_elem((float)o->t, hdr, p, OBJECT_BYTES);
}

/* A piece's half the air tore off (~Part Torn Off By The Air, port.h): the port's, class 7, sub-type REPLAY_EV_CHUNK, the
   free object's 24 bytes (its number, place, turn, spin and velocity as replay_object packs them). */
void replay_chunk(const ReplayObject *o) {
    uint8_t p[OBJECT_BYTES];
    float q[4];
    int k;
    if (!g.on || !o) return;
    write_le16(p, (unsigned)o->number);
    pack_pos(o->pos, p + 2);
    quat_of(o->rot, q);
    quat_unit(q);
    write_le32(p + 10, pack_quat(q));
    write_le32(p + 14, pack_spin(o->spin));
    for (k = 0; k < 3; k++) write_le16(p + 18 + 2 * k, (unsigned)vel_code(o->vel[k]) & 0xFFFFu);
    new_elem((float)o->t, port_header(255, REPLAY_EV_CHUNK), p, OBJECT_BYTES);
}

int replay_object_read(const void *data, int size, ReplayObject *out) {
    const uint8_t *p = (const uint8_t *)data;
    float q[4];
    int k;
    if (!data || !out || size < OBJECT_BYTES) return 0;
    memset(out, 0, sizeof(*out));
    out->number = (int)read_le16(p);
    out->t = replay_event_time();
    unpack_pos(p + 2, out->pos);
    unpack_quat(read_le32(p + 10), q);
    quat_unit(q);
    rot_of_quat(q, out->rot);
    unpack_spin(read_le32(p + 14), out->spin);
    for (k = 0; k < 3; k++) out->vel[k] = (float)(int16_t)read_le16(p + 18 + 2 * k) / 128.0f;
    return 1;
}

void replay_hotlap(float lap_start, float lap_end) {
    if (!g.on) return;
    g.hot0 = lap_start;
    g.hot1 = lap_end;
}
