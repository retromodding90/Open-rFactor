/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's menus: the downloads' box, the server's creation page, the votes' replay button, the lobby's
   lines, and the join's frame. */

#include "apps.h"
#include "common.h"
#include "glview.h"
#include "lang.h"
#include "main_internal.h"
#include "menu.h"
#include "modfs.h"
#include "nav.h"
#include "net.h"
#include "netdl.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "profile.h"
#include "settings.h"
#include "srvcopy.h"
#include "textinput.h"
#include "theme.h"
#include "ui.h"
#include "uikeys.h"

#include <stdlib.h>

/* The colours of the port's own boxes and buttons on these pages: one under the mouse (or ticked), a plain text, a
   button at rest. */
#define MP_HOT RGBA8(255, 170, 40, 255)
#define MP_TEXT RGBA8(235, 235, 235, 255)
#define MP_IDLE RGBA8(70, 70, 80, 255)

/* The multiplayer (net.h): the current profile's folder (its Multiplayer.ini). */
void net_profile_dir(char *out, size_t cap) {
    /* the player file's own path: the dedicated server's DedicatedServer is in no profile list */
    const char *p = profile_current_path();
    char *slash;
    str_copy(out, cap, p ? p : "");
    slash = strrchr(out, '/');
    if (!slash) slash = strrchr(out, '\\');
    if (slash) *slash = 0;
    else out[0] = 0;
}

/* The server's files this machine lacks (netdl.h): 1 while they are being offered, asked or downloaded (the join waits:
   the series and the track are looked for once they are here); once over, the archives added are mounted and the lists
   read again (the game reloads its track and vehicle lists after a transfer, spec_multijoueur 14). */
int dl_settle(void) {
    int st = netdl_client_state();
    if (st == NETDL_WAIT || st == NETDL_ASK || st == NETDL_GET) return 1;
    if (netdl_client_added()) apps_net_lists_reload();
    return 0;
}

/* The join's files (netdl.h): 1 while they are offered, asked or downloaded (the join waits). */
int dl_pending(void) {
    int st = netdl_client_state();
    return st == NETDL_WAIT || st == NETDL_ASK || st == NETDL_GET;
}

/* Protocol 21 (docs/MULTIPLAYER.md, "Same name, other content"): the join's files settled, this machine cannot load the
   server's track and files exactly (netdl_client_refusal: an archive of the server's name here that differs and that
   the server cannot send whole, a file it cannot send, the download refused or not made): the session closed, the
   reason kept for JOIN FAILURE PAGE (why). 1 refused. */
int dl_refused(char *why, size_t cap) {
    if (!netdl_client_refusal(why, cap)) return 0;
    apps_mp_join_pending(1);
    net_close("this machine cannot load the server's files");
    net_join_why(why);
    return 1;
}

void srvcopy_menus(const char *root) {
    srvcopy_clean(root, port_value(PORT_MP_SERVER_COPIES_DAYS), port_value(PORT_MP_SERVER_COPIES_MAX), log_line);
}

void dl_session(void) {
    static char paths[MODFS_SESSION_MAX][MODFS_SESSION_PATH];
    static ModfsView views[MODFS_VIEWS];
    int nviews = 0, n = netdl_client_session(paths[0], sizeof(paths[0]), MODFS_SESSION_MAX, views, MODFS_VIEWS, &nviews),
        added = netdl_client_added();
    if (n || apps_net_session_on()) apps_net_session(paths[0], sizeof(paths[0]), n, views, nviews, added);
    else if (added) apps_net_lists_reload();
}

/* The download box (netdl.h): one per join, over the page, everything listed; Download or Refuse (the mouse, or Start /
   Circle). Never a download without it (docs/MULTIPLAYER.md, "Consent"). The port's own texts. */
static double g_dlbox_t;
static int g_dlbox_shot;
static const int k_dlb_x = 90, k_dlb_y = 120, k_dlb_w = 620, k_dlb_h = 360;

DownloadProbe g_probe;

/* The box's answer: the download asked or refused, the box closed (a probe's press only noted). */
void dlbox_answer(int yes) {
    if (g_probe.on && g_probe.step < 6) {
        g_probe.answered = yes ? 1 : 2;
        return;
    }
    netdl_client_answer(yes);
    g_dlbox_t = 0;
}

/* The waiting line (netdl_client_wait): from the server's acceptance until the box, the step the join's files are at, in
   the download's band; logged when it changes, a test's picture of it once it has shown for a second (mpdl=). 1 drawn. */
static int dlbox_wait_draw(void) {
    static char said[200];
    static double since;
    char line[200];
    double now = thread_now_s();
    if (!netdl_client_wait(line, sizeof(line))) {
        since = 0;
        said[0] = 0;
        return 0;
    }
    ui_rect(0, 577, 800, 23, RGBA8(0, 0, 0, 200));
    ui_text_box("12fonttest", 8, 577, 784, 23, 'l', MP_HOT, line);
    if (strcmp(said, line) != 0) {
        char msg[260];
        str_copy(said, sizeof(said), line);
        snprintf(msg, sizeof(msg), "netdl: the waiting line: %s", line);
        log_line(msg);
    }
    if (since == 0) since = now;
    if (net_test_download() >= 0 && since > 0 && now - since > 1.0) {
        char path[PATH_CAP];
        snprintf(path, sizeof(path), "%s/netdl_wait.tga", plat_port_dir());
        glview_shot(path);
        since = -1.0;
    }
    return 1;
}

static void dlbox_button(int x, int y, const char *text, int hot) {
    ui_rect(x, y, 170, 30, hot ? MP_HOT : MP_IDLE);
    ui_text_box("12fonttest", x, y, 170, 30, 'c', hot ? RGBA8(0, 0, 0, 255) : RGBA8(255, 255, 255, 255), text);
}

void dlbox_draw(int cx, int cy) {
    NetDlBox b;
    char line[320];
    int k, y, replay_only;
    char file[96];
    float share = 0;
    if (netdl_client_progress(file, sizeof(file), &share)) {
        double bps, left;
        /* "Downloading: %s ... %02.2f%c" (the game's text). */
        snprintf(line, sizeof(line), "%s %s ... %02.2f%c", lang_tr("Downloading:"), file, (double)(share * 100.0f), '%');
        ui_rect(0, 577, 800, 23, RGBA8(0, 0, 0, 200));
        ui_text_box("12fonttest", 8, 577, 784, 23, 'l', MP_HOT, line);
        /* The port's: the speed and the time left at it (docs/MULTIPLAYER.md, "The downloads' speed"), at the band's
           right end. */
        if (netdl_client_speed(&bps, &left)) {
            char t[32];
            unsigned s = left < 359999.0 ? (unsigned)(left + 0.5) : 359999u;
            if (s >= 3600) snprintf(t, sizeof(t), "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
            else snprintf(t, sizeof(t), "%u:%02u", s / 60, s % 60);
            snprintf(line, sizeof(line), port_tr("%.1f MiB/s, %s left"), bps / 1048576.0, t);
        } else {
            str_copy(line, sizeof(line), port_tr("measuring the speed..."));
        }
        ui_text_box("12fonttest", 8, 577, 784, 23, 'r', RGBA8(255, 220, 120, 255), line);
        {
            /* a test's picture of the band once its speed is known (mpdl=, with a window) */
            static int shot;
            if (net_test_download() >= 0 && !shot && netdl_client_speed(0, 0)) {
                char path[PATH_CAP];
                shot = 1;
                snprintf(path, sizeof(path), "%s/netdl_band.tga", plat_port_dir());
                glview_shot(path);
            }
        }
        return;
    }
    if (netdl_client_replay_got()) apps_set_message("The server's replay is in your replays");
    if (dlbox_wait_draw()) return;
    if (!netdl_client_box(&b)) return;
    for (k = 0, replay_only = b.items > 0; k < b.items; k++) replay_only &= b.kind[k] == NET_DL_REPLAY;
    ui_rect(k_dlb_x - 2, k_dlb_y - 2, k_dlb_w + 4, k_dlb_h + 4, MP_HOT);
    ui_rect(k_dlb_x, k_dlb_y, k_dlb_w, k_dlb_h, RGBA8(16, 18, 24, 245));
    ui_text_box("r_font_header", k_dlb_x, k_dlb_y + 8, k_dlb_w, 28, 'c', RGBA8(255, 255, 255, 255), port_tr("Files to download"));
    if (replay_only) snprintf(line, sizeof(line), port_tr("The server %s sends its replay:"), b.server);
    else snprintf(line, sizeof(line), port_tr("The server %s runs files this machine does not have:"), b.server);
    ui_text_box("12fonttest", k_dlb_x + 16, k_dlb_y + 44, k_dlb_w - 32, 20, 'l', 0, line);
    y = k_dlb_y + 70;
    for (k = 0; k < b.items && y < k_dlb_y + 250; k++) {
        int arc = b.kind[k] == NET_DL_ARCHIVE || b.kind[k] == NET_DL_UPDATE;
        snprintf(line, sizeof(line), port_tr("%s %s: %d files, %.1f MiB"),
                 port_tr(b.kind[k] == NET_DL_RFM ? "Series" : b.kind[k] == NET_DL_TRACK ? "Track" : b.kind[k] == NET_DL_VEHICLE ? "Car"
                         : b.kind[k] == NET_DL_ARCHIVE ? "Archive" : b.kind[k] == NET_DL_UPDATE ? "Server's copy"
                         : b.kind[k] == NET_DL_DIFF ? "Differences in" : "Replay"),
                 b.name[k], b.files[k], (double)(arc ? b.whole[k] : b.bytes[k]) / 1048576.0);
        ui_text_box("12fonttest", k_dlb_x + 16, y, k_dlb_w - 32, 18, 'l', RGBA8(255, 220, 120, 255), line);
        y += 18;
        if (arc)
            /* an archive sent whole, the same as the server's at the end (its real size above): what comes, what is here */
            snprintf(line, sizeof(line), port_tr("   %.1f MiB to receive, %.1f MiB already here (the same archive as the server's at the end)"),
                     (double)b.bytes[k] / 1048576.0, (double)(b.whole[k] - b.bytes[k]) / 1048576.0);
        else if (b.kind[k] == NET_DL_DIFF)
            /* protocol 22: the server's archive of a name this machine has otherwise: only what differs, kept apart */
            str_copy(line, sizeof(line), port_tr("   only the files that differ from yours, kept apart (yours untouched)"));
        else
            snprintf(line, sizeof(line), port_tr("   by: %s%s%s"), b.authors[k][0] ? b.authors[k] : port_tr("(not given in the mod's files)"),
                     b.source[k][0] ? "  -  " : "", b.source[k]);
        ui_text_box("12fonttest", k_dlb_x + 16, y, k_dlb_w - 32, 18, 'l', 0, line);
        y += 20;
    }
    for (k = 0; k < b.notes && y < k_dlb_y + 250; k++) {
        /* an archive not sent whole (a program in it, its layout): its items' files one by one */
        snprintf(line, sizeof(line), port_tr("Sent file by file, not whole: %s"), b.note[k]);
        ui_text_box("12fonttest", k_dlb_x + 16, y, k_dlb_w - 32, 18, 'l', RGBA8(255, 150, 90, 255), line);
        y += 20;
    }
    if (replay_only)
        snprintf(line, sizeof(line), port_tr("In all %.1f MiB, kept in your replays; free space %.1f GiB."), (double)b.total / 1048576.0,
                 (double)b.free_space / 1073741824.0);
    else
        snprintf(line, sizeof(line), port_tr("In all %.1f MiB, kept as archives in the Mods folder; free space %.1f GiB."), (double)b.total / 1048576.0,
                 (double)b.free_space / 1073741824.0);
    ui_text_box("12fonttest", k_dlb_x + 16, k_dlb_y + 262, k_dlb_w - 32, 20, 'l', 0, line);
    if (b.kept > 0 && !b.not_own && !b.no_room) {
        /* what this machine has already (a download that stopped, an older archive's pieces) is not asked again */
        snprintf(line, sizeof(line), port_tr("%.1f MiB of them already on this machine: not received again."), (double)b.kept / 1048576.0);
        ui_text_box("12fonttest", k_dlb_x + 16, k_dlb_y + 284, k_dlb_w - 32, 20, 'l', RGBA8(120, 220, 120, 255), line);
    }
    if (b.not_own || b.no_room) {
        ui_text_box("12fonttest", k_dlb_x + 16, k_dlb_y + 284, k_dlb_w - 32, 20, 'l', RGBA8(255, 90, 70, 255),
                    port_tr(b.not_own ? "Downloads go only to Open-rFactor's own copy of the game, never to your installation."
                                      : "Not enough free space for these files."));
        dlbox_button(k_dlb_x + k_dlb_w / 2 - 85, k_dlb_y + k_dlb_h - 46, port_tr("Close"), cx >= k_dlb_x + k_dlb_w / 2 - 85 && cx < k_dlb_x + k_dlb_w / 2 + 85 && cy >= k_dlb_y + k_dlb_h - 46 && cy < k_dlb_y + k_dlb_h - 16);
        return;
    }
    dlbox_button(k_dlb_x + 110, k_dlb_y + k_dlb_h - 46, port_tr("Download"),
                 cx >= k_dlb_x + 110 && cx < k_dlb_x + 280 && cy >= k_dlb_y + k_dlb_h - 46 && cy < k_dlb_y + k_dlb_h - 16);
    dlbox_button(k_dlb_x + k_dlb_w - 280, k_dlb_y + k_dlb_h - 46, port_tr("Refuse"),
                 cx >= k_dlb_x + k_dlb_w - 280 && cx < k_dlb_x + k_dlb_w - 110 && cy >= k_dlb_y + k_dlb_h - 46 && cy < k_dlb_y + k_dlb_h - 16);
}

/* The box's answer: a click on a button, Start (download) or Circle (refuse) (with ~MP Box Keys: Enter, Escape, the pad's
   Cross at the pointer too); a test's mpdl= 2 s after it opened (its lines logged, a picture of it with a window). */
void dlbox_input(unsigned pressed, int click, int cx, int cy) {
    NetDlBox b;
    int by = k_dlb_y + k_dlb_h - 46, in_y = cy >= by && cy < by + 30;
    double now = thread_now_s();
    if (!netdl_client_box(&b)) return;
    if (g_dlbox_t <= 0) {
        int k;
        char line[400];
        g_dlbox_t = now;
        g_dlbox_shot = 0;
        snprintf(line, sizeof(line), "netdl: the box shown: server %s, %d item(s), %.1f MiB in all (%.1f of them already on this machine), free %.1f GiB%s%s",
                 b.server, b.items, (double)b.total / 1048576.0, (double)b.kept / 1048576.0, (double)b.free_space / 1073741824.0,
                 b.no_room ? ", no room" : "", b.not_own ? ", not the port's folder" : "");
        log_line(line);
        for (k = 0; k < b.items; k++) {
            snprintf(line, sizeof(line), "netdl: the box: %s %s, %d files, %.1f MiB to receive (of %.1f), by \"%s\", source \"%s\"",
                     b.kind[k] == NET_DL_RFM ? "series" : b.kind[k] == NET_DL_TRACK ? "track" : b.kind[k] == NET_DL_REPLAY ? "replay"
                     : b.kind[k] == NET_DL_ARCHIVE ? "archive" : b.kind[k] == NET_DL_UPDATE ? "server's copy"
                     : b.kind[k] == NET_DL_DIFF ? "differences in the archive" : "car",
                     b.name[k], b.files[k], (double)b.bytes[k] / 1048576.0, (double)(b.whole[k] ? b.whole[k] : b.bytes[k]) / 1048576.0,
                     b.authors[k], b.source[k]);
            log_line(line);
        }
        for (k = 0; k < b.notes; k++) {
            snprintf(line, sizeof(line), "netdl: the box: not sent whole, file by file: %s", b.note[k]);
            log_line(line);
        }
    }
    if (net_test_download() >= 0) {
        if (now - g_dlbox_t > 1.0 && !g_dlbox_shot) {
            char path[PATH_CAP];
            g_dlbox_shot = 1;
            snprintf(path, sizeof(path), "%s/netdl_box.tga", plat_port_dir());
            glview_shot(path);
        }
        if (now - g_dlbox_t > 2.0 && !(g_probe.on && g_probe.step < 6)) {
            log_line(net_test_download() ? "netdl: test: mpdl=accept" : "netdl: test: mpdl=refuse");
            dlbox_answer(net_test_download());
        }
        /* (the probe's presses go through the box's own input below) */
        if (!(g_probe.on && g_probe.step < 6)) return;
    }
    if (b.not_own || b.no_room) {
        if ((pressed & (PLAT_BTN_START | PLAT_BTN_CIRCLE)) ||
            (click && in_y && cx >= k_dlb_x + k_dlb_w / 2 - 85 && cx < k_dlb_x + k_dlb_w / 2 + 85))
            dlbox_answer(0);
        return;
    }
    if ((pressed & PLAT_BTN_START) || (click && in_y && cx >= k_dlb_x + 110 && cx < k_dlb_x + 280))
        dlbox_answer(1);
    else if ((pressed & PLAT_BTN_CIRCLE) || (click && in_y && cx >= k_dlb_x + k_dlb_w - 280 && cx < k_dlb_x + k_dlb_w - 110))
        dlbox_answer(0);
}

/* "mpdlprobe": the frame's input changed in place for the press under way, 2 s after the box opened (its picture taken):
   three frames a press (the pointer to the answer's button, pressed, let go: the menus' cursor, or the region the theme
   declared for it, "dl:yes" or "dl:no"; Enter or Escape into the keys' queue; Start or Circle into the pad's presses),
   then its answer logged 20 frames later, and the next one. */
void dlbox_probe(unsigned *pressed, unsigned *ptr_buttons, int *cx, int *cy, UiKeys *keys) {
    static const char *const way[6] = {"the mouse on Download", "Enter", "the pad's Start", "the mouse on Refuse", "Escape", "the pad's Circle"};
    double now = thread_now_s();
    int yes = g_probe.step < 3, how = g_probe.step % 3, f;
    g_probe.mouse = 0;
    if (!g_probe.on || g_probe.step >= 6 || g_dlbox_t <= 0 || now - g_dlbox_t < 2.0) return;
    f = g_probe.frame++;
    if (f == 0) {
        float w, h;
        g_probe.answered = 0;
        if (!theme_active()) {
            g_probe.x = (float)(yes ? k_dlb_x + 195 : k_dlb_x + k_dlb_w - 195);
            g_probe.y = (float)(k_dlb_y + k_dlb_h - 31);
        } else if (theme_region(yes ? "dl:yes" : "dl:no", &g_probe.x, &g_probe.y, &w, &h)) {
            g_probe.x += w * 0.5f;
            g_probe.y += h * 0.5f;
        } else {
            g_probe.x = g_probe.y = -1.0f;
        }
    }
    if (how == 0 && f <= 2 && g_probe.x >= 0) {
        g_probe.mouse = 1;
        g_probe.buttons = f == 1 ? (unsigned)PLAT_MOUSE_LEFT : 0u;
        *cx = (int)g_probe.x;
        *cy = (int)g_probe.y;
        *ptr_buttons = g_probe.buttons;
    }
    if (how == 1 && f == 1 && keys->n < UIKEYS_MAX) keys->code[keys->n++] = (unsigned short)(yes ? 28 : 1);
    if (how == 2 && f == 1) *pressed |= yes ? PLAT_BTN_START : PLAT_BTN_CIRCLE;
    if (f >= 22) {
        char line[200];
        snprintf(line, sizeof(line), "netdl: test: the box answered by %s (%s): %s%s", way[g_probe.step], theme_active() ? "theme" : "no theme",
                 g_probe.answered == 1 ? "Download" : g_probe.answered == 2 ? "Refuse" : "no answer",
                 how == 0 && g_probe.x < 0 ? " (the theme declared no region for it)" : "");
        log_line(line);
        g_probe.step++;
        g_probe.frame = 0;
    }
}

/* The creation page's boxes (the port's, step 4: MULTIPLAYER_CREATEGAME has none of its own): "open this server's ports
   on my router" (~Router Port, ticked by default, kept in the profile's rfvita_options.ini) and the platforms the
   server accepts (~Accept Platforms: PC, PS Vita, Android, all ticked by default), with a line on what they mean; the
   cheating checks and their kick (~MP Cheat Checks, ~MP Cheat Kick). Drawn under the page's three fields; a click on a
   box turns it. Above the fields, under the panel's title: the start when every driver is ready and the pit crews
   shown to every driver. */
static const int k_cb_x = 225, k_cb_y = 484;
/* The rows: those under the page's three fields reach its bottom bar; the two above them stand between the panel's
   title line (y 347) and its first field (y 395). */
enum {
    CB_ROW_H = 18,        /* a row's height */
    CB_ROWS_W = 560,      /* the rows' width */
    CB_CHECKS_BELOW = 66, /* the cheating checks' row, below k_cb_y */
    CB_READY_ABOVE = 128, /* the ready start's row, above k_cb_y (under the panel's title) */
    CB_CREWS_ABOVE = 109  /* the pit crews' row, under the ready start's, above the first field */
};

int mpcreate_box_at(int x, int y) {
    return point_in_rect(x, y, k_cb_x, k_cb_y, CB_ROWS_W, 40) ||
           point_in_rect(x, y, k_cb_x, k_cb_y + CB_CHECKS_BELOW, CB_ROWS_W, CB_ROW_H) ||
           point_in_rect(x, y, k_cb_x, k_cb_y - CB_READY_ABOVE, CB_ROWS_W, CB_ROW_H) ||
           point_in_rect(x, y, k_cb_x, k_cb_y - CB_CREWS_ABOVE, CB_ROWS_W, CB_ROW_H);
}

static void cb_box(int x, int y, int on, const char *text, int hot) {
    ui_rect(x, y + 3, 13, 13, hot ? MP_HOT : RGBA8(150, 150, 160, 255));
    ui_rect(x + 2, y + 5, 9, 9, on ? MP_HOT : RGBA8(20, 20, 26, 255));
    ui_text_box("12fonttest", x + 18, y, 400, 18, 'l', MP_TEXT, text);
}

int mpcreate_page(void) {
    return nav_page() && str_eq(nav_page()->name, "MULTIPLAYER_CREATEGAME");
}

/* The start when every driver is ready (~MP Ready Start) and its countdown (~MP Ready Countdown: a click on it takes the
   next of 30, 60, 90, 120, 180 and 300 s; a number written in the options' file kept until then). Its row above the
   page's three fields, under the panel's title: the rows under them reach the page's bottom bar. */
static void mpcreate_ready_box(int click, int cx, int cy) {
    enum { BOX_W = 300, COUNT_X = 310, COUNT_W = 250 };
    static const int k_counts[] = {30, 60, 90, 120, 180, 300};
    const int ncounts = (int)(sizeof(k_counts) / sizeof(k_counts[0]));
    int on = port_on(PORT_MP_READY_START), secs = (int)port_value(PORT_MP_READY_COUNTDOWN), y = k_cb_y - CB_READY_ABOVE;
    int box_hot = point_in_rect(cx, cy, k_cb_x, y, BOX_W, CB_ROW_H), k;
    int count_hot = on && point_in_rect(cx, cy, k_cb_x + COUNT_X, y, COUNT_W, CB_ROW_H);
    char line[120];
    if (click && box_hot) {
        on = !on;
        settings_put("~MP Ready Start", (float)on);
        settings_save();
    }
    if (click && count_hot) {
        /* the next length above the one set, after the last the first */
        for (k = 0; k < ncounts && k_counts[k] <= secs; k++) {
        }
        secs = k_counts[k < ncounts ? k : 0];
        settings_put("~MP Ready Countdown", (float)secs);
        settings_save();
    }
    cb_box(k_cb_x, y, on, port_tr("Start when every driver is ready"), box_hot);
    if (!on) return;
    snprintf(line, sizeof(line), port_tr("Countdown: %d s (click: change)"), secs);
    ui_text_box("12fonttest", k_cb_x + COUNT_X, y, COUNT_W, CB_ROW_H, 'l', count_hot ? MP_HOT : MP_TEXT, line);
}

/* The pit crews shown on every machine of this server's sessions (~MP Force Pit Crews; docs/MULTIPLAYER.md, "The pit
   crews online"): its row under the ready start's. */
static void mpcreate_crews_box(int click, int cx, int cy) {
    enum { BOX_W = 300 };
    int on = port_on(PORT_MP_FORCE_PIT_CREWS), y = k_cb_y - CB_CREWS_ABOVE;
    int hot = point_in_rect(cx, cy, k_cb_x, y, BOX_W, CB_ROW_H);
    if (click && hot) {
        on = !on;
        settings_put("~MP Force Pit Crews", (float)on);
        settings_save();
    }
    cb_box(k_cb_x, y, on, port_tr("Animated pit crews for every driver"), hot);
}

void mpcreate_boxes(int click, int cx, int cy) {
    static const char *const plats[3] = {"PC", "PS Vita", "Android"};
    int router = port_on(PORT_ROUTER_PORT), accept = (int)port_value(PORT_ACCEPT_PLATFORMS), k, x;
    char line[200];
    int hot = cx >= k_cb_x && cx < k_cb_x + 420 && cy >= k_cb_y && cy < k_cb_y + 18;
    if (!mpcreate_page()) return;
    if (click && hot) {
        router = !router;
        settings_put("~Router Port", (float)router);
        settings_save();
    }
    cb_box(k_cb_x, k_cb_y, router, port_tr("Open this server's ports on my router (UPnP, NAT-PMP or PCP)"), hot);
    ui_text_box("12fonttest", k_cb_x, k_cb_y + 22, 130, 18, 'l', MP_TEXT, port_tr("Players accepted:"));
    for (k = 0, x = k_cb_x + 135; k < 3; k++, x += 110) {
        int bit = 1 << k, h = cx >= x && cx < x + 100 && cy >= k_cb_y + 22 && cy < k_cb_y + 40;
        if (click && h && (accept & ~bit)) {
            /* (at least one platform stays ticked) */
            accept ^= bit;
            settings_put("~Accept Platforms", (float)accept);
            settings_save();
        }
        cb_box(x, k_cb_y + 22, (accept & bit) != 0, plats[k], h);
    }
    if (router)
        snprintf(line, sizeof(line), port_tr("The router is asked to forward UDP %d and %d to this PC, then given them back when the server ends."),
                 (int)net_option("Port Start", 34397), (int)net_option("Query Port Start", 34297));
    else
        snprintf(line, sizeof(line), port_tr("Forward UDP %d and %d to this PC on your router by hand to be reached from the Internet."),
                 (int)net_option("Port Start", 34397), (int)net_option("Query Port Start", 34297));
    ui_text_box("12fonttest", k_cb_x, k_cb_y + 44, 560, 18, 'l', RGBA8(200, 200, 200, 255), line);
    {
        /* the cheating checks (~MP Cheat Checks) and the kick at their reports (~MP Cheat Kick: 3 when ticked here, a
           number written in the options' file kept) */
        int chk = port_on(PORT_MP_CHEAT_CHECKS), kick = (int)port_value(PORT_MP_CHEAT_KICK), y = k_cb_y + CB_CHECKS_BELOW;
        int h1 = cx >= k_cb_x && cx < k_cb_x + 300 && cy >= y && cy < y + 18;
        int h2 = chk && cx >= k_cb_x + 310 && cx < k_cb_x + 560 && cy >= y && cy < y + 18;
        if (click && h1) {
            chk = !chk;
            settings_put("~MP Cheat Checks", (float)chk);
            settings_save();
        }
        if (click && h2) {
            kick = kick > 0 ? 0 : 3;
            settings_put("~MP Cheat Kick", (float)kick);
            settings_save();
        }
        cb_box(k_cb_x, y, chk, port_tr("Check the cars for cheating"), h1);
        if (chk) {
            snprintf(line, sizeof(line), port_tr("Kick a driver at %d reports"), kick > 0 ? kick : 3);
            cb_box(k_cb_x + 310, y, kick > 0, line, h2);
        }
    }
    mpcreate_ready_box(click, cx, cy);
    mpcreate_crews_box(click, cx, cy);
}

/* The vote page's Request Replay (~Replay Request Button): the game's APP_Button_Multiplayer_Request_Replay (code 166),
   which the game's VOTE_REMOTE_SERVER does not place, drawn below the page's left column as the page's own buttons are
   (its BOOT, SESSION... in the same column: a button, then its line), on a client, when the page has no such gizmo; a
   click presses it (apps.c: the server's replay asked, the download box then). */
void vote_replay_button(int click, int cx, int cy) {
    Page *pg = nav_page();
    int i, x, y, hot;
    if (!pg || !str_eq(pg->name, "VOTE_REMOTE_SERVER") || !port_on(PORT_REPLAY_REQUEST_BUTTON) || net_role() != NET_ROLE_CLIENT) return;
    for (i = 0; i < pg->gizmo_count; i++) {
        if (str_eq(pg->gizmos[i].kind, "APP_BUTTON_MULTIPLAYER_REQUEST_REPLAY")) return;
    }
    x = pg->x + 30;
    y = pg->y + 95;
    hot = cx >= x && cx < x + 82 && cy >= y && cy < y + 20;
    if (click && hot) apps_button("APP_BUTTON_MULTIPLAYER_REQUEST_REPLAY");
    ui_rect(x, y, 82, 20, hot ? MP_HOT : MP_IDLE);
    /* (the game's own words: its dictionary has "REPLAY" and "Request Replay") */
    ui_text_box("12fonttest", x, y, 82, 20, 'c', hot ? RGBA8(0, 0, 0, 255) : RGBA8(255, 255, 255, 255), lang_tr("REPLAY"));
    ui_text_box("12fonttest", x + 89, y + 2, 140, 18, 'l', MP_HOT, lang_tr("Request Replay"));
}

/* The race's start when every driver is ready (~MP Ready Start, net_ready.c): on the monitor's pages while the start
   waits, a band with how many drivers are ready and the time left, and this machine's driver's READY button (lit green
   once he is, pressed again to take it back); a spectator sees the band without the button. The chat box says once
   what the band means (net_ready.c own_frame). The band never hides one of the game's controls or texts: it takes the
   first free place from the page's top (ready_band_place), on the game's pages the title bar's middle, between the
   track's name and LEAVE TRACK; a press on its button is its own, never the page's (main.c menus_boxes), and a press
   anywhere else never reaches the button. */
typedef struct ReadyBand {
    int x, y, w, h; /* the band, in the menus' space */
    int bx, bw;     /* its READY button's left and width (bw 0: none, a spectator) */
    int own;        /* this machine's driver ready */
    char line[96];
} ReadyBand;

enum { RB_H = 19, RB_PAD = 4, RB_GAP = 6, RB_MARGIN = 2, RB_SPANS = 256 };

static int ready_page(void) {
    const Page *pg = nav_page();
    return pg && (strncmp(pg->name, "MONITOR", 7) == 0 || strncmp(pg->name, "MPCLIENTGRID", 12) == 0 ||
                  strncmp(pg->name, "MPHOSTGRID", 10) == 0);
}

/* What the band must not cover: every gizmo of the layer and the page but the pictures (the pages' decoration) and the
   tooltip gizmo (the port draws its help line itself, at the screen's foot), hidden ones too (a button shown later
   keeps its place), and the layer's navbar. */
static int band_keeps_clear(const Gizmo *g) {
    return !str_eq(g->kind, "GENERIC_STATIC_PICTURE") && !str_eq(g->kind, "GENERIC_TOOLTIPGIZMO");
}

static int span_cmp(const void *a, const void *b) {
    return ((const int *)a)[0] - ((const int *)b)[0];
}

/* The widest free stretch of the row [y, y + RB_H) across the menus' width: its left in *x0 and its width returned. */
static int band_row_free(const Layer *layer, const Page *page, int y, int *x0) {
    int spans[RB_SPANS][2], n = 0, k, at = RB_MARGIN, best = 0;
    const Gizmo *lists[2] = {layer->gizmos, page ? page->gizmos : 0};
    int counts[2] = {layer->gizmo_count, page ? page->gizmo_count : 0};
    for (k = 0; k < 2; k++) {
        int i;
        for (i = 0; i < counts[k] && n < RB_SPANS; i++) {
            const Gizmo *g = &lists[k][i];
            int w, h;
            if (!band_keeps_clear(g)) continue;
            gizmo_box(g, &w, &h);
            if (w <= 0 || h <= 0 || g->y >= y + RB_H + RB_MARGIN || g->y + h + RB_MARGIN <= y) continue;
            spans[n][0] = g->x - RB_MARGIN;
            spans[n++][1] = g->x + w + RB_MARGIN;
        }
    }
    if (layer->has_navbar && n < RB_SPANS && layer->navbar.y < y + RB_H + RB_MARGIN &&
        layer->navbar.y + layer->navbar.h + RB_MARGIN > y) {
        spans[n][0] = layer->navbar.x - RB_MARGIN;
        spans[n++][1] = layer->navbar.x + layer->navbar.w + RB_MARGIN;
    }
    if (n >= RB_SPANS) return 0; /* (more than the list holds: the row taken as full) */
    qsort(spans, (size_t)n, sizeof(spans[0]), span_cmp);
    for (k = 0; k <= n; k++) {
        int end = k < n ? spans[k][0] : 800 - RB_MARGIN;
        if (end - at > best) best = end - at, *x0 = at;
        if (k < n && spans[k][1] > at) at = spans[k][1];
    }
    return best;
}

/* The band of this frame: 1 when it is shown, its text, its size and its place (the first row from the top whose free
   stretch holds it, centred in that stretch). */
static int ready_band_place(ReadyBand *b) {
    NetReadyView v;
    const Layer *layer = nav_layer();
    char widest[96];
    int need, y, s;
    if (!layer || !ready_page() || !net_ready_view(&v) || v.state != NET_START_WAIT) return 0;
    s = (int)(v.go_in + 0.999f);
    /* (its width measured with the counted drivers ready and the whole countdown left, the most it shows: the band keeps
       its place and size while the time runs down) */
    if (v.counted > 0 && v.ready == v.counted) {
        snprintf(b->line, sizeof(b->line), port_tr("To the grid in %d s"), s);
        snprintf(widest, sizeof(widest), port_tr("To the grid in %d s"), v.countdown);
    } else {
        snprintf(b->line, sizeof(b->line), port_tr("%d/%d ready, %d s left"), v.ready, v.counted, s);
        snprintf(widest, sizeof(widest), port_tr("%d/%d ready, %d s left"), v.counted, v.counted, v.countdown);
    }
    b->own = v.own > 0;
    b->bw = 0;
    if (v.own >= 0) {
        b->bw = (int)ui_text_width("12fonttest", port_tr("READY")) + 16;
        if (b->bw < 56) b->bw = 56;
    }
    need = RB_PAD + (b->bw ? b->bw + RB_GAP : 0) + (int)ui_text_width("12fonttest", widest) + 1 + RB_PAD;
    for (y = 0; y + RB_H <= 600; y++) {
        int x0 = 0, free_w = band_row_free(layer, nav_page(), y, &x0);
        if (free_w < need) continue;
        b->x = x0 + (free_w - need) / 2;
        b->y = y;
        b->w = need;
        b->h = RB_H;
        b->bx = b->x + RB_PAD;
        return 1;
    }
    return 0;
}

int ready_start_band_press(int cx, int cy) {
    ReadyBand b;
    if (!ready_band_place(&b) || !b.bw || !point_in_rect(cx, cy, b.bx, b.y + 1, b.bw, b.h - 2)) return 0;
    net_ready_set(!b.own);
    return 1;
}

void ready_start_band(int cx, int cy) {
    static int logged[5] = {-1};
    ReadyBand b;
    int hot, lit, tx;
    unsigned fill;
    if (!ready_band_place(&b)) return;
    if (g_auto.on &&
        (b.x != logged[0] || b.y != logged[1] || b.w != logged[2] || b.bw != logged[3] || (b.bw && b.own) != logged[4])) {
        /* (test: where the band stands, for the clicks of a test's window.txt) */
        char line[200];
        logged[0] = b.x, logged[1] = b.y, logged[2] = b.w, logged[3] = b.bw, logged[4] = b.bw && b.own;
        snprintf(line, sizeof(line), "ready band: page %s, band %d,%d %dx%d, READY button %d,%d %dx%d%s", nav_page()->name,
                 b.x, b.y, b.w, b.h, b.bx, b.y + 1, b.bw, b.h - 2, b.bw ? (b.own ? ", lit" : "") : " (none: a spectator)");
        log_line(line);
    }
    ui_rect(b.x, b.y, b.w, b.h, RGBA8(0, 0, 0, 235));
    tx = b.x + RB_PAD;
    if (b.bw) {
        hot = point_in_rect(cx, cy, b.bx, b.y + 1, b.bw, b.h - 2);
        lit = b.own;
        /* (a toggle: lit green while this driver is ready, pressed again he is not; under the pointer a brighter green
           once lit, orange before: the press seen at once) */
        if (lit) fill = hot ? RGBA8(60, 165, 70, 255) : RGBA8(40, 120, 50, 255);
        else fill = hot ? MP_HOT : MP_IDLE;
        ui_rect(b.bx, b.y + 1, b.bw, b.h - 2, fill);
        ui_text_box("12fonttest", b.bx, b.y + 1, b.bw, b.h - 2, 'c', hot && !lit ? RGBA8(0, 0, 0, 255) : RGBA8(255, 255, 255, 255),
                    port_tr("READY"));
        tx = b.bx + b.bw + RB_GAP;
    }
    ui_text_box("12fonttest", tx, b.y, b.x + b.w - RB_PAD - tx, b.h, 'l', MP_HOT, b.line);
}

/* The server list's page: the list server asked while it shows, its line on the Internet list under the list's status;
   at the line's right end, the AI of the server picked as it says it (docs/MULTIPLAYER.md, "The AI the server
   chooses"). */
void mplobby_line(void) {
    char line[200];
    int note, ai;
    if (!nav_page() || strncmp(nav_page()->name, "MPLOBBY", 7) != 0) return;
    net_list_watch();
    note = net_list_note(line, sizeof(line));
    /* (not over a download's band, dlbox_draw) */
    ai = netdl_client_progress(0, 0, 0) ? -1 : net_list_ai(apps_mp_picked());
    if (!note && ai < 0) return;
    ui_rect(0, 577, 800, 23, RGBA8(0, 0, 0, 170));
    if (note) ui_text_box("12fonttest", 8, 577, 784, 23, 'l', RGBA8(200, 200, 200, 255), line);
    if (ai >= 0) {
        ui_text_box("12fonttest", 8, 577, 784, 23, 'r', MP_HOT, port_tr(ai ? "AI: on the player's physics" : "AI: original"));
    }
}

/* Test words "mpjoin=ADDR" / "mpjoin=lan" (with "mplan"): the join from the menus, as LOAD GAME on the list
   (spec_multijoueur 3.5): the request, then the server's series, track and session for the run, the track loaded with
   the car of the profile (or "veh="); stage 10 waits for the answer. 1 when the track is to load, -1 failed, 0 waiting. */
static int g_mp_t0;
static uint64_t g_mp_list_t0;
/* "mpleavetrack=T" (test, the user's trial): the player leaves the session at its clock T as the main menu's button
   does; with "mpthenlist" the JOIN tab follows, LOAD GAME on the first row of the list (k_mpselfjoin). */
float g_mpleavetrack = -1.0f, g_mpownlist = -1.0f;
int g_mpthenlist, g_mpthenlist_on; /* (on: the session lost, the list's join is this run's from now) */
UsedCarsTest g_mpu;
/* "mpreturns=N,G" (test, a driver's returns in a row; it arms mpleavetrack and mpthenlist itself): G s after each
   arrival in the session he leaves it, opens the JOIN tab, waits for the server's row (a player reads it: 1 s), and
   presses LOAD GAME, CLIENT TEAM SELECT's LOAD CIRCUIT then; a join that failed (JOIN FAILURE PAGE) tried again from
   the main menu, as the author did; N leaves in all. g_mpret_st: 0 none, 1 the JOIN tab to open, 2 the row awaited, 3
   joining. */
int g_mpreturns, g_mpreturn_n, g_mpreturn_in, g_mpret_st;
float g_mpleave_gap;
/* "mpboxtest" (with "page=MPLOBBY,JOIN+FAILURE+PAGE"): each page change logged; JOIN FAILURE PAGE opened again 2 s after
   the list shows, so that a window.txt closes it by each way in turn (~MP Box Keys). */
int g_mpboxtest;
int mpjoin_frame(int frame) {
    char why[128];
    const char *addr = net_test_join();
    int st;
    if (frame == 0) {
        char dir[PATH_CAP];
        net_profile_dir(dir, sizeof(dir));
        net_options_load(dir);
        if (net_test_lan()) net_lan_search();
        if (net_test_list()) {
            net_bookmarks_load(dir);
            net_list_refresh();
        }
        g_mp_t0 = 0;
        g_mp_list_t0 = thread_now_us();
    }
    g_mp_t0++;
    if (net_role() == NET_ROLE_NONE && net_join_state(0, 0) == NET_JOIN_IDLE) {
        if (net_test_list()) net_list_watch(); /* (no page shows the list: this run is its reader) */
        if (strncmp(addr, "list", 4) == 0 && (addr[4] == 0 || addr[4] == ':')) {
            /* "mpjoin=list" (with "mplist"): the first server of this version the list shows, within 90 s; "mpjoin=list:NAME"
               the one of that name ('_' for a space) */
            int i;
            for (i = 0; i < net_list_count(); i++) {
                NetServerInfo si;
                char a[64];
                if (!net_list_entry(i, &si, a, sizeof(a), 0) || strcmp(si.build, "another version") == 0) continue;
                /* (a row still connecting is not clicked: a player clicks the server he sees answer) */
                if (net_list_pending(i)) continue;
                if (addr[4] == ':' && strcmp(si.name, addr + 5) != 0) continue;
                {
                    /* "mpjoinwait=S": the click S s after the list showed the server (a player's own time to read it) */
                    static uint64_t seen_us;
                    if (!seen_us) seen_us = thread_now_us();
                    if ((double)(thread_now_us() - seen_us) * 1e-6 < net_test_join_wait()) return 0;
                }
                {
                    char line[160];
                    snprintf(line, sizeof(line), "mpjoin: the list shows \"%s\" at %s (%.1f s after it opened), joining it", si.name, a,
                             (double)(thread_now_us() - g_mp_list_t0) * 1e-6);
                    log_line(line);
                }
                net_join_start(a);
                return 0;
            }
            if (thread_now_us() - g_mp_list_t0 > 90000000ull) {
                log_line("mpjoin: the list showed no server in 90 s");
                return -1;
            }
            return 0;
        }
        if (strcmp(addr, "lan") == 0) {
            char a[64];
            if (net_list_count() > 0 && net_list_entry(0, 0, a, sizeof(a), 0)) {
                char line[128];
                snprintf(line, sizeof(line), "mpjoin: the LAN search found %s, joining it", a);
                log_line(line);
                net_join_start(a);
            } else if (g_mp_t0 > 600) {
                log_line("mpjoin: the LAN search found no server");
                return -1;
            }
            return 0;
        }
        net_join_start(addr);
        return 0;
    }
    st = net_join_state(why, sizeof(why));
    if (st == NET_JOIN_FAILED) {
        char line[160];
        snprintf(line, sizeof(line), "mpjoin: JOIN FAILURE PAGE: %s", why);
        log_line(line);
        return -1;
    }
    if (st == NET_JOIN_ACCEPTED && net_server() && dl_pending()) return 0;
    if (st == NET_JOIN_ACCEPTED && net_server() && dl_refused(why, sizeof(why))) {
        char line[200];
        snprintf(line, sizeof(line), "mpjoin: JOIN FAILURE PAGE: %s", why);
        log_line(line);
        return -1;
    }
    if (st == NET_JOIN_ACCEPTED && net_server()) {
        const NetServerInfo *si = net_server();
        char line[200];
        int ok_s, ok_t;
        dl_session();
        ok_s = apps_test_series(si->rfm);
        apps_test_game_mode(GAME_MODE_GRANDPRIX);
        ok_t = apps_net_pick_track(si->track);
        snprintf(line, sizeof(line), "mpjoin: the server's series %s %s, track %s %s, session %d", si->rfm, ok_s ? "opened" : "NOT FOUND",
                 si->track, ok_t ? "picked" : "NOT FOUND", si->session);
        log_line(line);
        if (g_mpjoin_veh[0]) {
            /* "veh=": this client's choice in the server's series (CLIENT TEAM SELECT). */
            snprintf(line, sizeof(line), "mpjoin: the car %s %s", g_mpjoin_veh, apps_test_vehicle(g_mpjoin_veh) ? "picked" : "not found in the series");
            log_line(line);
            {
                /* (where the session reads it: a server's copy when this machine's archive of its name differs) */
                char src[PATH_CAP + 160], l2[PATH_CAP + 200];
                if (apps_test_vehicle_source(g_mpjoin_veh, src, sizeof(src))) {
                    snprintf(l2, sizeof(l2), "mpjoin: the car's VEH read from %s", src);
                    log_line(l2);
                }
            }
        }
        if (!ok_t) {
            /* "Cannot find the current track (or rFm mismatch)" (spec_multijoueur 3.5): the client leaves. */
            net_close("Cannot find the current track (or rFm mismatch)");
            return -1;
        }
        return 1;
    }
    return 0;
}
