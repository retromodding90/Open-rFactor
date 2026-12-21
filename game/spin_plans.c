/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A car model's files read ahead (port, not in the game; PORTING "Files read ahead on the load threads"). Two ways:
   - its plan: the files its last load read, remembered by its VEH and its kind of load in memory and in the port's
     cache folder (model_plans.txt), so that its next load, in this session or another, has them all read ahead
     (spin_read_ahead_body: the field's models while the first ones load, a crowd's cars as they come near);
   - within a load: the meshes its GEN names as soon as its window is open, then the textures its materials name, put
     for the threads before the load asks for them one by one.
   A plan is only a list of files to read sooner: a load reads what it reads, a file it does not ask for is let go.
   The plans and their names are shared by the main thread and the models' load thread (LOCK_LOAD_PLANS, loadlock.h);
   a recording is its thread's own. */
#include "spin.h"
#include "common.h"
#include "fsutil.h"
#include "glview.h"
#include "gmt.h"
#include "hash.h"
#include "loadlock.h"
#include "mas.h"
#include "matreg.h"
#include "occl.h"
#include "omni.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "rainfx.h"
#include "readahead.h"
#include "rearview.h"
#include "shaders.h"
#include "shadows.h"
#include "simthread.h"
#include "soft.h"
#include "texanim.h"
#include "track.h"
#include "vec3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

#define PLANS_FILE "model_plans.txt"

typedef struct PlanFile {
    int archive; /* g_names' entry: the archive's path, or the loose file's */
    uint64_t ident;
    char member[sizeof(((MasEntry *)0)->name)]; /* "" for a loose file */
} PlanFile;

typedef struct ModelPlan {
    char key[PATH_CAP + 16];
    PlanFile *f;
    int n, cap;
    uint32_t written; /* the hash of its files as the file has them (0 none) */
} ModelPlan;

static char (*g_names)[PATH_CAP];
static int g_names_n, g_names_cap;
static int *g_name_slots; /* open addressing over g_names (its entry + 1, 0 free): a loose file is a name of its own */
static int g_name_slot_cap;
static ModelPlan *g_plans;
static int g_plans_n, g_plans_cap, g_plans_read, g_plans_lines;
static PLAT_THREAD_LOCAL ModelPlan g_rec; /* the plan being recorded */
static PLAT_THREAD_LOCAL int g_rec_on;
static PLAT_THREAD_LOCAL unsigned g_load_group; /* the files the loads under way put */
static PLAT_THREAD_LOCAL int g_group_depth;

/* The slot of a name in g_name_slots: its own, else the free one where it would go. */
static int plan_name_slot(const char *path) {
    uint32_t mask = (uint32_t)(g_name_slot_cap - 1), h = fnv1a32_text(path) & mask;
    while (g_name_slots[h] && strcmp(g_names[g_name_slots[h] - 1], path) != 0) h = (h + 1) & mask;
    return (int)h;
}

/* The slots made again twice as many, for the names kept (at most half of them used). */
static int name_slots_grow(void) {
    int cap = g_name_slot_cap ? 2 * g_name_slot_cap : 1024, i;
    int *slots = calloc((size_t)cap, sizeof(int));
    if (!slots) return 0;
    free(g_name_slots);
    g_name_slots = slots;
    g_name_slot_cap = cap;
    for (i = 0; i < g_names_n; i++) g_name_slots[plan_name_slot(g_names[i])] = i + 1;
    return 1;
}

static int name_index(const char *path) {
    int h;
    if (2 * (g_names_n + 1) > g_name_slot_cap && !name_slots_grow()) return -1;
    h = plan_name_slot(path);
    if (g_name_slots[h]) return g_name_slots[h] - 1;
    if (strlen(path) >= sizeof(g_names[0]) || !LIST_ROOM(g_names, g_names_cap, g_names_n + 1)) return -1;
    str_copy(g_names[g_names_n], sizeof(g_names[0]), path);
    g_name_slots[h] = g_names_n + 1;
    return g_names_n++;
}

static ModelPlan *plan_of(const char *key) {
    int i;
    for (i = 0; i < g_plans_n; i++) {
        if (strcmp(g_plans[i].key, key) == 0) return &g_plans[i];
    }
    return 0;
}

static void plan_add(ModelPlan *p, int archive, uint64_t ident, const char *member) {
    int i;
    if (archive < 0) return;
    for (i = 0; i < p->n; i++) {
        if (p->f[i].archive == archive && p->f[i].ident == ident && strcmp(p->f[i].member, member) == 0) return;
    }
    if (!LIST_ROOM(p->f, p->cap, p->n + 1)) return;
    p->f[p->n].archive = archive;
    p->f[p->n].ident = ident;
    str_copy(p->f[p->n].member, sizeof(p->f[0].member), member);
    p->n++;
}

/* A plan's files as text, in their order: what tells that a plan changed. */
static uint32_t plan_hash(const ModelPlan *p) {
    uint32_t h = FNV1A32_START;
    int k;
    for (k = 0; k < p->n; k++) {
        h = fnv1a32(h, g_names[p->f[k].archive], strlen(g_names[p->f[k].archive]));
        h = fnv1a32(h, &p->f[k].ident, sizeof(p->f[k].ident));
        h = fnv1a32(h, p->f[k].member, strlen(p->f[k].member) + 1);
    }
    return h ? h : 1;
}

/* A plan kept under its key, in the place of the one before. */
static ModelPlan *plan_keep(const ModelPlan *from) {
    ModelPlan *p = plan_of(from->key);
    if (!p) {
        if (!LIST_ROOM(g_plans, g_plans_cap, g_plans_n + 1)) return 0;
        p = &g_plans[g_plans_n++];
        memset(p, 0, sizeof(*p));
        str_copy(p->key, sizeof(p->key), from->key);
    }
    p->n = 0;
    if (from->n > 0 && !LIST_ROOM(p->f, p->cap, from->n)) return 0;
    if (from->n > 0) memcpy(p->f, from->f, (size_t)from->n * sizeof(PlanFile));
    p->n = from->n;
    return p;
}

static void plans_path(char *out, size_t cap) {
    snprintf(out, cap, "%s/%s", plat_cache_dir(), PLANS_FILE);
}

/* The plan read so far kept as the file has it. */
static void plan_read_done(ModelPlan *cur) {
    ModelPlan *kept = cur->key[0] ? plan_keep(cur) : 0;
    if (kept) kept->written = plan_hash(kept);
    cur->n = 0;
    cur->key[0] = 0;
}

/* One line of the file: "P key", "A ident archive member" or "L path", fields split by tabs. */
static void plans_line(char *line, ModelPlan *cur) {
    char *f[4];
    int n = 0;
    char *p = line;
    while (n < 4) {
        f[n++] = p;
        p = strchr(p, '\t');
        if (!p) break;
        *p++ = 0;
    }
    if (n == 2 && strcmp(f[0], "P") == 0) {
        plan_read_done(cur);
        str_copy(cur->key, sizeof(cur->key), f[1]);
    } else if (n == 4 && strcmp(f[0], "A") == 0 && cur->key[0]) {
        plan_add(cur, name_index(f[2]), strtoull(f[1], 0, 16), f[3]);
    } else if (n == 2 && strcmp(f[0], "L") == 0 && cur->key[0]) {
        plan_add(cur, name_index(f[1]), 0, "");
    }
}

/* The plans of the sessions before, read once (a later plan of a key in the place of an earlier one). */
static void plans_read(void) {
    char path[PATH_CAP];
    uint8_t *text = 0;
    size_t size = 0;
    ModelPlan cur;
    char *line, *next;
    load_lock(LOCK_LOAD_PLANS);
    if (g_plans_read || (g_plans_read = 1, plans_path(path, sizeof(path)), !read_file(path, &text, &size))) {
        load_unlock(LOCK_LOAD_PLANS);
        return;
    }
    memset(&cur, 0, sizeof(cur));
    for (line = (char *)text; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (next && next - line >= 2 && next[-2] == '\r') next[-2] = 0;
        g_plans_lines++;
        plans_line(line, &cur);
    }
    plan_read_done(&cur);
    load_unlock(LOCK_LOAD_PLANS);
    free(cur.f);
    free(text);
}

static void plan_write_one(int fd, const ModelPlan *p) {
    char line[PATH_CAP * 2 + 200];
    int k;
    snprintf(line, sizeof(line), "P\t%s\n", p->key);
    plat_write(fd, line, strlen(line));
    for (k = 0; k < p->n; k++) {
        const PlanFile *f = &p->f[k];
        if (f->member[0]) {
            snprintf(line, sizeof(line), "A\t%016llx\t%s\t%s\n", (unsigned long long)f->ident, g_names[f->archive],
                     f->member);
        } else {
            snprintf(line, sizeof(line), "L\t%s\n", g_names[f->archive]);
        }
        plat_write(fd, line, strlen(line));
    }
    g_plans_lines += 1 + p->n;
}

/* A plan added at the end of the file; the file written again with the plans alone when it holds twice their lines. */
static void plans_write(const ModelPlan *changed) {
    char path[PATH_CAP];
    int fd, i, live = 0;
    for (i = 0; i < g_plans_n; i++) live += 1 + g_plans[i].n;
    make_dirs(plat_cache_dir());
    plans_path(path, sizeof(path));
    if (g_plans_lines + 1 + changed->n <= 2 * live + 64) {
        fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_APPEND);
        if (fd < 0) return;
        plan_write_one(fd, changed);
    } else {
        fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
        if (fd < 0) return;
        g_plans_lines = 0;
        for (i = 0; i < g_plans_n; i++) plan_write_one(fd, &g_plans[i]);
    }
    plat_close(fd);
}

static void plan_key(const char *veh_path, int variant, int body, char *out, size_t cap) {
    snprintf(out, cap, "%c%c %s", variant == VARIANT_RACE ? 'R' : 'S', body ? 'b' : 'p', veh_path);
    str_tolower(out);
}

static void plan_note(void *ctx, const char *archive, uint64_t ident, const char *member) {
    int name;
    (void)ctx;
    if (!g_rec_on) return;
    load_lock(LOCK_LOAD_PLANS);
    name = name_index(archive);
    load_unlock(LOCK_LOAD_PLANS);
    plan_add(&g_rec, name, ident, member);
}

/* The threads, started by the main thread at its first need (spin's loads and read-aheads run there). */
static int threads_ready(void) {
    return !sim_parallel() && readahead_start();
}

void read_ahead_open(void) {
    if (!threads_ready()) return;
    if (g_group_depth++ == 0) g_load_group = readahead_group();
}

void read_ahead_close(void) {
    if (g_group_depth <= 0 || --g_group_depth > 0) return;
    /* what the loads put and did not ask for */
    readahead_cancel(g_load_group);
    g_load_group = 0;
}

/* The recording of a load's files: from nothing (more 0), or after the model's plan (more 1: the textures of a model
   of a field, read once the field's geometry is in, bodies_finish). */
static void record_begin(const char *veh_path, int variant, int body, int more) {
    const ModelPlan *was;
    read_ahead_open();
    if (!g_load_group) return;
    plans_read();
    plan_key(veh_path, variant, body, g_rec.key, sizeof(g_rec.key));
    g_rec.n = 0;
    load_lock(LOCK_LOAD_PLANS);
    was = more ? plan_of(g_rec.key) : 0;
    if (was && was->n > 0 && LIST_ROOM(g_rec.f, g_rec.cap, was->n)) {
        memcpy(g_rec.f, was->f, (size_t)was->n * sizeof(PlanFile));
        g_rec.n = was->n;
    }
    load_unlock(LOCK_LOAD_PLANS);
    g_rec_on = 1;
    readahead_record(plan_note, 0);
}

void plan_record_begin(const char *veh_path, int variant) {
    record_begin(veh_path, variant, g_body_load, 0);
}

void plan_record_more(const char *veh_path) {
    record_begin(veh_path, VARIANT_RACE, 1, 1);
}

void plan_record_end(int ok, int write) {
    ModelPlan *p;
    uint32_t h;
    if (!g_rec_on) return;
    g_rec_on = 0;
    readahead_record(0, 0);
    read_ahead_close();
    if (!ok || g_rec.n <= 0) return;
    load_lock(LOCK_LOAD_PLANS);
    p = plan_keep(&g_rec);
    h = p && write ? plan_hash(p) : 0;
    if (h && h != p->written) {
        plans_write(p);
        p->written = h;
    }
    load_unlock(LOCK_LOAD_PLANS);
}

/* A file of the load's window, put for the threads now: 1 when the window has it. */
int read_ahead_file(const char *name) {
    MasWhere w;
    if (!g_load_group || !name || !name[0] || !mas_search_where(&g_search, name, &w)) return 0;
    if (w.mas >= 0) {
        readahead_put(g_search.mas[w.mas].path, g_search.mas[w.mas].ident, w.member, READAHEAD_NOW, g_load_group);
    } else {
        readahead_put(w.path, 0, 0, READAHEAD_NOW, g_load_group);
    }
    return 1;
}

void read_ahead_meshes(void) {
    int i;
    for (i = 0; g_load_group && i < g_ld_reqs.n; i++) read_ahead_file(g_ld_reqs.v[i].file);
}

/* The file a texture of the model will be read from (texture_order's, the first the window has): image `file` of an
   animated one (-1: its plain name). */
static void read_ahead_texture(const char *texture, int file) {
    char base[80], ext[16] = "", files[2][224];
    char *dot;
    int n, t;
    if (!texture || !texture[0] || strcasecmp(texture, "MATH") == 0) return;
    str_copy(base, sizeof(base), texture);
    dot = strrchr(base, '.');
    if (dot) {
        str_copy(ext, sizeof(ext), dot);
        *dot = 0;
    }
    if (file >= 0) {
        char stem[80];
        snprintf(stem, sizeof(stem), "%.60s%02d", base, file);
        str_copy(base, sizeof(base), stem);
    }
    n = texture_order(base, ext, files, 0);
    for (t = 0; t < n; t++) {
        if (read_ahead_file(files[t])) return;
    }
}

void read_ahead_textures(void) {
    int i;
    if (!g_load_group) return;
    for (i = 0; i < g_want_n; i++) {
        if (!want_known(i)) read_ahead_texture(g_want[i].st.texture, g_want[i].cube ? -1 : g_want[i].file);
    }
    for (i = 0; i < g_part_count; i++) {
        if (g_pend[i].name[0] && !named_tex_known(g_pend[i].name, g_pend[i].frame)) {
            read_ahead_texture(g_pend[i].name, g_pend[i].frame);
        }
    }
}

unsigned spin_read_ahead_body(const char *veh_path, float prio, unsigned group) {
    char key[sizeof(g_rec.key)];
    const ModelPlan *p;
    int k;
    if (!veh_path || !veh_path[0] || !threads_ready() || spin_body_find(veh_path)) return 0;
    plans_read();
    plan_key(veh_path, VARIANT_RACE, 1, key, sizeof(key));
    load_lock(LOCK_LOAD_PLANS);
    p = plan_of(key);
    if (p && p->n > 0) {
        if (!group) group = readahead_group();
        for (k = 0; k < p->n; k++) readahead_put(g_names[p->f[k].archive], p->f[k].ident, p->f[k].member, prio, group);
    }
    load_unlock(LOCK_LOAD_PLANS);
    return p && p->n > 0 ? group : 0;
}

int spin_read_ahead_left(unsigned group) {
    return readahead_left(group);
}

void spin_read_ahead_drop(unsigned group) {
    readahead_cancel(group);
}
