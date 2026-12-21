/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The locks of the registries a model's load on its own thread shares with the frames (loadlock.h). */
#include "loadlock.h"

#include "plat.h"

#include <stdio.h>

static ThreadMutex g_locks[LOCK_COUNT];
static int g_made;
static PLAT_THREAD_LOCAL int g_on_loader;
/* The call the load thread asks of the main thread (load_on_main), and its end. */
static void (*g_call)(void *arg);
static void *g_call_arg;
static const char *g_call_what;
/* the main thread's longest call since the last line, and what it was */
static uint64_t g_call_most_us;
static const char *g_call_most_what;
static ThreadSema g_call_done;
/* The main thread's longest wait for each lock and its waits of a millisecond or more, since the last line. */
static uint64_t g_wait_most_us[LOCK_COUNT];
static unsigned g_waits_1ms;
static const char *const k_lock_name[LOCK_COUNT] = {
    "textures", "materials", "texture clocks", "cockpit sets", "GPU account", "texture cache",
    "load plans", "programs", "log", "scene names", "livery lines", "main call", "crews' colours"};

void load_locks_make(void) {
    int k;
    if (g_made) return;
    /* (one that cannot be made does nothing: plat.h thread_mutex_create) */
    for (k = 0; k < LOCK_COUNT; k++) thread_mutex_create(&g_locks[k], "rfv_loadlock");
    thread_sema_create(&g_call_done, "rfv_loadcall", 0);
    g_made = 1;
}

void load_lock(LoadLock which) {
    uint64_t t, waited;
    if (!g_made) return;
    if (g_on_loader) {
        thread_hold_begin();
        thread_mutex_lock(&g_locks[which]);
        return;
    }
    t = thread_now_us();
    thread_mutex_lock(&g_locks[which]);
    waited = thread_now_us() - t;
    if (waited > g_wait_most_us[which]) g_wait_most_us[which] = waited;
    if (waited >= 1000) g_waits_1ms++;
}

void load_locks_line(char *out, size_t cap) {
    int k, most = 0;
    for (k = 1; k < LOCK_COUNT; k++)
        if (g_wait_most_us[k] > g_wait_most_us[most]) most = k;
    size_t len;
    if (!g_wait_most_us[most]) len = (size_t)snprintf(out, cap, "none");
    else len = (size_t)snprintf(out, cap, "the longest %.2f ms (%s), %u of 1 ms or more",
                                (double)g_wait_most_us[most] / 1000.0, k_lock_name[most], g_waits_1ms);
    if (len + 1 < cap) {
        snprintf(out + len, cap - len, "; its longest call for the load thread %.2f ms (%s)",
                 (double)g_call_most_us / 1000.0, g_call_most_what ? g_call_most_what : "none");
    }
    for (k = 0; k < LOCK_COUNT; k++) g_wait_most_us[k] = 0;
    g_waits_1ms = 0;
    g_call_most_us = 0;
    g_call_most_what = 0;
}

void load_unlock(LoadLock which) {
    if (!g_made) return;
    thread_mutex_unlock(&g_locks[which]);
    if (g_on_loader) thread_hold_end();
}

void load_thread_mark(void) {
    g_on_loader = 1;
}

int load_thread(void) {
    return g_on_loader;
}

void load_on_main(const char *what, void (*fn)(void *arg), void *arg) {
    if (!g_on_loader || !g_made) {
        fn(arg);
        return;
    }
    load_lock(LOCK_MAIN_CALL);
    g_call = fn;
    g_call_arg = arg;
    g_call_what = what;
    load_unlock(LOCK_MAIN_CALL);
    thread_sema_wait(&g_call_done);
}

void load_calls_serve(void) {
    void (*fn)(void *arg);
    void *arg;
    const char *what;
    uint64_t t;
    if (!g_made) return;
    load_lock(LOCK_MAIN_CALL);
    fn = g_call;
    arg = g_call_arg;
    what = g_call_what;
    g_call = 0;
    load_unlock(LOCK_MAIN_CALL);
    if (!fn) return;
    t = thread_now_us();
    fn(arg);
    t = thread_now_us() - t;
    if (t > g_call_most_us) {
        g_call_most_us = t;
        g_call_most_what = what;
    }
    thread_sema_post(&g_call_done);
}
