/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A car's files read ahead (carwarm.h). One thread, the cars in the order put; each car's files read with listings of
   its own kept meanwhile (fsutil.h fs_keep_enter), handed with it to the main thread. The names are found as the game
   finds them closely enough to read the same files (a name from the file's folder upward, walk_find): a file missed
   here is only read later, on the main thread, as before. */
#include "carwarm.h"

#include "common.h"
#include "modfs.h"
#include "plat.h"
#include "vehline.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { WARM_WAITING, WARM_READING, WARM_READ };

struct CarWarm {
    char path[PATH_CAP];
    unsigned what;
    unsigned gen;  /* modfs_generation() when it was put */
    FsKeep *keep;  /* the listings read for it */
    int state;     /* WARM_* (read and written atomically) */
    int dropped;   /* given up while it was read: its thread frees it */
};

static struct {
    Thread thread;
    ThreadMutex lock;
    ThreadSema wake;
    CarWarm **queue;
    int n, cap;
    int made, started, refused, stop; /* made: the lock and the semaphore, once */
} W;

/* The queue taken, by the thread at the frames' priority while it holds it (plat.h thread_hold_begin). */
static void warm_lock(void) {
    thread_hold_begin();
    thread_mutex_lock(&W.lock);
}

static void warm_unlock(void) {
    thread_mutex_unlock(&W.lock);
    thread_hold_end();
}

static void warm_free(CarWarm *w) {
    fs_keep_free(w->keep);
    free(w);
}

/* ---- the thread ---- */

/* A file read: its bytes kept for the main thread (fs_keep_file: the files its reads take), or only brought into the
   system's memory (and, an archive's, into the mods' cache: a model's GEN, which the load thread reads). */
static void read_through(const char *path, int keep) {
    uint8_t *bytes = 0;
    size_t size = 0;
    if (keep && fs_keep_file(path)) return;
    if (read_file(path, &bytes, &size)) free(bytes);
}

/* The file a value names, found from the folder upward (ext added to a name without one), read. */
static void read_named(const char *dir, const char *value, const char *ext, int keep) {
    char name[PATH_CAP], path[PATH_CAP];
    if (!value[0]) return;
    str_copy(name, sizeof(name), value);
    if (ext && !strchr(name, '.') && strlen(name) + strlen(ext) < sizeof(name)) strcat(name, ext);
    if (walk_find(dir, name, path, sizeof(path))) read_through(path, keep);
}

/* The keys of a text naming files (each key's first line), read. */
typedef struct NamedKey {
    const char *key, *ext, *none; /* none: the name taken when the text names none */
    int keep;                     /* its bytes kept for the main thread */
} NamedKey;

static void read_named_keys(const char *path, const NamedKey *keys, int n, char *hdv, size_t hcap) {
    char dir[PATH_CAP], line[512], value[PATH_CAP];
    uint8_t *text = 0;
    size_t size = 0;
    const char *cursor;
    int i;
    if (hcap) hdv[0] = 0;
    fs_keep_file(path);
    if (!read_file(path, &text, &size)) return;
    parent_of(path, dir, sizeof(dir));
    for (i = 0; i < n; i++) {
        value[0] = 0;
        for (cursor = (const char *)text; *cursor && !value[0];) {
            cursor = next_line(cursor, line, sizeof(line));
            if (!comment_line(line)) veh_key(line, keys[i].key, value, sizeof(value));
        }
        if (!value[0] && keys[i].none) str_copy(value, sizeof(value), keys[i].none);
        if (hcap && strcasecmp(keys[i].key, "HDVehicle") == 0 && value[0]) {
            /* the HDV's own names read after it */
            char name[PATH_CAP];
            str_copy(name, sizeof(name), value);
            if (!strchr(name, '.') && strlen(name) + 4 < sizeof(name)) strcat(name, ".hdv");
            if (!walk_find(dir, name, hdv, hcap)) hdv[0] = 0;
            continue;
        }
        read_named(dir, value, keys[i].ext, keys[i].keep);
    }
    free(text);
}

/* The talent's files (every .rcd of the game's Talent folder, found from the car's folder upward), kept: a car added
   to a session reads them all again for the whole field (ai_field.c add_car). */
static void read_talents(const char *dir) {
    char folder[PATH_CAP], path[PATH_CAP];
    PlatDirEntry ent;
    int fd;
    if (!walk_find(dir, "Talent", folder, sizeof(folder)) && !walk_find(dir, "GameData/Talent", folder, sizeof(folder)))
        return;
    if ((fd = plat_dir_open(folder)) < 0) return;
    while (plat_dir_read(fd, &ent) > 0) {
        if (ent.st.is_dir || !str_has_ext(ent.name, ".rcd")) continue;
        if (find_ci(folder, ent.name, path, sizeof(path))) fs_keep_file(path);
    }
    plat_dir_close(fd);
}

static void read_car(CarWarm *w) {
    static const NamedKey k_veh[] = {{"Graphics", ".gen", 0, 0},    {"Upgrades", ".ini", 0, 1},
                                     {"Cockpit", ".ini", 0, 1},     {"Cameras", ".cam", "default.cam", 1},
                                     {"HDVehicle", ".hdv", 0, 1}};
    static const NamedKey k_hdv[] = {{"GearFile", ".ini", 0, 1},          {"DamageFile", ".ini", 0, 1},
                                     {"PhysicalModelFile", ".ini", 0, 1}, {"Normal", ".ini", 0, 1},
                                     {"TireBrand", ".tbc", 0, 1}};
    char dir[PATH_CAP], hdv[PATH_CAP];
    int physics = (w->what & CARWARM_PHYSICS) != 0;
    if (!fs_keep_enter(w->keep)) return;
    parent_of(w->path, dir, sizeof(dir));
    read_named_keys(w->path, k_veh, physics ? 5 : 4, hdv, physics ? sizeof(hdv) : 0);
    read_named(dir, "Config.ini", 0, 1);
    if (physics && hdv[0]) read_named_keys(hdv, k_hdv, 5, 0, 0);
    if (physics) read_talents(dir);
    fs_keep_leave(w->keep);
}

static CarWarm *warm_next(void) {
    CarWarm *w = 0;
    warm_lock();
    if (W.n > 0) {
        w = W.queue[0];
        memmove(W.queue, W.queue + 1, (size_t)(W.n - 1) * sizeof(*W.queue));
        W.n--;
        __atomic_store_n(&w->state, WARM_READING, __ATOMIC_RELEASE);
    }
    warm_unlock();
    return w;
}

static void warm_main(void *arg) {
    (void)arg;
    for (;;) {
        CarWarm *w;
        thread_sema_wait(&W.wake);
        if (__atomic_load_n(&W.stop, __ATOMIC_ACQUIRE)) break;
        while ((w = warm_next()) != 0) {
            read_car(w);
            warm_lock();
            if (w->dropped) warm_free(w);
            else __atomic_store_n(&w->state, WARM_READ, __ATOMIC_RELEASE);
            warm_unlock();
        }
    }
}

/* ---- the main thread ---- */

static int warm_ready_thread(void) {
    if (W.started) return 1;
    if (W.refused) return 0;
    if (!W.made && (thread_mutex_create(&W.lock, "car warm") != 0 || thread_sema_create(&W.wake, "car warm", 0) != 0)) {
        W.refused = 1;
        return 0;
    }
    W.made = 1;
    if (thread_create_prio(&W.thread, "rfv_carfiles", warm_main, 0, THREAD_CORE_ANY, 256 * 1024,
                           THREAD_PRIO_BACKGROUND) != 0) {
        W.refused = 1;
        return 0;
    }
    W.started = 1;
    return 1;
}

CarWarm *car_warm_put(const char *veh_path, unsigned what) {
    CarWarm *w;
    if (!veh_path || !veh_path[0] || !warm_ready_thread()) return 0;
    if (!(w = calloc(1, sizeof(*w))) || !(w->keep = fs_keep_new())) {
        free(w);
        return 0;
    }
    str_copy(w->path, sizeof(w->path), veh_path);
    w->what = what;
    w->gen = modfs_generation();
    warm_lock();
    if (!LIST_ROOM(W.queue, W.cap, W.n + 1)) {
        warm_unlock();
        warm_free(w);
        return 0;
    }
    W.queue[W.n++] = w;
    warm_unlock();
    thread_sema_post(&W.wake);
    return w;
}

int car_warm_ready(const CarWarm *w) {
    return w && __atomic_load_n(&w->state, __ATOMIC_ACQUIRE) == WARM_READ;
}

void car_warm_take(CarWarm *w, FsKeep *into) {
    if (!w) return;
    if (!car_warm_ready(w)) {
        car_warm_drop(w);
        return;
    }
    if (w->gen == modfs_generation()) fs_keep_take(into, w->keep);
    warm_free(w);
}

void car_warm_drop(CarWarm *w) {
    int i;
    if (!w) return;
    warm_lock();
    if (__atomic_load_n(&w->state, __ATOMIC_ACQUIRE) == WARM_READING) {
        w->dropped = 1;
        w = 0;
    } else {
        for (i = 0; i < W.n; i++) {
            if (W.queue[i] != w) continue;
            memmove(W.queue + i, W.queue + i + 1, (size_t)(W.n - i - 1) * sizeof(*W.queue));
            W.n--;
            break;
        }
    }
    warm_unlock();
    if (w) warm_free(w);
}

void car_warm_stop(void) {
    if (!W.started) return;
    __atomic_store_n(&W.stop, 1, __ATOMIC_RELEASE);
    thread_sema_post(&W.wake);
    thread_join(&W.thread);
    while (W.n > 0) warm_free(W.queue[--W.n]);
    free(W.queue);
    W.queue = 0;
    W.cap = 0;
    W.started = 0;
    W.stop = 0;
}
