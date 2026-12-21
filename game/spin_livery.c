/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The cockpit's file and the liveries: the VEH's values, the event's liveries, the team's MAS, the generic slots,
   the HD liveries and the other car's (ghost) set. */
#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "unionfind.h"
#include "vec3.h"

#include "apps.h"
#include "cockpit.h"
#include "crew.h"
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

/* Gauge textures with their size, for the cockpit module; same name rules as material textures. */
GlTex cockpit_load(const char *name, void *ctx) {
    char exts[4][8] = {"", ".dds", ".tga", ".bmp"};
    char base[64];
    char *dot;
    GlTex none = {0, 0, 0};
    int t;
    (void)ctx;
    if (!name || !name[0]) return none;
    str_copy(base, sizeof(base), name);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(exts[0], sizeof(exts[0]), dot);
        *dot = 0;
    }
    for (t = 0; t < 4; t++) {
        char file[112];
        uint8_t *data = 0;
        size_t size = 0;
        snprintf(file, sizeof(file), "%s%s", base, exts[t]);
        if (pull_named(file, &data, &size)) {
            GlTex tex = glview_upload_encoded(file, data, size, 0);
            free(data);
            if (tex.tex) {
                char key[72];
                snprintf(key, sizeof(key), "c:%.68s", file);
                if (!keep_tex(key, tex.tex)) return none;
                return tex;
            }
        }
    }
    return none;
}

int cockpit_read(const char *name, uint8_t **data, size_t *size, void *ctx) {
    (void)ctx;
    return pull_named(name, data, size);
}

static int ends_with(const char *text, const char *suffix) {
    size_t n = text ? strlen(text) : 0;
    size_t s = suffix ? strlen(suffix) : 0;
    return n >= s && strcasecmp(text + n - s, suffix) == 0;
}

/* The last segment of a path, '/' or '\' separated. */
const char *base_name_of(const char *path) {
    const char *b = path;
    const char *p;
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') b = p + 1;
    }
    return b;
}

int generic_slot(const char *material) {
    int i;
    for (i = 0; i < GENERIC_CAR_SLOTS; i++) {
        if (strcasecmp(material, k_generic[i][0]) == 0) {
            return i;
        }
    }
    return -1;
}

/* ---- Liveries (spec_modeles_voiture 6) ---- */

/* A VEH line "Key = value" (blanks allowed around '=', value quoted or up to a // comment), case-insensitive key. */
static int veh_value(const char *line, const char *key, char *out, size_t cap) {
    const char *p = line;
    size_t n = strlen(key), len = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (strncasecmp(p, key, n) != 0) return 0;
    p += n;
    while (*p == ' ' || *p == '\t') p++;
    if (*p != '=') return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') {
        p++;
        while (p[len] && p[len] != '"' && p[len] != '\r' && p[len] != '\n' && len + 1 < cap) {
            out[len] = p[len];
            len++;
        }
    } else {
        while (p[len] && p[len] != '\r' && p[len] != '\n' && !(p[len] == '/' && p[len + 1] == '/') && len + 1 < cap) {
            out[len] = p[len];
            len++;
        }
    }
    while (len > 0 && (out[len - 1] == ' ' || out[len - 1] == '\t')) len--;
    out[len] = 0;
    return 1;
}

/* EventName of the event about to run (the GDB the menu has selected), "" when none. */
const char *current_event(void) {
    static PLAT_THREAD_LOCAL char path[PATH_CAP], event[72];
    const char *gdb = apps_track_path();
    if (!gdb || !gdb[0]) {
        path[0] = event[0] = 0;
        return event;
    }
    if (!str_eq(path, gdb)) {
        uint8_t *text = 0;
        size_t size = 0;
        str_copy(path, sizeof(path), gdb);
        event[0] = 0;
        if (read_file(gdb, &text, &size)) {
            const char *cursor = (char *)text;
            while (*cursor && !event[0]) {
                char line[256];
                cursor = next_line(cursor, line, sizeof(line));
                if (!comment_line(line)) veh_value(line, "EventName", event, sizeof(event));
            }
            free(text);
        }
    }
    return event;
}

/* The livery lines of a VEH: DefaultLivery, PitCrewLivery, the TrackLivery whose track is the event (the first),
   ExtraN and ExtraNTexStage. */
void veh_livery_lines(const char *text, LiverySet *ls, const char *event) {
    const char *cursor = text;
    while (cursor && *cursor) {
        char line[256];
        char value[128];
        int k;
        cursor = next_line(cursor, line, sizeof(line));
        if (comment_line(line)) continue;
        if (!ls->def[0] && veh_value(line, "DefaultLivery", value, sizeof(value))) {
            str_copy(ls->def, sizeof(ls->def), value);
        } else if (!ls->pit[0] && veh_value(line, "PitCrewLivery", value, sizeof(value))) {
            str_copy(ls->pit, sizeof(ls->pit), value);
        } else if (veh_value(line, "TrackLivery", value, sizeof(value))) {
            char *comma = strchr(value, ',');
            if (comma && !ls->track[0] && event && event[0]) {
                char *track, *prefix;
                *comma = 0;
                track = str_trim(value);
                prefix = str_trim(comma + 1);
                if (strcasecmp(track, event) == 0) str_copy(ls->track, sizeof(ls->track), prefix);
            }
        } else {
            for (k = 0; k < 10; k++) {
                char key[24];
                snprintf(key, sizeof(key), "Extra%dTexStage", k);
                if (veh_value(line, key, value, sizeof(value))) {
                    ls->extra_stage[k] = (signed char)atoi(value);
                    break;
                }
                snprintf(key, sizeof(key), "Extra%d", k);
                if (veh_value(line, key, value, sizeof(value))) {
                    str_copy(ls->extra[k], sizeof(ls->extra[k]), value);
                    break;
                }
            }
        }
    }
}

/* A candidate: the prefix's folder part, Misc\ when asked, its name cut at the last dot, the slot's suffix, and the
   extension from the name's first dot (.dds without one) (spec_modeles_voiture 6.4.3). An empty name is never a
   candidate, except under Misc\: the game keeps that place though it loads nothing (stem left empty). */
static int add_livery_file(LiveryFile *out, int n, const char *dir, const char *prefix, int misc, const char *suffix) {
    char folder[128], name[128];
    const char *base;
    char *first, *last;
    if (n >= 3 || !prefix || (!prefix[0] && !misc)) {
        return n;
    }
    base = base_name_of(prefix);
    snprintf(folder, sizeof(folder), "%.*s", (int)(base - prefix), prefix);
    str_copy(name, sizeof(name), base);
    str_copy(out[n].ext, sizeof(out[n].ext), ".dds");
    first = strchr(name, '.');
    last = strrchr(name, '.');
    if (first) str_copy(out[n].ext, sizeof(out[n].ext), first);
    if (last) *last = 0;
    out[n].dir = dir;
    out[n].team = 0;
    if (name[0]) {
        snprintf(out[n].stem, sizeof(out[n].stem), "%s%s%s%s", folder, misc ? "Misc\\" : "", name, suffix);
    } else {
        out[n].stem[0] = 0;
    }
    return n + 1;
}

/* Up to three files for a generic slot, in the game's order: with an imposed name N (the player's skin, even empty; for
   the helmet, the driver's own helmet from HelmetsDir) N, then <folder of N>\Misc\<name of N>; without one (opponents)
   Misc\<name of the DefaultLivery>; then the event's TrackLivery, the PitcrewLivery for the pit crew slots, the
   DefaultLivery. Each is the VEH folder, the prefix, the slot's suffix (ExtraN replaces "extraN") and the prefix's
   extension. Past three the rest are never tried. The game fills a short list with <material>_nnn.dds, which no
   installed folder holds; those are not tried here (the pit box's are: pitbox_tex). */
int livery_files(const LiverySet *ls, int slot, LiveryFile out[3]) {
    const char *suffix = k_generic[slot][1];
    int n = 0;
    if (slot >= SLOT_EXTRA0 && slot < SLOT_EXTRA0 + 10 && ls->extra[slot - SLOT_EXTRA0][0]) {
        suffix = ls->extra[slot - SLOT_EXTRA0];
    }
    if (slot == SLOT_HELMET && ls->helmet[0]) {
        static PLAT_THREAD_LOCAL char helmet_dir[PATH_CAP];
        parent_of(ls->helmet, helmet_dir, sizeof(helmet_dir));
        n = add_livery_file(out, n, helmet_dir, base_name_of(ls->helmet), 0, "");
        n = add_livery_file(out, n, helmet_dir, base_name_of(ls->helmet), 1, "");
    } else if (ls->has_imposed) {
        n = add_livery_file(out, n, ls->dir, ls->imposed, 0, suffix);
        n = add_livery_file(out, n, ls->dir, ls->imposed, 1, suffix);
    } else {
        n = add_livery_file(out, n, ls->dir, base_name_of(ls->def), 1, suffix);
    }
    n = add_livery_file(out, n, ls->dir, ls->track, 0, suffix);
    if (slot >= SLOT_PIT_FIRST && slot <= SLOT_PIT_LAST) {
        n = add_livery_file(out, n, ls->dir, ls->pit, 0, suffix);
    }
    n = add_livery_file(out, n, ls->dir, ls->def, 0, suffix);
    /* A list shorter than three is filled with <material>_nnn.dds, nnn the car's vehicle slot (spec_materiaux_textures
       3): looked for as any texture outside a scene's window, the name in the game folder, then in TEAM.MAS of the
       VEH's folder, which the game opens for these tries. No installed folder holds one. The pit box fills its own list
       (pitbox_tex). */
    for (; slot != SLOT_PITBOX && ls->vslot1 > 0 && g_root[0] && n < 3; n++) {
        out[n].dir = g_root;
        out[n].team = ls->dir;
        snprintf(out[n].stem, sizeof(out[n].stem), "%s_%03d", k_generic[slot][0], ls->vslot1 - 1);
        str_copy(out[n].ext, sizeof(out[n].ext), ".dds");
    }
    return n;
}

/* A <material>_nnn.dds of TEAM.MAS in a VEH's folder (the member by its base name, whatever its case). */
static int team_mas_read(const char *dir, const char *name, uint8_t **data, size_t *size) {
    char path[PATH_CAP];
    MasIndex idx;
    int ok;
    if (!dir || !dir[0] || !find_ci(dir, "TEAM.MAS", path, sizeof(path))) return 0;
    memset(&idx, 0, sizeof(idx));
    if (!mas_index_open(&idx, path)) return 0;
    ok = mas_index_extract(&idx, name, data, size);
    mas_index_free(&idx);
    return ok;
}

/* Registry key of a livery file: a hash of its folder and name, then the name, so two liveries with the same prefix
   in two folders stay apart, and a car of the same livery reuses it. */
void livery_key(const LiveryFile *lf, char *key, size_t cap) {
    unsigned hash = 2166136261u;
    const char *parts[2];
    int p;
    parts[0] = lf->dir ? lf->dir : "";
    parts[1] = lf->stem;
    for (p = 0; p < 2; p++) {
        const char *s = parts[p];
        while (*s) {
            hash ^= (unsigned char)tolower((unsigned char)*s++);
            hash *= 16777619u;
        }
    }
    snprintf(key, cap, "g:%08x:%.58s", hash, base_name_of(lf->stem));
    str_tolower(key);
}

/* The file of a livery candidate, read the texture way: <stem>.DDS, then <stem><ext>. rel (may be 0) gets the name
   that loaded, relative to the candidate's folder. */
static int livery_read_rel(const LiveryFile *lf, char *file, size_t fcap, uint8_t **data, size_t *size, char *rel, size_t rcap) {
    char files[2][224];
    int n, t;
    if (!lf->stem[0]) return 0;
    n = texture_files(lf->stem, lf->ext, files);
    for (t = 0; t < n; t++) {
        char path[PATH_CAP];
        if (lf->dir && lf->dir[0] && resolve_from(lf->dir, files[t], path, sizeof(path)) && read_file(path, data, size)) {
            str_copy(file, fcap, base_name_of(files[t]));
            if (rel) str_copy(rel, rcap, files[t]);
            return 1;
        }
    }
    for (t = 0; lf->team && t < n; t++) {
        if (team_mas_read(lf->team, files[t], data, size)) {
            str_copy(file, fcap, base_name_of(files[t]));
            if (rel) str_copy(rel, rcap, files[t]);
            return 1;
        }
    }
    return 0;
}

int livery_read(const LiveryFile *lf, char *file, size_t fcap, uint8_t **data, size_t *size) {
    return livery_read_rel(lf, file, fcap, data, size, 0, 0);
}

/* The same file as a model texture's source: at the port's cap, from the cache when it has it (pull_tex_path). */
static int livery_pull(const LiveryFile *lf, char *file, size_t fcap, const TexUse *use, TexSrc *src, char *rel, size_t rcap) {
    char files[2][224];
    int n, t;
    if (!lf->stem[0]) return 0;
    n = texture_files(lf->stem, lf->ext, files);
    if (g_survey_fn) {
        /* The survey: the livery's file where the load takes it (the car's folder, else its team's TEAM.MAS), none read. */
        for (t = 0; t < n; t++) {
            char path[PATH_CAP];
            if (lf->dir && lf->dir[0] && resolve_from(lf->dir, files[t], path, sizeof(path))) {
                survey_note(SPIN_SURVEY_SKIN, files[t], path);
                return 0;
            }
        }
        for (t = 0; lf->team && t < n; t++) {
            uint8_t *d = 0;
            size_t ds = 0;
            if (team_mas_read(lf->team, files[t], &d, &ds)) {
                char mas[PATH_CAP + 140];
                free(d);
                snprintf(mas, sizeof(mas), "%s/TEAM.MAS : %s", lf->team, files[t]);
                survey_note(SPIN_SURVEY_SKIN, files[t], mas);
                return 0;
            }
        }
        survey_note(SPIN_SURVEY_SKIN, n > 0 ? files[0] : lf->stem, 0);
        return 0;
    }
    for (t = 0; t < n; t++) {
        char path[PATH_CAP];
        if (lf->dir && lf->dir[0] && resolve_from(lf->dir, files[t], path, sizeof(path)) &&
            pull_tex_path(path, base_name_of(files[t]), use->flags, use_key(use), src)) {
            str_copy(file, fcap, base_name_of(files[t]));
            if (rel) str_copy(rel, rcap, files[t]);
            return 1;
        }
    }
    for (t = 0; lf->team && t < n; t++) {
        uint64_t t0 = thread_now_us();
        memset(src, 0, sizeof(*src));
        src->cap = tex_cap_for(use->flags);
        if (team_mas_read(lf->team, files[t], &src->data, &src->size)) {
            char mas[PATH_CAP];
            snprintf(mas, sizeof(mas), "%s/TEAM.MAS", lf->team);
            tex_whole(files[t], mas, files[t], use_key(use), src, t0);
            str_copy(file, fcap, base_name_of(files[t]));
            if (rel) str_copy(rel, rcap, files[t]);
            return 1;
        }
    }
    return 0;
}

/* The first candidate file of a slot that exists, relative to its folder (the name the game would load), "" if none.
   Looks the files up without reading them. */
void livery_first_file(const LiverySet *ls, int slot, char *out, size_t cap) {
    LiveryFile files[3];
    int n = livery_files(ls, slot, files), i, t;
    out[0] = 0;
    for (i = 0; i < n; i++) {
        char names[2][224];
        int k;
        if (!files[i].stem[0] || !files[i].dir || !files[i].dir[0]) continue;
        k = texture_files(files[i].stem, files[i].ext, names);
        for (t = 0; t < k; t++) {
            char path[PATH_CAP];
            if (resolve_from(files[i].dir, names[t], path, sizeof(path))) {
                str_copy(out, cap, names[t]);
                return;
            }
        }
    }
}

/* A livery map of the car being loaded (the player's), at the file's size less the detail skip. The first candidate
   that loads wins; with none the material keeps its own texture. */
unsigned upload_generic(int slot) {
    LiveryFile files[3];
    int n = livery_files(&g_player_set, slot, files), i;
    for (i = 0; i < n; i++) {
        char key[72];
        char file[112];
        char rel[224];
        TexSrc src;
        unsigned tex;
        livery_key(&files[i], key, sizeof(key));
        if ((tex = cached_tex(key)) != 0) {
            /* Already in the registry: the name that loaded it is this candidate's. */
            if (slot == 0) livery_first_file(&g_player_set, 0, g_player_set.body, sizeof(g_player_set.body));
            return tex;
        }
        if (livery_pull(&files[i], file, sizeof(file), &g_m->generic_use[slot], &src, rel, sizeof(rel))) {
            tex = upload_tex(key, file, &src, &g_m->generic_use[slot], 0);
            if (tex) {
                /* The car keeps the body file it loaded (spec_modeles_voiture 6.4.3): its pit box map's prefix. */
                if (slot == 0) str_copy(g_player_set.body, sizeof(g_player_set.body), rel);
                return tex;
            }
        }
    }
    return 0;
}

/* Same maps for an opponent drawn with its own livery, cut to 256 px (a port memory cap: a livery DDS is 2048 DXT5,
   about 4 MB, and twelve of those do not fit; the game takes 3 - Opponent Detail mips off). A DDS gives its stored mip
   at that size, decoded to RGBA with its mips; another image is halved down to it. The body map's alpha is near 0
   while its material is opaque, so it is made opaque. */
unsigned livery_tex(const LiverySet *ls, int slot) {
    LiveryFile files[3];
    int n, i;
    if (!ls || slot < 0) {
        return 0;
    }
    n = livery_files(ls, slot, files);
    for (i = 0; i < n; i++) {
        char key[72];
        char file[112];
        TexSrc src;
        unsigned tex, bytes;
        livery_key(&files[i], key, sizeof(key));
        if ((tex = cached_tex(key)) != 0) {
            return tex;
        }
        if (livery_pull(&files[i], file, sizeof(file), &g_m->generic_use[slot], &src, 0, 0)) {
            /* 256 px, halved for each level the GPU budget added to the opponent models of this field (port; the port's
               choice PORT_OPPONENT_LIVERY_SIZE, port.h: 0, the file's size). */
            int cap = (int)port_value(PORT_OPPONENT_LIVERY_SIZE);
            int was = glview_mem_category(GLM_OPP_LIVERY), side = cap > 0 ? cap >> (g_auto_opp > 2 ? 2 : g_auto_opp) : 0;
            size_t size = src.size;
            GlTex got = make_tex(file, &src, &g_m->generic_use[slot], 0, side, 1, k_generic[slot][1][0] == 0, &bytes);
            glview_mem_category(was);
            peak_watch(file, size);
            if (got.tex) return keep_tex_sized(key, got.tex, bytes);
        }
    }
    return 0;
}

void hd_free(void) {
    size_t k;
    for (k = 0; k < sizeof(g_hd_tex) / sizeof(g_hd_tex[0]); k++) {
        if (g_hd_tex[k]) glview_free_tex(g_hd_tex[k]);
    }
    memset(g_hd_tex, 0, sizeof(g_hd_tex));
    memset(g_hd_got, 0, sizeof(g_hd_got));
    if (g_hd_bytes) snprintf(g_spin_status, sizeof(g_spin_status), "hd paint freed: %u KiB", g_hd_bytes / 1024u);
    g_hd_sig[0] = 0;
    g_hd_bytes = 0;
}

/* The watched opponent's generic maps at the file's size, made the way the player's are (a DXT1 / DXT5 DDS keeps its
   compressed base level, the others are RGBA with their mips). The game itself keeps the opponent textures of the
   load (spec_vue 5.2); this is the port's addition. Another car's maps replace these. */
unsigned hd_livery_tex(int slot) {
    LiveryFile files[3];
    int n, i;
    if (slot < 0 || !g_ghost_on || !g_ghost_set) return 0;
    if (!str_eq(g_hd_sig, g_ghost_sig)) {
        hd_free();
        str_copy(g_hd_sig, sizeof(g_hd_sig), g_ghost_sig);
    }
    if (g_hd_got[slot]) return g_hd_tex[slot];
    g_hd_got[slot] = 1;
    n = livery_files(g_ghost_set, slot, files);
    for (i = 0; i < n; i++) {
        char file[112];
        TexSrc src;
        if (livery_pull(&files[i], file, sizeof(file), &g_m->generic_use[slot], &src, 0, 0)) {
            unsigned bytes;
            int was = glview_mem_category(GLM_OPP_LIVERY);
            GlTex got = make_tex(file, &src, &g_m->generic_use[slot], 0, 0, 0, 0, &bytes);
            glview_mem_category(was);
            if (got.tex) {
                g_hd_tex[slot] = got.tex;
                g_hd_bytes += bytes;
                snprintf(g_spin_status, sizeof(g_spin_status), "hd paint: %.40s %dx%d, %u KiB", file, got.w, got.h, g_hd_bytes / 1024u);
                return got.tex;
            }
        }
    }
    return 0;
}

/* The livery lines of the VEH of that folder that names `livery` as its DefaultLivery (TrackLivery for the event,
   PitCrewLivery, ExtraN and their stages), read from the folder's VEH files into the set. */
static void set_lines_read(LiverySet *ls, const char *dir, const char *livery, const char *event) {
    char *names = 0;
    int i, count = dir_list(dir, &names);
    if (count > 0) {
        const char *name = names;
        for (i = 0; i < count; i++, name += strlen(name) + 1) {
            char path[PATH_CAP];
            uint8_t *text = 0;
            size_t size = 0;
            LiverySet probe;
            if (!ends_with(name, ".veh") || !find_ci(dir, name, path, sizeof(path)) || !read_file(path, &text, &size)) {
                continue;
            }
            memset(&probe, 0, sizeof(probe));
            veh_livery_lines((char *)text, &probe, event);
            free(text);
            if (strcasecmp(probe.def, livery) == 0) {
                str_copy(ls->track, sizeof(ls->track), probe.track);
                str_copy(ls->pit, sizeof(ls->pit), probe.pit);
                memcpy(ls->extra, probe.extra, sizeof(ls->extra));
                memcpy(ls->extra_stage, probe.extra_stage, sizeof(ls->extra_stage));
                break;
            }
        }
    }
    free(names);
}

/* The livery lines read by the models' load thread for a car it made (livery_warm), kept for the set its first draw
   makes (ghost_set): "folder|livery" and the event. Under LOCK_LIVERY_LINES. */
typedef struct WarmLines {
    char key[400], event[72];
    LiverySet lines;
} WarmLines;

static WarmLines *g_warm;
static int g_warm_n, g_warm_cap;

static void warm_key(char *key, size_t cap, const char *dir, const char *livery) {
    snprintf(key, cap, "%.300s|%.88s", dir, livery);
}

/* The lines the load thread read for that folder, livery and event put in the set: 1 when there were. */
static int warm_lines_take(LiverySet *ls, const char *dir, const char *livery, const char *event) {
    char key[400];
    int i, found = 0;
    warm_key(key, sizeof(key), dir, livery);
    load_lock(LOCK_LIVERY_LINES);
    for (i = 0; i < g_warm_n && !found; i++) {
        const LiverySet *w = &g_warm[i].lines;
        if (!str_eq(g_warm[i].key, key) || !str_eq(g_warm[i].event, event)) continue;
        str_copy(ls->track, sizeof(ls->track), w->track);
        str_copy(ls->pit, sizeof(ls->pit), w->pit);
        memcpy(ls->extra, w->extra, sizeof(ls->extra));
        memcpy(ls->extra_stage, w->extra_stage, sizeof(ls->extra_stage));
        found = 1;
    }
    load_unlock(LOCK_LIVERY_LINES);
    return found;
}

static void warm_lines_keep(const LiverySet *ls, const char *dir, const char *livery, const char *event) {
    char key[400];
    int i;
    warm_key(key, sizeof(key), dir, livery);
    load_lock(LOCK_LIVERY_LINES);
    for (i = 0; i < g_warm_n && !(str_eq(g_warm[i].key, key) && str_eq(g_warm[i].event, event)); i++) {
    }
    if (i < g_warm_n || LIST_ROOM(g_warm, g_warm_cap, g_warm_n + 1)) {
        if (i == g_warm_n) g_warm_n++;
        str_copy(g_warm[i].key, sizeof(g_warm[i].key), key);
        str_copy(g_warm[i].event, sizeof(g_warm[i].event), event);
        g_warm[i].lines = *ls;
    }
    load_unlock(LOCK_LIVERY_LINES);
}

/* The set of an opponent drawn with its own paint: its DefaultLivery and the livery lines of the VEH in that folder
   that names it (TrackLivery for the current event, PitCrewLivery, ExtraN). Made once per folder, livery and event. */
LiverySet *ghost_set(const char *dir, const char *livery, int vslot1) {
    char sig[400];
    const char *event = current_event();
    LiverySet *ls;
    int i;
    /* A set per car: its <material>_nnn.dds candidates carry its vehicle slot. */
    snprintf(sig, sizeof(sig), "%.300s|%.88s|%d", dir, livery, vslot1);
    for (i = 0; i < g_sets_n; i++) {
        if (g_sets[i].sig[0] && str_eq(g_sets[i].sig, sig) && str_eq(g_sets[i].event, event)) {
            return &g_sets[i];
        }
    }
    ls = &g_sets[g_set_next];
    g_set_next = (g_set_next + 1) % g_sets_n;
    memset(ls, 0, sizeof(*ls));
    str_copy(ls->sig, sizeof(ls->sig), sig);
    str_copy(ls->event, sizeof(ls->event), event);
    str_copy(ls->dir, sizeof(ls->dir), dir);
    /* (a car the load thread made with its paint: its folder read there) */
    if (!warm_lines_take(ls, dir, livery, event)) set_lines_read(ls, dir, livery, event);
    str_copy(ls->def, sizeof(ls->def), livery);
    ls->vslot1 = vslot1;
    return ls;
}

void livery_warm(const char *dir, const char *livery, const char *event) {
    static PLAT_THREAD_LOCAL LiverySet ls;
    unsigned char seen[GENERIC_SLOTS];
    int p;
    if (!dir || !dir[0] || !livery || !livery[0]) return;
    memset(&ls, 0, sizeof(ls));
    memset(seen, 0, sizeof(seen));
    str_copy(ls.dir, sizeof(ls.dir), dir);
    str_copy(ls.event, sizeof(ls.event), event);
    set_lines_read(&ls, dir, livery, event);
    str_copy(ls.def, sizeof(ls.def), livery);
    warm_lines_keep(&ls, dir, livery, event);
    /* the maps its parts take from the set when drawn (spin_car.c), made now: the draw finds them in the model's list */
    for (p = 0; p < g_part_count; p++) {
        const SpinPart *part = &g_parts[p];
        int slot = part->generic;
        if (slot < 0 || slot >= GENERIC_SLOTS || seen[slot] || part->light || part->dash || !livery_on_base(&ls, slot)) continue;
        seen[slot] = 1;
        livery_tex(&ls, slot);
    }
    {
        /* its crew's colours from its body map (the generic slot wccarbody, as crew_kinds_journal reads it) */
        uint8_t *data = 0;
        size_t size = 0;
        char file[112];
        if (crew_team_ahead_wanted() && livery_lent_bytes(&ls, 0, &data, &size, file, sizeof(file))) {
            crew_team_ahead(file, data, size);
        }
        free(data);
    }
}

/* A slot of a set whose map goes to another stage than the base one (ExtraNTexStage): the drawn texture stays. */
int livery_on_base(const LiverySet *ls, int slot) {
    return !(ls && slot >= SLOT_EXTRA0 && slot < SLOT_EXTRA0 + 10 && ls->extra_stage[slot - SLOT_EXTRA0] != 0);
}

/* The opponent paint caches hold textures of the models they were drawn with: dropped with those models. */
void forget_ghost_textures(void) {
    int i;
    for (i = 0; i < g_sets_n; i++) {
        memset(g_sets[i].tex, 0, sizeof(g_sets[i].tex));
        memset(g_sets[i].got, 0, sizeof(g_sets[i].got));
    }
}
