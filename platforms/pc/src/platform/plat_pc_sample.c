/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The processor's time by function (a port test tool, off unless asked; docs/PORTING_PC.md, "The processor's time by
   function"). With rfpc's option SampleEvery=N (milliseconds, 1 or more), a thread of its own stops the main thread and
   every thread made by thread_create each N ms, reads where each one is and the calls that led there (the stack
   unwound by the x64 unwind tables every module carries, so that no frame pointer is needed), and counts it for the
   perf span then open (plat_profile_span, the test word perfspan): each function's own samples (the thread was in it)
   and its total (the thread was in it or in a function it called). At the program's end (plat_exit) the counts are
   written to log.txt by span and by thread name, each function named by the build's rfpc.pdb through the system's
   dbghelp.dll (rfpc.exe+offset without it). The threads are stopped only to read their registers and walk their
   stack: nothing that takes a lock is done meanwhile. Nothing runs without the option. */
#include "pc.h"

#include <stdio.h>
#include <string.h>

#include <windows.h>

#include <dbghelp.h>

#define SAMPLE_THREADS 96   /* the threads watched */
#define SAMPLE_DEPTH 64     /* the calls read on a stack */
#define SAMPLE_SPANS 16     /* the perf spans (PSPAN_MAX) */
#define SAMPLE_SLOTS 65536  /* the counters (a power of two) */
#define SAMPLE_GROUPS 16    /* the threads' names counted apart */
#define SAMPLE_SHOWN 40     /* the functions written a span and group */
#define SAMPLE_CHARGED (1ull << 60) /* a key's bit: the samples charged to a port's function (charged_of) */

typedef struct SampleThread {
    HANDLE h; /* 0: a free entry (its thread ended) */
    DWORD tid;
    ULONG_PTR stack_lo, stack_hi;
    int group;
} SampleThread;

typedef struct SampleSlot {
    uint64_t key; /* the function's address, its group and its span (0: free) */
    uint32_t self, total;
} SampleSlot;

/* A port's function charged with a sample and the function that called it (the report's callers of the costliest). */
typedef struct SampleCall {
    uint64_t key, caller; /* key as SampleSlot's (0: free) */
    uint32_t n;
} SampleCall;

static struct {
    int every_ms, on;
    CRITICAL_SECTION lock; /* the threads' list */
    SampleThread thread[SAMPLE_THREADS];
    int threads;
    char group_name[SAMPLE_GROUPS][32];
    int groups;
    volatile LONG span;   /* the span open, -1 none */
    float span_t[SAMPLE_SPANS][2];
    uint32_t samples[SAMPLE_SPANS][SAMPLE_GROUPS];
    SampleSlot *slot;
    SampleCall *call;
    volatile LONG end;
} S = {.span = -1};

/* The group of a thread's name ("main", a pool's name), made when new. */
static int group_of(const char *name) {
    int g;
    for (g = 0; g < S.groups; g++)
        if (!strcmp(S.group_name[g], name)) return g;
    if (S.groups >= SAMPLE_GROUPS) return SAMPLE_GROUPS - 1;
    snprintf(S.group_name[S.groups], sizeof(S.group_name[0]), "%s", name);
    return S.groups++;
}

/* The calling thread watched under its name (the main thread at the option's start, each thread_create's thread at
   its start). */
void pc_sample_thread_self(const char *name) {
    SampleThread *t;
    int i;
    if (!S.on) return;
    EnterCriticalSection(&S.lock);
    for (i = 0; i < S.threads && S.thread[i].h; i++) {}
    if (i < SAMPLE_THREADS) {
        t = &S.thread[i];
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &t->h,
                            THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
            t->tid = GetCurrentThreadId();
            GetCurrentThreadStackLimits(&t->stack_lo, &t->stack_hi);
            t->group = group_of(name ? name : "thread");
            if (i == S.threads) S.threads++;
        }
    }
    LeaveCriticalSection(&S.lock);
}

/* The calling thread's function returned: its entry freed. */
void pc_sample_thread_end(void) {
    int i;
    if (!S.on) return;
    EnterCriticalSection(&S.lock);
    for (i = 0; i < S.threads; i++)
        if (S.thread[i].h && S.thread[i].tid == GetCurrentThreadId()) {
            CloseHandle(S.thread[i].h);
            S.thread[i].h = 0;
        }
    LeaveCriticalSection(&S.lock);
}

/* The thread's calls, newest first: its instruction, then each return address the unwind tables give, while the
   stack pointer stays in the thread's stack. The thread is stopped meanwhile. */
static int stack_of(const SampleThread *t, uint64_t *pc, int max) {
    CONTEXT c;
    int n = 0;
    memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(t->h) == (DWORD)-1) return 0;
    if (GetThreadContext(t->h, &c)) {
        while (n < max && c.Rip && c.Rsp >= t->stack_lo && c.Rsp + 8 <= t->stack_hi) {
            DWORD64 base = 0;
            PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, 0);
            pc[n++] = c.Rip;
            if (!f) {
                /* a function without unwind codes calls nothing: its return address is on the top of the stack */
                c.Rip = *(const DWORD64 *)c.Rsp;
                c.Rsp += 8;
            } else {
                void *handler;
                DWORD64 frame;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &handler, &frame, 0);
            }
        }
    }
    ResumeThread(t->h);
    return n;
}

/* The function an address is in: its start in its module's unwind table, else the module's base (a module counted
   whole: the driver, the system's libraries). */
static uint64_t function_of(uint64_t pc) {
    DWORD64 base = 0;
    PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(pc, &base, 0);
    if (f) return base + f->BeginAddress;
    if (RtlPcToFileHeader((PVOID)pc, (PVOID *)&base)) return base;
    return pc;
}

static SampleSlot *counter_of(uint64_t key) {
    uint64_t h = key * 0x9E3779B97F4A7C15ull;
    uint32_t i = (uint32_t)(h >> 40) & (SAMPLE_SLOTS - 1), k;
    for (k = 0; k < 64; k++, i = (i + 1) & (SAMPLE_SLOTS - 1)) {
        if (S.slot[i].key == key) return &S.slot[i];
        if (!S.slot[i].key) {
            S.slot[i].key = key;
            return &S.slot[i];
        }
    }
    return 0;
}

/* The key of a function in a span and group: its address (48 bits) with them above. */
static uint64_t key_of(uint64_t fn, int span, int group) {
    return (fn & 0xFFFFFFFFFFFFull) | ((uint64_t)span << 56) | ((uint64_t)group << 48);
}

/* The port's own function a sample is charged to: the newest call in rfpc.exe (the time in the driver or a system
   library goes to the port's function that called it). */
static uint64_t charged_of(const uint64_t *pc, int n, uint64_t *caller) {
    static uint64_t exe_lo, exe_hi;
    int i;
    if (!exe_hi) {
        const unsigned char *base = (const unsigned char *)GetModuleHandleW(0);
        const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
        exe_lo = (uint64_t)(uintptr_t)base;
        exe_hi = exe_lo + nt->OptionalHeader.SizeOfImage;
    }
    for (i = 0; i < n; i++)
        if (pc[i] >= exe_lo && pc[i] < exe_hi) {
            *caller = i + 1 < n ? function_of(pc[i + 1]) : 0;
            return function_of(pc[i]);
        }
    return 0;
}

static void call_count(uint64_t key, uint64_t caller) {
    uint64_t h = (key ^ (caller * 0xC2B2AE3D27D4EB4Full)) * 0x9E3779B97F4A7C15ull;
    uint32_t i = (uint32_t)(h >> 40) & (SAMPLE_SLOTS - 1), k;
    for (k = 0; k < 64; k++, i = (i + 1) & (SAMPLE_SLOTS - 1)) {
        SampleCall *c = &S.call[i];
        if (c->key == key && c->caller == caller) {
            c->n++;
            return;
        }
        if (!c->key) {
            c->key = key;
            c->caller = caller;
            c->n = 1;
            return;
        }
    }
}

/* One sample of a thread counted: its function's own, the total of each function on its stack once, and the port's
   function it is charged to (SAMPLE_CHARGED). */
static void sample_count(const uint64_t *pc, int n, int span, int group) {
    uint64_t seen[SAMPLE_DEPTH], caller = 0, charged = charged_of(pc, n, &caller);
    int i, j, m = 0;
    S.samples[span][group]++;
    if (charged) {
        SampleSlot *s = counter_of(key_of(charged, span, group) | SAMPLE_CHARGED);
        if (s) s->self++;
        call_count(key_of(charged, span, group), caller);
    }
    for (i = 0; i < n; i++) {
        uint64_t fn = function_of(pc[i]);
        SampleSlot *s;
        for (j = 0; j < m && seen[j] != fn; j++) {}
        if (j < m) continue;
        seen[m++] = fn;
        s = counter_of(key_of(fn, span, group));
        if (!s) continue;
        s->total++;
        if (i == 0) s->self++;
    }
}

static DWORD WINAPI sampling_loop(LPVOID arg) {
    uint64_t pc[SAMPLE_DEPTH];
    (void)arg;
    while (!S.end) {
        LONG span;
        int i, n;
        Sleep((DWORD)S.every_ms);
        span = S.span;
        if (span < 0) continue;
        EnterCriticalSection(&S.lock);
        for (i = 0; i < S.threads; i++) {
            if (!S.thread[i].h) continue;
            n = stack_of(&S.thread[i], pc, SAMPLE_DEPTH);
            if (n > 0) sample_count(pc, n, (int)span, S.thread[i].group);
        }
        LeaveCriticalSection(&S.lock);
    }
    return 0;
}

/* The option read once, the sampler started with the main thread watched (called by the main thread first). */
static void sample_start(void) {
    static int done;
    HANDLE h;
    if (done) return;
    done = 1;
    S.every_ms = pc_setting_int("SampleEvery", 0);
    if (S.every_ms <= 0) return;
    S.slot = calloc(SAMPLE_SLOTS, sizeof(SampleSlot));
    S.call = calloc(SAMPLE_SLOTS, sizeof(SampleCall));
    if (!S.slot || !S.call) return;
    InitializeCriticalSection(&S.lock);
    S.on = 1;
    pc_sample_thread_self("main");
    h = CreateThread(0, 256 * 1024, sampling_loop, 0, 0, 0);
    if (!h) {
        S.on = 0;
        return;
    }
    SetThreadPriority(h, THREAD_PRIORITY_TIME_CRITICAL);
    CloseHandle(h);
    pc_log("sample: the threads sampled every %d ms during the perf spans (SampleEvery)", S.every_ms);
}

void pc_sample_init(void) {
    sample_start();
}

void plat_profile_span(int span, float t0, float t1) {
    if (!S.on) return;
    if (span >= 0 && span < SAMPLE_SPANS) {
        S.span_t[span][0] = t0;
        S.span_t[span][1] = t1;
        InterlockedExchange(&S.span, span);
    } else {
        InterlockedExchange(&S.span, -1);
    }
}

/* ---- the report ---- */

typedef BOOL(WINAPI *SymInit)(HANDLE, PCSTR, BOOL);
typedef BOOL(WINAPI *SymAddr)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
typedef DWORD(WINAPI *SymOpts)(DWORD);

typedef struct SampleRow {
    char name[96];
    uint32_t self, total;
} SampleRow;

/* A function's name: the PDB's through dbghelp, else module+offset. */
static void function_name(SymAddr from_addr, uint64_t fn, char *out, size_t cap) {
    union {
        SYMBOL_INFO info;
        char room[sizeof(SYMBOL_INFO) + 128];
    } u;
    DWORD64 disp = 0;
    HMODULE m = 0;
    wchar_t wpath[MAX_PATH];
    const wchar_t *base;
    memset(&u, 0, sizeof(u));
    u.info.SizeOfStruct = sizeof(SYMBOL_INFO);
    u.info.MaxNameLen = 127;
    if (from_addr && from_addr(GetCurrentProcess(), fn, &disp, &u.info)) {
        snprintf(out, cap, "%s", u.info.Name);
        return;
    }
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)fn, &m) && GetModuleFileNameW(m, wpath, MAX_PATH)) {
        base = wcsrchr(wpath, L'\\');
        snprintf(out, cap, "%ls+0x%llx", base ? base + 1 : wpath, (unsigned long long)(fn - (uint64_t)(uintptr_t)m));
        return;
    }
    snprintf(out, cap, "0x%llx", (unsigned long long)fn);
}

/* The rows of a span and group, the same names merged (a function's pieces), the largest totals first. */
static int rows_of(SymAddr from_addr, int span, int group, int charged, SampleRow *row, int cap) {
    int i, j, n = 0;
    for (i = 0; i < SAMPLE_SLOTS; i++) {
        const SampleSlot *s = &S.slot[i];
        char name[96];
        if (!s->key || (int)((s->key >> 56) & 0xF) != span || (int)((s->key >> 48) & 0xFF) != group ||
            !(s->key & SAMPLE_CHARGED) != !charged)
            continue;
        function_name(from_addr, s->key & 0xFFFFFFFFFFFFull, name, sizeof(name));
        for (j = 0; j < n && strcmp(row[j].name, name); j++) {}
        if (j == n) {
            if (n >= cap) continue;
            snprintf(row[n].name, sizeof(row[n].name), "%s", name);
            row[n].self = row[n].total = 0;
            n++;
        }
        row[j].self += s->self;
        row[j].total += s->total;
    }
    for (i = 1; i < n; i++) {
        SampleRow r = row[i];
        for (j = i; j > 0 && row[j - 1].total < r.total; j--) row[j] = row[j - 1];
        row[j] = r;
    }
    return n;
}

/* The callers of a charged function (by name), the largest four, on one line. */
static void callers_line(SymAddr from_addr, int span, int group, const char *name, double pct) {
    SampleRow by[64];
    char line[600], fn[96];
    int i, j, nb = 0, k;
    size_t at;
    for (i = 0; i < SAMPLE_SLOTS; i++) {
        const SampleCall *c = &S.call[i];
        if (!c->key || (int)((c->key >> 56) & 0xF) != span || (int)((c->key >> 48) & 0xFF) != group) continue;
        function_name(from_addr, c->key & 0xFFFFFFFFFFFFull, fn, sizeof(fn));
        if (strcmp(fn, name)) continue;
        if (c->caller) function_name(from_addr, c->caller, fn, sizeof(fn));
        else snprintf(fn, sizeof(fn), "-");
        for (j = 0; j < nb && strcmp(by[j].name, fn); j++) {}
        if (j == nb) {
            if (nb >= 64) continue;
            snprintf(by[nb].name, sizeof(by[nb].name), "%s", fn);
            by[nb++].self = 0;
        }
        by[j].self += c->n;
    }
    at = (size_t)snprintf(line, sizeof(line), "sample:     %s called by", name);
    for (k = 0; k < 4 && k < nb; k++) {
        int best = k;
        SampleRow r;
        for (j = k + 1; j < nb; j++)
            if (by[j].self > by[best].self) best = j;
        r = by[k], by[k] = by[best], by[best] = r;
        if (at < sizeof(line))
            at += (size_t)snprintf(line + at, sizeof(line) - at, " %s %.1f", by[k].name, by[k].self * pct);
    }
    pc_log("%s", line);
}

/* A span's and group's lines: the samples, then the functions with the largest totals, and the largest own times. */
static void report_group(SymAddr from_addr, SampleRow *row, int cap, int span, int group) {
    uint32_t all = S.samples[span][group];
    double pct = all ? 100.0 / all : 0.0;
    int i, n = rows_of(from_addr, span, group, 0, row, cap), shown = 0;
    pc_log("sample: span %.2f-%.2f s, %s: %u samples (every %d ms); by function, its total (with its calls) and its "
           "own time, in %% of the samples:", (double)S.span_t[span][0], (double)S.span_t[span][1],
           S.group_name[group], all, S.every_ms);
    for (i = 0; i < n && shown < SAMPLE_SHOWN; i++, shown++)
        pc_log("sample:   total %5.1f  own %5.1f  %s", row[i].total * pct, row[i].self * pct, row[i].name);
    /* the largest own times, those the list above left out */
    for (i = 1; i < n; i++) {
        SampleRow r = row[i];
        int j;
        for (j = i; j > 0 && row[j - 1].self < r.self; j--) row[j] = row[j - 1];
        row[j] = r;
    }
    for (i = 0; i < n && i < SAMPLE_SHOWN / 2; i++)
        if (row[i].self) pc_log("sample:   own %5.1f  %s", row[i].self * pct, row[i].name);
    /* the port's functions charged with the time of the libraries they call (the driver's, the system's) */
    n = rows_of(from_addr, span, group, 1, row, cap);
    for (i = 1; i < n; i++) {
        SampleRow r = row[i];
        int j;
        for (j = i; j > 0 && row[j - 1].self < r.self; j--) row[j] = row[j - 1];
        row[j] = r;
    }
    for (i = 0; i < n && i < SAMPLE_SHOWN; i++)
        if (row[i].self) pc_log("sample:   charged %5.1f  %s", row[i].self * pct, row[i].name);
    for (i = 0; i < n && i < 16; i++) callers_line(from_addr, span, group, row[i].name, pct);
}

/* At the program's end: the counts written, each span and group with samples (plat_exit). */
void pc_sample_report(void) {
    HMODULE dbghelp;
    SymInit init = 0;
    SymAddr from_addr = 0;
    SymOpts opts = 0;
    SampleRow *row;
    int span, group;
    if (!S.on) return;
    InterlockedExchange(&S.end, 1);
    InterlockedExchange(&S.span, -1);
    EnterCriticalSection(&S.lock);
    dbghelp = LoadLibraryExW(L"dbghelp.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (dbghelp) {
        init = (SymInit)(void *)GetProcAddress(dbghelp, "SymInitialize");
        from_addr = (SymAddr)(void *)GetProcAddress(dbghelp, "SymFromAddr");
        opts = (SymOpts)(void *)GetProcAddress(dbghelp, "SymSetOptions");
    }
    if (opts) opts(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    if (!init || !init(GetCurrentProcess(), pc_exe_dir(), TRUE)) from_addr = 0;
    row = calloc(4096, sizeof(SampleRow));
    for (span = 0; row && span < SAMPLE_SPANS; span++)
        for (group = 0; group < S.groups; group++)
            if (S.samples[span][group]) report_group(from_addr, row, 4096, span, group);
    free(row);
    LeaveCriticalSection(&S.lock);
}
