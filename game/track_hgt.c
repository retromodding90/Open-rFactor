/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* ~Height Grids (port.h): a scene's HeightFile lines, a grid of 16-bit heights made into a mesh at the track's load,
   the same mesh as a GMT's for the drawing, the collision and the ground (PORTING "Large scenes: regions, shared
   meshes, scaled instances and height grids (port choices)": the file's layout, the triangles, the uv sets). */
/* What track_internal.h's declarations need, then what this file uses. */
#include "track.h"
#include "glview.h"
#include "hat.h"
#include "mas.h"
#include "matreg.h"
#include "omni.h"
#include "shaders.h"
#include "shadows.h"
#include "sky.h"
#include "texanim.h"

#include "byteorder.h"
#include "gmt.h"
#include "plat.h"
#include "vec3.h"
#include "track_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define HGT_HEAD 120          /* the header's bytes before the heights */
#define HGT_MAX_SIDE 4097     /* heights along a side at most */
#define HGT_MAX_HEIGHTS 4194304u
#define HGT_BLOCK 128         /* cells along a side of one primitive: 129 x 129 vertices, under the GMT's 65,535 */
#define HGT_ALPHA 0x1u        /* flags: one alpha byte a height follows the heights */
#define HGT_UV_SETS 0x2u      /* flags: uv sets 1 to 3 of their own follow (u0, v0, du, dv each), else the header's */
#define HGT_UV_SETS_BYTES 48
#define HGT_SKIRT 0x4u        /* flags: a skirt depth a border cell follows (16 bits, centimetres): hgt_skirt_prim */
/* A primitive's streams as the GMT writers give a triangle list: positions, the four uv sets, 32-byte vertices. */
#define HGT_PRIM_TAG (0x20000000u | 0x4000u | 0x10u | 0x1u)
#define HGT_MESH_LISTS 0x20u  /* the mesh's flag: its primitives are triangle lists */

typedef struct Hgt {
    int cols, rows;
    float x0, z0, dx, dz, y0, dy;
    float uv[4][4];         /* each uv set's u0, v0, du, dv */
    uint32_t flags;
    char material[64];
    const uint8_t *heights; /* rows x cols, 16 bits, little-endian */
    const uint8_t *alpha;   /* rows x cols, or 0 */
    const uint8_t *skirt;   /* the border cells' skirt depths (hgt_border_cells of them, 16 bits), or 0 */
} Hgt;

/* The cells along the grid's four sides: its first row's, its last row's, its first column's, its last column's. */
static size_t hgt_border_cells(const Hgt *g) {
    return 2u * (size_t)(g->cols - 1) + 2u * (size_t)(g->rows - 1);
}

/* The header read and checked against the file's size; 0 when the file is not a height grid this reader takes. */
static int hgt_head(const uint8_t *d, size_t size, Hgt *g) {
    size_t n, need, sets, skirt;
    int s, k;
    if (size < HGT_HEAD || memcmp(d, "HGT1", 4) != 0) return 0;
    g->cols = (int)read_le32(d + 4);
    g->rows = (int)read_le32(d + 8);
    if (g->cols < 2 || g->rows < 2 || g->cols > HGT_MAX_SIDE || g->rows > HGT_MAX_SIDE) return 0;
    n = (size_t)g->cols * (size_t)g->rows;
    if (n > HGT_MAX_HEIGHTS) return 0;
    g->x0 = read_le_float(d + 12), g->z0 = read_le_float(d + 16);
    g->dx = read_le_float(d + 20), g->dz = read_le_float(d + 24);
    g->y0 = read_le_float(d + 28), g->dy = read_le_float(d + 32);
    for (k = 0; k < 4; k++) g->uv[0][k] = read_le_float(d + 36 + 4 * k);
    g->flags = read_le32(d + 52);
    memcpy(g->material, d + 56, sizeof(g->material));
    g->material[sizeof(g->material) - 1] = 0;
    if (!(fabsf(g->dx) > 0.0f) || !(fabsf(g->dz) > 0.0f) || !g->material[0]) return 0;
    sets = HGT_HEAD + n * 2 + ((g->flags & HGT_ALPHA) ? n : 0);
    skirt = sets + ((g->flags & HGT_UV_SETS) ? HGT_UV_SETS_BYTES : 0);
    need = skirt + ((g->flags & HGT_SKIRT) ? 2u * hgt_border_cells(g) : 0);
    if (size < need) return 0;
    g->heights = d + HGT_HEAD;
    g->alpha = (g->flags & HGT_ALPHA) ? d + HGT_HEAD + n * 2 : 0;
    g->skirt = (g->flags & HGT_SKIRT) ? d + skirt : 0;
    for (s = 1; s < 4; s++) {
        for (k = 0; k < 4; k++) {
            size_t at = sets + (size_t)(16 * (s - 1) + 4 * k);
            g->uv[s][k] = (g->flags & HGT_UV_SETS) ? read_le_float(d + at) : g->uv[0][k];
        }
    }
    return 1;
}

static float hgt_y(const Hgt *g, int c, int r) {
    const uint8_t *p = g->heights + ((size_t)r * (size_t)g->cols + (size_t)c) * 2;
    return g->y0 + (float)(p[0] | (p[1] << 8)) * g->dy;
}

/* The ground's normal at a height: the slopes by central differences (one-sided at the edges), steps of either sign. */
static void hgt_normal(const Hgt *g, int c, int r, float n[3]) {
    int c0 = c > 0 ? c - 1 : c, c1 = c + 1 < g->cols ? c + 1 : c;
    int r0 = r > 0 ? r - 1 : r, r1 = r + 1 < g->rows ? r + 1 : r;
    float sx = (hgt_y(g, c1, r) - hgt_y(g, c0, r)) / ((float)(c1 - c0) * g->dx);
    float sz = (hgt_y(g, c, r1) - hgt_y(g, c, r0)) / ((float)(r1 - r0) * g->dz);
    n[0] = -sx;
    n[1] = 1.0f;
    n[2] = -sz;
    v3_unit(n, 0.0f);
}

/* The material: the first one of the GMT file the header names, read through the scene's window, with that file's
   header flags (lit by the scene's omni lights...). */
static int hgt_material(const Hgt *g, GmtMaterial *out, uint32_t *flags) {
    uint8_t *data = 0;
    size_t size = 0;
    GmtMesh m;
    int ok;
    if (!pull(g->material, &data, &size)) return 0;
    ok = gmt_parse_full_owned(data, size, &m) && m.material_count > 0;
    if (ok) *out = m.materials[0], *flags = m.flags;
    gmt_free(&m);
    free(data);
    return ok;
}

/* Vertex k of a primitive: the height at column gc and row gr, its normal and its uv (the four sets and the colour
   too when full: white, its alpha the grid's alpha byte, 255 without). */
static void hgt_vertex(const Hgt *g, int gc, int gr, int full, GmtPrim *p, int k) {
    float *v = p->verts + (size_t)k * 8;
    size_t at = (size_t)gr * (size_t)g->cols + (size_t)gc;
    int s;
    v[0] = g->x0 + (float)gc * g->dx;
    v[1] = hgt_y(g, gc, gr);
    v[2] = g->z0 + (float)gr * g->dz;
    hgt_normal(g, gc, gr, v + 3);
    v[6] = g->uv[0][0] + (float)gc * g->uv[0][2];
    v[7] = g->uv[0][1] + (float)gr * g->uv[0][3];
    if (!full) return;
    for (s = 0; s < 4; s++) {
        p->uv4[(size_t)k * 8 + (size_t)s * 2] = g->uv[s][0] + (float)gc * g->uv[s][2];
        p->uv4[(size_t)k * 8 + (size_t)s * 2 + 1] = g->uv[s][1] + (float)gr * g->uv[s][3];
    }
    p->colors[(size_t)k * 2] = 0x00FFFFFFu | ((uint32_t)(g->alpha ? g->alpha[at] : 255) << 24);
    p->colors[(size_t)k * 2 + 1] = 0;
}

/* The six indices of a cell of a primitive nc cells wide: two triangles cut from its corner (c, r) to (c + 1, r + 1),
   turned over (flip) when the grid's steps have opposite signs, so that the front faces look up. */
static void hgt_cell(int c, int r, int nc, int flip, uint16_t *out) {
    uint16_t a = (uint16_t)(r * (nc + 1) + c), b = (uint16_t)(a + 1);
    uint16_t d = (uint16_t)(a + nc + 1), e = (uint16_t)(d + 1);
    uint16_t t[6] = {a, b, e, a, e, d};
    if (flip) t[1] = e, t[2] = b, t[4] = d, t[5] = e;
    memcpy(out, t, sizeof(t));
}

/* One primitive: the cells [c0, c0 + nc) x [r0, r0 + nr), two triangles a cell cut from (c, r) to (c + 1, r + 1), front
   faces up (the game's winding: minus the corners' cross product faces the normal). full: the four uv sets and the
   colours too, as gmt_parse_full gives them. */
typedef void *(*HgtAlloc)(size_t bytes, int triangles);

static int hgt_prim(const Hgt *g, int c0, int r0, int nc, int nr, int full, HgtAlloc alloc, GmtPrim *p) {
    int vc = (nc + 1) * (nr + 1), c, r, k = 0, flip = (g->dx > 0.0f) != (g->dz > 0.0f);
    memset(p, 0, sizeof(*p));
    p->vcount = vc;
    p->icount = nc * nr * 6;
    p->tag = HGT_PRIM_TAG;
    p->verts = alloc((size_t)vc * 8 * sizeof(float), 1);
    p->indices = alloc((size_t)p->icount * sizeof(uint16_t), 1);
    if (full) {
        p->uv4 = alloc((size_t)vc * 8 * sizeof(float), 0);
        p->colors = alloc((size_t)vc * 2 * sizeof(uint32_t), 0);
    }
    if (!p->verts || !p->indices || (full && (!p->uv4 || !p->colors))) return 0;
    for (r = 0; r <= nr; r++) {
        for (c = 0; c <= nc; c++, k++) hgt_vertex(g, c0 + c, r0 + r, full, p, k);
    }
    k = 0;
    for (r = 0; r < nr; r++) {
        for (c = 0; c < nc; c++, k += 6) hgt_cell(c, r, nc, flip, p->indices + k);
    }
    return 1;
}

/* The mesh's place, its sphere (round the vertices' box) and its counts. */
static void hgt_bounds(GmtMesh *mesh) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, r2 = 0.0f;
    int i, v, k;
    for (i = 0; i < mesh->prim_count; i++) {
        const GmtPrim *p = &mesh->prims[i];
        for (v = 0; v < p->vcount; v++) {
            for (k = 0; k < 3; k++) {
                float x = p->verts[(size_t)v * 8 + (size_t)k];
                if (x < lo[k]) lo[k] = x;
                if (x > hi[k]) hi[k] = x;
            }
        }
        mesh->file_tris += p->icount / 3;
    }
    for (k = 0; k < 3; k++) {
        mesh->sphere[k] = (lo[k] + hi[k]) * 0.5f;
        r2 += (hi[k] - lo[k]) * (hi[k] - lo[k]) * 0.25f;
    }
    mesh->sphere[3] = sqrtf(r2);
    mesh->basis[0] = mesh->basis[4] = mesh->basis[8] = 1.0f;
}

/* A side of the grid: its first height's column and row, the step along it, its cells, where its depths start among
   the border cells', the direction out of the grid. Sides 0 to 3: the first row, the last row, the first column, the
   last column. */
typedef struct HgtSide {
    int c, r, dc, dr, cells;
    size_t depths;
    float out[3];
} HgtSide;

static void hgt_side(const Hgt *g, int s, HgtSide *side) {
    float sx = g->dx > 0.0f ? 1.0f : -1.0f, sz = g->dz > 0.0f ? 1.0f : -1.0f;
    size_t row = (size_t)(g->cols - 1), col = (size_t)(g->rows - 1);
    memset(side, 0, sizeof(*side));
    side->c = s == 3 ? g->cols - 1 : 0;
    side->r = s == 1 ? g->rows - 1 : 0;
    side->dc = s < 2;
    side->dr = s >= 2;
    side->cells = s < 2 ? g->cols - 1 : g->rows - 1;
    side->depths = s == 0 ? 0 : s == 1 ? row : s == 2 ? 2 * row : 2 * row + col;
    if (s < 2) side->out[2] = s == 0 ? -sz : sz;
    else side->out[0] = s == 2 ? -sx : sx;
}

/* Cell k of a side's skirt depth, in metres. */
static float hgt_skirt_depth(const Hgt *g, const HgtSide *side, int k) {
    const uint8_t *p = g->skirt + (side->depths + (size_t)k) * 2;
    return (float)(p[0] | (p[1] << 8)) * 0.01f;
}

/* A side's skirt (HGT_SKIRT): under each of its cells of a depth, a wall hung from the cell's edge as deep as the file
   says, its corners copies of the edge's two vertices (their normal, uv and colour: the ground's own look) and the same
   lowered, its front facing out of the grid. Where the grid meets a surface of another level (a grid of another step,
   a mesh), each one's edge is straight between its own vertices and the two part along the line: the wall closes the
   slot (PORTING "Large scenes: regions, shared meshes, scaled instances and height grids (port choices)"). The
   primitive is marked a skirt: drawn, and out of its mesh's LOD box (lod_centre). 1 with no cell of a depth (vcount
   0, nothing allocated). */
static int hgt_skirt_prim(const Hgt *g, int s, int full, HgtAlloc alloc, GmtPrim *p) {
    HgtSide side;
    int k, n = 0, v = 0, i = 0, flip;
    float front[3];
    hgt_side(g, s, &side);
    for (k = 0; k < side.cells; k++) n += hgt_skirt_depth(g, &side, k) > 0.0f;
    memset(p, 0, sizeof(*p));
    p->skirt = 1;
    if (!n) return 1;
    p->vcount = 4 * n;
    p->icount = 6 * n;
    p->tag = HGT_PRIM_TAG;
    p->verts = alloc((size_t)p->vcount * 8 * sizeof(float), 1);
    p->indices = alloc((size_t)p->icount * sizeof(uint16_t), 1);
    if (full) {
        p->uv4 = alloc((size_t)p->vcount * 8 * sizeof(float), 0);
        p->colors = alloc((size_t)p->vcount * 2 * sizeof(uint32_t), 0);
    }
    if (!p->verts || !p->indices || (full && (!p->uv4 || !p->colors))) return 0;
    /* The wall's first triangle (top, next top, bottom) faces minus its corners' cross product, the game's winding. */
    front[0] = -(float)side.dr * g->dz, front[1] = 0.0f, front[2] = (float)side.dc * g->dx;
    flip = front[0] * side.out[0] + front[2] * side.out[2] < 0.0f;
    for (k = 0; k < side.cells; k++) {
        float depth = hgt_skirt_depth(g, &side, k);
        int c = side.c + k * side.dc, r = side.r + k * side.dr, j;
        uint16_t t[6];
        if (!(depth > 0.0f)) continue;
        hgt_vertex(g, c, r, full, p, v);
        hgt_vertex(g, c + side.dc, r + side.dr, full, p, v + 1);
        for (j = 0; j < 2; j++) {
            memcpy(p->verts + (size_t)(v + 2 + j) * 8, p->verts + (size_t)(v + j) * 8, 8 * sizeof(float));
            p->verts[(size_t)(v + 2 + j) * 8 + 1] -= depth;
            if (!full) continue;
            memcpy(p->uv4 + (size_t)(v + 2 + j) * 8, p->uv4 + (size_t)(v + j) * 8, 8 * sizeof(float));
            memcpy(p->colors + (size_t)(v + 2 + j) * 2, p->colors + (size_t)(v + j) * 2, 2 * sizeof(uint32_t));
        }
        t[0] = (uint16_t)v, t[1] = (uint16_t)(v + 1), t[2] = (uint16_t)(v + 2);
        t[3] = (uint16_t)(v + 1), t[4] = (uint16_t)(v + 3), t[5] = (uint16_t)(v + 2);
        if (flip) t[1] = (uint16_t)(v + 2), t[2] = (uint16_t)(v + 1), t[4] = (uint16_t)(v + 2), t[5] = (uint16_t)(v + 3);
        memcpy(p->indices + i, t, sizeof(t));
        v += 4, i += 6;
    }
    return 1;
}

/* The grid's primitives, HGT_BLOCK cells a side at most, and the mesh's bounds; then, when drawn (skirts) and the file
   has them, its sides' skirts, out of the bounds and of the triangles counted. 0 when there was no room (the mesh then
   freed by the caller's rule: gmt_free, or hgt_mesh_plain_free). */
static int hgt_geometry(const Hgt *g, GmtMesh *mesh, int full, int skirts, HgtAlloc alloc) {
    int cells_c = g->cols - 1, cells_r = g->rows - 1, r, c, i = 0, s;
    int bc = (cells_c + HGT_BLOCK - 1) / HGT_BLOCK, br = (cells_r + HGT_BLOCK - 1) / HGT_BLOCK;
    skirts = skirts && g->skirt;
    mesh->prims = calloc((size_t)bc * (size_t)br + (skirts ? 4u : 0u), sizeof(GmtPrim));
    if (!mesh->prims) return 0;
    mesh->flags |= HGT_MESH_LISTS;
    for (r = 0; r < br; r++) {
        for (c = 0; c < bc; c++, i++) {
            int c0 = c * HGT_BLOCK, r0 = r * HGT_BLOCK;
            int nc = cells_c - c0 < HGT_BLOCK ? cells_c - c0 : HGT_BLOCK;
            int nr = cells_r - r0 < HGT_BLOCK ? cells_r - r0 : HGT_BLOCK;
            mesh->prim_count = i + 1;
            if (!hgt_prim(g, c0, r0, nc, nr, full, alloc, &mesh->prims[i])) return 0;
        }
    }
    hgt_bounds(mesh);
    for (s = 0; skirts && s < 4; s++) {
        mesh->prim_count = i + 1;
        if (!hgt_skirt_prim(g, s, full, alloc, &mesh->prims[i])) return 0;
        if (mesh->prims[i].vcount) i++;
        else mesh->prim_count = i;
    }
    return 1;
}

int hgt_mesh(const uint8_t *data, size_t size, GmtMesh *mesh, int full, int skirts) {
    Hgt g;
    memset(mesh, 0, sizeof(*mesh));
    if (!hgt_head(data, size, &g)) return 0;
    mesh->materials = malloc(sizeof(GmtMaterial));
    if (!mesh->materials || !hgt_material(&g, &mesh->materials[0], &mesh->flags)) {
        gmt_free(mesh);
        return 0;
    }
    mesh->material_count = 1;
    if (hgt_geometry(&g, mesh, full, skirts, gmt_array_alloc)) return 1;
    gmt_free(mesh);
    return 0;
}

static void *plain_alloc(size_t bytes, int triangles) {
    (void)triangles;
    return malloc(bytes ? bytes : 1);
}

int hgt_mesh_plain(const uint8_t *data, size_t size, GmtMesh *mesh) {
    Hgt g;
    memset(mesh, 0, sizeof(*mesh));
    if (!hgt_head(data, size, &g)) return 0;
    if (hgt_geometry(&g, mesh, 0, 0, plain_alloc)) return 1;
    hgt_mesh_plain_free(mesh);
    return 0;
}

int hgt_mesh_full_plain(const uint8_t *data, size_t size, const GmtMaterial *material, uint32_t flags, GmtMesh *mesh) {
    Hgt g;
    memset(mesh, 0, sizeof(*mesh));
    if (!hgt_head(data, size, &g)) return 0;
    mesh->materials = malloc(sizeof(GmtMaterial));
    if (!mesh->materials) return 0;
    mesh->materials[0] = *material;
    mesh->material_count = 1;
    mesh->flags = flags;
    if (hgt_geometry(&g, mesh, 1, 1, plain_alloc)) return 1;
    hgt_mesh_plain_free(mesh);
    return 0;
}

void hgt_mesh_plain_free(GmtMesh *mesh) {
    int i;
    for (i = 0; mesh->prims && i < mesh->prim_count; i++) {
        free(mesh->prims[i].verts);
        free(mesh->prims[i].indices);
        free(mesh->prims[i].uv4);
        free(mesh->prims[i].colors);
    }
    free(mesh->prims);
    free(mesh->materials);
    memset(mesh, 0, sizeof(*mesh));
}

int hgt_material_file(const uint8_t *head, size_t size, char *out, size_t cap) {
    if (size < HGT_HEAD || memcmp(head, "HGT1", 4) != 0 || !head[56]) return 0;
    memcpy(out, head + 56, cap < 64 ? cap : 64);
    out[cap - 1] = 0;
    if (cap > 64) out[63] = 0;
    return 1;
}

int req_mesh_parse(const MeshReq *req, uint8_t *data, size_t size, GmtMesh *mesh, int full) {
    if (req->height) return hgt_mesh(data, size, mesh, full, full && !req_is_game(req));
    return full ? gmt_parse_full_owned(data, size, mesh) : gmt_parse(data, size, mesh);
}
