/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/*
 * ~Spot Lights (docs/PORTING.md "Spot lights (port choice)"): the scene's spots on about the eye, put in a square of
 * cells for the lit programs, which add their light at each pixel (gfx.h GfxSpots). The game reads the SCN's spots
 * and lights nothing with them (spec_eclairage 3.4).
 */
#pragma once

#include "gfx.h"

#include <stddef.h>

/* The spots about the eye at the world's place eye, and the eye's place from their square's corner into eye_o (w: 1 /
   the cell's side); 0 when the choice is off or no spot is on about it. The square is made again when the eye has
   gone far from its centre or a spot went on or off. The main thread's. */
const GfxSpots *spots_about(const float eye[3], float eye_o[4]);
/* Port tool (log): the square's figures. */
void spots_status(char *out, size_t cap);
