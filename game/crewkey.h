/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The key of the pit crew's sealed models (crewpack.h). A build without the fuel trolley has none (crewkey_public.c):
   its sets use their own models only. A build with it has it (a closed file of the author's working repository, linked
   by an option of the build: cmake/sources.cmake; docs/THIRD_PARTY_CONTENT.md). 1 and the key's 32 bytes when this
   build has it, else 0. */
#pragma once

#include <stdint.h>

int crew_pack_key(uint8_t key[32]);
