/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* Non-cryptographic hashes, written once: FNV-1a in 32 and 64 bits (each byte xored in, then a product by the FNV
   prime), and a 32-bit integer mix. Tables, caches' keys and fingerprints rely on their exact values: never change
   them. */

#include <stddef.h>
#include <stdint.h>

#define FNV1A32_START 2166136261u
#define FNV1A64_START 0xCBF29CE484222325ull

/* FNV-1a of n bytes, from h (FNV1A32_START, or the hash of what came before) */
static inline uint32_t fnv1a32(uint32_t h, const void *data, size_t n) {
    const uint8_t *b = data;
    size_t i;
    for (i = 0; i < n; i++) h = (h ^ b[i]) * 16777619u;
    return h;
}

/* FNV-1a of a text's bytes, from FNV1A32_START */
static inline uint32_t fnv1a32_text(const char *s) {
    uint32_t h = FNV1A32_START;
    while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

/* FNV-1a of n bytes in 64 bits, from h (FNV1A64_START, or the hash of what came before) */
static inline uint64_t fnv1a64(uint64_t h, const void *data, size_t n) {
    const uint8_t *b = data;
    size_t i;
    for (i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

/* A 32-bit integer's bits mixed (xor-shifts and two odd products): neighbouring integers give unrelated values. */
static inline uint32_t hash32_mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}
