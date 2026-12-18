/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The game's MAS archives (mas.c): an archive's directory held, its members found by name and extracted on demand. */
#pragma once

#include "common.h"

#define MAS_BLOBS 32

typedef struct MasFile {
    char *name;
    uint8_t *data; /* inflated by mas_find(), freed by mas_release() */
    size_t size;
    const uint8_t *packed;
    uint32_t packed_size;
    struct MasFile *next;
} MasFile;

typedef struct MasLibrary {
    MasFile *buckets[1024];
    uint8_t *blobs[MAS_BLOBS]; /* the compressed archives, owned */
    int blob_count;
    int count;
    int archives;
} MasLibrary;

/* An archive left on disk: only its directory is held, members are read and inflated on demand.
   Directory records (256 bytes from file offset 0x1C): flags, name, then the member's offset from the end of the
   directory, its unpacked size and its stored size. Flag 0x10: zlib member; without it the member is stored as is. */
/* A member's name as the game keeps it: the directory record's bytes up to the first NUL, whatever they are (the game
   reads the 256-byte records as they are; its file search and its spotter compare the wanted name with each record's
   name by the C locale's _stricmp: ASCII letters without case, every other byte as it is; spec_shared 2.4). F1 2000's
   safety car's "l\xFCftungsgitter.dds" is found by its stage's "L\xFCFTUNGSGITTER.DDS", not cut to "l". field: the
   record's name (4 bytes in), 0xEC bytes up to the member's offset and sizes; lower: the ASCII letters lowered (the
   index's keys). Its length (0 for none). */
size_t mas_member_name(const uint8_t *field, char *out, size_t cap, int lower);

typedef struct MasEntry {
    char name[120];
    uint32_t offset, size, unpacked;
    uint8_t raw;
} MasEntry;

typedef struct MasIndex {
    char path[PATH_CAP];
    MasEntry *entries;
    int count;
    uint32_t *slots;   /* entry index + 1 by the hash of its name (first entry of a name first), 0 empty */
    uint32_t slot_cap;
    int fd1;           /* the archive kept open between extracts, + 1 (0: closed) */
    unsigned gen;      /* modfs_generation() when its directory was read */
    uint64_t ident;    /* the file's size and dates then (plat_stat) */
} MasIndex;

/* The directory is read again at the next lookup when the file at its path is no longer the one read (the series'
   archive gives another one there, modfs.h modfs_select): what a reader keeps of a MAS is the file the rule gives now. */
int mas_index_open(MasIndex *index, const char *path);
/* By base name (the part after the last separator), case-insensitively, as the game matches members. The archive
   stays open between extracts (port measure: one open per archive and load instead of one per member); a read that
   fails on it opens it again once. */
int mas_index_extract(const MasIndex *index, const char *name, uint8_t **out, size_t *out_size);
/* The same with blocks from malloc alone, for a reader on another thread than the load's (an index of its own). */
int mas_index_extract_plain(const MasIndex *index, const char *name, uint8_t **out, size_t *out_size);
/* Closes the archive kept open (the index stays usable: the next extract opens it again). */
void mas_index_close(MasIndex *index);
/* Port measure, totals since start: time reading archive members (opens included), time inflating them, archives
   opened (indexes and reopenings). */
void mas_stats(uint64_t *io_us, uint64_t *zlib_us, unsigned *opens);
void mas_index_free(MasIndex *index);

/* The file window of one scene file, a track SCN or a vehicle's expanded GEN (spec_shared.md 2): its SearchPath folders
   and MASFile archives, in file order. A name is looked up relative to the game folder, then in each SearchPath folder,
   then in each MAS (base name): the first that holds it gives it. Folder listings are read once and kept. The game
   keeps both as lists without a bound; so does the window: its two lists grow with the lines. */
typedef struct MasDir {
    char path[PATH_CAP];
    char *names; /* NUL-separated listing, read on the first lookup */
    int count;   /* -1 until read */
} MasDir;

typedef struct MasSearch {
    char base[PATH_CAP]; /* where a relative SearchPath falls back to, "." too; may be empty */
    MasDir *dirs;        /* [0] the game folder, then the SearchPath folders (dir_cap allocated) */
    int dir_count, dir_cap;
    MasIndex *mas;       /* the MASFile archives (mas_cap allocated) */
    int mas_count, mas_cap;
} MasSearch;

/* The window's lists are its own: a MasSearch moves whole (copied, then the source cleared), never shared. */
void mas_search_init(MasSearch *s, const char *root, const char *base);
/* SearchPath=: relative to the game folder, else to the base folder. A missing or repeated folder is ignored: 1 the
   folder added, 0 none there, -1 already in the window. */
int mas_search_path(MasSearch *s, const char *value);
/* MASFile=: relative to the game folder, else to each SearchPath so far. */
int mas_search_mas(MasSearch *s, const char *name);
/* An archive by its full path, opened after the window's others (the track's LOGOMAP.MAS, which no line names). */
int mas_search_archive(MasSearch *s, const char *path);
/* A loose file in the window (game folder, then the SearchPath folders). */
int mas_search_file(MasSearch *s, const char *name, char *path, size_t cap);
/* A folder of a window apart, for a reader on another thread than the load's (its own copy): its listing read now;
   mas_dir_find then finds a file in it as mas_search_file does in each folder (its path; 0 when it is not there). */
void mas_dir_open(MasDir *d, const char *path);
int mas_dir_find(MasDir *d, const char *name, char *path, size_t cap);
void mas_dir_free(MasDir *d);
int mas_search_read(MasSearch *s, const char *name, uint8_t **out, size_t *out_size);
/* The first `want` bytes of the file mas_search_read would give (*got of them) and its whole size, without reading
   the rest: a loose file's start, a MAS member's start (inflated from its first stored bytes). */
int mas_search_peek(MasSearch *s, const char *name, uint8_t *head, size_t want, size_t *got, size_t *full);
int mas_index_peek(const MasIndex *index, const char *name, uint8_t *head, size_t want, size_t *got, size_t *full);
/* The member a name gives (the first of that base name), 0 when the archive has none. */
const MasEntry *mas_index_entry(const MasIndex *index, const char *name);
/* Where mas_search_read takes a file from, without reading it (port, texture cache: its key is the file a texture
   comes from): a loose file's path (mas -1, member ""), or an archive's path with the member's name as its directory
   has it and the member's unpacked size. mas_search_read_where then reads it: mas_search_read without the lookup
   made twice. */
typedef struct MasWhere {
    char path[PATH_CAP];
    char member[120];
    int mas;
    uint32_t size;
} MasWhere;
int mas_search_where(MasSearch *s, const char *name, MasWhere *w);
int mas_search_read_where(MasSearch *s, const char *name, const MasWhere *w, uint8_t **out, size_t *out_size);
/* The MAS member mas_search_read would give, read into a block of the caller's allocator (port, load peak: a big file
   read into a block set aside for it, see track.h). 0 when the file is a loose one, when the allocator has no room or
   when the member does not hold in its directory size: the caller then reads it with mas_search_read. The block is
   the caller's to release. */
uint8_t *mas_search_read_alloc(MasSearch *s, const char *name, size_t *out_size, void *(*alloc)(size_t), void (*release)(void *));
void mas_search_free(MasSearch *s);

/* Takes ownership of data on success. */
int mas_load(MasLibrary *lib, uint8_t *data, size_t size);
int mas_extract(const uint8_t *archive, size_t archive_size, const char *name, uint8_t **out, size_t *out_size);
const MasFile *mas_find(const MasLibrary *lib, const char *name);
void mas_release(const MasFile *file);
void mas_free(MasLibrary *lib);
