/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Files read ahead on the load threads (readahead.h; PORTING "Files read ahead on the load threads"). One list of the
   files put, under one lock: the threads take the most urgent file waiting, read it with their own view of its archive
   (mas_index_open, mas_index_extract_plain: malloc only) and leave its bytes in the list; the main thread takes them
   when its reader asks for that file. The memory the files read hold is bounded (plat_read_ahead): past it only
   what a load waits for is read, and a file read for later gives its room to a more urgent one and waits again.
   Thousands of files may be put at once (a crowd of cars): a file is found by its hash (chained buckets), the
   most urgent file waiting and the least urgent file read are the tops of two heaps. */
#include "readahead.h"

#include "common.h"
#include "fsutil.h"
#include "hash.h"
#include "loadlock.h"
#include "mas.h"
#include "modfs.h"
#include "plat.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RA_THREADS_MAX 16
#define RA_GAME_THREADS 2 /* the game's own busy threads (the frame's and the steps'): the readers take the other cores */
#define RA_ARCHIVES 8 /* the archives a thread keeps open */

enum { RA_WAITING, RA_READING, RA_READ, RA_FAILED };
enum { HEAP_WAITING, HEAP_READ }; /* the most urgent waiting first; the least urgent read first */

typedef struct RaFile {
    uint64_t hash, ident;
    char archive[PATH_CAP];
    char member[sizeof(((MasEntry *)0)->name)]; /* "" for a loose file */
    float prio;
    unsigned group, gen;
    uint32_t seq;
    int state, dropped, waited;
    uint8_t *bytes;
    size_t size;
    int at;          /* its place in R.f */
    int heap_at[2];  /* its place in each heap, -1 out of it */
    struct RaFile *chain; /* the next file of its bucket */
} RaFile;

typedef struct RaHeap {
    RaFile **v;
    int n, cap, which;
} RaHeap;

/* What a thread keeps between its files: the archives it opened, the least recently used closed first. */
typedef struct RaOpen {
    MasIndex ix[RA_ARCHIVES];
    unsigned used[RA_ARCHIVES], clock;
} RaOpen;

static struct {
    int on, quit, threads, idle;
    intptr_t owner;
    Thread th[RA_THREADS_MAX];
    ThreadMutex lock;
    ThreadSema work, done;
    RaFile **f;
    int n, cap;
    RaFile **bucket;
    int bucket_cap;
    RaHeap heap[2];
    int reading;
    size_t held, budget;
    unsigned next_group;
    uint32_t seq;
    unsigned put, read, taken, waited, self, dropped, again, failed, put_logged;
    uint64_t taken_bytes, wait_us, read_us;
    ReadaheadNote note;
    void *note_ctx;
    intptr_t note_thread; /* the thread whose loads are noted (readahead_record) */
} R;

/* The threads that load: the one that started the read-ahead and the models' load thread (spin_async.c), one load at a
   time between them; not the readers themselves nor any other. */
static int owner_thread(void) {
    return thread_self_id() == R.owner || load_thread();
}

/* ---- the two heaps (lock held) ---- */

static int heap_before(const RaHeap *h, const RaFile *a, const RaFile *b) {
    if (a->prio != b->prio) return h->which == HEAP_WAITING ? a->prio < b->prio : a->prio > b->prio;
    return a->seq < b->seq;
}

static void heap_set(RaHeap *h, int i, RaFile *f) {
    h->v[i] = f;
    f->heap_at[h->which] = i;
}

static void heap_up(RaHeap *h, int i) {
    RaFile *f = h->v[i];
    while (i > 0 && heap_before(h, f, h->v[(i - 1) / 2])) {
        heap_set(h, i, h->v[(i - 1) / 2]);
        i = (i - 1) / 2;
    }
    heap_set(h, i, f);
}

static void heap_down(RaHeap *h, int i) {
    RaFile *f = h->v[i];
    for (;;) {
        int c = 2 * i + 1;
        if (c >= h->n) break;
        if (c + 1 < h->n && heap_before(h, h->v[c + 1], h->v[c])) c++;
        if (!heap_before(h, h->v[c], f)) break;
        heap_set(h, i, h->v[c]);
        i = c;
    }
    heap_set(h, i, f);
}

static int heap_add(RaHeap *h, RaFile *f) {
    if (!LIST_ROOM(h->v, h->cap, h->n + 1)) return 0;
    heap_set(h, h->n++, f);
    heap_up(h, h->n - 1);
    return 1;
}

static void heap_remove(RaHeap *h, RaFile *f) {
    int i = f->heap_at[h->which];
    RaFile *last;
    if (i < 0) return;
    f->heap_at[h->which] = -1;
    last = h->v[--h->n];
    if (i == h->n) return;
    heap_set(h, i, last);
    heap_up(h, i);
    heap_down(h, last->heap_at[h->which]);
}

/* Its priority changed: its place in the heap it is in. */
static void heap_fix(RaHeap *h, RaFile *f) {
    int i = f->heap_at[h->which];
    if (i < 0) return;
    heap_up(h, i);
    heap_down(h, f->heap_at[h->which]);
}

/* ---- the list and its buckets (lock held) ---- */

static uint64_t file_hash(const char *archive, uint64_t ident, const char *member) {
    return ((uint64_t)fnv1a32_text(archive) << 32 | fnv1a32_text(member)) ^ ident;
}

static RaFile **file_bucket(uint64_t hash) {
    return &R.bucket[hash64_words(&hash, sizeof(hash)) & (uint64_t)(R.bucket_cap - 1)];
}

/* The buckets made again for a list of n files (as many buckets as files at least). */
static int buckets_room(int n) {
    RaFile **old = R.bucket;
    int cap = R.bucket_cap, i;
    if (n <= cap) return 1;
    while (cap < n) cap = cap ? 2 * cap : 1024;
    R.bucket = calloc((size_t)cap, sizeof(*R.bucket));
    if (!R.bucket) {
        R.bucket = old;
        return 0;
    }
    R.bucket_cap = cap;
    free(old);
    for (i = 0; i < R.n; i++) {
        RaFile **b = file_bucket(R.f[i]->hash);
        R.f[i]->chain = *b;
        *b = R.f[i];
    }
    return 1;
}

static RaFile *find_file(const char *archive, uint64_t ident, const char *member) {
    uint64_t h = file_hash(archive, ident, member);
    RaFile *f;
    if (!R.bucket) return 0;
    for (f = *file_bucket(h); f; f = f->chain) {
        if (f->hash != h || f->ident != ident) continue;
        if (strcmp(f->member, member) == 0 && strcmp(f->archive, archive) == 0) return f;
    }
    return 0;
}

/* The file out of the list, its bytes freed. */
static void drop_file(RaFile *f) {
    RaFile **b = file_bucket(f->hash);
    while (*b != f) b = &(*b)->chain;
    *b = f->chain;
    heap_remove(&R.heap[HEAP_WAITING], f);
    heap_remove(&R.heap[HEAP_READ], f);
    if (f->state == RA_READ) R.held -= f->size;
    R.f[f->at] = R.f[--R.n];
    R.f[f->at]->at = f->at;
    free(f->bytes);
    free(f);
}

/* The threads that found the memory full wake again. */
static void wake_idle(void) {
    while (R.idle > 0) {
        R.idle--;
        thread_sema_post(&R.work);
    }
}

/* With the memory full, the files read for later than `prio` give their room, the least urgent first: they wait to be
   read again. */
static void make_room(float prio) {
    while (R.held >= R.budget) {
        RaFile *worst = R.heap[HEAP_READ].n > 0 ? R.heap[HEAP_READ].v[0] : 0;
        if (!worst || worst->prio <= prio) return;
        heap_remove(&R.heap[HEAP_READ], worst);
        R.held -= worst->size;
        free(worst->bytes);
        worst->bytes = 0;
        worst->size = 0;
        worst->state = RA_WAITING;
        heap_add(&R.heap[HEAP_WAITING], worst);
        R.again++;
    }
}

/* The next file to read, out of its heap: the most urgent waiting, the first put among equals; past the memory only
   what a load waits for. */
static RaFile *next_file(void) {
    RaFile *best = R.heap[HEAP_WAITING].n > 0 ? R.heap[HEAP_WAITING].v[0] : 0;
    if (!best) return 0;
    make_room(best->prio);
    if (best->prio > READAHEAD_NOW && R.held >= R.budget) {
        R.idle++;
        return 0;
    }
    heap_remove(&R.heap[HEAP_WAITING], best);
    return best;
}

static MasIndex *open_archive(RaOpen *o, const char *path) {
    int i, old = 0;
    for (i = 0; i < RA_ARCHIVES; i++) {
        if (o->ix[i].entries && strcmp(o->ix[i].path, path) == 0) {
            o->used[i] = ++o->clock;
            return &o->ix[i];
        }
        if (o->used[i] < o->used[old]) old = i;
    }
    mas_index_free(&o->ix[old]);
    o->used[old] = ++o->clock;
    if (mas_index_open(&o->ix[old], path)) return &o->ix[old];
    mas_index_free(&o->ix[old]);
    return 0;
}

/* The file's bytes as its asker's reader would give them: a member of the same archive (the same file: its identity)
   extracted by mas.c, or a loose file read whole by fsutil.c. */
static uint8_t *read_one(RaOpen *o, const RaFile *f, size_t *size) {
    uint8_t *bytes = 0;
    MasIndex *ix;
    if (!f->member[0]) return read_file_plain(f->archive, &bytes, size) ? bytes : 0;
    ix = open_archive(o, f->archive);
    if (!ix || ix->ident != f->ident || !mas_index_extract_plain(ix, f->member, &bytes, size)) return 0;
    return bytes;
}

/* The read-ahead's lists taken, by its threads at the frames' priority while they hold them (plat.h
   thread_hold_begin). */
static void ahead_lock(void) {
    thread_hold_begin();
    thread_mutex_lock(&R.lock);
}

static void ahead_unlock(void) {
    thread_mutex_unlock(&R.lock);
    thread_hold_end();
}

static void reader_loop(void *arg) {
    RaOpen *o = calloc(1, sizeof(*o));
    int i;
    (void)arg;
    for (;;) {
        RaFile *f;
        uint8_t *bytes;
        size_t size = 0;
        uint64_t t0;
        thread_sema_wait(&R.work);
        ahead_lock();
        if (R.quit) {
            ahead_unlock();
            break;
        }
        f = o ? next_file() : 0;
        if (f) {
            f->state = RA_READING;
            R.reading++;
        }
        ahead_unlock();
        if (!f) continue;
        /* Its name, archive and identity never change once put: read without the lock. */
        t0 = thread_now_us();
        bytes = read_one(o, f, &size);
        ahead_lock();
        R.read_us += thread_now_us() - t0;
        R.reading--;
        if (f->dropped) {
            free(bytes);
            f->state = RA_FAILED;
            drop_file(f);
        } else {
            f->bytes = bytes;
            f->size = bytes ? size : 0;
            f->state = bytes ? RA_READ : RA_FAILED;
            if (bytes) {
                R.held += size;
                R.read++;
                heap_add(&R.heap[HEAP_READ], f);
            }
            if (f->waited) thread_sema_post(&R.done);
        }
        ahead_unlock();
    }
    for (i = 0; o && i < RA_ARCHIVES; i++) mas_index_free(&o->ix[i]);
    free(o);
}

/* The machine's threads (plat_read_ahead: < 0 the logical cores but the game's own, one at least) and memory, MiB;
   RA_THREADS_MAX threads at most (a disk serves no more at once). */
static void limits(int *threads, int *mib) {
    plat_read_ahead(threads, mib);
    if (*threads < 0) {
        *threads = thread_core_count() - RA_GAME_THREADS;
        if (*threads < 1) *threads = 1;
    }
    if (*threads > RA_THREADS_MAX) *threads = RA_THREADS_MAX;
    if (*mib < 0) *mib = 0;
}

int readahead_start(void) {
    int want, mib, k;
    if (R.on || R.owner) return R.on;
    R.owner = thread_self_id();
    limits(&want, &mib);
    R.budget = (size_t)mib << 20;
    R.heap[HEAP_WAITING].which = HEAP_WAITING;
    R.heap[HEAP_READ].which = HEAP_READ;
    if (want <= 0 || R.budget == 0) return 0;
    if (thread_mutex_create(&R.lock, "readahead") != 0 || thread_sema_create(&R.work, "readahead", 0) != 0 ||
        thread_sema_create(&R.done, "readahead done", 0) != 0) {
        return 0;
    }
    for (k = 0; k < want; k++) {
        int failed = thread_create_prio(&R.th[k], "readahead", reader_loop, 0, THREAD_CORE_ANY, 256 * 1024,
                                        THREAD_PRIO_BACKGROUND);
        if (failed) break;
        R.threads++;
    }
    R.on = R.threads > 0;
    return R.on;
}

void readahead_stop(void) {
    int k;
    if (!R.on) return;
    ahead_lock();
    R.quit = 1;
    ahead_unlock();
    for (k = 0; k < R.threads; k++) thread_sema_post(&R.work);
    for (k = 0; k < R.threads; k++) thread_join(&R.th[k]);
    while (R.n > 0) drop_file(R.f[R.n - 1]);
    free(R.f);
    free(R.bucket);
    free(R.heap[HEAP_WAITING].v);
    free(R.heap[HEAP_READ].v);
    R.f = 0;
    R.bucket = 0;
    R.heap[HEAP_WAITING].v = R.heap[HEAP_READ].v = 0;
    R.cap = R.bucket_cap = R.heap[HEAP_WAITING].cap = R.heap[HEAP_READ].cap = 0;
    thread_sema_free(&R.work);
    thread_sema_free(&R.done);
    thread_mutex_free(&R.lock);
    R.on = 0;
    R.threads = 0;
}

void readahead_put(const char *archive, uint64_t ident, const char *member, float prio, unsigned group) {
    RaFile *f;
    if (!R.on || !archive || !archive[0] || strlen(archive) >= sizeof(f->archive)) return;
    if (!member) member = "";
    if (strlen(member) >= sizeof(f->member)) return;
    ahead_lock();
    f = find_file(archive, ident, member);
    if (f && f->dropped) {
        /* let go while it was being read, and wanted again: its new asker has it */
        f->dropped = 0;
        f->prio = prio;
        f->group = group;
        ahead_unlock();
        return;
    }
    if (f) {
        /* put again: the more urgent asker has it (its group lets it go) */
        if (prio < f->prio) {
            f->prio = prio;
            f->group = group;
            heap_fix(&R.heap[HEAP_WAITING], f);
            heap_fix(&R.heap[HEAP_READ], f);
        }
        ahead_unlock();
        return;
    }
    f = LIST_ROOM(R.f, R.cap, R.n + 1) && buckets_room(R.n + 1) ? calloc(1, sizeof(*f)) : 0;
    if (!f) {
        ahead_unlock();
        return;
    }
    str_copy(f->archive, sizeof(f->archive), archive);
    str_copy(f->member, sizeof(f->member), member);
    f->ident = ident;
    f->hash = file_hash(archive, ident, member);
    f->prio = prio;
    f->group = group;
    f->gen = modfs_generation();
    f->seq = R.seq++;
    f->state = RA_WAITING;
    f->heap_at[HEAP_WAITING] = f->heap_at[HEAP_READ] = -1;
    if (!heap_add(&R.heap[HEAP_WAITING], f)) {
        free(f);
        ahead_unlock();
        return;
    }
    f->at = R.n;
    R.f[R.n++] = f;
    f->chain = *file_bucket(f->hash);
    *file_bucket(f->hash) = f;
    R.put++;
    ahead_unlock();
    thread_sema_post(&R.work);
}

uint8_t *readahead_take(const char *archive, uint64_t ident, const char *member, size_t *size) {
    uint8_t *bytes = 0;
    RaFile *f;
    if (!R.on || !archive || !owner_thread()) return 0;
    if (!member) member = "";
    ahead_lock();
    f = find_file(archive, ident, member);
    if (!f) {
        ahead_unlock();
        return 0;
    }
    if (f->state == RA_WAITING) {
        /* not begun: the asker reads it now, as it would have */
        R.self++;
        drop_file(f);
        ahead_unlock();
        return 0;
    }
    if (f->state == RA_READING) {
        uint64_t t0 = thread_now_us();
        /* asked for: kept when it is read, even if its group was let go (its reader would free it) */
        f->dropped = 0;
        f->waited = 1;
        R.waited++;
        while (f->state == RA_READING) {
            ahead_unlock();
            thread_sema_wait(&R.done);
            ahead_lock();
        }
        R.wait_us += thread_now_us() - t0;
    }
    /* Only its asker takes it out of the list (a file being read is never dropped by another). Read before a change of
       the mounted archives: not the file the path gives now. */
    if (f->state == RA_READ && f->gen == modfs_generation()) {
        bytes = f->bytes;
        *size = f->size;
        R.held -= f->size;
        f->bytes = 0;
        f->size = 0;
        f->state = RA_FAILED;
        R.taken++;
        R.taken_bytes += *size;
    } else {
        R.failed++;
    }
    drop_file(f);
    wake_idle();
    ahead_unlock();
    return bytes;
}

int readahead_read_file(const char *path, uint8_t **out, size_t *size) {
    uint8_t *bytes = readahead_take(path, 0, 0, size);
    if (bytes) {
        *out = bytes;
    } else if (!read_file(path, out, size)) {
        return 0;
    }
    readahead_note(path, 0, 0);
    return 1;
}

unsigned readahead_group(void) {
    if (++R.next_group == 0) ++R.next_group;
    return R.next_group;
}

int readahead_left(unsigned group) {
    int i, left = 0;
    if (!R.on || !group) return 0;
    ahead_lock();
    for (i = 0; i < R.n; i++) {
        const RaFile *f = R.f[i];
        left += f->group == group && (f->state == RA_WAITING || f->state == RA_READING);
    }
    ahead_unlock();
    return left;
}

void readahead_cancel(unsigned group) {
    int i;
    if (!R.on || !group) return;
    ahead_lock();
    for (i = R.n - 1; i >= 0; i--) {
        RaFile *f = R.f[i];
        if (f->group != group) continue;
        if (f->state == RA_READING) {
            f->dropped = 1;
            continue;
        }
        if (f->state == RA_READ || f->state == RA_WAITING) R.dropped++;
        drop_file(f);
    }
    wake_idle();
    ahead_unlock();
}

void readahead_record(ReadaheadNote fn, void *ctx) {
    R.note = fn;
    R.note_ctx = ctx;
    R.note_thread = thread_self_id();
}

void readahead_note(const char *archive, uint64_t ident, const char *member) {
    /* (a file the other loading thread reads meanwhile is not this load's) */
    if (R.on && R.note && thread_self_id() == R.note_thread) R.note(R.note_ctx, archive, ident, member ? member : "");
}

int readahead_take_line(char *out, size_t cap) {
    int busy;
    if (!R.on) return 0;
    ahead_lock();
    busy = R.heap[HEAP_WAITING].n > 0 || R.reading > 0 || R.put == R.put_logged;
    if (!busy) R.put_logged = R.put;
    ahead_unlock();
    if (busy) return 0;
    readahead_line(out, cap);
    return 1;
}

void readahead_line(char *out, size_t cap) {
    if (!R.on) {
        int threads, mib;
        limits(&threads, &mib);
        snprintf(out, cap, "readahead: off (%d threads, %d MiB)", threads, mib);
        return;
    }
    ahead_lock();
    snprintf(out, cap,
             "readahead: %d threads; %u files put, %u read ahead in %.0f ms of the threads, %u taken (%.1f MiB; %u "
             "waited for, %.0f ms), %u read by their asker, %u let go, %u read again for want of room, %u not read; "
             "%.1f MiB held (%.0f MiB at most)",
             R.threads, R.put, R.read, R.read_us / 1000.0, R.taken, R.taken_bytes / 1048576.0, R.waited,
             R.wait_us / 1000.0, R.self, R.dropped, R.again, R.failed, R.held / 1048576.0, R.budget / 1048576.0);
    ahead_unlock();
}
