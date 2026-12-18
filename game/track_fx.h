/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The effects a track places (the port's track animations, never the game's; ~Track Effects, PORTING "Track animations
   of the port"): a scene's EffectKind= line gives a look (a TDF Reaction= line of a smoke's kind: dust, dirt or
   tiresmoke, which no car takes by itself), its Effect= lines the places that emit it (steam, a chimney's smoke, a
   fountain's spray, a waterfall's foam). Their puffs are the track's particles (particles.h), drawn as the game draws
   its smokes; every draw of them is the port's own (particles_declare_own), never the game's random tables: the
   simulation is the same with them or without them. */
#pragma once

/* The track's lines forgotten (a new scene). */
void trackfx_reset(void);
/* A scene's EffectKind= line: its name and the Reaction= text of the line. 0 when not kept (the choice off, a reaction
   not understood, or not of a smoke's kind). */
int trackfx_kind(const char *name, const char *reaction);
/* A scene's Effect= line: its kind's name, its place, its puffs a second, their velocity (m/s), how far across they
   start from it (m, in x and in z), their alpha's factor, and how near the camera must be for it to emit (m). 0 when
   not kept. */
int trackfx_place(const char *kind, const float pos[3], float rate, const float vel[3], float spread, float intensity,
                  float reach);
/* Every frame the session's effects run: the places within their reach of the eye emit (t the effects' clock). */
void trackfx_frame(float dt, double t, const float eye[3]);
/* The scene's kinds and places in the log, and its lines not kept (nothing when it has none). */
void trackfx_log(void);
