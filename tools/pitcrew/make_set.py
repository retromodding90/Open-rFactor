# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Makes the GT pit crew set of packs/pitcrew/gt from the MakeHuman mechanic's inputs, every motion generated here.

    python -I tools/pitcrew/make_set.py --inputs <folder> --out packs/pitcrew/gt [--mocap <folder>] [--only role,role]
        [--no-low]

The inputs folder holds the mechanic made with MakeHuman (mech_pc.glb, mech_low.glb: his meshes on his skeleton,
rig.json), his parts' colour maps (<part>_diffuse.png, helmet_mask.png) and the wheel gun (gun.npz, gun.json,
gun_map.png, gun_mask.png); docs/PORTING.md, "Animated pit crew", says where each comes from. With --mocap, the
walks, turns, waits and the windscreen man's wipe are retargeted from the motion capture of that folder (never in the
repository: docs/PORTING.md, "The GT set's windscreen, air jack and damage crews (9 December 2026)"); without it,
the generator's own. Nothing else is read: the clips, the props, their maps and the set's numbers are made by this
generator.
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gt_set  # noqa: E402
import mocap_walk  # noqa: E402

CREDITS = """Pit crew set "GT" for Open-rFactor (the animated pit crew, a port feature).
Made by tools/pitcrew/make_set.py (Open-rFactor's own generator, MPL-2.0); shipped in Open-rFactor's packs/pitcrew/
folder, its licences in pitcrew/LICENSE.md. Nothing of this set comes from another game: its clips (some of their
movements retargeted from the motion capture credited at the end), its skeleton's use, its props and their maps are
the generator's own.

The mechanic (meshes suit, helmet, gloves, shoes, skin), made with MakeHuman / MPFB (Blender):
  part        asset (MakeHuman community)                         author                    licence
  coveralls   "Elvs Male Coveralls 1" (elvs_male_coveralls_1,     Elvaerwyn                 CC-BY (Creative
              material elvs_male_mechanics_coverall1a)                                      Commons Attribution):
                                                                                            credit required
  helmet      "Motorcycle Helmet" (culturalibre_motorcycle_helmet) culturalibre, from the  CC0 1.0
                                                                  model "helmet" by kveidem
  gloves      "Crude gloves" (crudegloves)                        Joel Palmius              CC0 1.0
  shoes       shoes02                                             MakeHuman Team            CC0 1.0
  body        the MakeHuman base mesh and its proxy male1591      MakeHuman Team            CC0 1.0
  skin map    middleage_caucasian_male                            MakeHuman Team            CC0 1.0
  skeleton    the "game_engine" rig of MPFB (with its fingers)    MakeHuman Team            CC0 1.0
Changes made here: every part decimated (the PC and the Vita models); the coveralls' texture recoloured to a neutral
light grey with its badges and MakeHuman logo removed and ambient occlusion added; the helmet's shell recoloured light
grey (the visor kept dark); the gloves' ambient occlusion added.

The wheel gun (mesh prop_gun, its material mat_gun):
  "Impact Wrench" by Wilbruh (@mirz1911 on Sketchfab), published on 2026-09-22:
  https://sketchfab.com/3d-models/impact-wrench-6693cde3a0fc424dbacedf85e474eab3
  Licence: CC BY 4.0, Creative Commons Attribution 4.0 International: https://creativecommons.org/licenses/by/4.0/
Changes made here: converted for the port; scaled up uniformly (x 2), nothing of it lengthened or added; its socket
made a part of its own that turns on the nut; its hidden triangles removed and the rest reduced; its maps' ambient
occlusion and relief baked into one colour map; its dark body and red trim take the car's colours (a team mask,
crew.ini TeamTool=).

Made by the generator (CC0 1.0): every animation (the men's walks, runs, carries and gestures, computed, some of
their movements retargeted from the motion capture below; no clip of another game), the props (pit board, fuel rig,
hose and nozzle, visor, air-jack lance and hose, cloth, spray, drill, wrench: their meshes and their maps' atlas). The
car's own wheels and pieces are drawn in the men's hands by the port, from the player's car: none is in the set.

Credit line to keep with anything made from this set:
  "Coveralls: Elvs Male Coveralls 1 by Elvaerwyn (MakeHuman community), CC-BY."
  "Impact Wrench by Wilbruh (@mirz1911), CC BY 4.0."
  "Motion capture: The 100STYLE Dataset by Ian Mason, Sebastian Starke and Taku Komura, CC BY 4.0; the CMU Graphics
  Lab Motion Capture Database (mocap.cs.cmu.edu)."

"""
# the motion capture's credits, as packs/pitcrew/LICENSE.md has them (each of its lines whole)
MOCAP_CREDITS = '\n'.join([
    'Pit crew motion capture',
    "Some of the pit crew's movements are retargeted from these motion-capture datasets. The animation code is "
    'MPL-2.0; the capture data itself is not shipped in the sources.',
    '',
    '100STYLE (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/)',
    '"The 100STYLE Dataset" by Ian Mason, Sebastian Starke and Taku Komura, https://zenodo.org/records/8127870',
    'Used: Neutral_FW, Neutral_FR, Neutral_ID (walking, running, standing). Changes: retargeted to the mechanic, '
    'feet planted, retimed, cut and blended.',
    '',
    'CMU Graphics Lab Motion Capture Database',
    'The data used in this project was obtained from mocap.cs.cmu.edu. The database was created with funding from '
    'NSF EIA-0196217.',
    'Used: 07_06, 07_12, 08_06, 14_10, 23_03, 35_20, 69_01, 69_03, 69_16, 69_17, 69_19, 69_34, 69_39, 69_42, 69_68, '
    '69_75, 80_50.',
    ''])


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--inputs', required=True, help='the MakeHuman mechanic and the wheel gun (see above)')
    ap.add_argument('--out', required=True, help='the set\'s folder (packs/pitcrew/gt)')
    # (never in the repository: docs/PORTING.md, "The GT set's windscreen, air jack and damage crews (9 December
    # 2026)", says which files and from where)
    ap.add_argument('--mocap', help='the motion capture folder of the walks and turns (mocap_walk.py; none: gait.py)')
    ap.add_argument('--only', help='only these roles (a trial: crew.ini lists them alone)')
    ap.add_argument('--no-low', action='store_true', help='leave crew_low.glb (the PS Vita\'s) as it is')
    a = ap.parse_args()
    t0 = time.time()
    rig, solver = gt_set.make_rig(a.inputs)
    mocap_walk.use(a.mocap)
    sts = gt_set.stories(solver, a.only.split(',') if a.only else None)
    for st in sts:
        print('%-12s %2d clips %6.1f s made in %.1f s' % (st.role, len(st.order), sum(c.duration for c in st.order),
                                                        st.seconds))
    solved = {name: [rig.local(s) for s in zip(R, P)]
              for name, (R, P) in gt_set.solve_all(a.inputs, sts, a.only.split(',') if a.only else None).items()}
    print('the clips solved in %.1f s' % (time.time() - t0))
    os.makedirs(a.out, exist_ok=True)
    gt_set.write_model(os.path.join(a.out, 'crew.glb'), rig, solver, sts, solved, a.inputs, low=0)
    if not a.no_low:
        gt_set.write_model(os.path.join(a.out, 'crew_low.glb'), rig, solver, sts, solved, a.inputs, low=1)
    with open(os.path.join(a.out, 'crew.ini'), 'w', encoding='utf-8', newline='') as f:
        f.write(gt_set.ini_text(sts, solver))
    with open(os.path.join(a.out, 'CREDITS.txt'), 'w', encoding='utf-8', newline='') as f:
        f.write((CREDITS + MOCAP_CREDITS).replace('\n', '\r\n'))
    for name in ('crew.glb', 'crew_low.glb', 'crew.ini'):
        p = os.path.join(a.out, name)
        if os.path.exists(p):
            print('%-13s %9d bytes' % (name, os.path.getsize(p)))
    print('done in %.1f s' % (time.time() - t0))


if __name__ == '__main__':
    main()
