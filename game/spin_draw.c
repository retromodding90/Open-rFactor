/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Drawing a car's parts: the cockpit's displays, the parts hidden or gone, the draw cache, the parts' textures and
   programs, the culling, the parts' order and the blended parts. */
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

void ffp_modelview(void) {
    if (g_ffp_loaded && !memcmp(g_ffp_mv, g_cur_mv, sizeof(g_ffp_mv))) return;
    memcpy(g_ffp_mv, g_cur_mv, sizeof(g_ffp_mv));
    gfx_basic_modelview(g_ffp_mv);
    g_ffp_loaded = 1;
}

/* After the cars: the basic program's model-view back to the scene's view, as the GL stack's pop gave it. */
void ffp_restore(const float *view) {
    if (g_ffp_loaded && memcmp(g_ffp_mv, view, sizeof(g_ffp_mv))) gfx_basic_modelview(view);
    g_ffp_loaded = 0;
}

/* Blended only with the material's 0x20 / 0x40000 (spec_shaders 6.1). */
int part_opaque(const SpinPart *part) {
    return !part_rmat(part)->blend;
}

/* ---- g7: the watched car's display modes (spec_retros_cockpit 3) ---- Each instance has the game's two switches:
   walked (its subtree is visited) and meshes (its own meshes are drawn). The watched car's mode (0 outside, 1 cockpit,
   2 TV cockpit, 3 nothing) sets them, then the pre-drawing of the view: the main view's or the rear view's. A part is
   drawn when its instance has its meshes on and it and every instance above it are walked. g_dv_mode -1: the car drawn
   is not the watched one (the outside rule of SHOW_OUTSIDE). */
int g_dv_mode = -1, g_dv_rear;

/* The first instance of that name (any case) under the root SLOT<ID>, as the game looks for it; -1 without. */
short dv_find(const char *name) {
    int i, root = -1;
    if (!name || !name[0]) return -1;
    for (i = 0; i < g_inst_count && root < 0; i++) {
        if (strcasecmp(g_inst[i].name, "SLOT") == 0) root = i;
    }
    if (strcasecmp(name, "SLOT") == 0) return (short)root;
    for (i = 0; i < g_inst_count; i++) {
        int up, guard;
        if (strcasecmp(g_inst[i].name, name) != 0) continue;
        for (up = g_inst[i].parent, guard = 0; up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++) {
            if (up == root) return (short)i;
        }
    }
    return -1;
}

void dv_roles(void) {
    static const char *const k_tire[4] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE"};
    static const char *const k_spindle[4] = {"LFSPINDLE", "RFSPINDLE", "LRSPINDLE", "RRSPINDLE"};
    short *r = g_m->disp_role;
    int k;
    char name[16];
    if (g_m->disp_roles_ok) return;
    r[DR_ROOT] = dv_find("SLOT");
    for (k = 0; k < 4; k++) {
        r[DR_TIRE0 + k] = dv_find(k_tire[k]);
        r[DR_SPINDLE0 + k] = dv_find(k_spindle[k]);
        r[DR_SUSPINS0 + k] = dv_find(g_m->susp_ins[k]);
    }
    r[DR_FWING] = dv_find("FWING");
    r[DR_RWING] = dv_find("RWING");
    for (k = 0; k < 12; k++) {
        snprintf(name, sizeof(name), "DEBRIS%d", k);
        r[DR_DEBRIS0 + k] = dv_find(name);
    }
    r[DR_COCKPIT] = dv_find("COCKPIT");
    r[DR_SUSPENSION] = dv_find("SUSPENSION");
    r[DR_HELMET] = dv_find("HELMET");
    r[DR_ARMS] = dv_find("ARMS");
    r[DR_BODY] = dv_find("BODY");
    if (r[DR_BODY] < 0) r[DR_BODY] = dv_find("DRIVER");
    r[DR_WHEEL] = dv_find("WHEEL");
    r[DR_INTACT] = dv_find(g_deactivate);
    r[DR_DAMAGED] = dv_find(g_activate);
    for (k = 0; k < g_m->ws_n; k++) {
        wslot_name(k, name, sizeof(name));
        g_m->ws[k].inst = dv_find(name);
    }
    g_m->disp_roles_ok = 1;
}

/* walk, meshes: 1 on, 0 off, -1 left as it is; whole: the instance's subtree too. */
static void dv_set(unsigned char *walk, unsigned char *mesh, int inst, int w, int m, int whole) {
    int i;
    if (inst < 0) return;
    if (w >= 0) walk[inst] = (unsigned char)w;
    if (m >= 0) mesh[inst] = (unsigned char)m;
    if (!whole) return;
    for (i = 0; i < g_inst_count; i++) {
        int up, guard;
        for (up = g_inst[i].parent, guard = 0; up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++) {
            if (up == inst) {
                if (w >= 0) walk[i] = (unsigned char)w;
                if (m >= 0) mesh[i] = (unsigned char)m;
                break;
            }
        }
    }
}

#define DV_ON(role) dv_set(walk, mesh, r[role], 1, 1, 0)
#define DV_TRAV(role) dv_set(walk, mesh, r[role], 1, 0, 0)
#define DV_OFF(role) dv_set(walk, mesh, r[role], 0, 0, 0)

/* The instances' switches of the watched car for its mode and the view drawn (rear: the rear view's pre-drawing, else the
   main view's), then which instances are drawn (g_dv_on). */
void dv_compute(int mode, int rear) {
    unsigned char *walk = g_dv_walk, *mesh = g_dv_mesh;
    const short *r;
    int self_tv = (int)settings_value("Self In TV Rearview", 0.0f), self_ck = (int)settings_value("Self In Cockpit Rearview", 0.0f);
    int knocked = g_gone_mask != 0, k, i;
    dv_roles();
    r = g_m->disp_role;
    if (g_inst_count > 0) {
        memset(walk, 1, (size_t)g_inst_count);
        memset(mesh, 1, (size_t)g_inst_count);
    }
    /* The mode. Mode 0: everything on, COCKPIT off (the port's knocked-off parts, its inactive variant and its debris
       keep their own rules: every loaded instance has its driver, wheels and debris shown). */
    if (mode == 0) {
        DV_OFF(DR_COCKPIT);
    } else {
        dv_set(walk, mesh, r[DR_ROOT], 0, 0, 1);
        DV_TRAV(DR_ROOT);
        if (mode == 1) {
            DV_ON(DR_FWING);
            if (self_ck & 1) {
                DV_ON(DR_RWING);
                DV_ON(DR_TIRE0 + 2);
                DV_ON(DR_TIRE0 + 3);
            }
            /* Wheels Visible In Cockpit and the cockpit info's FrontWheelsInCockpit (+0xCE4). */
            if (settings_value("Wheels Visible In Cockpit", 1.0f) != 0.0f && g_front_in_cockpit) {
                for (k = 0; k < 2; k++) {
                    DV_ON(DR_TIRE0 + k);
                    DV_ON(DR_SPINDLE0 + k);
                    DV_ON(DR_SUSPINS0 + k);
                }
                DV_ON(DR_SUSPENSION);
            }
            DV_ON(DR_ARMS);
            DV_ON(DR_WHEEL);
            DV_ON(DR_COCKPIT);
            DV_ON(knocked ? DR_DAMAGED : DR_INTACT);
        } else if (mode == 2) {
            if (self_tv & 1) {
                DV_ON(DR_RWING);
                DV_ON(DR_TIRE0 + 2);
                DV_ON(DR_TIRE0 + 3);
            }
            DV_ON(DR_FWING);
            for (k = 0; k < 2; k++) {
                DV_ON(DR_TIRE0 + k);
                DV_ON(DR_SPINDLE0 + k);
            }
            DV_ON(DR_SUSPENSION);
            for (k = 0; k < 4; k++) DV_ON(DR_SUSPINS0 + k);
            DV_ON(DR_ARMS);
            DV_ON(DR_WHEEL);
            for (k = 0; k < 12; k++) DV_ON(DR_DEBRIS0 + k);
            DV_ON(knocked ? DR_DAMAGED : DR_INTACT);
        }
    }
    /* The view's pre-drawing. */
    if (!rear) {
        if (mode == 0) {
            DV_ON(DR_ROOT);
            DV_TRAV(DR_COCKPIT);
            for (k = 0; k < 4; k++) DV_ON(DR_SUSPINS0 + k);
        } else if (mode == 1) {
            DV_TRAV(DR_ROOT);
            DV_ON(DR_COCKPIT);
            for (k = 0; k < 4; k++) DV_ON(DR_SUSPINS0 + k);
        } else if (mode == 2) {
            DV_ON(DR_ROOT);
            for (k = 0; k < 4; k++) DV_ON(DR_SUSPINS0 + k);
            DV_ON(DR_HELMET);
            DV_ON(DR_BODY);
            DV_ON(DR_ARMS);
        }
    } else if (mode == 0) {
        if (self_tv & 2) {
            DV_ON(DR_ROOT);
            for (k = 0; k < 4; k++) DV_ON(DR_SUSPINS0 + k);
        } else {
            DV_OFF(DR_ROOT);
        }
        if (self_tv & 4) DV_ON(DR_COCKPIT);
        else DV_OFF(DR_COCKPIT);
    } else if (mode == 1) {
        if (self_ck & 2) {
            DV_ON(DR_ROOT);
            for (k = 0; k < 4; k++) DV_ON(DR_SUSPINS0 + k);
        } else {
            DV_TRAV(DR_ROOT);
            for (k = 0; k < 4; k++) DV_TRAV(DR_SUSPINS0 + k);
        }
        if (self_ck & 4) DV_ON(DR_COCKPIT);
        else DV_TRAV(DR_COCKPIT);
    } else if (mode == 2) {
        DV_TRAV(DR_ROOT);
        DV_TRAV(DR_COCKPIT);
        for (k = 0; k < 4; k++) DV_TRAV(DR_SUSPINS0 + k);
        DV_TRAV(DR_HELMET);
        DV_TRAV(DR_ARMS);
        DV_TRAV(DR_BODY);
    }
    /* ~Wiper Files (the port's addition): the game draws its wipers in the outside's mode only (spec_retros_cockpit 5:
       WIPERLEFT, WIPERFIGHT and WIPERREAR are instances of the root's like the others, off in the cockpit's modes). A
       wiper file's turned pieces are drawn in the cockpit's modes too (the cockpit, the TV cockpit) as their View says
       (wf_view_on: a blade of the outside's only not from the cockpit, one of the cockpit's only nowhere else), they
       alone, not the rest of the mesh they were cut from, the instances above them walked without their meshes. The
       game's own wipers of a car whose files turn them (wf_slot: none) keep the game's rule. */
    if (g_m->wf_on) {
        int ck = r[DR_COCKPIT], ck_on = ck >= 0 && walk[ck] && mesh[ck];
        for (k = 0; k < g_m->ws_n; k++) {
            int in = g_m->ws[k].inst, on = in >= 0 ? wf_view_on(k, mode, rear, ck_on) : -1, up, guard = 0;
            if (on < 0) continue;
            dv_set(walk, mesh, in, on, on, 1);
            for (up = g_inst[in].parent; on && up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++)
                walk[up] = 1;
        }
    }
    for (i = 0; i < g_inst_count; i++) {
        int up, guard, on = walk[i] && mesh[i];
        for (up = g_inst[i].parent, guard = 0; on && up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++) on = walk[up];
        g_dv_on[i] = (unsigned char)on;
    }
}

#undef DV_ON
#undef DV_TRAV
#undef DV_OFF

int dv_screen_seen(void) {
    int root = g_m->disp_role[DR_ROOT];
    return g_dv_mode < 0 || !g_dv_rear || root < 0 || g_dv_mesh[root];
}

int spin_wheel_report(void (*log)(const char *line), const char *car) {
    char line[600];
    size_t n;
    int i, w = -1, up, guard;
    for (i = 0; i < g_inst_count && w < 0; i++) {
        if (g_inst[i].steering) w = i;
    }
    if (w < 0) return 0;
    dv_compute(1, 0);
    if (g_dv_on[w]) return 1;
    n = (size_t)snprintf(line, sizeof(line), "matsurvey   %s: its steering wheel (WHEEL) is not drawn in the cockpit's view; the instances above it:", car);
    for (up = g_inst[w].parent, guard = 0; up >= 0 && guard < g_inst_count && n + 40 < sizeof(line); up = g_inst[up].parent, guard++)
        n += (size_t)snprintf(line + n, sizeof(line) - n, " %s", g_inst[up].name);
    log(line);
    return 2;
}

void spin_set_display(int mode, int rear_view) {
    g_dv_mode = mode >= 0 && mode <= 3 ? mode : -1;
    g_dv_rear = rear_view != 0;
}

/* The wipers of every model, once a frame (every car, whatever its distance; spec_retros_cockpit 5). */
void spin_wipers_step(float dt) {
    int m, k;
    for (m = 0; m < 1 + g_body_slots; m++) {
        SpinModel *sm = g_models[m];
        if (!sm || sm->part_count <= 0) continue;
        /* The game's frame moves two of them, WIPERLEFT and WIPERFIGHT (the game's loop runs twice): WIPERREAR keeps
           the orientation it was loaded with (spec_objets_etat 9). The port's: a wiper file's blades of its own (slots
           3 on), and each blade's wait at the start (Delay=). */
        for (k = 0; k < sm->ws_n; k++) {
            if (k == 2) continue;
            if (sm->ws[k].wait > 0.0f) {
                sm->ws[k].wait -= dt;
                continue;
            }
            if (k < 2 || sm->ws[k].turn.rate[1] > 0.0f) rv_wiper_step(&sm->ws[k].turn, dt);
        }
    }
}

/* The piece an instance goes with: its own, else its nearest parent's (-1 none). */
int inst_gone(int i) {
    int depth;
    for (depth = 0; i >= 0 && i < g_inst_count && depth < g_inst_count; depth++) {
        if (g_inst[i].gone >= 0) return g_inst[i].gone;
        i = g_inst[i].parent;
    }
    return -1;
}

/* An instance in the piece's object (its instance or a child of it). */
/* The half (1 low, 2 high) whose object is being drawn (spin_draw_chunk), 0 none. */
int g_chunk_half;

/* The halves the air tore off the car drawn (2 bits a piece, physics_damage.c's cut), as its soft pieces have them
   now. */
static unsigned drawn_cut(void) {
    DentCar *dc = dent_car_of(g_draw_id, 0);
    return dc && dc->soft ? dc->soft->cut : 0u;
}

/* ~Part Needs A Support (support_prepare): the piece (PHYS_GONE bit) whose object carries an instance that never comes
   off and rested only on pieces' halves, once all of them are gone from the car drawn (its pieces knocked off,
   g_gone_mask; its halves the air tore off, drawn_cut): the first of them knocked off, else the first half torn off (in
   *half, 1 low or 2 high: that half's object; 0 the piece's); -1 on its car. */
int inst_carrier_half(int i, int *half) {
    unsigned on, gone = 0, cut;
    int b;
    *half = 0;
    if (!g_m->sup_ok || !g_m->inst_sup || i < 0 || i >= g_inst_count || !(on = g_m->inst_sup[i])) return -1;
    cut = drawn_cut();
    for (b = 0; b < PHYS_PARTS; b++) {
        unsigned c = cut >> (2 * b) & 3u;
        if (g_gone_mask >> (4 + b) & 1u) gone |= PHYS_SUP_BIT(b, 0) | PHYS_SUP_BIT(b, 1);
        if (c == 1) gone |= PHYS_SUP_BIT(b, 0);
        if (c == 2) gone |= PHYS_SUP_BIT(b, 1);
    }
    if (on & ~gone) return -1;
    for (b = 0; b < PHYS_PARTS; b++) {
        if ((on & (PHYS_SUP_BIT(b, 0) | PHYS_SUP_BIT(b, 1))) && (g_gone_mask >> (4 + b) & 1u)) return 4 + b;
    }
    for (b = 0; b < PHYS_PARTS; b++) {
        unsigned c = cut >> (2 * b) & 3u;
        if (c && (on & PHYS_SUP_BIT(b, (int)c - 1))) {
            *half = (int)c;
            return 4 + b;
        }
    }
    return -1;
}

static int inst_carrier(int i) {
    int half;
    return inst_carrier_half(i, &half);
}

int inst_in_piece(int i, int piece) {
    int depth, at = i, half;
    for (depth = 0; i >= 0 && i < g_inst_count && depth < g_inst_count; depth++) {
        if (g_inst[i].piece == piece) return 1;
        i = g_inst[i].parent;
    }
    /* What rested only on the piece goes with its object, what rested only on a half the air tore off with that half's. */
    if (inst_carrier_half(at, &half) != piece) return 0;
    return g_soft_which == SOFT_HALF ? half == g_chunk_half : half == 0;
}

/* Off on the car drawn: the piece it goes with knocked off (the game hides it; ~Part Needs A Support: the pieces it
   rested on all knocked off), or the damage file's switch (ActivateInstance on, DeactivateInstance off, once any piece
   is off). A piece drawn alone keeps its instances. */
int inst_off(int i) {
    const SpinInstance *in = &g_inst[i];
    int knocked = g_gone_mask != 0, gone;
    if (g_piece_only < 0 && (gone = inst_gone(i)) >= 0 && (g_gone_mask >> gone & 1u)) return 1;
    if (g_piece_only < 0 && inst_carrier(i) >= 0) return 1;
    return (in->act == 1 && !knocked) || (in->act == 2 && knocked);
}

/* The pass being drawn for the port's maps (spin_caster_pass, below): 0 none, 1 the sun's cascades, 2 the cars' cover map. */
int g_caster;
int part_hidden(const SpinPart *part) {
    const SpinInstance *in;
    /* the wiper tool's parts list hides some of the player's model */
    if (wt_hidden(part)) return 1;
    if (part->instance < 0) {
        return 0;
    }
    in = &g_inst[part->instance];
    if (inst_off(part->instance) || (in->vis & ~(g_run_mask & track_run_mask()))) {
        return 1;
    }
    /* A car whose driver has left it is drawn empty (with the driver flag off). */
    if (in->driver && g_draw_ghost && !g_ghost_driver) return 1;
    /* The cars' cover map (~Rain Car Shelter): the outside body covers its cockpit, whatever the view. */
    if (g_caster == 2 && (in->show & SHOW_OUTSIDE)) return 0;
    if (g_dv_mode >= 0) return !g_dv_on[part->instance];
    return !(in->show & (g_view_mode == SPIN_VIEW_COCKPIT ? SHOW_COCKPIT : SHOW_OUTSIDE));
}

void spin_parts_begin(int every) {
    g_ps_on = 1;
    g_ps_every = every;
    g_ps_loads = 0;
    g_ps_meshes = g_ps_parts = 0;
    memset(g_ps_n, 0, sizeof(g_ps_n));
    memset(g_ps_list, 0, sizeof(g_ps_list));
    free(g_ps_req);
    free(g_ps_part);
    g_ps_req = 0;
    g_ps_req_n = 0;
    g_ps_part = 0;
    g_ps_part_n = 0;
}

/* Whether the showroom draws a car part at its distance d2 (squared), as draw_pass draws it (its LOD out of the
   question when lod is 0); else the cause, PS_*. (A load for carsurvey, spin_survey, reads no texel: its parts have no
   texture, none is called bare.) */
static int ps_part_cause(const SpinPart *part, float d2, int lod) {
    const SpinInstance *in = part->instance >= 0 ? &g_inst[part->instance] : 0;
    if (part->icount <= 0 || part->vcount <= 0) return PS_EMPTY;
    if (in && inst_off(part->instance)) return PS_OFF;
    if (in && (in->vis & ~(g_run_mask & track_run_mask()))) return PS_VIS;
    if (in && !(in->show & SHOW_OUTSIDE)) return PS_COCKPIT;
    if (!g_survey_fn && !part_opaque(part) && !part->tex) return PS_BARE;
    if (lod) {
        /* The game keeps LODIn and LODOut as the line writes them: a range that ends where it starts or before is
           empty (PORTING "What each cause of partsurvey is against the game"). ~Compound Tyre Meshes (port.h): a
           compound tyre's range while the first compound is mounted (a census's load has no car on the track). */
        float in, out;
        if (!part_lod_range(part, 0, &in, &out)) return PS_CMP_OTHER;
        if (out <= in) return PS_LOD_NEVER;
        if (d2 < in * in || d2 >= out * out) return PS_LOD_NONE;
    }
    return -1;
}

/* The causes' names, by PS_*. */
static const char *const k_ps_cause[PS_CAUSES] = {
    "taken from the showroom's files", "not found", "not read as a GMT", "GEN lines that found nothing", "empty",
    "instance off", "visibility mask", "cockpit view only", "blended without a texture", "LOD, no level drawn",
    "LOD, another level drawn", "textures of the window's own file, not the pack's .DDS",
    "not drawn: Render= or Visible= of their line", "not drawn: their instance's Render=",
    "MeshFile lines that load no mesh (the game's key rule)", "LOD, drawn at no distance (LODOut not past LODIn)",
    "another compound's tyre (~Compound Tyre Meshes)"};

/* A car part's cause at d2, PS_LOD_NONE made PS_LOD_OTHER when another level of its instance is drawn there (the
   game's LOD); -1 drawn. */
static int ps_part_fate(int p, float d2) {
    const SpinPart *part = &g_parts[p];
    int c = ps_part_cause(part, d2, 1), k;
    if (c != PS_LOD_NONE || part->instance < 0) return c;
    for (k = 0; k < g_ps_part_n && k < g_part_count; k++) {
        if (k == p || g_ps_part[k] < 0 || g_parts[k].instance != part->instance) continue;
        if (ps_part_cause(&g_parts[k], d2, 1) < 0) return PS_LOD_OTHER;
    }
    return c;
}

/* With every: each MeshFile request of the load, its instance and what became of it (its parts drawn at d2, or why
   none is), then the instances and how many of their meshes are drawn. */
static void ps_list_every(void (*log)(const char *line), const char *car, float d2) {
    static const char *const k_hide[] = {"", "not drawn: Render= or Visible= of its line",
                                         "not drawn: its instance's Render=", "the shadow's mesh",
                                         "switched off in the showroom"};
    char line[400];
    int i, p, k;
    for (i = 0; i < g_ps_req_n; i++) {
        const PsReq *q = &g_ps_req[i];
        int parts = 0, drawn = 0, cause = -1;
        for (p = 0; p < g_ps_part_n && p < g_part_count; p++) {
            int c;
            if (g_ps_part[p] != i) continue;
            parts++;
            c = ps_part_fate(p, d2);
            if (c < 0) drawn++;
            else cause = c;
        }
        int n = snprintf(line, sizeof(line), "partlist   %s: mesh %d %s (%s): ", car, i + 1, q->name, q->inst);
        size_t at = n > 0 && (size_t)n < sizeof(line) ? (size_t)n : 0;
        if (q->hide != MESH_DRAWN && q->hide < sizeof(k_hide) / sizeof(k_hide[0]))
            snprintf(line + at, sizeof(line) - at, "%s", k_hide[q->hide]);
        else if (q->lost || !parts)
            snprintf(line + at, sizeof(line) - at, "%s", q->lost ? "NOT LOADED (not found, or not a GMT)" : "no part (empty)");
        else
            snprintf(line + at, sizeof(line) - at, "%d of %d parts drawn%s%s", drawn, parts,
                     drawn < parts ? ", the others: " : "", drawn < parts ? k_ps_cause[cause] : "");
        log(line);
    }
    for (k = 0; k < g_inst_count; k++) {
        int asked = 0, drawn = 0;
        for (i = 0; i < g_ps_req_n; i++) {
            int d = 0;
            if (g_ps_req[i].inst_i != k) continue;
            asked++;
            for (p = 0; p < g_ps_part_n && p < g_part_count && !d; p++)
                d = g_ps_part[p] == i && ps_part_fate(p, d2) < 0;
            drawn += d;
        }
        snprintf(line, sizeof(line), "partlist   %s: instance %s (in %s): %d meshes asked, %d drawn", car,
                 g_inst[k].name, g_inst[k].parent >= 0 ? g_inst[g_inst[k].parent].name : "-", asked, drawn);
        log(line);
    }
}

void spin_parts_end(void (*log)(const char *line), const char *car, SpinPartSurvey *out) {
    char line[2000];
    float d2 = g_room_dist * g_room_dist;
    int p, k, c, drawn = 0;
    g_ps_on = 0;
    for (p = 0; p < g_ps_part_n && p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        char more[96];
        if (part->scene || part->overlay || g_ps_part[p] < 0) continue;
        c = ps_part_fate(p, d2);
        if (c < 0) {
            drawn++;
            continue;
        }
        if (c == PS_LOD_NONE || c == PS_LOD_OTHER || c == PS_LOD_NEVER)
            snprintf(more, sizeof(more), "(%s, %.1f-%.1f m)", part->instance >= 0 ? g_inst[part->instance].name : "-", part->lod_in, part->lod_out);
        else
            snprintf(more, sizeof(more), "(%s)", part->instance >= 0 ? g_inst[part->instance].name : "-");
        ps_add(c, g_ps_req[g_ps_part[p]].name, more);
    }
    /* The textures the window read from its own file though the pack's last archives hold their .DDS (texture_files). */
    for (k = 0; k < g_late_kept_n && k < LATE_KEPT; k++) ps_add(PS_TEX_KEPT, g_late_kept[k], g_late_cube[k] ? "(cube stage)" : 0);
    if (g_late_kept_n > LATE_KEPT) g_ps_n[PS_TEX_KEPT] += g_late_kept_n - LATE_KEPT;
    memset(out, 0, sizeof(*out));
    out->loads = g_ps_loads;
    out->no_mesh = g_ps_n[PS_NO_MESH];
    out->off_line = g_ps_n[PS_OFF_LINE];
    out->off_inst = g_ps_n[PS_OFF_INST];
    out->meshes = g_ps_meshes;
    out->parts = g_ps_parts;
    out->drawn = drawn;
    out->taken = g_ps_n[PS_TAKEN];
    out->missing = g_ps_n[PS_MISSING];
    out->refused = g_ps_n[PS_REFUSED];
    out->absent = g_ps_n[PS_ABSENT];
    out->empty = g_ps_n[PS_EMPTY];
    out->off = g_ps_n[PS_OFF];
    out->vis = g_ps_n[PS_VIS];
    out->cockpit = g_ps_n[PS_COCKPIT];
    out->bare = g_ps_n[PS_BARE];
    out->lod_none = g_ps_n[PS_LOD_NONE];
    out->lod_other = g_ps_n[PS_LOD_OTHER];
    out->lod_never = g_ps_n[PS_LOD_NEVER];
    out->cmp_other = g_ps_n[PS_CMP_OTHER];
    out->tex_kept = g_ps_n[PS_TEX_KEPT];
    out->tex_cube = g_late_cube_n;
    snprintf(line, sizeof(line), "partsurvey   %s: %d meshes drawn by the GEN, %d parts, %d drawn at %.1f m", car, out->meshes, out->parts, drawn,
             g_room_dist);
    log(line);
    for (c = 0; c < PS_CAUSES; c++) {
        if (!g_ps_n[c]) continue;
        snprintf(line, sizeof(line), "partsurvey   %s: %s %d:%s", car, k_ps_cause[c], g_ps_n[c], g_ps_list[c]);
        log(line);
    }
    if (g_ps_every) ps_list_every(log, car, d2);
    free(g_ps_req);
    free(g_ps_part);
    g_ps_req = 0;
    g_ps_req_n = 0;
    g_ps_part = 0;
    g_ps_part_n = 0;
}

/* The model-view each program holds since the last cache_reset (programs are shared with the track, which sets its
   own in between): a part with the same matrix as the last one of its program does not send it again. By program
   (shader_program_of), not by entry: a mod's tyre and its steering wheel may be two entries of one block's program. */
#define MV_PROGS 384
static float g_prog_mv[MV_PROGS][16];
static unsigned g_prog_mv_epoch[MV_PROGS];
static unsigned g_mv_epoch = 1;

void cache_reset(DrawCache *dc) {
    dc->textured = dc->test = dc->lighting = dc->cull = dc->src = dc->dst = -1;
    dc->tex = 0;
    dc->bias = 0.0f;
    dc->color[0] = -1.0f;
    dc->ref = -1.0f;
    dc->prog = 0;
    dc->b_model = 0;
    dc->b_mat = -1;
    dc->b_prog = -2;
    dc->b_entry = -1;
    g_mv_epoch++;
}

/* The model-view of the part being drawn (g_cur_mv) given to the bound program, the one of entry `prog`, unless that
   program holds it already. */
static void program_modelview(int prog) {
    int p = shader_program_of(prog), known = p >= 0 && p < MV_PROGS;
    if (known && g_prog_mv_epoch[p] == g_mv_epoch && memcmp(g_prog_mv[p], g_cur_mv, sizeof(g_prog_mv[p])) == 0) return;
    shader_modelview(g_cur_mv);
    glview_count(GLC_MV, 1);
    if (!known) return;
    memcpy(g_prog_mv[p], g_cur_mv, sizeof(g_prog_mv[p]));
    g_prog_mv_epoch[p] = g_mv_epoch;
}

/* Opaque bodywork is single-sided. The view already mirrors Z (left-handed gMotor into GL), so GL_BACK
   drops the inside of the exterior shell in the cockpit without hiding the faces that point at the camera. */
static void cache_cull(DrawCache *dc, int on) {
    if (on == dc->cull) return;
    gfx_cull(on);
    dc->cull = on;
}

void cache_blend(DrawCache *dc, int src, int dst) {
    if (src != dc->src || dst != dc->dst) {
        gfx_blend_func(src, dst);
        dc->src = src;
        dc->dst = dst;
    }
}

void cache_lighting(DrawCache *dc, int on) {
    if (on != dc->lighting) {
        gfx_basic_lighting(on);
        dc->lighting = on;
    }
}

/* Leaves the GL state as the track's draw expects it: no alpha test, buffers unbound, opaque white. */
void cache_end(DrawCache *dc) {
    shader_unbind();
    if (dc->test > 0) gfx_basic_alpha_test(0, 0.0f);
    if (dc->cull > 0) gfx_cull(0);
    gfx_bind_vertices(0);
    gfx_bind_indices(0);
    gfx_basic_color(1, 1, 1, 1);
    cache_reset(dc);
}

/* Emulator tests (occl.h's reference picture): the kind of the car being drawn, -1 outside a car. */
int g_ref_kind = -1;

/* The stretches of a part's indices to draw (occlusion, port): n 0 all of it; else n stretches, the pieces kept (and
   the short gaps between them: a draw costs the processor more than a few pieces sent for nothing cost the GPU). */
#define PART_GAP 2
/* Test words "occlgap=N" and "occlruns=N" of vita3k.txt (the emulator): other values for the two, to weigh them. */
static int g_part_gap = PART_GAP, g_part_runs = PART_RUNS;

/* The part's indices: all of them, or the stretches kept. */
static void part_elements(const SpinPart *part, const PartRuns *runs, int ffp) {
    int k;
    if (!runs || runs->n <= 0) {
        gfx_draw_indexed(0, part->icount);
        glview_count_draw(part->icount / 3, ffp);
        return;
    }
    for (k = 0; k < runs->n; k++) {
        gfx_draw_indexed(runs->first[k], runs->count[k]);
        glview_count_draw(runs->count[k] / 3, ffp);
    }
    occl_count_draws(runs->n - 1);
}

/* Port tool ("prof vita3k:"): each stretch past the first is a draw that reaches the part's vertices again. */
static void part_fetch_again(const PartRuns *runs) {
    int k;
    for (k = 1; runs && k < runs->n; k++) glview_count_fetch_again();
}

/* The omni lights of the part being drawn (spec_eclairage 2.2, 3): its instance's list in this view when its mesh asks
   for them, 0 none (set by the callers of draw_part_tex). */
const OmniList *g_part_lights;
/* The entry of the part's playback order its car's counter points at (texanim_entry: the image its other stages with
   several images show, SpinMat.img), -1 none (their image at rest); set with the part's base map for its draw. */
int g_part_entry = -1;
/* The car being drawn: its instances' lists in this view (g_car_lights, slot inst_count: the parts outside an instance),
   made while the scene has a light on (g_car_lit). */
int g_car_lit;

/* Port tool ("prof car:" in log.txt, PORTING "Cost of the cars' drawing on the console"): where the processor's time
   of the cars' draws goes, so that a console run can tell it (Vita3K does not time the GPU driver's calls as the console
   does). Times in microseconds since the last line: before the parts (prep), the parts' state (images, liveries, cockpit
   faces), the pulled suspension blocks, the occlusion and view tests, the dented parts' uploads, the material binds
   (program, uniforms, maps, model-view, arrays), the draw calls; the slowest part drawn and its time. Nothing else. */
CarPartsCost g_parts_cost;

void spin_prof_line(char *out, size_t cap, int frames) {
    float f = frames > 0 ? 1.0f / (float)frames : 0.0f;
#define CPMS(x) ((float)g_parts_cost.x / 1000.0f * f)
    snprintf(out, cap,
             "prof car: %.1f draws of a car, %.1f parts, %.1f materials bound, %.1f draw calls, %.1f dented uploads (%.0f KiB) a frame; ms a "
             "frame: prep %.2f, state %.2f, suspension %.2f, tests %.2f, uploads %.2f, binds %.2f, draw calls %.2f; slowest part "
             "%.3f ms (%s, %d vertices, %d indices)",
             (float)g_parts_cost.calls * f, (float)g_parts_cost.parts * f, (float)g_parts_cost.binds * f, (float)g_parts_cost.draws * f, (float)g_parts_cost.uploads * f,
             (float)g_parts_cost.upload_kib * f, CPMS(prep), CPMS(state), CPMS(susp), CPMS(cull), CPMS(upload), CPMS(bind), CPMS(draw),
             (float)g_parts_cost.worst / 1000.0f, g_parts_cost.worst_name[0] ? g_parts_cost.worst_name : "-", g_parts_cost.worst_v, g_parts_cost.worst_i);
#undef CPMS
    memset(&g_parts_cost, 0, sizeof(g_parts_cost));
}

static void cp_worst(const SpinPart *part, uint64_t us) {
    if (us <= g_parts_cost.worst) return;
    g_parts_cost.worst = us;
    str_copy(g_parts_cost.worst_name, sizeof(g_parts_cost.worst_name),
             part->instance >= 0 && part->instance < g_inst_count ? g_inst[part->instance].name : "(no instance)");
    g_parts_cost.worst_v = part->vcount;
    g_parts_cost.worst_i = part->icount;
}

/* A part drawn: t0 its draw's start, t1 after its upload, t2 after its states and bind. */
static void cp_drawn(const SpinPart *part, const PartRuns *runs, uint64_t t0, uint64_t t1, uint64_t t2) {
    uint64_t t3 = prof_now();
    g_parts_cost.bind += t2 - t1;
    g_parts_cost.draw += t3 - t2;
    g_parts_cost.parts++;
    g_parts_cost.draws += runs && runs->n > 0 ? (unsigned)runs->n : 1u;
    cp_worst(part, t3 - t0);
}
GfxRainCar g_rain_blk[RAIN_SLOTS];
int g_rain_bound;

/* The car about to be drawn (spin_draw_car): its block made and bound; none for a caster's depth, a piece knocked off,
   a model without the exposure, a car the rain leaves alone. */
void rain_car_bind(const float pos[3], const float rot[9]) {
    int slot = g_draw_id + 2, k;
    RainCarIn in;
    float d2 = 0.0f, own[2 * RAIN_WIPERS];
    const float *ow;
    if (g_caster || g_piece_only >= 0 || !g_m->rx_tex || slot < 0 || slot >= RAIN_SLOTS) {
        if (g_rain_bound) rain_slot_bind(-1);
        return;
    }
    memset(&in, 0, sizeof(in));
    in.pos = pos;
    in.rot = rot;
    memcpy(in.lo, g_m->rx_lo, sizeof(in.lo));
    memcpy(in.hi, g_m->rx_hi, sizeof(in.hi));
    memcpy(in.wheel, g_m->rx_wheel, sizeof(in.wheel));
    for (k = 0; k < 3; k++) d2 += (g_cam_eye[k] - pos[k]) * (g_cam_eye[k] - pos[k]);
    in.dist = g_cam_valid ? sqrtf(d2) : 0.0f;
    in.inside = g_view_mode == SPIN_VIEW_COCKPIT;
    in.glass_water = g_m->rg && rainfx_glass_on(g_draw_id, g_m->rg);
    ow = g_m->rg ? rain_own_angles(own) : 0;
    in.glass = g_m->rg;
    in.own = ow;
    if (!rainfx_car_block(g_draw_id, &in, &g_rain_blk[slot])) {
        if (g_rain_bound) rain_slot_bind(-1);
        return;
    }
    rain_slot_bind(slot);
    /* ~Rain Windscreen: the followed car's glass seen (its water's frame, rainfx.h rainfx_glass_frame) */
    if (g_m->rg) rainfx_glass_seen(g_draw_id, g_m->rg, pos, rot, ow);
    /* ~Rain Car Drips: the car of the frame, its drops' sources */
    if (g_m->rd && g_cam_valid) rainfx_drips_car(g_draw_id, g_m->rd, pos, rot, in.dist);
}

/* ~Rain Glass Refraction: the screen copied once a frame, at the first glass of the active car the cockpit's view
   draws (what is behind the glass drawn: the glass's draws come after the opaque ones). */
static unsigned g_rg_copy, g_rg_copy_frame;

static unsigned rain_glass_copy(void) {
    unsigned f = gfx_frame_number();
    if (g_rg_copy && g_rg_copy_frame == f) return g_rg_copy;
    g_rg_copy = gfx_rain_glass_copy();
    g_rg_copy_frame = f;
    return g_rg_copy;
}

/* The part's material bound to its program (draw_part_tex): its maps, the image of each stage at the part's
   counter, the program's uniforms; the draw cache remembers it. Returns shader_bind_lit's answer. */
static int bind_part_material(const SpinPart *part, const RMat *r, unsigned tex, const float c[4], int bright,
                              int omni_on, int lit, DrawCache *dc) {
    int ok;
    unsigned t[RS_COUNT];
    memcpy(t, g_mats[part->mat].tex, sizeof(t));
    t[RS_T0] = tex;
    if (g_part_entry > 0 && g_part_entry < STAGE_IMAGES) {
        /* the other stages with several images: each its own order's file at the counter */
        int s;
        for (s = RS_T1; s < RS_COUNT; s++)
            if (g_mats[part->mat].img[s][g_part_entry]) t[s] = g_mats[part->mat].img[s][g_part_entry];
    }
    ok = shader_bind_lit(r, t, c, bright, omni_on, g_part_lights);
    g_parts_cost.binds++;
    glview_count(GLC_MAT, 1);
    if ((lit ? r->prog_omni : r->prog) != dc->b_prog) glview_count(GLC_PROG, 1);
    if (tex != dc->b_tex) glview_count(GLC_TEX, 1);
    dc->b_model = ok ? (const void *)g_m : 0;
    dc->b_mat = part->mat;
    dc->b_tex = tex;
    dc->b_entry = g_part_entry;
    dc->b_bright = bright;
    dc->b_prog = lit ? r->prog_omni : r->prog;
    memcpy(dc->b_c, c, sizeof(dc->b_c));
    return ok;
}

void draw_part_tex(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, const PartRuns *runs) {
    const RMat *r = part_rmat(part);
    /* With a light on in the scene, the program with omni lights when its family takes one (shader_bind_lit). */
    int omni_on = omni_live() > 0;
    int lit = r->prog >= 0 && shader_omni_used(r, omni_on, g_part_lights ? g_part_lights->n : 0);
    int stride = rvert_stride(r);
    /* A faded part (disc glow) must not be cut by the material's alpha test. */
    int test = part->alpha_test && alpha >= 1.0f;
    int textured = tex != 0;
    /* The base map's uv pair and the test's reference (the fixed pipeline's; a caster's as its program's depth). */
    int uv = rvert_base_uv(r);
    float ref = r->ref;
    float c[4];
    uint64_t t0, t1, t2;
    if (!part->vbo) {
        return;
    }
    t0 = prof_now();
    c[0] = textured ? 1.0f : 0.72f;
    c[1] = textured ? 1.0f : 0.74f;
    c[2] = textured ? 1.0f : 0.78f;
    c[3] = alpha;
    /* the renderer's diagnostic label: the part's instance and its car (gfx.h gfx_mark) */
    gfx_mark(part->instance >= 0 && part->instance < g_inst_count ? g_inst[part->instance].name : "a car's part", g_draw_id);
    cache_cull(dc, r->cull);
    gfx_bind_vertices(part->vbo);
    t1 = prof_now();
    g_parts_cost.upload += t1 - t0;
    gfx_bind_indices(part->ibo);
    if (g_caster) {
        /* The depth of its program: cut by its base map when the program cuts it (its own, tested; or blended into the
           cover map, which the backend's basic draw cuts as the program's: a basic draw textured, blended, without a
           test of its own), with the program's reference (0 for a faded part: shader_bind_lit's); a program never cut
           (a mod's) untextured. Without a program that binds, as its whole draw: the fixed pipeline's rule below. */
        int cut = shader_caster_cut(r, &uv);
        if (cut >= 0) {
            textured = cut > 0 && tex != 0;
            test = textured && r->test;
            ref = alpha < 1.0f ? 0.0f : r->ref;
        }
        /* (The basic program's state needs no program bound: one left by a draw before is let go below.) */
        if (!dc->prog && shader_bound()) dc->prog = 1;
    } else if (r->prog >= 0) {
        int ok;
        if (dc->test > 0) {
            gfx_basic_alpha_test(0, 0.0f);
            dc->test = 0;
        }
        if (!lit && dc->prog && dc->b_model == (const void *)g_m && dc->b_mat == part->mat && dc->b_tex == tex && dc->b_entry == g_part_entry &&
            dc->b_bright == bright && dc->b_prog == r->prog && !memcmp(dc->b_c, c, sizeof(c))) {
            /* The program holds this material already: its uniforms and maps stay. */
            ok = 1;
            glview_count(GLC_MAT_KEPT, 1);
        } else {
            ok = bind_part_material(part, r, tex, c, bright, omni_on, lit, dc);
        }
        if (ok) {
            program_modelview(lit ? r->prog_omni : r->prog);
            shader_arrays(r, 0);
            dc->prog = 1;
            t2 = prof_now();
            /* ~Rain Car Wetness: the part's vertices' exposure (its car bound, rain_car_bind); ~Rain Windscreen: the
               active car's glass, its places in the atlas, bent from the cockpit (~Rain Glass Refraction) */
            if (g_rain_bound) {
                int gl = part->rg_at > 0 && part->rx_at > 0 && rainfx_glass_on(g_draw_id, g_m->rg), fl = 0;
                unsigned copy = 0;
                if (gl) {
                    fl = 1;
                    if (part->rg_over && g_view_mode == SPIN_VIEW_COCKPIT && port_on(PORT_RAIN_GLASS_REFRACTION)) copy = rain_glass_copy();
                    if (copy) fl |= 2;
                }
                gfx_rain_part(part->rx_at > 0 ? g_m->rx_tex : 0, part->rx_at - 1, part->rx_cls);
                /* the share of it the material draws, for the rain drawn over a program that does not read it: its base
                   map's alpha at its uv pair (the pair's number, not its offset in the vertex), cut by its test
                   (shader_bind_lit's reference) */
                gfx_rain_part_cover(tex, rvert_base_pair(r), test ? r->ref : -1.0f);
                if (gl) gfx_rain_glass_part(rainfx_glass_uv_tex(g_m->rg), part->rg_at - 1, fl, copy);
            }
            part_elements(part, runs, 0);
            glview_count_fetch((size_t)part->vcount * (size_t)stride);
            part_fetch_again(runs);
            glview_count(GLC_PARTS, 1);
            prof_count(PROFC_CAR_PARTS, 1);
            cp_drawn(part, runs, t0, t1, t2);
            return;
        }
    }
    if (dc->prog) {
        /* Back to the fixed pipeline: the programs moved the texture units. */
        shader_unbind();
        dc->prog = 0;
        dc->textured = -1;
        dc->tex = 0;
        dc->b_model = 0;
        dc->b_prog = -2;
    }
    if (textured != dc->textured) {
        gfx_basic_texture(textured);
        dc->textured = textured;
    }
    if (textured) {
        /* The base map with its stage's level bias (spec_materiaux_textures 5); binding takes the bias back to 0. */
        float bias = shader_map_bias(r, RS_T0);
        if (tex != dc->tex) {
            gfx_basic_bind(tex);
            dc->tex = tex;
            dc->bias = 0.0f;
        }
        if (bias != dc->bias) {
            gfx_basic_bias(bias);
            dc->bias = bias;
        }
    }
    /* (A caster's depth has no colour.) */
    if (!g_caster && memcmp(c, dc->color, sizeof(c)) != 0) {
        gfx_basic_color(c[0], c[1], c[2], c[3]);
        memcpy(dc->color, c, sizeof(c));
    }
    if (test != dc->test || (test && ref != dc->ref)) {
        if (test) {
            gfx_basic_alpha_test(GFX_GEQUAL, ref);
            dc->ref = ref;
        } else {
            gfx_basic_alpha_test(0, 0.0f);
        }
        dc->test = test;
    }
    ffp_modelview();
    gfx_basic_pointers(stride, 0, 3, 12, uv);
    t2 = prof_now();
    part_elements(part, runs, 1);
    glview_fetch_streams(3);
    glview_count_fetch((size_t)part->vcount * (size_t)stride);
    part_fetch_again(runs);
    glview_count(GLC_PARTS, 1);
    prof_count(PROFC_CAR_PARTS, 1);
    cp_drawn(part, runs, t0, t1, t2);
}

/* Blended parts of the cars drawn inside a track scene wait for their bucket (spec_shaders 6.4: 4, 5, 7 after the
   track's of the same bucket), with the model-view they had. */
typedef struct BlendItem {
    SpinModel *model;
    int part;
    unsigned tex;
    int entry; /* g_part_entry */
    float alpha;
    int bright;
    int bucket;
    PartRuns runs;
    float mv[16];
    OmniList lights; /* its instance's omni lights in the view (n -1: none) */
    int flip;        /* a reflected copy: the other winding is front (gfx_front_flip) */
    int rain;        /* its car's rain block (g_rain_blk), -1 none */
} BlendItem;
#define BLEND_MAX 768
static BlendItem g_blend[BLEND_MAX];
static int g_blend_count;

static int blend_bucket(const SpinPart *part) {
    int b = part_rmat(part)->bucket;
    return b == 6 ? 5 : b;
}

/* Occlusion (port, occl.h) inside a track scene, with the model-view the part is drawn with: 0 when nothing of the
   part can give a pixel; else the stretches to draw. g_car_drop: the whole car was left out (the part loop then only
   runs for the emulator's reference picture). */
int g_car_drop;
unsigned g_car_tests = ~0u;

/* The current model's box (see SpinModel): 0 when a part has none. */
int car_box(void) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    int i, k, any = 0;
    if (g_m->occ_ok) return g_m->occ_ok > 0;
    g_m->occ_ok = -1;
    for (i = 0; i < g_part_count; i++) {
        const SpinPart *part = &g_parts[i];
        if (part->scene || !part->vbo) continue;
        if (!part->occ) return 0;
        for (k = 0; k < 3; k++) {
            if (part->occ[0].c[k] - part->occ[0].e[k] < lo[k]) lo[k] = part->occ[0].c[k] - part->occ[0].e[k];
            if (part->occ[0].c[k] + part->occ[0].e[k] > hi[k]) hi[k] = part->occ[0].c[k] + part->occ[0].e[k];
        }
        any = 1;
    }
    if (!any) return 0;
    for (k = 0; k < 3; k++) {
        g_m->occ_c[k] = 0.5f * (lo[k] + hi[k]);
        g_m->occ_e[k] = 0.5f * (hi[k] - lo[k]) + 0.5f;
    }
    g_m->occ_ok = 1;
    return 1;
}

static int part_cull(SpinPart *part, float alpha, PartRuns *runs) {
    static uint8_t drop[1024];
    const float *mv = g_cur_mv;
    OcclXf x;
    int keep = 1, ref = g_ref_kind >= 0 && occl_ref_on(), all = g_car_drop, p, n = part->occ_n, inside = 0;
    unsigned tests = 0;
    runs->n = 0;
    if (!track_in_scene() || !part->vbo || (!occl_view_on() && !ref)) return 1;
    if (!ref && !all && !n && !g_car_tests) return 1;
    {
        static int read;
        if (!read) {
            read = 1;
            g_part_gap = glview_compat_value("occlgap", PART_GAP);
            g_part_runs = glview_compat_value("occlruns", PART_RUNS);
            if (g_part_runs < 1) g_part_runs = 1;
            if (g_part_runs > PART_RUNS) g_part_runs = PART_RUNS;
        }
    }
    if (n > (int)sizeof(drop)) n = 0;
    if (all) occl_count_out(all, part->icount / 3);
    if (!all && part->occ && occl_view_on()) {
        occl_xf(&x, mv);
        all = occl_test_box(&x, part->occ[0].c, part->occ[0].e, part->icount / 3, &inside);
        if (!all && n) tests = occl_piece_tests(&x, part->occ[0].c, part->occ[0].e, part->occ_emin, part->occ_cones, inside);
        if (!all && n && tests) {
            /* Its pieces; the stretches kept, with the short gaps left in. */
            int nr = 0, last_end = -1, max_runs = g_part_runs;
            for (p = 0; p < n; p++) {
                int i0 = p * OCCL_PIECE_IDX, c = i0 + OCCL_PIECE_IDX < part->icount ? OCCL_PIECE_IDX : part->icount - i0;
                const OcclPiece *pc = &part->occ[1 + p];
                drop[p] = (uint8_t)occl_test_piece(&x, pc, c / 3, tests);
                if (drop[p]) continue;
                if (nr && p - last_end <= g_part_gap) {
                    int g;
                    for (g = last_end; g < p; g++) {
                        occl_count_sent(OCCL_PIECE_IDX / 3);
                        drop[g] = 0;
                    }
                    runs->count[nr - 1] = i0 + c - runs->first[nr - 1];
                } else if (nr < max_runs) {
                    runs->first[nr] = i0;
                    runs->count[nr] = c;
                    nr++;
                } else {
                    /* No stretch left: the last one runs on to this piece. */
                    int g;
                    for (g = last_end; g < p; g++) {
                        occl_count_sent(OCCL_PIECE_IDX / 3);
                        drop[g] = 0;
                    }
                    runs->count[nr - 1] = i0 + c - runs->first[nr - 1];
                }
                last_end = p + 1;
            }
            if (nr > 1 && !glview_fetch_room((size_t)(nr - 1) * (size_t)part->vcount * (size_t)rvert_stride(part_rmat(part)))) {
                /* The emulator only: its vertex ring has no room for these draws; one stretch, first piece kept to last. */
                int p0 = runs->first[0] / OCCL_PIECE_IDX, p1 = (runs->first[nr - 1] + runs->count[nr - 1] + OCCL_PIECE_IDX - 1) / OCCL_PIECE_IDX;
                for (p = p0; p < p1 && p < n; p++) {
                    if (drop[p]) occl_count_sent(OCCL_PIECE_IDX / 3);
                    drop[p] = 0;
                }
                runs->count[0] = runs->first[nr - 1] + runs->count[nr - 1] - runs->first[0];
                nr = 1;
            }
            if (!nr) keep = 0;
            else if (nr == 1 && runs->first[0] == 0 && runs->count[0] == part->icount) nr = 0;
            runs->n = nr;
        } else {
            n = 0;
        }
    } else {
        n = 0;
    }
    if (all) keep = 0;
    if (ref) {
        /* Emulator tests: the part goes to the reference picture too, with what was decided. */
        const RMat *r = part_rmat(part);
        OcclDraw d;
        memset(&d, 0, sizeof(d));
        d.verts = gfx_buf_peek(GFX_VERTICES, part->vbo);
        d.idx = gfx_buf_peek(GFX_INDICES, part->ibo);
        d.stride = rvert_stride(r);
        d.count = part->icount;
        d.mv = mv;
        d.kind = g_ref_kind;
        d.mode = r->blend ? OCCL_BLENDED : (part->alpha_test && alpha >= 1.0f) || r->test ? OCCL_TESTED : OCCL_OPAQUE;
        d.cull = r->cull;
        d.drop_all = all;
        d.drop = !all && n && keep ? drop : 0;
        if (!all && n && !keep) d.drop_all = drop[0] ? drop[0] : OCCL_BY_VIEW;
        occl_ref_draw(&d);
    }
    return keep;
}

/* ---- reflected copies (spec_scene_reflets 5.2) ----
   With a plane in the scene, a part with Reflect=True is drawn twice in its bucket: its copy through the plane first
   (P' = P - 2 (n.P + d) n, the culling the other way), then itself. g_reflect_eye: that reflection as seen from the
   view (view x reflection x view's inverse), so that a part's model-view times it gives its copy's. */
int g_reflect_on, g_reflect_out;
float g_reflect_eye[16];

/* The view-space reflection for a world plane (unit normal, d) and a rigid view (its 3 x 3 orthogonal, a mirror of z
   included). */
void reflect_setup(const float view[16], const float plane[4]) {
    float r[16], inv[16], t[16];
    int i, j;
    for (i = 0; i < 16; i++) r[i] = (i % 5) == 0 ? 1.0f : 0.0f;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) r[j * 4 + i] -= 2.0f * plane[i] * plane[j];
        r[12 + i] = -2.0f * plane[3] * plane[i];
    }
    /* The view's inverse: the transpose of its turn, the place brought back. */
    for (i = 0; i < 16; i++) inv[i] = 0.0f;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) inv[j * 4 + i] = view[i * 4 + j];
    for (i = 0; i < 3; i++) inv[12 + i] = -(inv[i] * view[12] + inv[4 + i] * view[13] + inv[8 + i] * view[14]);
    inv[15] = 1.0f;
    gfx_mat_mul(t, r, inv);
    gfx_mat_mul(g_reflect_eye, view, t);
}

/* The scene's plane in a race: the last loaded model whose GEN has one (a car's GEN puts it in the track's scene). */
const float *spin_scene_plane(void) {
    const float *pl = 0;
    int i;
    for (i = 0; i <= g_body_slots; i++)
        if (g_models[i] && g_models[i]->rplane_on) pl = g_models[i]->rplane;
    return pl;
}

/* The plane of the main view's reflected copies: none once a PLANAR reflection mapper took the scene's (the game clears
   the scene's 0x400 and sets 0x2: the copies are drawn into its map instead, spec_scene_reflets 5.4). */
const float *race_reflect_plane(void) {
    return track_planar_mapper() ? 0 : spin_scene_plane();
}

static void part_out(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, int pass);

/* A part and, with the scene's plane, its reflected copy before it. */
/* The sun's cascades being drawn (spin_caster_pass 1, ~Dynamic Shadows): the opaque parts only, drawn at once, no
   reflected copy, no receiver kept. The cars' cover map (2, ~Rain Car Shelter, track_car_cover): every part, the blended
   ones (the glass) too, and a car seen from its cockpit with its outside body as well (part_hidden). g_caster: above. */

void spin_caster_pass(int on) {
    g_caster = on;
}

/* mv x the part's layout (gen_poses): its vertices where the game draws them; out may be mv. */
void lay_mv(float out[16], const float mv[16], const SpinPart *part) {
    const float *l;
    float m[16];
    if (!part->lay || part->lay > g_m->lay_n) {
        if (out != mv) memcpy(out, mv, 16 * sizeof(float));
        return;
    }
    l = g_m->lay[part->lay - 1];
    /* column-major: column c is the image of axis c (row c of the turn), the place in the last column */
    m[0] = l[0], m[1] = l[1], m[2] = l[2], m[3] = 0.0f;
    m[4] = l[3], m[5] = l[4], m[6] = l[5], m[7] = 0.0f;
    m[8] = l[6], m[9] = l[7], m[10] = l[8], m[11] = 0.0f;
    m[12] = l[9], m[13] = l[10], m[14] = l[11], m[15] = 1.0f;
    gfx_mat_mul(out, mv, m);
}

static void part_out_lay(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, int pass);
void part_out_r(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, int pass) {
    float lmv[16];
    const float *keep = g_cur_mv;
    if (part->lay) {
        lay_mv(lmv, g_cur_mv, part);
        g_cur_mv = lmv;
    }
    part_out_lay(part, tex, alpha, dc, bright, pass);
    g_cur_mv = keep;
}

static void part_out_lay(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, int pass) {
    if (g_reflect_on && part->reflect && !g_caster) {
        float mv[16];
        const float *was = g_cur_mv;
        gfx_mat_mul(mv, g_reflect_eye, was);
        g_cur_mv = mv;
        g_reflect_out = 1;
        gfx_front_flip(1);
        part_out(part, tex, alpha, dc, bright, pass);
        gfx_front_flip(0);
        g_reflect_out = 0;
        g_cur_mv = was;
    }
    part_out(part, tex, alpha, dc, bright, pass);
}
static void part_out(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, int pass) {
    PartRuns runs;
    uint64_t t = prof_now();
    int keep;
    /* A soft part with panels come off: they lie where they fell, outside its boxes (drawn whole). */
    if (part->soft && soft_part_loose(part)) {
        runs.n = 0;
        keep = 1;
    } else {
        keep = part_cull(part, alpha, &runs);
    }
    g_parts_cost.cull += prof_now() - t;
    if (!keep) return;
    if (g_caster) {
        if (pass || g_caster == 2) draw_part_tex(part, tex, alpha, dc, bright, &runs);
        return;
    }
    receiver_add(part, tex, &runs);
    if (!pass && track_in_scene() && g_blend_count < BLEND_MAX) {
        BlendItem *it = &g_blend[g_blend_count++];
        it->model = g_m;
        it->part = (int)(part - g_parts);
        it->tex = tex;
        it->entry = g_part_entry;
        it->alpha = alpha;
        it->bright = bright;
        it->bucket = blend_bucket(part);
        it->runs = runs;
        memcpy(it->mv, g_cur_mv, sizeof(it->mv));
        it->flip = g_reflect_out;
        it->rain = g_rain_bound ? g_draw_id + 2 : -1;
        if (g_part_lights) it->lights = *g_part_lights;
        else it->lights.n = -1;
        return;
    }
    /* Drawn now (no scene, or the queue full): a blended part writes the depth in bucket 4 only. */
    if (!pass) gfx_depth_write(blend_bucket(part) == 4);
    draw_part_tex(part, tex, alpha, dc, bright, &runs);
}

void spin_draw_blended(int bucket) {
    SpinModel *was = g_m;
    const float *was_mv = g_cur_mv;
    DrawCache dc;
    int lit;
    int i, any = 0, rain_at = -1;
    for (i = 0; i < g_blend_count && !any; i++) any = bucket < 0 || g_blend[i].bucket == bucket;
    if (!any) {
        if (bucket < 0) g_blend_count = 0;
        return;
    }
    lit = gfx_basic_lit();
    cache_reset(&dc);
    gfx_basic_arrays_on(GFX_ARR_POS | GFX_ARR_NRM | GFX_ARR_UV);
    gfx_blend(1);
    /* the cars' blended parts (~Rain Car Shelter, shader_car_draw) */
    shader_car_draw(1);
    /* The game's depth states of the blended buckets (spec_materiaux_textures 7): written in bucket 4, not from 5 on,
       tested "<" as everything else. */
    gfx_depth_func(GFX_LESS);
    {
        int writes = -1;
        for (i = 0; i < g_blend_count; i++) {
            BlendItem *it = &g_blend[i];
            SpinPart *part;
            if (it->bucket < 0 || (bucket >= 0 && it->bucket != bucket)) continue;
            if ((it->bucket == 4) != writes) {
                writes = it->bucket == 4;
                gfx_depth_write(writes);
            }
            g_m = it->model;
            part = &g_parts[it->part];
            g_cur_mv = it->mv;
            cache_blend(&dc, part->src_blend, part->dst_blend);
            if (lit) cache_lighting(&dc, it->bright != SHADE_UNLIT);
            g_part_lights = it->lights.n >= 0 ? &it->lights : 0;
            if (it->flip) gfx_front_flip(1);
            g_part_entry = it->entry;
            if (it->rain != rain_at) {
                rain_at = it->rain;
                rain_slot_bind(rain_at);
            }
            draw_part_tex(part, it->tex, it->alpha, &dc, it->bright, &it->runs);
            g_part_entry = -1;
            if (it->flip) gfx_front_flip(0);
            g_part_lights = 0;
            it->bucket = -1;
        }
    }
    gfx_depth_write(0);
    if (rain_at >= 0) rain_slot_bind(-1);
    shader_car_draw(0);
    cache_end(&dc);
    if (lit) gfx_basic_lighting(1);
    ffp_restore(track_view_mv());
    g_cur_mv = was_mv;
    g_m = was;
    if (bucket < 0) g_blend_count = 0;
}
