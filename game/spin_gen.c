/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Reading a GEN (spec_gen): its lines expanded (GenString, Gen tokens), the instances, meshes and projectors it
   makes, its shadows and reflection plane, the upgrades' definitions, and the model's clearing. */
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

/* A MeshFile line to load. The game loads a GMT once per line that cites it (the cockpit copy and the exterior part
   of the AE86 hood, a mesh cited twice in one instance), so does the port. LODOut <= LODIn is kept as written: such a
   mesh is never in range (spec_modeles_voiture 3.5). */
static void add_mesh_req(MeshReqs *reqs, const char *file, const char *token, int inst, const float lod[2], const int has[2]) {
    MeshReq *r;
    if (!file || !file[0] || strchr(file, '<') || !LIST_ROOM(reqs->v, reqs->cap, reqs->n + 1)) {
        return;
    }
    r = &reqs->v[reqs->n];
    memset(r, 0, sizeof(*r));
    str_copy(r->file, sizeof(r->file), file);
    str_copy(r->token, sizeof(r->token), token ? token : "");
    r->inst = inst;
    r->lod_in = lod[0];
    r->lod_out = lod[1];
    r->has_in = has[0];
    r->has_out = has[1];
    r->blk = g_gen_blk;
    reqs->n++;
}

/* The load mask of the VisGroups (spec_perf 3.4): Track Detail 0..3 picks which of the low five bits load; the bits
   from 32 up always do. The same mask serves the car scenes. */
unsigned visgroup_load_mask(void) {
    static const unsigned k_detail[4] = {16, 4 | 8, 2 | 4 | 8, 1 | 2 | 4 | 8};
    int d = (int)settings_value("Track Detail", 1.0f);
    if (d < 0) d = 0;
    if (d > 3) d = 3;
    return ~31u | k_detail[d];
}

static int find_def(const TokenDef *defs, int count, const char *name) {
    int i;
    for (i = 0; i < count; i++) {
        if (strcasecmp(defs[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

const char *next_line(const char *cursor, char *line, size_t cap) {
    size_t n = 0;
    while (cursor[n] && cursor[n] != '\n' && n + 1 < cap) {
        line[n] = cursor[n];
        n++;
    }
    line[n] = 0;
    while (cursor[n] && cursor[n] != '\n') {
        n++;
    }
    if (cursor[n] == '\n') {
        n++;
    }
    return cursor + n;
}

int comment_line(const char *line) {
    while (*line == ' ' || *line == '\t') {
        line++;
    }
    return line[0] == '/' && line[1] == '/';
}

/* The game's line rules for GEN and SCN files: leading blanks dropped, // starts a comment outside quotes,
   blanks inside parentheses removed, everything outside quotes upper-cased. Returns 0 when nothing is left. */
size_t normalize_line(const char *in, char *out, size_t cap) {
    size_t n = 0;
    int quoted = 0, depth = 0;
    while (*in == ' ' || *in == '\t') {
        in++;
    }
    for (; *in && *in != '\n' && n + 1 < cap; in++) {
        char c = *in;
        if (c == '\r') {
            continue;
        }
        if (c == '"') {
            quoted = !quoted;
        }
        if (!quoted) {
            if (c == '/' && in[1] == '/') {
                break;
            }
            if (c == '(') {
                depth++;
            } else if (c == ')') {
                depth--;
            } else if (depth > 0 && isspace((unsigned char)c)) {
                continue;
            }
            c = (char)toupper((unsigned char)c);
        }
        out[n++] = c;
    }
    while (n > 0 && isspace((unsigned char)out[n - 1])) {
        n--;
    }
    out[n] = 0;
    return n;
}

static int detail_token(const char *name) {
    static const char *const k_levels[] = {"LOW", "MED", "HIGH", "MAX"};
    int i;
    for (i = 0; i < 4; i++) {
        if (strcasecmp(name, k_levels[i]) == 0) return GEN_LOW + i;
    }
    return 0;
}

/* Unknown tokens made of characters '1'.. pick those characters of the VEH GenString: <135> is its 1st, 3rd
   and 5th. Any character outside the GenString makes the whole token unknown. */
static int genstring_chars(const char *name, char *out, size_t cap) {
    size_t len = strlen(g_genstring), n = 0;
    if (!name[0]) {
        return 0;
    }
    for (; *name; name++) {
        int at = (unsigned char)*name - '1';
        if (at < 0 || (size_t)at >= len || n + 1 >= cap) {
            return 0;
        }
        out[n++] = g_genstring[at];
    }
    out[n] = 0;
    return 1;
}

/* Token substitution as the game does it on a normalized GEN line. A token that does not apply here writes "//" in its
   place, and the scene reader that reads the game's copy cuts the line from its first "//", in quotes or not: the rest
   of the line is a comment, whether the "//" came from the token, from an upgrade's value (GEN=<RCAGEEXISTS>="//": the
   quotes keep it in the upgrade file) or from the GEN's own quotes. */
static void expand_gen_line(const char *line, const GenCtx *ctx, char *out, size_t cap) {
    size_t n = 0;
    const char *p = line;
    while (*p) {
        char name[32];
        char text[64];
        const char *value = "";
        const char *close = *p == '<' ? strchr(p + 1, '>') : 0;
        size_t len;
        int cut = 0, level, slot;
        if (!close) {
            if (n + 1 < cap) out[n++] = *p;
            p++;
            continue;
        }
        len = (size_t)(close - (p + 1));
        if (len >= sizeof(name)) len = sizeof(name) - 1;
        memcpy(name, p + 1, len);
        name[len] = 0;
        p = close + 1;
        level = detail_token(name);
        if (strcasecmp(name, "ID") == 0) {
            value = "000";
        } else if (strcasecmp(name, "VEHDIR") == 0) {
            value = ctx->vehdir;
        } else if (strcasecmp(name, "TEAMDIR") == 0) {
            value = ctx->teamdir;
        } else if (strcasecmp(name, "NOTSPIN") == 0) {
            cut = ctx->mode == GEN_SPIN;
        } else if (strcasecmp(name, "SPIN") == 0) {
            cut = ctx->mode != GEN_SPIN;
        } else if (level) {
            cut = ctx->mode != level;
        } else if (strcasecmp(name, "DASHLOW") == 0) {
            cut = ctx->dash_high;
        } else if (strcasecmp(name, "DASHHIGH") == 0) {
            cut = !ctx->dash_high;
        } else if (strcasecmp(name, "STARTUPGRADES") == 0 || strcasecmp(name, "STOPUPGRADES") == 0) {
            /* A race model's upgrades block is read once, as any other line: its two marks write "//", the rest of
               their line a comment. The showroom's copy repeats the block per level (spec_modeles_voiture 3.1; the port
               reads the chosen level once). */
            cut = ctx->mode != GEN_SPIN;
        } else if (strcasecmp(name, "UPNUMBER") == 0) {
            /* Nothing in a race model (INSTANCE=WHEEL<UPNUMBER> is WHEEL); the showroom's repetition writes "_<n>". */
            value = "";
        } else if ((slot = find_def(ctx->defs, ctx->def_count, name)) >= 0) {
            value = ctx->defs[slot].value;
        } else if (genstring_chars(name, text, sizeof(text))) {
            value = text;
        } else {
            snprintf(text, sizeof(text), "unknown_token_%s", name);
            value = text;
        }
        if (cut) {
            break;
        }
        while (*value && n + 1 < cap) out[n++] = *value++;
    }
    out[n] = 0;
    {
        char *cm = strstr(out, "//");
        if (cm) *cm = 0;
    }
}

static int d3d_blend_name(const char *name, int fallback) {
    static const struct { const char *name; int d3d; } k_names[] = {
        {"zero", 1}, {"one", 2}, {"srccolor", 3}, {"invsrccolor", 4}, {"srcalpha", 5}, {"invsrcalpha", 6},
        {"dstalpha", 7}, {"destalpha", 7}, {"invdstalpha", 8}, {"invdestalpha", 8},
        {"dstcolor", 9}, {"destcolor", 9}, {"invdstcolor", 10}, {"invdestcolor", 10},
    };
    size_t i;
    for (i = 0; i < sizeof(k_names) / sizeof(k_names[0]); i++) {
        if (strcasecmp(name, k_names[i].name) == 0) {
            return k_names[i].d3d;
        }
    }
    return fallback;
}

static void blend_word(const char **p, char *out, size_t cap) {
    size_t n = 0;
    while (**p == ' ' || **p == '\t' || **p == ',' || **p == '(') {
        (*p)++;
    }
    while (**p && **p != ',' && **p != ')' && **p != ' ' && n + 1 < cap) {
        out[n++] = *(*p)++;
    }
    out[n] = 0;
}

/* Projector=Headlight { Pos=(x,y,z) Dir=(x,y,z) Radius=(r) Offset=(d) LODOut=(d) Blend=(src, dst) Texmap=name Dyn=...
   Moveable=... Active=... } in car space (spec_phares 1.2: the game's keys and defaults; Filter, Frames, AnimRate and
   AnimType are on no car). */
static void parse_projector(const char *line) {
    const char *b = strstr(line, "BLEND=(");
    const char *dyn = strstr(line, "DYN=");
    const char *active = strstr(line, "ACTIVE=");
    float v[3];
    if (!g_proj.valid) {
        g_proj.valid = 1;
        g_proj.active = 1;
        g_proj.radius = 1.0f;
        g_proj.offset = 5000.0f;
        g_proj.lod_out = 10000.0f;
        g_proj.src_blend = GFX_ONE;
        g_proj.dst_blend = GFX_ZERO;
    }
    if (parse_floats(line, "POS=", v, 3)) {
        memcpy(g_proj.pos, v, sizeof(g_proj.pos));
    }
    if (parse_floats(line, "DIR=", v, 3)) {
        memcpy(g_proj.dir, v, sizeof(g_proj.dir));
    }
    if (parse_floats(line, "RADIUS=", v, 1)) {
        g_proj.radius = v[0];
    }
    if (parse_floats(line, "OFFSET=", v, 1)) {
        g_proj.offset = v[0];
    }
    if (parse_floats(line, "LODOUT=", v, 1)) {
        g_proj.lod_out = v[0];
    }
    if (dyn) {
        g_proj.dyn = strncasecmp(dyn + 4, "TRUE", 4) == 0;
    }
    if (active) {
        g_proj.active = strncasecmp(active + 7, "TRUE", 4) == 0;
    }
    if (strstr(line, "TEXMAP=")) {
        grab_token(strstr(line, "TEXMAP="), "TEXMAP=", g_proj.texmap, sizeof(g_proj.texmap));
    }
    if (b) {
        char word[24];
        b += 6;
        blend_word(&b, word, sizeof(word));
        g_proj.src_blend = d3d_blend_name(word, GFX_ONE);
        blend_word(&b, word, sizeof(word));
        g_proj.dst_blend = d3d_blend_name(word, GFX_ZERO);
    }
}

/* The value of a SearchPath line: the rest of the line, quotes dropped (spec_shared.md 2.1). */
static void rest_value(const char *p, char *out, size_t cap) {
    size_t n = 0;
    while (*p == ' ' || *p == '\t' || *p == '=') p++;
    for (; *p && *p != '\r' && *p != '\n' && n + 1 < cap; p++) {
        if (*p != '"') out[n++] = *p;
    }
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t')) n--;
    out[n] = 0;
}

/* Where the game's scene reader finds a key (MASFILE, MESHFILE...) on a line of a car's GEN as its copy holds it
   (spec_shared 2.2): a line with a single '=' holds one key, the whole text before that '='; any other line is read as
   KEY=value pairs, a value running to the next blank and the next key from there to its '='. A key is taken only whole,
   without case, and with a value after it. A token the car's upgrades do not define, written before the key, makes a
   key of another name, which the game passes over: "unknown_token_IF_AR2MASFile=..." opens no archive. Virtua_LM's GTPC
   names each car's archives and meshes so, in one GEN for its 410 cars. The key's first letter, or 0. */
static const char *gen_key(const char *line, const char *key) {
    size_t n = strlen(key);
    const char *p = line, *eq;
    int eqs = 0;
    for (eq = line; *eq; eq++) eqs += *eq == '=';
    /* (the reader takes the line's leading blanks off and makes a run of spaces one) */
    while (*p == ' ' || *p == '\t') p++;
    for (;;) {
        while (*p == ' ' || *p == '=') p++;
        eq = strchr(p, '=');
        if (!eq) return 0;
        if ((size_t)(eq - p) == n && strncasecmp(p, key, n) == 0) {
            const char *v = eq + 1;
            if (eqs != 1) v += strspn(v, " ");
            return *v ? p : 0;
        }
        if (eqs == 1) return 0;
        /* this key's value, up to its blank */
        p = eq + 1 + strspn(eq + 1, " ");
        p += strcspn(p, " ");
        if (!*p) return 0;
    }
}

/* KEY's value on a GEN line, the key found as the game's scene reader finds it (gen_key), or 0. */
static const char *gen_value(const char *line, const char *key) {
    const char *k = gen_key(line, key);
    if (!k) return 0;
    k += strlen(key) + 1;
    return k + strspn(k, " ");
}

/* Whether a Render= or Visible= key (gen_key: a whole key) says other than TRUE: a MeshFile line's mesh is not drawn
   (spec_modeles_voiture 3.3, 3.4). */
static int render_off(const char *line) {
    const char *render = gen_value(line, "RENDER"), *visible = gen_value(line, "VISIBLE");
    return (render && strncmp(render, "TRUE", 4) != 0) || (visible && strncmp(visible, "TRUE", 4) != 0);
}

/* SearchPath= and MASFile= of an expanded, normalized line, kept in order: the keys as the game reads them (gen_key;
   SearchPath= the line's first key whatever its '=' count). */
void gen_dir_line(const char *line, GenDirs *list) {
    const char *k, *start = line + strspn(line, " \t");
    GenDir *dirs;
    int *dir_count = &list->n;
    if (!LIST_ROOM(list->v, list->cap, list->n + 1)) {
        return;
    }
    dirs = list->v;
    if (strncmp(start, "SEARCHPATH=", 11) == 0) {
        rest_value(start + 11, dirs[*dir_count].value, sizeof(dirs[0].value));
        dirs[*dir_count].kind = 'P';
        (*dir_count)++;
    } else if ((k = gen_key(line, "MASFILE")) != 0) {
        /* A line holding this key alone takes the rest of the line (folder names with spaces, RallyWorld's
           "Hillclimb\Ferrari 575\575.MAS"), its first comma-separated value, up to a ')'; a line of several keys the
           word after it. */
        const char *e;
        int eq = 0;
        for (e = line; *e; e++) eq += *e == '=';
        if (eq == 1) {
            char *out = dirs[*dir_count].value;
            size_t n = 0;
            for (e = k + 8; *e == '(' || *e == ','; e++) {
            }
            for (; *e && *e != '(' && *e != ',' && *e != ')' && n + 1 < sizeof(dirs[0].value); e++) out[n++] = *e;
            out[n] = 0;
        } else {
            grab_token(k, "MASFILE=", dirs[*dir_count].value, sizeof(dirs[0].value));
        }
        if (dirs[*dir_count].value[0]) {
            dirs[*dir_count].kind = 'M';
            (*dir_count)++;
        }
    }
}

void gen_dirs(const char *text, const GenCtx *ctx, GenDirs *dirs) {
    const char *cursor = text;
    while (*cursor) {
        char raw[256], norm[256], line[320];
        cursor = next_line(cursor, raw, sizeof(raw));
        if (!normalize_line(raw, norm, sizeof(norm))) continue;
        if (ctx) expand_gen_line(norm, ctx, line, sizeof(line));
        else str_copy(line, sizeof(line), norm);
        gen_dir_line(line, dirs);
    }
}

int feel_role(int inst) {
    static const char *const k_names[FEEL_ROLES] = {"SLOT", "LFTIRE", "RFTIRE", "LRTIRE", "RRTIRE", "FWING", "RWING"};
    int r, up, guard;
    if (inst < 0 || inst >= g_inst_count) return -1;
    for (r = 0; r < FEEL_ROLES; r++) {
        if (strcasecmp(g_inst[inst].name, k_names[r]) == 0) break;
    }
    if (r == FEEL_ROLES || r == FEEL_ROOT) return r == FEEL_ROOT ? r : -1;
    for (up = g_inst[inst].parent, guard = 0; up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++) {
        if (strcasecmp(g_inst[up].name, k_names[FEEL_ROOT]) == 0) return r;
    }
    return -1;
}

/* A shadow key of a GEN line (spec_ombres 1.1), the line in capitals without blanks: KEY=(mode, kind, w, h[, blot]),
   mode TRUE, STATIC or DYNAMIC (any other: not taken), kind SOLID or TEXTURE. */
static int gen_shadow(const char *line, const char *key, ShadowSpec *s, char *blot, size_t cap) {
    const char *p = strstr(line, key);
    char v[160], *part[5], *q;
    int n = 0;
    size_t len;
    if (!p) return 0;
    p += strlen(key);
    len = strcspn(p, ")");
    if (len >= sizeof(v)) len = sizeof(v) - 1;
    memcpy(v, p, len);
    v[len] = 0;
    q = v;
    while (n < 5) {
        char *e = strchr(q, ',');
        part[n++] = q;
        if (!e) break;
        *e = 0;
        q = e + 1;
    }
    if (strcmp(part[0], "TRUE") != 0 && strcmp(part[0], "STATIC") != 0 && strcmp(part[0], "DYNAMIC") != 0) return 0;
    memset(s, 0, sizeof(*s));
    s->dynamic_mode = strcmp(part[0], "DYNAMIC") == 0;
    s->texture = n > 1 && strcmp(part[1], "TEXTURE") == 0;
    s->w = n > 2 ? atoi(part[2]) : 0;
    s->h = n > 3 ? atoi(part[3]) : 0;
    if (!s->w) s->w = 64;
    if (!s->h) s->h = 64;
    blot[0] = 0;
    if (n > 4) str_copy(blot, cap, part[4]);
    return 1;
}

/* Whether the shadows of an instance's casters are made (spec_ombres 1.2): the PLR's Shadows allows the moving ones for
   a Moveable instance, the fixed ones otherwise. */
int shadow_made(int inst) {
    int s = (int)settings_value("Shadows", 1.0f);
    return inst >= 0 && g_inst[inst].moveable ? s >= 2 : (s == 1 || s >= 3);
}

/* A MeshFile line's request: the file, a lone <token> (corner detection), LODIn / LODOut, CollTarget, ShadowObject. */
static MeshReq *gen_mesh_req(MeshReqs *reqs, const char *mesh, const char *norm, const char *line, int top) {
    char name[64];
    char rawfile[64];
    char token[24] = "";
    const char *li = strstr(line, "LODIN=(");
    const char *lo = strstr(line, "LODOUT=(");
    float lod[2];
    int has[2], before = reqs->n;
    size_t n;
    MeshReq *r;
    grab_token(mesh, "MESHFILE=", name, sizeof(name));
    grab_token(strstr(norm, "MESHFILE="), "MESHFILE=", rawfile, sizeof(rawfile));
    n = strlen(rawfile);
    if (n > 2 && n - 2 < sizeof(token) && rawfile[0] == '<' && rawfile[n - 1] == '>' && !strchr(rawfile + 1, '<')) {
        memcpy(token, rawfile + 1, n - 2);
        token[n - 2] = 0;
    }
    has[0] = li != 0;
    has[1] = lo != 0;
    lod[0] = li ? (float)atof(li + 7) : 0.0f;
    lod[1] = lo ? (float)atof(lo + 8) : 0.0f;
    add_mesh_req(reqs, name, token, top, lod, has);
    if (reqs->n == before) return 0;
    r = &reqs->v[before];
    r->coll = strstr(line, "COLLTARGET=TRUE") != 0;
    r->shadow = strstr(line, "SHADOWOBJECT=") != 0;
    r->cast = gen_shadow(line, "SHADOWOBJECT=(", &r->sspec, r->blot, sizeof(r->blot)) ? 2
              : gen_shadow(line, "SHADOWCASTER=(", &r->sspec, r->blot, sizeof(r->blot)) ? 1 : 0;
    r->recv = strstr(line, "SHADOWRECEIVER=TRUE") != 0 || strstr(line, "SHADOWRECEIVER=(TRUE") != 0;
    r->reflect = strstr(line, "REFLECT=TRUE") != 0;
    return r;
}

/* Instances nest ({ } blocks, everything sits inside SLOT<ID> in the game's GENs); meshes belong to the innermost one.
   A MeshFile that is a single token keeps it for corner detection. An instance whose VisGroups hold a bit outside the
   load mask, or that says Render=False, is not loaded with its whole block; its VisGroups, with its parents', stay for
   the run mask (spec_modeles_voiture 3.3). */
/* ReflectPlane=(a, b, c, d) read in the model's GEN (spec_scene_reflets 5.1): the normal made unit and d kept; a zero
   normal takes the plane off. */
static void gen_reflect_plane(const float pl[4]) {
    float n = sqrtf(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
    if (n < 1e-6f) {
        g_m->rplane_on = 0;
        return;
    }
    g_m->rplane[0] = pl[0] / n;
    g_m->rplane[1] = pl[1] / n;
    g_m->rplane[2] = pl[2] / n;
    g_m->rplane[3] = pl[3];
    g_m->rplane_on = 1;
}

/* The game's closing line of a car's GEN (spec_petits_systemes 7.2). The game never gives a car's GEN itself to its
   scene reader: vehgfx.cpp first writes it again, each line normalized (normalize_line: its leading and trailing
   blanks, tabs included, and its comment outside quotes taken off) and its tokens replaced (expand_gen_line), and the
   scene reader reads that copy (the comment from the first "//", in quotes or not, and the trailing spaces taken off).
   A line whose last character is then '}' closes the innermost open block and is read for nothing else: a "}" followed
   by a tab closes a car's block as any "}" does (a track's scene, read as its file holds it, keeps the tab: track_scn.c
   scn_closing). */
static int gen_closing(const char *line) {
    size_t n = strlen(line);
    while (n > 0 && line[n - 1] == ' ') n--;
    return n > 0 && line[n - 1] == '}';
}

/* The GEN read as the game reads a scene file (spec_petits_systemes 7.2): an Instance= line opens its block at once, as
   do Light= and Projector= inside an instance; a '{' line is a line without a key; a closing line (gen_closing) closes
   the innermost open block. Braces are not counted: R4\leona7's Instance=LFTIRE without its '{' is a wheel of SLOT like
   the others. An instance skipped by its VisGroups is read up to its first closing line, its own Instance= lines
   included. */
/* A key's floats when the key starts the line or follows a blank (POS=( not inside another key's name); out is left as
   it was when they are not all there. */
static int line_key_floats(const char *line, const char *key, float *out, int n) {
    const char *p = line;
    float v[3];
    size_t kl = strlen(key);
    while ((p = strstr(p, key)) != 0 && p != line && p[-1] != ' ' && p[-1] != '	') p += kl;
    if (!p || n > 3 || !parse_floats(p, key, v, n)) return 0;
    memcpy(out, v, (size_t)n * sizeof(float));
    return 1;
}

/* parse_gen's blocks open: each one's instance (or a projector's, a light's), its GenBlock, whether Track Detail
   drops it, its Render= and its VisGroups. */
typedef struct GenParse {
    int stack[16];
    int blks[16]; /* the GenBlock each open block is, -1 for a projector's or a light's */
    int skip[16];
    int unrend[16]; /* Render= other than TRUE on the instance's own line (the game's instance flag 0x40000) */
    unsigned vis[16];
    int depth, over; /* the blocks open; those past the 16 kept */
    unsigned load_mask;
} GenParse;

/* A block opens: the instance a line named (or a projector, a light), under the nearest instance around it. */
static void gen_open_block(GenParse *gp, int opens) {
    if (gp->depth >= 16) {
        gp->over++;
        return;
    }
    /* The new block's parent instance is the nearest instance around it (the feeler generation looks for its
       instances under SLOT<ID>, as the game does). */
    gp->blks[gp->depth] = -1;
    if (opens >= 0) {
        int up = gp->depth - 1;
        while (up >= 0 && gp->stack[up] < 0) up--;
        g_inst[opens].parent = up >= 0 ? gp->stack[up] : -1;
        if (LIST_ROOM(g_blk, g_blk_cap, g_blk_n + 1)) {
            GenBlock *b = &g_blk[g_blk_n];
            memset(b, 0, sizeof(*b));
            b->inst = opens;
            b->parent = up >= 0 ? gp->blks[up] : -1;
            gp->blks[gp->depth] = g_blk_n++;
        }
    }
    gp->stack[gp->depth] = opens;
    gp->skip[gp->depth] = 0;
    gp->unrend[gp->depth] = 0;
    gp->vis[gp->depth] = gp->depth ? gp->vis[gp->depth - 1] : 0;
    if (opens >= 0) g_inst[opens].vis |= gp->vis[gp->depth];
    gp->depth++;
}

/* An instance's own line, without its MeshFile or with it: its VisGroups, its Render=, Moveable=, and its Pos= /
   Orient= when it has no mesh. */
static void gen_instance_line(GenParse *gp, int top, const char *line, const char *mesh, MeshReqs *list) {
    const char *vg = strstr(line, "VISGROUPS=(");
    if (vg) {
        unsigned v = (unsigned)strtoul(vg + 11, 0, 10);
        int i;
        gp->vis[gp->depth - 1] |= v;
        g_inst[top].vis |= v;
        if (v & ~gp->load_mask) {
            gp->skip[gp->depth - 1] = 1;
            if (g_gen_blk >= 0) g_blk[g_gen_blk].dropped = 1;
            for (i = 0; i < list->n; i++) {
                if (list->v[i].inst == top) list->v[i].file[0] = 0;
            }
        }
    }
    /* Render= on the instance's own line (its branch of the lines without MeshFile): other than TRUE, the
       instance's flag 0x40000, its meshes not drawn wherever the line stands (the view's test reads it at each
       frame), its children drawn; TRUE clears it. Visible= is a MeshFile line's only. The key is read as the
       game's reader reads every key (gen_key): on a line that is a mesh's name and its keys without "MeshFile=",
       the line's first key is the name with "Render", which is none (manual, "A car's instance line without
       MeshFile: its keys read whole"). */
    if (!mesh) {
        const char *rk = gen_value(line, "RENDER");
        if (rk) {
            int i;
            gp->unrend[gp->depth - 1] = strncmp(rk, "TRUE", 4) != 0;
            for (i = 0; gp->unrend[gp->depth - 1] && i < list->n; i++) {
                /* Its meshes met before the line: kept for the feelers only, as a hidden mesh is below. */
                if (list->v[i].inst != top || list->v[i].feel_only || list->v[i].reg_only) continue;
                /* (the game keeps them undrawn: their materials stay registered) */
                list->v[i].reg = 1;
                list->v[i].hide = MESH_OFF_INST;
                if (g_variant == VARIANT_RACE && feel_role(top) >= 0) list->v[i].feel_only = 1;
                else list->v[i].reg_only = 1;
            }
        }
    }
    if (strstr(line, "MOVEABLE=TRUE")) {
        g_inst[top].moveable = 1;
    }
    /* A line without a MeshFile poses the instance with its Pos= / Orient= (the game's branch of such
       lines). */
    if (!mesh && g_gen_blk >= 0 && !gp->skip[gp->depth - 1]) {
        GenBlock *b = &g_blk[g_gen_blk];
        int got = line_key_floats(line, "POS=(", b->pos, 3);
        got |= line_key_floats(line, "ORIENT=(", b->ori, 3);
        if (got) b->kind = 2;
    }
}

/* 1 when the mesh is under an instance named COCKPIT or MIRROR, which the showroom switches off: the mesh loaded,
   its materials registered, nothing drawn. */
static int gen_switched_off(MeshReqs *list, const char *mesh, const char *norm, const char *line, int top) {
    int up = top, off = 0, guard = 0;
    for (; up >= 0 && guard < g_inst_count; up = g_inst[up].parent, guard++) {
        if (strcasecmp(g_inst[up].name, "COCKPIT") == 0 || strcasecmp(g_inst[up].name, "MIRROR") == 0) off = 1;
    }
    if (off) {
        /* Loaded and switched off: its materials are registered all the same. */
        MeshReq *r = gen_mesh_req(list, mesh, norm, line, top);
        if (r) {
            r->reg = r->reg_only = 1;
            r->hide = MESH_SWITCHED;
        }
        return 1;
    }
    return 0;
}

/* A ShadowObject's mesh, or a mesh not drawn: kept as the shadow, for the feelers, or registered only. */
static void gen_shadow_mesh(const GenParse *gp, int top, const char *line, const char *mesh, const char *norm,
                            MeshReqs *list) {
    /* A model's shadow mesh is read when its shadow is made (spec_ombres 1.2; the showroom's scene has every
       shadow, 2.4): kept apart from the parts (shadow_mesh_add), never drawn. A mesh not drawn casts all the
       same (spec_ombres 1.1, read again): the reader makes the projector of a ShadowCaster or a ShadowObject
       without looking at the mesh's Render= / Visible= flag (0x1000000), nor at its instance's (0x40000), and
       the map is drawn from the projector's mesh without testing them. 618 spinner GENs (RallyWorld's, the
       Touareg RAID's TOUAREG_SHADOW.gmt, the Mazda 2's; the NSC's) write their car's shadow as a Render=False
       ShadowCaster (one as a ShadowObject), 640 race GENs (RallyWorld's, the rF3's) as a Render=False
       ShadowObject (620) or ShadowCaster (30): keeping only a race model's ShadowObject (its feelers' path)
       would leave the showroom and those 30 cars without a body shadow. */
    ShadowSpec sp;
    char blot[64];
    int made = top >= 0 &&
               (gen_shadow(line, "SHADOWOBJECT=(", &sp, blot, sizeof(blot)) || gen_shadow(line, "SHADOWCASTER=(", &sp, blot, sizeof(blot))) &&
               (g_variant != VARIANT_RACE || shadow_made(top));
    /* Kept by the game, so registered: a mesh not drawn (Render=, Visible=, its instance's Render=); a
       ShadowObject when its shadow is made or it is CollTarget (else thrown away, its materials with it:
       spec_modeles_voiture 3.4). */
    MeshHide hide = render_off(line) ? MESH_OFF_LINE
                    : gp->depth > 0 && gp->unrend[gp->depth - 1] ? MESH_OFF_INST
                                                                 : MESH_SHADOW;
    int keep = hide != MESH_SHADOW || made || strstr(line, "COLLTARGET=TRUE") != 0;
    if (made || (g_variant == VARIANT_RACE && top >= 0 && feel_role(top) >= 0)) {
        MeshReq *r = gen_mesh_req(list, mesh, norm, line, top);
        if (r) {
            r->feel_only = 1;
            r->reg = (unsigned char)keep;
            r->hide = (unsigned char)hide;
        }
    } else if (keep) {
        MeshReq *r = gen_mesh_req(list, mesh, norm, line, top);
        if (r) {
            r->reg = r->reg_only = 1;
            r->hide = (unsigned char)hide;
        }
    }
}

/* partsurvey: a line holding "MeshFile=" that loads no mesh by the game's key rule (gen_key): a token written before
   the key made a key of another name, or the key has no value. Noted with its first words and its instance. */
static void ps_no_mesh(const char *line, int top) {
    char what[72], more[40];
    snprintf(what, sizeof(what), "%.60s", line + strspn(line, " "));
    snprintf(more, sizeof(more), "(%s)", top >= 0 ? g_inst[top].name : "-");
    ps_add(PS_NO_MESH, what, more);
}

void parse_gen(const char *text, const GenCtx *ctx, MeshReqs *list, GenDirs *dirs) {
    const char *cursor = text;
    GenParse gp = {.depth = 0};
    gp.load_mask = visgroup_load_mask();
    g_m->rplane_on = 0;
    g_blk_n = 0;
    g_gen_blk = -1;
    while (cursor && *cursor) {
        char raw[256];
        char norm[256];
        char line[320];
        const char *mesh;
        int top, closes, opens = INST_PENDING;
        cursor = next_line(cursor, raw, sizeof(raw));
        if (!normalize_line(raw, norm, sizeof(norm))) {
            continue;
        }
        expand_gen_line(norm, ctx, line, sizeof(line));
        closes = gen_closing(line);
        if (closes || (gp.depth > 0 && gp.skip[gp.depth - 1])) {
            if (closes && gp.over > 0) {
                gp.over--;
            } else if (closes && gp.depth > 0) {
                gp.depth--;
                if (gp.stack[gp.depth] == INST_PROJECTOR && g_proj.valid) g_proj.done = 1;
            }
            continue;
        }
        gen_dir_line(line, dirs);
        {
            float pl[4];
            if (parse_floats(line, "REFLECTPLANE=", pl, 4)) gen_reflect_plane(pl);
        }
        if (strstr(line, "INSTANCE=")) {
            char name[24];
            char *lt;
            grab_token(strstr(norm, "INSTANCE="), "INSTANCE=", name, sizeof(name));
            lt = strchr(name, '<');
            if (lt) {
                *lt = 0;
            }
            opens = name[0] ? add_instance(name) : -1;
        } else if (strstr(line, "PROJECTOR=") && gp.depth > 0) {
            char kind[24];
            grab_token(strstr(line, "PROJECTOR="), "PROJECTOR=", kind, sizeof(kind));
            /* The car switches the first projector named HEADLIGHT; another one keeps its Active state. */
            opens = strcasecmp(kind, "HEADLIGHT") == 0 && !g_proj.done ? INST_PROJECTOR : -1;
        } else if (strncmp(line, "LIGHT=", 6) == 0 || strstr(line, " LIGHT=")) {
            opens = -1;
        }
        if (opens != INST_PENDING) {
            gen_open_block(&gp, opens);
            continue;
        }
        if (gp.over > 0) continue;
        top = gp.depth > 0 ? gp.stack[gp.depth - 1] : -1;
        g_gen_blk = gp.depth > 0 && top >= 0 ? gp.blks[gp.depth - 1] : -1;
        if (top == INST_PROJECTOR) {
            parse_projector(line);
            continue;
        }
        /* The MeshFile key as the game reads it (gen_key): a line whose key an unknown token made another one loads no
           mesh, and is read as an instance's line without one. */
        mesh = gen_key(line, "MESHFILE");
        if (!mesh && g_ps_on && !load_thread() && strstr(line, "MESHFILE=")) ps_no_mesh(line, top);
        if (gp.depth > 0 && top >= 0) gen_instance_line(&gp, top, line, mesh, list);
        if (!mesh || (gp.depth > 0 && gp.skip[gp.depth - 1])) {
            continue;
        }
        /* Every MeshFile line of a block the game keeps is loaded, and poses its instance, before its keys are read. */
        if (g_gen_blk >= 0) {
            g_blk[g_gen_blk].kind = 1;
            grab_token(mesh, "MESHFILE=", g_blk[g_gen_blk].file, sizeof(g_blk[0].file));
        }
        /* The showroom switches off the instances named COCKPIT and MIRROR, with what they hold (spec_objets_etat 5):
           neither drawn nor casting (a shadow of an inactive instance is not drawn, spec_ombres 3.3). */
        if (g_variant == VARIANT_SPINNER && top >= 0 && gen_switched_off(list, mesh, norm, line, top)) continue;
        /* ShadowObject meshes, whatever their mode (True, Static, Dynamic), are the shadow's: kept as the shadow when
           those shadows are on, else not drawn (kept for collision with CollTarget).
           Visible= / Render= other than TRUE: not drawn (the port has no use for its collision either). The game keeps
           both in their instance, where the feeler generation of a race model sees them: read for that only. */
        if (strstr(line, "SHADOWOBJECT=") || render_off(line) || (gp.depth > 0 && gp.unrend[gp.depth - 1])) {
            gen_shadow_mesh(&gp, top, line, mesh, norm, list);
            continue;
        }
        gen_mesh_req(list, mesh, norm, line, top);
    }
}

int picked_level(const SpinUpgradePick *picks, int pick_count, const char *type) {
    int i;
    for (i = 0; i < pick_count; i++) {
        if (picks[i].type && strcasecmp(picks[i].type, type) == 0) {
            return picks[i].level;
        }
    }
    return 0;
}

/* Only the installed UpgradeLevel of each UpgradeType defines its tokens (level 0, the stock part, unless picked): the
   GEN= lines of that level as the game's reader keeps them (upfile_load, no brace counted; the token between '<' and
   '>', its value up to a quote: GEN=<X>="//" is "//", GEN=<X>="" and GEN=<X>= are empty), the types in the file's
   order; a token no installed level defines stays undefined, as in the game. A token defined more than once takes every
   value, one after the other: the game writes the value of each definition it meets, the types in their order, a
   level's lines in theirs (SSTR's BMW M1 Turbo defines <B_MED> twice in its Rim's level 0, "10.00" then "8.00": a LOD
   distance of 10.008 m). */
void parse_upgrade_defs(const char *path, TokenDefs *list, const SpinUpgradePick *picks, int pick_count) {
    UpFile *u = calloc(1, sizeof(UpFile));
    int t;
    if (!u) return;
    upfile_load(u, path);
    for (t = 0; t < u->types; t++) {
        int level = picked_level(picks, pick_count, u->type[t]), lv;
        const char *p, *end;
        char token[64], value[64];
        if (level < 0 || level >= u->type_levels[t]) continue;
        lv = u->type_first[t] + level;
        p = u->gtext ? u->gtext + u->gn_off[lv] : 0;
        end = p ? p + u->gn_len[lv] : 0;
        while ((p = upfile_gen_next(p, end, token, sizeof(token), value, sizeof(value))) != 0) {
            int k;
            if (!token[0] || strlen(token) >= sizeof(list->v[0].name)) continue;
            if ((k = find_def(list->v, list->n, token)) >= 0) {
                size_t have = strlen(list->v[k].value);
                str_copy(list->v[k].value + have, sizeof(list->v[0].value) - have, value);
                continue;
            }
            if (!LIST_ROOM(list->v, list->cap, list->n + 1)) continue;
            str_copy(list->v[list->n].name, sizeof(list->v[0].name), token);
            str_copy(list->v[list->n].value, sizeof(list->v[0].value), value);
            list->n++;
        }
    }
    upfile_free(u);
    free(u);
}

void susp_free(SpinModel *m) {
    int i, k;
    for (i = 0; i < m->susp_n; i++) {
        SuspPart *s = &m->susp[i];
        for (k = 0; k < s->ring; k++) {
            gfx_buf_free(&s->vbo[k]);
            if (s->blk[k]) gfx_block_free(s->blk[k]);
        }
        free(s->vbo);
        free(s->blk);
        free(s->frame);
        free(s->car);
        free(s->bytes);
        free(s->w);
        free(s->wheel);
    }
    free(m->susp);
    m->susp = 0;
    m->susp_n = 0;
    free(m->susp_car);
    m->susp_car = 0;
    m->susp_cars = 0;
}
void clear_model(void) {
    int i;
    defer_free(g_m);
    susp_free(g_m);
    /* The cars' copies of the parts go with the parts; their lists stay (dent_reload). */
    dent_model_free(g_m, 0);
    free(g_m->anim);
    g_m->anim = 0;
    g_m->anim_slots = g_m->anim_parts = 0;
    free(g_m->lay);
    g_m->lay = 0;
    g_m->lay_n = g_m->lay_cap = 0;
    if (g_m->ck_set > 0) {
        cockpit_set_free(g_m->ck_set);
        g_m->ck_set = 0;
    }
    matreg_release(&g_m->matreg);
    for (i = 0; i < g_part_count; i++) {
        /* The arrays taken from the meshes may lie in the track's block for big files (gmt_set_allocator). */
        track_scratch_free(g_parts[i].verts);
        track_scratch_free(g_parts[i].indices);
        track_scratch_free(g_parts[i].uv4);
        track_scratch_free(g_parts[i].colors);
        track_scratch_free(g_parts[i].bump);
        free(g_parts[i].wt_tri);
        gfx_buf_free(&g_parts[i].vbo);
        gfx_buf_free(&g_parts[i].ibo);
    }
    if (g_m->rx_tex) {
        gfx_tex_free(g_m->rx_tex);
        g_m->rx_tex = 0;
    }
    if (g_m->rg) {
        rainfx_glass_free(g_m->rg);
        g_m->rg = 0;
    }
    rainfx_drips_model_free(g_m->rd);
    g_m->rd = 0;
    g_m->rg_own_done = g_m->rg_own_n = 0;
    for (i = 0; i < g_m->shobj_count; i++) {
        gfx_buf_free(&g_m->shobj[i].vbo);
        gfx_buf_free(&g_m->shobj[i].ibo);
    }
    free(g_m->shobj);
    g_m->shobj = 0;
    g_m->shobj_count = g_m->shobj_cap = 0;
    memset(&g_m->shadow, 0, sizeof(g_m->shadow));
    for (i = 0; i < g_texture_count; i++) {
        release_tex(g_textures[i]);
    }
    free(g_m->textures);
    free(g_m->tex_name);
    g_m->textures = 0;
    g_m->tex_name = 0;
    g_m->texture_cap = 0;
    g_m->occ_ok = 0;
    free(g_m->occ_store);
    g_m->occ_store = 0;
    g_m->occ_used = g_m->occ_cap = 0;
    free(g_m->parts);
    g_m->parts = 0;
    g_part_count = g_m->part_cap = 0;
    free(g_m->inst_sup);
    g_m->inst_sup = 0;
    g_m->sup_ok = 0;
    g_m->sup_said = 0;
    memset(g_m->sup, 0, sizeof(g_m->sup));
    free(g_m->frame_tex);
    g_m->frame_tex = 0;
    g_m->frame_used = g_m->frame_cap = 0;
    free(g_m->mats);
    g_m->mats = 0;
    g_mat_count = g_m->mat_cap = 0;
    g_car_count = 0;
    g_texture_count = 0;
    g_ghost_sig[0] = 0;
    forget_ghost_textures();
    memset(g_m->generic_use, 0, sizeof(g_m->generic_use));
    memset(g_m->generic_own, 0, sizeof(g_m->generic_own));
    memset(g_m->generic_own_frame, 0, sizeof(g_m->generic_own_frame));
    memset(g_wheel_found, 0, sizeof(g_wheel_found));
    g_m->kind = -1; /* ~Pit Crew Car Kind: measured by a race load only */
    memset(&g_m->feel, 0, sizeof(g_m->feel));
    free(g_m->hull_v);
    free(g_m->hull_i);
    free(g_m->hull_mend);
    g_m->hull_v = 0;
    g_m->hull_i = 0;
    g_m->hull_mend = 0;
    g_m->hull_vn = g_m->hull_vroom = g_m->hull_n = g_m->hull_room = g_m->hull_meshes = g_m->hull_mroom = 0;
    memset(g_m->tyre_ok, 0, sizeof(g_m->tyre_ok));
    free(g_m->bf_tex);
    g_m->bf_tex = 0;
    g_m->bf_used = g_m->bf_cap = 0;
    free(g_m->inst);
    g_m->inst = 0;
    g_inst_count = g_m->inst_cap = 0;
    memset(&g_proj, 0, sizeof(g_proj));
    deform_settings_free(&g_m->dset);
    g_deform_count = 0;
    for (i = 0; i < PHYS_GONE_N; i++) {
        free(g_m->piece[i].first);
        free(g_m->piece[i].hfirst[0]);
        free(g_m->piece[i].hfirst[1]);
        memset(&g_m->piece[i], 0, sizeof(g_m->piece[i]));
        g_m->piece[i].inst = -1;
    }
    g_steer_pivot_found = 0;
    g_activate[0] = g_deactivate[0] = 0;
    /* g7: display modes and wipers (spec_retros_cockpit 3, 5). */
    g_m->disp_roles_ok = 0;
    memset(g_m->susp_ins, 0, sizeof(g_m->susp_ins));
    memset(g_m->susp_conn, 0, sizeof(g_m->susp_conn));
    g_m->mesh_serial = 0;
    g_glow_n = 0;
    wslots_none();
    wslots_room(WSLOTS_GAME);
    wf_drop();
}
PLAT_THREAD_LOCAL LampGlow g_glow[8];
