# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Writes game/mbody_unrolled.c: the multibody solver written out, operation by operation, for the patterns of rows the
installed cars share.

    python -I tools/gen_mbody_unrolled.py            write it
    python -I tools/gen_mbody_unrolled.py --check    exit 1 when the file is not what this script gives

What the solver does (game/mbody.c). The player's car is a set of rigid bodies held together by links: ball joints (3
rows each), hinges (2 rows) and bars (1 row). Each stage the links' forces lambda solve A lambda = b, where
A = J M^-1 J^T. Every row has two slots, its link's two bodies (the positive side, slot 2 r, and the negative side,
slot 2 r + 1), and two rows are coupled in A when their links share a body. mb_build orders the rows once, as the game
does, and turns the pattern of A into three programs of indices that the generic solver walks for any car:
  - the assembly pairs: each pair of slots on one body (rows r >= r'), and the entry of A that the product of their
    J and M^-1 J adds to;
  - the factorisation A = L D L^T, column by column, without pivoting;
  - the forward substitution L y = b, the division by D, and the backward substitution L^T lambda = y / D.

Why this file exists. The game recognises three patterns among its cars and solves them with code written out for each
(spec_multicorps 5.4); the port does the same. Written out, there is no index to read and no loop to run, so the
compiler can interleave the independent chains, which the Vita's in-order floating-point unit needs: on the console
the written-out form is the fastest of the solver's three forms (physics.c, the solver's A/B test). The script follows
mb_build's rules to the letter (the pattern of A and its symbolic factorisation, the entries' numbers, the pairs' order,
the three programs), so the written code computes every value by the same chain of operations, in the same order, as
the generic solver: the results are the same to the bit (the harness checks it: tools/simtest, MBUNROLL=1 and
MBVEC=1 MBCHECK=1).

A pattern is given by its links in the order of their rows (the order mb_build gives them): the link's kind, its
positive body and its negative body. A car whose assembly pairs are exactly a pattern's takes the pattern's code
(mb_unrolled_find); any other car takes the generic solver, with the same results. The harness prints a car's pattern in
this script's form: build it with -DMB_GEN and run `sim.exe mbgen <veh>...`; add the new pattern to PATTERNS, then run
this script.
"""
import os
import sys
from collections import namedtuple

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import helpers  # noqa: E402

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = "game/mbody_unrolled.c"
LINE_LIMIT = 120

# The rows each kind of link takes (mbody.c, mb_link_rows).
ROWS_OF_KIND = {"ball": 3, "hinge": 2, "bar": 1}

Pattern = namedtuple("Pattern", "first_met bodies links")

# The patterns, numbered in this order. The bodies are numbered as the first car met with the pattern has them (the
# order of its PM file); the tank, a body without links, does not appear.
PATTERNS = [
    Pattern(
        first_met="FBMW07/SAUBER/NH07.veh",
        bodies="Independent suspensions: 0 the car's body; 1, 2, 5, 6 the front-left, front-right, rear-left and "
               "rear-right wheel carriers, each held to the body by five bars; 3, 4, 7, 8 their wheels, each on its "
               "carrier by a ball joint and a hinge.",
        links=[("ball", 3, 1), ("ball", 4, 2), ("hinge", 3, 1), ("hinge", 4, 2),
               ("ball", 7, 5), ("ball", 8, 6), ("hinge", 7, 5), ("hinge", 8, 6)]
              + [("bar", 0, 1)] * 5 + [("bar", 0, 2)] * 5 + [("bar", 0, 5)] * 5 + [("bar", 0, 6)] * 5,
    ),
    Pattern(
        first_met="Panoz/EspGTS/MendezRacing/GTS_10.veh",
        bodies="A live rear axle: 0 the car's body; 1, 2 the front wheel carriers, each held to the body by five "
               "bars, 3, 4 their wheels; 5 the rear axle, held to the body by four bars, 6, 7 its wheels; each wheel "
               "on its carrier or the axle by a ball joint and a hinge.",
        links=[("ball", 6, 5), ("ball", 7, 5), ("hinge", 6, 5), ("hinge", 7, 5),
               ("ball", 3, 1), ("hinge", 3, 1), ("ball", 4, 2), ("hinge", 4, 2)]
              + [("bar", 0, 5)] * 4 + [("bar", 0, 1)] * 5 + [("bar", 0, 2)] * 5,
    ),
    Pattern(
        first_met="Rhez/2005Rhez/GT1/Greene/Greene_17.veh",
        bodies="A live rear axle held to the body by a ball joint and one bar: the bodies of pattern 1, their rows in "
               "another order.",
        links=[("ball", 6, 5), ("ball", 7, 5), ("hinge", 6, 5), ("hinge", 7, 5),
               ("ball", 3, 1), ("hinge", 3, 1), ("ball", 0, 5), ("ball", 4, 2), ("bar", 0, 5), ("hinge", 4, 2)]
              + [("bar", 0, 1)] * 5 + [("bar", 0, 2)] * 5,
    ),
]


# ---- mb_build's rules ----

class System:
    """A pattern's rows and mb_build's programs for them."""

    def __init__(self, links):
        # each row's slots (2 r: the positive body, 2 r + 1: the negative one) and whether its link is a hinge
        self.slot_body, self.hinge_row = [], []
        for kind, positive, negative in links:
            for _ in range(ROWS_OF_KIND[kind]):
                self.slot_body += [positive, negative]
                self.hinge_row.append(kind == "hinge")
        self.n = len(self.hinge_row)
        self.coupled = self.pattern_of_l()
        # the entries of L below the diagonal, numbered row by row
        self.entry = {}
        for i in range(self.n):
            for j in range(i):
                if self.coupled[i][j]:
                    self.entry[(i, j)] = len(self.entry)
        self.pairs, self.linear_pairs = self.assembly_pairs()

    def pattern_of_l(self):
        """The pattern of A's lower triangle (two rows coupled when a slot of each is on one body), then the entries
        the factorisation fills in: L_ij is there when A_ij is, or when L_ik and L_jk are for some k < j."""
        n = self.n
        coupled = [[False] * n for _ in range(n)]
        for i in range(2 * n):
            for j in range(2 * n):
                if self.slot_body[i] == self.slot_body[j] and j >> 1 <= i >> 1:
                    coupled[i >> 1][j >> 1] = True
        for k in range(n):
            for i in range(k + 1, n):
                if coupled[i][k]:
                    for j in range(k + 1, i + 1):
                        if coupled[j][k]:
                            coupled[i][j] = True
        return coupled

    def assembly_pairs(self):
        """For each body, every pair of its slots (slot i's row at or below slot j's; one slot of a row with itself,
        never with the row's other side) and the entry of A it adds to: the row's diagonal, else the row's entry
        below the diagonal (n + its number). The pairs with no hinge row come first, body by body; then those with a
        hinge row, whose linear part is 0, likewise. Returns the pairs and the count of the first ones."""
        n = self.n
        pairs = []
        linear_pairs = 0
        for with_hinge in (False, True):
            for body in range(max(self.slot_body) + 1):
                for i in range(2 * n):
                    if self.slot_body[i] != body:
                        continue
                    for j in range(2 * n):
                        row_i, row_j = i >> 1, j >> 1
                        if self.slot_body[j] != body or row_j > row_i or (row_j == row_i and j != i):
                            continue
                        if (self.hinge_row[row_i] or self.hinge_row[row_j]) != with_hinge:
                            continue
                        target = row_i if row_i == row_j else n + self.entry[(row_i, row_j)]
                        pairs.append((i, j, target, body))
            if not with_hinge:
                linear_pairs = len(pairs)
        return pairs, linear_pairs

    def below(self, i):
        """The columns k < i of row i's entries of L."""
        return [k for k in range(i) if self.coupled[i][k]]

    def above(self, i):
        """The rows j > i of column i's entries of L."""
        return [j for j in range(i + 1, self.n) if self.coupled[j][i]]


# ---- the C ----

def statement(head, terms, tail=";"):
    """head followed by its terms, broken before a term when the line would pass LINE_LIMIT, the next lines 8 columns
    in."""
    lines, line = [], "    " + head
    for term in terms:
        if len(line) + 1 + len(term) + len(tail) > LINE_LIMIT:
            lines.append(line)
            line = "       "
        line += " " + term
    lines.append(line + tail)
    return lines


def pair_table(number, system):
    """The pattern's assembly pairs, the table mb_unrolled_find compares with the system's."""
    lines = ["static const unsigned short pattern%d_pairs[%d][3] = {" % (number, len(system.pairs))]
    cells = ["{%d, %d, %d}," % (i, j, target) for i, j, target, body in system.pairs]
    cells[-1] = cells[-1][:-1]
    line = "   "
    for cell in cells:
        if len(line) + 1 + len(cell) > LINE_LIMIT:
            lines.append(line)
            line = "   "
        line += " " + cell
    lines.append(line)
    lines.append("};")
    return lines


def assemble_function(number, system):
    """A = J M^-1 J^T: each pair's product added to its entry, in the pairs' order."""
    n, entries = system.n, len(system.entry)
    lines = [
        "/* Pattern %d's A = J M^-1 J^T: a[0..%d) the diagonal, a[%d..%d) the entries below it; each pair of slots on one"
        % (number, n, n, n + entries),
        "   body adds its product, in the pairs' order. */",
        "static void pattern%d_assemble(MbSys *s) {" % number,
        "    mbreal *a = s->a;",
        "    memset(a, 0, sizeof(mbreal) * %d);" % (n + entries),
    ]
    last_body = None
    for index, (i, j, target, body) in enumerate(system.pairs):
        if index == system.linear_pairs:
            lines.append("    /* The pairs with a hinge's row, which has no linear part: their angular part only. */")
            last_body = None
        if body != last_body:
            lines.append("    /* body %d */" % body)
            last_body = body
        product = "pair_product" if index < system.linear_pairs else "pair_product_angular"
        lines.append("    a[%d] += %s(s, %d, %d);" % (target, product, i, j))
    lines.append("}")
    return lines


def factor_and_solve_function(number, system):
    """L D L^T column by column, then the forward substitution, the division by D and the backward one: each value's
    terms in the order of the generic programs (mbody.c, factor_and_solve_by_programs)."""
    n = system.n
    entry = system.entry
    lines = [
        "/* Pattern %d's A = L D L^T, column by column: D of the column and its inverse, then (L D) and L of each row"
        % number,
        "   below it. Then L y = b, y / D and L^T lambda = y / D (lambda in y). */",
        "static void pattern%d_factor_and_solve(MbSys *s) {" % number,
        "    /* a: A's diagonal; ld: its entries below the diagonal, which become those of L D; l: L's; id: 1 / D */",
        "    mbreal *a = s->a, *ld = s->a + %d, *l = s->lv, *id = s->id, *y = s->lam;" % n,
        "    const mbreal *b = s->rhs;",
        "    mbreal d;",
    ]
    for i in range(n):
        lines.append("    /* column %d */" % i)
        lines += statement("d = a[%d]" % i, ["- l[%d] * ld[%d]" % (entry[(i, k)], entry[(i, k)]) for k in system.below(i)])
        lines.append("    id[%d] = 1 / d;" % i)
        for j in system.above(i):
            target = entry[(j, i)]
            terms = ["- l[%d] * ld[%d]" % (entry[(j, k)], entry[(i, k)])
                     for k in system.below(i) if system.coupled[j][k]]
            if terms:
                lines += statement("ld[%d] = ld[%d]" % (target, target), terms)
            lines.append("    l[%d] = ld[%d] * id[%d];" % (target, target, i))
    lines.append("    /* L y = b */")
    for i in range(n):
        lines += statement("y[%d] = b[%d]" % (i, i), ["- l[%d] * y[%d]" % (entry[(i, k)], k) for k in system.below(i)])
    lines.append("    /* y / D */")
    for i in range(n):
        lines.append("    y[%d] *= id[%d];" % (i, i))
    lines.append("    /* L^T lambda = y / D, from the last row up */")
    for i in reversed(range(n)):
        terms = ["- l[%d] * y[%d]" % (entry[(j, i)], j) for j in system.above(i)]
        if terms:
            lines += statement("y[%d] = y[%d]" % (i, i), terms)
    lines.append("}")
    return lines


def wrapped_comment(text, first="/* ", rest="   "):
    words, lines, line = text.split(), [], first
    for word in words:
        if len(line) + 1 + len(word) + 3 > LINE_LIMIT and line.strip():
            lines.append(line.rstrip())
            line = rest
        line += word + " "
    lines.append(line.rstrip() + " */")
    return lines


HEADER = """/* SPDX-License-Identifier: MPL-2.0 */
/* """ + helpers.ENGINE_COPYRIGHT + """ */
/* Written by tools/gen_mbody_unrolled.py: do not edit by hand; change the script and run it again.

   The multibody solver (mbody.c) written out, operation by operation, for the patterns of rows the installed cars
   share, as the game has three such solvers (spec_multicorps 5.4). For each pattern N:
   - patternN_pairs: the assembly pairs mb_build makes for it; a system whose pairs are exactly these, in this order,
     takes the pattern's code (mb_unrolled_find);
   - patternN_assemble: A = J M^-1 J^T, the generic assembly's sums pair by pair (mbody.c, assemble_by_pairs);
   - patternN_factor_and_solve: A = L D L^T and the substitutions, the generic programs' operations one by one
     (mbody.c, factor_and_solve_by_programs).
   Every value is computed by the same chain of operations, in the same order, as the generic solver: the results are
   the same to the bit. Written out, without indices to read or loops to run, the compiler can interleave the
   independent chains, which the console's in-order floating-point unit needs (physics.c keeps the fastest form). */
#include <string.h>

#include "mbody_internal.h"

/* The product of slot i's J with slot k's M^-1 J (six values each: the linear part, then the angular part), the two
   parts summed apart and then together, as the generic assembly sums them. */
MB_INLINE mbreal pair_product(const MbSys *s, int i, int k) {
    const mbreal *x = s->j[i], *z = s->k[k];
    return (x[0] * z[0] + x[1] * z[1] + x[2] * z[2]) + (x[3] * z[3] + x[4] * z[4] + x[5] * z[5]);
}

/* The same when one of the two rows is a hinge's, which has no linear part: the angular part alone. */
MB_INLINE mbreal pair_product_angular(const MbSys *s, int i, int k) {
    const mbreal *x = s->j[i], *z = s->k[k];
    return x[3] * z[3] + x[4] * z[4] + x[5] * z[5];
}"""

FOOTER = """
/* The patterns, by their numbers: rows, entries of L below the diagonal, assembly pairs without and with a hinge's row,
   the pairs, the code. */
static const struct {
    int rows, entries, linear_pairs, angular_pairs;
    const unsigned short (*pairs)[3];
    void (*assemble)(MbSys *s);
    void (*factor_and_solve)(MbSys *s);
} patterns[] = {
%s
};

/* The pattern of s, if it is one of them (mbody_internal.h). */
void mb_unrolled_find(MbSys *s) {
    int m;
    s->unrolled_assemble = s->unrolled_factor_and_solve = 0;
    s->unrolled_pattern = -1;
    for (m = 0; m < (int)(sizeof(patterns) / sizeof(patterns[0])); m++) {
        if (patterns[m].rows != s->n || patterns[m].entries != s->nnz || patterns[m].linear_pairs != s->npair ||
            patterns[m].angular_pairs != s->napair) {
            continue;
        }
        if (memcmp(patterns[m].pairs, s->pair, sizeof(unsigned short) * 3 * (size_t)(s->npair + s->napair))) continue;
        s->unrolled_assemble = patterns[m].assemble;
        s->unrolled_factor_and_solve = patterns[m].factor_and_solve;
        s->unrolled_pattern = m;
        return;
    }
}"""


def build():
    lines = HEADER.split("\n")
    table = []
    for number, pattern in enumerate(PATTERNS):
        system = System(pattern.links)
        lines.append("")
        lines += wrapped_comment("Pattern %d, first met with %s: %d rows, %d entries of L below the diagonal, %d + %d "
                                 "assembly pairs. %s" % (number, pattern.first_met, system.n, len(system.entry),
                                                         system.linear_pairs, len(system.pairs) - system.linear_pairs,
                                                         pattern.bodies))
        lines += pair_table(number, system)
        lines.append("")
        lines += assemble_function(number, system)
        lines.append("")
        lines += factor_and_solve_function(number, system)
        table.append("    {%d, %d, %d, %d, pattern%d_pairs, pattern%d_assemble, pattern%d_factor_and_solve},"
                     % (system.n, len(system.entry), system.linear_pairs, len(system.pairs) - system.linear_pairs,
                        number, number, number))
    lines += (FOOTER % "\n".join(table)).split("\n")
    return "\n".join(lines) + "\n"


def main():
    text = build()
    path = os.path.join(HERE, OUT)
    if "--check" in sys.argv[1:]:
        try:
            with open(path, "rb") as f:
                have = f.read().decode("utf-8").replace("\r\n", "\n")
        except OSError:
            have = ""
        if have != text:
            print("%s is not what tools/gen_mbody_unrolled.py gives: run python -I tools/gen_mbody_unrolled.py" % OUT)
            return 1
        print("%s up to date (%d patterns)" % (OUT, len(PATTERNS)))
        return 0
    with open(path, "wb") as f:
        f.write(text.encode("utf-8"))
    print("%s written (%d patterns)" % (OUT, len(PATTERNS)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
