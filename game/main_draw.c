/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The menus' drawing: the gizmos and their captions, the monitor's camera buttons, the navigation bar and its tabs,
   the hit tests of the pointer, the help, the messages and the loading screens. */

#include "apps.h"
#include "common.h"
#include "display.h"
#include "drone.h"
#include "glview.h"
#include "lang.h"
#include "loadbar.h"
#include "main_internal.h"
#include "menu.h"
#include "modfs.h"
#include "movie.h"
#include "nav.h"
#include "net.h"
#include "plat.h"
#include "race.h"
#include "settings.h"
#include "spin.h"
#include "textinput.h"
#include "ui.h"

#include <math.h>
#include <strings.h>

/* The game's test of a widget's rectangle (and the navbar's tabs): bounds included, the right and bottom edges too
   (spec_interface_restante 7). */
static int inside_widget(int x, int y, int bx, int by, int bw, int bh) {
    return bw > 0 && bh > 0 && x >= bx && y >= by && x <= bx + bw && y <= by + bh;
}

void gizmo_box(const Gizmo *gizmo, int *w, int *h) {
    const Attribute *attr = menu_gizmo_attribute(g_menu, gizmo);
    *w = gizmo->w;
    *h = gizmo->h;
    if (*w <= 0 && attr) {
        *w = attr->w ? attr->w : (attr->frame_count ? attr->frames[0].w : 0);
    }
    if (*h <= 0 && attr) {
        *h = attr->h ? attr->h : (attr->frame_count ? attr->frames[0].h : 0);
    }
}

/* A text or button gizmo shows its Caption1, unless it names a picture or a scene (the picture gizmos' file). No
   button image of UIbttn.mas carries its text (b_accept, b_race, b_exit, b_export, b_sort_ping are blank): the
   captions are always drawn. */
static int wants_caption(const Gizmo *gizmo) {
    size_t len;
    if (!gizmo->caption[0]) {
        return 0;
    }
    len = strlen(gizmo->caption);
    if (len > 4) {
        const char *ext = gizmo->caption + len - 4;
        if (strcasecmp(ext, ".tga") == 0 || strcasecmp(ext, ".bmp") == 0 || strcasecmp(ext, ".bik") == 0 || strcasecmp(ext, ".scn") == 0) {
            return 0;
        }
    }
    return strstr(gizmo->kind, "TEXT") || strstr(gizmo->kind, "BUTTON");
}

int skip_gizmo(const Gizmo *gizmo) {
    if (str_eq(gizmo->kind, "GENERIC_TOOLTIPGIZMO")
        || strcasecmp(gizmo->kind, "APP_Picture_DemoMode") == 0) {
        return 1;
    }
    /* The showrooms hide while the player file's Display Driver Stats is 1 (hidden and inactive, neither drawn nor
       found by a press; spec_interface_restante 2.3). */
    if (spinner_gizmo(gizmo->kind) && settings_value("Display Driver Stats", 0.0f) != 0.0f) return 1;
    return nav_widget_state(gizmo) == WIDGET_HIDDEN;
}

/* A text box (TEXTINPUT_*) that no page handler draws itself: its text lives in textinput.c. */
int text_box(const Gizmo *gizmo) {
    /* Save As's name box of the replay studio is one too. */
    return (strncmp(gizmo->kind, "TEXTINPUT_", 10) == 0 || str_eq(gizmo->kind, "APP_RF_SAVEAS_TEXT")) && !apps_owns(gizmo->kind);
}

/* The OSC's Actions or the navbar branch: the gizmo does something when pressed. */
static int has_actions(const Gizmo *g) {
    return g->action_count > 0 || g->branch;
}

static int caption_align(const Gizmo *gizmo) {
    if (gizmo->align == 'l' || gizmo->align == 'r' || gizmo->align == 'c') return gizmo->align;
    if (strstr(gizmo->kind, "ALIGN_CENTER")) return 'c';
    if (strstr(gizmo->kind, "ALIGN_RIGHT")) return 'r';
    return strstr(gizmo->kind, "BUTTON") ? 'c' : 'l';
}

/* A widget's caption where its class puts it (spec_pages_osc 1.4): a button's (Generic_Button_Normal and the classes
   built on it) at its attribute's first Offset_Pair, else centred on it, Caption2 playing no part; a text's
   (Generic_Text_Align_Left / Center / Right: justification 1, 2, 3 given by the factory) with the class's justification
   unless Caption2 starts with C, L or R, in the widget's rectangle grown around a longer text. Real game (player,
   vehicle and garage pages): "Créer", "Supprimer", the tabs INFORMATION, PEINTURES, BASE, RÉGLAGES... centred on their
   buttons. */
static void widget_caption(const Gizmo *gizmo, const Attribute *attr, const char *font, int w, int h, const char *label) {
    if (strstr(gizmo->kind, "BUTTON")) ui_caption_button(attr, font, gizmo->x, gizmo->y, w, h, 0, label);
    else ui_caption_text(attr, font, gizmo->x, gizmo->y, w, h, caption_align(gizmo), 0, label);
}

/* Smart (navbar) buttons: frame 0 idle, 7 rollover, 2 unfold animation, 1 unfolded, 8 fold animation. */
int g_menu_tick;
static int g_anim_branch;
static int g_anim_open;
static int g_anim_start;
#define NAV_SLIDE_US 250000u /* the navbar's slide: 0.25 s of time, at any frame rate */
static int g_slide_from;
static uint64_t g_slide_start; /* its start, thread_now_us; 0 never */
int g_nav_child = -1;

static int anim_sub(void) {
    return (g_menu_tick - g_anim_start) * 24 / 60;
}

void set_branch(int *branch, int next) {
    if (*branch == next) {
        return;
    }
    g_slide_from = *branch;
    g_slide_start = thread_now_us();
    g_nav_child = -1;
    if (next) {
        g_anim_branch = next;
        g_anim_open = 1;
    } else {
        g_anim_branch = *branch;
        g_anim_open = 0;
    }
    g_anim_start = g_menu_tick;
    *branch = next;
}

static int draw_smart(const Gizmo *gizmo, const Attribute *attr, int hover, int selected) {
    int sub = anim_sub();
    if (!gizmo->branch || !attr || attr->frame_count < 9) {
        return 0;
    }
    if (g_anim_branch == gizmo->branch && sub < 8) {
        ui_attr_frame_sub(attr, g_anim_open ? 2 : 8, sub, gizmo->x, gizmo->y);
    } else if (selected) {
        ui_attr_frame(attr, 1, gizmo->x, gizmo->y);
    } else {
        ui_attr_frame(attr, hover ? 7 : 0, gizmo->x, gizmo->y);
    }
    return 1;
}

/* Garage MONITOR buttons go to the monitor whenever a session is loaded, skipping their OSC actions. */
int monitor_button(const char *kind) {
    return str_eq(kind, "APP_BUTTON_BASICCONTROLNAV") || str_eq(kind, "APP_BUTTON_GARAGE_NAVIGATETOMONITOR");
}

int spinner_gizmo(const char *kind) {
    return str_eq(kind, "APP_PICTURE_VEHICLEDISPLAY") || str_eq(kind, "APP_PICTURE_MAINPAGEVEHICLEDISPLAY");
}

/* Whether the gizmo's class takes a press. A static picture never does, even with Actions (UI.OSC copies the
   "SETTINGS" tab art with a Do_Page to SELECTCIRCUITPAGE on many pages; spec_menus_seance_options 5.4, M). */
/* A widget the press finds (spec_pages_osc 5 T1): every widget of the button family (Generic_Button_Normal and the
   classes built on it, APP_TOGGLE* included) is found by its rectangle whether or not the OSC gives it an action (its
   class's action then runs at the release: the replay studio's play buttons, "Viewing:"); a static picture never
   acts. */
static int button_family(const Gizmo *g) {
    return strstr(g->kind, "BUTTON") != 0 || strncmp(g->kind, "APP_TOGGLE", 10) == 0;
}

/* The APP_PICTURE_* classes built on Generic_Static_Picture (the factories' tables, spec_pages_osc 1.1): every one but
   the showrooms (Generic_3DObjectGizmo), the Bink pictures, the demo's button and the select icons. Like the generic
   static picture, the press never finds them (no hit byte, neutral entry methods). */
int static_picture(const char *kind) {
    if (strncmp(kind, "APP_PICTURE_", 12) != 0) return 0;
    return !spinner_gizmo(kind) && !strstr(kind, "BINK") && strcasecmp(kind, "APP_PICTURE_DEMOMODE") != 0 && !strstr(kind, "SELECTICONDISPLAY");
}

int pressable(const Gizmo *g) {
    if (str_eq(g->kind, "GENERIC_STATIC_PICTURE") || static_picture(g->kind)) return 0;
    return has_actions(g) || apps_owns(g->kind) || monitor_button(g->kind) || text_box(g) || button_family(g);
}

/* Monitor camera buttons, the port's only addition to the page: one per camera command of the controller file
   (Driving, Onboard, Swingman, Spectator, Tracking Cameras), in a row along the top of the monitor picture, under
   its video bar, drawn over the OSC page with the art, font and sounds of the "Buttons_Side" set (the picture's
   own "Viewing:" button). A press runs that command: a second press on the same button steps through its group. */
static const char *const k_cam_labels[RACE_CAM_GROUPS] = {"DRIVING", "ONBOARD", "SWINGMAN", "SPECTATOR", "TRACKING"};
static const char *const k_cam_tips[RACE_CAM_GROUPS] = {"Driving Cameras", "Onboard Cameras", "Swingman Camera", "Spectator Cameras",
                                                        "Tracking Cameras"};
Gizmo g_cam_gizmo[RACE_CAM_GROUPS];
int g_cam_x = -1, g_cam_y, g_cam_step; /* the row drawn this frame; -1 without a monitor picture */
#define CAM_BAR_H 21                           /* height of the picture's video bar (static_video-bar) */

static const Attribute *cam_attr(void) {
    return g_menu ? menu_attribute(g_menu, "Buttons_Side") : 0;
}

static void cam_buttons_place(const Gizmo *picture, int w) {
    const Attribute *attr = cam_attr();
    int i;
    if (!attr) return;
    g_cam_step = w / RACE_CAM_GROUPS;
    g_cam_x = picture->x;
    g_cam_y = picture->y + CAM_BAR_H;
    for (i = 0; i < RACE_CAM_GROUPS; i++) {
        Gizmo *g = &g_cam_gizmo[i];
        if (!g->kind[0]) {
            str_copy(g->kind, sizeof(g->kind), "RFVITA_MONITOR_CAMERA");
            str_copy(g->attribute, sizeof(g->attribute), "Buttons_Side");
            str_copy(g->caption, sizeof(g->caption), k_cam_labels[i]);
            str_copy(g->tooltip, sizeof(g->tooltip), k_cam_tips[i]);
            memcpy(g->sounds, attr->sounds, sizeof(g->sounds));
        }
        g->x = g_cam_x + i * g_cam_step;
        g->y = g_cam_y;
        g->w = attr->w;
        g->h = attr->h;
    }
}

int cam_button_at(int x, int y) {
    int i;
    if (g_cam_x < 0 || !race_monitor_visible()) return -1;
    for (i = 0; i < RACE_CAM_GROUPS; i++) {
        const Gizmo *g = &g_cam_gizmo[i];
        if (race_camera_group_ok(i) && point_in_rect(x, y, g->x, g->y, g->w, g->h)) return i;
    }
    return -1;
}

void draw_cam_buttons(int cursor_x, int cursor_y) {
    const Attribute *attr = cam_attr();
    int i, current = race_camera_group();
    if (g_cam_x < 0 || !attr) return;
    for (i = 0; i < RACE_CAM_GROUPS; i++) {
        const Gizmo *g = &g_cam_gizmo[i];
        int ok = race_camera_group_ok(i);
        int hover = ok && point_in_rect(cursor_x, cursor_y, g->x, g->y, g->w, g->h);
        int frame = i == current ? 2 : hover ? 1 : 0;
        if (frame >= attr->frame_count) frame = attr->frame_count - 1;
        if (frame >= 0) ui_attr_frame(attr, frame, g->x, g->y);
        ui_text_box(ui_attr_font(attr, hover ? 1 : 0), g->x, g->y, g->w, g->h, 'c', ok ? 0 : RGBA8(120, 120, 120, 255), g->caption);
    }
}

/* A text box: its attribute's frame, then its text in the rectangle of the first two Offset_Pairs (corners), with a
   caret while the keyboard types into it. */
static void draw_text_box(const Gizmo *gizmo, const Attribute *attr, int w, int h) {
    int x0 = 0, y0 = 0, x1 = w, y1 = h;
    char text[TEXTINPUT_LEN + 2];
    if (attr && attr->frame_count) ui_attr_frame(attr, 0, gizmo->x, gizmo->y);
    if (attr && attr->offset_count >= 2) {
        x0 = attr->offsets[0][0];
        y0 = attr->offsets[0][1];
        x1 = attr->offsets[1][0];
        y1 = attr->offsets[1][1];
    }
    snprintf(text, sizeof(text), "%s%s", textinput_text(gizmo->kind),
             textinput_active() && str_eq(textinput_kind(), gizmo->kind) ? "_" : "");
    {
        /* Too wide for the box: its first characters go one by one, the end of the text shows. */
        const char *t = text, *font = ui_attr_font(attr, 0);
        while (*t && ui_text_width(font, t) > (float)(x1 - x0)) t++;
        ui_clip(gizmo->x + x0, gizmo->y + y0, x1 - x0, y1 - y0);
        ui_text_box(font, gizmo->x + x0, gizmo->y + y0, x1 - x0, y1 - y0, 'l', 0, t);
    }
    ui_unclip();
}

/* A greyed button (WIDGET_DISABLED): the attribute's fifth frame, the darker "...0400" image of UIbttn.mas
   (b_accept, b_side_buttons; empty for b_tab), else its first, and the caption in its fourth font. */
static void draw_disabled(const Gizmo *gizmo, const Attribute *attr, int w, int h) {
    char label[96];
    if (attr && attr->frame_count) ui_attr_frame(attr, attr->frame_count > 4 ? 4 : 0, gizmo->x, gizmo->y);
    str_copy(label, sizeof(label), gizmo->caption);
    str_trim(label);
    if (label[0] && wants_caption(gizmo)) {
        widget_caption(gizmo, attr, ui_attr_font(attr, 3), w, h, label);
    }
}

ButtonImages g_img;
/* The floating tooltips' font (tooltip_draw; test word "tooltipfont=NAME"). */
char g_tip_font[48] = "FTIM14BLKOUTLINED";

static void game_button(const Gizmo *gizmo, const Attribute *attr, int w, int h, int selected) {
    int st = selected || gizmo == g_img.pressed ? 1 : 0;
    if (gizmo == g_img.hover) st += 2;
    if (attr && st < attr->frame_count) {
        const FrameInfo *f = &attr->frames[st];
        int sub = 0;
        if (f->sub_count > 0 && (gizmo == g_img.hover || gizmo == g_img.pressed)) {
            if (g_img.anim != gizmo) {
                g_img.anim = gizmo;
                g_img.sub = 0;
                g_img.t = 0.0f;
                g_img.state = st;
            } else if (g_img.state != st) {
                g_img.state = st;
                g_img.t = 0.0f;
            }
            g_img.t += g_img.dt;
            if (g_img.t > (f->anim_delta > 0.0f ? f->anim_delta : 0.1f)) {
                g_img.t = 0.0f;
                if (f->anim_rule == 1) g_img.sub = (g_img.sub + 1) % f->sub_count;
                else if (g_img.sub < f->sub_count) g_img.sub++;
            }
            sub = g_img.sub;
        } else if (gizmo == g_img.anim) {
            g_img.sub = 0;
            g_img.state = st;
        }
        ui_attr_frame_sub(attr, st, sub, gizmo->x, gizmo->y);
    }
    if (wants_caption(gizmo)) {
        char label[96];
        str_copy(label, sizeof(label), gizmo->caption);
        str_trim(label);
        if (label[0]) widget_caption(gizmo, attr, ui_attr_font(attr, st == 3 ? 2 : st > 0 ? 1 : 0), w, h, label);
    }
}

void draw_gizmo(const Gizmo *gizmo, int cursor_x, int cursor_y, int selected) {
    const Attribute *attr;
    int w, h;
    int index = 0;
    int hover;
    int state;
    if (skip_gizmo(gizmo)) {
        return;
    }
    state = nav_widget_state(gizmo);
    gizmo_box(gizmo, &w, &h);
    hover = state == WIDGET_SHOWN && point_in_rect(cursor_x, cursor_y, gizmo->x, gizmo->y, w, h);
    if (state == WIDGET_DISABLED && strstr(gizmo->kind, "BUTTON")) {
        draw_disabled(gizmo, menu_gizmo_attribute(g_menu, gizmo), w, h);
        return;
    }
    if (text_box(gizmo)) {
        draw_text_box(gizmo, menu_gizmo_attribute(g_menu, gizmo), w, h);
        return;
    }
    if (spinner_gizmo(gizmo->kind)) {
        /* The showroom's rectangle of the OSC in the menus' space: its own proportions, the car never stretched
           (spec_pc_video 3.1). */
        float sx, sy, sw, sh;
        ui_rect_to_screen(gizmo->x, gizmo->y, w, h, &sx, &sy, &sw, &sh);
        /* The game's mouse turns the showroom its way (a left drag, spin_showroom_turn); the finger leaves the port's. */
        if (g_img.on)
            spin_showroom_turn(g_img.drag, g_img.drag_right, settings_value("Miscellaneous", 0.0f) != 0.0f, g_img.x, g_img.y, g_img.dt);
        if (!spin_draw(sx, sy, sw, sh) && spin_status()[0]) {
            glview_text(sx + 8.0f, sy + 12.0f, RGBA8(255, 180, 40, 255), spin_status());
        }
        return;
    }
    if (str_eq(gizmo->kind, "APP_PICTURE_REPLAYDISPLAY") || str_eq(gizmo->kind, "APP_PICTURE_RF_REPLAYDISPLAY_LOWQUALITY") ||
        str_eq(gizmo->kind, "APP_RF_FULLDISPLAY")) {
        /* No picture while a client waits for its own car's garage from the server (net_own_garage_pending: the game
           is still on its loading screen then): its car is not seen at this machine's own search. */
        if (race_active() && !net_own_garage_pending()) {
            float sx, sy;
            Gizmo whole;
            if (str_eq(gizmo->kind, "APP_RF_FULLDISPLAY")) {
                /* The studio's maximized page: the replay over the whole page, under its bars. */
                whole = *gizmo;
                whole.x = 0;
                whole.y = 0;
                w = 800;
                h = 600;
                gizmo = &whole;
            }
            {
                float sw, sh;
                ui_rect_to_screen(gizmo->x, gizmo->y, w, h, &sx, &sy, &sw, &sh);
                race_draw(sx, sy, sw, sh, 1);
                {
                    /* The camera manager's black bars over the picture (the kiosk's session, spec_petits_systemes 9). */
                    float bar = race_monitor_letterbox() * 0.1f * sh;
                    if (bar > 0) {
                        glview_rect(sx, sy, sw, bar, RGBA8(0, 0, 0, 255));
                        glview_rect(sx, sy + sh - bar, sw, bar, RGBA8(0, 0, 0, 255));
                    }
                }
                drone_draw();
            }
            /* The port's camera buttons on the monitor's window only: not over the picture of REPLAY_FULLSCREEN (its
               caption "MAX", Enter's full screen), where the game shows the picture alone (the user) */
            if (!str_eq(gizmo->caption, "MAX")) cam_buttons_place(gizmo, w);
        }
        return;
    }
    /* A Bink widget: its video over its box (movie.h), nothing without its file. */
    if (movie_widget_draw(gizmo, w, h)) {
        return;
    }
    if (apps_owns(gizmo->kind)) {
        apps_draw(gizmo, w, h, hover ? cursor_y : -1);
        return;
    }
    attr = menu_gizmo_attribute(g_menu, gizmo);
    if (draw_smart(gizmo, attr, hover, selected)) {
        return;
    }
    if (g_img.on && strstr(gizmo->kind, "BUTTON") && pressable(gizmo)) {
        game_button(gizmo, attr, w, h, selected);
        return;
    }
    if (attr && attr->frame_count) {
        if (selected && attr->frame_count > 2) index = 2;
        else if (hover && attr->frame_count > 1 && pressable(gizmo)) index = 1;
        ui_attr_frame(attr, index, gizmo->x, gizmo->y);
    }
    if (wants_caption(gizmo)) {
        char label[96];
        str_copy(label, sizeof(label), gizmo->caption);
        str_trim(label);
        if (label[0]) {
            widget_caption(gizmo, attr, ui_attr_font(attr, hover && pressable(gizmo) ? 1 : 0), w, h, label);
        }
    }
}

/* Vertical navbar: top-level tabs stack TabHeight+TabSpaceVertical apart; the open one pushes the tabs
   below it down by its children, which hang under it TabHeight apart. Moves slide linearly over 0.25 s. */
int navbar_sliding(void) {
    return g_slide_start && thread_now_us() - g_slide_start < NAV_SLIDE_US;
}

static int navbar_rest_y(const Navbar *nb, int top, int open) {
    int y = nb->y;
    int i;
    if (open < 1 || open > 3) {
        open = 0;
    }
    for (i = 1; i <= top; i++) {
        if (open && i == open + 1) {
            y += nb->tab_gap + nb->tab_h * (nb->branch_count[open] + 1);
        } else {
            y += nb->tab_h + nb->tab_gap;
        }
    }
    return y;
}

static int navbar_top_y(const Layer *layer, int top, int branch) {
    const Navbar *nb = &layer->navbar;
    int to = navbar_rest_y(nb, top, branch);
    int from;
    if (!navbar_sliding()) {
        return to;
    }
    from = navbar_rest_y(nb, top, g_slide_from);
    return from + (int)((float)(to - from) * (float)(thread_now_us() - g_slide_start) / (float)NAV_SLIDE_US);
}

/* Each top-level tab is shown by its Friend gizmo, kept at the tab position plus FriendPos. */
void navbar_place(Layer *layer, int branch) {
    int top, i;
    if (!layer->has_navbar) {
        return;
    }
    for (top = 1; top <= 3; top++) {
        const Navbar *nb = &layer->navbar;
        for (i = 0; i < layer->gizmo_count; i++) {
            Gizmo *g = &layer->gizmos[i];
            if (nb->friend_name[top][0] ? str_eq(g->name, nb->friend_name[top]) : g->branch == top) {
                g->x = nb->x + nb->friend_dx[top];
                g->y = navbar_top_y(layer, top, branch) + nb->friend_dy[top];
                break;
            }
        }
    }
}

static int tab_at(const Layer *layer, int branch, int index, int *x, int *y, int *w, int *h) {
    if (!layer->has_navbar || branch < 1 || branch > 3 || index < 0 || index >= layer->navbar.branch_count[branch]) {
        return 0;
    }
    *x = layer->navbar.x;
    *y = navbar_top_y(layer, branch, branch) + layer->navbar.tab_h * (index + 1);
    *w = layer->navbar.tab_w;
    *h = layer->navbar.tab_h;
    return 1;
}

/* A channel-wise blend of two RGBA8 colours, t from 0 (a) to 1 (b). */
static unsigned color_lerp(unsigned a, unsigned b, float t) {
    unsigned out = 0;
    int k;
    for (k = 0; k < 32; k += 8) {
        float ca = (float)((a >> k) & 255u), cb = (float)((b >> k) & 255u);
        out |= (unsigned)(ca + (cb - ca) * t + 0.5f) << k;
    }
    return out;
}

/* A tab's name: the first font of the navbar's AttributeSet (r_font16 in UI.OSC) at TabFontScale (which takes the place
   of the font's own Scale), in TabFontColorSelected on the page shown and TabFontColorNotSelected otherwise; under the
   pointer the colour pulses from NotSelected to Selected and back over RolloverPulseTime (the vertical navbar's mode,
   +0x128 = 1). Placed as the real game shows it (a capture of the real game: " JOUEUR", " REGLAGES", " VOITURE" start
   at the same x, one unit right of the tab's edge, leading space drawn), vertically centred on the tab by the game's
   measured height (the cell less 2). M: the exe's call reads centred at half the tab's width (justification 8), which
   the capture contradicts. */
static void navbar_tab_text(const Navbar *nb, int x, int y, int h, int selected, int hover, const char *label) {
    const char *name = ui_attr_font(g_menu ? menu_attribute(g_menu, nb->attribute) : 0, 0);
    const FontDef *def = g_menu ? menu_font(g_menu, name) : 0;
    const char *file = def ? (def->file[0] ? def->file : def->name) : name;
    float s = nb->tab_font_scale > 0.0f ? nb->tab_font_scale : 1.0f;
    unsigned color = selected ? nb->tab_font_color[1] : nb->tab_font_color[0];
    if (hover) {
        float period = nb->pulse_time > 0.0f ? nb->pulse_time : 0.75f, half = period * 0.5f;
        float t = fmodf((float)thread_now_s(), period);
        color = t < half ? color_lerp(nb->tab_font_color[0], nb->tab_font_color[1], t / half)
                         : color_lerp(nb->tab_font_color[1], nb->tab_font_color[0], (t - half) / half);
    }
    if (!ui_sheet_has(file)) return;
    ui_sheet_text(file, (float)x + 1.0f, (float)y + ((float)h - (ui_sheet_height(file) - 2.0f) * s) * 0.5f, s, s, color, label);
}

void draw_tabs(const Layer *layer, int branch, int cursor_x, int cursor_y) {
    int i;
    for (i = 0; i < layer->navbar.branch_count[branch]; i++) {
        int x, y, w, h;
        const Tab *tab = &layer->navbar.branches[branch][i];
        int lit;
        char label[64];
        if (!tab_at(layer, branch, i, &x, &y, &w, &h)) {
            continue;
        }
        lit = point_in_rect(cursor_x, cursor_y, x, y, w, h);
        ui_surface(layer->navbar.texture, x, y, w, h);
        /* Each tab's name through the dictionary at its draw, as written in the OSC with its leading spaces
           ("  PLAYER" -> " JOUEUR"). */
        str_copy(label, sizeof(label), lang_tr(tab->label));
        navbar_tab_text(&layer->navbar, x, y, h, i == g_nav_child, lit, label);
    }
}

/* The pressable area of a gizmo. GENERIC_BOUNCER is the whole page whatever its Position ("click anywhere", the
   796x595 zones of NO_OPPONENTS, UNSUPPORTED_FEATURE and DEMO_PAGE are placed inconsistently; spec_menus_avant_piste 1.1,
   M). */
int hit_box(const Gizmo *g, int x, int y, int *w, int *h) {
    if (!pressable(g)) return 0;
    if (str_eq(g->kind, "GENERIC_BOUNCER")) {
        *w = 800;
        *h = 600;
        return point_in_rect(x, y, 0, 0, 800, 600);
    }
    gizmo_box(g, w, h);
    return inside_widget(x, y, g->x, g->y, *w, *h);
}

/* Topmost gizmo under the point, as the game finds the widget of a press (spec_pc_video 9.8.17): the layer's widgets
   first, the last that holds the point (the game draws the page, then the layer's widgets over it), and only when none
   of them does, the page's, the last that holds it. skip_index: the next ones under it, in that order. */
const Gizmo *hit_gizmo(const Layer *layer, const Page *page, int x, int y, int *w, int *h, int skip_index) {
    int i;
    int seen = 0;
    for (i = layer->gizmo_count - 1; i >= 0; i--) {
        if (skip_gizmo(&layer->gizmos[i])) continue;
        if (hit_box(&layer->gizmos[i], x, y, w, h) && seen++ >= skip_index) {
            return &layer->gizmos[i];
        }
    }
    if (page) {
        for (i = page->gizmo_count - 1; i >= 0; i--) {
            if (skip_gizmo(&page->gizmos[i])) continue;
            if (hit_box(&page->gizmos[i], x, y, w, h) && seen++ >= skip_index) {
                return &page->gizmos[i];
            }
        }
    }
    return 0;
}

/* The layer's navbar holds the point: its own rectangle (Position, Width_Height), a widget of the layer as any other
   (the base hit test: spec_pc_video 9.8.17, M for the navbar's class). */
int navbar_at(const Layer *layer, int x, int y) {
    const Navbar *nb = &layer->navbar;
    return layer->has_navbar && nb->w > 0 && nb->h > 0 && inside_widget(x, y, nb->x, nb->y, nb->w, nb->h);
}

/* A widget of the layer that takes a press holds the point (it would take the press before the page's). */
int layer_gizmo_at(const Layer *layer, int x, int y) {
    int i, w, h;
    for (i = layer->gizmo_count - 1; i >= 0; i--) {
        if (!skip_gizmo(&layer->gizmos[i]) && hit_box(&layer->gizmos[i], x, y, &w, &h)) return 1;
    }
    return 0;
}

/* Topmost actionable gizmo under the cursor that has the given UI.OSC sound. */
const Gizmo *sounding_gizmo(const Layer *layer, const Page *page, int x, int y, int sound) {
    int depth;
    for (depth = 0; depth < 4; depth++) {
        int w, h;
        const Gizmo *g = hit_gizmo(layer, page, x, y, &w, &h, depth);
        if (!g) break;
        if (g->sounds[sound][0]) return g;
    }
    return 0;
}

const Gizmo *list_near(const Layer *layer, const Page *page, int x, int y, int *h) {
    int i, w;
    const Gizmo *first = 0;
    int first_h = 0;
    for (i = 0; page && i < page->gizmo_count; i++) {
        const Gizmo *g = &page->gizmos[i];
        if (!apps_is_list(g->kind)) {
            continue;
        }
        gizmo_box(g, &w, h);
        if (point_in_rect(x, y, g->x, g->y, w, *h)) {
            return g;
        }
        if (!first) {
            first = g;
            first_h = *h;
        }
    }
    (void)layer;
    *h = first_h;
    return first;
}

/* The widget under the pointer (the manager's widget under the mouse), 0 without. */
const Gizmo *hover_widget(const Layer *layer, const Page *page, int x, int y) {
    int w, h, cb = cam_button_at(x, y);
    return cb >= 0 ? &g_cam_gizmo[cb] : hit_gizmo(layer, page, x, y, &w, &h, 0);
}

const char *hover_tooltip(const Layer *layer, const Page *page, int x, int y) {
    const Gizmo *g = hover_widget(layer, page, x, y);
    return g && g->tooltip[0] ? g->tooltip : "";
}

/* The game's help line (~Help Band 0): each GENERIC_TOOLTIPGIZMO of the layer and of the page takes at each frame the
   TOOLTIP (line 1) of the widget under the pointer as its text and draws it in its rectangle, its AttributeSet's font
   and Caption2's justification, without a band; nothing when no widget is under the pointer (its Caption1 is only the
   value it starts with, never seen). */
void draw_help_gizmos(const Layer *layer, const Page *page, const Gizmo *hovered) {
    int pass, i;
    if (!hovered) return;
    for (pass = 0; pass < 2; pass++) {
        const Gizmo *list = pass ? (page ? page->gizmos : 0) : layer->gizmos;
        int n = pass ? (page ? page->gizmo_count : 0) : layer->gizmo_count;
        for (i = 0; i < n; i++) {
            const Gizmo *g = &list[i];
            int w, h;
            if (strcasecmp(g->kind, "GENERIC_TOOLTIPGIZMO") != 0 || nav_widget_state(g) == WIDGET_HIDDEN || !hovered->tooltip[0]) continue;
            gizmo_box(g, &w, &h);
            ui_text_box(ui_attr_font(menu_gizmo_attribute(g_menu, g), 0), g->x, g->y, w, h, caption_align(g), 0, hovered->tooltip);
        }
    }
}

/* The tab under the point: the first whose drawn rectangle holds it, bounds included. */
const Tab *hit_tab(const Layer *layer, int branch, int x, int y) {
    int i;
    for (i = 0; i < layer->navbar.branch_count[branch]; i++) {
        int tx, ty, tw, th;
        if (tab_at(layer, branch, i, &tx, &ty, &tw, &th) && inside_widget(x, y, tx, ty, tw, th)) {
            return &layer->navbar.branches[branch][i];
        }
    }
    return 0;
}

void show_message(const char *line1, const char *line2) {
    PlatPad pad;
    memset(&pad, 0, sizeof(pad));
    while (1) {
        plat_pad_read(&pad);
        glview_begin();
        glview_text(40, 180, RGBA8(255, 220, 160, 255), line1);
        glview_text(40, 230, RGBA8(255, 255, 255, 255), line2);
        glview_text(40, 300, RGBA8(180, 180, 180, 255), "START to quit");
        /* Every picture through Max Framerate, as the game presents all of them (display.h). */
        display_limit_screen();
        glview_swap();
        if (pad.buttons & PLAT_BTN_START) {
            return;
        }
    }
}

/* The frames of the port during a race load (vitaGL gives memory back some swaps later: port choice ~Load Pauses): the
   game's loading screen presented again as it stands. The game's own pictures are loadbar.c's (spec_affichage_restes
   1: the scene's picture, its frame and its bar, no text). */
static void load_progress(void *ctx, float fraction, const char *what) {
    (void)ctx;
    (void)fraction;
    (void)what;
    loadbar_port_frame();
}

/* A race load with the game's loading screen (loadbar.h), and its line in log.txt. */
int race_load_screen(const char *gdb, const char *veh, const RaceWeekend *weekend) {
    char line[300];
    int ok;
    loadbar_begin();
    ok = race_load(gdb, veh, weekend, load_progress, 0);
    loadbar_report(line, sizeof(line));
    loadbar_end();
    log_line(line);
    /* The mod archives' members unpacked into the cache during the load (modfs.h). */
    modfs_flush(log_line);
    return ok;
}

/* "Saving Replay" / "Saving Hotlap" (spec_replay 4.1): one frame with the message while replay.c writes the file. */
void replay_notice(const char *text) {
    glview_begin();
    ui_rect(0, 0, 800, 600, RGBA8(0, 0, 0, 255));
    ui_text_box("r_font_header", 150, 270, 500, 30, 'c', RGBA8(255, 255, 255, 255), text);
    display_limit_screen();
    glview_swap();
    log_line(text);
}
