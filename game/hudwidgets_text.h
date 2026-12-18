/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD widgets' texts read from files (hudwidgets.h), without Lua and without the game (tools/filefuzz fuzzes
   them): a line of the player's layout, and a widget's widget.ini (docs/MODDING_WIDGETS.md, "widget.ini"). */
#pragma once

#include <stddef.h>

#define HUDW_API 1 /* the widgets' interface (widget.ini's Api, sys.api) */

/* The text of a widget's line in the layout read: "<x> <y> <h> <on>", or "- - - <on>" for a widget at the game's
   place (x, y, h fractions of the screen, on 0 or 1). 1 when it is one. */
int hudw_layout_value(const char *text, size_t len, int *placed, float *x, float *y, float *h, int *on);

/* A widget's widget.ini read: its [Widget] keys. */
typedef struct HudwDesc {
    int api;              /* Api: the interface it is written for (0: none given) */
    char title[96];       /* Name.<code> in the game's language (Name.pt for any Portuguese), else Name; "" none */
    char main[128];       /* Main: its first script, main.lua by default */
    char icon[128];       /* Icon: a picture of its folder the panel shows ("" none: a letter of its name) */
    float unit_w, unit_h; /* Size: its size in its own units at x 1 (a unit is a pixel at 1080 lines), 300 x 200 by
                             default, 16 to 3840 each, its height 1080 at most */
    float place_x, place_y; /* Place: its top left corner before the player moves it, fractions of the screen (0.02,
                               0.3 by default) */
    char fault[200];      /* the values not taken as written, said ("" none) */
} HudwDesc;
/* text: widget.ini's text; lang: the game's language's code (porttext.h port_lang_code). 1 when its Api is one this
   program has (1 to HUDW_API), the rest at its defaults where a value is missing or wrong (said in fault). */
int hudw_desc_read(const char *text, const char *lang, HudwDesc *d);
