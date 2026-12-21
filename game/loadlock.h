/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The locks of what a model's load on its own thread shares with the frames (spin.h spin_body_ask; docs/PORTING.md
 * "Models loaded without holding a frame"): one per registry, each held only about its own table, never across a call
 * into another module. They are made before that thread starts (load_locks_make); before, and on a machine whose models
 * load on the main thread (plat.h plat_async_loads), taking one does nothing.
 */
#ifndef RFV_LOADLOCK_H
#define RFV_LOADLOCK_H

#include <stddef.h>

typedef enum LoadLock {
    LOCK_TEX_REGISTRY, /* spin_textures.c: the textures shared by name between the models */
    LOCK_MATERIALS,    /* matreg.c: the materials' registry */
    LOCK_TEX_CLOCKS,   /* texanim.c: the animated textures' clocks */
    LOCK_COCKPIT_SETS, /* cockpit.c: the opponents' sets of instruments */
    LOCK_GPU_ACCOUNT,  /* glview.c: what each texture and buffer holds on the card */
    LOCK_TEX_CACHE,    /* texcache.c: the cache's notes of the loads */
    LOCK_LOAD_PLANS,   /* spin_plans.c: the plans of the models' files */
    LOCK_PROGRAMS,     /* shaders.c: the programs made for the materials */
    LOCK_LOG,          /* glview.c: the lines other threads leave for log.txt */
    LOCK_SCENE_NAMES,  /* scenetex.c: the track's texture names as the load thread reads them */
    LOCK_LIVERY_LINES, /* spin_livery.c: the livery lines the load thread read for the cars it made */
    LOCK_MAIN_CALL,    /* loadlock.c: the call the load thread asks of the main thread */
    LOCK_TEAM_AHEAD,   /* crew_colours.c: the crews' colours and coloured maps made on the load thread */
    LOCK_COUNT
} LoadLock;

void load_locks_make(void);
void load_lock(LoadLock which);
void load_unlock(LoadLock which);
/* The main thread's waits for these locks since the last call: the lock it waited for longest, its wait, and the
   waits of a millisecond or more; then its longest call for the load thread (load_on_main) and what it was (the "prof
   models:" line). */
void load_locks_line(char *out, size_t cap);

/* The models' load thread says so at its start; load_thread() is 1 on it alone (what the frames own is left to the main
   thread: the draw's state, the log's file, the identity files' readers). */
void load_thread_mark(void);
int load_thread(void);

/* fn(arg) run on the main thread: at once there; on the load thread, by the main thread between two frames
   (load_calls_serve) while the load thread waits. What only the main thread may touch (a render target, the track's
   holds of its maps, the scene's MIRROR) is done so, `what` naming it for the log. Never called holding a lock of this
   file. */
void load_on_main(const char *what, void (*fn)(void *arg), void *arg);
/* The main thread: the call the load thread waits for, done (spin_async.c, every frame and while it waits for it). */
void load_calls_serve(void);

#endif
