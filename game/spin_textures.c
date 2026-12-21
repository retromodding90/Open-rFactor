/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The cars' textures: pulled from the model's archives, the capped car texture cache, the uploads and their mip
   levels, each texture's kind for the cube stages, the cube maps, the stages a material binds and the estimate of a
   model's textures before its load. */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "glview.h"
#include "gmt.h"
#include "gmtcrypt.h"
#include "fsutil.h"
#include "image.h"
#include "lights.h"
#include "physics.h"
#include "mas.h"
#include "occl.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "prof.h"
#include "race.h"
#include "rainfx.h"
#include "readahead.h"
#include "rearview.h"
#include "rfm.h"
#include "settings.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "texcache.h"
#include "texanim.h"
#include "track.h"
#include "upfile.h"
#include "matreg.h"
#include "modfs.h"
#include "wiperfile.h"


#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

/* A file of the car being loaded, through its GEN's window (spec_shared.md 2.3). */
int pull_named(const char *name, uint8_t **out, size_t *out_size) {
    if (g_survey_fn && name && name[0]) {
        char where[PATH_CAP + 140];
        survey_note(SPIN_SURVEY_FILE, name, survey_where(name, where, sizeof(where)) ? where : 0);
    }
    return name && name[0] && mas_search_read(&g_search, name, out, out_size);
}

/* The DXT format Compressed Textures gives a file whose texels the cache gave, and whether the texture of its own
   format has an alpha channel (its first bytes read again; falpha, the file's own alpha, is the cache entry's:
   texcache_get). */
static int head_dxt_path(const char *path, const char *name, int falpha, int *talpha) {
    uint8_t head[128];
    int fd = plat_open(path, PLAT_O_READ), n;
    *talpha = falpha;
    if (fd < 0) return DDS_NONE;
    n = plat_read(fd, head, sizeof(head));
    plat_close(fd);
    if (n <= 0) return DDS_NONE;
    *talpha = image_format_alpha(name, head, (size_t)n, falpha);
    return image_auto_dxt_format(name, head, (size_t)n);
}

int tex_cap_for(unsigned stage_flags) {
    return (stage_flags & GMT_STAGE_NO_REDUCE) ? 0 : texcache_cap();
}

/* The last texture file pull_tex / pull_tex_path gave: its name, first bytes and size, for a map found and then not
   read (tex_not_loaded names its kind). got 0: the cache's texels (a kind the port reads). */
static PLAT_THREAD_LOCAL char g_pull_file[224];
static PLAT_THREAD_LOCAL uint8_t g_pull_head[128];
static PLAT_THREAD_LOCAL size_t g_pull_got, g_pull_full;

static void pull_note(const char *name, const uint8_t *data, size_t size) {
    str_copy(g_pull_file, sizeof(g_pull_file), name);
    g_pull_got = data ? (size < sizeof(g_pull_head) ? size : sizeof(g_pull_head)) : 0;
    if (g_pull_got) memcpy(g_pull_head, data, g_pull_got);
    g_pull_full = data ? size : 0;
}

/* The file was read whole (no entry): a DDS is cut at the cap in its buffer, and the cache is told. */
void tex_whole(const char *name, const char *path, const char *member, uint32_t key, TexSrc *src, uint64_t t0) {
    size_t whole = src->size;
    int capped = 0;
    if (src->cap > 0) {
        if (image_dds_format(src->data, src->size) != DDS_NONE) capped = image_dds_cut(&src->data, &src->size, 0, src->cap);
        else capped = image_cap_levels(name, src->data, src->size, src->cap, 0, 0) > 0;
    }
    texcache_note_whole(path, member, key, whole, thread_now_us() - t0, capped);
}

/* A texture file of the car being loaded, through its GEN's window (the file pull_named gives). */
static int pull_tex(const char *name, unsigned stage_flags, uint32_t key, TexSrc *src) {
    MasWhere where;
    uint64_t t0 = thread_now_us();
    int falpha = 0;
    memset(src, 0, sizeof(*src));
    src->cap = tex_cap_for(stage_flags);
    if (!name || !name[0] || !mas_search_where(&g_search, name, &where)) return 0;
    if (src->cap > 0 && texcache_get(where.path, where.member, key, &src->data, &src->size, &src->w, &src->h, &falpha)) {
        uint8_t head[128];
        size_t got = 0, full = 0;
        src->talpha = falpha;
        if (mas_search_peek(&g_search, name, head, sizeof(head), &got, &full)) {
            src->dxt = image_auto_dxt_format(name, head, got);
            src->talpha = image_format_alpha(name, head, got, falpha);
        } else {
            src->dxt = DDS_NONE;
        }
        pull_note(name, 0, 0);
        return 1;
    }
    if (!mas_search_read_where(&g_search, name, &where, &src->data, &src->size)) return 0;
    pull_note(name, src->data, src->size);
    src->dxt = image_auto_dxt_format(name, src->data, src->size);
    src->talpha = image_format_alpha(name, src->data, src->size, image_file_alpha(name, src->data, src->size));
    tex_whole(name, where.path, where.member, key, src, t0);
    g_lt.tex_read += thread_now_us() - t0;
    return 1;
}

/* The same for a loose file (a livery in the car's folder). */
int pull_tex_path(const char *path, const char *name, unsigned stage_flags, uint32_t key, TexSrc *src) {
    uint64_t t0 = thread_now_us();
    int falpha = 0;
    memset(src, 0, sizeof(*src));
    src->cap = tex_cap_for(stage_flags);
    if (src->cap > 0 && texcache_get(path, "", key, &src->data, &src->size, &src->w, &src->h, &falpha)) {
        src->dxt = head_dxt_path(path, name, falpha, &src->talpha);
        pull_note(name, 0, 0);
        return 1;
    }
    if (!readahead_read_file(path, &src->data, &src->size)) return 0;
    pull_note(name, src->data, src->size);
    src->dxt = image_auto_dxt_format(name, src->data, src->size);
    src->talpha = image_format_alpha(name, src->data, src->size, image_file_alpha(name, src->data, src->size));
    tex_whole(name, path, "", key, src, t0);
    g_lt.tex_read += thread_now_us() - t0;
    return 1;
}

/* The game's colour keys of the stage's picture (image.h, spec_materiaux_textures 9). */
uint32_t use_key(const TexUse *use) {
    return image_stage_key(use->flags, use->type, use->key);
}

static int shared_key(const char *key) {
    return (key[0] == 'm' || key[0] == 'g') && key[1] == ':';
}

/* Room for one more texture in the current model's list. */
static int tex_room(void) {
    if (g_m->texture_count >= g_m->texture_cap) {
        int cap = g_m->texture_cap ? g_m->texture_cap * 2 : 64;
        unsigned *t = realloc(g_m->textures, (size_t)cap * sizeof(*t));
        char(*n)[72];
        if (!t) return 0;
        g_m->textures = t;
        n = realloc(g_m->tex_name, (size_t)cap * sizeof(*n));
        if (!n) return 0;
        g_m->tex_name = n;
        g_m->texture_cap = cap;
    }
    return 1;
}

/* A model's own texture, else a shared one another model loaded (its reference is taken for this model), else one the
   track made under the same name (spec_materiaux_textures 2: one registry for the scene, the track loaded first;
   CAR_CUBE_DX9 of Jacksonville...): held from the track (track_borrow_tex), given back when no model holds it. */
unsigned cached_tex(const char *key) {
    int t, room;
    unsigned tex = 0;
    for (t = 0; t < g_texture_count; t++) {
        if (str_eq(g_tex_name[t], key)) {
            return g_textures[t];
        }
    }
    if (!shared_key(key) || !tex_room()) {
        return 0;
    }
    /* (the registry is shared with the frames and the models' load thread: spin_async.c) */
    load_lock(LOCK_TEX_REGISTRY);
    for (t = 0; t < g_reg_count && !tex; t++) {
        if (str_eq(g_reg[t].key, key)) {
            g_reg[t].refs++;
            tex = g_reg[t].tex;
        }
    }
    room = reg_room();
    load_unlock(LOCK_TEX_REGISTRY);
    if (tex) {
        str_copy(g_tex_name[g_texture_count], sizeof(g_tex_name[0]), key);
        g_textures[g_texture_count++] = tex;
        return tex;
    }
    /* the track's own (asked outside the lock: on the load thread the main thread answers) */
    if (key[0] != 'm' || !room || !(tex = async_track_borrow_tex(key + 2))) return 0;
    str_copy(g_tex_name[g_texture_count], sizeof(g_tex_name[0]), key);
    g_textures[g_texture_count++] = tex;
    load_lock(LOCK_TEX_REGISTRY);
    if (reg_room()) {
        str_copy(g_reg[g_reg_count].key, sizeof(g_reg[0].key), key);
        g_reg[g_reg_count].tex = tex;
        g_reg[g_reg_count].refs = 1;
        g_reg[g_reg_count].bytes = 0;
        g_reg[g_reg_count].spill = 0;
        g_reg[g_reg_count].track = 1;
        g_reg_count++;
        g_track_taken++;
    }
    load_unlock(LOCK_TEX_REGISTRY);
    return tex;
}

/* A new texture of the current model: listed for the model and, under its key, in the registry. A model whose list is
   full cannot give it back later: it is deleted at once and 0 returned (logged once). */
unsigned keep_tex_sized(const char *key, unsigned tex, unsigned bytes) {
    static PLAT_THREAD_LOCAL int said;
    if (!tex) {
        return 0;
    }
    if (!tex_room()) {
        glview_free_tex(tex);
        if (!said) {
            char line[160];
            snprintf(line, sizeof(line), "spin: no memory for the model's texture list (%d), %s not kept", g_texture_count, key);
            glview_log(line);
            said = 1;
        }
        return 0;
    }
    str_copy(g_tex_name[g_texture_count], sizeof(g_tex_name[0]), key);
    g_textures[g_texture_count++] = tex;
    load_lock(LOCK_TEX_REGISTRY);
    if (reg_room()) {
        str_copy(g_reg[g_reg_count].key, sizeof(g_reg[0].key), key);
        g_reg[g_reg_count].tex = tex;
        g_reg[g_reg_count].refs = 1;
        g_reg[g_reg_count].bytes = bytes;
        g_reg[g_reg_count].track = 0;
        g_reg[g_reg_count].spill = tex_heap_bytes(tex);
        g_tex_total += bytes;
        g_spill_total += g_reg[g_reg_count].spill;
        g_reg_count++;
    }
    load_unlock(LOCK_TEX_REGISTRY);
    return tex;
}

/* GPU bytes of an uploaded texture: 4/3 of the base level with mips (a compressed DDS keeps its stored chain). */
unsigned gl_bytes(const GlTex *t, int format, int mips) {
    unsigned bw = (unsigned)(t->w + 3) / 4, bh = (unsigned)(t->h + 3) / 4;
    if (format == DDS_DXT1) return bw * bh * 8u * (mips ? 4u : 3u) / 3u;
    if (format == DDS_DXT4 || format == DDS_DXT5) return bw * bh * 16u * (mips ? 4u : 3u) / 3u;
    return (unsigned)t->w * (unsigned)t->h * 4u * (mips ? 4u : 3u) / 3u;
}

unsigned keep_tex(const char *key, unsigned tex) {
    return keep_tex_sized(key, tex, 0);
}

/* A track's map given back to it (track_return_tex), on the main thread: 1 when the track keeps it. */
typedef struct TrackReturn {
    unsigned tex;
    int kept;
} TrackReturn;

static void track_return_main(void *arg) {
    TrackReturn *r = arg;
    r->kept = track_return_tex(r->tex);
}

/* A model lets go of a texture; the last holder deletes it. */
void release_tex(unsigned tex) {
    int t, held = 0, track = 0;
    load_lock(LOCK_TEX_REGISTRY);
    for (t = 0; t < g_reg_count; t++) {
        if (g_reg[t].tex == tex) {
            track = g_reg[t].track;
            held = --g_reg[t].refs > 0;
            if (!held) {
                g_tex_total -= g_reg[t].bytes;
                g_spill_total -= g_reg[t].spill;
                g_reg[t] = g_reg[--g_reg_count];
            }
            break;
        }
    }
    load_unlock(LOCK_TEX_REGISTRY);
    if (held) return;
    if (track) {
        /* The track's map goes back to it (freed there once the track has gone). */
        TrackReturn r = {tex, 0};
        load_on_main("a track's texture given back", track_return_main, &r);
        if (r.kept) return;
    }
    glview_free_tex(tex);
}

unsigned upload_bytes(const char *key, const char *name, uint8_t *data, size_t size, int repeat) {
    GlTex tex = glview_upload_encoded(name, data, size, repeat);
    return keep_tex(key, tex.tex);
}

/* Mips of a texture (spec_modeles_voiture 5.3): with the MIP Mapping option, for a stage flagged 0x4 or 0x8; its
   level count (-1 all) is not enforced (vitaGL has no maximum level), except that one level is no mip at all. */
static int stage_mips(const TexUse *use) {
    return settings_value("MIP Mapping", 1.0f) > 0.0f && (use->flags & GMT_STAGE_MIPS) && use->mip_levels != 1;
}

/* How the levels of a mipped compressed map are sampled (spec_shaders 6.7): Texture Filter "Bilinear" takes the
   nearest level (1), "Trilinear" blends two (2), the anisotropic ones X2..X16 blend two with that anisotropy (3..6;
   the Vita's backend has no anisotropy and samples them as 2). */
static int mip_mode(void) {
    float tf = settings_value("Texture Filter", 1.0f);
    return tf >= 1.0f ? 1 + (int)(tf < 5.0f ? tf : 5.0f) : 1;
}

static const TexUse k_use_plain = {GMT_STAGE_MIPS, -1, 0, 1};

/* A decoded texture of a car: the DXT the game's Direct3D makes of it with Compressed Textures (dxt the file's rule,
   spec_materiaux_textures 6; glview_auto_dxt_rgba), else its RGBA texels as before. *format: the stored format. */
static GlTex rgba_or_dxt(const char *file, const Image *img, int dxt, const TexUse *use, int mips, int *format) {
    size_t n = 0;
    uint8_t *dds = dxt != DDS_NONE ? glview_auto_dxt_rgba(file, img->rgba, img->width, img->height, dxt, use->flags, mips, &n) : 0;
    if (dds) {
        GlTex t = glview_upload_encoded_mips(file, dds, n, 1, mips ? mip_mode() : 0);
        free(dds);
        *format = dxt;
        return t;
    }
    *format = DDS_RAW;
    return glview_upload_rgba_mips(img->rgba, img->width, img->height, 1, mips);
}

/* A model texture from its file's bytes (spec_modeles_voiture 5.2-5.4). The detail skip (g_tex_skip) takes a DDS's
   own smaller level, or halves another image; a stage flagged 0x1 is never reduced. DXT3 / DXT2 and uncompressed
   DDS, TGA and BMP are sent as RGBA with mips; a picture takes the game's colour keys of its stage, a DDS none
   (spec_materiaux_textures 9). DXT1 / DXT5 stay compressed: vitaGL takes
   a compressed texture as its base level only, so they have no mips there. One the car repeats (UV span of 2 or more:
   tiled) would turn its fine pattern (carbon weave, grille) into a checkerboard from any distance; that one, when
   its stage wants mips, is decoded to RGBA with its mips instead (a port memory choice; the game mips them all).
   The file's bytes (malloc'd) are the function's: the levels skipped are cut in the buffer itself and the bytes are
   freed as soon as they are decoded (load peak: neither a copy of the file nor the file beside the upload). */
GlTex make_tex(const char *file, TexSrc *src, const TexUse *use, int skip, int max_side, int tiled, int opaque,
               unsigned *bytes) {
    GlTex tex = {0, 0, 0};
    Image img;
    uint64_t t0 = thread_now_us();
    uint8_t *data = src->data;
    size_t size = src->size;
    int mips = stage_mips(use);
    /* The texels the cache gave are a picture's (BMP / TGA), already at the port's cap. */
    int format = src->w > 0 ? DDS_NONE : image_dds_format(data, size);
    src->data = 0;
    *bytes = 0;
    glview_upload_name(file); /* named in log.txt if no GPU heap can hold it */
    if (use->flags & GMT_STAGE_NO_REDUCE) {
        skip = 0;
    }
    if (format != DDS_NONE) {
        int compressed = format == DDS_DXT1 || format == DDS_DXT4 || format == DDS_DXT5;
        if (skip > 0 || max_side > 0) image_dds_cut(&data, &size, skip, max_side);
        if (compressed && max_side > 0) {
            /* A capped map without the stored level at that size stays compressed rather than decoded at full size. */
            int w, h, levels, block;
            if (image_dds_info(data, size, &w, &h, &levels, &block) && (w > 2 * max_side || h > 2 * max_side)) {
                tiled = 0;
            }
        }
        if (compressed && mips && !opaque && (!tiled || glview_dds_has_chain(data, size))) {
            /* The file's own mip chain, kept compressed as the game samples it (spec_modeles_voiture 5.3, spec_shaders
               6.7). A repeated map that cannot have it is decoded below. */
            tex = glview_upload_encoded_mips(file, data, size, 1, mip_mode());
        }
        if (!tex.tex && (!compressed || (mips && tiled))) {
            /* Decoded on the CPU: its texels must fit the newlib heap beside the file (port; PORTING "The newlib
               heap, decoding and raising the textures"). A compressed map that would only be decoded for its mips is
               sent compressed instead; another one takes the file's next level while its texels find no room, then is
               left out; the log says so (glview_note_heap). */
            int tries, w = 0, h = 0;
            for (tries = 0; tries < 4; tries++) {
                image_dds_size(data, size, &w, &h);
                if (glview_heap_room((size_t)w * (size_t)h * 4u) && image_dds_decode(data, size, opaque, &img)) {
                    if (!compressed) {
                        /* No other way to send it: the file goes before the upload. */
                        free(data);
                        data = 0;
                    }
                    tex = rgba_or_dxt(file, &img, src->dxt, use, mips, &format);
                    image_free(&img);
                    if (tries) glview_note_heap(file, tex.w, tex.h, tex.tex != 0);
                    break;
                }
                if (compressed) break;
                if (glview_heap_room((size_t)w * (size_t)h * 4u) && !image_no_room()) break; /* not a DDS the port reads */
                if (!image_dds_cut(&data, &size, 1, 0)) {
                    glview_note_heap(file, w, h, 0);
                    break;
                }
            }
        }
        if (!tex.tex && compressed) {
            tex = glview_upload_encoded(file, data, size, 1);
        }
    } else if (src->w > 0 ? (img.width = src->w, img.height = src->h, img.rgba = data, data = 0, image_reduce(&img, skip, max_side))
                          : glview_decode_fit(file, data, size, 1, use_key(use),
                                              skip + (src->cap > 0 ? image_cap_levels(file, data, size, src->cap, 0, 0) : 0), max_side, &img)) {
        /* Decoded straight at its level (image_decode_level: the same texels as the whole picture keyed, then
           halved), or one level smaller while the heap has no room for it (noted). The port's cap comes first, then
           the detail skip: so many halvings more. The cache's texels are at the cap, keyed: halved on from there. */
        free(data);
        data = 0;
        /* A texture the game keeps in the file's format without alpha has its keyed texels opaque black. */
        if (opaque || !glview_stage_keeps_alpha(src->talpha, src->dxt, use->flags, img.width, img.height)) image_opaque(&img);
        tex = rgba_or_dxt(file, &img, src->dxt, use, mips, &format);
        image_free(&img);
    }
    free(data);
    if (tex.tex) {
        *bytes = gl_bytes(&tex, format, mips);
    }
    glview_upload_name(0);
    g_lt.tex_make += thread_now_us() - t0;
    return tex;
}

/* A texture of the car being loaded, kept under its registry key. The file's bytes are make_tex's. */
unsigned upload_tex(const char *key, const char *file, TexSrc *src, const TexUse *use, int tiled) {
    unsigned bytes;
    size_t size = src->size;
    GlTex tex = make_tex(file, src, use, g_tex_skip, 0, tiled, 0, &bytes);
    peak_watch(file, size);
    return keep_tex_sized(key, tex.tex, bytes);
}
PLAT_THREAD_LOCAL int g_win_late = -1;
PLAT_THREAD_LOCAL char g_late_kept[LATE_KEPT][64];
PLAT_THREAD_LOCAL unsigned char g_late_cube[LATE_KEPT];
PLAT_THREAD_LOCAL int g_late_kept_n, g_late_cube_n, g_tex_cube;

/* Where the window gives a name: 1 from a folder or an archive before the pack's last archives (g_win_late), 2 from
   those archives only, 0 nowhere. */
static int win_where_late(const char *name) {
    MasWhere w;
    if (!mas_search_where(&g_search, name, &w)) return 0;
    return w.mas < g_win_late ? 1 : 2;
}

static void late_kept(const char *base) {
    int k;
    for (k = 0; k < g_late_kept_n && k < LATE_KEPT; k++) {
        if (strcasecmp(g_late_kept[k], base) == 0) {
            if (g_tex_cube && !g_late_cube[k]) g_late_cube[k] = 1, g_late_cube_n++;
            return;
        }
    }
    if (g_late_kept_n < LATE_KEPT) {
        str_copy(g_late_kept[g_late_kept_n], sizeof(g_late_kept[0]), base);
        g_late_cube[g_late_kept_n] = (unsigned char)(g_tex_cube != 0);
        g_late_cube_n += g_tex_cube != 0;
    }
    g_late_kept_n++;
}

/* The load's line when the window kept a texture's own file over a .DDS of the pack's last archives. */
void late_kept_line(void) {
    char line[LATE_KEPT * 80 + 300];
    size_t n;
    int k;
    if (!g_late_kept_n || g_win_late < 0 || g_win_late >= g_search.mas_count) return;
    n = (size_t)snprintf(line, sizeof(line),
                         "showroom: %d textures read from the window's own file, not the .DDS of the same name in the pack's MAS of "
                         "another folder (%s and after, last in the window):",
                         g_late_kept_n, g_search.mas[g_win_late].path);
    for (k = 0; k < g_late_kept_n && k < LATE_KEPT && n < sizeof(line); k++)
        n += (size_t)snprintf(line + n, sizeof(line) - n, " %s%s", g_late_kept[k], g_late_cube[k] ? " (cube stage)" : "");
    glview_log(line);
}

/* A texture file the way the game looks it up (spec_modeles_voiture 5.1): <base>.DDS first, then <base> with the name's
   own extension (the bare name when it has none); nothing else. ext includes its dot. The game tries the first over the
   whole window, then the second (the first found wins). With the showroom pack's archives of another folder in the
   window (g_win_late: its shared.MAS, Shift Street's), the rest of the window first for both names: a <base>.DDS only
   those archives hold does not take the place of the <base><ext> the car's window holds (SSTR's Mustang Gymkhana 7: its
   cube stage SPECULAR.TGA, in its own CMAPS MAS, would read shared.mas's SPECULAR.DDS, a 2D DXT5, and the game's filled
   cube of such a file is magenta: the whole car magenta; PORTING "The showroom picked (port choice)"). *late: 1 when
   those archives put the name's own file first (texture_files notes it for the load's line). */
int texture_order(const char *base, const char *ext, char files[2][224], int *late) {
    int n = 0;
    if (late) *late = 0;
    snprintf(files[n++], sizeof(files[0]), "%s.DDS", base);
    if (!ext || strcasecmp(ext, ".dds") != 0) {
        snprintf(files[n++], sizeof(files[0]), "%s%s", base, ext ? ext : "");
    }
    if (n == 2 && g_win_late >= 0 && g_win_late < g_search.mas_count && win_where_late(files[0]) == 2 && win_where_late(files[1]) == 1) {
        char dds[224];
        memcpy(dds, files[0], sizeof(dds));
        memcpy(files[0], files[1], sizeof(dds));
        memcpy(files[1], dds, sizeof(dds));
        if (late) *late = 1;
    }
    return n;
}

int texture_files(const char *base, const char *ext, char files[2][224]) {
    int late, n = texture_order(base, ext, files, &late);
    if (late) late_kept(base);
    return n;
}

/* A material's map no file gave (spec_materiaux_textures 12): not found, or found (`found`, the file pull_tex gave) and
   not read; log.txt (glview_tex_not_loaded) and the survey's lists tell which, the second with the file's kind. */
static void tex_not_loaded(const char *asked, const char *found) {
    char owner[PATH_CAP + 8], kind[160] = "";
    const char *car = strrchr(g_veh_path, '/');
    int head = found && strcmp(found, g_pull_file) == 0 && g_pull_got > 0;
    snprintf(owner, sizeof(owner), "car %s", car ? car + 1 : g_veh_path);
    glview_tex_not_loaded(owner, asked, found, head ? g_pull_head : 0, head ? g_pull_got : 0, head ? g_pull_full : 0, kind, sizeof(kind));
    if (found) sv_unread(asked, found, kind);
    else sv_missing(asked);
}

/* The registry's key of a material's texture: its name without its extension, with its frame. */
static void named_key(const char *base, int frame, char *key, size_t cap) {
    snprintf(key, cap, "m:%s#%d", base, frame);
    str_tolower(key);
}

static int known_tex(const char *key);

/* 1 when the model or the registry holds a material's texture already (upload_named would read no file). */
int named_tex_known(const char *name, int frame) {
    char key[72], base[64];
    char *dot;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    named_key(base, frame, key, sizeof(key));
    return known_tex(key);
}

/* Material textures. The registry key is the name without its extension (STK_BODY.TGA and STK_BODY.DDS are the same
   texture), with the frame of an animated one. An animated stage loads <base>NN; a frame asked of a still texture
   (cockpit lamps) falls back on the plain name. */
unsigned upload_named(const char *name, int frame, const TexUse *use, int tiled) {
    char key[72];
    char base[64];
    char ext[16] = "", found[224] = "";
    char *dot;
    unsigned tex;
    int t, pass;
    if (!name || !name[0]) {
        return 0;
    }
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(ext, sizeof(ext), dot);
        *dot = 0;
    }
    if (g_survey_fn) {
        /* The survey: the first of its file names the window has (the order below), none read. */
        char where[PATH_CAP + 140], asked[96];
        for (pass = frame >= 0 ? 0 : 1; pass < 2; pass++) {
            char stem[80], files[2][224];
            int n;
            if (pass == 0) snprintf(stem, sizeof(stem), "%s%02d", base, frame);
            else str_copy(stem, sizeof(stem), base);
            n = texture_files(stem, ext, files);
            for (t = 0; t < n; t++) {
                if (survey_where(files[t], where, sizeof(where))) {
                    survey_note(SPIN_SURVEY_TEX, files[t], where);
                    return 0;
                }
            }
        }
        snprintf(asked, sizeof(asked), frame >= 0 ? "%s (image %d)" : "%s", name, frame);
        survey_note(SPIN_SURVEY_TEX, asked, 0);
        return 0;
    }
    named_key(base, frame, key, sizeof(key));
    if ((tex = cached_tex(key)) != 0) {
        return tex;
    }
    for (pass = frame >= 0 ? 0 : 1; pass < 2; pass++) {
        char stem[80];
        char files[2][224];
        int n;
        if (pass == 0) {
            snprintf(stem, sizeof(stem), "%s%02d", base, frame);
        } else {
            str_copy(stem, sizeof(stem), base);
        }
        n = texture_files(stem, ext, files);
        for (t = 0; t < n; t++) {
            TexSrc src;
            if (pull_tex(files[t], use->flags, use_key(use), &src)) {
                str_copy(found, sizeof(found), files[t]);
                tex = upload_tex(key, files[t], &src, use, tiled);
                if (tex) {
                    return tex;
                }
            }
        }
    }
    tex_not_loaded(name, found[0] ? found : 0);
    return 0;
}

void lamp_glow_note(const GmtMaterial *m) {
    int i, f = m->seq_count > 1 ? m->seq[1] : 1;
    for (i = 0; i < g_glow_n; i++) {
        if (g_glow[i].file == f && strcasecmp(g_glow[i].tex, m->texture) == 0) return;
    }
    if (g_glow_n >= (int)(sizeof(g_glow) / sizeof(g_glow[0]))) return;
    str_copy(g_glow[g_glow_n].tex, sizeof(g_glow[0].tex), m->texture);
    g_glow[g_glow_n].file = f;
    for (i = 0; i < 3; i++) g_glow[g_glow_n].emis[i] = m->emissive[i];
    g_glow_n++;
}

int disc_glow_material(const GmtMaterial *m) {
    return has_word(m->name, "discglow") || has_word(m->texture, "discglow");
}

/* How the texture of a material's base stage (level 0's first, the one drawn) is made. */
TexUse material_use(const GmtMaterial *m) {
    TexUse use = k_use_plain;
    if (m->base >= 0 && m->base < m->stage_count) {
        const GmtStage *st = &m->stages[m->base];
        use.flags = st->flags;
        use.mip_levels = st->mip_levels;
        use.key = st->key;
        use.type = st->type;
    }
    return use;
}

/* ---- One registry of textures by name for every stage type (spec_materiaux_textures 2.1) ---- The game looks a
   stage's texture up by its base name (without the extension, in capitals, 00 added for an animated one) whatever the
   stage's type, and creates it only when no texture of that name exists: the first stage of the scene that names it
   (each GMT in the load's order, its primitives in turn, each one's material at its drawn level, its stages in order)
   makes it a cube (stage type 11, CubeMap: flags 0x14) or a 2D texture (any other type), and every later stage of that
   name takes that texture as it is. A cube stage whose name a 2D stage created first (a material's stage 0 BLACK.BMP
   and stage 1 BLACK.BMP, 1.DDS twice: SSTR's Nissan Silvia S13 InitialD and Laurel C33) samples that 2D texture; a 2D
   stage whose name a cube stage created first, the cube. The port keeps the cube maps apart under their own key (#cube,
   its backends make them differently); making such a stage the game's filled cube of a 2D file
   (glview_upload_cube_stage: magenta of alpha 0) would paint those cars' trims pink. This list: the kind of each name
   this load creates first, in the game's order (tex_kind_mesh). */
typedef struct TexKind {
    char key[68];
    uint8_t cube;
} TexKind;
static TexKind *g_tk;
int g_tk_n, g_tk_cap;

/* A stage the registry holds: not the engine's generated maps (SpecularPowerMap 9, CubeNormalizer 14, types 15 and 99:
   the game's own branches) nor MATH. */
int tex_kind_stage(const GmtStage *st) {
    return st->texture[0] && strcasecmp(st->texture, "MATH") != 0 && st->type != 9 && st->type != 14 && st->type != 15 &&
           st->type != 99;
}

static void tex_kind_key(const GmtStage *st, char *key, size_t cap) {
    char base[64];
    char *dot;
    str_copy(base, sizeof(base), st->texture);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    snprintf(key, cap, "%s%s", base, st->frames > 1 ? "00" : "");
    str_tolower(key);
}

/* What the scene holds already under a name (an earlier load: the track or the showroom's scene, a model before this
   one): 1 a cube, 0 a 2D texture, -1 none. */
static int tex_kind_scene(const char *key) {
    static const char *const k2d[3] = {"s", "-1", "0"};
    char k[96];
    int i;
    snprintf(k, sizeof(k), "m:%s#cube", key);
    if (known_tex(k) || async_track_tex_known(k + 2)) return 1;
    for (i = 0; i < 3; i++) {
        snprintf(k, sizeof(k), "m:%s#%s", key, k2d[i]);
        if (known_tex(k) || async_track_tex_known(k + 2)) return 0;
    }
    return -1;
}

/* The kind of the texture a stage gets: 1 a cube, 0 a 2D texture (this load's first creation, else the scene's, else
   the stage's own). */
int tex_kind_of(const GmtStage *st) {
    char key[68];
    int i, k;
    tex_kind_key(st, key, sizeof(key));
    for (i = 0; i < g_tk_n; i++) {
        if (strcmp(g_tk[i].key, key) == 0) return g_tk[i].cube;
    }
    k = tex_kind_scene(key);
    return k >= 0 ? k : st->type == 11;
}

/* The stages of a material's drawn level, in order: each name this load meets first, with the kind its creation gives. */
static void tex_kind_material(const GmtMaterial *m, int level) {
    int first, count, s, i;
    if (level < 0 || level > 2) return;
    first = m->levels[level].first;
    count = m->levels[level].count;
    for (s = first; s >= 0 && s < first + count && s < m->stage_count; s++) {
        const GmtStage *st = &m->stages[s];
        char key[68];
        int known = 0;
        if (!tex_kind_stage(st)) continue;
        tex_kind_key(st, key, sizeof(key));
        for (i = 0; i < g_tk_n && !known; i++) known = strcmp(g_tk[i].key, key) == 0;
        if (known || tex_kind_scene(key) >= 0) continue;
        if (!LIST_ROOM(g_tk, g_tk_cap, g_tk_n + 1)) return;
        str_copy(g_tk[g_tk_n].key, sizeof(g_tk[0].key), key);
        g_tk[g_tk_n++].cube = st->type == 11;
    }
}

/* A loaded GMT's textures as the game creates them: its primitives in order, each material once, at its drawn level
   (shader_resolve's; a mesh the port does not draw: the level its names give). */
void tex_kind_mesh(const GmtMesh *mesh, int drawn) {
    int p, q;
    for (p = 0; p < mesh->prim_count; p++) {
        int mt = mesh->prims[p].material, seen = 0;
        if (mt < 0 || mt >= mesh->material_count) continue;
        for (q = 0; q < p && !seen; q++) seen = mesh->prims[q].material == mt;
        if (seen) continue;
        if (drawn) {
            RMat r;
            shader_resolve(&mesh->materials[mt], SHADER_MODEL, &r);
            tex_kind_material(&mesh->materials[mt], r.level);
        } else {
            tex_kind_material(&mesh->materials[mt], mesh->materials[mt].level);
        }
    }
}

/* A cube stage that samples a 2D texture (tex_kind_of 0): Direct3D samples the texture bound with the coordinates the
   program gives (its texCUBE's direction, the reflection, a unit vector), a 2D texture at that direction's x and y, in
   the stage's addressing (Wrap for the game's own blocks, a block's SamplerState Clamp: spec_shaders 1.3, point 5). The
   port's programs read a cube: one is made whose texel at each direction d is the 2D picture at (d.x, d.y), the faces
   in Direct3D's order and orientation (as a DDS cube stores them), RGBA8 with its levels; a picture of one colour gives
   that colour everywhere (BLACK.DDS). The file is the name's (its .DDS first, as any texture). */
static void c2d_sample(const Image *im, float u, float v, int clamp, uint8_t out[4]) {
    float x, y, fx, fy;
    int x0, y0, x1, y1, c;
    if (clamp) {
        u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
        v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
    } else {
        u -= floorf(u);
        v -= floorf(v);
    }
    x = u * (float)im->width - 0.5f;
    y = v * (float)im->height - 0.5f;
    x0 = (int)floorf(x);
    y0 = (int)floorf(y);
    fx = x - (float)x0;
    fy = y - (float)y0;
    x1 = x0 + 1;
    y1 = y0 + 1;
    if (clamp) {
        x0 = x0 < 0 ? 0 : x0 >= im->width ? im->width - 1 : x0;
        x1 = x1 < 0 ? 0 : x1 >= im->width ? im->width - 1 : x1;
        y0 = y0 < 0 ? 0 : y0 >= im->height ? im->height - 1 : y0;
        y1 = y1 < 0 ? 0 : y1 >= im->height ? im->height - 1 : y1;
    } else {
        x0 = ((x0 % im->width) + im->width) % im->width;
        x1 = ((x1 % im->width) + im->width) % im->width;
        y0 = ((y0 % im->height) + im->height) % im->height;
        y1 = ((y1 % im->height) + im->height) % im->height;
    }
    for (c = 0; c < 4; c++) {
        const uint8_t *r0 = im->rgba + (size_t)y0 * (size_t)im->width * 4, *r1 = im->rgba + (size_t)y1 * (size_t)im->width * 4;
        float a = r0[x0 * 4 + c] * (1.0f - fx) + r0[x1 * 4 + c] * fx, b = r1[x0 * 4 + c] * (1.0f - fx) + r1[x1 * 4 + c] * fx;
        float t = a * (1.0f - fy) + b * fy;
        out[c] = (uint8_t)(t < 0.0f ? 0 : t > 255.0f ? 255 : (int)(t + 0.5f));
    }
}

static unsigned upload_cube_2d(const char *name, int clamp) {
    char key[80], base[64], files[2][224];
    char *dot;
    uint8_t *data = 0, *dds;
    size_t size = 0, bytes;
    Image im;
    unsigned tex = 0;
    int n, levels, f, l, i, j, same = 1, side;
    if (!name || !name[0] || strcasecmp(name, "MATH") == 0) return 0;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    snprintf(key, sizeof(key), "m:%s#c2d%c", base, clamp ? 'c' : 'w');
    str_tolower(key);
    if ((tex = cached_tex(key)) != 0) return tex;
    n = texture_files(base, dot ? name + (dot - base) : "", files);
    if (!pull_named(files[0], &data, &size) && (n < 2 || !pull_named(files[1], &data, &size))) {
        tex_not_loaded(name, 0);
        return 0;
    }
    memset(&im, 0, sizeof(im));
    if (size >= 128 && memcmp(data, "DDS ", 4) == 0) {
        if (data[113] & 0x02) {
            /* A cube DDS that a 2D stage created: the game fills that 2D texture with its constant (sec. 9.2: 0x00FF00FF,
               transparent black in a DXT1, alpha 1 in a format without alpha), one colour. */
            unsigned pf = (unsigned)data[80] | (unsigned)data[81] << 8;
            int fourcc = (pf & 0x4u) != 0, dxt1 = fourcc && memcmp(data + 84, "DXT1", 4) == 0, alpha = fourcc || (pf & 0x1u);
            im.width = im.height = 1;
            im.rgba = malloc(4);
            if (im.rgba) {
                im.rgba[0] = im.rgba[2] = dxt1 ? 0 : 255;
                im.rgba[1] = 0;
                im.rgba[3] = alpha ? 0 : 255;
            }
        } else if (!image_dds_decode(data, size, 0, &im)) {
            im.rgba = 0;
        }
    } else if (image_decode_plain(name, data, size, &im)) {
        image_stage_keys(&im, glview_file_key(name, data, size, 0, 0, 0), image_file_alpha(name, data, size));
    }
    free(data);
    if (!im.rgba || im.width <= 0 || im.height <= 0) {
        image_free(&im);
        return 0;
    }
    for (i = 1; i < im.width * im.height && same; i++) same = memcmp(im.rgba, im.rgba + (size_t)i * 4, 4) == 0;
    side = im.width > im.height ? im.width : im.height;
    for (n = 1; n < side && n < 128; n *= 2) {
    }
    if (same) n = 1;
    for (levels = 1; (n >> (levels - 1)) > 1; levels++) {
    }
    for (bytes = 0, l = 0; l < levels; l++) bytes += (size_t)(n >> l) * (size_t)(n >> l) * 4;
    dds = calloc(1, 128 + 6 * bytes);
    if (dds) {
        uint8_t *px = dds + 128;
        memcpy(dds, "DDS ", 4);
        dds[4] = 124;
        dds[8] = 0x07, dds[9] = 0x10, dds[10] = 0x02; /* caps, height, width, pixel format, level count */
        dds[12] = (uint8_t)n, dds[13] = (uint8_t)(n >> 8);
        dds[16] = (uint8_t)n, dds[17] = (uint8_t)(n >> 8);
        dds[28] = (uint8_t)levels;
        dds[76] = 32;
        dds[80] = 0x41;
        dds[88] = 32;
        dds[92 + 2] = 0xFF;
        dds[96 + 1] = 0xFF;
        dds[100] = 0xFF;
        dds[104 + 3] = 0xFF;
        dds[108] = 0x08, dds[109] = 0x10, dds[110] = 0x40; /* complex, texture, mipmap */
        dds[113] = 0xFE;                                   /* a cube with its six faces */
        for (f = 0; f < 6; f++) {
            uint8_t *face = px;
            for (j = 0; j < n; j++) {
                for (i = 0; i < n; i++) {
                    float sc = ((float)i + 0.5f) / (float)n * 2.0f - 1.0f, tc = ((float)j + 0.5f) / (float)n * 2.0f - 1.0f;
                    float d[3], len;
                    uint8_t c[4], *o = face + ((size_t)j * (size_t)n + (size_t)i) * 4;
                    /* Direct3D's faces: +x, -x, +y, -y, +z, -z; s across, t down */
                    switch (f) {
                    case 0: d[0] = 1.0f, d[1] = -tc, d[2] = -sc; break;
                    case 1: d[0] = -1.0f, d[1] = -tc, d[2] = sc; break;
                    case 2: d[0] = sc, d[1] = 1.0f, d[2] = tc; break;
                    case 3: d[0] = sc, d[1] = -1.0f, d[2] = -tc; break;
                    case 4: d[0] = sc, d[1] = -tc, d[2] = 1.0f; break;
                    default: d[0] = -sc, d[1] = -tc, d[2] = -1.0f; break;
                    }
                    len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                    c2d_sample(&im, d[0] / len, d[1] / len, clamp, c);
                    o[0] = c[2], o[1] = c[1], o[2] = c[0], o[3] = c[3]; /* b g r a */
                }
            }
            /* its levels: a 2 x 2 box of the level above */
            for (l = 1; l < levels; l++) {
                int pn = n >> (l - 1), ln = n >> l, k;
                uint8_t *src = face, *dst;
                for (k = 1; k < l; k++) src += (size_t)(n >> (k - 1)) * (size_t)(n >> (k - 1)) * 4;
                dst = src + (size_t)pn * (size_t)pn * 4;
                for (j = 0; j < ln; j++) {
                    for (i = 0; i < ln; i++) {
                        for (k = 0; k < 4; k++) {
                            unsigned sum = src[((size_t)(2 * j) * pn + 2 * i) * 4 + k] + src[((size_t)(2 * j) * pn + 2 * i + 1) * 4 + k] +
                                           src[((size_t)(2 * j + 1) * pn + 2 * i) * 4 + k] + src[((size_t)(2 * j + 1) * pn + 2 * i + 1) * 4 + k];
                            dst[((size_t)j * ln + i) * 4 + k] = (uint8_t)((sum + 2) / 4);
                        }
                    }
                }
            }
            px += bytes;
        }
        tex = gfx_tex_cube(dds, 128 + 6 * bytes);
        free(dds);
    }
    image_free(&im);
    sv_c2d(name, 1);
    return keep_tex_sized(key, tex, tex ? (unsigned)(6 * bytes) : 0u);
}


static unsigned upload_cube(const char *name) {
    char key[72], base[64], files[2][224];
    char *dot;
    uint8_t *data = 0;
    size_t size = 0;
    unsigned tex;
    int n;
    if (!name || !name[0] || strcasecmp(name, "MATH") == 0) return 0;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) *dot = 0;
    snprintf(key, sizeof(key), "m:%s#cube", base);
    str_tolower(key);
    if ((tex = cached_tex(key)) != 0) return tex;
    g_tex_cube = 1;
    n = texture_files(base, dot ? name + (dot - base) : "", files);
    g_tex_cube = 0;
    if (!pull_named(files[0], &data, &size) && (n < 2 || !pull_named(files[1], &data, &size))) {
        tex_not_loaded(name, 0);
        return 0;
    }
    {
        /* A DDS that is not a cube map: the game's cube filled with its constant (glview_upload_cube_stage); a picture: none. */
        int flat = 0;
        tex = glview_upload_cube_stage(data, size, &flat);
        if (flat) sv_flat_dds(name);
    }
    free(data);
    if (!tex) sv_flat(name);
    return keep_tex_sized(key, tex, tex ? 131072u : 0u);
}

/* A map of another stage (specular, bump, detail): compressed, as the game keeps them (glview_upload_stage), with the
   detail skip unless the stage is flagged 0x1. Shared by name like the other material maps. A picture takes the game's
   colour keys of its stage (spec_materiaux_textures 9). */
static unsigned upload_stage(const GmtStage *st, int file) {
    char key[72], base[64], ext[16] = "", files[2][224], found[224] = "";
    char *dot;
    unsigned tex;
    int n, t;
    if (!st->texture[0] || strcasecmp(st->texture, "MATH") == 0) return 0;
    str_copy(base, sizeof(base), st->texture);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(ext, sizeof(ext), dot);
        *dot = 0;
    }
    if (file >= 0) {
        /* a stage with several images: its files <name>NN, two digits at least (spec_objets_etat 3.1) */
        char stem[80];
        snprintf(stem, sizeof(stem), "%s%02d", base, file);
        str_copy(base, sizeof(base), stem);
    }
    snprintf(key, sizeof(key), "m:%s#s", base);
    str_tolower(key);
    if ((tex = cached_tex(key)) != 0) return tex;
    n = texture_files(base, ext, files);
    for (t = 0; t < n; t++) {
        TexSrc src;
        uint32_t ckey = image_stage_key(st->flags, st->type, st->key);
        if (pull_tex(files[t], st->flags, ckey, &src)) {
            str_copy(found, sizeof(found), files[t]);
            int mips = settings_value("MIP Mapping", 1.0f) > 0.0f && (st->flags & GMT_STAGE_MIPS) && st->mip_levels != 1;
            int skip = (st->flags & GMT_STAGE_NO_REDUCE) ? 0 : g_tex_skip;
            size_t size = src.size;
            GlTex g;
            if (src.w > 0) {
                /* A picture's texels at the port's cap, from the cache: halved on by the detail skip. With Compressed
                   Textures, the DXT the game makes of them (spec_materiaux_textures 6). */
                Image img;
                size_t n = 0;
                uint8_t *dds = 0;
                img.width = src.w;
                img.height = src.h;
                img.rgba = src.data;
                if (src.dxt != DDS_NONE && image_reduce(&img, skip, 0)) {
                    src.data = img.rgba;
                    src.w = img.width;
                    src.h = img.height;
                    skip = 0;
                    dds = glview_auto_dxt_rgba(files[t], src.data, src.w, src.h, src.dxt, st->flags, mips, &n);
                } else if (src.dxt != DDS_NONE) {
                    src.data = 0; /* freed by image_reduce */
                }
                if (dds) {
                    g = glview_upload_stage(files[t], dds, n, 0, mips ? mip_mode() : 0, 0);
                    free(dds);
                } else if (src.data) {
                    if (!glview_stage_keeps_alpha(src.talpha, src.dxt, st->flags, src.w, src.h)) {
                        img.width = src.w;
                        img.height = src.h;
                        img.rgba = src.data;
                        image_opaque(&img);
                    }
                    g = glview_upload_stage_rgba(files[t], &src.data, src.w, src.h, skip);
                } else {
                    g.tex = 0;
                }
            } else {
                if (image_dds_format(src.data, src.size) != DDS_NONE) {
                    /* A DDS's skipped levels are cut in its own buffer (the same DDS glview_upload_stage would copy
                       out); the port's cap was cut before them (pull_tex). */
                    if (skip > 0 && image_dds_cut(&src.data, &src.size, skip, 0)) skip = 0;
                } else if (src.cap > 0) {
                    /* A picture: the cap's halvings, then the skip's. */
                    skip += image_cap_levels(files[t], src.data, src.size, src.cap, 0, 0);
                }
                {
                    /* Compressed Textures (spec_materiaux_textures 6), with the stage's colour keys. */
                    size_t n = 0;
                    uint8_t *dds = glview_auto_dxt(files[t], src.data, src.size, st->flags, 1, ckey, 0, skip, 0, mips, &n);
                    if (dds) {
                        free(src.data);
                        src.data = dds;
                        src.size = n;
                        skip = 0;
                    } else {
                        ckey = glview_file_key(files[t], src.data, src.size, st->flags, ckey, skip);
                    }
                }
                g = glview_upload_stage(files[t], src.data, src.size, skip, mips ? mip_mode() : 0, ckey);
            }
            free(src.data);
            peak_watch(files[t], size);
            if (g.tex) return keep_tex_sized(key, g.tex, (unsigned)g.w * (unsigned)g.h);
        }
    }
    tex_not_loaded(st->texture, found[0] ? found : 0);
    return 0;
}

/* The maps of the other stages are only listed while the meshes are read (port, GPU memory budget): the model's
   geometry goes to the GPU first, then every texture of the model is loaded at the level the budget gives for the
   whole model (plan_textures). A listed map stands in the materials as SPIN_HOLD + its index until then. */
#define SPIN_HOLD 0x7F000000u
StageWant *g_want; /* as many as the model's stages name (grown; the game has no such list) */
int g_want_n, g_want_cap;
static unsigned *g_want_got;
static int g_want_got_cap;

static void stage_key(const char *texture, int cube, char *key, size_t cap, char *base, size_t bcap, char *ext, size_t ecap) {
    char *dot;
    str_copy(base, bcap, texture);
    dot = strrchr(base, '.');
    if (ext) ext[0] = 0;
    if (dot) {
        if (ext) str_copy(ext, ecap, dot);
        *dot = 0;
    }
    if (cube >= 2) snprintf(key, cap, "m:%s#c2d%c", base, cube == 3 ? 'c' : 'w');
    else snprintf(key, cap, cube ? "m:%s#cube" : "m:%s#s", base);
    str_tolower(key);
}

unsigned want_stage(const GmtStage *st, int cube, int file) {
    char key[72], base[64];
    unsigned tex;
    int i;
    if (!st->texture[0] || strcasecmp(st->texture, "MATH") == 0) return 0;
    stage_key(st->texture, cube, key, sizeof(key), base, sizeof(base), 0, 0);
    if (!cube && file >= 0) {
        snprintf(key, sizeof(key), "m:%s%02d#s", base, file);
        str_tolower(key);
    }
    if ((tex = cached_tex(key)) != 0) return tex;
    for (i = 0; i < g_want_n; i++) {
        if (str_eq(g_want[i].key, key)) return SPIN_HOLD + (unsigned)i;
    }
    if (g_want_n >= g_want_cap) {
        int cap = g_want_cap ? g_want_cap * 2 : 256;
        StageWant *n = realloc(g_want, (size_t)cap * sizeof(StageWant));
        /* without memory for the list: loaded now, as before the plan */
        if (!n) return cube >= 2 ? upload_cube_2d(st->texture, cube == 3) : cube ? upload_cube(st->texture) : upload_stage(st, file);
        g_want = n;
        g_want_cap = cap;
    }
    str_copy(g_want[g_want_n].key, sizeof(g_want[0].key), key);
    g_want[g_want_n].st = *st;
    g_want[g_want_n].cube = cube;
    g_want[g_want_n].file = cube ? -1 : file;
    return SPIN_HOLD + (unsigned)g_want_n++;
}

/* The listed maps loaded and put in the model's materials. */
void bind_wants(void) {
    unsigned *got;
    int i, s;
    if (g_want_n > g_want_got_cap) {
        unsigned *n = realloc(g_want_got, (size_t)g_want_n * sizeof(unsigned));
        if (n) {
            g_want_got = n;
            g_want_got_cap = g_want_n;
        }
    }
    got = g_want_got;
    if (g_want_n > g_want_got_cap) {
        /* without memory for the answers: the maps are not bound (their materials draw without them) */
        for (i = 0; i < g_mat_count; i++) {
            for (s = 0; s < RS_COUNT; s++) {
                int k;
                if ((g_mats[i].tex[s] & 0xFF000000u) == SPIN_HOLD) g_mats[i].tex[s] = 0;
                for (k = 0; k < STAGE_IMAGES; k++)
                    if ((g_mats[i].img[s][k] & 0xFF000000u) == SPIN_HOLD) g_mats[i].img[s][k] = 0;
            }
        }
        g_want_n = 0;
        return;
    }
    for (i = 0; i < g_want_n; i++) {
        got[i] = g_want[i].cube >= 2   ? upload_cube_2d(g_want[i].st.texture, g_want[i].cube == 3)
                 : g_want[i].cube ? upload_cube(g_want[i].st.texture)
                                  : upload_stage(&g_want[i].st, g_want[i].file);
    }
    for (i = 0; i < g_mat_count; i++) {
        for (s = 0; s < RS_COUNT; s++) {
            unsigned t = g_mats[i].tex[s];
            int k;
            if ((t & 0xFF000000u) == SPIN_HOLD) g_mats[i].tex[s] = t - SPIN_HOLD < (unsigned)g_want_n ? got[t - SPIN_HOLD] : 0;
            for (k = 0; k < STAGE_IMAGES; k++) {
                t = g_mats[i].img[s][k];
                if ((t & 0xFF000000u) == SPIN_HOLD) g_mats[i].img[s][k] = t - SPIN_HOLD < (unsigned)g_want_n ? got[t - SPIN_HOLD] : 0;
            }
        }
    }
    g_want_n = 0;
}

/* 1 when the model or the registry already holds the texture of that key (no reference taken). */
int want_known(int i) {
    return known_tex(g_want[i].key);
}

static int known_tex(const char *key) {
    int t, known = 0;
    for (t = 0; t < g_texture_count; t++) {
        if (str_eq(g_tex_name[t], key)) return 1;
    }
    if (!shared_key(key)) return 0;
    load_lock(LOCK_TEX_REGISTRY);
    for (t = 0; t < g_reg_count && !known; t++) known = str_eq(g_reg[t].key, key);
    load_unlock(LOCK_TEX_REGISTRY);
    return known;
}

/* What a texture file of the GEN's window will take at 0..3 levels more than the load's skip, added to kib (bytes
   here); 0 when the window has no such file. */
static int add_estimate(const char *file, int stage, int mips, int keep, uint64_t sum[4]) {
    uint8_t head[128];
    size_t got = 0, full = 0;
    int k;
    if (!mas_search_peek(&g_search, file, head, sizeof(head), &got, &full)) return 0;
    for (k = 0; k < 4; k++)
        sum[k] += glview_tex_estimate(file, head, got, full, stage, mips, keep ? 0 : g_tex_skip + k, keep ? 0 : texcache_cap());
    return 1;
}

/* The same for a loose file (a livery in the car's folder). */
static int add_estimate_path(const char *path, const char *name, int mips, int keep, uint64_t sum[4]) {
    uint8_t head[128];
    PlatStat st;
    int fd = plat_open(path, PLAT_O_READ);
    int n, k;
    if (fd < 0) return 0;
    n = plat_read(fd, head, sizeof(head));
    plat_close(fd);
    if (n < 0 || plat_stat(path, &st) < 0) return 0;
    for (k = 0; k < 4; k++)
        sum[k] += glview_tex_estimate(name, head, (size_t)n, (size_t)st.size, 0, mips, keep ? 0 : g_tex_skip + k, keep ? 0 : texcache_cap());
    return 1;
}

/* GPU memory budget (port): every texture the model still has to load (the listed stage maps, the player's livery
   maps, the base maps of its parts), sized from the first bytes of its file at the load's own detail skip and at one,
   two and three levels more; glview_budget_level then gives the levels to add for the whole model (0 with room). The
   textures other loaded models already hold are not counted: they are shared (spec_shared 3). */
/* Keys already counted by an estimate over several models (two models of a field that share a map count it once). */
static unsigned g_est_seen[2048];
int g_est_seen_n, g_est_seen_on;

static int est_seen(const char *key) {
    unsigned h = 2166136261u;
    int i;
    if (!g_est_seen_on) return 0;
    for (; *key; key++) {
        h ^= (unsigned char)*key;
        h *= 16777619u;
    }
    for (i = 0; i < g_est_seen_n; i++) {
        if (g_est_seen[i] == h) return 1;
    }
    if (g_est_seen_n < (int)(sizeof(g_est_seen) / sizeof(g_est_seen[0]))) g_est_seen[g_est_seen_n++] = h;
    return 0;
}

int estimate_textures(int first, uint64_t sum[4]) {
    unsigned char slot_seen[GENERIC_SLOTS];
    int i, p, q, k, n = 0;
    memset(slot_seen, 0, sizeof(slot_seen));
    for (i = 0; i < g_want_n; i++) {
        const GmtStage *st = &g_want[i].st;
        char key[72], base[64], ext[16], files[2][224];
        int t, m;
        if (est_seen(g_want[i].key)) continue;
        if (g_want[i].cube) {
            for (k = 0; k < 4; k++) sum[k] += 128u * 1024u;
            n++;
            continue;
        }
        stage_key(st->texture, 0, key, sizeof(key), base, sizeof(base), ext, sizeof(ext));
        m = texture_files(base, ext, files);
        for (t = 0; t < m; t++) {
            int mips = settings_value("MIP Mapping", 1.0f) > 0.0f && (st->flags & GMT_STAGE_MIPS) && st->mip_levels != 1;
            if (add_estimate(files[t], 1, mips ? 1 : 0, (st->flags & GMT_STAGE_NO_REDUCE) != 0, sum)) {
                n++;
                break;
            }
        }
    }
    for (p = first; p < g_part_count; p++) {
        int s = g_pend_slot[p] - 1;
        LiveryFile lf[3];
        int c, found = 0;
        if (s < 0 || s >= GENERIC_SLOTS || slot_seen[s]) continue;
        slot_seen[s] = 1;
        c = livery_files(&g_player_set, s, lf);
        for (i = 0; i < c && !found; i++) {
            char key[72], files[2][224];
            int t, m;
            livery_key(&lf[i], key, sizeof(key));
            if (known_tex(key)) break;
            if (!lf[i].stem[0] || !lf[i].dir || !lf[i].dir[0]) continue;
            m = texture_files(lf[i].stem, lf[i].ext, files);
            for (t = 0; t < m && !found; t++) {
                char path[PATH_CAP];
                const TexUse *use = &g_m->generic_use[s];
                if (resolve_from(lf[i].dir, files[t], path, sizeof(path)) &&
                    add_estimate_path(path, files[t], stage_mips(use) ? 3 : 0, (use->flags & GMT_STAGE_NO_REDUCE) != 0, sum)) {
                    found = 1;
                    n++;
                }
            }
        }
    }
    for (p = first; p < g_part_count; p++) {
        char key[72], base[64], ext[16] = "";
        char *dot;
        int pass, found = 0, dup = 0;
        if (!g_pend[p].name[0]) continue;
        for (q = first; q < p && !dup; q++) dup = g_pend[q].frame == g_pend[p].frame && strcasecmp(g_pend[q].name, g_pend[p].name) == 0;
        if (dup) continue;
        str_copy(base, sizeof(base), g_pend[p].name);
        dot = strrchr(base, '.');
        if (dot) {
            str_copy(ext, sizeof(ext), dot);
            *dot = 0;
        }
        snprintf(key, sizeof(key), "m:%s#%d", base, g_pend[p].frame);
        str_tolower(key);
        if (known_tex(key) || est_seen(key)) continue;
        for (pass = g_pend[p].frame >= 0 ? 0 : 1; pass < 2 && !found; pass++) {
            char stem[80], files[2][224];
            int t, m;
            if (pass == 0) snprintf(stem, sizeof(stem), "%s%02d", base, g_pend[p].frame);
            else str_copy(stem, sizeof(stem), base);
            m = texture_files(stem, ext, files);
            for (t = 0; t < m && !found; t++) {
                const TexUse *use = &g_pend[p].use;
                if (add_estimate(files[t], 0, stage_mips(use) ? 3 : 0, (use->flags & GMT_STAGE_NO_REDUCE) != 0, sum)) {
                    found = 1;
                    n++;
                }
            }
        }
    }
    return n;
}

int plan_textures(int first, const char *what) {
    uint64_t sum[4] = {0, 0, 0, 0};
    unsigned kib[4];
    char label[96];
    int k, n = estimate_textures(first, sum);
    for (k = 0; k < 4; k++) kib[k] = (unsigned)((sum[k] + 1023u) / 1024u);
    if (!n) return 0;
    snprintf(label, sizeof(label), "%.40s, %d maps, the game skips %d", what ? what : "", n, g_tex_skip);
    return glview_budget_level(g_cat_tex, label, kib, 1);
}
int g_defer_on;
