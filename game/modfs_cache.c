/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The mod archives' bytes and cache (modfs_internal.h): an archive read through the machine's own handle, and the
   cache folder where a compressed member is unpacked at its first opening, checked by its stamp at each run and
   swept of the archives no longer mounted. */
#include "modfs_internal.h"

#include <zlib.h>

/* ---- an archive's bytes through the machine's handle ---- */

int sys_pread(void *ctx, void *buf, size_t n, uint64_t at) {
    SysIo *s = ctx;
    uint8_t *p = buf;
    while (n) {
        size_t k = n > (4u << 20) ? (4u << 20) : n;
        if (plat_sys_pread(s->fd, p, k, at) != (int)k) return 0;
        p += k;
        at += k;
        n -= k;
    }
    return 1;
}

int io_open(const Arc *a, SysIo *s, ArcIo *io) {
    int64_t size;
    s->fd = plat_sys_open(a->path, PLAT_O_READ);
    if (s->fd < 0) return 0;
    size = plat_sys_seek(s->fd, 0, PLAT_SEEK_END);
    io->ctx = s;
    io->pread = sys_pread;
    io->size = size > 0 ? (uint64_t)size : 0;
    return 1;
}

/* A folder's member (ARC_DIR): its file's path where it is (the folder's walk gave its name, kept). */
int member_path(const Arc *a, int entry, char *out, size_t cap) {
    const ArcEntry *e = entry >= 0 && entry < a->list.n ? &a->list.e[entry] : 0;
    if (!e || !e->name) return 0;
    return (size_t)snprintf(out, cap, "%s/%s", a->path, e->name) < cap;
}

/* A folder's member's CRC-32, read now from its file and kept in its entry (the folder's walk gives none): an entry
   made over it (modarc.h ArcOver: the launcher's rain tyres) is read only over that very file, as over an archive's. */
void dir_crc(Arc *a, int entry) {
    char path[PATH_CAP];
    uint8_t *buf;
    uLong c = crc32(0L, Z_NULL, 0);
    uint64_t got = 0;
    int fd, n;
    if (!member_path(a, entry, path, sizeof(path)) || (fd = plat_sys_open(path, PLAT_O_READ)) < 0) return;
    buf = xmalloc(1 << 16);
    while ((n = plat_sys_read(fd, buf, 1 << 16)) > 0) {
        c = crc32(c, buf, (uInt)n);
        got += (uint64_t)n;
    }
    plat_sys_close(fd);
    free(buf);
    if (n < 0 || got != a->list.e[entry].size) return;
    a->list.e[entry].crc = (uint32_t)c;
    a->list.e[entry].has_crc = 1;
}

/* ---- the cache ---- */

uint64_t fnv64_ci(const char *s) {
    uint64_t h = 1469598103934665603ull;
    while (*s) {
        h ^= name_fs_upper((unsigned char)*s++);
        h *= 1099511628211ull;
    }
    return h;
}

void stamp_text(const Arc *a, char *out, size_t cap) {
    snprintf(out, cap, "Open-rFactor mod archive cache 1\nname=%s\nsize=%llu\nmtime=%04u-%02u-%02u %02u:%02u:%02u.%06u\n", a->name,
             (unsigned long long)a->size, a->mtime.year, a->mtime.month, a->mtime.day, a->mtime.hour, a->mtime.minute,
             a->mtime.second, a->mtime.microsecond);
}

static void sys_mkdirs(const char *path) {
    char tmp[PATH_CAP];
    char *p;
    str_copy(tmp, sizeof(tmp), path);
    for (p = strchr(tmp, '/'); p; p = strchr(p + 1, '/')) {
        *p = 0;
        if (strchr(tmp, '/')) plat_mkdir(tmp);
        *p = '/';
    }
    plat_mkdir(tmp);
}

/* The files of one of the cache's folders removed, then the folder itself when gone is set (only under the cache's
   mods folder: never a path elsewhere). Returns the bytes removed. */
uint64_t cache_wipe(const char *dir, int gone) {
    PlatDirEntry ent;
    char path[PATH_CAP];
    uint64_t bytes = 0;
    int d;
    if (!g_modfs.cache[0] || strncmp(dir, g_modfs.cache, strlen(g_modfs.cache)) != 0) return 0;
    d = plat_sys_dir_open(dir);
    if (d >= 0) {
        while (plat_sys_dir_read(d, &ent) > 0) {
            if (ent.st.is_dir) continue;
            snprintf(path, sizeof(path), "%s/%s", dir, ent.name);
            if (plat_remove(path) >= 0) bytes += ent.st.size;
        }
        plat_sys_dir_close(d);
    }
    if (gone) plat_rmdir(dir);
    return bytes;
}

int read_small(const char *path, char *out, size_t cap) {
    int fd = plat_sys_open(path, PLAT_O_READ), n;
    if (fd < 0) return 0;
    n = plat_sys_read(fd, out, cap - 1);
    plat_sys_close(fd);
    if (n < 0) n = 0;
    out[n] = 0;
    return 1;
}

void cache_path(const Arc *a, int entry, char *out, size_t cap, int tmp) {
    snprintf(out, cap, "%s/%x%s", a->cache, (unsigned)entry, tmp ? ".tmp" : "");
}

/* Under g_modfs.unpack: the archive's cache folder and its stamp, once in a run. */
static int cache_make(Arc *a) {
    char path[PATH_CAP], text[PATH_CAP + 200];
    int fd, ok;
    if (a->cache_made) return 1;
    /* No stamp of this archive: whatever the folder holds is not its (a cache made before a crash, a stamp removed). */
    cache_wipe(a->cache, 0);
    sys_mkdirs(a->cache);
    stamp_text(a, text, sizeof(text));
    snprintf(path, sizeof(path), "%s/archive.txt", a->cache);
    fd = plat_sys_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    ok = fd >= 0 && plat_write(fd, text, strlen(text)) == (int)strlen(text);
    if (fd >= 0) plat_sys_close(fd);
    __atomic_store_n(&a->cache_made, ok, __ATOMIC_RELEASE);
    return ok;
}

/* The sink that writes an archive's entries into its cache. */
typedef struct CacheSink {
    Arc *a;
    int fd;
    int want;      /* the entry asked for */
    unsigned files;
    uint64_t bytes;
} CacheSink;

static int cs_begin(void *ctx, int entry) {
    CacheSink *c = ctx;
    char tmp[PATH_CAP];
    if (c->a->node[entry] < 0 || c->a->ready[entry]) return 0;
    cache_path(c->a, entry, tmp, sizeof(tmp), 1);
    c->fd = plat_sys_open(tmp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    return 1;
}

static int cs_write(void *ctx, const void *p, size_t n) {
    CacheSink *c = ctx;
    const uint8_t *b = p;
    while (n && c->fd >= 0) {
        int k = plat_write(c->fd, b, n);
        if (k <= 0) return 0;
        b += k;
        n -= (size_t)k;
    }
    return c->fd >= 0;
}

static void cs_end(void *ctx, int entry, int ok) {
    CacheSink *c = ctx;
    char tmp[PATH_CAP], path[PATH_CAP];
    cache_path(c->a, entry, tmp, sizeof(tmp), 1);
    cache_path(c->a, entry, path, sizeof(path), 0);
    if (c->fd >= 0) plat_sys_close(c->fd);
    c->fd = -1;
    plat_remove(path);
    if (ok && plat_rename(tmp, path) >= 0) {
        __atomic_store_n(&c->a->ready[entry], 1, __ATOMIC_RELEASE);
        c->files++;
        c->bytes += c->a->list.e[entry].size;
    } else {
        plat_remove(tmp);
    }
}

/* (a file of the cache is written beside its place and renamed there whole, cs_end: one seen there is complete) */
int cache_found(Arc *a, int entry) {
    const ArcEntry *e = &a->list.e[entry];
    char path[PATH_CAP];
    PlatStat st;
    if (__atomic_load_n(&a->ready[entry], __ATOMIC_ACQUIRE)) return 1;
    if (!__atomic_load_n(&a->cache_made, __ATOMIC_ACQUIRE)) return 0;
    cache_path(a, entry, path, sizeof(path), 0);
    if (plat_sys_stat(path, &st) != 0 || st.is_dir || st.size != e->size) return 0;
    __atomic_store_n(&a->ready[entry], 1, __ATOMIC_RELEASE);
    return 1;
}

/* Under g_modfs.unpack: the entry's cache file is there (checked once in a run), else unpacked now. */
int cache_ready(Arc *a, int entry) {
    const ArcEntry *e = &a->list.e[entry];
    char path[PATH_CAP], err[200] = "";
    PlatStat st;
    SysIo s;
    ArcIo io;
    CacheSink c;
    ArcSink sink;
    uint64_t t0;
    int ok;
    if (a->ready[entry]) return 1;
    cache_path(a, entry, path, sizeof(path), 0);
    /* A file of the cache counts only under a stamp that is this archive's (read at the mount, or written in this run). */
    if (a->cache_made && plat_sys_stat(path, &st) == 0 && !st.is_dir && st.size == e->size) {
        __atomic_store_n(&a->ready[entry], 1, __ATOMIC_RELEASE);
        return 1;
    }
    if (!cache_make(a) || !io_open(a, &s, &io)) {
        note("mods: %s: %s cannot be unpacked into the cache %s (the cache or the archive cannot be opened)", a->name, e->name ? e->name : "",
             a->cache);
        return 0;
    }
    memset(&c, 0, sizeof(c));
    c.a = a;
    c.fd = -1;
    c.want = entry;
    sink.ctx = &c;
    sink.begin = cs_begin;
    sink.write = cs_write;
    sink.end = cs_end;
    t0 = thread_now_us();
    ok = arc_unpack_zip(&a->list, &io, entry, &sink, err, sizeof(err));
    plat_sys_close(s.fd);
    t0 = thread_now_us() - t0;
    g_modfs.unpack_us += t0;
    g_modfs.unpack_bytes += c.bytes;
    g_modfs.unpack_files += c.files;
    {
        char rel[PATH_CAP];
        node_rel(a->node[entry], rel, sizeof(rel));
        g_modfs.pend_files += c.files;
        g_modfs.pend_bytes += c.bytes;
        g_modfs.pend_us += t0;
        if (!ok || e->size >= (1u << 20))
            note("mods: %s: %s (%.1f MiB) unpacked into the cache in %.1f ms%s%s", a->name, rel, (double)e->size / 1048576.0,
                 (double)t0 / 1000.0, ok ? "" : ": failed, ", err);
    }
    return a->ready[entry];
}

/* The cache's folders of archives no longer mounted (gone from Mods, turned off) removed; returns the bytes. */
uint64_t cache_sweep(ModfsLog log) {
    PlatDirEntry ent;
    char line[PATH_CAP + 160], gone_dirs[16][32];
    uint64_t total = 0;
    int d = plat_sys_dir_open(g_modfs.cache), ng = 0, k;
    if (d < 0) return 0;
    while (plat_sys_dir_read(d, &ent) > 0) {
        char key[PATH_CAP];
        int keep = 0;
        if (!ent.st.is_dir || strlen(ent.name) != 16 || strspn(ent.name, "0123456789abcdef") != 16) continue;
        snprintf(key, sizeof(key), "%s/%s", g_modfs.cache, ent.name);
        for (k = 0; k < g_modfs.arc_n && !keep; k++) keep = strcmp(key, g_modfs.arcs[k].cache) == 0;
        if (!keep && ng < 16) str_copy(gone_dirs[ng++], sizeof(gone_dirs[0]), ent.name);
    }
    plat_sys_dir_close(d);
    for (k = 0; k < ng; k++) {
        char dir[PATH_CAP];
        uint64_t gone;
        snprintf(dir, sizeof(dir), "%s/%s", g_modfs.cache, gone_dirs[k]);
        gone = cache_wipe(dir, 1);
        total += gone;
        snprintf(line, sizeof(line), "mods: cache %s of an archive no longer in Mods (or turned off): removed (%.1f MiB)", dir,
                 (double)gone / 1048576.0);
        log(line);
    }
    return total;
}
