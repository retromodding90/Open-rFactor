/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The pit crew's sealed models (docs/PORTING.md "Animated pit crew", "The fuel trolley of a private build").
 *
 * A model the project may only use inside its program, never as a file anyone can read (a bought model whose licence
 * says so), is shipped sealed: XChaCha20-Poly1305 (Monocypher's crypto_aead_lock) of its binary glTF under the build's
 * own key (crewkey.h). The port opens it in memory only: nothing of it is written to a file, a cache or the log.
 *
 * A pack: "ORFCPAK1", the nonce (24 bytes), the tag (16 bytes), the model's size (8 bytes, little-endian), then the
 * sealed model. The magic is the sealing's associated data: a pack of another format never opens.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define CREW_PACK_MAGIC "ORFCPAK1"
#define CREW_PACK_HEAD (8 + 24 + 16 + 8)

/* The model of a pack read whole into memory: its bytes (malloc'd, *size) when this build has the key and the pack is
   whole; 0 otherwise (no key in this build, not a pack, a pack altered or sealed under another key). */
uint8_t *crew_pack_open(const uint8_t *pack, size_t pack_size, size_t *size);
