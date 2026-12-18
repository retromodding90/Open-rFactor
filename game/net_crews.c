/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The pit crews online (docs/MULTIPLAYER.md, "The pit crews online"; protocol 27): the session's animated crews shown on
   every machine when its server forces them (~MP Force Pit Crews), and the crew packs of Mods/PitCrew the same on
   every machine of a session, so that a stop lasts as long whoever makes it: the server names its own in its
   information, a client gives its packs' prints in its JOIN, and the server refuses another (NET_REFUSE_CREW). */

#include "net.h"

#include "common.h"
#include "crew.h"
#include "modfs.h"
#include "net_internal.h"
#include "port.h"
#include "porttext.h"

#include <stdio.h>
#include <string.h>

_Static_assert(NET_CREW_PACKS == MODFS_CREW_KINDS, "a crew pack of the session for each kind of Mods/PitCrew");
_Static_assert(NET_CREW_NAME_MAX == CREW_PACK_NAME_MAX && NET_CREW_VERSION_MAX == CREW_PACK_VERSION_MAX,
               "a crew pack's name and version travel whole");

/* The refusal of a client whose packs are not the server's (its failure page, porttext.c). */
#define CREW_REFUSAL "The server has another pit crew pack: update Open-rFactor."

static int g_forced;                     /* the session's crews shown on every machine (its server's choice) */
static CrewPackId g_own[NET_CREW_PACKS]; /* this machine's packs, read at its server's opening or its join's start */

int net_crews_forced(void) {
    return g_forced;
}

/* A print's first eight bytes in hexadecimal (the journal), "none" when it is all zero. */
static void print_text(const uint8_t print[32], char *out, size_t cap) {
    static const uint8_t k_zero[32];
    int b;
    if (memcmp(print, k_zero, 32) == 0) {
        str_copy(out, cap, "none");
        return;
    }
    out[0] = 0;
    for (b = 0; b < 8 && (size_t)(2 * b + 3) <= cap; b++) snprintf(out + 2 * b, cap - (size_t)(2 * b), "%02x", print[b]);
}

/* Packs in the journal's words: "GT <name> version <v> (<print>), F1 none, NASCAR none". */
static void packs_text(const CrewPackId packs[NET_CREW_PACKS], char *out, size_t cap) {
    size_t n = 0;
    int k;
    out[0] = 0;
    for (k = 0; k < NET_CREW_PACKS && n < cap; k++) {
        const CrewPackId *p = &packs[k];
        char hex[24];
        print_text(p->print, hex, sizeof(hex));
        if (!p->name[0])
            n += (size_t)snprintf(out + n, cap - n, "%s%s none", k ? ", " : "", modfs_crew_kind(k));
        else
            n += (size_t)snprintf(out + n, cap - n, "%s%s %s version %s (%s)", k ? ", " : "", modfs_crew_kind(k), p->name,
                                  p->version[0] ? p->version : "none", hex);
    }
}

/* This machine's packs read now (crew.h crew_pack_id: their files hashed) and said in the journal. */
static void own_read(void) {
    char line[400];
    int k;
    for (k = 0; k < NET_CREW_PACKS; k++) crew_pack_id(k, &g_own[k]);
    packs_text(g_own, line, sizeof(line));
    net_say("net: this machine's crew packs: %s", line);
}

void crews_host_start(void) {
    own_read();
    g_forced = port_on(PORT_MP_FORCE_PIT_CREWS);
    net_say("net: the session's pit crews: %s (this server's ~MP Force Pit Crews)",
            g_forced ? "shown on every machine" : "each player's choice");
}

void crews_join_start(void) {
    own_read();
    g_forced = 0;
}

void crews_si(NetServerInfo *s) {
    int k;
    s->crews_forced = (uint8_t)(g_forced != 0);
    for (k = 0; k < NET_CREW_PACKS; k++) {
        str_copy(s->crew[k].name, sizeof(s->crew[k].name), g_own[k].name);
        str_copy(s->crew[k].version, sizeof(s->crew[k].version), g_own[k].version);
        memcpy(s->crew[k].print, g_own[k].print, 32);
    }
}

void crews_join(NetJoin *j) {
    int k;
    for (k = 0; k < NET_CREW_PACKS; k++) memcpy(j->crew[k], g_own[k].print, 32);
}

int crews_join_ok(const PlatAddr *from, const NetJoin *j) {
    char a[64], theirs[24], mine[24];
    int k;
    for (k = 0; k < NET_CREW_PACKS; k++) {
        if (memcmp(j->crew[k], g_own[k].print, 32) == 0) continue;
        addr_text(from, a, sizeof(a));
        print_text(j->crew[k], theirs, sizeof(theirs));
        print_text(g_own[k].print, mine, sizeof(mine));
        net_say("net: %s's %s crew pack (%s) is not this server's (%s %s version %s)", a, modfs_crew_kind(k), theirs, mine,
                g_own[k].name[0] ? g_own[k].name : "none", g_own[k].version[0] ? g_own[k].version : "none");
        refuse(from, NET_REFUSE_CREW, CREW_REFUSAL);
        return 0;
    }
    return 1;
}

void crews_session(const NetServerInfo *si) {
    CrewPackId theirs[NET_CREW_PACKS];
    char line[400];
    int k;
    for (k = 0; k < NET_CREW_PACKS; k++) {
        str_copy(theirs[k].name, sizeof(theirs[k].name), si->crew[k].name);
        str_copy(theirs[k].version, sizeof(theirs[k].version), si->crew[k].version);
        memcpy(theirs[k].print, si->crew[k].print, 32);
    }
    packs_text(theirs, line, sizeof(line));
    net_say("net: the server's crew packs: %s", line);
    g_forced = si->crews_forced != 0;
    net_say("net: the session's pit crews: %s (the server's ~MP Force Pit Crews)",
            g_forced ? "shown on every machine" : "each player's choice");
    if (g_forced) show(port_tr("Pit crews: shown by the server"));
}
