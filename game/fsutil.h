/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The files' helpers (fsutil.c): a file read whole, an entry found without case, the parts of a path, the port's own
   folders, the folder listings held during a scan. */
#pragma once

#include <stddef.h>
#include <stdint.h>

int read_file(const char *path, uint8_t **out, size_t *out_size);
/* The same from malloc alone (a thread other than the main one: nothing of mem_try's relief): the same bytes. */
int read_file_plain(const char *path, uint8_t **out, size_t *out_size);
/* The entry of dir named name, without case as Windows' file systems compare names (name_fs_cmp, common.h: the ASCII
   letters and page 1252's own, every other byte as it is), the first one listed. */
int find_ci(const char *dir, const char *name, char *out, size_t out_size);
/* find_ci and read_file on the machine's own files and folders only (plat_sys_*): a file a mod archive or a mod's
   folder puts at that path (modfs.h) is never found nor read, so that a file the player put in his game's folder is
   told from one a mod brings (ffb.c: Real Feel's RealFeelPlugin.ini). Never from the listings fs_cache_begin keeps. */
int find_ci_disk(const char *dir, const char *name, char *out, size_t out_size);
int read_file_disk(const char *path, uint8_t **out, size_t *out_size);
void parent_of(const char *path, char *out, size_t cap);
/* path_base: the name after a path's last '/' or '\' (all of it without one, "" for no path). path_stem: that name
   copied without its extension (from its last '.'; a name whose only '.' starts it kept whole). path_under: the rest of
   path after root and one separator, root compared without ASCII case and with either separator; 0 when path is not
   under root. port_dir_path: plat_port_dir()/name. path_forward_slashes: every '\' of path made '/', in place. */
const char *path_base(const char *path);
void path_stem(const char *path, char *out, size_t cap);
const char *path_under(const char *path, const char *root);
void port_dir_path(char *out, size_t cap, const char *name);
void path_forward_slashes(char *path);
/* A relative path made plain: '\' as '/', its empty and "." segments dropped, a ".." taking back the segment before it
   (as the game resolves one: resolve_from). 0 when a ".." climbs above its start, nothing is left or it does not
   fit. */
int path_tidy(const char *in, char *out, size_t cap);
/* Resolve a relative game path ("Physics\HDV\x.hdv", "ZR\ZR.mas") under base, segment by segment, case-insensitively. */
int resolve_from(const char *base, const char *rel, char *out, size_t cap);
/* resolve_from() from start and each parent directory, then the bare file name the same way. */
int walk_find(const char *start, const char *name, char *out, size_t cap);
/* A file a .veh names (HDVehicle, Graphics, Spinner, Upgrades, Cockpit...), as the game resolves it (spec_shared.md 1):
   ext is added when the name has no dot; the name (which may hold a relative path) is tried in the VEH folder, then in
   each parent folder while the folder is not shorter than vehicles_abs (VehiclesDir, absolute). Nothing else. */
int veh_ref_find(const char *veh_dir, const char *vehicles_abs, const char *name, const char *ext, char *out, size_t cap);
/* The entry names of a folder, NUL-separated in one malloc'd block (*names, freed by the caller). Returns the count, -1
   when the folder cannot be opened. */
int dir_list(const char *dir, char **names);
/* Folder listings kept in memory while the calling thread scans many folders (the catalogue at start-up): find_ci,
   resolve_from and veh_ref_find answer from them, entries in the order the system lists them, so every answer is the
   one an uncached call gives. Other threads never see them. fs_cache_end frees them and returns the most bytes held. */
void fs_cache_begin(void);
size_t fs_cache_end(void);
/* 1 while the calling thread's listings are kept (between its fs_cache_begin and fs_cache_end). */
int fs_cache_on(void);
/* Listings kept between the moments the calling thread looks files up (the models asked for, read a step at a time
   between the frames: spin_async.c), with the same answers: fs_keep_enter puts them in use for that thread, as
   fs_cache_begin would (0, and nothing changed, while listings are in use already), and the listings then read are
   kept in them; fs_keep_leave puts them aside again. The thread that keeps them frees them (fs_keep_free) when what
   they list may have changed. A thread's listings are its own: a set is in use on one thread at a time, and another
   thread's are handed over whole (fs_keep_take). */
typedef struct FsKeep FsKeep;
FsKeep *fs_keep_new(void);
int fs_keep_enter(FsKeep *k);
void fs_keep_leave(FsKeep *k);
/* A file's bytes kept with the listings in use (fs_keep_enter's), read now: read_file then gives a copy of them, the
   same bytes, until they are freed (a file read ahead for the main thread: carwarm.h). 1 when kept. */
int fs_keep_file(const char *path);
/* The listings and files of `from` that `into` has not moved into it (a set read on another thread for this one: a
   car's files read ahead), the others freed; `from` is left empty. Neither in use meanwhile. */
void fs_keep_take(FsKeep *into, FsKeep *from);
size_t fs_keep_free(FsKeep *k);
/* A folder's entries: NUL-separated names in listing order and, per entry, 1 for a folder. From the cache while it is
   on (the pointers stay valid until fs_cache_end), else read now into buffers the next call reuses. Returns the count,
   -1 when the folder cannot be opened. */
int fs_listing(const char *dir, const char **names, const unsigned char **is_dir);
/* What a folder's listing tells of an entry without opening it: its size and its modification and creation dates
   (each date as one number, microseconds kept; 0 when the system gives none). */
typedef struct FsStamp {
    uint64_t size, mtime, ctime;
} FsStamp;
/* fs_listing with each entry's stamp (stamps may be 0). */
int fs_listing_stamps(const char *dir, const char **names, const unsigned char **is_dir, const FsStamp **stamps);
/* The stamp of a file: from its folder's listing while the listings are cached (the system's answer, read once), else
   asked to the system. 0 when it is missing or a folder. */
int fs_stamp(const char *path, FsStamp *out);
int write_file(const char *path, const void *data, size_t size);
/* Port tool: a file written anew at each run keeps its last runs. "dir/name.ext" becomes "dir/name_1.ext", the former
   _1 becomes _2, and so on up to _keep (the former _keep is removed). A missing file moves nothing. */
void fs_rotate(const char *path, int keep);
void make_dirs(const char *path);
/* A file read by pieces (port: the texture cache reads a part of a big file, from several threads). fs_open: a handle
   above 0, 0 when the file cannot be opened. fs_pread: 1 when all `size` bytes at `offset` were read. fs_open_held:
   as fs_open, the file held so that nothing else may write, rename or delete it until fs_close (plat_open_held: the
   scene cache, track_cache.c). */
int fs_open(const char *path);
int fs_open_held(const char *path);
int fs_pread(int handle, void *buf, size_t size, uint64_t offset);
void fs_close(int handle);
/* Free and total bytes of the device that holds `path` ("ux0:..."); 0 when the system does not tell. */
int fs_space(const char *path, uint64_t *free_bytes, uint64_t *total_bytes);
int fs_remove(const char *path);
/* Adds bytes at the end of a file (made when missing). */
int fs_append(const char *path, const void *data, size_t size);
