# Splitscreen debugging playbook

Start here when something is broken. This is the operational document: the rules that keep an
investigation honest, the symptom table, and the dead ends that are already closed.

---

## The six rules

Each of these was learned by losing at least one play-test cycle.

### 1. Prove the probe fires before believing its silence

Three separate probes produced wrong conclusions because "no output" was read as "the code never
runs":

- `[pad]` sampled the shared pad record from the frame-top callback. The record is filled and
  consumed *inside* the game update, so it could never have logged anything.
- `[padc]` was placed on `func_global_asm_806E2F3C`, which is **never called**. Its silence was
  treated as data until the real call site was found.
- `[pad]` and `[warp]` were both gated on `s_we_forced_multiplayer`, which is 0 in Kong Battle — so
  they instrumented only the *broken* case and made the intended comparison impossible.

The telemetry heartbeat exists to close this off: `ss_logcheck.py check` prints `NO DATA` and tells
you not to infer anything, rather than letting an empty log look like a result.

**When you add instrumentation, gate it so it fires in the WORKING case too.** A comparison needs
both sides.

### 2. Measure the committed value, not the source global

The player-count work failed twice by writing a source global and assuming it took. The map load
*reassigns* `D_global_asm_807FBB64` from a static per-map table, erasing the bit that had just been
set, and a clamp then rewrote the count. What matters is what the game **committed**:
`cc_number_of_players`.

`SS_INV_COUNT_HOST` encodes this — it compares the game's committed count against the host's
effective controller count, i.e. the two ends of the pipeline.

### 3. Verify the deployed artefact before asking for a test

A `cp` that failed with "Device or resource busy" once led to a full cycle spent testing the
previous build. `ss_deploy.py` refuses to report success unless the deployed md5 matches the built
md5, and refuses to touch files at all while the game is running.

Also: **a `us.toml` edit does nothing until `N64Recomp.exe us.toml` is re-run.** CMake globs
`RecompiledFuncs/`. `ss_deploy.py --check` will tell you if that is stale.

### 4. Do not grep the built exe for a new string literal as a freshness check

Clang unrolls an inlined byte-push loop into immediate stores, so a newly added literal is genuinely
absent from a *correct* build. Use `llvm-nm` on the objects instead — the definition shows as `T`,
the reference from `RecompiledFuncs/` as `U`.

### 5. Kong Battle / Monkey Smash is the baseline — always capture both sides

Kong Battle works in multiplayer, warp pads included. It is therefore the reference for what a
*healthy* subsystem looks like, and the fastest route to a root cause is usually to diff the two
paths rather than to study the broken one alone.

This only works if instrumentation fires in **both** modes. Gating a probe on
`s_we_forced_multiplayer` (or on `ss_telemetry_is_adventure()`) instruments only the broken case and
makes the comparison impossible — that mistake has now been made four times on this project,
including in the first version of `ss_padtrace.c`.

**Rule: instrument on `cc_number_of_players >= 2`, not on "are we in Adventure".** Gate the
*behaviour-changing* half to Adventure if you must, so the baseline stays clean, but never the
observation.

`ss_logcheck.py compare` does the contrast automatically. It classifies each map by mode from
`tools/map_names.json` and prints, per player, which stage of the pad chain
(fill → behaviour sees → warps) is reached in each mode — so "works in Kong Battle, absent in
Adventure" names the exact broken stage:

```
  p1:
      - SEE: behaviour sees a pad in Kong Battle but never in Adventure
             -> payload lost before the behaviour runs
```

Note the one genuine difference to expect: Kong Battle pads are type 9 and Adventure bananaports are
type 5, dispatching through different code. The tool calls that out rather than reporting it as a
divergence.

### 6. Prefer identity over proximity

Two thresholds were mis-sized in a row when attributing a pad to a player by distance: `150²`
rejected a real hit at 151 units, and `300²` was then guessed from one session's numbers. Vanilla
itself matches on **identity** (`player->unk10C == prop_id`), and identity has no threshold to tune.
When you find yourself picking a radius, look for the id the engine is already comparing.

---

## Verifying a RECOMP_PATCH

A `RECOMP_PATCH` replaces the whole function, so the vanilla body must be reproduced by hand. A
dropped statement corrupts state at runtime with no diagnostic — and when the patched function is
hot (`func_global_asm_80678BBC` runs for every actor every frame) the symptom is "the game is
broken", not "one feature is broken".

Wrap every added block in marker comments and let the tool check the rest:

```c
/* SS-INSTR BEGIN */
u8 ss_slot = 0xFF;
/* SS-INSTR END */
```

```bash
python mods/dk64_splitscreen_main_game/tools/ss_verify_patch.py
```

It compares everything outside the markers against the decomp statement for statement and prints a
diff on mismatch. `ss_deploy.py` runs it before every mod build and refuses to build on failure.
Register a new patch by adding its (file, symbol, decomp file, line range) to `PATCHES`.

Markers are explicit on purpose: an earlier version filtered lines by keyword and produced a false
mismatch as soon as an instrumentation line stopped mentioning one of them. A check that cries wolf
on a hot function is worse than none, because the next real mismatch gets waved through.

## Symptom table

| Symptom | Look at first | Notes |
|---|---|---|
| Only player 1 can do X | A hardcoded `character_change_array[0]` or a `gPlayerPointer` read in actor context | The single most common shape. `ss_logcheck.py players` shows it as a missing control_state |
| Both controllers drive one Kong | `SS_INV_PTR_ALIAS`; host-side merge mode | Merge mode ORs every controller and ignores `controller_num`. The mod leaves it on for menus |
| A player is frozen / walks forever | `is_autowalking`; `SS_INV_STUCK` | The autowalk never terminates in splitscreen: its completion test measures `D_global_asm_807FD710` (last player's Kong) while the script drives pad slot 0 |
| Player stuck mid-action (barrel, warp, shop) | `SS_INV_CS_STALL` | `control_state_progress` frozen in a non-zero `control_state` |
| Player 2's stick moves both cameras | `cc_player_index` used in actor context | Use the camera's own owner, `CaaD->unkFB`. `cc_player_index` is stale outside the player pass |
| Wrong Kong attributed (shop, cutscene) | `cc_player_index` at a loading-zone/trigger | The trigger actor spawns *before* players, so it holds the previous frame's last player |
| Inventory differs between players | `SS_INV_MELON_PARITY`, `DIVERGE` records | Inventory is deliberately shared via `PlayerProgress` record 0 |
| Half the screen black | A renderer that sets a full-screen scissor and restores it to `character_change_array[0]` | `func_global_asm_8070770C` still does this on interior maps — a known follow-up |
| Cutscene double-fires or freezes | `D_global_asm_8076A0B1` bit `0x10` | `func_global_asm_8061CB50` is `(is_cutscene_active == 1) \|\| (flags & 0x10)` with ~40 call sites. Release `0x10` only where the autowalk cancel happens, never blanket-clear it |
| Can't enter an area | The shared `not_in_zone` byte; `global_properties_bitfield` bit `0x400` | A Kong parked on a foreign door's pad pins that trigger for everyone |
| Distance-rendered objects float | See the eliminated list below | Five hypotheses already closed |

---

## Closed dead ends — do not re-investigate

### Bananaport

- **The sparkle actor and its owner both work.** The patched `func_global_asm_8069B3FC` runs
  (reports `actor=60` = `ACTOR_BANAPORTER`), reaches its `case 1`, pumps the owner, and walks its own
  progress 0→4. The `unk11C` owner plant works (`owner=1`).
- Across 139 logged warps, `owner` was 1 every time and 2 never — player 2 never initiates one.
- **"Reuse Monkey Smash's implementation" is not available.** `lib/dk64_decomp/src/multiplayer/` has
  no warp code, and Kong Battle never spawns `ACTOR_BANAPORTER`. It does have real working pads, on
  the type-9 path.
- `locked_to_pad` alone is **not** a reliable "is on a pad" test: measurement found an on-pad player
  reading `lock=0 d2=600` while a far player read `lock=1 d2=525276`. `unk10C` is the identity; the
  lock byte is only a tie-breaker.

### Floating objects

Five hypotheses eliminated:

1. **RT64 interpolation** — ruled out by the user's framerate test.
2. **Aspect-ratio handling** — ruled out by the user's aspect test.
3. **Per-viewport cull position** — `probe4` showed correct, distinct values per viewport.
4. **Fluid caching** — `func_global_asm_80660070` reads no camera state across 697 lines.
5. **Hardcoded sprite bounds** — the single caller passes a UI element's bounds.
6. **`MTXTAG_VIEWPORT_STRIDE`** — exonerated by user testing.

The one measurement left: whether `func_global_asm_80626F8C` returns viewport-local or full-screen
coordinates, compared against `D_global_asm_807F735A` / `807F735E`, inside
`func_global_asm_80658E8C`.

### Other

- **The osCont layer is fine.** `osContInit` reports bitpattern `0x0F` and all four `OSContPad`s are
  filled every frame. The hypothesis that the runtime under-reports controllers is disproven.
- **Force-loading the `.multiplayer` overlay on Adventure maps is not an option.** It would evict
  `.critter`, and that actor's init zeroes all four `PlayerProgress` records to install Kong Battle
  defaults. The mod skips the Kong Battle manager actor instead.

---

## Adding instrumentation

Use `ss_telemetry_event()` rather than a bare `recomp_printf`, so the record is parseable and
carries player attribution:

```c
#include "ss_telemetry.h"

/* player index, or 0xFF for shared state (prints as p=*) */
ss_telemetry_event(player, "padwarp", "propid", prop_id, "chosen", chosen);
```

That emits:

```
[SS] t=1234 m=7 np=2 p=1 ev=padwarp propid=5 chosen=1
```

which `ss_logcheck.py raw -e padwarp` will filter and `check` will ignore safely. A line
`ss_logcheck.py` cannot parse is a line that will end up being read by eye — which is the thing this
framework exists to avoid.

If the new signal is a *condition that should never happen*, add it as an invariant instead (see
[TELEMETRY.md](TELEMETRY.md) § Adding an invariant). Invariants are latched and get a PASS/FAIL row,
so a regression re-announces itself automatically in every later session.

---

## Establishing the single-player baseline

The regression check compares each player against how the game behaved **before any of this**. To
capture that reference:

1. Set the mod aside — or simply play a map with one Kong unlocked, so `cc_number_of_players == 1`.
   The telemetry samples in single player on purpose.
2. Play the area you care about, exercising the mechanics you want protected: warps, barrels, shops,
   pickups.
3. Capture it:

```bash
python mods/dk64_splitscreen_main_game/tools/ss_logcheck.py baseline \
    -o mods/dk64_splitscreen_main_game/tools/baselines/singleplayer.json
```

Then after any multiplayer play-test:

```bash
python mods/dk64_splitscreen_main_game/tools/ss_logcheck.py diff \
    mods/dk64_splitscreen_main_game/tools/baselines/singleplayer.json
```

Anything the baseline did that a player cannot do is reported as a regression. Capture the baseline
on the **same maps** you intend to test — the diff notes when the two runs share no maps and warns
that the comparison is weak, because a control_state that only exists on an unvisited map is not a
regression.

Keep baselines per area (`baselines/japes.json`, `baselines/isles.json`) rather than one global one;
a broader baseline produces more false "missing capability" noise.
