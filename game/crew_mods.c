/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The crew sets of the Mods folder (docs/PORTING.md "Pit crews from the Mods folder"; docs/MODS.md "Pit crews"): a set
   dropped into Mods/PitCrew/GT, F1 or NASCAR (modfs.h modfs_pit_crew) loaded beside the port's own pack, the set each
   car takes (a mod's replaces the pack's set of its kind), the men of the pack's set that complete a mod's ([Set]
   Complete=: crew.c's second instance of a car, its mate) and their places ([Set] LentPlace=), a set's men and new
   wheels placed for a repair ([Set] RepairPlace=, any set), the set a stop's length is made from (crew_min_stop:
   the pack's, or a mod's that asks for it with [Set] StopLength=Gestures, with the pack's men lent to it), and each
   kind's pack as a network session compares it (crew_pack_id; docs/MULTIPLAYER.md, "The pit crews online"). */
#include "crew.h"

#include "common.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "gmt.h"
#include "modfs.h"
#include "shaders.h"
#include "third_party/cgltf.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "crew_internal.h"

/* ---- the families of men a set may borrow ([Set] Complete=) ---- */

/* The families' names in Complete=, in CREW_FAMILY_* order. */
static const char *const k_family[CREW_FAMILIES] = {"Wheels", "Lollipop", "Fuel", "Screen", "Jack", "Body", "Corner"};

/* A role's kind's family: the wheels' men (one man a wheel, or a gun man and a carrier a side) are one. */
int crew_family_of(int role_kind) {
    switch (role_kind) {
    case K_WHEEL:
    case K_GUN:
    case K_CARRIER: return CREW_FAMILY_WHEELS;
    case K_LOLLIPOP: return CREW_FAMILY_LOLLIPOP;
    case K_FUEL: return CREW_FAMILY_FUEL;
    case K_SCREEN: return CREW_FAMILY_SCREEN;
    case K_JACK: return CREW_FAMILY_JACK;
    case K_BODY: return CREW_FAMILY_BODY;
    default: return CREW_FAMILY_CORNER;
    }
}

/* The families of a bit mask in words ("Fuel, Screen"), "none" without one. */
static void families_said(unsigned mask, char *out, size_t cap) {
    size_t n = 0;
    int f;
    out[0] = 0;
    for (f = 0; f < CREW_FAMILIES; f++) {
        if ((mask >> f) & 1u) n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "%s%s", n ? ", " : "", k_family[f]);
        if (n >= cap) break;
    }
    if (!out[0]) str_copy(out, cap, "none");
}

/* A family by its name (Wheels, Lollipop, Fuel, Screen, Jack, Body, Corner; Wheel, Gun and Carrier name the wheels'
   men), without case; -1 none. */
static int family_named(const char *w) {
    int f;
    if (strcasecmp(w, "Wheel") == 0 || strcasecmp(w, "Gun") == 0 || strcasecmp(w, "Carrier") == 0)
        return CREW_FAMILY_WHEELS;
    for (f = 0; f < CREW_FAMILIES; f++) {
        if (strcasecmp(w, k_family[f]) == 0) return f;
    }
    return -1;
}

/* [Set] Complete=Missing|None|<families>: the men of the pack's set of its kind (crew_mods_mate) that join a set of
   Mods/PitCrew. Missing: every family the set has no man of; a family named (family_named): the pack's men of it, the
   set's own left out; None or 0: the set alone (as without the key). Words comma-separated, without case; an unknown
   one is said and skipped. */
void crew_complete_line(const char *val) {
    char buf[256], *p, *next;
    g_set.complete_list = 0;
    g_set.complete_missing = 0;
    str_copy(buf, sizeof(buf), val);
    for (p = buf; p && *p; p = next) {
        char *w;
        int f;
        next = strchr(p, ',');
        if (next) *next++ = 0;
        w = str_trim(p);
        if (!w[0] || strcasecmp(w, "None") == 0 || strcmp(w, "0") == 0) continue;
        if (strcasecmp(w, "Missing") == 0 || strcmp(w, "1") == 0) {
            g_set.complete_missing = 1;
            continue;
        }
        f = family_named(w);
        if (f >= 0) g_set.complete_list |= 1u << f;
        else crew_say("pitcrew: set %s: Complete=%s: \"%s\" is no family of men (Missing, None, Wheels, Lollipop, "
                      "Fuel, Screen, Jack, Body, Corner): skipped", g_set.name, val, w);
    }
}

/* [Set] LentPlace=<family>,<along>,<out> (a set of Mods/PitCrew; one line per family): the pack's men of that family
   who complete the set stand that far from where the pack puts them, along the car (m, towards its front) and out from
   it (m, away from its middle on their side), so that they work clear of the set's own men (crew_lent_shift). */
void crew_lent_place_line(const char *val) {
    char name[32];
    float along, out;
    int f;
    if (sscanf(val, " %31[^,] , %f , %f", name, &along, &out) != 3 || (f = family_named(str_trim(name))) < 0) {
        crew_say("pitcrew: set %s: LentPlace=%s: not <family>,<along>,<out> (a family: Wheels, Lollipop, Fuel, Screen, "
                 "Jack, Body, Corner): skipped", g_set.name, val);
        return;
    }
    g_set.lent_placed |= 1u << f;
    g_set.lent_place[f][0] = along;
    g_set.lent_place[f][1] = out;
}

/* LentPlace= in the journal: each family's move, or why it is not read (a set of the pack, a family not lent). */
static void lent_places_said(void) {
    int f;
    for (f = 0; f < CREW_FAMILIES; f++) {
        if (!((g_set.lent_placed >> f) & 1u)) continue;
        if (!g_set.mod)
            crew_say("pitcrew: set %s: LentPlace= is a key of a set of Mods/" MODFS_PIT_CREW ": not read for a set of "
                     "the port's pack", g_set.name);
        else if (!((g_set.complete >> f) & 1u))
            crew_say("pitcrew: set %s: LentPlace=%s: the pack lends it no man of that family: not read", g_set.name,
                     k_family[f]);
        else
            crew_say("pitcrew: set %s: LentPlace=%s: the pack's men of that family %.2f m along the car (towards its "
                     "front), %.2f m out from it", g_set.name, k_family[f], g_set.lent_place[f][0],
                     g_set.lent_place[f][1]);
    }
}

/* The set a mate lends its men to (crew_internal.h). */
const Set *crew_lent_to(const Inst *in) {
    if (!in || !in->owner || in->owner->set < 0 || in->owner->set >= g_nsets) return 0;
    return &g_crew_sets[in->owner->set];
}

/* A lent man's place (crew_frame.c anchor_delta: a_real, the set's frame, x on the clips' car's left, z to its front)
   moved by the LentPlace= of the set he completes (in: a mate instance, its owner's set): along the car, and out on the
   side his clips' place is (a_ref). */
void crew_lent_shift(const Inst *in, const Role *ro, const float a_ref[3], float a_real[3]) {
    const Set *S = crew_lent_to(in);
    int f;
    if (!S) return;
    f = crew_family_of(ro->kind);
    if (!S->mod || !((S->complete >> f) & 1u) || !((S->lent_placed >> f) & 1u)) return;
    a_real[2] += S->lent_place[f][0];
    a_real[0] += (a_ref[0] < 0 ? -1.0f : 1.0f) * S->lent_place[f][1];
}

/* ---- places in a repair ([Set] RepairPlace=) ---- */

#define REPAIR_PLACE_MAX_M 10.0f /* m: a move farther than this puts no man by his car: the line is skipped */

/* [Set] RepairPlace=<who>,<along>,<out> (any set; a line per man or new wheel): in a stop that repairs the car, a man
   of the set (his Name) or a new wheel his hands lay down (nFL, nFR, nRL, nRR, as Carry= names them) that far from
   where the clips put him or it, along the car (m, towards its front) and out from it (m, on its side). Kept as read
   (the roles are read after the [Set]: crew_repair_places); a later line for the same one replaces it. */
void crew_repair_place_line(const char *val) {
    char buf[32];
    const char *who;
    float along, out;
    int k;
    if (sscanf(val, " %31[^,] , %f , %f", buf, &along, &out) != 3 || !(who = str_trim(buf))[0]) {
        crew_say("pitcrew: set %s: RepairPlace=%s: not <who>,<along>,<out> (a man's Name, or a new wheel: nFL, nFR, "
                 "nRL, nRR): skipped", g_set.name, val);
        return;
    }
    if (!(fabsf(along) <= REPAIR_PLACE_MAX_M && fabsf(out) <= REPAIR_PLACE_MAX_M)) {
        crew_say("pitcrew: set %s: RepairPlace=%s: more than %.0f m: skipped", g_set.name, val, REPAIR_PLACE_MAX_M);
        return;
    }
    for (k = 0; k < g_set.nrepair && strcasecmp(g_set.repair_who[k], who) != 0; k++) {
    }
    if (k == REPAIR_LINES) {
        crew_say("pitcrew: set %s: RepairPlace=%s: more than %d lines: skipped", g_set.name, val, REPAIR_LINES);
        return;
    }
    if (k == g_set.nrepair) g_set.nrepair++;
    str_copy(g_set.repair_who[k], sizeof(g_set.repair_who[k]), who);
    g_set.repair_line[k][0] = along;
    g_set.repair_line[k][1] = out;
}

/* After a set's roles are read (crew_load.c set_load, once Complete= left out the men it names): each RepairPlace=
   line on its man or its new wheel, said in the journal; a name that is neither is said and skipped. */
void crew_repair_places(void) {
    int k, r, o;
    g_set.repair_wheels = g_set.repair_used = 0;
    for (k = 0; k < g_set.nrepair; k++) {
        const char *who = g_set.repair_who[k];
        const float *p = g_set.repair_line[k];
        Role *ro = 0;
        for (r = 0; r < g_set.nroles && !ro; r++) {
            if (strcasecmp(g_set.role[r].name, who) == 0) ro = &g_set.role[r];
        }
        /* (a new wheel as Carry= names it) */
        o = crew_obj_of(who);
        if (ro || o >= 4) g_set.repair_used |= 1u << k;
        if (ro) {
            ro->repair_placed = 1;
            ro->repair_place[0] = p[0];
            ro->repair_place[1] = p[1];
            crew_say("pitcrew: set %s: RepairPlace=%s: in a stop that repairs the car, %.2f m along the car "
                     "(towards its front), %.2f m out from it", g_set.name, ro->name, p[0], p[1]);
        } else if (o >= 4) {
            g_set.repair_wheels |= 1u << (o & 3);
            g_set.repair_wheel[o & 3][0] = p[0];
            g_set.repair_wheel[o & 3][1] = p[1];
            crew_say("pitcrew: set %s: RepairPlace=%s: in a stop that repairs the car, that new wheel laid down %.2f m "
                     "along the car (towards its front), %.2f m out from it", g_set.name, who, p[0], p[1]);
        } else {
            crew_say("pitcrew: set %s: RepairPlace=%s: no man of the set by that Name, nor a new wheel (nFL, nFR, "
                     "nRL, nRR): skipped", g_set.name, who);
        }
    }
}

/* A man of the set's place (crew_frame.c anchor_delta: a_real, the set's frame, x on the clips' car's left, z to its
   front) in a stop that repairs the car (JobStop.level, crew_jobs.c jobs_view): moved by his RepairPlace=, along the
   car and out on the side his anchor's place is (a_ref; at the car's middle, its left). */
void crew_repair_shift(const Inst *in, const Role *ro, const float a_ref[3], float a_real[3]) {
    if (!ro->repair_placed || in->job.level <= 0) return;
    a_real[2] += ro->repair_place[0];
    a_real[0] += (a_ref[0] < 0 ? -1.0f : 1.0f) * ro->repair_place[1];
}

/* A new wheel's RepairPlace= in this stop (o: OBJS' index, the set's wheel): 1 in a stop that repairs the car, with
   its move in the set's frame (move[0] across, out on its hub's side; move[1] along, towards the car's front). */
int crew_repair_wheel(const Inst *in, int o, float move[2]) {
    int w = o & 3;
    if (o < 4 || in->job.level <= 0 || !((g_set.repair_wheels >> w) & 1u)) return 0;
    move[0] = (g_set.hub[w][0] < 0 ? -1.0f : 1.0f) * g_set.repair_wheel[w][1];
    move[1] = g_set.repair_wheel[w][0];
    return 1;
}

/* RepairPlace= in the journal at a repair's service start: the men and the new wheels it places in this stop. */
void crew_repair_said(const Inst *in, int slot) {
    char list[REPAIR_LINES * 34];
    size_t n = 0;
    int k;
    if (in->job.level <= 0) return;
    list[0] = 0;
    for (k = 0; k < g_set.nrepair; k++) {
        if (((g_set.repair_used >> k) & 1u) && n < sizeof(list))
            n += (size_t)snprintf(list + n, sizeof(list) - n, "%s%s", n ? ", " : "", g_set.repair_who[k]);
    }
    if (list[0]) crew_say("pitcrew: crew %d: a stop that repairs the car: RepairPlace= read for %s", slot, list);
}

/* After a set's roles are read (crew_load.c set_load): a set of Mods/PitCrew's own men of the families its Complete=
   names left out (the pack's take their place), and the families the pack's set lends it (complete). A set of the
   pack itself borrows nothing. */
void crew_complete_roles(void) {
    unsigned have = 0, named = g_set.complete_list;
    char said[160], left[160];
    int r, n = 0;
    g_set.complete = 0;
    if (!g_set.mod) {
        if (named || g_set.complete_missing)
            crew_say("pitcrew: set %s: Complete= is a key of a set of Mods/" MODFS_PIT_CREW ": not read for a set of "
                     "the port's pack", g_set.name);
        if (g_set.stop_gestures)
            crew_say("pitcrew: set %s: StopLength= is a key of a set of Mods/" MODFS_PIT_CREW ": not read for a set of "
                     "the port's pack (its gestures make its stops already)", g_set.name);
        g_set.stop_gestures = 0;
        lent_places_said();
        g_set.lent_placed = 0;
        return;
    }
    for (r = 0; r < g_set.nroles; r++) {
        Role *ro = &g_set.role[r];
        unsigned fam = 1u << crew_family_of(ro->kind);
        if (named & fam) {
            hold_free(ro);
            continue;
        }
        have |= fam;
        if (n != r) g_set.role[n] = *ro;
        n++;
    }
    families_said(named, left, sizeof(left));
    g_set.complete = named | (g_set.complete_missing ? CREW_FAMILIES_ALL & ~have : 0u);
    families_said(g_set.complete, said, sizeof(said));
    if (g_set.complete)
        crew_say("pitcrew: set %s: Complete=: the pack's men of its kind complete it: %s (%d of its own men left "
                 "out: %s)", g_set.name, said, g_set.nroles - n, named ? left : "none");
    g_set.nroles = n;
    lent_places_said();
}

/* ---- the sets of Mods/PitCrew loaded ---- */

/* A kind folder's car kind (Set.mod: 1 GT, 2 F1, 3 NASCAR): a set without its own [Set] Kind takes it. */
int crew_mod_kind(int mod) {
    return mod == 2 ? CAR_OPEN : mod == 3 ? CAR_STOCK : CAR_CLOSED;
}

/* The pack's set a car of this kind takes (the rule before the mods: the first by name of its kind, a stock car without
   a stock-car set the closed cars', else the first by name), -1 when the pack has none. */
static int pack_set_for(int kind) {
    int k, first = -1;
    for (k = 0; k < g_nsets; k++) {
        if (!g_crew_sets[k].loaded || g_crew_sets[k].mod) continue;
        if (first < 0) first = k;
        if (kind >= 0 && g_crew_sets[k].kind == kind) return k;
    }
    if (kind == CAR_STOCK) return pack_set_for(CAR_CLOSED);
    return first;
}

/* The set of Mods/PitCrew for this kind (its [Set] Kind, else its folder's), -1 none. */
static int mod_set_of(int kind) {
    int k;
    for (k = 0; kind >= 0 && k < g_nsets; k++) {
        if (g_crew_sets[k].loaded && g_crew_sets[k].mod && g_crew_sets[k].kind == kind) return k;
    }
    return -1;
}

/* The set a car of this kind takes (1 open, 0 closed, 2 a stock car, -1 unknown): the set of Mods/PitCrew of its own
   kind; else the pack's set it would take without the mods, or the set of Mods/PitCrew that replaces it (the mod of
   that set's kind: the pack's GT set serves every car, so a GT mod does). Without a set in the pack: the mods alone (a
   stock car without its own: the closed cars'), else the first. */
int set_for(int kind) {
    int m = mod_set_of(kind), b;
    if (m >= 0) return m;
    b = pack_set_for(kind);
    if (b >= 0) {
        m = mod_set_of(g_crew_sets[b].kind);
        return m >= 0 ? m : b;
    }
    if (kind == CAR_STOCK && (m = mod_set_of(CAR_CLOSED)) >= 0) return m;
    return 0;
}

/* The set a stop's length is made from (~Pit Crew Sets The Minimum Stop): the pack's, so that a set dropped into
   Mods/PitCrew changes no stop (the same race with or without it); the set of Mods/PitCrew the car takes when it asks
   for it ([Set] StopLength=Gestures: its gestures at their own speed, the stop as long as they take, the player's and
   the AI's alike; online too, never shorter than the pack's then: crew_min_stop). -1 without a set in the pack (the
   game's times). */
int crew_min_stop_set(int kind) {
    int s = set_for(kind);
    if (s >= 0 && s < g_nsets && g_crew_sets[s].loaded && g_crew_sets[s].mod && g_crew_sets[s].stop_gestures) return s;
    return pack_set_for(kind);
}

/* The pack's set a car of this kind takes (pack_set_for), -1 none: the online floor of a stop (crew_min_stop). */
int crew_pack_set(int kind) {
    return pack_set_for(kind);
}

/* The men lent to the set a stop's length is made from (crew_min_stop_set's s): its mate's set (the pack's) and those
   of its roles that complete it (roles, bit per role); -1 none (a set of the pack, or a mod's without Complete=). */
int crew_stop_mate(int s, unsigned *roles) {
    int b = crew_mods_mate(s);
    *roles = b >= 0 ? crew_lent_roles(b, g_crew_sets[s].complete) : 0u;
    return b;
}

/* The roles of set b whose family is in families (bit per role). */
unsigned crew_lent_roles(int b, unsigned families) {
    unsigned mask = 0;
    int r;
    for (r = 0; b >= 0 && r < g_crew_sets[b].nroles; r++) {
        if ((families >> crew_family_of(g_crew_sets[b].role[r].kind)) & 1u) mask |= 1u << r;
    }
    return mask;
}

/* The set whose men complete set s (crew.c: its mate instance): the pack's set of s's kind when s is a set of
   Mods/PitCrew with a Complete= and that set has men of those families; -1 none. */
int crew_mods_mate(int s) {
    const Set *S;
    int b;
    if (s < 0 || s >= g_nsets) return -1;
    S = &g_crew_sets[s];
    if (!S->loaded || !S->mod || !S->complete) return -1;
    b = pack_set_for(S->kind);
    return b >= 0 && crew_lent_roles(b, S->complete) ? b : -1;
}

/* A kind folder of Mods/PitCrew's pack (modfs.h modfs_pit_crew) loaded into the next slot; the journal says what it
   replaces and what completes it, or why it is left out (the pack's set of its kind serves it then). */
static void mod_load(int k) {
    char base[PATH_CAP], name[128], said[160];
    const char *kind = modfs_crew_kind(k);
    int s, b, m, lent;
    if (!modfs_pit_crew(k, name, sizeof(name), base, sizeof(base))) return;
    if (g_nsets >= SETS_MAX) {
        crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: not loaded: %d sets already", kind, name, SETS_MAX);
        return;
    }
    s = g_nsets;
    g_cur = &g_crew_sets[s];
    if (!set_load(base, name, 1 + k)) {
        crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: not loaded (above): the port's own crew serves its cars",
                 kind, name);
        return;
    }
    g_nsets++;
    m = mod_set_of(g_crew_sets[s].kind);
    b = pack_set_for(g_crew_sets[s].kind);
    if (m != s) {
        crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: a set of its kind is loaded before it (%s): left out", kind,
                 name, g_crew_sets[m].name);
        free_set();
        g_nsets--;
        return;
    }
    lent = crew_mods_mate(s) >= 0 ? __builtin_popcount(crew_lent_roles(b, g_crew_sets[s].complete)) : 0;
    families_said(lent ? g_crew_sets[s].complete : 0u, said, sizeof(said));
    crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: set %s for the %s, in place of the pack's %s; completed by the "
             "pack's men: %s (%d men)", kind, name, g_crew_sets[s].name, crew_kind_words(g_crew_sets[s].kind),
             b >= 0 ? g_crew_sets[b].name : "(none)", said, lent);
    /* (online every machine makes its own cars' stops from its own set: the journal says which one it has) */
    crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: set %s, version %s", kind, name, g_crew_sets[s].name,
             g_crew_sets[s].version[0] ? g_crew_sets[s].version : "(no Version line)");
    if (g_crew_sets[s].stop_gestures)
        crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: StopLength=Gestures: its stops as long as its men's gestures "
                 "(with ~Pit Crew Sets The Minimum Stop); online never shorter than the pack's %s makes them", kind, name,
                 b >= 0 ? g_crew_sets[b].name : "(none)");
}

/* At the track's load, after the pack's sets (crew_load.c crew_load): the sets of Mods/PitCrew, one per kind folder. */
void crew_mods_load(void) {
    int k;
    for (k = 0; k < MODFS_CREW_KINDS; k++) mod_load(k);
    g_cur = &g_crew_sets[0];
}

/* ---- a kind's pack as a network session compares it (crew.h crew_pack_id) ---- */

/* A set's crew.ini's [Set] Version= (its last one, its printable characters, as crew_load.c reads it), "" without. */
static void pack_version(const char *base, char *out, size_t cap) {
    char ini[PATH_CAP + 16], *p, *next;
    uint8_t *text = 0;
    size_t size = 0;
    int in_set = 0;
    out[0] = 0;
    if (!find_ci(base, "crew.ini", ini, sizeof(ini))) snprintf(ini, sizeof(ini), "%s/crew.ini", base);
    if (!read_file(ini, &text, &size) || !text) return;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    for (p = (char *)text; p && *p; p = next) {
        char *line, *eq, *v;
        size_t n = 0;
        next = strchr(p, '\n');
        if (next) *next++ = 0;
        line = str_trim(p);
        if (!line[0] || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            in_set = strncasecmp(line, "[Set]", 5) == 0;
            continue;
        }
        eq = strchr(line, '=');
        if (!in_set || !eq) continue;
        *eq = 0;
        if (strcasecmp(str_trim(line), "Version") != 0) continue;
        for (v = str_trim(eq + 1); *v && n + 1 < cap; v++) {
            if (*v >= 0x20 && *v < 0x7f) out[n++] = *v;
        }
        out[n] = 0;
    }
    free(text);
}

int crew_pack_id(int k, CrewPackId *out) {
    char base[PATH_CAP], name[256];
    memset(out, 0, sizeof(*out));
    if (!modfs_pit_crew(k, name, sizeof(name), base, sizeof(base))) return 0;
    str_copy(out->name, sizeof(out->name), name);
    pack_version(base, out->version, sizeof(out->version));
    if (modfs_pit_crew_print(k, out->print) < 0)
        crew_say("pitcrew: Mods/" MODFS_PIT_CREW "/%s/%s: a file of it could not be read whole: its print is made of what "
                 "was read", modfs_crew_kind(k), name);
    return 1;
}
