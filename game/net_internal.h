/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the multiplayer's session share and nothing else reads (net.h is the rest of the game's view):
   the session's types and state, and the functions one net file calls in another. */
#pragma once

#include "ai.h"
#include "apps.h"
#include "build_id.h"
#include "byteorder.h"
#include "common.h"
#include "lang.h"
#include "listclient.h"
#include "listfile.h"
#include "netauth.h"
#include "netcar.h"
#include "netflow.h"
#include "netrel.h"
#include "netreplay.h"
#include "netsvm.h"
#include "physics.h"
#include "plat.h"
#include "race.h"
#include "settings.h"

#include <math.h>

#define LIST_MOST 2048       /* the list's rows, and the addresses asked at once, at most */
#define LIST_PEND_MAX 20.0   /* a server the list server named: so long to answer, or it leaves the list */
#define LIST_GONE_WAIT 3.0   /* a server said closed: asked once more, so long */

#define XQ 16

typedef struct Opt {
    const char *key;
    float def, lo, hi, v;
    /* 1: the game registers a decimal and writes it "%.5f" (Collision Fade Thresh="0.70000"); 0 an integer */
    int real;
} Opt;

typedef struct Peer {
    int on;
    PlatAddr addr;
    uint8_t join_nonce[16]; /* the nonce of the join that made it (another one from its address: a new join) */
    uint32_t token;
    NetConn conn;
    int node;
    char name[NET_NAME_MAX + 1];
    uint8_t nation, platform, spectator;
    uint16_t uid, hz; /* hz: its rate (~MP Net Rate of its machine, its join's) */
    int slot;
    int unthrottled;
    int admin;        /* 0 none, 1 regular, 2 the super-administrator (/admin, spec_multijoueur 5.1) */
    int ready;        /* its ready message came (a car's driver, a spectator, or one without a slot in the race): it gets
                         the session's messages from then on */
    double joined, last_car, last_hello;
    double relay_t, relay_at; /* the next relay due, the last one made */
    uint32_t fx_next;         /* the next record of the effects' ring it has not been sent (protocol 15) */
    int fx_on;
    float carry;
    float credit[NET_SLOTS];
    /* The modern network: the relay's own rate to it (the bytes its line carries), its rate now (Hz), the relays and car
       states sent since the last line of the log */
    NetFlowRate rate;
    float rate_hz;
    unsigned relays_n, cars_n;
    float clk_rtt; /* the round trip of its last answer to the server's clock question, not yet given to rate (s, 0) */
    unsigned turn;    /* the relay's turn for one without a car: which cars come first in full (step 5) */
    unsigned cars_in;
    float ping, ping_best;  /* the clock's round trip to it (its answers to the server's questions), s */
    double ask_t;
    int ride;         /* a passenger's car: the slot it rides (spec_multijoueur 6.2), -1 none */
    char rveh[NET_VEH_MAX + 1]; /* the car its ready message named and its code (a spectator's own, for a hot swap) */
    uint8_t rcode[8];
    int closing;      /* booted: dropped once its BYE is acknowledged or 2 s passed */
    double close_at;
    /* Its setups (netsvm.h, spec_multijoueur 6.3): the one being received, when the last whole one came; the fixed
       setup last sent to it (its file: sent again only when another one is due) and the session it was looked for
       in. */
    NetSvmRx *svm;
    double svm_t;
    char fixed_sent[PATH_CAP];
    int fixed_serial;
    /* Step 5: the join's channel key (netauth.h: the server's half made again from the cookie at the JOIN, kept for the
       connection: the server's state sealed to its backup) and the join's cookie; its player key proved at the join
       (zeros none); a backup that failed (named, never keyed or deaf to the others) and until when it is not named again. */
    uint8_t chan[NETAUTH_KEY], cookie[16], pkey[32];
    double bk_bad_until;
    /* Its reconnection secret (16 random bytes, its slot's once it drives), the held car its join takes back (its slot
       + 1, 0 none) and the session clock it becomes its (0 not yet given). */
    uint8_t secret[16];
    int back;
    double back_at;
    /* Its sealed commands (NET_SEAL): the count of the last one taken (each next one above it) */
    uint32_t seal_n;
} Peer;

typedef struct Slot {
    int used, node, local, role, ai;
    int vslot;    /* the local vehicle slot that shows it (the server: the slot itself; a client: 1 + its field entry) */
    char name[NET_NAME_MAX + 1], veh[NET_VEH_MAX + 1], skin[NET_VEH_MAX + 1];
    uint8_t nation, upgrade[8];
    uint16_t uid;
    /* The latest state (the server's pool: its own cars sampled; a client's car received). */
    int has;
    double stamp;
    int8_t gear;
    uint8_t data[NET_CAR_BYTES];
    float pos[3], vel[3], prev_vel[3];
    double prev_t;
    /* this machine's car's pit stop last sent and when (protocol 15, stops_frame) */
    NetStop stop_sent;
    double stop_t;
    NetRemote rc;
    float latency;
    float ride;
    /* Crossings received, for the steps. */
    int xq_n;
    uint8_t xq_line[XQ];
    double xq_t[XQ];
    float xq_into[XQ];
    double gap_t; /* "mpgap": the last shown time written */
    int status;   /* the car's finish status as last sent or received (NET_EV_STATUS) */
    int hidden;   /* shown hidden at the last frame (a late car, spec_multijoueur 11.4): its changes logged */
    int wp_hint;  /* its waypoint on the AI path last found (Path Prediction) */
    /* Its pit and garage (spec_multijoueur 8.10): on the server the last sent in its vehicle record (-2 none sent), on a
       client the server's (gknown once received). */
    int gpit, gspot, gknown;
    /* Its penalty mass (/setmass, kg; the vehicle's +15812) and where this machine last put it (the AI index or -1 the
       machine's own car, and the session's serial: a new session's cars take it again). */
    int ballast, bal_ai, bal_serial;
    /* Its co-drivers (the passengers riding it, spec_multijoueur 6.2: the vehicle's drivers after its participant) and
       the driver changes it had (its hot swaps). */
    int co_n, swaps;
    char co_name[3][NET_NAME_MAX + 1];
    uint16_t co_uid[3];
    /* (the server: the co-driver its hot swap under way goes to, its SWAPAT's name: the setup's parts follow him) */
    char swap_to[NET_NAME_MAX + 1];
    /* Its contacts with this machine's cars (a remote car's): the run of contacts under way, logged when it ends. */
    int kick_by, kick_n;
    double kick_t0, kick_t1;
    float kick_max;
    /* Step 5 (the server's, ~MP Car Hold): its driver's reconnection secret (made at his join, sealed to him under the
       join's channel key) and his player key proved at that join (zeros none); a car the server's AI holds for its
       departed driver and until when (thread_now_s); its laps' control for the results (ControlAndAids: the lap under
       way's, bit 0 the AI, bit 1 the player; 0 the car never held) and its laps counted so far. */
    uint8_t secret[16], pkey[32];
    int held;
    double held_until;
    PlatAddr driver_at;   /* a held car's driver: his last address, his way back kept open (port 0 not known) */
    double driver_punched;
    unsigned ctl_cur;
    int ctl_laps;
} Slot;

/* Step 5: a driver's way back to his car: the slot the server gave him and the reconnection secret it sealed to him at
   that join (kept past the connection's end: its loss, a host who left and whose backup holds his car); this join's
   secret (its SESSION); the server's hold, s. */
typedef struct CarWayBack {
    int on, slot;
    uint8_t secret[16];
} CarWayBack;

typedef struct ReturnKey {
    int on;
    double until;
    uint8_t salt[16], key[32];
} ReturnKey;

/* Protocol 19: the joined server's password key (its proof's), kept while connected: a car the server still refuses
   (two drivers at once) brings its driver back to the vehicle choice through a join again, proved with it (g_ret_pw). */
typedef struct JoinedServerKey {
    int on;
    uint8_t salt[16], key[32];
} JoinedServerKey;

#define PWFAIL_MAX 64

typedef struct PasswordFailures {
    PlatAddr host;
    int fails;
    double until, last;
} PasswordFailures;

/* Step 5's rest: the host's own player once he gave his car at a hot swap (as the game's host: the commands and the
   take-over have no check of the host): he rides it (g_ride), its co-driver by this name, node, Unique ID and nation
   until the car comes back to him. */
typedef struct HostRide {
    char name[NET_NAME_MAX + 1];
    int node;
    uint16_t uid;
    uint8_t nation;
} HostRide;

/* The list (the LAN's search, the servers typed, the Internet list's). */
typedef struct ServerList {
    NetServerInfo si;
    PlatAddr addr;  /* the session's address (its game port) */
    PlatAddr qaddr; /* the query port's address it answered from */
    int ping;
    uint32_t nonce;
    double sent;
    int version; /* its protocol's version (another one's server: listed by its header alone) */
    int source;  /* LQ_* where its address came from */
    PlatAddr via; /* the introducer that opened its way (port 0: none) */
    int way;     /* LW_*: how its answer came (directly, by a rendezvous, through an introducer) */
    double kept; /* a punched way kept open: its query port asked last (~NAT Keepalive) */
    /* The same server in the other family (IPv4 when the row is IPv6's: port 0 none): its session and query addresses, how
       it was reached; a join tries it when the row's own does not answer. */
    PlatAddr alt, alt_q;
    int alt_way;
    /* Shown as the list server names it, before it answered: since when (0: it answered). */
    double pend_t;
    double gone_t; /* the list server says it closed: since when (0: no) */
} ServerList;

/* The addresses to ask (the Internet list, the favourites, the addresses typed): at most Concurrent Server Updates
   asked at once (spec_multijoueur 10.5), each asked again after a second, three times. */
enum { LQ_LAN = 0, LQ_TYPED = 1, LQ_BOOKMARK = 2, LQ_SEEN = 3, LQ_LIST = 4, LQ_MET = 5, LQ_FILE = 6 };

/* How an address of the list is tried (docs/MULTIPLAYER.md, "The list server"): directly, and by a
   rendezvous the list server announces to a server behind a router; then through an open server's introduction. */
enum { LW_DIRECT = 0, LW_RDV = 1, LW_INTRO = 2 };

typedef struct ListQuery {
    PlatAddr a;
    int source, tries, way;
    int intro;     /* the open servers were asked to introduce this machine */
    int named;     /* the list server named it: who it is, and whether anyone reaches it there */
    int open;
    ListWho who;
    int meets;     /* rendezvous asked of the list server */
    double sent, t0;
} ListQuery;

/* "mpcheat=KIND,T" (test, the cheating checks): a client's cheat from its session clock T, in what it sends of its own
   car (its simulation untouched): "jump" its positions 300 m ahead along its heading at T from then on (a teleport),
   "speed" its speeds sent 1.5 times, "clock" its stamps running 25 % fast, "line" a lap's line crossed where the car is
   (after sector 1, a lap faked) every 30 s. The re-simulation's (its car's simulation changed on this machine alone, as
   a cheat writing into the game's memory would; what it sends is what its car does): "power" the engine's torque 1.2
   times, "grip" the tyres' forces 1.5 times, "mass" the car 0.8 times as heavy, "cmd" the commands of its
   re-simulation's windows made up (netreplay_fake_commands). */
enum { TC_NONE, TC_JUMP, TC_SPEED, TC_CLOCK, TC_LINE, TC_POWER, TC_GRIP, TC_MASS, TC_CMD };

/* "mpsay=K,T,TEXT" (test): a chat line or a command typed when the session of kind K reaches its clock T. */
#define SAY_MAX 8

typedef struct TestSay {
    int kind, done, serial;
    float t;
    char text[NET_CHAT_MAX + 1];
} TestSay;

/* The drivers who left (spec_multijoueur 8.8): name, Unique ID, VEH, upgrade code and laps, for their return. */
#define GONE_MAX 64

typedef struct GoneDrivers {
    char name[NET_NAME_MAX + 1], veh[NET_VEH_MAX + 1];
    uint16_t uid;
    uint8_t upgrade[8];
    int laps;
} GoneDrivers;

/* Step 5: the dedicated server loads its next circuit (BYE 7): this client joins it again at the same address once the
   session is left (main.c), its car kept (the game's clients load the next circuit inside the session; the port's server
   reloads its track, its clients come back). */
typedef struct DedicatedRejoin {
    int on, pick; /* pick: the server refused its car (protocol 19): CLIENT TEAM SELECT again, nothing pressed */
    char addr[80];
} DedicatedRejoin;

/* The server's list as it last sent it (its serial moves on at each change). */
typedef struct UsedCarsServer {
    uint16_t serial;
    int n;
    NetUsedCar car[NET_USED_MAX];
    double t;
} UsedCarsServer;

/* The client's: the list of one server (the row asked on the Join page, then the joined server's), complete, and the
   parts of the one being received. */
typedef struct UsedCarsClient {
    int have, n;
    uint8_t sid[8];
    uint32_t nonce; /* the bare answers' (the list's query), 0 none asked */
    PlatAddr from;  /* where the query went */
    NetUsedCar car[NET_USED_MAX];
    int rx_on, rx_serial, rx_parts, rx_total;
    uint8_t rx_got[NET_USED_PARTS];
    NetUsedCar rx[NET_USED_MAX];
} UsedCarsClient;

/* ---- step 5: the administrators by a key (the port's; docs/MULTIPLAYER.md "Step 5: what is built"; manual
   "Multiplayer: the server that moves and the driver who comes back") ----

   The game's administrators come by a password (spec_multijoueur 5.1: /admin, now sealed, NET_SEAL). The port's: the
   server's profile folder may hold admin_keys.txt, a line a key: "super" or "admin", the player key's 64 hexadecimal
   digits (as /mykey shows it on the player's machine), then a name ('#' a comment). A driver whose join proved one of
   these keys (his player key's signature, netmet_player_sign; the private half never leaves his machine) is that
   administrator at once, without a password. The super-administrator or the host gives a connected driver's key a right
   with /adminkey <name> [admin|super|none], written to the file. The list goes to the backup with the server's state:
   the rights survive a migration (the machine that takes the server keeps them for the session, its own file untouched). */
#define AKEY_MAX 32

typedef struct AKey {
    uint8_t level, key[32];
    char name[NET_NAME_MAX + 1];
} AKey;

#define BOOK_MAX 64

/* net.c: the session's state, its sockets, its slots, its opening and closing */
void net_say(const char *fmt, ...);
extern Opt g_opt[];
extern const int g_opt_count;
extern const char *const k_rule_key[NET_RULES];
void keep_set(const char *key, float v);
extern char g_game_name[NET_GAME_MAX + 1], g_join_password[64], g_admin_password[64], g_motd[96], g_super_password[64];
extern char g_profile_dir[PATH_CAP];
void opt_set(const char *key, float v);
extern int g_room_max;
int downloads_asked(void);
float own_hz(void);
float hz_with(unsigned other);
float rate_rtt(float rel, float *clk);
float relay_bytes(int n);
double due_next(double due, double iv, double now);
float usable_peer(float kbps);
extern int g_role;
extern int g_sock, g_qsock, g_lsock;
extern uint16_t g_game_port;
extern int g_loop_only;
extern PlatAddr g_bind;
extern uint8_t g_identity[32];
extern char g_build[NET_BUILD_MAX + 1];
extern NetServerInfo g_si;
extern Peer *g_peer;
extern Peer g_srv;
extern Slot g_slot[NET_SLOTS];
extern int g_own_slot;
extern int g_host_own;
extern int g_ded;
extern int g_bye_next;
int own_slot(void);
extern uint8_t g_sess_sk[64], g_sess_pk[32];
extern float g_hold_s;
extern uint8_t g_own_secret[16];
extern int g_close_all;
extern uint8_t g_secret[16];
extern int g_next_node;
extern int g_join_state;
extern char g_join_why[128];
extern uint8_t g_nonce[16], g_cookie[16];
extern double g_join_t0, g_hello_t;
extern int g_joined_sent, g_ready_sent;
extern char g_password[64];
extern uint8_t g_c_secret[NETAUTH_KEY], g_c_pub[NETAUTH_KEY], g_s_pub[NETAUTH_KEY];
extern uint8_t g_box_nonce[NETAUTH_NONCE], g_box_mac[NETAUTH_MAC], g_box[NETAUTH_PROOF];
extern int g_s_password, g_box_made;
extern uint8_t g_chan[NETAUTH_KEY], g_sess_c_pk[32];
extern int g_chan_ok;
extern CarWayBack g_back;
extern int g_ret_bye;
extern PlatAddr g_ret_to;
extern ReturnKey g_ret_pw;
extern JoinedServerKey g_upw;
extern uint8_t g_jsecret[16];
extern int g_jsecret_ok, g_hold_c;
extern uint32_t g_seal_n;
extern uint8_t g_kx_key[NETAUTH_KEY], g_pw_salt[NETAUTH_SALT], g_pw_key[NETAUTH_KEY];
extern int g_pw_on;
extern PasswordFailures g_pwfail[PWFAIL_MAX];
extern int g_ride, g_swap_mode, g_swap_slot, g_swap_pit;
extern HostRide g_hp;
extern float g_rtt, g_rtt_best;
extern double g_pending_shift;
extern int g_synced;
extern NetFlowRate g_own_rate;
extern float g_own_hz;
extern unsigned g_own_sent_n;
extern float g_clk_rtt;
extern int g_xout_n;
extern ServerList *g_list;
extern int g_list_n, g_list_cap;
extern uint32_t g_list_nonce;
extern double g_list_sent;
extern const char *const k_lq_name[];
extern ListQuery *g_lq;
extern int g_lq_n, g_lq_cap;
extern double g_list_t0;
extern int g_list_first;
extern int g_test_list, g_unreach_n;
extern int g_gate_asked, g_gate_done, g_symmetric;
extern unsigned short g_public_port, g_public_port6;
extern uint8_t g_sid[8];
extern char g_matchmaker[64];
extern int g_matchmaker_port[2];
int sid_set(const uint8_t sid[8]);
int own_server(const uint8_t sid[8], const uint8_t *key, size_t key_bytes);
extern double g_join_click_t;
extern int g_join_way;
extern unsigned g_cars_sent, g_cars_recv, g_dropped, g_refused_pk;
extern uint64_t g_fl_out, g_fl_in, g_fl_bytes_out, g_fl_bytes_in;
extern double g_stats_t;
extern double g_rate_out, g_rate_in;
extern int g_gap;
extern int g_test_host, g_test_lan, g_test_kick_done, g_test_leave_done, g_test_chat_done, g_test_drive, g_drive_serial;
extern int g_test_run;
extern float g_test_ride, g_test_swap, g_test_swap_v;
extern int g_test_ride_host;
extern float g_test_kick, g_test_leave, g_test_chat_at, g_test_quit;
#define TEST_SILENT_MAX 16
extern float g_test_silent[2 * TEST_SILENT_MAX];
extern int g_test_silent_n;
extern float g_test_pit;
extern int g_test_cheat;
extern float g_test_cheat_t;
extern float g_test_cut, g_test_cut_len;
extern int g_test_cut_on, g_test_retake;
extern float g_test_vanish;
extern int g_join_n;
extern TestSay g_test_say[SAY_MAX];
extern int g_test_say_n;
extern char g_test_join[96], g_test_name[NET_NAME_MAX + 1], g_test_chat[NET_CHAT_MAX + 1],
    g_test_kick_name[NET_NAME_MAX + 1];
extern NetCarParams g_params;
extern GoneDrivers g_gone[GONE_MAX];
extern int g_gone_n;
void refused(const char *where);
extern int g_host_serial;
extern int g_srv_kind, g_srv_how, g_srv_serial, g_follow_serial;
/* The race session's serial as the messages carry it: its low 16 bits. */
static inline int net_session_serial(void) {
    return (int)(race_session_serial(0) & 0xFFFFu);
}
extern int g_ctl_ok, g_grid_edited;
extern NetStandings g_grid_sent, g_stand_sent;
extern int g_ctl_in_ok;
extern double g_lost_t;
void server_gone(const char *line);
extern DedicatedRejoin g_rejoin;
void rejoin_note(void);
void rejoin_to(const PlatAddr *a);
void identity_make(void);
int addr_eq(const PlatAddr *a, const PlatAddr *b);
void addr_text(const PlatAddr *a, char *out, size_t cap);
int v6_on(void);
int open_sock(int port, int broadcast);
void send_raw(int sock, const PlatAddr *to, const uint8_t *d, int n);
void send_msg(Peer *p, int type, const uint8_t *payload, int len);
int send_rel(Peer *p, int type, const uint8_t *payload, int len);
void send_bare(int sock, const PlatAddr *to, int type, const uint8_t *payload, int len);
void flush_conn(Peer *p, double now);
void slot_clear(int s);
void slot_garage(int s, int *pit, int *spot);
void map_build(void);
int slot_of_ai(int ai);
void vehicle_of(int s, NetVehicle *v);
int slot_by_vslot(int v);
int slot_free_for(int v);
void host_slots(void);
void build_si(void);
Peer *peer_by_addr(const PlatAddr *a);
Peer *peer_by_slot(int s);
int peers_on(void);
void cookie_of(const PlatAddr *a, const uint8_t nonce[16], long bucket, uint8_t out[16]);
void join_keys(const uint8_t cookie[16], const uint8_t client_pub[NETAUTH_KEY], uint8_t secret[NETAUTH_KEY],
               uint8_t pub[NETAUTH_KEY]);
double pw_wait_left(const PlatAddr *a, double now);
void pw_failed(const PlatAddr *a, double now);
void pw_ok(const PlatAddr *a);
void client_proof(const NetChallenge *c);
void refuse(const PlatAddr *to, int reason, const char *text);
int banned(const PlatAddr *a, const char *name, uint16_t uid);
void dl_log(const char *line);
int dl_send(int peer, const uint8_t *pl, int n);
int dl_raw(int peer, int type, const uint8_t *pl, int n);
int dl_room(int peer);
int dl_known(int kind, const char *name);
void dl_items_update(void);
void host_hello(const PlatAddr *from, const uint8_t *p, int n);
void send_session(Peer *pe);
int resolve_host(const char *host, PlatAddr *a);
int split_host(const char *address, char *host, size_t cap, int *port);

/* net_cars.c: the cars: in use, crossings, pit stops, damage, states, effects, remote cars */
int used_on(void);
extern UsedCarsServer g_usrv;
int used_build(NetUsedCar *car);
void used_parts(const NetUsedCar *car, int n, uint32_t nonce, Peer *pe, int sock, const PlatAddr *to);
void used_frame(double now);
extern UsedCarsClient g_ucl;
void used_forget(void);
void used_in(const NetUsed *u);
void host_join(const PlatAddr *from, const uint8_t *p, int n);
void broadcast_rel(int type, const uint8_t *pl, int n, const Peer *except);
void send_vehicle_all(int s, const Peer *except);
void host_garage_watch(void);
void host_ready(Peer *pe, const uint8_t *p, int n);
void host_ready_take(Peer *pe, const NetReady *r);
void host_check(Peer *pe, const uint8_t *p, int n);
int file_sums(NetCheck *c, const char *veh_file);
void sc_cross(int line, double crossing);
void cross_in(const NetEvent *e);
void send_crossings(void);
void stops_frame(double now);
void stop_in(const NetEvent *e, const uint8_t *pl, int len, const Peer *from);
extern double g_dmg_ev_out, g_dmg_b_out, g_dmg_ev_in;
void damage_frame(void);
void damage_in(const NetEvent *e, const uint8_t *pl, int len, const Peer *from);
void decode_car(const NetCar *c, NetCarState *st);
int sample_slot(int s, int car);
void host_cars_in(Peer *pe, const uint8_t *p, int n);
void client_cars_in(const uint8_t *p, int n);
void fx_in(const NetEvent *e, const Peer *from);
void fx_flush(void);
void relay(Peer *pe, double now);
void client_send_car(double now);
void remote_kick(int index, int by, const float dv[3], const float dw[3], const float dp[3]);
void contact_watch(void);
int remote_pose(int index, double clock, AiRemote *o);

/* net_admin.c: events, chat, commands, the administrators, the votes */
void show(const char *line);
void system_message(const char *text);
const char *slot_name(int s);
void reply(Peer *to, const char *line);
void mass_apply(int s, int kg);
void results_names_watch(void);
void mass_watch(void);
extern AKey g_akey[AKEY_MAX];
extern int g_akey_n, g_akey_file;
void akeys_load(void);
void admin_by_key(Peer *pe);
int seal_send(const char *text);
void host_chat(Peer *pe, const uint8_t *p, int n);
void host_seal(Peer *pe, const uint8_t *p, int n);

/* net_ready.c: the race's start when every driver is ready (~MP Ready Start, protocol 23) */
extern float g_test_ready;
void ready_start_send(Peer *only);
void ready_start_host_frame(void);
void ready_start_client_frame(void);
void ready_start_in(const NetEvent *e, Peer *from);
void ready_start_take_over(void);
void ready_start_reset(void);
/* the server: its race's start still waits (a joiner then gets a car) */
int ready_start_open(void);

/* net_swap.c: passengers and driver swaps */
void host_ride(Peer *pe, const NetEvent *e);
void host_swap(Peer *pe, const NetEvent *e);
void pit_swap_watch(void);
void client_swap_in(const NetEvent *e);
void swap_frame(void);
void drop_peer(Peer *pe, const char *why, int announce);

/* net_race.c: the weather, the setups, the cheating checks, the re-simulation, race control */
extern int g_wx_serial;
extern int g_wx_in_ok, g_wx_in_state_ok, g_wx_applied;
void host_weather(Peer *only);
void host_weather_watch(double now);
void client_weather_apply(void);
void weather_in(const NetEvent *e);
extern NetSvmRx g_svm_crx;
void host_svm(Peer *pe, const uint8_t *p, int n);
void client_svm(const uint8_t *p, int n);
void host_fixed_watch(void);
void nc_peer_gone(const Peer *pe, const char *why);
void nc_session(const char *why, int close);
void nc_state(Peer *pe, const NetCar *c);
void nc_cross(Peer *pe, const NetEvent *e);
void resim_state(Peer *pe, const NetCar *c);
void resim_host_frame(double now);
void host_rpwin(Peer *pe, const uint8_t *p, int n);
void client_rpask(const uint8_t *p, int n);
void resim_client_frame(double now);
void send_event(Peer *only, NetEvent *e);
void host_control(double now, Peer *only);
/* protocol 24: the car each driver follows (race control for one driver; net_race.c) */
void host_follow(Peer *only);
void follow_in(const NetEvent *e);
void follow_reset(void);
void host_grid(Peer *only);
void host_standings(double now, Peer *only);
void standings_in(const NetEvent *e);
void status_watch(void);
void status_in(const NetEvent *e);
void admin_in(const NetEvent *e);
void control_in(const NetEvent *e);
void send_session_ev(Peer *only);
void host_session_watch(void);
void host_auto_advance(double now);
void client_session_follow(void);

/* net_migrate.c: the server that moves, the two machines' return, the driver who comes back */
extern int g_mg_peer, g_mg_keyed, g_mg_reach;
extern double g_srv_gone_t;
void mg_reset(void);
int mg_key_proved(const NetJoin *j);
void mg_join_retake(NetJoin *j);
Peer *mg_peer_by_token(uint32_t token);
void mg_name_send(Peer *only);
int mg_handover(void);
void mg_host_frame(double now);
void mg_host_in(Peer *pe, const uint8_t *p, int n);
void mg_client_in(const uint8_t *p, int n);
int mg_server_moves(void);
int mg_stranger(const PlatAddr *from, const uint8_t *d, int n);
int mg_backup_frame(double now);
void mg_ret_frame(double now);
int mg_probe_home(const PlatAddr *from, const NetHeader *h, const uint8_t *p);
int back_slot(const NetJoin *j);
int car_hold(int s, const PhysInner *in);
int back_ready(Peer *pe);
void hold_frame(double now);

/* net_client.c: the client's car, session and clock */
void cap_aids(void);
void co_take(Slot *sl, const NetVehicle *v);
void host_own_drivers(int s);
void client_vehicle(const NetVehicle *v);
void client_vehicle_add(const NetVehicle *v);
void client_garages(void);
/* A DRIVE held by net_drive_waits_garage done once the client's own garage is known. */
void client_drive_held(void);
void client_session(const uint8_t *p, int n);
void client_verify(const uint8_t *p, int n);
void clock_frame(double now);
void client_clock(const NetClock *c);

/* net_receive.c: the datagrams received */
void host_datagram(const PlatAddr *from, const uint8_t *d, int n);
void client_datagram(const PlatAddr *from, const uint8_t *d, int n);
extern int g_list_rdv_n, g_list_intro_n;
void query_in(int sock, const PlatAddr *from, const uint8_t *d, int n);

/* net_list.c: the server list, its queries */
void list_shown(int k);
int lq_take(const PlatAddr *from, ListQuery *asked);
int list_query(const PlatAddr *q, int source);
int list_who(int k, ListWho *who);
int way_open(int way);
int list_open(void);
void list_permanent_ask(void);
void list_server_row(const ListRow *row);
void list_server_live(const ListWho *who, int players, int session);
void list_server_gone(const ListWho *who);
void list_changed(void);
void list_socket(void);
void list_frame(double now);

/* net_listfile.c: the signed file of the list servers' addresses. listfile_ask: the kept copy read once, the site asked
   when it is time; listfile_awaited: its answer is awaited and no list server of a file is known meanwhile;
   listfile_frame: 1 when a newer file came; listfile_now: the one in use (its number 0: none) */
extern char g_test_listsite[160], g_test_listkey[80];
void listfile_ask(double now);
int listfile_awaited(void);
int listfile_frame(void);
const ListFile *listfile_now(void);

/* net_listserver.c: the list server, the hosting test, the router */
extern char g_test_listserver[160];
extern int g_rsock, g_tsock[2], g_reach, g_reach6;
int internet_v6(void);
void internet_start(void);
void announce_frame(double now);
void announce_over(double now);
int my_game_port(void);
void reach_start(int from_page);
void reach_over(void);
void gate_log(const char *line);
void ways_frame(double now);

/* net_internet.c: the simulated routers of the tests, the open servers' introductions, the favourites */
extern NetBookmark g_book[BOOK_MAX];
extern int g_book_n;
extern PlatAddr g_nat;
extern int g_nat_on;
extern char g_test_gateway[40], g_test_gateway6[64];
extern int g_test_router, g_test_reach;
int nat_wrap_send(int sock, const PlatAddr *to, const uint8_t *d, int n);
int net_recv(int sock, PlatAddr *from, uint8_t *d, int cap);
extern PlatAddr g_join_via[NET_INTRO_MAX], g_join_target;
extern int g_join_via_n, g_join_intro_n;
extern ListWho g_join_target_who;
extern double g_join_intro_t;
int introduced_of(const PlatAddr *q, PlatAddr *via, PlatAddr *game);
void introducer_add(const PlatAddr *q);
void intro_mine(const PlatAddr *q);
void intro_tell(NetSession *s);
void intro_register(void);
int intro_ask(int sock, int which, const PlatAddr *target, const ListWho *who);
void introductions_frame(double now);
void introductions_over(void);
void nat_send(int sock, const PlatAddr *to, const NetNat *m);
void nat_put(NetNat *m, int b, const PlatAddr *a);
void nat_get(const NetNat *m, int b, PlatAddr *a);
void nat_in(int sock, int which, const PlatAddr *from, const uint8_t *p, int n);
int addr_usable(const PlatAddr *a);

/* net_crews.c: the pit crews online (docs/MULTIPLAYER.md, "The pit crews online"): this machine's crew packs read at
   its server's opening (with the session's forcing, ~MP Force Pit Crews) or at its join's start; the server's
   information's crews; the client's prints in its JOIN; the server's refusal of other packs (0, the refusal sent); the
   client's session's forcing and the server's packs in its journal. */
void crews_host_start(void);
void crews_join_start(void);
void crews_si(NetServerInfo *s);
void crews_join(NetJoin *j);
int crews_join_ok(const PlatAddr *from, const NetJoin *j);
void crews_session(const NetServerInfo *si);

/* net_rendezvous.c: the rendezvous of a list and of a join */
const char *way_text(int way, int si_way);
int rdv_target(const PlatAddr *to, int session, double now);
void rdv_reached(const PlatAddr *from, int session);
void rdv_peer(const PlatAddr *player, int session);
void rdv_punch_met(const PlatAddr *to);
void rdv_punch_session(const PlatAddr *to);
void rdv_symmetric(void);
void rdv_join_begin(const PlatAddr *server);
void rdv_joined(const NetSession *s);
int rdv_last_port(const PlatAddr *server);
int rdv_join_queries(PlatAddr out[2]);
int rdv_join_steps(double now);
void rdv_answered(const PlatAddr *session, const char *by);
void rdv_nat_in(int sock, const PlatAddr *from, const NetNat *m);
void rdv_reset(void);
void rdv_frame(double now);

/* net_models.c: a joining car's model made on the models' load thread before it joins */
int net_model_wait_driver(const Peer *pe, const NetReady *r);
int net_model_wait_car(const NetVehicle *v);
int net_model_temp_shown(void);
void net_models_frame(void);
/* race_add_remote with the folders' listings kept meanwhile (fsutil.h fs_cache_begin): the same car added, its files
   found without listing a folder again for each one (the talent's RCD files, the physics' files). */
int net_field_add_remote(void);
