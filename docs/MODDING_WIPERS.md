# A car's wipers in Open-rFactor: a guide for modders

rFactor 1 turns a car's wipers only when the car's files ask for it: the GEN's instances named `WIPERLEFT` and
`WIPERFIGHT` (the executable's own spelling of the second one) under the car's root `SLOT<ID>`, and the cockpit info's
`WiperAngles` and `WiperRates`. Each blade turns about its instance's own vertical axis, through its instance's origin,
from its first angle to its second at an even speed and back, whatever the weather. A third name, `WIPERREAR`, is read
but never turned. No car of rFactor 1 and none of the mods tried names them: most mods draw a wiper that never moves
(Shift Street's Golf names its blade `WIPERRFEXT`). In the rain Open-rFactor then draws its own wiper on each closed
car's windscreen (`~Rain Wipers`).

Open-rFactor can give a car its real wipers without changing a mod: a **wiper file** per car model, which the port reads
when a race loads the model (port choice `~Wiper Files`, on by default on the PC). It holds as many blades as the car
has (64 at most): two front blades and a rear one, a single central blade, two on a rear window, a wiper on two arms
whose blade keeps its direction... The **wiper tool**, the wipers' module of
**Car Tool** (Open-rFactor's tool for the cars, `docs/CAR_TOOL.md`), writes it for you: the car alone in a studio, its
blades chosen with the mouse, placed, swept by hand and seen turning, the glass the rain falls on chosen a part at a
time, step by step. For a car
of a mod archive the launcher can also put the same wipers in the car's own files, the game's way, so that rFactor 1
itself turns two of them.

**The port never modifies a mod.** The manual's section "The wiper tool (the port's own)" (`docs/PORTING.md`) gives the
whole rule.

## Where the port looks, in order

1. **The car's own files.** A model whose GEN has `WIPERLEFT` or `WIPERFIGHT` and whose cockpit info gives a
   `WiperRates` above 0 keeps the game's rule: only a wiper file's blades of the port's own (below) are added to it,
   and its `[Glass]`.
2. **The player's file**, written by the wiper tool in the port's own folder: `Wipers\<the GEN's path under
   GameData\Vehicles, its separators as underscores>.ini` beside `rfpc.exe` (in a copy made by Open-rFactor's installer,
   `<copy>\rfpc\Wipers`). Its `GEN=` must name that model.
3. **Your file, beside the GEN**: `<GEN name>.wipers.ini` (for `Golf92.gen`, `Golf92.wipers.ini`), in the GEN's folder,
   loose or inside your mod's archive.
4. **None**: the port's own wiper, from the windscreen's shape (`~Rain Wipers`).

A model is one GEN: every VEH whose `Graphics=` names it shares its file.

## The wiper tool, step by step

**Open it.** The launcher's Tools page, **Car Tool**, **Open Car Tool**; in Car Tool, **Edit a car**: the copy's
cars, grouped by series as on "Steering per car" (a search box above them), each with its mark: **Your wiper file** (the
tool saved one), **Exported** (in its mod's files), **Modder's file** (a modder's wiper file beside its GEN), **The
game's wipers** (its own files turn them). Choose the car: its page lists its modifications, and **Wipers** opens the
wiper tool on it. From a command line: `cartool +cartool`, or `cartool +wipertool "<rFm>" "<VEH>"` for that car's
wipers directly (Car Tool is `cartool.exe`, a closed program of Open-rFactor's releases beside `rfpc.exe`:
`docs/CAR_TOOL.md`).

The car opens in about two seconds, **alone in a studio**: a floor with a grid and the car's shadow, a soft light, no
track, no session, no weather. The screen:

- **at the top**, Car Tool's bar (the way there, **Car Tool > the car > Wipers**, each part a way back; **Back** and
  **Quit**), then the tools (**Select**, **Move**, **Turn**, **Pivot**: keys 1 to 4), the views (**Free**, **Front**,
  **Side**, **Top**, **Rear**, **Cockpit**: the car as the driver's view draws it, the cockpit's own model), **Undo**,
  **Redo**, **Help**, and the car's GEN (`*` when not saved);
- **on the left**, the wizard (its eight steps, ticked as they are done, the step's own text and buttons, **Previous**
  and **Next**), then the model's parts: each instance and its meshes (a click selects one, its box hides it; a blade's
  pieces carry their blade's number);
- **in the middle**, the car: the piece under the pointer lights up, the one selected is outlined, with its handle; the
  tool's messages show at its foot;
- **on the right**, the wipers (one button each, a green line under one that has a cockpit version, **+** adds one),
  the tabs **Outside** and **Cockpit** of the wiper chosen (each its version, each its camera: below), the blade shown
  (**the game's WIPERLEFT at a mod's export**, **turns in Open-rFactor only**, or **(cockpit)**), its piece, its glass,
  **Advanced** (the views that draw it, **Seen**: **Both**, **Outside**, **Cockpit**) and its values;
- **at the bottom**, **Play** / **Pause**, the speed (**x1** / **x0.25**), **From the start**, the clock, **Rain**,
  **Save**, **Try in a race**; under them, a line that always says what each mouse button does at that
  moment.

**The mouse and the keys.** Right button: turn around the car (in the cockpit view: look around from the driver's
eye); middle button or Shift+right button: move the view; wheel: nearer or farther, toward the pointer. In the cockpit
view the wheel, the middle button and Shift+right take the camera from the driver's eye, the cockpit's model still
drawn: turn around a wiper of the cockpit, come as near as its hinge, look up at it from the dashboard. **F** frames the selection, **Esc**
deselects (or puts back a piece being dragged), **Space** plays or pauses, the arrows and Page Up / Page Down move or
turn by 1 cm or 1 degree (Shift finer, Ctrl larger), **Ctrl+Z** / **Ctrl+Y** undo and redo (59 steps), **Ctrl+S** saves,
**F1** shows the help. The wheel over a value turns it; a click on it types it (Enter takes it): the digits of the keys'
top row whatever the keyboard's layout and Shift (an AZERTY keyboard too), the keypad's whatever Num Lock, and no other
key of the tool acts while a value is typed. Leaving the wipers
(**Back**, the way at the top) or quitting with changes not saved asks first: save, leave without saving, or cancel.

**1. Choose the blade.** Click the wiper's piece on the car, or pick it in the parts list. A piece named `WIPER...`, or
an instance of its own, is taken whole; a blade merged into another mesh (the body, the windscreen's frame) is detached
from it at once. The body clicked by mistake is refused: the tool says so.

**2. Detach.** What the blade is: an instance of the model (nothing to detach), or faces detached from their mesh.
Ctrl+click a face adds it or takes it off; Shift+click adds or takes off a joined piece. The faces may come **from
several meshes** (an arm in one file, its rubber in another): click a face or a piece of any mesh, they all turn as one
blade, and the panel counts them ("Piece: 296 faces of 4 meshes"). An instance takes pieces of other meshes too: it is
then made of its faces. 16 meshes and 4096 faces at most for one blade; a window (the click missed the wiper: come
nearer with the wheel), a piece of the body and a piece another blade has are refused, and so is a piece of the
cockpit's model in an outside blade, or the other way round (the cockpit's wiper is a blade of its own, below). These
clicks work at this step only; come back to it whenever **Play** shows a piece staying behind (a clip, a rubber): pause
with the blade away from it, Shift+click it. The wiped surface is measured again with each piece, unless you typed its
**Reach**. The selected piece can be placed here:
**Move** drags its arrows, **Turn** its rings, the keys move it by a centimetre, the fields **Move (cm)** and **Turn
(deg)** take a value, **As the model** puts it back where the model holds it.

**3. Pivot.** The red point on the wiper's hinge: Ctrl+click the body where the wiper's arm comes out (or drag the
**Pivot** tool's arrows). The axis then stands across the blade's glass: the glass's normal at its point nearest the
pivot, averaged over a few centimetres and pointing out of the car, never the body's own slope under the pivot (a
scuttle is often nearly flat). A Ctrl+click on the glass itself takes that glass's normal there. With no glass of the
blade within 50 cm of the pivot, the tool says so and the axis stays. The Ctrl+click works on the red point too (the
handle steps aside while Ctrl is held), and it measures the wiped surface's **Reach** again from the new pivot.
**Axis across the glass** puts the axis back on that rule; **Axis: the car's up** gives the model's vertical. In the
**Pivot** tool the axis shows as a magenta line through the red point (20 cm each side), and two rings on the red point
tilt it: the magenta one forward or back, the violet one to the side (Shift finer; each drag is one step of Ctrl+Z /
Ctrl+Y); the arc and the wiped surface follow while you drag. Under the **Axis** fields, **N deg from the glass** says
how far the axis leans from the glass's normal: green under 5 degrees, orange above (a blade turned about a leaning
axis lifts off the glass at one end and sinks into it at the other). The fields **Pivot (m)** and **Axis** take values.
**Glass**: the glass the blade wipes, **Windscreen**, **Rear window** or **Other** (a glass mesh clicked).

**4. Sweep.** Grab the blade (left button held) and turn it to where it rests, let go; grab it again and turn it to the
other end of its sweep, whichever way round. The arc shows on the glass, its two ends named on it, **Start** in green and
**End** in orange; **Angles (deg)** holds them, the start first, and takes typed values either way (0 then -85 turns the
blade the other way from 0 then 85). **Start again** begins the two gestures again. **Swap start and end**, here and
beside **Sweep** on the right at every step, makes the blade start from the other end of the same sweep: for a blade
modelled at the end of its pass, or one that goes up while the other comes down. Every blade goes back to its start, so
that **Play** shows them together at once; Ctrl+Z undoes it. A wiper's cockpit version is swapped with its outside blade
while both have the same pivot, axis and angles; afterwards **Same as outside** lines them up.
The blue surface on the glass is what the rain wipes: the surface the blade's own line sweeps between the two radii of
**Reach**, so its first and last edges lie along the blade at its two ends (a blade seldom lies along a radius from the
pivot: its arm bends). The rain reads the same surface, by the same rule, and follows each change of the pivot, the
axis, the angles, the reach or the piece at once.

**5. Speed.** **Speed (deg/s)**, and **Delay (s)**: how long the blade waits behind the others when the wipers start.

**6. Glass.** The glass the rain falls on (the windscreen's water: its drops, its runs, what the blades wipe), shown and
chosen **a part at a time**. The port finds it by itself: a transparent part of the model's nearest level of detail, not
a wheel's, a wiper's or a lamp's, whose middle lies above half the body's height. That finding is sometimes wrong: it
may take a glass that is no window (the 360 Modena's gauges' glass, under the dashboard, then wet from the driver's
seat) or leave a real one (a lens low on the body: the Golf's front indicators). The step lists every transparent part
the rain could take, by its mesh and its primitive's number: **blue** gets the rain, **orange** stays dry, **by hand**
where your file decides, **Cockpit** for a part of the cockpit's own model; the car shows the same colours, the part
under the pointer white. A click on a part, on the car or in the list, changes it; **Rain** lets the rain fall at once
on the glass as it now stands (the model is loaded again after each click, in about a second), **As found** gives every
part back to the port's finding. A part is the finding's own unit: one primitive of a mesh, its faces of one material (a
window, a lens, a gauge's glass are each one), at the nearest level of detail. The port takes or leaves parts whole, and
the glass's unwrap that carries the water works on them, so a finer choice could not be kept, and a whole mesh or
instance would not tell a window from the frame or the lamp around it.

**7. Try.** **Play** turns the blades, **x0.25** slows them, **Rain** puts the port's rain on the glass (wiped behind
each blade, within the blue surface), the **Cockpit** view shows them from the driver's seat.

**8. Save and export.** **Save** writes the car's wiper file. For a car of a mod archive it also makes the mod's files
for the launcher's **Export** (below). **Try in a race** starts a race weekend in the rain with the car and the blades
being set; leaving the session (Escape) comes back to the editor.

**A wiper of the cockpit's own model.** Many cars draw a wiper of their own in the cockpit (a mesh of the COCKPIT
instance: Shift Street's Golf), still from the driver's seat, and the outside's blade turning beside it. Each wiper has
two tabs on the right: **Outside** (its blade, the camera outside) and **Cockpit** (its cockpit version, the camera at
the driver's eye). On the tab **Cockpit** of a blade without a cockpit version, the tool says how the cockpit shows it
(the same piece as outside, or not at all) and looks for the cockpit's own copy of the wiper by itself: a piece of the
cockpit's model named for a wiper, nearest the outside blade, else the piece of the cockpit's model lying where the
outside blade lies. Found, it names it: **Set the cockpit's wiper** makes the cockpit version of it, with the outside
blade's glass, pivot, axis, angles, reach and speed, so that both sweep together (a mesh named for a wiper, about the
outside blade's size, is taken whole: arm, blade and cap together); **Another piece: click it** takes another one. In
any other mesh it takes the one joined piece it found: add the wiper's other pieces at step 2, on the tab **Cockpit**,
by Shift+click (from the driver's seat these clicks pass the windscreen). Not found, a click on the cockpit's wiper in
the view makes it (a click goes through an outside blade drawn over the cockpit's copy). The cockpit version is drawn
from the cockpit only and turns in Open-rFactor only; its outside blade is no longer drawn from the cockpit. Adjust it
from there (Pivot, Sweep); **Same as outside** gives it its outside blade's motion again, **Remove this version** takes
it away (the cockpit then shows the outside blade again), and **Remove this blade** on the tab **Outside** removes the
wiper with its cockpit version. The toolbar's **Cockpit** view and the tabs are the same: each view shows its version. A
wiper hidden under the dashboard from the driver's seat: turn the wheel (the camera leaves the driver's eye), **F** to
frame it, then turn round it. **Advanced** shows the row **Seen**, which changes a blade's views by hand.

**A wiper on two arms.** Some cars (the Porsche 904 and 906, the Ferrari 330 P) hold their blade on two arms side by
side, each on its own pivot: the arms turn and the blade moves sideways without turning. Others (the Fiat-Abarth, a
Simca Rallye 2) have one arm a blade and a bar from one blade to the other: the same motion. Turned in one block such a
wiper lies down on the glass. To give it its own motion:

1. Click the wiper (step 1), as any other.
2. Tick **Double arm: the blade does not turn**, under **Piece** on the right.

The tool gathers the wiper's pieces around the one clicked (its arms, its blade, its clips and caps, those merged in
the body too, and the copies the farther levels of detail have), tells the two arms from the blade by their shape,
finds the second pivot and where each arm holds the blade, and shows them in three colours: **First arm** green,
**Second arm** violet, **Blade** orange. **Play** shows the motion. Set the sweep as usual (step 4): the angles are the
first arm's.

Not right? Choose **First arm**, **Second arm** or **Blade**, then click the piece on the car: it is made of the one
chosen (Ctrl+click: one face alone; two arms modelled as one piece are cut between them). A piece the tool left out
joins the wiper that way. With an arm chosen, the red point is that arm's pivot (drag it, or Ctrl+click its hinge), and
**Holds at (m)** where it holds the blade. A click on the chosen button again, or Esc, leaves it. The box unticked, the
wiper turns in one block again; everything is undone by Ctrl+Z.

The line under the colours tells how the second arm's length goes with a blade that keeps its direction. Two arms of
one length on pivots as far apart as their holds are never change (a true parallelogram). On most models they are not
quite so: **Arms of fixed length: it turns by N deg** is a second box, off: ticked, the second arm keeps its exact
length and the blade turns by the little that asks, as the real one's linkage. When fixed arms would jam before the
sweep's end, the tool says so and keeps the blade's direction: the second arm then stretches by the millimetres said.
The cockpit's version of such a wiper (**Cockpit**, then **Set the cockpit's wiper**) is found with its two arms as
well, or with the only one the cockpit's model has (the 330 P): its blade keeps its direction as the one outside.

The blade stays on the windscreen: it is raised, tipped and rolled with the glass under it, as far from it as the model
lays it, never through it. What the rain wipes is what the rubber really sweeps.

**Several blades.** **+** beside the blades (or **Add a blade** at step 8) adds a blade and starts the wizard
again for it; **Remove this blade** takes the active one away. At a mod's export, two blades become the game's
`WIPERLEFT` and `WIPERFIGHT` (the panel says "the game's WIPERLEFT at a mod's export": the first two by default); the
others turn in Open-rFactor only ("turns in Open-rFactor only"), through the file shipped beside the car. **Make it the
port's** / **Make it the game's** changes that. **Port's drawn blade** draws the port's own blade instead of a piece of
the car (its pivot, angles, reach and width set in the fields; the start: the wiper the port deduces from the
windscreen).

A good start for a windscreen wiper: the Front view, click the blade, Next, Ctrl+click its hinge, Next, turn it to its
rest then across the glass, Play, Save.

## The file

An INI file; `;` or `//` start a comment. The wiper tool writes every key with a comment.

```ini
[Wipers]
GEN=Shift_Street\VW_Golf_Mk2\Golf92.gen ; the model it is for (the player's file only)
Mode=Mesh            ; Mesh: the car's own blades; Shader: the port's drawn blades
Count=3              ; blades, 1 to 64
[Blade1]
Mode=Mesh            ; this blade: Mesh a piece of the car, Shader the port's drawn blade
Game=1               ; 1: one of the game's two at a mod's export; 0: Open-rFactor's only
Instance=WIPERRFEXT  ; the model's instance turned as this blade
Pivot=(-0.3310, 0.7660, -0.8630) ; the turn's centre, car space (m: x left, y up, z back)
Axis=(-0.1050, 0.8380, -0.5350)  ; the turn's axis
Angles=(-4.7, 79.6)  ; degrees: from the first (the start) to the second and back
Rate=120.0           ; degrees a second
View=Outside         ; drawn from outside only (Cockpit: from the cockpit only; none: from both)
Reach=(0.120, 0.470) ; the wiped surface along the arm, from and to the pivot (m)
Width=0.012          ; the wiped band either side of the blade's line (m)
[Blade2]
Mode=Mesh
Game=0
Glass=rear           ; the glass it wipes (rear: the rear window; else a glass mesh)
Mesh=golf92_wiper_rr_lod1.gmt ; the mesh its faces are detached from
Faces=0:12-47        ; primitive:triangle of that mesh, ranges with '-', ',' between
Mesh2=golf92_wiper_rr_rubber.gmt ; another mesh its faces are detached from
Faces2=0:0-31        ; primitive:triangle of that mesh
[Blade3]
Mesh=porsche_906_chassis_a.gmt
Faces=4:21-36,4:51-76,4:123-138 ; the whole wiper: its arms and its blade
FirstArm=4:51-56,4:58-69        ; of them, the first arm's
SecondArm=4:25-36,4:71-76       ; of them, the second arm's
Pivot=(0.0627, 0.2904, -0.9095) ; the first arm's pivot
DoubleArm=1          ; the arms turn about their pivots, the rest goes with their ends
Pivot2=(0.0344, 0.2904, -0.9095) ; the second arm's pivot
End=(-0.1049, 0.4455, -0.6020)  ; where the first arm holds the blade, in the model's pose
End2=(-0.1378, 0.4413, -0.6125) ; where the second arm does
...
[Glass]
Off=golf92_gauges.gmt:4         ; this part left dry
On=golf92_bumper_f_a_lod1.gmt:4 ; this part given the rain
```

- **Count** blades, `[Blade1]` to `[Blade<Count>]`, 64 at most (Open-rFactor 0.8.1 and before: 8, the others not
  read). A file of the first wiper tool (`Count=2`, no `Game=` key) is still read: its two blades are the game's two.
  Blades whose meshes a car does not have cost it nothing: one file serves a model whose cars differ (a Jaguar E-Type's
  right-hand and left-hand drive cars: 12 blades).
- **Mode=Mesh** (a blade's own `Mode=`, else the file's): the blade is either an **instance** of the model
  (`Instance=`) or **faces detached from its meshes** (`Mesh=` and `Faces=`, then `Mesh2=` and `Faces2=` to `Mesh16=`
  and `Faces16=` for the other meshes: a blade merged into other objects; they become one blade of their own under the
  root, the rest of each mesh stays). Open-rFactor 0.8.1 and before read the first mesh only: they turn its faces and
  leave the others where the model has them. A face is its primitive's rank in the GMT
  (the primitives the port keeps, in the file's order) and its triangle's rank in that primitive (a strip's triangles
  without area are not counted): the tool writes them, you seldom will. `Move=` and `Turn=` place the piece (metres in
  car space, degrees about its `Centre=`). `Pivot` and `Axis` are the turn's; a pivot or an axis of `(0, 0, 0)` keeps
  the model's own (the instance's origin, its parent's vertical axis).
- **DoubleArm=1** (a blade made of faces): the wiper stands on two arms. `FirstArm=` and `SecondArm=` are the faces of
  each arm, among those of `Faces=`, written the same way; `FirstArm2=`, `SecondArm2=`... for the faces of `Mesh2=`,
  and so on. Every other face of the blade is carried: the blade, its mount, its clips, the bar between two blades and
  those two blades. `Pivot=` and `Angles=` are the first arm's; `Pivot2=` is the second arm's turn centre; `End=` and
  `End2=` the points where each arm holds the carried part, in the model's pose. All are metres in car space. The axis is
  one for both. The first arm turns by the angle; the carried part follows its end and keeps its direction; the second
  arm turns about its own pivot, its end on its hold. A model with one arm only (a cockpit's, seen from its seat) has
  `FirstArm=` alone, without `SecondArm=`, `Pivot2=` and `End2=`: its blade keeps its direction all the same.
  **Linkage** (none by default) says how the carried part is held: `1`, the second arm keeps its length and the carried
  part turns by what that asks (when the two arms can go through the whole sweep so); `0`, it keeps its direction and the
  second arm's length gives. Without the key the port takes the linkage when it closes over the whole sweep and turns
  the carried part by less than 5 degrees (a bar between two blades: 0.2 degrees), else the direction is kept.
  Open-rFactor 0.8.1 and before do not know these keys: they turn the whole wiper in one block about `Pivot=`, as they
  turn any blade, with no error. A file without them is read, and drawn, as before.
- **Mode=Shader**: the port draws its own blade (`~Rain Wipers`) where the file says: `Pivot`, `Axis`, `Rest` (the
  blade's way from the pivot at its first angle) and `Reach` (its arm, from and to the pivot). `Rate=0` keeps the port's
  rule (the wipers' period follows the rain); a speed of yours turns them as the game would.
- **Game=1** marks the blades that become `WIPERLEFT` and `WIPERFIGHT` at a mod's export (two at most: a third is the
  port's); in the port every blade turns as the file says.
- **View** is the views that draw the blade: `Outside` (the outside's cameras and the TV cockpit), `Cockpit` (the
  driver's view only: a wiper of the cockpit's own model; never one of the game's two), none for both.
  **OutsideBlade** (a blade of the cockpit's): the number of the outside blade it is the cockpit version of, the tool's
  link (its tabs); the drawing does not need it, and a file without it is linked again by the tool (the nearest outside
  blade of the same glass). **Delay** (seconds) holds a blade behind the others.
- **Glass** is the glass the blade wipes: `rear` for the rear window, else a glass mesh's name; none, the windscreen.
  `Reach` and `Width` lay the wiped surface on it: what the blade's line sweeps between the reach's two radii, `Width`
  either side of it, where the water is wiped off. For a piece of the car the line is the blade's own: a straight line
  through the piece's vertices within the reach that lie nearest the glass (the rubber, not the arm above it), the
  piece placed as it is drawn (`Move=`, `Turn=`); it may pass beside the pivot, and the wiped surface then starts and
  ends along it, not along a radius. The port's drawn blade (`Mode=Shader`) lies along its radius (`Rest`).
- `Angles` are the sweep's start, then its end; the end may be below the start (`Angles=(79.6, -4.7)` starts from the
  other end of the same sweep; Open-rFactor 0.8.1 and older read the smaller first). Their sign follows the axis: if a
  blade sweeps off the glass, give the second angle the other sign.
- **[Glass]** chooses the glass the rain falls on, a part at a time (step 6): `On=<mesh>:<primitive>` gives that part
  the rain, `Off=<mesh>:<primitive>` leaves it dry, one key per part (64 at most). The mesh is its GMT file's name (the
  folder left out, the case ignored), the primitive its rank in that file, counted as `Faces=` counts it. A part not
  named is as the port finds it; a file without the section changes nothing. Only a transparent part of the nearest
  level of detail can be given the rain (not a wheel's, nor a blade's). The section is read for a car whose own files
  turn the game's wipers too.

## Into the mod's own files (Car Tool's Export)

For a car read from a mod archive, saving in the wiper tool also writes, beside the player's file
(`Wipers\<its name>\`), the files of the mod that the blades change, at their paths from the game's folder, and their
list (`export.txt`):

- the **GEN**: the game's two blades (`Game=1`) as instances renamed `WIPERLEFT` and `WIPERFIGHT`, their meshes replaced
  by copies re-pivoted on the pivot (`<mesh>_orw1.gmt`, `<mesh>_orw2.gmt`), inside an instance `ORW_AXIS1` /
  `ORW_AXIS2` turned to the axis when it is not the car's vertical; detached faces: the mesh replaced everywhere by a
  copy without them (`<mesh>_orwrest.gmt`), each blade added under the root with its faces' mesh (`<mesh>_orw<n>.gmt`,
  its LOD range the mesh's), one such mesh for each mesh it has faces of; a moved piece: its meshes placed (`<mesh>_orw<n>.gmt`);
- the **cockpit info**: `WiperAngles` and `WiperRates` (radians and radians a second, the game's units) for the game's
  two, the lines that held them replaced, else added at the end. The game sweeps from the smaller angle to the larger
  and starts every wiper from its angle 0: a blade whose end is below its start is given the opposite axis, and a sweep
  that begins below 0 a whole turn more (355.3 to 439.6 degrees for -4.7 to 79.6), so that each blade starts from its
  own start there too;
- the **modder's wiper file** `<GEN name>.wipers.ini` beside the GEN, for the blades of the port's only and the glass
  chosen at step 6 (`[Glass]`; alone, when no blade of the port's goes with it): each blade names its instance (its own
  name, or the `ORWBLADE<n>` the export adds for detached faces), which the port turns as it reads the file; a part of
  a mesh that blades were detached from is named on its copy without them (`<mesh>_orwrest.gmt`, which keeps its
  primitives);
- the **new meshes** (an encrypted GMT is written plain). The game looks for a mesh only in the folders the GEN's
  `SearchPath` lines name, then in its `MASFile`s, and a GEN's own folder is often not one of them. So the new meshes go
  into the GEN's folder when every car that draws the GEN (each of its VEHs, which a `<TEAMDIR>` sends to its own
  folder) finds them there; otherwise into a folder of their own beside the GEN, `<GEN name>_orw`, which one line added
  before the GEN's first `SearchPath` names from the game's folder
  (`SearchPath=GameData\Vehicles\Shift_Street\AMM\Barracuda\barra_orw`). That folder holds nothing else, so every other
  file of the car is found where it was.

The tool then looks for each new mesh as the game does, for each VEH. If the game would not find one, the car is not
exported and the tool says so; your wiper file still turns the blades in Open-rFactor.

**A wiper on two arms** is one of the game's two like any other: rFactor 1 only knows how to turn an instance about its
axis, so the whole wiper, arms and blade, turns there in one block about the first arm's pivot, the blade lying down
with it. Open-rFactor reads the two arms in the modder's file that goes with the export, and moves them as the tool
shows. If you would rather see a still wiper than that one in rFactor 1, make it the port's only (**Make it the
port's**) before you export.

A blade of the cockpit's (`View=Cockpit`) changes none of the mod's files: rFactor 1 draws no wiper from the cockpit and
keeps the cockpit's own piece as it is; the modder's file names it as your file does, and Open-rFactor turns it.

The wiper tool's last step, **Save and export**, has **Export into the mod** and **Undo the export** under **Save**
(the launcher's "Wipers per car" held them until 5 December 2026: `docs/CAR_TOOL.md`, "Export and Undo: the wipers into
a zip of Mods"). **Export into the mod** opens a window: the cars whose files are ready, to tick (the car loaded is),
and the zip's name, `~Open-rFactor wipers` at first (`.zip` added). Open-rFactor puts the cars ticked into that zip of
`Mods`, the GEN and the cockpit info each made over the mod's own file (read only over that very file, by its size and
CRC, whatever the zips' names and order: an updated mod has its own files read again), the new meshes beside them. The
mod's archive is never written, and no VEH is added: the car does not appear twice. The name is a file name of Windows
without a folder, never the name of a mod's archive (or the launcher's rain tyres', or a folder of `Mods`): another
person's mod is never written. An existing zip of Open-rFactor's of that name keeps its other cars.

Open-rFactor knows its zips by their files, not by their names: each file made over a mod's carries the note
`Open-rFactor wipers` (the car, the mod's archive, the new files, the date), and every other file of the zip is one of
the new files those notes list. A zip renamed by hand stays one: the car's state says which zip it is in, and **Undo the
export** takes the car's files out of it (a zip is removed with its last car). A car is in one zip at a time: exporting
it into another takes it out of the first, so that two zips never lay a file over the same file of the mod. Only in a
copy made by Open-rFactor (`OpenRFactor.install`). Once exported, the car turns the game's own wipers, its player's
wiper file is no longer read, and the shipped modder's file turns the others. To change an exported car's wipers,
**Undo** its export first (its **Export** waits for it): the tool reads the car as the game finds its files, the
exported ones included. After the Undo it opens the car again on the mod's own files, with your saved wiper file (what
you changed on the exported car without saving it is lost).

**A car exported by Open-rFactor 0.8.1 or before may have lost its body in a race** (only the driver, the wheels and a
few parts are left): its new meshes were always put into the GEN's folder, where the game does not look when no
`SearchPath` names it. Open the car in the wiper tool, which says it under the buttons: **Undo the export**, **Save**,
then **Export into the mod** again. If you export it with other cars before it is saved again, the tool refuses and
names it. A car that is whole in a race needs nothing.

The export needs a game blade's instance and its meshes written in the GEN itself. An instance made by an upgrade's
tokens (Shift Street's Golf: `Instance=WIPERLFINT<UPNUMBER>`, its mesh `MeshFile=<WIPERLFINT>`, set by each level of
its upgrade files) cannot become one of the game's two, nor can faces be detached from such a mesh in the mod's files:
the tool says so, and its wiper file still turns the blade in Open-rFactor. A blade of the port's only on such an
instance is exported, unmoved, by its name (the Golf's rear wiper `WIPERCREXT`).

**For rFactor 1 itself**: unpack the zip (`~Open-rFactor wipers.zip`, or the name you gave it) over the game's folder
where the mod is installed loose (its paths are the game's, from the folder that holds `GameData`): the GEN and the
cockpit info replace the mod's, the new meshes join them (beside the GEN or in the folder `<GEN name>_orw`), and the
game turns its two wipers (the blades of the port's only stay still there). Keep the mod's own two files to put them
back.

## What the game does not do

- **From the cockpit**, rFactor 1 does not draw `WIPERLEFT`, `WIPERFIGHT` or `WIPERREAR`: they are instances of the
  root's, drawn in the outside's mode only. A car whose own files turn the game's wipers keeps that rule in the port.
  The blades of a wiper file are an addition of the port's (`~Wiper Files`): they are drawn from the cockpit too (the
  cockpit view and the TV cockpit), the turned piece alone, not the rest of the mesh it was cut from, so that the
  glass the driver sees wiped has its blade in front of it; a blade seen from outside only (`View=Outside`) is not,
  and one of the cockpit's (`View=Cockpit`) is drawn from the driver's view alone. They shake with the cockpit (its vibration moves the eye
  only). The port's drawn blades (`Mode=Shader`) are drawn in every view.
- **A rear window in the mirror.** The cockpit's mirror shows the car's own body only with `Self In Cockpit Rearview` &
  2 (the profile's setting, 0 by default): a rear wiper is seen from outside (the chase cameras), not in the mirror. The
  port's rain on the mirror is a picture's own drops (`~Rain Mirror Drops`), which no blade wipes.
- **Detached faces** come from the meshes you clicked, those seen from near: their other LOD meshes (`_lod2`,
  `_lod3`...) keep their copy of the blade, which does not turn at their distances. An instance made of its faces (step
  2) keeps all of its own.
- **A still copy of a blade** in another instance (Shift Street's Golf draws one in its cockpit instance,
  `Golf92_wiper_rf_lod0.gmt`) stays at rest beside the turning blade: make it a blade of the cockpit's ("A wiper of the
  cockpit's own model", above) to turn it, the outside's blade then hidden from the cockpit.
- **A blade modelled for one side.** Many cockpits' wipers have faces for the driver's eye alone, and part of them
  vanished once the wiper had turned. The port draws both sides of what a wiper file moves, each with its own light, and
  nothing else of the car so (a port choice, `PORT_WIPER_BOTH_SIDES`); a solid arm or blade costs nothing more.
- **An open car** whose driver looks over his windscreen (a single-seater, a low prototype) has no wiper of the port's:
  a "Port's drawn blade" is not drawn there; give it the car's own blade mesh instead ("Car's piece"), which turns on
  any car. A roadster whose driver looks through his windscreen has one.
