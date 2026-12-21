/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The files' helpers (fsutil.h): folder listings held during a scan, a file read whole, the stamps, the rotation of the
   port's own files, names compared as Windows does. */
#include "fsutil.h"

#include "common.h"
#include "hash.h"
#include "plat.h"

#include <strings.h>

/* ---- folder listings held during a scan (fs_cache_begin / fs_cache_end) ---- */

/* A path's place among the kept: a folder's listing, or a file's bytes kept with them (fs_keep_file; a path names a
   folder or a file, never both: as a folder, a file's place cannot be opened). */
typedef struct FsDir {
    char *path;
    char *names;            /* NUL-separated, in listing order */
    unsigned char *is_dir;
    FsStamp *stamps;        /* size and dates of each entry, as the listing gives them */
    int count;              /* -1: the folder cannot be opened */
    size_t bytes;           /* the memory its listing (or its file) holds */
    uint8_t *file;          /* a file's bytes, with a NUL after them as read_file gives them; 0 for a folder */
    size_t file_size;
    /* Port speed measure (the catalogue's scan looks millions of names up in these listings): the entries by the
       hash of their name without case, made at the first lookup. Entries of one name keep the listing's order, so the
       first one found is the one the walk through the listing found. */
    uint32_t *offs;         /* offset of each entry's name in names */
    int *slots;             /* entry index + 1, 0 empty */
    int slot_cap;
} FsDir;

/* The listings a thread uses: a scan's (fs_cache_begin), or a set kept between its scans put in their place
   (fs_keep_enter). One per thread: another thread's are never seen. */
typedef struct FsCache {
    FsDir *dirs;
    int count, cap;
    int *slots;             /* open addressing on the path, index + 1, 0 empty */
    int slot_cap;
    int on;
    size_t bytes;
    size_t file_bytes;      /* the files' bytes kept (fs_keep_file) */
} FsCache;

struct FsKeep {
    FsCache c;
};

static PLAT_THREAD_LOCAL FsCache g_fs;

/* The files' bytes a set of listings keeps at most (fs_keep_file): past it, files are read as without them. */
#define FS_KEEP_FILES_MAX (64u << 20)

/* Without case as name_fs_cmp compares (a name and its capitals in one bucket). */
static unsigned fs_hash_ci(const char *s) {
    unsigned h = 2166136261u;
    while (*s) {
        h ^= name_fs_upper((unsigned char)*s++);
        h *= 16777619u;
    }
    return h;
}

static void fs_index(FsDir *d) {
    const char *name;
    int i, cap = 16;
    if (d->slots || d->count <= 0) return;
    while (cap < d->count * 2) cap *= 2;
    d->offs = xmalloc((size_t)d->count * sizeof(uint32_t));
    d->slots = xmalloc((size_t)cap * sizeof(int));
    memset(d->slots, 0, (size_t)cap * sizeof(int));
    d->slot_cap = cap;
    for (i = 0, name = d->names; i < d->count; i++, name += strlen(name) + 1) {
        unsigned h = fs_hash_ci(name) & (unsigned)(cap - 1);
        d->offs[i] = (uint32_t)(name - d->names);
        while (d->slots[h]) h = (h + 1) & (unsigned)(cap - 1);
        d->slots[h] = i + 1;
    }
}

/* The first entry of the listing with that name: without case as Windows' file systems (exact 0, name_fs_cmp: the
   game's loose files, spec_shared 2.3) or as written (exact 1); -1 when none. */
static int fs_entry(const FsDir *cd, const char *name, int exact) {
    FsDir *d = (FsDir *)cd;
    unsigned h;
    int best = -1;
    if (d->count <= 0 || !name) return -1;
    fs_index(d);
    h = fs_hash_ci(name) & (unsigned)(d->slot_cap - 1);
    while (d->slots[h]) {
        int i = d->slots[h] - 1;
        const char *entry = d->names + d->offs[i];
        /* The probes meet the entries of a bucket in no fixed order once it wraps: the lowest index is the first of
           the listing. */
        if ((exact ? strcmp(entry, name) : name_fs_cmp(entry, name)) == 0 && (best < 0 || i < best)) best = i;
        h = (h + 1) & (unsigned)(d->slot_cap - 1);
    }
    return best;
}

/* A date as one number that keeps every field (microseconds included); 0 when the system gave none. */
static uint64_t fs_time(const PlatTime *t) {
    uint64_t v = t->year;
    v = v * 13u + t->month;
    v = v * 32u + t->day;
    v = v * 24u + t->hour;
    v = v * 60u + t->minute;
    v = v * 60u + t->second;
    return v * 1000000u + t->microsecond;
}

static void fs_stamp_of(const PlatStat *st, FsStamp *out) {
    out->size = st->size;
    out->mtime = fs_time(&st->mtime);
    out->ctime = fs_time(&st->ctime);
}

/* Reads a folder: names in the order the system gives them, folder flags and each entry's stamp (stamps_out may be 0). */
static int fs_read_dir(const char *dir, char **names_out, unsigned char **is_dir_out, FsStamp **stamps_out, size_t *bytes) {
    int fd = plat_dir_open(dir);
    PlatDirEntry ent;
    size_t used = 0, cap = 0;
    char *names = 0;
    unsigned char *flags = 0;
    FsStamp *stamps = 0;
    int count = 0, fcap = 0;
    *names_out = 0;
    *is_dir_out = 0;
    if (stamps_out) *stamps_out = 0;
    *bytes = 0;
    if (fd < 0) return -1;
    while (plat_dir_read(fd, &ent) > 0) {
        size_t n = strlen(ent.name) + 1;
        if (used + n > cap) {
            cap = cap ? cap * 2 : 512;
            while (cap < used + n) cap *= 2;
            names = xrealloc(names, cap);
        }
        if (count >= fcap) {
            fcap = fcap ? fcap * 2 : 32;
            flags = xrealloc(flags, (size_t)fcap);
            if (stamps_out) stamps = xrealloc(stamps, (size_t)fcap * sizeof(FsStamp));
        }
        memcpy(names + used, ent.name, n);
        used += n;
        if (stamps_out) fs_stamp_of(&ent.st, &stamps[count]);
        flags[count++] = (unsigned char)ent.st.is_dir;
    }
    plat_dir_close(fd);
    *names_out = names;
    *is_dir_out = flags;
    if (stamps_out) *stamps_out = stamps;
    *bytes = cap + (size_t)fcap * (stamps_out ? 1 + sizeof(FsStamp) : 1);
    return count;
}

static int fs_cached(void) {
    return g_fs.on;
}

static void fs_rehash(FsCache *c, int cap) {
    int i;
    free(c->slots);
    c->slots = xmalloc((size_t)cap * sizeof(int));
    memset(c->slots, 0, (size_t)cap * sizeof(int));
    c->slot_cap = cap;
    for (i = 0; i < c->count; i++) {
        unsigned h = fnv1a32_text(c->dirs[i].path) & (unsigned)(cap - 1);
        while (c->slots[h]) h = (h + 1) & (unsigned)(cap - 1);
        c->slots[h] = i + 1;
    }
}

/* The place of a folder's listing among the cache's: the one there (*fresh 0), else a new one named, its listing to be
   put there (*fresh 1). Valid until the next place made. */
static FsDir *cache_place(FsCache *c, const char *dir, int *fresh) {
    unsigned h;
    FsDir *d;
    if (c->count * 2 >= c->slot_cap) fs_rehash(c, c->slot_cap ? c->slot_cap * 2 : 1024);
    h = fnv1a32_text(dir) & (unsigned)(c->slot_cap - 1);
    while (c->slots[h]) {
        d = &c->dirs[c->slots[h] - 1];
        if (strcmp(d->path, dir) == 0) {
            *fresh = 0;
            return d;
        }
        h = (h + 1) & (unsigned)(c->slot_cap - 1);
    }
    if (c->count >= c->cap) {
        c->cap = c->cap ? c->cap * 2 : 256;
        c->dirs = xrealloc(c->dirs, (size_t)c->cap * sizeof(FsDir));
    }
    d = &c->dirs[c->count];
    memset(d, 0, sizeof(*d));
    d->path = xstrdup(dir);
    c->bytes += strlen(dir) + 1 + sizeof(FsDir);
    c->slots[h] = ++c->count;
    *fresh = 1;
    return d;
}

/* The cached listing of a folder, read on first use. */
static const FsDir *fs_dir(const char *dir) {
    int fresh;
    FsDir *d = cache_place(&g_fs, dir, &fresh);
    if (fresh) {
        d->count = fs_read_dir(dir, &d->names, &d->is_dir, &d->stamps, &d->bytes);
        g_fs.bytes += d->bytes;
    }
    return d;
}

/* A kept file's place, 0 when its bytes are not kept. */
static const FsDir *kept_file(const char *path) {
    unsigned h;
    if (!g_fs.file_bytes || !g_fs.slot_cap) return 0;
    h = fnv1a32_text(path) & (unsigned)(g_fs.slot_cap - 1);
    while (g_fs.slots[h]) {
        const FsDir *d = &g_fs.dirs[g_fs.slots[h] - 1];
        if (strcmp(d->path, path) == 0) return d->file ? d : 0;
        h = (h + 1) & (unsigned)(g_fs.slot_cap - 1);
    }
    return 0;
}

int fs_cache_on(void) {
    return fs_cached();
}

void fs_cache_begin(void) {
    fs_cache_end();
    g_fs.on = 1;
}

static size_t cache_free(FsCache *c) {
    size_t peak = c->bytes + (size_t)c->slot_cap * sizeof(int);
    int i;
    for (i = 0; i < c->count; i++) {
        free(c->dirs[i].path);
        free(c->dirs[i].file);
        free(c->dirs[i].names);
        free(c->dirs[i].is_dir);
        free(c->dirs[i].stamps);
        free(c->dirs[i].offs);
        free(c->dirs[i].slots);
    }
    free(c->dirs);
    free(c->slots);
    memset(c, 0, sizeof(*c));
    return peak;
}

size_t fs_cache_end(void) {
    return cache_free(&g_fs);
}

FsKeep *fs_keep_new(void) {
    return calloc(1, sizeof(FsKeep));
}

int fs_keep_enter(FsKeep *k) {
    FsCache was = g_fs;
    if (!k || g_fs.on) return 0;
    g_fs = k->c;
    k->c = was;
    g_fs.on = 1;
    return 1;
}

void fs_keep_leave(FsKeep *k) {
    FsCache was = k->c;
    k->c = g_fs;
    k->c.on = 0;
    g_fs = was;
}

void fs_keep_take(FsKeep *into, FsKeep *from) {
    int i, fresh;
    if (!into || !from) return;
    for (i = 0; i < from->c.count; i++) {
        FsDir *s = &from->c.dirs[i];
        FsDir *d;
        if (s->file && into->c.file_bytes >= FS_KEEP_FILES_MAX) continue;
        d = cache_place(&into->c, s->path, &fresh);
        if (!fresh) continue;
        /* moved whole: its path, listing and index now the other set's */
        free(d->path);
        *d = *s;
        into->c.bytes += s->bytes;
        if (s->file) into->c.file_bytes += s->file_size;
        memset(s, 0, sizeof(*s));
    }
    cache_free(&from->c);
}

size_t fs_keep_free(FsKeep *k) {
    size_t peak;
    if (!k) return 0;
    peak = cache_free(&k->c);
    free(k);
    return peak;
}

int fs_listing(const char *dir, const char **names, const unsigned char **is_dir) {
    return fs_listing_stamps(dir, names, is_dir, 0);
}

int fs_listing_stamps(const char *dir, const char **names, const unsigned char **is_dir, const FsStamp **stamps) {
    static char *own_names;
    static unsigned char *own_flags;
    static FsStamp *own_stamps;
    size_t bytes;
    int count;
    if (fs_cached()) {
        const FsDir *d = fs_dir(dir);
        *names = d->names;
        *is_dir = d->is_dir;
        if (stamps) *stamps = d->stamps;
        return d->count;
    }
    free(own_names);
    free(own_flags);
    free(own_stamps);
    own_stamps = 0;
    count = fs_read_dir(dir, &own_names, &own_flags, stamps ? &own_stamps : 0, &bytes);
    *names = own_names;
    *is_dir = own_flags;
    if (stamps) *stamps = own_stamps;
    return count;
}

int fs_stamp(const char *path, FsStamp *out) {
    PlatStat st;
    if (fs_cached()) {
        char dir[PATH_CAP];
        const char *base = path, *p, *name;
        const FsDir *d;
        int i;
        for (p = path; *p; p++) {
            if (*p == '/') base = p + 1;
        }
        if (base != path && (size_t)(base - path) < sizeof(dir)) {
            memcpy(dir, path, (size_t)(base - path - 1));
            dir[base - path - 1] = 0;
            d = fs_dir(dir);
            i = fs_entry(d, base, 1);
            (void)name;
            if (i < 0 || d->is_dir[i]) return 0;
            *out = d->stamps[i];
            return 1;
        }
    }
    if (plat_stat(path, &st) < 0 || st.is_dir) return 0;
    fs_stamp_of(&st, out);
    return 1;
}

/* From the cache: 1 when path is a folder entry of its parent's listing, 0 a file, -1 not known. */
static int fs_cached_is_dir(const char *path) {
    char dir[PATH_CAP];
    const char *base = path, *p;
    const FsDir *d;
    const char *name;
    int i;
    for (p = path; *p; p++) {
        if (*p == '/') base = p + 1;
    }
    if (base == path || (size_t)(base - path) >= sizeof(dir)) return -1;
    memcpy(dir, path, (size_t)(base - path - 1));
    dir[base - path - 1] = 0;
    d = fs_dir(dir);
    (void)name;
    i = fs_entry(d, base, 1);
    return i < 0 ? -1 : d->is_dir[i];
}

/* The whole file of the handle fd (plat_open's or plat_sys_open's; -1 none), closed here: read_file, read_file_disk,
   read_file_plain (plain: from malloc alone). */
static int read_open(int fd, uint8_t **out, size_t *out_size, int plain) {
    int64_t size;
    uint8_t *data;
    if (fd < 0) {
        return 0;
    }
    /* One seek for the size, then a read at offset 0 (one system call less for each of the thousands of files of the
       catalogue's first scan). */
    size = plat_seek(fd, 0, PLAT_SEEK_END);
    if (size <= 0 || size > 80 * 1024 * 1024) {
        plat_close(fd);
        return 0;
    }
    data = malloc((size_t)size + 1);
    /* Refused: asked again through mem_try, which notes the refusal in the log, or, while a track reads its game
       geometry (mem_need), frees what can be given up for it. */
    if (!data && !plain) data = mem_try((size_t)size + 1, "a file (not read)");
    if (!data) {
        plat_close(fd);
        return 0;
    }
    if (plat_pread(fd, data, (size_t)size, 0) != size) {
        free(data);
        plat_close(fd);
        return 0;
    }
    data[size] = 0;
    plat_close(fd);
    *out = data;
    *out_size = (size_t)size;
    return 1;
}

int read_file(const char *path, uint8_t **out, size_t *out_size) {
    const FsDir *kept = kept_file(path);
    if (kept && (*out = malloc(kept->file_size + 1)) != 0) {
        memcpy(*out, kept->file, kept->file_size + 1);
        *out_size = kept->file_size;
        return 1;
    }
    return read_open(plat_open(path, PLAT_O_READ), out, out_size, 0);
}

int fs_keep_file(const char *path) {
    uint8_t *bytes = 0;
    size_t size = 0;
    int fresh;
    FsDir *d;
    if (!g_fs.on || g_fs.file_bytes >= FS_KEEP_FILES_MAX) return 0;
    if (kept_file(path)) return 1;
    if (!read_open(plat_open(path, PLAT_O_READ), &bytes, &size, 1)) return 0;
    d = cache_place(&g_fs, path, &fresh);
    if (!fresh) {
        /* a folder's place: not a file */
        free(bytes);
        return 0;
    }
    d->count = -1;
    d->file = bytes;
    d->file_size = size;
    d->bytes = size + 1;
    g_fs.bytes += size + 1;
    g_fs.file_bytes += size;
    return 1;
}

int read_file_plain(const char *path, uint8_t **out, size_t *out_size) {
    return read_open(plat_open(path, PLAT_O_READ), out, out_size, 1);
}

/* plat_seek, plat_pread and plat_close on a handle of plat_sys_open are the machine's own calls (modfs_open.c). */
int read_file_disk(const char *path, uint8_t **out, size_t *out_size) {
    return read_open(plat_sys_open(path, PLAT_O_READ), out, out_size, 0);
}

void fs_rotate(const char *path, int keep) {
    char from[PATH_CAP], to[320];
    const char *dot = strrchr(path, '.'), *slash = strrchr(path, '/');
    int stem, k;
    if (keep < 1) return;
    if (!dot || (slash && dot < slash)) dot = path + strlen(path);
    stem = (int)(dot - path);
    snprintf(to, sizeof(to), "%.*s_%d%s", stem, path, keep, dot);
    plat_remove(to);
    for (k = keep - 1; k >= 0; k--) {
        if (k) snprintf(from, sizeof(from), "%.*s_%d%s", stem, path, k, dot);
        else str_copy(from, sizeof(from), path);
        snprintf(to, sizeof(to), "%.*s_%d%s", stem, path, k + 1, dot);
        plat_rename(from, to);
    }
}

/* The entry named name in the listing of the folder handle fd (plat_dir_open's or plat_sys_dir_open's; -1 none, else
   closed here), as "dir/<its name as listed>": find_ci, find_ci_disk. plat_dir_read and plat_dir_close on a handle of
   plat_sys_dir_open are the machine's own calls (modfs_open.c). */
static int find_listed(int fd, const char *dir, const char *name, char *out, size_t out_size) {
    PlatDirEntry ent;
    if (fd < 0) {
        return 0;
    }
    if (!name || !name[0]) {
        plat_dir_close(fd);
        return 0;
    }
    while (plat_dir_read(fd, &ent) > 0) {
        if (name_fs_cmp(ent.name, name) == 0) {
            if (strlen(dir) + strlen(ent.name) + 2 < out_size) {
                snprintf(out, out_size, "%s/%s", dir, ent.name);
                plat_dir_close(fd);
                return 1;
            }
        }
    }
    plat_dir_close(fd);
    return 0;
}

int find_ci(const char *dir, const char *name, char *out, size_t out_size) {
    if (fs_cached()) {
        const FsDir *d = fs_dir(dir);
        const char *entry;
        int i;
        if (d->count < 0 || !name || !name[0]) return 0;
        i = fs_entry(d, name, 0);
        if (i >= 0) {
            entry = d->names + d->offs[i];
            if (strlen(dir) + strlen(entry) + 2 < out_size) {
                snprintf(out, out_size, "%s/%s", dir, entry);
                return 1;
            }
        }
        return 0;
    }
    return find_listed(plat_dir_open(dir), dir, name, out, out_size);
}

int find_ci_disk(const char *dir, const char *name, char *out, size_t out_size) {
    return find_listed(plat_sys_dir_open(dir), dir, name, out, out_size);
}

void parent_of(const char *path, char *out, size_t cap) {
    char tmp[PATH_CAP];
    char *slash;
    str_copy(tmp, sizeof(tmp), path);
    slash = strrchr(tmp, '/');
    if (!slash) {
        slash = strrchr(tmp, '\\');
    }
    if (!slash) {
        out[0] = 0;
        return;
    }
    *slash = 0;
    str_copy(out, cap, tmp);
}

/* Resolve a relative game path ("Physics\HDV\x.hdv", "ZR\ZR.mas") from start upward, segment by segment. */
int resolve_from(const char *base, const char *rel, char *out, size_t cap) {
    char cur[320];
    char seg[96];
    const char *p = rel;
    str_copy(cur, sizeof(cur), base);
    while (*p) {
        size_t n = 0;
        while (*p == '\\' || *p == '/') {
            p++;
        }
        while (p[n] && p[n] != '\\' && p[n] != '/' && n + 1 < sizeof(seg)) {
            seg[n] = p[n];
            n++;
        }
        seg[n] = 0;
        p += n;
        if (!seg[0]) {
            break;
        }
        /* "." stays, ".." goes up, as on Windows: RallyWorld's "SearchPath=<TEAMDIR>..\" (a car's folder above its
           team's). A folder listing has no such entries. */
        if (strcmp(seg, ".") == 0) {
            str_copy(out, cap, cur);
            continue;
        }
        if (strcmp(seg, "..") == 0) {
            parent_of(cur, cur, sizeof(cur));
            if (!cur[0]) {
                return 0;
            }
            str_copy(out, cap, cur);
            continue;
        }
        if (!find_ci(cur, seg, out, cap)) {
            return 0;
        }
        str_copy(cur, sizeof(cur), out);
    }
    return 1;
}

int walk_find(const char *start, const char *name, char *out, size_t cap) {
    char dir[PATH_CAP];
    const char *base = name;
    const char *slash;
    int i;
    if (!name || !name[0]) {
        return 0;
    }
    str_copy(dir, sizeof(dir), start);
    for (i = 0; i < 8 && dir[0]; i++) {
        if (resolve_from(dir, name, out, cap)) {
            return 1;
        }
        parent_of(dir, dir, sizeof(dir));
    }
    slash = strrchr(name, '/');
    if (!slash) {
        slash = strrchr(name, '\\');
    }
    if (slash) {
        base = slash + 1;
        str_copy(dir, sizeof(dir), start);
        for (i = 0; i < 8 && dir[0]; i++) {
            if (find_ci(dir, base, out, cap)) {
                return 1;
            }
            parent_of(dir, dir, sizeof(dir));
        }
    }
    return 0;
}

int veh_ref_find(const char *veh_dir, const char *vehicles_abs, const char *name, const char *ext, char *out, size_t cap) {
    char dir[PATH_CAP];
    char want[160];
    size_t floor = vehicles_abs ? strlen(vehicles_abs) : 0;
    int i;
    if (!veh_dir || !veh_dir[0] || !name || !name[0]) {
        return 0;
    }
    str_copy(want, sizeof(want), name);
    if (ext && ext[0] && !strchr(want, '.') && strlen(want) + strlen(ext) + 1 < sizeof(want)) {
        strcat(want, ext);
    }
    /* The VehiclesDir string may end with a separator; the folder itself is the last one tried. */
    while (floor > 1 && (vehicles_abs[floor - 1] == '/' || vehicles_abs[floor - 1] == '\\')) {
        floor--;
    }
    str_copy(dir, sizeof(dir), veh_dir);
    for (i = 0; i < 32 && dir[0]; i++) {
        if (resolve_from(dir, want, out, cap)) {
            PlatStat st;
            int known = fs_cached() ? fs_cached_is_dir(out) : -1;
            if (known == 0 || (known < 0 && plat_stat(out, &st) >= 0 && !st.is_dir)) {
                return 1;
            }
        }
        if (strlen(dir) <= floor) {
            break;
        }
        parent_of(dir, dir, sizeof(dir));
        if (strlen(dir) < floor) {
            break;
        }
    }
    if (cap) {
        out[0] = 0;
    }
    return 0;
}

int dir_list(const char *dir, char **names) {
    int fd;
    PlatDirEntry ent;
    size_t used = 0, cap = 0;
    char *buf = 0;
    int count = 0;
    *names = 0;
    fd = plat_dir_open(dir);
    if (fd < 0) {
        return -1;
    }
    while (plat_dir_read(fd, &ent) > 0) {
        size_t n = strlen(ent.name) + 1;
        if (used + n > cap) {
            size_t grow = cap ? cap * 2 : 1024;
            while (grow < used + n) grow *= 2;
            buf = xrealloc(buf, grow);
            cap = grow;
        }
        memcpy(buf + used, ent.name, n);
        used += n;
        count++;
    }
    plat_dir_close(fd);
    *names = buf;
    return count;
}

static int write_whole(const char *path, const void *data, size_t size) {
    int fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_TRUNC);
    int ok;
    if (fd < 0) {
        return 0;
    }
    ok = plat_write(fd, data, size) == (int)size;
    plat_close(fd);
    return ok;
}

/* Port choice: the file is written whole beside its target, then put in its place. A shorter text never leaves the
   end of the old one behind (rewritten careers in the Vita3K copy kept such tails), and a write cut short leaves the
   old file whole. */
int write_file(const char *path, const void *data, size_t size) {
    char tmp[340];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (!write_whole(tmp, data, size)) {
        plat_remove(tmp);
        return 0;
    }
    plat_remove(path);
    if (plat_rename(tmp, path) >= 0) {
        return 1;
    }
    plat_remove(tmp);
    return write_whole(path, data, size);
}

void make_dirs(const char *path) {
    char tmp[PATH_CAP];
    char *p;
    str_copy(tmp, sizeof(tmp), path);
    for (p = strchr(tmp, '/'); p; p = strchr(p + 1, '/')) {
        *p = 0;
        if (strchr(tmp, '/')) {
            plat_mkdir(tmp);
        }
        *p = '/';
    }
    plat_mkdir(tmp);
}

int fs_open(const char *path) {
    int fd = plat_open(path, PLAT_O_READ);
    return fd < 0 ? 0 : fd + 1;
}

int fs_open_held(const char *path) {
    int fd = plat_open_held(path);
    return fd < 0 ? 0 : fd + 1;
}

int fs_pread(int handle, void *buf, size_t size, uint64_t offset) {
    uint8_t *p = buf;
    /* By pieces of 4 MiB at most: one request the size of a whole texture is no faster and holds the card longer. */
    while (size > 0) {
        size_t n = size > (4u << 20) ? (4u << 20) : size;
        if (handle <= 0 || plat_pread(handle - 1, p, n, offset) != (int)n) return 0;
        p += n;
        offset += n;
        size -= n;
    }
    return 1;
}

void fs_close(int handle) {
    if (handle > 0) plat_close(handle - 1);
}

int fs_space(const char *path, uint64_t *free_bytes, uint64_t *total_bytes) {
    return plat_space(path, free_bytes, total_bytes);
}

int fs_remove(const char *path) {
    return plat_remove(path) >= 0;
}

int fs_append(const char *path, const void *data, size_t size) {
    int fd = plat_open(path, PLAT_O_WRITE | PLAT_O_CREATE | PLAT_O_APPEND);
    int ok;
    if (fd < 0) return 0;
    ok = plat_write(fd, data, size) == (int)size;
    plat_close(fd);
    return ok;
}

const char *path_base(const char *path) {
    const char *base = path, *p;
    if (!path) return "";
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

void path_stem(const char *path, char *out, size_t cap) {
    char *dot;
    str_copy(out, cap, path_base(path));
    dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

const char *path_under(const char *path, const char *root) {
    size_t n = strlen(root), i;
    if (!n) return 0;
    for (i = 0; i < n; i++) {
        char a = path[i], b = root[i];
        if (!a) return 0;
        if (a == '\\') a = '/';
        if (b == '\\') b = '/';
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    if (path[n] != '/' && path[n] != '\\') return 0;
    return path + n + 1;
}

void port_dir_path(char *out, size_t cap, const char *name) {
    snprintf(out, cap, "%s/%s", plat_port_dir(), name);
}

int path_tidy(const char *in, char *out, size_t cap) {
    size_t at = 0;
    const char *p = in;
    if (!cap) return 0;
    out[0] = 0;
    while (*p) {
        const char *s;
        size_t n;
        while (*p == '/' || *p == '\\') p++;
        s = p;
        while (*p && *p != '/' && *p != '\\') p++;
        n = (size_t)(p - s);
        if (n == 0 || (n == 1 && s[0] == '.')) continue;
        if (n == 2 && s[0] == '.' && s[1] == '.') {
            /* the segment before it taken back, with its '/' */
            if (!at) return 0;
            while (at > 0 && out[at - 1] != '/') at--;
            if (at) at--;
            out[at] = 0;
            continue;
        }
        if (at + n + 2 > cap) return 0;
        if (at) out[at++] = '/';
        memcpy(out + at, s, n);
        at += n;
        out[at] = 0;
    }
    return at > 0;
}

void path_forward_slashes(char *path) {
    for (; *path; path++) {
        if (*path == '\\') *path = '/';
    }
}
