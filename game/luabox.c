/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A Lua script's box (luabox.h): its state in the sandbox, its limits, its files, its store, and the sys functions
   every box has. Shared by the menu themes (theme.c) and the HUD widgets (hudwidgets_lua.c). */
#include "luabox.h"

#include "common.h"
#include "fsutil.h"
#include "plat.h"
#include "themestore.h"

#include "lauxlib.h"
#include "lualib.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

/* The box whose call runs now (the game's own work within it is not its time: luabox_host). */
static LuaBox *g_running;

void luabox_say(const LuaBox *b, const char *fmt, ...) {
    char text[600], line[700];
    va_list ap;
    if (!b->log) return;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    snprintf(line, sizeof(line), "%s: %s: %s", b->kind, b->name, text);
    b->log(line);
}

/* ---- the limits ---- */

static void *box_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    LuaBox *b = (LuaBox *)ud;
    if (!ptr) osize = 0;
    if (nsize == 0) {
        free(ptr);
        b->mem_used -= osize;
        return 0;
    }
    if (nsize > osize && b->mem_limit && b->mem_used - osize + nsize > b->mem_limit) return 0;
    {
        void *q = realloc(ptr, nsize);
        if (!q) return 0;
        b->mem_used = b->mem_used - osize + nsize;
        if (b->mem_used > b->mem_peak) b->mem_peak = b->mem_used;
        return q;
    }
}

LuaBox *luabox_of(lua_State *L) {
    void *ud = 0;
    return lua_getallocf(L, &ud) == box_alloc ? (LuaBox *)ud : 0;
}

/* Every 1000 instructions: past the call's time, an error (the script stops there). */
static void box_hook(lua_State *L, lua_Debug *ar) {
    LuaBox *b = luabox_of(L);
    (void)ar;
    if (b && b->call_start && thread_now_us() - b->call_start > b->call_limit) {
        b->timed_out = 1;
        luaL_error(L, "the %s's call took more than %d ms (a loop?)", b->kind, (int)(b->call_limit / 1000u));
    }
}

static int msg_handler(lua_State *L) {
    const char *msg = lua_tostring(L, 1);
    if (!msg) msg = luaL_typename(L, 1);
    luaL_traceback(L, L, msg, 1);
    return 1;
}

int luabox_call(LuaBox *b, int nargs, int nresults, uint64_t limit_us, uint64_t *us, uint64_t *host_us) {
    lua_State *L = b->L;
    LuaBox *was = g_running;
    uint64_t t0 = thread_now_us();
    int base = lua_gettop(L) - nargs, rc;
    if (us) *us = 0;
    if (host_us) *host_us = 0;
    lua_pushcfunction(L, msg_handler);
    lua_insert(L, base);
    if (b->call_depth++ == 0) {
        b->call_start = t0;
        b->call_limit = limit_us;
        b->host_us = 0;
    }
    g_running = b;
    rc = lua_pcall(L, nargs, nresults, base);
    g_running = was;
    if (--b->call_depth == 0) {
        b->call_start = 0;
        if (us) *us = thread_now_us() - t0;
        if (host_us) *host_us = b->host_us;
    }
    lua_remove(L, base);
    return rc;
}

void luabox_host(uint64_t us) {
    if (g_running && g_running->call_start) {
        g_running->call_start += us;
        g_running->host_us += us;
    }
}

int luabox_fn(LuaBox *b, const char *name) {
    if (!b->L) return 0;
    if (lua_getglobal(b->L, name) == LUA_TFUNCTION) return 1;
    lua_pop(b->L, 1);
    return 0;
}

/* ---- its files ---- */

/* A relative path that stays in the box's folder: no root, no drive, no ".." segment. */
static int rel_ok(const char *rel) {
    const char *p;
    if (!rel || !rel[0] || rel[0] == '/' || rel[0] == '\\' || strchr(rel, ':')) return 0;
    for (p = rel; *p; p++) {
        if (p[0] == '.' && p[1] == '.' && (p == rel || p[-1] == '/' || p[-1] == '\\')) return 0;
    }
    return 1;
}

int luabox_path(const LuaBox *b, const char *rel, char *out, size_t cap) {
    if (!rel_ok(rel)) return 0;
    snprintf(out, cap, "%s/%s", b->dir, rel);
    return 1;
}

void luabox_key(const LuaBox *b, const char *rel, char *out, size_t cap) {
    snprintf(out, cap, "%s/%s", b->dir, rel);
}

int luabox_read(const LuaBox *b, const char *rel, uint8_t **data, size_t *size) {
    char path[PATH_CAP];
    *data = 0;
    *size = 0;
    return luabox_path(b, rel, path, sizeof(path)) && read_file(path, data, size);
}

int luabox_run_file(LuaBox *b, const char *rel, uint64_t limit_us, uint64_t *us) {
    char chunk[160];
    uint8_t *data = 0;
    size_t size = 0;
    int rc;
    if (us) *us = 0;
    if (!luabox_read(b, rel, &data, &size)) {
        lua_pushfstring(b->L, "%s not found", rel);
        return LUA_ERRFILE;
    }
    snprintf(chunk, sizeof(chunk), "@%s", rel);
    rc = luaL_loadbufferx(b->L, (const char *)data, size, chunk, "t");
    free(data);
    if (rc != LUA_OK) return rc;
    return luabox_call(b, 0, 0, limit_us, us, 0);
}

/* ---- the sandbox ---- */

/* load(chunk [, name [, mode [, env]]]): text only (the base library's load refuses nothing). */
static int sb_load(lua_State *L) {
    size_t len;
    const char *s = luaL_checklstring(L, 1, &len);
    const char *name = luaL_optstring(L, 2, "=(load)");
    int env = !lua_isnone(L, 4);
    if (len && s[0] == LUA_SIGNATURE[0]) {
        LuaBox *b = luabox_of(L);
        luaL_pushfail(L);
        lua_pushfstring(L, "binary chunks are not loaded by a %s", b ? b->kind : "script");
        return 2;
    }
    if (luaL_loadbufferx(L, s, len, name, "t") != LUA_OK) {
        luaL_pushfail(L);
        lua_insert(L, -2);
        return 2;
    }
    if (env) {
        lua_pushvalue(L, 4);
        if (!lua_setupvalue(L, -2, 1)) lua_pop(L, 1);
    }
    return 1;
}

/* print(...): to log.txt, "<kind>: <name>: " first. */
static int sb_print(lua_State *L) {
    char line[600];
    size_t n = 0;
    int i, top = lua_gettop(L);
    line[0] = 0;
    for (i = 1; i <= top && n < sizeof(line) - 1; i++) {
        const char *s = luaL_tolstring(L, i, 0);
        n += (size_t)snprintf(line + n, sizeof(line) - n, "%s%s", i > 1 ? "\t" : "", s);
        lua_pop(L, 1);
    }
    luabox_say(luabox_of(L), "%s", line);
    return 0;
}

/* require(name): name.lua of the box's folder (dots are folders), run once, its value kept. */
static int sb_require(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    char rel[256], chunk[300];
    uint8_t *data = 0;
    size_t size = 0, i;
    int rc;
    lua_getfield(L, LUA_REGISTRYINDEX, "luabox.loaded");
    if (lua_getfield(L, -1, name) != LUA_TNIL) return 1;
    lua_pop(L, 1);
    snprintf(rel, sizeof(rel), "%s.lua", name);
    for (i = 0; rel[i] && i + 4 < strlen(rel); i++) {
        if (rel[i] == '.') rel[i] = '/';
    }
    if (!luabox_read(luabox_of(L), rel, &data, &size)) return luaL_error(L, "module '%s' not found (%s)", name, rel);
    snprintf(chunk, sizeof(chunk), "@%s", rel);
    rc = luaL_loadbufferx(L, (const char *)data, size, chunk, "t");
    free(data);
    if (rc != LUA_OK) return lua_error(L);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, name);
    return 1;
}

/* collectgarbage: the counting and collecting options only (the others would change the box's limits). */
static int sb_collect(lua_State *L) {
    const char *opt = luaL_optstring(L, 1, "collect");
    if (strcmp(opt, "count") == 0) {
        lua_pushnumber(L, (lua_Number)lua_gc(L, LUA_GCCOUNT, 0) + (lua_Number)lua_gc(L, LUA_GCCOUNTB, 0) / 1024.0);
        return 1;
    }
    if (strcmp(opt, "step") == 0) {
        lua_pushboolean(L, lua_gc(L, LUA_GCSTEP, (int)luaL_optinteger(L, 2, 0)));
        return 1;
    }
    lua_gc(L, LUA_GCCOLLECT);
    lua_pushinteger(L, 0);
    return 1;
}

static void sandbox_open(lua_State *L) {
    static const char *const drop[] = {"dofile", "loadfile", "load", "print", "collectgarbage", "require"};
    size_t i;
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L, 5);
    for (i = 0; i < sizeof(drop) / sizeof(drop[0]); i++) {
        lua_pushnil(L);
        lua_setglobal(L, drop[i]);
    }
    /* string.dump writes binary chunks: nothing loads them here. */
    lua_getglobal(L, "string");
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    lua_pushcfunction(L, sb_load);
    lua_setglobal(L, "load");
    lua_pushcfunction(L, sb_print);
    lua_setglobal(L, "print");
    lua_pushcfunction(L, sb_collect);
    lua_setglobal(L, "collectgarbage");
    lua_pushcfunction(L, sb_require);
    lua_setglobal(L, "require");
    lua_newtable(L);
    lua_setfield(L, LUA_REGISTRYINDEX, "luabox.loaded");
}

int luabox_open(LuaBox *b, size_t mem_limit) {
    b->mem_used = b->mem_peak = 0;
    b->mem_limit = mem_limit;
    b->call_start = b->call_limit = 0;
    b->call_depth = b->timed_out = 0;
    b->L = lua_newstate(box_alloc, b);
    if (!b->L) return 0;
    lua_sethook(b->L, box_hook, LUA_MASKCOUNT, 1000);
    sandbox_open(b->L);
    return 1;
}

void luabox_close(LuaBox *b) {
    if (b->L) lua_close(b->L);
    b->L = 0;
    if (b->store) {
        themestore_free(b->store);
        free(b->store);
    }
    b->store = 0;
    b->store_read = b->store_said = 0;
}

/* ---- sys ---- */

/* sys.save, sys.load: the box's own store (themestore.h), one file of the port's own folder,
   <port folder>/<store_dir>/<the box's name>.txt (plat_port_dir: run/ beside rfpc.exe or the copy's, ux0:data/rfvita
   on the Vita), never in the game's folder nor in the box's; its name is the box's, never one the script gives: no
   script reaches another's. Read once, at the first sys.save or sys.load (a file above 2 x 64 KiB is not read); each
   sys.save writes it whole beside, then in its place (write_file). While memory_only() (the themes' tests) nothing is
   written: the store stays in memory. */
static void store_path(const LuaBox *b, char *out, size_t cap, int dir_only) {
    char name[LUABOX_NAME];
    size_t i;
    str_copy(name, sizeof(name), b->name);
    for (i = 0; name[i]; i++) {
        char c = name[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
              c == '.') ||
            (c == '.' && i == 0))
            name[i] = '_';
    }
    if (dir_only) snprintf(out, cap, "%s/%s", plat_port_dir(), b->store_dir);
    else snprintf(out, cap, "%s/%s/%s.txt", plat_port_dir(), b->store_dir, name[0] ? name : "_");
}

static ThemeStore *box_store(LuaBox *b) {
    if (!b->store) b->store = (ThemeStore *)calloc(1, sizeof(*b->store));
    if (!b->store) return 0;
    if (!b->store_read) {
        char path[PATH_CAP];
        PlatStat st;
        uint8_t *data = 0;
        size_t size = 0;
        b->store_read = 1;
        store_path(b, path, sizeof(path), 0);
        if (plat_stat(path, &st) == 0) {
            if (st.size > 2u * THEMESTORE_BYTES) {
                luabox_say(b, "%s is above %u KiB: not read (sys.load gives nothing)", path,
                           2u * THEMESTORE_BYTES / 1024u);
            } else if (read_file(path, &data, &size)) {
                if (!themestore_parse(b->store, data, size))
                    luabox_say(b, "%s is damaged: %d keys read before the fault", path, b->store->n);
                free(data);
            }
        }
    }
    return b->store;
}

/* sys.save(key, text): text kept under key for the next runs (nil or "" takes the key out); true, or false and why. */
int luabox_l_save(lua_State *L) {
    LuaBox *b = luabox_of(L);
    size_t len = 0;
    const char *key = luaL_checkstring(L, 1), *why = 0;
    const char *text = lua_isnoneornil(L, 2) ? "" : luaL_checklstring(L, 2, &len);
    ThemeStore *s = box_store(b);
    char path[PATH_CAP];
    if (!s) why = "no memory";
    else if (!themestore_key_ok(key)) why = "a key is 1 to 32 of A-Z a-z 0-9 _ -";
    else if (!themestore_utf8_ok(text, len)) why = "the text is not UTF-8";
    else if (!themestore_set(s, key, text, len)) why = "over the 64 KiB or 256 keys of its store";
    if (why) {
        luabox_say(b, "sys.save(\"%.32s\") refused: %s", key, why);
        lua_pushboolean(L, 0);
        lua_pushstring(L, why);
        return 2;
    }
    if (b->memory_only && b->memory_only()) {
        if (!b->store_said) luabox_say(b, "sys.save during a test: kept in memory, nothing written");
        b->store_said = 1;
    } else {
        size_t n = 0;
        uint8_t *bytes = themestore_write(s, &n);
        int ok;
        store_path(b, path, sizeof(path), 1);
        make_dirs(path);
        store_path(b, path, sizeof(path), 0);
        if (b->write_counts) ok = bytes && write_file(path, bytes, n);
        else LUABOX_HOST(ok = bytes && write_file(path, bytes, n));
        free(bytes);
        if (!ok) {
            luabox_say(b, "sys.save: %s could not be written", path);
            lua_pushboolean(L, 0);
            lua_pushstring(L, "the file could not be written");
            return 2;
        }
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* sys.load(key): the text kept under key, nil without. */
int luabox_l_load(lua_State *L) {
    const char *key = luaL_checkstring(L, 1), *text;
    size_t len = 0;
    ThemeStore *s;
    LUABOX_HOST(s = box_store(luabox_of(L)));
    text = s ? themestore_get(s, key, &len) : 0;
    if (text) lua_pushlstring(L, text, len);
    else lua_pushnil(L);
    return 1;
}

/* sys.read(file): a text file of the box (nil when it is not there). */
int luabox_l_read(lua_State *L) {
    uint8_t *data = 0;
    size_t size = 0;
    if (!luabox_read(luabox_of(L), luaL_checkstring(L, 1), &data, &size)) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, (const char *)data, size);
    free(data);
    return 1;
}

int luabox_l_log(lua_State *L) {
    luabox_say(luabox_of(L), "%s", luaL_checkstring(L, 1));
    return 0;
}

int luabox_l_memory(lua_State *L) {
    const LuaBox *b = luabox_of(L);
    lua_pushinteger(L, (lua_Integer)b->mem_used);
    lua_pushinteger(L, (lua_Integer)b->mem_limit);
    return 2;
}

int luabox_l_time(lua_State *L) {
    lua_pushnumber(L, (lua_Number)thread_now_us() * 1e-6);
    return 1;
}

/* sys.date(): the local date and time {year, month, day, wday (1 Sunday), hour, min, sec}. */
int luabox_l_date(lua_State *L) {
    time_t now = time(0);
    struct tm *t = localtime(&now);
    lua_createtable(L, 0, 7);
    if (!t) return 1;
    lua_pushinteger(L, t->tm_year + 1900);
    lua_setfield(L, -2, "year");
    lua_pushinteger(L, t->tm_mon + 1);
    lua_setfield(L, -2, "month");
    lua_pushinteger(L, t->tm_mday);
    lua_setfield(L, -2, "day");
    lua_pushinteger(L, t->tm_wday + 1);
    lua_setfield(L, -2, "wday");
    lua_pushinteger(L, t->tm_hour);
    lua_setfield(L, -2, "hour");
    lua_pushinteger(L, t->tm_min);
    lua_setfield(L, -2, "min");
    lua_pushinteger(L, t->tm_sec);
    lua_setfield(L, -2, "sec");
    return 1;
}
