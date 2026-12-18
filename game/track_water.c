/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* ~Standing Water (port.h; water.h): the puddles' map made from the ground, its roofs and horizon, its picture,
   and what the drawing reads of it. */
#include "track.h"
#include "cockpit.h"
#include "common.h"
#include "crew.h"
#include "hash.h"
#include "mat4.h"
#include "matreg.h"
#include "image.h"
#include "physics.h"
#include "prof.h"

#include "fsutil.h"
#include "gamerand.h"
#include "glview.h"
#include "gmt.h"
#include "hat.h"
#include "lights.h"
#include "loadbar.h"
#include "mas.h"
#include "modfs.h"
#include "objects.h"
#include "omni.h"
#include "occl.h"
#include "particles.h"
#include "plat.h"
#include "movie.h"
#include "nethash.h"
#include "port.h"
#include "rainfx.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "sky.h"
#include "spin.h"
#include "pylon.h"
#include "texanim.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* ---- ~Standing Water (port.h; water.h; PORTING "Standing water, puddles and aquaplaning (port choices)") ----
   The map is made from the game's ground (the HAT just built) over the AIW's corridor: each waypoint's quad to its next,
   from wp_pos across the widest of its road, far and collision widths plus 2 m (40 m at most), each side. A cell's
   centre in it takes the ground under it nearest the corridor's own height there (the quads' heights across, the
   ground's query of the AI's wheels, none higher than 3 m above it: a bridge over the track is not the track), and
   whether its material holds water. Kept in <cache>/ground/<scene>.wtr with the number its sources gave. */

#define WATER_SIDE_MARGIN 2.0f
#define WATER_SIDE_MAX 40.0f
#define WATER_QUERY_UP 3.0f

/* A material holds water when the game sounds it as a road or a kerb (Sound=dry, wet or rumble; a block without the key
   sounds dry): asphalt, concrete. Grass, dirt and gravel (and sand, which sounds as one of them) take the water in. The
   TDF's Resistance agrees but for the road's dusty edge (rged: Resistance 0, Sound=grass) and a few dirt paths. */
int water_paved(const TrackTerrain *t) {
    return t && (t->sound == TERRAIN_SOUND_DRY || t->sound == TERRAIN_SOUND_WET || t->sound == TERRAIN_SOUND_RUMBLE);
}

typedef struct WaterQuad {
    float x[4], z[4], y[4], lat[4];
    float wet[4]; /* ~Dry Line: each corner's waypoint's wet line (its latitude from wp_pos; 0 on the spots) */
} WaterQuad;

static float water_reach(float a, float b, float c) {
    float r = a > b ? a : b;
    if (c > r) r = c;
    r += WATER_SIDE_MARGIN;
    return r > WATER_SIDE_MAX ? WATER_SIDE_MAX : r;
}

/* The pit stalls and the garage spots join the corridor (their floors, the garages' roofs): a square of 12 m a side
   about each stall (PitPos), of 20 m about each garage spot (GarPos), at its height, taking a cell where no
   waypoint's quad does. Index past the waypoints: pit slot n, then garage slot n x GARAGE_SPOTS + spot. */
#define WATER_SPOTS (PIT_SLOTS + PIT_SLOTS * GARAGE_SPOTS)

static int water_spot(int i, WaterQuad *q) {
    const float *p;
    float h;
    int k;
    if (i < PIT_SLOTS) {
        if (i >= g_pit_count || !g_pit_valid[i]) return 0;
        p = g_pit[i];
        h = 6.0f;
    } else {
        int t = (i - PIT_SLOTS) / GARAGE_SPOTS, sp = (i - PIT_SLOTS) % GARAGE_SPOTS;
        if (t >= g_pit_count || !g_garage_valid[t][sp]) return 0;
        p = g_garage[t][sp];
        h = 10.0f;
    }
    for (k = 0; k < 4; k++) {
        q->x[k] = p[0] + (k == 1 || k == 2 ? h : -h);
        q->z[k] = p[2] + (k >= 2 ? h : -h);
        q->y[k] = p[1];
        q->lat[k] = 1000.0f;
        q->wet[k] = 0.0f;
    }
    return 1;
}

/* The point the corridor joins waypoint i to: its WP_PTRS next. A point of the path linked to itself has no way on: the
   file's following point then, when it lies on the path of the same branch within twice the AIW's waypointspan (its
   editor spaces a path's points by it; 10 m without the key): the points of a path follow each other in the file. Of
   the 140 AIW installed here (the 39 of the game's tracks and mods, RallyWorld's 100, Metropolitan Express) only
   Metropolitan Express's has such points: 4,255 of its 4,266, every link of its paths written one point back (point i's
   previous i - 2, its next i itself), so that its map had no corridor but its stalls' and garages' squares; every other
   AIW's points linked to themselves are off the path (its grid spots and stalls' points, wp_bitfields 1), left as they
   were. Also the count of such links taken (water_load's line). */
static int g_water_links;

static int water_next(int i) {
    int n = g_wp[i].next;
    if (n == i && !g_wp[i].nonpath && i + 1 < g_wp_count && !g_wp[i + 1].nonpath && g_wp[i + 1].branch == g_wp[i].branch) {
        float reach = 2.0f * (g_wp_span > 0.0f ? g_wp_span : 5.0f), dx = g_wp[i + 1].cx - g_wp[i].cx, dz = g_wp[i + 1].cz - g_wp[i].cz;
        if (dx * dx + dz * dz <= reach * reach) return i + 1;
    }
    return n;
}

/* Waypoint i's quad to its next (water_next): corners 0 its left edge, 1 its right, 2 the next one's right, 3 its left
   (wp_pos less or plus wp_perp times the reach); lat: each corner's latitude from its wp_pos. Past the waypoints, the
   spots'. */
static int water_quad(int i, WaterQuad *q) {
    const Wp *w[2];
    int k, j, nx;
    if (i >= g_wp_count) return i < g_wp_count + WATER_SPOTS ? water_spot(i - g_wp_count, q) : 0;
    if (i < 0) return 0;
    nx = water_next(i);
    if (nx < 0 || nx >= g_wp_count || nx == i) return 0;
    w[0] = &g_wp[i];
    w[1] = &g_wp[nx];
    for (j = 0; j < 2; j++) {
        const Wp *a = w[j];
        float l = water_reach(a->width_l, a->far_l, a->coll_l), r = water_reach(a->width_r, a->far_r, a->coll_r);
        float px = a->x - a->px * a->dry, py = a->y - a->py * a->dry, pz = a->z - a->pz * a->dry;
        int left = j == 0 ? 0 : 3, right = j == 0 ? 1 : 2;
        q->x[left] = px - a->px * l;
        q->y[left] = py - a->py * l;
        q->z[left] = pz - a->pz * l;
        q->lat[left] = -l;
        q->x[right] = px + a->px * r;
        q->y[right] = py + a->py * r;
        q->z[right] = pz + a->pz * r;
        q->lat[right] = r;
        q->wet[left] = q->wet[right] = a->wet;
    }
    for (k = 0; k < 4; k++) {
        if (!isfinite(q->x[k]) || !isfinite(q->z[k]) || !isfinite(q->y[k])) return 0;
    }
    /* a quad longer than 200 m (a jump of the path, a pit lane's link) is no corridor */
    {
        float dx = 0.5f * (q->x[2] + q->x[3] - q->x[0] - q->x[1]), dz = 0.5f * (q->z[2] + q->z[3] - q->z[0] - q->z[1]);
        if (dx * dx + dz * dz > 200.0f * 200.0f) return 0;
    }
    return 1;
}

/* ~Standing Water without the AIW's corridor (the user's request: "the water map on the tracks without a lap in their
   AIW"): when no quad of the AIW's path lies over the game's ground (no path; or a path of another scene: Metropolitan
   Express's AIW, whose 4,259 path points lie 0.8 to 4 km from any of its ground's triangles but at its stalls, and
   whose links all point back one point), the map is made over the ground itself: the triangles of the game's ground
   (the HAT, its HATTarget meshes) whose terrain is paved, the TDF's roads and kerbs (water_paved: what the drivers
   drive on), each cell whose centre lies in one, its height the triangle's there; with the stalls' and garages' squares
   as before; where its triangles lie over each other more than WATER_ROOF_CLEAR apart (a road under a deck, an
   underpass), the cell is left out: the map holds one ground a cell, and either level kept there would wall in the
   other (a deck's cells about the road under it made basins 3 m deep, the first met 1.4 m), so the water leaves the map
   there as at its edge. Nothing read from a name of the track: its own ground and TDF. Such a ground can be large (a
   town's streets: 3.76 km2 of paved triangles at Metropolitan Express, 15 million cells of 0.5 m): the map then takes
   larger cells, 1.25 times as wide at a time, until its tiles hold at most WATER_CELLS_MAX cells (4,194,304: 2^22
   cells, about 150 MB with ~Dry Line's surface; ten times Mills_Long's corridor of 409,036 cells, the largest of the
   game's tracks' at the choice's 0.5 m). A track whose AIW gives its corridor keeps it, cell and all. Such a map's
   ponds (the user's report: Metropolitan Express in the rain, big white squares where its AIW gives no corridor): a
   depression deeper than WATER_GROUND_POND_MM (25.5 mm) is its mesh's (two paved layers less than WATER_ROOF_CLEAR
   apart, a hole between triangles: one cell 655 mm deep there, another 1,141 mm), no pond; with cells wider than the
   choice's, no pond at all: the drawing cuts a puddle at its pond's level over the four cells about a point (vk_prog.c
   wt_above), a square two cells wide (3 m at Metropolitan Express's 1.53 m), and such a cell spreads a road's relief
   over 2.3 m2, wider than the sags that would hold its puddles. Its runoff (the wetter ground where the water gathers)
   and ~Dry Line's surface stay. (The white squares themselves were ~Dry Line's texels: water.c
   water_surface_texels.) */
#define WATER_CELLS_MAX 4194304
static int g_water_ground;

/* The pieces of the map: the AIW's quads and the spots, or the paved ground's triangles and the spots. */
static int water_pieces(void) {
    return (g_water_ground ? g_hat.count : g_wp_count) + WATER_SPOTS;
}

/* A paved triangle of the ground as a quad (its third corner twice: its second triangle has no area), each corner's
   height the triangle's own a centimetre inside it (hat_query keeps the triangle given while the point is in it); no
   latitude (no wet line: as the spots). */
static int water_ground_quad(int t, WaterQuad *q) {
    const HatTri *ht = &g_hat.tri[t];
    float cx = 0, cz = 0;
    int k;
    if (ht->ter >= g_ter_count || !water_paved(&g_ter[ht->ter])) return 0;
    for (k = 0; k < 3; k++) {
        cx += g_hat.vxz[2 * ht->v[k]] / 3.0f;
        cz += g_hat.vxz[2 * ht->v[k] + 1] / 3.0f;
    }
    for (k = 0; k < 4; k++) {
        int v = ht->v[k < 3 ? k : 2];
        float x = g_hat.vxz[2 * v], z = g_hat.vxz[2 * v + 1], dx = cx - x, dz = cz - z, d = sqrtf(dx * dx + dz * dz);
        double h = 0;
        unsigned tests = 0;
        if (d > 0.01f) {
            x += dx * 0.01f / d;
            z += dz * 0.01f / d;
        }
        if (!hat_query(&g_hat, x, 1.0e7, z, 1.0e7, t + 1, 1, 0, &h, &tests)) return 0;
        q->x[k] = g_hat.vxz[2 * v];
        q->z[k] = g_hat.vxz[2 * v + 1];
        q->y[k] = (float)h;
        q->lat[k] = 1000.0f;
        q->wet[k] = 0.0f;
    }
    return 1;
}

static int water_piece(int i, WaterQuad *q) {
    if (!g_water_ground) return water_quad(i, q);
    if (i < g_hat.count) return water_ground_quad(i, q);
    return i < g_hat.count + WATER_SPOTS ? water_spot(i - g_hat.count, q) : 0;
}

/* Whether a quad of the AIW's path lies over the ground: the ground found under its middle within WATER_QUERY_UP of
   its height (the first one found ends the search). */
static int water_path_on_ground(void) {
    WaterQuad q;
    int i;
    for (i = 0; i < g_wp_count; i++) {
        float x = 0, y = 0, z = 0, gy, nrm[3];
        const TrackTerrain *ter = 0;
        int tri = 0, k;
        if (!water_quad(i, &q)) continue;
        for (k = 0; k < 4; k++) {
            x += 0.25f * q.x[k];
            y += 0.25f * q.y[k];
            z += 0.25f * q.z[k];
        }
        if (track_ground_mt(x, y, z, WATER_QUERY_UP, &tri, &gy, nrm, &ter)) return 1;
    }
    return 0;
}

typedef void (*WaterCellFn)(void *ctx, int gx, int gz, float y, float lat, float wet);

/* The cells whose centres lie in the quad (its triangles 0 1 2 and 0 2 3), with the height and the latitude there. */
static void water_raster(const WaterQuad *q, float x0, float z0, float cell, WaterCellFn fn, void *ctx) {
    static const int k_tri[2][3] = {{0, 1, 2}, {0, 2, 3}};
    float minx = q->x[0], maxx = q->x[0], minz = q->z[0], maxz = q->z[0];
    int k, gx0, gx1, gz0, gz1, gx, gz, t;
    for (k = 1; k < 4; k++) {
        if (q->x[k] < minx) minx = q->x[k];
        if (q->x[k] > maxx) maxx = q->x[k];
        if (q->z[k] < minz) minz = q->z[k];
        if (q->z[k] > maxz) maxz = q->z[k];
    }
    gx0 = (int)floorf((minx - x0) / cell);
    gx1 = (int)floorf((maxx - x0) / cell);
    gz0 = (int)floorf((minz - z0) / cell);
    gz1 = (int)floorf((maxz - z0) / cell);
    for (gz = gz0; gz <= gz1; gz++)
        for (gx = gx0; gx <= gx1; gx++) {
            float px = x0 + ((float)gx + 0.5f) * cell, pz = z0 + ((float)gz + 0.5f) * cell;
            for (t = 0; t < 2; t++) {
                const int *v = k_tri[t];
                float ax = q->x[v[0]], az = q->z[v[0]], bx = q->x[v[1]], bz = q->z[v[1]], cx = q->x[v[2]], cz = q->z[v[2]];
                float den = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz), u, w, r;
                if (fabsf(den) < 1e-9f) continue;
                u = ((bz - cz) * (px - cx) + (cx - bx) * (pz - cz)) / den;
                w = ((cz - az) * (px - cx) + (ax - cx) * (pz - cz)) / den;
                r = 1.0f - u - w;
                if (u < -1e-5f || w < -1e-5f || r < -1e-5f) continue;
                fn(ctx, gx, gz, u * q->y[v[0]] + w * q->y[v[1]] + r * q->y[v[2]], u * q->lat[v[0]] + w * q->lat[v[1]] + r * q->lat[v[2]],
                   u * q->wet[v[0]] + w * q->wet[v[1]] + r * q->wet[v[2]]);
                break;
            }
        }
}

typedef struct WaterRaster {
    int tw, th;
    uint8_t *mark;
    const int32_t *tile_of;
    float *hint, *best;
    float *dist; /* ~Dry Line: the nearest waypoint's distance to its wet line, or 0 */
    float *lo;   /* the paved ground's map (g_water_ground): the lowest of the triangles over each cell (hint the highest) */
} WaterRaster;

static void water_mark(void *ctx, int gx, int gz, float y, float lat, float wet) {
    WaterRaster *r = ctx;
    (void)y;
    (void)lat;
    (void)wet;
    if (gx < 0 || gz < 0 || gx >= r->tw * WATER_TILE || gz >= r->th * WATER_TILE) return;
    r->mark[(gz / WATER_TILE) * r->tw + gx / WATER_TILE] = 1;
}

static void water_hint(void *ctx, int gx, int gz, float y, float lat, float wet) {
    WaterRaster *r = ctx;
    int t, c;
    float d = fabsf(lat - wet);
    if (gx < 0 || gz < 0 || gx >= r->tw * WATER_TILE || gz >= r->th * WATER_TILE) return;
    t = r->tile_of[(gz / WATER_TILE) * r->tw + gx / WATER_TILE];
    if (t < 0) return;
    c = t * WATER_TILE_CELLS + (gz % WATER_TILE) * WATER_TILE + gx % WATER_TILE;
    lat = fabsf(lat);
    /* the paved ground (g_water_ground): the highest and the lowest of the triangles over the cell */
    if (r->lo && lat == r->best[c]) {
        if (y > r->hint[c]) r->hint[c] = y;
        if (y < r->lo[c]) r->lo[c] = y;
        return;
    }
    if (r->lo && lat < r->best[c]) r->lo[c] = y;
    /* where quads overlap (a corner's inside, a pit lane beside the lap), the one whose waypoint is nearest */
    if (lat < r->best[c]) {
        r->best[c] = lat;
        r->hint[c] = y;
        /* ~Dry Line: the lateral table's distance (the AIW's wet line), none on the stalls' and garages' squares */
        if (r->dist) r->dist[c] = lat >= 999.0f ? 1e30f : d;
    }
}

static uint64_t water_key(float cell) {
    uint64_t h = g_ground_key;
    uint32_t v[2] = {WATER_VERSION, (uint32_t)WATER_TILE};
    int i;
    h = fnv1a64(h, v, sizeof(v));
    h = fnv1a64(h, &cell, sizeof(cell));
    for (i = 0; i < g_ter_count; i++) h = fnv1a64(h, &g_ter[i].sound, sizeof(g_ter[i].sound));
    for (i = 0; i < g_wp_count; i++) {
        const Wp *w = &g_wp[i];
        float f[14] = {w->x, w->y, w->z, w->px, w->py, w->pz, w->dry, w->width_l, w->width_r, w->far_l, w->far_r, w->coll_l, w->coll_r, (float)water_next(i)};
        h = fnv1a64(h, f, sizeof(f));
    }
    for (i = 0; i < WATER_SPOTS; i++) {
        WaterQuad q;
        if (water_spot(i, &q)) h = fnv1a64(h, &q, sizeof(q));
    }
    return h;
}

/* ~Rain Shelter (port.h): the roofs over the map's cells, from the scene as it is drawn (not its collision: many roofs
   have none). Every mesh the scene draws (not the sky's, not a free object, a billboard or a hidden one), its file read
   again as the ground's are, its triangles in the world: an opaque material's (neither blended nor alpha-tested: the
   grandstands' and garages' roofs, the bridges' decks, a tunnel's ceiling; not the nets, the fences, the trees' leaves
   or the glass, which a picture's alpha cuts and the rain goes through) lying over a cell's centre 2 m or more above
   its ground and less than 60 m: the lowest such surface is the cell's roof. 2 m: higher than the barriers, walls,
   kerbs and tyre stacks a car runs beside, lower than any installed garage, bridge or tunnel. A vertical face lies over
   no cell. */
#define WATER_ROOF_CLEAR 2.0f
#define WATER_ROOF_REACH 60.0f

static int water_roof_material(const GmtMaterial *m) {
    int first, count, k;
    if (m->flags & (0x100u | 0x20u | 0x40000u)) return 0;
    if (m->level < 0 || m->level > 2) return 1;
    first = m->levels[m->level].first;
    count = m->levels[m->level].count;
    for (k = first; k >= 0 && k < first + count && k < m->stage_count; k++) {
        if (m->stages[k].flags & GMT_STAGE_KEY) return 0;
    }
    return 1;
}

/* ~Sun Drying: the scenery's top over the map's box and a margin (the shade's casters: every mesh the roofs read, and
   the alpha-tested ones, the trees' leaves, the nets and fences, taken as solid; not the blended ones), at the blocks'
   size (coarser over a large box), each texel the highest surface over it: the faces whose footprint covers its
   centre and every face's edges (a wall, a tree's crossed cards), from the ground (the track's own meshes) up. */
#define WATER_SHADE_REACH 150.0f
#define WATER_SHADE_TEXELS (4 << 20)
typedef struct WaterShade {
    float x0, z0, res, inv;
    int w, h;
    float *top;
    unsigned tris;
} WaterShade;

typedef struct WaterRoofs {
    float x0, z0, cell;
    int tw, th;
    const int32_t *tile_of;
    const float *y, *tile_lo;
    const uint8_t *flag;
    float *roof;      /* ~Rain Shelter's roofs, 0 none */
    WaterShade *shade; /* ~Sun Drying's scenery, 0 none */
    unsigned tris;
} WaterRoofs;

static void water_shade_put(WaterShade *s, float x, float z, float y) {
    int i = (int)floorf((x - s->x0) * s->inv), j = (int)floorf((z - s->z0) * s->inv);
    float *t;
    if (i < 0 || j < 0 || i >= s->w || j >= s->h) return;
    t = &s->top[(size_t)j * (size_t)s->w + (size_t)i];
    if (y > *t) *t = y;
}

static void water_shade_tri(WaterShade *s, const float *a, const float *b, const float *c) {
    const float *v[3] = {a, b, c};
    float minx = fminf(a[0], fminf(b[0], c[0])), maxx = fmaxf(a[0], fmaxf(b[0], c[0]));
    float minz = fminf(a[2], fminf(b[2], c[2])), maxz = fmaxf(a[2], fmaxf(b[2], c[2]));
    float den = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
    int i0, i1, j0, j1, i, j, e;
    if (maxx < s->x0 || maxz < s->z0 || minx >= s->x0 + (float)s->w * s->res || minz >= s->z0 + (float)s->h * s->res) return;
    s->tris++;
    /* its edges, sampled at half a texel: the faces seen edge-on (walls, cards) */
    for (e = 0; e < 3; e++) {
        const float *p = v[e], *q = v[(e + 1) % 3];
        float dx = q[0] - p[0], dz = q[2] - p[2], len = sqrtf(dx * dx + dz * dz);
        int n = (int)(len * 2.0f * s->inv) + 1, k;
        if (n > 100000) n = 100000;
        for (k = 0; k <= n; k++) {
            float f = (float)k / (float)n;
            water_shade_put(s, p[0] + dx * f, p[2] + dz * f, p[1] + (q[1] - p[1]) * f);
        }
    }
    if (fabsf(den) < 1e-6f) return;
    i0 = (int)floorf((minx - s->x0) * s->inv - 0.5f);
    i1 = (int)ceilf((maxx - s->x0) * s->inv - 0.5f);
    j0 = (int)floorf((minz - s->z0) * s->inv - 0.5f);
    j1 = (int)ceilf((maxz - s->z0) * s->inv - 0.5f);
    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 >= s->w) i1 = s->w - 1;
    if (j1 >= s->h) j1 = s->h - 1;
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) {
            float px = s->x0 + ((float)i + 0.5f) * s->res, pz = s->z0 + ((float)j + 0.5f) * s->res, u, w, r, y;
            float *t;
            u = ((b[2] - c[2]) * (px - c[0]) + (c[0] - b[0]) * (pz - c[2])) / den;
            w = ((c[2] - a[2]) * (px - c[0]) + (a[0] - c[0]) * (pz - c[2])) / den;
            r = 1.0f - u - w;
            if (u < 0.0f || w < 0.0f || r < 0.0f) continue;
            y = u * a[1] + w * b[1] + r * c[1];
            t = &s->top[(size_t)j * (size_t)s->w + (size_t)i];
            if (y > *t) *t = y;
        }
}

/* A shade's caster: not the sky's, not blended (an alpha-tested one is, as solid). */
static int water_shade_material(const GmtMaterial *m) {
    return !(m->flags & (0x100u | 0x20u | 0x40000u));
}

/* The horizon over each block of 2 x 2 cells (WATER_SUN_DIRS directions from +x toward +z): from a point 5 cm over the
   block's ground (its cells' mean), the steepest rise to the scenery's top out to WATER_SHADE_REACH m, every 0.7 texel
   then 6 % farther; kept as 255 t / (1 + t), t that rise's tangent (exact arithmetic: the same map on every machine; the
   session reads the angle through simmath, water.c). */
static void water_horizon_build(const WaterShade *s, float x0, float z0, float cell, int tw, int th, const int32_t *tile_of, const float *y,
                                const uint8_t *flag, uint8_t *out) {
    static const float k_dir[WATER_SUN_DIRS][2] = {
        {1.0f, 0.0f},           {0.9238795f, 0.3826834f},   {0.7071068f, 0.7071068f},   {0.3826834f, 0.9238795f},
        {0.0f, 1.0f},           {-0.3826834f, 0.9238795f},  {-0.7071068f, 0.7071068f},  {-0.9238795f, 0.3826834f},
        {-1.0f, 0.0f},          {-0.9238795f, -0.3826834f}, {-0.7071068f, -0.7071068f}, {-0.3826834f, -0.9238795f},
        {0.0f, -1.0f},          {0.3826834f, -0.9238795f},  {0.7071068f, -0.7071068f},  {0.9238795f, -0.3826834f}};
    int ti, k, d;
    for (ti = 0; ti < tw * th; ti++) {
        int t = tile_of[ti], tx = ti % tw, tz = ti / tw;
        if (t < 0) continue;
        for (k = 0; k < WATER_BLOCKS; k++) {
            int bx = (k % (WATER_TILE / 2)) * 2, bz = (k / (WATER_TILE / 2)) * 2, j, n = 0;
            float oy = 0.0f, ox = x0 + ((float)(tx * WATER_TILE + bx) + 1.0f) * cell, oz = z0 + ((float)(tz * WATER_TILE + bz) + 1.0f) * cell;
            uint8_t *o = out + ((size_t)t * WATER_BLOCKS + (size_t)k) * WATER_SUN_DIRS;
            memset(o, 0, WATER_SUN_DIRS);
            for (j = 0; j < 4; j++) {
                int c = t * WATER_TILE_CELLS + (bz + (j >> 1)) * WATER_TILE + bx + (j & 1);
                if (!(flag[c] & WATER_IN)) continue;
                oy += y[c];
                n++;
            }
            if (!n) continue;
            oy = oy / (float)n + 0.05f;
            for (d = 0; d < WATER_SUN_DIRS; d++) {
                float best = 0.0f, r = 1.5f * s->res, step;
                while (r <= WATER_SHADE_REACH) {
                    int i = (int)floorf((ox + k_dir[d][0] * r - s->x0) * s->inv), jj = (int)floorf((oz + k_dir[d][1] * r - s->z0) * s->inv);
                    if (i >= 0 && jj >= 0 && i < s->w && jj < s->h) {
                        float tp = s->top[(size_t)jj * (size_t)s->w + (size_t)i], g = (tp - oy) / r;
                        if (tp > -1e29f && g > best) best = g;
                    }
                    step = 0.06f * r;
                    if (step < 0.7f * s->res) step = 0.7f * s->res;
                    r += step;
                }
                {
                    int q = (int)(255.0f * best / (1.0f + best) + 0.5f);
                    o[d] = (uint8_t)(q > 255 ? 255 : q);
                }
            }
        }
    }
}

static void water_roof_tri(WaterRoofs *r, const float *a, const float *b, const float *c) {
    float minx = fminf(a[0], fminf(b[0], c[0])), maxx = fmaxf(a[0], fmaxf(b[0], c[0]));
    float minz = fminf(a[2], fminf(b[2], c[2])), maxz = fmaxf(a[2], fmaxf(b[2], c[2])), top = fmaxf(a[1], fmaxf(b[1], c[1]));
    float den = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]), tile_m = r->cell * (float)WATER_TILE;
    int tx0, tx1, tz0, tz1, tx, tz;
    if (fabsf(den) < 1e-6f) return;
    tx0 = (int)floorf((minx - r->x0) / tile_m);
    tx1 = (int)floorf((maxx - r->x0) / tile_m);
    tz0 = (int)floorf((minz - r->z0) / tile_m);
    tz1 = (int)floorf((maxz - r->z0) / tile_m);
    if (tx1 < 0 || tz1 < 0 || tx0 >= r->tw || tz0 >= r->th) return;
    if (tx0 < 0) tx0 = 0;
    if (tz0 < 0) tz0 = 0;
    if (tx1 >= r->tw) tx1 = r->tw - 1;
    if (tz1 >= r->th) tz1 = r->th - 1;
    r->tris++;
    for (tz = tz0; tz <= tz1; tz++)
        for (tx = tx0; tx <= tx1; tx++) {
            int t = r->tile_of[tz * r->tw + tx], gx0, gx1, gz0, gz1, gx, gz;
            if (t < 0 || top < r->tile_lo[t] + WATER_ROOF_CLEAR) continue;
            gx0 = (int)floorf((minx - r->x0) / r->cell - 0.5f);
            gx1 = (int)ceilf((maxx - r->x0) / r->cell - 0.5f);
            gz0 = (int)floorf((minz - r->z0) / r->cell - 0.5f);
            gz1 = (int)ceilf((maxz - r->z0) / r->cell - 0.5f);
            if (gx0 < tx * WATER_TILE) gx0 = tx * WATER_TILE;
            if (gz0 < tz * WATER_TILE) gz0 = tz * WATER_TILE;
            if (gx1 > tx * WATER_TILE + WATER_TILE - 1) gx1 = tx * WATER_TILE + WATER_TILE - 1;
            if (gz1 > tz * WATER_TILE + WATER_TILE - 1) gz1 = tz * WATER_TILE + WATER_TILE - 1;
            for (gz = gz0; gz <= gz1; gz++)
                for (gx = gx0; gx <= gx1; gx++) {
                    float px = r->x0 + ((float)gx + 0.5f) * r->cell, pz = r->z0 + ((float)gz + 0.5f) * r->cell, u, w, v, h;
                    int ci = t * WATER_TILE_CELLS + (gz - tz * WATER_TILE) * WATER_TILE + (gx - tx * WATER_TILE);
                    if (!(r->flag[ci] & WATER_IN)) continue;
                    u = ((b[2] - c[2]) * (px - c[0]) + (c[0] - b[0]) * (pz - c[2])) / den;
                    w = ((c[2] - a[2]) * (px - c[0]) + (a[0] - c[0]) * (pz - c[2])) / den;
                    v = 1.0f - u - w;
                    if (u < 0.0f || w < 0.0f || v < 0.0f) continue;
                    h = u * a[1] + w * b[1] + v * c[1];
                    if (h < r->y[ci] + WATER_ROOF_CLEAR || h > r->y[ci] + WATER_ROOF_REACH || h >= r->roof[ci]) continue;
                    r->roof[ci] = h;
                }
        }
}

static void water_roof_mesh(WaterRoofs *r, const GmtMesh *mesh, const MeshReq *req) {
    float a[3], b[3], c[3], mv[12];
    int i, j, k, moved = req_move(req, mesh, mv);
    for (i = 0; i < mesh->prim_count; i++) {
        const GmtPrim *prim = &mesh->prims[i];
        int roof, shade;
        if (prim->material < 0 || prim->material >= mesh->material_count) continue;
        roof = r->roof && water_roof_material(&mesh->materials[prim->material]);
        shade = r->shade && water_shade_material(&mesh->materials[prim->material]);
        if (!roof && !shade) continue;
        for (j = 0; j + 2 < prim->icount; j += 3) {
            for (k = 0; k < 3; k++) {
                a[k] = prim->verts[(size_t)prim->indices[j] * 8 + k];
                b[k] = prim->verts[(size_t)prim->indices[j + 1] * 8 + k];
                c[k] = prim->verts[(size_t)prim->indices[j + 2] * 8 + k];
            }
            if (moved) move_point(mv, a), move_point(mv, b), move_point(mv, c);
            if (roof) water_roof_tri(r, a, b, c);
            if (shade) water_shade_tri(r->shade, a, b, c);
        }
    }
}

/* A mesh read again for its triangles: 1 when it was read. */
static int water_roof_read(WaterRoofs *r, const MeshReq *q, GmtMesh *mesh) {
    uint8_t *data = 0;
    size_t bytes = 0;
    int got, read = 0;
    mem_need(1);
    gmt_need_geometry(1);
    got = pull(q->file, &data, &bytes);
    mem_need(0);
    if (got && req_mesh_parse(q, data, bytes, mesh, 0)) {
        water_roof_mesh(r, mesh, q);
        gmt_free(mesh);
        read = 1;
    }
    free(data);
    gmt_need_geometry(0);
    return read;
}

/* The meshes the scene draws, read again for their triangles (the map's build only: then it is in the cache), and those
   of the instances Track Detail leaves out (track_scn.c scn_water_req): the water on the track, and so the grip, is the
   same at every Track Detail. */
static unsigned water_roof_gather(WaterRoofs *r, const MeshReq *reqs, int count, GmtMesh *mesh, int *meshes,
                                  int *detail) {
    MeshReq one;
    int i, n = scn_water_count();
    *meshes = *detail = 0;
    for (i = 0; i < count; i++) {
        const MeshReq *q = &reqs[i];
        if ((q->flags & (MESH_SKY | MESH_HIDDEN)) || q->moveable || q->trigger || q->obj_type >= 0 || q->dyn >= 0 || q->sky_rec >= 0) continue;
        *meshes += water_roof_read(r, q, mesh);
    }
    for (i = 0; i < n; i++) {
        if (scn_water_req(i, &one) && water_roof_read(r, &one, mesh)) (*detail)++;
    }
    *meshes += *detail;
    return r->tris;
}
static float *g_water_roof_tmp;

/* Test word "watermap=H[,X,Z,R]" (port tool): ~Standing Water's map seen from above, written at the track's load to
   <port dir>/watermap_<scene>.tga (z down the picture): the corridor (grey the paved ground, green the ground that takes
   the water in), the ponds full and the runoff of the rain h (water_picture: blue by depth over the texture), the AIW's
   racing line (white the lap, yellow the pit lanes); the whole map (4,096 pixels at most a side), or the square of half
   side R m about (X, Z) at the map's cell. */
static float g_test_wmap[4] = {-1.0f, 0, 0, 0};

void track_test_watermap(float rain, float x, float z, float r) {
    g_test_wmap[0] = rain;
    g_test_wmap[1] = x;
    g_test_wmap[2] = z;
    g_test_wmap[3] = r;
}

/* Test word "drymap=T1,T2,...[@X,Z,R]" (port tool, ~Dry Line): the surface's wetness seen from above (water.h
   water_surface_picture), written to <port dir>/drymap_<scene>_<T>.tga at those times of the session's clock (race.c),
   the whole map or the square of half side R m about (X, Z); the AIW's line over it. */
static float g_test_dmap[3];
static char g_water_scn[80];

void track_test_drymap(float x, float z, float r) {
    g_test_dmap[0] = x;
    g_test_dmap[1] = z;
    g_test_dmap[2] = r;
}

static void water_picture_out(const char *name, int dry, const float crop[3], const char *tag);

void track_surface_picture(const char *tag) {
    if (water_surface_present() && g_water_scn[0]) water_picture_out(g_water_scn, 1, g_test_dmap, tag);
}

static void water_picture_write(const char *scn) {
    const char *base = scn, *q;
    char name[80];
    size_t n = 0;
    float crop[3] = {g_test_wmap[1], g_test_wmap[2], g_test_wmap[3]};
    for (q = scn; *q; q++) {
        if (*q == '/' || *q == '\\') base = q + 1;
    }
    for (q = base; *q && *q != '.' && n + 1 < sizeof(name); q++) name[n++] = *q;
    name[n] = 0;
    water_picture_out(name, 0, crop, 0);
}

static void water_picture_out(const char *name, int dry, const float crop[3], const char *tag) {
    float x0, z0, cell, mpp, ox, oz;
    int tw, th, nt, w, h, i, fd;
    uint8_t *px, hdr[18];
    char path[PATH_CAP];
    water_grid(&x0, &z0, &cell, &tw, &th, &nt);
    if (nt <= 0) return;
    if (crop[2] > 0.0f) {
        mpp = cell * (dry ? 0.5f : 1.0f);
        w = h = (int)(2.0f * crop[2] / mpp);
        if (w > 4096) w = h = 4096, mpp = 2.0f * crop[2] / 4096.0f;
        ox = crop[0] - crop[2];
        oz = crop[1] - crop[2];
    } else {
        float ex = (float)(tw * WATER_TILE) * cell, ez = (float)(th * WATER_TILE) * cell;
        mpp = (ex > ez ? ex : ez) / 4096.0f;
        if (mpp < cell) mpp = cell;
        w = (int)(ex / mpp);
        h = (int)(ez / mpp);
        ox = x0;
        oz = z0;
    }
    if (w <= 0 || h <= 0) return;
    px = malloc((size_t)w * (size_t)h * 4);
    if (!px) return;
    if (dry) water_surface_picture(px, w, h, ox, oz, mpp);
    else water_picture(px, w, h, ox, oz, mpp, g_test_wmap[0]);
    /* the racing line over it, waypoint to waypoint */
    for (i = 0; i < g_wp_count; i++) {
        const Wp *a = &g_wp[i], *b;
        int k, steps;
        if (a->next < 0 || a->next >= g_wp_count) continue;
        b = &g_wp[a->next];
        steps = (int)(sqrtf((b->x - a->x) * (b->x - a->x) + (b->z - a->z) * (b->z - a->z)) / (0.5f * mpp)) + 1;
        if (steps > 4000) continue;
        for (k = 0; k <= steps; k++) {
            float t = (float)k / (float)steps, x = a->x + (b->x - a->x) * t, z = a->z + (b->z - a->z) * t;
            int u = (int)((x - ox) / mpp), v = (int)((z - oz) / mpp);
            uint8_t *o;
            if (u < 0 || v < 0 || u >= w || v >= h) continue;
            o = px + ((size_t)v * (size_t)w + (size_t)u) * 4;
            if (dry) {
                /* the AIW's dry line, dotted and red, over the surface (the cells under it seen between the dots) */
                if ((k / 3) % 4 != 0) continue;
                o[0] = 230;
                o[1] = a->branch ? 160 : 40;
                o[2] = 40;
                continue;
            }
            o[0] = 255;
            o[1] = 255;
            o[2] = a->branch ? 40 : 255;
        }
    }
    if (dry) snprintf(path, sizeof(path), "%s/drymap_%s_%s.tga", plat_port_dir(), name, tag ? tag : "0");
    else snprintf(path, sizeof(path), "%s/watermap_%s.tga", plat_port_dir(), name);
    memset(hdr, 0, sizeof(hdr));
    hdr[2] = 2;
    hdr[12] = (uint8_t)(w & 255);
    hdr[13] = (uint8_t)(w >> 8);
    hdr[14] = (uint8_t)(h & 255);
    hdr[15] = (uint8_t)(h >> 8);
    hdr[16] = 32;
    hdr[17] = 8 | 32;
    for (i = 0; i < w * h; i++) {
        uint8_t t = px[i * 4];
        px[i * 4] = px[i * 4 + 2];
        px[i * 4 + 2] = t;
    }
    fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd >= 0) {
        int ok = plat_write(fd, hdr, sizeof(hdr)) == (int)sizeof(hdr) && plat_write(fd, px, (size_t)w * (size_t)h * 4) == w * h * 4;
        char line[PATH_CAP + 128];
        plat_close(fd);
        snprintf(line, sizeof(line), "%s: %s %d x %d, %.2f m a pixel, from (%.1f, %.1f), the rain %.2f%s", dry ? "drymap" : "watermap", path, w, h,
                 (double)mpp, (double)ox, (double)oz, (double)g_test_wmap[0], ok ? "" : " (not written)");
        glview_log(line);
    }
    free(px);
}

/* water_load's map: its cells' side and box, its tiles, each cell's ground, and what the log says of its build. */
typedef struct WaterLoad {
    float cell, cell0;            /* the cell's side, and the one asked for */
    float minx, maxx, minz, maxz; /* the box of every quad */
    float x0, z0, tile_m;         /* the map's corner, its tiles' side */
    int dry, sun, shelter;        /* ~Dry Line, ~Sun Drying, ~Rain Shelter */
    int nt, quads, wp_quads, roof_meshes;
    unsigned roof_tris, shade_tris;
    uint64_t t_sample, t_roof, t_shade;
    WaterRaster r;
    WaterStats st;
    const MeshReq *reqs; /* the scene's meshes (the roofs) */
    int roof_detail;     /* the meshes of the instances Track Detail leaves out, read for the map alone */
    int count;
    GmtMesh *mesh;
    int32_t *tile_of; /* each tile's index in the map, -1 */
    float *y;         /* each cell's ground */
    uint8_t *flag;
} WaterLoad;

/* The box of every quad of the corridor, and the AIW's links counted. */
static void water_quads_box(WaterLoad *w) {
    WaterQuad q;
    int i, k;
    g_water_links = 0;
    for (i = 0; i < g_wp_count; i++) {
        if (water_next(i) != g_wp[i].next) g_water_links++;
        if (water_quad(i, &q)) w->wp_quads++;
    }
    for (i = 0; i < water_pieces(); i++) {
        if (!water_piece(i, &q)) continue;
        w->quads++;
        for (k = 0; k < 4; k++) {
            if (q.x[k] < w->minx) w->minx = q.x[k];
            if (q.x[k] > w->maxx) w->maxx = q.x[k];
            if (q.z[k] < w->minz) w->minz = q.z[k];
            if (q.z[k] > w->maxz) w->maxz = q.z[k];
        }
    }
}

/* The map's corner and its size in tiles, from the box and the tiles' side. */
static void water_map_grid(WaterLoad *w) {
    w->x0 = (floorf(w->minx / w->tile_m) - 1.0f) * w->tile_m;
    w->z0 = (floorf(w->minz / w->tile_m) - 1.0f) * w->tile_m;
    w->r.tw = (int)ceilf((w->maxx - w->x0) / w->tile_m) + 1;
    w->r.th = (int)ceilf((w->maxz - w->z0) / w->tile_m) + 1;
}

/* The tiles the quads cover; the paved ground too large for the map at its cell: cells 1.25 times as wide. */
static void water_tiles(WaterLoad *w) {
    WaterQuad q;
    int i;
    while (w->tile_of && w->r.mark) {
        for (i = 0; i < water_pieces(); i++) {
            if (water_piece(i, &q)) water_raster(&q, w->x0, w->z0, w->cell, water_mark, &w->r);
        }
        for (i = 0; i < w->r.tw * w->r.th; i++) w->tile_of[i] = w->r.mark[i] ? w->nt++ : -1;
        if (!g_water_ground || (int64_t)w->nt * WATER_TILE_CELLS <= WATER_CELLS_MAX || w->cell * 1.25f > 4.0f) break;
        /* the paved ground too large for the map at this cell: cells 1.25 times as wide */
        w->cell *= 1.25f;
        w->tile_m = w->cell * (float)WATER_TILE;
        water_map_grid(w);
        w->nt = 0;
        free(w->tile_of);
        free(w->r.mark);
        w->tile_of = malloc(sizeof(int32_t) * (size_t)w->r.tw * (size_t)w->r.th);
        w->r.mark = calloc((size_t)w->r.tw * (size_t)w->r.th, 1);
    }
}

/* Each cell's ground (the AI wheels' query: nearest the corridor's height, none higher than 3 m above). */
static void water_ground_cells(WaterLoad *w) {
    WaterQuad q;
    int i, k;
    for (i = 0; i < w->nt * WATER_TILE_CELLS; i++) {
        w->r.best[i] = 1e30f;
        w->y[i] = 0;
        if (w->r.dist) w->r.dist[i] = 1e30f;
    }
    for (i = 0; i < water_pieces(); i++) {
        if (water_piece(i, &q)) water_raster(&q, w->x0, w->z0, w->cell, water_hint, &w->r);
    }
    for (i = 0; i < w->r.tw * w->r.th; i++) {
        int t = w->tile_of[i], tri = 0;
        if (t < 0) continue;
        for (k = 0; k < WATER_TILE_CELLS; k++) {
            int c = t * WATER_TILE_CELLS + k;
            float px = w->x0 + ((float)((i % w->r.tw) * WATER_TILE + k % WATER_TILE) + 0.5f) * w->cell;
            float pz = w->z0 + ((float)((i / w->r.tw) * WATER_TILE + k / WATER_TILE) + 0.5f) * w->cell, gy, nrm[3];
            const TrackTerrain *ter = 0;
            if (w->r.best[c] > 1e29f) continue;
            /* the paved ground's layers (a road under a deck, an underpass): two surfaces the map cannot hold
               both of, the cell left out (its water leaves the map there, as at its edge) */
            if (w->r.lo && w->r.hint[c] - w->r.lo[c] > WATER_ROOF_CLEAR) continue;
            if (!track_ground_mt(px, w->r.hint[c], pz, WATER_QUERY_UP, &tri, &gy, nrm, &ter)) continue;
            w->y[c] = gy;
            w->flag[c] = (uint8_t)(WATER_IN | (water_paved(ter) ? WATER_PAVED : 0));
        }
    }
}

/* ~Sun Drying: the scenery's top over the map's box and WATER_SHADE_REACH about it, at the blocks' size; the blocks'
   horizons, or 0 without memory. */
static uint8_t *water_shade_box(const WaterLoad *w, WaterShade *shade) {
    uint8_t *hz;
    int i;
    float res = 2.0f * w->cell, ex = (float)(w->r.tw * WATER_TILE) * w->cell + 2.0f * WATER_SHADE_REACH,
          ez = (float)(w->r.th * WATER_TILE) * w->cell + 2.0f * WATER_SHADE_REACH;
    while ((double)(ex / res) * (double)(ez / res) > (double)WATER_SHADE_TEXELS) res *= 1.25f;
    shade->res = res;
    shade->inv = 1.0f / res;
    shade->x0 = w->x0 - WATER_SHADE_REACH;
    shade->z0 = w->z0 - WATER_SHADE_REACH;
    shade->w = (int)ceilf(ex / res);
    shade->h = (int)ceilf(ez / res);
    shade->top = malloc(sizeof(float) * (size_t)shade->w * (size_t)shade->h);
    hz = malloc((size_t)w->nt * WATER_BLOCKS * WATER_SUN_DIRS);
    if (shade->top && hz) {
        for (i = 0; i < shade->w * shade->h; i++) shade->top[i] = -1e30f;
    } else {
        free(shade->top);
        free(hz);
        shade->top = 0;
        hz = 0;
    }
    return hz;
}

/* ~Rain Shelter: the roofs from the scene's drawn meshes (and the scenery's top for ~Sun Drying). */
static void water_map_roofs(WaterLoad *w, WaterBuildIn *in, WaterShade *shade) {
    int i, k;
    WaterRoofs wr;
    float *roof = malloc(sizeof(float) * (size_t)w->nt * WATER_TILE_CELLS), *lo = malloc(sizeof(float) * (size_t)w->nt);
    uint64_t tr = prof_now();
    if (roof && lo) {
        for (i = 0; i < w->nt * WATER_TILE_CELLS; i++) roof[i] = 1e30f;
        for (i = 0; i < w->nt; i++) {
            lo[i] = 1e30f;
            for (k = 0; k < WATER_TILE_CELLS; k++) {
                int c = i * WATER_TILE_CELLS + k;
                if ((w->flag[c] & WATER_IN) && w->y[c] < lo[i]) lo[i] = w->y[c];
            }
        }
        memset(&wr, 0, sizeof(wr));
        wr.x0 = w->x0;
        wr.z0 = w->z0;
        wr.cell = w->cell;
        wr.tw = w->r.tw;
        wr.th = w->r.th;
        wr.tile_of = w->tile_of;
        wr.y = w->y;
        wr.tile_lo = lo;
        wr.flag = w->flag;
        wr.roof = w->shelter ? roof : 0;
        wr.shade = shade->top ? shade : 0;
        w->roof_tris = water_roof_gather(&wr, w->reqs, w->count, w->mesh, &w->roof_meshes, &w->roof_detail);
        in->roof = w->shelter ? roof : 0;
    }
    free(lo);
    w->t_roof = prof_now() - tr;
    if (!w->shelter) {
        free(roof);
        roof = 0;
    }
    /* (kept until the build is done) */
    g_water_roof_tmp = roof;
}

/* The map built over its tiles: each cell's ground, wet line, roof and horizons; 0 without memory. */
static int water_cells(WaterLoad *w) {
    WaterBuildIn in;
    uint64_t ts = prof_now();
    uint8_t *latc = 0, *hz = 0;
    WaterShade shade;
    int i, ok;
    memset(&shade, 0, sizeof(shade));
    water_ground_cells(w);
    w->t_sample = prof_now() - ts;
    in.roof = 0;
    in.lat = 0;
    in.horizon = 0;
    if (w->dry) {
        /* ~Dry Line: each cell's distance to the AIW's wet line in 1/16 m (the lateral table's d) */
        latc = malloc((size_t)w->nt * WATER_TILE_CELLS);
        if (latc) {
            for (i = 0; i < w->nt * WATER_TILE_CELLS; i++) {
                float dd = w->r.dist[i];
                int qd = dd < 1e29f ? (int)(dd * 16.0f + 0.5f) : WATER_LAT_NONE;
                latc[i] = (uint8_t)(qd >= WATER_LAT_NONE ? WATER_LAT_NONE - 1 : qd);
                if (!(dd < 1e29f)) latc[i] = WATER_LAT_NONE;
            }
            in.lat = latc;
        }
    }
    if (w->sun && latc) hz = water_shade_box(w, &shade);
    if (w->shelter || shade.top) water_map_roofs(w, &in, &shade);
    if (shade.top && hz) {
        uint64_t th0 = prof_now();
        w->shade_tris = shade.tris;
        water_horizon_build(&shade, w->x0, w->z0, w->cell, w->r.tw, w->r.th, w->tile_of, w->y, w->flag, hz);
        in.horizon = hz;
        w->t_shade = prof_now() - th0;
    }
    free(shade.top);
    in.x0 = w->x0;
    in.z0 = w->z0;
    in.cell = w->cell;
    in.tw = w->r.tw;
    in.th = w->r.th;
    in.tile_of = w->tile_of;
    in.ntiles = w->nt;
    in.y = w->y;
    in.flag = w->flag;
    /* the map of the ground's ponds (WATER_CELLS_MAX's note) */
    in.pond_max = g_water_ground ? WATER_GROUND_POND_MM * 0.001f : 0.0f;
    in.ponds_off = g_water_ground && w->cell > w->cell0 * 1.01f;
    ok = water_build(&in, &w->st);
    free(latc);
    free(hz);
    return ok;
}

/* The map over the tiles of the quads' box; 0 without memory or without a corridor. */
static int water_map(WaterLoad *w) {
    int ok = 0;
    w->tile_of = malloc(sizeof(int32_t) * (size_t)w->r.tw * (size_t)w->r.th);
    w->y = 0;
    w->flag = 0;
    w->r.mark = calloc((size_t)w->r.tw * (size_t)w->r.th, 1);
    water_tiles(w);
    if (w->tile_of && w->r.mark) {
        w->r.tile_of = w->tile_of;
        w->r.hint = malloc(sizeof(float) * (size_t)w->nt * WATER_TILE_CELLS);
        w->r.best = malloc(sizeof(float) * (size_t)w->nt * WATER_TILE_CELLS);
        if (g_water_ground) w->r.lo = malloc(sizeof(float) * (size_t)w->nt * WATER_TILE_CELLS);
        if (w->dry) w->r.dist = malloc(sizeof(float) * (size_t)w->nt * WATER_TILE_CELLS);
        w->y = malloc(sizeof(float) * (size_t)w->nt * WATER_TILE_CELLS);
        w->flag = calloc((size_t)w->nt * WATER_TILE_CELLS, 1);
    }
    if (w->nt > 0 && w->r.hint && w->r.best && w->y && w->flag && (!w->dry || w->r.dist)) ok = water_cells(w);
    free(w->tile_of);
    free(w->r.mark);
    free(w->r.hint);
    free(w->r.best);
    free(w->r.lo);
    free(w->r.dist);
    free(w->y);
    free(w->flag);
    free(g_water_roof_tmp);
    g_water_roof_tmp = 0;
    return ok;
}

/* The map written to the cache, under the scene's name and the key of what made it. */
static void water_cache_write(const char *scn, const char *path, uint64_t key) {
    char tmp[PATH_CAP], dir[PATH_CAP];
    uint64_t head[2] = {0x3152544157ull, key};
    int fd;
    snprintf(dir, sizeof(dir), "%s/ground", plat_cache_dir());
    plat_mkdir(plat_cache_dir());
    plat_mkdir(dir);
    ground_cache_path(scn, tmp, sizeof(tmp), "wtmp");
    fd = plat_open(tmp, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    if (fd >= 0) {
        int w = plat_write(fd, head, sizeof(head)) == (int)sizeof(head) && water_write(fd_io_write, &fd);
        plat_close(fd);
        if (w) {
            plat_remove(path);
            w = plat_rename(tmp, path) == 0;
        }
        if (!w) plat_remove(tmp);
    }
}

void water_load(const char *scn, const MeshReq *reqs, int count, GmtMesh *mesh) {
    WaterLoad w = {.minx = 1e30f, .maxx = -1e30f, .minz = 1e30f, .maxz = -1e30f, .reqs = reqs, .count = count, .mesh = mesh};
    uint64_t t0 = prof_now(), key;
    char path[PATH_CAP], line[768];
    int cached = 0, ok = 0, rebuild = settings_value("Always Rebuild HAT", 0.0f) != 0.0f;
    w.cell = port_value(PORT_STANDING_WATER);
    w.shelter = port_on(PORT_RAIN_SHELTER);
    /* ~Dry Line keeps the cells' distances to the wet line, ~Sun Drying the blocks' horizons */
    w.dry = port_on(PORT_DRY_LINE);
    w.sun = w.dry && port_on(PORT_SUN_DRYING);
    water_free();
    water_gpu_free();
    {
        /* the scene's name for the test words' pictures */
        const char *base = scn, *q;
        size_t n = 0;
        for (q = scn; *q; q++) {
            if (*q == '/' || *q == '\\') base = q + 1;
        }
        for (q = base; *q && *q != '.' && n + 1 < sizeof(g_water_scn); q++) g_water_scn[n++] = *q;
        g_water_scn[n] = 0;
    }
    if (!(w.cell > 0.0f)) return;
    if (w.cell < 0.25f) w.cell = 0.25f;
    if (w.cell > 4.0f) w.cell = 4.0f;
    w.cell0 = w.cell;
    g_water_ground = 0;
    if (g_hat.count <= 0) {
        glview_log("water: no map (no ground)");
        return;
    }
    memset(&w.st, 0, sizeof(w.st));
    memset(&w.r, 0, sizeof(w.r));
    water_test_stats(g_test_wmap[0] >= 0.0f);
    /* the paved ground when the AIW's path gives no corridor over it */
    g_water_ground = !water_path_on_ground();
    key = water_key(w.cell);
    key = fnv1a64(key, &g_water_ground, sizeof(g_water_ground));
    key = fnv1a64(key, &w.shelter, sizeof(w.shelter));
    if (w.dry) {
        uint32_t v[3] = {WATER_SURF_VERSION, (uint32_t)w.dry, (uint32_t)w.sun};
        key = fnv1a64(key, v, sizeof(v));
    }
    ground_cache_path(scn, path, sizeof(path), "wtr");
    if (!rebuild) {
        int fd = plat_open(path, PLAT_O_READ);
        if (fd >= 0) {
            uint64_t head[2] = {0, 0};
            cached = ok = plat_read(fd, head, sizeof(head)) == (int)sizeof(head) && head[0] == 0x3152544157ull && head[1] == key &&
                          water_read(fd_io_read, &fd, &w.st);
            plat_close(fd);
        }
    }
    if (!ok) {
        /* the box of every quad, in whole tiles */
        water_quads_box(&w);
        w.tile_m = w.cell * (float)WATER_TILE;
        if (w.quads > 0) {
            water_map_grid(&w);
        } else {
            w.x0 = w.z0 = 0;
        }
        if (w.quads > 0 && w.r.tw > 0 && w.r.th > 0 && (int64_t)w.r.tw * w.r.th < (1 << 26)) ok = water_map(&w);
        if (ok) water_cache_write(scn, path, key);
    }
    water_line(line, sizeof(line));
    {
        size_t n = strlen(line);
        snprintf(line + n, sizeof(line) - n,
                 "; %s%.1f ms (the ground's queries %.1f ms; the roofs %.1f ms, %d meshes read again, %d of them for "
                 "the map alone, %u triangles over the map)%s",
                 cached ? "from the cache, " : "built, ", (double)(prof_now() - t0) / 1000.0, (double)w.t_sample / 1000.0, (double)w.t_roof / 1000.0,
                 w.roof_meshes, w.roof_detail, w.roof_tris, ok ? "" : " (no map: no memory or no corridor)");
        n = strlen(line);
        if (!cached)
            snprintf(line + n, sizeof(line) - n,
                     "; the corridor: %s, %d of the AIW's %d points' quads (%d path points linked to themselves joined to the file's next), %d pieces with the stalls and garages, %d tiles",
                     g_water_ground ? "the ground's paved triangles (no quad of the AIW's path over the ground)" : "the AIW's path", w.wp_quads, g_wp_count,
                     g_water_links, w.quads, w.nt);
    }
    glview_log(line);
    if (ok && w.dry) {
        snprintf(line, sizeof(line), "water: ~Dry Line's surface %s, ~Sun Drying's horizons %s (%u triangles of the scenery, %.1f ms)",
                 water_surface_present() ? "kept" : "none", water_surface_sun() ? "kept" : "none", w.shade_tris, (double)w.t_shade / 1000.0);
        glview_log(line);
    }
    if (ok && g_test_wmap[0] >= 0.0f) {
        water_picture_write(scn);
        water_ponds_log(glview_log, 12);
    }
}

/* The map's textures for ~Puddles (the programs of the PC's backend read them): a table of the tiles (a texel a tile:
   R and G the low bytes of its slot's column and row in the atlas, B their high nibbles, A 255 when the tile exists) and
   the atlas of the tiles' slots (water_tile_texels), sent again for the tiles whose water changed. */
static struct {
    unsigned table, atlas;
    int w, h, cols, made, failed;
    unsigned serial;
    uint8_t *rgba, *slot;
    /* ~Dry Line: the surface's atlas (water_surface_texels), the same slots */
    unsigned surf;
    unsigned surf_serial;
    uint8_t *srgba;
} g_wgpu;

void water_gpu_free(void) {
    if (g_wgpu.table) gfx_tex_free(g_wgpu.table);
    if (g_wgpu.atlas) gfx_tex_free(g_wgpu.atlas);
    if (g_wgpu.surf) gfx_tex_free(g_wgpu.surf);
    free(g_wgpu.rgba);
    free(g_wgpu.slot);
    free(g_wgpu.srgba);
    memset(&g_wgpu, 0, sizeof(g_wgpu));
}

void water_gpu_params(GfxSunShadow *s) {
    float x0, z0, cell;
    int tw, th, nt, t, first = 0, dirty = 0;
    if (!water_present() || g_wgpu.failed) return;
    water_grid(&x0, &z0, &cell, &tw, &th, &nt);
    if (nt <= 0) return;
    if (!g_wgpu.made) {
        uint8_t *table = calloc((size_t)tw * (size_t)th, 4);
        int i;
        g_wgpu.cols = nt < 128 ? nt : 128;
        g_wgpu.w = g_wgpu.cols * WATER_SLOT;
        g_wgpu.h = ((nt + g_wgpu.cols - 1) / g_wgpu.cols) * WATER_SLOT;
        g_wgpu.rgba = calloc((size_t)g_wgpu.w * (size_t)g_wgpu.h, 4);
        g_wgpu.slot = malloc((size_t)WATER_SLOT * WATER_SLOT * 4);
        if (!table || !g_wgpu.rgba || !g_wgpu.slot || g_wgpu.w > 16384 || g_wgpu.h > 16384 || tw > 16384 || th > 16384) {
            free(table);
            g_wgpu.failed = 1;
            glview_log("water: no textures for the puddles (memory or size)");
            return;
        }
        for (i = 0; i < tw * th; i++) {
            int u = water_tile_at(i % tw, i / tw);
            uint8_t *o = table + (size_t)i * 4;
            if (u < 0) continue;
            o[0] = (uint8_t)((u % g_wgpu.cols) & 255);
            o[1] = (uint8_t)((u / g_wgpu.cols) & 255);
            o[2] = (uint8_t)((((u % g_wgpu.cols) >> 8) & 15) | ((((u / g_wgpu.cols) >> 8) & 15) << 4));
            o[3] = 255;
        }
        g_wgpu.table = gfx_tex_face(table, tw, th).tex;
        free(table);
        g_wgpu.atlas = gfx_tex_face(g_wgpu.rgba, g_wgpu.w, g_wgpu.h).tex;
        if (!g_wgpu.table || !g_wgpu.atlas) {
            g_wgpu.failed = 1;
            glview_log("water: no textures for the puddles on this machine");
            return;
        }
        g_wgpu.made = 1;
        first = 1;
        g_wgpu.serial = water_serial() - 1u;
        {
            char line[200];
            snprintf(line, sizeof(line), "water: the puddles' textures made: the table %d x %d, the atlas %d x %d (%u KiB)", tw, th, g_wgpu.w, g_wgpu.h,
                     (unsigned)(((size_t)tw * (size_t)th + (size_t)g_wgpu.w * (size_t)g_wgpu.h) * 4u / 1024u));
            glview_log(line);
        }
    }
    if (water_serial() != g_wgpu.serial) {
        int j;
        uint64_t tt = prof_now();
        g_wgpu.serial = water_serial();
        for (t = 0; t < nt; t++) {
            int sx = (t % g_wgpu.cols) * WATER_SLOT, sy = (t / g_wgpu.cols) * WATER_SLOT;
            if (!water_tile_texels(t, g_wgpu.slot, first)) continue;
            for (j = 0; j < WATER_SLOT; j++)
                memcpy(g_wgpu.rgba + (((size_t)(sy + j) * (size_t)g_wgpu.w) + (size_t)sx) * 4, g_wgpu.slot + (size_t)j * WATER_SLOT * 4,
                       (size_t)WATER_SLOT * 4);
            /* a few tiles: their slots alone; many: the whole atlas at once below */
            if (++dirty <= 64) gfx_tex_write_rect(g_wgpu.atlas, g_wgpu.w, g_wgpu.h, g_wgpu.rgba, sx, sy, sx + WATER_SLOT, sy + WATER_SLOT);
        }
        if (dirty > 64) gfx_tex_write_rect(g_wgpu.atlas, g_wgpu.w, g_wgpu.h, g_wgpu.rgba, 0, 0, g_wgpu.w, g_wgpu.h);
        water_cost_add(WATER_COST_TEXELS, prof_now() - tt, (unsigned)dirty);
    }
    if (water_surface_present() && port_on(PORT_WET_TRACK_LOOK)) {
        /* ~Dry Line: the surface's atlas, made at its first use, then its tiles whose wetness or sun changed */
        int sfirst = 0;
        if (!g_wgpu.surf && !g_wgpu.srgba) {
            g_wgpu.srgba = calloc((size_t)g_wgpu.w * (size_t)g_wgpu.h, 4);
            if (g_wgpu.srgba) g_wgpu.surf = gfx_tex_face(g_wgpu.srgba, g_wgpu.w, g_wgpu.h).tex;
            sfirst = 1;
            g_wgpu.surf_serial = water_surface_serial() - 1u;
        }
        if (g_wgpu.surf && water_surface_serial() != g_wgpu.surf_serial) {
            int j, sd = 0;
            uint64_t tt = prof_now();
            g_wgpu.surf_serial = water_surface_serial();
            for (t = 0; t < nt; t++) {
                int sx = (t % g_wgpu.cols) * WATER_SLOT, sy = (t / g_wgpu.cols) * WATER_SLOT;
                if (!water_surface_texels(t, g_wgpu.slot, sfirst)) continue;
                for (j = 0; j < WATER_SLOT; j++)
                    memcpy(g_wgpu.srgba + (((size_t)(sy + j) * (size_t)g_wgpu.w) + (size_t)sx) * 4, g_wgpu.slot + (size_t)j * WATER_SLOT * 4,
                           (size_t)WATER_SLOT * 4);
                if (++sd <= 64) gfx_tex_write_rect(g_wgpu.surf, g_wgpu.w, g_wgpu.h, g_wgpu.srgba, sx, sy, sx + WATER_SLOT, sy + WATER_SLOT);
            }
            if (sd > 64) gfx_tex_write_rect(g_wgpu.surf, g_wgpu.w, g_wgpu.h, g_wgpu.srgba, 0, 0, g_wgpu.w, g_wgpu.h);
            water_cost_add(WATER_COST_STEXELS, prof_now() - tt, (unsigned)sd);
        }
        if (g_wgpu.surf) {
            s->dry[0] = 1.0f;
            s->dry[1] = weather_wet_off();
            s->dry_tex = g_wgpu.surf;
        }
    }
    s->wmap[0] = x0;
    s->wmap[1] = z0;
    s->wmap[2] = 1.0f / cell;
    s->wmap[3] = (float)g_wgpu.cols;
    s->wmap2[0] = (float)g_wgpu.w;
    s->wmap2[1] = (float)g_wgpu.h;
    s->wmap2[2] = (float)tw;
    s->wmap2[3] = (float)th;
    s->water_tex[0] = g_wgpu.table;
    s->water_tex[1] = g_wgpu.atlas;
}
