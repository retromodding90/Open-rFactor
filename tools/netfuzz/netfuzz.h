/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the fuzz targets' files share (netfuzz.c runs them, listfuzz.c holds the list server's). */
#pragma once

#include "plat.h"

#include <stdint.h>

/* An invariant: the run stops and the input is kept when it does not hold (netfuzz.c). */
void must(int cond, const char *what);

/* The list server's messages (game/listproto.c). A sample of each kind, i from 0: its size, 0 after the last one. */
int listfuzz_sample(int i, uint8_t *out, int room);
/* An input read by every reader: 1 one of them took it. */
int listfuzz_message(const uint8_t *data, int size);
/* An input given to the game's side (game/listclient.c) as a list server's datagram, its first byte saying to which
   socket, from which address, and what the machine does meanwhile. */
int listfuzz_client(const uint8_t *data, int size);

/* An input read as the list servers' file (game/listfile.c), after its key and its signature are put under it, so that
   what stands behind the signature is reached too: 1 it was taken. */
int listfuzz_file(const uint8_t *data, int size);

/* The addresses the list server's targets speak from and to: i from 0 to 7, the odd ones in IPv6. */
enum { LISTFUZZ_PEOPLE = 8 };
PlatAddr listfuzz_address(int i);
