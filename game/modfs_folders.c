/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A folder of Mods read as an archive (~Mod Folders, modfs.h; modfs_internal.h): its walk is the archive's list, its
   members are read where they are; the switch, the count and the lookups the launcher and the menus use. */
#include "modfs_internal.h"

/* ---- a folder of Mods read as an archive (~Mod Folders; modfs.h) ---- */

/* Open-rFactor's own folders in Mods, never a mod: Set aside (what the launcher moved away: the archives it converted,
   the folders it packed, the mods it tidied), Downloading (the downloads' parts, netdl.c), the showrooms', the pit
   crews', the servers' copies and the categories (modplace.h: their mods are read in them). */
const char *own_folder(const char *name) {
    if (name[0] == '.') return "a folder whose name starts with a dot (a version control's, the system's)";
    if (mod_is_category(name)) {
        return "a category of Mods (its archives and folders are read as mods, as those of the top)";
    }
    if (name_fs_cmp(name, "Set aside") == 0) return "the launcher's folder of what it set aside";
    if (name_fs_cmp(name, "Downloading") == 0) return "the downloads' folder of their parts";
    if (name_fs_cmp(name, "Showrooms") == 0) return "the showrooms' folder (a pack there is a showroom only, the one ~Showroom names)";
    if (name_fs_cmp(name, MODFS_PIT_CREW) == 0)
        return "the pit crews' folder (a pack in its GT, F1 or NASCAR folder is a crew set only: modfs_pit_crew)";
    if (name_fs_cmp(name, MODFS_WIDGETS) == 0)
        return "the HUD widgets' folder (a pack there is a widget only: modfs_widget)";
    if (name_fs_cmp(name, MODFS_SERVERS) == 0)
        return "the servers' copies (an archive there is read only in a session of the server whose archive it is: modfs_session)";
    return 0;
}

const char *place_shown(int place) {
    return place == 1 ? MOD_SERIES "/" : place == 2 ? MOD_LOCATIONS "/" : "";
}

/* Place p's folder: root's Mods, or one of its categories. */
static void place_dir(const char *root, int p, char *out, size_t cap) {
    if (p) snprintf(out, cap, "%s/Mods/%s", root, mod_place(p));
    else snprintf(out, cap, "%s/Mods", root);
}

int modfs_find_archive(const char *root, const char *name, char *rel, size_t cap) {
    int p;
    if (rel && cap) rel[0] = 0;
    if (!root || !root[0] || !name || !name[0] || strchr(name, '/') || strchr(name, '\\')) return 0;
    for (p = 0; p < MOD_PLACES; p++) {
        char dir[PATH_CAP], path[PATH_CAP];
        PlatStat st;
        place_dir(root, p, dir, sizeof(dir));
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        if (plat_sys_stat(path, &st) != 0) continue;
        /* (the first place that has the name is the one read, a folder too: an archive further is not) */
        if (st.is_dir) return 0;
        if (rel && cap) snprintf(rel, cap, "%s%s", place_shown(p), name);
        return 1;
    }
    return 0;
}

int modfs_session_copy(const char *rel) {
    size_t n = strlen(MODFS_SERVERS);
    return rel && strncasecmp(rel, MODFS_SERVERS, n) == 0 && rel[n] == '/';
}

static void arc_time_of(const PlatTime *t, ArcTime *out) {
    out->year = t->year;
    out->month = t->month;
    out->day = t->day;
    out->hour = t->hour;
    out->minute = t->minute;
    out->second = t->second;
}

typedef struct DirWalk {
    ArcBuild b;
    char rel[PATH_CAP];
    size_t root_n;          /* the folder's own path's length (a member's path is it, '/', its name) */
    int files, skipped;
    uint64_t bytes;
} DirWalk;

/* The folder abs (its name rel so far in w->rel) into the list, depth first: each folder, then each file, as the walk
   meets them. A folder whose name starts with a dot (.git, .svn: a version control's) is not the mod's: left out. */
static void dir_walk(DirWalk *w, const char *abs, int depth) {
    PlatDirEntry *items = 0, ent;
    size_t base = strlen(w->rel);
    int n = 0, cap = 0, i, d;
    if (depth > 32 || (d = plat_sys_dir_open(abs)) < 0) return;
    while (plat_sys_dir_read(d, &ent) > 0) {
        if (!strcmp(ent.name, ".") || !strcmp(ent.name, "..")) continue;
        if (n == cap) {
            cap = cap ? cap * 2 : 64;
            items = xrealloc(items, (size_t)cap * sizeof(PlatDirEntry));
        }
        items[n++] = ent;
    }
    plat_sys_dir_close(d);
    for (i = 0; i < n; i++) {
        const PlatDirEntry *e = &items[i];
        ArcTime t;
        size_t len = strlen(e->name);
        if ((e->st.is_dir && e->name[0] == '.') || w->root_n + 1 + base + 1 + len + 1 > PATH_CAP) {
            w->skipped++;
            continue;
        }
        snprintf(w->rel + base, sizeof(w->rel) - base, "%s%s", base ? "/" : "", e->name);
        memset(&t, 0, sizeof(t));
        arc_time_of(&e->st.mtime, &t);
        arc_dir_add(&w->b, w->rel, e->st.size, &t, e->st.is_dir);
        if (e->st.is_dir) {
            char sub[PATH_CAP];
            snprintf(sub, sizeof(sub), "%s/%s", abs, e->name);
            dir_walk(w, sub, depth + 1);
        } else {
            w->files++;
            w->bytes += e->st.size;
        }
        w->rel[base] = 0;
    }
    free(items);
}

/* A folder of Mods listed as an archive (a->path, a->name set): 1, its list made; 0 with why. */
int folder_list(Arc *a, char *why, size_t cap) {
    DirWalk *w = xmalloc(sizeof(DirWalk));
    uint64_t t0 = thread_now_us();
    int ok;
    memset(w, 0, sizeof(*w));
    w->root_n = strlen(a->path);
    arc_dir_begin(&w->b, &a->list);
    dir_walk(w, a->path, 0);
    ok = arc_dir_end(&w->b);
    a->walk_ms = (double)(thread_now_us() - t0) / 1000.0;
    a->size = w->bytes;
    if (!ok) snprintf(why, cap, "no memory for its list");
    else if (!w->files) snprintf(why, cap, "an empty folder (no file in it)");
    else a->list.set_aside += w->skipped;
    ok = ok && w->files;
    free(w);
    return ok;
}

void modfs_set_folders(int mode) {
    g_modfs.folders = mode > 0 ? 1 : mode < 0 ? -1 : 0;
}

int modfs_folders(void) {
    return g_modfs.folders > 0;
}

int modfs_folder_count(void) {
    return g_modfs.folder_n;
}

void modfs_folders_fresh(void) {
    /* (the menus' thread, while nothing loads: a reader keeping a file's directory checks it at its next lookup) */
    if (g_modfs.live && g_modfs.folder_mounted) g_modfs.gen++;
}

/* rfm_file in an rFm folder of abs or of its folders, at most depth folders down (a mod's content starts at most 3
   folders down, modarc.h arc_mounts); the game's content folders are not walked (an rFm is never in them). */
static int rfm_under(const char *abs, const char *rfm_file, int depth) {
    PlatDirEntry ent;
    char *subs = 0;
    int d, ns = 0, i, hit = 0;
    if (depth < 0 || (d = plat_sys_dir_open(abs)) < 0) return 0;
    while (!hit && plat_sys_dir_read(d, &ent) > 0) {
        if (!ent.st.is_dir || ent.name[0] == '.') continue;
        if (name_fs_cmp(ent.name, "rFm") == 0) {
            char f[PATH_CAP];
            PlatStat st;
            snprintf(f, sizeof(f), "%s/%s/%s", abs, ent.name, rfm_file);
            hit = plat_sys_stat(f, &st) == 0 && !st.is_dir;
        } else if (name_fs_cmp(ent.name, "GameData") && name_fs_cmp(ent.name, "UIData") && name_fs_cmp(ent.name, "Vehicles") &&
                   name_fs_cmp(ent.name, "Locations")) {
            subs = xrealloc(subs, (size_t)(ns + 1) * 256);
            str_copy(subs + (size_t)ns * 256, 256, ent.name);
            ns++;
        }
    }
    plat_sys_dir_close(d);
    for (i = 0; !hit && i < ns; i++) {
        char sub[PATH_CAP];
        snprintf(sub, sizeof(sub), "%s/%s", abs, subs + (size_t)i * 256);
        hit = rfm_under(sub, rfm_file, depth - 1);
    }
    free(subs);
    return hit;
}

int modfs_folder_has(const char *root, const char *file, char *folder, size_t cap) {
    PlatDirEntry ent;
    char mods[PATH_CAP];
    int d, p, hit = 0;
    if (cap) folder[0] = 0;
    if (!root || !root[0] || !file || !file[0]) return 0;
    /* the top's folders, then each category's (modplace.h); folder is its path under Mods */
    for (p = 0; p < MOD_PLACES && !hit; p++) {
        place_dir(root, p, mods, sizeof(mods));
        if ((d = plat_sys_dir_open(mods)) < 0) continue;
        while (!hit && plat_sys_dir_read(d, &ent) > 0) {
            char abs[PATH_CAP];
            if (!ent.st.is_dir || !strcmp(ent.name, ".") || !strcmp(ent.name, "..") || own_folder(ent.name)) continue;
            snprintf(abs, sizeof(abs), "%s/%s", mods, ent.name);
            if ((hit = rfm_under(abs, file, 4)) != 0) snprintf(folder, cap, "%s%s", place_shown(p), ent.name);
        }
        plat_sys_dir_close(d);
    }
    return hit;
}
