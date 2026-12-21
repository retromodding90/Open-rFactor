/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The model's meshes made from the GMTs: the shadow casters and receivers, the lit materials, the meshes adopted
   into parts, the tyres' pivots, the model's measure and the lamps' faces. */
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

/* An instance whose own meshes cast: the line of its caster (the last one read). */
static void inst_cast(const MeshReq *r) {
    if (r->inst < 0) return;
    g_inst[r->inst].has_cast = 1;
    g_inst[r->inst].cast_spec = r->sspec;
    g_inst[r->inst].cast_spec.lod_out = r->lod_out;
    g_inst[r->inst].cast_spec.blot = 0;
}

/* The model's shadow is the caster of its top instance (spec_ombres 1.4): the last one read keeps it. c, r: its mesh's
   sphere (the box's centre, half its diagonal). */
/* The receivers of the shadows as the game lists them (spec_ombres 1.3, read again): a ShadowReceiver mesh is listed
   with its own instance when that instance is a top instance of the scene (no parent: the GEN's SLOT<ID>), and the
   scene's lists of receivers hold those instances only; a ShadowReceiver mesh of a child instance joins its parent's
   own list, which a shadow reaches only when that parent is itself listed (a top instance with a receiving mesh of its
   own); a mesh deeper down is in a list no shadow reads. So a car whose body (its top instance's meshes) does not
   receive receives on none of its parts, whatever their lines say (the showroom's spinner GENs: the Panoz Esperante
   GT's bumpers, skirts and mirrors, never darkened by the car's own shadow in the game, the user's captures). */
void receivers_by_top(void) {
    unsigned char *own;
    int p;
    if (g_inst_count <= 0) return;
    own = calloc((size_t)g_inst_count, 1);
    if (!own) return;
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        if (part->recv && !part->scene && part->instance >= 0 && part->instance < g_inst_count) own[part->instance] = 1;
    }
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        int in = part->instance, up;
        if (!part->recv || part->scene || in < 0 || in >= g_inst_count) continue;
        up = g_inst[in].parent;
        /* a top instance's own mesh; a child's, its parent a listed top instance */
        if (up < 0 || up >= g_inst_count) continue;
        if (g_inst[up].parent < 0 && own[up]) continue;
        part->recv = 0;
    }
    free(own);
}

void model_shadow(const MeshReq *r, const float c[3], float radius) {
    SpinModelShadow *s = &g_m->shadow;
    inst_cast(r);
    if (r->inst < 0 || g_inst[r->inst].parent >= 0 || !(radius > 0.0f)) return;
    memset(s, 0, sizeof(*s));
    s->valid = 1;
    s->inst = r->inst;
    s->spec = r->sspec;
    s->spec.lod_out = r->lod_out;
    str_copy(s->blot, sizeof(s->blot), r->blot);
    memcpy(s->c, c, sizeof(s->c));
    s->r = radius;
}

/* A ShadowObject's mesh, kept for the shadow map alone: its positions in a buffer of its own. */
void shadow_mesh_add(const MeshReq *r, const GmtMesh *mesh) {
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f}, c[3];
    int i, v, k, first = g_m->shobj_count;
    inst_cast(r);
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            for (k = 0; k < 3; k++) {
                float s = mesh->prims[i].verts[(size_t)v * 8 + k];
                if (s < mn[k]) mn[k] = s;
                if (s > mx[k]) mx[k] = s;
            }
        }
    }
    if (mx[0] < mn[0]) return;
    for (k = 0; k < 3; k++) c[k] = 0.5f * (mn[k] + mx[k]);
    i = 0;
    while (i < mesh->prim_count) {
        SpinShadowMesh *s;
        float *buf;
        uint16_t *idx;
        int j, vn = 0, in = 0, vb = 0, ib = 0;
        for (j = i; j < mesh->prim_count; j++) {
            const GmtPrim *prim = &mesh->prims[j];
            if (!prim->verts || !prim->indices || prim->vcount <= 0 || prim->icount < 3) continue;
            if (vn && vn + prim->vcount > 65536) break;
            vn += prim->vcount;
            in += prim->icount;
        }
        if (!vn) break;
        if (g_m->shobj_count >= g_m->shobj_cap) {
            int cap = g_m->shobj_cap ? g_m->shobj_cap * 2 : 4;
            SpinShadowMesh *grown = realloc(g_m->shobj, (size_t)cap * sizeof(SpinShadowMesh));
            if (!grown) break;
            g_m->shobj = grown;
            g_m->shobj_cap = cap;
        }
        buf = malloc(sizeof(float) * 3u * (size_t)vn);
        idx = malloc(sizeof(uint16_t) * (size_t)in);
        if (!buf || !idx) {
            free(buf);
            free(idx);
            break;
        }
        for (; i < j; i++) {
            const GmtPrim *prim = &mesh->prims[i];
            if (!prim->verts || !prim->indices || prim->vcount <= 0 || prim->icount < 3) continue;
            for (v = 0; v < prim->vcount; v++) memcpy(buf + (size_t)(vb + v) * 3, prim->verts + (size_t)v * 8, 3 * sizeof(float));
            for (v = 0; v < prim->icount; v++) idx[ib + v] = (uint16_t)(prim->indices[v] + vb);
            vb += prim->vcount;
            ib += prim->icount;
        }
        s = &g_m->shobj[g_m->shobj_count];
        memset(s, 0, sizeof(*s));
        s->vbo = gfx_buf_new();
        s->ibo = gfx_buf_new();
        if (!gfx_buf_data(s->vbo, GFX_VERTICES, sizeof(float) * 3u * (size_t)vn, buf, 0, "car shadow mesh") ||
            !gfx_buf_data(s->ibo, GFX_INDICES, sizeof(uint16_t) * (size_t)in, idx, 0, "car shadow mesh")) {
            gfx_buf_free(&s->vbo);
            gfx_buf_free(&s->ibo);
            free(buf);
            free(idx);
            continue;
        }
        free(buf);
        free(idx);
        s->icount = in;
        s->instance = r->inst;
        s->lod_in = r->lod_in;
        s->lod_out = r->lod_out;
        memcpy(s->lod_c, c, sizeof(c));
        g_m->shobj_count++;
    }
    if (g_m->shobj_count > first) {
        model_shadow(r, c, 0.5f * sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) + (mx[2] - mn[2]) * (mx[2] - mn[2])));
    }
}

/* ---- ~Lit Instruments (port choice; PORTING "Lit instruments with the headlights (port choice)") ----
   What a race car's part is lit as while its car's headlights are on in the dark (shaders.c shader_backlight): the
   instruments the port knows, by one rule for every car and mod:
   - the cockpit info's: a gauge's face, a readout or the LCD the port draws into (their needles and glyphs are in the
     face), and a material the cockpit info names though the game does not draw into it (a gauge's Background, given or
     the game's default and fallbacks, or a readout's Background material: a dial left as its file's picture);
   - the model's own displays the cockpit info does not name: a material whose name or base map's name holds a word of
     k_lit_face (a screen, a dial, a cluster, a needle of its own mesh); a word of k_lit_soft: a switch, a button
     (softer). No file says it otherwise: the words were taken from the installed cars' materials (PORTING);
   - never for the model's own: a material whose name or map's name holds a word of k_lit_not (glass, a reflection layer,
     what frames a face, a lamp, a word that only holds one of k_lit_face: ATTACH), an LED (a map with images: its state
     is its picture; a name starting with LED, or ending with two digits: one slot of a row, as the game's RPM LEDs
     <prefix>00..31, spec_aiguilles 5), a glow (added: ONE as the destination's factor).
   A map the model marks a render target (stage flag 0x2) is not a sign by itself: the game draws only into the faces the
   cockpit info names, and the installed models mark a glove box, pedals or a whole cabin's map so. The LEDs the cockpit
   drives and the mirror are already drawn unlit when on (SHADE_UNLIT); the rest of the cabin is the game's. */
static const char *const k_lit_face[] = {"LCD", "SCREEN", "DISP", "MFD", "MOTEC", "GPS", "NAVI", "DIGI", "GAUGE", "DIAL", "SPEEDO", "TACH"};
static const char *const k_lit_soft[] = {"BUTTON", "SWITCH", "BTN"};
static const char *const k_lit_not[] = {"WIND",     "GLASS", "DIRT", "LENS",  "VISOR", "BANNER", "SURROUND",
                                        "RING",     "BEZEL", "REFL", "_REF",  "LIGHT", "ATTACH", "NAVIGAT"};
/* The log's list of what a model's load lit (lit_report): by the cockpit info, by the model, its switches; then the
   pictures ~Lit Cockpit Pictures switches (head_image_part). */
static PLAT_THREAD_LOCAL char g_lit_names[4][480];

static int names_have(const GmtMaterial *m, const char *const *words, size_t count) {
    size_t i;
    for (i = 0; i < count; i++) {
        if (str_contains_ci(m->name, words[i]) || str_contains_ci(m->texture, words[i])) return 1;
    }
    return 0;
}

static void lit_note(int list, const char *name) {
    char *l = g_lit_names[list];
    size_t n = strlen(l), k = strlen(name);
    const char *p;
    for (p = l; (p = strstr(p, name)) != 0; p += k) {
        if ((p == l || p[-1] == ' ') && (p[k] == ' ' || !p[k])) return;
    }
    if (n + k + 2 < sizeof(g_lit_names[0])) snprintf(l + n, sizeof(g_lit_names[0]) - n, " %s", name);
}

/* named: the current set's cockpit info names this material (cockpit_names), 0 when its instruments are not bound. */
static uint8_t lit_class(const SpinPart *part, const GmtMaterial *m, int named) {
    size_t n = strlen(m->name);
    if (part->dash > 0 || named) {
        if (named || cockpit_is_face(part->dash)) {
            lit_note(0, m->name);
            return SHADE_BACKLIT;
        }
        return 0;
    }
    if (m->frames > 1 || part->dst_blend == 2 || strncasecmp(m->name, "LED", 3) == 0 ||
        (n >= 2 && isdigit((unsigned char)m->name[n - 1]) && isdigit((unsigned char)m->name[n - 2])) ||
        names_have(m, k_lit_not, sizeof(k_lit_not) / sizeof(k_lit_not[0]))) {
        return 0;
    }
    if (names_have(m, k_lit_face, sizeof(k_lit_face) / sizeof(k_lit_face[0]))) {
        lit_note(1, m->name);
        return SHADE_BACKLIT;
    }
    if (names_have(m, k_lit_soft, sizeof(k_lit_soft) / sizeof(k_lit_soft[0]))) {
        lit_note(2, m->name);
        return SHADE_BACKLIT_SOFT;
    }
    return 0;
}

/* The log's line of the model just loaded (and its list emptied for the next one). */
void lit_report(const char *who) {
    char line[1700];
    snprintf(line, sizeof(line), "lit instruments%s (~Lit Instruments %g): by the cockpit info%s; by the model%s; switches%s", who,
             (double)port_value(PORT_LIT_INSTRUMENTS), g_lit_names[0][0] ? g_lit_names[0] : " none", g_lit_names[1][0] ? g_lit_names[1] : " none",
             g_lit_names[2][0] ? g_lit_names[2] : " none");
    glview_log(line);
    if (port_on(PORT_LIT_COCKPIT_PICTURES)) {
        snprintf(line, sizeof(line), "lit cockpit pictures%s (~Lit Cockpit Pictures):%s", who,
                 g_lit_names[3][0] ? g_lit_names[3] : " none");
        glview_log(line);
    }
    memset(g_lit_names, 0, sizeof(g_lit_names));
}

/* adopt_mesh's mesh and the tables of its materials, for each of its primitives. */
typedef struct MeshAdopt {
    GmtMesh *mesh;
    int inst, light;
    float lod_in, lod_out;
    signed char *livery_for; /* each material's livery slot + 1, 0 */
    int *mat_for;            /* each material's block */
    TexUse *use_for;         /* each material's texture use */
    float mn[3], mx[3];      /* the whole mesh's box */
} MeshAdopt;

/* A part from a primitive of the mesh: its vertices taken over, its LOD and spheres, its material's block, its
   defaults. */
static void prim_part_init(const MeshAdopt *a, SpinPart *part, GmtPrim *prim, int i) {
    const GmtMesh *mesh = a->mesh;
    const int *mat_for = a->mat_for;
    const float *mn = a->mn, *mx = a->mx;
    int mat = prim->material, inst = a->inst, k;
    part->lay = g_adopt_lay;
    for (k = 0; k < 3; k++) part->lod_c[k] = mx[0] >= mn[0] ? (mn[k] + mx[k]) * 0.5f : 0.0f;
    memcpy(part->mesh_c, part->lod_c, sizeof(part->mesh_c));
    part->omni = (mesh->flags & 0x4000000u) != 0;
    memcpy(part->omni_c, mesh->sphere, sizeof(part->omni_c));
    part->omni_r = mesh->sphere[3];
    part->mesh_r = mx[0] >= mn[0] ? 0.5f * sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) +
                                                 (mx[2] - mn[2]) * (mx[2] - mn[2]))
                                  : -1.0f;
    part->verts = prim->verts;
    part->indices = prim->indices;
    part->vcount = prim->vcount;
    part->icount = prim->icount;
    part->uv4 = prim->uv4;
    part->colors = prim->colors;
    part->bump = prim->bump;
    prim->verts = 0;
    prim->indices = 0;
    prim->uv4 = 0;
    prim->colors = 0;
    prim->bump = 0;
    part->mat = mat >= 0 && mat < mesh->material_count ? mat_for[mat] : -1;
    part->tex = 0;
    part->src_blend = 2;
    part->dst_blend = 1;
    part->scene = 0;
    part->overlay = 0;
    part->corner = 0;
    part->alpha_test = 0;
    part->dent = DENT_NONE;
    part->dp = 0;
    part->instance = inst;
    part->light = LIGHT_NONE;
    part->disc = 0;
    part->dash = 0;
    part->lit = 0;
    part->generic = -1;
    part->lod_in = a->lod_in;
    part->lod_out = a->lod_out;
    part->frame_count = 0;
    part->seq = 0;
    part->seq_count = 0;
    part->bf_at = part->bf_n = 0;
    part->vbo = part->ibo = 0;
    memset(&part->ta, 0, sizeof(part->ta));
    part->ta.clock = -1;
    part->ta_view = 0;
    part->ta_applied = -1;
    part->anim_at = -1;
    part->mesh_no = g_m->mesh_serial;
    part->prim_rank = i;
    part->wt_blade = 0;
    part->susp = 0;
    part->spin_img = 0;
    part->head_image = 0;
    g_pend[g_part_count].name[0] = 0;
    g_pend_slot[g_part_count] = 0;
}

/* A part whose base stage has images: their files, unless its lamp loaded them. */
static void part_files(SpinPart *part, const GmtMaterial *m, TexUse *use) {
    int f;
    if (part->frame_count) return;
    frame_room(part, m->frames);
    for (f = 0; f < part->frame_count; f++) *part_frame(part, f) = upload_named(m->texture, f, use, 0);
    part->seq = m->seq;
    part->seq_count = m->seq_count;
}

/* Its animation's counter, each car with its own (spec_circuits 11, spec_objets_etat 6). */
static void part_clock(SpinPart *part, const GmtMaterial *m, const GmtStage *st) {
    texanim_init(&part->ta, texanim_clock(m->name, st ? st->anim_rate : 0.0f), st ? st->anim_type : 0, m->seq,
                 m->seq_count);
    if (part->ta.clock >= 0) {
        /* Its rank among the model's animated parts; the cars' copies are made again with the new count. */
        part->anim_at = (int16_t)g_m->anim_parts++;
        free(g_m->anim);
        g_m->anim = 0;
        g_m->anim_slots = 0;
    }
}

/* The car's instruments are bound to this model's materials: a race car's, an opponent's only with Load Opponent
   Cockpits (spec_aiguilles 4.1, spec_lcd_tableau 2). */
static int instruments_bound(void) {
    return g_variant == VARIANT_RACE && (!g_keep_cockpit || settings_value("Load Opponent Cockpits", 1) >= 0.5f);
}

/* ~Lit Cockpit Pictures (port choice; PORTING "Lit cockpit pictures with the headlights (port choice)"). The game
   switches with the headlights the images of the head lamps' glows only (HLGLO_DS, HLGLO_PS: image 1 lit, 0 off,
   spec_phares 5.1) and draws no lamp's instance from the cockpit (spec_retros_cockpit 3.2). The port gives the glows'
   rule to the pictures of the instances the game's LEDs are on (COCKPIT and the steering wheel, spec_aiguilles 5)
   whose base stage has several images and the animation mode 0, none: the cabins' LEDs and shift lights the cockpit
   does not drive carry the modes 5 and 6 of the lights the code sets, as the glows do (the PORTING section: the count
   in the installed mods). None of the instruments the cockpit drives (an LED, a gauge, a readout, the mirror), with
   the instruments bound. */
static int head_image_part(const SpinPart *part, const GmtMaterial *m, int inst, int light) {
    const GmtStage *st = m->base >= 0 && m->base < m->stage_count ? &m->stages[m->base] : 0;
    if (!port_on(PORT_LIT_COCKPIT_PICTURES) || !instruments_bound() || inst < 0 || light != LIGHT_NONE || !st) return 0;
    /* By name: the instances are classified (show, steering) after their meshes are adopted (classify_instances). */
    if (strcasecmp(g_inst[inst].name, "COCKPIT") != 0 && strcasecmp(g_inst[inst].name, "WHEEL") != 0) return 0;
    return m->frames > 1 && m->seq_count > 0 && st->anim_type == 0 && !part->spin_img && !part->bf_n && !part->dash &&
           !part->frame_count;
}

/* A part's material: its texture or livery map, its blending and test, its lamps' and gauges' images, its disc glow,
   the BACKFIRE's images, the rear view's mirror. */
static void prim_part_material(const MeshAdopt *a, SpinPart *part, int mat) {
    const GmtMesh *mesh = a->mesh;
    const signed char *livery_for = a->livery_for;
    TexUse *use_for = a->use_for;
    int light = a->light, inst = a->inst;
    const GmtMaterial *m = &mesh->materials[mat];
    /* The livery map (bind_pending), else the material's own texture. */
    g_pend_slot[g_part_count] = livery_for[mat];
    str_copy(g_pend[g_part_count].name, sizeof(g_pend[0].name), m->texture);
    g_pend[g_part_count].frame = m->frame;
    g_pend[g_part_count].use = use_for[mat];
    part->generic = generic_slot(m->name);
    /* Blending only with the material's 0x20 / 0x40000; the test only with a chroma stage of its level (0x800 is
       the double-sided bit, spec_shaders 6.1). */
    if (part->mat >= 0) {
        part->src_blend = g_mats[part->mat].r.src;
        part->dst_blend = g_mats[part->mat].r.dst;
        part->alpha_test = g_mats[part->mat].r.test;
    } else {
        part->src_blend = 2;
        part->dst_blend = 1;
        part->alpha_test = 0;
    }
    /* Lamps switch by texture frame: 00 off, 01 lit (tail light when 3 frames), last = brake. */
    if (light != LIGHT_NONE && m->frames > 1) {
        int f;
        part->light = light;
        frame_room(part, m->frames);
        for (f = 0; f < part->frame_count; f++) {
            *part_frame(part, f) = upload_named(m->texture, f, &use_for[mat], 0);
        }
        part->seq = m->seq;
        part->seq_count = m->seq_count;
        if (light == LIGHT_HEAD) lamp_glow_note(m);
    }
    {
        /* spec_circuits 11: WARNINGLIGHT's animated maps, and any material whose base stage plays by itself (modes
           1 to 4), keep the game's animation; its files are loaded as a lamp's. */
        const GmtStage *st = m->base >= 0 && m->base < m->stage_count ? &m->stages[m->base] : 0;
        int moves = st && texanim_moves(st->anim_type);
        /* spec_objets_etat 2: a race car's tyre instance whose base stage has images shows the one of its wheel's
           spin; a TREAD material that of the compound (3). */
        int spin = light == LIGHT_NONE && m->frames > 1 && m->seq_count > 0 && spin_tyre_instance(inst);
        int tread = spin && (strcasecmp(m->name, "TREAD") == 0 || strcasecmp(m->name, "TREADMED") == 0 ||
                             strcasecmp(m->name, "TREADLOW") == 0);
        /* A lamp too (spec_objets_etat 6): the image it shows is the entry of the playback order at the counter
           its state sets, each car with its own. */
        if (m->frames > 1 && m->seq_count > 0 && (light != LIGHT_NONE || moves || spin)) {
            if (!part->frame_count && spin && !moves) {
                spin_frames(part, m, tread, &use_for[mat]);
                part->seq = m->seq;
                part->seq_count = m->seq_count;
            } else {
                part_files(part, m, &use_for[mat]);
            }
            part->spin_img = (uint8_t)(spin ? (tread ? 2 : 1) : 0);
            part_clock(part, m, st);
        }
    }
    if (disc_glow_material(m)) {
        part->disc = -1;
    }
    /* BACKFIRE's animated material (spec_effets 7.2): its images <base>00.. are loaded with the mesh, as the lamps'
       (33 at most: image 0 and the 32 an animation can show). */
    if (inst >= 0 && strcasecmp(g_inst[inst].name, "BACKFIRE") == 0 && m->frames > 1) {
        int f, n = m->frames < 33 ? m->frames : 33;
        if (g_m->bf_used + n <= 32767 && LIST_ROOM(g_m->bf_tex, g_m->bf_cap, g_m->bf_used + n)) {
            part->bf_at = (short)g_m->bf_used;
            for (f = 0; f < n; f++) g_m->bf_tex[g_m->bf_used + f] = upload_named(m->texture, f, &use_for[mat], 0);
            g_m->bf_used += n;
            part->bf_n = (short)n;
        }
    }
    /* The scene's texture MIRROR (spec_retros_cockpit 1.8): every car's part that draws it shows the rear view's
       map, a cockpit's mirror or an opponent body's outside mirror, whatever Load Opponent Cockpits. The
       instruments are bound for the player's car, and for an opponent only with Load Opponent Cockpits
       (spec_aiguilles 4.1, spec_lcd_tableau 2: unbound, its dials keep the file's picture). */
    if (g_variant == VARIANT_RACE && m->base >= 0 && m->base < m->stage_count && cockpit_mirror_stage(&m->stages[m->base])) {
        part->dash = cockpit_bind_mirror();
    } else if (instruments_bound()) {
        CockpitIo io = {cockpit_load, cockpit_read, 0};
        /* The render-target bit of the first stage of the level drawn (gmt.c keeps the stage flags). */
        int target = m->base >= 0 && m->base < m->stage_count && (m->stages[m->base].flags & GMT_STAGE_TARGET) != 0;
        {
            /* The gauges' maps and the faces they are drawn on belong to the essentials (GPU budget). */
            int was = glview_mem_category(GLM_ESSENTIAL);
            part->dash = cockpit_bind(m->name, m->texture, target, &io);
            glview_mem_category(was);
        }
        if (cockpit_frame(part->dash) >= 0 && part->light == LIGHT_NONE && frame_room(part, 2)) {
            *part_frame(part, 0) = upload_named(m->texture, 0, &use_for[mat], 0);
            *part_frame(part, 1) = upload_named(m->texture, 1, &use_for[mat], 0);
        }
        part->lit = lit_class(part, m, cockpit_names(m->name, m->texture));
    } else if (g_variant == VARIANT_RACE) {
        part->lit = lit_class(part, m, 0);
    }
    if (head_image_part(part, m, inst, light)) {
        part->head_image = 1;
        part_files(part, m, &use_for[mat]);
        part_clock(part, m, &m->stages[m->base]);
        lit_note(3, m->name);
    }
}

void adopt_mesh(GmtMesh *mesh, int inst, int light, float lod_in, float lod_out) {
    /* One entry per material of the mesh (as many as its file has, gmt.h). */
    size_t nm = (size_t)(mesh->material_count > 0 ? mesh->material_count : 1);
    signed char *livery_for = malloc(nm * sizeof(*livery_for));
    int *mat_for = malloc(nm * sizeof(*mat_for));
    TexUse *use_for = malloc(nm * sizeof(*use_for));
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    MeshAdopt a;
    int i, k, v;
    if (!livery_for || !mat_for || !use_for) {
        free(livery_for);
        free(mat_for);
        free(use_for);
        return;
    }
    g_m->mesh_serial++;
    /* The livery maps of the car (generic materials), on the base stage unless ExtraNTexStage names another. An
       opponent body leaves them to the AI drawn with it (livery_tex); its part then keeps the material's own texture
       as the fallback. Other textures are bound by bind_pending once every mesh is in. */
    for (i = 0; i < mesh->material_count; i++) {
        int slot = generic_slot(mesh->materials[i].name);
        use_for[i] = material_use(&mesh->materials[i]);
        if (slot >= 0 && !g_m->generic_use[slot].flags) {
            g_m->generic_use[slot] = use_for[i];
        }
        if (slot >= 0 && !g_m->generic_own[slot][0]) {
            str_copy(g_m->generic_own[slot], sizeof(g_m->generic_own[0]), mesh->materials[i].texture);
            g_m->generic_own_frame[slot] = (short)mesh->materials[i].frame;
        }
        livery_for[i] = (signed char)(slot >= 0 && !g_body_load && livery_on_base(&g_player_set, slot) ? slot + 1 : 0);
        mat_for[i] = spin_mat_for(&mesh->materials[i]);
    }
    if (g_variant == VARIANT_RACE) {
        /* The scene's texture MIRROR is made by the first drawn stage that names it: at the end of each GMT's load,
           primitive by primitive in the file's order, each one's material (spec_retros_cockpit 1.8). */
        CockpitIo io = {cockpit_load, cockpit_read, 0};
        for (i = 0; i < mesh->prim_count; i++) {
            int mt = mesh->prims[i].material;
            if (mt >= 0 && mt < mesh->material_count) cockpit_mirror_note(&mesh->materials[mt], &io);
        }
    }
    /* The LOD distance is measured from the centre of the whole mesh (spec_perf 3.2). */
    for (i = 0; i < mesh->prim_count; i++) {
        for (v = 0; v < mesh->prims[i].vcount; v++) {
            for (k = 0; k < 3; k++) {
                float s = mesh->prims[i].verts[(size_t)v * 8 + k];
                if (s < mn[k]) mn[k] = s;
                if (s > mx[k]) mx[k] = s;
            }
        }
    }
    /* A part for each primitive (the game draws every one); a primitive past the heap's room is left out. */
    part_room(g_part_count + mesh->prim_count);
    a = (MeshAdopt){.mesh = mesh, .inst = inst, .light = light, .lod_in = lod_in, .lod_out = lod_out, .livery_for = livery_for,
                    .mat_for = mat_for, .use_for = use_for, .mn = {mn[0], mn[1], mn[2]}, .mx = {mx[0], mx[1], mx[2]}};
    for (i = 0; i < mesh->prim_count && part_room(g_part_count + 1); i++) {
        GmtPrim *prim = &mesh->prims[i];
        SpinPart *part = &g_parts[g_part_count];
        int mat = prim->material;
        prim_part_init(&a, part, prim, i);
        if (mat >= 0 && mat < mesh->material_count) prim_part_material(&a, part, mat);
        g_part_count++;
    }
    free(livery_for);
    free(mat_for);
    free(use_for);
}

/* The UV span of the parts adopted since `first` that wait for a texture (bind_pending), from their CPU meshes. */
void pending_spans(int first) {
    int p, v;
    for (p = first; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        float u0 = 1e9f, u1 = -1e9f, v0 = 1e9f, v1 = -1e9f;
        g_pend_span[p] = 0;
        if (!g_pend[p].name[0] || !part->verts) continue;
        for (v = 0; v < part->vcount; v++) {
            const float *s = part->verts + (size_t)v * 8;
            if (s[6] < u0) u0 = s[6];
            if (s[6] > u1) u1 = s[6];
            if (s[7] < v0) v0 = s[7];
            if (s[7] > v1) v1 = s[7];
        }
        if (part->vcount > 0) g_pend_span[p] = (u1 - u0) > (v1 - v0) ? (u1 - u0) : (v1 - v0);
    }
}

/* Textures of the parts adopted since `first`: the player's livery maps of the generic materials (upload_generic, in
   part order; a slot with no file leaves the part its material's texture), then the material textures. A texture is
   "repeated" when any of its parts spans 2 or more in u or v (pending_spans); a compressed one is then sent with mips
   when its stage wants them (make_tex). */
void bind_pending(int first) {
    unsigned slot_tex[GENERIC_SLOTS];
    unsigned char slot_done[GENERIC_SLOTS];
    int p, q;
    memset(slot_done, 0, sizeof(slot_done));
    for (p = first; p < g_part_count; p++) {
        int s = g_pend_slot[p] - 1;
        g_pend_slot[p] = 0;
        if (s < 0 || s >= GENERIC_SLOTS) continue;
        if (!slot_done[s]) {
            slot_tex[s] = upload_generic(s);
            slot_done[s] = 1;
        }
        if (slot_tex[s]) {
            g_parts[p].tex = slot_tex[s];
            g_pend[p].name[0] = 0;
        }
    }
    for (p = first; p < g_part_count; p++) {
        PendTex want;
        float most = 0;
        unsigned tex;
        if (!g_pend[p].name[0]) continue;
        want = g_pend[p];
        for (q = p; q < g_part_count; q++) {
            if (g_pend[q].frame == want.frame && strcasecmp(g_pend[q].name, want.name) == 0 && g_pend_span[q] > most) {
                most = g_pend_span[q];
            }
        }
        tex = upload_named(want.name, want.frame, &want.use, most >= 2.0f);
        for (q = p; q < g_part_count; q++) {
            if (g_pend[q].frame == want.frame && strcasecmp(g_pend[q].name, want.name) == 0) {
                g_parts[q].tex = tex;
                g_pend[q].name[0] = 0;
            }
        }
    }
}

static int tyre_pivot(float *px, float *pz) {
    static const char *const k_tyres[] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE"};
    float sx = 0.0f, sz = 0.0f;
    int found = 0, i, k, p, v;
    for (i = 0; i < g_inst_count; i++) {
        float minx = 1e9f, minz = 1e9f, maxx = -1e9f, maxz = -1e9f;
        int named = 0;
        for (k = 0; k < 4; k++) {
            named |= strcasecmp(g_inst[i].name, k_tyres[k]) == 0;
        }
        if (!named) {
            continue;
        }
        for (p = 0; p < g_part_count; p++) {
            if (g_parts[p].instance != i || g_parts[p].scene) {
                continue;
            }
            for (v = 0; v < g_parts[p].vcount; v++) {
                const float *s = g_parts[p].verts + (size_t)v * 8;
                if (s[0] < minx) minx = s[0];
                if (s[2] < minz) minz = s[2];
                if (s[0] > maxx) maxx = s[0];
                if (s[2] > maxz) maxz = s[2];
            }
        }
        if (minx <= maxx) {
            sx += (minx + maxx) * 0.5f;
            sz += (minz + maxz) * 0.5f;
            found++;
        }
    }
    if (found) {
        *px = sx / (float)found;
        *pz = sz / (float)found;
    }
    return found;
}

void measure(void) {
    int i, v;
    float minx = 1e9f, miny = 1e9f, minz = 1e9f;
    float maxx = -1e9f, maxy = -1e9f, maxz = -1e9f;
    float dx, dy, dz;
    for (i = 0; i < g_part_count; i++) {
        /* Glow quads reach out past the body. */
        if (g_parts[i].scene || g_parts[i].light || g_parts[i].disc ||
            (g_parts[i].instance >= 0 && !(g_inst[g_parts[i].instance].show & SHOW_OUTSIDE))) {
            continue;
        }
        for (v = 0; v < g_parts[i].vcount; v++) {
            const float *s = g_parts[i].verts + (size_t)v * 8;
            if (s[0] < minx) minx = s[0];
            if (s[1] < miny) miny = s[1];
            if (s[2] < minz) minz = s[2];
            if (s[0] > maxx) maxx = s[0];
            if (s[1] > maxy) maxy = s[1];
            if (s[2] > maxz) maxz = s[2];
        }
    }
    g_cx = (minx + maxx) * 0.5f;
    g_cy = (miny + maxy) * 0.5f;
    g_cz = (minz + maxz) * 0.5f;
    dx = maxx - minx;
    dy = maxy - miny;
    dz = maxz - minz;
    g_radius = sqrtf(dx * dx + dy * dy + dz * dz) * 0.5f;
    if (g_radius < 0.5f) {
        g_radius = 0.5f;
    }
    g_floor_lift = -miny;
    g_front_z = minz < 1e8f ? minz : -2.0f;
    if (g_variant == VARIANT_RACE && g_m->feel.ok) {
        /* The placement's front (spec_placement 3.3): the smallest z of the box of the root's meshes of the best mark
           (LODIn 0, then not a shadow object made, then not CollTarget: the feelers' box), of the four tyres, the four
           spindles, FWING and RWING (their meshes where the instance puts them). */
        static const char *const k_place[10] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE", "LFSPINDLE", "RFSPINDLE", "LRSPINDLE", "RRSPINDLE", "FWING", "RWING"};
        float z = g_m->feel.lo[2];
        for (i = 0; i < g_part_count; i++) {
            int inst = g_parts[i].instance, k;
            if (inst < 0 || g_parts[i].scene) continue;
            for (k = 0; k < 10 && strcasecmp(g_inst[inst].name, k_place[k]) != 0; k++) {
            }
            if (k == 10) continue;
            for (v = 0; v < g_parts[i].vcount; v++) {
                const float *s = g_parts[i].verts + (size_t)v * 8;
                if (s[2] < z) z = s[2];
            }
        }
        if (z < 1e8f) g_front_z = z;
    }
    /* The showroom turns the car about the mean x/z of its tyre instances, or about its origin with fewer than two. */
    if (g_variant == VARIANT_SPINNER) {
        float px = 0.0f, pz = 0.0f, ox, oz;
        if (tyre_pivot(&px, &pz) < 2) {
            px = pz = 0.0f;
        }
        ox = g_cx - px;
        oz = g_cz - pz;
        g_radius += sqrtf(ox * ox + oz * oz);
        g_cx = px;
        g_cz = pz;
    }
}

/* The lamps of one role (LIGHT_HEAD, LIGHT_BRAKE), car space: the faces that light up, those of the parts the game
   switches with the lamps (the materials with images of HLGLO_DS / HLGLO_PS, BLGLO_DS / BLGLO_PS: the parts of the pair,
   lamp_pairs), of the nearest level of detail that has them (the smallest LODIn: a far level may merge both lamps into
   one quad); split by the side of the body's centre plane (x against measure's centre) each triangle's centre lies on,
   whatever mesh holds it (one mesh may carry both lamps, a side several lamps); each side's lamp the centre of its
   faces weighted by their area. Both sides: out[0], out[1] and 2. One side only (a mod whose two instances carry the
   same mesh, or one of whose meshes never switches): the other side's lamp its mirror image across the centre plane,
   as head lamps and rear lamps come in pairs symmetric about the vehicle's median plane (ECE R48, their places in
   width), and 1. None: 0. *tris: the triangles read; meshes (port tool, the log): the meshes whose faces lie mostly on the first side,
   mostly on the second, and those carrying both lamps (a quarter of their area or more on each side). */
static int lamp_faces(int role, float out[2][3], int *tris, int meshes[3]) {
    double sum[2][4];
    float lod = 1e30f, want;
    int i, pass, s, k, half;
    int mesh_no[64], nm = 0;
    double mesh_area[64][2];
    *tris = 0;
    meshes[0] = meshes[1] = meshes[2] = 0;
    for (i = 0; i < g_part_count; i++) {
        if (g_parts[i].light == role && g_parts[i].verts && g_parts[i].icount >= 3 && g_parts[i].lod_in < lod) lod = g_parts[i].lod_in;
    }
    if (lod >= 1e30f) return 0;
    /* The head lamps' faces in the body's front half, the brake lamps' in its rear half (the nose against the centre
       gives the front's sign): a glow mesh may hold lamps of the other end too (the 997 GT3 RS's HLGLO_DS its tail
       lamps, lit with the headlights: faces from -1.65 to +2.13 m along, the head lamps then measured 1.09 m behind the
       centre). None in its half: a brake lamp all its faces (half 0), a head lamp none (below). */
    want = (g_front_z < g_cz ? -1.0f : 1.0f) * (role == LIGHT_HEAD ? 1.0f : -1.0f);
    half = 1;
    for (;;) {
        /* pass 0: the nearest level; pass 1, when it shows one side only: every level */
        for (pass = 0; pass < 2; pass++) {
            memset(sum, 0, sizeof(sum));
            *tris = 0;
            nm = 0;
            for (i = 0; i < g_part_count; i++) {
                const SpinPart *part = &g_parts[i];
                int t, m;
                if (part->light != role || !part->verts || (pass == 0 && part->lod_in > lod)) continue;
                for (m = 0; m < nm && mesh_no[m] != part->mesh_no; m++) {
                }
                if (m == nm && nm < 64) {
                    mesh_no[nm] = part->mesh_no;
                    mesh_area[nm][0] = mesh_area[nm][1] = 0.0;
                    nm++;
                }
                for (t = 0; t + 2 < part->icount; t += 3) {
                    const float *a = part->verts + (size_t)part->indices[t] * 8;
                    const float *b = part->verts + (size_t)part->indices[t + 1] * 8;
                    const float *c = part->verts + (size_t)part->indices[t + 2] * 8;
                    float e1[3], e2[3], n[3], area, ctr[3];
                    if (part->indices[t] >= part->vcount || part->indices[t + 1] >= part->vcount || part->indices[t + 2] >= part->vcount) continue;
                    for (k = 0; k < 3; k++) {
                        e1[k] = b[k] - a[k];
                        e2[k] = c[k] - a[k];
                        ctr[k] = (a[k] + b[k] + c[k]) / 3.0f;
                    }
                    if (half && (ctr[2] - g_cz) * want <= 0.0f) continue;
                    n[0] = e1[1] * e2[2] - e1[2] * e2[1];
                    n[1] = e1[2] * e2[0] - e1[0] * e2[2];
                    n[2] = e1[0] * e2[1] - e1[1] * e2[0];
                    area = 0.5f * sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    if (!(area > 0.0f)) continue;
                    s = ctr[0] >= g_cx;
                    for (k = 0; k < 3; k++) sum[s][k] += (double)area * ctr[k];
                    sum[s][3] += area;
                    if (m < nm) mesh_area[m][s] += area;
                    (*tris)++;
                }
            }
            if (sum[0][3] > 0.0 && sum[1][3] > 0.0) break;
        }
        if (!half || sum[0][3] > 0.0 || sum[1][3] > 0.0) break;
        /* Head lamps with no face in the front half light nothing ahead: the game's beam is its projector's, ahead of
           the car whatever glows (the Dodge_ChargerDAY's closed lights: its two head lamp instances take HLGLO_PS.GMT,
           the tail lamps alone, lit with the headlights; the beams came out of its tail). As without faces: the nose. */
        if (role == LIGHT_HEAD) {
            *tris = 0;
            return 0;
        }
        half = 0;
    }
    meshes[0] = meshes[1] = meshes[2] = 0;
    for (i = 0; i < nm; i++) {
        /* a mesh carries both lamps with a quarter of its area or more on each side (a stray face of a marker on the
           other side does not count) */
        double all = mesh_area[i][0] + mesh_area[i][1];
        if (!(all > 0.0)) continue;
        if (mesh_area[i][0] >= 0.25 * all && mesh_area[i][1] >= 0.25 * all) meshes[2]++;
        else meshes[mesh_area[i][1] > mesh_area[i][0]]++;
    }
    for (s = 0; s < 2; s++) {
        int from = sum[s][3] > 0.0 ? s : 1 - s;
        if (!(sum[from][3] > 0.0)) return 0;
        for (k = 0; k < 3; k++) out[s][k] = (float)(sum[from][k] / sum[from][3]);
        if (from != s) out[s][0] = 2.0f * g_cx - out[s][0];
    }
    return sum[0][3] > 0.0 && sum[1][3] > 0.0 ? 2 : 1;
}

/* The port's lamps of a car (lights.h LightsProjector.head, tail): each side's head lamp and brake lamp at the centre of
   the faces that light up (lamp_faces), car space. Without head lamp faces in the body's front half: its nose (measure: its front)
   at 0.65 m above its floor (ECE R48 puts dipped headlamps 0.5 to 1.2 m high), on its axis, both lamps there; without
   the brake lamps', each head lamp mirrored through the body's centre. */
void projector_lamps(void) {
    int nh, nt, th = 0, tt = 0, s, mh[3], mt[3];
    char line[400];
    nh = lamp_faces(LIGHT_HEAD, g_proj.head, &th, mh);
    nt = lamp_faces(LIGHT_BRAKE, g_proj.tail, &tt, mt);
    g_proj.head_mesh = nh ? th : 0;
    g_proj.tail_mesh = nt ? tt : 0;
    if (!nh) {
        for (s = 0; s < 2; s++) {
            g_proj.head[s][0] = g_cx;
            g_proj.head[s][1] = -g_floor_lift + 0.65f;
            g_proj.head[s][2] = g_front_z;
        }
    }
    if (!nt) {
        for (s = 0; s < 2; s++) {
            g_proj.tail[s][0] = g_proj.head[s][0];
            g_proj.tail[s][1] = g_proj.head[s][1];
            g_proj.tail[s][2] = 2.0f * g_cz - g_proj.head[s][2];
        }
    }
    if (g_proj.valid) {
        /* the GEN's folder and name */
        const char *gen = g_m->graphics, *c;
        int seps = 0;
        for (c = g_m->graphics + strlen(g_m->graphics); c > g_m->graphics; c--) {
            if ((c[-1] == '/' || c[-1] == '\\') && ++seps == 2) {
                gen = c;
                break;
            }
        }
        snprintf(line, sizeof(line),
                 "lamps: %s: head %s (%d triangles; meshes %d | %d, across %d) %.2f %.2f %.2f | %.2f %.2f %.2f; tail %s (%d triangles; "
                 "meshes %d | %d, across %d) %.2f %.2f %.2f | %.2f %.2f %.2f",
                 gen, nh == 2 ? "two sides" : nh ? "one side, mirrored" : "the nose", th, mh[0], mh[1], mh[2], (double)g_proj.head[0][0],
                 (double)g_proj.head[0][1], (double)g_proj.head[0][2], (double)g_proj.head[1][0], (double)g_proj.head[1][1],
                 (double)g_proj.head[1][2], nt == 2 ? "two sides" : nt ? "one side, mirrored" : "the head lamps mirrored", tt, mt[0], mt[1], mt[2], (double)g_proj.tail[0][0],
                 (double)g_proj.tail[0][1], (double)g_proj.tail[0][2], (double)g_proj.tail[1][0], (double)g_proj.tail[1][1],
                 (double)g_proj.tail[1][2]);
        glview_log(line);
    }
}
