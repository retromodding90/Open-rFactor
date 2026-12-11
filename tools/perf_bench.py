# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The bench of the drawing's cost: fixed scenes run in a window, the graphics card's time by pass, the longest frames.

    python -I tools/perf_bench.py --exe <a copy of rfpc.exe> --userdata <frozen UserData> --out <folder> [options]
    python -I tools/perf_bench.py --out <folder> --again --model

Each run is one race (at Brianza_JR by default) on a fresh copy of the profile (its caches empty: a first visit for the port), the
player's car driven by the test pilot (mppilot) among the series' AI cars, its simulation stepped 1/60 s a frame
(steps=1: every run shows the same frames), three views in turn (camseq): the cockpit, the TV cockpit, then the
trackside cameras, which follow the car closely among the others and their spray (the monsoon's: the session's weather 3,
Monsoon, the rain at 0.80; --opponents 21 a full field, --rfm SRGrandPrix05.rfm --veh ble_01.veh a field of four
cars, each with its own sounds). A "perf span" line is taken for each
view (perfspan, the zones of every frame: ZoneEveryFrame=1) and the run ends after the last (perfquit). The window stays
at 1,280 x 720 at most; the definitions measured are drawn larger than it by rfpc's RenderScale (1.5: 1,920 x 1,080, 2:
2,560 x 1,440, 3: 3,840 x 2,160), the screen's anti-aliasing by FSAA (0, 4, 8 samples). The run's sound stays at
TestVolume 2 %, its loop never sleeps without the focus (the profile's copy: Inactive Sleep Time -1), and a session is
not paused without it (NoFocusPause).

Options:
  --root DIR        the rFactor 1 installation (read only; default RFACTOR_ROOT)
  --userdata DIR    the frozen UserData copied into each run (never the player's own)
  --out DIR         the runs' folders, results.json and table.txt
  --scenes LIST     dry, rain, night, monsoon (default dry, rain, night)
  --opponents N     the AI cars (default the profile's: 9); 21 is OWChallenge06's full field
  --rfm FILE        the series (default OWChallenge06.rfm); --veh FILE the player's car in it (SRGrandPrix05.rfm with
                    ble_01.veh: Hammer, Howston, Rhez and ZR, four banks of sounds)
  --track NAME      the track (default Brianza_JR; a layout's folder as C1/C1/)
  --pilot P         the test pilot's pace in % (mppilot, default 90; 0 none)
  --camseq LIST     the views' changes on the session's clock (default 12:0,40:1,60:4: 0 cockpit, 1 TV cockpit, 4
                    trackside)
  --spans LIST      the spans measured, t0-t1:view (default 25-38:cockpit,45-58:tv,65-80:trackside); --shots then takes
                    its pictures at each span's middle
  --aidrive         the game's own AI drives the player's car (the profile's copy: AI Controls Driver 1), no pilot
  --pack            the author's scene behind the cars in their spray (8 December 2026): --aidrive, the views from the
                    green (camseq 11:0,24:1,36:4) and their spans 13-23, 25-35, 37-47 s unless --spans gives others; with
                    --rfm VLM_PTC.rfm --veh LM1983_JollyClub63.veh --track Barcelona_GP --scenes monsoon, his series
  --scales LIST     RenderScale values (default 1.5,2,3), times the window's pixels
  --window WxH      the window's size (default 1280x720, at most 1280 x 720): 1280x536 at RenderScale 2.6875 draws
                    3,440 x 1,440, an ultrawide screen
  --fsaa LIST       samples: 0, 4, 8 (default 0,4,8)
  --opt NAME=V      a port choice for the runs (repeatable; "opt=" test word: Sky_Cloud_Steps=32)
  --ini NAME=V      an rfpc.ini option for the runs (repeatable; PipelineLog=1: the pipelines a draw made, logged)
  --shots           a picture in each view at the same frame of every run (test word shotat), copied to <out>/shots
                    as PNG (the profile's copy: Screenshot File Type 3), so that two runs compare pixel by pixel
  --affinity HEX    the processors the runs may use (a mask: 0xF0000 is four E-cores of an i9-13900K's 32 threads);
                    the CPU's time a frame is then the column to read
  --cold            ColdShaders=1: the driver's shader cache bypassed too (a first visit's pipelines, compiled anew)
  --label NAME      the name of this bench in table.txt (a branch, "before", "after")
  --timeout S       the longest run (default 600 s)
  --again           no run: the table of the folder's results.json written again (with --model: its predictions)
  --model           the predictions of tools/perf_model.py after the measures (an RTX 5070 at 4K, the smallest
                    Vulkan 1.3 iGPU at 1,080p): predictions, never measures

The table gives, per run and view: the frames a second, the frame's time, the processor's (the frame less its wait for
the card), the card's time and its passes (PC manual "The measure of the passes"); then the longest frame of the
driving (every "perf drive" block, the first visit's pipelines included), the frames above 50 ms of the race (the
log's "perf long" lines), the pipelines made by the draws, the loads (the track's, the cars' models) and the sounds
read during the race (a bank read after the session's load).
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time

TRACK_WORDS = "race drive log steps=1 nopad"
# the views (camseq's numbers: 0 cockpit, 1 TV cockpit, 4 trackside) and the spans measured, on the session's clock
CAMSEQ = "12:0,40:1,60:4"
SPANS = "25-38:cockpit,45-58:tv,65-80:trackside"
# the pictures of --shots: (view, the session's clock); with other --spans, each span's middle
SHOTS = [("cockpit", 30.0), ("tv", 50.0), ("trackside", 72.0)]
# --pack: the author's scene of 8 December 2026, behind the cars in their spray: the player starts last on the grid
# and the AI drives his car (the profile's AI Controls Driver: the game's own AI at the wheel, --aidrive), so it keeps
# up with the field; the cockpit from the green, the TV cockpit, then the trackside cameras, each span while the field
# is still about the car (C1_outer: the green at about 11 s)
PACK_CAMSEQ = "11:0,24:1,36:4"
PACK_SPANS = "13-23:cockpit,25-35:tv,37-47:trackside"
# (wseed: the weather's and the sky's seed, the same clouds in every run)
SCENES = {
    "dry": "weather=0 wseed=3",
    "rain": "wsteps=0.88 wseed=7",
    "night": "weather=0 starttime=1320 wseed=3",
    "monsoon": "weather=3 wseed=7",
}
FSAA_KEY = {0: 0, 2: 2, 4: 4, 8: 35}

# the fields of a "perf span" line (main_perf.c perf_zones_text), in its order: name, pattern
NUM = r"(-?[\d.]+)"
FIELDS = [
    ("frames", r"s: (\d+) frames"),
    ("frame", r"a frame " + NUM + " ms"),
    ("wait", r"the processor's wait for the card " + NUM),
    ("gpu", r"the graphics card " + NUM + " ms"),
    ("sun", r"sun shadows " + NUM),
    ("main", r"the main view " + NUM),
    ("prepass", r"its depth prepass " + NUM),
    ("ao", r"its ambient occlusion " + NUM),
    ("scene", r"its opaque scene " + NUM),
    ("cars", r"its cars " + NUM),
    ("blended", r"its blended " + NUM),
    ("veil", r"the splashes' veil " + NUM),
    ("splash", r"the splashes " + NUM),
    ("spray", r"the spray " + NUM),
    ("streaks", r"the rain's streaks " + NUM),
    ("drips", r"the drips " + NUM),
    ("beams", r"its headlights' beams " + NUM),
    ("view_other", r"its other draws " + NUM),
    ("sky", r"sky and clouds " + NUM),
    ("mirror", r"rear view " + NUM),
    ("refl", r"reflections " + NUM),
    ("tone", r"the tone curve " + NUM),
    ("rainmaps", r"the rain's maps " + NUM),
    ("air", r"the air " + NUM),
    ("exposure", r"the exposure's measure " + NUM),
    ("bloom", r"the bloom and glare " + NUM),
    ("copies", r"the beams in the air and the copies " + NUM),
    ("hud", r"the interface " + NUM),
    ("rest", r"the rest " + NUM),
]
# the columns of the table (the card's passes; "main" holds prepass .. view_other)
COLUMNS = ["gpu", "sun", "main", "prepass", "ao", "scene", "cars", "blended", "veil", "splash", "spray", "streaks",
           "drips", "beams", "sky", "mirror", "refl", "tone", "rainmaps", "air", "exposure", "bloom", "copies", "hud",
           "rest"]


def parse_span(line):
    out = {}
    for name, pat in FIELDS:
        m = re.search(pat, line)
        if m:
            out[name] = float(m.group(1))
    return out


def parse_log(path):
    """The spans, the longest driving frame of every block, the pipelines' line, the views met."""
    spans, longest, pipes, cams = [], [], "", []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("perf span "):
                m = re.match(r"perf span ([\d.]+)-([\d.]+) s", line)
                d = parse_span(line)
                d["t0"], d["t1"] = float(m.group(1)), float(m.group(2))
                spans.append(d)
            elif line.startswith("perf drive:"):
                m = re.search(r"a frame [\d.]+ ms \(longest ([\d.]+)\)", line)
                if m:
                    longest.append(float(m.group(1)))
            elif line.startswith("prof vk: pipelines:"):
                pipes = line.strip()[len("prof vk: "):]
            elif line.startswith("camseq: view"):
                cams.append(line.strip())
    return spans, longest, pipes, cams


def parse_loads(path):
    """The loads' figures: the track's loading (ms), the cars' models (ms, every load's), the sounds' banks read and
    when (the session's load or the race), the frames above 50 ms of the race ("perf long" lines)."""
    out = {"track_ms": None, "cars_ms": None, "banks_load": 0, "banks_race": 0, "long": []}
    driving = False
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.search(r"loading (\d+) ms \(screen/scn", line)
            if m and out["track_ms"] is None:
                out["track_ms"] = int(m.group(1))
            m = re.match(r"texture cache: (\d+) car models loaded in (\d+) ms", line)
            if m:
                # every load's line added up: the field's, then a race's safety car loaded with its own field
                out["cars_ms"] = (out["cars_ms"] or 0) + int(m.group(2))
            if line.startswith("perf drive:") or line.startswith("perf span ") or line.startswith("perf monitor:"):
                driving = True
            if re.match(r"sound: (opponent bank|inside sounds|outside sounds) .*samples loaded", line):
                out["banks_race" if driving else "banks_load"] += 1
            m = re.match(r"perf long: .*?([\d.]+) ms", line)
            if m:
                out["long"].append(float(m.group(1)))
    return out


def profile_copy(src, dst, png=False, aidrive=False):
    """The frozen profile copied; in the copy's PLR files the loop never sleeps without the focus (with png, its
    pictures are PNG: compared pixel by pixel; with aidrive, the AI drives the player's car: AI Controls Driver 1)."""
    shutil.copytree(src, dst)
    for base, _dirs, files in os.walk(dst):
        for name in files:
            if name.lower().endswith(".plr"):
                p = os.path.join(base, name)
                with open(p, encoding="latin-1") as f:
                    text = f.read()
                text = re.sub(r'Inactive Sleep Time="[-\d]+"', 'Inactive Sleep Time="-1"', text)
                if png:
                    text = re.sub(r'Screenshot File Type="\d+"', 'Screenshot File Type="3"', text)
                if aidrive:
                    text = re.sub(r'AI Controls Driver="\d+"', 'AI Controls Driver="1"', text)
                with open(p, "w", encoding="latin-1", newline="") as f:
                    f.write(text)


def spans_of(a):
    """The spans measured: [(t0, t1, view)] from --spans ("25-38:cockpit,...")."""
    out = []
    for item in a.spans.split(","):
        times, _, view = item.partition(":")
        t0, _, t1 = times.partition("-")
        out.append((float(t0), float(t1), view or "span%d" % len(out)))
    return out


def shots_of(a):
    """The pictures' instants: the bench's own with its default spans, else each span's middle."""
    if a.spans == SPANS:
        return SHOTS
    return [(view, round((t0 + t1) / 2.0)) for t0, t1, view in spans_of(a)]


def shots_copy(a, run, dst, prefix):
    """The run's pictures (UserData/ScreenShots, in the order taken) copied as <prefix>_<view>.<ext>."""
    src = os.path.join(run, "UserData", "ScreenShots")
    if not os.path.isdir(src):
        return
    os.makedirs(dst, exist_ok=True)
    names = sorted(os.listdir(src), key=lambda n: os.path.getmtime(os.path.join(src, n)))
    for (view, _t), n in zip(shots_of(a), names):
        shutil.copyfile(os.path.join(src, n), os.path.join(dst, "%s_%s%s" % (prefix, view, os.path.splitext(n)[1])))


def run_one(a, scene, scale, fsaa, out_dir):
    name = "%s_s%g_fsaa%d" % (scene, scale, fsaa)
    run = os.path.abspath(os.path.join(out_dir, "run_" + name))
    if os.path.isdir(run):
        shutil.rmtree(run)
    os.makedirs(run)
    profile_copy(a.userdata, os.path.join(run, "UserData"), a.shots, a.aidrive)
    spans = "perfspan=" + ",".join("%g,%g" % (s[0], s[1]) for s in spans_of(a))
    field = (["track=" + a.track] + ["mppilot=%g" % a.pilot] * (a.pilot > 0 and not a.aidrive) + ["rfm=" + a.rfm] +
             ["veh=" + a.veh] * bool(a.veh) + ["opponents=%d" % a.opponents] * (a.opponents >= 0))
    words = " ".join([TRACK_WORDS] + field + [SCENES[scene], "camseq=" + a.camseq, spans, "perfquit"] +
                     ["shotat=" + ",".join("%g" % s[1] for s in shots_of(a))] * bool(a.shots) +
                     ["opt=" + o for o in a.opt])
    with open(os.path.join(run, "autotest.txt"), "w", newline="\n") as f:
        f.write(words + "\n")
    cmd = [os.path.abspath(a.exe), "--run", run, "--Width", str(a.width), "--Height", str(a.height), "--Fullscreen", "0",
           "--FSAA", str(FSAA_KEY[fsaa]), "--RenderScale", "%g" % scale, "--ZoneEveryFrame", "1", "--NoFocusPause", "1",
           "--TestVolume", "2", "--QuitAfter", "400000"]
    if a.root:
        cmd += ["--root", os.path.abspath(a.root)]
    if a.cold:
        cmd += ["--ColdShaders", "1"]
    for o in a.ini:
        key, _, value = o.partition("=")
        cmd += ["--" + key, value]
    if a.affinity:
        # started through cmd's "start /affinity": the process runs on those processors from its first instruction
        cmd = ["cmd", "/c", "start", "/wait", "/b", "/affinity", a.affinity.replace("0x", "")] + cmd
    t0 = time.time()
    try:
        code = subprocess.call(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=a.timeout)
    except subprocess.TimeoutExpired:
        code = -1
    try:
        os.remove(os.path.join(run, "autotest.txt"))
    except OSError:
        pass
    log = os.path.join(run, "log.txt")
    res = {"name": name, "scene": scene, "scale": scale, "fsaa": fsaa, "code": code,
           "seconds": round(time.time() - t0, 1), "views": {}}
    if not os.path.isfile(log):
        return res
    if a.shots:
        shots_copy(a, run, os.path.join(out_dir, "shots"), "%s_%s" % (a.label, name))
    spans, longest, pipes, cams = parse_log(log)
    for (t0s, t1s, view) in spans_of(a):
        for d in spans:
            if abs(d["t0"] - t0s) < 0.01 and abs(d["t1"] - t1s) < 0.01:
                res["views"][view] = d
    res["loads"] = parse_loads(log)
    res["longest"] = max(longest) if longest else None
    res["longest_blocks"] = longest
    res["pipelines"] = pipes
    res["cams"] = cams
    return res


def fmt_row(label, d, cols):
    frame = d.get("frame", 0.0)
    head = "%-24s %6.1f %6.2f %6.2f | " % (label, 1000.0 / frame if frame else 0.0, frame, frame - d.get("wait", 0.0))
    return head + " ".join("%6.2f" % d.get(c, 0.0) for c in cols)


def table(results, label, model, affinity=""):
    lines = ["perf_bench %s: the graphics card's time a frame by pass (ms, the span's mean); RTX 4090 measured" % label,
             "%-24s %6s %6s %6s | " % ("run / view", "fps", "frame", "cpu") + " ".join("%6s" % c[:6] for c in COLUMNS)]
    for r in results:
        for view in r["views"]:
            d = r["views"].get(view)
            if not d:
                continue
            lines.append(fmt_row("%s %s" % (r["name"], view), d, COLUMNS))
        lines.append("  longest driving frame %s ms (blocks: %s); %s" % (
            "%.1f" % r["longest"] if r.get("longest") is not None else "-",
            " ".join("%.0f" % x for x in r.get("longest_blocks", [])), r.get("pipelines", "")))
        ld = r.get("loads")
        if ld:
            lines.append("  loads: the track %s ms, the cars' models %s ms; sound banks read at the load %d, in the race %d; "
                         "frames above 50 ms in the race: %s" % (
                             ld["track_ms"], ld["cars_ms"], ld["banks_load"], ld["banks_race"],
                             " ".join("%.0f" % x for x in ld["long"]) or "none"))
    text = "\n".join(lines) + "\n"
    if model:
        text += "\n" + model.report({"label": label, "affinity": affinity, "runs": results})
    return text


def main(argv):
    p = argparse.ArgumentParser(description="The drawing's bench: the card's time by pass in fixed scenes.")
    p.add_argument("--exe")
    p.add_argument("--root", default=os.environ.get("RFACTOR_ROOT", ""))
    p.add_argument("--userdata")
    p.add_argument("--out", required=True)
    p.add_argument("--scenes", default="dry,rain,night")
    p.add_argument("--opponents", type=int, default=-1)
    p.add_argument("--rfm", default="OWChallenge06.rfm")
    p.add_argument("--track", default="Brianza_JR")
    p.add_argument("--pilot", type=float, default=90.0)
    p.add_argument("--camseq", default=CAMSEQ)
    p.add_argument("--spans", default=SPANS)
    p.add_argument("--pack", action="store_true")
    p.add_argument("--aidrive", action="store_true")
    p.add_argument("--veh", default="")
    p.add_argument("--scales", default="1.5,2,3")
    p.add_argument("--fsaa", default="0,4,8")
    p.add_argument("--window", default="1280x720")
    p.add_argument("--opt", action="append", default=[])
    p.add_argument("--ini", action="append", default=[])
    p.add_argument("--shots", action="store_true")
    p.add_argument("--affinity", default="")
    p.add_argument("--cold", action="store_true")
    p.add_argument("--label", default="bench")
    p.add_argument("--timeout", type=int, default=600)
    p.add_argument("--model", action="store_true")
    p.add_argument("--again", action="store_true")
    a = p.parse_args(argv[1:])
    if a.pack:
        a.camseq, a.aidrive = PACK_CAMSEQ, True
        if a.spans == SPANS:
            a.spans = PACK_SPANS
    a.width, _, height = a.window.partition("x")
    a.width, a.height = int(a.width), int(height or 0)
    if not (0 < a.width <= 1280 and 0 < a.height <= 720):
        p.error("--window: at most 1280 x 720")
    os.makedirs(a.out, exist_ok=True)
    model = None
    if a.model:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import perf_model as model
    results = []
    if a.again:
        # the table written again from the folder's results.json (another label, the model's predictions): no run
        with open(os.path.join(a.out, "results.json")) as f:
            saved = json.load(f)
        results, a.affinity = saved["runs"], saved.get("affinity", "")
    elif not a.exe or not a.userdata:
        p.error("--exe and --userdata are needed for the runs")
    for scene in [] if a.again else a.scenes.split(","):
        for scale in [float(s) for s in a.scales.split(",")]:
            for fsaa in [int(s) for s in a.fsaa.split(",")]:
                r = run_one(a, scene, scale, fsaa, a.out)
                print("perf_bench: %s exit %d, %.0f s, %d views" % (
                    r["name"], r["code"], r["seconds"], len(r["views"])), flush=True)
                results.append(r)
                with open(os.path.join(a.out, "results.json"), "w") as f:
                    saved = {"label": a.label, "affinity": a.affinity, "cold": a.cold, "opt": a.opt, "ini": a.ini,
                             "window": a.window, "runs": results}
                    json.dump(saved, f, indent=1)
    text = table(results, a.label, model, a.affinity)
    with open(os.path.join(a.out, "table.txt"), "w") as f:
        f.write(text)
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
