/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The wipers (wiperfile.h): the wiper files applied to the model, the blades' sweep on the rain, and Car Tool's
   wiper tool (its picks, outlines, glass and marks). */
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

/* path under the folder root (no case, either slash), 0 when it is not under it. */

/* The GEN's path under the game's GameData/Vehicles, '\' between its folders (the file's key). */
void wf_gen_key(const char *gen, char *out, size_t cap) {
    char base[PATH_CAP];
    const char *rel;
    size_t i;
    snprintf(base, sizeof(base), "%s/GameData/Vehicles", g_root);
    rel = path_under(gen, base);
    if (!rel) {
        rel = strrchr(gen, '/');
        if (!rel || (strrchr(gen, '\\') && strrchr(gen, '\\') > rel)) rel = strrchr(gen, '\\');
        rel = rel ? rel + 1 : gen;
    }
    str_copy(out, cap, rel);
    for (i = 0; out[i]; i++) out[i] = out[i] == '/' ? '\\' : out[i];
}

static int wf_key_eq(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = *a == '/' ? '\\' : (char)tolower((unsigned char)*a), y = *b == '/' ? '\\' : (char)tolower((unsigned char)*b);
        if (x != y) return 0;
    }
    return *a == *b;
}

static int wf_read(const char *path, WiperFile *f) {
    uint8_t *d = 0;
    size_t n = 0;
    char *t;
    int ok;
    if (!read_file(path, &d, &n) || !d) return 0;
    t = realloc(d, n + 1);
    if (!t) {
        free(d);
        return 0;
    }
    t[n] = 0;
    ok = wiper_file_parse(t, f);
    free(t);
    return ok;
}

/* Two MeshFile names the same file (no case; a folder written before one of them left out). */
static int wf_mesh_eq(const char *a, const char *b) {
    const char *x = a, *y = b, *s;
    if (strcasecmp(a, b) == 0) return 1;
    for (s = a; *s; s++) {
        if (*s == '/' || *s == '\\') x = s + 1;
    }
    for (s = b; *s; s++) {
        if (*s == '/' || *s == '\\') y = s + 1;
    }
    return strcasecmp(x, y) == 0;
}

/* The model's slot of the wiper file's blade k (WSLOTS: the game's rank, else 3 + k), -1 a blade not applied: a drawn
   blade (shader), or one of the game's two on a car whose own files turn them (wf_own). */
int wf_slot(int k) {
    const WiperFile *f = g_m->wf;
    int r;
    if (!f || !g_m->wf_on || k < 0 || k >= f->count || k >= WIPER_BLADES || f->blade[k].kind != WIPER_MODE_MESH) return -1;
    r = wiper_game_rank(f, k);
    if (r >= 0) return g_m->wf_own ? -1 : r;
    return 3 + k;
}

/* The file's blade a slot turns (-1 none). */
int wf_blade_of(int w) {
    const WiperFile *f = g_m->wf;
    int k;
    if (!f || !g_m->wf_on) return -1;
    for (k = 0; k < f->count && k < WIPER_BLADES; k++) {
        if (wf_slot(k) == w) return k;
    }
    return -1;
}

/* After the GEN is read: the model's file; a car whose own files turn the game's wipers keeps them, the file's blades of
   the port's only added (the modder's file beside the GEN, which a mod's export ships, unless the player's own is not
   an exported one); its blades of instances renamed as their slots'. */
void wf_begin(void) {
    WiperFile *f;
    char key[PATH_CAP], name[PATH_CAP], path[PATH_CAP], dir[PATH_CAP], line[PATH_CAP + 160];
    int src = 0, k, own;
    free(g_m->wf);
    g_m->wf = 0;
    g_m->wf_on = g_m->wf_src = g_m->wf_own = 0;
    if (!port_on(PORT_WIPER_FILES) || !g_m->graphics[0]) return;
    f = calloc(1, sizeof(*f));
    if (!f) return;
    wf_gen_key(g_m->graphics, key, sizeof(key));
    own = (dv_find(k_wiper_game_names[0]) >= 0 || dv_find(k_wiper_game_names[1]) >= 0) && (g_m->wiper[0].rate[1] > 0.0f || g_m->wiper[1].rate[1] > 0.0f);
    if (!g_body_load && g_wt_live) {
        memcpy(f, g_wt_live, sizeof(*f));
        src = f->mode != WIPER_MODE_NONE ? 3 : 0;
    } else {
        const char *wd = plat_wipers_dir();
        wiper_file_name(key, name, sizeof(name));
        snprintf(path, sizeof(path), "%s/%s", wd, name);
        /* (the player's file of a car since exported names the meshes the export replaced: the modder's is read) */
        if (wd[0] && wf_read(path, f) && wf_key_eq(f->gen, key) && !(own && f->exported)) src = 1;
        if (!src) {
            parent_of(g_m->graphics, dir, sizeof(dir));
            wiper_modder_name(g_m->graphics, name, sizeof(name));
            if (find_ci(dir, name, path, sizeof(path)) && wf_read(path, f)) src = 2;
        }
    }
    if (!src) {
        free(f);
        return;
    }
    g_m->wf = f;
    g_m->wf_src = src;
    g_m->wf_on = 1;
    g_m->wf_own = own;
    if (own) {
        snprintf(line, sizeof(line), "wipers: %s: its own files turn the game's wipers (WiperRates): only the %s wiper file's blades of the port's only are applied", key,
                 src == 1 ? "player's" : src == 2 ? "modder's" : "wiper tool's");
        glview_log(line);
    }
    for (k = 0; k < f->count && k < WIPER_BLADES; k++) {
        const WiperBlade *b = &f->blade[k];
        int i, w = wf_slot(k);
        if (w < 0 || !b->instance[0] || (b->mesh[0] && b->nfaces > 0)) continue;
        for (i = 0; i < g_inst_count; i++) {
            if (strcasecmp(g_inst[i].name, b->instance) == 0) {
                wslot_name(w, g_inst[i].name, sizeof(g_inst[i].name));
                break;
            }
        }
    }
    snprintf(line, sizeof(line), "wipers: %s: %s wiper file, %d blade(s)", key, src == 1 ? "the player's" : src == 2 ? "the modder's" : "the wiper tool's", f->count);
    glview_log(line);
}

/* A part's triangle t: its number in its primitive as loaded (wt_tri, the faces' numbers of wiperfile.h). */
#define WT_TRI(part, t) ((part)->wt_tri ? (part)->wt_tri[t] : (uint32_t)(t))

static void *wf_dup(const void *p, size_t n) {
    void *q = p ? malloc(n) : 0;
    if (q) memcpy(q, p, n);
    return q;
}

/* A mesh just adopted (its parts from `first`): the faces a blade of the file takes out of it go to that blade's
   instance (a new one under the root, as the export writes it), its part cut in two when it keeps others. */
void wf_split(const MeshReq *r, int first) {
    const WiperFile *f = g_m->wf;
    int k, end = g_part_count;
    if (!f || !g_m->wf_on) return;
    for (k = 0; k < f->count && k < WIPER_BLADES; k++) {
        const WiperBlade *b = &f->blade[k];
        int p, inst = -1, w = wf_slot(k);
        char iname[24];
        if (w < 0 || !b->mesh[0] || b->nfaces <= 0 || !wf_mesh_eq(r->file, b->mesh)) continue;
        wslot_name(w, iname, sizeof(iname));
        for (p = first; p < end; p++) {
            SpinPart *src = &g_parts[p], *dst;
            int t, nt = src->icount / 3, sel = 0, o = 0, q = 0;
            uint16_t *take;
            uint32_t *dmap, *smap;
            if (src->wt_blade || !src->indices) continue;
            for (t = 0; t < nt; t++) sel += wiper_has_face(b, WIPER_FACE(src->prim_rank, WT_TRI(src, t)));
            if (!sel) continue;
            if (inst < 0) {
                short root = dv_find("SLOT");
                inst = add_instance(iname);
                if (inst < 0) return;
                g_inst[inst].parent = root;
                g_inst[inst].moveable = 1;
                src = &g_parts[p];
            }
            if (sel == nt) {
                /* the whole primitive: the part itself goes */
                src->instance = inst;
                src->wt_blade = (int8_t)(k + 1);
                continue;
            }
            take = malloc((size_t)sel * 3 * sizeof(uint16_t));
            dmap = malloc((size_t)sel * sizeof(uint32_t));
            smap = malloc((size_t)(nt - sel + 1) * sizeof(uint32_t));
            if (!take || !dmap || !smap || !part_room(g_part_count + 1)) {
                free(take);
                free(dmap);
                free(smap);
                return;
            }
            src = &g_parts[p];
            dst = &g_parts[g_part_count];
            *dst = *src;
            dst->verts = wf_dup(src->verts, (size_t)src->vcount * 8 * sizeof(float));
            dst->uv4 = wf_dup(src->uv4, (size_t)src->vcount * 8 * sizeof(float));
            dst->colors = wf_dup(src->colors, (size_t)src->vcount * 2 * sizeof(uint32_t));
            dst->bump = wf_dup(src->bump, (size_t)src->vcount * 6 * sizeof(float));
            if (!dst->verts) {
                free(take);
                free(dmap);
                free(smap);
                free(dst->uv4);
                free(dst->colors);
                free(dst->bump);
                return;
            }
            for (t = 0; t < nt; t++) {
                const uint16_t *ix = src->indices + (size_t)t * 3;
                uint32_t was = WT_TRI(src, t);
                if (wiper_has_face(b, WIPER_FACE(src->prim_rank, was))) {
                    memcpy(take + (size_t)o * 3, ix, 3 * sizeof(uint16_t));
                    dmap[o++] = was;
                } else {
                    memmove(src->indices + (size_t)q * 3, ix, 3 * sizeof(uint16_t));
                    smap[q++] = was;
                }
            }
            src->icount = q * 3;
            free(src->wt_tri);
            src->wt_tri = smap;
            dst->wt_tri = dmap;
            dst->indices = take;
            dst->icount = o * 3;
            dst->instance = inst;
            dst->wt_blade = (int8_t)(k + 1);
            g_pend[g_part_count] = g_pend[p];
            g_pend_slot[g_part_count] = g_pend_slot[p];
            g_pend_span[g_part_count] = g_pend_span[p];
            g_part_count++;
        }
    }
}

/* A mesh just adopted (its parts from `first`): each part the wiper file's [Glass] names given the rain's glass (1) or
   left dry (2), the others as the rain finds them (0: rain_glass_prepare). */
void wf_glass_mark(const char *file, int first) {
    const WiperFile *f = g_m->wf_on ? g_m->wf : 0;
    int p;
    for (p = first; p < g_part_count; p++) {
        int i = f ? wiper_glass_find(f, file, g_parts[p].prim_rank) : -1;
        g_parts[p].wf_glass = (uint8_t)(i < 0 ? 0 : f->glass[i].on ? 1 : 2);
    }
}

/* The player's model in the wiper tool: the plain file of a mesh its file names (or the instance a blade takes), kept
   before it is parsed (the export edits these bytes), and the names of its meshes by their load's rank. */
void wf_keep_mesh(const MeshReq *r, const uint8_t *data, size_t size) {
    const WiperFile *f = g_m->wf;
    int k, want = 0;
    char orig[24] = "";
    if (!g_wt_keep || g_body_load || g_m != g_models[0] || !f) return;
    for (k = 0; k < f->count && k < WIPER_BLADES; k++) {
        const WiperBlade *b = &f->blade[k];
        char iname[24];
        int w = wf_slot(k);
        if (w < 0) continue;
        wslot_name(w, iname, sizeof(iname));
        if (b->mesh[0] && b->nfaces > 0 && wf_mesh_eq(r->file, b->mesh)) want = 1;
        if (b->instance[0] && !(b->mesh[0] && b->nfaces > 0) && r->inst >= 0 && strcasecmp(g_inst[r->inst].name, iname) == 0) {
            want = 1;
            str_copy(orig, sizeof(orig), b->instance);
        }
    }
    if (!want) return;
    {
        SpinWiperMesh *m = realloc(g_wt_mesh, sizeof(*m) * (size_t)(g_wt_mesh_n + 1));
        if (!m) return;
        g_wt_mesh = m;
        m = &g_wt_mesh[g_wt_mesh_n];
        memset(m, 0, sizeof(*m));
        m->plain = gmt_plain_copy(data, size, &m->size);
        if (!m->plain) return;
        str_copy(m->file, sizeof(m->file), r->file);
        str_copy(m->inst, sizeof(m->inst), orig[0] ? orig : r->inst >= 0 ? g_inst[r->inst].name : "");
        m->lod_in = r->lod_in;
        m->lod_out = r->lod_out;
        g_wt_mesh_n++;
    }
}

void wf_name_mesh(const char *file) {
    if (!g_wt_keep || g_body_load || g_m != g_models[0]) return;
    if (g_m->mesh_serial >= g_wt_names_n) {
        int n = g_m->mesh_serial + 64;
        char(*t)[64] = realloc(g_wt_names, sizeof(*t) * (size_t)n);
        if (!t) return;
        memset(t + g_wt_names_n, 0, sizeof(*t) * (size_t)(n - g_wt_names_n));
        g_wt_names = t;
        g_wt_names_n = n;
    }
    str_copy(g_wt_names[g_m->mesh_serial], sizeof(g_wt_names[0]), file);
}

/* Every mesh in: the file's blades turned as the game turns its wipers (spin_wipers_step), about their axis. */
/* A blade's pivot and axis from its file; a pivot or an axis the file leaves at 0 keeps the model's own (wiper_pivot: the
   blade instance's origin, its parent's y axis), which the tool then reads back (spin_wipers_now). */
void wf_place(int k, const WiperBlade *b) {
    int has_p = b->pivot[0] != 0.0f || b->pivot[1] != 0.0f || b->pivot[2] != 0.0f;
    int has_a = b->axis[0] != 0.0f || b->axis[1] != 0.0f || b->axis[2] != 0.0f;
    if (has_p || !g_m->wiper_pivot_ok[k]) memcpy(g_m->wiper_pivot[k], b->pivot, sizeof(g_m->wiper_pivot[k]));
    if (has_a) memcpy(g_m->wiper_axis[k], b->axis, sizeof(g_m->wiper_axis[k]));
    g_m->wiper_pivot_ok[k] = 1;
    /* its piece moved or turned (Move=, Turn=), its wait at the start (Delay=) */
    g_m->wiper_pm_on[k] = (unsigned char)wiper_blade_moved(b);
    if (g_m->wiper_pm_on[k]) wiper_blade_matrix(b, g_m->wiper_pm[k]);
    g_m->wiper_delay[k] = b->delay;
}

/* A slot's wiper from the file's blade: its angles and speed (the game's keys' meaning), at its start. */
static void wf_set(int w, const WiperBlade *b) {
    RvWiper *rw = &g_m->wiper[w];
    rw->angle[0] = b->angle[0] * 0.017453293f;
    rw->angle[1] = b->angle[1] * 0.017453293f;
    rw->rate[0] = rw->rate[1] = b->rate * 0.017453293f;
    rw->cur = rw->angle[0];
    rw->back = 0;
    wf_place(w, b);
    g_m->wiper_wait[w] = b->delay;
}

void wf_end(void) {
    const WiperFile *f = g_m->wf;
    int k;
    if (!f || !g_m->wf_on) return;
    for (k = 0; k < f->count && k < WIPER_BLADES; k++) {
        int w = wf_slot(k);
        if (w >= 0) wf_set(w, &f->blade[k]);
    }
    g_m->disp_roles_ok = 0;
}

void wf_views(void) {
    const WiperFile *f = g_m->wf;
    int w;
    if (!f || !g_m->wf_on) return;
    for (w = 0; w < WSLOTS; w++) {
        int k = wf_blade_of(w), in;
        char name[24];
        if (k < 0 || f->blade[k].view != WIPER_VIEW_COCKPIT) continue;
        wslot_name(w, name, sizeof(name));
        in = dv_find(name);
        if (in >= 0) g_inst[in].show = SHOW_COCKPIT;
    }
}

/* The cockpit (mode 1) draws the blades seen from the cockpit, the TV cockpit (2) those seen from outside (it shows the
   body, not the COCKPIT instance); the outside, the nose camera and the rear view's pre-drawing keep the game's rule,
   but for a blade of the cockpit's only, drawn as the COCKPIT instance is there. */
int wf_view_on(int w, int mode, int rear, int cockpit_drawn) {
    int k = wf_blade_of(w), view;
    if (k < 0) return -1;
    view = g_m->wf->blade[k].view;
    if (!rear && mode == 1) return view != WIPER_VIEW_OUTSIDE;
    if (!rear && mode == 2) return view != WIPER_VIEW_COCKPIT;
    if (view == WIPER_VIEW_COCKPIT) return cockpit_drawn != 0;
    return -1;
}
/* The lists of the load under way (load_vehicle_run): its search paths and MAS files, its MeshFile lines, its upgrade
   tokens; emptied when a load starts, given back when it ends (load_vehicle_do). */
GenDirs g_ld_dirs;
MeshReqs g_ld_reqs;
TokenDefs g_ld_defs;

void rain_slot_bind(int slot) {
    g_rain_bound = slot >= 0 && slot < RAIN_SLOTS;
    gfx_rain_car(g_rain_bound ? &g_rain_blk[slot] : 0);
}

static void wt_turn(const float v[3], const float n[3], float a, float out[3]);
static void wt_lay_point(const SpinPart *part, const float *v, float out[3]);

/* A turned piece's vertices one by one (wiper_line): the parts of wiper slot w's instance (lod_all 0: its nearest level
   of detail only), the vertices of their triangles (a piece detached from a mesh keeps the whole mesh's vertices), each
   where it is drawn at the blade's angle 0 (wt_lay_point, then its file's Move= and Turn=: wiper_pm). *it from zeros; 1
   while there is one (in p). */
typedef struct WlIt {
    int part, v;
} WlIt;
static int wl_next(int w, int lod_all, WlIt *it, float p[3]) {
    for (; it->part < g_part_count; it->part++, it->v = 0) {
        const SpinPart *part = &g_parts[it->part];
        int n, c;
        if (part->scene || part->instance != g_m->disp_role[DR_WIPER0 + w] || !part->verts || (!lod_all && part->lod_in > 0.0f)) continue;
        n = part->indices ? part->icount : part->vcount;
        if (it->v >= n) continue;
        wt_lay_point(part, part->verts + (size_t)(part->indices ? part->indices[it->v] : it->v) * 8, p);
        it->v++;
        if (g_m->wiper_pm_on[w]) {
            const float *m = g_m->wiper_pm[w];
            float q[3];
            for (c = 0; c < 3; c++) q[c] = m[c] * p[0] + m[4 + c] * p[1] + m[8 + c] * p[2] + m[12 + c];
            memcpy(p, q, sizeof(q));
        }
        return 1;
    }
    return 0;
}

/* A point p across wiper slot w's axis through its pivot: d (car space), its height h along the axis, its distance r
   from the axis. */
static void wl_across(int w, const float p[3], float d[3], float *h, float *r) {
    const float *pv = g_m->wiper_pivot[w], *ax = g_m->wiper_axis[w];
    int c;
    for (c = 0; c < 3; c++) d[c] = p[c] - pv[c];
    *h = d[0] * ax[0] + d[1] * ax[1] + d[2] * ax[2];
    for (c = 0; c < 3; c++) d[c] -= *h * ax[c];
    *r = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
}

/* ~Rain Wipers: the one rule of the surface a turned piece wipes (the game's WIPERLEFT and WIPERFIGHT, a wiper file's
   pieces), for the rain (rain_own_wipers) and for the wiper tool's wiped surface (spin_wipers_line): taken on the blade
   itself, not on its arm. The piece's vertices (wl_next) across the axis; its reach along the arm its wiper file's,
   else from the farthest vertex (the blade its outer 65 %, as the port's). Within the reach, in each of WL_RINGS rings,
   the vertices within 15 mm of the lowest toward its glass (the side of the glass's point nearest them: rainfx.h
   rainfx_glass_nearest; the rubber lies on the glass, the arm rides higher), their mean a point of the blade; the line
   through those points (their main axis), each point more than 2 cm off it left out once. rest: the blade's way from the
   pivot at angle 0 (unit, across the axis, outward along its line); off: the line's distance from the pivot along axis x
   rest (rainfx.h RainWiper off: the wiped surface then starts and ends along the blade however it leans on its arm).
   Without a vertex in the reach (or the reach empty) its vertices' mean way, off 0. 0 when the piece has no vertex or
   reaches less than 10 cm. */
#define WL_RINGS 16
static int wiper_line(int w, float rest[3], float *off, float *r0, float *r1) {
    const float *ax = g_m->wiper_axis[w];
    const WiperFile *f = g_m->wf_on ? g_m->wf : 0;
    float rmax = 0.0f, sum[3] = {0.0f, 0.0f, 0.0f}, cen[3] = {0.0f, 0.0f, 0.0f}, b1[3], b2[3], p[3], d[3], q[3], h, r, l, side = 1.0f;
    float low[WL_RINGS], sx[WL_RINGS], sy[WL_RINGS], mx = 0.0f, my = 0.0f, ux = 1.0f, uy = 0.0f;
    int sn[WL_RINGS], on[WL_RINGS], fb = wf_blade_of(w), lod_all, n = 0, m = 0, k, c, pass, kept;
    WlIt it;
    /* the nearest level of detail, else every one (a piece drawn only from afar) */
    for (lod_all = 0; lod_all < 2 && !n; lod_all++) {
        memset(&it, 0, sizeof(it));
        while (wl_next(w, lod_all, &it, p)) {
            wl_across(w, p, d, &h, &r);
            if (r > rmax) rmax = r;
            for (c = 0; c < 3; c++) sum[c] += d[c];
            n++;
        }
    }
    lod_all--;
    l = sqrtf(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
    if (!n || rmax < 0.1f || !(l > 0.0f)) return 0;
    *r0 = 0.35f * rmax;
    *r1 = rmax;
    if (f && fb >= 0) {
        *r0 = f->blade[fb].reach[0];
        *r1 = f->blade[fb].reach[1];
    }
    /* the plane's frame: b1 the vertices' mean way, b2 = axis x b1 */
    for (c = 0; c < 3; c++) b1[c] = sum[c] / l;
    b2[0] = ax[1] * b1[2] - ax[2] * b1[1];
    b2[1] = ax[2] * b1[0] - ax[0] * b1[2];
    b2[2] = ax[0] * b1[1] - ax[1] * b1[0];
    memcpy(rest, b1, sizeof(b1));
    *off = 0.0f;
    if (!(*r1 > *r0)) return 1;
    /* the side of its glass: the vertices within the reach above the glass's nearest point along the axis or below */
    memset(&it, 0, sizeof(it));
    while (wl_next(w, lod_all, &it, p)) {
        wl_across(w, p, d, &h, &r);
        if (r < *r0 || r > *r1) continue;
        for (c = 0; c < 3; c++) cen[c] += p[c];
        m++;
    }
    if (!m) return 1;
    for (c = 0; c < 3; c++) cen[c] /= (float)m;
    if (g_m->rg && rainfx_glass_nearest(g_m->rg, cen, q)) side = (cen[0] - q[0]) * ax[0] + (cen[1] - q[1]) * ax[1] + (cen[2] - q[2]) * ax[2] < 0.0f ? -1.0f : 1.0f;
    /* each ring's lowest toward the glass, then the mean of those within 15 mm of it */
    for (k = 0; k < WL_RINGS; k++) {
        low[k] = 1e30f;
        sx[k] = sy[k] = 0.0f;
        sn[k] = 0;
    }
    for (pass = 0; pass < 2; pass++) {
        memset(&it, 0, sizeof(it));
        while (wl_next(w, lod_all, &it, p)) {
            wl_across(w, p, d, &h, &r);
            if (r < *r0 || r > *r1) continue;
            k = (int)((r - *r0) / (*r1 - *r0) * (float)WL_RINGS);
            k = k < 0 ? 0 : k >= WL_RINGS ? WL_RINGS - 1 : k;
            h *= side;
            if (pass == 0) {
                if (h < low[k]) low[k] = h;
            } else if (h <= low[k] + 0.015f) {
                sx[k] += d[0] * b1[0] + d[1] * b1[1] + d[2] * b1[2];
                sy[k] += d[0] * b2[0] + d[1] * b2[1] + d[2] * b2[2];
                sn[k]++;
            }
        }
    }
    for (k = 0; k < WL_RINGS; k++) {
        on[k] = sn[k] > 0;
        if (on[k]) {
            sx[k] /= (float)sn[k];
            sy[k] /= (float)sn[k];
        }
    }
    /* the line through the rings' points (their main axis), the points more than 2 cm off it left out once */
    for (pass = 0; pass < 2; pass++) {
        float sxx = 0.0f, sxy = 0.0f, syy = 0.0f, t;
        kept = 0;
        mx = my = 0.0f;
        for (k = 0; k < WL_RINGS; k++) {
            if (!on[k]) continue;
            mx += sx[k];
            my += sy[k];
            kept++;
        }
        if (!kept) return 1;
        mx /= (float)kept;
        my /= (float)kept;
        if (kept < 2) {
            /* one ring: the blade along the radius through it */
            l = sqrtf(mx * mx + my * my);
            ux = l > 1e-6f ? mx / l : 1.0f;
            uy = l > 1e-6f ? my / l : 0.0f;
            break;
        }
        for (k = 0; k < WL_RINGS; k++) {
            if (!on[k]) continue;
            sxx += (sx[k] - mx) * (sx[k] - mx);
            sxy += (sx[k] - mx) * (sy[k] - my);
            syy += (sy[k] - my) * (sy[k] - my);
        }
        t = 0.5f * atan2f(2.0f * sxy, sxx - syy);
        ux = cosf(t);
        uy = sinf(t);
        if (pass == 0) {
            int out = 0;
            for (k = 0; k < WL_RINGS; k++) {
                if (on[k] && fabsf((sx[k] - mx) * uy - (sy[k] - my) * ux) > 0.02f) out++;
            }
            if (!out || kept - out < 2) break;
            for (k = 0; k < WL_RINGS; k++) {
                if (on[k] && fabsf((sx[k] - mx) * uy - (sy[k] - my) * ux) > 0.02f) on[k] = 0;
            }
        }
    }
    /* outward along the line; its distance from the pivot along axis x rest (ax x b1 = b2, ax x b2 = -b1) */
    if (mx * ux + my * uy < 0.0f) {
        ux = -ux;
        uy = -uy;
    }
    for (c = 0; c < 3; c++) rest[c] = ux * b1[c] + uy * b2[c];
    *off = my * ux - mx * uy;
    return 1;
}

int spin_wipers_line(int k, float rest[3], float *off) {
    SpinModel *was = g_m;
    float r0, r1;
    int w, ok = 0;
    use_player();
    dv_roles();
    w = wf_slot(k);
    if (w >= 0 && g_m->wiper_pivot_ok[w] && g_m->disp_role[DR_WIPER0 + w] >= 0) ok = wiper_line(w, rest, off, &r0, &r1);
    g_m = was;
    return ok;
}

/* ~Rain Wipers: the model's own wipers, given once to its glass (rainfx.h rainfx_glass_set_wipers) at the load, before
   the upload frees the pieces' CPU meshes wiper_line measures (the wiper tool keeps them: again after each change): the game's
   WIPERLEFT and WIPERFIGHT and a wiper file's turned pieces of the port's only (spin_wipers_step: about their axis
   through their pivot, from their first angle to their second at their second rate and back), the surface each wipes
   by the one rule of wiper_line (its blade's line and reach, its wiper file's width); a wiper file's drawn blades
   (shader) laid where it says, each on its own glass, along the radius. */
void rain_own_wipers(void) {
    RainWiper w[RAIN_WIPERS];
    const WiperFile *f = g_m->wf_on ? g_m->wf : 0;
    float period = 0.0f;
    int n = 0, k;
    g_m->rg_own_done = 1;
    g_m->rg_own_n = 0;
    if (!g_m->rg) return;
    rainfx_glass_reset_wipers(g_m->rg);
    dv_roles();
    for (k = 0; k < WSLOTS && n < RAIN_WIPERS; k++) {
        const RvWiper *rw = &g_m->wiper[k];
        float a = rw->angle[0], sweep = rw->angle[1] - rw->angle[0], rest[3], off, r0, r1;
        int fb = wf_blade_of(k);
        if (k == 2 || !g_m->wiper_pivot_ok[k] || !(sweep > 0.01f) || !(rw->rate[1] > 0.0f) || g_m->disp_role[DR_WIPER0 + k] < 0) continue;
        if (!wiper_line(k, rest, &off, &r0, &r1)) continue;
        memset(&w[n], 0, sizeof(w[n]));
        memcpy(w[n].pivot, g_m->wiper_pivot[k], sizeof(w[n].pivot));
        memcpy(w[n].axis, g_m->wiper_axis[k], sizeof(w[n].axis));
        /* the way at its first angle: the rest's turned by it about the axis, as gfx_mat_rotate turns the part */
        wt_turn(rest, g_m->wiper_axis[k], a, w[n].ref);
        w[n].r0 = r0;
        w[n].r1 = r1;
        w[n].off = off;
        w[n].half = f && fb >= 0 ? f->blade[fb].width : 0.012f;
        w[n].sweep = sweep;
        w[n].tol = 1.0f;
        w[n].law = 1;
        w[n].a0 = a;
        w[n].rate = rw->rate[1];
        g_m->rg_own_k[n++] = (signed char)k;
    }
    for (k = 0; f && k < f->count && k < WIPER_BLADES && n < RAIN_WIPERS; k++) {
        /* the file's drawn blades (shader): where it lays them */
        const WiperBlade *b = &f->blade[k];
        float sweep = (b->angle[1] - b->angle[0]) * 0.017453293f;
        if (b->kind != WIPER_MODE_SHADER || !(sweep > 0.01f)) continue;
        memset(&w[n], 0, sizeof(w[n]));
        memcpy(w[n].pivot, b->pivot, sizeof(w[n].pivot));
        memcpy(w[n].axis, b->axis, sizeof(w[n].axis));
        wt_turn(b->rest, b->axis, b->angle[0] * 0.017453293f, w[n].ref);
        w[n].r0 = b->reach[0];
        w[n].r1 = b->reach[1];
        w[n].sweep = sweep;
        w[n].half = b->width;
        w[n].tol = 1.0f;
        w[n].rate = b->rate * 0.017453293f;
        w[n].delay = b->delay;
        w[n].flat = b->glass[0] != 0;
        if (!(period > 0.0f) && b->rate > 0.0f) period = 2.0f * sweep / w[n].rate;
        g_m->rg_own_k[n++] = -1;
    }
    g_m->rg_own_n = n;
    if (n > 0) rainfx_glass_set_wipers(g_m->rg, w, n, period);
}

/* The model's own wipers' angles now (rainfx.h rainfx_wipers_now: the angle and 1 on the way back, of each), 0 none. */
const float *rain_own_angles(float own[2 * RAIN_WIPERS]) {
    int k;
    if (!g_m->rg_own_done) rain_own_wipers();
    if (g_m->rg_own_n <= 0) return 0;
    for (k = 0; k < g_m->rg_own_n; k++) {
        int w = g_m->rg_own_k[k];
        own[k * 2] = w >= 0 ? g_m->wiper[w].cur : 0.0f;
        own[k * 2 + 1] = w >= 0 && g_m->wiper[w].back ? 1.0f : 0.0f;
    }
    return own;
}
void rain_wipers_draw(const float *car_mv, const float pos[3], DrawCache *dc) {
    float xyz[RAIN_WIPERS * 44 * 3], uv[RAIN_WIPERS * 44 * 2], own[2 * RAIN_WIPERS], d2 = 0.0f;
    uint16_t idx[RAIN_WIPERS * 300];
    RainWiperNow now[RAIN_WIPERS];
    const RainFxNow *w = rainfx_now();
    int ni, k;
    if (!g_m->rg || !(w->I > 0.0f || w->W > 0.0f)) return;
    for (k = 0; k < 3; k++) d2 += (g_cam_eye[k] - pos[k]) * (g_cam_eye[k] - pos[k]);
    if (g_cam_valid && d2 > 80.0f * 80.0f) return;
    if (rainfx_wipers_now(g_draw_id, g_m->rg, rain_own_angles(own), now) <= 0) return;
    ni = rainfx_wipers_mesh(g_m->rg, now, xyz, RAIN_WIPERS * 44, idx, RAIN_WIPERS * 300);
    if (ni <= 0) return;
    cache_end(dc);
    gfx_rain_part(0, -1, 0);
    memset(uv, 0, sizeof(uv));
    g_cur_mv = car_mv;
    ffp_modelview();
    gfx_basic_texture(0);
    gfx_basic_lighting(0);
    gfx_blend(0);
    gfx_cull(0);
    gfx_depth_test(1);
    gfx_depth_write(1);
    gfx_basic_color(0.03f, 0.03f, 0.035f, 1.0f);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_client(xyz, uv);
    gfx_draw_indexed_client(idx, ni);
    gfx_basic_arrays_off(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_color(1, 1, 1, 1);
    gfx_basic_texture(1);
}

/* A part's point in the car (its layout's move, lay_mv). */
static void wt_lay_point(const SpinPart *part, const float *v, float out[3]) {
    int k;
    if (part->lay && part->lay <= g_m->lay_n) {
        const float *l = g_m->lay[part->lay - 1];
        for (k = 0; k < 3; k++) out[k] = v[0] * l[k] + v[1] * l[3 + k] + v[2] * l[6 + k] + l[9 + k];
    } else {
        memcpy(out, v, 3 * sizeof(float));
    }
}

/* Whether a part of the player's model is drawn at that distance in the view's mode (its LOD; dv_compute's switches). */
static int wt_part_seen(const SpinPart *part, float dist) {
    if (part->scene || !part->verts || !part->indices || part->icount < 3) return 0;
    if (dist < part->lod_in || (part->lod_out > 0.0f && dist >= part->lod_out)) return 0;
    /* (the view's own switches: its display mode, else the instances an outside or a cockpit view shows) */
    if (part_hidden(part)) return 0;
    return 1;
}

/* A part of the cockpit's own model: its instance or one above it shown in the cockpit's view alone (the COCKPIT
   instance, a blade seen from the cockpit only). */
static int wt_inst_inside(int inst) {
    int i, guard;
    for (i = inst, guard = 0; i >= 0 && i < g_inst_count && guard < g_inst_count; i = g_inst[i].parent, guard++) {
        if (g_inst[i].show == SHOW_COCKPIT) return 1;
    }
    return 0;
}

static int wt_part_inside(const SpinPart *part) {
    return wt_inst_inside(part->instance);
}

/* A part's point where it is drawn now (wt_lay_point, then its wiper's placement: wiper_matrix). */
static void wt_drawn_point(const SpinPart *part, const float *v, const float *wm, float out[3]) {
    float p[3];
    int k;
    wt_lay_point(part, v, p);
    if (!wm) {
        memcpy(out, p, sizeof(p));
        return;
    }
    for (k = 0; k < 3; k++) out[k] = wm[k] * p[0] + wm[4 + k] * p[1] + wm[8 + k] * p[2] + wm[12 + k];
}

/* The tool's hidden parts (spin_wipers_hide): by instance and by mesh (their load's rank). */
static unsigned char g_wt_hide_inst[512], g_wt_hide_mesh[1024];
static int g_wt_hide_any;

int wt_hidden(const SpinPart *part) {
    if (!g_wt_hide_any || g_m != g_models[0]) return 0;
    if (part->instance >= 0 && part->instance < 512 && g_wt_hide_inst[part->instance]) return 1;
    return part->mesh_no >= 0 && part->mesh_no < 1024 && g_wt_hide_mesh[part->mesh_no];
}

int spin_wipers_pick(const float o[3], const float d[3], int through_outside, SpinPick *out) {
    SpinModel *was = g_m;
    float best = 1e30f;
    int p, t, hit = 0;
    use_player();
    memset(out, 0, sizeof(*out));
    if (g_dv_mode >= 0) dv_compute(g_dv_mode, 0);
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        float c[3], dist, wmat[16];
        const float *wm = 0;
        int k, w;
        wt_lay_point(part, part->lod_c, c);
        for (k = 0, dist = 0.0f; k < 3; k++) dist += (c[k] - o[k]) * (c[k] - o[k]);
        if (!wt_part_seen(part, sqrtf(dist)) || wt_hidden(part)) continue;
        w = part_wiper(part);
        if (through_outside && (w >= 0 || part->wt_blade) && !wt_part_inside(part)) continue;
        if (w >= 0) {
            wiper_matrix(w, wmat);
            wm = wmat;
        }
        for (t = 0; t + 2 < part->icount; t += 3) {
            float a[3], b[3], cc[3], e1[3], e2[3], pv[3], tv[3], qv[3], det, u, v, s;
            wt_drawn_point(part, part->verts + (size_t)part->indices[t] * 8, wm, a);
            wt_drawn_point(part, part->verts + (size_t)part->indices[t + 1] * 8, wm, b);
            wt_drawn_point(part, part->verts + (size_t)part->indices[t + 2] * 8, wm, cc);
            for (k = 0; k < 3; k++) {
                e1[k] = b[k] - a[k];
                e2[k] = cc[k] - a[k];
            }
            pv[0] = d[1] * e2[2] - d[2] * e2[1];
            pv[1] = d[2] * e2[0] - d[0] * e2[2];
            pv[2] = d[0] * e2[1] - d[1] * e2[0];
            det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
            if (fabsf(det) < 1e-12f) continue;
            for (k = 0; k < 3; k++) tv[k] = o[k] - a[k];
            u = (tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2]) / det;
            if (u < 0.0f || u > 1.0f) continue;
            qv[0] = tv[1] * e1[2] - tv[2] * e1[1];
            qv[1] = tv[2] * e1[0] - tv[0] * e1[2];
            qv[2] = tv[0] * e1[1] - tv[1] * e1[0];
            v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) / det;
            if (v < 0.0f || u + v > 1.0f) continue;
            s = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) / det;
            if (s <= 0.0f || s >= best) continue;
            best = s;
            hit = 1;
            out->t = s;
            for (k = 0; k < 3; k++) out->p[k] = o[k] + d[k] * s;
            out->n[0] = e1[1] * e2[2] - e1[2] * e2[1];
            out->n[1] = e1[2] * e2[0] - e1[0] * e2[2];
            out->n[2] = e1[0] * e2[1] - e1[1] * e2[0];
            memcpy(out->corner[0], a, sizeof(a));
            memcpy(out->corner[1], b, sizeof(b));
            memcpy(out->corner[2], cc, sizeof(cc));
            out->part = p;
            out->prim = part->prim_rank;
            out->tri = (int)WT_TRI(part, t / 3);
            out->blade = part->wt_blade ? part->wt_blade : w >= 0 ? 1 + wf_blade_of(w) : 0;
            out->slot = w;
            out->inst_no = part->instance;
            out->inside = wt_part_inside(part);
            out->mesh_no = part->mesh_no;
            out->glass = part->rg_at != 0;
            str_copy(out->inst, sizeof(out->inst), part->instance >= 0 ? g_inst[part->instance].name : "");
            str_copy(out->mesh, sizeof(out->mesh), g_wt_names && part->mesh_no >= 0 && part->mesh_no < g_wt_names_n ? g_wt_names[part->mesh_no] : "");
        }
    }
    if (hit) {
        float l = sqrtf(out->n[0] * out->n[0] + out->n[1] * out->n[1] + out->n[2] * out->n[2]);
        int k;
        if (l > 0.0f)
            for (k = 0; k < 3; k++) out->n[k] /= l;
        /* the face's side the ray comes from */
        if (out->n[0] * d[0] + out->n[1] * d[1] + out->n[2] * d[2] > 0.0f)
            for (k = 0; k < 3; k++) out->n[k] = -out->n[k];
        out->hit = 1;
    }
    g_m = was;
    return hit;
}

/* A mesh's faces as the tool numbers them: each one's part (fp) and triangle there (ft), of the player's model's parts
   of the mesh mesh_no not detached into a blade; their count (the lists malloc'd, freed by mesh_faces_free). */
typedef struct MeshFaces {
    int *fp, *ft, total;
} MeshFaces;

static int mesh_part_kept(int p, int mesh_no) {
    return g_parts[p].mesh_no == mesh_no && g_parts[p].verts && g_parts[p].indices && !g_parts[p].wt_blade;
}

static void mesh_faces_free(MeshFaces *m) {
    free(m->fp);
    free(m->ft);
    memset(m, 0, sizeof(*m));
}

static int mesh_faces_list(int mesh_no, MeshFaces *m) {
    int p, at = 0;
    memset(m, 0, sizeof(*m));
    for (p = 0; p < g_part_count; p++)
        if (mesh_part_kept(p, mesh_no)) m->total += g_parts[p].icount / 3;
    m->fp = malloc(sizeof(int) * ((size_t)m->total + 1));
    m->ft = malloc(sizeof(int) * ((size_t)m->total + 1));
    if (!m->fp || !m->ft) {
        mesh_faces_free(m);
        return 0;
    }
    for (p = 0; p < g_part_count; p++) {
        int t;
        if (!mesh_part_kept(p, mesh_no)) continue;
        for (t = 0; t < g_parts[p].icount / 3; t++, at++) {
            m->fp[at] = p;
            m->ft[at] = t;
        }
    }
    return m->total;
}

/* The mesh's faces chosen (in[i] set; every one when in is 0) as WIPER_FACE numbers, sorted (the parts of one mesh
   come in their primitives' order); their count, at most cap. */
static int mesh_faces_out(const MeshFaces *m, const unsigned char *in, uint32_t *face, int cap) {
    int i, k, n = 0;
    for (i = 0; i < m->total && n < cap; i++) {
        if (!in || in[i]) face[n++] = WIPER_FACE(g_parts[m->fp[i]].prim_rank, WT_TRI(&g_parts[m->fp[i]], m->ft[i]));
    }
    for (i = 1; i < n; i++) {
        uint32_t x = face[i];
        for (k = i; k > 0 && face[k - 1] > x; k--) face[k] = face[k - 1];
        face[k] = x;
    }
    return n;
}

int spin_wipers_mesh_faces(int mesh_no, uint32_t *face, int cap) {
    SpinModel *was = g_m;
    MeshFaces m;
    int n = 0;
    use_player();
    if (mesh_faces_list(mesh_no, &m)) n = mesh_faces_out(&m, 0, face, cap);
    mesh_faces_free(&m);
    g_m = was;
    return n;
}

/* The faces of the picked part's mesh joined to the picked one by shared corners (to the tenth of a millimetre): the
   piece it is part of (a blade is usually a piece of its own), sorted; their count (at most cap). */
int spin_wipers_piece(const SpinPick *seed, uint32_t *face, int cap) {
    SpinModel *was = g_m;
    int n = 0, grew = 1, i, total, at;
    unsigned char *in;
    int *fp, *ft;
    MeshFaces m;
    use_player();
    if (!seed->hit || seed->part < 0 || seed->part >= g_part_count || !mesh_faces_list(g_parts[seed->part].mesh_no, &m)) {
        g_m = was;
        return 0;
    }
    total = m.total;
    fp = m.fp;
    ft = m.ft;
    in = calloc((size_t)total + 1, 1);
    if (!in) {
        mesh_faces_free(&m);
        g_m = was;
        return 0;
    }
    for (at = 0; at < total; at++)
        if (fp[at] == seed->part && (int)WT_TRI(&g_parts[fp[at]], ft[at]) == seed->tri) in[at] = 1;
    /* grown by corners until nothing joins (a few passes: blades are small) */
    while (grew) {
        grew = 0;
        for (i = 0; i < total; i++) {
            const SpinPart *a;
            int ka;
            if (in[i]) continue;
            a = &g_parts[fp[i]];
            for (ka = 0; ka < 3 && !in[i]; ka++) {
                const float *va = a->verts + (size_t)a->indices[ft[i] * 3 + ka] * 8;
                int j;
                for (j = 0; j < total && !in[i]; j++) {
                    const SpinPart *b;
                    int kb;
                    if (!in[j]) continue;
                    b = &g_parts[fp[j]];
                    for (kb = 0; kb < 3; kb++) {
                        const float *vb = b->verts + (size_t)b->indices[ft[j] * 3 + kb] * 8;
                        if (fabsf(va[0] - vb[0]) < 1e-4f && fabsf(va[1] - vb[1]) < 1e-4f && fabsf(va[2] - vb[2]) < 1e-4f) {
                            in[i] = 1;
                            grew = 1;
                            break;
                        }
                    }
                }
            }
        }
    }
    n = mesh_faces_out(&m, in, face, cap);
    free(in);
    mesh_faces_free(&m);
    g_m = was;
    return n;
}

/* The tool's parts list: each instance holding parts of the player's model (by its number, its depth under the root),
   then its meshes (by their load's rank). */
int spin_wipers_outline(SpinOutline *out, int cap) {
    SpinModel *was = g_m;
    int i, p, n = 0;
    use_player();
    for (i = 0; i < g_inst_count && n < cap; i++) {
        int tris = 0, depth = 0, up, guard = 0, at, w;
        for (p = 0; p < g_part_count; p++) {
            if (g_parts[p].instance == i && !g_parts[p].scene && g_parts[p].indices) tris += g_parts[p].icount / 3;
        }
        if (!tris) continue;
        for (up = g_inst[i].parent; up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++) depth++;
        at = n;
        memset(&out[n], 0, sizeof(out[n]));
        out[n].kind = 1;
        out[n].id = i;
        out[n].parent = -1;
        out[n].depth = depth;
        str_copy(out[n].name, sizeof(out[n].name), g_inst[i].name);
        out[n].tris = tris;
        w = wslot_of_name(g_inst[i].name);
        out[n].blade = w >= 0 ? 1 + wf_blade_of(w) : 0;
        out[n].hidden = i < 512 && g_wt_hide_inst[i];
        out[n].inside = wt_inst_inside(i);
        n++;
        /* its meshes, each once */
        for (p = 0; p < g_part_count && n < cap; p++) {
            const SpinPart *part = &g_parts[p];
            int q, seen = 0, mt = 0, glass = 0;
            if (part->instance != i || part->scene || !part->indices) continue;
            for (q = at + 1; q < n && !seen; q++) seen = out[q].id == part->mesh_no;
            if (seen) continue;
            for (q = p; q < g_part_count; q++) {
                if (g_parts[q].instance == i && g_parts[q].mesh_no == part->mesh_no && g_parts[q].indices && !g_parts[q].scene) {
                    mt += g_parts[q].icount / 3;
                    glass |= g_parts[q].rg_at != 0;
                }
            }
            memset(&out[n], 0, sizeof(out[n]));
            out[n].kind = 2;
            out[n].id = part->mesh_no;
            out[n].parent = i;
            out[n].depth = depth + 1;
            str_copy(out[n].name, sizeof(out[n].name), g_wt_names && part->mesh_no >= 0 && part->mesh_no < g_wt_names_n ? g_wt_names[part->mesh_no] : "?");
            out[n].tris = mt;
            out[n].blade = out[at].blade ? out[at].blade : part->wt_blade;
            out[n].glass = glass;
            out[n].hidden = part->mesh_no >= 0 && part->mesh_no < 1024 && g_wt_hide_mesh[part->mesh_no];
            out[n].inside = out[at].inside;
            n++;
        }
    }
    g_m = was;
    return n;
}

/* Each part of the player's model: its row in the tool's last glass list (spin_wipers_glass_parts), -1 none; the parts
   it was made for (a load since: no row). */
static int *g_wt_glass_row;
static int g_wt_glass_rows;

int spin_wipers_glass_parts(SpinGlassPart *out, int cap) {
    SpinModel *was = g_m;
    float lo[3], hi[3], mid;
    int p, n = 0, k;
    use_player();
    free(g_wt_glass_row);
    g_wt_glass_row = g_part_count > 0 ? malloc(sizeof(int) * (size_t)g_part_count) : 0;
    g_wt_glass_rows = g_wt_glass_row ? g_part_count : 0;
    if (!g_wt_glass_row || !g_wt_names) {
        g_m = was;
        return 0;
    }
    rain_body_box(lo, hi);
    mid = 0.5f * (lo[1] + hi[1]);
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        const char *mesh;
        g_wt_glass_row[p] = -1;
        if (!glass_candidate(part) || part->mesh_no < 0 || part->mesh_no >= g_wt_names_n || !g_wt_names[part->mesh_no][0]) continue;
        mesh = g_wt_names[part->mesh_no];
        for (k = 0; k < n && !(out[k].prim == part->prim_rank && wf_mesh_eq(out[k].mesh, mesh)); k++) {
        }
        if (k == n) {
            if (n >= cap) continue;
            memset(&out[n], 0, sizeof(out[n]));
            str_copy(out[n].mesh, sizeof(out[n].mesh), mesh);
            out[n].prim = part->prim_rank;
            out[n].part = p;
            n++;
        }
        g_wt_glass_row[p] = k;
        out[k].tris += part->icount / 3;
        out[k].inside |= part->instance >= 0 && part->instance < g_inst_count && (g_inst[part->instance].show & SHOW_COCKPIT) != 0;
        out[k].autod |= glass_auto(part, mid);
    }
    g_m = was;
    return n;
}

void spin_wipers_hide(int kind, int id, int on) {
    int k;
    if (kind == 1 && id >= 0 && id < 512) g_wt_hide_inst[id] = (unsigned char)(on != 0);
    else if (kind == 2 && id >= 0 && id < 1024) g_wt_hide_mesh[id] = (unsigned char)(on != 0);
    else if (kind == 0) {
        memset(g_wt_hide_inst, 0, sizeof(g_wt_hide_inst));
        memset(g_wt_hide_mesh, 0, sizeof(g_wt_hide_mesh));
    }
    g_wt_hide_any = 0;
    for (k = 0; k < 512 && !g_wt_hide_any; k++) g_wt_hide_any = g_wt_hide_inst[k];
    for (k = 0; k < 1024 && !g_wt_hide_any; k++) g_wt_hide_any = g_wt_hide_mesh[k];
}

/* 1 when a part is the file's blade k's piece (an instance it renamed, a piece it detached). */
static int wt_blade_part(const SpinPart *part, int k) {
    int w = wf_slot(k);
    if (part->wt_blade == k + 1) return 1;
    return w >= 0 && part->instance >= 0 && part->instance == g_m->disp_role[DR_WIPER0 + w];
}

int spin_wipers_box(int kind, int id, float lo[3], float hi[3]) {
    SpinModel *was = g_m;
    int p, v, c, any = 0;
    use_player();
    dv_roles();
    for (c = 0; c < 3; c++) {
        lo[c] = 1e9f;
        hi[c] = -1e9f;
    }
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->scene || !part->verts || part->lod_in > 0.0f) continue;
        if (kind == 1 ? part->instance != id : kind == 2 ? part->mesh_no != id : kind == 3 ? !wt_blade_part(part, id) : 0) continue;
        /* the whole car: its markers and dummies of a triangle or two (often far from it) left out */
        if (!kind && part->icount < 12) continue;
        /* the vertices its triangles use: a piece detached from a mesh keeps the whole mesh's vertices */
        for (v = 0; v < (part->indices ? part->icount : part->vcount); v++) {
            float q[3];
            wt_lay_point(part, part->verts + (size_t)(part->indices ? part->indices[v] : v) * 8, q);
            for (c = 0; c < 3; c++) {
                if (q[c] < lo[c]) lo[c] = q[c];
                if (q[c] > hi[c]) hi[c] = q[c];
            }
            any = 1;
        }
    }
    g_m = was;
    return any;
}

/* The nearest of the cabin's glass (its parts with the windscreen's unwrap, ~Rain Windscreen) a ray meets, whatever
   the view: its distance in *t; 1 found. */
int spin_wipers_glass_ray(const float o[3], const float d[3], float *t) {
    SpinModel *was = g_m;
    float best = 1e30f;
    int p, i, k, hit = 0;
    use_player();
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (!part->rg_at || !part->verts || !part->indices || part->lod_in > 0.0f) continue;
        for (i = 0; i + 2 < part->icount; i += 3) {
            float a[3], b[3], c[3], e1[3], e2[3], pv[3], tv[3], qv[3], det, u, v, s;
            wt_lay_point(part, part->verts + (size_t)part->indices[i] * 8, a);
            wt_lay_point(part, part->verts + (size_t)part->indices[i + 1] * 8, b);
            wt_lay_point(part, part->verts + (size_t)part->indices[i + 2] * 8, c);
            for (k = 0; k < 3; k++) {
                e1[k] = b[k] - a[k];
                e2[k] = c[k] - a[k];
            }
            pv[0] = d[1] * e2[2] - d[2] * e2[1];
            pv[1] = d[2] * e2[0] - d[0] * e2[2];
            pv[2] = d[0] * e2[1] - d[1] * e2[0];
            det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
            if (fabsf(det) < 1e-12f) continue;
            for (k = 0; k < 3; k++) tv[k] = o[k] - a[k];
            u = (tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2]) / det;
            if (u < 0.0f || u > 1.0f) continue;
            qv[0] = tv[1] * e1[2] - tv[2] * e1[1];
            qv[1] = tv[2] * e1[0] - tv[0] * e1[2];
            qv[2] = tv[0] * e1[1] - tv[1] * e1[0];
            v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) / det;
            if (v < 0.0f || u + v > 1.0f) continue;
            s = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) / det;
            if (s < best) {
                best = s;
                hit = 1;
            }
        }
    }
    if (hit) *t = best;
    g_m = was;
    return hit;
}

/* The point of the triangle (a, b, c) nearest p: a corner, a point of an edge or of the face, by the region p projects
   into. */
static void wt_tri_nearest(const float p[3], const float a[3], const float b[3], const float c[3], float out[3]) {
    float ab[3], ac[3], ap[3], bp[3], cp[3], d1, d2, d3, d4, d5, d6, va, vb, vc, v, w;
    int k;
    for (k = 0; k < 3; k++) {
        ab[k] = b[k] - a[k];
        ac[k] = c[k] - a[k];
        ap[k] = p[k] - a[k];
        bp[k] = p[k] - b[k];
        cp[k] = p[k] - c[k];
    }
    d1 = ab[0] * ap[0] + ab[1] * ap[1] + ab[2] * ap[2];
    d2 = ac[0] * ap[0] + ac[1] * ap[1] + ac[2] * ap[2];
    d3 = ab[0] * bp[0] + ab[1] * bp[1] + ab[2] * bp[2];
    d4 = ac[0] * bp[0] + ac[1] * bp[1] + ac[2] * bp[2];
    d5 = ab[0] * cp[0] + ab[1] * cp[1] + ab[2] * cp[2];
    d6 = ac[0] * cp[0] + ac[1] * cp[1] + ac[2] * cp[2];
    vc = d1 * d4 - d3 * d2;
    vb = d5 * d2 - d1 * d6;
    va = d3 * d6 - d5 * d4;
    if (d1 <= 0.0f && d2 <= 0.0f) {
        memcpy(out, a, 3 * sizeof(float));
    } else if (d3 >= 0.0f && d4 <= d3) {
        memcpy(out, b, 3 * sizeof(float));
    } else if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        v = d1 / (d1 - d3);
        for (k = 0; k < 3; k++) out[k] = a[k] + ab[k] * v;
    } else if (d6 >= 0.0f && d5 <= d6) {
        memcpy(out, c, 3 * sizeof(float));
    } else if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        w = d2 / (d2 - d6);
        for (k = 0; k < 3; k++) out[k] = a[k] + ac[k] * w;
    } else if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) {
        w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        for (k = 0; k < 3; k++) out[k] = b[k] + (c[k] - b[k]) * w;
    } else {
        float s = va + vb + vc;
        v = s != 0.0f ? vb / s : 0.0f;
        w = s != 0.0f ? vc / s : 0.0f;
        for (k = 0; k < 3; k++) out[k] = a[k] + ab[k] * v + ac[k] * w;
    }
}

/* The glass of a kind nearest a point (spin.h): the cabin's glass (the parts with the windscreen's unwrap, nearest
   level of detail), each face's normal on the outward side, kept by its kind; a first pass finds the nearest point, a
   second one sums the normals of the faces within the radius of it. */
float spin_wipers_glass_near(int kind, const char *mesh, const float p[3], const float centre[3], float radius, float at[3], float n[3]) {
    SpinModel *was = g_m;
    float best = 1e30f, sum[3] = {0.0f, 0.0f, 0.0f}, cap = 3.14159265f * radius * radius, l;
    int pass, pi, i, k;
    use_player();
    for (pass = 0; pass < 2 && (pass == 0 || best < 1e29f); pass++) {
        for (pi = 0; pi < g_part_count; pi++) {
            const SpinPart *part = &g_parts[pi];
            if (!part->rg_at || !part->verts || !part->indices || part->lod_in > 0.0f) continue;
            if (kind == 2 && (!mesh || !g_wt_names || part->mesh_no < 0 || part->mesh_no >= g_wt_names_n || !wf_mesh_eq(g_wt_names[part->mesh_no], mesh)))
                continue;
            for (i = 0; i + 2 < part->icount; i += 3) {
                float a[3], b[3], c[3], e1[3], e2[3], fn[3], d[3], q[3], dist, area, wgt;
                wt_lay_point(part, part->verts + (size_t)part->indices[i] * 8, a);
                wt_lay_point(part, part->verts + (size_t)part->indices[i + 1] * 8, b);
                wt_lay_point(part, part->verts + (size_t)part->indices[i + 2] * 8, c);
                for (k = 0; k < 3; k++) {
                    e1[k] = b[k] - a[k];
                    e2[k] = c[k] - a[k];
                    d[k] = (a[k] + b[k] + c[k]) / 3.0f - centre[k];
                }
                fn[0] = e1[1] * e2[2] - e1[2] * e2[1];
                fn[1] = e1[2] * e2[0] - e1[0] * e2[2];
                fn[2] = e1[0] * e2[1] - e1[1] * e2[0];
                l = sqrtf(fn[0] * fn[0] + fn[1] * fn[1] + fn[2] * fn[2]);
                if (!(l > 1e-10f)) continue;
                area = 0.5f * l;
                for (k = 0; k < 3; k++) fn[k] /= l;
                /* the outward side: away from the car's middle (whatever the face's winding, a glass of two layers too) */
                if (fn[0] * d[0] + fn[1] * d[1] + fn[2] * d[2] < 0.0f)
                    for (k = 0; k < 3; k++) fn[k] = -fn[k];
                /* the windscreen faces ahead (the car's -z) more than aside, the rear window back, neither of them down */
                if (kind == 0 && (-fn[2] < 0.2f || -fn[2] < fabsf(fn[0]) || fn[1] < -0.2f)) continue;
                if (kind == 1 && (fn[2] < 0.2f || fn[2] < fabsf(fn[0]) || fn[1] < -0.2f)) continue;
                if (pass == 0) {
                    wt_tri_nearest(p, a, b, c, q);
                    for (k = 0; k < 3; k++) d[k] = q[k] - p[k];
                    dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    if (dist < best) {
                        best = dist;
                        memcpy(at, q, sizeof(q));
                    }
                    continue;
                }
                wt_tri_nearest(at, a, b, c, q);
                for (k = 0; k < 3; k++) d[k] = q[k] - at[k];
                dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (dist >= radius) continue;
                /* weighed by its area (at most the disc's: a large face counts as the disc it covers) and its nearness */
                wgt = (area < cap ? area : cap) * (1.0f - dist / radius);
                for (k = 0; k < 3; k++) sum[k] += fn[k] * wgt;
            }
        }
    }
    g_m = was;
    l = sqrtf(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
    if (best > 1e29f || !(l > 1e-12f)) return -1.0f;
    for (k = 0; k < 3; k++) n[k] = sum[k] / l;
    return best;
}

float spin_wipers_ground(void) {
    SpinModel *was = g_m;
    float g;
    use_player();
    g = -g_floor_lift;
    g_m = was;
    return g;
}

/* What the tool draws over the player's car (wt_marks_draw). */
static SpinWiperMarks g_wt_marks;

void spin_wipers_marks(const SpinWiperMarks *m) {
    g_wt_marks_on = m != 0;
    if (m) g_wt_marks = *m;
}

void wt_tri(float *xyz, int *nv, const float a[3], const float b[3], const float c[3]) {
    memcpy(xyz + (size_t)*nv * 3, a, 3 * sizeof(float));
    memcpy(xyz + (size_t)(*nv + 1) * 3, b, 3 * sizeof(float));
    memcpy(xyz + (size_t)(*nv + 2) * 3, c, 3 * sizeof(float));
    *nv += 3;
}

static void wt_flush(float *xyz, float *uv, uint16_t *idx, int *nv) {
    int i;
    if (*nv <= 0) return;
    for (i = 0; i < *nv; i++) idx[i] = (uint16_t)i;
    gfx_basic_client(xyz, uv);
    gfx_draw_indexed_client(idx, *nv);
    *nv = 0;
}

/* A small box about a point (the pivot), and a thin one along a segment (the axis). */
static void wt_box(float *xyz, int *nv, const float a[3], const float b[3], float h) {
    float c[8][3];
    static const int f[12][3] = {{0, 1, 2}, {0, 2, 3}, {4, 6, 5}, {4, 7, 6}, {0, 4, 5}, {0, 5, 1}, {1, 5, 6}, {1, 6, 2}, {2, 6, 7}, {2, 7, 3}, {3, 7, 4}, {3, 4, 0}};
    int i;
    for (i = 0; i < 8; i++) {
        const float *e = i < 4 ? a : b;
        c[i][0] = e[0] + ((i & 3) == 1 || (i & 3) == 2 ? h : -h);
        c[i][1] = e[1] + ((i & 3) >= 2 ? h : -h);
        c[i][2] = e[2];
        c[i][2] += (i < 4 ? -h : h) * (a[0] == b[0] && a[1] == b[1] && a[2] == b[2] ? 1.0f : 0.0f);
    }
    for (i = 0; i < 12; i++) wt_tri(xyz, nv, c[f[i][0]], c[f[i][1]], c[f[i][2]]);
}

static void wt_turn(const float v[3], const float n[3], float a, float out[3]) {
    float c = cosf(a), s = sinf(a), d = v[0] * n[0] + v[1] * n[1] + v[2] * n[2], x[3];
    int k;
    x[0] = n[1] * v[2] - n[2] * v[1];
    x[1] = n[2] * v[0] - n[0] * v[2];
    x[2] = n[0] * v[1] - n[1] * v[0];
    for (k = 0; k < 3; k++) out[k] = v[k] * c + x[k] * s + n[k] * d * (1.0f - c);
}

/* The parts of a kind (SpinWiperMarks: 1 an instance, 2 a mesh, 3 the file's blade), drawn where they are now, in the
   colour set (the selection, the piece under the pointer). */
static void wt_tint(int kind, int id, float *xyz, float *uv, uint16_t *idx, int *nv) {
    int p, t;
    if (kind <= 0) return;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        float wmat[16];
        const float *wm = 0;
        int w;
        if (part->scene || !part->verts || !part->indices || wt_hidden(part)) continue;
        if (kind == 1 ? part->instance != id : kind == 2 ? part->mesh_no != id : !wt_blade_part(part, id)) continue;
        /* the nearest level of detail only (a mesh's levels lie over each other) */
        if (part->lod_in > 0.0f) continue;
        if ((w = part_wiper(part)) >= 0) {
            wiper_matrix(w, wmat);
            wm = wmat;
        }
        for (t = 0; t + 2 < part->icount; t += 3) {
            float a[3], b[3], c[3];
            wt_drawn_point(part, part->verts + (size_t)part->indices[t] * 8, wm, a);
            wt_drawn_point(part, part->verts + (size_t)part->indices[t + 1] * 8, wm, b);
            wt_drawn_point(part, part->verts + (size_t)part->indices[t + 2] * 8, wm, c);
            wt_tri(xyz, nv, a, b, c);
            if (*nv + 3 > 3 * 1024) wt_flush(xyz, uv, idx, nv);
        }
    }
    wt_flush(xyz, uv, idx, nv);
}

void wt_marks_draw(const float *car_mv, DrawCache *dc) {
    static float xyz[3 * 3 * 1024], uv[2 * 3 * 1024];
    static uint16_t idx[3 * 1024];
    const SpinWiperMarks *m = &g_wt_marks;
    int nv = 0, p, k, b;
    if (!g_wt_marks_on || g_m != g_models[0] || g_draw_id != 0) return;
    cache_end(dc);
    gfx_rain_part(0, -1, 0);
    memset(uv, 0, sizeof(uv));
    g_cur_mv = car_mv;
    ffp_modelview();
    shader_unbind();
    gfx_basic_texture(0);
    gfx_basic_lighting(0);
    gfx_basic_alpha_test(0, 0.0f);
    gfx_cull(0);
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_depth_write(0);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_UV);
    gfx_depth_test(1);
    gfx_depth_func(GFX_LEQUAL);
    dv_roles();
    /* the piece under the pointer (white), then the selection (orange), over their surface */
    gfx_basic_color(1.0f, 1.0f, 1.0f, 0.28f);
    if (m->glow_kind && !(m->glow_kind == m->lit_kind && m->glow_id == m->lit_id)) wt_tint(m->glow_kind, m->glow_id, xyz, uv, idx, &nv);
    gfx_basic_color(1.0f, 0.55f, 0.05f, 0.45f);
    wt_tint(m->lit_kind, m->lit_id, xyz, uv, idx, &nv);
    /* the faces of the blade being chosen (orange), over the surface (depth tested, its own depth) */
    gfx_basic_color(1.0f, 0.55f, 0.05f, 0.65f);
    if (m->nfaces > 0 && m->mesh[0] && g_wt_names) {
        for (p = 0; p < g_part_count; p++) {
            const SpinPart *part = &g_parts[p];
            int t;
            if (!part->verts || !part->indices || part->wt_blade || part->mesh_no < 0 || part->mesh_no >= g_wt_names_n ||
                !wf_mesh_eq(g_wt_names[part->mesh_no], m->mesh))
                continue;
            for (t = 0; t < part->icount / 3; t++) {
                float a[3], bb[3], c[3];
                uint32_t f = WIPER_FACE(part->prim_rank, WT_TRI(part, t));
                int lo = 0, hi = m->nfaces - 1, in = 0;
                while (lo <= hi) {
                    int md = (lo + hi) / 2;
                    if (m->face[md] == f) {
                        in = 1;
                        break;
                    }
                    if (m->face[md] < f) lo = md + 1;
                    else hi = md - 1;
                }
                if (!in) continue;
                wt_lay_point(part, part->verts + (size_t)part->indices[t * 3] * 8, a);
                wt_lay_point(part, part->verts + (size_t)part->indices[t * 3 + 1] * 8, bb);
                wt_lay_point(part, part->verts + (size_t)part->indices[t * 3 + 2] * 8, c);
                wt_tri(xyz, &nv, a, bb, c);
                if (nv + 3 > 3 * 1024) wt_flush(xyz, uv, idx, &nv);
            }
        }
        wt_flush(xyz, uv, idx, &nv);
    }
    /* the Glass step: the transparent parts, given the rain (blue) or left dry (orange), the one under the pointer
       (white) */
    if (m->glass && m->glass_on && g_wt_glass_row && g_wt_glass_rows == g_part_count) {
        int pass;
        /* (glass 2: the rain shown, the one under the pointer only) */
        for (pass = m->glass == 2 ? 2 : 0; pass < 3; pass++) {
            if (pass == 0) gfx_basic_color(0.2f, 0.6f, 1.0f, 0.5f);
            else if (pass == 1) gfx_basic_color(1.0f, 0.45f, 0.1f, 0.5f);
            else gfx_basic_color(1.0f, 1.0f, 1.0f, 0.55f);
            for (p = 0; p < g_part_count; p++) {
                const SpinPart *part = &g_parts[p];
                int row = g_wt_glass_row[p], t, hot;
                if (row < 0 || row >= m->nglass || !part->verts || !part->indices || wt_hidden(part)) continue;
                hot = row == m->glass_hot;
                if (pass == 2 ? !hot : hot || (pass == 0) != (m->glass_on[row] != 0)) continue;
                for (t = 0; t + 2 < part->icount; t += 3) {
                    float a[3], bb[3], c[3];
                    wt_lay_point(part, part->verts + (size_t)part->indices[t] * 8, a);
                    wt_lay_point(part, part->verts + (size_t)part->indices[t + 1] * 8, bb);
                    wt_lay_point(part, part->verts + (size_t)part->indices[t + 2] * 8, c);
                    wt_tri(xyz, &nv, a, bb, c);
                    if (nv + 3 > 3 * 1024) wt_flush(xyz, uv, idx, &nv);
                }
            }
            wt_flush(xyz, uv, idx, &nv);
        }
    }
    /* the face under the pointer (white) */
    if (m->hover) {
        gfx_basic_color(1.0f, 1.0f, 1.0f, 0.5f);
        wt_tri(xyz, &nv, m->hover_tri[0], m->hover_tri[1], m->hover_tri[2]);
        wt_flush(xyz, uv, idx, &nv);
    }
    /* each blade's wiped surface on its glass (translucent, seen through the car), its pivot and its axis */
    gfx_depth_test(0);
    for (b = 0; b < m->blades && b < WIPER_BLADES; b++) {
        const float *pv = m->pivot[b], *n = m->axis[b];
        float e[3], s[3];
        int i;
        if (m->sector[b] && m->nsector[b] > 0) {
            gfx_basic_color(0.2f, 0.7f, 1.0f, b == m->active ? 0.38f : 0.18f);
            for (i = 0; i < m->nsector[b]; i++) {
                const float *q = m->sector[b] + (size_t)i * 9;
                wt_tri(xyz, &nv, q, q + 3, q + 6);
                if (nv + 3 > 3 * 1024) wt_flush(xyz, uv, idx, &nv);
            }
            wt_flush(xyz, uv, idx, &nv);
        }
        if (b != m->active) continue;
        for (k = 0; k < 3; k++) {
            e[k] = pv[k] + n[k] * 0.12f;
            s[k] = pv[k] - n[k] * 0.02f;
        }
        gfx_basic_color(1.0f, 0.15f, 0.15f, 0.9f);
        wt_box(xyz, &nv, pv, pv, 0.012f);
        wt_flush(xyz, uv, idx, &nv);
        gfx_basic_color(0.2f, 0.9f, 0.2f, 0.9f);
        {
            /* the axis: a thin quad pair along it */
            float side[3] = {n[1], n[2], n[0]}, q[4][3];
            float sd = side[0] * n[0] + side[1] * n[1] + side[2] * n[2], sl;
            for (k = 0; k < 3; k++) side[k] -= sd * n[k];
            sl = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
            if (sl > 0.0f)
                for (k = 0; k < 3; k++) side[k] *= 0.004f / sl;
            for (k = 0; k < 3; k++) {
                q[0][k] = s[k] - side[k];
                q[1][k] = s[k] + side[k];
                q[2][k] = e[k] + side[k];
                q[3][k] = e[k] - side[k];
            }
            wt_tri(xyz, &nv, q[0], q[1], q[2]);
            wt_tri(xyz, &nv, q[0], q[2], q[3]);
            wt_flush(xyz, uv, idx, &nv);
        }
    }
    gfx_basic_arrays_off(GFX_ARR_POS | GFX_ARR_UV);
    gfx_basic_color(1, 1, 1, 1);
    gfx_basic_texture(1);
    gfx_blend(0);
    gfx_depth_test(1);
    gfx_depth_write(1);
    /* the game's "<" of the car's parts (spec_materiaux_textures 7) */
    gfx_depth_func(GFX_LESS);
}
