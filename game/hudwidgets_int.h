/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The HUD widgets' state shared by their files (hudwidgets.h): hudwidgets.c (the layout, the parts' zones, the mouse),
   hudwidgets_panel.c (the panel and the hover's frame, drawn) and hudwidgets_lua.c (the widgets written in Lua). */
#pragma once

#include "hudwidgets.h"
#include "hudwidgets_text.h"
#include "luabox.h"
#include "themestore.h"

/* The look and the feel, in one place (the author may change them). Sizes are fractions of the screen's height. */
#define HUDW_POINTER_SECONDS 3.0f /* the pointer shows this long after the mouse last moved */
#define HUDW_EDGE_PX 2            /* the pointer this near the right edge opens the panel */
#define HUDW_SLIDE_SECONDS 0.15f  /* the panel's slide in or out */
#define HUDW_LEAVE_SECONDS 0.3f   /* the panel closes this long after the pointer left it */
#define HUDW_DRAG_PX 4            /* a press moved less than this is a click, not a drag */
#define HUDW_SCALE_MIN 0.5f       /* a widget's size, of the game's: at least */
#define HUDW_SCALE_MAX 3.0f       /* and at most */
#define HUDW_GRIP 0.022f          /* the resizing grip's side, at the box's bottom right corner */
#define HUDW_MARKS 64             /* the panel's rows whose letters are told apart (hudwidgets_panel.c) */
#define HUDW_LUA_MAX 16           /* the Lua widgets listed (the panel's room on a screen): the first found */

/* A widget written in Lua (hudwidgets_lua.c): its pack, its description (widget.ini), its box, its state. */
enum { HUDW_LUA_OFF, HUDW_LUA_RUNNING, HUDW_LUA_STOPPED };
typedef struct HudwLua {
    LuaBox box;           /* its Lua state; box.name its pack's name (folder or zip), box.dir its folder */
    HudwDesc desc;        /* its widget.ini (its title its pack's name when it gives none) */
    int state;            /* HUDW_LUA_*: not loaded (off), running, stopped (its error or its time: why) */
    char why[200];
    uint64_t window_us;   /* its time in the drawing window (its calls, the game's own work left out) */
} HudwLua;

typedef struct HudWidget {
    char key[THEMESTORE_KEY + 1]; /* its key in the layout: "game-tach" */
    const char *name;             /* its name in English (the panel translates it) */
    int icon;                     /* the game's icon (FTINGAME01) the panel shows for it; 0: a letter of its name */
    int game_switch;              /* 1: its on/off is the game's option (the virtual mirrors' Rearview), the panel's
                                     switch shows and sets that option */
    HudwLua *lua;                 /* a widget written in Lua (its name its own, not translated); 0 a part of the game */
    /* the layout */
    int on;
    int placed;    /* moved or resized: x, y, h hold its box */
    float x, y, h; /* its box's top left corner and height, fractions of the screen */
    /* the frames' */
    unsigned wanted; /* the last frame the game would draw it (its option on, the camera's HUD) */
    unsigned drawn;  /* the last frame it was drawn */
    int order;       /* its place in that frame's drawing: the one drawn last is on top */
    float bx, by, bw, bh; /* its box on the screen then, pixels */
    float dw, dh;         /* its box's size at the game's place then: the size its scale is of */
} HudWidget;

typedef struct HudwState {
    HudWidget *w;
    int n, room;
    unsigned frame; /* the driving frames, counted by hudw_input */
    int order;      /* the parts drawn so far this frame */
    float sw, sh;   /* the screen, pixels */
    int read;       /* the layout read for this session */
    /* the pointer */
    int have, mx, my;
    unsigned buttons;
    float shown; /* seconds the pointer still shows */
    int active;  /* the widgets take the mouse this frame (not the free view, the box of Escape...) */
    /* the panel */
    float open;  /* 0 shut .. 1 open */
    int opening; /* sliding in, or open */
    float away;  /* seconds since the pointer left it */
    int hot;     /* its row under the pointer (hudw_panel_hit) */
    /* the hover and the drag */
    int hover;          /* the widget under the pointer, -1 none */
    int drag;           /* the widget pressed, -1 none */
    int resizing;       /* pressed on its grip */
    int dragging;       /* moved past HUDW_DRAG_PX since the press */
    int press_x, press_y;
    float grab_x, grab_y; /* the pointer from the box's corner at the press (the top left, or the bottom right) */
    int mirror_eighths;   /* hudw_mirror_eighths' last settled answer */
} HudwState;

extern HudwState g_hudw;

/* The panel's rows (hudw_panel_hit): a widget's index, or one of these. */
enum { HUDW_ROW_NONE = -1, HUDW_ROW_PANEL = -2, HUDW_ROW_RESET = -3 };

/* The row of the panel at the pointer (HUDW_ROW_PANEL: the panel, no row; HUDW_ROW_NONE: outside it). */
int hudw_panel_hit(int mx, int my);
/* The panel's left edge while open as far as it is (the screen's width when shut). */
float hudw_panel_left(void);
/* Drawn (hudw_draw): the frame of the widget under the pointer or dragged, then the panel. */
void hudw_hover_draw(void);
void hudw_panel_draw(void);

/* hudwidgets.c: the layout written (after a change), every widget back to the game's (the panel's "Game layout"). */
void hudw_save(void);
void hudw_reset(void);
/* A line of log.txt. */
void hudw_say(const char *fmt, ...);
/* A widget at its default: at its place, on (a Lua widget off). */
void hudw_default(HudWidget *w);

/* hudwidgets_lua.c: at the session's entry, the Lua widgets listed after the game's parts (their states closed
   first), then those the layout turns on loaded; one turned on or off in the panel; drawn over the HUD (hudw_draw);
   a click in one (on_click); the name the panel shows. */
void hudw_lua_find(void);
void hudw_lua_load_on(void);
void hudw_lua_switch(HudWidget *w);
void hudw_lua_draw(void);
void hudw_lua_click(HudWidget *w, int mx, int my);
const char *hudw_name(const HudWidget *w);

