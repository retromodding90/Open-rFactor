/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The track's textures by name, copied for the load thread (scenetex.h; PORTING "Models loaded without holding a
   frame"). The copy is an open-addressed table of the names whose texture is made (track_tex_known's rule), with a
   count per name: the main thread follows the table's changes index by index (a streamed track's regions come and go
   while the cars load: each change a name counted once more or once less, under the lock the load thread asks under),
   and makes it whole, outside the lock, only when the table moves or the copy fills up. */
#include "scenetex.h"
#include "track.h"
#include "common.h"
#include "glview.h"
#include "gmt.h"
#include "hash.h"
#include "hat.h"
#include "lights.h"
#include "loadlock.h"
#include "mas.h"
#include "matreg.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "shaders.h"
#include "shadows.h"
#include "sky.h"
#include "texanim.h"

#include <stdlib.h>
#include <string.h>

#include "track_internal.h"

/* A place of the copy: a name and how many made textures of the table bear it (0: none left, the name kept so that the
   names after it are still found; taken again by the same name). */
typedef struct NameSlot {
    char name[72];
    int count;
} NameSlot;

static struct {
    NameSlot *slot; /* [cap], cap a power of two; under LOCK_SCENE_NAMES */
    int cap, used;  /* used: the places with a name */
    /* per index of the table: the handle counted (0 none) and its place in the copy (-1 none) */
    unsigned *seen;
    int *at;
    int n, seen_cap;
    const void *tex, *names; /* the table the copy follows: its storage */
} S;

/* A texture of the table the copy takes: made, not a place held for a seen region's (TEX_HOLD). */
static int tex_made(unsigned tex) {
    return tex && (tex & 0xFF000000u) != TEX_HOLD;
}

/* The handle index i of the table counts for (0: none). */
static unsigned counted_tex(int i) {
    return tex_made(g_tex[i]) && g_tex_name[i][0] ? g_tex[i] : 0;
}

/* The name counted once more in `slot` (its place returned), its place taken when it has none. */
static int name_add(NameSlot *slot, int cap, int *used, const char *name) {
    unsigned at = fnv1a32_text(name) & (unsigned)(cap - 1);
    while (slot[at].name[0] && strcmp(slot[at].name, name) != 0) at = (at + 1) & (unsigned)(cap - 1);
    if (!slot[at].name[0]) {
        memcpy(slot[at].name, name, sizeof(slot[at].name));
        (*used)++;
    }
    slot[at].count++;
    return (int)at;
}

/* The copy made whole from the table (the track's load, its table moved, or the copy too full of names gone): built
   outside the lock, swapped under it. */
static void names_rebuild(void) {
    int i, cap = 64, used = 0, n = g_tex && g_tex_name ? g_tex_count : 0;
    NameSlot *slot, *old;
    unsigned *seen = 0;
    int *at = 0;
    while (cap < n * 2 + 64) cap *= 2;
    slot = calloc((size_t)cap, sizeof(*slot));
    if (n > 0) {
        seen = malloc((size_t)n * sizeof(*seen));
        at = malloc((size_t)n * sizeof(*at));
    }
    if (!slot || (n > 0 && (!seen || !at))) {
        free(slot);
        free(seen);
        free(at);
        return;
    }
    for (i = 0; i < n; i++) {
        seen[i] = counted_tex(i);
        at[i] = seen[i] ? name_add(slot, cap, &used, g_tex_name[i]) : -1;
    }
    load_lock(LOCK_SCENE_NAMES);
    old = S.slot;
    S.slot = slot;
    S.cap = cap;
    S.used = used;
    load_unlock(LOCK_SCENE_NAMES);
    free(old);
    free(S.seen);
    free(S.at);
    S.seen = seen;
    S.at = at;
    S.n = S.seen_cap = n;
    S.tex = g_tex;
    S.names = g_tex_name;
}

/* Room for the table's count in the per-index lists (new indices: nothing counted). 0 without the memory. */
static int indices_room(int n) {
    int cap = S.seen_cap, i;
    unsigned *seen;
    int *at;
    if (n <= cap) return 1;
    while (cap < n) cap = cap ? cap * 2 : 1024;
    if (!(seen = realloc(S.seen, (size_t)cap * sizeof(*seen)))) return 0;
    S.seen = seen;
    if (!(at = realloc(S.at, (size_t)cap * sizeof(*at)))) return 0;
    S.at = at;
    for (i = S.seen_cap; i < cap; i++) {
        S.seen[i] = 0;
        S.at[i] = -1;
    }
    S.seen_cap = cap;
    return 1;
}

void scenetex_refresh(void) {
    int i, full = 0;
    /* (a table moved or cut short: the track's load, its table grown; made whole) */
    if (!S.slot || S.tex != g_tex || S.names != g_tex_name || g_tex_count < S.n || !indices_room(g_tex_count)) {
        names_rebuild();
        return;
    }
    /* the indices whose handle changed since: their old name counted once less, their new one once more */
    load_lock(LOCK_SCENE_NAMES);
    for (i = 0; i < g_tex_count && !full; i++) {
        unsigned now = counted_tex(i);
        if (now == S.seen[i]) continue;
        if (S.used * 4 >= S.cap * 3) {
            full = 1;
            break;
        }
        if (S.at[i] >= 0) S.slot[S.at[i]].count--;
        S.at[i] = now ? name_add(S.slot, S.cap, &S.used, g_tex_name[i]) : -1;
        S.seen[i] = now;
    }
    S.n = g_tex_count;
    load_unlock(LOCK_SCENE_NAMES);
    if (full) names_rebuild();
}

int scenetex_known(const char *key) {
    int known = 0;
    if (!key || !key[0]) return 0;
    load_lock(LOCK_SCENE_NAMES);
    if (S.slot) {
        unsigned at = fnv1a32_text(key) & (unsigned)(S.cap - 1);
        while (S.slot[at].name[0]) {
            if (strcmp(S.slot[at].name, key) == 0) {
                known = S.slot[at].count > 0;
                break;
            }
            at = (at + 1) & (unsigned)(S.cap - 1);
        }
    }
    load_unlock(LOCK_SCENE_NAMES);
    return known;
}

void scenetex_free(void) {
    load_lock(LOCK_SCENE_NAMES);
    free(S.slot);
    S.slot = 0;
    S.cap = S.used = 0;
    load_unlock(LOCK_SCENE_NAMES);
    free(S.seen);
    free(S.at);
    S.seen = 0;
    S.at = 0;
    S.n = S.seen_cap = 0;
    S.tex = S.names = 0;
}
