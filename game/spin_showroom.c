/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The showroom: its folders and scene (the pack's, the series', the game's), its load, and its drawing (the car's
   tilt and turn, the room's shadow and sky, the passes). */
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

static void room_car_offset(float off[3]);

int parse_floats(const char *line, const char *key, float *out, int n) {
    const char *p = strstr(line, key);
    int i;
    if (!p) {
        return 0;
    }
    p = strchr(p, '(');
    if (!p) {
        return 0;
    }
    p++;
    for (i = 0; i < n; i++) {
        char *end;
        out[i] = strtof(p, &end);
        if (end == p) {
            return 0;
        }
        p = end;
        while (*p == ' ' || *p == ',' || *p == '\t') {
            p++;
        }
    }
    return 1;
}

void default_view(void) {
    g_view.fov_y = 52.5f;
    g_view.near_plane = 0.05f;
    g_view.far_plane = 150.0f;
    g_view.ambient[0] = 60.0f / 255.0f;
    g_view.ambient[1] = 60.0f / 255.0f;
    g_view.ambient[2] = 70.0f / 255.0f;
    g_view.light_dir[0] = 0.586f;
    g_view.light_dir[1] = -0.586f;
    g_view.light_dir[2] = 0.586f;
    g_view.light_color[0] = g_view.light_color[1] = g_view.light_color[2] = 1.0f;
}

/* The game folder is the nearest ancestor of the VEH holding Config.ini. */
void find_root(void) {
    char dir[PATH_CAP];
    char probe[PATH_CAP];
    int i;
    g_root[0] = 0;
    /* The game's folder the port runs on, when the car is below it: a folder above it may hold another installation's
       Config.ini (a test folder made of junctions inside an installation), which the walk below would take. */
    for (i = 0; plat_game_root(i); i++) {
        const char *gr = plat_game_root(i);
        size_t n = strlen(gr), k;
        while (n > 1 && (gr[n - 1] == '/' || gr[n - 1] == '\\')) n--;
        for (k = 0; k < n && g_veh_dir[k]; k++) {
            char a = g_veh_dir[k] == '\\' ? '/' : (char)tolower((unsigned char)g_veh_dir[k]);
            char b = gr[k] == '\\' ? '/' : (char)tolower((unsigned char)gr[k]);
            if (a != b) break;
        }
        if (n > 0 && k == n && (g_veh_dir[n] == '/' || g_veh_dir[n] == '\\')) {
            snprintf(g_root, sizeof(g_root), "%.*s", (int)n, gr);
            return;
        }
    }
    str_copy(dir, sizeof(dir), g_veh_dir);
    for (i = 0; i < 10 && dir[0]; i++) {
        if (find_ci(dir, "Config.ini", probe, sizeof(probe))) {
            str_copy(g_root, sizeof(g_root), dir);
            return;
        }
        parent_of(dir, dir, sizeof(dir));
    }
    /* A copy without Config.ini (ux0:data/rfvita need not hold it): the folder holding GameData. */
    str_copy(dir, sizeof(dir), g_veh_dir);
    for (i = 0; i < 10 && dir[0]; i++) {
        if (find_ci(dir, "GameData", probe, sizeof(probe))) {
            str_copy(g_root, sizeof(g_root), dir);
            return;
        }
        parent_of(dir, dir, sizeof(dir));
    }
}

/* VehiclesDir as the game picks it: the .rfm override when one is set, else Config.ini, root-relative with a
   trailing backslash. */
void vehicles_dir(char *out, size_t cap) {
    char path[PATH_CAP];
    uint8_t *text = 0;
    size_t size = 0;
    str_copy(out, cap, "GAMEDATA\\VEHICLES\\");
    if (g_vehicles_override[0]) {
        str_copy(out, cap, g_vehicles_override);
    } else if (g_root[0] && find_ci(g_root, "Config.ini", path, sizeof(path)) && read_file(path, &text, &size)) {
        const char *cursor = (char *)text;
        while (*cursor) {
            char line[256];
            char value[96];
            cursor = next_line(cursor, line, sizeof(line));
            if (!comment_line(line) && line_key(line, "VehiclesDir", value, sizeof(value)) && value[0]) {
                str_copy(out, cap, value);
                break;
            }
        }
        free(text);
    }
    if (out[0] && out[strlen(out) - 1] != '\\' && out[strlen(out) - 1] != '/' && strlen(out) + 1 < cap) {
        strcat(out, "\\");
    }
}

/* A folder as a GEN's token gives it, relative to the game folder, backslashed, with a trailing backslash (<TEAMDIR>:
   the VEH's folder). */
void dir_token(const char *dir, char *out, size_t cap) {
    size_t root = strlen(g_root);
    const char *rel = dir;
    size_t n = 0;
    if (root && strncasecmp(dir, g_root, root) == 0) {
        rel += root;
    }
    while (*rel == '/' || *rel == '\\') {
        rel++;
    }
    for (; *rel && n + 2 < cap; rel++) {
        out[n++] = *rel == '/' ? '\\' : *rel;
    }
    if (n && out[n - 1] != '\\') {
        out[n++] = '\\';
    }
    out[n] = 0;
}

void spin_set_vehicles_dir(const char *rel) {
    str_copy(g_vehicles_override, sizeof(g_vehicles_override), rel ? rel : "");
}

int has_text_ci(const char *text, const char *needle) {
    size_t n = strlen(needle);
    for (; *text; text++) {
        if (strncasecmp(text, needle, n) == 0) {
            return 1;
        }
    }
    return 0;
}

/* The showroom picked (port choice ~Showroom: a profile's rfvita_options.ini first, else the machine's, plat_showroom;
   docs/MODS.md, "Showrooms"; PORTING "The showroom picked (port choice)"): the Vview.scn of a pack of the game's
   Mods/Showrooms (modfs.h modfs_showroom) staged in place of <VehiclesDir>vview.scn whatever the series, its folder the
   showroom's base (its SearchPath=.). "" (the default), or a pack not found or not read: 0, the series' own, the
   game's; the log says it once for each name and outcome. */
int pack_scene(char *vdir, size_t cap, uint8_t **text, size_t *size) {
    static char said[320];
    const char *name = settings_string("~Showroom", plat_showroom());
    char scn[PATH_CAP], line[PATH_CAP + 320], key[320];
    int ok = 0;
    vdir[0] = 0;
    *text = 0;
    if (!name || !name[0]) {
        said[0] = 0;
        return 0;
    }
    if (!modfs_showroom(name, vdir, cap)) {
        snprintf(line, sizeof(line),
                 "showroom: ~Showroom \"%s\": no showroom of that name in Mods/Showrooms (the start's \"mods:\" lines say what was "
                 "read there): each series' own showroom",
                 name);
    } else if (!find_ci(vdir, "vview.scn", scn, sizeof(scn)) || !read_file(scn, text, size)) {
        snprintf(line, sizeof(line), "showroom: ~Showroom \"%s\": its Vview.scn could not be read in %s: each series' own showroom", name, vdir);
        free(*text);
        *text = 0;
    } else {
        ok = 1;
        snprintf(line, sizeof(line),
                 "showroom: ~Showroom \"%s\": %s staged in place of each series' vview.scn; its folder, then the series' window as the "
                 "game's (its SearchPath and MASFile lines), serve the showroom and the car; the MAS it names and does not hold come "
                 "after the car's own lines",
                 name, scn);
    }
    snprintf(key, sizeof(key), "%.300s|%d", name, ok);
    if (strcmp(key, said) != 0) {
        glview_log(line);
        str_copy(said, sizeof(said), key);
    }
    if (!ok) vdir[0] = 0;
    return ok;
}

/* <VehiclesDir>vview.scn, the series' showroom scene, and its folder. */
int series_scene(char *vdir, size_t cap, uint8_t **text, size_t *size) {
    char vrel[96];
    char scn[PATH_CAP];
    vehicles_dir(vrel, sizeof(vrel));
    vdir[0] = 0;
    *text = 0;
    if (g_root[0] && resolve_from(g_root, vrel, vdir, cap) && find_ci(vdir, "vview.scn", scn, sizeof(scn))) {
        return read_file(scn, text, size);
    }
    if (walk_find(g_veh_dir, "Vview.scn", scn, sizeof(scn))) {
        parent_of(scn, vdir, cap);
        return read_file(scn, text, size);
    }
    return 0;
}

/* The showroom scene staged in front of the car: the pack picked (pack_scene), else the series' (the game's). */
static int showroom_scene(char *vdir, size_t cap, uint8_t **text, size_t *size) {
    return pack_scene(vdir, cap, text, size) || series_scene(vdir, cap, text, size);
}

/* The game always stages <VehiclesDir>vview.scn in front of the car's spinner GEN, in one scene file: its SearchPath=.
   (VehiclesDir, the showroom's base folder) and MASFile=Showroom.MAS come first in the window, and every MAS of the
   scene and the car serves every mesh (load_vehicle builds that window). The car is SLOT000. */
/* The career overlay an instance name stands for (sought without case, M: the game asks for them in capitals, the
   scene writes them in small letters). */
static int overlay_of(const char *instance) {
    if (strcasecmp(instance, "purchased") == 0) return SHOWROOM_PURCHASED;
    if (strcasecmp(instance, "locked") == 0) return SHOWROOM_LOCKED;
    if (strcasecmp(instance, "not_purchased") == 0) return SHOWROOM_NOT_PURCHASED;
    return 0;
}

static int g_showroom_state = SHOWROOM_PURCHASED;

void spin_set_showroom_state(int state) {
    g_showroom_state = state;
}

void load_showroom(void) {
    char vdir[PATH_CAP];
    /* Its MeshFile lines (a list that grows: the game reads the scene line by line). */
    struct ShowMesh {
        char file[64];
        int overlay, reflect, recv, mobile;
    } *meshes = 0;
    int mesh_cap = 0;
    char instance[64] = "";
    /* Moveable=True of each open instance block: a receiving mesh of a Moveable instance is in the scene's moving list
       (spec_ombres 1.3; every installed showroom's floor). */
    int moveable[16] = {0}, depth = 0;
    static GmtMesh mesh;
    uint8_t *text = 0;
    size_t size = 0;
    int mesh_count = 0;
    int in_light = 0, views = 0;
    int i;
    if (!showroom_scene(vdir, sizeof(vdir), &text, &size)) {
        return;
    }
    {
        const char *cursor = (char *)text;
        while (*cursor) {
            char raw[256];
            char line[256];
            float v[3];
            cursor = next_line(cursor, raw, sizeof(raw));
            if (!normalize_line(raw, line, sizeof(line))) {
                continue;
            }
            if (strstr(line, "LIGHT=")) {
                in_light = 1;
            } else if (strstr(line, "INSTANCE=") || strstr(line, "VIEW=")) {
                in_light = 0;
                if (strstr(line, "INSTANCE=")) grab_token(line, "INSTANCE=", instance, sizeof(instance));
                if (strncmp(line, "VIEW=", 5) == 0) views++;
            }
            if (strstr(line, "MASFILE=") || strncmp(line, "SEARCHPATH=", 11) == 0) {
                continue;
            }
            {
                const char *c;
                for (c = line; *c; c++) {
                    if (*c == '{' && depth < 15) moveable[++depth] = 0;
                    else if (*c == '}' && depth > 0) depth--;
                }
                if (strstr(line, "MOVEABLE=TRUE") && !strstr(line, "MESHFILE=")) moveable[depth] = 1;
            }
            /* The camera takes the scene's first view (SPINNERVIEW only without one). */
            if (views == 1 && parse_floats(line, "FOV=", v, 2)) {
                g_view.fov_y = v[1];
            }
            if (views == 1 && parse_floats(line, "CLIPPLANES=", v, 2)) {
                g_view.near_plane = v[0];
                g_view.far_plane = v[1];
            }
            if (parse_floats(line, "AMBIENTCOLOR=", v, 3)) {
                for (i = 0; i < 3; i++) g_view.ambient[i] = v[i] / 255.0f;
                continue;
            }
            if (in_light) {
                if (parse_floats(line, "DIR=", v, 3)) {
                    for (i = 0; i < 3; i++) g_view.light_dir[i] = v[i];
                }
                if (parse_floats(line, "COLOR=", v, 3)) {
                    for (i = 0; i < 3; i++) g_view.light_color[i] = v[i] / 255.0f;
                }
            }
            if (strstr(line, "MESHFILE=") && LIST_ROOM(meshes, mesh_cap, mesh_count + 1)) {
                grab_token(line, "MESHFILE=", meshes[mesh_count].file, sizeof(meshes[0].file));
                /* purchased / locked / not_purchased are the career overlays: all three are kept, the car's state
                   picks the one drawn (spin_set_showroom_state). */
                meshes[mesh_count].overlay = overlay_of(instance);
                meshes[mesh_count].recv = strstr(line, "SHADOWRECEIVER=TRUE") != 0;
                meshes[mesh_count].mobile = depth > 0 && moveable[depth];
                meshes[mesh_count].reflect = strstr(line, "REFLECT=TRUE") != 0;
                if (meshes[mesh_count].file[0]) {
                    mesh_count++;
                }
            }
        }
    }
    free(text);
    for (i = 0; i < mesh_count; i++) {
        uint8_t *owned = 0;
        size_t owned_size = 0;
        int first = g_part_count;
        int p;
        if (!pull_named(meshes[i].file, &owned, &owned_size)) {
            continue;
        }
        if (gmt_parse(owned, owned_size, &mesh)) {
            matreg_mesh(&mesh, &g_m->matreg);
            adopt_mesh(&mesh, -1, LIGHT_NONE, 0.0f, 1.0e6f);
        }
        gmt_free(&mesh);
        free(owned);
        for (p = first; p < g_part_count; p++) {
            g_parts[p].scene = 1;
            g_parts[p].overlay = meshes[i].overlay;
            g_parts[p].recv = (uint8_t)meshes[i].recv;
            g_parts[p].recv_mobile = (uint8_t)meshes[i].mobile;
            g_parts[p].reflect = (uint8_t)meshes[i].reflect;
        }
    }
    free(meshes);
}

/* Showroom meshes live in turntable space; the car sits on the floor at the turntable centre. */
/* last: 0 every part of the pass, 1 those before the last bucket (7), 2 those of the last bucket. */
/* spec_objets_etat 5: in the showroom, each tyre instance (LFTIRE, RFTIRE, LRTIRE, RRTIRE, or that name with _n) is
   turned about the car's length through its centre: +0.041 rad the left front, -0.041 the right front, +0.016 and
   -0.016 the rears, the game's own angles (their sense M: the tops lean in). 0 for any other part. */
static int showroom_tilt(const SpinPart *part, float mv[16]) {
    static const char *const k_tyre[4] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE"};
    static const float k_tilt[4] = {0.041f, -0.041f, 0.016f, -0.016f};
    int c = part->corner - 1;
    const char *name, *p;
    const float *g;
    if (g_variant != VARIANT_SPINNER || c < 0 || c > 3 || part->instance < 0 || !g_wheel_found[c]) return 0;
    name = g_inst[part->instance].name;
    if (strncasecmp(name, k_tyre[c], 6) != 0) return 0;
    p = name + 6;
    if (*p == '_' && p[1]) {
        for (p++; *p >= '0' && *p <= '9'; p++) {
        }
    }
    if (*p) return 0;
    g = g_m->wheel_centre[c];
    gfx_mat_translate(mv, g[0], g[1], g[2]);
    gfx_mat_rotate(mv, k_tilt[c] * 57.2957795f, 0.0f, 0.0f, 1.0f);
    gfx_mat_translate(mv, -g[0], -g[1], -g[2]);
    return 1;
}

/* The menu themes' car (spin_car_view): while set, the showroom scene's own objects (its floor, its panels, its sphere:
   the parts of Vview.scn) are left out, the car alone drawn. */
static int g_car_only;

/* sky: 1 the parts of the sky's buckets alone (a material with 0x100, spec_ciel 2.3), 0 every other part. */
static void draw_pass(int opaque, int sky, DrawCache *dc, float lod_d2, int last) {
    int i;
    for (i = 0; i < g_part_count; i++) {
        SpinPart *part = &g_parts[i];
        if (part_rmat(part)->sky != sky || part_opaque(part) != opaque || (!opaque && !part->tex) || part_hidden(part)) {
            continue;
        }
        if (g_car_only && (part->scene || part->overlay)) {
            continue;
        }
        if (last && (part_rmat(part)->bucket == 7) != (last == 2)) {
            continue;
        }
        if (part->overlay && part->overlay != g_showroom_state) {
            continue;
        }
        if (!part->scene && (lod_d2 < part->lod_in * part->lod_in || lod_d2 >= part->lod_out * part->lod_out)) {
            continue;
        }
        if (!opaque) {
            cache_blend(dc, part->src_blend, part->dst_blend);
            /* Bucket 4 (0x40000) writes the depth, the later ones do not (spec_materiaux_textures 7). */
            gfx_depth_write(part->mat >= 0 && part_rmat(part)->bucket == 4);
        }
        if (!part->scene) {
            /* Showroom meshes on the turntable: the car's centre over its middle, on the floor. */
            float off[3];
            memcpy(g_part_mv, g_room_mv, sizeof(g_part_mv));
            room_car_offset(off);
            gfx_mat_translate(g_part_mv, off[0], off[1], off[2]);
            showroom_tilt(part, g_part_mv);
            lay_mv(g_part_mv, g_part_mv, part);
            g_cur_mv = g_part_mv;
        }
        if (g_reflect_on && part->reflect) {
            /* Its copy under the showroom's floor first (spec_scene_reflets 5.2), seen through the blended floor. */
            float mv[16];
            const float *was = g_cur_mv;
            gfx_mat_mul(mv, g_reflect_eye, was);
            g_cur_mv = mv;
            gfx_front_flip(1);
            draw_part_tex(part, part->tex, 1.0f, dc, 0, 0);
            gfx_front_flip(0);
            g_cur_mv = was;
        }
        draw_part_tex(part, part->tex, 1.0f, dc, 0, 0);
        g_cur_mv = g_room_mv;
    }
}

/* The showroom's shadow (spec_ombres 2.4): the car's casters seen from the scene's light, in the turntable's space (the
   car's parts sit at their own coordinates plus `off`; the light keeps its direction in the room while the table
   turns). The casters: the casting parts of the instance that holds the shadow and of its children that draw_pass
   draws now. 1 when the map is made. */
static int room_shadow_map(float lod_d2) {
    const SpinModelShadow *sh = &g_m->shadow;
    float a = -(g_yaw + 180.0f) * 0.017453293f, s = sinf(a), c = cosf(a);
    float off[3], dir[3], centre[3], mv[16];
    const float *l = g_view.light_dir;
    int i;
    if (g_variant != VARIANT_SPINNER || !sh->valid) return 0;
    room_car_offset(off);
    /* The room's light in the turntable's space: the table is turned by yaw + 180 degrees about the vertical. */
    dir[0] = l[0] * c + l[2] * s;
    dir[1] = l[1];
    dir[2] = -l[0] * s + l[2] * c;
    for (i = 0; i < 3; i++) centre[i] = sh->c[i] + off[i];
    if (!shadows_room_begin(&sh->spec, centre, sh->r, dir)) return 0;
    memcpy(mv, shadows_light_view(), sizeof(mv));
    gfx_mat_translate(mv, off[0], off[1], off[2]);
    gfx_basic_arrays_off(GFX_ARR_NRM | GFX_ARR_UV | GFX_ARR_COL);
    gfx_basic_arrays_on(GFX_ARR_POS);
    gfx_basic_modelview(mv);
    for (i = 0; i < g_m->shobj_count; i++) {
        const SpinShadowMesh *s = &g_m->shobj[i];
        if (s->instance != sh->inst && !(s->instance >= 0 && g_inst[s->instance].parent == sh->inst)) continue;
        if (lod_d2 < s->lod_in * s->lod_in || lod_d2 >= s->lod_out * s->lod_out) continue;
        gfx_bind_vertices(s->vbo);
        gfx_basic_pointers(12, 0, 3, -1, -1);
        gfx_bind_indices(s->ibo);
        gfx_draw_indexed(0, s->icount);
    }
    for (i = 0; i < g_part_count; i++) {
        const SpinPart *part = &g_parts[i];
        if (!part->cast || part->scene || !part->vbo || part->instance < 0 || part_hidden(part)) continue;
        if (part->instance != sh->inst && g_inst[part->instance].parent != sh->inst) continue;
        if (lod_d2 < part->lod_in * part->lod_in || lod_d2 >= part->lod_out * part->lod_out) continue;
        {
            /* A tyre casts as it is drawn, turned (spec_objets_etat 5). */
            float tilt[16];
            memcpy(tilt, mv, sizeof(tilt));
            gfx_basic_modelview(showroom_tilt(part, tilt) ? tilt : mv);
        }
        gfx_bind_vertices(part->vbo);
        gfx_basic_pointers(rvert_stride(part_rmat(part)), 0, 3, -1, -1);
        gfx_bind_indices(part->ibo);
        gfx_draw_indexed(0, part->icount);
    }
    shadows_room_end();
    return 1;
}

/* Its pass: the scene's and the car's receiving parts that draw_pass draws, whole (the showroom's floor is a
   Moveable instance: a moveable receiver; the car's own receiving parts take the map too, as in the game, when the
   car's shadow is written DYNAMIC; a fixed receiver of the scene, met in no installed showroom, is drawn whole too,
   without the game's per-triangle tests, spec_ombres 6.2). */
static void room_shadow_pass(float lod_d2) {
    static const float axes[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    const SpinModelShadow *sh = &g_m->shadow;
    ShadowProj p;
    unsigned nd = 0, nt = 0;
    int i;
    if (!shadows_room_project(&sh->spec, g_room_mv, g_view.ambient, g_view.light_color, axes, &p)) return;
    if (!shader_shadow_bind(p.blot, p.blur, p.map, p.blot_tex, &p.sp)) return;
    gfx_depth_test(1);
    gfx_depth_write(0);
    gfx_depth_func(GFX_LEQUAL);
    gfx_blend(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    gfx_cull(1);
    for (i = 0; i < g_part_count; i++) {
        const SpinPart *part = &g_parts[i];
        float mv[16];
        if (!part->recv || !part->vbo || part_hidden(part) || part_rmat(part)->bucket == 4) continue;
        /* The scene's moving receivers (the floor, the car's own receiving parts) take the car's shadow only when its
           line's word is DYNAMIC (the moving list is handed to a shadow with flag 0x10000000, set by that word alone in
           the game's reader; the showroom's scene has the bits 0x40000 and 0x80000 it also asks for). */
        if (part->recv_mobile && !sh->spec.dynamic_mode) continue;
        if (part->overlay && part->overlay != g_showroom_state) continue;
        if (g_car_only && (part->scene || part->overlay)) continue;
        if (!part->scene && (lod_d2 < part->lod_in * part->lod_in || lod_d2 >= part->lod_out * part->lod_out)) continue;
        memcpy(mv, g_room_mv, sizeof(mv));
        if (!part->scene) {
            float off[3];
            room_car_offset(off);
            gfx_mat_translate(mv, off[0], off[1], off[2]);
            showroom_tilt(part, mv);
        }
        shader_modelview(mv);
        gfx_bind_vertices(part->vbo);
        shader_arrays(part_rmat(part), 0);
        gfx_bind_indices(part->ibo);
        gfx_draw_indexed(0, part->icount);
        nd++;
        nt += (unsigned)part->icount / 3;
    }
    shader_unbind();
    gfx_cull(0);
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    shadows_count(0, nd, nt);
}

/* The car's place in the turntable's frame: its own coordinates recentred on its tyres, set on the floor, plus the
   showroom's move of the car (Miscellaneous, both buttons dragged) brought into the frame the table turns. */
static void room_car_offset(float off[3]) {
    float a = -(g_yaw + 180.0f) * 0.017453293f, s = sinf(a), c = cosf(a);
    off[0] = -g_cx + g_room_move[0] * c + g_room_move[2] * s;
    off[1] = g_floor_lift;
    off[2] = -g_cz - g_room_move[0] * s + g_room_move[2] * c;
}

/* The sky's buckets of the showroom's view (spec_ciel 2.3). The showroom is drawn by the engine's own view drawing, as
   the race's view is (the spinner's widget draws the scene, then each view, which asks for the eight buckets): its
   parts whose material has 0x100 come first, bucket 0 then the blended bucket 1, without the depth test (D3DRS_ZENABLE
   0, so writing no depth), between planes of 1 m and 10 000 m whatever the view's ClipPlanes; the view's planes and its
   depth test come back for bucket 2 on. SSTR's showroom (Shift_Street\Vview.scn, ClipPlanes 850 m) has its SKY dome 309
   to 1,336 m away: cut at the view's far plane, the menu's picture showed through its horizon (Clear=False leaves the
   colour the page drew). Nothing without a sky part (the game's showroom has none). */
static void room_sky_buckets(DrawCache *dc, float lod_d2) {
    float far0 = glview_scene_far_plane(), proj[16];
    int i;
    for (i = 0; i < g_part_count && !part_rmat(&g_parts[i])->sky; i++) {
    }
    if (i == g_part_count) return;
    gfx_depth_test(0);
    gfx_depth_write(0);
    glview_scene_far(10000.0f);
    glview_projection_planes(1.0f, 10000.0f, proj);
    shader_projection(proj);
    draw_pass(1, 1, dc, lod_d2, 0);
    gfx_blend(1);
    draw_pass(0, 1, dc, lod_d2, 0);
    cache_end(dc);
    glview_scene_far(far0);
    glview_projection(proj);
    shader_projection(proj);
    gfx_depth_test(1);
    gfx_depth_write(1);
    gfx_blend(0);
    g_cur_mv = g_room_mv;
    g_ffp_loaded = 0;
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
}

static float g_test_yaw = -1.0f;

void spin_test_yaw(float deg) {
    g_test_yaw = deg;
}

/* The showroom (cv 0) or the menu themes' car (spin_car_view: the car alone over what the page drew, the camera the
   theme's). */
static int room_draw(float x, float y, float w, float h, const SpinCarView *cv) {
    float dist, elev, look;
    int shadow;
    use_player();
    /* "spinyaw=DEG" (test word, the showroom's pictures): the turntable held at that angle. */
    if (g_test_yaw >= 0.0f) g_yaw = g_test_yaw;
    else if (cv && !cv->auto_turn) g_yaw = cv->yaw;
    g_tick_show = ++g_tick;
    if (g_variant == VARIANT_RACE && g_tick - g_tick_car > SPIN_SWAP_TICKS) {
        switch_variant(VARIANT_SPINNER);
    }
    if (g_car_count <= 0 || w < 8.0f || h < 8.0f) {
        return 0;
    }
    /* The game's showroom camera (spec_interface_restante 5.2): on a sphere of 5 m (which Miscellaneous lets the right
       drag change) about the point 0.5 m above the car's origin, at the elevation the left drag gives (asin(-1/5) to
       start: 1.5 m up, 4.9 m off, 11.5 degrees down), the field and planes of the first view of vview.scn. */
    dist = cv && cv->dist > 0.0f ? cv->dist : g_room_dist;
    elev = cv && cv->has_elev ? cv->elev : g_turn.elev;
    look = cv ? cv->height : 0.5f;
    g_car_only = cv != 0;
    /* The car's shadow map first (a pass of its own, then back to the picture). */
    shadow = room_shadow_map(dist * dist);
    /* The showroom's view is the world's (~Tone Mapping: glview_world): over the page (2) unless its scene has a sky
       that fills it; the themes' car alone over the page keeps the page's picture under it, drawn as before. */
    if (!cv) {
        int i;
        for (i = 0; i < g_part_count && !part_rmat(&g_parts[i])->sky; i++) {
        }
        glview_world(i < g_part_count ? 1 : 2, x, y, w, h);
    }
    glview_begin_scene(x, y, w, h, &g_view);
    gfx_mat_identity(g_room_mv);
    gfx_mat_translate(g_room_mv, 0, 0, -dist);
    gfx_mat_rotate(g_room_mv, -elev * 57.29578f, 1, 0, 0);
    gfx_mat_translate(g_room_mv, 0, -(g_floor_lift + look), 0);
    /* gMotor data is left-handed (D3D); mirror Z so liveries and numbers read the right way. */
    gfx_mat_scale(g_room_mv, 1.0f, 1.0f, -1.0f);
    gfx_basic_light(g_view.light_dir, g_room_mv);
    {
        RFrame rf;
        /* The scene's light setter makes its direction a unit vector (called by the SCN's Light reader): the materials'
           block (c14, pixel c2) holds it so. SSTR's showroom writes Dir=(-0.326, -0.326, 0.186), of length 0.50. */
        const float *l = g_view.light_dir;
        float n = sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
        int k;
        memset(&rf, 0, sizeof(rf));
        memcpy(rf.view, g_room_mv, sizeof(rf.view));
        glview_projection(rf.proj);
        for (k = 0; k < 3; k++) {
            rf.sun_dir[k] = n > 1e-6f ? -l[k] / n : 0.0f;
            rf.ambient[k] = g_view.ambient[k];
            rf.sun_color[k] = g_view.light_color[k];
        }
        shader_frame(&rf);
    }
    gfx_mat_rotate(g_room_mv, g_yaw, 0, 1, 0);
    gfx_mat_rotate(g_room_mv, 180.0f, 0, 1, 0);
    g_cur_mv = g_room_mv;
    /* The showroom's plane: its spinner GEN's ReflectPlane (spec_scene_reflets 5.2: the car and the scene's Reflect
       meshes seen under the floor). */
    g_reflect_on = cv ? 0 : g_m->rplane_on;
    if (g_reflect_on) reflect_setup(g_room_mv, g_m->rplane);
    g_ffp_loaded = 0;
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_blend(0);
    gfx_depth_write(1);
    {
        DrawCache dc;
        cache_reset(&dc);
        if (!cv) room_sky_buckets(&dc, dist * dist);
        /* Opaque parts with the game's "<" depth test: of two surfaces laid on the same vertices (the grey TEMP patch
           on the NSC hood over its body), the one drawn first stays (spec_shaders 6.3). */
        gfx_depth_func(GFX_LESS);
        draw_pass(1, 0, &dc, dist * dist, 0);
        /* The blended parts keep the game's "<" (spec_materiaux_textures 7); draw_pass sets the depth write of each. */
        gfx_blend(1);
        gfx_depth_write(0);
        /* The shadows come at the start of the last bucket (spec_ombres 6.6). */
        draw_pass(0, 0, &dc, dist * dist, shadow ? 1 : 0);
        if (shadow) {
            cache_end(&dc);
            room_shadow_pass(dist * dist);
            cache_reset(&dc);
            g_cur_mv = g_room_mv;
            g_ffp_loaded = 0;
            gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
            gfx_blend(1);
            gfx_depth_write(0);
            /* The blended parts keep the game's "<" (spec_materiaux_textures 7). */
            gfx_depth_func(GFX_LESS);
            draw_pass(0, 0, &dc, dist * dist, 2);
        }
        gfx_depth_func(GFX_LEQUAL);
        cache_end(&dc);
    }
    gfx_depth_write(1);
    gfx_blend_func(GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA);
    g_ffp_loaded = 0;
    glview_end_scene();
    if (!cv) glview_world(0, 0, 0, 0, 0);
    shadows_debug_overlay();
    g_reflect_on = 0;
    g_car_only = 0;
    if (cv && !cv->auto_turn) {
        g_turn.frame = 0;
        return 1;
    }
    {
        /* No pointer turned the showroom this frame (the Vita's touch gestures, ~Touch Gestures 1): the game's own turn
           with nothing held (spin_showroom_turn: 0.5 rad/s its way, the yaw kept from car to car), timed by the clock
           rather than by the frame, as the game times it. */
        static uint64_t clock_us;
        uint64_t now = thread_now_us();
        float dt = clock_us ? (float)(now - clock_us) / 1000000.0f : 0.0f;
        clock_us = now;
        if (!g_turn.frame) spin_showroom_turn(0, 0, 0, g_turn.last_x, g_room_last_y, dt);
    }
    g_turn.frame = 0;
    if (g_yaw > 360.0f) {
        g_yaw -= 360.0f;
    }
    if (g_yaw < 0.0f) {
        g_yaw += 360.0f;
    }
    return 1;
}

int spin_draw(float x, float y, float w, float h) {
    return room_draw(x, y, w, h, 0);
}

int spin_car_view(float x, float y, float w, float h, const SpinCarView *cv) {
    SpinCarView def;
    if (!cv) {
        memset(&def, 0, sizeof(def));
        def.auto_turn = 1;
        def.height = 0.5f;
        cv = &def;
    }
    return room_draw(x, y, w, h, cv);
}

void spin_showroom_turn(int held, int right, int misc, int x, int y, float dt) {
    float turn = 0.0f;
    int dy = y - g_room_last_y;
    g_turn.game = 1;
    g_turn.frame = 1;
    /* The camera at each frame, with the pointer's y since the last frame. With the player file's Miscellaneous (0 in
       the game's files, no widget sets it): both buttons held move the car 0.0075 per unit (x across, y away), the
       right one alone the camera's distance 0.025 per unit (dragged up: further), held between 0.5 and 20 m. Otherwise
       the left drag tilts the camera 0.0055 rad per unit, held between straight down and atan2(0.25, distance); with
       Miscellaneous it goes all the way round, kept within one turn either way. */
    if (right && held && misc) {
        g_room_move[0] += 0.0075f * (float)(x - g_turn.last_x);
        g_room_move[2] -= 0.0075f * (float)dy;
    } else if (right && !held && misc) {
        g_room_dist -= 0.025f * (float)dy;
        if (g_room_dist < 0.5f) g_room_dist = 0.5f;
        if (g_room_dist > 20.0f) g_room_dist = 20.0f;
    } else if (held) {
        g_turn.elev -= (float)dy * 0.0055f;
        if (misc) {
            while (g_turn.elev > 6.2831855f) g_turn.elev -= 6.2831855f;
            while (g_turn.elev < -6.2831855f) g_turn.elev += 6.2831855f;
        } else {
            float lim = atan2f(0.25f, g_room_dist);
            if (g_turn.elev < -1.5707964f) g_turn.elev = -1.5707964f;
            else if (g_turn.elev > lim) g_turn.elev = lim;
        }
    }
    g_room_last_y = y;
    g_turn.acc += dt;
    if (held) {
        /* Dragged: the speed of the pointer's x since its last sample, every 0.01 s at least. */
        if (g_turn.acc > 0.01f) {
            g_turn.vel = (float)(x - g_turn.last_x) / g_turn.acc * 0.5f;
            turn = g_turn.vel * 0.0003f;
        }
    } else {
        /* Let go: the speed fades with the frame's time, the car turning on at 0.5 rad/s its way. */
        float d = dt < 0.0f ? 0.0f : dt > 0.05f ? 0.05f : dt, old = g_turn.vel;
        g_turn.vel *= 1.0f - d;
        if (g_turn.vel == 0.0f && old != 0.0f) g_turn.vel = old;
        turn = 0.0003f * g_turn.vel;
        if (g_turn.vel > 0.0f) turn += 0.5f * d;
        else if (g_turn.vel < 0.0f) turn -= 0.5f * d;
    }
    if (g_turn.acc > 0.01f) {
        g_turn.acc = 0.0f;
        g_turn.last_x = x;
        g_turn.last_y = y;
    }
    /* The game's yaw goes down by turn: a drag to the right lowers it. Its orientation (local z to (sin yaw, 0, cos
       yaw)) then turns the side the camera sees to the right, with the pointer (spec_pc_video 9.8.10); in the port's
       view (gfx_mat_rotate about y, then z mirrored) a lower g_yaw does the same: the port's angle (degrees) follows
       the game's. */
    g_yaw -= turn * 57.29578f;
}

float spin_ground_lift(void) {
    /* The AI is placed with the player's model under a twin (physics_body). */
    if (g_m->twin && g_models[0]) return g_models[0]->floor_lift;
    return g_floor_lift;
}
