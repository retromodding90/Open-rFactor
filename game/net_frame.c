/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's frame: what the session does at each frame of the game, the server's and the client's. */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "dedicated.h"
#include "net_internal.h"
#include "netauth.h"
#include "netdl.h"
#include "netfind.h"
#include "netflow.h"
#include "netrel.h"
#include "netreplay.h"
#include "particles.h"
#include "physics.h"
#include "plat.h"
#include "port.h"
#include "profile.h"
#include "race.h"
#include "replay.h"
#include "settings.h"
#include "weather.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The session's other regular messages, quicker with the modern network for what the clients show (none is a rule of
   the race): the clock's questions (the game's each second, 11.1: 4 a second, the remote cars on a clock that has
   more answers to choose the shortest round trip from), the standings at a change (0.5 s at most before: 0.1 s), the
   local yellows while they move (0.25 s at most before: 0.1 s). The cars' effects go with each relay, the weather (it
   changes over minutes) and the backup's state (no display) keep their pace. */
#define CLOCK_ASK_GAP 0.25

/* The clock (spec_multijoueur 11.1). */
static uint32_t g_clock_seq;

static double g_clock_ask_t;

static int g_test_pit_serial = -1;

static unsigned char g_test_pit_asked[NET_SLOTS];

static double g_quit_t0;

static double g_cut_t0;

/* ---- the frame ---- */

static void client_join_steps(double now) {
    uint8_t pl[NET_PAYLOAD];
    if (g_join_state != NET_JOIN_TRYING) return;
    /* a join through the rendezvous: the session's way opened first (bounded, below); the same once the session's port
       stays silent while the list's answered */
    if (!g_cookie[0] && !g_cookie[1] && !g_cookie[2] && !g_cookie[3]) rdv_join_late(now);
    rdv_join_steps(now);
    /* The join page's 8 s: "Join timed out." The same server's other family first (IPv4 after IPv6: 4 s without its
       answer). */
    if (now - g_join_t0 > 4.0 && !g_cookie[0] && !g_cookie[1] && !g_cookie[2] && !g_cookie[3] && join_try_alt(now)) return;
    if (now - g_join_t0 > 8.0) {
        str_copy(g_join_why, sizeof(g_join_why), "Join timed out.");
        g_join_state = NET_JOIN_FAILED;
        net_say("net: Join timed out.");
        return;
    }
    if (now - g_hello_t < 0.5) return;
    g_hello_t = now;
    if (!g_cookie[0] && !g_cookie[1] && !g_cookie[2] && !g_cookie[3]) {
        NetHello h;
        memset(&h, 0, sizeof(h));
        memcpy(h.identity, g_identity, 32);
        h.platform = 1;
        h.spectator = net_option("Spectator Mode", 0) > 0.5f;
        memcpy(h.nonce, g_nonce, 16);
        memcpy(h.pub, g_c_pub, NETAUTH_KEY);
        send_bare(g_sock, &g_srv.addr, NET_HELLO, pl, net_write_hello(pl, NET_PAYLOAD, &h));
    } else {
        NetJoin j;
        char name[64], team[8], cls[8];
        char v[16];
        memset(&j, 0, sizeof(j));
        memcpy(j.nonce, g_nonce, 16);
        memcpy(j.cookie, g_cookie, 16);
        memcpy(j.pub, g_c_pub, NETAUTH_KEY);
        if (g_box_made) {
            memcpy(j.box_nonce, g_box_nonce, NETAUTH_NONCE);
            memcpy(j.box_mac, g_box_mac, NETAUTH_MAC);
            memcpy(j.box, g_box, NETAUTH_PROOF);
        }
        apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        str_copy(j.name, sizeof(j.name), g_test_name[0] ? g_test_name : name);
        if (!j.name[0]) str_copy(j.name, sizeof(j.name), "Player");
        v[0] = 0;
        profile_get("Unique ID", v, sizeof(v));
        j.unique_id = (uint16_t)(int16_t)atoi(v);
        /* The nationality's index in the game's list (spec_multijoueur 9.4), held to it. */
        {
            int nat = apps_nation_index();
            j.nation = (uint8_t)(nat >= 0 && nat < NET_NATIONS ? nat : 0);
        }
        j.hz = (uint16_t)(own_hz() + 0.5f);
        j.spectator = net_option("Spectator Mode", 0) > 0.5f;
        j.platform = 1;
        {
            /* protocol 12: this player's key and its list socket as the DHT's nodes see it (the server remembers it) */
            const uint8_t *key = netfind_player_key();
            PlatAddr me;
            if (key) memcpy(j.key, key, 32);
            if (netfind_public_family(0, &me) && !me.v6) {
                memcpy(j.list4, me.ip, 4);
                j.list4[4] = (uint8_t)(me.port >> 8), j.list4[5] = (uint8_t)me.port;
            }
            if (netfind_public_family(1, &me) && me.v6) {
                memcpy(j.list6, me.ip, 16);
                j.list6[16] = (uint8_t)(me.port >> 8), j.list6[17] = (uint8_t)me.port;
            }
            /* protocol 13: the key proved by its signature of this join (its private half stays here) */
            j.rslot = 255;
            mg_join_retake(&j);
            if (key && g_test_retake < 0) {
                uint8_t m[128];
                int mn = net_join_signed(&j, 0, m);
                if (mn) netfind_player_sign(m, (size_t)mn, j.ksig);
            }
        }
        send_bare(g_sock, &g_srv.addr, NET_JOIN, pl, net_write_join(pl, NET_PAYLOAD, &j));
    }
}

static void test_words(double now) {
    double t = race_active() ? race_clock() : -1;
    if (t < 0) return;
    /* "mpdrive": in the car at each new session (once the car may be driven: a slot, the session not over), as a player
       takes his car again after the server's change of session (the game sends him to the monitor); a car already
       driven in this session counts ("tomonitor=" then leaves it at the monitor). */
    if (g_test_drive && race_driving()) g_drive_serial = (int)race_session_serial(0);
    if (g_test_drive && t >= 1.0 && !race_driving() && race_can_drive() && g_drive_serial != (int)race_session_serial(0)) {
        g_drive_serial = (int)race_session_serial(0);
        net_say("net: test: mpdrive: in the car at %.1f s of session %d", t, race_session_kind());
        race_start_drive();
    }
    if (g_test_chat_at >= 0 && !g_test_chat_done && t >= g_test_chat_at && (g_role == NET_ROLE_HOST || g_own_slot >= 0)) {
        g_test_chat_done = 1;
        net_chat_send(g_test_chat);
    }
    {
        int k;
        for (k = 0; k < g_test_say_n; k++) {
            if (g_test_say[k].done || race_session_kind() != g_test_say[k].kind || t < g_test_say[k].t) continue;
            if (g_role != NET_ROLE_HOST && g_own_slot < 0) continue;
            g_test_say[k].done = 1;
            net_say("net: test: mpsay at %.1f s of session %d: %s", t, g_test_say[k].kind, g_test_say[k].text);
            /* "#press:KIND": that button of the pages pressed (apps.c: the vote page's Setup, Request Replay, the monitor's
               Next Session...) */
            if (strncmp(g_test_say[k].text, "#press:", 7) == 0) {
                char kind[NET_CHAT_MAX + 1], *c;
                str_copy(kind, sizeof(kind), g_test_say[k].text + 7);
                for (c = kind; *c; c++) *c = *c == ' ' ? '_' : *c; /* (mpsay's '_' were made spaces) */
                apps_button(kind);
            } else if (strcmp(g_test_say[k].text, "#next") == 0) {
                /* "#next": the host monitor's Next Session (APP_BUTTON_NEXTSESSION, a click of apps.c's) */
                race_next_session();
            } else if (apps_mp_test_say(g_test_say[k].text)) {
                /* "#page:", "#row:", "#shot:": the pages' own (apps_mp_test_say) */
            } else {
                net_chat_send(g_test_say[k].text);
            }
        }
    }
    if (g_role == NET_ROLE_HOST && g_test_kick >= 0 && !g_test_kick_done && t >= g_test_kick) {
        int k;
        for (k = 0; g_peer && k < NET_PEERS; k++) {
            if (g_peer[k].on && g_peer[k].slot >= 0 && g_slot[g_peer[k].slot].ai >= 0 &&
                (!g_test_kick_name[0] || strcmp(g_peer[k].name, g_test_kick_name) == 0)) {
                g_test_kick_done = 1;
                net_say("net: test: Boot of %s at %.1f s", g_peer[k].name, t);
                net_boot_ai(g_slot[g_peer[k].slot].ai, "test");
                break;
            }
        }
    }
    if (g_role == NET_ROLE_CLIENT && g_test_ride >= 0 && t >= g_test_ride && g_own_slot < 0 && g_ride < 0) {
        /* "mpride=T" (test): a spectator's Passenger Select at the session's clock T on the first client's car (from T, once
           that car is shown here); "mpride=T,host" on the host's own car. */
        int s;
        for (s = 0; s < NET_SLOTS; s++) {
            int host = (g_slot[s].role & NET_VR_HOST) != 0;
            if (g_slot[s].used && (g_test_ride_host ? host : !(g_slot[s].role & (NET_VR_AI | NET_VR_SPECTATOR | NET_VR_HOST))) && g_slot[s].ai >= 0 &&
                slot_of_ai(g_slot[s].ai) == s)
                break;
        }
        if (s < NET_SLOTS) {
            g_test_ride = -1;
            net_say("net: test: mpride at %.1f s: Passenger Select on %s", t, slot_name(s));
            net_passenger_select(g_slot[s].ai);
        }
    }
    if (g_role != NET_ROLE_NONE && g_test_swap >= 0 && t >= g_test_swap && own_slot() >= 0 && g_slot[own_slot()].co_n > 0 &&
        (g_test_swap_v <= 0 || (race_driving() && phys_speed() * 3.6f >= g_test_swap_v))) {
        /* "mpswap=T[,V]" (test): the driver's Driver Hot Swap at the session's clock T, once a co-driver rides the car (with
           V, from then on the first moment the car goes faster than V km/h); on the host too (its own car). */
        g_test_swap = -1;
        net_say("net: test: mpswap at %.2f s (%.1f km/h): Driver Hot Swap", t, (double)(phys_speed() * 3.6f));
        net_hotswap();
    }
    if (g_role == NET_ROLE_CLIENT && g_test_leave >= 0 && !g_test_leave_done && t >= g_test_leave) {
        g_test_leave_done = 1;
        net_say("net: test: leaving at %.1f s", t);
        net_close("left");
    }
    (void)now;
}

/* The cars shown that disappear (no state younger than Extrapolation Time, spec_multijoueur 11.4) or come back. */
static void hidden_watch(void) {
    int sl;
    if (!race_active()) return;
    for (sl = 0; sl < NET_SLOTS; sl++) {
        Slot *s2 = &g_slot[sl];
        int h;
        if (!s2->used || s2->local || s2->ai < 0 || !ai_remote(s2->ai)) continue;
        h = ai_remote_hidden(s2->ai);
        if (h == s2->hidden) continue;
        s2->hidden = h;
        if (s2->rc.has || !h)
            net_say("net: slot %d (%s) %s at %.2f s (its latest state %.2f s old)", sl, s2->name, h ? "hidden" : "shown again", race_clock(),
                s2->rc.has ? race_clock() - s2->rc.s.stamp : -1.0);
    }
}

static void gap_lines(void) {
    int s;
    if (!g_gap) return;
    if (race_active()) {
        /* The weather this machine has (the server's on a client), every 5 s of the session's clock. */
        static double wx_t = -1.0;
        double t = race_clock();
        if (t < wx_t || t - wx_t >= 5.0) {
            WeatherState w;
            weather_state(&w);
            wx_t = t;
            net_say("mpgap weather t=%.2f seed=0x%08X cond=%.4f clouds=%.4f rain=%.4f won=%.4f woff=%.4f air=%.2f track=%.2f", t, weather_seed(),
                (double)weather_cond_now(), (double)w.clouds, (double)w.rain, (double)w.wet_on, (double)w.wet_off, (double)w.air, (double)w.track);
        }
    }
    if (race_active()) {
        /* The particles alive here every second of the session's clock (protocol 15: the remote cars' effects shown). */
        static double pt_t = -1.0;
        double t = race_clock();
        if (t < pt_t || t - pt_t >= 1.0) {
            pt_t = t;
            net_say("mpgap particles t=%.2f live=%d", t, particles_live());
        }
    }
    if (race_active()) {
        /* Every car's garage as this machine has it, once a session 10 s after its start (the same on every machine). */
        static int said_serial = -1;
        if ((int)race_session_serial(0) != said_serial && race_clock() >= 10.0) {
            char line[1200];
            size_t at = 0;
            int pit, spot;
            said_serial = (int)race_session_serial(0);
            at += (size_t)snprintf(line, sizeof(line), "mpgap garages t=%.2f", race_clock());
            for (s = 0; s < NET_SLOTS && at < sizeof(line); s++) {
                if (!g_slot[s].used || (g_slot[s].role & NET_VR_SPECTATOR)) continue;
                slot_garage(s, &pit, &spot);
                at += (size_t)snprintf(line + at, sizeof(line) - at, " %d:%s=%d/%d", s, g_slot[s].name, pit, spot);
            }
            net_say("%s", line);
        }
    }
    if (race_active()) {
        /* Every car's upgrade code once a session 30 s after its start: its record's (the ready message's) and its car's
           as this machine loaded it (its levels after the track's configuration: the results' UpgradeCode), the same on
           every machine. */
        static int up_serial = -1;
        if ((int)race_session_serial(0) != up_serial && race_clock() >= 30.0) {
            up_serial = (int)race_session_serial(0);
            for (s = 0; s < NET_SLOTS; s++) {
                unsigned char c[8] = {0};
                const unsigned char *r = g_slot[s].upgrade;
                int got;
                if (!g_slot[s].used || (g_slot[s].role & NET_VR_SPECTATOR)) continue;
                if ((g_role == NET_ROLE_HOST && s == g_host_own) || s == g_own_slot) got = phys_def_upgrade_code(0, c);
                else got = g_slot[s].ai >= 0 && ai_upgrade_code(g_slot[s].ai, c);
                net_say("mpgap upgrades t=%.2f s=%d %s: record %02x%02x%02x%02x %02x%02x%02x%02x, loaded %s%02x%02x%02x%02x %02x%02x%02x%02x", race_clock(), s,
                    g_slot[s].name, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], got ? "" : "(none) ", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
            }
        }
    }
    if (race_active() && (ai_sc_bits() & NET_SC_ON)) {
        /* While the safety car leads, every second: where it is, this machine's own car and its place in the queue. */
        static double sc_t = -1.0;
        double t = race_clock();
        if (t < sc_t || t - sc_t >= 1.0) {
            AiYellowInfo yi;
            float sp[3] = {0, 0, 0}, sr[9], rl, st, d = -1.0f;
            int body, own = own_slot(), k;
            char dir[8], liv[8];
            sc_t = t;
            ai_yellow_info_peek(&yi);
            if (ai_safety_car(sp, sr, &rl, &st, &body, dir, sizeof(dir), liv, sizeof(liv)) && own >= 0 && g_slot[own].has) {
                for (d = 0, k = 0; k < 3; k++) d += (sp[k] - g_slot[own].pos[k]) * (sp[k] - g_slot[own].pos[k]);
                d = sqrtf(d);
            }
            {
                /* The safety car as the vehicle labels and the contacts take it (ai_sc_rival: shown, its car loaded,
                   Safety Car Collidable). */
                PhysRival rv;
                net_say("mpgap sclabel t=%.2f rival %d collidable %g", t, ai_sc_rival(&rv), (double)settings_value("Safety Car Collidable", 1.0f));
            }
            net_say("mpgap caution t=%.2f sc=%d sc_laps=%d queued=%d own: in %d follows %d rank %d file %d status %d, %.1f m from the safety car, %.1f m/s",
                t, ai_sc_bits(), yi.sc_laps, yi.queued, yi.player_in, yi.player_follow, yi.player_rank, yi.player_file, yi.player_status, (double)d,
                own >= 0 ? (double)sqrtf(g_slot[own].vel[0] * g_slot[own].vel[0] + g_slot[own].vel[1] * g_slot[own].vel[1] + g_slot[own].vel[2] * g_slot[own].vel[2]) : 0.0);
        }
    }
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        if (!sl->used || sl->local || !sl->rc.shown_ok || sl->rc.shown_t == sl->gap_t) continue;
        sl->gap_t = sl->rc.shown_t;
        net_say("mpgap shown s=%d t=%.4f p=%.3f,%.3f,%.3f age=%.3f lat=%.3f", s, sl->rc.shown_t, (double)sl->rc.pos[0], (double)sl->rc.pos[1],
            (double)sl->rc.pos[2], sl->rc.shown_t - sl->rc.used_stamp, (double)sl->latency);
    }
}

void net_gap_drawn(double t) {
    int s;
    if (!g_gap || g_role == NET_ROLE_NONE || !race_active()) return;
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        float p[3], r[9];
        if (!sl->used || sl->local || sl->ai < 0 || !sl->rc.shown_ok || !ai_present(sl->ai)) continue;
        ai_pose_shown(sl->ai, p, r);
        net_say("mpgap drawn s=%d t=%.4f p=%.3f,%.3f,%.3f", s, t, (double)p[0], (double)p[1], (double)p[2]);
    }
}

/* Somebody races in the session (the downloads stay discreet then, netflow.h): this machine's player drives, or a
   client's car moved on the track within the last second (its latest state faster than 1 m/s). */
static int racing_here(double now) {
    int k;
    if (race_active() && race_driving()) return 1;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        const Peer *pe = &g_peer[k];
        const Slot *sl;
        if (!pe->on || pe->slot < 0 || pe->slot >= NET_SLOTS || now - pe->last_car > 1.0) continue;
        sl = &g_slot[pe->slot];
        if (sl->has && sl->vel[0] * sl->vel[0] + sl->vel[1] * sl->vel[1] + sl->vel[2] * sl->vel[2] > 1.0f) return 1;
    }
    return 0;
}

/* The modern network's line for each stream (~MP Net Rate), with the counts' line every 5 s: its rate now and at most,
   what it sent, what its line was found to carry (and the least since the line before), the round trip, the queue, the
   datagrams lost, the reductions. */
static void rate_line(const char *who, float hz, float top_hz, double per_s, const char *what, double out_bps, NetFlowRate *r, const NetConn *c,
                      double dt) {
    unsigned lost = r->losses;
    double share = c->dg_got + c->dg_lost > 0 ? 100.0 * c->dg_lost / (double)(c->dg_got + c->dg_lost) : 0.0;
    net_say("net: rate: %s: %.1f Hz now (at most %.0f), %.1f %s/s; out %.0f B/s, its line carries %.0f B/s (least %.0f, top %.0f); "
        "rtt %.0f ms, queue %.0f ms; lost %u datagram(s) in %.0f s (%.2f %% in all), %u reduction(s)", who, (double)hz, (double)top_hz,
        per_s, what, out_bps, r->bps, r->least, r->top, (double)r->m.srtt * 1000.0, (double)r->queue * 1000.0, lost, dt, share, r->cuts);
    r->losses = r->cuts = 0;
    r->least = r->bps;
}

static void rate_lines(double dt) {
    int k;
    if (dt <= 0) return;
    if (g_role == NET_ROLE_HOST) {
        for (k = 0; g_peer && k < NET_PEERS; k++) {
            Peer *pe = &g_peer[k];
            char who[64];
            int n = 0, s;
            if (!pe->on || !pe->ready || pe->rate.top <= 0) continue;
            for (s = 0; s < NET_SLOTS; s++) n += (g_slot[s].used || s == NET_SC_SLOT) && g_slot[s].has && s != pe->slot;
            snprintf(who, sizeof(who), "to %s (%d other car(s), each at %.1f Hz)", pe->name, n, n > 0 ? pe->cars_n / dt / n : 0.0);
            rate_line(who, pe->rate_hz, hz_with(pe->hz), pe->relays_n / dt, "relays", pe->conn.bytes_out / dt, &pe->rate, &pe->conn, dt);
            pe->relays_n = pe->cars_n = 0;
        }
    } else if (g_role == NET_ROLE_CLIENT && g_own_rate.top > 0) {
        rate_line("this machine's car to the server", g_own_hz, hz_with(g_si.hz), g_own_sent_n / dt, "states", g_srv.conn.bytes_out / dt, &g_own_rate,
                  &g_srv.conn, dt);
        g_own_sent_n = 0;
    }
}

/* The test words that cut the line, ask for a stop or end the run (mpcut, mpvanish, mppit, mpquit). */
static void test_ends(double now) {
    if (g_test_cut >= 0 && g_role == NET_ROLE_CLIENT && race_active() && race_clock() >= g_test_cut) {
        /* "mpcut=T,D": the line cut now */
        g_test_cut = -1;
        g_cut_t0 = now;
        net_say("net: test: mpcut: the line cut at %.2f s for %.0f s", race_clock(), (double)g_test_cut_len);
    }
    if (g_cut_t0 > 0 && now - g_cut_t0 >= g_test_cut_len) {
        g_cut_t0 = 0;
        net_say("net: test: mpcut: the line back");
    }
    g_test_cut_on = g_cut_t0 > 0;
    /* "mpvanish=S": the run ends S s after its session began, nothing sent (the process ends as a crash's would). */
    if (g_test_vanish > 0 && race_active()) {
        if (g_quit_t0 <= 0) g_quit_t0 = now;
        if (now - g_quit_t0 > g_test_vanish) {
            net_say("net: test: mpvanish, %.0f s of session at its clock %.3f s, the machine gone without a word", now - g_quit_t0, race_clock());
            netfind_save();
            plat_exit();
        }
    }
    if (g_test_pit >= 0 && race_active() && race_clock() >= g_test_pit) {
        int s2;
        if (g_test_pit_serial != (int)race_session_serial(0)) {
            g_test_pit_serial = (int)race_session_serial(0);
            memset(g_test_pit_asked, 0, sizeof(g_test_pit_asked));
        }
        for (s2 = 0; s2 < NET_SLOTS; s2++) {
            int ai = s2 == own_slot() ? -1 : g_role == NET_ROLE_HOST && g_slot[s2].used && g_slot[s2].local ? g_slot[s2].ai : -2;
            if (g_test_pit_asked[s2] || ai < -1) continue;
            if (ai_test_pit_car(ai)) {
                g_test_pit_asked[s2] = 1;
                net_say("net: test: mppit: slot %d (%s) asks for a stop at %.1f s", s2, g_slot[s2].name, race_clock());
            }
        }
    }
    /* "mpquit=S": the run ends S s (real time) after its session began. */
    if (g_test_quit > 0 && race_active()) {
        if (g_quit_t0 <= 0) g_quit_t0 = now;
        if (now - g_quit_t0 > g_test_quit) {
            char line[512];
            if (g_role != NET_ROLE_NONE && net_stats_line(line, sizeof(line))) net_say("%s", line);
            net_say("net: test: mpquit, %.0f s of session, the run ends", now - g_quit_t0);
            net_shutdown();
            plat_exit();
        }
    }
}

/* ~DHT At Start: the Internet list's node started in the background at the main menu (the first frames), so that its
   table is full when the list opens; a test run only with its local DHT ("mpdhtboot="). */
static void dht_at_start(double now) {
    static int tried;
    if (!tried && g_role == NET_ROLE_NONE) {
        tried = 1;
        if (port_on(PORT_DHT_AT_START) && port_on(PORT_INTERNET_LIST) && (!g_test_run || g_test_boot[0]) && plat_net_available() &&
            net_option("Multiplayer Enum Type", 1) > 0.5f) {
            g_dht_start_t = now;
            internet_start();
            if (netfind_running()) net_say("net: the Internet list's DHT node started in the background at the main menu (~DHT At Start)");
        }
    }
}

/* The Internet list: its queries in, its node (moved when its socket changed), its queue, the router's ways. */
static void internet_list_frame(double now) {
    /* (the DHT's datagrams are larger than the port's: 1,400 bytes read, plat.h's largest) */
    uint8_t d[1500];
    PlatAddr from;
    int n, guard;
    if (g_lsock >= 0) {
        for (guard = 0; guard < 256 && (n = net_recv(g_lsock, &from, d, sizeof(d))) > 0; guard++) query_in(g_lsock, &from, d, n);
    }
    /* the Internet list's node and the list's queries, whatever the role; the router, the hosting test, the
       introductions. The node's socket (a server's query socket, else the list's) changed: the nodes see it under
       another address, its lookups begin again from there (its tokens are the old address's). */
    {
        static int last_sock = -1;
        int ds = g_role == NET_ROLE_HOST && g_qsock >= 0 ? g_qsock : g_lsock;
        if (netfind_running() && ds >= 0 && ds != last_sock) {
            if (last_sock >= 0) netfind_moved(now);
            last_sock = ds;
        }
    }
    netfind_frame(now);
    list_queue_frame(now);
    list_done_watch();
    ways_frame(now);
}

/* "mpreach" (test): the network settings' Hosting Test 3 s after the first frame, the run ended 2 s after its outcome. */
static void test_reach(double now) {
    static double t0, end_t;
    if (g_test_reach && t0 <= 0) t0 = now;
    if (g_test_reach == 1 && now - t0 > 3.0) {
        g_test_reach = 2;
        net_hosting_test();
    }
    if (g_test_reach == 2 && g_reach >= 2) {
        g_test_reach = 3;
        end_t = now;
    }
    if (g_test_reach == 3 && now - end_t > 2.0) {
        net_say("net: test: mpreach over, the run ends");
        net_shutdown();
        plat_exit();
    }
}

/* The session's datagrams in, a bounded number a frame (a flood costs a frame its share, never more), then the
   server's queries. 0 when the machine left the session meanwhile. */
static int datagrams_in(void) {
    uint8_t d[1500];
    PlatAddr from;
    int n, guard;
    /* (16384 a frame: the downloads' segments of a frame's time at 300 MB/s and more) */
    for (guard = 0; guard < 16384 && g_sock >= 0 && (n = net_recv(g_sock, &from, d, sizeof(d))) != 0; guard++) {
        NetHeader nh;
        int noff;
        if (n < 0 || g_test_cut_on) continue;
        /* the DHT's nodes answering the session socket's reflection (the rendezvous through the DHT) */
        if (rdv_reflect_in(&from, d, n)) continue;
        /* the Internet's ways in, outside any connection (a probe, an introduction, a punch) */
        noff = net_header_read(d, n, &nh);
        if (noff >= 0 && nh.type == NET_NAT) {
            nat_in(g_sock, 1, &from, d + noff, nh.len);
            continue;
        }
        if (g_role == NET_ROLE_HOST) rdv_reached(&from, 1), host_datagram(&from, d, n);
        else if (g_role == NET_ROLE_CLIENT) client_datagram(&from, d, n);
        if (g_role == NET_ROLE_NONE) return 0;
    }
    if (g_qsock >= 0) {
        for (guard = 0; guard < 64 && (n = net_recv(g_qsock, &from, d, sizeof(d))) > 0; guard++) query_in(g_qsock, &from, d, n);
    }
    return 1;
}

/* The server's signed record for the Internet list, once a second: what a list shows before it answers. */
static void host_record(double now) {
    static double rec_t;
    if (now - rec_t >= 1.0 && netfind_running()) {
        /* its signed record's information (netfind_server_info: what a list shows before it answers) */
        NetFindRec r;
        rec_t = now;
        build_si();
        memset(&r, 0, sizeof(r));
        str_copy(r.name, sizeof(r.name), g_si.name);
        str_copy(r.track, sizeof(r.track), g_si.track);
        str_copy(r.rfm, sizeof(r.rfm), g_si.rfm);
        r.players = g_si.players;
        r.max = g_si.max_players;
        r.gport = g_si.public_port ? g_si.public_port : g_si.game_port;
        r.protocol = NET_PROTOCOL;
        r.way = g_si.way;
        memcpy(r.sid, g_si.sid, 8);
        memcpy(r.key, g_si.key, 32);
        /* (once its session's port as the Internet sees it is known, or it is reached as it is: a list joins there) */
        netfind_server_info(port_on(PORT_DHT_RENDEZVOUS) && (g_si.public_port || g_reach == 2) ? &r : 0, now);
    }
}

/* The server's own cars sampled into its pool (every 0.01 s; the port at each frame with a step), its safety car
   with them. */
static void host_samples(void) {
    int k;
    static double last;
    double t = race_clock();
    if (t != last) {
        last = t;
        for (k = 0; k < NET_SLOTS; k++) {
            if (!g_slot[k].used || !g_slot[k].local) continue;
            sample_slot(k, k == g_host_own ? 0 : 1 + g_slot[k].ai);
        }
        /* Its safety car while it is in the session (slot 104, spec_multijoueur 8.9). */
        if (!(ai_sc_bits() & NET_SC_SHOWN) || !sample_slot(NET_SC_SLOT, -1)) g_slot[NET_SC_SLOT].has = 0;
    }
}

/* Each client of the server: dropped when booted or silent, told when it sends no car, its clock asked, its latency
   kept, the cars relayed to it; then everything queued for them sent. */
static void host_peers(double now) {
    int k;
    for (k = 0; k < NET_PEERS; k++) {
        Peer *pe = &g_peer[k];
        if (!pe->on) continue;
        if (pe->closing && (now > pe->close_at || netrel_pending(&pe->conn) == 0)) {
            if (now > pe->close_at || netrel_pending(&pe->conn) == 0) {
                flush_conn(pe, now);
                drop_peer(pe, "booted", 0);
                continue;
            }
        }
        /* The transport's 25 s of silence; the server's 300 s without a car state. */
        if (now - pe->conn.last_recv > 25.0) {
            drop_peer(pe, "timed out", 1);
            continue;
        }
        if (pe->slot >= 0 && now - pe->last_car > 300.0) {
            NetBye b = {4, "Server is not receiving updates from client"};
            uint8_t pl[NET_PAYLOAD];
            send_rel(pe, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
            pe->closing = 1;
            pe->close_at = now + 2.0;
        }
        if (now - pe->ask_t >= CLOCK_ASK_GAP) {
            NetClock c;
            uint8_t pl[NET_PAYLOAD];
            pe->ask_t = now;
            memset(&c, 0, sizeof(c));
            c.seq = ++g_clock_seq;
            c.t_client = now;
            send_msg(pe, NET_CLOCK, pl, net_write_clock(pl, NET_PAYLOAD, &c));
        }
        if (pe->slot >= 0) g_slot[pe->slot].latency = pe->ping * 0.5f;
        /* A spectator watches every car too (spec_multijoueur 6.1). */
        if (pe->ready) relay(pe, now);
    }
    for (k = 0; k < NET_PEERS; k++) {
        if (g_peer[k].on) flush_conn(&g_peer[k], now);
    }
}

/* A frame of the server: its session, its slots and cars, the race's messages, its clients, the downloads. */
static void host_frame(double now) {
    int k;
    host_record(now);
    /* the dedicated server advances by its own rule (Server Session End Timeout is a player host's): the dedicated
       program's (dedicated.h) */
    if (g_ded) ded_net_frame(now);
    else host_auto_advance(now);
    host_session_watch();
    host_slots();
    host_garage_watch();
    host_weather_watch(now);
    /* protocol 23: the race's start waiting for its drivers (~MP Ready Start) */
    ready_start_host_frame();
    host_fixed_watch();
    /* the file the server gives for REPLAYFILE: its session's replay written last */
    netdl_host_replay(replay_last_file());
    if (race_active()) host_samples();
    host_control(now, 0);
    host_follow(0);
    host_grid(0);
    host_standings(now, 0);
    mg_host_frame(now);
    mg_ret_frame(now);
    hold_frame(now);
    /* The crossings before the statuses: the last lap's crossing reaches every machine before the flag. */
    send_crossings();
    status_watch();
    stops_frame(now);
    damage_frame();
    resim_host_frame(now);
    used_frame(now);
    host_peers(now);
    /* The files once every peer's session messages are out (docs/MULTIPLAYER.md, "The downloads' speed"): the offer
       and the manifests on the reliable layer, the files' bytes in the downloads' own flow, outside the budget the
       game gives a client (spec_multijoueur 10.3: the race's); quiet while somebody races. */
    {
        int quiet = racing_here(now);
        netdl_host_tick(now, quiet);
        for (k = 0; k < NET_PEERS; k++) {
            if (g_peer[k].on && !g_peer[k].closing) netdl_host_frame(k, now, quiet);
        }
    }
}

/* A frame of the client: its join, its downloads, the server's silence, its clock, the session it follows, its car
   sent. 0 when the connection ended (nothing more this frame). */
static int client_frame(double now) {
    int k;
    client_join_steps(now);
    netdl_client_frame(now, race_active() && race_driving());
    if (g_join_state == NET_JOIN_FAILED && g_role == NET_ROLE_CLIENT && !g_srv.token) {
        net_close(0);
        return 0;
    }
    if (g_srv.token && g_role == NET_ROLE_CLIENT && mg_backup_frame(now)) return 0;
    if (g_srv.token) {
        if (now - g_srv.conn.last_recv > 25.0 || (g_srv_gone_t > 0 && now - g_srv_gone_t > 10.0)) {
            server_gone("Connection lost");
            str_copy(g_join_why, sizeof(g_join_why), "Connection lost");
            g_join_state = NET_JOIN_FAILED;
            net_close(0);
            return 0;
        }
        if (now - g_clock_ask_t >= CLOCK_ASK_GAP) {
            NetClock c;
            uint8_t pl[NET_PAYLOAD];
            g_clock_ask_t = now;
            memset(&c, 0, sizeof(c));
            c.seq = ++g_clock_seq;
            c.t_client = now;
            send_msg(&g_srv, NET_CLOCK, pl, net_write_clock(pl, NET_PAYLOAD, &c));
        }
        for (k = 0; k < NET_SLOTS; k++) g_slot[k].latency = g_rtt * 0.5f;
        clock_frame(now);
        client_session_follow();
        if (race_active()) client_garages();
        client_weather_apply();
        ready_start_client_frame();
        send_crossings();
        status_watch();
        stops_frame(now);
        damage_frame();
        client_send_car(now);
        resim_client_frame(now);
        fx_flush();
        flush_conn(&g_srv, now);
    }
    return 1;
}

/* A frame of the network (net.h): the tests' words, the Internet list, the datagrams in, the server's or the client's
   frame, then the watches and the rates' lines. */
void net_frame(void) {
    double now = thread_now_s();
    test_ends(now);
    dht_at_start(now);
    internet_list_frame(now);
    test_reach(now);
    if (g_role == NET_ROLE_NONE) return;
    if (!datagrams_in()) return;
    test_words(now);
    if (g_role == NET_ROLE_NONE) return;
    if (race_active()) map_build();
    if (g_role == NET_ROLE_HOST) {
        host_frame(now);
    } else if (!client_frame(now)) {
        return;
    }
    gap_lines();
    hidden_watch();
    contact_watch();
    mass_watch();
    results_names_watch();
    if (g_role == NET_ROLE_CLIENT || (g_role == NET_ROLE_HOST && !g_ded)) {
        pit_swap_watch();
        swap_frame();
    }
    if (now - g_stats_t >= 5.0) {
        char line[512];
        rate_lines(now - g_stats_t);
        if (net_stats_line(line, sizeof(line))) net_say("%s", line);
    }
}

int net_stats_line(char *out, size_t cap) {
    double now = thread_now_s(), dt = now - g_stats_t;
    unsigned po = 0, pi = 0, bo = 0, bi = 0, rs = 0, du = 0, rf = 0;
    float rtt = 0, best = 0;
    int k, peers = 0;
    double fl_out, fl_out_b, fl_in_b;
    if (g_role == NET_ROLE_NONE || dt <= 0) return 0;
    fl_out = (double)__atomic_exchange_n(&g_fl_out, 0, __ATOMIC_RELAXED);
    fl_out_b = (double)__atomic_exchange_n(&g_fl_bytes_out, 0, __ATOMIC_RELAXED);
    fl_in_b = (double)g_fl_bytes_in;
    if (g_role == NET_ROLE_HOST) {
        for (k = 0; g_peer && k < NET_PEERS; k++) {
            NetConn *c = &g_peer[k].conn;
            if (!g_peer[k].on) continue;
            peers++;
            po += c->pkts_out, pi += c->pkts_in, bo += c->bytes_out, bi += c->bytes_in, rs += c->resent, du += c->dups, rf += c->refused;
            if (g_peer[k].ping > rtt) rtt = g_peer[k].ping;
            if (best <= 0 || (g_peer[k].ping_best > 0 && g_peer[k].ping_best < best)) best = g_peer[k].ping_best;
            c->pkts_out = c->pkts_in = c->bytes_out = c->bytes_in = c->resent = c->dups = c->refused = 0;
        }
    } else {
        NetConn *c = &g_srv.conn;
        peers = g_srv.token != 0;
        po = c->pkts_out, pi = c->pkts_in, bo = c->bytes_out, bi = c->bytes_in, rs = c->resent, du = c->dups, rf = c->refused;
        rtt = g_rtt;
        best = g_rtt_best;
        c->pkts_out = c->pkts_in = c->bytes_out = c->bytes_in = c->resent = c->dups = c->refused = 0;
    }
    snprintf(out, cap,
             "net: %s, %d %s; out %.1f datagrams/s %.0f B/s, in %.1f/s %.0f B/s; reliable sent again %u, duplicates %u, refused %u + %u; "
             "rtt %.0f ms (best %.0f); car states out %.1f/s, in %.1f/s; own slot %d; files' flow out %.1f datagrams/s %.0f B/s, in %.1f/s %.0f B/s; "
             "damage out %.2f events/s %.1f B/s, in %.2f/s",
             g_role == NET_ROLE_HOST ? "server" : "client", peers, g_role == NET_ROLE_HOST ? "client(s)" : "server", po / dt, bo / dt, pi / dt,
             bi / dt, rs, du, rf, g_refused_pk, (double)rtt * 1000.0, (double)best * 1000.0, g_cars_sent / dt, g_cars_recv / dt,
             own_slot(), fl_out / dt, fl_out_b / dt, (double)g_fl_in / dt, fl_in_b / dt, g_dmg_ev_out / dt, g_dmg_b_out / dt, g_dmg_ev_in / dt);
    g_dmg_ev_out = g_dmg_b_out = g_dmg_ev_in = 0;
    g_fl_in = g_fl_bytes_in = 0;
    g_cars_sent = g_cars_recv = 0;
    g_refused_pk = 0;
    g_stats_t = now;
    g_rate_out = (bo + fl_out_b) / dt;
    g_rate_in = (bi + fl_in_b) / dt;
    return 1;
}
