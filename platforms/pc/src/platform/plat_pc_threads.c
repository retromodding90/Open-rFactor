/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The program's threads and the processor's time each took (a port tool; docs/PORTING_PC.md, "The frames'
   durations and the threads' census"): every thread of the process, named by its description (thread_create's
   names, "main", the driver's threads without one), its time on the processor since the last census, summed by name.
   The line says how many threads ran and how many cores' worth of work they did together: the measure of what the
   background loads really use. The census walks the process's own threads (ntdll's NtGetNextThread, a fraction of a
   millisecond); without it, the whole machine's list (a Toolhelp snapshot: 26 ms on a desktop with its programs open,
   during which the frames being drawn took 10 ms more). It is made on a thread of its own at low priority, never in a
   frame, and the line a frame takes is the census its last call asked for. */
#include "pc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include <tlhelp32.h>

#define CENSUS_THREADS 512 /* threads remembered between two censuses */
#define CENSUS_GROUPS 24   /* names summed apart in a line */

typedef HRESULT(WINAPI *GetDesc)(HANDLE, PWSTR *);
/* ntdll's walk of a process's threads: the next thread's handle after `thread` (0: the first), 0 (STATUS_SUCCESS)
   while there is one */
typedef LONG(NTAPI *NextThread)(HANDLE process, HANDLE thread, ACCESS_MASK access, ULONG attributes, ULONG flags,
                                PHANDLE next);

typedef struct CensusThread {
    DWORD tid;
    uint64_t cpu_100ns; /* kernel + user at the last census */
} CensusThread;

typedef struct CensusGroup {
    char name[32];
    int threads, busy; /* threads of that name; those that ran more than 1 % of the span */
    uint64_t cpu_100ns;
} CensusGroup;

#define CENSUS_LINE 1600

static struct {
    CensusThread seen[CENSUS_THREADS];
    int n;
    uint64_t at_us;   /* the last census's clock (0: none) */
    uint64_t made_us; /* the last census's own time */
    DWORD main_tid;
    /* the census's own thread: asked by `ask`, its line in `line` under `lock` */
    Thread thread;
    ThreadSema ask;
    ThreadMutex lock;
    int started, refused;
    char line[CENSUS_LINE];
} C;

/* The thread's description in UTF-8 ("" without one). */
static void thread_desc(HANDLE h, char *out, size_t cap) {
    static GetDesc get;
    static int looked;
    PWSTR w = 0;
    out[0] = 0;
    if (!looked) {
        looked = 1;
        get = (GetDesc)(void (*)(void))GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription");
    }
    if (get && SUCCEEDED(get(h, &w)) && w) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, 0, 0);
        LocalFree(w);
    }
}

static uint64_t ft_value(FILETIME f) {
    return ((uint64_t)f.dwHighDateTime << 32) | f.dwLowDateTime;
}

/* The thread's time at the last census (0 when new), and its new time kept. */
static uint64_t cpu_before(DWORD tid, uint64_t now, CensusThread *next, int *next_n) {
    uint64_t before = 0;
    int k;
    for (k = 0; k < C.n; k++) {
        if (C.seen[k].tid == tid) {
            before = C.seen[k].cpu_100ns;
            break;
        }
    }
    if (*next_n < CENSUS_THREADS) {
        next[*next_n].tid = tid;
        next[*next_n].cpu_100ns = now;
        (*next_n)++;
    }
    return before;
}

static CensusGroup *census_group_of(CensusGroup *g, int *n, const char *name) {
    int k;
    for (k = 0; k < *n; k++)
        if (!strcmp(g[k].name, name)) return &g[k];
    if (*n >= CENSUS_GROUPS) return &g[CENSUS_GROUPS - 1];
    memset(&g[*n], 0, sizeof(g[0]));
    snprintf(g[*n].name, sizeof(g[0].name), "%s", name);
    return &g[(*n)++];
}

/* A census in the making: the groups, the threads' times kept for the next one. */
typedef struct Census {
    CensusGroup *g;
    int n;
    uint64_t span_us;
    CensusThread next[CENSUS_THREADS];
    int next_n;
} Census;

/* One thread (a handle with THREAD_QUERY_LIMITED_INFORMATION) counted into its name's group. */
static void census_count(Census *c, HANDLE h, DWORD tid) {
    FILETIME made, ended, kernel, user;
    char name[64];
    uint64_t now, used;
    CensusGroup *grp;
    thread_desc(h, name, sizeof(name));
    if (!GetThreadTimes(h, &made, &ended, &kernel, &user)) return;
    if (tid == C.main_tid) snprintf(name, sizeof(name), "main");
    else if (!name[0]) snprintf(name, sizeof(name), "unnamed (system, driver)");
    now = ft_value(kernel) + ft_value(user);
    used = now - cpu_before(tid, now, c->next, &c->next_n);
    grp = census_group_of(c->g, &c->n, name);
    grp->threads++;
    grp->cpu_100ns += used;
    if (c->span_us && used * 10 > c->span_us) grp->busy++; /* (used is in 100 ns: more than 1 % of the span) */
}

/* The process's threads walked by ntdll (0 when it has no such walk). */
static int census_walk_own(Census *c) {
    static NextThread next_thread;
    static int looked;
    HANDLE h = 0, nh;
    if (!looked) {
        looked = 1;
        next_thread = (NextThread)(void (*)(void))GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtGetNextThread");
    }
    if (!next_thread) return 0;
    while (next_thread(GetCurrentProcess(), h, THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &nh) == 0) {
        if (h) CloseHandle(h);
        h = nh;
        census_count(c, h, GetThreadId(h));
    }
    if (h) CloseHandle(h);
    return 1;
}

/* The process's threads found in the machine's list (Toolhelp). */
static void census_walk_machine(Census *c) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    DWORD pid = GetCurrentProcessId();
    if (snap == INVALID_HANDLE_VALUE) return;
    memset(&te, 0, sizeof(te));
    te.dwSize = sizeof(te);
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        HANDLE h;
        if (te.th32OwnerProcessID != pid) continue;
        if (!(h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID))) continue;
        census_count(c, h, te.th32ThreadID);
        CloseHandle(h);
    }
    CloseHandle(snap);
}

/* Every thread of the process counted into its name's group; the census's clock kept. */
static int census_groups(CensusGroup *g, uint64_t span_us) {
    static Census c;
    c.g = g;
    c.n = 0;
    c.span_us = span_us;
    c.next_n = 0;
    if (!census_walk_own(&c)) census_walk_machine(&c);
    memcpy(C.seen, c.next, (size_t)c.next_n * sizeof(c.next[0]));
    C.n = c.next_n;
    return c.n;
}

static int by_cpu(const void *a, const void *b) {
    uint64_t x = ((const CensusGroup *)a)->cpu_100ns, y = ((const CensusGroup *)b)->cpu_100ns;
    return x > y ? -1 : x < y;
}

/* A census made now: its line. */
static void census_make(char *out, size_t cap) {
    CensusGroup g[CENSUS_GROUPS];
    uint64_t now = thread_now_us(), span = C.at_us ? now - C.at_us : 0, total = 0;
    int n, k, threads = 0;
    size_t len;
    n = census_groups(g, span);
    C.at_us = now;
    C.made_us = thread_now_us() - now;
    if (!span) {
        snprintf(out, cap, "threads: census begun");
        return;
    }
    qsort(g, (size_t)n, sizeof(g[0]), by_cpu);
    for (k = 0; k < n; k++) {
        total += g[k].cpu_100ns;
        threads += g[k].threads;
    }
    len = (size_t)snprintf(out, cap,
                           "threads: %d over %.1f s on %d logical cores, %.2f cores busy on average (census in "
                           "%.2f ms);",
                           threads, span / 1e6, thread_core_count(), (double)total / 10.0 / (double)span,
                           (double)C.made_us / 1000.0);
    for (k = 0; k < n && len + 1 < cap; k++) {
        if (g[k].cpu_100ns * 100 < span) continue; /* under 0.1 % of a core */
        len += (size_t)snprintf(out + len, cap - len, " %s x%d (%d busy) %.2f s;", g[k].name, g[k].threads, g[k].busy,
                                g[k].cpu_100ns / 1e7);
    }
}

static void census_main(void *arg) {
    static char line[CENSUS_LINE];
    (void)arg;
    for (;;) {
        thread_sema_wait(&C.ask);
        census_make(line, sizeof(line));
        thread_mutex_lock(&C.lock);
        memcpy(C.line, line, sizeof(C.line));
        thread_mutex_unlock(&C.lock);
    }
}

static int census_thread_ready(void) {
    if (C.started || C.refused) return C.started;
    if (thread_mutex_create(&C.lock, "census") != 0 || thread_sema_create(&C.ask, "census", 0) != 0 ||
        thread_create_prio(&C.thread, "rfv_census", census_main, 0, THREAD_CORE_ANY, 256 << 10,
                           THREAD_PRIO_BACKGROUND) != 0) {
        C.refused = 1;
        return 0;
    }
    C.started = 1;
    return 1;
}

void plat_thread_census_line(char *out, size_t cap) {
    if (!C.main_tid) C.main_tid = GetCurrentThreadId();
    if (!census_thread_ready()) {
        census_make(out, cap);
        return;
    }
    /* the line of the census asked last time (none yet: "begun"), then the next one asked */
    thread_mutex_lock(&C.lock);
    snprintf(out, cap, "%s", C.line[0] ? C.line : "threads: census begun");
    thread_mutex_unlock(&C.lock);
    thread_sema_post(&C.ask);
}
