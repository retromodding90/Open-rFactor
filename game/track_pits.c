/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The pits' people and objects (spec_stands 8): the pit crew and the lane workers, the grid hostesses, the pit
   exit's objects, the pits' doors, tents and boxes, and the actors' liveries. */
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

/* The game's pit crew and lane worker (pitcrew.cpp, spec_stands 8.2 to 8.4): STARTBOX.GMT (the crew, from Pitcrew
   Detail 2) and TRACKWORKERLEFT / TRACKWORKERRIGHT.GMT (from 1), read from PitsDir's PITS.MAS (the game opens PitsDir
   as a folder of the search, TEAM.MAS and PITS.MAS; the scene's archives are shut by then: commonmaps.mas's own
   STARTBOX.GMT is not the one). Their maps are looked for in the scene's window with PitsDir and PITS.MAS behind it.
   Each is an instance drawn with the pose the race gives it (track_actor_pose), out of every collision. */
void actors_load(void) {
    static const char *const meshes[3] = {"STARTBOX.GMT", "TRACKWORKERLEFT.GMT", "TRACKWORKERRIGHT.GMT"};
    char pits[PATH_CAP], mas[PATH_CAP + 16], line[PATH_CAP + 96];
    int detail = settings_pitcrew_detail(), k;
    MasSearch s;
    memset(g_actor, 0, sizeof(g_actor));
    if (detail < 1 || !g_dyn) return;
    rfm_config_value(g_files.dirs[0].path, "PitsDir", "GameData\\Scripts\\", pits, sizeof(pits));
    snprintf(mas, sizeof(mas), "%sPITS.MAS", pits);
    mas_search_init(&s, g_files.dirs[0].path, g_files.dirs[0].path);
    mas_search_path(&s, pits);
    mas_search_mas(&s, "TEAM.MAS");
    mas_search_mas(&s, mas);
    mas_search_path(&g_files, pits);
    mas_search_mas(&g_files, mas);
    for (k = detail >= 2 ? 0 : 1; k < 3; k++) {
        uint8_t *data = 0;
        size_t size = 0;
        GmtMesh *mesh;
        MeshReq req;
        int d;
        if (!mas_search_read(&s, meshes[k], &data, &size) || !data) {
            snprintf(line, sizeof(line), "pitcrew: %s not found in %s", meshes[k], mas);
            glview_log(line);
            continue;
        }
        mesh = calloc(1, sizeof(GmtMesh));
        d = mesh ? dyn_new() : -1;
        if (d < 0 || !gmt_parse_full_owned(data, size, mesh)) {
            if (d >= 0) g_dyn_count--;
            free(data);
            free(mesh);
            continue;
        }
        free(data);
        memset(&req, 0, sizeof(req));
        str_copy(req.file, sizeof(req.file), meshes[k]);
        str_copy(req.name, sizeof(req.name), k == 0 ? "PITCREWNORMAL" : k == 1 ? "PitDirLeft" : "PitDirRight");
        req.obj_type = -1;
        req.dyn = d;
        req.moveable = 1;
        req.inst = -1;
        req.reflect = -1;
        req.sky_rec = -1;
        req.sky_own = req.sky_under = -1;
        req.lod_in = mesh->lod_in;
        req.lod_out = mesh->lod_out;
        g_dyn[d].actor = 1;
        {
            /* Its materials, a generic one (the game's table, wcpitbody...) marked: the game loads the crew and the
               lane worker inside the player's car's load, so such a material wears that car's livery map of its slot
               (spec_modeles_voiture 6.7; set once the car is loaded, track_set_actor_livery). */
            char mats[400];
            int m, gen = 0;
            size_t len = 0;
            mats[0] = 0;
            for (m = 0; m < mesh->material_count && len + 2 < sizeof(mats); m++) {
                int slot = spin_generic_slot(mesh->materials[m].name), test = 0;
                if (slot < 0 && g_test_lv_slot >= 0 && strcasecmp(mesh->materials[m].name, g_test_lv_mat) == 0) {
                    slot = g_test_lv_slot;
                    test = 1;
                }
                snprintf(mats + len, sizeof(mats) - len, "%s%s%s", m ? ", " : "", mesh->materials[m].name,
                         test ? " (taken as generic by the test word actorlivery)" : slot >= 0 ? " (generic)" : "");
                len = strlen(mats);
                gen += slot >= 0;
            }
            snprintf(line, sizeof(line), "pitcrew: %s's materials: %s; %d of the car's livery (generic)", meshes[k], mats, gen);
            glview_log(line);
        }
        g_actor_livery = 1;
        adopt(mesh, &req, 0);
        g_actor_livery = 0;
        gmt_free(mesh);
        free(mesh);
        g_actor[k] = d + 1;
        snprintf(line, sizeof(line), "pitcrew: %s from %s (Pitcrew Detail %d), drawn within %.0f m", meshes[k], mas, detail,
                 g_dyn[d].lod ? sqrtf(g_dyn[d].lod_out2) : -1.0f);
        glview_log(line);
    }
    mas_search_free(&s);
}

/* The grid hostesses' models (spec_mods_seuls 8): the game opens <track>.MAS and <track>MAP.MAS, then VehiclesDir's
   CDB.MAS ("Could not load CDB.MAS": nothing) and CMAPS.MAS ("Could not load CMAPS.MAS": nothing), and loads GRIDGIRLA,
   B or C.GMT for each car and GGIRLSIGN.GMT for its sign at each race with a grid walkthrough or reconnaissance laps.
   The port reads the four models once with the track (the same files), each a Dyn drawn at the poses the race gives
   (track_grid_girls); their maps are looked for in the scene's window, CDB.MAS and CMAPS.MAS behind it (kept open with
   it, as PITS.MAS for the crew). */
void girls_load(const char *gdb_path) {
    static const char *const files[4] = {"GRIDGIRLA.GMT", "GRIDGIRLB.GMT", "GRIDGIRLC.GMT", "GGIRLSIGN.GMT"};
    char vdir[PATH_CAP], rel[PATH_CAP + 16], base[PATH_CAP], line[PATH_CAP + 96], *dot;
    int k, cdb, cmaps;
    memset(g_girl, 0, sizeof(g_girl));
    memset(g_sign_tex, 0, sizeof(g_sign_tex));
    g_girl_mas_n = 0;
    if (!g_dyn || !gdb_path) return;
    str_copy(base, sizeof(base), gdb_path);
    dot = strrchr(base, '.');
    if (dot && dot > base) *dot = 0;
    parent_of(gdb_path, g_girl_dir, sizeof(g_girl_dir));
    snprintf(g_girl_mas[g_girl_mas_n++], PATH_CAP, "%s.MAS", base);
    snprintf(g_girl_mas[g_girl_mas_n++], PATH_CAP, "%sMAP.MAS", base);
    rfm_config_value(g_files.dirs[0].path, "VehiclesDir", "GameData\\Vehicles\\", vdir, sizeof(vdir));
    snprintf(rel, sizeof(rel), "%sCDB.MAS", vdir);
    cdb = mas_search_mas(&g_files, rel);
    if (!cdb) {
        glview_log("gridgirls: Could not load CDB.MAS");
        return;
    }
    str_copy(g_girl_mas[g_girl_mas_n++], PATH_CAP, g_files.mas[g_files.mas_count - 1].path);
    snprintf(rel, sizeof(rel), "%sCMAPS.MAS", vdir);
    cmaps = mas_search_mas(&g_files, rel);
    if (!cmaps) {
        glview_log("gridgirls: Could not load CMAPS.MAS");
        return;
    }
    str_copy(g_girl_mas[g_girl_mas_n++], PATH_CAP, g_files.mas[g_files.mas_count - 1].path);
    for (k = 0; k < 4; k++) {
        uint8_t *data = 0;
        size_t size = 0;
        GmtMesh *mesh;
        MeshReq req;
        int d, i, j;
        if (!mas_search_read(&g_files, files[k], &data, &size) || !data) {
            snprintf(line, sizeof(line), "gridgirls: CUBE error loading pitcrew mesh %s: not found", files[k]);
            glview_log(line);
            free(data);
            continue;
        }
        mesh = calloc(1, sizeof(GmtMesh));
        d = mesh ? dyn_new() : -1;
        if (d < 0 || !gmt_parse_full_owned(data, size, mesh)) {
            if (d >= 0) g_dyn_count--;
            free(data);
            free(mesh);
            continue;
        }
        free(data);
        g_girl_low[k] = 1e30f;
        for (i = 0; i < mesh->prim_count; i++) {
            for (j = 0; j < mesh->prims[i].vcount; j++) {
                float y = mesh->prims[i].verts[(size_t)j * 8 + 1];
                if (y < g_girl_low[k]) g_girl_low[k] = y;
            }
        }
        if (!(g_girl_low[k] < 1e29f)) g_girl_low[k] = 0;
        memset(&req, 0, sizeof(req));
        str_copy(req.file, sizeof(req.file), files[k]);
        str_copy(req.name, sizeof(req.name), k < 3 ? "GridModel00" : "GridSign00");
        req.obj_type = -1;
        req.dyn = d;
        req.moveable = 1;
        req.inst = -1;
        req.reflect = -1;
        req.sky_rec = -1;
        req.sky_own = req.sky_under = -1;
        req.lod_in = mesh->lod_in;
        req.lod_out = mesh->lod_out;
        g_dyn[d].actor = 1;
        g_sign_loading = k == 3;
        adopt(mesh, &req, 0);
        g_sign_loading = 0;
        gmt_free(mesh);
        free(mesh);
        g_girl[k] = d + 1;
        snprintf(line, sizeof(line), "gridgirls: %s (lowest point %.3f m)", files[k], g_girl_low[k]);
        glview_log(line);
    }
}

int track_grid_girls_ready(void) {
    return g_girl[0] || g_girl[1] || g_girl[2] || g_girl[3];
}

float track_grid_girl_low(int model) {
    return model >= 0 && model < 4 ? g_girl_low[model] : 0;
}

/* The poses of one model (rows then place, 12 floats each); n 0 takes it away. */
void track_grid_girls_pose(int model, const float (*poses)[12], int n) {
    Dyn *d;
    if (model < 0 || model > 3 || !g_girl[model]) return;
    d = &g_dyn[g_girl[model] - 1];
    if (n > d->pose_cap) {
        float(*z)[12] = realloc(d->poses, (size_t)n * sizeof(*z));
        if (!z) return;
        d->poses = z;
        d->pose_cap = n;
    }
    if (!d->poses) {
        d->poses = calloc(1, sizeof(*d->poses));
        if (!d->poses) return;
        d->pose_cap = 1;
    }
    if (n > 0) memcpy(d->poses, poses, (size_t)n * sizeof(*poses));
    d->pose_n = n;
}

/* The game's lookup on the signs' global materials: the first of the names found (the track's archives, CDB.MAS,
   CMAPS.MAS, then a loose file of the track's folder) becomes the map of every WCNUMBER (which 0) or WCFLAG (1) batch
   of the sign; none found: the message of the game and the map kept. */
int track_grid_sign_map(int which, const char *const *names, int n) {
    int c, k, i;
    char line[300];
    if (which < 0 || which > 1 || !g_girl[3]) return 0;
    for (c = 0; c < n; c++) {
        uint8_t *data = 0;
        size_t size = 0;
        char path[PATH_CAP];
        if (!names[c] || !names[c][0]) continue;
        for (k = 0; k < g_girl_mas_n && !data; k++) {
            MasIndex idx;
            if (mas_index_open(&idx, g_girl_mas[k])) {
                if (!mas_index_extract(&idx, names[c], &data, &size)) data = 0;
                mas_index_free(&idx);
            }
        }
        if (!data && find_ci(g_girl_dir, names[c], path, sizeof(path))) {
            if (!read_file(path, &data, &size)) data = 0;
        }
        if (data) {
            unsigned tex = glview_upload_encoded(names[c], data, size, 1).tex;
            free(data);
            if (!tex) continue;
            if (g_sign_tex[which]) glview_free_tex(g_sign_tex[which]);
            g_sign_tex[which] = tex;
            for (i = 0; i < g_batch_count; i++) {
                if (g_batches[i].gsign == which + 1) g_batches[i].tex = tex;
            }
            return 1;
        }
    }
    snprintf(line, sizeof(line), "gridgirls: Unable to adjust texture for material: %s, tex0=%s, tex1=%s, tex2=%s", which ? "WCFLAG" : "WCNUMBER",
             n > 0 && names[0] ? names[0] : "", n > 1 && names[1] ? names[1] : "", n > 2 && names[2] ? names[2] : "");
    glview_log(line);
    return 0;
}

int track_pit_exit_objects(float out[2][3]) {
    int n = 0, k;
    for (k = 0; k < 2; k++) {
        if (g_exit_have & (1 << k)) memcpy(out[n++], g_exit_obj[k], 3 * sizeof(float));
    }
    return n;
}

void track_actor_prof_line(char *out, size_t cap, int frames) {
    float f = frames > 0 ? 1.0f / (float)frames : 0.0f;
    size_t n;
    n = (size_t)snprintf(out, cap, "prof pitcrew: %d of 3 loaded (crew %d), %.2f instances %.1f draws %.0f tris, %.3f ms per frame",
                         (g_actor[0] > 0) + (g_actor[1] > 0) + (g_actor[2] > 0), g_actor[0] > 0, (float)g_actor_shown * f, (float)g_actor_draws * f,
                         (float)g_actor_tris * f, (float)g_actor_us / 1000.0f * f);
    g_actor_shown = g_actor_draws = g_actor_tris = 0;
    g_actor_us = 0;
    /* the port's animated crew (crew.h) */
    if (n < cap) crew_prof_tail(out + n, cap - n, frames);
}
int track_actor(int which) {
    return which >= 0 && which < 3 && g_actor[which] > 0;
}

void track_actor_pose(int which, int shown, const float pos[3], const float rot[9]) {
    Dyn *d;
    if (!track_actor(which)) return;
    d = &g_dyn[g_actor[which] - 1];
    d->shown = shown;
    if (pos) memcpy(d->apos, pos, sizeof(d->apos));
    if (rot) memcpy(d->arot, rot, sizeof(d->arot));
}

int slot_of(float (*slots)[4], int count, int index, float pos[3], float *yaw) {
    if (index < 0 || index >= count) {
        return 0;
    }
    memcpy(pos, slots[index], 3 * sizeof(float));
    *yaw = slots[index][3];
    return 1;
}

int track_pit(int team, float pos[3], float *yaw) {
    return slot_of(g_pit, g_pit_count, team, pos, yaw);
}

void track_occupy_pits(const int *teams, int count) {
    int p, i;
    for (p = 0; p < PIT_OBJ_PITS; p++) {
        int taken = 0;
        for (i = 0; i < count; i++) {
            if (teams && teams[i] == p) taken = 1;
        }
        g_pit_on[1 + PIT_DOOR * PIT_OBJ_PITS + p] = (unsigned char)!taken;
        g_pit_on[1 + PIT_TENT * PIT_OBJ_PITS + p] = (unsigned char)taken;
        g_pit_on[1 + PIT_BOX * PIT_OBJ_PITS + p] = (unsigned char)taken;
    }
}

void track_occupy_pit(int team) {
    int one = team;
    track_occupy_pits(team >= 0 ? &one : 0, team >= 0 ? 1 : 0);
}

void track_open_pit(int team) {
    if (team < 0 || team >= PIT_OBJ_PITS) return;
    g_pit_on[1 + PIT_DOOR * PIT_OBJ_PITS + team] = 0;
    g_pit_on[1 + PIT_TENT * PIT_OBJ_PITS + team] = 1;
    g_pit_on[1 + PIT_BOX * PIT_OBJ_PITS + team] = 1;
}

int track_pitbox_any(void) {
    int p;
    for (p = 0; p < PIT_OBJ_PITS; p++) {
        if (g_box_inst[p] && g_box_mat[p]) return 1;
    }
    return 0;
}

int track_pitbox_ready(int pit) {
    return pit >= 0 && pit < PIT_OBJ_PITS && g_box_inst[pit] && g_box_mat[pit];
}

int track_set_pitbox(int pit, unsigned tex) {
    int i, n = 0;
    if (!tex || !track_pitbox_ready(pit)) return 0;
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].pitbox == pit + 1) {
            g_batches[i].tex = tex;
            n++;
        }
    }
    return n;
}

void track_test_actor_livery(const char *material, const char *slot) {
    char name[32];
    g_test_lv_slot = -1;
    g_test_lv_mat[0] = 0;
    if (!material || !material[0] || !slot || !slot[0]) return;
    snprintf(name, sizeof(name), "wc%s", slot);
    g_test_lv_slot = spin_generic_slot(slot) >= 0 ? spin_generic_slot(slot) : spin_generic_slot(name);
    str_copy(g_test_lv_mat, sizeof(g_test_lv_mat), material);
}

unsigned track_actor_liveries(void) {
    unsigned mask = 0;
    int i;
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].livery) mask |= 1u << (g_batches[i].livery - 1);
    }
    return mask;
}

int track_set_actor_livery(int slot, unsigned tex) {
    int i, n = 0;
    if (!tex || slot < 0) return 0;
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].livery == slot + 1) {
            g_batches[i].tex = tex;
            n++;
        }
    }
    return n;
}
