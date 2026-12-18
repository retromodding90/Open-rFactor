/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Port tool, the track survey (test word "tracksurvey"; apps_surveys.c apps_track_survey): the scene's meshes, maps and
   walls written to a file. */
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

/* ---- Port tool: the track survey (test word "tracksurvey"; apps_surveys.c apps_track_survey) ---- */

static void *sv_grow(void *p, int *cap, int need, size_t size) {
    if (need <= *cap) return p;
    {
        int c = *cap ? *cap * 2 : 256;
        void *g;
        while (c < need) c *= 2;
        g = realloc(p, (size_t)c * size);
        if (!g) return 0;
        *cap = c;
        return g;
    }
}

static void sv_clear(void) {
    free(g_survey.inst);
    free(g_survey.mesh);
    free(g_survey.win);
    free(g_survey.tex);
    free(g_survey.req_mesh);
    {
        int on = g_survey.on;
        memset(&g_survey, 0, sizeof(g_survey));
        g_survey.on = on;
    }
}

void track_survey_begin(int on) {
    sv_clear();
    g_survey.on = on;
}

int sv_inst_open(const char *name, int parent, int depth) {
    SvInst *g = sv_grow(g_survey.inst, &g_survey.inst_cap, g_survey.inst_n + 1, sizeof(SvInst));
    SvInst *s;
    if (!g) return -1;
    g_survey.inst = g;
    s = &g_survey.inst[g_survey.inst_n];
    memset(s, 0, sizeof(*s));
    str_copy(s->name, sizeof(s->name), name);
    s->parent = parent;
    s->depth = depth;
    s->obj_type = -1;
    s->sinst = -1;
    s->mesh0 = -1;
    return g_survey.inst_n++;
}

void sv_mesh_line(int inst, const char *file, unsigned bits, float lod_in, float lod_out, int req, int why) {
    SvMesh *g = sv_grow(g_survey.mesh, &g_survey.mesh_cap, g_survey.mesh_n + 1, sizeof(SvMesh));
    SvMesh *m;
    if (!g || inst < 0) return;
    g_survey.mesh = g;
    m = &g_survey.mesh[g_survey.mesh_n];
    memset(m, 0, sizeof(*m));
    m->inst = inst;
    str_copy(m->file, sizeof(m->file), file);
    m->bits = (uint16_t)bits;
    m->lod_in = lod_in;
    m->lod_out = lod_out;
    m->req = req;
    m->why = (uint8_t)why;
    if (g_survey.inst[inst].mesh0 < 0) g_survey.inst[inst].mesh0 = g_survey.mesh_n;
    g_survey.inst[inst].meshes++;
    if (req >= 0) {
        int old = g_survey.req_cap, k;
        int *r = sv_grow(g_survey.req_mesh, &g_survey.req_cap, req + 1, sizeof(int));
        if (r) {
            g_survey.req_mesh = r;
            for (k = old; k < g_survey.req_cap; k++) r[k] = -1;
            r[req] = g_survey.mesh_n;
        }
    }
    g_survey.mesh_n++;
}

/* A folder's path compared without case and with either separator (the window's are resolved on the disk's names). */
static int sv_same_dir(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = *a == '\\' ? '/' : (char)tolower((unsigned char)*a), y = *b == '\\' ? '/' : (char)tolower((unsigned char)*b);
        if (x != y) return 0;
    }
    while (*a == '/' || *a == '\\') a++;
    while (*b == '/' || *b == '\\') b++;
    return !*a && !*b;
}

void sv_window(int mas, const char *value, int ok, const char *path) {
    SvWin *g = sv_grow(g_survey.win, &g_survey.win_cap, g_survey.win_n + 1, sizeof(SvWin));
    SvWin *w;
    if (!g) return;
    g_survey.win = g;
    w = &g_survey.win[g_survey.win_n++];
    w->mas = (uint8_t)mas;
    w->ok = (uint8_t)ok;
    str_copy(w->value, sizeof(w->value), value);
    str_copy(w->path, sizeof(w->path), path ? path : "");
    if (!ok && !mas) {
        /* A SearchPath not added: the folder is already in the window (the game ignores it too), or there is none. */
        char rel[PATH_CAP], cand[PATH_CAP];
        size_t n;
        int k, j;
        str_copy(rel, sizeof(rel), value);
        str_trim(rel);
        n = strlen(rel);
        while (n > 0 && (rel[n - 1] == '\\' || rel[n - 1] == '/')) rel[--n] = 0;
        for (k = 0; k < 2 && w->ok != 2; k++) {
            const char *from = k == 0 ? g_files.dirs[0].path : g_files.base;
            if (!from[0]) continue;
            if (!strcmp(rel, ".") || !rel[0]) snprintf(cand, sizeof(cand), "%s", from);
            else snprintf(cand, sizeof(cand), "%s/%s", from, rel);
            for (j = 1; j < g_files.dir_count; j++) {
                if (sv_same_dir(cand, g_files.dirs[j].path)) {
                    w->ok = 2;
                    str_copy(w->path, sizeof(w->path), g_files.dirs[j].path);
                }
            }
        }
    }
}

void sv_tex(char kind, const char *name) {
    char (*g)[72] = sv_grow(g_survey.tex, &g_survey.tex_cap, g_survey.tex_n + 1, sizeof(*g_survey.tex));
    if (!g) return;
    g_survey.tex = g;
    g_survey.tex[g_survey.tex_n][0] = kind;
    str_copy(g_survey.tex[g_survey.tex_n] + 1, sizeof(g_survey.tex[0]) - 1, name);
    g_survey.tex_n++;
}

void sv_req_result(int req, int status, const GmtMesh *mesh) {
    SvMesh *m;
    if (req < 0 || req >= g_survey.req_cap || g_survey.req_mesh[req] < 0) return;
    m = &g_survey.mesh[g_survey.req_mesh[req]];
    m->status = (uint8_t)status;
    if (mesh) {
        /* Its place: the centre of its vertices' box (as the scene places them) and half its diagonal (the file's own
           sphere is not always the mesh's: Targa_rally's xsector1.GMT says 9.7 km). */
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, mv[12];
        int i, v, k, moved = req_move(&g_reqs[req], mesh, mv);
        for (i = 0; i < mesh->prim_count; i++) {
            for (v = 0; v < mesh->prims[i].vcount; v++) {
                float pnt[3];
                memcpy(pnt, mesh->prims[i].verts + (size_t)v * 8, sizeof(pnt));
                if (moved) move_point(mv, pnt);
                for (k = 0; k < 3; k++) {
                    if (!(pnt[k] == pnt[k])) continue;
                    if (pnt[k] < lo[k]) lo[k] = pnt[k];
                    if (pnt[k] > hi[k]) hi[k] = pnt[k];
                }
            }
        }
        if (lo[0] <= hi[0]) {
            for (k = 0; k < 3; k++) m->sph[k] = 0.5f * (lo[k] + hi[k]);
            m->sph[3] = 0.5f * sqrtf((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
        }
        if (trigger_for(g_reqs[req].name)) {
            /* The trigger's planes: its triangles' centres, gathered. */
            for (i = 0; i < mesh->prim_count; i++) {
                const GmtPrim *pr = &mesh->prims[i];
                int t;
                for (t = 0; t + 2 < pr->icount; t += 3) {
                    float c[3] = {0, 0, 0};
                    int j, near = -1;
                    for (j = 0; j < 3; j++) {
                        float pnt[3];
                        memcpy(pnt, pr->verts + (size_t)pr->indices[t + j] * 8, sizeof(pnt));
                        if (moved) move_point(mv, pnt);
                        for (k = 0; k < 3; k++) c[k] += pnt[k] / 3.0f;
                    }
                    if (!(c[0] == c[0]) || !(c[1] == c[1]) || !(c[2] == c[2])) continue;
                    for (j = 0; j < m->spots && near < 0; j++) {
                        float dx = m->spot[j][0] - c[0], dz = m->spot[j][2] - c[2];
                        if (dx * dx + dz * dz < 2500.0f) near = j;
                    }
                    if (near >= 0) {
                        m->spot_n[near]++;
                    } else if (m->spots < SV_SPOTS) {
                        memcpy(m->spot[m->spots], c, sizeof(c));
                        m->spot_n[m->spots++] = 1;
                    }
                }
            }
        }
    }
}

/* Where the window gives a file: "<path>" for a loose one, "<MAS path>:<member as its directory has it>"; with the mod
   archive that holds the loose file or the MAS ("archive <name>") or "folder". 0 when the window has no such file. */
static int sv_where(const char *name, char *out, size_t cap) {
    MasWhere w;
    char arc[256];
    if (!name || !name[0] || !mas_search_where(&g_files, name, &w)) return 0;
    if (!modfs_archive_of(w.path, arc, sizeof(arc))) str_copy(arc, sizeof(arc), "folder");
    else {
        char tmp[300];
        snprintf(tmp, sizeof(tmp), "archive %s", arc);
        str_copy(arc, sizeof(arc), tmp);
    }
    if (w.mas >= 0) snprintf(out, cap, "%s:%s [%s]", w.path, w.member, arc);
    else snprintf(out, cap, "%s [%s]", w.path, arc);
    return 1;
}

/* A map's file as the scene's loaders look for it (base_file's order for a base map; the .dds then the name for a stage
   or a cube map). */
static int sv_tex_where(const char *kind_name, char *out, size_t cap, char *file, size_t fcap) {
    int step;
    if (kind_name[0] == 'b' || kind_name[0] == 'a') {
        int frame = kind_name[0] == 'a' ? atoi(kind_name + 1) : -1;
        const char *name = kind_name[0] == 'a' && strlen(kind_name) > 4 ? kind_name + 4 : kind_name + 1;
        for (step = 0; base_file(name, frame, step, file, fcap); step++) {
            if (sv_where(file, out, cap)) return 1;
        }
        return 0;
    }
    {
        char base[72];
        char *dot;
        str_copy(base, sizeof(base), kind_name + 1);
        dot = strrchr(base, '.');
        if (dot) *dot = 0;
        snprintf(file, fcap, "%s.dds", base);
        if (sv_where(file, out, cap)) return 1;
        str_copy(file, fcap, kind_name + 1);
        return sv_where(file, out, cap);
    }
}

/* The fixed collision instances a car's box at a place cuts (walls grid): 16 segments of the box (from the place, the
   nose's point, 4.2 m back, 1.8 m wide, from 0.2 to 1.3 m above y). Each instance's ScnInst once in hit[] (n at most
   room); the count of triangles cut. */
static int sv_box_walls(const float p[3], float y, float yaw, int *hit, int *n, int room) {
    float f[3] = {-sinf(yaw), 0, -cosf(yaw)}, l[3] = {cosf(yaw), 0, -sinf(yaw)};
    float c[8][3];
    static const int e[16][2] = {{0, 1}, {1, 3}, {3, 2}, {2, 0}, {4, 5}, {5, 7}, {7, 6}, {6, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
                                 {0, 7}, {1, 6}, {0, 5}, {2, 7}};
    int k, s, tris = 0;
    for (k = 0; k < 8; k++) {
        float back = (k & 1) ? 4.2f : 0.0f, side = (k & 2) ? 0.9f : -0.9f, up = (k & 4) ? 1.3f : 0.2f;
        int a;
        for (a = 0; a < 3; a++) c[k][a] = p[a] - f[a] * back + l[a] * side;
        c[k][1] = y + up;
    }
    *n = 0;
    if (!g_walls.start || !g_walls.items) return 0;
    for (s = 0; s < 16; s++) {
        const float *a = c[e[s][0]], *b = c[e[s][1]];
        float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        int cx0 = (int)((fminf(a[0], b[0]) - g_walls.x0) / HAT_CELL), cx1 = (int)((fmaxf(a[0], b[0]) - g_walls.x0) / HAT_CELL);
        int cz0 = (int)((fminf(a[2], b[2]) - g_walls.z0) / HAT_CELL), cz1 = (int)((fmaxf(a[2], b[2]) - g_walls.z0) / HAT_CELL);
        int cx, cz, i;
        if (cx1 < 0 || cz1 < 0 || cx0 >= g_walls.w || cz0 >= g_walls.h) continue;
        if (cx0 < 0) cx0 = 0;
        if (cz0 < 0) cz0 = 0;
        if (cx1 >= g_walls.w) cx1 = g_walls.w - 1;
        if (cz1 >= g_walls.h) cz1 = g_walls.h - 1;
        for (cz = cz0; cz <= cz1; cz++) {
            for (cx = cx0; cx <= cx1; cx++) {
                int cell = cz * g_walls.w + cx;
                for (i = g_walls.start[cell]; i < g_walls.start[cell + 1]; i++) {
                    int t = g_walls.items[i], ci, rank, j, seen = 0;
                    float nn[3];
                    if (seg_tri(a, d, g_walls.tri + (size_t)t * 9, nn) < 0) continue;
                    tris++;
                    ci = g_walls.ci ? g_walls.ci[t] : -1;
                    rank = ci >= 0 && ci < g_ci_n ? g_ci[ci].rank : -1;
                    for (j = 0; j < *n; j++) seen |= hit[j] == rank;
                    if (!seen && *n < room) hit[(*n)++] = rank;
                }
            }
        }
    }
    return tris;
}

/* One place of the AIW: its ground as the placement probes it (the nearest surface no more than 1.2 m above, any
   distance below), the highest ground over it (a car put under the ground), the walls its box cuts, the free objects in
   it, the nearest point of the AI's path. */
static void sv_place(TrackSurveyOut out, void *ctx, const char *kind, int index, const float pos[3], float yaw, const int *sv_of_sinst, int counts[6]) {
    char line[1200], names[700] = "";
    float gy = 0, top = 0, ny[3];
    int tri = 0, have, above, hit[16], nh = 0, tris, k, objs = 0, near_wp = -1;
    float best = 1e30f, y;
    have = ground_probe(pos[0], pos[1], pos[2], 1.2f, 0, &tri, &gy, ny, 0, &(unsigned){0});
    /* Under the ground: no surface the placement takes (none below, none within 1.2 m above) but one higher up. */
    above = !have && hat_surface(pos[0], pos[2], pos[1] + 200.0f, &top, 0, 0, &(unsigned){0}) && top > pos[1] + 1.2f;
    y = have ? gy : pos[1];
    tris = sv_box_walls(pos, y, yaw, hit, &nh, 16);
    for (k = 0; k < nh; k++) {
        size_t n = strlen(names);
        int s = hit[k] >= 0 && sv_of_sinst ? sv_of_sinst[hit[k]] : -1;
        snprintf(names + n, sizeof(names) - n, "%s%s", n ? "," : "", s >= 0 ? g_survey.inst[s].name : "?");
    }
    {
        float f[3] = {-sinf(yaw), 0, -cosf(yaw)};
        float cc[3] = {pos[0] - f[0] * 2.1f, y + 0.7f, pos[2] - f[2] * 2.1f};
        for (k = 0; k < objects_count(); k++) {
            float op[3], r[9], d;
            if (!objects_pose(k, op, r)) continue;
            d = sqrtf((op[0] - cc[0]) * (op[0] - cc[0]) + (op[1] - cc[1]) * (op[1] - cc[1]) + (op[2] - cc[2]) * (op[2] - cc[2]));
            if (d < 2.3f + objects_radius(k)) objs++;
        }
    }
    for (k = 0; k < g_wp_count; k++) {
        float dx = g_wp[k].x - pos[0], dy = g_wp[k].y - pos[1], dz = g_wp[k].z - pos[2], d = dx * dx + dy * dy + dz * dz;
        if (d < best) {
            best = d;
            near_wp = k;
        }
    }
    snprintf(line, sizeof(line), "place %s %d (%.2f %.2f %.2f) yaw %.3f ground %s%.2f dy %.2f%s%s walls %d (%d triangles)%s%s objects %d path %.1f m (point %d)",
             kind, index, pos[0], pos[1], pos[2], yaw, have ? "" : "none ", have ? gy : 0.0f, have ? pos[1] - gy : 0.0f,
             above ? " UNDER-GROUND " : "", above ? "" : "", nh, tris, nh ? " " : "", names, objs, near_wp >= 0 ? sqrtf(best) : -1.0f, near_wp);
    out(ctx, line);
    counts[0]++;
    if (!have) counts[1]++;
    if (above) counts[2]++;
    if (nh) counts[3]++;
    if (objs) counts[4]++;
    if (near_wp < 0 || best > 30.0f * 30.0f) counts[5]++;
}

static const char *sv_mesh_bits(unsigned b, char *out, size_t cap) {
    snprintf(out, cap, "%s%s%s%s%s%s%s%s", b & SVM_COLL ? " coll" : "", b & SVM_HAT ? " hat" : "", b & SVM_VISFALSE ? " visible=false" : "",
             b & SVM_RENDFALSE ? " render=false" : "", b & SVM_SHADOWOBJ ? " shadowobject" : "", b & SVM_SHADOWMADE ? " shadow-made" : "",
             b & SVM_DEFORM ? " deformable" : "", b & SVM_SKY ? " sky" : "");
    return out;
}

static int sv_trigger_name(const char *name) {
    return trigger_for(name) != 0;
}

/* An instance's mesh lines in the survey (track_survey_write): each mesh, where its file is, whether the port
   read it, and the triangles near its spots. */
static void survey_mesh_lines(TrackSurveyOut out, void *ctx, TrackSurveyCounts *cn, int i, const SvInst *si) {
    char line[1600], where[PATH_CAP + 400], bits[160];
    int k;
    for (k = si->mesh0; k >= 0 && k < g_survey.mesh_n && g_survey.mesh[k].inst == i; k++) {
        const SvMesh *m = &g_survey.mesh[k];
        int found = sv_where(m->file, where, sizeof(where));
        static const char *const k_status[5] = {"not tried", "loaded", "ABSENT", "NOT READ", "empty (no primitive)"};
        static const char *const k_whyread[5] = {"", "not loaded (Track Detail)", "not read by the port (hidden, no collision)", "no memory", "no file name"};
        cn->mesh_lines++;
        if (!found) cn->lines_absent++;
        if (m->req >= 0) {
            cn->read++;
            cn->loaded += m->status == SVS_LOADED;
            cn->absent += m->status == SVS_ABSENT;
            cn->unread += m->status == SVS_UNREAD;
            cn->empty += m->status == SVS_EMPTY;
        }
        snprintf(line, sizeof(line), "  mesh \"%s\"%s lod %g/%g -> %s%s %s", m->file, sv_mesh_bits(m->bits, bits, sizeof(bits)), m->lod_in, m->lod_out,
                 m->req >= 0 ? k_status[m->status < 5 ? m->status : 0] : k_whyread[m->why < 5 ? m->why : 0], found ? "," : (m->req >= 0 ? "" : ", FILE ABSENT"),
                 found ? where : "");
        out(ctx, line);
        {
            int j;
            for (j = 0; j < m->spots; j++) {
                snprintf(line, sizeof(line), "    triangles near (%.1f %.1f %.1f): %d%s", m->spot[j][0], m->spot[j][1], m->spot[j][2], m->spot_n[j],
                         m->req >= 0 && g_reqs[m->req].trigger ? " (a trigger plane)" : m->req >= 0 && (g_reqs[m->req].flags & MESH_COLL) ? " (a wall)" : "");
                out(ctx, line);
            }
        }
    }
}

/* The maps the materials asked for. */
static void survey_maps(TrackSurveyOut out, void *ctx, TrackSurveyCounts *cn) {
    char line[1600], where[PATH_CAP + 400], file[112];
    int i, k;
    for (i = 0; i < g_survey.tex_n; i++) {
        int dup = 0;
        for (k = 0; k < i && !dup; k++) dup = strcasecmp(g_survey.tex[k], g_survey.tex[i]) == 0;
        if (dup) continue;
        cn->maps++;
        if (sv_tex_where(g_survey.tex[i], where, sizeof(where), file, sizeof(file))) {
            /* Found: its kind, read or not (spec_materiaux_textures 12). */
            uint8_t head[128];
            size_t got = 0, full = 0;
            char kind[160] = "";
            int read = mas_search_peek(&g_files, file, head, sizeof(head), &got, &full) && image_describe(file, head, got, full, kind, sizeof(kind));
            if (!read) cn->maps_unread++;
            snprintf(line, sizeof(line), "map %c \"%s\" -> %s%s%s%s", g_survey.tex[i][0], g_survey.tex[i] + 1, where, read ? "" : " (FOUND, NOT READ: ", kind,
                     read ? "" : ")");
        } else {
            cn->maps_missing++;
            snprintf(line, sizeof(line), "map %c \"%s\" -> NOT FOUND", g_survey.tex[i][0], g_survey.tex[i] + 1);
        }
        out(ctx, line);
    }
}

/* The AIW's places. */
static void survey_places(TrackSurveyOut out, void *ctx, const int *sv_of_sinst, int pc[6]) {
    int i, k;
    for (i = 0; i < g_grid_count && i < GRID_SLOTS; i++) {
        if (g_grid_on[i]) sv_place(out, ctx, "grid", i, g_grid[i], g_grid[i][3], sv_of_sinst, pc);
    }
    for (i = 0; i < GRID_SLOTS; i++) {
        if (g_alt[i][0] != 0 || g_alt[i][2] != 0) sv_place(out, ctx, "altgrid", i, g_alt[i], g_alt[i][3], sv_of_sinst, pc);
    }
    for (i = 0; i < g_teleport_count; i++) sv_place(out, ctx, "teleport", i, g_teleport[i], g_teleport[i][3], sv_of_sinst, pc);
    for (i = 0; i < g_pit_count; i++) {
        if (g_pit_valid[i]) sv_place(out, ctx, "pit", i, g_pit[i], g_pit[i][3], sv_of_sinst, pc);
        for (k = 0; k < GARAGE_SPOTS; k++) {
            if (g_garage_valid[i][k]) sv_place(out, ctx, k ? "garage+" : "garage", i, g_garage[i][k], g_garage[i][k][3], sv_of_sinst, pc);
        }
    }
    for (i = 0; i < AUX_PLACES; i++) {
        if (g_aux_given & (1u << i)) sv_place(out, ctx, "aux", i, g_aux[i], g_aux[i][3], sv_of_sinst, pc);
    }
}

void track_survey_write(TrackSurveyOut out, void *ctx, TrackSurveyCounts *cn) {
    static const int k_ses[4] = {1, 5, 6, 7};
    static const char *const k_why[6] = {"scn", "session", "trigger", "unloaded", "far-lod", "other"};
    char line[1600];
    int *sv_of_sinst, *drawn, *anymesh, i, k, s;
    unsigned char *coll, *fail, *lodonly;
    int pc[6] = {0, 0, 0, 0, 0, 0};
    memset(cn, 0, sizeof(*cn));
    sv_of_sinst = malloc((size_t)(g_sinst_n > 0 ? g_sinst_n : 1) * sizeof(int));
    drawn = calloc((size_t)(g_survey.inst_n > 0 ? g_survey.inst_n : 1), sizeof(int));
    anymesh = calloc((size_t)(g_survey.inst_n > 0 ? g_survey.inst_n : 1), sizeof(int));
    coll = calloc((size_t)(g_survey.inst_n > 0 ? g_survey.inst_n : 1), 1);
    fail = calloc((size_t)(g_survey.inst_n > 0 ? g_survey.inst_n : 1), 1);
    lodonly = calloc((size_t)(g_survey.inst_n > 0 ? g_survey.inst_n : 1), 1);
    if (!sv_of_sinst || !drawn || !anymesh || !coll || !fail || !lodonly) {
        out(ctx, "survey: no memory");
        goto done;
    }
    /* The file window. */
    for (i = 0; i < g_survey.win_n; i++) {
        const SvWin *w = &g_survey.win[i];
        char arc[256];
        if (w->ok == 1 && !modfs_archive_of(w->path, arc, sizeof(arc))) str_copy(arc, sizeof(arc), "folder");
        if (w->ok == 2) {
            snprintf(line, sizeof(line), "window %s \"%s\" -> already in the window (%s)", w->mas ? "MASFile" : "SearchPath", w->value, w->path);
        } else {
            snprintf(line, sizeof(line), "window %s \"%s\" -> %s%s%s%s", w->mas ? "MASFile" : "SearchPath", w->value, w->ok ? w->path : "NOT FOUND",
                     w->ok ? " [" : "", w->ok ? (strcmp(arc, "folder") ? arc : "folder") : "", w->ok ? "]" : "");
        }
        out(ctx, line);
        if (!w->ok) cn->windows_missing++;
    }
    for (i = 0; i < g_sinst_n; i++) sv_of_sinst[i] = -1;
    for (i = 0; i < g_survey.inst_n; i++) {
        if (g_survey.inst[i].sinst >= 0 && g_survey.inst[i].sinst < g_sinst_n) sv_of_sinst[g_survey.inst[i].sinst] = i;
    }
    /* What the port made of each instance: its collision (a fixed one, the road or a wall, or a free object) and the
       sessions in which one of its meshes is drawn (day; its children's count for it). */
    for (i = 0; i < g_survey.mesh_n; i++) {
        const SvMesh *m = &g_survey.mesh[i];
        const MeshReq *q;
        unsigned mask[4];
        if (m->req < 0) continue;
        q = &g_reqs[m->req];
        if (m->status != SVS_LOADED) {
            if (!(q->flags & MESH_HIDDEN) && m->status != SVS_EMPTY) fail[m->inst] = 1;
            continue;
        }
        if ((q->flags & MESH_COLL) && !q->moveable && !q->trigger) coll[m->inst] |= 1;
        if (q->obj_type >= 0 && q->inst >= 0 && q->inst < g_sinst_n && g_sinst[q->inst].obj >= 0) coll[m->inst] |= 2;
        if ((q->flags & (MESH_HIDDEN | MESH_SKY)) || q->bounds_only) continue;
        for (s = 0; s < 4; s++) {
            mask[s] = session_mask(k_ses[s]) & ~1024u;
            if (!(q->vis & ~mask[s])) {
                if (q->lod_in > 0.0f) lodonly[m->inst] = 1;
                else drawn[m->inst] |= 1 << s;
            }
            /* At night (bit 512 off, 1024 on): a mesh of the night alone is a session's too. */
            if (!(q->vis & ~(session_mask(k_ses[s]) & ~512u)) && q->lod_in <= 0.0f) drawn[m->inst] |= 16 << s;
        }
        anymesh[m->inst] = 1;
    }
    /* A child's drawing counts for its parents (children come after their parent in the file). */
    for (i = g_survey.inst_n - 1; i >= 0; i--) {
        int p = g_survey.inst[i].parent;
        if (p >= 0 && p < i) {
            drawn[p] |= drawn[i];
            anymesh[p] |= anymesh[i];
        }
    }
    for (i = 0; i < g_survey.inst_n; i++) {
        const SvInst *si = &g_survey.inst[i];
        const SvMesh *m0 = si->mesh0 >= 0 ? &g_survey.mesh[si->mesh0] : 0;
        const float *sph = 0;
        int why = -1, missing = 0;
        for (k = si->mesh0; k >= 0 && k < g_survey.mesh_n && g_survey.mesh[k].inst == i; k++) {
            if (g_survey.mesh[k].status == SVS_LOADED && !sph) sph = g_survey.mesh[k].sph;
        }
        cn->instances++;
        if (coll[i]) cn->coll_insts++;
        if (coll[i]) {
            /* Drawn in a session by day: its letter; by night only (VisGroups 1024): counted as the session's own. */
            for (s = 0; s < 4; s++) missing |= (drawn[i] & (1 << s)) ? 0 : 1 << s;
        }
        if (missing) {
            why = sv_trigger_name(si->name) ? 2 : drawn[i] ? 1 : fail[i] ? 3 : lodonly[i] ? 4 : 0;
            if (why == 0) {
                /* The SCN's own: every mesh of it hidden by its lines (Render, Visible, ShadowObject, the instance's
                   Render=False); else something else. */
                int scn = 1;
                for (k = si->mesh0; k >= 0 && k < g_survey.mesh_n && g_survey.mesh[k].inst == i; k++) {
                    const SvMesh *m = &g_survey.mesh[k];
                    if (!(si->unrendered || (m->bits & (SVM_VISFALSE | SVM_RENDFALSE | SVM_SHADOWOBJ)))) scn = 0;
                }
                why = scn ? 0 : 5;
            }
            for (s = 0; s < 4; s++) cn->nodraw[s] += (missing >> s) & 1;
            cn->nodraw_why[why]++;
        }
        snprintf(line, sizeof(line), "inst %d \"%s\" parent %d vis %u%s%s%s%s%s at (%.1f %.1f %.1f) r %.1f coll %s drawn %c%c%c%c%s%s",
                 i, si->name, si->parent, si->vis, si->skip ? " DROPPED(Track Detail)" : "", si->moveable ? " moveable" : "",
                 si->unrendered ? " render=false" : "", si->obj_type >= 0 ? " object" : "", sv_trigger_name(si->name) ? " trigger" : "",
                 sph ? sph[0] : 0.0f, sph ? sph[1] : 0.0f, sph ? sph[2] : 0.0f, sph ? sph[3] : 0.0f,
                 coll[i] == 2 ? "object" : coll[i] ? "fixed" : "-", drawn[i] & 1 ? 'P' : '-', drawn[i] & 2 ? 'Q' : '-', drawn[i] & 4 ? 'W' : '-',
                 drawn[i] & 8 ? 'R' : '-', missing ? " NODRAW-COLL " : "", missing ? k_why[why] : "");
        out(ctx, line);
        (void)m0;
        survey_mesh_lines(out, ctx, cn, i, si);
    }
    survey_maps(out, ctx, cn);
    survey_places(out, ctx, sv_of_sinst, pc);
    cn->places = pc[0];
    cn->no_ground = pc[1];
    cn->under_ground = pc[2];
    cn->in_walls = pc[3];
    cn->on_objects = pc[4];
    cn->off_path = pc[5];
    cn->path_points = g_wp_count;
    snprintf(line, sizeof(line),
             "counts: instances %d, MeshFile lines %d (files absent %d), read %d, loaded %d, absent %d, not read %d, empty %d; windows missing %d; maps %d, "
             "not found %d, found and not read %d; collision instances %d, drawn by none of their meshes P/Q/W/R %d/%d/%d/%d (scn %d, session %d, trigger %d, unloaded %d, "
             "far-lod %d, other %d); places %d: no ground %d, under the ground %d, in walls %d, on objects %d, off the path %d; path points %d",
             cn->instances, cn->mesh_lines, cn->lines_absent, cn->read, cn->loaded, cn->absent, cn->unread, cn->empty, cn->windows_missing, cn->maps,
             cn->maps_missing, cn->maps_unread, cn->coll_insts, cn->nodraw[0], cn->nodraw[1], cn->nodraw[2], cn->nodraw[3], cn->nodraw_why[0], cn->nodraw_why[1],
             cn->nodraw_why[2], cn->nodraw_why[3], cn->nodraw_why[4], cn->nodraw_why[5], cn->places, cn->no_ground, cn->under_ground,
             cn->in_walls, cn->on_objects, cn->off_path, cn->path_points);
    out(ctx, line);
done:
    free(sv_of_sinst);
    free(drawn);
    free(anymesh);
    free(coll);
    free(fail);
    free(lodonly);
}
