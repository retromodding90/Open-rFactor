/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What a HUD widget's Lua state gets of the menu themes' interface (hudwidgets_lua.c; docs/MODDING_WIDGETS.md, "The
   interface"): gfx (theme_gfx.c) drawing in the widget's own units onto its box, and the readers of game, lang and sys
   that only read (theme_api.c). */
#pragma once

#include "lua.h"
#include "luabox.h"

/* The widget's interface registered in its state: gfx without the theme's view, loading picture and menu pictures;
   game's readers (hud, standings, map, trace, inputs, weather, session, laptime, laps, track, mode); lang.tr, upper
   and file; sys's time, frame, log, read, memory, date, save and load (sys.widget its name). */
void theme_api_open_widget(lua_State *L);
/* game.trace's laps recorded while on (the widgets run): a theme records them only while it is active. */
void theme_trace_keep(int on);
/* Where gfx draws until theme_gfx_frame_end: a unit of the script at (ox + k x, oy + k y) of the screen, its sizes
   times k, cut to clip (x, y, w, h in pixels) when given. */
void theme_gfx_frame(float ox, float oy, float k, const float *clip);
void theme_gfx_frame_end(void);
/* A picture of a box's folder drawn in the screen's pixels (the panel's mark of a widget, its Icon), through gfx's
   cache: 0 when it cannot be read. */
int theme_gfx_box_image(const LuaBox *b, const char *rel, float x, float y, float w, float h, unsigned color);
/* The pictures and fonts gfx keeps of a folder's files let go (dir: a box's luabox.h dir; 0 every one). */
void theme_gfx_forget(const char *dir);
