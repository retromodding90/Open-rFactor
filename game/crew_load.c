/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A crew set read (crew.ini, the glTF 2.0 model, the roles' geometry in chunks of bones), the sets found and freed,
   the tools' contacts and the men's reach measured on the clips, and the load at the track's (crew_load). */
#include "crew.h"

#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "image.h"
#include "modfs.h"
#include "net.h"
#include "plat.h"
#include "png.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "settings.h"
#include "shaders.h"
#include "third_party/cgltf.h"
#include "third_party/monocypher/monocypher.h"
#include "vec3.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

/* ---- the set's text (crew.ini) ---- */

static int anchor_of(const char *v) {
    int k;
    for (k = 0; k < A_NONE; k++) {
        if (strcasecmp(v, k_anchor[k]) == 0) return k;
    }
    return A_NONE;
}

/* crew.ini [Set] Kind: Open, Closed, Stock (the cars the set is for); anything else -1 (any car). */
static int kind_of(const char *v) {
    return strncasecmp(v, "Open", 4) == 0 ? CAR_OPEN : strncasecmp(v, "Closed", 6) == 0 ? CAR_CLOSED : strncasecmp(v, "Stock", 5) == 0 ? CAR_STOCK : -1;
}

const char *crew_kind_words(int kind) {
    return kind == CAR_OPEN ? "open wheels" : kind == CAR_CLOSED ? "closed wheels" : kind == CAR_STOCK ? "stock cars" : "any car";
}

static int wheel_of(const char *v) {
    static const char *const k[4] = {"FL", "FR", "RL", "RR"};
    int i;
    for (i = 0; i < 4; i++) {
        if (strcasecmp(v, k[i]) == 0) return i;
    }
    return -1;
}

/* A clip of the set by its name, -1 none. */
int clip_index(const char *name) {
    int i;
    for (i = 0; i < g_set.nclips; i++) {
        if (strcmp(g_set.clips[i].name, name) == 0) return i;
    }
    return -1;
}

/* A [Role]'s step: its clips by name, comma-separated. */
static void role_step(Role *ro, int step, const char *list) {
    char buf[1024], *p, *q;
    str_copy(buf, sizeof(buf), list);
    ro->nclip[step] = 0;
    for (p = buf; p && *p && ro->nclip[step] < STEP_CLIPS; p = q) {
        int c;
        q = strchr(p, ',');
        if (q) *q++ = 0;
        p = str_trim(p);
        c = clip_index(p);
        if (c < 0) {
            crew_say("pitcrew: set %s: role %s, %s: no clip %s in the model", g_set.name, ro->name, k_step[step], p);
            continue;
        }
        ro->clip[step][ro->nclip[step]++] = c;
    }
}

/* A list of steps (PropsSteps): a bit per step named. */
static uint64_t steps_of(const char *list) {
    char buf[512], *p, *q;
    uint64_t bits = 0;
    int s;
    str_copy(buf, sizeof(buf), list);
    for (p = buf; p && *p; p = q) {
        q = strchr(p, ',');
        if (q) *q++ = 0;
        p = str_trim(p);
        for (s = 0; s < S_STEPS; s++) {
            if (strcasecmp(p, k_step[s]) == 0) bits |= 1ull << s;
        }
    }
    return bits;
}

/* "clip@t": the clip and a time in it. */
static int clip_at(const Role *ro, const char *key, const char *v, int *clip, float *t) {
    char buf[128], *at;
    str_copy(buf, sizeof(buf), v);
    at = strchr(buf, '@');
    if (at) *at++ = 0;
    *clip = clip_index(str_trim(buf));
    *t = at ? (float)atof(at) : 0.0f;
    if (*clip < 0) crew_say("pitcrew: set %s: role %s, %s: no clip %s in the model", g_set.name, ro->name, key, buf);
    return *clip >= 0;
}

/* A wheel object's name (Carry=, RepairPlace=): o or n (old, new), then FL FR RL RR; its index in OBJS' order, -1
   none. */
int crew_obj_of(const char *v) {
    int w;
    if ((v[0] != 'o' && v[0] != 'n') || (w = wheel_of(v + 1)) < 0) return -1;
    return w + (v[0] == 'n' ? 4 : 0);
}

/* Carry=obj,clipA@tA,clipB@tB (appear 0), Unused=obj,clipA@tA,clipB@tB (appear 2: the same span for a new wheel whose
   tyre is not changed), Appear=obj,clip@t (appear 1, read and no longer used). Unused= lines were kept as Appear= ones
   until 17 December 2026, so that a new wheel not put on vanished from its man's hands. */
static void carry_read(Role *ro, const char *key, const char *val, int appear) {
    char buf[256], *f[3] = {0, 0, 0}, *p;
    int k = 0;
    CarryDef d;
    memset(&d, 0, sizeof(d));
    str_copy(buf, sizeof(buf), val);
    for (p = buf; p && k < 3; k++) {
        f[k] = str_trim(p);
        p = strchr(p, ',');
        if (p) *p++ = 0;
    }
    if (!f[0] || !f[1] || (d.obj = crew_obj_of(str_trim(f[0]))) < 0 || !clip_at(ro, key, f[1], &d.ca, &d.ta)) {
        crew_say("pitcrew: set %s: role %s: %s=%s not read", g_set.name, ro->name, key, val);
        return;
    }
    if (appear == 1) {
        if (ro->nappear < 4) ro->appear[ro->nappear++] = d;
        return;
    }
    if (!f[2] || !clip_at(ro, key, f[2], &d.cb, &d.tb)) return;
    d.unused = appear == 2;
    if (ro->ncarry < CARRY_MAX) ro->carry[ro->ncarry++] = d;
    else crew_say("pitcrew: set %s: role %s: %s=%s not read (more than %d Carry= and Unused= lines)", g_set.name, ro->name,
                  key, val, CARRY_MAX);
}

static int read_vec3(const char *v, float out[3]) {
    return sscanf(v, "%f , %f , %f", &out[0], &out[1], &out[2]) == 3;
}

/* crew.ini: [Set] (Name, Model, ModelLow, Garage, HubFL...) then each [Role]. pass 0: the [Set] only (the model's file),
   pass 1: the roles, the model read. */
/* The nodes the port reads besides the skins' joints, read at pass 0 (part of the skeleton the clips move): the roles'
   WheelNode, Tool and Hose nodes, the set's arms, spine and hips. */
#define EXTRA_NAMES 48
static char g_wheel_names[EXTRA_NAMES][64];
static int g_nwheel_names;

/* A comma-separated list of node names into the extra names. */
static void extra_names(const char *list) {
    char buf[256], *p, *q;
    str_copy(buf, sizeof(buf), list);
    for (p = buf; p && *p && g_nwheel_names < EXTRA_NAMES; p = q) {
        q = strchr(p, ',');
        if (q) *q++ = 0;
        p = str_trim(p);
        if (*p) str_copy(g_wheel_names[g_nwheel_names++], 64, p);
    }
}

/* [Set] Life's names (crew_life.c), in its order; the ones not given empty. */
static void life_names(const char *list) {
    char buf[320], *p, *q;
    int k = 0;
    memset(g_set.life_names, 0, sizeof(g_set.life_names));
    str_copy(buf, sizeof(buf), list);
    for (p = buf; p && k < LIFE_JOINTS; p = q, k++) {
        q = strchr(p, ',');
        if (q) *q++ = 0;
        str_copy(g_set.life_names[k], sizeof(g_set.life_names[k]), str_trim(p));
    }
}

/* "a,b" into two names (the second may be empty). */
static void two_names(const char *v, char *a, char *b, size_t cap) {
    char buf[160], *c;
    str_copy(buf, sizeof(buf), v);
    c = strchr(buf, ',');
    if (c) *c++ = 0;
    str_copy(a, cap, str_trim(buf));
    str_copy(b, cap, c ? str_trim(c) : "");
}

/* "a,b,c" into three names. */
static void three_names(const char *v, char out[3][48]) {
    char buf[200], *p = buf, *q;
    int k;
    str_copy(buf, sizeof(buf), v);
    for (k = 0; k < 3; k++) {
        q = p ? strchr(p, ',') : 0;
        if (q) *q++ = 0;
        str_copy(out[k], 48, p ? str_trim(p) : "");
        p = q;
    }
}

/* [Set] Livery=<slot>,<material>[,<material>...] (a port feature, as the whole set): the model's materials that wear the
   car's livery map of a pit crew's slot in place of their own map. The slot by the VEH's name (pitbody, pithelmet,
   lollipop, refueler) or the game's material's (wcpitbody...): the maps the game gives its crew's generic materials
   (spec_modeles_voiture 6.7). The car's map goes through the material's UVs as the game's does (spec_modeles_voiture
   6.3): a material listed here must be mapped for the maps of the cars the set serves. Read once the materials are made
   (the second pass); a name the model does not have is reported and skipped (the light model may have other names). */
static void livery_line(const char *val) {
    static const char *const k_lv[CREW_LIVERY_SLOTS] = {"pitbody", "pithelmet", "lollipop", "refueler"};
    char buf[512], *p, *q;
    int slot = -1, k;
    str_copy(buf, sizeof(buf), val);
    q = strchr(buf, ',');
    if (q) *q++ = 0;
    p = str_trim(buf);
    for (k = 0; k < CREW_LIVERY_SLOTS; k++) {
        if (strcasecmp(p, k_lv[k]) == 0 || (strncasecmp(p, "wc", 2) == 0 && strcasecmp(p + 2, k_lv[k]) == 0)) slot = k;
    }
    if (slot < 0) {
        crew_say("pitcrew: set %s: Livery=%s: not a pit crew's livery slot (pitbody, pithelmet, lollipop, refueler): skipped", g_set.name, val);
        return;
    }
    for (p = q; p && *p; p = q) {
        int found = 0;
        q = strchr(p, ',');
        if (q) *q++ = 0;
        p = str_trim(p);
        if (!*p) continue;
        for (k = 0; k < g_set.nmats; k++) {
            if (strcasecmp(g_set.mats[k].name, p) != 0) continue;
            g_set.mats[k].lv = slot + 1;
            found = 1;
        }
        if (found) g_set.lv_mask |= 1u << slot;
        crew_say("pitcrew: set %s: Livery: material %s %s the car's %s map", g_set.name, p, found ? "wears" : "is not in the model: nothing wears",
            k_lv[slot]);
    }
}

/* [Set] Version=: the set's version as written, its printable ASCII only (a line of the journal), cut to its room. */
static void version_line(const char *val) {
    size_t n = 0;
    for (; *val && n + 1 < sizeof(g_set.version); val++)
        if (*val >= 0x20 && *val < 0x7f) g_set.version[n++] = *val;
    g_set.version[n] = 0;
}

/* [Set] Screen=<middle x,y,z>,<normal x,y,z>,<width>,<length>[,<bulge>] (the GT set's windscreen man, crew_jobs.c). */
static void screen_line(const char *val) {
    float *s = g_set.screen;
    int n;
    memset(s, 0, sizeof(g_set.screen));
    n = sscanf(val, "%f , %f , %f , %f , %f , %f , %f , %f , %f", &s[0], &s[1], &s[2], &s[3], &s[4], &s[5], &s[6],
               &s[7], &s[8]);
    g_set.has_screen = n >= 8 && s[6] > 0 && s[7] > 0;
}

/* A role's Kind: Wheel, Fuel, Gun, Carrier, and the GT set's Screen, Jack, Body, Corner; anything else the lollipop
   man. */
static int role_kind_of(const char *v) {
    static const char *const k_kinds[] = {"Wheel",  "Lollipop", "Fuel", "Gun",   "Carrier",
                                          "Screen", "Jack",     "Body", "Corner"};
    int k;
    for (k = 0; k < (int)(sizeof(k_kinds) / sizeof(k_kinds[0])); k++) {
        if (strcasecmp(v, k_kinds[k]) == 0) return k;
    }
    return K_LOLLIPOP;
}

/* The GT set's jobs' keys of a role (crew_internal.h Role: Piece, Job, Lead, the moments); 0 when the key is not
   one. */
/* JackCross=: the air-jack man's steps whose places cross a man's ways (Go, Steady, Plug, Unplug, Back, comma
   separated) as bits 0 to 4 (crew_jobs.c JackWalks). */
static int jack_cross_bits(const char *val) {
    static const char *const names[] = {"Go", "Steady", "Plug", "Unplug", "Back"};
    int bits = 0, k;
    while (*val) {
        size_t n = strcspn(val, ",");
        for (k = 0; k < 5; k++) {
            if (strlen(names[k]) == n && strncasecmp(val, names[k], n) == 0) bits |= 1 << k;
        }
        val += n + (val[n] == ',');
        while (*val == ' ') val++;
    }
    return bits;
}

/* Ahead=Step:from:to,...: the spans of his steps when he is at the front of the stall (Role.ahead). */
static void ahead_key(Role *ro, const char *val) {
    while (*val) {
        size_t n = strcspn(val, ",");
        char item[64], *colon;
        float a, b;
        int s;
        /* (the item alone: str_copy stops at its size) */
        str_copy(item, n + 1 < sizeof(item) ? n + 1 : sizeof(item), val);
        colon = strchr(item, ':');
        if (colon && sscanf(colon + 1, "%f:%f", &a, &b) == 2) {
            *colon = 0;
            for (s = 0; s < S_STEPS; s++) {
                if (strcasecmp(item, k_step[s]) != 0) continue;
                ro->ahead[s][0] = a;
                ro->ahead[s][1] = b;
                ro->has_ahead = 1;
            }
        }
        val += n + (val[n] == ',');
        while (*val == ' ') val++;
    }
}

static int job_key(Role *ro, const char *key, const char *val) {
    static const struct {
        const char *key;
        size_t at;
    } k_moments[] = {
        {"PlugAt", offsetof(Role, plug_at)},       {"OffAt", offsetof(Role, off_at)},
        {"GrabAt", offsetof(Role, grab_at)},       {"ClearAt", offsetof(Role, clear_at)},
        {"LaidAt", offsetof(Role, laid_at)},       {"ScrewedAt", offsetof(Role, screwed_at)},
        {"PickAt", offsetof(Role, pick_at)},       {"LiftAt", offsetof(Role, lift_at)},
        {"FitAt", offsetof(Role, fit_at)},         {"CloseAfter", offsetof(Role, close_after)},
        {"ReachAt", offsetof(Role, reach_at)},     {"LeaveAt", offsetof(Role, leave_at)},
        {"WaitAt", offsetof(Role, wait_at)},       {"OutAfter", offsetof(Role, out_after)},
        {"FreeAt", offsetof(Role, free_at[0])},    {"FreeAt2", offsetof(Role, free_at[1])},
        {"DoneAt", offsetof(Role, done_at[0])},    {"DoneAt2", offsetof(Role, done_at[1])},
        {"OnAt", offsetof(Role, on_at[0])},        {"OnAt2", offsetof(Role, on_at[1])},
    };
    int k;
    for (k = 0; k < (int)(sizeof(k_moments) / sizeof(k_moments[0])); k++) {
        if (strcasecmp(key, k_moments[k].key) != 0) continue;
        *(float *)((char *)ro + k_moments[k].at) = (float)atof(val);
        return 1;
    }
    if (strcasecmp(key, "Piece") == 0) ro->piece_end = strcasecmp(val, "Rear") == 0;
    else if (strcasecmp(key, "Job") == 0) ro->job = strcasecmp(val, "New") == 0;
    else if (strcasecmp(key, "Lead") == 0) ro->lead = atoi(val) != 0;
    else if (strcasecmp(key, "AfterOld") == 0) ro->after_old = atoi(val) != 0;
    else if (strcasecmp(key, "Clear") == 0) ro->clear = atoi(val) != 0;
    else if (strcasecmp(key, "HomeEarly") == 0) ro->home_early = atoi(val) != 0;
    else if (strcasecmp(key, "OutAtTurn") == 0) ro->out_turn = atoi(val) != 0;
    else if (strcasecmp(key, "RepairOutAtTurn") == 0) ro->repair_out_turn = atoi(val) != 0;
    else if (strcasecmp(key, "JackCross") == 0) ro->jack_cross = jack_cross_bits(val);
    else if (strcasecmp(key, "Ahead") == 0) ahead_key(ro, val);
    else if (strcasecmp(key, "TurnAheadMax") == 0) sscanf(val, "%f,%f", &ro->turn_ahead[0], &ro->turn_ahead[1]);
    else if (strcasecmp(key, "TurnAbout") == 0)
        ro->has_turn_about = sscanf(val, "%f,%f", &ro->turn_about[0], &ro->turn_about[1]) == 2;
    else if (strcasecmp(key, "GuideLead") == 0) ro->guide_lead = (float)atof(val);
    else if (strcasecmp(key, "PieceNode") == 0) str_copy(ro->piece_name, sizeof(ro->piece_name), val);
    else if (strcasecmp(key, "Glass") == 0)
        two_names(val, ro->glass_names[0], ro->glass_names[1], sizeof(ro->glass_names[0]));
    else return 0;
    return 1;
}

/* A role as its [Role] line begins: nothing named, no moment. */
static void role_init(Role *ro) {
    memset(ro, 0, sizeof(*ro));
    ro->wheel = ro->wheel2 = -1;
    ro->anchor = ro->anchor2 = A_NONE;
    ro->hips = -1;
    ro->wheel_node = ro->wheel_node2 = ro->partner = -1;
    ro->tool_node = ro->tool_tip = -1;
    ro->release_at = ro->unplug_at = -1.0f;
    ro->lance_node = -1;
    ro->nrope = 0;
    ro->piece_node = -1;
    memset(ro->glass, -1, sizeof(ro->glass));
    ro->plug_at = ro->off_at = ro->grab_at = ro->clear_at = ro->laid_at = -1.0f;
    ro->screwed_at = ro->pick_at = ro->lift_at = ro->fit_at = ro->close_after = ro->reach_at = ro->leave_at = -1.0f;
    ro->out_after = -1.0f;
    ro->wait_at = -1.0f;
    ro->free_at[0] = ro->free_at[1] = ro->done_at[0] = ro->done_at[1] = ro->on_at[0] = ro->on_at[1] = -1.0f;
    ro->turn_ahead[0] = INF;
    ro->turn_ahead[1] = 0.0f;
    for (int s = 0; s < S_STEPS; s++) ro->ahead[s][0] = ro->ahead[s][1] = -1.0f;
}

/* A fuel man's trolley keys (Trolley=, TrolleyLow=, TrolleyAt=, TrolleyYaw=: crewtrolley.h). */
static void trolley_key(CrewTrolleyDef *t, const char *what, const char *val) {
    if (!what[0]) str_copy(t->pack, sizeof(t->pack), val);
    else if (strcasecmp(what, "Low") == 0) str_copy(t->pack_low, sizeof(t->pack_low), val);
    else if (strcasecmp(what, "At") == 0) read_vec3(val, t->at);
    else if (strcasecmp(what, "Yaw") == 0) t->yaw = (float)atof(val);
}

static int read_ini(const char *path, int pass, char *model, size_t model_cap) {
    uint8_t *text = 0;
    size_t size = 0;
    char *p, *line, *next;
    int section = 0, low = port_on(PORT_PIT_CREW_LOW_MODEL);
    Role *ro = 0;
    char model_hi[96] = "", model_lo[96] = "";
    if (!read_file(path, &text, &size) || !text) return 0;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    for (p = (char *)text; p && *p; p = next) {
        char *eq, *key, *val;
        next = strchr(p, '\n');
        if (next) *next++ = 0;
        line = str_trim(p);
        if (!line[0] || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            section = strncasecmp(line, "[Set]", 5) == 0 ? 1 : strncasecmp(line, "[Role]", 6) == 0 ? 2 : 0;
            if (section == 2 && pass == 1) {
                ro = g_set.nroles < ROLES_MAX ? &g_set.role[g_set.nroles++] : 0;
                if (ro) role_init(ro);
            }
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        key = str_trim(line);
        val = str_trim(eq + 1);
        if (section == 1) {
            if (strcasecmp(key, "Name") == 0) str_copy(g_set.name, sizeof(g_set.name), val);
            else if (strcasecmp(key, "Version") == 0) version_line(val);
            else if (strcasecmp(key, "Model") == 0) str_copy(model_hi, sizeof(model_hi), val);
            else if (strcasecmp(key, "ModelLow") == 0) str_copy(model_lo, sizeof(model_lo), val);
            else if (strcasecmp(key, "Garage") == 0) g_set.garage_right = strcasecmp(val, "Left") != 0;
            else if (strncasecmp(key, "Hub", 3) == 0 && wheel_of(key + 3) >= 0) read_vec3(val, g_set.hub[wheel_of(key + 3)]);
            else if (strcasecmp(key, "Filler") == 0) g_set.has_filler = read_vec3(val, g_set.filler);
            else if (strcasecmp(key, "Kind") == 0) g_set.kind = kind_of(val);
            else if (strcasecmp(key, "TyresAfterFuel") == 0) g_set.tyres_after_fuel = atoi(val) != 0;
            else if (strcasecmp(key, "Complete") == 0 && pass == 0) crew_complete_line(val);
            else if (strcasecmp(key, "LentPlace") == 0 && pass == 0) crew_lent_place_line(val);
            else if (strcasecmp(key, "RepairPlace") == 0 && pass == 0) crew_repair_place_line(val);
            else if (strcasecmp(key, "Pace") == 0) g_set.pace = (float)atof(val);
            else if (strcasecmp(key, "StopLength") == 0) g_set.stop_gestures = strcasecmp(val, "Gestures") == 0;
            else if (strcasecmp(key, "Screen") == 0) screen_line(val);
            else if (strcasecmp(key, "Back") == 0) g_set.has_back = sscanf(val, "%f", &g_set.back) == 1;
            else if (strcasecmp(key, "FrontRoom") == 0) g_set.front_room = (float)atof(val);
            else if (strcasecmp(key, "Jack") == 0) g_set.has_jack = read_vec3(val, g_set.jack);
            else if (strcasecmp(key, "PieceFront") == 0) g_set.has_piece[0] = read_vec3(val, g_set.piece_c[0]);
            else if (strcasecmp(key, "PieceRear") == 0) g_set.has_piece[1] = read_vec3(val, g_set.piece_c[1]);
            else if (strcasecmp(key, "DentsFront") == 0) g_set.has_dents[0] = read_vec3(val, g_set.dents_c[0]);
            else if (strcasecmp(key, "DentsRear") == 0) g_set.has_dents[1] = read_vec3(val, g_set.dents_c[1]);
            else if (strcasecmp(key, "FistL") == 0) g_set.has_fist |= read_vec3(val, g_set.fist[0]);
            else if (strcasecmp(key, "FistR") == 0) g_set.has_fist |= read_vec3(val, g_set.fist[1]) << 1;
            else if (strcasecmp(key, "Tyre") == 0) g_set.has_tyre = sscanf(val, "%f , %f", &g_set.tyre[0], &g_set.tyre[1]) == 2 && g_set.tyre[0] > 0;
            else if (strcasecmp(key, "ArmL") == 0 || strcasecmp(key, "ArmR") == 0) {
                three_names(val, g_set.arm_names[toupper((unsigned char)key[3]) == 'R']);
                if (pass == 0) extra_names(val);
            } else if (strcasecmp(key, "LegL") == 0 || strcasecmp(key, "LegR") == 0) {
                three_names(val, g_set.leg_names[toupper((unsigned char)key[3]) == 'R']);
                if (pass == 0) extra_names(val);
            } else if (strcasecmp(key, "Spine") == 0) {
                str_copy(g_set.spine_name, sizeof(g_set.spine_name), val);
                if (pass == 0) extra_names(val);
            } else if (strcasecmp(key, "Hips") == 0) {
                str_copy(g_set.hips_name, sizeof(g_set.hips_name), val);
                if (pass == 0) extra_names(val);
            } else if (strcasecmp(key, "Life") == 0) {
                life_names(val);
                if (pass == 0) extra_names(val);
            } else if (strcasecmp(key, "Livery") == 0 && pass == 1) {
                livery_line(val);
            } else if ((strcasecmp(key, "TeamSuit") == 0 || strcasecmp(key, "TeamHelmet") == 0) && pass == 0) {
                g_set.team_named = 1;
                team_line(val, strcasecmp(key, "TeamSuit") == 0 ? TEAM_SUIT : TEAM_HELMET);
            } else if (strcasecmp(key, "TeamTool") == 0 && pass == 0) {
                team_line(val, TEAM_TOOL);
            }
        } else if (section == 2 && pass == 0) {
            if (strcasecmp(key, "WheelNode") == 0 || strcasecmp(key, "WheelNode2") == 0 || strcasecmp(key, "Tool") == 0 ||
                strcasecmp(key, "Hose") == 0 || strcasecmp(key, "PieceNode") == 0 || strcasecmp(key, "Glass") == 0)
                extra_names(val);
        } else if (section == 2 && pass == 1 && ro) {
            int s;
            if (strcasecmp(key, "Name") == 0) str_copy(ro->name, sizeof(ro->name), val);
            else if (strcasecmp(key, "Kind") == 0) ro->kind = role_kind_of(val);
            else if (job_key(ro, key, val)) {
                /* the GT set's jobs' keys */
            }
            else if (strcasecmp(key, "Wheel") == 0) {
                char w2[16];
                const char *c = strchr(val, ',');
                ro->wheel = wheel_of(val);
                if (c) {
                    size_t n = (size_t)(c - val);
                    str_copy(w2, sizeof(w2), str_trim((char *)c + 1));
                    ro->wheel2 = wheel_of(w2);
                    if (n < sizeof(w2)) {
                        memcpy(w2, val, n);
                        w2[n] = 0;
                        ro->wheel = wheel_of(str_trim(w2));
                    }
                }
            } else if (strcasecmp(key, "Anchor") == 0) ro->anchor = anchor_of(val);
            else if (strcasecmp(key, "Anchor2") == 0) ro->anchor2 = anchor_of(val);
            else if (strcasecmp(key, "Partner") == 0) str_copy(ro->partner_name, sizeof(ro->partner_name), val);
            else if (strcasecmp(key, "HoldL") == 0 || strcasecmp(key, "HoldR") == 0)
                hold_line(ro, toupper((unsigned char)key[4]) == 'R', val);
            else if (strcasecmp(key, "Carry") == 0) carry_read(ro, key, val, 0);
            else if (strcasecmp(key, "Appear") == 0) carry_read(ro, key, val, 1);
            else if (strcasecmp(key, "Unused") == 0) carry_read(ro, key, val, 2);
            else if (strcasecmp(key, "Lite") == 0) ro->lite = atoi(val) != 0;
            else if (strcasecmp(key, "StopGo") == 0) ro->stopgo = atoi(val) != 0;
            else if (strcasecmp(key, "Meshes") == 0) str_copy(ro->meshes, sizeof(ro->meshes), val);
            else if (strcasecmp(key, "Props") == 0) str_copy(ro->props, sizeof(ro->props), val);
            else if (strcasecmp(key, "PropsSteps") == 0) ro->prop_steps = steps_of(val);
            else if (strcasecmp(key, "WheelNode") == 0) str_copy(ro->wheel_name, sizeof(ro->wheel_name), val);
            else if (strcasecmp(key, "WheelNode2") == 0) str_copy(ro->wheel2_name, sizeof(ro->wheel2_name), val);
            else if (strcasecmp(key, "ReleaseAt") == 0) ro->release_at = (float)atof(val);
            else if (strcasecmp(key, "UnplugAt") == 0) ro->unplug_at = (float)atof(val);
            else if (strcasecmp(key, "Tool") == 0 || strcasecmp(key, "Hose") == 0) {
                two_names(val, ro->tool_names[0], ro->tool_names[1], sizeof(ro->tool_names[0]));
                ro->nhose = strcasecmp(key, "Hose") == 0 ? -1 : 0; /* resolved into the chain at the load */
            }
            else if (strcasecmp(key, "Lance") == 0) str_copy(ro->lance_name, sizeof(ro->lance_name), val);
            else if (strcasecmp(key, "Rope") == 0) {
                two_names(val, ro->rope_names[0], ro->rope_names[1], sizeof(ro->rope_names[0]));
                ro->nrope = -1; /* resolved into the chain at the load */
            }
            else if (strncasecmp(key, "Trolley", 7) == 0) trolley_key(&ro->trolley, key + 7, val);
            else if (strchr(val, '@')) {
                /* Dismount=clip@t, Mount=clip@t: the carried wheel's keys before Carry (older sets), skipped */
            } else {
                for (s = 0; s < S_STEPS; s++) {
                    if (strcasecmp(key, k_step[s]) == 0) role_step(ro, s, val);
                }
            }
        }
    }
    free(text);
    if (pass == 0) str_copy(model, model_cap, low && model_lo[0] ? model_lo : model_hi);
    return 1;
}

/* ---- the model (glTF 2.0 binary, cgltf) ---- */

int node_index(const cgltf_data *d, const cgltf_node *n) {
    return n ? (int)(n - d->nodes) : -1;
}

/* Whether a sampler's keys are dt apart from time 0 (the last one maybe nearer: a clip whose length is not a whole
   number of its keys' steps), its dt; the port then keeps no times. */
static int keys_uniform(const cgltf_accessor *in, float *dt) {
    cgltf_size n = in->count, k;
    float t0 = 0, t1 = 0, t;
    cgltf_accessor_read_float(in, 0, &t0, 1);
    if (n > 1) cgltf_accessor_read_float(in, 1, &t1, 1);
    *dt = n > 1 ? t1 - t0 : 0.0f;
    if (t0 != 0.0f || !(*dt > 0.0f)) return 0;
    for (k = 2; k + 1 < n; k++) {
        cgltf_accessor_read_float(in, k, &t, 1);
        if (fabsf(t - (float)k * *dt) > 1e-4f) return 0;
    }
    if (n < 3) return 1;
    cgltf_accessor_read_float(in, n - 1, &t, 1);
    return t > (float)(n - 2) * *dt + 1e-4f && t < (float)(n - 1) * *dt + 1e-4f;
}

/* A channel the set keeps (a rotation or translation of a node of its skeleton, with keys): its numbers per key
   (comps), else 0. */
static int channel_comps(const cgltf_data *d, const int used[NODES_MAX], const cgltf_animation_channel *ch) {
    const cgltf_animation_sampler *s = ch->sampler;
    int nd = node_index(d, ch->target_node);
    if (nd < 0 || !used[nd] || !s || !s->input->count || s->output->count < s->input->count) return 0;
    if (ch->target_path == cgltf_animation_path_type_rotation) return 4;
    return ch->target_path == cgltf_animation_path_type_translation ? 3 : 0;
}

/* A rotation the model gives in 16 bits (crew_low.glb's): kept so, at half the floats' room. */
static int keys_short(const cgltf_accessor *out, int comps) {
    return comps == 4 && out->component_type == cgltf_component_type_r_16 && out->normalized;
}

/* The keys' times of a clip's earlier sampler with the same times (the model's one accessor), else 0. */
static const float *times_shared(const cgltf_accessor *const *inputs, int first, int now, const cgltf_accessor *in) {
    int k;
    for (k = first; k < now; k++) {
        if (inputs[k] == in && g_set.samp[k].times) return g_set.samp[k].times;
    }
    return 0;
}

/* A sampler of the model copied into the set's own arrays, its keys taken from the set's blocks at *next and *nextq
   (the model's file is let go after the load); times: the keys' times another sampler of the clip already holds. */
static int sampler_add(const cgltf_animation_sampler *s, int comps, float **next, int16_t **nextq, const float *times) {
    Sampler *o = &g_set.samp[g_set.nsamp];
    cgltf_size n = s->input->count, k;
    memset(o, 0, sizeof(*o));
    o->n = (int)n;
    o->comps = comps;
    if (keys_short(s->output, comps)) {
        o->q = *nextq;
        *nextq += n * 4;
        for (k = 0; k < n; k++) {
            float v[4];
            int c;
            cgltf_accessor_read_float(s->output, k, v, 4);
            for (c = 0; c < 4; c++) o->q[k * 4 + (cgltf_size)c] = (int16_t)lrintf(v[c] * 32767.0f);
        }
    } else {
        o->vals = *next;
        *next += n * (size_t)comps;
        for (k = 0; k < n; k++) cgltf_accessor_read_float(s->output, k, o->vals + k * (size_t)comps, (cgltf_size)comps);
    }
    cgltf_accessor_read_float(s->input, n - 1, &o->last, 1);
    if (!keys_uniform(s->input, &o->dt)) {
        float *mine;
        o->dt = 0;
        o->times = times;
        if (times) return g_set.nsamp++;
        mine = *next;
        *next += n;
        for (k = 0; k < n; k++) cgltf_accessor_read_float(s->input, k, &mine[k], 1);
        o->times = mine;
    }
    return g_set.nsamp++;
}

/* Key k of a sampler as floats. */
static void key_at(const Sampler *s, int k, float *out) {
    int c;
    if (!s->q) {
        memcpy(out, s->vals + (size_t)k * (size_t)s->comps, (size_t)s->comps * sizeof(float));
        return;
    }
    for (c = 0; c < 4; c++) out[c] = (float)s->q[(size_t)k * 4 + (size_t)c] * (1.0f / 32767.0f);
}

/* The value of a sampler at time u (linear; a rotation normalized, the shorter way). */
void sample(const Sampler *s, float u, float *out) {
    int k, c, n = s->n;
    float a = 0, v0[4], v1[4];
    if (n == 1 || u <= 0) {
        key_at(s, 0, out);
        return;
    }
    if (s->dt > 0) {
        float t0;
        if (u >= s->last) {
            key_at(s, n - 1, out);
            return;
        }
        k = (int)(u / s->dt);
        if (k > n - 2) k = n - 2;
        t0 = (float)k * s->dt;
        /* (the last step maybe shorter than dt) */
        a = (u - t0) / ((k == n - 2 ? s->last : t0 + s->dt) - t0);
    } else {
        int lo = 0, hi = n - 1;
        if (u >= s->times[n - 1]) {
            key_at(s, n - 1, out);
            return;
        }
        while (hi - lo > 1) {
            int mid = (lo + hi) / 2;
            if (s->times[mid] <= u) lo = mid;
            else hi = mid;
        }
        k = lo;
        a = (u - s->times[k]) / (s->times[k + 1] - s->times[k] > 1e-9f ? s->times[k + 1] - s->times[k] : 1e-9f);
    }
    key_at(s, k, v0);
    key_at(s, k + 1, v1);
    if (s->comps == 4) {
        float d = v0[0] * v1[0] + v0[1] * v1[1] + v0[2] * v1[2] + v0[3] * v1[3], sg = d < 0 ? -1.0f : 1.0f, l;
        for (c = 0; c < 4; c++) out[c] = v0[c] + (sg * v1[c] - v0[c]) * a;
        l = sqrtf(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
        if (l > 1e-9f) {
            for (c = 0; c < 4; c++) out[c] /= l;
        }
    } else {
        for (c = 0; c < s->comps; c++) out[c] = v0[c] + (v1[c] - v0[c]) * a;
    }
}

/* A number of a glTF object's extras by its name, else def. */
float extras_number(const cgltf_extras *e, const char *name, float def) {
    char key[48];
    const char *p;
    if (!e || !e->data) return def;
    snprintf(key, sizeof(key), "\"%s\"", name);
    p = strstr(e->data, key);
    if (!p) return def;
    p = strchr(p, ':');
    return p ? (float)atof(p + 1) : def;
}

/* "duration": the clip's own length in its extras, else its last key. */
static float extras_duration(const cgltf_extras *e) {
    return extras_number(e, "duration", 0.0f);
}

/* A mesh named in a role's list (its node's name or the mesh's own). */
static int listed(const char *list, const char *name) {
    const char *p = list;
    size_t n = name ? strlen(name) : 0;
    if (!n) return 0;
    while (p && *p) {
        const char *q = strchr(p, ',');
        size_t m = q ? (size_t)(q - p) : strlen(p);
        while (m && (*p == ' ')) {
            p++;
            m--;
        }
        while (m && p[m - 1] == ' ') m--;
        if (m == n && strncasecmp(p, name, n) == 0) return 1;
        p = q ? q + 1 : 0;
    }
    return 0;
}

/* The material of the crew: the game's own families, so that the men are lit as the scene (spec_shaders: DX7 L0DiffuseT0,
   DX9 L2SpecularT0 at the level Config.ini's ShaderLevel keeps; a name the game does not make falls to the level below,
   the game's rule), one stage: the set's map. White ambient and diffuse, a faint specular. */
void material_make(Mat *m, const char *name, const char *map) {
    static const char *const k_shader[3] = {"L0DiffuseT0", "L1DiffuseT0", "L2SpecularT0"};
    GmtMaterial *g = calloc(1, sizeof(GmtMaterial));
    int l, k;
    if (!g) return;
    snprintf(g->name, sizeof(g->name), "PITCREW_%s", name);
    str_copy(g->texture, sizeof(g->texture), map);
    g->frame = -1;
    g->frames = 1;
    for (k = 0; k < 4; k++) {
        g->ambient[k] = 1.0f;
        g->diffuse[k] = 1.0f;
        g->specular[k] = k < 3 ? 0.12f : 1.0f;
        g->emissive[k] = 0.0f;
    }
    g->power = 16.0f;
    g->stage_count = 3;
    for (l = 0; l < 3; l++) {
        g->levels[l].first = l;
        g->levels[l].count = 1;
        str_copy(g->levels[l].shader, sizeof(g->levels[l].shader), k_shader[l]);
        str_copy(g->stages[l].texture, sizeof(g->stages[l].texture), map);
        g->stages[l].type = 1;
        g->stages[l].index = 0;
        g->stages[l].factor = 1.0f;
        g->stages[l].w140 = 1.0f;
        g->stages[l].mip_levels = -1;
        g->stages[l].rest_frame = -1;
        g->stages[l].frames = 1;
    }
    g->level = shader_level_pick(g);
    g->base = g->levels[g->level].first;
    shader_resolve(g, SHADER_MODEL, &m->r);
    free(g);
}

/* The image a material's texture shows, in the .glb's own binary chunk: its MSFT_texture_dds source when it has one (a
   DDS), else its own source (glTF's formats: PNG, the exporters' default, or JPEG); 0 without one. *name: the name it is
   made under, its format's ("pitcrew.dds", "pitcrew.png", "pitcrew.jpg"; anything else "pitcrew.jpg", refused by its
   reader). */
const cgltf_image *image_bytes(const cgltf_data *d, const cgltf_texture *t, const uint8_t **bytes, size_t *size, const char **name) {
    const cgltf_image *im = t ? t->image : 0;
    cgltf_size e;
    if (!t) return 0;
    for (e = 0; e < t->extensions_count; e++) {
        /* MSFT_texture_dds: {"source": n} */
        if (t->extensions[e].name && strcmp(t->extensions[e].name, "MSFT_texture_dds") == 0 && t->extensions[e].data) {
            const char *p = strstr(t->extensions[e].data, "\"source\"");
            if (p && (p = strchr(p, ':'))) {
                long s = strtol(p + 1, 0, 10);
                if (s >= 0 && (cgltf_size)s < d->images_count) im = &d->images[s];
            }
        }
    }
    if (!im || !im->buffer_view || !im->buffer_view->buffer->data) return 0;
    *bytes = (const uint8_t *)im->buffer_view->buffer->data + im->buffer_view->offset;
    *size = im->buffer_view->size;
    *name = *size >= 4 && memcmp(*bytes, "DDS ", 4) == 0 ? "pitcrew.dds" : png_is(*bytes, *size) ? "pitcrew.png" : "pitcrew.jpg";
    return im;
}

/* The material's map: an image of the model (image_bytes), made by the drawing's own texture path (repeated, its levels:
   a DDS its stored ones, a JPEG or a PNG its levels made from the picture). A PNG is decoded here (png.c: the game reads
   none, so the drawing's picture files do not know it) and made as the drawing makes a decoded picture (gfx_tex_rgba,
   as tex_file does for a JPEG). Port tool: the time of the maps (g_maps_us, the set's journal line). */
static uint64_t g_maps_us;

unsigned image_make(const cgltf_data *d, const cgltf_texture *t) {
    const uint8_t *bytes;
    size_t size;
    const char *name;
    const cgltf_image *im = image_bytes(d, t, &bytes, &size, &name);
    uint64_t t0 = prof_now();
    GlTex tex;
    if (!im) return 0;
    tex.tex = 0;
    glview_upload_name(name);
    if (png_is(bytes, size)) {
        Image pic;
        if (png_decode(bytes, size, &pic)) {
            tex = gfx_tex_rgba(pic.rgba, pic.width, pic.height, 1);
            image_free(&pic);
        } else {
            crew_say("pitcrew: set %s: a PNG image cannot be read (%s): left white", g_set.name, im->name ? im->name : "?");
        }
    } else if ((size >= 4 && memcmp(bytes, "DDS ", 4) == 0) || (size >= 2 && bytes[0] == 0xFF && bytes[1] == 0xD8)) {
        tex = gfx_tex_file(name, bytes, size, 1, 2, 0, 1, 0); /* a map of the crew set, never colour-keyed */
    } else {
        crew_say("pitcrew: set %s: an image is neither DDS, PNG nor JPEG (%s): left white", g_set.name, im->mime_type ? im->mime_type : "?");
    }
    glview_upload_name(0);
    g_maps_us += prof_now() - t0;
    return tex.tex;
}

static int pal_slot(Build *b, int node, const float ibm[16], int add) {
    int i;
    for (i = 0; i < b->nb; i++) {
        if (b->node[i] == node && memcmp(b->ibm[i], ibm, 16 * sizeof(float)) == 0) return i;
    }
    if (!add || b->nb >= GFX_SKIN_BONES) return -1;
    b->node[b->nb] = (int16_t)node;
    memcpy(b->ibm[b->nb], ibm, 16 * sizeof(float));
    return b->nb++;
}

void chunk_finish(Build *b, int role) {
    Chunk *c;
    Role *ro = &g_set.role[role];
    const RMat *r;
    int i, stride0;
    uint8_t *data;
    GmtPrim prim;
    if (!b->icount) return;
    g_set.chunks = xrealloc(g_set.chunks, (size_t)(g_set.nchunks + 1) * sizeof(Chunk));
    c = &g_set.chunks[g_set.nchunks++];
    memset(c, 0, sizeof(*c));
    ro->nchunk++;
    c->mat = b->mat;
    c->nb = b->nb;
    memcpy(c->node, b->node, sizeof(c->node));
    memcpy(c->ibm, b->ibm, sizeof(c->ibm));
    c->vcount = b->vcount;
    c->icount = b->icount;
    r = &g_set.mats[b->mat].r;
    stride0 = rvert_stride(r);
    /* the material's layout, written as for the game's meshes */
    memset(&prim, 0, sizeof(prim));
    prim.verts = b->v;
    prim.vcount = b->vcount;
    {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, rr = 0;
        int k;
        for (i = 0; i < b->vcount; i++) {
            for (k = 0; k < 3; k++) {
                if (b->v[i * 8 + k] < lo[k]) lo[k] = b->v[i * 8 + k];
                if (b->v[i * 8 + k] > hi[k]) hi[k] = b->v[i * 8 + k];
            }
        }
        for (k = 0; k < 3; k++) c->sphere[k] = 0.5f * (lo[k] + hi[k]);
        for (i = 0; i < b->vcount; i++) {
            float dx = b->v[i * 8] - c->sphere[0], dy = b->v[i * 8 + 1] - c->sphere[1], dz = b->v[i * 8 + 2] - c->sphere[2];
            float d = dx * dx + dy * dy + dz * dz;
            if (d > rr) rr = d;
        }
        c->sphere[3] = sqrtf(rr);
    }
    if (!g_set.cpu) {
        /* the vertices as the scene's are (rvert_write), each followed by its 4 joints and 4 weights (8 bytes) */
        uint8_t *plain = xmalloc((size_t)b->vcount * (size_t)stride0);
        c->stride = stride0 + 8;
        data = xmalloc((size_t)b->vcount * (size_t)c->stride);
        rvert_write(&prim, r, 0, plain);
        for (i = 0; i < b->vcount; i++) {
            memcpy(data + (size_t)i * (size_t)c->stride, plain + (size_t)i * (size_t)stride0, (size_t)stride0);
            memcpy(data + (size_t)i * (size_t)c->stride + stride0, b->jw + (size_t)i * 8, 8);
        }
        free(plain);
        c->vbo = gfx_buf_new();
        if (!gfx_buf_data(c->vbo, GFX_VERTICES, (size_t)b->vcount * (size_t)c->stride, data, 0, "pit crew")) gfx_buf_free(&c->vbo);
        free(data);
        free(b->v);
        free(b->jw);
    } else {
        /* the processor's path keeps the bind vertices; each instance's vertices go to a buffer of its own */
        c->stride = stride0;
        c->bind = b->v;
        c->jw = b->jw;
        c->scratch = xmalloc((size_t)b->vcount * 8 * sizeof(float));
        c->out = xmalloc((size_t)b->vcount * (size_t)stride0);
    }
    c->ibo = gfx_buf_new();
    if (!gfx_buf_data(c->ibo, GFX_INDICES, (size_t)b->icount * sizeof(uint16_t), b->idx, 0, "pit crew")) gfx_buf_free(&c->ibo);
    free(b->idx);
    memset(b, 0, sizeof(*b));
}

/* A triangle list of a skinned primitive into the role's chunks; its model's materials are the set's from mat_base on
   (0: the set's own model; the fuel trolley's after them). */
void role_primitive(const cgltf_data *d, const cgltf_node *nd, const cgltf_primitive *pr, int role, Build *b, int mat_base) {
    const cgltf_accessor *pos = 0, *nrm = 0, *uv = 0, *jnt = 0, *wgt = 0;
    const cgltf_skin *sk = nd->skin;
    cgltf_size a, nv, ni, t;
    int mat = mat_base + (pr->material ? (int)(pr->material - d->materials) : 0), *map = 0;
    float (*ibm)[16];
    for (a = 0; a < pr->attributes_count; a++) {
        const cgltf_attribute *at = &pr->attributes[a];
        if (at->type == cgltf_attribute_type_position) pos = at->data;
        else if (at->type == cgltf_attribute_type_normal) nrm = at->data;
        else if (at->type == cgltf_attribute_type_texcoord && at->index == 0) uv = at->data;
        else if (at->type == cgltf_attribute_type_joints && at->index == 0) jnt = at->data;
        else if (at->type == cgltf_attribute_type_weights && at->index == 0) wgt = at->data;
    }
    if (pr->type != cgltf_primitive_type_triangles || !pos || !nrm || !jnt || !wgt || !sk || mat < 0 || mat >= g_set.nmats) {
        crew_say("pitcrew: set %s: mesh %s: a primitive is not a skinned triangle list with normals: left out", g_set.name, nd->name ? nd->name : "?");
        return;
    }
    nv = pos->count;
    ni = pr->indices ? pr->indices->count : nv;
    ibm = xmalloc(sk->joints_count * sizeof(*ibm));
    for (a = 0; a < sk->joints_count; a++) {
        static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (sk->inverse_bind_matrices) cgltf_accessor_read_float(sk->inverse_bind_matrices, a, ibm[a], 16);
        else memcpy(ibm[a], id, sizeof(id));
    }
    if (b->icount && b->mat != mat) chunk_finish(b, role);
    map = xmalloc(nv * sizeof(int));
    for (a = 0; a < nv; a++) map[a] = -1;
    for (t = 0; t + 2 < ni; t += 3) {
        cgltf_size vi[3];
        int k, need = 0, slots[3][4];
        float w[3][4];
        cgltf_uint j[3][4];
        for (k = 0; k < 3; k++) {
            int c;
            vi[k] = pr->indices ? cgltf_accessor_read_index(pr->indices, t + (cgltf_size)k) : t + (cgltf_size)k;
            if (vi[k] >= nv) vi[k] = 0;
            cgltf_accessor_read_uint(jnt, vi[k], j[k], 4);
            cgltf_accessor_read_float(wgt, vi[k], w[k], 4);
            for (c = 0; c < 4; c++) {
                if (j[k][c] >= sk->joints_count) w[k][c] = 0;
            }
        }
        /* the triangle's bones must all fit in the chunk's palette */
        for (k = 0; k < 3 * 4; k++) {
            int v = k / 4, c = k % 4;
            if (w[v][c] <= 0) continue;
            if (pal_slot(b, node_index(d, sk->joints[j[v][c]]), ibm[j[v][c]], 0) < 0) need++;
        }
        if (b->icount && (b->nb + need > GFX_SKIN_BONES || b->vcount + 3 > 65535)) {
            chunk_finish(b, role);
            for (a = 0; a < nv; a++) map[a] = -1;
        }
        if (!b->icount) b->mat = mat;
        for (k = 0; k < 3; k++) {
            int c;
            for (c = 0; c < 4; c++) slots[k][c] = w[k][c] > 0 ? pal_slot(b, node_index(d, sk->joints[j[k][c]]), ibm[j[k][c]], 1) : 0;
            if (map[vi[k]] < 0) {
                float *o, s = 0;
                uint8_t *q;
                int wb[4], tot = 0, big = 0;
                if (b->vcount == b->vcap) {
                    b->vcap = b->vcap ? b->vcap * 2 : 1024;
                    b->v = xrealloc(b->v, (size_t)b->vcap * 8 * sizeof(float));
                    b->jw = xrealloc(b->jw, (size_t)b->vcap * 8);
                }
                o = b->v + (size_t)b->vcount * 8;
                cgltf_accessor_read_float(pos, vi[k], o, 3);
                cgltf_accessor_read_float(nrm, vi[k], o + 3, 3);
                o[6] = o[7] = 0;
                if (uv) cgltf_accessor_read_float(uv, vi[k], o + 6, 2);
                q = b->jw + (size_t)b->vcount * 8;
                for (c = 0; c < 4; c++) s += w[k][c] > 0 ? w[k][c] : 0;
                for (c = 0; c < 4; c++) {
                    float x = s > 0 && w[k][c] > 0 ? w[k][c] / s : (s > 0 ? 0.0f : (c == 0 ? 1.0f : 0.0f));
                    wb[c] = (int)(x * 255.0f + 0.5f);
                    tot += wb[c];
                    if (wb[c] > wb[big]) big = c;
                    q[c] = (uint8_t)(slots[k][c] < 0 ? 0 : slots[k][c]);
                }
                wb[big] += 255 - tot; /* the bytes sum to 255 */
                for (c = 0; c < 4; c++) q[4 + c] = (uint8_t)(wb[c] < 0 ? 0 : wb[c] > 255 ? 255 : wb[c]);
                map[vi[k]] = b->vcount++;
            }
        }
        if (b->icount + 3 > b->icap) {
            b->icap = b->icap ? b->icap * 2 : 3072;
            b->idx = xrealloc(b->idx, (size_t)b->icap * sizeof(uint16_t));
        }
        for (k = 0; k < 3; k++) b->idx[b->icount++] = (uint16_t)map[vi[k]];
    }
    free(map);
    free(ibm);
}

/* The current set's content given back (its GPU buffers and maps too), the set emptied. */
void free_set(void) {
    int i;
    team_free_set();
    for (i = 0; i < g_set.nclips; i++) {
        free(g_set.clips[i].rot);
        free(g_set.clips[i].tra);
    }
    free(g_set.clips);
    free(g_set.keys);
    free(g_set.qkeys);
    free(g_set.samp);
    for (i = 0; i < g_set.nchunks; i++) {
        Chunk *c = &g_set.chunks[i];
        gfx_buf_free(&c->vbo);
        gfx_buf_free(&c->ibo);
        free(c->bind);
        free(c->jw);
        free(c->scratch);
        free(c->out);
    }
    free(g_set.chunks);
    for (i = 0; i < g_set.nmats; i++) {
        if (g_set.mats[i].tex) glview_free_tex(g_set.mats[i].tex);
    }
    free(g_set.mats);
    if (g_set.blob) glview_free_tex(g_set.blob);
    for (i = 0; i < g_set.nroles; i++) {
        free(g_set.role[i].rig);
        hold_free(&g_set.role[i]);
    }
    free(g_set.tools);
    memset(&g_set, 0, sizeof(g_set));
}

/* An instance's own memory given back (its palettes, its processor's buffers, its trolley, its tools). */
static void inst_free(Inst *in) {
    int k, c;
    for (k = 0; k < ROLES_MAX; k++) {
        free(in->man[k].pal);
        rope_free(&in->man[k]);
        for (c = 0; c < MAN_CHUNKS; c++) gfx_buf_free(&in->man[k].dvbo[c]);
    }
    free(in->trolley);
    free(in->tool_now);
}

/* Every instance given back, and its mate (crew.c crew_set). */
static void free_insts(void) {
    int i;
    for (i = 0; i < g_ninst; i++) {
        Inst *in = g_inst[i];
        if (!in) continue;
        if (in->mate) {
            inst_free(in->mate);
            free(in->mate);
        }
        inst_free(in);
        free(in);
    }
    free(g_inst);
    inst_moved_free();
    g_inst = 0;
    g_ninst = 0;
}

static void free_sets(void) {
    int k;
    free_insts();
    for (k = 0; k < SETS_MAX; k++) {
        set_use(k);
        g_cur = &g_crew_sets[k];
        free_set();
    }
    g_nsets = 0;
    g_cur = &g_crew_sets[0];
}

void crew_unload(void) {
    team_free();
    free_sets();
}

int crew_active(void) {
    return g_nsets > 0 && g_crew_sets[0].loaded;
}

int crew_drawn_level(void) {
    int level = (int)port_value(PORT_ANIMATED_PIT_CREW);
    if (net_active() && net_crews_forced()) return 2;
    return level < 0 ? 0 : level > 2 ? 2 : level;
}

int crew_drawn(void) {
    return crew_active() && crew_drawn_level() >= 1;
}

const char *crew_set_name(int kind) {
    return crew_active() ? g_crew_sets[set_for(kind)].name : "";
}

unsigned crew_livery_slots(void) {
    unsigned mask = 0;
    int k;
    for (k = 0; crew_active() && k < g_nsets; k++) {
        if (g_crew_sets[k].loaded) mask |= g_crew_sets[k].lv_mask;
    }
    return mask;
}

/* A crew.ini's [Set] Kind (1 Open, 0 Closed, 2 Stock, -1 none): read before the set itself. */
static int ini_kind(const char *path) {
    uint8_t *text = 0;
    size_t size = 0;
    int kind = -1;
    char *p, *e;
    if (!read_file(path, &text, &size) || !text) return -1;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    e = strstr((char *)text, "[Role]");
    if (e) *e = 0;
    for (p = (char *)text; (p = strstr(p, "Kind")) != 0; p += 4) {
        char *q = p + 4;
        if (p > (char *)text && p[-1] != '\n' && p[-1] != ' ' && p[-1] != '\t') continue;
        while (*q == ' ' || *q == '\t') q++;
        if (*q != '=') continue;
        q++;
        while (*q == ' ' || *q == '\t') q++;
        kind = kind_of(q);
        break;
    }
    free(text);
    return kind;
}

/* The set's folder: ~Pit Crew Folder (rfvita_options.ini), else the machine's (plat_pit_crew_dir: the PC's rfpc.ini
   PitCrewDir, the Vita's ux0:data/rfvita/pitcrew); the set: ~Pit Crew Set, else, of the folders in it that hold a
   crew.ini, the first (by name) whose [Set] Kind is the car's (want: 1 open-wheeler, 0 closed, ~Pit Crew Car Kind), else
   the first. */
static int find_set(char *dir, size_t cap, char *name, size_t name_cap, int want_kind) {
    const char *root = settings_string("~Pit Crew Folder", plat_pit_crew_dir());
    const char *want = settings_string("~Pit Crew Set", "");
    char *names = 0, best[128] = "", match[128] = "", path[PATH_CAP], sub[PATH_CAP];
    int n, i;
    const char *p;
    if (!root || !root[0]) return 0;
    if (want && want[0]) {
        if (!find_ci(root, want, dir, cap)) return 0;
        str_copy(name, name_cap, want);
        return find_ci(dir, "crew.ini", path, sizeof(path));
    }
    n = dir_list(root, &names);
    for (i = 0, p = names; i < n && p; i++, p += strlen(p) + 1) {
        if (p[0] == '.') continue;
        snprintf(sub, sizeof(sub), "%s/%s", root, p);
        if (!find_ci(sub, "crew.ini", path, sizeof(path))) continue;
        if (!best[0] || strcasecmp(p, best) < 0) str_copy(best, sizeof(best), p);
        if (want_kind >= 0 && ini_kind(path) == want_kind && (!match[0] || strcasecmp(p, match) < 0)) str_copy(match, sizeof(match), p);
    }
    free(names);
    if (match[0]) str_copy(best, sizeof(best), match);
    if (!best[0]) return 0;
    snprintf(dir, cap, "%s/%s", root, best);
    str_copy(name, name_cap, best);
    return 1;
}

/* A round soft spot for the men's shadows (the port's, as the game's crew carries its own SHADOW quad). */
static unsigned blob_make(void) {
    enum { N = 32 };
    uint8_t px[N * N * 4];
    int x, y;
    for (y = 0; y < N; y++) {
        for (x = 0; x < N; x++) {
            float dx = ((float)x + 0.5f) / N * 2 - 1, dy = ((float)y + 0.5f) / N * 2 - 1, d = sqrtf(dx * dx + dy * dy);
            float a = smooth01(1.0f - d);
            uint8_t *o = px + (y * N + x) * 4;
            o[0] = o[1] = o[2] = 0;
            o[3] = (uint8_t)(a > 1 ? 255 : a * 255);
        }
    }
    return gfx_tex_rgba(px, N, N, 0).tex;
}

/* A node's world (the set's frame) at time t of a clip, unblended: its chain from the root, each link from the clip's
   channels or its rest. */
void node_world(int clip, float t, int node, float out[16]) {
    int chain[NODES_MAX], n = 0, i;
    float M[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const Clip *cl = clip >= 0 ? &g_set.clips[clip] : 0;
    while (node >= 0 && n < NODES_MAX) {
        chain[n++] = node;
        node = g_set.node[node].parent;
    }
    for (i = n - 1; i >= 0; i--) {
        const Node *nd = &g_set.node[chain[i]];
        float tr[3], q[4], L[16];
        memcpy(tr, nd->t, sizeof(tr));
        memcpy(q, nd->r, sizeof(q));
        if (cl && cl->tra[chain[i]] >= 0) sample(&g_set.samp[cl->tra[chain[i]]], t, tr);
        if (cl && cl->rot[chain[i]] >= 0) sample(&g_set.samp[cl->rot[chain[i]]], t, q);
        m_trs(L, tr, q, nd->s);
        m_mul(M, M, L);
    }
    memcpy(out, M, sizeof(M));
}

int node_named(const cgltf_data *d, const char *name) {
    cgltf_size i;
    for (i = 0; name && name[0] && i < d->nodes_count; i++) {
        if (d->nodes[i].name && strcmp(d->nodes[i].name, name) == 0) return (int)i;
    }
    return -1;
}

/* The node that carries the set's wheel w (0..3) in a man's hands: his second wheel's own (WheelNode2: a two-wheel man
   who carries both at once, one in each hand), else his WheelNode. */
int role_wheel_node(const Role *ro, int w) {
    return ro->wheel_node2 >= 0 && w == ro->wheel2 ? ro->wheel_node2 : ro->wheel_node;
}

/* The chain of nodes from tip down its children to fixed (fixed's parents up to tip), at most cap of them, into out
   from the tip: their count, -1 when fixed does not hang from tip. */
static int node_chain(const cgltf_data *d, const char *tip_name, const char *fixed_name, int *out, int cap) {
    int tip = node_named(d, tip_name), n = node_named(d, fixed_name), chain[ROPE_NODES], c = 0, q;
    while (n >= 0 && c < cap && c < ROPE_NODES) {
        chain[c++] = n;
        if (n == tip) break;
        n = g_set.node[n].parent;
    }
    if (tip < 0 || c < 2 || chain[c - 1] != tip) return -1;
    for (q = 0; q < c; q++) out[q] = chain[c - 1 - q];
    return c;
}

/* Where each role's tool met the clips' car (Role.cref): the tool's tip nearest the clips' hub of its wheel in the clips
   of the wheel's work (Work, Screw; Work2, Screw2 for the rear wheel of a two-wheel man), or the hose's nozzle nearest
   the clips' filler in its Plug and Fill clips, sampled at 30 Hz; and each hand's distance to the tip then (a hand that
   holds the tool keeps it). Nothing nearer than 0.5 m: no contact, the tool is left as the clips move it. */
static void tool_contacts(void) {
    static const int k_steps[2][2] = {{S_WORK, S_SCREW}, {S_WORK2, S_SCREW2}};
    int r, k, s, j, a;
    float *W = xmalloc((size_t)g_set.nodes * 16 * sizeof(float));
    unsigned char *body = xmalloc((size_t)g_set.nodes);
    for (r = 0; r < g_set.nroles; r++) {
        Role *ro = &g_set.role[r];
        int tip = ro->nhose > 1 ? ro->hose[0] : ro->tool_tip, root = g_set.hips >= 0 ? g_set.hips : ro->hips, st, c, i;
        ro->room = 0;
        if (tip < 0) continue;
        /* his feet's room (Role.room): the lowest joint of his body (the Hips node and under) above the ground in every
           clip of his steps, sampled at 10 Hz, the whole skeleton posed */
        if (root >= 0) {
            float low = 1e30f, t;
            for (i = 0; i < g_set.nodes; i++) {
                int o = g_set.order[i], nd = o >= 0 ? o : -1 - o, p = g_set.node[nd].parent;
                body[nd] = nd == root || (p >= 0 && body[p]);
            }
            for (st = 0; st < S_STEPS; st++) {
                for (j = 0; j < ro->nclip[st]; j++) {
                    const Clip *cl = &g_set.clips[c = ro->clip[st][j]];
                    for (t = 0; t <= cl->dur + 1e-4f; t += 0.1f) {
                        for (i = 0; i < g_set.nodes; i++) {
                            int o = g_set.order[i], nd = o >= 0 ? o : -1 - o, p = g_set.node[nd].parent;
                            const Node *n0 = &g_set.node[nd];
                            float tr[3], q[4], L[16];
                            memcpy(tr, n0->t, sizeof(tr));
                            memcpy(q, n0->r, sizeof(q));
                            if (cl->tra[nd] >= 0) sample(&g_set.samp[cl->tra[nd]], t, tr);
                            if (cl->rot[nd] >= 0) sample(&g_set.samp[cl->rot[nd]], t, q);
                            m_trs(L, tr, q, n0->s);
                            if (p >= 0) m_mul(W + nd * 16, W + p * 16, L);
                            else memcpy(W + nd * 16, L, sizeof(L));
                            if (o >= 0 && body[nd] && W[nd * 16 + 13] < low) low = W[nd * 16 + 13];
                        }
                    }
                }
            }
            ro->room = low < 1e29f && low > 0 ? low : 0.0f;
        }
        for (k = 0; k < 2; k++) {
            const float *aim;
            float best = 0.5f, M[16];
            int w = k ? ro->wheel2 : ro->wheel;
            const int *steps = k_steps[k];
            ro->has_cref[k] = 0;
            if (ro->nhose > 1) {
                static const int k_fuel[2] = {S_PLUG, S_FILL};
                if (k || !g_set.has_filler) continue;
                aim = g_set.filler;
                steps = k_fuel;
            } else {
                if (w < 0) continue;
                aim = g_set.hub[w];
            }
            for (s = 0; s < 2; s++) {
                for (j = 0; j < ro->nclip[steps[s]]; j++) {
                    int c = ro->clip[steps[s]][j];
                    float t;
                    for (t = 0; t <= g_set.clips[c].dur + 1e-4f; t += 1.0f / 30.0f) {
                        float p[3], dd;
                        node_world(c, t, tip, M);
                        p[0] = M[12], p[1] = M[13], p[2] = M[14];
                        dd = v3_dist(p, aim);
                        if (dd >= best) continue;
                        best = dd;
                        memcpy(ro->cref[k], p, sizeof(p));
                        ro->has_cref[k] = 1;
                        for (a = 0; a < 2; a++) {
                            float h[3];
                            ro->hold_ref[k][a] = 1e9f;
                            if (g_set.arm[a][2] < 0) continue;
                            node_world(c, t, g_set.arm[a][2], M);
                            h[0] = M[12], h[1] = M[13], h[2] = M[14];
                            ro->hold_ref[k][a] = v3_dist(h, p);
                        }
                    }
                }
            }
            if (ro->has_cref[k])
                crew_say("pitcrew: set %s: role %s: its %s meets the clips' car at %.3f %.3f %.3f (%.3f m from the %s), his feet's room %.3f m", g_set.name,
                    ro->name, ro->nhose > 1 ? "hose" : "tool", ro->cref[k][0], ro->cref[k][1], ro->cref[k][2], best, ro->nhose > 1 ? "filler" : "hub",
                    ro->room);
        }
    }
    free(W);
    free(body);
    {
        /* the new wheels' node turn when the clips put them on their hubs */
        int w, q;
        for (w = 0; w < 4; w++) {
            float *R = g_set.hub_turn[w];
            memset(R, 0, 9 * sizeof(float));
            R[0] = R[4] = R[8] = 1.0f;
            for (r = 0; r < g_set.nroles; r++) {
                const Role *ro = &g_set.role[r];
                for (q = 0; q < ro->ncarry; q++) {
                    const CarryDef *d = &ro->carry[q];
                    float M[16];
                    if (d->obj != w + 4 || d->unused || role_wheel_node(ro, w) < 0) continue;
                    node_world(d->cb, d->tb, role_wheel_node(ro, w), M);
                    if (v3_dist(M + 12, g_set.hub[w]) > 0.15f) continue;
                    for (k = 0; k < 3; k++) {
                        R[k] = M[k];
                        R[3 + k] = M[4 + k];
                        R[6 + k] = M[8 + k];
                    }
                }
            }
        }
    }
}

/* Each role's reach towards the garage at his post (Role.reach): his body's joints (the Hips node and under) across, on
   the clips' garage's side (Garage=Right: -X), in every clip of his steps but the garage's and the walks to and from it,
   sampled at 10 Hz, the whole skeleton posed (as his feet's room). */
static void post_reach(void) {
    float *W = xmalloc((size_t)g_set.nodes * 16 * sizeof(float));
    unsigned char *body = xmalloc((size_t)g_set.nodes);
    float side = g_set.garage_right ? -1.0f : 1.0f;
    int r, i, st, j;
    for (r = 0; r < g_set.nroles; r++) {
        Role *ro = &g_set.role[r];
        int root = g_set.hips >= 0 ? g_set.hips : ro->hips;
        float most = -INF, most_z = 0, t;
        ro->reach = -INF;
        if (root < 0) continue;
        for (i = 0; i < g_set.nodes; i++) {
            int o = g_set.order[i], nd = o >= 0 ? o : -1 - o, p = g_set.node[nd].parent;
            body[nd] = nd == root || (p >= 0 && body[p]);
        }
        for (st = 0; st < S_STEPS; st++) {
            if (st == S_GARAGE || st == S_OUT || st == S_BACK || st == S_END || st == S_CANCEL) continue;
            for (j = 0; j < ro->nclip[st]; j++) {
                const Clip *cl = &g_set.clips[ro->clip[st][j]];
                for (t = 0; t <= cl->dur + 1e-4f; t += 0.1f) {
                    for (i = 0; i < g_set.nodes; i++) {
                        int o = g_set.order[i], nd = o >= 0 ? o : -1 - o, p = g_set.node[nd].parent;
                        const Node *n0 = &g_set.node[nd];
                        float tr[3], q[4], L[16];
                        memcpy(tr, n0->t, sizeof(tr));
                        memcpy(q, n0->r, sizeof(q));
                        if (cl->tra[nd] >= 0) sample(&g_set.samp[cl->tra[nd]], t, tr);
                        if (cl->rot[nd] >= 0) sample(&g_set.samp[cl->rot[nd]], t, q);
                        m_trs(L, tr, q, n0->s);
                        if (p >= 0) m_mul(W + nd * 16, W + p * 16, L);
                        else memcpy(W + nd * 16, L, sizeof(L));
                        if (o >= 0 && body[nd] && side * W[nd * 16 + 12] > most) {
                            most = side * W[nd * 16 + 12];
                            most_z = W[nd * 16 + 14];
                        }
                    }
                }
            }
        }
        ro->reach = most;
        ro->reach_z = most_z;
        if (most > -INF && ro->kind == K_LOLLIPOP)
            crew_say("pitcrew: set %s: role %s: his post reaches %.2f m across towards the garage, %.2f m %s the mark", g_set.name, ro->name, most,
                fabsf(most_z), most_z < 0 ? "behind" : "ahead of");
    }
    free(W);
    free(body);
}

/* At the track's load: the first set by name (a car of unknown kind), then the first of each car kind (an open-wheeler's,
   a closed car's, a stock car's: find_set's rule), each loaded once, whatever cars the session has: an instance takes its
   car's kind's set at its call (set_for), with nothing to load during the session (the simulation reads their clip
   lengths, crew_min_stop). The same folder is loaded once. Loaded whatever ~Animated Pit Crew: their gestures give the
   stops their length, drawn or not (crew_drawn_level). */
int crew_load(int start_box) {
    static const int k_kinds[] = {-1, CAR_OPEN, CAR_CLOSED, CAR_STOCK};
    char dir[PATH_CAP], set[64];
    int k, j, dup;
    team_free();
    free_sets();
    if (!start_box) {
        crew_say("pitcrew: animated crew: none, the game's crew is not made (Pitcrew Detail under 2 or STARTBOX.GMT missing)");
        return 0;
    }
    for (k = 0; k < (int)(sizeof(k_kinds) / sizeof(k_kinds[0])) && g_nsets < SETS_MAX; k++) {
        if (!find_set(dir, sizeof(dir), set, sizeof(set), k_kinds[k])) {
            if (k == 0) break;
            continue;
        }
        for (j = 0, dup = 0; j < g_nsets; j++) dup |= strcasecmp(g_crew_sets[j].dir, dir) == 0;
        if (dup) continue;
        g_cur = &g_crew_sets[g_nsets];
        if (set_load(dir, set, 0)) g_nsets++;
    }
    /* the sets of Mods/PitCrew (crew_mods.c), after the pack's */
    crew_mods_load();
    g_cur = &g_crew_sets[0];
    if (!g_nsets || !g_crew_sets[0].loaded) {
        crew_say("pitcrew: animated crew: no set (folder \"%s\", Mods/" MODFS_PIT_CREW "): the game's crew", plat_pit_crew_dir());
        free_sets();
        return 0;
    }
    if (g_nsets > 1) {
        char line[200] = "";
        for (j = 0; j < g_nsets; j++) {
            size_t n = strlen(line);
            snprintf(line + n, sizeof(line) - n, "%s%s (%s)", j ? ", " : "", g_crew_sets[j].name, crew_kind_words(g_crew_sets[j].kind));
        }
        crew_say("pitcrew: animated crew: %d sets loaded, each car's crew by its kind: %s", g_nsets, line);
    }
    team_ahead_open();
    return g_nsets > 0;
}

/* The set's skeleton: every node a skin names and its parents, the nodes that carry the car's wheels, each node's
   rest, the arms, the spine and the hips. */
static void set_skeleton(cgltf_data *d, int used[NODES_MAX]) {
    cgltf_size i, k;
    int r;
    for (i = 0; i < d->skins_count; i++) {
        for (k = 0; k < d->skins[i].joints_count; k++) {
            const cgltf_node *n = d->skins[i].joints[k];
            while (n) {
                used[node_index(d, n)] = 1;
                n = n->parent;
            }
        }
    }
    /* the nodes that carry the car's wheels (WheelNode) move with the clips too, skinned or not */
    for (r = 0; r < g_nwheel_names; r++) {
        for (i = 0; i < d->nodes_count; i++) {
            const cgltf_node *n = &d->nodes[i];
            if (!n->name || strcmp(n->name, g_wheel_names[r]) != 0) continue;
            for (; n; n = n->parent) used[node_index(d, n)] = 1;
            break;
        }
    }
    g_set.nodes = (int)d->nodes_count;
    for (i = 0; i < d->nodes_count; i++) {
        const cgltf_node *n = &d->nodes[i];
        Node *o = &g_set.node[i];
        o->parent = node_index(d, n->parent);
        o->t[0] = o->t[1] = o->t[2] = 0;
        o->r[0] = o->r[1] = o->r[2] = 0;
        o->r[3] = 1;
        o->s[0] = o->s[1] = o->s[2] = 1;
        if (n->has_translation) memcpy(o->t, n->translation, sizeof(o->t));
        if (n->has_rotation) memcpy(o->r, n->rotation, sizeof(o->r));
        if (n->has_scale) memcpy(o->s, n->scale, sizeof(o->s));
    }
    for (i = 0; i < POSE_BONES; i++) g_set.pose_bone[i] = node_named(d, k_pose_bones[i]);
    bodies_bones(d);
    {
        /* parents first */
        int n = 0, done[NODES_MAX], pass;
        memset(done, 0, sizeof(done));
        for (pass = 0; pass < NODES_MAX && n < g_set.nodes; pass++) {
            for (r = 0; r < g_set.nodes; r++) {
                if (done[r] || (g_set.node[r].parent >= 0 && !done[g_set.node[r].parent])) continue;
                done[r] = 1;
                if (used[r]) g_set.order[n++] = r;
                else g_set.order[n++] = -1 - r;
            }
        }
    }
}

/* The set's clips: each animation's channels on the nodes used. */
/* The room the set's clips take: their samplers, the floats and the 16-bit numbers of their keys (a clip's keys'
   times once for its samplers that share them). */
static void clips_room(const cgltf_data *d, const int used[NODES_MAX], size_t *nsamp, size_t *nkeys, size_t *nq) {
    cgltf_size i, k, j;
    for (i = 0; i < d->animations_count; i++) {
        const cgltf_animation *an = &d->animations[i];
        for (k = 0; k < an->channels_count; k++) {
            const cgltf_animation_sampler *s = an->channels[k].sampler;
            int comps = channel_comps(d, used, &an->channels[k]), seen = 0;
            float dt;
            if (!comps) continue;
            *nsamp += 1;
            if (keys_short(s->output, comps)) *nq += s->input->count * 4;
            else *nkeys += s->input->count * (size_t)comps;
            if (keys_uniform(s->input, &dt)) continue;
            for (j = 0; j < k && !seen; j++) {
                seen = an->channels[j].sampler->input == s->input && channel_comps(d, used, &an->channels[j]);
            }
            if (!seen) *nkeys += s->input->count;
        }
    }
}

static void set_clips(cgltf_data *d, const int used[NODES_MAX]) {
    cgltf_size i, k;
    size_t nsamp = 0, nkeys = 0, nq = 0;
    float *next;
    int16_t *nextq;
    const cgltf_accessor **inputs;
    int r, comps;
    /* every sampler's keys in one block: a few thousand small blocks otherwise (the console's heap of small blocks) */
    clips_room(d, used, &nsamp, &nkeys, &nq);
    g_set.samp = xmalloc((nsamp ? nsamp : 1) * sizeof(Sampler));
    g_set.keys = xmalloc((nkeys ? nkeys : 1) * sizeof(float));
    g_set.qkeys = xmalloc((nq ? nq : 1) * sizeof(int16_t));
    inputs = xmalloc((nsamp ? nsamp : 1) * sizeof(*inputs));
    next = g_set.keys;
    nextq = g_set.qkeys;
    g_set.nclips = (int)d->animations_count;
    g_set.clips = calloc(d->animations_count ? d->animations_count : 1, sizeof(Clip));
    for (i = 0; i < d->animations_count; i++) {
        const cgltf_animation *an = &d->animations[i];
        Clip *c = &g_set.clips[i];
        float last = 0;
        int first = g_set.nsamp;
        str_copy(c->name, sizeof(c->name), an->name ? an->name : "");
        c->rot = xmalloc((size_t)g_set.nodes * sizeof(int16_t));
        c->tra = xmalloc((size_t)g_set.nodes * sizeof(int16_t));
        for (r = 0; r < g_set.nodes; r++) c->rot[r] = c->tra[r] = -1;
        for (k = 0; k < an->channels_count; k++) {
            const cgltf_animation_channel *ch = &an->channels[k];
            int nd = node_index(d, ch->target_node), s;
            float tmax = 0;
            comps = channel_comps(d, used, ch);
            if (!comps) continue;
            inputs[g_set.nsamp] = ch->sampler->input;
            s = sampler_add(ch->sampler, comps, &next, &nextq,
                            times_shared(inputs, first, g_set.nsamp, ch->sampler->input));
            if (ch->target_path == cgltf_animation_path_type_rotation) c->rot[nd] = (int16_t)s;
            else c->tra[nd] = (int16_t)s;
            cgltf_accessor_read_float(ch->sampler->input, ch->sampler->input->count - 1, &tmax, 1);
            if (tmax > last) last = tmax;
        }
        c->dur = extras_duration(&an->extras);
        if (c->dur < last) c->dur = last;
        if (c->dur < 0.05f) c->dur = 0.05f;
    }
    free(inputs);
}

/* The GT set's jobs' nodes of a role (crew.ini PieceNode=, Glass=): the piece in his hands, and each point he lays on
   the windscreen with the arm it hangs from (the set's ArmL, ArmR: the arm whose hand is it or above it). */
static void job_nodes(const cgltf_data *d, Role *ro, const char *set) {
    int k, a;
    if (ro->piece_name[0]) {
        ro->piece_node = node_named(d, ro->piece_name);
        if (ro->piece_node < 0)
            crew_say("pitcrew: set %s: role %s: no node %s in the model", set, ro->name, ro->piece_name);
    }
    for (k = 0; k < 2; k++) {
        int n;
        if (!ro->glass_names[k][0]) continue;
        n = node_named(d, ro->glass_names[k]);
        for (a = 0; a < 2 && n >= 0 && ro->glass[k][0] < 0; a++) {
            int up = n;
            while (up >= 0 && up != g_set.arm[a][2]) up = g_set.node[up].parent;
            if (up < 0 || g_set.arm[a][2] < 0) continue;
            ro->glass[k][0] = n;
            ro->glass[k][1] = g_set.arm[a][0];
            ro->glass[k][2] = g_set.arm[a][1];
            ro->glass[k][3] = g_set.arm[a][2];
        }
        if (ro->glass[k][0] < 0)
            crew_say("pitcrew: set %s: role %s: Glass=%s is not a node under an arm's hand", set, ro->name,
                     ro->glass_names[k]);
    }
}

/* The nodes a man's feet hang from (Node.legs): his hips, the nodes above them and each leg from its thigh down; a
   step's blend moves them as it always did, from where his last step ended over BLEND, and his feet stay planted as a
   walk sets off (crew.c man_pose: the rest of him over a longer blend). */
static void mark_legs(void) {
    int i, a, p;
    for (i = 0; i < g_set.nodes; i++) g_set.node[i].legs = 0;
    for (p = g_set.hips; p >= 0; p = g_set.node[p].parent) g_set.node[p].legs = 1;
    for (i = 0; i < g_set.nodes; i++) {
        for (p = i; p >= 0 && !g_set.node[i].legs; p = g_set.node[p].parent) {
            for (a = 0; a < 2; a++) g_set.node[i].legs |= g_set.leg[a][0] >= 0 && p == g_set.leg[a][0];
        }
    }
}

/* The set's roles as crew.ini gives them: each man's model, clips, chunks and props; the fuel rig's nozzle at rest,
   and each man's partner of a two-wheel side. */
static void set_roles(cgltf_data *d, const char *set) {
    cgltf_size i, k;
    int r;
    for (r = 0; r < g_set.nroles; r++) {
        Role *ro = &g_set.role[r];
        Build b;
        memset(&b, 0, sizeof(b));
        int pp;
        ro->chunk0 = g_set.nchunks;
        ro->nchunk = 0;
        /* its meshes, then its Props in chunks of their own (drawn only in its PropsSteps) */
        if (ro->props[0] && !ro->prop_steps) ro->prop_steps = ~((1ull << S_GARAGE) | (1ull << S_END)) & (~0ull >> (64 - S_STEPS));
        for (pp = 0; pp < 2; pp++) {
            int first = g_set.nchunks;
            /* the fuel trolley in place of his props when its pack opens in this build (Trolley=: crewtrolley.h) */
            if (pp == 1 && ro->trolley.pack[0] && trolley_load(ro, r, &b)) continue;
            for (i = 0; i < d->nodes_count; i++) {
                const cgltf_node *nd = &d->nodes[i];
                cgltf_size p;
                int prop;
                if (!nd->mesh || !nd->skin) continue;
                if (!listed(ro->meshes, nd->name) && !listed(ro->meshes, nd->mesh->name)) continue;
                prop = ro->props[0] && (listed(ro->props, nd->name) || listed(ro->props, nd->mesh->name));
                if (prop != pp) continue;
                for (p = 0; p < nd->mesh->primitives_count; p++) role_primitive(d, nd, &nd->mesh->primitives[p], r, &b, 0);
                bodies_load(d, r, prop, nd);
            }
            chunk_finish(&b, r);
            for (k = (cgltf_size)first; pp && k < (cgltf_size)g_set.nchunks; k++) g_set.chunks[k].prop = 1;
        }
        if (ro->wheel_name[0]) {
            for (i = 0; i < d->nodes_count; i++) {
                if (d->nodes[i].name && strcmp(d->nodes[i].name, ro->wheel_name) == 0) ro->wheel_node = (int)i;
            }
            if (ro->wheel_node < 0) crew_say("pitcrew: set %s: role %s: no node %s in the model", set, ro->name, ro->wheel_name);
        }
        if (ro->wheel2_name[0]) {
            ro->wheel_node2 = node_named(d, ro->wheel2_name);
            if (ro->wheel_node2 < 0) crew_say("pitcrew: set %s: role %s: no node %s in the model", set, ro->name, ro->wheel2_name);
        }
        if (ro->ncarry && ro->wheel_node < 0) {
            crew_say("pitcrew: set %s: role %s: Carry without a WheelNode: left out", set, ro->name);
            ro->ncarry = ro->nappear = 0;
        }
        for (k = 0; k < (cgltf_size)ro->nchunk; k++) g_set.tris_role[r] += g_set.chunks[ro->chunk0 + (int)k].icount / 3;
        for (i = 0; i < d->nodes_count; i++) {
            if (d->nodes[i].name && strcmp(d->nodes[i].name, g_set.hips_name[0] ? g_set.hips_name : "body_hips") == 0) ro->hips = (int)i;
        }
        hold_nodes(d, ro, set);
        ro->lance_node = ro->lance_name[0] ? node_named(d, ro->lance_name) : -1;
        if (ro->nrope < 0) ro->nrope = node_chain(d, ro->rope_names[0], ro->rope_names[1], ro->rope, ROPE_NODES);
        if (ro->nrope < 0 || (ro->lance_name[0] && ro->lance_node < 0)) {
            crew_say("pitcrew: set %s: role %s: Lance=%s or Rope=%s,%s not in the model", set, ro->name, ro->lance_name,
                     ro->rope_names[0], ro->rope_names[1]);
            ro->nrope = 0;
        }
        if (ro->nhose < 0) {
            /* Hose=<tip>,<fixed>: the chain from the nozzle down to the fixed end */
            int tip = node_named(d, ro->tool_names[0]), n = node_named(d, ro->tool_names[1]), chain[16], c = 0, q;
            while (n >= 0 && c < 16) {
                chain[c++] = n;
                if (n == tip) break;
                n = g_set.node[n].parent;
            }
            ro->nhose = 0;
            if (tip >= 0 && c > 1 && chain[c - 1] == tip) {
                for (q = 0; q < c; q++) ro->hose[q] = chain[c - 1 - q];
                ro->nhose = c;
            } else {
                crew_say("pitcrew: set %s: role %s: Hose=%s,%s is not a chain of the model", set, ro->name, ro->tool_names[0], ro->tool_names[1]);
            }
        } else if (ro->tool_names[0][0]) {
            ro->tool_node = node_named(d, ro->tool_names[0]);
            ro->tool_tip = node_named(d, ro->tool_names[1]);
            if (ro->tool_node < 0 || ro->tool_tip < 0) {
                crew_say("pitcrew: set %s: role %s: Tool=%s,%s not in the model", set, ro->name, ro->tool_names[0], ro->tool_names[1]);
                ro->tool_node = ro->tool_tip = -1;
            }
        }
        if (ro->hips < 0 && ro->nchunk) ro->hips = g_set.chunks[ro->chunk0].node[0];
        if (!ro->nclip[S_GARAGE] && !ro->nclip[S_READY]) crew_say("pitcrew: set %s: role %s has neither Garage nor Ready clips", set, ro->name);
        {
            int np = 0;
            for (k = 0; k < (cgltf_size)ro->nchunk; k++) np += g_set.chunks[ro->chunk0 + (int)k].prop;
            if (np || ro->ncarry)
                crew_say("pitcrew: set %s: role %s: %d chunks (%d of props shown in %d steps), %d spans of the car's wheels in his hands", set, ro->name,
                    ro->nchunk, np, __builtin_popcountll(ro->prop_steps), ro->ncarry);
        }
    }
    {
        int a, k2;
        for (a = 0; a < 2; a++) {
            for (k2 = 0; k2 < 3; k2++) g_set.arm[a][k2] = g_set.arm_names[a][k2][0] ? node_named(d, g_set.arm_names[a][k2]) : -1;
            if (g_set.arm[a][0] < 0 || g_set.arm[a][1] < 0 || g_set.arm[a][2] < 0) g_set.arm[a][0] = g_set.arm[a][1] = g_set.arm[a][2] = -1;
            for (k2 = 0; k2 < 3; k2++) {
                const char *nm = g_set.leg_names[a][k2];
                g_set.leg[a][k2] = nm[0] ? node_named(d, nm) : -1;
            }
            if (g_set.leg[a][0] < 0 || g_set.leg[a][1] < 0 || g_set.leg[a][2] < 0) {
                g_set.leg[a][0] = g_set.leg[a][1] = g_set.leg[a][2] = -1;
            }
        }
        g_set.spine = g_set.spine_name[0] ? node_named(d, g_set.spine_name) : -1;
        g_set.hips = g_set.hips_name[0] ? node_named(d, g_set.hips_name) : -1;
        for (k2 = 0; k2 < LIFE_JOINTS; k2++)
            g_set.life[k2] = g_set.life_names[k2][0] ? node_named(d, g_set.life_names[k2]) : -1;
        mark_legs();
    }
    for (r = 0; r < g_set.nroles; r++) {
        if (g_set.role[r].rig) trolley_nozzle_rest(&g_set.role[r]);
        job_nodes(d, &g_set.role[r], set);
    }
}

/* One set into the current slot (g_cur, emptied): of the port's pack (mod 0), or of Mods/PitCrew (mod: 1 + its kind
   folder, whose kind it takes without a [Set] Kind of its own; crew_mods.c). */
int set_load(const char *dir, const char *set, int mod) {
    char ini[PATH_CAP + 16], model[96] = "", path[PATH_CAP + 128];
    uint8_t *data = 0;
    size_t size = 0;
    cgltf_options opt;
    cgltf_data *d = 0;
    cgltf_result res;
    cgltf_size i;
    int used[NODES_MAX], r, mode = (int)port_value(PORT_ANIMATED_PIT_CREW);
    uint64_t t_start = prof_now();
    size_t heap0 = plat_heap_used();
    g_maps_us = 0;
    free_set();
    str_copy(g_set.dir, sizeof(g_set.dir), dir);
    str_copy(g_set.name, sizeof(g_set.name), set);
    if (!find_ci(dir, "crew.ini", ini, sizeof(ini))) snprintf(ini, sizeof(ini), "%s/crew.ini", dir);
    g_set.garage_right = 1;
    g_set.kind = -1;
    g_set.mod = mod;
    g_nwheel_names = 0;
    if (!read_ini(ini, 0, model, sizeof(model)) || !model[0]) {
        crew_say("pitcrew: set %s: crew.ini names no Model", set);
        free_set();
        return 0;
    }
    if (mod && g_set.kind < 0) g_set.kind = crew_mod_kind(mod);
    if (!find_ci(dir, model, path, sizeof(path))) snprintf(path, sizeof(path), "%s/%s", dir, model);
    if (!read_file(path, &data, &size) || !data) {
        crew_say("pitcrew: set %s: %s cannot be read", set, path);
        free_set();
        return 0;
    }
    memset(&opt, 0, sizeof(opt));
    opt.type = cgltf_file_type_glb;
    res = cgltf_parse(&opt, data, size, &d);
    if (res == cgltf_result_success) {
        /* a .glb's own binary chunk only: a buffer elsewhere (uri) is not read */
        for (i = 0; i < d->buffers_count; i++) {
            if (d->buffers[i].uri) res = cgltf_result_file_not_found;
        }
        if (res == cgltf_result_success) res = cgltf_load_buffers(&opt, d, path);
        if (res == cgltf_result_success) res = cgltf_validate(d);
    }
    if (res != cgltf_result_success) {
        crew_say("pitcrew: set %s: %s is not a glTF 2.0 binary the port reads (cgltf %d)", set, model, (int)res);
        if (d) cgltf_free(d);
        free(data);
        free_set();
        return 0;
    }
    g_set.cpu = (int)port_value(PORT_PIT_CREW_CPU_SKINNING) != 0;
    /* ---- the skeleton: every node a skin names, and its parents ---- */
    memset(used, 0, sizeof(used));
    if (d->nodes_count > NODES_MAX) {
        crew_say("pitcrew: set %s: %u nodes, more than %d", set, (unsigned)d->nodes_count, NODES_MAX);
        cgltf_free(d);
        free(data);
        free_set();
        return 0;
    }
    set_skeleton(d, used);
    set_clips(d, used);
    /* ---- materials and their maps ---- */
    g_set.nmats = d->materials_count ? (int)d->materials_count : 1;
    g_set.mats = calloc((size_t)g_set.nmats, sizeof(Mat));
    for (r = 0; r < g_set.nmats; r++) {
        const cgltf_material *m = d->materials_count ? &d->materials[r] : 0;
        const cgltf_texture *t = m && m->has_pbr_metallic_roughness ? m->pbr_metallic_roughness.base_color_texture.texture : 0;
        material_make(&g_set.mats[r], m && m->name ? m->name : "CREW", "pitcrew.dds");
        str_copy(g_set.mats[r].name, sizeof(g_set.mats[r].name), m && m->name ? m->name : "CREW");
        g_set.mats[r].tex = image_make(d, t);
        if (!g_set.cpu && !shader_skin_ready(&g_set.mats[r].r)) {
            crew_say("pitcrew: set %s: material %d: no program with skin: the processor turns the vertices", set, r);
            g_set.cpu = 1;
        }
    }
    /* ---- roles ---- */
    read_ini(ini, 1, model, sizeof(model));
    crew_complete_roles();
    crew_repair_places();
    set_roles(d, set);
    /* ~Pit Crew Team Colours: the motif on the materials crew.ini names */
    team_build(d);
    cgltf_free(d);
    free(data);
    tool_contacts();
    post_reach();
    g_set.blob = blob_make();
    g_set.loaded = g_set.nroles > 0 && g_set.nchunks > 0;
    for (r = 0; r < g_set.nroles; r++) {
        /* the other man of a two-wheel side */
        Role *ro = &g_set.role[r];
        int q;
        for (q = 0; ro->partner_name[0] && q < g_set.nroles; q++) {
            if (q != r && strcasecmp(g_set.role[q].name, ro->partner_name) == 0) ro->partner = q;
        }
    }
    {
        int bones = 0, tris = 0;
        for (r = 0; r < g_set.nodes; r++) bones += used[r];
        for (r = 0; r < g_set.nroles; r++) tris += g_set.tris_role[r];
        crew_say("pitcrew: animated crew: set %s (%s, %s, for %s): %d roles, %d bones, %d clips, %d chunks, %d triangles for the whole crew, "
            "%s skinning, ~Animated Pit Crew %d, %u ms (its maps %u ms), the heap %+ld KiB",
            g_set.name, model, g_set.garage_right ? "garage right" : "garage left", crew_kind_words(g_set.kind), g_set.nroles, bones, g_set.nclips,
            g_set.nchunks, tris,
            g_set.cpu ? "processor" : "GPU", mode, (unsigned)((prof_now() - t_start) / 1000u),
            (unsigned)(g_maps_us / 1000u), ((long)plat_heap_used() - (long)heap0) / 1024);
    }
    if (!g_set.loaded) free_set();
    return g_set.loaded;
}
