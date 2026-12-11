/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A build without the fuel trolley (the default; the public sources' only one): no key, so no sealed model opens
   (crewpack.h); the crew sets keep their own models. */
#include "crewkey.h"

int crew_pack_key(uint8_t key[32]) {
    (void)key;
    return 0;
}
