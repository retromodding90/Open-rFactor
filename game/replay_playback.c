/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The playback of a replay: its clock, its cars posed from their samples, its events and its views. */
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
#include "vec3.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

#include "replay_internal.h"

/* ---------- playback ---------- */

typedef struct TapeSample {
    float t;
    uint32_t off; /* payload in the stream, or in the overlay with OVERLAY_BIT */
    uint32_t hdr;
} TapeSample;

typedef struct SlotTape {
    TapeSample *s;
    int n, cap;
    int ia, ib;          /* decoded pair */
    Sample a, b;
    int hint;
} SlotTape;

/* A timing line crossed, as the replay keeps it: the lap and the line, the time into the lap, the time. */
typedef struct LapRec {
    uint16_t code;
    float into, at;
} LapRec;

static struct {
    int kind;            /* 0 none, 1 instant, 2 file */
    int state;           /* instant: 1 playing, 2 ending, 3 over */
    Stream file_stream;  /* file playback's working copy */
    Stream *src;
    uint8_t *overlay;
    size_t ov_len, ov_cap;
    SlotTape slot[REPLAY_SLOTS];
    TapeSample *ev;
    int ev_n, ev_cap;
    double t, t0, t1, view_t;
    int cmd;
    long step40;
    float lb, lb_target, lb_rate;
    int letterbox;
    float length;
    ReplayView view[REPLAY_SLOTS];
    float roll[REPLAY_SLOTS][4];
    /* a file */
    VcrHead h;
    char path[PATH_CAP];
    FrameIx *fx;
    int fx_n, fx_cap;
    LapRec *lap[REPLAY_SLOTS];
    int lap_n[REPLAY_SLOTS], lap_cap[REPLAY_SLOTS];
    uint8_t order[REPLAY_SLOTS];
    int order_n;
    double ev_t;         /* time of the element being given to the event function */
    StudioCamera cam;    /* the active camera, for a new timeline */
    int vsounds;         /* the vehicles' sounds (class 2, sub-type 0) of the tape */
    int port_events;     /* the port's own events (class 7) of the tape: the port recorded it, not the game */
} pb;

double replay_event_time(void) {
    return pb.ev_t;
}

static void tape_add(TapeSample **arr, int *n, int *cap, float t, uint32_t off, uint32_t hdr) {
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 256;
        *arr = xrealloc(*arr, sizeof(TapeSample) * (size_t)*cap);
    }
    (*arr)[*n].t = t;
    (*arr)[*n].off = off;
    (*arr)[*n].hdr = hdr;
    (*n)++;
}

static void lap_add(int slot, float into, float at, uint16_t code) {
    LapRec *l;
    if (slot < 0 || slot >= REPLAY_SLOTS) return;
    /* What was kept at this time or later goes first. */
    while (pb.lap_n[slot] > 0 && at <= pb.lap[slot][pb.lap_n[slot] - 1].at) pb.lap_n[slot]--;
    if (pb.lap_n[slot] == pb.lap_cap[slot]) {
        pb.lap_cap[slot] = pb.lap_cap[slot] < 16 ? 16 : pb.lap_cap[slot] * 2;
        pb.lap[slot] = xrealloc(pb.lap[slot], sizeof(LapRec) * (size_t)pb.lap_cap[slot]);
    }
    l = &pb.lap[slot][pb.lap_n[slot]++];
    l->code = code;
    l->into = into;
    l->at = at;
}

static void tape_element(float t, uint32_t hdr, uint32_t off) {
    int cls = (int)(hdr >> 29), sub = (int)((hdr >> 18) & 63), size = (int)((hdr >> 8) & 0x3FF), slot = (int)(hdr & 0xFF);
    if (cls == CLASS_STATE && sub >= 7 && sub <= 8 + PHYS_GEARS_MAX && size == SAMPLE_BYTES && slot < REPLAY_SLOTS) {
        SlotTape *st = &pb.slot[slot];
        if (st->n && t < st->s[st->n - 1].t) return; /* out of order: dropped */
        tape_add(&st->s, &st->n, &st->cap, t, off, hdr);
    } else if (cls == 3 && sub == 6 && size >= 10) {
        /* The timing lines are read with the frames' index, cars 0..103. */
        uint8_t p[10];
        if (slot <= 103) {
            if (off & OVERLAY_BIT) memcpy(p, pb.overlay + (off & ~OVERLAY_BIT), 10);
            else if (stream_read(pb.src, off, p, 10) != 10) return;
            lap_add(slot, read_le_float(p), read_le_float(p + 4), (uint16_t)read_le16(p + 8));
        }
    } else if (cls == CLASS_PORT || (cls == CLASS_STATE && sub <= 5) ||
               (cls == CLASS_VEHICLE && (sub == 0 || sub == 2 || (sub >= 4 && sub <= 7) || sub == 9)) || (cls == 2 && sub <= 1) ||
               (cls == 3 && sub == 5) || (cls == 5 && sub <= 1)) {
        /* The port's events; the game's: the free objects (class 0, 0..5), backfires, effects states, the weather's state
           and the clouds' maps, lightnings, body deformations and wall skids (class 1, 0, 2, 4 to 7, 9; spec_effets 7.1,
           spec_effets_restants 2.3), the vehicles' sounds and the thunders (class 2, 0 and 1), the standings (class 3, 5),
           the repairs (class 5, 0 and 1). */
        tape_add(&pb.ev, &pb.ev_n, &pb.ev_cap, t, off, hdr);
        if (cls == 2 && sub == 0) pb.vsounds++;
        if (cls == CLASS_PORT) pb.port_events++;
    }
    /* Not replayed: those acting on a live session or a network only, and the values not identified (1, 8; 1, 10; 2, 2;
       3, 7 to 3, 9; 3, 20 and 3, 21; spec_replay 10.1). */
}

int replay_vehicle_sounds(void) {
    return pb.kind != 0 && pb.vsounds > 0;
}

/* Frames of a stream from byte off, those of time >= from only; with index, the frames' index of a file. */
static void tape_scan(Stream *s, size_t off, size_t end, double from, int index) {
    while (off + 6 <= end) {
        uint8_t h[6], eh[5];
        float ft;
        unsigned n, i;
        if (stream_read(s, off, h, 6) != 6) break;
        ft = read_le_float(h);
        n = read_le16(h + 4);
        if (index) {
            if (pb.fx_n == pb.fx_cap) {
                pb.fx_cap = pb.fx_cap ? pb.fx_cap * 2 : 4096;
                pb.fx = xrealloc(pb.fx, sizeof(FrameIx) * (size_t)pb.fx_cap);
            }
            pb.fx[pb.fx_n].t = ft;
            pb.fx[pb.fx_n].off = (uint32_t)off;
            pb.fx[pb.fx_n].n = n;
            pb.fx_n++;
        }
        off += 6;
        for (i = 0; i < n; i++) {
            uint32_t hdr;
            if (stream_read(s, off, eh, 5) != 5) return;
            hdr = read_le32(eh);
            if (ft >= from) tape_element(ft + (float)eh[4] / 4000.0f, hdr, (uint32_t)(off + 5));
            off += 5 + ((hdr >> 8) & 0x3FF);
        }
    }
}

static void tape_clear(void) {
    int s;
    for (s = 0; s < REPLAY_SLOTS; s++) {
        free(pb.slot[s].s);
        memset(&pb.slot[s], 0, sizeof(pb.slot[s]));
        pb.slot[s].ia = pb.slot[s].ib = -1;
        free(pb.lap[s]);
        pb.lap[s] = 0;
        pb.lap_n[s] = pb.lap_cap[s] = 0;
    }
    free(pb.ev);
    pb.ev = 0;
    pb.ev_n = pb.ev_cap = 0;
    pb.vsounds = pb.port_events = 0;
    free(pb.overlay);
    pb.overlay = 0;
    pb.ov_len = pb.ov_cap = 0;
    free(pb.fx);
    pb.fx = 0;
    pb.fx_n = pb.fx_cap = 0;
    pb.order_n = 0;
    memset(pb.view, 0, sizeof(pb.view));
    memset(pb.roll, 0, sizeof(pb.roll));
}

static void payload(const TapeSample *ts, uint8_t *out, size_t n) {
    if (ts->off & OVERLAY_BIT) {
        size_t o = ts->off & ~OVERLAY_BIT;
        if (o + n <= pb.ov_len) memcpy(out, pb.overlay + o, n);
        else memset(out, 0, n);
    } else if (stream_read(pb.src, ts->off, out, n) != n) {
        memset(out, 0, n);
    }
}

static void decode_at(SlotTape *st, int i, Sample *out) {
    uint8_t b[SAMPLE_BYTES];
    payload(&st->s[i], b, SAMPLE_BYTES);
    unpack_sample(b, st->s[i].hdr, st->s[i].t, out);
    /* A recording of the port up to its version 0.8.1 has the safety car's velocity from its last two places: just set
       elsewhere, at rest, it was recorded at the field's end, a speed no car has. The way to its next sample starts
       from rest. */
    if (fabsf(out->vel[0]) >= SAMPLE_SPEED_END || fabsf(out->vel[2]) >= SAMPLE_SPEED_END) v3_set(out->vel, 0, 0, 0);
}

/* The pair of samples around t (6.4): from the last pair, back then forward at most 64 steps, else a search. */
static int bracket(SlotTape *st, double t) {
    int i = st->hint, k;
    if (st->n == 0) return -1;
    if (i < 0 || i >= st->n) i = 0;
    for (k = 0; k < 64 && i > 0 && st->s[i].t > t; k++) i--;
    for (k = 0; k < 64 && i + 1 < st->n && st->s[i + 1].t <= t; k++) i++;
    if ((st->s[i].t > t && i > 0) || (i + 1 < st->n && st->s[i + 1].t <= t)) {
        int lo = 0, hi = st->n - 1;
        while (lo < hi) {
            int mid = (lo + hi + 1) / 2;
            if (st->s[mid].t <= t) lo = mid;
            else hi = mid - 1;
        }
        i = lo;
    }
    st->hint = i;
    return i;
}

/* The recorder leaves 10 sampling intervals at most between two samples of a car, 2 s at the lowest fidelity. The
   port's own, up to its version 0.8.1, thinned what it had thinned already, against a straight way: up to 12 s between
   two samples of a car that drove on. Such a pair is joined as it was thinned. */
#define THINNED_LONGEST 2.5f

static int old_pair(const SlotTape *st) {
    return pb.port_events && st->b.t - st->a.t > THINNED_LONGEST;
}

static void update_views(void) {
    int s, k;
    float dt = (float)(pb.t - pb.view_t);
    for (s = 0; s < REPLAY_SLOTS; s++) {
        SlotTape *st = &pb.slot[s];
        ReplayView *v = &pb.view[s];
        Sample m;
        int i, j;
        if (st->n == 0) {
            v->ok = 0;
            continue;
        }
        i = bracket(st, pb.t);
        j = i + 1 < st->n ? i + 1 : i;
        if (st->ia != i) {
            if (st->ib == i) st->a = st->b;
            else decode_at(st, i, &st->a);
            st->ia = i;
        }
        if (st->ib != j) {
            if (j == i) st->b = st->a;
            else decode_at(st, j, &st->b);
            st->ib = j;
        }
        if (j == i || pb.t < st->a.t) m = st->a;
        else interp_sample(&st->a, &st->b, (float)pb.t, old_pair(st), &m);
        v->ok = 1;
        memcpy(v->pos, m.pos, sizeof(v->pos));
        memcpy(v->rot, m.rot, sizeof(v->rot));
        memcpy(v->vel, m.vel, sizeof(v->vel));
        memcpy(v->susp, m.susp, sizeof(v->susp));
        memcpy(v->wheel, m.wheel, sizeof(v->wheel));
        for (k = 0; k < 4; k++) {
            pb.roll[s][k] = fmodf(pb.roll[s][k] + m.wheel[k] * dt, 6.2831853f);
            v->roll[k] = pb.roll[s][k];
        }
        v->engine = m.engine;
        v->gear = m.gear;
        v->throttle = m.throttle;
        v->brake = m.brake ? 1.0f : 0.0f;
        v->steer = m.steer;
        v->lock = g.lock[s];
        v->headlights = m.headlights;
        v->in_pits = m.in_pits;
        v->parts = m.parts;
        v->driver = m.driver;
    }
    pb.view_t = pb.t;
}

static void refresh(int force) {
    long k = (long)floor(pb.t * 40.0);
    /* The game poses the cars' state again only when the 40 Hz step index changes (6.4), but what it draws of a
       replayed car is interpolated at the replay's time at every frame (control type 3): the views follow every change
       of the time. */
    if (force || k != pb.step40 || pb.t != pb.view_t) {
        pb.step40 = k;
        update_views();
    }
}

int replay_playing(void) {
    return pb.kind != 0;
}

int replay_file_active(void) {
    return pb.kind == 2;
}

/* The manager's speeds; a file's are the studio's (the same keys give the same speeds). */
void replay_command(int cmd) {
    static const int k_studio[7] = {STUDIO_RR4, STUDIO_BACK, STUDIO_SLOW_BACK, STUDIO_PAUSE, STUDIO_SLOW_FWD, STUDIO_PLAY, STUDIO_FF4};
    if (cmd < REPLAY_FAST_REWIND || cmd > REPLAY_FAST_FORWARD) return;
    if (pb.kind == 2) studio_set_speed(k_studio[cmd]);
    else pb.cmd = cmd;
}

int replay_current_command(void) {
    if (pb.kind == 2) {
        switch (studio_speed()) {
        case STUDIO_RR8:
        case STUDIO_RR4: return REPLAY_FAST_REWIND;
        case STUDIO_BACK: return REPLAY_REWIND;
        case STUDIO_SLOW_BACK: return REPLAY_SLOW_REWIND;
        case STUDIO_SLOW_FWD: return REPLAY_SLOW;
        case STUDIO_PLAY:
        case STUDIO_FRAME: return REPLAY_PLAY;
        case STUDIO_FF4:
        case STUDIO_FF8: return REPLAY_FAST_FORWARD;
        default: return REPLAY_PAUSE;
        }
    }
    return pb.cmd;
}

double replay_time(void) {
    return pb.t;
}

void replay_range(double *start, double *end) {
    if (start) *start = pb.t0;
    if (end) *end = pb.t1;
}

void replay_seek(double t) {
    if (!pb.kind) return;
    if (t < pb.t0) t = pb.t0;
    if (t > pb.t1) t = pb.t1;
    pb.t = t;
    pb.view_t = t;
    pb.cmd = REPLAY_PAUSE;
    refresh(1);
}

/* The studio placed its time: the replay jumps to that time as it is until the next frame maps it. */
int replay_studio_seek(double t) {
    if (pb.kind != 2 || !studio_seek(t)) return 0;
    pb.t = t;
    pb.view_t = t;
    refresh(1);
    return 1;
}

void replay_studio_camera(const StudioCamera *cam) {
    if (cam) pb.cam = *cam;
}

int replay_view(int slot, ReplayView *out) {
    if (!pb.kind || slot < 0 || slot >= REPLAY_SLOTS || !pb.view[slot].ok) return 0;
    *out = pb.view[slot];
    return 1;
}

float replay_letterbox(void) {
    return pb.kind == 1 ? pb.lb : 0;
}

float replay_progress(void) {
    if (pb.kind != 1 || pb.length <= 0) return 0;
    return 1.0f - (float)((pb.t1 - pb.t) / pb.length);
}

/* The replay's place of a car (the standings of class 3, sub-type 5): 1.. , 0 none. */
int replay_place(int slot) {
    int i;
    for (i = 0; i < pb.order_n; i++) {
        if (pb.order[i] == slot) return i + 1;
    }
    return 0;
}

/* The timing texts of a car at the replay time: the line being driven to (1, 2, 0; -1 none), the lap (1..; -1 none),
   the time into the sector and the sector's time, the time into the lap and the lap's time (-1 none). */
void replay_lap_info(int slot, int *sector, int *lap, float *sec_t, float *sec_ref, float *lap_t, float *lap_ref) {
    double now = pb.t;
    const LapRec *r;
    int n, lo = 0, hi, i, last, k;
    float d = -1.0f;
    *sector = *lap = -1;
    *sec_t = *sec_ref = *lap_t = *lap_ref = -1.0f;
    if (slot < 0 || slot >= REPLAY_SLOTS) return;
    n = pb.lap_n[slot];
    r = pb.lap[slot];
    hi = n;
    while (lo < hi) {
        int mid = (lo + hi) >> 1;
        if (now >= r[mid].at) lo = mid + 1;
        else hi = mid;
    }
    if (lo >= n) return;
    i = lo;
    {
        int code = r[i].code, line = code >> 14, lp = code & 0x3FFF;
        if (line == 1) {
            if (r[i].into > 0) d = r[i].into;
        } else if (r[i].into > 0 && i - 1 >= 0 && (r[i - 1].code & 0x3FFF) == lp && line == ((r[i - 1].code >> 14) + 1) % 3) {
            d = r[i].into - r[i - 1].into;
        }
        if (d > 0 && r[i].at - d - 1.0f < now) {
            *sector = line;
            *sec_ref = d;
            *sec_t = (float)(now - (r[i].at - d));
            if (*sec_t < 0) *sec_t = 0;
        }
        if (r[i].at - r[i].into - 1.0f < now) *lap = lp + 1;
    }
    last = i + 3 < n - 1 ? i + 3 : n - 1;
    for (k = i; k <= last; k++) {
        if (!(r[k].code & 0xC000)) break;
    }
    if (k < n && !(r[k].code & 0xC000) && r[k].into > 0) {
        float start = r[k].at - r[k].into;
        if (start - 1.0f < now) {
            *lap_ref = r[k].into;
            *lap_t = now - start >= 0 ? (float)(now - start) : 0.0f;
        }
    }
}

/* The kind given to the event function, and the payload in the port's form. */
static int event_kind(uint32_t hdr) {
    int sub = (int)((hdr >> 18) & 63), cls = (int)(hdr >> 29);
    if (cls == CLASS_VEHICLE) return REPLAY_EV_VEHICLE + sub;
    if (cls == 2) return REPLAY_EV_CONTACT;
    return cls == CLASS_PORT ? sub : REPLAY_EV_OBJECT + sub;
}

static void give(const TapeSample *e, ReplayEventFn fn) {
    uint8_t b[ELEM_DATA + 32];
    int size = (int)((e->hdr >> 8) & 0x3FF), cls = (int)(e->hdr >> 29), sub = (int)((e->hdr >> 18) & 63), k;
    int slot = (int)(e->hdr & 0xFF);
    if (size > ELEM_DATA) size = ELEM_DATA;
    payload(e, b, (size_t)size);
    pb.ev_t = e->t;
    if (cls == 3 && sub == 5) {
        /* The standings: three values, then the cars' slots in order. */
        pb.order_n = size > 12 ? size - 12 : 0;
        if (pb.order_n > REPLAY_SLOTS) pb.order_n = REPLAY_SLOTS;
        memcpy(pb.order, b + 12, (size_t)pb.order_n);
        return;
    }
    if (cls == CLASS_VEHICLE && sub == 9 && size >= 12) {
        /* A wall skid: position, normal, amount (the skid's inputs). */
        float w[7];
        unpack_pos(b, w);
        for (k = 0; k < 3; k++) w[3 + k] = (float)(int8_t)b[8 + k] * 0.0078740157f;
        w[6] = (float)b[11] * 0.0039215689f;
        fn(slot, REPLAY_EV_WALLSKID, w, (int)sizeof(w));
        return;
    }
    if (cls == CLASS_VEHICLE && sub == 7 && size >= 10) {
        /* Sparks: a point of the car (x 2, 1.5, 3.5 at 1/127), a direction (1/127), an intensity. */
        float s[7];
        s[0] = (float)(int8_t)b[0] * 0.0078740157f * 2.0f;
        s[1] = (float)(int8_t)b[1] * 0.0078740157f * 1.5f;
        s[2] = (float)(int8_t)b[2] * 0.0078740157f * 3.5f;
        for (k = 0; k < 3; k++) s[3 + k] = (float)(int8_t)b[3 + k] * 0.0078740157f;
        s[6] = read_le_float(b + 6);
        fn(slot, REPLAY_EV_SPARKS, s, (int)sizeof(s));
        return;
    }
    if (cls == CLASS_VEHICLE && (sub == 4 || sub == 5)) {
        /* The weather's state (14 bytes) and the clouds' maps (two names), as written. */
        fn(slot, sub == 4 ? REPLAY_EV_WEATHER : REPLAY_EV_SKY, b, size);
        return;
    }
    if ((cls == CLASS_VEHICLE && sub == 6) || (cls == 2 && sub == 1)) {
        /* A lightning's value or a thunder's volume: one byte / 255. */
        float v = size >= 1 ? (float)b[0] * 0.0039215689f : 0.0f;
        fn(slot, cls == 2 ? REPLAY_EV_THUNDER : REPLAY_EV_LIGHTNING, &v, (int)sizeof(v));
        return;
    }
    if (cls == 5 && sub <= 1) {
        /* A repair (the game's repair with the full flag): no amount in the message (0 here), the flag. */
        uint8_t r[sizeof(float) + sizeof(int)];
        float amount = 0;
        int full = sub == 1;
        memcpy(r, &amount, sizeof(amount));
        memcpy(r + sizeof(float), &full, sizeof(full));
        fn(slot, REPLAY_EV_REPAIR, r, (int)sizeof(r));
        return;
    }
    if (cls == 2 && sub == 0 && size >= 3) {
        /* A vehicle's sound: the sound, its kind, its volume (1/31), its pitch, the other party (a car's slot, or
           105..115 an object, the track...). */
        float c[5];
        unsigned w = read_le16(b);
        c[0] = (float)b[2];
        c[1] = (float)(w >> 14);
        c[2] = (float)((w >> 9) & 31) * 0.032258064f;
        c[3] = (float)(w & 511) * 0.0073385518f + 0.25f;
        c[4] = size >= 4 ? (float)b[3] : -1.0f;
        fn(slot, REPLAY_EV_CONTACT, c, (int)sizeof(c));
        return;
    }
    fn(slot, event_kind(e->hdr), b, size);
}

int replay_port_event(int kind, void *out, int cap) {
    uint8_t b[ELEM_DATA + 32];
    int i;
    for (i = 0; i < pb.ev_n; i++) {
        const TapeSample *e = &pb.ev[i];
        int size = (int)((e->hdr >> 8) & 0x3FF);
        if ((int)(e->hdr >> 29) != CLASS_PORT || (int)((e->hdr >> 18) & 63) != kind) continue;
        if (size > ELEM_DATA) size = ELEM_DATA;
        payload(e, b, (size_t)size);
        if (out && cap > 0) memcpy(out, b, (size_t)(size < cap ? size : cap));
        return size;
    }
    return -1;
}

static void dispatch(double from, double to, ReplayEventFn fn) {
    double lo = from < to ? from : to, hi = from < to ? to : from;
    int i, sent = 0;
    /* The last 1.667 s of the move only, 1023 events at most (6.4). */
    if (hi - lo > 1.667) {
        if (to > from) lo = hi - 1.667;
        else hi = lo + 1.667;
    }
    for (i = 0; i < pb.ev_n && sent < 1023; i++) {
        const TapeSample *e = &pb.ev[i];
        if (!(e->t > lo && e->t <= hi)) continue;
        give(e, fn);
        sent++;
    }
}

void replay_events(double from, double to, ReplayEventFn fn) {
    int i;
    if (!pb.kind || !fn) return;
    for (i = 0; i < pb.ev_n; i++) {
        const TapeSample *e = &pb.ev[i];
        if (!(e->t > from && e->t <= to)) continue;
        give(e, fn);
    }
}

/* Test word "softrate=X" (replay_test_rate): the instant replay's play at X times the real time (0 the game's x1). */
static float g_test_rate;

void replay_test_rate(float rate) {
    g_test_rate = rate > 0.0f ? rate : 0.0f;
}

void replay_step(float dt, ReplayEventFn fn) {
    static const float k_speed[7] = {-4.0f, -1.0f, -0.125f, 0.0f, 0.125f, 1.0f, 4.0f};
    double old = pb.t, t;
    if (!pb.kind) return;
    if (pb.kind == 1) {
        /* The bars: toward the target at 1/duration per second. */
        if (pb.lb < pb.lb_target) pb.lb = fminf(pb.lb_target, pb.lb + pb.lb_rate * dt);
        else if (pb.lb > pb.lb_target) pb.lb = fmaxf(pb.lb_target, pb.lb - pb.lb_rate * dt);
        if (pb.state == 2) {
            if (pb.lb <= 0.0f) pb.state = 3;
            return;
        }
        if (pb.state != 1) return;
        t = pb.t + (g_test_rate > 0.0f && pb.cmd == REPLAY_PLAY ? g_test_rate : k_speed[pb.cmd]) * dt;
        /* Instant replay: bounded, no wrap; reaching now ends it. */
        if (t < pb.t0) t = pb.t0;
        if (t >= pb.t1) {
            t = pb.t1;
            replay_instant_finish();
        }
    } else {
        /* A file: the studio's timeline, its time mapped through the clips; a jump back with Replay Wraparound gives no
           events of the frames passed over. */
        int wrap = settings_value("Replay Wraparound", 0) > 0.5f;
        double before = studio_time();
        t = studio_frame(dt, pb.t0, pb.t1, &pb.cam, wrap, 0);
        if (wrap && fabs(studio_time() - before) > 0.5 * fabs(pb.t1 - pb.t0) && pb.t1 > pb.t0) old = t;
    }
    pb.t = t;
    if (fn && t != old) dispatch(old, t, fn);
    refresh(0);
}

static void playback_reset(int kind) {
    tape_clear();
    pb.kind = kind;
    pb.state = kind == 1 ? 1 : 0;
    pb.cmd = kind == 1 ? REPLAY_PLAY : REPLAY_PAUSE;
    pb.step40 = -0x7FFFFFFF;
}

int replay_instant_start(double now, int letterbox) {
    double t0;
    int i, s;
    if (!g.on || pb.kind) return 0;
    pb.length = settings_value("Instant Replay Length", 20.0f);
    if (pb.length < 10.0f) pb.length = 10.0f;
    if (pb.length > 180.0f) pb.length = 180.0f;
    t0 = now - pb.length;
    {
        /* Not before the first sample of the recording. */
        double first = g.rec_start;
        if (first < 0) {
            for (i = g.first; i < g.next && first < 0; i++) {
                const Slice *sl = &g.ring[i % RING];
                if (sl->n) first = sl->e[0].t;
            }
        }
        if (first < 0) return 0;
        if (t0 < first) t0 = first;
    }
    if (now - t0 < 0.1) return 0;
    playback_reset(1);
    pb.src = &g.stream;
    {
        /* Written frames from a little before the start (a sample before it for each car), then the buffer. */
        int lo = 0, hi = g.fx_n;
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (g.fx[mid].t < t0 - 2.0) lo = mid + 1;
            else hi = mid;
        }
        if (lo < g.fx_n) tape_scan(&g.stream, g.fx[lo].off, g.stream.len, t0 - 2.0, 0);
    }
    for (i = g.first; i < g.next; i++) {
        const Slice *sl = &g.ring[i % RING];
        int *order = xmalloc(sizeof(int) * (size_t)(sl->n + 1)), n = 0, j, k;
        for (j = 0; j < sl->n; j++) {
            if (!sl->e[j].dead) order[n++] = j;
        }
        for (j = 1; j < n; j++) {
            int v = order[j];
            for (k = j; k > 0 && sl->e[order[k - 1]].t > sl->e[v].t; k--) order[k] = order[k - 1];
            order[k] = v;
        }
        for (j = 0; j < n; j++) {
            const Elem *e = &sl->e[order[j]];
            if (pb.ov_len + e->size > pb.ov_cap) {
                pb.ov_cap = pb.ov_cap ? pb.ov_cap * 2 : 65536;
                while (pb.ov_cap < pb.ov_len + e->size) pb.ov_cap *= 2;
                pb.overlay = xrealloc(pb.overlay, pb.ov_cap);
            }
            memcpy(pb.overlay + pb.ov_len, e->data, e->size);
            tape_element(e->t, e->hdr, (uint32_t)pb.ov_len | OVERLAY_BIT);
            pb.ov_len += e->size;
        }
        free(order);
    }
    for (s = 0; s < REPLAY_SLOTS; s++) pb.slot[s].hint = 0;
    pb.t0 = t0;
    pb.t1 = now;
    pb.t = t0;
    pb.view_t = t0;
    pb.letterbox = letterbox;
    /* The bars close in 0.75 s (letterbox allowed). */
    pb.lb = 0;
    pb.lb_target = letterbox ? 1.0f : 0.0f;
    pb.lb_rate = 1.0f / 0.75f;
    refresh(1);
    return 1;
}

void replay_instant_finish(void) {
    if (pb.kind != 1 || pb.state != 1) return;
    pb.state = 2;
    pb.lb_target = 0;
    pb.lb_rate = 1.0f / 1.125f;
    if (!pb.letterbox) pb.lb = 0;
}

int replay_instant_state(void) {
    return pb.kind == 1 ? pb.state : 0;
}

void replay_instant_close(void) {
    if (pb.kind != 1) return;
    tape_clear();
    pb.kind = 0;
    pb.state = 0;
    pb.src = 0;
}

int replay_file_open(const char *root, const char *path) {
    gzFile gz;
    Reader r;
    ReplayFileInfo info;
    char dir[PATH_CAP];
    uint8_t buf[16384];
    char sys_path[PATH_CAP];
    int n, s;
    if (pb.kind) return 0;
    job_finish();
    gz = gzopen(path_to_system(path, sys_path, sizeof(sys_path)), "rb");
    if (!gz) return 0;
    replay_dir(root, dir, sizeof(dir));
    playback_reset(2);
    if (!stream_create(&pb.file_stream, settings_value("Record To Memory", 0) > 0.5f, dir)) {
        gzclose(gz);
        pb.kind = 0;
        return 0;
    }
    /* "Prepping Replay": the whole file, decompressed, into the working stream. */
    while ((n = gzread(gz, buf, sizeof(buf))) > 0) stream_write(&pb.file_stream, buf, (size_t)n);
    gzclose(gz);
    pb.src = &pb.file_stream;
    memset(&r, 0, sizeof(r));
    r.s = &pb.file_stream;
    head_free(&pb.h);
    if (!read_header(&r, &info, &pb.h, 1)) {
        replay_file_close();
        return 0;
    }
    str_copy(pb.path, sizeof(pb.path), path);
    tape_scan(&pb.file_stream, r.off, pb.file_stream.len, -1.0e30, 1);
    for (s = 0; s < REPLAY_SLOTS; s++) pb.slot[s].hint = 0;
    if (info.start < -1.0e29f) {
        /* An older file: the range from the first frame. */
        info.start = pb.fx_n ? pb.fx[0].t : 0;
        info.end += info.start;
    }
    pb.t0 = info.start;
    pb.t1 = info.end;
    if (!(pb.t1 > pb.t0)) {
        /* No usable range in the header: the samples' own. */
        double lo = 1e30, hi = -1e30;
        for (s = 0; s < REPLAY_SLOTS; s++) {
            if (!pb.slot[s].n) continue;
            if (pb.slot[s].s[0].t < lo) lo = pb.slot[s].s[0].t;
            if (pb.slot[s].s[pb.slot[s].n - 1].t > hi) hi = pb.slot[s].s[pb.slot[s].n - 1].t;
        }
        pb.t0 = lo < hi ? lo : 0;
        pb.t1 = lo < hi ? hi : 0;
    }
    /* The studio plays the file (state 1), paused at its start. */
    studio_set_active(1);
    studio_set_edited(0);
    pb.t = pb.t0;
    pb.view_t = pb.t0;
    refresh(1);
    return 1;
}

/* Save and Save As: the file rewritten from the working stream with the studio's block, only the frames of the clips'
   windows and the timing lines of the others; gzip level 9 whatever Compress Replay. */
static VcrJob *studio_job(const char *path) {
    VcrJob *j = xmalloc(sizeof(VcrJob));
    VcrWrite *w;
    float lo = 0, hi = 0;
    memset(j, 0, sizeof(*j));
    j->h = pb.h;
    j->h.ent = 0;
    j->h.studio = 0;
    if (pb.h.ent_n) {
        j->h.ent = xmalloc(sizeof(EntryRec) * (size_t)pb.h.ent_n);
        memcpy(j->h.ent, pb.h.ent, sizeof(EntryRec) * (size_t)pb.h.ent_n);
    }
    head_studio(&j->h);
    j->src = &pb.file_stream;
    j->fx = pb.fx;
    j->fx_n = pb.fx_n;
    w = &j->w[j->nw++];
    str_copy(w->path, sizeof(w->path), path);
    w->mode = 4;
    w->win = xmalloc(sizeof(float) * 2 * 1024);
    w->nwin = studio_windows(w->win, 1024, &lo, &hi);
    if (w->nwin) {
        w->a = lo;
        w->b = hi;
    } else {
        w->a = (float)pb.t0;
        w->b = (float)pb.t1;
    }
    str_copy(w->notice, sizeof(w->notice), "Saving Replay");
    return j;
}

int replay_studio_save(const char *root, const char *name, int overwrite) {
    char path[PATH_CAP];
    VcrJob *j;
    int ok;
    if (pb.kind != 2) return 0;
    if (name) {
        char dir[PATH_CAP];
        PlatStat st;
        replay_dir(root, dir, sizeof(dir));
        snprintf(path, sizeof(path), "%s%s.Vcr", dir, name);
        if (plat_stat(path, &st) == 0) {
            if (!overwrite) return -1;
            plat_remove(path);
        }
    } else {
        str_copy(path, sizeof(path), pb.path);
        plat_remove(path);
    }
    j = studio_job(path);
    job_run(j);
    ok = j->note[0] != 0;
    str_copy(g.last_save, sizeof(g.last_save), j->note);
    job_free(j);
    if (ok) {
        str_copy(pb.path, sizeof(pb.path), path);
        studio_set_edited(0);
    }
    return ok;
}

const char *replay_loaded_path(void) {
    return pb.kind == 2 ? pb.path : "";
}

/* The upgrade code of the file's last entry of a slot (as the texts read it). */
int replay_upgrade_code(int slot, unsigned char code[8]) {
    int i;
    for (i = pb.h.ent_n - 1; pb.kind == 2 && i >= 0; i--) {
        if (pb.h.ent[i].slot == slot) {
            memcpy(code, pb.h.ent[i].e.upgrade, 8);
            return 1;
        }
    }
    return 0;
}

void replay_file_close(void) {
    if (pb.kind != 2) return;
    if (studio_active() && studio_clip_count() > 0 && pb.path[0]) {
        /* The replay left: its file is written again with its timeline ("Saving Replay"). */
        VcrJob *j;
        plat_remove(pb.path);
        if (g_notice) g_notice(lang_tr("Saving Replay"));
        j = studio_job(pb.path);
        j->own = pb.file_stream;
        memset(&pb.file_stream, 0, sizeof(pb.file_stream));
        j->src = &j->own;
        j->fx = pb.fx;
        j->own_fx = 1;
        pb.fx = 0;
        pb.fx_n = pb.fx_cap = 0;
        job_start(j);
    }
    tape_clear();
    stream_free(&pb.file_stream);
    head_free(&pb.h);
    studio_set_active(0);
    studio_clear();
    pb.kind = 0;
    pb.src = 0;
}

/* Bytes the playback holds (instant replay or a file): the cars' samples, the events, the laps, the frames' index, the
   studio's overlay, the stream (its memory copy, or the file's buffer and the read cache). */
static size_t playback_held(void) {
    size_t held = 0;
    int s;
    if (!pb.kind) return 0;
    for (s = 0; s < REPLAY_SLOTS; s++) held += sizeof(TapeSample) * (size_t)pb.slot[s].cap + sizeof(LapRec) * (size_t)pb.lap_cap[s];
    held += sizeof(TapeSample) * (size_t)pb.ev_cap + sizeof(FrameIx) * (size_t)pb.fx_cap + pb.ov_cap;
    if (pb.file_stream.open) {
        held += pb.file_stream.mem ? pb.file_stream.cap : 65536u;
        if (pb.file_stream.cache) held += CACHE_BYTES;
    }
    return held;
}

void replay_prof_line(char *out, size_t cap, int frames) {
    uint64_t now = thread_now_us();
    job_reap();
    double sec = g_prof.t0 && now > g_prof.t0 ? (double)(now - g_prof.t0) * 1e-6 : 0.0, f = frames > 0 ? 1.0 / frames : 0.0;
    size_t n;
    if (g.on) {
        snprintf(out, cap,
                 "prof replay: recording fid %d, %d cars; %u passes (%.2f a frame), %.3f ms/frame, longest pass %.2f ms; "
                 "%.0f elements/s; %u slices written (longest %.2f ms), %.1f KiB/s to the stream (%s, %lu KiB); held %lu KiB "
                 "(index %d frames)",
                 g.fidelity, g.slots, g_prof.passes, (double)g_prof.passes * f, (double)g_prof.pass_us / 1000.0 * f,
                 (double)g_prof.pass_max / 1000.0, sec > 0 ? (double)g_prof.elems / sec : 0.0, g_prof.flushes,
                 (double)g_prof.flush_max / 1000.0, sec > 0 ? (double)g_prof.bytes / 1024.0 / sec : 0.0,
                 g.stream.mem ? "in memory" : g.stream.spilled ? "on disk past ~Replay Memory Limit" : "on disk", (unsigned long)(g.stream.len >> 10),
                 (unsigned long)(recorder_held() >> 10), g.fx_n);
    } else {
        snprintf(out, cap, "prof replay: not recording; held %lu KiB", (unsigned long)(recorder_held() >> 10));
    }
    n = strlen(out);
    if (pb.kind)
        snprintf(out + n, cap > n ? cap - n : 0, "; playback %s, held %lu KiB", pb.kind == 1 ? "instant" : "file",
                 (unsigned long)(playback_held() >> 10));
    {
        /* The working streams' buffers (setvbuf, 64 KiB) are blocks of the large space the C library gives back itself
           at fclose (plat_vita.c): their count, and whether the heap's own figures still hold together (a block of the
           space freed by newlib's free put a piece of gigabytes in its lists: free > top). */
        PlatHeap mi;
        PlatLarge lg;
        int ok = plat_heap_info(&mi);
        plat_large_info(&lg);
        n = strlen(out);
        if (ok)
            snprintf(out + n, cap > n ? cap - n : 0, "; C library gave back %u large blocks, heap figures %s (in use %lu, free %lu, top %lu KiB)",
                     lg.libc_frees, mi.free_bytes <= mi.top && mi.in_use <= mi.top ? "hold" : "BROKEN",
                     (unsigned long)(mi.in_use >> 10), (unsigned long)(mi.free_bytes >> 10), (unsigned long)(mi.top >> 10));
    }
    memset(&g_prof, 0, sizeof(g_prof));
    g_prof.t0 = now;
}
