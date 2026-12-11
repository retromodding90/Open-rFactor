/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The PC's report of a crash and its watch of the start (a port tool, not the game's; docs/PORTING_PC.md, "The crash
   report and the start's watch").
   - A crash, an exception nothing handled (an access violation, a division by zero, a stack overflow...), is written in
     log.txt before Windows ends the program: its kind, where (module+offset), the address read or written, the thread,
     the start's step when the start was under way, and the calls that led there (module+offset each: the build's
     rfpc.pdb names them); then a small minidump, crash.dmp beside log.txt, when the system's dbghelp.dll is there.
   - The start's steps (plat_watch_step, main.c start_step): one that lasts is said again in log.txt at 10, 30 and 60
     seconds and then each minute, with where the main thread is, so that a window still black before its first picture
     names its step and shows whether the program moves or waits. A step's parts (pc_watch_substep: the window and the
     renderer's, each part of Vulkan's start) are said and watched the same way.
   - A crash in a Vulkan layer's library (an overlay of another program) or in the Vulkan loader is said with the
     layer's name (plat_pc_vklayers.c).
   The lines are appended to log.txt by this file itself (one write each, never through main.c's writer, whose state the
   crash may have broken and which another thread must not use). */
#include "pc.h"

#include <stdio.h>
#include <string.h>

#include <windows.h>

#include <dbghelp.h>

/* ---- the lines ---- */

/* A line appended to log.txt (plat_port_dir) in one write, and echoed to the console and the debugger. Nothing that
   allocates: it may run in a crash. */
static void watch_line(const char *line) {
    char path[1024];
    wchar_t wpath[1024];
    char text[2048];
    HANDLE f;
    int n = snprintf(text, sizeof(text), "%s\n", line);
    if (n < 0) return;
    if (n >= (int)sizeof(text)) n = (int)sizeof(text) - 1;
    plat_log_echo(line);
    snprintf(path, sizeof(path), "%s/log.txt", plat_port_dir());
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, (int)(sizeof(wpath) / sizeof(wpath[0])))) return;
    f = CreateFileW(wpath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    {
        DWORD written;
        WriteFile(f, text, (DWORD)n, &written, 0);
    }
    CloseHandle(f);
}

/* The module loaded in the process (the program or a library) whose image holds an address, or 0. */
static HMODULE module_of(uintptr_t a) {
    HMODULE m = 0;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)a, &m))
        return 0;
    return m;
}

/* An address as module+offset (rfpc.exe+0x1a2b3c), or its plain value outside every module. */
static void address_name(uintptr_t a, char *out, size_t cap) {
    HMODULE m = module_of(a);
    wchar_t wpath[MAX_PATH];
    char name[MAX_PATH];
    const wchar_t *base;
    DWORD n;
    if (!m) {
        snprintf(out, cap, "0x%llx", (unsigned long long)a);
        return;
    }
    n = GetModuleFileNameW(m, wpath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) wpath[0] = 0;
    base = wcsrchr(wpath, L'\\');
    base = base ? base + 1 : wpath;
    if (!WideCharToMultiByte(CP_UTF8, 0, base, -1, name, (int)sizeof(name), 0, 0)) snprintf(name, sizeof(name), "?");
    snprintf(out, cap, "%s+0x%llx", name, (unsigned long long)(a - (uintptr_t)m));
}

/* The addresses given, named, after a lead ("crash: calls: "), in lines of log.txt's length. */
static void addresses_lines(const char *lead, const uintptr_t *pcs, int n) {
    char line[1024];
    size_t at = (size_t)snprintf(line, sizeof(line), "%s", lead);
    int i;
    for (i = 0; i < n; i++) {
        char one[300];
        address_name(pcs[i], one, sizeof(one));
        if (at + strlen(one) + 3 >= sizeof(line)) {
            watch_line(line);
            at = (size_t)snprintf(line, sizeof(line), "%s(more) ", lead);
        }
        at += (size_t)snprintf(line + at, sizeof(line) - at, "%s%s", i ? ", " : "", one);
    }
    watch_line(line);
}

/* ---- the start's watch ---- */

static CRITICAL_SECTION g_lock;
static int g_lock_made;
static char g_step[160];         /* the start's step under way, with its part; empty once the start is over */
static ULONGLONG g_step_at;      /* its beginning (GetTickCount64) */
static int g_step_said;          /* how many times it was said again */
static volatile LONG g_watch_end; /* the start is over: the watch's thread ends */
static HANDLE g_main;             /* the main thread (the start's), to see where it is */
static DWORD g_main_id;
static ULONG_PTR g_main_lo, g_main_hi; /* its stack's bounds */
static uintptr_t g_exe_lo, g_exe_hi;   /* rfpc.exe's image in memory */
/* The step's parts (pc_watch_substep), the main thread's alone: the step without its part, the part before and its
   beginning (thread_now_us; the step's own beginning before its first part). */
static char g_main_step[96], g_part_before[96];
static uint64_t g_part_before_at;

/* The seconds after which a step is said again: 10, 30, 60, then each minute. */
static ULONGLONG step_due(int said) {
    static const ULONGLONG first[3] = {10, 30, 60};
    return said < 3 ? first[said] : 60 + 60 * (ULONGLONG)(said - 2);
}

/* rfpc.exe's image (its base and size from its PE header): the addresses on a stack that may be its calls. */
static void exe_range(void) {
    const unsigned char *base = (const unsigned char *)GetModuleHandleW(0);
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt;
    if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    g_exe_lo = (uintptr_t)base;
    g_exe_hi = g_exe_lo + nt->OptionalHeader.SizeOfImage;
}

/* Where the main thread is: its instruction, and the addresses of rfpc.exe on the top of its stack, newest first (its
   calls under way, and some older values a call left there). The thread is stopped only to read its registers and
   copy its stack's top: nothing that takes a lock is done meanwhile. */
static int main_where(uintptr_t *pcs, int max) {
    static uintptr_t top[2048];
    CONTEXT c;
    size_t words = 0, i;
    int n = 0;
    memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_CONTROL;
    if (SuspendThread(g_main) == (DWORD)-1) return 0;
    if (GetThreadContext(g_main, &c) && c.Rsp >= g_main_lo && c.Rsp < g_main_hi) {
        words = (g_main_hi - c.Rsp) / sizeof(uintptr_t);
        if (words > sizeof(top) / sizeof(top[0])) words = sizeof(top) / sizeof(top[0]);
        memcpy(top, (const void *)c.Rsp, words * sizeof(uintptr_t));
    }
    ResumeThread(g_main);
    if (!c.Rip) return 0;
    pcs[n++] = (uintptr_t)c.Rip;
    for (i = 0; i < words && n < max; i++) {
        if (top[i] >= g_exe_lo && top[i] < g_exe_hi && top[i] != pcs[n - 1]) pcs[n++] = top[i];
    }
    return n;
}

static DWORD WINAPI watch_thread(LPVOID arg) {
    (void)arg;
    while (!g_watch_end) {
        char step[sizeof(g_step)];
        ULONGLONG at, now;
        int said;
        Sleep(1000);
        EnterCriticalSection(&g_lock);
        memcpy(step, g_step, sizeof(step));
        at = g_step_at;
        said = g_step_said;
        LeaveCriticalSection(&g_lock);
        now = GetTickCount64();
        if (!step[0] || now - at < step_due(said) * 1000) continue;
        {
            uintptr_t pcs[24];
            char line[400];
            int n = main_where(pcs, 24);
            snprintf(line, sizeof(line), "start: %s still under way after %llu s; the main thread at: ", step,
                     (unsigned long long)((now - at) / 1000));
            addresses_lines(line, pcs, n);
        }
        EnterCriticalSection(&g_lock);
        if (g_step_at == at) g_step_said = said + 1;
        LeaveCriticalSection(&g_lock);
    }
    return 0;
}

void plat_watch_step(const char *what) {
    if (!g_lock_made) {
        HANDLE t;
        InitializeCriticalSection(&g_lock);
        g_lock_made = 1;
        g_main_id = GetCurrentThreadId();
        GetCurrentThreadStackLimits(&g_main_lo, &g_main_hi);
        exe_range();
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main,
                            THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
            t = CreateThread(0, 64 * 1024, watch_thread, 0, 0, 0);
            if (t) CloseHandle(t);
        }
    }
    EnterCriticalSection(&g_lock);
    snprintf(g_step, sizeof(g_step), "%s", what ? what : "");
    g_step_at = GetTickCount64();
    g_step_said = 0;
    LeaveCriticalSection(&g_lock);
    snprintf(g_main_step, sizeof(g_main_step), "%s", what ? what : "");
    g_part_before[0] = 0;
    g_part_before_at = thread_now_us();
    if (!what) InterlockedExchange(&g_watch_end, 1);
}

void pc_watch_substep(const char *what) {
    uint64_t now = thread_now_us();
    char took[160];
    if (!g_lock_made || g_watch_end || !g_main_step[0]) return;
    if (g_part_before[0])
        snprintf(took, sizeof(took), "%s: %.1f ms", g_part_before, (double)(now - g_part_before_at) / 1000.0);
    else snprintf(took, sizeof(took), "%.1f ms after the step began", (double)(now - g_part_before_at) / 1000.0);
    pc_log("start: %s: %s, at %.2f s (%s)", g_main_step, what, (double)now * 1.0e-6, took);
    snprintf(g_part_before, sizeof(g_part_before), "%s", what);
    g_part_before_at = now;
    EnterCriticalSection(&g_lock);
    snprintf(g_step, sizeof(g_step), "%s: %s", g_main_step, what);
    g_step_at = GetTickCount64();
    g_step_said = 0;
    LeaveCriticalSection(&g_lock);
}

/* ---- the crash ---- */

static volatile LONG g_crashed;
static DWORD g_fault_id;                /* the thread that faulted (the report may be another's: a stack overflow) */
static ULONG_PTR g_fault_lo, g_fault_hi; /* its stack's bounds */

static const char *exception_name(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "an access violation";
    case EXCEPTION_STACK_OVERFLOW: return "a stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "an integer division by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "an illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION: return "a privileged instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "a page that could not be read (the disk)";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "an array's bounds exceeded";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "a misaligned access";
    case EXCEPTION_BREAKPOINT: return "a breakpoint";
    case 0xC0000409: return "a failed check of the C library (stack buffer overrun or invalid parameter)";
    case 0xC0000374: return "a damaged heap";
    default: return "an exception";
    }
}

/* The calls that led to the crash: the faulting thread's stack unwound from its context by the system's tables of the
   functions (RtlVirtualUnwind). A function without one is a leaf or a stack probe, which may have pushed a few words:
   its return address is the first word on the stack's top that falls inside a module (8 words looked at). */
static int stack_unwind(const CONTEXT *from, uintptr_t *pcs, int max) {
    CONTEXT c = *from;
    int n = 0;
    while (n < max && c.Rip && c.Rsp >= g_fault_lo && c.Rsp < g_fault_hi) {
        DWORD64 image = 0, frame = 0;
        PVOID handler = 0;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &image, 0);
        pcs[n++] = (uintptr_t)c.Rip;
        if (f) {
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, f, &c, &handler, &frame, 0);
        } else {
            int words = 0;
            do {
                c.Rip = *(const DWORD64 *)c.Rsp;
                c.Rsp += 8;
            } while (++words < 8 && c.Rsp < g_fault_hi && !module_of((uintptr_t)c.Rip));
        }
    }
    return n;
}

/* A small minidump (the threads' stacks, the modules) beside log.txt, when the system's dbghelp.dll is there. */
static void crash_dump(EXCEPTION_POINTERS *ep) {
    typedef BOOL(WINAPI * WriteDump)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                     PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    HMODULE dbghelp = LoadLibraryExW(L"dbghelp.dll", 0, LOAD_LIBRARY_SEARCH_SYSTEM32);
    WriteDump write = dbghelp ? (WriteDump)(void *)GetProcAddress(dbghelp, "MiniDumpWriteDump") : 0;
    MINIDUMP_EXCEPTION_INFORMATION mei;
    char path[1024], line[1200];
    wchar_t wpath[1024];
    HANDLE f;
    BOOL ok;
    if (!write) return;
    snprintf(path, sizeof(path), "%s/crash.dmp", plat_port_dir());
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, (int)(sizeof(wpath) / sizeof(wpath[0])))) return;
    f = CreateFileW(wpath, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (f == INVALID_HANDLE_VALUE) return;
    mei.ThreadId = g_fault_id;
    mei.ExceptionPointers = ep;
    mei.ClientPointers = FALSE;
    ok = write(GetCurrentProcess(), GetCurrentProcessId(), f, MiniDumpNormal, &mei, 0, 0);
    CloseHandle(f);
    snprintf(line, sizeof(line), "crash: %s %s", ok ? "minidump written:" : "no minidump written in", path);
    watch_line(line);
}

/* What the crash's module is to Vulkan (an overlay's layer, the loader: plat_pc_vklayers.c), else the first layer the
   calls passed through, said after the crash's line. */
static void vulkan_module_line(uintptr_t at, const uintptr_t *pcs, int n) {
    wchar_t path[MAX_PATH];
    char what[900], line[1000];
    HMODULE m = module_of(at);
    int i;
    if (m && GetModuleFileNameW(m, path, MAX_PATH) && pc_vk_module_named(path, what, sizeof(what))) {
        snprintf(line, sizeof(line), "crash: in %s", what);
        watch_line(line);
        return;
    }
    for (i = 0; i < n; i++) {
        m = module_of(pcs[i]);
        if (!m || !GetModuleFileNameW(m, path, MAX_PATH) || pc_vk_module_named(path, what, sizeof(what)) != 1) continue;
        snprintf(line, sizeof(line), "crash: the calls pass through %s", what);
        watch_line(line);
        return;
    }
}

static void crash_report(EXCEPTION_POINTERS *ep) {
    const EXCEPTION_RECORD *r = ep->ExceptionRecord;
    char line[1200], where[300], step[sizeof(g_step)] = "";
    uintptr_t pcs[32];
    int n;
    address_name((uintptr_t)r->ExceptionAddress, where, sizeof(where));
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        ULONG_PTR how = r->ExceptionInformation[0];
        snprintf(line, sizeof(line), "crash: %s (0x%08lx) at %s, %s address 0x%llx", exception_name(r->ExceptionCode),
                 (unsigned long)r->ExceptionCode, where, how == 0 ? "reading" : how == 1 ? "writing" : "running at",
                 (unsigned long long)r->ExceptionInformation[1]);
    } else {
        snprintf(line, sizeof(line), "crash: %s (0x%08lx) at %s", exception_name(r->ExceptionCode),
                 (unsigned long)r->ExceptionCode, where);
    }
    watch_line(line);
    n = stack_unwind(ep->ContextRecord, pcs, 32);
    vulkan_module_line((uintptr_t)r->ExceptionAddress, pcs, n);
    if (g_lock_made) {
        /* no lock taken: the crash may be the main thread's, inside plat_watch_step */
        memcpy(step, g_step, sizeof(step));
        step[sizeof(step) - 1] = 0;
    }
    snprintf(line, sizeof(line), "crash: in the %s thread (%lu)%s%s%s",
             g_fault_id == g_main_id ? "main" : "another", (unsigned long)g_fault_id,
             step[0] ? ", during the start's step: " : "", step, g_watch_end || !g_lock_made ? ", after the start" : "");
    watch_line(line);
    addresses_lines("crash: calls, the newest first: ", pcs, n);
    crash_dump(ep);
    watch_line("crash: Open-rFactor ends here; please send log.txt (and crash.dmp when it is there) with what you did");
}

/* A stack overflow leaves no room on its own stack: its report is written by another thread, which waits for it. */
static DWORD WINAPI crash_thread(LPVOID arg) {
    crash_report((EXCEPTION_POINTERS *)arg);
    return 0;
}

static LONG WINAPI crash_filter(EXCEPTION_POINTERS *ep) {
    if (InterlockedExchange(&g_crashed, 1)) return EXCEPTION_CONTINUE_SEARCH;
    g_fault_id = GetCurrentThreadId();
    GetCurrentThreadStackLimits(&g_fault_lo, &g_fault_hi);
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW) {
        HANDLE t = CreateThread(0, 256 * 1024, crash_thread, ep, 0, 0);
        if (t) {
            WaitForSingleObject(t, 30000);
            CloseHandle(t);
        }
    } else {
        crash_report(ep);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void pc_crash_install(void) {
    SetUnhandledExceptionFilter(crash_filter);
}
