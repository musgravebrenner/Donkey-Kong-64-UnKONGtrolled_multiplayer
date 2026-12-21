#!/usr/bin/env python3
"""Verify that a RECOMP_PATCH reproduces its vanilla function body exactly.

WHY THIS EXISTS
---------------
A RECOMP_PATCH replaces a whole function, so the vanilla body has to be
reproduced by hand from the decomp. A silently-dropped statement corrupts state
at runtime with no diagnostic - and when the patched function is hot (for
instance func_global_asm_80678BBC, which runs for every actor every frame) the
result is "the game is broken" rather than "one feature is broken".

Reading the two side by side does not scale and does not survive later edits.
This does it mechanically.

HOW IT WORKS
------------
Wrap every added block in the patched source with marker comments:

    /* SS-INSTR BEGIN */
    ... instrumentation or fix ...
    /* SS-INSTR END */

Everything outside the markers must match the decomp body statement for
statement, in order. Marker pairs may be interleaved through the body, which is
what makes this workable for a patch that has to observe several points inside
one function.

Markers are explicit on purpose: an earlier version of this check filtered lines
by keyword instead, and produced a false MISMATCH as soon as an instrumentation
line stopped mentioning one of the keywords. A check that cries wolf on a hot
function is worse than no check, because the next real mismatch gets waved
through.

USAGE
-----
    python tools/ss_verify_patch.py            # verify every registered patch
    python tools/ss_verify_patch.py -v         # also print the compared bodies

Exit codes: 0 all verified, 1 a mismatch, 2 could not run the comparison.

To register a patch, add an entry to PATCHES below.
"""

import argparse
import difflib
import io
import os
import re
import sys

# (patched file, symbol, decomp file, 1-based first/last line of the vanilla body)
PATCHES = [
    ("mods/dk64_splitscreen_main_game/src/splitscreen_main.c",
     "func_global_asm_8072EA90",
     "lib/dk64_decomp/src/global_asm/done/triggers.c", 238, 291),
    ("mods/dk64_splitscreen_main_game/src/ss_padtrace.c",
     "func_global_asm_80678BBC",
     "lib/dk64_decomp/src/global_asm/code_7CA80.c", 489, 521),
    ("mods/dk64_splitscreen_main_game/src/ss_padtrace.c",
     "func_global_asm_806EE660",
     "lib/dk64_decomp/src/global_asm/code_EFDC0.c", 967, 972),
    ("mods/dk64_splitscreen_main_game/src/ss_padtrace.c",
     "func_global_asm_806EE700",
     "lib/dk64_decomp/src/global_asm/code_EFDC0.c", 981, 986),
    # 2026-11-25 sound fixes (patches_ui.c): emitters from the nearest camera, room
    # ambience for any player's chunk, banana-bunch sound in co-op.
    ("patches/patches_ui.c",
     "func_global_asm_80603340",
     "lib/dk64_decomp/src/global_asm/code_6710.c", 485, 503),
    ("patches/patches_ui.c",
     "func_global_asm_80664044",
     "lib/dk64_decomp/src/global_asm/code_68AA0.c", 67, 98),
    ("patches/patches_ui.c",
     "func_global_asm_806F58A0",
     "lib/dk64_decomp/src/global_asm/code_F9450.c", 443, 488),
    # 2026-11-27 Tag Barrel 6th (Krusha) slot name.
    ("patches/patches_ui.c",
     "func_global_asm_80683A80",
     "lib/dk64_decomp/src/global_asm/code_80150.c", 1281, 1291),
    # 2026-11-27 Gorilla Gone works for Krusha (Chunky's double).
    ("patches/patches_ui.c",
     "func_global_asm_806F1250",
     "lib/dk64_decomp/src/global_asm/code_F56F0.c", 361, 372),
    # 2026-11-28 ... and its end stops the song it started for him.
    ("patches/patches_ui.c",
     "func_global_asm_806F12FC",
     "lib/dk64_decomp/src/global_asm/code_F56F0.c", 374, 381),
    # 2026-11-28 visual audit: first-person overlays' tile viewport gets the TILED alignment.
    ("patches/patches_ui.c",
     "func_global_asm_806FEDB0",
     "lib/dk64_decomp/src/global_asm/code_103AB0.c", 32, 48),
    # 2026-11-28 player-2-4 audit: size-filtered walls test the colliding Kong, not player 1.
    ("patches/patches_ui.c",
     "func_global_asm_80672CBC",
     "lib/dk64_decomp/src/global_asm/code_70FD0.c", 1789, 1840),
    # 2026-12-08 co-op bosses: the boss door opens when ANY player is the boss Kong.
    ("patches/patches_ui.c",
     "func_global_asm_8064EB9C",
     "lib/dk64_decomp/src/global_asm/propScripts.c", 3272, 3280),
    # 2026-12-08 minigame relay: a failed attempt reloads the game for the next co-op player.
    ("patches/patches_ui.c",
     "func_global_asm_805FF898",
     "lib/dk64_decomp/src/global_asm/code_3C10.c", 494, 506),
    # 2026-12-20 co-op Baboon Blast: Crystal Caves' fall test watches every player in play.
    ("patches/patches_ui.c",
     "func_global_asm_80645700",
     "lib/dk64_decomp/src/global_asm/propScripts.c", 735, 767),
    # 2026-12-20 Kongs carry Kongs: the throw message of a carried player is noted.
    ("patches/patches_ui.c",
     "func_global_asm_8067A784",
     "lib/dk64_decomp/src/global_asm/code_7CA80.c", 1070, 1078),
    # 2026-12-20 Kongs carry Kongs: a thrown Kong's knockback runs at the barrel's speed.
    ("patches/patches_ui.c",
     "func_global_asm_806D6F64",
     "lib/dk64_decomp/src/global_asm/code_D78D0.c", 1475, 1497),
]


def find_repo():
    cur = os.path.abspath(os.path.dirname(__file__))
    for _ in range(6):
        if (os.path.isfile(os.path.join(cur, "us.toml")) and
                os.path.isdir(os.path.join(cur, "RecompiledFuncs"))):
            return cur
        parent = os.path.dirname(cur)
        if parent == cur:
            break
        cur = parent
    print("could not locate the repo root", file=sys.stderr)
    sys.exit(2)


def statements(lines, strip_markers):
    """Reduce to an ordered list of code statements.

    Comments, blank lines and bare braces are dropped - they carry no semantics
    and differ freely in formatting. When strip_markers is set, everything
    between SS-INSTR BEGIN/END is removed as well."""
    out, skipping = [], False
    for raw in lines:
        s = raw.strip()
        if strip_markers:
            if "SS-INSTR BEGIN" in s:
                skipping = True
                continue
            if "SS-INSTR END" in s:
                skipping = False
                continue
            if skipping:
                continue
        if not s or s.startswith(("/*", "*", "//")) or s in ("{", "}"):
            continue
        if re.match(r"^(RECOMP_PATCH|RECOMP_FORCE_PATCH)", s):
            s = re.sub(r"^RECOMP_(FORCE_)?PATCH\s+", "", s)
        out.append(s)
    return out


def extract_patched(text, symbol):
    """The patched function body, from its signature to the closing brace at
    column 0."""
    m = re.search(r"^RECOMP_(?:FORCE_)?PATCH[^\n]*\b%s\b[^\n]*\{" % re.escape(symbol),
                  text, re.M)
    if not m:
        return None
    start = m.start()
    # Walk to the matching closing brace at the start of a line.
    rest = text[start:]
    lines = rest.split("\n")
    body = []
    for i, L in enumerate(lines):
        body.append(L)
        if i > 0 and L.startswith("}"):
            break
    return body


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    repo = find_repo()
    os.chdir(repo)

    failed = 0
    for patched_path, symbol, decomp_path, first, last in PATCHES:
        print("=" * 70)
        print("%s" % symbol)
        print("  patched: %s" % patched_path)
        print("  vanilla: %s:%d-%d" % (decomp_path, first, last))
        try:
            ptext = io.open(patched_path, encoding="utf-8").read()
            vlines = io.open(decomp_path, encoding="utf-8").read().split("\n")[first - 1:last]
        except OSError as e:
            print("  CANNOT READ: %s" % e)
            failed = max(failed, 2)
            continue

        pbody = extract_patched(ptext, symbol)
        if pbody is None:
            print("  NOT FOUND: no RECOMP_PATCH for %s in that file" % symbol)
            failed = max(failed, 2)
            continue

        a = statements(vlines, strip_markers=False)
        b = statements(pbody, strip_markers=True)

        if "SS-INSTR BEGIN" not in "\n".join(pbody):
            print("  NOTE: no SS-INSTR markers found - if this patch adds code,"
                  " wrap it in markers or this check is meaningless.")

        if a == b:
            print("  VERIFIED: %d statements, identical and in order" % len(a))
        else:
            failed = max(failed, 1)
            print("  MISMATCH: vanilla %d statements, patched %d" % (len(a), len(b)))
            for line in difflib.unified_diff(a, b, "vanilla", "patched",
                                             lineterm="", n=1):
                print("    %s" % line)
        if args.verbose:
            print("  --- vanilla ---")
            for x in a:
                print("    %s" % x)
            print("  --- patched (markers stripped) ---")
            for x in b:
                print("    %s" % x)

    print("=" * 70)
    if failed == 0:
        print("ALL PATCHES VERIFIED")
    elif failed == 1:
        print("MISMATCH FOUND - the patched body does not reproduce vanilla.")
    else:
        print("COULD NOT VERIFY - see messages above.")
    return failed


if __name__ == "__main__":
    sys.exit(main())
