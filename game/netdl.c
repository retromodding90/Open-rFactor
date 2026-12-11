/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The multiplayer's downloads (netdl.h; docs/MULTIPLAYER.md, "Multiplayer (step 3)"): the rules both sides share,
   the paths and types a download may carry, and the log. The server's side is in netdl_host.c, the client's in
   netdl_client.c, the archives a client fetches in netdl_archives.c (netdl_internal.h). */

#include "netdl.h"

#include "common.h"
#include "netdl_internal.h"

#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <zlib.h>

int (*g_known)(int kind, const char *name);
int g_test_bad;
double g_test_free = -1;

void netdl_test(int bad, double free_mib) {
    g_test_bad = bad;
    g_test_free = free_mib;
}

void netdl_set_known(int (*fn)(int kind, const char *name)) {
    g_known = fn;
}

/* The mods downloaded when joining (netdl.h; docs/MULTIPLAYER.md step 3). Everything here runs on the main thread, in
   net_frame and the pages. */

/* ---- the path and type rules (both sides) ---- */

/* The allow-list (docs/MULTIPLAYER.md, "The port's choices"): the game's own list (spec_multijoueur 14: VCR, DDS, TBC,
   PM, TGA, VEH, HDV, GEN, SFX, MAS, INI, JPG, BMP, SCN, AIW, GDB, CAM) less nothing, plus the files a mod carries that the
   port reads (GMT, WAV, MP3, RFM, HLSL, FX, TDF, SVM, RCD) and its authors' text (TXT). Never an executable, a library, a
   script or a plugin: what is not listed is refused. Each type's largest file: the format's own limit, or the port's
   reader's (fsutil.c read_file reads a whole file of 80 MiB at most: a larger one is not read anyway). */
typedef struct DlType {
    const char *ext;
    uint64_t max;
    const char *why;
} DlType;
#define MIB (1024ull * 1024ull)
static const DlType k_types[] = {
    {"mas", GIB_4, "the MAS directory's 32-bit offsets and sizes (mas.c)"},
    {"gmt", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"dds", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"tga", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"bmp", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"jpg", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"wav", GIB_4, "RIFF's 32-bit size"},
    {"mp3", GIB_4, "the port's stream reader's 32-bit sizes (audio.c)"},
    {"veh", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"hdv", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"tbc", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"ini", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"gdb", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"sfx", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"cam", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"scn", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"aiw", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"pm", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"gen", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"rfm", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"hlsl", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"fx", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"tdf", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"svm", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"rcd", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"txt", 80 * MIB, "fsutil.c read_file's 80 MiB"},
    {"vcr", GIB_4, "the replay file's 32-bit offsets (replay.c)"},
};

const char *ext_of(const char *path) {
    const char *dot = strrchr(path, '.'), *slash = strrchr(path, '/');
    if (!dot || (slash && dot < slash)) return "";
    return dot + 1;
}

uint64_t netdl_type_limit(const char *path, const char **source) {
    const char *e = ext_of(path ? path : "");
    size_t k;
    if (source) *source = "";
    for (k = 0; k < sizeof(k_types) / sizeof(k_types[0]); k++) {
        if (strcasecmp(e, k_types[k].ext) == 0) {
            if (source) *source = k_types[k].why;
            return k_types[k].max;
        }
    }
    return 0;
}

static int reserved_name(const char *seg, size_t n) {
    static const char *const k3[] = {"CON", "PRN", "AUX", "NUL"};
    char stem[8];
    size_t i, k = 0;
    /* The name before its first dot: Windows reserves it with any extension. */
    for (i = 0; i < n && seg[i] != '.' && k < sizeof(stem) - 1; i++) stem[k++] = (char)name_fs_upper((unsigned char)seg[i]);
    if (i < n && seg[i] != '.') return 0;
    stem[k] = 0;
    for (i = 0; i < 4; i++)
        if (strcmp(stem, k3[i]) == 0) return 1;
    if (k == 4 && (strncmp(stem, "COM", 3) == 0 || strncmp(stem, "LPT", 3) == 0) && stem[3] >= '1' && stem[3] <= '9') return 1;
    return 0;
}

static int say_why(char *why, size_t wcap, const char *text) {
    if (why && wcap) str_copy(why, wcap, text);
    return 0;
}

int netdl_path_check(const char *in, char *out, size_t cap, char *why, size_t wcap) {
    return path_check(in, out, cap, why, wcap, 0);
}

/* wide (protocol 22): a member of a server's archive not sent whole, kept in a zip apart (Mods/Servers) and read only
   in that server's sessions: anywhere under GameData or rFm (an archive's files are not only its cars' and tracks'). */
int path_check(const char *in, char *out, size_t cap, char *why, size_t wcap, int wide) {
    char p[NET_DL_PATH + 2];
    size_t n = 0, i, seg = 0;
    if (why && wcap) why[0] = 0;
    if (cap) out[0] = 0;
    if (!in || !in[0]) return say_why(why, wcap, "an empty path");
    for (i = 0; in[i]; i++) {
        unsigned char c = (unsigned char)in[i];
        if (n > NET_DL_PATH) return say_why(why, wcap, "longer than the protocol's path");
        if (c < 32 || c > 126) return say_why(why, wcap, "a character outside printable ASCII");
        if (c == ':') return say_why(why, wcap, "a drive or an alternate stream (':')");
        if (strchr("<>\"|?*", c)) return say_why(why, wcap, "a character Windows refuses");
        p[n++] = c == '\\' ? '/' : (char)c;
    }
    if (n > NET_DL_PATH) return say_why(why, wcap, "longer than the protocol's path");
    p[n] = 0;
    if (p[0] == '/') return say_why(why, wcap, "an absolute path");
    /* Each segment: not empty, not '.' or '..', no trailing dot or space, not a reserved name. */
    for (i = 0; i <= n; i++) {
        if (i < n && p[i] != '/') continue;
        {
            size_t len = i - seg;
            const char *s = p + seg;
            if (len == 0) return say_why(why, wcap, "an empty segment");
            if ((len == 1 && s[0] == '.') || (len == 2 && s[0] == '.' && s[1] == '.')) return say_why(why, wcap, "a '.' or '..' segment");
            if (s[len - 1] == '.' || s[len - 1] == ' ') return say_why(why, wcap, "a segment ending with a dot or a space");
            if (reserved_name(s, len)) return say_why(why, wcap, "a reserved name of Windows");
        }
        seg = i + 1;
    }
    /* The folders a download may write (spec_multijoueur 14: the vehicles' and the locations' folders; the series' rFm
       folder and the replays' are the port's additions). */
    if (wide ? !(strncasecmp(p, "GameData/", 9) == 0 || strncasecmp(p, "rFm/", 4) == 0)
             : !(strncasecmp(p, "GameData/Vehicles/", 18) == 0 || strncasecmp(p, "GameData/Locations/", 19) == 0 ||
                 (strncasecmp(p, "rFm/", 4) == 0 && !strchr(p + 4, '/')) || (strncasecmp(p, "ReplayFridge/", 13) == 0 && !strchr(p + 13, '/'))))
        return say_why(why, wcap, wide ? "outside GameData and rFm" : "outside the vehicles', the locations', the rFm and the replays' folders");
    if (!netdl_type_limit(p, 0)) return say_why(why, wcap, "a type off the allow-list");
    if (strncasecmp(p, "ReplayFridge/", 13) == 0 && strcasecmp(ext_of(p), "vcr") != 0) return say_why(why, wcap, "not a replay");
    if (strlen(p) + 1 > cap) return say_why(why, wcap, "longer than the buffer");
    str_copy(out, cap, p);
    return 1;
}

/* ---- the log ---- */

NetDlLog g_netdl_log;

void netdl_say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vline(g_netdl_log, 600, fmt, ap);
    va_end(ap);
}

void base_of(const char *path, char *out, size_t cap) {
    const char *b = path, *c;
    for (c = path; c && *c; c++)
        if (*c == '/' || *c == '\\') b = c + 1;
    str_copy(out, cap, b ? b : "");
}
