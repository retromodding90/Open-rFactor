/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the regions built during a session share (PORTING "Regions while driving", "Regions seen while driving"): the
   driving regions' builder (track_drive.c) and the seen regions' (track_view.c) each run on a thread of their own and
   read the scene's files through a view of the scene's window of their own (the scene's indexes belong to the main
   thread and are closed at the race load's end); a build reads each file once; an instance's pose comes from its lines
   as the scene reads them; the cells find the regions near a point. */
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

#include "common.h"
#include "gmt.h"
#include "plat.h"
#include "track_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- The builders' own view of the scene's window ---- */

void region_files_open(RegionFiles *f) {
    int i;
    memset(f, 0, sizeof(*f));
    f->dirs = calloc((size_t)(g_files.dir_count > 0 ? g_files.dir_count : 1), sizeof(*f->dirs));
    for (i = 0; f->dirs && i < g_files.dir_count; i++) {
        if (g_files.dirs[i].path[0]) mas_dir_open(&f->dirs[f->dir_n++], g_files.dirs[i].path);
    }
    for (i = 0; i < g_files.mas_count; i++) {
        if (!LIST_ROOM(f->src, f->src_cap, f->src_n + 1)) break;
        if (mas_index_open(&f->src[f->src_n], g_files.mas[i].path)) f->src_n++;
    }
}

void region_files_free(RegionFiles *f) {
    int i;
    for (i = 0; i < f->src_n; i++) mas_index_free(&f->src[i]);
    for (i = 0; i < f->dir_n; i++) mas_dir_free(&f->dirs[i]);
    free(f->src);
    free(f->dirs);
    memset(f, 0, sizeof(*f));
}

/* Where a file is: one of the view's archives' members (its archive in *src), else a loose file (*src -1, its path). */
static int files_find(RegionFiles *f, const char *name, int *src, char *member, size_t member_cap, char *path,
                      size_t path_cap) {
    int i;
    /* The window's folders first, then its archives in their order (the scene's rule, mas_search_where). */
    for (i = 0; i < f->dir_n; i++) {
        if (mas_dir_find(&f->dirs[i], name, path, path_cap)) {
            *src = -1;
            return 1;
        }
    }
    for (i = 0; i < f->src_n; i++) {
        const MasEntry *e = mas_index_entry(&f->src[i], name);
        if (!e) continue;
        *src = i;
        str_copy(member, member_cap, e->name);
        return 1;
    }
    return 0;
}

static int loose_read(const char *path, uint8_t **data, size_t *size) {
    PlatStat st;
    int fd, ok;
    if (plat_stat(path, &st) < 0 || st.size <= 0) return 0;
    fd = plat_open(path, PLAT_O_READ);
    if (fd < 0) return 0;
    *data = malloc((size_t)st.size);
    ok = *data && plat_read(fd, *data, (size_t)st.size) == (int)st.size;
    plat_close(fd);
    if (!ok) {
        free(*data);
        *data = 0;
        return 0;
    }
    *size = (size_t)st.size;
    return 1;
}

int region_files_read(RegionFiles *f, const char *name, uint8_t **data, size_t *size) {
    char member[120], path[PATH_CAP];
    int src;
    *data = 0;
    *size = 0;
    if (!name || !name[0] || !files_find(f, name, &src, member, sizeof(member), path, sizeof(path))) return 0;
    if (src >= 0) return mas_index_extract_plain(&f->src[src], member, data, size);
    return loose_read(path, data, size);
}

char *region_files_text(RegionFiles *f, const char *name) {
    uint8_t *data = 0, *ended;
    size_t size = 0;
    if (!region_files_read(f, name, &data, &size)) return 0;
    /* The lines read up to the file's end (a member's bytes have no ending zero). */
    ended = realloc(data, size + 1);
    if (!ended) {
        free(data);
        return 0;
    }
    ended[size] = 0;
    return (char *)ended;
}

/* ---- The files of a build, read once ---- */

const RegionFile *region_file_get(RegionFileSet *s, RegionFiles *files, const char *name) {
    RegionFile *f;
    int i;
    for (i = 0; i < s->n; i++) {
        if (strcasecmp(s->f[i].name, name) == 0) return &s->f[i];
    }
    if (!LIST_ROOM(s->f, s->cap, s->n + 1)) return 0;
    f = &s->f[s->n++];
    memset(f, 0, sizeof(*f));
    str_copy(f->name, sizeof(f->name), name);
    f->found = region_files_read(files, name, &f->data, &f->size);
    return f;
}

void region_file_set_free(RegionFileSet *s) {
    int i;
    for (i = 0; i < s->n; i++) free(s->f[i].data);
    free(s->f);
    memset(s, 0, sizeof(*s));
}

/* ---- An instance's pose ---- */

void region_pose_line(RegionPose *in, const char *line, int scale_on) {
    float v[3];
    int n, k;
    if ((n = scn_floats(line, "Pos", v, 3)) > 0) {
        for (k = 0; k < n; k++) in->pos[k] = v[k];
        in->posed = 1;
    }
    if ((n = scn_floats(line, "Orient", v, 3)) > 0) {
        for (k = 0; k < n; k++) in->ang[k] = v[k];
        in->posed = 1;
    }
    /* Scale (~Instance Scale, as the scene reads it): one factor or three, one of 0 or less taken as 1. */
    n = scale_on ? scn_floats(line, "Scale", v, 3) : 0;
    if (n == 1 || n == 3) {
        for (k = 0; k < 3; k++) in->scale[k] = v[n == 3 ? k : 0] > 0.0f ? v[n == 3 ? k : 0] : 1.0f;
        in->scaled = 1;
        in->posed = 1;
    }
}

void region_pose_apply(const RegionPose *in, GmtMesh *mesh) {
    float pose[12], mv[12];
    if (!in->posed) return;
    instance_pose(in->pos, in->ang, in->scaled ? in->scale : 0, pose);
    mesh_pose_move(mesh, pose, mv);
    mesh_move(mesh, mv);
}

/* ---- A region's file ---- */

/* One line of an instance's block: a mesh line (*kind REGION_LINE_HEIGHT or REGION_LINE_MESH, its file's name in
   file), the instance's own Render line (REGION_LINE_RENDER, its value in file), else its pose (REGION_LINE_POSE).
   Why the region cannot hold it (a moveable instance, one of VisGroups), 0 when it can. */
static const char *inst_line(const char *p, RegionPose *pose, int scale_on, char *file, size_t cap, int *kind) {
    *kind = REGION_LINE_POSE;
    if (scn_value(p, "HeightFile", file, cap) && file[0]) {
        *kind = REGION_LINE_HEIGHT;
    } else if (scn_value(p, "MeshFile", file, cap) && file[0]) {
        *kind = REGION_LINE_MESH;
    } else if (scn_value(p, "Moveable", file, cap) && strcasecmp(str_trim(file), "FALSE") != 0) {
        return "a moveable instance";
    } else if (starts_key(p, "VisGroups")) {
        return "an instance of VisGroups";
    } else if (scn_value(p, "Render", file, cap)) {
        *kind = REGION_LINE_RENDER;
    } else {
        /* An instance's own line, not a mesh's: its pose, as the scene reads it (scn_instance_line). */
        region_pose_line(pose, p, scale_on);
    }
    return 0;
}

/* A new instance: its pose (none yet), the builder told (REGION_LINE_OPEN, value its name). */
static const char *inst_open(const RegionWalk *w, const char *p) {
    RegionPoses *ps = w->poses;
    char name[64];
    if (!LIST_ROOM(ps->p, ps->cap, ps->n + 1)) return "no room to read it";
    memset(&ps->p[ps->n++], 0, sizeof(RegionPose));
    if (!scn_value(p, "Instance", name, sizeof(name))) name[0] = 0;
    return w->line(w->ctx, p, REGION_LINE_OPEN, str_trim(name));
}

/* A line of the current instance: its pose read, or the line given to the builder. */
static const char *inst_body(const RegionWalk *w, const char *p) {
    char v[96];
    int kind;
    const char *why = inst_line(p, &w->poses->p[w->poses->n - 1], w->scale_on, v, sizeof(v), &kind);
    if (why || kind == REGION_LINE_POSE) return why;
    return w->line(w->ctx, p, kind, v);
}

const char *region_walk(RegionFiles *files, const char *file, const RegionWalk *w) {
    char *text = region_files_text(files, file), line[512];
    const char *cur, *why = 0;
    int depth = 0, other = 0;
    if (!text) return "its file is not in the scene's window";
    for (cur = text; *cur && !why;) {
        char *p;
        cur = next_line_uncommented(cur, line, sizeof(line));
        p = str_trim(line);
        if (!*p) continue;
        if (*p == '{') {
            if (++depth > 1 && !other) why = "an instance inside another";
        } else if (*p == '}') {
            depth--;
        } else if (depth == 0) {
            /* a block that is not an instance (a light) is passed over */
            other = !starts_key(p, "Instance=");
            if (!other) why = inst_open(w, p);
        } else if (!other) {
            why = inst_body(w, p);
        }
    }
    free(text);
    return why;
}

void region_refuse_note(const char **why_slot, int *refused, unsigned *count, const char *why) {
    *why_slot = why;
    __atomic_store_n(refused, 1, __ATOMIC_RELEASE);
    __atomic_fetch_add(count, 1u, __ATOMIC_RELAXED);
}

/* ---- A builder's thread and its queue ---- */

static void queue_thread(void *arg) {
    RegionQueue *q = arg;
    thread_state_set(&q->fp);
    for (;;) {
        int i = -1;
        thread_sema_wait(&q->work);
        thread_mutex_lock(&q->lock);
        if (q->quit) {
            thread_mutex_unlock(&q->lock);
            break;
        }
        if (q->n > 0) {
            i = q->item[0];
            memmove(q->item, q->item + 1, (size_t)(q->n - 1) * sizeof(int));
            q->n--;
        }
        thread_mutex_unlock(&q->lock);
        if (i >= 0) q->turn(i);
    }
}

int region_queue_start(RegionQueue *q, const char *name, void (*turn)(int i)) {
    q->turn = turn;
    thread_state_get(&q->fp);
    if (thread_sema_create(&q->work, name, 0) != 0 || thread_mutex_create(&q->lock, name) != 0 ||
        thread_create(&q->thread, name, queue_thread, q, THREAD_CORE_ANY, 1 << 20) != 0) {
        return 0;
    }
    q->started = 1;
    return 1;
}

void region_queue_put(RegionQueue *q, int i, int first, int *state, int asked) {
    int k;
    thread_mutex_lock(&q->lock);
    if (__atomic_load_n(state, __ATOMIC_ACQUIRE) == asked) {
        /* asked already: still waiting, moved first when it is wanted now (being built: left to the thread) */
        for (k = 0; k < q->n && q->item[k] != i; k++) {}
        if (k < q->n && first && k > 0) {
            memmove(q->item + 1, q->item, (size_t)k * sizeof(int));
            q->item[0] = i;
        }
        thread_mutex_unlock(&q->lock);
        return;
    }
    if (!LIST_ROOM(q->item, q->cap, q->n + 1)) {
        thread_mutex_unlock(&q->lock);
        return;
    }
    if (first) {
        memmove(q->item + 1, q->item, (size_t)q->n * sizeof(int));
        q->item[0] = i;
    } else {
        q->item[q->n] = i;
    }
    q->n++;
    __atomic_store_n(state, asked, __ATOMIC_RELEASE);
    thread_mutex_unlock(&q->lock);
    thread_sema_post(&q->work);
}

void region_queue_stop(RegionQueue *q) {
    if (q->started) {
        thread_mutex_lock(&q->lock);
        q->quit = 1;
        thread_mutex_unlock(&q->lock);
        thread_sema_post(&q->work);
        thread_join(&q->thread);
        thread_sema_free(&q->work);
        thread_mutex_free(&q->lock);
    }
    free(q->item);
    memset(q, 0, sizeof(*q));
}

/* ---- The cells that find the regions near a point ---- */

float region_box_d2(const float b[4], float x, float z) {
    float dx = x < b[0] ? b[0] - x : x > b[2] ? x - b[2] : 0.0f;
    float dz = z < b[1] ? b[1] - z : z > b[3] ? z - b[3] : 0.0f;
    return dx * dx + dz * dz;
}

static int cell_of_x(const RegionCells *c, float x) {
    return (int)floorf((x - c->x0) / c->side);
}

static int cell_of_z(const RegionCells *c, float z) {
    return (int)floorf((z - c->z0) / c->side);
}

int region_cells_make(RegionCells *c, float side, const float *boxes, size_t stride, int n) {
    float x1 = -1e30f, z1 = -1e30f;
    int i, pass, *fill;
    memset(c, 0, sizeof(*c));
    c->side = side;
    c->x0 = c->z0 = 1e30f;
    for (i = 0; i < n; i++) {
        const float *b = (const float *)((const char *)boxes + (size_t)i * stride);
        if (b[0] < c->x0) c->x0 = b[0];
        if (b[1] < c->z0) c->z0 = b[1];
        if (b[2] > x1) x1 = b[2];
        if (b[3] > z1) z1 = b[3];
    }
    if (n <= 0) return 0;
    c->w = cell_of_x(c, x1) + 1;
    c->h = cell_of_z(c, z1) + 1;
    c->start = calloc((size_t)c->w * (size_t)c->h + 1, sizeof(int));
    fill = calloc((size_t)c->w * (size_t)c->h + 1, sizeof(int));
    if (!c->start || !fill) {
        free(fill);
        return 0;
    }
    /* Each region in the cells its box meets: a count, then the lists. */
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < n; i++) {
            const float *b = (const float *)((const char *)boxes + (size_t)i * stride);
            int cx, cz;
            for (cz = cell_of_z(c, b[1]); cz <= cell_of_z(c, b[3]); cz++) {
                for (cx = cell_of_x(c, b[0]); cx <= cell_of_x(c, b[2]); cx++) {
                    int k = cz * c->w + cx;
                    if (pass == 0) c->start[k + 1]++;
                    else c->items[c->start[k] + fill[k]++] = i;
                }
            }
        }
        if (pass == 0) {
            int k;
            for (k = 0; k < c->w * c->h; k++) c->start[k + 1] += c->start[k];
            c->items = malloc(((size_t)c->start[c->w * c->h] + 1) * sizeof(int));
            if (!c->items) {
                free(fill);
                return 0;
            }
        }
    }
    free(fill);
    return 1;
}

int region_cells_span(const RegionCells *c, float x, float z, float big, int span[4]) {
    span[0] = cell_of_x(c, x - big);
    span[1] = cell_of_z(c, z - big);
    span[2] = cell_of_x(c, x + big);
    span[3] = cell_of_z(c, z + big);
    if (!c->start || span[2] < 0 || span[3] < 0 || span[0] >= c->w || span[1] >= c->h) return 0;
    if (span[0] < 0) span[0] = 0;
    if (span[1] < 0) span[1] = 0;
    if (span[2] >= c->w) span[2] = c->w - 1;
    if (span[3] >= c->h) span[3] = c->h - 1;
    return 1;
}

void region_cells_free(RegionCells *c) {
    free(c->start);
    free(c->items);
    memset(c, 0, sizeof(*c));
}
