/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A car that joins a session while others drive, its model made first on the models' load thread (spin.h
   spin_body_ask; PORTING "Models loaded without holding a frame"), then what its addition reads of its vehicle and
   its sounds read on the thread that prepares cars (carprep.h, ai.h ai_vehicle_prepare, sound.h sound_ahead_read;
   PORTING "A car's arrival prepared on another thread"): the server gives a driver his slot, and a machine adds
   another machine's car, once its model is in its body and its vehicle read, so that no frame of anyone is held for
   it and no temporary vehicle stands for it (~MP Car When Ready, port.h). Without it, or without the load thread
   (rfpc.ini AsyncLoads), the game's way: the model loaded at once at the join, and with the server's Delay Vehicle
   Graphics the temporary vehicle shown meanwhile. */

#include "net.h"

#include "ai.h"
#include "apps.h"
#include "carprep.h"
#include "carwarm.h"
#include "common.h"
#include "fsutil.h"
#include "net_internal.h"
#include "plat.h"
#include "port.h"
#include "physics.h"
#include "race.h"
#include "sound.h"
#include "spin.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* What a joining car's addition reads, read meanwhile: its files (carwarm.h), then, once its model is there, its
   vehicle on the thread that prepares cars (vehicle_waits). */
typedef struct VehWait {
    CarWarm *warm;
    CarPrep *prep;
    uint64_t since; /* when its vehicle began to wait for its files (thread_now_us), 0 not yet */
    int put;        /* its vehicle's reads put (or not to be) */
} VehWait;

/* A driver's ready message (the server) or a car's record (a client) kept while its model is made: its ask
   (SPIN_ASKING while read, then its body; 0 none). */
typedef struct DriverWait {
    int model;
    VehWait veh;
    uint32_t token; /* its peer's (another peer in the same place drops the wait) */
    NetReady r;
} DriverWait;

typedef struct CarWait {
    int model;
    VehWait veh;
    NetVehicle v;
} CarWait;

static DriverWait g_driver_wait[NET_PEERS];
static CarWait g_car_wait[NET_SLOTS];
/* the message taken again with its model in: never waited for twice; the listings and files read for its addition */
static int g_taking;
static FsKeep *g_taking_keep;

/* How long a car's vehicle waits for its files read ahead (a cold cache's archives unpacked first): then it is read
   without them. */
#define VEH_FILES_WAIT_US 4000000u

/* ~MP Car When Ready (port.h): the car added once its model is made and its vehicle read, on their threads; it needs
   the models' load thread. */
static int when_ready(void) {
    return port_on(PORT_MP_CAR_WHEN_READY) && plat_async_loads();
}

int net_field_add_remote(void) {
    /* Adding a car reads its physics' files and the talent's files again for the whole field (ai_field.c add_car),
       each found by a listing of its folder: the folders listed once for them all (the same answers). A car whose
       model was made first had those files read meanwhile on other threads (carwarm.h, carprep.h): the addition takes
       their listings and bytes, and its vehicle's tables (ai.h ai_vehicle_offer); what is left is the game's own work
       on the field's tables (PORTING "A car's arrival prepared on another thread"). */
    FsKeep *keep = g_taking_keep;
    int kept, ai;
    g_taking_keep = 0;
    if (fs_cache_on()) {
        fs_keep_free(keep);
        keep = 0;
    } else if (!keep) {
        keep = fs_keep_new();
    }
    kept = fs_keep_enter(keep);
    ai = race_add_remote();
    if (kept) fs_keep_leave(keep);
    fs_keep_free(keep);
    return ai;
}

/* The ask of the model of that VEH with that upgrade code, with its paint, followed (*model: SPIN_ASKING while it is
   read, then its body): 1 while it is read or made, 0 when it is there or cannot be asked. */
static int model_waits(int *model, const char *veh_file, const uint8_t code[8]) {
    if (*model == SPIN_ASKING) {
        char path[PATH_CAP];
        *model = apps_net_vehicle_path(veh_file, path, sizeof(path))
                     ? spin_body_ask(path, code, SPIN_ASK_CODE | SPIN_ASK_PAINT) : 0;
        if (*model == SPIN_ASKING) return 1;
    }
    return *model > 0 && spin_body_loading(*model);
}

/* ---- its vehicle read on the thread that prepares cars ---- */

typedef struct VehJob {
    char path[PATH_CAP];
    uint8_t code[8];
    int body;
    AiVehPrep *prep;
    SoundAhead *sound; /* its sounds, read with its upgrade levels as its first sound reads them (race_replay.c) */
} VehJob;

static void veh_job_run(void *arg) {
    VehJob *j = arg;
    j->prep = ai_vehicle_prepare(j->path, j->code, j->body);
    phys_ai_code_begin(j->code);
    sound_ahead_read(j->sound, j->path);
    phys_ai_code_end();
}

static void veh_job_free(void *arg) {
    VehJob *j = arg;
    ai_vehicle_prep_free(j->prep);
    sound_ahead_free(j->sound);
    free(j);
}

static void vehicle_wait_drop(VehWait *w) {
    car_warm_drop(w->warm);
    car_prep_drop(w->prep);
    memset(w, 0, sizeof(*w));
}

/* Its vehicle's job put, its files read ahead first (VEH_FILES_WAIT_US at most): 1 while it waits for them; 0 put, or
   none to put (no model, no thread: the addition reads it itself). */
static int vehicle_put(VehWait *w, int model, const char *veh_file, const uint8_t code[8]) {
    uint64_t now = thread_now_us();
    FsKeep *keep = 0;
    VehJob *j;
    if (model <= 0 || !car_prep_able()) {
        w->put = 1;
        return 0;
    }
    if (!w->since) w->since = now;
    if (w->warm && !car_warm_ready(w->warm) && now - w->since < VEH_FILES_WAIT_US) return 1;
    w->put = 1;
    if (!(j = calloc(1, sizeof(*j))) || !apps_net_vehicle_path(veh_file, j->path, sizeof(j->path)) ||
        !(keep = fs_keep_new())) {
        free(j);
        return 0;
    }
    memcpy(j->code, code, sizeof(j->code));
    j->body = model;
    j->sound = sound_ahead_new();
    car_warm_take(w->warm, keep);
    w->warm = 0;
    if (!(w->prep = car_prep_put(veh_job_run, j, veh_job_free, keep))) {
        fs_keep_free(keep);
        free(j);
    }
    return 0;
}

/* 1 while the car waits for its vehicle's reads (once its model is there: model its body). */
static int vehicle_waits(VehWait *w, int model, const char *veh_file, const uint8_t code[8]) {
    if (!w->put && vehicle_put(w, model, veh_file, code)) return 1;
    return w->prep && car_prep_state(w->prep) == 0;
}

/* The car taken: what was read for it handed to its addition (net_field_add_remote: its listings and files; its
   vehicle offered, ai.h ai_vehicle_offer; its sounds into the sound system's cache). 1 its vehicle offered, -1 its
   reads given back (a value of the session they would have changed, or a read only the main thread may make: its
   addition reads it, the game's way), 0 none made. */
static int vehicle_hand(VehWait *w) {
    int state = w->prep ? car_prep_state(w->prep) : 0, offered = 0;
    g_taking_keep = fs_keep_new();
    if (w->prep && state != 0) {
        VehJob *j = car_prep_take(w->prep, g_taking_keep);
        w->prep = 0;
        if (j && state > 0) {
            sound_ahead_keep(j->sound);
            j->sound = 0;
        }
        if (j && j->prep) {
            ai_vehicle_offer(j->prep);
            j->prep = 0;
            offered = 1;
        }
        if (j) veh_job_free(j);
    }
    if (g_taking_keep) {
        car_warm_take(w->warm, g_taking_keep);
        w->warm = 0;
    }
    vehicle_wait_drop(w);
    return offered ? 1 : state ? -1 : 0;
}

/* After its addition (added: 0 when its driver or record went meanwhile): what it did not take given up, and the
   log's line (how: vehicle_hand's). */
static void vehicle_handed(int how, int added, const char *who, const char *veh) {
    int untaken = ai_vehicle_offer(0);
    fs_keep_free(g_taking_keep);
    g_taking_keep = 0;
    if (!added) return;
    if (how > 0 && !untaken)
        net_say("net: %s's car %s: its vehicle read on the thread that prepares cars first", who, veh);
    else if (how)
        net_say("net: %s's car %s: its vehicle read at its addition (%s)", who, veh,
                how > 0 ? "the one prepared not taken" : "its reads given back");
}

/* The model of a joining car asked of the load thread: its ask to follow, 0 when there is none to wait for (the join
   goes on at once, the game's way); the files its addition reads put to be read meanwhile (w). */
static int model_asked(const char *veh_file, const uint8_t code[8], VehWait *w) {
    int model = SPIN_ASKING;
    char path[PATH_CAP];
    if (g_taking || !when_ready() || !race_active()) return 0;
    if (!model_waits(&model, veh_file, code)) return 0;
    vehicle_wait_drop(w);
    w->warm = apps_net_vehicle_path(veh_file, path, sizeof(path)) ? car_warm_put(path, CARWARM_PHYSICS) : 0;
    return model;
}

int net_model_wait_driver(const Peer *pe, const NetReady *r) {
    int k = (int)(pe - g_peer), model;
    if (k < 0 || k >= NET_PEERS || !(model = model_asked(r->veh, r->upgrade, &g_driver_wait[k].veh))) return 0;
    g_driver_wait[k].model = model;
    g_driver_wait[k].token = pe->token;
    g_driver_wait[k].r = *r;
    net_say("net: %s's car %s: its model made on the load thread first", pe->name, r->veh);
    return 1;
}

int net_model_wait_car(const NetVehicle *v) {
    int model = model_asked(v->veh, v->upgrade, &g_car_wait[v->slot].veh);
    if (!model) return 0;
    g_car_wait[v->slot].model = model;
    g_car_wait[v->slot].v = *v;
    net_say("net: slot %d (%s): its model made on the load thread first", v->slot, v->name);
    return 1;
}

int net_model_temp_shown(void) {
    /* with ~MP Car When Ready the car joins with its own model: no temporary vehicle stands for it */
    return race_net_delay_graphics() && !when_ready() && race_net_temp_body() > 0;
}

/* A car's record still the one kept: the slot holds that car, not added yet (a new record or its leaving drops it),
   and not this machine's own (a driver back for his held car takes it as his own meanwhile: net_swap.c). */
static int car_still(const CarWait *w) {
    const Slot *sl = &g_slot[w->v.slot];
    return sl->used && sl->ai < 0 && own_slot() != w->v.slot && strcasecmp(sl->veh, w->v.veh) == 0 &&
           strcmp(sl->name, w->v.name) == 0 && memcmp(sl->upgrade, w->v.upgrade, 8) == 0;
}

void net_models_frame(void) {
    int k, how, added;
    for (k = 0; k < NET_PEERS && g_peer; k++) {
        DriverWait *w = &g_driver_wait[k];
        Peer *pe = &g_peer[k];
        if (!w->model || model_waits(&w->model, w->r.veh, w->r.upgrade)) continue;
        if (vehicle_waits(&w->veh, w->model, w->r.veh, w->r.upgrade)) continue;
        w->model = 0;
        how = vehicle_hand(&w->veh);
        added = pe->on && pe->token == w->token && pe->slot < 0;
        g_taking = 1;
        if (added) host_ready_take(pe, &w->r);
        g_taking = 0;
        vehicle_handed(how, added, pe->name, w->r.veh);
    }
    for (k = 0; k < NET_SLOTS; k++) {
        CarWait *w = &g_car_wait[k];
        if (!w->model || model_waits(&w->model, w->v.veh, w->v.upgrade)) continue;
        if (vehicle_waits(&w->veh, w->model, w->v.veh, w->v.upgrade)) continue;
        w->model = 0;
        how = vehicle_hand(&w->veh);
        added = car_still(w);
        g_taking = 1;
        if (added) client_vehicle_add(&w->v);
        g_taking = 0;
        vehicle_handed(how, added, w->v.name, w->v.veh);
    }
}
