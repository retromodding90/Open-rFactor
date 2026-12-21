/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The packs of Open-rFactor's own shelves of Mods (modfs.h modfs_showroom, modfs_pit_crew; modfs_internal.h): the
   showrooms of Mods/Showrooms and the pit crews of Mods/PitCrew/<kind>. A folder read in place, an archive mounted with
   its base's files alone under its shelf, Mods/<shelf>/<its name>/, never under the game's folders. */
#include "modfs_internal.h"

#include "hash.h"
#include "nethash.h"

#include <stdlib.h>

/* ---- the shelves (docs/MODS.md, "Showrooms", "Pit crews") ----
   A pack on a shelf is a zip or a folder holding the shelf's key file somewhere (any depth, any case; a 7z is not
   read): the folder of its shallowest key file is the pack's base. A folder is read in place (nothing mounted); an
   archive is mounted with the others, its base's files alone, as <root>/Mods/<shelf>/<its name without its
   extension>/: never under the game's folders, so never a mod. A pit crew's kind folder holding a crew.ini itself is
   its own pack, read in place. Made at each mount, read afterwards. */
static const struct {
    const char *dir, *key, *what;
} k_shelf[MODFS_SHELVES] = {
    {"Showrooms", "Vview.scn", "a showroom"},
    {MODFS_PIT_CREW "/" MODFS_CREW_GT, "crew.ini", "a pit crew"},
    {MODFS_PIT_CREW "/" MODFS_CREW_F1, "crew.ini", "a pit crew"},
    {MODFS_PIT_CREW "/" MODFS_CREW_NASCAR, "crew.ini", "a pit crew"},
    {MODFS_WIDGETS, "widget.ini", "a HUD widget"},
};

const char *shelf_dir(int shelf) {
    return shelf >= 0 && shelf < MODFS_SHELVES ? k_shelf[shelf].dir : "";
}

const char *shelf_what(int shelf) {
    return shelf >= 0 && shelf < MODFS_SHELVES ? k_shelf[shelf].what : "";
}

const char *modfs_crew_kind(int k) {
    return k >= 0 && k < MODFS_CREW_KINDS ? k_shelf[MODFS_SHELF_CREW + k].dir + sizeof(MODFS_PIT_CREW) : "";
}

int shelf_key_file(int shelf, const char *name) {
    return shelf >= 0 && shelf < MODFS_SHELVES && name_fs_cmp(name, k_shelf[shelf].key) == 0;
}

typedef struct Room {
    int shelf;              /* its shelf (MODFS_SHELF_*) */
    int own;                /* a kind folder of Mods/PitCrew holding a crew.ini itself: its own pack */
    char name[256];         /* its file's or folder's name, an archive's without its extension (~Showroom names it) */
    char base[PATH_CAP];    /* the folder of its key file: a folder's on the disk, an archive's as mounted */
    char arc[PATH_CAP];     /* an archive's file on the disk; "" for a folder */
} Room;
static Room *g_room;
int g_room_n, g_room_cap;
uint64_t g_widgets_print;

static void room_add(int shelf, int own, const char *name, const char *base, const char *arc) {
    if (g_room_n == g_room_cap) {
        g_room_cap = g_room_cap ? g_room_cap * 2 : 8;
        g_room = xrealloc(g_room, (size_t)g_room_cap * sizeof(Room));
    }
    g_room[g_room_n].shelf = shelf;
    g_room[g_room_n].own = own;
    str_copy(g_room[g_room_n].name, sizeof(g_room[0].name), name);
    str_copy(g_room[g_room_n].base, sizeof(g_room[0].base), base);
    str_copy(g_room[g_room_n].arc, sizeof(g_room[0].arc), arc);
    g_room_n++;
}

static int room_of(int shelf, const char *name) {
    int i;
    for (i = 0; i < g_room_n; i++) {
        if (g_room[i].shelf == shelf && name_fs_cmp(g_room[i].name, name) == 0) return i;
    }
    return -1;
}

int rooms_on_shelf(int shelf) {
    int i, n = 0;
    for (i = 0; i < g_room_n; i++) n += g_room[i].shelf == shelf;
    return n;
}

/* The folder of the shallowest key file under abs (a folder pack's walk, its own folders' names starting with a dot
   left out as a mod's are), depth first; *best the depth found so far (the caller's: larger than any). */
static void room_walk(int shelf, const char *abs, int depth, char *out, size_t cap, int *best) {
    PlatDirEntry ent;
    char sub[PATH_CAP];
    int d, found = 0;
    if (depth > 16 || depth >= *best || (d = plat_sys_dir_open(abs)) < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        if (!ent.st.is_dir && shelf_key_file(shelf, ent.name)) found = 1;
    }
    plat_sys_dir_close(d);
    if (found) {
        str_copy(out, cap, abs);
        *best = depth;
        return;
    }
    if ((d = plat_sys_dir_open(abs)) < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        if (!ent.st.is_dir || ent.name[0] == '.' || strlen(abs) + 1 + strlen(ent.name) + 1 > sizeof(sub)) continue;
        snprintf(sub, sizeof(sub), "%s/%s", abs, ent.name);
        room_walk(shelf, sub, depth + 1, out, cap, best);
    }
    plat_sys_dir_close(d);
}

/* An archive's shallowest key file: its entry, -1 none. */
static int room_entry(int shelf, const ArcList *l) {
    int i, best = -1, best_depth = 1 << 30;
    for (i = 0; i < l->n; i++) {
        const char *n = l->e[i].name, *b, *c;
        int depth = 0;
        if (l->e[i].is_dir || !n) continue;
        b = strrchr(n, '/');
        b = b ? b + 1 : n;
        if (!shelf_key_file(shelf, b)) continue;
        for (c = n; *c; c++) depth += *c == '/';
        if (depth < best_depth) {
            best = i;
            best_depth = depth;
        }
    }
    return best;
}

/* A folder pack, read in place: the folder of its shallowest key file its base (a kind folder of Mods/PitCrew that
   holds a crew.ini itself: the found name "", its own pack, named by its kind). */
static void room_folder(const Found *f, const char *sdir, const char *stem, ModfsLog log) {
    char line[PATH_CAP * 2 + 200], dir[PATH_CAP], base[PATH_CAP];
    int best = 1 << 30, shelf = f->place;
    if (f->name[0]) snprintf(dir, sizeof(dir), "%s/%s", sdir, f->name);
    else str_copy(dir, sizeof(dir), sdir);
    base[0] = 0;
    room_walk(shelf, dir, 0, base, sizeof(base), &best);
    if (!base[0]) {
        snprintf(line, sizeof(line), "mods: %s/%s/: not %s: no %s in it", k_shelf[shelf].dir, f->name,
                 k_shelf[shelf].what, k_shelf[shelf].key);
    } else {
        room_add(shelf, !f->name[0], stem, base, "");
        snprintf(line, sizeof(line), "mods: %s/%s%s%s %s, read in place: its %s in %s", k_shelf[shelf].dir, f->name,
                 f->name[0] ? "/:" : "", f->name[0] ? "" : ": the folder holds", k_shelf[shelf].what,
                 k_shelf[shelf].key, base);
    }
    log(line);
}

/* An archive pack: its list read, its base (the folder of its shallowest key file) mounted as Mods/<shelf>/<stem>/. */
static void room_archive(const Found *f, const char *sdir, const char *stem, ModfsLog log) {
    char line[PATH_CAP * 2 + 200], err[200] = "", key[300], from[192], seg[256], base[PATH_CAP], *slash;
    Arc *a = &g_modfs.arcs[g_modfs.arc_n];
    SysIo s;
    ArcIo io;
    uint8_t head[8];
    int shelf = f->place, kind = arc_kind_of_name(f->name), k, e;
    const char *sh = k_shelf[shelf].dir;
    memset(a, 0, sizeof(*a));
    snprintf(a->path, sizeof(a->path), "%s/%s", sdir, f->name);
    str_copy(a->name, sizeof(a->name), f->name);
    a->size = f->st.size;
    a->mtime = f->st.mtime;
    a->pack = 1 + shelf;
    if (!io_open(a, &s, &io)) {
        snprintf(line, sizeof(line), "mods: %s/%s: cannot be opened, not read", sh, a->name);
        log(line);
        return;
    }
    if (io.size >= 8 && sys_pread(&s, head, 8, 0) && arc_kind(head, 8) != ARC_NONE) kind = arc_kind(head, 8);
    if (kind == ARC_RAR || kind == ARC_7Z) {
        plat_sys_close(s.fd);
        snprintf(line, sizeof(line), "mods: %s/%s: not read: %s", sh, a->name,
                 kind == ARC_RAR ? "a RAR archive is not read (the UnRAR licence is not an open-source licence)"
                                 : "a 7z archive is not read: pack it again as .zip");
        log(line);
        return;
    }
    if (!arc_list(&a->list, &io, err, sizeof(err))) {
        plat_sys_close(s.fd);
        arc_list_free(&a->list);
        snprintf(line, sizeof(line), "mods: %s/%s: not read: %s", sh, a->name, err);
        log(line);
        return;
    }
    plat_sys_close(s.fd);
    a->kind = a->list.kind;
    e = room_entry(shelf, &a->list);
    if (e < 0) {
        arc_list_free(&a->list);
        snprintf(line, sizeof(line), "mods: %s/%s: not %s: no %s in it", sh, a->name, k_shelf[shelf].what,
                 k_shelf[shelf].key);
        log(line);
        return;
    }
    /* its base, the folder of its key file, as Mods/<shelf>/<stem>/ */
    str_copy(from, sizeof(from), a->list.e[e].name);
    slash = strrchr(from, '/');
    if (slash) slash[1] = 0;
    else from[0] = 0;
    str_copy(a->mounts[0].from, sizeof(a->mounts[0].from), from);
    snprintf(a->mounts[0].to, sizeof(a->mounts[0].to), "Mods/%s/%s/", sh, stem);
    a->mount_n = 1;
    snprintf(key, sizeof(key), "%s/%s", sh, a->name);
    snprintf(a->cache, sizeof(a->cache), "%s/%016llx", g_modfs.cache, (unsigned long long)fnv64_ci(key));
    a->node = xmalloc((size_t)(a->list.n ? a->list.n : 1) * sizeof(int32_t));
    a->ready = xmalloc((size_t)(a->list.n ? a->list.n : 1));
    for (k = 0; k < a->list.n; k++) a->node[k] = -1;
    memset(a->ready, 0, (size_t)(a->list.n ? a->list.n : 1));
    g_modfs.arc_n++;
    mount_entries(g_modfs.arc_n - 1);
    /* the path the readers give: the game's bytes, as the index holds the names (name_from_system) */
    str_copy(seg, sizeof(seg), stem);
    name_from_system(seg, sizeof(seg));
    snprintf(base, sizeof(base), "%s/%s", sdir, seg);
    room_add(shelf, 0, stem, base, a->path);
    snprintf(line, sizeof(line), "mods: %s/%s: %s: its %s in %s, read as %s", sh, a->name, k_shelf[shelf].what,
             k_shelf[shelf].key, from[0] ? from : "its top", base);
    log(line);
}

/* The packs of the shelves (the rooms above; Found.place: their shelf): each shelf's folders first, each read in place,
   then its archives, each mounted as <root>/Mods/<shelf>/<its name without its extension>/ with its base's files alone
   (its key file's folder and what is under it). Of two packs of the same name on a shelf the folder is read, else the
   first archive in alphabetical order. The log gets one line per pack. */
void rooms_mount(Found *rf, int nr, ModfsLog log) {
    char line[PATH_CAP + 400], sdir[PATH_CAP];
    int pass, i;
    if (nr > 1) qsort(rf, (size_t)nr, sizeof(Found), found_order);
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < nr; i++) {
            const char *sh = k_shelf[rf[i].place].dir;
            char stem[256], *dot;
            if ((rf[i].st.is_dir ? 0 : 1) != pass) continue; /* pass 0 the folders, 1 the archives */
            snprintf(sdir, sizeof(sdir), "%s/%s", g_modfs.mods, sh);
            /* (a kind folder's own pack: named by its kind) */
            str_copy(stem, sizeof(stem), rf[i].name[0] ? rf[i].name : strrchr(sh, '/') ? strrchr(sh, '/') + 1 : sh);
            if (pass) {
                dot = strrchr(stem, '.');
                if (dot) *dot = 0;
            }
            if (room_of(rf[i].place, stem) >= 0) {
                snprintf(line, sizeof(line), "mods: %s/%s: not read: another pack of the name %s is (a folder before "
                         "an archive)", sh, rf[i].name, stem);
                log(line);
                continue;
            }
            if (!pass) room_folder(&rf[i], sdir, stem, log);
            else room_archive(&rf[i], sdir, stem, log);
        }
    }
}

int modfs_widget(int i, char *name, size_t name_cap, char *base, size_t cap) {
    int r, n = 0, found = 0;
    if (cap) base[0] = 0;
    if (name_cap) name[0] = 0;
    idx_read_lock();
    for (r = 0; r < g_room_n && !found; r++) {
        if (g_room[r].shelf != MODFS_SHELF_WIDGETS || n++ != i) continue;
        str_copy(base, cap, g_room[r].base);
        str_copy(name, name_cap, g_room[r].name);
        found = 1;
    }
    idx_read_unlock();
    return found;
}

/* Mods/Widgets' listing as one number: each entry's name (without case), kind, and an archive's size and date, summed
   (whatever the order the system lists them in). */
uint64_t widgets_print(void) {
    PlatDirEntry ent;
    char dir[PATH_CAP];
    uint64_t sum = 0;
    int d;
    snprintf(dir, sizeof(dir), "%s/%s", g_modfs.mods, MODFS_WIDGETS);
    if ((d = plat_sys_dir_open(dir)) < 0) return 0;
    while (plat_sys_dir_read(d, &ent) > 0) {
        uint64_t h = fnv64_ci(ent.name);
        if (ent.name[0] == '.') continue;
        h = fnv1a64(h, &ent.st.is_dir, sizeof(ent.st.is_dir));
        if (!ent.st.is_dir) {
            h = fnv1a64(h, &ent.st.size, sizeof(ent.st.size));
            h = fnv1a64(h, &ent.st.mtime, sizeof(ent.st.mtime));
        }
        sum += h;
    }
    plat_sys_dir_close(d);
    return sum;
}

int modfs_widgets_changed(void) {
    return g_modfs.mods[0] && widgets_print() != g_widgets_print;
}

int modfs_showroom(const char *name, char *base, size_t cap) {
    int r;
    if (cap) base[0] = 0;
    if (!name || !name[0]) return 0;
    idx_read_lock();
    r = room_of(MODFS_SHELF_SHOWROOMS, name);
    if (r >= 0) str_copy(base, cap, g_room[r].base);
    idx_read_unlock();
    return r >= 0;
}

/* Kind k's pack among the rooms (the index locked): the first by name, a kind folder's own pack before any; -1 none. */
static int crew_room(int k) {
    int i, r = -1;
    for (i = 0; i < g_room_n; i++) {
        if (g_room[i].shelf != MODFS_SHELF_CREW + k) continue;
        if (r < 0 || (!g_room[r].own && (g_room[i].own || nt_order(g_room[i].name, g_room[r].name) < 0))) r = i;
    }
    return r;
}

int modfs_pit_crew(int k, char *name, size_t name_cap, char *base, size_t cap) {
    int r = -1;
    if (cap) base[0] = 0;
    if (name_cap) name[0] = 0;
    if (k < 0 || k >= MODFS_CREW_KINDS) return 0;
    idx_read_lock();
    r = crew_room(k);
    if (r >= 0) {
        str_copy(base, cap, g_room[r].base);
        str_copy(name, name_cap, g_room[r].name);
    }
    idx_read_unlock();
    return r >= 0;
}

/* ---- a pit crew's print (modfs.h modfs_pit_crew_print) ---- */

#define PRINT_DEPTH 16      /* a folder pack's levels walked */
#define PRINT_FILES 4096    /* a folder pack's files at most: past them it has no print */
#define PRINT_CHUNK 65536   /* bytes read at a time */

/* A file's bytes into the print; their count in *size. 0 when it cannot be read whole. */
static int print_file(NetSha256 *h, const char *path, uint64_t *size) {
    uint8_t *buf;
    int fd = plat_sys_open(path, PLAT_O_READ), n = 0;
    *size = 0;
    if (fd < 0) return 0;
    buf = xmalloc(PRINT_CHUNK);
    while ((n = plat_sys_read(fd, buf, PRINT_CHUNK)) > 0) {
        net_sha256_add(h, buf, (size_t)n);
        *size += (uint64_t)n;
    }
    free(buf);
    plat_sys_close(fd);
    return n == 0;
}

typedef struct PrintList {
    char **name; /* each file's name relative to the walk's top, '/' between its folders */
    int n, cap, over;
} PrintList;

/* The files under dir (rel: their names' start, "" at the top), its files' and folders' names starting with a dot left
   out (as a mod's folders are), PRINT_DEPTH levels at most. */
static void print_list(const char *dir, const char *rel, int depth, PrintList *l) {
    PlatDirEntry ent;
    char sub[PATH_CAP], name[PATH_CAP];
    int d;
    if (depth > PRINT_DEPTH || l->over || (d = plat_sys_dir_open(dir)) < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0 && !l->over) {
        if (ent.name[0] == '.' || strlen(dir) + strlen(ent.name) + 2 > sizeof(sub) ||
            strlen(rel) + strlen(ent.name) + 2 > sizeof(name))
            continue;
        snprintf(sub, sizeof(sub), "%s/%s", dir, ent.name);
        snprintf(name, sizeof(name), "%s%s", rel, ent.name);
        if (ent.st.is_dir) {
            str_copy(name + strlen(name), sizeof(name) - strlen(name), "/");
            print_list(sub, name, depth + 1, l);
            continue;
        }
        if (l->n == PRINT_FILES) {
            l->over = 1;
            break;
        }
        if (l->n == l->cap) {
            l->cap = l->cap ? l->cap * 2 : 64;
            l->name = xrealloc(l->name, (size_t)l->cap * sizeof(char *));
        }
        l->name[l->n] = xmalloc(strlen(name) + 1);
        memcpy(l->name[l->n++], name, strlen(name) + 1);
    }
    plat_sys_dir_close(d);
}

static int name_order(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* A folder pack's print: its files by their names in byte order, each its name, a zero byte, its bytes and their count
   (8 bytes, least significant first). 0 when a file could not be read whole or there were too many. */
static int print_folder(NetSha256 *h, const char *base) {
    PrintList l;
    char path[PATH_CAP];
    int i, ok, b;
    memset(&l, 0, sizeof(l));
    print_list(base, "", 0, &l);
    ok = !l.over;
    if (l.n > 1) qsort(l.name, (size_t)l.n, sizeof(char *), name_order);
    for (i = 0; i < l.n; i++) {
        uint64_t size = 0;
        uint8_t le[8];
        snprintf(path, sizeof(path), "%s/%s", base, l.name[i]);
        net_sha256_add(h, l.name[i], strlen(l.name[i]) + 1);
        ok &= print_file(h, path, &size);
        for (b = 0; b < 8; b++) le[b] = (uint8_t)(size >> (8 * b));
        net_sha256_add(h, le, sizeof(le));
        free(l.name[i]);
    }
    free(l.name);
    return ok;
}

int modfs_pit_crew_print(int k, uint8_t out[32]) {
    char base[PATH_CAP], arc[PATH_CAP];
    NetSha256 h;
    uint64_t size = 0;
    int r, ok;
    memset(out, 0, 32);
    if (k < 0 || k >= MODFS_CREW_KINDS) return 0;
    idx_read_lock();
    r = crew_room(k);
    if (r >= 0) {
        str_copy(base, sizeof(base), g_room[r].base);
        str_copy(arc, sizeof(arc), g_room[r].arc);
    }
    idx_read_unlock();
    if (r < 0) return 0;
    net_sha256_init(&h);
    ok = arc[0] ? print_file(&h, arc, &size) : print_folder(&h, base);
    net_sha256_end(&h, out);
    return ok ? 1 : -1;
}
