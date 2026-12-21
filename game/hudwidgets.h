/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD's widgets (port choice ~HUD Widgets; docs/MODDING_WIDGETS.md; PORTING "HUD widgets (port choice)"): every
   part the game's HUD draws while driving (hud.c: the stats bar, the tachometer, the MFD, the icons, the message
   centre, the Automap, Show Seating; race_draw.c: the virtual mirrors) is a widget the player moves, resizes and turns
   off, as in Assetto Corsa's apps. A part is drawn by the game's own code in a zone of its own: the screen's zone
   while it was never moved (the screen is then the game's, to the pixel), else that zone scaled and moved so that the
   part's box lands where the player put it (the same scale across and down: its proportions kept).

   The mouse (a PC): moved, the system's pointer shows for 3 s; at the screen's right edge a panel slides in, the
   widgets listed (a click turns one on or off; "Game layout" puts every one back); over a widget its frame shows, a
   drag moves it, its corner's grip resizes it. Nothing pauses. In the free view (and the drone camera) the mouse is the
   camera's: no pointer, no panel, nothing taken.

   The widgets written in Lua (docs/MODDING_WIDGETS.md): those of the game's Mods/Widgets (the player's, and on the PC
   the program's, which its installer puts there; the PS Vita's VPK carries its own), each listed in the panel after
   the game's parts, off until turned on there; each runs in its own Lua state (the menu themes' sandbox, luabox.h)
   and draws in its box over the HUD; one in error or too slow stops alone.

   The layout: per player profile, in the port's own folder (<port folder>/widgets_data/layout/<profile>.txt, the
   format of themestore.h), each widget's place and height as fractions of the screen and its on/off; a widget never
   moved has no place there. Written whole beside, then in its place, at each change. */
#pragma once

/* The game's parts, in the panel's order. */
typedef enum HudWidgetPart {
    HUDW_STATS,    /* the stats bar (laps, position) */
    HUDW_TACH,     /* the tachometer (gear, speed, fuel, needle) */
    HUDW_MFD,      /* the MFD, its seven pages (the box of the tallest) */
    HUDW_ICONS,    /* the flags' and warnings' icons */
    HUDW_MESSAGES, /* the message centre */
    HUDW_AUTOMAP,  /* the Automap (the lap as a line, a dot per car) */
    HUDW_SEATING,  /* Show Seating (multiplayer) */
    HUDW_MIRROR,   /* the virtual mirrors (its on/off stays the game's: Rearview and Toggle Mirror) */
    HUDW_GAME_PARTS
} HudWidgetPart;

/* A zone the HUD's parts are placed in (pixels of the screen): the screen's (display.h) or a widget's. */
typedef struct HudwZone {
    float x, y, w, h;
} HudwZone;

/* At each session's entry (hud_load): the player's layout read again (the profile may have changed), the Lua widgets
   listed again (hudwidgets_lua.c) and those on loaded. */
void hudw_session(void);
/* Before a session's load (main.c): Mods/Widgets read again offline, its archives mounted again when a pack was
   added, changed or taken out since the last mount (modfs.h modfs_widgets_changed); online at the next start. root:
   the game's folder. */
void hudw_mods_fresh(const char *root);
/* Once a driving frame, before its drawing (main_drive.c): the mouse read, the panel, the hover, a drag; dt its time in
   seconds, the screen's size in pixels. */
void hudw_input(float dt, float screen_w, float screen_h);
/* A part about to be drawn (the game would draw it this frame): base the screen's zone, box the part's box in fractions
   of it (x, y, w, h); *out the zone to draw it in (the base itself while it was never moved, and always with ~HUD
   Widgets 0). 0 when the player turned it off, or a program's mode leaves it out (addon.h addon_hud_part_off):
   nothing drawn. */
int hudw_part(HudWidgetPart part, const HudwZone *base, const float box[4], HudwZone *out);
/* The virtual mirrors' bounds on the screen as placed this frame, their black frames included (pixels: x, y, w, h):
   what a 2D drawn after them keeps clear of. 0 when they were not drawn this frame. */
int hudw_mirror_box(float box[4]);
/* Over the frame's HUD (main_drive.c, after it): the frame of the widget under the pointer, the panel. */
void hudw_draw(void);
/* 1 while the system's pointer is to be shown (moved less than 3 s ago, the panel open or a drag going on). */
int hudw_pointer(void);
/* The rear view's target size (cockpit.c), in eighths of the game's (8: the texture MIRROR's, 1024 x 64): the virtual
   mirror widget's scale while it is drawn enlarged, rounded up to an eighth, at most 24 (x 3); its settled size only
   (a resize going on keeps the one before: the target is made again once, at the release). */
int hudw_mirror_eighths(void);
