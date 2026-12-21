/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The scene file (SCN, spec_circuits 1): its lines and its file window, the files read, the instances and their
   poses, ROTATE, Billboard and Stamp, the reflecting planes, IncludeFile, the parse itself and the meshes' moves. */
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
#include "vec3.h"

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
#include "track_fx.h"
#include "track_motion.h"
#include "water.h"

#include <ctype.h>
#include <malloc.h>
#include <math.h>
#include <stdlib.h>
#include <strings.h>

#include "track_internal.h"

/* ---- SCN lines (spec_circuits 1.1) ----
   A line holds blank-separated KEY=value pairs; keys are compared without case. A value in parentheses runs to its
   closing one (blanks inside), a quoted one to its quote; tests on a value (TRUE, FALSE, LINEAR...) ignore its case. */

static const char *scn_value_end(const char *v) {
    if (*v == '(') {
        while (*v && *v != ')') v++;
        return *v ? v + 1 : v;
    }
    if (*v == '"') {
        v++;
        while (*v && *v != '"') v++;
        return *v ? v + 1 : v;
    }
    while (*v && *v != ' ' && *v != '\t' && *v != '\r') v++;
    return v;
}

/* Start of KEY's value on the line, or 0. */
static const char *scn_find(const char *line, const char *key) {
    size_t n = strlen(key);
    const char *p = line;
    while (*p) {
        const char *k;
        p = skip_blanks(p);
        if (!*p) break;
        k = p;
        while (*p && *p != '=' && *p != ' ' && *p != '\t') p++;
        if (*p != '=') continue;
        p++;
        if ((size_t)(p - 1 - k) == n && strncasecmp(k, key, n) == 0) return p;
        p = scn_value_end(p);
    }
    return 0;
}

/* KEY's value, quotes taken off (parentheses kept). 0 when the line has no such key. */
int scn_value(const char *line, const char *key, char *out, size_t cap) {
    const char *v = scn_find(line, key), *e;
    size_t n;
    if (!v) return 0;
    e = scn_value_end(v);
    if (*v == '"') {
        v++;
        if (e > v && e[-1] == '"') e--;
    }
    n = (size_t)(e - v);
    if (n + 1 > cap) n = cap - 1;
    memcpy(out, v, n);
    out[n] = 0;
    return 1;
}

/* A SearchPath= or MASFile= value of a scene line, as the game's scene reader takes it (spec_shared.md 2.2: the track's
   SCN and a car's GEN go through the same reader, spin_gen.c gen_dir_line): 0 when the line has no such key.
   - SearchPath= takes the rest of the line up to a quotation mark (an opening one skipped), its trailing blanks off:
     the folders of a track may hold blanks ("SearchPath=World Circuits - Endurance 24H\LagunaSeca", RallyWorld's
     "SearchPath=Era Del Cardon\LasVallas");
   - MASFile= takes the rest of the line when the line holds that key alone (one '='), else the word after the key;
     then its first value, cut at a '(' or a ',' and at a ')'. */
static int scn_window_value(const char *line, const char *key, char *out, size_t cap) {
    const char *v = scn_find(line, key), *e;
    size_t n = 0;
    if (!v || !cap) return 0;
    if (strcasecmp(key, "SearchPath") == 0) {
        if (*v == '"') v++;
        for (e = v; *e && *e != '"' && *e != '\r' && *e != '\n'; e++) {
        }
    } else {
        int eq = 0;
        for (e = line; *e; e++) eq += *e == '=';
        while (*v == '(' || *v == ',') v++;
        if (*v == '"') v++;
        if (eq == 1) {
            for (e = v; *e && *e != '"' && *e != '\r' && *e != '\n'; e++) {
            }
        } else {
            for (e = v; *e && *e != '"' && *e != ' ' && *e != '\t' && *e != '\r' && *e != '\n'; e++) {
            }
        }
        {
            const char *c;
            for (c = v; c < e; c++) {
                if (*c == '(' || *c == ',' || *c == ')') {
                    e = c;
                    break;
                }
            }
        }
    }
    while (e > v && (e[-1] == ' ' || e[-1] == '\t')) e--;
    n = (size_t)(e - v);
    if (n + 1 > cap) n = cap - 1;
    memcpy(out, v, n);
    out[n] = 0;
    return 1;
}

static int scn_is(const char *line, const char *key, const char *word) {
    char v[32];
    return scn_value(line, key, v, sizeof(v)) && strcasecmp(str_trim(v), word) == 0;
}

/* The numbers of KEY=(a, b, c) (or KEY=a): how many were read. */
int scn_floats(const char *line, const char *key, float *out, int n) {
    char v[160], *p, *end;
    int i;
    if (!scn_value(line, key, v, sizeof(v))) return 0;
    p = v;
    for (i = 0; i < n; i++) {
        while (*p == '(' || *p == ' ' || *p == ',' || *p == '\t') p++;
        out[i] = strtof(p, &end);
        if (end == p) return i;
        p = end;
    }
    return n;
}

/* DepthPush=(k) of a MeshFile or HeightFile line (port choice ~Depth Push, PORTING "Large scenes"): its materials'
   depth taken (1 + k) times farther; 0 without the key, with the choice off, or for a k that is not a positive number
   below one. A key rFactor ignores. */
float scn_depth_push(const char *line) {
    float k[1] = {0};
    if (!port_on(PORT_DEPTH_PUSH) || scn_floats(line, "DepthPush", k, 1) != 1) return 0.0f;
    return k[0] > 0.0f && k[0] < 1.0f ? k[0] : 0.0f;
}

/* A shadow key of a MeshFile line (spec_ombres 1.1): KEY=(mode, kind, w, h[, blot]), mode TRUE, STATIC or DYNAMIC (any
   other: the key is not taken), kind SOLID or TEXTURE. */
static int scn_shadow(const char *line, const char *key, ShadowSpec *s, char *blot, size_t cap) {
    char v[160], *part[5], *p;
    int n = 0, i;
    if (!scn_value(line, key, v, sizeof(v))) return 0;
    p = v;
    while (*p == '(' || *p == ' ' || *p == '\t') p++;
    while (n < 5 && *p) {
        char *e;
        while (*p == ' ' || *p == '\t') p++;
        part[n++] = p;
        e = p;
        while (*e && *e != ',' && *e != ')') e++;
        p = *e ? e + 1 : e;
        *e = 0;
        if (n) str_trim(part[n - 1]);
    }
    for (i = 0; i < n; i++) part[i] = str_trim(part[i]);
    if (n < 1 || (strcasecmp(part[0], "TRUE") != 0 && strcasecmp(part[0], "STATIC") != 0 && strcasecmp(part[0], "DYNAMIC") != 0)) return 0;
    memset(s, 0, sizeof(*s));
    s->dynamic_mode = strcasecmp(part[0], "DYNAMIC") == 0;
    s->texture = n > 1 && strcasecmp(part[1], "TEXTURE") == 0;
    s->w = n > 2 ? atoi(part[2]) : 0;
    s->h = n > 3 ? atoi(part[3]) : 0;
    if (!s->w) s->w = 64;
    if (!s->h) s->h = 64;
    blot[0] = 0;
    if (n > 4) str_copy(blot, cap, part[4]);
    return 1;
}

/* ShadowReceiver=TRUE (a second word after it is not read by the game either). */
static int scn_receiver(const char *line) {
    char v[64], *p, *e;
    if (!scn_value(line, "ShadowReceiver", v, sizeof(v))) return 0;
    p = v;
    while (*p == '(' || *p == ' ' || *p == '\t') p++;
    e = p;
    while (*e && *e != ',' && *e != ')') e++;
    *e = 0;
    return strcasecmp(str_trim(p), "TRUE") == 0;
}

/* ---- files ---- */

/* The files given to pull before the window (pull_given), and their count. */
static const RegionFile *g_given;
static int g_given_n;

void pull_given(const RegionFile *files, int n) {
    g_given = files;
    g_given_n = n;
}

int pull(const char *name, uint8_t **out, size_t *out_size) {
    uint64_t t0 = prof_now();
    int ok, i;
    for (i = 0; i < g_given_n; i++) {
        const RegionFile *f = &g_given[i];
        if (!f->found || strcasecmp(f->name, name) != 0) continue;
        /* A copy: the caller frees what pull gives. */
        *out = malloc(f->size ? f->size : 1);
        if (!*out) return 0;
        memcpy(*out, f->data, f->size);
        *out_size = f->size;
        return 1;
    }
    ok = mas_search_read(&g_files, name, out, out_size);
    g_ld_read_us += prof_now() - t0;
    return ok;
}

/* The scene's files for the texture MIRROR's note (cockpit_mirror_note). */
int mirror_read(const char *name, uint8_t **data, size_t *size, void *ctx) {
    (void)ctx;
    return pull(name, data, size);
}

/* The game folder (the nearest folder above the SCN holding Config.ini) and TracksDir, the base folder of the SCN's
   relative SearchPaths and of "." (the rFm's ConfigOverrides, else Config.ini). */
static void scene_folders(const char *scn_dir, char *root, size_t root_cap, char *base, size_t base_cap) {
    char dir[PATH_CAP];
    char probe[PATH_CAP];
    char rel[128];
    size_t n;
    int i;
    root[0] = base[0] = 0;
    str_copy(dir, sizeof(dir), scn_dir);
    for (i = 0; i < 10 && dir[0]; i++) {
        if (find_ci(dir, "Config.ini", probe, sizeof(probe))) {
            str_copy(root, root_cap, dir);
            break;
        }
        parent_of(dir, dir, sizeof(dir));
    }
    /* A copy without Config.ini (ux0:data/rfvita need not hold it): the folder holding GameData. */
    str_copy(dir, sizeof(dir), scn_dir);
    for (i = 0; i < 10 && dir[0] && !root[0]; i++) {
        if (find_ci(dir, "GameData", probe, sizeof(probe))) {
            str_copy(root, root_cap, dir);
            break;
        }
        parent_of(dir, dir, sizeof(dir));
    }
    if (root[0]) {
        rfm_config_value(root, "TracksDir", "GameData\\Locations\\", rel, sizeof(rel));
        n = strlen(rel);
        while (n > 0 && (rel[n - 1] == '\\' || rel[n - 1] == '/')) rel[--n] = 0;
        if (!rel[0] || !resolve_from(root, rel, base, base_cap)) base[0] = 0;
    }
    if (!base[0]) {
        /* No game folder: the Locations folder above the SCN, as before. */
        str_copy(dir, sizeof(dir), scn_dir);
        for (i = 0; i < 6 && dir[0]; i++) {
            const char *b = strrchr(dir, '/');
            b = b ? b + 1 : dir;
            if (strcasecmp(b, "Locations") == 0) {
                str_copy(base, base_cap, dir);
                break;
            }
            parent_of(dir, dir, sizeof(dir));
        }
        if (!base[0]) {
            parent_of(scn_dir, dir, sizeof(dir));
            parent_of(dir, base, base_cap);
        }
    }
}

/* The track's references in the registry of materials by name (matreg.h), and its GMT that took an earlier definition. */
MatRegHold g_matreg;
int g_track_matreg_taken;

/* ---- SCN / AIW ---- */

typedef struct Frame {
    int kind; /* 0 other, 1 instance, 2 view, 3 light, 4 rearview */
    int mainview; /* a View= block named MAINVIEW (the game finds its main view by that name) */
    int sky;
    int skip; /* VisGroups outside the Track Detail mask: the instance and its children are not loaded */
    unsigned vis; /* VisGroups of this instance and its parents (spec_perf 1.7) */
    int req;  /* last mesh request made by this instance, or -1 */
    int req_first; /* the first request made inside this block */
    int unrendered; /* Render=False on one of the instance's own lines (the game's instance flag 0x40000): its meshes are not drawn */
    int meshes, coll_first; /* MeshFile lines met; the first one was CollTarget (the fixed collision list's test) */
    int moveable;
    int obj_type, obj_number; /* a free object's type and number in its type (Instance= lines of the file), -1 */
    int dyn;  /* ROTATE, Billboard or Stamp draw group of this instance or a parent, -1 */
    char name[64];
    int special2; /* Special2=(N) of the instance line: the game's type of sounding object (spec_son 7) */
    int srec;     /* its record among the sky's blocks (spec_ciel 2.1), -1 */
    /* spec_scene_reflets (g3). */
    int inst;          /* its ScnInst, -1 */
    int face;          /* Billboard (1) or Stamp (2) */
    float pos[3], ang[3]; /* Pos and Orient as the block's lines left them (0 at its start) */
    float scale[3];       /* Scale= as its lines left it (port choice ~Instance Scale), with scaled set; 1 without */
    uint8_t scaled;
    char group[32];    /* a Group= or ReflectionMapper= block's name */
    int gi;            /* a Group= block's group (g_scg), -1 */
    char glow[24]; /* the night lamp's glow it is in: itself or a parent named NIGHTLIGHT<suffix>GLOW ("" none) */
    int sv;        /* its record in the track survey (g_survey), -1 */
    int resp;      /* a Response=VEHICLE,TIMING or ...,PITSTOP line (spec_collisions_joueur 26) */
    int winst;       /* an instance Track Detail leaves out: its node of the water map's poses (ScnWaterNode), -1 */
    int wmesh_first; /* the first mesh read for the water map alone met inside this block */
} Frame;
ScnInst *g_sinst;
int g_sinst_n, g_sinst_cap;

/* The instance's place: its first mesh's origin as its load posed it. */
void sinst_place(int inst, int req_index, const float origin[3]) {
    ScnInst *si;
    if (inst < 0 || inst >= g_sinst_n) return;
    si = &g_sinst[inst];
    if (si->place_req >= 0 && req_index >= si->place_req) return;
    memcpy(si->place, origin, sizeof(si->place));
    si->place_req = req_index;
}

/* An instance made a free object: its place rides with the object (the mesh recentred on the centre of gravity, at
   rest unturned). */
void sinst_object(int inst, int id, const float cg[3]) {
    ScnInst *si;
    int k;
    if (inst < 0 || inst >= g_sinst_n || g_sinst[inst].obj >= 0) return;
    si = &g_sinst[inst];
    si->obj = id;
    for (k = 0; k < 3; k++) si->obj_off[k] = si->place[k] - cg[k];
}

/* ---- spec_scene_reflets (g3): poses, ROTATE, Billboard / Stamp, reflecting planes, the scene's other keys ---- */

/* The scene's keys read beyond the instances (spec_scene_reflets 1, 5, 6, 8). */
ScnKeys g_scn;

/* The game's yaw-pitch-roll turn (row vectors: v' = v Rz(z) Rx(x) Ry(y)); angles reduced modulo 2 pi. */
void ypr_rows(const float a[3], float r[9]) {
    float x = fmodf(a[0], 6.283185482f), y = fmodf(a[1], 6.283185482f), z = fmodf(a[2], 6.283185482f);
    float sx = sinf(x), cx = cosf(x), sy = sinf(y), cy = cosf(y), sz = sinf(z), cz = cosf(z);
    r[0] = cy * cz + sy * sx * sz;
    r[1] = cx * sz;
    r[2] = cy * sx * sz - sy * cz;
    r[3] = sy * sx * cz - cy * sz;
    r[4] = cx * cz;
    r[5] = sy * sz + cy * sx * cz;
    r[6] = sy * cx;
    r[7] = -sx;
    r[8] = cy * cx;
}

/* The angles of such a turn (the inverse of ypr_rows). */
void rows_ypr(const float r[9], float a[3]) {
    float s = -r[7];
    a[0] = asinf(s < -1.0f ? -1.0f : s > 1.0f ? 1.0f : s);
    a[1] = atan2f(r[6], r[8]);
    a[2] = atan2f(r[1], r[4]);
}

/* c = a x b for poses as rows (turn 3 rows, then the place): v (a x b) = (v a) b. */
static void pose_mul(const float a[12], const float b[12], float c[12]) {
    float t[12];
    int i, j;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 3; j++) {
            t[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j] + (i == 3 ? b[9 + j] : 0.0f);
        }
    }
    memcpy(c, t, sizeof(t));
}

static void pose_identity(float p[12]) {
    memset(p, 0, 12 * sizeof(float));
    p[0] = p[4] = p[8] = 1.0f;
}

/* A new Dyn, the table grown when it is full (the game has no bound); -1 without memory. */
int dyn_new(void) {
    if (g_dyn_count >= g_dyn_cap) {
        int cap = g_dyn_cap ? g_dyn_cap * 2 : 64;
        Dyn *grown = realloc(g_dyn, (size_t)cap * sizeof(Dyn));
        if (!grown) return -1;
        g_dyn = grown;
        if (g_dyn_list) {
            /* The Dyn's lists of omni lights (spec_eclairage 2.4) grow with them. */
            OmniList *lists = realloc(g_dyn_list, (size_t)cap * sizeof(OmniList));
            if (!lists) return -1;
            memset(lists + g_dyn_cap, 0, (size_t)(cap - g_dyn_cap) * sizeof(OmniList));
            g_dyn_list = lists;
        }
        g_dyn_cap = cap;
    }
    memset(&g_dyn[g_dyn_count], 0, sizeof(Dyn));
    g_dyn[g_dyn_count].obj = -1;
    g_dyn[g_dyn_count].base[0] = g_dyn[g_dyn_count].base[4] = g_dyn[g_dyn_count].base[8] = 1.0f;
    return g_dyn_count++;
}

/* A ROTATE instance's law from its name, read as the game reads it (spec_scene_reflets 4): a moveable instance whose
   name holds ROTATE anywhere; the axis from ROTATEX, ROTATEY, ROTATEZ (else y); the text from the 7th letter of the
   name (6th without an axis letter) up to the first '_' cut into tokens on '_', 'P' and 'D', in order: speed (rev/min,
   signed), the sweep's angle (degrees: its time = angle / speed), the pause (s). Without a '_' nothing is read: 0.2
   rad/s, endless. 0 when the name has no ROTATE. */
static int rotate_spec(const char *name, Dyn *d) {
    char up[72], *s, *e;
    double v[3];
    int off, n = 0;
    size_t i;
    str_copy(up, sizeof(up), name);
    for (i = 0; up[i]; i++) up[i] = (char)toupper((unsigned char)up[i]);
    if (!strstr(up, "ROTATE")) return 0;
    d->rot = 1;
    d->axis = 1;
    d->speed = 0.2f;
    d->dur = 1.0e12f;
    d->pause = 0.0f;
    if (strstr(up, "ROTATEX")) d->axis = 0, off = 7;
    else if (strstr(up, "ROTATEY")) off = 7;
    else if (strstr(up, "ROTATEZ")) d->axis = 2, off = 7;
    else off = 6;
    if ((size_t)off >= strlen(up)) return 1;
    s = up + off;
    e = strchr(s, '_');
    if (!e) return 1;
    *e = 0;
    while (*s && n < 3) {
        char *t, *end;
        while (*s == '_' || *s == 'P' || *s == 'D') s++;
        if (!*s) break;
        t = s;
        while (*s && *s != '_' && *s != 'P' && *s != 'D') s++;
        if (*s) *s++ = 0;
        v[n] = strtod(t, &end);
        if (end == t) v[n] = 0.0;
        n++;
    }
    if (n >= 1) d->speed = (float)(v[0] * 0.1047197551196598);
    if (n >= 2) d->dur = (float)(v[1] * 0.01745432987809181 / (double)d->speed);
    if (n >= 3) d->pause = (float)v[2];
    return 1;
}

/* The game's plane of reflection from ReflectPlane=(a, b, c, d): the normal normalised, d kept; all four zero takes it
   off. */
static int reflect_plane(const float v[4], float out[4]) {
    float l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2], k;
    if (v[0] == 0.0f && v[1] == 0.0f && v[2] == 0.0f && v[3] == 0.0f) {
        out[0] = out[1] = out[2] = 0.0f;
        out[3] = v[3];
        return 0;
    }
    k = 1.0f / sqrtf(l2);
    out[0] = v[0] * k;
    out[1] = v[1] * k;
    out[2] = v[2] * k;
    out[3] = v[3];
    return 1;
}

/* The game's closing line of a scene file (spec_petits_systemes 7.2), on a line whose comment next_line took off:
   without its '\r' and its trailing spaces (not its tabs), its last character is '}'. Such a line closes the innermost
   open block and is read for nothing else; a block opens at its own line (Instance=, View=, Light=, Group=,
   ReflectionMapper=), a '{' line being a line without a key. */
static int scn_closing(const char *line) {
    size_t n = strlen(line);
    if (n > 0 && line[n - 1] == '\r') n--;
    while (n > 0 && line[n - 1] == ' ') n--;
    return n > 0 && line[n - 1] == '}';
}

/* The game's total before it reads the scene: every MeshFile line inside an Instance block, nested ones too, whatever
   its VisGroups. */
int scn_meshfile_lines(const char *text) {
    unsigned char *inst = 0; /* per open block: 1 when it is an Instance's (no bound on the depth, as the game) */
    int depth = 0, cap = 0, pending = 0, n = 0;
    const char *cursor = text;
    while (*cursor) {
        char line[512], name[64];
        const char *p;
        int opens = 0;
        cursor = next_line_uncommented(cursor, line, sizeof(line));
        p = skip_blanks(line);
        if (!*p) continue;
        if (scn_closing(line)) {
            if (depth > 0) depth--;
            continue;
        }
        if (scn_value(p, "Instance", name, sizeof(name))) pending = 1, opens = 1;
        else if (scn_find(p, "View") || scn_find(p, "Light") || scn_find(p, "Group") || scn_find(p, "ReflectionMapper")) pending = 0, opens = 1;
        if (opens) {
            if (depth >= cap) {
                int c = cap ? cap * 2 : 64;
                unsigned char *grown = realloc(inst, (size_t)c);
                if (!grown) break;
                inst = grown;
                cap = c;
            }
            inst[depth++] = (unsigned char)pending;
            pending = 0;
        }
        if (depth > 0 && inst[depth - 1] && scn_find(p, "MeshFile")) n++;
    }
    free(inst);
    return n;
}

/* Room for one more mesh request (the game has no bound: 52 of the 139 installed scenes have more than 3 072 meshes). */
MeshReq *req_room(int count) {
    if (count >= g_req_cap) {
        int cap = g_req_cap ? g_req_cap * 2 : 4096;
        MeshReq *grown = realloc(g_reqs, (size_t)cap * sizeof(MeshReq));
        if (!grown) return 0;
        g_reqs = grown;
        g_req_cap = cap;
    }
    return &g_reqs[count];
}

static int sinst_new(int parent) {
    if (g_sinst_n >= g_sinst_cap) {
        int cap = g_sinst_cap ? g_sinst_cap * 2 : 1024;
        ScnInst *grown = realloc(g_sinst, (size_t)cap * sizeof(ScnInst));
        if (!grown) return -1;
        g_sinst = grown;
        g_sinst_cap = cap;
    }
    memset(&g_sinst[g_sinst_n], 0, sizeof(ScnInst));
    g_sinst[g_sinst_n].parent = parent;
    g_sinst[g_sinst_n].ext_level = -1;
    g_sinst[g_sinst_n].ci = -1;
    g_sinst[g_sinst_n].name_off = -1;
    g_sinst[g_sinst_n].scg_head = -1;
    g_sinst[g_sinst_n].place_req = -1;
    g_sinst[g_sinst_n].obj = -1;
    pose_identity(g_sinst[g_sinst_n].local);
    return g_sinst_n++;
}

/* ---- The water map's meshes of the instances Track Detail leaves out ----
   ~Rain Shelter's roofs and ~Sun Drying's shade read every instance of the scene, whatever Track Detail (its VisGroups
   mask): the water on the track, and so the grip, never depends on a graphics setting. An instance the setting leaves
   out keeps, for the water map alone, the meshes the scene would draw there and their poses: never drawn, never in the
   collision, given back once the map is made (scn_water_free). Its own tree of poses mirrors the scene's instances
   (ScnInst): the same Pos / Orient rule (spec_scene_reflets 2), under the kept instance above it. */
typedef struct ScnWaterNode {
    int parent; /* another node, -1 */
    int sinst;  /* or the scene's instance above it, -1 */
    float local[12];
    uint8_t own;
} ScnWaterNode;
typedef struct ScnWaterMesh {
    char file[64];
    int node;
    float pose[12];
    uint8_t own, posed, hidden;
} ScnWaterMesh;
static ScnWaterNode *g_wnode;
static ScnWaterMesh *g_wmesh;
static int g_wnode_n, g_wnode_cap, g_wmesh_n, g_wmesh_cap;

void scn_water_free(void) {
    free(g_wnode);
    free(g_wmesh);
    g_wnode = 0;
    g_wmesh = 0;
    g_wnode_n = g_wnode_cap = g_wmesh_n = g_wmesh_cap = 0;
}

/* A node of the water map's poses: under another node or a scene instance, its pose so far (0: none); -1 without
   memory (its meshes are then not read). */
static int scn_water_node(int parent, int sinst, const float *local, int own) {
    ScnWaterNode *n;
    if (g_wnode_n >= g_wnode_cap) {
        int cap = g_wnode_cap ? g_wnode_cap * 2 : 256;
        ScnWaterNode *grown = realloc(g_wnode, (size_t)cap * sizeof(ScnWaterNode));
        if (!grown) return -1;
        g_wnode = grown;
        g_wnode_cap = cap;
    }
    n = &g_wnode[g_wnode_n];
    n->parent = parent;
    n->sinst = sinst;
    if (local) memcpy(n->local, local, sizeof(n->local));
    else pose_identity(n->local);
    n->own = (uint8_t)(local && own);
    return g_wnode_n++;
}

/* A MeshFile line of an instance Track Detail leaves out: the mesh the scene would draw there, kept for the water map
   (scn_mesh_line's rule: a drawn mesh, not the sky's; the map's own test, water_roof_gather, takes no moving one). */
static void scn_water_mesh_line(Frame *top, const char *p) {
    ShadowSpec shadow;
    char blot[64];
    ScnWaterMesh *m;
    int hidden;
    if (top->winst < 0) return;
    /* Loading the mesh poses the instance at the GMT's own pivot and turn: a Pos / Orient line before it is undone. */
    g_wnode[top->winst].own = 0;
    hidden = scn_is(p, "Visible", "FALSE") || scn_is(p, "Render", "FALSE") || top->unrendered ||
             scn_shadow(p, "ShadowObject", &shadow, blot, sizeof(blot));
    if (hidden || top->sky || top->srec >= 0 || top->moveable || top->dyn >= 0 || trigger_for(top->name)) return;
    if (g_wmesh_n >= g_wmesh_cap) {
        int cap = g_wmesh_cap ? g_wmesh_cap * 2 : 256;
        ScnWaterMesh *grown = realloc(g_wmesh, (size_t)cap * sizeof(ScnWaterMesh));
        if (!grown) return;
        g_wmesh = grown;
        g_wmesh_cap = cap;
    }
    m = &g_wmesh[g_wmesh_n];
    memset(m, 0, sizeof(*m));
    if (!scn_value(p, "MeshFile", m->file, sizeof(m->file)) || !m->file[0]) return;
    m->node = top->winst;
    g_wmesh_n++;
}

/* Each water map mesh's pose, as scn_poses makes a request's: its nodes' given poses, then the scene instances'. */
static void scn_water_poses(void) {
    int i;
    for (i = 0; i < g_wmesh_n; i++) {
        ScnWaterMesh *m = &g_wmesh[i];
        int n = m->node, s = -1, above = 0;
        float w[12];
        pose_identity(w);
        m->own = g_wnode[n].own;
        while (n >= 0) {
            if (g_wnode[n].own) {
                pose_mul(w, g_wnode[n].local, w);
                if (n != m->node) above = 1;
            }
            s = g_wnode[n].sinst;
            n = g_wnode[n].parent;
        }
        while (s >= 0) {
            if (g_sinst[s].own) {
                pose_mul(w, g_sinst[s].local, w);
                above = 1;
            }
            s = g_sinst[s].parent;
        }
        m->posed = (uint8_t)(m->own || above);
        memcpy(m->pose, w, sizeof(w));
    }
}

int scn_water_count(void) {
    return g_wmesh_n;
}

/* The i-th mesh read for the water map alone, as a request (its file and pose); 0 when it is not drawn after all. */
int scn_water_req(int i, MeshReq *q) {
    const ScnWaterMesh *m;
    if (i < 0 || i >= g_wmesh_n || g_wmesh[i].hidden) return 0;
    m = &g_wmesh[i];
    memset(q, 0, sizeof(*q));
    str_copy(q->file, sizeof(q->file), m->file);
    q->inst = q->obj_type = q->obj_number = q->dyn = q->sky_rec = -1;
    q->reflect = -1;
    q->own = m->own;
    q->posed = m->posed;
    memcpy(q->pose, m->pose, sizeof(q->pose));
    return 1;
}

/* The Dyn an instance's lines ask for (spec_scene_reflets 3, 4): a Billboard or a Stamp turned to each view, a moveable
   ROTATE instance turning by its law; inherited from a parent's otherwise (its children turn with it). */
static void frame_dyn(Frame *top, const Frame *parent) {
    int inherited = parent && top->dyn >= 0 && top->dyn == parent->dyn;
    if (top->face) {
        if (top->dyn < 0 || inherited) {
            int d = dyn_new();
            if (d < 0) return;
            top->dyn = d;
            g_dyn[d].vis = top->vis;
            if (rotate_spec(top->name, &g_dyn[d])) g_scn.rotates++;
        }
        g_dyn[top->dyn].kind = top->face == 2 ? DYN_STAMP : DYN_BILLBOARD;
    } else if (top->moveable && (top->dyn < 0 || inherited)) {
        Dyn probe;
        memset(&probe, 0, sizeof(probe));
        if (rotate_spec(top->name, &probe)) {
            int d = dyn_new();
            if (d < 0) return;
            probe.obj = -1;
            probe.kind = DYN_ROTATE;
            probe.base[0] = probe.base[4] = probe.base[8] = 1.0f;
            probe.vis = top->vis;
            g_dyn[d] = probe;
            top->dyn = d;
            g_scn.rotates++;
        }
    }
}

/* An instance named XPITIN, XPITOUT, XFINISH, XSECTOR1 or XSECTOR2 (without case) is a timing trigger, whatever its
   lines (the game finds the five by name, leaves them out of the fixed collision and puts them in the search grid as
   triggers, spec_collisions_joueur 3.1, 26): none of its meshes is a wall; each of its CollTarget meshes, of any LOD,
   is a trigger plane the cars' segments cut; a cut answers only when the instance has a response of the vehicle's
   (Response=VEHICLE,TIMING or ...,PITSTOP), else it does nothing. Its meshes are drawn as its lines say (all installed
   triggers have Render=False). */
static void trigger_close(const Frame *f, MeshReq *reqs, int first, int count) {
    int r, bit = trigger_for(f->name);
    for (r = first; r < count; r++) {
        MeshReq *q = &reqs[r];
        if (q->inst != f->inst) continue;
        q->moveable = 0;
        q->flags &= ~MESH_COLL;
        q->trigger = q->mesh_coll && f->resp ? bit : 0;
    }
    g_sinst[f->inst].trigger = 1;
}

typedef struct ScnRead {
    MeshReq **reqs;
    int *count;
    int obj_counter[OBJ_TYPES];
    int view_done, light_done, depth;
    int region; /* 1 + the region being read that a seen region may hide (load_region_of), 0 */
} ScnRead;

static void parse_scn_text(const char *text, ScnRead *rd);

/* IncludeFile (spec_scene_reflets 7): the scene file read in full at this place, through the scene's window. A file
   that includes itself makes the game recurse without end; the port stops at 16 levels (said in the log). A region's
   file (StreamRegion, region 1) that is not there is left out, the load going on. */
static void scn_include(const char *name, ScnRead *rd, int region) {
    uint8_t *data = 0;
    size_t size = 0;
    char *text;
    int found;
    if (rd->depth >= 16) {
        g_scn.include_fail = 1;
        return;
    }
    found = pull(name, &data, &size);
    if (!found && region) {
        stream_region_missing(name);
        return;
    }
    if (!found) {
        char line[160];
        snprintf(line, sizeof(line), "circuit: IncludeFile %s not found: the scene's load stops (the game's error)", name);
        glview_log(line);
        g_scn.include_fail = 1;
        return;
    }
    text = realloc(data, size + 1);
    if (!text) {
        free(data);
        g_scn.include_fail = 1;
        return;
    }
    text[size] = 0;
    g_scn.includes++;
    rd->depth++;
    {
        /* A region a ViewRegion line names in its Hides: its meshes carry it (MeshReq.region). */
        int outer = rd->region, noted = region ? load_region_of(name) : 0;
        if (noted) rd->region = noted;
        parse_scn_text(text, rd);
        rd->region = outer;
    }
    rd->depth--;
    free(text);
}

/* The Light= block being read (spec_eclairage 1.1), as the game's reader takes it (upper case: names compared so). */
typedef OmniSceneLight ScnLight;

/* A block closed by its line (parse_scn_text): f, the innermost of depth blocks, done. */
static void scn_close_block(ScnRead *rd, const Frame *f, int depth, const ScnLight *light, int *swallow) {
    if (f->kind == 2 && depth == 1) {
        rd->view_done = 1;
    }
    if (f->kind == 3) omni_scene_light(light);
    /* An instance dropped by a VisGroups line after its block opened is not loaded: no group finds it. */
    if (f->kind == 1 && f->skip && f->inst >= 0) g_sinst[f->inst].dropped = 1;
    if (f->kind == 1 && !f->skip && f->inst >= 0 && trigger_for(f->name)) trigger_close(f, *rd->reqs, f->req_first, *rd->count);
    if (f->kind == 1 && f->sv >= 0 && f->sv < g_survey.inst_n) {
        /* The survey's instance as its block left it. */
        SvInst *si = &g_survey.inst[f->sv];
        si->vis = f->vis;
        si->moveable = (uint8_t)f->moveable;
        si->unrendered = (uint8_t)f->unrendered;
        si->skip = (uint8_t)f->skip;
        si->face = (uint8_t)f->face;
        si->obj_type = (int8_t)(f->moveable ? f->obj_type : -1);
        si->sinst = f->skip ? -1 : f->inst;
    }
    if (f->kind == 1 && f->unrendered && !f->skip) g_scn.unrendered++;
    if (f->kind == 1 && f->unrendered && f->inst >= 0) {
        /* Its Render=False line came after a MeshFile line (2 instances of the installed scenes, R-DESERT's timing
           triggers): those meshes are not drawn either; its children's are. (A Render=True line after a hidden
           MeshFile line would show again a mesh the port did not read for drawing: no installed scene has one.) */
        int r;
        for (r = f->req_first; r < *rd->count; r++) {
            if ((*rd->reqs)[r].inst != f->inst) continue;
            (*rd->reqs)[r].flags |= MESH_HIDDEN;
            (*rd->reqs)[r].recv = 0;
        }
    }
    if (f->kind == 1 && f->unrendered && f->winst >= 0) {
        /* The same for an instance Track Detail leaves out: its meshes are no roof of the water map. */
        int m;
        for (m = f->wmesh_first; m < g_wmesh_n; m++) {
            if (g_wmesh[m].node == f->winst) g_wmesh[m].hidden = 1;
        }
    }
    if (f->kind == 1 && !f->skip) {
        if (g_inst_count >= g_inst_cap) {
            int ncap = g_inst_cap ? g_inst_cap * 2 : 4096;
            unsigned *grown = realloc(g_inst_vis, (size_t)ncap * sizeof(unsigned));
            if (grown) {
                g_inst_vis = grown;
                g_inst_cap = ncap;
            }
        }
        if (g_inst_count < g_inst_cap) g_inst_vis[g_inst_count] = f->vis;
        g_inst_count++;
        g_inst_moveable += f->moveable;
        if (f->inst >= 0) g_sinst[f->inst].moveable = (uint8_t)f->moveable;
        g_scn.billboards += f->face == 1;
        g_scn.stamps += f->face == 2;
        g_scn.own_poses += f->inst >= 0 && g_sinst[f->inst].own;
    }
    if (f->kind == 5) g_scn.groups++;
    if (f->kind == 6) {
        g_scn.mappers++;
        /* No TrackingIns: the game's reader of the Reflector lines goes on past this block. */
        if (!f->req) {
            *swallow = 1;
            g_rmap_swallow = f->gi;
        }
    }
    if (f->srec >= 0 && g_srec) {
        /* The game's search order is the order the blocks close (children before their parent). */
        g_srec[f->srec].close = g_srec_closes++;
        memcpy(g_srec[f->srec].pos, f->pos, sizeof(f->pos));
    }
}

/* parse_scn_text's reading: the blocks open, the block an opening line announces, the light being read. */
typedef struct ScnParse {
    Frame *stack;
    int cap, depth;
    int pending; /* the kind of block (Frame.kind) the line just read opens, 0 none */
    char pending_name[64];
    int pending_obj, pending_num, pending_main;
    int swallow; /* a ReflectionMapper block closed before its TrackingIns: the game reads on to the next '}' */
    ScnLight light;
} ScnParse;

/* A line that announces a block: an Instance=, a View=, a Light=, a Group= or a ReflectionMapper= (the block opens
   at the line's end); in a Group= or ReflectionMapper= block, a line naming instances. */
static void scn_announce(ScnRead *rd, ScnParse *ps, Frame *top, const char *p) {
    char value[96];
    if (top && (top->kind == 5 || top->kind == 6)) {
        /* A Group= or ReflectionMapper= block: its lines name instances, they make none. */
        if (top->kind == 6 && scn_find(p, "TrackingIns")) top->req = 1;
        if (top->kind == 6) rmap_line(top->gi, p);
        if (top->kind == 5 && top->gi >= 0) scg_line(top->gi, p);
    } else if (scn_value(p, "Instance", ps->pending_name, sizeof(ps->pending_name))) {
        /* Every Instance= line of a free object's type numbers it in that type, in file order (spec 4.1). */
        ps->pending = 1;
        ps->pending_obj = objects_type_of(ps->pending_name);
        ps->pending_num = ps->pending_obj >= 0 ? rd->obj_counter[ps->pending_obj]++ : -1;
    } else if (scn_value(p, "View", value, sizeof(value))) {
        ps->pending = strcasecmp(value, "rearview") == 0 ? 4 : 2;
        ps->pending_main = strcasecmp(value, "mainview") == 0;
        /* The rear view exists only with this view (the game looks for REARVIEW; spec_retros_cockpit 1.8). */
        if (ps->pending == 4) cockpit_mirror_view();
    } else if (scn_find(p, "Light")) {
        ps->pending = 3;
        if (!scn_value(p, "Light", ps->light.name, sizeof(ps->light.name))) ps->light.name[0] = 0;
    } else if (!ps->depth && scn_value(p, "Group", ps->pending_name, sizeof(ps->pending_name))) {
        ps->pending = 5;
    } else if (!ps->depth && scn_value(p, "ReflectionMapper", ps->pending_name, sizeof(ps->pending_name))) {
        ps->pending = 6;
    }
}

/* The block a line announced opens, under the innermost one; 0 when there is no memory for it. */
static int scn_open_block(ScnRead *rd, ScnParse *ps) {
    Frame *parent = ps->depth ? &ps->stack[ps->depth - 1] : 0;
    Frame *f;
    if (ps->depth >= ps->cap) {
        int ncap = ps->cap ? ps->cap * 2 : 32;
        Frame *grown = realloc(ps->stack, (size_t)ncap * sizeof(Frame));
        if (!grown) return 0;
        ps->stack = grown;
        ps->cap = ncap;
        parent = ps->depth ? &ps->stack[ps->depth - 1] : 0;
    }
    f = &ps->stack[ps->depth++];
    memset(f, 0, sizeof(*f));
    f->kind = ps->pending;
    f->mainview = ps->pending_main;
    f->sky = (parent && parent->sky) || (ps->pending == 1 && strcasecmp(ps->pending_name, "SKYBOXI") == 0);
    f->skip = parent ? parent->skip : 0;
    f->vis = parent ? parent->vis : 0;
    f->req = ps->pending == 6 ? 0 : -1;
    f->req_first = *rd->count;
    f->obj_type = ps->pending == 1 ? ps->pending_obj : -1;
    f->obj_number = ps->pending == 1 ? ps->pending_num : -1;
    f->dyn = parent ? parent->dyn : -1;
    f->inst = -1;
    f->winst = -1;
    f->wmesh_first = g_wmesh_n;
    str_copy(f->name, sizeof(f->name), ps->pending == 1 ? ps->pending_name : "");
    /* The sky's blocks (spec_ciel 2.1, 4.1). */
    f->srec = ps->pending == 1 ? sky_rec_open(ps->pending_name, parent ? parent->srec : -1, parent == 0) : -1;
    if (ps->pending == 5 || ps->pending == 6) str_copy(f->group, sizeof(f->group), ps->pending_name);
    /* A Group= block: the scene's group, in the order of the blocks. */
    f->gi = ps->pending == 5 ? scg_new(ps->pending_name) : ps->pending == 6 ? rmap_new(ps->pending_name) : -1;
    if (ps->pending == 1 && !f->skip) f->inst = sinst_new(parent && parent->kind == 1 ? parent->inst : -1);
    /* An instance inside one Track Detail leaves out: its node of the water map's poses, under its parent's. */
    if (ps->pending == 1 && f->skip && !(parent && parent->kind == 1 && parent->winst < 0)) {
        f->winst = scn_water_node(parent && parent->kind == 1 ? parent->winst : -1, -1, 0, 0);
    }
    f->sv = ps->pending == 1 && g_survey.on ? sv_inst_open(ps->pending_name, parent && parent->kind == 1 ? parent->sv : -1, ps->depth - 1) : -1;
    /* Its name, for the groups' search (the game keeps every instance's). */
    if (f->inst >= 0) g_sinst[f->inst].name_off = scg_pool_add(ps->pending_name);
    /* The glow it is in (spec_eclairage 5: NIGHTLIGHT<suffix>GLOW, itself or a parent). */
    f->glow[0] = 0;
    if (ps->pending == 1 && strlen(ps->pending_name) > 14 && strncasecmp(ps->pending_name, "NIGHTLIGHT", 10) == 0 &&
        strcasecmp(ps->pending_name + strlen(ps->pending_name) - 4, "GLOW") == 0) {
        str_copy(f->glow, sizeof(f->glow), ps->pending_name);
    } else if (parent) {
        str_copy(f->glow, sizeof(f->glow), parent->glow);
    }
    if (ps->pending == 3) {
        /* A light: the game's defaults; no installed SCN has a light inside an instance. */
        ps->light.type = 0;
        ps->light.active = 1;
        ps->light.moveable = 0;
        ps->light.range = 100.0f;
        ps->light.intensity = 1.0f;
        ps->light.hotspot = 0.0f;
        memcpy(ps->light.pos, f->pos, sizeof(ps->light.pos));
        memset(ps->light.dir, 0, sizeof(ps->light.dir));
        memset(ps->light.color, 0, sizeof(ps->light.color));
    }
    ps->pending = ps->pending_main = 0;
    ps->pending_obj = ps->pending_num = -1;
    return 1;
}

/* The port's track animations (PORTING "Track animations of the port"; the game ignores these keys), each kept when
   its choice is on: SwayMaterial=<material> Fact=(x, y) [Push=(radius, strength)] [Weight=Height|U|-U|V|-V]
   (track_motion.h: the sway's wind factors, its lean away from the cars, what it grows with);
   FlagMaterial=<material> Wave=(amplitude, waves, speed) [Weight=U|-U|V|-V];
   EffectKind=<name> Reaction=<a TDF line of dust, dirt or tiresmoke> (track_fx.h);
   Effect=<kind> Pos=(x, y, z) Rate=<puffs a second> [Vel=(x, y, z)] [Spread=<m>] [Intensity=<0..1>] [Reach=<m>]. */
static void scn_animation_line(const char *p) {
    char value[96], w[16] = "";
    const char *rx = scn_find(p, "Reaction");
    if (scn_value(p, "SwayMaterial", value, sizeof(value)) && value[0]) {
        float v[4] = {1.0f, 1.0f, 0.0f, 0.0f};
        scn_floats(p, "Fact", v, 2);
        scn_floats(p, "Push", v + 2, 2);
        scn_value(p, "Weight", w, sizeof(w));
        motion_add(MOTION_SWAY, value, v, w);
    }
    if (scn_value(p, "FlagMaterial", value, sizeof(value)) && value[0]) {
        float v[4] = {0.2f, 1.0f, 6.0f, 0.0f};
        scn_floats(p, "Wave", v, 3);
        scn_value(p, "Weight", w, sizeof(w));
        motion_add(MOTION_FLAG, value, v, w);
    }
    /* (the reaction's text from its key on, as a TDF's line) */
    if (scn_value(p, "EffectKind", value, sizeof(value)) && value[0] && rx)
        trackfx_kind(value, rx - strlen("Reaction="));
    if (scn_value(p, "Effect", value, sizeof(value)) && value[0]) {
        float pos[3], vel[3] = {0.0f, 0.0f, 0.0f}, rate = 0.0f, spread = 0.0f, intensity = 1.0f, reach = 600.0f;
        if (scn_floats(p, "Pos", pos, 3) == 3 && scn_floats(p, "Rate", &rate, 1) == 1) {
            scn_floats(p, "Vel", vel, 3);
            scn_floats(p, "Spread", &spread, 1);
            scn_floats(p, "Intensity", &intensity, 1);
            scn_floats(p, "Reach", &reach, 1);
            trackfx_place(value, pos, rate, vel, spread, intensity, reach);
        }
    }
}

/* A line outside any block: the files included, the search paths, the scene's colours, fog and plane. */
static void scn_scene_line(ScnRead *rd, const char *p) {
    char value[96];
    char path_value[PATH_CAP];
    float c[4];
    if (scn_value(p, "IncludeFile", value, sizeof(value)) && value[0]) scn_include(value, rd, 0);
    if (port_on(PORT_STREAM_REGIONS) && scn_value(p, "StreamRegion", value, sizeof(value)) && value[0]) {
        /* A region of the scene (port choice ~Stream Regions; the game ignores the key): its file read in place when
           its box comes near the layout's path (track_stream.c). */
        float box[4], within = -1.0f, beyond = -1.0f;
        if (scn_floats(p, "Box", box, 4) == 4) {
            scn_floats(p, "Within", &within, 1);
            scn_floats(p, "Beyond", &beyond, 1);
            if (stream_region_wanted(box, within, beyond)) scn_include(value, rd, 1);
        }
    }
    if (port_on(PORT_DRIVE_REGIONS) && scn_value(p, "DriveRegion", value, sizeof(value)) && value[0]) {
        /* A region loaded while driving (port choice ~Drive Regions; the game ignores the key): kept when its box
           passes the path's rule, its collision built around the cars during the session (track_drive.c). Reach=: how
           near a car makes it part of the ground, 300 m without one. */
        float box[4], within = -1.0f, beyond = -1.0f, reach = 300.0f;
        if (scn_floats(p, "Box", box, 4) == 4) {
            scn_floats(p, "Within", &within, 1);
            scn_floats(p, "Beyond", &beyond, 1);
            scn_floats(p, "Reach", &reach, 1);
            if (stream_region_drive(box, within, beyond)) drive_region_add(value, box, reach);
        }
    }
    if (port_on(PORT_VIEW_REGIONS) && scn_value(p, "ViewRegion", value, sizeof(value)) && value[0]) {
        /* A region seen while driving (port choice ~View Regions; the game ignores the key): kept when its box passes
           the path's rule, drawn around the camera during the session (track_view.c). Reach=: how near the camera
           shows it, 800 m without one; Hides=: the regions it hides once shown. */
        float box[4], within = -1.0f, beyond = -1.0f, reach = 800.0f;
        char hides[400] = "";
        if (scn_floats(p, "Box", box, 4) == 4) {
            scn_floats(p, "Within", &within, 1);
            scn_floats(p, "Beyond", &beyond, 1);
            scn_floats(p, "Reach", &reach, 1);
            scn_value(p, "Hides", hides, sizeof(hides));
            if (stream_region_view(box, within, beyond)) view_region_add(value, box, reach, hides);
        }
    }
    scn_animation_line(p);
    if (scn_window_value(p, "SearchPath", path_value, sizeof(path_value))) {
        int ok = mas_search_path(&g_files, path_value) > 0;
        if (g_survey.on) sv_window(0, path_value, ok, ok ? g_files.dirs[g_files.dir_count - 1].path : "");
    }
    if (scn_window_value(p, "MASFile", path_value, sizeof(path_value))) {
        int ok = mas_search_mas(&g_files, path_value);
        if (g_survey.on) sv_window(1, path_value, ok, ok ? g_files.mas[g_files.mas_count - 1].path : "");
    }
    if (scn_value(p, "GroupMethod", value, sizeof(value))) {
        /* DYNAMIC on 7 letters, LINKSINGLE on 10; anything else leaves the method. */
        if (strncasecmp(value, "DYNAMIC", 7) == 0) g_scn.group_method = 0x2000;
        else if (strncasecmp(value, "LINKSINGLE", 10) == 0) g_scn.group_method = 0x1000;
    }
    if (scn_floats(p, "AmbientColor", c, 3) == 3) {
        g_scene.ambient[0] = c[0] / 255.0f;
        g_scene.ambient[1] = c[1] / 255.0f;
        g_scene.ambient[2] = c[2] / 255.0f;
    }
    /* FogMode LINEAR / EXP / EXP2 (spec_shaders 5.8): 1, 2, 3; anything else none. */
    if (scn_value(p, "FogMode", value, sizeof(value))) {
        g_fog = strcasecmp(value, "LINEAR") == 0 ? 1 : strcasecmp(value, "EXP") == 0 ? 2 : strcasecmp(value, "EXP2") == 0 ? 3 : 0;
    }
    if (scn_floats(p, "FogDensity", c, 1) == 1) g_fog_density = c[0];
    if (scn_floats(p, "FogIn", c, 1) == 1) g_fog_in = c[0];
    if (scn_floats(p, "FogOut", c, 1) == 1) g_fog_out = c[0];
    /* MaxShadowRange (spec_ombres 1.5): how far from the camera a shadow is still made and projected. */
    if (scn_floats(p, "MaxShadowRange", c, 1) == 1) g_max_shadow_range = c[0];
    /* SkyFogDistance=(d) (port choice ~Sky Fog Distance, PORTING "Large scenes"): the sky's veil taken at d metres. */
    if (port_on(PORT_SKY_FOG_DISTANCE) && scn_floats(p, "SkyFogDistance", c, 1) == 1 && c[0] > 0.0f)
        g_sky_fog_distance = c[0];
    if (scn_floats(p, "FogColor", c, 3) == 3) {
        g_fog_color[0] = c[0] / 255.0f;
        g_fog_color[1] = c[1] / 255.0f;
        g_fog_color[2] = c[2] / 255.0f;
    }
    /* The scene's plane of reflection (spec_scene_reflets 5.1). */
    if (scn_floats(p, "ReflectPlane", c, 4) == 4) g_scn.plane_on = reflect_plane(c, g_scn.plane);
}

/* A line of the main view's block or of the rear view's. */
static void scn_view_line(ScnRead *rd, const Frame *top, const char *p) {
    char value[96];
    /* The main view (until its block closes) and the rear view, a child of it in every installed SCN. */
    float v[3];
    int rear = top->kind == 4;
    if (!rear && !rd->view_done && scn_floats(p, "FOV", v, 2) == 2) {
        g_scene.fov_y = v[1];
    }
    if (scn_floats(p, "ClipPlanes", v, 2) == 2) {
        if (rear) {
            g_rear_near = v[0];
            g_rear_far = v[1];
        } else if (!rd->view_done) {
            g_scene.near_plane = v[0];
            g_scene.far_plane = v[1];
        }
    }
    /* Clear and Color (spec_scene_reflets 8). */
    if ((rear || !rd->view_done) && scn_value(p, "Clear", value, sizeof(value))) {
        g_scn.clear[rear] = strcasecmp(str_trim(value), "TRUE") == 0;
    }
    if ((rear || !rd->view_done) && scn_floats(p, "Color", v, 3) == 3) {
        g_scn.color[rear][0] = (float)file_ftoi(v[0]) / 255.0f;
        g_scn.color[rear][1] = (float)file_ftoi(v[1]) / 255.0f;
        g_scn.color[rear][2] = (float)file_ftoi(v[2]) / 255.0f;
    }
}

/* A line of a light's block, and the scene's first directional light. */
static void scn_light_line(ScnRead *rd, ScnLight *light, const Frame *top, const char *p) {
    if (top && top->kind == 3) {
        /* Every light of the scene (spec_eclairage 1.1). */
        float v[3];
        char w[32];
        if (scn_value(p, "Type", w, sizeof(w))) {
            light->type = strcasecmp(w, "DIRECTIONAL") == 0 ? OMNI_DIRECTIONAL : strcasecmp(w, "OMNI") == 0 ? OMNI_OMNI
                         : strcasecmp(w, "VOLUME") == 0 ? OMNI_VOLUME : strcasecmp(w, "SPOT") == 0 ? OMNI_SPOT : 0;
        }
        if (scn_floats(p, "Pos", v, 3) == 3) {
            int k;
            for (k = 0; k < 3; k++) light->pos[k] = top->pos[k] + v[k];
        }
        if (scn_floats(p, "Color", v, 3) == 3) {
            int k;
            for (k = 0; k < 3; k++) light->color[k] = v[k] / 255.0f;
        }
        /* Range=(a, b): b is the range, a is not used; a single value leaves the default (the reader's second slot). */
        if (scn_floats(p, "Range", v, 2) == 2) light->range = v[1];
        if (scn_floats(p, "Intensity", v, 1) == 1) light->intensity = v[0];
        /* A spot's direction and cone (spec 1.1, 3.4: ~Spot Lights lights with them) */
        if (scn_floats(p, "Dir", v, 3) == 3) memcpy(light->dir, v, sizeof(light->dir));
        if (scn_floats(p, "Hotspot", v, 1) == 1) light->hotspot = v[0];
        if (scn_value(p, "Active", w, sizeof(w))) {
            if (strcasecmp(w, "TRUE") == 0) light->active = 1;
            else if (strcasecmp(w, "FALSE") == 0) light->active = 0;
        }
        if (scn_value(p, "Moveable", w, sizeof(w))) {
            if (strcasecmp(w, "TRUE") == 0) light->moveable = 1;
            else if (strcasecmp(w, "FALSE") == 0) light->moveable = 0;
        }
    }
    if (top && top->kind == 3 && !rd->light_done && scn_is(p, "Type", "DIRECTIONAL")) {
        float v[3];
        if (scn_floats(p, "Dir", v, 3) == 3) {
            g_scene.light_dir[0] = v[0];
            g_scene.light_dir[1] = v[1];
            g_scene.light_dir[2] = v[2];
        }
        if (scn_floats(p, "Color", v, 3) == 3) {
            g_scene.light_color[0] = v[0] / 255.0f;
            g_scene.light_color[1] = v[1] / 255.0f;
            g_scene.light_color[2] = v[2] / 255.0f;
        }
        rd->light_done = 1;
    }
}

/* Scale=(s) or Scale=(sx,sy,sz) on an instance's line (port choice ~Instance Scale; PORTING "Large scenes: regions,
   shared meshes, scaled instances and height grids (port choices)"): kept in the block's frame, a factor of 0 or less
   taken as 1. 1 when the line gave one. The game has no such key and ignores it. */
static int scn_scale_line(const char *p, Frame *top) {
    float v[3];
    int n, k;
    if (!port_on(PORT_INSTANCE_SCALE)) return 0;
    n = scn_floats(p, "Scale", v, 3);
    if (n != 1 && n != 3) return 0;
    for (k = 0; k < 3; k++) {
        float f = v[n == 3 ? k : 0];
        top->scale[k] = f > 0.0f ? f : 1.0f;
    }
    top->scaled = 1;
    return 1;
}

/* A turn's rows (row vectors: row k is the model's axis k) times the model's own factors. */
static void scale_rows(float rows[9], const float scale[3]) {
    int k;
    for (k = 0; k < 9; k++) rows[k] *= scale[k / 3];
}

/* An instance's own line, not a MeshFile one (spec 1.4; spec_scene_reflets 1.2). */
static void scn_instance_line(ScnRead *rd, const ScnParse *ps, Frame *top, const char *p) {
    char value[96];
    /* An instance line (spec 1.4; spec_scene_reflets 1.2). */
    const Frame *parent = ps->depth > 1 ? &ps->stack[ps->depth - 2] : 0;
    int r;
    float v[4];
    if (scn_value(p, "VisGroups", value, sizeof(value))) {
        /* A bit outside the load mask drops the instance and its whole block; the rest is kept for the run mask. */
        const char *vg = value[0] == '(' ? value + 1 : value;
        unsigned vis = (unsigned)strtoul(vg, 0, 10);
        if (vis & ~visgroup_mask()) {
            /* Its node of the water map's poses: the pose its lines gave so far, under the instance above it. */
            if (!top->skip && top->inst >= 0) {
                const ScnInst *si = &g_sinst[top->inst];
                top->winst = scn_water_node(-1, si->parent, si->local, si->own);
            }
            top->skip = 1;
        }
        top->vis |= vis;
        for (r = top->req_first; r < *rd->count; r++) (*rd->reqs)[r].vis |= vis;
        if (top->dyn >= 0 && !(parent && parent->kind == 1 && parent->dyn == top->dyn)) g_dyn[top->dyn].vis |= vis;
    }
    /* Moveable, Stamp, Billboard: TRUE sets, another value takes off (Stamp and Billboard their own flag only,
       the moveable one stays). */
    if (scn_value(p, "Moveable", value, sizeof(value))) top->moveable = strcasecmp(str_trim(value), "TRUE") == 0;
    if (scn_value(p, "Stamp", value, sizeof(value))) {
        if (strcasecmp(str_trim(value), "TRUE") == 0) top->face |= 2, top->moveable = 1;
        else top->face &= ~2;
    }
    if (scn_value(p, "Billboard", value, sizeof(value))) {
        if (strcasecmp(str_trim(value), "TRUE") == 0) top->face |= 1, top->moveable = 1;
        else top->face &= ~1;
    }
    if (top->face == 3) top->face = 2; /* both: the Stamp is tested first */
    if (!top->skip) frame_dyn(top, parent && parent->kind == 1 ? parent : 0);
    /* Render= on an instance's own line (its branch of the lines without MeshFile): a value other than TRUE
       sets the instance's flag 0x40000, TRUE clears it. A mesh whose instance has the flag fails the view's
       test (the game reads it through the mesh's instance, +0x15C) and is not drawn, wherever the line stands
       in the block (the test reads the flag at each frame: applied to the meshes met before at the block's
       close); its collision stays; the children are instances of their own and stay drawn (the game hides "the
       instance alone" by the same flag, spec_ciel 3.2). Visible= is a MeshFile line's only. */
    if (scn_value(p, "Render", value, sizeof(value))) top->unrendered = strcasecmp(str_trim(value), "TRUE") != 0;
    if (scn_value(p, "Special2", value, sizeof(value))) top->special2 = atoi(value[0] == '(' ? value + 1 : value);
    /* An instance's ReflectPlane is its own and the scene's; the game reads it into the same numbers as Pos,
       which a later Orient line then takes as the place. */
    if (scn_floats(p, "ReflectPlane", v, 4) == 4) {
        g_scn.plane_on = reflect_plane(v, g_scn.plane);
        top->pos[0] = v[0];
        top->pos[1] = v[1];
        top->pos[2] = v[2];
    }
    if (scn_floats(p, "Planes", v, 1) == 1 && v[0] <= 4.0f) g_scn.planes_small++;
    /* Pos / Orient: the instance's pose is the pair as the lines left them; it replaces the GMT's (spec 2). Scale (a
       port choice, ~Instance Scale) scales it along the model's own axes. */
    {
        int has_pos = scn_floats(p, "Pos", v, 3), has_ang, has_scale = scn_scale_line(p, top);
        if (has_pos) {
            int k;
            for (k = 0; k < has_pos; k++) top->pos[k] = v[k];
        }
        has_ang = scn_floats(p, "Orient", v, 3);
        if (has_ang) {
            int k;
            for (k = 0; k < has_ang; k++) top->ang[k] = v[k];
        }
        if ((has_pos || has_ang || has_scale) && top->inst >= 0) {
            ScnInst *si = &g_sinst[top->inst];
            instance_pose(top->pos, top->ang, top->scaled ? top->scale : 0, si->local);
            si->own = 1;
        }
        if ((has_pos || has_ang) && top->winst >= 0) {
            ScnWaterNode *wn = &g_wnode[top->winst];
            ypr_rows(top->ang, wn->local);
            wn->local[9] = top->pos[0];
            wn->local[10] = top->pos[1];
            wn->local[11] = top->pos[2];
            wn->own = 1;
        }
    }
    /* A response of the vehicle's (spec_collisions_joueur 26): timing or pit events. An instance named as one
       of the five triggers is made one at its block's close, every mesh of it (trigger_close); another one with
       such a response keeps the port's older rule (its last mesh answers instead of a wall). */
    if (scn_value(p, "Response", value, sizeof(value)) && ci_contains(value, "VEHICLE") &&
        (ci_contains(value, "TIMING") || ci_contains(value, "PITSTOP"))) {
        top->resp = 1;
        if (!trigger_for(top->name) && top->req >= 0 && (*rd->reqs)[top->req].lod_in <= 0.0f) {
            MeshReq *tq = &(*rd->reqs)[top->req];
            tq->trigger = 0;
            tq->flags = MESH_HIDDEN;
            tq->moveable = 0;
            if (top->inst >= 0) g_sinst[top->inst].trigger = 1;
        }
    }
}

/* A line that sets up a mesh: MeshFile=, or HeightFile= (port choice ~Height Grids: a grid of heights, track_hgt.c;
   the game has no such key and ignores the line). */
static int scn_mesh_key(const char *p) {
    return scn_find(p, "MeshFile") || (port_on(PORT_HEIGHT_GRIDS) && scn_find(p, "HeightFile"));
}

/* A MeshFile line of an instance kept: its mesh's request. */
static void scn_mesh_line(ScnRead *rd, Frame *top, const char *p) {
    char value[96];
    /* A MeshFile line sets up its mesh (spec 1.4). An instance is in the fixed collision list only when its first
       mesh is CollTarget (spec_collisions_joueur 3.1), and never when moveable. A ShadowObject is never drawn: it is
       the shadow's mesh when the scene makes the shadows of its instance's category (the fixed ones for a fixed
       instance, the moving ones for a Moveable one, spec_ombres 1.2), else it is kept only for its collision. */
    MeshReq *q = &(*rd->reqs)[*rd->count];
    float lod[1] = {0}, lod_out[1] = {0};
    int coll = scn_is(p, "CollTarget", "TRUE");
    int hat = scn_is(p, "HATTarget", "TRUE");
    ShadowSpec shadow;
    char blot[64] = "";
    int cast = scn_shadow(p, "ShadowObject", &shadow, blot, sizeof(blot)) ? 2
               : scn_shadow(p, "ShadowCaster", &shadow, blot, sizeof(blot)) ? 1 : 0;
    int made = cast && shadows_category(top->moveable);
    int recv = shadows_level() > 0 && scn_receiver(p) && (!top->moveable || shadows_mobile_receivers());
    int hidden = scn_is(p, "Visible", "FALSE") || scn_is(p, "Render", "FALSE") || cast == 2 || top->unrendered;
    int drawn = !hidden;
    int moving = top->moveable || top->dyn >= 0;
    int object = top->moveable && top->obj_type >= 0;
    int mesh_index = top->meshes, mesh_coll = coll;
    float zb[1];
    if (top->meshes++ == 0) top->coll_first = coll;
    /* The fixed list takes an instance whose first mesh is CollTarget; a trigger's every CollTarget mesh is
       tested whatever its first. */
    if (!top->coll_first && !trigger_for(top->name)) coll = 0;
    /* The instance's CollTarget bit: each line that gives the key sets or clears it. */
    if (top->inst >= 0 && scn_value(p, "CollTarget", value, sizeof(value))) g_sinst[top->inst].coll_bit = strcasecmp(str_trim(value), "TRUE") == 0;
    memset(q, 0, sizeof(*q));
    q->mesh_index = mesh_index;
    q->mesh_coll = (uint8_t)mesh_coll;
    q->game_loads = g_scn_loads;
    scn_floats(p, "LODIn", lod, 1);
    scn_floats(p, "LODOut", lod_out, 1);
    if (!scn_value(p, "MeshFile", q->file, sizeof(q->file))) {
        q->height = (uint8_t)scn_value(p, "HeightFile", q->file, sizeof(q->file));
    }
    q->lod_in = lod[0];
    q->lod_out = lod_out[0];
    q->depth_push = scn_depth_push(p);
    g_scn.depth_push += q->depth_push > 0.0f;
    q->pit = pit_object(top->name);
    if (q->pit >= 1 + PIT_BOX * PIT_OBJ_PITS && q->pit < 1 + (PIT_BOX + 1) * PIT_OBJ_PITS) {
        g_box_inst[q->pit - 1 - PIT_BOX * PIT_OBJ_PITS] = 1;
    }
    q->vis = top->vis;
    q->light = signal_kind(top->name);
    q->moveable = moving;
    q->obj_type = object ? top->obj_type : -1;
    q->obj_number = object ? top->obj_number : -1;
    /* A free object keeps its ROTATE law too (spec_scene_reflets 4, SIGNROTATEX...). */
    q->dyn = top->dyn;
    str_copy(q->name, sizeof(q->name), top->name);
    /* The first mesh of a Special2 instance sounds (spec_son 7); so does the HELICOPTER instance's. */
    q->special2 = top->meshes != 1 ? 0 : strcasecmp(top->name, "HELICOPTER") == 0 ? 200 : top->special2;
    q->sky_rec = top->srec;
    q->inst = top->inst;
    q->region = rd->region;
    q->reflect = -1;
    /* Loading the mesh poses the instance at the GMT's own pivot and turn: a Pos / Orient line before it is
       undone. */
    if (top->inst >= 0) g_sinst[top->inst].own = 0;
    if (scn_value(p, "Reflect", value, sizeof(value))) {
        q->reflect = strcasecmp(str_trim(value), "TRUE") == 0;
        g_scn.reflect_meshes += q->reflect;
    }
    if (scn_floats(p, "ZBias", zb, 1) == 1 && zb[0] != 0.0f) g_scn.zbias++;
    if (scn_is(p, "ZBuffer", "FALSE")) g_scn.zbuffer_off++;
    q->inst_meshes = 0;
    str_copy(q->glow, sizeof(q->glow), top->glow);
    /* A sounding object's mesh is read for its place alone (spec_son 7: the crowd's regions are not drawn). */
    if (made) {
        q->cast = (uint8_t)cast;
        q->shadow = shadow;
        str_copy(q->blot, sizeof(q->blot), blot);
    }
    q->recv = (uint8_t)(recv && drawn ? (top->moveable ? 2 : 1) : 0);
    if (q->file[0] && lod[0] <= 0.0f && (drawn || coll || hat || object || made || q->special2 > 0)) {
        q->flags = (top->sky ? MESH_SKY : 0) | (hat ? MESH_HAT : 0) | (coll && !top->sky ? MESH_COLL : 0) | (drawn ? 0 : MESH_HIDDEN);
        q->trigger = 0;
        top->req = (*rd->count)++;
    } else if (q->file[0] && lod[0] > 0.0f && ((drawn && !top->sky) || (coll && !top->sky))) {
        /* A distant LOD stand-in is drawn; a CollTarget one is also in the collision: the game tests every
           CollTarget mesh of the instance, whatever its LOD (spec_collisions_joueur 25.3). */
        q->flags = (coll ? MESH_COLL : 0) | (drawn ? 0 : MESH_HIDDEN);
        q->trigger = 0;
        top->req = (*rd->count)++;
    } else {
        /* Not read by the port (hidden, without collision): a group may still need its vertices. */
        scg_note_unread(top->inst, q->file);
    }
    if (g_survey.on && top->sv >= 0) {
        unsigned bits = (mesh_coll ? SVM_COLL : 0) | (hat ? SVM_HAT : 0) | (scn_is(p, "Visible", "FALSE") ? SVM_VISFALSE : 0) |
                        (scn_is(p, "Render", "FALSE") ? SVM_RENDFALSE : 0) | (cast == 2 ? SVM_SHADOWOBJ : 0) |
                        (made ? SVM_SHADOWMADE : 0) | (scn_is(p, "Deformable", "TRUE") ? SVM_DEFORM : 0) | (top->sky ? SVM_SKY : 0);
        int read = top->req >= 0 && top->req == *rd->count - 1 && strcmp((*rd->reqs)[top->req].file, q->file) == 0 &&
                   (*rd->reqs)[top->req].mesh_index == mesh_index && (*rd->reqs)[top->req].inst == top->inst;
        sv_mesh_line(top->sv, q->file, bits, lod[0], lod_out[0], read ? top->req : -1, !q->file[0] ? SVW_NOFILE : read ? SVW_READ : SVW_UNREAD);
    }
}

/* The SCN, line by line as the game reads it (spec_circuits 1.1-1.6; spec_scene_reflets 1): keys without case; a line
   with MeshFile= sets up that mesh, any other line inside an Instance block sets up the instance. */
static void parse_scn_text(const char *text, ScnRead *rd) {
    ScnParse ps = {.pending_obj = -1, .pending_num = -1, .light = {.name = "", .type = 0, .active = 1, .moveable = 0,
                   .pos = {0, 0, 0}, .color = {0, 0, 0}, .range = 100.0f, .intensity = 1.0f}};
    const char *cursor = text;
    while (*cursor) {
        char line[512];
        char value[96];
        const char *p;
        Frame *top;
        int closing;
        cursor = next_line_uncommented(cursor, line, sizeof(line));
        p = skip_blanks(line);
        if (!*p) {
            continue;
        }
        /* The game's line rule (scn_closing): a closing line closes the innermost block and is read for nothing else;
           a block opens at its own line. */
        closing = scn_closing(line);
        if (ps.swallow) {
            /* The mapper's reader takes these lines for its Reflector= ones. */
            if (closing) ps.swallow = 0;
            else rmap_line(g_rmap_swallow, p);
            continue;
        }
        if (closing) {
            if (ps.depth > 0) {
                scn_close_block(rd, &ps.stack[ps.depth - 1], ps.depth, &ps.light, &ps.swallow);
                ps.depth--;
            }
            continue;
        }
        top = ps.depth ? &ps.stack[ps.depth - 1] : 0;
        scn_announce(rd, &ps, top, p);
        if (ps.pending && !scn_open_block(rd, &ps)) break;
        top = ps.depth ? &ps.stack[ps.depth - 1] : 0;
        if (ps.depth == 0) scn_scene_line(rd, p);
        else if ((top->kind == 2 && ps.depth == 1) || top->kind == 4) scn_view_line(rd, top, p);
        if (top && top->mainview) {
            /* The view MAINVIEW's ClipPlanes, its block's last such line: the far plane CamMan::Init puts into every
               vehicle camera (spec_reglages 4.1). */
            float v[2];
            if (scn_floats(p, "ClipPlanes", v, 2) == 2) g_main_view_far = v[1];
        }
        scn_light_line(rd, &ps.light, top, p);
        /* A MeshFile line of a kept instance: the game loads it (the loading screen's count). */
        if (top && top->kind == 1 && !top->skip && scn_mesh_key(p)) g_scn_loads++;
        if (top && top->kind == 1 && !scn_mesh_key(p)) {
            scn_instance_line(rd, &ps, top, p);
        } else if (top && top->kind == 1 && top->skip) {
            /* An instance Track Detail leaves out (its VisGroups): read for the water map alone; the survey notes its
               line. */
            scn_water_mesh_line(top, p);
            if (g_survey.on && top->sv >= 0 && scn_value(p, "MeshFile", value, sizeof(value))) {
                sv_mesh_line(top->sv, value, (scn_is(p, "CollTarget", "TRUE") ? SVM_COLL : 0) | (scn_is(p, "HATTarget", "TRUE") ? SVM_HAT : 0), 0, 0, -1,
                             SVW_DETAIL);
            }
        } else if (top && top->kind == 1 && !top->skip && !req_room(*rd->count)) {
            /* No memory for one more mesh: not loaded, and said (track_load's collision check). */
            g_cc.scn_over++;
            if (g_survey.on && top->sv >= 0 && scn_value(p, "MeshFile", value, sizeof(value))) sv_mesh_line(top->sv, value, 0, 0, 0, -1, SVW_NOMEM);
        } else if (top && top->kind == 1 && !top->skip) {
            scn_mesh_line(rd, top, p);
        }
    }
    free(ps.stack);
}

/* Each request's pose (spec_scene_reflets 2): its instance's given pose (Pos / Orient after the last MeshFile) times the
   given poses above it. A pose taken from a GMT's own pivot is the one already in the vertices; a parent's GMT pivot is
   not composed into its children (the only installed one is skyboxi's: the sky is placed by its own rule). */
static void scn_poses(MeshReq *reqs, int count) {
    int i;
    for (i = 0; i < count; i++) {
        MeshReq *q = &reqs[i];
        int s = q->inst, above = 0;
        float w[12];
        pose_identity(w);
        q->own = s >= 0 && g_sinst[s].own;
        while (s >= 0) {
            if (g_sinst[s].own) {
                pose_mul(w, g_sinst[s].local, w);
                if (s != q->inst) above = 1;
            }
            s = g_sinst[s].parent;
        }
        q->posed = q->own || above;
        memcpy(q->pose, w, sizeof(w));
    }
}

int parse_scn(const char *text, const char *scn_dir, MeshReq **reqs, int *count) {
    ScnRead rd;
    char root[PATH_CAP];
    char base[320];
    memset(&rd, 0, sizeof(rd));
    rd.reqs = reqs;
    rd.count = count;
    scene_folders(scn_dir, root, sizeof(root), base, sizeof(base));
    g_scn_loads = 0;
    shaders_init(root);
    shaders_track_gfx(scn_dir);
    mas_search_free(&g_files);
    mas_search_init(&g_files, root, base);
    memset(&g_scn, 0, sizeof(g_scn));
    g_scn.color[0][0] = g_scn.color[0][1] = g_scn.color[0][2] = 72.0f / 255.0f;
    g_scn.color[1][0] = g_scn.color[1][1] = g_scn.color[1][2] = 72.0f / 255.0f;
    rmap_clear();
    scn_water_free();
    parse_scn_text(text, &rd);
    /* the port's track animations its lines gave (track_motion.h, track_fx.h), in the log */
    motion_log();
    trackfx_log();
    /* The groups take what they name (spec_scene_reflets 6), the reflection mappers theirs (5.4), then the names go. */
    scg_resolve(reqs, count);
    rmap_resolve();
    scg_names_free();
    scn_poses(*reqs, *count);
    scn_water_poses();
    return *count;
}

/* The move from a mesh's vertices as gmt.c laid them (the GMT's own matrix) to the scene's (spec_scene_reflets 2):
   0 when there is none. */
int req_move(const MeshReq *req, const GmtMesh *mesh, float mv[12]) {
    if (!req->posed) return 0;
    if (req->own) mesh_pose_move(mesh, req->pose, mv);
    else memcpy(mv, req->pose, 12 * sizeof(float));
    return 1;
}

void mesh_pose_move(const GmtMesh *mesh, const float pose[12], float mv[12]) {
    /* Undo the GMT's own pose (rows: an orthonormal turn), then the instance's given one. */
    float undo[12];
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) undo[i * 3 + j] = mesh->basis[j * 3 + i];
    for (j = 0; j < 3; j++) undo[9 + j] = -(mesh->origin[0] * undo[j] + mesh->origin[1] * undo[3 + j] + mesh->origin[2] * undo[6 + j]);
    pose_mul(undo, pose, mv);
}

void instance_pose(const float pos[3], const float ang[3], const float *scale, float pose[12]) {
    ypr_rows(ang, pose);
    if (scale) scale_rows(pose, scale);
    pose[9] = pos[0];
    pose[10] = pos[1];
    pose[11] = pos[2];
}

void move_point(const float mv[12], float *p) {
    float x = p[0], y = p[1], z = p[2];
    p[0] = x * mv[0] + y * mv[3] + z * mv[6] + mv[9];
    p[1] = x * mv[1] + y * mv[4] + z * mv[7] + mv[10];
    p[2] = x * mv[2] + y * mv[5] + z * mv[8] + mv[11];
}

static void move_dir(const float mv[12], float *p) {
    float x = p[0], y = p[1], z = p[2];
    p[0] = x * mv[0] + y * mv[3] + z * mv[6];
    p[1] = x * mv[1] + y * mv[4] + z * mv[7];
    p[2] = x * mv[2] + y * mv[5] + z * mv[8];
}

/* The largest length of a move's three rows when they are not unit: a pose scaled by Scale= (port choice ~Instance
   Scale); 0 for the game's poses, whose rows are a turn. */
static float move_scale(const float mv[12]) {
    float most = 0.0f;
    int k, scaled = 0;
    for (k = 0; k < 3; k++) {
        float n = sqrtf(mv[k * 3] * mv[k * 3] + mv[k * 3 + 1] * mv[k * 3 + 1] + mv[k * 3 + 2] * mv[k * 3 + 2]);
        if (fabsf(n - 1.0f) > 1e-3f) scaled = 1;
        if (n > most) most = n;
    }
    return scaled ? most : 0.0f;
}

/* The rows' cofactors (each row the cross product of the two others), as a move without a place: a normal moved by
   them is moved by the inverse transpose of the turn, up to its length; the normals of a scaled model so stay at right
   angles to its faces. */
static void move_cofactors(const float mv[12], float cof[12]) {
    int k;
    cof[9] = cof[10] = cof[11] = 0.0f;
    for (k = 0; k < 3; k++) {
        const float *a = mv + ((k + 1) % 3) * 3, *b = mv + ((k + 2) % 3) * 3;
        cof[k * 3] = a[1] * b[2] - a[2] * b[1];
        cof[k * 3 + 1] = a[2] * b[0] - a[0] * b[2];
        cof[k * 3 + 2] = a[0] * b[1] - a[1] * b[0];
    }
}

/* A scaled mesh's vertex: its normal moved by the cofactors and made unit, its tangents moved and made unit. */
static void move_scaled_vertex(const float mv[12], const float cof[12], float *vert, float *bump) {
    move_point(mv, vert);
    move_dir(cof, vert + 3);
    v3_unit(vert + 3, 0.0f);
    if (bump) {
        move_dir(mv, bump);
        move_dir(mv, bump + 3);
        v3_unit(bump, 0.0f);
        v3_unit(bump + 3, 0.0f);
    }
}

/* A mesh's vertices (place, normal, tangents) moved to its instance's pose; its pivot and turn follow. A pose scaled by
   Scale= (~Instance Scale) moves the normals by the inverse transpose, grows the sphere's radius by the largest factor
   and keeps the mesh's turn unit (PORTING "Large scenes: regions, shared meshes, scaled instances and height grids
   (port choices)"). */
void mesh_move(GmtMesh *mesh, const float mv[12]) {
    int i, v;
    float t[12], cof[12], grow = move_scale(mv);
    if (grow > 0.0f) move_cofactors(mv, cof);
    for (i = 0; i < mesh->prim_count; i++) {
        GmtPrim *prim = &mesh->prims[i];
        for (v = 0; v < prim->vcount; v++) {
            if (grow > 0.0f) {
                move_scaled_vertex(mv, cof, prim->verts + (size_t)v * 8, prim->bump ? prim->bump + (size_t)v * 6 : 0);
                continue;
            }
            move_point(mv, prim->verts + (size_t)v * 8);
            move_dir(mv, prim->verts + (size_t)v * 8 + 3);
            if (prim->bump) {
                move_dir(mv, prim->bump + (size_t)v * 6);
                move_dir(mv, prim->bump + (size_t)v * 6 + 3);
            }
        }
    }
    /* The file's sphere is where the vertices are (spec_eclairage 2.1): it moves with them. */
    move_point(mv, mesh->sphere);
    if (grow > 0.0f) mesh->sphere[3] *= grow;
    memcpy(t, mesh->basis, 9 * sizeof(float));
    memcpy(t + 9, mesh->origin, 3 * sizeof(float));
    pose_mul(t, mv, t);
    if (grow > 0.0f) v3_unit(t, 0.0f), v3_unit(t + 3, 0.0f), v3_unit(t + 6, 0.0f);
    memcpy(mesh->basis, t, 9 * sizeof(float));
    memcpy(mesh->origin, t + 9, 3 * sizeof(float));
}
