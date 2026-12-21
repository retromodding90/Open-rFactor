/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The cars' models (spin.h): the showroom's and the race's, their state and lists, the corners and lights of the
   model's names, and what the rest of the game sets on the drawing (the other car's state, the skins, the pit boxes'
   textures, the dents, the camera). The rest is in the spin_*.c files, by system; spin_internal.h is what they
   share. */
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

/* A list cut to its n items once it is complete (the room its doubling left given back to the heap). */
void *list_fit(void *items, int *cap, int n, size_t size) {
    void *p;
    if (!items || n <= 0 || n >= *cap) return items;
    p = realloc(items, (size_t)n * size);
    if (!p) return items;
    *cap = n;
    return p;
}
GenBlock *g_blk;
int g_blk_n, g_blk_cap;
int g_gen_blk = -1; /* the block whose lines parse_gen reads (add_mesh_req) */
/* The layout adopt_mesh gives the parts it makes (lay_add's), 0 none; the measure's move for mark_corner. */
int g_adopt_lay;
float g_mark_lay[12];
/* The wiper tool (wipertool.c; PORTING "The wiper tool (the port's own)"): the player's model keeps its meshes' arrays
   (the faces picked), loads with the tool's file instead of the disk's (g_wt_live), and keeps the plain files of the
   meshes its file names, with the GEN's line of each (the export); the name of each of its meshes by its load's rank
   (SpinPart.mesh_no), the cockpit info it read. */
int g_wt_keep;
const WiperFile *g_wt_live;
SpinWiperMesh *g_wt_mesh;
int g_wt_mesh_n;
char (*g_wt_names)[64];
int g_wt_names_n;
char g_wt_cockpit[PATH_CAP];
int g_wt_marks_on;
/* The load's moves (the log, matsurvey): meshes moved, the largest move and its mesh. */
int g_pose_moved;
float g_pose_most;
char g_pose_most_mesh[64];
PoseMove g_pose_list[POSE_LIST];

/* Generic material names and the suffix appended to the livery prefix, in the order the game lists them. */
const char *const k_generic[][2] = {
    {"wccarbody", ""},
    {"wcspinner", ""},
    {"wcwindow", "window"},
    {"wcrims", "rims"},
    {"wcdriver", "driver"},
    {"wcarms", "arms"},
    {"wcwing", "wing"},
    {"wchelmet", "helmet"},
    {"wcpitbody", "pitbody"},
    {"wcpithelmet", "pithelmet"},
    {"wclollipop", "lollipop"},
    {"wcrefueler", "refueler"},
    {"wcextra0", "extra0"},
    {"wcextra1", "extra1"},
    {"wcextra2", "extra2"},
    {"wcextra3", "extra3"},
    {"wcextra4", "extra4"},
    {"wcextra5", "extra5"},
    {"wcextra6", "extra6"},
    {"wcextra7", "extra7"},
    {"wcextra8", "extra8"},
    {"wcextra9", "extra9"},
    /* Only on request, for the pit box (spin_pitbox_tex); never matched against a car material. */
    {"pitbox", "pitbox"},
};

SpinModel g_player_model = {
    .radius = 2.0f,
    .steer_axis = {0.0f, 0.0f, 1.0f},
    .front_in_cockpit = 1,
    .kind = -1,
};
static SpinModel *g_models_first[1 + BODY_MODELS] = {&g_player_model};
SpinModel **g_models = g_models_first;
int g_body_slots = BODY_MODELS;
/* The tables of models a growth replaced (body_slots_grow), freed at the end. */
static SpinModel ***g_models_old;
static int g_models_old_n, g_models_old_cap;

int body_slots_grow(void) {
    int cap = g_body_slots * 2;
    SpinModel **grown;
    if (!LIST_ROOM(g_models_old, g_models_old_cap, g_models_old_n + 1)) return 0;
    grown = calloc((size_t)cap + 1, sizeof(*grown));
    if (!grown) return 0;
    memcpy(grown, g_models, ((size_t)g_body_slots + 1) * sizeof(*grown));
    if (g_models != g_models_first) g_models_old[g_models_old_n++] = g_models;
    /* (the table first, then its count: a reader that sees the new count sees the new table) */
    __atomic_store_n(&g_models, grown, __ATOMIC_RELEASE);
    __atomic_store_n(&g_body_slots, cap, __ATOMIC_RELEASE);
    return 1;
}
PLAT_THREAD_LOCAL SpinModel *g_m = &g_player_model;
/* Opponent loads must not reset the player's cockpit needles. The three flags of the load the thread is making (a
   model's load thread, a thread that prepares a joining car's reads: ai.h ai_work_private): the thread's own. */
PLAT_THREAD_LOCAL int g_keep_cockpit;
/* the opponent body being loaded is of the player's GEN (its cockpit is the player's) */
PLAT_THREAD_LOCAL int g_body_twin;

PLAT_THREAD_LOCAL char g_spin_status[96];
float g_yaw;
/* The game's turn of the showroom (spin_showroom_turn): game set at its first call and kept (the yaw is then the
   game's, kept from car to car, as the game keeps it); frame: called since the last drawing; vel: the turn's speed
   (half the pointer's x speed in menu units a second, 0.01 at the start as in the game); acc: the time since the pointer
   was sampled; elev: the camera's elevation in radians (asin(-1 / 5) at the start: above the car); the pointer sampled. */
ShowroomTurn g_turn = {0, 0, 0.01f, 0.0f, -0.20135792f, 0, 0};
/* The showroom camera's distance (5 m; with Miscellaneous the right drag moves it between 0.5 and 20 m) and the car's
   move in the room (Miscellaneous, both buttons dragged; x, -, z), and the pointer's y at the last frame. */
float g_room_dist = 5.0f, g_room_move[3];
int g_room_last_y;
PLAT_THREAD_LOCAL GlviewScene g_view;
PLAT_THREAD_LOCAL char g_veh_dir[PATH_CAP];
PLAT_THREAD_LOCAL char g_root[PATH_CAP];
char g_vehicles_override[96];
PLAT_THREAD_LOCAL char g_genstring[24];
/* The livery files of the player's car, and of the opponents drawn with their own paint (one set per VEH folder
   and DefaultLivery, made when first drawn). */
LiverySet g_player_set;
LiverySet g_sets0[LIVERY_SETS];
LiverySet *g_sets = g_sets0;
int g_sets_n = LIVERY_SETS, g_set_next;
LiverySet *g_ghost_set;
/* The player's skin (career [VEHICLE] Skin=), set by the menu through spin_set_skin. */
char g_skin[96];
float g_ghost_brake;
/* An AI car's discs (its axles' temperatures, deg C; spec_objets_etat 7): their glow as the player's; in a replay the
   recorded glows (g_ghost_glow_on). */
float g_ghost_brake_temp[4], g_ghost_glow[4];
int g_ghost_glow_on;
int g_ghost_on;
int g_focus_cockpit;
PLAT_THREAD_LOCAL char g_ghost_sig[400];
static int g_ghost_vslot1; /* 1 + the vehicle slot of the next spin_set_ghost_livery, 0 none (spin_set_ghost_slot) */
float g_ghost_steer;
int g_watched;
/* The watched opponent's paint at the file's size (port addition), freed when another car is watched. */
unsigned g_hd_tex[GENERIC_SLOTS];
unsigned char g_hd_got[GENERIC_SLOTS];
char g_hd_sig[400];
unsigned g_hd_bytes;
/* Texture bytes held by all car models (registry), and the run mask of the VisGroups (spin_set_run_mask). */
unsigned g_tex_total;
/* Parts drawn whole for want of heap for their boxes (occlusion, port; occ_room). */
PLAT_THREAD_LOCAL int g_occ_over;
unsigned g_run_mask = ~0u;
SpinCarState g_state;
unsigned g_tick, g_tick_show, g_tick_car;
char g_veh_path[PATH_CAP];
/* The head lamps' glows noted while a model loads (lamp_glow_note, beam_colour). */
PLAT_THREAD_LOCAL int g_glow_n;
/* The upgrades picked for the player's car, kept for its next loads (remember_vehicle): a list that grows. */
char (*g_pick_type)[48];
SpinUpgradePick *g_picks;
int g_pick_count, g_pick_cap, g_pick_type_cap;
int g_view_mode;
int g_draw_ghost;
/* The pieces knocked off the car being drawn (spin_set_parts_gone), PHYS_GONE_* bits; the piece drawn alone
   (spin_draw_piece), -1 none. */
unsigned g_gone_mask;
int g_piece_only = -1;
/* The other car drawn has its WARNINGLIGHT on (spin_set_ghost_warning: the safety car while it leads). */
int g_ghost_warn;
/* The ghost being drawn: its headlights, rain light and reverse (spec_phares 3, 5.2; weather_fx.c and race.c decide). */
int g_ghost_head, g_ghost_rain, g_ghost_reverse, g_ghost_backfire;
int g_ghost_driver = 1; /* the other car drawn has its driver (spin_set_ghost_driver) */
float g_cam_eye[3];
int g_cam_valid;
/* The file window of the GEN being loaded (spec_shared.md 2): its SearchPath folders and MASFiles. */
PLAT_THREAD_LOCAL MasSearch g_search;
/* Mips the game skips on the textures of the car being loaded (spec_cameras 5.2.4): 3 - detail. */
PLAT_THREAD_LOCAL int g_tex_skip;
/* Loading an opponent body: its livery maps come from the AI's own folder when drawn (livery_tex). */
PLAT_THREAD_LOCAL int g_body_load;
PLAT_THREAD_LOCAL SpinLoadTimes g_lt;
/* GPU memory budget (port, glview.h): the categories the model being loaded counts under, the opponent models the
   field still has to load, and the levels the budget added to the opponents' (their liveries follow it). */
int g_cat_tex = GLM_SHOWROOM, g_cat_geo = GLM_SHOWROOM;
int g_plan_models_left, g_auto_opp;
/* As many as the loaded cars name (the game's texture manager has no bound): grown by reg_room. */
RegTex *g_reg;
int g_reg_count, g_reg_cap;

/* Room for one more entry of the registry; 0 without memory (the texture is then the model's alone). */
int reg_room(void) {
    if (g_reg_count >= g_reg_cap) {
        int cap = g_reg_cap ? g_reg_cap * 2 : 1024;
        RegTex *n = realloc(g_reg, (size_t)cap * sizeof(RegTex));
        if (!n) return 0;
        g_reg = n;
        g_reg_cap = cap;
    }
    return 1;
}
unsigned g_spill_total;
/* Maps the cars took from the track so far, GMT drawn with a material read before (log.txt). */
unsigned g_track_taken, g_matreg_taken;

/* ---- port tool: what the car models hold in the newlib heap (log.txt) ----
   vitaGL puts a texture or a buffer that none of its own heaps can hold in the newlib heap (use_extra_mem): such a
   block counts in the "heap in use" of the "mem" lines. heap_block gives the bytes of a block of that heap, 0 for an
   address elsewhere (the vitaGL heaps). */
static PLAT_THREAD_LOCAL uintptr_t g_heap_lo, g_heap_hi;

static unsigned heap_block(const void *p) {
    if (!g_heap_hi) {
        void *probe = malloc(16);
        uintptr_t lo, hi;
        if (probe && plat_block_range((uintptr_t)probe, &lo, &hi)) {
            g_heap_lo = lo;
            g_heap_hi = hi;
        }
        free(probe);
        if (!g_heap_hi) g_heap_hi = 1;
    }
    return p && (uintptr_t)p >= g_heap_lo && (uintptr_t)p < g_heap_hi ? (unsigned)plat_block_size((void *)p) : 0u;
}

/* The newlib bytes of a texture's storage (binds it) and of a buffer's (vitaGL's buffer object starts with its data
   pointer). */
unsigned tex_heap_bytes(unsigned tex) {
    if (!tex) return 0;
    return heap_block(gfx_tex_data(tex));
}

unsigned buf_heap_bytes(unsigned buf) {
    return buf ? heap_block(gfx_buf_storage(buf)) : 0u;
}

size_t heap_in_use(void) {
    PlatHeap mi;
    plat_heap_info(&mi);
    return mem_heap_used();
}

/* Port tool: a file of a car whose load took the newlib heap to a new high (main.c turns trimming off: the heap's top
   is its peak), at least 1 MiB above the last one noted. */
static PLAT_THREAD_LOCAL size_t g_peak_seen;

void peak_watch(const char *file, size_t bytes) {
    PlatHeap mi;
    plat_heap_info(&mi);
    if ((size_t)mi.top >= g_peak_seen + (1u << 20)) {
        char line[200];
        snprintf(line, sizeof(line), "peak: heap top %u KiB (+%u) loading %s (%u KiB), in use after %u KiB", (unsigned)(mi.top / 1024),
                 (unsigned)((mi.top - g_peak_seen) / 1024), file ? file : "?", (unsigned)(bytes / 1024), (unsigned)(mem_heap_used() / 1024u));
        if (g_peak_seen) glview_log(line);
        g_peak_seen = (size_t)mi.top;
    }
}

void peak_sync(void) {
    PlatHeap mi;
    plat_heap_info(&mi);
    if ((size_t)mi.top > g_peak_seen) g_peak_seen = (size_t)mi.top;
}
PendTex *g_pend;
/* The UV span of each part waiting for its texture, taken while the part still has its CPU mesh (pending_spans), and
   the livery slot + 1 of a part whose material is generic: its map is loaded with the other textures, once the meshes
   are in their buffers (load peak: the textures no longer wait on top of the model's CPU meshes). One entry for each
   part of the model being loaded: lists as long as the largest model's parts (part_room). */
float *g_pend_span;
signed char *g_pend_slot;
static int g_pend_cap, g_pend_span_cap, g_pend_slot_cap;

/* Room for n parts in the current model, and their entries in the pending lists; 0 when the heap has no room. */
int part_room(int n) {
    return LIST_ROOM(g_m->parts, g_m->part_cap, n) && LIST_ROOM(g_pend, g_pend_cap, n) &&
           LIST_ROOM(g_pend_span, g_pend_span_cap, n) && LIST_ROOM(g_pend_slot, g_pend_slot_cap, n);
}

/* n images for a part (frame_count n): those it has when it has as many, else n new ones of the model's list, empty;
   0 (no image) when the heap has no room. */
int frame_room(SpinPart *part, int n) {
    if (n <= part->frame_count) {
        part->frame_count = n;
        return 1;
    }
    part->frame_count = 0;
    if (n <= 0 || !LIST_ROOM(g_m->frame_tex, g_m->frame_cap, g_m->frame_used + n)) return 0;
    part->frame_at = g_m->frame_used;
    part->frame_count = n;
    g_m->frame_used += n;
    return 1;
}

/* Image f of a part of the current model (0 none). */
unsigned *part_frame(const SpinPart *part, int f) {
    return &g_m->frame_tex[part->frame_at + f];
}

void use_player(void) {
    g_m = g_models[0];
}

static const char *const k_corner_tokens[4] = {"LF", "RF", "LR", "RR"};
const char *const k_wheel_sections[4] = {"FRONTLEFT", "FRONTRIGHT", "REARLEFT", "REARRIGHT"};

int corner_of(const char *token) {
    int c;
    for (c = 0; c < 4; c++) {
        if (strncasecmp(token, k_corner_tokens[c], 2) == 0) {
            if (strncasecmp(token + 2, "TIRE", 4) == 0) return c + 1;
            if (strncasecmp(token + 2, "SPINDLE", 7) == 0) return c + 5;
        }
    }
    return 0;
}

/* Up to 8 instances whose name holds AUX and TIRE turn with a wheel: RFTIRE, LRTIRE or RRTIRE in the name picks it,
   else the left front. They never give the wheel its size. */
int aux_tyre_corner(const char *name) {
    static const char *const k_tyres[3] = {"rftire", "lrtire", "rrtire"};
    int k;
    if (!has_word(name, "aux") || !has_word(name, "tire")) {
        return 0;
    }
    for (k = 0; k < 3; k++) {
        if (has_word(name, k_tyres[k])) return k + 2;
    }
    return 1;
}

/* The tyre instances of a race car whose images follow their wheel's spin (spec_objets_etat 2, 4): LFTIRE, RFTIRE,
   LRTIRE and RRTIRE by their exact name (the game finds them so), and the AUX..TIRE ones. */
int spin_tyre_instance(int inst) {
    static const char *const k_tyre[4] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE"};
    int c;
    if (inst < 0 || g_variant != VARIANT_RACE) return 0;
    for (c = 0; c < 4; c++) {
        if (strcasecmp(g_inst[inst].name, k_tyre[c]) == 0) return 1;
    }
    return aux_tyre_corner(g_inst[inst].name) > 0;
}

/* The images a tyre part can show (spec_objets_etat 2.1, 3): the entries 0 to 2 of its playback order, 0 to 3 for a
   TREAD material; the files past the table and the entry 0 (the part's own texture) are left out. */
void spin_frames(SpinPart *part, const GmtMaterial *m, int tread, const TexUse *use) {
    int k, n = tread ? 4 : 3, top = 1;
    if (n > m->seq_count) n = m->seq_count;
    for (k = 0; k < n; k++) {
        int f = m->seq[k];
        if (f != m->seq[0] && f + 1 > top) top = f + 1;
    }
    part->frame_count = 0;
    if (!frame_room(part, top)) return;
    for (k = 0; k < n; k++) {
        int f = m->seq[k];
        if (f == m->seq[0]) continue;
        if (!*part_frame(part, f)) *part_frame(part, f) = upload_named(m->texture, f, use, 0);
    }
}

void mark_corner(int first, int corner, int tyre_token, int geom) {
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    int p, v, k;
    for (p = first; p < g_part_count; p++) {
        g_parts[p].corner = corner;
        if (geom && corner >= 1 && corner <= 4 && g_parts[p].lod_in <= 0.0f && g_parts[p].verts) {
            /* The skids' width (spec_effets 8.2): the x extent of the tyre instance's meshes of LODIn 0, all of them. */
            float *tx = g_m->tyre_x[corner - 1];
            for (v = 0; v < g_parts[p].vcount; v++) {
                float x = g_parts[p].verts[(size_t)v * 8];
                if (!g_m->tyre_ok[corner - 1]) {
                    tx[0] = tx[1] = x;
                    g_m->tyre_ok[corner - 1] = 1;
                }
                if (x < tx[0]) tx[0] = x;
                if (x > tx[1]) tx[1] = x;
            }
        }
        if (!geom || corner == 0 || corner > 4 || g_parts[p].light || g_parts[p].disc) {
            continue;
        }
        for (v = 0; v < g_parts[p].vcount; v++) {
            const float *s = g_parts[p].verts + (size_t)v * 8;
            for (k = 0; k < 3; k++) {
                if (s[k] < mn[k]) mn[k] = s[k];
                if (s[k] > mx[k]) mx[k] = s[k];
            }
        }
    }
    /* A tyre instance also holds the disc and glow meshes; the tyre is the largest of them. Meshes not named
       by a <xxTIRE..> token must also be tyre-sized, so a lone brake disc never becomes the wheel. */
    if (corner >= 1 && corner <= 4 && mx[0] > mn[0]) {
        float *g = g_wheel_geom[corner - 1];
        float r = (mx[1] - mn[1]) * 0.5f;
        if ((tyre_token || r >= 0.2f) && (!g_wheel_found[corner - 1] || r > g[3])) {
            float s, nut = -1e30f, r3 = 0.3f * r;
            for (k = 0; k < 3; k++) g[k] = (mn[k] + mx[k]) * 0.5f;
            for (k = 0; k < 3; k++) {
                g_m->wheel_centre[corner - 1][k] =
                    g_adopt_lay ? g[0] * g_mark_lay[k] + g[1] * g_mark_lay[3 + k] + g[2] * g_mark_lay[6 + k] + g_mark_lay[9 + k] : g[k];
            }
            g[3] = r;
            g_wheel_found[corner - 1] = 1;
            /* The animated pit crew's measures (crew.h): the half width, and the nut where the wheel gun meets it: the
               outermost point of these meshes near the axle (within 0.3 r), outwards from the centre; none there: the
               tyre's outer face. */
            g_m->wheel_hw[corner - 1] = (mx[0] - mn[0]) * 0.5f;
            s = g[0] < 0.0f ? -1.0f : 1.0f;
            for (p = first; p < g_part_count; p++) {
                if (g_parts[p].light || g_parts[p].disc || !g_parts[p].verts) continue;
                for (v = 0; v < g_parts[p].vcount; v++) {
                    const float *q = g_parts[p].verts + (size_t)v * 8;
                    float dy = q[1] - g[1], dz = q[2] - g[2];
                    if (dy * dy + dz * dz < r3 * r3 && s * (q[0] - g[0]) > nut) nut = s * (q[0] - g[0]);
                }
            }
            g_m->wheel_nut[corner - 1] = nut > -1e29f ? nut : g_m->wheel_hw[corner - 1];
        }
    }
}

int has_word(const char *text, const char *word) {
    char tmp[72];
    str_copy(tmp, sizeof(tmp), text ? text : "");
    str_tolower(tmp);
    return strstr(tmp, word) != 0;
}

/* The instance names the game looks up; anything else (HLIGHT_DS in spinner GENs...) is never switched. */
static int light_role(const char *instance) {
    if (strcasecmp(instance, "HLIGHTDS") == 0 || strcasecmp(instance, "HLIGHTPS") == 0) return LIGHT_HEAD;
    if (strcasecmp(instance, "BLIGHTDS") == 0 || strcasecmp(instance, "BLIGHTPS") == 0) return LIGHT_BRAKE;
    if (strcasecmp(instance, "REVERSELIGHT") == 0) return LIGHT_REVERSE;
    if (strcasecmp(instance, "RAINLIGHT") == 0) return LIGHT_RAIN;
    if (strcasecmp(instance, "WARNINGLIGHT") == 0) return LIGHT_WARN;
    return LIGHT_NONE;
}

/* Head and brake lamps switch one mesh of their instance: the first, in the order of its MeshFile lines, whose name is
   HLGLO_DS / HLGLO_PS / BLGLO_DS / BLGLO_PS exactly (strcmp; the car keeps that one mesh per lamp), the name being its
   MeshFile's in capitals, not the one inside the GMT (gmt_mesh_name; spec_phares 1.1, spec_modeles_voiture 4.1). The
   other lamp roles switch every mesh of the instance. Called once for each mesh read for the instance, drawn or not. */
int mesh_light(int inst, const char *mesh_name) {
    int role = inst >= 0 ? g_inst[inst].light : LIGHT_NONE;
    if (role == LIGHT_HEAD || role == LIGHT_BRAKE) {
        char want[12];
        size_t n = strlen(g_inst[inst].name);
        /* HLIGHTDS -> HLGLO_DS, BLIGHTPS -> BLGLO_PS (the instance's name is in capitals: the GEN's line, normalize_line) */
        snprintf(want, sizeof(want), "%cLGLO_%s", g_inst[inst].name[0], n >= 2 ? g_inst[inst].name + n - 2 : "");
        if (g_inst[inst].lamp_taken || strcmp(mesh_name, want) != 0) return LIGHT_NONE;
        g_inst[inst].lamp_taken = 1;
        return role;
    }
    return role;
}
void lamp_pairs(void) {
    int have[2][2] = {{0, 0}, {0, 0}}, i;
    unsigned mask = visgroup_load_mask();
    for (i = 0; i < g_inst_count; i++) {
        const char *nm = g_inst[i].name;
        if ((g_inst[i].light != LIGHT_HEAD && g_inst[i].light != LIGHT_BRAKE) || (g_inst[i].vis & ~mask)) continue;
        have[g_inst[i].light == LIGHT_BRAKE][strlen(nm) >= 2 && toupper((unsigned char)nm[strlen(nm) - 2]) == 'P'] = 1;
    }
    g_proj.paired = have[0][0] && have[0][1];
    for (i = 0; i < g_part_count; i++) {
        SpinPart *part = &g_parts[i];
        int k = part->light == LIGHT_HEAD ? 0 : part->light == LIGHT_BRAKE ? 1 : -1;
        if (k >= 0 && !(have[k][0] && have[k][1])) part->light = LIGHT_NONE;
    }
}

/* Damage and detach names match a GEN instance exactly or as a prefix not followed by a digit (DEBRIS1 is not DEBRIS10). */
int name_match(const char *name, const char *want) {
    size_t n = strlen(want);
    if (n == 0 || strncasecmp(name, want, n) != 0) {
        return 0;
    }
    return !isdigit((unsigned char)name[n]);
}

/* The piece an instance is the object of, and the piece it goes with, by its name (the game looks the instances up by
   their whole name: FWING, RWING, DEBRIS0..11, LFTIRE, RFTIRE, LRTIRE, RRTIRE; the spindles LFSPINDLE.. go with their
   wheel); -1 none. */
static int piece_of_name(const char *name, int *gone) {
    static const char *const tyres[4] = {"LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE"};
    static const char *const spindles[4] = {"LFSPINDLE", "RFSPINDLE", "LRSPINDLE", "RRSPINDLE"};
    char d[16];
    int k;
    *gone = -1;
    if (strcasecmp(name, "FWING") == 0) return *gone = 4;
    if (strcasecmp(name, "RWING") == 0) return *gone = 5;
    for (k = 0; k < 12; k++) {
        snprintf(d, sizeof(d), "DEBRIS%d", k);
        if (strcasecmp(name, d) == 0) return *gone = 6 + k;
    }
    for (k = 0; k < 4; k++) {
        if (strcasecmp(name, tyres[k]) == 0) return *gone = k;
        if (strcasecmp(name, spindles[k]) == 0) {
            *gone = k;
            return -1;
        }
    }
    return -1;
}

/* What a drawing or a load keeps for each instance of a model, as long as the largest model's instances (and one more
   for the parts outside an instance): which are drawn in the watched car's mode (g_dv_on, the walks of dv_compute), the
   omni lights' lists of the car drawn and the parts they are made from (slot inst_count: the parts outside an
   instance), the feeler generation's role of each. Grown with the instances (add_instance), never during a drawing. */
PLAT_THREAD_LOCAL unsigned char *g_dv_on, *g_dv_walk, *g_dv_mesh;
PLAT_THREAD_LOCAL OmniList *g_car_lights;
PLAT_THREAD_LOCAL int *g_light_pick;
PLAT_THREAD_LOCAL signed char *g_feel_role;
PLAT_THREAD_LOCAL int g_dv_on_cap, g_dv_walk_cap, g_dv_mesh_cap, g_car_lights_cap, g_light_pick_cap, g_feel_role_cap;

int inst_scratch_room(int n) {
    return LIST_ROOM(g_dv_on, g_dv_on_cap, n) && LIST_ROOM(g_dv_walk, g_dv_walk_cap, n) && LIST_ROOM(g_dv_mesh, g_dv_mesh_cap, n) &&
           LIST_ROOM(g_car_lights, g_car_lights_cap, n + 1) && LIST_ROOM(g_light_pick, g_light_pick_cap, n + 1) &&
           LIST_ROOM(g_feel_role, g_feel_role_cap, n);
}

int add_instance(const char *name) {
    int i;
    for (i = 0; i < g_inst_count; i++) {
        if (strcasecmp(g_inst[i].name, name) == 0) {
            return i;
        }
    }
    if (!LIST_ROOM(g_m->inst, g_m->inst_cap, g_inst_count + 1) || !inst_scratch_room(g_inst_count + 1)) {
        return -1;
    }
    memset(&g_inst[g_inst_count], 0, sizeof(g_inst[0]));
    str_copy(g_inst[g_inst_count].name, sizeof(g_inst[0].name), name);
    g_inst[g_inst_count].light = light_role(name);
    g_inst[g_inst_count].parent = -1;
    g_inst[g_inst_count].piece = piece_of_name(name, &g_inst[g_inst_count].gone);
    return g_inst_count++;
}

void grab_token(const char *line, const char *key, char *out, size_t cap) {
    const char *p = strstr(line, key);
    size_t n = 0;
    out[0] = 0;
    if (!p) {
        return;
    }
    p += strlen(key);
    while (*p == ' ' || *p == '\t' || *p == '=') {
        p++;
    }
    if (*p == '"') {
        p++;
    }
    while (*p && *p != '"' && *p != '\r' && *p != '\n' && *p != ' ' && *p != '\t' && n + 1 < cap) {
        out[n++] = *p++;
    }
    out[n] = 0;
}

int line_key(const char *line, const char *key, char *out, size_t cap) {
    const char *p = line;
    size_t n = strlen(key);
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (strncasecmp(p, key, n) != 0 || p[n] != '=') {
        return 0;
    }
    grab_token(p + n, "=", out, cap);
    return 1;
}

/* A key of the .veh, read as the catalogue reads it (content.c read_keys): "Key[ ]=[ ]value" at the line's start; a quoted
   value keeps everything up to its closing quote, a bare one runs to the line's end or a // comment, trailing blanks
   off. File names keep their spaces (RallyWorld's "Graphics=Dacia Logan.gen"); line_key stopped at the first one. */
int veh_key(const char *line, const char *key, char *out, size_t cap) {
    const char *p = line;
    size_t n = strlen(key), k = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, key, n) != 0) return 0;
    p += n;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') {
        for (p++; p[k] && p[k] != '"' && p[k] != '\r' && p[k] != '\n'; k++) {
        }
    } else {
        for (; p[k] && p[k] != '\r' && p[k] != '\n' && !(p[k] == '/' && p[k + 1] == '/'); k++) {
        }
        while (k > 0 && (p[k - 1] == ' ' || p[k - 1] == '\t')) k--;
    }
    if (k + 1 > cap) k = cap - 1;
    memcpy(out, p, k);
    out[k] = 0;
    return 1;
}

/* Port tool ("carsurvey", spin.h spin_survey): the note told of each lookup of the load. */
SpinSurveyNote g_survey_fn;
void *g_survey_ctx;

void spin_set_ghost_brake(float brake) {
    g_ghost_brake = brake > 0 ? brake : 0;
}

void spin_set_ghost_discs(const float temp[4]) {
    int i;
    for (i = 0; i < 4; i++) g_ghost_brake_temp[i] = temp ? temp[i] : 0.0f;
}

void spin_set_ghost_glow(const float glow[4]) {
    g_ghost_glow_on = glow != 0;
    if (glow) memcpy(g_ghost_glow, glow, sizeof(g_ghost_glow));
}

float spin_body_disc_glow(int body, int corner, float temp) {
    const SpinModel *m = body_model(body);
    float lo, hi, a;
    if (!m || corner < 0 || corner > 3) return 0.0f;
    lo = m->glow_range[corner][0];
    hi = m->glow_range[corner][1];
    a = (temp - lo) / (hi > lo ? hi - lo : 1.0f);
    return a < 0 ? 0 : a > 1 ? 1 : a;
}

void spin_set_ghost_lights(int headlights, int rain_light) {
    g_ghost_head = headlights != 0;
    g_ghost_rain = rain_light != 0;
}

void spin_set_ghost_warning(int on) {
    g_ghost_warn = on != 0;
}

void spin_set_ghost_reverse(int reverse) {
    g_ghost_reverse = reverse != 0;
}

void spin_set_ghost_driver(int present) {
    g_ghost_driver = present != 0;
}

void spin_set_ghost_backfire(int image) {
    g_ghost_backfire = image;
}

int spin_body_backfire_frames(int body) {
    const SpinModel *m = body_model(physics_body(body));
    int p;
    for (p = 0; p < m->part_count; p++) {
        if (m->parts[p].bf_n > 0) return m->parts[p].bf_n;
    }
    return 0;
}

float spin_body_tyre_half(int body, int corner) {
    const SpinModel *m = body_model(physics_body(body));
    if (corner < 0 || corner > 3 || !m->tyre_ok[corner]) return 0;
    return 0.3675f * (m->tyre_x[corner][1] - m->tyre_x[corner][0]);
}

void spin_set_ghost_slot(int vslot) {
    g_ghost_vslot1 = vslot >= 0 ? vslot + 1 : 0;
}

void spin_set_ghost_livery(const char *veh_dir, const char *livery) {
    g_ghost_on = 0;
    if (!veh_dir || !veh_dir[0] || !livery || !livery[0]) {
        g_ghost_sig[0] = 0;
        g_ghost_set = 0;
        return;
    }
    g_ghost_set = ghost_set(veh_dir, livery, g_ghost_vslot1);
    str_copy(g_ghost_sig, sizeof(g_ghost_sig), g_ghost_set->sig);
    g_ghost_on = 1;
}

void spin_set_skin(const char *skin) {
    str_copy(g_skin, sizeof(g_skin), skin ? skin : "");
}

/* The model drops one of its textures (the last holder deletes it). */
static void model_drop_tex(unsigned tex) {
    int t;
    for (t = 0; t < g_texture_count; t++) {
        if (g_textures[t] != tex) continue;
        release_tex(tex);
        g_texture_count--;
        g_textures[t] = g_textures[g_texture_count];
        str_copy(g_tex_name[t], sizeof(g_tex_name[0]), g_tex_name[g_texture_count]);
        g_tex_name[g_texture_count][0] = 0;
        return;
    }
}

static int part_uses_tex(unsigned tex) {
    int p, f;
    for (p = 0; p < g_part_count; p++) {
        if (g_parts[p].tex == tex) return 1;
        for (f = 0; f < g_parts[p].frame_count; f++) {
            if (*part_frame(&g_parts[p], f) == tex) return 1;
        }
    }
    return 0;
}

/* A new skin on the showroom car without loading the model again (spec_modeles_voiture 6.4.2): its 22 generic slots
   take the files of the current skin as the imposed name (the helmet: the profile's when its file is there); the pit
   box is not one of them. A slot with no file shows its material's own texture. The race car is not touched: its skin
   is the one it was loaded with. Livery maps no part uses any more are let go. */
void spin_skin_refresh(void) {
    unsigned slot_tex[GENERIC_SLOTS];
    unsigned char done[GENERIC_SLOTS];
    unsigned *old;
    int old_n = 0, p, t;
    use_player();
    if (g_variant != VARIANT_SPINNER || g_car_count <= 0 || str_eq(g_player_set.imposed, g_skin)) return;
    old = malloc((size_t)(g_texture_count > 0 ? g_texture_count : 1) * sizeof(*old));
    if (!old) return;
    str_copy(g_player_set.imposed, sizeof(g_player_set.imposed), g_skin);
    g_player_set.body[0] = 0;
    for (t = 0; t < g_texture_count; t++) {
        if (g_tex_name[t][0] == 'g' && g_tex_name[t][1] == ':') old[old_n++] = g_textures[t];
    }
    g_tex_skip = settings_texture_skip();
    memset(done, 0, sizeof(done));
    for (p = 0; p < g_part_count; p++) {
        SpinPart *part = &g_parts[p];
        int s = part->generic;
        if (s < 0 || s >= GENERIC_CAR_SLOTS || part->light != LIGHT_NONE || !livery_on_base(&g_player_set, s)) continue;
        if (!done[s]) {
            slot_tex[s] = upload_generic(s);
            if (!slot_tex[s] && g_m->generic_own[s][0]) {
                slot_tex[s] = upload_named(g_m->generic_own[s], g_m->generic_own_frame[s], &g_m->generic_use[s], 0);
            }
            done[s] = 1;
        }
        part->tex = slot_tex[s];
    }
    g_tex_skip = 0;
    for (t = 0; t < old_n; t++) {
        if (!part_uses_tex(old[t])) model_drop_tex(old[t]);
    }
    free(old);
}

void spin_set_run_mask(unsigned mask) {
    g_run_mask = mask;
}

/* ---- pit boxes (spec_modeles_voiture 6.4.4) ---- */

/* Pit box maps, kept until spin_pitbox_release: the track draws them as long as it is loaded. One entry per car and
   pit (its answer, 0 when no file loads), one per file loaded (shared). */
typedef struct PitboxAsk {
    char key[480];
    unsigned tex;
    char file[112]; /* a lent map's file (lent_tex), "" none */
} PitboxAsk;
typedef struct PitboxFile {
    char key[72];
    unsigned tex;
} PitboxFile;
static PitboxAsk *g_pb_ask;
static int g_pb_ask_n, g_pb_ask_cap;
static PitboxFile *g_pb_file;
static int g_pb_file_n, g_pb_file_cap;
static unsigned g_pb_bytes;

/* The map of material PITBOXnn for a car whose imposed name is `body` (the body file it loaded): the livery chain of
   the "pitbox" slot (body, its Misc\, TrackLivery, DefaultLivery: three at most), each + "pitbox" + its extension,
   the rest filled with pitboxnn.dds; the first file that loads, sent as the track's textures are. 0 when none. */
static unsigned pitbox_tex(const LiverySet *ls, const char *body, int nn) {
    static LiverySet tmp;
    LiveryFile files[3];
    char key[480];
    unsigned tex = 0;
    int n, i;
    snprintf(key, sizeof(key), "%s|%s|%d", ls->dir, body, nn);
    for (i = 0; i < g_pb_ask_n; i++) {
        if (str_eq(g_pb_ask[i].key, key)) return g_pb_ask[i].tex;
    }
    tmp = *ls;
    tmp.has_imposed = 1;
    str_copy(tmp.imposed, sizeof(tmp.imposed), body);
    tmp.helmet[0] = 0;
    n = livery_files(&tmp, SLOT_PITBOX, files);
    for (; n < 3; n++) {
        files[n].dir = ls->dir;
        snprintf(files[n].stem, sizeof(files[n].stem), "pitbox%02d", nn);
        str_copy(files[n].ext, sizeof(files[n].ext), ".dds");
    }
    for (i = 0; i < 3 && !tex; i++) {
        char fkey[72], file[112];
        uint8_t *data = 0;
        size_t size = 0;
        int k;
        livery_key(&files[i], fkey, sizeof(fkey));
        for (k = 0; k < g_pb_file_n && !tex; k++) {
            if (str_eq(g_pb_file[k].key, fkey)) tex = g_pb_file[k].tex;
        }
        if (tex || !livery_read(&files[i], file, sizeof(file), &data, &size)) continue;
        {
            GlTex got = glview_upload_encoded(file, data, size, 1);
            if (got.tex) {
                if (g_pb_file_n >= g_pb_file_cap) {
                    g_pb_file_cap = g_pb_file_cap ? g_pb_file_cap * 2 : 16;
                    g_pb_file = xrealloc(g_pb_file, (size_t)g_pb_file_cap * sizeof(PitboxFile));
                }
                str_copy(g_pb_file[g_pb_file_n].key, sizeof(g_pb_file[0].key), fkey);
                g_pb_file[g_pb_file_n++].tex = got.tex;
                g_pb_bytes += gl_bytes(&got, image_dds_format(data, size), 0);
                tex = got.tex;
            }
        }
        free(data);
    }
    if (g_pb_ask_n >= g_pb_ask_cap) {
        g_pb_ask_cap = g_pb_ask_cap ? g_pb_ask_cap * 2 : 16;
        g_pb_ask = xrealloc(g_pb_ask, (size_t)g_pb_ask_cap * sizeof(PitboxAsk));
    }
    str_copy(g_pb_ask[g_pb_ask_n].key, sizeof(g_pb_ask[0].key), key);
    g_pb_ask[g_pb_ask_n].file[0] = 0;
    g_pb_ask[g_pb_ask_n++].tex = tex;
    return tex;
}

unsigned spin_pitbox_tex(const char *veh_dir, const char *livery, int nn) {
    LiverySet *ls;
    sim_exclusive("pit box");
    if (!veh_dir || !veh_dir[0] || !livery || !livery[0] || nn < 1) {
        return 0;
    }
    ls = ghost_set(veh_dir, livery, 0);
    if (!ls->body_known) {
        /* An opponent's imposed name is its body file (the game keeps the one that loaded). */
        livery_first_file(ls, 0, ls->body, sizeof(ls->body));
        ls->body_known = 1;
    }
    return pitbox_tex(ls, ls->body, nn);
}

unsigned spin_player_pitbox_tex(int nn) {
    sim_exclusive("pit box");
    if (!g_player_set.dir[0] || nn < 1) return 0;
    /* Its imposed name: the body file of the loaded car, the menu's skin before it is loaded. */
    return pitbox_tex(&g_player_set, g_player_set.body_known ? g_player_set.body : g_skin, nn);
}

/* A car's livery map of a generic slot lent to a model of the scene that is not the car (spec_modeles_voiture 6.7): the
   car's own candidates (livery_files: its imposed name, Misc\, TrackLivery, PitcrewLivery for 8 to 11, DefaultLivery,
   then <material>_nnn.dds), the first file that loads; kept with the pit boxes' maps (one per file, shared). One answer
   per car and slot (its file's name too), 0 when no file loads. */
static unsigned lent_tex(const LiverySet *ls, int slot, char *file_out, size_t fcap) {
    LiveryFile files[3];
    char key[480];
    unsigned tex = 0;
    int n, i;
    if (file_out && fcap) file_out[0] = 0;
    if (slot < 0 || slot >= GENERIC_CAR_SLOTS) return 0;
    snprintf(key, sizeof(key), "lent|%s|%s|%s|%d|%d", ls->dir, ls->has_imposed ? ls->imposed : "", ls->def, ls->vslot1, slot);
    for (i = 0; i < g_pb_ask_n; i++) {
        if (str_eq(g_pb_ask[i].key, key)) {
            if (file_out && fcap) str_copy(file_out, fcap, g_pb_ask[i].file);
            return g_pb_ask[i].tex;
        }
    }
    n = livery_files(ls, slot, files);
    for (i = 0; i < n && !tex; i++) {
        char fkey[72], file[112];
        uint8_t *data = 0;
        size_t size = 0;
        int k;
        livery_key(&files[i], fkey, sizeof(fkey));
        for (k = 0; k < g_pb_file_n && !tex; k++) {
            if (str_eq(g_pb_file[k].key, fkey)) tex = g_pb_file[k].tex;
        }
        if (tex) {
            if (file_out && fcap) str_copy(file_out, fcap, base_name_of(files[i].stem));
            break;
        }
        if (!livery_read(&files[i], file, sizeof(file), &data, &size)) continue;
        {
            GlTex got = glview_upload_encoded(file, data, size, 1);
            if (got.tex) {
                if (g_pb_file_n >= g_pb_file_cap) {
                    g_pb_file_cap = g_pb_file_cap ? g_pb_file_cap * 2 : 16;
                    g_pb_file = xrealloc(g_pb_file, (size_t)g_pb_file_cap * sizeof(PitboxFile));
                }
                str_copy(g_pb_file[g_pb_file_n].key, sizeof(g_pb_file[0].key), fkey);
                g_pb_file[g_pb_file_n++].tex = got.tex;
                g_pb_bytes += gl_bytes(&got, image_dds_format(data, size), 0);
                tex = got.tex;
                if (file_out && fcap) str_copy(file_out, fcap, file);
            }
        }
        free(data);
    }
    if (g_pb_ask_n >= g_pb_ask_cap) {
        g_pb_ask_cap = g_pb_ask_cap ? g_pb_ask_cap * 2 : 16;
        g_pb_ask = xrealloc(g_pb_ask, (size_t)g_pb_ask_cap * sizeof(PitboxAsk));
    }
    str_copy(g_pb_ask[g_pb_ask_n].key, sizeof(g_pb_ask[0].key), key);
    str_copy(g_pb_ask[g_pb_ask_n].file, sizeof(g_pb_ask[0].file), file_out ? file_out : "");
    g_pb_ask[g_pb_ask_n++].tex = tex;
    return tex;
}

int spin_generic_slot(const char *material) {
    return material ? generic_slot(material) : -1;
}

const char *spin_generic_name(int slot) {
    return slot >= 0 && slot < GENERIC_CAR_SLOTS ? k_generic[slot][0] : "";
}

unsigned spin_player_slot_tex(int slot, char *file, size_t cap) {
    sim_exclusive("lent livery");
    if (file && cap) file[0] = 0;
    if (!g_player_set.dir[0]) return 0;
    return lent_tex(&g_player_set, slot, file, cap);
}

unsigned spin_slot_tex(const char *veh_dir, const char *livery, int vslot, int slot) {
    sim_exclusive("lent livery");
    if (!veh_dir || !veh_dir[0] || !livery || !livery[0]) return 0;
    return lent_tex(ghost_set(veh_dir, livery, vslot >= 0 ? vslot + 1 : 0), slot, 0, 0);
}

int livery_lent_bytes(const LiverySet *ls, int slot, uint8_t **data, size_t *size, char *file, size_t fcap) {
    LiveryFile files[3];
    int n, i;
    *data = 0;
    *size = 0;
    if (file && fcap) file[0] = 0;
    if (!ls || slot < 0 || slot >= GENERIC_CAR_SLOTS) return 0;
    n = livery_files(ls, slot, files);
    for (i = 0; i < n; i++) {
        char name[112];
        if (!livery_read(&files[i], name, sizeof(name), data, size)) continue;
        if (file && fcap) str_copy(file, fcap, name);
        return 1;
    }
    return 0;
}

int spin_player_slot_bytes(int slot, uint8_t **data, size_t *size, char *file, size_t cap) {
    *data = 0;
    *size = 0;
    if (!g_player_set.dir[0]) return 0;
    return livery_lent_bytes(&g_player_set, slot, data, size, file, cap);
}

int spin_slot_bytes(const char *veh_dir, const char *livery, int vslot, int slot, uint8_t **data, size_t *size, char *file, size_t cap) {
    *data = 0;
    *size = 0;
    sim_exclusive("lent livery");
    if (!veh_dir || !veh_dir[0] || !livery || !livery[0]) return 0;
    return livery_lent_bytes(ghost_set(veh_dir, livery, vslot >= 0 ? vslot + 1 : 0), slot, data, size, file, cap);
}

unsigned spin_pitbox_bytes(void) {
    return g_pb_bytes;
}

void spin_pitbox_release(void) {
    int i;
    sim_exclusive("pit box");
    for (i = 0; i < g_pb_file_n; i++) {
        if (g_pb_file[i].tex) glview_free_tex(g_pb_file[i].tex);
    }
    free(g_pb_file);
    free(g_pb_ask);
    g_pb_file = 0;
    g_pb_ask = 0;
    g_pb_file_n = g_pb_file_cap = g_pb_ask_n = g_pb_ask_cap = 0;
    g_pb_bytes = 0;
}

void spin_focus_cockpit(int on) {
    g_focus_cockpit = on ? 1 : 0;
}

void spin_set_ghost_steer(float s) {
    g_ghost_steer = s < -1.0f ? -1.0f : s > 1.0f ? 1.0f : s;
}

void spin_set_watched(int on) {
    g_watched = on ? 1 : 0;
}

void spin_focus_release(void) {
    sim_exclusive("spin focus");
    hd_free();
}

void spin_set_camera(const float eye[3], const float target[3]) {
    int k;
    g_cam_valid = 0;
    if (!eye || !target) {
        return;
    }
    for (k = 0; k < 3; k++) g_cam_eye[k] = eye[k];
    g_cam_valid = 1;
}

void spin_set_view(int view) {
    g_view_mode = view == SPIN_VIEW_COCKPIT ? SPIN_VIEW_COCKPIT : SPIN_VIEW_OUTSIDE;
}

void spin_set_car_state(const SpinCarState *s) {
    if (s) {
        g_state = *s;
    } else {
        memset(&g_state, 0, sizeof(g_state));
    }
}

void spin_car_dent(int car, const DeformOp *op) {
    DentCar *dc;
    DeformPlan plan;
    sim_exclusive("spin dent");
    if (!op || !(dc = dent_car_of(car, 1))) return;
    /* The port's soft pieces the dent reaches (~Soft Pieces). */
    soft_dent(dc, op);
    if (!g_m->dent_ok) return;
    deform_list_put(&dc->list, op, &plan);
    dent_run(dc, &plan);
}

void spin_car_dent_time(int car, float t) {
    DentCar *dc = dent_car_of(car, 0);
    DeformPlan plan;
    if (!dc || dc->list.n <= 0) return;
    sim_exclusive("spin dent");
    deform_list_to(&dc->list, t, -1, &plan);
    dent_run(dc, &plan);
}

int spin_car_dent_off(int car) {
    const DentCar *dc = dent_car_of(car, 0);
    int p, i, n = 0;
    if (!dc || !dc->v || dc->parts != g_part_count) return 0;
    for (p = 0; p < dc->parts; p++) {
        const float *v = dc->v[p], *r = g_parts[p].verts;
        if (!v) continue;
        for (i = 0; i < g_parts[p].vcount; i++) n += v[8 * i] != r[8 * i] || v[8 * i + 1] != r[8 * i + 1] || v[8 * i + 2] != r[8 * i + 2];
    }
    return n;
}

void spin_car_dent_clear(int car) {
    SpinModel *was = g_m;
    int slot, c;
    sim_exclusive("spin dent");
    for (slot = 0; slot <= g_body_slots; slot++) {
        SpinModel *m = g_models[slot];
        if (!m || (car >= -2 && m != was)) continue;
        for (c = 0; c < m->dcar_n; c++) {
            if (car >= -2 && c != car + 2) continue;
            g_m = m;
            dent_car_drop(&m->dcar[c]);
            deform_list_clear(&m->dcar[c].list);
        }
    }
    g_m = was;
}

void spin_dent_report(char *out, size_t cap) {
    SpinModel *was = g_m;
    unsigned cpu = 0, gpu = 0, tables = 0;
    int slot, c, p, cars = 0, parts = 0, models = 0;
    for (slot = 0; slot <= g_body_slots; slot++) {
        SpinModel *m = g_models[slot];
        if (!m) continue;
        g_m = m;
        if (m->dent_ok) models++;
        for (p = 0; p < m->part_count; p++) {
            const SpinPart *part = &m->parts[p];
            const DentPart *dp = part->dp;
            if (!dp) continue;
            tables += (unsigned)part->vcount * 32u;
            if (part->uv4) tables += (unsigned)part->vcount * 32u;
            if (part->colors) tables += (unsigned)part->vcount * 8u;
            if (part->bump) tables += (unsigned)part->vcount * 24u;
            if (part->indices) tables += (unsigned)part->icount * 2u;
            if (dp->lim2) tables += (unsigned)part->vcount * 4u;
            if (dp->fref) tables += (unsigned)part->vcount * FOLLOW_K * 8u;
            if (dp->adj_at) tables += (unsigned)(part->vcount + 1 + dp->adj_at[part->vcount]) * 4u;
        }
        for (c = 0; c < m->dcar_n; c++) {
            const DentCar *dc = &m->dcar[c];
            int any = 0;
            for (p = 0; dc->v && p < dc->parts; p++) {
                if (!dc->v[p]) continue;
                any = 1;
                parts++;
                cpu += (unsigned)m->parts[p].vcount * 32u;
                if (dc->vbo[p]) gpu += (unsigned)m->parts[p].vcount * (unsigned)rvert_stride(part_rmat(&m->parts[p]));
            }
            cars += any;
        }
    }
    g_m = was;
    snprintf(out, cap,
             "dents: %d models with tables (%u KiB of CPU meshes and tables), %d cars dented, %d parts copied (%u KiB CPU, %u KiB GPU); %u operations "
             "on parts, %u buffers written, %.2f ms",
             models, (tables + 1023u) / 1024u, cars, parts, (cpu + 1023u) / 1024u, (gpu + 1023u) / 1024u, g_dent_ops, g_dent_uploads,
             (double)g_dent_us / 1000.0);
}

/* Also the moment the race model is brought in when the showroom one is loaded (session start, reset). The body's
   deformation is not this: its list (spin_car_dent, spin_car_dent_clear). */
void spin_car_repair(void) {
    sim_exclusive("spin repair");
    use_player();
    if (g_variant != VARIANT_RACE) {
        switch_variant(VARIANT_RACE);
        return;
    }
    apply_activation();
}

const char *spin_status(void) {
    return g_spin_status;
}

void spin_shutdown(void) {
    int slot;
    hd_free();
    for (slot = 0; slot <= g_body_slots; slot++) {
        if (!g_models[slot]) continue;
        g_m = g_models[slot];
        clear_model();
        g_m->graphics[0] = 0;
        dent_model_free(g_m, 1);
        wslots_free(g_m);
        if (slot > 0) {
            free(g_models[slot]);
            g_models[slot] = 0;
        }
    }
    use_player();
    while (g_models_old_n > 0) free(g_models_old[--g_models_old_n]);
    g_loaded[0] = 0;
    g_spin_status[0] = 0;
    g_veh_path[0] = 0;
    g_variant = VARIANT_SPINNER;
}

/* Wheel geometry of an opponent body (spin_load_body); 0 is the player's model. The physics of an AI car with
   its own vehicle takes its wheels from its own model. */
int spin_body_wheel_geom(int body, int corner, float center[3], float *radius) {
    const SpinModel *m = body_model(physics_body(body));
    if (corner >= 0 && corner <= 3 && m->wheel_found[corner]) {
        wheel_centre_of(m, corner, center);
        *radius = m->wheel_geom[corner][3];
        return 1;
    }
    return 0;
}

/* The feeler generation's shape of a body's race model (spin.h): an opponent model of the player's GEN reads the
   player's, as the wheels do, unless the player's is not a race model (the menu: the showroom's). */
int spin_body_feeler_shape(int body, SpinFeelShape *out) {
    const SpinModel *m = body_model(physics_body(body));
    if (!out) return 0;
    if (!m->feel.ok) m = body_model(body);
    *out = m->feel;
    return m->feel.ok;
}

/* The cockpit info's BodySparks of a body's model (spin.h), read as the feeler shape is. */
int spin_body_sparks(int body) {
    const SpinModel *m = body_model(physics_body(body));
    if (!m->feel.ok) m = body_model(body);
    return m->body_sparks;
}

/* The set of instruments of a body's model (cockpit.h): the model the car is drawn with (0 the player's). */
int spin_body_cockpit(int body) {
    return body_model(body)->ck_set;
}

/* The cockpit info's FlowCenter of a body's model (spin.h), read as BodySparks is. */
void spin_body_flow_center(int body, float out[3]) {
    const SpinModel *m = body_model(physics_body(body));
    if (!m->feel.ok) m = body_model(body);
    memcpy(out, m->flow_center, sizeof(m->flow_center));
}

/* The collision hull of a body's race model (spin.h), read as the feeler shape is. */
int spin_body_hull(int body, SpinHull *out) {
    const SpinModel *m = body_model(physics_body(body));
    if (!out) return 0;
    if (!m->feel.ok) m = body_model(body);
    out->verts = m->hull_v;
    out->vert_count = m->hull_vn;
    out->idx = m->hull_i;
    out->tri_count = m->hull_n;
    out->mesh_end = m->hull_mend;
    out->mesh_count = m->hull_meshes;
    return m->hull_n;
}

/* ---- The wiper tool (spin.h; wipertool.c; PORTING "The wiper tool (the port's own)") ---- */

void spin_wipers_tool(int on, const WiperFile *live) {
    int i;
    g_wt_keep = on != 0;
    g_wt_live = on ? live : 0;
    /* the meshes kept stay while the tool is on (its next load of the model takes them again) */
    if (on) return;
    for (i = 0; i < g_wt_mesh_n; i++) free(g_wt_mesh[i].plain);
    free(g_wt_mesh);
    g_wt_mesh = 0;
    g_wt_mesh_n = 0;
    free(g_wt_names);
    g_wt_names = 0;
    g_wt_names_n = 0;
}

int spin_wipers_reload(void) {
    int i, ok;
    SpinModel *was = g_m;
    use_player();
    if (!g_veh_path[0] || g_variant != VARIANT_RACE) {
        g_m = was;
        return 0;
    }
    for (i = 0; i < g_wt_mesh_n; i++) free(g_wt_mesh[i].plain);
    g_wt_mesh_n = 0;
    if (g_wt_names) memset(g_wt_names, 0, sizeof(g_wt_names[0]) * (size_t)g_wt_names_n);
    g_variant = VARIANT_SPINNER;
    switch_variant(VARIANT_RACE);
    ok = g_variant == VARIANT_RACE && g_part_count > 0;
    g_m = was;
    return ok;
}

const WiperFile *spin_wipers_loaded(int *on, int *src) {
    const SpinModel *m = g_models[0];
    if (on) *on = m->wf_on;
    if (src) *src = m->wf_src;
    return m->wf;
}

const char *spin_wipers_gen(void) {
    return g_models[0]->graphics;
}

void spin_wipers_gen_key(char *out, size_t cap) {
    SpinModel *was = g_m;
    use_player();
    wf_gen_key(g_m->graphics, out, cap);
    g_m = was;
}

const char *spin_wipers_cockpit(void) {
    return g_wt_cockpit;
}

const char *spin_wipers_veh(void) {
    return g_veh_path;
}

const char *spin_wipers_root(void) {
    return g_root;
}

int spin_wipers_meshes(const SpinWiperMesh **out) {
    *out = g_wt_mesh;
    return g_wt_mesh_n;
}

int spin_wipers_game_own(void) {
    SpinModel *was = g_m;
    int own;
    use_player();
    own = wipers_turned_by_game() && (!g_m->wf || g_m->wf_own);
    g_m = was;
    return own;
}

int spin_wipers_deduced(WiperBlade *out, int cap) {
    RainWiper w[RAIN_WIPERS];
    const SpinModel *m = g_models[0];
    int n = m && m->rg ? rainfx_glass_deduced(m->rg, w) : 0, k;
    if (n > RAIN_WIPERS) n = RAIN_WIPERS;
    for (k = 0; k < n && k < cap; k++) {
        WiperBlade *b = &out[k];
        wiper_blade_default(b);
        memcpy(b->pivot, w[k].pivot, sizeof(b->pivot));
        memcpy(b->axis, w[k].axis, sizeof(b->axis));
        memcpy(b->rest, w[k].ref, sizeof(b->rest));
        b->angle[0] = 0.0f;
        b->angle[1] = w[k].sweep * 57.29578f;
        b->rate = 0.0f;
        b->reach[0] = w[k].r0;
        b->reach[1] = w[k].r1;
        b->width = w[k].half;
    }
    return k;
}

int spin_wipers_now(int k, float pivot[3], float axis[3], float *cur) {
    SpinModel *was = g_m;
    int w;
    use_player();
    w = wf_slot(k);
    if (w < 0 || !g_m->ws[w].pivot_ok) {
        g_m = was;
        return 0;
    }
    memcpy(pivot, g_m->ws[w].pivot, sizeof(g_m->ws[w].pivot));
    memcpy(axis, g_m->ws[w].axis, sizeof(g_m->ws[w].axis));
    if (cur) *cur = g_m->ws[w].turn.cur;
    if (g_m->ws[w].over) {
        /* (the file's own way) */
        v3_scale(axis, axis, -1.0f);
        if (cur) *cur = -*cur;
    }
    g_m = was;
    return 1;
}

void spin_wipers_live(const WiperFile *f) {
    SpinModel *was = g_m;
    int k;
    use_player();
    if (g_m->wf && f) wiper_file_copy(g_m->wf, f);
    if (g_m->wf && g_m->wf_on && f) {
        for (k = 0; k < f->count; k++) {
            int w = wf_slot(k);
            const WiperBlade *b = &f->blade[k];
            RvWiper *rw;
            int over;
            if (w < 0) continue;
            rw = &g_m->ws[w].turn;
            over = g_m->ws[w].over;
            wf_place(w, b);
            /* where it stands, counted about its axis as it is now */
            if (over != g_m->ws[w].over) {
                rw->cur = -rw->cur;
                rw->back = !rw->back;
            }
            if (rw->cur < rw->angle[0] || rw->cur > rw->angle[1]) rw->cur = rw->angle[0];
        }
        wf_arms(0);
    }
    /* the glass's wipers made again at the next frame (rain_own_wipers) */
    g_m->rg_own_done = 0;
    g_m->rg_own_n = 0;
    g_m = was;
}

void spin_wipers_pose(int k, float a) {
    SpinModel *was = g_m;
    int w;
    use_player();
    w = wf_slot(k);
    if (w >= 0) {
        g_m->ws[w].turn.cur = g_m->ws[w].over ? -a : a;
        g_m->ws[w].turn.back = 0;
    }
    g_m = was;
}

void spin_wipers_restart(void) {
    SpinModel *was = g_m;
    int w;
    use_player();
    for (w = 0; w < g_m->ws_n; w++) {
        g_m->ws[w].turn.cur = g_m->ws[w].turn.angle[0];
        g_m->ws[w].turn.back = 0;
        g_m->ws[w].wait = g_m->ws[w].delay;
    }
    g_m = was;
}
