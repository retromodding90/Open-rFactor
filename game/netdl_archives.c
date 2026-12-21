/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The archives a client fetches: an archive of the server's sent whole and the same (netarc.h), and one that differs
   from this machine's, fetched by its differences (protocol 22): their plans, maps, journals and threads. */

#include "netdl.h"

#include "byteorder.h"
#include "common.h"
#include "fsutil.h"
#include "modarc.h"
#include "modfs.h"
#include "modplace.h"
#include "netarc.h"
#include "netdl_internal.h"
#include "netflow.h"
#include "nethash.h"
#include "plat.h"
#include "port.h"
#include "srvcopy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

static void indexer_main(void *arg);
#define IDX_MAX 256

static int diff_cache_read(CArc *x);
static void diff_plan(CArc *x, int a, int cached);

static void writer_release(void);

/* ---- an archive of the server's, sent whole and the same (netarc.h; the author's decision) ---- The client keeps, for
   each archive the offer names, whether it has it the same (its file in Mods: the same size and the same directory's
   SHA-256), an older one of that name (an update: the pieces it has are kept), or none (sent whole, when it lacks one
   of the archive's items). An archive's map comes first (its SHA-256 checked, its records checked: netarc_blob_read);
   then the plan: each piece from a copy this machine has (the same count and SHA-256: the older archive's pieces, the
   part a download that stopped kept, by its journal), else from the server. The archive is then written in its file's
   order into Mods/Downloading/<name>.<sha>.part, each piece checked against its SHA-256 as its last byte comes, the
   whole file against its own at the end, the directory's rules checked twice (on its bytes as they come first, then on
   the whole file with each member's local header: netzip.h), and only then does it take its name: Mods/<name> when this
   machine has none of that name, else Mods/Servers/<its fingerprint>/<name> (protocol 21: the player's archive of that
   name is never written over; the session reads the server's first, modfs_session). */

int arc_name_ok(const char *n) {
    size_t len = strlen(n), i;
    char p[NET_DL_NAME + 8], why[96], out[NET_DL_NAME + 8];
    if (len < 5 || len > NET_DL_NAME || strcasecmp(n + len - 4, ".zip") != 0 || n[0] == ' ' || n[0] == '.') return 0;
    for (i = 0; i < len; i++)
        if (n[i] == '/' || n[i] == '\\') return 0;
    /* (the rules of a downloaded path, on a vehicle's folder name: printable ASCII, no ':', no reserved name) */
    snprintf(p, sizeof(p), "GameData/Vehicles/%.*s", (int)(len - 4), n);
    snprintf(out, sizeof(out), "%s.tbc", p);
    return netdl_path_check(out, p, sizeof(p), why, sizeof(why));
}

static void arc_paths(const CArc *a, char *part, char *done) {
    char stem[NET_DL_NAME + 1];
    char *q;
    int k;
    str_copy(stem, sizeof(stem), a->name);
    for (q = stem; *q; q++)
        if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_' || *q == '-' || *q == '.')) *q = '_';
    snprintf(part, PATH_CAP, "%s/Mods/Downloading/%s.", C.root, stem);
    for (k = 0; k < 8; k++) snprintf(part + strlen(part), 3, "%02x", a->sha[k]);
    snprintf(done, PATH_CAP, "%s.done", part);
    strcat(part, ".part");
}

void arc_free(CArc *a) {
    free(a->blob);
    free(a->rec);
    free(a->src);
    free(a->src_off);
    free(a->want);
    free(a->cd_mem);
    free(a->fifo);
    free(a->dir);
    dirtab_free(&a->tab);
    free(a->keep);
    free(a->part);
    /* (only an archive the offer named has handles: the others' are 0s of the zeroed state, another reader's handle 0,
       closed under it at every stop before, seen: "it could not be read whole") */
    if (a->announced && a->fd >= 0) plat_close(a->fd);
    if (a->announced && a->rfd >= 0) plat_close(a->rfd);
    memset(a, 0, sizeof(*a));
    a->fd = a->rfd = -1;
}

void arc_refuse(CArc *a, const char *why) {
    char part[PATH_CAP], done[PATH_CAP];
    if (C.wcur >= 0 && C.wcur < NET_DL_ARCS && &C.arc[C.wcur] == a) writer_release();
    if (a->state != CA_REFUSED) netdl_say("netdl: the archive %s refused: %s", a->name, why);
    if (a->fd >= 0) {
        /* (its part and journal removed: nothing of a refused archive is kept) */
        plat_close(a->fd);
        arc_paths(a, part, done);
        plat_remove(part);
        plat_remove(done);
    }
    a->state = CA_REFUSED;
    a->fd = -1;
    if (a->rfd >= 0) plat_close(a->rfd);
    a->rfd = -1;
    /* (protocol 22: its differences cannot be had: the join refused as protocol 21 did) */
    if (a->diff) client_refuse("%.32s differs from the server's, which cannot send it whole.", a->name);
}

/* The journal of a download that stopped: the pieces written and checked (in order), the whole file's SHA-256 state
   then. 1 read (its archive's SHA-256, the count within the map). */
typedef struct ArcJournal {
    char magic[8];
    uint8_t sha[32];
    uint32_t done, size_of_state;
    NetSha256 whole;
} ArcJournal;

static int arc_journal_read(const CArc *a, ArcJournal *j) {
    char part[PATH_CAP], done[PATH_CAP];
    PlatStat st;
    int fd;
    arc_paths(a, part, done);
    fd = plat_open(done, PLAT_O_READ);
    if (fd < 0) return 0;
    if (plat_read(fd, j, sizeof(*j)) != (int)sizeof(*j)) {
        plat_close(fd);
        return 0;
    }
    plat_close(fd);
    if (memcmp(j->magic, "ORFARCJ", 8) != 0 || memcmp(j->sha, a->sha, 32) != 0 || j->size_of_state != sizeof(NetSha256) || j->done > a->n ||
        j->done == 0 || plat_stat(part, &st) != 0 || (uint64_t)st.size < a->rec[j->done - 1].off + a->rec[j->done - 1].len)
        return 0;
    return 1;
}

void arc_journal_write(CArc *a) {
    char part[PATH_CAP], done[PATH_CAP];
    ArcJournal j;
    int fd;
    if (a->jdone == 0) return;
    arc_paths(a, part, done);
    memset(&j, 0, sizeof(j));
    memcpy(j.magic, "ORFARCJ", 8);
    memcpy(j.sha, a->sha, 32);
    j.done = a->jdone;
    j.size_of_state = sizeof(NetSha256);
    j.whole = a->jwhole;
    fd = plat_open(done, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd < 0) return;
    plat_write(fd, &j, sizeof(j));
    plat_close(fd);
}

/* The plan once the map is here and this machine's archives indexed: each piece's source (the part a download that
   stopped kept, by its journal; else the same piece, its count and SHA-256, of any archive of the index: the older one
   of that name, another version, another name; else the server); the bytes to receive. */
typedef struct IdxHit {
    uint8_t sha[32];
    uint32_t len;
    int16_t src;
    uint64_t off;
} IdxHit;
static int hit_cmp(const void *x, const void *y) {
    const IdxHit *a = x, *b = y;
    int c = memcmp(a->sha, b->sha, 32);
    return c ? c : (a->len < b->len ? -1 : a->len > b->len);
}

void arc_plan(CArc *a) {
    ArcJournal j;
    IdxHit *all = 0;
    size_t all_n = 0;
    int from_index = 0;
    uint32_t k;
    int x;
    a->src = xrealloc(a->src, sizeof(int16_t) * a->n);
    a->src_off = xrealloc(a->src_off, sizeof(uint64_t) * a->n);
    a->done0 = 0;
    if (arc_journal_read(a, &j)) a->done0 = j.done;
    for (x = 0; C.idx && x < C.idx_n; x++) all_n += C.idx[x].map.state == 2 ? C.idx[x].map.n : 0;
    if (all_n) {
        size_t at = 0;
        all = xmalloc(sizeof(IdxHit) * all_n);
        for (x = 0; x < C.idx_n; x++) {
            const NetArcMap *m = &C.idx[x].map;
            uint32_t i;
            if (m->state != 2) continue;
            for (i = 0; i < m->n; i++, at++) {
                memcpy(all[at].sha, m->rec[i].sha, 32);
                all[at].len = m->rec[i].len;
                all[at].src = (int16_t)x;
                all[at].off = m->rec[i].off;
            }
        }
        qsort(all, all_n, sizeof(IdxHit), hit_cmp);
    }
    a->need = a->kept = 0;
    for (k = 0; k < a->n; k++) {
        a->src[k] = -1;
        a->src_off[k] = 0;
        if (k < a->done0) {
            a->kept += a->rec[k].len;
            continue;
        }
        /* (the directory comes from the server: its rules are checked on its bytes before the rest) */
        if (all && a->rec[k].off < a->cd_off) {
            IdxHit key, *hit;
            memcpy(key.sha, a->rec[k].sha, 32);
            key.len = a->rec[k].len;
            hit = bsearch(&key, all, all_n, sizeof(IdxHit), hit_cmp);
            if (hit) {
                a->src[k] = hit->src;
                a->src_off[k] = hit->off;
                a->kept += a->rec[k].len;
                from_index = 1;
                continue;
            }
        }
        a->need += a->rec[k].len;
    }
    free(all);
    a->state = CA_PLANNED;
    netdl_say("netdl: the archive %s (%s): %.1f MiB, %u pieces; %.1f MiB to receive, %.1f MiB from this machine%s%s",
        a->name,
        a->kind == NET_DL_UPDATE ? "kept apart from the one of that name here" : "not here", (double)a->size / 1048576.0, a->n,
        (double)a->need / 1048576.0, (double)a->kept / 1048576.0, from_index ? " (pieces of this machine's archives)" : "",
        a->done0 ? " (the part a download that stopped kept)" : "");
}

static void arc_stream_new(int mode, int a, const NetDlRange *r, int rn) {
    int parts = (rn + NET_DL_RANGES - 1) / NET_DL_RANGES, k, i;
    netflow_rx_reset(&C.rx);
    C.stream = (uint16_t)++C.streams;
    if (!C.stream) C.stream = (uint16_t)++C.streams;
    C.smode = mode;
    C.sarc = a;
    if (parts < 1) parts = 1;
    for (k = 0; k < parts; k++) {
        NetFiles f;
        memset(&f, 0, sizeof(f));
        f.kind = NET_FL_GET;
        f.mode = (uint8_t)mode;
        f.item = (uint8_t)a;
        f.stream = C.stream;
        f.parts = (uint8_t)parts;
        f.part = (uint8_t)k;
        f.rate = (uint32_t)(port_value(PORT_DOWNLOAD_RATE_LIMIT) * 1024.0f);
        for (i = 0; i < NET_DL_RANGES && k * NET_DL_RANGES + i < rn; i++) f.ranges[i] = r[k * NET_DL_RANGES + i];
        f.range_n = (uint16_t)i;
        client_send(&f);
    }
}

/* The next archive whose map is to ask (one stream at a time, before the box). 0 none left. */
int arc_maps_next(void) {
    int a;
    for (a = 0; a < C.arcs_total; a++) {
        CArc *x = &C.arc[a];
        if (x->diff && x->state == CA_NONE) {
            /* protocol 22: its directory, from the cache when a join before had it, else asked */
            NetDlRange r = {0, 1};
            if (diff_cache_read(x)) {
                diff_plan(x, a, 1);
                continue;
            }
            if (!C.rx.slot && !netflow_rx_open(&C.rx)) {
                arc_refuse(x, "no memory for its stream");
                continue;
            }
            x->dir = xmalloc(x->dirlen);
            x->dir_got = 0;
            x->state = CA_MAP;
            netdl_say("netdl: the server's archive %s: its directory asked (%.1f KiB)", x->name,
                (double)x->dirlen / 1024.0);
            arc_stream_new(NET_GET_DIR, a, &r, 1);
            return 1;
        }
        if (x->wanted && x->state == CA_NONE) {
            NetDlRange r = {0, 1};
            if (!C.rx.slot && !netflow_rx_open(&C.rx)) {
                arc_refuse(x, "no memory for its stream");
                continue;
            }
            x->blob_n = NET_ARC_HEAD + (size_t)x->n * NET_ARC_REC;
            x->blob = xmalloc(x->blob_n);
            x->blob_got = 0;
            x->state = CA_MAP;
            arc_stream_new(NET_GET_MAP, a, &r, 1);
            return 1;
        }
    }
    return 0;
}

/* The map whole: its SHA-256, its records; the older archive's map begun (an update). */
static void arc_map_done(CArc *a) {
    uint8_t sha[32];
    uint64_t cd_off;
    client_ack(thread_now_s());
    client_stop_stream();
    C.smode = 0;
    net_sha256(a->blob, a->blob_n, sha);
    cd_off = a->blob_n >= 28 ? (uint64_t)a->blob[20] | (uint64_t)a->blob[21] << 8 | (uint64_t)a->blob[22] << 16 | (uint64_t)a->blob[23] << 24 |
                                   (uint64_t)a->blob[24] << 32 | (uint64_t)a->blob[25] << 40 | (uint64_t)a->blob[26] << 48 | (uint64_t)a->blob[27] << 56
                             : 0;
    if (memcmp(sha, a->mapsha, 32) != 0 || !netarc_blob_read(a->blob, a->blob_n, a->size, a->n, &a->rec, &a->n) || cd_off == 0 ||
        cd_off >= a->size) {
        arc_refuse(a, "its map is not the one announced, or not sound");
        return;
    }
    a->cd_off = cd_off;
    free(a->blob);
    a->blob = 0;
    /* (the plan once this machine's archives are indexed: netdl_client_frame) */
    a->state = CA_DIGEST;
}

/* ---- protocol 22: an archive of the server's not sent whole that differs from this machine's of its name ----
   (docs/MULTIPLAYER.md, "Same name, other content") Its directory comes (or is read again from the cache of the
   downloads, <cache>/netdl/<its fingerprint>.dir, checked against the fingerprint before use), its table is made as the
   server made it (netzip_dir's bounds, each path as modfs.c mounts it, each member's right to travel), then compared
   with this machine's archive of that name member by member (the path as mounted, the size, the CRC-32): the same ones
   are kept for the session (the view's keys, modfs.h), this one's other members under GameData and rFm are hidden
   while it lasts, and the server's that differ or are missing here are asked member by member (MEMBERS: parts of
   NET_DL_FILES members and NET_DL_CHUNK_BYTES at most), each part kept as a copy Mods/Servers/<its key>/ that a later
   join finds again (its members checked). The player's archive is never written. A member the port reads that cannot
   travel refuses the join; one it does not read (a program, a type off the allow-list) stays out and is logged. */

static void diff_cache_path(const CArc *x, char *out, size_t cap) {
    char hex[33];
    int k;
    for (k = 0; k < 16; k++) snprintf(hex + 2 * k, 3, "%02x", x->cdsha[k]);
    snprintf(out, cap, "%s/netdl/%s-%llu.dir", plat_cache_dir(), hex, (unsigned long long)x->size);
}

/* The directory from the cache: 1 read whole and its SHA-256 the fingerprint's. */
static int diff_cache_read(CArc *x) {
    char path[PATH_CAP];
    PlatStat st;
    uint8_t sha[32];
    int fd;
    diff_cache_path(x, path, sizeof(path));
    if (plat_stat(path, &st) != 0 || st.is_dir || (uint64_t)st.size != x->dirlen) return 0;
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    x->dir = xmalloc(x->dirlen);
    if (plat_pread(fd, x->dir, x->dirlen, 0) != (int)x->dirlen) {
        plat_close(fd);
        free(x->dir);
        x->dir = 0;
        return 0;
    }
    plat_close(fd);
    net_sha256(x->dir, x->dirlen, sha);
    if (memcmp(sha, x->cdsha, 32) != 0) {
        free(x->dir);
        x->dir = 0;
        return 0;
    }
    x->dir_got = x->dirlen;
    return 1;
}

static void diff_cache_write(const CArc *x) {
    char path[PATH_CAP], dir[PATH_CAP], tmp[PATH_CAP];
    int fd, ok;
    snprintf(dir, sizeof(dir), "%s/netdl", plat_cache_dir());
    make_dirs(dir);
    diff_cache_path(x, path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.part", path);
    fd = plat_open(tmp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd < 0) return;
    ok = plat_write(fd, x->dir, x->dirlen) == (int)x->dirlen;
    plat_close(fd);
    plat_remove(path);
    if (!ok || plat_rename(tmp, path) != 0) plat_remove(tmp);
}

/* A zip's members as modfs.c mounts it (its name's stem): each file's key (modfs_keep_key: its path as mounted, its
   size, its CRC-32), its path's own key, whether it is under GameData or rFm. The count; -1 it cannot be read. */
typedef struct ZKey {
    uint64_t key, pkey;
    int game;
} ZKey;

static int zip_keys(const char *full, const char *stem, ZKey **out) {
    ArcList l;
    ArcIo io;
    ArcMount m[ARC_MOUNTS_MAX];
    PlatStat st;
    char err[160], rel[PATH_CAP];
    int fd, nm, e, n = 0;
    *out = 0;
    if (plat_stat(full, &st) != 0 || st.is_dir) return -1;
    fd = plat_open(full, PLAT_O_READ);
    if (fd < 0) return -1;
    io.ctx = &fd;
    io.pread = netarc_fd_pread;
    io.size = (uint64_t)st.size;
    if (!arc_list(&l, &io, err, sizeof(err))) {
        plat_close(fd);
        return -1;
    }
    plat_close(fd);
    nm = arc_mounts(&l, stem, m, ARC_MOUNTS_MAX);
    *out = xmalloc(sizeof(ZKey) * (size_t)(l.n ? l.n : 1));
    for (e = 0; e < l.n; e++) {
        if (l.e[e].is_dir || (l.nover && arc_over(&l, e)) || !nm || !arc_map(m, nm, l.e[e].name, rel, sizeof(rel))) continue;
        (*out)[n].key = modfs_keep_key(rel, l.e[e].size, l.e[e].crc);
        (*out)[n].pkey = modfs_keep_key(rel, 0, 0);
        (*out)[n].game = strncasecmp(rel, "GameData/", 9) == 0 || strncasecmp(rel, "rFm/", 4) == 0;
        n++;
    }
    arc_list_free(&l);
    return n;
}

static int u64_has(const uint64_t *s, int n, uint64_t k) {
    return n > 0 && bsearch(&k, s, (size_t)n, sizeof(uint64_t), cmp_u64) != 0;
}

/* A part's key: the digest of the server's fingerprint and of its members as the directory gives them (path, sizes,
   method, CRC-32): the same part of the same archive is the same key at every join (its copy found again, a download
   that stopped going on). */
static void diff_key(const CArc *x, const CItem *c, char out[17]) {
    NetSha256 h;
    uint8_t d[32], b[22];
    int i, k;
    net_sha256_init(&h);
    net_sha256_add(&h, "Open-rFactor members|", 21);
    net_sha256_add(&h, x->cdsha, 32);
    for (i = 0; i < c->mn; i++) {
        const DMem *m = &x->tab.m[c->midx[i]];
        const char *p = x->tab.pool + m->path;
        net_sha256_add(&h, p, strlen(p) + 1);
        write_le32(b, (uint32_t)m->usize), write_le32(b + 4, (uint32_t)(m->usize >> 32));
        write_le32(b + 8, (uint32_t)m->csize), write_le32(b + 12, (uint32_t)(m->csize >> 32));
        write_le32(b + 16, m->crc), write_le16(b + 20, m->method);
        net_sha256_add(&h, b, sizeof(b));
    }
    net_sha256_end(&h, d);
    for (k = 0; k < 8; k++) snprintf(out + 2 * k, 3, "%02x", d[k]);
}

/* Whether a part's copy at Mods/<rel> holds exactly its members (each path as mounted, size and CRC-32). */
static int diff_copy_same(const CArc *x, const CItem *c, const char *rel) {
    char full[PATH_CAP], stem[PATH_CAP], *dot;
    const char *base = strrchr(rel, '/');
    ZKey *z = 0;
    uint64_t *a, *b;
    int n, i, same;
    snprintf(full, sizeof(full), "%s/Mods/%s", C.root, rel);
    str_copy(stem, sizeof(stem), base ? base + 1 : rel);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    n = zip_keys(full, stem, &z);
    if (n != c->mn) {
        free(z);
        return 0;
    }
    a = xmalloc(sizeof(uint64_t) * (size_t)(n ? n : 1));
    b = xmalloc(sizeof(uint64_t) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++) {
        const DMem *m = &x->tab.m[c->midx[i]];
        a[i] = z[i].key;
        b[i] = modfs_keep_key(x->tab.pool + m->path, m->usize, m->crc);
    }
    qsort(a, (size_t)n, sizeof(uint64_t), cmp_u64);
    qsort(b, (size_t)n, sizeof(uint64_t), cmp_u64);
    same = memcmp(a, b, sizeof(uint64_t) * (size_t)n) == 0;
    free(a);
    free(b);
    free(z);
    return same;
}

/* The parts' MEMBERS (runs of the members' places), sent in order as the reliable layer takes them (its window): a
   part's messages all before the next part's. */
void diff_pump(void) {
    int id, sent = 0;
    for (id = NET_DL_CHUNK0; id < NET_DL_CHUNK0 + C.chunks && sent < 16; id++) {
        CItem *c = &C.it[id];
        while (c->wanted && c->ask_r && c->ask_part < c->ask_parts && sent < 16) {
            NetFiles f;
            int j;
            memset(&f, 0, sizeof(f));
            f.kind = NET_FL_MEMBERS;
            f.item = (uint8_t)id;
            f.arc = (uint8_t)c->carc;
            f.parts = (uint8_t)c->ask_parts;
            f.part = (uint8_t)c->ask_part;
            for (j = 0; j < NET_DL_RANGES && c->ask_part * NET_DL_RANGES + j < c->ask_rn; j++) f.ranges[j] = c->ask_r[c->ask_part * NET_DL_RANGES + j];
            f.range_n = (uint16_t)j;
            if (!client_send(&f)) return;
            c->ask_part++;
            sent++;
        }
        if (c->ask_r && c->ask_part >= c->ask_parts) {
            free(c->ask_r);
            c->ask_r = 0;
        }
        if (c->wanted && c->ask_r) return;
    }
}

/* The directory here (received or from the cache): checked, its table made, compared with this machine's archive, the
   parts found again or asked. */
static void diff_plan(CArc *x, int a, int cached) {
    uint8_t sha[32];
    char why[160], full[PATH_CAP], stem[NET_DL_NAME + 1], *dot;
    ZKey *own = 0;
    uint64_t *okey = 0, *opath = 0, bytes_asked = 0;
    int no, i, same = 0, differ = 0, missing = 0, held = 0, off = 0, owngame = 0, found = 0, asked = 0, parts_asked = 0, held_i = -1, off_i = -1;
    int *want = 0, nw = 0;
    C.t0 = thread_now_s();
    net_sha256(x->dir, x->dir_got, sha);
    if (x->dir_got != x->dirlen || memcmp(sha, x->cdsha, 32) != 0) {
        arc_refuse(x, "its directory is not the one its fingerprint gives");
        return;
    }
    if (!cached) diff_cache_write(x);
    if (!dir_table(x->dir, x->dirlen, x->size, x->name, &x->tab, why, sizeof(why))) {
        arc_refuse(x, why);
        return;
    }
    /* (this machine's archive of that name: at the top of Mods or in a category, client_want found where) */
    snprintf(full, sizeof(full), "%s/Mods/%s", C.root, x->own);
    str_copy(stem, sizeof(stem), x->name);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    no = zip_keys(full, stem, &own);
    if (no < 0) {
        arc_refuse(x, "this machine's archive of that name cannot be read");
        return;
    }
    okey = xmalloc(sizeof(uint64_t) * (size_t)(no + 1));
    opath = xmalloc(sizeof(uint64_t) * (size_t)(no + 1));
    for (i = 0; i < no; i++) {
        okey[i] = own[i].key;
        opath[i] = own[i].pkey;
        owngame += own[i].game;
    }
    qsort(okey, (size_t)no, sizeof(uint64_t), cmp_u64);
    qsort(opath, (size_t)no, sizeof(uint64_t), cmp_u64);
    x->keep = xmalloc(sizeof(uint64_t) * (size_t)(x->tab.n + 1));
    x->nkeep = 0;
    want = xmalloc(sizeof(int) * (size_t)(x->tab.n + 1));
    for (i = 0; i < x->tab.n; i++) {
        const DMem *m = &x->tab.m[i];
        const char *p;
        uint64_t key;
        if (!m->path || !m->game) continue;
        p = x->tab.pool + m->path;
        key = modfs_keep_key(p, m->usize, m->crc);
        if (u64_has(okey, no, key)) {
            x->keep[x->nkeep++] = key;
            same++;
            continue;
        }
        if (m->send == DM_OK) {
            want[nw++] = i;
            if (u64_has(opath, no, modfs_keep_key(p, 0, 0))) differ++;
            else missing++;
        } else if (m->send == DM_HELD) {
            if (held++ == 0) held_i = i;
        } else if (off++ == 0) {
            off_i = i;
        }
    }
    x->keep_sum = 1469598103934665603ull;
    for (i = 0; i < x->nkeep; i++) x->keep_sum = (x->keep_sum ^ x->keep[i]) * 1099511628211ull;
    if (off)
        netdl_say("netdl: the server's archive %s: %d of its members the port does not read (a program, a type off the allow-list) differ "
            "or are missing here, the first %s: never sent, the join goes on without them", x->name, off, x->tab.pool + x->tab.m[off_i].path);
    if (held) {
        char base[NET_DL_TEXT + 1];
        base_of(x->tab.pool + x->tab.m[held_i].path, base, sizeof(base));
        netdl_say("netdl: the server's archive %s: %d of its members the port reads cannot be sent (a name off the rules, a size over "
            "its type's limit, a method the port does not read), the first %s", x->name, held, x->tab.pool + x->tab.m[held_i].path);
        client_refuse("%.32s of %.32s cannot be sent by the server.", base, x->name);
        arc_refuse(x, "a member the port reads cannot be sent");
        goto done;
    }
    str_copy(x->rel, sizeof(x->rel), x->own);
    x->part = xmalloc(sizeof(*x->part) * NET_DL_CHUNKS);
    x->nparts = 0;
    for (i = 0; i < nw;) {
        int j = i, id, r;
        uint64_t sz = 0;
        char rel[MODFS_SESSION_PATH];
        CItem *c;
        while (j < nw && j - i < NET_DL_FILES && (j == i || sz + x->tab.m[want[j]].usize <= NET_DL_CHUNK_BYTES)) sz += x->tab.m[want[j++]].usize;
        if (C.chunks >= NET_DL_CHUNKS) {
            netdl_say("netdl: the server's archive %s: its differences need more than %d parts of %d members and %.0f MiB", x->name, NET_DL_CHUNKS,
                NET_DL_FILES, (double)NET_DL_CHUNK_BYTES / 1048576.0);
            client_refuse("%.32s differs from the server's, which cannot send it whole.", x->name);
            arc_refuse(x, "too many differences");
            goto done;
        }
        id = NET_DL_CHUNK0 + C.chunks++;
        c = &C.it[id];
        citem_free(c);
        c->chunk = 1;
        c->carc = a;
        c->off.kind = NET_DL_DIFF;
        str_copy(c->off.name, sizeof(c->off.name), x->name);
        c->mn = j - i;
        c->midx = xmalloc(sizeof(int) * (size_t)c->mn);
        memcpy(c->midx, want + i, sizeof(int) * (size_t)c->mn);
        c->off.files = (uint16_t)c->mn;
        c->off.bytes = sz;
        diff_key(x, c, c->key);
        item_copy_rel(c, rel, sizeof(rel));
        if (diff_copy_same(x, c, rel)) {
            str_copy(c->zrel, sizeof(c->zrel), rel);
            str_copy(x->part[x->nparts++], sizeof(x->part[0]), rel);
            found += c->mn;
            netdl_say("netdl: the server's archive %s: %d of its members kept by a join before (Mods/%s): nothing asked for them", x->name,
                c->mn, rel);
        } else {
            c->wanted = 1;
            c->ask_r = xmalloc(sizeof(NetDlRange) * (size_t)c->mn);
            c->ask_rn = 0;
            for (r = 0; r < c->mn; r++) {
                NetDlRange *q = c->ask_rn ? &c->ask_r[c->ask_rn - 1] : 0;
                if (q && q->first + q->count == (uint32_t)c->midx[r]) {
                    q->count++;
                } else {
                    c->ask_r[c->ask_rn].first = (uint32_t)c->midx[r];
                    c->ask_r[c->ask_rn].count = 1;
                    c->ask_rn++;
                }
            }
            c->ask_parts = (c->ask_rn + NET_DL_RANGES - 1) / NET_DL_RANGES;
            c->ask_part = 0;
            asked += c->mn;
            parts_asked++;
            bytes_asked += sz;
        }
        i = j;
    }
    x->state = CA_PLANNED;
    netdl_say("netdl: the server's archive %s differs from the one of that name here: its directory (%.1f KiB, %d members%s) compared "
        "with this one's (%d members): %d the same, kept; %d that differ and %d missing here: %d asked member by member in %d "
        "part(s) (%.1f MiB of content), %d kept by a join before; %d of this one's under GameData and rFm hidden for the session "
        "(this machine's archive is not touched)",
        x->name, (double)x->dirlen / 1024.0, x->tab.n, cached ? ", read from the cache" : "", no, same, differ, missing, asked,
        parts_asked, (double)bytes_asked / 1048576.0, found, owngame - same);
    diff_pump();
done:
    free(own);
    free(okey);
    free(opath);
    free(want);
}

int arcs_pending(void) {
    int a;
    for (a = 0; a < C.arcs_total; a++)
        if ((C.arc[a].wanted || C.arc[a].diff) && C.arc[a].state < CA_PLANNED) return 1;
    return 0;
}

/* A memory reader of the directory's bytes (the early check of its rules, netzip_read without local headers). */
static int cd_pread(void *ctx, void *buf, size_t n, uint64_t at) {
    const CArc *a = ctx;
    uint8_t *p = buf;
    if (at > a->size || n > a->size - at) return 0;
    /* (the bytes before the directory are not here: zeros, which hold no end record; the end's search reads up to
       64 KiB before the end) */
    if (at < a->cd_off) {
        size_t z = a->cd_off - at < n ? (size_t)(a->cd_off - at) : n;
        memset(p, 0, z);
        p += z, at += z, n -= z;
    }
    if (n) memcpy(p, a->cd_mem + (at - a->cd_off), n);
    return 1;
}

/* The archive's download begun: its part (a download that stopped goes on), the stream of its pieces to receive (the
   directory's first). 0 refused. */
static int arc_begin(CArc *a, int index) {
    char part[PATH_CAP], done[PATH_CAP], dir[PATH_CAP];
    ArcJournal j;
    NetDlRange *r;
    uint32_t k, wn = 0;
    int rn = 0;
    snprintf(dir, sizeof(dir), "%s/Mods/Downloading", C.root);
    make_dirs(dir);
    arc_paths(a, part, done);
    a->fd = -1;
    a->rfd = -1;
    if (a->done0 && arc_journal_read(a, &j)) {
        a->fd = plat_open(part, PLAT_O_WRITE | PLAT_O_CREATE);
        a->i = j.done;
        a->whole = j.whole;
        a->jdone = j.done;
        a->jwhole = j.whole;
        if (a->fd >= 0) plat_seek(a->fd, (int64_t)a->rec[a->i].off, PLAT_SEEK_SET);
        __atomic_add_fetch(&C.done_bytes, a->rec[a->i].off, __ATOMIC_RELAXED);
    } else {
        plat_remove(done);
        a->fd = plat_open(part, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
        a->i = 0;
        a->jdone = 0;
        net_sha256_init(&a->whole);
    }
    if (a->fd < 0) {
        arc_refuse(a, "its part could not be written in Mods/Downloading");
        return 0;
    }
    a->off_in = 0;
    net_sha256_init(&a->piece);
    a->cd_len = a->size - a->cd_off;
    a->cd_mem = a->cd_len <= (64u << 20) ? xmalloc((size_t)a->cd_len) : 0;
    a->cd_got = 0;
    a->cd_checked = !a->cd_mem;
    a->fifo = xmalloc(ARC_FIFO);
    a->fifo_r = a->fifo_w = 0;
    /* the stream's order: the directory's pieces, then the others to receive from i on, in the file's order */
    a->want = xmalloc(sizeof(uint32_t) * a->n);
    for (k = a->i; k < a->n; k++)
        if (a->rec[k].off >= a->cd_off) a->want[wn++] = k;
    for (k = a->i; k < a->n; k++)
        if (a->rec[k].off < a->cd_off && a->src[k] < 0) a->want[wn++] = k;
    a->want_n = wn;
    a->want_k = 0;
    a->want_off = 0;
    r = xmalloc(sizeof(NetDlRange) * (wn ? wn : 1));
    for (k = 0; k < wn; k++) {
        if (rn && r[rn - 1].first + r[rn - 1].count == a->want[k]) r[rn - 1].count++;
        else r[rn].first = a->want[k], r[rn].count = 1, rn++;
    }
    a->wbusy = a->wdone = 0;
    a->werr[0] = 0;
    thread_mutex_lock(&C.wlock);
    a->state = CA_GET;
    C.wcur = index;
    thread_mutex_unlock(&C.wlock);
    a->t0 = thread_now_s();
    netdl_say("netdl: FILE_TRANSFER: Requesting %u of the %u pieces of the archive %s from server (%.1f MiB; %.1f MiB from this machine%s)", wn,
        a->n, a->name, (double)a->need / 1048576.0, (double)a->kept / 1048576.0, a->i ? ", going on where its download stopped" : "");
    if (rn > NET_DL_LIST_PARTS * NET_DL_RANGES) {
        free(r);
        arc_refuse(a, "too many runs of pieces to ask");
        return 0;
    }
    if (wn) arc_stream_new(NET_GET_PIECES, index, r, rn);
    free(r);
    return 1;
}

/* The archive written in its file's order, a slice of *budget bytes at most: each piece from its source (this
   machine's copy, the directory's bytes received first, the stream's other bytes in the FIFO), hashed, written; a
   piece checked against its SHA-256 at its last byte, the whole file at the end, then its rules on the whole file, then
   its name in Mods. 1 the archive is over (done or refused), 0 more to come. */
/* The archive's pieces written in its file's order, a slice of *budget bytes at most (the writer thread, or the frame
   without it): each from its source (this machine's copy, the directory's bytes received first, the stream's other bytes
   in the FIFO up to fifo_w), hashed, written, checked against its SHA-256 at its last byte; the journal every second. No
   log here: what goes wrong is werr, the end is wdone (the whole file's SHA-256 in wsha). */
static void arc_work(CArc *a, uint64_t *budget, uint64_t fifo_w, uint64_t *fifo_r) {
    static uint8_t wbuf[1u << 20];
    uint64_t written = 0;
    while (a->i < a->n && *budget > 0 && !a->werr[0]) {
        const NetArcRec *r = &a->rec[a->i];
        uint64_t left = r->len - a->off_in;
        size_t n = left < sizeof(wbuf) ? (size_t)left : sizeof(wbuf);
        const uint8_t *p = wbuf;
        if (r->off >= a->cd_off && a->cd_mem) {
            if (!a->cd_checked) break;
            p = a->cd_mem + (r->off - a->cd_off) + a->off_in;
        } else if (a->src[a->i] >= 0) {
            struct CIdx *x = &C.idx[a->src[a->i]];
            if (x->fd < 0) x->fd = plat_open(x->map.path, PLAT_O_READ);
            if (x->fd < 0 || plat_pread(x->fd, wbuf, n, a->src_off[a->i] + a->off_in) != (int)n) {
                str_copy(a->werr, sizeof(a->werr), "a piece of this machine's archives could not be read again");
                break;
            }
        } else {
            size_t have = (size_t)(fifo_w - *fifo_r), at;
            if (have == 0) break;
            if (n > have) n = have;
            at = (size_t)(*fifo_r % ARC_FIFO);
            if (n > ARC_FIFO - at) n = ARC_FIFO - at;
            p = a->fifo + at;
        }
        if (n > *budget) n = (size_t)*budget;
        if (plat_write(a->fd, p, n) != (int)n) {
            str_copy(a->werr, sizeof(a->werr), "its part could not be written");
            break;
        }
        net_sha256_add(&a->whole, p, n);
        net_sha256_add(&a->piece, p, n);
        if (a->src[a->i] < 0 && !(r->off >= a->cd_off && a->cd_mem)) *fifo_r += n;
        a->off_in += n;
        *budget -= n;
        written += n;
        if (a->off_in == r->len) {
            uint8_t sha[32];
            net_sha256_end(&a->piece, sha);
            net_sha256_init(&a->piece);
            if (memcmp(sha, r->sha, 32) != 0) {
                snprintf(a->werr, sizeof(a->werr), "its piece %u (byte %llu) differs from its map's SHA-256", a->i, (unsigned long long)r->off);
                break;
            }
            a->i++;
            a->off_in = 0;
            a->jdone = a->i;
            a->jwhole = a->whole;
            if (thread_now_s() - a->jt > 1.0) {
                a->jt = thread_now_s();
                arc_journal_write(a);
            }
        }
    }
    __atomic_add_fetch(&C.done_bytes, written, __ATOMIC_RELAXED);
    if (a->i == a->n && !a->wdone && !a->werr[0]) {
        net_sha256_end(&a->whole, a->wsha);
        a->wdone = 1;
    }
}

/* A member of this machine's archives whose pieces may be the server's: its compressed size one of theirs (isize). */
static int idx_keep(const NetZipMember *zm, void *ctx) {
    (void)ctx;
    return u64_has(C.isize, C.isize_n, zm->csize);
}

/* The indexer thread: every zip of the Mods folder, its top and its categories (modplace.h), mapped (its pieces'
   SHA-256, the layout alone, strict 0): read from the cache of the maps when it was made before, else only its members
   that idx_keep takes (netarc_map_some). idone once all are. */
static void indexer_main(void *arg) {
    char dir[PATH_CAP];
    PlatDirEntry e;
    int d, n = 0, k, p, cached = 0;
    (void)arg;
    for (p = 0; p < MOD_PLACES; p++) {
        if (p) snprintf(dir, sizeof(dir), "%s/Mods/%s", C.root, mod_place(p));
        else snprintf(dir, sizeof(dir), "%s/Mods", C.root);
        d = plat_dir_open(dir);
        if (d < 0) continue;
        while (n < IDX_MAX && plat_dir_read(d, &e) > 0) {
            size_t len = strlen(e.name);
            if (e.st.is_dir || len < 5 || strcasecmp(e.name + len - 4, ".zip") != 0) continue;
            C.idx[n].fd = -1;
            snprintf(C.idx[n].map.path, sizeof(C.idx[n].map.path), "%s/%s", dir, e.name);
            n++;
        }
        plat_dir_close(d);
    }
    __atomic_store_n(&C.ilisted, n, __ATOMIC_RELAXED);
    for (k = 0; k < n && C.irun; k++) {
        NetArcMap *m = &C.idx[k].map;
        char path[PATH_CAP];
        str_copy(path, sizeof(path), m->path);
        if (netarc_map_cached(m, path, 0)) cached++;
        else netarc_map_some(m, idx_keep, 0, &C.irun);
        C.idx[k].fd = -1;
        __atomic_store_n(&C.imapped, k + 1, __ATOMIC_RELAXED);
    }
    thread_mutex_lock(&C.wlock);
    C.idx_n = n;
    C.idx_cached = cached;
    C.idone = 1;
    thread_mutex_unlock(&C.wlock);
}

/* 1 once every archive to download has its map here, one of them at least waiting for its plan (CA_DIGEST). */
int maps_here(void) {
    int a, some = 0;
    for (a = 0; a < C.arcs_total; a++) {
        if (C.arc[a].wanted && (C.arc[a].state == CA_NONE || C.arc[a].state == CA_MAP)) return 0;
        some |= C.arc[a].state == CA_DIGEST;
    }
    return some;
}

/* The index begun (maps_here): the compressed sizes of the server's members first, from the maps (a member's data: the
   DATA pieces after its local header), sorted, each once; then the indexer thread (none without the writer's thread,
   which takes the pieces from this machine's archives: everything then comes from the server). */
void idx_start(double now) {
    uint32_t total = 0, k;
    int a, n = 0, i;
    C.istarted = 1;
    C.idx_t0 = now;
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].state == CA_DIGEST) total += C.arc[a].n;
    C.isize = xmalloc(sizeof(uint64_t) * (total ? total : 1));
    for (a = 0; a < C.arcs_total; a++) {
        const CArc *x = &C.arc[a];
        if (x->state != CA_DIGEST) continue;
        for (k = 0; k < x->n;) {
            uint64_t size = 0;
            if (x->rec[k++].kind != NETZIP_HEAD) continue;
            while (k < x->n && x->rec[k].kind == NETZIP_DATA) size += x->rec[k++].len;
            C.isize[n++] = size;
        }
    }
    qsort(C.isize, (size_t)n, sizeof(uint64_t), cmp_u64);
    for (i = 0, C.isize_n = 0; i < n; i++)
        if (!C.isize_n || C.isize[C.isize_n - 1] != C.isize[i]) C.isize[C.isize_n++] = C.isize[i];
    if (!C.wthreaded) {
        C.idone = 1;
        return;
    }
    C.idx = xmalloc(sizeof(*C.idx) * IDX_MAX);
    memset(C.idx, 0, sizeof(*C.idx) * IDX_MAX);
    C.irun = 1;
    /* (below the game's threads: a download never takes a frame's time) */
    C.ithreaded = thread_create_prio(&C.indexer, "netdl indexer", indexer_main, 0, THREAD_CORE_ANY, 256 * 1024,
                                     THREAD_PRIO_BACKGROUND) == 0;
    if (!C.ithreaded) C.irun = 0, C.idone = 1;
}

/* The writer thread: the current archive's pieces, 16 MiB at a time, the FIFO's ends taken and given back under wlock. */
void writer_main(void *arg) {
    (void)arg;
    while (C.wrun) {
        CArc *a = 0;
        uint64_t fifo_w = 0, fifo_r = 0, budget = 16u << 20, before;
        thread_mutex_lock(&C.wlock);
        if (C.wcur >= 0 && C.wcur < NET_DL_ARCS) {
            a = &C.arc[C.wcur];
            if (a->state != CA_GET || a->wdone || a->werr[0] || a->fd < 0) a = 0;
        }
        if (a) {
            a->wbusy = 1;
            fifo_w = a->fifo_w;
            fifo_r = a->fifo_r;
        }
        thread_mutex_unlock(&C.wlock);
        if (!a) {
            thread_sleep_us(2000);
            continue;
        }
        before = budget;
        arc_work(a, &budget, fifo_w, &fifo_r);
        thread_mutex_lock(&C.wlock);
        a->fifo_r = fifo_r;
        a->wbusy = 0;
        thread_mutex_unlock(&C.wlock);
        if (budget == before) thread_sleep_us(500);
    }
}

/* The writer let go of an archive (its refusal, its end, the client's stop): it waits until the thread is out of it. */
static void writer_release(void) {
    int busy = 1;
    if (!C.wthreaded) return;
    while (busy) {
        thread_mutex_lock(&C.wlock);
        busy = C.wcur >= 0 && C.wcur < NET_DL_ARCS && C.arc[C.wcur].wbusy;
        if (!busy) C.wcur = -1;
        thread_mutex_unlock(&C.wlock);
        if (busy) thread_sleep_us(200);
    }
}

/* The archive's end on the main thread: what the writer found wrong refused; else, once it is done, the whole file's
   SHA-256, then its rules on the whole file, then its name in Mods. 1 the archive is over (done or refused). */
static int arc_step(CArc *a, uint64_t *budget) {
    int over;
    if (!C.wthreaded) {
        uint64_t fifo_r = a->fifo_r;
        arc_work(a, budget, a->fifo_w, &fifo_r);
        a->fifo_r = fifo_r;
    }
    thread_mutex_lock(&C.wlock);
    over = a->wdone || a->werr[0];
    thread_mutex_unlock(&C.wlock);
    if (!over) return 0;
    writer_release();
    if (a->werr[0]) {
        arc_refuse(a, a->werr);
        return 1;
    }
    if (a->i < a->n) return 0;
    {
        /* the whole file: its SHA-256, then its rules with each member's local header, then its name in Mods */
        char part[PATH_CAP], done[PATH_CAP], final[PATH_CAP], why[160];
        uint8_t sha[32];
        NetZip z;
        NetZipIo io;
        int r, rfd;
        arc_paths(a, part, done);
        memcpy(sha, a->wsha, 32);
        {
            int x;
            for (x = 0; C.idx && x < C.idx_n; x++)
                if (C.idx[x].fd >= 0) plat_close(C.idx[x].fd), C.idx[x].fd = -1;
        }
        plat_close(a->fd);
        a->fd = -1;
        if (a->rfd >= 0) plat_close(a->rfd);
        a->rfd = -1;
        if (memcmp(sha, a->sha, 32) != 0) {
            arc_refuse(a, "the whole file's SHA-256 differs from the one announced");
            plat_remove(part);
            plat_remove(done);
            return 1;
        }
        rfd = plat_open(part, PLAT_O_READ);
        io.ctx = &rfd;
        io.pread = netarc_fd_pread;
        io.size = a->size;
        r = rfd >= 0 ? netzip_read(&io, 1, 1, &z, why, sizeof(why)) : NETZIP_REFUSED;
        if (rfd >= 0) plat_close(rfd);
        netzip_free(&z);
        if (r != NETZIP_OK) {
            char w[200];
            snprintf(w, sizeof(w), "%s %s", r == NETZIP_PROGRAM ? "it holds a program:" : "its layout:", rfd < 0 ? "it cannot be read" : why);
            arc_refuse(a, w);
            plat_remove(part);
            plat_remove(done);
            return 1;
        }
        snprintf(final, sizeof(final), "%s/Mods/%s", C.root, a->rel);
        plat_remove(done);
        if (strchr(a->rel, '/')) {
            /* (a server's copy under Mods/Servers: the port's own folder; one left there that is not the same goes) */
            char dir[PATH_CAP], *slash;
            str_copy(dir, sizeof(dir), final);
            slash = strrchr(dir, '/');
            if (slash) *slash = 0;
            make_dirs(dir);
            plat_remove(final);
        }
        if (plat_rename(part, final) != 0) {
            arc_refuse(a, "it could not take its name in Mods");
            return 1;
        }
        {
            double dt = thread_now_s() - a->t0;
            netdl_say("netdl: the archive %s kept as %s, the same as the server's (SHA-256 %02x%02x%02x%02x... checked, its %u pieces checked, its "
                "layout and its members' rules checked): %.1f MiB received, %.1f MiB from this machine, in %.1f s (%.2f MiB/s received)",
                a->name, final, a->sha[0], a->sha[1], a->sha[2], a->sha[3], a->n, (double)a->need / 1048576.0, (double)a->kept / 1048576.0, dt,
                dt > 0 ? (double)a->need / 1048576.0 / dt : 0.0);
        }
        /* (a copy kept apart under Mods/Servers: its note, which archive, which server, read now: srvcopy.h) */
        if (strchr(a->rel, '/')) srvcopy_made(C.root, a->rel, C.server, g_netdl_log);
        a->state = CA_DONE;
        g_added = 1;
        return 1;
    }
}

/* A segment of an archive's stream (its map, or its pieces), in order. 0 refused (the caller drops the stream). */
int arc_data(CArc *a, const NetFlowSlot *s, const uint8_t *b) {
    if (C.smode == NET_GET_DIR) {
        /* protocol 22: an archive's directory (its bytes to the file's end), in order */
        if (s->item != NET_DL_ITEMS + C.sarc || s->file != 0 || s->offset != a->dir_got || a->dir_got + s->len > a->dirlen || !a->dir) return 0;
        memcpy(a->dir + a->dir_got, b, s->len);
        a->dir_got += s->len;
        C.flow_bytes += s->len;
        C.t0 = thread_now_s();
        if (a->dir_got == a->dirlen) {
            client_ack(C.t0);
            client_stop_stream();
            C.smode = NET_GET_FILES;
            diff_plan(a, C.sarc, 0);
        }
        return 1;
    }
    if (C.smode == NET_GET_MAP) {
        if (s->item != NET_DL_ITEMS + C.sarc || s->file != 0 || s->offset != a->blob_got || a->blob_got + s->len > a->blob_n) return 0;
        memcpy(a->blob + a->blob_got, b, s->len);
        a->blob_got += s->len;
        C.flow_bytes += s->len;
        if (a->blob_got == a->blob_n) arc_map_done(a);
        return 1;
    }
    if (a->want_k >= a->want_n) return 0;
    {
        uint32_t k = a->want[a->want_k];
        const NetArcRec *r = &a->rec[k];
        if (s->item != NET_DL_ITEMS + C.sarc || s->file != k || s->offset != a->want_off || a->want_off + s->len > r->len) return 0;
        if (r->off >= a->cd_off && a->cd_mem) {
            memcpy(a->cd_mem + (r->off - a->cd_off) + a->want_off, b, s->len);
            a->cd_got += s->len;
            if (a->cd_got == a->cd_len && !a->cd_checked) {
                /* the directory's rules on its bytes, before the rest comes: names, sizes, ratio, programs */
                NetZip z;
                NetZipIo io;
                char why[160];
                int rr;
                io.ctx = a;
                io.pread = cd_pread;
                io.size = a->size;
                rr = netzip_read(&io, 0, 1, &z, why, sizeof(why));
                netzip_free(&z);
                if (rr != NETZIP_OK) {
                    char w[200];
                    snprintf(w, sizeof(w), "%s %s (seen in its directory, before the rest came)", rr == NETZIP_PROGRAM ? "it holds a program:" : "",
                             why);
                    arc_refuse(a, w);
                    return 0;
                }
                a->cd_checked = 1;
                netdl_say("netdl: the archive %s: its directory's rules checked on its bytes (%.1f KiB), before the rest", a->name,
                    (double)a->cd_len / 1024.0);
            }
        } else {
            size_t at = a->fifo_w % ARC_FIFO, first = ARC_FIFO - at < s->len ? ARC_FIFO - at : s->len;
            memcpy(a->fifo + at, b, first);
            if (first < s->len) memcpy(a->fifo, b + first, s->len - first);
            thread_mutex_lock(&C.wlock);
            a->fifo_w += s->len;
            thread_mutex_unlock(&C.wlock);
        }
        a->want_off += s->len;
        C.flow_bytes += s->len;
        if (a->want_off == r->len) {
            a->want_k++;
            a->want_off = 0;
        }
    }
    return 1;
}

/* The archives' downloads, before the items' files: the current one stepped; the next begun. 1 while one runs. */
int arc_advance(double now, uint64_t budget) {
    for (;;) {
        CArc *a = C.acur >= 0 && C.acur < C.arcs_total ? &C.arc[C.acur] : 0;
        if (a && a->state == CA_GET) {
            if (!arc_step(a, &budget)) return 1;
            if (C.stream) client_ack(now);
            client_stop_stream();
            C.smode = 0;
            free(a->fifo);
            a->fifo = 0;
            free(a->cd_mem);
            a->cd_mem = 0;
            C.last_t = now;
        }
        do {
            C.acur++;
        } while (C.acur < C.arcs_total && !(C.arc[C.acur].wanted && C.arc[C.acur].state == CA_PLANNED));
        if (C.acur >= C.arcs_total) return 0;
        if (!arc_begin(&C.arc[C.acur], C.acur)) continue;
        C.last_t = now;
    }
}
