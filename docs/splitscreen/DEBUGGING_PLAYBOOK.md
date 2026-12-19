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
| Half the screen black | A renderer that sets a full-screen scissor and restores it to `character_change_array[0]` | `func_global_asm_8070770C` did this on interior chunks, chosen from player 1's chunk. Fixed 2026-11-28 (`ss_interior_backdrop`, ARCHITECTURE.md §8) |
| A screen loses its world (sky only) or its widescreen, only sometimes | A draw inside the tile pass that loads another viewport, or resets the alignment to NONE, and is not undone | The sun sprite did this through `806FEDB0(dl, 0)`. `8062C29C` now re-asserts the tile's TILED viewport after the sky pass. Anything new drawn mid-pass needs the same. ARCHITECTURE.md §8, "How RT64 decides what is wide" |
| Stale or smeared strips at a tile's edges | A FILL or texture rectangle in 4:3 tile coordinates without a rect alignment, mapped into the 4:3 band | Anchor it with `ss_tile_span_begin`/`ss_tile_span_end` (patches_ui.c). Every tile now gets a black widened pre-fill first |
| Cutscene double-fires or freezes | `D_global_asm_8076A0B1` bit `0x10` | `func_global_asm_8061CB50` is `(is_cutscene_active == 1) \|\| (flags & 0x10)` with ~40 call sites. Release `0x10` only where the autowalk cancel happens, never blanket-clear it |
| Can't enter an area | The shared `not_in_zone` byte; `global_properties_bitfield` bit `0x400` | A Kong parked on a foreign door's pad pins that trigger for everyone |
| Distance-rendered objects float | See the eliminated list below | Five hypotheses already closed |
| Something behaves like Kong Battle in co-op (camera, damage, ammo, moves, silent pickups) | A `cc_number_of_players >= 2` or `D_807FBB64 & 0x04000000` test in vanilla code | The mod sets both on Adventure maps. Give that one reader the single-player value with an `ss_adv_split` hook (`us.toml`, "Single-player rules in Adventure co-op"). Never clear the arena bit: the co-op death paths need it. ARCHITECTURE.md §6 |
| A sound is heard only near player 1, or pans with player 1's view | A listener read of `character_change_array[0]` | See the listener table in ARCHITECTURE.md §6. Music and echo follow player 1 by decision; loops and room ambience now follow the nearest camera |
| Players 2-4 lack a move, weapon, upgrade or count that player 1 has; or a pickup by players 2-4 doesn't count | A direct read or write of `D_807FC950[player]` (per-player progress record) instead of record 0 / `D_807FD568` | Records 1-3 are a per-frame copy of record 0 (`ss_coop_progress_share`), so reads should be right. A write lands in records 1-3 and is lost: the log shows `ev=recleak off=..` (offset `/0x5E` = Kong, `%0x5E` = field). Point that writer at record 0 with a `us.toml` hook, like the rainbow coin (`806F54E0`). ARCHITECTURE.md §6 |
| Krusha can't collect, open or use something Chunky can | The Kong test at that site: an actor type (`unk58 == 6`) or a Kong index (`== 4`), and a table with only five Kong entries | Krusha is actor 7 / Kong 5. Give that one register Chunky's value with `ss_krusha_actor` / `ss_krusha_kong` / `ss_krusha_as_chunky` (`us.toml`, "Krusha as a playable co-op character"). Leave his body alone (model, animations, physics). ARCHITECTURE.md §7 |
| Krusha's bananas, coins or moves are lost on save, or Chunky's totals jump | `ss_krusha_progress_mirror` (`splitscreen_main.c`): record 5 against record 4 | Record 5 is never saved. The per-frame fold is the only thing that carries writes there into Chunky's record. A jump means a single event wrote to both records in one frame |
| 6th Tag Barrel slot missing, or always locked | The per-frame `recomp_ss_set_krusha_unlocked` call (mod), `GLOBALFLAG_KRUSHA_MENU` (0x21), `ss_krusha_slot_open` | The host defaults to locked. The slot exists only in Adventure co-op (`ss_adv_split`), never in single player |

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

### Finding who called a function: there is no `$ra`

N64Recomp emits a `jal` as a plain C call and never writes `ctx->r31`, so a hook cannot read its
caller from `$ra`. To trace a damage, action or collision back to its source (2026-12-14, the
co-op arrival hit):

1. Hook the funnel's entry and log its arguments with the actor that is ticking
   (`gCurrentActorPointer`, 0x807FBB40). Useful funnels: `setAction` (0x806EB0C0), whose handler
   is `action_initiation_function_list[action]` at 0x80752C70, and the collision queue
   `func_global_asm_80679200`, called with victim, source and type.
2. List the candidate call sites: `grep "jal         0x<target>"` across `RecompiledFuncs/`. Put a
   one-line hook on each `jal` that sets a site number in a host static (on the `jal`
   itself, not its delay slot). The funnel's logger reports the number and clears it.
3. When the callers are a jump table (`806794EC`, `8067A1DC`), read the `switch
   (jr_addend_...)` in the recompiled C. It maps each case to its label, which the decomp's
   `GLOBAL_ASM` pragma doesn't show.

Remove the probes once the cause is named, and record the trace next to the fix.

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
