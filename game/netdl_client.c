/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The downloads' client: the downloaded item's zip, the items asked for, the box, a download that stopped going on,
   the files received and checked, the client's frame, and a migrated host's view of its archives (protocol 22). */

#include "netdl.h"

#include "byteorder.h"
#include "common.h"
#include "fsutil.h"
#include "modfs.h"
#include "netarc.h"
#include "netdl_internal.h"
#include "netflow.h"
#include "nethash.h"
#include "netwire.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "replay.h"
#include "srvcopy.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

static void client_check_ready(void);

static void client_box(void);
static void client_drop(CItem *c, const char *why, const char *what);
static void client_advance(double now);

static void client_take(double now);

/* An item's missing files asked as one stream (GET, in parts of NET_DL_LIST), the stream's ring emptied, its archive
   opened (the replay is a file of its own). 0: refused (the caller moves on). */
static void client_get(CItem *c, uint64_t first);

/* ---- the downloaded item's zip (the port's archive, ~Mod Archives: read by modfs.c) ----
   Its members as they came: a file sent as its own bytes stored (read in place), a zip member of the server's sent
   deflated kept deflated (unpacked once into the cache when read, as any mod's zip), never compressed again. Each
   member's local header is written before its bytes (the manifest gives its sizes and CRC-32), its bytes as they come,
   through a buffer of 256 KiB. */

#define ZIP_BUF (256 * 1024)

static int zip_flush(ZipW *z) {
    int ok = !z->bn || plat_write(z->fd, z->buf, z->bn) == (int)z->bn;
    z->bn = 0;
    return ok;
}

static int zip_write(ZipW *z, const void *d, size_t n) {
    if (!z->buf) z->buf = xmalloc(ZIP_BUF);
    if (z->bn + n > ZIP_BUF && !zip_flush(z)) return 0;
    if (n >= ZIP_BUF) {
        if (plat_write(z->fd, d, n) != (int)n) return 0;
    } else {
        memcpy(z->buf + z->bn, d, n);
        z->bn += n;
    }
    z->at += n;
    return 1;
}

/* A member's local header (the date 1980-01-01, no extra field): stored or deflated, its CRC-32 and sizes the
   manifest's; its bytes follow as they come. 0: the archive would pass the zip's 32-bit offsets or 65535 members. */
static int zip_member(ZipW *z, const char *name, int method, uint32_t crc, uint64_t csize, uint64_t usize) {
    uint8_t h[30];
    size_t nl = strlen(name);
    if (z->at + 30 + nl + csize >= GIB_4 || usize >= GIB_4 || z->n >= 65535) return 0;
    if (z->n == z->cap) {
        z->cap = z->cap ? z->cap * 2 : 64;
        z->e = xrealloc(z->e, sizeof(*z->e) * (size_t)z->cap);
    }
    str_copy(z->e[z->n].name, sizeof(z->e[0].name), name);
    z->e[z->n].crc = crc;
    z->e[z->n].csize = (uint32_t)csize;
    z->e[z->n].usize = (uint32_t)usize;
    z->e[z->n].off = (uint32_t)z->at;
    z->e[z->n].method = (uint16_t)method;
    write_le32(h, 0x04034b50u);
    write_le16(h + 4, 20);
    write_le16(h + 6, 0);
    write_le16(h + 8, (unsigned)method);
    write_le16(h + 10, 0);
    write_le16(h + 12, 0x21);
    write_le32(h + 14, crc);
    write_le32(h + 18, (uint32_t)csize);
    write_le32(h + 22, (uint32_t)usize);
    write_le16(h + 26, (unsigned)nl);
    write_le16(h + 28, 0);
    if (!zip_write(z, h, 30) || !zip_write(z, name, nl)) return 0;
    z->n++;
    return 1;
}

static int zip_end(ZipW *z) {
    uint8_t c[46], e[22];
    uint64_t cd = z->at;
    int k;
    for (k = 0; k < z->n; k++) {
        size_t nl = strlen(z->e[k].name);
        write_le32(c, 0x02014b50u);
        write_le16(c + 4, 20);
        write_le16(c + 6, 20);
        write_le16(c + 8, 0);
        write_le16(c + 10, z->e[k].method);
        write_le16(c + 12, 0);
        write_le16(c + 14, 0x21);
        write_le32(c + 16, z->e[k].crc);
        write_le32(c + 20, z->e[k].csize);
        write_le32(c + 24, z->e[k].usize);
        write_le16(c + 28, (unsigned)nl);
        write_le16(c + 30, 0);
        write_le16(c + 32, 0);
        write_le16(c + 34, 0);
        write_le16(c + 36, 0);
        write_le32(c + 38, 0);
        write_le32(c + 42, z->e[k].off);
        if (!zip_write(z, c, 46) || !zip_write(z, z->e[k].name, nl)) return 0;
    }
    if (z->at >= GIB_4) return 0;
    write_le32(e, 0x06054b50u);
    write_le16(e + 4, 0);
    write_le16(e + 6, 0);
    write_le16(e + 8, (unsigned)z->n);
    write_le16(e + 10, (unsigned)z->n);
    write_le32(e + 12, (uint32_t)(z->at - cd));
    write_le32(e + 16, (uint32_t)cd);
    write_le16(e + 20, 0);
    return zip_write(z, e, 22) && zip_flush(z);
}

/* ---- the client ---- */

NetDlClient C = {.fd = -1, .zip = {.fd = -1}, .refeed_fd = -1, .resumed_k = -1};
/* An archive kept since the lists were last read (also by a download that stopped before its end): mounted by the
   caller (netdl_client_added). */
int g_added;
/* (The two files' handles start at -1: a program's first net_close, at its first join, stops the client with
   netdl_client_stop, which closed handle 0 while it was another reader's: the music's stream on the sound thread, which
   later closed it again while it was a download's archive: "it could not be added to its archive".) */

void netdl_client_start(const char *root, const char *own_root, const char *server, const char *address, int served, int asked,
                        NetDlSend send, NetDlRaw raw, NetDlLog log) {
    netdl_client_stop();
    g_netdl_log = log;
    str_copy(C.root, sizeof(C.root), root ? root : "");
    str_copy(C.own, sizeof(C.own), own_root ? own_root : "");
    snprintf(C.server, sizeof(C.server), "%s (%s)", server ? server : "", address ? address : "");
    C.served = served;
    C.asked = asked;
    C.send = send;
    C.raw = raw;
    C.fd = -1;
    C.zip.fd = -1;
    C.refeed_fd = -1;
    C.resumed_k = -1;
    C.wcur = -1;
    if (thread_mutex_create(&C.wlock, "netdl writer") == 0) {
        C.wrun = 1;
        /* (below the game's threads: a download never takes a frame's time) */
        C.wthreaded = thread_create_prio(&C.writer, "netdl writer", writer_main, 0, THREAD_CORE_ANY, 256 * 1024,
                                         THREAD_PRIO_BACKGROUND) == 0;
        if (!C.wthreaded) C.wrun = 0;
    }
    C.t0 = thread_now_s();
    C.state = served && asked ? NETDL_WAIT : NETDL_DONE;
    /* (this machine's archives are indexed once the maps of the archives to download are here: idx_start) */
    if (served && !asked) netdl_say("netdl: the server serves its files; Request Autodownloads is 0 and ~Mod Downloads off here: nothing asked");
}

void citem_free(CItem *c) {
    free(c->midx);
    free(c->ask_r);
    free(c->e);
    free(c->have);
    free(c->miss);
    memset(c, 0, sizeof(*c));
}

static void zip_close(void) {
    if (C.zip.fd >= 0) plat_close(C.zip.fd);
    free(C.zip.e);
    free(C.zip.buf);
    memset(&C.zip, 0, sizeof(C.zip));
    C.zip.fd = -1;
    if (C.refeed_fd >= 0) plat_close(C.refeed_fd);
    C.refeed_fd = -1;
    C.refeed_left = 0;
}

/* The item's archive given up (refused): its .part and its journal removed. */
static void zip_abort(void) {
    zip_close();
    if (C.zip_tmp[0]) plat_remove(C.zip_tmp);
    if (C.done_path[0]) plat_remove(C.done_path);
    C.zip_tmp[0] = C.done_path[0] = 0;
}

/* The download stopped before its end (the connection lost, the join left): the item's .part and journal kept as they
   are (its bytes written out), to go on at the next join that asks the same files. */
static void zip_keep(void) {
    if (C.zip.fd >= 0 && C.zip.bn) plat_write(C.zip.fd, C.zip.buf, C.zip.bn);
    zip_close();
    C.zip_tmp[0] = C.done_path[0] = 0;
}

void netdl_client_stop(void) {
    int k;
    if (C.ithreaded) {
        C.irun = 0;
        thread_join(&C.indexer);
        C.ithreaded = 0;
    }
    if (C.idx) {
        for (k = 0; k < C.idx_n; k++) {
            if (C.idx[k].fd >= 0) plat_close(C.idx[k].fd);
            netarc_map_free(&C.idx[k].map);
        }
        free(C.idx);
        C.idx = 0;
        C.idx_n = 0;
    }
    free(C.isize);
    if (C.wthreaded) {
        C.wrun = 0;
        thread_join(&C.writer);
        C.wthreaded = 0;
        thread_mutex_free(&C.wlock);
    }
    if (C.state == NETDL_GET && C.zip.fd >= 0 && C.cur >= 0 && C.cur < NET_DL_IDS) {
        CItem *c = &C.it[C.cur];
        netdl_say("netdl: the download stopped: %s's %d checked file(s) of %d kept in Mods/Downloading; it goes on where it stopped at "
            "the next join that offers it",
            c->off.name, C.cur_k < c->nmiss ? C.cur_k : c->nmiss, c->nmiss);
        zip_keep();
    }
    if (C.fd >= 0) {
        plat_close(C.fd);
        /* "A file was not done downloading so it will deleted from disk" (FileTransfer.cpp). */
        plat_remove(C.tmp);
    }
    C.fd = -1;
    netwire_free(&C.wire);
    zip_abort();
    netflow_rx_close(&C.rx);
    for (k = 0; k < NET_DL_ARCS; k++) {
        if (C.arc[k].state == CA_GET) {
            /* a download that stopped: its journal written (the pieces written whole), its part kept */
            arc_journal_write(&C.arc[k]);
            netdl_say("netdl: the download of the archive %s stopped: %u of its %u pieces kept in Mods/Downloading; it goes on where it "
                "stopped at the next join that offers it", C.arc[k].name, C.arc[k].jdone, C.arc[k].n);
        }
        arc_free(&C.arc[k]);
    }
    for (k = 0; k < NET_DL_IDS; k++) citem_free(&C.it[k]);
    memset(&C, 0, sizeof(C));
    /* (every handle back to -1: a 0 left here would close another reader's handle 0 at the next stop, the fault again:
       seen as "the file could not be written") */
    C.fd = -1;
    C.zip.fd = -1;
    C.refeed_fd = -1;
    C.resumed_k = -1;
}

int netdl_client_state(void) {
    return C.state;
}

int client_send(const NetFiles *f) {
    uint8_t pl[NET_PAYLOAD];
    int n = net_write_files(pl, NET_PAYLOAD, f);
    return n > 0 && C.send && C.send(-1, pl, n);
}

/* Whether this machine has an item's key file (the series by its rFm name, the track by its GDB, a car by its VEH). */
static int key_known(const NetDlItem *o) {
    char path[PATH_CAP];
    PlatStat st;
    if (o->kind == NET_DL_RFM) {
        snprintf(path, sizeof(path), "%s/rFm/%s", C.root, o->name);
        return plat_stat(path, &st) == 0;
    }
    return g_known ? g_known(o->kind, o->name) : 0;
}

/* Mods/Servers/<the first 8 bytes of its directory's SHA-256 in hex>/<its name>: the server's archive kept apart when
   this machine has another of that name (the player's file is never written over). */
static void arc_copy_rel(const CArc *x, char *out, size_t cap) {
    char hex[17];
    int k;
    for (k = 0; k < 8; k++) snprintf(hex + 2 * k, 3, "%02x", x->cdsha[k]);
    snprintf(out, cap, "%s/%s/%s", MODFS_SERVERS, hex, x->name);
}

/* Whether the archive at Mods/<rel> is the server's: the same size and directory's SHA-256 (its fingerprint). */
static int arc_same_at(const CArc *x, const char *rel) {
    char p[PATH_CAP];
    uint64_t size;
    uint8_t cd[32];
    if (!x->size) return 0;
    snprintf(p, sizeof(p), "%s/Mods/%s", C.root, rel);
    return netarc_cd_sha(p, &size, cd) && size == x->size && memcmp(cd, x->cdsha, 32) == 0;
}

void client_refuse(const char *english, ...) {
    char line[200];
    va_list ap, ap2;
    if (C.refusal[0]) return;
    va_start(ap, english);
    va_copy(ap2, ap);
    vsnprintf(line, sizeof(line), english, ap);
    vsnprintf(C.refusal, sizeof(C.refusal), port_tr(english), ap2);
    va_end(ap2);
    va_end(ap);
    netdl_say("netdl: this machine cannot join: %s", line);
}

/* The name the player knows an item by in a refusal: its archive's (the first of the server's that holds it), else its
   own. */
static const char *item_where(int k) {
    int a;
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].announced && ((C.arc[a].amask >> k) & 1)) return C.arc[a].name;
    return C.it[k].off.name;
}

static void client_want(void) {
    NetFiles f;
    int k, a, arcs = 0;
    uint64_t in = 0, out = 0;
    /* Protocol 21 (the author's rule; docs/MULTIPLAYER.md, "Same name, other content"): the session's track and cars
       are the server's archives, each known by its name and its fingerprint (its size and its directory's SHA-256),
       never by a name alone. Each one: this machine's own of that name when it is the same, else the copy a download
       made before (Mods/Servers/<fingerprint>/<name>) when it is the same, else, sent whole, downloaded (to Mods/<name>
       when the name is free, else kept apart under Mods/Servers: the player's file is never written over), even when
       another archive here holds a track or a car of that name: the session reads it first (modfs_session). Not sent
       whole (a program in it, its layout): another of that name here refuses the join (without the server's
       fingerprint, its items' files decide); none here, its items' files are compared one by one. An item every archive
       of which is the session's is covered; any other item's files are compared with this machine's by their content
       (client_box). */
    for (a = 0; a < C.arcs_total; a++) {
        CArc *x = &C.arc[a];
        char local[PATH_CAP], copy[MODFS_SESSION_PATH];
        PlatStat st;
        int own = 0, safe;
        if (!x->announced) continue;
        safe = arc_name_ok(x->name);
        if (x->is_whole && !safe) {
            x->is_whole = 0;
            str_copy(x->why, sizeof(x->why), "its name is not one the port takes");
        }
        if (safe) {
            /* this machine's own of that name: at the top of Mods or in one of its categories (modfs.h
               modfs_find_archive, the place the port reads it from) */
            own = modfs_find_archive(C.root, x->name, x->own, sizeof(x->own));
            snprintf(local, sizeof(local), "%s/Mods/%s", C.root, x->own);
            own = own && plat_stat(local, &st) == 0 && !st.is_dir;
            arc_copy_rel(x, copy, sizeof(copy));
            if (own && arc_same_at(x, x->own)) x->same = 1, str_copy(x->rel, sizeof(x->rel), x->own);
            else if (arc_same_at(x, copy)) x->same = 1, str_copy(x->rel, sizeof(x->rel), copy);
        }
        if (x->same) {
            in |= x->amask;
            netdl_say("netdl: the server's archive %s is here the same (%.1f MiB, its directory's SHA-256)%s%s: read first for the session", x->name,
                (double)x->size / 1048576.0, strchr(x->rel, '/') ? " as Mods/" : "", strchr(x->rel, '/') ? x->rel : "");
            continue;
        }
        if (!x->is_whole) {
            if (own && x->size && x->dirlen) {
                /* protocol 22: its directory asked, then only the members that differ or are missing here (diff_plan) */
                x->diff = 1;
                in |= x->amask;
                arcs++;
                netdl_say("netdl: the server's archive %s differs from the one of that name here (%.1f MiB here, %.1f MiB on the server, "
                    "their directories' SHA-256) and is not sent whole (%s): only its members that differ or are missing here are "
                    "asked, kept apart (protocol 22)", x->name, (double)st.size / 1048576.0, (double)x->size / 1048576.0, x->why);
            } else if (own && x->size) {
                x->clash = 1;
                netdl_say("netdl: the server's archive %s differs from the one of that name here (%.1f MiB here, %.1f MiB on the server, "
                    "their directories' SHA-256) and is not sent whole (%s)", x->name, (double)st.size / 1048576.0, (double)x->size / 1048576.0, x->why);
                client_refuse("%.32s differs from the server's, which cannot send it whole.", x->name);
            } else if (own) {
                x->clash = 2;
                netdl_say("netdl: the server's archive %s is not sent whole (%s) and has no fingerprint; this machine has one of that name: "
                    "its items' files are compared one by one (one that differs refuses the join)", x->name, x->why);
            } else {
                netdl_say("netdl: the server's archive %s is not sent whole (%s): its items' files are compared one by one", x->name, x->why);
            }
            continue;
        }
        x->kind = own ? NET_DL_UPDATE : NET_DL_ARCHIVE;
        str_copy(x->rel, sizeof(x->rel), own ? copy : x->name);
        x->wanted = 1;
        in |= x->amask;
        arcs++;
        if (own)
            netdl_say("netdl: the server's archive %s (%.1f MiB, %llu members) differs from the one of that name here: the server's is kept "
                "apart as Mods/%s for its sessions (the one here is not touched)", x->name, (double)x->size / 1048576.0,
                (unsigned long long)x->members, x->rel);
        else
            netdl_say("netdl: the server's archive %s (%.1f MiB, %llu members) is not here: it is sent whole", x->name, (double)x->size / 1048576.0,
                (unsigned long long)x->members);
    }
    /* (an item one of whose archives is not the session's: its files compared; protocol 22: an archive read as the
       server's is the session's) */
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].announced && !C.arc[a].same && !C.arc[a].wanted && !C.arc[a].diff) out |= C.arc[a].amask;
    C.want_done = 1;
    if (C.refusal[0]) {
        C.state = NETDL_DONE;
        return;
    }
    memset(&f, 0, sizeof(f));
    f.kind = NET_FL_WANT;
    for (k = 0; k < C.total; k++) {
        CItem *c = &C.it[k];
        if (((in >> k) & 1) && !((out >> k) & 1)) continue;
        c->wanted = 1;
        f.want[f.count++] = (uint8_t)k;
        netdl_say("netdl: the server's %s %s %s: its files compared with this machine's by their content (%d files, %.1f MiB)",
            c->off.kind == NET_DL_RFM ? "series" : c->off.kind == NET_DL_TRACK ? "track" : "vehicle", c->off.name,
            key_known(&c->off) ? "is here by its name" : "is not on this machine", c->off.files, (double)c->off.bytes / 1048576.0);
    }
    if (!f.count && !arcs) {
        netdl_say("netdl: the server's %d item(s) are here the same (their archives' fingerprints): nothing to download", C.total);
        C.state = NETDL_DONE;
        return;
    }
    if (f.count) client_send(&f);
    if (arcs && !arc_maps_next()) client_check_ready();
}

/* ---- a download that stopped goes on (docs/MULTIPLAYER.md, "The downloads' speed") ----
   An item's archive is written as Mods/Downloading/<item>.<key>.zip.part, its journal <item>.<key>.done beside it (the
   count of its members checked and written out); the key is the digest of the item's missing files as the manifest
   gives them (path, sizes, form, CRC-32, SHA-256), so that only the same files go on. Its members' places follow from
   the manifest (each one's local header and its bytes on the way): the next join that asks the same files keeps the
   members the journal counts, checks again the bytes of the member begun (netwire.h, a few MiB a frame) and asks the
   server for the rest from there. Once the item is whole the archive takes its name in Mods and the journal goes. */

static void item_key(const CItem *c, char out[17]) {
    NetSha256 h;
    uint8_t d[32], b[24];
    char head[96];
    int i, k;
    net_sha256_init(&h);
    snprintf(head, sizeof(head), "Open-rFactor download|%d|%d|", c->off.kind, c->nmiss);
    net_sha256_add(&h, head, strlen(head));
    net_sha256_add(&h, c->off.name, strlen(c->off.name) + 1);
    for (i = 0; i < c->nmiss; i++) {
        const NetDlEntry *e = &c->e[c->miss[i]];
        net_sha256_add(&h, e->path, strlen(e->path) + 1);
        write_le32(b, (uint32_t)e->size), write_le32(b + 4, (uint32_t)(e->size >> 32));
        write_le32(b + 8, (uint32_t)e->wsize), write_le32(b + 12, (uint32_t)(e->wsize >> 32));
        write_le32(b + 16, e->crc), write_le32(b + 20, e->wire);
        net_sha256_add(&h, b, sizeof(b));
        net_sha256_add(&h, e->sha, 32);
    }
    net_sha256_end(&h, d);
    for (k = 0; k < 8; k++) snprintf(out + 2 * k, 3, "%02x", d[k]);
}

static void part_paths(const CItem *c, char *part, char *done) {
    char stem[NET_DL_NAME + 1], *dot, *q;
    str_copy(stem, sizeof(stem), c->off.name);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    for (q = stem; *q; q++)
        if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_' || *q == '-')) *q = '_';
    snprintf(part, PATH_CAP, "%s/Mods/Downloading/%s.%s.zip.part", C.root, stem, c->key);
    snprintf(done, PATH_CAP, "%s/Mods/Downloading/%s.%s.done", C.root, stem, c->key);
}

/* The journal's count of members (0..max), -1 none or not one of the port's (read bounded: 256 bytes). */
static int journal_read(const char *path, int max) {
    char t[257], *m;
    int fd = plat_open(path, PLAT_O_READ), n;
    long v;
    if (fd < 0) return -1;
    n = plat_read(fd, t, 256);
    plat_close(fd);
    if (n <= 0) return -1;
    t[n] = 0;
    if (strncmp(t, "Open-rFactor download", 21) != 0 || !(m = strstr(t, "\nmembers "))) return -1;
    v = strtol(m + 9, 0, 10);
    return v >= 0 && v <= max ? (int)v : -1;
}

static void journal_write(const CItem *c, int members) {
    char t[200];
    int fd = plat_open(C.done_path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC), n;
    if (fd < 0) return;
    n = snprintf(t, sizeof(t), "Open-rFactor download\nitem %s\nmembers %d\n", c->off.name, members);
    plat_write(fd, t, (size_t)n);
    plat_close(fd);
}

/* Where member k of the item's archive starts (its local header), the members before it written whole. */
static uint64_t member_offset(const CItem *c, int k) {
    uint64_t at = 0;
    int i;
    for (i = 0; i < k && i < c->nmiss; i++) at += 30 + strlen(c->e[c->miss[i]].path) + c->e[c->miss[i]].wsize;
    return at;
}

/* What a download that stopped left of the item (its .part, its journal): the bytes kept, the members checked; 0 none. */
static uint64_t item_kept(CItem *c, int *members, uint64_t *part_size) {
    char part[PATH_CAP], done[PATH_CAP];
    PlatStat st;
    int n;
    uint64_t at, data, kept = 0;
    *members = 0;
    *part_size = 0;
    if (c->off.kind == NET_DL_REPLAY || !c->nmiss) return 0;
    /* (a part of an archive's members keeps the key its directory gave: diff_key) */
    if (!c->chunk) item_key(c, c->key);
    part_paths(c, part, done);
    n = journal_read(done, c->nmiss);
    if (n < 0 || plat_stat(part, &st) != 0 || st.is_dir || (uint64_t)st.size < (at = member_offset(c, n))) return 0;
    for (*members = 0; *members < n; (*members)++) kept += c->e[c->miss[*members]].wsize;
    if (n < c->nmiss) {
        data = at + 30 + strlen(c->e[c->miss[n]].path);
        if ((uint64_t)st.size > data) kept += (uint64_t)st.size - data < c->e[c->miss[n]].wsize ? (uint64_t)st.size - data : c->e[c->miss[n]].wsize;
    }
    *part_size = (uint64_t)st.size;
    return kept;
}

/* Whether the file this machine reads at the entry's path is the server's (protocol 21): 1 the same (its size and
   CRC-32: a zip's member by its directory's record, any other file read through), 0 none here, -1 another content. */
static int local_same(const NetDlEntry *e, uint64_t *read_bytes) {
    static uint8_t buf[1u << 18];
    char path[PATH_CAP];
    PlatStat st;
    uint64_t size;
    uint32_t crc;
    uLong h;
    int fd, r;
    snprintf(path, sizeof(path), "%s/%s", C.root, e->path);
    if (plat_stat(path, &st) != 0 || st.is_dir) return 0;
    if ((uint64_t)st.size != e->size) return -1;
    if (modfs_member_crc(path, &size, &crc)) return size == e->size && crc == e->crc ? 1 : -1;
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    h = crc32(0L, Z_NULL, 0);
    while ((r = plat_read(fd, buf, sizeof(buf))) > 0) {
        h = crc32(h, buf, (uInt)r);
        *read_bytes += (uint64_t)r;
    }
    plat_close(fd);
    return r == 0 && (uint32_t)h == e->crc ? 1 : -1;
}

/* An item's archive kept apart (its files here differ from the server's): Mods/Servers/<its download's key>/<its
   name> (downloaded).zip. */
void item_copy_rel(const CItem *c, char *out, size_t cap) {
    char stem[NET_DL_NAME + 1], *dot, *q;
    str_copy(stem, sizeof(stem), c->off.name);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    for (q = stem; *q; q++)
        if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_' || *q == '-')) *q = '_';
    snprintf(out, cap, "%s/%s/%s (downloaded).zip", MODFS_SERVERS, c->key, stem);
}

/* What the box adds up (client_box): the bytes to download, the largest file (its temporary copy), and the items'
   files compared with this machine's: the same, missing, different, the bytes read to compare them. */
typedef struct BoxTally {
    uint64_t total_bytes, largest, read_bytes;
    int same_n, miss_n, diff_n;
} BoxTally;

/* The archives sent whole: a line each in the box (the ones the server announced and cannot send: a note each). */
static void box_archives(BoxTally *t) {
    int k, i;
    for (k = 0; k < C.arcs_total; k++) {
        CArc *a = &C.arc[k];
        int b;
        if (a->announced && !a->is_whole && !a->same && !a->diff && C.box.notes < NET_DL_ARCS) {
            snprintf(C.box.note[C.box.notes++], sizeof(C.box.note[0]), "%s: %s", a->name, a->why);
            continue;
        }
        if (!a->wanted || a->state != CA_PLANNED || C.box.items >= NET_DL_BOX) continue;
        b = C.box.items++;
        str_copy(C.box.name[b], sizeof(C.box.name[0]), a->name);
        C.box.kind[b] = a->kind;
        C.box.bytes[b] = a->need;
        C.box.whole[b] = a->size;
        C.box.files[b] = (int)a->members;
        t->total_bytes += a->need;
        C.box.kept += a->kept;
        C.all_bytes += a->size;
        if (a->rec)
            for (i = 0; i < (int)a->n; i++) t->largest = a->rec[i].len > t->largest ? a->rec[i].len : t->largest;
    }
}

/* Protocol 22: a part of an archive's members that differ or are missing here: all of them, kept apart
   (Mods/Servers/<its key>/); one line per archive in the box. */
static void box_archive_part(CItem *c, BoxTally *t) {
    uint64_t item_bytes = 0, item_largest = 0, part;
    int b, i, members;
    c->miss = xmalloc(sizeof(int) * (size_t)(c->total ? c->total : 1));
    c->nmiss = 0;
    c->differs = 1;
    for (i = 0; i < c->total; i++) {
        c->miss[c->nmiss++] = i;
        item_bytes += c->e[i].wsize;
        if (c->e[i].wsize > item_largest) item_largest = c->e[i].wsize;
    }
    C.all_bytes += item_bytes;
    if (item_largest > t->largest) t->largest = item_largest;
    c->kept = item_kept(c, &members, &part);
    C.box.kept += c->kept;
    for (b = 0; b < C.box.items && !(C.box.kind[b] == NET_DL_DIFF && strcmp(C.box.name[b], c->off.name) == 0); b++) {
    }
    if (b == C.box.items) {
        if (C.box.items >= NET_DL_BOX) return;
        C.box.items++;
        str_copy(C.box.name[b], sizeof(C.box.name[0]), c->off.name);
        C.box.kind[b] = NET_DL_DIFF;
        C.box.whole[b] = C.arc[c->carc].size;
    }
    C.box.bytes[b] += item_bytes;
    C.box.files[b] += c->nmiss;
    t->total_bytes += item_bytes;
}

/* A file of item k the port reads that the server cannot send (protocol 21): this machine cannot know it is the
   server's; the join is refused, the file and the archive named. */
static void box_item_held(const CItem *c, int k) {
    char file[NET_DL_TEXT + 1], base[NET_DL_TEXT + 1], *cut;
    str_copy(file, sizeof(file), c->held_text);
    cut = strstr(file, " (");
    if (cut) *cut = 0;
    base_of(file, base, sizeof(base));
    netdl_say("netdl: %s holds %d file(s) the server cannot send, the first %s", c->off.name, c->held, c->held_text);
    client_refuse("%.32s of %.32s cannot be sent by the server.", base, item_where(k));
}

/* Item k's files compared with this machine's by their content: the ones missing or different here listed (c->miss),
   their bytes and the largest; first_diff: the first one that differs. */
static void box_item_compare(CItem *c, int k, BoxTally *t, uint64_t *item_bytes, uint64_t *item_largest, const char **first_diff) {
    int i;
    c->miss = xmalloc(sizeof(int) * (size_t)(c->total ? c->total : 1));
    c->nmiss = 0;
    c->differs = 0;
    for (i = 0; i < c->total; i++) {
        /* (the server's replay is always fetched: kept in the replays' folder under a name of its own) */
        int r = c->off.kind == NET_DL_REPLAY ? 0 : local_same(&c->e[i], &t->read_bytes);
        if (r > 0) {
            t->same_n++;
            continue;
        }
        /* A file an item before this one brings already (a car's shared files, its other teams' items). */
        {
            int j, m, dup = 0;
            for (j = 0; j < k && !dup; j++)
                for (m = 0; m < C.it[j].nmiss && !dup; m++) dup = strcasecmp(C.it[j].e[C.it[j].miss[m]].path, c->e[i].path) == 0;
            if (dup) continue;
        }
        if (r < 0) {
            t->diff_n++;
            if (!c->differs++) *first_diff = c->e[i].path;
        } else if (c->off.kind != NET_DL_REPLAY) {
            t->miss_n++;
        }
        c->miss[c->nmiss++] = i;
        *item_bytes += c->e[i].wsize;
        if (c->e[i].wsize > *item_largest) *item_largest = c->e[i].wsize;
    }
}

/* Item k's files that differ here: said, and the join refused when an archive that holds them cannot be sent whole. */
static void box_item_differs(const CItem *c, int k, const char *first_diff) {
    int a;
    netdl_say("netdl: %s: %d of its files here differ from the server's (the first %s): the server's are read first for the session",
        c->off.name, c->differs, first_diff ? first_diff : "");
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].clash == 2 && ((C.arc[a].amask >> k) & 1))
            client_refuse("%.32s differs from the server's, which cannot send it whole.", C.arc[a].name);
}

/* The files that differ kept apart (Mods/Servers/<its download's key>): one made by a join before is taken again
   (then 1: nothing to download). */
static int box_item_kept_apart(CItem *c) {
    char rel[MODFS_SESSION_PATH], full[PATH_CAP];
    PlatStat st;
    item_key(c, c->key);
    item_copy_rel(c, rel, sizeof(rel));
    snprintf(full, sizeof(full), "%s/Mods/%s", C.root, rel);
    if (c->differs && plat_stat(full, &st) == 0 && !st.is_dir) {
        str_copy(c->zrel, sizeof(c->zrel), rel);
        netdl_say("netdl: %s: the server's files kept by a join before (Mods/%s): read first for the session", c->off.name, rel);
        c->nmiss = 0;
        return 1;
    }
    return 0;
}

/* Item c's line in the box: its files to download, their bytes, its authors and source. */
static void box_item_line(const CItem *c, BoxTally *t) {
    int b = C.box.items++, i;
    uint64_t bytes = 0;
    for (i = 0; i < c->nmiss; i++) bytes += c->e[c->miss[i]].wsize;
    str_copy(C.box.name[b], sizeof(C.box.name[0]), c->off.name);
    C.box.kind[b] = c->off.kind;
    C.box.bytes[b] = bytes;
    C.box.files[b] = c->nmiss;
    str_copy(C.box.authors[b], sizeof(C.box.authors[0]), c->authors);
    str_copy(C.box.source[b], sizeof(C.box.source[0]), c->source);
    t->total_bytes += bytes;
}

/* Item k of the manifests in the box: a part of an archive, a file the server cannot send (the join refused), or its
   files compared with this machine's, the ones missing or different to download. */
static void box_item(int k, BoxTally *t) {
    CItem *c = &C.it[k];
    uint64_t item_bytes = 0, item_largest = 0, part;
    const char *first_diff = 0;
    int members;
    if (!c->wanted || c->refused) return;
    if (c->chunk) {
        box_archive_part(c, t);
        return;
    }
    if (c->held && c->off.kind != NET_DL_REPLAY) {
        box_item_held(c, k);
        return;
    }
    box_item_compare(c, k, t, &item_bytes, &item_largest, &first_diff);
    if (!c->nmiss) return;
    if (c->differs) box_item_differs(c, k, first_diff);
    if (c->off.kind != NET_DL_REPLAY && box_item_kept_apart(c)) return;
    C.all_bytes += item_bytes;
    if (item_largest > t->largest) t->largest = item_largest;
    c->kept = item_kept(c, &members, &part);
    C.box.kept += c->kept;
    if (C.box.items < NET_DL_BOX) box_item_line(c, t);
}

/* The free space where the downloads go (the player's installation or the port's own folder), and whether there is
   room: the archive, the largest file's temporary copy and 64 MiB to spare. */
static uint64_t box_space(uint64_t total_bytes, uint64_t largest) {
    uint64_t space = 0, total = 0;
    if (g_test_free >= 0) {
        space = (uint64_t)(g_test_free * 1048576.0);
        C.box.free_space = space;
        C.box.no_room = space < total_bytes + largest + 64ull * 1024 * 1024;
    } else if (plat_space(C.box.not_own || !C.own[0] ? C.root : C.own, &space, &total)) {
        C.box.free_space = space;
        C.box.no_room = space < total_bytes + largest + 64ull * 1024 * 1024;
    }
    return space;
}

/* The box once every manifest asked is here: the files this machine lacks or has otherwise (protocol 21: compared by
   their content), their total, the free space. */
static void client_box(void) {
    BoxTally t;
    uint64_t space;
    double t_cmp = thread_now_s();
    int k, a;
    memset(&t, 0, sizeof(t));
    memset(&C.box, 0, sizeof(C.box));
    str_copy(C.box.server, sizeof(C.box.server), C.server);
    box_archives(&t);
    for (k = 0; k < NET_DL_IDS; k++) box_item(k, &t);
    if (t.same_n + t.miss_n + t.diff_n)
        netdl_say("netdl: the items' files compared with this machine's by their content: %d the same, %d missing, %d different (%.1f MiB read, "
            "the others by their zip's record) in %.0f ms", t.same_n, t.miss_n, t.diff_n, (double)t.read_bytes / 1048576.0,
            (thread_now_s() - t_cmp) * 1000.0);
    if (C.refusal[0]) {
        C.state = NETDL_DONE;
        return;
    }
    C.box.total = t.total_bytes + C.box.kept;
    /* (the bytes a download that stopped kept, the pieces this machine has, are not asked again: the space: the rest, and
       the whole archive written beside them) */
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].wanted && C.arc[a].state == CA_PLANNED) t.total_bytes += C.arc[a].kept;
    if (!C.box.items) {
        netdl_say("netdl: every file of the items asked is here already: nothing to download");
        C.state = NETDL_DONE;
        return;
    }
    /* Only into the port's own folder (an Open-rFactor copy, the Vita's folder): never the player's installation. The
       server's replay goes to the replays' folder, which is always the port's own (replay_dir: under plat_own_root). */
    C.box_mods = C.box.notes > 0;
    for (k = 0; k < C.box.items; k++) C.box_mods |= C.box.kind[k] != NET_DL_REPLAY;
    C.box.not_own = C.box_mods && strcasecmp(C.root, C.own) != 0;
    space = box_space(t.total_bytes, t.largest);
    C.state = NETDL_ASK;
    C.box_ready = 1;
    netdl_say("netdl: the box: %d item(s), %.1f MiB from %s (%.1f MiB of them already on this machine); free space %.1f MiB%s%s",
        C.box.items, (double)C.box.total / 1048576.0, C.server, (double)C.box.kept / 1048576.0,
        (double)space / 1048576.0, C.box.no_room ? " (not enough: the download is not offered)" : "",
        C.box.not_own ? " (the game's folder is the player's own installation: downloads are not written there)" : "");
}

static void item_refuse(CItem *c, const char *why, const char *what) {
    if (!c->refused) netdl_say("netdl: %s refused: %s%s%s", c->off.name, what ? what : "", what ? ": " : "", why);
    c->refused = 1;
}

static void client_check_ready(void) {
    int k, pending = arcs_pending();
    for (k = 0; k < NET_DL_IDS; k++) {
        CItem *c = &C.it[k];
        if (c->wanted && !c->refused && (!c->credit || c->got < c->total)) pending = 1;
    }
    if (!pending && C.state == NETDL_WAIT) client_box();
}

void netdl_client_in(const NetFiles *f) {
    int k;
    /* (the server answers: the wait for its files goes on, protocol 22's parts hashed there one after the other) */
    if (C.state == NETDL_WAIT) C.t0 = thread_now_s();
    if (f->kind == NET_FL_OFFER) {
        if (C.state != NETDL_WAIT) return;
        if (f->total > REPLAY_ITEM || f->first + f->count > f->total) return;
        C.total = f->total;
        if (f->first == 0) C.arcs_total = f->arcs;
        for (k = 0; k < f->count; k++) C.it[f->first + k].off = f->items[k];
        C.offers += f->count;
        C.t0 = thread_now_s();
        if (C.offers >= C.total && !C.offers_done) {
            C.offers_done = 1;
            netdl_say("netdl: the server offers %d item(s) and %d archive(s) that hold them", C.total, C.arcs_total);
            if (C.arcs_got >= C.arcs_total) client_want();
        }
    } else if (f->kind == NET_FL_ARCHIVE) {
        CArc *a = f->item < NET_DL_ARCS ? &C.arc[f->item] : 0;
        if (!a || a->announced || C.state != NETDL_WAIT || f->item >= C.arcs_total) return;
        a->announced = 1;
        a->is_whole = f->whole;
        a->fd = a->rfd = -1;
        str_copy(a->name, sizeof(a->name), f->name);
        str_copy(a->why, sizeof(a->why), f->source);
        a->size = f->asize;
        a->amask = f->amask;
        a->members = f->members;
        a->n = f->pieces;
        memcpy(a->sha, f->asha, 32);
        memcpy(a->cdsha, f->cdsha, 32);
        memcpy(a->mapsha, f->mapsha, 32);
        a->dirlen = f->dirlen;
        C.arcs_got++;
        C.t0 = thread_now_s();
        if (C.offers_done && C.arcs_got >= C.arcs_total) client_want();
    } else if (f->kind == NET_FL_CREDIT) {
        CItem *c = f->item < NET_DL_IDS ? &C.it[f->item] : 0;
        if (!c || !c->wanted || c->credit) return;
        if (f->total_files == 0 || f->total_files > NET_DL_FILES || (c->chunk && f->total_files != c->mn)) {
            item_refuse(c, "an empty or oversized manifest", 0);
        } else {
            c->credit = 1;
            c->total = f->total_files;
            c->e = xmalloc(sizeof(NetDlEntry) * (size_t)c->total);
            memset(c->e, 0, sizeof(NetDlEntry) * (size_t)c->total);
            c->have = xmalloc((size_t)c->total);
            memset(c->have, 0, (size_t)c->total);
            str_copy(c->authors, sizeof(c->authors), f->authors);
            str_copy(c->source, sizeof(c->source), f->source);
            c->held = c->chunk ? 0 : f->held;
            str_copy(c->held_text, sizeof(c->held_text), c->chunk ? "" : f->held_text);
            if (f->item == REPLAY_ITEM) {
                c->off.kind = NET_DL_REPLAY;
                str_copy(c->off.name, sizeof(c->off.name), f->name);
            }
        }
        client_check_ready();
    } else if (f->kind == NET_FL_MANIFEST) {
        CItem *c = f->item < NET_DL_IDS ? &C.it[f->item] : 0;
        if (!c || !c->wanted || !c->credit || c->refused) return;
        for (k = 0; k < f->count; k++) {
            int i = f->file_first + k;
            char norm[NET_DL_PATH + 1], why[96];
            const char *src;
            if (i >= c->total || c->have[i]) {
                item_refuse(c, "a manifest entry out of its range", 0);
                break;
            }
            if (c->chunk) {
                /* protocol 22: the member asked, as the server's directory gives it (its path as mounted, its size,
                   its CRC-32): the paths a session reads (under GameData or rFm, the download's rules); its compression
                   within the rules (a migrated host sends it as its own file holds it) */
                const CArc *x = &C.arc[c->carc];
                const DMem *m = &x->tab.m[c->midx[i]];
                if (!path_check(f->e[k].path, norm, sizeof(norm), why, sizeof(why), 1) || strcmp(norm, x->tab.pool + m->path) != 0 ||
                    f->e[k].size != m->usize || f->e[k].crc != m->crc ||
                    (f->e[k].wire != NET_WIRE_STORED && f->e[k].wire != NET_WIRE_DEFLATE) || !net_dl_sizes_ok(f->e[k].wire, f->e[k].size, f->e[k].wsize) ||
                    f->e[k].size > netdl_type_limit(norm, &src)) {
                    item_refuse(c, "a member that is not the one the server's directory gives", f->e[k].path);
                    break;
                }
                c->e[i] = f->e[k];
                str_copy(c->e[i].path, sizeof(c->e[i].path), norm);
                c->have[i] = 1;
                c->got++;
                continue;
            }
            /* The rules a downloaded file must follow (netdl_path_check): any entry off them refuses the whole item. */
            if (!netdl_path_check(f->e[k].path, norm, sizeof(norm), why, sizeof(why))) {
                item_refuse(c, why, f->e[k].path);
                break;
            }
            if (f->e[k].size > netdl_type_limit(norm, &src)) {
                char t[200];
                snprintf(t, sizeof(t), "%llu bytes, more than %s", (unsigned long long)f->e[k].size, src);
                item_refuse(c, t, norm);
                break;
            }
            if ((c->off.kind == NET_DL_REPLAY) != (strncasecmp(norm, "ReplayFridge/", 13) == 0)) {
                item_refuse(c, "a replay's path for another item, or the reverse", norm);
                break;
            }
            c->e[i] = f->e[k];
            str_copy(c->e[i].path, sizeof(c->e[i].path), norm);
            c->have[i] = 1;
            c->got++;
        }
        client_check_ready();
    } else if (f->kind == NET_FL_NO) {
        CItem *c = f->item < NET_DL_IDS ? &C.it[f->item] : 0;
        if (!c) return;
        if (f->item == NET_DL_ITEMS - 1 && C.smode != NET_GET_FILES && C.sarc >= 0 && C.sarc < NET_DL_ARCS) {
            /* the archive's stream refused by the server */
            arc_refuse(&C.arc[C.sarc], f->why == 2 ? "not in the server's map" : "the server cannot read it");
            client_stop_stream();
            C.smode = NET_GET_FILES;
            if (C.state == NETDL_WAIT) {
                if (!arc_maps_next()) client_check_ready();
            } else {
                client_advance(thread_now_s());
            }
            return;
        }
        if (C.state == NETDL_GET && C.cur == f->item) {
            client_drop(c, f->why == 1 ? "the server does not serve it" : f->why == 2 ? "not in the server's manifest" : "the server cannot read it", 0);
            client_advance(thread_now_s());
            return;
        }
        item_refuse(c, f->why == 1 ? "the server does not serve it" : f->why == 2 ? "not in the server's manifest" : "the server cannot read it",
                    0);
        client_check_ready();
    }
}

int netdl_client_box(NetDlBox *out) {
    if (C.state != NETDL_ASK || !C.box_ready) return 0;
    if (out) *out = C.box;
    return 1;
}

/* The name the item's archive takes in Mods once whole: "<item> (downloaded).zip", " (downloaded 2)"... when taken. */
static void client_zip_names(CItem *c) {
    char stem[NET_DL_NAME + 1], *dot, *q;
    int k;
    if (c->differs) {
        /* (protocol 21: its files here differ from the server's: kept apart, Mods/Servers/<its key>/, the port's own) */
        char rel[MODFS_SESSION_PATH], dir[PATH_CAP], *slash;
        item_copy_rel(c, rel, sizeof(rel));
        snprintf(C.zip_final, sizeof(C.zip_final), "%s/Mods/%s", C.root, rel);
        str_copy(dir, sizeof(dir), C.zip_final);
        slash = strrchr(dir, '/');
        if (slash) *slash = 0;
        make_dirs(dir);
        plat_remove(C.zip_final);
        return;
    }
    str_copy(stem, sizeof(stem), c->off.name);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    for (q = stem; *q; q++)
        if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_' || *q == '-')) *q = '_';
    /* (a name free at the top of Mods and in its categories: modfs.h, a name is one mod) */
    for (k = 1; k < 100; k++) {
        PlatStat st;
        char name[NET_DL_NAME + 32];
        if (k == 1) snprintf(name, sizeof(name), "%s (downloaded).zip", stem);
        else snprintf(name, sizeof(name), "%s (downloaded %d).zip", stem, k);
        snprintf(C.zip_final, sizeof(C.zip_final), "%s/Mods/%s", C.root, name);
        if (plat_stat(C.zip_final, &st) != 0 && !modfs_find_archive(C.root, name, 0, 0)) break;
    }
}

/* The stream's FILES messages and its bare acknowledgement. */
void client_stop_stream(void) {
    NetFiles f;
    if (!C.stream) return;
    memset(&f, 0, sizeof(f));
    f.kind = NET_FL_STOP;
    f.item = (uint8_t)(C.cur >= 0 && C.cur < NET_DL_IDS ? C.cur : 0);
    f.stream = C.stream;
    client_send(&f);
    C.stream = 0;
}

void client_ack(double now) {
    NetFack a;
    uint8_t pl[NET_PAYLOAD];
    int n;
    netflow_rx_ack(&C.rx, &a, now, C.racing);
    a.stream = C.stream;
    n = net_write_fack(pl, NET_PAYLOAD, &a);
    if (n > 0 && C.raw) C.raw(-1, NET_FACK, pl, n);
}

/* The current item given up (refused): its file and its archive removed, the server's stream stopped. */
static void client_drop(CItem *c, const char *why, const char *what) {
    item_refuse(c, why, what);
    if (C.fd >= 0) plat_close(C.fd), plat_remove(C.tmp);
    C.fd = -1;
    C.file_on = 0;
    netwire_free(&C.wire);
    zip_abort();
    client_stop_stream();
    C.cur_k = 1 << 30;
}

static int client_item_begin(CItem *c) {
    C.resumed_k = -1;
    C.retried = 0;
    if (c->off.kind != NET_DL_REPLAY && C.zip.fd < 0) {
        char dir[PATH_CAP];
        int members = 0, k;
        uint64_t part = 0, kept;
        snprintf(dir, sizeof(dir), "%s/Mods/Downloading", C.root);
        make_dirs(dir);
        kept = item_kept(c, &members, &part);
        part_paths(c, C.zip_tmp, C.done_path);
        if (kept > 0 || members > 0) {
            /* A download that stopped goes on: the members its journal counts kept as they are (their headers' places
               follow from the manifest), the next one's bytes already written checked again before the rest is asked. */
            C.zip.fd = plat_open(C.zip_tmp, PLAT_O_WRITE | PLAT_O_CREATE);
            if (C.zip.fd < 0) {
                item_refuse(c, "its archive could not be opened in Mods/Downloading", 0);
                return 0;
            }
            for (k = 0; k < members; k++) {
                const NetDlEntry *e = &c->e[c->miss[k]];
                if (C.zip.n == C.zip.cap) {
                    C.zip.cap = C.zip.cap ? C.zip.cap * 2 : 64;
                    C.zip.e = xrealloc(C.zip.e, sizeof(*C.zip.e) * (size_t)C.zip.cap);
                }
                str_copy(C.zip.e[C.zip.n].name, sizeof(C.zip.e[0].name), e->path);
                C.zip.e[C.zip.n].crc = e->crc;
                C.zip.e[C.zip.n].csize = (uint32_t)e->wsize;
                C.zip.e[C.zip.n].usize = (uint32_t)e->size;
                C.zip.e[C.zip.n].off = (uint32_t)member_offset(c, k);
                C.zip.e[C.zip.n].method = e->wire;
                C.zip.n++;
            }
            C.cur_k = members;
            C.zip.at = member_offset(c, members);
            plat_seek(C.zip.fd, (int64_t)C.zip.at, PLAT_SEEK_SET);
            C.done_bytes += kept;
            netdl_say("netdl: %s goes on where its download stopped: %d of its %d files kept (checked before), %.1f MiB of them in all",
                c->off.name, members, c->nmiss, (double)kept / 1048576.0);
            if (members < c->nmiss && kept > 0) {
                const NetDlEntry *e = &c->e[c->miss[members]];
                uint64_t data = C.zip.at + 30 + strlen(e->path), have = 0;
                for (k = 0; k < members; k++) have += c->e[c->miss[k]].wsize;
                have = kept - have;
                if (have > 0) {
                    /* the member begun: its header is in the .part, its bytes checked again (client_refeed) */
                    if (!zip_member(&C.zip, e->path, e->wire, e->crc, e->wsize, e->size) || !netwire_begin(&C.wire, e->wire, e->size, e->wsize)) {
                        client_drop(c, C.wire.why[0] ? C.wire.why : "its archive could not take it", e->path);
                        return 0;
                    }
                    C.zip.bn = 0;
                    C.member_at = C.zip.at - 30 - strlen(e->path);
                    C.zip.at = data;
                    C.refeed_fd = plat_open(C.zip_tmp, PLAT_O_READ);
                    C.refeed_at = data;
                    C.refeed_left = have;
                    C.resumed_k = members;
                    C.file_on = 1;
                    C.off = 0;
                    C.done_bytes -= have;
                    if (C.refeed_fd < 0) {
                        client_drop(c, "its archive could not be read again", e->path);
                        return 0;
                    }
                    return 1;
                }
            }
        } else {
            plat_remove(C.done_path);
            C.zip.fd = plat_open(C.zip_tmp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
            if (C.zip.fd < 0) {
                item_refuse(c, "its archive could not be made in Mods/Downloading", 0);
                return 0;
            }
            C.zip.at = 0;
        }
    }
    client_get(c, 0);
    return 1;
}

/* The item's missing files from the current one on asked as one stream (GET in parts of NET_DL_LIST), the first one
   from its byte first; the stream's ring emptied. */
static void client_get(CItem *c, uint64_t first) {
    int parts, k, i, at = C.cur_k;
    uint64_t bytes = 0;
    netflow_rx_reset(&C.rx);
    C.stream = (uint16_t)++C.streams;
    if (!C.stream) C.stream = (uint16_t)++C.streams;
    parts = (c->nmiss - at + NET_DL_LIST - 1) / NET_DL_LIST;
    for (k = 0; k < parts; k++) {
        NetFiles f;
        memset(&f, 0, sizeof(f));
        f.kind = NET_FL_GET;
        f.item = (uint8_t)C.cur;
        f.stream = C.stream;
        f.parts = (uint8_t)parts;
        f.part = (uint8_t)k;
        f.offset = first;
        f.rate = (uint32_t)(port_value(PORT_DOWNLOAD_RATE_LIMIT) * 1024.0f);
        for (i = 0; i < NET_DL_LIST && at + k * NET_DL_LIST + i < c->nmiss; i++) f.list[i] = (uint16_t)c->miss[at + k * NET_DL_LIST + i];
        f.list_n = (uint16_t)i;
        client_send(&f);
    }
    for (i = at; i < c->nmiss; i++) bytes += c->e[c->miss[i]].wsize;
    netdl_say("netdl: FILE_TRANSFER: Requesting %d file(s) of %s from server as one stream (%.1f MiB, from byte %llu of the first)",
        c->nmiss - at, c->off.name, (double)(bytes - first) / 1048576.0, (unsigned long long)first);
}

/* A member begun again from its start (its bytes kept by a download that stopped did not check): the stream stopped,
   the archive back to its header's place, the member and the rest asked again. Once an item. */
static void client_member_again(CItem *c, double now) {
    const NetDlEntry *e = &c->e[c->miss[C.cur_k]];
    netdl_say("netdl: %s: its bytes kept by the download that stopped do not check (%s): it is asked again from its start", e->path,
        C.wire.why);
    C.retried = 1;
    C.resumed_k = -1;
    netwire_free(&C.wire);
    if (C.refeed_fd >= 0) plat_close(C.refeed_fd);
    C.refeed_fd = -1;
    C.refeed_left = 0;
    client_stop_stream();
    if (C.zip.n > 0) C.zip.n--;
    C.zip.bn = 0;
    C.zip.at = C.member_at;
    plat_seek(C.zip.fd, (int64_t)C.zip.at, PLAT_SEEK_SET);
    C.done_bytes -= C.off < C.done_bytes ? C.off : C.done_bytes;
    C.off = 0;
    C.file_on = 0;
    C.last_t = now;
    client_get(c, 0);
}

/* The member begun by a download that stopped: its bytes already in the .part checked again (8 MiB a frame at most),
   then the rest asked from there. */
static void client_refeed(double now) {
    CItem *c = &C.it[C.cur];
    uint8_t buf[65536];
    uint64_t budget = 8u << 20;
    while (C.refeed_left > 0 && budget > 0) {
        size_t n = C.refeed_left < sizeof(buf) ? (size_t)C.refeed_left : sizeof(buf);
        if (plat_pread(C.refeed_fd, buf, n, C.refeed_at) != (int)n || !netwire_add(&C.wire, buf, n)) {
            client_member_again(c, now);
            return;
        }
        C.refeed_at += n;
        C.refeed_left -= n;
        C.off += n;
        C.done_bytes += n;
        budget -= n < budget ? n : budget;
    }
    C.last_t = now;
    if (C.refeed_left > 0) return;
    plat_close(C.refeed_fd);
    C.refeed_fd = -1;
    C.zip.at = C.refeed_at;
    plat_seek(C.zip.fd, (int64_t)C.zip.at, PLAT_SEEK_SET);
    netdl_say("netdl: %s: its %.1f MiB kept by the download that stopped checked again", c->e[c->miss[C.cur_k]].path, (double)C.off / 1048576.0);
    if (C.off >= c->e[c->miss[C.cur_k]].wsize) {
        /* (the member was whole: its end checked now, the rest asked after it) */
        client_advance(now);
        if (C.state == NETDL_GET && C.cur < NET_DL_IDS && &C.it[C.cur] == c && !c->refused && C.cur_k < c->nmiss && !C.stream) client_get(c, 0);
        return;
    }
    client_get(c, C.off);
}

/* The current file begun: a mod's file is a member of the item's zip, its local header written (stored, or deflated
   as the server's zip had it: the manifest's sizes and CRC-32), its bytes to follow as they come; the server's replay
   is a temporary file in the replays' folder. Its check begun (netwire.h). 0 refused. */
static int client_file_open(CItem *c) {
    const NetDlEntry *e = &c->e[c->miss[C.cur_k]];
    if (c->off.kind == NET_DL_REPLAY) {
        /* the replays' folder of the port's own (replay.c's ReplayDir), its temporary file there */
        char dir[PATH_CAP];
        replay_dir(C.root, dir, sizeof(dir));
        make_dirs(dir);
        snprintf(C.tmp, sizeof(C.tmp), "%sreceived_%d.part", dir, c->miss[C.cur_k]);
        C.fd = plat_open(C.tmp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
        if (C.fd < 0) {
            client_drop(c, "the replay could not be written in the replays' folder", 0);
            return 0;
        }
    } else if ((C.member_at = C.zip.at, !zip_member(&C.zip, e->path, e->wire, e->crc, e->wsize, e->size))) {
        client_drop(c, "its archive could not take it (the zip's 4 GiB or its 65535 files)", e->path);
        return 0;
    }
    if (!netwire_begin(&C.wire, e->wire, e->size, e->wsize)) {
        client_drop(c, C.wire.why, e->path);
        return 0;
    }
    C.off = 0;
    C.file_on = 1;
    return 1;
}

/* The current file whole: checked against its SHA-256 (docs/MULTIPLAYER.md, "Security") before it is kept, into the
   item's archive (the replay: into the replays' folder). 0 refused. */
static int client_file_done(CItem *c) {
    const NetDlEntry *e = &c->e[c->miss[C.cur_k]];
    C.file_on = 0;
    if (C.fd >= 0) plat_close(C.fd);
    C.fd = -1;
    if (!netwire_end(&C.wire, e->sha, e->crc)) {
        if (c->off.kind == NET_DL_REPLAY) plat_remove(C.tmp);
        if (C.cur_k == C.resumed_k && !C.retried) {
            client_member_again(c, thread_now_s());
            return 0;
        }
        client_drop(c, C.wire.why, e->path);
        return 0;
    }
    if (c->off.kind != NET_DL_REPLAY) {
        /* the member written out, then counted in the journal (a download that stops keeps it) */
        if (!zip_flush(&C.zip)) {
            client_drop(c, "its archive could not be written", e->path);
            return 0;
        }
        journal_write(c, C.cur_k + 1);
    }
    netdl_say("netdl: FILE_TRANSFER: Finished recieving %s (%s, SHA-256 checked)", e->path,
        e->wire == NET_WIRE_DEFLATE ? "deflated as the server's zip had it, inflated on the way" : "its own bytes");
    if (c->off.kind == NET_DL_REPLAY) {
        /* In the replays' folder (the page of the replays lists it), under the server's name of it, or that name and
           " (2)", " (3)"... when a replay of this machine has it already (the same track's own replays). */
        char dst[PATH_CAP], dir[PATH_CAP], stem[PATH_CAP], *dot;
        PlatStat st;
        int n;
        replay_dir(C.root, dir, sizeof(dir));
        base_of(e->path, stem, sizeof(stem));
        dot = strrchr(stem, '.');
        if (dot) *dot = 0;
        for (n = 1; n < 100; n++) {
            if (n == 1) snprintf(dst, sizeof(dst), "%s%s.Vcr", dir, stem);
            else snprintf(dst, sizeof(dst), "%s%s (%d).Vcr", dir, stem, n);
            if (plat_stat(dst, &st) != 0) break;
        }
        if (n < 100 && plat_rename(C.tmp, dst) == 0) {
            netdl_say("netdl: the server's replay kept as %s (SHA-256 checked): in the page of the replays", dst);
            C.replay_got = 1;
        } else {
            netdl_say("netdl: the server's replay could not be named in %s", dir);
            plat_remove(C.tmp);
        }
    }
    C.cur_k++;
    return 1;
}

/* The download moves on: the current file kept once all its bytes came (a file of nothing at once), then the item's
   next file, then its archive closed and named, then the next item (a new stream), then the end. */
static void client_advance(double now) {
    /* the archives first (arc_advance), then the items' files */
    if (C.acur < C.arcs_total && arc_advance(now, 0)) return;
    for (;;) {
        CItem *c = C.cur >= 0 && C.cur < NET_DL_IDS ? &C.it[C.cur] : 0;
        if (c && c->wanted && !c->refused && C.cur_k < c->nmiss) {
            if (!C.file_on && !client_file_open(c)) continue;
            if (C.off < c->e[c->miss[C.cur_k]].wsize) return;
            client_file_done(c);
            C.last_t = now;
            continue;
        }
        if (c && c->wanted && !c->refused && C.cur_k >= c->nmiss && c->nmiss > 0 && !c->done) {
            /* The item's last file kept: the stream acknowledged whole and stopped (the server ends it), the archive
               closed and named (the replay is a file of its own). */
            c->done = 1;
            if (C.stream) client_ack(now);
            client_stop_stream();
            if (c->off.kind != NET_DL_REPLAY) {
                if (!zip_end(&C.zip)) {
                    item_refuse(c, "its archive could not be finished", 0);
                    zip_abort();
                } else {
                    int deflated = 0, j;
                    for (j = 0; j < C.zip.n; j++) deflated += C.zip.e[j].method == NET_WIRE_DEFLATE;
                    plat_close(C.zip.fd);
                    C.zip.fd = -1;
                    free(C.zip.e);
                    free(C.zip.buf);
                    memset(&C.zip, 0, sizeof(C.zip));
                    C.zip.fd = -1;
                    client_zip_names(c);
                    plat_remove(C.done_path);
                    C.done_path[0] = 0;
                    if (plat_rename(C.zip_tmp, C.zip_final) == 0) {
                        size_t rl = strlen(C.root);
                        netdl_say("netdl: %s kept as %s (%d files, %d of them deflated as the server's zip had them)", c->off.name,
                            C.zip_final, c->nmiss, deflated);
                        g_added = 1;
                        /* (the session reads it first: its path under Mods) */
                        if (strncmp(C.zip_final, C.root, rl) == 0 && strncmp(C.zip_final + rl, "/Mods/", 6) == 0)
                            str_copy(c->zrel, sizeof(c->zrel), C.zip_final + rl + 6);
                        /* (its files that differ kept apart under Mods/Servers: the copy's note, srvcopy.h) */
                        if (c->differs && strchr(c->zrel, '/')) srvcopy_made(C.root, c->zrel, C.server, g_netdl_log);
                        /* (protocol 22: a part read above its archive's view for the session) */
                        if (c->chunk && c->zrel[0] && C.arc[c->carc].part && C.arc[c->carc].nparts < NET_DL_CHUNKS)
                            str_copy(C.arc[c->carc].part[C.arc[c->carc].nparts++], sizeof(C.arc[0].part[0]), c->zrel);
                    } else {
                        item_refuse(c, "its archive could not be named", 0);
                        plat_remove(C.zip_tmp);
                    }
                    C.zip_tmp[0] = 0;
                }
            }
        }
        if (c && c->refused) zip_abort();
        /* The next item. */
        do {
            C.cur++;
        } while (C.cur < NET_DL_IDS && !(C.it[C.cur].wanted && !C.it[C.cur].refused && C.it[C.cur].nmiss > 0));
        C.cur_k = 0;
        if (C.cur >= NET_DL_IDS) {
            char dir[PATH_CAP];
            snprintf(dir, sizeof(dir), "%s/Mods/Downloading", C.root);
            if (C.box_mods) plat_rmdir(dir);
            netdl_say("netdl: the downloads are over (%.1f MiB written, %.1f MiB of them received, in %.1f s)%s", (double)C.done_bytes / 1048576.0,
                (double)C.flow_bytes / 1048576.0, now - C.get_t0, g_added ? ": the archives mounted and the lists read again" : "");
            netflow_rx_close(&C.rx);
            C.stream = 0;
            C.state = NETDL_DONE;
            return;
        }
        C.last_t = now;
        client_item_begin(&C.it[C.cur]);
    }
}

void netdl_client_answer(int accept) {
    double now = thread_now_s();
    if (C.state != NETDL_ASK) return;
    if (!accept || C.box.no_room || C.box.not_own) {
        netdl_say("netdl: the download %s", !accept ? "refused by the player" : C.box.no_room ? "not made: not enough free space" : "not made: not the port's own folder");
        /* (protocol 21: the join needs the server's files; a replay's box alone refuses nothing) */
        if (C.box_mods) {
            int b;
            for (b = 0; b < C.box.items && C.box.kind[b] == NET_DL_REPLAY; b++) {
            }
            client_refuse("Joining needs the server's %.40s.", b < C.box.items ? C.box.name[b] : C.box.notes ? C.box.note[0] : "");
        }
        C.state = NETDL_DONE;
        return;
    }
    if (!C.rx.slot && !netflow_rx_open(&C.rx)) {
        netdl_say("netdl: the download not made: no memory for its stream");
        C.state = NETDL_DONE;
        return;
    }
    netdl_say("netdl: the download accepted by the player: %.1f MiB", (double)C.box.total / 1048576.0);
    C.state = NETDL_GET;
    C.cur = -1;
    C.cur_k = 0;
    C.acur = -1;
    C.zip.fd = -1;
    C.last_t = C.get_t0 = now;
    client_advance(now);
}

/* A segment of the stream: kept in the ring, then every segment in order written to the current file and hashed; a
   segment that is not the stream's next bytes of the list (another item, another file, another offset) refuses the
   item. */
void netdl_client_data(const NetFdata *d) {
    double now = thread_now_s();
    if ((C.state != NETDL_GET && C.state != NETDL_WAIT) || !C.stream || d->stream != C.stream || !C.rx.slot) return;
    netflow_rx_put(&C.rx, d, now);
    client_take(now);
}

/* The stream's segments in order: an archive's (its map, its pieces: arc_data; its FIFO's room checked first, else they
   wait in the ring), or an item's file's. */
static void client_take(double now) {
    NetFlowSlot s;
    const uint8_t *b;
    uint16_t stream = C.stream;
    while (C.stream && C.stream == stream && C.smode != NET_GET_FILES) {
        CArc *a = &C.arc[C.sarc];
        if (C.smode == NET_GET_PIECES) {
            uint64_t used;
            thread_mutex_lock(&C.wlock);
            used = a->fifo_w - a->fifo_r;
            thread_mutex_unlock(&C.wlock);
            if (!a->fifo || ARC_FIFO - used < NET_FD_CHUNK) return;
        }
        if (!netflow_rx_take(&C.rx, &s, &b)) return;
        if (!arc_data(a, &s, b)) {
            arc_refuse(a, a->state == CA_REFUSED ? a->why : "a segment out of the stream's order");
            client_stop_stream();
            C.smode = NET_GET_FILES;
            if (C.state == NETDL_WAIT) {
                if (!arc_maps_next()) client_check_ready();
            } else {
                client_advance(now);
            }
            return;
        }
        C.last_t = now;
        if (C.smode == NET_GET_FILES && C.state == NETDL_WAIT) {
            /* (the map done: the next archive's map, or the box once every plan is made) */
            if (!arc_maps_next()) client_check_ready();
            return;
        }
    }
    if (C.state != NETDL_GET) return;
    while (C.state == NETDL_GET && C.stream == stream && netflow_rx_take(&C.rx, &s, &b)) {
        CItem *c = C.cur >= 0 && C.cur < NET_DL_IDS ? &C.it[C.cur] : 0;
        const NetDlEntry *e;
        if (!c || c->refused || C.cur_k >= c->nmiss || !C.file_on) return;
        e = &c->e[c->miss[C.cur_k]];
        if (s.item != C.cur || s.file != c->miss[C.cur_k] || s.offset != C.off || C.off + s.len > e->wsize) {
            client_drop(c, "a segment out of the stream's order (another file, another offset, or past its size)", e->path);
            client_advance(now);
            return;
        }
        if (!(C.fd >= 0 ? plat_write(C.fd, b, s.len) == (int)s.len : zip_write(&C.zip, b, s.len))) {
            client_drop(c, "the file could not be written", e->path);
            client_advance(now);
            return;
        }
        /* checked as it comes (netwire.h): a deflated file inflated on the way, never past its announced size */
        if (!netwire_add(&C.wire, b, s.len)) {
            client_drop(c, C.wire.why, e->path);
            client_advance(now);
            return;
        }
        C.off += s.len;
        C.done_bytes += s.len;
        C.flow_bytes += s.len;
        C.last_t = now;
        if (C.off >= e->wsize) client_advance(now);
    }
}

/* The index's line, once: the zips, those of the cache of the maps, what was read of the others. */
static void idx_say(double now) {
    uint64_t bytes = 0;
    uint32_t pieces = 0, i;
    int k;
    C.idx_said = 1;
    for (k = 0; C.idx && k < C.idx_n; k++) {
        const NetArcMap *m = &C.idx[k].map;
        if (m->state != 2 || m->cached) continue;
        for (i = 0; i < m->n; i++) bytes += m->rec[i].len;
        pieces += m->n;
    }
    netdl_say("netdl: this machine's archives indexed: %d (%d read from the cache of the maps; of the others, only the members of a "
        "compressed size the server's archives have (%d sizes): %u pieces, %.1f MiB read) in %.1f s",
        C.idx_n, C.idx_cached, C.isize_n, pieces, (double)bytes / 1048576.0, now - C.idx_t0);
}

/* The server stopped sending (nothing for 60 s): nothing more is asked of it. Every archive and item still to come is
   refused, so that the join ends now with its reason, not after 60 s more for each of them. */
static void client_give_up(void) {
    int a, k;
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].wanted && C.arc[a].state == CA_PLANNED) arc_refuse(&C.arc[a], "the server stopped sending");
    for (k = 0; k < NET_DL_IDS; k++)
        if (C.it[k].wanted && !C.it[k].done && C.it[k].nmiss > 0) item_refuse(&C.it[k], "the server stopped sending", 0);
}

/* The waiting line (netdl.h): the step the join's files are at before the box. */
int netdl_client_wait(char *text, size_t cap) {
    int k, idone;
    if (C.state != NETDL_WAIT) return 0;
    if (!text || !cap) return 1;
    thread_mutex_lock(&C.wlock);
    idone = C.idone;
    thread_mutex_unlock(&C.wlock);
    if (C.istarted && !idone) {
        int listed = __atomic_load_n(&C.ilisted, __ATOMIC_RELAXED), done = __atomic_load_n(&C.imapped, __ATOMIC_RELAXED);
        snprintf(text, cap, port_tr("Preparing the download: comparing with this machine's archives (%d of %d)..."),
                 done < listed ? done + 1 : listed, listed);
        return 1;
    }
    if (C.stream && C.smode == NET_GET_DIR && C.sarc >= 0 && C.sarc < C.arcs_total) {
        snprintf(text, cap, port_tr("Preparing the download: the list of the files of %.40s on the server..."), C.arc[C.sarc].name);
        return 1;
    }
    if (C.stream && C.smode == NET_GET_MAP && C.sarc >= 0 && C.sarc < C.arcs_total) {
        snprintf(text, cap, port_tr("Preparing the download: the list of the pieces of %.40s..."), C.arc[C.sarc].name);
        return 1;
    }
    for (k = 0; C.want_done && k < NET_DL_IDS; k++) {
        const CItem *c = &C.it[k];
        if (!c->wanted || c->refused || (c->credit && c->got >= c->total) || !c->off.name[0]) continue;
        snprintf(text, cap, port_tr("Preparing the download: the server prepares %.40s..."), c->chunk ? c->off.name : item_where(k));
        return 1;
    }
    str_copy(text, cap, port_tr("Preparing the download: waiting for the server's list of files..."));
    return 1;
}

void netdl_client_frame(double now, int racing) {
    int a;
    if (C.state == NETDL_WAIT) {
        uint64_t budget = racing ? (4u << 20) : (64u << 20);
        int idone;
        (void)budget;
        /* this machine's archives indexed once the maps of the archives to download are here (the indexer thread),
           then the plans (the index is this machine's work: the wait for the server starts again after it) */
        if (!C.istarted && maps_here()) idx_start(now);
        thread_mutex_lock(&C.wlock);
        idone = C.idone;
        thread_mutex_unlock(&C.wlock);
        for (a = 0; a < C.arcs_total; a++) {
            CArc *x = &C.arc[a];
            if (x->state != CA_DIGEST) continue;
            C.t0 = now;
            if (!idone) break;
            if (!C.idx_said) idx_say(now);
            arc_plan(x);
            client_check_ready();
        }
        if (C.stream && C.smode != NET_GET_FILES && (C.rx.fresh > 0 || now - C.rx.ack_t > 0.2)) client_ack(now);
        diff_pump();
    }
    if (C.state == NETDL_WAIT && now - C.t0 > 30.0 && !C.box_ready) {
        /* the server stopped sending: the join ends with the reason (JOIN FAILURE PAGE), never silently (the server's
           replay asked after a race ends with its log line alone) */
        netdl_say("netdl: no answer from the server's files in 30 s");
        if (!C.it[REPLAY_ITEM].wanted) client_refuse("The server stopped sending its files: nothing came for %d s.", 30);
        C.state = NETDL_DONE;
    }
    if (C.state != NETDL_GET) return;
    C.racing = racing;
    if (C.acur >= 0 && C.acur < C.arcs_total) {
        /* the archive written in its file's order: 64 MiB a frame (4 while this machine races) */
        uint64_t budget = racing ? (4u << 20) : (64u << 20);
        if (!arc_advance(now, budget)) client_advance(now);
        client_take(now);
    }
    if (C.rate_t <= 0) {
        C.rate_t = now;
        C.rate_mark = C.flow_bytes;
    } else if (now - C.rate_t >= 0.5) {
        /* the box's speed: the last half second's bytes, smoothed over about two seconds */
        double inst = (double)(C.flow_bytes - C.rate_mark) / (now - C.rate_t);
        C.rate = C.rate > 0 ? 0.75 * C.rate + 0.25 * inst : inst;
        C.rate_t = now;
        C.rate_mark = C.flow_bytes;
    }
    if (C.refeed_left > 0 && C.refeed_fd >= 0) client_refeed(now);
    /* The acknowledgement: once a frame while segments come, every 0.2 s else (the sender's window waits for it). */
    if (C.stream && (C.rx.fresh > 0 || now - C.rx.ack_t > 0.2)) client_ack(now);
    if (now - C.last_t > 60.0 && C.acur >= 0 && C.acur < C.arcs_total) {
        client_refuse("The server stopped sending %.40s: nothing came for %d s.", C.arc[C.acur].name, 60);
        arc_refuse(&C.arc[C.acur], "no data for 60 s");
        client_stop_stream();
        client_give_up();
        C.last_t = now;
        client_advance(now);
    }
    if (now - C.last_t > 60.0) {
        CItem *c = C.cur >= 0 && C.cur < NET_DL_IDS ? &C.it[C.cur] : 0;
        if (c && C.cur_k < c->nmiss) {
            if (c->off.kind != NET_DL_REPLAY)
                client_refuse("The server stopped sending %.40s: nothing came for %d s.", c->chunk ? c->off.name : item_where(C.cur), 60);
            client_drop(c, "no data for 60 s", c->e[c->miss[C.cur_k]].path);
            client_give_up();
        }
        C.last_t = now;
        client_advance(now);
    }
}

int netdl_client_progress(char *file, size_t cap, float *share) {
    CItem *c;
    if (C.state == NETDL_GET && C.acur >= 0 && C.acur < C.arcs_total) {
        if (file && cap) str_copy(file, cap, C.arc[C.acur].name);
        if (share) *share = C.all_bytes ? (float)((double)__atomic_load_n(&C.done_bytes, __ATOMIC_RELAXED) / (double)C.all_bytes) : 0;
        return 1;
    }
    if (C.state != NETDL_GET || C.cur < 0 || C.cur >= NET_DL_IDS) return 0;
    c = &C.it[C.cur];
    if (file && cap) {
        file[0] = 0;
        if (C.cur_k < c->nmiss) base_of(c->e[c->miss[C.cur_k]].path, file, cap);
    }
    if (share) *share = C.all_bytes ? (float)((double)C.done_bytes / (double)C.all_bytes) : 0;
    return 1;
}

int netdl_client_speed(double *bytes_per_s, double *seconds_left) {
    uint64_t left;
    if (C.state != NETDL_GET || C.rate <= 0 || C.flow_bytes < 65536) return 0;
    {
        uint64_t done = __atomic_load_n(&C.done_bytes, __ATOMIC_RELAXED);
        left = C.all_bytes > done ? C.all_bytes - done : 0;
    }
    if (bytes_per_s) *bytes_per_s = C.rate;
    if (seconds_left) *seconds_left = (double)left / (C.rate > 1.0 ? C.rate : 1.0);
    return 1;
}

/* The verdict once the files are settled (protocol 21): a wanted archive not kept, a wanted item not whole here. */
static void client_verdict(void) {
    int a, k;
    if (C.verdict || C.state != NETDL_DONE) return;
    C.verdict = 1;
    if (C.refusal[0] || !C.total) return;
    if (!C.want_done) {
        client_refuse("The server's %.40s could not be downloaded.", C.it[0].off.name);
        return;
    }
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].announced && C.arc[a].wanted && C.arc[a].state != CA_DONE) {
            client_refuse("The server's %.40s could not be downloaded.", C.arc[a].name);
            return;
        }
    for (k = 0; k < C.total; k++) {
        const CItem *c = &C.it[k];
        if (!c->wanted || c->off.kind == NET_DL_REPLAY) continue;
        if (c->refused || !c->credit || (c->nmiss > 0 && !c->done)) {
            client_refuse("The server's %.40s could not be downloaded.", item_where(k));
            return;
        }
    }
    /* protocol 22: an archive read as the server's needs its directory compared and every part of its differences */
    for (a = 0; a < C.arcs_total; a++)
        if (C.arc[a].announced && C.arc[a].diff && C.arc[a].state != CA_PLANNED) {
            client_refuse("%.32s differs from the server's, which cannot send it whole.", C.arc[a].name);
            return;
        }
    for (k = NET_DL_CHUNK0; k < NET_DL_CHUNK0 + C.chunks; k++) {
        const CItem *c = &C.it[k];
        if (!c->chunk || !c->wanted) continue;
        if (c->refused || !c->credit || (c->nmiss > 0 && !c->done)) {
            client_refuse("The server's %.40s could not be downloaded.", c->off.name);
            return;
        }
    }
}

int netdl_client_refusal(char *why, size_t cap) {
    client_verdict();
    if (why && cap) str_copy(why, cap, C.refusal);
    return C.refusal[0] != 0;
}

int netdl_client_session(char *paths, size_t each, int cap, ModfsView *views, int vcap, int *nviews) {
    int order[NET_DL_ARCS], m = 0, n = 0, a, k, i, rfm = -1;
    if (nviews) *nviews = 0;
    if (C.state != NETDL_DONE || netdl_client_refusal(0, 0)) return 0;
    for (k = 0; k < C.total; k++)
        if (C.it[k].off.kind == NET_DL_RFM) rfm = k;
    for (a = 0; a < C.arcs_total; a++) {
        const CArc *x = &C.arc[a];
        if (x->announced && x->rel[0] && (x->same || (x->wanted && x->state == CA_DONE) || (x->diff && x->state == CA_PLANNED))) order[m++] = a;
    }
    /* the server's order: the series' archive last (read where two have a file, as the server reads it first), the
       others by their names (the last in alphabetical order read, as the server's own rule) */
    for (i = 1; i < m; i++) {
        int v = order[i], j = i;
        int rv = rfm >= 0 && ((C.arc[v].amask >> rfm) & 1);
        while (j > 0) {
            int u = order[j - 1], ru = rfm >= 0 && ((C.arc[u].amask >> rfm) & 1);
            if (ru < rv || (ru == rv && name_fs_cmp(C.arc[u].name, C.arc[v].name) <= 0)) break;
            order[j] = u;
            j--;
        }
        order[j] = v;
    }
    for (i = 0; i < m && n < cap; i++) {
        const CArc *x = &C.arc[order[i]];
        str_copy(paths + (size_t)n++ * each, each, x->rel);
        /* protocol 22: this machine's archive of that name read as the server's (modfs.h's view: its members the same as
           the server's kept, its others under GameData and rFm hidden), its parts right after it (the server's members
           that differed or were missing here), one group in the session's order */
        if (x->diff && views && nviews && *nviews < vcap) {
            ModfsView *v = &views[(*nviews)++];
            int p;
            memset(v, 0, sizeof(*v));
            str_copy(v->rel, sizeof(v->rel), x->rel);
            v->parts_first = n;
            for (p = 0; p < x->nparts && n < cap; p++) str_copy(paths + (size_t)n++ * each, each, x->part[p]);
            v->parts_n = n - v->parts_first;
            v->keep = x->keep;
            v->nkeep = x->nkeep;
            v->sum = x->keep_sum;
        }
    }
    /* then the items' archives (the files that differed here or were missing: the server's, read above all) */
    for (k = 0; k < C.total && n < cap; k++) {
        int dup = 0;
        if (!C.it[k].zrel[0] || C.it[k].chunk) continue;
        for (i = 0; i < n && !dup; i++) dup = strcmp(paths + (size_t)i * each, C.it[k].zrel) == 0;
        if (!dup) str_copy(paths + (size_t)n++ * each, each, C.it[k].zrel);
    }
    return n;
}

/* ---- protocol 22, a migrated host (docs/MULTIPLAYER.md, "Same name, other content") ----
   This machine joined a session whose server's archive differed from its own of that name: the session reads its own
   archive as the server's (the view) with the parts kept apart. Hosting that session after a migration (net.c: the
   client's state stays), it serves the same: the old server's fingerprint and directory, each member from the part or
   from its own archive that has it the same (host_dir_make). */
static const CArc *view_arc(int v) {
    const CArc *x = v >= 0 && v < NET_DL_ARCS ? &C.arc[v] : 0;
    return x && x->diff && x->state == CA_PLANNED && x->dir ? x : 0;
}

int view_of_file(const char *file, int own_only) {
    char full[PATH_CAP];
    int a, p;
    for (a = 0; a < NET_DL_ARCS; a++) {
        const CArc *x = view_arc(a);
        if (!x) continue;
        snprintf(full, sizeof(full), "%s/Mods/%s", C.root, x->own);
        if (strcasecmp(full, file) == 0) return a;
        for (p = 0; p < x->nparts && !own_only; p++) {
            snprintf(full, sizeof(full), "%s/Mods/%s", C.root, x->part[p]);
            if (strcasecmp(full, file) == 0) return a;
        }
    }
    return -1;
}

void view_names(int v, char *name, size_t ncap, char *file, size_t fcap) {
    const CArc *x = view_arc(v);
    if (!x) return;
    str_copy(name, ncap, x->name);
    snprintf(file, fcap, "%s/Mods/%s", C.root, x->own);
}

int view_dir(int v, uint64_t *size, uint8_t cdsha[32], const uint8_t **dir, size_t *dir_n) {
    const CArc *x = view_arc(v);
    if (!x) return 0;
    *size = x->size;
    memcpy(cdsha, x->cdsha, 32);
    *dir = x->dir;
    *dir_n = x->dirlen;
    return 1;
}

int view_parts(int v, char (*files)[PATH_CAP], int cap) {
    const CArc *x = view_arc(v);
    int p, n = 0;
    for (p = 0; x && p < x->nparts && n < cap; p++) snprintf(files[n++], PATH_CAP, "%s/Mods/%s", C.root, x->part[p]);
    return n;
}

int netdl_client_added(void) {
    int a = g_added && C.state != NETDL_WAIT && C.state != NETDL_ASK && C.state != NETDL_GET;
    if (a) g_added = 0;
    return a;
}

int netdl_client_ask_replay(void) {
    NetFiles f;
    int k;
    if (C.state != NETDL_DONE && C.state != NETDL_IDLE) return 0;
    if (!C.send) {
        netdl_say("netdl: the server's replay not asked: no session with a server");
        return 0;
    }
    /* the join's items are over: only the replay is asked now (its box lists it alone); an archive read as the server's
       (protocol 22) keeps its directory and parts: a migrated host serves the session's view of it (view_dir) */
    for (k = 0; k < NET_DL_IDS; k++) citem_free(&C.it[k]);
    C.chunks = 0;
    for (k = 0; k < NET_DL_ARCS; k++)
        if (!(C.arc[k].diff && C.arc[k].state == CA_PLANNED)) arc_free(&C.arc[k]);
    C.arcs_total = C.arcs_got = 0;
    C.offers_done = 1;
    C.acur = 0;
    C.smode = NET_GET_FILES;
    C.it[REPLAY_ITEM].wanted = 1;
    C.it[REPLAY_ITEM].off.kind = NET_DL_REPLAY;
    C.replay_got = 0;
    C.all_bytes = C.done_bytes = 0;
    C.state = NETDL_WAIT;
    C.t0 = thread_now_s();
    C.box_ready = 0;
    memset(&f, 0, sizeof(f));
    f.kind = NET_FL_WANT;
    f.want[0] = REPLAY_ITEM;
    f.count = 1;
    client_send(&f);
    netdl_say("netdl: the server's replay asked (Request Replay)");
    return 1;
}

int netdl_client_replay_got(void) {
    int g = C.replay_got && C.state == NETDL_DONE;
    if (g) C.replay_got = 0;
    return g;
}
