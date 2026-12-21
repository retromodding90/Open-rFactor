/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The scene's lights as the game keeps them (omni.h): every Light= block of the SCN in its order, the live ones taken
   by the drawing, the sun's intensity. */
#include "omni.h"

#include "common.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* The scene's lights (spec_eclairage 1): every type kept, in the SCN's order (the game's list of the scene), as many as
   the scene gives (installed scenes have at most 70; a large scene's street lamps are thousands). */

typedef struct Light {
    char name[16];   /* upper case, 15 characters as the game keeps */
    int type;
    float pos[3];
    float range;
    float col[3];    /* colour x Intensity^2 (spec 3.2) */
    float intensity;
    int on;
    int moveable;
    float eye[3];    /* position in the current view's eye space (omni_view) */
    float dir[3];    /* a spot's direction, of length 1 (0 without) */
    float cos_half;  /* the cosine of half a spot's cone (Hotspot) */
} Light;

static Light *g_light;
static int g_count, g_cap, g_omni, g_live;
static unsigned g_epoch = 1;
static unsigned g_spot_epoch = 1;
static float g_sun_i = 1.0f;
static int g_sun_set;

/* The night lamps' state (spec 5): -1 at a session's start, then the last state all the lamps reached; the clock of
   the last frame it held; the threshold. */
static int g_night_state = -1;
static double g_night_since;
static float g_night_threshold = 0.825f;
static unsigned g_night_switches;

static void index_free(void);

void omni_clear(void) {
    index_free();
    free(g_light);
    g_light = 0;
    g_count = g_cap = g_omni = g_live = 0;
    g_sun_i = 1.0f;
    g_sun_set = 0;
    g_epoch++;
    g_spot_epoch++;
    g_night_state = -1;
    g_night_switches = 0;
}

static void set_on(Light *l, int on) {
    on = on != 0;
    if (l->on == on) return;
    l->on = on;
    if (l->type == OMNI_OMNI) {
        g_live += on ? 1 : -1;
        g_epoch++;
    }
    if (l->type == OMNI_SPOT) g_spot_epoch++;
}

/* A spot's direction made of length 1 and the cosine of half its cone (spec 3.4: Hotspot, degrees, the whole cone's
   angle). */
static void spot_shape(Light *l, const float dir[3], float hotspot) {
    float len = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    int k;
    for (k = 0; k < 3; k++) l->dir[k] = len > 0.0f ? dir[k] / len : 0.0f;
    l->cos_half = cosf(hotspot * 0.5f * 0.017453293f);
}

void omni_scene_light(const OmniSceneLight *d) {
    Light *l;
    int k, type = d->type;
    float intensity = d->intensity;
    if (type != OMNI_DIRECTIONAL && type != OMNI_OMNI && type != OMNI_VOLUME && type != OMNI_SPOT) return;
    if (type == OMNI_DIRECTIONAL && !g_sun_set) {
        /* The first directional takes the scene's default one's place: the time of day drives it and the materials take
           its intensity (spec 1.1, 7). */
        g_sun_i = intensity;
        g_sun_set = 1;
    }
    if (!LIST_ROOM(g_light, g_cap, g_count + 1)) return;
    index_free();
    l = &g_light[g_count++];
    memset(l, 0, sizeof(*l));
    str_copy(l->name, sizeof(l->name), d->name);
    for (k = 0; l->name[k]; k++) l->name[k] = (char)toupper((unsigned char)l->name[k]);
    l->type = type;
    for (k = 0; k < 3; k++) {
        l->pos[k] = d->pos[k];
        /* The colour already x its intensity, then once more. */
        l->col[k] = d->color[k] * intensity * intensity;
    }
    l->range = d->range;
    l->intensity = intensity;
    l->moveable = d->moveable != 0;
    if (type == OMNI_SPOT) spot_shape(l, d->dir, d->hotspot);
    if (type == OMNI_OMNI) g_omni++;
    set_on(l, d->active);
    g_epoch++;
    g_spot_epoch++;
}

int omni_take(const char *name) {
    static const int order[2] = {OMNI_DIRECTIONAL, OMNI_OMNI};
    char up[64];
    int i, t;
    str_copy(up, sizeof(up), name ? name : "");
    for (i = 0; up[i]; i++) up[i] = (char)toupper((unsigned char)up[i]);
    for (t = 0; t < 2; t++) {
        for (i = 0; i < g_count; i++) {
            Light *l = &g_light[i];
            if (l->type != order[t] || strcmp(l->name, up) != 0) continue;
            if (l->type != OMNI_OMNI) return 0;
            set_on(l, 0);
            index_free();
            g_omni--;
            memmove(l, l + 1, (size_t)(g_count - i - 1) * sizeof(Light));
            g_count--;
            g_epoch++;
            return 1;
        }
    }
    return 0;
}

float omni_sun_intensity(void) {
    return g_sun_i;
}

int omni_count(void) {
    return g_omni;
}

int omni_live(void) {
    return g_live;
}

unsigned omni_epoch(void) {
    return g_epoch;
}

/* ---- The lights near a place ---- */

/* The index the lights near a place are found with (omni_index): the plan cut into cells, each light in the cells its
   sphere's square reaches; a light reaching over more than OMNI_SPAN cells a side is in the list looked at always; the
   night lamps by name. Made on the loading thread once the scene's lights are all read, read only afterwards (the
   regions' builders read it at the same time as the main thread). */
#define OMNI_CELL 64.0f
#define OMNI_SPAN 16
/* Places and reaches the cells' numbers hold (int), larger ones looked at one by one */
#define OMNI_FAR 1.0e8f
#define OMNI_WIDE (OMNI_CELL * OMNI_SPAN)

typedef struct CellEntry {
    uint64_t cell;
    int id;
} CellEntry;

static struct {
    int made;
    CellEntry *e;
    int n, cap;
    int *wide;
    int wide_n, wide_cap;
    int *lamp; /* the night lamps by name, then the scene's order */
    int lamp_n;
    int *spot; /* the spots, in the scene's order (~Spot Lights) */
    int spot_n;
} g_ix;

static void index_free(void) {
    free(g_ix.e);
    free(g_ix.wide);
    free(g_ix.lamp);
    free(g_ix.spot);
    memset(&g_ix, 0, sizeof(g_ix));
    g_spot_epoch++;
}

static uint64_t light_cell_key(int x, int z) {
    return (uint64_t)(uint32_t)x << 32 | (uint32_t)z;
}

static int light_cell(float v) {
    return (int)floorf(v / OMNI_CELL);
}

static int cell_entry_order(const void *a, const void *b) {
    const CellEntry *x = a, *y = b;
    if (x->cell != y->cell) return x->cell < y->cell ? -1 : 1;
    return x->id - y->id;
}

static int is_lamp(const Light *l) {
    return strncmp(l->name, "NIGHTLIGHT", 10) == 0;
}

static int lamp_order(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b, c = strcmp(g_light[x].name, g_light[y].name);
    return c ? c : x - y;
}

/* One light in the cells its sphere's square reaches, or in the list looked at always: one reaching over more than
   OMNI_SPAN cells, one beyond the cells' numbers, one whose Range is below 0 (touches squares it: it may reach any
   cell). 0 short of room. */
static int index_light(int i) {
    const Light *l = &g_light[i];
    float reach = l->range;
    int x0, x1, z0, z1, x, z;
    if (!(reach >= 0.0f && reach < OMNI_WIDE && fabsf(l->pos[0]) < OMNI_FAR && fabsf(l->pos[2]) < OMNI_FAR)) {
        if (!LIST_ROOM(g_ix.wide, g_ix.wide_cap, g_ix.wide_n + 1)) return 0;
        g_ix.wide[g_ix.wide_n++] = i;
        return 1;
    }
    x0 = light_cell(l->pos[0] - reach);
    x1 = light_cell(l->pos[0] + reach);
    z0 = light_cell(l->pos[2] - reach);
    z1 = light_cell(l->pos[2] + reach);
    for (z = z0; z <= z1; z++) {
        for (x = x0; x <= x1; x++) {
            if (!LIST_ROOM(g_ix.e, g_ix.cap, g_ix.n + 1)) return 0;
            g_ix.e[g_ix.n].cell = light_cell_key(x, z);
            g_ix.e[g_ix.n++].id = i;
        }
    }
    return 1;
}

void omni_index(void) {
    int i, ok = 1;
    if (g_ix.made) return;
    index_free();
    for (i = 0; ok && i < g_count; i++) {
        if (g_light[i].type == OMNI_OMNI) ok = index_light(i);
    }
    g_ix.lamp = malloc((size_t)(g_count ? g_count : 1) * sizeof(int));
    g_ix.spot = malloc((size_t)(g_count ? g_count : 1) * sizeof(int));
    if (!ok || !g_ix.lamp || !g_ix.spot) {
        /* Short of room: the lights are looked at one by one, as without an index. */
        index_free();
        return;
    }
    qsort(g_ix.e, (size_t)g_ix.n, sizeof(CellEntry), cell_entry_order);
    for (i = 0; i < g_count; i++) {
        if (is_lamp(&g_light[i])) g_ix.lamp[g_ix.lamp_n++] = i;
        if (g_light[i].type == OMNI_SPOT) g_ix.spot[g_ix.spot_n++] = i;
    }
    qsort(g_ix.lamp, (size_t)g_ix.lamp_n, sizeof(int), lamp_order);
    g_ix.made = 1;
    g_spot_epoch++;
}

static int touches(const Light *l, const float c[3], float r, float *d2_out) {
    float d2 = 0.0f, s = l->range + r;
    int k;
    for (k = 0; k < 3; k++) {
        float x = l->pos[k] - c[k];
        d2 += x * x;
    }
    *d2_out = d2;
    return s * s >= d2;
}

static int add_id(int **ids, int *cap, int n, int id) {
    if (!LIST_ROOM(*ids, *cap, n + 1)) return -1;
    (*ids)[n] = id;
    return n + 1;
}

static int id_order(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

/* The first entry of a cell (g_ix.n when it has none). */
static int cell_first(uint64_t cell) {
    int lo = 0, hi = g_ix.n;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (g_ix.e[mid].cell < cell) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

/* The omni lights whose sphere touches (c, r) whatever their state: all of them, in the scene's order, into *ids (grown
   as needed); their count, -1 short of room. Through the index's cells when it is made and the sphere reaches fewer
   cells than there are lights, else every light looked at; the same lights either way. */
static int touching(const float c[3], float r, int **ids, int *cap) {
    /* The cells of the sphere's square and a metre more (the cells' bounds rounded as the lights' were). */
    float reach = (r > 0.0f ? r : 0.0f) + 1.0f, d2;
    int x0 = 0, x1 = 0, z0 = 0, z1 = 0, n = 0, i, x, z, k, by_cell;
    by_cell = g_ix.made && reach < OMNI_FAR && fabsf(c[0]) < OMNI_FAR && fabsf(c[2]) < OMNI_FAR;
    if (by_cell) {
        x0 = light_cell(c[0] - reach);
        x1 = light_cell(c[0] + reach);
        z0 = light_cell(c[2] - reach);
        z1 = light_cell(c[2] + reach);
        by_cell = (double)(x1 - x0 + 1) * (double)(z1 - z0 + 1) <= (double)g_omni;
    }
    if (!by_cell) {
        for (i = 0; i < g_count && n >= 0; i++) {
            if (g_light[i].type == OMNI_OMNI && touches(&g_light[i], c, r, &d2)) n = add_id(ids, cap, n, i);
        }
        return n;
    }
    for (z = z0; z <= z1 && n >= 0; z++) {
        for (x = x0; x <= x1 && n >= 0; x++) {
            uint64_t cell = light_cell_key(x, z);
            for (k = cell_first(cell); k < g_ix.n && g_ix.e[k].cell == cell && n >= 0; k++) {
                if (touches(&g_light[g_ix.e[k].id], c, r, &d2)) n = add_id(ids, cap, n, g_ix.e[k].id);
            }
        }
    }
    for (k = 0; k < g_ix.wide_n && n >= 0; k++) {
        if (touches(&g_light[g_ix.wide[k]], c, r, &d2)) n = add_id(ids, cap, n, g_ix.wide[k]);
    }
    if (n <= 1) return n;
    /* A light in several cells of the square was found in each: in the scene's order, once. */
    qsort(*ids, (size_t)n, sizeof(int), id_order);
    for (i = k = 1; i < n; i++) {
        if ((*ids)[i] != (*ids)[k - 1]) (*ids)[k++] = (*ids)[i];
    }
    return k;
}

/* The game's pick among the lights on that touch a sphere, given in the scene's order (spec 2.2): six or fewer, all of
   them in that order; more, the six nearest the centre (the game's qsort leaves equal distances in no given order:
   here those given first come first), a Moveable light 1e6 further (squared). */
typedef struct NearLight {
    float d2;
    int id;
} NearLight;

typedef struct LightPick {
    int seen, n;
    int first[OMNI_LIST];
    NearLight best[OMNI_LIST];
} LightPick;

static void pick_light(LightPick *p, int id, const float c[3]) {
    const Light *l = &g_light[id];
    float d2 = 0.0f;
    int k, at;
    for (k = 0; k < 3; k++) {
        float x = l->pos[k] - c[k];
        d2 += x * x;
    }
    if (l->moveable) d2 += 1000000.0f;
    if (p->seen < OMNI_LIST) p->first[p->seen] = id;
    p->seen++;
    for (at = p->n; at > 0 && p->best[at - 1].d2 > d2; at--) {
    }
    if (at >= OMNI_LIST) return;
    for (k = p->n < OMNI_LIST ? p->n : OMNI_LIST - 1; k > at; k--) p->best[k] = p->best[k - 1];
    p->best[at].d2 = d2;
    p->best[at].id = id;
    if (p->n < OMNI_LIST) p->n++;
}

static void pick_lights_end(const LightPick *p, OmniList *out) {
    int i;
    out->n = p->seen > OMNI_LIST ? OMNI_LIST : p->seen;
    for (i = 0; i < out->n; i++) out->id[i] = p->seen > OMNI_LIST ? p->best[i].id : p->first[i];
}

void omni_list_for(const float c[3], float r, OmniList *out) {
    /* The main thread's (the views' moving objects): its candidates kept from call to call. */
    static int *ids;
    static int cap;
    LightPick p = {0};
    int i, n;
    out->n = 0;
    if (!g_live) return;
    n = touching(c, r, &ids, &cap);
    for (i = 0; i < n; i++) {
        if (g_light[ids[i]].on) pick_light(&p, ids[i], c);
    }
    pick_lights_end(&p, out);
}

int omni_candidates(const float c[3], float r, int **ids, int *cap) {
    return touching(c, r, ids, cap);
}

void omni_list_from(const int *cand, int n, const float c[3], OmniList *out) {
    LightPick p = {0};
    int i;
    out->n = 0;
    if (!g_live) return;
    for (i = 0; i < n; i++) {
        if (g_light[cand[i]].on) pick_light(&p, cand[i], c);
    }
    pick_lights_end(&p, out);
}

void omni_view(const float v[16]) {
    int i;
    for (i = 0; i < g_count; i++) {
        Light *l = &g_light[i];
        int k;
        if (l->type != OMNI_OMNI) continue;
        for (k = 0; k < 3; k++) l->eye[k] = v[k] * l->pos[0] + v[4 + k] * l->pos[1] + v[8 + k] * l->pos[2] + v[12 + k];
    }
}

void omni_params(const OmniList *list, GfxMatParams *m) {
    int i, n = list ? list->n : 0;
    memset(m->op, 0, sizeof(m->op));
    memset(m->oc, 0, sizeof(m->oc));
    m->on = 0.0f;
    for (i = 0; i < n && i < OMNI_LIST; i++) {
        const Light *l = &g_light[list->id[i]];
        m->op[i][0] = l->eye[0];
        m->op[i][1] = l->eye[1];
        m->op[i][2] = l->eye[2];
        m->op[i][3] = l->range * l->range;
        m->oc[i][0] = l->col[0];
        m->oc[i][1] = l->col[1];
        m->oc[i][2] = l->col[2];
        m->oc[i][3] = l->range > 0.0f ? 1.0f / l->range : 0.0f;
    }
    m->on = (float)(n < OMNI_LIST ? n : OMNI_LIST);
}

/* The registers a mod's shader with OmniLight constants reads (spec_eclairage 3.2): per light of the list (n at most 6),
   pos[i] = (world position, range^2), col[i] = (colour x Intensity^2, 1 / range). Returns n. */
int omni_registers(const OmniList *list, float pos[][4], float col[][4]) {
    int i, n = list ? list->n : 0;
    if (n > OMNI_LIST) n = OMNI_LIST;
    for (i = 0; i < n; i++) {
        const Light *l = &g_light[list->id[i]];
        pos[i][0] = l->pos[0];
        pos[i][1] = l->pos[1];
        pos[i][2] = l->pos[2];
        pos[i][3] = l->range * l->range;
        col[i][0] = l->col[0];
        col[i][1] = l->col[1];
        col[i][2] = l->col[2];
        col[i][3] = l->range > 0.0f ? 1.0f / l->range : 0.0f;
    }
    return n;
}

/* ---- the night lamps (spec 5) ---- */

void omni_session_start(float threshold) {
    g_night_state = -1;
    /* The game's clock of the last steady state is -64 s at a session's start: every lamp is past its delay at once. */
    g_night_since = -1e9;
    g_night_threshold = threshold;
}

void omni_night_step(double t, float bright) {
    /* Delays by the lamp's rank among the lamps (rank mod 8), and the three flicker patterns of a lamp being lit:
       on over ]0, p3], off over ]p3, p2], on over ]p2, p1], off over ]p1, p0], on after p0 (seconds past its delay). */
    static const float k_delay[8] = {0.0f, 2.3f, 1.3f, 4.4f, 0.8f, 2.6f, 4.0f, 2.0f};
    static const float k_flick[3][5] = {{0.6f, 0.5f, 0.4f, 0.1f, 0.0f}, {0.65f, 0.5f, 0.35f, 0.05f, 0.0f}, {0.55f, 0.5f, 0.3f, 0.15f, 0.0f}};
    int want = g_night_threshold > bright, i, rank = 0, done = 1;
    double e;
    if (g_night_state == want) {
        g_night_since = t;
        return;
    }
    if (g_night_since < -1e8) g_night_since = t - 64.0;
    e = t - g_night_since;
    for (i = 0; i < g_count; i++) {
        Light *l = &g_light[i];
        float d;
        int on;
        if (!is_lamp(l)) continue;
        rank++;
        d = k_delay[rank % 8];
        if (!want) {
            /* Going out: each lamp after its delay. */
            if ((double)d >= e) {
                on = 1;
                done = 0;
            } else {
                on = 0;
            }
        } else {
            /* Lit: the patterns B, C, A, B... for the lamps 1, 2, 3, 4... (k_flick holds A, B, C). */
            const float *p = k_flick[rank % 3];
            if (e > (double)(p[0] + d)) {
                on = 1;
            } else {
                done = 0;
                if ((double)(p[1] + d) < e) on = 0;
                else if ((double)(p[2] + d) < e) on = 1;
                else if ((double)(p[3] + d) >= e) on = e > (double)(d + p[4]);
                else on = 0;
            }
        }
        if (on != l->on) g_night_switches++;
        set_on(l, on);
    }
    if (done) g_night_state = want;
}

int omni_glow_lamp(const char *instance) {
    char want[24];
    size_t len;
    int i, lo, hi;
    if (!instance) return -1;
    /* NIGHTLIGHT<suffix>GLOW shows the lamp NIGHTLIGHT<suffix> (names upper case, kept to 15 characters). */
    len = strlen(instance);
    if (len < 14 || len - 4 >= sizeof(want) || strncasecmp(instance, "NIGHTLIGHT", 10) != 0 ||
        strcasecmp(instance + len - 4, "GLOW") != 0) {
        return -1;
    }
    for (i = 0; i < (int)len - 4; i++) want[i] = (char)toupper((unsigned char)instance[i]);
    want[len - 4] = 0;
    if (!g_ix.made) {
        for (i = 0; i < g_count; i++) {
            if (is_lamp(&g_light[i]) && strcmp(g_light[i].name, want) == 0) return i;
        }
        return -1;
    }
    /* The first of that name in the scene's order (the lamps by name, then that order). */
    lo = 0;
    hi = g_ix.lamp_n;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (strcmp(g_light[g_ix.lamp[mid]].name, want) < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo < g_ix.lamp_n && strcmp(g_light[g_ix.lamp[lo]].name, want) == 0 ? g_ix.lamp[lo] : -1;
}

int omni_on(int light) {
    return light >= 0 && light < g_count && g_light[light].on;
}

int omni_spot_count(void) {
    return g_ix.made ? g_ix.spot_n : 0;
}

void omni_spot(int k, OmniSpot *out) {
    const Light *l = &g_light[g_ix.spot[k]];
    memcpy(out->pos, l->pos, sizeof(out->pos));
    memcpy(out->dir, l->dir, sizeof(out->dir));
    memcpy(out->col, l->col, sizeof(out->col));
    out->cos_half = l->cos_half;
    out->range = l->range;
    out->on = l->on;
}

unsigned omni_spot_epoch(void) {
    return g_spot_epoch;
}

void omni_status(char *out, size_t cap) {
    int i, lamps = 0, on = 0;
    for (i = 0; i < g_count; i++) {
        if (!is_lamp(&g_light[i])) continue;
        lamps++;
        on += g_light[i].on;
    }
    snprintf(out, cap, "lights: %d in the scene, %d omni (%d on), %d night lamps (%d on, %u switches, state %d, threshold %.3f), sun Intensity %.2f",
             g_count, g_omni, g_live, lamps, on, g_night_switches, g_night_state, g_night_threshold, g_sun_i);
}
