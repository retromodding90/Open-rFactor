/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */

/*
 * The scene cache (docs/PORTING.md "The scene cache"; port choice of 16 December 2026).
 *
 * The PC's graphics keep a copy of every buffer's bytes, to fill it again on a device made again after a loss (gfx.h
 * gfx_buf_copy; the game's engine keeps its geometry for a Reset the same way). A very large track's static geometry
 * was then held twice, on the card and in the process. At the end of the scene's upload (track.c upload_scene), the
 * bytes of its static buffers (the chunks, the lots with buffers of their own, the shadow casters: scene_cache_add, in
 * their upload's order) go to one file under plat_cache_dir()/scenes, each with its size and hash; the file is read
 * back and checked, then held open (fs_open_held: nothing else may write, rename or delete it while the track is
 * loaded), and the graphics let go of their copies (gfx_buf_drop_copy).
 *
 * After a loss (gfx_targets_epoch moves), track_device_check fills each buffer again from the file before the next
 * frame's first draw. A buffer whose bytes no longer match their hash, or cannot be read, is logged and left empty: not
 * drawn, never a fault. A file of the same identity (the build's, the scene's archives and folders, and every buffer's
 * kind, size and hash) is kept from one load to the next; any other is written again, and the folder keeps the
 * ~Scene Cache most recently written (port.h). When the file cannot be written or checked (no room, the test word
 * "scenecachefail"), or with ~Scene Cache 0, the graphics keep their copies, as the game.
 *
 * The regions seen while driving keep no copy either: they are freed and read again from their own files after a loss
 * (track_view.c view_regions_device_lost).
 *
 * The file: "ORFSCENE", the version, the count of buffers, the identity, where the bytes start (32 bytes,
 * little-endian); then per buffer its size, its hash (hash.h hash64_words) and its kind (24 bytes); then the buffers'
 * bytes one after the other.
 */

#include "track.h"
#include "glview.h"
#include "gfx.h"
#include "hat.h"
#include "mas.h"
#include "matreg.h"
#include "omni.h"
#include "shaders.h"
#include "shadows.h"
#include "sky.h"
#include "texanim.h"

#include "build_id.h"
#include "byteorder.h"
#include "common.h"
#include "fsutil.h"
#include "gmt.h"
#include "hash.h"
#include "plat.h"
#include "port.h"
#include "track_internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SC_VERSION 1u
#define SC_HEAD 32u /* magic, version, count, identity, start of the bytes */
#define SC_REC 24u  /* a buffer's size, hash and kind */
#define SC_PIECE (4u << 20) /* written by pieces of 4 MiB at most (fsutil's fs_pread reads by such pieces too) */

typedef struct SceneRec {
    unsigned buf;
    int kind;                 /* GFX_VERTICES or GFX_INDICES */
    uint64_t bytes, hash, at; /* its size, its bytes' hash, its place in the file */
} SceneRec;

static struct {
    SceneRec *rec;
    int n, cap;
    int file;        /* the file held (fs_open_held), 0 none */
    int on;          /* the graphics' copies let go of: the buffers filled from the file after a loss */
    unsigned epoch;  /* gfx_targets_epoch() when the scene's buffers were last whole */
    uint64_t largest; /* the largest buffer's size: the reads' room */
    int test_fail, test_damage;
} g_sc;

void track_test_scene_cache(int fail, int damage) {
    g_sc.test_fail = fail;
    g_sc.test_damage = damage;
}

void scene_cache_add(unsigned buf, int kind) {
    SceneRec *r;
    if (!buf || !LIST_ROOM(g_sc.rec, g_sc.cap, g_sc.n + 1)) return;
    r = &g_sc.rec[g_sc.n++];
    memset(r, 0, sizeof(*r));
    r->buf = buf;
    r->kind = kind;
}

/* ---- the file ---- */

/* The scene's identity: the build's (its sources), the scene's name, its archives (each one's path, size and dates as
   the scene's window read them) and folders, then every buffer's kind, size and hash. */
static uint64_t scene_identity(void) {
    uint64_t h = fnv1a64(FNV1A64_START, RFV_PORT_ID, strlen(RFV_PORT_ID));
    int k;
    h = fnv1a64(h, g_gdb_name, strlen(g_gdb_name));
    h = fnv1a64(h, g_files.base, strlen(g_files.base));
    for (k = 0; k < g_files.mas_count; k++) {
        const MasIndex *m = &g_files.mas[k];
        h = fnv1a64(h, m->path, strlen(m->path));
        h = fnv1a64(h, &m->ident, sizeof(m->ident));
    }
    for (k = 0; k < g_files.dir_count; k++) h = fnv1a64(h, g_files.dirs[k].path, strlen(g_files.dirs[k].path));
    for (k = 0; k < g_sc.n; k++) {
        const SceneRec *r = &g_sc.rec[k];
        h = fnv1a64(h, &r->kind, sizeof(r->kind));
        h = fnv1a64(h, &r->bytes, sizeof(r->bytes));
        h = fnv1a64(h, &r->hash, sizeof(r->hash));
    }
    return h;
}

/* The file's name: one per scene (its folder and GDB name), its identity inside. */
static void scene_path(char *out, size_t cap, const char *ext) {
    uint64_t h = fnv1a64(FNV1A64_START, g_files.base, strlen(g_files.base));
    h = fnv1a64(h, g_gdb_name, strlen(g_gdb_name));
    snprintf(out, cap, "%s/scenes/%016llx%s", plat_cache_dir(), (unsigned long long)h, ext);
}

static int scene_write_bytes(int fd, const void *data, uint64_t bytes) {
    const uint8_t *p = data;
    while (bytes > 0) {
        size_t n = bytes > SC_PIECE ? SC_PIECE : (size_t)bytes;
        if (plat_write(fd, p, n) != (int)n) return 0;
        p += n;
        bytes -= n;
    }
    return 1;
}

/* The head and the table of the buffers, as the file holds them. */
static uint8_t *file_head(uint64_t identity, size_t *size) {
    size_t n = SC_HEAD + (size_t)g_sc.n * SC_REC;
    uint8_t *h = calloc(n, 1);
    int k;
    if (!h) return 0;
    memcpy(h, "ORFSCENE", 8);
    write_le32(h + 8, SC_VERSION);
    write_le32(h + 12, (uint32_t)g_sc.n);
    write_le64(h + 16, identity);
    write_le64(h + 24, n);
    for (k = 0; k < g_sc.n; k++) {
        uint8_t *r = h + SC_HEAD + (size_t)k * SC_REC;
        write_le64(r, g_sc.rec[k].bytes);
        write_le64(r + 8, g_sc.rec[k].hash);
        write_le32(r + 16, (uint32_t)g_sc.rec[k].kind);
    }
    *size = n;
    return h;
}

/* The file at path written whole: the head, then each buffer's bytes from the graphics' copy. */
static int file_write(const char *path, const uint8_t *head, size_t head_size) {
    int fd, k, ok;
    if (g_sc.test_fail) return 0;
    fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd < 0) return 0;
    ok = scene_write_bytes(fd, head, head_size);
    for (k = 0; ok && k < g_sc.n; k++) {
        const void *copy = gfx_buf_copy(g_sc.rec[k].buf);
        ok = copy && gfx_buf_copy_bytes(g_sc.rec[k].buf) == g_sc.rec[k].bytes &&
             scene_write_bytes(fd, copy, g_sc.rec[k].bytes);
    }
    return plat_close(fd) == 0 && ok;
}

/* The file read back and checked against the scene: the same head and table, then every buffer's bytes of the same
   hash. file: fsutil's handle (fs_open); room: the largest buffer's size. */
static int file_check(int file, const uint8_t *head, size_t head_size, uint8_t *room) {
    uint8_t *got = malloc(head_size);
    int k, ok = got && fs_pread(file, got, head_size, 0) && memcmp(got, head, head_size) == 0;
    free(got);
    for (k = 0; ok && k < g_sc.n; k++) {
        const SceneRec *r = &g_sc.rec[k];
        ok = fs_pread(file, room, (size_t)r->bytes, r->at) && hash64_words(room, (size_t)r->bytes) == r->hash;
    }
    return ok;
}

/* ---- the end of the scene's upload ---- */

/* Each buffer's size and hash from the graphics' copy, and its place in the file; 0 when the graphics keep no copy of
   one (the Vita's keep none: no cache there). */
static int scene_sizes(void) {
    uint64_t at = SC_HEAD + (uint64_t)g_sc.n * SC_REC;
    int k;
    g_sc.largest = 0;
    for (k = 0; k < g_sc.n; k++) {
        SceneRec *r = &g_sc.rec[k];
        const void *copy = gfx_buf_copy(r->buf);
        size_t bytes = gfx_buf_copy_bytes(r->buf);
        if (!copy) return 0;
        r->bytes = bytes;
        r->hash = hash64_words(copy, bytes);
        r->at = at;
        at += bytes;
        if (bytes > g_sc.largest) g_sc.largest = bytes;
    }
    return 1;
}

typedef struct SceneFile {
    char name[256];
    uint64_t when;
} SceneFile;

static int newest_first(const void *a, const void *b) {
    uint64_t x = ((const SceneFile *)a)->when, y = ((const SceneFile *)b)->when;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* The scenes' files beyond the `keep` most recently written removed, so that the cache does not grow with every track
   driven (one held open by this session is refused by the system and stays). */
static void scenes_prune(int keep) {
    char dir[PATH_CAP], path[PATH_CAP];
    const char *names, *name;
    const unsigned char *is_dir;
    const FsStamp *stamps;
    SceneFile *f = 0;
    int n = 0, cap = 0, k, count;
    snprintf(dir, sizeof(dir), "%s/scenes", plat_cache_dir());
    count = fs_listing_stamps(dir, &names, &is_dir, &stamps);
    for (k = 0, name = names; k < count; k++, name += strlen(name) + 1) {
        if (is_dir[k] || !str_has_ext(name, ".bin") || !LIST_ROOM(f, cap, n + 1)) continue;
        str_copy(f[n].name, sizeof(f[n].name), name);
        f[n++].when = stamps ? stamps[k].mtime : 0;
    }
    if (n > keep) {
        qsort(f, (size_t)n, sizeof(*f), newest_first);
        for (k = keep; k < n; k++) {
            snprintf(path, sizeof(path), "%s/%s", dir, f[k].name);
            plat_remove(path);
        }
    }
    free(f);
}

/* The file of the scene's identity, kept or written (then renamed over the old one), checked, then held. Returns
   what was done ("kept", "written"), 0 when it could not be had (why says why). */
static const char *scene_file(const char **why) {
    char path[PATH_CAP], fresh[PATH_CAP], dir[PATH_CAP];
    size_t head_size = 0;
    uint8_t *head = file_head(scene_identity(), &head_size), *room = malloc((size_t)g_sc.largest + 1);
    const char *done = 0;
    int file;
    *why = "no memory";
    scene_path(path, sizeof(path), ".bin");
    scene_path(fresh, sizeof(fresh), ".new");
    if (head && room) {
        /* the test word "scenecachefail": a file already there is not looked at, and the new one is refused */
        file = g_sc.test_fail ? 0 : fs_open(path);
        if (file > 0) {
            if (file_check(file, head, head_size, room)) done = "kept";
            fs_close(file);
        }
        if (!done) {
            snprintf(dir, sizeof(dir), "%s/scenes", plat_cache_dir());
            make_dirs(dir);
            *why = "it could not be written";
            if (file_write(fresh, head, head_size) && (file = fs_open(fresh)) > 0) {
                int ok = file_check(file, head, head_size, room);
                fs_close(file);
                *why = "it did not read back as written";
                plat_remove(path);
                if (ok && plat_rename(fresh, path) == 0) done = "written";
            }
            if (!done) plat_remove(fresh);
            else scenes_prune((int)port_value(PORT_SCENE_CACHE));
        }
        if (done && (g_sc.file = fs_open_held(path)) <= 0) {
            *why = "it could not be held open";
            done = 0;
        }
    }
    free(head);
    free(room);
    return done;
}

void scene_cache_end(void) {
    uint64_t t0 = thread_now_us(), total = 0;
    const char *done = 0, *why = "";
    char line[320];
    int k;
    g_sc.epoch = gfx_targets_epoch();
    if (!g_sc.n || port_value(PORT_SCENE_CACHE) < 1.0f || !scene_sizes()) {
        /* no buffer, the choice off, or graphics that keep no copy: nothing to cache */
        g_sc.n = 0;
        return;
    }
    for (k = 0; k < g_sc.n; k++) total += g_sc.rec[k].bytes;
    done = scene_file(&why);
    if (done) {
        for (k = 0; k < g_sc.n; k++) gfx_buf_drop_copy(g_sc.rec[k].buf);
        g_sc.on = 1;
        snprintf(line, sizeof(line),
                 "scene cache: %d buffers (%.1f MiB) %s and checked in %.0f ms; the graphics let go of their copies "
                 "(filled again from the file after a lost device)",
                 g_sc.n, (double)total / 1048576.0, done, (double)(thread_now_us() - t0) / 1000.0);
    } else {
        snprintf(line, sizeof(line),
                 "scene cache: none for %d buffers (%.1f MiB): %s (%.0f ms); the graphics keep their copies", g_sc.n,
                 (double)total / 1048576.0, why, (double)(thread_now_us() - t0) / 1000.0);
    }
    glview_log(line);
}

/* ---- after a lost device ---- */

/* The scene's buffers filled again from the file; one whose bytes cannot be read or no longer match their hash is left
   empty (not drawn). Test word "scenecachedamage": one buffer in four read back with one byte changed (the vertices of
   every other piece: the others drawn as before). */
static void scene_refill(void) {
    uint64_t t0 = thread_now_us(), bytes = 0;
    uint8_t *room = malloc((size_t)g_sc.largest + 1);
    int k, filled = 0, damaged = 0;
    char line[240];
    for (k = 0; k < g_sc.n; k++) {
        const SceneRec *r = &g_sc.rec[k];
        int ok = room && fs_pread(g_sc.file, room, (size_t)r->bytes, r->at);
        if (ok && g_sc.test_damage && (k & 3) == 0 && r->bytes) room[r->bytes / 2] ^= 0x5A;
        if (!ok || hash64_words(room, (size_t)r->bytes) != r->hash ||
            !gfx_buf_data(r->buf, r->kind, (size_t)r->bytes, room, 0, "the scene cache")) {
            damaged++;
            continue;
        }
        filled++;
        bytes += r->bytes;
    }
    free(room);
    snprintf(line, sizeof(line),
             "scene cache: %d buffers (%.1f MiB) filled again after the lost device in %.0f ms; %d damaged or unread, "
             "left empty (not drawn)",
             filled, (double)bytes / 1048576.0, (double)(thread_now_us() - t0) / 1000.0, damaged);
    glview_log(line);
}

void track_device_check(void) {
    unsigned epoch = gfx_targets_epoch();
    if (epoch == g_sc.epoch) return;
    g_sc.epoch = epoch;
    view_regions_device_lost();
    if (g_sc.on) scene_refill();
    glview_mem_log("after the lost device");
}

void scene_cache_free(void) {
    fs_close(g_sc.file);
    free(g_sc.rec);
    g_sc.rec = 0;
    g_sc.n = g_sc.cap = 0;
    g_sc.file = 0;
    g_sc.on = 0;
}
