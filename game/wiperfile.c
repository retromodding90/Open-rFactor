/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The wipers of one car model: the port's file and the text edits of its export (wiperfile.h). */
#include "wiperfile.h"
#include "carfile.h"
#include "common.h"
#include "mat4.h"
#include "vec3.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const k_wiper_game_names[WIPER_GAME_BLADES] = {"WIPERLEFT", "WIPERFIGHT"};

static int ieq_n(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}

/* Up to n numbers of "(a, b, c)" or "a, b, c": how many were read. */
static int floats_of(const char *v, float *out, int n) {
    int k = 0;
    const char *s = v;
    while (*s == ' ' || *s == '(') s++;
    while (k < n && *s) {
        char *end;
        float x = strtof(s, &end);
        if (end == s) break;
        out[k++] = x;
        s = end;
        while (*s == ' ' || *s == ',' || *s == '\t') s++;
    }
    return k;
}

static void unit3(float *a) {
    float l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (l > 1e-6f) {
        a[0] /= l;
        a[1] /= l;
        a[2] /= l;
    } else {
        a[0] = 0.0f;
        a[1] = 1.0f;
        a[2] = 0.0f;
    }
}

/* A View= value: Outside, Cockpit, else both (Both, or a word not known). */
static int view_of(const char *v) {
    int c = tolower((unsigned char)v[0]);
    return c == 'o' ? WIPER_VIEW_OUTSIDE : c == 'c' ? WIPER_VIEW_COCKPIT : WIPER_VIEW_BOTH;
}

void wiper_blade_default(WiperBlade *b) {
    memset(b, 0, sizeof(*b));
    b->axis[1] = 1.0f;
    b->rest[0] = 1.0f;
    b->angle[0] = 0.0f;
    b->angle[1] = 90.0f;
    b->rate = 90.0f;
    b->reach[0] = 0.15f;
    b->reach[1] = 0.45f;
    b->width = 0.012f;
}

int wiper_file_room(WiperFile *f, int n) {
    int k = f->cap;
    if (n > WIPER_BLADES_MAX || !LIST_ROOM(f->blade, f->cap, n)) return 0;
    for (; k < f->cap; k++) wiper_blade_default(&f->blade[k]);
    return 1;
}

void wiper_file_free(WiperFile *f) {
    free(f->blade);
    memset(f, 0, sizeof(*f));
}

int wiper_file_copy(WiperFile *to, const WiperFile *from) {
    WiperBlade *blade = to->blade;
    int cap = to->cap;
    if (to == from) return 1;
    if (!wiper_file_room(to, from->count)) {
        wiper_file_free(to);
        return 0;
    }
    blade = to->blade;
    cap = to->cap;
    *to = *from;
    to->blade = blade;
    to->cap = cap;
    if (from->count > 0) memcpy(blade, from->blade, sizeof(*blade) * (size_t)from->count);
    return 1;
}

int wiper_file_same(const WiperFile *a, const WiperFile *b) {
    return a->mode == b->mode && a->count == b->count && a->exported == b->exported && a->nglass == b->nglass &&
           strcmp(a->gen, b->gen) == 0 && strcmp(a->vehicle, b->vehicle) == 0 && strcmp(a->name, b->name) == 0 &&
           strcmp(a->date, b->date) == 0 && memcmp(a->glass, b->glass, sizeof(a->glass)) == 0 &&
           (a->count <= 0 || memcmp(a->blade, b->blade, sizeof(*a->blade) * (size_t)a->count) == 0);
}

int wiper_game_rank(const WiperFile *f, int k) {
    int j, r = 0;
    if (k < 0 || k >= f->count || !f->blade[k].game) return -1;
    for (j = 0; j < k; j++) r += f->blade[j].game != 0;
    return r < WIPER_GAME_BLADES ? r : -1;
}

int wiper_blade_turn(const WiperBlade *b, float axis[3], float angle[2]) {
    int over = b->angle[1] < b->angle[0];
    float way = over ? -1.0f : 1.0f;
    v3_scale(axis, b->axis, way);
    angle[0] = b->angle[0] * way;
    angle[1] = b->angle[1] * way;
    return over;
}

int wiper_blade_moved(const WiperBlade *b) {
    int k;
    for (k = 0; k < 3; k++) {
        if (b->move[k] != 0.0f || b->turn[k] != 0.0f) return 1;
    }
    return 0;
}

void wiper_blade_matrix(const WiperBlade *b, float m[16]) {
    static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float t[16];
    int a, k;
    memcpy(m, id, sizeof(id));
    /* T(centre + move) Rz Ry Rx T(-centre): x first */
    for (k = 0; k < 3; k++) m[12 + k] = b->centre[k] + b->move[k];
    for (a = 2; a >= 0; a--) {
        float r = b->turn[a] * 0.017453293f, c = cosf(r), s = sinf(r);
        int i = (a + 1) % 3, j = (a + 2) % 3;
        if (b->turn[a] == 0.0f) continue;
        memcpy(t, id, sizeof(id));
        t[i * 4 + i] = c;
        t[i * 4 + j] = s;
        t[j * 4 + i] = -s;
        t[j * 4 + j] = c;
        m4_mul_from_zero(m, m, t);
    }
    memcpy(t, id, sizeof(id));
    for (k = 0; k < 3; k++) t[12 + k] = -b->centre[k];
    m4_mul_from_zero(m, m, t);
}

void wiper_port_name(int k, char *out, size_t cap) {
    snprintf(out, cap, "ORWBLADE%d", k + 1);
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

int wiper_faces_parse(const char *text, uint32_t *face, int cap) {
    const char *s = text;
    int n = 0, i, o;
    while (s && *s && n < cap) {
        char *end;
        long prim, a, b;
        while (*s == ' ' || *s == ',') s++;
        prim = strtol(s, &end, 10);
        if (end == s || *end != ':') break;
        s = end + 1;
        a = strtol(s, &end, 10);
        if (end == s) break;
        s = end;
        b = a;
        if (*s == '-') {
            b = strtol(s + 1, &end, 10);
            if (end == s + 1) break;
            s = end;
        }
        if (prim < 0 || prim > 4095 || a < 0 || b < a || b > 0xFFFFF) break;
        for (; a <= b && n < cap; a++) face[n++] = WIPER_FACE(prim, a);
    }
    if (n > 1) qsort(face, (size_t)n, sizeof(uint32_t), cmp_u32);
    for (i = 0, o = 0; i < n; i++) {
        if (o && face[o - 1] == face[i]) continue;
        face[o++] = face[i];
    }
    return o;
}

size_t wiper_faces_text(const uint32_t *face, int n, char *out, size_t cap) {
    size_t o = 0;
    int i = 0;
    if (!cap) return 0;
    out[0] = 0;
    while (i < n) {
        int j = i, w;
        while (j + 1 < n && face[j + 1] == face[j] + 1 && WIPER_FACE_PRIM(face[j + 1]) == WIPER_FACE_PRIM(face[i])) j++;
        if (j > i)
            w = snprintf(out + o, cap - o, "%s%d:%d-%d", o ? "," : "", WIPER_FACE_PRIM(face[i]), WIPER_FACE_TRI(face[i]), WIPER_FACE_TRI(face[j]));
        else
            w = snprintf(out + o, cap - o, "%s%d:%d", o ? "," : "", WIPER_FACE_PRIM(face[i]), WIPER_FACE_TRI(face[i]));
        if (w < 0 || (size_t)w >= cap - o) {
            out[o] = 0;
            return 0;
        }
        o += (size_t)w;
        i = j + 1;
    }
    return o;
}

int wiper_mesh_eq(const char *a, const char *b) {
    const char *x = a, *y = b, *s;
    for (s = a; *s; s++) {
        if (*s == '/' || *s == '\\') x = s + 1;
    }
    for (s = b; *s; s++) {
        if (*s == '/' || *s == '\\') y = s + 1;
    }
    return str_eq_n_ci(x, strlen(x), y);
}

/* ---- a blade's faces: each of its meshes' a sorted run of one list, in the meshes' order ---- */

int wiper_mesh_find(const WiperBlade *b, const char *file) {
    int m;
    for (m = 0; m < b->nmesh; m++) {
        if (wiper_mesh_eq(b->mesh[m].file, file)) return m;
    }
    return -1;
}

/* Where mesh m's run starts in the blade's list. */
static int mesh_run(const WiperBlade *b, int m) {
    int i, at = 0;
    for (i = 0; i < m; i++) at += b->mesh[i].n;
    return at;
}

const uint32_t *wiper_mesh_faces(const WiperBlade *b, int m) {
    return b->face + mesh_run(b, m);
}

/* The face's rank in a sorted list of n, else -1 - the rank it would take there. */
static int face_rank(const uint32_t *list, int n, uint32_t face) {
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (list[mid] == face) return mid;
        if (list[mid] < face) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1 - lo;
}

int wiper_has_face(const WiperBlade *b, int m, uint32_t face) {
    return m >= 0 && face_rank(wiper_mesh_faces(b, m), b->mesh[m].n, face) >= 0;
}

/* The rank of mesh m's face in the blade's whole list, -1 not one of its. */
static int face_at(const WiperBlade *b, int m, uint32_t face) {
    int r = m >= 0 ? face_rank(wiper_mesh_faces(b, m), b->mesh[m].n, face) : -1;
    return r < 0 ? -1 : mesh_run(b, m) + r;
}

int wiper_face_role(const WiperBlade *b, int m, uint32_t face) {
    int at = b->jointed ? face_at(b, m, face) : -1;
    return at < 0 ? WIPER_ROLE_CARRIED : b->role[at];
}

void wiper_face_set_role(WiperBlade *b, int m, uint32_t face, int role) {
    int at = face_at(b, m, face);
    if (at >= 0) b->role[at] = (uint8_t)role;
}

int wiper_face_add(WiperBlade *b, const char *file, uint32_t face) {
    int m = wiper_mesh_find(b, file), at;
    if (wiper_has_face(b, m, face)) return 1;
    if (b->nfaces >= WIPER_FACES_MAX || (m < 0 && b->nmesh >= WIPER_MESHES)) return 0;
    if (m < 0) {
        m = b->nmesh++;
        str_copy_n(b->mesh[m].file, sizeof(b->mesh[m].file), file, strlen(file));
    }
    at = mesh_run(b, m) - 1 - face_rank(wiper_mesh_faces(b, m), b->mesh[m].n, face);
    memmove(b->face + at + 1, b->face + at, sizeof(uint32_t) * (size_t)(b->nfaces - at));
    memmove(b->role + at + 1, b->role + at, (size_t)(b->nfaces - at));
    b->face[at] = face;
    b->role[at] = WIPER_ROLE_CARRIED;
    b->mesh[m].n++;
    b->nfaces++;
    return 1;
}

/* (what is left free is cleared: a file compares whole, wipertool.c dirty) */
void wiper_face_remove(WiperBlade *b, const char *file, uint32_t face) {
    int m = wiper_mesh_find(b, file), at;
    if (!wiper_has_face(b, m, face)) return;
    at = mesh_run(b, m) + face_rank(wiper_mesh_faces(b, m), b->mesh[m].n, face);
    b->nfaces--;
    memmove(b->face + at, b->face + at + 1, sizeof(uint32_t) * (size_t)(b->nfaces - at));
    b->face[b->nfaces] = 0;
    memmove(b->role + at, b->role + at + 1, (size_t)(b->nfaces - at));
    b->role[b->nfaces] = 0;
    if (--b->mesh[m].n) return;
    b->nmesh--;
    memmove(&b->mesh[m], &b->mesh[m + 1], sizeof(WiperMesh) * (size_t)(b->nmesh - m));
    memset(&b->mesh[b->nmesh], 0, sizeof(WiperMesh));
}

void wiper_faces_clear(WiperBlade *b) {
    b->nmesh = b->nfaces = 0;
    memset(b->mesh, 0, sizeof(b->mesh));
    memset(b->face, 0, sizeof(b->face));
    memset(b->role, 0, sizeof(b->role));
}

uint32_t *wiper_file_faces(const WiperFile *f, const char *file, int *n) {
    uint32_t *all = 0;
    int k, pass;
    /* counted, then copied */
    for (pass = 0; pass < 2; pass++) {
        *n = 0;
        for (k = 0; k < f->count; k++) {
            const WiperBlade *b = &f->blade[k];
            int m = b->kind == WIPER_MODE_MESH ? wiper_mesh_find(b, file) : -1;
            if (m < 0) continue;
            if (all) memcpy(all + *n, wiper_mesh_faces(b, m), sizeof(uint32_t) * (size_t)b->mesh[m].n);
            *n += b->mesh[m].n;
        }
        if (!pass && *n > 0) all = malloc(sizeof(uint32_t) * (size_t)*n);
        if (!all) return 0;
    }
    qsort(all, (size_t)*n, sizeof(uint32_t), cmp_u32);
    return all;
}

/* The rank of a blade's numbered key ("Mesh" 0, "Mesh2" 1, up to WIPER_MESHES), -1 another key. */
static int numbered_key(const char *key, size_t n, const char *name) {
    size_t i, l = strlen(name);
    int number = 0;
    if (n < l || !str_eq_n_ci(key, l, name)) return -1;
    if (n == l) return 0;
    for (i = l; i < n; i++) {
        if (!isdigit((unsigned char)key[i]) || number > WIPER_MESHES) return -1;
        number = number * 10 + (key[i] - '0');
    }
    return number >= 2 && number <= WIPER_MESHES ? number - 1 : -1;
}

/* The longest value a key may have: a blade's whole list of faces, each alone. */
#define VALUE_MAX (WIPER_FACES_MAX * 12)

/* An arm's faces as a key names them (FirstArm=, SecondArm=): told once the blade's own faces are all read. */
typedef struct ArmKey {
    const char *from, *to; /* its value in the text */
    int blade, mesh, role;
} ArmKey;

/* The parse under way. */
typedef struct WiperParse {
    WiperFile *f;
    int sect;      /* SECT_* */
    int blade;     /* SECT_BLADE: its rank */
    int any;       /* a [Wipers] section met */
    int game_keys; /* a Game= key met (none: a file of the first tool) */
    int top;       /* the last blade with a section, from 1 */
    ArmKey *arm;
    int narm, arm_cap;
} WiperParse;
enum { SECT_NONE, SECT_WIPERS, SECT_BLADE, SECT_GLASS };

/* A blade's Faces<m + 1>= as read: its faces put in mesh m's run, in place of those a same key before gave. */
static void faces_key(WiperBlade *b, int m, const char *text) {
    static uint32_t face[WIPER_FACES_MAX];
    int at = mesh_run(b, m), after = b->nfaces - at - b->mesh[m].n;
    int n = wiper_faces_parse(text, face, WIPER_FACES_MAX - at - after);
    memmove(b->face + at + n, b->face + at + b->mesh[m].n, sizeof(uint32_t) * (size_t)after);
    memcpy(b->face + at, face, sizeof(uint32_t) * (size_t)n);
    b->nfaces = at + n + after;
    b->mesh[m].n = n;
}

/* A value's text (from up to to) in v. */
static void value_text(char v[VALUE_MAX], const char *from, const char *to) {
    while (to > from && (to[-1] == ' ' || to[-1] == '\t' || to[-1] == '"')) to--;
    str_copy_n(v, VALUE_MAX, from, (size_t)(to - from));
}

/* The faces of the arms told: each key's, among those its blade takes from that mesh. */
static void arms_told(WiperParse *w) {
    static uint32_t face[WIPER_FACES_MAX];
    static char v[VALUE_MAX];
    int i, k, n;
    for (i = 0; i < w->narm; i++) {
        const ArmKey *a = &w->arm[i];
        value_text(v, a->from, a->to);
        n = wiper_faces_parse(v, face, WIPER_FACES_MAX);
        for (k = 0; k < n; k++) wiper_face_set_role(&w->f->blade[a->blade], a->mesh, face[k], a->role);
    }
}

/* A blade read: its meshes in their keys' order, those without a name or a face left out, two of one name made one. */
static void meshes_tidy(WiperBlade *b) {
    static WiperBlade read;
    const uint32_t *face = read.face;
    const uint8_t *role = read.role;
    int m, i;
    read = *b;
    wiper_faces_clear(b);
    for (m = 0; m < WIPER_MESHES; face += read.mesh[m].n, role += read.mesh[m].n, m++) {
        for (i = 0; read.mesh[m].file[0] && i < read.mesh[m].n; i++) {
            wiper_face_add(b, read.mesh[m].file, face[i]);
            if (role[i]) wiper_face_set_role(b, wiper_mesh_find(b, read.mesh[m].file), face[i], role[i]);
        }
    }
}

/* A "[...]" line: the section whose keys follow. */
static void section_line(WiperParse *w, const char *s, const char *end) {
    char *after;
    long n;
    w->sect = SECT_NONE;
    if (ieq_n(s, "[Wipers]", 8)) {
        w->sect = SECT_WIPERS;
        w->any = 1;
    } else if (ieq_n(s, "[Glass]", 7)) {
        w->sect = SECT_GLASS;
    } else if (ieq_n(s, "[Blade", 6) && isdigit((unsigned char)s[6])) {
        n = strtol(s + 6, &after, 10);
        if (after >= end || *after != ']' || n < 1 || !wiper_file_room(w->f, (int)(n < 1000 ? n : 1000))) return;
        w->sect = SECT_BLADE;
        w->blade = (int)n - 1;
        if (n > w->top) w->top = (int)n;
    }
}

/* A Mode= value: Mesh, Shader, else none. */
static int mode_of(const char *v) {
    int c = tolower((unsigned char)v[0]);
    return c == 's' ? WIPER_MODE_SHADER : c == 'm' ? WIPER_MODE_MESH : WIPER_MODE_NONE;
}

/* A key of [Wipers]. */
static void wipers_key(WiperFile *f, const char *key, size_t n, const char *v) {
    if (str_eq_n_ci(key, n, "Mode")) f->mode = mode_of(v);
    else if (str_eq_n_ci(key, n, "Count")) f->count = atoi(v);
    else if (str_eq_n_ci(key, n, "Exported")) f->exported = atoi(v) != 0;
    else if (str_eq_n_ci(key, n, "GEN")) str_copy(f->gen, sizeof(f->gen), v);
    else if (str_eq_n_ci(key, n, "Vehicle")) str_copy(f->vehicle, sizeof(f->vehicle), v);
    else if (str_eq_n_ci(key, n, "Name")) str_copy(f->name, sizeof(f->name), v);
    else if (str_eq_n_ci(key, n, "Date")) str_copy(f->date, sizeof(f->date), v);
}

/* A key of [Glass]: On= or Off=, a part each (MESH:PRIMITIVE). */
static void glass_entry(WiperFile *f, const char *key, size_t n, const char *v) {
    const char *colon = strrchr(v, ':');
    char mesh[64];
    int on = str_eq_n_ci(key, n, "On");
    if ((!on && !str_eq_n_ci(key, n, "Off")) || !colon || colon == v || !isdigit((unsigned char)colon[1])) return;
    str_copy_n(mesh, sizeof(mesh), v, (size_t)(colon - v));
    wiper_glass_set(f, mesh, atoi(colon + 1), on);
}

/* A blade's key of numbers, all of them given: 1 it is one (read, or left as it is when the value is not its). */
static int blade_numbers(WiperBlade *b, const char *key, size_t n, const char *v) {
    const struct {
        const char *name;
        float *to;
        int count;
    } known[] = {{"Pivot", b->pivot, 3}, {"Axis", b->axis, 3}, {"Rest", b->rest, 3}, {"Angles", b->angle, 2},
                 {"Rate", &b->rate, 1}, {"Reach", b->reach, 2}, {"Width", &b->width, 1}, {"Delay", &b->delay, 1},
                 {"Move", b->move, 3}, {"Turn", b->turn, 3}, {"Centre", b->centre, 3}, {"Pivot2", b->pivot2, 3},
                 {"End", b->end, 3}, {"End2", b->end2, 3}};
    float t[3];
    size_t i;
    for (i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
        if (!str_eq_n_ci(key, n, known[i].name)) continue;
        if (floats_of(v, t, known[i].count) == known[i].count)
            memcpy(known[i].to, t, sizeof(float) * (size_t)known[i].count);
        return 1;
    }
    return 0;
}

/* A key of a blade's section (from, to: its value in the text, v its copy). */
static void blade_key(WiperParse *w, const char *key, size_t n, const char *from, const char *to, const char *v) {
    static const char *const k_arm[2] = {"FirstArm", "SecondArm"};
    WiperBlade *b = &w->f->blade[w->blade];
    int m, a;
    if (blade_numbers(b, key, n, v)) return;
    for (a = 0; a < 2; a++) {
        m = numbered_key(key, n, k_arm[a]);
        if (m < 0 || !LIST_ROOM(w->arm, w->arm_cap, w->narm + 1)) continue;
        w->arm[w->narm++] = (ArmKey){from, to, w->blade, m, WIPER_ROLE_ARM + a};
        return;
    }
    if ((m = numbered_key(key, n, "Mesh")) >= 0) str_copy(b->mesh[m].file, sizeof(b->mesh[m].file), v);
    else if ((m = numbered_key(key, n, "Faces")) >= 0) faces_key(b, m, v);
    else if (str_eq_n_ci(key, n, "Instance")) str_copy(b->instance, sizeof(b->instance), v);
    else if (str_eq_n_ci(key, n, "Mode")) b->kind = mode_of(v);
    else if (str_eq_n_ci(key, n, "Game")) b->game = atoi(v) != 0, w->game_keys = 1;
    else if (str_eq_n_ci(key, n, "Glass")) str_copy(b->glass, sizeof(b->glass), v);
    else if (str_eq_n_ci(key, n, "View")) b->view = view_of(v);
    else if (str_eq_n_ci(key, n, "DoubleArm")) b->jointed = atoi(v) != 0;
    else if (str_eq_n_ci(key, n, "Linkage")) b->link = atoi(v) != 0 ? WIPER_LINK_TURNS : WIPER_LINK_KEPT;
    else if (str_eq_n_ci(key, n, "OutsideBlade"))
        b->outside = atoi(v) > 0 && atoi(v) <= WIPER_BLADES_MAX ? atoi(v) : 0;
}

/* x within lo and hi, lo when it is no number. */
static float in_bounds(float x, float lo, float hi) {
    return fminf(fmaxf(x, lo), hi);
}

/* Blade k's values once the text is read: its units, its bounds, what an older file leaves out. */
static void blade_check(WiperParse *w, int k) {
    WiperBlade *b = &w->f->blade[k];
    float d;
    meshes_tidy(b);
    unit3(b->axis);
    /* the rest's way across the axis */
    d = b->rest[0] * b->axis[0] + b->rest[1] * b->axis[1] + b->rest[2] * b->axis[2];
    b->rest[0] -= d * b->axis[0];
    b->rest[1] -= d * b->axis[1];
    b->rest[2] -= d * b->axis[2];
    unit3(b->rest);
    if (b->angle[1] - b->angle[0] > 359.0f) b->angle[1] = b->angle[0] + 359.0f;
    if (b->angle[0] - b->angle[1] > 359.0f) b->angle[1] = b->angle[0] - 359.0f;
    b->rate = in_bounds(b->rate, 0.0f, 3600.0f);
    if (!(b->reach[0] >= 0.0f)) b->reach[0] = 0.0f;
    if (!(b->reach[1] > b->reach[0])) b->reach[1] = b->reach[0] + 0.05f;
    if (b->reach[1] > 3.0f) b->reach[1] = 3.0f;
    b->width = in_bounds(b->width, 0.001f, 0.2f);
    if (!b->kind) b->kind = w->f->mode;
    b->delay = in_bounds(b->delay, 0.0f, 30.0f);
    /* a blade turned in one block has no arm of its own (nor one of an instance: its faces are not told) */
    if (b->kind != WIPER_MODE_MESH || b->nfaces <= 0) b->jointed = 0;
    if (!b->jointed) {
        memset(b->role, 0, sizeof(b->role));
        b->link = WIPER_LINK_AUTO;
    }
    /* a file of the first tool (no Game= key): its blades 1 and 2 the game's two */
    if (!w->game_keys) b->game = k < WIPER_GAME_BLADES;
    /* the game draws its two from outside only: a blade of the cockpit's is the port's */
    if (b->view == WIPER_VIEW_COCKPIT) b->game = 0;
}

int wiper_file_parse(const char *text, WiperFile *f) {
    static char v[VALUE_MAX];
    WiperParse w;
    const char *p = text;
    int k;
    wiper_file_free(f);
    memset(&w, 0, sizeof(w));
    w.f = f;
    while (p && *p) {
        const char *e = p + strcspn(p, "\r\n"), *key = p + strspn(p, " \t"), *eq, *from, *to;
        p = e + strspn(e, "\r\n");
        if (key >= e) continue;
        if (*key == '[') {
            section_line(&w, key, e);
            continue;
        }
        eq = memchr(key, '=', (size_t)(e - key));
        if (w.sect == SECT_NONE || !eq || *key == ';' || *key == '/') continue;
        from = eq + 1;
        while (from < e && (*from == ' ' || *from == '\t' || *from == '"')) from++;
        for (to = from; to < e && *to != ';' && !(to[0] == '/' && to + 1 < e && to[1] == '/'); to++) {
        }
        value_text(v, from, to);
        while (eq > key && (eq[-1] == ' ' || eq[-1] == '\t')) eq--;
        if (w.sect == SECT_WIPERS) wipers_key(f, key, (size_t)(eq - key), v);
        else if (w.sect == SECT_GLASS) glass_entry(f, key, (size_t)(eq - key), v);
        else blade_key(&w, key, (size_t)(eq - key), from, to, v);
    }
    f->count = f->count < 1 ? 1 : f->count > WIPER_BLADES_MAX ? WIPER_BLADES_MAX : f->count;
    /* a section past Count= (a file written by hand): its blades counted */
    if (w.top > f->count) f->count = w.top;
    if (!wiper_file_room(f, f->count)) {
        free(w.arm);
        wiper_file_free(f);
        return 0;
    }
    arms_told(&w);
    free(w.arm);
    for (k = 0; k < f->count; k++) blade_check(&w, k);
    if (!f->mode) f->mode = f->blade[0].kind;
    return w.any && f->mode != WIPER_MODE_NONE;
}

/* The faces of mesh m a jointed blade gives that role, sorted, in out (their count). */
static int arm_faces(const WiperBlade *b, int m, int role, uint32_t *out) {
    int i, n = 0, at = mesh_run(b, m);
    for (i = 0; i < b->mesh[m].n; i++) {
        if (b->role[at + i] == role) out[n++] = b->face[at + i];
    }
    return n;
}

/* A blade's meshes and the faces it takes from each: "Mesh=" and "Faces=", then "Mesh2=" and "Faces2="... (a jointed
   blade's: those of its arms told again, "FirstArm=", "SecondArm=") */
static size_t meshes_text(const WiperBlade *b, char *out, size_t cap, size_t o) {
    static const char *const k_arm[2][2] = {{"FirstArm", "first"}, {"SecondArm", "second"}};
    static char faces[VALUE_MAX];
    static uint32_t arm[WIPER_FACES_MAX];
    int m, a, n;
    for (m = 0; m < b->nmesh; m++) {
        char number[12] = "";
        if (m) snprintf(number, sizeof(number), "%d", m + 1);
        wiper_faces_text(wiper_mesh_faces(b, m), b->mesh[m].n, faces, sizeof(faces));
        o = text_appendf(out, cap, o, "Mesh%s=%s ; %s its faces are detached from\r\n", number, b->mesh[m].file,
                         m ? "another mesh" : "the mesh");
        o = text_appendf(out, cap, o, "Faces%s=%s ; primitive:triangle of that mesh\r\n", number, faces);
        for (a = 0; b->jointed && a < 2; a++) {
            n = arm_faces(b, m, WIPER_ROLE_ARM + a, arm);
            if (!n) continue;
            wiper_faces_text(arm, n, faces, sizeof(faces));
            o = text_appendf(out, cap, o, "%s%s=%s ; of them, the %s arm's\r\n", k_arm[a][0], number, faces,
                             k_arm[a][1]);
        }
    }
    return o;
}

/* A jointed blade's arms: its holds and its second pivot. */
static size_t joint_text(const WiperBlade *b, char *out, size_t cap, size_t o) {
    o = text_appendf(out, cap, o, "DoubleArm=1 ; the arms turn about their pivots, the rest goes with their ends\r\n");
    o = text_appendf(out, cap, o, "Pivot2=(%.4f, %.4f, %.4f) ; the second arm's pivot\r\n", b->pivot2[0], b->pivot2[1],
                     b->pivot2[2]);
    o = text_appendf(out, cap, o, "End=(%.4f, %.4f, %.4f) ; where the first arm holds the blade, in the model's "
                     "pose\r\n", b->end[0], b->end[1], b->end[2]);
    o = text_appendf(out, cap, o, "End2=(%.4f, %.4f, %.4f) ; where the second arm does\r\n", b->end2[0], b->end2[1],
                     b->end2[2]);
    if (b->link)
        o = text_appendf(out, cap, o, "Linkage=%d ; 1: the blade turns as its two arms make it; 0: it keeps its "
                         "way\r\n", b->link == WIPER_LINK_TURNS);
    return o;
}

size_t wiper_file_text(const WiperFile *f, char *out, size_t cap) {
    size_t o = 0;
    int k;
    o = text_appendf(out, cap, o,
            "; Open-rFactor: the wipers of one car model (docs/MODDING_WIPERS.md). Written by the wiper tool; the port reads\r\n"
            "; it for the GEN below only; for a car whose own files turn the game's wipers, only its port-only blades and [Glass].\r\n"
            "[Wipers]\r\n"
            "GEN=%s\r\n"
            "Vehicle=%s\r\n"
            "Name=%s\r\n"
            "Mode=%s ; Mesh: the car's own blades turned as the game turns them; Shader: the port's drawn blades\r\n"
            "Count=%d ; blades\r\n"
            "Exported=%d ; 1: exported into the mod's files by the launcher\r\n"
            "Date=%s\r\n",
            f->gen, f->vehicle, f->name, f->mode == WIPER_MODE_SHADER ? "Shader" : "Mesh", f->count,
            f->exported ? 1 : 0, f->date);
    for (k = 0; k < f->count; k++) {
        const WiperBlade *b = &f->blade[k];
        int kind = b->kind ? b->kind : f->mode;
        o = text_appendf(out, cap, o, "[Blade%d]\r\n", k + 1);
        o = text_appendf(out, cap, o,
                         "Mode=%s ; this blade: Mesh a piece of the car, Shader the port's drawn blade\r\n",
                         kind == WIPER_MODE_SHADER ? "Shader" : "Mesh");
        o = text_appendf(out, cap, o, "Game=%d ; 1: one of the game's two (WIPERLEFT, WIPERFIGHT) at a mod's export; 0: Open-rFactor's only\r\n", b->game ? 1 : 0);
        if (b->glass[0]) o = text_appendf(out, cap, o, "Glass=%s ; the glass it wipes (rear: the rear window; else a glass mesh)\r\n", b->glass);
        if (b->delay > 0.0f) o = text_appendf(out, cap, o, "Delay=%.2f ; seconds it waits behind the others\r\n",
                                              b->delay);
        if (b->view) o = text_appendf(out, cap, o, "View=%s ; drawn from %s only (none: from both)\r\n",
                                      b->view == WIPER_VIEW_COCKPIT ? "Cockpit" : "Outside",
                                      b->view == WIPER_VIEW_COCKPIT ? "the cockpit" : "outside");
        if (b->view == WIPER_VIEW_COCKPIT && b->outside > 0)
            o = text_appendf(out, cap, o, "OutsideBlade=%d ; the outside blade this one is the cockpit version of\r\n",
                             b->outside);
        if (kind == WIPER_MODE_MESH) {
            if (b->instance[0]) o = text_appendf(out, cap, o,
                                                 "Instance=%s ; the model's instance turned as this blade\r\n",
                                                 b->instance);
            o = meshes_text(b, out, cap, o);
            if (wiper_blade_moved(b)) {
                o = text_appendf(out, cap, o, "Move=(%.4f, %.4f, %.4f) ; the piece moved (m, car space)\r\n",
                                 b->move[0], b->move[1], b->move[2]);
                o = text_appendf(out, cap, o, "Turn=(%.2f, %.2f, %.2f) ; the piece turned about its centre (degrees about x, y, z)\r\n", b->turn[0], b->turn[1], b->turn[2]);
                o = text_appendf(out, cap, o,
                                 "Centre=(%.4f, %.4f, %.4f) ; the piece's centre as the model holds it\r\n",
                                 b->centre[0], b->centre[1], b->centre[2]);
            }
        }
        o = text_appendf(out, cap, o,
                         "Pivot=(%.4f, %.4f, %.4f) ; the turn's centre, car space (m: x left, y up, z back)\r\n",
                         b->pivot[0], b->pivot[1], b->pivot[2]);
        if (b->jointed && kind == WIPER_MODE_MESH) o = joint_text(b, out, cap, o);
        o = text_appendf(out, cap, o, "Axis=(%.4f, %.4f, %.4f) ; the turn's axis\r\n", b->axis[0], b->axis[1],
                         b->axis[2]);
        if (kind == WIPER_MODE_SHADER)
            o = text_appendf(out, cap, o,
                             "Rest=(%.4f, %.4f, %.4f) ; the blade's way from the pivot at its first angle\r\n",
                             b->rest[0], b->rest[1], b->rest[2]);
        o = text_appendf(out, cap, o, "Angles=(%.1f, %.1f) ; degrees: from the first to the second and back\r\n",
                         b->angle[0], b->angle[1]);
        o = text_appendf(out, cap, o, "Rate=%.1f ; degrees a second%s\r\n", b->rate,
                         kind == WIPER_MODE_SHADER ? " (0: the rain's period)" : "");
        o = text_appendf(out, cap, o,
                         "Reach=(%.3f, %.3f) ; the wiped surface along the arm, from and to the pivot (m)\r\n",
                         b->reach[0], b->reach[1]);
        o = text_appendf(out, cap, o, "Width=%.3f ; the wiped band either side of the blade's line (m)\r\n", b->width);
    }
    if (f->nglass > 0) {
        o = text_appendf(out, cap, o,
                "[Glass]\r\n"
                "; the glass the rain falls on, chosen a part at a time (MESH:PRIMITIVE: a mesh's faces of one material);\r\n"
                "; the parts not named here as the port finds them\r\n");
        for (k = 0; k < f->nglass && k < WIPER_GLASS_MAX; k++) {
            const WiperGlass *g = &f->glass[k];
            o = text_appendf(out, cap, o, "%s=%s:%d ; %s\r\n", g->on ? "On" : "Off", g->mesh, g->prim,
                             g->on ? "given the rain" : "left dry");
        }
    }
    return o < cap ? o : 0;
}

int wiper_glass_find(const WiperFile *f, const char *mesh, int prim) {
    int k;
    if (!f || !mesh || !mesh[0]) return -1;
    for (k = 0; k < f->nglass && k < WIPER_GLASS_MAX; k++) {
        if (f->glass[k].prim == prim && wiper_mesh_eq(f->glass[k].mesh, mesh)) return k;
    }
    return -1;
}

int wiper_glass_set(WiperFile *f, const char *mesh, int prim, int on) {
    int k = wiper_glass_find(f, mesh, prim);
    if (!mesh || !mesh[0] || prim < 0 || prim > 4095) return 0;
    if (on < 0) {
        if (k < 0) return 1;
        /* the entries after it moved up, the last cleared (a file compares whole: wipertool.c dirty) */
        memmove(&f->glass[k], &f->glass[k + 1], sizeof(WiperGlass) * (size_t)(f->nglass - k - 1));
        f->nglass--;
        memset(&f->glass[f->nglass], 0, sizeof(WiperGlass));
        return 1;
    }
    if (k < 0) {
        if (f->nglass >= WIPER_GLASS_MAX) return 0;
        k = f->nglass++;
        memset(&f->glass[k], 0, sizeof(WiperGlass));
        str_copy_n(f->glass[k].mesh, sizeof(f->glass[k].mesh), mesh, strlen(mesh));
        f->glass[k].prim = prim;
    }
    f->glass[k].on = on != 0;
    return 1;
}

void wiper_file_name(const char *gen_rel, char *out, size_t cap) {
    car_file_ini_name(gen_rel, out, cap);
}

void wiper_modder_name(const char *gen_name, char *out, size_t cap) {
    const char *base = gen_name, *s, *dot;
    for (s = gen_name; *s; s++) {
        if (*s == '/' || *s == '\\') base = s + 1;
    }
    dot = strrchr(base, '.');
    snprintf(out, cap, "%.*s.wipers.ini", (int)(dot ? (size_t)(dot - base) : strlen(base)), base);
}

/* ---- the export's text edits ---- */

typedef struct TBuf {
    char *p;
    size_t n, cap;
    int bad;
} TBuf;

static void tb_put(TBuf *b, const char *s, size_t n) {
    /* a span whose end came before its start (a text the caller misread): refused, never copied */
    if (n > ((size_t)1 << 28)) b->bad = 1;
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap : 4096;
        char *q;
        while (c < b->n + n + 1) c *= 2;
        q = realloc(b->p, c);
        if (!q) {
            b->bad = 1;
            return;
        }
        b->p = q;
        b->cap = c;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

static void tb_str(TBuf *b, const char *s) {
    tb_put(b, s, strlen(s));
}

static char *tb_end(TBuf *b, size_t *len) {
    if (b->bad) {
        free(b->p);
        return 0;
    }
    if (!b->p) tb_put(b, "", 0);
    if (len) *len = b->n;
    return b->p;
}

/* The line ending the text uses (CRLF when it has one). */
static const char *eol_of(const char *t, size_t n) {
    return memchr(t, '\r', n) ? "\r\n" : "\n";
}

/* A line's key (spaces skipped) is `key` (any case), followed by spaces and '='. */
static int line_key_is(const char *ls, const char *le, const char *key) {
    size_t k = strlen(key);
    while (ls < le && (*ls == ' ' || *ls == '\t')) ls++;
    if ((size_t)(le - ls) < k || !ieq_n(ls, key, k)) return 0;
    ls += k;
    while (ls < le && (*ls == ' ' || *ls == '\t')) ls++;
    return ls < le && *ls == '=';
}

char *wiper_cockpit_edit(const char *text, size_t n, const float angles[WIPER_GAME_BLADES][2], const float rates[WIPER_GAME_BLADES], int count,
                         size_t *len) {
    TBuf b = {0, 0, 0, 0};
    const char *p = text, *end = text + n, *eol = eol_of(text, n);
    char line[300];
    int done_a = 0, done_r = 0, k;
    char av[200] = "", rv[200] = "";
    size_t ao = 0, ro = 0;
    if (count < 1) count = 1;
    if (count > WIPER_GAME_BLADES) count = WIPER_GAME_BLADES;
    /* one pair per blade (left, "fight"): the rates' first value is never read (spec_retros_cockpit 5), given the same */
    for (k = 0; k < count; k++) {
        ao += (size_t)snprintf(av + ao, sizeof(av) - ao, "%s%.4f, %.4f", k ? ", " : "", angles[k][0], angles[k][1]);
        ro += (size_t)snprintf(rv + ro, sizeof(rv) - ro, "%s%.4f, %.4f", k ? ", " : "", rates[k], rates[k]);
    }
    while (p < end) {
        const char *le = p, *next;
        while (le < end && *le != '\n') le++;
        next = le < end ? le + 1 : le;
        if (line_key_is(p, le, "WiperAngles") && !done_a) {
            snprintf(line, sizeof(line), "WiperAngles=(%s) // Open-rFactor's wiper tool: radians, a pair per wiper (left, right)%s", av, eol);
            tb_str(&b, line);
            done_a = 1;
        } else if (line_key_is(p, le, "WiperRates") && !done_r) {
            snprintf(line, sizeof(line), "WiperRates=(%s) // Open-rFactor's wiper tool: radians a second, the second of each pair%s", rv, eol);
            tb_str(&b, line);
            done_r = 1;
        } else if (line_key_is(p, le, "WiperAngles") || line_key_is(p, le, "WiperRates")) {
            /* a second line of a key already written: left out */
        } else {
            tb_put(&b, p, (size_t)(next - p));
        }
        p = next;
    }
    if (!done_a || !done_r) {
        if (b.n && b.p[b.n - 1] != '\n') tb_str(&b, eol);
        tb_str(&b, eol);
        if (!done_a) {
            snprintf(line, sizeof(line), "WiperAngles=(%s) // Open-rFactor's wiper tool: radians, a pair per wiper (left, right)%s", av, eol);
            tb_str(&b, line);
        }
        if (!done_r) {
            snprintf(line, sizeof(line), "WiperRates=(%s) // Open-rFactor's wiper tool: radians a second, the second of each pair%s", rv, eol);
            tb_str(&b, line);
        }
    }
    return tb_end(&b, len);
}

/* The value of "Instance=NAME" on the line (spaces skipped; up to a space, a '{' or the end), 0 when not one. */
static int instance_line(const char *ls, const char *le, const char **vs, const char **ve) {
    while (ls < le && (*ls == ' ' || *ls == '\t')) ls++;
    if ((size_t)(le - ls) < 9 || !ieq_n(ls, "Instance", 8)) return 0;
    ls += 8;
    while (ls < le && (*ls == ' ' || *ls == '\t')) ls++;
    if (ls >= le || *ls != '=') return 0;
    ls++;
    while (ls < le && (*ls == ' ' || *ls == '\t')) ls++;
    *vs = ls;
    while (ls < le && *ls != ' ' && *ls != '\t' && *ls != '{' && *ls != '\r' && *ls != '\n') ls++;
    *ve = ls;
    return *ve > *vs;
}

char *wiper_gen_rename(const char *text, size_t n, const char *from, const char *to, size_t *len) {
    TBuf b = {0, 0, 0, 0};
    const char *p = text, *end = text + n;
    int done = 0;
    while (p < end) {
        const char *le = p, *next, *vs, *ve;
        while (le < end && *le != '\n') le++;
        next = le < end ? le + 1 : le;
        if (!done && instance_line(p, le, &vs, &ve) && (size_t)(ve - vs) == strlen(from) && ieq_n(vs, from, strlen(from))) {
            tb_put(&b, p, (size_t)(vs - p));
            tb_str(&b, to);
            tb_put(&b, ve, (size_t)(next - ve));
            done = 1;
        } else {
            tb_put(&b, p, (size_t)(next - p));
        }
        p = next;
    }
    if (!done) {
        free(b.p);
        return 0;
    }
    return tb_end(&b, len);
}

/* The value of "MeshFile=NAME" on the line: where it starts and ends. */
static int meshfile_at(const char *ls, const char *le, const char **vs, const char **ve) {
    const char *s;
    for (s = ls; s + 9 <= le; s++) {
        if (ieq_n(s, "MeshFile", 8) && (s == ls || s[-1] == ' ' || s[-1] == '\t')) {
            const char *q = s + 8;
            while (q < le && (*q == ' ' || *q == '\t')) q++;
            if (q >= le || *q != '=') continue;
            q++;
            while (q < le && (*q == ' ' || *q == '\t')) q++;
            *vs = q;
            while (q < le && *q != ' ' && *q != '\t' && *q != '\r' && *q != '\n') q++;
            *ve = q;
            return *ve > *vs;
        }
    }
    return 0;
}

/* The braces a line opens and closes (none after a "//"). */
static void line_braces(const char *ls, const char *le, int *open, int *close) {
    const char *s;
    *open = *close = 0;
    for (s = ls; s < le; s++) {
        if (s[0] == '/' && s + 1 < le && s[1] == '/') break;
        if (*s == '{') (*open)++;
        else if (*s == '}') (*close)++;
    }
}

/* The block of "Instance=name": from its line to past the line of the brace that closes it; 0 when there is none. */
static int block_span(const char *text, size_t n, const char *name, const char **from, const char **to) {
    const char *p = text, *end = text + n;
    int depth = 0, at = -1;
    *from = *to = 0;
    while (p < end) {
        const char *le = p, *next, *vs, *ve;
        int o, c;
        while (le < end && *le != '\n') le++;
        next = le < end ? le + 1 : le;
        if (at < 0 && instance_line(p, le, &vs, &ve) && (size_t)(ve - vs) == strlen(name) && ieq_n(vs, name, strlen(name))) {
            *from = p;
            at = depth;
        }
        line_braces(p, le, &o, &c);
        depth += o - c;
        if (at >= 0 && (o || c) && depth <= at && *from != p) {
            *to = next;
            return 1;
        }
        p = next;
    }
    return 0;
}

char *wiper_gen_meshfile(const char *text, size_t n, const char *from, const char *to, const char *inst, size_t *len) {
    TBuf b = {0, 0, 0, 0};
    const char *p = text, *end = text + n, *bs = text, *be = text + n;
    int done = 0;
    if (inst && inst[0] && !block_span(text, n, inst, &bs, &be)) return 0;
    while (p < end) {
        const char *le = p, *next, *vs, *ve;
        while (le < end && *le != '\n') le++;
        next = le < end ? le + 1 : le;
        if (p >= bs && p < be && meshfile_at(p, le, &vs, &ve) && (size_t)(ve - vs) == strlen(from) && ieq_n(vs, from, strlen(from))) {
            tb_put(&b, p, (size_t)(vs - p));
            tb_str(&b, to);
            tb_put(&b, ve, (size_t)(next - ve));
            done = 1;
        } else {
            tb_put(&b, p, (size_t)(next - p));
        }
        p = next;
    }
    if (!done) {
        free(b.p);
        return 0;
    }
    return tb_end(&b, len);
}

char *wiper_gen_wrap(const char *text, size_t n, const char *inst, const char *axis_name, const float orient[3], size_t *len) {
    TBuf b = {0, 0, 0, 0};
    const char *from, *to, *eol = eol_of(text, n);
    char head[400], tail[120];
    if (!block_span(text, n, inst, &from, &to)) return 0;
    snprintf(head, sizeof(head),
             "  // Open-rFactor's wiper tool: the game turns %s about the y axis of %s, posed along the wiper's axis%s"
             "  Instance=%s%s  {%s    Moveable=True%s    Orient=(%.5f, %.5f, %.5f)%s",
             inst, axis_name, eol, axis_name, eol, eol, eol, orient[0], orient[1], orient[2], eol);
    snprintf(tail, sizeof(tail), "%s  }%s", (to > text && to[-1] == '\n') ? "" : eol, eol);
    tb_put(&b, text, (size_t)(from - text));
    tb_str(&b, head);
    tb_put(&b, from, (size_t)(to - from));
    tb_str(&b, tail);
    tb_put(&b, to, (size_t)(text + n - to));
    return tb_end(&b, len);
}

/* The instance `name` of a blade (Moveable) and its meshes, a line each, after `indent`. */
static void blade_block(TBuf *b, const char *indent, const char *name, const WiperGenMesh *mesh, int nmesh,
                        const char *eol) {
    char line[300];
    int m;
    snprintf(line, sizeof(line), "%sInstance=%s%s%s{%s%s  Moveable=True%s", indent, name, eol, indent, eol, indent,
             eol);
    tb_str(b, line);
    for (m = 0; m < nmesh; m++) {
        snprintf(line, sizeof(line),
                 "%s  MeshFile=%s CollTarget=False HATTarget=False LODIn=(%.1f) LODOut=(%.1f) ShadowReceiver=True%s",
                 indent, mesh[m].file, mesh[m].lod_in, mesh[m].lod_out, eol);
        tb_str(b, line);
    }
    snprintf(line, sizeof(line), "%s}%s", indent, eol);
    tb_str(b, line);
}

char *wiper_gen_add(const char *text, size_t n, const char *anchor, const char *name, const WiperGenMesh *mesh,
                    int nmesh, const char *axis_name, const float orient[3], size_t *len) {
    TBuf b = {0, 0, 0, 0};
    const char *p = text, *end = text + n, *eol = eol_of(text, n), *at = 0;
    char head[500];
    int depth = 0, found = 0;
    /* the anchor's MeshFile line; the blade goes into the car's root (SLOT<ID>, where the game looks for its wipers),
       after the block below the root that holds the anchor (after the anchor's line when the root holds it) */
    while (p < end && !at) {
        const char *le = p, *next, *vs, *ve;
        int o, c;
        while (le < end && *le != '\n') le++;
        next = le < end ? le + 1 : le;
        line_braces(p, le, &o, &c);
        if (!found && meshfile_at(p, le, &vs, &ve) && (size_t)(ve - vs) == strlen(anchor) && ieq_n(vs, anchor, strlen(anchor))) {
            found = 1;
            if (depth <= 1) at = next;
        }
        depth += o - c;
        if (found && !at && depth <= 1 && c) at = next;
        p = next;
    }
    if (!at) return 0;
    tb_put(&b, text, (size_t)(at - text));
    if (at > text && at[-1] != '\n') tb_str(&b, eol);
    if (axis_name && axis_name[0]) {
        snprintf(head, sizeof(head),
                 "  // Open-rFactor's wiper tool: the blade %s, turned by the game about the y axis of %s%s"
                 "  Instance=%s%s  {%s    Moveable=True%s    Orient=(%.5f, %.5f, %.5f)%s",
                 name, axis_name, eol, axis_name, eol, eol, eol, orient[0], orient[1], orient[2], eol);
        tb_str(&b, head);
        blade_block(&b, "    ", name, mesh, nmesh, eol);
        snprintf(head, sizeof(head), "  }%s", eol);
    } else {
        snprintf(head, sizeof(head), "  // Open-rFactor's wiper tool: the blade %s%s", name, eol);
        tb_str(&b, head);
        blade_block(&b, "  ", name, mesh, nmesh, eol);
        head[0] = 0;
    }
    tb_str(&b, head);
    tb_put(&b, at, (size_t)(end - at));
    return tb_end(&b, len);
}

/* Where a GEN's search begins: its first SearchPath or MASFile line, whatever tokens (<MAX>...) stand before the key;
   the text's start when it has none. */
static const char *search_start(const char *text, size_t n) {
    const char *p = text, *end = text + n;
    while (p < end) {
        const char *le = memchr(p, '\n', (size_t)(end - p)), *key = p, *close;
        if (!le) le = end;
        while (key < le && (*key == ' ' || *key == '\t')) key++;
        while (key < le && *key == '<' && (close = memchr(key, '>', (size_t)(le - key))) != 0) key = close + 1;
        if (line_key_is(key, le, "SearchPath") || line_key_is(key, le, "MASFile")) return p;
        p = le < end ? le + 1 : end;
    }
    return text;
}

char *wiper_gen_search(const char *text, size_t n, const char *folder, size_t *len) {
    TBuf b = {0, 0, 0, 0};
    const char *at = search_start(text, n), *eol = eol_of(text, n), *p;
    tb_put(&b, text, (size_t)(at - text));
    tb_str(&b, "// Open-rFactor's wiper tool: the folder of the car's new meshes");
    tb_str(&b, eol);
    tb_str(&b, "SearchPath=");
    for (p = folder; *p; p++) tb_put(&b, *p == '/' ? "\\" : p, 1);
    tb_str(&b, eol);
    tb_put(&b, at, (size_t)(text + n - at));
    return tb_end(&b, len);
}

void wiper_axis_orient(const float a[3], float orient[3], float rows[9]) {
    /* gmt_pose_rows with no roll: the y row (sx sy, cx, sx cy), the x row (cy, 0, -sy), the z row (sy cx, -sx, cy cx) */
    float n[3] = {a[0], a[1], a[2]}, h, cx, sx, cy, sy;
    unit3(n);
    h = sqrtf(n[0] * n[0] + n[2] * n[2]);
    cx = n[1];
    sx = h;
    if (h > 1e-6f) {
        sy = n[0] / h;
        cy = n[2] / h;
    } else {
        sy = 0.0f;
        cy = 1.0f;
    }
    orient[0] = atan2f(sx, cx);
    orient[1] = atan2f(sy, cy);
    orient[2] = 0.0f;
    rows[0] = cy, rows[1] = 0.0f, rows[2] = -sy;
    rows[3] = sx * sy, rows[4] = cx, rows[5] = sx * cy;
    rows[6] = sy * cx, rows[7] = -sx, rows[8] = cy * cx;
}
