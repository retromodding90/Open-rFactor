# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Compiles the common code and the physics harness on the host with zig cc, without any file of the game.

    python -I tools/check_build.py --zlib <zlib source folder> [--lua <lua.h's folder>] [--target x86_64-linux-gnu] [--ffmpeg-include DIR]

What it checks: every C file of RFV_SOURCES_COMMON (cmake/sources.cmake) compiles (-std=gnu11 -Wall, as the builds), and
those of Car Tool's lists (RFV_SOURCES_CARTOOL_PUBLIC, rfpc's piece; RFV_SOURCES_CARTOOL, cartool.exe's closed files,
where they are) and the dedicated server's (RFV_SOURCES_DEDICATED_PUBLIC, rfpc's piece; RFV_SOURCES_DEDICATED,
dedicated.exe's closed files, where they are), the files whose types the PC's definitions change (RFV_DEFINITIONS_PC)
compile with them too, the PC's re-simulation copy (RFV_SOURCES_RESIM, in float too, and netreplay.c with
RFV_DEFINITIONS_RESIM), and the physics harness (tools/simtest) compiles and links, in float, with -DMB_DOUBLE and with
the PC's definitions; the multibody's written-out solver is what its script gives (tools/gen_mbody_unrolled.py --check);
and no figure of the code's readability is above its reference (tools/code_quality.py --check). It runs nothing: running
needs an rFactor 1 installation. bink.c needs FFmpeg's headers (--ffmpeg-include, a configured FFmpeg build folder and
its source); without them it is skipped. The files that use Lua (LUA_FILES: the menu themes', the Lua boxes', the HUD
widgets') need Lua's headers (--lua: Lua 5.4.8's src folder, cmake/lua.cmake; by default the PC build's fetched copy,
build/pc/release/_deps/lua-src/src, when it is there); without them they are skipped. build_id.h, which the Vita and
PC builds generate, is replaced by a stand-in. Used by .github/workflows/build-check.yml.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(HERE, "game")
LUA_FILES = ("theme.c", "theme_api.c", "theme_gfx.c", "luabox.c", "hudwidgets.c", "hudwidgets_panel.c",
             "hudwidgets_lua.c")
FLAGS = ["-std=gnu11", "-Wall", "-Wno-format-truncation", "-ffp-contract=off", "-O1"]


def source_list(name):
    """The C files of a list of cmake/sources.cmake; [] when the list is not there (the public tree has no
    RFV_SOURCES_CARTOOL nor RFV_SOURCES_DEDICATED: Car Tool's and the dedicated server's files are closed)."""
    text = open(os.path.join(HERE, "cmake", "sources.cmake"), encoding="utf-8").read()
    m = re.search(r"set\(" + name + r"\s(.*?)\)", text, re.S)
    out = []
    for tok in (m.group(1).split() if m else []):
        if tok.endswith(".c"):
            out.append(tok.replace("${RFV_SRC_DIR}", SRC))
    return out


def common_sources():
    return (source_list("RFV_SOURCES_COMMON") + source_list("RFV_SOURCES_CREW_KEY") + source_list("RFV_SOURCES_VIDEO")
            + source_list("RFV_SOURCES_VIDEO_NONE")
            + source_list("RFV_SOURCES_CARTOOL_PUBLIC") + source_list("RFV_SOURCES_CARTOOL")
            + source_list("RFV_SOURCES_DEDICATED_PUBLIC") + source_list("RFV_SOURCES_DEDICATED")
            + source_list("RFV_SOURCES_ADDON_PUBLIC"))


# The common files the PC's definitions change (mbody.h's mbreal, simreal.h's preal, the AI's files' evaluation).
PC_TYPED = ("mbody.c", "mbody_unrolled.c", "mbody_vector.c", "physics.c", "physrp.c", "physrp_mb.c", "objects.c",
            "port.c", "ai.c")


def pc_typed():
    """PC_TYPED with the files physics.c and ai.c are split into (physics_*.c, ai_*.c; physics_harness.c is the
    harness's own)."""
    split = sorted(n for n in os.listdir(SRC) if n.startswith(("physics_", "ai_")) and n.endswith(".c")
                   and n != "physics_harness.c")
    return PC_TYPED + tuple(split)


def resim():
    """The re-simulation's copy (RFV_SOURCES_RESIM, the PC's only) and the definitions that say it is there."""
    text = open(os.path.join(HERE, "cmake", "sources.cmake"), encoding="utf-8").read()
    src = re.search(r"set\(RFV_SOURCES_RESIM(.*?)\)", text, re.S)
    defs = re.search(r"set\(RFV_DEFINITIONS_RESIM(.*?)\)", text, re.S)
    return ([t.replace("${RFV_SRC_DIR}", SRC) for t in src.group(1).split() if t.endswith(".c")] if src else [],
            defs.group(1).split() if defs else [])


def pc_definitions():
    text = open(os.path.join(HERE, "cmake", "sources.cmake"), encoding="utf-8").read()
    m = re.search(r"set\(RFV_DEFINITIONS_PC(.*?)\)", text, re.S)
    return m.group(1).split() if m else []


def zig(args):
    cmd = [sys.executable, "-m", "ziglang", "cc"] + args
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--zlib", required=True, help="zlib's source folder (zlib.h)")
    p.add_argument("--target", default="", help="zig target (default: the host)")
    p.add_argument("--ffmpeg-include", action="append", default=[], help="FFmpeg header folder (bink.c)")
    p.add_argument("--lua", default=os.path.join(HERE, "build", "pc", "release", "_deps", "lua-src", "src"),
                   help="Lua 5.4.8's src folder (lua.h: the menu themes' files)")
    a = p.parse_args(argv[1:])

    tmp = tempfile.mkdtemp(prefix="rfv_check_")
    try:
        with open(os.path.join(tmp, "build_id.h"), "w", newline="\n") as f:
            f.write('#pragma once\n#define RFV_PORT_ID "check"\n#define RFV_VITAGL_ID "check"\n#define RFV_CATALOG_ID "check"\n#define RFV_NET_ID "check"\n')
        target = ["-target", a.target] if a.target else []
        lua_ok = os.path.isfile(os.path.join(a.lua, "lua.h"))
        inc = ["-I" + SRC, "-I" + tmp, "-I" + a.zlib] + ["-I" + d for d in a.ffmpeg_include] + (["-I" + a.lua] if lua_ok else [])
        failed, skipped, done = [], [], 0
        for src in common_sources():
            if os.path.basename(src) == "bink.c" and not a.ffmpeg_include:
                skipped.append("bink.c (no FFmpeg headers)")
                continue
            if os.path.basename(src) in LUA_FILES and not lua_ok:
                skipped.append("%s (no Lua headers: --lua)" % os.path.basename(src))
                continue
            code, log = zig(target + FLAGS + inc + ["-c", src, "-o", os.path.join(tmp, "x.o")])
            done += 1
            if code != 0:
                failed.append(os.path.relpath(src, HERE))
                print(log)
        # The re-simulation's copy, in float as well (the Vita's precision: the variant a PC server would build for a
        # Vita's windows), and netreplay.c with it (the PC's definitions: below).
        rs_src, rs_defs = resim()
        for src in rs_src + [os.path.join(SRC, "netreplay.c")]:
            defs = ["-D" + d for d in (pc_definitions() + rs_defs if src.endswith("netreplay.c") else [])]
            code, log = zig(target + FLAGS + defs + inc + ["-c", src, "-o", os.path.join(tmp, "x.o")])
            done += 1
            if code != 0:
                failed.append(os.path.relpath(src, HERE) + (" (the copy's definitions)" if defs else ""))
                print(log)
        # The PC's build choices (RFV_DEFINITIONS_PC of cmake/sources.cmake: the multibody in double, the AI's files
        # evaluated at 53 bits) change these files: they are compiled that way too.
        for name in pc_typed():
            code, log = zig(target + FLAGS + ["-D" + d for d in pc_definitions()] + inc +
                            ["-c", os.path.join(SRC, name), "-o", os.path.join(tmp, "x.o")])
            done += 1
            if code != 0:
                failed.append("game/%s (the PC's definitions)" % name)
                print(log)
        harness = [os.path.join(HERE, "tools", "simtest", "sim.c")] + [
            os.path.join(SRC, n) for n in sorted(os.listdir(SRC))
            if n.startswith(("physics_", "garage_")) and n.endswith(".c")] + [
            os.path.join(SRC, n) for n in ("physics.c", "mbody.c", "mbody_unrolled.c", "mbody_vector.c", "weather.c",
                                            "garage.c", "common.c", "vehrefs.c", "simmath.c", "simmath_trig.c",
                                            "deform.c", "port.c", "water.c", "ffbmodel.c", "padsteer.c", "steerfile.c",
                                            "upfile.c")] + [
            os.path.join(HERE, "platforms", "pc", "shared", n) for n in ("orf_ffbcal.c", "orf_ffbtune.c")]
        for extra, label in (([], "tools/simtest (harness)"), (["-DMB_DOUBLE"], "tools/simtest (harness, -DMB_DOUBLE)"),
                             (["-D" + d for d in pc_definitions()], "tools/simtest (harness, the PC's definitions)")):
            code, log = zig(target + ["-O1", "-Wall", "-ffp-contract=off", "-DPHYS_HARNESS"] + extra + ["-I" + SRC,
                            "-I" + os.path.join(HERE, "platforms", "pc", "shared")] + harness +
                            ["-o", os.path.join(tmp, "sim.exe")])
            if code != 0:
                failed.append(label)
                print(log)
        # The multibody's written-out solver (game/mbody_unrolled.c): what its script gives.
        unrolled = subprocess.run([sys.executable, "-I", os.path.join(HERE, "tools", "gen_mbody_unrolled.py"),
                                   "--check"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8",
                                  errors="replace")
        if unrolled.returncode != 0:
            failed.append("tools/gen_mbody_unrolled.py --check")
            print(unrolled.stdout)
        # The code's readability figures: none above its reference (tools/code_quality_baseline.txt).
        quality = subprocess.run([sys.executable, "-I", os.path.join(HERE, "tools", "code_quality.py"), "--check"],
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        if quality.returncode != 0:
            failed.append("tools/code_quality.py --check")
            print(quality.stdout)
        print("common sources compiled: %d, failed: %d%s" % (done, len(failed), "".join("\n  skipped: " + s for s in skipped)))
        for f in failed:
            print("  FAILED: " + f)
        return 1 if failed else 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
