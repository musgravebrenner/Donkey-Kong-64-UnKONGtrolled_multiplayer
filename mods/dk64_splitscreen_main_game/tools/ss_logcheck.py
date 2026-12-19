#!/usr/bin/env python3
"""Analyse a DK64 splitscreen telemetry log.

WHY THIS EXISTS
---------------
A play-test produces thousands of log lines. Reading them by eye is slow, and
worse, it is unreliable - several past debugging sessions drew the wrong
conclusion from a log because the interesting three lines were buried, or
because a probe's *silence* was mistaken for evidence.

This tool answers three questions mechanically:

  1. Did any invariant break, and for which player?          -> `check`
  2. How does each player's experience differ from player 1?  -> `players`
  3. Does the multiplayer run still behave like single player? -> `baseline` /
     `diff`, which is the regression check: capture a 1P run once, then diff
     every later multiplayer run against it.

Output is deliberately aggregated and capped. It is meant to be read in full -
by a person or by an AI session - rather than skimmed.

USAGE
-----
    python ss_logcheck.py check     [LOG]            # invariants -> PASS/FAIL
    python ss_logcheck.py players   [LOG]            # player 1 vs 2-4 contrast
    python ss_logcheck.py baseline  [LOG] -o B.json  # capture a 1P reference
    python ss_logcheck.py diff      B.json [LOG]     # MP run vs that reference
    python ss_logcheck.py compare   [LOG]            # Kong Battle vs Adventure
    python ss_logcheck.py report    [LOG]            # all of the above
    python ss_logcheck.py raw       [LOG] -g padid   # grep, but parsed

LOG defaults to %LOCALAPPDATA%\\DK64Recompiled\\dk64_input_debug.log.

RECORD FORMAT
-------------
See mods/dk64_splitscreen_main_game/src/ss_telemetry.h - it owns the format;
this file only consumes it.
"""

import argparse
import json
import os
import sys
from collections import defaultdict, OrderedDict

# Keep in sync with the SS_INV_* defines in src/ss_telemetry.h. The ids are
# numerically stable on purpose so old logs stay readable.
INVARIANTS = {
    1:  ("PTR_NULL",     "active player has no Actor (crash risk)",
         "a=player b=0"),
    2:  ("PTR_ALIAS",    "two players share one Actor (merged input)",
         "a=other player b=actor addr"),
    3:  ("KONG_ALIAS",   "two players are the same Kong in Adventure",
         "a=other player b=kong id"),
    4:  ("PAD_SHARED",   "two players locked to the same pad id",
         "a=other player b=pad id"),
    5:  ("MELON_PARITY", "melon capacity differs across players",
         "a=player0 melons b=this player's melons"),
    6:  ("STUCK",        "player wedged: position frozen out of cutscene",
         "a=frames still b=control_state"),
    7:  ("COUNT_HOST",   "game player count disagrees with host controllers",
         "a=cc_number_of_players b=host effective count"),
    8:  ("GPLAYER_P0",   "gPlayerPointer drifted off player 0",
         "a=gPlayerPointer b=player0 actor"),
    9:  ("EXIST_GAP",    "slot below player count does not exist",
         "a=player b=count"),
    10: ("CS_STALL",     "control_state_progress frozen mid-action",
         "a=control_state b=progress"),
}

# Fields that are shared by design. A difference between players is a bug.
MUST_MATCH = ("melons", "health")
# Fields that legitimately differ per player. Their *sameness* is the suspicious
# signal - two Kongs at identical positions means merged input.
# Names must match the d<name> keys the mod emits in its `cmp` record
# (ss_telemetry.c, ss_compare_to_p0) - "pad", not "padid".
MAY_DIFFER = ("cs", "csp", "pos", "kong", "lock", "pad")


# Map id -> name, generated from lib/dk64_decomp/include/enums.h. Optional: if
# the file is missing everything still works, just with bare numbers.
def load_map_names():
    here = os.path.dirname(os.path.abspath(__file__))
    try:
        with open(os.path.join(here, "map_names.json"), encoding="utf-8") as fh:
            return {int(k): v for k, v in json.load(fh).items()}
    except (OSError, ValueError):
        return {}


MAP_NAMES = load_map_names()


def map_label(mid):
    n = MAP_NAMES.get(mid)
    return "%d %s" % (mid, n) if n else str(mid)


def mode_of(mid):
    """Which game mode a map belongs to.

    Kong Battle / Monkey Smash is the WORKING reference: its pads use the type-9
    path and warp correctly for every player. Adventure is what is under test.
    Splitting the log this way is what lets a single capture contain both sides
    of the comparison."""
    n = MAP_NAMES.get(mid, "")
    # Only MAP_KONG_BATTLE_* are the real multiplayer arenas (107, 109, 190,
    # 192). The MAP_BATTLE_ARENA_* maps - Beaver Brawl, Kritter Karnage and the
    # rest - are ADVENTURE minigames reached from Cranky, not Kong Battle. An
    # earlier version matched "BATTLE_ARENA" anywhere and so labelled Beaver
    # Brawl as the working baseline, which would have produced a nonsense
    # comparison against a map that is part of the broken mode.
    if n.startswith("MAP_KONG_BATTLE"):
        return "KONG_BATTLE"
    if n in ("MAP_MAIN_MENU", "MAP_NINTENDO_LOGO", "MAP_TITLE_SCREEN",
             "MAP_DK_RAP", "MAP_TEST_MAP"):
        return "MENU"
    return "ADVENTURE"


def default_log_path():
    base = os.environ.get("LOCALAPPDATA") or os.path.expanduser("~")
    return os.path.join(base, "DK64Recompiled", "dk64_input_debug.log")


def parse(path):
    """Return (records, stats). Tolerates truncated lines - a ring-buffer
    overrun chops lines mid-write, and silently dropping those would be worse
    than counting them."""
    records = []
    stats = {"lines": 0, "ss": 0, "unparsed": 0, "overruns": 0, "other": 0}

    try:
        fh = open(path, "r", encoding="utf-8", errors="replace")
    except OSError as e:
        print("cannot read log: %s" % e, file=sys.stderr)
        sys.exit(2)

    with fh:
        for line in fh:
            stats["lines"] += 1
            line = line.strip()
            if not line:
                continue
            if "ring buffer overran" in line:
                stats["overruns"] += 1
                continue
            if not line.startswith("[SS]"):
                stats["other"] += 1
                continue

            kv = {}
            ok = True
            for tok in line[4:].split():
                if "=" not in tok:
                    ok = False
                    break
                k, _, v = tok.partition("=")
                kv[k] = v
            # A record is only usable if the mandatory prefix survived.
            if not ok or not all(k in kv for k in ("t", "m", "np", "p", "ev")):
                stats["unparsed"] += 1
                continue

            try:
                kv["t"] = int(kv["t"])
                kv["m"] = int(kv["m"])
                kv["np"] = int(kv["np"])
            except ValueError:
                stats["unparsed"] += 1
                continue

            stats["ss"] += 1
            records.append(kv)

    return records, stats


def as_int(kv, key, default=None):
    try:
        return int(kv[key])
    except (KeyError, ValueError):
        return default


def players_seen(records):
    out = set()
    for r in records:
        if r["p"] != "*":
            try:
                out.add(int(r["p"]))
            except ValueError:
                pass
    return sorted(out)


# --------------------------------------------------------------------------
# check - invariants
# --------------------------------------------------------------------------

def cmd_check(records, stats, args):
    boots = [r for r in records if r["ev"] == "boot"]
    hbs = [r for r in records if r["ev"] == "hb"]
    maps = [r for r in records if r["ev"] == "map"]
    invs = [r for r in records if r["ev"] == "INV"]
    oks = [r for r in records if r["ev"] == "INVOK"]
    divs = [r for r in records if r["ev"] == "DIVERGE"]

    print("=" * 72)
    print("TELEMETRY CHECK")
    print("=" * 72)
    print("log lines          : %d" % stats["lines"])
    print("[SS] records       : %d" % stats["ss"])
    if stats["unparsed"]:
        print("truncated records  : %d (ring-buffer overrun chopped these)"
              % stats["unparsed"])
    if stats["overruns"]:
        print("OVERRUN WARNINGS   : %d - output was LOST, lower SS_LOG_LEVEL"
              % stats["overruns"])
    print("other log lines    : %d" % stats["other"])

    # Liveness first. This is the "prove the probe fires" rule encoded as code:
    # every conclusion below is only meaningful if the sampler actually ran.
    print()
    if not records:
        print("VERDICT: NO DATA - the telemetry never ran.")
        print("  Check that the mod is loaded and SS_LOG_LEVEL > 0, and that")
        print("  the log path is right. Do NOT read anything else into this.")
        return 2
    if not boots:
        print("WARNING: no 'boot' record. Log may be truncated at the front,")
        print("         or predates the telemetry module.")
    if not hbs and stats["ss"] < 50:
        print("WARNING: no heartbeat and very few records - the capture is")
        print("         probably too short to conclude anything from.")

    frames = max(r["t"] for r in records)
    ps = players_seen(records)
    nps = sorted({r["np"] for r in records})
    print("frames covered     : %d" % frames)
    print("player slots seen  : %s" % (", ".join(str(p) for p in ps) or "none"))
    print("player counts seen : %s" % ", ".join(str(n) for n in nps))
    print("map transitions    : %d" % len(maps))
    if maps:
        seq = []
        for r in maps:
            seq.append(str(r["m"]))
        print("map sequence       : %s" % " -> ".join(seq[:20]) +
              (" ..." if len(seq) > 20 else ""))

    # Invariant results.
    print()
    print("-" * 72)
    print("INVARIANTS")
    print("-" * 72)

    by_id = defaultdict(list)
    for r in invs:
        by_id[as_int(r, "id", -1)].append(r)
    recovered = defaultdict(set)
    for r in oks:
        recovered[as_int(r, "id", -1)].add(r["p"])

    failed = 0
    for iid in sorted(INVARIANTS):
        name, desc, ctx = INVARIANTS[iid]
        hits = by_id.get(iid, [])
        if not hits:
            print("  PASS  %-13s %s" % (name, desc))
            continue
        failed += 1
        who = OrderedDict()
        for r in hits:
            who.setdefault(r["p"], []).append(r)
        print("  FAIL  %-13s %s" % (name, desc))
        print("        %s" % ctx)
        for p, rs in who.items():
            first = rs[0]
            tag = "p%s" % p if p != "*" else "session"
            cleared = " (recovered later)" if p in recovered.get(iid, ()) else ""
            print("        %-8s %d occurrence(s), first at t=%d m=%d "
                  "a=%s b=%s%s"
                  % (tag, len(rs), first["t"], first["m"],
                     first.get("a", "?"), first.get("b", "?"), cleared))

    # Divergences on must-match fields.
    print()
    print("-" * 72)
    print("SHARED-FIELD DIVERGENCE (these must match across players)")
    print("-" * 72)
    if not divs:
        print("  PASS  no divergence on %s" % ", ".join(MUST_MATCH))
    else:
        failed += 1
        agg = defaultdict(list)
        for r in divs:
            agg[(r["p"], r.get("field", "?"))].append(r)
        for (p, field), rs in sorted(agg.items()):
            first = rs[0]
            print("  FAIL  p%s field=%s  %d occurrence(s), first at t=%d: "
                  "p0=%s pn=%s"
                  % (p, field, len(rs), first["t"],
                     first.get("p0", "?"), first.get("pn", "?")))

    # Events that must never appear. Each one names a bug, not a state:
    #   recleak    - something wrote player p's own progress record (records 1-3), which the
    #                per-frame copy from record 0 discards (ss_coop_progress_share, 2026-11-28).
    #                off / 0x5E = Kong, off % 0x5E = field (0 moves, 2 weapon, 6 coins, ...).
    #   p1swapleak - an ss_as_player1_begin without its end, unwound at the next frame (batch 2).
    print()
    print("-" * 72)
    print("MUST-NEVER-APPEAR EVENTS")
    print("-" * 72)
    # recleak can only be emitted while the copy runs; ev=recshare is its once-per-arming
    # liveness line. No recshare = the copy never ran = no evidence either way (rule 4).
    shares = sum(1 for r in records if r["ev"] == "recshare")
    for evname, desc in (("recleak", "a write to a per-player progress record (lost)"),
                         ("p1swapleak", "a player-1 swap left open across a frame")):
        rs = [r for r in records if r["ev"] == evname]
        if not rs:
            if evname == "recleak" and shares == 0:
                print("  NO DATA %-9s the record copy never armed (no ev=recshare) - no "
                      "Adventure co-op in this log, or an old mod" % evname)
            elif evname == "recleak":
                print("  PASS  %-11s none (%s; copy armed %d time(s))" % (evname, desc, shares))
            else:
                print("  PASS  %-11s none (%s)" % (evname, desc))
            continue
        failed += 1
        first = rs[0]
        print("  FAIL  %-11s %d occurrence(s) - %s" % (evname, len(rs), desc))
        for r in rs[:5]:
            extra = " ".join("%s=%s" % (k, v) for k, v in r.items()
                             if k not in ("t", "m", "np", "p", "ev"))
            print("        t=%d m=%d p=%s %s" % (r["t"], r["m"], r["p"], extra))

    # Pad payload trace (ss_padtrace.c). This is the decisive section for the
    # bananaport: it separates "the fill never produced a pad for this player"
    # from "the pad was produced and then lost before the behaviour ran".
    sees = [r for r in records if r["ev"] == "padsee"]
    fills = [r for r in records if r["ev"] == "padfill"]
    gos = [r for r in records if r["ev"] == "warpgo"]
    if sees or fills or gos:
        print()
        print("-" * 72)
        print("PAD PAYLOAD TRACE (per-player, ss_padtrace.c)")
        print("-" * 72)

        def tally(rs, label):
            by = defaultdict(lambda: defaultdict(int))
            for r in rs:
                occ = as_int(r, "occ", 0)
                ty = as_int(r, "type", 0)
                if occ:
                    by[r["p"]][ty] += 1
            print("  %s:" % label)
            if not by:
                print("      no player ever had an occupied pad here")
                return by
            for p in sorted(by):
                types = ", ".join("type%d x%d" % (t, n)
                                  for t, n in sorted(by[p].items()))
                print("      p%s: %s" % (p, types))
            return by

        fill_by = tally(fills, "FILL produced a pad for")
        see_by = tally(sees, "BEHAVIOUR saw a pad for")

        print("  ENTERED a warp state (0x52 bananaport / 0x54 Kong Battle pad):")
        if not gos:
            print("      nobody")
        else:
            cnt = defaultdict(int)
            for r in gos:
                cnt[r["p"]] += 1
            for p in sorted(cnt):
                print("      p%s x%d" % (p, cnt[p]))

        # The diagnosis, stated outright.
        print()
        print("  DIAGNOSIS:")
        warped = {r["p"] for r in gos}
        # Captures from before the 2026-10-26 gate fix logged padfill/padsee
        # only when the TYPE changed, so an occupancy flip with an unchanged
        # type was never written. The tell: some slot has records but never an
        # occ=0 -> occ=1 pair. Say so rather than diagnose off a blind probe.
        occs = defaultdict(set)
        for r in fills + sees:
            occs[r["p"]].add(as_int(r, "occ", 0))
        if any(len(v) < 2 for v in occs.values()):
            print("      NOTE: a slot never shows both occ=0 and occ=1. If this log")
            print("      predates the (occ,type) change gate, 'NEVER produced' below")
            print("      is unproven - the old gate could not record it.")
        for p in sorted(set(fill_by) | set(see_by) | warped):
            if p not in fill_by:
                print("      p%s: fill NEVER produced a pad -> the bug is in pad"
                      " detection for this player, not in sharing." % p)
            elif p not in see_by:
                print("      p%s: fill produced a pad but the behaviour never saw"
                      " one -> payload lost before the behaviour."
                      " Set s_pad_percplayer_enabled = 1." % p)
            elif p not in warped:
                print("      p%s: behaviour saw a pad but never entered the warp"
                      " state -> loss is downstream of the fill." % p)
            else:
                print("      p%s: full chain works (fill -> see -> warp)." % p)

    # Pad-warp attribution. Emitted engine-side by ss_log_padwarp (the us.toml
    # identity hook), so it shows whether the hook fired at all and who each
    # warp resolved to - which is the direct test of that fix.
    warps = [r for r in records if r["ev"] == "padwarp"]
    print()
    print("-" * 72)
    print("PAD WARP ATTRIBUTION (engine-side identity hook)")
    print("-" * 72)
    if not warps:
        print("  no padwarp records.")
        print("  Either no pad warp was attempted, or the us.toml hook did not")
        print("  fire. Do NOT read this as 'the hook is broken' without first")
        print("  confirming the play-test actually stepped on a pad.")
    else:
        by_player = defaultdict(int)
        strong = 0
        props = set()
        for r in warps:
            by_player[r["p"]] += 1
            if as_int(r, "strong") == 1:
                strong += 1
            pid = as_int(r, "prop")
            if pid is not None:
                props.add(pid)
        print("  %d warp emission(s), %d prop id(s): %s"
              % (len(warps), len(props),
                 ", ".join(str(x) for x in sorted(props)[:16])))
        print("  %d resolved by the strong test (lock engaged + prop id match)"
              % strong)
        for p in sorted(by_player, key=lambda k: (k == "*", k)):
            label = ("unresolved -> vanilla player 1" if p == "*"
                     else "resolved to player %s" % p)
            print("    %-32s %d" % (label, by_player[p]))
        # via= / linked= arrived with the 2026-10-26 trigger-chain fix; older
        # captures simply lack them.
        vias = defaultdict(int)
        linked = set()
        for r in warps:
            v = as_int(r, "via")
            if v is not None:
                vias[v] += 1
            lk = as_int(r, "linked")
            if lk is not None and lk >= 0:
                linked.add(lk)
        if vias:
            # Codes from the us.toml hook (2026-10-26 state-write version).
            names = {-1: "no match", 0: "own object", 1: "own object",
                     2: "standing pad writes this emitter's state",
                     3: "emitter reads standing pad (0x31)"}
            print("  matched via: " + ", ".join(
                "%s x%d" % (names.get(v, "via=%d" % v), n)
                for v, n in sorted(vias.items())))
            print("  linked object ids seen: %s"
                  % (", ".join(str(x) for x in sorted(linked)) or "none"))
        if "*" in by_player and len(by_player) == 1:
            print("  WARNING: every warp was unresolved. The identity test never")
            print("           matched a player. Compare the warp's prop= with the")
            print("           padid= of whoever was on a pad at the time, and read")
            print("           the PROP-SCRIPT BLOCKS section for what links them.")

    # The conditions that gate each pad-warp block (ss_log_propblock). These
    # are static script data, so one record per object per map is the whole
    # story - this is where the trigger chain is read rather than guessed.
    blocks = [r for r in records if r["ev"] == "propblock"]
    if blocks:
        print()
        print("-" * 72)
        print("PROP-SCRIPT BLOCKS gating pad warps (opcode 0x49)")
        print("-" * 72)
        print("  op & 0x8000 = negated. 0x02/0x0D = a player is on THIS object;")
        print("  0x31 = another object's script state (a0 = slot in 807F6240).")
        for r in blocks:
            n = as_int(r, "n", 0) or 0
            conds = []
            for c in range(n):
                op = as_int(r, "c%dop" % c)
                if op is None:
                    continue
                neg = "!" if op & 0x8000 else ""
                conds.append("%s0x%02X(%s)" % (neg, op & 0x7FFF,
                                               r.get("c%da" % c, "?")))
            print("  %-26s object %-4s %s"
                  % (map_label(r["m"]), r.get("prop", "?"),
                     " && ".join(conds) or "(no conditions)"))

    print()
    print("=" * 72)
    if failed:
        print("VERDICT: %d check(s) FAILED - see above." % failed)
    else:
        print("VERDICT: all checks PASSED over %d frames, %d players."
              % (frames, len(ps)))
    print("=" * 72)
    return 1 if failed else 0


# --------------------------------------------------------------------------
# players - player 1 versus players 2-4
# --------------------------------------------------------------------------

def build_profiles(records):
    """Per-player reachability profile: what each player actually did.

    Sets rather than timelines, because the question is almost never "when" but
    "at all" - a player who never reaches the warp control_state cannot
    bananaport, and that shows up as a missing set member."""
    prof = defaultdict(lambda: {
        "states": set(),        # control_state values visited
        "progress": set(),      # (control_state, progress) pairs visited
        "pads": set(),          # pad ids ever locked to
        "locks": set(),         # locked_to_pad values seen
        "kongs": set(),
        "maps": set(),
        "actors": set(),
        "melons": set(),
        "health": set(),
        "samples": 0,
        "pos_min": [None, None, None],
        "pos_max": [None, None, None],
    })

    for r in records:
        if r["ev"] != "state" or r["p"] == "*":
            continue
        try:
            p = int(r["p"])
        except ValueError:
            continue
        d = prof[p]
        d["samples"] += 1
        d["maps"].add(r["m"])

        cs = as_int(r, "cs")
        csp = as_int(r, "csp")
        if cs is not None:
            d["states"].add(cs)
            if csp is not None:
                d["progress"].add((cs, csp))
        lock = as_int(r, "lock")
        padid = as_int(r, "padid")
        if lock:
            d["locks"].add(lock)
            if padid is not None and padid >= 0:
                d["pads"].add(padid)
        for key, dest in (("kong", "kongs"), ("mel", "melons"),
                          ("hp", "health")):
            v = as_int(r, key)
            if v is not None:
                d[dest].add(v)
        if "actor" in r:
            d["actors"].add(r["actor"])
        for idx, key in enumerate(("x", "y", "z")):
            v = as_int(r, key)
            if v is None:
                continue
            if d["pos_min"][idx] is None or v < d["pos_min"][idx]:
                d["pos_min"][idx] = v
            if d["pos_max"][idx] is None or v > d["pos_max"][idx]:
                d["pos_max"][idx] = v
    return prof


def travel(d):
    span = 0
    for lo, hi in zip(d["pos_min"], d["pos_max"]):
        if lo is not None and hi is not None:
            span += hi - lo
    return span


def cmd_players(records, stats, args):
    prof = build_profiles(records)
    cmps = [r for r in records if r["ev"] == "cmp"]

    print("=" * 72)
    print("PLAYER CONTRAST - player 0 is the reference")
    print("=" * 72)

    if not prof:
        print("no per-player state records. Either the run was single player")
        print("with SS_LOG_LEVEL < 2, or the sampler did not run.")
        return 2

    ps = sorted(prof)
    print("%-22s %s" % ("metric", "  ".join("p%d" % p for p in ps)))
    print("-" * 72)

    def row(label, fn):
        print("%-22s %s" % (label,
                            "  ".join(str(fn(prof[p])).rjust(2) for p in ps)))

    row("state samples", lambda d: d["samples"])
    row("control_states", lambda d: len(d["states"]))
    row("cs/progress pairs", lambda d: len(d["progress"]))
    row("distinct pads used", lambda d: len(d["pads"]))
    row("maps visited", lambda d: len(d["maps"]))
    row("kongs played", lambda d: len(d["kongs"]))
    row("distinct actors", lambda d: len(d["actors"]))
    row("position span", travel)

    if 0 not in prof:
        print()
        print("player 0 never sampled - cannot contrast.")
        return 2

    ref = prof[0]
    print()
    print("-" * 72)
    print("WHAT PLAYER 0 COULD DO THAT OTHERS COULD NOT")
    print("-" * 72)
    print("This is the core asymmetry check. A control_state or pad that")
    print("player 0 reached and player N never did is a capability player N")
    print("is missing - the bananaport bug looked exactly like this.")
    print()

    any_gap = False
    for p in ps:
        if p == 0:
            continue
        d = prof[p]
        gaps = []
        missing_states = sorted(ref["states"] - d["states"])
        extra_states = sorted(d["states"] - ref["states"])
        missing_pads = sorted(ref["pads"] - d["pads"])
        if missing_states:
            gaps.append("control_states never reached: %s"
                        % ", ".join(str(x) for x in missing_states[:12]))
        if missing_pads:
            gaps.append("pads never used: %s"
                        % ", ".join(str(x) for x in missing_pads[:12]))
        if extra_states:
            gaps.append("control_states ONLY this player reached: %s"
                        % ", ".join(str(x) for x in extra_states[:12]))
        if ref["melons"] != d["melons"]:
            gaps.append("melon values differ: p0=%s p%d=%s"
                        % (sorted(ref["melons"]), p, sorted(d["melons"])))
        span_ref, span_p = travel(ref), travel(d)
        if span_ref > 0 and span_p * 4 < span_ref:
            gaps.append("moved far less than p0 (%d vs %d) - possibly wedged"
                        % (span_p, span_ref))
        if d["actors"] & ref["actors"]:
            gaps.append("SHARES an Actor address with p0 - merged input")

        if gaps:
            any_gap = True
            print("  p%d:" % p)
            for g in gaps:
                print("      - %s" % g)
        else:
            print("  p%d: no capability gap versus p0" % p)

    if not any_gap:
        print()
        print("  No asymmetries found.")

    # The cmp records carry the "are they moving together" signal.
    if cmps:
        print()
        print("-" * 72)
        print("MOVEMENT INDEPENDENCE (from periodic cmp records)")
        print("-" * 72)
        print("dpos=1 means this player's position differs from p0's. If dpos")
        print("is 0 for long stretches while both are being driven, the two")
        print("Kongs are moving together - the merged-input signature.")
        print()
        agg = defaultdict(lambda: defaultdict(int))
        for r in cmps:
            for f in MAY_DIFFER:
                v = as_int(r, "d" + f)
                if v is not None:
                    agg[r["p"]]["d" + f] += v
            agg[r["p"]]["n"] += 1
        for p in sorted(agg):
            n = agg[p]["n"]
            parts = []
            for f in MAY_DIFFER:
                k = "d" + f
                pct = (100 * agg[p][k] // n) if n else 0
                parts.append("%s=%d%%" % (f, pct))
            print("  p%s over %d samples differed: %s" % (p, n, " ".join(parts)))
    return 0


# --------------------------------------------------------------------------
# baseline / diff - the single-player regression check
# --------------------------------------------------------------------------

def profile_to_json(d):
    return {
        "states": sorted(d["states"]),
        "progress": sorted("%d:%d" % t for t in d["progress"]),
        "pads": sorted(d["pads"]),
        "locks": sorted(d["locks"]),
        "kongs": sorted(d["kongs"]),
        "maps": sorted(d["maps"]),
        "melons": sorted(d["melons"]),
        "health": sorted(d["health"]),
        "samples": d["samples"],
        "span": travel(d),
    }


def cmd_baseline(records, stats, args):
    prof = build_profiles(records)
    nps = sorted({r["np"] for r in records})

    if not prof or 0 not in prof:
        print("no player-0 state records - nothing to capture.", file=sys.stderr)
        return 2
    if nps != [1]:
        print("WARNING: this log contains player counts %s, not just [1]."
              % nps)
        print("         A baseline should come from a SINGLE PLAYER run so it")
        print("         represents unmodified behaviour. Capturing anyway.")

    out = {
        "kind": "dk64-splitscreen-1p-baseline",
        "version": 1,
        "frames": max(r["t"] for r in records),
        "player_counts": nps,
        "maps": sorted({r["m"] for r in records}),
        "profile": profile_to_json(prof[0]),
    }
    dest = args.out or "tools/baselines/singleplayer.json"
    os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
    with open(dest, "w", encoding="utf-8") as fh:
        json.dump(out, fh, indent=2, sort_keys=True)
    print("baseline written to %s" % dest)
    print("  frames    : %d" % out["frames"])
    print("  maps      : %s" % ", ".join(str(m) for m in out["maps"][:20]))
    print("  states    : %s" % ", ".join(str(s) for s in
                                          out["profile"]["states"][:24]))
    print("  pads used : %s" % ", ".join(str(s) for s in
                                          out["profile"]["pads"][:24]))
    print()
    print("Diff a later multiplayer run against it with:")
    print("  python ss_logcheck.py diff %s" % dest)
    return 0


def cmd_diff(records, stats, args):
    try:
        with open(args.baseline, "r", encoding="utf-8") as fh:
            base = json.load(fh)
    except OSError as e:
        print("cannot read baseline: %s" % e, file=sys.stderr)
        return 2

    bp = base.get("profile", {})
    b_states = set(bp.get("states", []))
    b_pads = set(bp.get("pads", []))
    b_maps = set(base.get("maps", []))

    prof = build_profiles(records)
    if not prof:
        print("no per-player records in this log - nothing to diff.",
              file=sys.stderr)
        return 2

    print("=" * 72)
    print("SINGLE-PLAYER REGRESSION DIFF")
    print("=" * 72)
    print("baseline : %s (%d frames, 1P)" % (args.baseline,
                                             base.get("frames", 0)))
    print("this run : %d frames, player counts %s"
          % (max(r["t"] for r in records),
             sorted({r["np"] for r in records})))
    print()
    print("The question this answers: does each player in the multiplayer run")
    print("get the same experience single player had? Anything the baseline")
    print("did that a player cannot do is a splitscreen regression.")
    print()

    # Only compare on maps both runs actually visited - a state that only
    # exists on a map this run never loaded is not a regression.
    run_maps = {r["m"] for r in records}
    shared_maps = b_maps & run_maps
    if not shared_maps:
        print("NOTE: the baseline and this run share no maps (%s vs %s)."
              % (sorted(b_maps)[:8], sorted(run_maps)[:8]))
        print("      The comparison below is therefore weak - re-capture a")
        print("      baseline on the same maps for a meaningful diff.")
    else:
        print("maps in common: %s" % ", ".join(str(m) for m in
                                                sorted(shared_maps)[:20]))
    print()

    worst = 0
    for p in sorted(prof):
        d = prof[p]
        missing_states = sorted(b_states - d["states"])
        missing_pads = sorted(b_pads - d["pads"])
        print("-" * 72)
        print("player %d" % p)
        print("-" * 72)
        if not missing_states and not missing_pads:
            print("  MATCHES baseline: reached every control_state and pad")
            print("  that single player did.")
        else:
            worst = max(worst, 1)
            if missing_states:
                print("  MISSING control_states vs single player: %s"
                      % ", ".join(str(s) for s in missing_states[:16]))
                print("     -> this player cannot do something 1P could.")
            if missing_pads:
                print("  MISSING pads vs single player: %s"
                      % ", ".join(str(s) for s in missing_pads[:16]))
                print("     -> this player never engaged a pad 1P did.")
        extra = sorted(d["states"] - b_states)
        if extra:
            print("  states not in baseline: %s"
                  % ", ".join(str(s) for s in extra[:16]))
            print("     (may just be content the baseline run never touched)")
        if bp.get("melons") and sorted(d["melons"]) != bp["melons"]:
            print("  melon values differ from baseline: base=%s run=%s"
                  % (bp["melons"], sorted(d["melons"])))

    print()
    print("=" * 72)
    print("VERDICT: %s" % ("REGRESSIONS FOUND (see MISSING lines)" if worst
                           else "no capability regressions versus single player"))
    print("=" * 72)
    return worst


# --------------------------------------------------------------------------
# compare - Kong Battle (working) versus Adventure (under test)
# --------------------------------------------------------------------------

def pad_chain(records, want_mode):
    """For one mode, per player: did the fill produce a pad, did the behaviour
    see one, did the player actually warp."""
    chain = defaultdict(lambda: {"fill": defaultdict(int),
                                 "see": defaultdict(int),
                                 "warp": 0, "types": set(), "maps": set()})
    for r in records:
        if r["p"] == "*" or mode_of(r["m"]) != want_mode:
            continue
        ev = r["ev"]
        if ev not in ("padfill", "padsee", "warpgo"):
            continue
        d = chain[r["p"]]
        d["maps"].add(r["m"])
        if ev == "warpgo":
            d["warp"] += 1
            continue
        if as_int(r, "occ", 0):
            ty = as_int(r, "type", 0)
            d["fill" if ev == "padfill" else "see"][ty] += 1
            d["types"].add(ty)
    return chain


def cmd_compare(records, stats, args):
    print("=" * 72)
    print("MODE COMPARISON - Kong Battle / Monkey Smash as the working baseline")
    print("=" * 72)
    print("Kong Battle pads warp correctly for every player, so its pad chain is")
    print("what a HEALTHY one looks like. Adventure is the case under test. A")
    print("stage present for a player in Kong Battle but absent in Adventure is")
    print("the stage where Adventure breaks.")
    print()

    modes = defaultdict(lambda: defaultdict(int))
    for r in records:
        modes[mode_of(r["m"])][r["m"]] += 1
    print("maps by mode in this capture:")
    for mode in ("KONG_BATTLE", "ADVENTURE", "MENU"):
        if mode not in modes:
            print("  %-12s (none)" % mode)
            continue
        print("  %-12s %s" % (mode, ", ".join(map_label(m)
                                              for m in sorted(modes[mode]))))

    kb = pad_chain(records, "KONG_BATTLE")
    adv = pad_chain(records, "ADVENTURE")

    if not kb and not adv:
        print()
        print("No pad-trace records in this capture at all.")
        print("Either ss_padtrace.c is not in the deployed build, or no player")
        print("stepped on a pad. Do not infer anything else from this.")
        return 2

    for label, chain in (("KONG_BATTLE (working baseline)", kb),
                         ("ADVENTURE (under test)", adv)):
        print()
        print("-" * 72)
        print(label)
        print("-" * 72)
        if not chain:
            print("  no pad activity recorded in this mode")
            continue
        print("  %-4s %-22s %-22s %s" % ("plr", "fill produced",
                                         "behaviour saw", "warped"))
        for pl in sorted(chain):
            d = chain[pl]
            f = ", ".join("t%d x%d" % (t, n)
                          for t, n in sorted(d["fill"].items())) or "-"
            v = ", ".join("t%d x%d" % (t, n)
                          for t, n in sorted(d["see"].items())) or "-"
            print("  p%-3s %-22s %-22s %d" % (pl, f, v, d["warp"]))

    if not kb:
        print()
        print("NOTE: no Kong Battle pad activity captured, so there is no")
        print("      baseline to compare against. Play a Monkey Smash round,")
        print("      step on a pad as each player, then re-run.")
        return 2
    if not adv:
        print()
        print("NOTE: no Adventure pad activity captured - nothing under test.")
        return 2

    print()
    print("-" * 72)
    print("WHERE ADVENTURE DIVERGES FROM THE BASELINE")
    print("-" * 72)
    for pl in sorted(set(kb) | set(adv)):
        k, a = kb.get(pl), adv.get(pl)
        if not k:
            print("  p%s: no Kong Battle data - cannot compare this player." % pl)
            continue
        if not a:
            print("  p%s: works in Kong Battle, NO Adventure pad activity at all."
                  % pl)
            continue
        stages = []
        if k["fill"] and not a["fill"]:
            stages.append("FILL: produces a pad in Kong Battle but never in "
                          "Adventure -> pad detection itself differs by mode")
        if k["see"] and not a["see"]:
            stages.append("SEE: behaviour sees a pad in Kong Battle but never "
                          "in Adventure -> payload lost before the behaviour "
                          "runs; set s_pad_percplayer_enabled = 1")
        if k["warp"] and not a["warp"]:
            stages.append("WARP: warps in Kong Battle but never in Adventure "
                          "-> loss is downstream of the fill")
        if stages:
            print("  p%s:" % pl)
            for st in stages:
                print("      - %s" % st)
        else:
            print("  p%s: reaches every stage in both modes." % pl)
        if k["types"] != a["types"]:
            print("      pad types differ: Kong Battle %s vs Adventure %s"
                  % (sorted(k["types"]), sorted(a["types"])))
            print("      (type 9 = Kong Battle pads, type 5 = Adventure")
            print("       bananaports - genuinely different dispatch paths)")
    return 0


# --------------------------------------------------------------------------
# raw - parsed grep
# --------------------------------------------------------------------------

def cmd_raw(records, stats, args):
    n = 0
    for r in records:
        if args.event and r["ev"] != args.event:
            continue
        if args.player is not None and r["p"] != str(args.player):
            continue
        if args.grep and not any(args.grep in "%s=%s" % (k, v)
                                 for k, v in r.items()):
            continue
        print(" ".join("%s=%s" % (k, r[k]) for k in
                       ("t", "m", "np", "p", "ev")) + " " +
              " ".join("%s=%s" % (k, v) for k, v in r.items()
                       if k not in ("t", "m", "np", "p", "ev")))
        n += 1
        if args.limit and n >= args.limit:
            print("... (limit %d reached)" % args.limit)
            break
    if n == 0:
        print("no matching records.")
    return 0


def main():
    ap = argparse.ArgumentParser(
        description="Analyse a DK64 splitscreen telemetry log.")
    ap.add_argument("command",
                    choices=["check", "players", "baseline", "diff", "report",
                             "compare", "raw"])
    ap.add_argument("args", nargs="*",
                    help="for `diff`, the baseline json; then the log path")
    ap.add_argument("-o", "--out", help="output path for `baseline`")
    ap.add_argument("-e", "--event", help="raw: filter by ev=")
    ap.add_argument("-p", "--player", type=int, help="raw: filter by player")
    ap.add_argument("-g", "--grep", help="raw: substring match on any key=value")
    ap.add_argument("-n", "--limit", type=int, default=200,
                    help="raw: max records to print (default 200)")
    args = ap.parse_args()

    rest = list(args.args)
    if args.command == "diff":
        if not rest:
            ap.error("diff needs a baseline json path")
        args.baseline = rest.pop(0)
    log = rest.pop(0) if rest else default_log_path()

    records, stats = parse(log)
    print("log: %s" % log)
    print()

    if args.command == "check":
        return cmd_check(records, stats, args)
    if args.command == "players":
        return cmd_players(records, stats, args)
    if args.command == "baseline":
        return cmd_baseline(records, stats, args)
    if args.command == "diff":
        return cmd_diff(records, stats, args)
    if args.command == "compare":
        return cmd_compare(records, stats, args)
    if args.command == "raw":
        return cmd_raw(records, stats, args)
    if args.command == "report":
        a = cmd_check(records, stats, args)
        print()
        b = cmd_players(records, stats, args)
        print()
        c = cmd_compare(records, stats, args)
        return max(a, b, c)
    return 0


if __name__ == "__main__":
    sys.exit(main())
