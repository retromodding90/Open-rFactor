/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The pit crew's sealed models opened (crewpack.h): the tag checked over the whole model before a byte of it is used.
   */
#include "crewpack.h"

#include "crewkey.h"
#include "third_party/monocypher/monocypher.h"

#include <stdlib.h>
#include <string.h>

uint8_t *crew_pack_open(const uint8_t *pack, size_t pack_size, size_t *size) {
    uint8_t key[32], *out;
    uint64_t n = 0;
    int k;
    *size = 0;
    if (!pack || pack_size < CREW_PACK_HEAD || memcmp(pack, CREW_PACK_MAGIC, 8) != 0) return 0;
    for (k = 0; k < 8; k++) n |= (uint64_t)pack[8 + 24 + 16 + k] << (8 * k);
    if (n == 0 || n != pack_size - CREW_PACK_HEAD) return 0;
    if (!crew_pack_key(key)) return 0;
    out = malloc((size_t)n);
    if (!out) {
        crypto_wipe(key, sizeof(key));
        return 0;
    }
    /* the tag checks the whole model and the magic before a byte of it is used */
    if (crypto_aead_unlock(out, pack + 8 + 24, key, pack + 8, pack, 8, pack + CREW_PACK_HEAD, (size_t)n) != 0) {
        crypto_wipe(key, sizeof(key));
        free(out);
        return 0;
    }
    crypto_wipe(key, sizeof(key));
    *size = (size_t)n;
    return out;
}
