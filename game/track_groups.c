/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The scene's groups (Group= and GroupMethod, spec_scene_reflets 6) and the reflection mappers (ReflectionMapper=,
   spec_scene_reflets 5.4): their blocks read, resolved and drawn. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* ---- Group= and GroupMethod (spec_scene_reflets 6) ---- A Group= block names instances, lights, linked groups and
   adjacent groups. Once the scene is read, each group in turn takes the instances it names: the scene's first instance
   of that name (its moving top-level instances searched before the fixed ones, each instance's children before itself);
   a top-level one leaves the scene's ordinary list, and the group draws it with its children. It takes the lights it
   names out of the scene's omni list (a light found first among the directional ones stays): they no longer light
   anything. It finds its linked and adjacent groups by name, and makes its bounds from every vertex of its instances'
   own meshes: the principal axes of their spread (Jacobi's rotations from the covariance), the box along them, its
   centre, the sphere about the centre that holds them all, the box's six faces facing in. Each view: without a method
   no group is drawn; LinkSingle draws the current group (kept while the camera is in its sphere, else the nearest of
   its adjacent groups whose faces hold the camera, else, when it has none, the nearest group not STORAGE whose sphere
   and faces hold it) and then each of its linked groups; with no current group, or Dynamic, every group not STORAGE.
   The game's test of a group against the view (its sphere, then its box's corners) only spares work: every instance is
   tested again, and a box wholly outside a side of the view has nothing in it to see. The port leaves it to its own
   test of each lot. */
#define SCG_STORAGE 0x40u
#define SCG_INSTANCE 0x80u
/* The loading screen's counts (loadbar.h, spec_affichage_restes 1.2): the MeshFile lines the game loads in file order
   (those of the instances its VisGroups keep, met before any line that drops the instance), counted while parse_scn
   reads the scene. */
int g_scn_loads;
enum { SCG_INST, SCG_LIGHT, SCG_LINK, SCG_ADJ, SCG_LISTS };

typedef struct ScgNames {
    int *off; /* into g_scg_pool */
    int n, cap;
} ScgNames;

typedef struct ScnGroup {
    char name[32];             /* upper case, 31 letters at most */
    unsigned flags;            /* SCG_STORAGE, SCG_INSTANCE: the last Type line (another value: 0) */
    ScgNames names[SCG_LISTS]; /* its Instance, Light, Link and Adjacent lines while the scene is read, each name once */
    int *link, nlink;          /* the groups its Link lines found: drawn with it */
    int *adj, nadj;            /* the groups its Adjacent lines found: where the camera goes from it */
    int members, lights;       /* instances and omni lights it took */
    float *pts;                /* its instances' vertices (world) while the scene loads */
    int npts, ptcap;
    int bounded;               /* it has vertices: the box, sphere and faces below are made */
    float corner[8][3], centre[3], radius, plane[6][4];
} ScnGroup;

typedef struct ScgPair {
    int group, next;
} ScgPair;

/* A MeshFile line of an instance the port does not read (hidden, without collision): read again for a group's bounds. */
typedef struct ScgUnread {
    int inst;
    char file[64];
} ScgUnread;

static ScnGroup *g_scg;
int g_scg_n, g_scg_cap;
static char *g_scg_pool;
static size_t g_scg_pool_n, g_scg_pool_cap;
static ScgPair *g_scg_pair;
static int g_scg_pair_n, g_scg_pair_cap;
static ScgUnread *g_scg_unread;
static int g_scg_unread_n, g_scg_unread_cap;
int g_scg_method;   /* this frame's method: the SCN's GroupMethod, then the camera's (track_group_method) */
static int g_scg_cur = -1; /* the scene's current group (LinkSingle), kept from one view to the next; -1 none */
uint8_t *g_scg_on;  /* per group: how many times this view draws it (0 none) */
int g_scg_twice;    /* the most times a group is drawn in this view */
static int g_scg_said = -2;

int scg_pool_add(const char *s) {
    size_t n = strlen(s) + 1, off;
    if (g_scg_pool_n + n > g_scg_pool_cap) {
        size_t cap = g_scg_pool_cap ? g_scg_pool_cap * 2 : 4096;
        char *grown;
        while (cap < g_scg_pool_n + n) cap *= 2;
        grown = realloc(g_scg_pool, cap);
        if (!grown) return -1;
        g_scg_pool = grown;
        g_scg_pool_cap = cap;
    }
    off = g_scg_pool_n;
    memcpy(g_scg_pool + off, s, n);
    g_scg_pool_n += n;
    return (int)off;
}

static const char *scg_pool(int off) {
    return off >= 0 && g_scg_pool ? g_scg_pool + off : "";
}

/* A name of a group's line as the game reads a value: its first piece (cut at '(' and ','), up to ')', in upper case. */
static int scg_value(const char *line, const char *key, char *out, size_t cap) {
    char v[96], *s, *e;
    size_t i;
    if (!scn_value(line, key, v, sizeof(v))) return 0;
    s = v;
    while (*s == '(' || *s == ' ' || *s == '\t') s++;
    e = s;
    while (*e && *e != ',' && *e != ')') e++;
    *e = 0;
    str_copy(out, cap, str_trim(s));
    for (i = 0; out[i]; i++) out[i] = (char)toupper((unsigned char)out[i]);
    return 1;
}

/* A Group= block opens: the group, its name kept on 31 letters in upper case. -1 without memory. */
int scg_new(const char *name) {
    ScnGroup *g;
    size_t i;
    if (g_scg_n >= g_scg_cap) {
        int cap = g_scg_cap ? g_scg_cap * 2 : 16;
        ScnGroup *grown = realloc(g_scg, (size_t)cap * sizeof(ScnGroup));
        if (!grown) return -1;
        g_scg = grown;
        g_scg_cap = cap;
    }
    g = &g_scg[g_scg_n];
    memset(g, 0, sizeof(*g));
    str_copy(g->name, sizeof(g->name), name);
    for (i = 0; g->name[i]; i++) g->name[i] = (char)toupper((unsigned char)g->name[i]);
    return g_scg_n++;
}

static int scg_names_has(const ScgNames *l, const char *name) {
    int i;
    for (i = 0; i < l->n; i++) {
        if (strcmp(scg_pool(l->off[i]), name) == 0) return 1;
    }
    return 0;
}

/* A line of a Group= block: Type, and the names of its Instance, Light, Link and Adjacent lines (a name already there
   is not added again; 63 letters at most). */
void scg_line(int gi, const char *p) {
    static const char *const keys[SCG_LISTS] = {"Instance", "Light", "Link", "Adjacent"};
    ScnGroup *g = &g_scg[gi];
    char v[64];
    int k;
    if (scg_value(p, "Type", v, sizeof(v))) g->flags = strcmp(v, "STORAGE") == 0 ? SCG_STORAGE : strcmp(v, "INSTANCE") == 0 ? SCG_INSTANCE : 0u;
    for (k = 0; k < SCG_LISTS; k++) {
        ScgNames *l = &g->names[k];
        int off;
        if (!scg_value(p, keys[k], v, sizeof(v)) || scg_names_has(l, v)) continue;
        if (l->n >= l->cap) {
            int cap = l->cap ? l->cap * 2 : 8;
            int *grown = realloc(l->off, (size_t)cap * sizeof(int));
            if (!grown) continue;
            l->off = grown;
            l->cap = cap;
        }
        off = scg_pool_add(v);
        if (off >= 0) l->off[l->n++] = off;
    }
}

/* A MeshFile line the port does not read: kept in case the instance's group needs its vertices. */
void scg_note_unread(int inst, const char *file) {
    if (inst < 0 || !file[0]) return;
    if (g_scg_unread_n >= g_scg_unread_cap) {
        int cap = g_scg_unread_cap ? g_scg_unread_cap * 2 : 64;
        ScgUnread *grown = realloc(g_scg_unread, (size_t)cap * sizeof(ScgUnread));
        if (!grown) return;
        g_scg_unread = grown;
        g_scg_unread_cap = cap;
    }
    g_scg_unread[g_scg_unread_n].inst = inst;
    str_copy(g_scg_unread[g_scg_unread_n].file, sizeof(g_scg_unread[0].file), file);
    g_scg_unread_n++;
}

/* The scene's first instance of that name under s (-1: the top level) as the game searches it: each instance's children
   before the instance itself. */
static int scg_search(int s, const char *name, const int *first, const int *next, const int *top) {
    int c = s >= 0 ? first[s] : top[0], i = 0;
    while (c >= 0) {
        if (first[c] >= 0) {
            int r = scg_search(c, name, first, next, top);
            if (r >= 0) return r;
        }
        if (!g_sinst[c].dropped && strcasecmp(scg_pool(g_sinst[c].name_off), name) == 0) return c;
        c = s >= 0 ? next[c] : top[++i];
    }
    return -1;
}

static int scg_group_named(const char *name) {
    int i;
    for (i = 0; i < g_scg_n; i++) {
        if (strcmp(g_scg[i].name, name) == 0) return i;
    }
    return -1;
}

static void scg_add_group(int **list, int *n, int g) {
    int i, *grown;
    for (i = 0; i < *n; i++) {
        if ((*list)[i] == g) return;
    }
    grown = realloc(*list, (size_t)(*n + 1) * sizeof(int));
    if (!grown) return;
    *list = grown;
    (*list)[(*n)++] = g;
}

/* The groups take their instances, lights, links and neighbours (after the scene is read); the meshes of their
   instances the port would not read are asked for their vertices alone. */
void scg_resolve(MeshReq **reqs, int *count) {
    int *first, *next, *last, *top, ntop = 0, i, k, gi;
    if (!g_scg_n) return;
    first = malloc((size_t)(g_sinst_n + 1) * sizeof(int));
    next = malloc((size_t)(g_sinst_n + 1) * sizeof(int));
    last = malloc((size_t)(g_sinst_n + 1) * sizeof(int));
    top = malloc((size_t)(g_sinst_n + 1) * sizeof(int));
    if (!first || !next || !last || !top) {
        free(first);
        free(next);
        free(last);
        free(top);
        return;
    }
    for (i = 0; i < g_sinst_n; i++) first[i] = next[i] = last[i] = -1;
    for (i = 0; i < g_sinst_n; i++) {
        int p = g_sinst[i].parent;
        if (p < 0 || g_sinst[i].dropped) continue;
        if (last[p] >= 0) next[last[p]] = i;
        else first[p] = i;
        last[p] = i;
    }
    /* The scene's lists: the moving top-level instances, then the fixed ones, each in file order. */
    for (k = 1; k >= 0; k--) {
        for (i = 0; i < g_sinst_n; i++) {
            if (g_sinst[i].parent < 0 && !g_sinst[i].dropped && (g_sinst[i].moveable != 0) == k) top[ntop++] = i;
        }
    }
    top[ntop] = -1;
    for (gi = 0; gi < g_scg_n; gi++) {
        ScnGroup *g = &g_scg[gi];
        for (k = 0; k < g->names[SCG_INST].n; k++) {
            int s = ntop ? scg_search(-1, scg_pool(g->names[SCG_INST].off[k]), first, next, top) : -1, p, dup = 0;
            if (s < 0) continue;
            for (p = g_sinst[s].scg_head; p >= 0; p = g_scg_pair[p].next) dup |= g_scg_pair[p].group == gi;
            if (!dup) {
                if (g_scg_pair_n >= g_scg_pair_cap) {
                    int cap = g_scg_pair_cap ? g_scg_pair_cap * 2 : 64;
                    ScgPair *grown = realloc(g_scg_pair, (size_t)cap * sizeof(ScgPair));
                    if (!grown) continue;
                    g_scg_pair = grown;
                    g_scg_pair_cap = cap;
                }
                g_scg_pair[g_scg_pair_n].group = gi;
                g_scg_pair[g_scg_pair_n].next = g_sinst[s].scg_head;
                g_sinst[s].scg_head = g_scg_pair_n++;
                g->members++;
            }
            if (g_sinst[s].parent < 0) g_sinst[s].taken = 1;
        }
        for (k = 0; k < g->names[SCG_LIGHT].n; k++) g->lights += omni_take(scg_pool(g->names[SCG_LIGHT].off[k]));
        for (k = 0; k < g->names[SCG_LINK].n; k++) {
            int o = scg_group_named(scg_pool(g->names[SCG_LINK].off[k]));
            if (o >= 0) scg_add_group(&g->link, &g->nlink, o);
        }
        for (k = 0; k < g->names[SCG_ADJ].n; k++) {
            int o = scg_group_named(scg_pool(g->names[SCG_ADJ].off[k]));
            if (o >= 0) scg_add_group(&g->adj, &g->nadj, o);
        }
    }
    free(first);
    free(next);
    free(last);
    free(top);
    /* The meshes of a group's instances that are not read: their vertices only. */
    for (i = 0; i < g_scg_unread_n; i++) {
        const ScgUnread *u = &g_scg_unread[i];
        MeshReq *q;
        if (g_sinst[u->inst].scg_head < 0 || !req_room(*count)) continue;
        *reqs = g_reqs;
        q = &(*reqs)[*count];
        memset(q, 0, sizeof(*q));
        str_copy(q->file, sizeof(q->file), u->file);
        str_copy(q->name, sizeof(q->name), scg_pool(g_sinst[u->inst].name_off));
        q->flags = MESH_HIDDEN;
        q->obj_type = q->obj_number = q->dyn = q->sky_rec = -1;
        q->sky_own = q->sky_under = -1;
        q->reflect = -1;
        q->inst = u->inst;
        q->game_loads = g_scn_loads;
        q->bounds_only = 1;
        (*count)++;
    }
}

/* A mesh of a group's instance (world vertices): its vertices join each group that took the instance. */
void scg_points(const GmtMesh *mesh, int inst) {
    int p, i, v;
    if (!g_scg_n || inst < 0 || inst >= g_sinst_n) return;
    for (p = g_sinst[inst].scg_head; p >= 0; p = g_scg_pair[p].next) {
        ScnGroup *g = &g_scg[g_scg_pair[p].group];
        for (i = 0; i < mesh->prim_count; i++) {
            const GmtPrim *prim = &mesh->prims[i];
            if (!prim->verts) continue;
            if (g->npts + prim->vcount > g->ptcap) {
                int cap = g->ptcap ? g->ptcap : 1024;
                float *grown;
                while (cap < g->npts + prim->vcount) cap *= 2;
                grown = realloc(g->pts, (size_t)cap * 3 * sizeof(float));
                if (!grown) continue;
                g->pts = grown;
                g->ptcap = cap;
            }
            for (v = 0; v < prim->vcount; v++) memcpy(g->pts + (size_t)(g->npts + v) * 3, prim->verts + (size_t)v * 8, 3 * sizeof(float));
            g->npts += prim->vcount;
        }
    }
}

/* The ways a mesh of an instance is drawn: by the ordinary list (0) while its top-level instance is in it, and by each
   group that took the instance or one above it (1 + the group). */
int scg_paths(int inst, int out[SCG_PATHS]) {
    int n = 0, s = inst, p;
    if (!g_scg_n || inst < 0 || inst >= g_sinst_n) {
        out[0] = 0;
        return 1;
    }
    while (g_sinst[s].parent >= 0) s = g_sinst[s].parent;
    if (!g_sinst[s].taken) out[n++] = 0;
    for (s = inst; s >= 0; s = g_sinst[s].parent) {
        for (p = g_sinst[s].scg_head; p >= 0 && n < SCG_PATHS; p = g_scg_pair[p].next) out[n++] = 1 + g_scg_pair[p].group;
    }
    return n;
}

/* The eigenvalues and eigenvectors of a symmetric 3 x 3 matrix by Jacobi's rotations as the game does them (at most 50
   sweeps, a threshold of sum / 45 in the first four, an off-diagonal element dropped from the sixth sweep when it no
   longer changes the diagonal; the rotations made from the identity, no sorting). v's columns: the vectors. */
static void scg_jacobi(double a[3][3], double d[3], double v[3][3]) {
    double b[3], z[3];
    int p, q, j, sweep;
    for (p = 0; p < 3; p++) {
        for (q = 0; q < 3; q++) v[p][q] = p == q ? 1.0 : 0.0;
        b[p] = d[p] = a[p][p];
        z[p] = 0.0;
    }
    for (sweep = 0; sweep < 50; sweep++) {
        double sum = fabs(a[0][1]) + fabs(a[0][2]) + fabs(a[1][2]), tresh;
        if (sum == 0.0) break;
        tresh = sweep < 4 ? sum * (0.2 / 9.0) : 0.0;
        for (p = 0; p < 2; p++) {
            for (q = p + 1; q < 3; q++) {
                double apq = fabs(a[p][q]), g = 100.0 * apq;
                if (sweep > 4 && fabs(d[p]) == fabs(d[p] + g) && fabs(d[q]) == fabs(d[q] + g)) {
                    a[p][q] = 0.0;
                } else if (tresh < apq) {
                    double h = d[q] - d[p], t, c, s, tau;
                    if (fabs(h) == g + fabs(h)) {
                        t = a[p][q] / h;
                    } else {
                        double theta = h / a[p][q] * 0.5;
                        t = 1.0 / (sqrt(theta * theta + 1.0) + fabs(theta));
                        if (theta < 0.0) t = -t;
                    }
                    c = 1.0 / sqrt(t * t + 1.0);
                    s = c * t;
                    tau = s / (c + 1.0);
                    h = t * a[p][q];
                    z[p] -= h;
                    z[q] += h;
                    d[p] -= h;
                    d[q] += h;
                    a[p][q] = 0.0;
#define SCG_ROT(m, i, k, l, n)                         \
    do {                                               \
        double x_ = m[i][k], y_ = m[l][n];             \
        m[i][k] = x_ - (tau * x_ + y_) * s;            \
        m[l][n] = y_ + (x_ - tau * y_) * s;            \
    } while (0)
                    for (j = 0; j < p; j++) SCG_ROT(a, j, p, j, q);
                    for (j = p + 1; j < q; j++) SCG_ROT(a, p, j, j, q);
                    for (j = q + 1; j < 3; j++) SCG_ROT(a, p, j, q, j);
                    for (j = 0; j < 3; j++) SCG_ROT(v, j, p, j, q);
#undef SCG_ROT
                }
            }
        }
        for (p = 0; p < 3; p++) {
            b[p] += z[p];
            d[p] = b[p];
            z[p] = 0.0;
        }
    }
}

/* A group's bounds from its vertices. */
static void scg_bound(ScnGroup *g) {
    static const int tri[6][3] = {{0, 1, 5}, {1, 2, 6}, {2, 3, 7}, {3, 0, 4}, {7, 4, 5}, {2, 1, 0}};
    double sx = 0, sy = 0, sz = 0, sxx = 0, syy = 0, szz = 0, sxy = 0, sxz = 0, syz = 0, inv, c[3][3], d[3], v[3][3];
    double lo[3] = {1e12, 1e12, 1e12}, hi[3] = {-1e12, -1e12, -1e12}, r2 = 0.0, ax[3][3], mid[3];
    int i, k, j;
    g->bounded = 0;
    if (g->npts <= 0) return;
    for (i = 0; i < g->npts; i++) {
        const float *p = g->pts + (size_t)i * 3;
        double x = p[0], y = p[1], z = p[2];
        sxx += x * x;
        syy += y * y;
        szz += z * z;
        sxy += y * x;
        sxz += z * x;
        syz += z * y;
        sx += x;
        sy += y;
        sz += z;
    }
    inv = 1.0 / (double)g->npts;
    c[0][0] = inv * sxx - sx * inv * (sx * inv);
    c[0][1] = c[1][0] = inv * sxy - inv * sy * (sx * inv);
    c[0][2] = c[2][0] = inv * sxz - inv * sz * (sx * inv);
    c[1][1] = inv * syy - inv * sy * (inv * sy);
    c[1][2] = c[2][1] = inv * syz - inv * sz * (inv * sy);
    c[2][2] = inv * szz - inv * sz * (inv * sz);
    scg_jacobi(c, d, v);
    /* The box's axes: the vectors (rows); each vertex along them. */
    for (k = 0; k < 3; k++) {
        for (j = 0; j < 3; j++) ax[k][j] = v[j][k];
    }
    for (i = 0; i < g->npts; i++) {
        const float *p = g->pts + (size_t)i * 3;
        for (k = 0; k < 3; k++) {
            double t = ax[k][0] * p[0] + ax[k][1] * p[1] + ax[k][2] * p[2];
            if (t < lo[k]) lo[k] = t;
            if (t > hi[k]) hi[k] = t;
        }
    }
    {
        /* The corners (x, y, z along the axes): 0 (+ - -), 1 (+ - +), 2 (- - +), 3 (- - -), 4 (+ + -), 5 (+ + +), 6 (- + +),
           7 (- + -). */
        static const int sgn[8][3] = {{1, 0, 0}, {1, 0, 1}, {0, 0, 1}, {0, 0, 0}, {1, 1, 0}, {1, 1, 1}, {0, 1, 1}, {0, 1, 0}};
        for (i = 0; i < 8; i++) {
            for (j = 0; j < 3; j++) {
                double w = 0.0;
                for (k = 0; k < 3; k++) w += (sgn[i][k] ? hi[k] : lo[k]) * ax[k][j];
                g->corner[i][j] = (float)w;
            }
        }
    }
    for (k = 0; k < 3; k++) mid[k] = (lo[k] + hi[k]) * 0.5;
    for (j = 0; j < 3; j++) g->centre[j] = (float)(ax[0][j] * mid[0] + ax[1][j] * mid[1] + ax[2][j] * mid[2]);
    for (i = 0; i < g->npts; i++) {
        const float *p = g->pts + (size_t)i * 3;
        double dx = g->centre[0] - p[0], dy = g->centre[1] - p[1], dz = g->centre[2] - p[2], e = dx * dx + dy * dy + dz * dz;
        if (e >= r2) r2 = e;
    }
    g->radius = (float)sqrt(r2);
    for (i = 0; i < 6; i++) {
        const float *a = g->corner[tri[i][0]], *b = g->corner[tri[i][1]], *cc = g->corner[tri[i][2]];
        double e1[3], e2[3], n[3], l;
        for (j = 0; j < 3; j++) {
            e1[j] = (double)b[j] - a[j];
            e2[j] = (double)cc[j] - b[j];
        }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1];
        n[1] = e1[2] * e2[0] - e1[0] * e2[2];
        n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        l = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        l = l > 0.0 ? 1.0 / l : 0.0;
        for (j = 0; j < 3; j++) g->plane[i][j] = (float)(n[j] * l);
        g->plane[i][3] = -(g->plane[i][0] * a[0] + g->plane[i][1] * a[1] + g->plane[i][2] * a[2]);
    }
    g->bounded = 1;
}

void scg_bounds(void) {
    int i;
    for (i = 0; i < g_scg_n; i++) {
        scg_bound(&g_scg[i]);
        free(g_scg[i].pts);
        g_scg[i].pts = 0;
        g_scg[i].npts = g_scg[i].ptcap = 0;
    }
}

static float scg_d2(const ScnGroup *g, const float p[3]) {
    float dx = p[0] - g->centre[0], dy = p[1] - g->centre[1], dz = p[2] - g->centre[2];
    return dz * dz + (dy * dy + dx * dx);
}

/* The camera in front of the box's six faces (each facing in). */
static int scg_inside(const ScnGroup *g, const float p[3]) {
    int k;
    if (!g->bounded) return 0;
    for (k = 0; k < 6; k++) {
        if (g->plane[k][0] * p[0] + g->plane[k][2] * p[2] + g->plane[k][1] * p[1] + g->plane[k][3] < 0.0f) return 0;
    }
    return 1;
}

/* The current group for a camera. */
static void scg_current(const float eye[3]) {
    float best_d = 1.0e12f;
    int best = -1, i;
    if (g_scg_cur >= 0) {
        const ScnGroup *c = &g_scg[g_scg_cur];
        if (c->bounded && c->radius * c->radius > scg_d2(c, eye)) return;
        if (c->nadj > 0) {
            for (i = 0; i < c->nadj; i++) {
                const ScnGroup *g = &g_scg[c->adj[i]];
                float d2 = scg_d2(g, eye);
                if (g->bounded && d2 < best_d && scg_inside(g, eye)) {
                    best_d = d2;
                    best = c->adj[i];
                }
            }
            g_scg_cur = best;
            return;
        }
    }
    for (i = 0; i < g_scg_n; i++) {
        const ScnGroup *g = &g_scg[i];
        float d2;
        if ((g->flags & SCG_STORAGE) || !g->bounded) continue;
        d2 = scg_d2(g, eye);
        if (g->radius * g->radius > d2 && d2 < best_d && scg_inside(g, eye)) {
            best_d = d2;
            best = i;
        }
    }
    g_scg_cur = best;
}

/* The groups a view draws, and how many times. */
void scg_view(const float eye[3]) {
    int i, m = g_scg_method & 0x3000;
    g_scg_twice = 0;
    if (!g_scg_n || !g_scg_on) return;
    memset(g_scg_on, 0, (size_t)g_scg_n);
    if (!m) return;
    if (m == 0x1000) {
        scg_current(eye);
        if (g_scg_cur >= 0) {
            const ScnGroup *c = &g_scg[g_scg_cur];
            g_scg_on[g_scg_cur]++;
            for (i = 0; i < c->nlink; i++) g_scg_on[c->link[i]]++;
        }
    }
    if (m != 0x1000 || g_scg_cur < 0) {
        for (i = 0; i < g_scg_n; i++) {
            if (!(g_scg[i].flags & SCG_STORAGE)) g_scg_on[i]++;
        }
    }
    for (i = 0; i < g_scg_n; i++) {
        if (g_scg_on[i] > g_scg_twice) g_scg_twice = g_scg_on[i];
    }
    if (g_scg_twice < 2) g_scg_twice = 0;
    if (m == 0x1000 && g_scg_cur != g_scg_said) {
        /* Said in the log whenever the current group changes (tests). */
        char line[120];
        g_scg_said = g_scg_cur;
        snprintf(line, sizeof(line), "groups: current %s at (%.1f %.1f %.1f)", g_scg_cur >= 0 ? g_scg[g_scg_cur].name : "none", eye[0], eye[1], eye[2]);
        glview_log(line);
    }
}

/* The reflection mapper whose map a view draws (1 + its index; 0 an ordinary view, spec_scene_reflets 5.4): such a view
   draws only that mapper's lots (scg -(1 + its index): the Reflect meshes of its Reflector instances), an ordinary view
   never draws them. */
int g_refl_draw;

/* How many times this view draws a lot (0: not at all). */
int scg_times(const Batch *b) {
    if (b->scg < 0 || g_refl_draw) return b->scg == -g_refl_draw;
    return b->scg && g_scg_on ? g_scg_on[b->scg - 1] : 1;
}

/* A lot this view does not draw: VisGroups outside the run's mask, or its group not drawn. */
int lot_off(const Batch *b) {
    /* A region loaded at the load that a shown seen region hides (track_view.c) is off too. */
    return (b->vis & ~g_track_run_mask) || !scg_times(b) || (b->region && load_region_hidden(b->region));
}
typedef struct RmapMap {
    int type, size;
    GlTarget face[6];        /* CUBIC: the six faces; PLANAR, SPHERICAL: face[0] */
    unsigned cube;           /* CUBIC: the cube the materials read */
} RmapMap;
Mapper *g_rmap;
int g_rmap_n, g_rmap_cap, g_rmap_swallow = -1;
static RmapMap *g_rmap_map; /* by rank, kept for the run */
static int g_rmap_map_n;
static float g_rmap_car[3];
static int g_rmap_car_on, g_rmap_car_given;

int rmap_new(const char *name) {
    Mapper *m;
    if (g_rmap_n >= g_rmap_cap) {
        int cap = g_rmap_cap ? g_rmap_cap * 2 : 4;
        Mapper *grown = realloc(g_rmap, (size_t)cap * sizeof(Mapper));
        if (!grown) return -1;
        g_rmap = grown;
        g_rmap_cap = cap;
    }
    m = &g_rmap[g_rmap_n];
    memset(m, 0, sizeof(*m));
    str_copy(m->name, sizeof(m->name), name);
    m->type = RMAP_CUBIC;
    m->size = 32;
    m->rate = 1.0f;
    m->radius = 1.0f;
    m->head = 1;
    m->track_inst = -1;
    return g_rmap_n++;
}

/* A name as a value: trimmed, without its parentheses. */
static char *rmap_word(char *v) {
    char *s = str_trim(v);
    size_t n;
    if (*s == '(') s = str_trim(s + 1);
    n = strlen(s);
    if (n && s[n - 1] == ')') s[n - 1] = 0;
    return str_trim(s);
}

/* One line of a mapper's block, or of the lines its reader takes past a block without TrackingIns. */
void rmap_line(int k, const char *p) {
    Mapper *m;
    char v[96];
    float f;
    if (k < 0 || k >= g_rmap_n) return;
    m = &g_rmap[k];
    if (m->head) {
        if (scn_value(p, "Type", v, sizeof(v))) {
            const char *t = rmap_word(v);
            if (strcasecmp(t, "PLANAR") == 0) m->type = RMAP_PLANAR;
            else if (strcasecmp(t, "SPHERICAL") == 0) m->type = RMAP_SPHERICAL;
            else if (strcasecmp(t, "CUBIC") == 0) m->type = RMAP_CUBIC;
        }
        if (scn_floats(p, "TextureSize", &f, 1) == 1) m->size = file_ftoi(f);
        if (scn_floats(p, "UpdateRate", &f, 1) == 1) m->rate = f;
        if (scn_floats(p, "StaticSwitch", &f, 1) == 1) m->radius = f;
        if (scn_value(p, "TrackingIns", v, sizeof(v))) {
            str_copy(m->track.name, sizeof(m->track.name), rmap_word(v));
            m->track.before = g_sinst_n;
            m->head = 0;
        }
        return;
    }
    if (scn_value(p, "Reflector", v, sizeof(v))) {
        if (m->rname_n >= m->rname_cap) {
            int cap = m->rname_cap ? m->rname_cap * 2 : 8;
            RmapName *grown = realloc(m->rname, (size_t)cap * sizeof(RmapName));
            if (!grown) return;
            m->rname = grown;
            m->rname_cap = cap;
        }
        str_copy(m->rname[m->rname_n].name, sizeof(m->rname[0].name), rmap_word(v));
        m->rname[m->rname_n].before = g_sinst_n;
        m->rname_n++;
    }
}

/* The instance of that name among the first `before` read (file order), -1 none. */
static int rmap_find(const char *name, int before) {
    int i;
    if (!name[0]) return -1;
    for (i = 0; i < before && i < g_sinst_n; i++) {
        if (strcasecmp(scg_pool(g_sinst[i].name_off), name) == 0) return i;
    }
    return -1;
}

static int rmap_pow2(int v) {
    return v > 0 && v <= 4096 && (v & (v - 1)) == 0;
}
void track_rmap_test(int on) {
    g_rmap_test = on;
}

static void rmap_test_mapper(void) {
    int k, i;
    if (!g_rmap_test || g_rmap_n) return;
    k = rmap_new("WORLDREF");
    if (k < 0) return;
    g_rmap[k].size = 128;
    g_rmap[k].rate = 0.2f;
    g_rmap[k].radius = 3000.0f;
    g_rmap[k].head = 0;
    for (i = 0; i < g_sinst_n; i++) {
        const char *n = scg_pool(g_sinst[i].name_off);
        if (strncasecmp(n, "GSTAND", 6) != 0 && strncasecmp(n, "PITWALL", 7) != 0) continue;
        if (g_rmap[k].rname_n >= g_rmap[k].rname_cap) {
            int cap = g_rmap[k].rname_cap ? g_rmap[k].rname_cap * 2 : 8;
            RmapName *grown = realloc(g_rmap[k].rname, (size_t)cap * sizeof(RmapName));
            if (!grown) return;
            g_rmap[k].rname = grown;
            g_rmap[k].rname_cap = cap;
        }
        str_copy(g_rmap[k].rname[g_rmap[k].rname_n].name, sizeof(g_rmap[k].rname[0].name), n);
        g_rmap[k].rname[g_rmap[k].rname_n++].before = g_sinst_n;
    }
}

void rmap_resolve(void) {
    int k, i;
    rmap_test_mapper();
    for (k = 0; k < g_rmap_n; k++) {
        Mapper *m = &g_rmap[k];
        RmapMap *mp;
        char name[32], line[300];
        int faces = m->type == RMAP_CUBIC ? 6 : 1, f, made = 1;
        m->track_inst = rmap_find(m->track.name, m->track.before);
        free(m->refl);
        m->refl = m->rname_n ? malloc((size_t)m->rname_n * sizeof(int)) : 0;
        m->refl_n = 0;
        for (i = 0; i < m->rname_n && m->refl; i++) {
            int s = rmap_find(m->rname[i].name, m->rname[i].before), j;
            if (s < 0) {
                snprintf(line, sizeof(line), "reflection mapper %s: Reflector %s: Invalid reflector instance pointer", m->name, m->rname[i].name);
                glview_log(line);
                continue;
            }
            for (j = 0; j < m->refl_n && m->refl[j] != s; j++) {
            }
            if (j == m->refl_n) m->refl[m->refl_n++] = s;
        }
        /* Its views' reach (far x sqrt(tan^2 fx/2 + tan^2 fy/2), the largest of its views). */
        if (m->type == RMAP_CUBIC) m->reach = 2000.0f * sqrtf(2.0f) * tanf(0.5f * 1.5708897f);
        else if (m->type == RMAP_SPHERICAL) m->reach = 1000.0f * sqrtf(2.0f) * tanf(0.5f * 2.967236f);
        else m->reach = 1e30f;
        if (m->size <= 0) continue; /* no map (the game makes one for a size above 0) */
        if (!rmap_pow2(m->size)) {
            /* "Texture %s is not power of 2 size", "Error creating reflection mapper": the block's read fails, so does
               the scene's (it stops, "Error initializing scene file"), and the session's load stops there ("CUBE error
               loading scene file"). */
            snprintf(line, sizeof(line), "reflection mapper %s: Texture RMAP%03dTEX is not power of 2 size (%d): Error creating reflection mapper %s", m->name,
                     k, m->size, m->name);
            glview_log(line);
            g_scn.rmap_fail = 1;
            continue;
        }
        if (k >= g_rmap_map_n) {
            RmapMap *grown = realloc(g_rmap_map, (size_t)(k + 1) * sizeof(RmapMap));
            if (!grown) continue;
            memset(grown + g_rmap_map_n, 0, (size_t)(k + 1 - g_rmap_map_n) * sizeof(RmapMap));
            g_rmap_map = grown;
            g_rmap_map_n = k + 1;
        }
        mp = &g_rmap_map[k];
        if (mp->type != m->type || mp->size != m->size) {
            /* Another kind of map at this rank: the targets made again (a car may still hold the cube: kept). */
            for (f = 0; f < 6; f++) {
                if (mp->face[f].tex) gfx_target_free(&mp->face[f]);
            }
            mp->type = m->type;
            mp->size = m->size;
        }
        for (f = 0; f < faces; f++) {
            if (!mp->face[f].tex && !gfx_target_create(&mp->face[f], m->size, m->size, 1)) made = 0;
        }
        if (!made) {
            snprintf(line, sizeof(line), "reflection mapper %s: Error allocating reflection mapper target surface", m->name);
            glview_log(line);
            continue;
        }
        /* The cube made at once (blank until its first drawing), so that the materials hold it. */
        if (m->type == RMAP_CUBIC && !mp->cube) mp->cube = gfx_cube_from_targets(0, 0, m->size);
        m->ok = 1;
        /* Its timer starts with it, at the scene's load: the first frame finds it due. */
        m->last_us = thread_now_us();
        snprintf(name, sizeof(name), "RMAP%03dTEX", k);
        {
            static const char *const kinds2d[3] = {"0", "-1", "s"};
            int n = m->type == RMAP_CUBIC ? 1 : 3, j;
            for (j = 0; j < n && tex_room(); j++) {
                tex_key(name, m->type == RMAP_CUBIC ? "cube" : kinds2d[j], g_tex_name[g_tex_count], sizeof(g_tex_name[0]));
                g_tex[g_tex_count++] = m->type == RMAP_CUBIC ? mp->cube : mp->face[0].tex;
            }
        }
        snprintf(line, sizeof(line), "reflection mapper %s: %s %dx%d (%s), UpdateRate %.3f s, StaticSwitch %.2f m, TrackingIns %s, %d reflector(s) of %d named",
                 m->name, m->type == RMAP_CUBIC ? "CUBIC" : m->type == RMAP_SPHERICAL ? "SPHERICAL" : "PLANAR", m->size, m->size, name, m->rate,
                 m->radius, m->track_inst >= 0 ? m->track.name : "none", m->refl_n, m->rname_n);
        glview_log(line);
    }
}

/* The mappers' ways of drawing a mesh of an instance (lot keys scg -(1 + k)): those whose Reflector it is. */
int rmap_paths(int inst, int *out, int room) {
    int k, j, n = 0;
    for (k = 0; k < g_rmap_n && n < room; k++) {
        const Mapper *m = &g_rmap[k];
        if (!m->ok) continue;
        for (j = 0; j < m->refl_n; j++) {
            if (m->refl[j] == inst) {
                out[n++] = -(1 + k);
                break;
            }
        }
    }
    return n;
}

/* A mapper's map in use (track_unload and the borrowers keep it: it is the run's). */
int rmap_tex(unsigned tex) {
    int k, f;
    for (k = 0; tex && k < g_rmap_map_n; k++) {
        if (g_rmap_map[k].cube == tex) return 1;
        for (f = 0; f < 6; f++) {
            if (g_rmap_map[k].face[f].tex == tex) return 1;
        }
    }
    return 0;
}

void rmap_clear(void) {
    int k;
    for (k = 0; k < g_rmap_n; k++) {
        free(g_rmap[k].rname);
        free(g_rmap[k].refl);
    }
    g_rmap_n = 0;
    g_rmap_swallow = -1;
    g_rmap_car_on = g_rmap_car_given = 0;
}

void track_mapper_follow(const float pos[3]) {
    g_rmap_car_on = pos != 0;
    if (pos) g_rmap_car_given = 1;
    if (pos) memcpy(g_rmap_car, pos, sizeof(g_rmap_car));
}

int track_mappers(void) {
    return g_rmap_n;
}

int track_planar_mapper(void) {
    int k;
    for (k = 0; k < g_rmap_n; k++) {
        if (g_rmap[k].type == RMAP_PLANAR && g_rmap[k].ok) return 1;
    }
    return 0;
}

/* Port tool (test word "rmapshow"): the maps' pictures shown over the HUD. */
static int g_rmap_show;
void track_rmap_show(int on) {
    g_rmap_show = on;
}

int track_rmap_faces(int k, unsigned out[6]) {
    int f, n;
    if (!g_rmap_show || k < 0 || k >= g_rmap_n || !g_rmap[k].ok || k >= g_rmap_map_n) return 0;
    n = g_rmap[k].type == RMAP_CUBIC ? 6 : 1;
    for (f = 0; f < n; f++) out[f] = g_rmap_map[k].face[f].tex;
    return n;
}

/* A mapper's map drawn now (at the end of the mapper's render): its view(s) into its target(s), only its lots
   (g_refl_draw). */
static void rmap_render(int k, const float eye[3], const float target[3], const float up[3], float fov_y, float near_plane,
                        float far_plane) {
    /* Direct3D's faces (+x, -x, +y, -y, +z, -z): the axis looked along and the view's up (the game's angles). */
    static const float k_dir[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static const float k_up[6][3] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    const Mapper *m = &g_rmap[k];
    RmapMap *mp = &g_rmap_map[k];
    int n = m->size, f;
    g_refl_draw = k + 1;
    if (m->type == RMAP_CUBIC) {
        for (f = 0; f < 6; f++) {
            float t[3] = {m->center[0] + k_dir[f][0], m->center[1] + k_dir[f][1], m->center[2] + k_dir[f][2]};
            glview_target_bind(&mp->face[f], 0);
            track_set_lens(1.5708897f * 57.29578f, 0.3f);
            track_set_view_range(2000.0f, 1.0f);
            track_set_camera_up(k_up[f]);
            track_draw(0, 0, (float)n, (float)n, m->center, t, 0, 0);
        }
        glview_target_bind(0, 0);
        mp->cube = gfx_cube_from_targets(mp->cube, mp->face, n);
    } else if (m->type == RMAP_SPHERICAL) {
        static const float k_y[3] = {0, 1, 0};
        float t[3] = {m->center[0], m->center[1], m->center[2] + 1.0f};
        glview_target_bind(&mp->face[0], 0);
        track_set_lens(2.967236f * 57.29578f, 1.0f);
        track_set_view_range(1000.0f, 1.0f);
        track_set_camera_up(k_y);
        track_draw(0, 0, (float)n, (float)n, m->center, t, 0, 0);
        glview_target_bind(0, 0);
    } else if (spin_scene_plane() || g_scn.plane_on) {
        /* PLANAR (mode 2: the reflected copies alone): the main camera through the scene's plane (the last read: a car's
           GEN after the track's SCN), the picture turned over sideways as the copies' would be. */
        const float *pl = spin_scene_plane() ? spin_scene_plane() : g_scn.plane;
        float e2[3], t2[3], u2[3], de = 2.0f * (pl[0] * eye[0] + pl[1] * eye[1] + pl[2] * eye[2] + pl[3]);
        float dt = 2.0f * (pl[0] * target[0] + pl[1] * target[1] + pl[2] * target[2] + pl[3]);
        float du = 2.0f * (pl[0] * up[0] + pl[1] * up[1] + pl[2] * up[2]);
        int c;
        for (c = 0; c < 3; c++) {
            e2[c] = eye[c] - de * pl[c];
            t2[c] = target[c] - dt * pl[c];
            u2[c] = up[c] - du * pl[c];
        }
        glview_target_bind(&mp->face[0], 1);
        track_set_lens(fov_y, near_plane);
        track_set_view_range(far_plane, 1.0f);
        track_set_camera_up(u2);
        track_draw(0, 0, (float)n, (float)n, e2, t2, 0, 0);
        glview_target_bind(0, 0);
    } else {
        /* PLANAR without a plane: mode 2 draws the copies through the scene's reflection, the identity without a
           plane: the reflectors as the main camera sees them, their culling turned over (the back faces shown). */
        glview_target_bind(&mp->face[0], 0);
        glview_scene_flip(1);
        track_set_lens(fov_y, near_plane);
        track_set_view_range(far_plane, 1.0f);
        track_set_camera_up(up);
        track_draw(0, 0, (float)n, (float)n, eye, target, 0, 0);
        glview_scene_flip(0);
        glview_target_bind(0, 0);
    }
    g_refl_draw = 0;
}

void track_mappers_frame(const float eye[3], const float target[3], const float up[3], float fov_y, float near_plane, float far_plane) {
    static unsigned targets_epoch;
    uint64_t now;
    int k;
    if (!g_scene_loaded || !g_rmap_n) return;
    now = thread_now_us();
    if (gfx_targets_epoch() != targets_epoch) {
        /* The targets' pictures lost (the PC's device made again: its faces and cube cleared): a still mapper, drawn
           once, is drawn again at its timer's next turn, as the moving ones are. */
        targets_epoch = gfx_targets_epoch();
        for (k = 0; k < g_rmap_n; k++) g_rmap[k].drawn = 0;
    }
    for (k = 0; k < g_rmap_n; k++) {
        Mapper *m = &g_rmap[k];
        int car = 0, moving;
        if (!m->ok || k >= g_rmap_map_n) continue;
        /* WORLDREF has its car before the game's first picture (the cars are put on the track during the session's
           load); the port puts its field there a few frames in: WORLDREF waits for its first car. */
        if (!g_rmap_car_given && strcasecmp(m->name, "WORLDREF") == 0) continue;
        /* Its real-time timer, started with the mapper at the scene's load: once UpdateRate has run since it started,
           it starts again (~Reflection Map Seconds: at most that often, the console's cost). */
        if (!m->last_us) m->last_us = now;
        if ((double)(now - m->last_us) < (double)fmaxf(m->rate, port_value(PORT_RMAP_SECONDS)) * 1e6) continue;
        m->last_us = now;
        /* WORLDREF follows the car of the last display mode change to 0 or 2: a moving instance. */
        car = g_rmap_car_on && strcasecmp(m->name, "WORLDREF") == 0;
        moving = car || (m->track_inst >= 0 && g_sinst[m->track_inst].moveable);
        if (!moving && m->type != RMAP_PLANAR && m->drawn) continue;
        if (m->type == RMAP_PLANAR) {
            /* The main view's sphere (its whole frustum): every reflector it may show. */
            memcpy(m->center, eye, sizeof(m->center));
            m->reach = 1e30f;
        } else {
            float d[3];
            int c;
            if (car) {
                memcpy(m->center, g_rmap_car, sizeof(m->center));
            } else if (m->track_inst >= 0) {
                /* The instance's place (the game keeps the instance and takes its place): its first mesh's origin as
                   posed at its load, riding with its free object if it is one; an instance whose meshes the port does
                   not read: its Pos, else the middle of its meshes. */
                const ScnInst *si = &g_sinst[m->track_inst];
                float op[3], orot[9];
                if (si->obj >= 0 && objects_pose_drawn(si->obj, op, orot)) {
                    for (c = 0; c < 3; c++)
                        m->center[c] = op[c] + si->obj_off[0] * orot[c] + si->obj_off[1] * orot[3 + c] + si->obj_off[2] * orot[6 + c];
                } else if (si->place_req >= 0) {
                    memcpy(m->center, si->place, sizeof(m->center));
                } else {
                    for (c = 0; c < 3; c++) m->center[c] = si->own ? si->local[9 + c] : 0.5f * (si->ext_lo[c] + si->ext_hi[c]);
                }
            }
            /* Drawn only with the camera within StaticSwitch of its centre. */
            for (c = 0; c < 3; c++) d[c] = m->center[c] - eye[c];
            if (m->radius * m->radius < d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) continue;
        }
        {
            /* Its cost, said in the log every 50 maps (port tool: the console's line, ~Reflection Map Seconds). */
            static unsigned drawn_n;
            static double drawn_ms, worst_ms;
            uint64_t t0 = thread_now_us();
            double ms;
            /* the "perf" lines' zone of the reflections (gfx_gpu_zone) */
            int zone = gfx_gpu_zone(GFX_ZONE_REFLECTIONS);
            rmap_render(k, eye, target, up, fov_y, near_plane, far_plane);
            gfx_gpu_zone(zone);
            ms = (double)(thread_now_us() - t0) * 1e-3;
            drawn_ms += ms;
            if (ms > worst_ms) worst_ms = ms;
            if (++drawn_n % 50u == 0u) {
                char line[160];
                snprintf(line, sizeof(line), "reflection mappers: %u maps drawn, %.2f ms each on average (the last 50), worst %.2f ms",
                         drawn_n, drawn_ms / 50.0, worst_ms);
                glview_log(line);
                drawn_ms = worst_ms = 0;
            }
        }
        if (!m->drawn) {
            /* Said once in the log (tests). */
            char line[200];
            snprintf(line, sizeof(line), "reflection mapper %s: first drawn at (%.1f %.1f %.1f)%s", m->name, m->center[0], m->center[1], m->center[2],
                     car ? ", following WORLDREF's car" : "");
            glview_log(line);
        }
        m->drawn = 1;
    }
}

/* A lot of the mapper being drawn: its mesh's sphere (carried by mv, a Dyn's matrix; 0 for the fixed scene) meets the
   mapper's. */
int rmap_lot_in(const Batch *b, const float *mv) {
    const Mapper *m;
    float c[3], dx, dy, dz, r;
    int k;
    if (g_refl_draw <= 0 || g_refl_draw > g_rmap_n) return 0;
    m = &g_rmap[g_refl_draw - 1];
    if (b->rs[3] > 0.0f) {
        for (k = 0; k < 3; k++) c[k] = mv ? mv[k] * b->rs[0] + mv[4 + k] * b->rs[1] + mv[8 + k] * b->rs[2] + mv[12 + k] : b->rs[k];
        r = b->rs[3];
    } else {
        memcpy(c, b->c, sizeof(c));
        r = sqrtf(b->e[0] * b->e[0] + b->e[1] * b->e[1] + b->e[2] * b->e[2]);
    }
    dx = c[0] - m->center[0];
    dy = c[1] - m->center[1];
    dz = c[2] - m->center[2];
    r += m->reach;
    return dx * dx + dy * dy + dz * dz < r * r;
}

/* The groups as the load left them, said in the log (tests). */
void scg_log(void) {
    int i, k, taken = 0;
    char line[600];
    for (i = 0; i < g_sinst_n; i++) taken += g_sinst[i].taken;
    snprintf(line, sizeof(line), "groups: %d groups, GroupMethod %s, %d top-level instances taken from the ordinary list", g_scg_n,
             g_scn.group_method == 0x2000 ? "Dynamic" : g_scn.group_method == 0x1000 ? "LinkSingle" : "none", taken);
    glview_log(line);
    for (i = 0; i < g_scg_n; i++) {
        const ScnGroup *g = &g_scg[i];
        size_t n;
        /* The box's diagonal, corner 3 (- - -) to corner 5 (+ + +). */
        float dx = g->corner[5][0] - g->corner[3][0], dy = g->corner[5][1] - g->corner[3][1], dz = g->corner[5][2] - g->corner[3][2];
        n = (size_t)snprintf(line, sizeof(line), "group %s: %s, %d instances, %d lights taken, centre (%.2f %.2f %.2f), radius %.2f, diagonal %.2f, links",
                             g->name, g->flags & SCG_STORAGE ? "STORAGE" : g->flags & SCG_INSTANCE ? "INSTANCE" : "no type", g->members, g->lights,
                             g->centre[0], g->centre[1], g->centre[2], g->radius, sqrtf(dx * dx + dy * dy + dz * dz));
        for (k = 0; k < g->nlink && n < sizeof(line) - 40; k++) n += (size_t)snprintf(line + n, sizeof(line) - n, " %s", g_scg[g->link[k]].name);
        if (n < sizeof(line) - 20) n += (size_t)snprintf(line + n, sizeof(line) - n, ", adjacent");
        for (k = 0; k < g->nadj && n < sizeof(line) - 40; k++) n += (size_t)snprintf(line + n, sizeof(line) - n, " %s", g_scg[g->adj[k]].name);
        if (!g->bounded && n < sizeof(line) - 20) snprintf(line + n, sizeof(line) - n, " (no vertex: never current)");
        glview_log(line);
    }
}

/* The names go once the groups have taken what they name; the bounds once made. */
void scg_names_free(void) {
    int i, k;
    for (i = 0; i < g_scg_n; i++) {
        for (k = 0; k < SCG_LISTS; k++) {
            free(g_scg[i].names[k].off);
            memset(&g_scg[i].names[k], 0, sizeof(ScgNames));
        }
    }
    free(g_scg_pool);
    g_scg_pool = 0;
    g_scg_pool_n = g_scg_pool_cap = 0;
    free(g_scg_unread);
    g_scg_unread = 0;
    g_scg_unread_n = g_scg_unread_cap = 0;
}

void scg_free(void) {
    int i;
    scg_names_free();
    for (i = 0; i < g_scg_n; i++) {
        free(g_scg[i].link);
        free(g_scg[i].adj);
        free(g_scg[i].pts);
    }
    free(g_scg);
    free(g_scg_pair);
    free(g_scg_on);
    g_scg = 0;
    g_scg_pair = 0;
    g_scg_on = 0;
    g_scg_n = g_scg_cap = g_scg_pair_n = g_scg_pair_cap = 0;
    g_scg_cur = -1;
    g_scg_said = -2;
    g_scg_twice = 0;
}

void track_group_method(int method) {
    if (method == 0x1000 || method == 0x2000) g_scg_method = method;
}
