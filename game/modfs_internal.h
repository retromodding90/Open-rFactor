/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* What the files of the mod archives' layer share (modfs.h): modfs.c (the index, its names, the log and the mount),
   modfs_cache.c (an archive's bytes and the cache of its compressed members), modfs_open.c (plat.h's reading functions
   over the index), modfs_folders.c (a folder of Mods read as an archive), modfs_rules.c (which file each path reads:
   the conflicts, the entries made over another archive's, the series' archive), modfs_session.c (the multiplayer
   session's archives, their members' sums and the check) and modfs_rooms.c (the packs of Mods/Showrooms and
   Mods/PitCrew). */

#include "modfs.h"

#include "common.h"
#include "modarc.h"
#include "modplace.h"
#include "plat.h"

typedef struct Node {
    uint32_t name;          /* offset in g_modfs.pool, page 1252 bytes */
    int32_t parent, child, next;
    int32_t arc, entry;     /* a file: the archive and entry read (the rule's, for the series in use); a folder: the
                               archive that made it, entry -1 */
    int32_t base_arc, base_entry; /* a file: the last archive in alphabetical order that has it (made-over entries aside) */
    int32_t over_arc, over_entry; /* an entry made over another archive's file at this path (modarc.h ArcOver), -1 none */
    uint8_t is_dir;
    uint8_t game;           /* the game's folder has a file or folder of that name (read before the archive) */
    uint8_t first;          /* the series' archive's file (modfs_select): read before the game's own */
    uint8_t in_game;        /* a file in one of the game's own folders (holders_find): 1, 2 under UIData; 0 else */
    uint8_t unseen;         /* a folder none of whose files or folders the series in use reads (~Mod Series Apart 2:
                               another series' mod's own folder): neither listed nor there (folders_seen) */
} Node;

/* An archive's file that the series' rule may leave for another archive's at its path (holders_find): one in the
   game's own folders, or at a path several archives have. Its node, its archive and entry. */
typedef struct Holder {
    int32_t node, arc, entry;
} Holder;

typedef struct Arc {
    char path[PATH_CAP];
    char name[256];
    char cache[PATH_CAP];
    int kind;
    uint64_t size;
    PlatTime mtime;
    ArcList list;
    ArcMount mounts[ARC_MOUNTS_MAX];
    int mount_n;
    int32_t *node;          /* per entry: its node under the game's folder, -1 when it has none */
    uint8_t *ready;         /* per entry: its cache file checked or written in this run (under g_modfs.unpack, or found
                               there by cache_found) */
    int cache_made;         /* its cache folder and its stamp written in this run (under g_modfs.unpack) */
    int files, stored, packed, unread, shadowed, replaced;
    int aside;              /* entries made over another archive's file that is not at their path: not mounted */
    int veh, gdb, rfm;
    double walk_ms;         /* a folder (ARC_DIR): its walk */
    int pack;               /* a pack of one of Open-rFactor's own shelves, 1 + its shelf (modfs.h MODFS_SHELF_*:
                               Mods/Showrooms, Mods/PitCrew/<kind>): mounted only as Mods/<shelf>/<its name>/, never
                               a mod */
    char rel[MODFS_SESSION_PATH]; /* a session's copy of a server's archive (modfs_session): its path under Mods */
    int view;               /* protocol 22: the session's view it is mounted under (g_modfs.views), -1 none */
    int hidden;             /* its members under GameData and rFm the view hides */
    int place;              /* its place in Mods (modplace.h mod_place): 0 the top, else its category */
} Arc;

/* The index (modfs.c): the archives mounted, the tree of their names under the game's root, the cache's and the
   windows' locks, the lines kept for the log, the series' archive and the session's views. */
typedef struct ModfsIndex {
    int live;
    char root[PATH_CAP];
    char mods[PATH_CAP];
    char cache[PATH_CAP];
    Arc *arcs;
    int arc_n;
    Node *nodes;
    int node_n, node_cap;
    char *pool;
    size_t pool_n, pool_cap;
    uint32_t *slots;
    uint32_t slot_cap;
    ThreadMutex lock;       /* the windows' tables, the kept lines */
    ThreadMutex unpack;     /* the cache */
    char *notes;            /* lines kept for modfs_flush */
    size_t notes_n, notes_cap;
    uint64_t unpack_us, unpack_bytes;
    unsigned unpack_files;
    uint64_t pend_us, pend_bytes;   /* the zip members unpacked since the last modfs_flush */
    unsigned pend_files;
    int sel;                /* the series' archive (modfs_select), -1 none */
    int first_n;            /* its files read before the game's own */
    unsigned gen;           /* changed each time modfs_select changes a file read */
    int menus;              /* ~Mod Menus: the series' archive's files under UIData read first too (modfs_set_menus) */
    int apart;              /* ~Mod Series Apart (modfs_set_apart), while a mod's series is chosen: 2 no file of
                               another series' mod read, 1 none of its files in the game's own folders, 0 the
                               archives' rule alone */
    Holder *holders;        /* the files the rule may leave (holders_find), by node, then in the archives' order */
    int holder_n;
    unsigned holders_us;    /* holders_find's time at the last mount */
    int rfm_node;           /* the rFm folder's node (holders_find), -1 none: its files are every series' */
    int apart_n;            /* the files the last resolve read elsewhere or not at all by that rule */
    int unseen_n;           /* the folders it left out (Node.unseen) */
    int mode;               /* ~Mod Archives at the mount (the remount reads with the same) */
    int folders;            /* the folders of Mods read as mods (modfs_set_folders: ~Mod Folders, offline) */
    int folders_was;        /* folders at the last mount */
    int folder_n;           /* the folders of Mods that may be mods, at the last mount (mounted or not) */
    int folder_mounted;     /* of them, those mounted */
    /* The multiplayer session's archives (modfs_session): their paths under Mods, in the server's order; the rFm of the
       last modfs_select (the series' archive chosen again when the session changes) */
    char sess[MODFS_SESSION_MAX][MODFS_SESSION_PATH];
    int sess_n;
    char sel_rfm[PATH_CAP];
    /* protocol 22: the session's views (modfs_session), their keys owned here */
    struct {
        char rel[MODFS_SESSION_PATH];
        int parts_first, parts_n;
        uint64_t *keep;
        int nkeep;
        uint64_t sum;
    } views[MODFS_VIEWS];
    int view_n;
} ModfsIndex;
extern ModfsIndex g_modfs;

/* the index's lock made (modfs.c idx_lock), the mutexes made (once, at the first mount) */
extern int g_idx_on, g_mutexes;

/* An archive's reader on the machine's own handle (modfs_cache.c io_open). */
typedef struct SysIo {
    int fd;
} SysIo;

/* An archive or folder of Mods found at the mount, with its place in the archives' order. */
typedef struct Found {
    char name[256];
    char key[264];          /* its place in the archives' order: its name; a folder's name and ".zip" (below) */
    PlatStat st;
    char rel[MODFS_SESSION_PATH]; /* a session's copy (modfs_session): its path under Mods; after every other archive */
    int place;              /* its place in Mods (modplace.h mod_place): 0 the top, else its category */
} Found;

/* the packs of the shelves (the showrooms, the pit crews) found at the last mount (modfs_rooms.c) */
extern int g_room_n, g_room_cap;

/* Conflicts kept for the log. */
typedef struct Clash {
    int over, under; /* archives: the one read, the one hidden (-1 the game's folder) */
    char path[200];
} Clash;

extern Clash *g_clash;
extern int g_clash_n, g_clash_cap, g_clash_game, g_clash_arcs;

/* Entries made over another archive's file (modarc.h ArcOver) set aside, kept for the log. */
typedef struct Aside {
    int arc, under;          /* the archive set aside, the one whose file is at its path (-1 none) */
    uint64_t size, under_size;
    uint32_t crc, under_crc;
    int under_crc_known;
    char path[200];
} Aside;

extern Aside *g_aside;
extern int g_aside_n, g_aside_cap, g_aside_all;

/* modfs.c: the index's lock (whole while it is changed; shared by its readers), the files left out by Mods folder only,
   the tree's names, the log's kept lines */
void idx_lock(void);
void idx_unlock(void);
void idx_read_lock(void);
void idx_read_unlock(void);
/* g_modfs.lock (the windows' tables) or g_modfs.unpack, taken at the frames' priority (plat.h thread_hold_begin). */
void modfs_lock(ThreadMutex *m);
void modfs_unlock(ThreadMutex *m);
int loose_open(const char *path, int flags);
int loose_stat(const char *path, PlatStat *out);
int only_listed(const char *path, char *rel, size_t cap);
int entry_left_out(const char *rel, const char *name);
unsigned hash_ci(const char *s, int32_t parent);
int nt_order(const char *a, const char *b);
const char *node_name(int n);
int child_of(int parent, const char *name);
int node_add(int parent, const char *name, int is_dir, int arc);
int node_of(const char *path);
int file_at(int n);
int dir_at(int n);
void node_rel(int n, char *out, size_t cap);
void note(const char *fmt, ...);
int found_order(const void *a, const void *b);
int ends_with_ci(const char *s, const char *ext);

/* modfs_cache.c: an archive's bytes, the cache of its compressed members */
int sys_pread(void *ctx, void *buf, size_t n, uint64_t at);
int io_open(const Arc *a, SysIo *s, ArcIo *io);
int member_path(const Arc *a, int entry, char *out, size_t cap);
void dir_crc(Arc *a, int entry);
uint64_t fnv64_ci(const char *s);
void stamp_text(const Arc *a, char *out, size_t cap);
uint64_t cache_wipe(const char *dir, int gone);
int read_small(const char *path, char *out, size_t cap);
void cache_path(const Arc *a, int entry, char *out, size_t cap, int tmp);
int cache_ready(Arc *a, int entry);
/* The same without unpacking, outside the unpack's lock: 1 when the member's file is in the cache already (checked in
   this run, or there under the archive's stamp), so that a reader never waits for another thread's unpacking of
   another member; 0 when it is to be unpacked (cache_ready, under the lock). */
int cache_found(Arc *a, int entry);
uint64_t cache_sweep(ModfsLog log);

/* modfs_open.c: a member opened, a path's first node */
int member_open(int n);
int first_node(const char *path);

/* modfs_folders.c: a folder of Mods read as an archive; a place's name in the log ("" the top, "Series/"...) */
const char *own_folder(const char *name);
const char *place_shown(int place);
int folder_list(Arc *a, char *why, size_t cap);

/* modfs_rooms.c: the packs of Open-rFactor's own shelves mounted (Found.place: the shelf); a shelf's folder under Mods,
   what a pack of it is (the log), whether a file's name is its key file, its packs at the last mount */
void rooms_mount(Found *rf, int nr, ModfsLog log);
const char *shelf_dir(int shelf);
const char *shelf_what(int shelf);
int shelf_key_file(int shelf, const char *name);
int rooms_on_shelf(int shelf);
/* Mods/Widgets' listing as one number (modfs_widgets_changed), and the one the last mount read. */
uint64_t widgets_print(void);
extern uint64_t g_widgets_print;

/* modfs_rules.c: which file each path reads */
void aside_note(int ai, int entry, int under, int under_entry, const char *rel);
void mount_overs(int ai);
void mount_entries(int ai);
void sort_children(void);
void game_clashes(int n, const char *path);
void holders_find(void);
int sess_arcs(int *idx, int cap);
int resolve(int sel, ModfsChange *out);
int series_arc(const char *rfm_path);
int select_idx(const char *rfm_path, ModfsLog log, ModfsChange *out);
