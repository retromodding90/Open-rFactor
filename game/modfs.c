/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The mod archives mounted under the game's folder (modfs.h; PORTING "Mod archives (port choice)"). Its family
   (modfs_internal.h) is the layer of plat.h's reading functions (plat_open, plat_read, plat_pread, plat_seek,
   plat_close, plat_stat, plat_dir_open, plat_dir_read, plat_dir_close, in modfs_open.c) over the machine's own
   (plat_sys_*): with nothing mounted each is the machine's call and nothing else. This file holds the index, its
   names, the log's kept lines and the mount.

   The index: one tree of the archives' files and folders under the game's root (a node per name, its children in the
   order NTFS lists names, a hash of (folder, name without case) for the lookups), made once at the mount and only read
   afterwards, by any thread.
   A member opened: a stored one is a window on a handle of its own on the archive (the machine's handle, so that its
   number is one no other file has; the window's start and size kept in a small table under a mutex); a compressed one
   is its file in the cache, unpacked at its first opening under a mutex of its own, then the machine's handle on that
   file. A folder listed: the machine's listing of the folder when there is one, the archives' names it does not hold
   merged into it in NTFS's order; a folder only the archives have takes a handle on the Mods folder's listing, never
   read, for its number.
   Mods folder only (port.h PORT_MODS_FOLDER_ONLY): the machine's files and folders under the catalogue's four folders
   that are not the game's own (stocklist.h) are left out before anything else: a file's opening or stat does not ask
   the machine for them (the archives' file of that path is read, or none), a folder's listing drops them (a folder of
   theirs is listed from the archives alone), the conflicts and the series' archive never count them.
   A folder of Mods (~Mod Folders, modfs.h): an archive whose list is the folder's walk (modarc.h ARC_DIR), mounted
   with the archives in their order by the same rules; its members are its files, opened, stat'ed and read where they
   are (the machine's own handle, no window, no cache), so that a file changed since the mount is read as it is now;
   only the names (a file added or removed) wait for the next mount. Nothing is ever written there. */
#include "modfs.h"
#include "modfs_internal.h"

#include "common.h"
#include "modarc.h"
#include "plat.h"
#include "stocklist.h"

#include <stdarg.h>

/* ---- the index ---- */

ModfsIndex g_modfs = {.sel = -1, .folders = 1, .apart = 2, .rfm_node = -1};

/* ---- the index's lock ----
   The index is made at the start and again when a download added an archive (modfs_remount, netdl.h): its readers on
   any thread hold this lock shared while they use it (a lookup, a member's opening, a folder's merge: idx_read_lock),
   together, so that the main thread never waits for a load's or a read-ahead's reading; the mount, the remount, the
   selection of a series and the session's archives hold it whole while they change it. Made at the first mount with
   ~Mod Archives on. */
static ThreadMutex g_idx;
int g_idx_on, g_mutexes;

/* (each of the file system's locks held at the frames' priority by a background thread, plat.h thread_hold_begin: a
   frame that waits for one never waits for a thread the system set aside) */
void idx_lock(void) {
    if (!g_idx_on) return;
    thread_hold_begin();
    thread_mutex_lock(&g_idx);
}

void idx_unlock(void) {
    if (!g_idx_on) return;
    thread_mutex_unlock(&g_idx);
    thread_hold_end();
}

void idx_read_lock(void) {
    if (!g_idx_on) return;
    thread_hold_begin();
    thread_mutex_lock_shared(&g_idx);
}

void idx_read_unlock(void) {
    if (!g_idx_on) return;
    thread_mutex_unlock_shared(&g_idx);
    thread_hold_end();
}

void modfs_lock(ThreadMutex *m) {
    thread_hold_begin();
    thread_mutex_lock(m);
}

void modfs_unlock(ThreadMutex *m) {
    thread_mutex_unlock(m);
    thread_hold_end();
}

/* ---- Mods folder only (modfs.h) ----
   Set once at the start (modfs_only_mods), before any other thread reads a file, then only read. */
static struct {
    int on;
    char root[PATH_CAP];
} g_only;

/* The part of a path after a root, 0 when it is not under it (without case, either slash). */
static const char *path_under(const char *root, const char *path) {
    const char *r = root, *p = path;
    if (!path || !root[0]) return 0;
    for (; *r; r++, p++) {
        unsigned a = (unsigned char)*r, b = (unsigned char)*p;
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (name_fs_upper(a) != name_fs_upper(b)) return 0;
    }
    if (*p && *p != '/' && *p != '\\') return 0;
    return p;
}

int modfs_loose_ignored(const char *path) {
    const char *rel;
    if (!g_only.on) return 0;
    rel = path_under(g_only.root, path);
    return rel && stock_path(rel) == STOCK_NOT;
}

/* The machine's own file or folder at path, as the port sees it: none when Mods folder only leaves it out. */
int loose_open(const char *path, int flags) {
    return modfs_loose_ignored(path) ? -1 : plat_sys_open(path, flags);
}

int loose_stat(const char *path, PlatStat *out) {
    return modfs_loose_ignored(path) ? -1 : plat_sys_stat(path, out);
}

/* The folder at path is one whose entries Mods folder only may leave out: 1 and its path under the root in rel. */
int only_listed(const char *path, char *rel, size_t cap) {
    const char *r;
    if (!g_only.on || !(r = path_under(g_only.root, path)) || !stock_listed(r)) return 0;
    str_copy(rel, cap, r);
    return 1;
}

/* An entry of the folder rel (only_listed) left out. */
int entry_left_out(const char *rel, const char *name) {
    char p[PATH_CAP];
    snprintf(p, sizeof(p), "%s/%s", rel, name);
    return stock_path(p) == STOCK_NOT;
}

/* ---- names ---- */

unsigned hash_ci(const char *s, int32_t parent) {
    unsigned h = 2166136261u ^ ((unsigned)(parent + 1) * 0x9E3779B1u);
    while (*s) {
        h ^= name_fs_upper((unsigned char)*s++);
        h *= 16777619u;
    }
    return h;
}

/* A page 1252 byte as NTFS orders names: its Unicode character in capitals (the volume's upcase table). */
static unsigned nt_key(unsigned char c) {
    static const uint16_t k_1252[32] = {0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                        0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};
    unsigned u = c >= 0x80 && c < 0xA0 ? k_1252[c - 0x80] : c;
    if (u >= 'a' && u <= 'z') return u - 32;
    if (u >= 0xE0 && u <= 0xFE && u != 0xF7) return u - 32;
    if (u == 0xFF) return 0x178;
    if (u == 0xB5) return 0x39C;
    if (u == 0x161 || u == 0x153 || u == 0x17E) return u - 1;
    return u;
}

int nt_order(const char *a, const char *b) {
    const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
    for (;; p++, q++) {
        unsigned x = nt_key(*p), y = nt_key(*q);
        if (x != y) return x < y ? -1 : 1;
        if (!*p) break;
    }
    return strcmp(a, b);
}

const char *node_name(int n) {
    return g_modfs.pool + g_modfs.nodes[n].name;
}

static void slots_grow(void) {
    uint32_t cap = g_modfs.slot_cap ? g_modfs.slot_cap * 2 : 4096, i;
    uint32_t *s = xmalloc((size_t)cap * sizeof(uint32_t));
    memset(s, 0, (size_t)cap * sizeof(uint32_t));
    for (i = 1; i < (uint32_t)g_modfs.node_n; i++) {
        uint32_t h = hash_ci(node_name((int)i), g_modfs.nodes[i].parent) & (cap - 1);
        while (s[h]) h = (h + 1) & (cap - 1);
        s[h] = i + 1;
    }
    free(g_modfs.slots);
    g_modfs.slots = s;
    g_modfs.slot_cap = cap;
}

/* The child of a folder by its name (name_fs_cmp), -1 when none. */
int child_of(int parent, const char *name) {
    uint32_t h;
    if (!g_modfs.slot_cap) return -1;
    h = hash_ci(name, parent) & (g_modfs.slot_cap - 1);
    while (g_modfs.slots[h]) {
        int n = (int)g_modfs.slots[h] - 1;
        if (g_modfs.nodes[n].parent == parent && name_fs_cmp(node_name(n), name) == 0) return n;
        h = (h + 1) & (g_modfs.slot_cap - 1);
    }
    return -1;
}

int node_add(int parent, const char *name, int is_dir, int arc) {
    size_t len = strlen(name) + 1;
    Node *n;
    uint32_t h;
    if (g_modfs.node_n >= g_modfs.node_cap) {
        g_modfs.node_cap = g_modfs.node_cap ? g_modfs.node_cap * 2 : 1024;
        g_modfs.nodes = xrealloc(g_modfs.nodes, (size_t)g_modfs.node_cap * sizeof(Node));
    }
    if (g_modfs.pool_n + len > g_modfs.pool_cap) {
        while (g_modfs.pool_n + len > g_modfs.pool_cap) g_modfs.pool_cap = g_modfs.pool_cap ? g_modfs.pool_cap * 2 : 16384;
        g_modfs.pool = xrealloc(g_modfs.pool, g_modfs.pool_cap);
    }
    memcpy(g_modfs.pool + g_modfs.pool_n, name, len);
    n = &g_modfs.nodes[g_modfs.node_n];
    memset(n, 0, sizeof(*n));
    n->name = (uint32_t)g_modfs.pool_n;
    g_modfs.pool_n += len;
    n->parent = parent;
    n->child = -1;
    n->next = -1;
    n->arc = arc;
    n->entry = -1;
    n->base_arc = arc;
    n->base_entry = -1;
    n->over_arc = n->over_entry = -1;
    n->is_dir = (uint8_t)is_dir;
    if (parent >= 0) {
        n->next = g_modfs.nodes[parent].child;
        g_modfs.nodes[parent].child = g_modfs.node_n;
    }
    g_modfs.node_n++;
    if ((uint32_t)g_modfs.node_n * 2 >= g_modfs.slot_cap) slots_grow();
    else {
        h = hash_ci(name, parent) & (g_modfs.slot_cap - 1);
        while (g_modfs.slots[h]) h = (h + 1) & (g_modfs.slot_cap - 1);
        g_modfs.slots[h] = (uint32_t)g_modfs.node_n;
    }
    return g_modfs.node_n - 1;
}

/* The part of a path after the game's root, 0 when it is not under it (without case, either slash). */
static const char *under_root(const char *path) {
    const char *r = g_modfs.root, *p = path;
    if (!path) return 0;
    for (; *r; r++, p++) {
        unsigned a = (unsigned char)*r, b = (unsigned char)*p;
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (name_fs_upper(a) != name_fs_upper(b)) return 0;
    }
    if (*p && *p != '/' && *p != '\\') return 0;
    return p;
}

/* The node a path names (0 the game's root), -1 when the archives have none. */
int node_of(const char *path) {
    const char *p = under_root(path);
    int cur = 0;
    char seg[PATH_CAP_SEG];
    if (!p) return -1;
    while (*p) {
        size_t n = 0;
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        while (p[n] && p[n] != '/' && p[n] != '\\') n++;
        if (n >= sizeof(seg)) return -1;
        memcpy(seg, p, n);
        seg[n] = 0;
        p += n;
        if (strcmp(seg, ".") == 0) continue;
        if (strcmp(seg, "..") == 0) {
            if (cur == 0) return -1;
            cur = g_modfs.nodes[cur].parent;
            continue;
        }
        if (!g_modfs.nodes[cur].is_dir) return -1;
        cur = child_of(cur, seg);
        if (cur < 0) return -1;
    }
    return cur;
}

/* An archive's file is read at node n for the series in use: a file node whose member the rule gives (none for a
   file of another series' mod set apart, ~Mod Series Apart, that no other archive gives: resolve). */
int file_at(int n) {
    return n > 0 && !g_modfs.nodes[n].is_dir && g_modfs.nodes[n].arc >= 0;
}

/* The archives have a folder at node n for the series in use: a folder node not left out with its mod (Node.unseen:
   another series' mod's own folder, ~Mod Series Apart 2). */
int dir_at(int n) {
    return n >= 0 && g_modfs.nodes[n].is_dir && !g_modfs.nodes[n].unseen;
}

/* A node's path under the game's root ("GameData/Vehicles/x"). */
void node_rel(int n, char *out, size_t cap) {
    int chain[64], k = 0;
    size_t at = 0;
    out[0] = 0;
    while (n > 0 && k < 64) {
        chain[k++] = n;
        n = g_modfs.nodes[n].parent;
    }
    while (k-- > 0 && at < cap) at += (size_t)snprintf(out + at, cap - at, "%s%s", at ? "/" : "", node_name(chain[k]));
}

/* ---- the log's kept lines ---- */

void note(const char *fmt, ...) {
    char line[700];
    size_t n;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    n = strlen(line) + 1;
    modfs_lock(&g_modfs.lock);
    if (g_modfs.notes_n + n <= 256 * 1024) {
        if (g_modfs.notes_n + n > g_modfs.notes_cap) {
            size_t cap = g_modfs.notes_cap ? g_modfs.notes_cap * 2 : 4096;
            char *p;
            while (cap < g_modfs.notes_n + n) cap *= 2;
            p = realloc(g_modfs.notes, cap);
            if (p) {
                g_modfs.notes = p;
                g_modfs.notes_cap = cap;
            }
        }
        if (g_modfs.notes_n + n <= g_modfs.notes_cap) {
            memcpy(g_modfs.notes + g_modfs.notes_n, line, n);
            g_modfs.notes_n += n;
        }
    }
    modfs_unlock(&g_modfs.lock);
}

void modfs_flush(ModfsLog log) {
    char *text;
    size_t n, at;
    if (!g_modfs.live || !log) return;
    modfs_lock(&g_modfs.unpack);
    if (g_modfs.pend_files) {
        unsigned files = g_modfs.pend_files;
        uint64_t bytes = g_modfs.pend_bytes, us = g_modfs.pend_us;
        g_modfs.pend_files = 0;
        g_modfs.pend_bytes = g_modfs.pend_us = 0;
        note("mods: %u compressed members unpacked into the cache since the last line (%.1f MiB, %.1f ms; those of 1 MiB and more "
             "above); in this run %u files, %.1f MiB, %.1f ms",
             files, (double)bytes / 1048576.0, (double)us / 1000.0, g_modfs.unpack_files, (double)g_modfs.unpack_bytes / 1048576.0,
             (double)g_modfs.unpack_us / 1000.0);
    }
    modfs_unlock(&g_modfs.unpack);
    modfs_lock(&g_modfs.lock);
    text = g_modfs.notes;
    n = g_modfs.notes_n;
    g_modfs.notes = 0;
    g_modfs.notes_n = g_modfs.notes_cap = 0;
    modfs_unlock(&g_modfs.lock);
    for (at = 0; at < n; at += strlen(text + at) + 1) log(text + at);
    free(text);
}

int modfs_count(void) {
    return g_modfs.live ? g_modfs.arc_n : 0;
}

/* ---- the mount ---- */

/* The archives' order (alphabetical, without case: the last one is read where two hold the same file). A folder takes
   the place of the zip it is packed into (the launcher's Repack: <name>.zip), before an archive of that very name
   (left for it): a folder's conflicts are the ones its zip will have. */
int found_order(const void *a, const void *b) {
    const Found *x = a, *y = b;
    int c;
    if (!x->rel[0] != !y->rel[0]) return x->rel[0] ? 1 : -1;
    c = nt_order(x->key, y->key);
    if (c) return c;
    if (x->st.is_dir != y->st.is_dir) return x->st.is_dir ? -1 : 1;
    return nt_order(x->name, y->name);
}

/* 1 when the archive's name without its extension is the folder's (an archive left for a folder of its name). */
static int twin_of(const char *archive, const char *folder) {
    char stem[256], *dot;
    str_copy(stem, sizeof(stem), archive);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    return name_fs_cmp(stem, folder) == 0;
}

static int name_in_list(const char *name, const char *list) {
    const char *p = list;
    char one[256];
    while (p && *p) {
        const char *e = strchr(p, '|');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        while (n && (*p == ' ' || *p == '\t')) {
            p++;
            n--;
        }
        while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
        if (n && n < sizeof(one)) {
            memcpy(one, p, n);
            one[n] = 0;
            if (name_fs_cmp(one, name) == 0) return 1;
        }
        p = e ? e + 1 : p + strlen(p);
    }
    return 0;
}

int ends_with_ci(const char *s, const char *ext) {
    size_t n = strlen(s), e = strlen(ext);
    return n > e && name_fs_cmp(s + n - e, ext) == 0;
}

void modfs_set_menus(int on) {
    g_modfs.menus = on != 0;
}

void modfs_set_apart(int mode) {
    g_modfs.apart = mode < 0 ? 0 : mode > 2 ? 2 : mode;
}

unsigned modfs_generation(void) {
    return g_modfs.gen;
}

const char *modfs_selected(void) {
    return g_modfs.live && g_modfs.sel >= 0 ? g_modfs.arcs[g_modfs.sel].name : "";
}

/* The windows' and the cache's locks, once (a mount, or Mods folder only's listings without an archive). */
static int mutexes_make(void) {
    if (g_mutexes) return 1;
    if (thread_mutex_create(&g_modfs.lock, "modfs") != 0 || thread_mutex_create(&g_modfs.unpack, "modfs unpack") != 0) return 0;
    g_mutexes = 1;
    return 1;
}

/* Mods folder only's walk: the folder abs (rel under the root) of the game's own content, its entries that are not
   (the top-most only: a mod's folder once) logged, its own folders walked. */
static void only_walk(const char *abs, const char *rel, int depth, ModfsLog log, int *items) {
    PlatDirEntry ent;
    char *names = 0;
    unsigned char *dirs = 0;
    size_t used = 0, cap = 0;
    int d = plat_sys_dir_open(abs), n = 0, i;
    const char *p;
    if (d < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        size_t len = strlen(ent.name) + 1;
        if (!strcmp(ent.name, ".") || !strcmp(ent.name, "..")) continue;
        if (used + len > cap) {
            while (used + len > cap) cap = cap ? cap * 2 : 4096;
            names = xrealloc(names, cap);
        }
        memcpy(names + used, ent.name, len);
        used += len;
        dirs = xrealloc(dirs, (size_t)n + 1);
        dirs[n++] = (unsigned char)ent.st.is_dir;
    }
    plat_sys_dir_close(d);
    for (i = 0, p = names; i < n; i++, p += strlen(p) + 1) {
        char crel[PATH_CAP], cabs[PATH_CAP], line[PATH_CAP + 200];
        int k;
        snprintf(crel, sizeof(crel), "%s/%s", rel, p);
        k = stock_path(crel);
        if (k == STOCK_NOT) {
            (*items)++;
            if (*items <= 1000 && log) {
                snprintf(line, sizeof(line), "mods: %s%s: not in Mods: ignored (%s installed loose; Mods folder only)",
                         crel, dirs[i] ? "/" : "", dirs[i] ? "a folder" : "a file");
                log(line);
            }
        } else if (k == STOCK_GAME && dirs[i] && depth < 16) {
            snprintf(cabs, sizeof(cabs), "%s/%s", abs, p);
            only_walk(cabs, crel, depth + 1, log, items);
        }
    }
    free(names);
    free(dirs);
}

int modfs_only_mods(const char *root, int on, ModfsLog log) {
    char line[PATH_CAP + 400];
    uint64_t t0 = thread_now_us();
    int items = 0, t, dirs = 0, files = 0;
    const char *tree;
    g_only.on = 0;
    if (!root || !root[0]) return 0;
    if (!on) {
        if (log) log("mods: Mods folder only 0: every loose file of the game's folder is read, as the game");
        return 0;
    }
    /* The index's lock (plat_open and the others take this layer's path from now on) and the windows' (the listings
       of the catalogue's folders are this layer's). */
    if (!g_idx_on && thread_mutex_create(&g_idx, "modfs index") == 0) g_idx_on = 1;
    if (!g_idx_on || !mutexes_make()) {
        if (log) log("mods: Mods folder only: the file layer's locks cannot be made: every loose file is read");
        return 0;
    }
    str_copy(g_only.root, sizeof(g_only.root), root);
    g_only.on = 1;
    for (t = 0; (tree = stock_tree(t)) != 0; t++) {
        char abs[PATH_CAP];
        snprintf(abs, sizeof(abs), "%s/%s", root, tree);
        only_walk(abs, tree, 0, log, &items);
    }
    stock_counts(&dirs, &files);
    if (items > 1000 && log) {
        snprintf(line, sizeof(line), "mods: %d more items installed loose not in Mods: ignored", items - 1000);
        log(line);
    }
    if (log) {
        snprintf(line, sizeof(line),
                 "mods: Mods folder only: %d item%s installed loose ignored; under rFm, GameData/Vehicles, "
                 "GameData/Locations and GameData/Talent only the game's own content (a clean rFactor 1.255's "
                 "%d folders and %d files) and the mods of Mods are read (Open-rFactor.exe's Mods page lists the "
                 "loose mods and how to put them into Mods); %.1f ms",
                 items, items == 1 ? "" : "s", dirs, files, (double)(thread_now_us() - t0) / 1000.0);
        log(line);
    }
    return items;
}

static int mount_idx(const char *root, int mode, const char *disabled, ModfsLog log);

int modfs_mount(const char *root, int mode, const char *disabled, ModfsLog log) {
    int r;
    if (g_modfs.live || !root || !root[0] || mode <= 0) return 0;
    /* The index's lock, before any other thread reads a file (the remount after a download needs it, modfs_remount). */
    if (!g_idx_on && thread_mutex_create(&g_idx, "modfs index") == 0) g_idx_on = 1;
    g_modfs.mode = mode;
    idx_lock();
    r = mount_idx(root, mode, disabled, log);
    idx_unlock();
    return r;
}

int modfs_remount(const char *root, const char *disabled, const char *rfm_path, ModfsLog log) {
    char line[200];
    const char *why;
    int r, i;
    uint64_t t0 = thread_now_us();
    if (!g_idx_on || g_modfs.mode <= 0) return -1;
    idx_lock();
    if (g_modfs.live) {
        /* The index and the archives' lists let go of (the windows opened keep their machine's handles; a member's
           cache stays where its archive's stamp keeps it). */
        for (i = 0; i < g_modfs.arc_n; i++) {
            arc_list_free(&g_modfs.arcs[i].list);
            free(g_modfs.arcs[i].node);
            free(g_modfs.arcs[i].ready);
        }
        free(g_modfs.arcs);
        free(g_modfs.nodes);
        free(g_modfs.pool);
        free(g_modfs.slots);
        g_modfs.arcs = 0;
        g_modfs.arc_n = 0;
        g_modfs.nodes = 0;
        g_modfs.node_n = g_modfs.node_cap = 0;
        g_modfs.pool = 0;
        g_modfs.pool_n = g_modfs.pool_cap = 0;
        g_modfs.slots = 0;
        g_modfs.slot_cap = 0;
        free(g_modfs.holders);
        g_modfs.holders = 0;
        g_modfs.holder_n = 0;
        g_modfs.sel = -1;
        g_modfs.first_n = 0;
        g_modfs.live = 0;
    }
    why = g_modfs.folders_was != g_modfs.folders ? (g_modfs.folders > 0 ? "the folders of Mods brought back, offline" : "the folders of Mods left out: online")
                                     : "a download added one, or the session's archives changed";
    r = mount_idx(root, g_modfs.mode, disabled, log);
    g_modfs.gen++;
    if (rfm_path && rfm_path[0]) select_idx(rfm_path, log, 0);
    for (i = 0; i < g_modfs.arc_n; i++)
        if (g_modfs.arcs[i].view >= 0) {
            /* protocol 22: the player's archive read as the server's of that name */
            char vl[700];
            snprintf(vl, sizeof(vl),
                     "mods: %s read as the server's archive of that name for the session: %d of its files mounted, %d under "
                     "GameData and rFm hidden (the server's has them otherwise or not at all), %d part(s) of the server's read above it",
                     g_modfs.arcs[i].name, g_modfs.arcs[i].files, g_modfs.arcs[i].hidden, g_modfs.views[g_modfs.arcs[i].view].parts_n);
            log(vl);
        }
    idx_unlock();
    snprintf(line, sizeof(line), "mods: the archives mounted again (%s): %d archive%s, %.1f ms", why, r, r == 1 ? "" : "s",
             (double)(thread_now_us() - t0) / 1000.0);
    log(line);
    return r;
}

/* What the mount finds in the Mods folder and counts for its log (mount_idx's steps). */
typedef struct Mount {
    Found *found;           /* the archives and folders of Mods, then the session's copies */
    int nf, fcap;
    Found *rf;              /* the entries of Open-rFactor's own shelves (place: the shelf) */
    int nr, rcap;
    Arc *pre;               /* the folders' lists, by their place in found */
    /* not mounted: a RAR, turned off, a 7z, unreadable or without game content, left for a folder, a name an earlier
       place of Mods has (modplace.h) */
    int rar, off, skipped7, bad, twin, dup;
    uint64_t cache_bytes;   /* the cache kept from the runs before */
    unsigned cache_files;
} Mount;

/* The path of an archive or folder found: Mods/<its name>, Mods/<its category>/<its name>, or a session's copy. */
static void found_path(const Found *f, char *out, size_t cap) {
    if (f->rel[0]) snprintf(out, cap, "%s/%s", g_modfs.mods, f->rel);
    else if (f->place) snprintf(out, cap, "%s/%s/%s", g_modfs.mods, mod_place(f->place), f->name);
    else snprintf(out, cap, "%s/%s", g_modfs.mods, f->name);
}

/* The archive or folder of that name an earlier place of Mods gave (modplace.h: a name is one mod), -1 none. */
static int found_named(const Mount *m, const char *name) {
    int k;
    for (k = 0; k < m->nf; k++)
        if (!m->found[k].rel[0] && name_fs_cmp(m->found[k].name, name) == 0) return k;
    return -1;
}

/* A folder of a place of Mods: 1 when it may be read as a mod (a mod being edited, offline: ~Mod Folders); the port's
   own folders and the categories are none (the log says why). */
static int folder_found(int place, const char *name, ModfsLog log) {
    char line[900];
    const char *own = own_folder(name);
    if (own) {
        snprintf(line, sizeof(line), "mods: %s%s/: not a mod: %s", place_shown(place), name, own);
        log(line);
        return 0;
    }
    g_modfs.folder_n++;
    if (g_modfs.folders <= 0) {
        snprintf(line, sizeof(line), "mods: %s%s/: a folder, not read: %s", place_shown(place), name,
                 g_modfs.folders == 0 ? "the multiplayer reads the archives of Mods only (a folder is a mod offline)"
                                      : "~Mod Folders 0");
        log(line);
        return 0;
    }
    return 1;
}

/* The archives and folders of one place of Mods, its top or a category (modplace.h); a name an earlier place has is
   not read, that place's is. */
static void place_found(Mount *m, int place, ModfsLog log) {
    PlatDirEntry ent;
    char line[900], dir[PATH_CAP];
    int d;
    if (place) snprintf(dir, sizeof(dir), "%s/%s", g_modfs.mods, mod_place(place));
    else str_copy(dir, sizeof(dir), g_modfs.mods);
    d = plat_sys_dir_open(dir);
    if (d < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        int kind = ARC_DIR, k;
        if (ent.st.is_dir && (!strcmp(ent.name, ".") || !strcmp(ent.name, ".."))) continue;
        if (!ent.st.is_dir && (kind = arc_kind_of_name(ent.name)) == ARC_NONE) continue;
        if (!ent.st.is_dir || !own_folder(ent.name)) {
            if ((k = found_named(m, ent.name)) >= 0) {
                snprintf(line, sizeof(line),
                         "mods: %s%s%s: not read: %s%s of the same name is (a name is one mod, wherever it is in Mods: "
                         "the top first, then Series, then Locations)",
                         place_shown(place), ent.name, ent.st.is_dir ? "/" : "", place_shown(m->found[k].place),
                         m->found[k].name);
                log(line);
                m->dup++;
                continue;
            }
        }
        if (ent.st.is_dir && !folder_found(place, ent.name, log)) continue;
        if (m->nf == m->fcap) {
            m->fcap = m->fcap ? m->fcap * 2 : 16;
            m->found = xrealloc(m->found, (size_t)m->fcap * sizeof(Found));
        }
        str_copy(m->found[m->nf].name, sizeof(m->found[m->nf].name), ent.name);
        snprintf(m->found[m->nf].key, sizeof(m->found[m->nf].key), "%s%s", ent.name, kind == ARC_DIR ? ".zip" : "");
        m->found[m->nf].st = ent.st;
        m->found[m->nf].rel[0] = 0;
        m->found[m->nf].place = place;
        m->nf++;
    }
    plat_sys_dir_close(d);
}

/* The archives and folders of the Mods folder: its top, then its categories (modplace.h), read alike (a folder only
   with ~Mod Folders on; the port's own folders never). */
static void mods_found(Mount *m, ModfsLog log) {
    int p;
    for (p = 0; p < MOD_PLACES; p++) place_found(m, p, log);
}

/* The session's copies of a server's archives (modfs_session: Mods/Servers/<its fingerprint>/<its name>, its name
   kept), mounted after every other archive while the session lasts, never offline. */
static void session_found(Mount *m) {
    int i;
    for (i = 0; i < g_modfs.sess_n; i++) {
        char sp[PATH_CAP];
        PlatStat st;
        const char *base = strrchr(g_modfs.sess[i], '/');
        /* (the player's own archive, at the top of Mods or in a category, is found there with the others) */
        if (!base || !modfs_session_copy(g_modfs.sess[i])) continue;
        snprintf(sp, sizeof(sp), "%s/%s", g_modfs.mods, g_modfs.sess[i]);
        if (plat_sys_stat(sp, &st) != 0 || st.is_dir || arc_kind_of_name(base + 1) == ARC_NONE) continue;
        if (m->nf == m->fcap) {
            m->fcap = m->fcap ? m->fcap * 2 : 16;
            m->found = xrealloc(m->found, (size_t)m->fcap * sizeof(Found));
        }
        str_copy(m->found[m->nf].name, sizeof(m->found[m->nf].name), base + 1);
        str_copy(m->found[m->nf].key, sizeof(m->found[m->nf].key), g_modfs.sess[i]);
        m->found[m->nf].st = st;
        str_copy(m->found[m->nf].rel, sizeof(m->found[m->nf].rel), g_modfs.sess[i]);
        m->found[m->nf].place = 0;
        m->nf++;
    }
}

/* A pack of a shelf found (name "": the shelf's folder itself, a pit crew's kind folder holding a crew.ini). */
static void shelf_found(Mount *m, int shelf, const char *name, const PlatStat *st) {
    if (m->nr == m->rcap) {
        m->rcap = m->rcap ? m->rcap * 2 : 8;
        m->rf = xrealloc(m->rf, (size_t)m->rcap * sizeof(Found));
    }
    memset(&m->rf[m->nr], 0, sizeof(m->rf[0]));
    str_copy(m->rf[m->nr].name, sizeof(m->rf[m->nr].name), name);
    str_copy(m->rf[m->nr].key, sizeof(m->rf[m->nr].key), name);
    m->rf[m->nr].st = *st;
    m->rf[m->nr].place = shelf;
    m->nr++;
}

/* Open-rFactor's own shelves (Mods/Showrooms, Mods/PitCrew/<kind>: modfs_rooms.c): their folders and archives, each
   read as a pack of its shelf only (rooms_mount); a pit crew's kind folder holding a crew.ini itself, its own pack. */
static void shelves_found(Mount *m) {
    PlatDirEntry ent;
    char sdir[PATH_CAP];
    int d, shelf, own;
    g_room_n = 0;
    g_widgets_print = widgets_print();
    for (shelf = 0; shelf < MODFS_SHELVES; shelf++) {
        snprintf(sdir, sizeof(sdir), "%s/%s", g_modfs.mods, shelf_dir(shelf));
        d = plat_sys_dir_open(sdir);
        if (d < 0) continue;
        own = 0;
        while (plat_sys_dir_read(d, &ent) > 0) {
            if (shelf >= MODFS_SHELF_CREW && shelf < MODFS_SHELF_CREW + MODFS_CREW_KINDS && !ent.st.is_dir &&
                shelf_key_file(shelf, ent.name))
                own = 1;
            if (ent.st.is_dir ? ent.name[0] == '.' : arc_kind_of_name(ent.name) == ARC_NONE) continue;
            shelf_found(m, shelf, ent.name, &ent.st);
        }
        plat_sys_dir_close(d);
        if (own) {
            PlatStat st;
            memset(&st, 0, sizeof(st));
            st.is_dir = 1;
            shelf_found(m, shelf, "", &st);
        }
    }
}

/* The folders of Mods walked first (their lists made, their content found), so that an archive of a folder's name
   (left for it) is known before its place in the order (a MyMod.7z comes before the folder MyMod, read as
   MyMod.zip). */
static void folder_walk(Mount *m, int i, const char *disabled, ModfsLog log) {
    char line[900];
    Arc *a;
    char err[200] = "";
    if (!m->found[i].st.is_dir) return;
    if (disabled && name_in_list(m->found[i].name, disabled)) {
        snprintf(line, sizeof(line), "mods: %s%s/: turned off (DisabledMods), not mounted", place_shown(m->found[i].place),
                 m->found[i].name);
        log(line);
        m->off++;
        m->found[i].st.size = 0;
        return;
    }
    if (!m->pre) {
        m->pre = xmalloc((size_t)m->nf * sizeof(Arc));
        memset(m->pre, 0, (size_t)m->nf * sizeof(Arc));
    }
    a = &m->pre[i];
    found_path(&m->found[i], a->path, sizeof(a->path));
    str_copy(a->name, sizeof(a->name), m->found[i].name);
    a->place = m->found[i].place;
    a->mtime = m->found[i].st.mtime;
    a->kind = ARC_DIR;
    m->found[i].st.size = 0;
    /* a folder: its walk is its list; its files are read where they are (member_open), never cached */
    if (!folder_list(a, err, sizeof(err))) {
        snprintf(line, sizeof(line), "mods: %s%s/: not mounted: %s", place_shown(a->place), a->name,
                 err[0] ? err : "an empty folder (no file in it)");
        log(line);
        arc_list_free(&a->list);
        m->bad++;
        return;
    }
    a->mount_n = arc_mounts(&a->list, a->name, a->mounts, ARC_MOUNTS_MAX);
    if (!a->mount_n) {
        snprintf(line, sizeof(line),
                 "mods: %s%s/: not mounted: no game content found (no GameData, rFm or UIData folder, no Vehicles or "
                 "Locations folder, no VEH or GDB file)",
                 place_shown(a->place), a->name);
        log(line);
        arc_list_free(&a->list);
        m->bad++;
        return;
    }
    m->found[i].st.size = 1;   /* (a folder mounted: its place in the order below) */
}

/* The archive or folder found[i] mounted: its list read, its content found, its entries put in the index; else the
   reason it is not, in the log and in the counts. */
static void found_mount(Mount *m, int i, int mode, const char *disabled, ModfsLog log) {
    char line[900];
    Arc *a = &g_modfs.arcs[g_modfs.arc_n];
    char path[PATH_CAP], err[200] = "", stem[256], *dot;
    SysIo s;
    ArcIo io;
    uint8_t head[8];
    int kind = m->found[i].st.is_dir ? ARC_DIR : arc_kind_of_name(m->found[i].name), k, f;
    if (kind == ARC_DIR) {
        if (!m->found[i].st.size) return;
        *a = m->pre[i];
        a->node = xmalloc((size_t)(a->list.n ? a->list.n : 1) * sizeof(int32_t));
        a->ready = xmalloc((size_t)(a->list.n ? a->list.n : 1));
        for (k = 0; k < a->list.n; k++) a->node[k] = -1;
        memset(a->ready, 0, (size_t)(a->list.n ? a->list.n : 1));
        g_modfs.arc_n++;
        g_modfs.folder_mounted++;
        mount_entries(g_modfs.arc_n - 1);
        return;
    }
    found_path(&m->found[i], path, sizeof(path));
    if (!m->found[i].rel[0] && disabled && name_in_list(m->found[i].name, disabled)) {
        snprintf(line, sizeof(line), "mods: %s%s: turned off (DisabledMods), not mounted", place_shown(m->found[i].place),
                 m->found[i].name);
        log(line);
        m->off++;
        return;
    }
    /* An archive of the name of a folder mounted (its name without its extension): the folder is read, being
       edited; the multiplayer reads the archive. */
    for (f = m->found[i].rel[0] ? m->nf : 0; f < m->nf && !(m->found[f].st.is_dir && m->found[f].st.size && twin_of(m->found[i].name, m->found[f].name)); f++) {
    }
    if (f < m->nf) {
        snprintf(line, sizeof(line),
                 "mods: %s%s: not mounted: the folder %s%s/ of the same name is read in its place (a mod being edited, "
                 "offline; the multiplayer reads this archive)",
                 place_shown(m->found[i].place), m->found[i].name, place_shown(m->found[f].place), m->found[f].name);
        log(line);
        m->twin++;
        return;
    }
    memset(a, 0, sizeof(*a));
    str_copy(a->path, sizeof(a->path), path);
    str_copy(a->name, sizeof(a->name), m->found[i].name);
    str_copy(a->rel, sizeof(a->rel), m->found[i].rel);
    a->place = m->found[i].place;
    a->size = m->found[i].st.size;
    a->mtime = m->found[i].st.mtime;
    if (!io_open(a, &s, &io)) {
        snprintf(line, sizeof(line), "mods: %s%s: cannot be opened, not mounted", place_shown(a->place), a->name);
        log(line);
        m->bad++;
        return;
    }
    if (io.size >= 8 && sys_pread(&s, head, 8, 0) && arc_kind(head, 8) != ARC_NONE) kind = arc_kind(head, 8);
    if (kind == ARC_RAR) {
        plat_sys_close(s.fd);
        snprintf(line, sizeof(line),
                 "mods: %s%s: a RAR archive is not read (the UnRAR licence is not an open-source licence): unpack it and "
                 "pack it again as .zip (Open-rFactor.exe's Mods page packs a folder)",
                 place_shown(a->place), a->name);
        log(line);
        m->rar++;
        return;
    }
    /* a 7z is never mounted (PORTING "Mod archives (port choice)": its blocks are unpacked whole before any of its files
       is read); Open-rFactor.exe converts it to a zip at its start */
    if (kind == ARC_7Z) {
        plat_sys_close(s.fd);
        snprintf(line, sizeof(line),
                 "mods: %s%s: a 7z archive is not read, not mounted: Open-rFactor.exe converts it to a zip at its start "
                 "(or pack it again as .zip)",
                 place_shown(a->place), a->name);
        log(line);
        m->skipped7++;
        return;
    }
    if (!arc_list(&a->list, &io, err, sizeof(err))) {
        plat_sys_close(s.fd);
        arc_list_free(&a->list);
        snprintf(line, sizeof(line), "mods: %s%s: not mounted: %s", place_shown(a->place), a->name, err);
        log(line);
        m->bad++;
        return;
    }
    plat_sys_close(s.fd);
    str_copy(stem, sizeof(stem), a->name);
    dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    a->kind = a->list.kind;
    a->mount_n = arc_mounts(&a->list, stem, a->mounts, ARC_MOUNTS_MAX);
    if (!a->mount_n) {
        snprintf(line, sizeof(line),
                 "mods: %s%s: not mounted: no game content found (no GameData, rFm or UIData folder, no Vehicles or "
                 "Locations folder, no VEH or GDB file)",
                 place_shown(a->place), a->name);
        log(line);
        arc_list_free(&a->list);
        m->bad++;
        return;
    }
    /* (a session's copy keyed by its path: an archive of Mods may have its name) */
    snprintf(a->cache, sizeof(a->cache), "%s/%016llx", g_modfs.cache, (unsigned long long)fnv64_ci(a->rel[0] ? a->rel : a->name));
    a->node = xmalloc((size_t)(a->list.n ? a->list.n : 1) * sizeof(int32_t));
    a->ready = xmalloc((size_t)(a->list.n ? a->list.n : 1));
    for (k = 0; k < a->list.n; k++) a->node[k] = -1;
    memset(a->ready, 0, (size_t)(a->list.n ? a->list.n : 1));
    g_modfs.arc_n++;
    mount_entries(g_modfs.arc_n - 1);
}

/* The index finished: the made-over entries, the folders' names, the children's order, the game's own names, the
   files the series' rule may leave (holders_find), each file's member without a series chosen; an entry made
   over another archive's file that is not the one read at its path is set aside for the log. */
static void index_finish(void) {
    int i;
    for (i = 0; i < g_modfs.arc_n; i++) mount_overs(i);
    /* (a folder's names kept: its files are opened by them) */
    for (i = 0; i < g_modfs.arc_n; i++) {
        if (g_modfs.arcs[i].kind != ARC_DIR) arc_list_drop_names(&g_modfs.arcs[i].list);
    }
    sort_children();
    game_clashes(0, g_modfs.root);
    holders_find();
    resolve(-1, 0);
    for (i = 1; i < g_modfs.node_n; i++) {
        const Node *n = &g_modfs.nodes[i];
        if (!n->is_dir && n->over_arc >= 0 && n->arc != n->over_arc) {
            char rel[PATH_CAP];
            node_rel(i, rel, sizeof(rel));
            aside_note(n->over_arc, n->over_entry, n->base_arc, n->base_entry, rel);
        }
    }
}

/* The cache: each archive's folder kept when its stamp is the archive's, emptied when it changed; the folders of
   archives no longer there removed. */
static void cache_check(Mount *m, ModfsLog log) {
    PlatDirEntry ent;
    char line[900];
    int d, i;
    char text[PATH_CAP + 200], kept[PATH_CAP + 200];
    for (i = 0; i < g_modfs.arc_n; i++) {
        Arc *a = &g_modfs.arcs[i];
        char path[PATH_CAP];
        if (a->kind == ARC_DIR) continue;
        snprintf(path, sizeof(path), "%s/archive.txt", a->cache);
        stamp_text(a, text, sizeof(text));
        if (read_small(path, kept, sizeof(kept))) {
            if (strcmp(text, kept) != 0) {
                uint64_t gone = cache_wipe(a->cache, 0);
                snprintf(line, sizeof(line), "mods: %s: changed since its cache was made: its cache emptied (%.1f MiB)", a->name,
                         (double)gone / 1048576.0);
                log(line);
            } else {
                a->cache_made = 1;
                d = plat_sys_dir_open(a->cache);
                if (d >= 0) {
                    while (plat_sys_dir_read(d, &ent) > 0) {
                        if (!ent.st.is_dir && strcmp(ent.name, "archive.txt") != 0) {
                            m->cache_files++;
                            m->cache_bytes += ent.st.size;
                        }
                    }
                    plat_sys_dir_close(d);
                }
            }
        }
    }
    cache_sweep(log);
}

/* Each archive mounted, in the log: its kind, size and files, where it is mounted, what it brings, what it left out. */
static void archives_log(ModfsLog log) {
    char line[900];
    int i;
    for (i = 0; i < g_modfs.arc_n; i++) {
        Arc *a = &g_modfs.arcs[i];
        char where[600];
        size_t at = 0;
        int m;
        for (m = 0; m < a->mount_n && at < sizeof(where); m++)
            at += (size_t)snprintf(where + at, sizeof(where) - at, "%s\"%s\" as %s%s", m ? ", " : "", a->mounts[m].from[0] ? a->mounts[m].from : "its top",
                                   a->mounts[m].to[0] ? "" : "the game's folder", a->mounts[m].to);
        if (a->pack) {
            /* (rooms_mount said what it is; its files only here) */
            snprintf(line, sizeof(line), "mods: %s/%s: zip, %.1f MiB, %d file%s mounted as %s (%s only, never a mod)",
                     shelf_dir(a->pack - 1), a->name, (double)a->size / 1048576.0, a->files, a->files == 1 ? "" : "s",
                     where, shelf_what(a->pack - 1));
        } else if (a->kind == ARC_DIR) {
            snprintf(line, sizeof(line),
                     "mods: %s%s/: folder, %.1f MiB, %d file%s mounted (read in place, as they are at each opening: a mod "
                     "being edited, offline; walked in %.1f ms), %s; brings %d VEH, %d GDB, %d rFm",
                     place_shown(a->place), a->name, (double)a->size / 1048576.0, a->files, a->files == 1 ? "" : "s",
                     a->walk_ms, where, a->veh, a->gdb, a->rfm);
        } else {
            snprintf(line, sizeof(line),
                     "mods: %s%s: zip, %.1f MiB, %d file%s mounted (stored %d, read in place; compressed %d, unpacked once "
                     "into the cache), %s; brings %d VEH, %d GDB, %d rFm",
                     place_shown(a->place), a->name, (double)a->size / 1048576.0, a->files, a->files == 1 ? "" : "s",
                     a->stored, a->packed, where, a->veh, a->gdb, a->rfm);
        }
        log(line);
        if (a->unread) {
            snprintf(line, sizeof(line), "mods: %s: %d files not read (%s)", a->name, a->unread, a->list.why);
            log(line);
        }
        if (a->list.set_aside) {
            if (a->kind == ARC_DIR)
                snprintf(line, sizeof(line), "mods: %s/: %d entries left out (a folder whose name starts with a dot, such as .git; __MACOSX; a path "
                         "too long)", a->name, a->list.set_aside);
            else
                snprintf(line, sizeof(line), "mods: %s: %d entries set aside by their names (a \"..\" segment, __MACOSX)", a->name, a->list.set_aside);
            log(line);
        }
        if (a->aside) {
            snprintf(line, sizeof(line),
                     "mods: %s: %d file%s made over another archive's file not read without a series chosen: that file is not the one "
                     "read at %s path (the archive changed, was turned off or removed, or its series' archive gives another)",
                     a->name, a->aside, a->aside == 1 ? "" : "s", a->aside == 1 ? "its" : "their");
            log(line);
        }
    }
}

/* The entries set aside (made over a file that is not the one read at their path), in the log; their list emptied. */
static void asides_log(ModfsLog log) {
    char line[900];
    int i;
    for (i = 0; i < g_aside_n; i++) {
        const Aside *s = &g_aside[i];
        char now[300];
        if (s->under < 0)
            snprintf(now, sizeof(now), "no other archive has that file");
        else if (s->under_crc_known)
            snprintf(now, sizeof(now), "%s's is %llu bytes, CRC %08x", g_modfs.arcs[s->under].name, (unsigned long long)s->under_size, (unsigned)s->under_crc);
        else
            snprintf(now, sizeof(now), "%s's is %llu bytes, without a CRC", g_modfs.arcs[s->under].name, (unsigned long long)s->under_size);
        snprintf(line, sizeof(line), "mods: %s: %s not read without a series chosen: made over a file of %llu bytes, CRC %08x; %s", g_modfs.arcs[s->arc].name, s->path,
                 (unsigned long long)s->size, (unsigned)s->crc, now);
        log(line);
    }
    if (g_aside_all > g_aside_n) {
        snprintf(line, sizeof(line), "mods: %d more files made over another archive's file not read without a series chosen", g_aside_all - g_aside_n);
        log(line);
    }
    free(g_aside);
    g_aside = 0;
    g_aside_n = g_aside_cap = g_aside_all = 0;
}

/* The conflicts (a name of the game's folder, a file in two archives), in the log; their list and counts emptied. */
static void clashes_log(ModfsLog log) {
    char line[900];
    int i;
    if (g_clash_game || g_clash_arcs) {
        snprintf(line, sizeof(line),
                 "mods: conflicts: %d names of the archives the game's folder has itself (the game's file is read, the archive's while "
                 "its series is chosen), %d files in two archives (the last in alphabetical order is read, the series' archive's while "
                 "its series is chosen)%s",
                 g_clash_game, g_clash_arcs, g_clash_n >= 200 ? "; the first 200:" : ":");
        log(line);
        for (i = 0; i < g_clash_n; i++) {
            const Clash *c = &g_clash[i];
            /* An archive with an rFm is read first while its series is chosen (modfs_select). */
            const char *when = c->under >= 0 && g_modfs.arcs[c->under].rfm ? " (but while its series is chosen)" : "";
            if (c->over < 0)
                snprintf(line, sizeof(line), "mods: conflict: %s: the game's folder has it, %s's is not read%s", c->path,
                         c->under >= 0 ? g_modfs.arcs[c->under].name : "?", when);
            else
                snprintf(line, sizeof(line), "mods: conflict: %s: %s's is read, %s's is not%s", c->path, g_modfs.arcs[c->over].name,
                         c->under >= 0 ? g_modfs.arcs[c->under].name : "?", when);
            log(line);
        }
    }
    /* the counts too: a remount (modfs_remount) lists its own conflicts, not added to these */
    free(g_clash);
    g_clash = 0;
    g_clash_n = g_clash_cap = g_clash_game = g_clash_arcs = 0;
}

/* The series' rule in the log (holders_find): the series' mods' files in the game's own folders (how many, of how
   many mods), the other paths several archives have, and what ~Mod Series Apart leaves out while a mod's series is
   chosen. */
static void holders_log(ModfsLog log) {
    static const char *const k_apart[3] = {"every archive read by the archives' rule",
                                           "another series' mod's files in the game's own folders not read",
                                           "no file of another series' mod read, its own folders' too"};
    char line[700];
    uint8_t *has = xmalloc((size_t)(g_modfs.arc_n ? g_modfs.arc_n : 1));
    int i, mods = 0, files = 0, shared = 0;
    memset(has, 0, (size_t)(g_modfs.arc_n ? g_modfs.arc_n : 1));
    for (i = 0; i < g_modfs.holder_n; i++) {
        const Holder *h = &g_modfs.holders[i];
        if (!g_modfs.nodes[h->node].in_game) {
            shared += i == 0 || g_modfs.holders[i - 1].node != h->node;
            continue;
        }
        if (g_modfs.arcs[h->arc].rfm <= 0) continue;
        files++;
        mods += !has[h->arc];
        has[h->arc] = 1;
    }
    free(has);
    snprintf(line, sizeof(line),
             "mods: %d files of %d series' mods in the game's own folders (GameData\\Shared, GameData\\Talent, "
             "UIData...), %d other paths that several archives have; while a mod's series is chosen, "
             "~Mod Series Apart %d: %s; found in %.1f ms",
             files, mods, shared, g_modfs.apart, k_apart[g_modfs.apart], (double)g_modfs.holders_us / 1000.0);
    log(line);
}

/* The mount's summary line: what was mounted and left out, the index's size, the cache, the time it took. */
static void mount_summary(const Mount *m, int mode, int rooms, uint64_t t0, ModfsLog log) {
    char line[900 + 2 * PATH_CAP];
    size_t index_bytes;
    int i, in_place[MOD_PLACES] = {0}, showrooms = rooms_on_shelf(MODFS_SHELF_SHOWROOMS);
    int widgets = rooms_on_shelf(MODFS_SHELF_WIDGETS), crews = g_room_n - showrooms - widgets;
    index_bytes = (size_t)g_modfs.node_cap * sizeof(Node) + g_modfs.pool_cap + (size_t)g_modfs.slot_cap * sizeof(uint32_t) + (size_t)(m->nf ? m->nf : 1) * sizeof(Arc);
    for (i = 0; i < g_modfs.arc_n; i++) {
        const Arc *a = &g_modfs.arcs[i];
        index_bytes += (size_t)a->list.n * (sizeof(ArcEntry) + 2);
        if (a->kind == ARC_DIR) index_bytes += a->list.bytes - (size_t)a->list.n * sizeof(ArcEntry);
        if (!a->pack && a->place > 0 && a->place < MOD_PLACES) in_place[a->place]++;
    }
    /* the categories (modplace.h): what they hold, and the names not read because an earlier place has them */
    snprintf(line, sizeof(line),
             "mods: the categories: %d mounted from Mods/%s, %d from Mods/%s (read as those of the top: their names decide "
             "the order); %d not read: a name an earlier place of Mods has",
             in_place[1], mod_place(1), in_place[2], mod_place(2), m->dup);
    log(line);
    snprintf(line, sizeof(line),
             "mods: %s: %d archive%s mounted (%d turned off, %d RAR not read, %d 7z not read, %d not mounted), of them %d folder%s (%d "
             "archive%s left for a folder of the same name; %d folder%s of Mods %s), %d showroom%s in Mods/Showrooms, "
             "%d pit crew%s in Mods/" MODFS_PIT_CREW " and %d HUD widget%s in Mods/" MODFS_WIDGETS " (%d of them "
             "archives mounted as such), %d names in the index, "
             "%.1f KiB; cache %s: %u files, %.1f MiB; %.1f ms",
             g_modfs.mods, g_modfs.arc_n - rooms, g_modfs.arc_n - rooms == 1 ? "" : "s", m->off, m->rar, m->skipped7, m->bad, g_modfs.folder_mounted, g_modfs.folder_mounted == 1 ? "" : "s", m->twin,
             m->twin == 1 ? "" : "s", g_modfs.folder_n, g_modfs.folder_n == 1 ? "" : "s", g_modfs.folders > 0 ? "read as mods, offline" : "not read: the archives only",
             showrooms, showrooms == 1 ? "" : "s", crews, crews == 1 ? "" : "s", widgets, widgets == 1 ? "" : "s",
             rooms,
             g_modfs.node_n - 1, (double)index_bytes / 1024.0, g_modfs.cache, m->cache_files, (double)m->cache_bytes / 1048576.0,
             (double)(thread_now_us() - t0) / 1000.0);
    log(line);
}

/* The mount: the archives and folders of Mods found, the index made from them, the cache checked, all of it said in
   the log. The number of archives mounted (0: none, nothing held). */
static int mount_idx(const char *root, int mode, const char *disabled, ModfsLog log) {
    Mount m;
    char line[900];
    uint64_t t0 = thread_now_us();
    int i, rooms;
    if (g_modfs.live || !root || !root[0] || mode <= 0) return 0;
    str_copy(g_modfs.root, sizeof(g_modfs.root), root);
    snprintf(g_modfs.mods, sizeof(g_modfs.mods), "%s/Mods", root);
    snprintf(g_modfs.cache, sizeof(g_modfs.cache), "%s/mods", plat_cache_dir());
    g_modfs.folder_n = g_modfs.folder_mounted = 0;
    g_modfs.folders_was = g_modfs.folders;
    memset(&m, 0, sizeof(m));
    mods_found(&m, log);
    session_found(&m);
    shelves_found(&m);
    if (!m.nf && !m.nr) {
        /* No archive: nothing mounted, nothing held; the cache of archives gone is removed. */
        uint64_t gone = cache_sweep(log);
        snprintf(line, sizeof(line), "mods: no archive%s in %s (~Mod Archives %d): nothing mounted%s", g_modfs.folders > 0 ? " or folder" : "", g_modfs.mods, mode,
                 gone ? ", the cache of the archives gone removed" : "");
        log(line);
        return 0;
    }
    if (!mutexes_make()) {
        free(m.found);
        free(m.rf);
        return 0;
    }
    /* The archives in alphabetical order (without case): the last one is read where two hold the same file. */
    if (m.nf > 1) qsort(m.found, (size_t)m.nf, sizeof(Found), found_order);
    g_modfs.arcs = xmalloc((size_t)(m.nf + m.nr ? m.nf + m.nr : 1) * sizeof(Arc));
    memset(g_modfs.arcs, 0, (size_t)(m.nf + m.nr ? m.nf + m.nr : 1) * sizeof(Arc));
    for (i = 0; i < m.nf; i++) folder_walk(&m, i, disabled, log);
    slots_grow();
    node_add(-1, "", 1, -1);
    for (i = 0; i < m.nf; i++) found_mount(&m, i, mode, disabled, log);
    /* The shelves' packs after the mods: their own paths, which no mod's file reaches (arc_mounts maps none under
       Mods). */
    rooms = g_modfs.arc_n;
    rooms_mount(m.rf, m.nr, log);
    rooms = g_modfs.arc_n - rooms;
    free(m.rf);
    free(m.found);
    free(m.pre);
    index_finish();
    cache_check(&m, log);
    archives_log(log);
    asides_log(log);
    clashes_log(log);
    holders_log(log);
    mount_summary(&m, mode, rooms, t0, log);
    g_modfs.live = g_modfs.arc_n > 0;
    if (!g_modfs.live) {
        free(g_modfs.nodes);
        free(g_modfs.pool);
        free(g_modfs.slots);
        free(g_modfs.arcs);
        g_modfs.nodes = 0;
        g_modfs.pool = 0;
        g_modfs.slots = 0;
        g_modfs.arcs = 0;
        g_modfs.node_n = g_modfs.node_cap = 0;
        g_modfs.slot_cap = 0;
        g_modfs.pool_n = g_modfs.pool_cap = 0;
    }
    return g_modfs.arc_n;
}
