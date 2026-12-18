/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The soft body panels (soft.h; ~Soft Body Panels): the parts clipped and split into panels, their hinges and
   mounts, their steps, the pieces torn off, their objects and drawing. */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "glview.h"
#include "gmt.h"
#include "gmtcrypt.h"
#include "fsutil.h"
#include "image.h"
#include "lights.h"
#include "physics.h"
#include "mas.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "race.h"
#include "rainfx.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "texcache.h"
#include "texanim.h"
#include "track.h"
#include "upfile.h"
#include "matreg.h"
#include "modfs.h"
#include "wiperfile.h"


#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

/* A vertex's panels: the panel its place lies in, the panel of its triangles, the hinges between them, its distance to
   their sides (the hinges' axes; mm, the largest). */
uint32_t soft_word(int at, int tri, unsigned need, float d) {
    int mm = (int)(d * 1000.0f + 0.5f);
    if (mm > 16383) mm = 16383;
    return (uint32_t)at | (uint32_t)tri << 4 | (uint32_t)need << 8 | (uint32_t)mm << 18;
}

/* The weld of a vertex on a panel's side to the panel its place lies in holds while its distance to the hinge's axis
   times the fold is under SOFT_WELD (a fold of a thick piece stretches its outer skin by as much); past it, over as
   much again, the vertex goes to the panel of its own triangles: the seam opens there (a crease's outer skin torn). */
#define SOFT_WELD 0.003f

void spin_soft_clock(float t) {
    g_soft_clock = t;
}

/* The panels whose poses carry vertex word w (b's hinges and panels as they are now): at, by 1 - *s, and tri, by *s.
   The panel carrying it alone, -1 a blend. */
static int soft_carrier(const SoftBody *b, uint32_t w, int *at, int *tri, float *s) {
    unsigned need = w >> 8 & 0x3FFu;
    float d = (float)(w >> 18) * 0.001f, fold = 0;
    int h;
    *at = (int)(w & 15u);
    *tri = (int)(w >> 4 & 15u);
    *s = 0;
    if (*at == *tri) return *at;
    if ((b->broken & need) || (b->gone >> *at & 1u) || ((b->loose >> *at & 1u) && !(b->loose >> *tri & 1u))) {
        *s = 1;
        return *tri;
    }
    for (h = 0; h < b->nh; h++) {
        if (need >> h & 1u) fold += fabsf(b->fold[h]);
    }
    *s = (fold * d - SOFT_WELD) / SOFT_WELD;
    if (*s <= 0.0f) {
        *s = 0;
        return *at;
    }
    if (*s >= 1.0f) {
        *s = 1;
        return *tri;
    }
    return -1;
}

/* Port tool (log): the soft pieces' work since the last call: steps, buffers written, microseconds; and, for the
   selected model, its groups and the cars' pieces made and moving (the largest panel's move from its rest, m); every
   edge of the drawn panels against its dented rest: within a panel, across a hinge (the most stretched, the most
   shortened). */
void spin_soft_report(char *out, size_t cap) {
    int c, g, n, k, kd, made = 0, moving = 0;
    float most = 0, gap = 0;
    unsigned broken = 0, loose = 0, objbroken = 0;
    size_t len;
    for (c = 0; c < g_m->dcar_n; c++) {
        const SoftCar *sc = g_m->dcar[c].soft;
        if (!sc) continue;
        for (g = 0; g < sc->groups; g++) {
            const SoftState *s = sc->st[SOFT_CAR][g];
            for (kd = 0; kd < SOFT_KINDS; kd++) {
                const SoftState *o = sc->st[kd][g];
                for (n = 0; o && n < o->b.np; n++) loose += (o->b.loose & ~o->b.gone) >> n & 1u;
                for (n = 0; o && kd != SOFT_CAR && n < o->b.nh; n++) objbroken += (o->b.broken & ~o->b.L.apart) >> n & 1u;
            }
            if (!s || !s->on) continue;
            made++;
            if (s->b.quiet < 60) moving++;
            for (n = 0; n < s->b.np; n++) {
                if ((s->b.gone >> n & 1u) || (s->b.loose >> n & 1u)) continue;
                for (k = 0; k < 3; k++) {
                    float d = fabsf(s->b.x[n][k] - s->b.c0[n][k]);
                    if (d > most) most = d;
                }
            }
            for (n = 0; n < s->b.nh; n++) broken += (s->b.broken & ~s->b.L.apart) >> n & 1u;
            if (soft_hinge_gap(&s->b) > gap) gap = soft_hinge_gap(&s->b);
        }
    }
    snprintf(out, cap,
             "soft pieces: %d groups of the model, %d pieces on, %d moving, largest move %.3f m, widest hinge gap %.3f m, %u hinges broken "
             "(objects %u), %u panels off (%u came off); %u steps, %u buffers written, %.2f ms",
             g_m->sg_n, made, moving, (double)most, (double)gap, broken, objbroken, loose, g_soft_loose, g_soft_steps, g_soft_uploads,
             (double)g_soft_us / 1000.0);
    g_soft_steps = g_soft_uploads = g_soft_us = g_soft_loose = 0;
    len = strlen(out);
    if (g_soft_edges.n && len < cap)
        snprintf(out + len, cap - len, "; edges %u: most stretched within a panel %+.4f %% (%.4f mm), across a hinge %+.3f %% (%.2f mm), most shortened %+.2f %%",
                 g_soft_edges.n, (double)(100.0f * g_soft_edges.up_in), (double)(1000.0f * g_soft_edges.upm_in), (double)(100.0f * g_soft_edges.up_x),
                 (double)(1000.0f * g_soft_edges.upm_x), (double)(100.0f * g_soft_edges.down));
    memset(&g_soft_edges, 0, sizeof(g_soft_edges));
}

void spin_soft_measure(int on) {
    g_soft_measure = on;
}

void soft_car_free(SoftCar *sc) {
    int i, k;
    if (!sc) return;
    for (k = 0; k < SOFT_KINDS; k++) {
        for (i = 0; i < sc->groups; i++) free(sc->st[k] ? sc->st[k][i] : 0);
        for (i = 0; i < sc->parts; i++) {
            if (sc->v[k]) free(sc->v[k][i]);
            if (sc->vbo[k]) gfx_buf_free(&sc->vbo[k][i]);
        }
        free(sc->st[k]);
        free(sc->v[k]);
        free(sc->vbo[k]);
        free(sc->wv[k]);
        for (i = 0; sc->last[k] && i < sc->groups; i++) free(sc->last[k][i]);
        free(sc->last[k]);
    }
    free(sc);
}

void soft_model_free(SpinModel *m) {
    int p;
    for (p = 0; p < m->part_count; p++) {
        free(m->parts[p].sw);
        m->parts[p].sw = 0;
        free(m->parts[p].scl);
        m->parts[p].scl = 0;
        m->parts[p].soft = 0;
    }
    free(m->sg);
    m->sg = 0;
    m->sg_n = 0;
}

/* A part's triangles cut along its panels' sides (the planes between its columns and rows): each piece of a triangle
   lies in one panel, and a vertex on a side lies on that side's plane (its weld then holds across a fold: soft_carrier).
   The pieces keep the triangle's turn (its winding); a new vertex is the edge's own blend (place, normal made unit,
   maps, colours, bump vectors), one for both triangles of an edge. 1 when the part was cut (its arrays replaced). */
typedef struct SoftClip {
    float *verts, *uv4, *bump;
    uint32_t *colors;
    int n, cap;
    int64_t *key; /* the edge and plane each new vertex was made for: (low << 24 | high) << 8 | plane, 0 an old vertex */
} SoftClip;

static int soft_clip_vertex(SoftClip *c, const SpinPart *part, int a, int b, int plane, float t) {
    int64_t key = (((int64_t)(a < b ? a : b) << 24 | (int64_t)(a < b ? b : a)) << 8) | (int64_t)(plane + 1);
    int i, k;
    if (a > b) {
        int s = a;
        a = b;
        b = s;
        t = 1.0f - t;
    }
    for (i = part->vcount; i < c->n; i++) {
        if (c->key[i] == key) return i;
    }
    if (c->n >= c->cap) {
        int cap = c->cap * 2;
        float *v = realloc(c->verts, (size_t)cap * 8 * sizeof(float));
        int64_t *kk;
        if (v) c->verts = v;
        kk = realloc(c->key, (size_t)cap * sizeof(int64_t));
        if (kk) c->key = kk;
        if (c->uv4) {
            float *u = realloc(c->uv4, (size_t)cap * 8 * sizeof(float));
            if (u) c->uv4 = u;
            else v = 0;
        }
        if (c->colors) {
            uint32_t *u = realloc(c->colors, (size_t)cap * 2 * sizeof(uint32_t));
            if (u) c->colors = u;
            else v = 0;
        }
        if (c->bump) {
            float *u = realloc(c->bump, (size_t)cap * 6 * sizeof(float));
            if (u) c->bump = u;
            else v = 0;
        }
        if (!v || !kk) return -1;
        c->cap = cap;
    }
    i = c->n++;
    c->key[i] = key;
    for (k = 0; k < 8; k++) c->verts[(size_t)i * 8 + k] = c->verts[(size_t)a * 8 + k] + t * (c->verts[(size_t)b * 8 + k] - c->verts[(size_t)a * 8 + k]);
    {
        float *nm = c->verts + (size_t)i * 8 + 3, l = sqrtf(nm[0] * nm[0] + nm[1] * nm[1] + nm[2] * nm[2]);
        if (l > 1.0e-6f)
            for (k = 0; k < 3; k++) nm[k] /= l;
    }
    if (c->uv4)
        for (k = 0; k < 8; k++) c->uv4[(size_t)i * 8 + k] = c->uv4[(size_t)a * 8 + k] + t * (c->uv4[(size_t)b * 8 + k] - c->uv4[(size_t)a * 8 + k]);
    if (c->bump)
        for (k = 0; k < 6; k++) c->bump[(size_t)i * 6 + k] = c->bump[(size_t)a * 6 + k] + t * (c->bump[(size_t)b * 6 + k] - c->bump[(size_t)a * 6 + k]);
    if (c->colors) {
        for (k = 0; k < 2; k++) {
            uint32_t ca = c->colors[(size_t)a * 2 + k], cb = c->colors[(size_t)b * 2 + k], out = 0;
            int ch;
            for (ch = 0; ch < 32; ch += 8) {
                float x = (float)(ca >> ch & 255u), y = (float)(cb >> ch & 255u);
                out |= (uint32_t)(int)(x + t * (y - x) + 0.5f) << ch;
            }
            c->colors[(size_t)i * 2 + k] = out;
        }
    }
    return i;
}

/* Room for one more triangle in a list of indices (idx, of *cap) and, when they are kept, of the triangles' numbers
   (num): 0 out of memory. */
static int soft_clip_room(uint16_t **idx, uint32_t **num, int n, int *cap) {
    uint16_t *i;
    uint32_t *t;
    if (n + 3 <= *cap) return 1;
    i = realloc(*idx, (size_t)*cap * 2 * sizeof(uint16_t));
    if (!i) return 0;
    *idx = i;
    if (*num) {
        t = realloc(*num, (size_t)*cap * 2 / 3 * sizeof(uint32_t));
        if (!t) return 0;
        *num = t;
    }
    *cap *= 2;
    return 1;
}

#define SOFT_CLIP_MAX 16
static int soft_clip_part(SpinPart *part, const SoftLayout *L) {
    float plane[SOFT_COLS + SOFT_ROWS];
    int axis[SOFT_COLS + SOFT_ROWS], np = 0, k, t, any = 0;
    SoftClip c;
    uint16_t *idx = 0;
    uint32_t *num = 0; /* the triangles' numbers in their mesh (wt_tri): the pieces of one keep its number */
    int ni = 0, icap, numbered = part->wt_tri || g_wt_keep;
    if (!part->indices || part->icount < 3 || part->vcount <= 0) return 0;
    for (k = 1; k < L->nu; k++) {
        plane[np] = L->lo[L->a] + (float)k * (L->hi[L->a] - L->lo[L->a]) / (float)L->nu;
        axis[np++] = L->a;
    }
    for (k = 1; k < L->nv; k++) {
        plane[np] = L->lo[L->b] + (float)k * (L->hi[L->b] - L->lo[L->b]) / (float)L->nv;
        axis[np++] = L->b;
    }
    /* Any triangle across a side? */
    for (t = 0; t + 2 < part->icount && !any; t += 3) {
        int p;
        for (p = 0; p < np && !any; p++) {
            int lo = 0, hi = 0, j;
            for (j = 0; j < 3; j++) {
                float d = part->verts[(size_t)part->indices[t + j] * 8 + axis[p]] - plane[p];
                if (d < -1.0e-5f) lo = 1;
                if (d > 1.0e-5f) hi = 1;
            }
            any = lo && hi;
        }
    }
    if (!any) return 0;
    memset(&c, 0, sizeof(c));
    c.n = part->vcount;
    c.cap = part->vcount + part->vcount / 2 + 64;
    c.verts = malloc((size_t)c.cap * 8 * sizeof(float));
    c.key = calloc((size_t)c.cap, sizeof(int64_t));
    if (part->uv4) c.uv4 = malloc((size_t)c.cap * 8 * sizeof(float));
    if (part->colors) c.colors = malloc((size_t)c.cap * 2 * sizeof(uint32_t));
    if (part->bump) c.bump = malloc((size_t)c.cap * 6 * sizeof(float));
    icap = part->icount * 3 + 64;
    idx = malloc((size_t)icap * sizeof(uint16_t));
    if (numbered) num = malloc((size_t)icap / 3 * sizeof(uint32_t));
    if (!c.verts || !c.key || (part->uv4 && !c.uv4) || (part->colors && !c.colors) || (part->bump && !c.bump)) goto fail;
    if (!idx || (numbered && !num)) goto fail;
    memcpy(c.verts, part->verts, (size_t)part->vcount * 8 * sizeof(float));
    if (c.uv4) memcpy(c.uv4, part->uv4, (size_t)part->vcount * 8 * sizeof(float));
    if (c.colors) memcpy(c.colors, part->colors, (size_t)part->vcount * 2 * sizeof(uint32_t));
    if (c.bump) memcpy(c.bump, part->bump, (size_t)part->vcount * 6 * sizeof(float));
    for (t = 0; t + 2 < part->icount; t += 3) {
        /* The triangle's polygon cut by each side in turn; the pieces kept on a stack. */
        int poly[SOFT_CLIP_MAX * 4][SOFT_CLIP_MAX], pn[SOFT_CLIP_MAX * 4], npoly = 1, p, q;
        pn[0] = 3;
        for (k = 0; k < 3; k++) poly[0][k] = part->indices[t + k];
        for (p = 0; p < np; p++) {
            int count = npoly;
            for (q = 0; q < count; q++) {
                int side, out[2][SOFT_CLIP_MAX], on[2] = {0, 0}, j;
                float d[SOFT_CLIP_MAX];
                int lo = 0, hi = 0;
                for (j = 0; j < pn[q]; j++) {
                    d[j] = c.verts[(size_t)poly[q][j] * 8 + axis[p]] - plane[p];
                    if (d[j] < -1.0e-5f) lo = 1;
                    if (d[j] > 1.0e-5f) hi = 1;
                }
                if (!lo || !hi) continue;
                for (j = 0; j < pn[q]; j++) {
                    int a = poly[q][j], b = poly[q][(j + 1) % pn[q]];
                    float da = d[j], db = d[(j + 1) % pn[q]];
                    for (side = 0; side < 2; side++) {
                        int ina = side ? da >= -1.0e-5f : da <= 1.0e-5f;
                        if (ina && on[side] < SOFT_CLIP_MAX) out[side][on[side]++] = a;
                    }
                    if ((da < -1.0e-5f && db > 1.0e-5f) || (da > 1.0e-5f && db < -1.0e-5f)) {
                        int m = soft_clip_vertex(&c, part, a, b, p, da / (da - db));
                        if (m < 0) goto fail;
                        for (side = 0; side < 2; side++)
                            if (on[side] < SOFT_CLIP_MAX) out[side][on[side]++] = m;
                    }
                }
                /* This polygon becomes its low piece; its high piece goes on the stack. */
                memcpy(poly[q], out[0], (size_t)on[0] * sizeof(int));
                pn[q] = on[0];
                if (npoly < SOFT_CLIP_MAX * 4) {
                    memcpy(poly[npoly], out[1], (size_t)on[1] * sizeof(int));
                    pn[npoly++] = on[1];
                }
            }
        }
        for (q = 0; q < npoly; q++) {
            for (k = 1; k + 1 < pn[q]; k++) {
                if (!soft_clip_room(&idx, &num, ni, &icap)) goto fail;
                if (num) num[ni / 3] = WT_NUMBER(part, t / 3);
                idx[ni++] = (uint16_t)poly[q][0];
                idx[ni++] = (uint16_t)poly[q][k];
                idx[ni++] = (uint16_t)poly[q][k + 1];
            }
        }
        if (c.n > 65535) goto fail;
    }
    track_scratch_free(part->verts);
    track_scratch_free(part->indices);
    track_scratch_free(part->uv4);
    track_scratch_free(part->colors);
    track_scratch_free(part->bump);
    free(part->wt_tri);
    part->wt_tri = num;
    part->verts = c.verts;
    part->uv4 = c.uv4;
    part->colors = c.colors;
    part->bump = c.bump;
    part->indices = idx;
    part->vcount = c.n;
    part->icount = ni;
    free(c.key);
    return 1;
fail:
    free(c.verts);
    free(c.uv4);
    free(c.colors);
    free(c.bump);
    free(c.key);
    free(idx);
    free(num);
    return 0;
}

/* A part's vertices cut by panel (its triangles each to the panel its middle lies in, a vertex one per panel of its
   triangles): the same triangles in the same order, each vertex's place and rest the same. 1 when it was cut. */
static int soft_split_part(SpinPart *part, const SoftLayout *L) {
    int *map, t, v, k, n = 0;
    float *verts = 0, *uv4 = 0, *bump = 0;
    uint32_t *colors = 0;
    uint16_t *idx = 0;
    if (!part->indices || part->icount < 3 || part->vcount <= 0) return 0;
    map = malloc((size_t)part->vcount * SOFT_PANELS * sizeof(int));
    if (!map) return 0;
    for (v = 0; v < part->vcount * SOFT_PANELS; v++) map[v] = -1;
    for (t = 0; t + 2 < part->icount; t += 3) {
        float c[3] = {0, 0, 0};
        int j, pn;
        for (j = 0; j < 3; j++)
            for (k = 0; k < 3; k++) c[k] += part->verts[(size_t)part->indices[t + j] * 8 + k] / 3.0f;
        pn = soft_panel_of(L, c);
        for (j = 0; j < 3; j++) {
            int *m = &map[(size_t)part->indices[t + j] * SOFT_PANELS + pn];
            if (*m < 0) *m = n++;
        }
    }
    if (n > 65535) {
        free(map);
        return 0;
    }
    verts = malloc((size_t)n * 8 * sizeof(float));
    idx = malloc((size_t)part->icount * sizeof(uint16_t));
    if (part->uv4) uv4 = malloc((size_t)n * 8 * sizeof(float));
    if (part->colors) colors = malloc((size_t)n * 2 * sizeof(uint32_t));
    if (part->bump) bump = malloc((size_t)n * 6 * sizeof(float));
    if (!verts || !idx || (part->uv4 && !uv4) || (part->colors && !colors) || (part->bump && !bump)) {
        free(map);
        free(verts);
        free(idx);
        free(uv4);
        free(colors);
        free(bump);
        return 0;
    }
    for (v = 0; v < part->vcount; v++) {
        int pn;
        for (pn = 0; pn < SOFT_PANELS; pn++) {
            int to = map[(size_t)v * SOFT_PANELS + pn];
            if (to < 0) continue;
            memcpy(verts + (size_t)to * 8, part->verts + (size_t)v * 8, 8 * sizeof(float));
            if (uv4) memcpy(uv4 + (size_t)to * 8, part->uv4 + (size_t)v * 8, 8 * sizeof(float));
            if (colors) memcpy(colors + (size_t)to * 2, part->colors + (size_t)v * 2, 2 * sizeof(uint32_t));
            if (bump) memcpy(bump + (size_t)to * 6, part->bump + (size_t)v * 6, 6 * sizeof(float));
        }
    }
    for (t = 0; t + 2 < part->icount; t += 3) {
        float c[3] = {0, 0, 0};
        int j, pn;
        for (j = 0; j < 3; j++)
            for (k = 0; k < 3; k++) c[k] += part->verts[(size_t)part->indices[t + j] * 8 + k] / 3.0f;
        pn = soft_panel_of(L, c);
        for (j = 0; j < 3; j++) idx[t + j] = (uint16_t)map[(size_t)part->indices[t + j] * SOFT_PANELS + pn];
    }
    free(map);
    track_scratch_free(part->verts);
    track_scratch_free(part->indices);
    track_scratch_free(part->uv4);
    track_scratch_free(part->colors);
    track_scratch_free(part->bump);
    part->verts = verts;
    part->indices = idx;
    part->uv4 = uv4;
    part->colors = colors;
    part->bump = bump;
    part->vcount = n;
    part->psplit = 1;
    return 1;
}

/* ---- The panels on their material (PORTING "Nothing hangs on nothing: pieces and panels without a support (port
   choice)") ----
   A panel is a cell of the piece's box: it may hold several groups of triangles that do not touch each other (a rear
   wing's upper and lower elements, joined only at the endplates of the panels at its ends), and a hinge's axis was the
   plate's middle along c, wherever the material is. The rF3's rear wing, its half hanging, folded about the air between
   its two elements (0.4 m apart in height): both left the kept half, and the elements of the middle panels, joined to
   nothing once the endplates had swung away, stayed in the air. The groups are now read at the model's load:
   - Each panel's triangles of the group's closest level that share a corner's place (within 0.2 mm) or touch
     (support_prepare's test: a corner within SUP_GAP of the other, an edge through it) make one group of triangles.
   - Two groups of neighbouring panels are joined where their triangles touch at the side between them (the cut by panel
     makes the halves of a triangle cut along the side share their corners): the heights of the points of touch along
     c, in spans (SOFT_SIDE_SPLIT apart: another element).
   - Each hinge runs on its material: the middle of the span of the join with the most points (with the groups that rest
     on the body first, support_panels: a wing folds about the element its pylons carry). A hinge no join crosses is
     apart; a panel no triangle lies in is empty; a panel's box is its triangles' (its corners on the ground).
   - The drawing: soft_settle. */
#define SOFT_SIDE_SPLIT 0.02f
#define SOFT_WELD_GRID 0.0002f

typedef struct GeoTri {
    const float *v[3];
    float lo[3], hi[3];
    int part, at, pan;
} GeoTri;

typedef struct GeoKey {
    int64_t key;
    int tri;
} GeoKey;

typedef struct GeoTouch {
    int h, x, y;
    float c;
} GeoTouch;

static int g_geo_axis;

static int geo_tri_cmp(const void *a, const void *b) {
    const GeoTri *x = a, *y = b;
    return x->lo[g_geo_axis] < y->lo[g_geo_axis] ? -1 : x->lo[g_geo_axis] > y->lo[g_geo_axis] ? 1 : 0;
}

static int geo_key_cmp(const void *a, const void *b) {
    const GeoKey *x = a, *y = b;
    if (x->key != y->key) return x->key < y->key ? -1 : 1;
    return x->tri - y->tri;
}

static int geo_touch_cmp(const void *a, const void *b) {
    const GeoTouch *x = a, *y = b;
    if (x->h != y->h) return x->h - y->h;
    if (x->x != y->x) return x->x - y->x;
    if (x->y != y->y) return x->y - y->y;
    return x->c < y->c ? -1 : x->c > y->c ? 1 : 0;
}

/* The hinge between panels p and q of the layout (neighbours in a row or a column), -1 none. */
static int soft_hinge_of(const SoftLayout *L, int p, int q) {
    int u0 = p % L->nu, v0 = p / L->nu, u1 = q % L->nu, v1 = q / L->nu;
    if (v0 == v1 && (u1 == u0 + 1 || u0 == u1 + 1)) return v0 * (L->nu - 1) + (u0 < u1 ? u0 : u1);
    if (u0 == u1 && (v1 == v0 + 1 || v0 == v1 + 1)) return L->nv * (L->nu - 1) + (v0 < v1 ? v0 : v1) * L->nu + u0;
    return -1;
}

/* Port tool (the log's load line): the hinges moved off the plate's middle, apart, the empty panels, the groups and joins
   read, the largest move, the groups that could not be told apart (more than SOFT_CLUSTERS or SOFT_LINKS: the panels
   alone, as before). */
static int g_hinge_moved, g_hinge_apart, g_panel_empty, g_geo_groups, g_geo_links, g_geo_plain;
static float g_hinge_most;
static uint64_t g_geo_us;

/* Each hinge's axis: the middle of the span of its joins with the most points, those whose groups rest on something
   first when it is known (sup: support_panels). */
void soft_group_axes(SoftGroup *gr, int sup) {
    SoftLayout *L = &gr->L;
    float mid = 0.5f * (L->lo[L->c] + L->hi[L->c]);
    int h, k, s, nh = L->nv * (L->nu - 1) + (L->nv - 1) * L->nu;
    for (h = 0; h < nh; h++) {
        int best = -1;
        float bc = mid;
        for (k = 0; k < gr->nlink; k++) {
            const SoftLink *lk = &gr->link[k];
            int on = sup ? (gr->clu_sup[lk->a] != 0) + (gr->clu_sup[lk->b] != 0) : 0;
            if (lk->h != h) continue;
            for (s = 0; s < lk->ns; s++) {
                int score = on * 1000000 + lk->n[s];
                float c = 0.5f * (lk->lo[s] + lk->hi[s]);
                if (score > best || (score == best && fabsf(c - mid) < fabsf(bc - mid))) {
                    best = score;
                    bc = c;
                }
            }
        }
        L->hc[h] = bc;
    }
}

/* soft_group_geometry's work: the closest level's triangles, their corners' keys and their touches, the union of the
   triangles into groups. */
typedef struct GeoWork {
    SoftGroup *gr;
    SoftLayout *L;
    GeoTri *tr;
    GeoKey *keys;
    GeoTouch *tc;
    int *par, *clu, *big, *percl;
    size_t n, cap, nt, tcap;
    unsigned used, linked; /* the panels used; the hinges joined */
    int nh, np, nc;        /* the hinges, the panels, the groups */
    float lodmin, mid;
} GeoWork;

/* The triangles of the closest level (every level's: the panels used); 0 without memory. */
static int geo_triangles(GeoWork *g) {
    SoftGroup *gr = g->gr;
    SoftLayout *L = g->L;
    int p, t, k;
    size_t j;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->instance != gr->inst || part->scene || !part->verts || !part->indices || part->corner || part->susp) continue;
        for (t = 0; t + 2 < part->icount; t += 3) {
            float c[3] = {0, 0, 0};
            int pn;
            for (j = 0; j < 3; j++)
                for (k = 0; k < 3; k++) c[k] += part->verts[(size_t)part->indices[t + (int)j] * 8 + k] / 3.0f;
            pn = soft_panel_of(L, c);
            g->used |= 1u << pn;
            if (part->lod_in != g->lodmin) continue;
            if (g->n >= g->cap) {
                size_t ncap = g->cap ? 2 * g->cap : 256;
                GeoTri *grown = realloc(g->tr, ncap * sizeof(GeoTri));
                if (!grown) return 0;
                g->tr = grown;
                g->cap = ncap;
            }
            for (k = 0; k < 3; k++) {
                g->tr[g->n].lo[k] = 1e30f;
                g->tr[g->n].hi[k] = -1e30f;
            }
            for (j = 0; j < 3; j++) {
                g->tr[g->n].v[j] = part->verts + (size_t)part->indices[t + (int)j] * 8;
                for (k = 0; k < 3; k++) {
                    if (g->tr[g->n].v[j][k] < g->tr[g->n].lo[k]) g->tr[g->n].lo[k] = g->tr[g->n].v[j][k];
                    if (g->tr[g->n].v[j][k] > g->tr[g->n].hi[k]) g->tr[g->n].hi[k] = g->tr[g->n].v[j][k];
                }
            }
            g->tr[g->n].part = p;
            g->tr[g->n].at = t;
            g->tr[g->n].pan = pn;
            g->n++;
        }
    }
    return 1;
}

/* Triangles that touch: in one panel one group; across a hinge's side a join (its point's height); 0 without memory. */
static int geo_touches(GeoWork *g) {
    SoftLayout *L = g->L;
    size_t i, j;
    for (i = 0; i < g->n; i++) {
        for (j = i + 1; j < g->n && g->tr[j].lo[L->a] <= g->tr[i].hi[L->a] + SUP_GAP; j++) {
            float at[3];
            int hh = -1;
            if (g->tr[j].lo[L->b] > g->tr[i].hi[L->b] + SUP_GAP || g->tr[i].lo[L->b] > g->tr[j].hi[L->b] + SUP_GAP || g->tr[j].lo[L->c] > g->tr[i].hi[L->c] + SUP_GAP ||
                g->tr[i].lo[L->c] > g->tr[j].hi[L->c] + SUP_GAP)
                continue;
            if (g->tr[i].pan == g->tr[j].pan) {
                if (union_find_root(g->par, (int)i) == union_find_root(g->par, (int)j)) continue;
            } else if ((hh = soft_hinge_of(L, g->tr[i].pan, g->tr[j].pan)) < 0) {
                continue;
            }
            if (!sup_tris_touch(g->tr[i].v, g->tr[j].v, at)) continue;
            if (hh < 0) {
                g->par[union_find_root(g->par, (int)i)] = union_find_root(g->par, (int)j);
                continue;
            }
            if (g->nt >= g->tcap) {
                size_t ncap = g->tcap ? 2 * g->tcap : 256;
                GeoTouch *grown = realloc(g->tc, ncap * sizeof(GeoTouch));
                if (!grown) return 0;
                g->tc = grown;
                g->tcap = ncap;
            }
            g->tc[g->nt].h = hh;
            g->tc[g->nt].x = (int)i;
            g->tc[g->nt].y = (int)j;
            g->tc[g->nt].c = at[L->c];
            g->nt++;
        }
    }
    return 1;
}

/* The groups' boxes, and the joins of each hinge between two groups; 0 when there are too many joins to tell apart. */
static int geo_join_groups(GeoWork *g) {
    SoftGroup *gr = g->gr;
    size_t i, j;
    int k, ok = 1;
    GeoTouch *tc = g->tc;
    for (i = 0; i < g->n; i++) {
        int c = g->clu[union_find_root(g->par, (int)i)];
        g->clu[i] = c;
        for (k = 0; k < 3; k++) {
            if (g->tr[i].lo[k] < gr->clu_lo[c][k]) gr->clu_lo[c][k] = g->tr[i].lo[k];
            if (g->tr[i].hi[k] > gr->clu_hi[c][k]) gr->clu_hi[c][k] = g->tr[i].hi[k];
        }
    }
    /* The joins: each pair of groups across a hinge, its heights in spans. */
    for (i = 0; i < g->nt; i++) {
        int a = g->clu[tc[i].x], b = g->clu[tc[i].y];
        tc[i].x = a < b ? a : b;
        tc[i].y = a < b ? b : a;
    }
    qsort(tc, g->nt, sizeof(GeoTouch), geo_touch_cmp);
    for (i = 0; i < g->nt && ok; i = j) {
        SoftLink *lk;
        size_t s0, s1;
        for (j = i; j < g->nt && tc[j].h == tc[i].h && tc[j].x == tc[i].x && tc[j].y == tc[i].y; j++) {}
        if (gr->nlink >= SOFT_LINKS) {
            ok = 0;
            break;
        }
        lk = &gr->link[gr->nlink++];
        memset(lk, 0, sizeof(*lk));
        lk->h = (unsigned char)tc[i].h;
        lk->a = (unsigned char)tc[i].x;
        lk->b = (unsigned char)tc[i].y;
        g->linked |= 1u << tc[i].h;
        for (s0 = i; s0 < j; s0 = s1) {
            int cnt;
            for (s1 = s0 + 1; s1 < j && tc[s1].c - tc[s1 - 1].c <= SOFT_SIDE_SPLIT; s1++) {}
            cnt = (int)(s1 - s0);
            if (lk->ns < SOFT_LINK_SPANS) {
                lk->lo[lk->ns] = tc[s0].c;
                lk->hi[lk->ns] = tc[s1 - 1].c;
                lk->n[lk->ns] = cnt;
                lk->ns++;
            } else {
                /* The smallest span gives way. */
                int s, low = 0;
                for (s = 1; s < SOFT_LINK_SPANS; s++)
                    if (lk->n[s] < lk->n[low]) low = s;
                if (cnt > lk->n[low]) {
                    lk->lo[low] = tc[s0].c;
                    lk->hi[low] = tc[s1 - 1].c;
                    lk->n[low] = cnt;
                }
            }
        }
    }
    return ok;
}

/* Each panel's box: its groups'. */
static void geo_panel_boxes(GeoWork *g) {
    SoftGroup *gr = g->gr;
    SoftLayout *L = g->L;
    int p, k;
    for (p = 0; p < g->np; p++) {
        int any = 0;
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (k = 0; k < g->nc; k++) {
            int e;
            if (gr->clu_pan[k] != p) continue;
            any = 1;
            for (e = 0; e < 3; e++) {
                if (gr->clu_lo[k][e] < lo[e]) lo[e] = gr->clu_lo[k][e];
                if (gr->clu_hi[k][e] > hi[e]) hi[e] = gr->clu_hi[k][e];
            }
        }
        if (any) {
            memcpy(L->blo[p], lo, sizeof(lo));
            memcpy(L->bhi[p], hi, sizeof(hi));
        }
    }
}

/* Until what they touch is read (support_panels): the groups the joins do not tie to those of the panels its mounts
   hold on its car rest on themselves (as the model has them). */
static void geo_self_groups(GeoWork *g) {
    SoftGroup *gr = g->gr;
    SoftLayout *L = g->L;
    int k;
    unsigned reach = 0, grow;
    int half = L->nu / 2;
    for (k = 0; k < g->nc; k++) {
        int col = gr->clu_pan[k] % L->nu;
        if (!gr->wing || col == half - 1 || col == half) reach |= 1u << k;
    }
    do {
        grow = reach;
        for (k = 0; k < gr->nlink; k++) {
            if (grow >> gr->link[k].a & 1u) grow |= 1u << gr->link[k].b;
            if (grow >> gr->link[k].b & 1u) grow |= 1u << gr->link[k].a;
        }
        if (grow == reach) break;
        reach = grow;
    } while (1);
    gr->clu_self = ~reach & (g->nc >= 32 ? 0xFFFFFFFFu : (1u << g->nc) - 1u);
}

/* Each vertex's group at the closest level: its triangles'; 0 without memory. */
static int geo_vertex_groups(GeoWork *g) {
    SoftGroup *gr = g->gr;
    size_t i, j;
    int p, k;
    g->big = malloc((size_t)g->np * sizeof(int));
    g->percl = calloc((size_t)g->nc, sizeof(int));
    if (!g->big || !g->percl) return 0;
    for (i = 0; i < g->n; i++) g->percl[g->clu[i]]++;
    for (p = 0; p < g->np; p++) {
        g->big[p] = 0xFF;
        for (k = 0; k < g->nc; k++)
            if (gr->clu_pan[k] == p && (g->big[p] == 0xFF || g->percl[k] > g->percl[g->big[p]])) g->big[p] = k;
    }
    for (i = 0; i < g->n; i++) {
        SpinPart *part = &g_parts[g->tr[i].part];
        if (!part->scl) {
            part->scl = malloc((size_t)part->vcount);
            if (!part->scl) continue;
            memset(part->scl, 0xFF, (size_t)part->vcount);
        }
        for (j = 0; j < 3; j++) part->scl[part->indices[g->tr[i].at + (int)j]] = (uint8_t)g->clu[i];
    }
    return 1;
}

/* Each vertex's group at the other levels: the nearest vertex's of the closest level in its panel (cells of 5 cm
   around it), else its panel's largest group. */
static void geo_other_levels(GeoWork *g) {
    SoftGroup *gr = g->gr;
    SoftLayout *L = g->L;
    int p, t, k;
    size_t j;
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        int v;
        if (part->instance != gr->inst || part->scene || !part->verts || !part->indices || part->corner || part->susp || part->lod_in == g->lodmin) continue;
        if (!part->scl && !(part->scl = malloc((size_t)part->vcount))) continue;
        /* Each vertex's panel first: its triangles' (scl holds it for now). */
        for (v = 0; v < part->vcount; v++) part->scl[v] = (uint8_t)soft_panel_of(L, part->verts + (size_t)v * 8);
        for (t = 0; t + 2 < part->icount; t += 3) {
            float c[3] = {0, 0, 0};
            int pn;
            for (j = 0; j < 3; j++)
                for (k = 0; k < 3; k++) c[k] += part->verts[(size_t)part->indices[t + (int)j] * 8 + k] / 3.0f;
            pn = soft_panel_of(L, c);
            for (j = 0; j < 3; j++) part->scl[part->indices[t + (int)j]] = (uint8_t)pn;
        }
        for (v = 0; v < part->vcount; v++) {
            const float *x = part->verts + (size_t)v * 8;
            int pn = part->scl[v], dx, dy, dz, bestc = -1;
            float bd = 1e30f;
            for (dx = -1; dx <= 1; dx++) {
                for (dy = -1; dy <= 1; dy++) {
                    for (dz = -1; dz <= 1; dz++) {
                        int64_t q0 = ((int64_t)floorf(x[0] / 0.05f) + dx) & 0xFFFFF, q1 = ((int64_t)floorf(x[1] / 0.05f) + dy) & 0xFFFFF,
                                q2 = ((int64_t)floorf(x[2] / 0.05f) + dz) & 0xFFFFF, key = (int64_t)pn << 60 | q0 << 40 | q1 << 20 | q2;
                        size_t lo = 0, hi = 3 * g->n, r;
                        while (lo < hi) {
                            size_t m = (lo + hi) / 2;
                            if (g->keys[m].key < key) lo = m + 1;
                            else hi = m;
                        }
                        for (r = lo; r < 3 * g->n && g->keys[r].key == key; r++) {
                            const float *y = g->tr[g->keys[r].tri / 3].v[g->keys[r].tri % 3];
                            float d = (x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2]);
                            if (d < bd) {
                                bd = d;
                                bestc = g->clu[g->keys[r].tri / 3];
                            }
                        }
                    }
                }
            }
            part->scl[v] = (uint8_t)(bestc >= 0 ? bestc : pn < g->np ? g->big[pn] : 0xFF);
        }
    }
}

/* The group's triangles, their groups, joins, boxes and the hinges' axes; each vertex's group (the parts of the other
   levels: the group of the nearest vertex of the closest level in its panel). */
static void soft_group_geometry(SoftGroup *gr) {
    GeoWork g = {.gr = gr, .L = &gr->L, .lodmin = 1e30f};
    SoftLayout *L = g.L;
    size_t i, j;
    int p, k, h, ok = 1;
    g.mid = 0.5f * (L->lo[L->c] + L->hi[L->c]);
    g.nh = L->nv * (L->nu - 1) + (L->nv - 1) * L->nu;
    g.np = L->nu * L->nv;
    gr->nclu = gr->nlink = 0;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->instance == gr->inst && !part->scene && part->verts && part->indices && !part->corner && !part->susp && part->lod_in < g.lodmin)
            g.lodmin = part->lod_in;
    }
    if (!geo_triangles(&g)) goto out;
    L->empty = ~g.used & ((1u << g.np) - 1u);
    if (!g.n) goto out;
    g_geo_axis = L->a;
    qsort(g.tr, g.n, sizeof(GeoTri), geo_tri_cmp);
    g.par = malloc(g.n * sizeof(int));
    g.keys = malloc(3 * g.n * sizeof(GeoKey));
    if (!g.par || !g.keys) goto out;
    for (i = 0; i < g.n; i++) g.par[i] = (int)i;
    /* Corners at one place in one panel: one group. */
    for (i = 0; i < g.n; i++) {
        for (j = 0; j < 3; j++) {
            int64_t q0 = (int64_t)floorf(g.tr[i].v[j][0] / SOFT_WELD_GRID + 0.5f) & 0xFFFFF, q1 = (int64_t)floorf(g.tr[i].v[j][1] / SOFT_WELD_GRID + 0.5f) & 0xFFFFF,
                    q2 = (int64_t)floorf(g.tr[i].v[j][2] / SOFT_WELD_GRID + 0.5f) & 0xFFFFF;
            g.keys[3 * i + j].key = (int64_t)g.tr[i].pan << 60 | q0 << 40 | q1 << 20 | q2;
            g.keys[3 * i + j].tri = (int)i;
        }
    }
    qsort(g.keys, 3 * g.n, sizeof(GeoKey), geo_key_cmp);
    for (i = 1; i < 3 * g.n; i++) {
        if (g.keys[i].key == g.keys[i - 1].key) {
            int a = union_find_root(g.par, g.keys[i].tri), b = union_find_root(g.par, g.keys[i - 1].tri);
            if (a != b) g.par[a] = b;
        }
    }
    /* Triangles that touch: in one panel one group; across a hinge's side a join (its point's height). */
    if (!geo_touches(&g)) goto out;
    /* The groups: within SOFT_CLUSTERS (else the panels alone, as before). */
    g.clu = malloc(g.n * sizeof(int));
    if (!g.clu) goto out;
    for (i = 0; i < g.n; i++) g.clu[i] = -1;
    for (i = 0; i < g.n; i++) {
        int r = union_find_root(g.par, (int)i);
        if (g.clu[r] < 0) {
            if (g.nc >= SOFT_CLUSTERS) {
                ok = 0;
                break;
            }
            g.clu[r] = g.nc;
            gr->clu_pan[g.nc] = (unsigned char)g.tr[i].pan;
            for (k = 0; k < 3; k++) {
                gr->clu_lo[g.nc][k] = 1e30f;
                gr->clu_hi[g.nc][k] = -1e30f;
            }
            g.nc++;
        }
    }
    if (ok) ok = geo_join_groups(&g);
    if (!ok) {
        /* Too many groups or joins to tell apart: the panels alone, every hinge joined at the plate's middle. */
        gr->nclu = gr->nlink = 0;
        g_geo_plain++;
        goto out;
    }
    gr->nclu = g.nc;
    g_geo_groups += g.nc;
    g_geo_links += gr->nlink;
    /* Each panel's box: its groups'. */
    geo_panel_boxes(&g);
    L->apart = ~g.linked & ((1u << g.nh) - 1u);
    soft_group_axes(gr, 0);
    geo_self_groups(&g);
    for (h = 0; h < g.nh; h++) {
        float d = fabsf(L->hc[h] - g.mid);
        g_hinge_apart += (int)(L->apart >> h & 1u);
        if (d > 0.002f) g_hinge_moved++;
        if (d > g_hinge_most) g_hinge_most = d;
    }
    for (p = 0; p < g.np; p++) g_panel_empty += (int)(L->empty >> p & 1u);
    /* Each vertex's group: its triangles' at the closest level; at the others the nearest vertex's of the closest level in
       its panel (cells of 5 cm around it), else its panel's largest group. */
    if (!geo_vertex_groups(&g)) goto out;
    /* The closest level's corners by cell of 5 cm and panel (for the other levels). */
    for (i = 0; i < g.n; i++) {
        for (j = 0; j < 3; j++) {
            const float *v = g.tr[i].v[j];
            int64_t q0 = (int64_t)floorf(v[0] / 0.05f) & 0xFFFFF, q1 = (int64_t)floorf(v[1] / 0.05f) & 0xFFFFF, q2 = (int64_t)floorf(v[2] / 0.05f) & 0xFFFFF;
            g.keys[3 * i + j].key = (int64_t)g.tr[i].pan << 60 | q0 << 40 | q1 << 20 | q2;
            g.keys[3 * i + j].tri = (int)(3 * i + j);
        }
    }
    qsort(g.keys, 3 * g.n, sizeof(GeoKey), geo_key_cmp);
    geo_other_levels(&g);
out:
    free(g.tr);
    free(g.keys);
    free(g.tc);
    free(g.par);
    free(g.clu);
    free(g.big);
    free(g.percl);
}

/* The model's groups, their panels and each of their vertices' panels, read at the model's load before its CPU meshes
   are let go (they are kept for these). With split, a part not yet cut by panel is cut: 1 when one was (the
   deformation's tables are then made again on the parts cut, and this is called again). */
int soft_prepare(int split) {
    int i, p, v, k, cut = 0, parts = 0, v0 = 0, v1 = 0, t0 = 0, t1 = 0;
    soft_model_free(g_m);
    g_hinge_moved = g_hinge_apart = g_panel_empty = g_geo_groups = g_geo_links = g_geo_plain = 0;
    g_geo_us = 0;
    g_hinge_most = 0;
    g_soft_moves = port_on(PORT_SOFT_PIECES);
    if ((!g_soft_moves && !port_on(PORT_PART_AIR_TEAR)) || g_variant != VARIANT_RACE) return 0;
    g_soft_rule.freq = port_value(PORT_SOFT_HINGE_FREQUENCY);
    g_soft_rule.damp = port_value(PORT_SOFT_HINGE_DAMPING);
    g_soft_rule.yield = port_value(PORT_SOFT_HINGE_YIELD) * 0.017453293f;
    g_soft_rule.brk = port_value(PORT_SOFT_HINGE_BREAK) * 0.017453293f;
    for (i = 0; i < g_inst_count; i++) {
        const SpinInstance *in = &g_inst[i];
        SoftGroup g;
        float area[3] = {0, 0, 0};
        int follower = 0, any = 0;
        memset(&g, 0, sizeof(g));
        g.inst = i;
        g.bit = in->piece >= 4 && in->piece < PHYS_GONE_N ? in->piece : -1;
        for (k = 0; k < 3; k++) {
            g.lo[k] = 1e30f;
            g.hi[k] = -1e30f;
        }
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            int t;
            if (part->instance != i || part->scene || !part->verts || part->vcount <= 0 || part->corner || part->susp) continue;
            if (part->dent == DENT_FLEX || part->dent == DENT_RIGID) follower = 1;
            any = 1;
            for (v = 0; v < part->vcount; v++) {
                for (k = 0; k < 3; k++) {
                    float x = part->verts[(size_t)v * 8 + k];
                    if (x < g.lo[k]) g.lo[k] = x;
                    if (x > g.hi[k]) g.hi[k] = x;
                }
            }
            /* The faces' areas along each axis: the plate's normal. */
            for (t = 0; part->indices && t + 2 < part->icount; t += 3) {
                const float *a = part->verts + (size_t)part->indices[t] * 8, *b = part->verts + (size_t)part->indices[t + 1] * 8,
                            *c = part->verts + (size_t)part->indices[t + 2] * 8;
                float e1[3], e2[3];
                for (k = 0; k < 3; k++) {
                    e1[k] = b[k] - a[k];
                    e2[k] = c[k] - a[k];
                }
                area[0] += fabsf(e1[1] * e2[2] - e1[2] * e2[1]);
                area[1] += fabsf(e1[2] * e2[0] - e1[0] * e2[2]);
                area[2] += fabsf(e1[0] * e2[1] - e1[1] * e2[0]);
            }
        }
        if (!any) continue;
        /* A follower of the body that is not small (a bumper, a front clip; a lamp or a mirror stays whole), with the
           panels moving only. */
        if (g.bit < 0) {
            float d = 0;
            for (k = 0; k < 3; k++) d += (g.hi[k] - g.lo[k]) * (g.hi[k] - g.lo[k]);
            if (!g_soft_moves || !follower || in->light != LIGHT_NONE || d < 0.36f) continue;
        }
        g.wing = g.bit == 4 || g.bit == 5;
        soft_layout(&g.L, g.lo, g.hi, area);
        /* The hinges on their material, once its parts are cut by panel (the panels moving only). */
        if (g_soft_moves) {
            int whole = 1;
            for (p = 0; split && p < g_part_count; p++) {
                const SpinPart *part = &g_parts[p];
                if (part->instance == i && !part->scene && part->verts && part->vcount > 0 && !part->corner && !part->susp && !part->psplit) whole = 0;
            }
            if (whole) {
                uint64_t t0 = prof_now();
                soft_group_geometry(&g);
                g_geo_us += prof_now() - t0;
            }
        }
        {
            SoftGroup *grown = realloc(g_m->sg, (size_t)(g_m->sg_n + 1) * sizeof(SoftGroup));
            if (!grown) break;
            g_m->sg = grown;
            g_m->sg[g_m->sg_n] = g;
        }
        for (p = 0; p < g_part_count; p++) {
            SpinPart *part = &g_parts[p];
            int t;
            if (part->instance != i || part->scene || !part->verts || part->vcount <= 0 || part->corner || part->susp) continue;
            if (split && !part->psplit) {
                v0 += part->vcount;
                t0 += part->icount / 3;
                if (soft_clip_part(part, &g.L)) cut = 1;
                if (soft_split_part(part, &g.L)) cut = 1;
                v1 += part->vcount;
                t1 += part->icount / 3;
                parts++;
            }
            if (cut) continue;
            part->sw = malloc((size_t)part->vcount * sizeof(uint32_t));
            if (!part->sw) continue;
            /* Each vertex's own panel; its triangles' (one, once cut); its distance to the sides between them. */
            for (v = 0; v < part->vcount; v++) {
                int at = soft_panel_of(&g.L, part->verts + (size_t)v * 8);
                part->sw[v] = soft_word(at, at, 0, 0.0f);
            }
            for (t = 0; part->indices && t + 2 < part->icount; t += 3) {
                float c[3] = {0, 0, 0};
                int j, pn;
                for (j = 0; j < 3; j++)
                    for (k = 0; k < 3; k++) c[k] += part->verts[(size_t)part->indices[t + j] * 8 + k] / 3.0f;
                pn = soft_panel_of(&g.L, c);
                for (j = 0; j < 3; j++) {
                    uint32_t *w = &part->sw[part->indices[t + j]];
                    int at = (int)(*w & 15u);
                    unsigned need = soft_hinges_between(&g.L, at, pn);
                    *w = soft_word(at, pn, need, soft_side_distance(&g.L, need, part->verts + (size_t)part->indices[t + j] * 8));
                }
            }
            part->soft = (int16_t)(g_m->sg_n + 1);
        }
        g_m->sg_n++;
    }
    if (cut) {
        /* Port tool (log): what the cut by panel added. */
        char line[200];
        snprintf(line, sizeof(line), "soft pieces: %d groups, %d parts cut by panel: %d vertices to %d, %d triangles to %d", g_m->sg_n, parts, v0, v1, t0,
                 t1);
        glview_log(line);
    } else if (g_soft_moves && g_m->sg_n > 0) {
        /* Port tool (log): the groups of triangles and the hinges on their material (soft_group_geometry). */
        char line[320];
        snprintf(line, sizeof(line),
                 "soft pieces: %d groups of triangles, %d joins (%d pieces the panels alone); hinges on their material: %d moved off the plate's "
                 "middle (at most %.3f m), %d apart, %d panels empty; %.1f ms",
                 g_geo_groups, g_geo_links, g_geo_plain, g_hinge_moved, (double)g_hinge_most, g_hinge_apart, g_panel_empty, (double)g_geo_us / 1000.0);
        glview_log(line);
    }
    return cut;
}

SoftCar *soft_car(DentCar *dc, int make) {
    SoftCar *sc;
    int k;
    if (!dc || g_m->sg_n <= 0) return 0;
    sc = dc->soft;
    if (sc && (sc->groups != g_m->sg_n || sc->parts != g_part_count)) {
        soft_car_free(sc);
        dc->soft = sc = 0;
    }
    if (sc || !make) return sc;
    sc = calloc(1, sizeof(SoftCar));
    if (!sc) return 0;
    sc->groups = g_m->sg_n;
    sc->parts = g_part_count;
    for (k = 0; k < SOFT_KINDS; k++) {
        sc->st[k] = calloc((size_t)sc->groups, sizeof(SoftState *));
        sc->v[k] = calloc((size_t)sc->parts, sizeof(float *));
        sc->vbo[k] = calloc((size_t)sc->parts, sizeof(unsigned));
        sc->wv[k] = calloc((size_t)sc->parts, sizeof(unsigned));
        if (!sc->st[k] || !sc->v[k] || !sc->vbo[k] || !sc->wv[k]) {
            soft_car_free(sc);
            return 0;
        }
    }
    dc->soft = sc;
    return sc;
}

/* The group's state of that kind (SOFT_*), made (at rest, held at its mounts) when asked: a piece's object from the
   piece as it was on its car when it was knocked off. */
static SoftState *soft_state(SoftCar *sc, int g, int make, int kind) {
    SoftState **at = &sc->st[kind][g], *s = *at;
    if (s || !make) return s;
    s = calloc(1, sizeof(SoftState));
    if (!s) return 0;
    if (kind == SOFT_OBJECT && sc->st[SOFT_CAR][g]) {
        *s = *sc->st[SOFT_CAR][g];
        s->frame = 0;
    } else {
        soft_build(&s->b, &g_m->sg[g].L);
        memset(s->clu_body, CLU_OWN, sizeof(s->clu_body));
    }
    s->ver = 1;
    *at = s;
    return s;
}

/* The mounts of a group's panels in its mode: a wing's middle columns or every panel of another piece; the kept half of a
   hanging piece (its loose crease weak: the half swings on it); every panel (weakly, env.hold) of a knocked off piece or
   of a half's object. */
/* The panels a group's mounts hold in a mode (0 on its mounts, 1 / 2 hanging from its high / low half, 3 and 4 an
   object: all of them, weakly). */
static unsigned soft_mounts(const SoftGroup *g, int mode) {
    unsigned m = 0;
    int n, half = g->L.nu / 2;
    for (n = 0; n < g->L.nu * g->L.nv; n++) {
        int i = n % g->L.nu, mount = g->wing ? (i == half - 1 || i == half) : 1;
        if (mode == 1) mount = g->wing ? i == half : i >= half;
        if (mode == 2) mount = g->wing ? i == half - 1 : i < half;
        if (mode >= 3) mount = 1;
        if (mount) m |= 1u << n;
    }
    return m;
}

static void soft_holds(SoftState *s, const SoftGroup *g) {
    SoftBody *b = &s->b;
    unsigned crease = soft_half_hinges(&b->L), mounts = soft_mounts(g, s->mode);
    int n, h;
    for (n = 0; n < b->np; n++) b->hold[n] = n < b->ng && (mounts >> n & 1u) && !(b->loose >> n & 1u) ? 1.0f : 0.0f;
    for (h = 0; h < b->nh; h++) b->hk[h] = (s->mode == 1 || s->mode == 2) && (crease >> h & 1u) ? 0.02f : 1.0f;
    /* A piece's object (or a half's) is held at its middle (soft_anchors), its mounts weakly: a hinge may break there. */
    if (s->mode >= 3) b->anchor = 0;
}

/* The pieces knocked off the car drawn and its halves torn off now (spin_car_soft's arguments): what still holds. */
static unsigned g_sup_gone, g_sup_cut;

/* ~Part Needs A Support: the groups of triangles of group g on its car that rest on what holds them now
   (SoftGroup.clu_sup: the body, a piece's half still on the car) in a panel its mounts hold in the mode (soft_mounts: a
   group that touches the body in a panel nothing holds holds nothing); 0 when the model gave nothing. PORTING "Nothing
   hangs on nothing: pieces and panels without a support (port choice)". */
static unsigned soft_clu_anchors(const SoftGroup *gr, int mode) {
    unsigned on = PHYS_SUP_BODY, a = 0, mounts = soft_mounts(gr, mode);
    int i, k;
    if (!gr->pan_ok || gr->nclu <= 0) return 0;
    for (i = 0; i < PHYS_PARTS; i++) {
        unsigned cut = g_sup_cut >> (2 * i) & 3u;
        if (g_sup_gone >> (4 + i) & 1u) continue;
        if (cut != 1) on |= PHYS_SUP_BIT(i, 0);
        if (cut != 2) on |= PHYS_SUP_BIT(i, 1);
    }
    for (k = 0; k < gr->nclu; k++)
        if ((gr->clu_sup[k] & on) && (mounts >> gr->clu_pan[k] & 1u)) a |= 1u << k;
    return a;
}

/* The panels that hold those groups (SoftBody.anchor: where a hinge may break). */
static unsigned soft_geo_anchors(const SoftGroup *gr, int mode) {
    unsigned a = soft_clu_anchors(gr, mode), pan = 0;
    int k;
    for (k = 0; k < gr->nclu; k++)
        if (a >> k & 1u) pan |= 1u << gr->clu_pan[k];
    return pan & ~gr->L.empty;
}

/* Whether group g at rest on its car (no state made) has a group of triangles its anchors no longer reach through the
   joins (a piece it rested on knocked off): then its state is made, and that group comes off. The groups that rest on
   themselves (clu_self) ride with their panels. */
static int soft_unheld(const SoftGroup *gr) {
    unsigned reach = soft_clu_anchors(gr, 0), grow, all = (gr->nclu >= 32 ? 0xFFFFFFFFu : (1u << gr->nclu) - 1u) & ~gr->clu_self;
    int k;
    if (!reach) return 0;
    do {
        grow = reach;
        for (k = 0; k < gr->nlink; k++) {
            const SoftLink *lk = &gr->link[k];
            if (grow >> lk->a & 1u) grow |= 1u << lk->b;
            if (grow >> lk->b & 1u) grow |= 1u << lk->a;
        }
        if (grow == reach) break;
        reach = grow;
    } while (1);
    return (all & ~reach) != 0;
}

/* The simulation's half torn off (1 low, 2 high, 0 none) on the piece: its panels gone, its crease broken. */
static void soft_cut(SoftState *s, int cut) {
    if (s->cut == cut) return;
    s->cut = cut;
    if (cut) {
        /* (A panel that already came off stays where it fell.) */
        s->b.gone |= soft_half_panels(&s->b.L, cut) & ~s->b.loose;
        s->b.broken |= soft_half_hinges(&s->b.L);
    }
    s->b.quiet = 0;
    s->ver++;
}

/* Part p drawn from its group's state of that kind (SOFT_*): each vertex its dented place carried by its panel (by two,
   welded across a fold), its normal turned; a vertex of a panel gone at its panel's middle (its triangles have no area);
   a panel come off where it is in the world, brought into the frame drawn now. */
static void soft_write_part(DentCar *dc, SoftCar *sc, int p, int kind) {
    SpinPart *part = &g_parts[p];
    const SoftState *s = sc->st[kind][part->soft - 1];
    const SoftGroup *gr = &g_m->sg[part->soft - 1];
    float m[SOFT_BODIES][9], tr[SOFT_BODIES][3], *out, **keep = &sc->v[kind][p];
    unsigned *buf = &sc->vbo[kind][p];
    const float *base;
    GmtPrim prim;
    size_t bytes;
    uint8_t *data;
    int v, k, n;
    if (!part->sw || !part->verts) return;
    if (!*keep && !(*keep = malloc((size_t)part->vcount * 8 * sizeof(float)))) return;
    for (n = 0; n < s->b.np; n++) {
        soft_pose(&s->b, n, m[n], tr[n]);
        if ((s->b.loose >> n & 1u) && s->fon) {
            /* The world's pose into the frame's: x -> R (x - fp), M -> R M (R's rows the frame's axes, fr). */
            float mw[9], tw[3];
            int i, j;
            memcpy(mw, m[n], sizeof(mw));
            for (i = 0; i < 3; i++) tw[i] = tr[n][i] - s->fp[i];
            for (i = 0; i < 3; i++) {
                tr[n][i] = s->fr[3 * i] * tw[0] + s->fr[3 * i + 1] * tw[1] + s->fr[3 * i + 2] * tw[2];
                for (j = 0; j < 3; j++) m[n][3 * i + j] = s->fr[3 * i] * mw[j] + s->fr[3 * i + 1] * mw[3 + j] + s->fr[3 * i + 2] * mw[6 + j];
            }
        }
    }
    base = dent_verts(dc, p);
    out = *keep;
    for (v = 0; v < part->vcount; v++) {
        const float *x = base + (size_t)v * 8;
        float *o = out + (size_t)v * 8, d[3], f;
        int at, tri, j = soft_carrier(&s->b, part->sw[v], &at, &tri, &f), q, cl = part->scl ? part->scl[v] : CLU_OWN;
        if (cl < gr->nclu && s->clu_body[cl] != CLU_OWN) {
            /* Its group came off alone: carried by its own body (none here: at its panel's middle, no area). */
            int bd = s->clu_body[cl];
            if (bd == CLU_AWAY || bd >= s->b.np || (s->b.gone >> bd & 1u)) {
                memcpy(o, tr[tri], 3 * sizeof(float));
                memcpy(o + 3, x + 3, 5 * sizeof(float));
                continue;
            }
            j = bd;
        } else if (s->b.gone >> tri & 1u) {
            memcpy(o, tr[tri], 3 * sizeof(float));
            memcpy(o + 3, x + 3, 5 * sizeof(float));
            continue;
        }
        for (k = 0; k < 6; k++) o[k] = 0;
        for (q = 0; q < 2; q++) {
            int pn = j >= 0 ? j : q ? tri : at;
            float wq = j >= 0 ? (q ? 0.0f : 1.0f) : q ? f : 1.0f - f;
            if (!(wq > 0.0f)) continue;
            for (k = 0; k < 3; k++) d[k] = x[k] - s->b.c0[pn][k];
            for (k = 0; k < 3; k++) {
                o[k] += wq * (tr[pn][k] + m[pn][3 * k] * d[0] + m[pn][3 * k + 1] * d[1] + m[pn][3 * k + 2] * d[2]);
                o[3 + k] += wq * (m[pn][3 * k] * x[3] + m[pn][3 * k + 1] * x[4] + m[pn][3 * k + 2] * x[5]);
            }
        }
        if (j < 0) {
            float l = sqrtf(o[3] * o[3] + o[4] * o[4] + o[5] * o[5]);
            if (l > 1.0e-6f)
                for (k = 3; k < 6; k++) o[k] /= l;
        }
        o[6] = x[6];
        o[7] = x[7];
    }
    if (g_soft_measure && part->indices) {
        int t, e;
        for (t = 0; t + 2 < part->icount; t += 3) {
            int i0, i1;
            float f0;
            if (s->b.gone >> (part->sw[part->indices[t]] >> 4 & 15u) & 1u) continue;
            for (e = 0; e < 3; e++) {
                int va = part->indices[t + e], vb = part->indices[t + (e + 1) % 3];
                const float *a0 = base + (size_t)va * 8, *b0 = base + (size_t)vb * 8, *a1 = out + (size_t)va * 8, *b1 = out + (size_t)vb * 8;
                float l0 = 0, l1 = 0, r;
                int ca = soft_carrier(&s->b, part->sw[va], &i0, &i1, &f0), cb = soft_carrier(&s->b, part->sw[vb], &i0, &i1, &f0);
                for (k = 0; k < 3; k++) {
                    l0 += (a0[k] - b0[k]) * (a0[k] - b0[k]);
                    l1 += (a1[k] - b1[k]) * (a1[k] - b1[k]);
                }
                l0 = sqrtf(l0);
                l1 = sqrtf(l1);
                if (!(l0 > 0.002f)) continue;
                r = l1 / l0 - 1.0f;
                g_soft_edges.n++;
                if (ca >= 0 && ca == cb) {
                    if (r > g_soft_edges.up_in) g_soft_edges.up_in = r;
                    if (l1 - l0 > g_soft_edges.upm_in) g_soft_edges.upm_in = l1 - l0;
                } else {
                    if (r > g_soft_edges.up_x) g_soft_edges.up_x = r;
                    if (l1 - l0 > g_soft_edges.upm_x) g_soft_edges.upm_x = l1 - l0;
                }
                if (r < g_soft_edges.down) g_soft_edges.down = r;
            }
        }
    }
    memset(&prim, 0, sizeof(prim));
    prim.verts = out;
    prim.vcount = part->vcount;
    prim.uv4 = part->uv4;
    prim.colors = part->colors;
    prim.bump = part->bump;
    bytes = (size_t)part->vcount * (size_t)rvert_stride(part_rmat(part));
    data = malloc(bytes);
    if (!data) return;
    rvert_write(&prim, part_rmat(part), 0, data);
    if (!*buf) *buf = gfx_buf_new();
    if (!gfx_buf_data(*buf, GFX_VERTICES, bytes, data, 1, "soft car part")) gfx_buf_free(buf);
    free(data);
    g_soft_uploads++;
    sc->wv[kind][p] = s->ver;
}

/* A group's state of that kind given back with its buffers. */
void soft_kind_off(SoftCar *sc, int g, int kind) {
    int p;
    free(sc->st[kind][g]);
    sc->st[kind][g] = 0;
    for (p = 0; p < sc->parts; p++) {
        if (g_parts[p].soft != g + 1) continue;
        free(sc->v[kind][p]);
        sc->v[kind][p] = 0;
        sc->wv[kind][p] = 0;
        gfx_buf_free(&sc->vbo[kind][p]);
    }
}

/* A group back at rest on its car (a repair, the car reloaded at the monitor, its half put back): the piece's state
   given back. The object of a piece knocked off and the object of a half the air tore off keep theirs: they still lie
   where they went (the game's pieces stay on the track until Parts Duration, spec_circuits 10.6). */
void soft_group_off(SoftCar *sc, int g) {
    soft_kind_off(sc, g, SOFT_CAR);
}

/* A group before its tear (a replay gone back): the piece's state and its half's given back (the half's object is made
   again from the piece when the replay passes the tear again). */
static void soft_group_back(SoftCar *sc, int g) {
    soft_kind_off(sc, g, SOFT_CAR);
    soft_kind_off(sc, g, SOFT_HALF);
}

/* The buffer the car being drawn has for the part p from its soft piece (the state drawn: g_soft_which), made again first
   when its panels moved since (only the parts drawn are made: the level of detail seen), 0 none. */
unsigned soft_vbo(int p) {
    DentCar *dc;
    SoftCar *sc;
    const SoftState *s;
    const SpinPart *part = &g_parts[p];
    if (!part->soft) return 0;
    dc = dent_car_of(g_draw_id, 0);
    sc = dc ? dc->soft : 0;
    if (!sc || sc->parts != g_part_count || p >= sc->parts) return 0;
    s = sc->st[g_soft_which][part->soft - 1];
    if (!s || !s->on) return 0;
    if (sc->wv[g_soft_which][p] != s->ver) {
        uint64_t t0 = prof_now();
        soft_write_part(dc, sc, p, g_soft_which);
        g_soft_us += (unsigned)(prof_now() - t0);
    }
    return sc->vbo[g_soft_which][p];
}

/* ---- Panels that come off (PORTING "Nothing hangs on nothing: pieces and panels without a support (port choice)") ----
   A panel whose hinges all broke on the way to the panels that hold the piece (its mounts on its car; a piece knocked off
   is held by its object, at its middle) hung on nothing: a weak spring to its rest, or no hold at all and its last pose
   drawn on. It comes off instead: from the frame's pose and velocity into the world's, no mount, no hinge to the rest,
   and it falls under gravity and the air onto the track's ground under it, where it slides and rests (the drawing only:
   its own state, made again when the drawn time goes back). The panels still held to the piece stay as they were. */

/* The panel of the piece nearest the point (car space) among those of the mask, -1 none. */
static int soft_nearest(const SoftBody *b, const float p[3], unsigned mask) {
    float best = 0;
    int n, k, at = -1;
    for (n = 0; n < b->np; n++) {
        float d = 0;
        if (!(mask >> n & 1u)) continue;
        for (k = 0; k < 3; k++) d += (b->c0[n][k] - p[k]) * (b->c0[n][k] - p[k]);
        if (at < 0 || d < best) {
            best = d;
            at = n;
        }
    }
    return at;
}

/* A quaternion (w, x, y, z) of a turn's matrix (m[3 i + j] row i, column j). */
static void soft_mat_quat(const float m[9], float q[4]) {
    float tr = m[0] + m[4] + m[8], r;
    if (tr > 0.0f) {
        r = sqrtf(1.0f + tr) * 2.0f;
        q[0] = 0.25f * r;
        q[1] = (m[7] - m[5]) / r;
        q[2] = (m[2] - m[6]) / r;
        q[3] = (m[3] - m[1]) / r;
    } else if (m[0] > m[4] && m[0] > m[8]) {
        r = sqrtf(1.0f + m[0] - m[4] - m[8]) * 2.0f;
        q[0] = (m[7] - m[5]) / r;
        q[1] = 0.25f * r;
        q[2] = (m[1] + m[3]) / r;
        q[3] = (m[2] + m[6]) / r;
    } else if (m[4] > m[8]) {
        r = sqrtf(1.0f + m[4] - m[0] - m[8]) * 2.0f;
        q[0] = (m[2] - m[6]) / r;
        q[1] = (m[1] + m[3]) / r;
        q[2] = 0.25f * r;
        q[3] = (m[5] + m[7]) / r;
    } else {
        r = sqrtf(1.0f + m[8] - m[0] - m[4]) * 2.0f;
        q[0] = (m[3] - m[1]) / r;
        q[1] = (m[2] + m[6]) / r;
        q[2] = (m[5] + m[7]) / r;
        q[3] = 0.25f * r;
    }
    r = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (r > 1.0e-12f) {
        int k;
        for (k = 0; k < 4; k++) q[k] /= r;
    }
}

/* The track's ground under each panel come off (its middle), else the last height found under it: each panel rests on
   the ground under it (one height for all of them, the one under their middle, left a panel that fell on a kerb, a bank
   or by a barrier in the air or under the ground). */
static void soft_loose_ground(SoftState *s) {
    int n;
    for (n = 0; n < s->b.np; n++) {
        float gy;
        if (!(s->b.loose >> n & 1u) || (s->b.gone >> n & 1u)) continue;
        if (track_height_draw(s->b.x[n][0], s->b.x[n][2], s->b.x[n][1] + 0.5f, &gy, 0)) s->lgy[n] = gy;
    }
}

/* Whether the car being drawn (its state drawn, g_soft_which; a piece's object: that piece) has a panel come off in the
   view (its cell's sphere about its place in the world). */
int soft_loose_visible(void) {
    DentCar *dc = dent_car_of(g_draw_id, 0);
    SoftCar *sc = dc ? dc->soft : 0;
    int g, n;
    if (!sc || g_m->sg_n <= 0 || sc->groups != g_m->sg_n) return 0;
    for (g = 0; g < sc->groups; g++) {
        const SoftState *s = sc->st[g_soft_which][g];
        const SoftLayout *L;
        float r;
        if (!s || !s->b.loose || (g_piece_only >= 0 && g_m->sg[g].bit != g_piece_only)) continue;
        L = &s->b.L;
        r = 0.5f * sqrtf((L->hi[0] - L->lo[0]) * (L->hi[0] - L->lo[0]) + (L->hi[1] - L->lo[1]) * (L->hi[1] - L->lo[1]) +
                         (L->hi[2] - L->lo[2]) * (L->hi[2] - L->lo[2]));
        for (n = 0; n < s->b.np; n++) {
            if (((s->b.loose & ~s->b.gone) >> n & 1u) && sphere_visible(s->b.x[n], r)) return 1;
        }
    }
    return 0;
}

/* Whether the state drawn of the part's group has panels come off. */
int soft_part_loose(const SpinPart *part) {
    DentCar *dc = dent_car_of(g_draw_id, 0);
    SoftCar *sc = dc ? dc->soft : 0;
    const SoftState *s;
    if (!sc || !part->soft || sc->parts != g_part_count || part->soft > sc->groups) return 0;
    s = sc->st[g_soft_which][part->soft - 1];
    return s && s->b.loose != 0;
}

/* The bodies of off (present panels, or bodies of their own just made for groups of triangles) come off at the time t
   (the state's frame, fp, fr, fv, set): their poses and velocities into the world's (the frame's turn not counted), no
   mount. */
static void soft_detach(SoftState *s, unsigned off, float t) {
    SoftBody *b = &s->b;
    int n, i, j;
    off &= ~b->loose & ~b->gone;
    if (!off || !s->fon) return;
    for (n = 0; n < b->np; n++) {
        float m[9], mw[9], tw[3], v[3], w[3];
        if (!(off >> n & 1u)) continue;
        soft_pose(b, n, m, tw);
        for (i = 0; i < 3; i++) {
            b->x[n][i] = s->fp[i] + s->fr[i] * tw[0] + s->fr[3 + i] * tw[1] + s->fr[6 + i] * tw[2];
            v[i] = s->fv[i] + s->fr[i] * b->v[n][0] + s->fr[3 + i] * b->v[n][1] + s->fr[6 + i] * b->v[n][2];
            w[i] = s->fr[i] * b->w[n][0] + s->fr[3 + i] * b->w[n][1] + s->fr[6 + i] * b->w[n][2];
            for (j = 0; j < 3; j++) mw[3 * i + j] = s->fr[i] * m[j] + s->fr[3 + i] * m[3 + j] + s->fr[6 + i] * m[6 + j];
        }
        memcpy(b->v[n], v, sizeof(v));
        memcpy(b->w[n], w, sizeof(w));
        soft_mat_quat(mw, b->q[n]);
        b->hold[n] = 0;
        g_soft_loose++;
    }
    if (!b->loose) s->lt = t;
    /* Its first ground: under each body, else a metre under it. */
    for (n = 0; n < b->np; n++) {
        if (off >> n & 1u) s->lgy[n] = b->x[n][1] - 1.0f;
    }
    b->loose |= off;
    s->lquiet = 0;
    soft_loose_ground(s);
    s->ver++;
}

static unsigned soft_anchors(const SoftState *s, int g, int kind);

/* The opening of a join's seam that stays (m): its points of touch's nearest distance to its hinge's axis times the
   hinge's set (the fold that stays: a panel that only shakes opens it for a moment). */
static float soft_join_gap(const SoftLink *lk, float hc, float set) {
    float d = 1e30f;
    int s;
    for (s = 0; s < lk->ns; s++) {
        float e = hc < lk->lo[s] ? lk->lo[s] - hc : hc > lk->hi[s] ? hc - lk->hi[s] : 0.0f;
        if (e < d) d = e;
    }
    return d * fabsf(set);
}

/* What no longer holds on comes off (PORTING "Nothing hangs on nothing: pieces and panels without a support (port
   choice)"), after each step of a group's state of that kind and each change of what holds it. Its groups of triangles
   (SoftGroup) are reached from those that rest on what holds the piece (soft_clu_anchors: on its car, those touching the
   body or a piece's half still on it, in its mode; else those of the panels soft_anchors gives) through the joins that
   hold: their hinge whole, their seam opened by less than ~Soft Seam Tear (soft_join_gap; 0: a seam never tears). A
   panel none of whose groups is reached comes off whole (its hinges broken: its vertices are its own); a group not
   reached in a panel that stays comes off alone, a body of its own from the panel's pose (soft_spare), and falls. A
   piece without groups read (more than SOFT_CLUSTERS): its panels the hinges no longer join to the anchors, as before. */
static void soft_settle(SoftState *s, int g, int kind, float t) {
    SoftBody *b = &s->b;
    const SoftGroup *gr = &g_m->sg[g];
    unsigned present = 0, panels, off = 0, cpres = 0, anc = 0, reach, grow, lost, held_pan = 0, with = 0, self_pan = 0;
    float tear = port_value(PORT_SOFT_SEAM_TEAR);
    int n, k, h;
    for (n = 0; n < b->np; n++) {
        if (!(b->gone >> n & 1u) && !(b->loose >> n & 1u)) present |= 1u << n;
    }
    if (!present || !s->fon) return;
    panels = soft_anchors(s, g, kind) & present;
    if (gr->nclu <= 0) {
        if (panels) soft_detach(s, present & ~soft_cluster(b, panels), t);
        return;
    }
    for (k = 0; k < gr->nclu; k++) {
        /* (The groups that rest on themselves ride with their panels: neither anchors nor lost.) */
        if (s->clu_body[k] == CLU_OWN && (present >> gr->clu_pan[k] & 1u) && !(gr->clu_self >> k & 1u)) cpres |= 1u << k;
    }
    if (kind == SOFT_CAR) anc = soft_clu_anchors(gr, s->mode) & cpres;
    if (!anc) {
        for (k = 0; k < gr->nclu; k++)
            if ((cpres >> k & 1u) && (panels >> gr->clu_pan[k] & 1u)) anc |= 1u << k;
    }
    if (!anc) return;
    reach = anc;
    do {
        grow = reach;
        for (k = 0; k < gr->nlink; k++) {
            const SoftLink *lk = &gr->link[k];
            if (!(cpres >> lk->a & 1u) || !(cpres >> lk->b & 1u) || (b->broken >> lk->h & 1u)) continue;
            if (tear > 0.0f && soft_join_gap(lk, b->L.hc[lk->h], b->set[lk->h]) > tear) continue;
            if (grow >> lk->a & 1u) grow |= 1u << lk->b;
            if (grow >> lk->b & 1u) grow |= 1u << lk->a;
        }
        if (grow == reach) break;
        reach = grow;
    } while (1);
    lost = cpres & ~reach;
    if (!lost) return;
    /* The panels none of whose groups is reached (and those without a group that the reached ones' panels no longer
       join): off whole, their hinges broken. */
    for (k = 0; k < gr->nclu; k++) {
        if (reach >> k & 1u) held_pan |= 1u << gr->clu_pan[k];
        if (cpres >> k & 1u) with |= 1u << gr->clu_pan[k];
        /* (A panel of groups that rest on themselves only stays as the model has it.) */
        if (gr->clu_self >> k & 1u) self_pan |= 1u << gr->clu_pan[k];
    }
    off = (with & ~held_pan) | (present & ~with & ~self_pan & ((1u << b->ng) - 1u) & ~soft_cluster(b, held_pan & present));
    off &= present;
    for (h = 0; h < b->nh; h++) {
        if ((off >> b->ha[h] & 1u) || (off >> b->hb[h] & 1u)) b->broken |= 1u << h;
    }
    /* The groups lost in a panel that stays: each a body of its own. */
    for (k = 0; k < gr->nclu; k++) {
        int sp;
        if (!(lost >> k & 1u) || (off >> gr->clu_pan[k] & 1u)) continue;
        sp = soft_spare(b, gr->clu_pan[k], gr->clu_lo[k], gr->clu_hi[k]);
        if (sp < 0) continue;
        s->clu_body[k] = (unsigned char)sp;
        off |= 1u << sp;
    }
    soft_detach(s, off, t);
}

/* The panels come off over the drawn time to t, in the world: gravity, still air, the track's ground under them. */
static void soft_loose_step(SoftState *s, float t) {
    SoftEnv env;
    float dt = t - s->lt;
    int quiet;
    uint64_t t0;
    if (!s->b.loose || !g_soft_moves) return;
    if (!(dt > 0.0f)) {
        if (dt < 0.0f) s->lt = t;
        return;
    }
    if (dt < 1.0f / 240.0f) return;
    s->lt = t;
    if (dt > 0.25f) dt = 0.25f;
    if (s->lquiet >= 60) return;
    t0 = prof_now();
    memset(&env, 0, sizeof(env));
    env.g[1] = -9.81f;
    env.t = t;
    soft_loose_ground(s);
    env.ground_y = -1e30f;
    env.ground_p = s->lgy;
    quiet = s->b.quiet;
    if (soft_step(&s->b, &g_soft_rule, &env, dt, 0, s->b.loose)) {
        s->lquiet = 0;
        s->ver++;
    } else {
        s->lquiet++;
    }
    s->b.quiet = quiet;
    g_soft_steps++;
    g_soft_us += (unsigned)(prof_now() - t0);
}

/* One step of a group's panels (chunk: its half's object) in the frame of axes rot (rows), moving at vel with acc
   (world), over dt. */
static void soft_group_step(DentCar *dc, SoftCar *sc, int g, const float rot[9], const float vel[3], const float acc[3], float dt, float t,
                            int kind) {
    SoftState *s = sc->st[kind][g];
    const SoftGroup *gr = &g_m->sg[g];
    SoftEnv env;
    SoftContact con;
    float gw[3] = {-acc[0], -9.81f - acc[1], -acc[2]};
    uint64_t t0 = prof_now();
    int k, c, n;
    memset(&env, 0, sizeof(env));
    for (k = 0; k < 3; k++) {
        env.g[k] = rot[3 * k] * gw[0] + rot[3 * k + 1] * gw[1] + rot[3 * k + 2] * gw[2];
        env.air[k] = -(rot[3 * k] * vel[0] + rot[3 * k + 1] * vel[1] + rot[3 * k + 2] * vel[2]);
    }
    /* A wing's downforce on the panels its mounts hold and the tips beside them (a half that hangs makes none). */
    env.lift = gr->wing && s->mode < 3 ? 0.008f : 0.0f;
    for (n = 0; n < s->b.np; n++) {
        int i = n % s->b.L.nu, half = s->b.L.nu / 2;
        if ((s->mode == 1 && i < half) || (s->mode == 2 && i >= half)) continue;
        env.lift_on |= 1u << n;
    }
    env.hold = s->mode >= 3 ? 0.05f : 1.0f - 0.7f * s->b.damage;
    env.t = t;
    env.ground_y = -1e30f;
    if (s->mode < 3) {
        /* The ground at rest under the car: its wheels' lowest points. */
        float gy = 0;
        int nw = 0;
        for (c = 0; c < 4; c++) {
            if (!g_wheel_found[c]) continue;
            gy += g_wheel_geom[c][1] - g_wheel_geom[c][3];
            nw++;
        }
        if (nw) env.ground_y = gy / (float)nw;
        memcpy(env.ground_v, env.air, sizeof(env.ground_v));
        env.ground_v[1] = 0;
    }
    {
        /* The panels still on the piece (those come off are the world's: soft_loose_step). */
        unsigned on = 0;
        for (n = 0; n < s->b.np; n++) {
            if (!(s->b.loose >> n & 1u)) on |= 1u << n;
        }
        if (soft_step(&s->b, &g_soft_rule, &env, dt, &con, on) || s->b.quiet < 60) s->ver++;
    }
    (void)dc;
    g_soft_steps++;
    g_soft_us += (unsigned)(prof_now() - t0);
}

/* What holds a group's panels to its piece now: on its car the panels its mounts hold in its mode (soft_holds); a
   piece's object (or a half's) is held at its middle, the panel nearest its object's origin (car space). */
static unsigned soft_anchors(const SoftState *s, int g, int kind) {
    const SoftBody *b = &s->b;
    unsigned present = 0, held = 0;
    int n;
    for (n = 0; n < b->np; n++) {
        if ((b->gone >> n & 1u) || (b->loose >> n & 1u)) continue;
        present |= 1u << n;
        if (b->hold[n] > 0.0f) held |= 1u << n;
    }
    if (kind == SOFT_CAR) {
        /* On its car: the panels that rest on what holds them (~Part Needs A Support), else those its mounts hold. */
        unsigned geo = soft_geo_anchors(&g_m->sg[g], s->mode) & present;
        return geo ? geo : held;
    }
    {
        const SoftGroup *gr = &g_m->sg[g];
        float o[3];
        int k;
        for (k = 0; k < 3; k++) o[k] = 0.5f * (gr->lo[k] + gr->hi[k]);
        if (gr->bit >= 4 && gr->bit < PHYS_GONE_N && g_m->piece[gr->bit].inst >= 0) {
            const SpinPiece *pc = &g_m->piece[gr->bit];
            const SpinInstance *in = &g_inst[pc->inst];
            for (k = 0; k < 3; k++) o[k] = in->pivot[k] + (kind == SOFT_HALF ? 0.5f * (pc->lo[k] + pc->hi[k]) : 0.0f);
            if (kind == SOFT_HALF && s->cut) {
                k = pc->hi[0] - pc->lo[0] >= pc->hi[2] - pc->lo[2] ? 0 : 2;
                o[k] += (s->cut == 2 ? -0.25f : 0.25f) * (pc->hi[k] - pc->lo[k]);
            }
        }
        n = soft_nearest(b, o, present);
        return n >= 0 ? 1u << n : 0;
    }
}

/* A dent of the car reaches its groups (spin_car_dent): kicked, softened, woken. A repair of either kind (the stop's trim,
   the reset's full repair) puts them back at rest. In a replay drawn from the records nothing here: the records hold what
   the dents and the repairs did. */
void soft_dent(DentCar *dc, const DeformOp *op) {
    SoftCar *sc;
    int g, k;
    if (g_m->sg_n <= 0 || !op || g_soft_play) return;
    if (op->type != DEFORM_DENT) {
        if (!(sc = soft_car(dc, 0))) return;
        for (g = 0; g < sc->groups; g++) soft_group_off(sc, g);
        return;
    }
    if (!g_soft_moves || op->type != DEFORM_DENT || !(op->len > 0.0f) || !(sc = soft_car(dc, 1))) return;
    for (g = 0; g < sc->groups; g++) {
        const SoftGroup *gr = &g_m->sg[g];
        /* Its box within the dent's reach and 0.4 m more: a hit beside a piece shakes it. */
        float reach = op->len + 0.12f + 0.4f, dv[3];
        SoftState *s;
        int in = 1;
        for (k = 0; k < 3; k++) {
            if (op->p[k] < gr->lo[k] - reach || op->p[k] > gr->hi[k] + reach) in = 0;
        }
        if (!in || !(s = soft_state(sc, g, 1, 0))) continue;
        if (!s->on) {
            s->on = 1;
            soft_holds(s, gr);
        }
        s->b.damage += op->len / 0.25f;
        if (s->b.damage > 0.9f) s->b.damage = 0.9f;
        for (k = 0; k < 3; k++) dv[k] = op->v[k] / op->len * (op->len * 15.0f < 5.0f ? op->len * 15.0f : 5.0f);
        soft_kick(&s->b, op->p, dv, reach + 0.2f);
    }
}

/* A frame's pose that moved faster than any car between two times drawn jumped (a car put in its pit box or back on the
   track, a replay's cut): not a motion. Taken as one, its speed (the jump over a frame's time: thousands of m/s) and its
   acceleration (held to 30 g) flung the panels of its pieces, a hanging half above all, up over the car, and the folds
   kept their set there: plates standing in the air over the engine cover (PORTING "Nothing hangs on nothing: pieces and
   panels without a support (port choice)"). 200 m/s: 720 km/h, past any car's top speed and any piece's launch. */
#define SOFT_JUMP_SPEED 200.0f
static int soft_jump(const float now[3], const float before[3], float dt) {
    float d2 = 0;
    int k;
    for (k = 0; k < 3; k++) d2 += (now[k] - before[k]) * (now[k] - before[k]);
    return d2 > SOFT_JUMP_SPEED * SOFT_JUMP_SPEED * dt * dt;
}

/* Each frame, a car's groups on it (race.c, the main thread, before its views): its pose at the time drawn, its pieces
   hanging, the halves the air tore off (2 bits each, as semi) and the pieces knocked off. */
/* The ends the pit crew has mended, by draw id + 2 (spin_car_soft_mend). */
static unsigned char g_soft_mend[GAME_SLOTS + 2];
static float g_soft_mend_z[GAME_SLOTS + 2];

void spin_car_soft_mend(int car, unsigned ends, float z_split) {
    if (car + 2 < 0 || car + 2 >= (int)sizeof(g_soft_mend)) return;
    g_soft_mend[car + 2] = (unsigned char)(ends & 3u);
    g_soft_mend_z[car + 2] = z_split;
}

/* Whether a group lies at an end the pit crew of the car of draw id `car` has mended (its box's middle). */
static int soft_mended(int car, const SoftGroup *gr) {
    unsigned ends;
    if (car + 2 < 0 || car + 2 >= (int)sizeof(g_soft_mend) || !(ends = g_soft_mend[car + 2])) return 0;
    return (ends >> (0.5f * (gr->lo[2] + gr->hi[2]) < g_soft_mend_z[car + 2] ? 0 : 1)) & 1u;
}

void spin_car_soft(int car, float t, const float pos[3], const float rot[9], unsigned semi, unsigned gone, unsigned cut) {
    DentCar *dc;
    SoftCar *sc;
    float dt, vel[3], acc[3];
    int g, k, back, make = (semi | cut) != 0;
    /* What holds the pieces' panels now (soft_geo_anchors); a piece knocked off may leave others' panels on nothing. */
    g_sup_gone = gone;
    g_sup_cut = cut;
    if (g_soft_moves && (gone >> 4) != 0) make = 1;
    if (g_m->sg_n <= 0 || !(dc = dent_car_of(car, make))) return;
    if (!(sc = soft_car(dc, make))) return;
    dt = t - sc->t;
    back = sc->seen && dt < 0.0f;
    if (back) {
        /* The drawn time went back (a replay without the records of its soft pieces, spin_car_soft_play): the panels that
           came off are not there yet; their pieces made again. */
        for (g = 0; g < sc->groups; g++) {
            int kd;
            for (kd = 0; kd < SOFT_KINDS; kd++) {
                if (sc->st[kd][g] && sc->st[kd][g]->b.loose) {
                    if (kd == SOFT_OBJECT) soft_kind_off(sc, g, kd);
                    else soft_group_back(sc, g);
                }
            }
        }
    }
    if (!sc->seen || dt < 0.0f || dt > 0.25f || soft_jump(pos, sc->pos, dt)) {
        memcpy(sc->pos, pos, sizeof(sc->pos));
        memset(sc->vel, 0, sizeof(sc->vel));
        memset(sc->acc, 0, sizeof(sc->acc));
        sc->t = t;
        sc->seen = 1;
        dt = 0.0f;
    }
    /* At most 240 steps a second (a frame shorter waits): the pose's differences over shorter times are noise. */
    if (dt < 1.0f / 240.0f) dt = 0.0f;
    if (dt > 0.0f) {
        float a = dt / (0.03f + dt);
        for (k = 0; k < 3; k++) {
            vel[k] = (pos[k] - sc->pos[k]) / dt;
            /* The frame's acceleration smoothed over 30 ms, held to 30 g (a crash's spike shakes the piece, no more). */
            acc[k] = sc->seen > 1 ? sc->acc[k] + a * ((vel[k] - sc->vel[k]) / dt - sc->acc[k]) : 0.0f;
            if (acc[k] > 300.0f) acc[k] = 300.0f;
            if (acc[k] < -300.0f) acc[k] = -300.0f;
        }
        memcpy(sc->pos, pos, sizeof(sc->pos));
        memcpy(sc->vel, vel, sizeof(sc->vel));
        memcpy(sc->acc, acc, sizeof(sc->acc));
        sc->t = t;
        sc->seen = 2;
    }
    for (g = 0; g < sc->groups; g++) {
        const SoftGroup *gr = &g_m->sg[g];
        int mode = 0, half = 0;
        SoftState *s;
        if (gr->bit >= 4) {
            mode = (int)(semi >> (2 * (gr->bit - 4)) & 3u);
            half = (int)(cut >> (2 * (gr->bit - 4)) & 3u);
            /* Knocked off just now: its object starts from the piece as it is (soft_state). */
            if ((gone >> gr->bit & 1u) && !(sc->gone >> gr->bit & 1u)) soft_kind_off(sc, g, SOFT_OBJECT);
            /* A half torn off just now (again after a repair): its object starts from the piece as it is
               (soft_object_frame); the state of a half torn off before the repair was its old object's. */
            if (half && half != (int)(sc->cut >> (2 * (gr->bit - 4)) & 3u)) soft_kind_off(sc, g, SOFT_HALF);
            if (gone >> gr->bit & 1u) continue; /* knocked off: its object's frame (soft_object_frame) */
        }
        if (soft_mended(car, gr)) {
            /* mended by the pit crew's hands: at rest on its mounts (its state given back), its piece's object kept */
            if (sc->st[SOFT_CAR][g]) soft_group_off(sc, g);
            continue;
        }
        {
            /* Made when it moves, when its half is torn off, or when a piece it rested on went (~Part Needs A Support). */
            int need = (g_soft_moves && mode != 0) || half != 0;
            if (!need && g_soft_moves && !sc->st[SOFT_CAR][g] && (gone >> 4) != 0) need = soft_unheld(gr);
            s = soft_state(sc, g, need, SOFT_CAR);
        }
        if (!s) continue;
        /* Its half put back (a repair, a replay gone back before the tear): the piece made again at rest (and, the time
           gone back, its half's object too). */
        if (s->cut && s->cut != half) {
            if (back) soft_group_back(sc, g);
            else soft_group_off(sc, g);
            if (!half && !(g_soft_moves && mode != 0)) continue;
            if (!(s = soft_state(sc, g, 1, SOFT_CAR))) continue;
        }
        /* Its frame now: the car's pose and velocity at the time drawn. */
        memcpy(s->fp, pos, sizeof(s->fp));
        memcpy(s->fr, rot, sizeof(s->fr));
        memcpy(s->fv, sc->vel, sizeof(s->fv));
        s->fon = 1;
        if (!s->on) {
            s->on = 1;
            if (mode != 0 && s->b.damage < 0.3f) s->b.damage = 0.3f;
            s->mode = -1;
        }
        if (s->mode != mode) {
            s->mode = mode;
            soft_holds(s, gr);
            s->b.quiet = 0;
        }
        /* What its panels rest on now: a hinge breaks only where each panel stays joined to one of them. */
        s->b.anchor = soft_geo_anchors(gr, mode);
        soft_cut(s, half);
        /* Without ~Soft Pieces the panels stand: the buffers made once, the half cut away. */
        if (!g_soft_moves || dt <= 0.0f) continue;
        /* The panels come off: where they lie in the world, drawn again as the car moves away from them. */
        if (s->b.loose) {
            soft_loose_step(s, t);
            if (v3_dot(sc->vel, sc->vel) > 1.0e-6f) s->ver++;
        }
        /* Asleep after a second without motion, woken when the car moves faster than 1 m/s or turns hard. */
        if (s->b.quiet >= 60 && v3_dot(sc->vel, sc->vel) < 1.0f && v3_dot(sc->acc, sc->acc) < 4.0f) {
            soft_settle(s, g, SOFT_CAR, t);
            continue;
        }
        soft_group_step(dc, sc, g, rot, sc->vel, sc->acc, dt, t, SOFT_CAR);
        /* A panel its hinges no longer hold to the mounts comes off (a hinge broken, or the mounts changed). */
        soft_settle(s, g, SOFT_CAR, t);
    }
    sc->semi = semi;
    sc->gone = gone;
    sc->cut = cut;
}

/* The half's object made from the piece on its car (sc's SOFT_CAR state): its other panels gone, the crease broken; the
   panels of its half that already came off the car lie where they fell. */
static void soft_half_begin(SoftCar *sc, int g, SoftState *s, int half) {
    const SoftState *on = sc->st[SOFT_CAR][g];
    s->b.gone = soft_half_panels(&s->b.L, 3 - half) | (on ? on->b.loose & ((1u << s->b.ng) - 1u) : 0u) | s->b.L.empty;
    if (on) {
        int k;
        for (k = 0; k < SOFT_CLUSTERS; k++)
            if (on->clu_body[k] != CLU_OWN) s->clu_body[k] = CLU_AWAY;
    }
    s->b.broken |= soft_half_hinges(&s->b.L);
    s->cut = 3 - half;
    s->ver++;
    if (on) s->b.damage = on->b.damage;
}

/* A piece knocked off (spin_draw_piece, kind SOFT_OBJECT) or a half the air tore off (spin_draw_chunk, SOFT_HALF, its half
   drawn_half), drawn at its object's frame (P, R the car's frame that puts it there): its panels in that frame, once a
   frame. In a replay drawn from the records only the frame is set (spin_car_soft_play made the state). */
void soft_object_frame(int bit, const float P[3], const float R[9], int kind, int drawn_half) {
    DentCar *dc;
    SoftCar *sc;
    SoftState *s;
    float c[3], cw[3], vel[3], acc[3], t = g_soft_clock, dt;
    unsigned frame = glview_frame_number();
    int g, k, half, chunk = kind == SOFT_HALF;
    if (g_m->sg_n <= 0 || !(dc = dent_car_of(g_draw_id, 1)) || !(sc = soft_car(dc, 1))) return;
    for (g = 0; g < sc->groups && g_m->sg[g].bit != bit; g++) {}
    if (g >= sc->groups) return;
    /* A half's object: the half drawn (race.c draws it from its tear on, also after a repair: it still lies where it
       went); the piece's object: the car's half torn off now. */
    half = chunk ? drawn_half : (int)(sc->cut >> (2 * (bit - 4)) & 3u);
    if (chunk && !half) return;
    if (!g_soft_moves && !half) return;
    if (g_soft_play) {
        /* The records hold the state; a half's object without one (never drawn live, so never recorded) is made from the
           piece as the record has it now, and stands. */
        s = sc->st[kind][g];
        if (!s && chunk && (s = soft_state(sc, g, 1, kind)) != 0) {
            soft_half_begin(sc, g, s, half);
            s->on = 1;
            s->rec_f = -1.0f;
        }
        if (!s || s->frame == frame) return;
        s->frame = frame;
        memcpy(s->fp, P, sizeof(s->fp));
        memcpy(s->fr, R, sizeof(s->fr));
        s->fon = 1;
        /* The panels come off live in the world: drawn again as the object moves. */
        if (s->b.loose) s->ver++;
        return;
    }
    if ((s = sc->st[kind][g]) && s->b.loose && s->seen && t < s->pt) {
        /* The drawn time went back (a replay): its panels that came off are not there yet. */
        soft_kind_off(sc, g, kind);
    }
    if (!(s = soft_state(sc, g, 1, kind)) || s->frame == frame) return;
    s->frame = frame;
    if (chunk && s->cut != 3 - half) {
        soft_half_begin(sc, g, s, half);
    } else if (!chunk) {
        soft_cut(s, half);
    }
    if (s->mode != (chunk ? 4 : 3)) {
        s->mode = chunk ? 4 : 3;
        s->on = 1;
        if (s->b.damage < 0.3f) s->b.damage = 0.3f;
        soft_holds(s, &g_m->sg[g]);
        s->seen = 0;
        s->b.quiet = 0;
    }
    /* Its frame now: the object's pose (its velocity below). */
    memcpy(s->fp, P, sizeof(s->fp));
    memcpy(s->fr, R, sizeof(s->fr));
    s->fon = 1;
    if (!g_soft_moves) return;
    for (k = 0; k < 3; k++) c[k] = 0.5f * (g_m->sg[g].lo[k] + g_m->sg[g].hi[k]);
    for (k = 0; k < 3; k++) cw[k] = P[k] + R[k] * c[0] + R[3 + k] * c[1] + R[6 + k] * c[2];
    dt = t - s->pt;
    /* The panels come off: where they lie in the world, drawn again as the object moves. */
    if (s->b.loose) {
        soft_loose_step(s, t);
        if (s->seen && dt > 0.0f) s->ver++;
    }
    if (s->seen && dt >= 0.0f && dt < 1.0f / 240.0f) return;
    if (!s->seen || !(dt > 0.0f) || dt > 0.25f || soft_jump(cw, s->pp, dt)) {
        memcpy(s->pp, cw, sizeof(s->pp));
        memset(s->pv, 0, sizeof(s->pv));
        memset(s->acc, 0, sizeof(s->acc));
        memset(s->fv, 0, sizeof(s->fv));
        s->pt = t;
        s->seen = 1;
        return;
    }
    for (k = 0; k < 3; k++) {
        vel[k] = (cw[k] - s->pp[k]) / dt;
        acc[k] = s->seen > 1 ? s->acc[k] + dt / (0.03f + dt) * ((vel[k] - s->pv[k]) / dt - s->acc[k]) : 0.0f;
        if (acc[k] > 300.0f) acc[k] = 300.0f;
        if (acc[k] < -300.0f) acc[k] = -300.0f;
    }
    memcpy(s->pp, cw, sizeof(s->pp));
    memcpy(s->pv, vel, sizeof(s->pv));
    memcpy(s->fv, vel, sizeof(s->fv));
    memcpy(s->acc, acc, sizeof(s->acc));
    s->pt = t;
    s->seen = 2;
    if (s->b.quiet >= 60 && v3_dot(vel, vel) < 0.25f) return;
    soft_group_step(dc, sc, g, R, vel, acc, dt, t, kind);
    /* A panel its hinges no longer hold to the object's middle comes off. */
    soft_settle(s, g, kind, t);
}

/* Port tool (the report): records made since the last report, and the time the records took (made or drawn), us. */
unsigned g_snap_recs, g_snap_bytes, g_snap_us;
