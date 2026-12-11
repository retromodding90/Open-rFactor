/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The archives' formats (modarc.h; PORTING "Mod archives (port choice)"). A zip is read from its central directory
   (zip64 included: an archive or a member past 4 GiB), its members stored (method 0) or deflated (8) unpacked by zlib;
   a 7z from its header by the LZMA SDK's reader (7zArcIn.c), its blocks decoded by its LZMA and LZMA2 decoders as
   streams, or by its block decoder (7zDec.c: BCJ, BCJ2, the branch filters, delta) in memory. */
#include "modarc.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include <zlib.h>

#include "byteorder.h"
#include "reason.h"
#include "third_party/lzma/7z.h"
#include "third_party/lzma/7zCrc.h"
#include "third_party/lzma/LzmaDec.h"
#include "third_party/lzma/Lzma2Dec.h"

#define SLICE (256u * 1024u)

int arc_kind(const uint8_t *h, size_t n) {
    if (n >= 4 && h[0] == 'P' && h[1] == 'K' && ((h[2] == 3 && h[3] == 4) || (h[2] == 5 && h[3] == 6))) return ARC_ZIP;
    if (n >= 6 && h[0] == '7' && h[1] == 'z' && h[2] == 0xBC && h[3] == 0xAF && h[4] == 0x27 && h[5] == 0x1C) return ARC_7Z;
    if (n >= 6 && memcmp(h, "Rar!\x1a\x07", 6) == 0) return ARC_RAR;
    return ARC_NONE;
}

static int ext_is(const char *name, const char *ext) {
    size_t n = strlen(name), e = strlen(ext), i;
    if (n <= e) return 0;
    for (i = 0; i < e; i++) {
        char c = name[n - e + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != ext[i]) return 0;
    }
    return 1;
}

int arc_kind_of_name(const char *name) {
    if (!name) return ARC_NONE;
    if (ext_is(name, ".zip")) return ARC_ZIP;
    if (ext_is(name, ".7z")) return ARC_7Z;
    if (ext_is(name, ".rar")) return ARC_RAR;
    return ARC_NONE;
}

/* ---- names ---- */

/* Code page 437, the zip format's own for a name without its UTF-8 flag: the characters of bytes 128 to 255. */
static const uint16_t k_cp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0,
};

static size_t utf8_put(unsigned c, char *out, size_t at, size_t cap) {
    if (c < 0x80) {
        if (at + 1 < cap) out[at++] = (char)c;
    } else if (c < 0x800) {
        if (at + 2 < cap) {
            out[at++] = (char)(0xC0 | (c >> 6));
            out[at++] = (char)(0x80 | (c & 0x3F));
        }
    } else if (c < 0x10000) {
        if (at + 3 < cap) {
            out[at++] = (char)(0xE0 | (c >> 12));
            out[at++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[at++] = (char)(0x80 | (c & 0x3F));
        }
    } else if (at + 4 < cap) {
        out[at++] = (char)(0xF0 | (c >> 18));
        out[at++] = (char)(0x80 | ((c >> 12) & 0x3F));
        out[at++] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[at++] = (char)(0x80 | (c & 0x3F));
    }
    return at;
}

/* A raw name cleaned (modarc.h): '\' as '/', empty and "." segments and a drive dropped. 0: set aside (a ".." segment,
   the Mac's __MACOSX, nothing left). *dir: the name ended with a separator. */
static int clean_name(const char *in, char *out, size_t cap, int *dir) {
    size_t at = 0;
    const char *p = in;
    int first = 1;
    *dir = 0;
    if (cap) out[0] = 0;
    while (*p) {
        const char *s;
        size_t n;
        while (*p == '/' || *p == '\\') p++;
        s = p;
        while (*p && *p != '/' && *p != '\\') p++;
        n = (size_t)(p - s);
        if (!*p && n == 0) break;
        if (n == 0 || (n == 1 && s[0] == '.')) continue;
        if (n == 2 && s[0] == '.' && s[1] == '.') return 0;
        if (first && n == 2 && s[1] == ':') continue;
        if (first && n == 8 && memcmp(s, "__MACOSX", 8) == 0) return 0;
        if (at + n + 2 >= cap) return 0;
        if (at) out[at++] = '/';
        memcpy(out + at, s, n);
        at += n;
        out[at] = 0;
        first = 0;
    }
    {
        size_t len = strlen(in);
        *dir = len > 0 && (in[len - 1] == '/' || in[len - 1] == '\\');
    }
    return at > 0;
}

/* ---- the list ---- */

typedef ArcBuild Build;

static ArcEntry *build_add(Build *b, const char *clean) {
    size_t n = strlen(clean) + 1;
    ArcEntry *e;
    if (b->l->n >= b->cap) {
        int cap = b->cap ? b->cap * 2 : 256;
        ArcEntry *ne = realloc(b->l->e, (size_t)cap * sizeof(ArcEntry));
        uint32_t *na = realloc(b->name_at, (size_t)cap * sizeof(uint32_t));
        if (ne) b->l->e = ne;
        if (na) b->name_at = na;
        if (!ne || !na) return 0;
        b->cap = cap;
    }
    if (b->names_used + n > b->names_cap) {
        size_t cap = b->names_cap ? b->names_cap * 2 : 8192;
        char *nn;
        while (cap < b->names_used + n) cap *= 2;
        nn = realloc(b->l->names, cap);
        if (!nn) return 0;
        b->l->names = nn;
        b->names_cap = cap;
    }
    memcpy(b->l->names + b->names_used, clean, n);
    b->name_at[b->l->n] = (uint32_t)b->names_used;
    b->names_used += n;
    e = &b->l->e[b->l->n++];
    memset(e, 0, sizeof(*e));
    e->folder = ARC_NO_FOLDER;
    e->readable = 1;
    return e;
}

static void build_end(Build *b) {
    int i;
    for (i = 0; i < b->l->n; i++) b->l->e[i].name = b->l->names + b->name_at[i];
    b->l->bytes += (size_t)b->cap * sizeof(ArcEntry) + b->names_cap;
    free(b->name_at);
    b->name_at = 0;
}

/* ---- a folder read as an archive (modarc.h ArcBuild) ---- */

void arc_dir_begin(ArcBuild *b, ArcList *l) {
    memset(b, 0, sizeof(*b));
    memset(l, 0, sizeof(*l));
    l->kind = ARC_DIR;
    b->l = l;
}

void arc_dir_add(ArcBuild *b, const char *name, uint64_t size, const ArcTime *mtime, int is_dir) {
    char clean[1024];
    int dir;
    ArcEntry *e;
    if (b->failed) return;
    if (!clean_name(name, clean, sizeof(clean), &dir)) {
        b->l->set_aside++;
        return;
    }
    e = build_add(b, clean);
    if (!e) {
        b->failed = 1;
        return;
    }
    e->is_dir = (uint8_t)(is_dir != 0);
    e->size = is_dir ? 0 : size;
    e->packed = e->size;
    e->method = ARC_STORED;
    if (mtime) e->mtime = *mtime;
}

int arc_dir_end(ArcBuild *b) {
    if (b->failed) {
        free(b->name_at);
        b->name_at = 0;
        arc_list_free(b->l);
        return 0;
    }
    build_end(b);
    return 1;
}

static void unreadable(ArcList *l, ArcEntry *e, const char *why) {
    e->readable = 0;
    l->unreadable++;
    if (!l->why[0]) snprintf(l->why, sizeof(l->why), "%s", why);
}

static void dos_time(uint16_t time, uint16_t date, ArcTime *t) {
    if (!date) return;
    t->year = (unsigned short)(1980 + (date >> 9));
    t->month = (unsigned short)((date >> 5) & 15);
    t->day = (unsigned short)(date & 31);
    t->hour = (unsigned short)(time >> 11);
    t->minute = (unsigned short)((time >> 5) & 63);
    t->second = (unsigned short)((time & 31) * 2);
}

/* ---- zip ---- */

/* An entry made over another archive's file (modarc.h ArcOver): its field's CRC-32, size and note kept. */
static int over_add(ArcList *l, int entry, const uint8_t *v, size_t len) {
    ArcOver *o;
    if (l->nover % 16 == 0) {
        ArcOver *p = realloc(l->over, (size_t)(l->nover + 16) * sizeof(ArcOver));
        if (!p) return 0;
        l->over = p;
    }
    o = &l->over[l->nover];
    o->entry = entry;
    o->crc = read_le32(v + 4);
    o->size = read_le64(v + 8);
    o->note = malloc(len - 16 + 1);
    if (!o->note) return 0;
    memcpy(o->note, v + 16, len - 16);
    o->note[len - 16] = 0;
    l->nover++;
    l->bytes += sizeof(ArcOver) + len - 16 + 1;
    return 1;
}

const ArcOver *arc_over(const ArcList *l, int entry) {
    int lo = 0, hi = l ? l->nover - 1 : -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (l->over[mid].entry == entry) return &l->over[mid];
        if (l->over[mid].entry < entry) lo = mid + 1;
        else hi = mid - 1;
    }
    return 0;
}

/* The central directory's count of entries, size and place, read from the end of the zip (its zip64 record when the
   end says so). 0, with the reason, when it has none. */
static int zip_directory_place(const ArcIo *io, uint64_t *n_out, uint64_t *cd_size_out, uint64_t *cd_off_out, char *err,
                               size_t cap) {
    uint8_t *tail = 0;
    size_t tn = io->size < 65557 ? (size_t)io->size : 65557;
    uint64_t eocd = 0, n, cd_size, cd_off;
    long k;
    int found = 0;
    if (tn < 22) {
        reason_set(err, cap, "too short for a zip");
        return 0;
    }
    tail = malloc(tn);
    if (!tail || !io->pread(io->ctx, tail, tn, io->size - tn)) {
        reason_set(err, cap, "its end could not be read");
        free(tail);
        return 0;
    }
    for (k = (long)tn - 22; k >= 0; k--) {
        if (read_le32(tail + k) == 0x06054b50u) {
            found = 1;
            break;
        }
    }
    if (!found) {
        reason_set(err, cap, "no end of central directory (not a zip, or cut short)");
        free(tail);
        return 0;
    }
    eocd = io->size - tn + (uint64_t)k;
    if (read_le16(tail + k + 4) != 0 || read_le16(tail + k + 6) != 0) {
        reason_set(err, cap, "a zip on several disks");
        free(tail);
        return 0;
    }
    n = read_le16(tail + k + 10);
    cd_size = read_le32(tail + k + 12);
    cd_off = read_le32(tail + k + 16);
    if (n == 0xFFFF || cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu) {
        uint8_t loc[20], z[56];
        if (eocd >= 20 && io->pread(io->ctx, loc, 20, eocd - 20) && read_le32(loc) == 0x07064b50u &&
            io->pread(io->ctx, z, 56, read_le64(loc + 8)) && read_le32(z) == 0x06064b50u) {
            n = read_le64(z + 32);
            cd_size = read_le64(z + 40);
            cd_off = read_le64(z + 48);
        } else if (cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu) {
            reason_set(err, cap, "a zip64 record is missing");
            free(tail);
            return 0;
        } else {
            /* 65,535 entries without zip64: the directory is walked to its end. */
            n = 4000000u;
        }
    }
    free(tail);
    *n_out = n;
    *cd_size_out = cd_size;
    *cd_off_out = cd_off;
    return 1;
}

static int zip_list(ArcList *l, const ArcIo *io, char *err, size_t cap) {
    uint8_t *cd = 0;
    size_t i, at;
    uint64_t n, cd_size, cd_off;
    int ok = 0;
    Build b;
    memset(&b, 0, sizeof(b));
    b.l = l;
    if (!zip_directory_place(io, &n, &cd_size, &cd_off, err, cap)) return 0;
    if (cd_off + cd_size > io->size || cd_size > (512u << 20) || n > 4000000u) {
        reason_set(err, cap, "its central directory is out of the file");
        return 0;
    }
    cd = malloc(cd_size ? (size_t)cd_size : 1);
    if (!cd || (cd_size && !io->pread(io->ctx, cd, (size_t)cd_size, cd_off))) {
        reason_set(err, cap, "its central directory could not be read");
        free(cd);
        return 0;
    }
    l->kind = ARC_ZIP;
    for (at = 0, i = 0; i < n && at + 46 <= cd_size; i++) {
        const uint8_t *h = cd + at;
        uint16_t flags, method, nlen, xlen, clen;
        uint64_t usize, csize, lho;
        char raw[1024], name[1024];
        const uint8_t *x, *xe, *over = 0;
        int dir, utf8;
        size_t j, rn = 0, over_len = 0;
        ArcEntry *e;
        if (read_le32(h) != 0x02014b50u) break;
        flags = read_le16(h + 8);
        method = read_le16(h + 10);
        nlen = read_le16(h + 28);
        xlen = read_le16(h + 30);
        clen = read_le16(h + 32);
        if (at + 46 + (size_t)nlen + xlen + clen > cd_size) break;
        usize = read_le32(h + 24);
        csize = read_le32(h + 20);
        lho = read_le32(h + 42);
        utf8 = (flags & 0x800) != 0;
        x = h + 46 + nlen;
        xe = x + xlen;
        /* The name: UTF-8 (its flag) or code page 437, unless a Unicode path field gives its UTF-8 form. */
        for (j = 0; j < nlen; j++) {
            unsigned c = h[46 + j];
            if (!c) break;
            if (utf8 || c < 0x80) {
                if (rn + 1 < sizeof(raw)) raw[rn++] = (char)c;
            } else {
                rn = utf8_put(k_cp437[c - 0x80], raw, rn, sizeof(raw));
            }
        }
        raw[rn] = 0;
        while (x + 4 <= xe) {
            uint16_t tag = read_le16(x), len = read_le16(x + 2);
            const uint8_t *v = x + 4;
            if (v + len > xe) break;
            if (tag == 0x0001) {
                const uint8_t *q = v, *qe = v + len;
                if (usize == 0xFFFFFFFFu && q + 8 <= qe) {
                    usize = read_le64(q);
                    q += 8;
                }
                if (csize == 0xFFFFFFFFu && q + 8 <= qe) {
                    csize = read_le64(q);
                    q += 8;
                }
                if (lho == 0xFFFFFFFFu && q + 8 <= qe) lho = read_le64(q);
            } else if (tag == 0x7075 && len > 5 && v[0] == 1 && (size_t)len - 5 < sizeof(raw)) {
                memcpy(raw, v + 5, (size_t)len - 5);
                raw[len - 5] = 0;
            } else if (tag == ARC_OVER_ID && len >= 16 && memcmp(v, "ORF", 3) == 0 && v[3] == 1) {
                over = v;
                over_len = len;
            }
            x = v + len;
        }
        at += 46 + (size_t)nlen + xlen + clen;
        if (!clean_name(raw, name, sizeof(name), &dir)) {
            l->set_aside++;
            continue;
        }
        /* A folder: its name ends with a separator (or the DOS folder bit with no data). */
        if (!dir && (read_le32(h + 38) & 0x10u) && usize == 0 && csize == 0) dir = 1;
        e = build_add(&b, name);
        if (!e) {
            reason_set(err, cap, "out of memory");
            goto done;
        }
        e->is_dir = (uint8_t)dir;
        e->size = dir ? 0 : usize;
        e->packed = dir ? 0 : csize;
        e->at = lho;
        e->crc = read_le32(h + 16);
        e->has_crc = !dir;
        e->method = method;
        dos_time(read_le16(h + 12), read_le16(h + 14), &e->mtime);
        if (dir) continue;
        if (over && !over_add(l, l->n - 1, over, over_len)) {
            reason_set(err, cap, "out of memory");
            goto done;
        }
        if (flags & 1) unreadable(l, e, "an encrypted member");
        else if (method != ARC_STORED && method != ARC_DEFLATE) {
            char why[64];
            snprintf(why, sizeof(why), "compression method %u (only stored and deflate are read)", method);
            unreadable(l, e, why);
        } else if (lho + 30 + csize > io->size || (method == ARC_STORED && csize != usize)) {
            unreadable(l, e, "a member out of the file");
        }
    }
    ok = 1;
done:
    build_end(&b);
    l->bytes += (size_t)cd_size;
    free(cd);
    return ok;
}

uint64_t arc_zip_data(const ArcIo *io, const ArcEntry *e) {
    uint8_t h[30];
    uint64_t data;
    if (!io->pread(io->ctx, h, 30, e->at) || read_le32(h) != 0x04034b50u) return 0;
    data = e->at + 30 + read_le16(h + 26) + read_le16(h + 28);
    if (data + e->packed > io->size) return 0;
    return data;
}

int arc_unpack_zip(const ArcList *l, const ArcIo *io, int entry, const ArcSink *s, char *err, size_t cap) {
    const ArcEntry *e;
    uint8_t *in = 0, *out = 0;
    uint64_t data, left, total = 0, at;
    uLong crc = crc32(0L, Z_NULL, 0);
    z_stream zs;
    int ok = 0, zinit = 0, zr = Z_OK;
    if (!l || entry < 0 || entry >= l->n || l->kind != ARC_ZIP) return 0;
    e = &l->e[entry];
    if (!e->readable || e->is_dir) {
        reason_set(err, cap, "not a member the port reads");
        return 0;
    }
    data = arc_zip_data(io, e);
    if (!data) {
        reason_set(err, cap, "its local header is not there");
        return 0;
    }
    if (!s->begin(s->ctx, entry)) return 1;
    in = malloc(SLICE);
    out = malloc(SLICE);
    if (!in || !out) {
        reason_set(err, cap, "out of memory");
        goto end;
    }
    left = e->packed;
    at = data;
    if (e->method == ARC_STORED) {
        while (left) {
            size_t n = left > SLICE ? SLICE : (size_t)left;
            if (!io->pread(io->ctx, in, n, at) || !s->write(s->ctx, in, n)) {
                reason_set(err, cap, "a read or a write failed");
                goto end;
            }
            crc = crc32(crc, in, (uInt)n);
            at += n;
            left -= n;
            total += n;
        }
    } else {
        memset(&zs, 0, sizeof(zs));
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            reason_set(err, cap, "zlib could not start");
            goto end;
        }
        zinit = 1;
        while (zr != Z_STREAM_END) {
            if (zs.avail_in == 0 && left) {
                size_t n = left > SLICE ? SLICE : (size_t)left;
                if (!io->pread(io->ctx, in, n, at)) {
                    reason_set(err, cap, "a read failed");
                    goto end;
                }
                at += n;
                left -= n;
                zs.next_in = in;
                zs.avail_in = (uInt)n;
            }
            zs.next_out = out;
            zs.avail_out = SLICE;
            zr = inflate(&zs, Z_NO_FLUSH);
            if (zr != Z_OK && zr != Z_STREAM_END && !(zr == Z_BUF_ERROR && zs.avail_in == 0 && left)) {
                reason_set(err, cap, "its deflate stream is damaged");
                goto end;
            }
            if (SLICE - zs.avail_out) {
                size_t n = SLICE - zs.avail_out;
                if (total + n > e->size || !s->write(s->ctx, out, n)) {
                    reason_set(err, cap, total + n > e->size ? "more bytes than its size" : "a write failed");
                    goto end;
                }
                crc = crc32(crc, out, (uInt)n);
                total += n;
            } else if (zr != Z_STREAM_END && zs.avail_in == 0 && !left) {
                reason_set(err, cap, "its deflate stream is cut short");
                goto end;
            }
        }
    }
    if (total != e->size) reason_set(err, cap, "not the size its directory gives");
    else if (e->has_crc && crc != e->crc) reason_set(err, cap, "its CRC does not match");
    else ok = 1;
end:
    if (zinit) inflateEnd(&zs);
    free(in);
    free(out);
    s->end(s->ctx, entry, ok);
    return ok;
}

/* ---- 7z ---- */

/* The SDK's allocations, counted (a header before each block keeps its size). */
typedef struct ArcAlloc {
    ISzAlloc vt;
    uint64_t now, peak;
} ArcAlloc;

static void *aa_alloc(ISzAllocPtr p, size_t size) {
    ArcAlloc *a = (ArcAlloc *)(void *)p;
    uint64_t *h;
    if (!size) return 0;
    h = malloc(size + 16);
    if (!h) return 0;
    h[0] = size;
    a->now += size;
    if (a->now > a->peak) a->peak = a->now;
    return (uint8_t *)h + 16;
}

static void aa_free(ISzAllocPtr p, void *address) {
    ArcAlloc *a = (ArcAlloc *)(void *)p;
    uint64_t *h;
    if (!address) return;
    h = (uint64_t *)(void *)((uint8_t *)address - 16);
    a->now -= h[0];
    free(h);
}

static void aa_init(ArcAlloc *a) {
    a->vt.Alloc = aa_alloc;
    a->vt.Free = aa_free;
    a->now = a->peak = 0;
}

typedef struct ArcSeek {
    ISeekInStream vt;
    const ArcIo *io;
    uint64_t pos;
} ArcSeek;

static SRes as_read(ISeekInStreamPtr pp, void *buf, size_t *size) {
    ArcSeek *p = (ArcSeek *)(void *)pp;
    size_t n = *size;
    if (p->pos >= p->io->size) {
        *size = 0;
        return SZ_OK;
    }
    if (n > p->io->size - p->pos) n = (size_t)(p->io->size - p->pos);
    if (n && !p->io->pread(p->io->ctx, buf, n, p->pos)) {
        *size = 0;
        return SZ_ERROR_READ;
    }
    p->pos += n;
    *size = n;
    return SZ_OK;
}

static SRes as_seek(ISeekInStreamPtr pp, Int64 *pos, ESzSeek origin) {
    ArcSeek *p = (ArcSeek *)(void *)pp;
    int64_t base = origin == SZ_SEEK_SET ? 0 : origin == SZ_SEEK_CUR ? (int64_t)p->pos : (int64_t)p->io->size;
    if (base + *pos < 0) return SZ_ERROR_PARAM;
    p->pos = (uint64_t)(base + *pos);
    *pos = (Int64)p->pos;
    return SZ_OK;
}

typedef struct Sz {
    CSzArEx db;
    ArcAlloc main, temp;
    uint8_t *folder_ok;   /* per block: 1 a stream, 2 decoded in memory, 0 not read */
} Sz;

static int g_crc_ready;

#define M_COPY 0u
#define M_LZMA2 0x21u
#define M_LZMA 0x30101u
#define M_PPMD 0x30401u
#define M_AES 0x6F10701u

/* A block's coders: 1 when it is one LZMA, LZMA2 or copy coder over one packed stream (decoded as a stream), 2 when the
   SDK's block decoder knows its methods (decoded in memory), 0 otherwise (why says it). */
static int folder_kind(const CSzAr *ar, uint32_t f, CSzFolder *folder, const uint8_t **props, char *why, size_t cap) {
    CSzData sd;
    uint32_t c;
    sd.Data = ar->CodersData + ar->FoCodersOffsets[f];
    sd.Size = ar->FoCodersOffsets[f + 1] - ar->FoCodersOffsets[f];
    *props = sd.Data;
    if (SzGetNextFolderItem(folder, &sd) != SZ_OK) {
        snprintf(why, cap, "a block whose coders cannot be read");
        return 0;
    }
    for (c = 0; c < folder->NumCoders; c++) {
        uint32_t m = folder->Coders[c].MethodID;
        if (m == M_AES) {
            snprintf(why, cap, "an encrypted block");
            return 0;
        }
        if (m == M_PPMD) {
            snprintf(why, cap, "a PPMd block (only LZMA, LZMA2 and their filters are read)");
            return 0;
        }
    }
    if (folder->NumCoders == 1 && folder->NumPackStreams == 1) {
        uint32_t m = folder->Coders[0].MethodID;
        if (m == M_COPY || m == M_LZMA || m == M_LZMA2) return 1;
    }
    return 2;
}

static void filetime_of(const CNtfsFileTime *ft, ArcTime *t) {
    uint64_t v = ((uint64_t)ft->High << 32) | ft->Low, secs = v / 10000000u, days = secs / 86400u, rem = secs % 86400u;
    /* Days since 1601-01-01 to a civil date (H. Hinnant's days_from_civil, inverted). */
    int64_t z = (int64_t)days - 134774 + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = (int64_t)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1,
             m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) y++;
    if (y < 1 || y > 9999) return;
    t->year = (unsigned short)y;
    t->month = (unsigned short)m;
    t->day = (unsigned short)d;
    t->hour = (unsigned short)(rem / 3600u);
    t->minute = (unsigned short)(rem / 60u % 60u);
    t->second = (unsigned short)(rem % 60u);
}

static void look_init(CLookToRead2 *look, ArcSeek *seek, const ArcIo *io, uint8_t *buf, size_t n) {
    seek->vt.Read = as_read;
    seek->vt.Seek = as_seek;
    seek->io = io;
    seek->pos = 0;
    LookToRead2_CreateVTable(look, False);
    look->buf = buf;
    look->bufSize = n;
    look->realStream = &seek->vt;
    LookToRead2_INIT(look);
}

static int sz_list(ArcList *l, const ArcIo *io, char *err, size_t cap) {
    Sz *sz = calloc(1, sizeof(Sz));
    CLookToRead2 look;
    ArcSeek seek;
    uint8_t *buf = malloc(1u << 16);
    uint16_t *u16 = 0;
    size_t u16_cap = 0;
    uint32_t i, f;
    SRes r;
    Build b;
    char why[160];
    memset(&b, 0, sizeof(b));
    b.l = l;
    if (!sz || !buf) {
        free(sz);
        free(buf);
        reason_set(err, cap, "out of memory");
        return 0;
    }
    if (!g_crc_ready) {
        CrcGenerateTable();
        g_crc_ready = 1;
    }
    aa_init(&sz->main);
    aa_init(&sz->temp);
    look_init(&look, &seek, io, buf, 1u << 16);
    SzArEx_Init(&sz->db);
    r = SzArEx_Open(&sz->db, &look.vt, &sz->main.vt, &sz->temp.vt);
    free(buf);
    if (r != SZ_OK) {
        snprintf(why, sizeof(why), "its header cannot be read (%s)",
                 r == SZ_ERROR_UNSUPPORTED ? "a method or an encryption the port does not read"
                 : r == SZ_ERROR_MEM ? "out of memory"
                 : r == SZ_ERROR_CRC ? "a CRC error"
                 : "a damaged or cut archive");
        reason_set(err, cap, why);
        SzArEx_Free(&sz->db, &sz->main.vt);
        free(sz);
        return 0;
    }
    l->kind = ARC_7Z;
    l->sz = sz;
    l->folders = sz->db.db.NumFolders;
    sz->folder_ok = calloc(l->folders ? l->folders : 1, 1);
    for (f = 0; sz->folder_ok && f < l->folders; f++) {
        CSzFolder folder;
        const uint8_t *props;
        sz->folder_ok[f] = (uint8_t)folder_kind(&sz->db.db, f, &folder, &props, why, sizeof(why));
    }
    for (i = 0; i < sz->db.NumFiles; i++) {
        size_t len = SzArEx_GetFileNameUtf16(&sz->db, i, 0), j, rn = 0;
        char raw[1024], name[1024];
        int dir;
        ArcEntry *e;
        if (len > u16_cap) {
            uint16_t *nu = realloc(u16, len * sizeof(uint16_t));
            if (!nu) break;
            u16 = nu;
            u16_cap = len;
        }
        SzArEx_GetFileNameUtf16(&sz->db, i, u16);
        for (j = 0; j < len && u16[j]; j++) {
            unsigned c = u16[j];
            if (c >= 0xD800 && c < 0xDC00 && j + 1 < len && u16[j + 1] >= 0xDC00 && u16[j + 1] < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (u16[j + 1] - 0xDC00u);
                j++;
            }
            rn = utf8_put(c, raw, rn, sizeof(raw));
        }
        raw[rn] = 0;
        if (!clean_name(raw, name, sizeof(name), &dir)) {
            l->set_aside++;
            continue;
        }
        e = build_add(&b, name);
        if (!e) break;
        e->is_dir = (uint8_t)(SzArEx_IsDir(&sz->db, i) || dir);
        e->at = i;
        e->method = ARC_7Z_BLOCK;
        if (SzBitWithVals_Check(&sz->db.MTime, i)) filetime_of(&sz->db.MTime.Vals[i], &e->mtime);
        if (e->is_dir) continue;
        e->size = SzArEx_GetFileSize(&sz->db, i);
        e->folder = sz->db.FileToFolder[i];
        if (SzBitWithVals_Check(&sz->db.CRCs, i)) {
            e->crc = sz->db.CRCs.Vals[i];
            e->has_crc = 1;
        }
        if (e->folder != ARC_NO_FOLDER) {
            e->offset = sz->db.UnpackPositions[i] - sz->db.UnpackPositions[sz->db.FolderToFile[e->folder]];
            if (!sz->folder_ok || !sz->folder_ok[e->folder]) {
                CSzFolder folder;
                const uint8_t *props;
                folder_kind(&sz->db.db, e->folder, &folder, &props, why, sizeof(why));
                unreadable(l, e, why);
            }
        }
    }
    free(u16);
    build_end(&b);
    l->bytes += (size_t)sz->main.now + sizeof(Sz) + l->folders;
    return 1;
}

/* The bytes of a block's stream routed to its files in turn (their offsets in the stream), each one's CRC checked. */
typedef struct Router {
    const ArcList *l;
    const ArcSink *s;
    int *files;          /* entries of the block, in their order in the stream (their indexes' order) */
    int count, at;       /* the next file */
    uint64_t pos;        /* bytes of the stream so far */
    int open, take, wfail; /* the current file begun, its bytes wanted by the sink, a write of it failed */
    uint64_t left;
    uint32_t crc;
    int failed;
} Router;

static void route_close(Router *r, int ok) {
    const ArcEntry *e = &r->l->e[r->files[r->at]];
    if (r->take) r->s->end(r->s->ctx, r->files[r->at], ok && !r->wfail && (!e->has_crc || r->crc == e->crc));
    r->open = 0;
    r->at++;
}

/* Starts the files that begin at the stream's position (empty ones end at once). */
static void route_start(Router *r) {
    while (!r->open && r->at < r->count) {
        const ArcEntry *e = &r->l->e[r->files[r->at]];
        if (e->offset > r->pos) return;
        r->open = 1;
        r->left = e->size;
        r->wfail = 0;
        r->crc = (uint32_t)crc32(0L, Z_NULL, 0);
        r->take = r->s->begin(r->s->ctx, r->files[r->at]);
        if (!r->left) route_close(r, 1);
    }
}

static void route(Router *r, const uint8_t *p, size_t n) {
    while (n) {
        size_t k;
        route_start(r);
        if (!r->open) {
            /* Bytes no file holds (none in a well-formed block): skipped up to the next file. */
            uint64_t gap = r->at < r->count ? r->l->e[r->files[r->at]].offset - r->pos : n;
            k = gap < n ? (size_t)gap : n;
        } else {
            k = r->left < n ? (size_t)r->left : n;
            if (r->take && !r->wfail) {
                if (!r->s->write(r->s->ctx, p, k)) {
                    r->wfail = 1;
                    r->failed = 1;
                }
                r->crc = (uint32_t)crc32(r->crc, p, (uInt)k);
            }
            r->left -= k;
        }
        p += k;
        n -= k;
        r->pos += k;
        if (r->open && !r->left) route_close(r, 1);
    }
    route_start(r);
}

static uint32_t lzma2_dict(unsigned prop) {
    return prop >= 40 ? 0xFFFFFFFFu : (2u | (prop & 1u)) << (prop / 2 + 11);
}

/* The router of block f's bytes to its files (in their order in the stream), each fed to sink s. 0 out of memory. */
static int route_open(Router *r, const ArcList *l, const ArcSink *s, uint32_t f) {
    int i;
    memset(r, 0, sizeof(*r));
    r->l = l;
    r->s = s;
    r->files = malloc((size_t)(l->n ? l->n : 1) * sizeof(int));
    if (!r->files) return 0;
    for (i = 0; i < l->n; i++) {
        if (!l->e[i].is_dir && l->e[i].folder == f) r->files[r->count++] = i;
    }
    return 1;
}

/* Files the stream did not reach end, not whole. */
static void route_end_unreached(Router *r) {
    while (r->at < r->count) {
        if (r->open) route_close(r, 0);
        else r->at++;
    }
}

/* A 7z block being unpacked: its archive's list and reader, its block f and its coders, the router to its files, the
   decoding's allocations counted, its unpacked size, the bytes out so far, its packed stream's place and what is left of
   it, the buffers (a stream's packed and unpacked slices, a whole block), where to say what is wrong. */
typedef struct SzUnpack {
    const ArcList *l;
    const ArcIo *io;
    uint32_t f;
    CSzFolder folder;
    const uint8_t *props;
    Router r;
    ArcAlloc alloc;
    uint64_t unpack, total, pack_at, pack_left;
    uint8_t *in, *out, *whole;
    char *err;
    size_t cap;
} SzUnpack;

/* A block with filters or several coders: the SDK's block decoder, the whole block in memory (mem_cap bytes at most),
   then routed to its files. 1 when it came whole. */
static int sz_unpack_whole(SzUnpack *u, uint64_t mem_cap) {
    Sz *sz = u->l->sz;
    CLookToRead2 look;
    ArcSeek seek;
    uint8_t *buf;
    SRes res;
    char why[160];
    if (u->unpack > mem_cap || (size_t)u->unpack != u->unpack) {
        snprintf(why, sizeof(why), "a block of %llu MiB with filters, decoded only in memory (at most %llu MiB here)",
                 (unsigned long long)(u->unpack >> 20), (unsigned long long)(mem_cap >> 20));
        reason_set(u->err, u->cap, why);
        return 0;
    }
    u->whole = aa_alloc(&u->alloc.vt, u->unpack ? (size_t)u->unpack : 1);
    buf = aa_alloc(&u->alloc.vt, 1u << 16);
    if (!u->whole || !buf) {
        aa_free(&u->alloc.vt, buf);
        reason_set(u->err, u->cap, "out of memory for the block");
        return 0;
    }
    look_init(&look, &seek, u->io, buf, 1u << 16);
    res = SzAr_DecodeFolder(&sz->db.db, u->f, &look.vt, sz->db.dataPos, u->whole, (size_t)u->unpack, &u->alloc.vt);
    aa_free(&u->alloc.vt, buf);
    if (res != SZ_OK) {
        reason_set(u->err, u->cap,
                   res == SZ_ERROR_CRC ? "the block's CRC does not match" : "the block cannot be decoded");
        return 0;
    }
    route(&u->r, u->whole, (size_t)u->unpack);
    u->total = u->unpack;
    return 1;
}

/* A block's stream being decoded: its decoder (started: 0 a copy, 1 LZMA, 2 LZMA2), the packed slice's bytes in the
   buffer and those used, the block's CRC so far. */
typedef struct SzStream {
    CLzmaDec lz;
    CLzma2Dec lz2;
    int started;
    size_t have, off;
    uint32_t crc;
} SzStream;

/* The block's one coder started: a copy needs nothing; LZMA's and LZMA2's dictionary is the block's size when smaller.
   0 when it cannot start (what is wrong said). */
static int sz_decoder_start(SzUnpack *u, SzStream *st) {
    uint32_t method = u->folder.Coders[0].MethodID;
    const uint8_t *pr = u->props + u->folder.Coders[0].PropsOffset;
    unsigned psize = u->folder.Coders[0].PropsSize;
    st->started = 0;
    if (method == M_LZMA) {
        uint8_t p5[5];
        uint32_t dict;
        if (psize < 5) {
            reason_set(u->err, u->cap, "an LZMA block without its properties");
            return 0;
        }
        /* The dictionary the decoder holds: the block's size when smaller (nothing further back is ever read). */
        memcpy(p5, pr, 5);
        dict = read_le32(p5 + 1);
        if (dict > u->unpack) dict = (uint32_t)(u->unpack < 4096 ? 4096 : u->unpack);
        p5[1] = (uint8_t)dict;
        p5[2] = (uint8_t)(dict >> 8);
        p5[3] = (uint8_t)(dict >> 16);
        p5[4] = (uint8_t)(dict >> 24);
        LzmaDec_Construct(&st->lz);
        if (LzmaDec_Allocate(&st->lz, p5, 5, &u->alloc.vt) != SZ_OK) {
            reason_set(u->err, u->cap, "out of memory for the LZMA dictionary");
            return 0;
        }
        LzmaDec_Init(&st->lz);
        st->started = 1;
    } else if (method == M_LZMA2) {
        unsigned prop, want;
        if (psize < 1 || pr[0] > 40) {
            reason_set(u->err, u->cap, "an LZMA2 block without its properties");
            return 0;
        }
        prop = pr[0];
        want = prop;
        while (want > 0 && lzma2_dict(want - 1) >= (u->unpack < 4096 ? 4096 : u->unpack)) want--;
        Lzma2Dec_Construct(&st->lz2);
        if (Lzma2Dec_Allocate(&st->lz2, (Byte)want, &u->alloc.vt) != SZ_OK) {
            reason_set(u->err, u->cap, "out of memory for the LZMA2 dictionary");
            return 0;
        }
        Lzma2Dec_Init(&st->lz2);
        st->started = 2;
    }
    return 1;
}

/* One slice of the stream: the next packed bytes read once the last are used, decoded (or copied) into the unpacked
   slice, routed to the files. 0 when the stream stops (a read failed, damaged, cut short, ended before its size: what
   is wrong said). */
static int sz_stream_step(SzUnpack *u, SzStream *st) {
    SizeT outn, inn;
    ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
    SRes res = SZ_OK;
    if (st->off == st->have && u->pack_left) {
        size_t n = u->pack_left > SLICE ? SLICE : (size_t)u->pack_left;
        if (!u->io->pread(u->io->ctx, u->in, n, u->pack_at)) {
            reason_set(u->err, u->cap, "a read failed");
            return 0;
        }
        u->pack_at += n;
        u->pack_left -= n;
        st->have = n;
        st->off = 0;
    }
    outn = u->unpack - u->total < SLICE ? (SizeT)(u->unpack - u->total) : SLICE;
    inn = st->have - st->off;
    if (!st->started) {
        if (inn > outn) inn = outn;
        memcpy(u->out, u->in + st->off, inn);
        outn = inn;
    } else if (st->started == 1) {
        res = LzmaDec_DecodeToBuf(&st->lz, u->out, &outn, u->in + st->off, &inn, LZMA_FINISH_ANY, &status);
    } else {
        res = Lzma2Dec_DecodeToBuf(&st->lz2, u->out, &outn, u->in + st->off, &inn, LZMA_FINISH_ANY, &status);
    }
    st->off += inn;
    if (res != SZ_OK) {
        reason_set(u->err, u->cap, "the block's stream is damaged");
        return 0;
    }
    if (outn) {
        st->crc = (uint32_t)crc32(st->crc, u->out, (uInt)outn);
        route(&u->r, u->out, outn);
        u->total += outn;
    } else if (inn == 0 && st->off == st->have && !u->pack_left) {
        reason_set(u->err, u->cap, "the block's stream is cut short");
        return 0;
    } else if (inn == 0 && st->off < st->have) {
        reason_set(u->err, u->cap, "the block's stream ends before its size");
        return 0;
    }
    return 1;
}

/* A block of one LZMA, LZMA2 or copy coder over one packed stream: decoded as a stream, a slice at a time, each routed
   to its files as it comes, the block's CRC checked at its end. 1 when it came whole. */
static int sz_unpack_stream(SzUnpack *u) {
    Sz *sz = u->l->sz;
    SzStream st;
    int ok = 0;
    u->in = aa_alloc(&u->alloc.vt, SLICE);
    u->out = aa_alloc(&u->alloc.vt, SLICE);
    if (!u->in || !u->out) {
        reason_set(u->err, u->cap, "out of memory");
        return 0;
    }
    st.have = st.off = 0;
    st.crc = (uint32_t)crc32(0L, Z_NULL, 0);
    if (!sz_decoder_start(u, &st)) return 0;
    while (u->total < u->unpack) {
        if (!sz_stream_step(u, &st)) break;
    }
    if (st.started == 1) LzmaDec_Free(&st.lz, &u->alloc.vt);
    if (st.started == 2) Lzma2Dec_Free(&st.lz2, &u->alloc.vt);
    if (u->total == u->unpack) {
        if (SzBitWithVals_Check(&sz->db.db.FolderCRCs, u->f) && st.crc != sz->db.db.FolderCRCs.Vals[u->f])
            reason_set(u->err, u->cap, "the block's CRC does not match");
        else
            ok = 1;
    }
    return ok;
}

int arc_unpack_7z(const ArcList *l, const ArcIo *io, uint32_t f, const ArcSink *s, uint64_t mem_cap, uint64_t *mem, char *err,
                  size_t cap) {
    Sz *sz = l ? l->sz : 0;
    SzUnpack u;
    char why[160];
    uint32_t ps;
    int kind, ok;
    if (mem) *mem = 0;
    if (!sz || f >= l->folders) {
        reason_set(err, cap, "no such block");
        return 0;
    }
    memset(&u, 0, sizeof(u));
    u.l = l;
    u.io = io;
    u.f = f;
    u.err = err;
    u.cap = cap;
    kind = folder_kind(&sz->db.db, f, &u.folder, &u.props, why, sizeof(why));
    if (!kind) {
        reason_set(err, cap, why);
        return 0;
    }
    if (!route_open(&u.r, l, s, f)) {
        reason_set(err, cap, "out of memory");
        return 0;
    }
    aa_init(&u.alloc);
    u.unpack = SzAr_GetFolderUnpackSize(&sz->db.db, f);
    ps = sz->db.db.FoStartPackStreamIndex[f];
    u.pack_at = sz->db.dataPos + sz->db.db.PackPositions[ps];
    u.pack_left = sz->db.db.PackPositions[ps + 1] - sz->db.db.PackPositions[ps];
    ok = kind == 2 ? sz_unpack_whole(&u, mem_cap) : sz_unpack_stream(&u);
    route_end_unreached(&u.r);
    if (u.r.failed) ok = 0;
    aa_free(&u.alloc.vt, u.whole);
    aa_free(&u.alloc.vt, u.in);
    aa_free(&u.alloc.vt, u.out);
    if (mem) *mem = u.alloc.peak;
    free(u.r.files);
    return ok;
}

/* ---- the list's start and end ---- */

int arc_list(ArcList *l, const ArcIo *io, char *err, size_t cap) {
    uint8_t head[8];
    int kind;
    memset(l, 0, sizeof(*l));
    if (err && cap) err[0] = 0;
    if (io->size < 8 || !io->pread(io->ctx, head, sizeof(head), 0)) {
        reason_set(err, cap, "too short for an archive");
        return 0;
    }
    kind = arc_kind(head, sizeof(head));
    if (kind == ARC_ZIP) return zip_list(l, io, err, cap);
    if (kind == ARC_7Z) return sz_list(l, io, err, cap);
    l->kind = kind;
    reason_set(err, cap, kind == ARC_RAR ? "a RAR archive" : "neither a zip nor a 7z");
    return 0;
}

int arc_list_zip(ArcList *l, const ArcIo *io, char *err, size_t cap) {
    memset(l, 0, sizeof(*l));
    if (err && cap) err[0] = 0;
    return zip_list(l, io, err, cap);
}

void arc_list_drop_names(ArcList *l) {
    int i;
    for (i = 0; i < l->n; i++) l->e[i].name = 0;
    free(l->names);
    l->names = 0;
    for (i = 0; i < l->nover; i++) {
        free(l->over[i].note);
        l->over[i].note = 0;
    }
}

void arc_list_free(ArcList *l) {
    int i;
    if (l->sz) {
        Sz *sz = l->sz;
        SzArEx_Free(&sz->db, &sz->main.vt);
        free(sz->folder_ok);
        free(sz);
    }
    for (i = 0; i < l->nover; i++) free(l->over[i].note);
    free(l->over);
    free(l->e);
    free(l->names);
    memset(l, 0, sizeof(*l));
}

/* ---- where the content starts ---- */

static int word_is(const char *s, size_t n, const char *word) {
    size_t i;
    if (strlen(word) != n) return 0;
    for (i = 0; i < n; i++) {
        char a = s[i], b = word[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return 0;
    }
    return 1;
}

static int prefix_ieq(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z') x = (char)(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = (char)(y - 'a' + 'A');
        if (x != y) return 0;
    }
    return 1;
}

/* The shallowest folders (at most 3 deep) holding one of the words as a folder; returns their count. */
static int find_roots(const ArcList *l, const char *const *words, int nw, ArcMount *out, int cap, const char *to) {
    int best = 4, count = 0, i;
    for (i = 0; i < l->n; i++) {
        const char *name = l->e[i].name, *s = name;
        int depth = 0;
        while (*s && depth <= 3 && depth <= best) {
            const char *e = strchr(s, '/');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            int w, hit = 0;
            /* A folder: more of the name follows, or the entry is that folder. */
            if (e || l->e[i].is_dir) {
                for (w = 0; w < nw && !hit; w++) hit = word_is(s, n, words[w]);
            }
            if (hit) {
                size_t plen = (size_t)(s - name);
                int k, dup = 0;
                if (depth < best) {
                    best = depth;
                    count = 0;
                }
                for (k = 0; k < count && !dup; k++) dup = strlen(out[k].from) == plen && prefix_ieq(out[k].from, name, plen);
                if (!dup && count < cap && plen < sizeof(out[0].from)) {
                    memcpy(out[count].from, name, plen);
                    out[count].from[plen] = 0;
                    snprintf(out[count].to, sizeof(out[count].to), "%s", to);
                    count++;
                }
                break;
            }
            if (!e) break;
            s = e + 1;
            depth++;
        }
    }
    return count;
}

int arc_mounts(const ArcList *l, const char *stem, ArcMount *out, int cap) {
    static const char *const roots[] = {"GameData", "rFm", "UIData"};
    static const char *const data[] = {"Vehicles", "Locations"};
    int n, i, veh = 0, gdb = 0, one_top = 1;
    const char *top = 0;
    size_t top_n = 0;
    if (!l || cap <= 0) return 0;
    n = find_roots(l, roots, 3, out, cap, "");
    if (n) return n;
    n = find_roots(l, data, 2, out, cap, "GameData/");
    if (n) return n;
    for (i = 0; i < l->n; i++) {
        const char *name = l->e[i].name, *slash = strchr(name, '/');
        if (!l->e[i].is_dir) {
            if (ext_is(name, ".veh")) veh++;
            else if (ext_is(name, ".gdb")) gdb++;
        }
        if (!slash && !l->e[i].is_dir) one_top = 0;
        else {
            size_t k = slash ? (size_t)(slash - name) : strlen(name);
            if (!top) {
                top = name;
                top_n = k;
            } else if (k != top_n || !prefix_ieq(top, name, k)) {
                one_top = 0;
            }
        }
    }
    if (!veh && !gdb) return 0;
    out[0].from[0] = 0;
    if (one_top && top)
        snprintf(out[0].to, sizeof(out[0].to), "GameData/%s/", veh ? "Vehicles" : "Locations");
    else
        snprintf(out[0].to, sizeof(out[0].to), "GameData/%s/%s/", veh ? "Vehicles" : "Locations", stem && stem[0] ? stem : "mod");
    return 1;
}

int arc_map(const ArcMount *m, int n, const char *name, char *out, size_t cap) {
    int i;
    for (i = 0; i < n; i++) {
        size_t k = strlen(m[i].from);
        if (strlen(name) <= k || !prefix_ieq(m[i].from, name, k)) continue;
        if ((size_t)snprintf(out, cap, "%s%s", m[i].to, name + k) >= cap) return 0;
        return 1;
    }
    return 0;
}
