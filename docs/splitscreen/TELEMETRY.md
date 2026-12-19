# Splitscreen telemetry reference

The instrumentation framework: what it records, how to read it, and how to extend it.

- **Producer:** `mods/dk64_splitscreen_main_game/src/ss_telemetry.[ch]` (owns the format)
- **Consumer:** `mods/dk64_splitscreen_main_game/tools/ss_logcheck.py`
- **Log file:** `%LOCALAPPDATA%\DK64Recompiled\dk64_input_debug.log`, override with `DK64_INPUT_LOG`

---

## Record format

```
[SS] t=<frame> m=<map> np=<count> p=<player|*> ev=<event> [key=value ...]
```

| Field | Meaning |
|---|---|
| `t` | frame counter since boot, monotonic |
| `m` | `current_map` |
| `np` | `cc_number_of_players` **as the game committed it** — not what the mod asked for |
| `p` | player index `0`-`3`, or `*` for a record about global/shared state |
| `ev` | event kind. **lower-case = informational, UPPER-CASE = a problem** |

Values never contain spaces, so splitting on whitespace then on the first `=` is unambiguous.
Floats are logged as truncated integers — `%f` through `recomp_printf` is not worth trusting.

Every record carries `p=`. That is the whole point: it makes a log splittable into per-player
timelines, which is what turns "something is wrong" into "player 2 specifically cannot do X".

### Event kinds

| `ev=` | Emitted | Carries |
|---|---|---|
| `boot` | once, at first sample | `lvl hb cmp inv stuck quant` — the active configuration |
| `hb` | every `SS_HB_PERIOD` frames | `alive cut autowalk ccidx adv` |
| `np` | when the player count changes | `from to` |
| `map` | every map load | `prev cut autowalk props` |
| `state` | when a player's state vector changes | `valid cs csp lock padid x y z hp mel kong actor` |
| `cmp` | every `SS_CMP_PERIOD` frames, per player 1-3 | `dcs dcsp dpos dkong dlock dpad` |
| `INV` | an invariant starts being violated | `id a b` |
| `INVOK` | a violated invariant recovers | `id` |
| `DIVERGE` | a must-match field differs across players | `field p0 pn` |
| `padwarp` | **engine-side**, per pad-warp emission | `prop chosen strong via linked` |
| `padwarp_also` | **engine-side**, a bananaport warp (type 5) also handed to another player in the chosen player's tier, e.g. two Kongs on one pad. First 32 per map | `prop` (`p=` the extra recipient) |
| `propaction` | **engine-side**, a prop script's `setAction` (execution `0x19`, hardcoded to player 1) re-addressed to the player standing on the prop (`ss_prop_action_player`). First 32 per session. On Troff 'n' Scoff: the feeding pose of players 2-4 | `prop` (`p=` the player who gets the action) |
| `bparm` | **engine-side**, a bananaport armed by its partner still arming that partner for the player standing on it (`ss_bp_arm_override`). First 16 per map. Expect it whenever both pads of a pair are occupied | `slot` (the partner's slot in `D_807F6240`) |
| `propblock` | **engine-side**, once per object per map: the conditions gating a `0x49` block | `prop n c<i>op c<i>a` |
| `input` | **engine-side**, whenever a player's held buttons change or the stick crosses into another coarse bucket (`ss_record_inputs`, from the poll-exit hook). The human-session recorder: read it next to `state` to see which input produced which control state | `btn` (names: `A B Z S du dd dl dr L R cu cd cl cr`, `-` none) `stick` (`N`..`NW` + `1` walk / `2` run, `0` dead zone) `sx sy` (raw) `cs csp` (start of frame) `gm` (`game_mode_copy`) `ot` (`object_timer`, zeroed per map) |
| `pvp_drop` | **engine-side**, each time a player-on-player hurt is dropped in Adventure co-op (`ss_drop_player_hit`, the `80679DC4` entry hook). `p=` is the victim. Capped at 32 per session. Expect one per pair of Kongs on arrival, since everyone spawns stacked | `src n` |
| `padfill` / `padsee` | a player's pad record changes, keyed on **(occ, type)** | `occ type` |
| `warpgo` | a player enters a warp state | `ccidx action` (`0x1C` bananaport, `0x1E` Kong Battle pad) |
| `recleak` | something wrote player p's own progress record (records 1-3, `character_progress`) since last frame. The per-frame copy from record 0 is about to discard it. Should never appear: each line names a per-player writer that still needs pointing at record 0. Capped at 64 per session | `off` (byte offset in `character_progress`; `/0x5E` = Kong, `%0x5E` = field) `was now n` (halfwords differing) |
| `recshare` | the per-frame record copy (`ss_coop_progress_share`) arms, i.e. once per stretch of Adventure co-op. The liveness proof for `recleak`: `check` reports NO DATA rather than PASS for `recleak` without it | — |

`padwarp` is the one record emitted from the **engine**, not the mod — by `ss_log_padwarp` in
`src/game/recomp_api.cpp`, called from the `us.toml` identity hook. The mod's frame counter is not
reachable from there, so it carries `t=0` to mark "engine-side, no frame context". `p=` is the
resolved player, or `*` when the identity test found no match and vanilla's hardcoded player 1
stands; `chosen=` repeats that explicitly so the no-match case stays greppable. `ss_logcheck.py
check` summarises these under *PAD WARP ATTRIBUTION*. `via=` says what matched (`0` this script's own
object, `>0` an object a `0x31` condition links to, `-1` nothing); `propblock` is decoded under
*PROP-SCRIPT BLOCKS*.

Two probe gaps fixed on 2026-10-26, so captures from before then are unreliable on these points:
`padfill`/`padsee` were gated on `type` alone (an occupancy flip with an unchanged type was never
logged), and `warpgo` covered only action `0x1C`, so Kong Battle could never log a warp at all.

`INV` / `INVOK` are **latched**: a violation logs once when it starts and once when it clears, not
sixty times a second. That keeps a permanently-wedged state from overrunning the ring buffer, but it
also means the *count* of `INV` records is not the count of frames affected.

---

## Field policies — the comparison that matters

The framework splits per-player fields into two classes, and the distinction is the whole design:

**MUST MATCH** — shared by design. A difference is a bug, reported as `DIVERGE` and as an invariant.

- `mel` (melons), `hp` (health) — inventory is deliberately shared by forcing every player onto
  `PlayerProgress` record 0.

**MAY DIFFER** — legitimately per-player: position, Kong, control state, pad. A difference here is
never itself an error. These appear in the periodic `cmp` record as `d<field>` equality flags, and
the useful signal is the **inverse**: `dpos` staying `0` while both players are being driven means
the two Kongs are moving together, which is the merged-input signature.

`ss_logcheck.py players` reports the `cmp` flags as percentages, so "p1 differed from p0 on position
in 100% of samples" reads as healthy independence, and 0% reads as a bug.

---

## Invariants

Each exists because we hit the bug it describes. Ids are **numerically stable** so old logs stay
readable — add new ones, never renumber.

| id | Name | Fires when | `a` / `b` |
|---|---|---|---|
| 1 | `PTR_NULL` | an active player has no Actor | player / 0 |
| 2 | `PTR_ALIAS` | two players share one Actor | other player / actor addr |
| 3 | `KONG_ALIAS` | two players are the same Kong *in Adventure* | other player / kong id |
| 4 | `PAD_SHARED` | two players locked to the same pad id **while more than 120 apart** on x or z (since 2026-12-18: two Kongs standing on one bananaport is legal) | other player / pad id |
| 5 | `MELON_PARITY` | melon capacity differs across players | p0 melons / this player's |
| 6 | `STUCK` | position frozen ≥ `SS_STUCK_FRAMES` outside a cutscene **while the stick is pushed** (since 2026-12-18) | frames still / control_state |
| 7 | `COUNT_HOST` | game count disagrees with host controller count, in Adventure mode only (menus are single player by design; gated 2026-12-13) | committed / host |
| 8 | `GPLAYER_P0` | `gPlayerPointer` drifted off player 0 | gPlayerPointer / p0 actor |
| 9 | `EXIST_GAP` | slot below the player count does not exist | player / count |
| 10 | `CS_STALL` | `control_state_progress` frozen mid-action; the resting states `0x0C` standing, `0x0D` moving, `0x57`/`0x58` swimming are exempt (since 2026-12-18) | control_state / progress |

Notes on the ones with subtleties:

- **`KONG_ALIAS`** is only checked while the mod has forced Adventure splitscreen
  (`ss_telemetry_set_adventure`). Two players sharing a Kong is legal in Kong Battle and during
  character select, so checking it everywhere produces false positives.
- **`STUCK`** and **`CS_STALL`** are suppressed during cutscenes, where standing still is correct.
  They measure across invariant sweeps, not across single frames, because a walking Kong looks still
  on most individual frames. Until 2026-12-18 both fired on any Kong left standing, and CS_STALL also
  on a Kong running steadily (an idle autotest player, the user's run through Japes, a pause before
  a boss). STUCK now counts only sweeps where that player's stick is outside the 16-unit dead zone:
  "trying to move and not moving". CS_STALL skips the resting states. Logs from before then
  carry those false positives.
- **`GPLAYER_P0`** is expected to *pass* — `gPlayerPointer` is supposed to be player 1 forever. It
  is a tripwire against reintroducing the reverted central fix.

### Adding an invariant

1. Add `#define SS_INV_<NAME> <next id>` in `ss_telemetry.h` and bump `SS_INV__COUNT`.
2. Call `ss_inv(SS_INV_<NAME>, player_or_0xFF, condition, a, b)` from `ss_check_invariants()`.
3. Add the matching row to the `INVARIANTS` dict in `ss_logcheck.py` — name, one-line description,
   and what `a`/`b` mean.
4. Add a row to the table above.

Step 3 is not optional: an invariant the analyser does not know about is reported as an unknown id
and will be ignored.

---

## Verbosity

`SS_LOG_LEVEL` in `ss_telemetry.h`. Compile-time, because the mod has no runtime config channel —
changing it is a **mod-only rebuild**, which is fast and needs no engine build.

| Level | Emits |
|---|---|
| 0 | nothing |
| 1 | problems only: `boot`, `map`, `np`, `INV`, `INVOK`, `DIVERGE` |
| 2 | **default** — adds `hb`, `cmp`, and `state` on change |
| 3 | firehose: `state` every frame, unthrottled |

Level 3 will overrun the 64KB ring buffer. When it does, the logger writes
`ring buffer overran, output lost` and `ss_logcheck.py check` reports it as `OVERRUN WARNINGS` —
treat that as "this capture has holes", not as a clean run.

### Volume control

Two mechanisms keep level 2 sustainable:

- **Position change detection is quantised** to `SS_POS_QUANT` (32 world units), so walking emits a
  few records a second rather than sixty. The *logged* coordinate is the real truncated value; only
  the change test is quantised.
- **Invariants sweep every `SS_INV_PERIOD` (8) frames** and are latched.

---

## Reading a capture

```bash
python tools/ss_logcheck.py report    # invariants + player contrast; start here
python tools/ss_logcheck.py check     # just the PASS/FAIL invariant table
python tools/ss_logcheck.py players   # player 0 vs 1-3 capability contrast
python tools/ss_logcheck.py raw -p 1 -e state -n 40   # parsed grep
```

Exit codes: `0` all passed, `1` checks failed, `2` no usable data.

`check` deliberately reports liveness **first** — record counts, frames covered, whether a `boot`
and heartbeat were seen. If it says `NO DATA`, stop: nothing else in the output means anything, and
that is the encoded form of the "prove the probe fires" rule.

The single most valuable section is `players` → *"WHAT PLAYER 0 COULD DO THAT OTHERS COULD NOT"*. It
lists control_states and pads that player 0 reached and player N never did. The bananaport bug looks
exactly like this:

```
  p1:
      - control_states never reached: 28, 30
      - pads never used: 5, 9
```

---

## Safety constraints on the producer

- **Sampling is pure reads.** Telemetry must never change game behaviour. It is deliberately called
  *before* the mod's own corrective writes, so the log records what the **game** produced rather
  than what the mod then fixed.
- **It samples in single player too**, before the `cc_number_of_players < 2` early-out, because the
  1P run is the baseline the multiplayer runs get diffed against.
- **Game-thread stack discipline.** Everything reachable from the game thread must be stack-trivial;
  that thread's stack is sized from the original N64 `osCreateThread` call. `recomp_printf` routes
  through the host's `recomp_puts`, which does only an atomic ring-buffer push — a dedicated logger
  thread owns all formatting and file I/O. Do **not** add real stdio to anything callable from here;
  it overruns the stack and trips `STATUS_STACK_BUFFER_OVERRUN` during boot.
