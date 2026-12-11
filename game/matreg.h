/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The game's registry of materials by name (spec_materiaux_textures 1).
 *
 * The engine keeps one list of every material loaded, by name, for the whole scene (the track, the cars, the
 * showroom): the first material read under a name is the one every later GMT that names it is drawn with, the later
 * definition being dropped. An entry lives while a mesh holds it. The cars' generic materials (wccarbody...) are
 * renamed after their car's load: shared inside a car, never by the next one. A material with a stage
 * flagged 0x100 is unique to its load and never shared.
 *
 * The port applies it to each GMT just read, before its materials are resolved (track_build.c adopt, spin_meshes.c
 * adopt_mesh): matreg_mesh puts in mesh->materials[] the registered definition of each name (registering the ones not
 * known yet) and takes a reference for the holder; matreg_release lets the holder's references go (a model freed, the
 * track unloaded); matreg_car_end renames the generic names the car's load registered.
 */
#pragma once

#include "gmt.h"

typedef struct MatRegHold {
    int *ids; /* the entries held (entry index + 1, with the registry's generation in the high bits) */
    int n, cap;
} MatRegHold;

/* Each material of a GMT just read: the definition registered under its name, or its own registered now. Counts the
   materials that took another GMT's definition (log line by the caller), 0 otherwise. */
int matreg_mesh(GmtMesh *mesh, MatRegHold *hold);
/* A car's load ended: its generic names (the 23 of the game's table) renamed apart, tag the car's own; with ~Tread Per
   Car (port.h), its TREAD, TREADMED and TREADLOW too (the game keeps them global). */
void matreg_car_end(int tag);
/* The holder's references let go; an entry no holder keeps leaves the registry. */
void matreg_release(MatRegHold *hold);
/* Port tool, log.txt: entries, materials substituted so far, bytes held. */
void matreg_line(char *out, size_t cap);
/* Port tool (test word "matsurvey"): fn is called for each material that takes an earlier GMT's definition (0: none),
   with its name, the base map its own definition names and the one of the definition it is drawn with. */
void matreg_note(void (*fn)(const char *name, const char *own, const char *drawn));
