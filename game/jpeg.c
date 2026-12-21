/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* JPEG as the game reads it (ITU T.81): the game loads its pictures with D3DX9 (d3dx9_30.dll), whose decoder is IJG
   libjpeg 6b: sequential DCT (SOF0, SOF1) and progressive DCT (SOF2), Huffman, 8-bit samples; lossless (SOF3) and
   arithmetic coding (SOF9 to SOF15) refused, as D3DX refuses them (spec_petits_systemes 7.1). Every scan is decoded
   into the components' coefficients, then dequantized and turned into samples. */
#include "jpeg.h"
#include "byteorder.h"

#include <math.h>

typedef struct Huff {
    uint8_t vals[256];
    int mincode[17], maxcode[18], valptr[17];
    int ready;
} Huff;

typedef struct Comp {
    int id, h, v, tq, td, ta;
    int dc;
    int bw, bh;     /* blocks across and down in its plane */
    uint8_t *plane; /* bw*8 x bh*8 samples */
} Comp;

typedef struct Bits {
    const uint8_t *p, *end;
    uint32_t acc;
    int n;
} Bits;

static const uint8_t k_zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

static float g_cos[8][8]; /* g_cos[x][u] = C(u)/2 cos((2x+1)u pi/16) */
static int g_cos_made;    /* set once the table is whole (two threads may decode at once: the same values) */

static void cos_table(void) {
    int x, u;
    if (__atomic_load_n(&g_cos_made, __ATOMIC_ACQUIRE)) return;
    for (x = 0; x < 8; x++) {
        for (u = 0; u < 8; u++) {
            float c = u == 0 ? 0.70710678f : 1.0f;
            g_cos[x][u] = 0.5f * c * cosf((float)((2 * x + 1) * u) * 3.14159265f / 16.0f);
        }
    }
    __atomic_store_n(&g_cos_made, 1, __ATOMIC_RELEASE);
}

static void huff_build(Huff *h, const uint8_t *counts, const uint8_t *vals, int total) {
    int code = 0, k = 0, l;
    memcpy(h->vals, vals, (size_t)total);
    for (l = 1; l <= 16; l++) {
        h->valptr[l] = k;
        h->mincode[l] = code;
        code += counts[l - 1];
        k += counts[l - 1];
        h->maxcode[l] = counts[l - 1] ? code - 1 : -1;
        code <<= 1;
    }
    h->maxcode[17] = 0x7fffffff;
    h->ready = 1;
}

/* Entropy-coded bytes: FF 00 is a data FF; any other marker ends the data (zeros are fed past it). */
static int bit(Bits *b) {
    if (b->n == 0) {
        uint8_t c = 0;
        if (b->p < b->end) {
            c = *b->p;
            if (c == 0xFF) {
                if (b->p + 1 < b->end && b->p[1] == 0x00) {
                    b->p += 2;
                } else {
                    c = 0; /* a marker: stay on it */
                }
            } else {
                b->p++;
            }
        }
        b->acc = c;
        b->n = 8;
    }
    b->n--;
    return (int)((b->acc >> b->n) & 1u);
}

static int bits(Bits *b, int n) {
    int v = 0;
    /* A coefficient has 16 bits at most (a malformed table's larger size reads its first 16: found by tools/filefuzz,
       which overflowed the shift). */
    if (n > 16) n = 16;
    while (n-- > 0) v = (v << 1) | bit(b);
    return v;
}

static int decode(Bits *b, const Huff *h) {
    int code = 0, l;
    for (l = 1; l <= 16; l++) {
        code = (code << 1) | bit(b);
        if (h->maxcode[l] >= 0 && code <= h->maxcode[l]) return h->vals[h->valptr[l] + code - h->mincode[l]];
    }
    return -1;
}

static int extend(int v, int t) {
    if (t > 16) t = 16; /* (as bits() reads: a malformed size, found by tools/filefuzz) */
    return t && v < (1 << (t - 1)) ? v - (1 << t) + 1 : v;
}

/* A component's coefficients: bw x bh blocks of 64, in zigzag order. */
static int16_t *coef_at(const Comp *c, int16_t *all, int bx, int by) {
    return all + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64;
}

/* The scan being read (Ss, Se, Ah, Al of its header) and the run of empty blocks of a progressive AC scan. */
typedef struct Scan {
    int ss, se, ah, al, eobrun;
} Scan;

/* One block of a scan (T.81 F.2.2, G.1.2.1, G.1.2.2), in the order of the steps of libjpeg 6b's decoder. */
static int scan_block(Bits *b, Comp *c, const Huff *dc, const Huff *ac, Scan *sc, int16_t *blk, int progressive) {
    int k, r, s, t;
    if (!progressive || (sc->ss == 0 && sc->ah == 0)) {
        /* DC (and the whole block in a sequential scan): the difference from the component's last DC. */
        t = decode(b, dc);
        if (t < 0) return 0;
        c->dc += extend(bits(b, t), t);
        blk[0] = (int16_t)(c->dc * (1 << (progressive ? sc->al : 0)));
        if (progressive) return 1;
        for (k = 1; k < 64;) {
            int rs = decode(b, ac);
            if (rs < 0) return 0;
            r = rs >> 4;
            s = rs & 15;
            if (s == 0) {
                if (r != 15) break;
                k += 16;
                continue;
            }
            k += r;
            if (k > 63) break;
            blk[k] = (int16_t)extend(bits(b, s), s);
            k++;
        }
        return 1;
    }
    if (sc->ss == 0) {
        /* DC refinement: one more bit. */
        if (bit(b)) blk[0] = (int16_t)(blk[0] | (1 << sc->al));
        return 1;
    }
    if (sc->ah == 0) {
        /* AC first pass: a band of coefficients, or one more block of the run of empty ones. */
        if (sc->eobrun > 0) {
            sc->eobrun--;
            return 1;
        }
        for (k = sc->ss; k <= sc->se; k++) {
            int rs = decode(b, ac);
            if (rs < 0) return 0;
            r = rs >> 4;
            s = rs & 15;
            if (s) {
                k += r;
                if (k > 63) return 0;
                blk[k] = (int16_t)(extend(bits(b, s), s) * (1 << sc->al));
            } else if (r == 15) {
                k += 15;
            } else {
                sc->eobrun = (1 << r) - 1;
                if (r) sc->eobrun += bits(b, r);
                break;
            }
        }
        return 1;
    }
    {
        /* AC refinement: a correction bit for each coefficient already non-zero, new coefficients of +-(1 << Al). */
        int p1 = 1 << sc->al, m1 = -(1 << sc->al);
        k = sc->ss;
        if (sc->eobrun == 0) {
            for (; k <= sc->se; k++) {
                int rs = decode(b, ac);
                if (rs < 0) return 0;
                r = rs >> 4;
                s = rs & 15;
                if (s) {
                    s = bit(b) ? p1 : m1;
                } else if (r != 15) {
                    sc->eobrun = 1 << r;
                    if (r) sc->eobrun += bits(b, r);
                    break;
                }
                do {
                    int16_t *cf = &blk[k];
                    if (*cf != 0) {
                        if (bit(b) && (*cf & p1) == 0) *cf = (int16_t)(*cf + (*cf >= 0 ? p1 : m1));
                    } else if (--r < 0) {
                        break;
                    }
                    k++;
                } while (k <= sc->se);
                if (s && k <= 63) blk[k] = (int16_t)s;
            }
        }
        if (sc->eobrun > 0) {
            for (; k <= sc->se; k++) {
                int16_t *cf = &blk[k];
                if (*cf != 0 && bit(b) && (*cf & p1) == 0) *cf = (int16_t)(*cf + (*cf >= 0 ? p1 : m1));
            }
            sc->eobrun--;
        }
    }
    return 1;
}

/* Dequantization and inverse DCT of one block into the component's plane. */
static void block_out(Comp *c, const int16_t *blk, const uint16_t *q, int bx, int by) {
    float f[64], tmp[64];
    int k, x, y, u, v;
    memset(f, 0, sizeof(f));
    for (k = 0; k < 64; k++) f[k_zigzag[k]] = (float)(blk[k] * q[k]);
    for (v = 0; v < 8; v++) {
        for (x = 0; x < 8; x++) {
            float s = 0;
            for (u = 0; u < 8; u++) s += g_cos[x][u] * f[v * 8 + u];
            tmp[v * 8 + x] = s;
        }
    }
    for (y = 0; y < 8; y++) {
        uint8_t *row = c->plane + (size_t)(by * 8 + y) * (size_t)(c->bw * 8) + (size_t)bx * 8;
        for (x = 0; x < 8; x++) {
            float s = 128.0f;
            int pix;
            for (v = 0; v < 8; v++) s += g_cos[y][v] * tmp[v * 8 + x];
            pix = (int)(s + 0.5f);
            row[x] = (uint8_t)(pix < 0 ? 0 : pix > 255 ? 255 : pix);
        }
    }
}

/* The first marker at or after p that is neither a stuffed FF nor a restart: the end of a scan's data. */
static const uint8_t *scan_end(const uint8_t *p, const uint8_t *end) {
    while (p + 1 < end && !(p[0] == 0xFF && p[1] != 0x00 && p[1] != 0xFF && !(p[1] >= 0xD0 && p[1] <= 0xD7))) p++;
    return p;
}

/* One file's reading: its tables, its frame (size, components, sampling) and the coefficients of its scans. */
typedef struct JpegFile {
    uint16_t qt[4][64];
    Huff dc[4], ac[4];
    Comp comp[3];
    int16_t *coefs[3];
    int ncomp, width, height, hmax, vmax, mcux, mcuy, restart, progressive, scans;
} JpegFile;

/* DQT: quantization tables, 8 or 16 bits, in zigzag order. 0 when a table is refused. */
static int jpeg_quant_tables(JpegFile *file, const uint8_t *q, const uint8_t *qe) {
    while (q < qe) {
        int prec = q[0] >> 4, id = q[0] & 3, k;
        /* (A precision other than 8 or 16 bits is no table: refused, as libjpeg refuses it; a 16-bit value needs its
           two bytes inside the segment. Found by tools/filefuzz: a 16-bit table cut at the file's end was read past
           it.) */
        if (prec > 1) return 0;
        q++;
        for (k = 0; k < 64 && q + (prec ? 1 : 0) < qe; k++) {
            file->qt[id][k] = prec ? read_be16(q) : q[0];
            q += prec ? 2 : 1;
        }
    }
    return 1;
}

/* DHT: Huffman tables; a table that does not fit in the segment ends the segment's reading. */
static void jpeg_huffman_tables(JpegFile *file, const uint8_t *h, const uint8_t *he) {
    while (h + 17 <= he) {
        int cls = h[0] >> 4, id = h[0] & 3, total = 0, k;
        for (k = 0; k < 16; k++) total += h[1 + k];
        if (total > 256 || h + 17 + total > he) break;
        huff_build(cls ? &file->ac[id] : &file->dc[id], h + 1, h + 17, total);
        h += 17 + total;
    }
}

/* SOF0, SOF1, SOF2: the picture's size and components, whose coefficients are allocated here. 0 when refused. */
static int jpeg_frame(JpegFile *file, int marker, const uint8_t *f, int len) {
    int i;
    /* The frame's header within its segment: 6 bytes, then 3 for each component (found by tools/filefuzz). */
    if (len < 8 || file->ncomp || f[0] != 8 || len < 8 + 3 * f[5]) return 0;
    file->progressive = marker == 0xC2;
    file->height = read_be16(f + 1);
    file->width = read_be16(f + 3);
    file->ncomp = f[5];
    if ((file->ncomp != 1 && file->ncomp != 3) || !file->width || !file->height) return 0;
    for (i = 0; i < file->ncomp; i++) {
        Comp *c = &file->comp[i];
        c->id = f[6 + i * 3];
        c->h = f[7 + i * 3] >> 4;
        c->v = f[7 + i * 3] & 15;
        c->tq = f[8 + i * 3] & 3;
        if (c->h < 1 || c->h > 2 || c->v < 1 || c->v > 2) return 0;
        if (c->h > file->hmax) file->hmax = c->h;
        if (c->v > file->vmax) file->vmax = c->v;
    }
    if (file->ncomp == 1) file->hmax = file->vmax = file->comp[0].h = file->comp[0].v = 1;
    file->mcux = (file->width + 8 * file->hmax - 1) / (8 * file->hmax);
    file->mcuy = (file->height + 8 * file->vmax - 1) / (8 * file->vmax);
    for (i = 0; i < file->ncomp; i++) {
        Comp *c = &file->comp[i];
        c->bw = file->mcux * c->h;
        c->bh = file->mcuy * c->v;
        file->coefs[i] = calloc((size_t)c->bw * (size_t)c->bh * 64, sizeof(int16_t));
        if (!file->coefs[i]) return 0;
    }
    return 1;
}

/* SOS: one scan, its header in the segment at p and its entropy-coded data after it, decoded into the coefficients
   of its components. 0 when the scan is refused or its data are broken. */
static int jpeg_scan(JpegFile *file, const uint8_t *p, int len, const uint8_t *end) {
    const uint8_t *s = p + 4;
    Comp *comp = file->comp;
    int ns = s[0], who[3], mx, my, count = 0, nx, ny, i;
    Scan sc;
    Bits b;
    if (!file->ncomp || ns < 1 || ns > file->ncomp || len < 6 + 2 * ns) return 0;
    for (i = 0; i < ns; i++) {
        int k;
        who[i] = -1;
        for (k = 0; k < file->ncomp; k++) {
            if (comp[k].id == s[1 + i * 2]) {
                who[i] = k;
                comp[k].td = s[2 + i * 2] >> 4 & 3;
                comp[k].ta = s[2 + i * 2] & 3;
            }
        }
        if (who[i] < 0) return 0;
    }
    sc.ss = s[1 + ns * 2];
    sc.se = s[2 + ns * 2];
    sc.ah = s[3 + ns * 2] >> 4;
    sc.al = s[3 + ns * 2] & 15;
    sc.eobrun = 0;
    if (!file->progressive) {
        sc.ss = 0;
        sc.se = 63;
        sc.ah = sc.al = 0;
    } else if (sc.se > 63 || sc.ss > sc.se || (sc.ss > 0 && ns != 1) || (sc.ss == 0 && sc.se != 0) || sc.al > 13) {
        return 0;
    }
    for (i = 0; i < ns; i++) {
        const Comp *c = &comp[who[i]];
        if (sc.ss == 0 && sc.ah == 0 && !file->dc[c->td].ready) return 0;
        if ((!file->progressive || sc.ss > 0) && !file->ac[c->ta].ready) return 0;
        comp[who[i]].dc = 0;
    }
    memset(&b, 0, sizeof(b));
    b.p = p + 2 + len;
    b.end = end;
    /* An interleaved scan goes MCU by MCU; a scan of one component block by block over the component's own
       picture (T.81 A.2.2, A.2.3). */
    if (ns > 1) {
        nx = file->mcux;
        ny = file->mcuy;
    } else {
        const Comp *c = &comp[who[0]];
        nx = ((file->width * c->h + file->hmax - 1) / file->hmax + 7) / 8;
        ny = ((file->height * c->v + file->vmax - 1) / file->vmax + 7) / 8;
    }
    for (my = 0; my < ny; my++) {
        for (mx = 0; mx < nx; mx++) {
            int c, bx, by;
            if (file->restart && count > 0 && count % file->restart == 0) {
                /* RSTn: byte aligned, the predictions and the run of empty blocks start again. */
                b.n = 0;
                while (b.p + 1 < end && !(b.p[0] == 0xFF && b.p[1] >= 0xD0 && b.p[1] <= 0xD7)) b.p++;
                if (b.p + 1 < end) b.p += 2;
                for (c = 0; c < file->ncomp; c++) comp[c].dc = 0;
                sc.eobrun = 0;
            }
            for (c = 0; c < ns; c++) {
                Comp *cc = &comp[who[c]];
                const Huff *dc = &file->dc[cc->td], *ac = &file->ac[cc->ta];
                int hs = ns > 1 ? cc->h : 1, vs = ns > 1 ? cc->v : 1;
                for (by = 0; by < vs; by++) {
                    for (bx = 0; bx < hs; bx++) {
                        int16_t *blk = coef_at(cc, file->coefs[who[c]], mx * hs + bx, my * vs + by);
                        if (!scan_block(&b, cc, dc, ac, &sc, blk, file->progressive)) return 0;
                    }
                }
            }
            count++;
        }
    }
    return 1;
}

/* The file's segments, from after its SOI marker. 1 when the picture's data are read: a sequential file's scan, or
   a progressive file's scans up to its end; 0 when a segment is refused. */
static int jpeg_read(JpegFile *file, const uint8_t *p, const uint8_t *end) {
    while (p + 4 <= end) {
        int marker, len;
        if (p[0] != 0xFF) {
            p++;
            continue;
        }
        marker = p[1];
        if (marker == 0xFF) {
            p++;
            continue;
        }
        if (marker == 0xD9) break;
        if (marker >= 0xD0 && marker <= 0xD7) {
            p += 2;
            continue;
        }
        len = read_be16(p + 2);
        if (p + 2 + len > end || len < 2) break;
        if (marker == 0xDB) {
            if (!jpeg_quant_tables(file, p + 4, p + 2 + len)) return 0;
        } else if (marker == 0xC4) {
            jpeg_huffman_tables(file, p + 4, p + 2 + len);
        } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
            if (!jpeg_frame(file, marker, p + 4, len)) return 0;
        } else if (marker == 0xC3 || (marker >= 0xC5 && marker <= 0xCF && marker != 0xC8 && marker != 0xCC)) {
            return 0; /* lossless, hierarchical, arithmetic: refused, as D3DX's libjpeg 6b refuses them */
        } else if (marker == 0xDD) {
            if (len < 4) return 0;
            file->restart = read_be16(p + 4);
        } else if (marker == 0xDA) {
            if (!jpeg_scan(file, p, len, end)) return 0;
            file->scans++;
            /* A sequential file's single scan ends the reading; a progressive one goes on after the scan's data. */
            if (!file->progressive) return 1;
            p = scan_end(p + 2 + len, end);
            continue;
        }
        p += 2 + len;
    }
    return file->progressive && file->scans > 0;
}

/* Each component's coefficients dequantized and turned into its plane of samples. 0 when out of memory. */
static int jpeg_planes(JpegFile *file) {
    int c, bx, by;
    for (c = 0; c < file->ncomp; c++) {
        Comp *comp = &file->comp[c];
        comp->plane = calloc((size_t)comp->bw * 8 * (size_t)comp->bh * 8, 1);
        if (!comp->plane) return 0;
        for (by = 0; by < comp->bh; by++) {
            for (bx = 0; bx < comp->bw; bx++) {
                block_out(comp, coef_at(comp, file->coefs[c], bx, by), file->qt[comp->tq], bx, by);
            }
        }
    }
    return 1;
}

/* One sample of a component's plane for the picture's pixel (x, y), the plane scaled by its sampling. */
static uint8_t plane_sample(const JpegFile *file, const Comp *c, int x, int y) {
    return c->plane[(size_t)(y * c->v / file->vmax) * (size_t)(c->bw * 8) + (size_t)(x * c->h / file->hmax)];
}

/* The planes into the picture's RGBA pixels: YCbCr to RGB for three components, grey for one. 0 when out of
   memory. */
static int jpeg_rgba(const JpegFile *file, Image *out) {
    int x, y;
    out->width = file->width;
    out->height = file->height;
    out->rgba = malloc((size_t)file->width * (size_t)file->height * 4);
    if (!out->rgba) return 0;
    for (y = 0; y < file->height; y++) {
        for (x = 0; x < file->width; x++) {
            uint8_t *d = out->rgba + ((size_t)y * (size_t)file->width + (size_t)x) * 4;
            float Y = plane_sample(file, &file->comp[0], x, y);
            if (file->ncomp == 3) {
                float Cb = (float)plane_sample(file, &file->comp[1], x, y) - 128.0f;
                float Cr = (float)plane_sample(file, &file->comp[2], x, y) - 128.0f;
                float r = Y + 1.402f * Cr, g = Y - 0.344136f * Cb - 0.714136f * Cr, bl = Y + 1.772f * Cb;
                d[0] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r + 0.5f);
                d[1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g + 0.5f);
                d[2] = (uint8_t)(bl < 0 ? 0 : bl > 255 ? 255 : bl + 0.5f);
            } else {
                d[0] = d[1] = d[2] = (uint8_t)Y;
            }
            d[3] = 255;
        }
    }
    return 1;
}

int jpeg_decode(const uint8_t *data, size_t size, Image *out) {
    JpegFile file;
    int ok, i;
    memset(out, 0, sizeof(*out));
    memset(&file, 0, sizeof(file));
    file.hmax = file.vmax = 1;
    if (size < 4 || data[0] != 0xFF || data[1] != 0xD8) return 0;
    cos_table();
    ok = jpeg_read(&file, data + 2, data + size) && jpeg_planes(&file) && jpeg_rgba(&file, out);
    for (i = 0; i < 3; i++) {
        free(file.comp[i].plane);
        free(file.coefs[i]);
    }
    if (!ok) {
        free(out->rgba);
        memset(out, 0, sizeof(*out));
    }
    return ok;
}
