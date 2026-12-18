/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A Lua script's box: the sandbox every script of a player's mod runs in, a menu theme (theme.c) or a HUD widget
   (hudwidgets_lua.c), each in its own Lua state (docs/MODDING_THEMES.md and docs/MODDING_WIDGETS.md, "The sandbox and
   the limits"):

   - Lua 5.4 with base, string, table, math and utf8 only; load takes text only, dofile, loadfile and string.dump are
     gone; require reads <name>.lua of the box's folder; print writes to log.txt.
   - Its memory bounded (the allocator counts the state's bytes) and its calls' time (a hook every 1000 instructions
     stops a call past its limit: a script that loops never freezes the game).
   - It reads the files of its own folder only (relative paths, no "..", no drive; a zip of the Mods folder is read
     where modfs.h mounts it).
   - It writes nothing but its store (sys.save, themestore.h): one file of the port's own folder, named by the box.

   The interfaces a script calls (theme_api.c, theme_gfx.c) find their box from the state (luabox_of). */
#pragma once

#include "lua.h"

#include <stddef.h>
#include <stdint.h>

#define LUABOX_NAME 64

typedef struct ThemeStore ThemeStore;

typedef struct LuaBox {
    lua_State *L;
    const char *kind;           /* "theme" or "widget": its lines in log.txt start "<kind>: <name>: " */
    char name[LUABOX_NAME];     /* its folder's (or zip's) name */
    char dir[512];              /* its folder (a zip of Mods is read where modfs.h mounts it) */
    void (*log)(const char *line);
    /* Its store: <port folder>/<store_dir>/<name>.txt; kept in memory only while memory_only() (the tests). */
    const char *store_dir;
    int (*memory_only)(void);
    int write_counts;           /* 1: writing the store counts in the call's time (a HUD widget's, called each frame) */
    ThemeStore *store;
    int store_read, store_said;
    /* The limits: memory (bytes), time per call (microseconds; set by luabox_call). */
    size_t mem_used, mem_peak, mem_limit;
    uint64_t call_start, call_limit;
    int call_depth, timed_out;
    uint64_t host_us; /* the game's own time within the running call (luabox_host): not the script's */
} LuaBox;

/* The box's state made: the sandbox, the hook, its memory limit. kind, name, dir, log, store_dir set before.
   1 made; 0 no state. */
int luabox_open(LuaBox *b, size_t mem_limit);
/* Its state closed and its store let go (the fields set before luabox_open kept). */
void luabox_close(LuaBox *b);
/* The box of a state (luabox_open's), 0 for another. */
LuaBox *luabox_of(lua_State *L);
/* A line of log.txt: "<kind>: <name>: <text>". */
void luabox_say(const LuaBox *b, const char *fmt, ...);

/* A file of the box's folder: rel a relative path ('/' or '\' between folders, no "..", no drive, no root); 1 read
   (*data malloc'd), 0 refused or not there. luabox_path: its full path. */
int luabox_read(const LuaBox *b, const char *rel, uint8_t **data, size_t *size);
int luabox_path(const LuaBox *b, const char *rel, char *out, size_t cap);
/* A file's key for the caches of the boxes' pictures and fonts (theme_gfx.c): the box's folder and rel. */
void luabox_key(const LuaBox *b, const char *rel, char *out, size_t cap);


/* A global function of the script, pushed: 1; 0 (nothing pushed) when it has none. */
int luabox_fn(LuaBox *b, const char *name);
/* The function under its nargs arguments called within the time limit (limit_us from the outermost call; a nested call
   keeps its limit). The Lua status: LUA_OK, or the error's message with its traceback left on the stack. *us: the
   outermost call's time (0 for a nested one), *host_us the game's own time in it (luabox_host). */
int luabox_call(LuaBox *b, int nargs, int nresults, uint64_t limit_us, uint64_t *us, uint64_t *host_us);
/* A script's file loaded and run (its first run): as luabox_call. */
int luabox_run_file(LuaBox *b, const char *rel, uint64_t limit_us, uint64_t *us);
/* The game's own work within the running script's call (a press that loads a series, a track's map read): its time
   is the game's, not the script's (the time limit moves on by it). LUABOX_HOST(expr): expr timed so (plat.h's
   clock). */
void luabox_host(uint64_t us);
#define LUABOX_HOST(expr)                                                                                              \
    do {                                                                                                               \
        uint64_t luabox_t0_ = thread_now_us();                                                                         \
        expr;                                                                                                          \
        luabox_host(thread_now_us() - luabox_t0_);                                                                     \
    } while (0)

/* sys's functions every box has (docs/MODDING_THEMES.md, "sys"): sys.save(key, text), sys.load(key), sys.read(file),
   sys.log(text), sys.memory(), sys.time(), sys.date(). */
int luabox_l_save(lua_State *L);
int luabox_l_load(lua_State *L);
int luabox_l_read(lua_State *L);
int luabox_l_log(lua_State *L);
int luabox_l_memory(lua_State *L);
int luabox_l_time(lua_State *L);
int luabox_l_date(lua_State *L);
