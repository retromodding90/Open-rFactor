/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's client: ready, its aids, its vehicle and garages, the session it is told, and the server's clock
   it follows. */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "net_internal.h"
#include "netauth.h"
#include "netdl.h"
#include "netmet.h"
#include "netreplay.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "race.h"
#include "results.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* The thirteen aids in the server information's order and the player file's keys they cap (spec_multijoueur 8.7). */
static const char *const k_aid_plr[NET_AIDS] = {"Throttle Control", "Antilock Brakes", "Stability Control", "Shift Mode", "Auto Clutch",
                                                "Invulnerability", "Opposite Lock", "Steering Help", "Brake Help", "Spin Recovery",
                                                "Autopit", "Auto Lift", "Auto Blip"};

static uint8_t g_ready_code[8]; /* the ready message's upgrade code (its own slot's record) */

/* The bounds of the rules a client takes (k_rule_key's order): each held within its setting's range. */
static const float k_rule_lo[NET_RULES] = {0, 0, 0, 0, 0, 30, 30, 0, 0, 0, 0, 0, 0, 0, -1, -3, 0, 0, 0, 0, 0, 0, -1, 0};

static const float k_rule_hi[NET_RULES] = {4, 15, 2, 1, 12, 900, 900, 1, 7, 3, 200, 7, 7, 3, 60, 1439, 10, 1, 3, 10, 1, 2, 15, 1};

/* ---- the client ---- */

/* This machine's own car's garage awaited from the server (net_own_garage_pending): from each ready message sent
   (a driver's, not a spectator's) until its own record, or the server's "no slot"; g_own_wait_t the first frame of
   the session that waited (thread_now_s, 0 before), OWN_WAIT_S at most. A DRIVE asked meanwhile is held
   (g_drive_held) and done once the garage is in. */
#define OWN_WAIT_S 15.0
static int g_own_wait, g_drive_held;
static double g_own_wait_t;

int net_own_garage_pending(void) {
    const Slot *own = g_own_slot >= 0 ? &g_slot[g_own_slot] : 0;
    if (g_role != NET_ROLE_CLIENT || !g_own_wait || !race_active()) return 0;
    /* (a car taken over, hot swap or a held car taken back: its slot's record came before, its place with it) */
    if (own && own->local && own->gknown) return 0;
    if (g_own_wait_t == 0) g_own_wait_t = thread_now_s();
    if (thread_now_s() - g_own_wait_t < OWN_WAIT_S) return 1;
    g_own_wait = 0;
    net_say("net: this car's garage did not come from the server in %.0f s: this machine's own search kept",
            OWN_WAIT_S);
    return 0;
}

int net_drive_waits_garage(void) {
    if (!net_own_garage_pending()) return 0;
    if (!g_drive_held) {
        net_say("net: getting in held at %.2f s until this car's garage comes from the server", race_clock());
    }
    g_drive_held = 1;
    return 1;
}

void client_drive_held(void) {
    if (!g_drive_held || net_own_garage_pending()) return;
    g_drive_held = 0;
    if (!race_active() || race_driving()) return;
    if (g_own_slot >= 0 && g_slot[g_own_slot].gknown) {
        net_say("net: in the car at %.2f s, at the server's garage %d/%d", race_clock(), g_slot[g_own_slot].gpit,
                g_slot[g_own_slot].gspot);
    }
    race_start_drive();
}

void net_client_ready(void) {
    NetReady r;
    uint8_t pl[NET_PAYLOAD];
    if (g_role != NET_ROLE_CLIENT || g_join_state != NET_JOIN_ACCEPTED || g_ready_sent) return;
    memset(&r, 0, sizeof(r));
    str_copy(r.veh, sizeof(r.veh), apps_net_vehicle_file());
    {
        /* The ready message's code: the owned car's installed levels or, with the server's Fixed Upgrades, the levels
           of the class package they score; this machine's own car was loaded with the same levels
           (apps_upgrade_levels), as the game loads it from its slot's record. */
        char pkg[48];
        int k = apps_net_ready_code(r.upgrade, pkg, sizeof(pkg));
        memcpy(g_ready_code, r.upgrade, 8);
        r.spectator = net_option("Spectator Mode", 0) > 0.5f;
        send_rel(&g_srv, NET_READY, pl, net_write_ready(pl, NET_PAYLOAD, &r));
        g_ready_sent = 1;
        g_own_wait = !r.spectator;
        g_own_wait_t = 0;
        net_say("net: in the session %.1f s after JOIN (the track loaded, the ready message sent)", thread_now_s() - g_join_click_t);
        net_say("net: ready: vehicle %s, upgrade code %02x%02x%02x%02x %02x%02x%02x%02x (%s%s)", r.veh, r.upgrade[0], r.upgrade[1], r.upgrade[2],
            r.upgrade[3], r.upgrade[4], r.upgrade[5], r.upgrade[6], r.upgrade[7],
            k == 2 ? "Fixed Upgrades: the class package " : k == 1 ? "the installed levels" : "a car not owned", k == 2 ? pkg : "");
    }
}

/* The server's aids cap the client's (spec_multijoueur 8.7): each of the player file's aids at most the server's level,
   for the session. */
void cap_aids(void) {
    int k;
    char line[300];
    size_t at = (size_t)snprintf(line, sizeof(line), "net: the aids capped by the server's allowed levels:");
    for (k = 0; k < NET_AIDS; k++) {
        float v = settings_value(k_aid_plr[k], 0);
        if (v > g_si.aids[k]) {
            keep_set(k_aid_plr[k], (float)g_si.aids[k]);
            if (at < sizeof(line)) at += (size_t)snprintf(line + at, sizeof(line) - at, " %s %g->%d", k_aid_plr[k], (double)v, g_si.aids[k]);
        }
    }
    net_say("%s (forced view %d)", line, g_si.forced_view);
}

void co_take(Slot *sl, const NetVehicle *v) {
    int k;
    sl->co_n = v->co_n < 3 ? v->co_n : 3;
    for (k = 0; k < sl->co_n; k++) {
        str_copy(sl->co_name[k], sizeof(sl->co_name[0]), v->co_name[k]);
        sl->co_uid[k] = v->co_uid[k];
    }
}

/* The host's own car's drivers (step 5's rest: the pit menu's DRIVER line and its results), he and the passengers
   riding it, as a client's own car's are its record's, once a passenger has ridden it (not the vehicle's own). */
void host_own_drivers(int s) {
    static int net;
    char names[4][64];
    const Slot *sl = &g_slot[s];
    int n = 0, k;
    if (sl->co_n <= 0 && !net) return;
    net = 1;
    str_copy(names[n++], sizeof(names[0]), sl->name);
    for (k = 0; k < sl->co_n && n < 4; k++) str_copy(names[n++], sizeof(names[0]), sl->co_name[k]);
    race_net_drivers((const char (*)[64])names, n);
}

void client_vehicle(const NetVehicle *v) {
    Slot *sl = &g_slot[v->slot];
    if (sl->used && v->slot != g_own_slot && (v->role & NET_VR_PRESENT) && strcasecmp(sl->veh, v->veh) == 0 &&
        memcmp(sl->upgrade, v->upgrade, 8) == 0 && strcasecmp(sl->skin, v->skin) == 0 && strcmp(sl->name, v->name) != 0) {
        /* Another participant in the same car: a co-driver riding it took it over (a hot swap: the game keeps a vehicle
           whose VEH is the record's, makes its drivers again and its current one): the car stays, shown as before,
           under its new driver. */
        int k, rode = 0;
        for (k = 0; k < sl->co_n && !rode; k++) rode = strcmp(sl->co_name[k], v->name) == 0;
        if (rode) {
            net_say("net: slot %d: %s drives %s's car now (a driver swap)", v->slot, v->name, sl->name);
            str_copy(sl->name, sizeof(sl->name), v->name);
            sl->uid = v->unique_id;
            sl->nation = v->nation;
            if (sl->ai >= 0) ai_net_driver(sl->ai, v->name);
        }
    }
    co_take(sl, v);
    if (v->slot == g_own_slot) {
        /* Its own record: its garage as the server searched it (spec_multijoueur 8.10), taken by client_garages; the
           car's drivers, its participant then the passengers riding it, for the pit menu's DRIVER line. */
        char names[4][64];
        int k, n = 0;
        sl->gpit = v->pit;
        sl->gspot = v->spot;
        sl->gknown = 1;
        g_own_wait = 0;
        /* step 5: the car as the server records it (the record a backup sends when it takes the server over: the others
           keep the car they show) */
        str_copy(sl->veh, sizeof(sl->veh), v->veh);
        str_copy(sl->skin, sizeof(sl->skin), v->skin);
        memcpy(sl->upgrade, v->upgrade, 8);
        sl->nation = v->nation;
        sl->uid = v->unique_id;
        /* (its role too: an administrator's monitor buttons, net_admin_button) */
        sl->role = v->role;
        /* (Its participant is this machine's player: after a swap the co-driver's name, the record's.) */
        str_copy(sl->name, sizeof(sl->name), v->name);
        str_copy(names[n++], sizeof(names[0]), sl->name);
        for (k = 0; k < sl->co_n && n < 4; k++) str_copy(names[n++], sizeof(names[0]), sl->co_name[k]);
        race_net_drivers((const char (*)[64])names, n);
        return;
    }
    if (!(v->role & NET_VR_PRESENT)) {
        if (sl->used && sl->ai >= 0) race_boot(sl->ai);
        if (sl->used) net_say("net: slot %d (%s) left", v->slot, sl->name);
        slot_clear(v->slot);
        return;
    }
    if (sl->used && strcasecmp(sl->veh, v->veh) == 0 && strcmp(sl->name, v->name) == 0 && memcmp(sl->upgrade, v->upgrade, 8) == 0 &&
        sl->nation == v->nation && strcasecmp(sl->skin, v->skin) == 0) {
        /* The same car's record again: its garage (the server's search moved it) and its role. Another code, name,
           nationality, VEH or second name unloads the slot and loads it again. */
        sl->gpit = v->pit;
        sl->gspot = v->spot;
        sl->gknown = 1;
        sl->role = v->role & ~NET_VR_PRESENT;
        return;
    }
    if (sl->used && sl->ai >= 0) race_boot(sl->ai);
    slot_clear(v->slot);
    sl->used = 1;
    sl->role = v->role & ~NET_VR_PRESENT;
    sl->node = -1;
    str_copy(sl->name, sizeof(sl->name), v->name);
    str_copy(sl->veh, sizeof(sl->veh), v->veh);
    str_copy(sl->skin, sizeof(sl->skin), v->skin);
    memcpy(sl->upgrade, v->upgrade, 8);
    sl->nation = v->nation;
    sl->uid = v->unique_id;
    sl->gpit = v->pit;
    sl->gspot = v->spot;
    sl->gknown = 1;
    if (v->role & NET_VR_SPECTATOR) return;
    /* its model made on the models' load thread first, the car added once it is in (net_models.c) */
    if (net_model_wait_car(v)) return;
    client_vehicle_add(v);
}

void client_vehicle_add(const NetVehicle *v) {
    Slot *sl = &g_slot[v->slot];
    int e, ai;
    /* the main thread's share of a car's arrival, timed for the log (its model was made on the load thread) */
    uint64_t t0 = thread_now_us(), t1, t2;
    e = apps_net_entry_add(v->veh, v->name, v->upgrade);
    t1 = thread_now_us();
    ai = e >= 0 && race_active() ? net_field_add_remote() : -1;
    t2 = thread_now_us();
    if (ai >= 0 && (v->laps > 0 || v->time_ms > 0)) {
        /* The record's laps and best lap (the vehicle message's laps and time): a car loaded during the session has the
           server's count, not 0. */
        AiNetScore sc;
        ai_net_score_get(ai, &sc);
        sc.laps = v->laps;
        if (v->time_ms > 0) sc.best = (float)v->time_ms / 1000.0f;
        ai_net_score_set(ai, &sc);
    }
    if (ai >= 0 && net_model_temp_shown()) {
        /* Delay Vehicle Graphics: shown with the temporary vehicle until the monitor or the next session. */
        ai_net_temp_body(ai, race_net_temp_body());
        net_say("net: slot %d (%s) shown with the temporary vehicle meanwhile (Delay Vehicle Graphics)", v->slot,
            v->name);
    }
    sl->ai = ai;
    sl->vslot = ai >= 0 ? ai_slot(ai) : -1;
    co_take(sl, v);
    if (g_ride == v->slot && ai >= 0) race_net_ride(ai);
    net_say("net: *** LOADING Human Slot %d: %s, %s, upgrade code %02x%02x%02x%02x %02x%02x%02x%02x%s", v->slot, v->name, v->veh, v->upgrade[0], v->upgrade[1],
        v->upgrade[2], v->upgrade[3], v->upgrade[4], v->upgrade[5], v->upgrade[6], v->upgrade[7], ai < 0 ? " (Vehicle File Missing)" : "");
    net_say("net: slot %d (%s) added on this machine in %.1f ms: its entry %.1f, its car in the field %.1f, the "
            "rest %.1f",
            v->slot, v->name, (double)(thread_now_us() - t0) / 1000.0, (double)(t1 - t0) / 1000.0,
            (double)(t2 - t1) / 1000.0, (double)(thread_now_us() - t2) / 1000.0);
}

/* A client's garages are the server's (spec_multijoueur 8.10): every car's as its record gave it, its own included (the
   car placed there again while it is at the monitor: race_net_garage); taken again whenever this machine's own search
   (a session's start, a new field) differs. */
void client_garages(void) {
    int s;
    for (s = 0; s < NET_SLOTS; s++) {
        Slot *sl = &g_slot[s];
        int pit, spot;
        if (!sl->used || !sl->gknown) continue;
        if (s != g_own_slot && sl->ai < 0) continue;
        slot_garage(s, &pit, &spot);
        if (pit == sl->gpit && spot == sl->gspot) continue;
        if (s == g_own_slot) race_net_garage(sl->gpit, sl->gspot);
        else ai_set_garage(sl->ai, sl->gpit, sl->gspot);
        net_say("net: slot %d (%s): the server's garage %d/%d (this machine's %d/%d)", s, s == g_own_slot ? "own" : sl->name, sl->gpit, sl->gspot,
            pit, spot);
    }
}

void client_session(const uint8_t *p, int n) {
    NetSession s;
    if (!net_read_session(p, n, &s)) {
        refused(__func__);
        return;
    }
    if (g_join_state == NET_JOIN_ACCEPTED) return;
    /* The typed password is not kept once the join is accepted (netauth.h); nor the first server's key of a join again. */
    netauth_wipe(g_password, sizeof(g_password));
    if (g_ret_pw.on) netauth_wipe(&g_ret_pw, sizeof(g_ret_pw));
    g_si = s.si;
    /* protocol 19: the cars in use the Join page asked are this server's only; its own come with the session */
    if (memcmp(g_ucl.sid, s.si.sid, 8) != 0) used_forget();
    memcpy(g_sess_c_pk, s.skey, 32);
    {
        /* step 5: this join's reconnection secret, opened with the channel's key (sealed by the server for this join) */
        uint8_t ad[32], plain[32];
        memcpy(ad, g_cookie, 16);
        memcpy(ad + 16, g_nonce, 16);
        g_jsecret_ok = g_chan_ok && !bytes_all_zero(s.box_mac, 16) &&
                       netauth_unlock(g_chan, s.box_nonce, ad, sizeof(ad), s.box_mac, s.box, sizeof(plain), plain) && bytes_all_zero(plain + 16, 16);
        if (g_jsecret_ok) memcpy(g_jsecret, plain, 16);
        netauth_wipe(plain, sizeof(plain));
        g_hold_c = s.hold;
    }
    {
        /* The server's files this machine lacks (netdl.h): asked only once the join is accepted, its password checked. */
        char a[64];
        addr_text(&g_srv.addr, a, sizeof(a));
        netdl_set_known(dl_known);
        netdl_client_start(apps_root(), plat_own_root(apps_root()), s.si.name, a, (s.si.bits & NET_SI_AUTODOWNLOADS) != 0,
                           downloads_asked(), dl_send, dl_raw, dl_log);
    }
    g_srv.token = s.token;
    g_join_state = NET_JOIN_ACCEPTED;
    g_own_wait = g_drive_held = 0;
    {
        /* protocol 12: the host remembered (netmet.h) at its query addresses (the list's, and the other family's) */
        PlatAddr qa[2];
        int qn = rdv_join_queries(qa);
        netmet_met(s.si.key, s.si.name, 1, qa, qn);
        rdv_joined(&s);
    }
    g_params.fade = s.si.fade_ms / 1000.0f;
    apps_net_field(1);
    cap_aids();
    race_net_mode(2);
    /* protocol 26: the session's AI is the server's (docs/MULTIPLAYER.md, "The AI the server chooses"), said in the
       chat box */
    race_net_ai_set(s.si.ai_physics);
    show(port_tr(s.si.ai_physics ? "AI: on the player's physics" : "AI: original"));
    race_net_rules((s.si.bits & NET_SI_MUST_STOP) != 0, s.si.forced_view);
    results_network(s.si.name, "");
    {
        /* The server's weekend (its sessions, lengths and lap limits) for the track this client loads, and its rules as
           this client's current values (spec_multijoueur 9.3, 8.1). */
        int kind[NET_SESSIONS], laps[NET_SESSIONS], k;
        float secs[NET_SESSIONS];
        for (k = 0; k < s.si.ses_n; k++) {
            kind[k] = s.si.ses_kind[k];
            secs[k] = (float)s.si.ses_ms[k] / 1000.0f;
            laps[k] = s.si.ses_laps[k];
        }
        race_net_sessions(kind, secs, laps, s.si.ses_n);
        for (k = 0; k < s.si.rule_n && k < NET_RULES; k++) keep_set(k_rule_key[k], fminf(k_rule_hi[k], fmaxf(k_rule_lo[k], s.si.rule[k])));
    }
    g_srv_kind = s.si.session;
    g_srv_serial = s.si.serial;
    g_srv_how = 0;
    g_follow_serial = -1;
    net_say("net: accepted by \"%s\" (%s): node %d, series %s, track %s, session %d, %d/%d players, its rate %u Hz (this machine's %.0f: "
        "its car at %.0f Hz at most), fade %u ms", s.si.name, s.si.build, s.node, s.si.rfm, s.si.track, s.si.session, s.si.players,
        s.si.max_players, s.si.hz, (double)own_hz(), (double)hz_with(s.si.hz), s.si.fade_ms);
    net_say("net: the session's AI: %s (the server's ~AI Player Physics)",
            s.si.ai_physics ? "on the player's physics" : "the original game's");
    /* protocol 27: the session's pit crews as its server shows them, and its crew packs (this machine's are the same) */
    crews_session(&s.si);
    net_say("net: joined %.0f ms after JOIN, the server reached %s", (thread_now_s() - g_join_click_t) * 1000.0, way_text(g_join_way, s.si.way));
}

void client_verify(const uint8_t *p, int n) {
    NetVerify v;
    NetCheck c;
    uint8_t pl[NET_PAYLOAD];
    if (!net_read_verify(p, n, &v)) {
        refused(__func__);
        return;
    }
    if (v.slot == 255) {
        g_own_wait = 0;
        net_say("net: no slot%s", v.why ? ": Not Ready In Time For Race" : " (spectator)");
        if (v.why) show("Not Ready In Time For Race");
        return;
    }
    g_own_slot = v.slot;
    if (g_jsecret_ok) {
        /* step 5: its way back to this car */
        g_back.on = 1;
        g_back.slot = v.slot;
        memcpy(g_back.secret, g_jsecret, 16);
    }
    slot_clear(v.slot);
    g_slot[v.slot].used = 1;
    g_slot[v.slot].local = 1;
    g_slot[v.slot].vslot = 0;
    {
        char name[64], team[8], cls[8];
        apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
        str_copy(g_slot[v.slot].name, sizeof(g_slot[v.slot].name), g_test_name[0] ? g_test_name : name);
    }
    str_copy(g_slot[v.slot].veh, sizeof(g_slot[v.slot].veh), apps_net_vehicle_file());
    memcpy(g_slot[v.slot].upgrade, g_ready_code, 8);
    net_say("net: Setting self as slot %d (the server's clock %.2f s, %d cars)", v.slot, v.clock, v.count);
    file_sums(&c, apps_net_vehicle_file());
    send_rel(&g_srv, NET_CHECK, pl, net_write_check(pl, NET_PAYLOAD, &c));
}

/* ~MP Smooth Cars: the clock's last answers (the server's clock less this machine's when each came, kept true as the
   corrections apply, and its round trip); what is left to correct (g_pending_shift), spread by clock_frame. 8 s of
   answers: 32 at CLOCK_ASK_GAP (8 at the game's one a second before the modern network; 8 answers of 2 s took a
   noisier least round trip: 304 corrections in a race instead of 57, the client's car seen jumping on the server). */
#define CLK_KEEP 32
static struct {
    double off;
    float rtt;
} g_clk[CLK_KEEP];
static int g_clk_n, g_clk_at;
static double g_clk_frame_t;

/* The gap from the answer of the shortest round trip among the last CLK_KEEP (its two ways nearest the line's own
   delay: the least of the jitter in it), the latest taken instead when the two cannot both be true (each answer puts
   the server's clock within half its round trip of its gap: the server's clock moved). */
static void clock_smooth(double gap, double rtt) {
    int k, b = 0;
    g_clk[g_clk_at].off = gap;
    g_clk[g_clk_at].rtt = (float)rtt;
    g_clk_at = (g_clk_at + 1) % CLK_KEEP;
    if (g_clk_n < CLK_KEEP) g_clk_n++;
    for (k = 1; k < g_clk_n; k++)
        if (g_clk[k].rtt < g_clk[b].rtt) b = k;
    if (fabs(gap - g_clk[b].off) > (rtt + g_clk[b].rtt) * 0.5) {
        g_clk[0].off = gap;
        g_clk[0].rtt = (float)rtt;
        g_clk_n = 1;
        g_clk_at = 1;
        b = 0;
    }
    g_pending_shift = g_clk[b].off;
    if (fabs(g_pending_shift) > 0.002) net_say("net: Synchronizing game (%.0f ms, spread)", g_pending_shift * 1000.0);
}

/* Each frame of a client's session: the clock's correction at 2 % of the time (20 ms a second: the remote cars seen 2 %
   faster or slower meanwhile, rather than jumping by their speed times the gap); 10 % while more than 100 ms is left (the
   join's first seconds, the cars in their garages: 0.3 s left after the join's steps took 18 s at 2 %). */
void clock_frame(double now) {
    double dt = now - g_clk_frame_t, d;
    int k;
    g_clk_frame_t = now;
    if (g_role != NET_ROLE_CLIENT || !race_active() || g_pending_shift == 0 || dt <= 0) return;
    if (dt > 0.25) dt = 0.25;
    d = (fabs(g_pending_shift) > 0.1 ? 0.1 : 0.02) * dt;
    if (d > fabs(g_pending_shift)) d = fabs(g_pending_shift);
    if (g_pending_shift < 0) d = -d;
    race_clock_shift(d);
    g_pending_shift -= d;
    for (k = 0; k < g_clk_n; k++) g_clk[k].off -= d;
}

/* The clock (spec_multijoueur 11.1): the server's clock with half the round trip; a gap of at most 1 s closed by a
   share 0.25 + 0.75 x best / current round trip, held within half a round trip and 0.5 s; a larger one jumped. ~MP
   Smooth Cars: the smaller gaps by clock_smooth. */
void client_clock(const NetClock *c) {
    double now = thread_now_s(), rtt = now - c->t_client, server_now, gap;
    if (rtt < 0 || rtt > 10) return;
    g_rtt = (float)rtt;
    g_clk_rtt = rtt > 1.0e-5 ? (float)rtt : 1.0e-5f;
    if (g_rtt_best <= 0 || g_rtt < g_rtt_best) g_rtt_best = g_rtt;
    if (c->t_server < 0) return;
    server_now = c->t_server + rtt * 0.5;
    if (!race_active()) return;
    gap = server_now - race_clock();
    if (fabs(gap) > 1.0 || !g_synced) {
        race_clock_shift(gap);
        g_synced = 1;
        g_clk_n = g_clk_at = 0;
        g_pending_shift = 0;
        net_say("net: Synchronizing game (%.0f ms)", gap * 1000.0);
    } else if (port_on(PORT_MP_SMOOTH_CARS)) {
        clock_smooth(gap, rtt);
    } else {
        double share = 0.25 + 0.75 * (g_rtt_best / (g_rtt > 1.0e-4f ? g_rtt : 1.0e-4f)), d = gap * share, cap = rtt * 0.5;
        if (d > cap) d = cap;
        if (d < -cap) d = -cap;
        if (d > 0.5) d = 0.5;
        if (d < -0.5) d = -0.5;
        race_clock_shift(d);
        if (fabs(d) > 0.002) net_say("net: Synchronizing game (%.0f ms)", d * 1000.0);
    }
}
