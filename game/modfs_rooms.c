/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The showrooms of Mods/Showrooms (modfs.h modfs_showroom; modfs_internal.h): a folder read in place, an archive
   mounted with its base's files alone under Mods/Showrooms/<its name>/, never under the game's folders. */
#include "modfs_internal.h"

/* ---- the showrooms of Mods/Showrooms (modfs.h modfs_showroom; docs/MODS.md, "Showrooms") ----
   A pack there is a zip or a folder holding a Vview.scn somewhere (any depth, any case; a 7z is not read): the folder
   of its shallowest Vview.scn is the showroom's base. A folder is read in place (nothing mounted); an archive is
   mounted with the others, its base's files alone, as <root>/Mods/Showrooms/<its name without its extension>/: never
   under the game's folders, so never a mod. Made at each mount, read afterwards. */
typedef struct Room {
    char name[256];         /* its file's or folder's name, an archive's without its extension (~Showroom names it) */
    char base[PATH_CAP];    /* the folder of its Vview.scn: a folder's on the disk, an archive's as mounted */
} Room;
static Room *g_room;
int g_room_n, g_room_cap;

static void room_add(const char *name, const char *base) {
    if (g_room_n == g_room_cap) {
        g_room_cap = g_room_cap ? g_room_cap * 2 : 8;
        g_room = xrealloc(g_room, (size_t)g_room_cap * sizeof(Room));
    }
    str_copy(g_room[g_room_n].name, sizeof(g_room[0].name), name);
    str_copy(g_room[g_room_n].base, sizeof(g_room[0].base), base);
    g_room_n++;
}

static int room_of(const char *name) {
    int i;
    for (i = 0; i < g_room_n; i++) {
        if (name_fs_cmp(g_room[i].name, name) == 0) return i;
    }
    return -1;
}

static int is_vview(const char *name) {
    return name_fs_cmp(name, "Vview.scn") == 0;
}

/* The folder of the shallowest Vview.scn under abs (a folder pack's walk, its own folders' names starting with a dot
   left out as a mod's are), depth first; *best the depth found so far (the caller's: larger than any). */
static void room_walk(const char *abs, int depth, char *out, size_t cap, int *best) {
    PlatDirEntry ent;
    char sub[PATH_CAP];
    int d, found = 0;
    if (depth > 16 || depth >= *best || (d = plat_sys_dir_open(abs)) < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        if (!ent.st.is_dir && is_vview(ent.name)) found = 1;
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
        room_walk(sub, depth + 1, out, cap, best);
    }
    plat_sys_dir_close(d);
}

/* An archive's shallowest Vview.scn: its entry, -1 none. */
static int room_entry(const ArcList *l) {
    int i, best = -1, best_depth = 1 << 30;
    for (i = 0; i < l->n; i++) {
        const char *n = l->e[i].name, *b, *c;
        int depth = 0;
        if (l->e[i].is_dir || !n) continue;
        b = strrchr(n, '/');
        b = b ? b + 1 : n;
        if (!is_vview(b)) continue;
        for (c = n; *c; c++) depth += *c == '/';
        if (depth < best_depth) {
            best = i;
            best_depth = depth;
        }
    }
    return best;
}

/* The showrooms of Mods/Showrooms (the rooms above): its folders first, each read in place, then its archives, each
   mounted as <root>/Mods/Showrooms/<its name without its extension>/ with its base's files alone (its Vview.scn's
   folder and what is under it). Of two packs of the same name the folder is read, else the first archive in
   alphabetical order. The log gets one line per pack. */
void rooms_mount(Found *rf, int nr, ModfsLog log) {
    char line[PATH_CAP + 400], sdir[PATH_CAP];
    int pass, i;
    if (nr > 1) qsort(rf, (size_t)nr, sizeof(Found), found_order);
    snprintf(sdir, sizeof(sdir), "%s/Showrooms", g_modfs.mods);
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < nr; i++) {
            char stem[256], base[PATH_CAP], err[200] = "", *dot;
            if ((rf[i].st.is_dir ? 0 : 1) != pass) continue; /* pass 0 the folders, 1 the archives */
            str_copy(stem, sizeof(stem), rf[i].name);
            if (pass) {
                dot = strrchr(stem, '.');
                if (dot) *dot = 0;
            }
            if (room_of(stem) >= 0) {
                snprintf(line, sizeof(line), "mods: Showrooms/%s: not read: another pack of the name %s is (a folder before an archive)", rf[i].name, stem);
                log(line);
                continue;
            }
            if (!pass) {
                /* a folder: read in place, its shallowest Vview.scn's folder its base */
                char dir[PATH_CAP];
                int best = 1 << 30;
                snprintf(dir, sizeof(dir), "%s/%s", sdir, rf[i].name);
                base[0] = 0;
                room_walk(dir, 0, base, sizeof(base), &best);
                if (!base[0]) {
                    snprintf(line, sizeof(line), "mods: Showrooms/%s/: not a showroom: no Vview.scn in it", rf[i].name);
                } else {
                    room_add(stem, base);
                    snprintf(line, sizeof(line), "mods: Showrooms/%s/: a showroom, read in place: its Vview.scn in %s", rf[i].name, base);
                }
                log(line);
                continue;
            }
            {
                Arc *a = &g_modfs.arcs[g_modfs.arc_n];
                SysIo s;
                ArcIo io;
                uint8_t head[8];
                char key[300], from[192], seg[256];
                int kind = arc_kind_of_name(rf[i].name), k, e;
                memset(a, 0, sizeof(*a));
                snprintf(a->path, sizeof(a->path), "%s/%s", sdir, rf[i].name);
                str_copy(a->name, sizeof(a->name), rf[i].name);
                a->size = rf[i].st.size;
                a->mtime = rf[i].st.mtime;
                a->showroom = 1;
                if (!io_open(a, &s, &io)) {
                    snprintf(line, sizeof(line), "mods: Showrooms/%s: cannot be opened, not read", a->name);
                    log(line);
                    continue;
                }
                if (io.size >= 8 && sys_pread(&s, head, 8, 0) && arc_kind(head, 8) != ARC_NONE) kind = arc_kind(head, 8);
                if (kind == ARC_RAR || kind == ARC_7Z) {
                    plat_sys_close(s.fd);
                    snprintf(line, sizeof(line), "mods: Showrooms/%s: not read: %s", a->name,
                             kind == ARC_RAR ? "a RAR archive is not read (the UnRAR licence is not an open-source licence)"
                                             : "a 7z archive is not read: pack it again as .zip");
                    log(line);
                    continue;
                }
                if (!arc_list(&a->list, &io, err, sizeof(err))) {
                    plat_sys_close(s.fd);
                    arc_list_free(&a->list);
                    snprintf(line, sizeof(line), "mods: Showrooms/%s: not read: %s", a->name, err);
                    log(line);
                    continue;
                }
                plat_sys_close(s.fd);
                a->kind = a->list.kind;
                e = room_entry(&a->list);
                if (e < 0) {
                    arc_list_free(&a->list);
                    snprintf(line, sizeof(line), "mods: Showrooms/%s: not a showroom: no Vview.scn in it", a->name);
                    log(line);
                    continue;
                }
                /* its base, the folder of its Vview.scn, as Mods/Showrooms/<stem>/ */
                str_copy(from, sizeof(from), a->list.e[e].name);
                dot = strrchr(from, '/');
                if (dot) dot[1] = 0;
                else from[0] = 0;
                str_copy(a->mounts[0].from, sizeof(a->mounts[0].from), from);
                snprintf(a->mounts[0].to, sizeof(a->mounts[0].to), "Mods/Showrooms/%s/", stem);
                a->mount_n = 1;
                snprintf(key, sizeof(key), "Showrooms/%s", a->name);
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
                room_add(stem, base);
                snprintf(line, sizeof(line), "mods: Showrooms/%s: a showroom: its Vview.scn in %s, read as %s", a->name, from[0] ? from : "its top",
                         base);
                log(line);
            }
        }
    }
}

int modfs_showroom(const char *name, char *base, size_t cap) {
    int r;
    if (cap) base[0] = 0;
    if (!name || !name[0]) return 0;
    idx_lock();
    r = room_of(name);
    if (r >= 0) str_copy(base, cap, g_room[r].base);
    idx_unlock();
    return r >= 0;
}
