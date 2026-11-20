"""Classify every gPlayerPointer use in the splitscreen-relevant source.

gPlayerPointer is written exactly once, at code_CC800.c:144 inside `if (i == 0)`,
so it is permanently player 0's actor. gCurrentPlayer is set per player by
func_global_asm_8067B100, which func_global_asm_80678BBC calls at the start of
every PLAYER actor's tick (gated on `interactable & 1`).

So the fix for a given use depends on the context the enclosing function runs in:
  A  player context   - gCurrentPlayer is valid; swapping is mechanical and safe
  B  actor behaviour  - gCurrentPlayer is the last player ticked, i.e. stale;
                        needs an owner back-pointer, which is real work
  U  unclear          - needs reading by hand

The discriminator: actor behaviours address themselves through
gCurrentActorPointer. Player-context code addresses the player through
gCurrentPlayer / extra_player_info_pointer / cc_player_index.
"""
import io
import os
import re
import sys

# Repo root: this file lives at mods/dk64_splitscreen_main_game/tools/.
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))

# In scope: maps the splitscreen whitelist actually covers. Bosses, menus,
# races and bonus minigames run on excluded maps, so their uses cannot matter.
SCOPE = [
    os.path.join(ROOT, "lib", "dk64_decomp", "src", "global_asm"),
    os.path.join(ROOT, "lib", "dk64_decomp", "src", "critter"),
    os.path.join(ROOT, "patches"),
]

FUNC_START = re.compile(r"^[A-Za-z_][^;=]*?([A-Za-z_][A-Za-z0-9_]*)\s*\(")


def functions(path):
    """Yield (name, start_line, text) per top-level function. Crude brace
    tracking is enough here: the decomp is consistently formatted, and a
    misattributed boundary only affects how one use is bucketed."""
    with io.open(path, encoding="utf-8", errors="replace") as fh:
        lines = fh.readlines()
    i = 0
    while i < len(lines):
        m = FUNC_START.match(lines[i])
        if not m or lines[i].rstrip().endswith(";"):
            i += 1
            continue
        # Find the opening brace within a few lines (arg lists can wrap).
        j, depth, started = i, 0, False
        while j < len(lines) and j < i + 12 and not started:
            if "{" in lines[j]:
                started = True
                break
            j += 1
        if not started:
            i += 1
            continue
        body, k = [], j
        while k < len(lines):
            depth += lines[k].count("{") - lines[k].count("}")
            body.append(lines[k])
            if depth <= 0:
                break
            k += 1
        yield m.group(1), i + 1, "".join(body)
        i = k + 1


def classify(text):
    actor = "gCurrentActorPointer" in text
    player = ("gCurrentPlayer" in text
              or "extra_player_info_pointer" in text
              or "cc_player_index" in text)
    if actor and not player:
        return "B"
    if player and not actor:
        return "A"
    if actor and player:
        return "AB"   # both present - must be read by hand
    return "U"


rows = []
for base in SCOPE:
    for dirpath, _dirs, files in os.walk(base):
        for fn in files:
            if not fn.endswith(".c"):
                continue
            path = os.path.join(dirpath, fn)
            rel = os.path.relpath(path, ROOT).replace("\\", "/")
            for name, line, text in functions(path):
                n = len(re.findall(r"\bgPlayerPointer\b", text))
                if n == 0:
                    continue
                # An `extern Actor *gPlayerPointer;` line is not a use.
                if re.match(r"^\s*extern[^;]*gPlayerPointer", text.strip()):
                    continue
                rows.append((classify(text), rel, name, line, n))

totals = {}
for cls, _rel, _name, _line, n in rows:
    totals[cls] = totals.get(cls, 0) + n

print("=== uses by class ===")
labels = {
    "A": "A  player context  -> mechanical swap to gCurrentPlayer",
    "B": "B  actor behaviour -> needs an owner back-pointer",
    "AB": "AB both present    -> read by hand",
    "U": "U  unclear         -> read by hand",
}
for cls in ("A", "B", "AB", "U"):
    if cls in totals:
        print("%-4s %4d uses   %s" % (cls, totals[cls], labels[cls]))
print("     %4d total in %d functions" % (sum(totals.values()), len(rows)))

print("\n=== class A: mechanical, ranked by use count ===")
for cls, rel, name, line, n in sorted(
        [r for r in rows if r[0] == "A"], key=lambda r: -r[4]):
    print("  %2d  %s:%d  %s" % (n, rel, line, name))

print("\n=== class AB / U: need reading, ranked ===")
for cls, rel, name, line, n in sorted(
        [r for r in rows if r[0] in ("AB", "U")], key=lambda r: -r[4])[:25]:
    print("  %2d  [%s] %s:%d  %s" % (n, cls, rel, line, name))

print("\n=== class B: owner-pointer work, ranked ===")
for cls, rel, name, line, n in sorted(
        [r for r in rows if r[0] == "B"], key=lambda r: -r[4])[:25]:
    print("  %2d  %s:%d  %s" % (n, rel, line, name))
