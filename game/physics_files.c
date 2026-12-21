/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Reading a vehicle's physics files (spec_physique_inventaire): the key files' text (the HDV and the files it names),
   the PM's suspension geometry, the garage's settings and their steps, the engine's curves, the gears and the
   tyres' TBC (compounds and slip curves). */
#include "physics.h"
#include "gamerand.h"

#include "common.h"
#include "deform.h"
#include "mbody.h"
#include "fsutil.h"
#include "garage.h"
#include "port.h"
#include "settings.h"
#include "spin.h"
#include "track.h"
#include "upfile.h"
#include "vehrefs.h"
#include "water.h"

#ifndef PHYS_HARNESS
#include "prof.h"
#endif

#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <strings.h>

#include "simmath.h" /* last: the C library's transcendental functions are poisoned after it */
#include "simreal.h"

/* The simulation's evaluation at 53 bits on the PC, its exact and transcendental functions on the value as evaluated
   (simeval.h, PORT_AI_FLOAT_EVAL). */
#include "simeval.h"
#include "simvec.h"

#include "physics_internal.h"

/* ---------- text files ---------- */

/* One line and its end (CR LF, LF or CR): an empty line stays an empty line. */

/* A comment starts at // outside quotes (spec_physique_inventaire 3.1); the line is trimmed in place. */
void strip_comment(char *line) {
    char *p, *s;
    int quoted = 0;
    for (p = line; *p; p++) {
        if (*p == '"') {
            quoted = !quoted;
        } else if (!quoted && p[0] == '/' && p[1] == '/') {
            *p = 0;
            break;
        }
    }
    s = str_trim(line);
    if (s != line) memmove(line, s, strlen(s) + 1);
}

static int parse_tuple(const char *p, float *out, int max) {
    int n = 0;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '(') p++;
    while (n < max) {
        char *end;
        float f = strtof(p, &end);
        if (end == p) break;
        out[n++] = f;
        p = end;
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (*p == ')') break;
    }
    return n;
}

/* The same tuple as the player's preal (the game's %lf reading of the text, in double): each component as strtod reads
   it when it reads to the float parse_tuple gave (fv, its n components), else that float; in float fv itself. */
static void parse_tuple_pr(const char *p, const float *fv, preal *out, int n) {
    int j;
    for (j = 0; j < n; j++) out[j] = fv[j];
#if !PR_FLOAT
    while (*p == ' ' || *p == '	') p++;
    if (*p == '(') p++;
    for (j = 0; j < n; j++) {
        char *end;
        double d = strtod(p, &end);
        if (end == p) break;
        if ((float)d == fv[j]) out[j] = d;
        p = end;
        while (*p == ' ' || *p == '	' || *p == ',') p++;
        if (*p == ')') break;
    }
#else
    (void)p;
#endif
}

static float kv_apply(char op, float a, float b) {
    switch (op) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    case '/': return b != 0.0f ? a / b : a;
    default: return b;
    }
}

static int kv_match(const Kv *k, const char *sec, const char *key) {
    return (!sec || strcasecmp(k->sec, sec) == 0) && strcasecmp(k->key, key) == 0;
}

/* Line reader (spec_physique_inventaire 3.1). Keys and sections ignore case; every line is kept, so the last
   occurrence of a key wins (kv_find). "key+=v", "-=", "*=" and "/=" apply to the key's current value in the same
   section, component by component; with no value before it the operator waits for the default (kv_value). With
   blank_ends (HDV, TBC) an empty line closes the section, a line holding only a comment does not. */
int parse_kv(const char *text, Kv *out, int max, int blank_ends) {
    const char *cursor = text;
    char sec[24] = "";
    int count = 0;
    while (*cursor && count < max) {
        char line[256], *key, *val, *eq;
        Kv *e;
        cursor = text_next_line(cursor, line, sizeof(line));
        if (!str_trim(line)[0]) {
            if (blank_ends) sec[0] = 0;
            continue;
        }
        strip_comment(line);
        if (!line[0]) continue;
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (close) *close = 0;
            str_copy(sec, sizeof(sec), str_trim(line + 1));
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        e = &out[count];
        memset(e, 0, sizeof(*e));
        key = str_trim(line);
        {
            size_t kl = strlen(key);
            if (kl > 1 && strchr("+-*/", key[kl - 1])) {
                e->op = key[kl - 1];
                key[kl - 1] = 0;
                key = str_trim(key);
            }
        }
        str_copy(e->sec, sizeof(e->sec), sec);
        str_copy(e->key, sizeof(e->key), key);
        val = str_trim(eq + 1);
        if (*val == '"') {
            char *q;
            val++;
            q = strchr(val, '"');
            if (q) *q = 0;
        }
        str_copy(e->str, sizeof(e->str), val);
        e->n = parse_tuple(val, e->v, 8);
        if (e->op) {
            int j;
            for (j = count - 1; j >= 0; j--) {
                if (kv_match(&out[j], sec, e->key)) break;
            }
            if (j >= 0 && !out[j].op) {
                const Kv *prev = &out[j];
                float operand[8];
                int m = e->n;
                memcpy(operand, e->v, sizeof(operand));
                e->n = prev->n > m ? prev->n : m;
                for (j = 0; j < e->n; j++) {
                    float a = j < prev->n ? prev->v[j] : 0.0f;
                    e->v[j] = j < m ? kv_apply(e->op, a, operand[j]) : a;
                }
                e->op = 0;
            }
        }
        count++;
    }
    return count;
}

int read_kv(const char *path, Kv *out, int max) {
    uint8_t *text = 0;
    size_t size = 0;
    int count;
    if (!read_file(path, &text, &size)) {
        return -1;
    }
    text = xrealloc(text, size + 1);
    text[size] = 0;
    count = parse_kv((const char *)text, out, max, 0);
    free(text);
    return count;
}

/* The last value of a key (spec 3.1); an operator still waiting for a default does not count. */
const Kv *kv_find(const Kv *kv, int count, const char *sec, const char *key) {
    int i;
    for (i = count - 1; i >= 0; i--) {
        if (!kv[i].op && kv_match(&kv[i], sec, key)) return &kv[i];
    }
    return 0;
}

/* Component idx of a key, or fallback; operators written before any value of the key apply to fallback. */
float kv_value(const Kv *kv, int count, const char *sec, const char *key, int idx, float fallback) {
    float x = fallback;
    int i, last;
    for (last = count - 1; last >= 0; last--) {
        if (kv_match(&kv[last], sec, key)) break;
    }
    if (last < 0) return fallback;
    if (!kv[last].op) return kv[last].n > idx ? kv[last].v[idx] : fallback;
    for (i = 0; i <= last; i++) {
        if (!kv_match(&kv[i], sec, key)) continue;
        if (!kv[i].op) x = kv[i].n > idx ? kv[i].v[idx] : fallback;
        else if (kv[i].n > idx) x = kv_apply(kv[i].op, x, kv[i].v[idx]);
    }
    return x;
}

float hdv_f(const char *sec, const char *key, int idx, float fallback) {
    return kv_value(D->hdv, D->hdv_count, sec, key, idx, fallback);
}

/* A value read as the game reads it with %lf (in double), the first of a tuple. */
double hdv_d(const char *sec, const char *key, double fallback) {
    const Kv *k = kv_find(D->hdv, D->hdv_count, sec, key);
    const char *s;
    char *end;
    double v;
    if (!k) return fallback;
    for (s = k->str; *s == ' ' || *s == '\t' || *s == '('; s++) {
    }
    v = strtod(s, &end);
    return end != s ? v : fallback;
}

/* Component idx of a line, then of a key, as the player's preal: in double the game's %lf reading of the text (spec
   3.1) when the file wrote the value plainly (no "+=" kind of operator over it) and the text reads to the same float as
   the port's float reading; else, and in float, that float. */
preal kv_entry_pr(const Kv *k, int idx) {
#if !PR_FLOAT
    const char *p = k->str;
    int i;
    if (k->op || idx >= k->n) return k->v[idx];
    for (i = 0;; i++) {
        char *end;
        double d;
        while (*p == ' ' || *p == '\t' || *p == '(' || *p == ',') p++;
        d = strtod(p, &end);
        if (end == p) break;
        if (i == idx) return (float)d == k->v[idx] ? d : (preal)k->v[idx];
        p = end;
    }
#endif
    return k->v[idx];
}

preal kv_pr(const Kv *kv, int count, const char *sec, const char *key, int idx, preal fallback) {
    float f = kv_value(kv, count, sec, key, idx, (float)fallback);
#if !PR_FLOAT
    int last;
    for (last = count - 1; last >= 0; last--) {
        if (kv_match(&kv[last], sec, key)) break;
    }
    if (last < 0) return fallback;
    if (kv[last].op) return (preal)f;
    if (kv[last].n <= idx) return fallback;
    return kv_entry_pr(&kv[last], idx);
#endif
    return (preal)f;
}

preal hdv_pr(const char *sec, const char *key, int idx, preal fallback) {
    return kv_pr(D->hdv, D->hdv_count, sec, key, idx, fallback);
}

const char *hdv_s(const char *sec, const char *key) {
    const Kv *k = kv_find(D->hdv, D->hdv_count, sec, key);
    return k ? k->str : "";
}

/* ---------- PM geometry ---------- */

/* Value of "key=" in a record of space-separated fields, the key in any case (spec 3.1: Esp_GTR1_Susp.pm writes
   Name=, Mass=, Posbody=); tuples keep their parentheses. */
static int pm_field(const char *rec, const char *key, char *out, size_t cap) {
    size_t kl = strlen(key);
    const char *p;
    for (p = rec; *p; p++) {
        if ((p == rec || p[-1] == ' ') && strncasecmp(p, key, kl) == 0 && p[kl] == '=') {
            const char *v = p + kl + 1;
            size_t n = 0;
            if (*v == '(') {
                while (*v && *v != ')' && n + 1 < cap) out[n++] = *v++;
            } else {
                while (*v && *v != ' ' && n + 1 < cap) out[n++] = *v++;
            }
            out[n] = 0;
            return 1;
        }
    }
    return 0;
}

static void pm_record(const char *type, const char *rec) {
    PmItem *it;
    char buf[96];
    int kind = strcasecmp(type, "BODY") == 0 ? PM_BODY : strcasecmp(type, "BAR") == 0 ? PM_BAR : strcasecmp(type, "JOINT") == 0 ? PM_JOINT
               : strcasecmp(type, "HINGE") == 0 ? PM_HINGE : strcasecmp(type, "JOINT&HINGE") == 0 ? PM_JOINT_HINGE : -1;
    if (D->pm_count >= PM_MAX || kind < 0) return;
    it = &D->pm[D->pm_count];
    memset(it, 0, sizeof(*it));
    it->kind = kind;
    it->is_bar = kind == PM_BAR;
    /* Defaults (spec 3.1): mass 1, inertia (1, 1, 1), pos 0. */
    if (kind == PM_BODY) {
        it->mass = 1.0f;
        it->inertia[0] = it->inertia[1] = it->inertia[2] = 1.0f;
        PR_PL(it->pl_mass, PR(1.0));
        PR_PL(it->pl_inertia[0], PR(1.0));
        PR_PL(it->pl_inertia[1], PR(1.0));
        PR_PL(it->pl_inertia[2], PR(1.0));
    }
    if (pm_field(rec, "name", buf, sizeof(buf))) str_copy(it->name, sizeof(it->name), buf);
    if (pm_field(rec, "posbody", buf, sizeof(buf))) str_copy(it->posbody, sizeof(it->posbody), buf);
    if (pm_field(rec, "negbody", buf, sizeof(buf))) str_copy(it->negbody, sizeof(it->negbody), buf);
    /* Each tuple, then the player's in double (PM_PR). */
#define PM_PR(f, pl, n) do { float v_[3] = {0}; preal d_[3]; int n_ = parse_tuple(buf, v_, (n)); memcpy((f), v_, sizeof(float) * (size_t)n_);         parse_tuple_pr(buf, v_, d_, n_); PR_PL_N((pl), d_, n_); } while (0)
    if (pm_field(rec, "pos", buf, sizeof(buf))) {
        if (buf[0] == '(') PM_PR(it->pos, it->pl_pos, 3);
        else str_copy(it->posname, sizeof(it->posname), buf);
    }
    if (pm_field(rec, "neg", buf, sizeof(buf))) PM_PR(it->neg, it->pl_neg, 3);
    if (pm_field(rec, "axis", buf, sizeof(buf))) PM_PR(it->axis, it->pl_axis, 3);
    if (kind == PM_BODY && pm_field(rec, "mass", buf, sizeof(buf))) PM_PR(&it->mass, &it->pl_mass, 1);
    if (kind == PM_BODY && pm_field(rec, "inertia", buf, sizeof(buf))) PM_PR(it->inertia, it->pl_inertia, 3);
#undef PM_PR
    if (kind != PM_BODY && (!it->negbody[0] || !it->posbody[0])) return;
    D->pm_count++;
}

void load_pm(const char *path) {
    uint8_t *text = 0;
    size_t size = 0;
    const char *cursor;
    char type[24] = "";
    char rec[512] = "";
    D->pm_count = 0;
    if (!path[0] || !read_file(path, &text, &size)) return;
    text = xrealloc(text, size + 1);
    text[size] = 0;
    cursor = (const char *)text;
    while (*cursor) {
        char line[256];
        cursor = text_next_line(cursor, line, sizeof(line));
        strip_comment(line);
        if (!line[0]) continue;
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (type[0]) pm_record(type, rec);
            if (close) *close = 0;
            str_copy(type, sizeof(type), line + 1);
            rec[0] = 0;
            continue;
        }
        if (strlen(rec) + strlen(line) + 2 < sizeof(rec)) {
            strcat(rec, " ");
            strcat(rec, line);
        }
    }
    if (type[0]) pm_record(type, rec);
    free(text);
}

/* PM names are matched without case (spec 4.1). */
int has_ci(const char *s, const char *sub) {
    size_t n = strlen(sub);
    for (; *s; s++) {
        if (strncasecmp(s, sub, n) == 0) return 1;
    }
    return 0;
}

/* ---------- garage settings ---------- */

PhysSetting *add_setting(const char *sec, const char *name, float base, float step, int count, int setting) {
    PhysSetting *s;
    if (D->setting_count >= SETTINGS_MAX) return 0;
    s = &D->settings[D->setting_count++];
    snprintf(s->key, sizeof(s->key), "%s.%s", sec, name);
    s->base = base;
    s->step = step;
    s->dbase = base;
    s->dstep = step;
    s->count = count < 1 ? 1 : count;
    s->setting = setting < 0 ? 0 : setting >= s->count ? s->count - 1 : setting;
    return s;
}

/* Every "<Name>Range=(base, step, count)" with its "<Name>Setting" index becomes a garage setting. A range written
   twice (base HDV and an upgrade line) is one setting, the last one (spec 3.1). The count and the step index are
   rounded to the nearest (spec_garage_moniteur 1.1); the range is also kept in double, read again from the line's
   text when the line has no operator. */
void collect_settings(const Kv *kv, int count, const char *sec_override) {
    int i;
    for (i = 0; i < count; i++) {
        const Kv *k = &kv[i];
        size_t n = strlen(k->key);
        const char *sec = sec_override ? sec_override : k->sec;
        char base[40], set_key[48];
        PhysSetting *s;
        if (n < 6 || strcasecmp(k->key + n - 5, "Range") != 0 || k->n < 3) continue;
        /* The HDV's [ENGINE] lines are read with the engine file, in its key list (load_engine). */
        if (!sec_override && strcasecmp(k->sec, "ENGINE") == 0) continue;
        if (kv_find(kv, count, sec_override ? 0 : k->sec, k->key) != k) continue;
        str_copy(base, sizeof(base), k->key);
        base[n - 5] = 0;
        snprintf(set_key, sizeof(set_key), "%sSetting", base);
        s = add_setting(sec, base, k->v[0], k->v[1], (int)rintf(k->v[2]),
                        (int)rintf(kv_value(kv, count, sec_override ? 0 : k->sec, set_key, 0, 0)));
        if (s) {
            const char *p = k->str;
            char *end;
            double d0, d1;
            while (*p == '(' || *p == ' ' || *p == '\t') p++;
            d0 = strtod(p, &end);
            if (end != p) {
                p = end;
                while (*p == ',' || *p == ' ' || *p == '\t') p++;
                d1 = strtod(p, &end);
                if (end != p && (float)d0 == k->v[0] && (float)d1 == k->v[1]) {
                    s->dbase = d0;
                    s->dstep = d1;
                }
            }
        }
    }
}

void phys_factory_defaults(void) {
    memcpy(D->settings, D->factory, sizeof(D->settings));
    D->setting_count = D->factory_count;
    phys_apply_settings();
}

int phys_compound_count(void) {
    return D->compound_count;
}

const char *phys_compound_name(int index) {
    return index >= 0 && index < D->compound_count ? D->compounds[index].name : "";
}

int phys_compound_wet(int index) {
    return index >= 0 && index < D->compound_count ? D->compounds[index].wet_weather : 0;
}

/* The TBC's Radius of a compound's wheel block (0 FL, 1 FR, 2 RL, 3 RR) as read, 0 for a compound the TBC lacks: the
   garage's gear chart takes it (spec_garage_moniteur 5.7). */
float phys_compound_radius(int index, int wheel) {
    if (index < 0 || index >= D->compound_count || wheel < 0 || wheel > 3) return 0;
    return D->compounds[index].tyre[wheel].radius;
}

float phys_gear_list(int index) {
    return index >= 0 && index < D->gear_list_count ? D->gear_list[index] : 0;
}

float phys_final_list(int index) {
    return index >= 0 && index < D->final_list_count ? D->final_list[index] : 0;
}

static void teeth_at(const int *driving, const int *driven, int count, int index, int *out_driving, int *out_driven) {
    int ok = index >= 0 && index < count;
    if (out_driving) *out_driving = ok ? driving[index] : 0;
    if (out_driven) *out_driven = ok ? driven[index] : 0;
}

void phys_gear_teeth(int index, int *driving, int *driven) {
    teeth_at(D->gear_in, D->gear_out, D->gear_list_count, index, driving, driven);
}

void phys_final_teeth(int index, int *driving, int *driven) {
    teeth_at(D->final_in, D->final_out, D->final_list_count, index, driving, driven);
}

void phys_bevel_teeth(int *driving, int *driven) {
    if (driving) *driving = D->bevel_in;
    if (driven) *driven = D->bevel_out;
}

float phys_engine(const char *key, int index, float fallback) {
    return D->engine_kv ? kv_value(D->engine_kv, D->engine_count, 0, key, index, fallback) : fallback;
}

/* An engine key as the player's preal: the file's text in double (kv_pr), as the game's engine reader keeps it; in
   float phys_engine's. */
preal engine_pr(const char *key, int index, preal fallback) {
    return D->engine_kv ? kv_pr(D->engine_kv, D->engine_count, 0, key, index, fallback) : fallback;
}

const char *phys_hdv_path(void) {
    return g_def0.key;
}

int phys_generation(void) {
    return g_generation;
}

int phys_setting_count(void) {
    return D->setting_count;
}

PhysSetting *phys_setting(int index) {
    return index >= 0 && index < D->setting_count ? &D->settings[index] : 0;
}

PhysSetting *phys_setting_find(const char *key) {
    int i;
    for (i = 0; i < D->setting_count; i++) {
        if (strcasecmp(D->settings[i].key, key) == 0) return &D->settings[i];
    }
    return 0;
}

float phys_setting_value(const PhysSetting *s) {
    return s ? s->base + s->step * (float)s->setting : 0.0f;
}

const PhysSetting *phys_setting_factory(const char *key) {
    int i;
    for (i = 0; i < D->factory_count; i++) {
        if (strcasecmp(D->factory[i].key, key) == 0) return &D->factory[i];
    }
    return 0;
}

const char *phys_setting_levels(void) {
    return D->upg;
}
PitValue g_pitv[PIT_VALUES];
int g_pitv_n;
int g_pit_cmp[4] = {-1, -1, -1, -1};

/* The option the car runs with: the crew's, else the setup's. */
int pit_option(const PhysSetting *s) {
    int i;
    for (i = 0; i < g_pitv_n; i++) {
        if (g_pitv[i].s == s) return g_pitv[i].option;
    }
    return s->setting;
}

float set_val(const char *sec, const char *name, float fallback) {
    char key[64];
    snprintf(key, sizeof(key), "%s.%s", sec, name);
    {
        PhysSetting *s = phys_setting_find(key);
        return s ? s->base + s->step * (float)pit_option(s) : fallback;
    }
}

/* A setting's value as the player's preal: in double base + step x setting from the range as the game reads it
   (dbase, dstep: the file's %lf values, when they read to the float range); else, and in float, set_val's. */
preal set_val_pr(const char *sec, const char *name, preal fallback) {
#if !PR_FLOAT
    char key[64];
    PhysSetting *s;
    snprintf(key, sizeof(key), "%s.%s", sec, name);
    s = phys_setting_find(key);
    if (!s) return fallback;
    if ((float)s->dbase == s->base && (float)s->dstep == s->step) return s->dbase + s->dstep * (double)pit_option(s);
#endif
    return (preal)set_val(sec, name, (float)fallback);
}

/* A setting's value (phys_setting_value: base + step x setting) as the player's preal, as set_val_pr. */
preal setting_value_pr(const PhysSetting *s) {
#if !PR_FLOAT
    if (s && (float)s->dbase == s->base && (float)s->dstep == s->step) return s->dbase + s->dstep * (double)s->setting;
#endif
    return (preal)phys_setting_value(s);
}

#if !PR_FLOAT
/* A setting's step in double, as setting_value_pr (the double forms of PL_FD only). */
double setting_step_pr(const PhysSetting *s) {
    return (float)s->dstep == s->step ? s->dstep : (double)s->step;
}

/* A setting's range ends in double, as setting_value_pr reads them: the file's when both read to the float range,
   else the floats. */
double setting_base_pl(const PhysSetting *s) {
    return (float)s->dbase == s->base && (float)s->dstep == s->step ? s->dbase : (double)s->base;
}

double setting_dstep_pl(const PhysSetting *s) {
    return (float)s->dbase == s->base && (float)s->dstep == s->step ? s->dstep : (double)s->step;
}

/* A steering lock of the player's in double as the game works it out (spec_reglages 5.1): its range reader turns the
   range's ends into radians, min x 0.017453292519943295 and 0.017453292519943295 x step (the scale the game gives
   SteerLockRange), and the game takes notch x step + min: the setting's notch for the lock, n - 1 for the top of the
   range. */
double steer_lock_pl(const PhysSetting *s, int notch) {
    const double d2r = 0.017453292519943295;
    return (double)notch * (d2r * setting_dstep_pl(s)) + setting_base_pl(s) * d2r;
}
#endif

/* The player's tyre rate, its float twin the rounding (PR_PAIR). */
void tyre_rate_set(Wheel *w, preal r) {
    w->tyre_rate = (float)r;
    PR_PL(w->pl_tyre_rate, r);
}

/* ---------- engine, gears, tyres ---------- */

int g_track_plate; /* GDB RestrictorPlate of the track being loaded */
/* GDB TrackType of the track being loaded is an oval one (spec_transmission_joueur 2.3): the player's automatic
   downshift points average DownshiftAlgorithm's third value in. */
int g_track_oval;
/* GDB TireBrandOverride of the track being loaded: replaces the HDV's TireBrand (spec_shared 1.1.3). */
char g_tire_override[64];

/* A file the HDV names, found as the game finds it in session (spec_shared 1.1.2): the name as written (ext added when
   it has no dot, 1.1.4) in the folder of the HDV found at the scan, then in each parent folder up to VehiclesDir
   included. Nothing else: not the VEH's folder, not the rest of the tree, not the bare file name. */
int find_from_hdv(const char *hdv_dir, const char *name, const char *ext, char *path, size_t cap) {
    return name && name[0] && hdv_dir && hdv_dir[0] && veh_ref_find(hdv_dir, vref_vehicles_dir(), name, ext, path, cap);
}

static void text_add(char **buf, size_t *len, size_t *cap, const char *s, size_t n) {
    if (*len + n + 2 > *cap) {
        *cap = (*len + n + 2) * 2;
        *buf = xrealloc(*buf, *cap);
    }
    memcpy(*buf + *len, s, n);
    *len += n;
    (*buf)[(*len)++] = '\n';
    (*buf)[*len] = 0;
}

/* The engine as the game reads it (spec_freins_moteur 2.1). Every [ENGINE] section of the merged HDV is read line by
   line, in file order: Normal= (RestrictorPlate= when the track's GDB asks for the plate and the HDV names one) reads
   the engine file right there, so a key written before it is overwritten by the file and one written after it wins;
   an upgrade's [ENGINE] lines (HDV=GeneralTorqueMult*=1.50) are read again without reloading the file. The lines
   become one key list in reading order, whose operators act on the current value, in file units (parse_kv); a key
   nobody wrote keeps the constructor's default. RPMTorque: each file that has points replaces the table with its
   own. Defaults are the game's, except EngineInertia (none in the game: 0.2 kept) and LaunchRPMLogic (read for the
   AI only: absent = no launch logic, as before). */
/* The engine's lines in reading order (malloc'd): the [ENGINE] sections of the merged HDV, the engine file read at its
   Normal= line (RestrictorPlate= when plate and the HDV names one). last_pts: the RPMTorque points of the last file
   that had some; named: a Normal= / RestrictorPlate= line was met. */
char *engine_text(const char *hdv_text, const char *hdv_dir, int plate, int *last_pts_out, int *named_out, int notes) {
    int last_pts = 0, any_plate = 0, named = 0;
    char *buf = 0;
    size_t len = 0, cap = 0;
    const char *p, *pick;
    char sec[24] = "";
    text_add(&buf, &len, &cap, "", 0);
    for (p = hdv_text ? hdv_text : ""; *p;) {
        char line[256], *eq;
        p = text_next_line(p, line, sizeof(line));
        if (!str_trim(line)[0]) {
            sec[0] = 0;
            continue;
        }
        strip_comment(line);
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (close) *close = 0;
            str_copy(sec, sizeof(sec), str_trim(line + 1));
        } else if (strcasecmp(sec, "ENGINE") == 0 && (eq = strchr(line, '=')) != 0) {
            *eq = 0;
            if (strcasecmp(str_trim(line), "RestrictorPlate") == 0 && str_trim(eq + 1)[0]) any_plate = 1;
        }
    }
    pick = plate && any_plate ? "RestrictorPlate" : "Normal";
    sec[0] = 0;
    for (p = hdv_text ? hdv_text : ""; *p;) {
        char raw[256], line[256], *eq, *key, *val;
        p = text_next_line(p, raw, sizeof(raw));
        str_copy(line, sizeof(line), raw);
        if (!str_trim(line)[0]) {
            sec[0] = 0;
            continue;
        }
        strip_comment(line);
        if (!line[0]) continue;
        if (line[0] == '[') {
            char *close = strchr(line, ']');
            if (close) *close = 0;
            str_copy(sec, sizeof(sec), str_trim(line + 1));
            continue;
        }
        if (strcasecmp(sec, "ENGINE") != 0 || !(eq = strchr(line, '='))) continue;
        *eq = 0;
        key = str_trim(line);
        val = str_trim(eq + 1);
        if (*val == '"') {
            char *q = strchr(++val, '"');
            if (q) *q = 0;
        }
        if (strcasecmp(key, pick) == 0) {
            char name[264], path[PATH_CAP];
            uint8_t *text = 0;
            size_t size = 0;
            /* A line whose file is not found is passed over: the engine read last stays (spec_shared 1.1.2). */
            vref_with_ext(val, ".INI", name, sizeof(name));
            named = 1;
            if (!find_from_hdv(hdv_dir, val, ".INI", path, sizeof(path)) || !read_file(path, &text, &size)) {
                if (notes) load_note("engine not found (%s)", name);
            } else {
                const char *q = (const char *)text, *e = q + size;
                int pts = 0;
                /* The file's lines as they are; its RPMTorque points are counted for the table. */
                while (q < e) {
                    const char *s = q;
                    char probe[16];
                    size_t k;
                    while (q < e && *q != '\n' && *q != '\r') q++;
                    while (s < q && (*s == ' ' || *s == '\t')) s++;
                    for (k = 0; k + 1 < sizeof(probe) && s + k < q; k++) probe[k] = s[k];
                    probe[k] = 0;
                    if (strncasecmp(probe, "RPMTorque", 9) == 0) {
                        const char *t = probe + 9;
                        while (*t == ' ' || *t == '\t') t++;
                        if (*t == '=') pts++;
                    }
                    text_add(&buf, &len, &cap, s, (size_t)(q - s));
                    if (q < e && *q == '\r') q++;
                    if (q < e && *q == '\n') q++;
                }
                if (pts > 0) last_pts = pts;
            }
            free(text);
        } else if (strcasecmp(key, "Normal") == 0 || strcasecmp(key, "RestrictorPlate") == 0 ||
                   strncasecmp(key, "RPMTorque", 9) == 0) {
            /* The engine not picked; RPMTorque lines of the HDV itself stay out of the table (none installed). */
            continue;
        } else {
            text_add(&buf, &len, &cap, raw, strlen(raw));
        }
    }
    if (!named && notes) load_note("engine: no line %s=", pick);
    *last_pts_out = last_pts;
    *named_out = named;
    return buf;
}

/* The torque table of the last file that had points: its points are the last RPMTorque lines of the list (rpm, closed
   and full throttle, file units). Returns the count. */
int engine_points(const Kv *kv, int n, int last_pts, float *rpm, float *back, float *full) {
    int seen = 0, total = 0, count = 0, i;
    for (i = 0; i < n; i++) {
        if (strcasecmp(kv[i].key, "RPMTorque") == 0) total++;
    }
    for (i = 0; i < n; i++) {
        if (strcasecmp(kv[i].key, "RPMTorque") != 0) continue;
        if (seen++ < total - last_pts || kv[i].op || kv[i].n < 3 || count >= TORQUE_POINTS) continue;
        rpm[count] = kv[i].v[0];
        back[count] = kv[i].v[1];
        full[count] = kv[i].v[2];
        /* The game's reader (vehload.cpp) writes these to its trace and keeps the point as it is. */
        if (count >= 255) load_note("Too many RPM-torque points @ %f", rpm[count]);
        if (back[count] > full[count]) load_note("RPM-torque brake > throttle @ %f", rpm[count]);
        if (count > 0 && rpm[count - 1] >= rpm[count]) load_note("RPM-torque curve out of order @ %f", rpm[count]);
        count++;
    }
    return count;
}

void load_engine(const char *hdv_text, const char *hdv_dir) {
    Kv *kv;
    int n, i, last_pts = 0, named = 0;
    Car *c = &g_car;
    char *buf;
    if (!D->engine_kv) D->engine_kv = xmalloc(sizeof(Kv) * KV_MAX);
    kv = D->engine_kv;
    buf = engine_text(hdv_text, hdv_dir, g_track_plate, &last_pts, &named, 1);
    n = parse_kv(buf, kv, KV_MAX, 0);
    free(buf);
    D->engine_count = n > 0 ? n : 0;
    c->torque_count = engine_points(kv, n, last_pts, c->torque_rpm, c->torque_back, c->torque_full);
#if !PR_FLOAT
    {
        /* The same points as the player's, the file's text in double (kv_entry_pr), as the game's reader keeps them. */
        int seen = 0, total = 0, k;
        D->eng_pts_n = 0;
        for (k = 0; k < n; k++) {
            if (strcasecmp(kv[k].key, "RPMTorque") == 0) total++;
        }
        for (k = 0; k < n; k++) {
            if (strcasecmp(kv[k].key, "RPMTorque") != 0) continue;
            if (seen++ < total - last_pts || kv[k].op || kv[k].n < 3 || D->eng_pts_n >= TORQUE_POINTS) continue;
            for (i = 0; i < 3; i++) D->eng_pts[D->eng_pts_n][i] = kv_entry_pr(&kv[k], i);
            D->eng_pts_n++;
        }
    }
#endif
#define ENG(key, idx, def) kv_value(kv, n, 0, key, idx, def)
/* The same value as the player's preal: the file's text read in double (kv_pr), as the game reads it with %lf. */
#define ENGP(key, idx, def) kv_pr(kv, n, 0, key, idx, def)
    {
        /* Constructor defaults (spec_freins_moteur 2.1), in file units (rpm, deg C). */
        c->engine_inertia = ENG("EngineInertia", 0, 0.2f);
        c->idle_lo = ENG("IdleRPMLogic", 0, 100.0f * RAD_TO_RPM);
        c->idle_hi = ENG("IdleRPMLogic", 1, 200.0f * RAD_TO_RPM);
        PR_PL(c->pl_idle_lo, ENGP("IdleRPMLogic", 0, PR(100.0) * PR_RAD_RPM));
        PR_PL(c->pl_idle_hi, ENGP("IdleRPMLogic", 1, PR(200.0) * PR_RAD_RPM));
        c->idle_rpm = (c->idle_lo + c->idle_hi) * 0.5f;
        c->idle_throttle = sim_fminf(1.0f, sim_fmaxf(0.0f, ENG("IdleThrottle", 0, 1.0f)));
        PR_PL(c->pl_idle_throttle, PR_FMIN(PR(1.0), PR_FMAX(PR(0.0), ENGP("IdleThrottle", 0, PR(1.0)))));
        /* LaunchRPMLogic: the constructor's (300 ; 400) rad/s when the file has none (Hammer, NSC, Panoz,
           Howston...). */
        c->launch_lo = ENG("LaunchRPMLogic", 0, 300.0f * RAD_TO_RPM);
        c->launch_hi = ENG("LaunchRPMLogic", 1, 400.0f * RAD_TO_RPM);
        c->rev_logic = ENG("RevLimitLogic", 0, 150.0f);
        c->fuel_use = ENG("FuelConsumption", 0, 4.4e-5f);
        c->oil_optimum = ENG("OptimumOilTemp", 0, 100.0f) + KELVIN;
        c->combustion_heat = ENG("CombustionHeat", 0, 75.0f);
        c->speed_heat = ENG("EngineSpeedHeat", 0, 0.0017f);
        c->oil_cooling = ENG("OilMinimumCooling", 0, 0.0007f);
        c->oil_water[0] = ENG("OilWaterHeatTransfer", 0, 0.0055f);
        c->oil_water[1] = ENG("OilWaterHeatTransfer", 1, 0.000055f);
        c->water_cooling = ENG("WaterMinimumCooling", 0, 0.002f);
        c->radiator_cooling[0] = ENG("RadiatorCooling", 0, 0.00047f);
        c->radiator_cooling[1] = ENG("RadiatorCooling", 1, 0.00019f);
        PR_PL(c->pl_rev_logic, ENGP("RevLimitLogic", 0, PR(150.0)));
        PR_PL(c->pl_fuel_use, ENGP("FuelConsumption", 0, PR(4.4e-5)));
        PR_PL(c->pl_oil_optimum, ENGP("OptimumOilTemp", 0, PR(100.0)) + PL_KELVIN);
        PR_PL(c->pl_combustion_heat, ENGP("CombustionHeat", 0, PR(75.0)));
        PR_PL(c->pl_speed_heat, ENGP("EngineSpeedHeat", 0, PR(0.0017)));
        PR_PL(c->pl_oil_cooling, ENGP("OilMinimumCooling", 0, PR(0.0007)));
        PR_PL(c->pl_oil_water[0], ENGP("OilWaterHeatTransfer", 0, PR(0.0055)));
        PR_PL(c->pl_oil_water[1], ENGP("OilWaterHeatTransfer", 1, PR(0.000055)));
        PR_PL(c->pl_water_cooling, ENGP("WaterMinimumCooling", 0, PR(0.002)));
        PR_PL(c->pl_radiator_cooling[0], ENGP("RadiatorCooling", 0, PR(0.00047)));
        PR_PL(c->pl_radiator_cooling[1], ENGP("RadiatorCooling", 1, PR(0.00019)));
        {
            /* A setting without its range is 0 (spec 2.1): steps max(1, n), the step held to [0, n - 1]. */
            const Kv *k = kv_find(kv, n, 0, "RevLimitRange");
            int steps = k && k->n >= 3 ? (int)k->v[2] : 1, set = (int)ENG("RevLimitSetting", 0, 0);
            if (steps < 1) steps = 1;
            if (set > steps - 1) set = steps - 1;
            if (set < 0) set = 0;
            c->rev_limit = k && k->n >= 2 ? k->v[0] + k->v[1] * (float)set : 0.0f;
            PR_PL(c->pl_rev_limit, k && k->n >= 2 ? kv_entry_pr(k, 0) + kv_entry_pr(k, 1) * (preal)set : PR(0.0));
        }
        /* SpeedLimiter (into the engine's +0x2304, copied to the car's +0x278C at its preparation): an integer, "(%d)"
           or "%d", any non-zero a limiter; 1 when no line writes it (constructor), and a value that is no integer
           leaves it set (as the fallback here). */
        c->speed_limiter = (int)ENG("SpeedLimiter", 0, 1.0f) != 0;
        c->onboard_starter = ENG("OnboardStarter", 0, 1.0f) != 0.0f;
        c->starter_timing[0] = ENG("StarterTiming", 0, 1.4f);
        c->starter_timing[1] = ENG("StarterTiming", 1, 0.4f);
        c->starter_timing[2] = ENG("StarterTiming", 2, 1.5f);
        PR_PL(c->pl_starter_timing[0], ENGP("StarterTiming", 0, PR(1.4)));
        PR_PL(c->pl_starter_timing[1], ENGP("StarterTiming", 1, PR(0.4)));
        PR_PL(c->pl_starter_timing[2], ENGP("StarterTiming", 2, PR(1.5)));
        for (i = 0; i < 3; i++) {
            c->boost_effects[i] = ENG("BoostEffects", i, 0);
            PR_PL(c->pl_boost_effects[i], ENGP("BoostEffects", i, 0));
        }
        c->boost_torque = ENG("BoostTorque", 0, 0);
        PR_PL(c->pl_boost_torque, ENGP("BoostTorque", 0, 0));
        /* BoostPower and RamEffects[1] are per rpm in the file, per rad/s in the torque (x 30 / pi, spec_annexes_physique
           3.1); BoostEffects[0] stays in rpm, as the limiter. */
        c->boost_power = ENG("BoostPower", 0, 0) * RAD_TO_RPM;
        PR_PL(c->pl_boost_power, ENGP("BoostPower", 0, 0) * PR_RAD_RPM);
        for (i = 0; i < 4; i++) {
            c->ram_effects[i] = ENG("RamEffects", i, 0) * (i == 1 ? RAD_TO_RPM : 1.0f);
            PR_PL(c->pl_ram_effects[i], ENGP("RamEffects", i, 0) * (i == 1 ? PR_RAD_RPM : PR(1.0)));
        }
        c->lc_eff = ENGP("LaunchEfficiency", 0, 0);
        c->lc_vars = (int)ENG("LaunchVariables", 0, 7.0f);
        c->lc_lo = PR_RPM_W(ENGP("LaunchRPMLogic", 0, PR(300.0) * PR_RAD_RPM));
        c->lc_hi = PR_RPM_W(ENGP("LaunchRPMLogic", 1, PR(400.0) * PR_RAD_RPM));
        c->boost_step = 0; /* the EngineBoost setting's step: phase 4 */
        c->ram_speed = 0;  /* the intake speed the aero gives: phase 4 */
        /* Engine life (spec_annexes_physique 2.1): rpm to rad/s, deg C to K, with the constructor's defaults. */
        c->life_rpm[0] = ENG("LifetimeEngineRPM", 0, 1750.0f * RAD_TO_RPM) / RAD_TO_RPM;
        c->life_rpm[1] = ENG("LifetimeEngineRPM", 1, 50.0f * RAD_TO_RPM) / RAD_TO_RPM;
        c->life_oil[0] = ENG("LifetimeOilTemp", 0, 120.0f) + KELVIN;
        c->life_oil[1] = ENG("LifetimeOilTemp", 1, 4.0f);
        c->life_rpm[1] = c->life_rpm[1] != 0 ? 1.0f / c->life_rpm[1] : 0;
        c->life_oil[1] = c->life_oil[1] != 0 ? 1.0f / c->life_oil[1] : 0;
        c->life_avg = ENG("LifetimeAvg", 0, 10000.0f);
        c->life_var = ENG("LifetimeVar", 0, 3600.0f);
#if !PR_FLOAT
        {
            double r1 = PR_RPM_W(ENGP("LifetimeEngineRPM", 1, PR(50.0) * PR_RAD_RPM)), o1 = ENGP("LifetimeOilTemp", 1, PR(4.0));
            c->pl_life_rpm[0] = PR_RPM_W(ENGP("LifetimeEngineRPM", 0, PR(1750.0) * PR_RAD_RPM));
            c->pl_life_rpm[1] = r1 != 0 ? 1.0 / r1 : 0;
            c->pl_life_oil[0] = ENGP("LifetimeOilTemp", 0, PR(120.0)) + PL_KELVIN;
            c->pl_life_oil[1] = o1 != 0 ? 1.0 / o1 : 0;
            c->pl_life_avg = ENGP("LifetimeAvg", 0, PR(10000.0));
            c->pl_life_var = ENGP("LifetimeVar", 0, PR(3600.0));
        }
#endif
    }
#undef ENG
#undef ENGP
    /* No RPMTorque: no torque (torque_at gives 0 too). */
    if (!c->torque_count) load_note("engine: no RPMTorque point");
    c->torque_peak = c->torque_count ? c->torque_full[0] : 0;
    c->torque_coast_peak = c->torque_count ? c->torque_back[0] : 0;
    for (i = 1; i < c->torque_count; i++) {
        if (c->torque_full[i] > c->torque_peak) {
            c->torque_peak = c->torque_full[i];
            c->torque_coast_peak = c->torque_back[i];
        }
    }
}

typedef struct RatioSlot {
    float ratio;
    int driving, driven;
} RatioSlot;

/* High ratio first. Equal ratios keep their file order. */
static void sort_slots_desc(RatioSlot *a, int n) {
    int i;
    for (i = 1; i < n; i++) {
        RatioSlot v = a[i];
        int j = i;
        while (j > 0 && a[j - 1].ratio < v.ratio) {
            a[j] = a[j - 1];
            j--;
        }
        a[j] = v;
    }
}

static int tooth(float v) {
    return (int)floorf(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

/* The tables the readings below fill, the program's or, on a thread that prepares cars, the thread's own
   (phys_work_private): the gear file's keys, the slip curves' fit; the TBC's wheel block (g_tyre_rec, below). */
typedef struct FilesTables {
    Kv gears_kv[KV_MAX];
    double fit_m[CURVE_POINTS], fit_y[CURVE_POINTS], fit_seg[CURVE_POINTS][4];
} FilesTables;
static FilesTables g_ftab_shared;
static PLAT_THREAD_LOCAL FilesTables *g_ftab = &g_ftab_shared;

/* Only [GEAR_RATIOS] and [FINAL_DRIVE]. Each ratio is driven teeth / driving teeth.
   A new copy of either section replaces the previous one. Lists are sorted high ratio first.
   bevel defaults to (30, 42) and scales the final drive only; a non-positive first tooth zeroes it. */
void load_gears(const char *path) {
    Kv *kv = g_ftab->gears_kv;
    RatioSlot gears[RATIO_MAX], finals[RATIO_MAX];
    int n = read_kv(path, kv, KV_MAX);
    int i, ng = 0, nf = 0;
    int gear_sec = 0, final_sec = 0;
    float bevel0 = 30.0f, bevel1 = 42.0f;
    for (i = 0; i < n; i++) {
        int in_gear = strcasecmp(kv[i].sec, "GEAR_RATIOS") == 0;
        int in_final = strcasecmp(kv[i].sec, "FINAL_DRIVE") == 0;
        if (in_gear && !gear_sec) ng = 0;
        if (in_final && !final_sec) {
            nf = 0;
            bevel0 = 30.0f;
            bevel1 = 42.0f;
        }
        gear_sec = in_gear;
        final_sec = in_final;
        if (in_final && strcasecmp(kv[i].key, "bevel") == 0 && kv[i].n >= 2) {
            bevel0 = kv[i].v[0];
            bevel1 = kv[i].v[1];
        }
        if ((in_gear || in_final) && strcasecmp(kv[i].key, "ratio") == 0 && kv[i].n >= 2 && kv[i].v[0] > 0.0f) {
            RatioSlot slot;
            slot.ratio = kv[i].v[1] / kv[i].v[0];
            slot.driving = tooth(kv[i].v[0]);
            slot.driven = tooth(kv[i].v[1]);
            if (in_gear && ng < RATIO_MAX) gears[ng++] = slot;
            if (in_final && nf < RATIO_MAX) finals[nf++] = slot;
        }
    }
    sort_slots_desc(gears, ng);
    sort_slots_desc(finals, nf);
    if (nf > 0) {
        float scale = bevel0 > 0.0f ? bevel1 / bevel0 : 0.0f;
        for (i = 0; i < nf; i++) finals[i].ratio *= scale;
    }
    for (i = 0; i < ng; i++) {
        D->gear_list[i] = gears[i].ratio;
        D->gear_in[i] = gears[i].driving;
        D->gear_out[i] = gears[i].driven;
    }
    for (i = 0; i < nf; i++) {
        D->final_list[i] = finals[i].ratio;
        D->final_in[i] = finals[i].driving;
        D->final_out[i] = finals[i].driven;
    }
    D->gear_list_count = ng;
    D->final_list_count = nf;
    D->bevel_in = tooth(bevel0);
    D->bevel_out = tooth(bevel1);
}

static int curve_index(const char *name) {
    int i;
    for (i = 0; i < D->curve_count; i++) {
        if (strcasecmp(D->curves[i].name, name) == 0) return i;
    }
    return 0;
}

/* The game cannot drive a compound whose wheel names a curve its TBC lacks or one its reader left empty or divided by 0
   (finish_curve): the reason, or 0. */
const char *compound_unusable(int compound) {
    static char why[160];
    int i;
    if (compound < 0 || compound >= D->compound_count) return 0;
    for (i = 0; i < 4; i++) {
        const Compound *cp = &D->compounds[compound];
        const char *names[3] = {cp->lat[i], cp->brk[i], cp->lon[i]};
        int k, j;
        for (k = 0; k < 3; k++) {
            int found = -1;
            for (j = 0; j < D->curve_count; j++) {
                if (strcasecmp(D->curves[j].name, names[k]) == 0) found = j;
            }
            if (found < 0) {
                snprintf(why, sizeof(why), "Could not find one of tire slip curves %s/%s/%s", names[0], names[1], names[2]);
                return why;
            }
            if (D->curves[found].bad) {
                snprintf(why, sizeof(why), "tire slip curve \"%s\" unusable (%s)", names[k],
                         D->curves[found].bad == 4 ? "no positive value" : "left without points by the reader");
                return why;
            }
        }
    }
    return 0;
}

/* GDB PlayerTireWear and PlayerFuelMult of the track being loaded (1 when the track does not give them). */
float g_track_tire_wear = 1.0f, g_track_fuel_mult = 1.0f;
/* GDB AITireWear (times AIWear at the mount), AIDryGrip and AIWetGrip (the AI grip of the track, dry and wet). */
float g_ai_tire_wear = 1.0f, g_ai_dry_grip = 1.0f, g_ai_wet_grip = 1.0f;

void phys_set_track_mults(float player_tire_wear, float player_fuel_mult) {
    g_track_tire_wear = player_tire_wear;
    g_track_fuel_mult = player_fuel_mult;
}

void phys_set_ai_track_mults(float ai_tire_wear, float ai_dry_grip, float ai_wet_grip) {
    g_ai_tire_wear = ai_tire_wear >= 0 ? ai_tire_wear : 1.0f;
    g_ai_dry_grip = ai_dry_grip > 0 ? ai_dry_grip : 1.0f;
    g_ai_wet_grip = ai_wet_grip > 0 ? ai_wet_grip : 1.0f;
}

/* The tyre constructor's values (spec_physique_inventaire 4.13.2): what a TBC wheel block starts from, and what a key
   it does not write keeps. RadiusRPM is 4e-6 m per rad/s in the game, here per rpm. */
static void default_tyre(Tyre *t) {
    memset(t, 0, sizeof(*t));
    t->grip_lat = t->grip_long = 1.3f;
    t->radius = 0.325f;
    t->radius_rpm = 4.0e-6f / 9.5492966f;
    t->ai_grip = 1.0f;
    t->ai_peak = 0.0625f;
    t->ai_model = -1.0f;
    /* The AI tyre's curve until its slip curves are known (ai_shape_set): the slope 3. */
    t->ai_shape[0] = 1.0f;
    t->ai_shape[1] = -3.0f;
    t->ai_shape[2] = 3.0f;
    t->load_sens[0] = -2.0e-5f;
    t->load_sens[1] = 0.1f;
    t->load_sens[2] = 45000.0f;
    memcpy(t->lat_sens, t->load_sens, sizeof(t->lat_sens));
    memcpy(t->long_sens, t->load_sens, sizeof(t->long_sens));
    t->lat_peak[0] = 0.1f; t->lat_peak[1] = 0.2f; t->lat_peak[2] = 30000.0f;
    memcpy(t->long_peak, t->lat_peak, sizeof(t->long_peak));
    t->camber[0] = 2.5f;
    t->camber[1] = 0.1f;
    t->rolling = 1000.0f;
    t->spring_base = 50000.0f;
    t->spring_kpa = 1000.0f;
    t->damper = 500.0f;
    t->wet_lat = t->wet_long = 1.0f;
    t->width = 0.365f;
    t->rim[1] = 750000.0f;
    t->rim[2] = 7500.0f;
    t->rim[3] = 3.0f;
    t->heating[0] = 0.487f;
    t->heating[1] = 0.01f;
    t->transfer[0] = 0.006f;
    t->transfer[1] = 0.004f;
    t->transfer[2] = 1.0e-4f;
    t->air_tread = 0.005f;
    t->opt_temp = 90.0f;
    t->start_temp = 86.7f;
    t->opt_press[0] = 139.0f;
    t->grip_tp[0] = 0.9f;
    t->grip_tp[1] = 0.9f;
    t->grip_tp[2] = 0.6f;
    t->heat_distrib[0] = 0.18f;
    t->heat_distrib[1] = 36.0f;
    t->min_speed = SLIP_MIN_SPEED;
    t->wear_rate = 1.1904e-7f;
    t->ai_wear = 1e-8f;
    t->ai_pit = 0.85f;
    t->heat_base_peak[0] = 0.15f;
    {
        int n;
        for (n = 0; n < 17; n++) t->wear_curve[n] = 1.0f - 0.01953125f * (float)n;
    }
#if !PR_FLOAT
    {
        /* The player's: the constructor's values in double (the memset left the others 0). */
        static const double load[3] = {-2.0e-5, 0.1, 45000.0}, peak[3] = {0.1, 0.2, 30000.0};
        int n;
        t->pl_grip_lat = t->pl_grip_long = 1.3;
        t->pl_radius = 0.325;
        t->pl_radius_rpm = PR_RPM_W(4.0e-6);
        for (n = 0; n < 3; n++) {
            t->pl_lat_sens[n] = t->pl_long_sens[n] = load[n];
            t->pl_lat_peak[n] = t->pl_long_peak[n] = peak[n];
        }
        t->pl_camber[0] = 2.5;
        t->pl_camber[1] = 0.1;
        t->pl_rolling = 1000.0;
        t->pl_spring_base = 50000.0;
        t->pl_spring_kpa = 1000.0;
        t->pl_damper = 500.0;
        t->pl_wet_lat = t->pl_wet_long = 1.0;
        t->pl_width = 0.365;
        t->pl_rim[1] = 750000.0;
        t->pl_rim[2] = 7500.0;
        t->pl_rim[3] = 3.0;
        t->pl_heating[0] = 0.487;
        t->pl_heating[1] = 0.01;
        t->pl_transfer[0] = 0.006;
        t->pl_transfer[1] = 0.004;
        t->pl_transfer[2] = 1.0e-4;
        t->pl_air_tread = 0.005;
        t->pl_opt_temp = 90.0;
        t->pl_start_temp = 86.7;
        t->pl_opt_press[0] = 139.0;
        t->pl_grip_tp[0] = 0.9;
        t->pl_grip_tp[1] = 0.9;
        t->pl_grip_tp[2] = 0.6;
        t->pl_heat_distrib[0] = 0.18;
        t->pl_heat_distrib[1] = 36.0;
        t->pl_min_speed = SLIP_MIN_SPEED;
        t->pl_wear_rate = 1.1904e-7;
        t->pl_heat_base_peak[0] = 0.15;
        for (n = 0; n < 17; n++) t->pl_wear_curve[n] = 1.0 - 0.01953125 * (double)n;
    }
#endif
}

/* The player's slip curve as the game builds it (spec_pneu_joueur 3.6): the points at the integer abscissas 0 .. N - 1,
   Hermite cubics with centred tangents, the first tangent extrapolated from the next two (y1 - y0 with 3 points or
   fewer), the last one 0, and a constant last segment. The true maximum over the cubics (ends and the roots of the
   derivative strictly inside each segment, the first one winning a tie, from 0) gives ymax and its fractional abscissa
   xp; every segment is divided by ymax, so the peak is exactly 1. Built in double from the raw points and kept in each
   segment's own coordinate t = X - i: the game's global x^3 form loses its precision in single precision. */
/* The cubics of n raw points y over their maximum: seg (a, b, c, d of each segment), the maximum and its abscissa;
   *bad 4 when the curve has no positive peak past 0 (then kept raw). */
static void hermite_fit(const double *y, int n, double (*seg)[4], double *ymax, double *xp_out, int *bad) {
    double *m = g_ftab->fit_m;
    double best = 0, xp = 0;
    int pass, i;
    m[0] = n <= 3 ? y[1] - y[0] : (y[2] - y[0]) - 0.5 * (y[3] - y[1]);
    for (i = 1; i < n - 1; i++) m[i] = 0.5 * (y[i + 1] - y[i - 1]);
    m[n - 1] = 0;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < n; i++) {
            double a = 0, b = 0, cc = 0, d = y[i];
            if (i < n - 1) {
                double dy = y[i + 1] - y[i];
                cc = m[i];
                b = 3.0 * dy - 2.0 * m[i] - m[i + 1];
                a = m[i] + m[i + 1] - 2.0 * dy;
            }
            if (pass == 1) {
                seg[i][0] = a / best;
                seg[i][1] = b / best;
                seg[i][2] = cc / best;
                seg[i][3] = d / best;
                continue;
            }
            {
                double r[2], v;
                int nr = 0, k;
                if (d > best) {
                    best = d;
                    xp = i;
                }
                /* p'(t) = 3a t^2 + 2b t + c */
                if (fabs(a) > 1e-15) {
                    double disc = 4.0 * b * b - 12.0 * a * cc;
                    if (disc >= 0) {
                        double sq = sqrt(disc);
                        r[nr++] = (-2.0 * b - sq) / (6.0 * a);
                        r[nr++] = (-2.0 * b + sq) / (6.0 * a);
                    }
                } else if (fabs(b) > 1e-15) {
                    r[nr++] = -cc / (2.0 * b);
                }
                for (k = 0; k < nr; k++) {
                    if (!(r[k] > 0 && r[k] < 1.0)) continue;
                    v = ((a * r[k] + b) * r[k] + cc) * r[k] + d;
                    if (v > best) {
                        best = v;
                        xp = i + r[k];
                    }
                }
                v = a + b + cc + d;
                if (v > best) {
                    best = v;
                    xp = i + 1;
                }
            }
        }
        if (pass == 0 && !(best > 1e-9 && xp > 0)) {
            /* A curve with no positive peak past 0: the game divides its coefficients by its maximum (0), the port
               keeps it raw and refuses a player's vehicle that would drive on it (compound_unusable). */
            best = 1.0;
            xp = 1.0;
            if (!*bad) *bad = 4;
        }
    }
    *ymax = best;
    *xp_out = xp;
}

static void curve_hermite(Curve *c) {
    double *y = g_ftab->fit_y, (*seg)[4] = g_ftab->fit_seg;
    double best, xp;
    int n = c->count, i, k;
    memset(c->seg, 0, sizeof(c->seg));
#if !PR_FLOAT
    memset(c->pl_seg, 0, sizeof(c->pl_seg));
#endif
    if (n < 2) {
        c->seg[0][3] = 1.0f;
        c->xp = 1.0f;
        c->ymax = 1.0f;
        c->c8 = 0;
#if !PR_FLOAT
        c->pl_seg[0][3] = 1.0;
        c->pl_xp = 1.0;
        c->pl_c8 = 0;
#endif
        return;
    }
    for (i = 0; i < n; i++) y[i] = c->data[i];
    hermite_fit(y, n, seg, &best, &xp, &c->bad);
    for (i = 0; i < n; i++) {
        for (k = 0; k < 4; k++) c->seg[i][k] = (float)seg[i][k];
    }
    c->ymax = (float)best;
    c->xp = (float)xp;
    c->c8 = c->step > 0 ? (1.0f - c->dropoff) / (c->step * c->xp) : 0;
#if !PR_FLOAT
    {
        /* The player's from the points read in double. */
        int bad = c->bad;
        hermite_fit(c->pl_raw, n, c->pl_seg, &best, &c->pl_xp, &bad);
        c->pl_c8 = c->pl_step > 0 ? (1.0 - c->pl_dropoff) / (c->pl_step * c->pl_xp) : 0;
    }
#endif
}

/* The player's slip curve at slip s for the peak slip sp (spec_pneu_joueur 3.6): up to sp the curve is stretched so
   its maximum falls on sp; past it the abscissa moves on linearly in DropoffFunction D, X = xp [1 + (s - sp)(D / sp +
   c8)]: D = 1 stretches the dropoff with the rest, D = 0 moves it by Step per point of absolute slip. Constant beyond
   the last point. */
float slip_curve(const Curve *c, float s, float sp) {
    int last = c->count > 1 ? c->count - 1 : 0, i;
    const float *p;
    float x, t;
    if (!(sp > 1e-6f)) sp = 1e-6f;
    x = s <= sp ? c->xp * s / sp : c->xp * (1.0f + (s - sp) * (c->dropoff / sp + c->c8));
    if (!(x > 0)) x = 0;
    if (x >= (float)last) return c->seg[last][3];
    i = (int)x;
    t = x - (float)i;
    p = c->seg[i];
    return ((p[0] * t + p[1]) * t + p[2]) * t + p[3];
}

/* The same for the player's tyre (tyre_eval, tyre_consts): in double on the curve built from the points read in double
   (pl_seg), as the game's player; in float slip_curve. */
preal slip_curve_pl(const Curve *c, preal s, preal sp) {
#if PR_FLOAT
    return slip_curve(c, s, sp);
#else
    int last = c->count > 1 ? c->count - 1 : 0, i;
    const double *p;
    double x, t;
    if (!(sp > 1e-6)) sp = 1e-6;
    x = s <= sp ? c->pl_xp * s / sp : c->pl_xp * (1.0 + (s - sp) * (c->pl_dropoff / sp + c->pl_c8));
    if (!(x > 0)) x = 0;
    if (x >= (double)last) return c->pl_seg[last][3];
    i = (int)x;
    t = x - (double)i;
    p = c->pl_seg[i];
    return ((p[0] * t + p[1]) * t + p[2]) * t + p[3];
#endif
}

/* The AI tyre's curve (as it fits an AI tyre): the wheel's three slip curves, LatCurve twice, BrakingCurve and
   TractiveCurve, read as the player's (slip_curve) at the slip 0.0001 for a peak slip of 1, their sum x 2500, at most
   3, is the initial slope S; the AI tyre's force over the demand is then (S - 2) u^2 + (3 - 2 S) u + S up to the peak u
   = 1: the force over Fmax rises with the slope S at no slip and flat at the peak. A curve rising to its peak as
   steeply as a cubic or more gives 3, the shape spec_ai_physics 2.4 d took for every tyre: the BMW F1 2007's curves
   give 3, the Hammer's "Default" (its peak at its twelfth point, the second one at 0.175) 1.99, a tyre about 1.5 times
   as soft at small slips (the real game's recording 037: the Hammer's rear tyres slip 1.43 to 1.51 times the port's at
   full throttle, its body slides 0.9 degree more in the corners). The three coefficients are worked out in double and
   kept as floats, as the game's. */
static void ai_shape_set(Tyre *t) {
    const int idx[3] = {t->lat_curve, t->brake_curve, t->long_curve};
    double sum = 0;
    int k;
    for (k = 0; k < 3; k++) {
        const Curve *c = &D->curves[idx[k] >= 0 && idx[k] < D->curve_count ? idx[k] : 0];
        sum += (k == 0 ? 2.0 : 1.0) * (double)slip_curve(c, 0.0001f, 1.0f);
    }
    sum *= 2500.0;
    if (!(sum < 3.0)) sum = 3.0;
    t->ai_shape[0] = (float)(sum - 2.0);
    t->ai_shape[1] = (float)(3.0 - 2.0 * sum);
    t->ai_shape[2] = (float)sum;
}

/* AI tyre: TBC curves normalised to their largest point and joined by a cubic spline (natural ends). The player's
   Hermite cubics are built first, from the raw points. */
static void finish_curve(Curve *c) {
    float u[CURVE_POINTS];
    int i;
    /* The game's reader (tire_manager.cpp) leaves a curve without points (its trace says why) when its Step is not
       positive, when it has fewer than 3 points or when the first is not 0: a tyre using it then reads past its table.
       A curve with no positive value is divided by 0 (the game's normalisation). phys_load refuses a player's vehicle
       whose mounted compound uses such a curve or one its TBC does not have ("Could not find one of tire slip curves"),
       as the game cannot drive it; the port keeps the points for anything else. */
    c->bad = !(c->step > 0) ? 1 : c->count < 3 ? 2 : c->data[0] != 0 ? 3 : 0;
    if (c->bad == 1) load_note("Tire slip curve step must be positive for curve \"%s\"", c->name);
    else if (c->bad == 2) load_note("Need at least %d data points found for tire slip curve \"%s\"", 3, c->name);
    else if (c->bad == 3) load_note("First data point must be zero in tire slip curve \"%s\"", c->name);
    curve_hermite(c);
    c->peak = 0;
    for (i = 1; i < c->count; i++) {
        if (c->data[i] > c->data[c->peak]) c->peak = i;
    }
    if (c->data[c->peak] > 1e-6f) {
        float s = 1.0f / c->data[c->peak];
        for (i = 0; i < c->count; i++) c->data[i] *= s;
    }
    if (c->peak < 1) c->peak = 1;
    memset(c->d2, 0, sizeof(c->d2));
    if (c->count < 3) return;
    u[0] = 0;
    for (i = 1; i < c->count - 1; i++) {
        float p = 0.5f * c->d2[i - 1] + 2.0f;
        c->d2[i] = -0.5f / p;
        u[i] = (c->data[i + 1] - 2.0f * c->data[i] + c->data[i - 1]);
        u[i] = (6.0f * u[i] / 2.0f - 0.5f * u[i - 1]) / p;
    }
    c->d2[c->count - 1] = 0;
    for (i = c->count - 2; i >= 0; i--) c->d2[i] = c->d2[i] * c->d2[i + 1] + u[i];
}

/* Wear grip curve of a TBC wheel block (spec_reglages D.1): WearGrip1 gives the grip at 1/16 .. 8/16 of wear,
   WearGrip2 at 9/16 .. 16/16. The older WearGrip gives 1/8 .. 8/8 (the even points), the odd points being the
   middles, and loses to the newer keys whatever their order. A short list keeps the default points. */
static void wear_grip_key(Tyre *t, const char *key, const char *val, unsigned char *seen_new) {
    float v[8];
    preal d[8];
    int n = parse_tuple(val, v, 8), j;
    parse_tuple_pr(val, v, d, n);
    if (strcasecmp(key, "WearGrip") == 0) {
        if (*seen_new) return;
        for (j = 0; j < n; j++) {
            t->wear_curve[2 * j + 2] = v[j];
            PR_PL(t->pl_wear_curve[2 * j + 2], d[j]);
        }
        for (j = 0; j < 8; j++) {
            t->wear_curve[2 * j + 1] = 0.5f * (t->wear_curve[2 * j] + t->wear_curve[2 * j + 2]);
            PR_PL(t->pl_wear_curve[2 * j + 1], PR(0.5) * (t->pl_wear_curve[2 * j] + t->pl_wear_curve[2 * j + 2]));
        }
        return;
    }
    *seen_new = 1;
    for (j = 0; j < n; j++) {
        t->wear_curve[(key[8] == '2' ? 9 : 1) + j] = v[j];
        PR_PL(t->pl_wear_curve[(key[8] == '2' ? 9 : 1) + j], d[j]);
    }
}

/* A TBC wheel block while it is read (spec_physique_inventaire 4.13.1): the keys since its label, from the
   constructor values, its curve names and whether WearGrip1/2 came. */
typedef struct TyreRec {
    Tyre t;
    char lat[32], brk[32], lon[32];
    unsigned char wear_new;
} TyreRec;

static void tyre_rec_reset(TyreRec *r) {
    memset(r, 0, sizeof(*r));
    default_tyre(&r->t);
}

/* The wheels a TBC label names, bit i = wheel i (LF RF LR RR): LEFT is LF + LR, RIGHT is RF + RR. -1: no label. */
static int tyre_label(const char *line) {
    static const char *const names[10] = {"NONE:", "FRONTLEFT:", "FRONTRIGHT:", "REARLEFT:", "REARRIGHT:",
                                          "FRONT:", "REAR:", "LEFT:", "RIGHT:", "ALL:"};
    static const int masks[10] = {0, 1, 2, 4, 8, 3, 12, 5, 10, 15};
    int i;
    for (i = 0; i < 10; i++) {
        if (strcasecmp(line, names[i]) == 0) return masks[i];
    }
    return -1;
}

/* At the next label (or the compound's end) the block goes whole into the wheels its label named, then starts again
   from the constructor values. Keys before the first label go nowhere. */
static void tyre_rec_flush(Compound *cp, TyreRec *r, int mask) {
    int i;
    for (i = 0; i < 4; i++) {
        if (mask < 0 || !(mask & (1 << i))) continue;
        cp->tyre[i] = r->t;
        str_copy(cp->lat[i], sizeof(cp->lat[i]), r->lat);
        str_copy(cp->brk[i], sizeof(cp->brk[i]), r->brk);
        str_copy(cp->lon[i], sizeof(cp->lon[i]), r->lon);
    }
    tyre_rec_reset(r);
}

static void tyre_key(TyreRec *r, const char *key, const char *val) {
    Tyre *t = &r->t;
    float v[4] = {0};
    preal d[4];
    int n = parse_tuple(val, v, 4);
    /* The player's values beside the floats (PR_PL, PR_PL_N: nothing in float), the text in double as the game reads it. */
    parse_tuple_pr(val, v, d, n);
    if (strcasecmp(key, "DryLatLong") == 0 && n >= 2) { t->grip_lat = v[0]; t->grip_long = v[1]; PR_PL(t->pl_grip_lat, d[0]); PR_PL(t->pl_grip_long, d[1]); }
    if (strcasecmp(key, "WetLatLong") == 0 && n >= 2) { t->wet_lat = v[0]; t->wet_long = v[1]; PR_PL(t->pl_wet_lat, d[0]); PR_PL(t->pl_wet_long, d[1]); }
    if (strcasecmp(key, "Width") == 0 && n) { t->width = v[0]; PR_PL(t->pl_width, d[0]); }
    if (strcasecmp(key, "PneumaticTrail") == 0 && n) { t->trail = v[0]; PR_PL(t->pl_trail, d[0]); }
    if (strcasecmp(key, "Rim") == 0 && n) { memcpy(t->rim, v, sizeof(float) * (size_t)n); PR_PL_N(t->pl_rim, d, n); }
    if (strcasecmp(key, "OptimumPressureBase") == 0 && n) { t->opt_press[0] = v[0]; PR_PL(t->pl_opt_press[0], d[0]); }
    if (strcasecmp(key, "OptimumPressureMult") == 0 && n) { t->opt_press[1] = v[0]; PR_PL(t->pl_opt_press[1], d[0]); }
    if (strcasecmp(key, "TempAndPressGrip") == 0 && n >= 2) {
        t->grip_tp[0] = t->grip_tp[1] = v[0];
        t->grip_tp[2] = v[1];
        PR_PL(t->pl_grip_tp[0], d[0]);
        PR_PL(t->pl_grip_tp[1], d[0]);
        PR_PL(t->pl_grip_tp[2], d[1]);
    }
    if (strcasecmp(key, "AIGripMult") == 0 && n) t->ai_grip = v[0];
    if (strcasecmp(key, "AIPeakSlip") == 0 && n) t->ai_peak = v[0];
    if (strcasecmp(key, "AITireModel") == 0 && n) t->ai_model = v[0];
    if (strcasecmp(key, "Radius") == 0 && n) { t->radius = v[0]; PR_PL(t->pl_radius, d[0]); }
    if (strcasecmp(key, "RadiusRPM") == 0 && n) { t->radius_rpm = v[0]; PR_PL(t->pl_radius_rpm, d[0]); }
    if (strcasecmp(key, "MinSpeed") == 0 && n) { t->min_speed = v[0] < 0.1f ? 0.1f : v[0]; PR_PL(t->pl_min_speed, d[0] < PR(0.1) ? PR(0.1) : d[0]); }
    if (strcasecmp(key, "SpeedEffects") == 0 && n >= 2) { t->speed_half = v[0]; t->speed_equiv = v[1]; PR_PL(t->pl_speed_half, d[0]); PR_PL(t->pl_speed_equiv, d[1]); }
    if (strcasecmp(key, "LoadSens") == 0 && n >= 3) {
        memcpy(t->load_sens, v, sizeof(t->load_sens));
        memcpy(t->lat_sens, v, sizeof(t->lat_sens));
        memcpy(t->long_sens, v, sizeof(t->long_sens));
        PR_PL_N(t->pl_lat_sens, d, 3);
        PR_PL_N(t->pl_long_sens, d, 3);
    }
    if (strcasecmp(key, "LoadSensLat") == 0 && n >= 3) { memcpy(t->lat_sens, v, sizeof(t->lat_sens)); PR_PL_N(t->pl_lat_sens, d, 3); }
    if (strcasecmp(key, "LoadSensLong") == 0 && n >= 3) { memcpy(t->long_sens, v, sizeof(t->long_sens)); PR_PL_N(t->pl_long_sens, d, 3); }
    if (strcasecmp(key, "LatPeak") == 0 && n >= 3) { memcpy(t->lat_peak, v, sizeof(t->lat_peak)); PR_PL_N(t->pl_lat_peak, d, 3); }
    if (strcasecmp(key, "LongPeak") == 0 && n >= 3) { memcpy(t->long_peak, v, sizeof(t->long_peak)); PR_PL_N(t->pl_long_peak, d, 3); }
    if (strcasecmp(key, "CamberLatLong") == 0 && n >= 3) { memcpy(t->camber, v, sizeof(t->camber)); PR_PL_N(t->pl_camber, d, 3); }
    if (strcasecmp(key, "RollingResistance") == 0 && n) { t->rolling = v[0]; PR_PL(t->pl_rolling, d[0]); }
    if (strcasecmp(key, "SpringBase") == 0 && n) { t->spring_base = v[0]; PR_PL(t->pl_spring_base, d[0]); }
    if (strcasecmp(key, "SpringkPa") == 0 && n) { t->spring_kpa = v[0]; PR_PL(t->pl_spring_kpa, d[0]); }
    if (strcasecmp(key, "Damper") == 0 && n) { t->damper = v[0]; PR_PL(t->pl_damper, d[0]); }
    if (strcasecmp(key, "Heating") == 0 && n >= 2) { memcpy(t->heating, v, sizeof(t->heating)); PR_PL_N(t->pl_heating, d, 2); }
    if (strcasecmp(key, "Transfer") == 0 && n >= 3) { memcpy(t->transfer, v, sizeof(t->transfer)); PR_PL_N(t->pl_transfer, d, 3); }
    if (strcasecmp(key, "AirTreadRate") == 0 && n) { t->air_tread = v[0]; PR_PL(t->pl_air_tread, d[0]); }
    if (strcasecmp(key, "Temperatures") == 0 && n >= 2) { t->opt_temp = v[0]; t->start_temp = v[1]; PR_PL(t->pl_opt_temp, d[0]); PR_PL(t->pl_start_temp, d[1]); }
    if (strcasecmp(key, "OptimumTemp") == 0 && n) { t->opt_temp = v[0]; PR_PL(t->pl_opt_temp, d[0]); }
    if (strcasecmp(key, "HeatDistrib") == 0 && n >= 2) {
        t->heat_distrib[0] = v[0] > 0 ? v[0] * 3.14159265f / 180.0f : 0;
        t->heat_distrib[1] = v[1] > 0 ? v[1] : 0;
        /* The player's in the reader's radians (x 0.017453292519943295). */
        PR_PL(t->pl_heat_distrib[0], d[0] > 0 ? d[0] * PL_DEG : 0);
        PR_PL(t->pl_heat_distrib[1], d[1] > 0 ? d[1] : 0);
    }
    if (strcasecmp(key, "HeatBasePeak") == 0 && n >= 2) { memcpy(t->heat_base_peak, v, sizeof(t->heat_base_peak)); PR_PL_N(t->pl_heat_base_peak, d, 2); }
    if (strcasecmp(key, "WearRate") == 0 && n) { t->wear_rate = v[0] * 3.2f; PR_PL(t->pl_wear_rate, d[0] * PR(3.2)); }
    if (strcasecmp(key, "AIWear") == 0 && n) t->ai_wear = v[0];
    if (strcasecmp(key, "AIPitThreshold") == 0 && n) t->ai_pit = v[0];
    if (strcasecmp(key, "WearGrip") == 0 || strcasecmp(key, "WearGrip1") == 0 || strcasecmp(key, "WearGrip2") == 0) {
        wear_grip_key(t, key, val, &r->wear_new);
    }
    if (strcasecmp(key, "OptimumPressure") == 0 && n >= 2) { memcpy(t->opt_press, v, sizeof(t->opt_press)); PR_PL_N(t->pl_opt_press, d, 2); }
    if (strcasecmp(key, "GripTempPress") == 0 && n >= 3) { memcpy(t->grip_tp, v, sizeof(t->grip_tp)); PR_PL_N(t->pl_grip_tp, d, 3); }
    if (strcasecmp(key, "LatCurve") == 0) str_copy(r->lat, sizeof(r->lat), val);
    if (strcasecmp(key, "BrakingCurve") == 0) str_copy(r->brk, sizeof(r->brk), val);
    if (strcasecmp(key, "TractiveCurve") == 0) str_copy(r->lon, sizeof(r->lon), val);
}

static int g_test_rain_tyre; /* test word "raintyre" (phys_test_rain_tyre) */

/* ~Slicks In The Wet (port.h; PORTING "Slicks in the wet (port choice)"): is a compound a slick, a tyre without a tread?
   The TBC has no key for a tread, and no number of it tells a slick from a road tyre (the stock cars' Street, Sport
   and race compounds share their slip peaks, temperatures, wear and wet / dry ratios: ZR's Street and Race differ in
   their grip alone). What the files do say: the game's own marks of a rain tyre, WetWeather=1 (the pit menu's,
   spec_meteo 7.1) and the names its AI takes for rain (Intermediate, Wet and Monsoon Compound, spec_stands 3.3), and
   the compound's name, the one the player reads in the garage. A compound is a slick unless one of them marks it as
   treaded: WetWeather=1, a rain name of the game, or a word of a treaded tyre in its name (any case, within the name):
   the rain tyres' (wet, rain, inter, monsoon; pluie, lluvia, pioggia, regen), the road tyres' (street, road, sport,
   radial, touring, semi as in semi-slick, season as in all-season, winter, snow, rally) and the loose surfaces'
   (gravel, dirt, mud, terrain, offroad; tierra, terre, sterrato, schotter), and tread itself: English, and the rain's
   and the gravel's in the mods' other common languages. A slick named otherwise stays the game's (a race compound
   called Sports keeps its WetLatLong: the safe side); a treaded compound named without such a word is taken for a
   slick: its author names it so (the modders' guide, docs/MODDING_RAIN_TYRES.md). */
static int compound_slick(const char *name, int wet_weather) {
    static const char *const k_tread[] = {"wet",    "rain",   "inter",   "monsoon", "pluie",  "lluvia", "pioggia", "regen",
                                          "street", "road",   "sport",   "radial",  "touring", "semi",  "season",  "winter",
                                          "snow",   "rally",  "gravel",  "dirt",    "mud",    "terrain", "offroad", "tierra",
                                          "terre",  "sterrato", "schotter", "tread"};
    char low[32];
    size_t i;
    if (wet_weather || compound_category(name) >= 5) return 0;
    for (i = 0; i + 1 < sizeof(low) && name[i]; i++) low[i] = (char)tolower((unsigned char)name[i]);
    low[i] = 0;
    for (i = 0; i < sizeof(k_tread) / sizeof(k_tread[0]); i++) {
        if (strstr(low, k_tread[i])) return 0;
    }
    return 1;
}

/* ~Slicks In The Wet: the game's tyre blends its grip from DryLatLong to WetLatLong by the wetness, whatever the tyre
   (spec_pneu_joueur 3.8, spec_ia_pneus 3.4), and many authors gave their slicks a WetLatLong close to their dry grip
   (ISI's SRGP Race and rTrainer Slicks keep 0.81 to 1.00 of it): a slick then grips in the rain as a rain tyre. A
   tread drains the water out of the footprint; a smooth tyre has only the road's texture to do it, and the thin film
   left on the asperities lifts it the more, the faster it rolls (viscous hydroplaning: Horne, Yager and Taylor 1968,
   NASA TN D-4406; grooves cut into smooth tyres raised their wet braking friction most at the higher speeds, while
   the dry friction hardly depended on the tread, Horne and Leland 1962, NASA TN D-1376). The share a smooth tyre keeps
   of a treaded one's is measured: Gallaway, Rose, Scott and Schiller 1974, "Influence of water depths on friction
   properties of various pavement types", Texas Transportation Institute report 138-6, tables 3-6, 3-8, 3-10 and 3-16:
   the same tyre bald and with a full tread (the ASTM E-249 skid tyre, 0 and 10/32 inch; a Goodyear Wide Oval F70-14,
   0 to 2/32 and 6 to 9/32 inch) at 32 psi, locked, on four hot-mix asphalts of 0.30 to 0.81 mm of texture (the port's
   dense asphalt, 0.457 mm, among them), under simulated rain with less than 1 mm of water over the texture: smooth over treaded 0.813 at 20 mph, 0.572 at 40 mph, 0.496 at 60 mph
   (the means of 15 pairs; standard deviations 0.08 to 0.11). Between the speeds measured the share is interpolated,
   outside them held (no extrapolation). */
float phys_slick_share(float v) {
    static const float sv[3] = {8.9408f, 17.8816f, 26.8224f}, sk[3] = {0.813f, 0.572f, 0.496f};
    if (!(v > sv[0])) return sk[0];
    if (v >= sv[2]) return sk[2];
    if (v < sv[1]) return sk[0] + (sk[1] - sk[0]) * (v - sv[0]) / (sv[1] - sv[0]);
    return sk[1] + (sk[2] - sk[1]) * (v - sv[1]) / (sv[2] - sv[1]);
}

/* Where the share holds: a paved ground, the materials ~Standing Water fills (Sound=dry, wet or rumble: asphalt,
   concrete, kerbs), or no material (the game's grip 1, the default road). Grass, gravel and dirt keep the game's wet
   grip: the measurements are on asphalt. */
int slick_ground(const TrackTerrain *ter) {
    return !ter || ter->sound == TERRAIN_SOUND_DRY || ter->sound == TERRAIN_SOUND_WET || ter->sound == TERRAIN_SOUND_RUMBLE;
}

/* A slick's wet grip at v (m/s), lateral and longitudinal: its dry grip times the share, as a treaded tyre of the same
   rubber keeps its dry grip on a wet road but for the road's own loss (the TDF's Wet, on every tyre; ISI's TBC note
   gives a rain tyre a wet grip as high as its dry), never more than the compound's WetLatLong: the choice only takes
   grip away. The road's water blends it in (slick_water). */
void slick_wet(const Tyre *ty, float v, float *lat, float *lon) {
    float k = phys_slick_share(v);
    *lat = sim_fminf(ty->wet_lat, ty->grip_lat * k);
    *lon = sim_fminf(ty->wet_long, ty->grip_long * k);
}

/* The reference track the rain's water is reckoned on: the bounds of the FIA's circuit rules (International Sporting
   Code, Appendix O, 2023: a track width of at least 12 m, art. 7.3; a cross-fall of at least 1.5 %, art. 7.5), drained
   across its whole width. */
#define SLICK_ROAD_WIDTH_M 12.0f
#define SLICK_ROAD_CROSS_FALL 0.015f

/* The share of the road's texture the rain h fills (0..1). Gallaway's pairs were measured with the texture full (less
   than 1 mm of water over it): a slick loses its whole share there, and in proportion while the water fills only a part
   of the texture (the asperities above it dry). The water: the sheet flow's mean depth over the reference track
   (water_film_mean_mm) over the texture's depth (WATER_MTD_MM); full from h 0.334 (3.7 mm/h). The game's ground has no
   cross-fall of its own, so the map's runoff is not read: PORTING "Slicks in the wet (port choice)". */
float phys_slick_film(float rain) {
    float x = water_film_mean_mm(rain, SLICK_ROAD_WIDTH_M, SLICK_ROAD_CROSS_FALL) / WATER_MTD_MM;
    return x < 1.0f ? x : 1.0f;
}

float phys_slick_water(float w) {
    return (float)slick_water((preal)w);
}

/* Without a readable TBC: one compound at the constructor values and one curve. */
static void default_tyres(void) {
    Curve *c;
    int i;
    D->curves = xrealloc(D->curves, sizeof(Curve));
    D->compounds = xrealloc(D->compounds, sizeof(Compound));
    D->curve_count = D->compound_count = 1;
    c = &D->curves[0];
    memset(c, 0, sizeof(*c));
    memset(&D->compounds[0], 0, sizeof(D->compounds[0]));
    str_copy(D->compounds[0].name, sizeof(D->compounds[0].name), "Default");
    for (i = 0; i < 4; i++) {
        default_tyre(&D->compounds[0].tyre[i]);
        str_copy(D->compounds[0].lat[i], sizeof(D->compounds[0].lat[i]), "Default");
        str_copy(D->compounds[0].brk[i], sizeof(D->compounds[0].brk[i]), "Default");
        str_copy(D->compounds[0].lon[i], sizeof(D->compounds[0].lon[i]), "Default");
    }
    str_copy(c->name, sizeof(c->name), "Default");
    c->step = 0.01f;
    c->dropoff = 1.0f;
    c->count = 60;
    for (i = 0; i < c->count; i++) c->data[i] = i <= 10 ? sim_sinf(i / 10.0f * 1.5707963f) : 1.0f - (i - 10) * 0.005f;
#if !PR_FLOAT
    c->pl_step = 0.01;
    c->pl_dropoff = 1.0;
    for (i = 0; i < c->count; i++) c->pl_raw[i] = c->data[i];
#endif
    finish_curve(c);
}

/* Section name of a "[NAME]" line, trimmed, in place. */
static const char *section_name(char *line) {
    char *close = strchr(line, ']');
    if (close) *close = 0;
    return str_trim(line + 1);
}

/* The TBC's [SLIPCURVE] and [COMPOUND] sections, counted (load_tyres). */
static void count_tyre_sections(const uint8_t *text, int *curves, int *compounds) {
    const char *cursor;
    for (cursor = (const char *)text; *cursor;) {
        char line[512];
        const char *sec;
        cursor = text_next_line(cursor, line, sizeof(line));
        strip_comment(line);
        if (line[0] != '[') continue;
        sec = section_name(line);
        if (strcasecmp(sec, "SLIPCURVE") == 0) (*curves)++;
        else if (strcasecmp(sec, "COMPOUND") == 0) (*compounds)++;
    }
}

/* Each compound's wheels take their slip curves by name, their rain and slick kinds and the AI's shape
   (load_tyres). */
static void link_tyre_curves(void) {
    int c, i;
    for (c = 0; c < D->compound_count; c++) {
        for (i = 0; i < 4; i++) {
            Tyre *t = &D->compounds[c].tyre[i];
            t->lat_curve = curve_index(D->compounds[c].lat[i]);
            t->brake_curve = curve_index(D->compounds[c].brk[i]);
            t->long_curve = curve_index(D->compounds[c].lon[i]);
            t->rain = D->compounds[c].wet_weather;
            t->slick = compound_slick(D->compounds[c].name, D->compounds[c].wet_weather);
            ai_shape_set(t);
        }
    }
}

/* Test word "raintyre" (port tool, never in play): a TBC without the game's Wet Compound gets one, compound 0
   made a rain tyre by the ratios of the one installed rain tyre (RallyWorld's SafetyCar_FiaGT.tbc, its Wet
   Compound against its Soft Compound, front): DryLatLong x 0.857, WetLatLong 0.966 x compound 0's DryLatLong. */
static void add_test_rain_tyre(void) {
    int c, i, has = 0;
    for (c = 0; c < D->compound_count; c++) {
        if (strcasecmp(D->compounds[c].name, "Wet Compound") == 0) has = 1;
    }
    if (!has) {
        Compound *w;
        D->compounds = xrealloc(D->compounds, sizeof(Compound) * (size_t)(D->compound_count + 1));
        w = &D->compounds[D->compound_count];
        *w = D->compounds[0];
        str_copy(w->name, sizeof(w->name), "Wet Compound");
        w->wet_weather = 1;
        for (i = 0; i < 4; i++) {
            Tyre *t = &w->tyre[i];
            t->rain = 1;
            t->slick = 0;
            t->wet_lat = 0.966f * t->grip_lat;
            t->wet_long = 0.966f * t->grip_long;
            t->grip_lat *= 0.857f;
            t->grip_long *= 0.857f;
            PR_PL(t->pl_wet_lat, PR(0.966) * t->pl_grip_lat);
            PR_PL(t->pl_wet_long, PR(0.966) * t->pl_grip_long);
            PR_PL(t->pl_grip_lat, t->pl_grip_lat * PR(0.857));
            PR_PL(t->pl_grip_long, t->pl_grip_long * PR(0.857));
            ai_shape_set(t);
        }
        D->compound_count++;
    }
}

/* TBC (spec_physique_inventaire 4.13.1): [SLIPCURVE] blocks with a Data: table and [COMPOUND] blocks, all of them
   (counted first, no cap). A compound's wheel blocks are labelled NONE:, FRONTLEFT:, FRONTRIGHT:, REARLEFT:,
   REARRIGHT:, FRONT:, REAR:, LEFT:, RIGHT: or ALL:. An empty line closes the section; a comment line does not. */
static TyreRec g_tyre_rec_shared;
static PLAT_THREAD_LOCAL TyreRec *g_tyre_rec = &g_tyre_rec_shared;

void phys_files_tables_private(void) {
    if (g_ftab != &g_ftab_shared) return;
    g_ftab = xmalloc(sizeof(FilesTables));
    memset(g_ftab, 0, sizeof(FilesTables));
    g_tyre_rec = xmalloc(sizeof(TyreRec));
    memset(g_tyre_rec, 0, sizeof(TyreRec));
}

void load_tyres(const char *path) {
    TyreRec *rec = g_tyre_rec;
    uint8_t *text = 0;
    size_t size = 0;
    const char *cursor;
    int curves = 0, compounds = 0, compound = -1, mask = -1, in_data = 0;
    Curve *cur = 0;
    D->curve_count = 0;
    D->compound_count = 0;
    if (!path[0] || !read_file(path, &text, &size)) {
        load_note("tyres: the port's default compound");
        default_tyres();
        return;
    }
    text = xrealloc(text, size + 1);
    text[size] = 0;
    count_tyre_sections(text, &curves, &compounds);
    D->curves = xrealloc(D->curves, sizeof(Curve) * (size_t)(curves > 0 ? curves : 1));
    D->compounds = xrealloc(D->compounds, sizeof(Compound) * (size_t)(compounds > 0 ? compounds : 1));
    tyre_rec_reset(rec);
    for (cursor = (const char *)text; *cursor;) {
        char line[512], *eq, *key, *val;
        int closing, label;
        cursor = text_next_line(cursor, line, sizeof(line));
        closing = !str_trim(line)[0];
        if (!closing) {
            strip_comment(line);
            if (!line[0]) continue;
            closing = line[0] == '[';
        }
        if (closing) {
            if (cur) finish_curve(cur);
            if (compound >= 0) tyre_rec_flush(&D->compounds[compound], rec, mask);
            cur = 0;
            compound = -1;
            mask = -1;
            in_data = 0;
            if (line[0] != '[') continue;
            {
                const char *sec = section_name(line);
                if (strcasecmp(sec, "SLIPCURVE") == 0 && D->curve_count < curves) {
                    cur = &D->curves[D->curve_count++];
                    memset(cur, 0, sizeof(*cur));
                    cur->step = 0.01f;
                    cur->dropoff = 1.0f;
#if !PR_FLOAT
                    cur->pl_step = 0.01;
                    cur->pl_dropoff = 1.0;
#endif
                } else if (strcasecmp(sec, "COMPOUND") == 0 && D->compound_count < compounds) {
                    int i;
                    compound = D->compound_count++;
                    memset(&D->compounds[compound], 0, sizeof(D->compounds[compound]));
                    for (i = 0; i < 4; i++) default_tyre(&D->compounds[compound].tyre[i]);
                    tyre_rec_reset(rec);
                }
            }
            continue;
        }
        if (in_data && cur) {
            const char *p = line;
            while (*p && cur->count < CURVE_POINTS) {
                char *end;
                float f = strtof(p, &end);
                if (end == p) break;
#if !PR_FLOAT
                {
                    double d = strtod(p, NULL);
                    cur->pl_raw[cur->count] = (float)d == f ? d : (double)f;
                }
#endif
                cur->data[cur->count++] = f;
                p = end;
            }
            continue;
        }
        if (strcasecmp(line, "Data:") == 0) {
            in_data = 1;
            continue;
        }
        if (compound >= 0 && !strchr(line, '=') && (label = tyre_label(line)) >= 0) {
            tyre_rec_flush(&D->compounds[compound], rec, mask);
            mask = label;
            continue;
        }
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        key = str_trim(line);
        val = str_trim(eq + 1);
        if (*val == '"') {
            char *q;
            val++;
            q = strchr(val, '"');
            if (q) *q = 0;
        }
        if (cur) {
            float v[1] = {0};
            preal dv[1];
            int n = parse_tuple(val, v, 1);
            parse_tuple_pr(val, v, dv, n);
            if (strcasecmp(key, "Name") == 0) str_copy(cur->name, sizeof(cur->name), val);
            if (strcasecmp(key, "Step") == 0 && n) {
                cur->step = v[0];
#if !PR_FLOAT
                cur->pl_step = dv[0];
#endif
            }
            if (strcasecmp(key, "DropoffFunction") == 0 && n) {
                cur->dropoff = v[0];
#if !PR_FLOAT
                cur->pl_dropoff = dv[0];
#endif
            }
        } else if (compound >= 0) {
            if (strcasecmp(key, "Name") == 0) str_copy(D->compounds[compound].name, sizeof(D->compounds[compound].name), val);
            else if (strcasecmp(key, "WetWeather") == 0) D->compounds[compound].wet_weather = atoi(val) != 0;
            else tyre_key(rec, key, val);
        }
    }
    if (cur) finish_curve(cur);
    if (compound >= 0) tyre_rec_flush(&D->compounds[compound], rec, mask);
    free(text);
    if (D->curve_count == 0 || D->compound_count == 0) {
        default_tyres();
        return;
    }
    link_tyre_curves();
    if (g_test_rain_tyre) add_test_rain_tyre();
}

void phys_test_rain_tyre(int on) {
    g_test_rain_tyre = on;
}
