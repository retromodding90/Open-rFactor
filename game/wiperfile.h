/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The wipers of one car model, a port's file (docs/MODDING_WIPERS.md; PORTING "The wiper tool (the port's own)"). A
   model is one GEN (every VEH that draws it). Written by the wiper tool (cartool +wipertool, wipertool.c) in the port's
   folder (plat_wipers_dir: <the GEN's path under GameData/Vehicles, '\' and '/' as '_'>.ini, wiper_file_name), or by a
   modder beside the GEN (<GEN name>.wipers.ini); the first found is read. A model whose own files declare the game's
   wipers (WIPERLEFT or WIPERFIGHT with WiperRates, spec_retros_cockpit 5) keeps them: the port's file is not read.
   As many blades as the file holds ([Blade1], [Blade2] ...; WIPER_BLADES_MAX at most, against a damaged file; a file of
   the first tool, two blades and no Game= key, reads as before). Each of two kinds (its Mode=, else the file's):
   - mesh: a piece of the car turned as the game turns WIPERLEFT and WIPERFIGHT (from the first angle to the second at
     an even speed and back, whatever the weather): an instance of the model, or faces detached from its meshes (one or
     several, WIPER_MESHES at most: an arm and a rubber modelled apart are one blade);
     about the blade's axis through its pivot; the piece can be moved and turned first (Move=, Turn= about Centre=);
     in one block, or, with DoubleArm=1, jointed: its arms alone turn, each about its own pivot, and the rest (the
     blade, its mount, the bar between two blades) goes with their ends without turning on the glass (wiperarm.h);
   - shader: the port's drawn blade (~Rain Wipers), laid where the file says, moved by the port's rule (switched by
     the rain, its period the rain's unless the file gives a speed).
   Each lays the wiped surface on its glass: the sector between the reach's two radii swept by the blade. Only two
   blades can become the game's WIPERLEFT and WIPERFIGHT at a mod's export (Game=1, the first two so marked; the real
   game never turns WIPERREAR): the others turn in Open-rFactor only, through the file the export ships beside the GEN.
   A blade may wait Delay= seconds behind the others. A [Glass] section chooses the glass the rain falls on (~Rain
   Windscreen), a part at a time (WiperGlass): a file without it leaves the port's own finding as it is. Pure text
   functions: no file is opened here. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define WIPER_BLADES_MAX 64 /* blades a file may hold: a damaged file's count stops there */
#define WIPER_GAME_BLADES 2 /* of them, those the export makes the game's (WIPERLEFT, WIPERFIGHT) */
#define WIPER_FACES_MAX 4096 /* a blade's faces, all its meshes' together */
#define WIPER_MESHES 16      /* the meshes a blade's faces are detached from */
#define WIPER_GLASS_MAX 64   /* the parts a file's [Glass] names */
#define WIPER_MODE_NONE 0
#define WIPER_MODE_MESH 1
#define WIPER_MODE_SHADER 2
/* The views a blade is drawn in (WiperBlade.view): both (the cockpit draws the outside's blade too), the outside's
   only, the cockpit's only (the cockpit's own model of a wiper: a car drawing one wiper outside and another in its
   cockpit has a blade of each, each hidden from the other's view) */
#define WIPER_VIEW_BOTH 0
#define WIPER_VIEW_OUTSIDE 1
#define WIPER_VIEW_COCKPIT 2

/* A face of a mesh: its primitive (the rank of the mesh's primitives as gmt.c keeps them) and its triangle there. */
#define WIPER_FACE(prim, tri) (((uint32_t)(prim) << 20) | ((uint32_t)(tri) & 0xFFFFFu))
#define WIPER_FACE_PRIM(f) ((int)((f) >> 20))
#define WIPER_FACE_TRI(f) ((int)((f) & 0xFFFFFu))

/* One of the meshes a blade's faces are detached from. */
typedef struct WiperMesh {
    char file[64]; /* its MeshFile */
    int n;         /* the faces the blade takes from it (one at least) */
} WiperMesh;

/* What a face of a jointed blade (DoubleArm=) is: the piece its arms carry, or one of them */
#define WIPER_ROLE_CARRIED 0
#define WIPER_ROLE_ARM 1
#define WIPER_ROLE_ARM2 2
#define WIPER_ROLES 3
/* How a jointed blade is held (Linkage=): as its arms are found to be (wiper_arms_make), or the file's own word */
#define WIPER_LINK_AUTO 0
#define WIPER_LINK_KEPT 1
#define WIPER_LINK_TURNS 2

typedef struct WiperBlade {
    char instance[32];  /* mesh: the model's instance turned as this blade ("" none, or a blade of faces) */
    int nmesh;          /* mesh: the meshes its faces are detached from (0: a blade of no face) */
    WiperMesh mesh[WIPER_MESHES];
    int nfaces;         /* its faces, all its meshes' together */
    uint32_t face[WIPER_FACES_MAX]; /* WIPER_FACE: the first mesh's, sorted, then the second's... (wiper_mesh_faces) */
    uint8_t role[WIPER_FACES_MAX];  /* a jointed blade: WIPER_ROLE_* of each of them, at the same rank */
    int jointed;        /* DoubleArm=1: its arms turn, the rest goes with their ends (0: turned in one block) */
    float pivot2[3];    /* jointed: the second arm's turn centre (car space, m); as pivot: an arm alone */
    float end[3], end2[3]; /* jointed: where each arm holds the carried piece, in the model's pose (car space, m) */
    int link;           /* jointed: WIPER_LINK_* */
    float pivot[3];     /* the turn's centre, car space (m) */
    float axis[3];      /* the turn's axis (unit; mesh: the game's y unless set) */
    float rest[3];      /* shader: the blade's way from the pivot at its first angle (unit, across the axis) */
    float angle[2];     /* degrees: from the first to the second and back, the second above the first or below it
                           (mesh: about the axis; shader: from rest; the game's WiperAngles: wiper_blade_turn) */
    float rate;         /* degrees a second (mesh: the game's WiperRates; shader: 0 the rain's period) */
    float reach[2];     /* the wiped surface along the arm: from, to (m) */
    float width;        /* the wiped band's width either side of the blade's line (m) */
    int kind;           /* WIPER_MODE_MESH or WIPER_MODE_SHADER (the file's Mode= unless the blade's own says) */
    int game;           /* 1: one of the two the export makes the game's (the first two so marked); 0 the port's only */
    char glass[64];     /* the glass it wipes: "" the windscreen, "rear" the rear window, else the glass mesh chosen */
    float delay;        /* seconds it waits behind the others when the wipers start */
    float move[3];      /* mesh: the piece moved (m, car space) */
    float turn[3];      /* mesh: the piece turned about its centre (degrees about x, then y, then z) */
    float centre[3];    /* mesh: the piece's centre as the model holds it (the turn's centre) */
    int view;           /* WIPER_VIEW_*: the views that draw it (a blade of the cockpit's only is never the game's) */
    int outside;        /* a blade of the cockpit's: 1 + the outside blade it is the cockpit version of (0 none; the
                           tool's link, OutsideBlade=, which the drawing does not need) */
} WiperBlade;

/* A part of the car's glass chosen by hand ([Glass], the wiper tool's Glass step): a primitive of a mesh, its faces of one
   material, the unit the rain's glass is found by (spin_rain.c rain_glass_prepare: a part is taken or left whole),
   given the rain (on 1: On=) or left dry (0: Off=) whatever that finding says. The same numbers as a blade's Faces=. */
typedef struct WiperGlass {
    char mesh[64]; /* the MeshFile (every instance drawing it) */
    int prim;      /* its primitive's rank among the mesh's (WIPER_FACE_PRIM) */
    int on;
} WiperGlass;

typedef struct WiperFile {
    int mode;      /* WIPER_MODE_*: the blades' kind unless their own Mode= says */
    int count;     /* blades, 1 to WIPER_BLADES_MAX */
    int cap;       /* the list's room (wiper_file_room) */
    WiperBlade *blade;
    int exported;  /* 1: the launcher exported it into the mod's files (Mods\~Open-rFactor wipers.zip) */
    char gen[260];      /* the GEN under GameData/Vehicles it is for (the tool's file) */
    char vehicle[260];  /* one of its VEH (for the reader) */
    char name[160];
    char date[40];
    int nglass;    /* [Glass]: the parts chosen by hand, the others as the port finds them */
    WiperGlass glass[WIPER_GLASS_MAX];
} WiperFile;

/* The file's list of blades: room for n of them, the new ones the defaults' (0: no memory, or past the bound), count
   as it is; its own copy of another file (0: no memory, `to` left empty); 1 when two files say the same; the list given
   back, the file emptied. A WiperFile starts all zeros. */
int wiper_file_room(WiperFile *f, int n);
int wiper_file_copy(WiperFile *to, const WiperFile *from);
int wiper_file_same(const WiperFile *a, const WiperFile *b);
void wiper_file_free(WiperFile *f);
/* The defaults of a blade (no faces, no instance, the game's y as its axis, 0 to 90 degrees at 90 a second). */
void wiper_blade_default(WiperBlade *b);
/* The rank among the game's two of blade k (0 WIPERLEFT, 1 WIPERFIGHT), -1 a blade of the port's only. */
int wiper_game_rank(const WiperFile *f, int k);
/* The blade's turn as the game has it, always from the smaller angle up to the larger: its axis and its angles
   (degrees) as they are, or, for a blade whose second angle is below its first, the axis turned over and the angles
   counted about it (a turn of -x about the opposite axis is the turn of x about the axis): the same start, the same
   end. 1 turned over. */
int wiper_blade_turn(const WiperBlade *b, float axis[3], float angle[2]);
/* 1 when the blade's piece is moved or turned. */
int wiper_blade_moved(const WiperBlade *b);
/* The piece's placement (column-major 4 x 4, car space): its turn about its centre, then its move. */
void wiper_blade_matrix(const WiperBlade *b, float m[16]);
/* The port's name of the instance of a blade of the port's only (k from 0: "ORWBLADE<k+1>"). */
void wiper_port_name(int k, char *out, size_t cap);
/* The file's text (an INI: [Wipers], [Blade1], [Blade2] ..., [Glass]; ';' or "//" comments) into f, what it held given
   back; 1 when it is one. */
int wiper_file_parse(const char *text, WiperFile *f);
/* The text of f (CRLF lines, with a comment on each key): the bytes written (0 when cap is too small). */
size_t wiper_file_text(const WiperFile *f, char *out, size_t cap);
/* The tool's file name for a GEN given under GameData/Vehicles ("Panoz\Esperante.gen" -> "Panoz_Esperante.ini"). */
void wiper_file_name(const char *gen_rel, char *out, size_t cap);
/* The modder's file beside the GEN: "<GEN name>.wipers.ini". */
void wiper_modder_name(const char *gen_name, char *out, size_t cap);
/* A face list's text ("3:120-140,3:200") and back (sorted, without repeats; the count read, at most cap). */
size_t wiper_faces_text(const uint32_t *face, int n, char *out, size_t cap);
int wiper_faces_parse(const char *text, uint32_t *face, int cap);
/* Two MeshFile names the same file (no case; a folder written before one of them left out). */
int wiper_mesh_eq(const char *a, const char *b);
/* The rank among the blade's meshes of the one named `file`, -1 none of its faces comes from it; its faces' sorted run
   (b->mesh[m].n of them); 1 when `face` is one of mesh m's (m -1: 0). */
int wiper_mesh_find(const WiperBlade *b, const char *file);
const uint32_t *wiper_mesh_faces(const WiperBlade *b, int m);
int wiper_has_face(const WiperBlade *b, int m, uint32_t face);
/* A face of the mesh `file` given to the blade: 1 it is in it now, 0 the blade is full (WIPER_FACES_MAX,
   WIPER_MESHES). Taken off it: a mesh of no face left goes too. The blade without any. */
int wiper_face_add(WiperBlade *b, const char *file, uint32_t face);
/* A jointed blade: what a face of mesh m is (WIPER_ROLE_*; a face that is not the blade's: carried), and that said. */
int wiper_face_role(const WiperBlade *b, int m, uint32_t face);
void wiper_face_set_role(WiperBlade *b, int m, uint32_t face, int role);
void wiper_face_remove(WiperBlade *b, const char *file, uint32_t face);
void wiper_faces_clear(WiperBlade *b);
/* The faces every blade of the file takes from the mesh `file`, sorted (malloc'd, their count in *n); 0 when there is
   none or no memory. */
uint32_t *wiper_file_faces(const WiperFile *f, const char *file, int *n);
/* The [Glass] entry of a mesh's primitive (MeshFile names compared without case, a folder left out), -1 none. */
int wiper_glass_find(const WiperFile *f, const char *mesh, int prim);
/* That part given the rain (on 1), left dry (0) or back to the port's finding (-1: its entry taken out); 0 when the
   list is full. */
int wiper_glass_set(WiperFile *f, const char *mesh, int prim, int on);

/* ---- the export to a car's own files (the launcher, orf_wipers.c): text edits of the game's formats ---- */

/* The game's instances of the two blades (the second as the executable spells it, spec_retros_cockpit 5). */
extern const char *const k_wiper_game_names[WIPER_GAME_BLADES];
/* The cockpit info with the game's keys of the blades (WiperAngles and WiperRates, radians and radians a second, a pair
   per blade in the order left, "fight", rear): the lines that held them replaced, else added at the end; the rest of
   the text kept byte for byte. Returns a malloc'd text (its length in *len), 0 out of memory. */
char *wiper_cockpit_edit(const char *text, size_t n, const float angles[WIPER_GAME_BLADES][2], const float rates[WIPER_GAME_BLADES], int count,
                         size_t *len);
/* The GEN's instance `from` renamed `to` (its "Instance=" line: the first of that name, any case). Each of these edits
   returns the new text (malloc'd, its length in *len, the rest kept byte for byte), 0 when there is nothing to edit. */
char *wiper_gen_rename(const char *text, size_t n, const char *from, const char *to, size_t *len);
/* Every MeshFile=`from` of the GEN made MeshFile=`to` (names compared without case), or only those of the block of
   Instance=`inst` when it is given. */
char *wiper_gen_meshfile(const char *text, size_t n, const char *from, const char *to, const char *inst, size_t *len);
/* The block of Instance=`inst` put inside an instance `axis_name` (Moveable) posed by Orient=(pitch, heading, roll)
   (radians, gmt_pose_rows), so that the game turns it about that instance's y axis (spec_modeles_voiture 3.9: a child's
   world is its pose times its parent's; spec_retros_cockpit 5: the blade's own turn is its heading). */
char *wiper_gen_wrap(const char *text, size_t n, const char *inst, const char *axis_name, const float orient[3], size_t *len);
/* A mesh of a blade added to the GEN: its MeshFile and its LOD range. */
typedef struct WiperGenMesh {
    char file[96];
    float lod_in, lod_out;
} WiperGenMesh;
/* A blade added into the car's root (SLOT<ID>, where the game looks for its wipers), after the block below the root
   that holds MeshFile=`anchor` (after that line when the root holds it): an instance `name` (Moveable) holding its
   nmesh meshes; when `axis_name` is not 0, inside an instance of that name posed by Orient=(pitch, heading, roll)
   (wiper_gen_wrap's rule). */
char *wiper_gen_add(const char *text, size_t n, const char *anchor, const char *name, const WiperGenMesh *mesh,
                    int nmesh, const char *axis_name, const float orient[3], size_t *len);
/* A folder (from the game's root) searched before every other of the GEN: its SearchPath line put before the first one
   (or the first MASFile), so that no file of another folder or archive hides the folder's. */
char *wiper_gen_search(const char *text, size_t n, const char *folder, size_t *len);
/* The game's three angles (pitch, heading, roll; gmt_pose_rows) of a turn whose y row is the unit axis a (no roll), its
   rows in rows (x, y, z rows, 9 floats). */
void wiper_axis_orient(const float a[3], float orient[3], float rows[9]);
