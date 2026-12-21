/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * The scene's lights as the game keeps them (spec_eclairage.md, read in the exe): every Light= block of the SCN
 * (directional, omni, volume, spot), the omni lights that light the objects whose mesh asks for them (GMT flag
 * 0x4000000) per vertex, at most 6 an object, the night lamps (lights named NIGHTLIGHT...) switched on and off with the
 * sun, their glows (instances NIGHTLIGHT<suffix>GLOW), the directional light's Intensity.
 *
 * Common code: the track (track.c) gives the SCN's lights and asks for its meshes' lists; the cars (spin.c) ask for
 * their instances'; the programs read a list as GfxMatParams.op / oc / on (omni_params).
 */
#pragma once

#include "gfx.h"

#define OMNI_LIST GFX_OMNI_MAX

/* A list of lights for an object (indices into the scene's lights, in the order the game gives them). */
typedef struct OmniList {
    int n;
    int id[OMNI_LIST];
} OmniList;

/* Light types of the SCN (spec 1.1). */
enum { OMNI_DIRECTIONAL = 2, OMNI_OMNI = 3, OMNI_VOLUME = 4, OMNI_SPOT = 5 };

/* A Light= block as the SCN reader reads it (spec 1.1): name (upper case), type, position, direction, colour 0..1,
   range (the second value of Range, 100 without), Intensity (1 without), Hotspot (degrees, a spot's cone; 0 without),
   Active, Moveable. */
typedef struct OmniSceneLight {
    char name[64];
    int type, active, moveable;
    float pos[3], dir[3], color[3], range, intensity, hotspot;
} OmniSceneLight;

/* Forget the scene's lights (a track is unloaded or another loads). */
void omni_clear(void);
/* A light of the scene; other types than the four are not kept. */
void omni_scene_light(const OmniSceneLight *light);
/* A group's Light line (spec_scene_reflets 6): the scene's light of that name (upper case), the directional ones
   searched before the omni ones; an omni light found is taken out of the scene's list and lights nothing any more. 1
   when one is taken. Before any list is made (the scene's load). */
int omni_take(const char *name);
/* The first directional light's Intensity (the materials' light block, spec 7): 1 without one. */
float omni_sun_intensity(void);
/* The scene's omni lights, and those on now (the game's count: nothing of spec 3 is done while it is 0). */
int omni_count(void);
int omni_live(void);
/* Changes whenever a light goes on or off (lists made from the state of before are made again). */
unsigned omni_epoch(void);

/* The index the lights near a place are found with (the plan's cells, the night lamps by name), made once the scene's
   lights are all read (the track's load, before its meshes): without it each search looks at every light, with the
   same answers. Read only afterwards, by any thread; a light added or taken out drops it. */
void omni_index(void);
/* The game's list for a mesh's sphere (world space, spec 2.2): the lights on whose sphere (range) touches it, in the
   scene's order; more than 6: the 6 nearest its centre (a Moveable light 1e6 further, squared). The main thread's. */
void omni_list_for(const float c[3], float r, OmniList *out);
/* The lights whose sphere touches it whatever their state (a mesh that does not move): their indices, all of them, in
   the scene's order, into *ids (grown as needed, the caller's to free); the count, -1 short of room. Any thread once
   the index is made. */
int omni_candidates(const float c[3], float r, int **ids, int *cap);
/* The game's list of such a mesh for the lights on now: its candidates (all of them, in order) narrowed as
   omni_list_for does. The main thread's. */
void omni_list_from(const int *cand, int n, const float c[3], OmniList *out);

/* The view about to be drawn (GL column-major): the lights in its eye space, for omni_params. */
void omni_view(const float view[16]);
/* The omni part of a material's parameters for a list (0: none): positions in the current view's eye space. */
void omni_params(const OmniList *l, GfxMatParams *m);

/* A mod's shader's omni registers for a list: positions in world space with range^2, colours with 1 / range; the count. */
int omni_registers(const OmniList *list, float pos[][4], float col[][4]);

/* The night lamps (spec 5). A session starts: the lamps take the state the sun asks at the first step. */
void omni_session_start(float threshold);
/* A step of the time of day: t the session's clock (s), bright the sun's brightness of the step before (|directional
   colour|, 0..sqrt 3). */
void omni_night_step(double t, float bright);
/* The light an instance NIGHTLIGHT<suffix>GLOW shows (its lamp: the first of that name), -1 for any other name
   (without case). Any thread once the index is made. */
int omni_glow_lamp(const char *instance);
/* 1 while the light is on (a glow is shown with its lamp). */
int omni_on(int light);

/* ~Spot Lights (spots.h): a spot of the scene (a light of type SPOT) as the lit programs take it: its place, its
   direction (of length 1; 0 without), the cosine of half its cone (Hotspot), its range, its colour x Intensity^2, on
   now or not. */
typedef struct OmniSpot {
    float pos[3], dir[3], cos_half, range, col[3];
    int on;
} OmniSpot;
/* The scene's spots once the index is made (omni_index), in its order: their count, the k-th one. */
int omni_spot_count(void);
void omni_spot(int k, OmniSpot *out);
/* Changes whenever a spot goes on or off, or the scene's spots change. */
unsigned omni_spot_epoch(void);
/* Port tool (log): the lamps' figures. */
void omni_status(char *out, size_t cap);
