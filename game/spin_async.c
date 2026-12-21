/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The opponents' models made on a thread of their own while the frames go on (spin.h spin_body_ask; PORTING "Models
   loaded without holding a frame"). The main thread reads what a model's load needs of the game's own state, in steps
   between the frames (spin_load.c body_ask_step: under a millisecond each, so that no frame is held for them; the
   asker gets its answer at a later call), and holds a body for it; the load thread makes the model into a
   model of its own (the load's state is one copy per thread: plat.h PLAT_THREAD_LOCAL), its uploads on the GPU's load
   queue (gfx.h gfx_load_flush); the main thread puts the model in its body between two frames, one a frame. One model
   is made at a time, on the load thread or on the main thread (async_loads_hold): what a load alone touches needs no
   lock, what the frames share with it is behind the locks of loadlock.h, and what only the main thread may touch (the
   physics' and the cameras' files, the track's texture table) is read there. */

#include "spin.h"
#include "common.h"
#include "scalar.h"
#include "soft.h"
#include "vec3.h"

#include "carprep.h"
#include "carwarm.h"
#include "cockpit.h"
#include "d3dxdxt.h"
#include "glview.h"
#include "gfx.h"
#include "gmt.h"
#include "loadlock.h"
#include "matreg.h"
#include "modfs.h"
#include "occl.h"
#include "omni.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "rainfx.h"
#include "rearview.h"
#include "scenetex.h"
#include "shaders.h"
#include "shadows.h"
#include "texanim.h"
#include "track.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "spin_internal.h"

/* A model asked for: its ask, the body held for it (g_models[slot] is `place`, asked, until the model is put there),
   the model the load thread makes, and whether it has a race model. */
typedef struct BodyJob {
    BodyAsk ask;
    int slot;
    SpinModel *place;
    SpinModel *made;
    int ok;
    unsigned ticket; /* what it asked of the GPU (gfx_load_flush): the model is put in its body once that is done */
    int done;        /* the load thread is through with it (read and written atomically) */
} BodyJob;

/* The main thread's time a frame on the GPU's part of the models made on the load thread (gfx_load_pump): one piece at
   least, then pieces while under this time; under a loading screen (no frame of the game to keep), more. */
#define LOAD_PUMP_US 1000u
#define LOAD_PUMP_LOADING_US 8000u
/* The main thread's time a frame on the asks' reads (asks_advance): one step at least, then steps while under it (a
   step takes 0.1 to 1 ms: a VEH, its GEN found in the mod's folders, its levels, its cockpit, its eye). */
#define ASK_STEPS_US 500u

/* The parts of the main thread's time a frame on the models (the "prof models:" line). */
enum { PART_FREES, PART_LOG, PART_CALLS, PART_NAMES, PART_GPU, PART_INSTALL, PART_ASKS, PARTS };
static const char *const k_part_name[PARTS] = {"frees", "log lines", "calls", "track names", "GPU", "installs", "asks"};
static const char *const k_step_name[ASK_STEPS] = {"GEN", "upgrades", "levels", "cockpit", "eye"};

static struct {
    Thread thread;
    ThreadSema wake;   /* a job asked, a hold let go of, or the end */
    ThreadMutex lock;  /* the jobs' list and the hold */
    BodyJob **job;     /* in their order; [0, next) taken by the load thread */
    int njob, cap, next;
    int started, refused, stop;
    int busy;          /* the load thread is making a model (atomic) */
    int hold;          /* the main thread loads a model itself: the load thread takes none meanwhile */
    unsigned made, installed, dropped; /* the counts, for the log */
    uint64_t install_us, install_most_us;
    /* the main thread's time on them a frame since the last "prof models:" line, by part, and the longest step of
       an ask's reads by its kind, for the log */
    uint64_t part_us[PARTS], part_most_us[PARTS], frame_most_us, step_most_us[ASK_STEPS];
    unsigned frames;
    SpinModel **late; /* the places of the bodies filled at the last frame, freed at the next (late_free) */
    int nlate, late_cap;
    /* the folders' listings the asks' steps read, kept from one step to the next (fsutil.h fs_keep_enter) while the
       mounted archives stay the same (keep_gen), freed after ANSWER_FRAMES frames without a step */
    FsKeep *keep;
    unsigned keep_gen, keep_idle;
} A;

/* The jobs' list taken, by the load thread at the frames' priority while it holds it (plat.h thread_hold_begin). */
static void loader_lock(void) {
    thread_hold_begin();
    thread_mutex_lock(&A.lock);
}

static void loader_unlock(void) {
    thread_mutex_unlock(&A.lock);
    thread_hold_end();
}

/* ---- the load thread ---- */

static BodyJob *job_take(void) {
    BodyJob *j = 0;
    loader_lock();
    if (!A.hold && A.next < A.njob) {
        j = A.job[A.next++];
        __atomic_store_n(&A.busy, 1, __ATOMIC_RELEASE);
    }
    loader_unlock();
    return j;
}

static void loader_main(void *arg) {
    (void)arg;
    load_thread_mark();
    /* an opponent's instruments never fall back on the player's set on this thread (cockpit.c) */
    cockpit_set_use(0);
    gfx_load_thread_begin();
    for (;;) {
        BodyJob *j;
        thread_sema_wait(&A.wake);
        if (__atomic_load_n(&A.stop, __ATOMIC_ACQUIRE)) break;
        while ((j = job_take()) != 0) {
            /* the main thread's floating-point state and random word: the model's measures computed as there */
            thread_state_set(&j->ask.state);
            j->ok = body_fill(&j->ask, j->made, j->slot);
            if (j->ok && j->ask.paint[0]) {
                g_m = j->made;
                livery_warm(j->ask.paint_dir, j->ask.paint, j->ask.event);
            }
            /* its images and buffers made by the main thread before it may draw it */
            j->ticket = gfx_load_flush();
            __atomic_store_n(&j->done, 1, __ATOMIC_RELEASE);
            __atomic_store_n(&A.busy, 0, __ATOMIC_RELEASE);
        }
    }
    gfx_load_thread_end();
}

static void calls_serve_timed(void);

/* The load thread started at the first ask (its locks and the DXT encoder's tables made before). */
static int loader_ready(void) {
    if (A.started) return 1;
    if (A.refused || !plat_async_loads()) return 0;
    load_locks_make();
    if (thread_mutex_create(&A.lock, "spin async") != 0 || thread_sema_create(&A.wake, "spin async", 0) != 0 ||
        !gfx_load_able()) {
        A.refused = 1;
        glview_log("spin: models load on the main thread (no load thread: its locks or the GPU's load queue)");
        return 0;
    }
    /* the machine's DXT rounding checked once, here (d3dxdxt.c: its first call decides) */
    d3dx_dxt_machine();
    if (thread_create_prio(&A.thread, "rfv_models", loader_main, 0, THREAD_CORE_ANY, 1 << 20, THREAD_PRIO_BACKGROUND) != 0) {
        A.refused = 1;
        glview_log("spin: models load on the main thread (the load thread could not start)");
        return 0;
    }
    A.started = 1;
    glview_set_frame_begun(calls_serve_timed);
    glview_log("spin: opponent models asked for load on their own thread (AsyncLoads)");
    return 1;
}

/* ---- the main thread ---- */

/* A model made but never put in its body (the body dropped meanwhile, or no race model): given back here. */
static void made_free(BodyJob *j) {
    if (!j->made) return;
    body_model_free(j->made);
    j->made = 0;
}

/* The model put in its body: its place given back, its textures' descriptors written, the main thread's lists of
   instances room for it. */
static void install(BodyJob *j) {
    uint64_t t0 = thread_now_us();
    int held = j->slot >= 1 && j->slot <= g_body_slots && g_models[j->slot] == j->place;
    if (held && j->ok) {
        g_models[j->slot] = j->made;
        j->made = 0;
        g_m = g_models[j->slot];
        inst_scratch_room(g_inst_count);
        use_player();
        A.installed++;
    } else {
        if (held) g_models[j->slot] = 0;
        made_free(j);
        A.dropped += held ? 0u : 1u;
    }
    /* (the place is the job's: a body dropped meanwhile let go of it without freeing it, free_body). Freed at the next
       frame: a step on the simulation's thread that read the body just before may still look at it. */
    if (LIST_ROOM(A.late, A.late_cap, A.nlate + 1)) A.late[A.nlate++] = j->place;
    else free(j->place);
    j->place = 0;
    body_after(j->slot, held && j->ok);
    t0 = thread_now_us() - t0;
    A.install_us += t0;
    if (t0 > A.install_most_us) A.install_most_us = t0;
}

/* The first job made and on the GPU, taken off the list (0 none yet). */
static BodyJob *job_made(void) {
    BodyJob *j = 0;
    loader_lock();
    if (A.next > 0 && __atomic_load_n(&A.job[0]->done, __ATOMIC_ACQUIRE) && gfx_load_done(A.job[0]->ticket)) {
        j = A.job[0];
        memmove(A.job, A.job + 1, (size_t)(A.njob - 1) * sizeof(*A.job));
        A.njob--;
        A.next--;
    }
    loader_unlock();
    return j;
}

static void job_free(BodyJob *j) {
    free(j->ask.cockpit);
    free(j);
}

/* The places of the bodies filled before this frame given back. */
static void late_free(void) {
    while (A.nlate > 0) free(A.late[--A.nlate]);
}

static void asks_advance(unsigned budget_us);
static void asks_cancel(void);

static uint64_t part_end(int part, uint64_t t) {
    uint64_t now = thread_now_us();
    A.part_us[part] += now - t;
    if (now - t > A.part_most_us[part]) A.part_most_us[part] = now - t;
    return now;
}

/* What the load thread asks of the main thread, done when a frame's drawing begins (glview_set_frame_begun): a render
   target made there records its clearing once the frame is open, not by opening it before the steps (the frame's wait
   for the graphics card then counted in the models' time and moved before the steps). */
static void calls_serve_timed(void) {
    uint64_t t = thread_now_us();
    load_calls_serve();
    part_end(PART_CALLS, t);
}

void spin_bodies_frame(int loading) {
    BodyJob *j;
    uint64_t t0, t;
    if (!A.started) return;
    t = t0 = thread_now_us();
    late_free();
    t = part_end(PART_FREES, t);
    /* the lines the load thread logged, written in their order (log.txt is the main thread's) */
    glview_log_flush();
    t = part_end(PART_LOG, t);
    /* (under a loading screen at once: no frame of the game to keep) */
    if (loading) load_calls_serve();
    t = part_end(PART_CALLS, t);
    /* (the track's names followed only for a load to come: a streamed track's table changes often) */
    if (A.njob > 0) scenetex_refresh();
    t = part_end(PART_NAMES, t);
    gfx_load_pump(loading ? LOAD_PUMP_LOADING_US : LOAD_PUMP_US);
    t = part_end(PART_GPU, t);
    if ((j = job_made()) != 0) {
        install(j);
        job_free(j);
    }
    t = part_end(PART_INSTALL, t);
    asks_advance(loading ? LOAD_PUMP_LOADING_US : ASK_STEPS_US);
    t = part_end(PART_ASKS, t);
    if (!loading && t - t0 > A.frame_most_us) A.frame_most_us = t - t0;
    A.frames++;
}

void spin_bodies_line(char *out, size_t cap) {
    size_t len;
    uint64_t all = 0;
    int k;
    if (!A.started || !A.frames) {
        out[0] = 0;
        return;
    }
    for (k = 0; k < PARTS; k++) all += A.part_us[k];
    len = (size_t)snprintf(out, cap, "prof models: %u frames, the main thread's time on the models asked %.3f ms a frame, "
                                     "the longest frame of the game %.2f ms; by part (a frame, the longest):",
                           A.frames, all / 1000.0 / A.frames, A.frame_most_us / 1000.0);
    for (k = 0; k < PARTS && len + 1 < cap; k++) {
        len += (size_t)snprintf(out + len, cap - len, " %s %.3f, %.2f;", k_part_name[k],
                                A.part_us[k] / 1000.0 / A.frames, A.part_most_us[k] / 1000.0);
    }
    for (k = 0; k < ASK_STEPS && len + 1 < cap; k++) {
        const char *lead = k ? "," : " the asks' longest step:";
        len += (size_t)snprintf(out + len, cap - len, "%s %s %.2f", lead, k_step_name[k],
                                A.step_most_us[k] / 1000.0);
    }
    if (len + 1 < cap) {
        len += (size_t)snprintf(out + len, cap - len, "; the main thread's waits for the load locks: ");
        if (len + 1 < cap) load_locks_line(out + len, cap - len);
    }
    memset(A.part_us, 0, sizeof(A.part_us));
    memset(A.part_most_us, 0, sizeof(A.part_most_us));
    memset(A.step_most_us, 0, sizeof(A.step_most_us));
    A.frame_most_us = 0;
    A.frames = 0;
}

/* The main thread waits for the jobs (stop: until job `until` is installed; -1 all of them), doing what the load
   thread asks of it meanwhile. */
static void jobs_wait(const BodyJob *until) {
    for (;;) {
        BodyJob *j;
        int left, seen = 0;
        load_calls_serve();
        scenetex_refresh();
        gfx_load_settle();
        while ((j = job_made()) != 0) {
            seen |= j == until;
            install(j);
            job_free(j);
        }
        loader_lock();
        left = A.njob;
        loader_unlock();
        if (!left || seen) return;
        thread_sleep_us(200);
    }
}

void spin_bodies_settle(void) {
    /* a joining car's reads on their thread (carprep.h) read the models: waited for, given up */
    car_prep_quiet();
    if (!A.started) return;
    asks_cancel();
    jobs_wait(0);
}

void async_loads_hold(void) {
    if (!A.started || load_thread()) return;
    loader_lock();
    A.hold++;
    loader_unlock();
    /* the model the load thread is making finished first (what it asks of the main thread done meanwhile) */
    while (__atomic_load_n(&A.busy, __ATOMIC_ACQUIRE)) {
        load_calls_serve();
        thread_sleep_us(100);
    }
    /* and its GPU part: a texture or a program of the registry it made is the main thread's load's too */
    gfx_load_settle();
}

void async_loads_release(void) {
    if (!A.started || load_thread()) return;
    loader_lock();
    A.hold--;
    loader_unlock();
    thread_sema_post(&A.wake);
}

/* The job asked with the same GEN and levels, -1 none. */
static int job_like(const BodyAsk *a) {
    int i;
    for (i = 0; i < A.njob; i++) {
        const BodyAsk *b = &A.job[i]->ask;
        if (strcasecmp(b->gen, a->gen) == 0 && b->key == a->key) return i;
    }
    return -1;
}

int async_body_waited(const BodyAsk *a) {
    int i = A.started ? job_like(a) : -1, slot;
    BodyJob *j;
    if (i < 0) return 0;
    j = A.job[i];
    slot = j->slot;
    loader_lock();
    if (i > A.next) {
        /* not begun: made next */
        memmove(A.job + A.next + 1, A.job + A.next, (size_t)(i - A.next) * sizeof(*A.job));
        A.job[A.next] = j;
    }
    loader_unlock();
    /* (the main thread's own load is held meanwhile: async_loads_hold is taken after this wait) */
    jobs_wait(j);
    return spin_body_live(slot) ? slot : 0;
}

/* Room for one more job in the list (grown under the lock: the load thread reads it). */
static int job_room(void) {
    int room;
    loader_lock();
    room = LIST_ROOM(A.job, A.cap, A.njob + 1);
    loader_unlock();
    return room;
}

/* The model of a read ask given to the load thread (its cockpit's text taken with it): its body, 0 none. */
static int body_job_add(BodyAsk *a) {
    BodyJob *j = calloc(1, sizeof(*j));
    int slot;
    if (!j) {
        free(a->cockpit);
        a->cockpit = 0;
        return 0;
    }
    j->ask = *a;
    body_ask_picks_own(&j->ask);
    a->cockpit = 0;
    j->made = calloc(1, sizeof(SpinModel));
    j->place = calloc(1, sizeof(SpinModel));
    slot = j->made && j->place && job_room() ? body_slot() : 0;
    if (!slot) {
        free(j->made);
        free(j->place);
        job_free(j);
        return 0;
    }
    /* the body held: wanted (never given back meanwhile), its GEN named (no other model takes it), nothing drawn */
    free(g_models[slot]);
    g_models[slot] = j->place;
    str_copy(j->place->graphics, sizeof(j->place->graphics), j->ask.gen);
    j->place->up_key = j->ask.key;
    j->place->wanted = 1;
    j->place->asked = 1;
    j->slot = slot;
    loader_lock();
    A.job[A.njob++] = j;
    loader_unlock();
    A.made++;
    thread_sema_post(&A.wake);
    return slot;
}

/* No load thread: the model loaded now, as spin_load_body (its levels read the same way). */
static int body_now(const char *veh_path, const unsigned char *code, unsigned flags) {
    BodyAsk a;
    int ok, slot = body_ask_read(veh_path, code, flags, &a);
    if (slot != 0) return slot > 0 ? slot : 0;
    if (!(slot = body_slot())) return 0;
    if (!g_models[slot] && !(g_models[slot] = calloc(1, sizeof(SpinModel)))) return 0;
    ok = body_fill(&a, g_models[slot], slot);
    body_after(slot, ok);
    return ok ? slot : 0;
}

/* ---- the asks read in steps between the frames ---- */

/* An ask the main thread reads a step at a time (asks_advance), in the order asked, so that an ask reaches its levels
   after every ask before it has its job (two VEHs of one GEN make one model); then its answer, kept for its asker's
   next call with the same VEH, code and flags, ANSWER_FRAMES frames at most. */
typedef struct PendingAsk {
    BodyAsk ask;
    int answer;      /* SPIN_ASKING while it is read; then the body (0 none) */
    unsigned frames; /* frames since its answer */
    CarWarm *warm;      /* its files read ahead (carwarm.h), until its first step; 0 none */
    uint64_t wait_from; /* when its first step began to wait for them (thread_now_us), 0 not yet */
    CarPrep *prep;      /* its reads on the thread that prepares cars (ask_on_thread), 0 none */
    int main_steps;     /* 1: its reads are the main thread's steps (no such thread, or its reads given back) */
    int refused;        /* its reads on that thread met what only the main thread may read (physics.h) */
} PendingAsk;

#define ANSWER_FRAMES 600u
/* How long an ask's first step waits for its files read ahead (a cold cache's archives unpacked first, the reading
   thread below the frames' priority): then it reads them itself, on the main thread. */
#define WARM_WAIT_US 4000000u

static struct {
    PendingAsk **ask;
    int n, cap;
} P;

static int code_same(const BodyAsk *a, const unsigned char *code) {
    if (!(a->flags & SPIN_ASK_CODE)) return 1;
    return a->has_code == (code != 0) && (!code || memcmp(a->code, code, sizeof(a->code)) == 0);
}

static int pending_find(const char *veh_path, const unsigned char *code, unsigned flags) {
    int i;
    for (i = 0; i < P.n; i++) {
        const BodyAsk *a = &P.ask[i]->ask;
        if (a->flags == flags && strcmp(a->path, veh_path) == 0 && code_same(a, code)) return i;
    }
    return -1;
}

static void pending_free(void *arg) {
    PendingAsk *p = arg;
    free(p->ask.cockpit);
    free(p);
}

static void pending_drop(int i) {
    PendingAsk *p = P.ask[i];
    car_warm_drop(p->warm);
    /* its reads running on their thread: freed there once read */
    if (p->prep) car_prep_drop(p->prep);
    else pending_free(p);
    memmove(P.ask + i, P.ask + i + 1, (size_t)(P.n - i - 1) * sizeof(*P.ask));
    P.n--;
}

/* One read step of the ask; its answer once it has one. */
static void pending_step(PendingAsk *p) {
    BodyAsk *a = &p->ask;
    int step = a->step, over, i;
    uint64_t t0 = thread_now_us(), us;
    over = body_ask_step(a);
    us = thread_now_us() - t0;
    if (step >= 0 && step < ASK_STEPS && us > A.step_most_us[step]) A.step_most_us[step] = us;
    if (!over && a->step == ASK_STEP_COCKPIT && (i = job_like(a)) >= 0) {
        /* its levels read: a model of the same GEN and levels being made already */
        p->answer = A.job[i]->slot;
        return;
    }
    if (over) p->answer = a->found > 0 ? a->found : a->found < 0 ? 0 : body_job_add(a);
}

/* The asks' kept listings and files, made again when the mounted archives changed (a download added one:
   modfs_remount). */
static FsKeep *asks_keep(void) {
    if (A.keep && A.keep_gen != modfs_generation()) {
        fs_keep_free(A.keep);
        A.keep = 0;
    }
    if (!A.keep) {
        A.keep = fs_keep_new();
        A.keep_gen = modfs_generation();
    }
    return A.keep;
}

static void asks_keep_free(void) {
    fs_keep_free(A.keep);
    A.keep = 0;
    A.keep_idle = 0;
}

/* Before an ask's first step: its files read ahead waited for (WARM_WAIT_US at most). 0 while it waits. Their
   listings and files are then taken into the listings its reads use (ask_on_thread, step_kept). */
static int ask_files_ready(PendingAsk *p) {
    uint64_t now = thread_now_us();
    if (!p->warm) return 1;
    if (!p->wait_from) p->wait_from = now;
    return car_warm_ready(p->warm) || now - p->wait_from >= WARM_WAIT_US;
}

/* One step read with the asks' kept listings in use (unless the main thread has listings of its own in use), the
   ask's files read ahead taken into them first. */
static void step_kept(PendingAsk *p) {
    int kept;
    if (p->warm) {
        car_warm_take(p->warm, asks_keep());
        p->warm = 0;
    }
    kept = fs_keep_enter(asks_keep());
    pending_step(p);
    if (kept) fs_keep_leave(A.keep);
}

/* On the thread that prepares cars: every read of the ask, whatever its answer will be (carprep.h). */
static void ask_reads_job(void *arg) {
    PendingAsk *p = arg;
    phys_work_conflict_take();
    body_ask_reads(&p->ask, 1);
    p->refused = phys_work_conflict_take();
}

/* The ask's answer from its reads made on that thread: the model there already or being made, or a job for it. */
static void ask_answer_read(PendingAsk *p) {
    BodyAsk *a = &p->ask;
    uint64_t t0 = thread_now_us(), us;
    int found = body_ask_search(a), i;
    if (found > 0) p->answer = found;
    else if (found < 0) p->answer = 0;
    else if ((i = job_like(a)) >= 0) p->answer = A.job[i]->slot;
    else p->answer = body_job_add(a);
    us = thread_now_us() - t0;
    if (us > A.step_most_us[ASK_STEP_LEVELS]) A.step_most_us[ASK_STEP_LEVELS] = us;
}

/* The ask read on the thread that prepares cars (port; PORTING "A car's arrival prepared on another thread"), its
   files read ahead first (ask_files_ready): put, then followed; its answer found on the main thread once read. 0 when
   its reads are the main thread's steps (no such thread; reads given back: a world that changed, or one the main
   thread alone may read: then read again from the first step, the game's way). */
static int ask_on_thread(PendingAsk *p) {
    int state;
    if (p->main_steps) return 0;
    if (!p->prep) {
        FsKeep *keep = 0;
        if (p->ask.step != ASK_STEP_GEN || !car_prep_able() || !(keep = fs_keep_new())) {
            fs_keep_free(keep);
            p->main_steps = 1;
            return 0;
        }
        car_warm_take(p->warm, keep);
        p->warm = 0;
        if (!(p->prep = car_prep_put(ask_reads_job, p, pending_free, keep))) {
            fs_keep_free(keep);
            p->main_steps = 1;
            return 0;
        }
        return 1;
    }
    if (!(state = car_prep_state(p->prep))) return 1;
    car_prep_take(p->prep, 0);
    p->prep = 0;
    if (state < 0 || p->refused) {
        BodyAsk *a = &p->ask;
        char path[PATH_CAP];
        unsigned char code[sizeof(a->code)];
        int has_code = a->has_code;
        unsigned flags = a->flags;
        str_copy(path, sizeof(path), a->path);
        memcpy(code, a->code, sizeof(code));
        free(a->cockpit);
        body_ask_begin(path, has_code ? code : 0, flags, a);
        p->main_steps = 1;
        return 0;
    }
    ask_answer_read(p);
    return 1;
}

/* The asks read, the first one first, within the frame's time (one step at least, none begun once it is spent); the
   answers no asker took given up. */
static void asks_advance(unsigned budget_us) {
    uint64_t t0 = thread_now_us();
    int i, stepped = 0;
    for (i = 0; i < P.n; i++) {
        PendingAsk *p = P.ask[i];
        if (p->answer != SPIN_ASKING) continue;
        if (stepped && thread_now_us() - t0 >= budget_us) break;
        if (!ask_files_ready(p)) break;
        if (ask_on_thread(p)) {
            /* in the order asked: the asks after it wait for its answer */
            if (p->answer == SPIN_ASKING) break;
            continue;
        }
        do {
            step_kept(p);
            stepped = 1;
        } while (p->answer == SPIN_ASKING && thread_now_us() - t0 < budget_us);
        if (p->answer == SPIN_ASKING) break;
    }
    for (i = P.n - 1; i >= 0; i--) {
        if (P.ask[i]->answer != SPIN_ASKING && ++P.ask[i]->frames > ANSWER_FRAMES) pending_drop(i);
    }
    A.keep_idle = stepped ? 0 : A.keep_idle + 1;
    if (A.keep && A.keep_idle > ANSWER_FRAMES) asks_keep_free();
}

/* The asks still read given up (a loading screen's: their askers ask again), the answers kept. */
static void asks_cancel(void) {
    int i;
    for (i = P.n - 1; i >= 0; i--) {
        if (P.ask[i]->answer == SPIN_ASKING) pending_drop(i);
    }
    asks_keep_free();
}

int spin_body_ask(const char *veh_path, const unsigned char *code, unsigned flags) {
    PendingAsk *p;
    int i, answer;
    if (!veh_path || !veh_path[0]) return 0;
    if (!loader_ready()) return body_now(veh_path, code, flags);
    if ((i = pending_find(veh_path, code, flags)) >= 0) {
        answer = P.ask[i]->answer;
        if (answer != SPIN_ASKING) pending_drop(i);
        return answer;
    }
    if (!LIST_ROOM(P.ask, P.cap, P.n + 1) || !(p = calloc(1, sizeof(*p)))) return 0;
    body_ask_begin(veh_path, code, flags, &p->ask);
    p->answer = SPIN_ASKING;
    p->warm = car_warm_put(veh_path, CARWARM_LOOKS);
    P.ask[P.n++] = p;
    return SPIN_ASKING;
}

int spin_body_loading(int id) {
    return id >= 1 && id <= g_body_slots && g_models[id] && g_models[id]->asked;
}

int load_port_on(PortChoice c) {
    const BodyAsk *a = fill_ask();
    unsigned off = c == PORT_RAIN_CAR_WET ? SPIN_ASK_DRY : c == PORT_DEFORM_AI_CARS ? SPIN_ASK_NO_DENTS
                   : c == PORT_PART_SUPPORT ? SPIN_ASK_NO_SUPPORT : 0u;
    if (a && (a->flags & off)) return 0;
    return port_on(c);
}

/* ---- the track's textures, for the load thread ---- */

typedef struct BorrowCall {
    const char *key;
    unsigned tex;
} BorrowCall;

static void borrow_main(void *arg) {
    BorrowCall *b = arg;
    b->tex = track_borrow_tex(b->key);
}

int async_track_tex_known(const char *key) {
    return load_thread() ? scenetex_known(key) : track_tex_known(key);
}

unsigned async_track_borrow_tex(const char *key) {
    BorrowCall b;
    if (!load_thread()) return track_borrow_tex(key);
    /* rare (a car's map the track made under the same name): the track's count of holds is the main thread's */
    if (!scenetex_known(key)) return 0;
    b.key = key;
    b.tex = 0;
    load_on_main("a track's texture borrowed", borrow_main, &b);
    return b.tex;
}

/* The load thread's count, for the log (port tool). */
void spin_async_line(char *out, size_t cap) {
    if (!A.started) {
        snprintf(out, cap, "models asked: no load thread");
        return;
    }
    snprintf(out, cap, "models asked: %u made on the load thread, %u installed (%.1f ms, the longest %.2f ms), %u dropped "
                       "before", A.made, A.installed, A.install_us / 1000.0, A.install_most_us / 1000.0, A.dropped);
}

void spin_async_stop(void) {
    if (!A.started) {
        car_prep_stop();
        return;
    }
    spin_bodies_settle();
    __atomic_store_n(&A.stop, 1, __ATOMIC_RELEASE);
    thread_sema_post(&A.wake);
    thread_join(&A.thread);
    asks_cancel();
    car_warm_stop();
    car_prep_stop();
    late_free();
    scenetex_free();
    free(A.late);
    free(A.job);
    A.late = 0;
    A.job = 0;
    A.late_cap = A.nlate = A.cap = A.njob = A.next = 0;
    A.started = 0;
}
