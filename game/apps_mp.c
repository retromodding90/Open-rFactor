/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's pages (spec_multijoueur 3.2-3.5; net.h): the session's chat box, the used cars, the session's
   archives, the folders of Mods offline only, the join and the team select, the qualifying's grid, the multiplayer's
   and the session's buttons. */

#include "apps.h"

#include "ai.h"
#include "apps_internal.h"
#include "career.h"
#include "common.h"
#include "content.h"
#include "glview.h"
#include "lang.h"
#include "modfs.h"
#include "net.h"
#include "plat.h"
#include "port.h"
#include "porttext.h"
#include "race.h"
#include "rfm.h"
#include "settings.h"
#include "spin.h"
#include "srvcopy.h"
#include "textinput.h"
#include "track.h"
#include "ui.h"
#include "weather.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

/* "mpusedskip" (test): LOAD CIRCUIT not refused for a car in use (the server's own refusal tried, two drivers at once). */
static int g_mp_used_skip;

/* The folders of Mods offline only (apps_mods_online): the series in use offline when the multiplayer took them away,
   the series only in a folder no server can run. */
static char g_offline_rfm[64];

ChatLine *g_chat;
int g_chat_count, g_chat_cap;
int g_chat_auto = 1;
int g_chat_pick = -1; /* the row chosen, -1 the last */
static unsigned g_chat_gen;

void apps_chat_add(const char *line, unsigned argb) {
    if (!line || !line[0]) return;
    if (g_chat_count == g_chat_cap) {
        g_chat_cap = g_chat_cap ? g_chat_cap * 2 : 64;
        g_chat = xrealloc(g_chat, (size_t)g_chat_cap * sizeof(ChatLine));
    }
    str_copy(g_chat[g_chat_count].text, sizeof(g_chat[0].text), line);
    g_chat[g_chat_count].color = argb;
    g_chat_count++;
    g_chat_pick = -1;
    g_chat_gen++;
    /* Autoscroll: the last row shown (with the flag); without it, the first row shown stays. */
    if (g_chat_auto) g_refill[LIST_CHAT] = 1;
}

/* A row of the chat with its colour (the game's ARGB into the port's). */
static void chat_row(const char *text, unsigned argb) {
    Row *row = push_row(text, ROW_LEAF, 0, g_row_count);
    if (row && argb) row->color = RGBA8((argb >> 16) & 255, (argb >> 8) & 255, argb & 255, (argb >> 24) & 255);
}

/* A line wrapped as the game's chat box does: while what is left is wider than the box, a piece of it (255 characters
   at most) loses characters from its end, on the first pieces up to and with a space (a word at a time), until it fits;
   a piece left empty (one word wider than the box) makes the rest break at any character; the spaces after a piece are
   skipped. */
void chat_wrap(const char *font, int width, const char *text, unsigned argb) {
    char buf[700], piece[256];
    const char *p = buf;
    int words = 1;
    str_copy(buf, sizeof(buf), text);
    while (*p && ui_text_width(font, p) > (float)width) {
        size_t n = strlen(p) < 255 ? strlen(p) : 255;
        memcpy(piece, p, n);
        piece[n] = 0;
        while (piece[0] && ui_text_width(font, piece) > (float)width) {
            size_t m = strlen(piece);
            int stop = 0;
            while (!stop && m > 0) {
                char c = piece[m - 1];
                piece[--m] = 0;
                if (c == ' ' || !words) stop = 1;
            }
        }
        if (!piece[0]) {
            if (!words) {
                /* Narrower than one character: that character alone (the game would stop there). */
                piece[0] = *p;
                piece[1] = 0;
            }
            words = 0;
        }
        if (piece[0]) chat_row(piece, argb);
        p += strlen(piece);
        while (*p == ' ') p++;
    }
    if (*p) chat_row(p, argb);
}

/* The chat box's text at Enter (TEXTINPUT_MULTI_CHATINPUT): first the career's three words, then the line sent to the
   chat, which outside a network only Autocalibrate AI Mode's learning takes (race_chat_typed). */
static int has_word_ci(const char *text, const char *word) {
    size_t n = strlen(word), i;
    for (i = 0; text[i]; i++) {
        if (strncasecmp(text + i, word, n) == 0) return 1;
    }
    return 0;
}

/* The career's three words (compared letter by letter, the whole text): ISI_SKIDMORE adds a third of the credits plus 5
   (at least 1), ISI_SKENDERBEU a quarter of the experience plus 10 (at least 1), ISI_BABYFACTORY 2 000 000 000 of both
   (each held to the largest integer) and buys every vehicle of the mod whose classes name neither AI_ONLY nor PACECAR
   (without case; the career's purchase). 1 when the text was one. */
static int chat_cheat(const char *t) {
    int k;
    if (str_eq(t, "ISI_SKIDMORE")) {
        int n = g_career.money / 3 + 5;
        career_add_money(&g_career, n < 1 ? 1 : n);
    } else if (str_eq(t, "ISI_SKENDERBEU")) {
        int n = g_career.experience / 4 + 10;
        career_add_exp(&g_career, n < 1 ? 1 : n);
    } else if (str_eq(t, "ISI_BABYFACTORY")) {
        char msg[96];
        career_add_money(&g_career, 2000000000);
        career_add_exp(&g_career, 2000000000);
        for (k = 0; g_cat && k < g_cat->vehicle_count; k++) {
            const CatalogItem *c = &g_cat->vehicles[k];
            if (has_word_ci(c->classes, "AI_ONLY") || has_word_ci(c->classes, "PACECAR") || !deal_for(c)) continue;
            career_buy_vehicle(&g_career, deal_for(c), msg, sizeof(msg));
        }
    } else {
        return 0;
    }
    g_career_gen++;
    return 1;
}

int text_enter(const char *kind, const char *text) {
    int cheat;
    if (!str_eq(kind, "TEXTINPUT_MULTI_CHATINPUT")) return 0;
    cheat = chat_cheat(text);
    (void)cheat; /* the game sends a word too while learning; with a network only when it is no word */
    if (text[0]) race_chat_typed(text);
    return 1;
}

int team_owned(int row) {
    int first, end, i;
    if (!content_team_range(g_cat, row, &first, &end)) {
        return 0;
    }
    for (i = first; i < end; i++) {
        if (career_owned(&g_career, g_cat->vehicles[g_cat->visible[i]].path)) {
            return 1;
        }
    }
    return 0;
}

/* ~MP Used Cars (protocol 19; docs/MULTIPLAYER.md, "The cars in use"): on CLIENT TEAM SELECT, a car of the joined
   server's series that another driver has there (his name in name), from the cars in use its server says. */
int mp_used(const CatalogItem *c, char *name, size_t cap) {
    const char *b, *p;
    if (!g_mp_team || !c || !c->path) return 0;
    for (b = p = c->path; *p; p++) {
        if (*p == '/' || *p == '\\') b = p + 1;
    }
    return net_used_car(b, name, cap);
}

/* The refusal of a car in use, on the page's message line (the game's line of its refusals, APP_TEXTVALUE_GAMEMESSAGE). */
void mp_used_message(const char *name) {
    if (name && name[0]) snprintf(g_msg, sizeof(g_msg), port_tr("%s drives this vehicle on this server: choose another one."), name);
    else str_copy(g_msg, sizeof(g_msg), port_tr("This vehicle is already in use on this server: choose another one."));
}

/* A team row whose every car is another driver's (its first free car otherwise, -1 none). */
int mp_used_free(int row) {
    int first, end, k;
    if (!g_mp_team || !content_team_range(g_cat, row, &first, &end)) return 0;
    for (k = first; k < end; k++) {
        if (!mp_used(&g_cat->vehicles[g_cat->visible[k]], 0, 0)) return k - first;
    }
    return -1;
}

/* ---- the multiplayer session's archives (modfs.h modfs_session; docs/MULTIPLAYER.md, "Same name, other content") ---- */

static int g_net_sess;

void apps_net_session(const char *paths, size_t each, int n, const struct ModfsView *views, int nviews, int remount) {
    const char *p[MODFS_SESSION_MAX] = {0};
    ModfsChange c;
    int k, r;
    if (n < 0) n = 0;
    if (n > MODFS_SESSION_MAX) n = MODFS_SESSION_MAX;
    for (k = 0; k < n; k++) p[k] = paths + (size_t)k * each;
    /* (a model being made on its own thread reads the archives mounted now: made first, spin.h) */
    spin_bodies_settle();
    r = modfs_session(p, n, views, nviews, apps_log, &c);
    g_net_sess = n > 0;
    /* the servers' copies this session reads: their last read now, in use until it ends (srvcopy.h) */
    srvcopy_session(g_game_root, p, n, net_server() ? net_server()->name : "", apps_log);
    if (r < 0 || remount)
        lists_reload_ex(n ? "netdl: the session's archives mounted, the lists read again" : "netdl: the session over, the archives mounted again, the lists read again", 1);
    else if (r > 0)
        lists_reload_ex(n ? "netdl: the session's archives read first, the lists read again" : "netdl: the session over, the lists read again", 0);
}

int apps_net_session_on(void) {
    return g_net_sess;
}

int apps_net_pick_track(const char *gdb_stem) {
    size_t len = gdb_stem ? strlen(gdb_stem) : 0;
    int i, best = -1;
    if (!g_cat || !len) return 0;
    for (i = 0; i < g_cat->visible_track_count; i++) {
        const CatalogItem *t = &g_cat->tracks[g_cat->visible_tracks[i]];
        const char *b = t->path, *c, *dot;
        for (c = t->path; *c; c++)
            if (*c == '/' || *c == '\\') b = c + 1;
        dot = strrchr(b, '.');
        if ((dot ? (size_t)(dot - b) : strlen(b)) != len || strncasecmp(b, gdb_stem, len) != 0) continue;
        if (best < 0) best = i;
        if (modfs_session_has(t->path)) {
            best = i;
            break;
        }
    }
    if (best < 0) return 0;
    g_cat->track_pick = best;
    return 1;
}

/* ---- the folders of Mods, offline only (modfs.h modfs_set_folders; docs/MODS.md, "A mod as a folder (for modders)") ---- */

/* The user's decision: the multiplayer (its pages, a server, a client, the dedicated server) reads the archives of Mods
   only, a folder of Mods (a mod being edited) offline only. g_offline_rfm: the series in use offline when the
   multiplayer took the folders away, opened again when they come back; g_folder_rfm: that series (or the profile's at
   the start of a dedicated server) was only in a folder: no server can run it (the message, and the creation page's
   LOAD CIRCUIT refused until the player chooses another series). (g_offline_rfm, g_folder_rfm: above save_choice) */
static const char *folder_message(void) {
    return port_tr("This mod is a folder: Repack it on the Mods page to play online.");
}

/* The series file was not found (the folders left out): 1 when a folder of Mods has it (the log says which). */
int series_in_folder(const char *file) {
    char folder[256], line[400];
    if (!file || !file[0] || modfs_folders() || !modfs_folder_has(g_game_root, file, folder, sizeof(folder))) return 0;
    snprintf(line, sizeof(line),
             "mods: the series %s is only in the folder Mods/%s/ (a mod being edited, offline): no server can run it; repack it "
             "(Open-rFactor.exe's Mods page) to play it online",
             file, folder);
    apps_log(line);
    str_copy(g_folder_rfm, sizeof(g_folder_rfm), file);
    return 1;
}

const char *apps_mp_folder_series(void) {
    return g_folder_rfm;
}

int apps_mods_online(int online) {
    char file[64] = "";
    int index;
    if (!port_on(PORT_MOD_FOLDERS) || modfs_folders() == !online) return 0;
    modfs_set_folders(online ? 0 : 1);
    /* no folder in Mods at the last mount: the archives are the same, nothing to read again */
    if (!modfs_folder_count()) return 0;
    if (apps_rfm()) str_copy(file, sizeof(file), apps_rfm()->file);
    if (online) {
        str_copy(g_offline_rfm, sizeof(g_offline_rfm), file);
        g_folder_rfm[0] = 0;
        lists_reload("mods: online: the lists read again without the folders of Mods (the multiplayer reads the archives only)");
        if (g_rfm < 0 && series_in_folder(file)) {
            /* the series of the profile stays its choice (Game Description, not written): another one meanwhile */
            index = rfm_find(&g_rfms, "SRGrandPrix05.rfm");
            if (index < 0 && g_rfms.count > 0) index = 0;
            if (index >= 0) open_mod(index);
            apps_set_message(folder_message());
        }
    } else {
        lists_reload("mods: offline: the lists read again with the folders of Mods");
        if (g_offline_rfm[0] && g_folder_rfm[0]) {
            /* the player's series offline back, unless he chose another one meanwhile (g_folder_rfm cleared) */
            index = rfm_find(&g_rfms, g_offline_rfm);
            if (index >= 0 && index != g_rfm) open_mod(index);
        }
        g_offline_rfm[0] = 0;
        g_folder_rfm[0] = 0;
    }
    return 1;
}

int apps_net_vehicle_path(const char *veh_file, char *out, size_t cap) {
    const CatalogItem *car = vehicle_named(veh_file ? veh_file : "");
    if (!car || !out || !cap) return 0;
    str_copy(out, cap, car->path);
    return 1;
}

/* The player's car's VEH file name and the upgrade code of its installed levels (the ready message). */
const char *apps_net_vehicle_file(void) {
    const char *p = apps_vehicle_path(), *b = p, *c;
    for (c = p; c && *c; c++) {
        if (*c == '/' || *c == '\\') b = c + 1;
    }
    return b ? b : "";
}

/* The current series' rFm file name, "" none. */
const char *apps_net_rfm_file(void) {
    const Rfm *r = apps_rfm();
    const char *p = r ? r->path : "", *b = p, *c;
    for (c = p; *c; c++) {
        if (*c == '/' || *c == '\\') b = c + 1;
    }
    return b;
}

/* ---- the multiplayer's pages (spec_multijoueur 3.2-3.5; net.h) ---- */

/* The server list's row picked; LOAD CIRCUIT of the rules page (the server opens once its track is loaded, main.c);
   LOAD GAME (the join's answer awaited, main.c). */

int apps_mp_take_host(void) {
    int v = g_mp_host_pending;
    g_mp_host_pending = 0;
    return v;
}

int apps_mp_pick(int row) {
    if (row < 0 || row >= net_list_count()) return 0;
    g_mp_pick = row;
    /* protocol 19: its cars in use asked (a server with Unique Vehicle Check) */
    net_used_ask(row);
    return 1;
}

int apps_mp_picked(void) {
    return g_mp_pick;
}

void apps_mp_used_skip(int on) {
    g_mp_used_skip = on;
}

void apps_mp_join_begin(void) {
    g_mp_join_pending = 1;
}

int apps_mp_join_pending(int clear) {
    int v = g_mp_join_pending;
    if (clear) g_mp_join_pending = 0;
    return v;
}

static int mp_join_picked(const char *password) {
    NetServerInfo si;
    char addr[64];
    if (g_mp_pick < 0 || !net_list_entry(g_mp_pick, &si, addr, sizeof(addr), 0)) {
        str_copy(g_msg, sizeof(g_msg), "No server selected");
        return 0;
    }
    /* The password typed on MULTI CLIENT PASSWORD ENTRY: its answer to the server's cookie (net.c), never itself. */
    net_join_password(password);
    if (!net_join_start(addr)) return 0;
    g_mp_join_pending = 1;
    return 1;
}

/* The join accepted (main.c, the server's series opened, its track picked): CLIENT TEAM SELECT with the series'
   vehicles, or NO_PLAYER_CARS_PAGE without any (spec_multijoueur 3.5). 1 the team page is open. */
int apps_mp_team_select(void) {
    if (!g_cat || g_cat->vehicle_count <= 0) {
        nav_open("NO_PLAYER_CARS_PAGE");
        return 0;
    }
    g_mp_team = 1;
    nav_open("CLIENT TEAM SELECT");
    {
        /* ~MP Used Cars: the car of the profile another driver's on the server: said at once */
        char who[NET_NAME_MAX + 1];
        if (mp_used(content_selected_vehicle(g_cat), who, sizeof(who))) mp_used_message(who);
    }
    return 1;
}

void apps_mp_used_refused(void) {
    char who[NET_NAME_MAX + 1] = "";
    if (!mp_used(content_selected_vehicle(g_cat), who, sizeof(who))) who[0] = 0;
    mp_used_message(who);
}

/* Edit Grid (spec_multijoueur 8.4): the left pane filled with every car of the field in the vehicle list's order (its
   slots: the host's own car first), the right one emptied (at the page's entry). */
static void qual_fill(void) {
    int i, n = 0, s, k;
    for (k = 0; k < QUAL_N; k++) g_qual[0][k] = g_qual[1][k] = -2;
    if (!race_no_player()) g_qual[0][n++] = -1;
    for (s = 1; s < GAME_SLOTS && n < QUAL_N - 1; s++) {
        for (i = 0; i < ai_count(); i++) {
            if (ai_present(i) && ai_slot(i) == s) {
                g_qual[0][n++] = i;
                break;
            }
        }
    }
    g_qual_click_row = -1;
}

/* A double click's move: the row taken out of its pane, added at the other's end. */
void qual_move(int pane, int row) {
    int n, c, k;
    for (n = 0; n < QUAL_N && g_qual[pane][n] != -2; n++) {
    }
    if (row < 0 || row >= n) return;
    c = g_qual[pane][row];
    memmove(&g_qual[pane][row], &g_qual[pane][row + 1], sizeof(int) * (size_t)(QUAL_N - 1 - row));
    g_qual[pane][QUAL_N - 1] = -2;
    for (k = 0; k < QUAL_N - 1 && g_qual[!pane][k] != -2; k++) {
    }
    g_qual[!pane][k] = c;
}

/* Accept: only once the left pane is empty; each car of the right pane takes its place in it as its qualifying place,
   the race's grid (race_grid_set), and the server notes the edit (its "New client joined after qualifying positions
   were manually edited" warning). */
static int qual_enact(void) {
    int n;
    if (g_qual[0][0] != -2) return 0;
    for (n = 0; n < QUAL_N && g_qual[1][n] != -2; n++) {
    }
    if (n <= 0) return 0;
    race_grid_set(g_qual[1], n);
    net_grid_edited();
    return 1;
}

/* "mpeditgrid=T" (main.c): stage 0 the page opened as its button opens it (the warm-up only), every car double-clicked
   from the left pane's end; stage 1 Accept. The panes and the grid then, in text. 1 done. */
static int widget_shown(const char *kind) {
    static Gizmo g;
    memset(&g, 0, sizeof(g));
    str_copy(g.kind, sizeof(g.kind), kind);
    return apps_widget_state(&g) == WIDGET_SHOWN;
}

int apps_test_editgrid(char *out, size_t cap, int stage) {
    size_t at;
    int p, k;
    if (stage == 0) {
        if (!widget_shown("APP_BUTTON_GOTOMULTIPLAYERENACTQUALPOSITIONS")) {
            snprintf(out, cap, "mpeditgrid: Edit Grid greyed (session %d)", race_session_kind());
            return 0;
        }
        apps_button("APP_BUTTON_GOTOMULTIPLAYERENACTQUALPOSITIONS");
        nav_open("MP HOST MODIFY QUALIFICATION ORDER");
        for (;;) {
            for (k = 0; k < QUAL_N && g_qual[0][k] != -2; k++) {
            }
            if (k == 0) break;
            g_qual_click_row = -1;
            qual_move(0, k - 1);
        }
    } else {
        if (!widget_shown("APP_BUTTON_MULTIPLAYERENACTQUALPOSITIONS")) {
            snprintf(out, cap, "mpeditgrid: Accept greyed");
            return 0;
        }
        apps_button("APP_BUTTON_MULTIPLAYERENACTQUALPOSITIONS");
    }
    at = (size_t)snprintf(out, cap, "mpeditgrid: stage %d", stage);
    for (p = 0; p < 2; p++) {
        at += (size_t)snprintf(out + at, at < cap ? cap - at : 0, "%s", p ? "; right pane:" : "; left pane:");
        for (k = 0; k < QUAL_N && g_qual[p][k] != -2 && at < cap; k++) {
            char name[64], team[8], cls[8];
            if (g_qual[p][k] < 0) apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
            else ai_driver(g_qual[p][k], name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
            at += (size_t)snprintf(out + at, cap - at, " %s", name);
        }
    }
    if (stage == 1 && at < cap) {
        int id[GAME_SLOTS + 1], n = race_grid_order(id, GAME_SLOTS);
        at += (size_t)snprintf(out + at, cap - at, "; the race's grid now:");
        for (k = 0; k < n && at < cap; k++) {
            char name[64], team[8], cls[8];
            if (id[k] < 0) apps_driver(name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
            else ai_driver(id[k], name, sizeof(name), team, sizeof(team), cls, sizeof(cls));
            at += (size_t)snprintf(out + at, cap - at, " %d.%s", k + 1, name);
        }
    }
    return 1;
}

/* The multiplayer's buttons: 1 handled (-1: the OSC's actions skipped). */
int mp_button(const char *kind) {
    if (str_eq(kind, "APP_BUTTON_GOTOMULTIPLAYERENACTQUALPOSITIONS")) {
        qual_fill();
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYERENACTQUALPOSITIONS")) {
        if (!qual_enact()) return -1;
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_REFRESHGAMELIST")) {
        /* Refresh: the update of the list's type, the port's Internet list with the LAN. */
        g_mp_pick = -1;
        net_list_refresh();
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_REFRESHGAMELISTSTOP")) {
        net_list_stop();
        return 1;
    }
    {
        /* the list's columns (codes 0 to 4: name, ping, circuit, players, the series) */
        static const char *const sorts[5] = {"APP_BUTTON_MULTIPLAYER_SORT_BY_NAME", "APP_BUTTON_MULTIPLAYER_SORT_BY_PING",
                                             "APP_BUTTON_MULTIPLAYER_SORT_BY_CIRCUIT", "APP_BUTTON_MULTIPLAYER_SORT_BY_PLAYERS",
                                             "APP_BUTTON_MULTIPLAYER_SORT_BY_RFM"};
        int s;
        for (s = 0; s < 5; s++) {
            if (str_eq(kind, sorts[s])) {
                g_mp_pick = -1;
                net_list_sort(s, 1);
                return 1;
            }
        }
    }
    if (str_eq(kind, "APP_BUTTON_TESTFIREWALL")) {
        /* the network settings' Hosting Test, made by the port: another port node reaches the ports (net.c) */
        str_copy(g_msg, sizeof(g_msg), "Testing...");
        net_hosting_test();
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_ADDSERVER")) {
        /* MULTIPLAYER ADD SERVER's ACCEPT: the address typed asked for its information (MatcherAddServer). */
        net_add_server(textinput_text("TEXTINPUT_MULTI_HOST_IP_ADDRESS"));
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_JOIN")) {
        /* LOAD GAME (and MULTI CLIENT PASSWORD ENTRY's OK): a server that needs a password asks for it first. */
        NetServerInfo si;
        if (race_active() && net_role() != NET_ROLE_NONE) {
            /* A multiplayer session loaded: back to its monitor, as the game's JOIN tab does then (spec_multijoueur
               8.8.1); the session is left first to join another game. Never its server closed behind its players' backs
               (this machine's own server is not in the list). */
            apps_log("net: LOAD GAME with a multiplayer session loaded: back to its monitor (leave it first)");
            nav_open("MONITORPAGE");
            return -1;
        }
        if (g_mp_pick >= 0 && net_list_entry(g_mp_pick, &si, 0, 0, 0) && (si.bits & NET_SI_PASSWORD) &&
            !str_eq(nav_page() ? nav_page()->name : "", "MULTI CLIENT PASSWORD ENTRY")) {
            nav_open("MULTI CLIENT PASSWORD ENTRY");
            return -1;
        }
        mp_join_picked(textinput_text("TEXTINPUT_MULTIGAMEPASSWORD"));
        return -1;
    }
    if (strncmp(kind, "APP_BUTTON_MULTIPLAYER_CALL_VOTE_", 33) == 0 || str_eq(kind, "APP_BUTTON_MULTIPLAYER_VOTE_YES") ||
        str_eq(kind, "APP_BUTTON_MULTIPLAYER_VOTE_NO")) {
        /* VOTE_REMOTE_SERVER's calls and the monitors' VOTE YES / VOTE NO (spec_multijoueur 5.2.1): the game's /callvote
           and /vote sent to the server; BOOT and BAN name the driver picked in the grid. */
        net_vote_button(kind, g_grid_pick);
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_SEND_SETUP")) {
        /* The vote page's Setup (code 167): to the driver picked in the grid, else to everybody. */
        if (net_send_setup(g_grid_pick)) str_copy(g_msg, sizeof(g_msg), lang_tr("You sent a garage setup."));
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_REQUEST_REPLAY")) {
        /* The game's Request Replay (code 166): the server's replay asked (the download box follows). */
        net_request_replay();
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_BOOKMARK")) {
        /* The vote page's Bookmark: the server joined, into bookmarks.xml (spec_multijoueur 3.6). */
        if (net_bookmark_add()) str_copy(g_msg, sizeof(g_msg), lang_tr("Bookmark"));
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_TEAMDRIVER") && g_mp_team) {
        /* CLIENT TEAM SELECT's LOAD CIRCUIT: the server's track loaded with the vehicle chosen (main.c, then the ready
           message, spec_multijoueur 8.2). */
        char who[NET_NAME_MAX + 1];
        if (!g_mp_used_skip && mp_used(content_selected_vehicle(g_cat), who, sizeof(who))) {
            /* ~MP Used Cars: another driver's car on the server, refused here: no track loaded for the server's refusal */
            mp_used_message(who);
            apps_log("mpused: LOAD CIRCUIT refused: the car is in use on the server");
            return -1;
        }
        g_mp_team = 0;
        g_request = APPS_REQ_LOAD_TRACK;
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_SETTINGSOKBUTTON")) {
        /* The rules page's LOAD CIRCUIT (spec_multijoueur 3.4): the track loaded as the circuit page's LOAD CIRCUIT
           does, then the server opens on it ("Starting Session..."). The player's series only in a folder of Mods: no
           server (the multiplayer reads the archives only, apps_mods_online). */
        if (g_folder_rfm[0]) {
            char line[200];
            snprintf(line, sizeof(line), "mpcreate: LOAD CIRCUIT refused: the series %s is a folder of Mods (offline only)", g_folder_rfm);
            apps_log(line);
            apps_set_message(folder_message());
        } else if (content_selected_track(g_cat)) {
            plr_scene(content_selected_track(g_cat));
            g_mp_host_pending = 1;
            g_request = APPS_REQ_LOAD_TRACK;
        } else {
            str_copy(g_msg, sizeof(g_msg), "No circuit selected");
        }
        return 1;
    }
    return 0;
}

/* The monitor's session buttons (spec_menus_seance_options 2.6), active in single player as in the game: Boot (the
   chosen row's AI car leaves), Add AI ("Could not generate AI opponent with filter ..." when none can join), Restart
   Race, Restart Weekend. 1 when the button was one of them. */
int session_button(const char *kind) {
    /* In a multiplayer session only the server runs these (spec_multijoueur 3.6); its Boot of a client's car tells the
       client ("You have been booted", spec_multijoueur 5.3), its Add AI is announced to the clients. */
    if (net_role() == NET_ROLE_CLIENT && (str_eq(kind, "APP_BUTTON_MULTIPLAYER_KICK") || str_eq(kind, "APP_BUTTON_MULTIPLAYER_ADDAI") ||
                                          str_eq(kind, "APP_BUTTON_MULTIPLAYER_RESTART_RACE") || str_eq(kind, "APP_BUTTON_MULTIPLAYER_RESTART_EVENT"))) {
        /* step 5 (the port's): a client made administrator sends them to the server, sealed (net_admin_button) */
        if (net_admin_button(kind, g_grid_pick) && str_eq(kind, "APP_BUTTON_MULTIPLAYER_KICK")) {
            g_grid_pick = -2;
            g_lap_slot = -1;
        }
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_KICK")) {
        if (g_grid_pick >= 0 && !(net_role() == NET_ROLE_HOST && ai_remote(g_grid_pick) && net_boot_ai(g_grid_pick, ""))) race_boot(g_grid_pick);
        g_grid_pick = -2;
        g_lap_slot = -1;
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_ADDAI")) {
        /* the multiplayer's server says its own words (spec_multijoueur 3.9) */
        const char *filter = apps_opponent_filter();
        if (race_add_ai() >= 0) {
            net_field_changed();
        } else if (net_role() == NET_ROLE_HOST) {
            snprintf(g_msg, sizeof(g_msg), "Could not generate multiplayer AI opponent with filter \"%s\"", filter);
        } else {
            snprintf(g_msg, sizeof(g_msg), "Could not generate AI opponent with filter %s", filter);
        }
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_RESTART_RACE")) {
        race_restart_race();
        g_lap_slot = -1;
        return 1;
    }
    if (str_eq(kind, "APP_BUTTON_MULTIPLAYER_RESTART_EVENT")) {
        race_restart_weekend();
        g_lap_slot = -1;
        return 1;
    }
    return 0;
}

/* ---- the server's rules as the multiplayer's pages show them (spec_multijoueur 3.9) ---- */

/* The eleven aids of the client's RACE SETTINGS and of the list's check boxes, in the order of the server's allowed
   levels (net.c, NetServerInfo's aids): traction control, ABS, stability, shifting, clutch, invulnerability, opposite
   lock, steering help, braking help, spin recovery, auto pit lane. */
static const char *const k_view_aids[11] = {"THROTTLEASSIST", "ANTILOCKASSIST", "STABILITYASSIST", "SHIFTINGASSIST",
                                            "CLUTCHASSIST", "INVULNERABILITY", "OPPOSITELOCKASSIST", "STEERINGASSIST",
                                            "BRAKINGPOINTASSIST", "SPINASSIST", "PITLANEASSIST"};
static const char *const k_lobby_aids[11] = {"THROTTLECONTROL", "ANTILOCKBRAKES", "STABILITY",    "AUTOSHIFT",
                                             "AUTOCLUTCH",      "INVULNERABILITY", "OPPOSITELOCK", "STEERING",
                                             "BRAKINGPOINT",    "SPINRECOVERY",    "AUTOPIT"};

static int aid_of(const char *name, const char *const *names) {
    int k;
    for (k = 0; k < 11; k++) {
        if (str_eq(name, names[k])) return k;
    }
    return -1;
}

/* An allowed level's text: 0 "Disallowed"; 1 "Low Allowed" for traction control, ABS, stability, steering and braking
   help, "Up Allowed" for the shifting, else "Allowed"; 2 "Medium Allowed" for traction control and steering help, "Up
   or Down Only" for the shifting, else "Allowed"; more "Allowed". */
static const char *aid_level_text(int aid, int level) {
    if (level <= 0) return "Disallowed";
    if (level == 1 && (aid == 0 || aid == 1 || aid == 2 || aid == 7 || aid == 8)) return "Low Allowed";
    if (level == 1 && aid == 3) return "Up Allowed";
    if (level == 2 && (aid == 0 || aid == 7)) return "Medium Allowed";
    if (level == 2 && aid == 3) return "Up or Down Only";
    return "Allowed";
}

/* A rule of the series as the game's lookup finds it for these texts (spec_seances 2): the track's GDB, then the rFm's
   season, DefaultScoring and root. (race_start.c's scoring is the race's own: its files make the network identity.) */
static float series_rule(const char *key, float fallback) {
    float v = track_gdb_value(key, -1.0e30f);
    if (v > -1.0e29f) return v;
    return apps_rfm() ? rfm_rule(apps_rfm(), apps_season_name(), key, fallback, 0) : fallback;
}

/* The race's length: "%d laps" without a time, else the time ("%d mins" under an hour, "%.1f hours"), after "%d laps, "
   with laps too; each word through the dictionary. */
static void race_length_text(int minutes, int laps, char *out, size_t cap) {
    char time[48];
    if (minutes == 0) {
        snprintf(out, cap, "%d %s", laps, lang_tr("laps"));
        return;
    }
    if (minutes < 60) snprintf(time, sizeof(time), "%d %s", minutes, lang_tr("mins"));
    else snprintf(time, sizeof(time), "%.1f %s", (double)minutes * 0.016666668, lang_tr("hours"));
    if (laps != 0) snprintf(out, cap, "%d %s, %s", laps, lang_tr("laps"), time);
    else str_copy(out, cap, time);
}

/* The race's start: RaceStartingTime, -1 the series' RaceStart ("h:m"; none: "Track Default"), -3 "Random", -2 "Random
   Daytime", else the minutes in 12 hours with "AM" or "PM" through the dictionary. */
static void race_start_text(char *out, size_t cap) {
    int m = (int)settings_value("RaceStartingTime", 840), h, mm;
    char t[32];
    if (m == -1) {
        m = -4;
        if ((track_gdb_text("RaceStart", t, sizeof(t)) ||
             (apps_rfm() && rfm_session_start(apps_rfm(), apps_season_name(), 7, t, sizeof(t)))) &&
            sscanf(t, "%d:%d", &h, &mm) == 2)
            m = mm + 60 * h;
    }
    if (m == -3) {
        str_copy(out, cap, "Random");
    } else if (m == -2) {
        str_copy(out, cap, "Random Daytime");
    } else if (m >= 0) {
        h = m / 60;
        snprintf(out, cap, "%d:%02d %s", h == 0 ? 12 : h <= 12 ? h : h - 12, m % 60, lang_tr(h <= 11 ? "AM" : "PM"));
    } else {
        str_copy(out, cap, "Track Default");
    }
}

/* The start: Formation Lap, 3 the series' FormationAndStart (0 to 2, else standing): "Standing", "Formation/Standing",
   "Rolling", "?" otherwise (the port's fast rolling start, 4, among them, as the game's text has it). */
static const char *start_type_text(void) {
    int v = (int)settings_value("Formation Lap", 3);
    if (v == 3) {
        v = (int)series_rule("FormationAndStart", 0);
        if (v < 0 || v > 2) v = 0;
    }
    return v == 0 ? "Standing" : v == 1 ? "Formation/Standing" : v == 2 ? "Rolling" : "?";
}

/* The weather: the session's Weather mode (the server's on a client; the port's variable weather is the option's 4),
   outside a session the option. */
static const char *weather_text(void) {
    static const char *const k_mode[6] = {"Sunny",   "Overcast",         "Raining",
                                          "Monsoon", "Changing weather", "Selected Season"};
    int mode = (int)settings_value("Weather", 0);
    if (race_active()) {
        unsigned seed;
        double start;
        float scale;
        race_net_weather_setup(&seed, &mode, &start, &scale);
        if (mode == WEATHER_MODE_VARIABLE) mode = 4;
    }
    return mode >= 0 && mode < 6 ? k_mode[mode] : "...";
}

/* A multiplier (fuel, tyres): "Off" and "Normal" by its list, "X%d" from 2. */
static void multiplier_text(const char *key, char *out, size_t cap) {
    int v = (int)settings_value(key, 1);
    if (v == 0 || v == 1) str_copy(out, cap, v ? "Normal" : "Off");
    else snprintf(out, cap, "X%d", v);
}

/* The data rate: the flow measured from the server on a client, to the clients on the server (the port's modern network
   measures the line, ~MP Net Rate), "%d kbps"; nothing outside a session. */
static void data_rate_text(char *out, size_t cap) {
    double sent = 0, received = 0;
    if (net_role() == NET_ROLE_NONE) return;
    net_flow_rates(&sent, &received);
    snprintf(out, cap, "%d %s", (int)((net_role() == NET_ROLE_HOST ? sent : received) * 8.0 / 1000.0), lang_tr("kbps"));
}

void apps_mp_series_name(const char *rfm, char *out, size_t cap) {
    char file[NET_RFM_MAX + 8];
    size_t n = strlen(rfm);
    int i;
    if (n > 4 && strcasecmp(rfm + n - 4, ".rfm") == 0) str_copy(file, sizeof(file), rfm);
    else snprintf(file, sizeof(file), "%s.rfm", rfm);
    i = rfm_find(&g_rfms, file);
    if (i >= 0) {
        str_copy(out, cap, g_rfms.items[i].name);
        return;
    }
    str_copy(out, cap, file);
    n = strlen(out);
    if (n > 4) out[n - 4] = 0;
}

int apps_mp_setting_text(const char *kind, char *out, size_t cap) {
    static const char *const k_flags[3] = {"None", "Black Only", "Full"};
    static const char *const k_failures[4] = {"Off", "Normal", "Time Scaled", "Selected Season"};
    const NetServerInfo *si = net_server();
    const char *what;
    int aid, v;
    if (strncmp(kind, "APP_TEXTVALUE_MPSETTING_", 24) != 0) return 0;
    what = kind + 24;
    out[0] = 0;
    if ((aid = aid_of(what, k_view_aids)) >= 0) {
        if (si) str_copy(out, cap, aid_level_text(aid, si->aids[aid]));
    } else if (str_eq(what, "AIDRIVERSTRENGTH") || str_eq(what, "AIDRIVERAGGRESSION")) {
        str_copy(out, cap, "---");
    } else if (str_eq(what, "DAMAGEMULTIPLIER")) {
        snprintf(out, cap, "%d%%", (int)settings_value("Damage Multiplier", 50));
    } else if (str_eq(what, "FLAGRULES")) {
        v = (int)settings_value("Flag Rules", 2);
        str_copy(out, cap, k_flags[v < 0 ? 0 : v > 2 ? 2 : v]);
    } else if (str_eq(what, "FUELUSAGE")) {
        multiplier_text("Fuel Consumption Multiplier", out, cap);
    } else if (str_eq(what, "TYREWEAR")) {
        multiplier_text("Tire Wear Multiplier", out, cap);
    } else if (str_eq(what, "MECHANICALFAILURES")) {
        v = (int)settings_value("Failure Rate", 2);
        if (v >= 0 && v < 4) str_copy(out, cap, k_failures[v]);
    } else if (str_eq(what, "DATARATE")) {
        data_rate_text(out, cap);
    } else if (str_eq(what, "WEATHERCONDITION")) {
        str_copy(out, cap, weather_text());
    } else if (str_eq(what, "RACELENGTH")) {
        if (si) race_length_text(si->race_minutes, si->race_laps, out, cap);
    } else if (str_eq(what, "RACESTARTTYPE")) {
        str_copy(out, cap, start_type_text());
    } else if (str_eq(what, "RACESTARTTIME")) {
        race_start_text(out, cap);
    } else if (str_eq(what, "RACETIMESCALE")) {
        v = (int)settings_value("RaceTimeScale", 1);
        if (v == -1 || v == 0 || v == 1) str_copy(out, cap, v < 0 ? "Use Race %" : v ? "Normal" : "None");
        else snprintf(out, cap, "X%d", v);
    } else {
        return 0;
    }
    return 1;
}

int apps_mp_lobby_aid(const char *kind, int *on) {
    NetServerInfo si;
    int aid = -1, views;
    if (strncmp(kind, "APP_CHECKBOX_DRIVINGAID_", 24) == 0) aid = aid_of(kind + 24, k_lobby_aids);
    views = str_eq(kind, "APP_CHECKBOX_FREEDRIVINGVIEWS");
    if (aid < 0 && !views) return 0;
    if (!on) return 1;
    /* The server picked in the list: an aid it allows at any level, free views without a forced view, lit; none picked,
       none lit. */
    *on = 0;
    if (g_mp_pick >= 0 && net_list_entry(g_mp_pick, &si, 0, 0, 0)) *on = views ? si.forced_view == 0 : si.aids[aid] > 0;
    return 1;
}

/* ---- the multiplayer's test words of the pages (mpsay's, net_frame.c) ---- */

/* The page's gizmo of that kind, or its layer's (the monitor's grid), 0 without. */
static const Gizmo *page_gizmo(const char *kind) {
    const Page *pg = nav_page();
    const Layer *layer = nav_layer();
    int i;
    for (i = 0; pg && i < pg->gizmo_count; i++) {
        if (str_eq(pg->gizmos[i].kind, kind)) return &pg->gizmos[i];
    }
    for (i = 0; layer && i < layer->gizmo_count; i++) {
        if (str_eq(layer->gizmos[i].kind, kind)) return &layer->gizmos[i];
    }
    return 0;
}

/* The picture of the screen (<port dir>/mp_NAME.tga), then the page's buttons as they are drawn (shown, greyed,
   hidden) and its texts of the server's rules, in the log. */
static void test_page_shot(const char *name) {
    static const char *const k_state[3] = {"shown", "greyed", "hidden"};
    const Page *pg = nav_page();
    char path[PATH_CAP], line[PATH_CAP + 96], text[128];
    int i;
    snprintf(path, sizeof(path), "%s/mp_%s.tga", plat_port_dir(), name);
    glview_shot(path);
    snprintf(line, sizeof(line), "mptest: picture %s of page %s", path, pg ? pg->name : "?");
    apps_log(line);
    for (i = 0; pg && i < pg->gizmo_count; i++) {
        const Gizmo *g = &pg->gizmos[i];
        int state = apps_widget_state(g);
        if (strncmp(g->kind, "APP_BUTTON_", 11) == 0 && state >= 0 && state <= 2) {
            snprintf(line, sizeof(line), "mptest: %s %s", g->kind, k_state[state]);
            apps_log(line);
        } else if (apps_mp_setting_text(g->kind, text, sizeof(text))) {
            snprintf(line, sizeof(line), "mptest: %s \"%s\"", g->kind, text);
            apps_log(line);
        }
    }
}

int apps_mp_test_say(const char *text) {
    char arg[96], line[200], *c;
    if (strncmp(text, "#page:", 6) == 0) {
        /* (mpsay's '_' are spaces already: the pages' names have them) */
        snprintf(line, sizeof(line), "mptest: page %s %s", text + 6, nav_open(text + 6) ? "opened" : "not found");
        apps_log(line);
        return 1;
    }
    if (strncmp(text, "#row:", 5) != 0 && strncmp(text, "#shot:", 6) != 0) return 0;
    str_copy(arg, sizeof(arg), strchr(text, ':') + 1);
    for (c = arg; *c; c++) *c = *c == ' ' ? '_' : *c;
    if (text[1] == 's') {
        test_page_shot(arg);
    } else {
        const Gizmo *g;
        int row = 0, pressed;
        if ((c = strchr(arg, ':')) != 0) *c = 0, row = atoi(c + 1);
        g = page_gizmo(arg);
        pressed = g && apps_list_activate(g, g->w, g->h, row);
        snprintf(line, sizeof(line), "mptest: row %d of %s pressed: %s", row, arg, pressed ? "yes" : "no");
        apps_log(line);
    }
    return 1;
}
