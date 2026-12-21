/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The deformation of the drawn meshes (spec_deformation; deform.h): the dented parts' faces, their operations and
   uploads, and the parts that follow the body's dents (~Lights Follow The Body, ~Parts Follow The Body). */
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

/* The face normal of the game's dent (on the triangle's vertices in their order, as the hull's, spec_contact 16.2.1):
   (v2 - v0) x (v1 - v0) made unit, 0 when the triangle has no area. */
static void dent_face_normal(const float *a, const float *b, const float *c, float n[3]) {
    float e1[3], e2[3], len;
    int k;
    for (k = 0; k < 3; k++) {
        e1[k] = c[k] - a[k];
        e2[k] = b[k] - a[k];
    }
    n[0] = e1[1] * e2[2] - e1[2] * e2[1];
    n[1] = e1[2] * e2[0] - e1[0] * e2[2];
    n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    len = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (!(len > 0.0f)) {
        n[0] = n[1] = n[2] = 0.0f;
        return;
    }
    len = 1.0f / sqrtf(len);
    for (k = 0; k < 3; k++) n[k] *= len;
}

static void dent_part_free(DentPart *dp) {
    if (!dp) return;
    free(dp->lim2);
    free(dp->fat);
    free(dp->fv);
    free(dp->adj_at);
    free(dp->adj);
    free(dp->fref);
    free(dp->fw);
    free(dp);
}

/* Port tool (the log): the operations done, the buffers written, their time. */
PLAT_THREAD_LOCAL unsigned g_dent_ops, g_dent_uploads;
PLAT_THREAD_LOCAL uint64_t g_dent_us;

void dent_car_drop(DentCar *dc) {
    int p;
    soft_car_free(dc->soft);
    dc->soft = 0;
    for (p = 0; p < dc->parts; p++) {
        if (dc->v) free(dc->v[p]);
        if (dc->vbo) gfx_buf_free(&dc->vbo[p]);
    }
    free(dc->v);
    free(dc->vbo);
    dc->v = 0;
    dc->vbo = 0;
    dc->parts = 0;
}

/* The model's deformation given back: the cars' copies and buffers, the parts' tables; lists: the cars' lists too. */
void dent_model_free(SpinModel *m, int lists) {
    int c, p;
    for (c = 0; c < m->dcar_n; c++) dent_car_drop(&m->dcar[c]);
    if (lists) {
        free(m->dcar);
        m->dcar = 0;
        m->dcar_n = 0;
    }
    for (p = 0; p < m->part_count; p++) {
        dent_part_free(m->parts[p].dp);
        m->parts[p].dp = 0;
        m->parts[p].dent = DENT_NONE;
    }
    free(m->rig);
    m->rig = 0;
    m->rig_n = 0;
    m->dent_ok = 0;
    soft_model_free(m);
}

/* A deformable instance's origin, the one its faces are told outward from (the game tests a face against the vertex's
   place in its instance's frame): the root's is the model's; a wing's or a DEBRIS's its centring (spec_contact 18.2,
   piece_finish); another's the same centring (0.3 the mean of its first mesh, 0.7 the centre of the box of its meshes
   of LODIn 0). */
static void dent_origin(int inst, short root, float o[3]) {
    float sum[3] = {0, 0, 0}, lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int p, v, k, first = -1, n = 0, b;
    o[0] = o[1] = o[2] = 0.0f;
    if (inst == root) return;
    for (b = 4; b < PHYS_GONE_N; b++) {
        if (g_m->piece[b].inst == inst) {
            memcpy(o, g_inst[inst].pivot, 3 * sizeof(float));
            return;
        }
    }
    for (p = 0; p < g_part_count; p++) {
        if (g_parts[p].instance == inst && !g_parts[p].scene && (first < 0 || g_parts[p].mesh_no < first)) first = g_parts[p].mesh_no;
    }
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->instance != inst || part->scene || !part->verts) continue;
        for (v = 0; v < part->vcount; v++) {
            const float *q = part->verts + (size_t)v * 8;
            if (part->mesh_no == first) {
                for (k = 0; k < 3; k++) sum[k] += q[k];
                n++;
            }
            if (part->lod_in == 0.0f) {
                for (k = 0; k < 3; k++) {
                    if (q[k] < lo[k]) lo[k] = q[k];
                    if (q[k] > hi[k]) hi[k] = q[k];
                }
            }
        }
    }
    for (k = 0; k < 3; k++) {
        float box = hi[k] >= lo[k] ? 0.5f * (lo[k] + hi[k]) : 0.0f;
        o[k] = 0.3f * (n ? sum[k] / (float)n : 0.0f) + 0.7f * box;
    }
}

static int64_t dent_cell_key(const float *q, int dx, int dy, int dz) {
    int64_t x = (int64_t)floorf(q[0] * 100.0f) + dx, y = (int64_t)floorf(q[1] * 100.0f) + dy, z = (int64_t)floorf(q[2] * 100.0f) + dz;
    return ((x & 0x1FFFFF) << 42) | ((y & 0x1FFFFF) << 21) | (z & 0x1FFFFF);
}

static int dent_rec_cmp(const void *a, const void *b) {
    const DentRec *x = a, *y = b;
    if (x->key != y->key) return x->key < y->key ? -1 : 1;
    if (x->part != y->part) return x->part - y->part;
    return x->v - y->v;
}

/* Whether the part belongs to the mesh of the part g (same instance, same mesh) and takes normals' faces. */
static int dent_same_mesh(const SpinPart *part, const SpinPart *g) {
    return part->dent && part->dent != DENT_RIGID && part->instance == g->instance && part->mesh_no == g->mesh_no;
}

/* The faces each vertex's normal is made from after a dent: for each face of its mesh (the parts g0 to g1 of one
   instance's mesh), each vertex of the mesh within 5 mm of one of the face's corners takes the face when the face looks
   away from its instance's origin, unless a face of the same normal is already its, 7 faces at most. */
static void dent_faces(int g0, int g1, const float org[3]) {
    DentRec *rec;
    int nrec = 0, p, v, t, j;
    int *cnt, *base;
    int (*code)[7];
    float (*nrm)[7][3];
    const SpinPart *g = &g_parts[g0];
    for (p = g0; p < g1; p++) {
        if (dent_same_mesh(&g_parts[p], g)) nrec += g_parts[p].vcount;
    }
    if (nrec <= 0 || g1 > 4095) return;
    rec = malloc((size_t)nrec * sizeof(DentRec));
    base = malloc((size_t)(g1 - g0 + 1) * sizeof(int));
    cnt = calloc((size_t)nrec, sizeof(int));
    code = malloc((size_t)nrec * sizeof(*code));
    nrm = malloc((size_t)nrec * sizeof(*nrm));
    if (!rec || !base || !cnt || !code || !nrm) goto out;
    nrec = 0;
    for (p = g0; p < g1; p++) {
        const SpinPart *part = &g_parts[p];
        base[p - g0] = nrec;
        if (!dent_same_mesh(part, g)) continue;
        for (v = 0; v < part->vcount; v++) {
            rec[nrec].key = dent_cell_key(part->verts + (size_t)v * 8, 0, 0, 0);
            rec[nrec].part = p;
            rec[nrec].v = v;
            nrec++;
        }
    }
    base[g1 - g0] = nrec;
    qsort(rec, (size_t)nrec, sizeof(DentRec), dent_rec_cmp);
    for (p = g0; p < g1; p++) {
        const SpinPart *part = &g_parts[p];
        if (!dent_same_mesh(part, g) || !part->indices) continue;
        for (t = 0; t + 2 < part->icount; t += 3) {
            const float *c3[3];
            float n[3];
            for (j = 0; j < 3; j++) c3[j] = part->verts + (size_t)part->indices[t + j] * 8;
            dent_face_normal(c3[0], c3[1], c3[2], n);
            if (n[0] == 0.0f && n[1] == 0.0f && n[2] == 0.0f) continue;
            for (j = 0; j < 3; j++) {
                int dx, dy, dz;
                for (dx = -1; dx <= 1; dx++) {
                    for (dy = -1; dy <= 1; dy++) {
                        for (dz = -1; dz <= 1; dz++) {
                            int64_t key = dent_cell_key(c3[j], dx, dy, dz);
                            int lo = 0, hi = nrec, at;
                            while (lo < hi) {
                                int mid = (lo + hi) / 2;
                                if (rec[mid].key < key) lo = mid + 1;
                                else hi = mid;
                            }
                            for (at = lo; at < nrec && rec[at].key == key; at++) {
                                const float *q = g_parts[rec[at].part].verts + (size_t)rec[at].v * 8;
                                float e0 = q[0] - c3[j][0], e1 = q[1] - c3[j][1], e2 = q[2] - c3[j][2];
                                int r, k, same = 0;
                                if (!(e0 * e0 + e1 * e1 + e2 * e2 < 0.000025f)) continue;
                                if (!((q[0] - org[0]) * n[0] + (q[1] - org[1]) * n[1] + (q[2] - org[2]) * n[2] > 0.0f)) continue;
                                r = base[rec[at].part - g0] + rec[at].v;
                                if (cnt[r] >= 7) continue;
                                for (k = 0; k < cnt[r] && !same; k++) same = nrm[r][k][0] == n[0] && nrm[r][k][1] == n[1] && nrm[r][k][2] == n[2];
                                if (same) continue;
                                code[r][cnt[r]] = p << 20 | (t / 3);
                                memcpy(nrm[r][cnt[r]], n, sizeof(n));
                                cnt[r]++;
                            }
                        }
                    }
                }
            }
        }
    }
    for (p = g0; p < g1; p++) {
        SpinPart *part = &g_parts[p];
        DentPart *dp = part->dp;
        int n = 0, r0 = base[p - g0];
        if (!dp || !dent_same_mesh(part, g)) continue;
        for (v = 0; v < part->vcount; v++) n += cnt[r0 + v];
        dp->adj_at = malloc((size_t)(part->vcount + 1) * sizeof(int));
        dp->adj = malloc((size_t)(n > 0 ? n : 1) * sizeof(int));
        if (!dp->adj_at || !dp->adj) {
            free(dp->adj_at);
            free(dp->adj);
            dp->adj_at = dp->adj = 0;
            continue;
        }
        n = 0;
        for (v = 0; v < part->vcount; v++) {
            dp->adj_at[v] = n;
            for (j = 0; j < cnt[r0 + v]; j++) dp->adj[n++] = code[r0 + v][j];
        }
        dp->adj_at[part->vcount] = n;
    }
out:
    free(rec);
    free(base);
    free(cnt);
    free(code);
    free(nrm);
}

/* The part's rest sphere (the test of whether a dent can reach it). */
static void dent_bound(const SpinPart *part, DentPart *dp) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int v, k;
    for (v = 0; v < part->vcount; v++) {
        const float *q = part->verts + (size_t)v * 8;
        for (k = 0; k < 3; k++) {
            if (q[k] < lo[k]) lo[k] = q[k];
            if (q[k] > hi[k]) hi[k] = q[k];
        }
    }
    for (k = 0; k < 3; k++) dp->c[k] = 0.5f * (lo[k] + hi[k]);
    dp->r = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
}

static void dent_follow_prepare(void);
static void dent_census_line(void);

/* The model's tables of the deformation: the instances the damage file's DeformableInstance names (SLOT: the root;
   another name: the instance of that whole name under the root), their parts' limits, force fields' vertices and
   normals' faces. */
void dent_prepare(void) {
    char line[260];
    short root = dv_find("SLOT");
    int i, n, p, v, parts = 0, verts = 0, adj = 0, follow = 0, fverts = 0;
    unsigned bytes = 0;
    dent_model_free(g_m, 0);
    for (i = 0; i < g_inst_count; i++) g_inst[i].deform = 0;
    for (n = 0; n < g_deform_count; n++) {
        short in = dv_find(g_deform_names[n]);
        if (in >= 0) g_inst[in].deform = 1;
    }
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        DentPart *dp;
        if (part->scene || part->instance < 0 || !g_inst[part->instance].deform || part->vcount <= 0 || !part->verts) continue;
        dp = calloc(1, sizeof(DentPart));
        if (!dp) continue;
        dp->rig = -1;
        dp->lim2 = malloc((size_t)part->vcount * sizeof(float));
        if (!dp->lim2) {
            free(dp);
            continue;
        }
        for (v = 0; v < part->vcount; v++) dp->lim2[v] = deform_limit2(&g_m->dset, part->verts + (size_t)v * 8);
        if (deform_field_lists(&g_m->dset, part->verts, 8, dp->lim2, part->vcount, &dp->fat, &dp->fv) < 0) {
            dent_part_free(dp);
            continue;
        }
        dent_bound(part, dp);
        part->dp = dp;
        part->dent = DENT_GAME;
    }
    /* The port's followers of the body (port.h ~Lights Follow The Body, ~Parts Follow The Body). */
    dent_follow_prepare();
    /* The normals' faces, mesh by mesh (the parts of one instance's mesh follow each other in the load). */
    for (p = 0; p < g_part_count;) {
        int q = p + 1, any = 0, j;
        float org[3];
        while (q < g_part_count && g_parts[q].instance == g_parts[p].instance && g_parts[q].mesh_no == g_parts[p].mesh_no) q++;
        for (j = p; j < q; j++) any |= g_parts[j].dent == DENT_GAME || g_parts[j].dent == DENT_FLEX;
        if (any && g_parts[p].instance >= 0) {
            dent_origin(g_parts[p].instance, root, org);
            dent_faces(p, q, org);
        }
        p = q;
    }
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        const DentPart *dp = part->dp;
        if (!dp) continue;
        if (part->dent == DENT_GAME) {
            parts++;
            verts += part->vcount;
        } else {
            follow++;
            fverts += part->vcount;
        }
        if (dp->lim2) bytes += (unsigned)part->vcount * 4u;
        if (dp->fat) bytes += (unsigned)(g_m->dset.nfield + 1) * 4u + (unsigned)dp->fat[g_m->dset.nfield] * 4u;
        if (dp->fref) bytes += (unsigned)part->vcount * FOLLOW_K * 8u;
        if (dp->adj_at) {
            adj += dp->adj_at[part->vcount];
            bytes += (unsigned)(part->vcount + 1 + dp->adj_at[part->vcount]) * 4u;
        }
    }
    g_m->dent_ok = parts > 0;
    {
        /* Port tool: the faces' normals summed at rest against the file's vertex normals (the winding's check). */
        int agree = 0, tried = 0, j;
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            const DentPart *dp = part->dp;
            if (!dp || !dp->adj_at) continue;
            for (v = 0; v < part->vcount; v++) {
                float sum[3] = {0, 0, 0};
                const float *r = part->verts + (size_t)v * 8;
                if (dp->adj_at[v] == dp->adj_at[v + 1]) continue;
                for (j = dp->adj_at[v]; j < dp->adj_at[v + 1]; j++) {
                    const SpinPart *fp = &g_parts[dp->adj[j] >> 20];
                    int t = dp->adj[j] & 0xFFFFF, k;
                    float fn[3];
                    dent_face_normal(fp->verts + (size_t)fp->indices[t * 3] * 8, fp->verts + (size_t)fp->indices[t * 3 + 1] * 8,
                                     fp->verts + (size_t)fp->indices[t * 3 + 2] * 8, fn);
                    for (k = 0; k < 3; k++) sum[k] += fn[k];
                }
                tried++;
                agree += sum[0] * r[3] + sum[1] * r[4] + sum[2] * r[5] > 0.0f;
            }
        }
        snprintf(line, sizeof(line),
                 "spin: deformation: %d instance names, %d parts of %d vertices (%d faces for their normals, %d%% of %d along the file's), DefaultLimit "
                 "%.2f m, %d restriction and %d force field spheres; followers %d parts of %d vertices (%d rigid groups); tables %u KiB",
                 g_deform_count, parts, verts, adj, tried ? agree * 100 / tried : 0, tried, (double)g_m->dset.lim_max, g_m->dset.nrestrict,
                 g_m->dset.nfield, follow, fverts, g_m->rig_n, (bytes + 1023u) / 1024u);
    }
    glview_log(line);
    dent_census_line();
}

DentCar *dent_car_of(int car, int make) {
    int slot = car + 2;
    if (slot < 0) return 0;
    if (slot >= g_m->dcar_n) {
        int n = slot + 1 > 2 * g_m->dcar_n ? slot + 1 : 2 * g_m->dcar_n;
        DentCar *grown;
        if (!make) return 0;
        grown = realloc(g_m->dcar, (size_t)n * sizeof(DentCar));
        if (!grown) return 0;
        memset(grown + g_m->dcar_n, 0, (size_t)(n - g_m->dcar_n) * sizeof(DentCar));
        g_m->dcar = grown;
        g_m->dcar_n = n;
    }
    return &g_m->dcar[slot];
}

/* The part's vertices as the car has them: its copy (made from the rest with make), else 0. */
static float *dent_copy(DentCar *dc, int p, int make) {
    SpinPart *part = &g_parts[p];
    if (!dc->v || dc->parts != g_part_count) {
        struct SoftCar *keep = dc->soft;
        if (!make) return 0;
        /* The car's soft pieces stay (their own buffers). */
        dc->soft = 0;
        dent_car_drop(dc);
        dc->soft = keep;
        dc->v = calloc((size_t)g_part_count, sizeof(float *));
        dc->vbo = calloc((size_t)g_part_count, sizeof(unsigned));
        if (!dc->v || !dc->vbo) {
            free(dc->v);
            free(dc->vbo);
            dc->v = 0;
            dc->vbo = 0;
            return 0;
        }
        dc->parts = g_part_count;
    }
    if (!dc->v[p] && make) {
        dc->v[p] = malloc((size_t)part->vcount * 8 * sizeof(float));
        if (!dc->v[p]) return 0;
        memcpy(dc->v[p], part->verts, (size_t)part->vcount * 8 * sizeof(float));
    }
    return dc->v[p];
}

/* The part's vertices the car is drawn with: its copy, else the rest. */
const float *dent_verts(const DentCar *dc, int p) {
    if (dc && dc->v && dc->parts == g_part_count && p < dc->parts && dc->v[p]) return dc->v[p];
    return g_parts[p].verts;
}

/* The normals of a moved part (at the end of the game's dent): a vertex at its rest place takes its rest normal; a
   moved one the sum of its faces' normals as they are now, made unit (none, or a sum of length 0: its normal as it
   was). */
static void dent_normals(DentCar *dc, int p) {
    SpinPart *part = &g_parts[p];
    const DentPart *dp = part->dp;
    float *q = dc->v[p];
    int v, k, j;
    for (v = 0; v < part->vcount; v++) {
        float *x = q + (size_t)v * 8, s[3] = {0, 0, 0}, len;
        const float *r = part->verts + (size_t)v * 8;
        if (x[0] == r[0] && x[1] == r[1] && x[2] == r[2]) {
            x[3] = r[3];
            x[4] = r[4];
            x[5] = r[5];
            continue;
        }
        if (!dp || !dp->adj_at) continue;
        for (j = dp->adj_at[v]; j < dp->adj_at[v + 1]; j++) {
            int fp = dp->adj[j] >> 20, t = dp->adj[j] & 0xFFFFF;
            const SpinPart *fpart = &g_parts[fp];
            const float *fv = dent_verts(dc, fp);
            float n[3];
            dent_face_normal(fv + (size_t)fpart->indices[t * 3] * 8, fv + (size_t)fpart->indices[t * 3 + 1] * 8, fv + (size_t)fpart->indices[t * 3 + 2] * 8, n);
            for (k = 0; k < 3; k++) s[k] += n[k];
        }
        len = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
        if (!(len > 0.0f)) continue;
        for (k = 0; k < 3; k++) x[3 + k] = s[k] / len;
    }
}

/* The car's copy of a part into its buffer, in its material's layout; back at rest, the copy and the buffer are
   given back (the car is drawn from the model's own). */
static void dent_upload(DentCar *dc, int p) {
    SpinPart *part = &g_parts[p];
    const RMat *r = part_rmat(part);
    GmtPrim prim;
    size_t bytes;
    uint8_t *out;
    if (memcmp(dc->v[p], part->verts, (size_t)part->vcount * 8 * sizeof(float)) == 0) {
        free(dc->v[p]);
        dc->v[p] = 0;
        gfx_buf_free(&dc->vbo[p]);
        return;
    }
    memset(&prim, 0, sizeof(prim));
    prim.verts = dc->v[p];
    prim.vcount = part->vcount;
    prim.uv4 = part->uv4;
    prim.colors = part->colors;
    prim.bump = part->bump;
    bytes = (size_t)part->vcount * (size_t)rvert_stride(r);
    out = malloc(bytes);
    if (!out) return;
    rvert_write(&prim, r, 0, out);
    if (!dc->vbo[p]) dc->vbo[p] = gfx_buf_new();
    /* Without room in the GPU the car is drawn from the model's buffer (at rest). */
    if (!gfx_buf_data(dc->vbo[p], GFX_VERTICES, bytes, out, 1, "dented car part")) gfx_buf_free(&dc->vbo[p]);
    free(out);
    g_dent_uploads++;
}

/* The port's rules of the dent of the drawn meshes (deform.h DeformRule; port.h ~Dent Falloff, ~Dent Crush Along The
   Hit, ~Dent Folds, ~Dent Fold Length, ~Dent Yield Memory): all off, the game's. */
static void dent_rule(DeformRule *rule) {
    memset(rule, 0, sizeof(*rule));
    rule->bell = port_on(PORT_DENT_FALLOFF);
    rule->crush = port_value(PORT_DENT_CRUSH);
    if (!(rule->crush > 1.0f)) rule->crush = 1.0f;
    rule->folds = port_value(PORT_DENT_FOLDS);
    rule->fold_len = port_value(PORT_DENT_FOLD_LENGTH);
    rule->yield = port_on(PORT_DENT_YIELD);
}

static void dent_follow(DentCar *dc, uint8_t *touch);

/* The plan of a car's list done on its parts: from the rest places when it goes back, then each operation on the parts
   it reaches; then the normals and the buffers of the meshes it moved. */
void dent_run(DentCar *dc, const DeformPlan *plan) {
    DeformRule rule;
    uint8_t *touch;
    uint64_t t0 = prof_now();
    int k, p, q;
    if (!g_m->dent_ok || !deform_plan_any(&dc->list, plan)) return;
    touch = calloc((size_t)g_part_count, 1);
    if (!touch) return;
    dent_rule(&rule);
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        const DentPart *dp = part->dp;
        DeformSet set;
        float *v;
        if (part->dent != DENT_GAME || !dp) continue;
        v = dent_copy(dc, p, 0);
        if (plan->reset && v) {
            memcpy(v, part->verts, (size_t)part->vcount * 8 * sizeof(float));
            touch[p] = 1;
        }
        for (k = plan->from; k < dc->list.n; k++) {
            const DeformOp *op = &dc->list.op[k];
            if (!(plan->t >= op->time)) continue;
            if (op->type == DEFORM_DENT) {
                float dx = dp->c[0] - op->p[0], dy = dp->c[1] - op->p[1], dz = dp->c[2] - op->p[2];
                float reach = deform_reach(&rule, op) + g_max_limit + dp->r;
                if (dx * dx + dy * dy + dz * dz > reach * reach) continue;
                if (!v && !(v = dent_copy(dc, p, 1))) continue;
            } else if (!v) {
                continue;
            }
            set.n = part->vcount;
            set.pos = v;
            set.stride = 8;
            set.rest = part->verts;
            set.rest_stride = 8;
            set.lim2 = dp->lim2;
            set.field_at = dp->fat;
            set.field_v = dp->fv;
            if (deform_apply(&g_m->dset, &rule, &set, op) > 0 || op->type != DEFORM_DENT) touch[p] = 1;
            g_dent_ops++;
        }
    }
    /* The port's followers take the body's moves (point 2 and 3 of the port's choices). */
    dent_follow(dc, touch);
    /* The meshes moved: every part of them the car has a copy of takes its normals again and goes to its buffer (the
       game makes every vertex's normal again once an operation was done). */
    for (p = 0; p < g_part_count; p++) {
        if (touch[p] != 1 || !dc->v) continue;
        for (q = 0; q < g_part_count; q++) {
            if (dc->v[q] && touch[q] != 2 && g_parts[q].instance == g_parts[p].instance && g_parts[q].mesh_no == g_parts[p].mesh_no) {
                if (g_parts[q].dent != DENT_RIGID) dent_normals(dc, q);
                touch[q] = 2;
            }
        }
    }
    for (p = 0; dc->v && p < g_part_count; p++) {
        if (!dc->v[p]) continue;
        if (touch[p] == 2) {
            dent_upload(dc, p);
        } else if (!dc->vbo[p] && memcmp(dc->v[p], g_parts[p].verts, (size_t)g_parts[p].vcount * 8 * sizeof(float)) == 0) {
            /* A copy a dent's reach made for nothing. */
            free(dc->v[p]);
            dc->v[p] = 0;
        }
    }
    free(touch);
    g_dent_us += prof_now() - t0;
}

/* The model loaded again (a race model after its showroom one, the same model reloaded): each car's list done again on
   its new meshes from their rest (as the game redoes a body's list from its start). */
void dent_reload(void) {
    int c;
    for (c = 0; c < g_m->dcar_n; c++) {
        DentCar *dc = &g_m->dcar[c];
        DeformPlan plan;
        if (dc->list.n <= 0) continue;
        plan.reset = 1;
        plan.from = 0;
        plan.t = dc->list.time;
        dent_run(dc, &plan);
    }
}

/* The buffer the car being drawn (g_draw_id) has for the part p, 0 when its dents never moved it. */
unsigned dent_vbo(int p) {
    const DentCar *dc = dent_car_of(g_draw_id, 0);
    if (!dc || !dc->vbo || dc->parts != g_part_count || p >= dc->parts) return 0;
    return dc->vbo[p];
}

SoftRule g_soft_rule;
int g_soft_moves;     /* ~Soft Pieces: the panels move (else they stand, a half torn off cut away) */
unsigned g_soft_steps, g_soft_uploads, g_soft_us;
float g_soft_clock;   /* the time drawn (spin_soft_clock) */
int g_soft_which;     /* the state drawn: SOFT_CAR, SOFT_HALF (spin_draw_chunk), SOFT_OBJECT (spin_draw_piece) */
int g_soft_play;      /* a replay drawn from the records of the soft pieces (spin_soft_play): nothing steps */
unsigned g_soft_loose; /* port tool (the report): panels that came off since the last report */
/* Port tool (spin_soft_measure, test word "piecelog"): every edge of each buffer written against its dented rest at the
   write, the most stretched within a panel and across a hinge, the most shortened, since the last report. */
int g_soft_measure;
SoftEdgeMeasure g_soft_edges;

static int64_t follow_key(const float *q, int dx, int dy, int dz) {
    int64_t x = (int64_t)floorf(q[0] * 10.0f) + dx, y = (int64_t)floorf(q[1] * 10.0f) + dy, z = (int64_t)floorf(q[2] * 10.0f) + dz;
    return ((x & 0x1FFFFF) << 42) | ((y & 0x1FFFFF) << 21) | (z & 0x1FFFFF);
}

static const float *follow_rest(uint32_t ref) {
    return g_parts[ref >> 16].verts + (size_t)(ref & 0xFFFF) * 8;
}

/* The k body vertices nearest q (their refs and squared distances, nearest first), searched in growing shells of cells up
   to 2 m; how many were found. */
static int follow_nearest(const FollowBody *fb, const float *q, int k, uint32_t *ref, float *d2) {
    int found = 0, shell, i;
    for (shell = 0; shell <= 20 && found < k; shell++) {
        int dx, dy, dz;
        for (dx = -shell; dx <= shell; dx++) {
            for (dy = -shell; dy <= shell; dy++) {
                for (dz = -shell; dz <= shell; dz++) {
                    int64_t key;
                    int lo = 0, hi = fb->n, at;
                    if (dx != -shell && dx != shell && dy != -shell && dy != shell && dz != -shell && dz != shell) continue;
                    key = follow_key(q, dx, dy, dz);
                    while (lo < hi) {
                        int mid = (lo + hi) / 2;
                        if (fb->rec[mid].key < key) lo = mid + 1;
                        else hi = mid;
                    }
                    for (at = lo; at < fb->n && fb->rec[at].key == key; at++) {
                        uint32_t r = (uint32_t)fb->rec[at].part << 16 | (uint32_t)fb->rec[at].v;
                        const float *b = follow_rest(r);
                        float e = (b[0] - q[0]) * (b[0] - q[0]) + (b[1] - q[1]) * (b[1] - q[1]) + (b[2] - q[2]) * (b[2] - q[2]);
                        int j = found < k ? found : k;
                        if (found >= k && e >= d2[k - 1]) continue;
                        while (j > 0 && d2[j - 1] > e) {
                            if (j < k) {
                                d2[j] = d2[j - 1];
                                ref[j] = ref[j - 1];
                            }
                            j--;
                        }
                        d2[j] = e;
                        ref[j] = r;
                        if (found < k) found++;
                    }
                }
            }
        }
        /* A shell holds every vertex nearer than its inner side: once k are found, one more shell settles them. */
        if (found >= k && shell > 0 && d2[k - 1] <= (0.1f * (float)shell) * (0.1f * (float)shell)) break;
    }
    for (i = found; i < k; i++) ref[i] = 0xFFFFFFFFu;
    return found;
}

/* Whether an instance's parts may follow the body (the game's roles the port knows; see above). */
static int follow_inst_ok(int i) {
    static const char *const k_wipers[3] = {"WIPERLEFT", "WIPERFIGHT", "WIPERREAR"};
    const SpinInstance *in = &g_inst[i];
    int k;
    if (in->deform || in->steering || in->arms || in->driver || in->aux_corner || !(in->show & SHOW_OUTSIDE)) return 0;
    if (in->piece >= 0 && in->piece < 4) return 0;
    for (k = 0; k < 3; k++) {
        if (strcasecmp(in->name, k_wipers[k]) == 0) return 0;
    }
    if (strcasecmp(in->name, "SUSPENSION") == 0) return 0;
    for (k = 0; k < 4; k++) {
        if (g_m->susp_ins[k][0] && strcasecmp(in->name, g_m->susp_ins[k]) == 0) return 0;
    }
    return 1;
}

static void dent_follow_prepare(void) {
    int lights = port_on(PORT_LIGHTS_FOLLOW_BODY), others = port_on(PORT_PARTS_FOLLOW_BODY);
    float rigid_r = port_value(PORT_FOLLOW_RIGID_RADIUS);
    FollowBody fb;
    int p, v, i, k, n = 0;
    float *ilo, *ihi;
    if (!lights && !others) return;
    memset(&fb, 0, sizeof(fb));
    for (p = 0; p < g_part_count; p++) {
        if (g_parts[p].dent == DENT_GAME && g_parts[p].lod_in == 0.0f && g_parts[p].vcount < 65536) n += g_parts[p].vcount;
    }
    if (n <= 0 || g_part_count >= 65536) return;
    fb.rec = malloc((size_t)n * sizeof(DentRec));
    ilo = malloc((size_t)g_inst_count * 3 * sizeof(float));
    ihi = malloc((size_t)g_inst_count * 3 * sizeof(float));
    if (!fb.rec || !ilo || !ihi) goto out;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->dent != DENT_GAME || part->lod_in != 0.0f || part->vcount >= 65536) continue;
        for (v = 0; v < part->vcount; v++) {
            fb.rec[fb.n].key = follow_key(part->verts + (size_t)v * 8, 0, 0, 0);
            fb.rec[fb.n].part = p;
            fb.rec[fb.n].v = v;
            fb.n++;
        }
    }
    qsort(fb.rec, (size_t)fb.n, sizeof(DentRec), dent_rec_cmp);
    /* Each instance's box over its parts (its sphere tells a small one). */
    for (i = 0; i < g_inst_count * 3; i++) {
        ilo[i] = 1e30f;
        ihi[i] = -1e30f;
    }
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->scene || part->instance < 0 || !part->verts) continue;
        for (v = 0; v < part->vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = part->verts[(size_t)v * 8 + k];
                if (x < ilo[part->instance * 3 + k]) ilo[part->instance * 3 + k] = x;
                if (x > ihi[part->instance * 3 + k]) ihi[part->instance * 3 + k] = x;
            }
        }
    }
    for (i = 0; i < g_inst_count; i++) {
        float c[3], r = 0.0f;
        int rigid, light = g_inst[i].light != LIGHT_NONE, any = 0, rg = -1;
        if (!follow_inst_ok(i) || !(light ? lights : others) || ihi[i * 3] < ilo[i * 3]) continue;
        for (k = 0; k < 3; k++) {
            c[k] = 0.5f * (ilo[i * 3 + k] + ihi[i * 3 + k]);
            r += (ihi[i * 3 + k] - ilo[i * 3 + k]) * (ihi[i * 3 + k] - ilo[i * 3 + k]);
        }
        r = 0.5f * sqrtf(r);
        rigid = r < rigid_r;
        for (p = 0; p < g_part_count; p++) {
            SpinPart *part = &g_parts[p];
            DentPart *dp;
            if (part->instance != i || part->scene || part->corner || part->susp || part->dash || part->dent || !part->verts || part->vcount <= 0) continue;
            if (!(dp = calloc(1, sizeof(DentPart)))) continue;
            dp->rig = -1;
            dent_bound(part, dp);
            if (!rigid) {
                dp->fref = malloc((size_t)part->vcount * FOLLOW_K * sizeof(uint32_t));
                dp->fw = malloc((size_t)part->vcount * FOLLOW_K * sizeof(float));
                if (!dp->fref || !dp->fw) {
                    dent_part_free(dp);
                    continue;
                }
                for (v = 0; v < part->vcount; v++) {
                    uint32_t *ref = dp->fref + (size_t)v * FOLLOW_K;
                    float *w = dp->fw + (size_t)v * FOLLOW_K, d2[FOLLOW_K], sum = 0.0f;
                    int got = follow_nearest(&fb, part->verts + (size_t)v * 8, FOLLOW_K, ref, d2), j;
                    for (j = 0; j < FOLLOW_K; j++) {
                        w[j] = j < got ? 1.0f / (d2[j] + 0.0001f) : 0.0f;
                        sum += w[j];
                    }
                    for (j = 0; j < FOLLOW_K; j++) w[j] = sum > 0.0f ? w[j] / sum : 0.0f;
                }
                part->dent = DENT_FLEX;
            } else {
                if (rg < 0) {
                    DentRig *grown = realloc(g_m->rig, (size_t)(g_m->rig_n + 1) * sizeof(DentRig));
                    float d2[RIG_ANCH];
                    if (!grown) {
                        dent_part_free(dp);
                        continue;
                    }
                    g_m->rig = grown;
                    rg = g_m->rig_n++;
                    memset(&g_m->rig[rg], 0, sizeof(DentRig));
                    g_m->rig[rg].inst = i;
                    /* Its anchors: the body vertices nearest its centre. */
                    g_m->rig[rg].n = follow_nearest(&fb, c, RIG_ANCH, g_m->rig[rg].anch, d2);
                    for (k = 0; k < g_m->rig[rg].n; k++) {
                        const float *b = follow_rest(g_m->rig[rg].anch[k]);
                        int j;
                        for (j = 0; j < 3; j++) g_m->rig[rg].c0[j] += b[j] / (float)g_m->rig[rg].n;
                    }
                }
                dp->rig = rg;
                part->dent = DENT_RIGID;
            }
            part->dp = dp;
            any = 1;
        }
        (void)any;
    }
out:
    free(fb.rec);
    free(ilo);
    free(ihi);
}

/* Port tool (test word "denttest", PORTING "Deformation of the cars: the lights and the other parts follow the body (port
   choice)"): a line for each model loaded, its instances by what the deformation does with them: the game dents them,
   they follow (lamps or others, whole or vertex by vertex), or they are left (the wheels, the driver...). */
int g_dent_census;

void spin_dent_census(int on) {
    g_dent_census = on;
}

static void dent_census_line(void) {
    char out[2048];
    size_t len;
    int i, p, role;
    static const char *const k_roles[5] = {"dented", "lamps whole", "lamps by vertex", "others whole", "others by vertex"};
    if (!g_dent_census) return;
    {
        const char *name = strrchr(g_m->graphics, '/');
        const char *bs = strrchr(g_m->graphics, '\\');
        if (!name || (bs && bs > name)) name = bs;
        snprintf(out, sizeof(out), "spin: deformation census: %s:", name ? name + 1 : g_m->graphics);
    }
    for (role = 0; role < 6; role++) {
        int n = 0;
        len = strlen(out);
        snprintf(out + len, sizeof(out) - len, " %s [", role < 5 ? k_roles[role] : "left");
        for (i = 0; i < g_inst_count; i++) {
            int r = -1, any = 0;
            for (p = 0; p < g_part_count; p++) {
                const SpinPart *part = &g_parts[p];
                if (part->instance != i || part->scene) continue;
                any = 1;
                if (part->dent == DENT_GAME) r = 0;
                else if (part->dent == DENT_RIGID && r < 0) r = g_inst[i].light != LIGHT_NONE ? 1 : 3;
                else if (part->dent == DENT_FLEX && r < 0) r = g_inst[i].light != LIGHT_NONE ? 2 : 4;
            }
            if (!any) continue;
            if (r < 0) r = 5;
            if (r != role) continue;
            len = strlen(out);
            snprintf(out + len, sizeof(out) - len, "%s%s", n++ ? " " : "", g_inst[i].name);
        }
        len = strlen(out);
        snprintf(out + len, sizeof(out) - len, "]");
    }
    glview_log(out);
}

/* The rigid move (R, rest centroid c0 to c1) that carries a group's anchors from their rest places to their places of
   now best (least squares): Horn's unit quaternion, the eigenvector of the largest eigenvalue of his 4 x 4 matrix, by
   power iterations from no turn (a group whose anchors leave the turn undetermined keeps the nearest to none). 0 when
   every anchor is at rest. */
static int follow_rig_move(const DentCar *dc, const DentRig *rg, float r[9], float c1[3]) {
    double s[3][3] = {{0}}, nm[4][4], q[4] = {1, 0, 0, 0}, shift = 0.0;
    int k, i, j, it, moved = 0;
    if (rg->n <= 0) return 0;
    c1[0] = c1[1] = c1[2] = 0.0f;
    for (k = 0; k < rg->n; k++) {
        uint32_t ref = rg->anch[k];
        const float *a = dent_verts(dc, (int)(ref >> 16)) + (size_t)(ref & 0xFFFF) * 8, *b = follow_rest(ref);
        if (a[0] != b[0] || a[1] != b[1] || a[2] != b[2]) moved = 1;
        for (i = 0; i < 3; i++) c1[i] += a[i] / (float)rg->n;
    }
    if (!moved) return 0;
    for (k = 0; k < rg->n; k++) {
        uint32_t ref = rg->anch[k];
        const float *a = dent_verts(dc, (int)(ref >> 16)) + (size_t)(ref & 0xFFFF) * 8, *b = follow_rest(ref);
        for (i = 0; i < 3; i++) {
            for (j = 0; j < 3; j++) s[i][j] += (double)(b[i] - rg->c0[i]) * (double)(a[j] - c1[j]);
        }
    }
    nm[0][0] = s[0][0] + s[1][1] + s[2][2];
    nm[1][1] = s[0][0] - s[1][1] - s[2][2];
    nm[2][2] = -s[0][0] + s[1][1] - s[2][2];
    nm[3][3] = -s[0][0] - s[1][1] + s[2][2];
    nm[0][1] = nm[1][0] = s[1][2] - s[2][1];
    nm[0][2] = nm[2][0] = s[2][0] - s[0][2];
    nm[0][3] = nm[3][0] = s[0][1] - s[1][0];
    nm[1][2] = nm[2][1] = s[0][1] + s[1][0];
    nm[1][3] = nm[3][1] = s[2][0] + s[0][2];
    nm[2][3] = nm[3][2] = s[1][2] + s[2][1];
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) shift += fabs(nm[i][j]);
    }
    for (i = 0; i < 4; i++) nm[i][i] += shift;
    for (it = 0; it < 64; it++) {
        double t[4] = {0, 0, 0, 0}, len = 0.0;
        for (i = 0; i < 4; i++) {
            for (j = 0; j < 4; j++) t[i] += nm[i][j] * q[j];
            len += t[i] * t[i];
        }
        if (!(len > 0.0)) break;
        len = 1.0 / sqrt(len);
        for (i = 0; i < 4; i++) q[i] = t[i] * len;
    }
    {
        double w = q[0], x = q[1], y = q[2], z = q[3];
        /* column-major as v3_rotate reads it: r[0..2] the first column */
        r[0] = (float)(1 - 2 * (y * y + z * z));
        r[1] = (float)(2 * (x * y + w * z));
        r[2] = (float)(2 * (x * z - w * y));
        r[3] = (float)(2 * (x * y - w * z));
        r[4] = (float)(1 - 2 * (x * x + z * z));
        r[5] = (float)(2 * (y * z + w * x));
        r[6] = (float)(2 * (x * z + w * y));
        r[7] = (float)(2 * (y * z - w * x));
        r[8] = (float)(1 - 2 * (x * x + y * y));
    }
    return 1;
}

/* The followers of a car take its body's moves (dent_run, after its operations); touch: the parts moved. */
static void dent_follow(DentCar *dc, uint8_t *touch) {
    int p, v, k, g, any = 0;
    for (p = 0; p < g_part_count && !any; p++) any = touch[p] && g_parts[p].dent == DENT_GAME;
    if (!any) return;
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        const DentPart *dp = part->dp;
        float *q;
        int moved = 0;
        if (part->dent != DENT_FLEX || !dp || !dp->fref) continue;
        /* the body's moves under it */
        for (v = 0; v < part->vcount && !moved; v++) {
            for (k = 0; k < FOLLOW_K && !moved; k++) {
                uint32_t ref = dp->fref[(size_t)v * FOLLOW_K + k];
                const float *a, *b;
                if (ref == 0xFFFFFFFFu) continue;
                a = dent_verts(dc, (int)(ref >> 16)) + (size_t)(ref & 0xFFFF) * 8;
                b = follow_rest(ref);
                moved = a[0] != b[0] || a[1] != b[1] || a[2] != b[2];
            }
        }
        if (!moved && !dent_copy(dc, p, 0)) continue;
        if (!(q = dent_copy(dc, p, 1))) continue;
        for (v = 0; v < part->vcount; v++) {
            float *x = q + (size_t)v * 8;
            const float *r = part->verts + (size_t)v * 8;
            float d[3] = {0, 0, 0};
            for (k = 0; k < FOLLOW_K; k++) {
                uint32_t ref = dp->fref[(size_t)v * FOLLOW_K + k];
                float w = dp->fw[(size_t)v * FOLLOW_K + k];
                const float *a, *b;
                int j;
                if (ref == 0xFFFFFFFFu || w == 0.0f) continue;
                a = dent_verts(dc, (int)(ref >> 16)) + (size_t)(ref & 0xFFFF) * 8;
                b = follow_rest(ref);
                for (j = 0; j < 3; j++) d[j] += w * (a[j] - b[j]);
            }
            x[0] = r[0] + d[0];
            x[1] = r[1] + d[1];
            x[2] = r[2] + d[2];
        }
        touch[p] = 1;
    }
    for (g = 0; g < g_m->rig_n; g++) {
        const DentRig *rg = &g_m->rig[g];
        float rm[9], c1[3];
        int on = follow_rig_move(dc, rg, rm, c1);
        for (p = 0; p < g_part_count; p++) {
            SpinPart *part = &g_parts[p];
            float *q;
            if (part->dent != DENT_RIGID || !part->dp || part->dp->rig != g) continue;
            if (!on && !dent_copy(dc, p, 0)) continue;
            if (!(q = dent_copy(dc, p, 1))) continue;
            for (v = 0; v < part->vcount; v++) {
                float *x = q + (size_t)v * 8, e[3], o[3];
                const float *r = part->verts + (size_t)v * 8;
                if (!on) {
                    memcpy(x, r, 8 * sizeof(float));
                    continue;
                }
                for (k = 0; k < 3; k++) e[k] = r[k] - rg->c0[k];
                v3_rotate(o, rm, e);
                for (k = 0; k < 3; k++) x[k] = o[k] + c1[k];
                v3_rotate(x + 3, rm, r + 3);
            }
            touch[p] = 1;
        }
    }
}
PLAT_THREAD_LOCAL RainSurvey g_rsv;
