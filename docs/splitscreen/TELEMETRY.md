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
| `hb` | every `SS_HB_PERIOD` frames | `alive cut autowalk ccidx adv`, then the frame's display-list length `dl`, its per-map peak `dlpk` and the buffer size `dlcap` (Gfx), and arena 0's free total `hfree`, largest free block `hbig` and per-map minimum `hmin` (KB, sampled every 30 frames). Heap headroom is the figure to watch in 4P big levels (ARCHITECTURE.md, "4P runs out of heap") |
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
| `pvp_drop` | **engine-side**, each time a player-on-player hurt is dropped in Adventure co-op (`ss_drop_player_hit`, the `80679DC4` entry hook): the source was not attacking, e.g. standing or walking into the victim. `p=` is the victim. Capped at 32 per session. Expect one per pair of Kongs on arrival, since everyone spawns stacked | `src n src_cs src_type vic_cs a2` |
| `pvp_allow` | **engine-side**, a player-on-player hurt let through because the source was in an attack state (friendly fire is the design). Capped at 32 per session | `src n src_cs vic_cs` |
| `malloc_fail` | **engine-side**, `_malloc` returning NULL (us.toml hook at `0x80611120`), with arena 0's free list at that moment. Capped at 32 per session. Should never appear; the crash recorder drains the log ring, so it survives the crash that usually follows | `n size free largest blocks geo_budget dlcap` |
| `fs_alloc` | **engine-side**, a sprite (`80714D08`) or prop (`806368F0`) created while full-screen dialogue holds `D_80750AB4` at 1, so its per-view buffers were sized by the true view count instead (us.toml hooks, `ss_fs_alloc_views`). Capped at 32. Expected during any full-screen cutscene in 2P+; its absence there means the hooks are not firing | `n site ab4 views` |
| `sprite_view_skip` | **engine-side**, the sprite draw (`80715E94`, hook at `0x80715FE8`) skipped a view the sprite had no buffer for (`unk21 >= unk20`), instead of writing through a garbage pointer. Capped at 32. Should never appear: it means some path still creates sprites with too few views | `n idx views ab4` |
| `audioheap` | **patch**, once at boot after the audio engine is set up (`80600D50`, patches_heap.c): bytes left on the audio heap, its size, and the sound player's event-queue and state-pool sizes | `free len evtq states` |
| `snd_probe` | **engine-side**, once per session when each sound-player hook first runs (`armed=chain` in `_n_handleEvent` 80735DBC, `armed=pump` in the event pump 80735CF4). Proves the spin probes below are wired, so their silence means no spin | `armed` |
| `snd_spin` | **engine-side**, a sound-player loop ran past a bound no legitimate frame reaches and was broken out of instead of hanging the audio thread. `kind=chain`: `_n_handleEvent`'s state walk (512 passes), with the chain and list lengths; `kind=pump`: the event pump (4096 events in one call). First 4, then every 1000th. `evt=65535 delta=0` is an empty event queue (alEvtqNextEvent's type -1) | `kind n evt state delta playing alloc_len tail_len free_len chain` |
| `snd_rearm` | **engine-side**, the event pump found the queue empty (type -1, the frame tick lost to an overflow) and turned the event into the tick, which it re-posts (`ss_snd_rearm`). First 8, then every 1000th. Should be rare with the 0x100-item queue | `n playing alloc_len free_len` |
| `race_init` | **engine-side**, a beetle race initialised in co-op (`func_race_8002E2C8` hook): the racer count (players + the AI beetle) and what vanilla would have used | `racers vanilla ai` |
| `race_end` | **engine-side**, a co-op beetle race ended at its first finisher (`func_race_8002D524` hook at `L_8002D6E8`) | `finished racers coins` |
| `race_retry` | **mod**, the Try Again reload of a co-op race kept everyone in, as the race's Kong (`func_global_asm_805FF5A0`) | `kong` |
| `cart_rider` | **engine-side**, a co-op Japes minecart's rider index (aaD->unk8, the spawn's constant 0) set to the player it was spawned at, before it boards (`ss_minecart_begin`). Expect one per player 2-4 on the ride | `cart_cs` (`p=` the rider) |
| `cart_tick` | **engine-side**, the first 24 cart ticks of a 2+ player session on the Japes ride: cart state, its player, where both stand, the player's control state (7 = riding). Boarding needs the player within 20 units in cart state 0 | `n cart cs unk4 cart_xz rider_xz rider_cs` |
| `cart_end` | **engine-side**, the end-of-ride Squawks (`806C4414`, END branch) stopped and posed a co-op player other than player 1 (`ss_minecart_end_all`): vanilla only stops `character_change_array[0]`'s cart. One per player 2-4 | `stopped posed coins` |
| `blast` | **patch** (patches_ui.c `ss_blast_*`) and **engine-side** (recomp_api.cpp `ss_blast_fire_blocked`), co-op Baboon Blast. `what=intro`: player 1's intro launch, with the spawn and the first barrel; `what=launch`: the engine launched a waiting player into the first barrel; `what=relaunch`: that launch died on the spawn and will be made again (`cs`, `try`); `what=rearm`: a fall zone that switched itself off (Galleon, Castle) was switched back on (`xyz`); `what=exit`: a fall ran the course's exit, `why=won` (a Golden Banana was collected here), `last` (nobody else in) or `nofaller`; `what=hold`: a barrel held its shot because the barrel it aims at is `why=busy` or a Kong is still flying the same line (`why=flyer`), with the barrel's heading; `what=release`: that hold ended. Falls that knock a player out are `ev=knockout why=fell` | `what why spawn first gb entry yaw from target cs try xyz` |
| `climbskip` | **host** (recomp_api.cpp `ss_climb_skip_other`, us.toml hook in `8072F120`). Player `p`, on a tree (cs 0x59) or vine (0x57), was left out of the "grab a climbable" check run from player `by`'s tick, which before the fix re-grabbed it and stalled its climb. At most once a second per player. Prints `t=0` | `by cs csp` |
| `carry` | **patch** (patches_ui.c `ss_carry_*`), Kongs carry Kongs in Adventure splitscreen. `what=offer`: a standing Kong was offered the standing Kong it faces, as a barrel offers itself (`to`; logged when the choice changes); `what=lift`: that Kong is now carried (`held`); `what=throw`: the carrier threw it (`by`, the throw's `angle`, and the barrel's `vy` and `forward` for that thrower); `what=fly`: the hurt's knockback began and took the throw's heading and speed (`hurt=0` means the hit was refused and the Kong flies unhurt); `what=land`: the flight ended (`dist` from where it started, `frames`, `cs`); `what=drop`: a carried Kong was let go without a throw (put down with Z, or the carrier was hit), with the carrier's `cs`; `what=cancel`: a lift was stopped before the grab (`to`, the target, and its `cs`): two Kongs lifting each other, or a target no longer standing free. Lines from `patches/` print `t=0` | `what to held by angle vy forward hurt cs speed dist frames` |
| `mapreq` | **engine-side**, a map change was asked for (`func_global_asm_805FF378`, us.toml hook at `0x805FF37C`), 2+ players, first 24 per session. `stack=` is the NATIVE caller chain as `DK64Recompiled.exe+0x<rva>`: recompiled N64 functions are native functions in the exe, so the `.map` names them, which no N64-side probe can (a recompiled `jal` never writes `$ra`). Resolve with `ss_crash.py`'s `load_map`/`resolve`. Find who sent the team somewhere | `n map exit actor cut stack` |
| `propexit` | **engine-side**, prop-script execution `0x8D` (leave the level, `80600044`, no lockout test) ran in 2+ players (us.toml hook at `0x8063FA5C`), first 8: the prop, the fired block's conditions (`op:a0:a1:a2`), and every player's position and control state. The first one is followed by `propscript`, the whole script | `n prop cut cond p<i>=x,y,z,cs` |
| `propscript` | **engine-side**, one line per block of the script that ran the first `propexit` | `prop block if do` |
| `propaction_also` | **engine-side**, a prop script's door walk-out (action 90, control state `0x88`), which goes to player 1 only, replicated to another player (`ss_prop_action_also`): every co-op player spawns inside a scripted door such as Creepy Castle's entrance. Expect one per player 2-4 on arriving through such a door | `prop action` (`p=` the player) |
| `dl` | the frame's display list crossing 50, 75 or 90% of its buffer for the first time on a map | `used cap pct np` |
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
