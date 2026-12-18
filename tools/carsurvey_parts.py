# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""What became of the cars' race model meshes in one or two runs of the port tool "carsurvey"
(game/apps_surveys.c apps_car_survey, its "parts:" lines: spin.h SpinPartSurvey).

    python -I tools/carsurvey_parts.py <carsurvey.txt> [<after/carsurvey.txt>] [--examples N]

For each series (the "[series]" of each car's block), the cars and, for each cause of a mesh the GEN asks that is not
drawn, how many of its cars have it (in the second run too, with two runs):
  - no_mesh: a line holding "MeshFile=" that loads no mesh by the game's key rule (a token written before the key);
  - off_line: a mesh not drawn by the Render= or Visible= of its own line;
  - off_inst: a mesh not drawn by its instance's Render=;
  - missing: a mesh found nowhere in the GEN's window; refused: found, not read as a GMT;
  - empty: a mesh or a part without a triangle; absent: a SearchPath or MASFile line that found nothing;
  - lod_none: a part outside its LOD at 5 m with no level of its instance drawn there;
  - lod_never: a part whose LODOut is not past its LODIn, which the game's LOD draws at no distance (a mod's meshes
    made for a third-party plugin, as compound tyres at LODIn 10000);
  - cmp_other: with the port's choice ~Compound Tyre Meshes, a compound tyre of a compound other than the first,
    the one the census mounts (the first compound's tyre is drawn in its range);
  - no_model: no race model loaded.
Then, with two runs, the cars whose counts changed (the first N of each series), with their counts before and after.
"""
import argparse
import collections
import sys

CAUSES = ("no_mesh", "off_line", "off_inst", "missing", "refused", "empty", "absent", "lod_none", "lod_never",
          "cmp_other")


def parse(path):
    """The cars of a carsurvey.txt: {(series, VEH): {"series", "veh", counts..., "no_model"}}, in file order."""
    cars = collections.OrderedDict()
    car = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            line = raw.rstrip("\r\n")
            if line.startswith("car ") and " [" in line:
                head = line.split(" ", 2)[2]
                series, _, veh = head[1:].partition("] ")
                car = {"series": series, "veh": veh, "no_model": 0}
                cars[(series, veh)] = car
            elif line.startswith("totals:") or line.startswith("parts totals:"):
                car = None
            elif car is not None and line.startswith("  parts: meshes="):
                for word in line[len("  parts: "):].split():
                    key, _, value = word.partition("=")
                    car[key] = int(value)
            elif car is not None and line.startswith("  summary:") and "model NOT LOADED" in line:
                car["no_model"] = 1
    return cars


def has(car, cause):
    if car is None:
        return False
    if cause == "no_model":
        return car.get("no_model", 0) > 0
    return car.get(cause, 0) > 0


def table(runs, names):
    series = collections.OrderedDict()
    for cars in runs:
        for car in cars.values():
            series.setdefault(car["series"], None)
    causes = CAUSES + ("no_model",)
    print("series | cars | " + " | ".join(causes))
    for s in series:
        cells = []
        counts = [sum(1 for c in cars.values() if c["series"] == s) for cars in runs]
        cells.append(" -> ".join(str(n) for n in counts) if len(set(counts)) > 1 else str(counts[0]))
        for cause in causes:
            n = [sum(1 for c in cars.values() if c["series"] == s and has(c, cause)) for cars in runs]
            cells.append(" -> ".join(str(k) for k in n) if len(runs) > 1 else str(n[0]))
        print("%s | %s" % (s, " | ".join(cells)))
    totals = []
    for cause in causes:
        n = [sum(1 for c in cars.values() if has(c, cause)) for cars in runs]
        totals.append(" -> ".join(str(k) for k in n) if len(runs) > 1 else str(n[0]))
    print("all | %s | %s" % (" -> ".join(str(len(cars)) for cars in runs), " | ".join(totals)))


def changes(before, after, examples):
    keys = ("meshes", "parts", "drawn") + CAUSES
    by_series = collections.OrderedDict()
    for key, car in after.items():
        old = before.get(key)
        if old is None:
            by_series.setdefault(car["series"], []).append((car["veh"], "not in the first run"))
            continue
        diff = ["%s %d -> %d" % (k, old.get(k, 0), car.get(k, 0)) for k in keys if old.get(k, 0) != car.get(k, 0)]
        if old.get("no_model") != car.get("no_model"):
            was, now = ("no" if c.get("no_model") else "yes" for c in (old, car))
            diff.append("model %s -> %s" % (was, now))
        if diff:
            by_series.setdefault(car["series"], []).append((car["veh"], ", ".join(diff)))
    for key, car in before.items():
        if key not in after:
            by_series.setdefault(car["series"], []).append((car["veh"], "not in the second run"))
    print()
    print("cars whose counts changed: %d" % sum(len(v) for v in by_series.values()))
    for s, items in by_series.items():
        print("  %s: %d cars" % (s, len(items)))
        for veh, what in items[:examples]:
            print("    %s: %s" % (veh, what))
        if len(items) > examples:
            print("    ... %d more" % (len(items) - examples))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("first")
    ap.add_argument("second", nargs="?")
    ap.add_argument("--examples", type=int, default=10)
    args = ap.parse_args()
    runs = [parse(args.first)]
    if args.second:
        runs.append(parse(args.second))
    if not runs[0]:
        print("no car in %s" % args.first)
        return 1
    table(runs, [args.first, args.second])
    if args.second:
        changes(runs[0], runs[1], args.examples)
    return 0


if __name__ == "__main__":
    sys.exit(main())
