/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A mod archive's layout read and checked (netzip.h). */
#include "netzip.h"
#include "byteorder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int no(char *why, size_t cap, const char *fmt, const char *arg) {
    if (why && cap) snprintf(why, cap, fmt, arg ? arg : "");
    return NETZIP_REFUSED;
}

int netzip_program(const char *name) {
    /* (not ".scr": a Windows screen saver elsewhere, but the game's own pit crew scripts here, text read by the game,
       GameData/Scripts and the mods' pit folders) */
    static const char *const k[] = {"exe", "dll", "com", "bat", "cmd", "ps1", "psm1", "psd1", "vbs", "vbe", "js", "jse", "wsf",
                                    "wsh", "msi", "msp", "mst", "cpl", "sys", "drv", "ocx", "ax", "asi", "lnk", "url", "reg", "hta",
                                    "jar", "py", "pyc", "pyw", "sh", "so", "dylib", "app", "pif", "inf", "chm", "efi", "xll", "gadget",
                                    "appx", "msix", "application", "ps2", "ws", "sct", "dmg", "pkg", "deb", "rpm", "apk", "vpk", "elf"};
    const char *dot = strrchr(name, '.'), *slash = strrchr(name, '/');
    size_t i;
    if (!dot || (slash && dot < slash)) return 0;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++)
        if (strcasecmp(dot + 1, k[i]) == 0) return 1;
    return 0;
}

/* A member's name: relative, no drive, stream, '..', control character, reserved name or segment ending with a dot or
   a space ('\' read as '/'; a final '/' is a folder's). */
static int name_ok(const uint8_t *s, size_t n) {
    size_t i, seg = 0;
    if (n == 0 || s[0] == '/' || s[0] == '\\') return 0;
    for (i = 0; i <= n; i++) {
        int c = i < n ? s[i] : '/';
        if (i < n && (c < 32 || c == 127 || c == ':' || c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')) return 0;
        if (c == '/' || c == '\\') {
            size_t len = i - seg;
            const uint8_t *g = s + seg;
            if (len == 0 && i < n) return 0;
            if (len > 0) {
                char stem[8];
                size_t k = 0, j;
                if ((len == 1 && g[0] == '.') || (len == 2 && g[0] == '.' && g[1] == '.')) return 0;
                if (g[len - 1] == '.' || g[len - 1] == ' ') return 0;
                for (j = 0; j < len && g[j] != '.' && k < sizeof(stem) - 1; j++) stem[k++] = (char)(g[j] >= 'a' && g[j] <= 'z' ? g[j] - 32 : g[j]);
                stem[k] = 0;
                if (j == len || g[j] == '.') {
                    if (!strcmp(stem, "CON") || !strcmp(stem, "PRN") || !strcmp(stem, "AUX") || !strcmp(stem, "NUL")) return 0;
                    if (k == 4 && (!strncmp(stem, "COM", 3) || !strncmp(stem, "LPT", 3)) && stem[3] >= '1' && stem[3] <= '9') return 0;
                }
            }
            seg = i + 1;
        }
    }
    return 1;
}

static int by_lh(const void *a, const void *b) {
    const NetZipMember *x = a, *y = b;
    return x->lh < y->lh ? -1 : x->lh > y->lh;
}

static int by_index(const void *a, const void *b) {
    const NetZipMember *x = a, *y = b;
    return x->index < y->index ? -1 : x->index > y->index;
}

void netzip_free(NetZip *z) {
    free(z->m);
    free(z->names);
    memset(z, 0, sizeof(*z));
}

/* A member's place in the file from its local header (limit: the next member's local header, or the directory): its
   data's first byte and its end, its descriptor included. 0 when sound; else what is wrong with it. */
static const char *member_place(const NetZipIo *io, NetZipMember *m, uint64_t limit) {
    uint8_t lh[30];
    uint64_t end;
    if (!io->pread(io->ctx, lh, 30, m->lh) || read_le32(lh) != 0x04034b50u) return "a member's local header is missing";
    m->data = m->lh + 30 + read_le16(lh + 26) + read_le16(lh + 28);
    end = m->data + m->csize;
    if (end > limit) return "a member's data runs over the next one";
    /* a data descriptor after it (bit 3): 12 to 24 bytes, its signature or not; nothing else */
    if (limit > end && (!(m->flags & 8) || limit - end > 24 || limit - end < 12)) return "bytes hidden after a member's data";
    m->end = limit;
    return 0;
}

static int zip_read(const NetZipIo *io, int local_headers, int strict, int names, NetZip *z, char *why, size_t cap);

int netzip_read(const NetZipIo *io, int local_headers, int strict, NetZip *z, char *why, size_t cap) {
    return zip_read(io, local_headers, strict, 0, z, why, cap);
}

/* netzip_dir's reader: the directory's bytes in memory, zeros before them (they hold no end record: the end's search
   reads up to 64 KiB before the end). */
typedef struct DirMem {
    const uint8_t *blob;
    uint64_t at;
    size_t len;
} DirMem;

static int dir_pread(void *ctx, void *buf, size_t n, uint64_t at) {
    const DirMem *d = ctx;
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

int netzip_dir(const uint8_t *blob, size_t len, uint64_t size, NetZip *z, char *why, size_t cap) {
    DirMem d;
    NetZipIo io;
    int r, i;
    memset(z, 0, sizeof(*z));
    if (!blob || len < 22 || len > size) return no(why, cap, "its directory's size is not one of the archive's%s", 0);
    d.blob = blob;
    d.len = len;
    d.at = size - len;
    io.ctx = &d;
    io.pread = dir_pread;
    io.size = size;
    r = zip_read(&io, 0, 1, 1, z, why, cap);
    if (r == NETZIP_REFUSED) return r;
    if (z->cd_off != size - len) {
        netzip_free(z);
        return no(why, cap, "its directory does not start where the bytes sent start%s", 0);
    }
    /* (sorted by their local headers: two at the same place would be one member under two names) */
    for (i = 1; i < z->n; i++)
        if (z->m[i].lh == z->m[i - 1].lh) {
            netzip_free(z);
            return no(why, cap, "two members at the same place%s", 0);
        }
    qsort(z->m, (size_t)z->n, sizeof(NetZipMember), by_index);
    return r;
}

/* A zip's directory being read: the archive's reader, the rules asked (strict: the members' rules, names: their names
   kept), the directory's place, size and members (from its end), its bytes and the next entry's place in them, the zip
   read, the names' pool size, where to say what is wrong. */
typedef struct ZipRead {
    const NetZipIo *io;
    int strict, names;
    uint64_t n, cd_size, cd_off, at;
    uint8_t *cd;
    NetZip *z;
    size_t cap_names;
    char *why;
    size_t cap;
} ZipRead;

/* The zip refused once its directory is read: its bytes and the zip freed, what is wrong said (fmt and its one
   argument). */
static int zip_refuse(ZipRead *r, const char *fmt, const char *arg) {
    free(r->cd);
    netzip_free(r->z);
    return no(r->why, r->cap, fmt, arg);
}

/* The archive's end: its end record, whose comment ends the file exactly, on one disk; zip64's records for a large one
   (the zip64 record, then its locator, then the end record: nothing between them); its central directory just before
   them. NETZIP_OK with its place, size and members, else the refusal. */
static int zip_end_records(ZipRead *r) {
    const NetZipIo *io = r->io;
    uint8_t tail[65557];
    size_t tn;
    long k;
    uint64_t eocd, tail_from;
    int found = 0;
    tn = io->size < sizeof(tail) ? (size_t)io->size : sizeof(tail);
    if (!io->pread(io->ctx, tail, tn, io->size - tn)) return no(r->why, r->cap, "its end could not be read%s", 0);
    for (k = (long)tn - 22; k >= 0; k--) {
        /* the end record whose comment ends the file exactly (a byte after it would be hidden) */
        if (read_le32(tail + k) == 0x06054b50u && (size_t)k + 22 + read_le16(tail + k + 20) == tn) {
            found = 1;
            break;
        }
    }
    if (!found) return no(r->why, r->cap, "no end of central directory that ends the file%s", 0);
    eocd = io->size - tn + (uint64_t)k;
    if (read_le16(tail + k + 4) != 0 ||
        read_le16(tail + k + 6) != 0) return no(r->why, r->cap, "a zip on several disks%s", 0);
    r->n = read_le16(tail + k + 10);
    r->cd_size = read_le32(tail + k + 12);
    r->cd_off = read_le32(tail + k + 16);
    tail_from = eocd;
    if (r->n == 0xFFFF || r->cd_size == 0xFFFFFFFFu || r->cd_off == 0xFFFFFFFFu) {
        uint8_t loc[20], z64[56];
        if (eocd < 76 || !io->pread(io->ctx, loc, 20, eocd - 20) || read_le32(loc) != 0x07064b50u ||
            read_le64(loc + 8) > eocd - 76 || !io->pread(io->ctx, z64, 56, read_le64(loc + 8)) ||
            read_le32(z64) != 0x06064b50u)
            return no(r->why, r->cap, "a zip64 record is missing%s", 0);
        r->n = read_le64(z64 + 32);
        r->cd_size = read_le64(z64 + 40);
        r->cd_off = read_le64(z64 + 48);
        tail_from = read_le64(loc + 8);
        /* (the zip64 record, then its locator, then the end record: nothing between them) */
        if (read_le64(z64 + 4) > eocd || tail_from + 12 + read_le64(z64 + 4) + 20 != eocd)
            return no(r->why, r->cap, "bytes between the zip64 records%s", 0);
    }
    if (r->n > NET_ZIP_MEMBERS || r->cd_size > (512u << 20) || r->cd_off > tail_from || r->cd_size != tail_from - r->cd_off)
        return no(r->why, r->cap, "its central directory is out of its place%s", 0);
    return NETZIP_OK;
}

/* A directory entry h's sizes and local header's place (its name nlen bytes, its extra field xlen): the entry's own,
   or zip64's extra field's for those it marks. 0 when the extra field is damaged. */
static int zip_entry_sizes(const uint8_t *h, uint32_t nlen, uint32_t xlen, uint64_t *usize, uint64_t *csize, uint64_t *lho) {
    const uint8_t *x = h + 46 + nlen, *xe = x + xlen;
    *csize = read_le32(h + 20);
    *usize = read_le32(h + 24);
    *lho = read_le32(h + 42);
    while (x + 4 <= xe) {
        uint32_t tag = read_le16(x), len = read_le16(x + 2);
        const uint8_t *v = x + 4, *q = v, *qe = v + len;
        if (v + len > xe) return 0;
        if (tag == 0x0001) {
            if (*usize == 0xFFFFFFFFu) {
                if (q + 8 > qe) return 0;
                *usize = read_le64(q), q += 8;
            }
            if (*csize == 0xFFFFFFFFu) {
                if (q + 8 > qe) return 0;
                *csize = read_le64(q), q += 8;
            }
            if (*lho == 0xFFFFFFFFu) {
                if (q + 8 > qe) return 0;
                *lho = read_le64(q);
            }
        }
        x = v + len;
    }
    return 1;
}

/* Member m's name (nlen bytes) kept in the zip's pool, which grows by doubling (the directory's own bytes bound it).
   0 without memory. */
static int zip_name_keep(ZipRead *r, NetZipMember *m, const char *name, uint32_t nlen) {
    NetZip *z = r->z;
    if (z->names_n + nlen + 1 > r->cap_names) {
        size_t nc = r->cap_names ? r->cap_names * 2 : 65536;
        char *nn;
        while (nc < z->names_n + nlen + 1) nc *= 2;
        nn = realloc(z->names, nc);
        if (!nn) return 0;
        z->names = nn;
        r->cap_names = nc;
    }
    m->name = (uint32_t)z->names_n;
    memcpy(z->names + z->names_n, name, (size_t)nlen + 1);
    z->names_n += (size_t)nlen + 1;
    return 1;
}

/* Member i from its directory entry (the next one): its record, its sizes and place, the strict rules (a safe relative
   name, no encryption, a stored or a deflated file's sizes, the unpacked total, a program noted), its name kept.
   NETZIP_OK, else the refusal. */
static int zip_directory_entry(ZipRead *r, int i) {
    const uint8_t *h = r->cd + r->at;
    uint32_t nlen, xlen, clen;
    uint64_t usize, csize, lho;
    NetZip *z = r->z;
    NetZipMember *m = &z->m[i];
    char name[NET_ZIP_NAME + 1];
    if (r->at + 46 > r->cd_size || read_le32(h) != 0x02014b50u) return zip_refuse(r, "its central directory is damaged%s", 0);
    nlen = read_le16(h + 28);
    xlen = read_le16(h + 30);
    clen = read_le16(h + 32);
    if (r->at + 46 + nlen + xlen + clen > r->cd_size || nlen > NET_ZIP_NAME) return zip_refuse(r, "its central directory is damaged%s", 0);
    if (read_le16(h + 34) != 0) return zip_refuse(r, "its central directory is damaged%s", 0);
    m->flags = (uint16_t)read_le16(h + 8);
    m->method = (uint16_t)read_le16(h + 10);
    m->crc = read_le32(h + 16);
    if (!zip_entry_sizes(h, nlen, xlen, &usize, &csize, &lho)) return zip_refuse(r, "its central directory is damaged%s", 0);
    memcpy(name, h + 46, nlen);
    name[nlen] = 0;
    if (r->strict && (!name_ok(h + 46, nlen) || memchr(h + 46, 0, nlen))) return zip_refuse(r, "a member's name is not a safe relative path: %s", name);
    if (r->strict && (m->flags & 1)) return zip_refuse(r, "an encrypted member: %s", name);
    if (r->strict && (m->method == 0 ? csize != usize : m->method == 8 ? usize / NET_ZIP_RATIO > csize : 1))
        return zip_refuse(r, "a member's sizes are not a stored or a deflated file's (a trapped archive): %s", name);
    if (lho + 30 > r->cd_off || csize > r->cd_off) return zip_refuse(r, "a member out of the file: %s", name);
    m->lh = lho;
    m->csize = csize;
    m->usize = usize;
    z->unpacked += usize;
    if (r->strict && z->unpacked > NET_ZIP_UNPACKED) return zip_refuse(r, "more than 256 GiB unpacked (a trapped archive)%s", 0);
    if (r->strict && !z->program[0] && netzip_program(name)) snprintf(z->program, sizeof(z->program), "%s", name);
    m->index = (uint32_t)i;
    if (r->names && !zip_name_keep(r, m, name, nlen)) return zip_refuse(r, "no memory for its names%s", 0);
    z->n = i + 1;
    r->at += 46 + nlen + xlen + clen;
    return NETZIP_OK;
}

/* The members in the file's order (their local headers'), each where the one before ends (its local header, its data,
   its descriptor), the directory where the last ends: no byte hidden between them. NETZIP_OK, else the refusal. */
static int zip_local_headers(ZipRead *r) {
    NetZip *z = r->z;
    uint64_t next = 0;
    int i;
    for (i = 0; i < z->n; i++) {
        NetZipMember *m = &z->m[i];
        uint64_t limit = i + 1 < z->n ? z->m[i + 1].lh : r->cd_off;
        const char *bad;
        if (m->lh != next) return zip_refuse(r, "bytes before a member's local header (hidden, or members over each other)%s", 0);
        if ((bad = member_place(r->io, m, limit)) != 0) return zip_refuse(r, "%s", bad);
        next = limit;
    }
    if (next != r->cd_off) return zip_refuse(r, "bytes hidden before the central directory%s", 0);
    return NETZIP_OK;
}

static int zip_read(const NetZipIo *io, int local_headers, int strict, int names, NetZip *z, char *why, size_t cap) {
    ZipRead r;
    int i;
    memset(z, 0, sizeof(*z));
    if (why && cap) why[0] = 0;
    if (!io || io->size < 22) return no(why, cap, "not a zip (too short)%s", 0);
    memset(&r, 0, sizeof(r));
    r.io = io;
    r.strict = strict;
    r.names = names;
    r.z = z;
    r.why = why;
    r.cap = cap;
    if (zip_end_records(&r) == NETZIP_REFUSED) return NETZIP_REFUSED;
    r.cd = malloc(r.cd_size ? (size_t)r.cd_size : 1);
    z->m = calloc(r.n ? (size_t)r.n : 1, sizeof(NetZipMember));
    if (!r.cd || !z->m) return zip_refuse(&r, "no memory for its directory%s", 0);
    if (r.cd_size && !io->pread(io->ctx, r.cd, (size_t)r.cd_size, r.cd_off)) return zip_refuse(&r, "its central directory could not be read%s", 0);
    z->cd_off = r.cd_off;
    for (i = 0; (uint64_t)i < r.n; i++) {
        if (zip_directory_entry(&r, i) == NETZIP_REFUSED) return NETZIP_REFUSED;
    }
    free(r.cd);
    r.cd = 0;
    if (r.at != r.cd_size) return zip_refuse(&r, "bytes in its central directory past its members%s", 0);
    qsort(z->m, (size_t)z->n, sizeof(NetZipMember), by_lh);
    if (local_headers && zip_local_headers(&r) == NETZIP_REFUSED) return NETZIP_REFUSED;
    if (z->program[0]) {
        if (why && cap) snprintf(why, cap, "%s", z->program);
        return NETZIP_PROGRAM;
    }
    return NETZIP_OK;
}

static int piece_add(NetZipPiece *out, int cap, int n, uint64_t off, uint64_t len, int kind) {
    while (len > 0) {
        uint32_t l = len > NET_ZIP_PIECE ? NET_ZIP_PIECE : (uint32_t)len;
        if (out && n < cap) {
            out[n].off = off;
            out[n].len = l;
            out[n].kind = (uint8_t)kind;
        }
        n++;
        off += l;
        len -= l;
    }
    return n;
}

/* A placed member's pieces after the n first ones: its local header, its data, its descriptor. */
static int member_pieces(const NetZipMember *m, NetZipPiece *out, int cap, int n) {
    n = piece_add(out, cap, n, m->lh, m->data - m->lh, NETZIP_HEAD);
    n = piece_add(out, cap, n, m->data, m->csize, NETZIP_DATA);
    return piece_add(out, cap, n, m->data + m->csize, m->end - (m->data + m->csize), NETZIP_TAIL);
}

int netzip_pieces(const NetZip *z, uint64_t size, NetZipPiece *out, int cap) {
    int i, n = 0;
    for (i = 0; i < z->n; i++) n = member_pieces(&z->m[i], out, cap, n);
    n = piece_add(out, cap, n, z->cd_off, size - z->cd_off, NETZIP_TAIL);
    return n;
}

int netzip_member_pieces(const NetZipIo *io, NetZip *z, int i, NetZipPiece *out, int cap) {
    NetZipMember *m = &z->m[i];
    if (!m->end && member_place(io, m, i + 1 < z->n ? z->m[i + 1].lh : z->cd_off)) return 0;
    return member_pieces(m, out, cap, 0);
}
