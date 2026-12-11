# Contributing to Open-rFactor

Thank you for your interest. For now Open-rFactor takes **no pull requests**: its author writes the engine, and this
repository receives one commit for each version (tagged `v<version>`), with the programs on the
[Releases](https://github.com/retromodding90/Open-rFactor/releases) page. A pull request is closed without a review.

What helps:

- **Report a problem** in an issue ([README](../README.md), "A problem? Open an issue"): a **bug**, with the version,
  your `log.txt` and your machine; or a **difference with the real game**, with evidence from the real game (a video,
  telemetry, a screenshot) and what the port does instead. Never attach a file of the game, nor anything taken from one.
- **Report a security flaw privately**, never in an issue: [SECURITY.md](../SECURITY.md).
- **Fork it**: the engine is under the MPL-2.0 (from version 0.8.1 on; up to 0.8.0, the GPL-3.0-or-later), with the
  rule on the project's name of [NOTICE](../NOTICE): keep the mention "Open-rFactor, by retromodding90" and the address
  of this repository, say that your version is modified and by whom, and do not present it as Open-rFactor
  (`game/project.h`). The manuals in `docs/` explain each part; [ARCHITECTURE.md](ARCHITECTURE.md) is the code's map
  (the folders, how the parts talk, where to change what).

## Building and checking

[README.md](../README.md), "Build rfpc from source", builds `rfpc.exe`. Before changing the game's behaviour in a fork, the
physics bench (`tools/simtest/README.md`) and the smoke run (`tools/smoke.py`) give the references to compare with: the
same inputs give the same race, down to the byte, with any number of worker threads. `python -I tools/check_all.py` runs
every check in one command, each one skipped with its reason where the machine cannot run it
([ARCHITECTURE.md](ARCHITECTURE.md), "The checks in one command").

### The checks GitHub runs

GitHub runs them without any file of the game and without any secret (`.github/workflows/`):

- **Build check** (`build-check.yml`, Linux, every change): `tools/check_build.py` compiles the common code and the
  harness with zig cc, the Python tools compile, and `tools/doc_refs.py` finds every reference to the manuals' headings.
- **PC build** (`build-pc.yml`, Windows, when a change touches what the PC build reads): `tools/ci_pc.py` builds
  `rfpc.exe` as `platforms/pc/build_pc.ps1` does, with zig cc, Ninja and CMake at fixed versions, SDL3, zlib and FFmpeg
  checked by their SHA-256, and the Vulkan SDK's headers and `glslang.dll` at the SDK's version. Any warning fails it.
  The same on a Windows machine: `python -I tools/ci_pc.py vulkan-sdk <dir>`, then
  `python -I tools/ci_pc.py build --vulkan-sdk <dir>`.

## Support

Open-rFactor is free and non-commercial: nothing is sold, and supporting it unlocks nothing in the game or in the
launcher; the only thing it brings is your name among our thanks, on the launcher's home page and on the site. If you
enjoy it and want to be part of it, you can say thank you on [Patreon](https://www.patreon.com/cw/RetroModding): a gift is a thank-you, not a
payment, and it gives the project more time.
