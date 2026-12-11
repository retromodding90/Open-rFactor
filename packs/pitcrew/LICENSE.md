# The pit crew pack: licences

`pitcrew/` holds the crew sets the port's animated pit crew loads by default (a port feature, not the game's: manual
`docs/PORTING.md`, "Animated pit crew"). It is not under the repository's licence as a whole: each part keeps its
own licence, below. Keep this file and every set's `CREDITS.txt` with the pack and with anything made from it.

| Set | Folder | Files |
|---|---|---|
| closed-wheel crew (two men a side, a board man, a fuel man, a windscreen man, an air-jack man, the damage crews and corner men), `Kind=Closed`, made whole by `tools/pitcrew/`; it serves every car until the open-wheelers and the stock cars have sets of their own (manual, "One crew set for every car") | `gt/` | `crew.ini`, `crew.glb` (PC), `crew_low.glb` (Vita), `CREDITS.txt` |

## What each part is, and its licence

| Part | Where | Author | Licence |
|---|---|---|---|
| The mechanic's body, its proxy `male1591`, the skin map `middleage_caucasian_male`, the shoes `shoes02`, the `game_engine` rig's weights | in every model | MakeHuman Team (MakeHuman / MPFB system assets) | CC0 1.0 |
| The gloves, "Crude gloves" (`crudegloves`) | in every model | Joel Palmius (MakeHuman community) | CC0 1.0 |
| The helmet, "Motorcycle Helmet" (`culturalibre_motorcycle_helmet`) | in every model | culturalibre, after the model "helmet" by kveidem (MakeHuman community) | CC0 1.0 |
| The coveralls, "Elvs Male Coveralls 1" (`elvs_male_coveralls_1`, material `elvs_male_mechanics_coverall1a`) | in every model | Elvaerwyn (MakeHuman community) | CC-BY, Creative Commons Attribution (the asset's own files say "license: CC-BY"): **credit required**, see below |
| The wheel gun (mesh `pit_prop_airgun`, its material `wrench` in `crew.glb` and its cell of the atlas in `crew_low.glb`): "Impact Wrench", published on Sketchfab on 22 September 2026 (https://sketchfab.com/3d-models/impact-wrench-6693cde3a0fc424dbacedf85e474eab3) | in every model | Wilbruh (@mirz1911 on Sketchfab) | CC BY 4.0, Creative Commons Attribution 4.0 International (https://creativecommons.org/licenses/by/4.0/): **credit required** (the credit line below); changed: converted for the port, scaled up uniformly (x 2), nothing of it lengthened or added, and fitted rigid to the old gun's node and the right hand (the wheel men's unscrew and screw clips reach further for its socket), its hidden triangles removed and the rest reduced (the socket and the labels kept whole), its shade and relief baked into its colour, its dark body and red trim taking the car's colours |
| The `gt` set: every clip (computed by the generator `tools/pitcrew/`, some of its movements retargeted from motion capture: below; no clip of another game), its use of the mechanic's skeleton, the props (pit board, fuel rig, hose and nozzle, visor, air-jack lance and hose, cloth, spray, drill, wrench) and their maps' atlas, its `crew.ini` and `CREDITS.txt` | `gt/` | the Open-rFactor contributors | CC0 1.0 (the generator itself: MPL-2.0), the movements retargeted from 100STYLE under its CC BY 4.0 (**credit required**: the motion capture's credits below) and those from the CMU database with its credit; the mechanic's parts and the wheel gun in it keep their licences above (the gun converted, scaled up uniformly x 2 and held by the generator's clips, its socket a part of its own that turns on the nut) |

**Credit line**, to keep with the pack and with anything made from it (CC-BY):

> Coveralls: "Elvs Male Coveralls 1" by Elvaerwyn (MakeHuman community), CC-BY.
> Mechanic: MakeHuman assets (MakeHuman Team, Joel Palmius, culturalibre
> after kveidem), CC0 1.0.
> Wheel gun: "Impact Wrench" by Wilbruh (@mirz1911), https://sketchfab.com/3d-models/impact-wrench-6693cde3a0fc424dbacedf85e474eab3,
> CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/); converted for the port, scaled and fitted to the
> hand, fewer triangles, its shade and relief baked into its colour, its dark body and red trim in the car's colours.

**The motion capture's credits** (the `gt` set's clips; to keep with the pack and with anything made from it):

> Pit crew motion capture
> Some of the pit crew's movements are retargeted from these motion-capture datasets. The animation code is MPL-2.0; the capture data itself is not shipped in the sources.
>
> 100STYLE (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/)
> "The 100STYLE Dataset" by Ian Mason, Sebastian Starke and Taku Komura, https://zenodo.org/records/8127870
> Used: Neutral_FW, Neutral_FR, Neutral_ID (walking, running, standing). Changes: retargeted to the mechanic, feet planted, retimed, cut and blended.
>
> CMU Graphics Lab Motion Capture Database
> The data used in this project was obtained from mocap.cs.cmu.edu. The database was created with funding from NSF EIA-0196217.
> Used: 07_06, 07_12, 08_06, 14_10, 23_03, 35_20, 69_01, 69_03, 69_16, 69_17, 69_19, 69_34, 69_39, 69_42, 69_68, 69_75, 80_50.


Nothing in this folder comes from rFactor. The mechanic is made of MakeHuman community assets, his wheel gun of a Sketchfab
model (CC BY 4.0), some of the `gt` set's movements of the motion capture above (100STYLE, CC BY 4.0; the CMU database); this folder is the repository's one
exception to the rule that no asset of another game enters it (`AGENTS.md`, "Clean room"). A change to the pack keeps these licences and credits: update this file and the set's `CREDITS.txt` with
it.

```
CC0 1.0 Universal

    CREATIVE COMMONS CORPORATION IS NOT A LAW FIRM AND DOES NOT PROVIDE
    LEGAL SERVICES. DISTRIBUTION OF THIS DOCUMENT DOES NOT CREATE AN
    ATTORNEY-CLIENT RELATIONSHIP. CREATIVE COMMONS PROVIDES THIS
    INFORMATION ON AN "AS-IS" BASIS. CREATIVE COMMONS MAKES NO WARRANTIES
    REGARDING THE USE OF THIS DOCUMENT OR THE INFORMATION OR WORKS
    PROVIDED HEREUNDER, AND DISCLAIMS LIABILITY FOR DAMAGES RESULTING FROM
    THE USE OF THIS DOCUMENT OR THE INFORMATION OR WORKS PROVIDED
    HEREUNDER.

Statement of Purpose

The laws of most jurisdictions throughout the world automatically confer
exclusive Copyright and Related Rights (defined below) upon the creator
and subsequent owner(s) (each and all, an "owner") of an original work of
authorship and/or a database (each, a "Work").

Certain owners wish to permanently relinquish those rights to a Work for
the purpose of contributing to a commons of creative, cultural and
scientific works ("Commons") that the public can reliably and without fear
of later claims of infringement build upon, modify, incorporate in other
works, reuse and redistribute as freely as possible in any form whatsoever
and for any purposes, including without limitation commercial purposes.
These owners may contribute to the Commons to promote the ideal of a free
culture and the further production of creative, cultural and scientific
works, or to gain reputation or greater distribution for their Work in
part through the use and efforts of others.

For these and/or other purposes and motivations, and without any
expectation of additional consideration or compensation, the person
associating CC0 with a Work (the "Affirmer"), to the extent that he or she
is an owner of Copyright and Related Rights in the Work, voluntarily
elects to apply CC0 to the Work and publicly distribute the Work under its
terms, with knowledge of his or her Copyright and Related Rights in the
Work and the meaning and intended legal effect of CC0 on those rights.

1. Copyright and Related Rights. A Work made available under CC0 may be
protected by copyright and related or neighboring rights ("Copyright and
Related Rights"). Copyright and Related Rights include, but are not
limited to, the following:

  i. the right to reproduce, adapt, distribute, perform, display,
     communicate, and translate a Work;
 ii. moral rights retained by the original author(s) and/or performer(s);
iii. publicity and privacy rights pertaining to a person's image or
     likeness depicted in a Work;
 iv. rights protecting against unfair competition in regards to a Work,
     subject to the limitations in paragraph 4(a), below;
  v. rights protecting the extraction, dissemination, use and reuse of data
     in a Work;
 vi. database rights (such as those arising under Directive 96/9/EC of the
     European Parliament and of the Council of 11 March 1996 on the legal
     protection of databases, and under any national implementation
     thereof, including any amended or successor version of such
     directive); and
vii. other similar, equivalent or corresponding rights throughout the
     world based on applicable law or treaty, and any national
     implementations thereof.

2. Waiver. To the greatest extent permitted by, but not in contravention
of, applicable law, Affirmer hereby overtly, fully, permanently,
irrevocably and unconditionally waives, abandons, and surrenders all of
Affirmer's Copyright and Related Rights and associated claims and causes
of action, whether now known or unknown (including existing as well as
future claims and causes of action), in the Work (i) in all territories
worldwide, (ii) for the maximum duration provided by applicable law or
treaty (including future time extensions), (iii) in any current or future
medium and for any number of copies, and (iv) for any purpose whatsoever,
including without limitation commercial, advertising or promotional
purposes (the "Waiver"). Affirmer makes the Waiver for the benefit of each
member of the public at large and to the detriment of Affirmer's heirs and
successors, fully intending that such Waiver shall not be subject to
revocation, rescission, cancellation, termination, or any other legal or
equitable action to disrupt the quiet enjoyment of the Work by the public
as contemplated by Affirmer's express Statement of Purpose.

3. Public License Fallback. Should any part of the Waiver for any reason
be judged legally invalid or ineffective under applicable law, then the
Waiver shall be preserved to the maximum extent permitted taking into
account Affirmer's express Statement of Purpose. In addition, to the
extent the Waiver is so judged Affirmer hereby grants to each affected
person a royalty-free, non transferable, non sublicensable, non exclusive,
irrevocable and unconditional license to exercise Affirmer's Copyright and
Related Rights in the Work (i) in all territories worldwide, (ii) for the
maximum duration provided by applicable law or treaty (including future
time extensions), (iii) in any current or future medium and for any number
of copies, and (iv) for any purpose whatsoever, including without
limitation commercial, advertising or promotional purposes (the
"License"). The License shall be deemed effective as of the date CC0 was
applied by Affirmer to the Work. Should any part of the License for any
reason be judged legally invalid or ineffective under applicable law, such
partial invalidity or ineffectiveness shall not invalidate the remainder
of the License, and in such case Affirmer hereby affirms that he or she
will not (i) exercise any of his or her remaining Copyright and Related
Rights in the Work or (ii) assert any associated claims and causes of
action with respect to the Work, in either case contrary to Affirmer's
express Statement of Purpose.

4. Limitations and Disclaimers.

 a. No trademark or patent rights held by Affirmer are waived, abandoned,
    surrendered, licensed or otherwise affected by this document.
 b. Affirmer offers the Work as-is and makes no representations or
    warranties of any kind concerning the Work, express, implied,
    statutory or otherwise, including without limitation warranties of
    title, merchantability, fitness for a particular purpose, non
    infringement, or the absence of latent or other defects, accuracy, or
    the present or absence of errors, whether or not discoverable, all to
    the greatest extent permissible under applicable law.
 c. Affirmer disclaims responsibility for clearing rights of other persons
    that may apply to the Work or any use thereof, including without
    limitation any person's Copyright and Related Rights in the Work.
    Further, Affirmer disclaims responsibility for obtaining any necessary
    consents, permissions or other rights required for any use of the
    Work.
 d. Affirmer understands and acknowledges that Creative Commons is not a
    party to this document and has no duty or obligation with respect to
    this CC0 or use of the Work.
```
