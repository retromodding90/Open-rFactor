/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* What the files of the car's drawing share and nothing else reads (spin.h is the rest of the game's view): the
   model's types (SpinModel, its parts, instances, pieces, materials, liveries), the state of the loaded models and
   of the drawing, and the functions one spin file calls in another. */
#pragma once

#include "loadlock.h"
#include "plat.h"
#include "vehline.h"

/* The game reads a GEN line by line without a bound (search paths, MAS files, instances and meshes made one at a time)
   and makes every primitive and material of the GMTs it loads: the model's parts, materials, instances, texture images,
   occlusion boxes and impacts, the load's mesh requests, search paths and upgrade tokens are lists that grow
   (list_grow), owned by the model (given back by clear_model) or by the load. */
/* DeformableInstance lines of a damage file, as the game reads them (an array of 128 names, the lines past it left
   out); RestrictionSphere / ForceFieldSphere have no bound there (counted, then allocated): a growing list here. */
#define SPIN_DEFORM 128
/* Draw calls of the other view before the loaded variant is swapped (both drawn together never swaps). */
#define SPIN_SWAP_TICKS 30
/* Whether a part's LOD range holds any distance (it is drawn where LODIn < distance <= LODOut): a mesh kept for another
   use, as a car's collision hull (LODOut=(0.0)), never is. */
#define part_drawn(part) ((part)->lod_out > (part)->lod_in)
/* Whether the near LOD draws a part, where no distance is measured (the driver's own cockpit, a detached piece's
   shadow): its range starts at 0 and holds a distance (spec_modeles_voiture 3.5, 3.8.6). */
#define part_near(part) ((part)->lod_in <= 0.0f && part_drawn(part))
/* What a third-party plugin's compound tyres add to their LODIn so that the game never draws them (spec_modeles_voiture
   3.10). */
#define CMP_LOD_RAISE 10000.0f
#define LIST_FIT(p, cap, n) ((p) = list_fit((p), &(cap), (n), sizeof(*(p))))

enum { LIGHT_NONE, LIGHT_HEAD, LIGHT_BRAKE, LIGHT_REVERSE, LIGHT_RAIN, LIGHT_WARN };
enum { VARIANT_SPINNER, VARIANT_RACE };
enum { INST_PENDING = -3, INST_PROJECTOR = -2 };
enum { SHOW_OUTSIDE = 1, SHOW_COCKPIT = 2 };

typedef struct SpinPart {
    float *verts;
    /* The deformation (spec_deformation; deform.h): 0 none; DENT_GAME a mesh of a DeformableInstance, which the game
       dents; DENT_FLEX / DENT_RIGID a part the port makes follow the body's dents (port.h ~Lights Follow The Body,
       ~Parts Follow The Body): vertex by vertex, or whole as one piece. Its tables in dp; verts stay the rest. */
    uint8_t dent;
    struct DentPart *dp;
    float bound[4];
    int vcount;
    uint16_t *indices;
    int icount;
    unsigned tex;
    /* Its texture images by file number, frame_count of them from entry frame_at of the model's frame_tex (part_frame). */
    int frame_at;
    int frame_count;
    const uint16_t *seq; /* its material's playback order (a kept order, gmt.h GmtStage.seq), seq_count entries */
    int seq_count;
    /* BACKFIRE (spec_effets 7.2): the images <base>NN of its animated material, in the model's table from bf_at. */
    short bf_at, bf_n;
    int src_blend;
    int dst_blend;
    int alpha_test;
    int scene;
    int overlay; /* a showroom part of the instance purchased / locked / not_purchased (SHOWROOM_*), 0 otherwise */
    int corner; /* 1..4 tyre (LF RF LR RR), 5..8 spindle, 0 body */
    int lay;    /* its move to where the game draws it (gen_poses: the model's lay[lay - 1]), 0 none */
    int instance;
    int light; /* LIGHT_* when the material's texture frames show the lamp state */
    int disc;  /* brake disc glow: 1..4 corner, -1 until resolved */
    int dash;  /* cockpit instrument handle (gauge, LED, mirror), 0 for none */
    /* ~Lit Instruments (port choice, lit_class): SHADE_BACKLIT an instrument's face or a display, SHADE_BACKLIT_SOFT a
       switch, lit from behind while its car's headlights are on in the dark; 0 the rest. */
    uint8_t lit;
    int generic; /* index in k_generic, or -1. Ghosts rebind this slot to their own livery. */
    float lod_in, lod_out; /* metres, from the GEN MeshFile or its GMT. The part is drawn only inside that range. */
    /* ~Compound Tyre Meshes (port.h; spec_modeles_voiture 3.10): in a tyre instance whose GEN writes one tyre per
       compound (compound_tyres), 1 + the compound whose tyre it is, 0 none; cmp_n the tyres of its instance; cmp_in,
       cmp_out its range while its compound is mounted (the line's with 10000 taken off its LODIn, chained as the
       game chains the levels of an instance). */
    uint8_t cmp, cmp_n;
    float cmp_in, cmp_out;
    float lod_c[3]; /* centre of the LOD distance: its mesh's, or the mesh it continues (spec_modeles_voiture 3.5) */
    float mesh_c[3], mesh_r; /* its mesh's bounding sphere, car space: the per-mesh frustum test (spec_perf 3.2) */
    /* The scene's omni lights (spec_eclairage 2): its mesh asks for them (GMT flag 0x4000000), and the mesh's own
       sphere (the file's, car space) its instance's list is made from. */
    uint8_t omni;
    /* Reflect=True on its GEN or SCN line (spec_scene_reflets 5.1): with a plane in the scene, its reflected copy is
       drawn before it in its bucket. */
    uint8_t reflect;
    float omni_c[3], omni_r;
    unsigned vbo, ibo;
    int mat;   /* its material in the model's mats[] (states, program, stage maps), -1 */
    /* The rest of each vertex (gmt_parse_full) until the buffer is made; kept with the CPU mesh of a deformable part. */
    float *uv4;
    uint32_t *colors;
    float *bump;
    /* Occlusion (port, occl.h): occ[0] the box of the whole part, occ[1..occ_n] those of its pieces of OCCL_PIECE_IDX
       indices with their back-face cones (occ_n 0: a part of one piece). Made with the buffers (upload_parts). */
    OcclPiece *occ;
    int occ_n;
    int occ_cones;   /* pieces with a cone */
    float occ_emin;  /* the smallest half extent of the pieces' boxes */
    /* Shadows (spec_ombres 1.1, 1.3): its mesh is a ShadowCaster whose shadow is made; a ShadowReceiver; recv_mobile: a
       receiver of the scene's moving list (its top instance, or the scene's instance, Moveable=True). */
    uint8_t cast, recv, recv_mobile;
    /* spec_circuits 11: the animation of its material when its base stage plays by itself, or of WARNINGLIGHT (clock -1
       none), as the load leaves it; each car drawn with the model keeps its own copy (SpinModel.anim, anim_at the part's
       rank among the animated ones, -1 none): the game's counter belongs to each primitive of each car's own meshes. */
    TexAnim ta;
    unsigned ta_view;
    int8_t ta_applied;
    int16_t anim_at;
    /* The mesh it came from (its rank in the model's loads) and its suspension deformation (1 + its entry in the model's
       susp[], 0 none; spec_circuits 11.4). */
    int mesh_no;
    /* The wiper tool's faces (wiperfile.h WIPER_FACE): its primitive's rank among its mesh's (adopt_mesh), and 1 + the
       blade its wiper file took it out for (wiper_split), 0 none. */
    int prim_rank;
    int8_t wt_blade;
    /* A jointed blade's piece: what it is (wiperfile.h WIPER_ROLE_*), 0 carried, or a blade in one block. */
    uint8_t wt_role;
    /* The wiper file's [Glass] (wiperfile.h WiperGlass, wf_glass_mark): 1 given the rain's glass, 2 left dry, 0 as
       rain_glass_prepare finds it. */
    uint8_t wf_glass;
    /* a part cut by wiper_split, or by the soft pieces while the wiper tool is on (soft_clip_part): each of its
       triangles' number in its primitive as loaded (0: the part's own order) */
    uint32_t *wt_tri;
    int16_t susp;
    /* The port's soft pieces (port.h ~Soft Pieces): 1 + its group in the model's sg[], 0 none; each vertex's panels
       (soft_word: the panel its place lies in, the panel of its triangles, the hinges between them); psplit: its vertices
       were cut by panel at the load (a vertex on a panel's side is one per panel, so that the panels can come apart). */
    int16_t soft;
    uint8_t psplit;
    uint32_t *sw;
    /* Each vertex's group of triangles in its soft piece (SoftGroup's, 0xFF none): a group that comes off alone takes it. */
    uint8_t *scl;
    /* spec_objets_etat 2 to 4: a part of a tyre instance whose base stage has images, which follow its wheel's spin
       (its wheel: corner); 2 when its material is TREAD, TREADMED or TREADLOW (then the compound's image); 0 none. Its
       animation (ta) holds the counter the images set. */
    uint8_t spin_img;
    /* ~Lit Cockpit Pictures (port choice, head_image_part): a part of the cockpit or the steering wheel whose base
       stage has images that no animation plays: image 1 while its car's headlights are on, 0 otherwise, as the head
       lamps' glows. Its animation (ta) holds the counter. */
    uint8_t head_image;
    /* The port's rain on the cars (~Rain Car Wetness, rainfx.h): 1 + its first vertex in its model's exposure texture
       (SpinModel.rx_tex), 0 none (it stays as the game draws it); its surface's class (GFX_RAIN_*). */
    int rx_at;
    uint8_t rx_cls;
    /* ~Rain Windscreen (rainfx.h rainfx_glass_model): 1 + its first vertex in its model's glass unwrap's texture, 0
       none; 1 when it is blended over what is behind it (SRC_ALPHA, INV_SRC_ALPHA: the water can bend that picture). */
    int rg_at;
    uint8_t rg_over;
} SpinPart;

/* A part of a mesh the suspension pulls (spec_circuits 11.4; vehgfx.cpp, at the load and at each frame): its vertices
   as uploaded at rest, each one's wheel (-1 none) and weight between its inner (0) and outer (1) points; the blocks its
   pulled vertices are written into, a few frames in turn (the GPU reads a block for up to three frames), each with the
   frame and car it holds. */
#define SUSP_RING 12
typedef struct SuspPart {
    int part;
    int stride, vcount;
    uint8_t *bytes;
    float *w;
    int8_t *wheel;
    /* Its blocks of pulled vertices, one per car and frame while the GPU may read it: ring of them, grown by SUSP_RING
       when every one is in use (the game pulls each car's own mesh, without a limit on the cars of a frame). */
    int ring;
    unsigned *vbo;
    void **blk;
    unsigned *frame;
    int *car;
    int next;
} SuspPart;

/* A shadow's own mesh (ShadowObject: never drawn, spec_ombres 1.1), kept apart from the parts: positions only, drawn
   into the model's shadow map. A mesh's primitives go into one buffer while their vertices fit the 16-bit indices. */
typedef struct SpinShadowMesh {
    unsigned vbo, ibo;
    int icount;
    int instance;
    float lod_in, lod_out, lod_c[3];
} SpinShadowMesh;

/* The model's shadow (spec_ombres 1.4): the caster of its top instance, whose map takes the casters of that instance
   and of its children. */
#define CAR_SLICES 80 /* the body's half width in slices of 0.1 m along the car (8 m) */
#define CAR_LAYERS 12 /* and in layers of 0.1 m up from the front tyres' tops (1.2 m) */
#define CAR_BINS 30   /* the body's top, in bins of 0.05 m across the car from its centre line (1.5 m) */

typedef struct SpinModelShadow {
    int valid;
    int inst;           /* the instance that holds it */
    ShadowSpec spec;
    char blot[64];
    float c[3], r;      /* its mesh's sphere, car space */
} SpinModelShadow;

/* A material of a model as the game draws it (spec_shaders 1.3, 6.1): its level's states and program, and the maps of
   its other stages (the base map is the part's own, which liveries and gauges replace). */
/* A stage of the level other than the base with several images (spec_objets_etat 3.1): every stage of a primitive's
   material shows the file of its own reading order at the primitive's one counter (a wheel's blur band, its tread's
   compound); tex is entry 0's file (the image at rest), img[s][k] entry k's for k < STAGE_IMAGES (0: entry 0's). */
#define STAGE_IMAGES 4
typedef struct SpinMat {
    RMat r;
    unsigned tex[RS_COUNT];
    unsigned img[RS_COUNT][STAGE_IMAGES];
} SpinMat;

/* Why a MeshFile line's mesh is read without being drawn (MeshReq.hide; partsurvey's causes). */
typedef enum MeshHide {
    MESH_DRAWN,    /* drawn */
    MESH_OFF_LINE, /* Render= or Visible= other than TRUE on its own line (spec_modeles_voiture 3.4) */
    MESH_OFF_INST, /* its instance's Render= other than TRUE (the game's instance flag 0x40000, 3.3) */
    MESH_SHADOW,   /* a ShadowObject or a shadow caster read for its shadow alone */
    MESH_SWITCHED  /* under the showroom's COCKPIT or MIRROR, which it switches off */
} MeshHide;

typedef struct MeshReq {
    char file[64];
    char token[24];
    int inst;
    float lod_in, lod_out;
    int has_in, has_out; /* LODIn / LODOut on the GEN line; otherwise the GMT's own (spec_modeles_voiture 3.5) */
    /* The feeler generation (SpinFeelShape): CollTarget=True on the line, a ShadowObject, and a mesh the port does not
       draw (Render=False, ShadowObject) but reads for the generation only. */
    unsigned char coll, shadow, feel_only;
    /* A mesh the game loads and keeps without drawing it (Render= / Visible= other than TRUE, its instance's Render=, a
       ShadowObject it keeps, the showroom's COCKPIT and MIRROR): its GMT's materials take their place in the registry
       by name when it loads, in the GEN's order (the game loads the GMT before it reads the line's keys;
       spec_materiaux_textures 1). reg_only: read for that alone. */
    unsigned char reg, reg_only;
    /* Shadows (spec_ombres 1.1, 1.3): 1 a ShadowCaster, 2 a ShadowObject, of a mode the game takes; ShadowReceiver=TRUE;
       the key's values and the blot's file. */
    unsigned char cast, recv;
    ShadowSpec sspec;
    char blot[64];
    unsigned char reflect; /* Reflect=True on its line: drawn again through the scene's plane (spec_scene_reflets 5) */
    unsigned char ps_lost; /* partsurvey: not found in the window, or not read as a GMT */
    unsigned char hide;    /* why it is read without being drawn (MESH_DRAWN: drawn), MeshHide */
    int blk;               /* the instance block that holds it (GenBlock), -1 none */
    /* Filled while loading: the parts it became and the centre of its LOD distance. */
    int first_part, part_end;
    float centre[3];
} MeshReq;

/* The MeshFile lines of a load, in file order (a list that grows, given back at the end of the load). */
typedef struct MeshReqs {
    MeshReq *v;
    int n, cap;
} MeshReqs;

/* ---- Where the game draws an instance's meshes (spec_modeles_voiture 3.9) ---- Each GMT keeps its vertices in its own
   frame, with a pose in its header (the place at 0x13C and three angles at 0x148: the matrix at 0xF8 is their product).
   Loading a MeshFile poses its instance with that header, every MeshFile line of the block in turn, before the line's
   other keys are read: the last one of the block wins; a line without a MeshFile poses it with its Pos= / Orient=
   values (its own Orient line's angles, 0 without; a Pos= on a MeshFile line is not read). Every mesh of an instance is
   drawn in that one pose, under its parent instance's (a child's world is its pose times its parent's; not followed:
   the port draws a child in its own pose alone, as track.c does. SSTR's Ferrari 360 Modena's race GEN ends its steering
   wheel's block with a "}" and a tab, which closes it in a car's GEN (gen_closing, spec_petits_systemes 7.2): the
   instances after it are the root's, each in its own pose, as the user saw in the real game, its bumpers, bonnet and
   windows in place when it steers). Three instances have it replaced: the car's root (SLOT<ID>) takes the car's place
   and angles at each frame (the showroom's the same): its meshes are drawn in the car's frame as their files hold them;
   the tyres and spindles LFTIRE..RRTIRE, LFSPINDLE..RRSPINDLE (the first instance of that exact name) are moved at the
   load by their tyre's centring c, the same for a corner's tyre and spindle, and placed at each frame at the wheel with
   its own turn: a spindle's meshes are drawn in its tyre's frame, wherever their own pivot is. The port lays each mesh
   out with its own matrix (gmt.c), and keeps that layout for everything a load reads from the meshes (the physics:
   feelers, hull, pieces, wheels, the placement's front; lamps, shadows' spheres, LODs), so that the simulation does not
   change; gen_poses gives each block the pose the game draws its meshes in, and each part carries the move from its own
   layout to that pose (gmt_layout, SpinPart.lay), applied when it is drawn. */
typedef struct GenBlock {
    int inst, parent;      /* the instance it opens; the block around it (-1 at the top) */
    int kind;              /* what posed it last: 0 nothing, 1 a MeshFile (file), 2 a Pos= / Orient= line (pos, ori) */
    char file[64];
    float pos[3], ori[3];  /* its Pos= and Orient= lines' values so far (0 without) */
    uint8_t dropped;       /* left out by its VisGroups */
    int corner;            /* the game's tyre (1..4) or spindle (5..8) by its exact name, 0 none */
    float pose[12];        /* its own pose (rows, place) */
    float world[12];       /* its pose in the car's frame (its parents' not composed: see above) */
    float target[12];      /* where its meshes are laid out in the car's frame at rest */
} GenBlock;
/* (matsurvey: the first meshes moved, their instance and their move) */
#define POSE_LIST 24
/* A mesh the poses moved (matsurvey): its instance and its move. */
typedef struct PoseMove {
    char mesh[48], inst[24];
    float moved;
} PoseMove;

typedef struct SpinInstance {
    char name[24];
    int light;
    int lamp_taken; /* head and brake lamps: the mesh they switch is found (the first of the glow's name, mesh_light) */
    int deform;
    int act;      /* 1 the damage file's ActivateInstance (drawn once a piece is knocked off), 2 its DeactivateInstance */
    int show;     /* SHOW_* views */
    int steering;
    int arms;     /* ARMS: shown only on the watched car */
    int driver;   /* HELMET, BODY (DRIVER without one), ARMS: off while the driver is out (spec_modeles_voiture 3.8.3) */
    int backfire; /* BACKFIRE: drawn as a mesh with the image of its animation (spec_effets 7.3) */
    unsigned vis; /* VisGroups of the instance and its parents: drawn only when all are in the run mask */
    int aux_corner; /* AUX..TIRE: the wheel (1..4 LF RF LR RR) it turns with, 0 for none */
    int gone;     /* the piece (PHYS_GONE_* bit) it goes with when knocked off: its own, else a parent's; -1 none */
    int piece;    /* the piece whose object it is (FWING, RWING, DEBRISn, LFTIRE.. RRTIRE), -1 none */
    float pivot[3], basis[9]; /* its pose: its last mesh's pivot and turn, car space (spec_scene_reflets 2) */
    int posed;
    int bounded;
    float lo[3], hi[3]; /* undamaged bounds, car space */
    int parent;   /* the instance whose block holds it, -1 at the top of the GEN */
    int moveable; /* Moveable=True in its block: a shadow object needs the moving shadows */
    /* Shadows (spec_ombres 1.4): its own meshes cast (a caster made, or a shadow object), with this line; a child's go
       into the map of the top one, and become a shadow of their own when the piece is knocked off. */
    int has_cast;
    ShadowSpec cast_spec;
} SpinInstance;

/* A piece that can come off (spec_circuits 4.9), as its object takes it (objects.h ObjPartMesh): its first mesh's
   vertices and the 8 of its largest mesh the contact points take (the game's choice, geometry alone), about its
   instance's origin in its own axes (its GMTs' own vertices less the centring the game gives the instance at the car's
   load, spec_contact 18); its meshes' box and farthest vertex. inst -1: the model has no such instance. pivot0: its
   GMT's pivot (car space); centre: that centring (the instance's origin is pivot0 + centre); turned: its GMT has a
   turn. */
typedef struct SpinPiece {
    int inst;
    float *first;
    int nfirst;
    float pts[8][3];
    int npts, big_n;
    float lo[3], hi[3], grid_r;
    float pivot0[3], centre[3], grid_r0; /* grid_r0: the farthest vertex from pivot0 (port tool, parttest) */
    int turned;
    /* ~Part Torn Off By The Air (port.h): each half's object as its piece's (half 0 low, 1 high along its length, the
       halves of physics_damage.c): its first mesh's vertices about the half's middle (its contact points are sampled
       from them), their box and the farthest one (piece_halves). */
    float *hfirst[2];
    int hn[2];
    float hlo[2][3], hhi[2][3], hr[2];
} SpinPiece;

/* The deformation's tables of a part (dent_prepare): each vertex's limit (squared) and the vertices each
   ForceFieldSphere can reach (deform.h); the faces each vertex's normal is made from after a dent (those of its mesh
   with a vertex within 5 mm of it, facing away from its instance's origin, distinct normals, 7 at most; adj[adj_at[v]
   .. adj_at[v + 1]) = part << 20 | triangle); a follower's body vertices (FOLLOW_K per vertex, part << 16 | vertex, and
   their weights) or its rigid group; its rest sphere. */
#define FOLLOW_K 4
typedef struct DentPart {
    float *lim2;
    int *fat, *fv;
    int *adj_at, *adj;
    uint32_t *fref;
    float *fw;
    int rig;
    float c[3], r;
} DentPart;
enum { DENT_NONE, DENT_GAME, DENT_FLEX, DENT_RIGID };
typedef struct DentCar DentCar;
typedef struct DentRig DentRig;

/* The GEN's HEADLIGHT projector (spec_phares 1.2): the first block of that name; its keys with the game's defaults. */
typedef struct SpinProjector {
    int valid;
    int done;        /* its block closed: a later Projector=Headlight is another projector, never switched */
    float pos[3];
    float dir[3];
    float radius;    /* 1 */
    float offset;    /* 5000 */
    float lod_out;   /* 10000 */
    int dyn;         /* Dyn=True: lights the moveable objects */
    int active;      /* Active= (True when absent): on at creation (spec_phares 1.2) */
    int paired;      /* both head lamp instances, HLIGHTDS and HLIGHTPS: the headlights switch it (lamp_pairs) */
    int src_blend;   /* (ONE, ZERO) */
    int dst_blend;
    char texmap[64];
    unsigned tex;
    int tex_w, tex_h;
    /* The port's lamps (lights.h LightsProjector.head, tail; projector_lamps), car space: each side's lamp (the same
       place twice for one lamp); the triangles they were found from (0: the nose's, or the head lamps mirrored). */
    float head[2][3], tail[2][3];
    int head_mesh, tail_mesh;
    /* ~Beam Light's stencil: the picture's smooth copy (lights.h LightsProjector.stencil; beam_stencil), 0 none. */
    unsigned stencil;
    /* ~Beam Colour From The Mod: the lamps' colour (lights.h LightsProjector.colour; beam_colour); the mean colour of
       the picture's lit texels and how many (beam_stencil). */
    float colour[3];
    float pic_mean[3];
    int pic_lit;
} SpinProjector;

typedef struct TokenDef {
    char name[24];
    char value[64];
} TokenDef;
/* The upgrade tokens of a load (a list that grows). */
typedef struct TokenDefs {
    TokenDef *v;
    int n, cap;
} TokenDefs;

/* GEN preprocessing mode: the spinner, or the detail level whose <LOW>/<MED>/<HIGH>/<MAX> lines stay. */
enum { GEN_SPIN, GEN_LOW, GEN_MED, GEN_HIGH, GEN_MAX };

typedef struct GenCtx {
    const TokenDef *defs;
    int def_count;
    int mode;
    int dash_high;
    char vehdir[96];
    char teamdir[256];
} GenCtx;

/* SearchPath ('P') and MASFile ('M') lines of a GEN or scene, in file order (a list that grows). */
typedef struct GenDir {
    char kind;
    char value[160];
} GenDir;
typedef struct GenDirs {
    GenDir *v;
    int n, cap;
} GenDirs;
extern const char *const k_generic[23][2];
#define GENERIC_SLOTS ((int)(sizeof(k_generic) / sizeof(k_generic[0])))
/* The car's own generic materials: every slot but the pit box. */
#define GENERIC_CAR_SLOTS (GENERIC_SLOTS - 1)
#define SLOT_HELMET 7
#define SLOT_PIT_FIRST 8
#define SLOT_PIT_LAST 11
#define SLOT_EXTRA0 12
#define SLOT_PITBOX (GENERIC_SLOTS - 1)

/* How a texture is made, from the material stage that names it (spec_modeles_voiture 4.4, 5). */
typedef struct TexUse {
    uint32_t flags;  /* GMT_STAGE_*: no reduction, mips, colour key */
    int mip_levels;  /* -1 all */
    uint32_t key;    /* the stage's key word "w120" (with GMT_STAGE_KEY only its alpha byte counts, image_stage_key) */
    int type;        /* the stage's type (1 diffuse...): some types are never keyed */
} TexUse;

/* The livery files a car can take (spec_modeles_voiture 6.2): names from its VEH, the player's skin and helmet,
   the current event's TrackLivery. Prefixes keep their extension when the file gives one. */
typedef struct LiverySet {
    char sig[400];          /* VEH folder|DefaultLivery of an opponent's set, "" for a free entry */
    char event[72];         /* the EventName its TrackLivery was picked for */
    char dir[PATH_CAP];          /* the VEH folder */
    unsigned char has_imposed; /* the car has an imposed name (the player's, even empty); opponents offline never */
    char imposed[96];       /* the player's skin (or an online livery), relative to the VEH folder */
    char body[128];         /* the body map file the car loaded (relative to its folder), "" when none (spec 6.4.3) */
    unsigned char body_known;
    char helmet[320];       /* the driver's helmet, full path, without extension */
    char track[96];         /* TrackLivery of the current event */
    char pit[96];           /* PitcrewLivery */
    char def[96];           /* DefaultLivery */
    char extra[10][48];     /* ExtraN: replaces the "extraN" suffix */
    signed char extra_stage[10]; /* ExtraNTexStage: stage of the level that takes the map, 0 = the base stage */
    int vslot1;             /* 1 + the car's vehicle slot (0 the player, 1 + its entry an AI): the <material>_nnn.dds
                               that fill its short candidate lists (spec_materiaux_textures 3); 0 none (probes) */
    unsigned tex[GENERIC_SLOTS];  /* an opponent's paint per slot (256 px), resolved once */
    unsigned char got[GENERIC_SLOTS];
} LiverySet;

/* One loaded GEN. Slot 0 is the player. Other slots are opponent GEN files (Levin and Trueno are different
   meshes), allocated when first used: the game loads every car of the field with its own model, so there is one
   slot per opponent GEN (the game's 103 opponents and the safety car fit: spec_nombre_adversaires 1). The same GEN
   file shares a slot. BODY_MODELS slots at the start; a load that finds every slot held by a model still wanted
   doubles them (g_body_slots: a crowd of cars, as many models as its memory budget holds). */
#define BODY_MODELS (GAME_SLOTS - 1)

/* g7 (spec_retros_cockpit 3): the instances a car's display modes switch, found by name under SLOT<ID> as the game
   finds them: the root, the tyres, the spindles, the suspension instances of the damage file (FLSuspIns...), the wings,
   the debris, COCKPIT, SUSPENSION, HELMET, ARMS, BODY (else DRIVER), WHEEL, the intact and damaged variants
   (DeactivateInstance, ActivateInstance) and the wipers. */
enum {
    DR_ROOT,
    DR_TIRE0,
    DR_SPINDLE0 = DR_TIRE0 + 4,
    DR_SUSPINS0 = DR_SPINDLE0 + 4,
    DR_FWING = DR_SUSPINS0 + 4,
    DR_RWING,
    DR_DEBRIS0,
    DR_COCKPIT = DR_DEBRIS0 + 12,
    DR_SUSPENSION,
    DR_HELMET,
    DR_ARMS,
    DR_BODY,
    DR_WHEEL,
    DR_INTACT,
    DR_DAMAGED,
    DISP_ROLES
};

/* One of the model's wipers (SpinModel.ws): 0 WIPERLEFT and 1 WIPERFIGHT (the game's two, turned every frame), 2
   WIPERREAR (the game never turns it), then, as many as the model's wiper file holds, 3 + k its blade k of the port's
   only (its instance ORWBLADE<k+1>, wiperfile.h wiper_port_name; PORTING "The wiper tool (the port's own)"). */
#define WSLOTS_GAME 3
typedef struct WiperSlot {
    RvWiper turn;        /* its angles and speed from the cockpit info or the file, where it stands now */
    float pivot[3];      /* the turn's centre: its first mesh's, or the file's */
    int pivot_ok;
    float axis[3];       /* the axis it turns about, car space (the game's: its instance's y, the car's unless the
                            blade sits in a posed instance, gen_poses) */
    unsigned char over;  /* 1: the file's blade goes down from its first angle, so the axis above is the opposite of
                            the file's and the angles are counted about it (wiperfile.h wiper_blade_turn) */
    short inst;          /* the instance turned, -1 none (dv_roles) */
    float delay, wait;   /* the file's wait at the start (Delay=, s), the time left of it */
    float pm[16];        /* its piece's placement first (Move=, Turn=; column-major), pm_on 1 when it is one */
    unsigned char pm_on;
    WiperArms *arms;     /* a jointed blade's arms (wiperarm.h), 0 a blade turned in one block */
} WiperSlot;

typedef struct SpinModel {
    /* Its parts: one for each primitive of the meshes it loads (part_room). */
    SpinPart *parts;
    int part_count, part_cap;
    MatRegHold matreg;  /* its references in the scene's registry of materials by name (matreg.h) */
    int car_count;
    char loaded[PATH_CAP];
    char graphics[PATH_CAP]; /* the GEN file loaded (its path): the key opponents share a model by */
    unsigned up_key;    /* with the GEN tokens its upgrade levels define (up_tokens_key): an opponent's levels */
    int wanted;         /* an opponent model the field being planted takes (spin_bodies_begin / spin_bodies_end) */
    int twin;           /* an opponent model of the player's own GEN (loaded at Opponent Detail): drawn by the AI,
                           while the physics keeps reading the player's model (wheels, front) as before */
    float radius;
    float cx, cy, cz;
    float floor_lift;
    float front_z; /* lowest z of the outside box: the front of the body */
    /* ReflectPlane=(a, b, c, d) of its GEN (spec_scene_reflets 5.1): the normal made unit, d kept; the scene takes it
       (the showroom's, or the track's in a race: the last read wins). (0, 0, 0, 0) or none: off. */
    float rplane[4];
    int rplane_on;
    /* The model's textures and their keys: as many as its materials name (the game keeps no list per model to fill),
       grown by tex_room, given back by clear_model. */
    unsigned *textures;
    char (*tex_name)[72];
    int texture_count, texture_cap;
    /* Base stage of each generic material of the model: how a livery map put there is made. */
    TexUse generic_use[GENERIC_SLOTS];
    /* The texture the generic material itself names (the first GMT that has it, as the game's materials are global by
       name): what its parts show when no livery file loads, kept so that a new skin can be put on without a reload. */
    char generic_own[GENERIC_SLOTS][64];
    short generic_own_frame[GENERIC_SLOTS];
    /* The tyre's measure where its own file's pivot puts it (mark_corner: the centre of the box of the instance's largest
       mesh, and its radius), in the layout the load's other readers of the meshes have (the discs, the suspension's
       parts, the car's kind, the soft pieces' ground). */
    float wheel_geom[4][4];
    /* The wheel's centre (spec_placement 3.1). In a race model the tyre instance's origin once the game has centred it
       at the load (its pose, the block's last MeshFile's, plus the centre of the box of its meshes of the best mark in
       their own frame, x moved by the cockpit info's WheelOffsets; piece_finish, wheel_centres), the game's W_i: the
       physics' wheel (spin_wheel_geom, w->visual) and the point the drawn tyre and its spindle are placed at and turned
       about (wheel_transform), one value for both as in the game. In the showroom the measure moved as its mesh's
       layout (SpinPart.lay), the point showroom_tilt turns the tyre about. */
    float wheel_centre[4][3];
    /* The parts' moves to their instance's pose (gen_poses), rows: v_new = v A + t. */
    float (*lay)[12];
    int lay_n, lay_cap;
    int wheel_found[4];
    /* The port's animated pit crew (crew.h): each wheel's half width (half its x extent) and its nut, the outermost
       point of its meshes within 0.3 of its radius from its axle, from its centre outwards (model frame). */
    float wheel_hw[4], wheel_nut[4];
    /* The port's animated pit crew (~Pit Crew Car Kind, crew.h): kind 1 an open-wheeler (no body part above either front
       tyre), 0 a closed car, -1 not measured; body_hw[k] the body's half width above the front tyres' tops in the slice
       of z [body_z0 + 0.1 k, + 0.1) (model frame), -1 none there. Measured on the CPU meshes before their upload. */
    int kind;
    float body_z0, body_y0;
    float body_hw[CAR_SLICES][CAR_LAYERS];
    /* body_top[k][b]: the body's highest point in the slice k with |x| in [0.05 b, + 0.05), model frame; -1e30 none */
    float body_top[CAR_SLICES][CAR_BINS];
    /* the car's box (every part of LODIn 0 but the scene's, wheels included), model frame: its footprint for the crew */
    float box_lo[3], box_hi[3];
    /* What the physics' feeler generation reads from a race model (spin_body_feeler_shape). */
    SpinFeelShape feel;
    /* The collision hull of a race model (spin_body_hull): the triangles of the root instance's CollTarget meshes, in
       the order the game tests them, three vertex numbers each into the vertices (model frame); the end of each mesh's
       run. */
    float *hull_v;
    int hull_vn, hull_vroom;
    int *hull_i;
    int hull_n, hull_room;
    int *hull_mend;
    int hull_meshes, hull_mroom;
    /* Each tyre instance's x extent over its meshes of LODIn 0 (spec_effets 8.2: the skids' width). */
    float tyre_x[4][2];
    int tyre_ok[4];
    /* The images of the BACKFIRE instance's animated materials (spec_effets 7.2), 32 shown at most, and image 0. */
    unsigned *bf_tex;
    int bf_used, bf_cap;
    /* The images of its parts' animated, lamp and instrument materials (SpinPart.frame_at). */
    unsigned *frame_tex;
    int frame_used, frame_cap;
    SpinInstance *inst;
    int inst_count, inst_cap;
    SpinProjector proj;
    SpinShadowMesh *shobj;
    int shobj_count, shobj_cap;
    SpinModelShadow shadow;
    float glow_range[4][2];
    /* The damage file's vertex keys (deform.h) and DeformableInstance names. */
    DeformSettings dset;
    char deform_names[SPIN_DEFORM][64];
    int deform_count;
    /* The deformation of each car drawn with the model (struct DentCar, by draw id + 2): its list of operations, kept by
       clear_model and done again on the model's new meshes (dent_reload), and its parts' vertices and buffers; the
       rigid followers' groups (struct DentRig); dent_ok: the model's tables are made (dent_prepare). */
    DentCar *dcar;
    int dcar_n;
    DentRig *rig;
    int rig_n;
    int dent_ok;
    /* The port's soft pieces (~Soft Pieces): the model's groups (struct SoftGroup), each one instance. */
    struct SoftGroup *sg;
    int sg_n;
    int variant;
    float steer_axis[3];
    int front_in_cockpit;
    /* The cockpit info's BodySparks (default 0): the car rubbing another sparks when both have it (spec_contact 17.4). */
    int body_sparks;
    /* The cockpit info's WheelOffsets (wheels 0 to 3, default 0): added in x to each tyre's centring. */
    float wheel_offsets[4];
    /* The cockpit info's FlowCenter (car space, default 0): the centre the effects' flow goes round (spec_effets_restants 5). */
    float flow_center[3];
    float steer_pivot[3];
    int steer_pivot_found;
    char activate[24], deactivate[24];
    /* The pieces that can come off, by PHYS_GONE_* bit (spin_part_model, spin_piece_shape). */
    SpinPiece piece[PHYS_GONE_N];
    /* ~Part Needs A Support (support_prepare): what each piece's halves rest on (physics.h PhysPartModel.support); per
       instance that never comes off, the pieces' halves it rests on when it touches no instance of the body (0: on the
       body). sup_ok: read. */
    unsigned sup[PHYS_PARTS][2];
    unsigned *inst_sup;
    int sup_ok;
    unsigned sup_said; /* port tool (log): the pieces whose objects were seen carrying what rested on them */
    SpinMat *mats;
    int mat_count, mat_cap;
    /* An opponent model of a field being planted: its textures wait until every model of the field has its geometry
       in the GPU heaps (struct BodyDefer; GPU memory budget, port). 0 once they are bound. */
    void *defer;
    /* Occlusion (port, occl.h): the box of the whole car in its own space (its parts' boxes, half a metre around for
       the wheels' travel and steering), made at its first draw. */
    float occ_c[3], occ_e[3];
    int occ_ok;
    /* The parts' boxes and cones, in one block of the model (SpinPart.occ points into it): blocks of their own would
       leave holes in the newlib heap (a block for each part raised its top by 2 MiB in the heaviest session). Sized at
       the upload to what its parts need (occ_room). */
    OcclPiece *occ_store;
    int occ_used, occ_cap;
    /* g7: the instances of the display modes (DR_*, -1 when absent), found at the first draw that needs them; the
       damage file's suspension instances (FL, FR, RL, RR). */
    short disp_role[DISP_ROLES];
    int disp_roles_ok;
    char susp_ins[4][24];
    /* spec_circuits 11.4: the damage file's xxSuspConn (inner and outer points, fractions of the mesh's |x| span; (0, 0)
       without the key), the pulled parts, the meshes adopted so far. */
    float susp_conn[4][2];
    SuspPart *susp;
    int susp_n;
    /* The pull each car drawn with the model keeps (susp_car). */
    struct SuspCar *susp_car;
    int susp_cars;
    int mesh_serial;
    WiperSlot *ws; /* its wipers' slots: the game's three, then the file's */
    int ws_n, ws_cap;
    /* The model's wiper file (wiperfile.h; PORTING "The wiper tool (the port's own)"): wf the file as the load read
       it, 0 none; wf_on 1 applied (mesh or shader), 0 left out (the car's own files declare the game's wipers);
       wf_src 1 the player's (plat_wipers_dir), 2 the modder's beside the GEN, 3 the wiper tool's own. */
    WiperFile *wf;
    int wf_on, wf_src;
    /* the car's own files turn the game's wipers: only the file's blades of the port's only are applied */
    int wf_own;
    /* spec_circuits 11: the animated parts' state of each car drawn with this model, anim[slot x anim_parts + k] (slot =
       its draw id + 2: the safety car 0, the player 2, the AI i 3 + i), made from the parts' load state at the car's
       first draw (a primitive the game never drew never stepped). */
    struct CarAnim *anim;
    int anim_slots, anim_parts;
    /* Its set of instruments (cockpit.h): 0 the player's (the player's model, a model of its GEN, or ~Shared Opponent
       Cockpits), else its own. */
    int ck_set;
    /* The port's rain on the cars: its vertices' exposure and heat (rainfx.h rainfx_expo_model), 0 none; its body's box
       and its wheels' centres (car space) for its wetness's map. */
    unsigned rx_tex;
    float rx_lo[3], rx_hi[3], rx_wheel[4][3];
    /* ~Rain Windscreen: its glass's unwrap (rainfx.h rainfx_glass_model), 0 none. ~Rain Wipers: its own wipers given to
       it (rg_own_done), rg_own_n of them, each one's slot in ws[], -1 a drawn one (rain_own_wipers). */
    RainGlassModel *rg;
    int rg_own_done, rg_own_n;
    signed char rg_own_k[RAIN_WIPERS];
    /* ~Rain Car Drips: its drops' sources (rainfx.h rainfx_drips_model), 0 none. */
    RainDripModel *rd;
    /* A body's place held while its model is made on the load thread (spin_async.c): nothing in it is drawn. */
    int asked;
} SpinModel;
extern PLAT_THREAD_LOCAL SpinModel *g_m;

#define g_parts g_m->parts
#define g_part_count g_m->part_count
#define g_car_count g_m->car_count
#define g_loaded g_m->loaded
#define g_radius g_m->radius
#define g_cx g_m->cx
#define g_cy g_m->cy
#define g_cz g_m->cz
#define g_floor_lift g_m->floor_lift
#define g_front_z g_m->front_z
#define g_textures g_m->textures
#define g_tex_name g_m->tex_name
#define g_texture_count g_m->texture_count
#define g_wheel_geom g_m->wheel_geom
#define g_wheel_found g_m->wheel_found
#define g_inst g_m->inst
#define g_inst_count g_m->inst_count
#define g_proj g_m->proj
#define g_glow_range g_m->glow_range
/* The largest move a dent gives a vertex (DefaultLimit; at least 1 m before the damage file is read). */
#define g_max_limit (g_m->dset.lim_max > 0.0f ? g_m->dset.lim_max : 1.0f)
#define g_deform_names g_m->deform_names
#define g_deform_count g_m->deform_count
#define g_variant g_m->variant
#define g_steer_axis g_m->steer_axis
#define g_front_in_cockpit g_m->front_in_cockpit
#define g_steer_pivot g_m->steer_pivot
#define g_steer_pivot_found g_m->steer_pivot_found
#define g_activate g_m->activate
#define g_deactivate g_m->deactivate
#define g_mats g_m->mats
#define g_mat_count g_m->mat_count
/* The showroom's turn of the car and its camera's elevation. */
typedef struct ShowroomTurn {
    int game, frame;
    float vel, acc, elev;
    int last_x, last_y;
} ShowroomTurn;
/* The opponents' livery sets, a ring: 48, grown to the field when it is bigger (spin_field_room), so that every car
   drawn in a frame keeps its set. */
#define LIVERY_SETS 48

/* The game keeps one texture per name for the whole scene (spec_shared.md 3): a car whose material names a texture
   another loaded car already has reuses it. Material ("m:") and livery ("g:") textures are shared that way between the
   loaded car models; each model holds one reference per texture in its list. */
typedef struct RegTex {
    char key[72];
    unsigned tex;
    int refs;
    unsigned bytes;
    unsigned spill; /* bytes of its storage that vitaGL put in the newlib heap (port tool) */
    int track;      /* the track's map, taken under its name (spec_materiaux_textures 2): given back, not freed */
} RegTex;

/* Material textures are bound once every mesh of the GEN is in, so that a texture the car repeats (UV span of 2 or
   more on any of its parts) is known before it is sent (see upload_tex). */
typedef struct PendTex {
    char name[64];
    int frame;
    TexUse use;
} PendTex;

/* ---- the port's size cap on the car textures and its cache (texcache.h; PORTING "Car texture cache") ----
   A texture's bytes as a load takes them on: the game's file, or the entry the cache keeps of it. cap is the port's
   cap for this texture (~Texture Max Size; 0 for a stage the game never reduces, flag 0x1): the game's own rules
   (detail skip, livery side) apply to the capped texture as to a file of that size. A DDS is cut at the cap here
   (its stored levels above it dropped, as the cache's entry is); a BMP / TGA is decoded at the cap's level by the
   caller (image_cap_levels more halvings), unless the cache gave its texels at the cap (w > 0). */
typedef struct TexSrc {
    uint8_t *data;
    size_t size;
    int w, h;
    int cap;
    int dxt; /* Compressed Textures: the DXT the game makes of the file (image_auto_dxt_format), DDS_NONE for none */
    int talpha; /* the texture of the file's own format has an alpha channel (image_format_alpha) */
} TexSrc;

/* The showroom pack's MASFile lines it does not hold (pack_mas_left, a port choice): the first of their archives in
   g_search, -1 none (open_window). They come last for a texture's files too (texture_files). g_late_kept: the base
   names of this load's textures read from the rest of the window though those archives hold their <name>.DDS (the
   log's line, partsurvey), g_late_kept_n of them (the list keeps the first LATE_KEPT); g_late_cube marks those a cube
   stage made its cube of (g_tex_cube while upload_cube looks the names up: that 2D .DDS was the game's filled cube,
   magenta in a DXT3 or DXT5; not upload_cube_2d's, a 2D texture sampled as Direct3D samples it), g_late_cube_n of
   them. */
#define LATE_KEPT 24

/* One file a generic slot may take: a name relative to a folder, its extension apart (.dds when it gives none). */
typedef struct LiveryFile {
    const char *dir;
    char stem[200];
    char ext[16];
    const char *team; /* a <material>_nnn.dds: after the game folder (dir), looked for in this folder's TEAM.MAS */
} LiveryFile;

/* The instances the feeler generation reads (SpinFeelShape): the root SLOT<ID>, then LFTIRE, RFTIRE, LRTIRE, RRTIRE,
   FWING and RWING by their exact names under it. -1 for any other. */
enum { FEEL_ROOT, FEEL_TYRE0, FEEL_FWING = 5, FEEL_RWING, FEEL_ROLES };

/* ~Beam Colour From The Mod (beam_colour): the head lamps' glows of the model being loaded, each material the game
   switches with the headlights (its texture, the file of its image 1, the "on" one: entry 1 of its reading order,
   spec_phares 5.2) with its emissive colour; at most eight, the first ones. */
typedef struct LampGlow {
    char tex[64];
    int file;
    float emis[3];
} LampGlow;
typedef struct StageWant {
    char key[72];
    GmtStage st;
    int cube;
    int file; /* the file of a stage with several images, -1 */
} StageWant;

typedef struct BodyDefer {
    MasSearch search;
    StageWant *want;
    int want_n;
    PendTex *pend;
    float *span;
    signed char *slot;
    int parts;
    int tex_skip;
    char name[48];
} BodyDefer;



/* ---- test word "matsurvey" (port tool, apps_material_survey) ----
   While a car loads: each material once (by name) with how its shader came to its program and its drawn level's stages,
   the texture files not found, the materials that took an earlier GMT's definition. */
typedef struct SvMat {
    char name[64];
    char line[480];
    int mask, mod, count;
    char tex[8][64];
    int8_t bound[8];
    int8_t cube[8];  /* the stage the program reads as its cube map */
    int8_t index[8]; /* each stage's own number in the file (spec_shaders_restes 3, point 4: its rank is the uv pair read) */
    int8_t kind[8];  /* 1: the cube stage takes its name's 2D texture; 2: a 2D stage takes its name's cube (tex_kind_of) */
} SvMat;
/* The maps found and not read: the name asked, the file found and its kind (image_describe). */
typedef struct SvUnread {
    char name[64], file[64], kind[160];
} SvUnread;
typedef struct RsvMat {
    char name[48], drawn[40];
    int8_t kind; /* shader_rain_kind */
    uint8_t mod; /* a mod's program */
} RsvMat;

/* At the start of a car's draw (the game's conditions): the watched car with Player Detail 1 or more, or any car during
   a replay, within 50 m of the camera on the ground (and 400 m: the frame's animated parts), not when the view is a
   cockpit and the car's front wheels are not drawn there; the wheels its display mode animates (outside the four,
   cockpit the front two, TV cockpit the four with Shadows In TV Cockpit, else the front two), each while its tyre is
   on. */
/* The pull a car's suspension keeps (the game writes the vertices of the car's own mesh only while the draw's
   conditions hold, for the wheels its display mode pulls whose tyre is there; the mesh keeps its last shape otherwise):
   per wheel, the wheel's place and the carrier's turn it was last pulled with, and the wheels ever pulled (a wheel
   never pulled stays at rest). One per car drawn with the model (its draw id + 2), made at its first draw. */
typedef struct SuspCar {
    float d[4][2], u[4][2];
    float h[4][3]; /* ~Hub Damage: the hub's shift along the car, its toe and camber it was last pulled with */
    unsigned have;
} SuspCar;

/* ---- The deformation of the cars (spec_deformation; deform.h) ---- The game dents the meshes of every
   DeformableInstance of every car: each car's own scene, every LOD. The port's models are shared by the cars drawn with
   them: the model keeps each deformable part's rest (its CPU mesh: verts), each vertex's limit, the ForceFieldSpheres'
   vertices and the faces its normal is made from (DentPart); each car drawn with the model keeps its list of operations
   and, for each part a dent moved, its vertices and its own buffer (DentCar). An opponent model has its tables with
   ~Deform AI Cars only (their CPU meshes and their copies: a port choice of memory). */
struct DentCar {
    DeformList list;
    int parts;      /* the length of v and vbo: the model's parts when they were made */
    float **v;      /* each part's vertices as this car has them (8 floats: place, normal, map), 0 at rest */
    unsigned *vbo;  /* the buffer they are drawn from */
    struct SoftCar *soft; /* the port's soft pieces of this car (~Soft Pieces), 0 none */
};

/* A vertex of a mesh in the grid of centimetre cells the faces look their corners up in (dent_faces). */
typedef struct DentRec {
    int64_t key;
    int part, v;
} DentRec;

/* ---- The port's soft pieces (port.h ~Soft Pieces, ~Soft Hinge Frequency, ~Soft Hinge Damping, ~Soft Hinge Yield,
   ~Soft Hinge Break, ~Part Torn Off By The Air; soft.h; PORTING "Pieces half torn off and soft bodies (port choice)") ----
   Not the game's: its pieces are rigid (their dents aside). The port's, the drawing only: each wing, DEBRIS and large
   follower of the body (a group: one instance) is cut at the model's load into a few rigid panels (soft.h: 4 columns
   along its length, 1 or 2 rows across its plate), its meshes' vertices on a panel's side made one per panel (so that
   the panels can come apart; welded while their hinge holds). Once a dent reaches the piece, it hangs (~Part Half Torn
   Off, the simulation's state the frame gives) or it is knocked off, its panels move: each vertex is its dented place
   carried by the panel its place lies in (by the panel of its own triangles once a hinge between the two broke), its
   normal turned with it, written into the car's own buffers each frame it moves (soft_vbo). A panel only turns and moves
   as a whole: no face is ever stretched or shrunk; an edge across a fold is its chord. The panels live in the car's
   axes, held at their mounts (a wing's middle columns, any other piece's every panel; a hanging piece's kept half only,
   its loose crease weak; a knocked off piece weakly to its whole rest, in its object's axes), loaded by the frame's
   gravity less its acceleration, the air past each panel by its turn in the flow, a wing's downforce, a damaged loose
   panel's flutter, the ground at rest under the car; a dent kicks the panels it reaches and softens the piece. A half
   the simulation tore off (~Part Torn Off By The Air) leaves the car's panels and becomes its own object, drawn with its
   own panels (soft_object_frame). Without ~Soft Pieces the panels stand still: only a half torn off is cut away. It
   sleeps after a second without motion. */
#define SOFT_CLUSTERS 32
#define SOFT_LINKS 64
#define SOFT_LINK_SPANS 4
/* A join between two groups of triangles (a, b) of the two panels of hinge h, where they touch at its side: the heights
   along the plate's normal of their points of touch, in spans (SOFT_SIDE_SPLIT apart: another element), each its count
   of them. */
typedef struct SoftLink {
    unsigned char h, a, b, ns;
    float lo[SOFT_LINK_SPANS], hi[SOFT_LINK_SPANS];
    int n[SOFT_LINK_SPANS];
} SoftLink;

typedef struct SoftGroup {
    int inst, bit;           /* the instance; the piece's PHYS_GONE bit (4..17), -1 a follower of the body */
    float lo[3], hi[3];      /* its meshes' box, car space (every LOD) */
    int wing;
    SoftLayout L;            /* its panels */
    /* Its groups of triangles (soft_group_geometry; PORTING "Nothing hangs on nothing: pieces and panels without a
       support (port choice)"): each panel's triangles of the closest level that touch, one group each (nclu, 0: none
       read, the panels alone), the group's panel and box at rest; the joins between two groups of neighbouring panels
       across their hinge (nlink). */
    int nclu, nlink;
    unsigned char clu_pan[SOFT_CLUSTERS];
    float clu_lo[SOFT_CLUSTERS][3], clu_hi[SOFT_CLUSTERS][3];
    SoftLink link[SOFT_LINKS];
    /* ~Part Needs A Support (support_panels): what each group's triangles touch (PHYS_SUP_BODY, the pieces' halves:
       physics.h PhysPartModel.support), the groups that touch nothing and that no group touching something reaches
       (they rest on themselves, as the model has them); pan_sup: each panel's groups'; pan_ok: read, and some group
       touches something. */
    unsigned clu_sup[SOFT_CLUSTERS], clu_self;
    unsigned pan_sup[SOFT_PANELS];
    int pan_ok;
} SoftGroup;

typedef struct SoftState {
    SoftBody b;
    int on, mode;            /* mode: 0 on its mounts, 1 / 2 hanging from its high / low half, 3 knocked off, 4 a half's object */
    unsigned frame;          /* the frame it was stepped at */
    float pv[3], pp[3], acc[3], pt;
    int seen;
    int cut;                 /* the simulation's half torn off it applies (1 low, 2 high), 0 none */
    unsigned ver;            /* its panels' version: each part's buffer is made again at its next draw when older */
    /* Its frame now (the car's or its object's pose: a point x of the frame is fp + x[j] fr[3 j..]) and the frame's
       velocity; the panels come off (SoftBody.loose) live in the world: their clock, their steps without motion, the
       ground's height last found under each one. */
    float fp[3], fr[9], fv[3];
    int fon;
    float lt, lgy[SOFT_BODIES];
    int lquiet;
    /* The body that carries each of its groups of triangles (SoftGroup's): CLU_OWN its panel; a body of its own once it
       came off alone (soft_settle); CLU_AWAY none here (a half's object: it came off the car before the tear). */
    unsigned char clu_body[SOFT_CLUSTERS];
    /* In a replay drawn from the records (spin_car_soft_play): the records it was made from and the share between them. */
    const unsigned char *rec_a, *rec_b;
    float rec_f;
} SoftState;
#define CLU_OWN 0xFF
#define CLU_AWAY 0xFE

/* The three states a group can have on a car: the piece on its car, its half the air tore off (that half's object), the
   piece knocked off (its object, a state of its own: after a repair the piece is drawn on its car again while its old
   object still lies on the track). */
#define SOFT_CAR 0
#define SOFT_HALF 1
#define SOFT_OBJECT 2
#define SOFT_KINDS 3
struct SnapLast;
typedef struct SoftCar {
    int groups, parts;
    SoftState **st[SOFT_KINDS]; /* per group, made at its first move */
    float **v[SOFT_KINDS];      /* per part, the drawn vertices (8 floats) */
    unsigned *vbo[SOFT_KINDS];
    unsigned *wv[SOFT_KINDS];   /* per part, the version of the panels its buffer was made from (0 none) */
    float t, pos[3], vel[3], acc[3];
    int seen;
    unsigned semi, gone, cut;
    /* What the replay's records last took of each group's state of each kind (spin_car_soft_capture), made at its first
       record. */
    struct SnapLast **last[SOFT_KINDS];
} SoftCar;
/* The soft panels' edges measured (spin_soft_measure). */
typedef struct SoftEdgeMeasure {
    unsigned n;
    float up_in, upm_in, up_x, upm_x, down;
} SoftEdgeMeasure;
#define SUP_GAP 0.005f

/* ---- The soft pieces in the replays (PORTING "Soft pieces in the replays and at the monitor (port choice)") ---- The
   soft pieces are the drawing's own simulation, stepped at the frames' times on the pose drawn. A replay's car is drawn
   from the samples the recorder thinned, at other frames' times: run again on it, the panels would not fold, break and
   come off as they did (the folds' set, the breaks and the panels that come off are thresholds), and a replay gone back
   started from the end's state. What the live drawing showed is recorded instead, as the game records its free objects
   rather than running them again (spec_replay 10.2): each group's state of each kind, whenever a panel moved past
   SNAP_TOL_X or SNAP_TOL_Q since its last record (at most once in SNAP_GAP) or its panels changed (a fold broken, a
   panel come off, a half cut, the state made or given back), in a record of its own (spin_car_soft_capture); race.c
   keeps them by car and time and the recorder writes them (the port's event, class 7). A replay draws each state from
   the records about its time (spin_car_soft_play): the last one at or before it, the panels' poses carried toward the
   next one by the share of the way; nothing steps. A replay without them (an older file) runs the panels again. A
   record (little-endian): its version, the group, the kind (bit 2: the state on; without it the state given back), the
   bodies np, the time (float); then the panels ng, the hinges nh, the mode, the half cut, the masks loose, gone and
   broken (16 bits), the count of the groups of triangles come off alone, the group's piece (its PHYS_GONE bit + 1, 0 a
   follower of the body) and a 16-bit sum of its box (snap_group_sign: a record of another model's group is left out),
   then each group come off alone (its index and its body); then each body not gone: on the piece its offset from its
   rest centre in the frame's axes (3 x int16, 1/SNAP_UNIT m), come off its place in the world (3 floats); then its turn
   as a rotation vector (3 x int16, 1/SNAP_TURN rad). */
#define SNAP_VER 1
#define SNAP_HEAD 22
#define SNAP_UNIT 4000.0f
#define SNAP_TURN (32767.0f / 3.14159265f)
#define SNAP_TOL_X 0.002f
#define SNAP_TOL_Q 0.004f
#define SNAP_GAP (1.0f / 30.0f)
/* A state whose frame stands still (a car stopped, a piece lying on the track: its frame moved less than 1 cm since its
   last record) and whose panels moved less than SNAP_STILL_X is recorded at most every SNAP_GAP_STILL: what still
   trembles is drawn between two records (a swing past it, a piece hit or torn, keeps SNAP_GAP). */
#define SNAP_GAP_STILL 0.25f
#define SNAP_STILL_X 0.01f

/* What the records last took of a state: its masks and poses, its frame's place, the record itself (written again at
   the last time the state was seen unchanged, before a record that follows a still spell: a replay then holds the still
   state until that moment instead of carrying it toward the next one over the whole spell). */
typedef struct SnapLast {
    int on, pending;
    unsigned ver;
    float t, tprev;
    int np, mode, cut;
    unsigned loose, gone, broken;
    unsigned char clu[SOFT_CLUSTERS];
    float x[SOFT_BODIES][3], q[SOFT_BODIES][4], fp[3];
    int rec_n;
    unsigned char rec[SPIN_SOFT_REC_MAX];
} SnapLast;

/* ---- The port's followers of the body (port.h ~Lights Follow The Body, ~Parts Follow The Body, ~Follow Rigid Radius;
   PORTING "Deformation of the cars: the lights and the other parts follow the body (port choice)") ----
   The game dents only the meshes of the DeformableInstance (spec_deformation 7): the headlights, the rear lights, the
   mirrors, a front clip, an underside, the meshes of any instance the damage file does not name stay where they were
   while the body around them goes in, and float in front of a crushed nose. The port moves them with the body under
   them: each vertex of such a part takes the move of the FOLLOW_K body vertices nearest its rest place (the body's
   meshes of LODIn 0 the game dents), weighted by the inverse of their squared distance (a centimetre added); a small
   instance (its sphere's radius under ~Follow Rigid Radius: a lamp, a mirror, a handle) moves whole instead, turned and
   carried as the body vertices nearest it are (the rigid move that fits them best, Horn's quaternion), so that its shape
   is kept. The idea of carrying a rigid part by the body's points around it comes from the props and flexbodies of
   Rigs of Rods (docs.rigsofrods.org, the truck file's props and flexbodies; no code taken). Only the drawing moves: the
   simulation is the game's. Not followed: the wheels and their spindles, the spare wheels, the steering wheel, the
   wipers, the driver (helmet, body, arms), the cockpit's own instance, the suspension the wheels pull (the
   roadmap's "The deformation's suspension and hub"), the instruments, a showroom's scene. */
#define RIG_ANCH 32 /* the body vertices a rigid follower is carried by */
struct DentRig {
    int inst;
    int n;
    uint32_t anch[RIG_ANCH];
    float c0[3];
};

/* The body's vertices the followers are bound to: those of the parts the game dents, of LODIn 0, in cells of 0.1 m. */
typedef struct FollowBody {
    DentRec *rec;
    int n;
} FollowBody;

/* Instance bounds are taken undamaged; then every piece goes to GPU buffers. Only deformable pieces keep
   their CPU vertices (re-uploaded after a hit), the rest are freed. */
/* The rain on the cars' survey of the race model just loaded (matsurvey with "matrain"): its parts of the nearest level
   (not the scene's), each kept by its material: how its draws take the rain, its class, dry by its exposure (none of its
   vertices over the exposure's floor), its area and its facing up, the cabin's glass and the windscreen's water. */
typedef struct RsvGroup {
    int mat, parts, kind, mod, dry, inside_only, glass_cab, unwrap, up_dry, src, dst, test, light;
    float area, area_dry, area_up_dry, expo_sum, up_h; /* up_h: the highest of its dry parts facing up, in the body's height (0..1) */
    long verts;
} RsvGroup;
/* The sky over the driver (rain_roof_over_cockpit): its directions, the cone within 30 degrees, a head's shell. */
enum { ROOF_RINGS = 13, ROOF_DIRS = 469, ROOF_CONE = 61 };
#define ROOF_SHELL 0.25f /* a head: every point of a helmet within 0.25 m of an eye inside it */

typedef struct {
    int cover;     /* the directions within 30 degrees that meet the roof (beyond the shell's reach when there is one) */
    int cover_all; /* the same, counting the shell's surfaces */
    int shell;     /* every direction down to the horizon met within ROOF_SHELL */
    float reach;   /* the farthest of the directions' nearest surfaces, -1 when a direction meets none */
} RoofSky;
/* The rain's survey of the player's car (spin_rain_report). */
typedef struct RainSurvey {
    int made;               /* the exposure made (rain_expo_prepare reached the survey) */
    int open, glass_model;  /* the cockpit open; the glass's unwrap made */
    float cock_mean;        /* the cockpit's view's opaque parts' mean exposure */
    int roof, eye_own;      /* the sky over the driver's eye sought (-1 not: its view under no open sky); the eye the car's own */
    float eye[3];
    RoofSky sky;
    RsvGroup *g;
    int n, cap;
} RainSurvey;

/* ---- partsurvey (port tool, spin.h SpinPartSurvey; apps_surveys.c apps_part_survey and apps_car_survey) ----
   While on (spin_parts_begin), a load (the showroom's, or carsurvey's race model) notes what became of each mesh its
   GEN asks: the lines that load none, the meshes read without being drawn and why (MeshReq.hide), where the window gave
   the others, whether they were found and read (ps_mesh, ps_refused); after the LOD (ps_census) each car part keeps its
   mesh's name, and spin_parts_end, once the textures are bound, tells which parts are not drawn at 5 m and why. */
enum {
    PS_TAKEN, PS_MISSING, PS_REFUSED, PS_ABSENT, PS_EMPTY, PS_OFF, PS_VIS, PS_COCKPIT, PS_BARE, PS_LOD_NONE,
    PS_LOD_OTHER, PS_TEX_KEPT,
    PS_OFF_LINE, /* meshes not drawn by the Render= or Visible= of their own line (MESH_OFF_LINE) */
    PS_OFF_INST, /* meshes not drawn by their instance's Render= (MESH_OFF_INST) */
    PS_NO_MESH,  /* lines holding "MeshFile=" that load no mesh by the game's key rule (spin_gen.c gen_key) */
    PS_LOD_NEVER, /* parts whose LODOut is not past their LODIn: the game's LOD draws them at no distance */
    PS_CMP_OTHER, /* ~Compound Tyre Meshes (port.h): a compound tyre of another compound than the one mounted */
    PS_CAUSES
};

/* GL state as last set by the part loop; -1 = unknown. */
typedef struct DrawCache {
    int textured;
    unsigned tex;
    float bias;   /* the level bias the basic program samples tex with */
    int test;
    int lighting;
    int cull;
    int src, dst;
    float color[4];
    float ref;
    int prog;     /* a program drew last */
    /* The material the bound program holds (model, material, base map, colour, unlit): the same again is not bound
       again. */
    const void *b_model;
    int b_mat, b_bright, b_prog;
    unsigned b_tex;
    int b_entry; /* g_part_entry */
    float b_c[4];
} DrawCache;
#define PART_RUNS 16
typedef struct PartRuns {
    int n;
    int first[PART_RUNS], count[PART_RUNS];
} PartRuns;
/* The cost of the parts drawn (spin_prof_line). */
typedef struct CarPartsCost {
    uint64_t prep, state, susp, cull, upload, bind, draw, worst;
    unsigned calls, parts, binds, draws, uploads, upload_kib;
    char worst_name[40];
    int worst_v, worst_i;
} CarPartsCost;

/* A part with its material's states (spec_shaders 6.1): culling unless double-sided, the test of a chroma stage (">="
   its reference), its program, or the fixed pipeline with the base map. bright draws it unlit (a lit lamp). Into the
   port's maps (g_caster: the sun's cascades, the cars' cover map) the depth program alone draws it, the backend's for
   the basic program in such a pass: its place through its model-view, cut by its base map's alpha as the depth of its
   program cuts it (shader_caster_cut), its material neither bound nor its maps; the same depth as through its
   program. */
/* ---- the port's rain on the cars (rainfx.h, ~Rain Car Wetness): each car's block for the lit programs by its draw
   slot (its draw id + 2: the safety car 0, the player 2, the AI i 3 + i), and whether one is bound ---- */
#define RAIN_SLOTS 136

/* spec_circuits 11: an animated part's state for the car being drawn, its copy made from the part's load state the
   first time that car is drawn with the model; the view it last stepped in and the warning state put on it (-1 none
   yet). 0 when no room. */
typedef struct CarAnim {
    TexAnim ta;
    unsigned view;
    int8_t applied;
} CarAnim;

/* spin.c: the cars' models. */
void *list_fit(void *items, int *cap, int n, size_t size);
extern GenBlock *g_blk;
extern int g_blk_n, g_blk_cap;
extern int g_gen_blk;
extern int g_adopt_lay;
extern float g_mark_lay[12];
extern int g_wt_keep;
extern const WiperFile *g_wt_live;
extern SpinWiperMesh *g_wt_mesh;
extern int g_wt_mesh_n;
extern char (*g_wt_names)[64];
extern int g_wt_names_n;
extern char g_wt_cockpit[PATH_CAP];
extern int g_wt_marks_on;
extern int g_pose_moved;
extern float g_pose_most;
extern char g_pose_most_mesh[64];
extern PoseMove g_pose_list[POSE_LIST];
extern SpinModel g_player_model;
extern SpinModel **g_models; /* [0] the player's, 1 .. g_body_slots the opponents' */
extern int g_body_slots;
/* The opponents' slots doubled, the table before kept to the end (a step may be reading it); 0 without memory. */
int body_slots_grow(void);
/* What an opponent model's load reads of the game's own state, read on the main thread when it is asked for, so that
   the rest may run on the load thread (spin_async.c; PORTING "Models loaded without holding a frame"): its GEN and
   upgrade levels (their key, up_tokens_key), whether it is the player's GEN, its cockpit info (physics_load.c
   phys_cockpit_text) and its driver's eye (race_cameras.c race_vehicle_eye), what the ask leaves out (SPIN_ASK_*), and
   the main thread's floating-point state and random word (plat.h ThreadState). */
typedef struct BodyAsk {
    char path[PATH_CAP];
    char gen[320];
    char type[32][64]; /* its upgrade types' names: picks[k].type points here */
    SpinUpgradePick picks[32];
    int np;
    unsigned key;
    int twin;
    unsigned flags;
    char *cockpit; /* the merged text (0 none), the load's to free */
    int cockpit_merged;
    float eye[3];
    int eye_own;
    int main_read; /* cockpit and eye read (body_ask_main_reads) */
    /* SPIN_ASK_PAINT: the car's folder, its DefaultLivery and the track's event (its maps made with it: livery_warm) */
    char paint_dir[PATH_CAP], paint[96], event[72];
    ThreadState state;
    /* its reads in steps (body_ask_step): the next one, the AI's upgrade code (has_code), its upgrade file, and what its
       levels found (> 0 the body that has that model, -1 no model to load, 0 one to make) */
    int step;
    unsigned char code[8];
    int has_code;
    char up_path[PATH_CAP];
    int found;
} BodyAsk;
/* spin_load.c: the ask's reads on the main thread, in steps a frame may take one at a time (spin_async.c): the VEH's
   GEN, its upgrade file, its levels with their key and the body that has that model already, then, for a model to
   make, its cockpit's text and its driver's eye. */
enum { ASK_STEP_GEN, ASK_STEP_UPGRADES, ASK_STEP_LEVELS, ASK_STEP_COCKPIT, ASK_STEP_EYE, ASK_STEPS };
/* spin_load.c: an ask begun (no read yet): its VEH, its AI upgrade code (0 none) and flags (SPIN_ASK_*), the main
   thread's state. */
void body_ask_begin(const char *veh_path, const unsigned char *code, unsigned flags, BodyAsk *a);
/* spin_load.c: the ask's next read step; 1 when it has none left (a->found: after its levels, the body that has its
   model or -1; after its eye, 0: a model to make). */
int body_ask_step(BodyAsk *a);
/* spin_load.c: the ask read on the main thread up to its levels: the body loaded already (> 0), 0 when it is to be
   loaded (a filled), -1 when it has no race model to load. */
int body_ask_read(const char *veh_path, const unsigned char *code, unsigned flags, BodyAsk *a);
/* spin_load.c: a free body for a new model (one not wanted freed, or the table grown); 0 none. */
int body_slot(void);
/* spin_load.c: the model made from the ask into m, as body `slot` (the load thread's or the main thread's); 1 when it has
   a race model. */
int body_fill(BodyAsk *a, SpinModel *m, int slot);
/* spin_load.c: a model given back whole (its meshes, buffers, textures' references, its own memory); the player's
   current again. */
void body_model_free(SpinModel *m);
/* spin_load.c: what follows a model's load on the main thread (the GPU memory budget's count, the memory's log lines). */
void body_after(int slot, int ok);
/* spin_load.c: what the load reads on the main thread of the game's identity files (its cockpit info, its driver's eye),
   read there for a model the load thread makes. */
void body_ask_main_reads(BodyAsk *a);
/* spin_load.c, the ask's reads on a thread that prepares cars (carprep.h; its physics' tables its own: physics.h
   phys_work_private): its GEN, upgrade file, levels and their key, and with whole its cockpit's text and its driver's
   eye too (read whether a model is made or not); 0 when the VEH names no GEN (found -1). body_ask_search, main thread
   after them: the body that has its model (> 0), -1 none to load, 0 one to make, as the steps' answer (body_ask_step;
   with whole, the ask is then over: body_job_add takes it). */
int body_ask_reads(BodyAsk *a, int whole);
int body_ask_search(BodyAsk *a);
/* spin_load.c: a copy of an ask (a job's) made to name its upgrade types from its own names: its picks pointed into the
   ask it was copied from, freed once its asker has the answer (the load would then have fitted the wrong tokens). */
void body_ask_picks_own(BodyAsk *a);
/* spin_load.c: the ask whose model this thread is making (body_fill), 0 none. */
BodyAsk *fill_ask(void);
/* spin_async.c: a port choice as a model's load reads it: off when its ask leaves out what it makes (SPIN_ASK_*). */
int load_port_on(PortChoice c);
/* spin_async.c: the model asked of the load thread with the same GEN and levels, waited for (its body), 0 none. */
int async_body_waited(const BodyAsk *a);
/* spin_async.c: the track's texture of that name for the load thread (track_textures.c track_tex_known,
   track_borrow_tex, read on the main thread: a seen region adds textures while the frames go on). */
int async_track_tex_known(const char *key);
unsigned async_track_borrow_tex(const char *key);
extern PLAT_THREAD_LOCAL int g_keep_cockpit;
extern PLAT_THREAD_LOCAL int g_body_twin;
extern PLAT_THREAD_LOCAL char g_spin_status[96];
extern float g_yaw;
extern ShowroomTurn g_turn;
extern float g_room_dist, g_room_move[3];
extern int g_room_last_y;
extern PLAT_THREAD_LOCAL GlviewScene g_view;
extern PLAT_THREAD_LOCAL char g_veh_dir[PATH_CAP];
extern PLAT_THREAD_LOCAL char g_root[PATH_CAP];
extern char g_vehicles_override[96];
extern PLAT_THREAD_LOCAL char g_genstring[24];
extern LiverySet g_player_set;
extern LiverySet g_sets0[LIVERY_SETS];
extern LiverySet *g_sets;
extern int g_sets_n, g_set_next;
extern LiverySet *g_ghost_set;
extern char g_skin[96];
extern float g_ghost_brake;
extern float g_ghost_brake_temp[4], g_ghost_glow[4];
extern int g_ghost_glow_on;
extern int g_ghost_on;
extern int g_focus_cockpit;
extern PLAT_THREAD_LOCAL char g_ghost_sig[400];
extern float g_ghost_steer;
extern int g_watched;
extern unsigned g_hd_tex[GENERIC_SLOTS];
extern unsigned char g_hd_got[GENERIC_SLOTS];
extern char g_hd_sig[400];
extern unsigned g_hd_bytes;
extern unsigned g_tex_total;
extern PLAT_THREAD_LOCAL int g_occ_over;
extern unsigned g_run_mask;
extern SpinCarState g_state;
extern unsigned g_tick, g_tick_show, g_tick_car;
extern char g_veh_path[PATH_CAP];
extern PLAT_THREAD_LOCAL int g_glow_n;
extern char (*g_pick_type)[48];
extern SpinUpgradePick *g_picks;
extern int g_pick_count, g_pick_cap, g_pick_type_cap;
extern int g_view_mode;
extern int g_draw_ghost;
extern unsigned g_gone_mask;
extern int g_piece_only;
extern int g_ghost_warn;
extern int g_ghost_head, g_ghost_rain, g_ghost_reverse, g_ghost_backfire;
extern int g_ghost_driver;
extern float g_cam_eye[3];
extern int g_cam_valid;
extern PLAT_THREAD_LOCAL MasSearch g_search;
extern PLAT_THREAD_LOCAL int g_tex_skip;
extern PLAT_THREAD_LOCAL int g_body_load;
/* A model's load timed by step, in microseconds (port tool: each opponent model's "load" line in log.txt, PORTING "Files
   read ahead on the load threads"): its VEH and GEN read, its window opened, its meshes read, parsed and
   adopted, what follows them, the parts measured and uploaded, its textures (of them: read, made), its log lines. */
typedef struct SpinLoadTimes {
    uint64_t gen, window, mesh_read, mesh_parse, mesh_adopt, finish, measure, upload, tex, tex_read, tex_make, logs;
} SpinLoadTimes;
extern PLAT_THREAD_LOCAL SpinLoadTimes g_lt;
extern int g_cat_tex, g_cat_geo;
extern int g_plan_models_left, g_auto_opp;
extern RegTex *g_reg;
extern int g_reg_count, g_reg_cap;
int reg_room(void);
extern unsigned g_spill_total;
extern unsigned g_track_taken, g_matreg_taken;
unsigned tex_heap_bytes(unsigned tex);
unsigned buf_heap_bytes(unsigned buf);
size_t heap_in_use(void);
void peak_watch(const char *file, size_t bytes);
void peak_sync(void);
extern PendTex *g_pend;
extern float *g_pend_span;
extern signed char *g_pend_slot;
int part_room(int n);
int frame_room(SpinPart *part, int n);
unsigned *part_frame(const SpinPart *part, int f);
void use_player(void);
extern const char *const k_wheel_sections[4];
int corner_of(const char *token);
int has_word(const char *text, const char *word);
int aux_tyre_corner(const char *name);
int spin_tyre_instance(int inst);
void spin_frames(SpinPart *part, const GmtMaterial *m, int tread, const TexUse *use);
void mark_corner(int first, int corner, int tyre_token, int geom);
int mesh_light(int inst, const char *mesh_name);
void lamp_pairs(void);
int name_match(const char *name, const char *want);
extern PLAT_THREAD_LOCAL unsigned char *g_dv_on, *g_dv_walk, *g_dv_mesh;
extern PLAT_THREAD_LOCAL OmniList *g_car_lights;
extern PLAT_THREAD_LOCAL int *g_light_pick;
extern PLAT_THREAD_LOCAL signed char *g_feel_role;
extern PLAT_THREAD_LOCAL int g_dv_on_cap, g_dv_walk_cap, g_dv_mesh_cap, g_car_lights_cap, g_light_pick_cap, g_feel_role_cap;
int inst_scratch_room(int n);
int add_instance(const char *name);
void grab_token(const char *line, const char *key, char *out, size_t cap);
int line_key(const char *line, const char *key, char *out, size_t cap);
extern SpinSurveyNote g_survey_fn;
extern void *g_survey_ctx;

/* spin_survey.c: the material survey of the cars. */
int survey_where(const char *name, char *out, size_t cap);
void survey_note(int kind, const char *name, const char *where);
void sv_missing(const char *name);
void sv_unread(const char *name, const char *file, const char *kind);
/* A stage's cube map, kept under its registry key like the other maps. */
void sv_flat(const char *name);
void sv_flat_dds(const char *name);
void sv_c2d(const char *name, int cube_on_2d);
extern int g_rsv_on;
extern RsvMat *g_rsv_mat;
extern int g_rsv_mat_cap;
int spin_mat_for(const GmtMaterial *m);

/* spin_textures.c: the cars' textures. */
unsigned upload_named(const char *name, int frame, const TexUse *use, int tiled);
int pull_named(const char *name, uint8_t **out, size_t *out_size);
int tex_cap_for(unsigned stage_flags);
void tex_whole(const char *name, const char *path, const char *member, uint32_t key, TexSrc *src, uint64_t t0);
int pull_tex_path(const char *path, const char *name, unsigned stage_flags, uint32_t key, TexSrc *src);
uint32_t use_key(const TexUse *use);
unsigned cached_tex(const char *key);
unsigned keep_tex_sized(const char *key, unsigned tex, unsigned bytes);
unsigned gl_bytes(const GlTex *t, int format, int mips);
unsigned keep_tex(const char *key, unsigned tex);
void release_tex(unsigned tex);
unsigned upload_bytes(const char *key, const char *name, uint8_t *data, size_t size, int repeat);
GlTex make_tex(const char *file, TexSrc *src, const TexUse *use, int skip, int max_side, int tiled, int opaque,
               unsigned *bytes);
unsigned upload_tex(const char *key, const char *file, TexSrc *src, const TexUse *use, int tiled);
extern PLAT_THREAD_LOCAL int g_win_late;
extern PLAT_THREAD_LOCAL char g_late_kept[LATE_KEPT][64];
extern PLAT_THREAD_LOCAL unsigned char g_late_cube[LATE_KEPT];
extern PLAT_THREAD_LOCAL int g_late_kept_n, g_late_cube_n, g_tex_cube;
void late_kept_line(void);
int texture_files(const char *base, const char *ext, char files[2][224]);
int texture_order(const char *base, const char *ext, char files[2][224], int *late);
/* 1 when a texture is held already, no file to read for it: a material's (upload_named), a listed stage's (g_want). */
int named_tex_known(const char *name, int frame);
int want_known(int i);
/* A car model's files read ahead (spin_plans.c, readahead.h): its load recorded as its plan; within the load, the
   files of its window put for the threads as soon as it names them (its meshes, then its textures). */
void plan_record_begin(const char *veh_path, int variant);
void plan_record_more(const char *veh_path);
/* write 0: kept in memory only (a model of a field: completed with its textures by bodies_finish) */
void plan_record_end(int ok, int write);
/* The files the loads between them put, let go of when the outermost ends (what they did not ask for). */
void read_ahead_open(void);
void read_ahead_close(void);
int read_ahead_file(const char *name);
void read_ahead_meshes(void);
void read_ahead_textures(void);
void lamp_glow_note(const GmtMaterial *m);
int disc_glow_material(const GmtMaterial *m);
TexUse material_use(const GmtMaterial *m);
extern int g_tk_n, g_tk_cap;
int tex_kind_stage(const GmtStage *st);
int tex_kind_of(const GmtStage *st);
void tex_kind_mesh(const GmtMesh *mesh, int drawn);
extern StageWant *g_want;
extern int g_want_n, g_want_cap;
unsigned want_stage(const GmtStage *st, int cube, int file);
void bind_wants(void);
extern int g_est_seen_n, g_est_seen_on;
int estimate_textures(int first, uint64_t sum[4]);
int plan_textures(int first, const char *what);
extern int g_defer_on;

/* spin_livery.c: the cockpit's file and the liveries. */
GlTex cockpit_load(const char *name, void *ctx);
int cockpit_read(const char *name, uint8_t **data, size_t *size, void *ctx);
const char *base_name_of(const char *path);
int generic_slot(const char *material);
const char *current_event(void);
void veh_livery_lines(const char *text, LiverySet *ls, const char *event);
int livery_files(const LiverySet *ls, int slot, LiveryFile out[3]);
void livery_key(const LiveryFile *lf, char *key, size_t cap);
int livery_read(const LiveryFile *lf, char *file, size_t fcap, uint8_t **data, size_t *size);
/* A livery slot's file as lent_tex finds it (the same candidates, the same order), read into memory (malloc'd, the
   caller's), its name in file. */
int livery_lent_bytes(const LiverySet *ls, int slot, uint8_t **data, size_t *size, char *file, size_t fcap);
void livery_first_file(const LiverySet *ls, int slot, char *out, size_t cap);
unsigned upload_generic(int slot);
unsigned livery_tex(const LiverySet *ls, int slot);
void hd_free(void);
unsigned hd_livery_tex(int slot);
LiverySet *ghost_set(const char *dir, const char *livery, int vslot1);
/* spin_livery.c: the paint of a car of that folder and DefaultLivery made into the current model, as its first draw
   would make it, and the folder's livery lines kept for that draw (the models' load thread: SPIN_ASK_PAINT). */
void livery_warm(const char *dir, const char *livery, const char *event);
int livery_on_base(const LiverySet *ls, int slot);
void forget_ghost_textures(void);

/* spin_gen.c: reading a GEN. */
/* Head and brake glows are switched only when both instances of the pair exist (HLIGHTDS and HLIGHTPS, BLIGHTDS and
   BLIGHTPS, spec_phares 5.2): with one of a pair missing, the other keeps image 0. The beam too follows the headlights
   only with both head lamp instances (the game switches the projector in the same place, spec_phares 6.1); without them
   it keeps its Active= (g_proj.paired). An instance is there when its GEN makes it, whatever its meshes: the game finds
   it by its name in the car's scene, a Render=False mesh in it (SSTR's 997s' HlightDS) or none read; not when a
   VisGroups bit outside the load mask leaves its block out. */
unsigned visgroup_load_mask(void);
size_t normalize_line(const char *in, char *out, size_t cap);
void gen_dir_line(const char *line, GenDirs *list);
/* The SearchPath and MASFile lines of a scene's text, in order: a GEN's with its tokens replaced (ctx), or a scene
   without tokens (0). */
void gen_dirs(const char *text, const GenCtx *ctx, GenDirs *dirs);
int feel_role(int inst);
int shadow_made(int inst);
void parse_gen(const char *text, const GenCtx *ctx, MeshReqs *list, GenDirs *dirs);
int picked_level(const SpinUpgradePick *picks, int pick_count, const char *type);
void parse_upgrade_defs(const char *path, TokenDefs *list, const SpinUpgradePick *picks, int pick_count);
void susp_free(SpinModel *m);
void clear_model(void);
extern PLAT_THREAD_LOCAL LampGlow g_glow[8];

/* spin_meshes.c: the model's meshes made from the GMTs. */
/* ---- the opponent models of a field: geometry first, then one plan for all their textures (port) ----
   A field is planted one model after the other (ai_start). Planned one at a time, the first models took the room and
   the last one found none: its geometry was heavier than what was held for it (2.0 to 7.4 MiB a model with
   RallyWorld). Between spin_bodies_begin and spin_bodies_end a model's load therefore stops once its geometry is in
   the GPU heaps: what its textures need to be loaded later is put aside (the GEN's window with its archives open, the
   listed stage maps, the base maps its parts wait for). spin_bodies_end then sizes the textures of all the new models
   together and loads them at one level. The same files, read later. */
void bind_pending(int first);
void receivers_by_top(void);
void model_shadow(const MeshReq *r, const float c[3], float radius);
void shadow_mesh_add(const MeshReq *r, const GmtMesh *mesh);
void lit_report(const char *who);
void adopt_mesh(GmtMesh *mesh, int inst, int light, float lod_in, float lod_out);
void pending_spans(int first);
void measure(void);
void projector_lamps(void);

/* spin_showroom.c: the showroom. */
int parse_floats(const char *line, const char *key, float *out, int n);
void default_view(void);
void find_root(void);
void vehicles_dir(char *out, size_t cap);
void dir_token(const char *dir, char *out, size_t cap);
int has_text_ci(const char *text, const char *needle);
int pack_scene(char *vdir, size_t cap, uint8_t **text, size_t *size);
int series_scene(char *vdir, size_t cap, uint8_t **text, size_t *size);
void load_showroom(void);

/* spin_projectors.c: the headlights' projectors. */
void upload_projector(void);
void upload_blot(void);

/* spin_body.c: the body's measures and moving parts. */
int sphere_visible(const float c[3], float r);
const RMat *part_rmat(const SpinPart *part);
int part_box_count(const SpinPart *part);
int occ_room(int n);
float part_dent_grow(const SpinPart *part);
void part_boxes(SpinPart *part);
uint8_t *part_vertices(const SpinPart *part, size_t *bytes);
extern int g_draw_id;
extern int g_susp_live, g_susp_replay, g_susp_cockpit_cam;
void car_kind_measure(const char *veh_path);
void susp_prepare(void);
SuspCar *susp_car(void);
void susp_begin(const float pos[3], const SpinWheels *wheels);
unsigned susp_vbo(SpinPart *part);

/* spin_dent.c: the deformation of the drawn meshes. */
DentCar *dent_car_of(int car, int make);
const float *dent_verts(const DentCar *dc, int p);
void dent_model_free(SpinModel *m, int lists);
extern PLAT_THREAD_LOCAL unsigned g_dent_ops, g_dent_uploads;
extern PLAT_THREAD_LOCAL uint64_t g_dent_us;
void dent_car_drop(DentCar *dc);
void dent_prepare(void);
void dent_run(DentCar *dc, const DeformPlan *plan);
void dent_reload(void);
unsigned dent_vbo(int p);
extern SoftRule g_soft_rule;
extern int g_soft_moves;
extern unsigned g_soft_steps, g_soft_uploads, g_soft_us;
extern float g_soft_clock;
extern int g_soft_which;
extern int g_soft_play;
extern unsigned g_soft_loose;
extern int g_soft_measure;
extern SoftEdgeMeasure g_soft_edges;
extern int g_dent_census;
extern PLAT_THREAD_LOCAL RainSurvey g_rsv;

/* spin_soft.c: the soft body panels. */
void soft_car_free(struct SoftCar *sc);
void soft_model_free(SpinModel *m);
uint32_t soft_word(int at, int tri, unsigned need, float d);
void soft_group_axes(SoftGroup *gr, int sup);
int soft_prepare(int split);
SoftCar *soft_car(DentCar *dc, int make);
void soft_kind_off(SoftCar *sc, int g, int kind);
void soft_group_off(SoftCar *sc, int g);
unsigned soft_vbo(int p);
int soft_loose_visible(void);
void soft_dent(DentCar *dc, const DeformOp *op);
void soft_object_frame(int bit, const float P[3], const float R[9], int kind, int drawn_half);
extern unsigned g_snap_recs, g_snap_bytes, g_snap_us;
int soft_part_loose(const SpinPart *part);

/* spin_rain.c: the rain on the car. */
void rain_body_box(float lo[3], float hi[3]);
void rain_expo_prepare(const char *veh_path);
int glass_auto(const SpinPart *part, float mid);
int glass_candidate(const SpinPart *part);

/* spin_pieces.c: the pieces of a car that come off. */
int sup_tris_touch(const float *const x[3], const float *const y[3], float at[3]);
void piece_begin(void);
void piece_mesh(int inst, const GmtMesh *mesh);
int mesh_mark(const MeshReq *r);
void piece_list(const MeshReq *r, const GmtMesh *mesh);
void piece_finish(void);
void wheel_centres(void);
void piece_halves(void);
void support_prepare(void);
void piece_log(void);

/* spin_load.c: loading a car's model. */
void defer_free(SpinModel *m);
extern PLAT_THREAD_LOCAL int g_sv_on;
extern PLAT_THREAD_LOCAL SvMat *g_sv;
extern PLAT_THREAD_LOCAL int g_sv_n, g_sv_cap;
extern PLAT_THREAD_LOCAL char (*g_sv_miss)[64];
extern PLAT_THREAD_LOCAL int g_sv_miss_n, g_sv_miss_cap;
extern PLAT_THREAD_LOCAL SvUnread *g_sv_unr;
extern PLAT_THREAD_LOCAL int g_sv_unr_n, g_sv_unr_cap;
extern PLAT_THREAD_LOCAL char (*g_sv_reg)[64];
extern PLAT_THREAD_LOCAL int g_sv_reg_n, g_sv_reg_cap;
extern PLAT_THREAD_LOCAL char (*g_sv_flat)[64];
extern PLAT_THREAD_LOCAL int g_sv_flat_n, g_sv_flat_cap;
extern PLAT_THREAD_LOCAL char (*g_sv_dds)[64];
extern PLAT_THREAD_LOCAL int g_sv_dds_n, g_sv_dds_cap;
int wslot_of_name(const char *name);
void wheel_offsets(const char *p);
/* g7: a wiper turns about its instance's origin (as the steering wheel): its first mesh's object origin, else that
   mesh's box centre (spec_retros_cockpit 5, 9.2). A blade in a posed instance below the root (the wiper tool's export:
   gen_poses composes its pose with that instance's) turns about that instance's y axis through the blade instance's own
   place in the car, as the game turns it. */
void wiper_pivot(const GmtMesh *mesh, int first, int inst, int blk);
void apply_activation(void);
void wslot_name(int w, char *out, size_t cap);
/* partsurvey's note of a MeshFile request of the last load (ps_census): its mesh, its instance, why it is not drawn. */
typedef struct PsReq {
    char name[64];
    char inst[24];
    int inst_i;               /* its instance, -1 none */
    unsigned char hide, lost; /* MeshHide; not found or not read as a GMT */
} PsReq;
extern int g_ps_on, g_ps_every, g_ps_loads;
extern int g_ps_n[PS_CAUSES];
extern int g_ps_meshes, g_ps_parts;
extern char g_ps_list[PS_CAUSES][1600];
extern PsReq *g_ps_req;
extern int g_ps_req_n;
extern int *g_ps_part, g_ps_part_n;
void ps_add(int cause, const char *name, const char *more);
void switch_variant(int variant);
extern const float *g_cur_mv;
extern float g_room_mv[16], g_part_mv[16];
extern float g_ffp_mv[16];
extern int g_ffp_loaded;

/* spin_draw.c: drawing a car's parts. */
/* ---- The suspension pulled with the wheels (spec_circuits 11.4; vehgfx.cpp: the damage file's xxSuspIns and
   xxSuspConn read, prepared at the load, pulled at each frame) ---- For each wheel, the instance its SuspIns names,
   else SUSPENSION (then only the vertices nearest that wheel, of the four tyres' places): of its meshes the last one of
   LODIn 0 (none: "Disabling suspension deformation"). Each vertex takes a weight from its |x| in car space: 0 at the
   inner point, 1 at the outer one, the points SuspConn's fractions of the span of |x| over the wheel's vertices (both 0
   without the key: no pull). At each frame the vertex goes to its rigid copy carried by the wheel (its offset from the
   wheel's place at the load, turned about z by the carrier's camber, then put at the wheel's place of now in x and y, z
   kept), by its weight: v + w (d + (R - I) q), d the wheel's move, q the offset, R the turn that takes the up axis to
   the carrier's up in the x-y plane (the game's matrix of the record's +260 / +272, the spindle's orientation). On the
   AI's model the spindle only steers: no turn. */
short dv_find(const char *name);
int inst_gone(int i);
/* ---- The model's wiper file (port choice ~Wiper Files; wiperfile.h; PORTING "The wiper tool (the port's own)") ----
   rFactor 1.255 turns a car's WIPERLEFT and WIPERFIGHT (spec_retros_cockpit 5); a car whose files name neither (every
   car tried) keeps them still. The port reads, for the GEN it loads, the player's file (plat_wipers_dir, the wiper
   tool's) or the modder's beside the GEN: in mesh mode the car's own blades become the game's wipers (an instance
   renamed, or faces taken out of a mesh into a new instance), turned as the game turns them about the file's axis
   through its pivot, from its first angle to its second at its speed; in shader mode the port's blades (~Rain Wipers)
   are laid where the file says; its [Glass] names the parts the rain's glass takes or leaves (wf_glass_mark). A car
   whose own files declare the game's wipers keeps them: of the file only its port-only blades and its [Glass]. */

void ffp_modelview(void);
void ffp_restore(const float *view);
int part_opaque(const SpinPart *part);
extern int g_dv_mode, g_dv_rear;
void dv_roles(void);
void dv_compute(int mode, int rear);
/* Whether the view drawn now has the car's own windscreen, what the port draws on it with it: not the mirror of the
   watched car, whose body the game leaves out (after dv_compute of this draw). */
int dv_screen_seen(void);
extern int g_chunk_half;
int inst_carrier_half(int i, int *half);
int inst_in_piece(int i, int piece);
int inst_off(int i);
extern int g_caster;
int part_hidden(const SpinPart *part);
/* The LOD range a part is drawn in on a car whose wheel holds the compound given (its rank in the car's TBC): the GEN's;
   with ~Compound Tyre Meshes (port.h) a compound tyre's the range written for it while its compound is mounted. 0 when
   it is another compound's tyre, not drawn. */
int part_lod_range(const SpinPart *part, int compound, float *in, float *out);
void cache_reset(DrawCache *dc);
void cache_blend(DrawCache *dc, int src, int dst);
void cache_lighting(DrawCache *dc, int on);
void cache_end(DrawCache *dc);
extern int g_ref_kind;
extern const OmniList *g_part_lights;
extern int g_part_entry;
extern int g_car_lit;
extern CarPartsCost g_parts_cost;
extern GfxRainCar g_rain_blk[RAIN_SLOTS];
extern int g_rain_bound;
void rain_car_bind(const float pos[3], const float rot[9]);
void draw_part_tex(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, const PartRuns *runs);
extern int g_car_drop;
extern unsigned g_car_tests;
int car_box(void);
extern int g_reflect_on, g_reflect_out;
extern float g_reflect_eye[16];
void reflect_setup(const float view[16], const float plane[4]);
const float *race_reflect_plane(void);
void lay_mv(float out[16], const float mv[16], const SpinPart *part);
void part_out_r(SpinPart *part, unsigned tex, float alpha, DrawCache *dc, int bright, int pass);

/* spin_car.c: the race car drawn. */
const SpinModel *body_model(int id);
int physics_body(int body);
/* Draws a part now, or (blended, inside a track scene) queues it for its bucket. */
void receiver_add(SpinPart *part, unsigned tex, const PartRuns *runs);
void wheel_centre_of(const SpinModel *m, int c, float out[3]);
int part_wiper(const SpinPart *part);
/* Wiper w's placement now (car space, column-major): its turn about its axis through its pivot, after its piece's own
   move (the wiper file's Move=, Turn=); of a jointed blade, the piece of that role (wiperfile.h WIPER_ROLE_*). */
void wiper_matrix(int w, int role, float m[16]);

/* spin_wiperarm.c: the model's wipers' list, the jointed blades. */
/* The slots grown to n, the new ones at rest (0 without room); every slot gone (wslots_free: the list too). */
int wslots_room(int n);
void wslots_none(void);
void wslots_free(SpinModel *m);
/* 1 when the model's own files turn the game's wipers: an instance of its two, a speed in the cockpit info. */
int wipers_turned_by_game(void);
/* The file's jointed blades' arms (WiperSlot.arms) measured on the parts and their blades laid on the glass: once the
   views are set (wf_views), again after each change of the tool's; log: told in log.txt. */
void wf_arms(int log);
/* The surfaces slot w's jointed blade wipes, half wide either side (rainfx.h RainWiper): their count, 0 of a blade in
   one block. */
int wslot_wiped(int w, float half, RainWiper *out, int cap);
/* Both sides of the pieces the file moves given to the parts whose material draws one (PORT_WIPER_BOTH_SIDES). */
void wf_both_sides(void);

/* spin_wipers.c: the wipers. */
/* A part's triangle t: its number in its primitive as loaded (wt_tri, the faces' numbers of wiperfile.h). */
#define WT_TRI(part, t) (WT_NUMBER(part, t) & ~WT_BACK)
/* That number as wt_tri holds it: WT_BACK set on a face the port added as another's second side (wf_both_sides), which
   the faces are counted, measured and drawn by the tool without. */
#define WT_NUMBER(part, t) ((part)->wt_tri ? (part)->wt_tri[t] : (uint32_t)(t))
#define WT_BACK 0x80000000u
void rain_own_wipers(void);
void wf_gen_key(const char *gen, char *out, size_t cap);
int wf_slot(int k);
int wf_blade_of(int w);
void wf_begin(void);
void wf_split(const MeshReq *r, int first);
void wf_glass_mark(const char *file, int first);
/* The model's wiper file let go of. */
void wf_drop(void);
void wf_keep_mesh(const MeshReq *r, const uint8_t *data, size_t size);
void wf_name_mesh(const char *file);
void wf_place(int k, const WiperBlade *b);
void wf_end(void);
/* Once the instances are classified: a blade seen from the cockpit only shown as the COCKPIT instance is (its show). */
void wf_views(void);
/* A part's point in the car (its layout's move, lay_mv). */
void wt_lay_point(const SpinPart *part, const float *v, float out[3]);
/* An instance of the cockpit's own model: it or one above it shown in the cockpit's view alone (the COCKPIT instance, a
   blade seen from the cockpit only). */
int wt_inst_inside(int inst);
/* Whether the watched car's display mode draws the wiper file's blade of slot w (dv_compute): 1, 0, or -1 the game's
   rule; cockpit_drawn: the mode draws the COCKPIT instance's meshes. */
int wf_view_on(int w, int mode, int rear, int cockpit_drawn);
extern GenDirs g_ld_dirs;
extern MeshReqs g_ld_reqs;
extern TokenDefs g_ld_defs;
int wt_hidden(const SpinPart *part);
void rain_slot_bind(int slot);
const float *rain_own_angles(float own[2 * RAIN_WIPERS]);
/* ~Rain Wipers: the port's wipers of the car being drawn (rainfx.h rainfx_wipers_mesh), after its opaque parts (its
   glass drawn over them), black, by the basic program, within 80 m, while the track holds water (a dry race shows the
   cars as the game draws them). */
void wt_marks_draw(const float *car_mv, DrawCache *dc);
void rain_wipers_draw(const float *car_mv, const float pos[3], DrawCache *dc);
void wt_tri(float *xyz, int *nv, const float a[3], const float b[3], const float c[3]);
