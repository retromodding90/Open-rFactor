/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The effects a track places (track_fx.h): the port's own design. */
#include "track_fx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "common.h"
#include "glview.h"
#include "particles.h"
#include "port.h"
#include "scalar.h"
#include "track.h"

typedef struct FxKind {
    char name[48];
    int rx; /* its reaction (particles.h) */
} FxKind;

typedef struct FxPlace {
    float pos[3], vel[3];
    float rate, spread, intensity, reach2;
    float due; /* puffs owed: the rate x the time near, its whole ones emitted */
    int kind;
} FxPlace;

static FxKind *g_kind;
static FxPlace *g_place;
static int g_kind_n, g_kind_cap, g_place_n, g_place_cap, g_refused;
/* The port's own draws (never the game's tables): where a puff starts in its disc, its velocity's spread. */
static unsigned g_seq = 0x2F6B4E19u;

void trackfx_reset(void) {
    free(g_kind);
    free(g_place);
    g_kind = 0;
    g_place = 0;
    g_kind_n = g_kind_cap = g_place_n = g_place_cap = g_refused = 0;
}

int trackfx_kind(const char *name, const char *reaction) {
    PartReaction rx;
    FxKind *k;
    int id;
    if (!port_on(PORT_TRACK_EFFECTS)) return 0;
    g_refused++;
    if (!name || !name[0] || !reaction || !particles_parse(reaction, &rx)) return 0;
    /* A smoke's kind that no car takes by itself (the global ones are whitesmoke, blacksmoke and flames). */
    if (rx.type != TERRAIN_FX_DUST && rx.type != TERRAIN_FX_DIRT && rx.type != TERRAIN_FX_TIRESMOKE) return 0;
    rx.block = -1;
    id = particles_add_own(&rx);
    if (id < 0 || !LIST_ROOM(g_kind, g_kind_cap, g_kind_n + 1)) return 0;
    g_refused--;
    k = &g_kind[g_kind_n++];
    str_copy(k->name, sizeof(k->name), name);
    k->rx = id;
    return 1;
}

int trackfx_place(const char *kind, const float pos[3], float rate, const float vel[3], float spread, float intensity,
                  float reach) {
    FxPlace *f;
    int i, k = -1;
    if (!port_on(PORT_TRACK_EFFECTS)) return 0;
    for (i = 0; i < g_kind_n; i++) {
        if (strcasecmp(g_kind[i].name, kind) == 0) k = i;
    }
    if (k < 0 || !(rate > 0.0f) || !(reach > 0.0f) || !LIST_ROOM(g_place, g_place_cap, g_place_n + 1)) {
        g_refused++;
        return 0;
    }
    f = &g_place[g_place_n++];
    memset(f, 0, sizeof(*f));
    memcpy(f->pos, pos, sizeof(f->pos));
    memcpy(f->vel, vel, sizeof(f->vel));
    f->rate = rate;
    f->spread = spread > 0.0f ? spread : 0.0f;
    f->intensity = intensity > 0.0f ? intensity : 1.0f;
    f->reach2 = reach * reach;
    f->kind = k;
    return 1;
}

/* One puff of place f: within spread metres of its place across (its x and z each), its velocity a tenth of it apart
   either way. */
static void puff(const FxPlace *f, double t) {
    float p[3], v[3];
    int k;
    for (k = 0; k < 3; k++) {
        float a = 2.0f * xorshift_unit(&g_seq) - 1.0f;
        p[k] = f->pos[k] + (k == 1 ? 0.0f : f->spread * a);
        v[k] = f->vel[k] * (0.9f + 0.2f * xorshift_unit(&g_seq));
    }
    particles_smoke(g_kind[f->kind].rx, t, p, v, f->intensity, 1.0f, 1, PART_FLOW_NONE);
}

void trackfx_log(void) {
    char line[160];
    if (!g_kind_n && !g_place_n && !g_refused) return;
    snprintf(line, sizeof(line), "track effects: %d kinds, %d places, %d lines not kept (~Track Effects)", g_kind_n,
             g_place_n, g_refused);
    glview_log(line);
}

void trackfx_frame(float dt, double t, const float eye[3]) {
    int i;
    if (!g_place_n || !eye || !(dt > 0.0f)) return;
    for (i = 0; i < g_place_n; i++) {
        FxPlace *f = &g_place[i];
        float d[3] = {f->pos[0] - eye[0], f->pos[1] - eye[1], f->pos[2] - eye[2]};
        int n = 0;
        if (d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > f->reach2) {
            f->due = 0.0f;
            continue;
        }
        f->due += f->rate * dt;
        /* At most a frame's worth of a second's puffs: a long frame does not fill the reserve at once. */
        while (f->due >= 1.0f && n++ < 64) {
            puff(f, t);
            f->due -= 1.0f;
        }
        if (f->due >= 1.0f) f->due = 0.0f;
    }
}
