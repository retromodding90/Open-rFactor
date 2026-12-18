/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The signed file that says where the list server is (docs/MULTIPLAYER.md, "The list server"): one small text of the
   project's site, the only place its address is written. Lines ended by LF alone, in this order, nothing else:

       Open-rFactor servers 1
       number 7
       date 2026-12-20
       list 192.0.2.10 39002 39001
       list 2001:db8::10 39002 39001
       server 192.0.2.20 34297 A permanent server
       key <the signer's public key, 64 hexadecimal digits>
       signature <128 hexadecimal digits>

   A "list" line is a list server in one family with its two ports, a "server" line a permanent server with its query
   port; either may be absent. The addresses are in figures, so that no name is looked up. The signature (Ed25519) is by
   one of the game's two keys (listkeys.h) and covers the words that say what this signature is for, then every byte
   before its own line. The number only goes up: the date is for the person who reads it. */
#pragma once

#include "plat.h"

#include <stddef.h>
#include <stdint.h>

#define LISTFILE_MAX 8192
#define LISTFILE_LISTS 4
#define LISTFILE_SERVERS 32
#define LISTFILE_NAME_MAX 40

typedef struct ListFile {
    uint32_t number;
    char date[11];
    int lists, servers;
    PlatAddr list[LISTFILE_LISTS][2]; /* a list server's address with each of its two ports */
    struct {
        PlatAddr at;
        char name[LISTFILE_NAME_MAX + 1];
    } server[LISTFILE_SERVERS];
    uint8_t key[32];
} ListFile;

/* Its text read strictly, its signature checked against the keys given: 1, or 0 with why. */
int listfile_read(const char *text, size_t n, const uint8_t (*keys)[32], int nkeys, ListFile *f, char *why, size_t cap);
/* The text of f signed with the secret key (Ed25519's 64 bytes) of f->key, for the author's tool: its length, 0 when f
   is not one the reader takes. */
size_t listfile_write(const ListFile *f, const uint8_t secret_key[64], char *out, size_t cap);
