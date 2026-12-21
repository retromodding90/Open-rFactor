# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""The Vita manual's files: docs/PORTING.md and its parts in docs/porting/, one text cut where its chapters are.

    python -I tools/manual_parts.py --check        the files joined and cut again give the same files (exit 1 when not)
    python -I tools/manual_parts.py --join OUT     the manual as the one file it was before the cut (21 December 2026),
                                                   without the lines the cut adds
    python -I tools/manual_parts.py --split IN     the manual's files written from a manual in one file

Why: in one file the manual was over 4 MiB, the largest text tools/make_public_release.py takes. Its headings did not
change: a reference to a heading of the manual (tools/doc_refs.py) leads to it in whichever file it is, and the site's
count of the manual's sections reads every file.

A branch made before the cut that changes docs/PORTING.md: --join the files of the branch it is merged into, merge that
text with the branch's docs/PORTING.md and their common ancestor's (git merge-file), then --split the result.

The cut: each file is the text between two of the headings below (in the order of the text), the parts' files in
docs/porting/ in their names' order. The lines the cut adds (the list of the files, a part's title, the pointer where
chapter 11 was) stand between the markers "manual-parts: begin" and "manual-parts: end" (HTML comments, unseen once
the Markdown is shown) and a blank line; --join takes them out. A part is one folder down: its Markdown links to
other files (MODS.md) start with one more "../", which --join takes off. Every file is written in UTF-8 with CRLF line
ends, as the manual (read with either line end: a checkout may have turned them into LF).
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAIN = "docs/PORTING.md"
BEGIN, END = "<!-- manual-parts: begin -->", "<!-- manual-parts: end -->"
# A Markdown link to another file, at the start of its target: a path of the characters of a file's name (a formula's
# "[0; 1](0.45·w)" is not one), neither an address, an anchor nor a path from the root.
FILE_LINK = re.compile(r"\]\((?![A-Za-z][A-Za-z0-9+.-]*:|#|/)(?=[A-Za-z0-9_.%~+-][A-Za-z0-9_./#%~+=&-]*\))")
UP_LINK = re.compile(r"\]\(\.\./(?=[A-Za-z0-9_./#%~+=&-]*\))")

# The manual's text in order: (the line that starts the piece, or None for the text's first line; its file).
PIECES = (
    (None, MAIN),
    ("## 11. rFactor behaviours already checked and implemented", "docs/porting/11-1_cars_tracks_controls.md"),
    ("### Number of opponents (the game's rule)", "docs/porting/11-2_race_ai_damage.md"),
    ("### Curved ground (the game's rule)", "docs/porting/11-3_picture_sound_rules.md"),
    ("## 12. Cameras and sessions", MAIN),
    ("## PC finishing touches (work item 15)", "docs/porting/port-1_crew_sky_rain_lights.md"),
    ("## Mod archives (port choice)", "docs/porting/port-2_mods_online_scenes.md"),
)

# Each part's title and what it holds, also its line in the list of the files.
PARTS = {
    "docs/porting/11-1_cars_tracks_controls.md": (
        "chapter 11, first part: the car, the tracks, the machine and the controls",
        "the garage and the car's files, the car models and the menus' skins, the catalogue, the tracks and their "
        "shaders, the optimisations of the loads, the simulation and the drawing, the memory, the commands, the force "
        "feedback, the display and the menus' mouse"),
    "docs/porting/11-2_race_ai_damage.md": (
        "chapter 11, second part: the race, the AI and the damage",
        "the opponents, the garages and the grid, the replacements, the contact between cars, the detached parts and "
        "the deformation, the player's physics, the AI in the sessions, the pits, the formation and behind the safety "
        "car, the player's car under the AI against the real game"),
    "docs/porting/11-3_picture_sound_rules.md": (
        "chapter 11, third part: the picture, the sound, the cockpit, the rules and the menus",
        "the curved ground, the headlights, the shadows, the mods' shaders, the sound, the mirrors, the sky, the "
        "materials and textures, the cockpit's instruments, the AI's blocks, the flags, the race's rules, the pits, "
        "the language, the HUD, the menus, the championship and the physics' state"),
    "docs/porting/port-1_crew_sky_rain_lights.md": (
        "the port's own functions, first part: the crew, the sky, the rain and the lights",
        "the PC's finishing touches, the animated pit crew, the dynamic sky, its shadows and effects, the rain on the "
        "track and on the cars, the wiper tool, the Car Tool, the headlights' beams and the lit instruments"),
    "docs/porting/port-2_mods_online_scenes.md": (
        "the port's own functions, second part: the mods, the multiplayer and the large scenes",
        "the mods' archives and folders, the showroom, the menu themes, the HUD widgets, the change of series, the "
        "multiplayer, the pad's steering, the rFm and the career, the AI's plugin point, the large scenes and the "
        "track animations"),
}


def link(path):
    """A part's path as a link from docs/PORTING.md."""
    return "[`%s`](%s)" % (path, os.path.relpath(path, os.path.dirname(MAIN)).replace(os.sep, "/"))


def block(lines):
    return [BEGIN] + lines + [END, ""]


def files_list():
    out = ["**The manual's files** (21 December 2026). This manual is one text in six files, cut where its chapters "
           "are: in one file it was over 4 MiB, the largest text the public release takes. A reference to one of its "
           "headings (`PORTING`, then the heading's title in quotes; `PORTING §N` for a chapter) leads to it in "
           "whichever file it is (`tools/doc_refs.py` reads them all); `tools/manual_parts.py` says how to merge a "
           "branch made before the cut.",
           "",
           "| File | What it holds |",
           "|---|---|",
           "| `%s` (this one) | chapters 1 to 10 and 12 to 17: the project, its rules, the build and the tests, the "
           "method, the modules, the formats, the cameras and the sessions, the state, how to go on |" % MAIN]
    for path, (title, holds) in PARTS.items():
        out.append("| %s | %s: %s |" % (link(path), title[0].upper() + title[1:].split(":")[0], holds))
    return block(out)


def chapter_11_pointer():
    paths = list(PARTS)
    return block(["**Chapter 11**, the rFactor behaviours already checked and implemented, is in three files: "
                  "%s, %s and %s; after chapter 17, the port's own functions are in %s and %s."
                  % tuple(link(p) for p in paths)])


def part_header(path):
    title, holds = PARTS[path]
    return block(["# rFactor Vita porting manual (rfvita), %s" % title,
                  "",
                  "A part of the manual `%s`, whose first lines list its files. It holds %s. A reference to a "
                  "heading of the manual leads to it in whichever file it is." % (MAIN, holds),
                  "",
                  "---",
                  ""])


def split(text):
    """The manual's files (path -> list of lines) from the manual in one text."""
    lines = lines_of(text)
    if any(line == BEGIN for line in lines):
        sys.exit("manual_parts: this text is already cut (its lines hold %s)" % BEGIN)
    starts = [0]
    for head, _ in PIECES[1:]:
        at = next((i for i in range(starts[-1] + 1, len(lines)) if lines[i].startswith(head)), None)
        if at is None:
            sys.exit("manual_parts: no line starting with \"%s\" after line %d" % (head, starts[-1] + 1))
        starts.append(at)
    starts.append(len(lines))
    out = {}
    for k, (_, path) in enumerate(PIECES):
        piece = lines[starts[k]:starts[k + 1]]
        if path == MAIN and k == 0:
            # the list of the files before the first rule (---) under the title; the pointer at chapter 11's place
            rule = piece.index("---")
            piece = piece[:rule] + files_list() + piece[rule:] + chapter_11_pointer()
        elif path != MAIN:
            piece = part_header(path) + [FILE_LINK.sub("](../", line) for line in piece]
        out.setdefault(path, []).extend(piece)
    return out


def join(files):
    """The manual in one text from its files (path -> list of lines), the cut's own lines left out."""
    def plain(lines):
        out, inside, skip_blank = [], False, False
        for line in lines:
            if skip_blank:
                skip_blank = False
                if line == "":
                    continue
            if line == BEGIN:
                inside = True
            elif line == END:
                inside, skip_blank = False, True
            elif not inside:
                out.append(line)
        return out

    def part(path):
        return [UP_LINK.sub("](", line) for line in plain(files[path])]

    main = plain(files[MAIN])
    at12 = next(i for i, line in enumerate(main) if line.startswith(PIECES[4][0]))
    text = main[:at12]
    for _, path in PIECES[1:4]:
        text += part(path)
    text += main[at12:]
    for _, path in PIECES[5:]:
        text += part(path)
    return "\r\n".join(text)


def lines_of(text):
    return text.replace("\r\n", "\n").split("\n")


def read_files(root):
    out = {}
    for path in [MAIN] + list(PARTS):
        with open(os.path.join(root, path), "rb") as f:
            out[path] = lines_of(f.read().decode("utf-8"))
    return out


def write_files(root, files):
    for path, lines in files.items():
        full = os.path.join(root, path)
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as f:
            f.write("\r\n".join(lines).encode("utf-8"))


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--repo", default=ROOT)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--check", action="store_true")
    g.add_argument("--join", metavar="OUT")
    g.add_argument("--split", metavar="IN")
    a = ap.parse_args(argv)
    if a.split:
        with open(a.split, "rb") as f:
            files = split(f.read().decode("utf-8"))
        write_files(a.repo, files)
        print("manual_parts: %d files written" % len(files))
        return 0
    files = read_files(a.repo)
    whole = join(files)
    if a.join:
        with open(a.join, "wb") as f:
            f.write(whole.encode("utf-8"))
        print("manual_parts: %s, %d lines" % (a.join, whole.count("\r\n") + 1))
        return 0
    again = split(whole)
    bad = [p for p in files if again.get(p) != files[p]]
    for p in bad:
        print("manual_parts: %s is not where the cut puts it (join, then --split)" % p)
    print("manual_parts: %d files, %s" % (len(files), "as cut" if not bad else "%d not as cut" % len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
