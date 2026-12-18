# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Measures how readable the project's own code is, and keeps those figures from ever going up.

    python -I tools/code_quality.py               the report: every figure beside its reference, and the worst items
    python -I tools/code_quality.py --check       exit 1 when a figure is above its reference (the CI, check_build.py)
    python -I tools/code_quality.py --check --base REV
                                                  and also when the reference file was loosened since the revision REV
    python -I tools/code_quality.py --list NAME   every item behind one figure (NAME as the report prints it)
    python -I tools/code_quality.py --tighten     write the current figures as the new reference; refused when one of
                                                  them is above the reference (the figures may only go down)

The code it reads: game/ (without game/third_party), platforms/pc/src, platforms/pc/shared, platforms/pc/launcher (C,
Rust, Slint), platforms/vita/src, listserver/ and tools/ (C, Python, PowerShell, shell). A folder or file that is not
there (the public repository has no launcher and no list server) is simply not read.

The figures (docs/CONTRIBUTING.md and the code clean-up's rules):
  big_files          files over 3000 lines (C, Rust and Slint of the program; tools/ has no size limit), except the
                     files a script writes (GENERATED below, each with the reason; the script's --check keeps it up
                     to date)
  long_functions     functions over 150 lines, from the first line of their declaration to their closing brace (C and
                     Rust of the program), except those of EXCEPTIONS below, each with the reason it stays long, and
                     those of the files of GENERATED
  copied_functions   C functions written more than once: two definitions whose code is the same once their own name,
                     their parameters' and their local variables' names are set aside (a copy that only renamed them
                     is still a copy), counted once per group. A body of a single short statement (`return 0;`, the
                     stubs of an interface) only counts when the two functions also have the same name; a body that
                     only sets its parameters aside and gives a constant, only hands its arguments on to another
                     function, or only calls functions of its own file one after the other (is_local_glue), holds no
                     rule and is no copy. The simulation's code that the PC evaluates at the game's 53 bits (after
                     game/simeval.h, and game/simvec.h) is another function than the same text in float when a
                     statement chains two operations: they are compared apart (evaluation_key). The groups of
                     COPY_EXCEPTIONS below are not counted, each with the reason it stays
  near_copies        static C functions written again under the same name in another file with small changes (their
                     code alike at 80 % or more): a variant of one helper, made one or named for what it does apart
  same_name_statics  names of static C functions defined in two files or more, for information: a copy, or a different
                     function that a reader would take for one
  python_copies      Python functions of tools/ written more than once (the same test as copied_functions)
  exe_addresses      the executable's function addresses (sub_ and eight hexadecimal digits at most) in the code;
                     they belong in docs/specs/exe_map.md, the manuals and the specifications, not in the code (those
                     of ADDRESS_EXCEPTIONS below are not counted, each with the reason it stays)
  disassembler_names names a disassembler gives (dword_, byte_, flt_, off_, unk_... with an address, field_ with an
                     offset): each thing has a name that says what it is
  exe_map_names      names of docs/specs/exe_map.md's Port column that the code of their section's files no longer
                     has (comments left out): the map follows each rename and removal, as tools/doc_refs.py does for
                     the manuals
  uncalled_functions public C functions (defined without static in a .c, declared in a .h) that nothing calls: their
                     name is nowhere else in the repository's code (C, Rust, Python, PowerShell, shell, Slint, CMake)
                     than their definition and their prototype (a function reached through a table of names pasted by
                     a macro, GFX_ENTRY's, has no prototype of its own and is not counted); not counted in the public
                     repository, which lacks the closed programs that call some of the engine's functions
  gotos              goto statements that are not a jump to the cleanup at the end of their function (a label at the
                     function's top level, after the goto, with at most CLEANUP_TAIL lines left to the function's end;
                     those of the functions of GOTO_EXCEPTIONS below are not counted, each with the reason they stay)
  long_lines         lines over 120 characters
  missing_headers    code files that do not start, after their SPDX line (and a header's #pragma once), with a few
                     lines saying what the file is for, and those of the project's own licences (MPL-2.0, the
                     launcher's and the site's) without their copyright line right after the SPDX line (NOTICE)

The reference (tools/code_quality_baseline.txt) holds, for each figure, the most it may be. big_files and
long_functions are kept item by item: their sizes, largest first, may only shrink (the n-th largest now is never larger
than the reference's n-th, and there are never more of them; a file split or a function renamed is fine). The others
are counts. --tighten writes the reference again from the current code; the lines of the files that stay out of the
public repository (tools/public_release.txt) are written between the markers tools/make_public_release.py removes.
"""
import argparse
import ast
import difflib
import hashlib
import os
import re
import subprocess
import sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASELINE = os.path.join("tools", "code_quality_baseline.txt")
# The baseline's rows of private files go between the public export's markers (tools/make_public_release.py cuts
# them out). Each is spelled in two pieces, as the export spells its own: whole, it would cut these lines of code too.
PRIVATE_PART_START = "# public-" + "release: private"
PRIVATE_PART_END = "# public-" + "release: end"

# The folders read, and those inside them that are not the project's own code.
PROGRAM_DIRS = ["game", "platforms/pc/src", "platforms/pc/shared", "platforms/pc/launcher", "platforms/vita/src",
                "listserver"]
TOOL_DIRS = ["tools"]
SKIPPED_DIRS = {"third_party", "__pycache__", "target", "node_modules"}

C_EXTENSIONS = (".c", ".h", ".cpp", ".hpp")
CODE_EXTENSIONS = C_EXTENSIONS + (".rs", ".slint", ".py", ".ps1", ".sh")

FILE_LIMIT = 3000
FUNCTION_LIMIT = 150
LINE_LIMIT = 120
# The most lines from a cleanup label to its function's closing brace (the frees, the closes and the return).
CLEANUP_TAIL = 25
# A body of fewer tokens than this (between its braces) is a single short statement: see copied_functions above.
SHORT_BODY_TOKENS = 8
# Two functions of the same name whose code is this much alike are one helper written twice (near_copies).
NEAR_RATIO = 0.8

# The reason musl's functions stay as they are (game/simmath.c's header), for the exceptions below.
MUSL_AS_WRITTEN = ("musl's code, kept as upstream writes it in each of its files (game/simmath.c's header) so that it "
                   "can be compared with musl line by line")

# Functions allowed above FUNCTION_LIMIT: name -> the reason (one sentence: cutting it would make it harder to read).
EXCEPTIONS = {
    "k_rem_pio2_large": MUSL_AS_WRITTEN + ": __rem_pio2_large.c's __rem_pio2_large (game/simmath_trig.c)",
}

# Functions whose gotos are allowed (gotos): (path, name) -> the reason (one sentence).
GOTO_EXCEPTIONS = {
    ("game/simmath_trig.c", "k_rem_pio2_large"): MUSL_AS_WRITTEN + ": __rem_pio2_large.c's goto recompute",
    ("game/simmath_trig.c", "k_rem_pio2"): MUSL_AS_WRITTEN + ": __rem_pio2.c's goto medium",
}

# Files a script writes, out of big_files and long_functions: path -> the script and the reason (one sentence). The
# script is their readable source, and its --check, which tools/check_build.py runs, keeps them what it gives.
GENERATED = {
    "game/mbody_unrolled.c": (
        "tools/gen_mbody_unrolled.py: the multibody solver written out operation by operation for the installed cars' "
        "patterns of rows, as the game does, without loops so that the console's in-order floating-point unit runs the "
        "independent chains side by side"),
}

# Copies allowed (copied_functions): (path, name) of each function of the group -> the reason (one sentence).
COPY_EXCEPTIONS = {
    ("game/simmath_trig.c", "R"): MUSL_AS_WRITTEN + ": asinf.c's and acosf.c's R",
    ("game/simmath.c", "top12"): MUSL_AS_WRITTEN + ": exp.c's and pow.c's top12",
}

# Addresses allowed in the code (exe_addresses): (path, the start of the comment that holds them) -> the reason (one
# sentence). The addresses of that comment, from its start to its end, are not counted. None is left.
ADDRESS_EXCEPTIONS = {}


def excepted_address_spans(rel, text):
    """The spans of text whose addresses ADDRESS_EXCEPTIONS allows: (start, end) of each excepted comment of rel."""
    spans = []
    for (path, start_text), reason in ADDRESS_EXCEPTIONS.items():
        start = text.find(start_text) if path == rel else -1
        if start >= 0:
            spans.append((start, text.find("*/", start)))
    return spans

ORDER = ["big_files", "long_functions", "copied_functions", "near_copies", "same_name_statics", "python_copies",
         "exe_addresses", "disassembler_names", "exe_map_names", "uncalled_functions", "gotos", "long_lines",
         "missing_headers"]
ITEM_FIGURES = ("big_files", "long_functions")

EXE_ADDRESS_RE = re.compile(r"\bsub_[0-9A-Fa-f]{5,8}\b")
# A disassembler's names: a kind and an address (at least five hexadecimal digits, as the executable's addresses are),
# or a structure's field at an offset (field_ then the offset in hexadecimal, digits and capitals, as the disassembler
# writes it).
DISASSEMBLER_RE = re.compile(r"\b(?:dword|word|byte|qword|off|flt|dbl|unk|asc|stru|loc|locret|nullsub|jpt|def)"
                             r"_[0-9A-Fa-f]{5,8}\b|\bfield_[0-9A-F]+\b")
SPDX_RE = re.compile(r"SPDX-License-Identifier")
# The project's own licences, whose files carry the author's copyright line right after their SPDX line (NOTICE).
OWN_LICENCE_RE = re.compile(r"SPDX-License-Identifier: (MPL-2\.0|LicenseRef-Open-rFactor-)")
COPYRIGHT_RE = re.compile(r"Copyright \(c\) \d{4}(-\d{4})? retromodding90\b")
# The map of the game's addresses the port follows: a "## " line names a section's files in code spans, and each row of
# its table starts with the port's name in a code span (an empty first cell continues the row above).
EXE_MAP = "docs/specs/exe_map.md"
EXE_MAP_ROW_RE = re.compile(r"^\| `([^`]+)` \|")


# ---- the files ----

def code_files(root):
    """Every code file read, as (path relative to the root with forward slashes, is a tool's)."""
    found = []
    for top, is_tool in [(d, False) for d in PROGRAM_DIRS] + [(d, True) for d in TOOL_DIRS]:
        base = os.path.join(root, top)
        if not os.path.isdir(base):
            continue
        for folder, subfolders, names in os.walk(base):
            subfolders[:] = sorted(s for s in subfolders if s not in SKIPPED_DIRS)
            for name in sorted(names):
                if name.endswith(CODE_EXTENSIONS):
                    rel = os.path.relpath(os.path.join(folder, name), root).replace("\\", "/")
                    found.append((rel, is_tool))
    return found


def read_text(root, rel):
    with open(os.path.join(root, rel), encoding="utf-8", errors="replace", newline="") as f:
        return f.read().replace("\r\n", "\n").replace("\r", "\n")


def private_paths(root):
    """The paths of tools/public_release.txt: files, and folders ending with a slash."""
    path = os.path.join(root, "tools", "public_release.txt")
    if not os.path.isfile(path):
        return []
    lines = open(path, encoding="utf-8").read().splitlines()
    return [line.strip() for line in lines if line.strip() and not line.startswith("#")]


def is_private(rel, private):
    return any(rel == p or (p.endswith("/") and rel.startswith(p)) for p in private)


# ---- C: tokens ----

C_TOKEN_RE = re.compile(r"""
    (?P<newline>\n)
  | (?P<space>[ \t\f\v]+)
  | (?P<line_comment>//[^\n]*)
  | (?P<block_comment>/\*.*?(?:\*/|\Z))
  | (?P<string>(?:u8|u|U|L)?"(?:\\.|\\\n|[^"\\\n])*")
  | (?P<char>(?:u|U|L)?'(?:\\.|[^'\\\n])*')
  | (?P<number>\.?[0-9](?:[eEpP][+-]|[\w.])*)
  | (?P<name>[A-Za-z_]\w*)
  | (?P<punct>\.\.\.|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|\#\#|.)
""", re.X | re.S)


class Token:
    __slots__ = ("kind", "text", "line")

    def __init__(self, kind, text, line):
        self.kind = kind
        self.text = text
        self.line = line


def c_tokens(text):
    """The tokens of a C file without its comments, and its preprocessor lines apart.

    Returns (tokens, directives): directives are (index of the next token, line, directive word, rest of the line)."""
    tokens, directives = [], []
    line = 1
    line_start = True
    in_directive = False
    directive = []
    for m in C_TOKEN_RE.finditer(text):
        kind = m.lastgroup
        value = m.group(kind)
        if kind == "newline":
            if in_directive and not (directive and directive[-1].text == "\\"):
                in_directive = False
                words = [t.text for t in directive if t.text != "\\"]
                name = words[1] if len(words) > 1 else ""
                directives.append((len(tokens), directive[0].line, name, " ".join(words[2:])))
            line += 1
            line_start = True
            continue
        if kind == "space" or kind == "line_comment":
            continue
        if kind == "block_comment":
            line += value.count("\n")
            continue
        token = Token(kind, value, line)
        line += value.count("\n")
        if in_directive:
            directive.append(token)
            continue
        if line_start and value == "#":
            in_directive = True
            directive = [token]
            line_start = False
            continue
        line_start = False
        tokens.append(token)
    if in_directive:
        words = [t.text for t in directive if t.text != "\\"]
        directives.append((len(tokens), directive[0].line, words[1] if len(words) > 1 else "", ""))
    return tokens, directives


# ---- C: functions ----

class Function:
    __slots__ = ("name", "path", "first_line", "last_line", "is_static", "head", "params", "body", "simulation_eval")

    def __init__(self, name, path, first_line, last_line, is_static, head, params, body, simulation_eval=False):
        self.name = name
        self.path = path
        self.first_line = first_line
        self.last_line = last_line
        self.is_static = is_static
        self.head = head      # the declaration's tokens before the name (return type, static, inline...)
        self.params = params  # the tokens between the parameter list's parentheses
        self.body = body      # the tokens from the opening brace to the closing one, both included
        # defined after game/simeval.h (and before simeval_end.h), or in game/simvec.h: the PC evaluates its float
        # expressions at the game's 53 bits, so it is another function than the same text outside (see evaluation_key)
        self.simulation_eval = simulation_eval

    @property
    def lines(self):
        return self.last_line - self.first_line + 1


ATTRIBUTE_WORDS = {"__attribute__", "__declspec", "__asm__", "asm", "_Alignas", "alignas"}


def skip_group(tokens, i, open_text, close_text):
    """The index just after the group that opens at tokens[i]."""
    depth = 0
    while i < len(tokens):
        if tokens[i].text == open_text:
            depth += 1
        elif tokens[i].text == close_text:
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return i


MACRO_NAME_RE = re.compile(r"^[A-Z][A-Z0-9_]*$")


def without_macro_lines(decl):
    """The declaration without the macros used alone on the lines before it (`READER_END`, `FOO(a, b)` with no
    semicolon after them: they end the code a macro opened, they are not part of this declaration)."""
    while decl and MACRO_NAME_RE.match(decl[0].text):
        end = 1
        if len(decl) > 1 and decl[1].text == "(":
            end = skip_group(decl, 1, "(", ")")
        if end < len(decl) and decl[end].line > decl[end - 1].line:
            decl = decl[end:]
        else:
            break
    return decl


def function_head(decl):
    """For the tokens of a declaration that a brace follows at file scope: (name, index of the name, parameter tokens)
    when they declare a function, else None. A name a macro makes (`ENC(block)`) is given as written."""
    if not decl or decl[0].text in ("typedef", "struct", "union", "enum") and decl[-1].text != ")":
        return None
    # Without the attributes, the declaration must end with the parameter list's closing parenthesis.
    kept = []
    i = 0
    while i < len(decl):
        if decl[i].text in ATTRIBUTE_WORDS and i + 1 < len(decl) and decl[i + 1].text == "(":
            i = skip_group(decl, i + 1, "(", ")")
            continue
        kept.append(decl[i])
        i += 1
    depth = 0
    for t in kept:
        if t.text in ("(", "["):
            depth += 1
        elif t.text in (")", "]"):
            depth -= 1
        elif t.text == "=" and depth == 0:
            return None  # an initializer: a table, a structure
    if not kept or kept[-1].text != ")":
        return None
    # The parameter list: the group the last parenthesis closes; the name is just before it.
    depth = 0
    for open_index in range(len(kept) - 1, -1, -1):
        if kept[open_index].text == ")":
            depth += 1
        elif kept[open_index].text == "(":
            depth -= 1
            if depth == 0:
                break
    if open_index == 0:
        return None
    params = kept[open_index + 1:len(kept) - 1]
    if kept[open_index - 1].text == ")":
        # a name made by a macro: MACRO(part)(parameters)
        close = open_index - 1
        start = close
        while start > 0 and kept[start].text != "(":
            start -= 1
        if start == 0 or kept[start - 1].kind != "name":
            return None
        name_token = kept[start - 1]
        return "".join(t.text for t in kept[start - 1:close + 1]), decl.index(name_token), params
    if kept[open_index - 1].kind != "name":
        return None
    name_token = kept[open_index - 1]
    if name_token.text in ("if", "while", "for", "switch", "return", "sizeof"):
        return None
    return name_token.text, decl.index(name_token), params


def c_functions(path, text):
    """The functions a C file defines, in order."""
    tokens, directives = c_tokens(text)
    functions = []
    # The preprocessor's conditions: every branch is read; each #elif and #else starts again from the brace depth
    # its #if had, and after #endif the depth is the one the first branch ended with. A branch of #if 0 is skipped.
    by_token = defaultdict(list)
    for index, line, word, rest in directives:
        by_token[index].append((word, rest))
    # The simulation's evaluation (game/simeval.h): from its #include to simeval_end.h's, and all of simvec.h.
    evaluated = path.replace("\\", "/").endswith("game/simvec.h")
    evaluation_from = {}
    for index, line, word, rest in directives:
        if word == "include" and '"simeval.h"' in rest:
            evaluation_from[index] = True
        elif word == "include" and '"simeval_end.h"' in rest:
            evaluation_from[index] = False
    conditions = []
    skipping = 0
    depth = 0
    decl = []
    current = None  # (decl, name index, params, index of its opening brace)
    for i, token in enumerate(tokens + [None]):
        if not skipping and i in evaluation_from:
            evaluated = evaluation_from[i]
        for word, rest in by_token.get(i, ()):
            if word in ("if", "ifdef", "ifndef"):
                dead = word == "if" and rest.strip().startswith("0") and rest.strip()[:2] in ("0", "0 ")
                conditions.append({"depth": depth, "first_end": None, "dead": dead})
                if dead:
                    skipping += 1
            elif word in ("elif", "else") and conditions:
                state = conditions[-1]
                if state["dead"]:
                    state["dead"] = False
                    skipping -= 1
                elif state["first_end"] is None:
                    state["first_end"] = depth
                depth = state["depth"]
            elif word == "endif" and conditions:
                state = conditions.pop()
                if state["dead"]:
                    skipping -= 1
                elif state["first_end"] is not None:
                    depth = state["first_end"]
        if token is None or skipping:
            continue
        text_ = token.text
        if text_ == "{":
            if depth == 0:
                decl = without_macro_lines(decl)
                head = function_head(decl)
                if head and current is None:
                    current = (decl, head, i)
                elif decl and [t.text for t in decl[:2]] == ["extern", '"C"']:
                    decl = []
                    continue  # C++'s extern "C" { ... }: its contents are at file scope
            depth += 1
        elif text_ == "}":
            if depth == 0:
                continue  # the closing brace of an extern "C" block
            depth -= 1
            if depth == 0:
                if current is not None:
                    head_decl, (name, name_index, params), open_index = current
                    head = head_decl[:name_index]
                    functions.append(Function(
                        name, path, head_decl[0].line, token.line,
                        any(t.text == "static" for t in head), head, params, tokens[open_index:i + 1], evaluated))
                    current = None
                decl = []
        elif depth == 0:
            if text_ == ";":
                decl = []
            else:
                decl.append(token)
    return functions


# ---- C: a function's code with its own names set aside ----

TYPE_WORDS = {"void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "_Bool", "bool",
              "const", "volatile", "static", "register", "struct", "union", "enum", "extern", "inline",
              "_Complex", "restrict", "__restrict"}
QUALIFIER_WORDS = {"const", "volatile", "static", "register", "extern", "inline", "restrict", "__restrict"}
STATEMENT_WORDS = {"return", "if", "else", "while", "for", "do", "switch", "case", "default", "break", "continue",
                   "goto", "sizeof", "typedef"}


def parameter_names(params):
    """The names a parameter list declares, in order."""
    names = []
    current = []
    depth = 0
    for t in params + [Token("punct", ",", 0)]:
        if t.text in ("(", "["):
            depth += 1
        elif t.text in (")", "]"):
            depth -= 1
        if t.text == "," and depth == 0:
            name = declarator_name(current)
            if name:
                names.append(name)
            current = []
        else:
            current.append(t)
    return names


def declarator_name(tokens):
    """The name one parameter declares: its last name outside brackets, or the name of `(*name)`."""
    for k in range(len(tokens) - 2):
        if tokens[k].text == "(" and tokens[k + 1].text == "*" and tokens[k + 2].kind == "name":
            return tokens[k + 2].text
    depth = 0
    for t in reversed(tokens):
        if t.text == "]":
            depth += 1
        elif t.text == "[":
            depth -= 1
        elif depth == 0:
            if t.kind == "name" and t.text not in TYPE_WORDS and len(tokens) > 1:
                return t.text
            return None
    return None


def local_names(body):
    """The names the body's declarations give its variables, in order (a declaration starts a statement with a type:
    a type word, or a name followed by a name or by `*` and a name)."""
    names = []
    starts = {0}
    for k, t in enumerate(body):
        if t.text in ("{", "}", ";"):
            starts.add(k + 1)
        elif t.text == "(" and k > 0 and body[k - 1].text == "for":
            starts.add(k + 1)
    for k in sorted(starts):
        names.extend(declaration_at(body, k))
    return names


def declaration_at(body, k):
    """The names a declaration starting at body[k] declares, [] when no declaration starts there."""
    n = len(body)
    i = k
    had_type = False
    while i < n and body[i].kind == "name" and body[i].text in TYPE_WORDS:
        if body[i].text in ("struct", "union", "enum") and i + 1 < n and body[i + 1].kind == "name":
            i += 1
        if body[i].text not in QUALIFIER_WORDS:
            had_type = True
        i += 1
    if not had_type:
        # A type's own name: `Name name`, `Name *name` followed by what may follow a declarator.
        if i + 1 < n and body[i].kind == "name" and body[i].text not in STATEMENT_WORDS:
            j = i + 1
            while j < n and body[j].text in ("*", "const"):
                j += 1
            if not (j < n and body[j].kind == "name" and j + 1 < n and body[j + 1].text in ("=", ";", ",", "[")):
                return []
            if j == i + 1 or body[i + 1].text in ("*", "const"):
                i += 1
            else:
                return []
        else:
            return []
    names = []
    while i < n:
        while i < n and body[i].text in ("*", "const", "volatile", "restrict"):
            i += 1
        if i + 2 < n and body[i].text == "(" and body[i + 1].text == "*" and body[i + 2].kind == "name":
            names.append(body[i + 2].text)
            i = skip_group(body, i, "(", ")")
            if i < n and body[i].text == "(":
                i = skip_group(body, i, "(", ")")
        elif i < n and body[i].kind == "name" and body[i].text not in TYPE_WORDS:
            names.append(body[i].text)
            i += 1
        else:
            break
        while i < n and body[i].text == "[":
            i = skip_group(body, i, "[", "]")
        if i < n and body[i].text == "=":
            # the initializer, up to the next comma or semicolon outside brackets
            depth = 0
            while i < n:
                if body[i].text in ("(", "[", "{"):
                    depth += 1
                elif body[i].text in (")", "]", "}"):
                    depth -= 1
                    if depth < 0:
                        break
                elif depth == 0 and body[i].text in (",", ";"):
                    break
                i += 1
        if i < n and body[i].text == ",":
            i += 1
            continue
        break
    return names


def renamed_words(tokens, rename):
    words = []
    previous = None
    for t in tokens:
        if t.kind == "name" and t.text in rename and not (previous is not None and previous.text in (".", "->")):
            words.append(rename[t.text])
        else:
            words.append(t.text)
        previous = t
    return words


def normalized_code(function):
    """The function's code as a text in which its name, its parameters' and its locals' names are placeholders.

    The parameters are numbered in the order the body first uses them, and their declarations sorted: a helper written
    again with its parameters in another order (the result first or last) is still the same helper."""
    rename = {function.name: "$F"}
    parameters = parameter_names(function.params)
    used = [t.text for t in function.body if t.kind == "name" and t.text in parameters]
    for name in used + parameters:
        if name not in rename:
            rename[name] = "$P%d" % (len(rename) - 1)
    for k, name in enumerate(local_names(function.body)):
        rename.setdefault(name, "$L%d" % k)
    head = [t.text for t in function.head if t.text not in ("static", "inline", "__inline", "__inline__", "extern")]
    declarations = []
    current = []
    depth = 0
    for t in function.params + [Token("punct", ",", 0)]:
        if t.text in ("(", "["):
            depth += 1
        elif t.text in (")", "]"):
            depth -= 1
        if t.text == "," and depth == 0:
            words = renamed_words(current, rename)
            # a parameter `float a[3]` is `float *a` (C 6.7.6.3): written either way, the same helper
            if "[" in words and "(" not in words and words[-1] == "]" and words.index("[") >= 1:
                at = words.index("[")
                words = words[:at - 1] + ["*", words[at - 1]]
            declarations.append(" ".join(words))
            current = []
        else:
            current.append(t)
    if declarations[-1] == "...":
        declarations = sorted(declarations[:-1]) + ["..."]
    else:
        declarations = sorted(declarations)
    return " ".join(head + ["(", " , ".join(declarations), ")"] + renamed_words(function.body, rename))


ARITHMETIC = {"+", "-", "*", "/"}
KEYWORDS = TYPE_WORDS | QUALIFIER_WORDS | STATEMENT_WORDS | {"sizeof"}


def chains_arithmetic(function):
    """1 when a statement of the body chains two arithmetic operations (`a * b + c`, `x -= a * b`, `sqrtf(a * a +
    b)`): evaluated at 53 bits, such a statement may round otherwise than in float. A single operation (`d -= l`, `a <
    b ? a : b`) gives the same float either way. The tool does not know the types: an integer statement counts too."""
    count = 0
    previous = None
    parentheses = []  # for each open parenthesis: 1 when it holds the condition of an if, while, for or switch
    for t in function.body[1:-1]:
        if t.text == "(":
            parentheses.append(previous is not None and previous.text in ("if", "while", "for", "switch"))
        elif t.text == ")" and parentheses and parentheses.pop():
            count = 0  # the end of a condition: the statement it controls is another
        if t.text in (";", "{", "}", ","):
            count = 0  # a value stored: a declarator, an argument, a statement
        elif t.text in ARITHMETIC or t.text in ("+=", "-=", "*=", "/="):
            operand = previous is not None and (
                previous.kind == "number" or previous.text in (")", "]")
                or (previous.kind == "name" and previous.text not in KEYWORDS))
            binary = operand  # else unary: `-x`, `*p`, `return -x`
            if t.text not in ARITHMETIC or binary:
                count += 1
                if count >= 2:
                    return True
        previous = t
    return False


def evaluation_key(function):
    """What sets two same texts apart as functions: "simulation" for one the PC evaluates at the game's 53 bits whose
    statements chain operations (its results are not the same text's in float), else nothing."""
    return "simulation" if function.simulation_eval and chains_arithmetic(function) else ""


# ---- C: gotos ----

def bad_gotos(function):
    """The gotos of a function that are not a jump to its cleanup, as (line, label)."""
    body = function.body
    labels = {}
    depth = 0
    for k, t in enumerate(body):
        if t.text == "{":
            depth += 1
        elif t.text == "}":
            depth -= 1
        elif (t.kind == "name" and k + 1 < len(body) and body[k + 1].text == ":" and k > 0
              and body[k - 1].text in ("{", "}", ";", ":") and t.text not in ("default", "case")
              and not (k > 1 and body[k - 2].text == "case")):
            labels[t.text] = (k, depth, t.line)
    found = []
    for k, t in enumerate(body):
        if t.text == "goto" and k + 1 < len(body):
            label = body[k + 1].text
            where = labels.get(label)
            cleanup = (where is not None and where[0] > k and where[1] == 1
                       and function.last_line - where[2] <= CLEANUP_TAIL)
            if not cleanup:
                found.append((t.line, label))
    return found


# ---- Rust: functions ----

RUST_TOKEN_RE = re.compile(r"""
    (?P<newline>\n)
  | (?P<space>[ \t\r\f\v]+)
  | (?P<line_comment>//[^\n]*)
  | (?P<block_comment>/\*)
  | (?P<raw_string>b?r(?P<hashes>\#*)".*?"(?P=hashes))
  | (?P<string>b?"(?:\\.|\\\n|[^"\\])*")
  | (?P<char>b?'(?:\\(?:u\{[0-9a-fA-F]{1,6}\}|x[0-9a-fA-F]{2}|.)|[^\\'\n])')
  | (?P<lifetime>'[A-Za-z_]\w*)
  | (?P<name>[A-Za-z_]\w*)
  | (?P<number>[0-9][\w.]*)
  | (?P<punct>.)
""", re.X | re.S)


def rust_tokens(text):
    tokens = []
    line = 1
    pos = 0
    while pos < len(text):
        m = RUST_TOKEN_RE.match(text, pos)
        kind = m.lastgroup if m.lastgroup != "hashes" else "raw_string"
        if kind == "block_comment":
            # Rust's block comments nest
            depth = 0
            while pos < len(text):
                if text.startswith("/*", pos):
                    depth += 1
                    pos += 2
                elif text.startswith("*/", pos):
                    depth -= 1
                    pos += 2
                    if depth == 0:
                        break
                else:
                    if text[pos] == "\n":
                        line += 1
                    pos += 1
            continue
        value = m.group(0)
        if kind not in ("newline", "space", "line_comment"):
            tokens.append(Token(kind, value, line))
        line += value.count("\n")
        pos = m.end()
    return tokens


def rust_functions(path, text):
    """The functions (fn with a body) of a Rust file, as (name, first line, last line)."""
    tokens = rust_tokens(text)
    found = []
    for k, t in enumerate(tokens):
        if t.text != "fn" or k + 1 >= len(tokens) or tokens[k + 1].kind != "name":
            continue
        first = k
        while first > 0 and tokens[first - 1].text in ("pub", "async", "unsafe", "const", "extern", "default"):
            first -= 1
        i = k + 2
        depth = 0
        while i < len(tokens):
            if tokens[i].text in ("(", "["):
                depth += 1
            elif tokens[i].text in (")", "]"):
                depth -= 1
            elif depth == 0 and tokens[i].text in ("{", ";"):
                break
            i += 1
        if i < len(tokens) and tokens[i].text == "{":
            end = skip_group(tokens, i, "{", "}") - 1
            found.append((tokens[k + 1].text, tokens[first].line, tokens[min(end, len(tokens) - 1)].line))
    return found


# ---- Python: functions written twice ----

class _Renamer(ast.NodeTransformer):
    """A function's tree with its own name, its arguments' and its locals' names as placeholders."""

    def __init__(self, names):
        self.names = names

    def visit_Name(self, node):
        if node.id in self.names:
            return ast.copy_location(ast.Name(id=self.names[node.id], ctx=node.ctx), node)
        return node

    def visit_arg(self, node):
        if node.arg in self.names:
            node.arg = self.names[node.arg]
        node.annotation = None
        return node


def python_function_keys(text):
    """(name, line, normalized code, size in statements) of every function a Python file defines."""
    try:
        tree = ast.parse(text)
    except SyntaxError:
        return []
    found = []
    for node in ast.walk(tree):
        if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        names = {node.name: "$F"}
        for k, a in enumerate(node.args.posonlyargs + node.args.args + node.args.kwonlyargs):
            names.setdefault(a.arg, "$P%d" % k)
        for extra in (node.args.vararg, node.args.kwarg):
            if extra is not None:
                names.setdefault(extra.arg, "$V")
        locals_ = 0
        for inner in ast.walk(node):
            if isinstance(inner, ast.Name) and isinstance(inner.ctx, ast.Store) and inner.id not in names:
                names[inner.id] = "$L%d" % locals_
                locals_ += 1
        body = list(node.body)
        if body and isinstance(body[0], ast.Expr) and isinstance(getattr(body[0], "value", None), ast.Constant) \
                and isinstance(body[0].value.value, str):
            body = body[1:]  # the docstring
        copy = ast.FunctionDef(name="$F", args=node.args, body=body, decorator_list=[], returns=None,
                               type_comment=None, type_params=[]) if sys.version_info >= (3, 12) else \
            ast.FunctionDef(name="$F", args=node.args, body=body, decorator_list=[], returns=None, type_comment=None)
        renamed = _Renamer(names).visit(copy)
        statements = sum(1 for inner in ast.walk(ast.Module(body=body, type_ignores=[])) if isinstance(inner, ast.stmt))
        found.append((node.name, node.lineno, ast.dump(renamed, include_attributes=False), statements))
    return found


# ---- file headers ----

def has_copyright(lines):
    """1 unless the file's SPDX line names one of the project's own licences without the copyright line right after
    it."""
    for i, line in enumerate(lines[:3]):
        if OWN_LICENCE_RE.search(line):
            return i + 1 < len(lines) and bool(COPYRIGHT_RE.search(lines[i + 1]))
    return True


def has_header(rel, text):
    """1 when the file starts, after its SPDX and copyright lines (a shebang, a header's #pragma once, blank lines),
    with a comment of a few words saying what it is for, and carries its copyright line (has_copyright)."""
    lines = text.split("\n")
    if not has_copyright(lines):
        return False
    i = 0
    while i < len(lines) and (not lines[i].strip() or lines[i].startswith("#!") or SPDX_RE.search(lines[i])
                              or COPYRIGHT_RE.search(lines[i]) or lines[i].strip() == "#pragma once"):
        i += 1
    if i >= len(lines):
        return False
    first = lines[i].strip()
    if rel.endswith(".py"):
        opening = first.startswith(('"""', "'''", "r\"\"\"", "#"))
    elif rel.endswith((".ps1", ".sh")):
        opening = first.startswith(("#", "<#"))
    else:
        opening = first.startswith(("/*", "//"))
    if not opening:
        return False
    words = re.findall(r"[A-Za-z]{2,}", " ".join(lines[i:i + 3]))
    return len(words) >= 4


# ---- the measures ----

def measure(root):
    """Every figure: {figure: list of items}, an item being (size or count, key, path)."""
    items = {name: [] for name in ORDER}
    c_definitions = []
    python_definitions = []
    for rel, is_tool in code_files(root):
        text = read_text(root, rel)
        lines = text.split("\n")
        if text.endswith("\n"):
            lines = lines[:-1]
        program_code = not is_tool
        sized = program_code and rel not in GENERATED
        if sized and rel.endswith(C_EXTENSIONS + (".rs", ".slint")) and len(lines) > FILE_LIMIT:
            items["big_files"].append((len(lines), rel, rel))
        long_count = sum(1 for line in lines if len(line) > LINE_LIMIT)
        if long_count:
            items["long_lines"].append((long_count, rel, rel))
        excepted = excepted_address_spans(rel, text)
        count = sum(1 for address in EXE_ADDRESS_RE.finditer(text)
                    if not any(start <= address.start() < end for start, end in excepted))
        if count:
            items["exe_addresses"].append((count, rel, rel))
        count = len(DISASSEMBLER_RE.findall(text))
        if count:
            items["disassembler_names"].append((count, rel, rel))
        if not has_header(rel, text):
            items["missing_headers"].append((1, rel, rel))
        if rel.endswith(C_EXTENSIONS):
            for function in c_functions(rel, text):
                c_definitions.append(function)
                if sized and function.lines > FUNCTION_LIMIT and function.name not in EXCEPTIONS:
                    items["long_functions"].append((function.lines, function.name, rel))
                for line, label in [] if (rel, function.name) in GOTO_EXCEPTIONS else bad_gotos(function):
                    items["gotos"].append((1, "%s:%d goto %s" % (rel, line, label), rel))
        elif rel.endswith(".rs") and program_code:
            for name, first, last in rust_functions(rel, text):
                if last - first + 1 > FUNCTION_LIMIT and name not in EXCEPTIONS:
                    items["long_functions"].append((last - first + 1, name, rel))
        elif rel.endswith(".py"):
            for name, line, key, size in python_function_keys(text):
                python_definitions.append((name, rel, line, key, size))
    items["copied_functions"] = copied_c_functions(c_definitions)
    items["near_copies"] = near_copies(c_definitions)
    items["same_name_statics"] = shared_static_names(c_definitions)
    items["python_copies"] = copied_python_functions(python_definitions)
    items["exe_map_names"] = exe_map_missing(root)
    items["uncalled_functions"] = uncalled_functions(root, c_definitions)
    return items


# The files whose names a function may be called by (uncalled_functions): the code's and the builds'.
NAME_USE_EXTENSIONS = CODE_EXTENSIONS + (".cmake",)
NAME_USE_SKIPPED = SKIPPED_DIRS - {"third_party"} | {".git", "build", "dist"}
WORD_RE = re.compile(r"[A-Za-z_]\w*")
CALLED_RE = re.compile(r"([A-Za-z_]\w*)\s*\(")


def name_uses(root):
    """How many times each word is written in the repository's code and build files, and the names its headers declare
    (a name followed by its parameters)."""
    uses, in_headers = defaultdict(int), set()
    for folder, subfolders, names in os.walk(root):
        subfolders[:] = [s for s in subfolders if s not in NAME_USE_SKIPPED]
        for name in names:
            if not (name.endswith(NAME_USE_EXTENSIONS) or name == "CMakeLists.txt"):
                continue
            with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                text = f.read()
            for word in WORD_RE.findall(text):
                uses[word] += 1
            if name.endswith((".h", ".hpp")):
                in_headers.update(CALLED_RE.findall(text))
    return uses, in_headers


def uncalled_functions(root, definitions):
    """The public C functions nothing calls, as items (1, the name, its file): a function defined without static in a
    .c, its prototype in a header, and its name written nowhere else (twice in all: the definition and the prototype;
    a comment that names it counts as a use, so that a doubt keeps it). None in the public repository (no
    tools/public_release.txt): the closed programs that call some of the engine's functions are not in it, so their
    functions would look uncalled there; the private repository's check counts them."""
    if not private_paths(root):
        return []
    uses, in_headers = name_uses(root)
    found = []
    for function in definitions:
        if function.is_static or not function.path.endswith(".c"):
            continue
        if function.name in in_headers and uses[function.name] == 2:
            found.append((1, function.name, function.path))
    return found


def code_names(text):
    """The names a C file's code uses, its comments left out."""
    return {m.group("name") for m in C_TOKEN_RE.finditer(text) if m.lastgroup == "name"}


def exe_map_missing(root):
    """The names of docs/specs/exe_map.md's Port column that the code of their section's files no longer has, as items
    (1, the name and its section's files, the map). A name is a function, a variable, a constant or a type, a
    structure's field written Type.field (both names in the code), or one of the section's files by its name."""
    if not os.path.isfile(os.path.join(root, EXE_MAP)):
        return []
    found = []
    files, names, basenames = [], set(), set()
    for line in read_text(root, EXE_MAP).split("\n"):
        if line.startswith("## "):
            files = re.findall(r"`([^`]+)`", line)
            present = [rel for rel in files if os.path.isfile(os.path.join(root, rel))]
            names = set()
            for rel in present:
                names |= code_names(read_text(root, rel))
            basenames = {rel.rsplit("/", 1)[-1] for rel in present}
            continue
        m = EXE_MAP_ROW_RE.match(line)
        if not m:
            continue
        name = m.group(1)
        if name in basenames or all(part in names for part in name.split(".")):
            continue
        found.append((1, "%s (%s)" % (name, ", ".join(files)), EXE_MAP))
    return found


def is_stub(function):
    """1 for a body that does nothing but set its parameters aside and give a constant: `(void)x; return 0;`, the
    answer of an interface where a machine or a build has nothing to do. Two of them are never a copy."""
    words = [t.text for t in function.body[1:-1]]
    k = 0
    while words[k:k + 3] == ["(", "void", ")"] and k + 4 < len(words) and words[k + 4] in (";", ","):
        k += 5  # ( void ) name ; or ( void ) name , ( void ) other ;
    rest = words[k:]
    return rest in ([], ["return", ";"]) or (len(rest) in (3, 4) and rest[0] == "return" and rest[-1] == ";"
                                            and (len(rest) == 3 or rest[1] == "-"))


def copied_c_functions(definitions):
    """The groups of C functions written more than once: (definitions in the group, their places, a path)."""
    local_statics = defaultdict(set)
    for function in definitions:
        if function.is_static:
            local_statics[function.path].add(function.name)
    groups = defaultdict(list)
    for function in definitions:
        if is_stub(function) or is_forwarder(function) or is_local_glue(function, local_statics):
            continue
        key = evaluation_key(function) + normalized_code(function)
        groups[hashlib.sha256(key.encode()).hexdigest()].append(function)
    found = []
    for same in groups.values():
        if len(same) < 2:
            continue
        short = len(same[0].body) - 2 < SHORT_BODY_TOKENS
        if short:
            # a single short statement: a copy only between functions of the same name
            by_name = defaultdict(list)
            for function in same:
                by_name[function.name].append(function)
            subgroups = [g for g in by_name.values() if len({f.path for f in g}) >= 2]
        else:
            subgroups = [same]
        for group in subgroups:
            if all((f.path, f.name) in COPY_EXCEPTIONS for f in group):
                continue
            places = ", ".join("%s %s:%d" % (f.name, f.path, f.first_line) for f in group)
            found.append((len(group), places, group[0].path))
    return sorted(found, key=lambda item: item[1])


def body_statements(function):
    """The statements of a body (lists of words, each ending with ';'), or None when it holds anything else (a block, a
    statement without its ';')."""
    words = [t.text for t in function.body[1:-1]]
    statements = []
    current = []
    depth = 0
    for w in words:
        current.append(w)
        if w in ("(", "[", "{"):
            depth += 1
        elif w in (")", "]", "}"):
            depth -= 1
        elif w == ";" and depth == 0:
            statements.append(current)
            current = []
    if current or not statements:
        return None
    return statements


def plain_call(statement):
    """The function a statement calls when it is only a call handing on plain arguments (names, constants, their
    addresses and members, sizeof): `[return] other(a, &b->c, sizeof(x));`; else None."""
    call = statement[1:] if statement[0] == "return" else statement
    if len(call) < 4 or call[1] != "(" or call[-2] != ")" or not re.match(r"^[A-Za-z_]\w*$", call[0]):
        return None
    arguments = call[2:-2]
    for k, w in enumerate(arguments):
        if w == "(":
            if k == 0 or arguments[k - 1] != "sizeof":
                return None  # a call or a computation inside: a rule of its own
        elif not (re.match(r"^[\w\"'.]", w) or w in (",", "&", ".", "->", "-", ")", "*")):
            return None
    return call[0]


def is_forwarder(function):
    """1 for a body that only hands its arguments on to one other function (a variadic one's va_start and va_end
    around it): `return other(a, &b->c, sizeof(x));`. It holds no rule of its own, so two of them are no copy."""
    statements = body_statements(function)
    if statements is None:
        return False
    calls = [st for st in statements if st[0] not in ("va_list", "va_start", "va_end")]
    return len(calls) == 1 and plain_call(calls[0]) is not None


def is_local_glue(function, local_statics):
    """1 for a body that only calls functions one after the other with plain arguments, one of them at least a static
    function of its own file: `scan_job_wait(&g_job); all_free();`. It strings its own module's pieces together and
    holds no rule of its own; the same text in another file calls that file's own pieces, so two of them are no copy."""
    statements = body_statements(function)
    if statements is None:
        return False
    called = [plain_call(st) for st in statements]
    if any(name is None for name in called):
        return False
    return any(name in local_statics.get(function.path, ()) for name in called)


def near_copies(definitions):
    """The static C functions written again under the same name in another file with small changes (their code alike
    at NEAR_RATIO or more, not the same): a variant of one helper, to be made one or named for what it does apart.
    One item per name, with the files where it is alike."""
    by_name = defaultdict(list)
    for function in definitions:
        if function.is_static and not is_stub(function) and not is_forwarder(function):
            by_name[function.name].append(function)
    found = []
    for name, same in sorted(by_name.items()):
        if len({f.path for f in same}) < 2:
            continue
        codes = [normalized_code(f).split(" ") for f in same]
        alike = set()
        for i in range(len(same)):
            for j in range(i + 1, len(same)):
                if (same[i].path == same[j].path or codes[i] == codes[j]
                        or evaluation_key(same[i]) != evaluation_key(same[j])):
                    continue
                if difflib.SequenceMatcher(None, codes[i], codes[j], autojunk=False).ratio() >= NEAR_RATIO:
                    alike.update(("%s:%d" % (same[i].path, same[i].first_line),
                                  "%s:%d" % (same[j].path, same[j].first_line)))
        if alike:
            places = sorted(alike)
            found.append((len(places), "%s: %s" % (name, ", ".join(places)), places[0].split(":")[0]))
    return found


def shared_static_names(definitions):
    files = defaultdict(set)
    for function in definitions:
        if function.is_static:
            files[function.name].add(function.path)
    return sorted(((len(paths), "%s: %s" % (name, ", ".join(sorted(paths))), sorted(paths)[0])
                   for name, paths in files.items() if len(paths) >= 2), key=lambda item: item[1])


def copied_python_functions(definitions):
    groups = defaultdict(list)
    for name, rel, line, key, size in definitions:
        if size >= 2:
            groups[key].append((name, rel, line))
    found = []
    for same in groups.values():
        if len(same) >= 2 and len({(name, rel) for name, rel, line in same}) >= 2:
            places = ", ".join("%s %s:%d" % place for place in same)
            found.append((len(same), places, same[0][1]))
    return sorted(found, key=lambda item: item[1])


def figure(name, items):
    """The figure a list of items gives: the sizes largest first, or a count."""
    if name in ITEM_FIGURES:
        return sorted((size for size, key, path in items), reverse=True)
    if name in ("copied_functions", "near_copies", "same_name_statics", "python_copies", "missing_headers",
                "uncalled_functions"):
        return len(items)
    return sum(size for size, key, path in items)


# ---- the reference ----

def read_baseline(text):
    """{figure: list of sizes, or a count} from the reference's text."""
    reference = {}
    section = None
    for raw in text.splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"^\[(\w+)\]$", line)
        if m:
            section = m.group(1)
            reference[section] = [] if section in ITEM_FIGURES else 0
            continue
        m = re.match(r"^(\w+)\s*=\s*(\d+)$", line)
        if m:
            reference[m.group(1)] = int(m.group(2))
            section = None
            continue
        m = re.match(r"^(\d+)\s", line + " ")
        if m and section in ITEM_FIGURES:
            reference[section].append(int(m.group(1)))
    for name in ITEM_FIGURES:
        if name in reference:
            reference[name].sort(reverse=True)
    return reference


def write_baseline(root, items):
    private = private_paths(root)
    out = ["# The figures of tools/code_quality.py (read its header): the most each may be. Written by",
           "# `python -I tools/code_quality.py --tighten`, which only ever lowers them; never raise one by hand.",
           ""]
    for name in ORDER:
        if name not in ITEM_FIGURES:
            out.append("%s = %d" % (name, figure(name, items[name])))
    for name in ITEM_FIGURES:
        out.append("")
        out.append("[%s]" % name)
        rows = sorted(items[name], key=lambda item: (-item[0], item[1]))
        public = [row for row in rows if not is_private(row[2], private)]
        hidden = [row for row in rows if is_private(row[2], private)]
        out.extend("%d %s (%s)" % row if row[1] != row[2] else "%d %s" % row[:2] for row in public)
        if hidden:
            out.append(PRIVATE_PART_START)
            out.extend("%d %s (%s)" % row if row[1] != row[2] else "%d %s" % row[:2] for row in hidden)
            out.append(PRIVATE_PART_END)
    with open(os.path.join(root, BASELINE), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")


def compare(now, reference, new_figures_allowed=False):
    """The figures that are above the reference, as text lines. new_figures_allowed: a figure the reference does not
    have yet is no loosening (an older reference, written before the figure existed)."""
    worse = []
    for name in ORDER:
        if name not in reference:
            if not new_figures_allowed:
                worse.append("%s: not in the reference" % name)
            continue
        if name in ITEM_FIGURES:
            ours, theirs = now[name], reference[name]
            if len(ours) > len(theirs):
                worse.append("%s: %d items, the reference allows %d" % (name, len(ours), len(theirs)))
            for k, (a, b) in enumerate(zip(ours, theirs)):
                if a > b:
                    worse.append("%s: the %s largest is %d, the reference allows %d" % (name, ordinal(k + 1), a, b))
                    break
        elif now[name] > reference[name]:
            worse.append("%s: %d, the reference allows %d" % (name, now[name], reference[name]))
    return worse


def ordinal(n):
    return "%d%s" % (n, "st" if n % 10 == 1 and n != 11 else "nd" if n % 10 == 2 and n != 12 else
                     "rd" if n % 10 == 3 and n != 13 else "th")


def baseline_at(root, rev):
    r = subprocess.run(["git", "-C", root, "show", "%s:%s" % (rev, BASELINE.replace(os.sep, "/"))],
                       stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    return r.stdout.decode("utf-8") if r.returncode == 0 else None


# ---- the commands ----

def summary(name, value):
    if name in ITEM_FIGURES:
        return "%d (largest %s)" % (len(value), value[0]) if value else "0"
    return str(value)


def main(argv):
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("--check", action="store_true", help="exit 1 when a figure is above the reference")
    p.add_argument("--base", metavar="REV", help="with --check: the reference may not be looser than at REV")
    p.add_argument("--list", metavar="NAME", help="every item of one figure")
    p.add_argument("--tighten", action="store_true", help="write the current figures as the reference")
    p.add_argument("--root", default=ROOT, help=argparse.SUPPRESS)
    a = p.parse_args(argv[1:])
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")

    items = measure(a.root)
    now = {name: figure(name, items[name]) for name in ORDER}
    path = os.path.join(a.root, BASELINE)
    reference = read_baseline(open(path, encoding="utf-8").read()) if os.path.isfile(path) else None

    if a.list:
        if a.list not in items:
            print("no figure named %s: %s" % (a.list, ", ".join(ORDER)))
            return 2
        for size, key, rel in sorted(items[a.list], key=lambda item: (-item[0], item[1])):
            print("%6d  %s%s" % (size, key, "" if key == rel or rel in key else "  (%s)" % rel))
        print("%s: %s" % (a.list, summary(a.list, now[a.list])))
        return 0

    if a.tighten:
        if reference is not None:
            worse = compare(now, reference, new_figures_allowed=True)
            if worse:
                print("not written: these figures are above the reference (they may only go down):")
                for line in worse:
                    print("  " + line)
                return 1
        write_baseline(a.root, items)
        print("written: %s" % BASELINE.replace(os.sep, "/"))

    for name in ORDER:
        allowed = summary(name, reference[name]) if reference and name in reference else "-"
        print("%-19s %-22s reference %s" % (name, summary(name, now[name]), allowed))
    if EXCEPTIONS:
        print("exceptions (long_functions): " + "; ".join("%s: %s" % kv for kv in sorted(EXCEPTIONS.items())))
    if GENERATED:
        print("generated (out of big_files and long_functions): " + "; ".join("%s: %s" % kv
                                                                              for kv in sorted(GENERATED.items())))
    if COPY_EXCEPTIONS:
        print("exceptions (copied_functions): " + "; ".join("%s %s: %s" % (path, name, reason)
                                                          for (path, name), reason in sorted(COPY_EXCEPTIONS.items())))
    if GOTO_EXCEPTIONS:
        print("exceptions (gotos): " + "; ".join("%s %s: %s" % (path, name, reason)
                                                 for (path, name), reason in sorted(GOTO_EXCEPTIONS.items())))
    if ADDRESS_EXCEPTIONS:
        print("exceptions (exe_addresses): " + "; ".join("%s \"%s\": %s" % (path, start_text, reason)
                                                       for (path, start_text), reason in
                                                       sorted(ADDRESS_EXCEPTIONS.items())))
    if not private_paths(a.root):
        print("uncalled_functions: not counted in the public repository (the closed programs' calls are not in it)")

    if a.check:
        if reference is None:
            print("FAILED: no reference (%s)" % BASELINE)
            return 1
        worse = compare(now, reference)
        if a.base:
            older = baseline_at(a.root, a.base)
            if older is not None:
                worse += ["the reference was loosened since %s: %s" % (a.base, line)
                          for line in compare(reference, read_baseline(older), new_figures_allowed=True)]
        if worse:
            print("FAILED: the figures may only go down")
            for line in worse:
                print("  " + line)
            return 1
        print("code quality: no figure above the reference")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
