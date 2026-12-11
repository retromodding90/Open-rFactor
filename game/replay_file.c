/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The .Vcr file (spec_replay 8, 9.4): written from the recorder's streams, and read back for the playback. */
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

/* ---------- writing the .Vcr (spec_replay 8) ---------- */

typedef struct Out {
    gzFile gz;
    FILE *f;
    int ok;
} Out;

static void out_write(Out *o, const void *data, size_t n) {
    if (!o->ok || !n) return;
    if (o->gz) {
        if (gzwrite(o->gz, data, (unsigned)n) != (int)n) o->ok = 0;
    } else if (fwrite(data, 1, n, o->f) != n) {
        o->ok = 0;
    }
}

static void out_u32(Out *o, uint32_t v) {
    uint8_t b[4];
    write_le32(b, v);
    out_write(o, b, 4);
}

static void out_f(Out *o, float v) {
    uint8_t b[4];
    write_le_float(b, v);
    out_write(o, b, 4);
}

static void out_str(Out *o, const char *s) {
    out_u32(o, (uint32_t)strlen(s));
    out_write(o, s, strlen(s));
}

static int entry_cmp(const void *a, const void *b) {
    const EntryRec *x = a, *y = b;
    if (x->slot != y->slot) return x->slot - y->slot;
    return x->start < y->start ? -1 : x->start > y->start;
}

void head_free(VcrHead *h) {
    free(h->ent);
    free(h->studio);
    h->ent = 0;
    h->studio = 0;
    h->ent_n = 0;
    h->studio_n = 0;
}

/* The studio's block into memory. */
typedef struct MemOut {
    uint8_t *p;
    size_t n, cap;
} MemOut;

static void mem_put(void *ctx, const void *data, size_t n) {
    MemOut *m = ctx;
    if (m->n + n > m->cap) {
        size_t c = m->cap ? m->cap * 2 : 256;
        while (c < m->n + n) c *= 2;
        m->p = xrealloc(m->p, c);
        m->cap = c;
    }
    memcpy(m->p + m->n, data, n);
    m->n += n;
}

void head_studio(VcrHead *h) {
    MemOut m = {0, 0, 0};
    StudioIO io = {&m, 0, mem_put};
    studio_write(&io);
    free(h->studio);
    h->studio = m.p;
    h->studio_n = m.n;
}

static int is_lap_elem(uint32_t hdr) {
    return (hdr & 0xE0000000u) == 0x60000000u && (hdr & 0xFC0000u) == 0x180000u;
}

/* Bytes of frame i in the stream. */
static size_t frame_end(const VcrJob *j, int i) {
    return i + 1 < j->fx_n ? j->fx[i + 1].off : j->src->len;
}

/* 0 the frame is left out, 1 all of it, 2 its class 3 / 6 elements only. */
static int frame_kind(const VcrWrite *w, float t) {
    int k;
    if (w->range) return t > w->a && t <= w->b;
    if (!w->nwin) return 1;
    for (k = 0; k < w->nwin; k++) {
        if (t > w->win[2 * k] && t < w->win[2 * k + 1]) return 1;
    }
    return 2;
}

/* The class 3 / 6 elements of frame i, copied to buf (header, time byte, payload), their count. */
static int lap_elems(const VcrJob *j, int i, uint8_t *buf, size_t cap, size_t *used) {
    size_t off = j->fx[i].off + 6, end = frame_end(j, i);
    int n = 0;
    uint32_t k;
    *used = 0;
    for (k = 0; k < j->fx[i].n && off + 5 <= end; k++) {
        uint8_t eh[5];
        uint32_t hdr, size;
        if (stream_read(j->src, off, eh, 5) != 5) break;
        hdr = read_le32(eh);
        size = (hdr >> 8) & 0x3FF;
        if (is_lap_elem(hdr) && *used + 5 + size <= cap) {
            if (stream_read(j->src, off, buf + *used, 5 + size) != 5 + size) break;
            *used += 5 + size;
            n++;
        }
        off += 5 + size;
    }
    return n;
}

/* The engine's line before the data (spec_replay 8.1). */
static void out_engine_line(Out *o, int mode) {
    static const char head[] = "//[[gMb1.002f (c)2007    ]] [[";
    out_write(o, head, sizeof(head) - 1);
    out_u32(o, 0x20202020u);
    out_u32(o, 0x20202020u);
    out_u32(o, 0x20202020u + (uint32_t)mode);
    out_write(o, "]]\n", 3);
}

static int write_one(VcrJob *j, VcrWrite *w) {
    Out o;
    uint32_t frames = 0, items = 0;
    int i;
    uint8_t *buf = xmalloc(65536);
    memset(&o, 0, sizeof(o));
    for (i = 0; i < j->fx_n; i++) {
        int kind = frame_kind(w, j->fx[i].t);
        if (kind == 1) {
            frames++;
            items += j->fx[i].n;
        } else if (kind == 2) {
            size_t used;
            int n = lap_elems(j, i, buf, 65536, &used);
            if (n) {
                frames++;
                items += (uint32_t)n;
            }
        }
    }
    if (!frames) {
        free(buf);
        return 0;
    }
    {
        /* The game's ANSI path (a translated TrackName) as the system's (common.h, spec_langue 3.3). */
        char sys_path[PATH_CAP];
        const char *sp = path_to_system(w->path, sys_path, sizeof(sys_path));
        if (w->mode) o.gz = gzopen(sp, "wb9");
        else o.f = fopen(sp, "wb");
    }
    if (!o.gz && !o.f) {
        free(buf);
        return 0;
    }
    o.ok = 1;
    out_engine_line(&o, w->mode);
    out_write(&o, "IRSR", 4);
    out_f(&o, 1.05f);
    out_str(&o, j->h.rfm);
    out_str(&o, j->h.season);
    out_str(&o, j->h.scn);
    out_str(&o, j->h.aiw);
    {
        uint8_t h[4];
        h[0] = (uint8_t)j->h.player_slot;
        h[1] = (uint8_t)((j->h.session & 0x7F) | (j->h.flag ? 0x80 : 0));
        write_le16(h + 2, (unsigned)(j->h.start_min & 0xFFFF));
        out_write(&o, h, 4);
    }
    out_u32(&o, (uint32_t)j->h.ent_n);
    for (i = 0; i < j->h.ent_n; i++) {
        const EntryRec *e = &j->h.ent[i];
        uint8_t b0[2];
        char fixed[32];
        size_t n = strlen(e->e.driver);
        if (n > 31) n = 31;
        b0[0] = (uint8_t)e->slot;
        b0[1] = (uint8_t)n;
        out_write(&o, b0, 2);
        out_write(&o, e->e.driver, n);
        b0[0] = 0; /* second text, empty as the game writes it */
        out_write(&o, b0, 1);
        memset(fixed, 0, sizeof(fixed));
        memcpy(fixed, e->e.veh, strnlen(e->e.veh, 31));
        out_write(&o, fixed, 32);
        memset(fixed, 0, sizeof(fixed));
        memcpy(fixed, e->e.skin, strnlen(e->e.skin, 31));
        out_write(&o, fixed, 32);
        out_write(&o, e->e.upgrade, 8);
        out_f(&o, e->start);
        out_f(&o, e->end);
    }
    out_write(&o, j->h.studio, j->h.studio_n);
    out_u32(&o, frames);
    out_u32(&o, items);
    out_f(&o, -10.0f);
    out_f(&o, w->a);
    out_f(&o, w->b);
    out_f(&o, w->b - w->a);
    for (i = 0; i < j->fx_n && o.ok; i++) {
        int kind = frame_kind(w, j->fx[i].t);
        if (kind == 1) {
            size_t off = j->fx[i].off, end = frame_end(j, i);
            while (off < end && o.ok) {
                size_t n = end - off > 65536 ? 65536 : end - off, got = stream_read(j->src, off, buf, n);
                if (!got) {
                    o.ok = 0;
                    break;
                }
                out_write(&o, buf, got);
                off += got;
            }
        } else if (kind == 2) {
            size_t used;
            int n = lap_elems(j, i, buf, 65536, &used);
            if (n) {
                uint8_t fh[6];
                write_le_float(fh, j->fx[i].t);
                write_le16(fh + 4, (unsigned)n);
                out_write(&o, fh, 6);
                out_write(&o, buf, used);
            }
        }
    }
    free(buf);
    if (o.gz) {
        if (gzclose(o.gz) != Z_OK) o.ok = 0;
    } else if (fclose(o.f) != 0) {
        o.ok = 0;
    }
    if (!o.ok) plat_remove(w->path);
    return o.ok;
}

/* Track name of the file (4.1): GDB TrackName, cut at the first comma, 127 characters at most. */
static void track_name(char *out, size_t cap) {
    uint8_t *text = 0;
    size_t size = 0;
    const char *p;
    char *dot;
    str_copy(out, cap, path_base(g.gdb));
    if ((dot = strrchr(out, '.')) != 0) *dot = 0;
    if (!read_file(g.gdb, &text, &size)) return;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    for (p = (const char *)text; *p;) {
        char line[256], *eq;
        size_t n = 0;
        while (*p && *p != '\n' && *p != '\r') {
            if (n + 1 < sizeof(line)) line[n++] = *p;
            p++;
        }
        while (*p == '\n' || *p == '\r') p++;
        line[n] = 0;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (strcasecmp(str_trim(line), "TrackName") == 0) {
            char *v = str_trim(eq + 1), *c, full[256];
            if ((c = strstr(v, "//")) != 0) *c = 0;
            v = str_trim(v);
            if (*v == '"') v++;
            if ((c = strchr(v, '"')) != 0) *c = 0;
            /* The whole name through the dictionary, then cut at the first comma (spec_langue 2.7). */
            str_copy(full, sizeof(full), lang_tr(v));
            if ((c = strchr(full, ',')) != 0) *c = 0;
            v = str_trim(full);
            if (*v) {
                str_copy(out, cap < 128 ? cap : 128, v);
            }
            break;
        }
    }
    free(text);
}

/* Numbered set (4.1): files <name><separator><digits...>.Vcr; at Number Track Replays or more the lowest number goes;
   the new file becomes <name> <highest + 1>.Vcr. */
void rotate(const char *dir, const char *name, int keep, const char *working, char *final_path, size_t cap) {
    char *all = 0, *p;
    int n, i, count = 0, lo = 0, hi = 0;
    size_t len = strlen(name);
    char lo_name[256] = "";
    if (keep < 1) keep = 1;
    n = dir_list(dir, &all);
    for (p = all, i = 0; i < n; i++, p += strlen(p) + 1) {
        int num;
        if (!str_ends_ci(p, ".vcr") || strlen(p) < len + 2 || strncasecmp(p, name, len) != 0) continue;
        if (!(p[len + 1] >= '0' && p[len + 1] <= '9')) continue;
        num = atoi(p + len + 1);
        if (count == 0 || num < lo) {
            lo = num;
            str_copy(lo_name, sizeof(lo_name), p);
        }
        if (count == 0 || num > hi) hi = num;
        count++;
    }
    free(all);
    if (count >= keep && lo_name[0]) {
        char path[PATH_CAP];
        snprintf(path, sizeof(path), "%s%s", dir, lo_name);
        plat_remove(path);
    }
    snprintf(final_path, cap, "%s%s %d.Vcr", dir, name, hi + 1);
    plat_remove(final_path);
    if (plat_rename(working, final_path) < 0) str_copy(final_path, cap, working);
}

void job_free(VcrJob *j) {
    int i;
    head_free(&j->h);
    if (j->own.open) stream_free(&j->own);
    if (j->own_fx) free(j->fx);
    for (i = 0; i < j->nw; i++) free(j->w[i].win);
    free(j);
}

static int g_keep_replays = 5;

void job_run(VcrJob *j) {
    int i;
    size_t n = 0;
    uint64_t t0 = thread_now_us();
    j->note[0] = 0;
    for (i = 0; i < j->nw; i++) {
        VcrWrite *w = &j->w[i];
        if (write_one(j, w)) {
            char final_path[PATH_CAP];
            PlatStat st;
            str_copy(final_path, sizeof(final_path), w->path);
            if (w->rotate) rotate(j->dir, w->name, g_keep_replays, w->path, final_path, sizeof(final_path));
            if (!w->range) str_copy(j->session_file, sizeof(j->session_file), final_path);
            n += (size_t)snprintf(j->note + n, sizeof(j->note) - n, "%s%s: %s (%ld bytes, %.0f ms)", n ? "; " : "", w->notice, final_path,
                                  plat_stat(final_path, &st) == 0 ? (long)st.size : -1L, (double)(thread_now_us() - t0) / 1000.0);
        }
        if (n >= sizeof(j->note)) n = sizeof(j->note) - 1;
    }
}

/* The writes in a thread of their own (~Replay Save Thread), or right here. */
static Thread g_job_thread;
static VcrJob *g_job;
static volatile int g_job_done;

static void job_thread(void *arg) {
    job_run((VcrJob *)arg);
    g_job_done = 1;
}

/* The session's replay this program wrote last (the server's REPLAYFILE, spec_multijoueur 14). */
static char g_last_file[PATH_CAP];

const char *replay_last_file(void) {
    return g_last_file;
}

void job_finish(void) {
    if (!g_job) return;
    thread_join(&g_job_thread);
    str_copy(g.last_save, sizeof(g.last_save), g_job->note);
    if (g_job->session_file[0]) str_copy(g_last_file, sizeof(g_last_file), g_job->session_file);
    job_free(g_job);
    g_job = 0;
    g_job_done = 0;
}

/* A write of the save thread that has ended: its working stream, file and memory given back (it waits for nothing). */
void job_reap(void) {
    if (g_job && g_job_done) job_finish();
}

void job_start(VcrJob *j) {
    job_finish();
    g_keep_replays = (int)settings_value("Number Track Replays", 5);
    if (port_on(PORT_REPLAY_SAVE_THREAD)) {
        g_job = j;
        g_job_done = 0;
        if (thread_create(&g_job_thread, "rfvita_vcr", job_thread, j, THREAD_CORE_ANY, 128 * 1024) == 0) return;
        g_job = 0;
    }
    job_run(j);
    str_copy(g.last_save, sizeof(g.last_save), j->note);
    if (j->session_file[0]) str_copy(g_last_file, sizeof(g_last_file), j->session_file);
    job_free(j);
}

void (*g_notice)(const char *text);

void replay_on_notice(void (*fn)(const char *text)) {
    g_notice = fn;
}

/* The recording's header: its strings, its cars, a studio block of a recording nobody edited (spec 8.2, 9.4). */
static void head_of_recording(VcrHead *h) {
    memset(h, 0, sizeof(*h));
    str_copy(h->rfm, sizeof(h->rfm), g.rfm);
    str_copy(h->season, sizeof(h->season), g.season);
    str_copy(h->scn, sizeof(h->scn), g.scn);
    str_copy(h->aiw, sizeof(h->aiw), g.aiw);
    h->player_slot = g.st.player_slot;
    h->session = g.st.session;
    h->start_min = g.st.start_minutes;
    qsort(g.ent, (size_t)g.ent_n, sizeof(EntryRec), entry_cmp);
    if (g.ent_n) {
        h->ent = xmalloc(sizeof(EntryRec) * (size_t)g.ent_n);
        memcpy(h->ent, g.ent, sizeof(EntryRec) * (size_t)g.ent_n);
        h->ent_n = g.ent_n;
    }
    {
        /* The timeline as a new one: time 0, FramesPerSecond 0, no track (the studio is not used while recording). */
        MemOut m = {0, 0, 0};
        uint8_t z[12];
        memset(z, 0, sizeof(z));
        mem_put(&m, z, sizeof(z));
        h->studio = m.p;
        h->studio_n = m.n;
    }
}

void replay_end(int is_race, int force) {
    static const char *const suffix[8] = {"ST", "S1", "S2", "S3", "S4", "SQ", "SW", "SR"};
    char name[160];
    int all = settings_value("Save All Replay Sessions", 0) > 0.5f, mode = settings_value("Compress Replay", 1) > 0.5f ? 4 : 0;
    VcrJob *j;
    if (!g.on) return;
    while (g.next > g.first) flush_oldest();
    make_dirs(g.dir);
    track_name(name, sizeof(name));
    if (all) {
        size_t n = strlen(name);
        snprintf(name + n, sizeof(name) - n, " %s", g.st.session >= 0 && g.st.session < 8 ? suffix[g.st.session] : "NA");
    }
    g.last_save[0] = 0;
    j = xmalloc(sizeof(VcrJob));
    memset(j, 0, sizeof(*j));
    head_of_recording(&j->h);
    str_copy(j->dir, sizeof(j->dir), g.dir);
    /* 1. The hotlap: from 3 s before the best lap to 1.5 s after it. */
    if (g.record_hotlaps && g.hot1 > g.hot0 && g.hot0 >= 0) {
        VcrWrite *w = &j->w[j->nw++];
        /* " HOT LAP" through the dictionary in the file's name, the notice too. */
        snprintf(w->path, sizeof(w->path), "%s%s %s.Vcr", g.dir, name, lang_tr("HOT LAP"));
        w->mode = mode;
        w->range = 1;
        w->a = g.hot0 - 3.0f;
        w->b = g.hot1 + 1.5f;
        str_copy(w->notice, sizeof(w->notice), "Saving Hotlap");
        if (g_notice) g_notice(lang_tr("Saving Hotlap"));
    }
    /* 2. The session: a race, or every session with Save All Replay Sessions, of 5 s at least; the recorded range is the
       session's clock from the first pass to the last (this+7220, this+7224). */
    if ((is_race || all || force) && g.last_clock - g.begin_clock >= 5.0 && g.record_replays && g.fx_n > 0) {
        VcrWrite *w = &j->w[j->nw++];
        snprintf(w->path, sizeof(w->path), "%s%s.Vcr", g.dir, name);
        w->mode = mode;
        w->a = (float)g.begin_clock;
        w->b = (float)g.last_clock;
        w->rotate = 1;
        str_copy(w->name, sizeof(w->name), name);
        str_copy(w->notice, sizeof(w->notice), "Saving Replay");
        if (g_notice) g_notice(lang_tr("Saving Replay"));
    }
    if (!j->nw) {
        job_free(j);
        drop_recording();
        return;
    }
    /* The job takes the working stream and the frames' index over; the recorder lets them go. */
    j->own = g.stream;
    memset(&g.stream, 0, sizeof(g.stream));
    j->src = &j->own;
    j->fx = g.fx;
    j->fx_n = g.fx_n;
    j->own_fx = 1;
    g.fx = 0;
    g.fx_n = g.fx_cap = 0;
    drop_recording();
    job_start(j);
}

int replay_debug_line(char *out, size_t cap) {
    if (g_job && g_job_done) job_finish();
    if (g.on) {
        int live = 0, i, s;
        size_t held = sizeof(Ref) * REPLAY_SLOTS * REFS + sizeof(FrameIx) * (size_t)g.fx_cap + sizeof(EntryRec) * ENTRY_CAP;
        for (i = 0; i < RING; i++) held += sizeof(Elem) * (size_t)g.ring[i].cap;
        for (i = 0; i < REPLAY_SLOTS; i++) held += g_dec[i] ? sizeof(DecCache) : 0;
        if (g.stream.mem) held += g.stream.cap;
        for (i = g.first; i < g.next; i++) {
            const Slice *sl = &g.ring[i % RING];
            for (s = 0; s < sl->n; s++) live += !sl->e[s].dead;
        }
        /* The memory the recorder holds (the ring's elements, the frames' index, the thinning's tables, the stream when in
           memory): the console's budget (spec_replay 7). */
        snprintf(out, cap, "replay: rec fid %d, %d slices, %d waiting, %d frames, %ld items, %lu bytes %s, pass %.0f us (max %.0f, %d), held %lu KiB",
                 g.fidelity, g.next - g.first, live, g.fx_n, g.items, (unsigned long)g.stream.len, g.stream.mem ? "in memory" : "on disk",
                 g.cost_n ? (double)g.cost / g.cost_n : 0.0, (double)g.cost_max, g.cost_n, (unsigned long)(held >> 10));
        g.cost = g.cost_max = 0;
        g.cost_n = 0;
        return 1;
    }
    if (g.last_save[0]) {
        str_copy(out, cap, g.last_save);
        g.last_save[0] = 0;
        return 1;
    }
    return 0;
}

/* Bytes the recorder holds: the thinning's tables (static), the ring's elements, the frames' index, the cars' entries,
   the decoded samples, the stream (its memory copy, or the 64 KiB of the file's buffer and the read cache). */
size_t recorder_held(void) {
    size_t held = sizeof(g_refs);
    int i;
    if (!g.on) return held;
    held += sizeof(FrameIx) * (size_t)g.fx_cap + sizeof(EntryRec) * ENTRY_CAP;
    for (i = 0; i < RING; i++) held += sizeof(Elem) * (size_t)g.ring[i].cap;
    for (i = 0; i < REPLAY_SLOTS; i++) held += g_dec[i] ? sizeof(DecCache) : 0;
    held += g.stream.mem ? g.stream.cap : 65536u;
    if (g.stream.cache) held += CACHE_BYTES;
    return held;
}

static void rd(Reader *r, void *out, size_t n) {
    if (r->bad) {
        memset(out, 0, n);
        return;
    }
    if (r->gz) {
        if (gzread(r->gz, out, (unsigned)n) != (int)n) r->bad = 1;
    } else if (stream_read(r->s, r->off, out, n) != n) {
        r->bad = 1;
    }
    if (r->bad) memset(out, 0, n);
    r->off += n;
}

static uint32_t rd32(Reader *r) {
    uint8_t b[4];
    rd(r, b, 4);
    return read_le32(b);
}

static float rdf(Reader *r) {
    uint8_t b[4];
    rd(r, b, 4);
    return read_le_float(b);
}

static void rd_str(Reader *r, char *out, size_t cap) {
    uint32_t n = rd32(r), i;
    if (n > 4096) {
        r->bad = 1;
        return;
    }
    for (i = 0; i < n; i++) {
        char c;
        rd(r, &c, 1);
        if (i + 1 < cap) out[i] = c;
    }
    out[n < cap ? n : cap - 1] = 0;
}

static int rd_io(void *ctx, void *out, size_t n) {
    Reader *r = ctx;
    rd(r, out, n);
    return !r->bad;
}

/* The studio's block passed over without keeping it (a file's description). */
static void skip_clip(Reader *r, int depth) {
    char name[512];
    uint32_t n, i, k;
    rd32(r);
    rd_str(r, name, sizeof(name));
    rd32(r);
    rdf(r), rdf(r), rdf(r), rdf(r);
    n = rd32(r);
    for (i = 0; i < n && !r->bad && n < 100000; i++) {
        rdf(r);
        rd_str(r, name, sizeof(name));
    }
    n = rd32(r);
    for (i = 0; i < n && !r->bad && n < 10000; i++) {
        rd_str(r, name, sizeof(name));
        k = rd32(r);
        if (k > 65536) r->bad = 1;
        while (k-- > 0 && !r->bad) rd32(r);
    }
    n = rd32(r);
    if (n > 10000 || depth > 16) r->bad = 1;
    for (i = 0; i < n && !r->bad; i++) skip_clip(r, depth + 1);
    rd32(r);
    k = rd32(r);
    if (k > (1u << 24)) r->bad = 1;
    while (k > 0 && !r->bad) {
        uint8_t b[256];
        uint32_t m = k > sizeof(b) ? (uint32_t)sizeof(b) : k;
        rd(r, b, m);
        k -= m;
    }
}

static void skip_studio(Reader *r, ReplayFileInfo *o) {
    uint32_t nt, i, k;
    rdf(r);
    rdf(r);
    nt = rd32(r);
    if (nt > 1000) r->bad = 1;
    for (i = 0; i < nt && !r->bad; i++) {
        uint32_t n;
        rd32(r);
        rd32(r);
        n = rd32(r);
        if (n > 100000) r->bad = 1;
        for (k = 0; k < n && !r->bad; k++) {
            skip_clip(r, 0);
            o->clips++;
        }
    }
}

/* The engine's line before the data (spec_replay 8.1): when the data begin with it, it is passed over. */
static void skip_engine_line(Reader *r) {
    uint8_t b[6];
    if (r->gz) {
        z_off_t at = gztell(r->gz);
        if (gzread(r->gz, b, 6) == 6 && memcmp(b, "//[[gM", 6) == 0) {
            uint8_t rest[39];
            if (gzread(r->gz, rest, 39) != 39) r->bad = 1;
            r->off += 45;
        } else {
            gzseek(r->gz, at, SEEK_SET);
        }
        return;
    }
    if (stream_read(r->s, r->off, b, 6) == 6 && memcmp(b, "//[[gM", 6) == 0) r->off += 45;
}

int read_header(Reader *r, ReplayFileInfo *o, VcrHead *keep, int studio_load) {
    char magic[4];
    float version;
    uint8_t h[4];
    uint32_t n, i;
    memset(o, 0, sizeof(*o));
    skip_engine_line(r);
    rd(r, magic, 4);
    version = rdf(r);
    /* A version other than exactly 1.05 is refused: F1 Challenge's 1.01 files too. */
    if (r->bad || memcmp(magic, "IRSR", 4) != 0 || version != 1.05f) return 0;
    rd_str(r, o->rfm, sizeof(o->rfm));
    rd_str(r, o->season, sizeof(o->season));
    rd_str(r, o->scn, sizeof(o->scn));
    rd_str(r, o->aiw, sizeof(o->aiw));
    rd(r, h, 4);
    o->player_slot = h[0];
    o->session = h[1] & 0x7F;
    o->start_min = (int16_t)read_le16(h + 2);
    if (keep) {
        memset(keep, 0, sizeof(*keep));
        str_copy(keep->rfm, sizeof(keep->rfm), o->rfm);
        str_copy(keep->season, sizeof(keep->season), o->season);
        str_copy(keep->scn, sizeof(keep->scn), o->scn);
        str_copy(keep->aiw, sizeof(keep->aiw), o->aiw);
        keep->player_slot = h[0];
        keep->session = h[1] & 0x7F;
        keep->flag = h[1] >> 7;
        keep->start_min = o->start_min;
    }
    n = rd32(r);
    if (n > 4096) return 0;
    for (i = 0; i < n && !r->bad; i++) {
        uint8_t b[2], len2;
        char name[256], skip[256], fixed[32];
        ReplayEntry e;
        float t0, t1;
        rd(r, b, 2);
        rd(r, name, b[1]);
        name[b[1]] = 0;
        rd(r, &len2, 1);
        rd(r, skip, len2);
        memset(&e, 0, sizeof(e));
        str_copy(e.driver, sizeof(e.driver), name);
        /* The 32-byte names up to their first 0: the game leaves its memory after it (spec 8.3). */
        rd(r, fixed, 32);
        memcpy(e.veh, fixed, 31);
        e.veh[31] = 0;
        rd(r, fixed, 32);
        memcpy(e.skin, fixed, 31);
        e.skin[31] = 0;
        rd(r, e.upgrade, 8);
        t0 = rdf(r);
        t1 = rdf(r);
        if (keep) {
            keep->ent = xrealloc(keep->ent, sizeof(EntryRec) * (size_t)(keep->ent_n + 1));
            keep->ent[keep->ent_n].slot = b[0];
            keep->ent[keep->ent_n].e = e;
            keep->ent[keep->ent_n].start = t0;
            keep->ent[keep->ent_n].end = t1;
            keep->ent_n++;
        }
        if (b[0] < REPLAY_SLOTS && o->entries < REPLAY_SLOTS) {
            /* One entry per slot is kept (the last: a changed driver is the latest one). */
            int k, at = o->entries;
            for (k = 0; k < o->entries; k++) {
                if (o->slot[k] == b[0]) at = k;
            }
            o->slot[at] = b[0];
            o->entry[at] = e;
            if (at == o->entries) o->entries++;
        }
    }
    if (r->bad) return 0;
    if (studio_load) {
        StudioIO io = {r, rd_io, 0};
        if (!studio_read(&io)) return 0;
        o->clips = studio_clip_count();
    } else {
        skip_studio(r, o);
    }
    if (r->bad) return 0;
    o->frames = (int)rd32(r);
    o->items = (int)rd32(r);
    {
        float mark = rdf(r);
        if (mark >= -5.0f) {
            /* An older layout: the length in its place; the start is the first frame's time. */
            o->start = -1.0e30f;
            o->end = mark;
        } else {
            o->start = rdf(r);
            o->end = rdf(r);
            rdf(r);
        }
    }
    return !r->bad;
}

int replay_file_info(const char *path, ReplayFileInfo *out) {
    Reader r;
    int ok;
    PlatStat st;
    char sys_path[PATH_CAP];
    memset(&r, 0, sizeof(r));
    r.gz = gzopen(path_to_system(path, sys_path, sizeof(sys_path)), "rb");
    if (!r.gz) return 0;
    ok = read_header(&r, out, 0, 0);
    gzclose(r.gz);
    if (ok && out->start < -1.0e29f) {
        out->start = 0;
    }
    out->bytes = plat_stat(path, &st) == 0 ? (long)st.size : 0;
    return ok;
}
