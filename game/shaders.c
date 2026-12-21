/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The game's materials as drawn (shaders.h): each material's shaders resolved to a program the renderer builds, its
   stages bound and its parameters given. */
#include "shaders.h"

#include "common.h"
#include "display.h"
#include "fsutil.h"
#include "glview.h"
#include "hlsl.h"
#include "loadlock.h"
#include "mas.h"
#include "omni.h"
#include "plat.h"
#include "port.h"
#include "rfm.h"
#include "sky.h"
#include "splash.h"
#include "track_motion.h"


#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- log ---- */

/* Appends to the game log (main.c truncates it at start; each line is opened, written and closed). */
/* The programs' own log, shaders.txt in the port's folder (ux0:data/rfvita on the Vita), emptied at the first line of a
   run: one line per program made, compile errors, mod shaders. (Writing into main.c's log.txt from here overwrote its
   start in Vita3K.) */
void shaders_log(const char *text) {
    static int opened;
    char path[PATH_CAP];
    int fd;
    snprintf(path, sizeof(path), "%s/shaders.txt", plat_port_dir());
    /* (the models' load thread writes its programs' lines too: one line at a time) */
    load_lock(LOCK_LOG);
    if (!opened) plat_remove(path);
    fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | (opened ? PLAT_O_APPEND : PLAT_O_TRUNC));
    opened = 1;
    if (fd >= 0) {
        plat_write(fd, text, (size_t)strlen(text));
        plat_write(fd, "\n", 1);
        plat_close(fd);
    }
    load_unlock(LOCK_LOG);
}

/* ---- the shaders the GFX files define (spec_shaders 1.4, 1.5) ---- */

/* Every block the GFX files define, in the order the game reads them: the game keeps them in a list without a bound
   (the engine's shader list); a big mod's ShadersDir holds more than the core MAS's 120 (rFactor Shift Street Ultimate
   Renewed: 468 in 18 GFX). Each block is allocated on its own, so that the pointers handed out stay valid when the table
   grows: at the start (shaders_init) and when a track's own GFX files are read (shaders_track_gfx). */
static ShDef **g_defs;
static int g_def_count, g_def_cap;
static int g_level = 3;     /* the level kept: 1 DX7, 2 DX8, 3 DX9 (from Config.ini's ShaderLevel, display.h) */
/* Test word "coreasmod" (autotest.txt): the core blocks drawn by their own shaders through the mods' path (hlsl.c,
   asm.c), to compare the port's families with the game's shaders on the same scene (PORTING "Program
   families"). */
static int g_core_as_mod;
static char g_core_as_mod_word[48];

void shaders_test_core_as_mod(const char *word) {
    g_core_as_mod = word != 0;
    str_copy(g_core_as_mod_word, sizeof(g_core_as_mod_word), word ? word : "");
    str_tolower(g_core_as_mod_word);
}

static int core_as_mod(const char *name) {
    char low[64];
    if (!g_core_as_mod) return 0;
    str_copy(low, sizeof(low), name);
    str_tolower(low);
    return strstr(low, g_core_as_mod_word) != 0;
}
static int g_inited;
static char g_shaders_dir[PATH_CAP];
static char g_game_dir[PATH_CAP]; /* the game's folder (its working folder: a file name is read from it first) */
static MasIndex g_core;     /* coreshaders.mas */
static int g_core_open;

const ShDef *shader_def(const char *name) {
    int i;
    for (i = 0; i < g_def_count; i++) {
        if (strcasecmp(g_defs[i]->name, name) == 0) return g_defs[i];
    }
    return 0;
}

/* A new block at the table's end, zeroed but for its place; 0 without the memory. */
static ShDef *def_add(void) {
    ShDef *d;
    if (g_def_count >= g_def_cap) {
        int cap = g_def_cap ? g_def_cap * 2 : 256;
        ShDef **grown = realloc(g_defs, (size_t)cap * sizeof(*grown));
        if (!grown) return 0;
        g_defs = grown;
        g_def_cap = cap;
    }
    d = calloc(1, sizeof(*d));
    if (!d) return 0;
    d->index = g_def_count;
    g_defs[g_def_count++] = d;
    return d;
}

/* Internal shaders of the exe (spec 1.4): known without a GFX block. */
static int internal_name(const char *name) {
    static const char *const k[] = {"screenT0", "L0NoLighting", "L1UseVertexOnly", "L2UseVertexPixel", "L0BumpT0", "L0DiffuseT0"};
    size_t i;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        if (strcasecmp(k[i], name) == 0) return 1;
    }
    return 0;
}

/* A shader the game creates (spec_shaders_restes 2): an internal one, or a GFX block with a ShaderLevel within the cap
   ShaderLevel gives (1 DX7: blocks of level 0; 2 DX8: 0 and 1; 3: all; a block without ShaderLevel is not created). A
   name the game does not create is unknown to the materials, which then fall to their lower level. */
static int created(const ShDef *d) {
    return d && d->level >= 0 && d->level <= g_level - 1;
}

/* The port's own shader names (its track animations, PORTING "Track animations of the port"), known with their
   choice: L2TerrainT0T1T2T3 (~Terrain Detail Blend), a DX9 name, created as the game creates its DX9 blocks
   (ShaderLevel 3). Unknown otherwise, as to the game: the material falls to its lower level. */
static int port_name(const char *name) {
    return g_level >= 3 && port_on(PORT_TERRAIN_DETAIL_BLEND) && strcasecmp(name, "L2TerrainT0T1T2T3") == 0;
}

static int known(const char *name) {
    return name[0] && (internal_name(name) || port_name(name) || created(shader_def(name)));
}

const ShDef *shader_entry_owner(const char *entry, int pixel) {
    int i;
    if (!entry || !entry[0]) return 0;
    for (i = 0; i < g_def_count; i++) {
        const ShDef *d = g_defs[i];
        if (created(d) && strcmp(pixel ? d->ps_entry : d->vs_entry, entry) == 0 && (pixel ? d->ps_file[0] : d->vs_file[0])) return d;
    }
    return 0;
}

/* "key=value" inside a GFX line, value up to a blank, a comment or the end. */
static int gfx_value(const char *line, const char *key, char *out, size_t cap) {
    size_t n = strlen(key), k = 0;
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, key, n) != 0) return 0;
    p += n;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    while (*p && *p != '\r' && *p != '\n' && !(p[0] == '/' && p[1] == '/') && k + 1 < cap) out[k++] = *p++;
    while (k > 0 && (out[k - 1] == ' ' || out[k - 1] == '\t')) k--;
    out[k] = 0;
    return 1;
}

/* One GFX file: each ShaderName block keeps its downgrade, level and first pass (vertex and pixel files, entry
   points, defines). A later block of the same name is ignored (the core MAS is read first). */
static void gfx_parse(const char *text, int core) {
    char line[320], v[256];
    const char *p = text;
    ShDef *cur = 0;
    int stage = 0; /* 1 inside VertexShader, 2 inside PixelShader */
    int pass = -1;
    while (*p) {
        size_t n = 0;
        while (*p && *p != '\n' && n + 1 < sizeof(line)) line[n++] = *p++;
        while (*p && *p != '\n') p++;
        if (*p) p++;
        line[n] = 0;
        if (gfx_value(line, "ShaderName", v, sizeof(v))) {
            cur = 0;
            stage = 0;
            pass = -1;
            if (!shader_def(v)) {
                cur = def_add();
                if (!cur) continue;
                str_copy(cur->name, sizeof(cur->name), v);
                cur->core = core;
                cur->level = -1;
            }
            continue;
        }
        if (!cur) continue;
        if (gfx_value(line, "ShaderDowngrade", v, sizeof(v))) {
            str_copy(cur->down, sizeof(cur->down), v);
        } else if (gfx_value(line, "ShaderLevel", v, sizeof(v))) {
            const char *d = strpbrk(v, "0123456789");
            cur->level = d ? atoi(d) : -1;
        } else if (gfx_value(line, "Pass", v, sizeof(v))) {
            pass++;
            cur->passes = pass + 1;
        } else if (gfx_value(line, "VertexShader", v, sizeof(v))) {
            stage = 1;
            if (pass <= 0) str_copy(cur->vs_entry, sizeof(cur->vs_entry), v);
        } else if (gfx_value(line, "PixelShader", v, sizeof(v))) {
            stage = 2;
            if (pass <= 0) str_copy(cur->ps_entry, sizeof(cur->ps_entry), v);
        } else if (pass <= 0 && gfx_value(line, "File", v, sizeof(v))) {
            if (stage == 1) str_copy(cur->vs_file, sizeof(cur->vs_file), v);
            else if (stage == 2) str_copy(cur->ps_file, sizeof(cur->ps_file), v);
        } else if (pass <= 0 && gfx_value(line, "Language", v, sizeof(v))) {
            if (stage == 1) {
                cur->vs_hlsl = strncasecmp(v, "HLSL", 4) == 0;
                cur->vs_asm = strncasecmp(v, "ASM", 3) == 0;
            } else if (stage == 2) {
                cur->ps_hlsl = strncasecmp(v, "HLSL", 4) == 0;
                cur->ps_asm = strncasecmp(v, "ASM", 3) == 0;
            }
        } else if (pass <= 0 && stage == 1 && gfx_value(line, "ShaderConstants", v, sizeof(v))) {
            char low[256];
            str_copy(low, sizeof(low), v);
            str_tolower(low);
            cur->vs_omni = strstr(low, "omnilight") != 0;
        } else if (pass <= 0 && stage == 2 && gfx_value(line, "StageState", v, sizeof(v))) {
            /* StageState=(n, Type, Op): the stage's type and operation by the game's numbers. */
            static const char *const k_type[] = {"DIFFUSEMAP", "SPECULARMAP", "OPACITYMAP", "REFLECTIONMAP", "BUMPMAP", "SPECULARPOWERMAP",
                                                 "SPHEREMAP", "CUBEMAP", "NORMALIZER", "COMPUTATIONAL", "MATH"};
            static const int8_t k_type_n[] = {1, 2, 3, 4, 5, 9, 10, 11, 14, 15, 15};
            static const char *const k_op[] = {"REPLACE", "ADD", "MULTIPLY", "MODULATE", "SHADER", "LERP", "DIFFUSE", "BLEND", "MULTIPLYADD",
                                               "LERPVERTEXALPHA"};
            static const int8_t k_op_n[] = {1, 2, 3, 3, 4, 5, 6, 7, 9, 11};
            char f[3][32];
            int nf = 0, n;
            const char *q = strchr(v, '(');
            q = q ? q + 1 : v;
            while (*q && nf < 3) {
                size_t k = 0;
                while (*q == ' ' || *q == '\t') q++;
                while (*q && *q != ',' && *q != ')' && *q != '.' && k + 1 < sizeof(f[0])) f[nf][k++] = (char)toupper((unsigned char)*q++);
                while (k > 0 && (f[nf][k - 1] == ' ' || f[nf][k - 1] == '\t')) k--;
                f[nf++][k] = 0;
                if (*q == ',' || *q == '.') q++;
                else break;
            }
            n = nf > 0 ? atoi(f[0]) : -1;
            if (n >= 0 && n < 8) {
                size_t i;
                cur->stype[n] = 0;
                cur->sop[n] = 0;
                for (i = 0; nf > 1 && i < sizeof(k_type) / sizeof(k_type[0]); i++) {
                    if (strcmp(f[1], k_type[i]) == 0) cur->stype[n] = k_type_n[i];
                }
                for (i = 0; nf > 2 && i < sizeof(k_op) / sizeof(k_op[0]); i++) {
                    if (strcmp(f[2], k_op[i]) == 0) cur->sop[n] = k_op_n[i];
                }
                if (n + 1 > cur->nst) cur->nst = n + 1;
            }
        } else if (pass <= 0 && stage == 2 && gfx_value(line, "SamplerState", v, sizeof(v))) {
            /* SamplerState=(n, U, V, W): WRAP, CLAMP or MIRROR, without case (another word is the game's -1, left to
               the texture's own addressing here). */
            char f[4][16];
            int nf = 0, n, a, ok = 1;
            unsigned bits = 0;
            const char *q = strchr(v, '(');
            q = q ? q + 1 : v;
            while (*q && nf < 4) {
                size_t k = 0;
                while (*q == ' ' || *q == '\t') q++;
                while (*q && *q != ',' && *q != ')' && k + 1 < sizeof(f[0])) f[nf][k++] = (char)toupper((unsigned char)*q++);
                while (k > 0 && (f[nf][k - 1] == ' ' || f[nf][k - 1] == '\t')) k--;
                f[nf++][k] = 0;
                if (*q == ',') q++;
                else break;
            }
            n = nf == 4 ? atoi(f[0]) : -1;
            for (a = 1; a < 4 && n >= 0; a++) {
                unsigned m = strcmp(f[a], "WRAP") == 0 ? GFX_ADDR_WRAP : strcmp(f[a], "CLAMP") == 0 ? GFX_ADDR_CLAMP
                                                                       : strcmp(f[a], "MIRROR") == 0 ? GFX_ADDR_MIRROR : 3u;
                if (m == 3u) ok = 0;
                bits |= (m & 3u) << (2 * (a - 1));
            }
            if (n >= 0 && n < 8) cur->saddr[n] = ok ? (uint8_t)(GFX_ADDR_SET | bits) : 0;
        } else if (pass <= 0 && gfx_value(line, "Define", v, sizeof(v))) {
            /* Define=(NAME, value): the game keeps a stage's list in a table of 32 entries and hands it to the compiler
               as it is; the port keeps the lines, however long (an SRPL block gives 13, 353 bytes). */
            char name[64], value[64];
            const char *a = strchr(v, '('), *c = a ? strchr(a, ',') : 0, *e = c ? strchr(c, ')') : 0;
            char **defs = stage == 1 ? &cur->vs_defs : &cur->ps_defs;
            if (a && c && e && c - a - 1 < (int)sizeof(name) && e - c - 1 < (int)sizeof(value)) {
                size_t len = *defs ? strlen(*defs) : 0, add;
                char *grown;
                memcpy(name, a + 1, (size_t)(c - a - 1));
                name[c - a - 1] = 0;
                memcpy(value, c + 1, (size_t)(e - c - 1));
                value[e - c - 1] = 0;
                add = strlen(name) + strlen(value) + 11;
                grown = realloc(*defs, len + add);
                if (grown) {
                    snprintf(grown + len, add, "#define %s %s\n", str_trim(name), str_trim(value));
                    *defs = grown;
                }
            }
        }
    }
}

/* One GFX file's bytes parsed (gfx_parse), then let go of. */
static void gfx_parse_data(uint8_t *data, size_t size, int core) {
    char *text = xmalloc(size + 1);
    memcpy(text, data, size);
    text[size] = 0;
    gfx_parse(text, core);
    free(text);
    free(data);
}

/* The blocks from `first` on given an empty list of Defines where their stage has no Define line. */
static void defs_complete(int first) {
    int i;
    for (i = first; i < g_def_count; i++) {
        if (!g_defs[i]->vs_defs) g_defs[i]->vs_defs = xstrdup("");
        if (!g_defs[i]->ps_defs) g_defs[i]->ps_defs = xstrdup("");
    }
}

/* A file the shaders read (a GFX, a block's File=), found as the game's file opener finds it (spec_shaders_restes 2,
   point 11): the name as written, sub-folders and either separator included (an SRPL block's
   "SRPL_ShaderPack/L25/SRPL_L25_TERRAIN01.VSH"), below the game's folder, then below the search path the shader load
   adds (ShadersDir), then in the MAS file open then (coreshaders.mas while its GFX are read). */
int shaders_read_file(const char *name, uint8_t **out, size_t *size) {
    char path[PATH_CAP];
    if (!name || !name[0]) return 0;
    if (g_game_dir[0] && resolve_from(g_game_dir, name, path, sizeof(path)) && read_file(path, out, size)) return 1;
    if (g_shaders_dir[0] && resolve_from(g_shaders_dir, name, path, sizeof(path)) && read_file(path, out, size)) return 1;
    return g_core_open && mas_index_extract(&g_core, name, out, size);
}

static void prog_reset(void);
static void mod_programs(int first);

int shaders_ready(void) {
    return g_inited;
}

void shaders_init(const char *root) {
    char rel[128], path[PATH_CAP];
    char *names = 0;
    int i, n;
    /* The game reads its shaders once, from its own folder, when its rendering starts: a load that does not know the
       game's folder yet (a car not found) leaves them to the next one. */
    if (g_inited || !root || !root[0]) return;
    g_inited = 1;
    str_copy(g_game_dir, sizeof(g_game_dir), root);
    /* ShaderLevel of Config.ini as the display read it once at start (display.h; the PC's rfpc.ini may read it over; rF
       Config.exe writes 1..3, the player's install has 3). The game turns 1, 2 and 3 into caps on what the card can do
       (DX7 only; up to vs 1.1 / ps 1.x; up to vs 2.0 / ps 2.0), and 0 or any other value into none: the card's own
       level, which is DX9 on every card the port draws with. spec_pc_video 9.12. */
    g_level = display_keys()->shader_level;
    if (g_level < 1 || g_level > 3) g_level = 3;
    rfm_config_value(root, "ShadersDir", "GameData\\Shared\\", rel, sizeof(rel));
    n = (int)strlen(rel);
    while (n > 0 && (rel[n - 1] == '\\' || rel[n - 1] == '/')) rel[--n] = 0;
    if (!resolve_from(root, rel, g_shaders_dir, sizeof(g_shaders_dir))) g_shaders_dir[0] = 0;
    /* Every *.GFX of the folder first (a mod's shaders), in the order the folder lists them, then the core MAS's
       (spec_shaders_restes 2, point 1): the first block of a name wins, so that a mod may take a core shader's
       name. */
    n = g_shaders_dir[0] ? dir_list(g_shaders_dir, &names) : -1;
    if (n > 0) {
        const char *e = names;
        for (i = 0; i < n; i++, e += strlen(e) + 1) {
            uint8_t *data = 0;
            size_t size = 0;
            if (!str_ends_ci(e, ".gfx")) continue;
            /* The file the folder lists, opened by its name as every shader file. */
            if (shaders_read_file(e, &data, &size)) gfx_parse_data(data, size, 0);
        }
    }
    if (g_shaders_dir[0] && find_ci(g_shaders_dir, "coreshaders.mas", path, sizeof(path)) && mas_index_open(&g_core, path)) {
        g_core_open = 1;
        for (i = 0; i < g_core.count; i++) {
            uint8_t *data = 0;
            size_t size = 0;
            if (!str_ends_ci(g_core.entries[i].name, ".gfx")) continue;
            /* A member's name, opened as every shader file: a loose file of that name below the game's folder or
               ShadersDir comes first. */
            if (shaders_read_file(g_core.entries[i].name, &data, &size)) gfx_parse_data(data, size, 1);
        }
    }
    free(names);
    defs_complete(0);
    prog_reset();
    mod_programs(0);
    /* coreshaders.mas stays indexed; its file is opened again by a later read. */
    if (g_core_open) mas_index_close(&g_core);
    {
        char line[160];
        int mods = 0;
        for (i = 0; i < g_def_count; i++) mods += !g_defs[i]->core;
        snprintf(line, sizeof(line), "shaders: ShaderLevel %d, %d shaders (%d from mod GFX), dir %s", g_level, g_def_count, mods,
                 g_shaders_dir[0] ? g_shaders_dir : "(none)");
        shaders_log(line);
        /* What the backend says it can bind: the fourth map of a program crashed vitaGL on the console and in Vita3K
           (see the cap in key_map_cap). */
        gfx_prog_limits(line, sizeof(line));
        shaders_log(line);
    }
}

/* The GFX files beside a track's SCN (port choice ~Track Folder Shaders, port.h): their blocks read after ShadersDir's
   and the core's, a name already known keeping its block (the first block of a name wins, as above), and their mod
   shaders compiled now, at the track's load; they stay until the series' shaders are let go of
   (shaders_series_reset). Without such a file nothing changes. */
void shaders_track_gfx(const char *scn_dir) {
    char *names = 0, path[PATH_CAP];
    int i, n, first = g_def_count;
    const char *e;
    if (!g_inited || !scn_dir || !scn_dir[0] || !port_on(PORT_TRACK_FOLDER_SHADERS)) return;
    n = dir_list(scn_dir, &names);
    for (i = 0, e = names; i < n; i++, e += strlen(e) + 1) {
        uint8_t *data = 0;
        size_t size = 0;
        int before = g_def_count;
        char line[PATH_CAP + 96];
        if (!str_ends_ci(e, ".gfx") || !resolve_from(scn_dir, e, path, sizeof(path)) || !read_file(path, &data, &size))
            continue;
        gfx_parse_data(data, size, 0);
        snprintf(line, sizeof(line), "shaders: %s beside the track's scene: %d shaders added", e, g_def_count - before);
        shaders_log(line);
    }
    free(names);
    if (g_def_count == first) return;
    defs_complete(first);
    mod_programs(first);
}

/* ---- the level a material is drawn with (spec 1.3) ---- */

/* The shader name of a level, "" when the level gives none (UseVertex..., unknown). */
static const char *level_name(const GmtMaterial *m, int level) {
    const char *name = m->levels[level].shader;
    if (level == 2 && strcasecmp(name, "L2UseVertexPixel") == 0) return "";
    if (level == 1 && strcasecmp(name, "L1UseVertexOnly") == 0) return "";
    return known(name) ? name : "";
}

int shader_level_pick(const GmtMaterial *m) {
    int level;
    for (level = g_level - 1; level >= 1; level--) {
        if (level_name(m, level)[0]) return level;
    }
    return 0;
}

/* The shader name drawn at a level: the level's own, or the exe's fallback at level 0. */
static const char *drawn_name(const GmtMaterial *m, int level) {
    const char *name = level_name(m, level);
    if (name[0]) return name;
    return (m->flags & 0x8u) ? "L0BumpT0" : "L0DiffuseT0";
}

/* ---- the families of the game's programs (spec_shaders_restes 4) ----
   The game picks a block's formula by its shader files and the block's defines, not by its name (five core names say
   another combination than their defines give: L2DiffuseT0xT1xT2T3 and L2DiffuseT0T1T2xT3 have each other's). Each core
   file is described here from the behaviour it has (spec_shaders_restes 4.1 to 4.6); a block whose files the port does
   not know (a name with no block, an internal one) is read from its name. A mod's block is not described: its own
   shaders are compiled (hlsl.c, asm.c). */

typedef GfxProgFeat ShFeat;

static int has(const char *s, const char *w) {
    return strstr(s, w) != 0;
}

/* NAME's value in the block's "#define NAME value" lines; dflt without the line (the preprocessor reads an undefined
   name as 0 in an #if); -1 when its value is not a number. */
static int def_int(const char *defs, const char *name, int dflt) {
    size_t n = strlen(name);
    const char *p = defs;
    while ((p = strstr(p, "#define ")) != 0) {
        p += 8;
        if (strncmp(p, name, n) == 0 && (p[n] == ' ' || p[n] == '\t')) {
            const char *v = p + n;
            while (*v == ' ' || *v == '\t') v++;
            return isdigit((unsigned char)*v) || *v == '-' ? atoi(v) : -1;
        }
    }
    return dflt;
}

static int def_has(const char *defs, const char *name) {
    return def_int(defs, name, -9999) != -9999;
}

/* A file's base name, lower case, without its extension or folder. */
static void file_key(const char *file, char *out, size_t cap) {
    const char *b = file, *q;
    size_t k = 0;
    for (q = file; *q; q++) {
        if (*q == '\\' || *q == '/') b = q + 1;
    }
    while (*b && *b != '.' && k + 1 < cap) out[k++] = (char)tolower((unsigned char)*b++);
    out[k] = 0;
}

static void set_combo(ShFeat *f, const char *c) {
    str_copy(f->combo, sizeof(f->combo), c);
}

/* The DX9 diffuse file's combination (NUMTEX, MULTEX, LERPALPHA, ADDALPHA, MULALPHA), held to 0..1 before the light. */
static const char *combo_diffuse9(int numtex, int multex, int lerpalpha, int addalpha, int mulalpha) {
    static const char *const k3[4] = {"s(0+1+2)", "s(0+1*2)", "s(0*1+2)", "s(0*1*2)"};
    static const char *const k4[8] = {"s(0+1+2+3)", "s(0*1+2+3)", "s(0+1*2+3)", "s(0+1+2*3)", "s(0*1*2+3)", "s(0*1+2*3)", "s(0+1*2*3)",
                                      "s(0*1*2*3)"};
    if (numtex == 2) {
        if (lerpalpha == 1) return "s(v)";
        if (addalpha == 1) return "s(a)";
        if (mulalpha == 1) return "s(u)";
        return multex == 0 ? "s(0+1)" : multex == 1 ? "s(0*1)" : "s(0)";
    }
    if (numtex == 3) return multex >= 0 && multex < 4 ? k3[multex] : "s(0)";
    if (numtex == 4) {
        if (multex == 2 && lerpalpha == 1) return "s(v*2+3)";
        return multex >= 0 && multex < 8 ? k4[multex] : "s(0)";
    }
    return "s(0)";
}

/* The DX9 specular files' combinations: blinnSpec (3 maps: MULTEX 1 = T0 x T1 + T2, 2 = T0 + T1 x T2), blinnSpecMap
   (2 maps with LERPALPHA, up to 4 maps), held to 0..1 except one map, T0 x T1 and the vertex-alpha lerp. */
static const char *combo_spec9(int map, int numtex, int multex, int lerpalpha) {
    static const char *const k3[4] = {"s(0+1+2)", "s(0*1+2)", "s(0+1*2)", "s(0*1*2)"};
    if (numtex >= 4 && map) return multex == 0 ? "s(0+1+2+3)" : multex == 1 ? "s(0*1+2+3)" : "0";
    if (numtex >= 3) return multex >= 0 && multex < 4 ? k3[multex] : "0";
    if (numtex == 2) {
        if (map && lerpalpha == 1) return "v";
        return multex == 0 ? "s(0+1)" : multex == 1 ? "0*1" : "0";
    }
    return "0";
}

/* The DX8 files (PS11_*, assembler; the branch a DX9 card assembles: ps.1.2, not ALTPROFILE): each one's combination
   and form, as their instructions compute them. */
typedef struct Dx8File {
    const char *key, *combo;
    uint8_t form, light, spec, specsat, bump, cube;
} Dx8File;
static const Dx8File k_dx8[] = {
    {"ps11_blinndiffuset0", "0", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1", "s(0+1)", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1", "0*1", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1t2", "s(0+1+2)", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1xt2", "s(0+1)*2", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1t2", "s(0*1+2)", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1xt2", "0*1*2", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1t2t3", "s(0+1+2+3)", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1xt2t3", "s(0+1+2+3)", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1t2t3", "s(0*1+2+3)", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1t2xt3", "s(0+1+2)*3", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0t1xt2xt3", "s(0+1+2)*3", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1t2xt3", "s(0*1+2)*3", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1xt2t3", "0*1*2+3", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0xt1xt2xt3", "0*1*2*3", SH_LIT, 2, 0, 0, 0, 0},
    {"ps11_blinndiffuset0lerpt1", "k", SH_UNLIT, 0, 0, 0, 0, 0},
    {"ps11_noshadet0", "0", SH_UNLIT, 0, 0, 0, 0, 0},
    {"ps11_blinnspect0", "0", SH_SPEC, 2, 1, 0, 0, 0},
    {"ps11_blinnspect0t1", "s(0+1)", SH_SPEC_DA, 2, 1, 0, 0, 0},
    {"ps11_blinnspect0xt1", "0*1", SH_SPEC_DA, 2, 1, 0, 0, 0},
    {"ps11_blinnspecmapt0", "0", SH_SPEC, 2, 2, 0, 0, 0},
    {"ps11_blinncmapt0", "0", SH_8C_LERPK, 2, 0, 0, 0, 1},
    {"ps11_blinncmapt0t1", "s(0+1)", SH_8C_LERPK_R, 2, 0, 0, 0, 1},
    {"ps11_blinncmapt0xt1", "0*1", SH_8C_LERPK_R, 2, 0, 0, 0, 1},
    {"ps11_blinncmapaddalphareflectt0", "0", SH_8C_ADD_BAG, 2, 0, 0, 0, 1},
    {"ps11_blinncmapaddalphareflectt0t1", "0", SH_8C_ADD_T1A, 2, 0, 0, 0, 1},
    {"ps11_blinncmaplerpalphareflectt0", "0", SH_8C_LERP_BAG, 2, 0, 0, 0, 1},
    {"ps11_blinncmapspect0", "0", SH_8CS_LERPK, 2, 1, 0, 0, 1},
    {"ps11_blinncmapspecaddt0", "0", SH_8CS_ADD, 2, 1, 0, 0, 1},
    {"ps11_blinncmapspecmapt0", "0", SH_8CS_MAP, 2, 2, 2, 0, 1},
    {"ps11_blinnbumpt0", "0", SH_LIT, 2, 0, 0, 1, 0},
    {"ps11_blinnbumpt0t1", "s(0+1)", SH_LIT, 2, 0, 0, 1, 0},
    {"ps11_blinnbumpt0xt1", "0*1", SH_LIT, 2, 0, 0, 1, 0},
    {"ps11_blinnbumpspecmapt0", "0", SH_SPEC, 2, 2, 0, 2, 0},
};

/* The defines a core block's pixel shader reads (their value in the block's "#define" lines, 0 without the line). */
typedef struct BlockDefs {
    const char *text;
    int numtex, multex, lerpalpha, add, addalpha, addcolor;
} BlockDefs;

/* DX9's ps20_blinnCmap files (rest: the file's name after "ps20_blinncmap"): the cube families. 0 for a file the port
   does not know. */
static int feat_dx9_cmap(const char *rest, const BlockDefs *b, ShFeat *f) {
    f->cube = 1;
    set_combo(f, b->numtex > 1 && b->multex == 0 ? "s(0+1)" : b->numtex > 1 && b->multex == 1 ? "0*1" : "0");
    if (!*rest) {
        f->form = b->addalpha == 1 ? SH_C_ADD_CA : b->addalpha == 2 ? SH_C_ADD_T1A : b->addcolor == 1 ? SH_C_ADD_T1C :
                  b->addcolor == 2 ? SH_C_ADD_T1G : b->lerpalpha == 1 ? SH_C_LERP_CA : b->add == 1 ? SH_C_ADDK : SH_C_LERPK;
    } else if (strcmp(rest, "spec") == 0) {
        f->spec = 1;
        f->specsat = 1;
        f->form = b->add == 1 ? SH_CS_ADD : b->addalpha == 1 ? SH_CS_ADD_CA : SH_CS_LERPK;
    } else if (strcmp(rest, "specmap") == 0) {
        f->spec = 2;
        f->specsat = 1;
        f->form = b->addalpha == 1 ? SH_CSM_ADD_SG : def_int(b->text, "SWAPALPHA", 0) == 1 ? SH_CSM_SWAP : SH_CS_LERPK;
    } else {
        return 0;
    }
    return 1;
}

/* DX9's ps20_blinnBump files (rest: the file's name after "ps20_blinnbump"): the bump families. 0 for a file the port
   does not know. */
static int feat_dx9_bump(const char *rest, const BlockDefs *b, ShFeat *f) {
    if (!*rest || strcmp(rest, "spec") == 0) {
        /* BumpSpecT0 computes a specular term and does not add it. */
        f->bump = 1;
        f->form = SH_LIT;
        set_combo(f, b->numtex <= 1 ? "0" : b->lerpalpha == 1 && !*rest ? "v" : b->multex == 0 ? "s(0+1)" : b->multex == 1 ? "0*1" : "0");
    } else if (strcmp(rest, "specmap") == 0) {
        f->bump = 2;
        f->spec = 2;
        f->specsat = 0;
        f->form = SH_BS;
        f->lerp2 = def_int(b->text, "LERP", 0) == 1;
        f->matalpha = b->lerpalpha != 1 && def_int(b->text, "MULTALPHA", 0) == 1;
        set_combo(f, b->lerpalpha == 1 ? "v" : f->matalpha ? "m" : "0");
    } else if (strcmp(rest, "cmap") == 0) {
        f->bump = 3;
        f->cube = 1;
        set_combo(f, "0");
        if (b->numtex <= 1) f->form = b->addalpha == 1 ? SH_BC_ADD_CA : SH_BC_LERPK;
        else f->form = b->addalpha == 1 ? SH_BC_ADD_T1A : b->addcolor == 1 ? SH_C_ADD_T1C : b->addcolor == 2 ? SH_C_ADD_T1G : SH_BC_LERPK;
    } else if (strcmp(rest, "cmapspecmap") == 0) {
        f->bump = 3;
        f->cube = 1;
        f->spec = 2;
        f->specsat = 1;
        f->matalpha = def_int(b->text, "MULTALPHA", 0) == 1;
        set_combo(f, f->matalpha ? "m" : "0");
        f->form = b->addalpha == 1 ? SH_BCS_ADD_CA : def_int(b->text, "ADDSPECALPHA", 0) == 1 ? SH_BCS_ADD_SA : f->matalpha ? SH_BCS_ADDK :
                  SH_CS_LERPK;
    } else {
        return 0;
    }
    return 1;
}

/* A DX9 block (HLSL) from its pixel shader file ps (its key): the diffuse, unshaded, specular, cube, bump and two-tone
   families. 0 for a file the port does not know. */
static int feat_dx9(const char *ps, const BlockDefs *b, ShFeat *f) {
    f->light = 2;
    if (strcmp(ps, "ps20_blinndiffuse") == 0) {
        /* The vertex-alpha lerp of four maps is lit (L2DiffuseT0LerpT1xT2T3VertexAlpha, 2 857 RallyWorld
           materials); LERPTEX (the sky's T0 lerp T1) is drawn unlit and unclamped. */
        if (def_has(b->text, "LERPTEX") && b->numtex == 2) {
            f->light = 0;
            f->form = SH_UNLIT;
            set_combo(f, "k");
        } else {
            f->form = SH_LIT;
            set_combo(f, combo_diffuse9(b->numtex, b->multex, b->lerpalpha, b->addalpha, def_int(b->text, "MULALPHA", 0)));
        }
        return 1;
    }
    if (strcmp(ps, "ps20_noshade") == 0) {
        f->light = 0;
        f->form = SH_NOV;
        set_combo(f, "0");
        return 1;
    }
    if (strcmp(ps, "ps20_blinnspec") == 0 || strcmp(ps, "ps20_blinnspecmap") == 0) {
        int map = ps[14] == 'm';
        f->form = SH_SPEC;
        f->spec = map ? 2 : 1;
        f->specsat = map ? 0 : 1;
        set_combo(f, combo_spec9(map, b->numtex, b->multex, b->lerpalpha));
        return 1;
    }
    if (strncmp(ps, "ps20_blinncmap", 14) == 0) return feat_dx9_cmap(ps + 14, b, f);
    if (strncmp(ps, "ps20_blinnbump", 14) == 0) return feat_dx9_bump(ps + 14, b, f);
    if (strcmp(ps, "ps20_twotonepaint") == 0) {
        /* Its nine "Special1" registers are never written by the engine (spec_shaders_restes 4.6): it has no fixed
           image. The port keeps the specular colour form; no installed material takes it. */
        f->form = SH_SPEC;
        f->spec = 1;
        f->specsat = 1;
        set_combo(f, "0");
        return 1;
    }
    return 0;
}

/* A DX8 block (assembler) from its pixel shader file ps (its key): its row of k_dx8. 0 for a file the port does not
   know. */
static int feat_dx8(const char *ps, const BlockDefs *b, ShFeat *f) {
    size_t i;
    for (i = 0; i < sizeof(k_dx8) / sizeof(k_dx8[0]); i++) {
        if (strcmp(ps, k_dx8[i].key) != 0) continue;
        f->form = k_dx8[i].form;
        f->light = k_dx8[i].light;
        f->spec = k_dx8[i].spec;
        f->specsat = k_dx8[i].specsat;
        f->bump = k_dx8[i].bump;
        /* VS11_BLINNCMAP...: the reflection vector per vertex (eye - 2 (N.eye) N), as DX7's. */
        f->cube = f->vcube = k_dx8[i].cube;
        f->dx8 = 1;
        set_combo(f, k_dx8[i].combo);
        /* lrp_sat r0, v0.a, t0, t1: T1 lerp T0 by the vertex alpha, as DX9's LERPALPHA. */
        if (strcmp(ps, "ps11_blinndiffuset0t1") == 0 && b->lerpalpha == 1) set_combo(f, "s(v)");
        if (strcmp(ps, "ps11_blinncmapt0") == 0 && b->add == 1) f->form = SH_8C_ADDK;
        return 1;
    }
    return 0;
}

/* DX7: the vertex shader vs (its file's key) lights per vertex (gouraud), or not (noShade), or without direction
   (nonDirectional); Direct3D's fixed stages (the block's pixel entry) combine the maps (each stage's result held to
   0..1). 0 for a vertex shader the port does not know. */
static int feat_dx7(const ShDef *d, const char *vs, ShFeat *f) {
    char fx[32];
    if (strncmp(vs, "vs11_gouraud", 12) == 0) {
        f->light = 1;
    } else if (strcmp(vs, "vs11_nondirectional") == 0) {
        f->light = 1;
        f->ambonly = 1;
    } else if (strcmp(vs, "vs11_noshade") != 0) {
        return 0;
    }
    str_copy(fx, sizeof(fx), d->ps_entry);
    str_tolower(fx);
    f->form = SH_UNLIT;
    set_combo(f, "0");
    if (strcmp(fx, "fixedma") == 0) set_combo(f, "s(0+1)");
    else if (strcmp(fx, "fixedmm") == 0) set_combo(f, "0*1");
    else if (strcmp(fx, "fixedlerp") == 0) set_combo(f, "k");
    else if (strcmp(fx, "fixedlerpvertexalpha") == 0) set_combo(f, "w");
    else if (strcmp(fx, "fixedcubelerp") == 0 || strcmp(fx, "fixedcubema") == 0) {
        f->cube = 1;
        f->vcube = 1;
        f->form = fx[9] == 'l' ? SH_8C_LERPK : SH_8C_ADDK;
    } else if (strcmp(fx, "fixedspecma") == 0) {
        f->spec = 2;
    }
    /* The specular per vertex (gouraudSpec...): added by Direct3D only with the state bit 0x400 (key_family);
       FixedSpecMA weighs it by the specular map in its own stage. */
    if (strncmp(vs, "vs11_gouraudspec", 16) == 0 || strncmp(vs, "vs11_gouraudcmapspec", 20) == 0) f->vspec = 1;
    return 1;
}

/* A core block's family from its files and defines; 0 when the port does not know its files. */
static int feat_from_block(const ShDef *d, ShFeat *f) {
    char ps[64], vs[64];
    BlockDefs b;
    memset(f, 0, sizeof(*f));
    file_key(d->ps_file, ps, sizeof(ps));
    file_key(d->vs_file, vs, sizeof(vs));
    b.text = d->ps_defs;
    b.numtex = def_int(b.text, "NUMTEX", 0);
    b.multex = def_int(b.text, "MULTEX", 0);
    b.lerpalpha = def_int(b.text, "LERPALPHA", 0);
    b.add = def_int(b.text, "ADD", 0);
    b.addalpha = def_int(b.text, "ADDALPHA", 0);
    b.addcolor = def_int(b.text, "ADDCOLOR", 0);
    if (d->level == 2 && d->ps_hlsl) return feat_dx9(ps, &b, f);
    if (d->level == 1 && d->ps_asm) return feat_dx8(ps, &b, f);
    if (d->level == 0 && !d->ps_file[0] && strncasecmp(d->ps_entry, "Fixed", 5) == 0) return feat_dx7(d, vs, f);
    return 0;
}

/* The "T0", "xT1", "T2"... of a name from p on, as a combination. */
static void combo_of_name(const char *p, char *out, size_t cap) {
    size_t n = 0;
    int t = 1;
    if (cap < 2) return;
    out[n++] = '0';
    if (p) {
        p += 2; /* "t0" */
        while (*p && t < 4 && n + 3 < cap) {
            if (p[0] == 'x' && p[1] == 't' && isdigit((unsigned char)p[2])) {
                out[n++] = '*';
                out[n++] = (char)('0' + t++);
                p += 3;
            } else if (p[0] == 't' && isdigit((unsigned char)p[1])) {
                out[n++] = '+';
                out[n++] = (char)('0' + t++);
                p += 2;
            } else {
                break;
            }
        }
    }
    out[n] = 0;
}

/* A name the port has no block for (an internal name; a name whose block's files it does not know): from the name. */
static void feat_from_name(const char *shader, int level, ShFeat *f) {
    char s[64], c[16];
    const char *body;
    memset(f, 0, sizeof(*f));
    str_copy(s, sizeof(s), shader);
    str_tolower(s);
    body = (s[0] == 'l' && isdigit((unsigned char)s[1])) ? s + 2 : s;
    f->light = level == 0 ? 1 : 2;
    f->dx8 = level == 1;
    f->form = level == 0 ? SH_UNLIT : SH_LIT;
    set_combo(f, "0");
    if (has(body, "nolighting")) {
        f->light = 0;
        f->dx8 = 0;
        f->form = SH_UNLIT;
        /* L0NoLighting: the engine's own fixed-function shader (spec_shaders_restes 3, point 5): Direct3D's fog. */
        if (level == 0 && strcmp(body, "nolighting") == 0) f->fogz = 1;
        return;
    }
    if (has(body, "nondirectional")) {
        f->light = 1;
        f->ambonly = 1;
        f->dx8 = 0;
        return;
    }
    if (strncmp(body, "diffusetexmod", 13) == 0) {
        f->light = 0;
        f->dx8 = 0;
        f->form = has(body, "lerpt1") ? SH_UNLIT : SH_NOV;
        set_combo(f, has(body, "lerpt1") ? "k" : "0");
        return;
    }
    if (has(body, "lerpt1") && !has(body, "vertexalpha") && !has(body, "bump")) {
        f->light = 0;
        f->dx8 = 0;
        f->form = SH_UNLIT;
        set_combo(f, "k");
        return;
    }
    if (has(body, "bump") && level > 0) f->bump = has(body, "cmap") ? 3 : has(body, "specmap") && level == 2 ? 2 : 1;
    if (has(body, "specmap") || has(body, "specularmap") || has(body, "specialroad")) f->spec = 2;
    else if (has(body, "spec") && !has(body, "bumpspect0")) f->spec = 1;
    f->specsat = f->spec == 1 || (f->spec == 2 && f->bump == 3);
    if (f->spec) f->form = level == 0 ? SH_UNLIT : f->bump == 2 ? SH_BS : SH_SPEC;
    if (level == 0 && f->spec == 1) {
        f->vspec = 1;
        f->spec = 0;
    }
    if (has(body, "lerpt1vertexalpha")) {
        set_combo(f, level == 0 ? "w" : "v");
    } else if (port_name(shader)) {
        set_combo(f, "x");
    } else {
        combo_of_name(strstr(body, "t0"), c, sizeof(c));
        set_combo(f, c);
    }
    {
        /* "Cmap" is the cube family, but "SpecMap" spells "spe-cmap": look for it with the specular-map words hidden. */
        char t[64], *x;
        str_copy(t, sizeof(t), body);
        while ((x = strstr(t, "specmap")) != 0) x[3] = '_';
        if (has(t, "cmap") || has(t, "emap")) {
            f->cube = 1;
            if (level == 0) {
                f->vcube = 1;
                f->form = has(body, "cmapadd") ? SH_8C_ADDK : SH_8C_LERPK;
            } else {
                f->form = f->spec ? SH_CS_LERPK : f->bump == 3 ? SH_BC_LERPK : SH_C_LERPK;
                if (has(body, "addalphareflect")) f->form = f->bump == 3 ? SH_BC_ADD_CA : SH_C_ADD_CA;
                else if (has(body, "lerpalphareflect")) f->form = SH_C_LERP_CA;
                else if (has(body, "cmapadd")) f->form = SH_C_ADDK;
            }
        }
    }
}

/* The features of the shader a material is drawn with: its core block's family, else its name's. */
static void features_of(const char *shader, int level, ShFeat *f) {
    const ShDef *d = shader_def(shader);
    if (d && d->core && feat_from_block(d, f)) return;
    feat_from_name(shader, level, f);
}

/* The omni lights of a family (spec_eclairage 4, the files of coreshaders.mas read for their behaviour): 0 when its
   shader has none (unlit, the projections), else the form of its omni term. DX9 (level 2): per pixel, O = sum of
   sqrt(N.l) x colour x (1 - d / range), halved in the specular families' vertex shaders, into the light and the
   specular; BumpSpecMap adds diffuse and specular "smoothly" once its list has a light. DX8 (level 1, the second pass):
   the same term (halved in blinnSpec, blinnSpecMap, blinnCmapSpec), into the light; the four-map diffuse ones and
   BumpSpecMapT0 add the vertex colour in its place. DX7 (level 0, the second pass): N.l without root, added to the lit
   vertex colour, the vertex's own alpha, no specular. Returns 1 when the family takes a program with omni lights;
   *always: it replaces the material's program whenever the scene has a light on (the DX7 / DX8 second pass, spec 4.4). */
static int omni_features(const char *shader, int level, GfxProgFeat *f, int *always) {
    char s[64];
    const char *body;
    *always = 0;
    if (!f->light || f->proj || f->ambonly) return 0;
    str_copy(s, sizeof(s), shader);
    str_tolower(s);
    body = (s[0] == 'l' && isdigit((unsigned char)s[1])) ? s + 2 : s;
    if (level == 0) {
        /* The gouraud shaders' second pass. */
        if (f->light != 1) return 0;
        f->omni = 3;
        *always = 1;
        return 1;
    }
    if (f->light != 2) return 0;
    f->omni = 1;
    f->omni_sqrt = 1;
    if (level == 1) {
        *always = 1;
        f->omni_half = f->spec && !f->bump && !has(body, "specialroad");
        f->omni_spec = f->spec ? 1 : 0;
        f->omni_vcol = (strchr(f->combo, '3') && has(body, "diffuse")) || strcmp(body, "bumpspecmapt0") == 0;
        return 1;
    }
    /* DX9. TwoTonePaint's pixel shader does not read O (no material installed takes it). DiffuseT0lerpT1VertexAlpha runs
       the loop without asking the engine for the registers (its constants lack OmniLight): it reads what the draw before
       left (spec 3.5), which only the game's own order of draws gives; the port gives it none. */
    if (has(body, "twotonepaint") || has(body, "diffuset0lerpt1vertexalpha")) return 0;
    f->omni_half = f->spec != 0;
    f->omni_smooth = f->form == SH_BS;
    return 1;
}

/* ---- what a program computes, written once for both machines (spec_shaders_restes 4) ----
   The vertex body works in eye space: the game's vertex shaders work in world space, and a rotation keeps their dot
   products, lengths and reflections (the reflection's direction goes back to the world by the rows fW0..fW2). */

void shader_prog_needs(const GfxProgDesc *k, GfxProgNeeds *n) {
    const GfxProgFeat *f = &k->f;
    int lit = f->light == 2;
    memset(n, 0, sizeof(*n));
    if (f->proj || f->shadow || f->sky) return;
    /* vE: the eye -> point vector (DX9 cube and specular; not the tangent-frame bump, which takes vEt). */
    n->e = (f->cube && !f->vcube) || (lit && f->spec && !f->dx8 && f->bump != 2 && f->bump != 1);
    n->tframe = f->bump == 3;
    n->tlight = f->bump == 1 || f->bump == 2;
    n->et = (f->bump == 2 && f->spec && lit && !f->dx8) || (f->dx8 && f->spec && (f->bump == 1 || f->bump == 2));
    n->vh = f->dx8 && f->spec && !f->bump;
    n->vs = f->light == 1 && f->vspec;
    n->vr = f->vcube;
    n->famb = lit || f->matalpha;
    n->fdif = lit;
    n->fsun = lit;
    n->fspc = f->spec && lit;
    n->fkk = f->form == SH_C_LERPK || f->form == SH_C_ADDK || f->form == SH_CS_LERPK || f->form == SH_BC_LERPK || f->form == SH_BCS_ADDK ||
             f->form == SH_8C_LERPK || f->form == SH_8C_LERPK_R || f->form == SH_8CS_LERPK || f->form == SH_8CS_MAP || strchr(f->combo, 'k') != 0;
    n->fkz = f->lerp2;
    n->fw = f->cube;
    n->vsun = f->light == 1 || n->tlight || n->vs || n->vh || n->et;
    n->vamb = f->light == 1;
    n->vdif = f->light == 1;
    n->vspc = n->vs;
}

const char *shader_slot5_name(const GfxProgNeeds *n) {
    return n->tframe ? "vT" : n->tlight ? "vL" : n->vh ? "vH" : n->vs ? "vS" : 0;
}

const char *shader_slot6_name(const GfxProgNeeds *n) {
    return n->tframe ? "vBn" : n->et ? "vEt" : n->vr ? "vR" : 0;
}

void shader_uv_slots(const GfxProgDesc *k, int slot[RS_COUNT], int *count) {
    int s, n = 0;
    for (s = 0; s < RS_COUNT; s++) {
        slot[s] = -1;
        if (s != RS_CUBE && k->uv[s] >= 0) slot[s] = n++;
    }
    *count = n;
}

const char *shader_uv_pair(int slot) {
    static const char *const pairs[6] = {"vA.xy", "vA.zw", "vB.xy", "vB.zw", "vC.xy", "vC.zw"};
    return slot >= 0 && slot < 6 ? pairs[slot] : "vA.xy";
}

typedef struct Body {
    char *p;
    size_t n, cap;
} Body;

static void body(Body *b, const char *fmt, ...) {
    va_list ap;
    int k;
    if (!b->cap || b->n + 1 >= b->cap) return;
    va_start(ap, fmt);
    k = vsnprintf(b->p + b->n, b->cap - b->n, fmt, ap);
    va_end(ap);
    if (k > 0) b->n += (size_t)k < b->cap - b->n ? (size_t)k : b->cap - b->n - 1;
}

/* The combination string of the diffuse maps as an expression. A map the program does not read (the port's cap of
   maps) counts as nothing: 1 in a product, 0 in a sum. */
static void combo_expr(Body *b, const GfxProgDesc *k, const char *c0) {
    const char *c;
    for (c = c0; *c; c++) {
        if (*c >= '1' && *c <= '3' && k->uv[RS_T0 + (*c - '0')] < 0) {
            int prod = (c > c0 && c[-1] == '*') || c[1] == '*';
            body(b, prod ? "float4(1.0, 1.0, 1.0, 1.0)" : "float4(0.0, 0.0, 0.0, 0.0)");
        } else if (*c >= '0' && *c <= '3') body(b, "t%c", *c);
        else if (*c == 's') body(b, "saturate");
        else if (*c == 'v') body(b, "lerp(t1, t0, vCol.a)");
        else if (*c == 'w') body(b, "lerp(t0, t1, vCol.a)");
        else if (*c == 'k') body(b, "lerp(t0, t1, fKk)");
        else if (*c == 'a') body(b, "(t0 + t1 * vCol.a)");
        else if (*c == 'u') body(b, "(t0 * (t1 * vCol.a))");
        else if (*c == 'm') body(b, "float4(t0.rgb * lerp(t1.rgb, float3(1.0, 1.0, 1.0), fAmb.a), t0.a)");
        /* the port's terrain (L2TerrainT0T1T2T3): the base map's colour times twice the detail its alpha picks, t1 at
           0, t2 at 0.5, t3 at 1, blended between them; opaque */
        else if (*c == 'x')
            body(b, "float4(t0.rgb * lerp(lerp(t1.rgb, t2.rgb, saturate(t0.a * 2.0)), t3.rgb, "
                    "saturate(t0.a * 2.0 - 1.0)) * 2.0, 1.0)");
        else if (*c == '+' || *c == '*') body(b, " %c ", *c);
        else body(b, "%c", *c);
    }
}

static void omni_loop(Body *b, const GfxProgFeat *f) {
    int i;
    /* The object's omni lights (spec_eclairage 4): per light in range (d^2 < R^2) facing the vertex (N.l > 0, N the
       normal turned, not normalized, l the unit vector to the light), f(N.l) x colour x (1 - d / range); f = sqrt (DX9,
       DX8) or N.l (DX7). Eye space: the lights were put in the view's. */
    body(b, " float4 O = float4(0.0, 0.0, 0.0, 0.0);\n");
    for (i = 0; i < GFX_OMNI_MAX; i++) {
        body(b, " {\n  float3 L = vOp%d.xyz - pe.xyz;\n  float d2 = dot(L, L);\n  float c = dot(nr, L * rsqrt(max(d2, 1e-20)));\n"
                "  if (vOn > %d.5 && d2 < vOp%d.w && c > 0.0) O.rgb += %s * vOc%d.rgb * (1.0 - sqrt(d2) * vOc%d.w);\n }\n",
             i, i, i, f->omni_sqrt ? "sqrt(c)" : "c", i, i);
    }
    if (f->omni_half) body(b, " O.rgb = O.rgb * 0.5;\n");
    if (f->omni_smooth) body(b, " O.a = vOn > 0.5 ? 1.0 : 0.0;\n");
}

size_t shader_vertex_body(const GfxProgDesc *k, char *out, size_t cap) {
    const GfxProgFeat *f = &k->f;
    GfxProgNeeds nd;
    Body b;
    b.p = out;
    b.n = 0;
    b.cap = cap;
    if (cap) out[0] = 0;
    shader_prog_needs(k, &nd);
    if (f->omni) omni_loop(&b, f);
    if (f->light == 1) {
        if (f->ambonly) {
            /* DX7 non-directional (the particles): V x sat(Camb + Cdir), no direction (VS11_NONDIRECTIONAL). */
            body(&b, " col = col * saturate(vAmb + float4(vDif, 0.0));\n");
        } else if (f->omni == 3) {
            /* The gouraud shaders' omni pass: the lit colour plus O, held to 0..1, the vertex's own alpha. */
            body(&b, " col = float4(saturate(saturate(vDif * saturate(dot(nr, vSun)) + vAmb.rgb) * col.rgb + O.rgb), col.a);\n");
        } else {
            /* DX7 gouraud: sat(Cdir x sat(N.L) + Camb) x V on four components (alpha sat(Camb.a) x V.a). */
            body(&b, " col = saturate(float4(vDif * saturate(dot(nr, vSun)), 0.0) + vAmb) * col;\n");
        }
    }
    body(&b, " oCol = col;\n");
    if (f->fogz) {
        /* Direct3D's fixed fog: per vertex on the eye depth, the scene's mode (no range fog in the game). */
        body(&b, " float d = abs(pe.z);\n"
                 " float f = vFogM < 0.5 ? 1.0 : (vFogM < 1.5 ? saturate((vFog.y - d) / max(vFog.y - vFog.x, 0.001)) : "
                 "(vFogM < 2.5 ? saturate(exp(-vFog.z * d)) : saturate(exp(-(vFog.z * d) * (vFog.z * d)))));\n");
    } else {
        /* The vertex shaders' fog: linear on the radial distance (spec_shaders 13.4), held to 0..1. */
        body(&b, " float d = length(pe.xyz);\n"
                 " float f = vFog.w < 0.5 ? 1.0 : saturate((vFog.y - d) / max(vFog.y - vFog.x, 0.001));\n");
    }
    body(&b, " oN = float4(nr, f);\n");
    if (nd.e) body(&b, " oE = pe.xyz;\n");
    if (nd.tframe) body(&b, " o5 = tg;\n o6 = bn;\n");
    if (nd.tlight) body(&b, " o5 = float3(dot(vSun, tg), dot(vSun, bn), dot(vSun, nr));\n");
    if (nd.vh) body(&b, " o5 = normalize(vSun - normalize(pe.xyz));\n");
    if (nd.vs) {
        /* DX7 specular per vertex (VS11_GOURAUDSPEC): none in the omni pass. */
        if (f->omni == 3) body(&b, " o5 = float3(0.0, 0.0, 0.0);\n");
        else body(&b, " o5 = pow(saturate(dot(normalize(vSun - normalize(pe.xyz)), nr)), vSpc.w) * vSpc.xyz;\n");
    }
    if (nd.et) {
        if (f->dx8) body(&b, " float3 hv = normalize(vSun - normalize(pe.xyz));\n o6 = float3(dot(hv, tg), dot(hv, bn), dot(hv, nr));\n");
        else body(&b, " o6 = float3(dot(pe.xyz, tg), dot(pe.xyz, bn), dot(pe.xyz, nr));\n");
    }
    if (nd.vr) body(&b, " o6 = pe.xyz - 2.0 * dot(nr, pe.xyz) * nr;\n");
    if (f->omni == 1) body(&b, " oO = saturate(O);\n");
    return b.n;
}

size_t shader_vertex_shade_body(const GfxProgDesc *k, char *out, size_t cap) {
    const GfxProgFeat *f = &k->f;
    Body b;
    b.p = out;
    b.n = 0;
    b.cap = cap;
    if (cap) out[0] = 0;
    if (f->light != 1 || f->ambonly) return 0;
    /* The colour shader_vertex_body lights, without the sun's term: its ambient (and its omni lights) only. */
    if (f->omni == 3) body(&b, " oColS = float4(saturate(saturate(vAmb.rgb) * colIn.rgb + O.rgb), colIn.a);\n");
    else body(&b, " oColS = saturate(vAmb) * colIn;\n");
    return b.n;
}

size_t shader_skin_body(char *out, size_t cap) {
    static const char k_c[4] = {'x', 'y', 'z', 'w'};
    Body b;
    int i;
    b.p = out;
    b.n = 0;
    b.cap = cap;
    if (cap) out[0] = 0;
    /* Four joints always (a weight of 0 reads joint 0 for nothing): no branch per vertex. */
    body(&b, " float4 skP = float4(aPos, 1.0);\n float3 sp = float3(0.0, 0.0, 0.0);\n float3 sn = float3(0.0, 0.0, 0.0);\n"
             " float4 skJ = aJnt * 255.0;\n");
    for (i = 0; i < 4; i++) {
        body(&b, " float4 skA%d = vBone[SKIN_ROW(skJ.%c)];\n float4 skB%d = vBone[SKIN_ROW(skJ.%c) + 1];\n"
                 " float4 skC%d = vBone[SKIN_ROW(skJ.%c) + 2];\n"
                 " sp = sp + float3(dot(skA%d, skP), dot(skB%d, skP), dot(skC%d, skP)) * aWgt.%c;\n"
                 " sn = sn + float3(dot(skA%d.xyz, aNrm), dot(skB%d.xyz, aNrm), dot(skC%d.xyz, aNrm)) * aWgt.%c;\n",
             i, k_c[i], i, k_c[i], i, k_c[i], i, i, i, k_c[i], i, i, i, k_c[i]);
    }
    return b.n;
}

const char *shader_pixel_nl(const GfxProgFeat *f) {
    /* DX8 passes the tangent-frame light through a texture coordinate or a colour: held to 0..1 (texcoord, v1). */
    return f->dx8 && f->bump == 1   ? "dot(saturate(vL), nm)"
           : f->dx8 && f->bump == 2 ? "dot(clamp(vL, -1.0, 1.0), nm)"
           : f->bump == 1           ? "dot(normalize(vL), nm)"
           : f->bump == 2           ? "dot(vL, nm)"
                                    : "dot(fSun, N)";
}

size_t shader_pixel_body(const GfxProgDesc *k, int part, char *out, size_t cap) {
    const GfxProgFeat *f = &k->f;
    Body b;
    int lit = f->light == 2;
    const char *O = f->omni == 1 ? (f->omni_vcol ? "float4(vCol.rgb, 0.0)" : "vO") : 0;
    b.p = out;
    b.n = 0;
    b.cap = cap;
    if (cap) out[0] = 0;
    if (part == 0) {
        if (f->lerp2) {
            /* Two sets (bump-specmap Lerp): set 2 lerp set 1 by c4.z: base, specular and bump maps, the second set read at
               the first's uv pairs. */
            body(&b, " t0 = lerp(t1, t0, fKz);\n t4 = lerp(t2, t4, fKz);\n t5 = lerp(t3, t5, fKz);\n");
        }
        body(&b, " float4 c = ");
        combo_expr(&b, k, f->combo[0] ? f->combo : "0");
        body(&b, ";\n");
        if (f->bump) body(&b, " float3 nm = t5.xyz * 2.0 - 1.0;\n");
        if (f->bump == 3) body(&b, " float3 N = nm.x * vT + nm.y * vBn + nm.z * vN.xyz;\n");
        else if (!f->bump && (lit || (f->cube && !f->vcube))) body(&b, " float3 N = %s;\n", f->dx8 ? "vN.xyz" : "normalize(vN.xyz)");
        if (lit) {
            const char *nl = shader_pixel_nl(f);
            if (f->dx8) {
                body(&b, " float4 D = saturate(float4(saturate(%s) * fDif, 0.0) + fAmb);\n", nl);
                if (O) body(&b, " D.rgb = saturate(D.rgb + %s.rgb);\n", O);
            } else {
                body(&b, " float4 D = saturate(float4(saturate(%s) * fDif, 0.0) + fAmb%s%s);\n", nl, O ? " + " : "", O ? O : "");
            }
            if (f->matalpha) body(&b, " D.a = lerp(t1.a, 1.0, fAmb.a);\n");
        } else {
            body(&b, " float4 D = float4(1.0, 1.0, 1.0, 1.0);\n");
        }
        if (f->spec && lit && !(f->bump == 1 && !f->dx8)) {
            const char *Or = O ? (f->omni_vcol ? "vCol.rgb" : "vO.rgb") : 0;
            const char *sp;
            if (f->dx8) {
                /* texdp3tex: the engine's table SPECPOWER<p> (1024 x 1, texel i = (byte)(256 (i / 1024)^p), clamped,
                   read with bilinear filtering) at u = the dot product. */
                body(&b, " float tu = saturate(%s) * 1024.0 - 0.5;\n float ti = floor(tu);\n"
                         " float sp = lerp(floor(256.0 * pow(clamp(ti, 0.0, 1023.0) * 0.0009765625, fSpc.a)), floor(256.0 * pow(clamp(ti + 1.0, 0.0, 1023.0) * 0.0009765625, fSpc.a)), tu - ti) / 255.0;\n",
                     f->bump ? "dot(vEt, nm)" : "dot(vH, N)");
                sp = 0;
            } else if (f->bump == 2) {
                body(&b, " float3 H = normalize(vL - normalize(vEt));\n");
                sp = "pow(saturate(dot(H, nm)), fSpc.a)";
            } else {
                /* Direct3D 9's pow takes the absolute value of its base (the half vector behind the surface lights it). */
                body(&b, " float3 H = normalize(fSun - normalize(vE));\n");
                sp = "pow(abs(dot(H, N)), fSpc.a)";
            }
            if (sp) body(&b, " float sp = %s;\n", sp);
            if (f->specsat == 2) body(&b, " float3 S = saturate(%s) * t4.rgb;\n", f->bump ? "dot(vEt, nm)" : "dot(vH, N)");
            else if (f->specsat == 0) body(&b, " float3 S = saturate(sp * fSpc.rgb%s%s)%s;\n", Or ? " + " : "", Or ? Or : "", f->spec == 2 ? " * t4.rgb" : "");
            else body(&b, " float3 S = saturate(sp%s%s) * fSpc.rgb%s;\n", Or ? " + " : "", Or ? Or : "",
                      f->form == SH_CSM_SWAP ? " * c.a" : f->spec == 2 ? " * t4.rgb" : "");
            body(&b, " float4 S4 = float4(S, 0.0);\n");
        } else if (f->spec && lit) {
            body(&b, " float4 S4 = float4(0.0, 0.0, 0.0, 0.0);\n");
        }
        if (f->cube) {
            body(&b, f->vcube ? " float3 R = vR;\n" : " float3 R = reflect(vE, N);\n");
            body(&b, " float3 Rw = float3(dot(fW0, R), dot(fW1, R), dot(fW2, R));\n");
        }
        return b.n;
    }
    /* part 1: E is read; DX9 sets its alpha to 1, DX7 keeps the base's (its stage combines the colour only). */
    if (f->cube && lit && !f->dx8) body(&b, " E.a = 1.0;\n");
    if (f->matalpha && f->cube) body(&b, " E.rgb = E.rgb * (1.0 - D.a);\n");
    switch (f->form) {
    case SH_UNLIT: body(&b, " float4 o = c * vCol;\n"); break;
    case SH_NOV: body(&b, " float4 o = c;\n"); break;
    case SH_LIT:
        /* The DX8 four-map files' omni pass adds the vertex colour as the omni term and leaves it out of the product. */
        body(&b, f->dx8 && f->omni_vcol ? " float4 o = D * c;\n" : " float4 o = D * c * vCol;\n");
        break;
    case SH_SPEC:
        if (f->dx8) body(&b, " float4 o = float4(saturate(D.rgb * c.rgb + S), D.a * c.a) * vCol;\n");
        else body(&b, " float4 o = (D * c + S4) * vCol;\n");
        break;
    case SH_SPEC_DA: body(&b, " float4 o = float4(saturate(D.rgb * c.rgb + S), D.a) * vCol;\n"); break;
    case SH_C_LERPK: body(&b, " float4 o = lerp(c * D, E * D, fKk) * vCol;\n"); break;
    case SH_C_ADDK: body(&b, " float4 o = (c * D + E * D * fKk) * vCol;\n"); break;
    case SH_C_ADD_CA: body(&b, " float4 o = (c * D + E * D * c.a) * vCol;\n"); break;
    case SH_C_ADD_T1A: body(&b, " float4 o = (c * D + E * D * t1.a) * vCol;\n"); break;
    case SH_C_ADD_T1C: body(&b, " float4 o = (c * D + E * D * t1) * vCol;\n"); break;
    case SH_C_ADD_T1G: body(&b, " float4 o = (c * D + E * D * dot(t1, float4(0.30, 0.59, 0.11, 1.0))) * vCol;\n"); break;
    case SH_C_LERP_CA: body(&b, " float4 o = lerp(c * D, E * D, c.a) * vCol;\n"); break;
    case SH_CS_LERPK: body(&b, " float4 o = lerp(c * D + S4, E * D, fKk) * vCol;\n"); break;
    case SH_CS_ADD: body(&b, " float4 o = c * D + E * D + S4 * vCol;\n"); break;
    case SH_CS_ADD_CA: body(&b, " float4 o = c * D + E * D * c.a + S4 * vCol;\n"); break;
    case SH_CSM_ADD_SG: body(&b, " float4 o = (c * D + S4 + E * dot(t4, float4(0.30, 0.59, 0.11, 0.0)) * D) * vCol;\n"); break;
    case SH_CSM_SWAP: body(&b, " float4 o = (c * D + S4 + E * t4 * D) * vCol;\n"); break;
    case SH_BS:
        body(&b, " float4 Dd = D * c;\n");
        if (f->matalpha) body(&b, " Dd.a = D.a;\n");
        body(&b, O && f->omni_smooth ? " float4 o = (Dd + S4 - Dd * S4 * vO.a) * vCol;\n" : " float4 o = (Dd + S4) * vCol;\n");
        break;
    case SH_BC_LERPK: body(&b, " float4 o = lerp(c, E, fKk) * D * vCol;\n"); break;
    case SH_BC_ADD_CA: body(&b, " float4 o = (c + E * c.a) * D * vCol;\n"); break;
    case SH_BC_ADD_T1A: body(&b, " float4 o = (c * D + E * t1.a) * vCol;\n"); break;
    case SH_BCS_ADD_CA: body(&b, " float4 o = (c * D + S4 + E * D * c.a) * vCol;\n"); break;
    case SH_BCS_ADD_SA: body(&b, " float4 o = (c * D + S4 + E * D * t4.a) * vCol;\n"); break;
    case SH_BCS_ADDK: body(&b, " float4 o = (c * D + S4 + E * D * fKk) * vCol;\n"); break;
    case SH_8C_LERPK:
        if (f->light == 1) body(&b, " float4 o = float4(saturate(lerp(c.rgb, E.rgb, fKk)), c.a) * vCol;\n");
        else body(&b, " float4 o = saturate(lerp(c, E, fKk)) * D * vCol;\n");
        break;
    case SH_8C_ADDK:
        if (f->light == 1) body(&b, " float4 o = float4(saturate(c.rgb + E.rgb), c.a) * vCol;\n");
        else body(&b, " float4 o = saturate(c + E * fKk) * D * vCol;\n");
        break;
    case SH_8C_LERPK_R: body(&b, " float4 o = saturate(lerp(E, c, fKk)) * D * vCol;\n"); break;
    case SH_8C_ADD_BAG:
        body(&b, " float g = dot(E.rgb, float3(0.30, 0.59, 0.11));\n"
                 " float4 o = float4(saturate(t0.rgb + g * t0.a), t0.a) * D * vCol;\n");
        break;
    case SH_8C_ADD_T1A: body(&b, " float4 o = saturate(float4(E.rgb, 1.0) * t1.a + t0) * D * vCol;\n"); break;
    case SH_8C_LERP_BAG:
        body(&b, " float g = dot(E.rgb, float3(0.30, 0.59, 0.11));\n"
                 " float4 o = saturate(lerp(float4(t0.rgb * D.rgb, t0.a), float4(g * D.rgb, g), t0.a)) * vCol;\n");
        break;
    case SH_8CS_LERPK: body(&b, " float4 o = saturate(lerp(t0 * D, E * D, fKk));\n o.rgb = saturate(o.rgb + S);\n o = o * vCol;\n"); break;
    case SH_8CS_ADD: body(&b, " float4 o = float4(saturate(saturate(t0.rgb + E.rgb) * D.rgb + S), t0.a * D.a) * vCol;\n"); break;
    case SH_8CS_MAP: body(&b, " float4 o = saturate(saturate(lerp(t0, E, fKk)) * D + S4) * vCol;\n"); break;
    default: body(&b, " float4 o = c * vCol;\n"); break;
    }
    /* DX7: the specular per vertex: Direct3D's fixed specular after the stages (bit 0x400), or FixedSpecMA's stage. */
    if (f->light == 1 && f->vspec) body(&b, f->spec == 2 ? " o.rgb = o.rgb + vS * t4.rgb;\n" : " o.rgb = o.rgb + vS;\n");
    return b.n;
}

/* ---- programs ----
   The descriptions are the interface's (GfxProgDesc, gfx.h); the backend makes each into a program of its own
   (gfx_vitagl_prog.c: CG for the console). Programs are made while loading only, never in a session. */

typedef GfxProgDesc ProgKey;

#define PROG_MAX 384
typedef struct Prog {
    ProgKey key;
    GfxProg *gp;           /* the backend's program */
    int holder;            /* the first entry that draws with that program (shader_program_of) */
    int ok;
    unsigned serial;       /* frame whose uniforms it holds */
    float push;            /* the depth push its frame's projection was given with (shader_depth_push) */
    int unit[RS_COUNT];    /* texture unit of each sampler: its rank among the declared ones */
    HlslShader *mod;       /* a mod's shader: its constants, filled by register */
} Prog;
static Prog g_progs[PROG_MAX];
/* Program in use, -1 none. Making one leaves none in use: a uniform written while vitaGL has no program bound lands
   outside its tables. */
static int g_bound = -1;
/* A scene with omni lights is loading: the materials take a program with omni lights too (spec_eclairage). */
static int g_omni_scene;
static int g_prog_count;
static int g_prog_fail;
static uint64_t g_compile_us;

static void prog_reset(void) {
    g_prog_count = 0;
}

void shader_prog_units(const GfxProgDesc *k, int unit[RS_COUNT]) {
    int t, n = 0;
    for (t = 0; t < RS_COUNT; t++) {
        unit[t] = -1;
        /* The projection (f.proj) reads T1, the projected map, at coordinates of its own (the beam as a light, f.proj 2,
           also the receiver's specular map as SPEC, at the uv pair its block names); a shadow (f.shadow) its map as T0
           and the blot as T1; the dynamic sky (f.sky) its noise atlas as T0. */
        if (!(k->uv[t] >= 0 || (t == RS_CUBE && k->f.cube) || (t == RS_T1 && k->f.proj) || (t == RS_SPEC && k->f.proj == 2) ||
              (t == RS_T0 && k->f.shadow) || (t == RS_T1 && k->f.shadow == 2) || (t == RS_T0 && k->f.sky)))
            continue;
        unit[t] = n++;
    }
}

/* A mod shader's program, made once (its HLSL read and analysed, then made by the backend), 0 when it cannot be. */
/* One a block (g_def_count of them, made when the shaders are read). why: what became of a mod block (port tool,
   shader_survey): 0 not tried, 1 compiled, else 2 + hlsl_read_why(), or 9 refused by the machine's compiler. */
typedef struct ModProg {
    HlslShader *shader;
    GfxProg *prog;
    uint8_t tried, why;
} ModProg;
static ModProg *g_mod;
static int g_mod_count; /* the blocks g_mod has room for */

static GfxProg *mod_program(int def) {
    ModProg *mp;
    if (def < 0 || def >= g_mod_count) return 0;
    mp = &g_mod[def];
    if (!mp->tried) {
        mp->tried = 1;
        mp->shader = hlsl_read(g_defs[def]);
        mp->why = (uint8_t)(mp->shader ? 9 : 2 + hlsl_read_why());
        mp->prog = mp->shader ? gfx_prog_make_mod(mp->shader) : 0;
        if (mp->prog) mp->why = 1;
        if (!mp->prog) {
            hlsl_free(mp->shader);
            mp->shader = 0;
        }
    }
    return mp->prog;
}

/* Every mod shader is compiled when the shaders are read (its result in shaders.txt), so that no compile happens in
   a session and a refused one downgrades from the first material that names it: the blocks from `first` on (the
   start's, or those a track's own GFX files added). */
static void mod_programs(int first) {
    int i;
    if (g_def_count > g_mod_count) {
        ModProg *grown = realloc(g_mod, (size_t)g_def_count * sizeof(ModProg));
        if (grown) {
            memset(grown + g_mod_count, 0, (size_t)(g_def_count - g_mod_count) * sizeof(ModProg));
            g_mod = grown;
            g_mod_count = g_def_count;
        }
    }
    for (i = first; i < g_def_count; i++) {
        const ShDef *d = g_defs[i];
        if (!d->core && created(d) && (d->vs_hlsl || d->vs_asm) && (d->ps_hlsl || d->ps_asm)) {
            char line[160];
            GfxProg *m = mod_program(i);
            snprintf(line, sizeof(line), "shaders: mod %s (%s / %s, ShaderDowngrade %s): %s", d->name, d->vs_file, d->ps_file,
                     d->down[0] ? d->down : "-", m ? "compiled" : "refused, the game's downgrade applies");
            shaders_log(line);
        }
    }
    gfx_prog_use(0);
    g_bound = -1;
}

static int program_made(const ProgKey *key, const char *what);

/* The program of a key: found, or compiled now (only while loading). -1 when it cannot be made. The table is shared
   with the models' load thread (loadlock.h LOCK_PROGRAMS): a program is counted (g_prog_count) once whole, and the
   draws read only those counted. */
static int program_for(const ProgKey *key, const char *what) {
    int i, found = -2;
    load_lock(LOCK_PROGRAMS);
    for (i = 0; i < g_prog_count && found == -2; i++) {
        if (memcmp(&g_progs[i].key, key, sizeof(*key)) == 0) found = g_progs[i].ok ? i : -1;
    }
    if (found == -2) found = program_made(key, what);
    load_unlock(LOCK_PROGRAMS);
    return found;
}

/* A key's program made now (program_for, its lock held), -1 when it cannot be. */
static int program_made(const ProgKey *key, const char *what) {
    int hits0;
    Prog *p;
    uint64_t t0, us;
    if (g_prog_count >= PROG_MAX) return -1;
    {
        /* Test words "progmin=A" / "progmax=B" (vita3k.txt): only programs A..B-1 are made, the others refused. */
        static int lo = -2, hi = -2;
        if (lo == -2) {
            lo = glview_compat_value("progmin", 0);
            hi = glview_compat_value("progmax", PROG_MAX);
        }
        if (g_prog_count < lo || g_prog_count >= hi) {
            p = &g_progs[g_prog_count++];
            memset(p, 0, sizeof(*p));
            p->key = *key;
            return -1;
        }
    }
    p = &g_progs[g_prog_count];
    memset(p, 0, sizeof(*p));
    p->key = *key;
    hits0 = gfx_prog_cache_hits();
    t0 = thread_now_us();
    if (key->mod >= 0) {
        p->gp = mod_program(key->mod);
        p->ok = p->gp != 0;
        if (p->ok) p->mod = g_mod[key->mod].shader;
    } else {
        p->gp = gfx_prog_make(key, what);
        p->ok = p->gp != 0;
        shader_prog_units(key, p->unit);
    }
    for (p->holder = 0; p->holder < g_prog_count && g_progs[p->holder].gp != p->gp; p->holder++) {
    }
    us = thread_now_us() - t0;
    g_compile_us += us;
    /* (the program in use is the main thread's draw state) */
    if (!load_thread()) {
        gfx_prog_use(0);
        g_bound = -1;
    }
    if (!p->ok) g_prog_fail++;
    {
        /* One line per program made: what it draws (first material), its features, its shaders from the cache (a mod's
           program was made when the shaders were read) and the time. */
        char line[240];
        snprintf(line, sizeof(line), "shaders: program %d %s: light %d form %d maps %s spec %d/%d bump %d cube %d%s%s%s%s%s%s uv %d/%d/%d/%d/%d/%d "
                 "test %d, cache %d/2, %u ms%s",
                 g_prog_count, what, key->f.light, key->f.form, key->f.combo, key->f.spec, key->f.specsat, key->f.bump, key->f.cube,
                 key->f.dx8 ? " dx8" : "", key->f.vspec ? " vspec" : "", key->f.fogz ? " fogz" : "", key->f.ambonly ? " ambonly" : "",
                 key->f.omni ? " omni" : "", key->skin ? " skin" : "", key->uv[0], key->uv[1], key->uv[2], key->uv[3], key->uv[4], key->uv[5], key->test,
                 gfx_prog_cache_hits() - hits0, (unsigned)(us / 1000u), p->ok ? "" : " FAILED");
        shaders_log(line);
    }
    g_prog_count++;
    return p->ok ? g_prog_count - 1 : -1;
}

/* ---- material resolution ---- */

static int bucket_of(uint32_t flags) {
    uint32_t b = flags & 0x50120u;
    if (b & 0x100u) return (b & 0x20u) ? 1 : 0;
    if ((b & 0x10020u) == 0x10020u) return 7;
    if (b & 0x20u) return 5;
    if (b & 0x40000u) return 4;
    return 3;
}

/* T1 the formula cannot do without (it weighs or mixes, rather than adds to the base): the port's cap of maps keeps it. */
static int shader_needs_t1(const GfxProgFeat *f) {
    return strpbrk(f->combo, "vwkaum") != 0 || f->form == SH_C_ADD_T1A || f->form == SH_C_ADD_T1C || f->form == SH_C_ADD_T1G ||
           f->form == SH_BC_ADD_T1A || f->form == SH_8C_ADD_T1A || f->matalpha || f->lerp2;
}

/* The diffuse map n (1..3) is read by the formula. */
static int shader_reads_t(const GfxProgFeat *f, int n) {
    if (f->lerp2 || strchr(f->combo, 'x')) return 1; /* the port's terrain blends its three details */
    if (n == 1 && shader_needs_t1(f)) return 1;
    return strchr(f->combo, '0' + n) != 0;
}

/* Stages of the level by sampler (spec_shaders_restes 3, point 4). With the shader's GFX block: sampler sN reads stage
   first + N of the level whatever the material's stage says; its role is the block's StageState N (diffuse maps in
   order, the specular map, the bump map, the cube map; a block of two sets puts the second base, specular and bump maps
   in T1, T2, T3, read at the first set's uv pairs); its uv pair is N (the game's vertex declarations give TEXCOORDn =
   the n-th pair of the file, and each vertex shader passes TEXCOORDn to sampler n; four pairs at most in a file).
   Without a block: the material's own stage types, the stage's rank as its uv pair. */
static void stages_of(const GmtMaterial *m, int level, const ShDef *d, int lerp2, RMat *r) {
    int first = m->levels[level].first, count = m->levels[level].count, s, nt = 0;
    for (s = 0; s < RS_COUNT; s++) {
        r->stage[s] = -1;
        r->suv[s] = 0;
    }
    r->first = first;
    if (first < 0 || count <= 0) return;
    if (d && d->nst > 0) {
        int nspec = 0, nbump = 0;
        for (s = 0; s < d->nst && s < count && first + s < m->stage_count; s++) {
            int role = -1;
            switch (d->stype[s]) {
            case 1:
            case 3:
                if (lerp2 && nt == 1) role = RS_T1;
                else if (nt < 4) role = RS_T0 + nt;
                nt++;
                break;
            case 2:
                role = nspec++ == 0 ? RS_SPEC : lerp2 ? RS_T2 : -1;
                break;
            case 5:
                role = nbump++ == 0 ? RS_BUMP : lerp2 ? RS_T3 : -1;
                break;
            case 4:
            case 10:
            case 11:
                role = RS_CUBE;
                break;
            default:
                break;
            }
            if (role < 0 || r->stage[role] >= 0) continue;
            r->stage[role] = first + s;
            r->suv[role] = (int8_t)(s > 3 ? 3 : s);
        }
        if (lerp2) {
            r->suv[RS_T1] = r->suv[RS_T0];
            r->suv[RS_T2] = r->suv[RS_SPEC];
            r->suv[RS_T3] = r->suv[RS_BUMP];
        }
        return;
    }
    for (s = first; s < first + count && s < m->stage_count; s++) {
        const GmtStage *st = &m->stages[s];
        int role = -1;
        switch (st->type) {
        case 1: /* DiffuseMap */
        case 3: /* OpacityMap */
            if (nt < 4) role = RS_T0 + nt++;
            break;
        case 2:
            role = RS_SPEC;
            break;
        case 5:
            role = RS_BUMP;
            break;
        case 4:
        case 10:
        case 11:
            role = RS_CUBE;
            break;
        default:
            break;
        }
        if (role < 0 || r->stage[role] >= 0) continue;
        r->stage[role] = s;
        r->suv[role] = (int8_t)(s - first > 3 ? 3 : s - first);
    }
    /* A stage without a type but with a texture (old exporters) is the base. */
    if (r->stage[RS_T0] < 0 && first < m->stage_count && strcasecmp(m->stages[first].texture, "MATH") != 0 && m->stages[first].texture[0]) {
        r->stage[RS_T0] = first;
        r->suv[RS_T0] = 0;
    }
}

static int stage_uv(const RMat *r, int role) {
    return r->stage[role] >= 0 ? r->suv[role] : 0;
}

/* Direct3D's fixed specular (spec_shaders 6.1, the state bit 0x400): the material's 0x40 without a stage of the level
   that is a specular, cube, sphere or computed map. */
static int fixed_specular(const GmtMaterial *m, int level) {
    int first = m->levels[level].first, count = m->levels[level].count, s;
    if (!(m->flags & 0x40u)) return 0;
    for (s = first; s >= 0 && s < first + count && s < m->stage_count; s++) {
        int t = m->stages[s].type;
        if (t == 2 || t == 4 || t == 9 || t == 10 || t == 11 || t == 14 || t == 15) return 0;
    }
    return 1;
}

/* The level drawn below `level` (spec 1.3): the next lower level whose shader the game creates, else 0. */
static int lower_level(const GmtMaterial *m, int level) {
    for (level--; level >= 1; level--) {
        if (level_name(m, level)[0]) return level;
    }
    return 0;
}

/* A material's states from its flags, blending and colours (spec_shaders 6); the scene's lights (spec_eclairage 6, 7):
   the flags that take the light's intensity, a name that has NIGHT_ anywhere (without case); no program with omni
   lights yet. */
static void resolve_states(const GmtMaterial *m, RMat *r) {
    char up[sizeof(m->name)];
    int c;
    r->level = m->level;
    r->bucket = (uint8_t)bucket_of(m->flags);
    r->sky = (m->flags & 0x100u) != 0;
    r->cull = !(m->flags & 0x800u);
    r->blend = (m->flags & (0x20u | 0x40000u)) != 0;
    r->src = r->blend ? m->src_blend : 2;
    r->dst = r->blend ? m->dst_blend : 1;
    memcpy(r->amb, m->ambient, sizeof(r->amb));
    memcpy(r->dif, m->diffuse, sizeof(r->dif));
    memcpy(r->spc, m->specular, sizeof(r->spc));
    memcpy(r->emi, m->emissive, sizeof(r->emi));
    r->power = m->power > 0 ? m->power : 1.0f;
    r->mflags = m->flags;
    str_copy(up, sizeof(up), m->name);
    for (c = 0; up[c]; c++) up[c] = (char)toupper((unsigned char)up[c]);
    r->night = strstr(up, "NIGHT_") != 0;
    r->prog_omni = -1;
    r->prog_skin = -1;
    r->motion_id = -1;
}

/* Alpha test: a chroma stage in the level, reference of the level's first stage, ">=" (spec 6.2). */
static void resolve_alpha_test(const GmtMaterial *m, int level, RMat *r) {
    int first = m->levels[level].first, count = m->levels[level].count, s;
    for (s = first; s >= 0 && s < first + count && s < m->stage_count; s++) {
        if (m->stages[s].flags & GMT_STAGE_KEY) r->test = 1;
    }
    r->ref = r->test && first >= 0 && first < m->stage_count ? (float)m->stages[first].alpha_ref / 255.0f : 0.0f;
    if (r->ref < 0) r->ref = 0;
    if (r->ref > 1) r->ref = 1;
}

/* File=asm / File=hlsl: the game sets the language and reads no text (its pointer stays null, nothing is compiled):
   the block is made without that shader and Direct3D draws with its fixed pipeline, the port's basic program (no file
   installed has it). */
static int def_language_only(const ShDef *def) {
    return def && created(def) && (strcasecmp(def->vs_file, "asm") == 0 || strcasecmp(def->vs_file, "hlsl") == 0 ||
                                   strcasecmp(def->ps_file, "asm") == 0 || strcasecmp(def->ps_file, "hlsl") == 0);
}

/* The program's family for shader `name` (its block def, its level lv): a mod's own program when the block is a mod's
   with both its shaders, else the port's family; DX7: the specular colour per vertex is added by Direct3D only with
   the state bit 0x400 (FixedSpecMA weighs it in its own stage). */
static void key_family(const GmtMaterial *m, int level, const char *name, const ShDef *def, int lv, ProgKey *key) {
    memset(key, 0, sizeof(*key));
    key->mod = -1;
    if (def && created(def) && (!def->core || core_as_mod(def->name)) && (def->vs_hlsl || def->vs_asm) && (def->ps_hlsl || def->ps_asm))
        key->mod = (int16_t)def->index;
    features_of(name, lv, &key->f);
    if (key->f.light == 1 && key->f.vspec && key->f.spec != 2 && !fixed_specular(m, level)) key->f.vspec = 0;
}

/* The level's stages by the block's samplers (a core or a mod block's), the percentage of the blend stage (c4.w: the
   cube or the lerp stage) and the bump stage's own float (c4.z, 1 when the file has 0, gmt.c). */
static void resolve_stages(const GmtMaterial *m, int level, const ShDef *def, const ProgKey *key, RMat *r) {
    stages_of(m, level, def && (def->core || key->mod >= 0) ? def : 0, key->f.lerp2, r);
    r->k = 1.0f;
    if (r->stage[RS_CUBE] >= 0) r->k = m->stages[r->stage[RS_CUBE]].factor;
    else if (r->stage[RS_T1] >= 0) r->k = m->stages[r->stage[RS_T1]].factor;
    r->kz = r->stage[RS_BUMP] >= 0 ? m->stages[r->stage[RS_BUMP]].w140 : 1.0f;
}

/* The uv pair of each map the family reads (-1: not read); no base map: the program still reads one (white); the cube
   map at its own coordinates. */
static void key_maps(const RMat *r, ProgKey *key) {
    int s;
    for (s = 0; s < RS_COUNT; s++) {
        key->uv[s] = -1;
        if (s == RS_CUBE) continue;
        if (r->stage[s] < 0 && s != RS_T0) continue;
        if (s == RS_SPEC && !(key->f.spec == 2 && (key->f.light == 2 || key->f.vspec))) continue;
        if (s == RS_BUMP && !key->f.bump) continue;
        if (s >= RS_T1 && s <= RS_T3 && !shader_reads_t(&key->f, s - RS_T0)) continue;
        key->uv[s] = (int8_t)stage_uv(r, s);
    }
    if (key->uv[RS_T0] < 0) key->uv[RS_T0] = 0;
    key->uv[RS_CUBE] = key->f.cube ? 0 : -1;
}

/* Three maps at most: a fourth map bound made vitaGL corrupt its program tables in Vita3K (a sampler index out of its
   table, then a crash) and every draw slow (50 ms of draw for 500 parts); three never did. A material that reads four
   (the bodies: livery, specular map, bump map, reflection) loses its bump map, then its specular map, then its last
   detail maps. The console crashed the same way (vitaGL's update_scissor_test from glClear, in the
   showroom, once a body program bound four maps), so the cap holds everywhere. The word "tex4" in Vita3K's vita3k.txt
   lifts it there, for tests. The cap is the port's choice PORT_PROGRAM_MAX_MAPS (port.h: 3 on the Vita, 0 no cap). */
static void key_map_cap(ProgKey *key) {
    int most = (int)port_value(PORT_PROGRAM_MAX_MAPS);
    int used = 0, t;
    if (!(most > 0 && key->mod < 0 && !(glview_compat_flags() & GLVIEW_COMPAT_TEX4))) return;
    for (t = 0; t < RS_COUNT; t++) used += key->uv[t] >= 0;
    if (used > most && key->f.bump && !key->f.lerp2) {
        /* Without its bump map the family is drawn with the vertex's normal (the DX9 diffuse one's light). */
        key->f.bump = 0;
        key->uv[RS_BUMP] = -1;
        used--;
    }
    if (used > most && key->f.spec == 2 && !key->f.lerp2) {
        key->f.spec = key->f.light == 2 ? 1 : 0;
        key->f.specsat = 1;
        key->uv[RS_SPEC] = -1;
        used--;
    }
    for (t = RS_T3; used > most && t > RS_T0; t--) {
        if (key->uv[t] >= 0 && !(t == RS_T1 && shader_needs_t1(&key->f))) {
            key->uv[t] = -1;
            used--;
        }
    }
}

/* The vertex the program reads: its uv pairs (as many as its maps read), its tangents (a bump map), the alpha test; a
   mod's program takes the vertex as the game declares it: every uv pair and the tangents. */
static void key_vertex(const RMat *r, ProgKey *key) {
    int s;
    key->uv_sets = 1;
    for (s = 0; s < RS_CUBE; s++) {
        if (key->uv[s] + 1 > key->uv_sets) key->uv_sets = (uint8_t)(key->uv[s] + 1);
    }
    key->tangents = key->f.bump != 0;
    key->test = r->test;
    if (key->mod >= 0) {
        key->uv_sets = 4;
        key->tangents = 1;
        memset(&key->f, 0, sizeof(key->f));
    }
}

/* A track's material that moves (track_motion.h): its program's motion and one more uv pair, its motion pair; not a
   mod's program, nor a layout of four pairs already (it then stays still). */
static void key_motion(const GmtMaterial *m, RMat *r, ProgKey *key) {
    int id = -1, kind = motion_of(m->name, &id);
    r->motion = 0;
    r->motion_id = -1;
    if (kind == MOTION_NONE || key->mod >= 0 || key->uv_sets >= 4) return;
    key->f.motion = (uint8_t)kind;
    key->uv_sets++;
    r->motion = (uint8_t)kind;
    r->motion_id = (int16_t)id;
}

/* A track's lightmaps (the port's choice PORT_SHADOW_LIGHTMAPS, GfxProgFeat.lightmaps): the maps the combination
   multiplies in (their digit next to a '*') read at another uv pair than the base map. */
static uint8_t lightmap_bits(const ProgKey *key) {
    const char *c = key->f.combo;
    unsigned bits = 0;
    int i;
    if (!port_on(PORT_SHADOW_LIGHTMAPS) || key->f.lerp2) return 0;
    for (i = 0; c[i]; i++) {
        int t = c[i] - '0';
        if (t < RS_T1 || t > RS_T3 || key->uv[t] < 0 || key->uv[t] == key->uv[RS_T0]) continue;
        if ((i > 0 && c[i - 1] == '*') || c[i + 1] == '*') bits |= 1u << t;
    }
    return (uint8_t)bits;
}

/* The block's SamplerState, copied by the game into the level's stages when the block has a pixel shader (levels 1 and
   2): the Clamp and Mirror ones (a mod's program reads them, shader_bind_lit). */
static void resolve_samplers(const ShDef *def, RMat *r) {
    int k;
    if (!(def && created(def) && def->level >= 1)) return;
    for (k = 0; k < 8; k++) r->addr[k] = (def->saddr[k] & GFX_ADDR_SET) && (def->saddr[k] & 0x3Fu) ? def->saddr[k] : 0;
}

/* The same family with the scene's omni lights (spec_eclairage 4), while such a scene loads (what: the program's line
   in the log). */
static void resolve_omni(const char *name, int lv, const ProgKey *key, const char *what, RMat *r) {
    ProgKey lit = *key;
    int always = 0;
    if (g_omni_scene && key->mod < 0 && omni_features(name, lv, &lit.f, &always)) {
        char w2[112];
        snprintf(w2, sizeof(w2), "%s, omni", what);
        r->prog_omni = program_for(&lit, w2);
        r->omni_always = r->prog_omni >= 0 && always;
    }
}

/* The game's fall for a shader that does not exist (spec 1.3): the material's lower level, then L0DiffuseT0. 0 when
   none is left. */
static int resolve_fall(const GmtMaterial *m, int *level, const char **name, RMat *r) {
    if (*level > 0) {
        *level = lower_level(m, *level);
        r->level = *level;
        *name = drawn_name(m, *level);
    } else if (strcasecmp(*name, "L0DiffuseT0") != 0) {
        *name = "L0DiffuseT0";
    } else {
        return 0;
    }
    return 1;
}

/* The level bias of the drawn level's stages (spec_materiaux_textures 5: the game sets each sampler's
   D3DSAMP_MIPMAPLODBIAS to its stage's, the global bias being 0), and their types. */
static void resolve_stage_bias(const GmtMaterial *m, RMat *r) {
    int first = m->levels[r->level].first, count = m->levels[r->level].count, k;
    for (k = 0; k < 8; k++) {
        int st = first + k;
        r->stype[k] = (int8_t)(first >= 0 && k < count && st < m->stage_count ? m->stages[st].type : 0);
        r->bias[k] = first >= 0 && k < count && st < m->stage_count ? m->stages[st].mip_bias : 0.0f;
        /* A file's bias that is not a number reads as none (the game would hand it to Direct3D as it is). */
        if (!(r->bias[k] == r->bias[k]) || r->bias[k] > 1e6f || r->bias[k] < -1e6f) r->bias[k] = 0.0f;
    }
}

static void material_prepare(const RMat *r);

void shader_resolve(const GmtMaterial *m, int on, RMat *r) {
    int level = m->level, chain;
    const char *name;
    ProgKey key;
    char what[96];
    memset(r, 0, sizeof(*r));
    resolve_states(m, r);
    stages_of(m, level, 0, 0, r);
    resolve_alpha_test(m, level, r);
    /* The shader, and the game's fall when it does not exist (spec 1.3): the material's lower levels, then L0BumpT0 /
       L0DiffuseT0. ShaderDowngrade is never read by the game (spec_shaders_restes 2, point 9). A shader the game makes
       but the machine cannot (a refused program) takes the same way (the port's choice PORT_REFUSED_SHADER_DOWN). Without
       programs (Vita3K word "noshaders") the fixed pipeline draws the base map with the same states. */
    r->prog = -1;
    name = drawn_name(m, level);
    for (chain = (glview_compat_flags() & GLVIEW_COMPAT_SHADERS) ? 8 : 0; chain < 8 && r->prog < 0; chain++) {
        const ShDef *def = shader_def(name);
        int lv = def && def->level >= 0 ? def->level : level;
        if (def_language_only(def)) break;
        key_family(m, level, name, def, lv, &key);
        resolve_stages(m, level, def, &key, r);
        key_maps(r, &key);
        key_map_cap(&key);
        key_vertex(r, &key);
        if (on == SHADER_TRACK) key.f.lightmaps = lightmap_bits(&key);
        if (on == SHADER_TRACK) key_motion(m, r, &key);
        snprintf(what, sizeof(what), "%s (%s)", name, m->name);
        r->prog = program_for(&key, what);
        r->uv_sets = key.uv_sets;
        r->tangents = key.tangents;
        if (r->prog >= 0) {
            resolve_samplers(def, r);
            resolve_omni(name, lv, &key, what, r);
            break;
        }
        if (!port_on(PORT_REFUSED_SHADER_DOWN) || !resolve_fall(m, &level, &name, r)) break;
    }
    if (r->prog < 0) {
        stages_of(m, r->level, 0, 0, r);
        r->uv_sets = (uint8_t)(stage_uv(r, RS_T0) + 1);
        r->tangents = 0;
        r->motion = 0;
        r->motion_id = -1;
    }
    r->base_uv = (uint8_t)stage_uv(r, RS_T0);
    if (r->base_uv >= r->uv_sets) r->base_uv = 0;
    resolve_stage_bias(m, r);
    /* Every material may receive a headlight's projection (spec_phares 6.4): its layout's program is made now. */
    shader_proj_ready(r);
    material_prepare(r);
}

/* Port tool (test word "matsurvey"): why a level's shader is passed over, with its SV_* bit. */
static const char *survey_why(int level, const char *name, int *mask) {
    const ShDef *d;
    if ((level == 2 && strcasecmp(name, "L2UseVertexPixel") == 0) || (level == 1 && strcasecmp(name, "L1UseVertexOnly") == 0))
        return "the level below by the game's name";
    if (internal_name(name)) return "the engine's own, its program not made";
    d = shader_def(name);
    if (!d) {
        *mask |= SV_UNKNOWN;
        return "no GFX block of this name";
    }
    if (!created(d)) {
        *mask |= SV_NOT_CREATED;
        return d->level < 0 ? "its block has no ShaderLevel" : "its block is above ShaderLevel";
    }
    if (strcasecmp(d->vs_file, "asm") == 0 || strcasecmp(d->vs_file, "hlsl") == 0 || strcasecmp(d->ps_file, "asm") == 0 ||
        strcasecmp(d->ps_file, "hlsl") == 0) {
        *mask |= SV_INLINE;
        return "File=asm / File=hlsl";
    }
    if (!d->core || core_as_mod(d->name)) {
        switch (d->index < g_mod_count ? g_mod[d->index].why : 0) {
        case 1:
            *mask |= SV_PROG_FAILED;
            return "mod, compiled, its program not made";
        case 2 + HLSL_WHY_FILES:
            *mask |= SV_MOD_FILES;
            return "mod, its .VSH or .PSH not found";
        case 2 + HLSL_WHY_ASM:
            *mask |= SV_MOD_ASM;
            return "mod, its assembler not translated";
        case 2 + HLSL_WHY_NONE:
            *mask |= SV_MOD_REFUSED;
            return "mod, neither HLSL nor assembler";
        case 9:
            *mask |= SV_MOD_REFUSED;
            return "mod, refused by the compiler (shaders.txt)";
        default:
            *mask |= SV_MOD_REFUSED;
            return "mod, not tried";
        }
    }
    *mask |= SV_PROG_FAILED;
    return "the port's family, its program not made";
}

int shader_survey(const GmtMaterial *m, const RMat *r, char *out, size_t cap) {
    int level, mask = 0;
    size_t n = 0;
    const char *name;
    out[0] = 0;
    for (level = g_level - 1; level > r->level && level >= 0; level--) {
        name = m->levels[level].shader;
        if (!name[0]) continue;
        n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "L%d %s (%s) > ", level, name, survey_why(level, name, &mask));
    }
    name = drawn_name(m, r->level);
    if (r->prog < 0 || r->prog >= g_prog_count || !g_progs[r->prog].ok) {
        mask |= SV_BASIC;
        n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "drawn L%d %s: no program, the base map alone", r->level, name);
    } else {
        n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "drawn L%d %s: %s", r->level, name,
                              g_progs[r->prog].key.mod >= 0 ? "the mod's program" : "the port's family");
    }
    return mask;
}

int shader_survey_mod(const RMat *r) {
    return r->prog >= 0 && r->prog < g_prog_count && g_progs[r->prog].ok && g_progs[r->prog].key.mod >= 0;
}

int shader_wet_kind(const RMat *r) {
    const Prog *p;
    if (r->prog < 0 || r->prog >= g_prog_count || !g_progs[r->prog].ok) return 0;
    p = &g_progs[r->prog];
    if (p->key.mod >= 0) return 3;
    return gfx_prog_reads_wet(&p->key) ? 1 : 2;
}

int shader_rain_kind(const RMat *r) {
    if (r->prog < 0 || r->prog >= g_prog_count || !g_progs[r->prog].ok) return -1;
    return gfx_prog_reads_rain(&g_progs[r->prog].key);
}

const char *shader_drawn_name(const GmtMaterial *m, const RMat *r) {
    return drawn_name(m, r->level);
}

int shader_bound(void) {
    return g_bound >= 0;
}

int shader_caster_cut(const RMat *r, int *uv) {
    const Prog *p;
    int s;
    if (r->prog < 0 || r->prog >= g_prog_count || !g_progs[r->prog].ok) return -1;
    p = &g_progs[r->prog];
    s = p->key.uv[RS_T0];
    if (p->mod || p->key.mod >= 0 || s < 0 || s >= 4 || s >= r->uv_sets) return 0;
    *uv = rvert_uv0_at(r) + 8 * s;
    return 1;
}

/* ---- drawing ---- */

static RFrame g_frame;
static unsigned g_serial = 1;
static float g_sun_eye[4], g_w[3][4];
static int g_fog_on = 1;
static const RMat *g_bound_mat;
/* The parameters of the frame as the programs take them (the projection, fog and sun of the frame), made again
   whenever g_serial moves. */
static GfxFrameParams g_fp;
/* The maps a program reads where the material has none (white, flat bump, black reflection). */
static unsigned g_map_white, g_map_flat, g_map_black;

static void frame_params(void) {
    int j;
    memcpy(g_fp.proj, g_frame.proj, sizeof(g_fp.proj));
    memcpy(g_fp.fog, g_frame.fog, sizeof(g_fp.fog));
    /* With a vertex shader the game's fog is always the linear one, whatever the scene's FogMode: every vertex shader
       of the game writes the factor (FogOut - d) / (FogOut - FogIn), which Direct3D then blends (spec_shaders 13.4);
       EXP and EXP2 only reach the fixed vertex pipeline (the basic program keeps them). */
    g_fp.fog[3] = g_fog_on && g_frame.fog[3] > 0 ? 1.0f : 0.0f;
    memcpy(g_fp.sun, g_sun_eye, sizeof(g_fp.sun));
    /* The scene's own fog mode for Direct3D's fixed fog (GfxProgFeat.fogz): 0 none, 1 linear, 2 EXP, 3 EXP2. */
    g_fp.sun[3] = g_fog_on ? g_frame.fog[3] : 0.0f;
    g_fp.fog_color[0] = g_frame.fog_color[0];
    g_fp.fog_color[1] = g_frame.fog_color[1];
    g_fp.fog_color[2] = g_frame.fog_color[2];
    g_fp.fog_color[3] = 1;
    for (j = 0; j < 3; j++) memcpy(g_fp.w[j], g_w[j], sizeof(g_fp.w[j]));
}

/* ---- ~Lit Instruments (port choice; PORTING "Lit instruments with the headlights (port choice)") ----
   The game has no light of the instruments of its own: a face is lit by the scene like the rest of the cabin, plus the
   emissive its material is given (ISI's faces and readouts mostly 1, many mods' 0). With the choice, while a car's
   headlights are on (spin_meshes.c decides which parts and when), its instruments take a light of their own, whatever
   the scene's: as strong as the scene is dark by the game's own measure of the dark, the sun's brightness (|sun
   colour|, 0..sqrt 3, spec_meteo 2.3, spec_phares 2, 4). The view's sun colour is the one the materials are lit with,
   times the share of the sun the clouds let through at the camera when the colour does not hold it (sky_sun_at_camera:
   ~Sky Scene Light with ~Cloud Shadows), so that a dark storm lights them as the night does. */
/* No backlight from this brightness up: the game's AI switches its headlights on under 0.94 (L = 0.94 - 0.9 r, r 0:
   spec_phares 2), so above it the game itself holds it day. */
#define LIT_DUSK 0.94f
/* The whole backlight from this brightness down: the game's steward asks for the headlights under 0.5 (spec_phares 4):
   the game's own night. Between the two, in proportion. */
#define LIT_NIGHT 0.5f
/* Its colour on a face whose material has no emissive: white. A face's picture holds its own colours (the dial's
   markings, a red zone, an LCD's green or amber), as a real cluster's lamps light the printed film in front of them; a
   tinted lamp would colour them all. A material with an emissive of its own keeps its hue (an author's red readout stays
   red), the backlight only raises its strength. */
static const float k_lit_colour[3] = {1.0f, 1.0f, 1.0f};
/* A switch's or a button's backlight against a face's (SHADE_BACKLIT_SOFT): its legend glows, it does not shine. */
#define LIT_SOFT 0.3f
static float g_backlight;

float shader_backlight(void) {
    return g_backlight;
}

static float backlight_of(const RFrame *f) {
    float v = port_value(PORT_LIT_INSTRUMENTS), b, w;
    if (!(v > 0.0f)) return 0.0f;
    if (v > 1.0f) v = 1.0f;
    b = sqrtf(f->sun_color[0] * f->sun_color[0] + f->sun_color[1] * f->sun_color[1] + f->sun_color[2] * f->sun_color[2]) * sky_sun_at_camera();
    w = (LIT_DUSK - b) / (LIT_DUSK - LIT_NIGHT);
    if (w <= 0.0f) return 0.0f;
    return v * (w < 1.0f ? w : 1.0f);
}

void shader_frame(const RFrame *f) {
    const float *v = f->view;
    float len;
    int j;
    g_frame = *f;
    g_serial++;
    g_backlight = backlight_of(f);
    /* Sun in eye space; rows of the eye -> world rotation (the view's 3x3 is orthogonal: its transpose). */
    for (j = 0; j < 3; j++) g_sun_eye[j] = v[j] * f->sun_dir[0] + v[4 + j] * f->sun_dir[1] + v[8 + j] * f->sun_dir[2];
    len = sqrtf(g_sun_eye[0] * g_sun_eye[0] + g_sun_eye[1] * g_sun_eye[1] + g_sun_eye[2] * g_sun_eye[2]);
    if (len > 1e-6f) {
        for (j = 0; j < 3; j++) g_sun_eye[j] /= len;
    }
    g_sun_eye[3] = 0;
    for (j = 0; j < 3; j++) {
        g_w[j][0] = v[j * 4];
        g_w[j][1] = v[j * 4 + 1];
        g_w[j][2] = v[j * 4 + 2];
        g_w[j][3] = 0;
    }
    g_fog_on = 1;
    g_bound = -1;
    g_bound_mat = 0;
    frame_params();
}

void shader_projection(const float proj[16]) {
    if (memcmp(g_frame.proj, proj, sizeof(g_frame.proj)) != 0) {
        memcpy(g_frame.proj, proj, sizeof(g_frame.proj));
        g_serial++;
        frame_params();
    }
}

/* The material's block of light as the game makes it for its shaders (spec_shaders 13.3, read in the exe): ambient =
   min(1, material ambient x the scene's ambient x Ia + emissive) with the material's ambient alpha; diffuse = material
   diffuse x the sun's colour x Id^2, alpha 0; specular = material specular x the sun's colour x Id, the power in .a. I
   is the first directional light's Intensity (spec_eclairage 7: 1 without the key; 1.1 in three RallyWorld scenes); the
   material's bits 0x200000, 0x40000000, 0x1000000, 0x8000000 multiply its ambient, emissive, diffuse and specular by it
   once more. A lit lamp is drawn unlit (SHADE_UNLIT, the port's). A backlit instrument (SHADE_BACKLIT, port choice ~Lit
   Instruments) keeps the scene's light with the backlight as its least: its ambient term is never under the backlight
   (the material's emissive hue, else k_lit_colour), so that it shows in the dark and adds next to nothing where the
   scene already lights it. */
void shader_light_block(const RMat *r, const RFrame *f, int bright, float amb[4], float dif[4], float spc[4]) {
    float I = omni_sun_intensity();
    float ka = (r->mflags & 0x200000u) ? I : 1.0f, ke = (r->mflags & 0x40000000u) ? I : 1.0f;
    float kd = (r->mflags & 0x1000000u) ? I : 1.0f, ks = (r->mflags & 0x8000000u) ? I : 1.0f;
    float lit[3] = {0, 0, 0};
    int unlit = bright == SHADE_UNLIT, j;
    if ((bright == SHADE_BACKLIT || bright == SHADE_BACKLIT_SOFT) && g_backlight > 0.0f) {
        float s = g_backlight * (bright == SHADE_BACKLIT_SOFT ? LIT_SOFT : 1.0f), e = 0.0f;
        for (j = 0; j < 3; j++) e = r->emi[j] * ke > e ? r->emi[j] * ke : e;
        for (j = 0; j < 3; j++) lit[j] = s * (e > 0.02f ? r->emi[j] * ke / e : k_lit_colour[j]);
    }
    for (j = 0; j < 3; j++) {
        float a = f->ambient[j] * (r->amb[j] * ka) * I + r->emi[j] * ke;
        if (a < lit[j]) a = lit[j];
        amb[j] = unlit ? 1.0f : a > 1.0f ? 1.0f : a;
        dif[j] = unlit ? 0.0f : f->sun_color[j] * (r->dif[j] * kd) * I * I;
        spc[j] = unlit ? 0.0f : f->sun_color[j] * (r->spc[j] * ks) * I;
    }
    amb[3] = r->amb[3];
    dif[3] = 0.0f;
    spc[3] = r->power;
}

void shader_light_scene_part(const RMat *r, const RFrame *f, int bright, const float amb[4], float la[4]) {
    float I = omni_sun_intensity();
    float ka = (r->mflags & 0x200000u) ? I : 1.0f, ke = (r->mflags & 0x40000000u) ? I : 1.0f;
    int j;
    for (j = 0; j < 3; j++) {
        float a = f->ambient[j] * (r->amb[j] * ka) * I, e = r->emi[j] * ke;
        /* unlit, or a backlit instrument whose least is above the scene's light and its glow: none of it is the
           scene's */
        if (bright == SHADE_UNLIT || amb[j] > a + e + 1e-6f) la[j] = 0.0f;
        else la[j] = a < 0.0f ? 0.0f : a > amb[j] ? amb[j] : a;
    }
    la[3] = 1.0f;
}

float shader_map_bias(const RMat *r, int t) {
    int k;
    if (!r || t < 0 || t >= RS_COUNT || r->stage[t] < 0) return 0.0f;
    k = r->stage[t] - r->first;
    return k >= 0 && k < 8 ? r->bias[k] : 0.0f;
}

void shaders_omni(int on) {
    g_omni_scene = on != 0;
}

int shader_omni_used(const RMat *r, int omni, int lights) {
    return omni && r->prog_omni >= 0 && r->prog_omni < g_prog_count && g_progs[r->prog_omni].ok && (r->omni_always || lights > 0);
}

/* ---- the engine's generated maps (stage types 9 and 14) ---- A stage of type SpecularPowerMap takes the map
   "SPECPOWER<power %.1f>": 1024 x 1, texel i = (byte)(int)(256 x (i / 1024)^power) in its four channels, one per power;
   a Normalizer stage the cube "CUBENORMALIZER", 16 x 16, each texel 0.5 x (its direction normalized) + 0.5
   (D3DXFillCubeTexture), one for all. The port's programs compute both directly; a mod's shader (a ps.1.x one's
   texdp3tex, texm3x3...) reads the maps. Made at their first use, kept. */
#define SPEC_MAPS 64
static struct {
    char key[16];
    unsigned tex;
} g_spec_maps[SPEC_MAPS];
static int g_spec_map_n;
static unsigned g_normalizer;

static unsigned spec_power_map(float power) {
    char key[16];
    int i;
    uint8_t *rgba;
    snprintf(key, sizeof(key), "%.1f", (double)power);
    for (i = 0; i < g_spec_map_n; i++) {
        if (strcmp(g_spec_maps[i].key, key) == 0) return g_spec_maps[i].tex;
    }
    if (g_spec_map_n >= SPEC_MAPS) return g_spec_maps[SPEC_MAPS - 1].tex;
    rgba = xmalloc(1024 * 4);
    for (i = 0; i < 1024; i++) {
        uint8_t v = (uint8_t)(int)(pow((double)i * 0.0009765625, (double)power) * 256.0);
        rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = rgba[i * 4 + 3] = v;
    }
    str_copy(g_spec_maps[g_spec_map_n].key, sizeof(g_spec_maps[0].key), key);
    g_spec_maps[g_spec_map_n].tex = gfx_tex_rgba(rgba, 1024, 1, 0).tex;
    free(rgba);
    return g_spec_maps[g_spec_map_n++].tex;
}

static unsigned normalizer_map(void) {
    if (!g_normalizer) {
        /* A DDS cube in memory (A8R8G8B8, faces +X -X +Y -Y +Z -Z, Direct3D's face directions at the texel centres). */
        enum { S = 16 };
        size_t size = 128 + 6 * S * S * 4;
        uint8_t *d = xmalloc(size), *px = d + 128;
        int f, x, y;
        memset(d, 0, 128);
        memcpy(d, "DDS ", 4);
        d[4] = 124;
        d[8] = 0x07, d[9] = 0x10;  /* caps, height, width, pixel format */
        d[12] = S, d[16] = S;
        d[76] = 32;
        d[80] = 0x41;              /* RGB with alpha */
        d[88] = 32;
        d[92 + 2] = 0xFF;          /* red mask 0x00FF0000 */
        d[96 + 1] = 0xFF;          /* green 0x0000FF00 */
        d[100] = 0xFF;             /* blue 0x000000FF */
        d[104 + 3] = 0xFF;         /* alpha 0xFF000000 */
        d[108] = 0x08, d[109] = 0x10;
        d[113] = 0xFE;             /* cube map, its six faces */
        for (f = 0; f < 6; f++) {
            for (y = 0; y < S; y++) {
                for (x = 0; x < S; x++, px += 4) {
                    float u = 2.0f * ((float)x + 0.5f) / S - 1.0f, v = 2.0f * ((float)y + 0.5f) / S - 1.0f, n[3], l;
                    int k;
                    switch (f) {
                    case 0: n[0] = 1, n[1] = -v, n[2] = -u; break;
                    case 1: n[0] = -1, n[1] = -v, n[2] = u; break;
                    case 2: n[0] = u, n[1] = 1, n[2] = v; break;
                    case 3: n[0] = u, n[1] = -1, n[2] = -v; break;
                    case 4: n[0] = u, n[1] = -v, n[2] = 1; break;
                    default: n[0] = -u, n[1] = -v, n[2] = -1; break;
                    }
                    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    for (k = 0; k < 3; k++) {
                        float c = (n[k] / l + 1.0f) * 0.5f;
                        /* bytes b g r a */
                        px[2 - k] = (uint8_t)(c * 255.0f + 0.5f);
                    }
                    px[3] = 255;
                }
            }
        }
        g_normalizer = gfx_tex_cube(d, size);
        free(d);
    }
    return g_normalizer;
}

int shader_bind(const RMat *r, const unsigned tex[RS_COUNT], const float tint[4], int bright) {
    return shader_bind_lit(r, tex, tint, bright, 0, 0);
}

/* shader_bind_skin's call of shader_bind_lit: the material's program with skin. */
static int g_bind_skin;
/* shader_car_draw: the materials bound are a car's (~Rain Car Shelter, GfxMatParams.car). */
static int g_car_draw;

void shader_car_draw(int on) {
    g_car_draw = on != 0;
}

/* shader_road_draw: the track's material bound next is a road of its TDF (~Wet Track Look, GfxMatParams.road). */
static int g_road_draw;
/* ~Rain Car Wetness on a backend that draws it (read once: -1 not yet): a mod's program then gives the backend the
   view's frame and its model-view too, for the rain drawn over its draws of a car's part (gfx.h gfx_prog_reads_rain
   2); its own shader reads its registers (hlsl_material, hlsl_modelview) */
static int g_rain_over = -1;

static int rain_over_on(void) {
    if (g_rain_over < 0) g_rain_over = port_on(PORT_RAIN_CAR_WET) && gfx_rain_able();
    return g_rain_over;
}

void shader_road_draw(int on) {
    g_road_draw = on != 0;
}

/* ~Depth Push (PORTING "Large scenes"): the track's material bound next has its depth taken (1 + k) times farther. */
static float g_depth_push;

void shader_depth_push(float k) {
    g_depth_push = k > 0.0f && port_on(PORT_DEPTH_PUSH) ? k : 0.0f;
}

/* The view's frame for a program, pushed: a perspective view's depth is A + B / d (B: the projection's [3][2]);
   B / (1 + k) gives a point the depth of one (1 + k) times farther, its place, light and fog kept. Parallel: none. */
static void prog_frame(Prog *p) {
    GfxFrameParams fp;
    if (p->serial == g_serial && p->push == g_depth_push) return;
    p->serial = g_serial;
    p->push = g_depth_push;
    fp = g_fp;
    if (g_depth_push > 0.0f && fp.proj[11] != 0.0f) fp.proj[14] /= 1.0f + g_depth_push;
    gfx_prog_frame(p->gp, &fp);
}

int shader_program_of(int prog) {
    return prog >= 0 && prog < g_prog_count && g_progs[prog].ok ? g_progs[prog].holder : -1;
}

int shader_bind_lit(const RMat *r, const unsigned tex[RS_COUNT], const float tint[4], int bright, int omni, const OmniList *list) {
    Prog *p;
    int t, j, n = 0, units[16], prog = g_bind_skin ? r->prog_skin : r->prog, lit = !g_bind_skin && shader_omni_used(r, omni, list ? list->n : 0);
    unsigned maps[16];
    float bias[16];
    uint8_t addr[16];
    if (prog < 0 || prog >= g_prog_count || !g_progs[prog].ok) {
        shader_unbind();
        return 0;
    }
    /* The scene's omni lights (spec_eclairage 3, 4): the material's program with them, and its object's list. */
    if (lit) prog = r->prog_omni;
    if (!g_map_white) {
        g_map_white = gfx_prog_default_map(GFX_MAP_WHITE);
        g_map_flat = gfx_prog_default_map(GFX_MAP_FLAT);
        g_map_black = gfx_prog_default_map(GFX_MAP_BLACK);
    }
    p = &g_progs[prog];
    if (g_bound != prog) {
        gfx_prog_use(p->gp);
        g_bound = prog;
    }
    if (p->mod) {
        if (p->serial != g_serial) {
            /* ~Rain Car Wetness: the view's frame to the backend too (rain_over_on) */
            if (rain_over_on()) gfx_prog_frame(p->gp, &g_fp);
            p->serial = g_serial;
        }
        /* A fading part (a cooling disc glow) is not cut by its test. */
        hlsl_material(p->gp, r, &g_frame, bright, g_fog_on, !r->test || (tint && tint[3] < 1.0f) ? 0.0f : r->ref);
        /* The omni registers when its vertex constants ask for them (spec_eclairage 3). */
        hlsl_omni(p->gp, p->mod->def, omni, list && list->n > 0 ? list : 0);
    } else {
        GfxMatParams m;
        float mo[GFX_MOTION_ROWS][4]; /* a moving material's rows (m.mo), written only for it */
        memset(&m, 0, sizeof(m));
        prog_frame(p);
        shader_light_block(r, &g_frame, bright, m.amb, m.dif, m.spc);
        if (port_on(PORT_DIRECTIONAL_LIGHT) || port_on(PORT_AMBIENT_OCCLUSION)) shader_light_scene_part(r, &g_frame, bright, m.amb, m.la);
        m.kk = r->k;
        m.kz = r->kz;
        /* A fading part (a cooling disc glow) is not cut by its test. */
        m.ref = tint && tint[3] < 1.0f ? 0.0f : r->ref;
        for (j = 0; j < 4; j++) m.tint[j] = tint ? tint[j] : 1.0f;
        if (lit) omni_params(list, &m);
        m.car = g_car_draw && !g_bind_skin ? 1.0f : 0.0f;
        m.road = g_road_draw && !g_bind_skin ? 1.0f : 0.0f;
        if (p->key.f.motion) {
            motion_rows(r->motion_id, g_frame.view, mo);
            m.mo = (const float(*)[4])mo;
        }
        gfx_prog_material(p->gp, &m);
    }
    for (t = 0; t < RS_COUNT; t++) {
        /* A mod shader reads stage N of the level on sampler sN. */
        int unit = p->mod ? (r->stage[t] >= 0 ? r->stage[t] - r->first : -1) : p->unit[t];
        if (unit < 0 || unit >= (p->mod ? 8 : RS_COUNT)) continue;
        units[n] = unit;
        maps[n] = tex[t] ? tex[t] : (t == RS_CUBE ? g_map_black : t == RS_BUMP ? g_map_flat : g_map_white);
        /* Its stage's level bias (spec_materiaux_textures 5); a mod's sampler sN reads stage N of the level, with the
           block's addressing of sN (SamplerState, spec_shaders 1.3, point 5). The port's families keep their maps'
           own: the core blocks' only Clamp samplers of materials are the DX8 specular power map (stage 3 of the
           L1...Spec blocks, the engine's own map), which the families compute. */
        bias[n] = p->mod ? (unit < 8 ? r->bias[unit] : 0.0f) : shader_map_bias(r, t);
        addr[n] = p->mod && unit < 8 ? r->addr[unit] : 0;
        n++;
    }
    if (p->mod) {
        /* The engine's own maps for a SpecularPowerMap or Normalizer stage, on the sampler of its rank. */
        int k;
        for (k = 0; k < 8 && n < 8; k++) {
            unsigned g = r->stype[k] == 9 ? spec_power_map(r->power) : r->stype[k] == 14 ? normalizer_map() : 0;
            if (!g) continue;
            units[n] = k;
            maps[n] = g;
            bias[n] = r->bias[k];
            addr[n] = r->addr[k];
            n++;
        }
    }
    gfx_prog_maps(units, maps, bias, addr, n);
    g_bound_mat = r;
    return 1;
}

/* The sun's cascades being drawn (shader_caster_pass): a mod's program is given its model-view too (the backend draws
   its depth from it, its registers unused). */
static int g_caster;

void shader_caster_pass(int on) {
    g_caster = on;
}

void shader_modelview(const float mv[16]) {
    Prog *p;
    if (g_bound < 0) return;
    p = &g_progs[g_bound];
    if (p->mod) {
        hlsl_modelview(p->gp, mv, &g_frame);
        /* (a caster's depth, the rain drawn over its draw: rain_over_on) */
        if (g_caster || rain_over_on()) gfx_prog_modelview(p->gp, mv);
    } else {
        gfx_prog_modelview(p->gp, mv);
    }
}

/* The layout of a material's vertices (rvert_write) from byte `base`; pk: packed. */
static void layout_of(const RMat *r, size_t base, int pk, GfxLayout *l) {
    int k, at = pk ? 20 : 28;
    l->stride = at + 8 * r->uv_sets + (r->tangents ? (pk ? 8 : 24) : 0);
    l->packed = pk;
    l->off[0] = base;
    l->off[1] = base + 12;
    l->off[2] = base + (pk ? 16 : 24);
    for (k = 0; k < 4; k++) l->off[3 + k] = base + (size_t)at + (size_t)k * 8;
    l->off[7] = base + (size_t)at + (size_t)r->uv_sets * 8;
    l->off[8] = l->off[7] + (pk ? 4 : 12);
    l->present = 7u;
    for (k = 0; k < 4 && k < r->uv_sets; k++) l->present |= 1u << (3 + k);
    if (r->tangents) l->present |= (1u << 7) | (1u << 8);
}

/* The same followed by the joints and their weights (a program with skin: shader_arrays_skin). */
static void layout_skin_of(const RMat *r, size_t base, GfxLayout *l) {
    layout_of(r, base, rvert_packed(r), l);
    l->off[9] = base + (size_t)l->stride;
    l->off[10] = l->off[9] + 4;
    l->stride += 8;
    l->present |= (1u << 9) | (1u << 10);
}

/* A material's pipelines prepared while it loads (gfx_prog_prepare; PORTING_PC "Every pipeline prepared at the load"):
   its program and its program with omni lights, its layout and its own blending (track_draw.c's), the first visit of a
   track or of the rain included. */
static int proj_program(const RMat *r);

static void material_prepare(const RMat *r) {
    GfxLayout l;
    int src = r->blend ? gfx_blend_from_file(r->src) : 0, dst = r->blend ? gfx_blend_from_file(r->dst) : 0, pj;
    if (r->prog < 0 || r->prog >= g_prog_count || !g_progs[r->prog].ok) return;
    layout_of(r, 0, rvert_packed(r), &l);
    if (!gfx_prog_prepare(g_progs[r->prog].gp, &l, r->blend != 0, src, dst)) return;
    if (r->prog_omni >= 0 && r->prog_omni < g_prog_count && g_progs[r->prog_omni].ok)
        gfx_prog_prepare(g_progs[r->prog_omni].gp, &l, r->blend != 0, src, dst);
    /* its headlights' projection as a light (~Beam Light): added over it, by its alpha when it is blended
       (lights.c lights_receiver_blend) */
    pj = port_value(PORT_BEAM_LIGHT) > 0.0f && !(glview_compat_flags() & GLVIEW_COMPAT_SHADERS) ? proj_program(r) : -1;
    if (pj >= 0) {
        gfx_prog_prepare(g_progs[pj].gp, &l, 1, GFX_ONE, GFX_ONE);
        gfx_prog_prepare(g_progs[pj].gp, &l, 1, GFX_SRC_ALPHA, GFX_ONE);
    }
}

void shader_arrays(const RMat *r, size_t base) {
    GfxLayout l;
    if (g_bound < 0) return;
    layout_of(r, base, rvert_packed(r), &l);
    gfx_prog_arrays(g_progs[g_bound].gp, &l);
}

/* ---- the port's animated pit crew (crew.h): the materials' programs with skin ---- */

int shader_skin_ready(RMat *r) {
    ProgKey key;
    char what[96];
    if (r->prog_skin >= 0) return 1;
    if (r->prog < 0 || r->prog >= g_prog_count || !g_progs[r->prog].ok || g_progs[r->prog].key.mod >= 0) return 0;
    key = g_progs[r->prog].key;
    key.skin = 1;
    snprintf(what, sizeof(what), "pit crew, skin");
    r->prog_skin = program_for(&key, what);
    if (r->prog_skin >= 0) {
        GfxLayout l;
        layout_skin_of(r, 0, &l);
        gfx_prog_prepare(g_progs[r->prog_skin].gp, &l, r->blend != 0, r->blend ? gfx_blend_from_file(r->src) : 0,
                         r->blend ? gfx_blend_from_file(r->dst) : 0);
    }
    return r->prog_skin >= 0;
}

int shader_bind_skin(const RMat *r, const unsigned tex[RS_COUNT], const float tint[4]) {
    int ok;
    if (r->prog_skin < 0) return 0;
    g_bind_skin = 1;
    ok = shader_bind_lit(r, tex, tint, 0, 0, 0);
    g_bind_skin = 0;
    return ok;
}

void shader_arrays_skin(const RMat *r, size_t base) {
    GfxLayout l;
    if (g_bound < 0) return;
    layout_skin_of(r, base, &l);
    gfx_prog_arrays(g_progs[g_bound].gp, &l);
}

void shader_bones(const float *rows, int n) {
    if (g_bound < 0 || !g_progs[g_bound].key.skin) return;
    gfx_prog_bones(g_progs[g_bound].gp, rows, n);
}

/* ---- the effects' programs (spec_effets 2.3, spec_effets_restants 6; particles.c) ----
   The family of our unlit programs with one map (the materials' generator, so that the effects take the path the
   scene's materials take): the map times the vertex colour, times a factor tint (a shaded effect's light, 1 under
   NoShade; a common alpha). A shaded system is the game's L0NONDIRECTIONALT0, whose vertex shader writes the linear fog
   on the radial distance; a NoShade one is L0NOLIGHTING, the engine's fixed-function shader, whose fog is Direct3D's own:
   per vertex on the eye depth, with the scene's mode (spec_shaders_restes 3, point 5, and 4.6): two programs. Matrices
   and fog are the frame's (shader_frame). Their vertices are the materials' layout with one uv pair: 28 bytes (position,
   normal bytes, colour bytes b g r a, uv floats). */
static RMat g_fx_mat[2];
static int g_fx_state = -1;

static int effect_program(int fogz) {
    ProgKey k;
    int i, prog = -1;
    memset(&k, 0, sizeof(k));
    for (i = 0; i < RS_COUNT; i++) k.uv[i] = -1;
    k.f.light = 0;
    k.f.form = SH_UNLIT;
    k.f.combo[0] = '0';
    k.f.fogz = (uint8_t)fogz;
    k.uv[RS_T0] = 0;
    k.uv_sets = 1;
    k.has_tex[RS_T0] = 1;
    k.mod = -1;
    /* A program of the same family already made for the scene's materials is taken as it is (one program less). */
    for (i = 0; i < g_prog_count && prog < 0; i++) {
        if (g_progs[i].ok && memcmp(&g_progs[i].key, &k, sizeof(k)) == 0) prog = i;
    }
    if (prog < 0) prog = program_for(&k, fogz ? "effects (NoShade)" : "effects");
    return prog;
}

int shader_effect_ready(void) {
    int i, j, prog[2];
    if (g_fx_state >= 0) return g_fx_state;
    prog[0] = effect_program(0);
    prog[1] = effect_program(1);
    {
        char line[120];
        snprintf(line, sizeof(line), "shaders: the effects draw with programs %d (shaded) and %d (NoShade)", prog[0], prog[1]);
        shaders_log(line);
    }
    for (j = 0; j < 2; j++) {
        RMat *m = &g_fx_mat[j];
        memset(m, 0, sizeof(*m));
        m->prog = prog[j];
        m->uv_sets = 1;
        m->base_uv = 0;
        m->src = 5;
        m->dst = 6;
        m->blend = 1;
        m->kz = 1.0f;
        for (i = 0; i < RS_COUNT; i++) m->stage[i] = -1;
        m->stage[RS_T0] = 0;
        for (i = 0; i < 4; i++) m->amb[i] = m->dif[i] = 1.0f;
    }
    g_fx_state = prog[0] >= 0 && prog[1] >= 0;
    return g_fx_state;
}

static int g_fx_bound;

int shader_effect_bind(unsigned tex, const float tint[4], int noshade) {
    unsigned t[RS_COUNT];
    if (!shader_effect_ready()) return 0;
    memset(t, 0, sizeof(t));
    t[RS_T0] = tex;
    g_fx_bound = noshade ? 1 : 0;
    if (!shader_bind(&g_fx_mat[g_fx_bound], t, tint, 1)) return 0;
    shader_modelview(g_frame.view);
    return 1;
}

void shader_effect_arrays(size_t base) {
    /* The effects' vertices are packed on every machine (particles.c's FxVert). */
    GfxLayout l;
    if (g_fx_state <= 0 || g_bound < 0) return;
    layout_of(&g_fx_mat[g_fx_bound], base, 1, &l);
    gfx_prog_arrays(g_progs[g_bound].gp, &l);
}

void shader_unbind(void) {
    gfx_prog_unbind(g_bound >= 0);
    g_bound = -1;
    g_bound_mat = 0;
}

/* ---- the headlights' projection (spec_phares 6.5; lights.c) ----
   One program of the family f.proj for each vertex layout a receiver can have (its uv pairs, its tangents) and for its
   alpha test: made the first time a material of that layout is resolved (load time), so that switching the headlights
   on never compiles. Its frame block holds the view's projection with the projectors' depth planes (shader_proj_frame);
   its own block, the projector (GfxProjParams). With the port's choice ~Beam Light the programs are the beam as a light
   (GfxProgFeat.proj 2, shader_proj_light_text). */
static int g_proj_prog[2][4][2][2]; /* program index + 1, -1 refused, 0 not made yet */
static GfxFrameParams g_proj_fp;
static unsigned g_proj_serial = 1;

static int proj_program(const RMat *r) {
    int us = r->uv_sets < 1 ? 1 : r->uv_sets > 4 ? 4 : r->uv_sets, tg = r->tangents ? 1 : 0, ts = r->test ? 1 : 0;
    int light = port_value(PORT_BEAM_LIGHT) > 0.0f;
    int *slot = &g_proj_prog[light][us - 1][tg][ts];
    if (!*slot) {
        ProgKey k;
        int i, p;
        memset(&k, 0, sizeof(k));
        for (i = 0; i < RS_COUNT; i++) k.uv[i] = -1;
        k.f.proj = (uint8_t)(light ? 2 : 1);
        k.uv[RS_T0] = 0;
        k.uv_sets = (uint8_t)us;
        k.tangents = (uint8_t)tg;
        k.test = (uint8_t)ts;
        k.has_tex[RS_T0] = k.has_tex[RS_T1] = 1;
        k.mod = -1;
        p = program_for(&k, light ? "headlight beam light" : "headlight projection");
        *slot = p >= 0 ? p + 1 : -1;
    }
    return *slot > 0 ? *slot - 1 : -1;
}

/* The beam as a light (~Beam Light, GfxProgFeat.proj 2; lights.c, PORTING "Headlight beams as light (port choice)"):
   the stencil is the projector's picture where the game's camera puts it, as ~Beam Light's smooth copy
   (spin_projectors.c beam_stencil: its brightness low-passed and held to 1 from 0.3 up; lamp2.w 1), else the picture
   itself, its brightness held here (lamp2.w 0): the mod's shape and its soft edges, not its painted fall. Each of the
   car's two lamps (lamp, lamp2: each side's) lights the point by itself, with the picture moved across to its own place
   (its offset from the pair's middle, in the picture's coordinates: fwd.w, col.w for lamp, the opposite for lamp2): col
   x its stencil x the dipped beam's vertical profile (by the tangent of the point's drop under that lamp's horizontal:
   the hot spot's tangent in lamp.w, the glare share above the cut-off in up.w, gone 4 degrees above the horizontal) /
   its d^2, nothing behind that lamp (a soft edge from its side, fwd), times its N.l; added: the receiver's base map x
   its material's diffuse x (1 - exp(-the two lamps' light)), the eye's response (linear for a faint light, the
   surface's own colour at the most, as the full day shows it), times the scene's fog fraction. The gloss: the specular
   the receiver's material gives the sun (the game's Blinn term of its program, shader_pixel_body: pow(|N.H|, its power)
   x its specular colour, x its specular map where its program reads one), given each lamp's light on the surface
   instead of the sun's colour (its light x N.l, as the diffuse's: nothing from a lamp behind the surface or at a
   grazing angle; H the half vector between that lamp and the eye), through the same response: its specular colour x its
   map x (1 - exp(-the two lamps' lobes)) x the fog fraction; fSpc 0 for a material whose program has no specular, or a
   receiver without the gloss (shader_proj_bind's gloss 0: a car's inside). The backend reads the stencil through
   PROJ_T1(uv), the specular map through PROJ_SPEC(uv) at the varying vS, the block's fSpc. */
#define PROJ_LAMP_TEXT(i, L, S)                                                                                           \
    " float4 t1" #i " = PROJ_T1(vA.xy " S " float2(fFwd.w, fCol.w));\n"                                                    \
    " float st" #i " = lerp(smoothstep(0.0, 0.3, max(t1" #i ".r, max(t1" #i ".g, t1" #i ".b))), t1" #i ".r, fLamp2.w);\n"   \
    " float3 lv" #i " = " L ".xyz - vP;\n"                                                                                \
    " float d2" #i " = max(dot(lv" #i ", lv" #i "), 0.04);\n"                                                             \
    " float3 bL" #i " = lv" #i " * rsqrt(d2" #i ");\n"                                                                    \
    " float dr" #i " = dot(lv" #i ", fUp.xyz);\n"                                                                         \
    " float tn" #i " = dr" #i " * rsqrt(max(d2" #i " - dr" #i " * dr" #i ", 1e-4));\n"                                     \
    " float vp" #i " = lerp(fUp.w * (1.0 - smoothstep(0.0, 0.07, -tn" #i ")), 1.0, smoothstep(0.0, 0.67 * fLamp.w, tn" #i \
    ")) * min(1.0, fLamp.w / max(tn" #i ", fLamp.w));\n"                                                                  \
    " float3 bE" #i " = fCol.rgb * (st" #i " * vp" #i " / d2" #i ") * smoothstep(0.0, 0.3, -dot(bL" #i ", fFwd.xyz));\n"
size_t shader_proj_light_text(char *out, size_t cap) {
    static const char k_text[] =
        PROJ_LAMP_TEXT(0, "fLamp", "+")
        PROJ_LAMP_TEXT(1, "fLamp2", "-")
        " float3 bN = normalize(vN);\n"
        " float3 bS = bE0 * saturate(dot(bN, bL0)) + bE1 * saturate(dot(bN, bL1));\n"
        " float4 o = float4(t0.rgb * fAlb.rgb * (float3(1.0, 1.0, 1.0) - exp(-bS)) * vF, t0.a * fA);\n"
        " if (fSpc.r + fSpc.g + fSpc.b > 0.0) {\n"
        "  float3 bV = normalize(-vP);\n"
        "  float3 bH0 = (bL0 + bV) * rsqrt(max(dot(bL0 + bV, bL0 + bV), 1e-8));\n"
        "  float3 bH1 = (bL1 + bV) * rsqrt(max(dot(bL1 + bV, bL1 + bV), 1e-8));\n"
        "  float3 bG = bE0 * (saturate(dot(bN, bL0)) * pow(abs(dot(bN, bH0)), fSpc.a)) +\n"
        "              bE1 * (saturate(dot(bN, bL1)) * pow(abs(dot(bN, bH1)), fSpc.a));\n"
        "  o.rgb = o.rgb + fSpc.rgb * PROJ_SPEC(vS).rgb * (float3(1.0, 1.0, 1.0) - exp(-bG)) * vF;\n"
        " }\n";
    size_t n = sizeof(k_text) - 1;
    if (!out || !cap) return 0;
    if (n >= cap) n = cap - 1;
    memcpy(out, k_text, n);
    out[n] = 0;
    return n;
}

void shader_proj_ready(const RMat *r) {
    if (!(glview_compat_flags() & GLVIEW_COMPAT_SHADERS)) proj_program(r);
}

void shader_proj_frame(const float proj[16]) {
    /* The view's frame block (its fog, its eye -> world rows: the beam as a light reads them) with the projectors'
       projection; the game's projection reads the projection only. */
    g_proj_fp = g_fp;
    memcpy(g_proj_fp.proj, proj, sizeof(g_proj_fp.proj));
    g_proj_serial++;
}

int shader_proj_bind(const RMat *r, unsigned base, unsigned spec, int gloss, unsigned ptex, const GfxProjParams *pp) {
    static unsigned served[PROG_MAX];
    int i = proj_program(r), units[3], n = 2, glossy = 0;
    unsigned maps[3];
    float bias[3];
    Prog *p;
    /* A material that moves (track_motion.h) takes no projection: drawn again still, it would float off it. */
    if (i < 0 || r->motion) return 0;
    if (!g_map_white) {
        g_map_white = gfx_prog_default_map(GFX_MAP_WHITE);
        g_map_flat = gfx_prog_default_map(GFX_MAP_FLAT);
        g_map_black = gfx_prog_default_map(GFX_MAP_BLACK);
    }
    p = &g_progs[i];
    if (g_bound != i) {
        gfx_prog_use(p->gp);
        g_bound = i;
    }
    if (served[i] != g_proj_serial) {
        gfx_prog_frame(p->gp, &g_proj_fp);
        served[i] = g_proj_serial;
    }
    {
        /* The receiver's material diffuse, its share of a light it reflects (the beam as a light; 0..1). Its gloss: the
           specular its own program gives the sun (shader_pixel_body: a lit family with the Blinn term, DX9 or DX8, or
           Direct3D's specular per vertex of DX7), its specular colour (0..1) and power, its specular map where that
           program reads one (at the same uv pair); none for a material whose program has no specular. */
        GfxProjParams q = *pp;
        const Prog *mp = r->prog >= 0 && r->prog < g_prog_count && g_progs[r->prog].ok ? &g_progs[r->prog] : 0;
        int c;
        for (c = 0; c < 3; c++) q.dif[c] = r->dif[c] < 0.0f ? 0.0f : r->dif[c] > 1.0f ? 1.0f : r->dif[c];
        q.dif[3] = 1.0f;
        memset(q.spc, 0, sizeof(q.spc));
        q.spec_uv = 0.0f;
        if (gloss && p->key.f.proj == 2 && mp && ((mp->key.f.light == 2 && mp->key.f.spec) || (mp->key.f.light == 1 && mp->key.f.vspec))) {
            glossy = 1;
            for (c = 0; c < 3; c++) q.spc[c] = r->spc[c] < 0.0f ? 0.0f : r->spc[c] > 1.0f ? 1.0f : r->spc[c];
            q.spc[3] = r->power;
            if (mp->key.f.spec == 2 && mp->key.uv[RS_SPEC] >= 0 && spec) {
                glossy = 2;
                q.spec_uv = (float)mp->key.uv[RS_SPEC];
            }
        }
        gfx_prog_projector(p->gp, &q);
    }
    /* The receiver's base map with its stage's level bias, the projected map with none (spec_materiaux_textures 5); the
       beam as a light's specular map with its stage's (white without one). */
    units[0] = p->unit[RS_T0] >= 0 ? p->unit[RS_T0] : 0;
    units[1] = p->unit[RS_T1] >= 0 ? p->unit[RS_T1] : 1;
    maps[0] = base ? base : g_map_white;
    maps[1] = ptex ? ptex : g_map_black;
    bias[0] = shader_map_bias(r, RS_T0);
    bias[1] = 0.0f;
    if (p->key.f.proj == 2 && p->unit[RS_SPEC] >= 0) {
        units[2] = p->unit[RS_SPEC];
        maps[2] = glossy == 2 ? spec : g_map_white;
        bias[2] = glossy == 2 ? shader_map_bias(r, RS_SPEC) : 0.0f;
        n = 3;
    }
    gfx_prog_maps(units, maps, bias, 0, n);
    g_bound_mat = r;
    return 1;
}

/* ---- the shadows' projection (spec_ombres 6.4, 6.5; shadows.c) ----
   Four programs at most (with or without the blot, with or without the blur): only the position of a vertex is read,
   so one program takes every receiver's layout (the arrays are the receiver's own, shader_arrays). */
static int g_shadow_prog[2][2]; /* program index + 1, -1 refused, 0 not made yet */
static GfxFrameParams g_shadow_fp;
static unsigned g_shadow_serial = 1;

static int shadow_program(int blot, int blur) {
    int *slot = &g_shadow_prog[blot ? 1 : 0][blur ? 1 : 0];
    if (!*slot) {
        ProgKey k;
        int i, p;
        memset(&k, 0, sizeof(k));
        for (i = 0; i < RS_COUNT; i++) k.uv[i] = -1;
        k.f.shadow = blot ? 2 : 1;
        k.f.blur = blur ? 1 : 0;
        k.uv_sets = 1;
        k.has_tex[RS_T0] = 1;
        if (blot) k.has_tex[RS_T1] = 1;
        k.mod = -1;
        p = program_for(&k, blot ? (blur ? "shadow projection, blot, blur" : "shadow projection, blot")
                                 : (blur ? "shadow projection, blur" : "shadow projection"));
        *slot = p >= 0 ? p + 1 : -1;
    }
    return *slot > 0 ? *slot - 1 : -1;
}

int shader_shadow_ready(int blot, int blur) {
    if (glview_compat_flags() & GLVIEW_COMPAT_SHADERS) return 0;
    return shadow_program(blot, blur) >= 0;
}

void shader_shadow_frame(const float proj[16], const float fog[4], const float fog_color[3]) {
    memset(&g_shadow_fp, 0, sizeof(g_shadow_fp));
    memcpy(g_shadow_fp.proj, proj, sizeof(g_shadow_fp.proj));
    memcpy(g_shadow_fp.fog, fog, sizeof(g_shadow_fp.fog));
    memcpy(g_shadow_fp.fog_color, fog_color, 3 * sizeof(float));
    g_shadow_fp.fog_color[3] = 1.0f;
    g_shadow_serial++;
}

int shader_shadow_bind(int blot, int blur, unsigned map, unsigned blot_tex, const GfxShadowParams *sp) {
    static unsigned served[PROG_MAX];
    int i, units[2] = {0, 1};
    unsigned maps[2];
    Prog *p;
    if (glview_compat_flags() & GLVIEW_COMPAT_SHADERS) return 0;
    i = shadow_program(blot, blur);
    if (i < 0) return 0;
    if (!g_map_white) {
        g_map_white = gfx_prog_default_map(GFX_MAP_WHITE);
        g_map_flat = gfx_prog_default_map(GFX_MAP_FLAT);
        g_map_black = gfx_prog_default_map(GFX_MAP_BLACK);
    }
    p = &g_progs[i];
    if (g_bound != i) {
        gfx_prog_use(p->gp);
        g_bound = i;
    }
    if (served[i] != g_shadow_serial) {
        gfx_prog_frame(p->gp, &g_shadow_fp);
        served[i] = g_shadow_serial;
    }
    gfx_prog_shadow(p->gp, sp);
    maps[0] = map ? map : g_map_black;
    maps[1] = blot_tex ? blot_tex : g_map_black;
    {
        /* The shadow's maps have no stage of a material: no level bias (spec_materiaux_textures 5). */
        static const float no_bias[2] = {0.0f, 0.0f};
        gfx_prog_maps(units, maps, no_bias, 0, blot ? 2 : 1);
    }
    g_bound_mat = 0;
    return 1;
}

/* ---- the port's dynamic sky (sky.h; gfx.h GfxProgFeat.sky) ----
   One program: only the dome's vertex position is read (the arrays are the dome's own material's, shader_arrays), the
   frame's block as the materials', the sky's own block, the noise atlas on T0. Made at the load of a track when
   ~Dynamic Sky is on; the Vita's backend makes none (the game's sky stays). Kind 8, the light sky (~Light Sky), the
   same with its table on T0: the one the Vita's backend makes. */
#define SKY_KINDS 16
static int g_sky_prog[SKY_KINDS]; /* each kind's program index + 1, -1 refused, 0 not made yet */

static int sky_program(int kind) {
    static const char *const k_what[SKY_KINDS] = {"", "dynamic sky", "clouds' shadow map", "drops on the screen", "rain", "splashes and spray",
                                                  "beams in the air", "splashes' veil", "light sky", "drops on the lens", "drops on the mirror",
                                                  "drops leaving the cars", "splashes at half definition",
                                                  "splashes' veil at half definition", "splashes' half picture laid over the view",
                                                  "dynamic sky's picture laid over the view"};
    if (kind < 1 || kind >= SKY_KINDS) return -1;
    if (!g_sky_prog[kind]) {
        ProgKey k;
        int i, p;
        memset(&k, 0, sizeof(k));
        for (i = 0; i < RS_COUNT; i++) k.uv[i] = -1;
        k.f.sky = (uint8_t)kind;
        /* the splashes' quads carry their numbers in four uv pairs (splash.c) */
        k.uv_sets = kind == 5 || kind == 12 ? 4 : 1;
        k.has_tex[RS_T0] = 1;
        k.mod = -1;
        p = program_for(&k, k_what[kind]);
        g_sky_prog[kind] = p >= 0 ? p + 1 : -1;
    }
    return g_sky_prog[kind] > 0 ? g_sky_prog[kind] - 1 : -1;
}

int shader_sky_kind_ready(int kind) {
    if (glview_compat_flags() & GLVIEW_COMPAT_SHADERS) return 0;
    return sky_program(kind) >= 0;
}

void shaders_effects_prepare(void) {
    /* the effects drawn in the world: the rain, the splashes and spray, the beams in the air, the veil, the drops on
       the lens and the mirror, the drops leaving the cars; with ~Rain Splash Definition 2 or ~Rain Splash One Sample the
       splashes and their veil in a picture of their own and that picture laid over the view (premultiplied: one, one
       less the alpha) */
    static const int kinds[] = {4, 5, 6, 7, 9, 10, 11, 12, 13, 14};
    static const int blends[4][2] = {{GFX_SRC_ALPHA, GFX_INV_SRC_ALPHA}, {GFX_SRC_ALPHA, GFX_ONE}, {GFX_ONE, GFX_ONE}, {GFX_ONE, GFX_INV_SRC_ALPHA}};
    GfxLayout l;
    size_t k, b;
    if ((glview_compat_flags() & GLVIEW_COMPAT_SHADERS) || !gfx_prog_prepare(0, 0, 0, 0, 0)) return;
    memset(&l, 0, sizeof(l));
    l.stride = 60;
    l.off[1] = 12;
    l.off[2] = 24;
    for (k = 0; k < 4; k++) l.off[3 + k] = 28 + 8 * k;
    l.present = 0x7Fu;
    for (k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++) {
        int i;
        if (kinds[k] >= 12 && !splash_half_division()) continue;
        i = sky_program(kinds[k]);
        if (i < 0) continue;
        for (b = kinds[k] >= 12 ? 3 : 0; b < (kinds[k] >= 12 ? 4u : 3u); b++) gfx_prog_prepare(g_progs[i].gp, &l, 1, blends[b][0], blends[b][1]);
    }
}

int shader_sky_ready(void) {
    return shader_sky_kind_ready(1);
}

int shader_sky_bind(const GfxSkyParams *sp, unsigned noise) {
    return shader_sky_kind_bind(1, sp, noise);
}

void shader_sky_dome_prepare(int kind, const RMat *r) {
    GfxLayout l;
    int i = sky_program(kind);
    if (i < 0) return;
    layout_of(r, 0, rvert_packed(r), &l);
    gfx_prog_prepare(g_progs[i].gp, &l, 0, 0, 0);
}

void shader_sky_target_prepare(int kind, const GfxLayout *l, int target_flags) {
    int i;
    if (glview_compat_flags() & GLVIEW_COMPAT_SHADERS) return;
    i = sky_program(kind);
    if (i >= 0) gfx_prog_prepare_target(g_progs[i].gp, l, 0, 0, 0, target_flags);
}

int shader_sky_kind_bind(int kind, const GfxSkyParams *sp, unsigned noise) {
    int i, units[1] = {0};
    unsigned maps[1];
    static const float no_bias[1] = {0.0f};
    Prog *p;
    if (glview_compat_flags() & GLVIEW_COMPAT_SHADERS) return 0;
    /* Made at its first use when the programs were let go of since its readiness was asked (~Series Refresh,
       shaders_series_reset: the weather's effects ask once a run), as at a start's first use. */
    i = sky_program(kind);
    if (i < 0 || !noise) return 0;
    p = &g_progs[i];
    if (g_bound != i) {
        gfx_prog_use(p->gp);
        g_bound = i;
    }
    if (p->serial != g_serial) {
        gfx_prog_frame(p->gp, &g_fp);
        p->serial = g_serial;
    }
    gfx_prog_sky(p->gp, sp);
    maps[0] = noise;
    gfx_prog_maps(units, maps, no_bias, 0, 1);
    if ((kind == 1 || kind == 2) && sky_cloud_map_on()) {
        /* ~Sky Cloud Map: the clouds' map on the second unit (SKY_MAP) */
        static const int unit1[1] = {1};
        unsigned m = sky_cloud_map_tex();
        if (m) gfx_prog_maps(unit1, &m, no_bias, 0, 1);
    }
    g_bound_mat = 0;
    return 1;
}

void shader_sky_map1(unsigned tex) {
    static const int unit1[1] = {1};
    static const float no_bias[1] = {0.0f};
    if (g_bound >= 0 && tex) gfx_prog_maps(unit1, &tex, no_bias, 0, 1);
}

void shader_sky_arrays(const GfxLayout *l) {
    if (g_bound >= 0) gfx_prog_arrays(g_progs[g_bound].gp, l);
}

const char *shaders_status(void) {
    /* Kept short: it sits inside the circuit: line, inside race.c's status. Shaders read from the cache (refusals
       included), compiled, written to it, and files of the cache found unusable (only when there are some). */
    static char text[160];
    char cache[96];
    gfx_prog_status(cache, sizeof(cache));
    snprintf(text, sizeof(text), "programs %d (failed %d), compile %.0f ms, %s, level %d", g_prog_count, g_prog_fail,
             (double)g_compile_us / 1000.0, cache, g_level);
    return text;
}

uint64_t shaders_compile_us(void) {
    return g_compile_us;
}

/* ---- a change of series (port choice ~Series Refresh; PORTING "Change of series (port choice)") ---- The game reads
   its shaders once, when its rendering starts (VidMan::Enter, the engine's shader folder set from ShadersDir), after
   the profile's series has applied its ConfigOverrides (PlayerFile::Enter): a series chosen afterwards sets ShadersDir
   again but no shader is read again, and its materials whose blocks the first series' folder did not define fall to
   their lower levels (spec_shaders 1.3). With the port's choice, apps_widgets.c (series_refresh) calls this once
   nothing drawn holds a program any more (the showroom's car and the opponents' models let go of, no track loaded):
   every program made, every mod shader read and every block go, and the next load reads the new series' ShadersDir
   (shaders_init), as a start on it would. */
void shaders_series_reset(char *out, size_t cap) {
    int i, progs = g_prog_count, defs = g_def_count, mods = 0;
    char dir[PATH_CAP];
    if (!g_inited) {
        if (out && cap) snprintf(out, cap, "the shaders not read yet");
        return;
    }
    str_copy(dir, sizeof(dir), g_shaders_dir[0] ? g_shaders_dir : "(none)");
    gfx_prog_use(0);
    g_bound = -1;
    g_bound_mat = 0;
    /* The port's programs: one each; a mod's program is its block's, shared by its keys (mod_program). */
    for (i = 0; i < g_prog_count; i++) {
        if (g_progs[i].gp && g_progs[i].key.mod < 0) gfx_prog_free(g_progs[i].gp);
    }
    memset(g_progs, 0, sizeof(g_progs[0]) * (size_t)g_prog_count);
    g_prog_count = 0;
    g_prog_fail = 0;
    g_compile_us = 0;
    for (i = 0; i < g_mod_count; i++) {
        if (g_mod[i].prog) {
            gfx_prog_free(g_mod[i].prog);
            mods++;
        }
        hlsl_free(g_mod[i].shader);
    }
    free(g_mod);
    g_mod = 0;
    g_mod_count = 0;
    for (i = 0; i < g_def_count; i++) {
        free(g_defs[i]->vs_defs);
        free(g_defs[i]->ps_defs);
        free(g_defs[i]);
    }
    free(g_defs);
    g_defs = 0;
    g_def_count = g_def_cap = 0;
    if (g_core_open) mas_index_free(&g_core);
    memset(&g_core, 0, sizeof(g_core));
    g_core_open = 0;
    g_shaders_dir[0] = 0;
    g_game_dir[0] = 0;
    /* The programs the effects, the beams, the shadows and the sky took (indexes into the table just emptied). */
    g_fx_state = -1;
    g_fx_bound = 0;
    memset(g_fx_mat, 0, sizeof(g_fx_mat));
    memset(g_proj_prog, 0, sizeof(g_proj_prog));
    memset(g_shadow_prog, 0, sizeof(g_shadow_prog));
    memset(g_sky_prog, 0, sizeof(g_sky_prog));
    g_inited = 0;
    if (out && cap)
        snprintf(out, cap, "the shaders of %s let go of (%d blocks, %d programs, %d of them mods' compiled shaders), read again from the new "
                 "series' ShadersDir at the next load", dir, defs, progs + mods, mods);
}
