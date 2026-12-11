/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the standalone drivers of the fuzz targets share (tools/netfuzz/netfuzz.c and tools/filefuzz/filefuzz.c; their
   libFuzzer builds use neither): a seeded sequence of random numbers, and the guarded area, where an input is copied so
   that it ends where a page that cannot be read begins: a read past the input stops the run at once. */
#pragma once

#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

/* The random sequence: a 64-bit linear congruential generator (Knuth's MMIX constants), its 31 high bits. The driver
   sets g_rng, the seed, once at its start. */
static uint64_t g_rng;
static uint32_t rnd(void) {
    g_rng = g_rng * 6364136223846793005ull + 1442695040888963407ull;
    return (uint32_t)(g_rng >> 33);
}

/* The guarded area: g_page_size readable bytes at g_page, then a page that cannot be read. */
static uint8_t *g_page;
static size_t g_page_size;

/* The system's page size. */
static size_t system_page_size(void) {
#ifdef _WIN32
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwPageSize;
#else
    return (size_t)sysconf(_SC_PAGESIZE);
#endif
}

/* The guarded area made: size readable bytes (a whole number of pages) and the page after them that cannot be read. */
static void guard_init(size_t size) {
    size_t page = system_page_size();
    g_page_size = size;
#ifdef _WIN32
    {
        DWORD old;
        g_page = VirtualAlloc(0, size + page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        VirtualProtect(g_page + size, page, PAGE_NOACCESS, &old);
    }
#else
    g_page = mmap(0, size + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mprotect(g_page + size, page, PROT_NONE);
#endif
}

/* The input d of n bytes copied to the end of the guarded area. */
static const uint8_t *guarded(const uint8_t *d, size_t n) {
    uint8_t *p = g_page + g_page_size - n;
    memcpy(p, d, n);
    return p;
}
