/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multibody solver's vector form (port; mbody.h, MbSys's vector fields; manual, "Vector form of the multibody
   solver"): the same values as the programs of mbody.c, each by the same chain of operations in the same order, laid
   out for the Vita's NEON (4 lanes, each doing the operations of one value):
   - J and M^-1 J by component, a body's slots side by side (SoA): M^-1 J four slots at a time;
   - A by columns, each body's pairs (row a >= row b) four rows a at a time: lin + ang in the lanes, added to A in body
     order as the pairs' list does (a value's two contributions, P and N side, come in body order and in one pass; a
     hinge pair's lin is +-0 there, and adding +-0 changes no value of A, never -0);
   - L D L^T right-looking: once column c is known (D_c, L = (L D) / D_c), its terms go at once to every later column,
     four rows at a time: each value still takes its terms in rising c, the order of the programs;
   - forward substitution likewise, column by column, on the exact rows (a lane past them could meet a -0); backward
     one row at a time as the programs (terms in rising j: x_j L_ji four at a time, then subtracted one by one);
   - reactions per body in slot order, six independent sums.
   Independent operations are written side by side (groups of one shape, four columns, two assembly segments), loads
   before stores: the Cortex-A9 issues NEON and VFP instructions in order, a result being ready some 5 to 10 cycles
   after its instruction.

   The layout (mb_vector_layout, at mb_build) decides whether a pattern fits; physics.c measures the three forms and
   keeps the fastest. */
#include <string.h>

#include "mbody_internal.h"

/* ---------- 4-lane helpers for the vector form ----------
   On the console the NEON unit: each lane does what the VFP does for one value (VMLA and VMLS round the product, then
   the sum, as the VFPv3's chained VMLA / VMLS and as the harness built with -ffp-contract=off), round to nearest; NEON
   flushes denormals to zero, which these magnitudes never meet (the harness can check it: mb_ftz). Elsewhere a plain C
   version, lane by lane, gives the same results. */
#if !defined(MB_DOUBLE) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#include <arm_neon.h>
typedef float32x4_t mbv;
typedef float32x2_t mbv2;
typedef float32x2_t mbs; /* a scalar operand, held in a NEON register (lane 0) */
#define S_LD(p) vld1_dup_f32(p)
#define S_DUP(x) vdup_n_f32(x)
#define V_LD(p) vld1q_f32(p)
#define V_ST(p, v) vst1q_f32((p), (v))
#define V_MULS(a, s) vmulq_lane_f32((a), (s), 0)
#define V_MLAS(c, a, s) vmlaq_lane_f32((c), (a), (s), 0)
#define V_MLSS(c, a, s) vmlsq_lane_f32((c), (a), (s), 0)
#define V_MUL(a, b) vmulq_f32((a), (b))
#define V_ADD(a, b) vaddq_f32((a), (b))
#define V_SUB(a, b) vsubq_f32((a), (b))
#define V_MLA(c, a, b) vmlaq_f32((c), (a), (b))
#define V_MLS(c, a, b) vmlsq_f32((c), (a), (b))
#define V_NEG(a) vnegq_f32(a)
#define V_DUPS(s) vcombine_f32((s), (s))
#define V_STL(p, v, l) vst1q_lane_f32((p), (v), l)
#define V_ZERO() vdupq_n_f32(0)
#define V2_LD(p) vld1_f32(p)
#define V2_ST(p, v) vst1_f32((p), (v))
#define V2_ST1(p, v) vst1_lane_f32((p), (v), 0)
#define V2_MLSS(c, a, s) vmls_lane_f32((c), (a), (s), 0)
int mb_ftz;
#else
#ifdef MB_OPCOUNT
unsigned long mb_opc[4]; /* harness: Q arithmetic, Q loads and stores, D arithmetic, D and lane loads and stores */
#define OPC(i) (mb_opc[i]++)
/* per part of mb_vector_solve (rows, assembly, factorisation, reactions), solves */
unsigned long mb_opcp[4][4], mb_opcn;
static void OPLAP(int part) {
    static unsigned long last[4];
    int i;
    for (i = 0; i < 4; i++) {
        mb_opcp[part][i] += mb_opc[i] - last[i];
        last[i] = mb_opc[i];
    }
    if (part == 3) mb_opcn++;
}
#else
#define OPC(i) ((void)0)
#endif
typedef struct { mbreal v[4]; } mbv;
typedef struct { mbreal v[2]; } mbv2;
typedef mbreal mbs;
#define S_LD(p) (*(p))
#define S_DUP(x) (x)
/* Harness: 1 makes the lanes flush denormal inputs and results to zero as NEON does (the sign kept). */
int mb_ftz;
static mbreal flush_denormal(mbreal x) {
    if (mb_ftz && x != 0 && x < (mbreal)1.17549435e-38f && x > -(mbreal)1.17549435e-38f) {
        return x < 0 ? -(mbreal)0 : (mbreal)0;
    }
    return x;
}
static mbv V_LD(const mbreal *p) {
    OPC(1);
    mbv r;
    memcpy(r.v, p, sizeof(r.v));
    return r;
}
static void V_ST(mbreal *p, mbv a) {
    OPC(1);
    memcpy(p, a.v, sizeof(a.v));
}
static mbv V_MULS(mbv a, mbreal s) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) a.v[k] = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(s));
    return a;
}
static mbv V_MLAS(mbv c, mbv a, mbreal s) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) {
        mbreal p = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(s));
        c.v[k] = flush_denormal(flush_denormal(c.v[k]) + p);
    }
    return c;
}
static mbv V_MLSS(mbv c, mbv a, mbreal s) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) {
        mbreal p = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(s));
        c.v[k] = flush_denormal(flush_denormal(c.v[k]) - p);
    }
    return c;
}
static mbv V_MUL(mbv a, mbv b) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) a.v[k] = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(b.v[k]));
    return a;
}
static mbv V_ADD(mbv a, mbv b) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) a.v[k] = flush_denormal(flush_denormal(a.v[k]) + flush_denormal(b.v[k]));
    return a;
}
static mbv V_SUB(mbv a, mbv b) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) a.v[k] = flush_denormal(flush_denormal(a.v[k]) - flush_denormal(b.v[k]));
    return a;
}
static mbv V_MLA(mbv c, mbv a, mbv b) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) {
        mbreal p = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(b.v[k]));
        c.v[k] = flush_denormal(flush_denormal(c.v[k]) + p);
    }
    return c;
}
static mbv V_MLS(mbv c, mbv a, mbv b) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) {
        mbreal p = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(b.v[k]));
        c.v[k] = flush_denormal(flush_denormal(c.v[k]) - p);
    }
    return c;
}
static mbv V_NEG(mbv a) {
    OPC(0);
    int k;
    for (k = 0; k < 4; k++) a.v[k] = -a.v[k];
    return a;
}
static mbv V_DUPS(mbs s) {
    mbv r;
    r.v[0] = r.v[1] = r.v[2] = r.v[3] = s;
    return r;
}
#define V_STL(p, a, l) (OPC(3), *(p) = (a).v[l])
static mbv V_ZERO(void) {
    mbv r;
    memset(&r, 0, sizeof(r));
    return r;
}
static mbv2 V2_LD(const mbreal *p) {
    OPC(3);
    mbv2 r;
    memcpy(r.v, p, sizeof(r.v));
    return r;
}
static void V2_ST(mbreal *p, mbv2 a) {
    OPC(3);
    memcpy(p, a.v, sizeof(a.v));
}
static void V2_ST1(mbreal *p, mbv2 a) {
    OPC(3);
    p[0] = a.v[0];
}
static mbv2 V2_MLSS(mbv2 c, mbv2 a, mbreal s) {
    OPC(2);
    int k;
    for (k = 0; k < 2; k++) {
        mbreal p = flush_denormal(flush_denormal(a.v[k]) * flush_denormal(s));
        c.v[k] = flush_denormal(flush_denormal(c.v[k]) - p);
    }
    return c;
}
#endif

#ifndef MB_OPCOUNT
#define OPLAP(part) ((void)0)
#endif

/* ---------- the layout (mb_build) ----------
   The vector form needs, in the pattern of L with its fill (coupled):
   - a trailing block of rows D..n-1 fully coupled together (the bars on the body);
   - before it, groups of rows (connected through L) each fully coupled within itself and with one run of consecutive
     rows of the trailing block, and with nothing else (a wheel and its carrier with their bars, an axle and its bars).
   The columns are taken group by group, each in its rows' order, then the trailing block: every value of L, D, y and x
   then meets the same terms in the same order as in the programs, since a value's terms all come from one group and the
   block. The rows are stored with at least 3 empty rows after each group, so that a 4-lane operation running past a
   segment of a column only meets cells that always hold +-0 (subtracting or adding +-0 changes nothing, the values
   never being -0: they start from +0 and a difference of two equal values is +0), or the padding at the bottom.
   The SoA cells of each body's slots: one run per run of consecutive stored rows, at least 3 zero cells after each. */

/* The trailing block's first row D: the last rows all coupled with each other. */
static int trailing_block_start(const MbSys *s, unsigned char (*coupled)[MB_ROWS]) {
    int n = s->n, D, j;
    for (D = n; D > 0; D--) {
        for (j = D; j < n && coupled[j][D - 1]; j++) continue;
        if (j < n) break;
    }
    return D;
}

/* Each row of [0, D) gets its group's first row in root: rows tied through L (a row and its columns, or two columns of
   one row). */
static void group_roots(const MbSys *s, unsigned char (*coupled)[MB_ROWS], int D, int *root) {
    int n = s->n, i, k;
    for (i = 0; i < D; i++) root[i] = i;
    for (i = 0; i < n; i++) {
        int f = i < D ? i : -1;
        for (k = 0; k < i && k < D; k++) {
            int x = f, y = k;
            if (!coupled[i][k]) continue;
            if (f < 0) {
                f = k;
                continue;
            }
            while (root[x] != x) x = root[x];
            while (root[y] != y) y = root[y];
            if (x != y) root[x > y ? x : y] = x < y ? x : y;
        }
    }
    for (i = 0; i < D; i++) {
        int x = i;
        while (root[x] != x) x = root[x];
        root[i] = x;
    }
}

/* The groups in the order of their first row: each one's columns, stored rows and descriptor (vgrp). Each must be fully
   coupled within, and every row of it coupled with each bar of one run of the trailing block. Returns the next free
   stored row, -1 when the pattern does not fit. */
static int layout_groups(MbSys *s, unsigned char (*coupled)[MB_ROWS], int D, const int *root) {
    int n = s->n, i, j, k, e = 0, st = 0, ord[MB_ROWS];
    s->ngrp = 0;
    for (i = 0; i < D; i++) {
        unsigned char *G;
        int p = 0, b0 = -1, q = 0;
        if (root[i] != i) continue;
        if (s->ngrp >= MB_ROWS) return -1;
        G = s->vgrp[s->ngrp];
        G[0] = (unsigned char)e;
        G[2] = (unsigned char)st;
        for (k = i; k < D; k++) {
            if (root[k] != i) continue;
            ord[e] = k;
            s->vcol[k] = (unsigned char)e;
            s->vst[e] = (unsigned char)st;
            e++;
            st++;
            p++;
        }
        /* fully coupled within, and the bars: one run, each bar coupled to every row of the group */
        for (k = G[0]; k < e; k++) {
            for (j = G[0]; j < k; j++) {
                if (!coupled[ord[k]][ord[j]]) return -1;
            }
        }
        for (j = D; j < n; j++) {
            int any = 0, all = 1;
            for (k = G[0]; k < e; k++) {
                if (coupled[j][ord[k]]) any = 1;
                else all = 0;
            }
            if (!any) continue;
            if (!all) return -1;
            if (b0 < 0) b0 = j;
            else if (j != b0 + q) return -1;
            q++;
        }
        G[1] = (unsigned char)p;
        G[3] = (unsigned char)(b0 < 0 ? D : b0);
        G[4] = (unsigned char)q;
        s->ngrp++;
        st = (st + 6) & ~3; /* at least 3 empty rows */
    }
    if (e != D) return -1;
    return st;
}

/* The trailing block's stored rows from st, 8 rows at least after the top (its columns' lanes run up to 7 rows above
   their diagonal), the stored rows per column and each group's first stored bar row. 0 when they do not fit. */
static int layout_trailing_block(MbSys *s, int D, int st) {
    int n = s->n, i, g, ld;
    if (st < 8) st = 8;
    s->vds = st;
    for (i = D; i < n; i++) {
        s->vcol[i] = (unsigned char)i;
        s->vst[i] = (unsigned char)st++;
    }
    s->vnst = st + 8;
    ld = s->vld = (s->vnst + 3) & ~3;
    if (ld > 2 * MB_VMAX + 8 || n * ld + 4 > MB_VCELLS) return 0;
    for (g = 0; g < s->ngrp; g++) s->vgrp[g][5] = s->vst[s->vgrp[g][3] < n ? s->vgrp[g][3] : 0];
    return 1;
}

/* Batches of groups of one shape (rows, bars), 4, 2 or 1 at a time. */
static void layout_batches(MbSys *s) {
    unsigned char used[MB_ROWS];
    int g;
    memset(used, 0, sizeof(used));
    s->nbat = 0;
    for (g = 0; g < s->ngrp; g++) {
        unsigned char *B = s->vbat[s->nbat];
        int m = 0, h;
        if (used[g]) continue;
        for (h = g; h < s->ngrp && m < 4; h++) {
            if (used[h] || s->vgrp[h][1] != s->vgrp[g][1] || s->vgrp[h][4] != s->vgrp[g][4]) continue;
            B[1 + m++] = (unsigned char)h;
        }
        if (m == 3) m = 2;
        for (h = 0; h < 4; h++) {
            if (h < m) used[B[1 + h]] = 1;
            else B[1 + h] = B[1];
        }
        B[0] = (unsigned char)m;
        s->nbat++;
    }
}

/* Each body's slots, in slot order (their columns then rise too), runs of consecutive stored rows in the SoA. 0 when
   they do not fit. */
static int layout_body_slots(MbSys *s) {
    int n = s->n, b, i, cur;
    cur = 0;
    s->vbs0[0] = 0;
    for (b = 0; b < s->nb; b++) {
        int m = s->vbs0[b], last = -2;
        cur = (cur + 3) & ~3;
        s->vbsoa[b][0] = (unsigned short)cur;
        for (i = 0; i < 2 * n; i++) {
            int r;
            if (s->slot_body[i] != b) continue;
            r = s->vst[s->vcol[i >> 1]];
            if (m > s->vbs0[b] && s->vcol[i >> 1] <= s->vcol[s->vbs[m - 1] >> 1]) return 0;
            if (r != last + 1) cur = (cur + 6) & ~3; /* a new run: 3 zero cells at least after the last one */
            if (m == s->vbs0[b]) cur = s->vbsoa[b][0];
            if (cur >= MB_VSOA - 8) return 0;
            s->vsoa[i] = (unsigned short)cur++;
            s->vbs[m++] = (unsigned char)i;
            last = r;
        }
        s->vbs0[b + 1] = (unsigned short)m;
        cur = (cur + 6) & ~3;
        s->vbsoa[b][1] = (unsigned short)cur;
        if (cur > MB_VSOA - 8) return 0;
    }
    return 1;
}

/* The assembly segments: for each body, each slot b (column), each run from b's row on (rows a >= b); their cells
   marked. A segment goes with the next when both are one body's and their cells (lanes past the end included) are
   apart. 0 when they do not fit. */
static int layout_assembly_segments(MbSys *s, unsigned char *mark) {
    const int ld = s->vld;
    int nseg = 0, b, i;
    memset(mark, 0, MB_VCELLS);
    for (b = 0; b < s->nb; b++) {
        int m0 = s->vbs0[b], m1 = s->vbs0[b + 1], x, y;
        for (x = m0; x < m1; x++) {
            int sb = s->vbs[x], cb = s->vcol[sb >> 1];
            y = x;
            while (y < m1) {
                int a0 = y, len, dst, z;
                /* the run holding y, from y */
                while (y + 1 < m1 && s->vst[s->vcol[s->vbs[y + 1] >> 1]] == s->vst[s->vcol[s->vbs[y] >> 1]] + 1) y++;
                len = y - a0 + 1;
                y++;
                if (nseg >= MB_VSEG) return 0;
                dst = cb * ld + s->vst[s->vcol[s->vbs[a0] >> 1]];
                s->vseg[nseg][0] = s->vsoa[sb];
                s->vseg[nseg][1] = s->vsoa[s->vbs[a0]];
                s->vseg[nseg][2] = (unsigned short)dst;
                s->vseg[nseg][3] = (unsigned short)((len + 3) / 4);
                s->vseg[nseg][4] = (unsigned short)b;
                for (z = 0; z < 4 * ((len + 3) / 4); z++) mark[dst + z] = 1;
                if ((dst % ld) + 4 * ((len + 3) / 4) > ld) return 0;
                nseg++;
            }
        }
    }
    s->nseg = nseg;
    for (i = 0; i + 1 < nseg; i++) {
        const unsigned short *a = s->vseg[i], *c = s->vseg[i + 1];
        if (a[4] == c[4] && (a[2] + 4 * a[3] <= c[2] || c[2] + 4 * c[3] <= a[2])) s->vseg[i][4] |= 0x100;
    }
    return 1;
}

/* The cells the factorisation writes (rows_off writes only cells of the pattern): the groups' columns and their bars,
   the trailing block's columns from 8 rows above the diagonal (lanes of trailing_columns and of L) to the padding. */
static void mark_factorisation_cells(const MbSys *s, unsigned char *mark) {
    const int ld = s->vld, n = s->n, D = s->vD;
    int g, e;
    for (g = 0; g < s->ngrp; g++) {
        const unsigned char *G = s->vgrp[g];
        int t, u, r;
        for (t = 0; t < G[1]; t++) {
            int c = G[0] + t;
            for (u = t + 1; u < G[1]; u++) {
                for (r = G[2] + u; r < G[2] + G[1]; r += 4) memset(mark + (c + u - t) * ld + r, 1, 4);
                for (r = G[5]; r < G[5] + G[4]; r += 4) memset(mark + (c + u - t) * ld + r, 1, 4);
            }
            for (u = 0; u < G[4]; u++) {
                for (r = G[5] + u; r < G[5] + G[4]; r += 4) memset(mark + (G[3] + u) * ld + r, 1, 4);
            }
        }
    }
    for (e = D; e < n; e++) {
        int r0 = s->vst[e] - 8, r1 = s->vds + n - D + 8;
        if (r0 < 0) r0 = 0;
        if (r1 > ld) r1 = ld;
        memset(mark + e * ld + r0, 1, (size_t)(r1 - r0));
    }
}

/* Every column's cells to clear before the assembly: at most two runs, the diagonal among them. 0 otherwise. */
static int layout_columns_to_clear(MbSys *s, const unsigned char *mark) {
    const int ld = s->vld, n = s->n;
    int e;
    for (e = 0; e < n; e++) {
        const unsigned char *col = mark + e * ld;
        int r = 0, runs = 0;
        s->vz[e][0] = s->vz[e][1] = 0;
        s->vbz[e][0] = s->vbz[e][1] = 0;
        while (r < ld) {
            int r0;
            if (!col[r]) {
                r++;
                continue;
            }
            for (r0 = r; r < ld && col[r]; r++) continue;
            if (runs == 0) {
                s->vz[e][0] = (unsigned short)(e * ld + r0);
                s->vz[e][1] = (unsigned short)(r - r0);
            } else if (runs == 1) {
                s->vbz[e][0] = (unsigned char)r0;
                s->vbz[e][1] = (unsigned char)(r - r0);
            } else {
                return 0;
            }
            runs++;
        }
        if (!col[s->vst[e]]) return 0; /* the diagonal */
    }
    return 1;
}

/* The rows' points: bars in row order (P side, then N side from vpn), then balls (P side, then N side). 0 when they do
   not fit. */
static int layout_points(MbSys *s) {
    const int n = s->n;
    int nbar = 0, nball = 0, np, x, r, ci;
    for (r = 0; r < n; r++) {
        ci = s->row_con[r];
        if (s->c[ci].type == MB_BAR) s->vbar[nbar++] = (unsigned char)ci;
    }
    for (ci = 0; ci < s->nc; ci++) {
        if (s->c[ci].type == MB_BALL) s->vball[nball++] = (unsigned char)ci;
    }
    s->nbar = nbar;
    s->nball = nball;
    s->vpn = (nbar + 3) & ~3;
    s->vpb = (s->vpn + nbar + 3) & ~3;
    np = s->vpb + 2 * nball;
    if (np + 8 > MB_VPT) return 0;
    memset(s->vpcon, 255, sizeof(s->vpcon));
    for (x = 0; x < nbar; x++) {
        s->vpcon[x][0] = s->vpcon[s->vpn + x][0] = s->vbar[x];
        s->vpcon[x][1] = 0;
        s->vpcon[s->vpn + x][1] = 1;
    }
    for (x = 0; x < nball; x++) {
        s->vpcon[s->vpb + x][0] = s->vpcon[s->vpb + nball + x][0] = s->vball[x];
        s->vpcon[s->vpb + x][1] = 0;
        s->vpcon[s->vpb + nball + x][1] = 1;
    }
    s->npt = np;
    return 1;
}

/* The points' runs of one body, in the points' order. */
static void layout_point_runs(MbSys *s) {
    const int np = s->npt;
    int x, y;
    s->nprun = 0;
    for (x = 0; x < np;) {
        int body;
        if (s->vpcon[x][0] == 255) {
            x++;
            continue;
        }
        body = s->vpcon[x][1] ? s->c[s->vpcon[x][0]].n : s->c[s->vpcon[x][0]].p;
        for (y = x; y + 1 < np && s->vpcon[y + 1][0] != 255; y++) {
            const MbCon *c = &s->c[s->vpcon[y + 1][0]];
            if ((s->vpcon[y + 1][1] ? c->n : c->p) != body) break;
        }
        s->vprun[s->nprun][0] = (unsigned char)body;
        s->vprun[s->nprun][1] = (unsigned char)x;
        s->vprun[s->nprun][2] = (unsigned char)(y - x + 1);
        s->nprun++;
        x = y + 1;
    }
}

/* For each quad of bars: whether J's P cells, its N cells and the rows are consecutive (stored four at once). */
static void layout_bar_quads(MbSys *s) {
    const int nbar = s->nbar;
    int x;
    for (x = 0; x < nbar; x += 4) {
        int fl = 7, l;
        if (x + 4 > nbar) fl = 0;
        for (l = 1; l < 4 && fl; l++) {
            const int r0 = s->c[s->vbar[x]].row, rl = s->c[s->vbar[x + l]].row;
            if (s->vsoa[2 * rl] != s->vsoa[2 * r0] + l) fl &= ~1;
            if (s->vsoa[2 * rl + 1] != s->vsoa[2 * r0 + 1] + l) fl &= ~2;
            if (rl != r0 + l) fl &= ~4;
        }
        s->vbq[x / 4] = (unsigned char)fl;
    }
}

void mb_vector_layout(MbSys *s, unsigned char (*coupled)[MB_ROWS]) {
    static unsigned char mark[MB_VCELLS];
    int root[MB_ROWS], D, st;
    s->vec = 0;
    s->vform = 0;
    if (s->n <= 0 || s->n > MB_VMAX) return;
    D = trailing_block_start(s, coupled);
    s->vD = D;
    group_roots(s, coupled, D, root);
    st = layout_groups(s, coupled, D, root);
    if (st < 0 || !layout_trailing_block(s, D, st)) return;
    layout_batches(s);
    if (!layout_body_slots(s) || !layout_assembly_segments(s, mark)) return;
    mark_factorisation_cells(s, mark);
    if (!layout_columns_to_clear(s, mark) || !layout_points(s)) return;
    layout_point_runs(s);
    layout_bar_quads(s);
    memset(s->vpc, 0, sizeof(s->vpc));
    memset(s->vbl, 0, sizeof(s->vbl));
    memset(s->vm, 0, sizeof(s->vm));
    memset(s->vl, 0, sizeof(s->vl));
    memset(s->vy, 0, sizeof(s->vy));
    memset(s->vj, 0, sizeof(s->vj));
    memset(s->vk, 0, sizeof(s->vk));
    s->vec = 1;
}

/* ---------- L D L^T and the substitutions ---------- */
/* The groups' part of L D L^T, K groups of one shape side by side (their operations are independent: the in-order NEON
   overlaps them). Column t of a group: L of the column (its rows below in the group, its bars), then its terms on the
   group's later columns and on its bars' block; the inverse of the next column's D is taken as soon as its last term is
   in. Lanes past a segment meet the gap after the group or another group's bars, cells always +-0
   (mb_vector_layout). */
MB_INLINE void groups_factor(MbSys *s, const unsigned char *const *G, const int K) {
    const int ld = s->vld, p = G[0][1], q = G[0][4];
    mbreal *const M = s->vm, *const L = s->vl;
    /* per group: column t's group rows and bars in M and L, bar columns */
    mbreal *gp[4], *gb[4], *lp[4], *lb[4], *bc[4];
    mbreal *idp[4];
    int t, u, r, k;
    /* the descriptors read once (a char may alias the cells written below) */
    for (k = 0; k < K; k++) {
        gp[k] = M + G[k][0] * ld + G[k][2];
        gb[k] = M + G[k][0] * ld + G[k][5];
        lp[k] = L + G[k][0] * ld + G[k][2];
        lb[k] = L + G[k][0] * ld + G[k][5];
        bc[k] = M + G[k][3] * ld + G[k][5];
        idp[k] = s->vid + G[k][0];
        idp[k][0] = 1 / gp[k][0];
    }
    for (t = 0; t < p; t++) {
        mbs inv[4], sc[4];
        for (k = 0; k < K; k++) inv[k] = S_LD(idp[k] + t);
        /* L of column t: the group's rows below, its bars */
        for (r = t + 1; r < p; r += 4) {
            mbv x[4];
            for (k = 0; k < K; k++) x[k] = V_LD(gp[k] + r);
            for (k = 0; k < K; k++) V_ST(lp[k] + r, V_MULS(x[k], inv[k]));
        }
        for (r = 0; r < q; r += 4) {
            mbv x[4];
            for (k = 0; k < K; k++) x[k] = V_LD(gb[k] + r);
            for (k = 0; k < K; k++) V_ST(lb[k] + r, V_MULS(x[k], inv[k]));
        }
        /* its terms on the group's later columns u (their rows from u, their bars) */
        for (u = t + 1; u < p; u++) {
            const int du = (u - t) * ld;
            for (k = 0; k < K; k++) sc[k] = S_LD(gp[k] + u);
            for (r = u; r < p; r += 4) {
                mbv x[4], l[4];
                for (k = 0; k < K; k++) {
                    x[k] = V_LD(gp[k] + du + r);
                    l[k] = V_LD(lp[k] + r);
                }
                for (k = 0; k < K; k++) V_ST(gp[k] + du + r, V_MLSS(x[k], l[k], sc[k]));
            }
            for (r = 0; r < q; r += 4) {
                mbv x[4], l[4];
                for (k = 0; k < K; k++) {
                    x[k] = V_LD(gb[k] + du + r);
                    l[k] = V_LD(lb[k] + r);
                }
                for (k = 0; k < K; k++) V_ST(gb[k] + du + r, V_MLSS(x[k], l[k], sc[k]));
            }
            if (u == t + 1) {
                for (k = 0; k < K; k++) idp[k][u] = 1 / gp[k][du + u]; /* the next column's D is final */
            }
        }
        /* its terms on the bars' block (the group's bars, columns of the trailing block) */
        for (u = 0; u < q; u++) {
            for (k = 0; k < K; k++) sc[k] = S_LD(gb[k] + u);
            for (r = u; r < q; r += 4) {
                mbv x[4], l[4];
                for (k = 0; k < K; k++) {
                    x[k] = V_LD(bc[k] + u * ld + r);
                    l[k] = V_LD(lb[k] + r);
                }
                for (k = 0; k < K; k++) V_ST(bc[k] + u * ld + r, V_MLSS(x[k], l[k], sc[k]));
            }
        }
        for (k = 0; k < K; k++) {
            gp[k] += ld;
            gb[k] += ld;
            lp[k] += ld;
            lb[k] += ld;
        }
    }
}

/* Column c's terms on K later columns u.. of the trailing block at once: their rows down to the block's end, in groups
   of 4 aligned on that end, so that column c's L is loaded once for the K. Lanes above a column's diagonal write its
   upper cells, never read (cleared at each solve). */
MB_INLINE void trailing_columns(MbSys *s, const mbreal *lc, const mbreal *mc, int u, const int K) {
    const int ld = s->vld, E = s->vds + s->n - s->vD, ng = (E - s->vst[u] + 3) / 4;
    mbreal *M = s->vm, *mi[4];
    mbs sc[4];
    int g, k;
    for (k = 0; k < K; k++) {
        sc[k] = S_LD(mc + s->vst[u + k]);
        mi[k] = M + (u + k) * ld;
    }
    for (g = 1; g <= ng; g++) {
        const int r = E - 4 * g;
        const mbv l = V_LD(lc + r);
        mbv x[4];
        for (k = 0; k < K; k++) x[k] = V_LD(mi[k] + r);
        for (k = 0; k < K; k++) V_ST(mi[k] + r, V_MLSS(x[k], l, sc[k]));
    }
}

/* L D L^T (see mb_vector_solve): the groups in batches of one shape, then the trailing block column by column. */
static void vector_factor(MbSys *s) {
    const int ld = s->vld, n = s->n, D = s->vD, E = s->vds + n - D;
    mbreal *M = s->vm, *L = s->vl, *id = s->vid;
    int i, c;
    for (i = 0; i < s->nbat; i++) {
        const unsigned char *b = s->vbat[i];
        const unsigned char *G[4] = {s->vgrp[b[1]], s->vgrp[b[2]], s->vgrp[b[3]], s->vgrp[b[4]]};
        if (b[0] == 4) groups_factor(s, G, 4);
        else if (b[0] == 2) groups_factor(s, G, 2);
        else groups_factor(s, G, 1);
    }
    if (D >= n) return;
    id[D] = 1 / M[D * ld + s->vst[D]];
    for (c = D; c < n; c++) {
        const mbreal *mc = M + c * ld;
        mbreal *lc = L + c * ld;
        const mbs inv = S_LD(id + c);
        int g, u, ng = (E - s->vst[c] + 2) / 4;
        for (g = 1; g + 1 <= ng; g += 2) {
            const int r = E - 4 * g;
            const mbv a = V_LD(mc + r), b = V_LD(mc + r - 4);
            V_ST(lc + r, V_MULS(a, inv));
            V_ST(lc + r - 4, V_MULS(b, inv));
        }
        if (g == ng) V_ST(lc + E - 4 * g, V_MULS(V_LD(mc + E - 4 * g), inv));
        for (u = c + 1; u + 4 <= n; u += 4) {
            trailing_columns(s, lc, mc, u, 4);
            if (u == c + 1) id[u] = 1 / M[u * ld + s->vst[u]]; /* the next column's D is final */
        }
        if (u + 2 <= n) {
            trailing_columns(s, lc, mc, u, 2);
            if (u == c + 1) id[u] = 1 / M[u * ld + s->vst[u]];
            u += 2;
        }
        if (u < n) {
            trailing_columns(s, lc, mc, u, 1);
            if (u == c + 1) id[u] = 1 / M[u * ld + s->vst[u]];
        }
    }
}

/* y[0..len) -= a[0..len) * s for K row segments of one length side by side, the exact rows only. */
MB_INLINE void subtract_segments(mbreal *const *y, const mbreal *const *a, int len, const mbs *sc, const int K) {
    int r = 0, k;
    for (; r + 4 <= len; r += 4) {
        mbv x[4], l[4];
        for (k = 0; k < K; k++) {
            x[k] = V_LD(y[k] + r);
            l[k] = V_LD(a[k] + r);
        }
        for (k = 0; k < K; k++) V_ST(y[k] + r, V_MLSS(x[k], l[k], sc[k]));
    }
    if (r + 2 <= len) {
        mbv2 x[4], l[4];
        for (k = 0; k < K; k++) {
            x[k] = V2_LD(y[k] + r);
            l[k] = V2_LD(a[k] + r);
        }
        for (k = 0; k < K; k++) V2_ST(y[k] + r, V2_MLSS(x[k], l[k], sc[k]));
        r += 2;
    }
    if (r < len) {
        mbv2 x[4], l[4];
        for (k = 0; k < K; k++) {
            x[k] = V2_LD(y[k] + r);
            l[k] = V2_LD(a[k] + r);
        }
        for (k = 0; k < K; k++) V2_ST1(y[k] + r, V2_MLSS(x[k], l[k], sc[k]));
    }
}

/* Forward substitution in K groups of one shape: column t's terms on the group's later rows and on its bars. */
MB_INLINE void groups_forward(MbSys *s, const unsigned char *const *G, const int K) {
    const int ld = s->vld, p = G[0][1], q = G[0][4];
    mbreal *y[4];
    const mbreal *a[4];
    mbs sc[4];
    int t, k;
    for (t = 0; t < p; t++) {
        for (k = 0; k < K; k++) {
            sc[k] = S_LD(s->vy + G[k][2] + t);
            y[k] = s->vy + G[k][2] + t + 1;
            a[k] = s->vl + (G[k][0] + t) * ld + G[k][2] + t + 1;
        }
        subtract_segments(y, a, p - t - 1, sc, K);
        for (k = 0; k < K; k++) {
            y[k] = s->vy + G[k][5];
            a[k] = s->vl + (G[k][0] + t) * ld + G[k][5];
        }
        subtract_segments(y, a, q, sc, K);
    }
}

/* Backward substitution in K groups of one shape, from the last row: x_t = y_t - sum over the later rows j, rising (the
   group's, then its bars), of L_jt x_j; the products four at a time, then subtracted one by one, the K side by side. */
MB_INLINE void groups_backward(MbSys *s, const unsigned char *const *G, const int K) {
    const int ld = s->vld, p = G[0][1], q = G[0][4];
    mbreal pr[4][2 * MB_VMAX + 8] __attribute__((aligned(16)));
    int t, k, j;
    for (t = p - 1; t >= 0; t--) {
        const int len = p - t - 1;
        mbreal v[4];
        for (k = 0; k < K; k++) {
            const mbreal *lc = s->vl + (G[k][0] + t) * ld, *y = s->vy;
            for (j = 0; j < len; j += 4) {
                V_ST(pr[k] + j, V_MUL(V_LD(lc + G[k][2] + t + 1 + j), V_LD(y + G[k][2] + t + 1 + j)));
            }
            for (j = 0; j < q; j += 4) V_ST(pr[k] + len + j, V_MUL(V_LD(lc + G[k][5] + j), V_LD(y + G[k][5] + j)));
            v[k] = y[G[k][2] + t];
        }
        for (j = 0; j < len + q; j++) {
            for (k = 0; k < K; k++) v[k] -= pr[k][j];
        }
        for (k = 0; k < K; k++) s->vy[G[k][2] + t] = v[k];
    }
}

/* The substitutions (see mb_vector_solve) on y by stored rows. */
static void vector_substitutions(MbSys *s) {
    const int ld = s->vld, n = s->n, D = s->vD, E = s->vds + n - D;
    mbreal *L = s->vl, *y = s->vy;
    int i, c, e;
    for (i = 0; i < n; i++) y[s->vst[s->vcol[i]]] = s->rhs[i];
    for (i = 0; i < s->nbat; i++) {
        const unsigned char *b = s->vbat[i];
        const unsigned char *G[4] = {s->vgrp[b[1]], s->vgrp[b[2]], s->vgrp[b[3]], s->vgrp[b[4]]};
        if (b[0] == 4) groups_forward(s, G, 4);
        else if (b[0] == 2) groups_forward(s, G, 2);
        else groups_forward(s, G, 1);
    }
    /* the trailing block: column c's terms on the later rows, the last lanes running into the padding */
    for (c = D; c < n; c++) {
        const int sc0 = s->vst[c];
        const mbreal *lc = L + c * ld;
        const mbs yc = S_LD(y + sc0);
        int r;
        for (r = sc0 + 1; r + 4 < E; r += 8) {
            const mbv a = V_MLSS(V_LD(y + r), V_LD(lc + r), yc), b = V_MLSS(V_LD(y + r + 4), V_LD(lc + r + 4), yc);
            V_ST(y + r, a);
            V_ST(y + r + 4, b);
        }
        if (r < E) V_ST(y + r, V_MLSS(V_LD(y + r), V_LD(lc + r), yc));
    }
    /* diagonal (by stored rows: the gaps hold 0) */
    for (e = 0; e < n; e++) s->vids[s->vst[e]] = s->vid[e];
    for (i = 0; i < s->vnst; i += 4) V_ST(y + i, V_MUL(V_LD(y + i), V_LD(s->vids + i)));
    /* backward, the trailing block from its last row: x_c = y_c - sum over the later rows j, rising, of L_jc x_j */
    for (c = n - 1; c >= D; c--) {
        const int sc0 = s->vst[c];
        const mbreal *lc = L + c * ld;
        mbreal v = y[sc0], pr[MB_VMAX + 4] __attribute__((aligned(16)));
        int k, len = E - sc0 - 1;
        for (k = 0; k < len; k += 4) V_ST(pr + k, V_MUL(V_LD(lc + sc0 + 1 + k), V_LD(y + sc0 + 1 + k)));
        for (k = 0; k < len; k++) v -= pr[k];
        y[sc0] = v;
    }
    for (i = 0; i < s->nbat; i++) {
        const unsigned char *b = s->vbat[i];
        const unsigned char *G[4] = {s->vgrp[b[1]], s->vgrp[b[2]], s->vgrp[b[3]], s->vgrp[b[4]]};
        if (b[0] == 4) groups_backward(s, G, 4);
        else if (b[0] == 2) groups_backward(s, G, 2);
        else groups_backward(s, G, 1);
    }
}

/* ---------- the rows ---------- */

/* A slot's J (linear, angular) into the SoA. */
static void soa_jacobian_set(MbSys *s, int slot, const mbreal l[3], const mbreal a[3]) {
    const int c = s->vsoa[slot];
    s->vj[0][c] = l[0];
    s->vj[1][c] = l[1];
    s->vj[2][c] = l[2];
    s->vj[3][c] = a[0];
    s->vj[4][c] = a[1];
    s->vj[5][c] = a[2];
}

/* The links' points (a steering bar's moves with the rack), then per run of one body four at a time: arm R p, velocity
   v + w x r, free acceleration a + alpha x r + w x (w x r) (w x r once for both, as both compute it alike), the CG. */
MB_INLINE void vector_point_kinematics(MbSys *s) {
    int i, x;
    for (x = 0; x < s->npt; x++) {
        const unsigned char *pc = s->vpcon[x];
        const mbreal *p;
        if (pc[0] == 255) continue;
        p = pc[1] ? s->c[pc[0]].ln : s->c[pc[0]].lp;
        s->vpc[0][x] = p[0];
        s->vpc[1][x] = p[1];
        s->vpc[2][x] = p[2];
    }
    for (i = 0; i < s->nprun; i++) {
        const unsigned char *ru = s->vprun[i];
        const MbBody *b = &s->b[ru[0]];
        const mbreal *ac = s->acc[ru[0]], *al = s->alp[ru[0]];
        const mbs r0 = S_LD(b->r), r1 = S_LD(b->r + 1), r2 = S_LD(b->r + 2), r3 = S_LD(b->r + 3), r4 = S_LD(b->r + 4),
                  r5 = S_LD(b->r + 5), r6 = S_LD(b->r + 6), r7 = S_LD(b->r + 7), r8 = S_LD(b->r + 8), w0 = S_LD(b->w),
                  w1 = S_LD(b->w + 1), w2 = S_LD(b->w + 2), l0 = S_LD(al), l1 = S_LD(al + 1), l2 = S_LD(al + 2);
        const mbv v0 = V_DUPS(S_LD(b->v)), v1 = V_DUPS(S_LD(b->v + 1)), v2 = V_DUPS(S_LD(b->v + 2)),
                  a0 = V_DUPS(S_LD(ac)), a1 = V_DUPS(S_LD(ac + 1)), a2 = V_DUPS(S_LD(ac + 2)), x0 = V_DUPS(S_LD(b->x)),
                  x1 = V_DUPS(S_LD(b->x + 1)), x2 = V_DUPS(S_LD(b->x + 2));
        for (x = ru[1]; x < ru[1] + ru[2]; x += 4) {
            const mbv p0 = V_LD(s->vpc[0] + x), p1 = V_LD(s->vpc[1] + x), p2 = V_LD(s->vpc[2] + x);
            const mbv R0 = V_MLAS(V_MLAS(V_MULS(p0, r0), p1, r3), p2, r6);
            const mbv R1 = V_MLAS(V_MLAS(V_MULS(p0, r1), p1, r4), p2, r7);
            const mbv R2 = V_MLAS(V_MLAS(V_MULS(p0, r2), p1, r5), p2, r8);
            const mbv U0 = V_MLSS(V_MULS(R2, w1), R1, w2), U1 = V_MLSS(V_MULS(R0, w2), R2, w0),
                      U2 = V_MLSS(V_MULS(R1, w0), R0, w1);
            const mbv T0 = V_MLSS(V_MULS(R2, l1), R1, l2), T1 = V_MLSS(V_MULS(R0, l2), R2, l0),
                      T2 = V_MLSS(V_MULS(R1, l0), R0, l1);
            const mbv O0 = V_MLSS(V_MULS(U2, w1), U1, w2), O1 = V_MLSS(V_MULS(U0, w2), U2, w0),
                      O2 = V_MLSS(V_MULS(U1, w0), U0, w1);
            V_ST(s->vpr[0] + x, R0);
            V_ST(s->vpr[1] + x, R1);
            V_ST(s->vpr[2] + x, R2);
            V_ST(s->vpv[0] + x, V_ADD(v0, U0));
            V_ST(s->vpv[1] + x, V_ADD(v1, U1));
            V_ST(s->vpv[2] + x, V_ADD(v2, U2));
            V_ST(s->vpq[0] + x, V_ADD(O0, V_ADD(a0, T0)));
            V_ST(s->vpq[1] + x, V_ADD(O1, V_ADD(a1, T1)));
            V_ST(s->vpq[2] + x, V_ADD(O2, V_ADD(a2, T2)));
            V_ST(s->vpx[0] + x, x0);
            V_ST(s->vpx[1] + x, x1);
            V_ST(s->vpx[2] + x, x2);
        }
    }
}

/* Four bars' J of one side (0: P, 1: N) into the SoA: in one store when their cells are consecutive, else lane by lane
   (nl bars). */
MB_INLINE void store_bar_jacobians(MbSys *s, int x, int nl, int consecutive, int side, const mbv *j) {
    int m;
    if (consecutive) {
        const int c = s->vsoa[2 * s->c[s->vbar[x]].row + side];
        for (m = 0; m < 6; m++) V_ST(s->vj[m] + c, j[m]);
        return;
    }
    for (m = 0; m < 6; m++) {
        V_STL(s->vj[m] + s->vsoa[2 * s->c[s->vbar[x]].row + side], j[m], 0);
        if (nl > 1) V_STL(s->vj[m] + s->vsoa[2 * s->c[s->vbar[x + 1]].row + side], j[m], 1);
        if (nl > 2) V_STL(s->vj[m] + s->vsoa[2 * s->c[s->vbar[x + 2]].row + side], j[m], 2);
        if (nl > 3) V_STL(s->vj[m] + s->vsoa[2 * s->c[s->vbar[x + 3]].row + side], j[m], 3);
    }
}

/* The bars, four at a time, as mbody.c's point_link_rows: n (x_P - x_N) - L = 0, its rate without n's turning; the
   square root and the divisions in the VFP, lane by lane. */
MB_INLINE void vector_bar_rows(MbSys *s) {
    mbreal tmp[8][4] __attribute__((aligned(16)));
    const mbs kd = S_LD(&s->kd), kp = S_LD(&s->kp);
    int x;
    for (x = 0; x < s->nbar; x++) s->vbl[x] = s->c[s->vbar[x]].len;
    for (x = 0; x < s->nbar; x += 4) {
        const int P = x, N = s->vpn + x, nl = s->nbar - x < 4 ? s->nbar - x : 4, fl = s->vbq[x / 4];
        const mbv RP0 = V_LD(s->vpr[0] + P), RP1 = V_LD(s->vpr[1] + P), RP2 = V_LD(s->vpr[2] + P);
        const mbv RN0 = V_LD(s->vpr[0] + N), RN1 = V_LD(s->vpr[1] + N), RN2 = V_LD(s->vpr[2] + N);
        const mbv d0 = V_ADD(V_SUB(V_LD(s->vpx[0] + P), V_LD(s->vpx[0] + N)), V_SUB(RP0, RN0));
        const mbv d1 = V_ADD(V_SUB(V_LD(s->vpx[1] + P), V_LD(s->vpx[1] + N)), V_SUB(RP1, RN1));
        const mbv d2 = V_ADD(V_SUB(V_LD(s->vpx[2] + P), V_LD(s->vpx[2] + N)), V_SUB(RP2, RN2));
        const mbv dv0 = V_SUB(V_LD(s->vpv[0] + N), V_LD(s->vpv[0] + P)),
                  dv1 = V_SUB(V_LD(s->vpv[1] + N), V_LD(s->vpv[1] + P)),
                  dv2 = V_SUB(V_LD(s->vpv[2] + N), V_LD(s->vpv[2] + P));
        const mbv da0 = V_SUB(V_LD(s->vpq[0] + N), V_LD(s->vpq[0] + P)),
                  da1 = V_SUB(V_LD(s->vpq[1] + N), V_LD(s->vpq[1] + P)),
                  da2 = V_SUB(V_LD(s->vpq[2] + N), V_LD(s->vpq[2] + P));
        mbv n0, n1, n2, len, rhs, g0, g1, g2, h0, h1, h2;
        int l;
        V_ST(tmp[0], d0);
        V_ST(tmp[1], d1);
        V_ST(tmp[2], d2);
        V_ST(tmp[3], V_MLA(V_MLA(V_MUL(d0, d0), d1, d1), d2, d2));
        for (l = 0; l < 4; l++) {
            if (l < nl) {
                mbreal ln = MB_SQRT(tmp[3][l]);
                if (!(ln > 0)) ln = 1;
                tmp[4][l] = tmp[0][l] / ln;
                tmp[5][l] = tmp[1][l] / ln;
                tmp[6][l] = tmp[2][l] / ln;
                tmp[7][l] = ln;
            } else {
                tmp[4][l] = tmp[5][l] = tmp[6][l] = 0;
                tmp[7][l] = 1;
            }
        }
        n0 = V_LD(tmp[4]);
        n1 = V_LD(tmp[5]);
        n2 = V_LD(tmp[6]);
        len = V_LD(tmp[7]);
        rhs = V_ADD(V_ADD(V_MLA(V_MLA(V_MUL(n0, da0), n1, da1), n2, da2),
                          V_MULS(V_MLA(V_MLA(V_MUL(n0, dv0), n1, dv1), n2, dv2), kd)),
                    V_MULS(V_SUB(V_LD(s->vbl + x), len), kp));
        g0 = V_MLS(V_MUL(RP1, n2), RP2, n1);
        g1 = V_MLS(V_MUL(RP2, n0), RP0, n2);
        g2 = V_MLS(V_MUL(RP0, n1), RP1, n0);
        h0 = V_NEG(V_MLS(V_MUL(RN1, n2), RN2, n1));
        h1 = V_NEG(V_MLS(V_MUL(RN2, n0), RN0, n2));
        h2 = V_NEG(V_MLS(V_MUL(RN0, n1), RN1, n0));
        if (fl & 4) {
            V_ST(s->rhs + s->c[s->vbar[x]].row, rhs);
        } else {
            V_STL(s->rhs + s->c[s->vbar[x]].row, rhs, 0);
            if (nl > 1) V_STL(s->rhs + s->c[s->vbar[x + 1]].row, rhs, 1);
            if (nl > 2) V_STL(s->rhs + s->c[s->vbar[x + 2]].row, rhs, 2);
            if (nl > 3) V_STL(s->rhs + s->c[s->vbar[x + 3]].row, rhs, 3);
        }
        {
            const mbv jp[6] = {n0, n1, n2, g0, g1, g2}, jn[6] = {V_NEG(n0), V_NEG(n1), V_NEG(n2), h0, h1, h2};
            store_bar_jacobians(s, x, nl, fl & 1, 0, jp);
            store_bar_jacobians(s, x, nl, fl & 2, 1, jn);
        }
    }
}

/* The balls, as mbody.c's point_link_rows, from the points' values. */
MB_INLINE void vector_ball_rows(MbSys *s) {
    int x;
    for (x = 0; x < s->nball; x++) {
        const MbCon *c = &s->c[s->vball[x]];
        const int P = s->vpb + x, N = s->vpb + s->nball + x, r = c->row;
        mbreal rp[3], rn[3], d[3], dv[3], da[3];
        int k;
        for (k = 0; k < 3; k++) {
            rp[k] = s->vpr[k][P];
            rn[k] = s->vpr[k][N];
            d[k] = (s->vpx[k][P] - s->vpx[k][N]) + (rp[k] - rn[k]);
            dv[k] = s->vpv[k][N] - s->vpv[k][P];
            da[k] = s->vpq[k][N] - s->vpq[k][P];
        }
        for (k = 0; k < 3; k++) {
            mbreal e[3] = {0, 0, 0}, g[3], ne[3], ng[3];
            e[k] = 1;
            s->rhs[r + k] = da[k] + s->kd * dv[k] - s->kp * d[k];
            mb_cross(rp, e, g);
            soa_jacobian_set(s, 2 * (r + k), e, g);
            mb_cross(rn, e, g);
            ne[0] = -e[0];
            ne[1] = -e[1];
            ne[2] = -e[2];
            ng[0] = -g[0];
            ng[1] = -g[1];
            ng[2] = -g[2];
            soa_jacobian_set(s, 2 * (r + k) + 1, ne, ng);
        }
    }
}

/* The hinges, as mbody.c's rows (mb_hinge_rows); their J into the SoA. */
MB_INLINE void vector_hinge_rows(MbSys *s) {
    int i;
    for (i = 0; i < s->nc; i++) {
        const MbCon *c = &s->c[i];
        mbreal p[3], q[3], zero[3] = {0, 0, 0}, np[3], nq[3];
        int k, r = c->row;
        if (c->type != MB_HINGE) continue;
        mb_hinge_rows(s, c, p, q);
        for (k = 0; k < 3; k++) {
            np[k] = -p[k];
            nq[k] = -q[k];
        }
        soa_jacobian_set(s, 2 * r, zero, p);
        soa_jacobian_set(s, 2 * r + 1, zero, np);
        soa_jacobian_set(s, 2 * r + 2, zero, q);
        soa_jacobian_set(s, 2 * r + 3, zero, nq);
    }
}

/* The rows of the vector form (mbody.c's rows_setup's values, the same operations): the links' points four at a time
   per run of one body, the bars four at a time, then the balls and the hinges one at a time. J goes to the SoA. */
MB_INLINE void vector_rows(MbSys *s) {
    vector_point_kinematics(s);
    vector_bar_rows(s);
    vector_ball_rows(s);
    vector_hinge_rows(s);
}

/* ---------- the solve ---------- */

/* M^-1 J: k[0..2] = j[0..2] / m, k[3..5] = I_w^-1 j[3..5], four slots of a body at a time. */
MB_INLINE void vector_inverse_mass_times_j(MbSys *s) {
    int b;
    for (b = 0; b < s->nb; b++) {
        const MbBody *bd = &s->b[b];
        const mbs im = S_LD(&bd->im), w0 = S_LD(bd->iw), w1 = S_LD(bd->iw + 1), w2 = S_LD(bd->iw + 2),
                  w3 = S_LD(bd->iw + 3), w4 = S_LD(bd->iw + 4), w5 = S_LD(bd->iw + 5);
        int a;
        for (a = s->vbsoa[b][0]; a < s->vbsoa[b][1]; a += 4) {
            mbv j3 = V_LD(s->vj[3] + a), j4 = V_LD(s->vj[4] + a), j5 = V_LD(s->vj[5] + a);
            V_ST(s->vk[0] + a, V_MULS(V_LD(s->vj[0] + a), im));
            V_ST(s->vk[1] + a, V_MULS(V_LD(s->vj[1] + a), im));
            V_ST(s->vk[2] + a, V_MULS(V_LD(s->vj[2] + a), im));
            V_ST(s->vk[3] + a, V_MLAS(V_MLAS(V_MULS(j3, w0), j4, w1), j5, w2));
            V_ST(s->vk[4] + a, V_MLAS(V_MLAS(V_MULS(j3, w1), j4, w3), j5, w4));
            V_ST(s->vk[5] + a, V_MLAS(V_MLAS(V_MULS(j3, w2), j4, w4), j5, w5));
        }
    }
}

/* A: the cells of the pattern cleared. */
MB_INLINE void vector_clear_a(MbSys *s) {
    const int n = s->n, ld = s->vld;
    mbreal *M = s->vm;
    int e;
    for (e = 0; e < n; e++) {
        mbreal *z = M + s->vz[e][0];
        int k;
        for (k = 0; k < s->vz[e][1]; k += 4) V_ST(z + k, V_ZERO());
        z = M + e * ld + s->vbz[e][0];
        for (k = 0; k < s->vbz[e][1]; k += 4) V_ST(z + k, V_ZERO());
    }
}

/* Two segments of one body side by side (mb_vector_layout found them apart in A, lanes past the end included): their
   lanes are independent. */
MB_INLINE void assemble_two_segments(MbSys *s, const unsigned short *q, const unsigned short *qb) {
    mbreal *M = s->vm;
    const mbs k0 = S_LD(s->vk[0] + q[0]), k1 = S_LD(s->vk[1] + q[0]), k2 = S_LD(s->vk[2] + q[0]),
              k3 = S_LD(s->vk[3] + q[0]), k4 = S_LD(s->vk[4] + q[0]), k5 = S_LD(s->vk[5] + q[0]);
    const mbs c0 = S_LD(s->vk[0] + qb[0]), c1 = S_LD(s->vk[1] + qb[0]), c2 = S_LD(s->vk[2] + qb[0]),
              c3 = S_LD(s->vk[3] + qb[0]), c4 = S_LD(s->vk[4] + qb[0]), c5 = S_LD(s->vk[5] + qb[0]);
    const int na = 4 * q[3], nb = 4 * qb[3], nm = na < nb ? na : nb;
    const mbreal *ja = s->vj[0] + q[1], *jb = s->vj[0] + qb[1];
    mbreal *ma = M + q[2], *mb = M + qb[2];
    int k;
    for (k = 0; k < nm; k += 4) {
        const mbv la = V_MLAS(V_MLAS(V_MULS(V_LD(ja + k), k0), V_LD(ja + MB_VSOA + k), k1),
                             V_LD(ja + 2 * MB_VSOA + k), k2);
        const mbv lb = V_MLAS(V_MLAS(V_MULS(V_LD(jb + k), c0), V_LD(jb + MB_VSOA + k), c1),
                             V_LD(jb + 2 * MB_VSOA + k), c2);
        const mbv aa = V_MLAS(V_MLAS(V_MULS(V_LD(ja + 3 * MB_VSOA + k), k3), V_LD(ja + 4 * MB_VSOA + k), k4),
                             V_LD(ja + 5 * MB_VSOA + k), k5);
        const mbv ab = V_MLAS(V_MLAS(V_MULS(V_LD(jb + 3 * MB_VSOA + k), c3), V_LD(jb + 4 * MB_VSOA + k), c4),
                             V_LD(jb + 5 * MB_VSOA + k), c5);
        const mbv xa = V_LD(ma + k), xb = V_LD(mb + k);
        V_ST(ma + k, V_ADD(xa, V_ADD(la, aa)));
        V_ST(mb + k, V_ADD(xb, V_ADD(lb, ab)));
    }
    for (; k < na; k += 4) {
        const mbv la = V_MLAS(V_MLAS(V_MULS(V_LD(ja + k), k0), V_LD(ja + MB_VSOA + k), k1),
                             V_LD(ja + 2 * MB_VSOA + k), k2);
        const mbv aa = V_MLAS(V_MLAS(V_MULS(V_LD(ja + 3 * MB_VSOA + k), k3), V_LD(ja + 4 * MB_VSOA + k), k4),
                             V_LD(ja + 5 * MB_VSOA + k), k5);
        V_ST(ma + k, V_ADD(V_LD(ma + k), V_ADD(la, aa)));
    }
    for (; k < nb; k += 4) {
        const mbv lb = V_MLAS(V_MLAS(V_MULS(V_LD(jb + k), c0), V_LD(jb + MB_VSOA + k), c1),
                             V_LD(jb + 2 * MB_VSOA + k), c2);
        const mbv ab = V_MLAS(V_MLAS(V_MULS(V_LD(jb + 3 * MB_VSOA + k), c3), V_LD(jb + 4 * MB_VSOA + k), c4),
                             V_LD(jb + 5 * MB_VSOA + k), c5);
        V_ST(mb + k, V_ADD(V_LD(mb + k), V_ADD(lb, ab)));
    }
}

/* One segment: J M^-1 J^T of one slot b with the run of slots a, added to A. */
MB_INLINE void assemble_segment(MbSys *s, const unsigned short *q) {
    mbreal *M = s->vm;
    const mbs k0 = S_LD(s->vk[0] + q[0]), k1 = S_LD(s->vk[1] + q[0]), k2 = S_LD(s->vk[2] + q[0]),
              k3 = S_LD(s->vk[3] + q[0]), k4 = S_LD(s->vk[4] + q[0]), k5 = S_LD(s->vk[5] + q[0]);
    const mbreal *ja = s->vj[0] + q[1];
    mbreal *ma = M + q[2];
    int k;
    for (k = 0; k < 4 * q[3]; k += 4) {
        const mbv la = V_MLAS(V_MLAS(V_MULS(V_LD(ja + k), k0), V_LD(ja + MB_VSOA + k), k1),
                             V_LD(ja + 2 * MB_VSOA + k), k2);
        const mbv aa = V_MLAS(V_MLAS(V_MULS(V_LD(ja + 3 * MB_VSOA + k), k3), V_LD(ja + 4 * MB_VSOA + k), k4),
                             V_LD(ja + 5 * MB_VSOA + k), k5);
        V_ST(ma + k, V_ADD(V_LD(ma + k), V_ADD(la, aa)));
    }
}

/* A: each body's pairs, segment by segment, in the bodies' order. */
MB_INLINE void vector_assemble(MbSys *s) {
    int i;
    for (i = 0; i < s->nseg;) {
        if (s->vseg[i][4] & 0x100) {
            assemble_two_segments(s, s->vseg[i], s->vseg[i + 1]);
            i += 2;
        } else {
            assemble_segment(s, s->vseg[i]);
            i++;
        }
    }
}

/* Disabled links: identity rows, zero right-hand side (as mbody.c's rows_off). */
MB_INLINE void vector_rows_off(MbSys *s) {
    const int ld = s->vld;
    mbreal *M = s->vm;
    int i, e;
    for (i = 0; i < s->nc; i++) {
        const MbCon *c = &s->c[i];
        int q, sz = mb_link_rows(c);
        if (!c->off) continue;
        for (q = 0; q < sz; q++) {
            int r = c->row + q, ec = s->vcol[r], sr = s->vst[ec], k;
            mbreal *col = M + ec * ld;
            s->rhs[r] = 0;
            for (k = s->vz[ec][0] - ec * ld; k < s->vz[ec][0] - ec * ld + s->vz[ec][1]; k++) col[k] = 0;
            for (k = s->vbz[ec][0]; k < s->vbz[ec][0] + s->vbz[ec][1]; k++) col[k] = 0;
            col[sr] = 1;
            for (e = 0; e < ec; e++) {
                const int z0 = s->vz[e][0] - e * ld, z1 = s->vbz[e][0];
                if ((sr >= z0 && sr < z0 + s->vz[e][1]) || (sr >= z1 && sr < z1 + s->vbz[e][1])) M[e * ld + sr] = 0;
            }
        }
    }
}

/* Reactions J^T lambda on each body (spec 5.5): its slots in order, six sums. */
MB_INLINE void vector_reactions(MbSys *s) {
    int b;
    for (b = 0; b < s->nb; b++) {
        MbBody *bd = &s->b[b];
        mbreal f0 = bd->f[0], f1 = bd->f[1], f2 = bd->f[2], t0 = bd->t[0], t1 = bd->t[1], t2 = bd->t[2];
        int x;
        for (x = s->vbs0[b]; x < s->vbs0[b + 1]; x++) {
            const int sl = s->vbs[x], c = s->vsoa[sl];
            const mbreal m = s->lam[sl >> 1];
            f0 += s->vj[0][c] * m;
            f1 += s->vj[1][c] * m;
            f2 += s->vj[2][c] * m;
            t0 += s->vj[3][c] * m;
            t1 += s->vj[4][c] * m;
            t2 += s->vj[5][c] * m;
        }
        bd->f[0] = f0;
        bd->f[1] = f1;
        bd->f[2] = f2;
        bd->t[0] = t0;
        bd->t[1] = t1;
        bd->t[2] = t2;
    }
}

void mb_vector_solve(MbSys *s) {
    int i;
    SP_T0;
    mb_free_accelerations(s);
    vector_rows(s);
    SP_ADD(0);
    if (mb_lap) mb_lap(MB_LAP_ROWS);
    OPLAP(0);
    vector_inverse_mass_times_j(s);
    SP_ADD(1);
    vector_clear_a(s);
    vector_assemble(s);
    if (s->any_off) vector_rows_off(s);
    SP_ADD(2);
    if (mb_lap) mb_lap(MB_LAP_ASM);
    OPLAP(1);
    /* L D L^T, then the substitutions */
    vector_factor(s);
    vector_substitutions(s);
    for (i = 0; i < s->n; i++) s->lam[i] = s->vy[s->vst[s->vcol[i]]];
    SP_ADD(4);
    if (mb_lap) mb_lap(MB_LAP_FAC);
    OPLAP(2);
    vector_reactions(s);
    mb_link_multipliers(s);
    SP_ADD(5);
    if (mb_lap) mb_lap(MB_LAP_REACT);
    OPLAP(3);
}