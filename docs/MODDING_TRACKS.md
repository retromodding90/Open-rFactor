# Making a track for Open-rFactor: a guide for modders

A track of rFactor 1 is a folder of `GameData\Locations` (or a zip of `Mods\Locations`): its MAS archives, which hold
the meshes (GMT) and the pictures (DDS), and one folder per layout, with the layout's GDB, SCN, AIW and CAM files.
Open-rFactor reads every track the game reads, the game's way. This guide is what was learnt making a very large track
from another game's terrain and models: each file, how it can be made, the traps met and what fixed them, and the port
choices that make a scene far larger than rFactor's possible. The port never modifies a mod: everything below is about
the files a modder writes.

The manual (`docs/PORTING.md`) gives the exact rules; its sections are named below in quotes.

## The files of a track, and what the port reads in them

| File | What it holds | Read by |
|---|---|---|
| `<layout>.gdb` | the layout's names, length, laps, pit speeds, start times, sun and sky (`Latitude`, `SkyBlendSunAngles`...), filters | `track_gdb.c` |
| `<layout>.scn` | the scene: search paths, MAS files, views, fog, lights, then the instances (`Instance=` blocks with `MeshFile=` lines), and the port's large-scene lines (below) | `track_scn.c` |
| `<layout>.aiw` | the AI's path (waypoints, widths, racing line), the pit lane, the grid, the garages, the sectors, `FuelUse` | `track_aiw.c`, and `track_stream.c` for the regions |
| `<layout>.cam` | the TV cameras and their switching | `track_cam.c` |
| `*.mas` | the game's archives: GMT meshes, DDS pictures, the port's height grids and region SCN files | `mas.c` |
| `*.gmt` | a mesh: its materials (shader template, maps, blend), its vertices and triangles, its collision and ground flags | `gmt.c` |
| `*.hat` | the ground's cache of an rFactor track (the port builds its own from the `HATTarget` triangles) | `track_gdb.c` `ground_load` |
| `terrain.tdf` | the surfaces' grip, sounds and dust, chosen by the material's name | `tdf.c` |
| sounds, lights | the scene's `Light=` blocks and the track's sound files named by the GDB | `track_scn.c`, `sound_track.c` |

Unknown keys are ignored, by the game as by the port: a scene written with the port's keys still loads in rFactor 1,
which shows only what it understands.

## The scene: instances, poses, LODs, collision

- **One `Instance=` block a placed object**, its `MeshFile=` lines (one a LOD or a part), then its pose. **The pose
  goes after the `MeshFile` lines**: a `MeshFile` line puts the instance back at its GMT's own pivot (the game's rule),
  so a `Pos=` or `Orient=` written before it is lost and every model lands at the origin.
- **LODs**: `LODIn=(a) LODOut=(b)` on a `MeshFile` line draws that mesh between a and b metres from the camera,
  measured from the mesh's own centre. Give each LOD the range where it should be seen; the last one to the object's
  view distance. A range of 0 to 0 means always.
- **Collision and ground**: `CollTarget=True` makes the mesh's triangles a wall or an object the cars hit,
  `HATTarget=True` makes them ground the wheels roll on. Give collision to the solid parts of the nearest LOD only.
  Foliage (leaves and grass cut out by the picture's alpha) should have none: a car hitting a bush's leaves stops dead.
  A tree's trunk is solid.
- **Markings and decals**: painted lines, arrows, stains drawn just above the road. Lift them a few centimetres
  (3 cm for lines, 4 cm for arrows painted on lines) and give them a blended material: a blended mesh is drawn after
  the opaque ones and casts no shadow into the sun's maps, so the road keeps its own shadow and the lines do not darken
  it. No collision.
- **A GMT part holds 65,535 vertices at most**: a converter must cut larger ones.
- **Night lights**: a `Light=` block (an omni light) and an instance whose name ends in `Glow`, shown when the light
  comes on.
- **Spot lights** (port choice `~Spot Lights`, the manual's "Spot lights (port choice)"): a `Light=` block of
  `Type=Spot` with `Dir=(x, y, z)` and `Hotspot=(degrees)` (the whole cone's angle; 360 the whole sphere, as an omni
  light) lights every pixel within its range and its cone, as many spots as reach a pixel. The omni lights light an
  object per vertex, six at most: too few for a street of lamps over a large piece of ground. Named `NIGHTLIGHT...`, a
  spot goes on at night as the omni lamps do. rFactor itself lights nothing with a spot.

## Very large scenes: the port's choices

rFactor 1 bakes every placement into the scene: a model placed a thousand times is a thousand meshes on the disk and
in the memory, and a whole scene loads at once. The port adds keys that make a large terrain, millions of placed
models and an island tens of kilometres wide possible. The manual's section "Large scenes: regions, shared meshes,
scaled instances and height grids (port choices)" gives their exact rules and their measures.

- **`Scale=(s)` or `Scale=(sx,sy,sz)`** beside `Pos` and `Orient` (`~Instance Scale`): one model placed at any size.
- **A GMT file named by many `MeshFile` lines is read once** (`~Shared Mesh Files`): write each model once (one GMT a
  model, a LOD and, if the source tints its placements, a tint step) and place it as many times as needed; the disk
  holds the model once and each placement is a few lines of the SCN.
- **`HeightFile=<name>.hgt`** (`~Height Grids`) in an instance block, read like a `MeshFile` line: a grid of 16-bit
  heights made into triangles at the load, with the same `CollTarget`, `HATTarget`, `LODIn`, `LODOut`. A terrain of one
  height every 3 m takes tens of times less room than the same terrain as GMT meshes. The grid names a GMT whose first
  material it takes; the header gives the uv of its colour map, and up to three more uv sets tile a detail map across
  it (the manual gives the format).
- **`StreamRegion=<region>.scn Box=(x0,z0,x1,z1) Within=(d) Beyond=(d)`** (`~Stream Regions`, `~Stream Margin`): a
  region of the scene, an SCN of its own (in a MAS like any file), loaded at the track's load when its box comes within
  `Within` metres of the layout's AI path and not within `Beyond`. Give each region two versions: a full one near the
  path (`Within=(800)`: the 3 m terrain, every object, collision) and a light one farther (`Beyond=(800)` with a large
  `Within`: a coarser grid, the large objects' far LODs, the vegetation baked into a few meshes, no collision). Details
  seen only from close (grass) can be a third region with a short `Within`. A region's `Within` replaces the margin
  (it is not added to it): with `Within=(a)` on one region and `Beyond=(a)` on another of the same box, exactly one of
  the two loads.
- **Load a region only where its lines can be seen.** Give each region the `Within` of its farthest `LODOut` (plus
  the room the cameras and the cars keep off the path): a square's objects seen to 400 m need not load 2 km away.
  Beyond the farthest LOD of the full regions, one coarse version for a whole area (its terrain as one mesh, its far
  buildings merged by material) keeps the far view to a few hundred lots.
- **Collision in a region of its own, close to the path.** The ground the cars meet is built at the first load from
  every mesh with `CollTarget` or `HATTarget`; give these flags to copies (`Render=False` on the instance line) of the
  terrain and the road in a region with a short `Within` (150 m), and draw the full region's terrain without them. On
  a large island this took the first load's ground from 3.2 to 1.2 million triangles (26 s to 8 s).
- **`DriveRegion=<region>.scn Box=(x0,z0,x1,z1) [Within=(d)] [Beyond=(d)] [Reach=(r)]`** (`~Drive Regions`, PC): a
  region whose collision is built during the session around the cars, not at the load: a car can then drive anywhere
  on a scene far too large to collide in one piece (the collision grid covers 16 km at most). Its SCN holds plain
  instances of `HeightFile` and `MeshFile` lines (`CollTarget`, `HATTarget`; `Render=False`, it is never drawn), each at
  its own `Pos`, `Orient` and `Scale`; no moveable instance, no `VisGroups`, no instance inside another. Give it what
  the cars meet there: the ground and the road a full region draws, and the solid parts of its objects (never the
  foliage or the markings), the same files the full region draws. `Within` and `Beyond` choose the regions kept as for `StreamRegion` (none of
  them: the whole scene); `Reach` (300 m without it) is how near a car makes the region part of its ground. A thread
  builds each region before a car comes within its reach (`~Drive Regions Ahead`, 500 m more); a step that needs one
  not built yet waits for it, so the cars meet the same ground on every machine. With `Beyond` equal to the
  collision regions' `Within`, the far ground starts where the collision regions end. rFactor, and the port with the
  choice off, ignore the line.
- **`ViewRegion=<region>.scn Box=(x0,z0,x1,z1) [Within=(d)] [Beyond=(d)] [Reach=(r)] [Hides=(a.scn,b.scn)]`**
  (`~View Regions`, PC): a region that is read and drawn during the session around the camera, not at the load: the
  drawing's half of `DriveRegion`, so that a car that leaves the path drives through the real scenery, not a bare far
  ground. Its SCN holds the same plain instances (`MeshFile` and `HeightFile` lines with their `LODIn`, `LODOut`, each
  instance at its own `Pos`, `Orient` and `Scale`; a mesh with `Render=False`, `Visible=False` or `ShadowObject`, or
  after its instance's own `Render` line other than `TRUE`, is not drawn; a light's block is passed over; no moveable
  instance, no `VisGroups`, no instance inside another). `Within` and `Beyond` choose the regions kept as for
  `StreamRegion`; `Reach` (800 m without it) is how near the camera draws the region; a thread reads it before
  (`~View Regions Ahead`, 400 m more). `Hides` names up to four regions not drawn while this one is: the coarser
  versions of the same place, whether the load reads them (`StreamRegion` lines, which must come after this line) or
  they are seen regions too. The usual layout: each square's full region (`StreamRegion` with `Within=(800)`) gets a
  `ViewRegion` line with the same file and `Beyond=(800) Reach=(800) Hides=(<its far regions>)`, its near details and
  grass the same with their own distance, its far regions a `ViewRegion` line with their own `Beyond` and `Reach`: a
  square is then drawn in full near the camera wherever the path is. rFactor, and the port with the choice off, ignore
  the line.
- **`~Merge LOD Lots`** (PC): the many small lots of placed models with a LOD range are joined at the load by cell,
  range and material, each mesh still drawn by its own LOD. Without it a scene of tens of thousands of placements pays a
  lot a placement in every view and every shadow cascade.
- **`~Draw Cells`** (PC): the lots are put in cells of the ground at the load, and every view (the main one, each
  shadow cascade, the mirror) tests a cell before its lots, so it walks only the lots of the cells it sees. The log's
  `track lots apart` line counts the lots `~Merge LOD Lots` left apart, by reason: what to change for fewer lots.

Without the cells (the Vita), every view walks every lot of the scene at each frame, drawn or not (about 35 ns a
lot): keep a large scene to tens of thousands of lots, not hundreds of thousands. The draw cost: measure the frame in a
race with the log's `prof` lines and compare with the same area baked the rFactor way. A scene's choices are right
when it draws no slower than the baked one.

## The terrain

- **Colour**: a map per square of terrain (DXT1 with its mip levels). When near tiles and a far map come from different
  sources, bring the near tiles to the far map's light texel by texel, or the tiles show as lighter squares in the
  distance.
- **Detail up close**: a colour map at a few metres a texel is blurred under the wheels. Give the near grid a detail
  material (a base map on uv set 0 times a grey detail map tiled every few metres on uv set 1); fade the detail map's
  smaller mip levels to white so that from afar the ground keeps the far map's light exactly.
- **Neighbours**: when squares are drawn at different LODs side by side, give the coarse meshes skirts (a wall hanging a
  few metres down from their border), and keep a coarse terrain of the whole land 1 m lower under everything: the
  gaps show ground, not sky.
- **The ground under the roads**: a road laid as its own mesh a few centimetres over the terrain flickers with it
  from afar, where the depth buffer's step grows past that gap. Give the terrain's `HeightFile` or `MeshFile` lines
  `DepthPush=(k)` (`~Depth Push`): their depth is taken (1 + k) times farther, so the road always covers the ground
  under it, at any distance, without moving the ground. Keep k small (a few thousandths): anything buried less than
  k times its distance under the pushed ground shows through it. Push only the terrain, never the roads.
- **The sea**: draw the land before the large ocean plane (the regions before the rest of the scene), or the far shore
  flickers against the water's plane.

## Moving scenery: wind, grass, flags, effects, traffic lights (port choices)

The game draws a track's scenery still, apart from its animated maps. The port moves it when the scene asks, with
lines the game ignores (the manual's "Track animations of the port" has every rule and number):

- **Trees and grass in the wind**: `SwayMaterial=<material> Fact=(x, y)`, the foliage's two wind factors; the sway grows
  with the height above the model's pivot, so place each tree or grass patch as an instance whose pivot is its foot (or
  give `Weight=-V` for a billboard whose top has v = 0). Add `Push=(radius, strength)` for grass that lies down around
  the cars (`Push=(2.5, 0.8)`).
- **Flags**: `FlagMaterial=<material> Wave=(amplitude, waves, speed) Weight=U` (u = 0 at the pole; `-U`, `V`, `-V`
  otherwise); a cloth with vertices along its length (30 x 10 cells wave well), `Wave=(0.25, 1.5, 5.0)` for a 3 m flag.
- **Smoke, steam, spray**: `EffectKind=<name> Reaction=dust Tex=... Max=... Scale=... Growth=... ASDEnvelope=...` (a
  TDF reaction line of a smoke's kind: `dust`, `dirt` or `tiresmoke`), then one
  `Effect=<name> Pos=(x, y, z) Rate=10 Vel=(0, 1.5, 0) Spread=1 Intensity=0.8` a place.
- **A ground of three details**: the level-2 shader name `L2TerrainT0T1T2T3`, its four stages the colour map (its alpha
  picks the detail: 0 the first, 0.5 the second, 1 the third) and three detail maps centred on mid-grey; keep levels 0
  and 1 for ShaderLevel 1 and 2 and the PS Vita.
- **Traffic lights and other cycles**: an animated stage of kind 7 (its mode's low bits) plays by the clock, whether
  drawn or not: give the lights of a crossing two images (off, on) and shifted orders of one entry a second.

The log says what was kept: "track motion: ... lines not kept" and "track effects: ... lines not kept".

## The layout: AI path, timing, pits, cameras

- **The AI path** (AIW): waypoints every few metres along the lap, each with its widths to the road's edges and its
  perpendicular; a racing line smoothed within the edges less a margin; the pit lane joined to the lap at its entry and
  exit; the grid's slots; one garage a stall.
- **`FuelUse`**: write it in the AIW. Without it the AI does not know its consumption and every car comes into the pits
  on its first lap.
- **Timing**: the trigger meshes `XFINISH`, `XSECTOR1`, `XSECTOR2`, `XPITIN`, `XPITOUT` (a MAS of their own is fine).
- **Cameras**: TV cameras along the lap on the side away from the pits.
- **Regions follow the path**: the AIW's path also decides which regions load; the grid, pits and garages count as
  path points.

## The sky and the horizon

A layout may borrow another track's sky. Look at what that sky carries: a sky box can hold a ring of far hills drawn a
kilometre away, which is not your track's horizon and shows as a grey band under a cloudy sky. Put pictures of the
same names (fully transparent) in your own MAS, listed before the borrowed one: the scene's MAS files are searched in
their order.

A dome far smaller than the scenery under it (a sea or plains drawn out to a far plane of tens of kilometres) gets the
scene's fog at its own distance: its foot shows as a darker band between the fogged far scenery and the sky. Put
`SkyFogDistance=(d)` on a line of the scene, outside any block, with d the main view's far plane (`~Sky Fog
Distance`): the port's skies take their veil at that distance, and the horizon's haze is one.

## Packaging: one zip

Deliver the track as one zip of `Mods\Locations`, its files under `GameData/Locations/<Track>/...` (the MAS files and
one folder a layout). Store the MAS files in the zip without compressing them again: the port reads a stored member
in place, while a compressed one is unpacked into its cache the first time (and the launcher converts such zips at its
start); a MAS already compresses its own members. The launcher's **Pack a mod from a folder** writes such zips
(`docs/MODS.md`, "The best archive: a zip with its MAS files stored"). Read the zip back before giving it: the same
files, none more, each one's size and CRC-32 those of its file.

For the fastest load of a very large track, store the GMT members of its MAS files uncompressed too (the maps, grids
and SCN files can stay compressed): the port reads them in place instead of inflating them. On an island of 2,860
squares this loaded in 4.5 s instead of 5.5 s (18 s instead of 22 s the first time), for a zip of 7.6 GB instead of
4.0 GB.

## Traps met, and their fixes

| Trap | Seen as | Fix |
|---|---|---|
| Pose before `MeshFile=` | every model at the scene's origin | the pose after the `MeshFile` lines |
| No `FuelUse` in the AIW | the whole field pits on lap 1 | write `FuelUse` |
| Foliage with collision | cars stopped dead by bushes | no `CollTarget` on alpha-cut vegetation |
| Opaque markings | lines casting shadows, the road darker | blended material, lifted 3-4 cm |
| A placement's LOD from its own centre | thousands of lots, a slow frame | `~Merge LOD Lots`, shared files |
| A GMT part over 65,535 vertices | the part not drawn | cut it |
| Near tiles brighter than the far map | squares visible from afar | match the tiles to the far map's light |
| Blurred ground up close | no detail at the wheels | a detail material on a second uv set |
| A borrowed sky's far ring | a grey band over the horizon | transparent pictures of its names in your MAS |
| Squares on staggered rows | a square's far map or heights cut at an area's edge | take them from the next area |
| Compressed MAS in the zip | slow first load, cache filled | MAS files stored |
| Collision on every square | a first load of minutes building the ground | collision copies near the path |
| A far layer of thousands of small lots | tens of ms a frame in the shadow cascades | one merged version an area |
| A far seabed a few metres under an opaque sea | streaks over the sea seen from kilometres away | sink the far seabed |
| Trees up a slope swaying more | many trees in one mesh placed in the world (heights from its lowest vertex) | instances with their pivot at the foot, or `Weight=-V` |
| A flag that does not wave | a quad of two triangles | a cloth with vertices along its length |

## Later: a Track Tool

Car Tool is to have a Track Tool that makes a track from models and a height grid, without writing these files by hand
(`docs/ROADMAP.md`, "Car Tool: a Track Tool").
