/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* plat.h's reading functions over the mod archives' index (modfs_internal.h): a file's opening, reading and stat, a
   folder's listing with the archives' names merged in NTFS's order, each the machine's own call when nothing of the
   archives is at that path. A stored member is a window on the archive, a compressed one its file in the cache. */
#include "modfs_internal.h"

#include "stocklist.h"

/* ---- the windows: stored members and merged folders ---- */

#define WINS_MAX 512
typedef struct Win {
    int fd;      /* the machine's handle, -1 free */
    uint64_t base, size, pos;
} Win;

typedef struct DirWin {
    int fd;
    PlatDirEntry *items;
    int n, at;
} DirWin;

static Win g_win[WINS_MAX];
static int g_win_top;   /* slots in use are below it */
static int g_wins;      /* windows open */
static DirWin g_dwin[64];
static int g_dwin_top, g_dwins;

static Win *win_of(int fd) {
    int i;
    for (i = 0; i < g_win_top; i++) {
        if (g_win[i].fd == fd) return &g_win[i];
    }
    return 0;
}

static DirWin *dwin_of(int fd) {
    int i;
    for (i = 0; i < g_dwin_top; i++) {
        if (g_dwin[i].fd == fd) return &g_dwin[i];
    }
    return 0;
}

static Win *win_find(int fd) {
    Win *w;
    if (!g_wins) return 0;
    modfs_lock(&g_modfs.lock);
    w = win_of(fd);
    modfs_unlock(&g_modfs.lock);
    return w;
}

int member_open(int n) {
    const Node *node = &g_modfs.nodes[n];
    Arc *a;
    const ArcEntry *e;
    if (!file_at(n)) return -1;
    a = &g_modfs.arcs[node->arc];
    e = &a->list.e[node->entry];
    if (!e->readable) return -1;
    if (a->kind == ARC_DIR) {
        /* a folder's file, opened where it is: what the modder saved last */
        char path[PATH_CAP];
        return member_path(a, node->entry, path, sizeof(path)) ? plat_sys_open(path, PLAT_O_READ) : -1;
    }
    if ((a->kind == ARC_ZIP && e->method == ARC_STORED) || e->size == 0) {
        SysIo s;
        ArcIo io;
        uint64_t data = 0;
        int i;
        if (!io_open(a, &s, &io)) return -1;
        if (e->size && !(data = arc_zip_data(&io, e))) {
            plat_sys_close(s.fd);
            return -1;
        }
        modfs_lock(&g_modfs.lock);
        for (i = 0; i < WINS_MAX && i < g_win_top && g_win[i].fd >= 0; i++) {
        }
        if (i < WINS_MAX) {
            g_win[i].fd = s.fd;
            g_win[i].base = data;
            g_win[i].size = e->size;
            g_win[i].pos = 0;
            if (i == g_win_top) g_win_top++;
            g_wins++;
        }
        modfs_unlock(&g_modfs.lock);
        if (i >= WINS_MAX) {
            plat_sys_close(s.fd);
            return -1;
        }
        return s.fd;
    } else {
        char path[PATH_CAP];
        int ok = cache_found(a, node->entry);
        if (!ok) {
            modfs_lock(&g_modfs.unpack);
            ok = cache_ready(a, node->entry);
            modfs_unlock(&g_modfs.unpack);
        }
        if (!ok) return -1;
        cache_path(a, node->entry, path, sizeof(path), 0);
        return plat_sys_open(path, PLAT_O_READ);
    }
}

/* ---- plat.h's reading functions ---- */

/* The node of a file the series' archive gives before the game's own (modfs_select), -1 none. */
int first_node(const char *path) {
    int n;
    if (!g_modfs.first_n) return -1;
    n = node_of(path);
    return n > 0 && !g_modfs.nodes[n].is_dir && g_modfs.nodes[n].first ? n : -1;
}

int modfs_from_archive(const char *path) {
    PlatStat st;
    int n, r;
    if (!g_modfs.live) return 0;
    idx_read_lock();
    r = g_modfs.live && first_node(path) > 0;
    idx_read_unlock();
    if (r) return 1;
    if (loose_stat(path, &st) == 0) return 0;
    idx_read_lock();
    n = g_modfs.live ? node_of(path) : -1;
    r = file_at(n);
    idx_read_unlock();
    return r;
}

int modfs_unseen(const char *path) {
    int n, r;
    if (!g_modfs.live) return 0;
    idx_read_lock();
    n = g_modfs.live ? node_of(path) : -1;
    r = n > 0 && !g_modfs.nodes[n].is_dir && !g_modfs.nodes[n].game && g_modfs.nodes[n].base_arc >= 0 &&
        g_modfs.nodes[n].arc < 0;
    idx_read_unlock();
    return r;
}

int modfs_archive_of(const char *path, char *name, size_t cap) {
    return modfs_archive_file(path, name, cap, 0, 0);
}

int modfs_archive_file(const char *path, char *name, size_t cap, char *file, size_t fcap) {
    PlatStat st;
    int n, r = 0;
    if (cap) name[0] = 0;
    if (fcap) file[0] = 0;
    if (!g_modfs.live) return 0;
    idx_read_lock();
    n = g_modfs.live ? first_node(path) : -1;
    if (n <= 0 && g_modfs.live) {
        if (loose_stat(path, &st) == 0) {
            idx_read_unlock();
            return 0;
        }
        n = node_of(path);
        if (n > 0 && !file_at(n)) n = -1;
    }
    if (n > 0) {
        if (g_modfs.nodes[n].arc >= 0 && g_modfs.nodes[n].arc < g_modfs.arc_n) {
            str_copy(name, cap, g_modfs.arcs[g_modfs.nodes[n].arc].name);
            if (fcap) str_copy(file, fcap, g_modfs.arcs[g_modfs.nodes[n].arc].path);
        }
        r = 1;
    }
    idx_read_unlock();
    return r;
}

int plat_open(const char *path, int flags) {
    int fd, n, live;
    if (!g_idx_on || (flags & ~PLAT_O_READ)) return plat_sys_open(path, flags);
    idx_read_lock();
    live = g_modfs.live;
    if (live && (n = first_node(path)) > 0 && (fd = member_open(n)) >= 0) {
        idx_read_unlock();
        return fd;
    }
    idx_read_unlock();
    fd = loose_open(path, flags);
    if (fd >= 0 || !live) return fd;
    idx_read_lock();
    if (g_modfs.live) {
        n = node_of(path);
        if (file_at(n)) fd = member_open(n);
    }
    idx_read_unlock();
    return fd;
}

/* The port's own files are the machine's: no archive holds them (plat.h). */
int plat_open_held(const char *path) {
    return plat_sys_open_held(path);
}

int plat_read(int fd, void *buf, size_t size) {
    Win *w = win_find(fd);
    int r;
    if (!w) return plat_sys_read(fd, buf, size);
    if (w->pos >= w->size) return 0;
    if (size > w->size - w->pos) size = (size_t)(w->size - w->pos);
    r = plat_sys_pread(fd, buf, size, w->base + w->pos);
    if (r > 0) w->pos += (uint64_t)r;
    return r;
}

int plat_pread(int fd, void *buf, size_t size, uint64_t offset) {
    Win *w = win_find(fd);
    if (!w) return plat_sys_pread(fd, buf, size, offset);
    if (offset >= w->size) return 0;
    if (size > w->size - offset) size = (size_t)(w->size - offset);
    return plat_sys_pread(fd, buf, size, w->base + offset);
}

int64_t plat_seek(int fd, int64_t offset, int whence) {
    Win *w = win_find(fd);
    int64_t base;
    if (!w) return plat_sys_seek(fd, offset, whence);
    base = whence == PLAT_SEEK_CUR ? (int64_t)w->pos : whence == PLAT_SEEK_END ? (int64_t)w->size : 0;
    if (base + offset < 0) return -1;
    w->pos = (uint64_t)(base + offset);
    return (int64_t)w->pos;
}

int plat_close(int fd) {
    if (g_wins) {
        Win *w;
        modfs_lock(&g_modfs.lock);
        w = win_of(fd);
        if (w) {
            w->fd = -1;
            g_wins--;
            while (g_win_top > 0 && g_win[g_win_top - 1].fd < 0) g_win_top--;
        }
        modfs_unlock(&g_modfs.lock);
    }
    return plat_sys_close(fd);
}

static void time_copy(const ArcTime *t, PlatTime *out) {
    memset(out, 0, sizeof(*out));
    out->year = t->year;
    out->month = t->month;
    out->day = t->day;
    out->hour = t->hour;
    out->minute = t->minute;
    out->second = t->second;
}

/* A node's stat: a file's size and date, its archive's date as its creation (so that a changed archive changes every
   stamp the catalogue keeps of its files). */
static void node_stat(int n, PlatStat *out) {
    const Node *node = &g_modfs.nodes[n];
    const Arc *a = node->arc >= 0 ? &g_modfs.arcs[node->arc] : 0;
    memset(out, 0, sizeof(*out));
    out->is_dir = node->is_dir;
    if (a) out->ctime = a->mtime;
    if (node->is_dir) {
        if (a) out->mtime = a->mtime;
        return;
    }
    out->size = a->list.e[node->entry].size;
    time_copy(&a->list.e[node->entry].mtime, &out->mtime);
    if (!out->mtime.year) out->mtime = a->mtime;
    /* a folder's file: its own date as its creation too (a file changed changes its stamp, not the others') */
    if (a->kind == ARC_DIR) out->ctime = out->mtime;
}

/* plat_stat's: a folder's file stat'ed where it is now (its size and dates as the modder left them since the mount),
   the rest as the index has it. */
static void node_stat_now(int n, PlatStat *out) {
    const Node *node = &g_modfs.nodes[n];
    char path[PATH_CAP];
    if (!node->is_dir && node->arc >= 0 && g_modfs.arcs[node->arc].kind == ARC_DIR && member_path(&g_modfs.arcs[node->arc], node->entry, path, sizeof(path)) &&
        plat_sys_stat(path, out) == 0 && !out->is_dir)
        return;
    node_stat(n, out);
}

int plat_stat(const char *path, PlatStat *out) {
    int r, n, live;
    if (!g_idx_on) return plat_sys_stat(path, out);
    idx_read_lock();
    live = g_modfs.live;
    if (live && (n = first_node(path)) > 0) {
        node_stat_now(n, out);
        idx_read_unlock();
        return 0;
    }
    idx_read_unlock();
    r = loose_stat(path, out);
    if (r == 0 || !live) return r;
    idx_read_lock();
    if (g_modfs.live && (n = node_of(path)) > 0 && (dir_at(n) || file_at(n))) {
        node_stat_now(n, out);
        r = 0;
    }
    idx_read_unlock();
    return r;
}

/* The names of a listing, for the merge: a small hash of them without case. */
static int listed(const PlatDirEntry *items, int n, const uint32_t *slots, uint32_t cap, const char *name) {
    uint32_t h = hash_ci(name, 0) & (cap - 1);
    while (slots[h]) {
        if (name_fs_cmp(items[slots[h] - 1].name, name) == 0) return 1;
        h = (h + 1) & (cap - 1);
    }
    (void)n;
    return 0;
}

static int dir_open_idx(const char *path);

int plat_dir_open(const char *path) {
    int r;
    if (!g_idx_on) return plat_sys_dir_open(path);
    idx_read_lock();
    r = dir_open_idx(path);
    idx_read_unlock();
    return r;
}

static int dir_open_idx(const char *path) {
    PlatDirEntry *real = 0, *items;
    PlatDirEntry ent;
    uint32_t *slots, cap = 16;
    int fd = -1, n, nr = 0, rcap = 0, nv = 0, c, i, j, k, filt, gone;
    char rel[PATH_CAP];
    n = g_modfs.live ? node_of(path) : -1;
    if (n >= 0 && (!dir_at(n) || g_modfs.nodes[n].child < 0)) n = -1;
    /* Mods folder only: a folder whose entries may be a mod's installed loose (left out), or such a folder itself
       (listed from the archives alone, or not there). */
    filt = only_listed(path, rel, sizeof(rel));
    if (n < 0 && !filt) return plat_sys_dir_open(path);
    gone = filt && stock_path(rel) == STOCK_NOT;
    if (gone && n < 0) return -1;
    if (!gone) fd = plat_sys_dir_open(path);
    if (fd >= 0) {
        while (plat_sys_dir_read(fd, &ent) > 0) {
            if (filt && entry_left_out(rel, ent.name)) continue;
            if (nr == rcap) {
                rcap = rcap ? rcap * 2 : 64;
                real = xrealloc(real, (size_t)rcap * sizeof(PlatDirEntry));
            }
            real[nr++] = ent;
        }
    } else {
        /* A folder only the archives have: a handle of the machine's for its number (the Mods folder's listing,
           never read). */
        if (n < 0) return -1;
        fd = plat_sys_dir_open(g_modfs.mods);
        if (fd < 0) fd = plat_sys_dir_open(g_modfs.root);
        if (fd < 0) return -1;
    }
    if (n >= 0)
        for (c = g_modfs.nodes[n].child; c >= 0; c = g_modfs.nodes[c].next) nv++;
    while (cap < (uint32_t)nr * 2 + 2) cap *= 2;
    slots = xmalloc(cap * sizeof(uint32_t));
    memset(slots, 0, cap * sizeof(uint32_t));
    for (i = 0; i < nr; i++) {
        uint32_t h = hash_ci(real[i].name, 0) & (cap - 1);
        while (slots[h]) h = (h + 1) & (cap - 1);
        slots[h] = (uint32_t)i + 1;
    }
    /* The machine's entries in their order, the archives' new names merged in NTFS's order (the children are kept in
       it): a listing of the files unpacked there, on NTFS. */
    items = xmalloc((size_t)(nr + nv + 1) * sizeof(PlatDirEntry));
    i = 0;
    k = 0;
    c = n >= 0 ? g_modfs.nodes[n].child : -1;
    while (c >= 0 || i < nr) {
        /* (a file or a folder of another series' mod set apart, none read there: not listed, file_at, dir_at) */
        while (c >= 0 && (listed(real, nr, slots, cap, node_name(c)) || !(dir_at(c) || file_at(c))))
            c = g_modfs.nodes[c].next;
        if (c >= 0 && (i >= nr || nt_order(node_name(c), real[i].name) < 0)) {
            PlatDirEntry *e = &items[k++];
            str_copy(e->name, sizeof(e->name), node_name(c));
            node_stat(c, &e->st);
            c = g_modfs.nodes[c].next;
        } else if (i < nr) {
            /* A name both have: the machine's entry, with the archive's size and dates when the series' archive's file
               is the one read. */
            int f = n >= 0 && g_modfs.first_n ? child_of(n, real[i].name) : -1;
            items[k] = real[i++];
            if (f >= 0 && g_modfs.nodes[f].first && !g_modfs.nodes[f].is_dir) node_stat(f, &items[k].st);
            k++;
        }
    }
    free(slots);
    free(real);
    modfs_lock(&g_modfs.lock);
    for (j = 0; j < 64 && j < g_dwin_top && g_dwin[j].fd >= 0; j++) {
    }
    if (j < 64) {
        g_dwin[j].fd = fd;
        g_dwin[j].items = items;
        g_dwin[j].n = k;
        g_dwin[j].at = 0;
        if (j == g_dwin_top) g_dwin_top++;
        g_dwins++;
    }
    modfs_unlock(&g_modfs.lock);
    if (j >= 64) {
        free(items);
        plat_sys_dir_close(fd);
        return -1;
    }
    return fd;
}

int plat_dir_read(int dir, PlatDirEntry *out) {
    DirWin *d = 0;
    if (g_dwins) {
        modfs_lock(&g_modfs.lock);
        d = dwin_of(dir);
        modfs_unlock(&g_modfs.lock);
    }
    if (!d) return plat_sys_dir_read(dir, out);
    if (d->at >= d->n) return 0;
    *out = d->items[d->at++];
    return 1;
}

int plat_dir_close(int dir) {
    if (g_dwins) {
        DirWin *d;
        PlatDirEntry *items = 0;
        modfs_lock(&g_modfs.lock);
        d = dwin_of(dir);
        if (d) {
            items = d->items;
            d->fd = -1;
            d->items = 0;
            g_dwins--;
            while (g_dwin_top > 0 && g_dwin[g_dwin_top - 1].fd < 0) g_dwin_top--;
        }
        modfs_unlock(&g_modfs.lock);
        free(items);
    }
    return plat_sys_dir_close(dir);
}
