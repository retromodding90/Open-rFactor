# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Every check of the repository in one command: the builds, the checks that need no file of the game, then the physics
bench and the smoke run where an rFactor 1 installation is there (docs/ARCHITECTURE.md, "The checks in one command";
docs/CONTRIBUTING.md, "Required checks").

    python -I tools/check_all.py [--out DIR] [--baseline DIR] [--root DIR] [--userdata DIR] [--zlib DIR] [--base REV]
                                 [--no-build]

  --out DIR        where the runs' outputs go (default build/check_all; a new run replaces them): the builds' logs,
                   the bench's outputs (bench_float/, bench_pc/), the smoke's logs (smoke_w0.txt, smoke_w2.txt,
                   smoke_rain.txt)
  --baseline DIR   the --out folder of a run on main: the bench's outputs of both precisions and the smoke's
                   simulation lines are compared with it; without it they are made and shown (a baseline)
  --root DIR       the rFactor 1 installation, only read (default RFACTOR_ROOT); without one the bench and the smoke
                   are skipped
  --userdata DIR   the frozen copy of UserData the smoke runs on (default: smoke.py's, <root>/UserData); keep the same
                   one for the baseline and the branch
  --zlib DIR       zlib's source folder for check_build (default: the PC build's, build/pc/release/_deps/zlib-src)
  --base REV       also refuse a readability reference loosened since REV (code_quality.py --check --base)
  --no-build       no PC or VPK build: the smoke runs the rfpc.exe already in dist/rfpc

The checks, in this order, each PASS, FAIL or SKIPPED with its reason:
  vpk build       Windows, where the Vita's sources and the VitaSDK are: platforms/vita/build_vpk.ps1
  pc build        Windows: platforms/pc/build_pc.ps1 (after the VPK: it copies dist/rfvita.vpk beside rfpc.exe)
                  A build fails on its exit code or on any compiler's "warning:".
  check_build     the common code and the harness compiled with zig cc (tools/check_build.py), with
                  gen_mbody_unrolled.py --check and code_quality.py --check; without zig or zlib's sources, those two
                  alone
  python tools    every Python file of tools/, cmake/ and platforms/ compiles
  doc_refs        every reference to a manual's heading leads to it (tools/doc_refs.py)
  site_stats      the site's figures are the repository's (tools/site_stats.py --check, where the site is)
  gen_ui_data     the launcher's translations (gen_ui_data --check, made by the PC build, where the launcher is)
  bench           tools/simtest: the harness in float and with the PC's definitions, 32 outputs each, the wall's line
  smoke           tools/smoke.py with 0 and with 2 workers (identical simulation lines), then once in the rain
The bench and the smoke show the digest of what they compare (the smoke's: the first 12 hex digits of the MD5 of its
log's lines that start with "sim", as `grep '^sim' log.txt | md5sum` gives it).
Exit code: 0 when no check failed, 1 when one did, 2 on a usage error.
"""
import argparse
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
from check_build import pc_definitions  # noqa: E402  (RFV_DEFINITIONS_PC of cmake/sources.cmake)
from smoke import SMOKE_WORDS  # noqa: E402

WINDOWS = os.name == "nt"
SMOKE_WORKERS = (0, 2)
# The smoke in the rain: the same run with the weather's test words (a wet session from its start, its draws seeded).
RAIN_WORDS = " wsteps=0.88 wseed=7"
EXE_SUFFIX = ".exe" if WINDOWS else ""


class Results:
    """The checks' outcomes in their order, printed as they come and again at the end."""

    def __init__(self):
        self.rows = []

    def record(self, name, passed, detail):
        self._add(name, "PASS" if passed else "FAIL", detail)

    def skip(self, name, reason):
        self._add(name, "SKIPPED", reason)

    def _add(self, name, status, detail):
        self.rows.append((name, status, detail))
        print("%-12s %-7s %s" % (name, status, detail), flush=True)

    def failed(self):
        return any(status == "FAIL" for _, status, _ in self.rows)

    def print_summary(self):
        print("\nsummary:")
        for name, status, detail in self.rows:
            print("  %-12s %-7s %s" % (name, status, detail))


def run(command, log_path=None, env=None):
    """Runs a command from the repository's root; its exit code and its output (stdout and stderr), also written to
    log_path when given."""
    done = subprocess.run(command, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding="utf-8", errors="replace")
    if log_path:
        with open(log_path, "w", encoding="utf-8") as f:
            f.write(done.stdout)
    return done.returncode, done.stdout


def last_line(text, start=""):
    """The last line of an output, or its last line that starts with start."""
    lines = [line for line in text.splitlines() if line.strip() and line.startswith(start)]
    return lines[-1].strip() if lines else ""


def tool(name):
    return os.path.join(TOOLS, name)


def forward_slashes(path):
    """A path as bash and the harness's scripts take it (RFACTOR_ROOT with '/' separators)."""
    return os.path.abspath(path).replace("\\", "/")


def zig_available():
    code, _ = run([sys.executable, "-m", "ziglang", "version"])
    return code == 0


def posix_shell():
    """bash for the harness's scripts: on Windows Git for Windows' own (never the system's WSL bash.exe)."""
    if not WINDOWS:
        return shutil.which("bash")
    git = shutil.which("git")
    if not git:
        return None
    top = os.path.dirname(os.path.dirname(os.path.realpath(git)))
    for candidate in (os.path.join(top, "bin", "bash.exe"), os.path.join(os.path.dirname(top), "bin", "bash.exe")):
        if os.path.isfile(candidate):
            return candidate
    return None


def sim_lines_digest(log_path):
    """The first 12 hex digits of the MD5 of the log's lines that start with "sim", each ended by a line feed (what
    `grep '^sim' log.txt | md5sum` gives), and their count."""
    digest, count = hashlib.md5(), 0
    with open(log_path, "rb") as f:
        for line in f:
            if line.startswith(b"sim"):
                digest.update(line.rstrip(b"\n") + b"\n")
                count += 1
    return digest.hexdigest()[:12], count


# ---- the builds ----

def vitasdk_found():
    sdk = os.environ.get("VITASDK") or os.path.join(os.path.expanduser("~"), "vitasdk")
    return os.path.isfile(os.path.join(sdk, "share", "vita.toolchain.cmake"))


def build_with(name, script, out, results):
    """One build script of PowerShell, its log in out: it fails on its exit code or on a compiler's warning."""
    powershell = shutil.which("powershell") or shutil.which("pwsh")
    if not powershell:
        results.skip(name, "no PowerShell")
        return
    log_path = os.path.join(out, name.replace(" ", "_") + ".log")
    code, output = run([powershell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script], log_path)
    warnings = sum(1 for line in output.splitlines() if "warning:" in line)
    results.record(name, code == 0 and warnings == 0, "exit code %d, %d warnings (%s)" % (code, warnings, log_path))


def check_builds(args, out, results):
    if args.no_build:
        results.skip("vpk build", "--no-build")
        results.skip("pc build", "--no-build")
        return
    if not WINDOWS:
        results.skip("vpk build", "built on Windows (platforms/vita/build_vpk.ps1)")
        results.skip("pc build", "built on Windows (platforms/pc/build_pc.ps1; the CI's: tools/ci_pc.py)")
        return
    vpk_script = os.path.join(ROOT, "platforms", "vita", "build_vpk.ps1")
    if not os.path.isfile(vpk_script):
        results.skip("vpk build", "the Vita's sources are not in this checkout")
    elif not vitasdk_found():
        results.skip("vpk build", "no VitaSDK (VITASDK, by default %USERPROFILE%\\vitasdk)")
    else:
        build_with("vpk build", vpk_script, out, results)
    build_with("pc build", os.path.join(ROOT, "platforms", "pc", "build_pc.ps1"), out, results)


# ---- the checks without the game ----

def check_code(args, results):
    """check_build where zig and zlib's sources are (it runs the two scripts' checks too), else those two alone."""
    zlib = args.zlib or os.path.join(ROOT, "build", "pc", "release", "_deps", "zlib-src")
    has_zig = zig_available()
    if has_zig and os.path.isfile(os.path.join(zlib, "zlib.h")):
        code, output = run([sys.executable, "-I", tool("check_build.py"), "--zlib", zlib])
        if code != 0:
            print(output)
        results.record("check_build", code == 0, last_line(output, "common sources compiled") +
                       " (with gen_mbody_unrolled.py --check and code_quality.py --check)")
    else:
        results.skip("check_build", "no zig cc (pip install ziglang==0.16.0)" if not has_zig else
                     "no zlib sources (--zlib DIR, or the PC build's build/pc/release/_deps/zlib-src)")
        for script in ("gen_mbody_unrolled.py", "code_quality.py"):
            code, output = run([sys.executable, "-I", tool(script), "--check"])
            if code != 0:
                print(output)
            results.record(script[:-3], code == 0, last_line(output))
    if args.base:
        code, output = run([sys.executable, "-I", tool("code_quality.py"), "--check", "--base", args.base])
        if code != 0:
            print(output)
        results.record("code_quality", code == 0, "--base %s: %s" % (args.base, last_line(output)))


def check_documents(results):
    code, output = run([sys.executable, "-m", "compileall", "-q", "tools", "cmake", "platforms"])
    if code != 0:
        print(output)
    results.record("python tools", code == 0, "compiled" if code == 0 else "a file does not compile")
    code, output = run([sys.executable, "-I", tool("doc_refs.py")])
    results.record("doc_refs", code == 0, last_line(output))
    if not os.path.isfile(tool("site_stats.py")) or not os.path.isdir(os.path.join(ROOT, "site")):
        results.skip("site_stats", "the site is not in this checkout")
        return
    code, output = run([sys.executable, "-I", "-X", "utf8", tool("site_stats.py"), "--check"])
    stale = last_line(output, "site_stats:")
    results.record("site_stats", code == 0, stale or "the site's figures are the repository's")


def cmake_sets(text):
    """The variables a CMake file sets with a value (set(NAME value...)): each one's tokens, its last such set's."""
    sets = {}
    for m in re.finditer(r"\bset\((\w+)\s+([^)]*)\)", text):
        tokens = [t.strip('"') for t in m.group(2).split()]
        if tokens and tokens[0]:
            sets[m.group(1)] = tokens
    return sets


def launcher_text_sources(launcher, shared):
    """The files whose interface texts gen_ui_data reads: ORF_TEXT_SOURCES of launcher.cmake, as the build gives
    them; a list of launcher.cmake's own in it (a part some checkouts have) gives its files that are there."""
    text = open(os.path.join(launcher, "launcher.cmake"), encoding="utf-8").read()
    sets = cmake_sets(text)
    known = {"ORF_LAUNCHER_DIR": launcher, "ORF_SHARED_DIR": shared, "RFPC_REPO_DIR": ROOT}

    def path_of(token):
        """A path with its variables replaced: the folders above, or a variable launcher.cmake sets to one path."""
        def value(m):
            name = m.group(1)
            if name in known:
                return known[name]
            return path_of(sets[name][0]) if len(sets.get(name, ())) == 1 else m.group(0)
        return re.sub(r"\$\{(\w+)\}", value, token)

    listed = re.search(r"set\(ORF_TEXT_SOURCES(.*?)\)", text, re.S)
    files = []
    for token in (listed.group(1).split() if listed else []):
        token = token.strip('"')
        whole = re.fullmatch(r"\$\{(\w+)\}", token)
        if token == "${ORF_SLINT_FILES}":
            files += sorted(glob.glob(os.path.join(launcher, "ui", "ui", "*.slint")))
        elif whole and whole.group(1) not in known and whole.group(1) in sets:
            files += [p for p in map(path_of, sets[whole.group(1)]) if os.path.isfile(p)]
        else:
            files.append(path_of(token))
    return files


def check_translations(out, results):
    launcher = os.path.join(ROOT, "platforms", "pc", "launcher")
    if not os.path.isdir(launcher):
        results.skip("gen_ui_data", "the launcher's sources are not in this checkout")
        return
    program = os.path.join(ROOT, "build", "pc", "release", "tools", "orf_gen_ui_data" + EXE_SUFFIX)
    if not os.path.isfile(program):
        results.skip("gen_ui_data", "not built (the PC build makes it: build/pc/release/tools)")
        return
    game = os.path.join(ROOT, "game")
    sources = launcher_text_sources(launcher, os.path.join(ROOT, "platforms", "pc", "shared"))
    code, output = run([program, os.path.join(game, "port.h"), os.path.join(game, "port.c"),
                        os.path.join(launcher, "choices.txt"), os.path.join(launcher, "lang"),
                        os.path.join(out, "gen_ui_data"), "--sources", ";".join(sources), "--check"])
    results.record("gen_ui_data", code == 0, last_line(output))


# ---- with the game ----

def file_bytes(path):
    """A file's bytes, None when it is not there."""
    if not os.path.isfile(path):
        return None
    with open(path, "rb") as f:
        return f.read()


def compare_folders(made, baseline):
    """The files of baseline's folder compared byte for byte with made's: (identical, the names that differ)."""
    same, different = 0, []
    for path in sorted(glob.glob(os.path.join(baseline, "*.txt"))):
        name = os.path.basename(path)
        if file_bytes(os.path.join(made, name)) == file_bytes(path):
            same += 1
        else:
            different.append(name)
    return same, different


def bench_one(label, defines, args, out, shell, results):
    """The harness built with defines, its 32 outputs written by refs.sh, the wall's line, compared with the
    baseline's."""
    name = "bench " + label
    program = os.path.join(out, "sim_" + label + EXE_SUFFIX)
    outputs = os.path.join(out, "bench_" + label)
    if os.path.exists(program):
        os.remove(program)
    shutil.rmtree(outputs, ignore_errors=True)
    code, output = run([shell, "tools/simtest/build.sh", "game", forward_slashes(program)] + defines)
    if not os.path.isfile(program):
        print(output)
        results.record(name, False, "the harness does not build")
        return
    env = dict(os.environ, RFACTOR_ROOT=forward_slashes(args.root))
    run([shell, "tools/simtest/refs.sh", forward_slashes(program), forward_slashes(outputs)], env=env)
    made = len(glob.glob(os.path.join(outputs, "*.txt")))
    wall_text = file_bytes(os.path.join(outputs, "wall.txt"))
    wall = last_line(wall_text.decode("utf-8", "replace"), "highest origin") if wall_text else "no wall output"
    if not args.baseline:
        results.record(name, made > 0, "%d outputs in %s (no --baseline); wall: %s" % (made, outputs, wall))
        return
    baseline = os.path.join(args.baseline, "bench_" + label)
    if not glob.glob(os.path.join(baseline, "*.txt")):
        results.record(name, False, "no outputs in %s; wall: %s" % (baseline, wall))
        return
    same, different = compare_folders(outputs, baseline)
    which = " (" + ", ".join(different) + ")" if different else ""
    results.record(name, made > 0 and not different,
                   "%d identical, %d different%s; wall: %s" % (same, len(different), which, wall))


def check_bench(args, out, results):
    if not args.root:
        results.skip("bench", "no rFactor 1 installation (RFACTOR_ROOT or --root)")
        return
    shell = posix_shell()
    if not shell:
        results.skip("bench", "no bash (on Windows, Git for Windows' bash)")
        return
    if not zig_available():
        results.skip("bench", "no zig cc (pip install ziglang==0.16.0)")
        return
    bench_one("float", [], args, out, shell, results)
    bench_one("pc", ["-D" + name for name in pc_definitions()], args, out, shell, results)


def smoke_run(name, program, words, workers, args, out):
    """One headless run of rfpc.exe through tools/smoke.py; the path of its log, None when it gave none."""
    log_path = os.path.join(out, name + ".txt")
    if os.path.exists(log_path):
        os.remove(log_path)
    command = [sys.executable, "-I", tool("smoke.py"), "--exe", program, "--root", args.root, "--words", words,
               "--workers", str(workers), "--run", os.path.join(out, name + "_run"), "--log", log_path]
    if args.userdata:
        command += ["--userdata", args.userdata]
    code, output = run(command, os.path.join(out, name + ".out"))
    return log_path if code == 0 and os.path.isfile(log_path) else None


def same_sim_lines(log_a, log_b):
    """tools/simlog_diff.py's verdict on two logs: (identical, its words)."""
    code, output = run([sys.executable, "-I", tool("simlog_diff.py"), log_a, log_b])
    return code == 0, " ".join(line.strip() for line in output.splitlines()[-3:])


def smoke_verdict(name, log_path, args, results, extra=""):
    """A smoke's digest, compared with the baseline's log of the same name when there is one."""
    digest, count = sim_lines_digest(log_path)
    detail = "sim lines %s (%d)%s" % (digest, count, extra)
    if not args.baseline:
        results.record(name, True, detail + " (no --baseline to compare with)")
        return
    baseline_log = os.path.join(args.baseline, os.path.basename(log_path))
    if not os.path.isfile(baseline_log):
        results.record(name, False, detail + "; no %s in the baseline" % os.path.basename(log_path))
        return
    identical, words = same_sim_lines(baseline_log, log_path)
    results.record(name, identical, detail + ("; as the baseline" if identical else "; not as the baseline: " + words))


def check_smoke(args, out, results):
    if not WINDOWS:
        results.skip("smoke", "rfpc.exe runs on Windows")
        return
    if not args.root:
        results.skip("smoke", "no rFactor 1 installation (RFACTOR_ROOT or --root)")
        return
    program = os.path.join(ROOT, "dist", "rfpc", "rfpc.exe")
    if not os.path.isfile(program):
        results.skip("smoke", "no dist/rfpc/rfpc.exe (the PC build makes it)")
        return
    logs = []
    for workers in SMOKE_WORKERS:
        log_path = smoke_run("smoke_w%d" % workers, program, SMOKE_WORDS, workers, args, out)
        if not log_path:
            results.record("smoke", False, "the run with %d workers gave no log (%s)" % (workers, out))
            return
        logs.append(log_path)
    identical, words = same_sim_lines(logs[0], logs[1])
    if not identical:
        results.record("smoke", False, "0 and 2 workers differ: " + words)
        return
    smoke_verdict("smoke", logs[0], args, results, ", 0 and 2 workers identical")
    rain_log = smoke_run("smoke_rain", program, SMOKE_WORDS + RAIN_WORDS, 0, args, out)
    if not rain_log:
        results.record("smoke rain", False, "the run gave no log (%s)" % out)
        return
    smoke_verdict("smoke rain", rain_log, args, results)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", default=os.path.join(ROOT, "build", "check_all"))
    parser.add_argument("--baseline", default="")
    parser.add_argument("--root", default=os.environ.get("RFACTOR_ROOT", ""))
    parser.add_argument("--userdata", default="")
    parser.add_argument("--zlib", default="")
    parser.add_argument("--base", default="")
    parser.add_argument("--no-build", action="store_true")
    args = parser.parse_args(argv[1:])
    if args.baseline and not os.path.isdir(args.baseline):
        print("check_all: no folder %s (--baseline: the --out folder of a run on main)" % args.baseline)
        return 2
    if args.root and not os.path.isdir(os.path.join(args.root, "GameData")):
        print("check_all: %s holds no GameData (--root or RFACTOR_ROOT: an rFactor 1 installation)" % args.root)
        return 2
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    results = Results()
    check_builds(args, out, results)
    check_code(args, results)
    check_documents(results)
    check_translations(out, results)
    check_bench(args, out, results)
    check_smoke(args, out, results)
    results.print_summary()
    return 1 if results.failed() else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
