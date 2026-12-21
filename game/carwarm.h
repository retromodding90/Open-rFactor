/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A car's files read ahead (port, not in the game; PORTING "Models loaded without holding a frame"): before the main
   thread reads what a car asked for needs (a model's ask, read in steps between the frames: spin_async.c; a driver
   arriving online: net_models.c), a thread of its own, at the background's priority, reads the files it will read
   and lists the folders its lookups will walk: through the mods' archives (a member unpacked into their cache there,
   not on the main thread), into the system's memory. The main thread then reads them again, the game's way, from
   memory, with the listings read there (fsutil.h fs_keep_take): nothing is decided on that thread. No thread (it
   could not start): nothing is put, the main thread reads them itself, as before. */
#pragma once

#include "fsutil.h"

typedef struct CarWarm CarWarm;

/* What is read: CARWARM_LOOKS the files its model's ask reads (the VEH, its GEN, upgrades, cockpit and cameras, the
   game's Config.ini); CARWARM_PHYSICS also those its addition to a session reads (its HDV and the gears, damage, body,
   engine and tyres files the HDV names, the talent's files). The files the main thread reads are kept in memory with
   the listings (fs_keep_file), the GEN only read through (the load thread reads it). */
enum { CARWARM_LOOKS = 1, CARWARM_PHYSICS = 2 };

/* The car's files put to be read (the thread started at the first, from the main thread); 0 when none is put. */
CarWarm *car_warm_put(const char *veh_path, unsigned what);
/* 1 once they are read. */
int car_warm_ready(const CarWarm *w);
/* Read: the listings read for them moved into `into` (none when the mounted archives changed meanwhile:
   modfs_generation), w freed; not read yet: given up (car_warm_drop). */
void car_warm_take(CarWarm *w, FsKeep *into);
/* Given up (read or not): freed, now or once read. */
void car_warm_drop(CarWarm *w);
/* The thread stopped, the files put and not read given up (at the end). */
void car_warm_stop(void);
