/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What netfuzz's targets of step 4 link against without the platform: game/netgate.c's sockets (never called by its
   readers, which are all the fuzz reaches); common.c is the game's, built as for the harness (no platform behind it). */
#include "plat.h"
#include "port.h"

#include <string.h>

int plat_udp_open(const PlatAddr *at, int flags) {
    (void)at;
    (void)flags;
    return -1;
}

int plat_udp_send(int sock, const PlatAddr *to, const void *data, int size) {
    (void)sock;
    (void)to;
    (void)data;
    (void)size;
    return -1;
}

int plat_udp_recv(int sock, PlatAddr *from, void *buf, int cap) {
    (void)sock;
    (void)from;
    (void)buf;
    (void)cap;
    return -1;
}

void plat_udp_close(int sock) {
    (void)sock;
}

int plat_random(void *out, size_t n) {
    memset(out, 7, n);
    return 1;
}

int plat_net_gateway(PlatAddr *gateway, PlatAddr *local) {
    (void)gateway;
    (void)local;
    return 0;
}

int plat_net_gateway6(PlatAddr *gateway, PlatAddr *local) {
    (void)gateway;
    (void)local;
    return 0;
}

int plat_tcp_connect(const PlatAddr *to) {
    (void)to;
    return -1;
}

int plat_tcp_state(int h) {
    (void)h;
    return -1;
}

int plat_tcp_send(int h, const void *data, int n) {
    (void)h;
    (void)data;
    (void)n;
    return -1;
}

int plat_tcp_recv(int h, void *buf, int cap) {
    (void)h;
    (void)buf;
    (void)cap;
    return -1;
}

void plat_tcp_close(int h) {
    (void)h;
}

/* (common.c's only choice: the rain tyre's name in the menus' language) */
int port_on(PortChoice c) {
    (void)c;
    return 0;
}
