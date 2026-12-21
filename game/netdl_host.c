/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The downloads' server: a server's archive read from its directory alone (protocol 22), the items it offers, their
   hashes and credits, the streams it sends, its threads that hash and send, and its frame. */

#include "netdl.h"

#include "common.h"
#include "fsutil.h"
#include "modarc.h"
#include "modfs.h"
#include "netarc.h"
#include "netdl_internal.h"
#include "netflow.h"
#include "nethash.h"
#include "netrel.h"
#include "netwire.h"
#include "plat.h"
#include "port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

/* Half the reliable window is kept for the session's own messages. */
#define NET_REL_HALF (NET_REL_WINDOW / 2)

static void sender_main(void *arg);
static void hasher_main(void *arg);

static void host_drop(int peer);

static void host_items(const char *rfm_path, const char *gdb_path, const char *const *veh_paths, int n);
static void host_in(int peer, const NetFiles *f);

static double host_frame(int peer, double now, int quiet);

/* ---- protocol 22: a server's archive read from its directory alone (docs/MULTIPLAYER.md, "Same name, other content") ----
   An archive the server cannot send whole (a program in it, its layout) is still known by its central directory: each
   member's place, sizes, CRC-32, method and name, and from the name the path the session reads it at (the archive's
   mounts, modarc.h arc_mounts and arc_map, as modfs.c mounts it). The server makes this table from its own file, the
   client from the bytes the server sent (their SHA-256 the fingerprint's); both the same function on the same bytes, so
   that a member is named by its place in the directory. */

void dirtab_free(DirTab *t) {
    free(t->m);
    free(t->pool);
    memset(t, 0, sizeof(*t));
}

typedef struct DirIo {
    const uint8_t *blob;
    uint64_t at;
    size_t len;
} DirIo;

static int dirio_pread(void *ctx, void *buf, size_t n, uint64_t at) {
    const DirIo *d = ctx;
    uint8_t *p = buf;
    if (at > d->at + d->len || n > d->at + d->len - at) return 0;
    if (at < d->at) {
        size_t z = d->at - at < n ? (size_t)(d->at - at) : n;
        memset(p, 0, z);
        p += z, at += z, n -= z;
    }
    if (n) memcpy(p, d->blob + (at - d->at), n);
    return 1;
}

typedef struct LhIdx {
    uint64_t lh;
    int i;
} LhIdx;
static int lh_cmp(const void *x, const void *y) {
    const LhIdx *a = x, *b = y;
    return a->lh < b->lh ? -1 : a->lh > b->lh;
}

/* (the members of one path: the last in the directory's order is the one the session reads, modfs_rules.c
   mount_entries) */
typedef struct PathIdx {
    const char *p;
    int i;
} PathIdx;
static int path_order(const void *x, const void *y) {
    const PathIdx *a = x, *b = y;
    int c = name_fs_cmp(a->p, b->p);
    return c ? c : (a->i < b->i ? -1 : a->i > b->i);
}

/* Whether a member of that path, sizes and method may travel (DM_OK), is of a type the port reads that cannot (DM_HELD:
   its name off the rules, its size over its type's limit, a method the port does not read), or is off the allow-list
   (DM_OFF: a program, a type the port does not read). */
static int dir_sendable(const char *path, const DMem *m) {
    char norm[NET_DL_PATH + 1], why[96];
    if (!netdl_type_limit(path, 0)) return DM_OFF;
    if (!path_check(path, norm, sizeof(norm), why, sizeof(why), 1) || strcmp(norm, path) != 0) return DM_HELD;
    if (m->usize > netdl_type_limit(path, 0) || m->usize > NET_DL_MAX_BYTES || m->csize > NET_DL_MAX_BYTES) return DM_HELD;
    if ((m->method != NET_WIRE_STORED && m->method != NET_WIRE_DEFLATE) || !net_dl_sizes_ok(m->method, m->usize, m->csize)) return DM_HELD;
    return DM_OK;
}

/* The table of an archive (its file name `name`, its size) from its directory's bytes (blob: its len last bytes):
   netzip_dir's checks, then each member's path as modfs.c mounts it. 1 made; 0 refused (why). */
int dir_table(const uint8_t *blob, size_t len, uint64_t size, const char *name, DirTab *t, char *why, size_t wcap) {
    NetZip z;
    ArcList l;
    ArcMount mounts[ARC_MOUNTS_MAX];
    DirIo d;
    ArcIo io;
    LhIdx *by = 0;
    PathIdx *ord = 0;
    int r, i, nm, n;
    char stem[NET_DL_NAME + 1], err[160], *dot;
    memset(t, 0, sizeof(*t));
    r = netzip_dir(blob, len, size, &z, why, wcap);
    if (r == NETZIP_REFUSED) return 0;
    d.blob = blob;
    d.at = size - len;
    d.len = len;
    io.ctx = &d;
    io.pread = dirio_pread;
    io.size = size;
    if (!arc_list_zip(&l, &io, err, sizeof(err))) {
        netzip_free(&z);
        if (why && wcap) snprintf(why, wcap, "its directory's names cannot be read (%s)", err);
        return 0;
    }
    t->m = xmalloc(sizeof(DMem) * (size_t)(z.n ? z.n : 1));
    memset(t->m, 0, sizeof(DMem) * (size_t)(z.n ? z.n : 1));
    t->n = z.n;
    t->size = size;
    t->cd_off = z.cd_off;
    str_copy(t->program, sizeof(t->program), z.program);
    t->pool_cap = 4096;
    t->pool = xmalloc(t->pool_cap);
    t->pool[0] = 0;
    t->pool_n = 1;
    by = xmalloc(sizeof(LhIdx) * (size_t)(z.n ? z.n : 1));
    for (i = 0; i < z.n; i++) {
        t->m[i].lh = z.m[i].lh;
        t->m[i].csize = z.m[i].csize;
        t->m[i].usize = z.m[i].usize;
        t->m[i].crc = z.m[i].crc;
        t->m[i].method = z.m[i].method;
        by[i].lh = z.m[i].lh;
        by[i].i = i;
    }
    qsort(by, (size_t)z.n, sizeof(LhIdx), lh_cmp);
    str_copy(stem, sizeof(stem), name);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    nm = arc_mounts(&l, stem, mounts, ARC_MOUNTS_MAX);
    for (i = 0; i < l.n; i++) {
        const ArcEntry *e = &l.e[i];
        LhIdx key, *hit;
        char rel[PATH_CAP];
        size_t rl;
        if (e->is_dir || (l.nover && arc_over(&l, i))) continue;
        key.lh = e->at;
        hit = bsearch(&key, by, (size_t)z.n, sizeof(LhIdx), lh_cmp);
        /* (both readings of the same bytes: one member each, the same sizes and CRC-32) */
        if (!hit || t->m[hit->i].usize != e->size || t->m[hit->i].crc != e->crc || t->m[hit->i].path) {
            if (why && wcap) str_copy(why, wcap, "its directory's two readings differ");
            arc_list_free(&l);
            netzip_free(&z);
            free(by);
            dirtab_free(t);
            return 0;
        }
        if (!nm || !arc_map(mounts, nm, e->name, rel, sizeof(rel))) continue;
        rl = strlen(rel);
        if (t->pool_n + rl + 1 > t->pool_cap) {
            while (t->pool_n + rl + 1 > t->pool_cap) t->pool_cap *= 2;
            t->pool = xrealloc(t->pool, t->pool_cap);
        }
        memcpy(t->pool + t->pool_n, rel, rl + 1);
        t->m[hit->i].path = (uint32_t)t->pool_n;
        t->pool_n += rl + 1;
        t->m[hit->i].game = strncasecmp(rel, "GameData/", 9) == 0 || strncasecmp(rel, "rFm/", 4) == 0;
    }
    arc_list_free(&l);
    netzip_free(&z);
    free(by);
    /* one member a path: the last in the directory's order (the others are not read) */
    ord = xmalloc(sizeof(PathIdx) * (size_t)(t->n ? t->n : 1));
    for (i = n = 0; i < t->n; i++)
        if (t->m[i].path) ord[n].p = t->pool + t->m[i].path, ord[n++].i = i;
    qsort(ord, (size_t)n, sizeof(PathIdx), path_order);
    for (i = 0; i + 1 < n; i++)
        if (name_fs_cmp(ord[i].p, ord[i + 1].p) == 0) t->m[ord[i].i].path = 0, t->m[ord[i].i].game = 0;
    free(ord);
    for (i = 0; i < t->n; i++)
        if (t->m[i].path) t->m[i].send = (uint8_t)dir_sendable(t->pool + t->m[i].path, &t->m[i]);
    return 1;
}

/* The key of a table's member for a view (modfs.h modfs_keep_key). */
static uint64_t dm_key(const DirTab *t, int i) {
    return modfs_keep_key(t->pool + t->m[i].path, t->m[i].usize, t->m[i].crc);
}

/* ---- the server ---- */

typedef struct Item {
    int kind;
    char key[PATH_CAP];       /* the key file's full path */
    char name[NET_DL_NAME + 1];
    int walked, hashed;
    NetDlEntry *e;
    int8_t *src;              /* per entry: its zip's index in H.arc when it travels deflated (NET_WIRE_DEFLATE), -1 */
    uint64_t *src_at;         /* its compressed bytes' first byte in that zip */
    /* the hashing under way (item_hash: a slice of bytes a frame): the entry, its handle, what it read, its sums; a zip's
       deflated member is read as its compressed bytes and inflated here (netwire.h), never unpacked into the cache */
    int hashing, hash_k, hash_fd, hash_deflated;
    uint64_t hash_got;
    double hash_t0, hash_us;
    NetSha256 hash_sha;
    uLong hash_crc;
    NetWire hash_w;
    ModfsRaw hash_raw;
    int n, cap;
    uint64_t bytes;
    char authors[NET_DL_TEXT + 1], source[NET_DL_TEXT + 1];
    /* protocol 21: its files of a type the port reads (on the allow-list) that cannot be sent (a name off the rules, a
       size over its type's limit): their count and the first one, said in its credit (a client that needs the item
       refuses the join: docs/MULTIPLAYER.md, "Same name, other content") */
    int held;
    char held_text[NET_DL_TEXT + 1];
    /* protocol 22: a part of an archive's members a client asked (MEMBERS), its own (HostPeer.chunk): its entries the
       members' paths, sizes, CRC-32 and methods from the archive's directory, each read where it is (src: its zip in
       H.arc, raw_lh: its local header there) and travelling as the zip holds it; never walked */
    int chunk, arc;
    uint64_t *raw_lh;
} Item;

typedef struct HostPeer {
    int on;
    int offer_next;              /* the next item of the offer to send, -1 sent */
    int queue[NET_DL_IDS], qn;   /* the items whose manifests are to send, in order (protocol 22: its parts' too) */
    /* protocol 22: the parts of the archives' members it asked (MEMBERS: NET_DL_CHUNK0 + c), the one being received */
    Item *chunk[NET_DL_CHUNKS];
    NetDlRange *m_ranges;
    int m_rn, m_item, m_arc, m_parts, m_got;
    int man_file;                /* the next file of the first one's manifest (-1: its credit first) */
    /* The stream (netflow.h): the files of one item the client asked (GET), read in the list's order. */
    int s_on;                    /* 1 the list whole and the stream running */
    int s_mode;                  /* NET_GET_FILES an item's files, NET_GET_PIECES an archive's pieces, NET_GET_MAP its map */
    NetDlRange *s_ranges;        /* PIECES: the runs of pieces asked */
    int s_rn, s_r;               /* their count, the run being read */
    uint32_t s_piece;            /* the piece being read */
    int s_live;                  /* an element is being read */
    uint32_t arc_sent;           /* the archives announced to it (bit a) */
    int s_item, s_parts, s_got;  /* the list's item, its parts, the parts received */
    uint16_t s_stream;
    uint16_t *s_list;            /* NET_DL_FILES indices of the item's manifest */
    int s_n;
    int s_k;                     /* the list's file being read */
    uint64_t s_off, s_first;     /* its next byte on the way; the first file's first byte */
    uint64_t s_base;             /* where its bytes on the way start in the file opened (a zip's member, a piece: in the zip) */
    uint32_t s_rate;             /* the client's ceiling, B/s (0 none) */
    int fd;                      /* the file being read, -1 none */
    uint8_t *rbuf;               /* its bytes read ahead */
    uint64_t rbuf_at;
    int rbuf_n;
    int racing;                  /* the client's last acknowledgement: it drives */
    int quiet;                   /* the stream discreet (a race on either machine): the sender's per-tick cap */
    int s_error;                 /* the sender thread could not read a file (3): the main thread refuses and ends */
    NetFlowTx tx;
    NetFlowTx prev;              /* the flow's state the stream before left (its window, round trip, base delay) */
    double prev_t;
    double s_t0, s_log_t, s_ack_t;
    uint64_t s_sent, s_total;
} HostPeer;

#define HOST_ARCS 32
static struct {
    int open, enabled;
    /* the sender thread (netflow.h, paced): the streams' segments between the frames, under the lock that every
       netdl_host_* takes */
    ThreadMutex lock;
    Thread sender, hasher;
    volatile int run, threaded, hashing;
    char root[PATH_CAP];
    NetDlSend send;
    NetDlRoom room;
    NetDlRaw raw;
    char arc[HOST_ARCS][PATH_CAP]; /* the zips the entries' deflated bytes are read from (modfs_member_deflated) */
    int arc_n;
    double hash_t;                 /* the frame of the hashing's slice, its bytes left */
    uint64_t hash_budget;
    /* the archives of the Mods folder that hold the session's items, sent whole (netarc.h): their maps */
    struct HostArc {
        NetArcMap map;
        char name[NET_DL_NAME + 1];
        char path[PATH_CAP];     /* its file (a session's copy is under Mods/Servers: modfs_archive_file) */
        int fp_done, fp_ok;      /* protocol 21: an archive not sent whole known by its size and its directory's SHA-256 too */
        uint64_t fsize;
        uint8_t fcd[32];
        uint64_t items;          /* the items it holds (bit i) */
        int on;
        volatile int busy;       /* the hasher thread is making its map */
        int told;                /* its outcome logged */
        /* protocol 22: not sent whole, its directory's bytes (offered to a client that has another of its name) and its
           table; view: this machine serves a session's archive it joined with as a client and read as that server's
           (a migrated host: the old server's fingerprint and directory, each member from where it is here: msrc, mlh,
           and as that file holds it: mmeth, mcsz, which may be another compression than the old server's) */
        uint8_t *dir;
        size_t dir_n;
        DirTab tab;
        int tab_ok, view;
        int16_t *msrc;
        uint64_t *mlh, *mcsz;
        uint16_t *mmeth;
        char (*vfile)[PATH_CAP];
        int vfile_n;
        char tab_why[160];
    } arcs[NET_DL_ARCS];
    int arcs_n;
    Item item[NET_DL_ITEMS];
    int items;
    HostPeer *peer;
    char replay[PATH_CAP];
} H;
#define HOST_PEERS 104
#define READ_AHEAD (64 * 1024)

static void host_dir_make(struct HostArc *h);

static void item_free(Item *it) {
    if (it->hashing && it->hash_fd >= 0) plat_close(it->hash_fd);
    netwire_free(&it->hash_w);
    free(it->e);
    free(it->src);
    free(it->src_at);
    free(it->raw_lh);
    memset(it, 0, sizeof(*it));
}

static void host_arc_free(struct HostArc *h) {
    netarc_map_free(&h->map);
    free(h->dir);
    dirtab_free(&h->tab);
    free(h->msrc);
    free(h->mlh);
    free(h->mcsz);
    free(h->mmeth);
    free(h->vfile);
    h->dir = 0, h->dir_n = 0, h->msrc = 0, h->mlh = 0, h->mcsz = 0, h->mmeth = 0, h->tab_ok = 0, h->vfile = 0, h->vfile_n = 0;
}

/* An item of a peer's: the session's (H.item), or (protocol 22) a part of an archive's members it asked; 0 none. */
static Item *item_at(HostPeer *p, int id) {
    if (id >= 0 && id < NET_DL_ITEMS) return &H.item[id];
    if (p && id >= NET_DL_CHUNK0 && id < NET_DL_IDS) return p->chunk[id - NET_DL_CHUNK0];
    return 0;
}

void netdl_host_open(const char *root, int enabled, NetDlSend send, NetDlRoom room, NetDlRaw raw, NetDlLog log) {
    int k;
    netdl_host_close();
    g_netdl_log = log;
    H.open = 1;
    H.enabled = enabled;
    str_copy(H.root, sizeof(H.root), root ? root : "");
    H.send = send;
    H.room = room;
    H.raw = raw;
    H.peer = xmalloc(sizeof(HostPeer) * HOST_PEERS);
    memset(H.peer, 0, sizeof(HostPeer) * HOST_PEERS);
    for (k = 0; k < HOST_PEERS; k++) H.peer[k].fd = -1;
    if (thread_mutex_create(&H.lock, "netdl") == 0) {
        H.run = 1;
        /* (below the game's threads: a host who drives while a player downloads loses no frame to it) */
        H.threaded = thread_create_prio(&H.sender, "netdl sender", sender_main, 0, THREAD_CORE_ANY, 256 * 1024,
                                        THREAD_PRIO_BACKGROUND) == 0;
        H.hashing = H.threaded && thread_create_prio(&H.hasher, "netdl hasher", hasher_main, 0, THREAD_CORE_ANY,
                                                     256 * 1024, THREAD_PRIO_BACKGROUND) == 0;
        if (!H.threaded) H.run = 0;
    }
}

void netdl_host_close(void) {
    int k;
    if (H.threaded) {
        H.run = 0;
        thread_join(&H.sender);
        if (H.hashing) thread_join(&H.hasher);
        H.threaded = H.hashing = 0;
    }
    if (H.open) thread_mutex_free(&H.lock);
    if (H.peer)
        for (k = 0; k < HOST_PEERS; k++) host_drop(k);
    for (k = 0; k < NET_DL_ARCS; k++) host_arc_free(&H.arcs[k]);
    free(H.peer);
    for (k = 0; k < NET_DL_ITEMS; k++) item_free(&H.item[k]);
    memset(&H, 0, sizeof(H));
}

/* A path of the server's own files relative to its game folder, made plain ('/' between the parts, no empty, "." or
   ".." part: a car's "SearchPath=<VEHDIR>\Rhez\2005Rhez\" makes "GameData/Vehicles//Rhez/2005Rhez//Rhez.mas", which
   the list's check refuses), 0 when it is not under it. */
static int rel_of(const char *full, char *out, size_t cap) {
    const char *rest = path_under(full, H.root);
    return rest && path_tidy(rest, out, cap);
}

/* A manifest entry's file on the server: the game's folder and its path; the server's replay (REPLAYFILE) is the file the
   server names, wherever its replays are (its own folder: run/ on the PC, not the game's), under "ReplayFridge/<name>". */
static void entry_full(const Item *it, int k, char *out, size_t cap) {
    if (it->kind == NET_DL_REPLAY) str_copy(out, cap, it->key);
    else snprintf(out, cap, "%s/%s", H.root, it->e[k].path);
}

static int item_has(const Item *it, const char *rel) {
    int k;
    for (k = 0; k < it->n; k++)
        if (strcasecmp(it->e[k].path, rel) == 0) return 1;
    return 0;
}

/* A file of the item the port reads that cannot be sent (protocol 21): counted, the first one kept in printable ASCII. */
static void item_held(Item *it, const char *rel, const char *why) {
    if (!it->held++) {
        char *q;
        snprintf(it->held_text, sizeof(it->held_text), "%s (%s)", rel, why);
        for (q = it->held_text; *q; q++)
            if ((unsigned char)*q < 32 || (unsigned char)*q > 126) *q = '?';
    }
}

/* A file of the item: on the allow-list, under the folders a download may write, within its type's limit; else left out
   (logged once for the types a mod should not carry). */
static void item_add(Item *it, const char *full, uint64_t size) {
    char rel[PATH_CAP], norm[NET_DL_PATH + 1], why[96];
    const char *src;
    if (it->n >= NET_DL_FILES || !rel_of(full, rel, sizeof(rel))) return;
    if (!netdl_path_check(rel, norm, sizeof(norm), why, sizeof(why))) {
        netdl_say("netdl: %s: not offered (%s)", rel, why);
        /* (a type on the allow-list is one the port reads: the item holds a file it cannot send) */
        if (netdl_type_limit(rel, 0)) item_held(it, rel, why);
        return;
    }
    if (size > netdl_type_limit(norm, &src)) {
        netdl_say("netdl: %s: not offered (%llu bytes, more than %s)", rel, (unsigned long long)size, src);
        item_held(it, rel, "over its type's limit");
        return;
    }
    if (item_has(it, norm)) return;
    if (it->n == it->cap) {
        it->cap = it->cap ? it->cap * 2 : 64;
        it->e = xrealloc(it->e, sizeof(NetDlEntry) * (size_t)it->cap);
    }
    memset(&it->e[it->n], 0, sizeof(NetDlEntry));
    str_copy(it->e[it->n].path, sizeof(it->e[0].path), norm);
    it->e[it->n].size = size;
    it->bytes += size;
    it->n++;
}

static void dir_add(Item *it, const char *dir, int recurse, int depth) {
    PlatDirEntry ent;
    int d = plat_dir_open(dir);
    if (d < 0) return;
    while (plat_dir_read(d, &ent) > 0) {
        char path[PATH_CAP];
        if (strcmp(ent.name, ".") == 0 || strcmp(ent.name, "..") == 0) continue;
        snprintf(path, sizeof(path), "%s/%s", dir, ent.name);
        if (ent.st.is_dir) {
            if (recurse && depth < 8) dir_add(it, path, 1, depth + 1);
        } else {
            item_add(it, path, ent.st.size);
        }
    }
    plat_dir_close(d);
}

/* The MAS files a car's GEN or a track's SCN names (MASFile=), found from its SearchPath folders (<VEHDIR> the vehicles'
   folder) or the kind's own folder, added when the item's folders do not hold them. */
static void masfiles_add(Item *it, const char *base) {
    int k, n0 = it->n;
    for (k = 0; k < n0; k++) {
        const char *e = ext_of(it->e[k].path);
        char full[PATH_CAP], *text, *line, sp[8][128];
        int nsp = 0, i;
        if (strcasecmp(e, "gen") != 0 && strcasecmp(e, "scn") != 0) continue;
        entry_full(it, k, full, sizeof(full));
        {
            uint8_t *data;
            size_t size;
            if (!read_file(full, &data, &size)) continue;
            text = xmalloc(size + 1);
            memcpy(text, data, size);
            text[size] = 0;
            free(data);
        }
        for (line = text; line && *line;) {
            char *end = strchr(line, '\n'), *v, *c;
            if (end) *end = 0;
            while (*line == ' ' || *line == '\t') line++;
            c = strstr(line, "//");
            if (c) *c = 0;
            v = strchr(line, '=');
            if (v) {
                char val[128];
                size_t n = 0;
                for (v++; *v == ' ' || *v == '\t'; v++) {
                }
                while (*v && *v != '\r' && n + 1 < sizeof(val)) val[n++] = *v++;
                while (n > 0 && (val[n - 1] == ' ' || val[n - 1] == '\t')) n--;
                val[n] = 0;
                if (strncasecmp(line, "SearchPath", 10) == 0 && nsp < 8) {
                    const char *p = val;
                    if (strncasecmp(p, "<VEHDIR>", 8) == 0) p += 8;
                    str_copy(sp[nsp++], sizeof(sp[0]), p);
                } else if (strncasecmp(line, "MASFile", 7) == 0 && val[0]) {
                    PlatStat st;
                    char cand[PATH_CAP];
                    int found = 0;
                    snprintf(cand, sizeof(cand), "%s/%s/%s", H.root, base, val);
                    if (plat_stat(cand, &st) == 0 && !st.is_dir) found = 1;
                    for (i = 0; i < nsp && !found; i++) {
                        snprintf(cand, sizeof(cand), "%s/%s/%s%s%s", H.root, base, sp[i], sp[i][0] ? "/" : "", val);
                        if (plat_stat(cand, &st) == 0 && !st.is_dir) found = 1;
                    }
                    if (found) {
                        char *q;
                        for (q = cand; *q; q++)
                            if (*q == '\\') *q = '/';
                        item_add(it, cand, st.size);
                    }
                }
            }
            line = end ? end + 1 : 0;
        }
        free(text);
    }
}

/* The item's files (netdl.h): the key file's folder and everything below it; the files of each folder above it up to the
   game's vehicles' or locations' folder (a mod's shared files), not their other subfolders; the MAS its GEN or SCN files
   name; an rFm: its file alone. */
static void item_walk(Item *it) {
    char dir[PATH_CAP], rel[PATH_CAP], *slash;
    const char *base;
    if (it->walked) return;
    it->walked = 1;
    if (it->kind == NET_DL_REPLAY) {
        /* REPLAYFILE's symbolic request turned into the server's replay: one entry, its name under ReplayFridge */
        PlatStat st;
        char rel[PATH_CAP], norm[NET_DL_PATH + 1], why[96], name[PATH_CAP];
        const char *src;
        base_of(it->key, name, sizeof(name));
        snprintf(rel, sizeof(rel), "ReplayFridge/%s", name);
        if (plat_stat(it->key, &st) != 0 || st.is_dir) return;
        if (!netdl_path_check(rel, norm, sizeof(norm), why, sizeof(why)) || (uint64_t)st.size > netdl_type_limit(norm, &src)) {
            netdl_say("netdl: the server's replay %s: not offered (%s)", rel, why[0] ? why : "over its type's limit");
            return;
        }
        it->e = xrealloc(it->e, sizeof(NetDlEntry));
        it->cap = 1;
        memset(&it->e[0], 0, sizeof(NetDlEntry));
        str_copy(it->e[0].path, sizeof(it->e[0].path), norm);
        it->e[0].size = (uint64_t)st.size;
        it->bytes = (uint64_t)st.size;
        it->n = 1;
        return;
    }
    if (it->kind == NET_DL_RFM) {
        PlatStat st;
        if (plat_stat(it->key, &st) == 0) item_add(it, it->key, st.size);
        return;
    }
    str_copy(dir, sizeof(dir), it->key);
    slash = strrchr(dir, '/');
    if (!slash) slash = strrchr(dir, '\\');
    if (!slash) return;
    *slash = 0;
    dir_add(it, dir, 1, 0);
    base = it->kind == NET_DL_VEHICLE ? "GameData/Vehicles" : "GameData/Locations";
    while (rel_of(dir, rel, sizeof(rel)) && strncasecmp(rel, base, strlen(base)) == 0 && strlen(rel) > strlen(base)) {
        slash = strrchr(dir, '/');
        if (!slash) slash = strrchr(dir, '\\');
        if (!slash) break;
        *slash = 0;
        if (!rel_of(dir, rel, sizeof(rel)) || strlen(rel) <= strlen(base)) break;
        dir_add(it, dir, 0, 0);
    }
    masfiles_add(it, base);
}

/* A mod's credit from its own files (the author's answer: "its own files are enough, no text of the server's"): the
   rFm's Mod Name, Mod Version and Mod Url; a text file of the item named for it (readme, credits, authors, licence,
   info), its lines that give a credit (author, credit, by, copyright, (c), made, created), the first address in it
   (http, www) as the source. Printable text only, cut to the protocol's field. */
/* A text in another without case (ASCII), 0 none. */
static char *ci_find(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (; *hay; hay++)
        if (strncasecmp(hay, needle, n) == 0) return (char *)hay;
    return 0;
}

static void clean_text(char *s) {
    char *o = s;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        *o++ = c < 32 || c == 127 ? ' ' : (char)c;
    }
    *o = 0;
}

static void append(char *out, size_t cap, const char *sep, const char *text) {
    size_t n = strlen(out);
    if (!text[0] || n + 1 >= cap) return;
    snprintf(out + n, cap - n, "%s%s", n ? sep : "", text);
}

static void item_credit(Item *it) {
    int k;
    it->authors[0] = it->source[0] = 0;
    for (k = 0; k < it->n; k++) {
        const char *e = ext_of(it->e[k].path);
        char full[PATH_CAP], name[128], *line, *text;
        uint8_t *data;
        size_t size;
        int rfm = strcasecmp(e, "rfm") == 0, lines = 0;
        if (!rfm && strcasecmp(e, "txt") != 0) continue;
        base_of(it->e[k].path, name, sizeof(name));
        if (!rfm && !(ci_find(name, "readme") || ci_find(name, "credit") || ci_find(name, "author") ||
                      ci_find(name, "licen") || ci_find(name, "info")))
            continue;
        entry_full(it, k, full, sizeof(full));
        if (!read_file(full, &data, &size)) continue;
        text = xmalloc(size + 1);
        memcpy(text, data, size);
        text[size] = 0;
        free(data);
        for (line = text; line && *line && lines < 4;) {
            char *end = strchr(line, '\n'), *v;
            if (end) *end = 0;
            clean_text(line);
            while (*line == ' ') line++;
            if (rfm) {
                v = strchr(line, '=');
                if (v && (strncasecmp(line, "Mod Name", 8) == 0 || strncasecmp(line, "Mod Version", 11) == 0)) {
                    for (v++; *v == ' '; v++) {
                    }
                    append(it->authors, sizeof(it->authors), " ", v);
                } else if (v && strncasecmp(line, "Mod Url", 7) == 0 && !it->source[0]) {
                    for (v++; *v == ' '; v++) {
                    }
                    str_copy(it->source, sizeof(it->source), v);
                }
            } else {
                char *url = ci_find(line, "http");
                if (!url) url = ci_find(line, "www.");
                if (url && !it->source[0]) {
                    char *q = url;
                    while (*q && *q != ' ') q++;
                    *q = 0;
                    str_copy(it->source, sizeof(it->source), url);
                } else if (ci_find(line, "author") || ci_find(line, "credit") || ci_find(line, " by ") ||
                           strncasecmp(line, "by ", 3) == 0 || ci_find(line, "copyright") || ci_find(line, "(c)") ||
                           ci_find(line, "made") || ci_find(line, "created")) {
                    append(it->authors, sizeof(it->authors), " / ", line);
                    lines++;
                }
            }
            line = end ? end + 1 : 0;
        }
        free(text);
        if (it->authors[0] && it->source[0]) break;
    }
}

/* An entry's hashing begun: a deflated member of a zip of the Mods folder (the very member plat_open reads at its path,
   modfs_member_deflated) read as its compressed bytes where they are, inflated on the way; any other file through
   plat_open. 0: it cannot be opened. */
static int hash_open(Item *it) {
    char full[PATH_CAP];
    int k = it->hash_k;
    it->hash_got = 0;
    it->hash_deflated = 0;
    if (it->chunk) {
        /* protocol 22: the member of the archive where it is (its local header read here: its data's place), its bytes
           as the zip holds them (stored or deflated), checked against the directory's sizes and CRC-32 at the end */
        uint8_t lh[30];
        const NetDlEntry *e = &it->e[k];
        if (it->src[k] < 0 || it->src[k] >= H.arc_n) return 0;
        it->hash_fd = plat_open(H.arc[it->src[k]], PLAT_O_READ);
        if (it->hash_fd < 0) return 0;
        if (plat_pread(it->hash_fd, lh, 30, it->raw_lh[k]) != 30 || lh[0] != 0x50 || lh[1] != 0x4b || lh[2] != 3 || lh[3] != 4 ||
            !netwire_begin(&it->hash_w, e->wire, e->size, e->wsize)) {
            plat_close(it->hash_fd);
            it->hash_fd = -1;
            return 0;
        }
        str_copy(it->hash_raw.archive, sizeof(it->hash_raw.archive), H.arc[it->src[k]]);
        it->hash_raw.at = it->raw_lh[k] + 30 + ((uint64_t)lh[26] | (uint64_t)lh[27] << 8) + ((uint64_t)lh[28] | (uint64_t)lh[29] << 8);
        it->hash_raw.packed = e->wsize;
        it->hash_raw.size = e->size;
        it->hash_raw.crc = e->crc;
        it->hash_deflated = 1;
        return 1;
    }
    entry_full(it, k, full, sizeof(full));
    if (it->kind != NET_DL_REPLAY && modfs_member_deflated(full, &it->hash_raw) &&
        net_dl_sizes_ok(NET_WIRE_DEFLATE, it->hash_raw.size, it->hash_raw.packed) &&
        netwire_begin(&it->hash_w, NET_WIRE_DEFLATE, it->hash_raw.size, it->hash_raw.packed)) {
        it->hash_fd = plat_open(it->hash_raw.archive, PLAT_O_READ);
        it->hash_deflated = it->hash_fd >= 0;
        if (it->hash_fd >= 0) return 1;
        netwire_free(&it->hash_w);
    }
    it->hash_fd = plat_open(full, PLAT_O_READ);
    net_sha256_init(&it->hash_sha);
    it->hash_crc = crc32(0L, Z_NULL, 0);
    return it->hash_fd >= 0;
}

/* An entry's hashing done: its size, SHA-256 and CRC-32, and how its bytes travel: a zip's deflated member as the
   archive holds them, never compressed again, when its inflated bytes are the archive's size and CRC-32 for it and its
   sizes a deflated file's (net_dl_sizes_ok); else its own bytes. 0: the member does not check (its zip is damaged). */
static int hash_close(Item *it) {
    NetDlEntry *e = &it->e[it->hash_k];
    int k = it->hash_k;
    plat_close(it->hash_fd);
    it->hash_fd = -1;
    if (it->chunk) {
        /* protocol 22: the member as the directory gives it (its sizes, method, CRC-32), read where it is */
        uint32_t crc = 0;
        if (!netwire_result(&it->hash_w, e->sha, &crc) || crc != e->crc) return 0;
        it->src_at[k] = it->hash_raw.at;
        return 1;
    }
    it->src[k] = -1;
    it->src_at[k] = 0;
    if (it->hash_deflated) {
        uint32_t crc = 0;
        int a;
        if (!netwire_result(&it->hash_w, e->sha, &crc) || crc != it->hash_raw.crc) return 0;
        e->size = it->hash_raw.size;
        e->crc = crc;
        e->wire = NET_WIRE_STORED;
        e->wsize = e->size;
        for (a = 0; a < H.arc_n && strcmp(H.arc[a], it->hash_raw.archive) != 0; a++) {
        }
        if (a == H.arc_n && H.arc_n < HOST_ARCS) str_copy(H.arc[H.arc_n++], sizeof(H.arc[0]), it->hash_raw.archive);
        if (a < H.arc_n) {
            e->wire = NET_WIRE_DEFLATE;
            e->wsize = it->hash_raw.packed;
            it->src[k] = (int8_t)a;
            it->src_at[k] = it->hash_raw.at;
        } else {
            /* (more zips than the table: its own bytes, read through plat_open, the same content) */
            e->wire = NET_WIRE_STORED;
        }
        return 1;
    }
    net_sha256_end(&it->hash_sha, e->sha);
    e->size = it->hash_got;
    e->crc = (uint32_t)it->hash_crc;
    e->wire = NET_WIRE_STORED;
    e->wsize = e->size;
    return 1;
}

/* An item's manifest made (the SHA-256 of each file, its CRC-32, how its bytes travel), a slice of `budget` bytes of
   content at most a call: the frames of a race stay short while a client asks the files (the hashing of a whole mod in
   one frame stopped the server's frames for 0.4 s, seen). 1 done, 0 not yet, -1 a file that cannot be read. */
static int item_hash(Item *it, uint64_t *budget) {
    int k;
    if (it->hashed) return 1;
    if (!it->hashing) {
        item_walk(it);
        it->src = xrealloc(it->src, sizeof(int8_t) * (size_t)(it->n ? it->n : 1));
        it->src_at = xrealloc(it->src_at, sizeof(uint64_t) * (size_t)(it->n ? it->n : 1));
        it->hashing = 1;
        it->hash_k = 0;
        it->hash_fd = -1;
        it->hash_us = 0;
    }
    {
        uint64_t t0 = thread_now_us();
        while (it->hash_k < it->n) {
            uint8_t buf[65536];
            int r;
            if (*budget == 0) {
                it->hash_us += (double)(thread_now_us() - t0);
                return 0;
            }
            if (it->hash_fd < 0 && !hash_open(it)) return -1;
            if (it->hash_deflated) {
                uint64_t left = it->hash_raw.packed - it->hash_got, out0 = it->hash_w.out, made;
                size_t n = left < sizeof(buf) ? (size_t)left : sizeof(buf);
                r = n ? plat_pread(it->hash_fd, buf, n, it->hash_raw.at + it->hash_got) : 0;
                if (n && (r != (int)n || !netwire_add(&it->hash_w, buf, n))) {
                    netdl_say("netdl: %s: its zip's member does not inflate (%s)", it->e[it->hash_k].path,
                        it->hash_w.why);
                    return -1;
                }
                it->hash_got += n;
                made = it->hash_w.out - out0;
                *budget -= made < *budget ? made : *budget;
                if (it->hash_got < it->hash_raw.packed) continue;
            } else {
                r = plat_read(it->hash_fd, buf, sizeof(buf));
                if (r < 0) return -1;
                if (r > 0) {
                    net_sha256_add(&it->hash_sha, buf, (size_t)r);
                    it->hash_crc = crc32(it->hash_crc, buf, (uInt)r);
                    it->hash_got += (uint64_t)r;
                    *budget -= (uint64_t)r < *budget ? (uint64_t)r : *budget;
                    continue;
                }
            }
            if (!hash_close(it)) {
                netdl_say("netdl: %s: its zip's member does not check (its size or CRC-32)", it->e[it->hash_k].path);
                return -1;
            }
            it->hash_k++;
        }
        it->hash_us += (double)(thread_now_us() - t0);
    }
    it->hashing = 0;
    if (!it->chunk) item_credit(it);
    if (g_test_bad == 2 && it->kind != NET_DL_REPLAY && !it->chunk) {
        /* The test's trapped member (netdl_test 2): the item's deflated file that packs the most announced with a third of
           its compressed bytes' content (sizes a deflated file may have: the manifest takes it), so that its stream
           inflates past what the manifest says, as a trapped archive's. */
        int best = -1;
        for (k = 0; k < it->n; k++)
            if (it->e[k].wire == NET_WIRE_DEFLATE && it->e[k].size > 4 * it->e[k].wsize &&
                (best < 0 || it->e[k].size / it->e[k].wsize > it->e[best].size / it->e[best].wsize))
                best = k;
        if (best >= 0) {
            netdl_say("netdl: test: %s's manifest announces %s as %llu bytes (it inflates to %llu): a trapped member", it->name, it->e[best].path,
                (unsigned long long)(it->e[best].wsize * 3), (unsigned long long)it->e[best].size);
            it->e[best].size = it->e[best].wsize * 3;
        }
    } else if (g_test_bad && g_test_bad < 4 && it->kind != NET_DL_REPLAY && it->n > 0 && !it->chunk) {
        /* The test's forged entry (netdl_test): the items in turn, a path out of the folder, a library, an oversized
           texture, a reserved name. */
        static int turn;
        static const char *const bad[] = {"GameData/Locations/../../../evil.dds", "GameData/Vehicles/evil.dll",
                                          "GameData/Vehicles/rF3/huge.dds", "GameData/Vehicles/CON.veh"};
        int b = turn < 3 ? turn : 3;
        turn++;
        if (it->n == it->cap) {
            it->cap = it->cap ? it->cap * 2 : 64;
            it->e = xrealloc(it->e, sizeof(NetDlEntry) * (size_t)it->cap);
        }
        memset(&it->e[it->n], 0, sizeof(NetDlEntry));
        str_copy(it->e[it->n].path, sizeof(it->e[0].path), bad[b]);
        it->e[it->n].size = it->e[it->n].wsize = b == 2 ? 200ull * 1024 * 1024 : 1000;
        it->src = xrealloc(it->src, sizeof(int8_t) * (size_t)(it->n + 1));
        it->src_at = xrealloc(it->src_at, sizeof(uint64_t) * (size_t)(it->n + 1));
        it->src[it->n] = -1;
        it->src_at[it->n] = 0;
        it->n++;
        netdl_say("netdl: test: %s's manifest gets a forged entry: %s (%llu bytes)", it->name, bad[b], (unsigned long long)it->e[it->n - 1].size);
    }
    it->hashed = 1;
    {
        uint64_t wire = 0;
        int deflated = 0;
        for (k = 0; k < it->n; k++) {
            wire += it->e[k].wsize;
            deflated += it->e[k].wire == NET_WIRE_DEFLATE;
        }
        netdl_say("netdl: the manifest of %s (%s): %d files, %.1f MiB, hashed in %.0f ms of frames; %.1f MiB on the way, %d file(s) as their "
            "zip's deflated bytes; credit \"%s\", source \"%s\"",
            it->name, it->chunk ? "the members of an archive a client asked" : it->kind == NET_DL_RFM ? "series" : it->kind == NET_DL_TRACK ? "track"
                      : it->kind == NET_DL_VEHICLE ? "vehicle" : "replay",
            it->n, (double)it->bytes / 1048576.0, it->hash_us / 1000.0, (double)wire / 1048576.0, deflated, it->authors, it->source);
    }
    return 1;
}

void netdl_host_items(const char *rfm_path, const char *gdb_path, const char *const *veh_paths, int n) {
    if (!H.open) return;
    thread_mutex_lock(&H.lock);
    host_items(rfm_path, gdb_path, veh_paths, n);
    thread_mutex_unlock(&H.lock);
}

static void host_items(const char *rfm_path, const char *gdb_path, const char *const *veh_paths, int n) {
    int k, i;
    for (k = 0; k < REPLAY_ITEM; k++) item_free(&H.item[k]);
    H.items = 0;
    if (rfm_path && rfm_path[0]) {
        Item *it = &H.item[H.items++];
        it->kind = NET_DL_RFM;
        str_copy(it->key, sizeof(it->key), rfm_path);
    }
    if (gdb_path && gdb_path[0]) {
        Item *it = &H.item[H.items++];
        it->kind = NET_DL_TRACK;
        str_copy(it->key, sizeof(it->key), gdb_path);
    }
    for (k = 0; k < n && H.items < REPLAY_ITEM; k++) {
        int dup = 0;
        if (!veh_paths[k] || !veh_paths[k][0]) continue;
        for (i = 0; i < H.items && !dup; i++) dup = strcasecmp(H.item[i].key, veh_paths[k]) == 0;
        if (dup) continue;
        H.item[H.items].kind = NET_DL_VEHICLE;
        str_copy(H.item[H.items].key, sizeof(H.item[0].key), veh_paths[k]);
        H.items++;
    }
    for (k = 0; k < H.items; k++) base_of(H.item[k].key, H.item[k].name, sizeof(H.item[k].name));
    /* The archives that hold them (the archive the port reads each file of an item from, modfs_archive_file: a zip of
       the Mods folder; protocol 21: every file's, not only its key file's): each sent whole, the same as the server's
       (the author's decision); the client reads them first for the session (docs/MULTIPLAYER.md, "Same name, other
       content"). A map already made is kept. */
    for (i = 0; i < H.arcs_n; i++) H.arcs[i].items = 0, H.arcs[i].on = 0;
    for (k = 0; k < H.items; k++) {
        Item *it = &H.item[k];
        int f;
        item_walk(it);
        for (f = -1; f < it->n; f++) {
            char an[256], file[PATH_CAP], full[PATH_CAP];
            size_t len;
            int a;
            if (f < 0) str_copy(full, sizeof(full), it->key);
            else entry_full(it, f, full, sizeof(full));
            if (!modfs_archive_file(full, an, sizeof(an), file, sizeof(file))) continue;
            {
                /* protocol 22, a migrated host: a view's part is its archive's (the old server's, offered as it did) */
                int v = view_of_file(file, 0);
                if (v >= 0) view_names(v, an, sizeof(an), file, sizeof(file));
            }
            if ((len = strlen(an)) < 5 || strcasecmp(an + len - 4, ".zip") != 0) continue;
            for (a = 0; a < H.arcs_n && strcasecmp(H.arcs[a].path, file) != 0; a++) {
            }
            if (a == H.arcs_n) {
                if (H.arcs_n >= NET_DL_ARCS || len > NET_DL_NAME) continue;
                memset(&H.arcs[a], 0, sizeof(H.arcs[a]));
                H.arcs[a].map.fd = -1;
                H.arcs[a].view = view_of_file(file, 1);
                if (H.arcs[a].view >= 0) {
                    /* (never sent whole: this machine's file is not the old server's; its members one by one) */
                    H.arcs[a].map.state = 3;
                    str_copy(H.arcs[a].map.why, sizeof(H.arcs[a].map.why), "read here as the archive of the server this machine joined");
                }
                str_copy(H.arcs[a].name, sizeof(H.arcs[a].name), an);
                str_copy(H.arcs[a].path, sizeof(H.arcs[a].path), file);
                H.arcs_n++;
                /* (a view's directory and members' places made now, on this thread: they come from the client's state) */
                if (H.arcs[a].view >= 0) host_dir_make(&H.arcs[a]);
            }
            H.arcs[a].items |= 1ull << k;
            H.arcs[a].on = 1;
        }
    }
}

/* The maps of the session's archives, a slice a frame (the frame's hashing budget): the layout read and checked
   (netzip.h), each piece's SHA-256 and the whole file's (netarc.h). A test's server (mpdlbad=3) checks the layout
   alone: an archive the client must refuse. */
/* Protocol 22: an archive not sent whole known by its fingerprint and, when its directory is within NET_DL_DIR_MAX, by
   its directory's bytes and table (offered to a client that has another archive of its name); a migrated host's view:
   the old server's, and where each member is here (its parts first, then its own archive: the same path, size and
   CRC-32). On the hasher thread (busy), or in the frame without one. */
typedef struct Src {
    uint64_t key, lh, csize;
    int f, method;
} Src;
static int src_cmp(const void *x, const void *y) {
    const Src *a = x, *b = y;
    if (a->key != b->key) return a->key < b->key ? -1 : 1;
    return a->f < b->f ? -1 : a->f > b->f;
}

static void host_dir_make(struct HostArc *h) {
    h->fp_done = 1;
    if (h->view >= 0) {
        const uint8_t *d;
        size_t dn;
        h->fp_ok = view_dir(h->view, &h->fsize, h->fcd, &d, &dn);
        if (h->fp_ok) {
            h->dir = xmalloc(dn);
            memcpy(h->dir, d, dn);
            h->dir_n = dn;
        }
    } else {
        h->fp_ok = netarc_cd_load(h->path, &h->fsize, h->fcd, &h->dir, &h->dir_n, NET_DL_DIR_MAX);
        if (!h->fp_ok) {
            h->fp_ok = netarc_cd_sha(h->path, &h->fsize, h->fcd);
            str_copy(h->tab_why, sizeof(h->tab_why), "its directory is larger than the protocol's");
        }
    }
    if (h->fp_ok && h->fsize > NET_DL_ARC_MAX) h->fp_ok = 0;
    if (!h->fp_ok || !h->dir) return;
    h->tab_ok = dir_table(h->dir, h->dir_n, h->fsize, h->name, &h->tab, h->tab_why, sizeof(h->tab_why));
    if (h->tab_ok && h->view >= 0) {
        /* each member's source here: the parts (the members that differed or were missing), then the own archive */
        Src *s = 0;
        int ns = 0, cs = 0, f, i;
        h->vfile = xmalloc(sizeof(*h->vfile) * (NET_DL_CHUNKS + 1));
        h->vfile_n = view_parts(h->view, h->vfile, NET_DL_CHUNKS);
        str_copy(h->vfile[h->vfile_n++], sizeof(h->vfile[0]), h->path);
        for (f = 0; f < h->vfile_n; f++) {
            ArcList l;
            ArcIo io;
            ArcMount m[ARC_MOUNTS_MAX];
            PlatStat st;
            char err[160], stem[256], *dot, rel[PATH_CAP];
            const char *base = strrchr(h->vfile[f], '/');
            int fd = plat_open(h->vfile[f], PLAT_O_READ), nm, e;
            if (fd < 0) continue;
            if (plat_stat(h->vfile[f], &st) != 0) {
                plat_close(fd);
                continue;
            }
            io.ctx = &fd;
            io.pread = netarc_fd_pread;
            io.size = (uint64_t)st.size;
            if (!arc_list(&l, &io, err, sizeof(err))) {
                plat_close(fd);
                continue;
            }
            plat_close(fd);
            str_copy(stem, sizeof(stem), base ? base + 1 : h->vfile[f]);
            dot = strrchr(stem, '.');
            if (dot) *dot = 0;
            nm = arc_mounts(&l, stem, m, ARC_MOUNTS_MAX);
            for (e = 0; e < l.n; e++) {
                if (l.e[e].is_dir || !nm || !arc_map(m, nm, l.e[e].name, rel, sizeof(rel))) continue;
                if (ns == cs) {
                    cs = cs ? cs * 2 : 4096;
                    s = xrealloc(s, sizeof(Src) * (size_t)cs);
                }
                s[ns].key = modfs_keep_key(rel, l.e[e].size, l.e[e].crc);
                s[ns].lh = l.e[e].at;
                s[ns].csize = l.e[e].packed;
                s[ns].method = l.e[e].method;
                s[ns].f = f;
                ns++;
            }
            arc_list_free(&l);
        }
        qsort(s, (size_t)ns, sizeof(Src), src_cmp);
        h->msrc = xmalloc(sizeof(int16_t) * (size_t)(h->tab.n ? h->tab.n : 1));
        h->mlh = xmalloc(sizeof(uint64_t) * (size_t)(h->tab.n ? h->tab.n : 1));
        h->mcsz = xmalloc(sizeof(uint64_t) * (size_t)(h->tab.n ? h->tab.n : 1));
        h->mmeth = xmalloc(sizeof(uint16_t) * (size_t)(h->tab.n ? h->tab.n : 1));
        for (i = 0; i < h->tab.n; i++) {
            uint64_t key;
            int lo = 0, hi = ns;
            h->msrc[i] = -1;
            h->mlh[i] = 0;
            h->mcsz[i] = 0;
            h->mmeth[i] = 0;
            if (!h->tab.m[i].path || !h->tab.m[i].game) continue;
            key = dm_key(&h->tab, i);
            /* (the first file that has it: a part before the own archive) */
            while (lo < hi) {
                int mid = (lo + hi) / 2;
                if (s[mid].key < key) lo = mid + 1;
                else hi = mid;
            }
            if (lo < ns && s[lo].key == key) {
                h->msrc[i] = (int16_t)s[lo].f;
                h->mlh[i] = s[lo].lh;
                h->mcsz[i] = s[lo].csize;
                h->mmeth[i] = (uint16_t)s[lo].method;
            }
        }
        free(s);
    }
}

static void host_arcs_frame(void) {
    int a;
    if (H.hashing) {
        /* (the hasher thread makes them: their outcome logged here once) */
        for (a = 0; a < H.arcs_n; a++) {
            struct HostArc *h = &H.arcs[a];
            if (!h->on || h->busy || h->told || h->map.state < 2 || (h->map.state >= 3 && !h->fp_done)) continue;
            h->told = 1;
            if (h->map.state == 2)
                netdl_say("netdl: the archive %s sent whole: %.1f MiB, %llu members, %u pieces, its map %s", h->name, (double)h->map.size / 1048576.0,
                    (unsigned long long)h->map.members, h->map.n, h->map.cached ? "read from the cache of the maps" : "made by the hasher thread");
            else
                netdl_say("netdl: the archive %s is not sent whole: %s; its items' files go one by one", h->name,
                h->map.why);
            if (h->map.state >= 3) {
                if (h->tab_ok)
                    netdl_say("netdl: the archive %s: its directory (%.1f KiB, %d members) offered to a client that has another archive of its "
                        "name: the members it lacks or has otherwise go one by one (protocol 22)%s", h->name, (double)h->dir_n / 1024.0,
                        h->tab.n, h->view >= 0 ? "; read here as the archive of the server this machine joined: its fingerprint and directory, each member from here" : "");
                else
                    netdl_say("netdl: the archive %s: its directory not offered (%s)", h->name, h->fp_ok ? h->tab_why : "its fingerprint cannot be read");
            }
        }
        return;
    }
    for (a = 0; a < H.arcs_n; a++) {
        struct HostArc *h = &H.arcs[a];
        if (!h->on) continue;
        if (h->map.state == 0) {
            netarc_map_begin(&h->map, h->path, g_test_bad != 3);
            if (h->map.state != 1)
                netdl_say("netdl: the archive %s is not sent whole: %s; its items' files go one by one", h->name,
                h->map.why);
        }
        if (h->map.state >= 3 && !h->fp_done) {
            host_dir_make(h);
            if (h->tab_ok) netdl_say("netdl: the archive %s: its directory (%d members) offered (protocol 22)", h->name, h->tab.n);
        }
        if (h->map.state == 1 && netarc_map_step(&h->map, &H.hash_budget)) {
            if (h->map.state == 2)
                netdl_say("netdl: the archive %s sent whole: %.1f MiB, %llu members, %u pieces, its map made in %.0f ms of frames", h->name,
                    (double)h->map.size / 1048576.0, (unsigned long long)h->map.members, h->map.n, h->map.us / 1000.0);
            else
                netdl_say("netdl: the archive %s is not sent whole: %s", h->name, h->map.why);
        }
    }
}

void netdl_host_replay(const char *path) {
    if (!H.open || strcmp(H.replay, path ? path : "") == 0) return;
    thread_mutex_lock(&H.lock);
    str_copy(H.replay, sizeof(H.replay), path ? path : "");
    thread_mutex_unlock(&H.lock);
}

static int host_send(int peer, const NetFiles *f) {
    uint8_t pl[NET_PAYLOAD];
    int n = net_write_files(pl, NET_PAYLOAD, f);
    return n > 0 && H.send(peer, pl, n);
}

/* The stream's end (every byte acknowledged, a new list, a STOP, the client gone): its file closed, its rings freed. */
static void stream_end(HostPeer *p) {
    if (p->fd >= 0) plat_close(p->fd);
    p->fd = -1;
    p->s_live = 0;
    if (p->tx.seg) {
        /* (the flow's state kept for the client's next stream: its window, round trip and base delay) */
        memset(&p->prev, 0, sizeof(p->prev));
        netflow_tx_carry(&p->prev, &p->tx);
        p->prev_t = thread_now_s();
        netflow_tx_close(&p->tx);
    }
    free(p->rbuf);
    p->rbuf = 0;
    p->rbuf_n = 0;
    p->s_on = 0;
}

void netdl_host_offer(int peer) {
    if (!H.open || peer < 0 || peer >= HOST_PEERS) return;
    thread_mutex_lock(&H.lock);
    host_drop(peer);
    H.peer[peer].on = 1;
    H.peer[peer].offer_next = 0;
    H.peer[peer].fd = -1;
    thread_mutex_unlock(&H.lock);
}

void netdl_host_drop(int peer) {
    if (!H.open) return;
    thread_mutex_lock(&H.lock);
    host_drop(peer);
    thread_mutex_unlock(&H.lock);
}

static void host_drop(int peer) {
    HostPeer *p;
    int k;
    if (!H.peer || peer < 0 || peer >= HOST_PEERS) return;
    p = &H.peer[peer];
    stream_end(p);
    free(p->s_list);
    free(p->s_ranges);
    free(p->m_ranges);
    for (k = 0; k < NET_DL_CHUNKS; k++)
        if (p->chunk[k]) {
            item_free(p->chunk[k]);
            free(p->chunk[k]);
        }
    memset(p, 0, sizeof(*p));
    p->fd = -1;
}

static void host_refuse(int peer, int item, int file, int why) {
    NetFiles f;
    memset(&f, 0, sizeof(f));
    f.kind = NET_FL_NO;
    f.item = (uint8_t)item;
    f.file = (uint16_t)file;
    f.why = (uint8_t)why;
    host_send(peer, &f);
}

/* The stream's current element (an item's file, an archive's piece, an archive's map): its index and its bytes on the
   way; 0 the list is over. */
static int elem_cur(const HostPeer *p, uint32_t *id, uint64_t *size) {
    if (p->s_mode == NET_GET_FILES) {
        if (p->s_k >= p->s_n) return 0;
        *id = p->s_list[p->s_k];
        *size = item_at((HostPeer *)p, p->s_item)->e[*id].wsize;
        return 1;
    }
    if (p->s_mode == NET_GET_MAP || p->s_mode == NET_GET_DIR) {
        if (p->s_k >= 1) return 0;
        *id = 0;
        *size = p->s_mode == NET_GET_MAP ? H.arcs[p->s_item].map.blob_n : H.arcs[p->s_item].dir_n;
        return 1;
    }
    if (p->s_r >= p->s_rn) return 0;
    *id = p->s_piece;
    *size = H.arcs[p->s_item].map.rec[p->s_piece].len;
    return 1;
}

static void elem_next(HostPeer *p) {
    p->s_off = 0;
    if (p->s_mode != NET_GET_PIECES) {
        p->s_k++;
        return;
    }
    if (++p->s_piece >= p->s_ranges[p->s_r].first + p->s_ranges[p->s_r].count && ++p->s_r < p->s_rn) p->s_piece = p->s_ranges[p->s_r].first;
}

/* The list's next element with bytes to send ready at the stream's offset (one of nothing is skipped: the client keeps
   it without a byte): an item's file opened, an archive's opened once for its pieces, a map in memory. 1 ready, 0 the
   list read to its end, -1 a file that cannot be read (refused, the stream ended). */
static int stream_file(int peer, HostPeer *p) {
    Item *it = p->s_mode == NET_GET_FILES ? item_at(p, p->s_item) : 0;
    uint32_t id;
    uint64_t size;
    p->s_live = 0;
    if (p->s_mode == NET_GET_FILES) {
        if (p->fd >= 0) plat_close(p->fd);
        p->fd = -1;
        p->rbuf_n = 0;
    }
    while (elem_cur(p, &id, &size) && p->s_off >= size) elem_next(p);
    if (!elem_cur(p, &id, &size)) {
        if (p->fd >= 0) plat_close(p->fd);
        p->fd = -1;
        return 0;
    }
    if (p->s_mode == NET_GET_MAP || p->s_mode == NET_GET_DIR) {
        p->s_base = 0;
        p->s_live = 1;
        return 1;
    }
    if (p->s_mode == NET_GET_PIECES) {
        p->s_base = H.arcs[p->s_item].map.rec[id].off;
        if (p->fd < 0) {
            p->fd = plat_open(H.arcs[p->s_item].map.path, PLAT_O_READ);
            p->rbuf_n = 0;
        }
        if (p->fd < 0) {
            p->s_error = 3;
            return -1;
        }
        p->s_live = 1;
        return 1;
    }
    {
        int f = (int)id;
        char full[PATH_CAP];
        /* a deflated member: its zip's compressed bytes, read where they are (protocol 22: a part of an archive's members,
           each as its zip holds it); else the file plat_open gives */
        if (!it) {
            p->s_error = 3;
            return -1;
        }
        if ((it->e[f].wire == NET_WIRE_DEFLATE || it->chunk) && it->src && it->src[f] >= 0) {
            str_copy(full, sizeof(full), H.arc[it->src[f]]);
            p->s_base = it->src_at[f];
        } else {
            entry_full(it, f, full, sizeof(full));
            p->s_base = 0;
        }
        p->fd = plat_open(full, PLAT_O_READ);
    }
    if (p->fd < 0) {
        p->s_error = 3;
        return -1;
    }
    p->s_live = 1;
    return 1;
}

/* The index of a zip in the table of the zips members are read from (H.arc), added when missing; -1 the table is full. */
static int arc_slot(const char *path) {
    int a;
    for (a = 0; a < H.arc_n && strcmp(H.arc[a], path) != 0; a++) {
    }
    if (a == H.arc_n) {
        if (H.arc_n >= HOST_ARCS) return -1;
        str_copy(H.arc[H.arc_n++], sizeof(H.arc[0]), path);
    }
    return a;
}

/* Protocol 22 (docs/MULTIPLAYER.md, "Same name, other content"): the part `id` of an archive's members a client asked
   (MEMBERS, its runs gathered in p->m_ranges), made as an item of that peer's: each member checked against the
   archive's table (in it, of a path the session reads, allowed to travel, asked once), its entry the directory's path,
   sizes, CRC-32 and method, read where it is (a migrated host: in the part or the own archive that has it the same) and
   travelling as the zip holds it; its manifest then goes as an item's (hashed in the frames: each member's SHA-256).
   0 refused. */
static int host_chunk(int peer, HostPeer *p, int id, int a) {
    struct HostArc *h = &H.arcs[a];
    Item *it;
    uint8_t *seen;
    int k, n = 0, c = id - NET_DL_CHUNK0, own = -1;
    for (k = 0; k < p->m_rn; k++) {
        if ((uint64_t)p->m_ranges[k].first + p->m_ranges[k].count > (uint64_t)h->tab.n) return 0;
        n += (int)p->m_ranges[k].count;
        if (n > NET_DL_FILES) return 0;
    }
    if (n <= 0) return 0;
    if (h->view < 0 && (own = arc_slot(h->path)) < 0) return 0;
    /* (the part asked again: the one before ends, its stream and its manifest's place) */
    if (p->s_on && p->s_mode == NET_GET_FILES && p->s_item == id) stream_end(p);
    for (k = 0; k < p->qn; k++)
        if (p->queue[k] == id) {
            if (k == 0) p->man_file = -1;
            memmove(p->queue + k, p->queue + k + 1, sizeof(int) * (size_t)(p->qn - k - 1));
            p->qn--;
            k--;
        }
    if (p->chunk[c]) {
        item_free(p->chunk[c]);
        free(p->chunk[c]);
        p->chunk[c] = 0;
    }
    it = xmalloc(sizeof(Item));
    memset(it, 0, sizeof(Item));
    it->hash_fd = -1;
    it->chunk = 1;
    it->arc = a;
    it->walked = 1;
    it->kind = NET_DL_VEHICLE;
    str_copy(it->name, sizeof(it->name), h->name);
    str_copy(it->key, sizeof(it->key), h->path);
    it->e = xmalloc(sizeof(NetDlEntry) * (size_t)n);
    memset(it->e, 0, sizeof(NetDlEntry) * (size_t)n);
    it->cap = n;
    it->src = xmalloc(sizeof(int8_t) * (size_t)n);
    it->src_at = xmalloc(sizeof(uint64_t) * (size_t)n);
    it->raw_lh = xmalloc(sizeof(uint64_t) * (size_t)n);
    seen = xmalloc((size_t)h->tab.n / 8 + 1);
    memset(seen, 0, (size_t)h->tab.n / 8 + 1);
    for (k = 0; k < p->m_rn; k++) {
        uint32_t j;
        for (j = 0; j < p->m_ranges[k].count; j++) {
            int i = (int)(p->m_ranges[k].first + j), s;
            const DMem *m = &h->tab.m[i];
            NetDlEntry *e = &it->e[it->n];
            if ((seen[i >> 3] >> (i & 7)) & 1 || !m->path || !m->game || m->send != DM_OK) goto refused;
            seen[i >> 3] |= (uint8_t)(1u << (i & 7));
            str_copy(e->path, sizeof(e->path), h->tab.pool + m->path);
            e->size = m->usize;
            e->crc = m->crc;
            if (h->view >= 0) {
                /* (where it is here, as that file holds it: a part's or the own archive's compression, not always the
                   old server's; the client checks its content, not its compression) */
                if (!h->msrc || h->msrc[i] < 0 || (s = arc_slot(h->vfile[h->msrc[i]])) < 0) goto refused;
                if ((h->mmeth[i] != NET_WIRE_STORED && h->mmeth[i] != NET_WIRE_DEFLATE) || !net_dl_sizes_ok(h->mmeth[i], m->usize, h->mcsz[i]))
                    goto refused;
                it->raw_lh[it->n] = h->mlh[i];
                e->wire = (uint8_t)h->mmeth[i];
                e->wsize = h->mcsz[i];
            } else {
                s = own;
                it->raw_lh[it->n] = m->lh;
                e->wire = (uint8_t)m->method;
                e->wsize = m->csize;
            }
            it->src[it->n] = (int8_t)s;
            it->src_at[it->n] = 0;
            it->bytes += e->size;
            it->n++;
        }
    }
    free(seen);
    p->chunk[c] = it;
    if (p->qn < NET_DL_IDS) {
        if (p->qn == 0) p->man_file = -1;
        p->queue[p->qn++] = id;
    }
    netdl_say("netdl: a client asks %d member(s) of the archive %s (%.1f MiB) as the part %d: their manifest made from its directory",
        it->n, h->name, (double)it->bytes / 1048576.0, c);
    (void)peer;
    return 1;
refused:
    free(seen);
    item_free(it);
    free(it);
    return 0;
}

void netdl_host_in(int peer, const NetFiles *f) {
    if (!H.open) return;
    thread_mutex_lock(&H.lock);
    host_in(peer, f);
    thread_mutex_unlock(&H.lock);
}

/* NET_FL_WANT: the items whose manifests the client asks: queued (one answer per item), the replay's made now. */
static void host_want(int peer, HostPeer *p, const NetFiles *f) {
    int k;
    for (k = 0; k < f->count; k++) {
        int it = f->want[k], j, dup = 0;
        if (it == REPLAY_ITEM) {
            Item *r = &H.item[REPLAY_ITEM];
            if (!H.enabled || !H.replay[0]) {
                host_refuse(peer, it, 0, 1);
                continue;
            }
            if (strcasecmp(r->key, H.replay) != 0) {
                item_free(r);
                r->kind = NET_DL_REPLAY;
                str_copy(r->key, sizeof(r->key), H.replay);
                base_of(r->key, r->name, sizeof(r->name));
            }
        } else if (!H.enabled || it >= H.items) {
            host_refuse(peer, it, 0, 1);
            continue;
        }
        for (j = 0; j < p->qn; j++) dup |= p->queue[j] == it;
        if (!dup && p->qn < NET_DL_ITEMS) p->queue[p->qn++] = it;
    }
    if (p->qn) p->man_file = -1;
}

/* A stream's start once its whole list is here: its flow opened (the last stream's measures carried over when it
   ended less than 10 s ago), its read-ahead, its counters. 0 when the flow cannot open. */
static int stream_begin(HostPeer *p) {
    if (!netflow_tx_open(&p->tx, thread_now_s())) return 0;
    if (p->prev.m.srtt > 0 && thread_now_s() - p->prev_t < 10.0) netflow_tx_carry(&p->tx, &p->prev);
    p->rbuf = xmalloc(READ_AHEAD);
    p->s_on = 1;
    p->s_k = 0;
    p->s_off = p->s_first;
    p->s_t0 = p->s_log_t = p->s_ack_t = thread_now_s();
    p->s_sent = 0;
    return 1;
}

/* NET_FL_GET of an archive's map, its directory (protocol 22, an archive not sent whole: offered by its ARCHIVE's
   length) or runs of its pieces (by their index in its map: the client names no place in the file), sent whole; the
   list's parts come in order, a new list ends the one before. */
static void host_get_archive(int peer, HostPeer *p, const NetFiles *f) {
    struct HostArc *h = &H.arcs[f->item];
    uint64_t total = 0;
    int k;
    if (f->part == 0) {
        stream_end(p);
        if (!p->s_ranges) p->s_ranges = xmalloc(sizeof(NetDlRange) * NET_DL_LIST_PARTS * NET_DL_RANGES);
        p->s_mode = f->mode;
        p->s_item = f->item;
        p->s_stream = f->stream;
        p->s_parts = f->parts;
        p->s_got = 0;
        p->s_rn = 0;
        p->s_first = f->offset;
        p->s_rate = f->rate;
    } else if (f->part != p->s_got || f->item != p->s_item || f->stream != p->s_stream || f->parts != p->s_parts || f->mode != p->s_mode) {
        return;
    }
    if (!H.enabled || f->item >= H.arcs_n || h->busy || p->s_rn + f->range_n > NET_DL_LIST_PARTS * NET_DL_RANGES ||
        (f->mode == NET_GET_DIR ? h->map.state < 3 || !h->fp_done || !h->tab_ok || !h->dir || !h->dir_n : h->map.state != 2)) {
        host_refuse(peer, NET_DL_ITEMS - 1, 0, 2);
        p->s_parts = 0;
        return;
    }
    for (k = 0; k < f->range_n; k++) {
        if (f->mode == NET_GET_PIECES && (uint64_t)f->ranges[k].first + f->ranges[k].count > h->map.n) {
            host_refuse(peer, NET_DL_ITEMS - 1, 0, 2);
            p->s_parts = 0;
            return;
        }
        p->s_ranges[p->s_rn++] = f->ranges[k];
    }
    if (++p->s_got < p->s_parts) return;
    if (!stream_begin(p)) {
        host_refuse(peer, NET_DL_ITEMS - 1, 0, 3);
        return;
    }
    p->s_r = 0;
    p->s_piece = p->s_ranges[0].first;
    if (f->mode == NET_GET_MAP) total = h->map.blob_n;
    else if (f->mode == NET_GET_DIR) total = h->dir_n;
    else
        for (k = 0; k < p->s_rn; k++) {
            uint32_t j;
            for (j = 0; j < p->s_ranges[k].count; j++) total += h->map.rec[p->s_ranges[k].first + j].len;
        }
    p->s_total = total > p->s_first ? total - p->s_first : 0;
    p->racing = 0;
    netdl_say("netdl: sending %s of the archive %s to a client: %.1f MiB",
        f->mode == NET_GET_MAP ? "the map" : f->mode == NET_GET_DIR ? "the directory (protocol 22)" : "pieces", h->name,
        (double)p->s_total / 1048576.0);
    stream_file(peer, p);
}

/* NET_FL_GET of an item's files, as one stream (the game asks one file at a time, FileTransfer.cpp; the port's list
   keeps that order and names only its manifest's files, by their index: the client never names a path the server
   would open). The parts come in order on the reliable layer; a new list ends the one before. */
static void host_get_files(int peer, HostPeer *p, const NetFiles *f) {
    Item *it = item_at(p, f->item);
    int k;
    if (f->part == 0) {
        stream_end(p);
        p->s_mode = NET_GET_FILES;
        if (!p->s_list) p->s_list = xmalloc(sizeof(uint16_t) * NET_DL_FILES);
        p->s_item = f->item;
        p->s_stream = f->stream;
        p->s_parts = f->parts;
        p->s_got = 0;
        p->s_n = 0;
        p->s_first = f->offset;
        p->s_rate = f->rate;
    } else if (!p->s_list || f->part != p->s_got || f->item != p->s_item || f->stream != p->s_stream || f->parts != p->s_parts) {
        return;
    }
    if (!H.enabled || !it || !it->hashed || p->s_n + f->list_n > NET_DL_FILES) {
        host_refuse(peer, f->item, 0, 2);
        p->s_parts = 0;
        return;
    }
    for (k = 0; k < f->list_n; k++) {
        if (f->list[k] >= it->n) {
            host_refuse(peer, f->item, f->list[k], 2);
            p->s_parts = 0;
            return;
        }
        p->s_list[p->s_n++] = f->list[k];
    }
    if (++p->s_got < p->s_parts) return;
    if (p->s_first > it->e[p->s_list[0]].wsize) {
        host_refuse(peer, f->item, p->s_list[0], 2);
        return;
    }
    if (!stream_begin(p)) {
        host_refuse(peer, f->item, p->s_list[0], 3);
        return;
    }
    p->s_total = 0;
    for (k = 0; k < p->s_n; k++) p->s_total += it->e[p->s_list[k]].wsize;
    p->s_total -= p->s_first;
    p->racing = 0;
    netdl_say("netdl: sending %d file(s) of %s to a client: %.1f MiB (from byte %llu of the first)", p->s_n,
        it->name,
        (double)p->s_total / 1048576.0, (unsigned long long)p->s_first);
    stream_file(peer, p);
}

/* NET_FL_MEMBERS (protocol 22): the members of an archive not sent whole a client asks (by their places in the
   directory the server offered: the client names no path), a part's runs over one or more messages in order. */
static void host_members(int peer, HostPeer *p, const NetFiles *f) {
    struct HostArc *h = &H.arcs[f->arc];
    int k;
    if (f->part == 0) {
        if (!p->m_ranges) p->m_ranges = xmalloc(sizeof(NetDlRange) * NET_DL_FILES);
        p->m_item = f->item;
        p->m_arc = f->arc;
        p->m_parts = f->parts;
        p->m_got = 0;
        p->m_rn = 0;
    } else if (!p->m_ranges || f->part != p->m_got || f->item != p->m_item || f->arc != p->m_arc || f->parts != p->m_parts) {
        return;
    }
    if (!H.enabled || f->arc >= H.arcs_n || h->busy || h->map.state < 3 || !h->fp_done || !h->tab_ok || p->m_rn + f->range_n > NET_DL_FILES) {
        host_refuse(peer, f->item, 0, 2);
        p->m_parts = 0;
        return;
    }
    for (k = 0; k < f->range_n; k++) p->m_ranges[p->m_rn++] = f->ranges[k];
    if (++p->m_got < p->m_parts) return;
    p->m_parts = 0;
    if (!host_chunk(peer, p, f->item, f->arc)) {
        netdl_say("netdl: a client asks members of the archive %s that cannot be sent: refused", h->name);
        host_refuse(peer, f->item, 0, 2);
    }
}

/* NET_FL_STOP: the client stops its stream (it has it whole, or it no longer wants it). */
static void host_stop(HostPeer *p, const NetFiles *f) {
    double now, dt;
    const char *name;
    if (!p->s_on || f->stream != p->s_stream) return;
    now = thread_now_s();
    dt = now - p->s_t0;
    name = p->s_mode == NET_GET_FILES ? item_at(p, p->s_item)->name : H.arcs[p->s_item].name;
    /* "FILE_TRANSFER: Finished sending %s to client" (every byte read: the client stops a stream it has whole). */
    if (!p->s_live)
        netdl_say("netdl: Finished sending %s of %s to client: %.1f MiB in %.1f s (%.2f MiB/s), %u segments sent again, %u losses, %u "
            "timeouts",
            p->s_mode == NET_GET_FILES ? "the files" : p->s_mode == NET_GET_MAP ? "the map" : p->s_mode == NET_GET_DIR ? "the directory" : "the pieces", name,
            (double)p->s_total / 1048576.0, dt, dt > 0 ? (double)p->s_total / 1048576.0 / dt : 0.0, p->tx.resent_n, p->tx.losses,
            p->tx.timeouts);
    else
        netdl_say("netdl: the client stopped the stream of %s", name);
    stream_end(p);
}

/* A files' message from a client (netproto.h NetFiles), by its kind. */
static void host_in(int peer, const NetFiles *f) {
    HostPeer *p;
    if (!H.open || peer < 0 || peer >= HOST_PEERS || !H.peer[peer].on) return;
    p = &H.peer[peer];
    if (f->kind == NET_FL_WANT) host_want(peer, p, f);
    else if (f->kind == NET_FL_GET && f->mode != NET_GET_FILES) host_get_archive(peer, p, f);
    else if (f->kind == NET_FL_GET) host_get_files(peer, p, f);
    else if (f->kind == NET_FL_MEMBERS) host_members(peer, p, f);
    else if (f->kind == NET_FL_STOP) host_stop(p, f);
}

void netdl_host_ack(int peer, const NetFack *a) {
    HostPeer *p;
    if (!H.open || peer < 0 || peer >= HOST_PEERS) return;
    thread_mutex_lock(&H.lock);
    p = &H.peer[peer];
    if (p->on && p->s_on && a->stream == p->s_stream) {
        p->racing = (a->flags & NET_FACK_RACING) != 0;
        p->s_ack_t = thread_now_s();
        netflow_tx_ack(&p->tx, a, p->s_ack_t);
    }
    thread_mutex_unlock(&H.lock);
}

/* A segment of the stream (new or sent again) as a bare datagram; 1 the socket took it. */
static int send_seg(int peer, HostPeer *p, const NetFlowSeg *g, double now) {
    NetFdata d;
    uint8_t pl[NET_PAYLOAD];
    int n;
    d.stream = p->s_stream;
    d.seq = g->seq;
    d.stamp = netflow_tx_stamp(&p->tx, now);
    d.item = g->item;
    d.file = g->file;
    d.offset = g->offset;
    d.len = g->len;
    memcpy(d.data, netflow_tx_bytes(&p->tx, g), g->len);
    n = net_write_fdata(pl, NET_PAYLOAD, &d);
    return n > 0 && H.raw(peer, NET_FDATA, pl, n);
}

/* The stream file's next bytes into a new segment, from its bytes read ahead (64 KiB at a time). The count, 0 at the
   file's end, -1 the file cannot be read. */
static int stream_read(HostPeer *p, uint8_t *out) {
    uint32_t id;
    uint64_t size, left, at;
    int len;
    if (!elem_cur(p, &id, &size)) return 0;
    left = size - p->s_off;
    len = left < NET_FD_CHUNK ? (int)left : NET_FD_CHUNK;
    if (len <= 0) return 0;
    if (p->s_mode == NET_GET_MAP || p->s_mode == NET_GET_DIR) {
        memcpy(out, (p->s_mode == NET_GET_MAP ? H.arcs[p->s_item].map.blob : H.arcs[p->s_item].dir) + p->s_off, (size_t)len);
        return len;
    }
    /* (read ahead by the file's place: an archive's pieces follow each other in it) */
    at = p->s_base + p->s_off;
    if (at < p->rbuf_at || at + (uint64_t)len > p->rbuf_at + (uint64_t)p->rbuf_n) {
        uint64_t want = p->s_mode == NET_GET_PIECES ? READ_AHEAD : size - p->s_off < READ_AHEAD ? size - p->s_off : READ_AHEAD;
        int r = plat_pread(p->fd, p->rbuf, (size_t)want, at);
        if (r < len) return -1;
        p->rbuf_at = at;
        p->rbuf_n = r;
    }
    memcpy(out, p->rbuf + (at - p->rbuf_at), (size_t)len);
    return len;
}

/* The streams under way (the ceiling is shared between them). */
static int streams_on(void) {
    int k, n = 0;
    for (k = 0; k < HOST_PEERS; k++) n += H.peer[k].on && H.peer[k].s_on;
    return n;
}

/* The stream's segments sent now: the lost ones first, then new ones, while the flow's window, its pace, the receiver's
   ring and the ceiling take them, max_seg at most. A file that cannot be read: s_error (the main thread refuses). */
static double stream_pump(int peer, HostPeer *p, double now, int max_seg) {
    double sent = 0;
    int k;
    netflow_tx_timers(&p->tx, now);
    /* (the test's server that stops sending an archive halfway, netdl_test 5: its client says so after its 60 s) */
    if (g_test_bad == 5 && p->s_mode == NET_GET_PIECES && p->s_sent >= p->s_total / 2) return 0;
    for (k = 0; k < max_seg && !p->s_error; k++) {
        NetFlowSeg *g = netflow_tx_lost(&p->tx);
        uint8_t *buf;
        int len;
        if (g) {
            if (!netflow_tx_may(&p->tx, now, g->len + NET_HEADER + 21) || !send_seg(peer, p, g, now)) break;
            netflow_tx_sent(&p->tx, g, now);
            sent += g->len;
            continue;
        }
        if (!p->s_live) break;
        g = netflow_tx_reserve(&p->tx, &buf);
        if (!g || !netflow_tx_may(&p->tx, now, NET_FD_CHUNK + NET_HEADER + 21)) break;
        len = stream_read(p, buf);
        if (len <= 0) {
            p->s_error = 3;
            return sent;
        }
        {
            uint32_t id = 0;
            uint64_t size = 0;
            if (!elem_cur(p, &id, &size)) {
                /* (stream_read gave bytes of the current element: it is there) */
                p->s_error = 3;
                return sent;
            }
            g->item = (uint8_t)(p->s_mode == NET_GET_FILES ? p->s_item : NET_DL_ITEMS + p->s_item);
            g->file = id;
            g->offset = (uint32_t)p->s_off;
            g->len = (uint16_t)len;
            if (!send_seg(peer, p, g, now)) break;
            netflow_tx_sent(&p->tx, g, now);
            sent += len;
            p->s_sent += (uint64_t)len;
            p->s_off += (uint64_t)len;
            if (p->s_off >= size && stream_file(peer, p) < 0) return sent;
        }
    }
    return sent;
}

/* The hasher thread: the session's archives' maps (netarc.h), out of the frames and out of the lock while it reads:
   one taken under the lock (busy), made 32 MiB at a time, saved into the cache of the maps, given back. */
static void hasher_main(void *arg) {
    (void)arg;
    while (H.run) {
        struct HostArc *h = 0;
        int a, strict = g_test_bad != 3;
        thread_mutex_lock(&H.lock);
        for (a = 0; a < H.arcs_n && !h; a++)
            if (H.arcs[a].on && (H.arcs[a].map.state < 2 || (H.arcs[a].map.state >= 3 && !H.arcs[a].fp_done))) h = &H.arcs[a];
        if (h) h->busy = 1;
        thread_mutex_unlock(&H.lock);
        if (!h) {
            thread_sleep_us(20000);
            continue;
        }
        if (h->map.state == 0) netarc_map_begin(&h->map, h->path, strict);
        while (H.run && h->map.state == 1) {
            uint64_t budget = 32u << 20;
            netarc_map_step(&h->map, &budget);
        }
        if (h->map.state == 2 && !h->map.cached) netarc_map_save(&h->map, strict);
        if (h->map.state >= 3 && !h->fp_done) host_dir_make(h);
        thread_mutex_lock(&H.lock);
        h->busy = 0;
        thread_mutex_unlock(&H.lock);
    }
}

/* The sender thread: every quarter of a millisecond, each stream's segments at its pace (512 segments a stream at most,
   16 while somebody races: the frame of the race is not this thread's, and the queue stays the quiet target's). */
static void sender_main(void *arg) {
    (void)arg;
    while (H.run) {
        double now = thread_now_s();
        int k, any = 0;
        thread_mutex_lock(&H.lock);
        for (k = 0; k < HOST_PEERS && H.peer; k++) {
            HostPeer *p = &H.peer[k];
            if (!p->on || !p->s_on || p->s_error || !p->tx.seg) continue;
            any = 1;
            stream_pump(k, p, now, p->quiet ? 16 : 512);
        }
        thread_mutex_unlock(&H.lock);
        thread_sleep_us(any ? 250 : 4000);
    }
}

/* A frame of the stream on the main thread: its mode (the ceiling, quiet while somebody races), a file the thread could
   not read refused, its log every 5 s, its end; its segments too when there is no thread (a frame's burst, 512 at most,
   32 while somebody races). */
static double stream_frame(int peer, HostPeer *p, double now, int quiet) {
    const char *name = p->s_mode == NET_GET_FILES ? item_at(p, p->s_item)->name : H.arcs[p->s_item].name;
    double sent = 0, rate = 0, cap = (double)port_value(PORT_DOWNLOAD_RATE_LIMIT) * 1024.0;
    quiet = quiet || p->racing;
    p->quiet = quiet;
    if (cap > 0) rate = cap / (double)(streams_on() > 0 ? streams_on() : 1);
    if (p->s_rate > 0 && (rate <= 0 || p->s_rate < rate)) rate = p->s_rate;
    netflow_tx_mode(&p->tx, rate, quiet);
    netflow_tx_paced(&p->tx, H.threaded);
    if (!H.threaded) sent = stream_pump(peer, p, now, quiet ? 32 : 512);
    if (p->s_error) {
        host_refuse(peer, p->s_mode == NET_GET_FILES ? p->s_item : NET_DL_ITEMS - 1, p->s_mode == NET_GET_FILES && p->s_k < p->s_n ? p->s_list[p->s_k] : 0,
                    p->s_error);
        netdl_say("netdl: the stream of %s ended: a file could not be read", name);
        p->s_error = 0;
        stream_end(p);
        return sent;
    }
    if (now - p->s_log_t >= 5.0) {
        NetFlowTx *t = &p->tx;
        netdl_say("netdl: stream of %s: %.2f MiB/s acknowledged, %.1f of %.1f MiB read; window %.0f segments, %d in flight, rtt %.0f ms "
            "(queue %.0f ms, target %.0f), %u losses, %u segments sent again, %u timeouts%s",
            name, (double)t->acked_bytes / 1048576.0 / (now - p->s_t0), (double)p->s_sent / 1048576.0, (double)p->s_total / 1048576.0,
            t->cwnd, t->out_n, (double)t->m.srtt * 1000.0, (double)t->m.qdelay * 1000.0, (double)t->target * 1000.0, t->losses, t->resent_n,
            t->timeouts, t->quiet ? ", quiet (a race runs)" : "");
        p->s_log_t = now;
    }
    if (now - p->s_ack_t > 60.0) {
        /* (a client that acknowledges nothing for a minute: its stream ended, as the client's own wait does) */
        netdl_say("netdl: the stream of %s ended: no acknowledgement from the client in 60 s", name);
        stream_end(p);
    }
    return sent;
}

void netdl_host_tick(double now, int quiet) {
    if (!H.open || now == H.hash_t) return;
    /* The frame's slice of hashing, for all the peers: while somebody races 1 MiB of content (a few ms), else 64 MiB; the
       archives' maps made from the server's start, before a client asks. */
    thread_mutex_lock(&H.lock);
    H.hash_t = now;
    H.hash_budget = quiet ? (1u << 20) : (64u << 20);
    host_arcs_frame();
    thread_mutex_unlock(&H.lock);
}

double netdl_host_frame(int peer, double now, int quiet) {
    double r;
    if (!H.open) return 0;
    thread_mutex_lock(&H.lock);
    r = host_frame(peer, now, quiet);
    thread_mutex_unlock(&H.lock);
    return r;
}

static double host_frame(int peer, double now, int quiet) {
    HostPeer *p;
    if (!H.open || peer < 0 || peer >= HOST_PEERS || !H.peer[peer].on) return 0;
    p = &H.peer[peer];
    /* The offer first (a few messages), then the manifests asked, on the session's reliable layer while the peer's
       window keeps half its room for the session's own messages; then the stream's segments, outside it. */
    while (p->offer_next >= 0 && H.room(peer) > NET_REL_HALF) {
        NetFiles f;
        int k;
        memset(&f, 0, sizeof(f));
        f.kind = NET_FL_OFFER;
        f.first = (uint8_t)p->offer_next;
        f.total = (uint8_t)(H.enabled ? H.items : 0);
        for (k = 0; k < NET_DL_OFFER_PART && f.first + k < f.total; k++) {
            Item *it = &H.item[f.first + k];
            item_walk(it);
            f.items[k].kind = (uint8_t)it->kind;
            str_copy(f.items[k].name, sizeof(f.items[k].name), it->name);
            f.items[k].files = (uint16_t)it->n;
            f.items[k].bytes = it->bytes;
        }
        f.count = (uint8_t)k;
        f.arcs = (uint8_t)(H.enabled ? H.arcs_n : 0);
        if (!host_send(peer, &f)) return 0;
        p->offer_next += k;
        if (p->offer_next >= f.total) p->offer_next = -1;
    }
    if (p->offer_next < 0 && H.enabled) {
        /* Each archive once its map is made (or it is known not sent whole): its name, size, SHA-256, map, items. */
        int a;
        for (a = 0; a < H.arcs_n && H.room(peer) > NET_REL_HALF; a++) {
            struct HostArc *h = &H.arcs[a];
            NetFiles f;
            if ((p->arc_sent & (1u << a)) || h->map.state < 2 || h->busy || (h->map.state >= 3 && !h->fp_done && H.hashing)) continue;
            memset(&f, 0, sizeof(f));
            f.kind = NET_FL_ARCHIVE;
            f.item = (uint8_t)a;
            str_copy(f.name, sizeof(f.name), h->name);
            f.whole = h->map.state == 2;
            f.amask = h->items;
            if (f.whole) {
                f.asize = h->map.size;
                memcpy(f.asha, h->map.sha, 32);
                memcpy(f.cdsha, h->map.cdsha, 32);
                memcpy(f.mapsha, h->map.mapsha, 32);
                f.pieces = h->map.n;
                f.members = h->map.members;
            } else {
                str_copy(f.source, sizeof(f.source), h->map.why);
                /* protocol 21: its size and its directory's SHA-256 all the same (a client may have it the same); protocol 22:
                   its directory's length when a client that has another of its name may ask it */
                if (!h->fp_done) host_dir_make(h);
                if (h->fp_ok && h->fsize <= NET_DL_ARC_MAX) {
                    f.asize = h->fsize;
                    memcpy(f.cdsha, h->fcd, 32);
                    if (h->tab_ok && h->dir_n <= NET_DL_DIR_MAX && h->dir_n <= h->fsize) f.dirlen = (uint32_t)h->dir_n;
                }
            }
            if (!host_send(peer, &f)) return 0;
            p->arc_sent |= 1u << a;
        }
    }
    /* (the test's server that stops sending its files after its offer, netdl_test 4: its client says so after its 30 s) */
    if (g_test_bad == 4) return 0;
    while (p->qn > 0 && H.room(peer) > NET_REL_HALF) {
        Item *it = item_at(p, p->queue[0]);
        NetFiles f;
        int hr;
        if (!it) {
            memmove(p->queue, p->queue + 1, sizeof(int) * (size_t)--p->qn);
            p->man_file = -1;
            continue;
        }
        memset(&f, 0, sizeof(f));
        f.item = (uint8_t)p->queue[0];
        hr = item_hash(it, &H.hash_budget);
        if (hr == 0) break;
        if (hr < 0) {
            if (it->hash_fd >= 0) plat_close(it->hash_fd);
            it->hash_fd = -1;
            it->hashing = 0;
            netwire_free(&it->hash_w);
            host_refuse(peer, p->queue[0], 0, 3);
            memmove(p->queue, p->queue + 1, sizeof(int) * (size_t)--p->qn);
            p->man_file = -1;
            continue;
        }
        if (p->man_file < 0) {
            f.kind = NET_FL_CREDIT;
            f.total_files = (uint16_t)it->n;
            str_copy(f.authors, sizeof(f.authors), it->authors);
            str_copy(f.source, sizeof(f.source), it->source);
            f.held = (uint16_t)(it->held < NET_DL_FILES ? it->held : NET_DL_FILES);
            str_copy(f.held_text, sizeof(f.held_text), it->held_text);
            str_copy(f.name, sizeof(f.name), it->name);
            f.item_kind = (uint8_t)it->kind;
            if (!host_send(peer, &f)) return 0;
            p->man_file = 0;
            continue;
        }
        {
            int k;
            f.kind = NET_FL_MANIFEST;
            f.file_first = (uint16_t)p->man_file;
            for (k = 0; k < NET_DL_ENTRIES && p->man_file + k < it->n; k++) f.e[k] = it->e[p->man_file + k];
            f.count = (uint8_t)k;
            if (k > 0 && !host_send(peer, &f)) return 0;
            p->man_file += k;
            if (p->man_file >= it->n) {
                memmove(p->queue, p->queue + 1, sizeof(int) * (size_t)--p->qn);
                p->man_file = -1;
            }
        }
    }
    return p->s_on ? stream_frame(peer, p, now, quiet) : 0;
}
