/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What this machine remembers of the multiplayer from one run to the next, in the port's own folder (plat_port_dir;
   docs/MULTIPLAYER.md, "The list server"):
   - player_key.txt: this player's key (Ed25519, made once). Its public half names him to those he meets and signs his
     servers' announces; the private half never leaves this machine;
   - servers_seen.txt: the servers already seen (their query addresses), asked at once when the list opens;
   - players_met.txt: the players met in a session (their keys, names, last addresses): the list asks those who hosted,
     a server opens its router's way towards those who joined one.
   With them a player finds again whom he knows while no list server answers. */
#pragma once

#include "listproto.h"
#include "plat.h"

#include <stddef.h>
#include <stdint.h>

/* The line of a module's log; loopback: only the loopback's addresses are read, kept and given (a test run). */
void netmet_start(void (*log)(const char *line), int loopback);

/* This player's public key (32 bytes; 0: no key), and his signature. */
const uint8_t *netmet_player_key(void);
int netmet_player_sign(const uint8_t *msg, size_t n, uint8_t sig[64]);
void netmet_sign_announce(ListAnnounce *m);

/* The list opens: ask is given the servers already seen, then the players met lately who hosted (met 1). */
void netmet_ask(void (*ask)(const PlatAddr *query, int met));
/* A server answered at this query address. */
void netmet_seen(const PlatAddr *query, double now);
/* A player met, by his key: host 1 his server's query addresses, 0 the addresses of the joiner's list socket. */
void netmet_met(const uint8_t key[32], const char *name, int host, const PlatAddr *addr, int n);
/* A server, at each frame: punch is given the addresses of the players met who may come back, every 15 s. */
void netmet_host_frame(double now, void (*punch)(const PlatAddr *to));
/* No server here any more. */
void netmet_host_over(void);
/* What changed written (also at the program's end). */
void netmet_save(void);
