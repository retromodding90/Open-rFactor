/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Car Tool's list of the cars (carlist.c; PORTING "Car Tool (the port's own)"): every car of the copy, its mods'
   archives and folders included, as the launcher's lists show them (orf_cars.h's rule, read here from the game's own
   catalogue and series): a car is one HDV, every VEH that drives it; its series are the installed rFm files (but those
   whose Vehicle Filter takes every vehicle, "*") whose Vehicle Filter one of its vehicles passes (its Classes, rfm.c's
   rule) under the rFm's VehiclesDir; sorted by its first folder under VehiclesDir, its second, then its name, without
   case. Each with the series Car Tool may load it under, in the order it tries them (CarListTry), and the vehicle of
   the first: a car is read in the studio with its series' files only, as its race reads it (~Mod Series Apart). The
   list is read with every mod (apps.h apps_every_mod). */
#pragma once

#include "common.h"

#define CARLIST_MODS 32
#define CARLIST_TRIES 4

/* A series a car may be loaded under: the rFm and one of the car's vehicles it takes. Tried in this order (the first
   whose race lists the vehicle: apps.h apps_test_series, apps_test_vehicle): the series of the archive the vehicle
   comes from (its own mod), the game's own series (they read every mod), the other series; each group in the order of
   the series' list. Those taking every vehicle ("*", which read every mod) only for a car no other series takes. */
typedef struct CarListTry {
    char rfm[64]; /* its rFm file name */
    char veh[64]; /* the vehicle it takes: its VEH file name */
} CarListTry;

typedef struct CarToolCar {
    char name[128];       /* the HDV's name without its extension */
    char example[160];    /* one of its vehicles (Description, else Team), as the list shows it beside the name */
    char folder[128];     /* its first folder under VehiclesDir (a car of no series is listed under it) */
    char second[128];     /* its second one (the sort) */
    char hdv[PATH_CAP];   /* its HDV under the game's folder ("GameData\Vehicles\...") */
    char veh[PATH_CAP];   /* the vehicle Car Tool loads: its VEH, full path */
    char vdir[PATH_CAP];  /* the VehiclesDir its files are looked for under, full path */
    char rfm[64];         /* the series it is loaded under: its rFm file name ("" none takes it) */
    /* the series it may be loaded under, in the order they are tried (rfm the first) */
    CarListTry tries[CARLIST_TRIES];
    int ntries;
    unsigned in_mod;      /* bit m: one of its vehicles is in series m of the list */
    int vehicles;
} CarToolCar;

typedef struct CarList {
    CarToolCar *car;
    int n;
    char mod[CARLIST_MODS][80]; /* the series, by their Mod Name */
    int nmods;
} CarList;

/* The list read from the game's catalogue and series (apps.c): 1 done. */
int carlist_build(CarList *l);
void carlist_free(CarList *l);
/* Each vehicle of the catalogue whose model is the GEN (full path), with the VehiclesDir (full path) its files are
   looked for under, as the list finds it: each() gives 0 to stop there. 1 when no vehicle stopped it, 0 without a
   catalogue too. */
int carlist_gen_vehicles(const char *gen, int (*each)(const char *veh, const char *vdir, void *ctx), void *ctx);
