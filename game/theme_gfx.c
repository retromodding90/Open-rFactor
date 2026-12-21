/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* gfx, the drawing a Lua script calls (docs/MODDING_THEMES.md, "gfx: drawing"; docs/MODDING_WIDGETS.md): rectangles,
   gradients, polygons, lines, pictures of the script's folder, texts in its fonts or the game's, through glview.h. A
   menu theme draws in the screen's pixels; a HUD widget in its own units, which theme_gfx_frame scales and moves onto
   its box on the screen and cuts to it (a theme's frame is the identity: its pixels are drawn as they always were).
   The pictures, gradients and fonts are kept in small caches shared by every script, keyed by their file. */
#include "theme_int.h"
#include "theme_widget.h"

#include "common.h"
#include "drone.h"
#include "glview.h"
#include "hud.h"
#include "image.h"
#include "lang.h"
#include "loadbar.h"
#include "net.h"
#include "plat.h"
#include "race.h"
#include "themefont.h"
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The smallest text a script draws (docs/MODDING_THEMES.md, "Screen classes"): below it, lists scroll. */
#define TEXT_MIN_PX 11.0f

/* Where the script draws: (x, y) of its units lands at (ox + k x, oy + k y) of the screen; cut to the box when clip. */
static struct {
    float ox, oy, k;
    int clip;
    float cx, cy, cw, ch;
} g_at = {0.0f, 0.0f, 1.0f, 0, 0, 0, 0, 0};

#define AT_X(v) (g_at.ox + g_at.k * (v))
#define AT_Y(v) (g_at.oy + g_at.k * (v))
#define AT_K(v) (g_at.k * (v))

void theme_gfx_frame(float ox, float oy, float k, const float *clip) {
    g_at.ox = ox;
    g_at.oy = oy;
    g_at.k = k > 0 ? k : 1.0f;
    g_at.clip = clip != 0;
    if (clip) {
        g_at.cx = clip[0];
        g_at.cy = clip[1];
        g_at.cw = clip[2];
        g_at.ch = clip[3];
        glview_clip(g_at.cx, g_at.cy, g_at.cw, g_at.ch);
    } else {
        glview_unclip();
    }
}

void theme_gfx_frame_end(void) {
    if (g_at.clip) glview_unclip();
    g_at.ox = g_at.oy = 0.0f;
    g_at.k = 1.0f;
    g_at.clip = 0;
}

/* ---- colours ---- */

unsigned theme_gfx_color(lua_State *L, int idx, unsigned def) {
    if (lua_isnoneornil(L, idx)) return def;
    if (lua_type(L, idx) == LUA_TSTRING) {
        const char *s = lua_tostring(L, idx);
        unsigned v = 0, n = 0;
        if (*s == '#') s++;
        for (; *s && n < 8; s++, n++) {
            int d = *s >= '0' && *s <= '9'   ? *s - '0'
                    : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10
                    : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10
                                             : -1;
            if (d < 0) luaL_argerror(L, idx, "a colour is \"#RRGGBB\" or \"#RRGGBBAA\"");
            v = (v << 4) | (unsigned)d;
        }
        if (n == 6) return RGBA8(v >> 16, v >> 8, v, 255);
        if (n == 8) return RGBA8(v >> 24, v >> 16, v >> 8, v);
        luaL_argerror(L, idx, "a colour is \"#RRGGBB\" or \"#RRGGBBAA\"");
    }
    return (unsigned)luaL_checkinteger(L, idx);
}

static int l_rgba(lua_State *L) {
    int r = (int)luaL_checknumber(L, 1), g = (int)luaL_checknumber(L, 2), b = (int)luaL_checknumber(L, 3);
    int a = (int)luaL_optnumber(L, 4, 255);
    lua_pushinteger(L, (lua_Integer)RGBA8(r, g, b, a));
    return 1;
}

/* gfx.alpha(colour, a): the colour with its alpha times a (0..1). */
static int l_alpha(lua_State *L) {
    unsigned c = theme_gfx_color(L, 1, 0xFFFFFFFFu);
    float a = (float)luaL_checknumber(L, 2);
    unsigned al = (unsigned)((float)(c >> 24) * (a < 0 ? 0 : a > 1 ? 1 : a) + 0.5f);
    lua_pushinteger(L, (lua_Integer)((c & 0x00FFFFFFu) | (al << 24)));
    return 1;
}

/* ---- pictures of the script's folder (PNG, TGA, BMP, JPEG, DDS), kept while they are used ---- */

#define IMAGES 64
static struct {
    char key[PATH_CAP];
    unsigned tex;
    int w, h, ok;
    unsigned stamp;
} g_img[IMAGES];
static unsigned g_img_stamp;

static int image_slot(const LuaBox *b, const char *rel) {
    char key[PATH_CAP];
    int i, slot = 0;
    luabox_key(b, rel, key, sizeof(key));
    for (i = 0; i < IMAGES; i++) {
        if (g_img[i].key[0] && strcmp(g_img[i].key, key) == 0) {
            g_img[i].stamp = ++g_img_stamp;
            return i;
        }
        if (g_img[i].stamp < g_img[slot].stamp) slot = i;
    }
    if (g_img[slot].tex) glview_free_tex(g_img[slot].tex);
    memset(&g_img[slot], 0, sizeof(g_img[slot]));
    str_copy(g_img[slot].key, sizeof(g_img[slot].key), key);
    g_img[slot].stamp = ++g_img_stamp;
    {
        uint8_t *data = 0;
        size_t size = 0;
        Image im;
        memset(&im, 0, sizeof(im));
        if (luabox_read(b, rel, &data, &size) && image_decode_plain(rel, data, size, &im)) {
            int was = glview_mem_category(GLM_UI);
            g_img[slot].tex = glview_upload_rgba(im.rgba, im.width, im.height, 0).tex;
            glview_mem_category(was);
            g_img[slot].w = im.width;
            g_img[slot].h = im.height;
            g_img[slot].ok = g_img[slot].tex != 0;
            image_free(&im);
        } else if (data) {
            luabox_say(b, "the picture %s cannot be read", rel);
        }
        free(data);
    }
    return slot;
}

int theme_gfx_box_image(const LuaBox *b, const char *rel, float x, float y, float w, float h, unsigned color) {
    int i = image_slot(b, rel);
    if (!g_img[i].ok) return 0;
    glview_draw_sub(g_img[i].tex, x, y, w, h, 0, 0, 1, 1, color);
    return 1;
}

/* Gradients: a 2 x 2 texture per pair of colours, its texels' middles stretched over the rectangle (bilinear). */
#define GRADIENTS 48
static struct {
    unsigned a, b, tex, stamp;
    int vertical;
} g_grad[GRADIENTS];
static unsigned g_grad_stamp;

static unsigned gradient_tex(unsigned a, unsigned b, int vertical) {
    int i, slot = 0;
    uint8_t px[16];
    for (i = 0; i < GRADIENTS; i++) {
        if (g_grad[i].tex && g_grad[i].a == a && g_grad[i].b == b && g_grad[i].vertical == vertical) {
            g_grad[i].stamp = ++g_grad_stamp;
            return g_grad[i].tex;
        }
        if (g_grad[i].stamp < g_grad[slot].stamp) slot = i;
    }
    if (g_grad[slot].tex) glview_free_tex(g_grad[slot].tex);
    for (i = 0; i < 4; i++) {
        unsigned c = vertical ? (i < 2 ? a : b) : ((i & 1) ? b : a);
        memcpy(px + i * 4, &c, 4);
    }
    {
        int was = glview_mem_category(GLM_UI);
        g_grad[slot].tex = glview_upload_rgba(px, 2, 2, 0).tex;
        glview_mem_category(was);
    }
    g_grad[slot].a = a;
    g_grad[slot].b = b;
    g_grad[slot].vertical = vertical;
    g_grad[slot].stamp = ++g_grad_stamp;
    return g_grad[slot].tex;
}

/* ---- fonts ---- */

#define FONTS 32
static struct {
    char key[PATH_CAP];
    ThemeFont *f;
} g_fonts[FONTS];

static ThemeFont *font_of(lua_State *L, const char *name) {
    const LuaBox *b = luabox_of(L);
    char key[PATH_CAP];
    uint8_t *data = 0;
    size_t size = 0;
    int i, free_slot = -1;
    luabox_key(b, name, key, sizeof(key));
    for (i = 0; i < FONTS; i++) {
        if (g_fonts[i].f && strcmp(g_fonts[i].key, key) == 0) return g_fonts[i].f;
        if (!g_fonts[i].f && free_slot < 0) free_slot = i;
    }
    if (free_slot < 0) luaL_error(L, "more than %d fonts", FONTS);
    if (!luabox_read(b, name, &data, &size)) luaL_error(L, "the font \"%s\" is no file of the %s", name, b->kind);
    g_fonts[free_slot].f = themefont_load_data(data, size);
    if (!g_fonts[free_slot].f)
        luaL_error(L, "the font \"%s\" cannot be read (a TrueType file of the %s)", name, b->kind);
    str_copy(g_fonts[free_slot].key, sizeof(g_fonts[free_slot].key), key);
    return g_fonts[free_slot].f;
}

/* A text in a font: "game:<OptionsFont>" a menu font of the game, "hud:text" or "hud:icons" the HUD's (their bytes in
   the code page 850; hud:icons' bytes are the icons' codes as they are), else a font file of the script's folder. Its
   width; *h its line's height; drawn when draw. */
static float text_run(lua_State *L, const char *font, float size, float x, float y, unsigned color, const char *utf8,
                      int draw, float *h, int *lines) {
    if (strncmp(font, "game:", 5) == 0) {
        char cp[1024];
        float cell = 0.0f, w, scale;
        utf8_to_cp850(utf8, cp, sizeof(cp));
        ui_font_px(font + 5, 0, 0, 1.0f, 0, "Ag", 0, &cell);
        scale = cell > 0.0f ? size / cell : 1.0f;
        w = ui_font_px(font + 5, x, y, scale, color, cp, draw, h);
        if (lines) *lines = 1;
        return w;
    } else if (strcmp(font, "hud:text") == 0 || strcmp(font, "hud:icons") == 0) {
        char cp[1024];
        int icons = font[4] == 'i';
        if (!icons) utf8_to_cp850(utf8, cp, sizeof(cp));
        if (h) *h = size;
        if (lines) *lines = 1;
        return hud_font_text(icons, x, y, size, color, icons ? utf8 : cp, draw);
    } else {
        ThemeFont *f = font_of(L, font);
        float asc, lh, w;
        int n = 1;
        themefont_metrics(f, size, &asc, &lh);
        w = themefont_width(f, size, utf8, &n);
        if (h) *h = lh * (float)n;
        if (lines) *lines = n;
        if (draw) themefont_draw(f, size, x, y, color, utf8);
        return w;
    }
}

/* ---- gfx ---- */

static int l_rect(lua_State *L) {
    float x = (float)luaL_checknumber(L, 1), y = (float)luaL_checknumber(L, 2), w = (float)luaL_checknumber(L, 3),
          h = (float)luaL_checknumber(L, 4);
    if (w > 0 && h > 0) glview_rect(AT_X(x), AT_Y(y), AT_K(w), AT_K(h), theme_gfx_color(L, 5, 0xFFFFFFFFu));
    return 0;
}

static int l_gradient(lua_State *L) {
    float x = (float)luaL_checknumber(L, 1), y = (float)luaL_checknumber(L, 2), w = (float)luaL_checknumber(L, 3),
          h = (float)luaL_checknumber(L, 4);
    unsigned a = theme_gfx_color(L, 5, 0xFFFFFFFFu), b = theme_gfx_color(L, 6, 0xFFFFFFFFu);
    int vertical = lua_isnoneornil(L, 7) ? 1 : lua_toboolean(L, 7);
    unsigned tex;
    if (w <= 0 || h <= 0) return 0;
    tex = gradient_tex(a, b, vertical);
    if (tex) glview_draw_sub(tex, AT_X(x), AT_Y(y), AT_K(w), AT_K(h), 0.25f, 0.25f, 0.75f, 0.75f, 0xFFFFFFFFu);
    return 0;
}

/* gfx.poly({x1, y1, x2, y2, ...}, colour): a convex polygon (a fan of quads). */
static int l_poly(lua_State *L) {
    float pts[64];
    int n, i, k;
    unsigned c = theme_gfx_color(L, 2, 0xFFFFFFFFu);
    luaL_checktype(L, 1, LUA_TTABLE);
    n = (int)lua_rawlen(L, 1);
    if (n > 64) n = 64;
    for (i = 0; i < n; i++) {
        lua_rawgeti(L, 1, i + 1);
        pts[i] = (float)lua_tonumber(L, -1);
        pts[i] = i & 1 ? AT_Y(pts[i]) : AT_X(pts[i]);
        lua_pop(L, 1);
    }
    n /= 2;
    for (k = 1; k + 1 < n; k += 2) {
        float q[8];
        int c3 = k + 2 < n ? k + 2 : k + 1;
        q[0] = pts[0], q[1] = pts[1];
        q[2] = pts[k * 2], q[3] = pts[k * 2 + 1];
        q[4] = pts[(k + 1) * 2], q[5] = pts[(k + 1) * 2 + 1];
        q[6] = pts[c3 * 2], q[7] = pts[c3 * 2 + 1];
        glview_draw_quad_flat(q, c);
    }
    return 0;
}

static int l_line(lua_State *L) {
    float x0 = AT_X((float)luaL_checknumber(L, 1)), y0 = AT_Y((float)luaL_checknumber(L, 2)),
          x1 = AT_X((float)luaL_checknumber(L, 3)), y1 = AT_Y((float)luaL_checknumber(L, 4)),
          w = AT_K((float)luaL_optnumber(L, 5, 1.0));
    unsigned c = theme_gfx_color(L, 6, 0xFFFFFFFFu);
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy), q[8], nx, ny;
    if (len <= 0.0f) return 0;
    nx = -dy / len * w * 0.5f;
    ny = dx / len * w * 0.5f;
    q[0] = x0 + nx, q[1] = y0 + ny, q[2] = x1 + nx, q[3] = y1 + ny;
    q[4] = x1 - nx, q[5] = y1 - ny, q[6] = x0 - nx, q[7] = y0 - ny;
    glview_draw_quad_flat(q, c);
    return 0;
}

/* gfx.image(file, x, y, w, h [, colour [, u0, v0, u1, v1]]): a picture of the script's folder; w, h nil its own
   size. */
static int l_image(lua_State *L) {
    const char *rel = luaL_checkstring(L, 1);
    float x = (float)luaL_checknumber(L, 2), y = (float)luaL_checknumber(L, 3);
    int i;
    LUABOX_HOST(i = image_slot(luabox_of(L), rel));
    if (g_img[i].ok) {
        float w = (float)luaL_optnumber(L, 4, g_img[i].w), h = (float)luaL_optnumber(L, 5, g_img[i].h);
        unsigned c = theme_gfx_color(L, 6, 0xFFFFFFFFu);
        float u0 = (float)luaL_optnumber(L, 7, 0), v0 = (float)luaL_optnumber(L, 8, 0),
              u1 = (float)luaL_optnumber(L, 9, 1), v1 = (float)luaL_optnumber(L, 10, 1);
        if (w > 0 && h > 0) glview_draw_sub(g_img[i].tex, AT_X(x), AT_Y(y), AT_K(w), AT_K(h), u0, v0, u1, v1, c);
    }
    lua_pushboolean(L, g_img[i].ok);
    return 1;
}

static int l_image_size(lua_State *L) {
    int i;
    LUABOX_HOST(i = image_slot(luabox_of(L), luaL_checkstring(L, 1)));
    if (!g_img[i].ok) return 0;
    lua_pushinteger(L, g_img[i].w);
    lua_pushinteger(L, g_img[i].h);
    return 2;
}

/* gfx.game_image(name, x, y, w, h [, colour]): a picture of the game's menus (a MAS image of UIData by its name), or a
   file of the game's folders a widget of the page shows (its path as ui.page() gives it in images). */
static int l_game_image(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    float x = (float)luaL_checknumber(L, 2), y = (float)luaL_checknumber(L, 3), w = (float)luaL_checknumber(L, 4),
          h = (float)luaL_checknumber(L, 5);
    unsigned c = theme_gfx_color(L, 6, 0xFFFFFFFFu);
    int ok;
    if (strchr(name, '/') || strchr(name, '\\')) LUABOX_HOST(ok = ui_picture_px(name, x, y, w, h, c, 0, 0));
    else LUABOX_HOST(ok = ui_surface_px(name, x, y, w, h, c));
    lua_pushboolean(L, ok);
    return 1;
}

/* gfx.clip(x, y, w, h): what is drawn outside is cut (a widget's: inside its box still). */
static int l_clip(lua_State *L) {
    float x = AT_X((float)luaL_checknumber(L, 1)), y = AT_Y((float)luaL_checknumber(L, 2)),
          w = AT_K((float)luaL_checknumber(L, 3)), h = AT_K((float)luaL_checknumber(L, 4));
    if (g_at.clip) {
        float x1 = fminf(x + w, g_at.cx + g_at.cw), y1 = fminf(y + h, g_at.cy + g_at.ch);
        x = fmaxf(x, g_at.cx);
        y = fmaxf(y, g_at.cy);
        w = fmaxf(0.0f, x1 - x);
        h = fmaxf(0.0f, y1 - y);
    }
    glview_clip(x, y, w, h);
    return 0;
}

static int l_unclip(lua_State *L) {
    (void)L;
    if (g_at.clip) glview_clip(g_at.cx, g_at.cy, g_at.cw, g_at.ch);
    else glview_unclip();
    return 0;
}

/* A text's size in the screen's pixels: the script's size scaled, never under TEXT_MIN_PX. */
static float text_size(lua_State *L, int idx) {
    float s = AT_K((float)luaL_checknumber(L, idx));
    return s < TEXT_MIN_PX ? TEXT_MIN_PX : s;
}

/* gfx.text(font, size, x, y, text [, colour [, align [, w]]]): align "left" (x the left), "center" or "right" (in the
   box x .. x + w when w is given, else about x or ending at x). Its width. */
static int l_text(lua_State *L) {
    const char *font = luaL_checkstring(L, 1);
    float size = text_size(L, 2), x = AT_X((float)luaL_checknumber(L, 3)), y = AT_Y((float)luaL_checknumber(L, 4));
    const char *text = luaL_checkstring(L, 5);
    unsigned c = theme_gfx_color(L, 6, 0xFFFFFFFFu);
    const char *align = luaL_optstring(L, 7, "left");
    float w = 0.0f, h;
    if (align[0] == 'c' || align[0] == 'r') {
        float box = AT_K((float)luaL_optnumber(L, 8, 0));
        w = text_run(L, font, size, 0, 0, c, text, 0, &h, 0);
        if (align[0] == 'c') x = box > 0 ? x + (box - w) * 0.5f : x - w * 0.5f;
        else x = box > 0 ? x + box - w : x - w;
    }
    w = text_run(L, font, size, floorf(x + 0.5f), floorf(y + 0.5f), c, text, 1, &h, 0);
    lua_pushnumber(L, w / g_at.k);
    return 1;
}

/* gfx.measure(font, size, text): width, height (its lines'), lines. */
static int l_measure(lua_State *L) {
    float h = 0.0f, w;
    int lines = 1;
    w = text_run(L, luaL_checkstring(L, 1), text_size(L, 2), 0, 0, 0, luaL_checkstring(L, 3), 0, &h, &lines);
    lua_pushnumber(L, w / g_at.k);
    lua_pushnumber(L, h / g_at.k);
    lua_pushinteger(L, lines);
    return 3;
}

/* gfx.fit(font, size, text, w): the text cut with "…" to fit w (whole when it fits). */
static int l_fit(lua_State *L) {
    const char *font = luaL_checkstring(L, 1);
    float size = text_size(L, 2), w = AT_K((float)luaL_checknumber(L, 4)), h;
    const char *text = luaL_checkstring(L, 3);
    char buf[1024];
    size_t n;
    if (text_run(L, font, size, 0, 0, 0, text, 0, &h, 0) <= w) {
        lua_pushvalue(L, 3);
        return 1;
    }
    str_copy(buf, sizeof(buf) - 4, text);
    n = strlen(buf);
    while (n > 0) {
        do {
            n--;
        } while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80);
        memcpy(buf + n, "\xE2\x80\xA6", 4);
        if (text_run(L, font, size, 0, 0, 0, buf, 0, &h, 0) <= w) break;
    }
    lua_pushstring(L, buf);
    return 1;
}

/* gfx.has(font, text): every character of the text has a glyph in the font (a script checks its languages). */
static int l_has(lua_State *L) {
    const char *font = luaL_checkstring(L, 1), *p = luaL_checkstring(L, 2);
    unsigned cp;
    int ok = 1;
    if (strncmp(font, "game:", 5) == 0 || strncmp(font, "hud:", 4) == 0) {
        while (ok && (cp = utf8_next(&p)) != 0) ok = cp < 128 || cp850_from_unicode(cp) != 0;
    } else {
        ThemeFont *f = font_of(L, font);
        while (ok && (cp = utf8_next(&p)) != 0) ok = cp == ' ' || cp == '\n' || themefont_has(f, cp);
    }
    lua_pushboolean(L, ok);
    return 1;
}

/* gfx.view(x, y, w, h): the session's 3D view the monitor shows (its camera), in that rectangle (a theme's); none
   while a client waits for its own car's garage (net_own_garage_pending, as the game's monitor). */
static int l_view(lua_State *L) {
    float x = (float)luaL_checknumber(L, 1), y = (float)luaL_checknumber(L, 2), w = (float)luaL_checknumber(L, 3),
          h = (float)luaL_checknumber(L, 4);
    if (!race_active() || net_own_garage_pending() || w < 8 || h < 8) {
        lua_pushboolean(L, 0);
        return 1;
    }
    LUABOX_HOST(race_draw(x, y, w, h, 1));
    {
        float bar = race_monitor_letterbox() * 0.1f * h;
        if (bar > 0) {
            glview_rect(x, y, w, bar, RGBA8(0, 0, 0, 255));
            glview_rect(x, y + h - bar, w, bar, RGBA8(0, 0, 0, 255));
        }
    }
    drone_draw();
    lua_pushboolean(L, 1);
    return 1;
}

/* gfx.loading_picture(x, y, w, h [, "cover" | "contain"]): the track's loading picture while a load shows (a
   theme's). */
static int l_loading_picture(lua_State *L) {
    float x = (float)luaL_checknumber(L, 1), y = (float)luaL_checknumber(L, 2), w = (float)luaL_checknumber(L, 3),
          h = (float)luaL_checknumber(L, 4);
    const char *fit = luaL_optstring(L, 5, "cover");
    unsigned tex;
    int iw, ih;
    if (!loadbar_picture(&tex, &iw, &ih) || iw <= 0 || ih <= 0 || w <= 0 || h <= 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    {
        float sx = w / (float)iw, sy = h / (float)ih;
        float s = fit[0] == 'c' && fit[1] == 'o' && fit[2] == 'n' ? (sx < sy ? sx : sy) : (sx > sy ? sx : sy);
        float dw = (float)iw * s, dh = (float)ih * s;
        glview_clip(x, y, w, h);
        glview_draw_sub(tex, x + (w - dw) * 0.5f, y + (h - dh) * 0.5f, dw, dh, 0, 0, 1, 1, 0xFFFFFFFFu);
        glview_unclip();
    }
    lua_pushboolean(L, 1);
    return 1;
}

/* ---- the table ---- */

void theme_gfx_open(lua_State *L, int widget) {
    /* (a theme's only: the monitor's 3D view, the loading picture, the menus' pictures) */
    static const luaL_Reg all[] = {
        {"rect", l_rect},         {"gradient", l_gradient}, {"poly", l_poly},     {"line", l_line},
        {"image", l_image},       {"image_size", l_image_size}, {"clip", l_clip}, {"unclip", l_unclip},
        {"text", l_text},         {"measure", l_measure},   {"fit", l_fit},       {"has", l_has},
        {"rgba", l_rgba},         {"alpha", l_alpha},       {0, 0}};
    static const luaL_Reg theme_only[] = {
        {"game_image", l_game_image}, {"view", l_view}, {"loading_picture", l_loading_picture}, {0, 0}};
    luaL_newlib(L, all);
    if (!widget) luaL_setfuncs(L, theme_only, 0);
    lua_setglobal(L, "gfx");
}

/* The cache entries of a folder's files let go: those of a HUD widget's box closed (hudwidgets_lua.c); dir 0 every
   one (a theme's close). */
void theme_gfx_forget(const char *dir) {
    size_t n = dir ? strlen(dir) : 0;
    int i;
    for (i = 0; i < IMAGES; i++) {
        if (dir && (strncmp(g_img[i].key, dir, n) != 0 || g_img[i].key[n] != '/')) continue;
        if (g_img[i].tex) glview_free_tex(g_img[i].tex);
        memset(&g_img[i], 0, sizeof(g_img[i]));
    }
    for (i = 0; i < FONTS; i++) {
        if (dir && (strncmp(g_fonts[i].key, dir, n) != 0 || g_fonts[i].key[n] != '/')) continue;
        themefont_free(g_fonts[i].f);
        memset(&g_fonts[i], 0, sizeof(g_fonts[i]));
    }
}

void theme_gfx_close(void) {
    int i;
    theme_gfx_forget(0);
    for (i = 0; i < GRADIENTS; i++) {
        if (g_grad[i].tex) glview_free_tex(g_grad[i].tex);
    }
    memset(g_grad, 0, sizeof(g_grad));
}
