/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the track share and nothing else reads (track.h is the rest of the game's view): the scene's
   requests, batches, materials and instances, the ground's grid, the lines, the sky's and the time of day's state, and
   the functions one track file calls in another. Included last by each of them. */
#pragma once

#define CELL_SIZE 96.0f
#define HAT_CELL 8.0f
#define GRID_SLOTS 128
#define AUX_PLACES 8 /* the game's [AUX] places */

enum { MESH_SKY = 1, MESH_HAT = 2, MESH_COLL = 4, MESH_HIDDEN = 8 };

/* Ground faces steeper than this (normal y) are walls. */
#define GROUND_MIN_NY 0.5f

typedef struct MeshReq {
    char file[64];
    int flags;
    int trigger;
    int pit;        /* pit object id, 0 for none */
    int light;      /* 1 starting gantry, 2 pit-exit light */
    float lod_in, lod_out;
    unsigned vis;   /* VisGroups of its instance and of the instances above it */
    int moveable;   /* Moveable=True instance: never in the fixed collision (spec_circuits 1.4, 4.1) */
    int obj_type, obj_number; /* a free object (objects.c), -1 */
    int dyn;        /* ROTATE, Billboard or Stamp draw group, -1 */
    char name[32];  /* its instance */
    int special2;   /* Special2 of its instance, on the instance's first mesh (a sounding object, spec_son 7); 0 */
    int region;     /* 1 + the region loaded at the load it is a mesh of, when a seen region may hide it
                       (load_region_of); 0 */
    /* Shadows (spec_ombres 1.1 to 1.3): 1 a ShadowCaster, 2 a ShadowObject, whose shadow the scene makes (the instance's
       category); a receiver the scene takes; the line's values and the fixed blot's texture. */
    uint8_t cast, recv;
    ShadowSpec shadow;
    char blot[64];
    /* The sky (spec_ciel; sky_resolve): its instance's record among the sky's blocks (-1), how it follows the camera
       (SKY_XZ, SKY_Y, SKY_DAYROT), the sky entry it is a mesh of and the nearest cloud entry it is shown or hidden with
       (-1), and whether it is that entry's first mesh. */
    int sky_rec;
    uint8_t sky_follow, sky_first, sky_dome;
    int8_t sky_own, sky_under;
    int game_loads; /* the meshes the game has loaded once this one is (its MeshFile lines of kept instances, this one
                       included): the loading screen's count (loadbar.h) */
    /* spec_scene_reflets 1.2, 2, 5.1 (g3). */
    int inst;       /* its instance in the scene's table (ScnInst), -1 */
    uint8_t own;    /* its instance's pose is given by Pos / Orient: it replaces the GMT's own (pivot and turn) */
    uint8_t posed;  /* pose[] moves the vertices (own, or a given pose above it) */
    int8_t reflect; /* Reflect= on its line: 1 TRUE, 0 any other value, -1 none (the GMT's own bit 0x8000000 then) */
    float pose[12]; /* rows 0..2 the turn, row 3 the place (row vectors, as the game): its instance's world */
    /* The scene's lights (spec_eclairage 2.2, 5): the meshes its instance has (inst, above), the glow instance
       NIGHTLIGHT<suffix>GLOW it is in (itself or a parent; "" none). */
    int inst_meshes;
    char glow[24];
    /* The game's order of the fixed collision (spec_collisions_joueur 25): the line's place among its instance's
       MeshFile lines (0 the first), its own CollTarget=True. */
    int mesh_index;
    uint8_t mesh_coll;
    /* The steward's lamps (spec_circuits 11.2): 1 + its lamp in g_lamp (a CautionLight / CautionGlow instance, the pit
       entry's PITLIGHTIN / PITGLOWIN), 0 none; whether it is the lamp's glow. */
    int16_t lamp;
    uint8_t lamp_glow;
    /* A mesh of a group's instance that the port would not read (hidden, without collision): read for the group's bounds
       alone (spec_scene_reflets 6: every vertex of the instance's meshes), never drawn. */
    uint8_t bounds_only;
    /* A HeightFile line's mesh (port choice ~Height Grids, track_hgt.c): file is a grid of heights, made into a mesh at
       the load (req_mesh_parse). */
    uint8_t height;
    /* Its line's DepthPush=(k) (port choice ~Depth Push): its materials drawn with their depth taken (1 + k) times
       farther (shader_depth_push); 0 none. */
    float depth_push;
} MeshReq;

/* Port tool, the track survey (test word "tracksurvey", track_survey_begin / track_survey_write; apps.c
   apps_track_survey, tools/tracksurvey_diff.py): what the scene's reading made of each instance and each MeshFile line,
   the file window, the maps asked for. Kept only while g_survey.on. */
enum {
    SVM_COLL = 1, SVM_HAT = 2, SVM_VISFALSE = 4, SVM_RENDFALSE = 8, SVM_SHADOWOBJ = 16, SVM_SHADOWMADE = 32,
    SVM_DEFORM = 64, SVM_SKY = 128
};
enum { SVW_READ, SVW_DETAIL, SVW_UNREAD, SVW_NOMEM, SVW_NOFILE };
enum { SVS_NONE, SVS_LOADED, SVS_ABSENT, SVS_UNREAD, SVS_EMPTY };
typedef struct SvInst {
    char name[64];
    int parent, depth;
    unsigned vis;
    uint8_t moveable, unrendered, skip, face;
    int8_t obj_type;
    int sinst, mesh0, meshes;
} SvInst;
#define SV_SPOTS 8
typedef struct SvMesh {
    int inst;
    char file[64];
    uint16_t bits;
    uint8_t why, status;
    float lod_in, lod_out;
    int req;
    float sph[4];
    /* A timing trigger's mesh: where its triangles lie (their centres gathered within 50 m), the first SV_SPOTS. */
    float spot[SV_SPOTS][3];
    int spot_n[SV_SPOTS], spots;
} SvMesh;
typedef struct SvWin {
    uint8_t mas, ok;
    char value[120];
    char path[PATH_CAP];
} SvWin;
/* The track survey's state (test word "tracksurvey"). */
typedef struct SurveyState {
    int on;
    SvInst *inst;
    int inst_n, inst_cap;
    SvMesh *mesh;
    int mesh_n, mesh_cap;
    SvWin *win;
    int win_n, win_cap;
    char (*tex)[72]; /* the maps asked for: "<kind><name>", kind 'b' a base map, 'a' an animated one's frame ("aNN:name"),
                        's' another stage's, 'c' a cube map */
    int tex_n, tex_cap;
    int *req_mesh;   /* per mesh request: its SvMesh */
    int req_cap;
} SurveyState;

/* The scene's sounding objects (spec_son 7; track_sound_object): the Special2 instances and the start lights (type
   100), each at the centre of its first mesh. */
#define SOUNDERS 64
/* A sounding object of the scene (spec_son 7). */
typedef struct Sounder {
    int type;
    float pos[3];
} Sounder;

/* Instances drawn with a matrix (spec_circuits 1.8, 4.8; spec_scene_reflets 3, 4): a free object at its dynamic pose,
   a ROTATE instance turning by its law, a Billboard or Stamp instance turned to each view. Their batches are kept out
   of the merged ones. The table grows with the scene (the game has no bound). */
enum { DYN_OBJECT, DYN_ROTATE, DYN_BILLBOARD, DYN_STAMP };
typedef struct Dyn {
    int obj;              /* free object id (objects.c), -1 for a rotation */
    int kind;             /* DYN_* (a free object that is also a ROTATE stays DYN_OBJECT with rot set) */
    int rot;              /* it has a ROTATE law (axis, speed, dur, pause) */
    int axis;             /* 0 x, 1 y, 2 z */
    float speed;          /* rad/s, signed */
    float dur, pause;     /* the sweep's time (s; 1e12: endless) and the pause after it (s) */
    float pivot[3];       /* the instance's place: rotation centre */
    int pivot_set;
    float base[9];        /* the turn its vertices were laid with (rows), undone before the drawn one */
    float ang[3];         /* its Euler angles (pitch x, yaw y, roll z, radians) as the game keeps them */
    float acc;            /* a free object's ROTATE angle added since its pose last changed */
    float obj_last[12];   /* that pose, to see it change */
    uint64_t t0;          /* the sweep's real-time clock start (us) */
    float radius;         /* bounding sphere about the pose (object) or the pivot (rotation) */
    int lod;              /* LODIn / LODOut of its meshes */
    float lod_c[3], lod_in2, lod_out2;
    unsigned vis;
    int first, count;     /* its batches in g_dyn_batch */
    int omni;             /* a mesh of it takes the scene's omni lights (GMT flag 0x4000000, spec_eclairage 2.4) */
    /* A pit crew's or lane worker's instance (track_actor_pose, spec_stands 8.2 to 8.4): shown or not, at its pose (turn
       as rows, the game's row vectors, then the place). */
    int actor, shown;
    float arot[9], apos[3];
    /* A grid hostess's or sign's model (spec_mods_seuls 8): drawn once at each of its poses (turn rows, then the
       place), none while pose_n is 0. */
    float (*poses)[12];
    int pose_n, pose_cap;
} Dyn;

typedef struct TriGrid {
    float *tri;     /* 9 floats per triangle */
    uint8_t *tag;   /* terrain index, or trigger bit */
    uint8_t *pit;   /* pit object id per triangle, 0 for none */
    uint8_t *coll;  /* 1 when the triangle's mesh is CollTarget (the player's collision pass tests it) */
    int count, cap;
    float x0, z0;
    int w, h;
    int *start, *items;
    /* Per triangle: x0, x1, y0, y1, z0, z1, widened by 1e-3 of the extent + 1 mm. A point or segment outside it
       cannot pass the triangle tests below (the ground test accepts at most 3e-4 of the extent outside), so the
       box only skips work: the results are the same. */
    float *box;
    /* Port: per item of the cells (in the order of items), the triangle's box (x0, x1, y0, y1, z0, z1) as ordered
       integers (fkey): the queries reject on it with integer compares, from memory read in sequence, instead of
       reaching the triangle's box through its index. The same comparisons, so the same triangles go on. */
    int32_t *kbox;
    /* The game's order of the fixed collision (spec_collisions_joueur 25), per triangle: its instance among the fixed
       collision instances (g_ci; -1 none) and, packed, its mesh's place in the instance (top 8 bits) and its place in
       the mesh's own list of triangles (low 24 bits). */
    int32_t *ci;
    uint32_t *mt;
} TriGrid;

/* The game's search grid of the scene (searchgrid.cpp; spec_collisions_joueur 25): 8 x 8 cells over the XZ extent of
   the fixed instances with a CollTarget mesh line; a fixed collision instance lies in the cells its sphere's square
   covers (the first mesh's, found by the game's descent), with six slabs when that mesh has more than 75 points. The
   track query meets the instances cell by cell, x then z, each cell's in the scene's order; the last cut met keeps a
   feeler. */
typedef struct CollInst {
    float c[3], r;
    float slab[12];      /* min, max along each of the six directions */
    uint8_t has_slab;
    int rank;            /* the instance's place in the scene (ScnInst index) */
    int ix0, ix1, iz0, iz1;
} CollInst;

typedef struct Batch {
    uint8_t *data;         /* interleaved vertices in its material's layout (rvert_write) */
    uint16_t *idx;
    int vcount, vcap;
    int icount, icap;
    unsigned vbo, ibo;
    int mat;               /* its material in g_mats */
    unsigned tex;          /* base map in place of the material's (signal lamps), 0 */
    int cell;
    float lo[3], hi[3];
    float c[3], e[3];      /* box centre and half extents, for culling */
    float lod_c[3];        /* instance centre; LOD distances are measured from it (a merged lot's: its members' box) */
    float lod_e[3];        /* a merged lot's members' centres: their box's half extents about lod_c (0 for one mesh) */
    int mem, mem_n;        /* a merged lot's members in g_member (~Merge LOD Lots), 0 none */
    float lod_in2, lod_out2;
    int lod;
    int pit;
    int dyn;               /* 1 + its Dyn, drawn with that matrix; 0 for the fixed scene */
    unsigned vis;          /* VisGroups (instance and parents): drawn only when all are in the run mask */
    /* Starting lights and the pit-exit lamp: sequence[state] picks texture frame 0 (off) or 1 (on). */
    unsigned sig_tex[2];
    uint8_t sig[8];
    uint8_t sig_n;
    uint8_t sig_kind;
    uint8_t cloud;         /* a mesh of the sky's entries (spec_ciel: clouds, J, domes, CLOUDY): drawn alone; 0 none */
    uint8_t pitbox;        /* nn of its material PITBOXnn (1..52), 0: another material */
    uint8_t gsign;         /* a grid sign's WCNUMBER (1) or WCFLAG (2) material: its map set per race (spec_mods_seuls 8) */
    uint8_t livery;        /* the crew's or lane worker's generic material (wcpitbody...): 1 + its slot of the game's table,
                              the player's car's map of that slot set once the car is loaded (spec_modeles_voiture 6.7); 0 */
    uint8_t sky_follow;    /* spec_ciel 2.2: SKY_XZ, SKY_Y, SKY_DAYROT (drawn from the sky's list, not g_order); 0 */
    uint8_t sky_dome;      /* a mesh of the SKY instance under SKYBOXI: the dynamic sky's dome (sky.h, ~Dynamic Sky) */
    int8_t sky_own, sky_under; /* its mesh's sky entry, the cloud entry it is shown or hidden with; -1 */
    /* The fixed scene's batches of a material share buffers (a chunk of up to 65535 vertices), their indices in draw
       order: the visible ones of a material are drawn together (port choice, same triangles in the same order). */
    int chunk;             /* -1: its own vbo / ibo (the Dyn batches) */
    int first;             /* its first index in the chunk's index buffer */
    int cpu;               /* the same indices in g_lot_idx */
    int vlo;               /* its first vertex in the chunk (port tool: the vertex span a draw reaches) */
    int piece, piece_n;    /* its pieces in g_piece (0: none), see Piece */
    int brecv, brecv_n;    /* its stretches of g_recv_range for the beams (by lot, then in the lot's order), see RecvMesh */
    uint8_t given_up;      /* its vertices went back to the heap for the collision (lots_give_up): not drawn */
    uint8_t recv;          /* its meshes are ShadowReceiver=True: the shadows' pass draws it again (spec_ombres 1.3);
                              1 a fixed instance's, 2 a Moveable one's (the moveable receivers) */
    int oset;              /* 1 + its meshes' set of omni lights (OSet), 0 none (spec_eclairage 2) */
    int glow;              /* 1 + the night lamp whose glow it is (spec_eclairage 5): drawn while the lamp is on; 0 */
    int anim;              /* 1 + its animated map in g_banim (spec_circuits 11), 0 none */
    uint8_t score;         /* its material's base map is the number pylon's (spec_circuits 11.1) */
    int scg;               /* 1 + the scene's group that draws it (Group=, spec_scene_reflets 6); 0 the ordinary list */
    int region;            /* its meshes' region loaded at the load that a seen region may hide (MeshReq.region): its
                              lots stay apart from the others'; 0 */
    /* A reflection mapper's lot (scg < 0, one mesh each): that mesh's sphere (the file's, else its box's centre and
       farthest vertex), in the lot's vertex coordinates (a Dyn's: before its matrix); radius 0 none. */
    float rs[4];
} Batch;

/* The scene's animated maps (spec_circuits 11; texanim.h): a batch of a material whose base stage plays by itself, or
   of one of the steward's lamps, keeps its animation (one per batch: one per instance and material, as the game keeps
   one per primitive) and the textures of its files, all of them as the game loads them. A seen region's lot keeps one
   too, given back when the region is freed (used 0: the place taken again by the next). */
typedef struct BAnim {
    TexAnim a;
    unsigned *tex;         /* by file number, tex_n of them (the stage's images) */
    int tex_n;
    int lamp;              /* 1 + its lamp in g_lamp, 0 none */
    uint8_t used;
} BAnim;
/* The steward's lamps (Steward::Init): each CautionLight<suffix> instance with the CautionGlow<suffix> of the same
   suffix, and the pit entry's PITLIGHTIN with PITGLOWIN. A lamp is stopped at the load (its files 00 shown), then set
   to a state: 0 held at image 0, n > 0 playing from image n. */
enum { LAMP_CAUTION, LAMP_PITIN };
typedef struct Lamp {
    char name[32], glow[48];
    int kind;
    int want, applied;
} Lamp;

/* The scene's groups (Group=, spec_scene_reflets 6; see scg_resolve): the ways a mesh is drawn, at most this many. */
#define SCG_PATHS 16

/* The scene's shadow casters (spec_ombres 3; shadows.c holds their maps): each mesh written ShadowCaster or
   ShadowObject whose shadow the scene makes keeps its triangles apart, positions and base uv (20 bytes a vertex), one
   draw per primitive. A fixed instance's are in world space; a free object's or a turning instance's follow its Dyn. */
typedef struct CastDraw {
    unsigned vbo, ibo;
    int icount;
    int mat;               /* its material (the base map of a TEXTURE caster), -1 */
} CastDraw;
typedef struct TrackCaster {
    int first, count;      /* its draws in g_cdraw */
    int dyn;               /* its Dyn, -1: where it was loaded */
    int moving;            /* a Moveable instance's: a moving shadow */
    int texture;           /* kind TEXTURE */
    unsigned vis;
    float c[3];            /* its sphere's centre as loaded (a Dyn's: in the Dyn's frame) */
} TrackCaster;

/* The scene's omni lights on the fixed scene (spec_eclairage 2, 3). The game makes each instance's list of lights at
   every view from the sphere of its meshes (GMT flag 0x4000000) and the lights on; the meshes of the fixed scene do not
   move, so each keeps the lights whose sphere touches its own whatever their state (its candidates, in the scene's
   order), and its list is those candidates that are on (the nearest six of more than six), made again when a light
   goes on or off. The meshes with the same candidates (six or fewer) share a set, and so their lots; a mesh with more
   keeps a set of its own (the nearest depend on its centre). The meshes of an instance with several meshes keep sets of
   their own in a group: all of them take, in each view, the list of the last one the view shows (the game's list is
   the instance's, made again for each of its meshes in view). */
typedef struct OSet {
    int cand, n;            /* its candidates: g_oset_cand[cand .. cand + n) */
    float c[3], r;          /* its mesh's sphere (world) */
    int group, next;        /* its instance's group (-1 none) and the next mesh of the group (-1) */
    float lod_c[3], lod_in2, lod_out2; /* its mesh's LOD, as its lots test it (the group's view test) */
    unsigned vis;
    unsigned epoch;         /* omni_epoch() its list was made at, 0 never */
    OmniList list;
} OSet;

/* The fixed scene's meshes as the headlights' beams take them (spec_phares 6.4): the game lists, for each projector,
   the instances whose sphere reaches its volume, and of each the meshes whose own sphere does, with all their material
   groups; the list is made again every 0.1033 s at most. The port's lots mix the meshes of a material by place, so each
   mesh keeps its sphere (RecvMesh) and each of its primitives the stretch of indices it gave to a lot (RecvRange). A
   mesh's sphere is the one about its box's centre (the game's own is not read). */
typedef struct RecvMesh {
    float c[3], r;
} RecvMesh;
typedef struct RecvRange {
    int lot, first, count, mesh;
} RecvRange;

/* Port (the picture does not change): a large batch of the fixed scene is cut into pieces, stretches of PIECE_IDX of
   its indices in their order, each with the box of its triangles. The game tests a mesh as a whole against the view
   (spec_perf 3.2) and so does the port (visible); of a batch that passes and reaches across a side of the view, only
   the pieces that are not wholly outside that side are sent, in the batch's own order. A triangle left out is outside
   the view volume (the test is the batch's own, 5 % wider than the projection): it would have drawn no pixel. What it
   saves is the GPU's vertex work, the limit on the console in a heavy scene (about 33 ns a triangle sent). "nopieces"
   in vita3k.txt (tests): whole batches as before. */
#define PIECE_IDX 384
typedef struct Piece {
    float c[3], e[3];
} Piece;

/* A stretch of indices to draw: in its chunk's index buffer and in g_lot_idx, with the batches it starts and ends in. */
typedef struct Range {
    int first, cpu, count;
    int lot, lot_last;
} Range;
#define RUN_RING 3
/* A frame's list of merged draws (~Lot Run List): its room, indices; the Vita's fixed, the PC's grown to the largest
   frame's draws (run_reserve). */
#define RUN_ROOM_START (160 * 1024)
/* The chunks' figures checked at load and the frame's largest draw (log). */
typedef struct ChunkFigures {
    int chunks, vmax, imax, idx_max, idx_bad, batch_vmax, own;
} ChunkFigures;

/* A material of the scene as the game draws it (spec_shaders 1.3, 6.1): its level's states and program, the texture
   of each sampler. Materials with the same states, program, colours and textures are one. */
typedef struct TMat {
    RMat r;
    unsigned tex[RS_COUNT];
    int base_uv;            /* uv pair of the base map (the fixed pipeline's) */
    /* Animated stages of T0 and T1 (the sky, mode 6, spec 5.9): their frames and playback orders. */
    unsigned frames[2][8];
    uint8_t seq[2][16];
    uint8_t frame_n[2], seq_n[2];
    /* The base stage's texture is a Bink video (a name in .BIK: the jumbo screens; movie.h movie_texture_open), 0 none:
       its picture is taken at each draw (movie_texture), which is also what moves it. */
    int video;
    /* The base stage takes the scene's texture MIRROR (spec_retros_cockpit 1.8): it shows what the rear view's map
       shows (cockpit_mirror_shown). */
    int mirror;
    /* Its depth drawn (1 + depth_push) times farther (a DepthPush=(k) line's material, ~Depth Push; shader_depth_push):
       the same GMT material without the key is another TMat. 0 none. */
    float depth_push;
} TMat;
/* ~Wet Track Look (the port's, not the game's): what the wet look and its lines know of each material of g_mats, beside
   it (not in TMat: the materials' sharing, their batches and their order are the game's, the same dry or wet): a road of
   the track (road: one of the GMT materials it draws is named by a paved and legal block of the TDF, Sound=dry, wet or
   rumble: asphalt, concrete, kerbs; the wet look takes it as asphalt whatever its colour), the first GMT material's name
   and its drawn level's shader (the "wet:" lines). */
typedef struct TMatWet {
    uint8_t road;
    char name[40];
    char shader[40];
} TMatWet;

/* Draw order (spec 6.4): the sky (bucket 0), its blended layers (1), the opaque bucket 3 (plain, then alpha-tested:
   discards cost the tile GPU its hidden-surface removal; the depth test makes the order of opaque surfaces moot), then
   the blended buckets 4, 5 and 7. Within a class: by program, then by material, as the game walks its shaders. */
enum { ORD_SKY, ORD_SKY_BLEND, ORD_OPAQUE, ORD_TESTED, ORD_B4, ORD_B5, ORD_B7, ORD_COUNT };

/* Cells merged for small opaque batches: 4x4 cells (384 m). */
#define MERGE_SHIFT 2
#define MERGE_SMALL 3072

/* PDOORnn, PTENTnn and PITBOX(nn+1) belong to pit nn: an occupied pit has its door open (gone) and its tent and
   box shown; a free pit the reverse. Ids are 1 + kind * PIT_OBJ_PITS + pit. */
#define PIT_OBJ_PITS 52
enum { PIT_DOOR, PIT_TENT, PIT_BOX, PIT_KINDS };

#define TER_MAX 64
#define TER_MATCH_MAX 192
#define TER_NONE 255
/* A TDF prefix and its terrain. */
typedef struct TerrainMatch { char prefix[24]; uint8_t ter; } TerrainMatch;
/* A material without a [FEEDBACK] block: the port's road (the game leaves it without a block, spec_circuits 8.7). */
static const TrackTerrain k_default_terrain = {.dry = 1.0f, .wet = 0.8f, .bump_len = 10.0f, .legal = 1, .coll_frict = 0.4f,
                                               .sound = TERRAIN_SOUND_DRY, .sparks = 1, .scraping = 1, .wear = 1.0f,
                                               .snd_roll = 17, .snd_skid = 34, .snd_hit = 40, .hit_sound = TERRAIN_SOUND_DRY, .top_speed = 1.0f / 104.0f, .fx_block = -1};
#define PIT_SLOTS 64
#define GARAGE_SPOTS 3
/* AIW waypoints. x,y,z is the dry line (wp_pos + wp_perp * dry latitude); every latitude here counts from wp_pos. */
typedef struct Wp {
    float x, y, z, along;
    float cx, cy, cz, px, py, pz;
    float dry, wet, inlat, outlat;
    float lock_in, lock_out; /* wp_multipathlat where the file puts it: wp_path[0] + the value, from wp_pos */
    float width_l, width_r, far_l, far_r;
    float cut_l, cut_r;      /* wp_dwidth third and fourth values: the cut track margins past the road */
    float coll_l, coll_r;    /* wp_dwidth first and second values: collision left, right */
    float nx, ny, nz;
    float score;             /* wp_score distance into the lap, -1 when the point has none */
    float path0, glat, galpha; /* wp_path[0] as read, wp_groove_lat, wp_galpha (spec_effets 11) */
    int prev, next, link, pit_to;
    unsigned char branch, locked;
    unsigned char wpse;      /* wp_wpse 1 or 7: the pit lane's limit at this point (TrackPoint.wpse) */
    unsigned char pit_side;  /* the waypoint's byte +0x68: its pit lane joins the lap on the side wp_perp points away
                                from (the Automap's offset upwards) */
    unsigned char nonpath;   /* wp_bitfields bit 1: a point off the path (a grid spot, a stall's point) */
} Wp;
/* The GDB's values of the time of day. */
typedef struct TimeOfDay {
    int loaded, ok, yday;
    float lat;
    float amb[4][3], sun[4][3], fog[4][3], range[4];
    float year_f;          /* the game's fraction of the year of RaceDate (spec_meteo 2.2) */
    float shadow_min;      /* ShadowMinSunAngle as a sine (0.325 without the key; spec_ombres 7) */
    float north;           /* NorthDirection, radians */
    int head_req;          /* HeadlightsRequired */
} TimeOfDay;
/* The weather's fog (spec_meteo 3.4). */
typedef struct WeatherFog {
    float dry[3], inter[3], rainy[3];
    float level;
    int have_level, have_inter, have_rainy, have_dens;
    float dens[2];
    float inter_color[3], rainy_color[3], darkness[2];
    int have_inter_color, have_rainy_color, have_darkness;
    float groove_wet;      /* GrooveWidthWet (the wet band), 4 m without */
    float groove_dry, groove_h; /* GrooveWidth (the groove, 4 m without: the port's reading) and GrooveHeightOffset (0) */
} WeatherFog;

/* ---- the sky (spec_ciel.md): declarations; the code is in track_sky.c ----
   The SCN's blocks the sky's search can reach are recorded while it is read (SkyRec: SKYBOXI and what is under it, the
   top-level CLOUDSNY... and CLOUDRNY... instances); sky_resolve finds the game's instances among them and gives each
   mesh its role. SkyEntry: an instance the game handles (J's list, the clouds' lists, the domes, CLOUDY). */
enum { SKY_XZ = 1, SKY_Y = 2, SKY_DAYROT = 4 };
enum { SKYE_J, SKYE_SNY, SKYE_RNY, SKYE_DOME, SKYE_CLOUDY };
#define SKY_RECS 256
#define SKY_ENTRIES 48
#define SKY_LIVE 64
typedef struct SkyRec {
    char name[32];
    int parent, top, close;
    float pos[3];
} SkyRec;
typedef struct SkyEntry {
    int kind, dome, rec;
    int first_req;
    int v0_batch, v0_vert;   /* where its first mesh's vertex 0 went (J's alpha), -1 */
    float xmin, xmax;        /* the CLOUDSNY under SKYBOXI: the x span of its meshes, in their frame */
    int hidden;
} SkyEntry;
/* A batch whose vertices the sky writes again (colours, texture coordinates): its vertices kept. */
typedef struct SkyLive {
    int batch, stride, col, uv, vcount;
    uint8_t *cpu;
    float lx;                /* its instance's x: a vertex's x in its mesh is its x - lx */
    uint8_t first, scroll, dirty;
} SkyLive;
struct TodOut;
struct DrawState;

/* What the light of an hour gives (track_set_time): the sun, its colours, day or night, the brightness, the sky's
   sequence case and weight. tod_ok 0: no Latitude, the SCN's colours stay. */
typedef struct TodOut {
    int tod_ok, day, sky_k;
    float light_dir[3], ambient[3], light_color[3], fog_color[3];
    float bright, sky_f;
    float sun_s, day_s;    /* the sun's height (sine) and the hour in seconds: the domes (spec_ciel 3.3) */
    SkySun sky;            /* the hour's astronomy for the port's dynamic sky (sky.h) */
} TodOut;

/* While the scene's meshes are read, its textures are only listed (port, GPU memory budget): the geometry goes to
   the GPU first, whole, then the maps are loaded at the level their sizes allow (flush_textures). A listed texture
   stands in the materials and lots as TEX_HOLD + its index until then. kind: 0 a base map, 1 a map of another stage,
   2 a cube map. */
#define TEX_HOLD 0x7F000000u
typedef struct TexReq {
    char name[64];
    int frame;
    unsigned sflags; /* the stage's flags (Compressed Textures) */
    uint32_t skey;   /* the stage's colour keys */
    uint8_t kind, mip_mode, keep;
    uint32_t kib[4]; /* what it takes with 0..3 levels more than the game's */
} TexReq;
/* ~Wet Mirror View's view. */
typedef struct WetView {
    GlTarget t;
    int on;
    unsigned frame;
    float view[16], proj[16];
    unsigned color, depth;
    float eye[3];
    float plane;
    unsigned views, fails;
    uint64_t us;
} WetView;

/* ---- the lots' storage while the scene loads (port, newlib heap) ---- The lots grow mesh after mesh, about 43 MiB in
   all at Nuerburg, and are freed once they are in the GPU's buffers. Taken from the heap one by one they lay between
   everything the scene keeps (collision triangles, objects, materials): once freed, the heap had 70 MiB of holes in 1
   700 pieces but none large enough for a big file, and its top rose with each one read later (a 14.5 MiB GMT of an
   opponent, the safety car's 22 MiB one: 120 to 129 MiB of the 128 MiB heap were reached in Vita3K). They are now taken
   from one block reserved before the first mesh is read, a small heap of its own (an mspace, plat_mspace_create), sized
   from the scene's GMT files (LOT_SHARE of their bytes: the lots held 48.0 MiB at most for 112.6 MiB of GMT at
   Nuerburg, 19.6 for 38.3 at Brianza_JR; blocks of LOT_MORE are added when it runs out), and given back whole when the
   lots are sent: a hole every later file fits in. The lots have no block of their own: they are large blocks of the
   heap, which main.c keeps in a space apart from the small ones (the large-block space), whole again once they are
   sent. The block was kept for the session as a scratch block that only the cars' GMT files and the opponents' meshes
   asked from (track_scratch_alloc): 52 MiB of the 128 MiB heap stood empty while everything else (the textures' files,
   the pictures decoded on the CPU, the cockpit faces, the sounds) shared the rest, and the console ran out of heap
   decoding a 4 MiB TGA with 115 MiB "in use" (PORTING "The newlib heap, decoding and raising the textures"). The code
   of the block stays for the test word "lotarena" (vita3k.txt), which sets the two ways against each other. */
#define LOT_SHARE_NUM 9
#define LOT_SHARE_DEN 20
#define LOT_MORE (8u << 20)
/* The game geometry's lots and the load's collision check. */
typedef struct CollisionCheck {
    int meshes;             /* game meshes asked (fixed ground, collision, triggers; free objects) */
    int absent, unread;     /* their files: not in the scene's folders or archives; found but not read */
    int short_meshes;       /* meshes whose triangles are not all in for want of memory */
    int over_meshes;        /* the same because of a table of the port (GMT_MAX_PRIMS, DYN_MAX, the objects' table) */
    int limit;              /* the mesh being adopted met such a table */
    unsigned want, got;     /* triangles in the files read / given to the grids and the objects */
    int nodraw;             /* primitives kept for their triangles, not drawn */
    int tri_refused;        /* triangles a grid's arrays had no room for */
    int grids_failed, grids_slow; /* grids without their cells; without their boxes (same answers, slower) */
    int objects_lost;
    int ground_planes;      /* no memory for the game's ground: the scene's triangles as planes (~Ground Planes 2) */
    int scn_over;           /* MeshFile lines beyond MAX_MESHES */
    int aiw_unread;
    unsigned lots_given, lots_given_kib;
    char names[200];        /* the first files concerned */
} CollisionCheck;
struct Frustum;


/* The scene's instances (spec_scene_reflets 2): the parent, the pose given by Pos / Orient (it replaces the GMT's own). */
typedef struct ScnInst {
    int parent;
    uint8_t own;
    float local[12];   /* rows 0..2 the turn (the game's yaw-pitch-roll of Orient), row 3 Pos */
    /* The game's search grid (spec_collisions_joueur 25): the instance's CollTarget bit (the last CollTarget= value of
       its mesh lines), moveable, a timing trigger; the box of its meshes of the highest level (the grid's extents) and
       that level (-1 none yet); its entry among the fixed collision instances (g_ci, -1). Its index in this table is
       its place in the scene's order. */
    uint8_t coll_bit, moveable, trigger;
    int ext_level;
    float ext_lo[3], ext_hi[3];
    int ci;
    /* Group= (spec_scene_reflets 6): its name in the names' pool while the scene is read (-1); dropped by a VisGroups line
       after its block opened (not loaded); taken by a group (a top-level instance then leaves the ordinary list); the
       groups that took it (g_scg_pair, -1). */
    int name_off;
    uint8_t dropped, taken;
    int scg_head;
    /* Its place (spec_scene_reflets 14.3: the centre of a reflection mapper tracking it): the origin of its first mesh as
       its load posed it (the GMT's own pivot, or the given pose), that mesh's request (-1 none yet); a free object's id
       (-1) and that place from the object's centre of gravity, so that the place follows the object. */
    float place[3];
    int place_req;
    int obj;
    float obj_off[3];
} ScnInst;
/* The scene's keys read beyond the instances. */
typedef struct ScnKeys {
    int plane_on;            /* the scene has a reflecting plane (ReflectPlane, the game's flag 0x400) */
    float plane[4];          /* its normal (normalised) and d */
    int group_method;        /* 0, 0x1000 LinkSingle, 0x2000 Dynamic: with no Group= block, no effect */
    int groups, mappers;     /* Group= and ReflectionMapper= blocks read (none installed; not drawn: spec 5.4, 6) */
    int includes;            /* IncludeFile scenes read */
    int include_fail;        /* an IncludeFile the window has not: the game stops the scene's load in error */
    int rmap_fail;           /* a ReflectionMapper whose TextureSize is not a power of 2: the same */
    int billboards, stamps, own_poses, reflect_meshes, planes_small, zbias, zbuffer_off, rotates, depth_push;
    int unrendered;          /* instances of Render=False on their own line (flag 0x40000), kept */
    int clear[2];            /* View Clear: main view, rear view (0 without the key) */
    float color[2][3];       /* View Color, 0..1 (72, 72, 72 without) */
} ScnKeys;

/* ---- ReflectionMapper= (spec_scene_reflets 5.4) ---- A block's first part (until TrackingIns, which ends it) gives
   Type (PLANAR, SPHERICAL, CUBIC: the default), the side TextureSize (32; a power of 2), UpdateRate (s of real time, 1)
   and StaticSwitch (the radius, 1 m); then each Reflector= line names an instance read before it. The map is a render
   target named RMAP<rank, %03d>TEX: a material of the scene or of a car takes it by that texture name (2D for PLANAR
   and SPHERICAL, a cube for CUBIC). Before each view, once its UpdateRate has run, a mapper that follows a moving
   instance (TrackingIns of a Moveable one, or WORLDREF's car), a PLANAR one, or one never drawn is drawn again: at its
   centre (the instance's place; the origin without one) if the camera is within StaticSwitch of it (a PLANAR one: from
   the main camera, through the scene's plane), with only the Reflect meshes of its Reflector instances whose sphere
   meets its own (radius: its views' far plane x sqrt 2 x tan of half their field), whatever their LOD: CUBIC six views
   of 90.005 degrees (Direct3D's faces, planes 0.3 to 2 000 m, grey 0x808080), SPHERICAL one of 170 x 170 degrees along
   +z (1 to 1 000 m, grey), PLANAR the main camera's (black). The maps are kept from one track to the next (a car may
   still hold one), by rank. */
enum { RMAP_PLANAR = 16, RMAP_SPHERICAL = 32, RMAP_CUBIC = 64 };
typedef struct RmapName {
    char name[64];
    int before; /* instances read before its line: the ones it may find */
} RmapName;
typedef struct Mapper {
    char name[64];
    int type, size;
    float rate, radius;      /* UpdateRate (s), StaticSwitch (m) */
    int head;                /* the block's first part is being read (until TrackingIns) */
    RmapName track;          /* TrackingIns */
    int track_inst;          /* its instance, -1 none */
    RmapName *rname;
    int rname_n, rname_cap;
    int *refl;               /* its Reflector instances (each once) */
    int refl_n;
    float center[3], reach;
    int drawn;               /* drawn once (the game's flag 2) */
    uint64_t last_us;        /* its timer's start (real time) */
    int ok;                  /* its map was made */
} Mapper;

/* GL state last set by draw_batch within one track_draw; -1 forces the first call through. */
typedef struct DrawState {
    int mat;          /* material whose states are set, -1 */
    int prog;         /* 1 a program draws, 0 the fixed pipeline, -1 unknown */
    int textured, test, cull, src, dst;
    unsigned tex;
    unsigned mv;      /* model-view serial the bound program holds */
    unsigned vbo;     /* vertex buffer whose arrays are set for material arr_mat, 0 */
    int arr_mat;
    unsigned ibo;     /* index buffer bound, ~0 unknown */
    int last_prog;    /* program index of the last material (counters) */
    unsigned okey;    /* the omni lights its material was bound with (lit_key), ~0 unknown */
} DrawState;

struct Frustum;

/* Side and far planes of the view volume, as n.p + d >= 0 inside. */
typedef struct Frustum {
    float n[5][3];
    float d[5];
} Frustum;
/* The dynamic sun shadows' state. */
typedef struct SunShadows {
    int on, made, mside; /* made: the cascades' side (-1 none on this machine); mside: their maps' (with the margin) */
    float radius[GFX_SUN_CASCADES], depth[GFX_SUN_CASCADES];
    double world[GFX_SUN_CASCADES][16]; /* world -> the map's coordinates (x, y 0..1) and depth (z 0..1) */
    double anchor[GFX_SUN_CASCADES][3]; /* the lattice's anchor in the world (within half a texel of the eye) */
    float anchor_texel[GFX_SUN_CASCADES]; /* the texel it was set for (0: not yet) */
    float strength, up;
    uint64_t us, us_k[GFX_SUN_CASCADES];
    unsigned frames;
} SunShadows;
#define SUN_RECTS 8
/* A cascade's kept map. */
typedef struct SunKept {
    int ok, side, nrect, full_next;
    float R;
    double md[16], world[16], C[3], f[3], r[3], u[3], cx, cy, cz;
    float m[16], P[16];
    uint64_t sig;
    int rect[SUN_RECTS][4];
    /* since the last "prof" line: frames kept, drawn whole (for the eye, the sun, the signature, the moving casters'
       area or the start), the rectangles drawn again and their texels */
    unsigned kept, drawn, why[5], rects;
    double rect_texels;
} SunKept;
/* ~Rain Car Shelter's cover map. */
typedef struct CarCover {
    int made[GFX_COVER_MAPS], on[GFX_COVER_MAPS];
    float cx[GFX_COVER_MAPS], cz[GFX_COVER_MAPS], reach[GFX_COVER_MAPS], top[GFX_COVER_MAPS], texel[GFX_COVER_MAPS];
    uint64_t us;
    unsigned frames;
    /* The main view's volumes (its pictures: one, or three with SubViews; track_car_cover_view), the map being drawn
       (its index + 1, 0 none), and the cars tested against them since the last "prof" line: drawn into each map, left
       out of sight, left to the map before (wholly in it). */
    Frustum vol[3];
    int vols, drawing;
    unsigned cars_in[GFX_COVER_MAPS], cars_out, cars_inner;
} CarCover;
/* ~Wet Reflections' copies of the screen. */
typedef struct ScreenHistory {
    float view[16], proj[16];
    int have;
    float pview[16], pproj[16], rview[4];
    unsigned color, depth, frame, now, now_frame;
    int sw, sh;
    uint64_t us;
    unsigned copies;
} ScreenHistory;

/* ~Wet Mirror View: the wet ground's own view's field past the main view's (the tangents of its half angles times
   this: the rays a sloping or cambered ground bends), its picture's side to the screen's (half: what a wet, rough
   mirror shows), the share of its half side over which its edges fade. */
#define WV_GUARD 1.15f
#define WV_SCALE 0.5f

/* track.c: the track. */
extern MeshReq *g_reqs;
extern int g_req_cap;
extern SurveyState g_survey;
extern Sounder g_sounder[SOUNDERS];
extern int g_sounder_count;
extern int g_actor[3], g_actor_livery;
extern char g_test_lv_mat[48];
extern int g_test_lv_slot;
extern int g_girl[4], g_sign_loading;
extern float g_girl_low[4];
extern unsigned g_sign_tex[2];
extern char g_girl_mas[4][PATH_CAP], g_girl_dir[PATH_CAP];
extern int g_girl_mas_n;
extern unsigned g_actor_shown, g_actor_draws, g_actor_tris;
extern uint64_t g_actor_us;
extern int g_exit_have;
extern float g_exit_obj[2][3];
extern Dyn *g_dyn;
extern int g_dyn_count, g_dyn_cap;
extern int *g_dyn_batch;
extern CollInst *g_ci;
extern int g_ci_n, g_ci_cap;
extern double g_sg_x0, g_sg_sx, g_sg_z0, g_sg_sz;
extern unsigned g_sg_cut, g_sg_far;
extern BAnim *g_banim;
extern int g_banim_n, g_banim_cap;
extern Lamp *g_lamp;
extern int g_lamp_n, g_lamp_cap;
extern int g_lamp_want[2];
extern unsigned g_banim_steps, g_banim_drawn;
extern int g_rmap_test;
extern TrackCaster *g_tcast;
extern CastDraw *g_cdraw;
extern int g_tcast_n, g_tcast_cap, g_cdraw_n, g_cdraw_cap;
extern unsigned g_blot_tex[64];
extern char g_blot_name[64][64];
extern int g_blot_n;
extern float g_max_shadow_range;
extern float g_sky_fog_distance;
extern OSet *g_oset;
extern int g_oset_n, g_oset_cap;
extern int *g_oset_cand;
extern int g_oset_cand_n, g_oset_cand_cap;
extern int *g_group_first, *g_group_pick;
extern unsigned *g_group_view;
extern int g_group_n;
extern unsigned g_omni_view;
extern OmniList *g_dyn_list;
extern unsigned g_omni_draws, g_omni_lights, g_omni_made;
extern int g_night_mat;
extern RecvMesh *g_recv_mesh;
extern RecvRange *g_recv_range;
extern int g_recv_mesh_n, g_recv_mesh_cap, g_recv_range_n, g_recv_range_cap;
/* A merged lot's member (~Merge LOD Lots, track_build.c merge_lod_lots): the stretch of indices one mesh with a LOD
   range brought to it, from `first` in the lot, that mesh's LOD centre and its box (tested against the view's sides as
   a piece is, when the lot straddles its LOD range). */
typedef struct LotMember {
    float c[3];
    Piece box;
    int first, count;
} LotMember;
extern LotMember *g_member;
extern int g_member_count;
/* The few lots each frame visits by themselves (frame_lots_make, at the upload): the starting lights' and the pit
   exit's (sig_n), and those animated by a steward's lamp. A scene of many lots keeps those visits short. */
extern int *g_sig_lot, g_sig_lot_n, *g_lamp_lot, g_lamp_lot_n;
void frame_lots_make(void);
void merged_lots_free(void);
/* The draw order's cells (track_cells.c, ~Draw Cells): made at the upload, freed at the unload; a view's candidates
   (draw_cells_view: 0 when the cells are not in use) walked by draw_cells_next. */
void draw_cells_make(void);
void draw_cells_free(void);
int draw_cells_view(const struct Frustum *fr, const float eye[3]);
int draw_cells_next(int p);
/* The view's own tests on the lot at position p of the draw order (track_draw.c; the cells' check, "cellcheck"). */
int track_lot_seen(int p, const struct Frustum *fr, const float eye[3]);
/* visible_sides: a merged lot some of whose members are outside their LOD range (each is tested: lot_ranges). */
#define LOT_SPLIT (1u << 8)
extern Piece *g_piece;
extern int g_piece_count, g_piece_cap;
extern Range *g_vis;
extern unsigned *g_chunk_vbo, *g_chunk_ibo;
extern int g_chunk_count;
extern uint16_t *g_lot_idx;
extern uint16_t *g_run_mem[RUN_RING];
extern unsigned g_run_ibo;
extern unsigned g_run_frame;
extern int g_run_slot, g_run_used, g_run_asked, g_run_asked_peak;
extern int g_run_room[RUN_RING];
extern ChunkFigures g_ck;
extern unsigned g_run_peak, g_run_full, g_draw_imax, g_span_max;
extern uint64_t g_span_sum;
extern float g_dbg_view[14];
extern TMat *g_mats;
extern int g_mat_count, g_mat_cap;
extern TMatWet *g_mat_wet;
extern unsigned *g_mat_frame[2];
extern Batch *g_batches;
extern int g_batch_count, g_batch_cap;
extern int *g_batch_slots;
extern int g_slot_cap;
extern int *g_order;
extern int g_order_start[ORD_COUNT + 1];
extern char (*g_tex_name)[72];
extern unsigned *g_tex;
extern int g_tex_count, g_tex_cap;
extern TriGrid g_ground, g_walls, g_trig;
extern HatIn *g_hat_in;
extern int g_hat_in_n, g_hat_in_cap;
extern Hat g_hat;
extern int g_hat_dump;
extern unsigned g_trig_gen;
extern size_t g_vertex_bytes;
extern int g_cur_trigger;
extern int g_cur_pit;
extern unsigned char g_pit_on[1 + PIT_KINDS * PIT_OBJ_PITS];
extern unsigned char g_box_inst[PIT_OBJ_PITS], g_box_mat[PIT_OBJ_PITS];
int pitbox_material(const char *name);
extern TrackTerrain g_ter[TER_MAX];
extern int g_ter_count;
extern TerrainMatch g_ter_match[TER_MATCH_MAX];
extern int g_ter_match_count;
extern char g_gdb_name[64];
extern uint8_t *g_cur_ter;
extern int g_ter_cap, g_cur_mats;
int mat_tables(int n);
extern float g_grid[GRID_SLOTS][4];
extern unsigned char g_grid_on[GRID_SLOTS];
extern int g_grid_count, g_grid_size, g_grid_at;
extern float g_alt[GRID_SLOTS][4];
extern int g_alt_at, g_alt_next;
extern int g_start_loc;
extern float g_teleport[GRID_SLOTS][4];
extern float g_aux[AUX_PLACES][4]; /* the AIW's [AUX] places by LocationIndex, all zero where it gives none */
extern unsigned g_aux_given;       /* bit i: the AIW gives place i */
extern int g_aux_at;               /* the LocationIndex of the lines being read, -1 none */
extern int g_teleport_count;
extern float g_pit[PIT_SLOTS][4], g_garage[PIT_SLOTS][GARAGE_SPOTS][4];
extern Wp *g_wp;
extern int g_wp_count, g_wp_cap;
extern float g_lap_len, g_lap_key;
extern int g_pitlanes;
extern unsigned g_lines_serial;
extern int g_wp_open;
extern float g_wp_pos[3], g_wp_perp[3], g_wp_dry, g_wp_wet, g_wp_in, g_wp_out, g_wp_wl, g_wp_wr, g_wp_fl, g_wp_fr, g_wp_score;
extern float g_wp_cut_l, g_wp_cut_r;
extern float g_wp_coll_l, g_wp_coll_r;
extern float g_wp_normal[3];
extern float g_wp_glat, g_wp_galpha;
extern int g_wp_prev, g_wp_next, g_wp_link, g_wp_branch, g_wp_locked, g_wp_wpse, g_wp_bits;
extern float g_wp_span;
extern TrackAi g_ai;
extern unsigned char g_pit_valid[PIT_SLOTS], g_garage_valid[PIT_SLOTS][GARAGE_SPOTS];
extern int g_pit_count;
extern int g_reverse_pits;
extern int g_race_laps;
extern float g_race_minutes;
extern GlviewScene g_scene;
extern float g_lens_fov, g_lens_near;
extern float g_lens_fov_x, g_lens_far, g_lod_mul;
extern float g_cam_up[3];
extern int g_cam_up_on;
extern float g_detail_f;
extern int g_mirror_next, g_in_mirror;
extern unsigned g_track_run_mask;
extern unsigned g_session_mask, g_day_mask;
unsigned session_mask(int session);
extern TimeOfDay g_tod;
extern float g_bright;
extern float g_sun_sine;
extern float g_lt_amb[3], g_lt_sun[3];
extern int g_lt_tod;
void light_line(char *out, size_t cap);
extern WeatherFog g_wfog;
extern SkyRec *g_srec;
extern int g_srec_n, g_srec_closes, g_sky_named;
extern SkyEntry g_skye[SKY_ENTRIES];
extern int g_skye_n, g_sky_box_rec, g_sky_day_rec;
extern SkyLive g_skyl[SKY_LIVE];
extern int g_skyl_n;
extern int *g_sky_list, g_sky_list_n;
extern int g_sky_mat_named, g_sky_mat;
extern int g_dome_mat[4];
extern float g_sky_speed[2][2];
extern double g_sky_t, g_sky_t_pub;
extern unsigned g_sky_pub, g_sky_done;
extern float g_sky_eye[3];
extern int g_sky_eye_set;
extern float g_sky_far_seen;
extern unsigned g_sky_uploads, g_sky_uploaded_bytes;
extern uint64_t g_sky_us;
extern int g_sky_said;
extern int g_lite_sky, g_lite_now;
extern float g_sky_cam[3];
extern int g_tod_due;
extern TodOut g_tod_step;
extern int g_test_sun_read;
void apply_signals(void);
extern float g_rear_near, g_rear_far;
extern float g_main_view_far;
extern float g_fog_in, g_fog_out, g_fog_density;
extern float g_fog_rain_ext;
extern float g_fog_scale;
extern float g_fog_color[4];
extern int g_fog;
extern int g_scene_loaded;
extern MasSearch g_files;
extern uint64_t g_ld_read_us, g_ld_tex_us;
int floats_after(const char *line, const char *key, float *out, int n);
int starts_key(const char *line, const char *key);
int ints_after(const char *line, const char *key, int *out, int n);
const char *next_line_uncommented(const char *cursor, char *line, size_t cap);

/* ---- What the regions built during a session share (track_regions.c) ---- */

/* A builder's own view of the scene's window (its folders, its archives opened again for it alone: the scene's
   indexes belong to the main thread and are closed at the load's end), made while the window is open. */
typedef struct RegionFiles {
    MasDir *dirs;
    int dir_n;
    MasIndex *src;
    int src_n, src_cap;
} RegionFiles;
void region_files_open(RegionFiles *f);
void region_files_free(RegionFiles *f);
/* A file's bytes, wherever the view finds it (its folders first, then its archives in the window's order, as the
   scene's mas_search_where): blocks of malloc; region_files_text the same ended by a zero. */
int region_files_read(RegionFiles *f, const char *name, uint8_t **data, size_t *size);
char *region_files_text(RegionFiles *f, const char *name);

/* The files of one build, each read once (found 0: not in the window). */
typedef struct RegionFile {
    char name[112];
    uint8_t *data;
    size_t size;
    int found;
} RegionFile;
typedef struct RegionFileSet {
    RegionFile *f;
    int n, cap;
} RegionFileSet;
const RegionFile *region_file_get(RegionFileSet *s, RegionFiles *files, const char *name);
void region_file_set_free(RegionFileSet *s);

/* An instance's pose from its lines, as the scene reads them (scn_instance_line): Pos, Orient, Scale (~Instance
   Scale: scale_on), the last values each gives; a mesh line loaded after them undoes it (posed 0). Applied to a mesh
   as the scene's instance_pose and mesh_pose_move put it. */
typedef struct RegionPose {
    float pos[3], ang[3], scale[3];
    uint8_t posed, scaled;
} RegionPose;
void region_pose_line(RegionPose *in, const char *line, int scale_on);
void region_pose_apply(const RegionPose *in, GmtMesh *mesh);

/* A region's file walked by a builder (region_walk): each top-level Instance= line opens an instance (its pose added
   to poses, line told with REGION_LINE_OPEN, value the instance's name); in its block, its pose lines are read (Pos, Orient, Scale), and line is
   given its mesh lines (REGION_LINE_HEIGHT, REGION_LINE_MESH: value the file's name) and its own Render line
   (REGION_LINE_RENDER: value the key's); a block that is not an instance (a light) is passed over; an instance inside
   another, a moveable one or one of VisGroups refuses the region. Each returns why the region cannot be read (a fixed
   text), 0 when it can. A region refused by its builder (region_refuse_note): why kept for the log, its flag set
   (atomic), the count of refused regions added to. */
enum { REGION_LINE_OPEN, REGION_LINE_POSE, REGION_LINE_HEIGHT, REGION_LINE_MESH, REGION_LINE_RENDER };
typedef struct RegionPoses {
    RegionPose *p;
    int n, cap;
} RegionPoses;
typedef struct RegionWalk {
    void *ctx;
    RegionPoses *poses;
    int scale_on;
    const char *(*line)(void *ctx, const char *p, int kind, const char *value);
} RegionWalk;
const char *region_walk(RegionFiles *files, const char *file, const RegionWalk *w);
void region_refuse_note(const char **why_slot, int *refused, unsigned *count, const char *why);

/* A builder's thread: it takes the regions of its queue one at a time (turn), in the floating-point state of the
   thread that started it. region_queue_put: region i put at the queue's end (first: at its start) and *state set to
   asked; one whose *state is asked already is moved first while it still waits (one being built is left alone).
   region_queue_stop: the thread ended once its turn is over, the queue freed. */
typedef struct RegionQueue {
    Thread thread;
    ThreadSema work;
    ThreadMutex lock;
    ThreadState fp;
    int *item;
    int n, cap, quit, started;
    void (*turn)(int i);
} RegionQueue;
int region_queue_start(RegionQueue *q, const char *name, void (*turn)(int i));
void region_queue_put(RegionQueue *q, int i, int first, int *state, int asked);
void region_queue_stop(RegionQueue *q);

/* Cells of the ground listing the regions whose box (x0, z0, x1, z1: boxes[i * stride]) meets each: made once, then
   the span of cells within big of a point (0 none). The square distance seen from above from a point to a box. */
typedef struct RegionCells {
    float x0, z0, side;
    int w, h;
    int *start, *items;
} RegionCells;
int region_cells_make(RegionCells *c, float side, const float *boxes, size_t stride, int n);
int region_cells_span(const RegionCells *c, float x, float z, float big, int span[4]);
void region_cells_free(RegionCells *c);
float region_box_d2(const float b[4], float x, float z);

/* track_scn.c: the scene file. */
int scn_value(const char *line, const char *key, char *out, size_t cap);
int scn_floats(const char *line, const char *key, float *out, int n);
float scn_depth_push(const char *line);
int pull(const char *name, uint8_t **out, size_t *out_size);
/* Files pull serves before the scene's window, or none (0, 0): a seen region's maps, read by its builder, once the
   window is closed (track_view.c). */
void pull_given(const RegionFile *files, int n);
/* A request's mesh from its file's bytes (track_hgt.c): a GMT parsed (full: gmt_parse_full_owned, which may decrypt
   data in place; else gmt_parse), or a HeightFile's grid made into a mesh (~Height Grids). 1 when there is one. */
int req_mesh_parse(const MeshReq *req, uint8_t *data, size_t size, GmtMesh *mesh, int full);
/* A height grid's mesh (track_hgt.c; PORTING "Large scenes: regions, shared meshes, scaled instances and height grids
   (port choices)"); full: the four uv sets and the colours too; skirts: the file's skirts too (a drawn grid's, never
   the game's ground or collision). */
int hgt_mesh(const uint8_t *data, size_t size, GmtMesh *mesh, int full, int skirts);
/* For the regions loaded while driving (track_drive.c), whose builder runs on a thread of its own: a height grid's mesh
   made with malloc alone, without its material (freed by hgt_mesh_plain_free); the GMT file a grid's header names
   (from its first bytes; the grid's material is that file's first). 1 when there is one. */
int hgt_mesh_plain(const uint8_t *data, size_t size, GmtMesh *mesh);
/* The same mesh for the drawing of the regions seen while driving (track_view.c): the four uv sets, the colours and
   the skirts too, its material the one given (the builder read it from the file the header names; flags: that
   file's). */
int hgt_mesh_full_plain(const uint8_t *data, size_t size, const GmtMaterial *material, uint32_t flags, GmtMesh *mesh);
void hgt_mesh_plain_free(GmtMesh *mesh);
int hgt_material_file(const uint8_t *head, size_t size, char *out, size_t cap);
/* A request whose mesh is game geometry (track.c): the fixed ground, collision and triggers, and the free objects. */
int req_is_game(const MeshReq *q);
/* ~Shared Mesh Files (track_stream.c): the scene's lines counted by file before the meshes load; a copy of a shared
   file's parse taken (1) or not (0: the caller reads the file); the caller's parse kept for the file's next lines; a
   line done (the parse freed after the file's last); the table freed, said in the log. */
void shared_meshes_begin(const MeshReq *reqs, int count);
int shared_mesh_take(const MeshReq *req, GmtMesh *mesh);
void shared_mesh_keep(const MeshReq *req, const GmtMesh *mesh);
void shared_mesh_done(const MeshReq *req);
void shared_meshes_end(void);
/* ~Stream Regions (track_stream.c): the layout's path read from its AIW before the scene; whether a region's box
   (x0, z0, x1, z1) loads, with its Within and Beyond distances (-1: none given); a region's file not found; after the
   scene's reading, the regions loaded while driving read, the log's line and the path freed. */
void stream_begin(const char *gdb_path);
int stream_region_wanted(const float box[4], float within, float beyond);
void stream_region_missing(const char *name);
void stream_end(void);
/* ~Drive Regions (track_stream.c): whether a DriveRegion line's box passes the layout path's rule of its Within and
   Beyond distances (-1: none given: no limit), counted for the log's line. */
int stream_region_drive(const float box[4], float within, float beyond);
/* ~View Regions (track_stream.c): the same for a ViewRegion line. */
int stream_region_view(const float box[4], float within, float beyond);

/* ---- The regions loaded while driving (track_drive.c; PORTING "Regions while driving") ---- */

/* A driving region's collision once built, from its height grids and GMTs: its ground (the game's, its own), its two
   collision grids (the ground faces, the walls), its fixed collision instances. */
typedef struct DriveGround {
    Hat hat;
    TriGrid walls, ground;
    CollInst *ci;
    int ci_n;
    int rank;     /* its place among the scene's driving regions */
    int tri_base; /* its ground's triangle t is tri_base + t in the queries' numbers (the scene's own come first) */
} DriveGround;

/* The regions the steps' queries see at this step, in their order; read by any thread (a set is freed only between
   frames, when nothing reads it). */
typedef struct DriveSet {
    int n;
    const DriveGround *g[];
} DriveSet;

/* The scene's DriveRegion lines (track_scn.c): one kept, its box (x0, z0, x1, z1) and its reach. Then, while the
   scene's window is open, the builder's own view of it made (its folders, its archives opened again:
   drive_regions_prepare, stream_end), the regions' files being read when they are built; once the scene's ground and
   grids are made, the builder started (drive_regions_start, build_grids); freed with the track. */
void drive_region_add(const char *file, const float box[4], float reach);
void drive_regions_prepare(void);
void drive_regions_start(void);
void drive_regions_free(void);
/* The set now (0 without driving regions); the ground holding a triangle number of the queries (the scene's or a
   region's of the set, 0 none) and the triangle's own number there. */
const DriveSet *drive_set(void);
const Hat *drive_tri_hat(const DriveSet *s, int tri, int *local);

/* ---- The regions seen while driving (track_view.c; PORTING "Regions seen while driving") ---- */

/* The scene's ViewRegion lines (track_scn.c): one kept, its box, its reach and the regions it hides once shown (their
   SCN files' names, "(a.scn,b.scn)": regions loaded at the load, or other seen regions). The builder's view of the
   window made while it is open (view_regions_prepare, stream_end), the builder started once the scene is loaded
   (view_regions_start), freed with the track. */
void view_region_add(const char *file, const float box[4], float reach, const char *hides);
void view_regions_prepare(void);
void view_regions_start(void);
void view_regions_free(void);
/* At the load's end (track.c, the AIW read): the seen regions within their reach of the grid's slots and of the
   garages made ready (read, made and given to the graphics card), the session's first camera being near one. */
void view_regions_ready_load(void);
/* After a lost graphics device (track_device_check): the regions shown or being uploaded, whose lots keep no copy,
   freed; read again from their files around the camera before the next frame is drawn. */
void view_regions_device_lost(void);

/* The scene cache (track_cache.c, PORTING "The scene cache"): a static buffer of the scene given to the graphics card
   noted (scene_cache_add, in the upload's order: the chunks, the lots with buffers of their own, the shadow casters);
   at the end of the scene's upload their bytes in a file checked and held, and the graphics' copies let go of
   (scene_cache_end); its hold and list let go of with the track (scene_cache_free). */
void scene_cache_add(unsigned buf, int kind);
void scene_cache_end(void);
void scene_cache_free(void);

/* A region loaded at the load that a seen region may hide (track_stream.c): its name noted by a ViewRegion line read
   before its StreamRegion line (its lots then stay apart from the others': Batch.region); the number of a noted
   region's name (1 + its place, 0 none); a region hidden or shown again (d +1 or -1: hidden while above 0). */
void load_region_note(const char *name);
int load_region_of(const char *name);
void load_region_hide(int region, int d);
int load_region_hidden(int region);
void load_regions_free(void);

/* What a seen region shown draws (track_view.c makes it, track_draw.c draws it). A lot: its own buffers (a Batch whose
   chunk is -1: vbo, ibo, its material, its box), its groups (members of one LOD range one after the other), its order
   class. A group: its members' LOD centres' box and its range (as a merged lot's: members_reach), its members' box,
   its stretch of the lot's indices. A member: one mesh's primitives of the lot's material, its LOD centre, its box,
   its stretch. */
typedef struct ViewMember {
    float c[3];
    Piece box;
    int first, count;
    int set;   /* its mesh's set of omni lights in the region's (ViewSet), -1 none (spec_eclairage 2) */
} ViewMember;

typedef struct ViewGroup {
    float lod_c[3], lod_e[3];
    float in2, out2;
    Piece box;
    int mem, mem_n;
    int first, count;
    int set;   /* its members' one set of omni lights (ViewMember.set), -2 when they have several */
    int glow;  /* 1 + the night lamp whose glow its meshes are (spec_eclairage 5): drawn while the lamp is on; 0 */
} ViewGroup;

/* A seen region's set of omni lights (spec_eclairage 2, as the scene's OSet): the lights whose sphere touches the
   sphere of the meshes that take it (their candidates, in the scene's order, made by the builder), and its list of
   those on, made by the main thread when it draws them after a light went on or off. Six candidates or fewer: the
   meshes with the same ones share it; more: one mesh's, the nearest six to its centre. */
typedef struct ViewSet {
    int cand, n;      /* its candidates: the region's set_cand[cand .. cand + n) */
    float c[3];
    unsigned key;     /* its lots' key while drawn with it (track_draw.c lit_key), the scene's sets each their own */
    unsigned epoch;   /* omni_epoch() its list was made at, 0 never */
    OmniList list;
} ViewSet;

typedef struct ViewLot {
    Batch b;               /* b.anim: its animated map, playing as the scene's (spec_circuits 11.0), 0 none */
    int group, group_n;
    int cls;
    int slot;              /* its material in its region's (track_view.c) */
} ViewLot;

typedef struct ViewDrawn {
    ViewLot *lot;          /* the lots' animated maps step as they are drawn */
    int lot_n;
    const ViewGroup *group;
    const ViewMember *memb;
    ViewSet *set;             /* its sets of omni lights (their lists made as they are drawn) */
    const int *set_cand;
    Piece box;       /* its vertices' box */
    float out2;      /* its farthest LOD range's end (squared) */
    int serial;      /* its build (the sun's kept cascades' signatures) */
} ViewDrawn;

/* The shown regions that are not hidden, for this frame's views (0 none); a view's camera (track_draw.c), which the
   regions are read and freed around when it is the main view's (not a mirror's, a reflection mapper's or the wet
   road's). */
int view_regions_drawn(const ViewDrawn **list);
/* A view's camera, told by track_draw once view_begin has said which view it draws (g_in_mirror and the others):
   told before it, the flag was still the last view's, and the rear view, drawn every frame before the main view,
   kept the main view's eye out, so that the regions followed the car's mirror, not a camera moved away from the car. */
void track_view_eye(const float eye[3]);
/* The lots of the shown regions of order classes [c0, c1) that pass the view's tests, drawn (track_draw.c; never in a
   reflection mapper's view or the wet road's; among the sun's moving casters only the lots whose animated map plays,
   as the scene's, lot_moving); draw_classes: the scene's lots of those classes (draw_range, lit), then the seen
   regions'. */
void draw_view_classes(int c0, int c1, const struct Frustum *fr, const float eye[3], DrawState *st);
void draw_classes(int c0, int c1, const struct Frustum *fr, const float eye[3], DrawState *st);
int mirror_read(const char *name, uint8_t **data, size_t *size, void *ctx);
extern MatRegHold g_matreg;
extern int g_track_matreg_taken;
/* The triangles a HATTarget mesh gives the game's ground: as they are, in the order of the mesh's own list (hat_build
   keeps what the game keeps); without that list, primitive by primitive. */
int req_move(const MeshReq *req, const GmtMesh *mesh, float mv[12]);
/* The move from a mesh's vertices as gmt.c laid them to an instance's own pose (Pos / Orient: the GMT's own pose undone,
   then the given one); req_move's for an instance that gave one. */
void mesh_pose_move(const GmtMesh *mesh, const float pose[12], float mv[12]);
/* An instance's pose (rows, then its place) from its Pos, Orient and Scale (0: none, ~Instance Scale) lines' values. */
void instance_pose(const float pos[3], const float ang[3], const float *scale, float pose[12]);
void move_point(const float mv[12], float *p);
void mesh_move(GmtMesh *mesh, const float mv[12]);
/* The centre of a mesh's vertices' box, where its LOD distances are measured from (track_build.c). */
void lod_centre(const GmtMesh *mesh, float lod_c[3]);
int dyn_new(void);
void rows_ypr(const float r[9], float a[3]);
void sinst_place(int inst, int req_index, const float origin[3]);
void sinst_object(int inst, int id, const float cg[3]);
extern ScnInst *g_sinst;
extern int g_sinst_n, g_sinst_cap;
extern ScnKeys g_scn;
void ypr_rows(const float a[3], float r[9]);
MeshReq *req_room(int count);
int scn_meshfile_lines(const char *text);
int parse_scn(const char *text, const char *scn_dir, MeshReq **reqs, int *count);
/* The meshes of the instances Track Detail leaves out, read for the water map alone (~Rain Shelter, ~Sun Drying):
   their count, the i-th as a request (its file and pose; 0 when it is not drawn after all), given back once the map
   is made. */
int scn_water_count(void);
int scn_water_req(int i, MeshReq *q);
void scn_water_free(void);

/* track_textures.c: the scene's maps. */
void lamps_apply(void);
int borrowed(unsigned tex);
int stage_mip_mode(const GmtStage *g);
extern int g_tex_mips;
extern int g_tex_keep;
extern unsigned g_tex_sflags;
extern uint32_t g_tex_skey;
extern int g_track_tex_skip, g_tex_auto;
extern int g_gpu_test;
extern TexReq *g_tex_req;
extern int g_tex_defer;
int base_file(const char *name, int frame, int step, char *file, size_t cap);
void tex_key(const char *name, const char *kind, char *key, size_t cap);
unsigned texture_for(const char *name, int frame);
void lamps_prepare(MeshReq *reqs, int count);
/* A material whose base stage plays by itself (modes 1 to 4), or any animated material of a steward's lamp (req: the
   mesh's request; 0 for a seen region's, which has no lamp). */
int anim_material(const GmtMaterial *m, const MeshReq *req);
/* The textures of an animated material's base stage, its files 00 to frames - 1 loaded as the game loads them (with
   the stage's mips, reduction and colour keys): a heap array of *n, 0 without memory. */
unsigned *banim_images(const GmtMaterial *m, int *n);
/* The batch's animation (b->anim), as a primitive starts in the game: banim_make loads the images, banim_take takes a
   copy of images (n of them, banim_images'). req as anim_material's. */
void banim_make(Batch *b, const GmtMaterial *m, const MeshReq *req);
void banim_take(Batch *b, const GmtMaterial *m, const unsigned *images, int n, const MeshReq *req);
/* A seen region's lot's animation given back (anim: Batch.anim), and all of them at the track's end. */
void banim_free(int anim);
void banim_free_all(void);
extern int g_wet_view;
extern WetView g_wv;
int banim_drawn(Batch *b);
extern unsigned g_score_shown;
extern unsigned g_view_serial;
extern int g_serial_lent;
void flush_textures(void);
/* The scene material of a GMT material drawn with the depth push depth_push (a DepthPush=(k) line's, 0 none). */
int mat_for(const GmtMaterial *m, float depth_push);
unsigned track_texture_kib(const char *name);
/* After the scene's read: the instances the mappers name, and their maps (made by rank, kept for the run). The map
   texture goes into the scene's table under RMAPnnnTEX (frame 0 and -1 for a 2D map and a stage's map, "cube" for a
   cube), where a material of the scene, or a car's through the scene's names (track_borrow_tex), finds it. */
int tex_room(void);

/* track_build.c: the scene's build at the load. */
extern int g_arena_n;
extern CollisionCheck g_cc;
void cc_name(const char *file, const char *why);
int lot_arena_add(size_t size);
void lot_free_sized(void *p, size_t bytes);
void lot_arenas_free(int keep_first);
int lots_give_up(size_t need);
int32_t fkey(float f);
void hat_in_add(const float *a, const float *b, const float *c, uint8_t ter);
int pit_off(const TriGrid *g, int tri);
void grid_free(TriGrid *g);
void *hat_alloc(size_t bytes);
void hat_dump(const HatCheck *chk, const float *dry, const float *sink);
void grid_build(TriGrid *g);
/* grid_build's work with the caller's allocator (track_drive.c's builder: malloc): its cells and boxes; GRID_SLOW
   without the boxes (the same answers, slower), GRID_FAILED without the cells (no answer). */
enum { GRID_SLOW = 1, GRID_FAILED = 2 };
int grid_cells(TriGrid *g, void *(*get)(size_t bytes, const char *what));
/* A face as the collision sorts it: -1 without area, 1 steep (a wall even in a ground mesh), 0 a ground face. */
int face_steep(const float *a, const float *b, const float *c);
extern int g_live_on;
extern float g_live_eye[3];
const OmniList *oset_lights(int s);
void oset_free(void);
void adopt(GmtMesh *mesh, const MeshReq *req, int req_index);
int order_class(const Batch *b);
int by_program(const void *a, const void *b);
void upload_batches(void);

/* track_gdb.c: the GDB. */
uint8_t terrain_for(const char *material);
void gdb_put(const char *key, const char *text);
int ci_contains(const char *hay, const char *needle);
void tdf_window(int on);
void tdf_load(const char *gdb_path);
int fd_io_write(void *ctx, void *buf, size_t bytes);
int fd_io_read(void *ctx, void *buf, size_t bytes);
void ground_cache_path(const char *scn, char *out, size_t cap, const char *ext);
extern uint64_t g_ground_key;
void ground_load(const char *scn, const MeshReq *reqs, int count, GmtMesh *mesh);

/* track_water.c: ~Standing Water. */
int water_paved(const TrackTerrain *t);
void water_gpu_free(void);
void water_load(const char *scn, const MeshReq *reqs, int count, GmtMesh *mesh);
void water_gpu_params(GfxSunShadow *s);

/* track_ground.c: the ground and the collisions. */
void sg_mesh(const GmtMesh *mesh, const MeshReq *req);
/* A fixed collision instance's entry from its first mesh (its sphere, its slabs past 75 vertices), rank its place in
   the scene's order; its cells of the search grid once the grid is made (sg_finish). */
void sg_inst_make(const GmtMesh *mesh, int rank, CollInst *ci);
void sg_inst_cells(CollInst *ci);
int sg_ci_of(int inst);
void sg_finish(void);
void sg_free(void);
extern unsigned *g_inst_vis;
extern int g_inst_count, g_inst_moveable, g_inst_cap;
unsigned visgroup_mask(void);
int trigger_for(const char *instance);
int pit_object(const char *instance);
int signal_kind(const char *name);
float seg_tri(const float a[3], const float d[3], const float *t, float n_out[3]);
int hat_surface(float x, float z, float y_hint, float *y, float normal[3], const TrackTerrain **terrain, unsigned *tests);
int ground_probe(float x, float y, float z, float up, int any, int *tri, float *gy, float normal[3], const TrackTerrain **terrain,
                        unsigned *tests);

/* track_groups.c: the scene's groups. */
int scg_paths(int inst, int out[SCG_PATHS]);
int rmap_paths(int inst, int *out, int room);
void scg_points(const GmtMesh *mesh, int inst);
extern int g_scn_loads;
extern int g_scg_n, g_scg_cap;
extern int g_scg_method;
extern uint8_t *g_scg_on;
extern int g_scg_twice;
int scg_pool_add(const char *s);
int scg_new(const char *name);
void scg_line(int gi, const char *p);
void scg_note_unread(int inst, const char *file);
void scg_resolve(MeshReq **reqs, int *count);
void scg_bounds(void);
void scg_view(const float eye[3]);
extern int g_refl_draw;
int scg_times(const Batch *b);
int lot_off(const Batch *b);
extern Mapper *g_rmap;
extern int g_rmap_n, g_rmap_cap, g_rmap_swallow;
int rmap_new(const char *name);
void rmap_line(int k, const char *p);
void rmap_resolve(void);
int rmap_tex(unsigned tex);
void rmap_clear(void);
int rmap_lot_in(const Batch *b, const float *mv);
void scg_log(void);
void scg_names_free(void);
void scg_free(void);

/* track_aiw.c: the AI's waypoints file. */
void ai_values_reset(void);
void wp_clear(void);
void parse_aiw(const char *text);
int sibling(const char *gdb_path, const char *ext, char *out, size_t cap);

/* track_pits.c: the pits' people and objects. */
void actors_load(void);
void girls_load(const char *gdb_path);
int slot_of(float (*slots)[4], int count, int index, float pos[3], float *yaw);

/* track_survey.c: port tool, the track survey. */
int sv_inst_open(const char *name, int parent, int depth);
void sv_mesh_line(int inst, const char *file, unsigned bits, float lod_in, float lod_out, int req, int why);
void sv_window(int mas, const char *value, int ok, const char *path);
void sv_tex(char kind, const char *name);
void sv_req_result(int req, int status, const GmtMesh *mesh);

/* track_draw.c: the scene's drawing. */
void dyn_laws(double dt);
int sphere_in(const struct Frustum *fr, const float c[3], float radius);
const struct Frustum *live_frustum(void);
void beam_lists_free(void);
extern float g_view_mv[16], g_dyn_mv[16], g_ffp_view[16];
extern const float *g_track_cur_mv;
extern unsigned g_mv_serial;
void state_reset(DrawState *st);
extern int g_lot_pick, g_sig_dry, g_fp_on;
extern uint64_t *g_sig;
void draw_batch(const Batch *b, DrawState *st);
extern int g_whole_lots;
void draw_range(int s, int e, const struct Frustum *fr, const float eye[3], DrawState *st, int test);
void state_end(DrawState *st);
extern Frustum g_live_fr;
void frustum_build(Frustum *fr, const float eye[3], const float f[3], const float r[3], const float u[3], float fov_y, float aspect,
                   float far_plane);
extern const Frustum *g_crew_fr;
int crew_visible(const float c[3], float r);
int crew_lod_ok(const float c[3]);
void draw_dyn(int cls, const Frustum *fr, DrawState *st);
extern float g_live_hole[4], g_live_hole_k;
void view_frame(const float eye[3], const float target[3], const float *up, float f[3], float r[3], float u[3]);

/* track_sun.c: the port's dynamic sun shadows. */
void sun_view_params(const float view[16]);
void sun_view_spots(const float view[16]);
void scene_light_params(const float sun_dir[3]);
int sun_cascades_made(void);
void sun_keep_forget(void);
void fp_add(const float c[3], float radius);
extern SunShadows g_sun;
void ortho_matrix(float l, float r, float b, float t, float n, float f, float m[16]);
extern SunKept g_sk[GFX_SUN_CASCADES];

/* track_wet.c: the port's wet look. */
extern CarCover g_cover;
extern ScreenHistory g_hist;

/* track_sky.c: the sky. */
int sky_rec_open(const char *name, int parent, int top);
void sky_resolve(MeshReq *reqs, int count);
int sky_hidden(const Batch *b);
void sky_adopt(const GmtMesh *mesh, const MeshReq *req, const int *mat_ids);
void sky_adopt_batch(Batch *b, const MeshReq *req, int v0, const char *mat_name);
int sky_keep(Batch *b, size_t stride);
void sky_list_build(void);
void sky_domes(const struct TodOut *o);
void sky_reset(void);
void sky_loaded(void);
void sky_frame_vertices(void);
int sky_cloud_material(const GmtMaterial *m, GmtMaterial *out);
void sky_cloud_note(int mat);
void sky_cloud_maps(const char *gdb_path);
int logo_material(const GmtMaterial *m, GmtMaterial *out);
void sky_draw_class(int cls, struct DrawState *st);
/* 1 when the dome is drawn by the dynamic sky's march this run (track_sky.c; ~Dynamic Sky made at the load). */
int track_sky_marched(void);
void sky_dome_pass(struct DrawState *st, const float eye[3]);
void sky_publish(void);

/* track_tod.c: the time of day. */
void fog_weather(void);
void night_material_state(RMat *r);
void tod_compute(float hours, int yday, TodOut *o);
void tod_load(void);
