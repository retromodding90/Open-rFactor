/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer session's archives (modfs.h modfs_session; modfs_internal.h; docs/MULTIPLAYER.md, "Same name,
   other content"): the server's archives mounted in its order, their members' compression and sums, a file's first
   bytes (modfs_peek) and the check of what the series reads. */
#include "modfs_internal.h"

#include <zlib.h>

/* ---- the multiplayer session's archives (modfs.h modfs_session; docs/MULTIPLAYER.md, "Same name, other content") ---- */

int modfs_session(const char *const *paths, int n, const ModfsView *views, int nviews, ModfsLog log, ModfsChange *out) {
    char line[1200], names[700];
    ModfsChange c;
    int k, i, same, remount = 0, sel, was, sidx[MODFS_SESSION_MAX], sn, vsame;
    size_t at = 0;
    uint64_t t0 = thread_now_us();
    memset(&c, 0, sizeof(c));
    if (out) *out = c;
    if (n < 0) n = 0;
    if (n > MODFS_SESSION_MAX) n = MODFS_SESSION_MAX;
    if (nviews < 0 || !views || !n) nviews = 0;
    if (nviews > MODFS_VIEWS) nviews = MODFS_VIEWS;
    idx_lock();
    same = n == g_modfs.sess_n;
    for (k = 0; same && k < n; k++) same = strcmp(paths[k], g_modfs.sess[k]) == 0;
    /* protocol 22: the views the same (their archive, their parts, their keys' digest) */
    vsame = nviews == g_modfs.view_n;
    for (k = 0; vsame && k < nviews; k++)
        vsame = strcmp(views[k].rel, g_modfs.views[k].rel) == 0 && views[k].parts_first == g_modfs.views[k].parts_first &&
                views[k].parts_n == g_modfs.views[k].parts_n && views[k].nkeep == g_modfs.views[k].nkeep && views[k].sum == g_modfs.views[k].sum;
    if (same && vsame) {
        idx_unlock();
        return 0;
    }
    if (!vsame) {
        /* a view that comes, changes or goes: the player's archive mounted again with its members hidden, or all of them */
        for (k = 0; k < g_modfs.view_n; k++) free(g_modfs.views[k].keep);
        memset(g_modfs.views, 0, sizeof(g_modfs.views));
        g_modfs.view_n = 0;
        for (k = 0; k < nviews; k++) {
            str_copy(g_modfs.views[k].rel, sizeof(g_modfs.views[k].rel), views[k].rel);
            g_modfs.views[k].parts_first = views[k].parts_first;
            g_modfs.views[k].parts_n = views[k].parts_n;
            g_modfs.views[k].nkeep = views[k].nkeep > 0 && views[k].keep ? views[k].nkeep : 0;
            g_modfs.views[k].keep = xmalloc(sizeof(uint64_t) * (size_t)(g_modfs.views[k].nkeep ? g_modfs.views[k].nkeep : 1));
            if (g_modfs.views[k].nkeep) memcpy(g_modfs.views[k].keep, views[k].keep, sizeof(uint64_t) * (size_t)g_modfs.views[k].nkeep);
            qsort(g_modfs.views[k].keep, (size_t)g_modfs.views[k].nkeep, sizeof(uint64_t), cmp_u64);
            g_modfs.views[k].sum = views[k].sum;
            g_modfs.view_n++;
        }
        remount = 1;
    }
    /* a server's copy (Mods/Servers/...) to mount, or one mounted that leaves the session: the index is made again (the
       player's own archive, at the top of Mods or in a category, is mounted already) */
    for (k = 0; k < n && !remount; k++) {
        if (!modfs_session_copy(paths[k])) continue;
        for (i = 0; i < g_modfs.arc_n && name_fs_cmp(g_modfs.arcs[i].rel, paths[k]) != 0; i++) {
        }
        remount = i == g_modfs.arc_n;
    }
    for (i = 0; i < g_modfs.arc_n && !remount; i++) {
        if (!g_modfs.arcs[i].rel[0]) continue;
        for (k = 0; k < n && name_fs_cmp(g_modfs.arcs[i].rel, paths[k]) != 0; k++) {
        }
        remount = k == n;
    }
    for (k = 0; k < n; k++) str_copy(g_modfs.sess[k], sizeof(g_modfs.sess[k]), paths[k]);
    g_modfs.sess_n = n;
    for (k = 0; k < n && at < sizeof(names); k++) at += (size_t)snprintf(names + at, sizeof(names) - at, "%s%s", k ? ", " : "", paths[k]);
    if (!n) str_copy(names, sizeof(names), "none");
    if (remount || !g_modfs.live) {
        idx_unlock();
        if (log) {
            snprintf(line, sizeof(line), "mods: the session's archives: %s (a server's copy to mount or to leave, or a view of an archive "
                     "(%d): the archives mounted again)", names, g_modfs.view_n);
            log(line);
        }
        return -1;
    }
    was = g_modfs.sel;
    sel = series_arc(g_modfs.sel_rfm);
    g_modfs.sel = sel;
    resolve(sel, &c);
    if (c.files) g_modfs.gen++;
    c.us = (unsigned)(thread_now_us() - t0);
    sn = sess_arcs(sidx, MODFS_SESSION_MAX);
    idx_unlock();
    if (out) *out = c;
    if (log) {
        snprintf(line, sizeof(line),
                 "mods: the session's archives: %s (%d mounted), read before the series' archive and the other archives, by the "
                 "server's rule (UIData aside); the series' archive %s (was %s); %d files read from another place than before: %d of the "
                 "catalogue's, %d sounds, %d MAS, %d of UIData; %.2f ms",
                 names, sn, sel >= 0 ? g_modfs.arcs[sel].name : "none", was >= 0 && was < g_modfs.arc_n ? g_modfs.arcs[was].name : "none", c.files, c.catalog,
                 c.sounds, c.mas, c.ui, (double)c.us / 1000.0);
        log(line);
    }
    return c.files;
}

int modfs_session_has(const char *path) {
    int n, r = 0, k, sidx[MODFS_SESSION_MAX], sn;
    if (!g_idx_on) return 0;
    idx_lock();
    if (g_modfs.live && g_modfs.sess_n && (n = node_of(path)) > 0 && !g_modfs.nodes[n].is_dir) {
        sn = sess_arcs(sidx, MODFS_SESSION_MAX);
        for (k = 0; k < sn && !r; k++) r = g_modfs.nodes[n].arc == sidx[k] && (g_modfs.nodes[n].first || !g_modfs.nodes[n].game);
    }
    idx_unlock();
    return r;
}

/* modfs_member_deflated (modfs.h), under the index's lock: the node's member when it is a zip's deflated one. */
static int deflated_of(int nd, ModfsRaw *out) {
    const Node *node = &g_modfs.nodes[nd];
    const Arc *a;
    const ArcEntry *e;
    SysIo s;
    ArcIo io;
    uint64_t at;
    if (node->is_dir || node->arc < 0 || node->arc >= g_modfs.arc_n) return 0;
    a = &g_modfs.arcs[node->arc];
    if (node->entry < 0 || node->entry >= a->list.n) return 0;
    e = &a->list.e[node->entry];
    if (a->kind != ARC_ZIP || e->method != ARC_DEFLATE || !e->readable || !e->has_crc || !io_open(a, &s, &io)) return 0;
    at = arc_zip_data(&io, e);
    plat_sys_close(s.fd);
    if (!at || at + e->packed > io.size) return 0;
    str_copy(out->archive, sizeof(out->archive), a->path);
    out->at = at;
    out->packed = e->packed;
    out->size = e->size;
    out->crc = e->crc;
    return 1;
}

int modfs_member_deflated(const char *path, ModfsRaw *out) {
    PlatStat st;
    int nd, r = 0;
    memset(out, 0, sizeof(*out));
    if (!g_idx_on) return 0;
    /* The rule plat_open follows: the series' archive's file first, then the machine's own file, then the archives'. */
    idx_lock();
    nd = g_modfs.live ? first_node(path) : -1;
    if (nd > 0) {
        r = deflated_of(nd, out);
        idx_unlock();
        return r;
    }
    idx_unlock();
    if (loose_stat(path, &st) == 0) return 0;
    idx_lock();
    nd = g_modfs.live ? node_of(path) : -1;
    if (nd > 0) r = deflated_of(nd, out);
    idx_unlock();
    return r;
}

/* modfs_member_crc (modfs.h), under the index's lock: the node's member's size and CRC-32 when it is a zip's. */
static int member_crc_of(int nd, uint64_t *size, uint32_t *crc) {
    const Node *node = &g_modfs.nodes[nd];
    const Arc *a;
    const ArcEntry *e;
    if (node->is_dir || node->arc < 0 || node->arc >= g_modfs.arc_n) return 0;
    a = &g_modfs.arcs[node->arc];
    if (node->entry < 0 || node->entry >= a->list.n) return 0;
    e = &a->list.e[node->entry];
    if (a->kind != ARC_ZIP || !e->readable || !e->has_crc) return 0;
    *size = e->size;
    *crc = e->crc;
    return 1;
}

int modfs_member_crc(const char *path, uint64_t *size, uint32_t *crc) {
    PlatStat st;
    int nd, r = 0;
    if (!g_idx_on) return 0;
    /* (the rule plat_open follows, as modfs_member_deflated) */
    idx_lock();
    nd = g_modfs.live ? first_node(path) : -1;
    if (nd > 0) {
        r = member_crc_of(nd, size, crc);
        idx_unlock();
        return r;
    }
    idx_unlock();
    if (loose_stat(path, &st) == 0) return 0;
    idx_lock();
    nd = g_modfs.live ? node_of(path) : -1;
    if (nd > 0) r = member_crc_of(nd, size, crc);
    idx_unlock();
    return r;
}

/* modfs_peek's sink: the wanted entry's first bytes, then a stop. */
typedef struct PeekSink {
    int want;
    uint8_t *p;
    size_t n, cap;
} PeekSink;

static int pk_begin(void *ctx, int entry) {
    return ((PeekSink *)ctx)->want == entry;
}

static int pk_write(void *ctx, const void *p, size_t n) {
    PeekSink *k = ctx;
    size_t m = n < k->cap - k->n ? n : k->cap - k->n;
    memcpy(k->p + k->n, p, m);
    k->n += m;
    return k->n < k->cap;
}

static void pk_end(void *ctx, int entry, int ok) {
    (void)ctx;
    (void)entry;
    (void)ok;
}

static size_t peek_idx(const char *path, void *buf, size_t n);

size_t modfs_peek(const char *path, void *buf, size_t n) {
    size_t r;
    idx_lock();
    r = peek_idx(path, buf, n);
    idx_unlock();
    return r;
}

static size_t peek_idx(const char *path, void *buf, size_t n) {
    int nd = g_modfs.live ? first_node(path) : -1, fd, r;
    if (nd <= 0) {
        fd = loose_open(path, PLAT_O_READ);
        if (fd >= 0 || !g_modfs.live) {
            r = fd >= 0 ? plat_sys_read(fd, buf, n) : 0;
            if (fd >= 0) plat_sys_close(fd);
            return r > 0 ? (size_t)r : 0;
        }
        nd = node_of(path);
        if (nd <= 0 || g_modfs.nodes[nd].is_dir) return 0;
    }
    {
        Arc *a = &g_modfs.arcs[g_modfs.nodes[nd].arc];
        int entry = g_modfs.nodes[nd].entry, ready;
        const ArcEntry *e = &a->list.e[entry];
        thread_mutex_lock(&g_modfs.unpack);
        ready = a->ready[entry];
        thread_mutex_unlock(&g_modfs.unpack);
        if (a->kind == ARC_ZIP && e->method != ARC_STORED && e->size && !ready) {
            PeekSink k;
            ArcSink sink;
            SysIo s;
            ArcIo io;
            char err[200];
            if (!e->readable || !io_open(a, &s, &io)) return 0;
            k.want = entry;
            k.p = buf;
            k.n = 0;
            k.cap = n;
            sink.ctx = &k;
            sink.begin = pk_begin;
            sink.write = pk_write;
            sink.end = pk_end;
            arc_unpack_zip(&a->list, &io, entry, &sink, err, sizeof(err));
            plat_sys_close(s.fd);
            return k.n;
        }
        fd = member_open(nd);
        if (fd < 0) return 0;
        r = plat_read(fd, buf, n);
        plat_close(fd);
        return r > 0 ? (size_t)r : 0;
    }
}

/* A file's CRC-32 through the given open (0 when it cannot be read). */
static int crc_of(int fd, int sys, uint32_t *crc) {
    static uint8_t buf[1 << 16];
    uLong c = crc32(0L, Z_NULL, 0);
    int n;
    if (fd < 0) return 0;
    while ((n = sys ? plat_sys_read(fd, buf, sizeof(buf)) : plat_read(fd, buf, sizeof(buf))) > 0) c = crc32(c, buf, (uInt)n);
    if (sys) plat_sys_close(fd);
    else plat_close(fd);
    *crc = (uint32_t)c;
    return 1;
}

void modfs_check(ModfsLog log) {
    char line[900], rel[PATH_CAP], path[PATH_CAP];
    int i, both = 0, same = 0, arc_read = 0, game_read = 0, other = 0, unread = 0;
    if (!g_modfs.live || !log) return;
    for (i = 1; i < g_modfs.node_n; i++) {
        const Node *n = &g_modfs.nodes[i];
        const ArcEntry *e;
        uint32_t got = 0, loose = 0;
        int have_loose;
        if (n->is_dir || !n->game || n->arc < 0 || n->entry < 0) continue;
        both++;
        node_rel(i, rel, sizeof(rel));
        snprintf(path, sizeof(path), "%s/%s", g_modfs.root, rel);
        e = &g_modfs.arcs[n->arc].list.e[n->entry];
        have_loose = crc_of(plat_sys_open(path, PLAT_O_READ), 1, &loose);
        if (!crc_of(plat_open(path, PLAT_O_READ), 0, &got)) {
            unread++;
            continue;
        }
        if (have_loose && e->has_crc && loose == e->crc) {
            same++;
            continue;
        }
        if (e->has_crc && got == e->crc) arc_read++;
        else if (have_loose && got == loose) game_read++;
        else other++;
        snprintf(line, sizeof(line), "modcheck: %s: read %s (CRC %08x; %s's member %08x, the game's file %08x)", rel,
                 e->has_crc && got == e->crc ? "the archive's" : have_loose && got == loose ? "the game's" : "NEITHER", (unsigned)got,
                 g_modfs.arcs[n->arc].name, (unsigned)e->crc, (unsigned)loose);
        log(line);
    }
    snprintf(line, sizeof(line),
             "modcheck: series' archive %s: %d names both the archives and the game's folder have: %d the same bytes, %d different read from "
             "the archive, %d different read from the game's folder, %d read from neither, %d not read",
             g_modfs.sel >= 0 ? g_modfs.arcs[g_modfs.sel].name : "none", both, same, arc_read, game_read, other, unread);
    log(line);
}
