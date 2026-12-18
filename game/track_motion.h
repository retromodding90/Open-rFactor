/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The track's materials that move (the port's track animations, never the game's; PORTING "Track animations of the
   port"): a scene's line names a material that sways in the wind (SwayMaterial=, ~Foliage Wind) and leans away from the
   cars (its Push=, ~Grass Pushed By Cars), or one that waves (FlagMaterial=, ~Waving Flags). Its program reads, at each
   vertex, a motion pair the lots carry in their layout's last uv pair (motion_write) and, at each bind, the rows of its
   motion in eye space (motion_rows); its vertex program moves the position before the projection
   (GfxProgFeat.motion). A scene without these lines, or with their choices off, is drawn as before, to the pixel. */
#pragma once

#include <stdint.h>

#include "gfx.h"
#include "gmt.h"
#include "shaders.h"

enum { MOTION_NONE = 0, MOTION_SWAY = 1, MOTION_FLAG = 2 };

/* The track's lines forgotten (a new scene). */
void motion_reset(void);
/* A scene's line: kind MOTION_SWAY (v: Fact x and y, Push radius and strength) or MOTION_FLAG (v: Wave amplitude,
   waves, speed, 0), the material's name, the line's Weight= word ("" the kind's own: Height for a sway, U for a flag).
   0 when its choice is off or its words are not understood (the line is then ignored, as the game ignores it). */
int motion_add(int kind, const char *material, const float v[4], const char *weight);
/* The motion of a material by its name: its kind (MOTION_*), its index in *id; MOTION_NONE without one. Read while the
   materials are resolved (any thread: the table no longer changes once the scene's file is read). */
int motion_of(const char *material, int *id);
/* The scene's moving materials in the log, and its lines not kept (nothing when it has none). */
void motion_log(void);
/* 1 when a material leans away from the cars (its Push=, its choice on): the cars' places are then wanted. */
int motion_wants_cars(void);
/* Once a frame: the frame's game time (paused 0); the cars' places in the world (n at most GFX_MOTION_CARS are kept,
   the first ones: the caller gives the nearest to the eye). */
void motion_tick(float dt);
void motion_cars(const float (*pos)[3], int n);
/* The rows of material id's motion for a view (view: its world -> eye matrix, column-major), GfxMatParams.mo. */
void motion_rows(int id, const float view[16], float rows[GFX_MOTION_ROWS][4]);
/* The motion pair of each vertex of a primitive appended to a lot (dst: its first vertex, in r's layout), written over
   the layout's last uv pair: the weight (a sway's height above its mesh's pivot along its up axis, above the
   primitive's lowest vertex for a mesh placed in the world (its pivot the world's origin), or a coordinate of
   its base uv pair; a flag's, signed by the side its face looks to, so that both faces of a cloth move together) and
   the phase (its mesh's pivot's x + z, each tree its own; a mesh in world space, its pivot the world's origin: a tenth
   of the vertex's own x + z). The mesh is at its pose (its pivot and turn moved with it). */
void motion_write(const RMat *r, const GmtPrim *p, const GmtMesh *mesh, uint8_t *dst);
