/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* Non-cryptographic hashes, written once: FNV-1a in 32 and 64 bits (each byte xored in, then a product by the FNV
   prime), a 32-bit integer mix, and a 64-bit hash of large blocks taken 8 bytes at a time (hash64_words). Tables, caches' keys and fingerprints rely on their exact values: never change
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

/* A large block's hash (the scene cache's buffers, track_cache.c), some ten times FNV-1a's speed: each 8-byte word
   (little-endian, the last ones padded with zeros) multiplied by an odd constant, xored in, the state turned by 31 bits
   and multiplied by another; the length and a last mix at the end. It tells a block changed or damaged, not one made
   to collide. */
static inline uint64_t hash64_words(const void *data, size_t n) {
    const uint8_t *b = data;
    uint64_t h = 0x9E3779B97F4A7C15ull, w;
    size_t i, k;
    for (i = 0; i + 8 <= n; i += 8) {
        w = 0;
        for (k = 0; k < 8; k++) w |= (uint64_t)b[i + k] << (8 * k);
        h ^= w * 0xFF51AFD7ED558CCDull;
        h = ((h << 31) | (h >> 33)) * 0xC4CEB9FE1A85EC53ull;
    }
    if (i < n) {
        w = 0;
        for (k = 0; i + k < n; k++) w |= (uint64_t)b[i + k] << (8 * k);
        h ^= w * 0xFF51AFD7ED558CCDull;
        h = ((h << 31) | (h >> 33)) * 0xC4CEB9FE1A85EC53ull;
    }
    h ^= (uint64_t)n;
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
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
