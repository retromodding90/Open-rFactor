/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* The game's list of display modes (spec_pc_video 2.1, 2.2, 9.13), written once for rfpc (plat_pc_vidmode.c, option
   UseConfigVideoMode) and for the launcher (which writes Config.ini's VideoMode in a copy, as rF Config.exe did): the
   game keeps no width or height in Config.ini, VideoMode is an index in a list of the adapter's modes it builds with
   Direct3D 9 at each start:
   - the adapter VideoDriver (Direct3D's order), whose identifier, written as the game writes it, must be VideoGUID;
   - the adapter's modes for the formats X1R5G5B5, R5G6B5, A8R8G8B8 and X8R8G8B8 in that order, each in Direct3D's order,
     kept when the width is at least MinimumVidRes' first number, the height at least its second, and the width and the
     height at most MaximumVidRes' first number (the exe compares the height to the largest width); an adapter of vendor
     0x104A takes 1024 x 768 as its largest;
   - one entry for each (width, height, refresh rate), in the order first met.
   Written from the spec's prose. The Direct3D 9 of Windows (d3d9.dll)
   is loaded only for this; no device is made. */

typedef struct OrfVideoMode {
    unsigned w, h, refresh;
} OrfVideoMode;

typedef struct OrfAdapter {
    char name[128];
    char guid[64]; /* as the game writes VideoGUID */
    unsigned vendor;
    int screen_x, screen_y, screen_known;
} OrfAdapter;

/* The adapters Direct3D 9 lists (VideoDriver is the index), at most cap; -1 without Direct3D 9. */
int orf_adapters(OrfAdapter *out, int cap);
/* The game's modes of adapter (count; *list malloc'd), its identity in info; -1 without Direct3D 9, -2 no such adapter. */
int orf_game_modes(int adapter, int min_w, int min_h, int max_w, OrfVideoMode **list, OrfAdapter *info);

/* FSAA (Config.ini) as the screen's samples rfpc asks for (vk_core.c; the launcher's settings show them), 1 none
   (spec_pc_video 1.5, 7.2): 2, 3, 4, 6, 16 as they are, the game's masked types; 3 and 6 have no such count in Vulkan
   (powers of two only): none, as the game when the card did not announce the type (spec_finitions_pc 3.2); 32 to 36,
   the driver's non-maskable qualities 0 to 4, to 2, 4, 8, 8, 16 (the port's choice: their meaning was the driver's);
   0, 1, 5, 7 to 15, 37 and more: none, as the game (it had no mode for them). A count the GPU lacks: none, as the game
   when the card refused the mode (vk_core.c). */
int orf_fsaa_samples(int fsaa);
