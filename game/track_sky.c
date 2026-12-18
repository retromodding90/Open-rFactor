/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The sky (spec_ciel.md): SKYBOXI and its children, the day factor J, the clouds and their maps, the domes, the
   logos' materials. */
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

/* ---- the sky: SKYBOXI and its children, the day factor J, the clouds, the domes (spec_ciel.md) ----
   Once a frame the game puts SKYBOXI over the main camera (x and z times Skybox Positioning), raises its CLOUDS,
   CLOUDSNY and CLOUDRNY with the camera's height, writes the clouds' alpha and texture coordinates into their vertices,
   then the grey of J into the colours of the first meshes of SKYBOXI, CLOUDS and the clouds. The port keeps the
   vertices of those meshes (a few hundred to a few thousand) and writes them again when what they hold changes. */

static const char *const k_dome_name[4] = {"SUNRISE", "DAY", "SUNSET", "NIGHT"};
static int g_sky_first = 1, g_sky_grey = -1, g_sky_grey_pub = 0, g_sky_blend, g_sky_box_ok, g_sky_box_entry = -1;
static float g_sky_n_set = -1.0f, g_sky_n_pub, g_sky_P = 1.0f, g_sky_xmin, g_sky_xmax;
/* The port's dynamic sky (sky.h): the SKY instance's record under SKYBOXI, its batches drawn by the sky's program
   (g_dyn_sky: the program and its noise were made at the load), the dome's distance and the ground's height. */
static int g_sky_dome_rec = -1, g_dyn_sky, g_dyn_domes;
static float g_dyn_dome_dist = 1500.0f, g_dyn_ground;
static double g_sky_t_done;
static float g_sky_mv[16], g_sky_day_pivot[3];

/* A block of the SCN the sky's search may reach: SKYBOXI anywhere and everything under one, the top-level instances
   named CLOUDSNY... or CLOUDRNY... and what is under them. An instance named SKY anywhere is noted (3.3). */
int sky_rec_open(const char *name, int parent, int top) {
    int r;
    if (strcasecmp(name, "SKY") == 0) g_sky_named = 1;
    if (parent < 0 && strcasecmp(name, "SKYBOXI") != 0 && !(top && (strncasecmp(name, "CLOUDSNY", 8) == 0 || strncasecmp(name, "CLOUDRNY", 8) == 0)))
        return -1;
    if (!g_srec) g_srec = calloc(SKY_RECS, sizeof(SkyRec));
    if (!g_srec || g_srec_n >= SKY_RECS) return -1;
    r = g_srec_n++;
    str_copy(g_srec[r].name, sizeof(g_srec[r].name), name);
    g_srec[r].parent = parent;
    g_srec[r].top = top;
    g_srec[r].close = -1;
    return r;
}

static int sky_rec_under(int r, int anc) {
    for (; r >= 0; r = g_srec[r].parent)
        if (r == anc) return 1;
    return 0;
}

/* The game's search by name: the instance whose block closes first, under `under` (not itself) or anywhere (-1). */
static int sky_find(const char *name, int under) {
    int i, best = -1;
    for (i = 0; i < g_srec_n; i++) {
        const SkyRec *s = &g_srec[i];
        if (s->close < 0 || strcasecmp(s->name, name) != 0) continue;
        if (under >= 0 && (i == under || !sky_rec_under(s->parent, under))) continue;
        if (best < 0 || s->close < g_srec[best].close) best = i;
    }
    return best;
}

static int sky_entry_add(int kind, int rec, int dome) {
    SkyEntry *e;
    if (rec < 0 || g_skye_n >= SKY_ENTRIES) return -1;
    e = &g_skye[g_skye_n];
    memset(e, 0, sizeof(*e));
    e->kind = kind;
    e->rec = rec;
    e->dome = dome;
    e->first_req = e->v0_batch = e->v0_vert = -1;
    e->hidden = kind == SKYE_CLOUDY;
    return g_skye_n++;
}

/* After the SCN: the game's instances (2.1, 3, 4.1) and each mesh's role. */
void sky_resolve(MeshReq *reqs, int count) {
    int i, e, box, clouds = -1, sny = -1, rny = -1;
    g_skye_n = 0;
    g_sky_box_entry = -1;
    g_sky_day_rec = -1;
    box = g_srec ? sky_find("SKYBOXI", -1) : -1;
    g_sky_box_rec = box;
    if (box >= 0) {
        clouds = sky_find("CLOUDS", box);
        sny = sky_find("CLOUDSNY", box);
        rny = sky_find("CLOUDRNY", box);
    }
    /* The port's dynamic sky (sky.h) draws on the dome of the SKY instance under SKYBOXI (each track's own). */
    g_sky_dome_rec = box >= 0 ? sky_find("SKY", box) : -1;
    /* J's list in the game's order: SKYBOXI, CLOUDS, then the clouds' lists (the one under SKYBOXI first, then the
       top-level instances by their names' beginnings). */
    sky_entry_add(SKYE_J, box, 0);
    sky_entry_add(SKYE_J, clouds, 0);
    g_sky_box_entry = sky_entry_add(SKYE_SNY, sny, 0);
    for (i = 0; i < g_srec_n; i++)
        if (g_srec[i].top && strncasecmp(g_srec[i].name, "CLOUDSNY", 8) == 0) sky_entry_add(SKYE_SNY, i, 0);
    sky_entry_add(SKYE_RNY, rny, 0);
    for (i = 0; i < g_srec_n; i++)
        if (g_srec[i].top && strncasecmp(g_srec[i].name, "CLOUDRNY", 8) == 0) sky_entry_add(SKYE_RNY, i, 0);
    if (box >= 0) {
        for (i = 0; i < 4; i++) {
            int r = sky_find(k_dome_name[i], box);
            sky_entry_add(SKYE_DOME, r, i);
            if (i == 1 && r >= 0) {
                g_sky_day_rec = r;
                memcpy(g_sky_day_pivot, g_srec[r].pos, sizeof(g_sky_day_pivot));
            }
        }
        sky_entry_add(SKYE_CLOUDY, sky_find("CLOUDY", box), 0);
    }
    for (i = 0; i < count; i++) {
        MeshReq *q = &reqs[i];
        int r = q->sky_rec, a;
        q->sky_follow = q->sky_first = 0;
        q->sky_own = q->sky_under = -1;
        q->sky_dome = (uint8_t)(g_sky_dome_rec >= 0 && sky_rec_under(r, g_sky_dome_rec));
        if (r < 0) continue;
        if (box >= 0 && sky_rec_under(r, box)) {
            q->sky_follow = SKY_XZ;
            if ((clouds >= 0 && sky_rec_under(r, clouds)) || (sny >= 0 && sky_rec_under(r, sny)) || (rny >= 0 && sky_rec_under(r, rny))) q->sky_follow |= SKY_Y;
            if (g_sky_day_rec >= 0 && sky_rec_under(r, g_sky_day_rec)) q->sky_follow |= SKY_DAYROT;
        }
        for (e = 0; e < g_skye_n; e++) {
            if (g_skye[e].rec != r) continue;
            q->sky_own = (int8_t)e;
            if (g_skye[e].first_req < 0) {
                g_skye[e].first_req = i;
                q->sky_first = 1;
            }
            break;
        }
        for (a = r; a >= 0 && q->sky_under < 0; a = g_srec[a].parent)
            for (e = 0; e < g_skye_n; e++)
                if ((g_skye[e].kind == SKYE_SNY || g_skye[e].kind == SKYE_RNY) && g_skye[e].rec == a) {
                    q->sky_under = (int8_t)e;
                    break;
                }
    }
}

/* The place its instance's Pos gives a mesh (spec_scene_reflets 2: the pose that replaced the GMT's own), 0 without:
   what the sky's meshes are measured from (spec_ciel 4.1). */
static float req_place(const MeshReq *req, int k) {
    return req->posed ? req->pose[9 + k] : 0.0f;
}

/* Port tool, the journal: what of SKYBOXI follows the camera besides the SKY dome (the distant scenery, the horizon,
   the clouds' layers; sky_loaded's "sky: SKYBOXI's own meshes" line): each mesh's file, its materials, their base maps
   and blending, and how high its vertices stand over the ground seen from the camera (degrees), which tells a layer
   overhead from the scenery at the horizon. The vertices' heights and distances are kept until that line. */
#define SKY_NOTES 16
static struct {
    char what[320];
    float *yr; /* (height, horizontal distance) a vertex */
    int n;
} g_sky_note[SKY_NOTES];
static int g_sky_note_n;

static void sky_note_mesh(const GmtMesh *mesh, const MeshReq *req) {
    int i, v, n = 0, k;
    size_t at;
    if (g_sky_note_n >= SKY_NOTES) return;
    for (i = 0; i < mesh->prim_count; i++) n += mesh->prims[i].vcount;
    k = g_sky_note_n++;
    at = (size_t)snprintf(g_sky_note[k].what, sizeof(g_sky_note[k].what), "%s/%s", req->name, req->file);
    for (i = 0; i < mesh->material_count && at + 48 < sizeof(g_sky_note[k].what); i++) {
        const GmtMaterial *m = &mesh->materials[i];
        at += (size_t)snprintf(g_sky_note[k].what + at, sizeof(g_sky_note[k].what) - at, "%s %s (%s, blend %d/%d)", i ? "," : ":", m->name,
                               m->texture[0] ? m->texture : "no map", m->src_blend, m->dst_blend);
    }
    if (i < mesh->material_count && at < sizeof(g_sky_note[k].what))
        snprintf(g_sky_note[k].what + at, sizeof(g_sky_note[k].what) - at, " and %d more", mesh->material_count - i);
    g_sky_note[k].yr = n > 0 && n <= 65536 ? malloc((size_t)n * 2 * sizeof(float)) : 0;
    g_sky_note[k].n = 0;
    if (!g_sky_note[k].yr) return;
    for (i = 0; i < mesh->prim_count; i++)
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            const float *p = &mesh->prims[i].verts[(size_t)v * 8];
            g_sky_note[k].yr[g_sky_note[k].n * 2] = p[1];
            g_sky_note[k].yr[g_sky_note[k].n * 2 + 1] = sqrtf(p[0] * p[0] + p[2] * p[2]);
            g_sky_note[k].n++;
        }
}

/* The line, at the load's end (the ground's height known), and the notes let go. */
static void sky_notes_said(float ground) {
    char line[2400];
    size_t at;
    int k, i;
    at = (size_t)snprintf(line, sizeof(line), "sky: SKYBOXI's own meshes (drawn as the game draws them, over the dome): %d", g_sky_note_n);
    for (k = 0; k < g_sky_note_n && at < sizeof(line); k++) {
        float lo = 90.0f, hi = -90.0f, rlo = 1e9f, rhi = 0.0f;
        for (i = 0; i < g_sky_note[k].n; i++) {
            float y = g_sky_note[k].yr[i * 2] - ground, r = g_sky_note[k].yr[i * 2 + 1];
            float e = atan2f(y, r) * 57.29578f;
            lo = fminf(lo, e);
            hi = fmaxf(hi, e);
            rlo = fminf(rlo, r);
            rhi = fmaxf(rhi, r);
        }
        at += (size_t)snprintf(line + at, sizeof(line) - at, "; %s, %d vertices %.0f..%.0f m away from %.1f to %.1f deg", g_sky_note[k].what,
                               g_sky_note[k].n, (double)(g_sky_note[k].n ? rlo : 0.0f), (double)rhi, (double)(g_sky_note[k].n ? lo : 0.0f),
                               (double)(g_sky_note[k].n ? hi : 0.0f));
        free(g_sky_note[k].yr);
        g_sky_note[k].yr = 0;
    }
    g_sky_note_n = 0;
    glview_log(line);
}

/* Port tool "skylayers=M" (the dynamic sky's pictures, sky.c sky_test_layers): bit 1 leaves SKYBOXI's own meshes out
   (all but the SKY dome), whatever draws the dome. */
static int g_sky_test_hide;
void track_test_sky_layers(int mask) {
    g_sky_test_hide = mask;
}

/* A mesh being read: the SKY material and the domes' materials (searched by name in the whole scene, 3.3), and the
   x span of the CLOUDSNY under SKYBOXI, in its meshes' frame (4.1). */
void sky_adopt(const GmtMesh *mesh, const MeshReq *req, const int *mat_ids) {
    int i, k;
    for (i = 0; i < mesh->material_count; i++) {
        const char *n = mesh->materials[i].name;
        if (mat_ids[i] < 0) continue;
        if (strcasecmp(n, "SKY") == 0 && !g_sky_mat_named) {
            g_sky_mat_named = 1;
            g_sky_mat = mat_ids[i];
        }
        for (k = 0; k < 4; k++)
            if (g_dome_mat[k] < 0 && strcasecmp(n, k_dome_name[k]) == 0) g_dome_mat[k] = mat_ids[i];
    }
    if (req->sky_follow && !req->sky_dome) sky_note_mesh(mesh, req);
    if (req->sky_own >= 0 && req->sky_own == g_sky_box_entry) {
        for (i = 0; i < mesh->prim_count; i++) {
            const GmtPrim *p = &mesh->prims[i];
            int v;
            for (v = 0; v < p->vcount; v++) {
                float x = p->verts[(size_t)v * 8] - req_place(req, 0);
                if (!g_sky_box_ok || x < g_sky_xmin) g_sky_xmin = x;
                if (!g_sky_box_ok || x > g_sky_xmax) g_sky_xmax = x;
                g_sky_box_ok = 1;
            }
        }
    }
}

static SkyLive *sky_live_of(int batch) {
    int i;
    for (i = 0; i < g_skyl_n; i++)
        if (g_skyl[i].batch == batch) return &g_skyl[i];
    return 0;
}

/* A batch of a sky entry's mesh: its vertices are kept when the sky writes them (the first mesh of J's list and of the
   clouds, the clouds' groups of their own material), and where the mesh's vertex 0 went. */
void sky_adopt_batch(Batch *b, const MeshReq *req, int v0, const char *mat_name) {
    const SkyEntry *e = req->sky_own >= 0 ? &g_skye[req->sky_own] : 0;
    int first = e && req->sky_first && e->kind <= SKYE_RNY;
    int scroll = e && ((e->kind == SKYE_SNY && strcasecmp(mat_name, "CLOUDSNY") == 0) || (e->kind == SKYE_RNY && strcasecmp(mat_name, "CLOUDRNY") == 0))
                     ? e->kind - SKYE_J
                     : 0;
    int index = (int)(b - g_batches);
    SkyLive *l;
    if (e && req->sky_first && v0 >= 0 && g_skye[req->sky_own].v0_batch < 0) {
        g_skye[req->sky_own].v0_batch = index;
        g_skye[req->sky_own].v0_vert = v0;
    }
    if (!first && !scroll) return;
    l = sky_live_of(index);
    if (!l) {
        if (g_skyl_n >= SKY_LIVE) return;
        l = &g_skyl[g_skyl_n++];
        memset(l, 0, sizeof(*l));
        l->batch = index;
        l->lx = req_place(req, 0);
    }
    l->first |= (uint8_t)first;
    if (scroll) l->scroll = (uint8_t)scroll;
}

/* At the upload: a kept batch's vertices, copied out of the lots' blocks (they go back to the heap). */
int sky_keep(Batch *b, size_t stride) {
    SkyLive *l = sky_live_of((int)(b - g_batches));
    const RMat *r = &g_mats[b->mat].r;
    if (!l || l->cpu || !b->data || !b->vcount) return 0;
    l->cpu = malloc((size_t)b->vcount * stride);
    if (!l->cpu) return 0;
    memcpy(l->cpu, b->data, (size_t)b->vcount * stride);
    l->stride = (int)stride;
    l->vcount = b->vcount;
    l->col = rvert_color_at(r);
    l->uv = rvert_uv0_at(r);
    return 1;
}

static int sky_list_cmp(const void *a, const void *b) {
    int ca = order_class(&g_batches[*(const int *)a]), cb = order_class(&g_batches[*(const int *)b]);
    if (ca != cb) return ca < cb ? -1 : 1;
    return by_program(a, b);
}

void sky_list_build(void) {
    int i;
    free(g_sky_list);
    g_sky_list = xmalloc((size_t)(g_batch_count + 1) * sizeof(int));
    g_sky_list_n = 0;
    g_sky_far_seen = 0.0f;
    for (i = 0; i < g_batch_count; i++) {
        const Batch *b = &g_batches[i];
        float d = 0.0f;
        int k;
        if (!b->icount || !b->sky_follow) continue;
        g_sky_list[g_sky_list_n++] = i;
        for (k = 0; k < 3; k++) {
            float m = fmaxf(fabsf(b->lo[k]), fabsf(b->hi[k]));
            d += m * m;
        }
        if (sqrtf(d) > g_sky_far_seen) g_sky_far_seen = sqrtf(d);
    }
    if (g_sky_list_n > 1) qsort(g_sky_list, (size_t)g_sky_list_n, sizeof(int), sky_list_cmp);
}

/* ~Sky Track Clouds 0 under the dynamic sky's clouds (sky_dome_loaded): the track's painted cloud layers (the
   CLOUDSNY and CLOUDRNY entries, with what hangs under them) left out. */
static int g_sky_no_track_clouds;

/* Hidden by its cloud (with its children, 4.4), or a dome's or CLOUDY's own mesh (3.2, 3.3); a cloud layer of the
   track's under the dynamic sky with ~Sky Track Clouds 0. */
int sky_hidden(const Batch *b) {
    if (b->sky_under >= 0 && (g_skye[b->sky_under].hidden || g_sky_no_track_clouds)) return 1;
    if (b->sky_own >= 0) {
        const SkyEntry *e = &g_skye[b->sky_own];
        if ((e->kind == SKYE_DOME || e->kind == SKYE_CLOUDY) && e->hidden) return 1;
    }
    return 0;
}

/* At each update of the time of day: J's grey and the smoothed clouds, for the drawing. */
void sky_publish(void) {
    double H = fmod((double)weather_day_hours() * 3600.0, 86400.0);
    float h, J;
    if (H < 0) H += 86400.0;
    h = (float)H;
    /* J (3.1): 0 before 4:00, up to 1 at 6:00, 1 to 18:00, down to 0 at 20:00. */
    if (h < 14400.0f) J = 0.0f;
    else if (h < 21600.0f) J = (h - 14400.0f) * 0.00013888889f;
    else if (h < 64800.0f) J = 1.0f;
    else if (h < 72000.0f) J = (72000.0f - h) * 0.00013888889f;
    else J = 0.0f;
    g_sky_grey_pub = (int)lrintf(J * 255.0f);
    g_sky_n_pub = weather_clouds_smooth();
    g_sky_pub++;
}

/* A cloud's alpha in the colours of its first mesh's vertices: A when slope is 0 (A >= 0), else per vertex from its x
   in the front's span (4.4). */
static void sky_alpha(int e, int A, float base, float slope, int range[2]) {
    int i, v;
    float inv = g_sky_xmax > g_sky_xmin ? 1.0f / (g_sky_xmax - g_sky_xmin) : 0.0f;
    for (i = 0; i < g_skyl_n; i++) {
        SkyLive *l = &g_skyl[i];
        if (!l->cpu || !l->first || g_batches[l->batch].sky_own != e) continue;
        for (v = 0; v < l->vcount; v++) {
            uint8_t *p = l->cpu + (size_t)v * (size_t)l->stride;
            int a = A;
            if (A < 0) {
                float x, t;
                memcpy(&x, p, sizeof(x));
                t = (x - l->lx - g_sky_xmin) * inv * slope + base;
                a = t <= 1.0f ? (t >= 0.0f ? (int)(t * 254.0f + 0.5f) : 0) : 254;
            }
            p[l->col + 3] = (uint8_t)a;
            if (a < range[0]) range[0] = a;
            if (a > range[1]) range[1] = a;
        }
        l->dirty = 1;
    }
}

/* Once a frame at the drawing, as the game's order has it: the clouds (alpha and visibility when n moved, 4.4; their
   texture coordinates, 4.3), then J (3.1); the changed vertices go to the GPU again. */
void sky_frame_vertices(void) {
    int e, i, nj = 0;
    uint64_t t0;
    if (!g_skyl_n && !g_skye_n) return;
    if (g_sky_done == g_sky_pub && !g_sky_first) return;
    t0 = prof_now();
    g_sky_done = g_sky_pub;
    if (g_sky_first || g_sky_n_pub != g_sky_n_set) {
        float n = g_sky_n_pub;
        int rs[2] = {255, -1}, rr[2] = {255, -1}, hs = -1, hr = -1;
        g_sky_n_set = n;
        for (e = 0; e < g_skye_n; e++) {
            SkyEntry *s = &g_skye[e];
            if (s->kind == SKYE_SNY) {
                double a1 = 1.0 - (double)n;
                int A = a1 >= 0.5 ? 254 : (int)(0.5 + (a1 + a1) * 254.0);
                if (A < 0) A = 0;
                sky_alpha(e, A, 0.0f, 0.0f, rs);
                s->hidden = A == 0;
                hs = s->hidden;
            } else if (s->kind == SKYE_RNY && g_sky_box_ok && g_sky_xmin < g_sky_xmax) {
                float hi = n, lo = n;
                if (g_sky_blend) {
                    hi = n + n;
                    lo = hi - 1.0f;
                }
                sky_alpha(e, -1, lo, hi - lo, rr);
                s->hidden = !(hi > 0.0f || lo > 0.0f);
                hr = s->hidden;
            }
        }
        if ((hs >= 0 || hr >= 0) && g_sky_said < 8) {
            /* The first changes of a load, for the log (port tool). */
            char line[200];
            g_sky_said++;
            snprintf(line, sizeof(line), "sky: clouds at n %.3f (Cloud Blend %d): CLOUDSNY alpha %d..%d%s, CLOUDRNY alpha %d..%d%s", n, g_sky_blend,
                     rs[0] > rs[1] ? 0 : rs[0], rs[1] < 0 ? 0 : rs[1], hs == 1 ? " hidden" : hs < 0 ? " (none)" : "", rr[0] > rr[1] ? 0 : rr[0],
                     rr[1] < 0 ? 0 : rr[1], hr == 1 ? " hidden" : hr < 0 ? " (none)" : "");
            glview_log(line);
        }
    }
    {
        double dt = g_sky_t_pub - g_sky_t_done;
        g_sky_t_done = g_sky_t_pub;
        for (i = 0; i < g_skyl_n && dt != 0.0; i++) {
            SkyLive *l = &g_skyl[i];
            float du, dv;
            int v;
            if (!l->cpu || !l->scroll) continue;
            du = (float)(g_sky_speed[l->scroll - 1][0] * dt);
            dv = (float)(g_sky_speed[l->scroll - 1][1] * dt);
            if (du == 0.0f && dv == 0.0f) continue;
            for (v = 0; v < l->vcount; v++) {
                float uv[2];
                uint8_t *p = l->cpu + (size_t)v * (size_t)l->stride + l->uv;
                memcpy(uv, p, sizeof(uv));
                uv[0] += du;
                uv[1] += dv;
                memcpy(p, uv, sizeof(uv));
            }
            l->dirty = 1;
        }
    }
    if (g_sky_first || g_sky_grey_pub != g_sky_grey) {
        g_sky_grey = g_sky_grey_pub;
        for (e = 0; e < g_skye_n && nj < 16; e++) {
            const SkyEntry *s = &g_skye[e];
            const SkyLive *z;
            uint8_t a0 = 255;
            if (s->kind > SKYE_RNY) continue;
            nj++;
            z = s->v0_batch >= 0 ? sky_live_of(s->v0_batch) : 0;
            if (z && z->cpu && s->v0_vert < z->vcount) a0 = z->cpu[(size_t)s->v0_vert * (size_t)z->stride + z->col + 3];
            for (i = 0; i < g_skyl_n; i++) {
                SkyLive *l = &g_skyl[i];
                int v;
                if (!l->cpu || !l->first || g_batches[l->batch].sky_own != e) continue;
                for (v = 0; v < l->vcount; v++) {
                    uint8_t *p = l->cpu + (size_t)v * (size_t)l->stride + l->col;
                    p[0] = p[1] = p[2] = (uint8_t)g_sky_grey;
                    p[3] = a0;
                }
                l->dirty = 1;
            }
        }
    }
    g_sky_first = 0;
    for (i = 0; i < g_skyl_n; i++) {
        SkyLive *l = &g_skyl[i];
        Batch *b = &g_batches[l->batch];
        if (!l->dirty || !b->vbo) continue;
        l->dirty = 0;
        if (gfx_buf_data(b->vbo, GFX_VERTICES, (size_t)l->vcount * (size_t)l->stride, l->cpu, 1, "sky vertices")) {
            g_sky_uploads++;
            g_sky_uploaded_bytes += (unsigned)((size_t)l->vcount * (size_t)l->stride);
        }
    }
    g_sky_us += prof_now() - t0;
}

/* Where an instance of SKYBOXI is drawn this frame (2.2): x and z of the main camera times Skybox Positioning, its
   clouds at the camera's height too, DAY turned about its place (3.3). */
static void sky_matrix(int follow, float m[16]) {
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    if (follow & SKY_DAYROT) {
        double a = fmod(0.005 * g_sky_t_pub, 6.283185307179586);
        float s = (float)sin(a), c = (float)cos(a), r[9] = {c, 0, -s, 0, 1, 0, s, 0, c};
        const float *p = g_sky_day_pivot;
        int k;
        for (k = 0; k < 3; k++) {
            m[k] = r[k];
            m[4 + k] = r[3 + k];
            m[8 + k] = r[6 + k];
            m[12 + k] = p[k] - (r[k] * p[0] + r[3 + k] * p[1] + r[6 + k] * p[2]);
        }
    }
    m[12] += g_sky_P * g_sky_cam[0];
    m[13] += (follow & SKY_Y) ? g_sky_cam[1] : 0.0f;
    m[14] += g_sky_P * g_sky_cam[2];
}

/* The batches of SKYBOXI of one class (ORD_OPAQUE: plain and tested), each where its instance is this frame. */
void sky_draw_class(int cls, DrawState *st) {
    int i, last = -1;
    for (i = 0; i < g_sky_list_n; i++) {
        const Batch *b = &g_batches[g_sky_list[i]];
        int bc = order_class(b);
        if ((cls == ORD_OPAQUE ? bc != ORD_OPAQUE && bc != ORD_TESTED : bc != cls) || lot_off(b)) continue;
        if ((g_dyn_sky || g_lite_now) && b->sky_dome) continue;
        if ((g_sky_test_hide & 1) && !b->sky_dome) continue;
        if (b->sky_follow != last) {
            float m[16], ffp[16];
            last = b->sky_follow;
            sky_matrix(last, m);
            gfx_mat_mul(ffp, g_ffp_view, m);
            gfx_basic_modelview(ffp);
            m4_mul(g_sky_mv, g_view_mv, m);
            g_track_cur_mv = g_sky_mv;
            g_mv_serial++;
        }
        draw_batch(b, st);
    }
    if (last >= 0) {
        gfx_basic_modelview(g_ffp_view);
        g_track_cur_mv = g_view_mv;
        g_mv_serial++;
    }
}

int track_sky_marched(void) {
    return g_dyn_sky;
}

/* The port's dynamic sky (sky.h, ~Dynamic Sky): the SKY instance's meshes drawn first in the sky's pass by the sky's
   program, opaque, where the game would draw its pictures; the rest of the sky (SKYBOXI's scenery, the clouds' layers,
   the horizon) is drawn over it as the game draws it. eye: the view's camera. The light sky (~Light Sky) the same, by
   its own program and table; where it draws nothing (no sun), the game's pictures. */
void sky_dome_pass(DrawState *st, const float eye[3]) {
    GfxSkyParams sp;
    int i, last = -1, bound = 0, zone = GFX_ZONE_OTHER;
    g_lite_now = 0;
    if (!g_dyn_sky && !g_lite_sky) return;
    for (i = 0; i < g_sky_list_n; i++) {
        const Batch *b = &g_batches[g_sky_list[i]];
        const TMat *t = &g_mats[b->mat];
        unsigned vbo = b->chunk >= 0 ? g_chunk_vbo[b->chunk] : b->vbo, ibo = b->chunk >= 0 ? g_chunk_ibo[b->chunk] : b->ibo;
        if (!b->sky_dome || !b->icount || !vbo || lot_off(b)) continue;
        if (!bound) {
            float fog[4] = {g_fog_in * g_fog_scale, g_fog_out * g_fog_scale, g_fog_density / g_fog_scale, g_fog ? (float)g_fog : 0.0f};
            if (g_dyn_sky) {
                /* ~Sky Cloud Definition: the march made before the view, in its picture (sky_picture.c) */
                if (!sky_picture_bind()) {
                    sky_params(eye, g_dyn_ground, fog, g_fog_color, g_dyn_dome_dist, &sp);
                    if (!shader_sky_bind(&sp, sky_noise_tex())) return;
                }
            } else {
                unsigned table = 0;
                if (!sky_lite_params(fog, g_dyn_dome_dist, &sp, &table) || !shader_sky_kind_bind(8, &sp, table)) return;
                g_lite_now = 1;
            }
            gfx_blend(0);
            bound = 1;
            /* The "perf" lines' zone of the sky and its clouds (gfx_gpu_zone), to the dome's last draw. */
            zone = gfx_gpu_zone(GFX_ZONE_SKY);
        }
        if (b->sky_follow != last) {
            float m[16];
            last = b->sky_follow;
            sky_matrix(last, m);
            m4_mul(g_sky_mv, g_view_mv, m);
            shader_modelview(g_sky_mv);
        }
        gfx_bind_vertices(vbo);
        shader_arrays(&t->r, 0);
        gfx_bind_indices(ibo);
        gfx_draw_indexed(b->chunk >= 0 ? b->first : 0, b->icount);
        glview_count(GLC_LOTS, 1);
    }
    if (bound) {
        gfx_gpu_zone(zone);
        st->mat = -1;
        st->prog = -1;
        st->vbo = 0;
        st->arr_mat = -1;
        st->ibo = ~0u;
        st->mv = 0;
        st->okey = ~0u;
    }
}

/* At the end of the load: the dynamic sky's program and noise, when ~Dynamic Sky is on and the scene has a dome; the
   ground's height the clouds stand over (the AIW's mean height, else the SKYBOXI's), the dome's distance. */
static void sky_dome_loaded(char *line, size_t cap) {
    int i, n = 0;
    double ysum = 0;
    float far = 0;
    g_dyn_sky = 0;
    g_dyn_domes = 0;
    for (i = 0; i < g_sky_list_n; i++) {
        const Batch *b = &g_batches[g_sky_list[i]];
        float d = 0;
        int k;
        if (!b->sky_dome || !b->icount) continue;
        g_dyn_domes++;
        for (k = 0; k < 3; k++) {
            float m = fmaxf(fabsf(b->lo[k]), fabsf(b->hi[k]));
            d += m * m;
        }
        if (sqrtf(d) > far) far = sqrtf(d);
    }
    for (i = 0; i < g_wp_count; i++) {
        ysum += g_wp[i].y;
        n++;
    }
    g_dyn_ground = n ? (float)(ysum / n) : (g_sky_box_rec >= 0 && g_srec ? g_srec[g_sky_box_rec].pos[1] : 0.0f);
    /* A hemisphere's far corner is its radius times the root of three; the scene's SkyFogDistance=(d) in its place. */
    g_dyn_dome_dist = g_sky_fog_distance > 0.0f ? g_sky_fog_distance : far > 0 ? far / 1.7320508f : 1500.0f;
    if (sky_dome_on() && g_dyn_domes) g_dyn_sky = shader_sky_ready() && sky_noise_tex() != 0;
    /* The light sky where the dynamic one is off or could not be made (the console's). */
    g_lite_sky = !g_dyn_sky && g_dyn_domes && port_on(PORT_LIGHT_SKY) && shader_sky_kind_ready(8);
    g_lite_now = 0;
    /* the dome's pipelines made while the track loads (the main view's, the rear view's), not at its first frame */
    for (i = 0; i < g_sky_list_n && (g_dyn_sky || g_lite_sky); i++) {
        const Batch *b = &g_batches[g_sky_list[i]];
        if (!b->sky_dome || !b->icount) continue;
        shader_sky_dome_prepare(g_dyn_sky ? 1 : 8, &g_mats[b->mat].r);
        /* ~Sky Cloud Definition: the reduced picture laid on the dome (sky_picture.c) */
        if (g_dyn_sky && port_value(PORT_SKY_CLOUD_DEFINITION) >= 2.0f) shader_sky_dome_prepare(15, &g_mats[b->mat].r);
    }
    /* the clouds' shadow map's pipeline too */
    if (g_dyn_sky) sky_cloud_shadow_prepare();
    /* ~Sky Track Clouds: the track's painted cloud layers under the dynamic sky's clouds (the light sky has none: the
       track's layers stay over it). */
    {
        int nt = 0;
        for (i = 0; i < g_batch_count; i++)
            if (g_batches[i].icount && g_batches[i].cloud && g_batches[i].sky_under >= 0) nt++;
        g_sky_no_track_clouds = g_dyn_sky && nt > 0 && !port_on(PORT_SKY_TRACK_CLOUDS);
        snprintf(line, cap,
                 "sky: dynamic sky %s (~Dynamic Sky %d), light sky %s (~Light Sky %d): %d dome batches of SKY, dome %.0f m, ground %.1f m (%s); the "
                 "track's cloud layers %d batches%s",
                 g_dyn_sky ? "on" : "off", sky_dome_on(), g_lite_sky ? "on" : "off", port_on(PORT_LIGHT_SKY), g_dyn_domes, g_dyn_dome_dist, g_dyn_ground,
                 n ? "the AIW's mean height" : "SKYBOXI's", nt,
                 !nt ? "" : g_sky_no_track_clouds ? ", left out (~Sky Track Clouds 0)" : g_dyn_sky ? ", drawn over it (~Sky Track Clouds 1)" : ", drawn");
    }
}

/* The domes (3.3), only without the SKY instance or the SKY material: shown with the weight of their state (ambient
   alpha of their material = the weight in 1/255), their own meshes hidden at weight 0. */
void sky_domes(const TodOut *o) {
    const float *R = g_tod.range;
    float s = o->sun_s, w[4];
    int show[4], e, k;
    if (!g_skye_n || (g_sky_named && g_sky_mat_named) || !o->tod_ok) return;
    show[2] = R[0] < s && s < R[3] && o->day_s > 43200.0f;
    show[0] = R[0] < s && s < R[3] && o->day_s < 43200.0f;
    w[0] = w[2] = s <= R[2] ? (s <= R[1] ? (s - R[0]) / (R[1] - R[0]) : 1.0f) : 1.0f - (s - R[2]) / (R[3] - R[2]);
    show[1] = s > R[2];
    w[1] = s <= R[3] ? (s - R[2]) / (R[3] - R[2]) : 1.0f;
    show[3] = s < R[1];
    w[3] = s >= R[0] ? 1.0f - (s - R[0]) / (R[1] - R[0]) : 1.0f;
    for (e = 0; e < g_skye_n; e++) {
        SkyEntry *d = &g_skye[e];
        if (d->kind != SKYE_DOME) continue;
        k = d->dome;
        d->hidden = !show[k];
        if (show[k] && g_dome_mat[k] >= 0) g_mats[g_dome_mat[k]].r.amb[3] = (float)lrintf(w[k] * 255.0f) / 255.0f;
    }
}

/* The main camera (race.c, once a frame before the views): the sky is put over it for every view of the frame. */
void track_sky_camera(const float eye[3]) {
    memcpy(g_sky_eye, eye, sizeof(g_sky_eye));
    g_sky_eye_set = 1;
}

/* At the load's start and the unload: nothing of the last scene's sky. */
void sky_reset(void) {
    int i;
    for (i = 0; i < g_sky_note_n; i++) free(g_sky_note[i].yr);
    g_sky_note_n = 0;
    for (i = 0; i < g_skyl_n; i++) free(g_skyl[i].cpu);
    memset(g_skyl, 0, sizeof(g_skyl));
    g_skyl_n = 0;
    free(g_srec);
    g_srec = 0;
    g_srec_n = g_srec_closes = g_sky_named = g_sky_mat_named = 0;
    g_sky_mat = -1;
    g_skye_n = 0;
    g_sky_box_rec = g_sky_day_rec = g_sky_box_entry = -1;
    g_sky_dome_rec = -1;
    g_dyn_sky = g_dyn_domes = 0;
    g_sky_no_track_clouds = 0;
    for (i = 0; i < 4; i++) g_dome_mat[i] = -1;
    free(g_sky_list);
    g_sky_list = 0;
    g_sky_list_n = 0;
    g_sky_box_ok = 0;
    g_sky_first = 1;
    g_sky_grey = -1;
    g_sky_n_set = -1.0f;
    g_sky_t = g_sky_t_pub = g_sky_t_done = 0.0;
    g_sky_pub = g_sky_done = 0;
    g_sky_eye_set = 0;
    g_sky_uploads = g_sky_uploaded_bytes = 0;
    g_sky_said = 0;
}

/* The end of the load: the PLR's keys, the clouds' four draws of the effects' table u (even without clouds), the
   records let go; a line for the log. */
void sky_loaded(void) {
    float cs = settings_value("Cloud Scroll", 0.0f), P = settings_value("Skybox Positioning", 1.0f);
    char line[400];
    int k, live = 0, kept = 0;
    cs = cs < 0.0f ? 0.0f : cs > 0.01f ? 0.01f : cs;
    g_sky_P = P < 0.0f ? 0.0f : P > 1.0f ? 1.0f : P;
    g_sky_blend = settings_value("Cloud Blend", 0.0f) != 0.0f;
    for (k = 0; k < 2; k++) {
        g_sky_speed[k][0] = (particles_u() * 0.5f + 0.5f) * cs;
        g_sky_speed[k][1] = (particles_u() * 0.5f + 0.5f) * cs;
    }
    for (k = 0; k < g_skyl_n; k++) {
        live += g_skyl[k].cpu != 0;
        kept += g_skyl[k].cpu ? g_skyl[k].vcount * g_skyl[k].stride : 0;
    }
    snprintf(line, sizeof(line),
             "sky: SKYBOXI %s, %d batches follow the camera (farthest corner %.0f m; the game cuts the sky at 10000 m), %d entries "
             "(J and clouds %d), clouds box %s %.1f..%.1f, %d batches written again (%d KiB kept), Skybox Positioning %.2f, "
             "Cloud Scroll %.4f (speeds %.4f %.4f / %.4f %.4f), Cloud Blend %d, %s, views' Clear %d/%d",
             g_sky_box_rec >= 0 ? g_srec[g_sky_box_rec].name : "absent", g_sky_list_n, g_sky_far_seen, g_skye_n, g_skyl_n,
             g_sky_box_ok ? "" : "(none)", g_sky_xmin, g_sky_xmax, live, kept / 1024, g_sky_P, cs, g_sky_speed[0][0], g_sky_speed[0][1],
             g_sky_speed[1][0], g_sky_speed[1][1], g_sky_blend, g_sky_named && g_sky_mat_named ? "SKY images" : "domes",
             g_scn.clear[0], g_scn.clear[1]);
    glview_log(line);
    sky_dome_loaded(line, sizeof(line));
    glview_log(line);
    sky_notes_said(g_dyn_ground);
    free(g_srec);
    g_srec = 0;
    g_srec_n = 0;
}

/* The clouds' maps (4.2): the track's LOGOMAP.MAS, opened among the scene's archives (the game opens it for the swap
   alone); on a track other than the last one (its GDB's name, 11 letters, as the game keeps it), one map whose name
   begins with CLOUDS and one with CLOUDR drawn by the game's rand(), each only when the archive has some. */
static char g_cloud_track[12], g_cloud_pick[2][32];
static int g_cloud_maps_on;
/* The scene materials made from a WCCLOUD material (track_cloud_maps_set gives them another map): their index, kind,
   letter and the base stage's way of loading. */
typedef struct CloudMat {
    int mat, kind, letter, mips, keep, sflags;
    uint32_t skey;
} CloudMat;
static CloudMat g_cloud_mats[32];
static int g_cloud_mat_n;
static CloudMat g_cloud_next; /* the WCCLOUD material being resolved (mat_for), kind -1 none */

void sky_cloud_maps(const char *gdb_path) {
    char dir[PATH_CAP], path[PATH_CAP + 16], name[64], line[200];
    const char *base = gdb_path, *p;
    int is_new, k;
    g_cloud_maps_on = 0;
    g_cloud_mat_n = 0;
    g_cloud_next.kind = -1;
    for (p = gdb_path; *p; p++)
        if (*p == '/' || *p == '\\') base = p + 1;
    str_copy(name, sizeof(name), base);
    if (strchr(name, '.')) *strchr(name, '.') = 0;
    name[11] = 0;
    is_new = strcmp(g_cloud_track, name) != 0;
    if (is_new) str_copy(g_cloud_track, sizeof(g_cloud_track), name);
    parent_of(gdb_path, dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/LOGOMAP.MAS", dir);
    if (!mas_search_archive(&g_files, path)) {
        snprintf(line, sizeof(line), "sky: %s absent: the WCCLOUDS / WCCLOUDR materials keep their maps", path);
        glview_log(line);
        return;
    }
    {
        const MasIndex *m = &g_files.mas[g_files.mas_count - 1];
        if (is_new) {
            int list[2][256], n[2] = {0, 0}, i;
            for (i = 0; i < m->count; i++) {
                if (strncmp(m->entries[i].name, "CLOUDS", 6) == 0 && n[0] < 256) list[0][n[0]++] = i;
                if (strncmp(m->entries[i].name, "CLOUDR", 6) == 0 && n[1] < 256) list[1][n[1]++] = i;
            }
            for (k = 0; k < 2; k++)
                if (n[k] > 0) str_copy(g_cloud_pick[k], sizeof(g_cloud_pick[k]), m->entries[list[k][game_rand() % n[k]]].name);
        }
    }
    g_cloud_maps_on = 1;
    snprintf(line, sizeof(line), "sky: %s: WCCLOUDS takes \"%s\", WCCLOUDR \"%s\"", path, g_cloud_pick[0], g_cloud_pick[1]);
    glview_log(line);
}

/* A material WCCLOUDS<L> or WCCLOUDR<L> (L = A..D): its base map becomes <base><L><ext>, else <base><ext>, else the name
   drawn, the first the scene's window has (<base>: the name before its first dot, a last A..D taken off; <ext>: from
   that dot, .TGA without one). 0 when nothing changes. */
/* The map of clouds' kind (0 S, 1 R) for the letter L of its material, from the name drawn: the first of <base><L><ext>,
   <base><ext>, the name, that the scene's window has. 0 when none. */
static int sky_cloud_map(int kind, int letter, char *out, size_t cap) {
    char stem[40], ext[40], cand[3][96];
    const char *pick = g_cloud_pick[kind], *dot;
    int c, n;
    if (!pick[0]) return 0;
    str_copy(stem, sizeof(stem), pick);
    dot = strchr(pick, '.');
    str_copy(ext, sizeof(ext), dot ? dot : ".TGA");
    if (strchr(stem, '.')) *strchr(stem, '.') = 0;
    n = (int)strlen(stem);
    if (n > 0 && stem[n - 1] >= 'A' && stem[n - 1] <= 'D') stem[n - 1] = 0;
    snprintf(cand[0], sizeof(cand[0]), "%s%c%s", stem, letter, ext);
    snprintf(cand[1], sizeof(cand[1]), "%s%s", stem, ext);
    str_copy(cand[2], sizeof(cand[2]), pick);
    for (c = 0; c < 3; c++) {
        uint8_t head[4];
        size_t got = 0, full = 0;
        if (mas_search_peek(&g_files, cand[c], head, 0, &got, &full)) {
            str_copy(out, cap, cand[c]);
            return 1;
        }
    }
    return 0;
}

int sky_cloud_material(const GmtMaterial *m, GmtMaterial *out) {
    int kind, st, letter;
    g_cloud_next.kind = -1;
    if (!g_cloud_maps_on || strlen(m->name) != 9 || strncasecmp(m->name, "WCCLOUD", 7) != 0) return 0;
    kind = toupper((unsigned char)m->name[7]) == 'S' ? 0 : toupper((unsigned char)m->name[7]) == 'R' ? 1 : -1;
    letter = toupper((unsigned char)m->name[8]);
    if (kind < 0 || letter < 'A' || letter > 'D' || !g_cloud_pick[kind][0]) return 0;
    *out = *m;
    st = out->base;
    if (st < 0 || st >= out->stage_count) return 0;
    if (!sky_cloud_map(kind, letter, out->stages[st].texture, sizeof(out->stages[st].texture))) return 0;
    g_cloud_next.kind = kind;
    g_cloud_next.letter = letter;
    g_cloud_next.mips = stage_mip_mode(&out->stages[st]);
    g_cloud_next.keep = (out->stages[st].flags & GMT_STAGE_NO_REDUCE) != 0;
    g_cloud_next.sflags = out->stages[st].flags;
    g_cloud_next.skey = image_stage_key(out->stages[st].flags, out->stages[st].type, out->stages[st].key);
    return 1;
}

void sky_cloud_note(int mat) {
    int i;
    if (g_cloud_next.kind < 0 || mat < 0) return;
    for (i = 0; i < g_cloud_mat_n; i++) {
        if (g_cloud_mats[i].mat == mat) return;
    }
    if (g_cloud_mat_n < (int)(sizeof(g_cloud_mats) / sizeof(g_cloud_mats[0]))) {
        g_cloud_mats[g_cloud_mat_n] = g_cloud_next;
        g_cloud_mats[g_cloud_mat_n++].mat = mat;
    }
    g_cloud_next.kind = -1;
}

void track_cloud_maps(char *s, char *r, size_t cap) {
    str_copy(s, cap, g_cloud_pick[0]);
    str_copy(r, cap, g_cloud_pick[1]);
}

/* A replay's clouds' maps (class 1, sub-type 5): names other than the scene's become its picks and the WCCLOUD
   materials take their maps at once. */
void track_cloud_maps_set(const char *s, const char *r) {
    int i;
    if (!s || !r || (strcmp(s, g_cloud_pick[0]) == 0 && strcmp(r, g_cloud_pick[1]) == 0)) return;
    str_copy(g_cloud_pick[0], sizeof(g_cloud_pick[0]), s);
    str_copy(g_cloud_pick[1], sizeof(g_cloud_pick[1]), r);
    for (i = 0; i < g_cloud_mat_n; i++) {
        CloudMat *c = &g_cloud_mats[i];
        char name[96];
        if (c->mat < 0 || c->mat >= g_mat_count || !sky_cloud_map(c->kind, c->letter, name, sizeof(name))) continue;
        g_tex_mips = c->mips;
        g_tex_keep = c->keep;
        g_tex_sflags = c->sflags;
        g_tex_skey = c->skey;
        g_mats[c->mat].tex[RS_T0] = texture_for(name, -1);
        g_tex_mips = 0;
        g_tex_keep = 0;
        g_tex_sflags = 0;
        g_tex_skey = 0;
    }
}

/* The pit stalls' team logos (spec_mods_seuls 9): with the track's LOGOMAP.MAS open, the global material PBOXnn (nn
   below the rFm's PitGroupOrder groups, counted from the end with ReversePitOrder; 52 at most) takes Logo<T><M>.bmp,
   else Logo<T>.bmp, else PBOXnn.bmp, the first the scene's window has: T the group's first 4 letters, M the rFm's Mod
   Name (else Game Name): 4 digits in a row when it has some (looked for from its end - 4 down to its second character),
   else its first 4 letters; nothing without either key. None found: the game's message, the map kept. 0 when nothing
   changes. */
int logo_material(const GmtMaterial *m, GmtMaterial *out) {
    const Rfm *rfm = rfm_current();
    char team[8], mod[8] = "", cand[3][96], line[400];
    const char *src;
    int nn, st, c;
    if (!g_cloud_maps_on || !rfm || strlen(m->name) != 6 || strncasecmp(m->name, "PBOX", 4) != 0 || m->name[4] < '0' || m->name[4] > '9' ||
        m->name[5] < '0' || m->name[5] > '9')
        return 0;
    nn = (m->name[4] - '0') * 10 + (m->name[5] - '0');
    if (nn >= 52 || nn >= rfm->pit_group_count) return 0;
    snprintf(team, sizeof(team), "%.4s", rfm->pit_groups[track_reverse_pits() ? rfm->pit_group_count - 1 - nn : nn]);
    src = rfm->has_mod_name ? rfm->name : rfm->has_game_name ? rfm->game_name : 0;
    if (src) {
        size_t len = strlen(src);
        snprintf(mod, sizeof(mod), "%.4s", src);
        if (len > 4) {
            const char *p;
            for (p = src + len - 4; p > src; p--) {
                if (p[0] >= '0' && p[0] <= '9' && p[1] >= '0' && p[1] <= '9' && p[2] >= '0' && p[2] <= '9' && p[3] >= '0' && p[3] <= '9') {
                    snprintf(mod, sizeof(mod), "%.4s", p);
                    break;
                }
            }
        }
    }
    snprintf(cand[0], sizeof(cand[0]), "Logo%s%s.bmp", team, mod);
    snprintf(cand[1], sizeof(cand[1]), "Logo%s.bmp", team);
    snprintf(cand[2], sizeof(cand[2]), "%s.bmp", m->name);
    *out = *m;
    st = out->base;
    if (st < 0 || st >= out->stage_count) return 0;
    for (c = 0; c < 3; c++) {
        uint8_t head[4];
        size_t got = 0, full = 0;
        if (mas_search_peek(&g_files, cand[c], head, 0, &got, &full)) {
            str_copy(out->stages[st].texture, sizeof(out->stages[st].texture), cand[c]);
            snprintf(line, sizeof(line), "logos: %s takes %s", m->name, cand[c]);
            glview_log(line);
            return 1;
        }
    }
    snprintf(line, sizeof(line), "logos: Unable to adjust texture for material: %s, tex0=%s, tex1=%s, tex2=%s", m->name, cand[0], cand[1], cand[2]);
    glview_log(line);
    return 0;
}
