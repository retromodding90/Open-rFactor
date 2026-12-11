/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The setups (spec_garage_moniteur 6): their folders and files, the setups from the network (spec_multijoueur 6.3)
   and FavoriteAndFixedSetups.gal, the favourite setups. */
#include "garage.h"

#include "common.h"
#include "fsutil.h"
#include "glview.h"
#include "lang.h"
#include "physics.h"
#include "plat.h"
#include "settings.h"
#include "ui.h"
#include "upfile.h"
#include "weather.h"

#include <math.h>
#include <stdarg.h>
#include <strings.h>

/* The machine's folders and files go through plat.h; the PC harness (PHYS_HARNESS) has no platform layer and takes
   the C library's. */
#ifndef PHYS_HARNESS
#define MAKE_DIR(p) plat_mkdir(p)
#elif defined(_WIN32)
#include <direct.h>
#define MAKE_DIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MAKE_DIR(p) mkdir(p, 0777)
#endif

#include "garage_internal.h"

char g_folders[FOLDERS_MAX][96];
/* The menus' answers (garage_set_sources) and the journal lines not yet taken (garage_take_log). */
const char *(*g_class_fn)(void);
int (*g_tracks_fn)(GarageTrack *out, int cap);
char g_log[4][240];
int g_log_n;

void garage_log(const char *fmt, ...) {
    va_list ap;
    if (g_log_n >= 4) return;
    va_start(ap, fmt);
    vsnprintf(g_log[g_log_n++], sizeof(g_log[0]), fmt, ap);
    va_end(ap);
}

static uint64_t now_us(void) {
#ifndef PHYS_HARNESS
    return thread_now_us();
#else
    return 0;
#endif
}
int g_folder_n, g_folder_pick = -1;
char g_garage_files[FILES_MAX][96];  /* file names */
static char g_rows[FILES_MAX][128];  /* row texts */
int g_garage_file_n, g_file_pick = -1;
static int g_relevant = -1;

/* The save dialog's name is the text of its box (textinput.c), typed with the Vita's keyboard; the PC harness keeps
   it here. */
#ifndef PHYS_HARNESS
#include "nav.h"
#include "textinput.h"
#define SAVE_BOX "TEXTINPUT_GARAGE_SAVEFILE"
const char *save_name(void) {
    return textinput_text(SAVE_BOX);
}
void set_save_name(const char *name) {
    textinput_set(SAVE_BOX, name);
}
#else
static char g_save_name[128];
const char *save_name(void) {
    return g_save_name;
}
void set_save_name(const char *name) {
    str_copy(g_save_name, sizeof(g_save_name), name);
}
#endif

int is_dir(const char *path) {
    char *names = 0;
    int n = dir_list(path, &names);
    free(names);
    return n >= 0;
}

void folders_scan(void) {
    char dir[PATH_CAP], *names = 0;
    const char *p;
    int n, i;
    g_folder_n = 0;
    settings_dir(dir, sizeof(dir));
    n = dir_list(dir, &names);
    for (i = 0, p = names; i < n && p && g_folder_n < FOLDERS_MAX; i++, p += strlen(p) + 1) {
        char sub[PATH_CAP];
        if (p[0] == '.') continue;
        join(sub, sizeof(sub), dir, p);
        if (!is_dir(sub)) continue;
        str_copy(g_folders[g_folder_n++], sizeof(g_folders[0]), p);
    }
    free(names);
    qsort(g_folders, (size_t)g_folder_n, sizeof(g_folders[0]), cmp_text_ci);
    if (g_folder_pick >= g_folder_n) g_folder_pick = -1;
}

int folder_find(const char *name) {
    int i;
    for (i = 0; i < g_folder_n; i++) {
        if (strcasecmp(g_folders[i], name) == 0) return i;
    }
    return -1;
}

static void copy_file(const char *from, const char *to) {
    uint8_t *data = 0;
    size_t size = 0;
    if (!read_file(from, &data, &size)) return;
#ifndef PHYS_HARNESS
    write_file(to, data, size);
#else
    {
        FILE *f = fopen(to, "wb");
        if (f) {
            fwrite(data, 1, size, f);
            fclose(f);
        }
    }
#endif
    free(data);
}

/* A setup file's name in a Settings folder: its name without ".svm" through the dictionary, ".svm" after. */
static void translated_svm(const char *name, char *out, size_t cap) {
    char base[PATH_CAP];
    size_t l = strlen(name);
    if (l >= 4 && strcasecmp(name + l - 4, ".svm") == 0) l -= 4;
    snprintf(base, sizeof(base), "%.*s", (int)l, name);
    snprintf(out, cap, "%s.svm", lang_tr(base));
}

/* The SettingsCopy files of a GDB (other than the current track's, read by trk_sync). */
static int gdb_copies(const char *gdb, char copy[][96], int cap) {
    uint8_t *data = 0;
    size_t size = 0;
    const char *p;
    char line[320];
    int n = 0;
    if (!read_file(gdb, &data, &size)) return 0;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    for (p = (const char *)data; *p && n < cap;) {
        char *eq;
        p = text_next_line(p, line, sizeof(line));
        cut_comment(line);
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (strcasecmp(trim(line), "SettingsCopy") == 0) str_copy(copy[n++], sizeof(copy[0]), trim(eq + 1));
    }
    free(data);
    return n;
}

/* The Settings folders at a track's load, after the vehicles are loaded: for every track of the mod's list, its folder
   (the key in title case, through the dictionary) is made when missing, and a folder just made receives the .svm files
   of the GDB's folder. The SettingsCopy files of the GDB (taken in UserData/, each under its name through the
   dictionary) come only when the player's Settings folder itself was just made, and, with Find Default Setup, for the
   current track: its first SettingsCopy becomes the favourite of the track and the player's vehicle classes when the
   .gal has none (copied then), and the others are copied only on a new Settings folder. */
void settings_folders(void) {
    static GarageTrack list[512];
    char dir[PATH_CAP], users[PATH_CAP];
    int n, i, made_base, made = 0, find_default;
    uint64_t t0;
    if (!g_userdir[0]) return;
    t0 = now_us();
    trk_sync();
    settings_dir(dir, sizeof(dir));
    made_base = MAKE_DIR(dir) == 0;
    snprintf(users, sizeof(users), "%s/UserData", user_root(g_garage_root));
    find_default = settings_value("Find Default Setup", 0) != 0;
    folders_scan();
    n = g_tracks_fn ? g_tracks_fn(list, (int)(sizeof(list) / sizeof(list[0]))) : 0;
    if (n <= 0 && g_trk.gdb[0]) {
        /* Without the menus (the harness): the current track alone. */
        list[0].gdb = g_trk.gdb;
        list[0].folder = g_trk.key;
        n = 1;
    }
    for (i = 0; i < n; i++) {
        char key[96], folder[96], sub[PATH_CAP], copy[8][96];
        int current = strcmp(list[i].gdb, g_trk.gdb) == 0, copies, k;
        if (list[i].folder && list[i].folder[0]) str_copy(key, sizeof(key), list[i].folder);
        else track_name(list[i].gdb, key, sizeof(key));
        folder_name(key, folder, sizeof(folder));
        join(sub, sizeof(sub), dir, folder);
        if (folder_find(folder) < 0 && MAKE_DIR(sub) == 0) {
            char gdb_dir[PATH_CAP], *names = 0;
            const char *p;
            int nn, j;
            made++;
            if (g_folder_n < FOLDERS_MAX) str_copy(g_folders[g_folder_n++], sizeof(g_folders[0]), folder);
            parent_of(list[i].gdb, gdb_dir, sizeof(gdb_dir));
            nn = dir_list(gdb_dir, &names);
            for (j = 0, p = names; j < nn && p; j++, p += strlen(p) + 1) {
                size_t l = strlen(p);
                char from[PATH_CAP], to[PATH_CAP], name[PATH_CAP];
                if (l < 4 || strcasecmp(p + l - 4, ".svm") != 0) continue;
                join(from, sizeof(from), gdb_dir, p);
                translated_svm(p, name, sizeof(name));
                join(to, sizeof(to), sub, name);
                copy_file(from, to);
            }
            free(names);
        }
        if (!made_base && !(find_default && current)) continue;
        if (current) {
            copies = g_trk.copies;
            for (k = 0; k < copies; k++) str_copy(copy[k], sizeof(copy[0]), g_trk.copy[k]);
        } else {
            copies = gdb_copies(list[i].gdb, copy, 8);
        }
        for (k = 0; k < copies; k++) {
            char from[PATH_CAP], to[PATH_CAP], name[PATH_CAP];
            join(from, sizeof(from), users, copy[k]);
            translated_svm(copy[k], name, sizeof(name));
            join(to, sizeof(to), sub, name);
            if (find_default && current && k == 0) {
                char file[PATH_CAP];
                gal_file(folder, name, file, sizeof(file));
                if (gal_set(file, key, 0) == 0) copy_file(from, to);
                if (!made_base) break;
            } else {
                copy_file(from, to);
            }
        }
    }
    if (made) folders_scan();
    garage_log("prof garage: Settings folders of %d tracks, %d made%s, %.2f ms", n, made, made_base ? " (Settings made)" : "",
               (double)(now_us() - t0) / 1000.0);
}

int garage_relevant_only(void) {
    if (g_relevant < 0) g_relevant = settings_value("Relevant Setups Only", 1) != 0;
    return g_relevant;
}

void garage_set_relevant_only(int on) {
    g_relevant = on != 0;
    files_scan();
}

/* Upgrade types of the car whose level differs from a file's UpgradeSetting=(a,b), decoded as the game decodes a code
   (each level held under its type's last; a type past the code's end at level 0). */
static int up_differs(unsigned a, unsigned b) {
    int levels[32], n = up_levels(levels, 32), i, bit = 0, diff = 0;
    unsigned long long code = ((unsigned long long)b << 32) | a;
    for (i = 0; i < g_up_n; i++) {
        int nb = upfile_code_bits(g_up_levels[i]), lv = 0, top = g_up_levels[i] - 1 > 0 ? g_up_levels[i] - 1 : 0;
        if (bit + nb <= 64) lv = (int)((code >> bit) & (unsigned long long)((1 << nb) - 1));
        if (lv > top) lv = top;
        if (lv != (i < n ? levels[i] : 0)) diff++;
        bit += nb;
    }
    return diff;
}

void files_scan(void) {
    char dir[PATH_CAP], *names = 0;
    const char *p;
    int n, i;
    g_garage_file_n = 0;
    if (g_folder_pick < 0 || g_folder_pick >= g_folder_n) return;
    settings_dir(dir, sizeof(dir));
    {
        char tmp[400];
        join(tmp, sizeof(tmp), dir, g_folders[g_folder_pick]);
        str_copy(dir, sizeof(dir), tmp);
    }
    n = dir_list(dir, &names);
    for (i = 0, p = names; i < n && p && g_garage_file_n < FILES_MAX; i++, p += strlen(p) + 1) {
        size_t l = strlen(p);
        if (l < 5 || strcasecmp(p + l - 4, ".svm") != 0 || l - 4 >= sizeof(g_garage_files[0])) continue;
        str_copy(g_garage_files[g_garage_file_n++], sizeof(g_garage_files[0]), p);
    }
    free(names);
    qsort(g_garage_files, (size_t)g_garage_file_n, sizeof(g_garage_files[0]), cmp_text_ci);
    {
        /* Each row: name, then [n] (upgrade types that differ, 1 to 9, + past) or N/A for another class, hidden
           with Relevant Setups Only (spec 6.5). */
        int out = 0;
        for (i = 0; i < g_garage_file_n; i++) {
            char path[PATH_CAP], first[256] = "", second[256] = "", name[96], cls[128] = "";
            uint8_t *data = 0;
            size_t size = 0;
            int same = 0, diff = 0;
            join(path, sizeof(path), dir, g_garage_files[i]);
            if (read_file(path, &data, &size)) {
                const char *q;
                data = xrealloc(data, size + 1);
                data[size] = 0;
                q = text_next_line((const char *)data, first, sizeof(first));
                text_next_line(q, second, sizeof(second));
                free(data);
            }
            if (starts_ci(first, "VehicleClassSetting=")) {
                const char *c = first + 20;
                char *e;
                if (*c == '"') c++;
                str_copy(cls, sizeof(cls), c);
                e = strchr(cls, '"');
                if (e) *e = 0;
                c = cls;
                if (starts_ci(c, "NO_AI")) c += 5;
                same = strcasecmp(c, g_veh_class) == 0;
            }
            if (starts_ci(second, "UpgradeSetting=")) {
                long a = 0, b = 0;
                sscanf(second + 15, " (%ld , %ld", &a, &b);
                diff = up_differs((unsigned)a, (unsigned)b);
            }
            if (!same && garage_relevant_only()) continue;
            str_copy(name, sizeof(name), g_garage_files[i]);
            name[strlen(name) - 4] = 0;
            if (!same) snprintf(g_rows[out], sizeof(g_rows[0]), "%s\tN/A", name);
            else if (diff > 9) snprintf(g_rows[out], sizeof(g_rows[0]), "%s\t[+]", name);
            else if (diff > 0) snprintf(g_rows[out], sizeof(g_rows[0]), "%s\t[%d]", name, diff);
            else snprintf(g_rows[out], sizeof(g_rows[0]), "%s\t", name);
            if (out != i) str_copy(g_garage_files[out], sizeof(g_garage_files[0]), g_garage_files[i]);
            out++;
        }
        g_garage_file_n = out;
    }
    if (g_file_pick >= g_garage_file_n) g_file_pick = g_garage_file_n ? g_garage_file_n - 1 : -1;
}

int garage_folder_count(void) {
    return g_folder_n;
}

const char *garage_folder_name(int index) {
    return index >= 0 && index < g_folder_n ? g_folders[index] : "";
}

int garage_folder_picked(void) {
    return g_folder_pick;
}

void garage_pick_folder(int index) {
    if (index < 0 || index >= g_folder_n) return;
    g_folder_pick = index;
    g_file_pick = -1;
    files_scan();
}

int garage_file_count(void) {
    return g_garage_file_n;
}

const char *garage_file_row(int index) {
    return index >= 0 && index < g_garage_file_n ? g_rows[index] : "";
}

int garage_file_picked(void) {
    return g_file_pick;
}

void garage_pick_file(int index) {
    if (index >= 0 && index < g_garage_file_n) g_file_pick = index;
}

int picked_path(char *out, size_t cap) {
    char dir[PATH_CAP];
    if (g_folder_pick < 0 || g_folder_pick >= g_folder_n || g_file_pick < 0 || g_file_pick >= g_garage_file_n) return 0;
    settings_dir(dir, sizeof(dir));
    snprintf(out, cap, "%s/%s/%s", dir, g_folders[g_folder_pick], g_garage_files[g_file_pick]);
    return 1;
}

int garage_drop_folder(int folder, const char *name) {
    char dir[PATH_CAP], from[PATH_CAP], to[PATH_CAP];
    if (folder < 0 || folder >= g_folder_n || !name || !name[0] || !picked_path(from, sizeof(from))) return 0;
    settings_dir(dir, sizeof(dir));
    snprintf(to, sizeof(to), "%s/%s/%s.svm", dir, g_folders[folder], name);
    if (strcasecmp(from, to) == 0) return 0;
    remove(to);
    copy_file(from, to);
    files_scan();
    return 1;
}

int garage_drop_delete(void) {
    char path[PATH_CAP], file[PATH_CAP];
    if (!picked_path(path, sizeof(path)) || remove(path) != 0) return 0;
    gal_file(g_folders[g_folder_pick], g_garage_files[g_file_pick], file, sizeof(file));
    gal_load();
    gal_forget(file);
    g_file_pick = -1;
    files_scan();
    return 1;
}

/* ---------- setups from the network (spec_multijoueur 6.3) ---------- */

/* The received setups' folder: the player's Settings folder + "Received" through the dictionary. The dictionary's text
   is in the game's code page (850: French "Reçu" holds 0x87); the port's paths are UTF-8, so its bytes from 128 up are
   given as their characters (the game hands the bytes to Windows' ANSI functions as they are). */
static void received_name(char *out, size_t cap) {
    const char *t = lang_tr("Received");
    size_t o = 0;
    for (; *t && o + 4 < cap; t++) {
        unsigned char c = (unsigned char)*t;
#ifndef PHYS_HARNESS
        unsigned u = c < 128 ? c : cp850_to_unicode(c);
#else
        unsigned u = c < 128 ? c : '_';
#endif
        if (u < 32 || strchr("<>:\"/\\|?*", (int)(u < 128 ? u : 'a'))) u = '_';
        if (u < 0x80) {
            out[o++] = (char)u;
        } else if (u < 0x800) {
            out[o++] = (char)(0xC0 | (u >> 6));
            out[o++] = (char)(0x80 | (u & 0x3F));
        } else {
            out[o++] = (char)(0xE0 | (u >> 12));
            out[o++] = (char)(0x80 | ((u >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (u & 0x3F));
        }
    }
    out[o] = 0;
    if (!o) str_copy(out, cap, "Received");
}

static int received_dir(char *out, size_t cap) {
    char dir[PATH_CAP], name[96];
    if (!g_userdir[0]) return 0;
    settings_dir(dir, sizeof(dir));
    received_name(name, sizeof(name));
    join(out, cap, dir, name);
    return 1;
}

/* A setup another player sent (with Keep Received Setups): Settings/Received/<the sender's name><NN>.svm, NN the first
   free of 01 to 99 (99 written again when all are taken), the folders made. base is the sender's name made a file name
   (netsvm_file_base), text a setup file already read by netsvm_check. 1 written. */
int garage_received_save(const char *base, const char *text, char *path, size_t cap) {
    char dir[PATH_CAP], file[PATH_CAP];
    int i;
    if (path && cap) path[0] = 0;
    if (!text || !received_dir(dir, sizeof(dir))) return 0;
    {
        char settings[PATH_CAP];
        settings_dir(settings, sizeof(settings));
        MAKE_DIR(g_userdir);
        MAKE_DIR(settings);
        MAKE_DIR(dir);
    }
    for (i = 1; i < 100; i++) {
        snprintf(file, sizeof(file), "%s/%s%02d.svm", dir, base && base[0] ? base : "Unknown", i);
        if (!file_exists(file)) break;
    }
    if (i == 100) snprintf(file, sizeof(file), "%s/%s99.svm", dir, base && base[0] ? base : "Unknown");
    if (!write_text(file, text)) return 0;
    if (path && cap) str_copy(path, cap, file);
    /* The setups page shows it at its next reading (its folders and the picked folder's files). */
    folders_scan();
    files_scan();
    return 1;
}

/* Keep Received Setups' end of the folder (the session left; the program's start): its setup files removed (the port
   removes the .svm files only). The number removed. */
int garage_received_clear(void) {
    char dir[PATH_CAP], *names = 0;
    const char *p;
    int n, i, gone = 0;
    if (!received_dir(dir, sizeof(dir))) return 0;
    n = dir_list(dir, &names);
    for (i = 0, p = names; i < n && p; i++, p += strlen(p) + 1) {
        size_t l = strlen(p);
        char file[PATH_CAP];
        if (l < 5 || strcasecmp(p + l - 4, ".svm") != 0) continue;
        join(file, sizeof(file), dir, p);
#ifndef PHYS_HARNESS
        gone += plat_remove(file) == 0;
#else
        gone += remove(file) == 0;
#endif
    }
    free(names);
    if (gone) {
        folders_scan();
        files_scan();
    }
    return gone;
}

/* The FOLDERS list's row (the setups page's, the game's drawing of it): the current track's folder with "*" after its
   name, the received setups' folder with " [n]", its number of setup files; the others as they are. */
const char *garage_folder_text(int index) {
    static char out[128];
    char rec[96];
    if (index < 0 || index >= g_folder_n) return "";
    received_name(rec, sizeof(rec));
    trk_sync();
    if (g_trk.folder[0] && strcasecmp(g_folders[index], g_trk.folder) == 0) {
        snprintf(out, sizeof(out), "%s*", g_folders[index]);
    } else if (strcasecmp(g_folders[index], rec) == 0) {
        char dir[PATH_CAP], *names = 0;
        const char *p;
        int n, i, count = 0;
        received_dir(dir, sizeof(dir));
        n = dir_list(dir, &names);
        for (i = 0, p = names; i < n && p; i++, p += strlen(p) + 1) {
            size_t l = strlen(p);
            count += l >= 5 && strcasecmp(p + l - 4, ".svm") == 0;
        }
        free(names);
        snprintf(out, sizeof(out), "%s [%d]", g_folders[index], count);
    } else {
        return g_folders[index];
    }
    return out;
}

void name_of(const char *path, char *out, size_t cap) {
    const char *s = strrchr(path, '/'), *b = strrchr(path, '\\');
    char *dot;
    if (b > s) s = b;
    str_copy(out, cap, s ? s + 1 : path);
    dot = strrchr(out, '.');
    if (dot) *dot = 0;
}

/* A setup's text over the vehicle's files read again (spec 6.4): on success not modified, name the current one. The car
   takes it at once in the garage; out of it, at its next preparation (spec 7.1: a garage's change never acts on a car that
   drives). */
int load_text(const char *text, const char *name) {
    static Garage t;
    read_units();
    build(&t, &g_garage_veh);
    if (!svm_parse(&t, &g_garage_veh, text)) return 0;
    t.modified = 0;
    g_gar = t;
    str_copy(g_cur_name, sizeof(g_cur_name), name);
    if (g_garage_driving) g_dirty = 1;
    else changed_now();
    return 1;
}

/* Load (spec 6.4): the vehicle's files read again into the object, the file over it; on success not modified, and
   the file becomes Current. */
int garage_load_file(const char *path) {
    uint8_t *data = 0;
    size_t size = 0;
    char name[128];
    int ok;
    if (!g_ready || !read_file(path, &data, &size)) return 0;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    name_of(path, name, sizeof(name));
    ok = load_text((const char *)data, name);
    free(data);
    return ok;
}

void garage_net_fixed(int server_rule) {
    if ((server_rule != 0) != g_net_fixed_rule) g_dirty = 1;
    g_net_fixed_rule = server_rule != 0;
}

/* The server's fixed setup received (the game: class 5 subtype 39 kept, then applied to the player's car, which loads
   it over the HDV's setup and holds the garage to the FreeSettings). */
int garage_fixed_hold(const char *text) {
    free(g_fixed_text);
    g_fixed_text = text && text[0] ? xstrdup(text) : 0;
    g_dirty = 1;
    if (!g_fixed_text || !g_ready) return 0;
    return load_text(g_fixed_text, "");
}

/* ---------- FavoriteAndFixedSetups.gal: the favourite setups (spec 6.7) ---------- */

/* An AutoLoadEntry of the .gal file: the track's key (SettingsFolder as the GDB writes it), the vehicle classes (""
   fits every vehicle), the session type it was made in (5 qualifying, 7 race; "not currently used" says the file, the
   search prefers it) and the setup file as the game names it, relative to the game folder
   ("UserData\<player>\Settings\<folder>\<name>.svm"). */
typedef struct GalEntry {
    char track[96];
    char classes[160];
    int session;
    char file[PATH_CAP];
} GalEntry;

static GalEntry *g_gal;
int g_gal_n, g_gal_cap, g_gal_read;
char g_player[64], g_header[160];
int g_session_kind;
/* The favourite of the last arrival or Assign (the .gal object's +0x10), shown by "Default:". */
char g_fav[PATH_CAP];

static void gal_path(char *out, size_t cap) {
    join(out, cap, g_userdir, "FavoriteAndFixedSetups.gal");
}

/* The session type of an entry: test day, practices 1 and 2, warmup and race 7; practices 3 and 4 and the qualifying
   5. */
int gal_type(void) {
    return g_session_kind < 3 || g_session_kind > 5 ? 7 : 5;
}

/* The player vehicle's classes as the .gal files them (the menus' answer; the VEH Classes without them). */
const char *gal_classes(void) {
    return g_class_fn ? g_class_fn() : g_veh_class;
}

/* A setup of a Settings folder as the game names it in the .gal. */
void gal_file(const char *folder, const char *name, char *out, size_t cap) {
    snprintf(out, cap, "UserData\\%s\\Settings\\%s\\%s", g_player, folder, name);
}

/* The port's path of a .gal file: relative to the game folder ("UserData\..." in the port's own UserData). */
void gal_port_path(const char *file, char *out, size_t cap) {
    char *p;
    if (starts_ci(file, "UserData\\") || starts_ci(file, "UserData/")) snprintf(out, cap, "%s/%s", user_root(g_garage_root), file);
    else snprintf(out, cap, "%s/%s", g_garage_root, file);
    for (p = out; *p; p++) {
        if (*p == '\\') *p = '/';
    }
}

static GalEntry *gal_add(void) {
    if (g_gal_n == g_gal_cap) {
        g_gal_cap = g_gal_cap ? g_gal_cap * 2 : 8;
        g_gal = xrealloc(g_gal, (size_t)g_gal_cap * sizeof(*g_gal));
    }
    memset(&g_gal[g_gal_n], 0, sizeof(*g_gal));
    return &g_gal[g_gal_n++];
}

static void gal_write(void);

/* The port's former list (rfvita_garage.ini, "<folder>|<VEH Classes>=<name>", before the .gal was read) becomes .gal
   entries, then is removed. */
static void gal_migrate(void) {
    char path[PATH_CAP], line[512];
    uint8_t *data = 0;
    size_t size = 0;
    const char *p;
    GarageTrack list[512];
    int n, moved = 0;
    join(path, sizeof(path), g_userdir, "rfvita_garage.ini");
    if (!read_file(path, &data, &size)) return;
    data = xrealloc(data, size + 1);
    data[size] = 0;
    n = g_tracks_fn ? g_tracks_fn(list, 512) : 0;
    for (p = (const char *)data; *p;) {
        char *bar, *eq, key[96] = "", folder[96];
        int i;
        GalEntry *e;
        p = text_next_line(p, line, sizeof(line));
        bar = strchr(line, '|');
        eq = bar ? strchr(bar, '=') : 0;
        if (!eq || !eq[1]) continue;
        *bar = 0;
        *eq = 0;
        for (i = 0; i < n && !key[0]; i++) {
            char k[96];
            if (list[i].folder && list[i].folder[0]) str_copy(k, sizeof(k), list[i].folder);
            else track_name(list[i].gdb, k, sizeof(k));
            folder_name(k, folder, sizeof(folder));
            if (strcasecmp(folder, line) == 0) str_copy(key, sizeof(key), k);
        }
        if (!key[0]) str_copy(key, sizeof(key), line);
        e = gal_add();
        str_copy(e->track, sizeof(e->track), key);
        str_copy(e->classes, sizeof(e->classes), strcasecmp(bar + 1, g_veh_class) == 0 ? gal_classes() : bar + 1);
        e->session = 7;
        {
            char name[PATH_CAP];
            snprintf(name, sizeof(name), "%s.svm", eq + 1);
            gal_file(line, name, e->file, sizeof(e->file));
        }
        moved++;
    }
    free(data);
    if (moved) gal_write();
#ifndef PHYS_HARNESS
    plat_remove(path);
#else
    remove(path);
#endif
}

/* Read once per player: each "AutoLoadEntry" line opens an entry, whose lines up to "}" give Track, Classes (one
   trailing space dropped), Session and File; other keys are passed over. */
void gal_load(void) {
    char path[PATH_CAP], line[PATH_CAP + 64];
    uint8_t *data = 0;
    size_t size = 0;
    const char *p;
    GalEntry *e = 0;
    if (g_gal_read || !g_userdir[0]) return;
    g_gal_read = 1;
    g_gal_n = 0;
    gal_path(path, sizeof(path));
    if (read_file(path, &data, &size)) {
        data = xrealloc(data, size + 1);
        data[size] = 0;
        for (p = (const char *)data; *p;) {
            char *s, *eq;
            p = text_next_line(p, line, sizeof(line));
            cut_comment(line);
            s = trim(line);
            if (!e) {
                if (strcasecmp(s, "AutoLoadEntry") == 0) e = gal_add();
                continue;
            }
            if (strcmp(s, "}") == 0) {
                e = 0;
                continue;
            }
            eq = strchr(s, '=');
            if (!eq) continue;
            *eq = 0;
            {
                char *k = trim(s), *v = trim(eq + 1);
                if (strcasecmp(k, "Track") == 0) str_copy(e->track, sizeof(e->track), v);
                else if (strcasecmp(k, "Classes") == 0) {
                    size_t l;
                    str_copy(e->classes, sizeof(e->classes), v);
                    l = strlen(e->classes);
                    if (l > 0 && e->classes[l - 1] == ' ') e->classes[l - 1] = 0;
                } else if (strcasecmp(k, "Session") == 0) e->session = atoi(v);
                else if (strcasecmp(k, "File") == 0) str_copy(e->file, sizeof(e->file), v);
            }
        }
        free(data);
    }
    gal_migrate();
}

/* The file as the game writes it: the engine's header line, then each entry. */
static void gal_write(void) {
    char path[PATH_CAP], *out;
    size_t n = 0, cap;
    int i;
    if (!g_userdir[0]) return;
    gal_load();
    cap = 256 + (size_t)g_gal_n * (PATH_CAP + 400);
    out = xmalloc(cap);
    out[0] = 0;
    if (g_header[0]) n += (size_t)snprintf(out + n, cap - n, "%s\r\n", g_header);
    for (i = 0; i < g_gal_n; i++) {
        const GalEntry *e = &g_gal[i];
        n += (size_t)snprintf(out + n, cap - n,
                              "AutoLoadEntry\r\n{\r\n  Track=\"%s\"\r\n  Classes=\"%s\"\r\n  Session=%d // not currently used\r\n"
                              "  File=\"%s\"\r\n}\r\n\r\n",
                              e->track, e->classes, e->session, e->file);
    }
    gal_path(path, sizeof(path));
    write_text(path, out);
    free(out);
}

void garage_gal_save(void) {
    gal_write();
}

/* Every entry of a file goes (a setup deleted, or missing when looked for); the favourite shown goes with it. Written
   with the next write. */
void gal_forget(const char *file) {
    int i, o = 0;
    for (i = 0; i < g_gal_n; i++) {
        if (strcasecmp(g_gal[i].file, file) != 0) g_gal[o++] = g_gal[i];
    }
    g_gal_n = o;
    if (strcasecmp(g_fav, file) == 0) g_fav[0] = 0;
}

static int gal_fits(const GalEntry *e, const char *track, const char *cls) {
    return strcasecmp(e->track, track) == 0 && (!e->classes[0] || strcasecmp(e->classes, cls) == 0);
}

/* The favourite of the current track for the player's vehicle: the first entry of the track whose classes are empty or
   the vehicle's, unless a later one was made in the current session type and the first was not. A file that is gone
   takes its entries away: none then. */
int gal_find(char *file, size_t cap) {
    const char *cls;
    int i, pick = -1, type = gal_type();
    char path[PATH_CAP];
    file[0] = 0;
    if (!g_userdir[0]) return 0;
    gal_load();
    trk_sync();
    cls = gal_classes();
    for (i = 0; i < g_gal_n; i++) {
        if (!gal_fits(&g_gal[i], g_trk.key, cls)) continue;
        if (pick < 0) pick = i;
        if (g_gal[i].session == type && g_gal[pick].session != type) pick = i;
    }
    if (pick < 0) return 0;
    gal_port_path(g_gal[pick].file, path, sizeof(path));
    if (!file_exists(path)) {
        char gone[PATH_CAP];
        str_copy(gone, sizeof(gone), g_gal[pick].file);
        gal_forget(gone);
        return 0;
    }
    str_copy(file, cap, g_gal[pick].file);
    return 1;
}

/* An AI car's fixed setup (for another car than the player's): the same pick among the .gal's entries of the track,
   with the AI car's vehicle class; out is the file's path. A file that is gone takes its entries away (none). */
int garage_fixed_setup(const char *veh_class, char *out, size_t cap) {
    int i, pick = -1, type = gal_type();
    const char *cls = veh_class ? veh_class : "";
    if (!out || cap == 0) return 0;
    out[0] = 0;
    if (!g_userdir[0]) return 0;
    gal_load();
    trk_sync();
    for (i = 0; i < g_gal_n; i++) {
        if (!gal_fits(&g_gal[i], g_trk.key, cls)) continue;
        if (pick < 0) pick = i;
        if (g_gal[i].session == type && g_gal[pick].session != type) pick = i;
    }
    if (pick < 0) return 0;
    gal_port_path(g_gal[pick].file, out, cap);
    if (!file_exists(out)) {
        char gone[PATH_CAP];
        str_copy(gone, sizeof(gone), g_gal[pick].file);
        gal_forget(gone);
        out[0] = 0;
        return 0;
    }
    return 1;
}

/* A favourite set: the entry of the track and the player's classes takes the file (and the classes) when replace is
   set, else stays (1); without one, a new entry with the current session type. The file becomes the favourite shown and
   the .gal is written. Returns 0 when the file was set. */
int gal_set(const char *file, const char *track, int replace) {
    const char *cls = gal_classes();
    int i;
    gal_load();
    for (i = 0; i < g_gal_n; i++) {
        if (gal_fits(&g_gal[i], track, cls)) break;
    }
    if (i < g_gal_n) {
        if (!replace) return 1;
        str_copy(g_gal[i].file, sizeof(g_gal[i].file), file);
        str_copy(g_gal[i].classes, sizeof(g_gal[i].classes), cls);
    } else {
        GalEntry *e = gal_add();
        str_copy(e->track, sizeof(e->track), track);
        str_copy(e->classes, sizeof(e->classes), cls);
        e->session = gal_type();
        str_copy(e->file, sizeof(e->file), file);
    }
    str_copy(g_fav, sizeof(g_fav), file);
    gal_write();
    return 0;
}
