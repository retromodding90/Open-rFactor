/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the menus' applications (apps.c and apps_*.c) share and nothing else reads: the catalogue's and
   the career's state, the lists' rows, and the functions one of these files calls in another. */
#pragma once

#include "apps.h"
#include "common.h"
#include "career.h"
#include "content.h"
#include "physics.h"
#include "replay.h"
#include "rfm.h"

#define TEMPLATES 8

typedef enum ListKind {
    LIST_NONE,
    LIST_SERIES,
    LIST_VEHICLE_TREE,
    LIST_VEHICLE_FILES,
    LIST_VEHICLES,
    LIST_TEAMS,
    LIST_UPGRADES,
    LIST_TRACKS,
    LIST_TRACK_TREE,
    LIST_SKINS,
    LIST_SEASONS,
    LIST_OPP_FILTER,
    LIST_OPP_CARS,
    LIST_RACEGRID,
    LIST_SEASON_VEHICLES,
    LIST_HELMETS,
    LIST_NATIONS,
    LIST_DESC_RFM,
    LIST_DESC_VEHICLE,
    LIST_DESC_TRACK,
    LIST_DESC_UPGRADE,
    LIST_DESC_SKIN,
    LIST_TRACKSTATS,
    LIST_CAREER_STATS,
    LIST_DRIVER_STATS,
    LIST_STANDINGS,
    LIST_CONTROLS,
    LIST_REPLAY_FILES,
    LIST_DESC_REPLAY,
    LIST_SETUP_FOLDERS,
    LIST_SETUP_FILES,
    LIST_CHAT,
    LIST_MP_GAMES,
    LIST_MP_BOOKMARKS,
    LIST_QUAL_LEFT,
    LIST_QUAL_RIGHT,
    LIST_KINDS,
} ListKind;

enum { ROW_PLAIN, ROW_LEAF, ROW_FOLDER };

/* A row of the list being built; its text is in g_row_chars (ROW_TEXT), which is refilled with the rows. */
typedef struct Row {
    int text_at;
    short depth;
    char type;
    char open;
    char owned;
    char selected;
    char icon;     /* the monitor's grey row icon (FTIM14GreyOutlined.bmp): a car retired or disqualified */
    int id;
    unsigned color; /* its own colour (the chat box's lines), 0 the font's */
} Row;

typedef struct ListGeom {
    int tx, ty, tw, th;
    int bx, by, bw, bh;
    int ux, uy, uw, uh;
    int dx, dy, dw, dh;
    int row_h;
    int tree;
    int thumb;
    int has_bar;
    int g_y, g_h; /* the widget's top and height (a select box's thumb stays within them) */
} ListGeom;

/* The tree's "CLASS PACKAGES" (spec_physique_inventaire 3.4): g_upgrade_type UP_PKG picks class g_upgrade_level; its folder's row
   id UP_ROW_PKG, a class's UP_ROW_PKG + 1 + its index. */
#define UP_PKG (-2)

#define ROW_TEXT(row) (g_row_chars + (row)->text_at)

/* Edit Grid's two panes: the cars (-1 the host's own, else an AI index) in the left pane, then those moved to the right
   one, in order; -2 ends each. */
#define QUAL_N (GAME_SLOTS + 1)

/* The cars of the replay being loaded, as the opponent field (ai_nth) while a replay session is up: every slot a .Vcr
   can hold (the game's 105). */
#define RP_FIELD REPLAY_SLOTS

/* ---- the session's chat box (APP_SELBOX_MULTIPLAYERCHAT; spec_petits_systemes 2) ---- Every line of the chat goes to
   every chat box with its colour; each box wraps it to its width and chooses its last row; with Autoscroll (on at the
   start) the box shows that row, without it the box keeps its first row shown. The lines stay for the run. */
typedef struct ChatLine {
    char text[128];
    unsigned color; /* ARGB of the game, 0 the font's */
} ChatLine;

/* The season list: In Progress (a season of that name running, status 2), else Locked (experience under MinExperience),
   else Insufficient Funds (credits under EntryFee), else Available (an owned vehicle the season takes), else Need A
   Vehicle. Only In Progress and Available can be picked. */
enum { SEASON_IN_PROGRESS, SEASON_AVAILABLE, SEASON_LOCKED, SEASON_FUNDS, SEASON_NEED };

/* ---- opponents (spec_menus_avant_piste 6.3) ---- The classes of OPPONENT INFORMATION: every class of the vehicles the
   rFm admits (its Vehicle Filter, under VehiclesDir, AI_ONLY cars included: they race as opponents), in the order the
   catalogue meets them; the flags AI_ONLY and NO_AI are not classes (M: the content of the game's table is not
   established). A class is ticked when the career's SinglePlayerFilter lists it; a tick or Select All / None / Invert
   writes the filter again ("|class|class", the classes ticked in table order) with the career. */
#define OPP_CLASSES 256

/* The talents' QualifyingAbility (DriversDir's .rcd files, a block per driver name), read once per install, and the
   block's "Driver Info" keys APP_TEXTVALUE_DRIVERSTATS shows: Nationality, DateofBirth, Starts, Poles, Wins,
   DriversChampionships (compared without case; "" a key the block lacks). */
#define TALENT_INFO 6

typedef struct TalentQ {
    char name[64];
    float q;
    int has_q;
    char info[TALENT_INFO][32];
    unsigned char has_info; /* bit k: the block has key k */
} TalentQ;

/* ---- sliders (Generic_Slider and its classes; spec_pages_osc 1.5) ---- The thumb stands on a whole pixel p of the
   track, 0 <= p <= W: the track runs from the x of the widget's pair 0 to the x of its pair 1 (W = their difference),
   its rows from pair 0's y to pair 1's. The value is min + p / W x (max - min) (an integer class: that rounded); each
   frame the value read gives its pixel, (int)(W x share + 0.5), and when that pixel is not the widget's last one it
   becomes it and the value is written again from it: a value read from a file lands on its pixel at the page's first
   frame. A press inside the widget whose y lies within the track's rows takes the thumb, which then follows the
   cursor's x (clamped to the track); an arrow moves the pixel by one (an integer class: the value by one). The garage's
   basic sliders keep their own value, the garage's when not held, given to the garage at the press, at each arrow and
   at the release. */
typedef struct SliderState {
    const Gizmo *g;
    int p;       /* the thumb's pixel (+0x124) */
    char held;   /* a press within the track's rows took it (+0x131) */
    char gheld;  /* the garage's: pressed, its value its own until the release (+0x144) */
    float value; /* the garage's: the widget's own value (+0x148) */
} SliderState;

/* apps.c: the series, the profile, the vehicle chosen, the frame */
extern const Menu *g_apps_menu;
extern char g_game_root[PATH_CAP];
extern char g_ui_dir[PATH_CAP];
extern char g_player_name[48];
extern Catalog *g_cat;
extern RfmList g_rfms;
extern int g_rfm;
extern int g_season;
extern int g_season_vehicle;
extern Career g_career;
extern unsigned g_career_gen;
extern UpgradeSet g_upgrades;
extern char g_upgrades_for[PATH_CAP];
extern int g_upgrade_type;
extern int g_upgrade_level;
extern unsigned char g_up_open[UPG_TYPES];
extern unsigned char g_up_pkg_open;
extern int g_up_prev[UPG_TYPES];
extern char g_up_prev_car[PATH_CAP];
extern int g_game_mode;
extern VehicleDeal *g_deals;
extern int g_deal_count;
extern char g_msg[192];
extern Row *g_rows;
extern int g_row_count, g_row_cap;
extern char *g_row_chars;
extern int g_scroll[LIST_KINDS];
extern int g_scroll_u[LIST_KINDS];
extern int g_control_popup;
extern int g_pressed_timer;
extern int g_up_preview;
extern int g_request;
extern int g_mp_pick, g_mp_host_pending, g_mp_join_pending, g_mp_team, g_mp_book;
extern int g_qual[2][QUAL_N];
extern int g_qual_click_row, g_qual_click_pane;
const Rfm *current_rfm(void);
extern void (*g_log_fn)(const char *line);
void apps_log(const char *line);
unsigned char *tree_open(void);
unsigned char *track_open(void);
void open_ancestors(int row);
void open_track_ancestors(void);
void reset_tree(void);
extern int g_refill[LIST_KINDS];
extern char g_sp_filter[1024];
extern char g_skin_entry[96];
int vehicle_allowed(const CatalogItem *car);
void remember_vehicle(void);
void save_career(void);
void refilter(void);
extern char g_folder_rfm[64];
void save_choice(void);
extern int g_classes_rfm;
void champ_opponents_bounds(void);
void deals_build(void);
/* The catalogue read again after the series' archive changed one of its files (modfs_select): the career of the series
   left saved and closed (its deals go with the catalogue), the scan, the deals (apps.c). */
void catalog_read_again(void);
void open_mod(int index);
void plr_scene(const CatalogItem *track);
void load_profile(const char *name);
ListKind list_kind(const char *kind);
int is_profile_spin(const char *kind);
int is_spinner(const char *kind);
int is_slider(const char *kind);
int is_check(const char *kind);
void refresh_upgrades(void);
void skin_follow(const CatalogItem *car);
void skin_pick(int index);

/* apps_replay.c: the replays' pages */
extern int g_rp_count;
extern int g_rp_pick;
extern int g_rp_listed;
extern int g_rp_info_ok;
extern const CatalogItem *g_rf_item[RP_FIELD];
extern int g_rf_count;
void replay_files_refresh(void);
const char *replay_file_name(int i);
int replay_describe(char *out, size_t cap);
const CatalogItem *vehicle_named(const char *file);
int replay_field_on(void);
int replay_driver(int ai, char *out, size_t cap);
void studio_place(const Gizmo *g, int w, int x);
void studio_draw_timeline(const Gizmo *g, int w, int h);
void studio_draw_pointer(const Gizmo *g, int w, int h);
int replay_button(const char *kind);

/* apps_lists.c: the menus' lists */
const char *template_text(const char *name);
const PhysSheet *car_sheet(const CatalogItem *car);
Row *push_row(const char *text, int type, int depth, int id);
void up_prev_sync(const CatalogItem *car, int force);
extern int g_grid_pick, g_lap_slot;
void list_geom(const Gizmo *g, const Attribute *a, int w, int h, ListGeom *o);
const Attribute *attr_of(const Gizmo *g);
int visible_rows(const ListGeom *geom);
void prepare_rows(ListKind kind, const Gizmo *g, const ListGeom *geom, int all);
int scroll_box(ListKind kind);
int box_most(const ListGeom *geom);
int box_pos(ListKind kind, const ListGeom *geom);
void box_set(ListKind kind, const ListGeom *geom, int pos);
void clamp_scroll(ListKind kind, const ListGeom *geom);
int list_thumb(ListKind kind, const ListGeom *geom, const Attribute *a, int visible, int *ty, int *th);
void draw_list(ListKind kind, const Gizmo *g, int w, int h, int hover_y);
void activate_row(ListKind kind, const Row *row);
int list_click(ListKind kind, const Gizmo *g, int w, int h, int x, int y);

/* apps_field.c: the weekend's field */
extern char (*g_opp_name)[48];
extern unsigned char g_opp_on[OPP_CLASSES];
extern int g_opp_count;
extern int g_opp_filter_pick;
extern int g_opp_list_pick;
extern int g_pool_valid;
void classes_all(char *out, size_t cap);
void classes_ticks(void);
void ensure_classes(void);
void filter_to_plr(void);
void career_filters_loaded(void);
void classes_to_filter(void);
void auto_opponents(void);
extern int *g_pool;
extern int g_pool_count, g_pool_cap;
void season_vehicle_filter(const RfmSeason *rs, char *out, size_t cap);
/* The safety car of the series rfm, whose content_filter is the last one made (spec_safetycar 3.3.1); 0 none. */
const CatalogItem *safety_car_vehicle(const Rfm *rfm);
void pool_make(const char *classes, int champ);
void pool_fill(void);
extern int g_field_n, g_field_cap, g_field_on;
extern char (*g_field_name)[128];
extern int g_talent_n, g_talent_cap, g_talent_read;
const TalentQ *talent_block(const char *driver);
const char *veh_driver(const CatalogItem *car);
void lookups_set(void);
int draw_from_pool(int n, const char *const *taken, int nt, int *out);
int catalog_of_cch(const char *file);
extern int g_dedicated;
int net_entry_code(int nth, unsigned char *code);
void lists_reload_ex(const char *why, int remount);
void lists_reload(const char *why);

/* apps_career.c: the career and the championship */
const VehicleDeal *deal_for(const CatalogItem *car);
int owned_test(void *ctx, const CatalogItem *car);
void money_text(int value, char *out, size_t cap);
extern const CatalogItem **g_owned_item;
void season_states_update(void);
/* The state (SEASON_*) of season i of the current rFm, read after season_states_update. */
int season_state(int i);
int season_pickable(int i);
extern int *g_season_car_index;
extern int g_season_car_count, g_season_car_cap;
void season_vehicles_update(void);
int season_vehicle_pick(void);
void season_vehicle_show(void);
void veh_description(const CatalogItem *car, char *out, size_t cap);
const char *stats_text(void);
void career_race_start(int kind, int grid);
void career_session_close(int kind, int laps, float best);
void career_restart(void);
void career_load_mults(const char *season_name);
int season_prepare(void);
void champ_next_session(int from, int to);
extern char (*g_stand_rows)[200];
extern int g_stand_n;
void standings_make(void);
void season_status_text(char *out, size_t cap);

/* apps_mp.c: the multiplayer's pages */
extern ChatLine *g_chat;
extern int g_chat_count, g_chat_cap;
extern int g_chat_auto;
extern int g_chat_pick;
void chat_wrap(const char *font, int width, const char *text, unsigned argb);
int text_enter(const char *kind, const char *text);
int team_owned(int row);
int mp_used(const CatalogItem *c, char *name, size_t cap);
void mp_used_message(const char *name);
int mp_used_free(int row);
int series_in_folder(const char *file);
void qual_move(int pane, int row);
int mp_button(const char *kind);
int session_button(const char *kind);
/* The server's rules as the multiplayer's pages show them (apps_mp.c): the client's RACE SETTINGS text of an
   APP_TEXTVALUE_MPSETTING_* kind (1 when it is one; "" when there is nothing to say), the list's read-only check box of
   an allowed aid or of the free driving views for the server picked (1 when it is one, *on lit; on 0: the test only;
   such a box is no setting, is_check). */
int apps_mp_setting_text(const char *kind, char *out, size_t cap);
/* A server's series as the list shows it: the installed rFm's own name (Mod Name), else its file's base name. */
void apps_mp_series_name(const char *rfm, char *out, size_t cap);
int apps_mp_lobby_aid(const char *kind, int *on);

/* apps_widgets.c: the menus' widgets */
void helmets_invalidate(void);
extern unsigned g_series_gen;
void series_refresh(const Rfm *rfm);
int names_count(int which);
const char *names_at(int which, int index);
const char *names_key(int which);
void spin_texts(const Gizmo *g, char *value, size_t cap);
void spin_step(const Gizmo *g, int dir);
void press(const Gizmo *g, int frame);
int pressed_frame(const Gizmo *g);
int value_box(const Attribute *a, int *x0, int *y0, int *x1, int *y1);
int spin_relooked(const char *k);
void gear_bar_draw(const Gizmo *g);
void draw_spinner(const Gizmo *g, int w, int h, int hover);
int spinner_click(const Gizmo *g, int w, int h, int x, int y);
SliderState *slider_state(const Gizmo *g);
void slider_track(const Gizmo *g, const Attribute *a, int *l, int *t, int *r, int *b);
void slider_range(const Gizmo *g, float *lo, float *hi, int *integer);
float slider_get(const Gizmo *g, const SliderState *st);
void slider_follow(const Gizmo *g, SliderState *st, int x, int by_hand);
void slider_garage_apply(const Gizmo *g, const SliderState *st);
int slider_press(const Gizmo *g, int x, int y);
void slider_release(const Gizmo *g);
void slider_page_shown(const Gizmo *g);
void draw_slider(const Gizmo *g, int w, int h, int hover);
int check_locked(const char *kind);
void draw_check(const Gizmo *g, int w, int h, int hover);
/* A read-only check box of the list (the server's allowed aids): the game's state 1, lit, draws the attribute's frame
   1 (the lobby's green), 0 its frame 0 (dark). */
void draw_check_lit(const Gizmo *g, int w, int h, int lit);
void draw_text_box_widget(const Gizmo *g);
void text_box_pointer(const Gizmo *g, int y, int phase);
