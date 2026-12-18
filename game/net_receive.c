/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's datagrams received: the host's, the client's, and the queries of the server list. */

#include "net.h"

#include "build_id.h"
#include "common.h"
#include "lang.h"
#include "listclient.h"
#include "net_internal.h"
#include "netaddr.h"
#include "netauth.h"
#include "netdl.h"
#include "netmet.h"
#include "netrel.h"
#include "netreplay.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "race.h"

#include <string.h>

/* ---- receiving ---- */

void host_datagram(const PlatAddr *from, const uint8_t *d, int n) {
    NetHeader h;
    int off = net_header_read(d, n, &h), type, len, r;
    Peer *pe;
    uint8_t buf[NET_PAYLOAD];
    if (off == -2) {
        refuse(from, NET_REFUSE_VERSION, "Incompatible game versions.");
        return;
    }
    if (off < 0) {
        refused(__func__);
        return;
    }
    /* step 5's rest: the two machines' return's question and answer, whatever the address */
    if (mg_probe_home(from, &h, d + off)) return;
    pe = peer_by_addr(from);
    if (!pe) {
        /* Nothing is kept for an address before it answered the cookie (docs/MULTIPLAYER.md, "The security model"). */
        if (h.type == NET_HELLO) host_hello(from, d + off, h.len);
        else if (h.type == NET_JOIN) host_join(from, d + off, h.len);
        /* step 5: a client of the server this machine took over, from another address than the old server knew */
        else if (h.type == NET_MIGRATE && !h.flags && (pe = mg_peer_by_token(h.token)) != 0) {
            char a[64];
            pe->addr = *from;
            addr_text(from, a, sizeof(a));
            net_say("net: migration: %s follows from %s", pe->name, a);
            mg_host_in(pe, d + off, h.len);
        } else refused(__func__);
        return;
    }
    if (h.type == NET_JOIN) {
        host_join(from, d + off, h.len);
        return;
    }
    if (h.type == NET_HELLO) {
        host_hello(from, d + off, h.len);
        return;
    }
    if (h.token != pe->token) {
        refused(__func__);
        return;
    }
    if (h.type == NET_FACK) {
        /* The downloads' flow's acknowledgement (netflow.h): bare, outside the reliable layer; it shows the peer alive. */
        NetFack a;
        if (h.flags || !net_read_fack(d + off, h.len, &a)) {
            refused(__func__);
            return;
        }
        pe->conn.last_recv = thread_now_s();
        g_fl_in++;
        g_fl_bytes_in += n;
        netdl_host_ack((int)(pe - g_peer), &a);
        return;
    }
    if (h.type == NET_FDATA) {
        refused(__func__);
        return;
    }
    r = netrel_receive(&pe->conn, &h, d + off, thread_now_s());
    if (r == 1) {
        if (h.type == NET_CARS) host_cars_in(pe, d + off, h.len);
        else if (h.type == NET_CLOCK) {
            NetClock c;
            uint8_t pl[NET_PAYLOAD];
            if (net_read_clock(d + off, h.len, &c) && !c.answer) {
                c.answer = 1;
                c.t_server = race_active() ? race_clock() : -1.0;
                send_msg(pe, NET_CLOCK, pl, net_write_clock(pl, NET_PAYLOAD, &c));
            } else if (c.answer) {
                /* Its answer to the server's own question: the round trip to it (the latency of its car's springs). */
                double rt = thread_now_s() - c.t_client;
                if (rt >= 0 && rt < 10) {
                    pe->ping = (float)rt;
                    pe->clk_rtt = rt > 1.0e-5 ? (float)rt : 1.0e-5f;
                    if (pe->ping_best <= 0 || pe->ping < pe->ping_best) pe->ping_best = pe->ping;
                }
            }
        } else if (h.type == NET_BYE) {
            drop_peer(pe, pe->closing ? "booted" : "left", !pe->closing);
        } else if (h.type == NET_MIGRATE) {
            mg_host_in(pe, d + off, h.len);
        } else if (h.type == NET_EVENT) {
            /* outside the reliable order: the effects alone (protocol 15), its own car's */
            NetEvent e;
            if (net_read_event(d + off, h.len, &e) && e.kind == NET_EV_FX && e.slot == pe->slot) fx_in(&e, pe);
            else refused(__func__);
        }
    }
    while (pe->on && netrel_take(&pe->conn, &type, buf, &len)) {
        switch (type) {
        case NET_READY: host_ready(pe, buf, len); break;
        case NET_CHECK: host_check(pe, buf, len); break;
        case NET_FILES: {
            NetFiles f;
            if (net_read_files(buf, len, &f)) netdl_host_in((int)(pe - g_peer), &f);
            else refused(__func__);
            break;
        }
        case NET_CHAT: host_chat(pe, buf, len); break;
        case NET_SEAL: host_seal(pe, buf, len); break;
        case NET_SVM: host_svm(pe, buf, len); break;
        case NET_RPWIN: host_rpwin(pe, buf, len); break;
        case NET_EVENT: {
            NetEvent e;
            if (net_read_event(buf, len, &e) && e.kind == NET_EV_RIDE && e.slot == 255) {
                host_ride(pe, &e);
                break;
            }
            if (!net_read_event(buf, len, &e) || e.slot != pe->slot) {
                refused(__func__);
                break;
            }
            if (e.kind == NET_EV_SWAPAT || e.kind == NET_EV_SWAP || e.kind == NET_EV_SETUP) {
                host_swap(pe, &e);
            } else if (e.kind == NET_EV_CROSSING) {
                cross_in(&e);
                nc_cross(pe, &e);
                broadcast_rel(NET_EVENT, buf, len, pe);
            } else if (e.kind == NET_EV_STATUS) {
                status_in(&e);
                broadcast_rel(NET_EVENT, buf, len, pe);
            } else if (e.kind == NET_EV_STOP) {
                stop_in(&e, buf, len, pe);
            } else if (e.kind == NET_EV_DAMAGE) {
                damage_in(&e, buf, len, pe);
            } else if (e.kind == NET_EV_READY) {
                ready_start_in(&e, pe);
            } else {
                refused(__func__);
            }
            break;
        }
        case NET_BYE: drop_peer(pe, pe->closing ? "booted" : "left", !pe->closing); break;
        case NET_MIGRATE: mg_host_in(pe, buf, len); break;
        default: refused(__func__); break;
        }
    }
}

/* The server's challenge to this machine's join, its nonce answered: its cookie and key kept, the proof sent, the
   channel's key made. */
static void client_challenge(const uint8_t *p, int len) {
    NetChallenge c;
    if (net_read_challenge(p, len, &c) && memcmp(c.nonce, g_nonce, 16) == 0 && memcmp(c.cookie, g_cookie, 16) != 0) {
        memcpy(g_cookie, c.cookie, 16);
        memcpy(g_s_pub, c.pub, NETAUTH_KEY);
        g_s_password = (c.flags & NET_CH_PASSWORD) != 0;
        client_proof(&c);
        /* step 5: the channel's key kept for the connection */
        g_chan_ok = netauth_channel(g_c_secret, c.pub, g_c_pub, c.pub, g_nonce, c.cookie, g_chan);
        g_joined_sent = 0;
    }
}

/* A segment of the downloads' flow (netflow.h): bare, outside the reliable layer; it shows the server alive.
   datagram_bytes: the whole datagram's size (the flow's count). */
static void client_flow_data(const NetHeader *h, const uint8_t *p, int datagram_bytes) {
    static NetFdata fd;
    if (h->flags || !net_read_fdata(p, h->len, &fd)) {
        refused("client_datagram");
        return;
    }
    g_srv.conn.last_recv = thread_now_s();
    g_fl_in++;
    g_fl_bytes_in += datagram_bytes;
    netdl_client_data(&fd);
}

/* A new datagram's message read at once, outside the reliable order (netrel_receive): the cars, the clock, the
   server's goodbye, the backup's, the effects. 0 when this machine left the server. */
static int client_unreliable_in(const NetHeader *h, const uint8_t *p) {
    if (h->type == NET_CARS) client_cars_in(p, h->len);
    else if (h->type == NET_CLOCK) {
        NetClock c;
        uint8_t pl[NET_PAYLOAD];
        if (net_read_clock(p, h->len, &c)) {
            if (c.answer) {
                client_clock(&c);
            } else {
                c.answer = 1;
                c.t_server = race_active() ? race_clock() : -1.0;
                send_msg(&g_srv, NET_CLOCK, pl, net_write_clock(pl, NET_PAYLOAD, &c));
            }
        }
    } else if (h->type == NET_BYE) {
        NetBye b;
        int ok = net_read_bye(p, h->len, &b);
        if (ok && b.reason == 6 && mg_server_moves()) return 0;
        if (ok && b.reason == 7) rejoin_note();
        if (ok && b.reason == 8) {
            /* step 5's rest: the server goes back to the first server (the two machines' return): followed there */
            PlatAddr to;
            memset(&to, 0, sizeof(to));
            to.v6 = b.v6;
            memcpy(to.ip, b.ip, 16);
            to.port = b.port;
            rejoin_to(&to);
        }
        if (ok) {
            /* The server closed (its host left the session or the game): the game's clients only see their
               transport's session gone, "Connection lost". */
            const char *why = b.reason == 2   ? "Connection lost"
                              : b.reason == 8 ? port_tr("The server goes back to the first server: this machine joins it.")
                                              : b.text;
            server_gone(why);
            g_join_state = NET_JOIN_FAILED;
            str_copy(g_join_why, sizeof(g_join_why), why);
            g_srv.token = 0;
            net_close(0);
            return 0;
        }
    } else if (h->type == NET_MIGRATE) {
        mg_client_in(p, h->len);
    } else if (h->type == NET_EVENT) {
        /* outside the reliable order: the effects alone (protocol 15) */
        NetEvent e;
        if (net_read_event(p, h->len, &e) && e.kind == NET_EV_FX) fx_in(&e, 0);
        else refused("client_datagram");
    }
    return 1;
}

/* Protocol 19: the joined server's cars in use (its acceptance, each change). */
static void client_used(const uint8_t *buf, int len) {
    NetUsed u;
    if (!net_read_used(buf, len, &u) || u.nonce) {
        refused("client_datagram");
        return;
    }
    /* (read and checked whatever the choice; with ~MP Used Cars 0 not kept: the game's, nothing marked) */
    if (memcmp(u.sid, g_si.sid, 8) != 0 || !port_on(PORT_MP_USED_CARS)) return;
    if (memcmp(g_ucl.sid, g_si.sid, 8) != 0) {
        used_forget();
        memcpy(g_ucl.sid, g_si.sid, 8);
    }
    g_ucl.nonce = 0;
    used_in(&u);
}

/* A reliable event from the server, in its order. */
static void client_event(const uint8_t *buf, int len) {
    NetEvent e;
    NetSessionEv se;
    if (!net_read_event(buf, len, &e)) {
        refused("client_datagram");
        return;
    }
    if (e.kind == NET_EV_CROSSING) {
        cross_in(&e);
    } else if (e.kind == NET_EV_SESSION && net_read_session_ev(&e, &se)) {
        g_srv_kind = se.session;
        g_srv_how = se.how;
        g_srv_serial = se.serial;
    } else if (e.kind == NET_EV_CONTROL || e.kind == NET_EV_GRID) {
        control_in(&e);
    } else if (e.kind == NET_EV_STATUS) {
        status_in(&e);
    } else if (e.kind == NET_EV_STANDINGS) {
        standings_in(&e);
    } else if (e.kind == NET_EV_PENALTY || e.kind == NET_EV_LAPS || e.kind == NET_EV_MASS) {
        admin_in(&e);
    } else if (e.kind == NET_EV_WEATHER) {
        weather_in(&e);
    } else if (e.kind == NET_EV_SWAPAT || e.kind == NET_EV_SWAP || e.kind == NET_EV_SETUP) {
        client_swap_in(&e);
    } else if (e.kind == NET_EV_STOP) {
        stop_in(&e, buf, len, 0);
    } else if (e.kind == NET_EV_DAMAGE) {
        damage_in(&e, buf, len, 0);
    } else if (e.kind == NET_EV_START) {
        ready_start_in(&e, 0);
    } else if (e.kind == NET_EV_FOLLOW) {
        follow_in(&e);
    }
}

/* The server's goodbye in the reliable order (its boot, its refusal of this car): 0 when this machine left it. */
static int client_bye(const uint8_t *buf, int len) {
    NetBye b;
    if (net_read_bye(buf, len, &b)) {
        int pick = b.reason == 5 && strcmp(b.text, "Unique Vehicle Check") == 0 && port_on(PORT_MP_USED_CARS) &&
                   g_join_state == NET_JOIN_ACCEPTED;
        if (b.reason == 7) rejoin_note();
        if (pick) {
            /* protocol 19: another driver took this car first (the server's check, the game's): the session left
               at once, joined again for CLIENT TEAM SELECT, the car to choose again (main.c); a password server's
               join proved with the key kept */
            g_rejoin.on = g_rejoin.pick = 1;
            addr_text(&g_srv.addr, g_rejoin.addr, sizeof(g_rejoin.addr));
            if (g_upw.on) {
                g_ret_pw.on = 1;
                g_ret_pw.until = thread_now_s() + 150.0;
                memcpy(g_ret_pw.salt, g_upw.salt, NETAUTH_SALT);
                memcpy(g_ret_pw.key, g_upw.key, NETAUTH_KEY);
            }
            net_say("net: the server refuses this car (Unique Vehicle Check: another driver took it first): joining %s again "
                "to choose another", g_rejoin.addr);
        }
        server_gone(b.text[0] ? b.text : "You have been booted");
        /* (the menus at once, not 5 s later: nothing to read on the track) */
        if (pick && g_lost_t > 0) g_lost_t = thread_now_s() - 4.0;
        g_join_state = NET_JOIN_FAILED;
        str_copy(g_join_why, sizeof(g_join_why), b.text);
        g_srv.token = 0;
        net_close(0);
        return 0;
    }
    return 1;
}

/* A reliable message from the server, in its order (netrel_take): 0 when this machine left the server. */
static int client_message(int type, const uint8_t *buf, int len) {
    switch (type) {
    case NET_SESSION: client_session(buf, len); break;
    case NET_MIGRATE: mg_client_in(buf, len); break;
    case NET_VERIFY: client_verify(buf, len); break;
    case NET_FILES: {
        NetFiles f;
        if (net_read_files(buf, len, &f)) netdl_client_in(&f);
        else refused("client_datagram");
        break;
    }
    case NET_VEHICLE: {
        NetVehicle v;
        if (net_read_vehicle(buf, len, &v)) client_vehicle(&v);
        else refused("client_datagram");
        break;
    }
    case NET_SVM: client_svm(buf, len); break;
    case NET_RPASK: client_rpask(buf, len); break;
    case NET_USED: client_used(buf, len); break;
    case NET_EVENT: client_event(buf, len); break;
    case NET_CHAT: {
        NetChat c;
        if (net_read_chat(buf, len, &c)) {
            show(c.text);
            /* The server refused this machine's hot swap: the countdown stops, the car stays its own. */
            if (g_swap_mode && c.from == 255 && strcmp(c.text, "HotSwapping Disallowed") == 0) {
                g_swap_mode = 0;
                race_net_countdown(lang_tr("You Lose Control In:"), "");
                race_net_countdown(lang_tr("You Gain Control In:"), "");
            }
        }
        break;
    }
    case NET_BYE: return client_bye(buf, len);
    default: refused("client_datagram"); break;
    }
    return 1;
}

void client_datagram(const PlatAddr *from, const uint8_t *d, int n) {
    NetHeader h;
    int off = net_header_read(d, n, &h), type, len, r;
    uint8_t buf[NET_PAYLOAD];
    if (!addr_eq(from, &g_srv.addr)) {
        /* step 5: the backup's question, a client's answer to it, the new server's announcement */
        if (g_srv.token && mg_stranger(from, d, n)) return;
        refused(__func__);
        return;
    }
    if (off < 0) {
        if (off == -2 && g_join_state == NET_JOIN_TRYING) {
            str_copy(g_join_why, sizeof(g_join_why), "Incompatible game versions.");
            g_join_state = NET_JOIN_FAILED;
        }
        refused(__func__);
        return;
    }
    if (h.type == NET_CHALLENGE && g_join_state == NET_JOIN_TRYING) {
        client_challenge(d + off, h.len);
        return;
    }
    if (h.type == NET_REFUSE && g_join_state == NET_JOIN_TRYING) {
        NetRefuse rf;
        if (net_read_refuse(d + off, h.len, &rf)) {
            str_copy(g_join_why, sizeof(g_join_why), rf.text[0] ? rf.text : "Refused.");
            g_join_state = NET_JOIN_FAILED;
            net_say("net: join refused: %s", g_join_why);
        }
        return;
    }
    if (h.type == NET_SESSION && g_join_state == NET_JOIN_TRYING && h.token != 0 && !g_srv.token) {
        /* The acceptance is the first message of the connection (reliable 0): its token now known. */
        g_srv.token = h.token;
    }
    if (h.token != g_srv.token || !g_srv.token) {
        refused(__func__);
        return;
    }
    if (h.type == NET_FDATA) {
        client_flow_data(&h, d + off, n);
        return;
    }
    if (h.type == NET_FACK) {
        refused(__func__);
        return;
    }
    r = netrel_receive(&g_srv.conn, &h, d + off, thread_now_s());
    if (r == 1 && !client_unreliable_in(&h, d + off)) return;
    while (g_role == NET_ROLE_CLIENT && netrel_take(&g_srv.conn, &type, buf, &len)) {
        if (!client_message(type, buf, len)) return;
    }
}

int g_list_rdv_n, g_list_intro_n;

static void list_other_version(const PlatAddr *from, int version, const uint8_t *p, int n) {
    int k, head;
    char a[64];
    ListQuery asked = {.source = LQ_LAN, .sent = g_list_sent};
    NetInfo in;
    if (thread_now_s() - g_list_sent > 5.0) return;
    head = net_read_info_head(p, n, &in);
    if (!head || !in.si.name[0]) {
        memset(&in, 0, sizeof(in));
        str_copy(in.si.name, sizeof(in.si.name), "rFactor");
        in.si.max_players = 2;
        in.si.game_port = (uint16_t)(from->port + 100);
    }
    lq_take(from, &asked);
    addr_text(from, a, sizeof(a));
    for (k = 0; k < g_list_n && !(na_host_eq(&g_list[k].addr, from) && g_list[k].version == version &&
                                  g_list[k].si.game_port == in.si.game_port); k++) {
    }
    if (k == g_list_n) {
        if (g_list_n >= LIST_MOST || !LIST_ROOM(g_list, g_list_cap, g_list_n + 1)) return;
        memset(&g_list[g_list_n++], 0, sizeof(g_list[0]));
        net_say("net: list: \"%s\" at %s answers with protocol %d (this one %d, build \"%s\"): listed by its name, its join will be refused "
            "(Incompatible game versions.)", in.si.name, a, version, NET_PROTOCOL, head ? in.si.build : "?");
    }
    memset(&g_list[k].si, 0, sizeof(g_list[k].si));
    str_copy(g_list[k].si.name, sizeof(g_list[k].si.name), in.si.name);
    str_copy(g_list[k].si.rfm, sizeof(g_list[k].si.rfm), in.si.rfm);
    str_copy(g_list[k].si.track, sizeof(g_list[k].si.track), in.si.track);
    g_list[k].si.players = in.si.players;
    g_list[k].si.max_players = in.si.max_players;
    /* (the test words' mark: main.c's joins pass over such a row; never shown) */
    str_copy(g_list[k].si.build, sizeof(g_list[k].si.build), "another version");
    g_list[k].si.game_port = in.si.game_port;
    g_list[k].addr = *from;
    g_list[k].addr.port = g_list[k].si.game_port;
    g_list[k].version = version;
    g_list[k].qaddr = *from;
    g_list[k].source = asked.source;
    g_list[k].ping = (int)((thread_now_s() - asked.sent) * 1000.0 + 0.5);
    netmet_seen(from, thread_now_s());
    list_shown(k);
}

/* A datagram of another protocol's version: only the header was read (its version and type, at the same places in every
   version). A list's answer is listed under its version; a list's query from it gets this server's information (nonce
   0: its payload is not read), which a list of another version can show the same way. Both logged once a second at
   most. */
static void query_other_version(int sock, const PlatAddr *from, const NetHeader *h, const uint8_t *d) {
    static double said_t;
    char a[64];
    uint8_t pl[NET_PAYLOAD];
    if (h->type == NET_INFO && sock == g_lsock) {
        list_other_version(from, h->version, d + NET_HEADER, h->len);
    } else if (h->type == NET_QUERY && g_role == NET_ROLE_HOST && sock == g_qsock) {
        static double bucket_t;
        static int bucket_n;
        NetInfo in;
        if (thread_now_s() - bucket_t >= 1.0) bucket_t = thread_now_s(), bucket_n = 0;
        if (++bucket_n > 20) return;
        if (thread_now_s() - said_t >= 1.0) {
            said_t = thread_now_s();
            addr_text(from, a, sizeof(a));
            net_say("net: list: a query of protocol %d (this one %d) from %s: answered with this server's information", h->version, NET_PROTOCOL, a);
        }
        build_si();
        in.nonce = 0;
        in.si = g_si;
        send_bare(sock, from, NET_INFO, pl, net_write_info(pl, NET_PAYLOAD, &in));
    }
}

/* The server's answer to a list's query (its payload p of len bytes): its information, then its cars in use when the
   query asks for them. */
static void query_answer(int sock, const PlatAddr *from, const uint8_t *p, int len) {
    static double bucket_t;
    static int bucket_n;
    NetQuery q;
    NetInfo in;
    uint8_t pl[NET_PAYLOAD];
    if (!net_read_query(p, len, &q)) return;
    rdv_reached(from, 0);
    /* At most 20 answers a second in all: a query with a forged sender reflects little. */
    if (thread_now_s() - bucket_t >= 1.0) bucket_t = thread_now_s(), bucket_n = 0;
    if (++bucket_n > 20) return;
    build_si();
    in.nonce = q.nonce;
    in.si = g_si;
    send_bare(sock, from, NET_INFO, pl, net_write_info(pl, NET_PAYLOAD, &in));
    if ((q.ask & NET_ASK_USED) && used_on() && sock == g_qsock) {
        /* protocol 19: its cars in use after its information, each part counted in the same 20 a second */
        static NetUsedCar car[NET_USED_MAX];
        int n = used_build(car), parts = n > 0 ? (n + NET_USED_PART - 1) / NET_USED_PART : 1;
        if (bucket_n + parts > 20) return;
        bucket_n += parts;
        used_parts(car, n, q.nonce, 0, sock, from);
    }
}

/* protocol 19: the cars in use of the row the Join page asked (its query's nonce, its server's address) */
static void query_used(const PlatAddr *from, const uint8_t *p, int len) {
    NetUsed u;
    if (!net_read_used(p, len, &u)) return;
    if (g_role != NET_ROLE_NONE || !g_ucl.nonce || u.nonce != g_ucl.nonce || !addr_eq(from, &g_ucl.from)) return;
    used_in(&u);
}

/* A server's answer to the list's query as it came: its information; where the list asked it and how (the list's
   queue: whether it was there, its source, its way, when it was asked). */
typedef struct ListAnswer {
    NetInfo in;
    int queued;
    ListQuery asked;
} ListAnswer;

/* 1 when the answer is not shown: a server that does not take the PC, or this machine's own. */
static int list_answer_hidden(const PlatAddr *from, const NetInfo *in) {
    /* the list's filter of the platforms (~Accept Platforms of the server): this machine is a PC */
    if (!(in->si.bits & NET_SI_ACCEPT_PC)) {
        net_say("net: list: \"%s\" not shown: it does not take the PC", in->si.name);
        return 1;
    }
    if (own_server(in->si.sid, in->si.key, sizeof(in->si.key))) {
        /* this machine's own server, the one it runs (its identifier) or another under its key: never offered (nor
           remembered among the servers seen). The game never shows a host his own server (spec_multijoueur 8.8.1:
           his JOIN tab opens the monitor), and it cannot be joined. */
        static double said;
        if (thread_now_s() - said > 10.0) {
            char a[64];
            addr_text(from, a, sizeof(a));
            net_say("net: list: \"%s\" at %s is %s: not shown", in->si.name, a,
                own_server(in->si.sid, in->si.key, sizeof(in->si.key)) == 1 ? "this machine's own server (its identifier)" : "another server of this machine (its host key)");
            said = thread_now_s();
        }
        return 1;
    }
    return 0;
}

/* Row k is this server's: its identifier and its key (an identifier is public: a copy of it under another key is
   another server). */
static int row_same_server(int k, const NetInfo *in) {
    return sid_set(in->si.sid) && memcmp(g_list[k].si.sid, in->si.sid, sizeof(in->si.sid)) == 0 &&
           memcmp(g_list[k].si.key, in->si.key, LIST_KEY_SHORT) == 0;
}

/* The list's row of the server that answered: the same server, or the same machine's session port; g_list_n when it
   has none. */
static int list_row_of(const PlatAddr *from, const NetInfo *in) {
    int k;
    for (k = 0; k < g_list_n && !row_same_server(k, in); k++) {}
    if (k < g_list_n) return k;
    for (k = 0; k < g_list_n && !(na_host_eq(&g_list[k].qaddr, from) && g_list[k].si.game_port == in->si.game_port); k++) {}
    return k;
}

/* The same server as row k in the other family (its identifier): kept as the row's other way; IPv6 first when both
   answered (docs/MULTIPLAYER.md, "Step 4: IPv6"). 1 when the answer is only that other way (an IPv4 answer of a row
   IPv6 already has). */
static int list_other_family(int k, const PlatAddr *from, const ListAnswer *a) {
    if (k == g_list_n || g_list[k].qaddr.v6 == from->v6 || !row_same_server(k, &a->in) || g_list[k].pend_t > 0) return 0;
    if (!from->v6) {
        /* an IPv4 answer of a row IPv6 already has: its IPv4 way kept for a join that IPv6 does not take */
        int said = g_list[k].alt.port != 0;
        g_list[k].alt = *from;
        g_list[k].alt.port = a->in.si.public_port ? a->in.si.public_port : a->in.si.game_port;
        g_list[k].alt_q = *from;
        if (a->queued) g_list[k].alt_way = a->asked.way;
        netmet_seen(from, thread_now_s());
        if (!said) net_say("net: ipv6: \"%s\" answers in IPv4 too (%s), shown once: IPv6 first", a->in.si.name, way_text(a->asked.way, a->in.si.way));
        return 1;
    }
    /* an IPv6 answer of a row IPv4 had: the row becomes IPv6's, IPv4's kept as the other way */
    g_list[k].alt = g_list[k].addr;
    g_list[k].alt_q = g_list[k].qaddr;
    g_list[k].alt_way = g_list[k].way;
    g_list[k].way = a->asked.way;
    net_say("net: ipv6: \"%s\" answers in IPv6 too, shown once: IPv6 first, IPv4 kept", a->in.si.name);
    return 0;
}

/* Row k for the answer: a new one (k is g_list_n) where it came from and how; an answer that was not queued (a punched
   entry's keepalive, or a late answer) keeps the row's source and way; a queued one gives the row its better way.
   0 when the list is full. */
static int list_row_take(int k, ListAnswer *a) {
    ServerList *s;
    if (k == g_list_n) {
        if (g_list_n >= LIST_MOST || !LIST_ROOM(g_list, g_list_cap, g_list_n + 1)) return 0;
        memset(&g_list[g_list_n++], 0, sizeof(g_list[0]));
        g_list[k].source = a->asked.source;
        g_list[k].way = a->asked.way;
        g_list[k].kept = thread_now_s();
        return 1;
    }
    s = &g_list[k];
    if (!a->queued) {
        a->asked.source = s->source;
        a->asked.way = s->way;
        s->kept = thread_now_s();
    } else if (s->pend_t > 0 || a->asked.way > s->way) {
        s->way = a->asked.way;
    }
    return 1;
}

/* A server reached by hole punching, counted for the list's note. */
static void count_way(int way) {
    g_list_rdv_n += way == LW_RDV;
    g_list_intro_n += way == LW_INTRO;
}

/* Row k as the server answered: its information, its addresses, its ping. */
static void list_row_fill(int k, const PlatAddr *from, const ListAnswer *a, int fresh) {
    if (!fresh && g_list[k].pend_t > 0) {
        char t[64];
        addr_text(from, t, sizeof(t));
        net_say("net: list: \"%s\" at %s answers, %.2f s after the list server named it, ping %d ms; reached %s", a->in.si.name, t,
            thread_now_s() - g_list[k].pend_t, (int)((thread_now_s() - a->asked.sent) * 1000.0 + 0.5), way_text(a->asked.way, a->in.si.way));
        count_way(a->asked.way);
    }
    g_list[k].pend_t = g_list[k].gone_t = 0;
    g_list[k].si = a->in.si;
    g_list[k].addr = *from;
    g_list[k].addr.port = a->in.si.game_port;
    g_list[k].qaddr = *from;
    g_list[k].version = NET_PROTOCOL;
    if (a->queued || fresh) g_list[k].ping = (int)((thread_now_s() - a->asked.sent) * 1000.0 + 0.5);
    memset(&g_list[k].via, 0, sizeof(g_list[k].via));
}

/* Found through the Internet: row k joined at its session port as the Internet sees it; an introduced server at the
   address its introducer saw, through the same introducer; a server answering directly helps the hosting tests of
   others. */
static void list_row_way(int k, const PlatAddr *from, const ListAnswer *a) {
    PlatAddr via, game;
    int internet = a->asked.source != LQ_LAN;
    if (introduced_of(from, &via, &game)) {
        g_list[k].via = via;
        if (game.port) g_list[k].addr = game;
    } else {
        /* (the session's public port is its family's: IPv4's router or NAT, IPv6's firewall on a test's loopback) */
        uint16_t pub = from->v6 ? a->in.si.public_port6 : a->in.si.public_port;
        if (internet && pub) g_list[k].addr.port = pub;
        /* (a server behind a router that lets nobody in introduces nobody) */
        if (internet && a->asked.way == LW_DIRECT && (a->in.si.way == NET_WAY_OPEN || a->in.si.way == NET_WAY_ROUTER)) introducer_add(from);
    }
}

/* A new row k said in the log, with how it was reached. */
static void list_fresh_say(int k, const ListAnswer *a) {
    char t[64];
    addr_text(&g_list[k].addr, t, sizeof(t));
    net_say("net: list: \"%s\" at %s, %s, %s, %d/%d players, ping %d ms, from %s%s; reached %s, %.1f s after the list opened", a->in.si.name, t,
        a->in.si.track, a->in.si.rfm, a->in.si.players, a->in.si.max_players, g_list[k].ping, k_lq_name[g_list[k].source],
        memcmp(a->in.si.identity, g_identity, 32) == 0 ? "" : " (another version)", way_text(a->asked.way, a->in.si.way),
        g_list_t0 > 0 ? thread_now_s() - g_list_t0 : 0.0);
    count_way(a->asked.way);
}

/* A server's answer to the list's query (its payload p of len bytes): its row found or added, its ways, shown. */
static void list_info_in(const PlatAddr *from, const uint8_t *p, int len) {
    ListAnswer a;
    int k, fresh;
    if (!net_read_info(p, len, &a.in) || a.in.nonce != g_list_nonce) return;
    a.asked = (ListQuery){.source = LQ_LAN, .way = LW_DIRECT, .sent = g_list_sent};
    a.queued = lq_take(from, &a.asked);
    if (list_answer_hidden(from, &a.in)) return;
    k = list_row_of(from, &a.in);
    if (list_other_family(k, from, &a)) return;
    fresh = k == g_list_n;
    if (!list_row_take(k, &a)) return;
    list_row_fill(k, from, &a, fresh);
    list_row_way(k, from, &a);
    netmet_seen(from, thread_now_s());
    if (fresh) list_fresh_say(k, &a);
    list_shown(k);
}

/* The list's answers (a client's query socket) and the server's query port. */
void query_in(int sock, const PlatAddr *from, const uint8_t *d, int n) {
    NetHeader h;
    int off;
    /* (the list server's messages share the socket, under their own magic) */
    if (listclient_input(LC_QUERY, from, d, n, thread_now_s())) return;
    off = net_header_read(d, n, &h);
    if (off >= 0 && h.type == NET_NAT) {
        nat_in(sock, 0, from, d + off, h.len);
        return;
    }
    if (off == -2) {
        query_other_version(sock, from, &h, d);
        return;
    }
    if (off < 0) return;
    if (h.type == NET_QUERY && g_role == NET_ROLE_HOST) query_answer(sock, from, d + off, h.len);
    else if (h.type == NET_USED && sock == g_lsock) query_used(from, d + off, h.len);
    else if (h.type == NET_INFO) list_info_in(from, d + off, h.len);
}
