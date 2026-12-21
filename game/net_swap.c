/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's passengers and driver swaps (spec_multijoueur 6.2). */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "common.h"
#include "lang.h"
#include "net_internal.h"
#include "netcar.h"
#include "netdl.h"
#include "netreplay.h"
#include "physics.h"
#include "plat.h"
#include "porttext.h"
#include "race.h"
#include "results.h"
#include "settings.h"
#include "track.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static double g_swap_t;

static char g_swap_name[NET_NAME_MAX + 1];

static uint16_t g_setup_v[4096];

static int g_setup_total, g_setup_got;

/* A client's Driver Hot Swap: with the server's Allow Hotswaps, the car its player drives (not the AI) and a co-driver
   riding it, the next driver after the current (the passenger of that name) takes it after the player file's Driver
   Hotswap Delay: the time to him (class 3 subtype 38), "You Lose Control In:" meanwhile, then the car's state and its
   setup; his machine loads the slot's car meanwhile, whatever car he chose. Without the permission "HotSwapping
   Disallowed". The host's own car too, as the game's host (the game's command has no check of the host; step 5's rest):
   host_hand_ask, its co-driver riding it. 1 handled (a session). */
static void host_hand_ask(int pit, const char *name, double at);

/* ---- passengers and driver swaps (spec_multijoueur 6.2) ---- */

/* A slot's driver's peer (a client's car, the host's own once he gave it), or 0 (the host's own, an AI car, none). */
static Peer *driver_peer(int s) {
    return s >= 0 && s < NET_SLOTS && g_slot[s].used ? peer_by_slot(s) : 0;
}

/* A line to a slot's driver: the host's own player here, a client's by its connection. */
static void to_driver(int s, const char *line) {
    if (s == g_host_own && g_role == NET_ROLE_HOST) show(line);
    else if (driver_peer(s)) reply(driver_peer(s), line);
}

/* The server: a spectator rides a car or stops (class 3 subtype 39: the notice to the drivers of the car left and of
   the car taken, "is now riding with you." / "is no longer riding with you."; the vehicle's drivers made again with
   it). Allow Passengers, a human's car only (an AI's refuses him). */
void host_ride(Peer *pe, const NetEvent *e) {
    NetRide r;
    char line[160];
    int old = pe->ride;
    if (!net_read_ride(e, &r) || pe->slot >= 0) {
        refused(__func__);
        return;
    }
    if (r.ride != 255) {
        int s = r.ride;
        if (net_option("Allow Passengers", 1) < 0.5f) {
            reply(pe, "Passengers Disallowed");
            return;
        }
        if (!g_slot[s].used || (g_slot[s].role & (NET_VR_AI | NET_VR_SPECTATOR))) {
            snprintf(line, sizeof(line), "%s has refused you as a passenger.", slot_name(s));
            reply(pe, line);
            return;
        }
    }
    pe->ride = r.ride == 255 ? -1 : r.ride;
    if (old >= 0 && old != pe->ride) {
        snprintf(line, sizeof(line), "%s is no longer riding with you.", pe->name);
        to_driver(old, line);
        send_vehicle_all(old, 0);
    }
    if (pe->ride >= 0 && pe->ride != old) {
        snprintf(line, sizeof(line), "%s is now riding with you.", pe->name);
        to_driver(pe->ride, line);
        send_vehicle_all(pe->ride, 0);
    }
    net_say("net: %s rides %s%s", pe->name, pe->ride >= 0 ? "the car of " : "no car", pe->ride >= 0 ? slot_name(pe->ride) : "");
}

/* The co-driver peer of a slot's car named so (a passenger of that car whose name is the driver's), or 0. */
static Peer *codriver_peer(int s, const char *name) {
    int k;
    for (k = 0; g_peer && k < NET_PEERS; k++) {
        if (g_peer[k].on && g_peer[k].ride == s && g_peer[k].slot < 0 && strcmp(g_peer[k].name, name) == 0) return &g_peer[k];
    }
    return 0;
}

/* The host rides car s and is its co-driver of that name (he gave it at a hot swap). */
static int host_rides(int s, const char *name) {
    return g_role == NET_ROLE_HOST && !g_ded && g_host_own < 0 && g_ride == s && g_hp.name[0] && name && strcmp(name, g_hp.name) == 0;
}

/* The car of slot s changes hands at a hot swap's time: its node and driver are the co-driver's (a client `to`, or the
   host who rides it when 0); the driver before rides it (a client `from`, or the host when 0, who keeps his name and
   node to take it back); its record sent again, the change counted in the results. */
static void slot_driver_change(int s, Peer *from, Peer *to) {
    Slot *sl = &g_slot[s];
    char line[160], names[4][64], before[NET_NAME_MAX + 1];
    int n = 0, k;
    str_copy(before, sizeof(before), sl->name);
    if (from) {
        from->slot = -1;
        from->spectator = 1;
        from->ride = s;
    } else {
        str_copy(g_hp.name, sizeof(g_hp.name), sl->name);
        g_hp.node = sl->node;
        g_hp.uid = sl->uid;
        g_hp.nation = sl->nation;
        g_host_own = -1;
        g_own_slot = -1; /* (a server taken over kept its client's slot there) */
        g_ride = s;
        sl->role &= ~NET_VR_HOST;
    }
    if (to) {
        sl->node = to->node;
        str_copy(sl->name, sizeof(sl->name), to->name);
        sl->uid = to->uid;
        sl->nation = to->nation;
        to->slot = s;
        to->spectator = 0;
        to->ride = -1;
        to->ready = 1;
        to->last_car = thread_now_s();
    } else {
        sl->node = g_hp.node;
        str_copy(sl->name, sizeof(sl->name), g_hp.name);
        sl->uid = g_hp.uid;
        sl->nation = g_hp.nation;
        sl->role |= NET_VR_HOST;
        g_host_own = s;
        g_ride = -1;
    }
    sl->swap_to[0] = 0;
    sl->swaps++;
    if (sl->ai >= 0) {
        ai_net_driver(sl->ai, sl->name);
        str_copy(names[n++], sizeof(names[0]), sl->name);
        str_copy(names[n++], sizeof(names[0]), before);
        for (k = 0; k < sl->co_n && n < 4; k++) {
            if (strcmp(sl->co_name[k], before) != 0 && strcmp(sl->co_name[k], sl->name) != 0) str_copy(names[n++], sizeof(names[0]), sl->co_name[k]);
        }
        results_drivers(ai_slot(sl->ai), (const char (*)[64])names, n, 0);
        results_driver_changes(ai_slot(sl->ai), sl->swaps);
    }
    send_vehicle_all(s, 0);
    snprintf(line, sizeof(line), "%s took over %s's car", sl->name, before);
    net_say("net: %s (slot %d, %d driver change(s))", line, s, sl->swaps);
}

/* The server: a hot swap from the car's driver. Its time (class 3 subtype 38) to the co-driver; the setup's parts and the
   state (class 3 subtype 37) to the co-driver, then the slot is the co-driver's (its node, its name; the driver becomes a
   passenger of the car), its record sent again, the change counted in the results. */
void host_swap(Peer *pe, const NetEvent *e) {
    Peer *co;
    uint8_t pl[NET_PAYLOAD];
    NetSwap w;
    int s = pe->slot, host_co;
    if (e->kind == NET_EV_SETUP) {
        if (pe->ride >= 0 || s < 0) return;
        /* to the co-driver the swap under way goes to (its SWAPAT named him): the host himself takes them here */
        if (host_rides(s, g_slot[s].swap_to)) {
            client_swap_in(e);
            return;
        }
        co = g_slot[s].swap_to[0] ? codriver_peer(s, g_slot[s].swap_to) : 0;
        {
            int k;
            for (k = 0; g_peer && k < NET_PEERS && !co; k++) {
                if (g_peer[k].on && g_peer[k].ride == s && g_peer[k].slot < 0) co = &g_peer[k];
            }
        }
        if (co) send_rel(co, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, e));
        return;
    }
    if (!net_read_swap(e, &w) || w.slot != s || s < 0) {
        refused(__func__);
        return;
    }
    co = codriver_peer(s, w.name);
    /* (step 5's rest: or the host, who gave this car and rides it, as the game's: it looks for a passenger of that
       name, the host's node among them) */
    host_co = !co && host_rides(s, w.name);
    /* Allow Hotswaps is the command's; a stop's DRIVER line swaps without it (the stop tests only that the driver rides
       the car). */
    if ((!co && !host_co) || (!w.pit && net_option("Allow Hotswaps", 0) < 0.5f)) {
        reply(pe, "HotSwapping Disallowed");
        return;
    }
    if (co) send_rel(co, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, e));
    if (e->kind == NET_EV_SWAPAT) {
        /* The game asks nothing of the co-driver's own car (a passenger of the car; riding it needed its VEH installed,
           "Vehicle File Missing"): his machine takes the slot's vehicle. */
        str_copy(g_slot[s].swap_to, sizeof(g_slot[s].swap_to), w.name);
        if (host_co) client_swap_in(e);
        net_say("net: %s of %s's car to %s at %.2f s%s", w.pit ? "the pit stop's driver swap" : "hot swap", pe->name, co ? co->name : g_hp.name, (double)w.at,
            co && (strcasecmp(co->rveh, g_slot[s].veh) != 0 || memcmp(co->rcode, g_slot[s].upgrade, 8) != 0) ? " (his machine loads the slot's car)"
            : host_co ? " (the host takes his car back)" : "");
        return;
    }
    /* The car is the co-driver's now: its node and driver; the driver rides it. The host who takes his car back takes
       it here first, as a client's machine does (its passenger with the take-over bit). */
    if (host_co) client_swap_in(e);
    slot_driver_change(s, pe, co);
}

/* A client's Passenger Select: a spectator (no car of its own) with the server's Allow Passengers rides the car it
   watches, or stops riding it when it is the one ridden; an AI car refuses it, a vehicle not installed here cannot be
   ridden. "You are now riding with:" / "You are no longer riding with:". */
void net_passenger_select(int ai_index) {
    NetEvent e;
    NetRide r;
    char line[160];
    int s = slot_of_ai(ai_index);
    if (g_role != NET_ROLE_CLIENT || g_own_slot >= 0 || g_join_state != NET_JOIN_ACCEPTED) return;
    if (!(g_si.bits & NET_SI_PASSENGERS)) {
        show("Passengers Disallowed");
        return;
    }
    memset(&r, 0, sizeof(r));
    r.old = (uint8_t)(g_ride >= 0 ? g_ride : 255);
    if (s >= 0 && s == g_ride) {
        r.ride = 255;
        snprintf(line, sizeof(line), "%s %s", lang_tr("You are no longer riding with:"), slot_name(s));
        g_ride = -1;
        race_net_ride(-1);
    } else {
        if (s < 0 || (g_slot[s].role & NET_VR_AI)) {
            snprintf(line, sizeof(line), "%s has refused you as a passenger.", s >= 0 ? slot_name(s) : "?");
            show(line);
            return;
        }
        if (!apps_net_vehicle_known(g_slot[s].veh)) {
            show("Vehicle File Missing");
            return;
        }
        r.ride = (uint8_t)s;
        g_ride = s;
        race_net_ride(ai_index);
        snprintf(line, sizeof(line), "%s %s", lang_tr("You are now riding with:"), slot_name(s));
    }
    show(line);
    memset(&e, 0, sizeof(e));
    e.slot = 255;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_ride(&e, &r);
    send_event(0, &e);
}

int net_hotswap(void) {
    NetEvent e;
    NetSwap w;
    Slot *sl;
    float delay;
    if (g_role == NET_ROLE_NONE) return 0;
    if (g_role == NET_ROLE_HOST) {
        if (g_ded || g_host_own < 0 || net_option("Allow Hotswaps", 0) < 0.5f) {
            show(lang_tr("HotSwapping Disallowed"));
            return 1;
        }
        sl = &g_slot[g_host_own];
        if (g_swap_mode || sl->co_n <= 0 || !race_driving() || race_player_ai()) return 1;
        delay = settings_value("Driver Hotswap Delay", 3.0f);
        if (delay < 0) delay = 0;
        if (delay > 10000.0f) delay = 10000.0f;
        host_hand_ask(0, sl->co_name[0], race_clock() + delay);
        return 1;
    }
    if (!(g_si.bits & NET_SI_HOTSWAPS) || g_own_slot < 0) {
        show(lang_tr("HotSwapping Disallowed"));
        return 1;
    }
    sl = &g_slot[g_own_slot];
    if (g_swap_mode || sl->co_n <= 0 || !race_driving() || race_player_ai()) return 1;
    delay = settings_value("Driver Hotswap Delay", 3.0f);
    if (delay < 0) delay = 0;
    if (delay > 10000.0f) delay = 10000.0f;
    memset(&w, 0, sizeof(w));
    w.slot = (uint8_t)g_own_slot;
    w.at = (float)(race_clock() + delay);
    str_copy(w.name, sizeof(w.name), sl->co_name[0]);
    memset(&e, 0, sizeof(e));
    e.slot = (uint8_t)g_own_slot;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_swap(&e, &w);
    send_event(0, &e);
    g_swap_mode = 1;
    g_swap_pit = 0;
    g_swap_t = w.at;
    g_swap_slot = g_own_slot;
    str_copy(g_swap_name, sizeof(g_swap_name), w.name);
    net_say("net: hot swap asked: %s takes the car at %.2f s", w.name, (double)w.at);
    return 1;
}

/* A client's swap at a pit stop: the pit menu's DRIVER line on a co-driver riding the car makes the swap at the stop's
   end (its service with the driver's time, then half a second: the time to him, class 3 subtype 38), then as the
   command's: "You Lose Control In:" until then, the car's state and setup at that time. */
/* The host gives his own car (step 5's rest, as the game's host): the time to the co-driver riding it (class 3 subtype
   38), then swap_frame's countdown, state and setup to him, the car his and the host its passenger. */
static void host_hand_ask(int pit, const char *name, double at) {
    NetEvent e;
    NetSwap w;
    uint8_t pl[NET_PAYLOAD];
    int s = g_host_own;
    Peer *co = s >= 0 ? codriver_peer(s, name) : 0;
    if (!co) return;
    memset(&w, 0, sizeof(w));
    w.slot = (uint8_t)s;
    w.at = (float)at;
    w.pit = (uint8_t)pit;
    str_copy(w.name, sizeof(w.name), name);
    memset(&e, 0, sizeof(e));
    e.slot = (uint8_t)s;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_swap(&e, &w);
    send_rel(co, NET_EVENT, pl, net_write_event(pl, NET_PAYLOAD, &e));
    str_copy(g_slot[s].swap_to, sizeof(g_slot[s].swap_to), name);
    g_swap_mode = 1;
    g_swap_pit = pit;
    g_swap_t = w.at;
    g_swap_slot = s;
    str_copy(g_swap_name, sizeof(g_swap_name), name);
    net_say("net: %s asked on the host's own car: %s takes it at %.2f s", pit ? "the pit stop's driver swap" : "hot swap", name, (double)w.at);
}

void pit_swap_watch(void) {
    char name[64];
    double at;
    NetEvent e;
    NetSwap w;
    if (g_role == NET_ROLE_HOST && !g_ded && g_host_own >= 0 && !g_swap_mode && race_net_pit_swap(name, sizeof(name), &at)) {
        host_hand_ask(1, name, at);
        return;
    }
    if (g_role != NET_ROLE_CLIENT || g_own_slot < 0 || !race_net_pit_swap(name, sizeof(name), &at)) return;
    if (g_swap_mode) return;
    memset(&w, 0, sizeof(w));
    w.slot = (uint8_t)g_own_slot;
    w.at = (float)at;
    w.pit = 1;
    str_copy(w.name, sizeof(w.name), name);
    memset(&e, 0, sizeof(e));
    e.slot = (uint8_t)g_own_slot;
    e.stamp_ms = net_stamp_ms(race_clock());
    net_make_swap(&e, &w);
    send_event(0, &e);
    g_swap_mode = 1;
    g_swap_pit = 1;
    g_swap_t = w.at;
    g_swap_slot = g_own_slot;
    str_copy(g_swap_name, sizeof(g_swap_name), w.name);
    net_say("net: the pit stop's driver swap asked: %s takes the car at %.2f s", w.name, (double)w.at);
}

/* A client's hot swap from the server: its time (this passenger will take the car), the setup's parts, the state. */
void client_swap_in(const NetEvent *e) {
    NetSwap w;
    if (e->kind == NET_EV_SETUP) {
        NetSetup st;
        int k;
        if (!net_read_setup(e, &st)) return;
        g_setup_total = st.total;
        for (k = 0; k < st.count && st.first + k < 4096; k++) g_setup_v[st.first + k] = st.v[k];
        g_setup_got += st.count;
        return;
    }
    /* (step 5: or the held car this machine came back for, its slot as the server gave it before) */
    if (!net_read_swap(e, &w) || own_slot() >= 0 || (w.slot != g_ride && !(g_role == NET_ROLE_CLIENT && g_back.on && w.slot == g_back.slot))) return;
    if (e->kind == NET_EV_SWAPAT) {
        Slot *sl = &g_slot[w.slot];
        char path[PATH_CAP];
        g_swap_mode = 2;
        g_swap_t = w.at;
        g_swap_slot = w.slot;
        g_setup_total = g_setup_got = 0;
        net_say("net: hot swap: this machine takes %s's car at %.2f s", slot_name(w.slot), (double)w.at);
        /* The slot's car loaded now, during the countdown (the take-over makes the player's physics from the slot's
           vehicle, whatever car this machine chose: its VEH and its record's upgrade code). */
        if (apps_net_vehicle_path(sl->veh, path, sizeof(path)) && race_net_vehicle(path, sl->upgrade)) {
            net_say("net: hot swap: the slot's car %s, upgrade code %02x%02x%02x%02x %02x%02x%02x%02x, ready here", sl->veh, sl->upgrade[0], sl->upgrade[1],
                sl->upgrade[2], sl->upgrade[3], sl->upgrade[4], sl->upgrade[5], sl->upgrade[6], sl->upgrade[7]);
        } else {
            net_say("net: hot swap: the slot's car %s cannot be loaded here", sl->veh);
        }
        return;
    }
    {
        /* The take-over (the passenger with its bit: the car its own, the setup kept but for the steering lock and the
           brake pressure, the physics made again, then the car's type set from the remote car and its inner state put
           back, "GO!"): the car in motion where this machine shows it now (the remote car's place, axes and velocity at
           the session's clock), the field's shown car of the slot goes and the player's car takes its place; this
           machine drives the slot from now on. */
        NetInner ni;
        PhysInner in;
        AiRemote o;
        float pos[3], rot[9], vel[3], w3[3];
        int s = w.slot, k, kept = 0, have = 0, in_pits = 0;
        double now = race_clock();
        Slot *sl = &g_slot[s];
        memset(&o, 0, sizeof(o));
        if (sl->ai >= 0 && remote_pose(sl->ai, now, &o) && o.shown) {
            memcpy(pos, o.pos, sizeof(pos));
            memcpy(rot, o.rot, sizeof(rot));
            memcpy(vel, o.vel, sizeof(vel));
            in_pits = o.in_pits;
            have = 1;
        } else if (sl->rc.has) {
            /* Not shown (silent past Extrapolation Time): its latest state carried to now as the game extrapolates. */
            netcar_extrapolate(&sl->rc.s, now, &g_params, pos, rot, vel, w3);
            in_pits = sl->rc.s.in_pits;
            have = 1;
        }
        memset(&in, 0, sizeof(in));
        if (net_inner_unpack(w.inner, &ni)) {
            for (k = 0; k < 4; k++) {
                int j;
                in.off[k] = ni.off[k];
                in.flat[k] = ni.flat[k];
                in.bend[k] = ni.bend[k];
                for (j = 0; j < 3; j++) in.tread[k][j] = ni.tread[k][j];
                in.carcass[k] = ni.carcass[k];
                in.wear[k] = ni.wear[k];
                in.brake_temp[k] = ni.brake_temp[k];
                in.disc[k] = ni.disc[k];
                in.disc_fail[k] = ni.disc_fail[k];
            }
            in.fuel = ni.fuel;
            for (k = 0; k < 7; k++) in.aero[k] = ni.aero[k];
            in.life = ni.life;
        }
        if (w.setups && g_setup_total > 0 && g_setup_got >= g_setup_total && g_setup_total == phys_setting_count()) {
            for (k = 0; k < g_setup_total; k++) {
                PhysSetting *ps = phys_setting(k);
                if (!ps || strstr(ps->key, "SteerLock") || strstr(ps->key, "BrakePressure")) continue;
                if (g_setup_v[k] < ps->count) ps->setting = g_setup_v[k];
                kept++;
            }
            phys_apply_settings();
        }
        if (sl->ai >= 0) {
            /* The car's laps in this machine's results, now its player's entry (the game's same vehicle). */
            race_net_results_take(sl->ai, 1);
            race_boot(sl->ai);
        }
        sl->ai = -1;
        sl->local = 1;
        sl->vslot = 0;
        sl->has = 0;
        /* (the host who takes his car back: its record his again in host_swap, slot_driver_change) */
        if (g_role == NET_ROLE_HOST) g_host_own = s;
        else g_own_slot = s;
        g_ride = -1;
        g_swap_mode = 0;
        /* step 5: the way back to it from now on is this join's secret */
        if (g_role == NET_ROLE_CLIENT && g_jsecret_ok) {
            g_back.on = 1;
            g_back.slot = s;
            memcpy(g_back.secret, g_jsecret, 16);
        }
        race_net_countdown(lang_tr("You Gain Control In:"), "");
        if (have) {
            float v = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
            AiNetScore sc;
            race_net_take_car(pos, rot, vel, in_pits, &in, w.laps);
            /* The driver's scoring (the game's class 5 subtype 4 after the swap): laps, the lap under way, best, last. */
            memset(&sc, 0, sizeof(sc));
            sc.laps = w.laps;
            sc.lap_open = w.lap_open;
            sc.s1 = w.s1;
            sc.lap_start = w.lap_start;
            sc.split[0] = w.split[0];
            sc.split[1] = w.split[1];
            sc.best = w.best;
            sc.last = w.last;
            race_net_score_set(&sc);
            net_say("net: hot swap: this machine drives %s's car now (slot %d, %d laps, %.2f l, setup %s: %d settings) at %.3f s, taken at "
                "%.3f,%.3f,%.3f, %.2f m/s (%.1f km/h)",
                w.name[0] ? w.name : "?", s, w.laps, (double)in.fuel, w.setups ? "passed" : "not passed", kept, now, (double)pos[0], (double)pos[1],
                (double)pos[2], (double)v, (double)v * 3.6);
        } else {
            /* No state of the car here at all: it is taken where it stands in this machine's garage. */
            race_start_drive();
            net_say("net: hot swap: this machine drives %s's car now (slot %d): no state of it here, from its garage", w.name[0] ? w.name : "?", s);
        }
    }
}

/* The driver's machine after a hand-over: its slot's car becomes a field car shown from the network (the game's vehicle
   stays and becomes a remote one), its last own state as its latest (the co-driver's states take over from it, as newer
   ones), the passenger's view in it. */
static void shown_from_own(int s, const AiNetScore *score) {
    Slot *sl = &g_slot[s];
    int e, ai;
    NetCar c;
    NetCarState st;
    e = apps_net_entry_add(sl->veh, g_swap_name, sl->upgrade);
    ai = e >= 0 && race_active() ? net_field_add_remote() : -1;
    if (ai < 0) {
        net_say("net: hot swap: slot %d's car cannot be shown here (%s)", s, sl->veh);
        return;
    }
    sl->ai = ai;
    sl->vslot = ai_slot(ai);
    /* The same vehicle's scoring and results (the game's car stays and keeps them): the player's laps, lap open, sectors,
       best and last laps, and its results' laps, now the field car's. */
    ai_net_score_set(ai, score);
    race_net_results_take(ai, 0);
    memset(&c, 0, sizeof(c));
    c.slot = (uint8_t)s;
    c.gear = sl->gear;
    c.stamp_ms = net_stamp_ms(sl->stamp);
    memcpy(c.data, sl->data, NET_CAR_BYTES);
    memset(&sl->rc, 0, sizeof(sl->rc));
    decode_car(&c, &st);
    st.stamp = sl->stamp;
    netcar_take(&sl->rc, &st);
    {
        float gy;
        int tri = 0;
        if (track_ground_mt(st.pos[0], st.pos[1] + 1.0f, st.pos[2], 0.5f, &tri, &gy, 0, 0)) sl->ride = st.pos[1] - gy;
        else sl->ride = -1.0e9f;
    }
    map_build();
    race_net_ride(ai);
    net_say("net: hot swap: slot %d's car shown here as a remote car (field car %d) from its state at %.3f s, its %d laps, best %.3f s", s, ai, sl->stamp,
        score->laps, (double)score->best);
}

/* Each frame on a client: a swap's countdown, and the driver's hand-over at its time (the setup's parts with Driver Swap
   Setups, the state, then the player out of the car and a passenger of it). */
void swap_frame(void) {
    char text[96];
    double now = race_clock();
    Peer *co;
    int n;
    if (!g_swap_mode || !race_active()) return;
    n = (int)floor(g_swap_t + 0.5 - now);
    if (g_swap_mode == 2) {
        if (now <= g_swap_t + 10.0) {
            snprintf(text, sizeof(text), "%s %d %s", lang_tr("You Gain Control In:"), n < 0 ? 0 : n, lang_tr(n <= 1 ? "second" : "seconds"));
            race_net_countdown(lang_tr("You Gain Control In:"), text);
        } else {
            g_swap_mode = 0;
            race_net_countdown(lang_tr("You Gain Control In:"), "");
        }
        return;
    }
    if (now < g_swap_t) {
        snprintf(text, sizeof(text), "%s %d %s", lang_tr("You Lose Control In:"), n, lang_tr(n <= 1 ? "second" : "seconds"));
        race_net_countdown(lang_tr("You Lose Control In:"), text);
        return;
    }
    race_net_countdown(lang_tr("You Lose Control In:"), "");
    /* (the host's own car: its co-driver riding it, the setup's parts and the state to him alone) */
    co = g_role == NET_ROLE_HOST && own_slot() >= 0 ? codriver_peer(own_slot(), g_swap_name) : 0;
    if (g_role == NET_ROLE_HOST && !co) {
        net_say("net: hot swap of the host's own car: %s no longer rides it, the swap given up", g_swap_name);
        g_swap_mode = 0;
        return;
    }
    if (own_slot() >= 0 && sample_slot(own_slot(), 0)) {
        NetEvent e;
        NetSwap w;
        AiNetScore score;
        Slot *sl = &g_slot[own_slot()];
        int s = own_slot(), k, total = phys_setting_count(),
            with = (g_role == NET_ROLE_HOST ? net_option("Driver Swap Setups", 1) > 0.5f : (g_si.bits & NET_SI_SWAP_SETUPS) != 0) && total > 0 && total <= 4096;
        if (with) {
            /* The setup in parts (with Driver Swap Setups: the garage's settings). */
            for (k = 0; k < total; k += NET_SETUP_PART) {
                NetSetup st;
                int j;
                memset(&st, 0, sizeof(st));
                st.first = (uint16_t)k;
                st.total = (uint16_t)total;
                st.count = (uint8_t)(total - k < NET_SETUP_PART ? total - k : NET_SETUP_PART);
                for (j = 0; j < st.count; j++) st.v[j] = (uint16_t)phys_setting(k + j)->setting;
                memset(&e, 0, sizeof(e));
                e.slot = (uint8_t)s;
                e.stamp_ms = net_stamp_ms(now);
                net_make_setup(&e, &st);
                send_event(co, &e);
            }
        }
        memset(&w, 0, sizeof(w));
        w.slot = (uint8_t)s;
        w.at = (float)now;
        str_copy(w.name, sizeof(w.name), g_swap_name);
        w.has_state = 1;
        {
            /* The car's inner state: the game's 120 bytes. */
            PhysInner in;
            NetInner ni;
            memset(&ni, 0, sizeof(ni));
            if (phys_inner_get(&in)) {
                for (k = 0; k < 4; k++) {
                    int j;
                    ni.off[k] = (uint8_t)in.off[k];
                    ni.corner[k] = (uint8_t)in.off[k];
                    ni.flat[k] = (uint8_t)in.flat[k];
                    ni.bend[k] = in.bend[k];
                    for (j = 0; j < 3; j++) ni.tread[k][j] = in.tread[k][j];
                    ni.carcass[k] = in.carcass[k];
                    ni.wear[k] = in.wear[k];
                    ni.brake_temp[k] = in.brake_temp[k];
                    ni.disc[k] = in.disc[k];
                    ni.disc_fail[k] = in.disc_fail[k];
                }
                ni.fuel = in.fuel;
                for (k = 0; k < 7; k++) ni.aero[k] = in.aero[k];
                ni.life = (float)(in.life > 3.4028235e38 ? 3.4028235e38 : in.life);
            }
            net_inner_pack(&ni, w.inner);
        }
        w.laps = (uint16_t)(race_lap() > 0 ? race_lap() : 0);
        w.setups = (uint8_t)with;
        w.pit = (uint8_t)g_swap_pit;
        race_net_score_get(&score);
        w.laps = (uint16_t)(score.laps > 0 ? (score.laps < 9999 ? score.laps : 9999) : 0);
        w.lap_open = (uint8_t)(score.lap_open != 0);
        w.s1 = (uint8_t)(score.s1 & 3);
        w.lap_start = score.lap_open ? score.lap_start : -1.0f;
        w.split[0] = score.split[0];
        w.split[1] = score.split[1];
        w.best = score.best;
        w.last = score.last;
        memset(&e, 0, sizeof(e));
        e.slot = (uint8_t)s;
        e.stamp_ms = net_stamp_ms(now);
        net_make_swap(&e, &w);
        send_event(co, &e);
        {
            float v = sqrtf(sl->vel[0] * sl->vel[0] + sl->vel[1] * sl->vel[1] + sl->vel[2] * sl->vel[2]);
            net_say("net: hot swap: %s takes this machine's car (slot %d, %d laps, %.2f l, the setup %s) at %.3f s, left at %.3f,%.3f,%.3f, %.2f m/s "
                "(%.1f km/h)",
                g_swap_name, s, w.laps, (double)phys_fuel(), with ? "passed" : "not passed", now, (double)sl->pos[0], (double)sl->pos[1],
                (double)sl->pos[2], (double)v, (double)v * 3.6);
        }
        /* This machine rides the car now: the player leaves it, and the slot's car is a remote car here at once, shown
           from its last state (the vehicle keeps its pose and becomes remote, its driver the co-driver), until the
           co-driver's states come. */
        race_net_hand_car();
        sl->local = 0;
        if (g_role == NET_ROLE_HOST) {
            /* the host's own car is its co-driver's now: shown here as his, the host its passenger */
            shown_from_own(s, &score);
            slot_driver_change(s, 0, co);
        } else {
            g_own_slot = -1;
            g_ride = s;
            shown_from_own(s, &score);
        }
    }
    g_swap_mode = 0;
}

/* Step 5 (the port's): a client made administrator presses the monitor's Boot, Add AI, Restart Race or Restart Weekend:
   the command sent to the server, sealed, which runs it as the host's own buttons; 1 sent. */
int net_admin_button(const char *kind, int ai_pick) {
    char line[NET_CHAT_MAX + 1];
    int s;
    if (g_role != NET_ROLE_CLIENT || g_own_slot < 0 || !(g_slot[g_own_slot].role & NET_VR_ADMIN)) return 0;
    if (strcmp(kind, "APP_BUTTON_MULTIPLAYER_KICK") == 0) {
        s = slot_of_ai(ai_pick);
        if (s < 0 || !g_slot[s].used) return 0;
        snprintf(line, sizeof(line), "/boot %s", g_slot[s].name);
    } else if (strcmp(kind, "APP_BUTTON_MULTIPLAYER_ADDAI") == 0) {
        str_copy(line, sizeof(line), "/addai");
    } else if (strcmp(kind, "APP_BUTTON_MULTIPLAYER_RESTART_RACE") == 0) {
        str_copy(line, sizeof(line), "/restartrace");
    } else if (strcmp(kind, "APP_BUTTON_MULTIPLAYER_RESTART_EVENT") == 0) {
        str_copy(line, sizeof(line), "/restartweekend");
    } else {
        return 0;
    }
    net_say("net: %s pressed by an administrator: %s sent to the server, sealed", kind, line);
    return seal_send(line);
}

int net_boot_ai(int ai_index, const char *reason) {
    int s = slot_of_ai(ai_index);
    Peer *pe = s >= 0 ? peer_by_slot(s) : 0;
    NetBye b;
    uint8_t pl[NET_PAYLOAD];
    char line[160];
    if (g_role != NET_ROLE_HOST || !pe) return 0;
    b.reason = 1;
    snprintf(b.text, sizeof(b.text), "You have been booted%s%s", reason && reason[0] ? ": " : "", reason ? reason : "");
    send_rel(pe, NET_BYE, pl, net_write_bye(pl, NET_PAYLOAD, &b));
    snprintf(line, sizeof(line), "%s was removed from the game: %s", pe->name, reason && reason[0] ? reason : "Booted");
    system_message(line);
    pe->closing = 1;
    pe->close_at = thread_now_s() + 2.0;
    return 1;
}

/* A client gone (left, booted, timed out): its car unloaded (spec_multijoueur 8.8), the others told. */
void drop_peer(Peer *pe, const char *why, int announce) {
    char line[160];
    int s = pe->slot;
    if (g_peer && pe >= g_peer && pe < g_peer + NET_PEERS) netdl_host_drop((int)(pe - g_peer));
    net_say("net: %s dropped: %s (sent %u datagrams, %u again; received %u, %u duplicates)", pe->name, why, pe->conn.pkts_out, pe->conn.resent,
        pe->conn.pkts_in, pe->conn.dups);
    nc_peer_gone(pe, why);
    if (s >= 0 && s < NET_SC_SLOT && g_slot[s].used && announce && car_hold(s, 0)) {
        /* step 5 (~MP Car Hold, the port's): a driver who left or whose line went silent (not one booted) keeps his car;
           the server's AI drives it until he comes back or the hold ends (hold_frame) */
        g_slot[s].driver_at = pe->addr;
        send_vehicle_all(s, pe);
        snprintf(line, sizeof(line), port_tr("%s left: the AI holds his car for %d s."), pe->name, (int)(g_hold_s + 0.5f));
        system_message(line);
        net_say("net: %s's car (slot %d) held by the AI for %.0f s (%s)", pe->name, s, (double)g_hold_s, why);
        free(pe->svm);
        pe->svm = 0;
        pe->on = 0;
        return;
    }
    if (s >= 0 && s < NET_SLOTS && g_slot[s].used) {
        /* Its record kept for its return. */
        int laps = 0, k = g_gone_n < GONE_MAX ? g_gone_n++ : GONE_MAX - 1;
        float best = 0;
        if (g_slot[s].ai >= 0) ai_timing(g_slot[s].ai, &laps, &best, 0, 0);
        str_copy(g_gone[k].name, sizeof(g_gone[k].name), g_slot[s].name);
        str_copy(g_gone[k].veh, sizeof(g_gone[k].veh), g_slot[s].veh);
        g_gone[k].uid = g_slot[s].uid;
        memcpy(g_gone[k].upgrade, g_slot[s].upgrade, 8);
        g_gone[k].laps = laps;
        if (g_slot[s].ai >= 0) race_boot(g_slot[s].ai);
        slot_clear(s);
        send_vehicle_all(s, pe);
    }
    if (announce) {
        snprintf(line, sizeof(line), "%s left the game.", pe->name);
        system_message(line);
    }
    free(pe->svm);
    pe->svm = 0;
    pe->on = 0;
}

/* Edit Grid's Accept on the host's page: the qualifying order edited by hand; a joiner after it makes the server
   warn. */
void net_grid_edited(void) {
    char line[400];
    int id[NET_SLOTS + 1], n, k;
    size_t at;
    if (g_role != NET_ROLE_HOST) return;
    g_grid_edited = 1;
    n = race_grid_order(id, NET_SLOTS);
    at = (size_t)snprintf(line, sizeof(line), "net: Edit Grid: the qualifying order enacted:");
    for (k = 0; k < n && at < sizeof(line); k++) {
        int sl = id[k] < 0 ? 0 : slot_of_ai(id[k]);
        at += (size_t)snprintf(line + at, sizeof(line) - at, " %d.%s", k + 1, slot_name(sl));
    }
    net_say("%s", line);
}

void net_field_changed(void) {
    int s;
    if (g_role != NET_ROLE_HOST) return;
    dl_items_update();
    for (s = 0; s < NET_SLOTS; s++) {
        int was = g_slot[s].used;
        if (s == g_host_own) continue;
        if (was && g_slot[s].local && (g_slot[s].ai < 0 || !ai_present(g_slot[s].ai))) {
            slot_clear(s);
            send_vehicle_all(s, 0);
        }
    }
    for (s = 0; s < ai_count(); s++) {
        int v = ai_slot(s), k;
        if (v > 0 && v < NET_SLOTS && ai_present(s) && !ai_remote(s) && slot_by_vslot(v) < 0) {
            host_slots();
            if ((k = slot_by_vslot(v)) >= 0) send_vehicle_all(k, 0);
        }
    }
}
