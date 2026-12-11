/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the garage share and nothing else reads (garage.h is the rest of the game's view): the garage
   object, its settings and texts, the monitor's state, and the functions one garage file calls in another. Included
   last by each of them. */
#pragma once

/* ---------- the garage object (spec_garage_moniteur 1) ---------- */

#define GEN_N 57
#define WHEEL_K 12
#define SET_N (GEN_N + 4 * WHEEL_K)
#define WIDX(w, k) (GEN_N + WHEEL_K * (w) + (k))
/* The gears past the seventh (the engine's extension, manual "More than seven forward gears (an extension of the
   engine)"): the game's object holds seven gears (No. 46 to 52); the port's holds gears 8 to PHYS_GEARS_MAX after the
   game's 105 settings, gear 8 at G_GEAR8. */
#define G_GEAR8 SET_N
#define SET_ALL (SET_N + PHYS_GEARS_MAX - 7)
#define GAR_PI 3.14159265358979323846

enum {
    G_FUEL = 0, G_FCOMP = 1, G_RCOMP = 2, G_CGRIGHT = 3, G_CGREAR = 4, G_WEDGE = 5, G_FARB = 6, G_RARB = 7, G_FTOE = 8,
    G_RTOE = 9, G_LFLARE = 10, G_RFLARE = 11, G_LCASTER = 12, G_RCASTER = 13, G_LTRACK = 14, G_RTRACK = 15, G_F3RD = 16,
    G_R3RD = 22, G_FW = 28, G_RW = 29, G_RADIATOR = 30, G_DUCT = 31, G_BIAS = 32, G_BPRESS = 33, G_HBPRESS = 34,
    G_STEER = 35, G_PUMP = 36, G_POWER = 37, G_COAST = 38, G_PRELOAD = 39, G_SPLIT = 40, G_REV = 41, G_BOOST = 42,
    G_EBMAP = 43, G_FINAL = 44, G_REVERSE = 45, G_GEAR1 = 46, G_STOPS = 53, G_STOP1 = 54,
};
/* third spring offsets from G_F3RD / G_R3RD */
enum { T_PACKER, T_SPRING, T_SBUMP, T_FBUMP, T_SREB, T_FREB };
enum { W_CAMBER, W_PRESS, W_RIDE, W_PACKER, W_SPRING, W_RUBBER, W_SBUMP, W_FBUMP, W_SREB, W_FREB, W_DISC, W_PAD };

typedef struct GenDef {
    const char *sec;   /* section in the HDV and the .svm */
    const char *name;  /* key without Range / Setting */
    const char *gizmo; /* suffix after APP_SPINBOX_GARAGE_ */
} GenDef;

typedef struct GSet {
    double min, step; /* value = min + step x step index; angles in radians, the rev limit in rad/s (spec 1.1) */
    int count, cur, factory;
    unsigned char present, locked;
} GSet;

typedef struct Garage {
    GSet s[SET_ALL];
    int symmetric, custom, modified;
    double basic[4]; /* Downforce, Balance, Ride, Gearing (spec 4) */
    char notes[256];
} Garage;

/* The vehicle's garage keys (spec 1.2), read from the merged HDV and the engine of the vehicle being read. */
typedef struct Veh {
    int rev_ok, slow_fast, limit_fast, spring_arb, no_arb, flags, rules, sym, forward;
    int allow_gears, allow_final, compound_restr;
    double wedge_pushrod;
} Veh;

/* ---------- the track: GDB limits of the stock car rules, settings folder, fuel per lap ---------- */

enum { L_MINRW, L_MAXRW, L_MINRSPRING, L_MAXRWEIGHT, L_MAXFUEL, L_FINAL, L_DAMP, L_COUNT = L_DAMP + 16 };

typedef struct Trk {
    char gdb[320];
    int read;
    char folder[96]; /* the Settings folder's name: SettingsFolder in title case, through the dictionary */
    char key[96];    /* the track's key of the .gal: SettingsFolder as written */
    char copy[8][96];
    int copies;
    int road; /* the track flag of the stock car rules: 0 on the oval TrackTypes (spec_transmission_joueur 2.3) */
    int has[L_COUNT];
    double lim[L_COUNT];
    double fuel_use, fuel_mult, free_settings, parc_ferme;
    int have_free, have_parc;
} Trk;

#define SIX_INCHES 0.1523746

/* ---------- the .svm files (spec 6.2, 6.3) ---------- */

typedef struct Buf {
    char *p;
    size_t n, cap;
} Buf;

/* ---------- setup folders and files (spec 6.1, 6.5, 6.6) ---------- */

#define FOLDERS_MAX 256
#define FILES_MAX 160

/* garage.c: the garage. */
extern const GenDef k_gen[GEN_N];
extern const char *const k_wheel_gizmo[WHEEL_K];
extern const char *const k_corner_gizmo[4];
extern Trk g_trk;
char *trim(char *s);
void cut_comment(char *line);
void track_name(const char *gdb, char *out, size_t cap);
void folder_name(const char *key, char *out, size_t cap);
void trk_sync(void);
int dint(double v);
void ffix_unit(char *out, size_t cap, double v, int dec, int width, const char *unit);
int gear_idx(int n);
int gear_no(int idx);
int is_gear(int idx);
double gval(const GSet *s);
double gval_at(const GSet *s, int c);
int clampc(const GSet *s, int c);
double overall_ratio(int gear, int fin);
void rules(Garage *g, const Veh *v, int changed);
void change(Garage *g, const Veh *v, int idx, int step);
extern Garage g_gar;
extern Veh g_garage_veh;
extern int g_ready;
extern int g_gear_top;
extern int g_dirty;
extern unsigned char g_live[SET_ALL];
extern char g_txt[SET_ALL][40];
extern int g_units, g_damper, g_speed, g_rel, g_horiz;
extern int g_drive;
extern int g_fixed, g_parc, g_free_mask;
extern int g_net_fixed_rule;
extern char *g_fixed_text;
extern int g_garage_driving;
extern char g_cur_name[128];
extern char g_garage_root[PATH_CAP], g_userdir[PATH_CAP];
extern char g_garage_veh_path[PATH_CAP], g_veh_class[96];
extern char g_up_type[32][48];
extern int g_up_levels[32], g_up_n;
extern double g_tyre_t[4][3], g_tyre_p[4];
extern double g_water_t, g_oil_t;
extern char g_garage_message[64];
int restricted(void);
void gtext(const Garage *g, const Veh *v, int idx, char *out, size_t cap);
int up_levels(int *levels, int cap);
char *svm_text(const Garage *g, const Veh *v);
int starts_ci(const char *s, const char *prefix);
int svm_parse(Garage *g, const Veh *v, const char *text);
void join(char *out, size_t cap, const char *a, const char *b);
void settings_dir(char *out, size_t cap);
void build(Garage *g, Veh *v);
void read_units(void);
void read_laps(void);
void refresh(void);
void changed_now(void);
int file_exists(const char *path);
const char *user_root(const char *root);
int write_text(const char *path, const char *text);

/* garage_setups.c: the setups. */
extern char g_folders[FOLDERS_MAX][96];
extern const char *(*g_class_fn)(void);
extern int (*g_tracks_fn)(GarageTrack *out, int cap);
extern char g_log[4][240];
extern int g_log_n;
void garage_log(const char *fmt, ...);
extern int g_folder_n, g_folder_pick;
extern char g_garage_files[FILES_MAX][96];
extern int g_garage_file_n, g_file_pick;
/* The save dialog's name is the text of its box (textinput.c), typed with the Vita's keyboard; the PC harness keeps
   it here. */
const char *save_name(void);
void set_save_name(const char *name);
void files_scan(void);
int is_dir(const char *path);
void folders_scan(void);
int folder_find(const char *name);
int gal_set(const char *file, const char *track, int replace);
void gal_file(const char *folder, const char *name, char *out, size_t cap);
void settings_folders(void);
int picked_path(char *out, size_t cap);
/* A setup dragged with the mouse ("Garage Setting File", spec_pages_osc T8, spec_replay 14) and dropped on a folder of
   the list: <Settings>\<that folder>\<name>.svm, when it is not the picked file itself, is removed then made a copy of
   the picked file; on Delete: the picked file is removed at once, its .gal entries with it. 1 when a file changed. */
void gal_load(void);
void gal_forget(const char *file);
void name_of(const char *path, char *out, size_t cap);
int load_text(const char *text, const char *name);
extern int g_gal_n, g_gal_cap, g_gal_read;
extern char g_player[64], g_header[160];
extern int g_session_kind;
extern char g_fav[PATH_CAP];
int gal_type(void);
const char *gal_classes(void);
void gal_port_path(const char *file, char *out, size_t cap);
int gal_find(char *file, size_t cap);

/* garage_monitor.c: the monitor's garage screen. */
void ensure(void);
const char *suffix(const char *kind, const char *prefix);
