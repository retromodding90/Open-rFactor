/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A mod archive's map (netarc.h). */
#include "netarc.h"

#include "byteorder.h"
#include "common.h"
#include "plat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int netarc_fd_pread(void *ctx, void *buf, size_t n, uint64_t at) {
    int fd = *(int *)ctx;
    uint8_t *p = buf;
    while (n) {
        size_t k = n > (4u << 20) ? (4u << 20) : n;
        if (plat_pread(fd, p, k, at) != (int)k) return 0;
        p += k;
        at += k;
        n -= k;
    }
    return 1;
}

void netarc_map_free(NetArcMap *m) {
    if (m->state == 1 && m->fd >= 0) plat_close(m->fd);
    free(m->rec);
    free(m->blob);
    memset(m, 0, sizeof(*m));
    m->fd = -1;
}

/* ---- the cache of the maps ---- */

#define CACHE_HEAD 160

static void cache_path(const char *path, char *out, size_t cap) {
    uint64_t h = 1469598103934665603ull;
    const char *s;
    char dir[PATH_CAP];
    for (s = path; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '\\') c = '/';
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        h = (h ^ c) * 1099511628211ull;
    }
    snprintf(dir, sizeof(dir), "%s/netdl", plat_cache_dir());
    plat_mkdir(dir);
    snprintf(out, cap, "%s/%016llx.map", dir, (unsigned long long)h);
}

static void put_time(uint8_t *p, const PlatTime *t) {
    write_le32(p, (uint32_t)t->year << 16 | (uint32_t)t->month << 8 | t->day);
    write_le32(p + 4, (uint32_t)t->hour << 16 | (uint32_t)t->minute << 8 | t->second);
    write_le32(p + 8, t->microsecond);
}

void netarc_map_save(const NetArcMap *m, int strict) {
    char cp[PATH_CAP];
    uint8_t h[CACHE_HEAD];
    int fd;
    if (m->state != 2 || !m->blob) return;
    cache_path(m->path, cp, sizeof(cp));
    memset(h, 0, sizeof(h));
    memcpy(h, "ORFMAPC1", 8);
    write_le64(h + 8, m->size);
    put_time(h + 16, &m->mtime);
    h[28] = (uint8_t)strict;
    memcpy(h + 32, m->sha, 32);
    memcpy(h + 64, m->cdsha, 32);
    memcpy(h + 96, m->mapsha, 32);
    write_le64(h + 128, m->members);
    write_le64(h + 136, m->blob_n);
    fd = plat_open(cp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd < 0) return;
    if (plat_write(fd, h, sizeof(h)) != (int)sizeof(h) || plat_write(fd, m->blob, m->blob_n) != (int)m->blob_n) {
        plat_close(fd);
        plat_remove(cp);
        return;
    }
    plat_close(fd);
}

/* The map from the cache: the same size, date and rules; its blob read and checked (netarc_blob_read, its SHA-256). */
static int cache_load(NetArcMap *m, int strict) {
    char cp[PATH_CAP];
    uint8_t h[CACHE_HEAD], t[12], sha[32];
    uint64_t blob_n;
    int fd;
    cache_path(m->path, cp, sizeof(cp));
    fd = plat_open(cp, PLAT_O_READ);
    if (fd < 0) return 0;
    put_time(t, &m->mtime);
    blob_n = 0;
    if (plat_read(fd, h, sizeof(h)) != (int)sizeof(h) || memcmp(h, "ORFMAPC1", 8) != 0 || read_le64(h + 8) != m->size ||
        memcmp(h + 16, t, 12) != 0 || h[28] != (uint8_t)strict || (blob_n = read_le64(h + 136)) < NET_ARC_HEAD ||
        blob_n > NET_ARC_HEAD + (uint64_t)NET_ARC_PIECES * NET_ARC_REC || !(m->blob = malloc((size_t)blob_n)) ||
        plat_read(fd, m->blob, (size_t)blob_n) != (int)blob_n) {
        plat_close(fd);
        free(m->blob);
        m->blob = 0;
        return 0;
    }
    plat_close(fd);
    net_sha256(m->blob, (size_t)blob_n, sha);
    m->blob_n = (size_t)blob_n;
    if (memcmp(sha, h + 96, 32) != 0 ||
        !netarc_blob_read(m->blob, m->blob_n, m->size, read_le32(m->blob + 16), &m->rec, &m->n)) {
        free(m->blob);
        m->blob = 0;
        return 0;
    }
    memcpy(m->sha, h + 32, 32);
    memcpy(m->cdsha, h + 64, 32);
    memcpy(m->mapsha, h + 96, 32);
    m->members = read_le64(h + 128);
    m->cd_off = read_le64(m->blob + 20);
    m->cached = 1;
    m->state = 2;
    return 1;
}

int netarc_map_cached(NetArcMap *m, const char *path, int strict) {
    PlatStat st;
    netarc_map_free(m);
    str_copy(m->path, sizeof(m->path), path);
    m->state = 4;
    if (plat_stat(path, &st) != 0 || st.is_dir || st.size <= 0) {
        str_copy(m->why, sizeof(m->why), "it cannot be read");
        return 0;
    }
    m->size = (uint64_t)st.size;
    m->mtime = st.mtime;
    return cache_load(m, strict);
}

void netarc_map_begin(NetArcMap *m, const char *path, int strict) {
    NetZip z;
    NetZipIo io;
    NetZipPiece *pc;
    int r, n, k;
    if (netarc_map_cached(m, path, strict) || !m->size) return;
    m->fd = plat_open(path, PLAT_O_READ);
    if (m->fd < 0) {
        str_copy(m->why, sizeof(m->why), "it cannot be opened");
        return;
    }
    io.ctx = &m->fd;
    io.pread = netarc_fd_pread;
    io.size = m->size;
    r = netzip_read(&io, 1, strict, &z, m->why, sizeof(m->why));
    if (r != NETZIP_OK) {
        char w[160];
        if (r == NETZIP_PROGRAM) {
            snprintf(w, sizeof(w), "it holds a program (%s)", m->why);
            str_copy(m->why, sizeof(m->why), w);
        }
        plat_close(m->fd);
        m->fd = -1;
        m->state = 3;
        netzip_free(&z);
        return;
    }
    n = netzip_pieces(&z, m->size, 0, 0);
    if (n <= 0 || (uint32_t)n > NET_ARC_PIECES || !(pc = malloc(sizeof(NetZipPiece) * (size_t)n)) ||
        !(m->rec = calloc((size_t)n, sizeof(NetArcRec)))) {
        if (n > 0 && (uint32_t)n <= NET_ARC_PIECES) free(m->rec), m->rec = 0;
        str_copy(m->why, sizeof(m->why), "too many pieces, or no memory for them");
        plat_close(m->fd);
        m->fd = -1;
        m->state = 3;
        netzip_free(&z);
        return;
    }
    netzip_pieces(&z, m->size, pc, n);
    for (k = 0; k < n; k++) {
        m->rec[k].off = pc[k].off;
        m->rec[k].len = pc[k].len;
        m->rec[k].kind = pc[k].kind;
    }
    free(pc);
    m->n = (uint32_t)n;
    m->cd_off = z.cd_off;
    m->members = (uint64_t)z.n;
    netzip_free(&z);
    m->k = 0;
    m->at = 0;
    net_sha256_init(&m->whole);
    net_sha256_init(&m->piece);
    net_sha256_init(&m->cd);
    m->state = 1;
}

int netarc_map_step(NetArcMap *m, uint64_t *budget) {
    static uint8_t buf[1u << 20];
    uint64_t t0 = thread_now_us();
    if (m->state != 1) return 1;
    while (m->k < m->n) {
        NetArcRec *r = &m->rec[m->k];
        uint64_t left = r->off + r->len - m->at;
        size_t n = left < sizeof(buf) ? (size_t)left : sizeof(buf);
        if (*budget == 0) {
            m->us += (double)(thread_now_us() - t0);
            return 0;
        }
        if (n > *budget) n = (size_t)*budget;
        if (plat_pread(m->fd, buf, n, m->at) != (int)n) {
            str_copy(m->why, sizeof(m->why), "it could not be read whole");
            plat_close(m->fd);
            m->fd = -1;
            m->state = 4;
            return 1;
        }
        net_sha256_add(&m->whole, buf, n);
        net_sha256_add(&m->piece, buf, n);
        if (m->at >= m->cd_off) net_sha256_add(&m->cd, buf, n);
        m->at += n;
        *budget -= n;
        if (m->at == r->off + r->len) {
            net_sha256_end(&m->piece, r->sha);
            net_sha256_init(&m->piece);
            m->k++;
        }
    }
    plat_close(m->fd);
    m->fd = -1;
    net_sha256_end(&m->whole, m->sha);
    net_sha256_end(&m->cd, m->cdsha);
    {
        uint32_t k;
        m->blob_n = NET_ARC_HEAD + (size_t)m->n * NET_ARC_REC;
        m->blob = calloc(1, m->blob_n);
        if (!m->blob) {
            str_copy(m->why, sizeof(m->why), "no memory for its map");
            m->state = 4;
            return 1;
        }
        memcpy(m->blob, "ORFARC1", 8);
        write_le64(m->blob + 8, m->size);
        write_le32(m->blob + 16, m->n);
        write_le64(m->blob + 20, m->cd_off);
        memcpy(m->blob + 28, m->sha, 32);
        for (k = 0; k < m->n; k++) {
            uint8_t *q = m->blob + NET_ARC_HEAD + (size_t)k * NET_ARC_REC;
            write_le64(q, m->rec[k].off);
            write_le32(q + 8, m->rec[k].len);
            q[12] = m->rec[k].kind;
            memcpy(q + 16, m->rec[k].sha, 32);
        }
        net_sha256(m->blob, m->blob_n, m->mapsha);
    }
    m->us += (double)(thread_now_us() - t0);
    m->state = 2;
    return 1;
}

/* ---- the client's map of some members of one of its archives ---- */

/* A piece's SHA-256, read through buf (cap bytes). 1 read whole. */
static int piece_sha(int fd, uint8_t *buf, size_t cap, uint64_t off, uint32_t len, uint8_t sha[32]) {
    NetSha256 s;
    net_sha256_init(&s);
    while (len > 0) {
        size_t n = len < cap ? len : cap;
        if (plat_pread(fd, buf, n, off) != (int)n) return 0;
        net_sha256_add(&s, buf, n);
        off += n;
        len -= (uint32_t)n;
    }
    net_sha256_end(&s, sha);
    return 1;
}

/* Room for n more records (NET_ARC_PIECES at most). */
static int rec_room(NetArcMap *m, uint32_t *cap, uint32_t n) {
    NetArcRec *r;
    uint32_t want = *cap ? *cap : 256;
    if (m->n + n <= *cap) return 1;
    if (n > NET_ARC_PIECES - m->n) return 0;
    while (want < m->n + n) want = want > NET_ARC_PIECES / 2 ? NET_ARC_PIECES : want * 2;
    r = realloc(m->rec, sizeof(NetArcRec) * want);
    if (!r) return 0;
    m->rec = r;
    *cap = want;
    return 1;
}

void netarc_map_some(NetArcMap *m, int (*keep)(const NetZipMember *zm, void *ctx), void *ctx, const volatile int *run) {
    enum { BUF = 1u << 20 };
    NetZip z;
    NetZipIo io;
    NetZipPiece *pc = 0;
    uint8_t *buf;
    uint32_t cap = 0;
    int i, pcap = 0;
    uint64_t t0 = thread_now_us();
    if (!m->size) return;
    m->fd = plat_open(m->path, PLAT_O_READ);
    if (m->fd < 0) {
        str_copy(m->why, sizeof(m->why), "it cannot be opened");
        return;
    }
    io.ctx = &m->fd;
    io.pread = netarc_fd_pread;
    io.size = m->size;
    buf = malloc(BUF);
    if (!buf || netzip_read(&io, 0, 0, &z, m->why, sizeof(m->why)) == NETZIP_REFUSED) {
        if (buf) netzip_free(&z);
        free(buf);
        plat_close(m->fd);
        m->fd = -1;
        return;
    }
    m->cd_off = z.cd_off;
    m->members = (uint64_t)z.n;
    for (i = 0; i < z.n && *run; i++) {
        int n, k;
        if (!keep(&z.m[i], ctx) || (n = netzip_member_pieces(&io, &z, i, 0, 0)) <= 0) continue;
        if (n > pcap) {
            NetZipPiece *p = realloc(pc, sizeof(NetZipPiece) * (size_t)n);
            if (!p) break;
            pc = p;
            pcap = n;
        }
        if (!rec_room(m, &cap, (uint32_t)n)) break;
        netzip_member_pieces(&io, &z, i, pc, n);
        for (k = 0; k < n; k++) {
            NetArcRec *r = &m->rec[m->n];
            r->off = pc[k].off;
            r->len = pc[k].len;
            r->kind = pc[k].kind;
            if (!piece_sha(m->fd, buf, BUF, r->off, r->len, r->sha)) break;
            m->n++;
        }
    }
    netzip_free(&z);
    free(pc);
    free(buf);
    plat_close(m->fd);
    m->fd = -1;
    m->us = (double)(thread_now_us() - t0);
    if (*run) m->state = 2;
    else str_copy(m->why, sizeof(m->why), "its reading stopped");
}

int netarc_blob_read(const uint8_t *blob, size_t len, uint64_t size, uint32_t pieces, NetArcRec **out, uint32_t *n) {
    uint32_t k, cnt;
    uint64_t at = 0;
    NetArcRec *r;
    *out = 0;
    *n = 0;
    if (len < NET_ARC_HEAD || memcmp(blob, "ORFARC1", 8) != 0) return 0;
    cnt = read_le32(blob + 16);
    if (read_le64(blob + 8) != size || cnt != pieces || cnt == 0 || cnt > NET_ARC_PIECES || len != NET_ARC_HEAD + (size_t)cnt * NET_ARC_REC) return 0;
    r = calloc(cnt, sizeof(NetArcRec));
    if (!r) return 0;
    for (k = 0; k < cnt; k++) {
        const uint8_t *q = blob + NET_ARC_HEAD + (size_t)k * NET_ARC_REC;
        r[k].off = read_le64(q);
        r[k].len = read_le32(q + 8);
        r[k].kind = q[12];
        memcpy(r[k].sha, q + 16, 32);
        if (r[k].off != at || r[k].len == 0 || r[k].len > NET_ZIP_PIECE || r[k].kind < NETZIP_HEAD || r[k].kind > NETZIP_TAIL) {
            free(r);
            return 0;
        }
        at += r[k].len;
    }
    if (at != size) {
        free(r);
        return 0;
    }
    *out = r;
    *n = cnt;
    return 1;
}

int netarc_cd_load(const char *path, uint64_t *size, uint8_t sha[32], uint8_t **blob, size_t *len, size_t max) {
    NetZip z;
    NetZipIo io;
    PlatStat st;
    char why[160];
    int fd, r;
    uint8_t *b;
    size_t n;
    *blob = 0;
    *len = 0;
    if (plat_stat(path, &st) != 0 || st.is_dir || st.size <= 0) return 0;
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    io.ctx = &fd;
    io.pread = netarc_fd_pread;
    io.size = (uint64_t)st.size;
    r = netzip_read(&io, 0, 0, &z, why, sizeof(why));
    if (r == NETZIP_REFUSED || io.size - z.cd_off > max) {
        if (r != NETZIP_REFUSED) netzip_free(&z);
        plat_close(fd);
        return 0;
    }
    n = (size_t)(io.size - z.cd_off);
    b = malloc(n ? n : 1);
    if (!b || plat_pread(fd, b, n, z.cd_off) != (int)n) {
        free(b);
        netzip_free(&z);
        plat_close(fd);
        return 0;
    }
    netzip_free(&z);
    plat_close(fd);
    net_sha256(b, n, sha);
    *size = io.size;
    *blob = b;
    *len = n;
    return 1;
}

int netarc_cd_sha(const char *path, uint64_t *size, uint8_t sha[32]) {
    NetZip z;
    NetZipIo io;
    PlatStat st;
    char why[160];
    int fd, r;
    uint64_t at;
    NetSha256 h;
    uint8_t *buf;
    /* (its buffer its own: the server's hasher thread reads fingerprints too, protocol 22) */
    const size_t bufn = 1u << 16;
    if (plat_stat(path, &st) != 0 || st.is_dir || st.size <= 0) return 0;
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    io.ctx = &fd;
    io.pread = netarc_fd_pread;
    io.size = (uint64_t)st.size;
    r = netzip_read(&io, 0, 0, &z, why, sizeof(why));
    if (r == NETZIP_REFUSED) {
        plat_close(fd);
        return 0;
    }
    buf = malloc(bufn);
    net_sha256_init(&h);
    for (at = z.cd_off; buf && at < io.size;) {
        size_t n = io.size - at < bufn ? (size_t)(io.size - at) : bufn;
        if (plat_pread(fd, buf, n, at) != (int)n) break;
        net_sha256_add(&h, buf, n);
        at += n;
    }
    free(buf);
    netzip_free(&z);
    plat_close(fd);
    if (at != io.size) return 0;
    net_sha256_end(&h, sha);
    *size = io.size;
    return 1;
}
