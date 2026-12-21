/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* ~Pit Crew Team Colours (port.h, crew.h crew_team_livery): the crew dressed in its car's colours (the set's
   masks, its regions and triangles, the coloured maps made). */
#include "crew.h"

#include "common.h"
#include "crewpack.h"
#include "crewtrolley.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "image.h"
#include "loadlock.h"
#include "plat.h"
#include "png.h"
#include "port.h"
#include "prof.h"
#include "scalar.h"
#include "settings.h"
#include "shaders.h"
#include "spin.h"
#include "third_party/cgltf.h"
#include "third_party/monocypher/monocypher.h"
#include "vec3.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crew_internal.h"

/* ---- ~Pit Crew Team Colours (port.h, crew.h crew_team_livery): the crew dressed in its car's colours ----

   A function of the port (the game's crew is one still mesh: spec_stands 8.2). The set's crew.ini names the materials
   that take the colours (TeamSuit=, TeamHelmet=: the coveralls, the helmet; the skin, the gloves and the shoes are never
   named by the pack and keep their own maps). One fixed motif for every car and every set, drawn on each named
   material's map from the model's own geometry at the set's load (team_build): each texel takes the body part its
   triangle covers there (the skin's weights and the bind pose):
   - the coveralls: the first colour on the body and the legs, the second on the sleeves (the arms' weights: the
     shoulders with them), the third in a band at the waist and at each cuff;
   - the helmet: the first colour on its shell, the second in a stripe over its top from front to back; its dark texels
     (the visor, the chin, the lining) keep their map;
   - the tool (TeamTool=: the wheel gun): the first colour on its dark body, the second on its red parts, as the mask
     its material names says (team_mask_load); its metal, its socket and its labels keep their map.
   A car's colours are its livery's (its body map, the generic slot wccarbody, as the game finds it for the car), read
   once per car at its load at a reduced level: its two or three most present colours far enough apart (crew_colours).
   The coloured map multiplies each texel's colour by its brightness against its region's mean in the neutral map, so the
   folds, seams and shading stay. Made once per set and colours (two cars of a team share them), at the side ~Pit Crew
   Team Colours gives (0: off, the set's own maps). */

typedef struct TeamMap {
    int set, mat;
    uint8_t col[3][3];
    unsigned tex, bytes;
} TeamMap;

static TeamMap *g_tmaps;
int g_ntmaps, g_tmaps_cap;
/* per slot (0 the player's car, CREW_SLOT_AI(i)): its colours (ok 1) and the sets they were made for (its car's, and
   the mate's that completes a set of Mods/PitCrew: crew_mods.c; -1 none) */
typedef struct TeamSlot {
    int ok, set, mate;
    uint8_t col[3][3];
} TeamSlot;
static TeamSlot *g_tslot;
static int g_ntslot;
uint64_t g_team_us;      /* the colours' and maps' time this track */
unsigned g_team_bytes, g_team_cars;

/* Made ahead on the models' load thread (crew_team_ahead), taken by the main thread (LOCK_TEAM_AHEAD): a livery's
   colours by its file and size, and the coloured maps made with them, until the main thread asks for them. */
typedef struct TeamLook {
    char file[112];
    size_t size;
    int ok;
    uint8_t col[3][3];
    float share[3];
} TeamLook;
static TeamLook *g_looks;
static int g_looks_n, g_looks_cap;
static TeamMap *g_ahead;
static int g_ahead_n, g_ahead_cap;
static int g_ahead_on; /* the sets are loaded: the load thread may read them */
static void team_ahead_free(void);

/* crew.ini TeamSuit= / TeamHelmet= / TeamTool=<mesh>[,<mesh>...]: the meshes (node or mesh names, as Meshes=) the motif
   colours, on whatever material each is drawn with (one material each in the full model, one shared map in the light
   one) */
static const char *const k_team_key[3] = {"TeamSuit", "TeamHelmet", "TeamTool"};

/* The car's colour (0 to 2) a region of the motif wears: the suit's and the helmet's regions 1 to 3 the first to the
   third, the tool's 4 and 5 the first and the second (regions of their own: the tool's dark plastic is not as bright as
   the cloth, and each region keeps its own mean brightness). */
static const int k_team_colour[TEAM_REGIONS] = {-1, 0, 1, 2, 0, 1};

void team_line(const char *val, int kind) {
    char buf[256], *p, *q;
    str_copy(buf, sizeof(buf), val);
    for (p = buf; p && *p; p = q) {
        q = strchr(p, ',');
        if (q) *q++ = 0;
        p = str_trim(p);
        if (!*p || g_set.team_parts >= TEAM_PARTS) continue;
        str_copy(g_set.team_mesh[g_set.team_parts], sizeof(g_set.team_mesh[0]), p);
        g_set.team_kind[g_set.team_parts++] = kind;
    }
}

/* A map as RGBA at a side of max_side at most: a DDS at its first stored level that small (or its last), anything else
   decoded then halved. A PNG only for a map of the set (set_map: image_bytes'; a car's livery is read as the game
   reads it, and the game reads no PNG). */
static int team_decode(const char *name, const uint8_t *data, size_t size, int max_side, int set_map, Image *out) {
    int w, h, l = 0;
    memset(out, 0, sizeof(*out));
    if (image_dds_size(data, size, &w, &h)) {
        int mips = 1, block = 0;
        if (!image_dds_info(data, size, &w, &h, &mips, &block)) mips = 1;
        while (l + 1 < mips && ((w >> l) > max_side || (h >> l) > max_side)) l++;
        return image_dds_decode_level(data, size, l, 0, out) && out->rgba;
    }
    if (set_map && png_is(data, size)) {
        /* halved as image_decode_level halves a picture it decodes (image_reduce) */
        return png_decode(data, size, out) && image_reduce(out, 0, max_side) && out->rgba;
    }
    return image_decode_level(name, data, size, 1, 0, 0, max_side, out) && out->rgba;
}

static float lum_of(const uint8_t *px) {
    return (0.299f * (float)px[0] + 0.587f * (float)px[1] + 0.114f * (float)px[2]) / 255.0f;
}

/* A vertex of a material's triangle for the motif: its bind place, normal, map coordinates and the arms' weight. */
typedef struct TeamVert {
    float p[3], n[3], uv[2], arm;
} TeamVert;

/* The node is in the subtree of an arm (its upper arm, crew.ini ArmL / ArmR): a sleeve and a hand. */
static int in_arm(int node) {
    int a, guard = 0;
    for (; node >= 0 && guard++ < NODES_MAX; node = g_set.node[node].parent) {
        for (a = 0; a < 2; a++) {
            if (g_set.arm[a][0] >= 0 && node == g_set.arm[a][0]) return 1;
        }
    }
    return 0;
}

/* A joint's place in the bind pose: the translation of its inverse bind matrix's inverse. */
static int joint_bind(const cgltf_data *d, int node, float out[3]) {
    cgltf_size s, j;
    for (s = 0; node >= 0 && s < d->skins_count; s++) {
        const cgltf_skin *sk = &d->skins[s];
        for (j = 0; j < sk->joints_count; j++) {
            float ibm[16], inv[16];
            if (node_index(d, sk->joints[j]) != node || !sk->inverse_bind_matrices) continue;
            cgltf_accessor_read_float(sk->inverse_bind_matrices, j, ibm, 16);
            m_inv(inv, ibm);
            out[0] = inv[12];
            out[1] = inv[13];
            out[2] = inv[14];
            return 1;
        }
    }
    return 0;
}

typedef struct TeamFrame {
    int have_hips, have_hand[2];
    float hips[3], hand[2][3], head_mid;
    Image mask;           /* the material's tool mask (team_mask_load), none: no rgba */
} TeamFrame;

/* The mask of a material's tool regions (crew.ini TeamTool=): the texture its extras name ({"team_mask": <texture>}), a
   PNG over the same map coordinates as the material's map, read at its own size (a region is never averaged). 0 none:
   the tool keeps its map. */
static int team_mask_load(const cgltf_data *d, const cgltf_material *m, Image *out) {
    const char *p = m->extras.data ? strstr(m->extras.data, "\"team_mask\"") : 0;
    const uint8_t *bytes;
    const char *name;
    size_t size;
    long t;
    memset(out, 0, sizeof(*out));
    if (!p || !(p = strchr(p, ':'))) return 0;
    t = strtol(p + 1, 0, 10);
    if (t < 0 || (cgltf_size)t >= d->textures_count) return 0;
    if (!image_bytes(d, &d->textures[t], &bytes, &size, &name) || !png_is(bytes, size)) return 0;
    return png_decode(bytes, size, out) && out->rgba;
}

/* The tool's region at a point of its map: the mask's nearest texel, its red channel dark (under 64) the map's own, mid
   grey the tool's first region, light (192 and over) its second. */
static int team_mask_region(const Image *mask, const float uv[2]) {
    int x, y, v;
    if (!mask->rgba || mask->width <= 0 || mask->height <= 0) return 0;
    x = (int)floorf(uv[0] * (float)mask->width);
    y = (int)floorf(uv[1] * (float)mask->height);
    x = ((x % mask->width) + mask->width) % mask->width;
    y = ((y % mask->height) + mask->height) % mask->height;
    v = mask->rgba[((size_t)y * (size_t)mask->width + (size_t)x) * 4];
    return v < 64 ? 0 : v < 192 ? 4 : 5;
}

/* The motif's region of a point of the map (k_team_colour: the car's colour each region wears; 0 the map's own); uv the
   point's map coordinates. */
static int team_region(int kind, const TeamFrame *f, const float p[3], const float n[3], const float uv[2], float arm, float lum) {
    if (kind == TEAM_TOOL) return team_mask_region(&f->mask, uv);
    if (kind == TEAM_HELMET) {
        if (lum < 0.40f) return 0;
        if (f->have_hips && fabsf(p[0] - f->hips[0]) < 0.022f && p[1] > f->head_mid) return 2;
        return 1;
    }
    if (arm >= 0.5f) {
        int a;
        for (a = 0; a < 2; a++) {
            float dx, dy, dz;
            if (!f->have_hand[a]) continue;
            dx = p[0] - f->hand[a][0];
            dy = p[1] - f->hand[a][1];
            dz = p[2] - f->hand[a][2];
            if (dx * dx + dy * dy + dz * dz < 0.07f * 0.07f) return 3;
        }
        return 2;
    }
    (void)n;
    if (f->have_hips && fabsf(p[1] - (f->hips[1] + 0.02f)) < 0.035f) return 3;
    return 1;
}

/* A triangle of the map: each texel whose centre it covers takes the region of its point (barycentric). */
static void team_tri(const TeamVert *v[3], int kind, const TeamFrame *f, int w, int h, const uint8_t *rgba, uint8_t *reg) {
    float x[3], y[3], area, minx, maxx, miny, maxy;
    int k, i0, i1, j0, j1, i, j;
    for (k = 0; k < 3; k++) {
        x[k] = v[k]->uv[0] * (float)w;
        y[k] = v[k]->uv[1] * (float)h;
    }
    area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (fabsf(area) < 1e-9f) return;
    minx = fminf(x[0], fminf(x[1], x[2]));
    maxx = fmaxf(x[0], fmaxf(x[1], x[2]));
    miny = fminf(y[0], fminf(y[1], y[2]));
    maxy = fmaxf(y[0], fmaxf(y[1], y[2]));
    i0 = (int)floorf(minx);
    i1 = (int)ceilf(maxx);
    j0 = (int)floorf(miny);
    j1 = (int)ceilf(maxy);
    for (j = j0; j <= j1; j++) {
        for (i = i0; i <= i1; i++) {
            float cx = (float)i + 0.5f, cy = (float)j + 0.5f, b0, b1, b2, p[3], n[3], arm, l, uv[2];
            int ti = ((i % w) + w) % w, tj = ((j % h) + h) % h, c;
            b1 = ((cx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (cy - y[0])) / area;
            b2 = ((x[1] - x[0]) * (cy - y[0]) - (cx - x[0]) * (y[1] - y[0])) / area;
            b0 = 1.0f - b1 - b2;
            if (b0 < -1e-4f || b1 < -1e-4f || b2 < -1e-4f) continue;
            for (c = 0; c < 3; c++) {
                p[c] = b0 * v[0]->p[c] + b1 * v[1]->p[c] + b2 * v[2]->p[c];
                n[c] = b0 * v[0]->n[c] + b1 * v[1]->n[c] + b2 * v[2]->n[c];
            }
            l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (l > 1e-6f) {
                for (c = 0; c < 3; c++) n[c] /= l;
            }
            arm = b0 * v[0]->arm + b1 * v[1]->arm + b2 * v[2]->arm;
            uv[0] = cx / (float)w;
            uv[1] = cy / (float)h;
            reg[(size_t)tj * w + ti] = (uint8_t)(team_region(kind, f, p, n, uv, arm, lum_of(rgba + ((size_t)tj * w + ti) * 4)) + 1);
        }
    }
}

/* A node is one of a part's meshes (crew.ini TeamSuit= / TeamHelmet=: its node's name or its mesh's). */
static int team_mesh_of(const cgltf_node *nd, int part) {
    return nd->mesh && ((nd->name && strcmp(nd->name, g_set.team_mesh[part]) == 0) ||
                        (nd->mesh->name && strcmp(nd->mesh->name, g_set.team_mesh[part]) == 0));
}

/* The triangles of a part's meshes drawn with a material (each mesh once) for the motif: pass 0 their height's range,
   pass 1 the regions. */
static void team_triangles(const cgltf_data *d, TeamSet *ts, int part, TeamFrame *f, int pass, float *ylo, float *yhi) {
    const cgltf_mesh *done[64];
    int ndone = 0, kind = g_set.team_kind[part];
    cgltf_size i, p;
    for (i = 0; i < d->nodes_count; i++) {
        const cgltf_node *nd = &d->nodes[i];
        int q, seen = 0;
        if (!team_mesh_of(nd, part)) continue;
        for (q = 0; q < ndone; q++) seen |= done[q] == nd->mesh;
        if (seen) continue;
        if (ndone < 64) done[ndone++] = nd->mesh;
        for (p = 0; p < nd->mesh->primitives_count; p++) {
            const cgltf_primitive *pr = &nd->mesh->primitives[p];
            const cgltf_accessor *pos = 0, *nrm = 0, *uv = 0, *jnt = 0, *wgt = 0;
            cgltf_size a, nv, ni, tri;
            if (!pr->material || (int)(pr->material - d->materials) != ts->mat || pr->type != cgltf_primitive_type_triangles) continue;
            for (a = 0; a < pr->attributes_count; a++) {
                const cgltf_attribute *at = &pr->attributes[a];
                if (at->type == cgltf_attribute_type_position) pos = at->data;
                else if (at->type == cgltf_attribute_type_normal) nrm = at->data;
                else if (at->type == cgltf_attribute_type_texcoord && at->index == 0) uv = at->data;
                else if (at->type == cgltf_attribute_type_joints && at->index == 0) jnt = at->data;
                else if (at->type == cgltf_attribute_type_weights && at->index == 0) wgt = at->data;
            }
            if (!pos || !nrm || !uv) continue;
            nv = pos->count;
            if (pass == 0) {
                for (a = 0; a < nv; a++) {
                    float q3[3];
                    cgltf_accessor_read_float(pos, a, q3, 3);
                    if (q3[1] < *ylo) *ylo = q3[1];
                    if (q3[1] > *yhi) *yhi = q3[1];
                }
                continue;
            }
            ni = pr->indices ? pr->indices->count : nv;
            for (tri = 0; tri + 2 < ni; tri += 3) {
                TeamVert tv[3];
                const TeamVert *vp[3];
                int k;
                for (k = 0; k < 3; k++) {
                    cgltf_size vi = pr->indices ? cgltf_accessor_read_index(pr->indices, tri + (cgltf_size)k) : tri + (cgltf_size)k;
                    cgltf_uint jj[4] = {0, 0, 0, 0};
                    float ww[4] = {0, 0, 0, 0};
                    int c;
                    if (vi >= nv) vi = 0;
                    cgltf_accessor_read_float(pos, vi, tv[k].p, 3);
                    cgltf_accessor_read_float(nrm, vi, tv[k].n, 3);
                    cgltf_accessor_read_float(uv, vi, tv[k].uv, 2);
                    tv[k].arm = 0;
                    if (jnt && wgt && nd->skin) {
                        cgltf_accessor_read_uint(jnt, vi, jj, 4);
                        cgltf_accessor_read_float(wgt, vi, ww, 4);
                        for (c = 0; c < 4; c++) {
                            if (ww[c] > 0 && jj[c] < nd->skin->joints_count && in_arm(node_index(d, nd->skin->joints[jj[c]]))) tv[k].arm += ww[c];
                        }
                    }
                    vp[k] = &tv[k];
                }
                team_tri(vp, kind, f, ts->w, ts->h, ts->rgba, ts->reg);
            }
        }
    }
}

/* One pass of the regions' growth: each texel of ts with no region takes the region of a neighbour (right, left,
   below, above) that had one before this pass (REGION_NEW marks those taken now, cleared at the pass's end). */
static void regions_grow(TeamSet *ts) {
    enum { REGION_NEW = 0x80 };
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    size_t px, n = (size_t)ts->w * (size_t)ts->h;
    int x, y, k;
    for (y = 0; y < ts->h; y++) {
        for (x = 0; x < ts->w; x++) {
            uint8_t *own = &ts->reg[(size_t)y * ts->w + x];
            if (*own) continue;
            for (k = 0; k < 4; k++) {
                int nx = x + dx[k], ny = y + dy[k];
                uint8_t beside;
                if (nx < 0 || ny < 0 || nx >= ts->w || ny >= ts->h) continue;
                beside = ts->reg[(size_t)ny * ts->w + nx];
                if (beside && beside < REGION_NEW) {
                    *own = (uint8_t)(beside | REGION_NEW);
                    break;
                }
            }
        }
    }
    for (px = 0; px < n; px++) ts->reg[px] &= (uint8_t)~REGION_NEW;
}

/* At the set's load: the materials the named meshes are drawn with, each one's neutral map at the coloured maps' side,
   and the motif of every named mesh on it. */
void team_build(const cgltf_data *d) {
    int side = (int)port_value(PORT_PIT_CREW_TEAM_COLOURS), t, part;
    TeamFrame f;
    memset(&f, 0, sizeof(f));
    g_set.team_n = 0;
    if (side > 0 && !g_set.team_named) {
        /* A set whose crew.ini has no TeamSuit= / TeamHelmet= line (a set made for an older pack, a player's own copy
           of it): the MakeHuman mechanic's coveralls and helmet when its model has them, the meshes the pack's sets
           name, so that every set made from that mechanic wears its car's colours; another model needs the lines, and a
           line given empty (TeamSuit=) leaves its set's own maps. */
        static const char *const def[2] = {"mh_coveralls", "mh_helmet"};
        cgltf_size i;
        for (t = 0; t < 2; t++) {
            for (i = 0; i < d->nodes_count; i++) {
                const cgltf_node *nd = &d->nodes[i];
                if (nd->mesh && ((nd->name && strcmp(nd->name, def[t]) == 0) || (nd->mesh->name && strcmp(nd->mesh->name, def[t]) == 0))) break;
            }
            if (i < d->nodes_count) team_line(def[t], t == 0 ? TEAM_SUIT : TEAM_HELMET);
        }
        if (g_set.team_parts) crew_say("pitcrew: set %s: no TeamSuit= / TeamHelmet= line: the MakeHuman mechanic's meshes take the colours (%d)", g_set.name, g_set.team_parts);
    }
    if (side <= 0 || !g_set.team_parts) return;
    f.have_hips = g_set.hips >= 0 && joint_bind(d, g_set.hips, f.hips);
    for (t = 0; t < 2; t++) f.have_hand[t] = g_set.arm[t][2] >= 0 && joint_bind(d, g_set.arm[t][2], f.hand[t]);
    /* the materials of the named meshes */
    for (part = 0; part < g_set.team_parts; part++) {
        cgltf_size i, p;
        int found = 0;
        for (i = 0; i < d->nodes_count; i++) {
            const cgltf_node *nd = &d->nodes[i];
            if (!team_mesh_of(nd, part)) continue;
            found = 1;
            for (p = 0; p < nd->mesh->primitives_count; p++) {
                const cgltf_primitive *pr = &nd->mesh->primitives[p];
                int mat = pr->material ? (int)(pr->material - d->materials) : -1, k, have = 0;
                if (mat < 0 || mat >= g_set.nmats) continue;
                for (k = 0; k < g_set.team_n; k++) have |= g_set.team[k].mat == mat;
                if (!have && g_set.team_n < TEAM_MATS) {
                    memset(&g_set.team[g_set.team_n], 0, sizeof(TeamSet));
                    g_set.team[g_set.team_n++].mat = mat;
                }
            }
        }
        if (!found)
            crew_say("pitcrew: set %s: %s=%s: no such mesh in the model: skipped", g_set.name, k_team_key[g_set.team_kind[part]], g_set.team_mesh[part]);
    }
    for (t = 0; t < g_set.team_n; t++) {
        TeamSet *ts = &g_set.team[t];
        const cgltf_material *m = &d->materials[ts->mat];
        const cgltf_texture *tx = m->has_pbr_metallic_roughness ? m->pbr_metallic_roughness.base_color_texture.texture : 0;
        const uint8_t *bytes;
        const char *name;
        size_t size, px, n;
        Image im;
        float sum[TEAM_REGIONS] = {0}, cnt[TEAM_REGIONS] = {0};
        char tool[64] = "";
        int pass, has_mask;
        if (!image_bytes(d, tx, &bytes, &size, &name) || !team_decode(name, bytes, size, side, 1, &im)) {
            crew_say("pitcrew: set %s: material %s: its map cannot be read for the team colours: left as it is", g_set.name, g_set.mats[ts->mat].name);
            ts->w = 0;
            continue;
        }
        ts->w = im.width;
        ts->h = im.height;
        ts->rgba = im.rgba;
        n = (size_t)ts->w * (size_t)ts->h;
        ts->reg = calloc(n, 1);
        if (!ts->reg) {
            ts->w = 0;
            continue;
        }
        /* the tool's mask (none: the tool's texels keep the map's own) */
        has_mask = team_mask_load(d, m, &f.mask);
        for (part = 0; part < g_set.team_parts; part++) {
            float ylo = 1e9f, yhi = -1e9f;
            team_triangles(d, ts, part, &f, 0, &ylo, &yhi);
            /* the helmet's middle height: its stripe goes over the part above it */
            f.head_mid = 0.5f * (ylo + yhi);
            team_triangles(d, ts, part, &f, 1, &ylo, &yhi);
        }
        image_free(&f.mask);
        /* the texels no triangle covers take a neighbour's region (the filtering and the levels read across an island's
           edge), four passes; the rest keep the map's own */
        for (pass = 0; pass < 4; pass++) regions_grow(ts);
        for (px = 0; px < n; px++) {
            int r = ts->reg[px] ? ts->reg[px] - 1 : 0;
            ts->reg[px] = (uint8_t)r;
            sum[r] += lum_of(ts->rgba + px * 4);
            cnt[r] += 1.0f;
        }
        for (pass = 1; pass < TEAM_REGIONS; pass++) ts->lref[pass] = cnt[pass] > 0 && sum[pass] > 0 ? sum[pass] / cnt[pass] : 1.0f;
        /* the tool's regions said only for a material with its mask */
        if (has_mask) snprintf(tool, sizeof(tool), ", the tool's %.1f%% / %.1f%% (its mask)", 100.0f * cnt[4] / (float)n, 100.0f * cnt[5] / (float)n);
        crew_say("pitcrew: set %s: team colours: material %s at %dx%d: the motif's regions %.0f%% / %.0f%% / %.0f%%%s of the map, the map's own %.0f%%",
            g_set.name, g_set.mats[ts->mat].name, ts->w, ts->h, 100.0f * cnt[1] / (float)n, 100.0f * cnt[2] / (float)n, 100.0f * cnt[3] / (float)n,
            tool, 100.0f * cnt[0] / (float)n);
    }
}

void team_free_set(void) {
    int t;
    for (t = 0; t < g_set.team_n; t++) {
        free(g_set.team[t].reg);
        free(g_set.team[t].rgba);
    }
    g_set.team_n = 0;
}

/* Every coloured map and every car's colours given back (the track's unload). */
void team_free(void) {
    int i;
    team_ahead_free();
    for (i = 0; i < g_ntmaps; i++) {
        if (g_tmaps[i].tex) glview_free_tex(g_tmaps[i].tex);
    }
    free(g_tmaps);
    g_tmaps = 0;
    g_ntmaps = g_tmaps_cap = 0;
    free(g_tslot);
    g_tslot = 0;
    g_ntslot = 0;
    g_team_us = 0;
    g_team_bytes = g_team_cars = 0;
}

/* A car's colours from its livery's body map (port feature): the map at a level of 64 texels a side at most, its
   transparent texels left out (all of them transparent: none left out), each texel in one of 512 boxes (3 bits a
   channel); the first colour the fullest box's mean, the second the box whose count times its distance to the first
   (up to 0.5, RGB 0..1) times 0.5 + its chroma is the largest, the third the same against both, each at least 0.3 from
   those before; then
   each colour the mean of the lit half of the texels nearest to it (one pass: deterministic). A colour not found: the first's shade
   (darker for a light colour, lighter for a dark one), then white or near-black. share: each colour's part of the map. */
static int crew_colours(const char *name, const uint8_t *data, size_t size, uint8_t out[3][3], float share[3]) {
    Image im;
    int n, i, k, c, b, best, any_opaque = 0, use_alpha, have[3] = {0, 0, 0};
    float (*sum)[3], *cnt, col[3][3], acc[3][3], num[3];
    if (!team_decode(name, data, size, 64, 0, &im)) return 0;
    sum = calloc(512, sizeof(*sum));
    cnt = calloc(512, sizeof(float));
    if (!sum || !cnt) {
        free(sum);
        free(cnt);
        image_free(&im);
        return 0;
    }
    n = im.width * im.height;
    for (i = 0; i < n; i++) any_opaque |= im.rgba[i * 4 + 3] >= 128;
    use_alpha = any_opaque;
    for (i = 0; i < n; i++) {
        const uint8_t *p = im.rgba + i * 4;
        if (use_alpha && p[3] < 128) continue;
        b = (p[0] >> 5) << 6 | (p[1] >> 5) << 3 | (p[2] >> 5);
        for (c = 0; c < 3; c++) sum[b][c] += (float)p[c] / 255.0f;
        cnt[b] += 1.0f;
    }
    for (k = 0; k < 3; k++) {
        float score = 0;
        best = -1;
        for (b = 0; b < 512; b++) {
            float s, dmin = 1e9f, m[3];
            if (cnt[b] <= 0) continue;
            for (c = 0; c < 3; c++) m[c] = sum[b][c] / cnt[b];
            for (i = 0; i < k; i++) {
                float d0, d1, d2, d;
                if (!have[i]) continue;
                d0 = m[0] - col[i][0];
                d1 = m[1] - col[i][1];
                d2 = m[2] - col[i][2];
                d = sqrtf(d0 * d0 + d1 * d1 + d2 * d2);
                if (d < dmin) dmin = d;
            }
            if (k > 0 && dmin < 0.3f) continue;
            s = cnt[b] * (k == 0 ? 1.0f : (dmin / 0.5f < 1.0f ? dmin / 0.5f : 1.0f));
            if (k > 0) {
                /* a team's colour rather than a grey: the box's chroma (its largest channel less its smallest) weighs in */
                float hi = fmaxf(m[0], fmaxf(m[1], m[2])), lo = fminf(m[0], fminf(m[1], m[2]));
                s *= 0.5f + (hi - lo);
            }
            if (s > score) {
                score = s;
                best = b;
            }
        }
        if (best >= 0) {
            for (c = 0; c < 3; c++) col[k][c] = sum[best][c] / cnt[best];
            have[k] = 1;
        }
    }
    free(sum);
    free(cnt);
    if (!have[0]) {
        image_free(&im);
        return 0;
    }
    /* each colour the mean of the texels nearest to it, of their lit half (at or above their mean brightness: the
       shading a livery's map carries left out, the crew's own map gives it again) */
    {
        uint8_t *who = malloc((size_t)n);
        float lsum[3] = {0, 0, 0};
        if (!who) {
            image_free(&im);
            return 0;
        }
        memset(num, 0, sizeof(num));
        for (i = 0; i < n; i++) {
            const uint8_t *p = im.rgba + i * 4;
            float q[3], dbest = 1e9f;
            int kb = 0;
            who[i] = 255;
            if (use_alpha && p[3] < 128) continue;
            for (c = 0; c < 3; c++) q[c] = (float)p[c] / 255.0f;
            for (k = 0; k < 3; k++) {
                float d = 0;
                if (!have[k]) continue;
                for (c = 0; c < 3; c++) d += (q[c] - col[k][c]) * (q[c] - col[k][c]);
                if (d < dbest) {
                    dbest = d;
                    kb = k;
                }
            }
            who[i] = (uint8_t)kb;
            lsum[kb] += lum_of(p);
            num[kb] += 1.0f;
        }
        for (k = 0; k < 3; k++) share[k] = num[k] / (float)(n > 0 ? n : 1);
        memset(acc, 0, sizeof(acc));
        memset(num, 0, sizeof(num));
        for (i = 0; i < n; i++) {
            const uint8_t *p = im.rgba + i * 4;
            int kb = who[i];
            if (kb > 2 || lum_of(p) * share[kb] * (float)n < lsum[kb]) continue;
            for (c = 0; c < 3; c++) acc[kb][c] += (float)p[c] / 255.0f;
            num[kb] += 1.0f;
        }
        for (k = 0; k < 3; k++) {
            if (have[k] && num[k] > 0) {
                for (c = 0; c < 3; c++) col[k][c] = acc[k][c] / num[k];
            }
        }
        free(who);
    }
    for (k = 1; k < 3; k++) {
        float l = 0.299f * col[0][0] + 0.587f * col[0][1] + 0.114f * col[0][2];
        if (have[k]) continue;
        share[k] = 0;
        for (c = 0; c < 3; c++) {
            if (k == 1) col[1][c] = l > 0.5f ? col[0][c] * 0.55f : col[0][c] + (1.0f - col[0][c]) * 0.6f;
            else col[2][c] = l > 0.5f ? 0.12f : 0.95f;
        }
    }
    for (k = 0; k < 3; k++) {
        for (c = 0; c < 3; c++) out[k][c] = (uint8_t)(col[k][c] * 255.0f + 0.5f);
    }
    image_free(&im);
    return 1;
}

/* A set material's map coloured with these colours (its texture made: on the load thread, ahead), 0 none. */
static TeamMap team_map_make(int set, int t, const uint8_t col[3][3]) {
    const TeamSet *ts = &g_crew_sets[set].team[t];
    TeamMap m;
    uint8_t *px;
    size_t i, n;
    memset(&m, 0, sizeof(m));
    m.set = set;
    m.mat = ts->mat;
    memcpy(m.col, col, 9);
    if (!ts->w || !ts->rgba) return m;
    n = (size_t)ts->w * ts->h;
    px = malloc(n * 4);
    if (!px) return m;
    for (i = 0; i < n; i++) {
        const uint8_t *s = ts->rgba + i * 4;
        int r = ts->reg[i], c;
        float k;
        if (!r) {
            memcpy(px + i * 4, s, 4);
            continue;
        }
        k = lum_of(s) / ts->lref[r];
        for (c = 0; c < 3; c++) {
            float v = (float)col[k_team_colour[r]][c] * k;
            px[i * 4 + c] = (uint8_t)(v > 255.0f ? 255 : v < 0 ? 0 : (int)(v + 0.5f));
        }
        px[i * 4 + 3] = s[3];
    }
    m.tex = glview_upload_rgba_mips(px, ts->w, ts->h, 1, 1).tex;
    m.bytes = (unsigned)(n * 4 + n * 4 / 3);
    free(px);
    return m;
}

/* The map of those set, material and colours made ahead, taken from the load thread's list (main thread). */
static int ahead_map_take(int set, int mat, const uint8_t col[3][3], TeamMap *out) {
    int i, got = 0;
    load_lock(LOCK_TEAM_AHEAD);
    for (i = 0; i < g_ahead_n && !got; i++) {
        if (g_ahead[i].set != set || g_ahead[i].mat != mat || memcmp(g_ahead[i].col, col, 9) != 0) continue;
        *out = g_ahead[i];
        g_ahead[i] = g_ahead[--g_ahead_n];
        got = 1;
    }
    load_unlock(LOCK_TEAM_AHEAD);
    return got;
}

/* The coloured map of a set's material for these colours, made once (shared by the cars that wear the same). */
static unsigned team_map(int set, int t, const uint8_t col[3][3]) {
    const TeamSet *ts = &g_crew_sets[set].team[t];
    TeamMap m;
    int i;
    for (i = 0; i < g_ntmaps; i++) {
        const TeamMap *m0 = &g_tmaps[i];
        if (m0->set == set && m0->mat == ts->mat && memcmp(m0->col, col, 9) == 0) return m0->tex;
    }
    if (!ahead_map_take(set, ts->mat, col, &m)) m = team_map_make(set, t, col);
    if (!m.tex) return 0;
    if (g_ntmaps == g_tmaps_cap) {
        g_tmaps_cap = g_tmaps_cap ? g_tmaps_cap * 2 : 16;
        g_tmaps = xrealloc(g_tmaps, (size_t)g_tmaps_cap * sizeof(TeamMap));
    }
    g_tmaps[g_ntmaps++] = m;
    g_team_bytes += m.bytes;
    return m.tex;
}

/* A livery's colours made ahead for that file (its name and size), copied out: 1 when there are some. */
static int ahead_look(const char *file, size_t size, uint8_t col[3][3], float share[3], int *ok) {
    int i, got = 0;
    load_lock(LOCK_TEAM_AHEAD);
    for (i = 0; i < g_looks_n && !got; i++) {
        if (g_looks[i].size != size || strcmp(g_looks[i].file, file) != 0) continue;
        memcpy(col, g_looks[i].col, 9);
        memcpy(share, g_looks[i].share, sizeof(g_looks[i].share));
        *ok = g_looks[i].ok;
        got = 1;
    }
    load_unlock(LOCK_TEAM_AHEAD);
    return got;
}

/* The sets a car's crew can take, whatever its kind (set_for, and the mate of each: crew_mods.c), each once. */
static int team_sets_any_kind(int sets[2 * 4]) {
    static const int k_kinds[4] = {-1, CAR_OPEN, CAR_CLOSED, CAR_STOCK};
    int n = 0, k, i, s, pair;
    for (k = 0; k < 4; k++) {
        for (pair = 0; pair < 2; pair++) {
            s = pair ? crew_mods_mate(set_for(k_kinds[k])) : set_for(k_kinds[k]);
            for (i = 0; i < n && s >= 0 && sets[i] != s; i++) {
            }
            if (s >= 0 && i == n && g_crew_sets[s].team_n > 0) sets[n++] = s;
        }
    }
    return n;
}

/* The sets whose maps crew_team_ahead makes, 0 when it makes none. */
static int team_ahead_sets(int sets[2 * 4]) {
    int n = 0;
    load_lock(LOCK_TEAM_AHEAD);
    /* read while the sets stay: team_free waits for the load thread's model before it lets them go */
    if (g_ahead_on && crew_drawn() && port_value(PORT_PIT_CREW_TEAM_COLOURS) > 0 && port_on(PORT_AI_PIT_CREWS)) {
        n = team_sets_any_kind(sets);
    }
    load_unlock(LOCK_TEAM_AHEAD);
    return n;
}

int crew_team_ahead_wanted(void) {
    int sets[2 * 4];
    return load_thread() && team_ahead_sets(sets) > 0;
}

void crew_team_ahead(const char *file, const uint8_t *data, size_t size) {
    TeamLook look;
    int sets[2 * 4], n, k, t;
    if (!file || !file[0] || !data || !size || !load_thread()) return;
    n = team_ahead_sets(sets);
    if (!n) return;
    memset(&look, 0, sizeof(look));
    str_copy(look.file, sizeof(look.file), file);
    look.size = size;
    look.ok = crew_colours(file, data, size, look.col, look.share);
    load_lock(LOCK_TEAM_AHEAD);
    if (LIST_ROOM(g_looks, g_looks_cap, g_looks_n + 1)) g_looks[g_looks_n++] = look;
    load_unlock(LOCK_TEAM_AHEAD);
    for (k = 0; look.ok && k < n; k++) {
        for (t = 0; t < g_crew_sets[sets[k]].team_n; t++) {
            TeamMap m;
            int room;
            /* its place first (the main thread only takes from the list): a map made is always kept */
            load_lock(LOCK_TEAM_AHEAD);
            room = LIST_ROOM(g_ahead, g_ahead_cap, g_ahead_n + 1);
            load_unlock(LOCK_TEAM_AHEAD);
            if (!room) return;
            m = team_map_make(sets[k], t, look.col);
            if (!m.tex) continue;
            load_lock(LOCK_TEAM_AHEAD);
            g_ahead[g_ahead_n++] = m;
            load_unlock(LOCK_TEAM_AHEAD);
        }
    }
}

void team_ahead_open(void) {
    load_lock(LOCK_TEAM_AHEAD);
    g_ahead_on = 1;
    load_unlock(LOCK_TEAM_AHEAD);
}

/* What was made ahead let go, once the load thread's model is done (it may be reading the sets). */
static void team_ahead_free(void) {
    int i;
    load_lock(LOCK_TEAM_AHEAD);
    g_ahead_on = 0;
    load_unlock(LOCK_TEAM_AHEAD);
    async_loads_hold();
    for (i = 0; i < g_ahead_n; i++) {
        if (g_ahead[i].tex) glview_free_tex(g_ahead[i].tex);
    }
    free(g_ahead);
    free(g_looks);
    g_ahead = 0;
    g_looks = 0;
    g_ahead_n = g_ahead_cap = g_looks_n = g_looks_cap = 0;
    async_loads_release();
}

void crew_team_livery(int slot, int kind, const char *file, const uint8_t *data, size_t size) {
    uint64_t t0 = prof_now();
    TeamSlot *ts;
    uint8_t col[3][3];
    float share[3] = {0, 0, 0};
    int set, mate, t, made = 0;
    if (!crew_active() || slot < 0 || port_value(PORT_PIT_CREW_TEAM_COLOURS) <= 0) return;
    if (slot >= g_ntslot) {
        int n = slot + 1 > 2 * g_ntslot ? slot + 1 : 2 * g_ntslot;
        g_tslot = xrealloc(g_tslot, (size_t)n * sizeof(TeamSlot));
        memset(g_tslot + g_ntslot, 0, (size_t)(n - g_ntslot) * sizeof(TeamSlot));
        g_ntslot = n;
    }
    ts = &g_tslot[slot];
    set = set_for(kind);
    mate = crew_mods_mate(set);
    ts->ok = 0;
    if (!data || !size || !(g_crew_sets[set].team_n || (mate >= 0 && g_crew_sets[mate].team_n))) made = -1;
    else if (!ahead_look(file ? file : "", size, col, share, &made)) {
        made = crew_colours(file ? file : "", data, size, col, share);
    }
    if (made <= 0) {
        crew_say("pitcrew: team colours: crew %d: %s: no colours (the set's own maps)", slot, file && file[0] ? file : "no livery map");
        return;
    }
    made = 0;
    for (t = 0; t < g_crew_sets[set].team_n; t++) made += team_map(set, t, col) != 0;
    for (t = 0; mate >= 0 && t < g_crew_sets[mate].team_n; t++) made += team_map(mate, t, col) != 0;
    ts->ok = made > 0;
    ts->set = set;
    ts->mate = mate;
    memcpy(ts->col, col, sizeof(col));
    g_team_cars++;
    g_team_us += prof_now() - t0;
    crew_say("pitcrew: team colours: crew %d (set %s): livery %s: #%02X%02X%02X %.0f%%, #%02X%02X%02X %.0f%%, #%02X%02X%02X %.0f%% of the map; %d maps, "
        "%.2f ms", slot, g_crew_sets[set].name, file ? file : "", col[0][0], col[0][1], col[0][2], 100.0f * share[0], col[1][0], col[1][1], col[1][2],
        100.0f * share[1], col[2][0], col[2][1], col[2][2], 100.0f * share[2], made, (float)(prof_now() - t0) / 1000.0f);
}

/* The coloured map an instance's material wears: its car's colours made for its set, 0 none. */
unsigned team_tex(int slot, int set, int mat) {
    int t;
    if (slot < 0 || slot >= g_ntslot || !g_tslot[slot].ok) return 0;
    if (g_tslot[slot].set != set && g_tslot[slot].mate != set) return 0;
    for (t = 0; t < g_crew_sets[set].team_n; t++) {
        if (g_crew_sets[set].team[t].mat == mat) return team_map(set, t, g_tslot[slot].col);
    }
    return 0;
}
