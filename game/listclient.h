/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The game's side of the list server (docs/MULTIPLAYER.md, "The list server"; its messages,
   listproto.h). It speaks to the list servers the game was given (listclient_places) and to nobody else:
   - the list, while the page that shows it is open: the whole list once, then its changes;
   - a server: announced, kept alive, its other addresses told, closed;
   - the rendezvous: the list server asked to tell a server that this machine wants to reach it, and as a server told
     of the players who do;
   - the Hosting Test;
   - what each of this machine's sockets looks like from outside.
   It sends only what one of these needs: nothing at all when none is under way. The machine's sockets are its
   caller's: a kind of socket is named, a datagram given to send, and what comes in is offered to listclient_input.
   Several list servers may be given, or one under its two families: each is asked on its own, a server's row is known
   by its identifier and its key (ListWho) whoever tells it. One that never answers holds nobody back: only those that
   answered count in the list's state, in what this machine's sockets look like and in the Hosting Test. */
#pragma once

#include "listproto.h"
#include "plat.h"

#include <stdint.h>

#define LISTCLIENT_PLACES 4 /* two list servers, each in IPv4 and IPv6 (a player's own place takes one of the four) */

/* This machine's sockets: the query one (a server's, else the list's), the session's, the Hosting Test's own. */
enum { LC_QUERY = 0, LC_SESSION = 1, LC_TEST = 2, LC_SOCKETS = 3 };

typedef struct ListClientIo {
    /* 1: this socket is open and speaks this family. */
    int (*speaks)(int socket, int v6);
    void (*send)(int socket, const PlatAddr *to, const uint8_t *data, int size);
    /* A server of the list, new or changed; its players and its session alone; gone from the list. */
    void (*row)(const ListRow *row);
    void (*live)(const ListWho *who, int players, int session);
    void (*gone)(const ListWho *who);
    /* A server: a player wants in; socket is the one to send from towards him. */
    void (*peer)(int socket, const PlatAddr *player);
    /* A join: the server was told; its session's socket as the list server sees it (port 0: not known). */
    void (*met)(const PlatAddr *session);
    /* A server: one that anyone reaches, which can introduce players to this one. */
    void (*introducer)(const PlatAddr *query);
    /* An announce signed with this player's key. */
    void (*sign)(ListAnnounce *m);
    void (*random)(void *out, size_t n);
    void (*log)(const char *line);
} ListClientIo;

/* A list server's address in one family, its two ports. */
typedef struct ListPlace {
    PlatAddr at[2];
} ListPlace;

void listclient_start(const ListClientIo *io, const uint8_t identity[32], double keepalive);
int listclient_started(void);
/* The list servers to ask, the ones before forgotten unless they are the same. */
void listclient_places(const ListPlace *place, int n);
/* A datagram of one of the sockets: 1 it was the list server's. */
int listclient_input(int socket, const PlatAddr *from, const uint8_t *data, int size, double now);
void listclient_frame(double now);
/* That socket is another one now (or closed): what was seen of it is forgotten. */
void listclient_moved(int socket);

/* The list opened (or asked whole again), and closed. */
void listclient_open(double now);
void listclient_close(void);
typedef struct ListClientState {
    int places;          /* list servers known */
    int answers;         /* 1 one of them answered, -1 none did, 0 not yet known */
    int whole;           /* the list is whole */
    int servers, others; /* the servers of this version, of any other */
    int refused;         /* the last refusal of a list server, LIST_* (0 none) */
} ListClientState;
void listclient_state(ListClientState *state);

/* This machine's server (its serial is kept here), shown while it is told each second or so; 0: it closes. */
void listclient_announce(const ListRecord *record, double now);

enum { LC_IPV4 = 1, LC_IPV6 = 2 };
/* These servers told of this machine's query socket, in these families. */
void listclient_meet(const ListWho *who, int n, int families);
/* A join: that server told of this machine's session socket, again until the join is over (0). */
void listclient_join(const ListWho *who, double now);

/* The Hosting Test: the two ports (the session's, the query's) to be reached in each family. */
typedef struct ListClientTest {
    int asked; /* a list server took the test */
    int got[2];
} ListClientTest;
void listclient_test(const uint16_t port4[2], const uint16_t port6[2]);
void listclient_test_over(void);
void listclient_test_state(int v6, ListClientTest *test);

/* The addresses this socket is seen under in a family, the first the one to use; their count (0: not known). */
int listclient_seen(int socket, int v6, PlatAddr *out, int max);
/* 1: this machine's router gives that socket another port for each address it sends to (a symmetric NAT). */
int listclient_ports_vary(int socket);
