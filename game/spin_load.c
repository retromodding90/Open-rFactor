/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Loading a car's model: the deferred bodies, the HDV's and damage file's values, the parts' upload and the
   cockpit's information, the poses, the windows, the census, the levels of detail, the feelers and the hull, the
   variants and the opponents' bodies. */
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

static int veh_ref(const char *name, const char *ext, char *out, size_t cap);
static int load_vehicle_run(const char *veh_path, const SpinUpgradePick *picks, int pick_count, int variant);
/* A model's load, counted under its categories of the GPU memory budget (port): the showroom's car, the player's race
   model, an opponent model. */
static int load_vehicle_do(const char *veh_path, const SpinUpgradePick *picks, int pick_count, int variant);

void defer_free(SpinModel *m) {
    BodyDefer *d = m ? m->defer : 0;
    if (!d) return;
    mas_search_free(&d->search);
    free(d->want);
    free(d->pend);
    free(d->span);
    free(d->slot);
    free(d);
    m->defer = 0;
}

static void defer_save(const char *name) {
    BodyDefer *d = calloc(1, sizeof(*d));
    size_t n = (size_t)(g_part_count > 0 ? g_part_count : 1), w = (size_t)(g_want_n > 0 ? g_want_n : 1);
    if (d) {
        d->want = malloc(w * sizeof(StageWant));
        d->pend = malloc(n * sizeof(PendTex));
        d->span = malloc(n * sizeof(float));
        d->slot = malloc(n);
    }
    if (!d || !d->want || !d->pend || !d->span || !d->slot) {
        /* No memory to put them aside: bound now, as a model loaded alone. */
        if (d) {
            free(d->want);
            free(d->pend);
            free(d->span);
            free(d->slot);
            free(d);
        }
        g_tex_skip += plan_textures(0, name);
        bind_wants();
        bind_pending(0);
        mas_search_free(&g_search);
        return;
    }
    d->search = g_search;
    memset(&g_search, 0, sizeof(g_search));
    d->want_n = g_want_n;
    memcpy(d->want, g_want, (size_t)g_want_n * sizeof(StageWant));
    d->parts = g_part_count;
    if (g_part_count > 0) {
        memcpy(d->pend, g_pend, (size_t)g_part_count * sizeof(PendTex));
        memcpy(d->span, g_pend_span, (size_t)g_part_count * sizeof(float));
        memcpy(d->slot, g_pend_slot, (size_t)g_part_count);
    }
    d->tex_skip = g_tex_skip;
    str_copy(d->name, sizeof(d->name), name ? name : "");
    g_want_n = 0;
    g_m->defer = d;
}

/* The model's waiting textures back in the loader's own tables; the window goes back with defer_park. */
static BodyDefer *defer_load(SpinModel *m) {
    BodyDefer *d = m->defer;
    g_m = m;
    mas_search_free(&g_search);
    g_search = d->search;
    memset(&d->search, 0, sizeof(d->search));
    g_want_n = d->want_n;
    memcpy(g_want, d->want, (size_t)d->want_n * sizeof(StageWant));
    if (d->parts > 0) {
        memcpy(g_pend, d->pend, (size_t)d->parts * sizeof(PendTex));
        memcpy(g_pend_span, d->span, (size_t)d->parts * sizeof(float));
        memcpy(g_pend_slot, d->slot, (size_t)d->parts);
    }
    g_tex_skip = d->tex_skip;
    return d;
}

static void defer_park(BodyDefer *d) {
    d->search = g_search;
    memset(&g_search, 0, sizeof(g_search));
    g_want_n = 0;
}

static unsigned model_tex_bytes(void);

static void bodies_finish(void) {
    uint64_t sum[4] = {0, 0, 0, 0};
    unsigned kib[4];
    char label[96];
    int i, k, maps = 0, models = 0, level = 0, was, skip = 0;
    for (i = 1; i <= g_body_slots; i++) models += g_models[i] && g_models[i]->defer;
    if (!models) return;
    /* Every model's textures read ahead in the models' order, while the first ones are bound (spin_plans.c). */
    read_ahead_open();
    was = glview_mem_category(GLM_OPP_TEX);
    glview_budget_done(GLM_OPP_GEO);
    g_est_seen_n = 0;
    g_est_seen_on = 1;
    for (i = 1; i <= g_body_slots; i++) {
        BodyDefer *d;
        if (!g_models[i] || !g_models[i]->defer) continue;
        d = defer_load(g_models[i]);
        read_ahead_textures();
        maps += estimate_textures(0, sum);
        skip = d->tex_skip;
        defer_park(d);
    }
    g_est_seen_on = 0;
    for (k = 0; k < 4; k++) kib[k] = (unsigned)((sum[k] + 1023u) / 1024u);
    snprintf(label, sizeof(label), "%d models, %d maps, the game skips %d", models, maps, skip);
    if (maps) level = glview_budget_level(GLM_OPP_TEX, label, kib, 1);
    if (level > g_auto_opp) g_auto_opp = level;
    g_body_load = 1;
    for (i = 1; i <= g_body_slots; i++) {
        BodyDefer *d;
        char line[240];
        uint64_t t0 = thread_now_us();
        if (!g_models[i] || !g_models[i]->defer) continue;
        d = defer_load(g_models[i]);
        g_tex_skip = d->tex_skip + level;
        memset(&g_lt, 0, sizeof(g_lt));
        plan_record_more(g_models[i]->loaded);
        bind_wants();
        bind_pending(0);
        plan_record_end(1, 1);
        mas_search_free(&g_search);
        snprintf(line, sizeof(line), "body %d (%s): %d textures, %u KiB (%u KiB in the registry), %.1f ms (read %.1f, made %.1f)",
                 i, d->name, g_texture_count, model_tex_bytes() / 1024u, g_tex_total / 1024u,
                 (thread_now_us() - t0) / 1000.0, g_lt.tex_read / 1000.0, g_lt.tex_make / 1000.0);
        glview_log(line);
        defer_free(g_models[i]);
    }
    g_body_load = 0;
    g_tex_skip = 0;
    read_ahead_close();
    glview_budget_done(GLM_OPP_TEX);
    glview_mem_category(was);
    use_player();
}
PLAT_THREAD_LOCAL int g_sv_on;
PLAT_THREAD_LOCAL SvMat *g_sv;
PLAT_THREAD_LOCAL int g_sv_n, g_sv_cap;
PLAT_THREAD_LOCAL char (*g_sv_miss)[64];
PLAT_THREAD_LOCAL int g_sv_miss_n, g_sv_miss_cap;
PLAT_THREAD_LOCAL SvUnread *g_sv_unr;
PLAT_THREAD_LOCAL int g_sv_unr_n, g_sv_unr_cap;
PLAT_THREAD_LOCAL char (*g_sv_reg)[64];
PLAT_THREAD_LOCAL int g_sv_reg_n, g_sv_reg_cap;
/* A cube stage's file found but not a cube map: a picture (the port draws the stage without it); a DDS (the game's
   filled cube). Both lists are the current car's (its maps are loaded again for it: the previous car's are given back). */
PLAT_THREAD_LOCAL char (*g_sv_flat)[64];
PLAT_THREAD_LOCAL int g_sv_flat_n, g_sv_flat_cap;
PLAT_THREAD_LOCAL char (*g_sv_dds)[64];
PLAT_THREAD_LOCAL int g_sv_dds_n, g_sv_dds_cap;

/* The player's livery files: the VEH's livery lines, the skin picked for this car, and the profile's helmet
   (PLR Helmet=, a file of HelmetsDir, the rFm's ConfigOverrides first). */
static void player_livery(const char *veh_text) {
    char rel[128];
    char dir[PATH_CAP];
    const char *helmet = settings_string("Helmet", "");
    size_t n;
    memset(&g_player_set, 0, sizeof(g_player_set));
    str_copy(g_player_set.dir, sizeof(g_player_set.dir), g_veh_dir);
    veh_livery_lines(veh_text, &g_player_set, current_event());
    /* The local player's car always has an imposed name: the menu's current skin, empty without one. Its vehicle slot
       is 0. */
    g_player_set.has_imposed = 1;
    g_player_set.vslot1 = 1;
    str_copy(g_player_set.imposed, sizeof(g_player_set.imposed), g_skin);
    if (helmet && helmet[0] && g_root[0]) {
        rfm_config_value(g_root, "HelmetsDir", "GameData\\Helmets\\", rel, sizeof(rel));
        n = strlen(rel);
        while (n > 0 && (rel[n - 1] == '\\' || rel[n - 1] == '/')) rel[--n] = 0;
        if (rel[0] && resolve_from(g_root, rel, dir, sizeof(dir))) {
            /* The profile's helmet only when its file is there; else the helmet slot takes the skin (6.4.2). */
            LiverySet probe;
            char found[224];
            memset(&probe, 0, sizeof(probe));
            snprintf(probe.helmet, sizeof(probe.helmet), "%.250s/%.64s", dir, helmet);
            livery_first_file(&probe, SLOT_HELMET, found, sizeof(found));
            if (found[0] && strncasecmp(found, "Misc\\", 5) != 0) str_copy(g_player_set.helmet, sizeof(g_player_set.helmet), probe.helmet);
        }
    }
}

/* damage.ini [PHYSICAL]: what the drawing takes (the pieces' values are the physics', physics_load.c load_damage). */
static void parse_physical(const char *p) {
    char value[24];
    if (line_key(p, "ActivateInstance", value, sizeof(value))) {
        str_copy(g_activate, sizeof(g_activate), value);
        return;
    }
    if (line_key(p, "DeactivateInstance", value, sizeof(value))) {
        str_copy(g_deactivate, sizeof(g_deactivate), value);
        return;
    }
    {
        /* g7: the instance that moves with each wheel's suspension; the display modes switch it (spec_retros_cockpit
           3.2). */
        static const char *const k_susp[4] = {"FLSuspIns", "FRSuspIns", "RLSuspIns", "RRSuspIns"};
        static const char *const k_conn[4] = {"FLSuspConn", "FRSuspConn", "RLSuspConn", "RRSuspConn"};
        int k;
        for (k = 0; k < 4; k++) {
            if (line_key(p, k_susp[k], value, sizeof(value))) {
                str_copy(g_m->susp_ins[k], sizeof(g_m->susp_ins[k]), value);
                return;
            }
            /* spec_circuits 11.4: its inner and outer points, fractions of the pulled mesh's span in |x|. */
            if (parse_floats(p, k_conn[k], g_m->susp_conn[k], 2)) return;
        }
    }
}

/* The damage file as the drawing reads it: [PHYSICAL]'s keys (parse_physical); DeformableInstance on any line of the
   file, as the game's first pass reads it (128 names at most); the vertex keys (deform.h). */
static void parse_damage(const char *text) {
    const char *cursor = text;
    int in_physical = 0;
    deform_settings_free(&g_m->dset);
    deform_settings_read(&g_m->dset, text);
    while (*cursor) {
        char line[256];
        const char *p;
        cursor = next_line(cursor, line, sizeof(line));
        p = skip_blanks(line);
        if (*p == '[') {
            in_physical = strncasecmp(p, "[PHYSICAL]", 10) == 0;
            continue;
        }
        if (comment_line(p)) {
            continue;
        }
        if (in_physical) {
            parse_physical(p);
        }
        if (g_deform_count < SPIN_DEFORM && line_key(p, "DeformableInstance", g_deform_names[g_deform_count], sizeof(g_deform_names[0]))) {
            if (g_deform_names[g_deform_count][0]) {
                g_deform_count++;
            }
        }
    }
}

/* HDV [GENERAL] DamageFile names an .ini searched from the HDV's folder up; wheel sections give BrakeGlow=(start, full) in Celsius. */
static void load_hdv(const char *hdv) {
    char path[PATH_CAP];
    char damage[64] = "";
    uint8_t *text = 0;
    size_t size = 0;
    int general = 0;
    int wheel = -1;
    int c;
    for (c = 0; c < 4; c++) {
        g_glow_range[c][0] = 750.0f;
        g_glow_range[c][1] = 1000.0f;
    }
    /* Without a damage file the game's defaults: no sphere, every vertex within 1 m. */
    deform_settings_free(&g_m->dset);
    deform_settings_read(&g_m->dset, 0);
    if (!veh_ref(hdv, ".hdv", path, sizeof(path)) || !read_file(path, &text, &size)) {
        return;
    }
    {
        const char *cursor = (char *)text;
        while (*cursor) {
            char line[256];
            const char *p;
            float v[2];
            cursor = next_line(cursor, line, sizeof(line));
            p = skip_blanks(line);
            if (*p == '[') {
                general = strncasecmp(p, "[GENERAL]", 9) == 0;
                wheel = -1;
                for (c = 0; c < 4; c++) {
                    size_t n = strlen(k_wheel_sections[c]);
                    if (strncasecmp(p + 1, k_wheel_sections[c], n) == 0 && p[1 + n] == ']') {
                        wheel = c;
                    }
                }
                continue;
            }
            if (comment_line(p)) {
                continue;
            }
            if (general) {
                line_key(p, "DamageFile", damage, sizeof(damage));
            }
            if (wheel >= 0 && strncasecmp(p, "BrakeGlow", 9) == 0 && parse_floats(p, "BrakeGlow", v, 2) && v[1] > v[0]) {
                g_glow_range[wheel][0] = v[0];
                g_glow_range[wheel][1] = v[1];
            }
        }
    }
    free(text);
    text = 0;
    if (damage[0]) {
        /* A file the HDV names (spec_shared 1.1.2): from the HDV's folder up to VehiclesDir, ".INI" added without a
           dot; not from the VEH's folder. */
        char vrel[96], vabs[PATH_CAP], hdv_dir[PATH_CAP];
        parent_of(path, hdv_dir, sizeof(hdv_dir));
        vehicles_dir(vrel, sizeof(vrel));
        if (g_root[0] && resolve_from(g_root, vrel, vabs, sizeof(vabs)) && veh_ref_find(hdv_dir, vabs, damage, ".INI", path, sizeof(path)) &&
            read_file(path, &text, &size)) {
            parse_damage((char *)text);
            free(text);
        }
    }
}

/* Disc glow meshes sit in the tyre or spindle instance; otherwise the nearest wheel owns them. */
static void resolve_discs(void) {
    int p, v, c;
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        float at[3] = {0, 0, 0}, best = 1e18f;
        if (part->disc != -1) {
            continue;
        }
        if (part->corner >= 1 && part->corner <= 8) {
            part->disc = (part->corner - 1) % 4 + 1;
            continue;
        }
        for (v = 0; v < part->vcount; v++) {
            at[0] += part->verts[v * 8];
            at[1] += part->verts[v * 8 + 1];
            at[2] += part->verts[v * 8 + 2];
        }
        part->disc = 0;
        for (c = 0; c < 4 && part->vcount > 0; c++) {
            float dx, dy, dz, d;
            if (!g_wheel_found[c]) continue;
            dx = at[0] / (float)part->vcount - g_wheel_geom[c][0];
            dy = at[1] / (float)part->vcount - g_wheel_geom[c][1];
            dz = at[2] / (float)part->vcount - g_wheel_geom[c][2];
            d = dx * dx + dy * dy + dz * dz;
            if (d < best) {
                best = d;
                part->disc = c + 1;
            }
        }
    }
}

static void upload_parts(void) {
    int i, p, v, k, boxes = 0, was = glview_mem_category(g_cat_geo);
    for (i = 0; i < g_inst_count; i++) {
        g_inst[i].bounded = 0;
    }
    /* The occlusion's boxes of every part sent here, in one block of their size (part_boxes). */
    for (p = 0; p < g_part_count; p++) boxes += part_box_count(&g_parts[p]);
    if (boxes > 0) occ_room(g_m->occ_used + boxes);
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        if (!part->scene && part->instance >= 0 && part->verts) {
            SpinInstance *in = &g_inst[part->instance];
            for (v = 0; v < part->vcount; v++) {
                const float *s = part->verts + (size_t)v * 8;
                for (k = 0; k < 3; k++) {
                    if (!in->bounded || s[k] < in->lo[k]) in->lo[k] = s[k];
                    if (!in->bounded || s[k] > in->hi[k]) in->hi[k] = s[k];
                }
                in->bounded = 1;
            }
        }
        if (part->vbo || !part->verts || part->vcount <= 0 || part->icount <= 0) {
            continue;
        }
        part_boxes(part);
        g_m->occ_ok = 0;
        part->vbo = gfx_buf_new();
        {
            size_t bytes;
            uint8_t *data = part_vertices(part, &bytes);
            v = gfx_buf_data(part->vbo, GFX_VERTICES, bytes, data, 0, "car part vertices");
            free(data);
        }
        part->ibo = gfx_buf_new();
        if (v) v = gfx_buf_data(part->ibo, GFX_INDICES, (size_t)part->icount * sizeof(uint16_t), part->indices, 0, "car part indices");
        if (v) glview_check_indices(part->indices, part->icount, part->vcount);
        else {
            /* No GPU memory left (gfx_buf_data): the piece is not drawn (draw_part_tex needs its vbo). */
            gfx_buf_free(&part->vbo);
            gfx_buf_free(&part->ibo);
        }
        if (part->vbo && part->ibo) {
            /* The parts the deformation moves keep their CPU mesh: the rest each car's copy is made from (a soft piece's
               too). */
            int keep = part->dent != 0 || part->soft != 0 || (g_wt_keep && g_m == g_models[0]);
            if (!keep) {
                track_scratch_free(part->indices);
                part->indices = 0;
                track_scratch_free(part->verts);
                part->verts = 0;
                track_scratch_free(part->uv4);
                part->uv4 = 0;
                track_scratch_free(part->colors);
                part->colors = 0;
                track_scratch_free(part->bump);
                part->bump = 0;
            }
        }
    }
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    glview_mem_category(was);
}

int spin_instance_center(const char *name, float out[3]) {
    float lo[3], hi[3];
    use_player();
    int i, k, found = 0;
    if (!name || !name[0] || g_variant != VARIANT_RACE || g_car_count <= 0) {
        return 0;
    }
    for (i = 0; i < g_inst_count; i++) {
        const SpinInstance *in = &g_inst[i];
        if (!in->bounded || !name_match(in->name, name)) continue;
        for (k = 0; k < 3; k++) {
            if (!found || in->lo[k] < lo[k]) lo[k] = in->lo[k];
            if (!found || in->hi[k] > hi[k]) hi[k] = in->hi[k];
        }
        found = 1;
    }
    if (!found) {
        return 0;
    }
    for (k = 0; k < 3; k++) out[k] = (lo[k] + hi[k]) * 0.5f;
    return 1;
}

/* g7: WiperRates and WiperAngles of the cockpit info, a pair per wiper (left, "fight", rear): its first and second
   rate, its first and second angle (spec_retros_cockpit 5). */
/* The values of KEY=(a, b, ...) up to 6, in order: how many were read (parse_floats wants all of its n). */
static int wiper_floats(const char *p, const char *key, float v[6]) {
    const char *s = strstr(p, key);
    int n = 0;
    if (!s || !(s = strchr(s, '('))) return 0;
    s++;
    while (n < 6) {
        char *end;
        float x = strtof(s, &end);
        if (end == s) break;
        v[n++] = x;
        s = end;
        while (*s == ' ' || *s == ',' || *s == '\t') s++;
    }
    return n;
}

static void parse_wipers(const char *p) {
    float v[6];
    int n, k;
    if (strncasecmp(p, "WiperRates", 10) == 0 && (n = wiper_floats(p, "WiperRates", v)) > 0) {
        for (k = 0; k < n && k / 2 < g_m->ws_n; k++) g_m->ws[k / 2].turn.rate[k % 2] = v[k];
    } else if (strncasecmp(p, "WiperAngles", 11) == 0 && (n = wiper_floats(p, "WiperAngles", v)) > 0) {
        for (k = 0; k < n && k / 2 < g_m->ws_n; k++) g_m->ws[k / 2].turn.angle[k % 2] = v[k];
    }
}

/* WheelOffsets=(a, b, c, d): the four wheels' values (the game reads the four of one line; a line with fewer keeps
   those it has). */
void wheel_offsets(const char *p) {
    float w[4];
    int n;
    for (n = 4; n > 0 && !parse_floats(p, "WheelOffsets", w, n); n--) {
    }
    if (n > 0) memcpy(g_m->wheel_offsets, w, (size_t)n * sizeof(float));
}

/* VEH Cockpit= file: SteeringWheelAxis (default 0,0,1), FrontWheelsInCockpit (default 1) and BodySparks (default 0,
   every car's: the game reads its cockpit info for each vehicle's graphics). The text is the game's merged one
   (phys_cockpit_text): the file (the VEH itself when it names none that is found), then the CPIT= lines of the
   vehicle's upgrade levels, an opponent body's being an AI car's; read only for a race model (race 1), the showroom
   keeps the defaults. */
static char *cockpit_text(const char *veh_path, const char *file) {
    char path[PATH_CAP], line[PATH_CAP + 96];
    int merged = 0;
    char *text;
    BodyAsk *a = fill_ask();
    if (a && a->main_read) {
        /* read when the model was asked for (body_ask_main_reads): the physics' files are the main thread's */
        text = a->cockpit;
        a->cockpit = 0;
        return text;
    }
    text = phys_cockpit_text(veh_path, g_body_load, veh_ref(file, ".ini", path, sizeof(path)) ? path : "", &merged);
    /* (the wiper tool's export edits the player's: spin_wipers_cockpit) */
    if (!g_body_load) str_copy(g_wt_cockpit, sizeof(g_wt_cockpit), file && file[0] && veh_ref(file, ".ini", path, sizeof(path)) ? path : "");
    if (text && merged > 0) {
        snprintf(line, sizeof(line), "spin: cockpit info %s with %d CPIT line(s) of its upgrades (%s's levels)", file && file[0] ? file : "(the VEH)",
                 merged, g_body_load ? "an AI car" : "the player");
        glview_log(line);
    }
    return text;
}

static void load_cockpit_info(const char *veh_path, const char *file, int race) {
    char *text = 0;
    float v[3], len;
    g_steer_axis[0] = 0;
    g_steer_axis[1] = 0;
    g_steer_axis[2] = 1;
    g_front_in_cockpit = 1;
    g_m->body_sparks = 0;
    memset(g_m->flow_center, 0, sizeof(g_m->flow_center));
    memset(g_m->wheel_offsets, 0, sizeof(g_m->wheel_offsets));
    /* An opponent body of another cockpit (not of the player's GEN) takes its own set of instruments, its cockpit info
       read into it and its materials bound to it, as the game loads each vehicle's (spec_lcd_tableau 11); with ~Shared
       Opponent Cockpits it keeps the player's dials and only the wheel axis (and BodySparks...) is read. */
    if (g_keep_cockpit && !g_body_twin && !port_on(PORT_SHARED_OPPONENT_COCKPITS) && settings_value("Load Opponent Cockpits", 1) >= 0.5f)
        g_m->ck_set = cockpit_set_new();
    if (g_keep_cockpit) {
        if (race && (text = cockpit_text(veh_path, file)) != 0) {
            const char *cursor = text;
            if (g_m->ck_set > 0) cockpit_parse(text);
            while (*cursor) {
                char line[256];
                char value[16];
                const char *p;
                cursor = next_line(cursor, line, sizeof(line));
                p = skip_blanks(line);
                if (comment_line(p)) continue;
                if (strncasecmp(p, "SteeringWheelAxis", 17) == 0 && parse_floats(p, "SteeringWheelAxis", v, 3)) {
                    memcpy(g_steer_axis, v, sizeof(v));
                } else if (line_key(p, "FrontWheelsInCockpit", value, sizeof(value))) {
                    g_front_in_cockpit = atoi(value) != 0;
                } else if (line_key(p, "BodySparks", value, sizeof(value))) {
                    g_m->body_sparks = atoi(value) != 0;
                } else if (strncasecmp(p, "FlowCenter", 10) == 0 && parse_floats(p, "FlowCenter", v, 3)) {
                    memcpy(g_m->flow_center, v, sizeof(v));
                } else if (strncasecmp(p, "WheelOffsets", 12) == 0) {
                    wheel_offsets(p);
                }
                parse_wipers(p);
            }
            free(text);
        }
        len = sqrtf(g_steer_axis[0] * g_steer_axis[0] + g_steer_axis[1] * g_steer_axis[1] + g_steer_axis[2] * g_steer_axis[2]);
        if (len < 1e-5f) {
            g_steer_axis[0] = g_steer_axis[1] = 0;
            g_steer_axis[2] = len = 1.0f;
        }
        g_steer_axis[0] /= len;
        g_steer_axis[1] /= len;
        g_steer_axis[2] /= len;
        return;
    }
    /* The player's car: its set, 0. */
    cockpit_set_use(0);
    cockpit_reset();
    if (race && (text = cockpit_text(veh_path, file)) != 0) {
        const char *cursor = text;
        cockpit_parse(text);
        while (*cursor) {
            char line[256];
            char value[16];
            const char *p;
            cursor = next_line(cursor, line, sizeof(line));
            p = skip_blanks(line);
            if (comment_line(p)) {
                continue;
            }
            if (strncasecmp(p, "SteeringWheelAxis", 17) == 0 && parse_floats(p, "SteeringWheelAxis", v, 3)) {
                memcpy(g_steer_axis, v, sizeof(v));
            } else if (line_key(p, "FrontWheelsInCockpit", value, sizeof(value))) {
                g_front_in_cockpit = atoi(value) != 0;
            } else if (line_key(p, "BodySparks", value, sizeof(value))) {
                g_m->body_sparks = atoi(value) != 0;
            } else if (strncasecmp(p, "FlowCenter", 10) == 0 && parse_floats(p, "FlowCenter", v, 3)) {
                memcpy(g_m->flow_center, v, sizeof(v));
            } else if (strncasecmp(p, "WheelOffsets", 12) == 0) {
                wheel_offsets(p);
            }
            parse_wipers(p);
        }
        free(text);
    }
    len = sqrtf(g_steer_axis[0] * g_steer_axis[0] + g_steer_axis[1] * g_steer_axis[1] + g_steer_axis[2] * g_steer_axis[2]);
    if (len < 1e-5f) {
        g_steer_axis[0] = g_steer_axis[1] = 0;
        g_steer_axis[2] = len = 1.0f;
    }
    g_steer_axis[0] /= len;
    g_steer_axis[1] /= len;
    g_steer_axis[2] /= len;
}

static void classify_instances(void) {
    static const char *const k_front[] = {"SUSPENSION", "LFTIRE", "RFTIRE", "LFSpindle", "RFSpindle"};
    int i, k, has_body = 0;
    for (i = 0; i < g_inst_count; i++) has_body |= strcasecmp(g_inst[i].name, "BODY") == 0;
    for (i = 0; i < g_inst_count; i++) {
        SpinInstance *in = &g_inst[i];
        in->steering = strcasecmp(in->name, "WHEEL") == 0;
        in->arms = strcasecmp(in->name, "ARMS") == 0;
        /* The driver's instances: HELMET, BODY (DRIVER when the model has no BODY), ARMS. */
        in->driver = in->arms || strcasecmp(in->name, "HELMET") == 0 || strcasecmp(in->name, "BODY") == 0 ||
                     (!has_body && strcasecmp(in->name, "DRIVER") == 0);
        /* The game finds BACKFIRE by its exact name and draws it as any mesh, its animated material showing the image of the
           car's backfire (spec_effets 7.2, 7.3): image 0 at rest. */
        in->backfire = strcasecmp(in->name, "BACKFIRE") == 0;
        if (strcasecmp(in->name, "COCKPIT") == 0) {
            in->show = SHOW_COCKPIT;
        } else if (in->steering || strcasecmp(in->name, "ARMS") == 0) {
            in->show = SHOW_OUTSIDE | SHOW_COCKPIT;
        } else {
            in->show = SHOW_OUTSIDE;
            for (k = 0; k < (int)(sizeof(k_front) / sizeof(k_front[0])); k++) {
                if (g_front_in_cockpit && strcasecmp(in->name, k_front[k]) == 0) {
                    in->show |= SHOW_COCKPIT;
                }
            }
        }
    }
}

/* The wheel turns about its mesh's object origin; a mesh exported without one turns about its bounding box centre. */
static void steering_pivot(const GmtMesh *mesh, int first) {
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    int p, v, k;
    if (mesh->origin[0] != 0.0f || mesh->origin[1] != 0.0f || mesh->origin[2] != 0.0f) {
        memcpy(g_steer_pivot, mesh->origin, sizeof(g_steer_pivot));
        g_steer_pivot_found = 1;
        return;
    }
    for (p = first; p < g_part_count; p++) {
        for (v = 0; v < g_parts[p].vcount; v++) {
            for (k = 0; k < 3; k++) {
                float s = g_parts[p].verts[(size_t)v * 8 + k];
                if (s < mn[k]) mn[k] = s;
                if (s > mx[k]) mx[k] = s;
            }
        }
    }
    if (mx[0] >= mn[0]) {
        for (k = 0; k < 3; k++) g_steer_pivot[k] = (mn[k] + mx[k]) * 0.5f;
        g_steer_pivot_found = 1;
    }
}
void wiper_pivot(const GmtMesh *mesh, int first, int inst, int blk) {
    int w = wslot_of_name(g_inst[inst].name), p, v, k;
    if (w < 0 || g_m->ws[w].pivot_ok) return;
    if (w != 2 && blk >= 0 && blk < g_blk_n) {
        int pb = g_blk[blk].parent;
        if (pb >= 0 && !(g_blk[pb].parent < 0 && g_blk[pb].inst >= 0 && strcasecmp(g_inst[g_blk[pb].inst].name, "SLOT") == 0)) {
            memcpy(g_m->ws[w].pivot, g_blk[blk].target + 9, sizeof(g_m->ws[w].pivot));
            memcpy(g_m->ws[w].axis, g_blk[pb].world + 3, sizeof(g_m->ws[w].axis));
            g_m->ws[w].pivot_ok = 1;
            return;
        }
    }
    if (mesh->origin[0] != 0.0f || mesh->origin[1] != 0.0f || mesh->origin[2] != 0.0f) {
        memcpy(g_m->ws[w].pivot, mesh->origin, sizeof(g_m->ws[w].pivot));
        g_m->ws[w].pivot_ok = 1;
        return;
    }
    {
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
        for (p = first; p < g_part_count; p++) {
            for (v = 0; v < g_parts[p].vcount; v++) {
                for (k = 0; k < 3; k++) {
                    float s = g_parts[p].verts[(size_t)v * 8 + k];
                    if (s < mn[k]) mn[k] = s;
                    if (s > mx[k]) mx[k] = s;
                }
            }
        }
        if (mx[0] >= mn[0]) {
            for (k = 0; k < 3; k++) g_m->ws[w].pivot[k] = (mn[k] + mx[k]) * 0.5f;
            g_m->ws[w].pivot_ok = 1;
        }
    }
}

/* The damage file's ActivateInstance and DeactivateInstance: the drawing switches them by the pieces knocked off the car
   drawn (inst_off). */
void apply_activation(void) {
    int i;
    for (i = 0; i < g_inst_count; i++) {
        g_inst[i].act = 0;
        if (g_activate[0] && name_match(g_inst[i].name, g_activate)) g_inst[i].act = 1;
        if (g_deactivate[0] && name_match(g_inst[i].name, g_deactivate)) g_inst[i].act = 2;
    }
}

/* A file the VEH names, found the game's way (spec_shared.md 1): from the VEH folder up to VehiclesDir, nothing else;
   without a VehiclesDir on the card no file of a VEH is found. */
static int veh_ref(const char *name, const char *ext, char *out, size_t cap) {
    char vrel[96];
    char vabs[PATH_CAP];
    if (!name || !name[0]) {
        return 0;
    }
    vehicles_dir(vrel, sizeof(vrel));
    return g_root[0] && resolve_from(g_root, vrel, vabs, sizeof(vabs)) && veh_ref_find(g_veh_dir, vabs, name, ext, out, cap);
}

/* Texture detail of a car load (spec_cameras 5.2.4): the override when set (>= 0), else the detail. */
static int texture_level(const char *detail_key, const char *override_key, float detail_default) {
    int level = (int)settings_value(override_key, -1.0f);
    if (level < 0) {
        level = (int)settings_value(detail_key, detail_default);
    }
    return level < 0 ? 0 : level > 3 ? 3 : level;
}

/* The search window of the GEN about to load: the showroom scene's lines first for the spinner, the GEN's own lines,
   then cmaps.mas for the cockpit maps (the game opens it for the instruments) unless the GEN lists it. */
/* A part's layout kept in the model: its index + 1 (0 when the heap has no room: drawn where its own pivot put it). */
static int lay_add(const float lay[12]) {
    if (!LIST_ROOM(g_m->lay, g_m->lay_cap, g_m->lay_n + 1)) return 0;
    memcpy(g_m->lay[g_m->lay_n], lay, sizeof(g_m->lay[0]));
    memcpy(g_mark_lay, lay, sizeof(g_mark_lay));
    return ++g_m->lay_n;
}

/* The wheel a mesh turns with (1..4 a tyre, 5..8 a spindle, 0 none), as the game finds it: in a race model the first
   instance of the exact name LFTIRE..RRTIRE, LFSPINDLE..RRSPINDLE under the root (strcmp, gen_poses), which the game
   places at the wheel at each frame; in the showroom only the tyres it tilts, LFTIRE.. or that name with _n
   (showroom_tilt). (The AUX..TIRE instances: aux_tyre_corner.) */
static int game_corner(const MeshReq *r) {
    static const char *const k_tyre[4] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE"};
    const char *name, *p;
    int c;
    if (r->inst < 0) return 0;
    if (g_variant == VARIANT_RACE) return r->blk >= 0 && r->blk < g_blk_n && !g_blk[r->blk].dropped ? g_blk[r->blk].corner : 0;
    name = g_inst[r->inst].name;
    for (c = 0; c < 4; c++) {
        if (strncasecmp(name, k_tyre[c], 6) != 0) continue;
        p = name + 6;
        if (*p == '_' && p[1]) {
            for (p++; *p >= '0' && *p <= '9'; p++) {
            }
        }
        if (!*p) return c + 1;
    }
    return 0;
}

/* c = a then b, poses as rows (turn, then place): v (a b) = (v a) b. */
static void blk_mul(const float a[12], const float b[12], float c[12]) {
    float t[12];
    int i, j;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 3; j++) t[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j] + (i == 3 ? b[9 + j] : 0.0f);
    }
    memcpy(c, t, sizeof(t));
}

/* The blocks of a subtree, its children first (the game's search: each child's children before the child itself). */
static void blk_post(int b, int *order, int *n) {
    int c;
    for (c = b + 1; c < g_blk_n; c++) {
        if (g_blk[c].parent == b) blk_post(c, order, n);
    }
    order[b] = (*n)++;
}

/* Each block's pose and where its meshes are laid out (GenBlock), once the GEN is read and its window open: the pose of
   its last MeshFile (its header, read from the file's first bytes) or of its Pos= / Orient= line; its meshes in that
   pose, but the root's (drawn in the car's frame as their files hold them) and, in a race model, a corner's: the tyre
   and spindle of a wheel in the tyre's frame (its pose's place, unturned: the game turns them with the wheel). */
/* A wiper slot's instance name (SpinModel.ws). */
void wslot_name(int w, char *out, size_t cap) {
    static const char *const k_wiper[3] = {"WIPERLEFT", "WIPERFIGHT", "WIPERREAR"};
    if (w < WSLOTS_GAME) str_copy(out, cap, k_wiper[w < 0 ? 0 : w]);
    else wiper_port_name(w - WSLOTS_GAME, out, cap);
}

/* The slot of a wiper's instance name, -1 none. */
int wslot_of_name(const char *name) {
    char n[24];
    int w;
    for (w = 0; w < g_m->ws_n; w++) {
        wslot_name(w, n, sizeof(n));
        if (strcasecmp(name, n) == 0) return w;
    }
    return -1;
}

/* A moving wiper an instance name is (WIPERLEFT, WIPERFIGHT, spec_retros_cockpit 5; or a wiper file's blade of the
   port's only), -1 none. */
static int wiper_name(const char *name) {
    int w = wslot_of_name(name);
    return w == 2 ? -1 : w;
}

static void gen_poses(void) {
    static const char *const k_corner[8] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE", "LFSPINDLE", "RFSPINDLE", "LRSPINDLE", "RRSPINDLE"};
    static const float k_id[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    int corner_blk[8] = {-1, -1, -1, -1, -1, -1, -1, -1}, root = -1, b, k, n = 0;
    int *order;
    for (b = 0; b < g_blk_n; b++) {
        GenBlock *g = &g_blk[b];
        memcpy(g->pose, k_id, sizeof(k_id));
        g->corner = 0;
        if (g->kind == 1) {
            uint8_t head[768];
            size_t got = 0, full = 0;
            if (!mas_search_peek(&g_search, g->file, head, sizeof(head), &got, &full) || !gmt_head_pose(head, got, full, g->pose))
                memcpy(g->pose, k_id, sizeof(k_id));
        } else if (g->kind == 2) {
            gmt_pose_rows(g->pos, g->ori, g->pose);
        }
        if (root < 0 && g->parent < 0 && g->inst >= 0 && strcasecmp(g_inst[g->inst].name, "SLOT") == 0) root = b;
    }
    order = root >= 0 && g_blk_n > 0 ? malloc((size_t)g_blk_n * sizeof(int)) : 0;
    if (order) {
        for (b = 0; b < g_blk_n; b++) order[b] = -1;
        for (b = root + 1; b < g_blk_n; b++) {
            if (g_blk[b].parent == root) blk_post(b, order, &n);
        }
        for (b = 0; b < g_blk_n; b++) {
            if (order[b] < 0 || g_blk[b].dropped || g_blk[b].inst < 0) continue;
            for (k = 0; k < 8; k++) {
                if (strcasecmp(g_inst[g_blk[b].inst].name, k_corner[k]) == 0 && (corner_blk[k] < 0 || order[b] < order[corner_blk[k]])) corner_blk[k] = b;
            }
        }
        free(order);
    }
    for (k = 0; k < 8; k++) {
        if (corner_blk[k] >= 0) g_blk[corner_blk[k]].corner = k + 1;
    }
    for (b = 0; b < g_blk_n; b++) {
        GenBlock *g = &g_blk[b];
        /* (its parent's pose is not composed: see GenBlock; but a wiper's, WIPERLEFT or WIPERFIGHT in a posed instance
           below the root: the wiper tool's export puts a blade there so that the game turns it about that instance's
           y, its world that pose's, as the game's, PORTING "The wiper tool (the port's own)") */
        const float *up = k_id;
        if (g->parent >= 0 && g->parent != root && g->inst >= 0 && wiper_name(g_inst[g->inst].name) >= 0) up = g_blk[g->parent].world;
        if (b == root) {
            memcpy(g->world, k_id, sizeof(k_id));
            memcpy(g->target, k_id, sizeof(k_id));
            continue;
        }
        blk_mul(g->pose, up, g->world);
        memcpy(g->target, g->world, sizeof(g->target));
        if (g_variant == VARIANT_RACE && g->corner && corner_blk[(g->corner - 1) & 3] >= 0) {
            float place[12];
            memcpy(place, k_id, sizeof(k_id));
            memcpy(place + 9, g_blk[corner_blk[(g->corner - 1) & 3]].pose + 9, 3 * sizeof(float));
            blk_mul(place, up, g->target);
        }
    }
}

/* A showroom scene's SearchPath and MASFile lines into the window, base its folder (SearchPath=.). left (may be 0):
   the MASFile lines no folder of the window so far holds. */
static void scene_window(const char *base, const char *text, GenDirs *left) {
    GenDirs scene = {0, 0, 0};
    int i;
    str_copy(g_search.base, sizeof(g_search.base), base);
    gen_dirs(text, 0, &scene);
    for (i = 0; i < scene.n; i++) {
        if (scene.v[i].kind == 'P') {
            mas_search_path(&g_search, scene.v[i].value);
        } else if (!mas_search_mas(&g_search, scene.v[i].value) && left && LIST_ROOM(left->v, left->cap, left->n + 1)) {
            left->v[left->n++] = scene.v[i];
        }
    }
    free(scene.v);
}

/* The pack's MASFile lines it does not hold (docs/MODS.md, "Showrooms": its MASFile=shared.MAS is Shift Street's): from
   the window's folders (the series', then the car's), unless the series' scene or the car's GEN opened an archive of
   that name already; else ignored, as the game ignores a MAS it does not find (the log says it once for each series).
   open_window opens them after the car's lines (PORTING "The showroom picked (port choice)"): a file they hold serves
   the car only when its own window has none of that name. */
static void pack_mas_left(const GenDirs *left, const char *series_dir) {
    static char said[PATH_CAP + 8];
    char line[PATH_CAP + 400];
    size_t at = 0;
    int i, k, missing = 0;
    line[0] = 0;
    for (i = 0; i < left->n; i++) {
        const char *want = base_name_of(left->v[i].value);
        for (k = 0; k < g_search.mas_count && strcasecmp(base_name_of(g_search.mas[k].path), want) != 0; k++) {
        }
        if (k < g_search.mas_count || mas_search_mas(&g_search, left->v[i].value)) continue;
        missing++;
        if (at < sizeof(line)) at += (size_t)snprintf(line + at, sizeof(line) - at, "%s%s", at ? ", " : "", left->v[i].value);
    }
    if (missing && strcmp(said, series_dir) != 0) {
        char out[PATH_CAP * 2 + 500];
        snprintf(out, sizeof(out),
                 "showroom: the pack's MASFile %s found neither in the pack nor in the series' and the car's folders (%s): ignored, as the game "
                 "ignores a MAS it does not find",
                 line, series_dir[0] ? series_dir : "none");
        glview_log(out);
        str_copy(said, sizeof(said), series_dir);
    }
}

/* The car's own part of the window open_window opened: its GEN's folders [g_win_dir0, g_win_dir1) and archives
   [g_win_mas0, g_win_mas1), the showroom's lines around them. Read by partsurvey (spin_parts_begin). */
static int g_win_dir0, g_win_dir1, g_win_mas0, g_win_mas1;
/* The GEN's SearchPath and MASFile lines that found no folder or archive in the window just opened: their values,
   "; " between them, and their number (the log's line, window_absent_say; partsurvey, ps_census). */
static char g_win_absent[1200];
static int g_win_absent_n;

/* One line of the GEN that found nothing, noted. */
static void window_absent_add(const char *key, const char *value) {
    size_t at = strlen(g_win_absent);
    g_win_absent_n++;
    if (at + strlen(key) + strlen(value) + 8 < sizeof(g_win_absent)) {
        snprintf(g_win_absent + at, sizeof(g_win_absent) - at, "%s%s=%s", at ? "; " : "", key, value);
    } else if (!strstr(g_win_absent, " ...")) {
        str_copy(g_win_absent + at, sizeof(g_win_absent) - at, " ...");
    }
}

/* The log names what a car's window did not find, as the game's log names each folder that does not exist and each
   MAS file it cannot locate: one line for the car, the first time; the same line again (the car loaded again: the
   showroom, a second opponent of that car) is only counted, and said again at its 2nd, 4th, 8th... time with its
   count, so that a field of one car does not fill the log. */
static void window_absent_say(const char *veh_path) {
    static char **said;
    static int *times, said_n, said_cap, times_cap;
    char line[1400];
    int k;
    if (!g_win_absent_n) return;
    snprintf(line, sizeof(line), "window: %s: %d line%s of its GEN found nothing: %s", base_name_of(veh_path), g_win_absent_n,
             g_win_absent_n > 1 ? "s" : "", g_win_absent);
    for (k = 0; k < said_n && strcmp(said[k], line) != 0; k++) {
    }
    if (k == said_n) {
        if (!LIST_ROOM(said, said_cap, said_n + 1) || !LIST_ROOM(times, times_cap, said_n + 1)) return;
        said[said_n] = xstrdup(line);
        times[said_n++] = 0;
    }
    times[k]++;
    if (times[k] == 1) {
        glview_log(line);
    } else if ((times[k] & (times[k] - 1)) == 0) {
        snprintf(line, sizeof(line), "window: %s: the same lines found nothing again (%d times)", base_name_of(veh_path), times[k]);
        glview_log(line);
    }
}

static void open_window(const GenDirs *list, int variant, const char *veh_path) {
    const GenDir *dirs = list->v;
    int dir_count = list->n;
    int i, has_cmaps = 0;
    GenDirs left = {0, 0, 0};
    char series_dir[PATH_CAP];
    series_dir[0] = 0;
    mas_search_free(&g_search);
    mas_search_init(&g_search, g_root, "");
    g_win_late = -1;
    g_late_kept_n = g_late_cube_n = 0;
    if (variant == VARIANT_SPINNER) {
        char vdir[PATH_CAP];
        uint8_t *text = 0;
        size_t size = 0;
        /* The pack picked (~Showroom) first, its folder the base of its lines; its MASFile lines it does not hold are
           kept for after the car's lines. */
        if (pack_scene(vdir, sizeof(vdir), &text, &size)) {
            scene_window(vdir, (const char *)text, &left);
            free(text);
            text = 0;
        }
        /* Then the series' own, as the game stages it (with a pack, what the series' cars may name in it). */
        if (series_scene(vdir, sizeof(vdir), &text, &size)) {
            scene_window(vdir, (const char *)text, 0);
            free(text);
            str_copy(series_dir, sizeof(series_dir), vdir);
        }
    }
    g_win_dir0 = g_search.dir_count;
    g_win_mas0 = g_search.mas_count;
    g_win_absent[0] = 0;
    g_win_absent_n = 0;
    for (i = 0; i < dir_count; i++) {
        if (dirs[i].kind == 'P') {
            int ok = mas_search_path(&g_search, dirs[i].value);
            if (g_survey_fn) survey_note(SPIN_SURVEY_PATH, dirs[i].value, ok > 0 ? g_search.dirs[g_search.dir_count - 1].path : ok < 0 ? "already in the window" : 0);
            if (ok == 0) window_absent_add("SearchPath", dirs[i].value);
        } else {
            int ok;
            if (strcasecmp(base_name_of(dirs[i].value), "cmaps.mas") == 0) has_cmaps = 1;
            ok = mas_search_mas(&g_search, dirs[i].value);
            if (g_survey_fn) survey_note(SPIN_SURVEY_MAS, dirs[i].value, ok ? g_search.mas[g_search.mas_count - 1].path : 0);
            if (!ok) window_absent_add("MASFile", dirs[i].value);
        }
    }
    g_win_dir1 = g_search.dir_count;
    g_win_mas1 = g_search.mas_count;
    window_absent_say(veh_path);
    /* The pack's MASFile lines it does not hold (its shared.MAS: Shift Street's, 10 tiny GMTs WCCARBODY.GMT...) after the
       car's lines, not before them: the pack (~Showroom) is the port's, and the game shows the car whole in its series'
       own showroom; before the car's lines, the 6 triangles of that WCCARBODY.GMT took the place of the body of every
       car whose body has that name (PORTING "The showroom picked (port choice)"). They come last for a texture's
       files too (g_win_late, texture_files): a <name>.DDS of theirs never takes the place of the car's <name><ext>. */
    if (left.n) {
        int first = g_search.mas_count;
        pack_mas_left(&left, series_dir);
        if (g_search.mas_count > first) g_win_late = first;
    }
    free(left.v);
    if (variant == VARIANT_RACE && !has_cmaps && g_root[0]) {
        char vrel[96];
        char rel[128];
        vehicles_dir(vrel, sizeof(vrel));
        snprintf(rel, sizeof(rel), "%scmaps.mas", vrel);
        mas_search_mas(&g_search, rel);
    }
}
int g_ps_on, g_ps_every, g_ps_loads;
int g_ps_n[PS_CAUSES];
int g_ps_meshes, g_ps_parts;
char g_ps_list[PS_CAUSES][1600];
PsReq *g_ps_req;
int g_ps_req_n;
int *g_ps_part, g_ps_part_n;

void ps_add(int cause, const char *name, const char *more) {
    char *l = g_ps_list[cause];
    size_t n = strlen(l), cap = sizeof(g_ps_list[0]);
    g_ps_n[cause]++;
    if (n + strlen(name) + (more ? strlen(more) : 0) + 12 < cap) {
        snprintf(l + n, cap - n, " %s%s%s;", name, more ? " " : "", more ? more : "");
    } else if (n + 5 < cap && !strstr(l, " ...")) {
        snprintf(l + n, cap - n, " ...");
    }
}

/* Whether the car's own part of the window (open_window: its GEN's folders and archives) holds, first, a file of that
   name other than the one the window gives (w): another file whose bytes differ (the same archive opened again by the
   car's GEN, or a copy of the same file, is the car's own). */
static int ps_car_holds(const char *name, const MasWhere *w) {
    char path[PATH_CAP];
    uint8_t *a = 0, *b = 0;
    size_t an = 0, bn = 0;
    int k, other = 0, found = 0;
    for (k = g_win_dir0; k < g_win_dir1 && !found; k++) {
        if (find_ci(g_search.dirs[k].path, name, path, sizeof(path))) {
            found = 1;
            if (w->mas >= 0 || strcasecmp(path, w->path) != 0) other = read_file(path, &b, &bn) ? 2 : 1;
        }
    }
    for (k = g_win_mas0; k < g_win_mas1 && !found; k++) {
        if (mas_index_entry(&g_search.mas[k], name)) {
            found = 1;
            if (w->mas < 0 || strcasecmp(g_search.mas[k].path, w->path) != 0) other = mas_index_extract(&g_search.mas[k], name, &b, &bn) ? 2 : 1;
        }
    }
    if (other == 2) {
        int same = 0;
        if (w->mas >= 0 ? mas_index_extract(&g_search.mas[w->mas], name, &a, &an) : read_file(w->path, &a, &an))
            same = an == bn && memcmp(a, b, an) == 0;
        other = !same;
    }
    free(a);
    free(b);
    return other != 0;
}

/* A mesh the showroom draws, before it is read: found nowhere, or given by the showroom's lines (a folder or an archive
   outside the car's part of the window) though the car's own part holds one of that name. */
static void ps_mesh(MeshReq *r) {
    MasWhere w;
    char where[PATH_CAP + 140];
    int car = 0, k;
    g_ps_meshes++;
    if (!mas_search_where(&g_search, r->file, &w)) {
        ps_add(PS_MISSING, r->file, 0);
        r->ps_lost = 1;
        return;
    }
    if (w.mas >= 0) {
        car = w.mas >= g_win_mas0 && w.mas < g_win_mas1;
    } else {
        char dir[PATH_CAP];
        parent_of(w.path, dir, sizeof(dir));
        for (k = 0; k < g_search.dir_count && strcasecmp(g_search.dirs[k].path, dir) != 0; k++) {
        }
        car = k >= g_win_dir0 && k < g_win_dir1;
    }
    if (!car && ps_car_holds(r->file, &w)) {
        snprintf(where, sizeof(where), "(from %s%s%s)", w.path, w.mas >= 0 ? " : " : "", w.member);
        ps_add(PS_TAKEN, r->file, where);
    }
}

/* A mesh found and not read as a GMT. */
static void ps_refused(MeshReq *r) {
    ps_add(PS_REFUSED, r->file, 0);
    r->ps_lost = 1;
}

/* After the load's LOD: each request's mesh, instance and fate, each car part's request, the meshes read without being
   drawn by a Render= (their line's or their instance's), the meshes read that made no part. */
static void ps_census(const MeshReq *reqs, int count, int car_parts) {
    int i, p;
    g_ps_loads++;
    free(g_ps_req);
    free(g_ps_part);
    g_ps_req = count > 0 ? calloc((size_t)count, sizeof(*g_ps_req)) : 0;
    g_ps_req_n = g_ps_req ? count : 0;
    g_ps_part = car_parts > 0 ? malloc((size_t)car_parts * sizeof(int)) : 0;
    g_ps_part_n = g_ps_part ? car_parts : 0;
    for (p = 0; p < g_ps_part_n; p++) g_ps_part[p] = -1;
    for (i = 0; i < count; i++) {
        const MeshReq *r = &reqs[i];
        const char *inst = r->inst >= 0 && r->inst < g_inst_count ? g_inst[r->inst].name : "-";
        if (g_ps_req) {
            str_copy(g_ps_req[i].name, sizeof(g_ps_req[0].name), r->file);
            str_copy(g_ps_req[i].inst, sizeof(g_ps_req[0].inst), inst);
            g_ps_req[i].inst_i = r->inst;
            g_ps_req[i].hide = r->hide;
            g_ps_req[i].lost = r->ps_lost;
        }
        if (r->hide == MESH_OFF_LINE || r->hide == MESH_OFF_INST) {
            char more[40];
            snprintf(more, sizeof(more), "(%s)", inst);
            ps_add(r->hide == MESH_OFF_LINE ? PS_OFF_LINE : PS_OFF_INST, r->file, more);
        }
        if (r->feel_only || r->reg_only) continue;
        if (r->part_end <= r->first_part && !r->ps_lost) ps_add(PS_EMPTY, r->file, "(no part)");
        for (p = r->first_part; p < r->part_end && p < g_ps_part_n; p++) {
            if (g_ps_req) g_ps_part[p] = i;
            g_ps_parts++;
        }
    }
    if (g_win_absent_n) {
        ps_add(PS_ABSENT, g_win_absent, 0);
        g_ps_n[PS_ABSENT] += g_win_absent_n - 1;
    }
}

/* Vertex and index bytes of the current model's buffers (port tool, the "mem" lines). */
static unsigned model_geom_bytes(void) {
    unsigned sum = 0;
    int p;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (!part->vbo) continue;
        sum += (unsigned)part->vcount * (unsigned)rvert_stride(part_rmat(part)) + (unsigned)part->icount * 2u;
    }
    return sum;
}

/* Port tool: the CPU meshes the current model keeps (deformable parts), and the bytes of its buffers vitaGL put in the
   newlib heap. */
static unsigned model_cpu_bytes(void) {
    unsigned sum = 0;
    int p;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        unsigned v = (unsigned)part->vcount;
        if (part->verts) sum += v * 32u;
        if (part->uv4) sum += v * 32u;
        if (part->colors) sum += v * 8u;
        if (part->bump) sum += v * 24u;
        if (part->indices) sum += (unsigned)part->icount * 2u;
    }
    return sum;
}

/* The model's own tables (port tool, the "body N account" lines): the model and its lists (parts, instances, materials,
   images, occlusion boxes, dents), as the heap holds them. */
static unsigned model_table_bytes(const SpinModel *m) {
    size_t n = sizeof(*m) + (size_t)m->part_cap * sizeof(SpinPart) + (size_t)m->inst_cap * sizeof(SpinInstance) +
               (size_t)m->mat_cap * sizeof(SpinMat) + (size_t)(m->frame_cap + m->bf_cap) * sizeof(unsigned) +
               (size_t)m->occ_cap * sizeof(OcclPiece) + (size_t)m->dcar_n * sizeof(DentCar);
    return (unsigned)n;
}

static unsigned model_buf_spill(void) {
    unsigned sum = 0;
    int p;
    for (p = 0; p < g_part_count; p++) sum += buf_heap_bytes(g_parts[p].vbo) + buf_heap_bytes(g_parts[p].ibo);
    return sum;
}

/* A model's textures as the registry counts them: their bytes on the card, or (spill) what vitaGL put of them in the
   newlib heap (a texture it shares with another model counts in both). */
static unsigned model_reg_sum(const SpinModel *m, int spill) {
    unsigned sum = 0;
    int t, r;
    load_lock(LOCK_TEX_REGISTRY);
    for (t = 0; t < m->texture_count; t++) {
        for (r = 0; r < g_reg_count; r++) {
            if (g_reg[r].tex == m->textures[t]) {
                sum += spill ? g_reg[r].spill : g_reg[r].bytes;
                break;
            }
        }
    }
    load_unlock(LOCK_TEX_REGISTRY);
    return sum;
}

/* Texture bytes of the current model that vitaGL put in the newlib heap. */
static unsigned model_tex_spill(void) {
    return model_reg_sum(g_m, 1);
}

/* Texture bytes the current model holds. */
static unsigned model_tex_bytes(void) {
    return model_reg_sum(g_m, 0);
}

/* LOD of the loaded meshes (spec_modeles_voiture 3.5): the meshes of each instance are walked in file order; where
   one's LODOut meets the next one's LODIn (within 1e-4), the first is stretched by 1.0001 and the next takes the same
   LOD reference, the distance measured from the same centre, so the change leaves no gap. Then each part gets its
   mesh's range and centre. */
static void lod_chains(MeshReq *reqs, int count) {
    int i, j, p;
    for (i = 0; i < count; i++) {
        if (reqs[i].part_end <= reqs[i].first_part) continue;
        for (j = i + 1; j < count; j++) {
            if (reqs[j].inst == reqs[i].inst && reqs[j].part_end > reqs[j].first_part) break;
        }
        if (j < count && fabsf(reqs[i].lod_out - reqs[j].lod_in) <= 1e-4f) {
            reqs[i].lod_out *= 1.0001f;
            memcpy(reqs[j].centre, reqs[i].centre, sizeof(reqs[j].centre));
        }
    }
    for (i = 0; i < count; i++) {
        for (p = reqs[i].first_part; p < reqs[i].part_end; p++) {
            g_parts[p].lod_in = reqs[i].lod_in;
            g_parts[p].lod_out = reqs[i].lod_out;
            memcpy(g_parts[p].lod_c, reqs[i].centre, sizeof(g_parts[p].lod_c));
        }
    }
}

/* ~Compound Tyre Meshes (port.h; spec_modeles_voiture 3.10): the tyres a mod writes one per compound for a third-party
   plugin, in the tyre instances (LFTIRE..RRTIRE). A line of such an instance with parts the GEN draws. */
static int compound_tyre_line(const MeshReq *r) {
    return r->hide == MESH_DRAWN && r->part_end > r->first_part && g_parts[r->first_part].corner >= 1 &&
           g_parts[r->first_part].corner <= 4;
}

/* A compound's tyre written for the plugin: its LODIn raised by CMP_LOD_RAISE over a range that holds a distance once the
   raise is taken off (the game never draws it: LODOut not past LODIn). */
static int raised_line(const MeshReq *r) {
    return r->lod_in >= CMP_LOD_RAISE && r->lod_in - CMP_LOD_RAISE < r->lod_out;
}

/* A run of lines of one tyre instance: one mesh, raised or not, its lines at[from] to at[from + n - 1]. */
typedef struct TyreRun {
    int from, n, raised;
} TyreRun;
#define TYRE_LINES 256 /* the lines of a tyre instance looked at; one with more is left as the GEN draws it */
#define TYRE_RUNS 32

/* The first compound's tyre when the GEN draws it: the run just before the first raised one, not raised, of as many
   lines, each line's range that of the raised run's with the raise taken off (Shift Street's F1 2014 <OPTION>). */
static int drawn_first_run(const MeshReq *reqs, const int *at, const TyreRun *a, const TyreRun *b) {
    int k;
    if (a->raised || a->n != b->n) return 0;
    for (k = 0; k < a->n; k++) {
        const MeshReq *x = &reqs[at[a->from + k]], *y = &reqs[at[b->from + k]];
        if (fabsf(x->lod_in - (y->lod_in - CMP_LOD_RAISE)) > 1e-3f || fabsf(x->lod_out - y->lod_out) > 1e-3f) return 0;
    }
    return 1;
}

/* Each part of a run: its compound, the instance's count of them and its range while that compound is mounted, the
   levels of the run chained as lod_chains chains an instance's (a LODOut that meets the next level's LODIn stretched by
   1.0001, the next level measured from the same centre). */
static void mark_tyre_run(MeshReq *reqs, const int *at, const TyreRun *run, int compound, int compounds) {
    float raise = run->raised ? CMP_LOD_RAISE : 0.0f;
    int k, p;
    for (k = 0; k < run->n; k++) {
        MeshReq *r = &reqs[at[run->from + k]];
        float in = r->lod_in - raise, out = r->lod_out;
        if (k + 1 < run->n && fabsf(out - (reqs[at[run->from + k + 1]].lod_in - raise)) <= 1e-4f) {
            out *= 1.0001f;
            if (run->raised) memcpy(reqs[at[run->from + k + 1]].centre, r->centre, sizeof(r->centre));
        }
        for (p = r->first_part; p < r->part_end; p++) {
            g_parts[p].cmp = (uint8_t)(1 + compound);
            g_parts[p].cmp_n = (uint8_t)compounds;
            g_parts[p].cmp_in = in;
            g_parts[p].cmp_out = out;
        }
    }
}

/* The compound tyres of each tyre instance (before lod_chains: the lines' ranges as written). Its lines in file order
   make runs of one mesh; the raised runs are the compounds' tyres in the order of the car's TBC, the first compound's
   the run just before them when the GEN draws it (drawn_first_run), else the first raised run. The game's own ranges
   stay as they are: the port's choice reads cmp at each frame (part_lod_range). */
static void compound_tyres(MeshReq *reqs, int count) {
    uint8_t *seen;
    int i;
    if (g_inst_count <= 0) return;
    seen = xmalloc((size_t)g_inst_count);
    memset(seen, 0, (size_t)g_inst_count);
    for (i = 0; i < count; i++) {
        TyreRun run[TYRE_RUNS];
        int at[TYRE_LINES], n = 0, runs = 0, base = -1, compounds = 0, j, k;
        if (!compound_tyre_line(&reqs[i]) || reqs[i].inst < 0 || reqs[i].inst >= g_inst_count || seen[reqs[i].inst]) continue;
        seen[reqs[i].inst] = 1;
        for (j = i; j < count && n <= TYRE_LINES; j++) {
            if (reqs[j].inst != reqs[i].inst || !compound_tyre_line(&reqs[j])) continue;
            if (n < TYRE_LINES) at[n] = j;
            n++;
        }
        if (n > TYRE_LINES) continue;
        for (j = 0; j < n; j++) {
            const MeshReq *r = &reqs[at[j]];
            TyreRun *last = runs > 0 ? &run[runs - 1] : 0;
            if (last && last->raised == raised_line(r) && strcasecmp(reqs[at[last->from]].file, r->file) == 0) last->n++;
            else if (runs == TYRE_RUNS) break;
            else run[runs++] = (TyreRun){.from = j, .n = 1, .raised = raised_line(r)};
        }
        if (j < n) continue;
        for (k = 0; k < runs && base < 0; k++) {
            if (run[k].raised) base = k > 0 && drawn_first_run(reqs, at, &run[k - 1], &run[k]) ? k - 1 : k;
        }
        if (base < 0) continue;
        for (k = base; k < runs; k++) compounds += k == base || run[k].raised;
        for (k = base, j = 0; k < runs; k++) {
            if (k == base || run[k].raised) mark_tyre_run(reqs, at, &run[k], j++, compounds);
        }
    }
    free(seen);
}

/* The feeler generation's directions (spin.h, SpinFeelShape; the constants of the AI's preparation). */
static const float k_feel_dir[SPIN_FEEL_DIRS][3] = {
    {1.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 1.0f},
    {-0.1f, 1.0f, 0.0f}, {0.1f, 1.0f, 0.0f}, {-0.5f, 1.0f, -0.1f}, {0.5f, 1.0f, -0.1f},
    {-0.1f, 1.0f, 0.8f}, {0.1f, 1.0f, 0.8f}, {-0.5f, 1.0f, 0.8f}, {0.5f, 1.0f, 0.8f},
};

/* While a race model loads: for each instance the generation reads and each mark 0..4 of its meshes, the support points
   so far and their reach along their direction, and the root's box. */
typedef struct FeelAcc {
    int n[FEEL_ROLES][5];
    double reach[FEEL_ROLES][5][SPIN_FEEL_DIRS];
    float pt[FEEL_ROLES][5][SPIN_FEEL_DIRS][3];
    float lo[5][3], hi[5][3];
} FeelAcc;
static FeelAcc g_feel;

static void feel_begin(void) {
    int i;
    memset(&g_feel, 0, sizeof(g_feel));
    /* Each instance's role (g_feel_role, as many as the instances: inst_scratch_room). */
    for (i = 0; i < g_inst_count; i++) g_feel_role[i] = (signed char)feel_role(i);
}

/* The directions an instance is asked along: the root all of them; a tyre its corner's; FWING the front corners';
   RWING the top rear ones. */
static int feel_dir_used(int role, int k) {
    if (role == FEEL_ROOT) return 1;
    if (role < FEEL_FWING) return k == role - FEEL_TYRE0;
    if (role == FEEL_FWING) return k < 2;
    return k >= 8;
}

/* One mesh of a race model, in file order, with its mark in its instance's list (mesh_mark). */
static void feel_mesh(const MeshReq *r, const GmtMesh *mesh) {
    FeelAcc *a = &g_feel;
    int role = r->inst >= 0 && r->inst < g_inst_count ? g_feel_role[r->inst] : -1;
    int mark, p, v, k;
    if (role < 0) return;
    if ((mark = mesh_mark(r)) < 0) return;
    if (!a->n[role][mark]) {
        /* A support point starts at the instance's origin: the model's for the root and the wings, the tyre's centre
           (its instance is centred on its meshes' box), where every direction has a vertex beyond. */
        for (k = 0; k < SPIN_FEEL_DIRS; k++) a->reach[role][mark][k] = role >= FEEL_TYRE0 && role < FEEL_FWING ? -DBL_MAX : 0.0;
        if (role == FEEL_ROOT) {
            for (k = 0; k < 3; k++) {
                a->lo[mark][k] = FLT_MAX;
                a->hi[mark][k] = -FLT_MAX;
            }
        }
    }
    a->n[role][mark]++;
    for (p = 0; p < mesh->prim_count; p++) {
        const GmtPrim *prim = &mesh->prims[p];
        if (!prim->verts) continue;
        for (v = 0; v < prim->vcount; v++) {
            const float *s = prim->verts + (size_t)v * 8;
            if (role == FEEL_ROOT) {
                for (k = 0; k < 3; k++) {
                    if (s[k] < a->lo[mark][k]) a->lo[mark][k] = s[k];
                    if (s[k] > a->hi[mark][k]) a->hi[mark][k] = s[k];
                }
            }
            for (k = 0; k < SPIN_FEEL_DIRS; k++) {
                const float *e = k_feel_dir[k];
                double d;
                if (!feel_dir_used(role, k)) continue;
                d = (double)e[2] * s[2] + (double)e[1] * s[1] + (double)e[0] * s[0];
                if (d > a->reach[role][mark][k]) {
                    a->reach[role][mark][k] = d;
                    memcpy(a->pt[role][mark][k], s, 3 * sizeof(float));
                }
            }
        }
    }
}

/* The model's shape: each instance's meshes of its best mark only. */
static void feel_end(SpinFeelShape *out) {
    FeelAcc *a = &g_feel;
    int best[FEEL_ROLES], role, m, k;
    memset(out, 0, sizeof(*out));
    for (role = 0; role < FEEL_ROLES; role++) {
        best[role] = -1;
        for (m = 4; m >= 0 && best[role] < 0; m--) {
            if (a->n[role][m]) best[role] = m;
        }
    }
    if (best[FEEL_ROOT] < 0) return;
    m = best[FEEL_ROOT];
    out->ok = 1;
    memcpy(out->lo, a->lo[m], sizeof(out->lo));
    memcpy(out->hi, a->hi[m], sizeof(out->hi));
    memcpy(out->body, a->pt[FEEL_ROOT][m], sizeof(out->body));
    memcpy(out->body_reach, a->reach[FEEL_ROOT][m], sizeof(out->body_reach));
    for (k = 0; k < 4; k++) {
        m = best[FEEL_TYRE0 + k];
        out->tyre_on[k] = m >= 0;
        if (m >= 0) memcpy(out->tyre[k], a->pt[FEEL_TYRE0 + k][m][k], sizeof(out->tyre[k]));
    }
    if ((m = best[FEEL_FWING]) >= 0) {
        out->fwing_on = 1;
        memcpy(out->fwing, a->pt[FEEL_FWING][m], sizeof(out->fwing));
    }
    if ((m = best[FEEL_RWING]) >= 0) {
        out->rwing_on = 1;
        memcpy(out->rwing, a->pt[FEEL_RWING][m][8], sizeof(out->rwing));
        memcpy(out->rwing_reach, &a->reach[FEEL_RWING][m][8], sizeof(out->rwing_reach));
    }
}

/* Whether a race model's mesh belongs to its collision hull: CollTarget=True in the root instance SLOT<ID> (spec_contact
   16.2: the game tests the root's own meshes only, drawn or not, whatever their LOD). */
static int hull_wanted(const MeshReq *r) {
    return g_variant == VARIANT_RACE && r->coll && r->inst >= 0 && r->inst < g_inst_count && g_feel_role[r->inst] == FEEL_ROOT;
}

/* One mesh of the collision hull: its primitives' vertices, then its triangles in the order the game tests them, the
   mesh's own list (the file's, GmtMesh.tris), else its primitives' lists in order. */
static void hull_mesh(const GmtMesh *mesh) {
    SpinModel *m = g_m;
    int n = 0, nv = 0, p, t, k, at, *base;
    for (p = 0; p < mesh->prim_count; p++) {
        if (!mesh->prims[p].verts) continue;
        nv += mesh->prims[p].vcount;
        if (!mesh->tris && mesh->prims[p].indices) n += mesh->prims[p].icount / 3;
    }
    if (mesh->tris) n = mesh->tri_count;
    if (n <= 0 || nv <= 0) return;
    if (m->hull_vn + nv > m->hull_vroom) {
        int room = m->hull_vn + nv + 256;
        float *v = realloc(m->hull_v, (size_t)room * 3 * sizeof(float));
        if (!v) return;
        m->hull_v = v;
        m->hull_vroom = room;
    }
    if (m->hull_n + n > m->hull_room) {
        int room = m->hull_n + n + 256;
        int *i = realloc(m->hull_i, (size_t)room * 3 * sizeof(int));
        if (!i) return;
        m->hull_i = i;
        m->hull_room = room;
    }
    if (m->hull_meshes + 1 > m->hull_mroom) {
        int room = m->hull_meshes + 8;
        int *e = realloc(m->hull_mend, (size_t)room * sizeof(int));
        if (!e) return;
        m->hull_mend = e;
        m->hull_mroom = room;
    }
    /* Each primitive's first vertex in the hull (as many as the mesh has, gmt.h). */
    base = malloc((size_t)mesh->prim_count * sizeof(int));
    if (!base) return;
    for (p = 0; p < mesh->prim_count; p++) {
        const GmtPrim *pr = &mesh->prims[p];
        base[p] = m->hull_vn;
        if (!pr->verts) continue;
        for (k = 0; k < pr->vcount; k++) memcpy(m->hull_v + (size_t)(m->hull_vn + k) * 3, pr->verts + (size_t)k * 8, 3 * sizeof(float));
        m->hull_vn += pr->vcount;
    }
    at = m->hull_n;
    if (mesh->tris) {
        for (t = 0; t < mesh->tri_count; t++) {
            const GmtTri *tr = &mesh->tris[t];
            for (k = 0; k < 3; k++) m->hull_i[(size_t)at * 3 + k] = base[tr->prim] + tr->v[k];
            at++;
        }
    } else {
        for (p = 0; p < mesh->prim_count; p++) {
            const GmtPrim *pr = &mesh->prims[p];
            if (!pr->verts || !pr->indices) continue;
            for (t = 0; t + 2 < pr->icount; t += 3) {
                for (k = 0; k < 3; k++) m->hull_i[(size_t)at * 3 + k] = base[p] + pr->indices[t + k];
                at++;
            }
        }
    }
    free(base);
    m->hull_n = at;
    m->hull_mend[m->hull_meshes++] = at;
}

/* The showroom uses the VEH Spinner GEN; driving uses the Graphics GEN, which carries the lamp glows,
   disc glows, headlight projector and the instance names the damage file refers to. */
static int scn_body(const char *path);

/* A model's load, timed for the texture cache's line of log.txt. */
static int load_vehicle(const char *veh_path, const SpinUpgradePick *picks, int pick_count, int variant) {
    uint64_t t0 = thread_now_us();
    int ok;
    /* One model is made at a time: on the main thread, the load thread's model finished first and none taken
       meanwhile (spin_async.c). */
    async_loads_hold();
    /* Its files read ahead (spin_plans.c) and its plan recorded; a model of a field being planted completes it with
       its textures (bodies_finish). */
    plan_record_begin(veh_path, variant);
    ok = load_vehicle_do(veh_path, picks, pick_count, variant);
    plan_record_end(ok, !g_m->defer);
    texcache_note_model(thread_now_us() - t0, 1);
    async_loads_release();
    return ok;
}

static int load_vehicle_do(const char *veh_path, const SpinUpgradePick *picks, int pick_count, int variant) {
    int was, ok, race = variant == VARIANT_RACE;
    g_cat_tex = !race ? GLM_SHOWROOM : g_body_load ? GLM_OPP_TEX : GLM_PLAYER_TEX;
    g_cat_geo = !race ? GLM_SHOWROOM : g_body_load ? GLM_OPP_GEO : GLM_PLAYER_GEO;
    was = glview_mem_category(g_cat_tex);
    g_want_n = 0;
    if (race && !g_body_load) g_auto_opp = 0;
    g_ld_dirs.n = g_ld_reqs.n = g_ld_defs.n = 0;
    ok = load_vehicle_run(veh_path, picks, pick_count, variant);
    /* The model's lists are complete: cut to their size (no part, instance, material or image is added after a load). */
    LIST_FIT(g_m->parts, g_m->part_cap, g_part_count);
    LIST_FIT(g_m->inst, g_m->inst_cap, g_inst_count);
    LIST_FIT(g_m->mats, g_m->mat_cap, g_mat_count);
    LIST_FIT(g_m->frame_tex, g_m->frame_cap, g_m->frame_used);
    LIST_FIT(g_m->bf_tex, g_m->bf_cap, g_m->bf_used);
    free(g_ld_dirs.v);
    free(g_ld_reqs.v);
    free(g_ld_defs.v);
    memset(&g_ld_dirs, 0, sizeof(g_ld_dirs));
    memset(&g_ld_reqs, 0, sizeof(g_ld_reqs));
    memset(&g_ld_defs, 0, sizeof(g_ld_defs));
    g_want_n = 0;
    if (race && !g_body_load) {
        glview_budget_done(GLM_PLAYER_GEO);
        glview_budget_done(GLM_PLAYER_TEX);
    }
    glview_mem_category(was);
    return ok;
}

/* The VEH's keys the model's load reads, the first of each. */
typedef struct VehKeys {
    char spinner[96], graphics[96], upgrades[96], hdv[96], cockpit[96];
} VehKeys;

/* The VEH's lines: its GEN files, its upgrades, its physics, its cockpit, and the game's GenString. */
static void read_veh_keys(uint8_t *text, VehKeys *keys) {
    const char *cursor = (char *)text;
    while (*cursor) {
        char line[256];
        cursor = next_line(cursor, line, sizeof(line));
        if (comment_line(line)) {
            continue;
        }
        if (!keys->spinner[0]) veh_key(line, "Spinner", keys->spinner, sizeof(keys->spinner));
        if (!keys->graphics[0]) veh_key(line, "Graphics", keys->graphics, sizeof(keys->graphics));
        if (!keys->upgrades[0]) veh_key(line, "Upgrades", keys->upgrades, sizeof(keys->upgrades));
        if (!keys->hdv[0]) veh_key(line, "HDVehicle", keys->hdv, sizeof(keys->hdv));
        if (!g_genstring[0]) veh_key(line, "GenString", g_genstring, sizeof(g_genstring));
        if (!keys->cockpit[0]) veh_key(line, "Cockpit", keys->cockpit, sizeof(keys->cockpit));
    }
}

/* The GEN's mode and the mips its textures skip, for the race model (the player's or an opponent's) or the
   showroom's. */
static void gen_detail(GenCtx *ctx, int variant, int spinner_own, uint8_t *text) {
    if (variant == VARIANT_RACE) {
        int detail = g_body_load ? (int)settings_value("Opponent Detail", 1.0f) : (int)settings_value("Player Detail", 3.0f);
        ctx->mode = GEN_LOW + (detail < 0 ? 0 : detail > 3 ? 3 : detail);
        ctx->dash_high = !g_body_load;
        g_tex_skip = 3 - (g_body_load ? texture_level("Opponent Detail", "Opponent Texture Override", 1.0f)
                                      : texture_level("Player Detail", "Player Texture Override", 3.0f));
    } else {
        g_tex_skip = settings_texture_skip();
        if (spinner_own) {
            ctx->mode = GEN_SPIN;
        } else {
            ctx->mode = has_text_ci((char *)text, "<SPIN>") || has_text_ci((char *)text, "<NOTSPIN>") ? GEN_SPIN : GEN_MAX;
        }
    }
}

/* The block the track keeps for big files (track_build.c track_scratch_alloc): the main thread's alone. A model loaded on
   its own thread (spin.h spin_body_ask) takes the heap; its blocks are freed the same way (track_scratch_free takes
   both kinds). */
typedef void *(*BlockAlloc)(size_t bytes);

static BlockAlloc big_block_alloc(void) {
    return load_thread() ? 0 : track_scratch_alloc;
}

/* One mesh of the GEN read: its GMT, its pose, its parts, its materials. */
static void load_request(int i, int variant, GmtMesh *mesh, int *aux_count) {
    uint8_t *owned = 0;
    size_t bytes_size = 0;
    MeshReq *r = &g_ld_reqs.v[i];
    r->first_part = r->part_end = g_part_count;
    if (g_ps_on && !load_thread() && !r->feel_only && !r->reg_only) ps_mesh(r);
    /* Port load peak: a big GMT is read into the block the track keeps for it (track_scratch_alloc), and the file
       goes as soon as it is parsed, before its meshes join the model. */
    uint64_t t0 = thread_now_us(), t1;
    owned = mas_search_read_alloc(&g_search, r->file, &bytes_size, big_block_alloc(), track_scratch_free);
    if (owned || pull_named(r->file, &owned, &bytes_size)) {
        /* A file of the track's block stays whole; one of the heap may be cut as it is read (~Mesh File Shrink:
           RallyWorld's safety car body, 25.6 MiB, at the start of a race). */
        int parsed, hull = hull_wanted(r), scratch = track_scratch_holds(owned), light = LIGHT_NONE;
        t1 = thread_now_us();
        g_lt.mesh_read += t1 - t0;
        t0 = t1;
        /* An opponent model keeps none of its meshes' arrays once they are in the GPU's buffers: they come from
           that block too. The player's deformable pieces keep theirs for the session: from the heap. A mesh of the
           collision hull is game geometry: its own triangle list is read (the order the game tests it in). */
        gmt_set_allocator(g_body_load ? big_block_alloc() : 0, track_scratch_free);
        if (hull) gmt_need_geometry(1);
        wf_keep_mesh(r, owned, bytes_size);
        parsed = scratch ? gmt_parse_full_owned(owned, bytes_size, mesh) : gmt_parse_full_heap(&owned, bytes_size, mesh);
        if (hull) gmt_need_geometry(0);
        gmt_set_allocator(0, track_scratch_free);
        t1 = thread_now_us();
        g_lt.mesh_parse += t1 - t0;
        t0 = t1;
        if (!parsed && g_ps_on && !r->feel_only && !r->reg_only) ps_refused(r);
        g_adopt_lay = 0;
        if (parsed && r->blk >= 0 && r->blk < g_blk_n && !g_blk[r->blk].dropped) {
            /* Where the game draws it: in its instance's pose (gen_poses); the move kept for the drawing (lay_add). */
            float lay[12];
            float moved = gmt_layout(mesh, g_blk[r->blk].target, lay);
            if (moved > 0.001f) {
                g_adopt_lay = lay_add(lay);
                if (g_pose_moved < POSE_LIST) {
                    str_copy(g_pose_list[g_pose_moved].mesh, sizeof(g_pose_list[0].mesh), r->file);
                    str_copy(g_pose_list[g_pose_moved].inst, sizeof(g_pose_list[0].inst), r->inst >= 0 ? g_inst[r->inst].name : "-");
                    g_pose_list[g_pose_moved].moved = moved;
                }
                g_pose_moved++;
                if (moved > g_pose_most) {
                    g_pose_most = moved;
                    str_copy(g_pose_most_mesh, sizeof(g_pose_most_mesh), r->file);
                }
            }
        }
        if (parsed && hull) hull_mesh(mesh);
        track_scratch_free(owned);
        owned = 0;
        if (parsed) {
            /* Without LODIn / LODOut on its line the mesh keeps its GMT's own (spec_modeles_voiture 3.5). */
            if (!r->has_in) r->lod_in = mesh->lod_in;
            if (!r->has_out) r->lod_out = mesh->lod_out;
            /* Its name is its MeshFile's (spec_modeles_voiture 4.1), and a lamp's glow is the first mesh of its
               instance with the glow's name, drawn or not (mesh_light). */
            gmt_mesh_name(mesh, r->file);
            light = mesh_light(r->inst, mesh->name);
            /* The feeler generation reads the meshes of its instances, drawn or not (SpinFeelShape); a mesh read for
               it only goes now. */
            /* A mesh the game keeps without drawing it: its materials registered by name, in the GEN's order. */
            if (r->reg) {
                /* (not drawn: left out of the cars' count of GMTs taking an earlier definition, and of matsurvey's) */
                int sv = g_sv_on;
                g_sv_on = 0;
                matreg_mesh(mesh, &g_m->matreg);
                g_sv_on = sv;
                /* its textures created as the game creates them (tex_kind_mesh) */
                if (r->feel_only || r->reg_only) tex_kind_mesh(mesh, 0);
            }
            if (variant == VARIANT_RACE && !r->reg_only) {
                feel_mesh(r, mesh);
                piece_list(r, mesh);
            }
            /* The instance's pose, a piece's own vertices (not a ShadowObject's mesh). */
            if (variant == VARIANT_RACE && !r->shadow && !r->reg_only) piece_mesh(r->inst, mesh);
            /* The shadow's own mesh (a ShadowObject whose shadow is made, or a caster not drawn: Render=False):
               kept apart, for its map alone. */
            if (r->cast && r->feel_only && (variant != VARIANT_RACE || shadow_made(r->inst))) shadow_mesh_add(r, mesh);
            if (r->feel_only || r->reg_only) parsed = 0;
        }
        if (parsed) {
            int first = g_part_count;
            int corner = game_corner(r);
            int by_token = corner_of(r->token);
            int aux = !corner && r->inst >= 0 && (*aux_count) < 8 ? aux_tyre_corner(g_inst[r->inst].name) : 0;
            /* The scene's one registry of materials by name (spec_materiaux_textures 1): the track, loaded first,
               and the cars loaded before keep their definition of a name. */
            if (matreg_mesh(mesh, &g_m->matreg)) g_matreg_taken++;
            tex_kind_mesh(mesh, 1);
            adopt_mesh(mesh, r->inst, light, r->lod_in, r->lod_out);
            wf_name_mesh(r->file);
            wf_glass_mark(r->file, first);
            wf_split(r, first);
            r->part_end = g_part_count;
            {
                int rp;
                for (rp = first; rp < g_part_count; rp++) g_parts[rp].reflect = r->reflect;
            }
            if (g_part_count > first) {
                memcpy(r->centre, g_parts[first].lod_c, sizeof(r->centre));
            }
            {
                /* Shadows: a drawn mesh that casts (its shadow made: a track's scene follows the PLR, the showroom's
                   has every shadow, spec_ombres 2.4), one that receives. */
                int casts = r->cast == 1 && (variant != VARIANT_RACE || shadow_made(r->inst)), p;
                int top = r->inst, guard = 0;
                while (top >= 0 && top < g_inst_count && g_inst[top].parent >= 0 && guard++ < g_inst_count) top = g_inst[top].parent;
                for (p = first; p < g_part_count; p++) {
                    g_parts[p].cast = (uint8_t)casts;
                    g_parts[p].recv = r->recv;
                    /* The lists hold top instances (spec_ombres 1.3): a car's receiving meshes are in the moving
                       list when its top instance is Moveable (every installed spinner GEN's SLOT<ID>). */
                    g_parts[p].recv_mobile = (uint8_t)(top >= 0 && top < g_inst_count && g_inst[top].moveable);
                }
                if (casts && g_part_count > first) model_shadow(r, g_parts[first].mesh_c, g_parts[first].mesh_r);
            }
            if (aux) {
                if (!g_inst[r->inst].aux_corner) (*aux_count)++;
                g_inst[r->inst].aux_corner = aux;
                mark_corner(first, aux, 0, 0);
            } else {
                mark_corner(first, corner, corner >= 1 && corner <= 4 && by_token >= 1 && by_token <= 4, 1);
            }
            if (r->inst >= 0 && strcasecmp(g_inst[r->inst].name, "WHEEL") == 0 && !g_steer_pivot_found) {
                steering_pivot(mesh, first);
            }
            if (r->inst >= 0) wiper_pivot(mesh, first, r->inst, r->blk);
        }
        gmt_free(mesh);
        g_lt.mesh_adopt += thread_now_us() - t0;
    } else {
        g_lt.mesh_read += thread_now_us() - t0;
    }
    free(owned);
    peak_watch(r->file, bytes_size);
}

/* The log of the meshes laid out in their instance's pose. */
static void log_poses(void) {
    char pl[160];
    snprintf(pl, sizeof(pl), "spin: %d meshes laid out in their instance's pose (gen_poses), the largest move %.3f m (%s)", g_pose_moved,
             g_pose_most, g_pose_most_mesh);
    glview_log(pl);
}

/* The car's generic materials closed and logged. */
static void log_car_materials(void) {
    /* The car's generic materials renamed after its load (spec_materiaux_textures 1.2): shared inside the car,
       never by the next one. The game's suffix is the car's slot; the port's, its loads' count. */
    static int car_tag;
    char line[220];
    matreg_car_end(++car_tag);
    matreg_line(line, sizeof(line));
    glview_log(line);
    snprintf(line, sizeof(line), "materials: car models so far: %u GMT with a material read before, %u maps the track made first",
             g_matreg_taken, g_track_taken);
    glview_log(line);
}

/* Adds the time since *t to *slot and starts the next step's there (the "load" line's steps, g_lt). */
static void lt_step(uint64_t *slot, uint64_t *t) {
    uint64_t now = thread_now_us();
    *slot += now - *t;
    *t = now;
}

/* The parts' measures and the race model's tables read on its CPU meshes, then the parts' upload. */
static void prepare_parts(int car_parts, int variant, const char *hdv, const char *veh_path) {
    uint64_t t = thread_now_us();
    wf_end();
    classify_instances();
    wf_views();
    wf_arms(1);
    wf_both_sides();
    lamp_pairs();
    measure();
    projector_lamps();
    g_car_count = car_parts;
    if (variant == VARIANT_RACE) {
        load_hdv(hdv);
        resolve_discs();
        apply_activation();
        /* spec_circuits 11.4: the suspension pulled with the wheels (its CPU vertices are read before the upload). */
        susp_prepare();
        /* The deformation's tables (spec_deformation): the player's model always; an opponent model with ~Deform AI
           Cars (its deformable meshes kept on the CPU, a port choice of memory). The cars' lists done again on the
           model's new meshes. */
        if (!g_body_load || load_port_on(PORT_DEFORM_AI_CARS)) {
            dent_prepare();
            /* The port's soft pieces (~Soft Pieces, ~Part Torn Off By The Air): their groups, their parts cut by panel
               (the deformation's tables then made again on the parts cut), each vertex's panels, the CPU meshes they
               need kept. */
            if (soft_prepare(1)) {
                dent_prepare();
                soft_prepare(0);
            }
        }
        dent_reload();
        car_kind_measure(veh_path);
        /* ~Part Needs A Support: what rests on what (the CPU meshes, before the upload). */
        support_prepare();
        /* ~Rain Car Wetness: each vertex's exposure to the rain (its CPU meshes, before the upload). */
        rain_expo_prepare(veh_path);
        /* ~Rain Wipers: the surface each turned piece wipes, measured on the piece's own vertices (its CPU meshes,
           before the upload frees them: rain_own_wipers). */
        rain_own_wipers();
    }
    lt_step(&g_lt.measure, &t);
    upload_parts();
    lt_step(&g_lt.upload, &t);
}

/* The model's textures planned and bound, or kept for later for a model of the field being planted. */
static void bind_textures(const char *veh_path, int car_parts) {
    const char *slash = strrchr(veh_path, '/');
    if (g_body_load && g_defer_on && car_parts > 0 && !load_thread()) {
        /* A model of the field being planted: its textures wait for the other models' geometry (bodies_finish). One
           made on the models' load thread binds its own now (the field is planted on the main thread). */
        defer_save(slash ? slash + 1 : veh_path);
    } else {
        int add;
        read_ahead_textures();
        add = plan_textures(0, slash ? slash + 1 : veh_path);
        g_tex_skip += add;
        if (g_body_load && add > g_auto_opp) g_auto_opp = add;
        bind_wants();
        bind_pending(0);
        late_kept_line();
        mas_search_free(&g_search);
    }
}

/* The status line of the model loaded. */
static void load_status(int variant, int car_parts) {
    int i;
    if (variant == VARIANT_RACE) {
        int feel_only = 0;
        for (i = 0; i < g_ld_reqs.n; i++) feel_only += g_ld_reqs.v[i].feel_only;
        snprintf(g_spin_status, sizeof(g_spin_status), "car: %d meshes %d pieces %d textures, %d instances, deform %d, tex %u/%u KiB",
                 g_ld_reqs.n - feel_only, g_car_count, g_texture_count, g_inst_count, g_deform_count, model_tex_bytes() / 1024u,
                 g_tex_total / 1024u);
    } else {
        snprintf(g_spin_status, sizeof(g_spin_status), "spinner: %d meshes %d pieces %d textures, showroom %d", g_ld_reqs.n, car_parts, g_texture_count, g_part_count - car_parts);
    }
}

static int load_vehicle_run(const char *veh_path, const SpinUpgradePick *picks, int pick_count, int variant) {
    VehKeys keys = {0};
    char path[PATH_CAP];
    static GmtMesh mesh;
    uint8_t *text = 0;
    size_t text_size = 0;
    int car_parts;
    int spinner_own = 0;
    int found;
    int aux_count = 0;
    int i;
    GenCtx ctx;
    uint64_t t = thread_now_us();
    parent_of(veh_path, g_veh_dir, sizeof(g_veh_dir));
    g_variant = variant;
    peak_sync();
    default_view();
    find_root();
    shaders_init(g_root);
    memset(&ctx, 0, sizeof(ctx));
    vehicles_dir(ctx.vehdir, sizeof(ctx.vehdir));
    dir_token(g_veh_dir, ctx.teamdir, sizeof(ctx.teamdir));
    g_genstring[0] = 0;
    if (!read_file(veh_path, &text, &text_size)) {
        str_copy(g_spin_status, sizeof(g_spin_status), "spinner: veh unreadable");
        return 0;
    }
    read_veh_keys(text, &keys);
    /* An opponent body takes its paint from the AI drawn with it (ghost_set). */
    if (!g_body_load) {
        player_livery((char *)text);
    }
    free(text);
    text = 0;
    load_cockpit_info(veh_path, keys.cockpit, variant == VARIANT_RACE);
    if (veh_ref(keys.upgrades, ".ini", path, sizeof(path))) parse_upgrade_defs(path, &g_ld_defs, picks, pick_count);
    /* Same fallback as the game: a missing spinner GEN falls back to the vehicle's normal GEN. A scene file given for a
       body (the multiplayer's temporary vehicle) is its own. */
    if (scn_body(veh_path)) {
        str_copy(path, sizeof(path), veh_path);
        found = 1;
    } else if (variant == VARIANT_RACE) {
        found = veh_ref(keys.graphics, ".gen", path, sizeof(path)) || veh_ref(keys.spinner, ".gen", path, sizeof(path));
    } else {
        spinner_own = keys.spinner[0] && strcasecmp(keys.spinner, keys.graphics) != 0 && veh_ref(keys.spinner, ".gen", path, sizeof(path));
        found = spinner_own || veh_ref(keys.spinner, ".gen", path, sizeof(path)) || veh_ref(keys.graphics, ".gen", path, sizeof(path));
    }
    if (!found) {
        str_copy(g_spin_status, sizeof(g_spin_status), "spinner: gen not found");
        return 0;
    }
    str_copy(g_m->graphics, sizeof(g_m->graphics), path);
    if (!read_file(path, &text, &text_size)) {
        str_copy(g_spin_status, sizeof(g_spin_status), "spinner: gen unreadable");
        return 0;
    }
    ctx.defs = g_ld_defs.v;
    ctx.def_count = g_ld_defs.n;
    /* Race models: the local player's car follows "Player Detail" (0..3 = LOW..MAX) with the high-detail dash, an
       opponent "Opponent Detail" with the low-detail dash (spec_cameras 5.2.3). Mips skipped on its textures: 3 - the
       texture level; the showroom keeps the global Texture Detail (spec_cameras 5.2.4). The showroom expands a separate
       spinner GEN in spin mode; a GEN shared with the race model is in spin mode only when it is written for it
       (<SPIN>/<NOTSPIN>), else at MAX detail. */
    gen_detail(&ctx, variant, spinner_own, text);
    parse_gen((char *)text, &ctx, &g_ld_reqs, &g_ld_dirs);
    /* The model's wiper file (~Wiper Files): read, its instances renamed, before the poses and the meshes. */
    wf_begin();
    g_tk_n = 0;
    /* The lists kept for each instance (one more for the parts outside an instance), also for a model without one. */
    inst_scratch_room(g_inst_count);
    free(text);
    text = 0;
    lt_step(&g_lt.gen, &t);
    open_window(&g_ld_dirs, variant, veh_path);
    gen_poses();
    read_ahead_meshes();
    lt_step(&g_lt.window, &t);
    g_pose_moved = 0;
    g_pose_most = 0.0f;
    g_pose_most_mesh[0] = 0;
    if (variant == VARIANT_RACE) {
        feel_begin();
        piece_begin();
    }
    for (i = 0; i < g_ld_reqs.n; i++) load_request(i, variant, &mesh, &aux_count);
    t = thread_now_us();
    g_adopt_lay = 0;
    if (g_pose_moved) log_poses();
    /* The meshes the shadows reach, as the game lists them (the showroom's and the race's alike). */
    receivers_by_top();
    if (variant == VARIANT_RACE) {
        feel_end(&g_m->feel);
        piece_finish();
        wheel_centres();
        /* The port's halves torn off by the air (~Part Torn Off By The Air): their objects' shapes. */
        if (port_on(PORT_PART_AIR_TEAR)) piece_halves();
    } else {
        memset(&g_m->feel, 0, sizeof(g_m->feel));
    }
    compound_tyres(g_ld_reqs.v, g_ld_reqs.n);
    lod_chains(g_ld_reqs.v, g_ld_reqs.n);
    /* (the census is a test tool of the main thread's loads) */
    if (g_ps_on && !load_thread()) ps_census(g_ld_reqs.v, g_ld_reqs.n, g_part_count);
    log_car_materials();
    car_parts = g_part_count;
    if (variant != VARIANT_RACE && car_parts > 0) {
        /* (test word "matsurvey": the car's materials, not the showroom scene's) */
        int sv = g_sv_on;
        g_sv_on = 0;
        load_showroom();
        g_sv_on = sv;
    }
    /* The meshes go to their buffers before the textures are read (port load peak: a texture's file and its decoding
       no longer sit on top of every CPU mesh of the model). What reads the CPU meshes comes first: the UV spans of the
       textures to come, the measures, the deformation. The same is loaded, in another order. */
    pending_spans(0);
    lt_step(&g_lt.finish, &t);
    if (car_parts > 0) prepare_parts(car_parts, variant, keys.hdv, veh_path);
    t = thread_now_us();
    if (variant == VARIANT_RACE) {
        upload_projector();
    }
    upload_blot();
    /* The showroom's shadow program, at the load (blurred: its scene's flags). */
    if (variant != VARIANT_RACE && g_m->shadow.valid) shader_shadow_ready(g_m->shadow.spec.blot != 0, 1);
    /* GPU memory budget (port): the geometry is in; the model's textures at the level their sizes allow. */
    if (variant == VARIANT_RACE && !g_body_load) glview_budget_done(GLM_PLAYER_GEO);
    lt_step(&g_lt.upload, &t);
    bind_textures(veh_path, car_parts);
    lt_step(&g_lt.tex, &t);
    g_tex_skip = 0;
    if (!g_body_load) g_player_set.body_known = 1;
    if (car_parts <= 0) {
        str_copy(g_spin_status, sizeof(g_spin_status), "spinner: no mesh");
        return 0;
    }
    load_status(variant, car_parts);
    return 1;
}

static void remember_vehicle(const char *veh_path, const SpinUpgradePick *picks, int pick_count) {
    int i;
    str_copy(g_veh_path, sizeof(g_veh_path), veh_path);
    if (pick_count < 0) pick_count = 0;
    g_pick_count = LIST_ROOM(g_picks, g_pick_cap, pick_count) && LIST_ROOM(g_pick_type, g_pick_type_cap, pick_count) ? pick_count : 0;
    for (i = 0; i < g_pick_count; i++) {
        str_copy(g_pick_type[i], sizeof(g_pick_type[i]), picks[i].type ? picks[i].type : "");
        g_picks[i].type = picks[i].type ? g_pick_type[i] : 0;
        g_picks[i].level = picks[i].level;
    }
}

void switch_variant(int variant) {
    size_t heap0, heap1;
    use_player();
    if (!g_veh_path[0]) {
        return;
    }
    heap0 = heap_in_use();
    clear_model();
    heap1 = heap_in_use();
    if (!load_vehicle(g_veh_path, g_picks, g_pick_count, variant)) {
        g_variant = variant;
    }
    if (variant == VARIANT_RACE) {
        char what[120], line[300];
        snprintf(what, sizeof(what), "after the player's car (cockpit), %d pieces (%u KiB), %d textures (%u KiB)", g_part_count,
                 model_geom_bytes() / 1024u, g_texture_count, model_tex_bytes() / 1024u);
        glview_mem_log(what);
        snprintf(line, sizeof(line),
                 "player's car account: showroom model freed, heap %+ld KiB; race model load heap %+ld KiB (CPU meshes kept %u KiB; "
                 "put in the heap by vitaGL: textures %u KiB, buffers %u KiB)",
                 ((long)heap1 - (long)heap0) / 1024, ((long)heap_in_use() - (long)heap1) / 1024, model_cpu_bytes() / 1024u,
                 model_tex_spill() / 1024u, model_buf_spill() / 1024u);
        glview_log(line);
        piece_log();
        {
            /* Port tool: the cockpit's displays and gauges and the path of their faces, in every run. */
            char line[1200];
            cockpit_report(line, sizeof(line));
            glview_log(line);
        }
        lit_report("");
    }
}

static int read_veh_value(const char *veh, const char *key, char *out, size_t cap) {
    uint8_t *text = 0;
    size_t size = 0;
    const char *cursor;
    if (!out || cap < 2) return 0;
    out[0] = 0;
    if (!veh || !veh[0] || !read_file(veh, &text, &size)) return 0;
    cursor = (char *)text;
    while (*cursor && !out[0]) {
        char line[256];
        cursor = next_line(cursor, line, sizeof(line));
        if (comment_line(line)) continue;
        veh_key(line, key, out, cap);
    }
    free(text);
    return out[0] != 0;
}

/* A scene file given in place of a VEH (the multiplayer's temporary vehicle, <VehiclesDir>MultiplayerVehicle.SCN): the
   file is its own GEN, without a VEH's keys. */
static int scn_body(const char *path) {
    size_t n = path ? strlen(path) : 0;
    return n > 4 && strcasecmp(path + n - 4, ".scn") == 0;
}

void spin_gen_folders(const char *veh, const char *vdir, const char *gen, const char *more, MasSearch *s) {
    char was_dir[PATH_CAP], was_root[PATH_CAP], was_string[sizeof(g_genstring)];
    GenCtx ctx;
    GenDirs dirs = {0, 0, 0};
    int i;
    str_copy(was_dir, sizeof(was_dir), g_veh_dir);
    str_copy(was_root, sizeof(was_root), g_root);
    str_copy(was_string, sizeof(was_string), g_genstring);
    parent_of(veh, g_veh_dir, sizeof(g_veh_dir));
    find_root();
    memset(&ctx, 0, sizeof(ctx));
    ctx.mode = GEN_MAX;
    if (vdir) dir_token(vdir, ctx.vehdir, sizeof(ctx.vehdir));
    else vehicles_dir(ctx.vehdir, sizeof(ctx.vehdir));
    dir_token(g_veh_dir, ctx.teamdir, sizeof(ctx.teamdir));
    read_veh_value(veh, "GenString", g_genstring, sizeof(g_genstring));
    gen_dirs(gen, &ctx, &dirs);
    mas_search_init(s, g_root, more);
    for (i = 0; i < dirs.n; i++) {
        if (dirs.v[i].kind == 'P') mas_search_path(s, dirs.v[i].value);
    }
    free(dirs.v);
    str_copy(g_veh_dir, sizeof(g_veh_dir), was_dir);
    str_copy(g_root, sizeof(g_root), was_root);
    str_copy(g_genstring, sizeof(g_genstring), was_string);
}

static int read_graphics(const char *veh, char *out, size_t cap) {
    if (scn_body(veh)) {
        str_copy(out, cap, veh);
        return 1;
    }
    return read_veh_value(veh, "Graphics", out, cap);
}

/* The GEN tokens an upgrade file (up_path, "" none) defines at those levels (parse_upgrade_defs), as one number: two
   opponents of one GEN share a model when their levels define the same tokens. */
static unsigned up_tokens_key(const char *up_path, const SpinUpgradePick *picks, int n) {
    TokenDefs defs;
    unsigned h = 2166136261u;
    int i;
    const char *p;
    memset(&defs, 0, sizeof(defs));
    if (up_path && up_path[0]) parse_upgrade_defs(up_path, &defs, picks, n);
    for (i = 0; i < defs.n; i++) {
        for (p = defs.v[i].name; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
        h = (h ^ '=') * 16777619u;
        for (p = defs.v[i].value; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
        h = (h ^ ';') * 16777619u;
    }
    free(defs.v);
    return h;
}

static void slot_defaults(SpinModel *m) {
    m->radius = 2.0f;
    m->steer_axis[0] = 0;
    m->steer_axis[1] = 0;
    m->steer_axis[2] = 1.0f;
    m->front_in_cockpit = 1;
}

void body_model_free(SpinModel *m) {
    g_m = m;
    clear_model();
    dent_model_free(g_m, 1);
    wslots_free(g_m);
    free(m);
    use_player();
}

/* An opponent model given back: its meshes, buffers and its references in the texture registry (a texture another model
   shares stays with it), then the slot. Its account in log.txt (port tool): what the model held and what the heap got
   back. */
static int free_body(int i) {
    char line[260];
    size_t heap0;
    unsigned cpu, tex, spill, bspill;
    int parts, texn;
    if (g_models[i] && g_models[i]->asked) {
        /* held for a model being made on the load thread: the body is let go of, its job gives back the rest */
        g_models[i] = 0;
        return 0;
    }
    g_m = g_models[i];
    parts = g_part_count;
    texn = g_texture_count;
    cpu = model_cpu_bytes();
    tex = model_tex_bytes();
    spill = model_tex_spill();
    bspill = model_buf_spill();
    heap0 = heap_in_use();
    g_models[i] = 0;
    body_model_free(g_m);
    if (parts <= 0) return 0;
    snprintf(line, sizeof(line),
             "body %d freed: %d pieces, %d textures (%u KiB); heap %+ld KiB (CPU meshes %u KiB, put in the heap by vitaGL: "
             "textures %u KiB, buffers %u KiB); registry left %u KiB",
             i, parts, texn, tex / 1024u, ((long)heap_in_use() - (long)heap0) / 1024, cpu / 1024u, spill / 1024u, bspill / 1024u,
             g_tex_total / 1024u);
    glview_log(line);
    return 1;
}

/* On the main thread: one model given back (spin_drop_body). */
static void drop_body_main(void *arg) {
    free_body(*(const int *)arg);
}

/* On the main thread (vitaGL): every opponent model (*all) or those the field did not take. */
static void drop_bodies_main(void *arg) {
    int all = *(const int *)arg, i, dropped = 0, kept = 0;
    /* the models asked on the load thread put in their bodies first (spin_async.c) */
    spin_bodies_settle();
    hd_free();
    for (i = 1; i <= g_body_slots; i++) {
        if (!g_models[i]) continue;
        if (all || !g_models[i]->wanted) dropped += free_body(i);
        else kept++;
    }
    /* The field is planted: the textures of its new models, planned together (GPU memory budget). */
    g_defer_on = 0;
    if (!all) {
        /* The textures of the field's models: their time joins the models' in the texture cache's line. */
        uint64_t t0 = thread_now_us();
        bodies_finish();
        texcache_note_model(thread_now_us() - t0, 0);
    }
    use_player();
    if (all) {
        if (dropped) glview_mem_log("after dropping the opponent models");
    } else {
        /* Each field planted (session start, the race's grid): the models it kept and the heap (port tool). */
        char what[96];
        snprintf(what, sizeof(what), "after planting the field (%d opponent models in use, %d freed)", kept, dropped);
        /* the pipelines of the models' materials (gfx_prog_prepare) made before the session draws; then the card out
           of the idle clocks the load left it in, for the session's first frames (gfx.h) */
        gfx_prog_prepared_wait();
        gfx_warm_up();
        glview_mem_log(what);
        {
            /* The occlusion's boxes and cones (occl.h): kept in each model, counted here. */
            int used = g_player_model.occ_used, models = 1;
            size_t held = (size_t)g_player_model.occ_cap * sizeof(OcclPiece);
            for (i = 1; i <= g_body_slots; i++) {
                if (!g_models[i]) continue;
                used += g_models[i]->occ_used;
                held += (size_t)g_models[i]->occ_cap * sizeof(OcclPiece);
                models++;
            }
            snprintf(what, sizeof(what), "occlusion: %d boxes in use, %u KiB held for %d car models, %d parts whole", used,
                     (unsigned)(held / 1024u), models, g_occ_over);
            glview_log(what);
        }
    }
}

size_t spin_survey_lamps(int body, char *out, size_t cap) {
    static const char *const role_name[] = {"none", "head", "brake", "reverse", "rain", "warning"};
    const SpinModel *m = body >= 0 && body <= g_body_slots ? g_models[body] : 0;
    size_t at = 0;
    int i, p, mirrors = 0, mirror_tris = 0, switched[6] = {0, 0, 0, 0, 0, 0};
    if (!cap) return 0;
    out[0] = 0;
    if (!m || m->part_count <= 0) return (size_t)snprintf(out, cap, "no model");
    for (i = 0; i < m->inst_count && at + 1 < cap; i++) {
        const SpinInstance *in = &m->inst[i];
        int parts = 0, lit = 0, frames = 0, v;
        float zlo = 1e30f, zhi = -1e30f, ylo = 1e30f, yhi = -1e30f;
        if (in->light == LIGHT_NONE) continue;
        for (p = 0; p < m->part_count; p++) {
            const SpinPart *part = &m->parts[p];
            if (part->instance != i) continue;
            parts++;
            if (part->light != LIGHT_NONE) {
                lit++;
                if (part->frame_count > frames) frames = part->frame_count;
                for (v = 0; part->verts && v < part->vcount; v++) {
                    const float *q = part->verts + (size_t)v * 8;
                    if (q[2] < zlo) zlo = q[2];
                    if (q[2] > zhi) zhi = q[2];
                    if (q[1] < ylo) ylo = q[1];
                    if (q[1] > yhi) yhi = q[1];
                }
            }
        }
        switched[in->light] += lit > 0;
        at += (size_t)snprintf(out + at, cap - at, "%s%s %s: %d parts, %d switched (%d images)%s", at ? "; " : "", in->name, role_name[in->light], parts,
                               lit, frames,
                               (in->light == LIGHT_HEAD || in->light == LIGHT_BRAKE) ? (in->lamp_taken ? ", its glow mesh found" : ", NO glow mesh of its name")
                                                                                     : "");
        if (lit && at + 1 < cap) at += (size_t)snprintf(out + at, cap - at, " (y %.2f..%.2f, z %.2f..%.2f)", (double)ylo, (double)yhi, (double)zlo, (double)zhi);
        if (at >= cap) at = cap - 1;
        if (at >= cap) at = cap - 1;
    }
    for (p = 0; p < m->part_count; p++) {
        if (m->parts[p].dash && cockpit_is_mirror(m->parts[p].dash)) {
            mirrors++;
            mirror_tris += m->parts[p].icount / 3;
        }
    }
    if (at + 1 < cap)
        at += (size_t)snprintf(out + at, cap - at,
                               "%sswitched: head %d, brake %d, reverse %d, rain %d, warning %d; mirrors %d (%d triangles); projector %s%s: head "
                               "%.2f %.2f %.2f | %.2f %.2f %.2f, tail %.2f %.2f %.2f | %.2f %.2f %.2f; the body's front z %.2f, centre z %.2f",
                               at ? " | " : "", switched[LIGHT_HEAD], switched[LIGHT_BRAKE], switched[LIGHT_REVERSE], switched[LIGHT_RAIN],
                               switched[LIGHT_WARN], mirrors, mirror_tris,
                               !m->proj.valid ? "(not made) "
                               : m->proj.paired ? ""
                               : m->proj.active ? "(always on: no HLIGHTDS and HLIGHTPS, Active) "
                                                : "(never on: no HLIGHTDS and HLIGHTPS) ",
                               m->proj.head_mesh ? "on the head lamps' faces" : "at the nose (no head lamp face)", (double)m->proj.head[0][0],
                               (double)m->proj.head[0][1], (double)m->proj.head[0][2], (double)m->proj.head[1][0], (double)m->proj.head[1][1],
                               (double)m->proj.head[1][2], (double)m->proj.tail[0][0], (double)m->proj.tail[0][1], (double)m->proj.tail[0][2],
                               (double)m->proj.tail[1][0], (double)m->proj.tail[1][1], (double)m->proj.tail[1][2], (double)m->front_z, (double)m->cz);
    return at < cap ? at : cap - 1;
}

void spin_drop_bodies(void) {
    int all = 1;
    sim_on_main(drop_bodies_main, &all, "spin bodies");
}

void spin_release_showroom(void) {
    use_player();
    if (g_variant == VARIANT_RACE || g_part_count <= 0) return;
    /* The showroom's car goes before the track loads (GPU memory budget, rather than staying until the player's race
       model replaces it, after the track). Its key stays: the race model takes its place (spin_race_model), and a load
       that fails puts it back (spin_restore_showroom). */
    clear_model();
}

void spin_restore_showroom(void) {
    use_player();
    if (g_variant != VARIANT_RACE && g_part_count <= 0 && g_veh_path[0]) switch_variant(VARIANT_SPINNER);
}

int spin_series_refresh(void) {
    int had;
    /* Port choice ~Series Refresh (apps_widgets.c series_refresh): every car model goes, the showroom's included, its
       key forgotten: the next spin_sync loads it again as a start on the new series would (the new VehiclesDir's
       vview.scn, the new ShadersDir's programs, the series' archive's files). The opponents' models are gone in the
       menus already (race.c leaves them with the track). */
    spin_drop_bodies();
    use_player();
    had = g_part_count > 0;
    /* The player's model whatever its variant: back in the menus the session's race model stays until the showroom is
       drawn a few frames (spin_draw), and its materials hold programs of the shaders let go of next. */
    clear_model();
    g_loaded[0] = 0;
    g_variant = VARIANT_SPINNER;
    return had;
}

void spin_budget_models(int models) {
    g_plan_models_left = models > 0 ? models : 0;
}

int spin_veh_graphics(const char *veh_path, char *out, size_t cap) {
    return read_graphics(veh_path, out, cap);
}

unsigned spin_showroom_tex_kib(const char *veh_path) {
    SpinModel *m = g_models[0];
    if (!m || m->variant == VARIANT_RACE || m->car_count <= 0 || !veh_path || strncmp(m->loaded, veh_path, strlen(veh_path)) != 0) return 0;
    return model_reg_sum(m, 0) / 1024u;
}

void spin_field_room(int cars) {
    LiverySet *grown;
    if (cars <= g_sets_n) return;
    grown = calloc((size_t)cars, sizeof(LiverySet));
    if (!grown) return;
    memcpy(grown, g_sets, sizeof(LiverySet) * (size_t)g_sets_n);
    if (g_sets != g_sets0) free(g_sets);
    g_sets = grown;
    g_sets_n = cars;
    g_ghost_set = 0;
}

/* On the main thread: the models asked on the load thread put in their bodies (spin_bodies_begin). */
static void settle_main(void *arg) {
    (void)arg;
    spin_bodies_settle();
}

void spin_bodies_begin(void) {
    int i;
    sim_on_main(settle_main, 0, "spin settle");
    sim_exclusive("spin bodies");
    g_defer_on = 1;
    for (i = 1; i <= g_body_slots; i++) {
        if (g_models[i]) g_models[i]->wanted = 0;
    }
}

void spin_body_keep(int id) {
    if (id >= 1 && id <= g_body_slots && g_models[id]) g_models[id]->wanted = 1;
}

void spin_drop_body(int id) {
    if (id >= 1 && id <= g_body_slots && g_models[id]) sim_on_main(drop_body_main, &id, "spin drop");
}

int spin_body_find(const char *veh_path) {
    int i;
    for (i = 1; veh_path && i <= g_body_slots; i++) {
        if (spin_body_live(i) && strcasecmp(g_models[i]->loaded, veh_path) == 0) return i;
    }
    return 0;
}

int spin_body_live(int id) {
    return id >= 1 && id <= g_body_slots && g_models[id] && g_models[id]->part_count > 0;
}

size_t spin_body_bytes(int id) {
    SpinModel *was = g_m;
    size_t n;
    if (!spin_body_live(id)) return 0;
    g_m = g_models[id];
    n = (size_t)model_geom_bytes() + model_tex_bytes();
    g_m = was;
    return n;
}

void spin_bodies_end(void) {
    int all = 0;
    sim_on_main(drop_bodies_main, &all, "spin bodies");
}

void spin_use_body(int id) {
    /* The current model is the drawing's: a step that selects one waits for the main thread to be done with it. */
    sim_exclusive("spin body");
    if (id < 1 || id > g_body_slots || !g_models[id] || g_models[id]->part_count <= 0) {
        use_player();
        return;
    }
    g_m = g_models[id];
}

/* The ask's model in a body (body_fill / body_after), on the main thread: spin_load_body (read: its reads made
   beforehand, spin_load_body_read). */
typedef struct LoadBody {
    const char *path;
    BodyAsk *read;
    int body;
} LoadBody;

struct SpinBodyRead {
    BodyAsk ask;
};

static void load_body_main(void *arg) {
    LoadBody *l = arg;
    BodyAsk own, *a = l->read ? l->read : &own;
    int slot, ok;
    if (l->read) {
        /* the main thread's state for a model it loads itself (body_fill), as body_ask_begin keeps it */
        thread_state_get(&a->state);
        slot = body_ask_search(a);
    } else {
        slot = body_ask_read(l->path, 0, 0, a);
    }
    l->body = slot > 0 ? slot : 0;
    if (slot != 0) return;
    /* a model asked of the load thread meanwhile is waited for, not loaded twice (spin_async.c) */
    if ((l->body = async_body_waited(a)) > 0) return;
    slot = body_slot();
    if (!slot) return;
    if (!g_models[slot]) {
        g_models[slot] = calloc(1, sizeof(SpinModel));
        if (!g_models[slot]) return;
    }
    ok = body_fill(a, g_models[slot], slot);
    body_after(slot, ok);
    l->body = ok ? slot : 0;
}

SpinBodyRead *spin_body_read(const char *veh_path) {
    SpinBodyRead *r;
    if (!veh_path || !veh_path[0] || !(r = calloc(1, sizeof(*r)))) return 0;
    body_ask_begin(veh_path, 0, 0, &r->ask);
    body_ask_reads(&r->ask, 0);
    return r;
}

int spin_load_body_read(const char *veh_path, SpinBodyRead *r) {
    LoadBody l;
    if (!r || strcmp(r->ask.path, veh_path ? veh_path : "") != 0) {
        spin_body_read_free(r);
        return spin_load_body(veh_path);
    }
    l.path = veh_path;
    l.read = &r->ask;
    l.body = 0;
    sim_on_main(load_body_main, &l, "spin load");
    spin_body_read_free(r);
    return l.body;
}

void spin_body_read_free(SpinBodyRead *r) {
    if (!r) return;
    free(r->ask.cockpit);
    free(r);
}

/* A model loads its textures through vitaGL: on the main thread, a step waiting (simthread.h: the safety car, loaded at
   the first AI tick of a race). */
int spin_load_body(const char *veh_path) {
    LoadBody l;
    l.path = veh_path;
    l.read = 0;
    l.body = 0;
    sim_on_main(load_body_main, &l, "spin load");
    return l.body;
}

/* Where a model's load started: the clock and the archives' totals (mas_stats), for its "load" line. */
typedef struct LtStart {
    uint64_t t, io, zlib;
    unsigned opens;
} LtStart;

static void lt_begin(LtStart *s) {
    memset(&g_lt, 0, sizeof(g_lt));
    mas_stats(&s->io, &s->zlib, &s->opens);
    s->t = thread_now_us();
}

/* The log (port tool): an opponent model's load by step, in ms (PORTING "Files read ahead on the load
   threads"). */
static void lt_line(int slot, const char *veh_path, const LtStart *s) {
    uint64_t io, zlib, total = thread_now_us() - s->t;
    unsigned opens;
    char line[PATH_CAP + 400];
    mas_stats(&io, &zlib, &opens);
    snprintf(line, sizeof(line),
             "body %d load: %s, %.1f ms: gen %.1f, window %.1f, meshes read %.1f parse %.1f adopt %.1f, finish %.1f, "
             "measures %.1f, upload %.1f, textures %.1f (read %.1f, made %.1f), logs %.1f; archives io %.1f zlib %.1f "
             "(%u opened)",
             slot, base_name_of(veh_path), total / 1000.0, g_lt.gen / 1000.0, g_lt.window / 1000.0,
             g_lt.mesh_read / 1000.0, g_lt.mesh_parse / 1000.0, g_lt.mesh_adopt / 1000.0, g_lt.finish / 1000.0,
             g_lt.measure / 1000.0, g_lt.upload / 1000.0, g_lt.tex / 1000.0, g_lt.tex_read / 1000.0,
             g_lt.tex_make / 1000.0, g_lt.logs / 1000.0, (io - s->io) / 1000.0, (zlib - s->zlib) / 1000.0,
             opens - s->opens);
    glview_log(line);
}

/* The log: the model's GEN tokens' levels (its types above level 0) and their key. */
static void log_body_levels(int slot, const char *veh_path, const SpinUpgradePick *picks, int np, unsigned key) {
    int k;
    char line[PATH_CAP + 400];
    size_t n = (size_t)snprintf(line, sizeof(line), "body %d: %s, its upgrade levels", slot, base_name_of(veh_path));
    int any = 0;
    for (k = 0; k < np && n + 1 < sizeof(line); k++) {
        if (picks[k].level <= 0) continue;
        n += (size_t)snprintf(line + n, sizeof(line) - n, "%s %s=%d", any ? "," : "", picks[k].type, picks[k].level);
        any = 1;
    }
    if (n + 1 < sizeof(line)) snprintf(line + n, sizeof(line) - n, "%s (GEN tokens %08x)", any ? "" : " all 0", key);
    glview_log(line);
}

/* A slot for a new model: an empty one; every slot taken, one whose model the field being planted has not taken
   (spin_bodies_end would free it); every model still wanted (a crowd of cars about the player), the slots
   doubled. 0 none. A slot held for a model being made (asked) is wanted. */
int body_slot(void) {
    int i;
    for (i = 1; i <= g_body_slots; i++) {
        if (!g_models[i] || !g_models[i]->graphics[0]) return i;
    }
    for (i = 1; i <= g_body_slots; i++) {
        if (!g_models[i]->wanted) {
            free_body(i);
            return i;
        }
    }
    i = g_body_slots + 1;
    return body_slots_grow() ? i : 0;
}

/* Its upgrade levels as its physics takes them (the vehicle's list, its AIUpgradeClass, or a replayed car's code, then
   the track's configuration; spec_son 19.3, spec_modeles_voiture 3.1): the names copied into the ask. */
static void ask_levels(BodyAsk *a) {
    const char *types[32];
    int levels[32], k;
    if (a->flags & SPIN_ASK_CODE) phys_ai_code_begin(a->has_code ? a->code : 0);
    a->np = phys_veh_levels(a->path, 1, types, levels, 32);
    if (a->flags & SPIN_ASK_CODE) phys_ai_code_end();
    for (k = 0; k < a->np; k++) {
        str_copy(a->type[k], sizeof(a->type[k]), types[k] ? types[k] : "");
        a->picks[k].type = types[k] ? a->type[k] : 0;
        a->picks[k].level = levels[k];
    }
}

void body_ask_picks_own(BodyAsk *a) {
    int k;
    for (k = 0; k < a->np; k++) {
        if (a->picks[k].type) a->picks[k].type = a->type[k];
    }
}

/* The folders a VEH's names are found from (its own, the game's root), this thread's kept meanwhile. */
typedef struct AskDirs {
    char dir[PATH_CAP], root[PATH_CAP];
    int load;
} AskDirs;

static void ask_dirs_enter(const BodyAsk *a, AskDirs *was) {
    str_copy(was->dir, sizeof(was->dir), g_veh_dir);
    str_copy(was->root, sizeof(was->root), g_root);
    was->load = g_body_load;
    parent_of(a->path, g_veh_dir, sizeof(g_veh_dir));
    find_root();
}

static void ask_dirs_leave(const AskDirs *was) {
    str_copy(g_veh_dir, sizeof(g_veh_dir), was->dir);
    str_copy(g_root, sizeof(g_root), was->root);
    g_body_load = was->load;
}

/* The GEN file this VEH loads, found the game's way: two vehicles share a model only through the same file. 0 when the
   VEH names none. */
static int ask_gen(BodyAsk *a) {
    char graphics[96];
    AskDirs was;
    if (!read_graphics(a->path, graphics, sizeof(graphics))) return 0;
    ask_dirs_enter(a, &was);
    /* (the shaders are the main thread's: a thread that prepares cars reads after them, physics.h phys_work_private) */
    if (!phys_work_is_private()) shaders_init(g_root);
    else if (!shaders_ready()) phys_work_refuse();
    if (scn_body(a->path)) {
        str_copy(a->gen, sizeof(a->gen), a->path);
    } else if (!veh_ref(graphics, ".gen", a->gen, sizeof(a->gen))) {
        str_copy(a->gen, sizeof(a->gen), graphics);
    }
    ask_dirs_leave(&was);
    return 1;
}

static void ask_upgrades(BodyAsk *a) {
    char upgrades[96] = "";
    AskDirs was;
    ask_dirs_enter(a, &was);
    if (!(read_veh_value(a->path, "Upgrades", upgrades, sizeof(upgrades)) &&
          veh_ref(upgrades, ".ini", a->up_path, sizeof(a->up_path))))
        a->up_path[0] = 0;
    ask_dirs_leave(&was);
}

/* Its levels and their key. */
static void ask_levels_key(BodyAsk *a) {
    ask_levels(a);
    a->key = up_tokens_key(a->up_path, a->picks, a->np);
}

/* The body that has its model already (> 0), -1 when it is not to be loaded, 0 none: the main thread's models. */
static int ask_search(BodyAsk *a) {
    int i;
    a->twin = g_models[0]->graphics[0] && strcasecmp(g_models[0]->graphics, a->gen) == 0;
    /* An opponent with the player's GEN is still loaded at Opponent Detail with <DASHLOW> (spec_cameras 5.2.3,
       spec_perf 3.5); its textures are the player's, shared by name through the registry, as in the game. "notwin" in
       vita3k.txt (emulator only, memory measures) gives it the player's model instead. */
    if ((glview_compat_flags() & 4096u) && a->twin) return -1;
    /* A GEN already loaded: another car of the field, or this car at an earlier session of the weekend (the game loads
       a car once and keeps it from session to session). */
    for (i = 1; i <= g_body_slots; i++) {
        if (g_models[i] && g_models[i]->part_count > 0 && strcasecmp(g_models[i]->graphics, a->gen) == 0 && g_models[i]->up_key == a->key) {
            g_models[i]->wanted = 1;
            return i;
        }
    }
    return 0;
}

/* Its paint (SPIN_ASK_PAINT: the VEH's folder and DefaultLivery as apps_ai_paint takes them, the track's event) and its
   cockpit's text (physics_load.c phys_cockpit_text: the physics' files are the main thread's). */
static void ask_cockpit(BodyAsk *a) {
    char file[96];
    AskDirs was;
    if (a->flags & SPIN_ASK_PAINT) {
        parent_of(a->path, a->paint_dir, sizeof(a->paint_dir));
        if (!read_veh_value(a->path, "DefaultLivery", a->paint, sizeof(a->paint))) a->paint[0] = 0;
        str_copy(a->event, sizeof(a->event), current_event());
    }
    ask_dirs_enter(a, &was);
    g_body_load = 1;
    if (!scn_body(a->path) && !read_veh_value(a->path, "Cockpit", file, sizeof(file))) file[0] = 0;
    a->cockpit = scn_body(a->path) ? 0 : cockpit_text(a->path, file);
    ask_dirs_leave(&was);
}

static void ask_eye(BodyAsk *a) {
    AskDirs was;
    ask_dirs_enter(a, &was);
    g_body_load = 1;
    a->eye_own = race_vehicle_eye(a->path, 1, a->eye);
    a->main_read = 1;
    ask_dirs_leave(&was);
}

void body_ask_begin(const char *veh_path, const unsigned char *code, unsigned flags, BodyAsk *a) {
    memset(a, 0, sizeof(*a));
    a->flags = flags;
    str_copy(a->path, sizeof(a->path), veh_path);
    a->has_code = code != 0;
    if (code) memcpy(a->code, code, sizeof(a->code));
    thread_state_get(&a->state);
}

int body_ask_step(BodyAsk *a) {
    switch (a->step++) {
    case ASK_STEP_GEN:
        if (ask_gen(a)) return 0;
        a->found = -1;
        return 1;
    case ASK_STEP_UPGRADES: ask_upgrades(a); return 0;
    case ASK_STEP_LEVELS:
        ask_levels_key(a);
        return (a->found = ask_search(a)) != 0;
    case ASK_STEP_COCKPIT: ask_cockpit(a); return 0;
    case ASK_STEP_EYE: ask_eye(a); return 1;
    }
    return 1;
}

int body_ask_read(const char *veh_path, const unsigned char *code, unsigned flags, BodyAsk *a) {
    body_ask_begin(veh_path, code, flags, a);
    while (!body_ask_step(a) && a->step < ASK_STEP_COCKPIT) {
    }
    return a->found;
}

void body_ask_main_reads(BodyAsk *a) {
    while (!body_ask_step(a)) {
    }
}

int body_ask_reads(BodyAsk *a, int whole) {
    a->step = ASK_STEP_GEN;
    if (!ask_gen(a)) {
        a->found = -1;
        a->step = ASK_STEPS;
        return 0;
    }
    ask_upgrades(a);
    ask_levels_key(a);
    a->step = ASK_STEP_LEVELS;
    if (!whole) return 1;
    ask_cockpit(a);
    ask_eye(a);
    a->step = ASK_STEPS;
    return 1;
}

int body_ask_search(BodyAsk *a) {
    if (a->step == ASK_STEPS && a->found < 0) return -1;
    return a->found = ask_search(a);
}

static PLAT_THREAD_LOCAL BodyAsk *g_fill;

BodyAsk *fill_ask(void) {
    return g_fill;
}

/* The model's account in log.txt (port tool): heap taken by the load (heap0 before it), CPU meshes kept, textures and
   buffers vitaGL put in the heap; its tables. */
static void body_account_line(int slot, size_t heap0) {
    char line[400];
    long delta = (long)heap_in_use() - (long)heap0;
    snprintf(line, sizeof(line),
             "body %d account: load heap %+ld KiB (CPU meshes kept %u KiB; put in the heap by vitaGL: textures %u KiB, "
             "buffers %u KiB; all models' textures there %u KiB); its tables %u KiB (%d parts, %d instances, %d materials, %d images, %d boxes)",
             slot, delta / 1024, model_cpu_bytes() / 1024u, model_tex_spill() / 1024u, model_buf_spill() / 1024u,
             g_spill_total / 1024u, model_table_bytes(g_m) / 1024u, g_m->part_cap, g_m->inst_cap, g_m->mat_cap,
             g_m->frame_cap + g_m->bf_cap, g_m->occ_cap);
    glview_log(line);
}

/* The log lines of a model just made (port tools): why it has no race model, its instruments, its lit ones. */
static void body_made_lines(int slot, const char *veh_path, int ok) {
    char who[24];
    if (!ok) {
        char line[PATH_CAP + 120];
        snprintf(line, sizeof(line), "body %d: %s: no race model (%s)", slot, veh_path, g_spin_status);
        glview_log(line);
    }
    if (ok && g_m->ck_set > 0) {
        /* Port tool: its own set's displays and gauges, as the player's. */
        char line[1200];
        int n = snprintf(line, sizeof(line), "body %d instruments (set %d): ", slot, g_m->ck_set);
        cockpit_report(line + n, sizeof(line) - (size_t)n);
        glview_log(line);
    }
    snprintf(who, sizeof(who), " of body %d", slot);
    lit_report(who);
}

int body_fill(BodyAsk *a, SpinModel *m, int slot) {
    char saved_dir[PATH_CAP], saved_root[PATH_CAP], saved_gen[24];
    static PLAT_THREAD_LOCAL GlviewScene saved_view;
    size_t heap0 = heap_in_use();
    LtStart lt0;
    uint64_t t_logs;
    int ok;
    str_copy(saved_dir, sizeof(saved_dir), g_veh_dir);
    str_copy(saved_root, sizeof(saved_root), g_root);
    str_copy(saved_gen, sizeof(saved_gen), g_genstring);
    memcpy(&saved_view, &g_view, sizeof(saved_view));
    lt_begin(&lt0);
    g_fill = a;
    g_m = m;
    clear_model();
    slot_defaults(g_m);
    g_keep_cockpit = 1;
    g_body_twin = a->twin;
    g_body_load = 1;
    ok = load_vehicle(a->path, a->picks, a->np, VARIANT_RACE);
    t_logs = thread_now_us();
    g_body_load = 0;
    g_m->up_key = a->key;
    log_body_levels(slot, a->path, a->picks, a->np, a->key);
    g_keep_cockpit = 0;
    g_body_twin = 0;
    body_made_lines(slot, a->path, ok);
    /* Its instruments were read into its own set: the player's is current again. */
    cockpit_set_use(0);
    if (!ok || g_part_count <= 0) {
        clear_model();
        g_m->graphics[0] = 0;
        g_m->loaded[0] = 0;
        ok = 0;
    } else {
        str_copy(g_m->loaded, sizeof(g_m->loaded), a->path);
        g_m->wanted = 1;
        g_m->twin = a->twin;
        /* Logged by the main loop: the memory the opponent models take, and what the GPU heaps have left. */
        snprintf(g_spin_status, sizeof(g_spin_status), "body %d: %d pieces %d textures, tex %u/%u KiB, gpu free %u KiB", slot,
                 g_part_count, g_texture_count, model_tex_bytes() / 1024u, g_tex_total / 1024u, gfx_mem_free_kib());
        body_account_line(slot, heap0);
        piece_log();
    }
    g_fill = 0;
    str_copy(g_veh_dir, sizeof(g_veh_dir), saved_dir);
    str_copy(g_root, sizeof(g_root), saved_root);
    str_copy(g_genstring, sizeof(g_genstring), saved_gen);
    memcpy(&g_view, &saved_view, sizeof(g_view));
    g_lt.logs += thread_now_us() - t_logs;
    lt_line(slot, a->path, &lt0);
    use_player();
    return ok;
}

void body_after(int slot, int ok) {
    /* One opponent model less to come (GPU memory budget): what is held back for their geometry follows. */
    if (g_plan_models_left > 0) g_plan_models_left--;
    glview_budget_models(g_plan_models_left);
    if (ok && slot > 0 && slot <= g_body_slots && g_models[slot]) {
        /* Each load in log.txt with what is left (port tool): the main loop shows only the last status line. */
        char what[160], line[400];
        g_m = g_models[slot];
        snprintf(what, sizeof(what), "after body %d%s, %d pieces (%u KiB), %d textures (%u KiB, %u KiB in the registry)", slot,
                 g_m->twin ? " (opponent model of the player's GEN, Opponent Detail)" : "", g_part_count,
                 model_geom_bytes() / 1024u, g_texture_count, model_tex_bytes() / 1024u, g_tex_total / 1024u);
        glview_mem_log(what);
        track_scratch_note(line, sizeof(line));
        if (line[0]) glview_log(line);
        use_player();
    }
}

int spin_sync(const char *veh_path, const SpinUpgradePick *picks, int pick_count) {
    char key[sizeof(g_loaded)];
    size_t n;
    int i;
    use_player();
    if (!veh_path || !veh_path[0]) {
        return 0;
    }
    str_copy(key, sizeof(key), veh_path);
    for (i = 0; i < pick_count; i++) {
        n = strlen(key);
        if (picks[i].level > 0 && n + 8 < sizeof(key)) {
            snprintf(key + n, sizeof(key) - n, "|%d:%d", i, picks[i].level);
        }
    }
    if (str_eq(g_loaded, key)) {
        return g_car_count > 0;
    }
    if (strncmp(g_loaded, veh_path, strlen(veh_path)) != 0 && !g_turn.game) {
        g_yaw = 28.0f;
    }
    clear_model();
    str_copy(g_loaded, sizeof(g_loaded), key);
    remember_vehicle(veh_path, picks, pick_count);
    {
        int ok = load_vehicle(veh_path, g_picks, g_pick_count, VARIANT_SPINNER);
        char what[120];
        snprintf(what, sizeof(what), "after the showroom car, %d pieces, %d textures (%u KiB)", g_part_count, g_texture_count,
                 model_tex_bytes() / 1024u);
        glview_mem_log(what);
        return ok;
    }
}

/* The same levels: each type either list names has the same level in both (a type a list does not name: level 0). */
static int same_picks(const SpinUpgradePick *a, int an, const SpinUpgradePick *b, int bn) {
    int i;
    for (i = 0; i < an; i++) {
        if (a[i].type && picked_level(b, bn, a[i].type) != a[i].level) return 0;
    }
    for (i = 0; i < bn; i++) {
        if (b[i].type && picked_level(a, an, b[i].type) != b[i].level) return 0;
    }
    return 1;
}

void spin_race_model(const char *veh_path, const SpinUpgradePick *picks, int pick_count) {
    use_player();
    if (veh_path && veh_path[0] && (!str_eq(g_veh_path, veh_path) || (picks && !same_picks(picks, pick_count, g_picks, g_pick_count)))) {
        /* A car the showroom has not shown (a test word's: upgrades at level 0, without levels given), or other levels
           than the showroom's (the session's: the installed ones and the track's configuration, a replay's code): its own
           model; the showroom loads its car again when the menus come back. */
        remember_vehicle(veh_path, picks, picks ? pick_count : 0);
        g_loaded[0] = 0;
        g_variant = VARIANT_SPINNER;
    }
    if (g_variant != VARIANT_RACE) {
        switch_variant(VARIANT_RACE);
    }
}

/* The model-view of the part being drawn (column-major): the view of the scene times the car's placement, times a
   wheel's, the steering wheel's or a piece of debris' (gfx_mat_*, as the GL stack used to give it). The basic program
   takes it when it draws (ffp_modelview); the programs take it as their parameter. */
const float *g_cur_mv;
/* The showroom's: the turntable's model-view, and a part's on it. */
float g_room_mv[16], g_part_mv[16];
float g_ffp_mv[16];
int g_ffp_loaded; /* g_ffp_mv is the basic program's model-view now */
