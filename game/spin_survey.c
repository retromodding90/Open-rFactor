/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The material survey of the cars (port tool, test word "matsurvey"): the materials, textures and meshes of the
   models loaded, the poses that moved, the lamps. */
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

void spin_survey(SpinSurveyNote fn, void *ctx) {
    g_survey_fn = fn;
    g_survey_ctx = ctx;
}

/* Where the GEN's window gives a name ("" none): a loose file's path, or a MAS's with its member. */
int survey_where(const char *name, char *out, size_t cap) {
    MasWhere w;
    out[0] = 0;
    if (!name || !name[0] || !mas_search_where(&g_search, name, &w)) return 0;
    if (w.mas >= 0) snprintf(out, cap, "%s : %s", w.path, w.member);
    else str_copy(out, cap, w.path);
    return 1;
}

void survey_note(int kind, const char *name, const char *where) {
    if (g_survey_fn) g_survey_fn(g_survey_ctx, kind, name ? name : "", where);
}

/* "NAME.EXT" and "name" alike: the base name without its extension, without case. */
static int sv_same(const char *a, const char *b) {
    size_t la = strcspn(a, "."), lb = strcspn(b, ".");
    return la == lb && strncasecmp(a, b, la) == 0;
}

static void sv_name_add(char (**list)[64], int *n, int *cap, const char *name) {
    int i;
    if (!name || !name[0]) return;
    for (i = 0; i < *n; i++) {
        if (sv_same((*list)[i], name)) return;
    }
    if (*n >= *cap) {
        int c = *cap ? *cap * 2 : 64;
        char(*grown)[64] = realloc(*list, (size_t)c * 64);
        if (!grown) return;
        *list = grown;
        *cap = c;
    }
    str_copy((*list)[(*n)++], 64, name);
}

void sv_missing(const char *name) {
    if (g_sv_on) sv_name_add(&g_sv_miss, &g_sv_miss_n, &g_sv_miss_cap, name);
}

void sv_unread(const char *name, const char *file, const char *kind) {
    int i;
    if (!g_sv_on || !name || !name[0]) return;
    for (i = 0; i < g_sv_unr_n; i++) {
        if (sv_same(g_sv_unr[i].name, name)) return;
    }
    if (g_sv_unr_n == g_sv_unr_cap) {
        int c = g_sv_unr_cap ? g_sv_unr_cap * 2 : 16;
        SvUnread *grown = realloc(g_sv_unr, (size_t)c * sizeof(*grown));
        if (!grown) return;
        g_sv_unr = grown;
        g_sv_unr_cap = c;
    }
    str_copy(g_sv_unr[g_sv_unr_n].name, sizeof(g_sv_unr[0].name), name);
    str_copy(g_sv_unr[g_sv_unr_n].file, sizeof(g_sv_unr[0].file), file);
    str_copy(g_sv_unr[g_sv_unr_n].kind, sizeof(g_sv_unr[0].kind), kind);
    g_sv_unr_n++;
}

void sv_flat(const char *name) {
    if (g_sv_on) sv_name_add(&g_sv_flat, &g_sv_flat_n, &g_sv_flat_cap, name);
}

void sv_flat_dds(const char *name) {
    if (g_sv_on) sv_name_add(&g_sv_dds, &g_sv_dds_n, &g_sv_dds_cap, name);
}

/* (sv_material reads the kinds itself: tex_kind_of) */
void sv_c2d(const char *name, int cube_on_2d) {
    (void)name;
    (void)cube_on_2d;
}

/* The base maps of a material that took an earlier definition: its own and the one drawn, by its rank in g_sv_reg. */
static char (*g_sv_regd)[136];
static int g_sv_regd_cap;

static void sv_registry(const char *name, const char *own, const char *drawn) {
    int was = g_sv_reg_n;
    if (!g_sv_on) return;
    sv_name_add(&g_sv_reg, &g_sv_reg_n, &g_sv_reg_cap, name);
    if (g_sv_reg_n == was) return;
    if (g_sv_reg_n > g_sv_regd_cap) {
        int c = g_sv_reg_cap;
        char(*grown)[136] = realloc(g_sv_regd, (size_t)c * 136);
        if (!grown) return;
        g_sv_regd = grown;
        g_sv_regd_cap = c;
    }
    if (sv_same(own, drawn)) snprintf(g_sv_regd[was], 136, "the same base map %s", drawn);
    else snprintf(g_sv_regd[was], 136, "its own base map %s, drawn with %s", own[0] ? own : "-", drawn[0] ? drawn : "-");
}

static void sv_material(const GmtMaterial *m, const RMat *r) {
    SvMat *e;
    int i, first, k, t;
    if (!g_sv_on) return;
    for (i = 0; i < g_sv_n; i++) {
        if (strcmp(g_sv[i].name, m->name) == 0) return;
    }
    if (g_sv_n >= g_sv_cap) {
        int c = g_sv_cap ? g_sv_cap * 2 : 64;
        SvMat *grown = realloc(g_sv, (size_t)c * sizeof(SvMat));
        if (!grown) return;
        g_sv = grown;
        g_sv_cap = c;
    }
    e = &g_sv[g_sv_n++];
    memset(e, 0, sizeof(*e));
    str_copy(e->name, sizeof(e->name), m->name);
    e->mask = shader_survey(m, r, e->line, sizeof(e->line));
    e->mod = shader_survey_mod(r);
    first = m->levels[r->level].first;
    e->count = m->levels[r->level].count;
    if (first < 0 || first >= m->stage_count) e->count = 0;
    else if (first + e->count > m->stage_count) e->count = m->stage_count - first;
    if (e->count > 8) e->count = 8;
    for (k = 0; k < e->count; k++) {
        str_copy(e->tex[k], sizeof(e->tex[k]), m->stages[first + k].texture);
        e->index[k] = (int8_t)m->stages[first + k].index;
        for (t = 0; t < RS_COUNT; t++) e->bound[k] |= r->stage[t] == first + k;
        e->cube[k] = r->stage[RS_CUBE] == first + k;
        if (tex_kind_stage(&m->stages[first + k])) {
            int kind = tex_kind_of(&m->stages[first + k]);
            e->kind[k] = (int8_t)(e->cube[k] && !kind ? 1 : !e->cube[k] && kind ? 2 : 0);
        }
    }
}

int spin_pose_report(void (*log)(const char *line), const char *car, int *most_mm) {
    char line[1400];
    size_t n;
    int i;
    *most_mm = (int)(g_pose_most * 1000.0f + 0.5f);
    if (!g_pose_moved) return 0;
    n = (size_t)snprintf(line, sizeof(line), "matsurvey   %s: %d meshes laid out in their instance's pose (mesh, instance, move):", car, g_pose_moved);
    for (i = 0; i < g_pose_moved && i < POSE_LIST && n + 100 < sizeof(line); i++)
        n += (size_t)snprintf(line + n, sizeof(line) - n, " %s %s %.3f m;", g_pose_list[i].mesh, g_pose_list[i].inst, g_pose_list[i].moved);
    log(line);
    return g_pose_moved;
}

void spin_survey_begin(void) {
    g_sv_on = 1;
    g_sv_n = g_sv_miss_n = g_sv_unr_n = g_sv_reg_n = g_sv_flat_n = g_sv_dds_n = 0;
    matreg_note(sv_registry);
}

void spin_survey_end(void (*log)(const char *line), const char *car, SpinSurvey *out) {
    char line[1400];
    int i, k, b;
    memset(out, 0, sizeof(*out));
    g_sv_on = 0;
    matreg_note(0);
    out->materials = g_sv_n;
    for (i = 0; i < g_sv_n; i++) {
        const SvMat *e = &g_sv[i];
        size_t n;
        int reg = 0;
        for (k = 0; k < g_sv_reg_n; k++) {
            if (strcmp(g_sv_reg[k], e->name) == 0) reg = k + 1;
        }
        out->below += (e->mask & ~SV_BASIC) != 0;
        out->basic += (e->mask & SV_BASIC) != 0;
        out->mask |= e->mask;
        out->registry += reg != 0;
        for (b = 0; b < 8; b++) out->reason_mats[b] += (e->mask >> b) & 1;
        n = (size_t)snprintf(line, sizeof(line), "matsurvey   %s: %s; stages", e->name, e->line);
        for (k = 0; k < e->count; k++) {
            const char *why = "";
            int j, miss = 0, flat = 0;
            for (j = 0; e->cube[k] && !e->kind[k] && j < g_sv_flat_n; j++) flat |= sv_same(g_sv_flat[j], e->tex[k]);
            for (j = 0; e->cube[k] && !e->kind[k] && !flat && j < g_sv_dds_n; j++) flat |= sv_same(g_sv_dds[j], e->tex[k]) ? 2 : 0;
            if (e->kind[k] == 1) {
                why = " (its name's texture is 2D, made first by a 2D stage: sampled as Direct3D samples it)";
                out->cubes_2d++;
            } else if (e->kind[k] == 2) {
                why = " (its name's texture is a cube, made first by a cube stage)";
                out->flats_cube++;
            } else if (flat == 2 && e->tex[k][0]) {
                why = " (a DDS that is not a cube map: the game's filled cube)";
                out->cubes_dds++;
            } else if (flat && e->tex[k][0]) {
                why = " (not a cube map: a picture)";
                out->cubes_flat++;
            } else if (!e->tex[k][0]) {
                why = " (no texture named)";
                out->stages_empty++;
            } else if (strcasecmp(e->tex[k], "MATH") != 0) {
                int unread = 0;
                for (j = 0; j < g_sv_miss_n; j++) miss |= sv_same(g_sv_miss[j], e->tex[k]);
                for (j = 0; !miss && j < g_sv_unr_n; j++) unread |= sv_same(g_sv_unr[j].name, e->tex[k]);
                if (miss) {
                    why = " (not found)";
                    out->stages_empty++;
                } else if (unread) {
                    why = " (found, not read)";
                    out->stages_empty++;
                } else if (e->mod && !e->bound[k]) {
                    why = " (no sampler of the port reads it)";
                    out->stages_unbound++;
                }
            }
            if (e->index[k] != k)
                n += (size_t)snprintf(line + n, n < sizeof(line) ? sizeof(line) - n : 0, " [%d, its number %d] %s%s", k, e->index[k],
                                      e->tex[k][0] ? e->tex[k] : "-", why);
            else
                n += (size_t)snprintf(line + n, n < sizeof(line) ? sizeof(line) - n : 0, " [%d] %s%s", k, e->tex[k][0] ? e->tex[k] : "-", why);
        }
        if (!e->count) n += (size_t)snprintf(line + n, n < sizeof(line) ? sizeof(line) - n : 0, " none");
        if (reg)
            snprintf(line + n, n < sizeof(line) ? sizeof(line) - n : 0, "; drawn with an earlier GMT's definition (the registry by name: %s)",
                     reg <= g_sv_regd_cap ? g_sv_regd[reg - 1] : "");
        log(line);
    }
    {
        /* The files not found that the car's materials name (the showroom scene's left out). */
        size_t n = 0;
        int j, named;
        for (k = 0; k < g_sv_miss_n; k++) {
            for (named = 0, i = 0; i < g_sv_n && !named; i++) {
                for (j = 0; j < g_sv[i].count; j++) named |= sv_same(g_sv[i].tex[j], g_sv_miss[k]);
            }
            if (!named) continue;
            if (!out->maps_missing) n = (size_t)snprintf(line, sizeof(line), "matsurvey   %s: texture files not found:", car);
            out->maps_missing++;
            if (n + 70 < sizeof(line)) n += (size_t)snprintf(line + n, sizeof(line) - n, " %s", g_sv_miss[k]);
        }
        if (out->maps_missing) log(line);
        /* The files found and not read, with their kind. */
        n = 0;
        for (k = 0; k < g_sv_unr_n; k++) {
            for (named = 0, i = 0; i < g_sv_n && !named; i++) {
                for (j = 0; j < g_sv[i].count; j++) named |= sv_same(g_sv[i].tex[j], g_sv_unr[k].name);
            }
            if (!named) continue;
            if (!out->maps_unread) n = (size_t)snprintf(line, sizeof(line), "matsurvey   %s: texture files found, not read:", car);
            out->maps_unread++;
            if (n + 240 < sizeof(line)) n += (size_t)snprintf(line + n, sizeof(line) - n, " %s (%s);", g_sv_unr[k].file, g_sv_unr[k].kind);
        }
        if (out->maps_unread) log(line);
    }
    out->pose_moved = spin_pose_report(log, car, &out->pose_most_mm);
    {
        /* The showroom car's shadow (spec_ombres 2.4, 6.2): its word, and its own receiving parts of the scene's moving
           list, which take its map only when it is written DYNAMIC. */
        const SpinModelShadow *sh = g_m ? &g_m->shadow : 0;
        int p;
        if (sh && sh->valid) {
            out->room_word = sh->spec.dynamic_mode ? 1 : 2;
            for (p = 0; p < g_part_count; p++) out->room_self += g_parts[p].recv && g_parts[p].recv_mobile && !g_parts[p].scene;
            snprintf(line, sizeof(line), "matsurvey   %s: showroom shadow written %s: %s; %d own receiving parts%s", car,
                     out->room_word == 1 ? "DYNAMIC" : "TRUE / STATIC", out->room_word == 1 ? "the floor takes it" : "no moving receiver takes it (not the floor)",
                     out->room_self, out->room_self ? (out->room_word == 1 ? " take it" : " do not take it") : "");
            log(line);
        }
    }
}

/* ---- the rain on the cars' survey (port tool: matsurvey with "matrain", spin_rain_report) ----
   Each material of the model being loaded named (its GMT name, its level's shader, how its draws take the rain:
   shaders.c shader_rain_kind), then the race model's parts as rain_expo_prepare finds them (rain_survey_parts). */
int g_rsv_on;
RsvMat *g_rsv_mat;
int g_rsv_mat_cap;

void spin_rain_survey(int on) {
    g_rsv_on = on != 0;
}

static void rsv_name(int i, const GmtMaterial *m, const RMat *r) {
    if (!g_rsv_on || i < 0) return;
    if (i >= g_rsv_mat_cap) {
        int c = i + 64;
        RsvMat *grown = realloc(g_rsv_mat, (size_t)c * sizeof(RsvMat));
        if (!grown) return;
        memset(grown + g_rsv_mat_cap, 0, (size_t)(c - g_rsv_mat_cap) * sizeof(RsvMat));
        g_rsv_mat = grown;
        g_rsv_mat_cap = c;
    }
    /* a material new to the model (its rank the count so far): the first GMT material of it keeps its name */
    if (i >= g_mat_count) {
        str_copy(g_rsv_mat[i].name, sizeof(g_rsv_mat[i].name), m->name);
        str_copy(g_rsv_mat[i].drawn, sizeof(g_rsv_mat[i].drawn), shader_drawn_name(m, r));
        g_rsv_mat[i].kind = (int8_t)shader_rain_kind(r);
        g_rsv_mat[i].mod = (uint8_t)shader_survey_mod(r);
    }
}

/* The model's material for a GMT material: states and program at its level, the maps of its stages but the base. */
int spin_mat_for(const GmtMaterial *m) {
    SpinMat sm;
    int s, i;
    memset(&sm, 0, sizeof(sm));
    shader_resolve(m, SHADER_MODEL, &sm.r);
    sv_material(m, &sm.r);
    if (sm.r.prog >= 0) {
        for (s = RS_T1; s < RS_COUNT; s++) {
            int st = sm.r.stage[s], k;
            const GmtStage *gs;
            if (st < 0 || st >= m->stage_count) continue;
            gs = &m->stages[st];
            if (s != RS_CUBE && gs->frames > 1 && gs->seq_count > 0) {
                /* a stage with several images: the file of each entry of its order (spec_objets_etat 3.1) */
                sm.tex[s] = want_stage(gs, 0, gs->seq[0]);
                for (k = 1; k < STAGE_IMAGES && k < gs->seq_count; k++)
                    sm.img[s][k] = gs->seq[k] == gs->seq[0] ? sm.tex[s] : want_stage(gs, 0, gs->seq[k]);
                continue;
            }
            if (s == RS_CUBE && !tex_kind_of(gs)) {
                /* its name's texture is 2D (tex_kind_of): sampled as Direct3D samples it, in the stage's addressing */
                int rank = st - sm.r.first, a = rank >= 0 && rank < 8 ? sm.r.addr[rank] : 0;
                int clamp = (a & GFX_ADDR_SET) && (GFX_ADDR_U(a) == GFX_ADDR_CLAMP || GFX_ADDR_V(a) == GFX_ADDR_CLAMP);
                sm.tex[s] = want_stage(gs, clamp ? 3 : 2, -1);
                continue;
            }
            sm.tex[s] = want_stage(gs, s == RS_CUBE, -1);
        }
    }
    for (i = 0; i < g_mat_count; i++) {
        if (memcmp(&g_mats[i], &sm, sizeof(sm)) == 0) {
            rsv_name(i, m, &sm.r);
            return i;
        }
    }
    if (!LIST_ROOM(g_m->mats, g_m->mat_cap, g_mat_count + 1)) return -1;
    g_mats[g_mat_count] = sm;
    rsv_name(g_mat_count, m, &sm.r);
    return g_mat_count++;
}
