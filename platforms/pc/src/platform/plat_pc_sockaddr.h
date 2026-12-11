/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* A network address of the port (PlatAddr, plat.h) as Winsock's struct sockaddr_storage, and back: written once for the
   PC's network (plat_pc_net.c) and the local DHT of the Internet list's tests (tools/netdht/dhtlab.c). */

#include "plat.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <string.h>

/* a as Winsock's address of its family (IPv6 with its scope); returns the address's length for bind and sendto */
static inline int sockaddr_from_plat_addr(const PlatAddr *a, struct sockaddr_storage *ss) {
    memset(ss, 0, sizeof(*ss));
    if (a->v6) {
        struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)ss;
        s6->sin6_family = AF_INET6;
        s6->sin6_port = htons(a->port);
        memcpy(&s6->sin6_addr, a->ip, 16);
        s6->sin6_scope_id = a->scope;
        return (int)sizeof(*s6);
    } else {
        struct sockaddr_in *s4 = (struct sockaddr_in *)ss;
        s4->sin_family = AF_INET;
        s4->sin_port = htons(a->port);
        memcpy(&s4->sin_addr.s_addr, a->ip, 4);
        return (int)sizeof(*s4);
    }
}

/* Winsock's address as the port's; an IPv4 peer seen through a dual-stack socket (::ffff:a.b.c.d) is given as IPv4 */
static inline void plat_addr_from_sockaddr(const struct sockaddr_storage *ss, PlatAddr *a) {
    memset(a, 0, sizeof(*a));
    if (ss->ss_family == AF_INET6) {
        const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)ss;
        static const unsigned char mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        a->port = ntohs(s6->sin6_port);
        if (memcmp(&s6->sin6_addr, mapped, 12) == 0) {
            /* (never one of the port's own sockets, which are IPv6 only: said as IPv4 all the same) */
            memcpy(a->ip, (const unsigned char *)&s6->sin6_addr + 12, 4);
            return;
        }
        memcpy(a->ip, &s6->sin6_addr, 16);
        a->v6 = 1;
        a->scope = s6->sin6_scope_id;
    } else {
        const struct sockaddr_in *s4 = (const struct sockaddr_in *)ss;
        memcpy(a->ip, &s4->sin_addr.s_addr, 4);
        a->port = ntohs(s4->sin_port);
    }
}
