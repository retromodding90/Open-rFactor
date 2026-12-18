/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The scene's maps (spec_shaders): their files found and read, the stages and the cube maps, the animated maps, the
   steward's lamps and the number pylon, the materials made, and the maps the rest of the game borrows. */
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

/* ---- textures ---- */

/* The track's maps the cars took (spec_materiaux_textures 2: one registry of textures by name for the whole scene; the
   track, loaded first, makes them): a map stays while a car holds it, even past the track's unload. */
typedef struct Borrow {
    unsigned tex;
    int count;
    int orphan; /* the track is gone: freed at the last return */
} Borrow;
static Borrow *g_borrow;
static int g_borrow_n, g_borrow_cap;

int borrowed(unsigned tex) {
    int i;
    for (i = 0; i < g_borrow_n; i++) {
        if (g_borrow[i].tex == tex && g_borrow[i].count > 0) {
            g_borrow[i].orphan = 1; /* asked at the unload or on a swap: from now on the car's to free */
            return 1;
        }
    }
    return 0;
}

/* Mips of a stage's map (spec_shaders 6.7, spec_modeles_voiture 5.3): with the MIP Mapping option, for a stage flagged
   0x4 / 0x8 that wants more than one level; Texture Filter "Bilinear" takes the nearest level, the others blend two. */
int stage_mip_mode(const GmtStage *g) {
    float tf;
    if (settings_value("MIP Mapping", 1.0f) <= 0.0f || !g || !(g->flags & GMT_STAGE_MIPS) || g->mip_levels == 1) return 0;
    /* 1 the nearest level, 2 two blended, 3..6 the anisotropic X2..X16 (gfx_tex_file). */
    tf = settings_value("Texture Filter", 1.0f);
    return tf >= 1.0f ? 1 + (int)(tf < 5.0f ? tf : 5.0f) : 1;
}

int g_tex_mips; /* mip mode of the texture_for in progress */
int g_tex_keep; /* its stage is flagged "no reduction" (GMT_STAGE_NO_REDUCE): the detail skip leaves it alone */
unsigned g_tex_sflags; /* its stage's flags (Compressed Textures: 0x1 and 0x8000 exempt, glview_auto_dxt) */
uint32_t g_tex_skey; /* its stage's colour keys (image_stage_key, spec_materiaux_textures 9) */

/* Texture detail of the scene (spec_perf 3.5, spec_cameras 5.2.4): Texture Detail skips 3 - level mips of every map
   the scene creates, a map flagged "no reduction" excepted. g_tex_auto: the levels the GPU memory budget adds when
   the console cannot hold the track's maps at that level (port, glview_budget_level; 0 with room for all). */
int g_track_tex_skip, g_tex_auto;
int g_gpu_test; /* "~GPU Test" of the frame being drawn (see track_gpu_test) */
TexReq *g_tex_req;
int g_tex_defer;
static unsigned g_tex_plan[4]; /* what the listed maps take at 0..3 levels more, KiB */

static int tex_skip(int keep) {
    return keep ? 0 : g_track_tex_skip + g_tex_auto;
}

/* The files a base map is looked for in, in order: <base>NN.<ext> for a frame (two digits at least, as the game names
   an animated stage's images: 100 and up with three), then <base>.<ext>, with the name's own extension first, then
   .dds, .tga, .bmp. Returns the next one, 0 at the end. */
int base_file(const char *name, int frame, int step, char *file, size_t cap) {
    char exts[4][8] = {"", ".dds", ".tga", ".bmp"};
    char base[64];
    char *dot;
    int first = frame >= 0 ? 0 : 1, pass = first + step / 4, t = step % 4;
    if (pass >= 2) return 0;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(exts[0], sizeof(exts[0]), dot);
        *dot = 0;
    }
    if (pass == 0) snprintf(file, cap, "%s%02d%s", base, frame, exts[t]);
    else snprintf(file, cap, "%s%s", base, exts[t]);
    return 1;
}

/* A scene's map no file gave (spec_materiaux_textures 12): log.txt says once a file whether it was not found or found and
   not read, with its kind (glview_tex_not_loaded). */
static void track_tex_not_loaded(const char *asked, const char *found, const uint8_t *head, size_t got, size_t full) {
    char owner[96];
    snprintf(owner, sizeof(owner), "track %s", g_gdb_name);
    glview_tex_not_loaded(owner, asked, found, head, got, full, 0, 0);
}

static unsigned load_base(const char *name, int frame, int mip_mode, int keep, unsigned sflags, uint32_t skey) {
    char file[112], found[112] = "";
    uint8_t head[128];
    size_t got = 0, full = 0;
    unsigned tex = 0;
    int step;
    for (step = 0; !tex && base_file(name, frame, step, file, sizeof(file)); step++) {
        uint8_t *data = 0;
        size_t size = 0;
        if (pull(file, &data, &size)) {
            uint64_t t0 = prof_now();
            str_copy(found, sizeof(found), file);
            got = size < sizeof(head) ? size : sizeof(head);
            full = size;
            memcpy(head, data, got);
            int skip = tex_skip(keep);
            size_t dsize = 0;
            /* Compressed Textures (spec_materiaux_textures 6): a picture becomes the DXT the game's Direct3D makes of
               it, at its level, with its levels, with the stage's colour keys (spec_materiaux_textures 9); a DDS keeps
               its own format (spec_materiaux_textures 12). */
            uint32_t key = skey;
            uint8_t *dds = glview_auto_dxt(file, data, size, sflags, 1, key, 0, skip, 0, mip_mode > 0, &dsize);
            if (dds) {
                free(data);
                data = dds;
                size = dsize;
                skip = 0;
            } else {
                key = glview_file_key(file, data, size, sflags, key, skip);
            }
            /* A DDS's skipped levels are cut in its own buffer (port, newlib heap: glview_upload_encoded_skip copied
               the kept levels out, beside the file): the same DDS. */
            if (skip > 0 && image_dds_format(data, size) != DDS_NONE) {
                image_dds_cut(&data, &size, skip, 0);
                skip = 0;
            }
            tex = glview_upload_map(file, data, size, mip_mode, skip, key).tex;
            g_ld_tex_us += prof_now() - t0;
            free(data);
        }
    }
    if (!tex) track_tex_not_loaded(name, found[0] ? found : 0, head, got, full);
    return tex;
}

/* What a file about to be loaded will take in the GPU heaps at 0..3 levels more (KiB), from its first bytes; 0 when
   the scene has no such file. */
static int peek_kib(const char *file, int stage, int mips, int keep, uint32_t kib[4]) {
    uint8_t head[128];
    size_t got = 0, full = 0;
    uint64_t t0 = prof_now();
    int ok = mas_search_peek(&g_files, file, head, sizeof(head), &got, &full), k;
    g_ld_read_us += prof_now() - t0;
    if (!ok) return 0;
    for (k = 0; k < 4; k++) {
        kib[k] = (glview_tex_estimate(file, head, got, full, stage, mips, keep ? 0 : g_track_tex_skip + k, 0) + 1023u) / 1024u;
    }
    return 1;
}

/* Room for one more map in the scene's tables, grown when full (the game has no bound: Targa Florio has more than 1 024
   maps); 0 without memory. */
int tex_room(void) {
    if (g_tex_count >= g_tex_cap) {
        int cap = g_tex_cap ? g_tex_cap * 2 : 1024, ok = 1;
        void *a = realloc(g_tex_name, (size_t)cap * sizeof(*g_tex_name));
        if (a) g_tex_name = a; else ok = 0;
        a = ok ? realloc(g_tex, (size_t)cap * sizeof(unsigned)) : 0;
        if (a) g_tex = a; else ok = 0;
        if (ok && g_tex_req) {
            a = realloc(g_tex_req, (size_t)cap * sizeof(TexReq));
            if (a) g_tex_req = a; else ok = 0;
        }
        if (!ok) return 0;
        g_tex_cap = cap;
    }
    return 1;
}

/* A registry key: the name without its extension, lower case, and the kind (spec_materiaux_textures 2: the game's
   registry finds a texture by its base name, STK_BODY.TGA and STK_BODY.DDS being one; the port keeps the base maps
   (#frame), the other stages' (#s) and the cube maps (#cube) apart, as its backends make them differently). */
void tex_key(const char *name, const char *kind, char *key, size_t cap) {
    char base[64];
    char *dot;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    snprintf(key, cap, "%s#%s", base, kind);
    str_tolower(key);
}

unsigned texture_for(const char *name, int frame) {
    char key[72], kind[16];
    int i;
    if (!name || !name[0]) {
        return 0;
    }
    snprintf(kind, sizeof(kind), "%d", frame);
    tex_key(name, kind, key, sizeof(key));
    for (i = 0; i < g_tex_count; i++) {
        if (strcmp(g_tex_name[i], key) == 0) {
            return g_tex[i];
        }
    }
    if (!tex_room()) {
        return 0;
    }
    str_copy(g_tex_name[g_tex_count], sizeof(g_tex_name[0]), key);
    g_tex[g_tex_count] = 0;
    if (g_survey.on) {
        /* An animated map's frame: "<base>NN.<ext>" first (base_file), kept as "NN:name". */
        char fn[80];
        if (frame >= 0) snprintf(fn, sizeof(fn), "%02d:%s", frame, name);
        else str_copy(fn, sizeof(fn), name);
        sv_tex(frame >= 0 ? 'a' : 'b', fn);
    }
    if (g_tex_defer && g_tex_req) {
        TexReq *q = &g_tex_req[g_tex_count];
        char file[112];
        int step;
        memset(q, 0, sizeof(*q));
        for (step = 0; base_file(name, frame, step, file, sizeof(file)); step++) {
            if (peek_kib(file, 0, (g_tex_mips > 0 ? 1 : 0) | 2, g_tex_keep, q->kib)) {
                str_copy(q->name, sizeof(q->name), name);
                q->frame = frame;
                q->kind = 0;
                q->mip_mode = (uint8_t)g_tex_mips;
                q->keep = (uint8_t)g_tex_keep;
                q->sflags = g_tex_sflags;
                q->skey = g_tex_skey;
                g_tex[g_tex_count] = TEX_HOLD + (unsigned)g_tex_count;
                break;
            }
        }
        if (!g_tex[g_tex_count]) track_tex_not_loaded(name, 0, 0, 0, 0);
    } else {
        g_tex[g_tex_count] = load_base(name, frame, g_tex_mips, g_tex_keep, g_tex_sflags, g_tex_skey);
    }
    return g_tex[g_tex_count++];
}

static unsigned load_stage(const char *name, int mip_mode, int keep, unsigned sflags, uint32_t skey) {
    char base[64], file[80];
    char *dot;
    uint8_t *data = 0, head[128];
    size_t size = 0, full = 0;
    const char *got;
    unsigned tex = 0;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    snprintf(file, sizeof(file), "%s.dds", base);
    got = pull(file, &data, &size) ? file : pull(name, &data, &size) ? name : 0;
    if (got) {
        uint64_t t0 = prof_now();
        int skip = tex_skip(keep);
        size_t dsize = 0, hn = size < sizeof(head) ? size : sizeof(head);
        memcpy(head, data, hn);
        full = size;
        /* Compressed Textures (spec_materiaux_textures 6): the other stages' maps too, with their colour keys. */
        uint32_t key = skey;
        uint8_t *dds = glview_auto_dxt(got, data, size, sflags, 1, key, 0, skip, 0, mip_mode > 0, &dsize);
        if (dds) {
            free(data);
            data = dds;
            size = dsize;
            skip = 0;
        } else {
            key = glview_file_key(got, data, size, sflags, key, skip);
        }
        if (skip > 0 && image_dds_format(data, size) != DDS_NONE) {
            image_dds_cut(&data, &size, skip, 0);
            skip = 0;
        }
        tex = glview_upload_stage(got, data, size, skip, mip_mode, key).tex;
        g_ld_tex_us += prof_now() - t0;
        free(data);
        if (!tex) track_tex_not_loaded(name, got, head, hn, full);
    } else {
        track_tex_not_loaded(name, 0, 0, 0, 0);
    }
    return tex;
}

/* A map of another stage (specular, bump, detail): compressed, as the game keeps them (glview_upload_stage). */
static unsigned stage_tex_for(const char *name, int mip_mode, int keep, unsigned sflags, uint32_t skey) {
    char key[72];
    int i;
    if (!name || !name[0] || strcasecmp(name, "MATH") == 0) return 0;
    tex_key(name, "s", key, sizeof(key));
    for (i = 0; i < g_tex_count; i++) {
        if (strcmp(g_tex_name[i], key) == 0) return g_tex[i];
    }
    if (!tex_room()) return 0;
    str_copy(g_tex_name[g_tex_count], sizeof(g_tex_name[0]), key);
    g_tex[g_tex_count] = 0;
    if (g_survey.on) sv_tex('s', name);
    if (g_tex_defer && g_tex_req) {
        TexReq *q = &g_tex_req[g_tex_count];
        char base[64], file[80];
        char *dot;
        memset(q, 0, sizeof(*q));
        str_copy(base, sizeof(base), name);
        dot = strrchr(base, '.');
        if (dot) *dot = 0;
        snprintf(file, sizeof(file), "%s.dds", base);
        if (peek_kib(file, 1, mip_mode > 0 ? 1 : 0, keep, q->kib) || peek_kib(name, 1, mip_mode > 0 ? 1 : 0, keep, q->kib)) {
            str_copy(q->name, sizeof(q->name), name);
            q->kind = 1;
            q->mip_mode = (uint8_t)mip_mode;
            q->keep = (uint8_t)keep;
            q->sflags = sflags;
            q->skey = skey;
            g_tex[g_tex_count] = TEX_HOLD + (unsigned)g_tex_count;
        } else {
            track_tex_not_loaded(name, 0, 0, 0, 0);
        }
    } else {
        g_tex[g_tex_count] = load_stage(name, mip_mode, keep, sflags, skey);
    }
    return g_tex[g_tex_count++];
}

static unsigned load_cube(const char *name) {
    char base[64], file[80];
    char *dot;
    uint8_t *data = 0;
    size_t size = 0;
    unsigned tex = 0;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    /* The game's order: the .DDS first, then the name as written. */
    snprintf(file, sizeof(file), "%s.dds", base);
    if (pull(file, &data, &size) || pull(name, &data, &size)) {
        uint64_t t0 = prof_now();
        /* A DDS that is not a cube map: the game's cube filled with its constant (glview_upload_cube_stage). */
        tex = glview_upload_cube_stage(data, size, 0);
        g_ld_tex_us += prof_now() - t0;
        free(data);
    }
    return tex;
}

/* A stage's cube map (CubeMap, ReflectionMap). */
static unsigned cube_for(const char *name) {
    char key[72];
    int i;
    if (!name || !name[0] || strcasecmp(name, "MATH") == 0) return 0;
    tex_key(name, "cube", key, sizeof(key));
    for (i = 0; i < g_tex_count; i++) {
        if (strcmp(g_tex_name[i], key) == 0) return g_tex[i];
    }
    if (!tex_room()) return 0;
    str_copy(g_tex_name[g_tex_count], sizeof(g_tex_name[0]), key);
    g_tex[g_tex_count] = 0;
    if (g_survey.on) sv_tex('c', name);
    if (g_tex_defer && g_tex_req) {
        TexReq *q = &g_tex_req[g_tex_count];
        char base[64], file[80];
        char *dot;
        uint32_t kib[4];
        memset(q, 0, sizeof(*q));
        str_copy(base, sizeof(base), name);
        dot = strrchr(base, '.');
        if (dot) *dot = 0;
        snprintf(file, sizeof(file), "%s.dds", base);
        if (peek_kib(file, 1, 0, 1, kib) || peek_kib(name, 1, 0, 1, kib)) {
            /* Its longitude / latitude resample, compressed (glview_upload_cube): the same at every level. */
            int k;
            str_copy(q->name, sizeof(q->name), name);
            q->kind = 2;
            for (k = 0; k < 4; k++) q->kib[k] = 128;
            g_tex[g_tex_count] = TEX_HOLD + (unsigned)g_tex_count;
        }
    } else {
        g_tex[g_tex_count] = load_cube(name);
    }
    return g_tex[g_tex_count++];
}

static void tex_settle(unsigned *slot) {
    if ((*slot & 0xFF000000u) == TEX_HOLD) {
        unsigned i = *slot - TEX_HOLD;
        *slot = i < (unsigned)g_tex_count ? g_tex[i] : 0;
    }
}

/* Every place of the scene that holds a texture of the scene. */
static void tex_each(void (*fn)(unsigned *slot)) {
    int i, k, s;
    for (i = 0; i < g_mat_count; i++) {
        TMat *m = &g_mats[i];
        for (s = 0; s < RS_COUNT; s++) fn(&m->tex[s]);
        for (s = 0; s < 2; s++) {
            for (k = 0; k < 8; k++) fn(&m->frames[s][k]);
            if (g_mat_frame[s]) fn(&g_mat_frame[s][i]);
        }
    }
    for (i = 0; i < g_batch_count; i++) {
        fn(&g_batches[i].tex);
        fn(&g_batches[i].sig_tex[0]);
        fn(&g_batches[i].sig_tex[1]);
    }
    for (i = 0; i < g_banim_n; i++) {
        for (k = 0; k < g_banim[i].tex_n; k++) fn(&g_banim[i].tex[k]);
    }
}

/* ---- Animated maps, the steward's lamps and the number pylon (spec_circuits 11) ---- */

static const char *name_holds(const char *text, const char *word) {
    size_t n = strlen(word);
    for (; *text; text++) {
        if (strncasecmp(text, word, n) == 0) return text;
    }
    return 0;
}

/* The steward's lamps of the scene, from its instances' names (every instance whose name holds "CautionLight", its glow
   "CAUTIONGLOW" followed by what comes after it; PITLIGHTIN and PITGLOWIN). */
void lamps_prepare(MeshReq *reqs, int count) {
    int i, j, pitin = 0;
    g_lamp_n = 0;
    g_lamp_want[0] = g_lamp_want[1] = 0;
    for (i = 0; i <= count; i++) {
        Lamp l;
        const char *at;
        memset(&l, 0, sizeof(l));
        if (i < count) {
            if (!strcasecmp(reqs[i].name, "PITLIGHTIN") || !strcasecmp(reqs[i].name, "PITGLOWIN")) pitin = 1;
            at = name_holds(reqs[i].name, "CautionLight");
            if (!at) continue;
            str_copy(l.name, sizeof(l.name), reqs[i].name);
            snprintf(l.glow, sizeof(l.glow), "CAUTIONGLOW%s", at + 12);
            l.kind = LAMP_CAUTION;
        } else {
            if (!pitin) break;
            str_copy(l.name, sizeof(l.name), "PITLIGHTIN");
            str_copy(l.glow, sizeof(l.glow), "PITGLOWIN");
            l.kind = LAMP_PITIN;
        }
        for (j = 0; j < g_lamp_n && strcasecmp(g_lamp[j].name, l.name) != 0; j++) {}
        if (j < g_lamp_n) continue;
        if (g_lamp_n >= g_lamp_cap) {
            int cap = g_lamp_cap ? g_lamp_cap * 2 : 16;
            Lamp *grown = realloc(g_lamp, (size_t)cap * sizeof(Lamp));
            if (!grown) break;
            g_lamp = grown;
            g_lamp_cap = cap;
        }
        g_lamp[g_lamp_n++] = l;
    }
    for (i = 0; i < count; i++) {
        reqs[i].lamp = 0;
        reqs[i].lamp_glow = 0;
        for (j = 0; j < g_lamp_n; j++) {
            if (!strcasecmp(reqs[i].name, g_lamp[j].name) || !strcasecmp(reqs[i].name, g_lamp[j].glow)) {
                reqs[i].lamp = (int16_t)(j + 1);
                reqs[i].lamp_glow = (uint8_t)(strcasecmp(reqs[i].name, g_lamp[j].name) != 0);
                break;
            }
        }
    }
}

static const GmtStage *material_base_stage(const GmtMaterial *m) {
    return m->base >= 0 && m->base < m->stage_count ? &m->stages[m->base] : 0;
}

int anim_material(const GmtMaterial *m, const MeshReq *req) {
    const GmtStage *st = material_base_stage(m);
    if (m->frames < 2 || m->seq_count < 1) return 0;
    return (req && req->lamp) || (st && texanim_moves(st->anim_type));
}

/* Image frame of a stage's map (<base>NN, frame -1 the map itself), with the stage's own mips, reduction and colour
   keys: the game creates every image of an animated stage with its stage's settings. */
static unsigned stage_image(const GmtStage *g, int frame) {
    unsigned tex;
    g_tex_mips = stage_mip_mode(g);
    g_tex_keep = (g->flags & GMT_STAGE_NO_REDUCE) != 0;
    g_tex_sflags = g->flags;
    g_tex_skey = image_stage_key(g->flags, g->type, g->key);
    tex = texture_for(g->texture, frame);
    g_tex_mips = 0;
    g_tex_keep = 0;
    g_tex_sflags = 0;
    g_tex_skey = 0;
    return tex;
}

unsigned *banim_images(const GmtMaterial *m, int *n) {
    const GmtStage *st = material_base_stage(m);
    unsigned *images = m->frames > 0 ? calloc((size_t)m->frames, sizeof(unsigned)) : 0;
    int f;
    *n = images ? m->frames : 0;
    for (f = 0; f < *n; f++) images[f] = st ? stage_image(st, f) : texture_for(m->texture, f);
    return images;
}

/* The places of g_banim the freed seen regions gave back. */
static int g_banim_given;

/* A free place in g_banim (one given back, else a new one), 0 without memory. */
static BAnim *banim_place(int *at) {
    int i = g_banim_n;
    if (g_banim_given > 0) {
        for (i = 0; i < g_banim_n && g_banim[i].used; i++) {
        }
    }
    if (i < g_banim_n) {
        g_banim_given--;
    } else {
        if (!LIST_ROOM(g_banim, g_banim_cap, g_banim_n + 1)) return 0;
        g_banim_n++;
    }
    *at = i;
    return &g_banim[i];
}

/* As a primitive starts in the game: playing from entry 0; a lamp's stopped at image 0. */
void banim_take(Batch *b, const GmtMaterial *m, const unsigned *images, int n, const MeshReq *req) {
    const GmtStage *st = material_base_stage(m);
    BAnim *ba;
    int at, f;
    unsigned *own = n > 0 ? malloc((size_t)n * sizeof(unsigned)) : 0;
    if (!own || !(ba = banim_place(&at))) {
        free(own);
        return;
    }
    memset(ba, 0, sizeof(*ba));
    ba->used = 1;
    memcpy(own, images, (size_t)n * sizeof(unsigned));
    ba->tex = own;
    ba->tex_n = n;
    texanim_init(&ba->a, texanim_clock(m->name, st ? st->anim_rate : 0.0f), st ? st->anim_type : 0, m->seq, m->seq_count);
    ba->lamp = req ? req->lamp : 0;
    if (ba->lamp) {
        texanim_stop(&ba->a);
        texanim_image(&ba->a, 0);
    }
    b->anim = at + 1;
    f = texanim_file(&ba->a);
    b->tex = f < n && ba->tex[f] ? ba->tex[f] : ba->tex[0];
}

void banim_make(Batch *b, const GmtMaterial *m, const MeshReq *req) {
    int n;
    unsigned *images = banim_images(m, &n);
    if (images) banim_take(b, m, images, n, req);
    free(images);
}

void banim_free(int anim) {
    BAnim *ba = anim > 0 && anim <= g_banim_n ? &g_banim[anim - 1] : 0;
    if (!ba || !ba->used) return;
    free(ba->tex);
    memset(ba, 0, sizeof(*ba));
    g_banim_given++;
}

void banim_free_all(void) {
    int i;
    for (i = 0; i < g_banim_n; i++) free(g_banim[i].tex);
    free(g_banim);
    g_banim = 0;
    g_banim_n = g_banim_cap = g_banim_given = 0;
}

/* ~Wet Mirror View (port.h PORT_WET_MIRROR_VIEW; track_wet_view): the wet ground's own view being drawn (1), and what
   the main view's programs read of it: its target, the frame it was drawn in, its camera's view and projection (its
   target's turn of the rows included), its picture's and its depth's textures; the main view's eye (its scene's
   groups); the plane's height; its count and its time on the processor for the "wet:" line. */
int g_wet_view;
WetView g_wv;

/* The batch is drawn in a view: its animation steps when its clock is due, and the map follows. 0 when mode 4 has
   switched its instance off. The wet ground's own view (~Wet Mirror View) and the sun's cascades (~Dynamic Shadows,
   g_lot_pick), the port's passes and not the game's views, read the map without stepping it: the views drawn after
   them step it as without them (with the cascades' steps, the maps played some five times too fast). */
int banim_drawn(Batch *b) {
    BAnim *ba = &g_banim[b->anim - 1];
    int f;
    g_banim_drawn++;
    if (!g_wet_view && !g_lot_pick && texanim_drawn(&ba->a)) g_banim_steps++;
    if (ba->a.off) return 0;
    f = texanim_file(&ba->a);
    if (f < ba->tex_n && ba->tex[f]) b->tex = ba->tex[f];
    return 1;
}

/* The steward's states put on the lamps that changed: n > 0 plays from image n, 0 holds at image 0. */
void lamps_apply(void) {
    int i, j;
    for (i = 0; i < g_lamp_n; i++) {
        Lamp *l = &g_lamp[i];
        int want = g_lamp_want[l->kind == LAMP_PITIN];
        if (want == l->applied) continue;
        l->applied = want;
        for (j = 0; j < g_banim_n; j++) {
            BAnim *ba = &g_banim[j];
            if (ba->lamp != i + 1) continue;
            if (want) texanim_play(&ba->a);
            else texanim_hold(&ba->a);
            texanim_image(&ba->a, want);
        }
    }
    for (j = 0; j < g_lamp_lot_n; j++) {
        Batch *b = &g_batches[g_lamp_lot[j]];
        BAnim *ba = &g_banim[b->anim - 1];
        int f = texanim_file(&ba->a);
        if (f < ba->tex_n && ba->tex[f]) b->tex = ba->tex[f];
    }
}

void track_caution_lights(int state) {
    g_lamp_want[0] = state;
}

void track_pitin_lights(int state) {
    g_lamp_want[1] = state;
}

unsigned g_score_shown;
unsigned g_view_serial;
/* ~Wet Mirror View: the wet ground's own view took the serial of the main view drawn next, which keeps it (track_draw) */
int g_serial_lent;

unsigned track_view_serial(void) {
    return g_view_serial;
}

void track_set_scoreboard(unsigned tex) {
    int i;
    if (!tex || tex == g_score_shown) return;
    g_score_shown = tex;
    for (i = 0; i < g_batch_count; i++) {
        if (g_batches[i].score) g_batches[i].tex = tex;
    }
}

void track_anim_note(char *out, size_t cap) {
    int clocks = 0, due = 0, lamps_on = 0, batches = 0, i;
    unsigned steps = 0;
    texanim_counts(&clocks, &due, &steps);
    for (i = 0; i < g_lamp_n; i++) lamps_on += g_lamp[i].applied != 0;
    for (i = 0; i < g_banim_n; i++) batches += g_banim[i].used;
    snprintf(out, cap, "track anim: %d animated batches, %d clocks (%d due), %u draws %u steps; lamps %d (%d lit; caution %d, pit entry %d)", batches,
             clocks, due, g_banim_drawn, g_banim_steps, g_lamp_n, lamps_on, g_lamp_want[0], g_lamp_want[1]);
    g_banim_drawn = g_banim_steps = 0;
}

static unsigned load_req(const TexReq *q) {
    return q->kind == 2 ? load_cube(q->name) : q->kind == 1 ? load_stage(q->name, q->mip_mode, q->keep, q->sflags, q->skey)
           : load_base(q->name, q->frame, q->mip_mode, q->keep, q->sflags, q->skey);
}

static unsigned g_tex_swap_old, g_tex_swap_new;

static void tex_swap(unsigned *slot) {
    if (*slot == g_tex_swap_old) *slot = g_tex_swap_new;
}

/* Test word "oldraise" (vita3k.txt): the port's former step (every reduced map freed, then all loaded again), to set
   the two against each other. */
static void textures_raise_old(int k, TrackProgress progress, void *ctx) {
    int i;
    for (i = 0; i < g_tex_count; i++) {
        const TexReq *q = &g_tex_req[i];
        if (q->name[0] && g_tex[i] && q->kib[k] != q->kib[g_tex_auto]) {
            g_tex_swap_old = g_tex[i];
            g_tex_swap_new = TEX_HOLD + (unsigned)i;
            tex_each(tex_swap);
            glview_free_tex(g_tex[i]);
            g_tex[i] = TEX_HOLD + (unsigned)i;
        }
    }
    for (i = 0; i < 6 && progress; i++) progress(ctx, 1.0f, "");
    g_tex_auto = k;
    for (i = 0; i < g_tex_count; i++) {
        if (g_tex[i] == TEX_HOLD + (unsigned)i) g_tex[i] = load_req(&g_tex_req[i]);
    }
    tex_each(tex_settle);
    glview_budget_replan(GLM_TRACK_TEX, k, g_tex_plan[k]);
}

void track_textures_finish(TrackProgress progress, void *ctx) {
    /* GPU memory budget (port), at the end of a race load: the track's maps were planned before the cars' files were
       read, from hints. When the budget had to add levels to them and the cars then left room for a better one, the
       reduced maps are loaded again at that level. The step never ends worse than it began (before, every reduced map
       was freed first, the console gave their memory back late and 30 maps of 202 found no room at all: white patches
       on the track). Each map is loaded at the better level while the reduced one is still in place and drawn; only
       once the new one is in, whole and at the level asked (glview_upload_exact: no smaller level taken), does it
       replace the old one, which is then freed. A map that finds no room is tried once more after a few frames (vitaGL
       gives memory back some swaps later); if it still finds none the step stops there, and the maps not reached keep
       their level. */
    if (g_tex_req && g_tex_auto > 0 && g_scene_loaded) {
        unsigned spare, largest = 0;
        int k, i, n = 0, was_auto = g_tex_auto;
        /* A few frames first: vitaGL gives back what the cars' loads let go of only some swaps later. */
        for (i = 0; i < 5 && progress; i++) progress(ctx, 1.0f, "");
        spare = glview_budget_allow(GLM_TRACK_TEX, 0);
        for (i = 0; i < g_tex_count; i++) {
            if (g_tex_req[i].name[0] && g_tex_req[i].kib[g_tex_auto] > largest) largest = g_tex_req[i].kib[g_tex_auto];
        }
        /* Only with the room for the better level's maps, for the largest reduced one beside its new one (the old
           map goes only once the new one is in), and 2 MiB over. What vitaGL has not given back yet is waited for
           map by map (below), so a count that is right here cannot end with a map missing. */
        for (k = 0; k < g_tex_auto; k++) {
            if (g_tex_plan[k] - g_tex_plan[g_tex_auto] + largest + 2048u <= spare) break;
        }
        if (k < g_tex_auto && glview_compat_word("oldraise")) {
            int was = glview_mem_category(GLM_TRACK_TEX);
            glview_log("budget: track textures: the old raise (oldraise): every reduced map freed, then loaded again");
            textures_raise_old(k, progress, ctx);
            glview_mem_category(was);
        } else if (k < g_tex_auto) {
            char line[260];
            int was = glview_mem_category(GLM_TRACK_TEX), done = 0, stopped = 0;
            unsigned kib_new = 0, kib_old = 0;
            for (i = 0; i < g_tex_count; i++) {
                const TexReq *q = &g_tex_req[i];
                n += q->name[0] && g_tex[i] && q->kib[k] != q->kib[was_auto];
            }
            g_tex_auto = k;
            glview_upload_exact(1);
            for (i = 0; i < g_tex_count && !stopped; i++) {
                const TexReq *q = &g_tex_req[i];
                unsigned fresh;
                if (!(q->name[0] && g_tex[i] && q->kib[k] != q->kib[was_auto])) continue;
                /* A map a car took from the track (spec_materiaux_textures 2) keeps its level: the car holds it. */
                if (borrowed(g_tex[i])) continue;
                fresh = load_req(q);
                if (!fresh) {
                    /* Once more with what the last frames' uploads and frees give back. */
                    glview_breathe_now();
                    fresh = load_req(q);
                }
                if (!fresh) {
                    stopped = 1;
                    break;
                }
                g_tex_swap_old = g_tex[i];
                g_tex_swap_new = fresh;
                tex_each(tex_swap);
                glview_free_tex(g_tex[i]);
                g_tex[i] = fresh;
                kib_new += q->kib[k];
                kib_old += q->kib[was_auto];
                done++;
            }
            glview_upload_exact(0);
            /* The level of the scene's maps from here on: the better one only when every map reached it. */
            if (stopped) g_tex_auto = was_auto;
            snprintf(line, sizeof(line),
                     "budget: track textures: %u KiB left once the cars are in, %d of %d maps loaded again at level +%d (was +%d; "
                     "%u KiB instead of %u)%s",
                     spare, done, n, k, was_auto, kib_new, kib_old,
                     stopped ? "; no room for the next one: the others keep their level" : "; each old map kept until its new one was in");
            glview_log(line);
            if (!stopped) glview_budget_replan(GLM_TRACK_TEX, k, g_tex_plan[k]);
            glview_mem_category(was);
        } else {
            char line[200];
            snprintf(line, sizeof(line), "budget: track textures: %u KiB left once the cars are in, level +%d kept (+%d would take %u KiB more)",
                     spare, g_tex_auto, g_tex_auto - 1, g_tex_plan[g_tex_auto - 1] - g_tex_plan[g_tex_auto]);
            glview_log(line);
        }
    }
    free(g_tex_req);
    g_tex_req = 0;
    mas_search_free(&g_files);
    {
        /* What Compressed Textures made of the loads so far (spec_materiaux_textures 6), with its time. */
        unsigned maps;
        uint64_t texels, us;
        char line[160];
        glview_auto_dxt_totals(&maps, &texels, &us);
        snprintf(line, sizeof(line), "textures: Compressed Textures %s: %u maps made DXT so far, %.2f Mtexels, %.1f ms",
                 settings_value("Compressed Textures", 1.0f) >= 0.5f ? "on" : "off", maps, (double)texels / 1e6, (double)us / 1000.0);
        glview_log(line);
    }
}

/* The listed textures loaded, once the scene's geometry is in the GPU heaps: the budget says how many levels to add
   to the game's from what their files will take (0 with room for all), then each is loaded and takes its place in
   the materials and the lots. */
void flush_textures(void) {
    unsigned kib[4] = {0, 0, 0, 0};
    char what[48];
    int i, k, n = 0, was;
    if (!g_tex_defer) return;
    for (i = 0; i < g_tex_count; i++) {
        if (g_tex[i] != TEX_HOLD + (unsigned)i) continue;
        n++;
        for (k = 0; k < 4; k++) kib[k] += g_tex_req[i].kib[k];
    }
    snprintf(what, sizeof(what), "%d maps, Texture Detail skips %d", n, g_track_tex_skip);
    for (k = 0; k < 4; k++) g_tex_plan[k] = kib[k];
    was = glview_mem_category(GLM_TRACK_TEX);
    g_tex_auto = glview_budget_level(GLM_TRACK_TEX, what, kib, 0);
    g_tex_defer = 0;
    for (i = 0; i < g_tex_count; i++) {
        if (g_tex[i] != TEX_HOLD + (unsigned)i) {
            g_tex_req[i].name[0] = 0;
            continue;
        }
        g_tex[i] = load_req(&g_tex_req[i]);
    }
    glview_budget_done(GLM_TRACK_TEX);
    glview_mem_category(was);
    tex_each(tex_settle);
    /* The requests stay, with the scene's files open, until the race load ends (track_textures_finish). */
}

/* 1 when a texture's name ends in .bik (whatever the case). */
static int video_name(const char *name) {
    size_t n = strlen(name);
    return n > 4 && strcasecmp(name + n - 4, ".bik") == 0;
}

/* g_mat_wet's entry i for the GMT material m it draws. */
static int mat_wet_note(int i, const GmtMaterial *m, const RMat *r) {
    TMatWet *w;
    uint8_t ter;
    if (!g_mat_wet || i < 0 || i >= g_mat_cap) return i;
    w = &g_mat_wet[i];
    ter = terrain_for(m->name);
    if (ter < g_ter_count && water_paved(&g_ter[ter]) && g_ter[ter].legal) w->road = 1;
    if (!w->name[0]) {
        str_copy(w->name, sizeof(w->name), m->name);
        str_copy(w->shader, sizeof(w->shader), r->level >= 0 && r->level < 3 && m->levels[r->level].shader[0] ? m->levels[r->level].shader : "-");
    }
    return i;
}

/* The scene material of a GMT material: resolved once per distinct material (states, program, textures) and depth
   push (~Depth Push: the same GMT material drawn with and without it is two scene materials). */
int mat_for(const GmtMaterial *m, float depth_push) {
    TMat t;
    int s, i, programs;
    GmtMaterial wc;
    if (!g_mats) return -1;
    /* WCCLOUDSA..D and WCCLOUDRA..D take the clouds' maps drawn from the track's LOGOMAP.MAS (spec_ciel 4.2). */
    if (sky_cloud_material(m, &wc)) m = &wc;
    /* PBOXnn takes its team's logo from the same archive (spec_mods_seuls 9). */
    else if (logo_material(m, &wc)) m = &wc;
    memset(&t, 0, sizeof(t));
    t.depth_push = depth_push;
    shader_resolve(m, SHADER_TRACK, &t.r);
    programs = t.r.prog >= 0;
    for (s = 0; s < RS_COUNT; s++) {
        const GmtStage *g;
        int st = t.r.stage[s];
        if (st < 0 || st >= m->stage_count) continue;
        /* The fixed pipeline draws the base map alone. */
        if (!programs && s != RS_T0) continue;
        g = &m->stages[st];
        if (s == RS_CUBE) {
            t.tex[s] = cube_for(g->texture);
        } else if (video_name(g->texture)) {
            /* A texture named *.BIK is a video (spec_pc_video 9.15): found like any texture of the scene (its search
               folders, then its archives: read whole, as the game opens it from memory), played on a texture of its
               own. Only the base stage's is drawn here (the installed screens have no other). */
            if (s == RS_T0 && !t.video) {
                uint8_t *data = 0;
                size_t size = 0;
                if (pull(g->texture, &data, &size)) t.video = movie_texture_open(g->texture, data, size);
            }
        } else if (s != RS_T0 && g->frames <= 1) {
            t.tex[s] = stage_tex_for(g->texture, stage_mip_mode(g), (g->flags & GMT_STAGE_NO_REDUCE) != 0, g->flags,
                                     image_stage_key(g->flags, g->type, g->key));
        } else {
            t.tex[s] = stage_image(g, g->frames > 1 ? g->rest_frame : -1);
            if ((s == RS_T0 || s == RS_T1) && g->frames > 1) {
                /* The sky's images by the hour (track_tod.c sky_frame): its first 8 files and 16 entries. */
                int k = s - RS_T0, f;
                t.frame_n[k] = (uint8_t)(g->frames < 8 ? g->frames : 8);
                for (f = 0; f < t.frame_n[k]; f++) t.frames[k][f] = stage_image(g, f);
                t.seq_n[k] = (uint8_t)(g->seq_count < 16 ? g->seq_count : 16);
                for (f = 0; f < t.seq_n[k]; f++) t.seq[k][f] = (uint8_t)g->seq[f];
            }
        }
    }
    t.base_uv = t.r.stage[RS_T0] >= 0 ? m->stages[t.r.stage[RS_T0]].index : 0;
    t.mirror = t.r.stage[RS_T0] >= 0 && t.r.stage[RS_T0] < m->stage_count && cockpit_mirror_stage(&m->stages[t.r.stage[RS_T0]]);
    if (t.base_uv < 0 || t.base_uv >= t.r.uv_sets) t.base_uv = 0;
    /* A NIGHT_ material made after the session's switch (a region read while driving) takes the current state */
    night_material_state(&t.r);
    for (i = 0; i < g_mat_count; i++) {
        if (memcmp(&g_mats[i], &t, sizeof(t)) == 0) {
            sky_cloud_note(i);
            return mat_wet_note(i, m, &t.r);
        }
    }
    if (g_mat_count >= g_mat_cap) {
        /* The tables grow with the scene (the game has no bound). */
        int cap = g_mat_cap ? g_mat_cap * 2 : 2048, k;
        TMat *m2 = realloc(g_mats, (size_t)cap * sizeof(TMat));
        if (!m2) return -1;
        g_mats = m2;
        for (k = 0; k < 2; k++) {
            unsigned *f = realloc(g_mat_frame[k], (size_t)cap * sizeof(unsigned));
            if (!f) return -1;
            memset(f + g_mat_cap, 0, (size_t)(cap - g_mat_cap) * sizeof(unsigned));
            g_mat_frame[k] = f;
        }
        if (g_mat_wet) {
            TMatWet *w = realloc(g_mat_wet, (size_t)cap * sizeof(TMatWet));
            if (w) memset(w + g_mat_cap, 0, (size_t)(cap - g_mat_cap) * sizeof(TMatWet));
            else free(g_mat_wet);
            g_mat_wet = w;
        }
        g_mat_cap = cap;
    }
    g_mats[g_mat_count] = t;
    sky_cloud_note(g_mat_count);
    mat_wet_note(g_mat_count, m, &t.r);
    return g_mat_count++;
}

/* KiB a map of the effects will take (never reduced), from its file's first bytes; 0 when it is not found. */
unsigned track_texture_kib(const char *name) {
    char file[112];
    uint32_t kib[4];
    int step;
    for (step = 0; base_file(name, -1, step, file, sizeof(file)); step++) {
        if (peek_kib(file, 0, 2, 1, kib)) return kib[0];
    }
    return 0;
}

int track_terrain_block(const TrackTerrain *t) {
    return t ? t->fx_block : -1;
}

unsigned track_borrow_tex(const char *key) {
    int i;
    if (!key || !key[0] || !g_tex_name || !g_tex) return 0;
    for (i = 0; i < g_tex_count; i++) {
        unsigned t = g_tex[i];
        int b;
        if (strcmp(g_tex_name[i], key) != 0 || !t || (t & 0xFF000000u) == TEX_HOLD) continue;
        for (b = 0; b < g_borrow_n; b++) {
            if (g_borrow[b].tex == t) break;
        }
        if (b == g_borrow_n) {
            if (g_borrow_n >= g_borrow_cap) {
                int cap = g_borrow_cap ? g_borrow_cap * 2 : 32;
                Borrow *grown = realloc(g_borrow, (size_t)cap * sizeof(Borrow));
                if (!grown) return 0;
                g_borrow = grown;
                g_borrow_cap = cap;
            }
            memset(&g_borrow[b], 0, sizeof(g_borrow[b]));
            g_borrow[b].tex = t;
            g_borrow_n++;
        }
        g_borrow[b].count++;
        return t;
    }
    return 0;
}

int track_tex_known(const char *key) {
    int i;
    if (!key || !key[0] || !g_tex_name || !g_tex) return 0;
    for (i = 0; i < g_tex_count; i++) {
        if (g_tex[i] && (g_tex[i] & 0xFF000000u) != TEX_HOLD && strcmp(g_tex_name[i], key) == 0) return 1;
    }
    return 0;
}

int track_return_tex(unsigned tex) {
    int i;
    for (i = 0; i < g_borrow_n; i++) {
        if (g_borrow[i].tex != tex) continue;
        if (--g_borrow[i].count <= 0) {
            if (g_borrow[i].orphan && !rmap_tex(tex)) glview_free_tex(tex);
            g_borrow[i] = g_borrow[--g_borrow_n];
        }
        return 1;
    }
    return 0;
}

unsigned track_texture(const char *name, int keep) {
    /* An effect's map, made while the scene is loaded: Texture Detail's skip like the scene's maps, unless its Pixel
       line says NoReduceDetail (the stage flag 0x1; spec_materiaux_textures 4). Shared by name with the scene's maps
       (the first made is taken, spec_materiaux_textures 2). */
    unsigned tex;
    g_tex_keep = keep != 0;
    /* NoReduceDetail is the stage flag 0x1: it exempts the map from Compressed Textures too. */
    g_tex_sflags = keep ? GMT_STAGE_NO_REDUCE : 0;
    tex = texture_for(name, -1);
    g_tex_keep = 0;
    g_tex_sflags = 0;
    return tex;
}
