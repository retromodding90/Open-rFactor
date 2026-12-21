/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A joining car's reads prepared on a thread of its own (carprep.h). One thread, the jobs in the order put; each run
   with the floating-point state of the main thread when it was put and with the listings and files it was given
   entered (fsutil.h fs_keep_enter). The thread's physics, AI and garage state are made its own at its start: what a
   job reads and sets there is never the main thread's. */
#include "carprep.h"

#include "ai.h"
#include "common.h"
#include "garage.h"
#include "physics.h"
#include "plat.h"

#include <stdlib.h>
#include <string.h>

enum { PREP_WAITING, PREP_RUNNING, PREP_RUN, PREP_GIVEN_UP };

struct CarPrep {
    void (*fn)(void *arg);
    void (*free_arg)(void *arg);
    void *arg;
    FsKeep *keep;
    ThreadState state; /* the main thread's when it was put */
    int stage;         /* PREP_* (read and written atomically) */
    int dropped;       /* given up by its caller while it ran: its thread frees it */
};

static struct {
    Thread thread;
    ThreadMutex lock;
    ThreadSema wake;
    CarPrep **queue;
    int n, cap;
    CarPrep *running;
    int made, started, refused, stop; /* made: the lock and the semaphore, once */
} C;

/* The queue taken, by the thread at the frames' priority while it holds it (plat.h thread_hold_begin). */
static void prep_lock(void) {
    thread_hold_begin();
    thread_mutex_lock(&C.lock);
}

static void prep_unlock(void) {
    thread_mutex_unlock(&C.lock);
    thread_hold_end();
}

static void prep_free(CarPrep *p) {
    if (p->free_arg) p->free_arg(p->arg);
    fs_keep_free(p->keep);
    free(p);
}

/* ---- the thread ---- */

static CarPrep *prep_next(void) {
    CarPrep *p = 0;
    prep_lock();
    if (C.n > 0) {
        p = C.queue[0];
        memmove(C.queue, C.queue + 1, (size_t)(C.n - 1) * sizeof(*C.queue));
        C.n--;
        C.running = p;
        __atomic_store_n(&p->stage, PREP_RUNNING, __ATOMIC_RELEASE);
    }
    prep_unlock();
    return p;
}

static void prep_run(CarPrep *p) {
    int kept;
    thread_state_set(&p->state);
    kept = fs_keep_enter(p->keep);
    p->fn(p->arg);
    if (kept) fs_keep_leave(p->keep);
}

static void prep_main(void *arg) {
    (void)arg;
    /* the state the jobs read and set, this thread's own */
    phys_work_private();
    ai_work_private();
    garage_tables_private();
    for (;;) {
        CarPrep *p;
        thread_sema_wait(&C.wake);
        if (__atomic_load_n(&C.stop, __ATOMIC_ACQUIRE)) break;
        while ((p = prep_next()) != 0) {
            int stage;
            prep_run(p);
            prep_lock();
            stage = __atomic_load_n(&p->stage, __ATOMIC_ACQUIRE);
            C.running = 0;
            if (p->dropped) prep_free(p);
            else if (stage == PREP_RUNNING) __atomic_store_n(&p->stage, PREP_RUN, __ATOMIC_RELEASE);
            prep_unlock();
        }
    }
}

/* ---- the main thread ---- */

int car_prep_able(void) {
    if (C.started) return 1;
    /* the job's state made the thread's own needs a variable per thread (plat.h PLAT_HAS_THREAD_LOCAL) */
    if (C.refused || !PLAT_HAS_THREAD_LOCAL) return 0;
    if (!C.made && (thread_mutex_create(&C.lock, "car prep") != 0 || thread_sema_create(&C.wake, "car prep", 0) != 0)) {
        C.refused = 1;
        return 0;
    }
    C.made = 1;
    if (thread_create_prio(&C.thread, "rfv_carprep", prep_main, 0, THREAD_CORE_ANY, 2 << 20,
                           THREAD_PRIO_BACKGROUND) != 0) {
        C.refused = 1;
        return 0;
    }
    C.started = 1;
    return 1;
}

CarPrep *car_prep_put(void (*fn)(void *arg), void *arg, void (*free_arg)(void *arg), FsKeep *keep) {
    CarPrep *p;
    if (!fn || !car_prep_able() || !(p = calloc(1, sizeof(*p)))) return 0;
    p->fn = fn;
    p->arg = arg;
    p->free_arg = free_arg;
    p->keep = keep;
    thread_state_get(&p->state);
    prep_lock();
    if (!LIST_ROOM(C.queue, C.cap, C.n + 1)) {
        prep_unlock();
        free(p);
        return 0;
    }
    C.queue[C.n++] = p;
    prep_unlock();
    thread_sema_post(&C.wake);
    return p;
}

int car_prep_state(const CarPrep *p) {
    int stage = p ? __atomic_load_n(&p->stage, __ATOMIC_ACQUIRE) : PREP_GIVEN_UP;
    return stage == PREP_RUN ? 1 : stage == PREP_GIVEN_UP ? -1 : 0;
}

void *car_prep_take(CarPrep *p, FsKeep *into) {
    void *arg;
    if (!p || car_prep_state(p) == 0) return 0;
    arg = p->arg;
    if (into && p->keep) fs_keep_take(into, p->keep);
    fs_keep_free(p->keep);
    free(p);
    return arg;
}

void car_prep_drop(CarPrep *p) {
    int i;
    if (!p) return;
    prep_lock();
    if (C.running == p) {
        p->dropped = 1;
        p = 0;
    } else {
        for (i = 0; i < C.n; i++) {
            if (C.queue[i] != p) continue;
            memmove(C.queue + i, C.queue + i + 1, (size_t)(C.n - i - 1) * sizeof(*C.queue));
            C.n--;
            break;
        }
    }
    prep_unlock();
    if (p) prep_free(p);
}

void car_prep_quiet(void) {
    int i, busy;
    if (!C.started) return;
    prep_lock();
    for (i = 0; i < C.n; i++) __atomic_store_n(&C.queue[i]->stage, PREP_GIVEN_UP, __ATOMIC_RELEASE);
    C.n = 0;
    if (C.running) __atomic_store_n(&C.running->stage, PREP_GIVEN_UP, __ATOMIC_RELEASE);
    busy = C.running != 0;
    prep_unlock();
    /* the job running ends on its own (a car's reads: milliseconds); its owner sees it given up */
    while (busy) {
        thread_sleep_us(200);
        prep_lock();
        busy = C.running != 0;
        prep_unlock();
    }
}

void car_prep_stop(void) {
    if (!C.started) return;
    car_prep_quiet();
    __atomic_store_n(&C.stop, 1, __ATOMIC_RELEASE);
    thread_sema_post(&C.wake);
    thread_join(&C.thread);
    free(C.queue);
    C.queue = 0;
    C.cap = 0;
    C.started = 0;
    C.stop = 0;
}
