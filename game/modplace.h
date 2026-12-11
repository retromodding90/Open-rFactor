/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The places of the game's Mods folder (the user's wish of 10 December 2026; docs/MODS.md, "The categories of the Mods
   folder"; PORTING "Mod archives (port choice)", the categories): its top and its two category folders, Mods/Series
   (what brings a series or cars) and Mods/Locations (what brings tracks only). A zip or a mod's folder in a category
   is a mod exactly as at the top: the same reading, the same order and the same conflicts, by its name alone, wherever
   it is. A name is one mod: when two places have it, the first of the top, Series and Locations is read, the others
   are not. The same rule in rfpc (game/modfs.c), the multiplayer (game/netdl_client.c, game/srvcopy.c) and
   Open-rFactor.exe (its view of a copy, its Mods page, which moves each mod of the top into its category). */

#include "ascii.h"

#define MOD_PLACES 3 /* the top of Mods, then its categories, in the order a name is looked for */
#define MOD_SERIES "Series"
#define MOD_LOCATIONS "Locations"

/* The places by number, in that order (mod_place's i, mod_category's answer). */
enum { MOD_PLACE_TOP = 0, MOD_PLACE_SERIES = 1, MOD_PLACE_LOCATIONS = 2 };

/* Place i's folder under Mods: "" its top, then the categories; 0 past the last. */
static inline const char *mod_place(int i) {
    return i == MOD_PLACE_TOP ? "" : i == MOD_PLACE_SERIES ? MOD_SERIES : i == MOD_PLACE_LOCATIONS ? MOD_LOCATIONS : 0;
}

/* 1 when name, a folder of the top of Mods, is one of its categories (never a mod itself). */
static inline int mod_is_category(const char *name) {
    return ascii_ieq(name, MOD_SERIES) || ascii_ieq(name, MOD_LOCATIONS);
}

/* The category a mod belongs in by what it brings (its VEH, GDB and rFm files as mounted): MOD_PLACE_SERIES (an rFm or
   a car), MOD_PLACE_LOCATIONS (tracks only: a GDB, no rFm and no car), MOD_PLACE_TOP (nothing that tells: it stays at
   the top). */
static inline int mod_category(int veh, int gdb, int rfm) {
    return rfm || veh ? MOD_PLACE_SERIES : gdb ? MOD_PLACE_LOCATIONS : MOD_PLACE_TOP;
}
