/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The track's textures by name as a thread other than the main one reads them (the models' load thread: spin_async.c).
   The track's table (track_textures.c) grows on the main thread while the frames go on (a seen region's materials,
   track_view.c), so the load thread reads a copy of its names instead, which the main thread keeps up with the table's
   changes. */
#pragma once

/* The main thread, between two frames while models are being made: the copy follows the track's table (the indices
   that changed; made whole when the table moved). */
void scenetex_refresh(void);
/* As track_tex_known: the track holds a texture of that name (made, not a place held), in the copy. Any thread. */
int scenetex_known(const char *key);
/* The copy given back (the program's end). */
void scenetex_free(void);
