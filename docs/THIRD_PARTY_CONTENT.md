# Content bought for the project

Open-rFactor's engine is free software under the Mozilla Public License 2.0 (`LICENSE`, `NOTICE`), and what the
project makes besides it keeps the licences [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) lists. A model bought
for the project on a shop is neither: its seller's licence lets the project use it inside its program and ship it with
the program, never give it as such. The MPL-2.0 allows a program that holds such a file beside the engine's files (a
"Larger Work", its section 3.3): every file of the engine keeps its licence and its public source, and the bought file
keeps its own licence. This file is the rule every bought content follows, then what follows it today.

## The rule

1. **Never in the public sources.** A bought model, in clear or sealed, the key that opens it and the tool that seals
   it are paths of `tools/public_release.txt`: the public repository and the sources' zip of a release never hold them.
   The export blocks a sealed pack and a file under a closed licence found in the tree (`tools/make_public_release.py`).
2. **Never in clear in a version.** A version carries a bought model only sealed in a pack (`game/crewpack.h`:
   XChaCha20-Poly1305 under the build's key, opened in memory and wiped, nothing of it written to a file, a cache or
   the log), never a readable `.glb`, and always with its credit beside it. The release's package refuses a pack that is
   not sealed, a model in clear other than the crew pack's own (`packs/pitcrew/`, the same bytes), and a bought model
   without its credit (`tools/make_release_package.py`). The model may not be unsealed, extracted or used apart from
   Open-rFactor (the launcher's licence, `platforms/pc/launcher/LICENSE.txt`, carried in the release).
3. **The PC only, in the versions given to others.** The PS Vita's version links vitaGL, vitaShaRK and FFmpeg
   statically (LGPL), which such a licence does not allow: no bought content goes into a PS Vita version given to
   others. A VPK built with it is the author's own, never given; a PC release that carries the content never carries a
   VPK (`build_pc.ps1 -Public` puts none in it, and the package refuses one). On the PC, FFmpeg is linked as shared
   libraries beside `rfpc.exe`.
4. **A free fallback.** Without the pack, or in a build without the key, the port shows what it showed before: the
   free content it replaces, the same game apart from that model, and the journal says why (`pitcrew: set <set>: role
   fum: no fuel trolley (<pack> not there): the set's own props`, `... does not open in this build ...`).

## The key

The packs open with a key built into `rfpc.exe`. It is one file, under the launcher's licence
(`SPDX-License-Identifier: LicenseRef-Open-rFactor-Launcher`), linked only when the build asks for it: a separate file
of the Larger Work, the one closed file a `rfpc.exe` may link, its source never published. Its interface
(`game/crewkey.h`) and the code that reads a sealed pack (`game/crewpack.c`, `game/crew_trolley.c`) are the engine's,
public. A build without it links `game/crewkey_public.c`, which has no key: the default build, and every build of the
public sources.

## What follows it today: the pit crew's fuel trolley

The fuel man works from a fuel trolley in place of his crew set's fuel tower and hose (`docs/PORTING.md`, "The fuel
trolley of a private build"): a model bought for the project.

- **The switch**: CMake `RFV_FUEL_TROLLEY`, off by default. `build_pc.ps1 -FuelTrolley` is the author's own build;
  `build_pc.ps1 -Public -FuelTrolley` (since 8 December 2026, the engine under the MPL-2.0) is a PC release that shows
  it, the author's choice at each release (`docs/RELEASING.md`). `build_vpk.ps1 -FuelTrolley` is the author's own VPK,
  never given.
- **With it**: `rfpc.exe` links the key, and `pitcrew/` beside it holds the trolley's two sealed packs,
  `fuel_trolley.pak` (the PC's model) and `fuel_trolley_low.pak` (the light one, `~Pit Crew Low Model`), and their
  credit, `fuel_trolley_CREDITS.txt`; the setup carries those three files and nothing else of the model.
- **Without it**: the crew sets' own fuel tower and hose (CC0, `packs/pitcrew/LICENSE.md`), as before the trolley.
